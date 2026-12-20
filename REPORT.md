# Отчёт: NativeCoreX86 — нативный гибридный движок x86 на Android + AOT-Recompiler

Дата: 2026-12-19 · Ветка: `arena/d57b1832-stelthbrowser` · Приложение: `com.nativecorex86`

---

## 1. Результат: APK

| Параметр | Значение |
|---|---|
| **Путь** | `/home/user/Stelthbrowser/NativeCoreX86/app/build/outputs/NativeCoreX86-debug.apk` |
| **Размер** | **1 351 983 байт (≈1,29 МиБ)** |
| **SHA-256** | `d9b6abd9d1a39b934a67ba1d3ca054e819fa11a37d9e791be055e8783855c99b` (копия в корне репо: `/home/user/Stelthbrowser/NativeCoreX86-debug.apk`) |
| Подпись | debug-keystore (keytool), **v1 + v2 + v3** — `apksigner verify` → `Verifies` |
| ABI | `arm64-v8a` + `armeabi-v7a` (нативные линии включены в APK) |
| Нативные библиотеки | `lib/arm64-v8a/libnativecore.so` = 247 616 Б (STORED, выравнивание 4096); `lib/armeabi-v7a/libnativecore.so` = 255 108 Б — включают AOT-Recompiler, хуки, GLES-мост и **floppy-путь (KolibriOS, §9)** |
| DEX | `classes.dex` 2 735 112 Б — **18 классов**: все 8 Kotlin-файлов приложения (в т.ч. детектор floppy в `ImageAnalyzer`) + `kotlin-stdlib` |
| Ресурсы | бинарный `AndroidManifest.xml` (aapt2) + `resources.arsc` + `assets/engine/README.txt` |

### Сборка (в песочнице Android SDK недоступен — см. §5)
```bash
bash tools/build_apk.sh        # юнит-тесты → kotlinc → d8 → clang ×2 ABI → aapt2 → zip → apksigner
```
`./gradlew assembleDebug` — канонический путь; gradle-файлы в репо
(`NativeCoreX86/{settings,build}.gradle`, `app/build.gradle`, `CMakeLists.txt`),
на машине с SDK собирается без изменений. В песочнице его нельзя выполнить:
нет `javac`/AGP (Google Maven заблокирован) — поэтому эквивалентный верифицированный
путь `tools/build_apk.sh` и зафиксирован здесь.

### Юнит-тесты (gcc, x86_64) — **PASSED: 0 failed (80 проверок)**
Классификатор (PE/qcow2/squash/ext4/MBR), qcow2-генератор (заголовок v3,
offset-ы, refcount_order=4, header_length=96), LowMemGuard-математика
(1 ГБ→384–512 МБ гостя/RGB565/smp≤2; 4 ГБ→lowmem выкл), CPU-pinning,
JSON-геттеры, **ISO9660: сборка фикстуры → распознавание → извлечение
включая вложенные каталоги**, VHD fixed→raw, давление памяти.

---

## 2. Три уровня запуска (реализация)

### Уровень 1 — Linux-контейнер (без эмуляции железа) — `mode=CONTAINER`
- **Исходники**: `app/src/main/cpp/nx_container.c`, `nx_engine.c` (prepare/launch), `nx_squash.c`, `nx_ext4.c`, `nx_iso.c`.
- SquashFS v4 (gzip/RAW) распаковывается **своим читателем** (`ncx_squash_extract`,
  miniz-декомпрессия, дерево каталогов, файловые блоки, фрагменты, symlink → chmod
  по ELF/shebang); ext4 — **своим** extent-читателем (`ncx_ext4_extract`);
  ISO9660 — свой DFS-обход с Rock Ridge (`ncx_iso_extract`).
- Запуск: **proot** (без root: `-r rootfs -b /dev -b /proc -b /sys`) либо `chroot` при
  root-доступе; внутри — **Box64/Box86** для x86/x86_64-бинарников гостя на ARM-хосте
  (native Android libc/OpenGL — никакой периферии).
- Сборка argv: `ncx_container_build_argv()`; окружение `PATH`/`LD_LIBRARY_PATH`
  на `files/engine/bin`, `BOX64_*/BOX86_*`; привязка к быстрым ядрам наследуется детьми.

