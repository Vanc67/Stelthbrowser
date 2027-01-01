# Екатеринбург за рулём

Зимний симулятор вождения 1:1: весь Екатеринбург по картам OpenStreetMap, такси,
радио, снег/метель, день-ночь, пешеходы и трафик. Три платформы из одного кода:
**веб (браузер)**, **ПК (Electron, установщик Windows)** и **Android (APK)**.

![Игра](screenshots/02-drive-day-desktop.png)

## Быстрый старт

```bash
npm install
npm run dev        # веб-версия в браузере (http://localhost:5173)
```

## Сборки

| Что | Команда | Результат |
|---|---|---|
| Веб-версия | `npm run build` | `dist/index.html` + `dist/city/*` (один html, карта рядом) |
| ПК (Windows) | `npm run app` | окно Electron поверх собранной игры |
| ПК — один файл .exe | `npm run exe` | `release/EkbDrive.exe` (~5 МБ, вся игра внутри; распаковывает во %TEMP% и открывает в браузере; собирается через `scripts/make_exe.py` + zig из PyPI) |
| Установщик для ПК | `npm run installer` | `release/EkbDrive-Setup.exe` (нужны makensis, unzip, curl, python3+Pillow) |
| Android-проект | `npm run android` | откроет `android/` в Android Studio |
| **APK** | `npm run apk` | `android/app/build/outputs/apk/release/app-release.apk` |
| APK debug | `npm run apk:debug` | `.../apk/debug/app-debug.apk` |
| Скриншоты игры | `npm run shots` | `screenshots/*.png` (headless Chromium) |

