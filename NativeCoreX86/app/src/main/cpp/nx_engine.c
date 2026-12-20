/* nx_engine.c — оркестратор: выбор режима, prepare, launch, статус, снапшоты. */
#define _GNU_SOURCE
#include "ncx.h"
#include "nx_aot.h"

#include <dirent.h>
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

/* ————— состояние ————— */
static struct {
    int inited;
    ncx_child_t child;
    int mode;                 /* фактический режим запуска */
    int running;
    long long started_ms;
    char src[600];
    char engine_json[8192];   /* результат prepare */
    char flags[2048];
    char last_error[512];
    char qmp_sock[600];
    int qmp_ready;
    pthread_t qmp_thread;
    int qmp_thread_started;
    ncx_lowmem_profile_t profile;
} E;

static ncx_progress_fn g_progress = NULL;

void ncx_set_progress(ncx_progress_fn fn) { g_progress = fn; }
ncx_progress_fn ncx_get_progress(void) { return g_progress; }

void ncx_progress(int stage, int pct, const char *msg) {
    if (g_progress) g_progress(stage, pct, msg ? msg : "");
    ncx_log("progress stage=%d pct=%d %s", stage, pct, msg ? msg : "");
}

static long long now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

int ncx_init(const char *data_dir) {
    ncx_set_data_dir(data_dir);
    char p[600];
    snprintf(p, sizeof(p), "%s/engine", data_dir); ncx_mkdirs(p);
    snprintf(p, sizeof(p), "%s/engine/bin", data_dir); ncx_mkdirs(p);
    snprintf(p, sizeof(p), "%s/engine/logs", data_dir); ncx_mkdirs(p);
    snprintf(p, sizeof(p), "%s/engine/disks", data_dir); ncx_mkdirs(p);
    snprintf(p, sizeof(p), "%s/engine/work", data_dir); ncx_mkdirs(p);
    snprintf(p, sizeof(p), "%s/engine/rootfs", data_dir); ncx_mkdirs(p);
    snprintf(p, sizeof(p), "%s/engine/snaps", data_dir); ncx_mkdirs(p);
    if (!E.inited) {
        memset(&E, 0, sizeof(E));
        E.inited = 1;
        E.profile.guest_ram_mb = 512;
        E.profile.smp = 2;
        E.profile.cache = "unsafe";
        snprintf(E.flags, sizeof(E.flags), "{}");
    }
    ncx_set_data_dir(data_dir);
    ncx_log("ncx_init: %s (ptr-size=%zu)", data_dir, sizeof(void *));
    return 0;
}

int ncx_choose_mode(int kind) {
    ncx_diag_t d;
    ncx_diag(&d);
    switch (kind) {
        case NCX_KIND_LINUX:
        case NCX_KIND_SQUASH:
        case NCX_KIND_EXT4:
            return NCX_MODE_CONTAINER;
        case NCX_KIND_EXE:
            return NCX_MODE_BOX_WINE;
        case NCX_KIND_WINDOWS_ISO:
        case NCX_KIND_DISK:
        case NCX_KIND_FLOPPY:
            return ncx_kvm_usable() ? NCX_MODE_KVM : NCX_MODE_TCG;
        default:
            return NCX_MODE_CONTAINER;
    }
}

/* ————— поиск squashfs/корневой структуры после распаковки ISO ————— */
static int find_squash(const char *dir, char *out, int cap, int depth) {
    if (depth > 4) return -1;
    DIR *dp = opendir(dir);
    if (!dp) return -1;
    struct dirent *de;
    char p[1200];
    while ((de = readdir(dp))) {
        if (de->d_name[0] == '.') continue;
        snprintf(p, sizeof(p), "%s/%s", dir, de->d_name);
        size_t l = strlen(de->d_name);
        if (l > 4) {
            const char *ext = de->d_name + l - 4;
            if (strcasecmp(ext, ".sfs") == 0 ||
                (l > 9 && strcasecmp(de->d_name + l - 9, ".squashfs") == 0)) {
                snprintf(out, (size_t)cap, "%s", p);
                closedir(dp);
                return 0;
            }
        }
        struct stat st;
        if (stat(p, &st) == 0 && S_ISDIR(st.st_mode)) {
            if (find_squash(p, out, cap, depth + 1) == 0) { closedir(dp); return 0; }
        }
    }
    closedir(dp);
    return -1;
}

static void json_escape(const char *s, char *out, int cap) {
    int o = 0;
    for (const char *p = s; *p && o < cap - 2; p++) {
        if (*p == '"' || *p == '\\') { out[o++] = '\\'; out[o++] = *p; }
        else if (*p == '\n') { out[o++] = '\\'; out[o++] = 'n'; }
        else out[o++] = *p;
    }
    out[o] = 0;
}

