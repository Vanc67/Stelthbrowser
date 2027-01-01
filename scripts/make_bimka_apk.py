#!/usr/bin/env python3
"""Собирает и подписывает APK игры «BeamNG.drive 31.5 (ДОП)» (пакет com.bimka.dop)
без Android SDK/Gradle — на чистом Python + cryptography.

Обвязка (WebView-«Bridge» https://bimka.local/www/): android-bimka/
(бинарный AndroidManifest.xml, classes.dex, resources.arsc, иконки res/).
Игра: bimka/www/index.html + snd.bin.

Для targetSdk 34 обязательна подпись APK Signature Scheme v2 — реализована целиком
(chunked SHA-256 digest, RSASSA-PKCS1-SHA256, блок 0x7109871a) и дополнена v1
(JAR: MANIFEST.MF + BIMKA.SF + BIMKA.RSA с атрибутом X-Android-APK-Signed: 2).
resources.arsc кладётся в zip без сжатия и выравнивается на 4 байта
(требование targetSdk ≥ 30). Ключ: release/.tools/bimka.p12 — генерируется один
раз, RSA-2048, самоподписанный сертификат на 30 лет; пересобранные APK ставятся
поверх прежних версий.

Запуск:
  python3 scripts/make_bimka_apk.py            # собрать release/BeamNG.drive-31.5-DOP.apk
  python3 scripts/make_bimka_apk.py --verify X # проверить подписи существующего APK
"""
import base64
import hashlib
import subprocess
import io
import os
import shutil
import struct
import sys
import zipfile
import zlib

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
WRAPPER = os.path.join(ROOT, "android-bimka")
WWW = os.path.join(ROOT, "bimka", "www")
OUT = os.path.join(ROOT, "release")
TOOLS = os.path.join(OUT, ".tools")
APK = os.path.join(OUT, "BeamNG.drive-31.6-DOP.apk")
KEYSTORE = os.path.join(TOOLS, "bimka.p12")
STOREPASS = "bimka"
CHUNK = 1 << 20
DOS_DATE = (2026, 1, 1, 0, 0, 0)
ALG = 0x0103  # RSASSA-PKCS1-v1_5-SHA256


# ---------------------------------------------------------------- v1 (JAR) ---
def sign_v1(entries: dict, key, cert) -> dict:
    from cryptography.hazmat.primitives import hashes, serialization
    from cryptography.hazmat.primitives.serialization import pkcs7

    names = sorted(entries)
    mf = b"Manifest-Version: 1.0\r\nCreated-By: 1.0 (Bimka DOP)\r\n\r\n"
    sections = {}
    for n in names:
        dig = base64.b64encode(hashlib.sha256(entries[n]).digest())
        sec = ("Name: %s\r\nSHA-256-Digest: " % n).encode() + dig + b"\r\n\r\n"
        sections[n] = sec
        mf += sec
    sf = (b"Signature-Version: 1.0\r\nCreated-By: 1.0 (Bimka DOP)\r\n"
          b"X-Android-APK-Signed: 2\r\n"
          b"SHA-256-Digest-Manifest: "
          + base64.b64encode(hashlib.sha256(mf).digest()) + b"\r\n\r\n")
    for n in names:
        sf += sections[n] + b"SHA-256-Digest: " \
            + base64.b64encode(hashlib.sha256(sections[n]).digest()) + b"\r\n\r\n"
    builder = pkcs7.PKCS7SignatureBuilder().set_data(sf).add_signer(cert, key, hashes.SHA256())
    cms = builder.sign(serialization.Encoding.DER,
                       [pkcs7.PKCS7Options.DetachedSignature, pkcs7.PKCS7Options.Binary])
    return {"META-INF/MANIFEST.MF": mf, "META-INF/BIMKA.SF": sf, "META-INF/BIMKA.RSA": cms}


# ------------------------------------------------------------- zip writer ----
def _dos_time(t=DOS_DATE):
    y, mo, d, h, mi, s = t
    return ((y - 1980) << 9 | mo << 5 | d), (h << 11 | mi << 5 | s >> 1)


