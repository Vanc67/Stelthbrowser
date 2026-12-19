#!/usr/bin/env bash
# =============================================================================
# tools/build_apk.sh — полная офлайн-сборка NativeCoreX86 (Debug APK)
# =============================================================================
# Канал: kotlinc → d8 → NDK-clang (arm64-v8a + armeabi-v7a) → aapt2 →
#        zipalign (python) → apksigner (keytool debug keystore).
#
# Все инструменты лежат в .cache/ (kotlin-compiler/npm, d8/apksigner/aapt2 из
# TheFatRat, NDK r23-пребилты, android-34.jar, JRE jdk4py). Никакой сети не нужно.
#
# Использование:  bash tools/build_apk.sh
# Артефакт:       NativeCoreX86/app/build/outputs/NativeCoreX86-debug.apk
# =============================================================================
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
NCX="$ROOT/NativeCoreX86"
OUT="$NCX/app/build/outputs"
CLS="$NCX/app/build/classes"
DEX="$NCX/app/build/dex"
SODIR="$NCX/app/build/so"
RES="$NCX/app/build/res.zip"
STAGE="$NCX/app/build/stage"

CACHE="$ROOT/.cache"
export LD_LIBRARY_PATH="$CACHE/sdk-tools${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
# kotlinc/скрипты ищут java в PATH → подставляем нашу JRE
export PATH="$CACHE/toolchain/jdk/jdk4py/java-runtime/bin:$PATH"

NDK="$CACHE/ndk/x/toolchains/llvm/prebuilt/linux-x86_64"
JRE="$CACHE/toolchain/jdk/jdk4py/java-runtime"
KOTLINC="$CACHE/toolchain/kotlin/package/bin/kotlinc"
STDLIB="$CACHE/toolchain/kotlin/package/lib/kotlin-stdlib.jar"
ST="$CACHE/toolchain/androidjar/android-34.jar"
D8="$CACHE/sdk-tools/d8.jar"
AAPT2="$CACHE/sdk-tools/aapt2"
APKSIGNER="$CACHE/sdk-tools/apksigner.jar"

CPP="$NCX/app/src/main/cpp"
SRCJAVA="$NCX/app/src/main/java"
RES_SRC="$NCX/app/src/main/res"
MANIFEST="$NCX/app/src/main/AndroidManifest.xml"
ASSETS="$NCX/app/src/main/assets"

info() { printf '\033[1;34m==>\033[0m %s\n' "$*"; }
die()  { printf '\033[1;31mERROR:\033[0m %s\n' "$*" >&2; exit 1; }

[ -x "$KOTLINC" ] || die "kotlinc не найден: $KOTLINC"
[ -f "$D8" ]      || die "d8.jar не найден: $D8"
[ -f "$ST" ]      || die "android-34.jar не найден: $ST"
[ -x "$AAPT2" ]   || die "aapt2 не найден: $AAPT2"

