/*
 * ncx.h — публичный API нативного движка NativeCoreX86.
 *
 * Три уровня гибридного конвейера:
 *   L1  nx_container.c — контейнер (proot/chroot) + Box86/Box64 (без эмуляции железа)
 *   L2A nx_vm.c       — KVM/AVF: x86-гость на аппаратной виртуализации
 *   L2B nx_vm.c       — QEMU TCG thread=multi + CPU-pinning + SDL/shm-рендер
 *   L2C nx_fastexe.c  — .exe через Box86/64 + Wine поверх нативного Linux-слоя
 *
 * Портативные модули (классификатор, ISO9660, squashfs, ext4, qcow2, LowMem-математика)
 * собираются и гоняются юнит-тестами и на x86_64-хосте (tests/).
 */
#ifndef NCX_H
#define NCX_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ————— типы образов (синхронно с Kotlin ImageAnalyzer) ————— */
enum ncx_kind {
    NCX_KIND_UNKNOWN = 0,
    NCX_KIND_LINUX = 1,
    NCX_KIND_WINDOWS_ISO = 2,
    NCX_KIND_EXE = 3,
    NCX_KIND_DISK = 4,
    NCX_KIND_SQUASH = 5,
    NCX_KIND_EXT4 = 6,
    NCX_KIND_BOOTIMG = 7,
    NCX_KIND_FLOPPY = 8   /* загрузочный floppy FAT12 (KolibriOS и др.) */
};

/* ————— режимы движка ————— */
enum ncx_mode {
    NCX_MODE_AUTO = 0,
    NCX_MODE_CONTAINER = 1,
    NCX_MODE_KVM = 2,
    NCX_MODE_TCG = 3,
    NCX_MODE_BOX_WINE = 4
};

/* ————— стадии подготовки ————— */
enum ncx_stage {
    NCX_STAGE_ANALYZE = 0,
    NCX_STAGE_EXTRACT = 1,
    NCX_STAGE_DISK = 2,
    NCX_STAGE_DRIVERS = 3,
    NCX_STAGE_CONFIG = 4,
    NCX_STAGE_DONE = 5,
    NCX_STAGE_ERROR = 6,
    NCX_STAGE_AOT = 7
};

/* ═════════════ nx_common.c ═════════════ */
void ncx_set_data_dir(const char *dir);
const char *ncx_data_dir(void);
void ncx_log(const char *fmt, ...);
int  ncx_read_file(const char *path, char *buf, int cap);          /* NUL-terminated */
int  ncx_read_file_bin(const char *path, uint8_t *buf, int cap);   /* raw, -1=err */
int  ncx_path_exists(const char *path);
int  ncx_mkdirs(const char *path);
int  ncx_write_file(const char *path, const void *data, int len);
int  ncx_copy_file(const char *src, const char *dst, void (*cb)(int pct));
/* очень маленький JSON-геттер для собственных конфигов {"k":"v",...} */
int  ncx_json_get(const char *json, const char *key, char *out, int cap);
long long ncx_json_get_ll(const char *json, const char *key, long long def);
const char *ncx_kind_name(int kind);
const char *ncx_mode_name(int mode);

/* ═════════════ nx_diag.c ═════════════ */
typedef struct {
    char arch[32];           /* "aarch64", "armv7l", "x86_64" */
    int  is64;
    int  cores;
    int  big_cores;
    long max_freq_khz;
    long mem_total_mb;
    long mem_avail_mb;
    int  kvm_rw;             /* /dev/kvm доступен на запись */
    int  avf;                /* Android Virtualization Framework */
    int  zram_mb;
} ncx_diag_t;
int  ncx_diag(ncx_diag_t *out);
/* JSON-отчёт (используется JNI) */
int  ncx_diag_json(char *buf, int cap);

/* ═════════════ nx_cpu.c — CPU-pinning ═════════════ */
/* Маска «больших» ядер (частота >= 85% от max), limit — не больше скольки. */
uint64_t ncx_big_core_mask(int limit);
int  ncx_pin_pid(int pid, uint64_t mask);
int  ncx_pin_self(uint64_t mask);
/* Приоритет: setpriority(-15) с откатом до доступного (best effort). */
int  ncx_raise_priority(void);