def build_zip(entries: list) -> bytes:
    """entries: [(name, bytes, stored)]. STORED-записи выравниваются на 4 байта
    (extra field 0xD935, как у zipalign)."""
    out = bytearray()
    central = bytearray()
    ddate, dtime = _dos_time()
    for name, data, stored in entries:
        nb = name.encode()
        crc = zlib.crc32(data) & 0xFFFFFFFF
        if stored:
            comp, method = data, 0
        else:
            co = zlib.compressobj(9, zlib.DEFLATED, -15)
            comp, method = co.compress(data) + co.flush(), 8
        extra = b""
        if stored:
            # данных данных начнётся на len(out)+30+len(nb)+len(extra);
            # extra = 4-байтовый заголовок поля + pad
            pad = (4 - (len(out) + 30 + len(nb) + 4) % 4) % 4
            extra = struct.pack("<HH", 0xD935, pad) + b"\x00" * pad
        off = len(out)
        out += struct.pack("<IHHHHHIIIHH", 0x04034B50, 20, 0, method, dtime, ddate,
                           crc, len(comp), len(data), len(nb), len(extra))
        out += nb + extra + comp
        central += struct.pack("<IHHHHHHIIIHHHHHII", 0x02014B50, 0x031E, 20, 0, method,
                               dtime, ddate, crc, len(comp), len(data), len(nb), 0, 0,
                               0, 0, 0o644 << 16, off)
        central += nb
    cd = bytes(central)
    cd_off = len(out)
    eocd = struct.pack("<IHHHHIIH", 0x06054B50, 0, 0, len(entries), len(entries),
                       len(cd), cd_off, 0)
    return bytes(out) + cd + eocd


# --------------------------------------------------------- v2 (sign block) ---
def _lp(b: bytes) -> bytes:
    return struct.pack("<I", len(b)) + b


def chunked_digest(*sections: bytes) -> bytes:
    """Двухуровневый CHUNKED_SHA256 (как в AOSP ApkSigningBlockUtils.computeOneMbChunkHeader):
    дайджест каждого ≤1 МБ куска (0xa5 + u32len + chunk), затем
    sha256(0x5a + u32(кол-во кусков) + конкатенация дайджестов)."""
    chunk_digests = []
    for sec in sections:
        for i in range(0, len(sec), CHUNK):
            c = sec[i:i + CHUNK]
            h = hashlib.sha256()
            h.update(b"\xa5" + struct.pack("<I", len(c)) + c)
            chunk_digests.append(h.digest())
    h = hashlib.sha256()
    h.update(b"\x5a" + struct.pack("<I", len(chunk_digests)) + b"".join(chunk_digests))
    return h.digest()


def v2_value(entries: bytes, cd: bytes, eocd: bytes, block_off: int,
             key, cert, digest: bytes = None) -> bytes:
    """value пары 0x7109871a. digest — для пробной сборки фиксированной длины."""
    from cryptography.hazmat.primitives import hashes
    from cryptography.hazmat.primitives.asymmetric import padding
    from cryptography.hazmat.primitives.serialization import Encoding, PublicFormat

    if digest is None:
        eocd2 = bytearray(eocd)
        eocd2[16:20] = struct.pack("<I", block_off)  # CD offset → начало signing block
        digest = chunked_digest(entries, cd, bytes(eocd2))
    digests = _lp(_lp(struct.pack("<I", ALG) + _lp(digest)))
    certs = _lp(_lp(cert.public_bytes(Encoding.DER)))
    # signed_data = digests || certificates || additional attributes —
    # каждое поле уже несёт свой u32-префикс (getLengthPrefixedSlice в AOSP)
    signed_data = digests + certs + _lp(b"")
    sig = key.sign(signed_data, padding.PKCS1v15(), hashes.SHA256())
    signatures = _lp(_lp(struct.pack("<I", ALG) + _lp(sig)))
    pubkey = cert.public_key().public_bytes(Encoding.DER, PublicFormat.SubjectPublicKeyInfo)
    signer = _lp(signed_data) + signatures + _lp(pubkey)
    return _lp(_lp(signer))