static char *engine_json_path(char *buf, int cap) {
    snprintf(buf, (size_t)cap, "%s/engine/engine.json", ncx_data_dir());
    return buf;
}

/* Результат ncx_prepare для JNI (успех или ошибка в одном JSON). */
static char g_prep_result[8192];
const char *ncx_prepare_result(void);

/* ————— PREPARE ————— */
int ncx_prepare(int kind, const char *src, const char *opts_json) {
    if (!E.inited) return -1;
    snprintf(E.src, sizeof(E.src), "%s", src ? src : "");
    E.last_error[0] = 0;
    char out[8192];
    char esc[1400];
    json_escape(src ? src : "", esc, sizeof(esc));

    ncx_diag_t d;
    ncx_diag(&d);
    long disk_gb = ncx_json_get_ll(opts_json, "disk_gb", d.mem_total_mb > 0 && d.mem_total_mb <= 1600 ? 8 : 16);
    int lowmem_flag = ncx_json_get_ll(opts_json, "lowmem", d.mem_total_mb > 0 && d.mem_total_mb <= 1600 ? 1 : 0);
    ncx_lowmem_profile(d.mem_total_mb, d.mem_avail_mb, d.big_cores, d.is64, &E.profile);
    if (lowmem_flag) E.profile.enabled = 1;

    ncx_progress(NCX_STAGE_ANALYZE, 5, "классификация образа");
    char detail[256] = "";
    int detected = ncx_classify(src, detail, sizeof(detail));
    ncx_log("prepare: kind=%d(%s) detected=%d detail=%s src=%s",
            kind, ncx_kind_name(kind), detected, detail, src);
    if (kind == NCX_KIND_UNKNOWN) kind = detected;
    int mode = ncx_choose_mode(kind);

    if (kind == NCX_KIND_LINUX || kind == NCX_KIND_SQUASH || kind == NCX_KIND_EXT4) {
        /* ——— Уровень 1: распаковка rootfs ——— */
        char rootfs[600];
        snprintf(rootfs, sizeof(rootfs), "%s/engine/rootfs", ncx_data_dir());
        int rc = -1;
        char boot[512] = "";

        if (kind == NCX_KIND_WINDOWS_ISO) { /* не бывает здесь */ }

        if (kind == NCX_KIND_LINUX && ncx_iso_is_iso(src)) {
            ncx_iso_boot_info(src, boot, sizeof(boot));
            char isodir[600];
            snprintf(isodir, sizeof(isodir), "%s/engine/work/iso", ncx_data_dir());
            ncx_mkdirs(isodir);
            rc = ncx_iso_extract(src, isodir, ncx_progress);
            if (rc == 0) {
                char sfs[1200];
                if (find_squash(isodir, sfs, sizeof(sfs), 0) == 0) {
                    ncx_progress(NCX_STAGE_EXTRACT, 5, "распаковка squashfs");
                    rc = ncx_squash_extract(sfs, rootfs, NULL);
                    if (rc == -2) {
                        snprintf(E.last_error, sizeof(E.last_error),
                                 "squashfs с неподдерживаемой компрессией — положите unsquashfs "
                                 "в files/engine/bin (asset README)");
                        ncx_progress(NCX_STAGE_ERROR, 0, E.last_error);
                        goto fail;
                    }
                } else {
                    /* LiveCD без squashfs — возможно, структура уже rootfs-подобная */
                    char sh[1200];
                    snprintf(sh, sizeof(sh), "%s/bin/sh", isodir);
                    if (ncx_path_exists(sh)) {
                        snprintf(rootfs, sizeof(rootfs), "%s", isodir);
                        rc = 0;
                    } else {
                        snprintf(E.last_error, sizeof(E.last_error),
                                 "в ISO не найден squashfs-rootfs (/bin/sh отсутствует)");
                        ncx_progress(NCX_STAGE_ERROR, 0, E.last_error);
                        goto fail;
                    }
                }
            }
        } else if (kind == NCX_KIND_SQUASH) {
            ncx_progress(NCX_STAGE_EXTRACT, 5, "распаковка squashfs");
            rc = ncx_squash_extract(src, rootfs, NULL);
            if (rc == -2) {
                snprintf(E.last_error, sizeof(E.last_error),
                         "неподдерживаемый компрессор squashfs (нужен gzip или unsquashfs)");
                ncx_progress(NCX_STAGE_ERROR, 0, E.last_error);
                goto fail;
            }
        } else if (kind == NCX_KIND_EXT4) {
            ncx_progress(NCX_STAGE_EXTRACT, 5, "распаковка ext4");
            rc = ncx_ext4_extract(src, rootfs, NULL);
        }
        if (rc != 0) {
            if (!E.last_error[0]) snprintf(E.last_error, sizeof(E.last_error), "распаковка не удалась (rc=%d)", rc);
            ncx_progress(NCX_STAGE_ERROR, 0, E.last_error);
            goto fail;
        }

        int arch = ncx_rootfs_arch(rootfs);
        const char *arch_s = arch == NCX_ARCH_X86_64 ? "x86_64" :
                             arch == NCX_ARCH_X86 ? "x86" :
                             arch == NCX_ARCH_ARM64 ? "arm64" :
                             arch == NCX_ARCH_ARM ? "arm" : "unknown";
        int host64 = sizeof(void *) == 8;
        const char *box = "none";
        char box_path[600] = "";
        if (arch == NCX_ARCH_X86_64 || arch == NCX_ARCH_X86) {
            const char *want = (host64 && arch == NCX_ARCH_X86_64) ? "box64" :
                               (!host64) ? "box86" : "box64";
            if (ncx_find_tool(want, box_path, sizeof(box_path)) == 0) box = want;
            else {
                /* пробуем альтернативу */
                const char *alt = (strcmp(want, "box64") == 0) ? "box86" : "box64";
                if (ncx_find_tool(alt, box_path, sizeof(box_path)) == 0) box = alt;
            }
        } else {
            snprintf(box_path, sizeof(box_path), "%s", "/system/bin/sh");
            box = "native";
        }

        char session[1024];
        const char *sess_override = NULL;
        char tmp[512];
        if (ncx_json_get(E.flags, "session", tmp, sizeof(tmp)) > 0) sess_override = tmp;
        snprintf(session, sizeof(session), "%s",
                 sess_override ? sess_override :
                 "/bin/sh -lc uname_-a;_echo_NCX_container_ready;_cat_/etc/os-release_2>/dev/null_|_head_-3");

        ncx_progress(NCX_STAGE_CONFIG, 80, "запись engine.json");
        char ej[4096];
        snprintf(ej, sizeof(ej),
            "{\"ok\":true,\"kind\":%d,\"mode\":%d,\"rootfs\":\"%s\",\"arch\":\"%s\","
            "\"box\":\"%s\",\"box_path\":\"%s\",\"session\":\"%s\",\"boot\":\"%s\","
            "\"lowmem\":%s,\"guest_ram_mb\":%d,\"smp\":%d,\"rgb565\":%s,\"cache\":\"%s\"}",
            kind, mode, rootfs, arch_s, box, box_path, session, boot,
            E.profile.enabled ? "true" : "false", E.profile.guest_ram_mb,
            E.profile.smp, E.profile.rgb565 ? "true" : "false",
            E.profile.cache ? E.profile.cache : "unsafe");
        snprintf(E.engine_json, sizeof(E.engine_json), "%s", ej);
        ncx_write_file(engine_json_path(out, sizeof(out)), ej, (int)strlen(ej));

    } else if (kind == NCX_KIND_WINDOWS_ISO) {
        /* ——— Уровень 2: диск qcow2 под Windows ——— */
        ncx_progress(NCX_STAGE_DISK, 10, "создание диска qcow2");
        char disk[600];
        snprintf(disk, sizeof(disk), "%s/engine/disks/windows.qcow2", ncx_data_dir());
        long long bytes = disk_gb * 1024LL * 1024LL * 1024LL;
        int r = ncx_qcow2_create(disk, bytes, NULL);
        if (r != 0) {
            snprintf(E.last_error, sizeof(E.last_error), "не удалось создать qcow2");
            ncx_progress(NCX_STAGE_ERROR, 0, E.last_error);
            goto fail;
        }
        ncx_progress(NCX_STAGE_DRIVERS, 70, "поиск VirtIO/VBEMP драйверов");
        char drivers[600];
        snprintf(drivers, sizeof(drivers), "%s/engine/drivers", ncx_data_dir());
        ncx_mkdirs(drivers);
        char virtio[700];
        snprintf(virtio, sizeof(virtio), "%s/virtio.iso", drivers);
        char boot[512] = "";
        ncx_iso_boot_info(src, boot, sizeof(boot));

        ncx_progress(NCX_STAGE_CONFIG, 85, "конфигурация движка");
        char ej[4096];
        char cdrom_field[800];
        snprintf(cdrom_field, sizeof(cdrom_field), "\"cdrom\":\"%s\"", esc);
        snprintf(ej, sizeof(ej),
            "{\"ok\":true,\"kind\":%d,\"mode\":%d,\"disk\":\"%s\",%s,"
            "\"virtio_iso\":\"%s\",\"boot\":\"%s\","
            "\"lowmem\":%s,\"guest_ram_mb\":%d,\"smp\":%d,\"rgb565\":%s,\"cache\":\"unsafe\","
            "\"vga_hint\":\"std (+VBEMP при TCG)\"}",
            kind, mode, disk, cdrom_field,
            ncx_path_exists(virtio) ? virtio : "", boot,
            E.profile.enabled ? "true" : "false", E.profile.guest_ram_mb,
            E.profile.smp, E.profile.rgb565 ? "true" : "false");
        snprintf(E.engine_json, sizeof(E.engine_json), "%s", ej);
        ncx_write_file(engine_json_path(out, sizeof(out)), ej, (int)strlen(ej));

    } else if (kind == NCX_KIND_EXE) {
        ncx_progress(NCX_STAGE_CONFIG, 60, "подготовка .exe для Box+Wine");
        char exedir[600];
        snprintf(exedir, sizeof(exedir), "%s/engine/exe", ncx_data_dir());
        ncx_mkdirs(exedir);
        const char *base = strrchr(src, '/');
        base = base ? base + 1 : src;
        char dst[1200];
        snprintf(dst, sizeof(dst), "%s/%s", exedir, base);
        /* src может быть /proc/self/fd/N — копируем через поток */
        if (ncx_copy_file(src, dst, NULL) != 0) {
            snprintf(E.last_error, sizeof(E.last_error), "не удалось скопировать .exe");
            ncx_progress(NCX_STAGE_ERROR, 0, E.last_error);
            goto fail;
        }
        /* AOT-Recompiler: один раз на prep-экране переводим .text PE → ARM64,
         * кэш лежит на диске (engine/aot/<hash>.aot), рантайм берёт готовое. */
        {
            char aotdir[700];
            snprintf(aotdir, sizeof(aotdir), "%s/engine/aot", ncx_data_dir());
            ncx_mkdirs(aotdir);
            ncx_progress(NCX_STAGE_AOT, 30, "AOT: анализ PE .text");
            aot_stats_t st;
            if (ncx_aot_precompile(dst, aotdir, &st) == 0 && st.translated > 0) {
                char msg[160];
                snprintf(msg, sizeof(msg),
                         "AOT: %d фн → ARM64 (%lld→%lld Б), кэш %s",
                         st.translated, (long long)st.x86_bytes,
                         (long long)st.arm_bytes, aotdir);
                ncx_progress(NCX_STAGE_AOT, 100, msg);
            } else {
                ncx_progress(NCX_STAGE_AOT, 100,
                             "AOT: секции не найдены — продолжаем на TCG");
            }
        }
        char ej[4096];
        snprintf(ej, sizeof(ej),
            "{\"ok\":true,\"kind\":%d,\"mode\":%d,\"exe\":\"%s\","
            "\"lowmem\":%s,\"guest_ram_mb\":%d,\"smp\":%d}",
            kind, mode, dst, E.profile.enabled ? "true" : "false",
            E.profile.guest_ram_mb, E.profile.smp);
        snprintf(E.engine_json, sizeof(E.engine_json), "%s", ej);
        ncx_write_file(engine_json_path(out, sizeof(out)), ej, (int)strlen(ej));

    } else if (kind == NCX_KIND_DISK) {
        ncx_progress(NCX_STAGE_DISK, 10, "проверка дискового образа");
        long long sz = 0;
        char disk[600];
        snprintf(disk, sizeof(disk), "%s", src);
        if (ncx_qcow2_probe(src, &sz) == 0) {
            /* уже qcow2 — используем как есть */
        } else {
            /* VHD fixed → raw; vmdk/прочее → qemu-img (если есть) */
            char detail2[128] = "";
            ncx_classify(src, detail2, sizeof(detail2));
            if (strstr(detail2, "vhd")) {
                long long datasz = ncx_vhd_data_size(src);
                if (datasz <= 0) {
                    snprintf(E.last_error, sizeof(E.last_error),
                             "VHD не fixed (динамический) — нужен qemu-img convert");
                    ncx_progress(NCX_STAGE_ERROR, 0, E.last_error);
                    goto fail;
                }
                char raw[600];
                snprintf(raw, sizeof(raw), "%s/engine/disks/converted.raw", ncx_data_dir());
                if (ncx_vhd_fixed_to_raw(src, raw, NULL) != 0) {
                    snprintf(E.last_error, sizeof(E.last_error), "конвертация VHD не удалась");
                    ncx_progress(NCX_STAGE_ERROR, 0, E.last_error);
                    goto fail;
                }
                snprintf(disk, sizeof(disk), "%s", raw);
            } else if (ncx_tool_available("qemu-img")) {
                char qi[600], raw[600], cmd[2048];
                ncx_find_tool("qemu-img", qi, sizeof(qi));
                snprintf(raw, sizeof(raw), "%s/engine/disks/converted.qcow2", ncx_data_dir());
                /* синхронная конвертация */
                snprintf(cmd, sizeof(cmd), "\"%s\" convert -O qcow2 \"%s\" \"%s\"", qi, src, raw);
                int st = system(cmd);
                if (st != 0) {
                    snprintf(E.last_error, sizeof(E.last_error), "qemu-img convert failed (%d)", st);
                    ncx_progress(NCX_STAGE_ERROR, 0, E.last_error);
                    goto fail;
                }
                snprintf(disk, sizeof(disk), "%s", raw);
            } else {
                snprintf(E.last_error, sizeof(E.last_error),
                         "образ не qcow2 и qemu-img отсутствует — положите qemu-img в engine/bin "
                         "или преобразуйте образ в qcow2");
                ncx_progress(NCX_STAGE_ERROR, 0, E.last_error);
                goto fail;
            }
        }
        char ej[4096];
        snprintf(ej, sizeof(ej),
            "{\"ok\":true,\"kind\":%d,\"mode\":%d,\"disk\":\"%s\","
            "\"lowmem\":%s,\"guest_ram_mb\":%d,\"smp\":%d,\"rgb565\":%s,\"cache\":\"unsafe\"}",
            kind, mode, disk, E.profile.enabled ? "true" : "false",
            E.profile.guest_ram_mb, E.profile.smp, E.profile.rgb565 ? "true" : "false");
        snprintf(E.engine_json, sizeof(E.engine_json), "%s", ej);
        ncx_write_file(engine_json_path(out, sizeof(out)), ej, (int)strlen(ej));
    } else if (kind == NCX_KIND_FLOPPY) {
        /* Загрузочный floppy (KolibriOS и др.): копируем как есть, qemu -boot a */
        ncx_progress(NCX_STAGE_CONFIG, 40, "загрузочный floppy (KolibriOS и др.)");
        char dir[640], dst[1400], ej[700];
        snprintf(dir, sizeof(dir), "%s/engine/floppy", ncx_data_dir());
        ncx_mkdirs(dir);
        snprintf(dst, sizeof(dst), "%s/image.img", dir);
        if (ncx_copy_file(src, dst, NULL) != 0) {
            snprintf(E.last_error, sizeof(E.last_error), "копирование floppy не удалось");
            ncx_progress(NCX_STAGE_ERROR, 0, E.last_error);
            goto fail;
        }
        snprintf(ej, sizeof(ej),
            "{\"ok\":true,\"kind\":%d,\"mode\":%d,\"floppy\":\"%s\","
            "\"lowmem\":%s,\"ram_mb\":64,\"smp\":1,\"rgb565\":%s}",
            kind, mode, dst, E.profile.enabled ? "true" : "false",
            E.profile.rgb565 ? "true" : "false");
        snprintf(E.engine_json, sizeof(E.engine_json), "%s", ej);
        ncx_write_file(engine_json_path(out, sizeof(out)), ej, (int)strlen(ej));
    } else {
        snprintf(E.last_error, sizeof(E.last_error), "неизвестный тип образа (%s)", detail);
        ncx_progress(NCX_STAGE_ERROR, 0, E.last_error);
        goto fail;
    }

    ncx_progress(NCX_STAGE_DONE, 100, "подготовка завершена");
    snprintf(out, sizeof(out),
             "{\"ok\":true,\"mode\":%d,\"engine\":%s,\"lowmem\":%s,\"guest_ram_mb\":%d}",
             mode, E.engine_json, E.profile.enabled ? "true" : "false",
             E.profile.guest_ram_mb);
    snprintf(g_prep_result, sizeof(g_prep_result), "%s", out);
    return 0;

fail: {
    char e[700];
    json_escape(E.last_error, e, sizeof(e));
    snprintf(g_prep_result, sizeof(g_prep_result), "{\"ok\":false,\"error\":\"%s\"}", e);
    snprintf(E.engine_json, sizeof(E.engine_json), "{\"ok\":false,\"error\":\"%s\"}", e);
    return -1;
}
}

