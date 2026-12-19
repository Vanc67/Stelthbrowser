/* nx_common.c — утилиты, лог, минимальный JSON-геттер. Портативно (хост-тесты). */
#define _GNU_SOURCE
#include "ncx.h"

#include <errno.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#ifdef __ANDROID__
#include <android/log.h>
#endif

static char g_data_dir[512];

void ncx_set_data_dir(const char *dir) {
    snprintf(g_data_dir, sizeof(g_data_dir), "%s", dir ? dir : "");
}

const char *ncx_data_dir(void) { return g_data_dir; }

void ncx_log(const char *fmt, ...) {
    char line[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);

    /* всегда пишем в журнал движка */
    if (g_data_dir[0]) {
        char p[600];
        snprintf(p, sizeof(p), "%s/engine", g_data_dir);
        ncx_mkdirs(p);
        snprintf(p, sizeof(p), "%s/engine/ncx.log", g_data_dir);
        FILE *f = fopen(p, "a");
        if (f) {
            time_t t = time(NULL);
            struct tm tm;
            localtime_r(&t, &tm);
            fprintf(f, "%02d:%02d:%02d %s\n", tm.tm_hour, tm.tm_min, tm.tm_sec, line);
            fclose(f);
        }
    }
#ifdef __ANDROID__
    __android_log_print(ANDROID_LOG_INFO, "NCX", "%s", line);
#else
    fprintf(stderr, "[NCX] %s\n", line);
#endif
}

int ncx_read_file(const char *path, char *buf, int cap) {
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    int n = (int)fread(buf, 1, (size_t)(cap - 1), f);
    fclose(f);
    if (n < 0) n = 0;
    buf[n] = 0;
    return n;
}

int ncx_read_file_bin(const char *path, uint8_t *buf, int cap) {
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    int n = (int)fread(buf, 1, (size_t)cap, f);
    fclose(f);
    return n;
}

int ncx_path_exists(const char *path) {
    struct stat st;
    return path && stat(path, &st) == 0;
}

int ncx_mkdirs(const char *path) {
    if (!path || !*path) return -1;
    char tmp[512];
    snprintf(tmp, sizeof(tmp), "%s", path);
    size_t n = strlen(tmp);
    if (n && tmp[n - 1] == '/') tmp[n - 1] = 0;
    for (char *p = tmp + 1; *p; ++p) {
        if (*p == '/') {
            *p = 0;
            mkdir(tmp, 0755);
            *p = '/';
        }
    }
    return mkdir(tmp, 0755) == 0 || errno == EEXIST ? 0 : -1;
}

int ncx_write_file(const char *path, const void *data, int len) {
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    size_t w = fwrite(data, 1, (size_t)len, f);
    fclose(f);
    return w == (size_t)len ? 0 : -1;
}

int ncx_copy_file(const char *src, const char *dst, void (*cb)(int pct)) {
    FILE *in = fopen(src, "rb");
    if (!in) return -1;
    FILE *out = fopen(dst, "wb");
    if (!out) { fclose(in); return -1; }
    fseek(in, 0, SEEK_END);
    long total = ftell(in);
    fseek(in, 0, SEEK_SET);
    char buf[64 * 1024];
    long done = 0;
    int last = -1;
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), in)) > 0) {
        if (fwrite(buf, 1, n, out) != n) { fclose(in); fclose(out); return -1; }
        done += (long)n;
        if (cb && total > 0) {
            int pct = (int)(done * 100 / total);
            if (pct != last) { cb(pct); last = pct; }
        }
    }
    fclose(in);
    fclose(out);
    if (cb) cb(100);
    return 0;
}

/* Минимальный геттер значений из плоского JSON, который пишем сами:
 * поддерживает строки ("k":"v"), числа и bool. Не полноценный парсер —
 * вход всегда наш собственный конфиг. */
int ncx_json_get(const char *json, const char *key, char *out, int cap) {
    if (!json || !key || !out || cap <= 0) return -1;
    out[0] = 0;
    char pat[96];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    const char *p = strstr(json, pat);
    if (!p) return -1;
    p += strlen(pat);
    while (*p == ' ' || *p == ':') p++;
    if (*p == '"') {
        p++;
        int i = 0;
        while (*p && *p != '"' && i < cap - 1) {
            if (*p == '\\' && p[1]) p++;
            out[i++] = *p++;
        }
        out[i] = 0;
        return i;
    }
    int i = 0;
    while (*p && *p != ',' && *p != '}' && *p != ' ' && i < cap - 1) out[i++] = *p++;
    out[i] = 0;
    return i;
}

long long ncx_json_get_ll(const char *json, const char *key, long long def) {
    char tmp[64];
    if (ncx_json_get(json, key, tmp, sizeof(tmp)) < 0) return def;
    char *end = NULL;
    long long v = strtoll(tmp, &end, 10);
    if (end == tmp) return def;
    return v;
}

const char *ncx_kind_name(int kind) {
    switch (kind) {
        case NCX_KIND_LINUX: return "linux";
        case NCX_KIND_WINDOWS_ISO: return "windows_iso";
        case NCX_KIND_EXE: return "exe";
        case NCX_KIND_DISK: return "disk";
        case NCX_KIND_SQUASH: return "squashfs";
        case NCX_KIND_EXT4: return "ext4";
        case NCX_KIND_BOOTIMG: return "bootimg";
        default: return "unknown";
    }
}

const char *ncx_mode_name(int mode) {
    switch (mode) {
        case NCX_MODE_CONTAINER: return "container";
        case NCX_MODE_KVM: return "kvm";
        case NCX_MODE_TCG: return "tcg";
        case NCX_MODE_BOX_WINE: return "box_wine";
        default: return "auto";
    }
}