APK собирается через [Capacitor](https://capacitorjs.com/): весь веб-билд и карта
города вкладываются прямо в APK (`android/app/src/main/assets/public`), поэтому
**интернет в игре не нужен**. Для сборки на машине нужны JDK 17+ и Android SDK
(`ANDROID_HOME`), дальше `npm run apk` делает `npm run build && npx cap sync && gradlew assembleRelease`.
Release-подпись по умолчанию — локальный debug-ключ, APK сразу ставится на телефон;
для Google Play задайте свой keystore в `android/app/build.gradle`.
Приложение Landscape, fullscreen, без системных панелей; «назад» = Esc.

## BeamNG.drive 31.5 (ДОП) — отдельная мобильная игра (`com.bimka.dop31`)

В репозитории лежит и вторая игра — «Бимка 31.5 Ultimate Crash Update»
(пакет `com.bimka.dop31`, версия 31.6.1 / vCode 3162 — отдельное приложение, ставится рядом с оригиналом без конфликта подписи; имя на иконке — **BeamNG.drive 31.5 (ДОП)**):

| Что | Где |
|---|---|
| Исходник игры (один html + звуковой архив) | `bimka/www/index.html`, `bimka/www/snd.bin` |
| Android-обвязка (WebView-Bridge, манифест, иконки) | `android-bimka/` |
| Готовый APK | `release/BeamNG.drive-31.6-DOP.apk` (31.6.1: JS транспилирован в es2016 под старые WebView, экран диагностики вместо чёрного экрана, snd.bin через XHR) |
| Копия APK под именем `.png` | `release/BeamNG.drive-31.6-DOP.png` (скачать и переименовать в `.apk`) |
| Смоук-тест игры в headless Chromium | `node scripts/test_bimka.mjs` |

Пересборка APK — без Android SDK, на чистом Python (`pip install cryptography`):

```bash
python3 scripts/make_bimka_apk.py          # → release/BeamNG.drive-31.5-DOP.apk (+ .png копия)
python3 scripts/make_bimka_apk.py --verify release/BeamNG.drive-31.6-DOP.apk
```

Скрипт сам подписывает APK: v1 (JAR) **и** APK Signature Scheme v2 (обязательна
для targetSdk 34 — без неё Android 11+ откажется ставить файл; именно сломанная
v2-подпись была причиной «не устанавливается / показывает код» у ранней сборки).
`resources.arsc` кладётся в zip без сжатия и выровнена на 4 байта. Ключ —
`release/.tools/bimka.p12` (генерируется при первой сборке); пересобранные APK
ставятся поверх прежних. Проверка подписи: `openssl smime -verify -inform DER`
для v1 и встроенный верификатор v2 в самом скрипте.

## Управление

Файл не подписан цифровой подписью — SmartScreen может показать предупреждение:
«Подробнее» → «Выполнить в любом случае».

## Управление

**ПК:** WASD/стрелки — ехать, Пробел — ручник, C — камера, T — такси, M — карта,
H — сигнал, R — на дорогу, E — радио, Esc — меню, F11 — полный экран (в версии для ПК).

**Телефон (сенсорное управление появляется автоматически):**
слайдер ⇄ слева — аналоговый руль (или кнопки ◀ ▶), справа — ГАЗ / ТОРМОЗ / РУЧНИК,
📢 — сигнал; потянуть по экрану — осмотреться; чипы сверху — камера, такси, карта, меню.

## Скриншоты

`npm run shots` — прогоняет собранную игру в headless Chromium (SwiftShader WebGL)
и сохраняет кадры в `screenshots/`: меню и езда на ПК (день/ночь/метель/салон/такси/карта/с высоты)
и на телефоне 844×390 с экранным управлением. В этом песочнице для headless-ретчера
скрипт сам собирает NSS (`scripts/ensure_nss_libs.mjs`).

## Карта города

Готовые данные лежат в `public/city/` (gzip-бинарники, 1 ед. = 1 м):
`c{i}_{j}.bin` — чанки (дома, дороги, деревья, метки), `graph.bin` — дорожный граф
(трафик, навигатор, A*-маршруты), `height.bin` — сетка рельефа, `pois.bin` — названия мест,
`meta.json` — параметры сетки.

Если исходники OSM/SRTM недоступны, глобальные файлы можно **восстановить из чанков**:

```bash
python3 scripts/rebuild_globals.py   # graph.bin + pois.bin + height.bin + чистка meta.json
```

Полная пересборка карты из OpenStreetMap: поменять границы в `scripts/fetch_osm.py`
и центр в `scripts/build_city.py`, затем
`python3 scripts/fetch_osm.py && python3 scripts/build_city.py` (нужны numpy и Pillow).

Иконки (PWA + Android): `python3 scripts/make_icons.py` (нужен Pillow).

Данные карты © участники OpenStreetMap (ODbL). Рельеф: Terrain Tiles (SRTM).

## Обновление 31.6 — «Карьера · ПДД · ОСАГО»

Патчер `scripts/patch_31_6.py` добавляет в игру (автотест `scripts/test_31_6.mjs`, 28 проверок):

- **Профессии**: курьер, таксист, дальнобойщик, автобусник, эвакуаторщик — точки на дорогах,
  оплата 12–95 тыс. ₽ за смену, деньги через игровой `earn`/`pay`;
- **Экзамен на права по ПДД**: теория (18 вопросов, перемешиваются, ≤2 ошибок) + практика
  (3 контрольные точки без превышений); без прав работы закрыты;
- **Штрафы за скорость**: лимиты по ширине дороги (60/90 км/ч), случайные посты ГИБДД каждые ~25 с,
  красная вспышка и сообщение «⚠ Штраф … — превышение …»;
- **ОСАГО**: 30 000 ₽ на 2 дня, без полиса штрафы ×2;
- **Карта жизни**: кошелёк, уровень (3 работы = +1), стаж вождения, история штрафов,
  заработок и 8 достижений;
- **Новая машина «Автовоз «Гигант»»** (4.9 млн ₽, 470 л.с.) — клон фуры под перевозку машин;
- кнопка **«31.6»** в левом верхнем углу + тайл «Карьера 31.6» в меню;
- версия на загрузочном экране — 31.6, APK: versionName 31.6, versionCode 3161.

Все данные — в `localStorage.vmyatina1` → `SAVE.ekb31`; API мода: `window.EKB31`.
Живая веб-версия обновляется тем же файлом (`bimka/www/index.html`).

## Обновление 32.0 — «ВАЗ · 50 машин · Оптимизация»

Патчер `scripts/patch_32_0.py` (автотест `scripts/test_32_0.mjs`, 11/11 ✓):

- **+50 машин** (всего 136): весь ряд АвтоВАЗ — 2101 «Копейка», 2102–2107,
  2108/2109/21099, Ока, 2110–2112, 2113–2115, Калина/Приора/Гранта (седан/хэтч/
  лифтбек), Веста (седан/SW/SW Cross/Sport), XRAY, Нива 2121/4x4 Urban/Legend/
  Travel, Largus (+Cross) — с историческими цветами и ценами; советская классика:
  ГАЗ-21 и ГАЗ-24 «Волга», Москвич-412, ИЖ-2125 «Комби», ЗАЗ-968, РАФ-2203,
  ГАЗель 3302/Next, Соболь, ГАЗ-53, ЗИЛ-130, КамАЗ-5320, ЛиАЗ-677, ПАЗ-3204,
  КАвЗ-685, УАЗ-469 и Патриот. Бренды номерных знаков — индексы BRN (Bizon/Kron/Zarya);
- **оптимизация для телефонов**: на мобильных при первом запуске — облегчённые
  настройки DOP (рендер 80%, без травы/теней/лучей/SSR/AO/bloom, трафик 60%);
- версия 32.0 на загрузке и в меню; APK: versionCode 3164, versionName 32.0.

## Обновление 33.0 — «+1000 машин: иномарки мира»

Патчер `scripts/patch_33_0.py` (автотест `scripts/test_33_0.mjs`, 15/15 ✓):

- **+1000 машин** (всего 1187): 25 брендов × 5 моделей × 8 комплектаций —
  Toyota, Nissan, Honda, Mazda, Mitsubishi, Subaru, Suzuki, Lexus, Hyundai, Kia,
  BMW, Mercedes, Audi, VW, Opel, Porsche, Škoda, Peugeot, Renault, Citroën, Fiat,
  Alfa Romeo, Volvo, Ford, Chevrolet. От BMW E30 и Toyota Corolla 1985 до
  Land Cruiser 200, Camaro, Mustang, Stinger и Solaris 2026 — кузова параметрические
  (седан/хэтч/купе/кабриолет/внедорожник/кроссовер/фургон), у каждой комплектации
  своя мощность и цена, машина до 1995 года помечена ретро;
- бренды номерных знаков: японцы/корейцы → Hiro, немцы → Vega, Škoda → Nord,
  франко-итало-шведы → Corvo, американцы → Rino;
- исправлен счётчик `EKB32` (был до пака — показывал базу), теперь оба счётчика
  `EKB32`/`EKB33` = 1187; лента машин в меню лениво рендерит превью — загрузка 11.5 с;
- версия 33.0 на загрузке и в меню; APK: versionCode 3165, versionName 33.0.

## Обновление 34.0 — «+10000 машин: от ретро до гиперкаров»

Патчер `scripts/patch_34_0.py` (автотест `scripts/test_34_0.mjs`, 18/18 ✓):

- **+10000 машин** (всего 11187): 100 линий × 5 моделей × 20 комплектаций.
  Ретро: Trabant 601, Wartburg 353, VW Retro (Golf Mk1/Mk2 GTI, Käfer, T1 Bulli),
  DKW, NSU, Datsun 510/260Z, Borgward Isabella, Москвич 403/2141, ГАЗ-М20
  «Победа», ГАЗ-13 «Чайка», Citroën DS/2CV, Tatra 603/77;
  спорт: Ferrari (Testarossa, F40, Enzo, SF90), Lamborghini (Miura, Countach,
  Diablo, Urus), McLaren (F1, P1, 720S, Senna), Porsche Classic (930, 928, 356),
  Bugatti (EB110, Veyron, Chiron, Bolide), Koenigsegg, Pagani, Rimac Nevera,
  Toyota Supra, Nissan GT-R R32–R34, BMW M/Alpina/RUF, Mercedes AMG и «Крыло
  чайки», Jaguar, Aston Martin, Rolls-Royce, Bentley, Lotus, TVR; Америка:
  Dodge (Charger, Viper, Demon), Corvette C3–C7, Ford GT40/Bronco, Jeep, Tesla,
  Hummer; а также Lancia Delta, Mini, Land Rover, SEAT, Saab, Daewoo, SsangYong,
  грузовики Scania/Iveco/DAF/Tatra 815 и микро-кар Aixam;
- каждая комплектация: год (1927–2026), мощность и цена растут по спецификации,
  машины до 1995 года — ретро; лента меню строится через DocumentFragment
  (11 тыс. кнопок за раз); V()-клоны с кэшем базовых архетипов;
- счётчики EKB32/EKB33/EKB34 = 11187; версия 34.0 на загрузке и в меню;
- APK: versionCode 3166, versionName 34.0.