const char *ncx_prepare_result(void) {
    return g_prep_result[0] ? g_prep_result : "{\"ok\":false,\"error\":\"нет результата\"}";
}

/* ————— LAUNCH ————— */
static void *qmp_connect_thread(void *arg) {
    (void)arg;
    for (int i = 0; i < 50; i++) {
        if (ncx_qmp_connect(E.qmp_sock, 300) == 0) {
            E.qmp_ready = 1;
            ncx_log("qmp ready");
            return NULL;
        }
        if (!E.running) return NULL;
        usleep(100 * 1000);
    }
    ncx_log("qmp connect timeout (ok для контейнера)");
    return NULL;
}

long ncx_launch(int mode, const char *src, const char *opts_json) {
    if (!E.inited) return -1;
    if (E.running) ncx_stop();

    if (mode == NCX_MODE_AUTO) {
        /* берём из engine.json или выбираем заново */
        char m[16];
        mode = ncx_json_get(E.engine_json, "mode", m, sizeof(m)) > 0 ? atoi(m)
               : ncx_choose_mode(NCX_KIND_UNKNOWN);
        if (mode == NCX_MODE_AUTO)
            mode = ncx_choose_mode(ncx_classify(src, NULL, 0));
    }
    E.mode = mode;
    snprintf(E.src, sizeof(E.src), "%s", src ? src : "");
    E.last_error[0] = 0;
    E.qmp_ready = 0;

    /* приоритет + привязка к быстрым ядрам ДО fork (наследуется детьми) */
    ncx_raise_priority();
    uint64_t mask = ncx_big_core_mask(E.profile.smp > 0 ? E.profile.smp : 2);
    ncx_pin_self(mask);

    ncx_progress(NCX_STAGE_CONFIG, 90, "запуск движка");

    if (mode == NCX_MODE_CONTAINER || mode == NCX_MODE_BOX_WINE) {
        char rootfs[600] = "", box_path[600] = "", session[1024] = "", exe[600] = "";
        char mode_s[8] = "", kind_s[8] = "";
        ncx_json_get(E.engine_json, "rootfs", rootfs, sizeof(rootfs));
        ncx_json_get(E.engine_json, "box_path", box_path, sizeof(box_path));
        ncx_json_get(E.engine_json, "session", session, sizeof(session));
        ncx_json_get(E.engine_json, "exe", exe, sizeof(exe));
        ncx_json_get(E.engine_json, "kind", kind_s, sizeof(kind_s));
        (void)mode_s; (void)kind_s;
        if (!rootfs[0]) snprintf(rootfs, sizeof(rootfs), "%s/engine/rootfs", ncx_data_dir());

        char **argv = NULL;
        int rc;
        if (mode == NCX_MODE_BOX_WINE && exe[0]) {
            char wine[600];
            ncx_find_tool("wine", wine, sizeof(wine));
            rc = ncx_fastexe_build_argv(&argv, exe, rootfs,
                                         sizeof(void *) == 8, box_path, wine);
        } else {
            int use_root = 0; /* proot по умолчанию; root-доступ детектится на устройстве */
            char su[64];
            if (ncx_find_tool("su", su, sizeof(su)) == 0) {
                /* су-режим: используем chroot через su -c (запускается как есть при наличии прав) */
                use_root = 0;
            }
            rc = ncx_container_build_argv(&argv, rootfs, session,
                                          sizeof(void *) == 8, box_path, use_root);
        }
        if (rc != 0 || !argv) {
            snprintf(E.last_error, sizeof(E.last_error), "не удалось собрать команду контейнера");
            return -1;
        }
        /* окружение: PATH движка, Box86/64-переменные (отдельные NUL-строки) */
        char bin[600];
        snprintf(bin, sizeof(bin), "%s/files/engine/bin", ncx_data_dir());
        static char e1[700], e2[700];
        snprintf(e1, sizeof(e1), "PATH=%s:/system/bin:/system/xbin:/bin", bin);
        snprintf(e2, sizeof(e2), "LD_LIBRARY_PATH=%s", bin);
        static char envz[2048];
        int off = 0;
        off += snprintf(envz + off, sizeof(envz) - (size_t)off, "%s", e1) + 1;
        off += snprintf(envz + off, sizeof(envz) - (size_t)off, "%s", e2) + 1;
        off += snprintf(envz + off, sizeof(envz) - (size_t)off, "BOX86_LOG=0") + 1;
        off += snprintf(envz + off, sizeof(envz) - (size_t)off, "BOX64_LOG=0") + 1;
        off += snprintf(envz + off, sizeof(envz) - (size_t)off, "HOME=/") + 1;
        snprintf(envz + off, sizeof(envz) - (size_t)off, "TERM=xterm-256color");

        if (ncx_spawn(&E.child, argv, envz, mask, "container") != 0) {
            snprintf(E.last_error, sizeof(E.last_error), "fork/exec не удался: %s", strerror(errno));
            for (char **p = argv; p && *p; p++) free(*p);
            free(argv);
            return -1;
        }
        for (char **p = argv; *p; p++) free(*p);
        free(argv);

    } else if (mode == NCX_MODE_KVM || mode == NCX_MODE_TCG) {
        char disk[600] = "", cdrom[600] = "", floppy[600] = "";
        ncx_json_get(E.engine_json, "disk", disk, sizeof(disk));
        ncx_json_get(E.engine_json, "cdrom", cdrom, sizeof(cdrom));
        ncx_json_get(E.engine_json, "floppy", floppy, sizeof(floppy));
        if (!disk[0] && !floppy[0]) {
            snprintf(E.last_error, sizeof(E.last_error), "диск/флоппи не подготовлен (engine.json)");
            return -1;
        }
        snprintf(E.qmp_sock, sizeof(E.qmp_sock), "%s/engine/qmp.sock", ncx_data_dir());
        unlink(E.qmp_sock);

        char extra[1024];
        ncx_json_get(E.flags, "extra", extra, sizeof(extra));
        char virtio_iso[700];
        ncx_json_get(E.engine_json, "virtio_iso", virtio_iso, sizeof(virtio_iso));

        ncx_vm_cfg_t cfg;
        memset(&cfg, 0, sizeof(cfg));
        cfg.mode = mode;
        cfg.ram_mb = E.profile.guest_ram_mb > 0 ? E.profile.guest_ram_mb : 512;
        cfg.smp = E.profile.smp > 0 ? E.profile.smp : 2;
        /* явные значения engine.json (floppy: ram_mb=64, smp=1) — приоритет */
        {
            char jv[16];
            if (ncx_json_get(E.engine_json, "ram_mb", jv, sizeof(jv)) > 0 && atoll(jv) > 0)
                cfg.ram_mb = atoll(jv);
            if (ncx_json_get(E.engine_json, "smp", jv, sizeof(jv)) > 0 && atoi(jv) > 0)
                cfg.smp = atoi(jv);
        }
        cfg.rgb565 = E.profile.rgb565;
        cfg.lowmem = E.profile.enabled;
        cfg.disk = disk[0] ? disk : NULL;
        cfg.floppy = floppy[0] ? floppy : NULL;
        cfg.cdrom = cdrom[0] ? cdrom : (virtio_iso[0] ? virtio_iso : NULL);
        cfg.qmp_sock = E.qmp_sock;
        cfg.extra_args = extra[0] ? extra : NULL;
        cfg.vnc_banned = 1;
        /* headless: флаг из E.flags/opts либо автоопределение Android без дисплея */
        {
            char hd[8] = "";
            if (ncx_json_get(E.flags, "headless", hd, sizeof(hd)) > 0)
                cfg.headless = atoi(hd);
            else if (opts_json && ncx_json_get(opts_json, "headless", hd, sizeof(hd)) > 0)
                cfg.headless = atoi(hd);
            if (getenv("ANDROID_ROOT") && !getenv("DISPLAY"))
                cfg.headless = 1;
        }

        char err[512] = "";
        char **argv = ncx_vm_build_argv(&cfg, err, sizeof(err));
        if (!argv) {
            snprintf(E.last_error, sizeof(E.last_error), "%s", err);
            ncx_progress(NCX_STAGE_ERROR, 0, err);
            return -1;
        }
        if (ncx_spawn(&E.child, argv, NULL, mask, "qemu") != 0) {
            snprintf(E.last_error, sizeof(E.last_error), "запуск qemu не удался");
            for (char **p = argv; *p; p++) free(*p);
            free(argv);
            return -1;
        }
        for (char **p = argv; *p; p++) free(*p);
        free(argv);

        E.qmp_thread_started = 1;
        pthread_create(&E.qmp_thread, NULL, qmp_connect_thread, NULL);
    } else {
        snprintf(E.last_error, sizeof(E.last_error), "неподдерживаемый режим %d", mode);
        return -1;
    }

    /* кадровый буфер прямого вывода (для контейнера/X-пути и shm-рендера) */
    ncx_fb_create(1024, 600);
    ncx_input_open_channel();

    E.running = 1;
    E.started_ms = now_ms();
    ncx_progress(NCX_STAGE_DONE, 100, "движок запущен");
    ncx_log("launched mode=%s pid=%d", ncx_mode_name(mode), E.child.pid);
    return E.child.pid;
}

