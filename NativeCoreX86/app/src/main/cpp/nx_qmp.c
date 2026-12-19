/* nx_qmp.c — минимальный клиент QEMU Machine Protocol (unix-сокет).
 * Даёт: savevm/loadvm (снапшот «за 2 секунды»), sendkey (панель управления),
 * input-send-event (мышь), quit, query-status. */
#define _GNU_SOURCE
#include "ncx.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

static int g_qmp_fd = -1;
static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;

static int read_until_brace(int fd, char *buf, int cap, int timeout_ms) {
    int total = 0;
    int depth = 0, seen = 0;
    while (total < cap - 1) {
        struct pollfd p = {fd, POLLIN, 0};
        int pr = poll(&p, 1, timeout_ms);
        if (pr <= 0) return total > 0 ? total : -1;
        ssize_t n = read(fd, buf + total, (size_t)(cap - 1 - total));
        if (n <= 0) return total > 0 ? total : -1;
        for (ssize_t i = 0; i < n; i++) {
            char c = buf[total + i];
            if (c == '{') { depth++; seen = 1; }
            else if (c == '}') depth--;
        }
        total += (int)n;
        if (seen && depth <= 0) break;
    }
    buf[total] = 0;
    return total;
}

int ncx_qmp_connect(const char *sock_path, int timeout_ms) {
    if (g_qmp_fd >= 0) ncx_qmp_close();
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    struct sockaddr_un a;
    memset(&a, 0, sizeof(a));
    a.sun_family = AF_UNIX;
    snprintf(a.sun_path, sizeof(a.sun_path), "%s", sock_path);

    int waited = 0;
    while (connect(fd, (struct sockaddr *)&a, sizeof(a)) != 0) {
        if (waited >= timeout_ms) { close(fd); return -1; }
        usleep(100 * 1000);
        waited += 100;
    }

    char greeting[4096];
    if (read_until_brace(fd, greeting, sizeof(greeting), 2000) <= 0) { close(fd); return -1; }

    pthread_mutex_lock(&g_mu);
    g_qmp_fd = fd;
    pthread_mutex_unlock(&g_mu);

    char err[512];
    if (ncx_qmp_cmd("{\"execute\":\"qmp_capabilities\"}", greeting, sizeof(greeting), 2000) < 0) {
        snprintf(err, sizeof(err), "%s", greeting);
        ncx_log("qmp capabilities failed: %s", greeting);
        ncx_qmp_close();
        return -1;
    }
    ncx_log("qmp connected: %s", sock_path);
    return 0;
}

void ncx_qmp_close(void) {
    pthread_mutex_lock(&g_mu);
    if (g_qmp_fd >= 0) close(g_qmp_fd);
    g_qmp_fd = -1;
    pthread_mutex_unlock(&g_mu);
}

int ncx_qmp_alive(void) {
    if (g_qmp_fd < 0) return 0;
    return kill((pid_t)0, 0) == 0; /* fd валиден; точнее — по ответам */
}

int ncx_qmp_cmd(const char *cmd_json, char *reply, int cap, int timeout_ms) {
    pthread_mutex_lock(&g_mu);
    int fd = g_qmp_fd;
    pthread_mutex_unlock(&g_mu);
    if (fd < 0) return -1;

    pthread_mutex_lock(&g_mu);
    ssize_t w = write(fd, cmd_json, strlen(cmd_json));
    pthread_mutex_unlock(&g_mu);
    if (w <= 0) return -1;

    if (reply && cap > 0) {
        int n = read_until_brace(fd, reply, cap, timeout_ms);
        if (n <= 0) return -1;
        if (strstr(reply, "\"error\"")) return -2;
        return 0;
    }
    return 0;
}

/* ————— ключи: "ctrl+alt+del" → QMP sendkey "ctrl-alt-delete" ————— */
static const char *map_key(const char *k) {
    if (strcmp(k, "space") == 0) return "spc";
    if (strcmp(k, "ret") == 0 || strcmp(k, "enter") == 0) return "ret";
    if (strcmp(k, "del") == 0 || strcmp(k, "delete") == 0) return "delete";
    if (strcmp(k, "meta") == 0 || strcmp(k, "win") == 0) return "meta_l";
    if (strcmp(k, "esc") == 0) return "esc";
    if (strcmp(k, "up") == 0 || strcmp(k, "down") == 0 || strcmp(k, "left") == 0 ||
        strcmp(k, "right") == 0) return k;
    if (strncmp(k, "f", 1) && (k[0] >= '0' && k[0] <= '9')) return k;
    return k;
}