# --------------------------------------------------------------- 1. тесты C --
if [ "${SKIP_TESTS:-0}" != "1" ]; then
  info "Юнит-тесты движка (gcc, x86_64)"
  mkdir -p "$NCX/app/build/tests"
  gcc -O1 -I "$CPP" -o "$NCX/app/build/tests/test_ncx" \
    "$NCX/tests/test_ncx.c" \
    "$CPP"/nx_common.c "$CPP"/nx_diag.c "$CPP"/nx_cpu.c "$CPP"/nx_lowmem.c \
    "$CPP"/nx_render.c "$CPP"/nx_img.c "$CPP"/nx_iso.c "$CPP"/nx_squash.c \
    "$CPP"/nx_ext4.c "$CPP"/nx_qcow.c "$CPP"/nx_qmp.c "$CPP"/nx_exec.c \
    "$CPP"/nx_container.c "$CPP"/nx_vm.c "$CPP"/nx_engine.c \
    "$CPP"/nx_x86dec.c "$CPP"/nx_arm64enc.c "$CPP"/nx_arm32enc.c \
    "$CPP"/nx_aot.c "$CPP"/nx_hooks.c "$CPP"/nx_gles.c \
    "$CPP"/third_party/miniz/*.c -lpthread -ldl
  "$NCX/app/build/tests/test_ncx" || die "юнит-тесты провалены"
fi

# ---------------------------------------------------------------- 2. Kotlin --
info "kotlinc → classes"
rm -rf "$CLS"; mkdir -p "$CLS"
mapfile -t KT < <(find "$SRCJAVA" -name '*.kt' | sort)
"$KOTLINC" -jvm-target 1.8 -Xlambdas=class -Xstring-concat=inline \
  -cp "$ST" -d "$CLS" "${KT[@]}"
info "d8 → classes.dex"
rm -rf "$DEX"; mkdir -p "$DEX"
find "$CLS" -name '*.class' | sort > "$NCX/app/build/d8.list"
# D8-argfile: каждая строка = один аргумент; .class-файлы и kotlin-stdlib.jar —
# входные данные (их классы попадут в dex), android-34.jar — только --lib.
{
  printf -- '--min-api\n21\n--lib\n%s\n--output\n%s\n' "$ST" "$DEX"
  cat "$NCX/app/build/d8.list"
  printf '%s\n' "$STDLIB"
} > "$NCX/app/build/d8.args"
"$JRE/bin/java" -cp "$D8" com.android.tools.r8.D8 @"$NCX/app/build/d8.args"
[ -f "$DEX/classes.dex" ] || die "classes.dex не создан"

# --------------------------------------------------------------- 3. native --
info "NDK clang: libnativecore.so (arm64-v8a, armeabi-v7a)"
NCX_SRCS=(
  nx_common.c nx_diag.c nx_cpu.c nx_lowmem.c nx_render.c nx_img.c nx_iso.c
  nx_squash.c nx_ext4.c nx_qcow.c nx_qmp.c nx_exec.c nx_container.c nx_vm.c
  nx_engine.c nx_jni.c
  nx_x86dec.c nx_arm64enc.c nx_arm32enc.c nx_aot.c nx_hooks.c nx_gles.c
  third_party/miniz/miniz.c third_party/miniz/miniz_tdef.c
  third_party/miniz/miniz_tinfl.c third_party/miniz/miniz_zip.c
)
build_so() {
  local triple="$1" abi="$2"
  mkdir -p "$SODIR/$abi"
  local srcs=()
  for s in "${NCX_SRCS[@]}"; do srcs+=("$CPP/$s"); done
  "$NDK/bin/clang-12" --target="$triple" --sysroot="$NDK/sysroot" \
    -fuse-ld=lld -shared -fPIC -O2 -I"$CPP" \
    -o "$SODIR/$abi/libnativecore.so" "${srcs[@]}" -llog
  # проверка: ELF + JNI-экспорты (без pipefail-гонок с grep -q/SIGPIPE)
  local hdr dyn sec
  hdr=$(readelf -h "$SODIR/$abi/libnativecore.so")
  [[ "$hdr" == *"DYN (Shared object file)"* ]] || die "$abi: не .so"
  sec=$(readelf -dW "$SODIR/$abi/libnativecore.so")
  [[ "$sec" == *"liblog"* ]] || die "$abi: нет liblog"
  dyn=$(nm -D "$SODIR/$abi/libnativecore.so")
  [[ "$dyn" == *"T JNI_OnLoad"* ]] || die "$abi: нет JNI_OnLoad"
  [[ "$dyn" == *"T Java_com_nativecorex86_NativeBridge_nativeLaunch"* ]] || die "$abi: нет JNI-методов"
}
build_so aarch64-linux-android21 arm64-v8a
build_so armv7a-linux-androideabi21 armeabi-v7a

# --------------------------------------------------------------- 4. aapt2 ---
info "aapt2 compile + link (resources)"
rm -f "$RES" "$STAGE-base.apk"
"$AAPT2" compile -o "$RES" $(find "$RES_SRC" -type f)
"$AAPT2" link -o "$STAGE-base.apk" -I "$ST" \
  --manifest "$MANIFEST" -R "$RES" \
  --min-sdk-version 21 --target-sdk-version 28 --auto-add-overlay \
  --version-code 1 --version-name 1.0-debug

# ------------------------------------------------------- 5. сборка APK (zip) -
info "Сборка APK (zipalign 4/16 вручную)"
mkdir -p "$OUT"
APK="$OUT/NativeCoreX86-debug.apk"
rm -f "$APK"
python3 - "$STAGE-base.apk" "$DEX/classes.dex" "$SODIR" "$ASSETS" "$APK" <<'PY'
import struct, sys, zipfile, os, io

base_path, dex_path, sodir, assets, out_path = sys.argv[1:6]

class AlignedZip:
    def __init__(self, path):
        self.f = open(path, 'wb')
        self.offset = 0
        self.entries = []   # (name, hdr_offset, crc, csize, usize, method)
    def _u16(self, v): return struct.pack('<H', v)
    def _u32(self, v): return struct.pack('<I', v)
    def add(self, name, data, method=zipfile.ZIP_DEFLATED, align=0):
        crc = zlib.crc32(data) & 0xffffffff
        csize = len(data) if method == zipfile.ZIP_STORED else None
        # compressed size: для deflate считаем через zlib
        if method == zipfile.ZIP_DEFLATED:
            import zlib as _z
            co = _z.compressobj(9, _z.DEFLATED, -15)
            cdata = co.compress(data) + co.flush()
        else:
            cdata = data
        name_b = name.encode('utf-8')
        extra = b''
        pad = 0
        if align:
            hdr_off = self.offset
            # размер заголовка: 30 + len(name) + len(extra)
            base = 30 + len(name_b)
            # подберём extra так, чтобы начало данных было выровнено
            need = (align - ((self.offset + base) % align)) % align
            if need:
                # extra field: id (2) + size (2) + payload
                if need < 4:
                    need += align
                extra = struct.pack('<HH', 0xD935, need - 4) + b'\x00' * (need - 4)
        self.entries.append((name, self.offset, crc, len(cdata), len(data), method, extra))
        hdr = (b'PK\x03\x04' + self._u16(20) + self._u16(0) + self._u16(method) +
               self._u16(0) + self._u16(0) + self._u32(crc) + self._u32(len(cdata)) +
               self._u32(len(data)) + self._u16(len(name_b)) + self._u16(len(extra)) +
               name_b + extra)
        self.f.write(hdr)
        self.f.write(cdata)
        self.offset += len(hdr) + len(cdata)
    def close(self):
        import zlib as _z
        cd_start = self.offset
        for (name, off, crc, csize, usize, method, extra) in self.entries:
            name_b = name.encode('utf-8')
            cd = (b'PK\x01\x02' + self._u16(20) + self._u16(20) + self._u16(0) +
                  self._u16(method) + self._u16(0) + self._u16(0) + self._u32(crc) +
                  self._u32(csize) + self._u32(usize) + self._u16(len(name_b)) +
                  self._u16(len(extra)) + self._u16(0) + self._u16(0) +
                  self._u16(0) + self._u32(0) + self._u32(off) + name_b + extra)
            self.f.write(cd)
            self.offset += len(cd)
        eocd = (b'PK\x05\x06' + self._u16(0) + self._u16(0) +
                self._u16(len(self.entries)) + self._u16(len(self.entries)) +
                self._u32(self.offset - cd_start) + self._u32(cd_start) + self._u16(0))
        self.f.write(eocd)
        self.f.close()

import zlib
az = AlignedZip(out_path)

# 1) binary manifest + resources + res из base-APK (копируем как есть)
with zipfile.ZipFile(base_path) as z:
    base_names = z.namelist()
    for n in base_names:
        data = z.read(n)
        if n == 'resources.arsc':
            az.add(n, data, zipfile.ZIP_STORED, align=4096)
        elif n == 'AndroidManifest.xml':
            az.add(n, data, zipfile.ZIP_STORED, align=4)
        else:
            az.add(n, data, zipfile.ZIP_DEFLATED)

# 2) classes.dex
az.add('classes.dex', open(dex_path, 'rb').read(), zipfile.ZIP_DEFLATED)

# 3) native libs — STORED + выравнивание 4096 (для mmap на API<23)
for abi in sorted(os.listdir(sodir)):
    p = os.path.join(sodir, abi, 'libnativecore.so')
    if os.path.isfile(p):
        az.add(f'lib/{abi}/libnativecore.so', open(p, 'rb').read(),
               zipfile.ZIP_STORED, align=4096)

# 4) assets
for root, _, files in os.walk(assets):
    for fn in sorted(files):
        full = os.path.join(root, fn)
        rel = os.path.relpath(full, assets)
        az.add('assets/' + rel.replace(os.sep, '/'), open(full, 'rb').read(),
               zipfile.ZIP_DEFLATED)

az.close()
print('apk written:', out_path, os.path.getsize(out_path), 'bytes')
PY

# ------------------------------------------------------------ 6. подпись ----
info "debug keystore + apksigner (v1+v2)"
KS="$ROOT/.cache/debug.keystore"
if [ ! -f "$KS" ]; then
  "$JRE/bin/keytool" -genkeypair -keystore "$KS" -storepass android -keypass android \
    -alias androiddebugkey -keyalg RSA -keysize 2048 -validity 10000 \
    -dname "CN=Android Debug,O=Android,C=US"
fi
"$JRE/bin/java" -cp "$APKSIGNER" com.android.apksigner.ApkSignerTool sign \
  --ks "$KS" --ks-pass pass:android --key-pass pass:android \
  --out "$APK.signed" "$APK"
mv "$APK.signed" "$APK"
"$JRE/bin/java" -cp "$APKSIGNER" com.android.apksigner.ApkSignerTool verify -v "$APK"

# ------------------------------------------------------- 7. финальная проверка
info "Проверка содержимого APK"
python3 - "$APK" <<'PY'
import zipfile, sys, os
apk = sys.argv[1]
z = zipfile.ZipFile(apk)
names = z.namelist()
need = ['AndroidManifest.xml', 'resources.arsc', 'classes.dex',
        'lib/arm64-v8a/libnativecore.so', 'lib/armeabi-v7a/libnativecore.so']
ok = True
for n in need:
    present = n in names
    print(('  ok  ' if present else '  MISSING ') + n)
    ok = ok and present
# JNI-символы внутри .so
import subprocess, tempfile
for abi in ('arm64-v8a', 'armeabi-v7a'):
    data = z.read(f'lib/{abi}/libnativecore.so')
    with tempfile.NamedTemporaryFile(suffix='.so', delete=False) as tf:
        tf.write(data); path = tf.name
    out = subprocess.run(['readelf', '-dW', path], capture_output=True, text=True).stdout
    print(f'  {abi}: {len(data)} bytes, NEEDED liblog={"liblog" in out}')
    os.unlink(path)
size = os.path.getsize(apk)
print(f'APK: {apk} ({size} bytes = {size/1024/1024:.2f} MiB)')
sys.exit(0 if ok else 1)
PY

info "ГОТОВО: $APK"