# -------------------------------------------------------------- генерация ----
def load_key():
    from cryptography.hazmat.primitives.serialization import pkcs12
    os.makedirs(TOOLS, exist_ok=True)
    if not os.path.exists(KEYSTORE):
        from cryptography import x509
        from cryptography.hazmat.primitives import hashes
        from cryptography.hazmat.primitives.asymmetric import rsa
        from cryptography.x509.oid import NameOID
        import datetime
        key = rsa.generate_private_key(public_exponent=65537, key_size=2048)
        name = x509.Name([x509.NameAttribute(NameOID.COMMON_NAME, u"BeamNG.drive 31.5 DOP")])
        now = datetime.datetime.now(datetime.timezone.utc)
        cert = (x509.CertificateBuilder().subject_name(name).issuer_name(name)
                .public_key(key.public_key()).serial_number(x509.random_serial_number())
                .not_valid_before(now - datetime.timedelta(days=1))
                .not_valid_after(now + datetime.timedelta(days=10950))
                .sign(key, hashes.SHA256()))
        from cryptography.hazmat.primitives import serialization
        p12 = pkcs12.serialize_key_and_certificates(
            b"bimka", key, cert, None,
            serialization.BestAvailableEncryption(STOREPASS.encode()))
        with open(KEYSTORE, "wb") as f:
            f.write(p12)
        print("новый ключ:", KEYSTORE)
    key, cert, _ = pkcs12.load_key_and_certificates(open(KEYSTORE, "rb").read(),
                                                    STOREPASS.encode())
    return key, cert


def collect_entries():
    """[(имя, байты, stored)] без META-INF, в порядке записи в APK."""
    e = [("AndroidManifest.xml",
          open(os.path.join(WRAPPER, "AndroidManifest.xml"), "rb").read(), False)]
    resdir = os.path.join(WRAPPER, "res")
    for base, _, files in sorted(os.walk(resdir)):
        for fn in sorted(files):
            full = os.path.join(base, fn)
            e.append((os.path.relpath(full, WRAPPER).replace(os.sep, "/"),
                      open(full, "rb").read(), False))
    e.append(("resources.arsc",
              open(os.path.join(WRAPPER, "resources.arsc"), "rb").read(), True))
    e.append(("classes.dex",
              open(os.path.join(WRAPPER, "classes.dex"), "rb").read(), False))
    for fn in sorted(os.listdir(WWW)):
        e.append(("assets/www/" + fn, open(os.path.join(WWW, fn), "rb").read(), False))
    return e


MANIFEST_SRC = """<?xml version="1.0" encoding="utf-8"?>
<manifest xmlns:android="http://schemas.android.com/apk/res/android"
    package="com.bimka.dop31"
    android:versionCode="3162"
    android:versionName="31.6.1">
    <uses-sdk android:minSdkVersion="24" android:targetSdkVersion="34" />
    <uses-permission android:name="android.permission.INTERNET" />
    <uses-permission android:name="android.permission.ACCESS_NETWORK_STATE" />
    <uses-permission android:name="android.permission.VIBRATE" />
    <application
        android:label="BeamNG.drive 31.6 (ДОП)"
        android:icon="@mipmap/ic_launcher"
        android:theme="@android:style/Theme.Material.NoActionBar.Fullscreen"
        android:hardwareAccelerated="true"
        android:allowBackup="true"
        android:largeHeap="true"
        android:usesCleartextTraffic="false">
        <activity
            android:name="com.bimka.dop.MainActivity"
            android:label="BeamNG.drive 31.6 (ДОП)"
            android:exported="true"
            android:launchMode="singleTask"
            android:screenOrientation="sensorLandscape"
            android:configChanges="locale|keyboardHidden|orientation|screenLayout|uiMode|screenSize|smallestScreenSize|density|layoutDirection"
            android:windowSoftInputMode="adjustResize|stateAlwaysHidden"
            android:resizeableActivity="false">
            <intent-filter>
                <action android:name="android.intent.action.MAIN" />
                <category android:name="android.intent.category.LAUNCHER" />
                <category android:name="android.intent.category.LEANBACK_LAUNCHER" />
            </intent-filter>
        </activity>
    </application>
</manifest>
"""


def rebuild_manifest():
    """aapt2 link → свежие AndroidManifest.xml/resources.arsc/res (версия 31.6.1)."""
    import tempfile
    sys.path.insert(0, os.path.dirname(__file__))
    from make_apk import ensure_tools
    aapt2, ajar, _ = ensure_tools()
    w = tempfile.mkdtemp(prefix="bimka31-")
    msrc = os.path.join(w, "AndroidManifest.xml")
    open(msrc, "w", encoding="utf-8").write(MANIFEST_SRC)
    reszip = os.path.join(w, "res.zip")
    subprocess.run([aapt2, "compile", "--dir", os.path.join(WRAPPER, "res"),
                    "-o", reszip], check=True)
    base = os.path.join(w, "base.apk")
    subprocess.run([aapt2, "link", "-o", base, "-I", ajar, "--manifest", msrc,
                    "--auto-add-overlay", reszip], check=True)
    import zipfile as zf
    z = zf.ZipFile(base)
    open(os.path.join(WRAPPER, "AndroidManifest.xml"), "wb").write(z.read("AndroidManifest.xml"))
    open(os.path.join(WRAPPER, "resources.arsc"), "wb").write(z.read("resources.arsc"))
    for n in z.namelist():
        if n.startswith("res/"):
            dst = os.path.join(WRAPPER, n)
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            open(dst, "wb").write(z.read(n))
    shutil.rmtree(w, ignore_errors=True)
    print("манифест пересобран: versionCode 3162, versionName 31.6.1")