/* ═════════════ nx_lowmem.c — LowMemGuard ═════════════ */
typedef struct {
    int enabled;          /* профиль 1 ГБ активен */
    int guest_ram_mb;     /* 384..512 */
    int smp;              /* ядра для гостя */
    int rgb565;           /* 16-бит цвет на шине */
    int use_virtio;       /* VirtIO-диск/сеть */
    const char *cache;    /* "unsafe" для cache=unsafe */
} ncx_lowmem_profile_t;
void ncx_lowmem_profile(long ram_total_mb, long ram_avail_mb, int big_cores, int is64,
                        ncx_lowmem_profile_t *out);
/* Создание swap-файла в каталоге приложения + попытка включить (root/ZRAM). */
int  ncx_lowmem_enable_swap(long want_mb, char *msg, int msgcap);
/* Текущее давление памяти: 0..100 (по MemAvailable + PSI). */
int  ncx_lowmem_pressure(void);
/* mlock(1) секции движка — best effort, возвращает залочено КБ. */
long ncx_lowmem_lock_budget(void);

/* ═════════════ nx_render.c — Shared Memory рендер ═════════════ */
typedef struct {
    uint32_t magic;     /* 'NCFB' */
    uint32_t w, h;
    uint32_t format;    /* 565 = RGB565 */
    uint32_t stride_px;
    uint32_t seq;       /* seqlock: нечёт = копируется */
    uint32_t frame_id;
    uint32_t mouse_x, mouse_y;
    uint32_t buttons;
    uint32_t reserved[6];
} ncx_fb_meta_t;

int  ncx_fb_create(int w, int h);                       /* memfd/файл + mmap */
void ncx_fb_destroy(void);
int  ncx_fb_present_rgb565(const void *px, int w, int h); /* публикация кадра */
const ncx_fb_meta_t *ncx_fb_meta(void);
const void *ncx_fb_pixels(void);
int  ncx_fb_render_argb(int *out, int max_pixels);      /* RGB565→ARGB8888, -1 если нет */
/* Ввод: очередь событий «гостю» (читает дочерний процесс через FIFO) */
int  ncx_input_push(const char *event);
int  ncx_input_open_channel(void);                      /* создать FIFO */

/* ═════════════ nx_img.c — сигнатурный анализ ═════════════ */
int  ncx_classify(const char *path, char *detail, int cap); /* NCX_KIND_* */
/* Интерпретация фиксированного VHD как raw (conectix@512): offset/len данных */
long long ncx_vhd_data_size(const char *path);
int  ncx_vhd_fixed_to_raw(const char *src, const char *dst, void (*cb)(int pct));

/* ═════════════ nx_iso.c — ISO 9660 + El Torito ═════════════ */
int  ncx_iso_is_iso(const char *path);
int  ncx_iso_extract(const char *iso, const char *out_dir, void (*cb)(int stage, int pct, const char *msg));
int  ncx_iso_boot_info(const char *path, char *out, int cap); /* json: {efi,arch,has_mbr} */

/* ═════════════ nx_squash.c — читалка SquashFS ═════════════ */
int  ncx_squash_extract(const char *sqsh, const char *out_dir, void (*cb)(int pct, const char *msg));
/* поддерживаемые компрессоры: 1=gzip, 0=raw; остальные → -ENOTSUP */
int  ncx_squash_compressor(const char *sqsh);

/* ═════════════ nx_ext4.c — читалка ext4 ═════════════ */
int  ncx_ext4_extract(const char *img, const char *out_dir, void (*cb)(int pct, const char *msg));
int  ncx_is_ext4(const char *path);

/* ═════════════ nx_qcow.c — создатель qcow2 v2/v3 ═════════════ */
int  ncx_qcow2_create(const char *path, long long size_bytes, void (*cb)(long long done, long long total));
/* Проверка заголовка (для юнит-тестов) */
int  ncx_qcow2_probe(const char *path, long long *size_out);

/* ═════════════ nx_qmp.c — QEMU Machine Protocol ═════════════ */
int  ncx_qmp_connect(const char *sock_path, int timeout_ms);
void ncx_qmp_close(void);
int  ncx_qmp_cmd(const char *cmd_json, char *reply, int cap, int timeout_ms);
int  ncx_qmp_alive(void);
int  ncx_qmp_savevm(const char *name, char *err, int cap);
int  ncx_qmp_loadvm(const char *name, char *err, int cap);
int  ncx_qmp_sendkey(const char *combo, char *err, int cap); /* "ctrl+alt+del" → sendkey */
int  ncx_qmp_quit(void);
int  ncx_qmp_input_mouse(int type, int x, int y, int buttons); /* abs/rel */