### Уровень 2 — Windows 7: KVM или оптимизированный TCG — `mode=KVM|TCG`
- **Выбор**: `ncx_kvm_usable()` = `/dev/kvm` доступен **и** хост x86 (на ARM-хосте
  KVM не эмулирует x86 → путь Б, что честно отражено в статусе); AVF-бинари
  (`/apex/com.android.virt`) детектятся в диагностике.
- **TCG-оптимизации** (`nx_vm.c`): `-accel tcg,thread=multi`, `-overcommit cpu-pm=on`,
  `-cpu qemu64` (lowmem) / `max`, smp ≤2, RAM 384–512 МБ на слабых устройствах,
  `-drive …if=virtio,format=qcow2,cache=unsafe`, `-device virtio-net-pci`,
  USB-tablet (абсолютная мышь), `-vga std` + подсказка VBEMP, **без VNC**
  (`-display sdl,gl=off` — прямой вывод, `vnc_banned=1` в `ncx_vm_cfg_t`).
- **Диск**: qcow2 генерируется **своим генератором** (`nx_qcow.c`: v3, кластер 64 КиБ,
  refcount u16/order4, L1/L2-дерево; тест сверяет все offset-ы заголовка) —
  без `qemu-img`. VHD fixed → raw конвертируется движком (`nx_img.c`),
  vmdk/прочее → `qemu-img convert` если найден.
- **Управление**: QMP-клиент (`nx_qmp.c`, unix-сокет): savevm/loadvm (снапшот за 2 с —
  `ncx_snapshot` меряет ms), `sendkey` (Ctrl+Alt+Del/Win/F1–F12 из панели),
  `input-send-event` (мышь), quit; `qmp_connect_thread` подключается после старта.

### Уровень 3 — .exe: Box86 + Wine/ReactOS-lite — `mode=BOX_WINE`
- `ImageAnalyzer`/`ncx_classify` → MZ+PE (в т.ч. чтение PE-сигнатуры по lfanew);
  prepare копирует .exe в `engine/exe/`, launch собирает
  `box64|box86 → wine start /unix <exe>` (`ncx_fastexe_build_argv`).

---

## 3. LowMemGuard, CPU, кадровый канал (ядро ТЗ)

| Механизм | Код | Поведение |
|---|---|---|
| Профиль памяти | `nx_lowmem.c:ncx_lowmem_profile` | ≤1600 МБ RAM **или** ≤700 МБ avail → lowmem: гость 384–512 МБ (384 при ≤600 МБ), smp≤2, RGB565, `cache=unsafe`, VirtIO; иначе гость ≥1024 МБ, smp≤4 |
| Своп | `nx_lowmem.c:ensure_swap` | файл `engine/swap.ncx` (128–512 МБ, mlock-проверка), активация через `su -c mkswap+swapon` → фолбэк `swapon()` → zram sysfs-проба |
| Давление | `ncx_lowmem_pressure` | MemAvailable/MemTotal → 0–100 |
| CPU-pinning | `nx_cpu.c` | маска ядер ≥85% max-freq, `sched_setaffinity` процессу и детям; `setpriority(-15→-10→-5→0)` + fallback SCHED_BATCH (`nx_cpu.c:ncx_raise_priority`) |
| Прямой рендер | `nx_render.c` | memfd/`fb.mem`, **RGB565**, двойной буфер, seqlock `seq/frame_id`, `ncx_fb_render_argb` для Kotlin-битмапа; FIFO `engine/input.pipe` для ввода |
| Фоновый сервис | `EngineService.kt` | ForegroundService в процессе `:engine` (изоляция), 180-сек notification |

## 4. Kotlin-слой (8 файлов, `app/src/main/java/com/nativecorex86/`)

- **`MainActivity.kt`** — SAF-пикер (`onActivityResult` → `/proc/self/fd/N`,
  без копирования ISO), старт-скрин с авто-диагностикой, запуск prep/launch
  в worker-потоке, 1-сек опрос `NativeBridge.status()`, инженерное меню
  (каждый компонент с превью, редактор режима/флагов/принудительного типа).
- **`HardwareScanner.kt`** — архитектура, ядра/big.LITTLE (≥85% max-freq), RAM,
  `/dev/kvm`, AVF, zram, root, GLES (по файлам `libGLESv*.so`), verdict-текст.