def build_final(apk_path=APK):
    """zip → подпись v1 → APK Signing Block v2 → файл."""
    rebuild_manifest()
    key, cert = load_key()
    core = collect_entries()
    entries = {n: d for n, d, _ in core}
    entries.update(sign_v1(entries, key, cert))
    order = [n for n, _, _ in core] + \
        ["META-INF/MANIFEST.MF", "META-INF/BIMKA.SF", "META-INF/BIMKA.RSA"]
    zip_bytes = build_zip([(n, entries[n], n == "resources.arsc") for n in order])

    eocd_at = zip_bytes.rfind(b"PK\x05\x06")
    cd_size = struct.unpack("<I", zip_bytes[eocd_at + 12:eocd_at + 16])[0]
    cd_off = struct.unpack("<I", zip_bytes[eocd_at + 16:eocd_at + 20])[0]
    cd = zip_bytes[cd_off:cd_off + cd_size]
    eocd = zip_bytes[eocd_at:]

    # длина v2-блока детерминирована (RSA-2048: digest 32B, подпись 256B) —
    # сначала пробуем с нулевым дайджестом, чтобы знать block_len для EOCD-патча
    dummy = v2_value(zip_bytes[:cd_off], cd, eocd, cd_off, key, cert, digest=b"\x00" * 32)
    block_len = 44 + len(dummy)  # u64 + пары(12+len) + u64 + magic16
    value = v2_value(zip_bytes[:cd_off], cd, eocd, cd_off, key, cert)
    assert len(value) == len(dummy)
    pairs = struct.pack("<Q", len(value) + 4) + struct.pack("<I", 0x7109871A) + value
    size = len(pairs) + 24
    block = struct.pack("<Q", size) + pairs + struct.pack("<Q", size) + b"APK Sig Block 42"
    assert len(block) == block_len

    final_eocd = bytearray(eocd)
    struct.pack_into("<I", final_eocd, 16, cd_off + block_len)  # CD теперь после блока
    final = zip_bytes[:cd_off] + block + cd + bytes(final_eocd)
    open(apk_path, "wb").write(final)
    print("APK:", apk_path, "%.1f MB" % (len(final) / 1e6))
    return apk_path


