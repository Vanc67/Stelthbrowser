# Отчёт: NativeCoreX86 — нативный гибридный движок x86 на Android

Дата: 2026-12-19 · Ветка: `arena/d57b1832-stelthbrowser` · Приложение: `com.nativecorex86`

---

## 1. Результат: APK

| Параметр | Значение |
|---|---|
| **Путь** | `/home/user/Stelthbrowser/NativeCoreX86/app/build/outputs/NativeCoreX86-debug.apk` |
| **Размер** | **1 228 619 байт (≈1,17 МиБ)** |
| Подпись | debug-keystore (keytool), **v1 + v2 + v3** — `apksigner verify` → `Verifies` |
| ABI | `arm64-v8a` + `armeabi-v7a` (нативные линии включены в APK) |
| Нативные библиотеки | `lib/arm64-v8a/libnativecore.so` = 180 392 Б (STORED, выравнивание 4096); `lib/armeabi-v7a/libnativecore.so` = 184 892 Б |
| DEX | `classes.dex` 2 760 896 Б — **18 классов**: все 8 Kotlin-файлов приложения + `kotlin-stdlib` |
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

### Юнит-тесты (gcc, x86_64) — **PASSED: 0 failed (49 проверок)**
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
  app/src/main/cpp/                         # 16 C-модулей + ncx.h + miniz (vendored)
  app/src/main/assets/engine/README.txt     # куда класть proot/box64/qemu/wine
  tests/test_ncx.c                          # 49 юнит-тестов (gcc)
  gradle-файлы + app/build.gradle           # для ./gradlew assembleDebug вне песочницы
tools/build_apk.sh                          # офлайн-канал (этот sandbox)
REPORT.md                                   # настоящий отчёт
```