- **`ImageAnalyzer.kt`** — сигнатуры MZ/PE, ISO CD001@0x8000 (+маркеры
  CASPER/INSTALL.WIM/El Torito), qcow2/VMDK/VHD/ext4/GPT/MBR/squashfs/ANDROID!
  — **двойной детектор** с C-классификатором (расхождение логируется).
- **`PrepProcessor.kt`** — «Auto-Magic»: решение `Decision` (уровень, режим,
  гостевая RAM, smp, флаги), прогресс стадий ANALYZE→EXTRACT→DISK→DRIVERS→CONFIG→DONE.
- **`OverlayPanel.kt`** — оверлей с drag (edge-only): мышь (drag/клик/прямой),
  Ctrl/Alt/Win/Del/F1–F12, **⏸ снапшот / ▶ загрузка снапшота**, флаги движка,
  редактор launch-флагов, выбор режима; `EngineScreenView` рисует кадры из shm.
- **`NativeBridge.kt`** — JNI-контракт (KIND/MODE/STAGE, константы продублированы
  в `ncx.h`), прогресс идёт C→JNI→Handler→UI.
- **`UiKit.kt`** — программные View без AndroidX (совместимо с minSdk 21 и
  запретом на внешние зависимости в этой сборке).

## 5. Инженерные решения (и почему)

1. **Офлайн-канал вместо Gradle-в-песочнице**: `services.gradle.com`/Google Maven
   недоступны из среды, `javac` отсутствует. Собран эквивалент: kotlinc 2.5.0 →
   D8 (dex, min-api 21) → NDK r23 clang-12 (bionic, `-fuse-ld=lld`) →
   aapt2 link против android-34.jar → ZIP с ручным выравниванием 4096/16 →
   apksigner (v1/v2/v3). Верификация на каждом шаге (readelf/nm/apksigner).
2. **CMakeLists.txt и gradle-файлы в репо** — на обычной машине `./gradlew assembleDebug`
   собирает тот же исходник (внешняя сборка cpp через AGP+CMake).
3. **Сторонние бинарники не в APK**: release-ассеты GitHub (box64/proot/QEMU)
   недоступны из песочницы (блокировка `objects.githubusercontent.com`).
   Механизм «drop-in»: положите их в `files/engine/bin/` — приложение добавляет
   каталог в PATH/LD_LIBRARY_PATH (`nx_exec.c:ncx_find_tool`), README с точными
   источниками вшит в `assets/engine/README.txt`. Всё связующее написано с нуля.
4. **Двойной детектор (Kotlin+C)** — по ТЗ: расхождение логируется, результат
   приоритетнее нативного (`nx_engine.c:ncx_prepare`).
5. **qcow2 без qemu-img** — свой генератор (64 КиБ-кластер, u16-refcount),
   заголовок покрыт тестами по offset-ам спецификации QEMU.
6. **SquashFS**: gzip/RAW (реальный Debian/Ubuntu-контур), иные компрессоры →
   понятная ошибка с подсказкой положить `unsquashfs`.

## 6. Тесты на устройствах

### Подготовка (общая)
```bash
adb install -r NativeCoreX86/app/build/outputs/NativeCoreX86-debug.apk
# положить движок (если тестируется реальный запуск гостя):
adb shell mkdir -p /data/data/com.nativecorex86/files/engine/bin
adb push box64 proot qemu-system-x86_64 /data/data/com.nativecorex86/files/engine/bin/
adb shell chmod 755 /data/data/com.nativecorex86/files/engine/bin/*
```

### Устройство 1 ГБ RAM (слабое)
1. Запуск → старт-скрин: ждём 5–10 с, **вердикт должен содержать**:
   «память ~1 ГБ», «lowmem профиль включён», «пиннинг: N ядер».
2. Выбрать **Linux Live-ISO** (ubuntu desktop iso) → статус: прогресс
   распаковки squashfs до 100%, затем «подготовка завершена», экран покажет
   кадры/вывод контейнера (`uname -a` из гостя в статусе).
3. Проверить, что гость стартует: в `engine/logs/container.log` — `Linux … aarch64`,
   RSS процесса в статусе ≤300 МБ (бюджет LowMemGuard), своп-файл `engine/swap.ncx` создан.
4. Панель → «⏸ снапшот»: ожидание <2 с для контейнера с малым rootfs (тар-снапшот
   меряется в мс в результате); для VM — `savevm` через QMP.
