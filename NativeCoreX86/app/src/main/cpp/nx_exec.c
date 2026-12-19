/* nx_exec.c — запуск/мониторинг дочерних процессов движка. */
#define _GNU_SOURCE
#include "ncx.h"

#include <errno.h>
#include <fcntl.h>
#include <sched.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

int ncx_alive(int pid) {
    if (pid <= 0) return 0;
    return kill((pid_t)pid, 0) == 0 || errno == EPERM;
}

int ncx_rss_mb(int pid) {
    char path[64], buf[4096];
    snprintf(path, sizeof(path), "/proc/%d/status", pid);
    if (ncx_read_file(path, buf, sizeof(buf)) < 0) return -1;
    char *p = strstr(buf, "VmRSS:");
    if (!p) return -1;
    long kb = strtol(p + 6, NULL, 10);
    return (int)(kb / 1024);
}

int ncx_kill_tree(ncx_child_t *c, int sig) {
    if (!c || c->pid <= 0) return -1;
    int r = 0;
    if (c->pgid > 0) r = kill(-(pid_t)c->pgid, sig);
    if (r != 0) r = kill((pid_t)c->pid, sig);
    return r;
}

int ncx_find_tool(const char *name, char *out, int cap) {
    /* 1) каталог движка рядом с приложением */
    if (ncx_data_dir()[0]) {
        snprintf(out, (size_t)cap, "%s/files/engine/bin/%s", ncx_data_dir(), name);
        if (access(out, X_OK) == 0) return 0;
        snprintf(out, (size_t)cap, "%s/engine/bin/%s", ncx_data_dir(), name);
        if (access(out, X_OK) == 0) return 0;
    }
    /* 2) PATH */
    const char *path = getenv("PATH");
    if (!path) path = "/system/bin:/system/xbin:/bin";
    char tmp[1024];
    snprintf(tmp, sizeof(tmp), "%s", path);
    for (char *dir = strtok(tmp, ":"); dir; dir = strtok(NULL, ":")) {
        snprintf(out, (size_t)cap, "%s/%s", dir, name);
        if (access(out, X_OK) == 0) return 0;
    }
    /* оставляем «голое» имя — execvp ещё найдёт/попытается */
    snprintf(out, (size_t)cap, "%s", name);
    return -1;
}

int ncx_tool_available(const char *name) {
    char p[600];
    return ncx_find_tool(name, p, sizeof(p)) == 0;
}

int ncx_spawn(ncx_child_t *out, char *const argv[], const char *env_extra,
              uint64_t pin_mask, const char *name) {
    if (!out || !argv || !argv[0]) return -1;
    memset(out, 0, sizeof(*out));
    out->pid = -1;

    /* журнал: logs/<name>.log */
    char logpath[600];
    if (ncx_data_dir()[0]) {
        char dir[560];
        snprintf(dir, sizeof(dir), "%s/engine/logs", ncx_data_dir());
        ncx_mkdirs(dir);
        snprintf(logpath, sizeof(logpath), "%s/%s.log", dir, name ? name : "child");
    } else {
        snprintf(logpath, sizeof(logpath), "/tmp/ncx-%s.log", name ? name : "child");
    }

    fflush(stdout);
    fflush(stderr);
    pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        /* дочерний процесс: своя группа (чтобы убивать деревом), nice, affinity */
        setsid();
        int lf = open(logpath, O_WRONLY | O_CREAT | O_APPEND, 0644);
        if (lf >= 0) {
            dup2(lf, 1);
            dup2(lf, 2);
            if (lf > 2) close(lf);
        }
        int dn = open("/dev/null", O_RDONLY);
        if (dn >= 0) { dup2(dn, 0); if (dn > 2) close(dn); }

        /* приоритет: та же лестница, что и у движка */
        setpriority(PRIO_PROCESS, 0, -10);
        if (pin_mask) {
            cpu_set_t set;
            CPU_ZERO(&set);
            for (int i = 0; i < 64; i++)
                if (pin_mask & ((uint64_t)1 << i)) CPU_SET(i, &set);
            sched_setaffinity(0, sizeof(set), &set);
        }
        /* расширенное окружение движка */
        if (env_extra) {
            for (const char *p = env_extra; *p;) {
                putenv((char *)p);
                p += strlen(p) + 1;
            }
        }
        execvp(argv[0], argv);
        /* если не нашли — пробуем абсолютный путь из PATH-обхода */
        _exit(127);
    }
    out->pid = (int)pid;
    out->pgid = (int)pid;   /* setsid() в ребёнке делает pgid==pid */
    snprintf(out->name, sizeof(out->name), "%s", name ? name : "child");
    ncx_log("spawned %s pid=%d argv0=%s log=%s", out->name, out->pid, argv[0], logpath);
    return 0;
}
