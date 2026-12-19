/* nx_cpu.c — CPU-pinning на быстрые ядра + подъём приоритета. Портативно. */
#define _GNU_SOURCE
#include "ncx.h"

#include <errno.h>
#include <sched.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <unistd.h>

static long cpu_max_freq(int cpu) {
    char p[128], b[32];
    snprintf(p, sizeof(p), "/sys/devices/system/cpu/cpu%d/cpufreq/cpuinfo_max_freq", cpu);
    if (ncx_read_file(p, b, sizeof(b)) > 0) return strtol(b, NULL, 10);
    snprintf(p, sizeof(p), "/sys/devices/system/cpu/cpu%d/cpufreq/scaling_max_freq", cpu);
    if (ncx_read_file(p, b, sizeof(b)) > 0) return strtol(b, NULL, 10);
    return -1;
}

uint64_t ncx_big_core_mask(int limit) {
    int n = (int)sysconf(_SC_NPROCESSORS_ONLN);
    if (n < 1) n = 1;
    if (n > 64) n = 64;

    long maxf = 0;
    long f[64];
    for (int i = 0; i < n; i++) {
        f[i] = cpu_max_freq(i);
        if (f[i] > maxf) maxf = f[i];
    }

    /* Собираем индексы ядер, отсортированные по убыванию частоты («большие» первыми). */
    int order[64];
    for (int i = 0; i < n; i++) order[i] = i;
    for (int i = 1; i < n; i++) {
        int k = order[i], j = i - 1;
        while (j >= 0 && f[order[j]] < f[k]) { order[j + 1] = order[j]; j--; }
        order[j + 1] = k;
    }

    if (limit <= 0 || limit > n) limit = n;
    uint64_t mask = 0;
    int taken = 0;
    for (int i = 0; i < n && taken < limit; i++) {
        int idx = order[i];
        if (maxf <= 0 || f[idx] * 100 >= maxf * 85) {   /* >=85% от максимума = big */
            mask |= (uint64_t)1 << idx;
            taken++;
        }
    }
    /* на однопроцессных/странных системах не оставляем пустую маску */
    if (mask == 0) mask = 1;
    return mask;
}

static int apply_mask(pid_t pid, uint64_t mask) {
    cpu_set_t set;
    CPU_ZERO(&set);
    for (int i = 0; i < 64; i++) {
        if (mask & ((uint64_t)1 << i)) CPU_SET(i, &set);
    }
    if (sched_setaffinity(pid, sizeof(set), &set) != 0) {
        ncx_log("sched_setaffinity(%d) failed: %s", (int)pid, strerror(errno));
        return -1;
    }
    return 0;
}

int ncx_pin_pid(int pid, uint64_t mask) { return apply_mask((pid_t)pid, mask); }

int ncx_pin_self(uint64_t mask) { return apply_mask(0, mask); }

int ncx_raise_priority(void) {
    /* nice -15 требует CAP_SYS_NICE на большинстве ROM — пробуем ступенями. */
    static const int tries[] = {-15, -10, -5, 0};
    for (size_t i = 0; i < sizeof(tries) / sizeof(tries[0]); i++) {
        errno = 0;
        if (setpriority(PRIO_PROCESS, 0, tries[i]) == 0) {
            ncx_log("priority raised to nice=%d", tries[i]);
            return tries[i];
        }
    }
    /* запасной рычаг: SCHED_BATCH не требует прав и снижает влияние background */
    struct sched_param sp = {0};
    sched_setscheduler(0, SCHED_BATCH, &sp);
    ncx_log("priority: fallback SCHED_BATCH (nice минимум недоступен без CAP_SYS_NICE)");
    return -1;
}