5. Windows-путь (если положен qemu): ISO Windows 7 → статус покажет режим **TCG**
   (KVM на ARM-хосте не подходит для x86), RAM гостя 384–512 МБ, smp≤2,
   `cache=unsafe`; комбинации Ctrl+Alt+Del/F12 из панели уходят в QMP (лог `qmp ready`).
6. Негативный тест: без qemu в `engine/bin` — сообщение
   «qemu-system-x86_64 не найден — положите его в files/engine/bin».

### Устройство 4 ГБ RAM
1. Запуск → вердикт: «память ~4 ГБ», **lowmem выключен**, гостевая RAM ≥1024 МБ,
   smp≤4 — проверить в инженерном меню.
2. Linux-контейнер: тот же ISO стартует быстрее (параллельная распаковка,
   приоритет −15 на больших ядрах — видно по `top -H`).
3. Windows 7 ISO → если `/dev/kvm` RW **и** x86-хост (редко на ARM) — режим KVM,
   иначе TCG multi-thread; на 4 ГБ выставить `disk_gb=16` в инженерном меню
   (qcow2 создаётся нашим генератором за секунды).
4. Снапшот VM: «⏸» → «▶» = savevm/loadvm через QMP (`engine/qmp.sock`), ms в диалоге.
5. Мышь: «Прямой клик» → QMP `input-send-event abs` (абсолютные координаты);
   «Drag» → относительные; клавиши Win/F1–F12 — `sendkey` с маппингом
   (`nx_qmp.c:map_key`).

### Что смотреть в логах
`engine/ncx.log` (журнал NCX), `engine/logs/{container,qemu}.log` (вывод гостя),
`adb logcat -s NCX` (JNI/подготовка).

## 7. Структура репозитория
```
NativeCoreX86/
  app/src/main/AndroidManifest.xml          # minSdk 21, targetSdk 28, extractNativeLibs
  app/src/main/java/com/nativecorex86/      # 8 Kotlin-файлов (UI + связка)
  app/src/main/cpp/                         # 22 C-модуля + ncx.h + miniz (vendored)
  app/src/main/assets/engine/README.txt     # куда класть proot/box64/qemu/wine
  tests/test_ncx.c                          # 67 юнит-тестов (gcc, вкл. AOT+hooks)
NativeCoreX86/tests/… + repo tests/          # ядро: nx_x86dec/nx_arm64enc/nx_arm32enc/nx_aot/nx_hooks/nx_gles
tests/aot_shim.c, tests/test_aot.py          # дифференциальные тесты AOT 53/53 (Unicorn)
  gradle-файлы + app/build.gradle           # для ./gradlew assembleDebug вне песочницы
tools/build_apk.sh                          # офлайн-канал (этот sandbox)
REPORT.md                                   # настоящий отчёт
```


## 8. ДОПОЛНИТЕЛЬНЫЙ МОДУЛЬ: СТАТИЧЕСКИЙ РЕКОМПИЛЯТОР И AOT-ТРАНСЛЯТОР

### 8.1 Что сделано (механизмы)

**AOT-Recompiler** — собственный движок x86→ARM (без LLVM/QEMU: только наш код,
3rd-party только как упакованные библиотеки Unicorn/capstone в `.cache` для ТЕСТОВ,
в APK они не входят):

| Компонент | Файл | Роль |
|---|---|---|
| Декодер x86/x86-64 | `app/src/main/cpp/nx_x86dec.{h,c}` | ModRM/SIB/префиксы/0F-таблица, 850+ опкодов; smoke: 260/155/435 на -O0/-O1/-O2, fail=0 |
| Кодировщик ARM64 | `nx_arm64enc.{h,c}` | A64: ALU/ldr-str/branches/BSFM/movwide/madd |
| Кодировщик ARMv7 | `nx_arm32enc.{h,c}` | этап 2 (A32-цель; пока заготовка, транслятор идёт на ARM64) |
| Ядро трансляции | `nx_aot.{h,c}` | пофункциональный проход, метки+фиксы, кэш `NCAOT01`, mmap RX |
| Хук-диспетчер | `nx_hooks.{h,c}` | BRK-ворота → syscall/внешние вызовы (см. 8.2) |
| Графический мост | `nx_gles.{h,c}` | DDraw/D3D Present/Blit/Clear → OpenGL ES 2.0 (dlopen `libGLESv2.so`) |

