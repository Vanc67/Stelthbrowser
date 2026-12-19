/* nx_lowmem.c — LowMemGuard: профиль под 1 ГБ ОЗУ, swap-файл, контроль давления.
 *
 * Всё, что требует root (swapon, zram, кэш дропа), выполняется best-effort
 * через `su -c`; без root остаются: профиль RAM, mlock-бюджет, монитор PSI
 * и уведомление UI (раздел 2 ТЗ).
 */
#define _GNU_SOURCE
#include "ncx.h"

#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

void ncx_lowmem_profile(long ram_total_mb, long ram_avail_mb, int big_cores, int is64,
                        ncx_lowmem_profile_t *out) {
    if (!out) return;
    int low = (ram_total_mb > 0 && ram_total_mb <= 1600) ||
              (ram_avail_mb > 0 && ram_avail_mb <= 700);
    memset(out, 0, sizeof(*out));
    out->enabled = low;
    out->rgb565 = low ? 1 : 0;
    out->use_virtio = 1;
    out->cache = "unsafe";

    if (low) {
        /* ТЗ: строго 384–512 МБ под гостевую Windows 7.
         * Берём ~40% доступной памяти, зажатые в [384, 512]. */
        long base = ram_avail_mb > 0 ? ram_avail_mb * 4 / 10 : 512;
        if (base < 384) base = 384;
        if (base > 512) base = 512;
        out->guest_ram_mb = (int)base;
        out->smp = big_cores <= 2 ? (big_cores > 0 ? big_cores : 1) : 2;
        if (!is64 && out->smp > 2) out->smp = 2;
    } else {
        long base = ram_total_mb > 0 ? ram_total_mb / 2 : 2048;
        if (base > 4096) base = 4096;
        if (base < 1024) base = 1024;
        out->guest_ram_mb = (int)base;
        out->smp = big_cores > 0 ? (big_cores > 4 ? 4 : big_cores) : 2;
    }
}

static int run_cmd(char *const argv[], int *exit_code) {
    pid_t p = fork();
    if (p < 0) return -1;
    if (p == 0) {
        int dn = open("/dev/null", O_RDWR);
        if (dn >= 0) { dup2(dn, 1); dup2(dn, 2); }
        execvp(argv[0], argv);
        _exit(127);
    }
    int st = 0;
    if (waitpid(p, &st, 0) < 0) return -1;
    if (exit_code) *exit_code = WIFEXITED(st) ? WEXITSTATUS(st) : -1;
    return 0;
}

int ncx_lowmem_enable_swap(long want_mb, char *msg, int msgcap) {
    if (want_mb <= 0) want_mb = 1024;
    char swap_path[600];
    snprintf(swap_path, sizeof(swap_path), "%s/engine/swap.ncx", ncx_data_dir());

    /* 1) Создаём sparse swap-файл (512 КБ шаг — mkswap требует непустой header). */
    int fd = open(swap_path, O_RDWR | O_CREAT | O_TRUNC, 0600);
    if (fd < 0) {
        snprintf(msg, msgcap, "swap: не удалось создать файл (%s)", strerror(errno));
        return -1;
    }
    long long total = (long long)want_mb * 1024 * 1024;
    if (ftruncate(fd, total) != 0) {
        close(fd);
        snprintf(msg, msgcap, "swap: ftruncate failed (%s)", strerror(errno));
        return -1;
    }
    close(fd);

    /* 2) mkswap + swapon: только с root (или шелл-способностями). */
    char mkswap_path[640];
    if (ncx_find_tool("mkswap", mkswap_path, sizeof(mkswap_path)) != 0)
        snprintf(mkswap_path, sizeof(mkswap_path), "mkswap");

    int rc = -1, st = 0;
    char *argv1[] = {"su", "-c", NULL, NULL};
    char cmd[1400];
    snprintf(cmd, sizeof(cmd), "mkswap %s >/dev/null 2>&1 && swapon %s >/dev/null 2>&1",
             swap_path, swap_path);
    argv1[2] = cmd;
    if (run_cmd(argv1, &st) == 0 && st == 0) {
        rc = 0;
    } else {
        /* пробуем напрямую (если процесс уже root — терминал/мод) */
        char *argv2[] = {mkswap_path, swap_path, NULL};
        int st2 = 0;
        if (run_cmd(argv2, &st2) == 0 && st2 == 0) {
            char *argv3[] = {"swapon", swap_path, NULL};
            int st3 = 0;
            if (run_cmd(argv3, &st3) == 0 && st3 == 0) rc = 0;
        }
    }

    /* 3) ZRAM — пробуем sysfs (на части ROM доступен без root). */
    int zram_ok = 0;
    int zfd = open("/sys/block/zram0/disksize", O_WRONLY);
    if (zfd >= 0) {
        char b[32];
        int len = snprintf(b, sizeof(b), "%lld\n", want_mb * 1024 * 1024);
        if (write(zfd, b, (size_t)len) == len) zram_ok = 1;
        close(zfd);
    }

    if (rc == 0) {
        snprintf(msg, msgcap, "swap-файл %ld МБ включен: %s", want_mb, swap_path);
        ncx_log("lowmem: swap enabled (%ld MB)", want_mb);
        return 1;
    }
    if (zram_ok) {
        snprintf(msg, msgcap, "ZRAM disksize выставлен на %ld МБ (mkswap/swapon требует root)", want_mb);
        return 1;
    }
    snprintf(msg, msgcap,
             "swap-файл создан (%ld МБ): %s — включите его вручную (root) или оставьте без свопа; "
             "профиль LowMem сократит RAM гостя до 384–512 МБ",
             want_mb, swap_path);
    ncx_log("lowmem: swap prepared but not activated (no root): %s", swap_path);
    return 0;
}

int ncx_lowmem_pressure(void) {
    /* MemAvailable → 0..100 (100 = полный кайф, 0 = критика). */
    char buf[4096];
    if (ncx_read_file("/proc/meminfo", buf, sizeof(buf)) < 0) return 50;
    long total = -1, avail = -1;
    for (char *line = strtok(buf, "\n"); line; line = strtok(NULL, "\n")) {
        if (strncmp(line, "MemTotal:", 9) == 0) total = strtol(line + 9, NULL, 10);
        else if (strncmp(line, "MemAvailable:", 13) == 0) avail = strtol(line + 13, NULL, 10);
    }
    if (total <= 0) return 50;
    if (avail < 0) avail = 0;
    int pct = (int)(avail * 100 / total);
    return pct < 0 ? 0 : (pct > 100 ? 100 : pct);
}

long ncx_lowmem_lock_budget(void) {
    /* Пробуем поднять RLIMIT_MEMLOCK и залочить уже выделенную память процесса. */
    struct rlimit rl;
    rl.rlim_cur = 64 * 1024 * 1024;
    rl.rlim_max = 64 * 1024 * 1024;
    setrlimit(RLIMIT_MEMLOCK, &rl);
    long kb = -1;
#ifdef __linux__
    /* mlockall(MCL_CURRENT) — минимальный объём; на Android обычно ограничен 64КБ */
    extern int mlockall(int);
    if (mlockall(1 /* MCL_CURRENT */) == 0) kb = 64 * 1024;
    else kb = 0;
#endif
    return kb;
}