/* ═════════════ nx_exec.c — запуск процессов ═════════════ */
typedef struct ncx_child {
    int pid;
    int pgid;
    char name[64];
} ncx_child_t;

/* spawn: argv NULL-терминирован; env_extra — "K=V\0K=V\0" (opt);
   stdout+stderr → data/engine/logs/<name>.log; pin_mask !=0 → affinity. */
int  ncx_spawn(ncx_child_t *out, char *const argv[], const char *env_extra,
               uint64_t pin_mask, const char *name);
int  ncx_alive(int pid);
int  ncx_rss_mb(int pid);
int  ncx_kill_tree(ncx_child_t *c, int sig);
/* Найти бинарник: 1) data/engine/bin, 2) PATH. Пишет полный путь. */
int  ncx_find_tool(const char *name, char *out, int cap);
/* Существует ли и исполняем ли инструмент (для статуса/инженерного меню). */
int  ncx_tool_available(const char *name);

/* ═════════════ nx_container.c — Уровень 1 ═════════════ */
/* Собирает команду proot/chroot+box86/64. Возвращает 0 и заполняет argv[] (malloc). */
int  ncx_container_build_argv(char ***argv_out, const char *rootfs, const char *session,
                              int is64, const char *box_bin, int use_root);
/* Определяет архитектуру ELF внутри rootfs (NCX_ARCH_*) */
#define NCX_ARCH_UNKNOWN 0
#define NCX_ARCH_X86_64  1
#define NCX_ARCH_X86     2
#define NCX_ARCH_ARM64   3
#define NCX_ARCH_ARM     4
int  ncx_elf_arch(const char *path);
int  ncx_rootfs_arch(const char *rootfs);

/* ═════════════ nx_vm.c — Уровень 2 (KVM/TCG) ═════════════ */
typedef struct {
    int mode;               /* NCX_MODE_KVM | NCX_MODE_TCG */
    long long ram_mb;
    int smp;
    int rgb565;
    int lowmem;
    const char *disk;       /* qcow2 */
    const char *cdrom;      /* ISO (opt) */
    const char *qmp_sock;
    const char *extra_args; /* из флагов пользователя (opt) */
    const char *floppy;     /* загрузочный floppy .img — KolibriOS и др. (opt) */
    int headless;           /* без окна: -display none */
    int vnc_banned;         /* всегда 1: прямой SDL/shm, без VNC */
} ncx_vm_cfg_t;
/* Конструктор аргументов qemu (malloc-массив, NULL-терм). */
char **ncx_vm_build_argv(const ncx_vm_cfg_t *cfg, char *err, int cap);
/* KVM реально применим? (x86-хост ИЛИ AVF-arm64-гость) */
int  ncx_kvm_usable(void);

/* ═════════════ nx_fastexe.c — Уровень 2C ═════════════ */
int  ncx_fastexe_build_argv(char ***argv_out, const char *exe, const char *rootfs,
                            int is64, const char *box_bin, const char *wine_bin);

/* ═════════════ nx_engine.c — оркестратор ═════════════ */
int  ncx_init(const char *data_dir);
int  ncx_prepare(int kind, const char *src, const char *opts_json); /* блокирующий */
const char *ncx_prepare_result(void); /* JSON последнего ncx_prepare */
long ncx_launch(int mode, const char *src, const char *opts_json);  /* pid или <0 */
int  ncx_stop(void);
int  ncx_status_json(char *buf, int cap);
int  ncx_set_flags(const char *json);
int  ncx_snapshot(int save, const char *name, char *buf, int cap);
int  ncx_choose_mode(int kind); /* авто-выбор по образу+диагностике */
/* Прогресс в JNI (по умолчанию — заглушка логом) */
typedef void (*ncx_progress_fn)(int stage, int pct, const char *msg);
void ncx_set_progress(ncx_progress_fn fn);
void ncx_progress(int stage, int pct, const char *msg);
ncx_progress_fn ncx_get_progress(void);

#ifdef __cplusplus
}
#endif
#endif /* NCX_H */