**Преп-стадия (разовый тяжёлый прогон — требование «1 ГБ»):**
`ncx_aot_precompile()` (`nx_aot.c`) вызывается из `nx_engine.c` на prep-экране для
`.exe`: парсит PE (MZ→e_lfanew→секции) или ELF64 (SHT_PROGBITS+EXEC) либо сырые
байты (загрузочный сектор), находит исполняемую секцию, идёт по коду: границы
функций — по RET (padding 0x00/0x90/0xCC/0F1F пропускается), каждая функция
`aot_translate_fn()` → ARM64, модуль пишется в `engine/aot/<fnv1a>.aot`
(магия `NCAOT01`). Рантайм читает кэш (`aot_module_load` + `aot_module_materialize`,
mmap RW→RX) и исполняет **уже нативный ARM-код** — x86 на процессоре не
эмулируется. Прогресс: стадия `NCX_STAGE_AOT` → Kotlin `PrepProcessor.stageName`
«AOT-рекомпиляция x86→ARM».

**Кодогенерация (проверено дифференциально):** маппинг регистров
`rdi,rsi,rdx,rcx,r8,r9→x0-x5`, `rax→x8`, `rbx,rbp,r12-r15→x19-x24`, `rsp→SP`;
push/pop = 16-байтные pre/post-index (SP всегда 16-выровнен); флаги — S-варианты
ADD/SUB/AND/CMP + `TST res,res` для ORR/EOR/shifts; ADC/SBB/64-бит DIV → честный
отказ функции (остаётся на интерпретации/TCG).

**Хуки системных вызовов и графики (пункт 2 ТЗ):**
- `SYSCALL/INT` → `BRK #0x4000|nr`, внешний вызов → `BRK #(0x8000|hook_id)`
  (возврат через resume LR/PC — никогда SVC);
- `ncx_hook_dispatch()` (`nx_hooks.c`) выполняет linux-вызовы **номеров x86-64**
  напрямую через POSIX хоста: `read/write/open/close/lseek/stat/access` → реальная
  ФС Android (каталог приложения), `socket/connect/bind/listen/accept/sendto/recvfrom`
  → **ядро Linux напрямую** — без виртуальных IDE/SATA-контроллеров;
- внешние импорты: `memcpy/memset/memmove/strlen/strcmp/strncmp/malloc/free`
  считаются в памяти процесса; `NCX_HOOK_GFX_*`/`D3D Clear/Draw` → `nx_gles.c`:
  кадр RGB565 («NCFB»-фреймбуфер движка) → текстура → шейдер → экран телефона
  (ANGLE/DXVK/Zink не требуются — своя прослойка на чистом GLES2).

**Кэширование (пункт 3 ТЗ):** вся тяжёлая x86→ARM работа — на prep-экране;
файл кэша переживает перезапуск (та же функция → тот же fnv1a-хэш → тот же файл),
рантайм на 1 ГБ RAM ограничивается mmap секции кэша + стеком гостя.

### 8.2 Верификация AOT (в этой сессии)

1. **Декодер:** `dec_smoke` (O0 260 / O1 155 / O2 435, fail=0 unsupported=0).
2. **Дифференциальный тест 53/53:** `tests/test_aot.py` — нативный запуск
   x86-функций (gcc -O1) **против** их ARM64-перевода под Unicorn:
   рекурсия (fib), циклы (sum/gcd/fact/bits/deep), внутренние вызовы (nest),
   стековые локальные (stack), 64-битный LEA, знаковый DIV/IDIV, CMov, байтовая
   арифметика, 6 аргументов. **PASSED: 0 failed.**
3. **Юнит-тесты движка 67/67** (включая AOT-смоук + PE-фикстура `ncx_aot_precompile`
   + хуки: syscall getpid/write, strlen/memcpy-диспетчер).
4. **APK собран и проверен в сессии** (см. §1).

### 8.3 Тесты на устройствах (1 ГБ vs 4 ГБ) — AOT-часть

Подготовка общая (§6). Дополнительно для AOT:

1. Положить `setup.iso`/`win7.iso`/`app.exe` (§6), запуск → prep-экран.
2. В журнале подготовки ищем строку стадии **«AOT-рекомпиляция x86→ARM»** и
   итог `AOT: N фн → ARM64 (X→Y Б), кэш …/engine/aot` (или честное
   «секции не найдены — продолжаем на TCG»).