# -------------------------------------------------------------- проверка -----
def verify(apk_path):
    import datetime
    from cryptography.hazmat.primitives import hashes
    from cryptography.hazmat.primitives.asymmetric import padding
    from cryptography.x509 import load_der_x509_certificate
    from cryptography.hazmat.primitives.serialization import Encoding, PublicFormat

    data = open(apk_path, "rb").read()
    ok = True

    # --- zip целостность + v1 ---
    z = zipfile.ZipFile(io.BytesIO(data))
    assert z.testzip() is None, "zip битый"
    mf = z.read("META-INF/MANIFEST.MF")
    pos = mf.find(b"\r\n\r\n") + 4
    checked = 0
    while pos < len(mf):
        nxt = mf.find(b"\r\n\r\n", pos)
        if nxt < 0:
            break
        sec = mf[pos:nxt + 4]
        name = sec.split(b"\r\n")[0].split(b": ", 1)[1].decode()
        dig = base64.b64decode(sec.split(b"SHA-256-Digest: ")[1].split(b"\r\n")[0])
        if hashlib.sha256(z.read(name)).digest() != dig:
            print("  ✗ v1 digest:", name)
            ok = False
        checked += 1
        pos = nxt + 4
    print("  v1 JAR: %d записей ✓" % checked)

    # --- v2 блок ---
    eocd_at = data.rfind(b"PK\x05\x06")
    cd_size = struct.unpack("<I", data[eocd_at + 12:eocd_at + 16])[0]
    cd_off = struct.unpack("<I", data[eocd_at + 16:eocd_at + 20])[0]
    assert data[cd_off - 16:cd_off] == b"APK Sig Block 42", "нет v2 блока"
    size = struct.unpack("<Q", data[cd_off - 24:cd_off - 16])[0]
    start = cd_off - size - 8
    assert struct.unpack("<Q", data[start:start + 8])[0] == size
    pos = start + 8
    value = None
    while pos < start + 8 + size - 24:
        plen = struct.unpack("<Q", data[pos:pos + 8])[0]
        pid = struct.unpack("<I", data[pos + 8:pos + 12])[0]
        if pid == 0x7109871A:
            value = data[pos + 12:pos + 8 + plen]
        pos += 8 + plen
    assert value is not None, "нет пары 0x7109871a"

    def u32(b, o=0):
        return struct.unpack("<I", b[o:o + 4])[0]

    def fields(blob):
        """последовательность [u32 len] item … → список item-ов."""
        out, o = [], 0
        while o < len(blob):
            l = u32(blob, o)
            out.append(blob[o + 4:o + 4 + l])
            o += 4 + l
        assert o == len(blob), "мусор в конце списка"
        return out

    # value: [u32 длина списка] [u32 длина] signer …
    assert u32(value) == len(value) - 4, "список signers"
    signers_list = value[4:4 + u32(value)]
    signer = signers_list[4:4 + u32(signers_list, 0)]
    assert 4 + len(signer) == len(signers_list), "один signer"
    sd, sg_blob, pubkey_der = fields(signer)        # signed_data / signatures / pubkey
    sdfs = fields(sd)                               # digests | certificates | attrs…
    digests_blob, certs_blob = sdfs[0], sdfs[1]
    if len(sdfs) > 2 and any(sdfs[2:]):
        print("  (в signed_data есть доп. атрибуты: %d шт)" % len(sdfs[2:]))
    (ditem,) = fields(digests_blob)                 # digest-элементы поля digests
    alg = u32(ditem)
    assert u32(ditem, 4) == len(ditem) - 8, "длина digest"
    digest_stored = ditem[8:]
    (cert_der,) = fields(certs_blob)
    (sitem,) = fields(sg_blob)                      # signature-записи
    alg2 = u32(sitem)
    assert u32(sitem, 4) == len(sitem) - 8, "длина signature"
    sig = sitem[8:]

    block_off = cd_off - size - 8
    eocd2 = bytearray(data[eocd_at:])
    struct.pack_into("<I", eocd2, 16, block_off)
    digest_calc = chunked_digest(data[:block_off], data[cd_off:cd_off + cd_size],
                                 bytes(eocd2))
    if digest_calc != digest_stored:
        print("  ✗ v2 digest: %s ≠ %s" % (digest_calc.hex()[:16], digest_stored.hex()[:16]))
        ok = False
    else:
        print("  v2 digest ✓ (sha256 %s…)" % digest_stored.hex()[:16])

    cert = load_der_x509_certificate(cert_der)
    cert.public_key().verify(sig, sd, padding.PKCS1v15(), hashes.SHA256())
    print("  v2 RSA-подпись ✓ (0x%04x)" % alg2)
    assert pubkey_der == cert.public_key().public_bytes(
        Encoding.DER, PublicFormat.SubjectPublicKeyInfo)
    now = datetime.datetime.now(datetime.timezone.utc)
    assert cert.not_valid_before_utc <= now <= cert.not_valid_after_utc, "срок сертификата"
    print("  сертификат: %s, годен до %s" % (cert.subject.rfc4514_string(),
                                             cert.not_valid_after_utc.date()))

    # resources.arsc: STORED + 4-байтовое выравнивание данных
    for n in z.namelist():
        i2 = z.getinfo(n)
        if i2.compress_type == zipfile.ZIP_STORED:
            off = i2.header_offset
            nl, el = struct.unpack("<HH", data[off + 26:off + 30])
            if (off + 30 + nl + el) % 4:
                print("  ✗ выравнивание STORED:", n)
                ok = False
    print("  resources.arsc STORED + 4-byte aligned ✓")
    print("ИТОГ:", "OK — APK готов к установке" if ok else "ПРОВЕРКА НЕ ПРОЙДЕНА")
    return ok


if __name__ == "__main__":
    if len(sys.argv) >= 3 and sys.argv[1] == "--verify":
        sys.exit(0 if verify(sys.argv[2]) else 1)
    p = build_final()
    verify(p)
    png = os.path.join(OUT, "BeamNG.drive-31.6-DOP.png")
    shutil.copyfile(p, png)
    print("копия для переименования:", png)
