/* nx_diag.c — диагностика устройства: CPU, память, KVM/AVF, ZRAM. Портативно. */
#define _GNU_SOURCE
#include "ncx.h"

#include <ctype.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/utsname.h>
#include <unistd.h>

static long read_long_cmd(const char *path) {
    char b[64];
    if (ncx_read_file(path, b, sizeof(b)) < 0) return -1;
    return strtoll(b, NULL, 10);
}

static int cpu_max_freq_khz(int cpu) {
    char p[128];
    long v;
    snprintf(p, sizeof(p), "/sys/devices/system/cpu/cpu%d/cpufreq/cpuinfo_max_freq", cpu);
    v = read_long_cmd(p);
    if (v > 0) return (int)v;
    snprintf(p, sizeof(p), "/sys/devices/system/cpu/cpu%d/cpufreq/scaling_max_freq", cpu);
    v = read_long_cmd(p);
    if (v > 0) return (int)v;
    /* fallback: максимальный «cpu MHz» из /proc/cpuinfo */
    FILE *f = fopen("/proc/cpuinfo", "r");
    if (!f) return 0;
    char line[256];
    long best = 0;
    while (fgets(line, sizeof(line), f)) {
        if (strncmp(line, "cpu MHz", 7) == 0) {
            double m = atof(strchr(line, ':') ? strchr(line, ':') + 1 : "0");
            if (m * 1000 > best) best = (long)(m * 1000);
        }
    }
    fclose(f);
    return (int)best;
}

static long meminfo_kb(const char *key) {
    FILE *f = fopen("/proc/meminfo", "r");
    if (!f) return -1;
    char line[256];
    long val = -1;
    size_t klen = strlen(key);
    while (fgets(line, sizeof(line), f)) {
        if (strncmp(line, key, klen) == 0) {
            char *p = line + klen;
            while (*p && !isdigit((unsigned char)*p)) p++;
            val = strtol(p, NULL, 10);
            break;
        }
    }
    fclose(f);
    return val;
}

int ncx_diag(ncx_diag_t *out) {
    if (!out) return -1;
    memset(out, 0, sizeof(*out));

    struct utsname u;
    if (uname(&u) == 0) {
        snprintf(out->arch, sizeof(out->arch), "%s", u.machine);
    }
    out->is64 = (strcmp(out->arch, "aarch64") == 0 || strcmp(out->arch, "x86_64") == 0 ||
                 strcmp(out->arch, "riscv64") == 0);

    int cores = (int)sysconf(_SC_NPROCESSORS_ONLN);
    if (cores < 1) cores = 1;
    out->cores = cores;

    int maxf = 0;
    int freqs[128];
    int n = cores < 128 ? cores : 128;
    for (int i = 0; i < n; i++) {
        freqs[i] = cpu_max_freq_khz(i);
        if (freqs[i] > maxf) maxf = freqs[i];
    }
    int big = 0;
    for (int i = 0; i < n; i++) {
        if (maxf <= 0 || (long long)freqs[i] * 100 >= (long long)maxf * 85) big++;
    }
    if (big < 1) big = cores;
    out->big_cores = big;
    out->max_freq_khz = maxf;

    long tot = meminfo_kb("MemTotal");
    long avail = meminfo_kb("MemAvailable");
    if (avail < 0) avail = meminfo_kb("MemFree");
    out->mem_total_mb = tot > 0 ? tot / 1024 : -1;
    out->mem_avail_mb = avail > 0 ? avail / 1024 : -1;

    int fd = open("/dev/kvm", O_RDWR);
    out->kvm_rw = fd >= 0;
    if (fd >= 0) close(fd);

    out->avf = ncx_path_exists("/apex/com.android.virt/bin/virtmgr") ||
               ncx_path_exists("/system/bin/virtmgr");

    long zram = read_long_cmd("/sys/block/zram0/disksize");
    out->zram_mb = zram > 0 ? (long)(zram / (1024 * 1024)) : -1;
    return 0;
}

int ncx_diag_json(char *buf, int cap) {
    ncx_diag_t d;
    if (ncx_diag(&d) != 0) return snprintf(buf, cap, "{}");
    return snprintf(buf, cap,
        "{\"arch\":\"%s\",\"is64\":%s,\"cores\":%d,\"big_cores\":%d,"
        "\"max_freq_khz\":%ld,\"mem_total_mb\":%ld,\"mem_avail_mb\":%ld,"
        "\"kvm\":%s,\"avf\":%s,\"zram_mb\":%d,\"lowmem\":%s}",
        d.arch, d.is64 ? "true" : "false", d.cores, d.big_cores,
        d.max_freq_khz, d.mem_total_mb, d.mem_avail_mb,
        d.kvm_rw ? "true" : "false", d.avf ? "true" : "false",
        d.zram_mb, (d.mem_total_mb > 0 && d.mem_total_mb <= 1600) ? "true" : "false");
}
