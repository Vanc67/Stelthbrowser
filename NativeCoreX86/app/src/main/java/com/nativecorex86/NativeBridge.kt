package com.nativecorex86

/**
 * JNI-мост к нативному движку NativeCoreX86 (libnativecore.so).
 *
 * Весь тяжелый код (классификация образов, распаковка ФС, qcow2, QMP,
 * CPU-pinning, LowMemGuard, рендер в shared memory) живёт в C++.
 * Kotlin только координирует и рисует UI.
 */
object NativeBridge {

    init {
        System.loadLibrary("nativecore")
    }

    /* ——— Коды типов образов (синхронно с ncx_kind_t в ncx.h) ——— */
    const val KIND_UNKNOWN = 0
    const val KIND_LINUX = 1        // LiveCD/rootfs → Уровень 1: контейнер + Box86/64
    const val KIND_WINDOWS_ISO = 2  // Windows ISO → Уровень 2: KVM / TCG
    const val KIND_EXE = 3          // PE .exe → Уровень 2C: Box86+Wine
    const val KIND_DISK = 4         // qcow2/vmdk/vhd/raw → Уровень 2
    const val KIND_SQUASH = 5
    const val KIND_EXT4 = 6
    const val KIND_BOOTIMG = 7
    const val KIND_FLOPPY = 8   // загрузочный floppy FAT12 (KolibriOS и др.)

    /* ——— Коды режимов движка (ncx_mode_t) ——— */
    const val MODE_AUTO = 0
    const val MODE_CONTAINER = 1    // L1: proot/chroot + box86/box64
    const val MODE_KVM = 2          // L2A: аппаратная виртуализация
    const val MODE_TCG = 3          // L2B: QEMU TCG multi-thread + JIT
    const val MODE_BOX_WINE = 4     // L2C: Box86/64 + Wine (быстрый .exe)

    /* ——— Стадии подготовки (ncx_stage_t) ——— */
    const val STAGE_ANALYZE = 0
    const val STAGE_EXTRACT = 1
    const val STAGE_DISK = 2
    const val STAGE_DRIVERS = 3
    const val STAGE_CONFIG = 4
    const val STAGE_DONE = 5
    const val STAGE_ERROR = 6
    const val STAGE_AOT = 7

    /** Колбэк прогресса Auto-Magic подготовки (вызывается из нативного кода). */
    interface ProgressHandler {
        fun onProgress(stage: Int, pct: Int, msg: String)
    }

    /** Инициализация движка: каталоги данных, журнал, базовая диагностика. */
    external fun nativeInit(dataDir: String): String

    /** Полная диагностика устройства (JSON): cpu, ram, kvm, avf, ядра, частоты. */
    external fun nativeDiag(): String

    /** Нативная классификация файла (двойник Kotlin ImageAnalyzer, для engine-слоя). */
    external fun nativeClassify(path: String): Int

    /** Установка/сброс колбэка прогресса (null — сброс). Удерживать сильную ссылку! */
    external fun nativeSetProgressHandler(h: ProgressHandler?)

    /** Подготовка образа (блокирующий, вызывать из worker-потока). Возвращает JSON-результат. */
    external fun nativePrepare(kind: Int, srcPath: String, optsJson: String): String

    /** Запуск движка. Возвращает pid (>0) или <0 при ошибке (детали в nativeStatus). */
    external fun nativeLaunch(mode: Int, srcPath: String, optsJson: String): Long

    /** Отправка комбинации клавиш: "ctrl", "f1", "ctrl-alt-delete", "meta-l"… (QMP/X-маппинг). */
    external fun nativeSendKey(key: String): Int

    /** Режим мыши: false = тачпад (относительный), true = прямой клик (абсолютный). */
    external fun nativeMouseMode(direct: Boolean): Int

    /** Снапшот: save=true — сохранить, false — восстановить. Возвращает JSON {ok, ms, ...}. */
    external fun nativeSnapshot(save: Boolean, name: String): String

    /** Статус движка (JSON): pid, mode, rss, frame_id, лог-хвост, ошибки. */
    external fun nativeStatus(): String

    /** Остановка движка (QMP quit → SIGTERM → SIGKILL группы). */
    external fun nativeStop(): Int

    /** Установка флагов запуска (JSON-строка). */
    external fun nativeSetFlags(flagsJson: String): Int

    /** Информация кадрового буфера: {"w":..,"h":..,"format":"rgb565","frame":N}. */
    external fun nativeFbInfo(): String

    /**
     * Копия текущего кадра из shared memory в ARGB-пиксели.
     * Возвращает frame_id (>=0) или -1, если буфера ещё нет.
     */
    external fun nativeFbRender(out: IntArray): Int

    /** AOT-рекомпиляция файла (PE/ELF/сектор): статистика в JSON. */
    external fun nativeAotPrecompile(path: String): String
}
