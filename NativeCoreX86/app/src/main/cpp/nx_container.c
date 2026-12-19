/* nx_container.c — Уровень 1: запуск Linux без эмуляции железа.
 *
 * Схема: proot (без root) или chroot (с root) поверх распакованного rootfs,
 * внутри — Box64/Box86 для x86/x86_64-бинарников гостя на ARM-хосте
 * (нативные родные библиотеки Android: libc, OpenGL ES — никакой периферии).
 */
#define _GNU_SOURCE
#include "ncx.h"

#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int ncx_elf_arch(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return NCX_ARCH_UNKNOWN;
    uint8_t h[20];
    int n = (int)fread(h, 1, sizeof(h), f);
    fclose(f);
    if (n < 20 || h[0] != 0x7F || h[1] != 'E' || h[2] != 'L' || h[3] != 'F')
        return NCX_ARCH_UNKNOWN;
    int cls = h[4];
    uint16_t mach = (uint16_t)(h[18] | (h[19] << 8));
    if (cls == 2) {  /* ELF64 */
        if (mach == 183) return NCX_ARCH_ARM64;
        if (mach == 62) return NCX_ARCH_X86_64;
    } else if (cls == 1) {  /* ELF32 */
        if (mach == 40) return NCX_ARCH_ARM;
        if (mach == 3) return NCX_ARCH_X86;
        if (mach == 183) return NCX_ARCH_ARM64; /* некорректно, но не смешиваем */
    }
    return NCX_ARCH_UNKNOWN;
}

int ncx_rootfs_arch(const char *rootfs) {
    const char *cands[] = {"/bin/sh", "/bin/bash", "/usr/bin/sh", "/sbin/init", NULL};
    char p[1024];
    for (int i = 0; cands[i]; i++) {
        snprintf(p, sizeof(p), "%s%s", rootfs, cands[i]);
        int a = ncx_elf_arch(p);
        if (a != NCX_ARCH_UNKNOWN) return a;
    }
    return NCX_ARCH_UNKNOWN;
}

static int needs_box(int host_is64, int root_arch) {
    if (root_arch == NCX_ARCH_X86_64) return 1;
    if (root_arch == NCX_ARCH_X86) return 1;
    (void)host_is64;
    return 0;
}

/*
 * session — строка внутри гостя, например "/bin/sh -lc 'uname -a; exec bash'".
 * argv: proot/chroot … [-- box] session…
 * Массив заканчивается NULL; владение — malloc.
 */
int ncx_container_build_argv(char ***argv_out, const char *rootfs, const char *session,
                             int is64, const char *box_bin, int use_root) {
    if (!argv_out || !rootfs) return -1;
    char proot[600], chroot[600];
    int have_proot = ncx_find_tool("proot", proot, sizeof(proot)) == 0;
    int have_box = box_bin && box_bin[0];

    /* разбор session в argv (простой: по пробелам, кавычки оставляем как есть шеллу) */
    char *sess = strdup(session && *session ? session : "/bin/sh -l");
    char *sargv[64];
    int sn = 0;
    for (char *tok = strtok(sess, " \t"); tok && sn < 63; tok = strtok(NULL, " \t"))
        sargv[sn++] = tok;
    sargv[sn] = NULL;

    char **av = calloc(64, sizeof(char *));
    if (!av) { free(sess); return -1; }
    int n = 0;

    if (!use_root && have_proot) {
        av[n++] = strdup(proot);
        av[n++] = strdup("-0");                    /* притвориться root внутри */
        av[n++] = strdup("-r"); av[n++] = strdup(rootfs);
        av[n++] = strdup("-b"); av[n++] = strdup("/dev");
        av[n++] = strdup("-b"); av[n++] = strdup("/proc");
        av[n++] = strdup("-b"); av[n++] = strdup("/sys");
        char bindx[1400];
        if (have_box) {
            /* монтируем каталог с бинарниками движка внутрь контейнера */
            char bdir[600];
            snprintf(bdir, sizeof(bdir), "%s", box_bin);
            char *sl = strrchr(bdir, '/');
            if (sl) *sl = 0;
            snprintf(bindx, sizeof(bindx), "%s:/ncx", bdir);
            av[n++] = strdup("-b"); av[n++] = strdup(bindx);
        }
        av[n++] = strdup("-w"); av[n++] = strdup("/");
    } else {
        snprintf(chroot, sizeof(chroot), "chroot");
        av[n++] = strdup(chroot);
        av[n++] = strdup(rootfs);
    }

    int host64 = (sizeof(void *) == 8);
    if (have_box && needs_box(host64, ncx_rootfs_arch(rootfs))) {
        /* BOX64: x86_64-гость | BOX86: x86-гость (или 32-бит хост) */
        char box[600];
        snprintf(box, sizeof(box), "%s", box_bin);
        char *base = strrchr(box, '/');
        base = base ? base + 1 : box;
        int guest_is64 = ncx_rootfs_arch(rootfs) == NCX_ARCH_X86_64 ||
                         (host64 && ncx_rootfs_arch(rootfs) == NCX_ARCH_X86);
        (void)guest_is64;
        if (strcmp(base, "box64") == 0 || host64) {
            av[n++] = strdup(box_bin);
        } else {
            av[n++] = strdup(box_bin);
        }
    }

    for (int i = 0; i < sn; i++) av[n++] = strdup(sargv[i]);
    av[n] = NULL;
    free(sess);

    *argv_out = av;
    return 0;
}

int ncx_fastexe_build_argv(char ***argv_out, const char *exe, const char *rootfs,
                           int is64, const char *box_bin, const char *wine_bin) {
    (void)rootfs; (void)is64;
    if (!argv_out || !exe) return -1;
    char **av = calloc(16, sizeof(char *));
    if (!av) return -1;
    int n = 0;
    if (box_bin && box_bin[0]) av[n++] = strdup(box_bin);
    if (wine_bin && wine_bin[0]) {
        av[n++] = strdup(wine_bin);
        av[n++] = strdup("start");
        av[n++] = strdup("/unix");
    }
    av[n++] = strdup(exe);
    av[n] = NULL;
    *argv_out = av;
    return 0;
}
