#!/usr/bin/env python3
"""Собирает од-файловый EkbDrive.exe для Windows прямо из этого репозитория.

В песочнице нет Electron-бинарника (github release assets недоступны), поэтому
exe делается как SFX-лаунчер: zig cc компилирует scripts/launcher.c в
настоящий PE (x86_64-windows), а к нему дописывается zip (STORE, без сжатия)
со всей собранной игрой dist/. На Windows двойной клик → игра распаковывается
в %TEMP%\\EkbDrive и открывается в браузере (WebGL2).

Запуск:  python3 scripts/make_exe.py            # полный цикл (npm run build + exe)
          python3 scripts/make_exe.py --test   # только проверка SFX-логики на Linux
Выход:    release/EkbDrive.exe
"""
import os, shutil, struct, subprocess, sys, zipfile

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
DIST = os.path.join(ROOT, "dist")
OUT = os.path.join(ROOT, "release")
EXE = os.path.join(OUT, "EkbDrive.exe")
LAUNCHER = os.path.join(ROOT, "scripts", "launcher.c")


def build_web():
    subprocess.run(["npm", "run", "build"], cwd=ROOT, check=True)


def make_zip_stored() -> str:
    zp = os.path.join(OUT, "game.zip")
    os.makedirs(OUT, exist_ok=True)
    with zipfile.ZipFile(zp, "w", zipfile.ZIP_STORED) as z:
        for base, _, files in os.walk(DIST):
            for fn in files:
                full = os.path.join(base, fn)
                arc = os.path.relpath(full, DIST)
                z.write(full, arc)
    return zp


def make_icon() -> str:
    """Иконка exe (Pillow): зимнее такси, как в make_icons.py."""
    from PIL import Image, ImageDraw
    s = 256
    im = Image.new("RGBA", (s, s), (11, 16, 32, 255))
    d = ImageDraw.Draw(im)
    d.rounded_rectangle((s*0.14, s*0.42, s*0.86, s*0.66), int(s*0.09), fill=(251, 191, 36, 255))
    d.polygon([(s*0.28, s*0.44), (s*0.375, s*0.28), (s*0.66, s*0.28), (s*0.75, s*0.44)], fill=(251, 191, 36, 255))
    d.rounded_rectangle((s*0.43, s*0.20, s*0.59, s*0.29), int(s*0.03), fill=(251, 191, 36, 255))
    d.rectangle((s*0.455, s*0.225, s*0.565, s*0.265), fill=(18, 30, 66, 255))
    d.polygon([(s*0.345, s*0.44), (s*0.405, s*0.315), (s*0.645, s*0.315), (s*0.70, s*0.44)], fill=(40, 60, 100, 255))
    for cx in (0.27, 0.73):
        d.ellipse((s*cx-s*0.075, s*0.60, s*cx+s*0.075, s*0.75), fill=(10, 10, 14, 255))
    for fx, fy, fr in [(0.19, 0.16, 0.035), (0.78, 0.12, 0.028), (0.5, 0.86, 0.03)]:
        d.ellipse((s*fx-s*fr, s*fy-s*fr, s*fx+s*fr, s*fy+s*fr), fill="white")
    ico = os.path.join(OUT, "ekb.ico")
    im.save(ico, sizes=[(16, 16), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)])
    return ico


def compile_launcher(icon: str | None) -> str:
    """zig cc → настоящий Windows PE."""
    zig = [sys.executable, "-m", "ziglang"]
    base = os.path.join(OUT, "EkbDrive-launcher.exe")
    cmd = zig + ["cc", "-target", "x86_64-windows-gnu", "-O2", "-static",
                 "-o", base, LAUNCHER, "-lshell32"]
    # иконка через .res, если есть windres из mingw — иначе без иконки
    res = None
    try:
        import glob
        windres = glob.glob(os.path.expanduser("~/.npm/**/windres*"), recursive=True)
        windres = [w for w in windres if os.path.isfile(w)][0]
        rc = os.path.join(OUT, "icon.rc")
        with open(rc, "w") as f:
            f.write('1 ICON "%s"\n' % icon.replace("\\", "\\\\"))
        res = os.path.join(OUT, "icon.res")
        subprocess.run([windres, rc, "-O", "coff", "-o", res], check=True)
        cmd = cmd[:-2] + [res, "-lshell32"]
    except Exception:
        pass
    subprocess.run(cmd, check=True)
    return base


def append_zip(exe: str, zp: str) -> None:
    with open(exe, "ab") as f:
        with open(zp, "rb") as z:
            shutil.copyfileobj(z, f, 1 << 20)


def verify(exe: str) -> None:
    data = open(exe, "rb").read()
    assert data[:2] == b"MZ", "not a PE exe"
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    assert data[pe:pe+4] == b"PE\x00\x00", "no PE signature"
    # EOCD в хвосте; zipBase — начало zip внутри файла
    idx = data.rfind(b"PK\x05\x06")
    assert idx > 0, "no EOCD"
    n = struct.unpack_from("<H", data, idx + 10)[0]
    cd_size = struct.unpack_from("<I", data, idx + 12)[0]
    cd_off = struct.unpack_from("<I", data, idx + 16)[0]
    zip_base = idx - cd_size - cd_off
    assert zip_base > 0
    p, names = cd_off, []
    while p < cd_off + cd_size:
        off = zip_base + p
        assert struct.unpack_from("<I", data, off)[0] == 0x02014b50
        nlen, xlen, clen = struct.unpack_from("<HHH", data, off + 28)
        method = struct.unpack_from("<H", data, off + 10)[0]
        assert method == 0, "zip must be STORED"
        names.append(data[off+46:off+46+nlen].decode())
        p += 46 + nlen + xlen + clen
    assert "index.html" in names and any(n.startswith("city/") for n in names)
    print(f"OK: PE exe {len(data)/1e6:.1f} MB, zip entries: {len(names)}, index.html + city/ на месте")


def test_sfx_logic() -> None:
    """Компилируем launcher.c под Linux и проверяем, что SFX-логика распаковывает zip."""
    test = os.path.join(OUT, "EkbDrive-test")
    subprocess.run(["gcc", "-O1", "-o", test, LAUNCHER], check=True)
    zp = make_zip_stored()
    with open(test, "ab") as f:
        with open(zp, "rb") as z:
            shutil.copyfileobj(z, f, 1 << 20)
    r = subprocess.run([test], cwd=OUT, capture_output=True, text=True)
    print(r.stdout.strip() or r.stderr.strip())
    idx = os.path.join(OUT, "ekb-extract-test", "index.html")
    assert os.path.exists(idx) and os.path.getsize(idx) > 100000, "index.html не распаковался"
    assert os.path.exists(os.path.join(OUT, "ekb-extract-test", "city", "meta.json"))
    print("SFX extraction test OK")


def main():
    if "--test" in sys.argv:
        os.makedirs(OUT, exist_ok=True)
        test_sfx_logic()
        return
    build_web()
    os.makedirs(OUT, exist_ok=True)
    zp = make_zip_stored()
    icon = make_icon()
    launcher = compile_launcher(icon)
    append_zip(launcher, zp)
    verify(launcher)
    os.replace(launcher, EXE)
    print("Готово:", EXE)


if __name__ == "__main__":
    main()