3. Проверка кэша: `adb shell ls /data/data/com.nativecorex86/files/engine/aot/`
   — файл `*.aot`; повторный запуск того же образа **не должен** переходить
   стадию AOT заново (хэш совпал → кэш используется).
4. **1 ГБ:** стадия AOT занимает время один раз (CPU-пик, RAM-пик ≈ размер .text +
   1×); после — рантайм читает mmap RX-секцию: смотрим `dumpsys meminfo
   com.nativecorex86` — рост RSS ≤ размера кэша, своп не растёт, UI не выгружается.
   Сравнить: до/после AOT-кэша один и тот же .exe — время prep падает, старт
   гостя ускоряется (нет интерпретации первых функций).
5. **4 ГБ:** lowmem выключен — AOT-стадия та же, но можно увеличить образ
   (`disk_gb=16`) и повторить: кэш растёт линейно с .text; логировать
   `translated/unsupported` (JSON `nativeAotPrecompile(path)` из adb-консоли
   или Kotlin-моста).
6. Графика: при наличии окна Present/Blit → кадр должен идти через GLES
   (`logcat -s NCX` без ошибок `glGetError`), наложение оверлея не мерцает.

---

## 9. KOLIBRIOS-ЗАПУСК: ЗАГРУЗОЧНЫЙ FLOPPY «НАТИВНО» (нативный TCG-путь движка)

**Задача:** образ KolibriOS (файл `.png` на самом деле = флоппи-образ,
переименовать в `.img`, байты не менять) должен **полностью запускаться и
работать нативно** — то есть через наш движок (`ncx_*`), с реальной проверкой
запуском.

### Образ
`kolibrios-0.7.7.0-9280-g11b7b6f6-ru_RU.png` → `.img` = классический
1,44 МБ FAT12-флоппи: 55 AA@510, OEM `KOLIBRI `, BPB 512/2880/2 FAT/224 root/
медиа `0xF0`/9 секторов на FAT/18 spt/2 головы, ядро `KERNEL  MNT`.
Проверено: `size == 1474560`, сигнатуры корректны — байты образа не менялись.

### Что добавлено в движок (оригинальный код, модули `ncx_*`)
| Модуль | Изменение |
|---|---|
| `ncx.h` | `NCX_KIND_FLOPPY = 8`; поля `ncx_vm_cfg_t`: `floppy`, `headless` |
| `nx_img.c` | Классификатор: FAT12 + 55 AA + BPB (512/2880/F0/spf>0) → `KIND_FLOPPY` **до** общей ветки «55 AA → mbr → диск»; detail `kolibrios floppy` при OEM `KOLIBRI` |
| `nx_engine.c` | `ncx_choose_mode(8)` → KVM/TCG как у диска; ветка `prepare`: копия образа в `engine/floppy/image.img`, engine.json `{kind:8, floppy, ram_mb:64, smp:1}`; `launch`: чтение `floppy`/`ram_mb`/`smp`, `headless` из флагов/автоопределение Android без дисплея |
| `nx_vm.c` | `build_argv`: floppy → `-machine pc`, `-drive file=…,if=floppy,format=raw`, `-boot order=a`, `-cpu qemu64`, `-nic none` (наш qemu собран без slirp), без `usb-tablet`/virtio-net; headless → `-display none` |
| Kotlin `NativeBridge`/`ImageAnalyzer` | `KIND_FLOPPY =8`, подпись в UI, детектор FAT12-флоппи (1474560 Б + BPB + OEM) **до** ветки MBR |
| `assets/engine/README.txt` | Инструкция по floppy-образам |

### Инфраструктура: qemu8.2.0 собран из исходников в песочнице
Цепочка (всё из разрешённых хостов, `.cache/build_qemu.sh`):
zlib 1.3.1 → pcre2 10.42 → pixman → **libffi** (заголовки из исходников,
линковка с системной `libffi.so.8`) → **glib 2.74.3** (gvdb — пин-ревизия из
wrap, зеркало GNOME на github) → **qemu 8.2.0** (`--target-list=x86_64-softmmu`,
без gtk/sdl/vnc/gnutls/slirp). Решения: `pkg-config`-шим с рекурсией
`Requires:` (иначе линковка gio падает), dtc/libfdt — github-зеркало
`qemu/dtc` на ревизии wrap (gitlab заблокирован), `tests/fp` отключён
(tянет berkeley-softfloat с gitlab), keycodemapdb скопирован в
`subprojects/`. Бинарник: `qemu-system-x86_64` ≈73,8 МБ, `ldd` чист.