int ncx_qmp_sendkey(const char *combo, char *err, int cap) {
    if (!combo || !*combo) return -1;
    char mapped[256];
    int out = 0;
    const char *p = combo;
    while (*p && out < (int)sizeof(mapped) - 1) {
        char tok[64];
        int ti = 0;
        while (*p && *p != '+' && *p != '-' && ti < (int)sizeof(tok) - 1) tok[ti++] = *p++;
        tok[ti] = 0;
        if (*p == '+' || *p == '-') p++;
        if (!tok[0]) continue;
        const char *m = map_key(tok);
        int n = snprintf(mapped + out, sizeof(mapped) - (size_t)out, "%s%s",
                         out ? "-" : "", m);
        if (n > 0) out += n;
    }
    mapped[out] = 0;
    if (!mapped[0]) return -1;

    char cmd[512], reply[4096];
    snprintf(cmd, sizeof(cmd),
             "{\"execute\":\"sendkey\",\"arguments\":{\"keys\":[\"%s\"]}}", mapped);
    int r = ncx_qmp_cmd(cmd, reply, sizeof(reply), 2000);
    if (r != 0 && err) snprintf(err, (size_t)cap, "%s", reply);
    return r == 0 ? 0 : -1;
}

int ncx_qmp_savevm(const char *name, char *err, int cap) {
    char cmd[512], reply[8192];
    snprintf(cmd, sizeof(cmd), "{\"execute\":\"savevm\",\"arguments\":{\"name\":\"%s\"}}", name);
    int r = ncx_qmp_cmd(cmd, reply, sizeof(reply), 8000);
    if (r != 0 && err) snprintf(err, (size_t)cap, "%s", reply);
    return r == 0 ? 0 : -1;
}

int ncx_qmp_loadvm(const char *name, char *err, int cap) {
    char cmd[512], reply[8192];
    snprintf(cmd, sizeof(cmd), "{\"execute\":\"loadvm\",\"arguments\":{\"name\":\"%s\"}}", name);
    int r = ncx_qmp_cmd(cmd, reply, sizeof(reply), 8000);
    if (r != 0 && err) snprintf(err, (size_t)cap, "%s", reply);
    return r == 0 ? 0 : -1;
}

int ncx_qmp_quit(void) {
    char reply[1024];
    return ncx_qmp_cmd("{\"execute\":\"quit\"}", reply, sizeof(reply), 1000) == 0 ? 0 : -1;
}

int ncx_qmp_input_mouse(int type, int x, int y, int buttons) {
    char cmd[1024], reply[4096];
    if (type == 0) {  /* absolute (прямой клик) */
        snprintf(cmd, sizeof(cmd),
            "{\"execute\":\"input-send-event\",\"arguments\":{\"events\":["
            "{\"type\":\"abs\",\"data\":{\"axis\":\"x\",\"value\":%d}},"
            "{\"type\":\"abs\",\"data\":{\"axis\":\"y\",\"value\":%d}},"
            "{\"type\":\"btn\",\"data\":{\"down\":true,\"button\":\"left\"}}"
            "{\"type\":\"btn\",\"data\":{\"down\":false,\"button\":\"left\"}}]}}",
            x, y);
    } else {
        snprintf(cmd, sizeof(cmd),
            "{\"execute\":\"input-send-event\",\"arguments\":{\"events\":["
            "{\"type\":\"rel\",\"data\":{\"axis\":\"x\",\"value\":%d}},"
            "{\"type\":\"rel\",\"data\":{\"axis\":\"y\",\"value\":%d}}]}}",
            x, y);
    }
    (void)buttons;
    int r = ncx_qmp_cmd(cmd, reply, sizeof(reply), 1000);
    return r == 0 ? 0 : -1;
}
