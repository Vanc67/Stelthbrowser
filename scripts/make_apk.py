#!/usr/bin/env python3
"""Собирает установочный EkbDrive.apk целиком из этого репозитория — без Android SDK/Gradle.

В песочнице нет SDK (dl.google.com/Maven недоступны), поэтому APK собирается вручную:
  1. aapt2 (бинарник из PyPI-пакета aapt2) линкует AndroidManifest.xml + иконку
     со framework android-29.jar → бинарный AndroidManifest.xml + resources.arsc + res/...
  2. classes.dex собирается байт-в-байт: один класс Lru/ekbdrive/MainActivity;
     extends Landroid/app/Activity;, в onCreate создаёт WebView и грузит
     file:///android_asset/index.html (JS, DOM-storage и file-доступ включены).
  3. assets/ = весь собранный dist/ (вся игра).
  4. v1 JAR-подпись: keytool (jdk4py) делает PKCS12-ключ, PKCS#7/CMS — через cryptography.
  5. resources.arsc кладётся в zip без сжатия (STORED) — требование Android.

Запуск:  python3 scripts/make_apk.py
Выход:   release/EkbDrive.apk
"""
import base64
import glob
import hashlib
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import zipfile

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
DIST = os.path.join(ROOT, "dist")
OUT = os.path.join(ROOT, "release")
TOOLS = os.path.join(OUT, ".tools")
APK = os.path.join(OUT, "EkbDrive.apk")

MANIFEST_XML = """<?xml version="1.0" encoding="utf-8"?>
<manifest xmlns:android="http://schemas.android.com/apk/res/android"
    package="ru.ekbdrive.game"
    android:versionCode="1"
    android:versionName="1.0">
    <uses-sdk android:minSdkVersion="21" android:targetSdkVersion="29" />
    <uses-permission android:name="android.permission.INTERNET" />
    <application
        android:label="Екатеринбург за рулём"
        android:icon="@mipmap/ic_launcher"
        android:hardwareAccelerated="true"
        android:allowBackup="true">
        <activity
            android:name=".MainActivity"
            android:label="Екатеринбург за рулём"
            android:exported="true"
            android:screenOrientation="landscape"
            android:configChanges="orientation|screenSize|keyboardHidden">
            <intent-filter>
                <action android:name="android.intent.action.MAIN" />
                <category android:name="android.intent.category.LAUNCHER" />
            </intent-filter>
        </activity>
    </application>
</manifest>
"""


def uleb(n: int) -> bytes:
    out = bytearray()
    while True:
        b = n & 0x7F
        n >>= 7
        if n:
            out.append(b | 0x80)
        else:
            out.append(b)
            return bytes(out)


def invoke(op: int, regs, method_idx: int) -> bytes:
    """invoke-kind (35c): 3 code units — op|A<<8|G<<12, method@BBBB, C|D<<4|E<<8|F<<12."""
    word3 = 0
    for i, r in enumerate(regs):
        word3 |= (r & 0xF) << (4 * i)
    return struct.pack("<HHH", op | (len(regs) << 8), method_idx, word3)