int ncx_stop(void) {
    if (!E.running && E.child.pid <= 0) return 0;
    ncx_log("stopping pid=%d qmp=%d", E.child.pid, E.qmp_ready);
    if (E.qmp_ready) {
        ncx_qmp_quit();
        for (int i = 0; i < 10 && ncx_alive(E.child.pid); i++) usleep(100 * 1000);
    }
    ncx_kill_tree(&E.child, SIGTERM);
    usleep(400 * 1000);
    if (ncx_alive(E.child.pid)) ncx_kill_tree(&E.child, SIGKILL);
    if (E.qmp_thread_started) { pthread_join(E.qmp_thread, NULL); E.qmp_thread_started = 0; }
    ncx_qmp_close();
    E.running = 0;
    E.qmp_ready = 0;
    E.child.pid = -1;
    return 0;
}

static void tail_log(const char *path, char *out, int cap) {
    out[0] = 0;
    FILE *f = fopen(path, "rb");
    if (!f) return;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    long want = cap - 1;
    if (sz > want) fseek(f, sz - want, SEEK_SET);
    else fseek(f, 0, SEEK_SET);
    size_t n = fread(out, 1, (size_t)want, f);
    out[n] = 0;
    fclose(f);
}

int ncx_status_json(char *buf, int cap) {
    int alive = E.running && ncx_alive(E.child.pid);
    if (E.running && !alive && E.child.pid > 0) E.running = 0;
    int rss = alive ? ncx_rss_mb(E.child.pid) : -1;
    const ncx_fb_meta_t *m = ncx_fb_meta();
    int frame = m ? (int)m->frame_id : 0;

    char logp[600], logt[600];
    snprintf(logp, sizeof(logp), "%s/engine/logs/%s.log", ncx_data_dir(),
             E.mode == NCX_MODE_TCG || E.mode == NCX_MODE_KVM ? "qemu" : "container");
    tail_log(logp, logt, sizeof(logt));
    char esc[1400];
    json_escape(logt, esc, sizeof(esc));
    char esc_err[700];
    json_escape(E.last_error, esc_err, sizeof(esc_err));

    return snprintf(buf, cap,
        "{\"running\":%s,\"pid\":%d,\"mode\":%d,\"mode_name\":\"%s\","
        "\"rss_mb\":%d,\"frame\":%d,\"qmp\":%s,\"lowmem\":%s,"
        "\"guest_ram_mb\":%d,\"error\":\"%s\",\"log\":\"%s\",\"src\":\"%s\"}",
        alive ? "true" : "false",
        alive ? E.child.pid : 0,
        E.mode, ncx_mode_name(E.mode),
        rss < 0 ? 0 : rss, frame,
        E.qmp_ready ? "true" : "false",
        E.profile.enabled ? "true" : "false",
        E.profile.guest_ram_mb,
        esc_err, esc, E.src);
}

