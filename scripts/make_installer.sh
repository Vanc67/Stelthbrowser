#!/bin/bash
# Сборка установщика Windows: bash scripts/make_installer.sh  (нужны makensis, unzip, curl)
set -e
cd "$(dirname "$0")/.."
ROOT=$PWD
VER=33.2.0
ZIP=/tmp/electron.zip
[ -f $ZIP ] || curl -L -o $ZIP https://github.com/electron/electron/releases/download/v$VER/electron-v$VER-win32-x64.zip
npm run build
APP=/tmp/ekb-app
rm -rf $APP && mkdir -p $APP release
unzip -q $ZIP -d $APP
mv $APP/electron.exe $APP/EkbDrive.exe
rm -f $APP/resources/default_app.asar
find $APP/locales -type f ! -name 'ru.pak' ! -name 'en-US.pak' -delete
mkdir -p $APP/resources/app
cp electron/main.cjs $APP/resources/app/
cp -r dist $APP/resources/app/dist
echo '{"name":"ekb-drive","productName":"EkbDrive","version":"1.0.0","main":"main.cjs"}' > $APP/resources/app/package.json
# значок: такси на зимнем фоне
python3 - <<'PY'
from PIL import Image, ImageDraw
im = Image.new("RGBA", (256, 256), (0, 0, 0, 0)); d = ImageDraw.Draw(im)
d.rounded_rectangle((8, 8, 248, 248), 52, fill=(18, 30, 66, 255))
d.polygon([(72, 112), (96, 70), (164, 70), (188, 112)], fill=(251, 191, 36, 255))
d.rounded_rectangle((36, 108, 220, 172), 24, fill=(251, 191, 36, 255))
d.polygon([(88, 108), (104, 82), (156, 82), (170, 108)], fill=(40, 60, 100, 255))
for x in (60, 160): d.ellipse((x, 150, x + 38, 190), fill=(10, 10, 14, 255))
for x, y in ((48, 40), (200, 46), (128, 214), (60, 216), (206, 208)): d.ellipse((x, y, x + 9, y + 9), fill="white")
im.save("/tmp/ekb.ico", sizes=[(16, 16), (32, 32), (48, 48), (256, 256)])
PY
makensis -V2 -INPUTCHARSET UTF8 -DAPPDIR=$APP -DICON=/tmp/ekb.ico "-DOUT=$ROOT/release/EkbDrive-Setup.exe" scripts/installer.nsi
ls -la release