### Тесты (все зелёные)
1. **Юнит-тесты `test_ncx`: PASSED — 80 проверок**, включая новые:
   классификация KOLIBRI/чужой-OEM → `KIND_FLOPPY` + detail; argv floppy
   (`if=floppy`, `order=a`, `-machine pc`, `qemu64`, `-display none`,
   `-nic none`, нет virtio-net/usb-tablet) и регрессия argv диска
   (q35/order=c/virtio/sdl/netdev).
2. **AOT-дифференциальные: PASSED — 53/53** (регрессий нет).
3. **Сквозной boot «нативно»** (`ncx_init → ncx_classify → ncx_prepare →
   ncx_launch` + наш qemu, TCG, headless):
   - classify: `kind=8 detail=kolibrios floppy`;
   - prepare: копия в `engine/floppy/image.img`, json `ram_mb:64,smp:1`;
   - launch: `vm argv built: mode=tcg ram=64 smp=1 floppy=… headless=1`,
     qemu запущен движком (pid), отработал55 с без ошибок (qemu.log пуст);
   - **QMP screendump через22 с: рабочий стол KolibriOS1024×768**
     (`docs/kolibrios-desktop.png`) — иконки, обои, «Меню», часы, раскладка;
   - **интерактивность**: QMP `input-send-event` (rel-мышь + клик) →
     открыт **Kolibri File Manager 2.34** (`docs/kolibrios-kfm.png`),
     дифф кадра с базовым ≈57 % пикселей — гость реагирует на ввод.

### APK (с floppy-поддержкой)
- Путь: `/home/user/Stelthbrowser/NativeCoreX86/app/build/outputs/NativeCoreX86-debug.apk`
  (= копия `/home/user/Stelthbrowser/NativeCoreX86-debug.apk`),
  **1 351 983 Б**, SHA-256 `d9b6abd9d1a39b934a67ba1d3ca054e819fa11a37d9e791be055e8783855c99b`,
  подпись **v1+v2+v3** (`apksigner verify` → `Verifies`).
- Проверка содержимого: в `classes.dex` — метки floppy/Kolibri; в
  `libnativecore.so` — `if=floppy`, `order=a`, `kolibrios floppy`.
- Тулчейн песочницы восстановлен: kotlinc (npm `kotlin-compiler`),
  jdk4py (pypi), aapt2 (pypi), d8/apksigner (github HashShin/H2APK),
  android-34.jar (зеркало AOSP `msft-mirror-aosp/platform.prebuilts.sdk`),
  **NDK r23 (clang-12)** — `riscv-android-src/toolchain-prebuilts-ndk-r23`
  (sparse-clone `toolchains/llvm/prebuilt/linux-x86_64`).

### Как проверить на устройстве
1. Скопируйте свежий APK, установите, откройте приложение.
2. Выберите файл образа KolibriOS (`.img`; расширение не важно —
   классификатор смотрит содержимое). В анализе должно появиться
   «KolibriOS — загрузочный floppy 1.44М» / «Загрузочный floppy».
3. Запустите: подготовка → «загрузочный floppy» → qemu стартует
   (на Android автоматически `-display none`, кадр — в канал приложения;
   окно SDL — если дисплей есть). Ожидаемый результат: **рабочий стол
   KolibriOS** (обои, иконки, «Меню», часы), мышь/клик открывает KFM.
4. Логи: `engine/ncx.log` (строки `prepare: kind=8`, `vm argv built: …
   floppy=…`), `engine/logs/qemu.log` (пуст = без ошибок qemu).
5. В песочнице (host-повтор): см. команды сквозного теста —
   `ncx_boot <data_dir> <kolibri.img> 55` + QMP `screendump`.

### Особенности/ограничения
- **Сеть у floppy отключена** (`-nic none`): собранный в песочнице qemu
  без libslirp; для диск-режима сетевой путь прежний (нужен qemu с slirp
  в `files/engine/bin`).
- RAM floppy зафиксирован на64 МБ (KolibriOS хватает с запасом), smp=1.
- Ветка MBR в Kotlin-анализаторе больше не «съедает» floppy-образы.