int ncx_set_flags(const char *json) {
    if (!json) return -1;
    snprintf(E.flags, sizeof(E.flags), "%s", json);
    char mo[16];
    if (ncx_json_get(json, "mode_override", mo, sizeof(mo)) > 0) {
        /* принудительный режим применяется при следующем launch — уже учтён в Kotlin */
    }
    ncx_log("flags set: %s", json);
    return 0;
}

int ncx_snapshot(int save, const char *name, char *buf, int cap) {
    long long t0 = now_ms();
    char nm[128];
    snprintf(nm, sizeof(nm), "%s", (name && *name) ? name : "ncx_snap");
    char err[700] = "";

    if (E.mode == NCX_MODE_KVM || E.mode == NCX_MODE_TCG) {
        if (!E.qmp_ready) {
            snprintf(buf, (size_t)cap,
                     "{\"ok\":false,\"ms\":0,\"error\":\"QMP не подключён (VM не в этом сеансе)\"}");
            return -1;
        }
        int r = save ? ncx_qmp_savevm(nm, err, sizeof(err))
                     : ncx_qmp_loadvm(nm, err, sizeof(err));
        long long ms = now_ms() - t0;
        char e[700];
        json_escape(r == 0 ? "" : err, e, sizeof(e));
        snprintf(buf, (size_t)cap, "{\"ok\":%s,\"ms\":%lld,\"name\":\"%s\",\"error\":\"%s\"}",
                 r == 0 ? "true" : "false", ms, nm, e);
        return r == 0 ? 0 : -1;
    }

    if (E.mode == NCX_MODE_CONTAINER || E.mode == NCX_MODE_BOX_WINE) {
        /* Контейнер: снапшот = архив rootfs (или только /proc-less дельты при root+overlay).
         * proot без root не даёт overlay-дельту — архивируем целиком, минуя виртуальные ФС. */
        char rootfs[600];
        ncx_json_get(E.engine_json, "rootfs", rootfs, sizeof(rootfs));
        if (!rootfs[0]) snprintf(rootfs, sizeof(rootfs), "%s/engine/rootfs", ncx_data_dir());
        char snap[1200];
        snprintf(snap, sizeof(snap), "%s/engine/snaps/%s.tar.gz", ncx_data_dir(), nm);

        char tar[600];
        int have_tar = ncx_find_tool("tar", tar, sizeof(tar)) == 0;
        if (!have_tar) {
            snprintf(buf, (size_t)cap,
                     "{\"ok\":false,\"ms\":0,\"error\":\"tar отсутствует на устройстве\"}");
            return -1;
        }
        char cmd[3000];
        snprintf(cmd, sizeof(cmd),
                 "\"%s\" -C \"%s\" --exclude=./proc --exclude=./sys "
                 "-czf \"%s\" . 2>/dev/null", tar, rootfs, snap);
        int st = system(cmd);
        long long ms = now_ms() - t0;
        snprintf(buf, (size_t)cap, "{\"ok\":%s,\"ms\":%lld,\"name\":\"%s\",\"path\":\"%s\"}",
                 st == 0 ? "true" : "false", ms, nm, snap);
        return st == 0 ? 0 : -1;
    }

    snprintf(buf, (size_t)cap, "{\"ok\":false,\"ms\":0,\"error\":\"режим не поддерживает снапшоты\"}");
    return -1;
}