def build_dex() -> bytes:
    # --- string pool (должен быть sorted) ---
    strings = sorted({
        "Landroid/app/Activity;", "Landroid/content/Context;", "Landroid/os/Bundle;",
        "Landroid/view/View;", "Landroid/webkit/WebSettings;", "Landroid/webkit/WebView;",
        "Ljava/lang/String;", "Lru/ekbdrive/MainActivity;", "V", "Z", "L",
        "<init>", "onCreate", "file:///android_asset/index.html",
        "setContentView", "getSettings", "loadUrl", "setJavaScriptEnabled",
        "setDomStorageEnabled", "setAllowFileAccessFromFileURLs",
        "setAllowUniversalAccessFromFileURLs", "VL", "VZ",
    })
    sidx = {s: i for i, s in enumerate(strings)}
    n_str = len(strings)

    type_names = sorted([
        "Landroid/app/Activity;", "Landroid/content/Context;", "Landroid/os/Bundle;",
        "Landroid/view/View;", "Landroid/webkit/WebSettings;", "Landroid/webkit/WebView;",
        "Ljava/lang/String;", "Lru/ekbdrive/MainActivity;", "V", "Z",
    ])
    t = {name: i for i, name in enumerate(type_names)}
    n_typ = len(type_names)

    A = t["Landroid/app/Activity;"]; CTX = t["Landroid/content/Context;"]; BUN = t["Landroid/os/Bundle;"]
    VIEW = t["Landroid/view/View;"]; WS = t["Landroid/webkit/WebSettings;"]; WV = t["Landroid/webkit/WebView;"]
    STR = t["Ljava/lang/String;"]; MAIN = t["Lru/ekbdrive/MainActivity;"]; VT = t["V"]; ZT = t["Z"]

    # proto: (shorty, return_type, params list of type_idx)
    protos = [
        ("V", VT, []),                 # 0: ()V
        ("VL", VT, [BUN]),             # 1: (Bundle)V
        ("VL", VT, [CTX]),             # 2: (Context)V
        ("L", WS, []),                 # 3: ()WebSettings
        ("VZ", VT, [ZT]),              # 4: (Z)V
        ("VL", VT, [STR]),             # 5: (String)V
        ("VL", VT, [VIEW]),            # 6: (View)V
    ]
    n_pro = len(protos)

    # method: (class_type, name, proto_idx)
    methods = [
        ("Landroid/app/Activity;", "<init>", 0),                       # 0
        ("Landroid/app/Activity;", "onCreate", 1),                      # 1
        ("Landroid/app/Activity;", "setContentView", 6),                # 2
        ("Landroid/webkit/WebView;", "<init>", 2),                     # 3
        ("Landroid/webkit/WebView;", "getSettings", 3),                  # 4
        ("Landroid/webkit/WebView;", "loadUrl", 5),                      # 5
        ("Landroid/webkit/WebSettings;", "setJavaScriptEnabled", 4),     # 6
        ("Landroid/webkit/WebSettings;", "setDomStorageEnabled", 4),    # 7
        ("Landroid/webkit/WebSettings;", "setAllowFileAccessFromFileURLs", 4),          # 8
        ("Landroid/webkit/WebSettings;", "setAllowUniversalAccessFromFileURLs", 4),     # 9
        ("Lru/ekbdrive/MainActivity;", "<init>", 0),                    # 10
        ("Lru/ekbdrive/MainActivity;", "onCreate", 1),                 # 11
    ]
    n_met = len(methods)
    m = {(cls, name): i for i, (cls, name, p) in enumerate(methods)}

    header_size = 112
    off_str_ids = header_size
    off_type_ids = off_str_ids + 4 * n_str
    off_proto_ids = off_type_ids + 4 * n_typ
    off_field_ids = off_proto_ids + 12 * n_pro          # field_ids пусты
    off_method_ids = off_field_ids                     # 0 fields
    off_class_defs = off_method_ids + 8 * n_met
    data_off = off_class_defs + 32                     # 1 class_def

    # --- data: string_data ---
    string_data_off = []
    blob = bytearray()
    pos = data_off
    for s in strings:
        string_data_off.append(pos)
        enc = s.encode("utf-8")
        blob += uleb(len(s)) + enc + b"\x00"
        pos += len(uleb(len(s))) + len(enc) + 1
    sd_size = len(blob)

    # --- type_list для прототипов с параметрами (4-байтное выравнивание, нечёт → pad 2 байта) ---
    p = data_off + sd_size
    p = (p + 3) & ~3
    tl_start = p
    tl_blob = bytearray()
    tl_off = {}
    for i, (_, _, params) in enumerate(protos):
        if not params:
            continue
        tl_off[i] = p
        tl_blob += struct.pack("<I", len(params)) + b"".join(struct.pack("<H", x) for x in params)
        p += 4 + 2 * len(params)
        if len(params) % 2 != 0:
            tl_blob += b"\x00\x00"
            p += 2
    p = (p + 3) & ~3

    # --- code items ---
    # <init>: invoke-direct {v0}, Activity.<init>; return-void
    init_insns = invoke(0x70, [0], m[("Landroid/app/Activity;", "<init>")]) + struct.pack("<H", 0x000E)
    init_code = struct.pack("<HHHHII", 1, 1, 1, 0, 0, len(init_insns) // 2) + init_insns
    code_init_off = p
    p += len(init_code)
    p = (p + 3) & ~3

    # onCreate(Bundle): WebView + settings + loadUrl + setContentView
    URL = sidx["file:///android_asset/index.html"]
    onc = bytearray()
    onc += invoke(0x6F, [0, 1], m[("Landroid/app/Activity;", "onCreate")])          # invoke-super {p0,p1}
    onc += struct.pack("<HH", 0x22, WV)                                            # new-instance v0, WebView
    onc += invoke(0x70, [0, 0], m[("Landroid/webkit/WebView;", "<init>")])          # invoke-direct {v0,v0}
    onc += invoke(0x6E, [0], m[("Landroid/webkit/WebView;", "getSettings")])       # invoke-virtual {v0}
    onc += struct.pack("<H", 0x0A | (1 << 8))                                                  # move-result v1 (11x: один юнит)
    onc += struct.pack("<H", 0x12 | (2 << 8) | (1 << 12))                                 # const/4 v2, #1 (11n: op|A<<8|B<<12)
    for name in ("setJavaScriptEnabled", "setDomStorageEnabled",
                 "setAllowFileAccessFromFileURLs", "setAllowUniversalAccessFromFileURLs"):
        onc += invoke(0x6E, [1, 2], m[("Landroid/webkit/WebSettings;", name)])
    onc += struct.pack("<HH", 0x1A | (2 << 8), URL)                                 # const-string v2, url
    onc += invoke(0x6E, [0, 2], m[("Landroid/webkit/WebView;", "loadUrl")])        # {v0,v2}
    onc += invoke(0x6E, [0, 0], m[("Landroid/app/Activity;", "setContentView")])  # {v0,v0}
    onc += struct.pack("<H", 0x000E)                                                # return-void
    assert len(onc) % 2 == 0
    oncreate_code = struct.pack("<HHHHII", 3, 2, 2, 0, 0, len(onc) // 2) + bytes(onc)
    code_oncreate_off = p
    p += len(oncreate_code)

    # --- class_data ---
    cd = bytearray()
    cd += uleb(0) + uleb(0) + uleb(1) + uleb(1)     # static fields, instance fields, direct, virtual
    mi = m[("Lru/ekbdrive/MainActivity;", "<init>")]
    mo = m[("Lru/ekbdrive/MainActivity;", "onCreate")]
    cd += uleb(mi) + uleb(0x10001) + uleb(code_init_off)            # <init>: public + constructor
    cd += uleb(mo - mi) + uleb(0x1) + uleb(code_oncreate_off)       # onCreate: public
    class_data_off = p
    p += len(cd)

    map_off = (p + 3) & ~3
    entries = [
        (0x0000, 1, 0),
        (0x0001, n_str, off_str_ids),
        (0x0002, n_typ, off_type_ids),
        (0x0003, n_pro, off_proto_ids),
        (0x0004, 0, off_field_ids),
        (0x0005, n_met, off_method_ids),
        (0x0006, 1, off_class_defs),
        (0x2002, n_str, data_off),
        (0x1001, len(tl_off), tl_start),
        (0x2001, 2, code_init_off),
        (0x2000, 1, class_data_off),
        (0x1000, 1, map_off),
    ]
    map_blob = struct.pack("<I", len(entries)) + b"".join(struct.pack("<HHII", ty, 0, c, o) for ty, c, o in entries)
    file_size = map_off + len(map_blob)

    out = bytearray(file_size)
    struct.pack_into("<8sI20s", out, 0, b"dex\n035\x00", 0, b"\x00" * 20)
    struct.pack_into("<I", out, 32, file_size)
    struct.pack_into("<I", out, 36, header_size)
    struct.pack_into("<I", out, 40, 0x12345678)          # endian_tag
    struct.pack_into("<II", out, 44, 0, 0)                # link
    struct.pack_into("<I", out, 52, map_off)
    struct.pack_into("<II", out, 56, n_str, off_str_ids)
    struct.pack_into("<II", out, 64, n_typ, off_type_ids)
    struct.pack_into("<II", out, 72, n_pro, off_proto_ids)
    struct.pack_into("<II", out, 80, 0, off_field_ids)
    struct.pack_into("<II", out, 88, n_met, off_method_ids)
    struct.pack_into("<II", out, 96, 1, off_class_defs)
    struct.pack_into("<II", out, 104, file_size - data_off, data_off)
    for i, o in enumerate(string_data_off):
        struct.pack_into("<I", out, off_str_ids + 4 * i, o)
    for i, name in enumerate(type_names):
        struct.pack_into("<I", out, off_type_ids + 4 * i, sidx[name])
    for i, (shorty, ret, params) in enumerate(protos):
        struct.pack_into("<II", out, off_proto_ids + 12 * i, sidx[shorty], ret)
        struct.pack_into("<I", out, off_proto_ids + 12 * i + 8, tl_off.get(i, 0))
    for i, (cls, name, pi) in enumerate(methods):
        struct.pack_into("<HHI", out, off_method_ids + 8 * i, t[cls], pi, sidx[name])
    struct.pack_into("<IIIIIIII", out, off_class_defs,
                     MAIN, 0x1, A, 0, 0xFFFFFFFF, 0, class_data_off, 0)
    out[data_off:data_off + sd_size] = blob
    out[tl_start:tl_start + len(tl_blob)] = tl_blob
    out[code_init_off:code_init_off + len(init_code)] = init_code
    out[code_oncreate_off:code_oncreate_off + len(oncreate_code)] = oncreate_code
    out[class_data_off:class_data_off + len(cd)] = cd
    out[map_off:map_off + len(map_blob)] = map_blob
    import zlib
    out[12:32] = hashlib.sha1(bytes(out[32:])).digest()
    struct.pack_into("<I", out, 8, zlib.adler32(bytes(out[12:])) & 0xFFFFFFFF)
    return bytes(out)


def ensure_tools():
    """aapt2, android.jar, keytool — кэш в release/.tools, докачка при отсутствии."""
    os.makedirs(TOOLS, exist_ok=True)
    aapt2 = os.path.join(TOOLS, "aapt2")
    if not os.path.exists(aapt2):
        cand = "/tmp/aapt2pkg/aapt2/bin/Linux/aapt2"
        if not os.path.exists(cand):
            subprocess.run([sys.executable, "-m", "pip", "download", "aapt2", "-d", "/tmp",
                            "--no-deps", "-q"], check=True)
            whl = glob.glob("/tmp/aapt2*.whl")[0]
            zipfile.ZipFile(whl).extractall("/tmp/aapt2pkg")
        shutil.copy(cand, aapt2)
        os.chmod(aapt2, 0o755)
    ajar = os.path.join(TOOLS, "android-29.jar")
    if not os.path.exists(ajar):
        src = "/tmp/android-29.jar"
        if not os.path.exists(src):
            token = subprocess.run(["gh", "auth", "token"], capture_output=True, text=True).stdout.strip()
            tree = subprocess.run(["gh", "api", "repos/Sable/android-platforms/git/trees/HEAD?recursive=1"],
                                  capture_output=True, text=True, check=True).stdout
            import json
            sha = size = None
            for e in json.loads(tree)["tree"]:
                if e["path"] == "android-29/android.jar":
                    sha, size = e["sha"], e["size"]
            subprocess.run(["curl", "-sL", "--max-time", "300",
                            "-H", f"Authorization: token {token}", "-H", "Accept: application/vnd.github.raw",
                            f"https://api.github.com/repos/Sable/android-platforms/git/blobs/{sha}",
                            "-o", src], check=True)
            assert os.path.getsize(src) == size
        shutil.copy(src, ajar)
    try:
        keytool = glob.glob("/usr/local/lib/python3*/dist-packages/jdk4py/java-runtime/bin/keytool")[0]
    except IndexError:
        keytool = None  # для подписи через cryptography ключ keytool не нужен
    return aapt2, ajar, keytool


def build_manifest_apk(aapt2, ajar, workdir, icon_png):
    """aapt2 link → base.apk; возвращает (бинарный манифест, resources.arsc, {res/...: bytes})."""
    mpath = os.path.join(workdir, "AndroidManifest.xml")
    with open(mpath, "w", encoding="utf-8") as f:
        f.write(MANIFEST_XML)
    args = [aapt2, "link", "-o", os.path.join(workdir, "base.apk"),
            "-I", ajar, "--manifest", mpath, "--auto-add-overlay", "--no-version-vectors"]
    if icon_png:
        resdir = os.path.join(workdir, "res", "mipmap-xxxhdpi")
        os.makedirs(resdir, exist_ok=True)
        shutil.copy(icon_png, os.path.join(resdir, "ic_launcher.png"))
        subprocess.run([aapt2, "compile", "--dir", os.path.join(workdir, "res"),
                        "-o", os.path.join(workdir, "res.zip")], check=True)
        args.append(os.path.join(workdir, "res.zip"))
    subprocess.run(args, check=True)
    z = zipfile.ZipFile(os.path.join(workdir, "base.apk"))
    extra = {n: z.read(n) for n in z.namelist() if n.startswith("res/")}
    return z.read("AndroidManifest.xml"), z.read("resources.arsc"), extra


def sign_v1(entries: dict, keystore: str, storepass: str) -> dict:
    """v1 JAR-подпись → {META-INF/MANIFEST.MF, CERT.SF, CERT.RSA}."""
    from cryptography.hazmat.primitives import hashes, serialization
    from cryptography.hazmat.primitives.serialization import pkcs7, pkcs12
    key, cert, _ = pkcs12.load_key_and_certificates(open(keystore, "rb").read(), storepass.encode())
    names = sorted(entries)
    mf = b"Manifest-Version: 1.0\r\nCreated-By: 1.0 (EkbDrive)\r\n\r\n"
    sections = {}
    for n in names:
        dig = base64.b64encode(hashlib.sha256(entries[n]).digest())
        sec = ("Name: %s\r\nSHA-256-Digest: " % n).encode() + dig + b"\r\n\r\n"
        sections[n] = sec
        mf += sec
    sf = (b"Signature-Version: 1.0\r\nCreated-By: 1.0 (EkbDrive)\r\nSHA-256-Digest-Manifest: "
          + base64.b64encode(hashlib.sha256(mf).digest()) + b"\r\n\r\n")
    for n in names:
        sf += sections[n] + b"SHA-256-Digest: " + base64.b64encode(hashlib.sha256(sections[n]).digest()) + b"\r\n\r\n"
    builder = pkcs7.PKCS7SignatureBuilder().set_data(sf).add_signer(cert, key, hashes.SHA256())
    cms = builder.sign(serialization.Encoding.DER,
                       [pkcs7.PKCS7Options.DetachedSignature, pkcs7.PKCS7Options.Binary])
    return {"META-INF/MANIFEST.MF": mf, "META-INF/CERT.SF": sf, "META-INF/CERT.RSA": cms}


def main():
    os.makedirs(OUT, exist_ok=True)
    subprocess.run(["npm", "run", "build"], cwd=ROOT, check=True)
    aapt2, ajar, keytool = ensure_tools()
    workdir = tempfile.mkdtemp(prefix="ekbapk-")
    icon = os.path.join(ROOT, "android/app/src/main/res/mipmap-xxxhdpi/ic_launcher.png")
    manifest_bin, arsc, res_files = build_manifest_apk(
        aapt2, ajar, workdir, icon if os.path.exists(icon) else None)

    dex = build_dex()
    print("classes.dex:", len(dex), "bytes")

    entries = {"AndroidManifest.xml": manifest_bin, "classes.dex": dex, "resources.arsc": arsc}
    entries.update(res_files)
    for base, _, files in os.walk(DIST):
        for fn in files:
            full = os.path.join(base, fn)
            entries["assets/" + os.path.relpath(full, DIST)] = open(full, "rb").read()

    ks = os.path.join(TOOLS, "ekb.p12")
    if not os.path.exists(ks):
        subprocess.run([keytool, "-genkeypair", "-keystore", ks, "-storetype", "PKCS12",
                        "-alias", "ekbdrive", "-keyalg", "RSA", "-keysize", "2048",
                        "-validity", "10000", "-storepass", "ekbdrive", "-keypass", "ekbdrive",
                        "-dname", "CN=EkbDrive, OU=Game, O=EkbDrive, C=FI"],
                       check=True, capture_output=True)
    entries.update(sign_v1(entries, ks, "ekbdrive"))

    if os.path.exists(APK):
        os.remove(APK)
    with zipfile.ZipFile(APK, "w") as z:
        for name, data in entries.items():
            zi = zipfile.ZipInfo(name, date_time=(2026, 1, 1, 0, 0, 0))
            zi.compress_type = zipfile.ZIP_STORED if name == "resources.arsc" else zipfile.ZIP_DEFLATED
            zi.external_attr = 0o644 << 16
            z.writestr(zi, data)
    print("APK:", APK, f"{os.path.getsize(APK)/1e6:.1f} MB, entries: {len(entries)}")
    shutil.rmtree(workdir, ignore_errors=True)


if __name__ == "__main__":
    main()
