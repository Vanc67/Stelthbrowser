/* nx_vm.c — Уровень 2: сборка аргументов QEMU для Windows-гостя.
 * Путь А: -enable-kvm (x86-хост / AVF), путь Б: TCG thread=multi + перебор CPU.
 * Экранный вывод — ТОЛЬКО прямой (SDL/shm), VNC запрещён флагом vnc_banned. */
#define _GNU_SOURCE
#include "ncx.h"

#include <stdlib.h>
#include <string.h>
#include <sys/utsname.h>

int ncx_kvm_usable(void) {
    ncx_diag_t d;
    if (ncx_diag(&d) != 0) return 0;
    if (!d.kvm_rw) return 0;
    /* KVM даёт нативный запуск x86-гостя только на x86-хосте.
     * На ARM-хосте /dev/kvm поддерживает только ARM-гостей (AVF) — для
     * Windows x86 это путь Б (TCG), для ARM-образов — путь А через AVF. */
    if (strcmp(d.arch, "x86_64") == 0 || strcmp(d.arch, "i686") == 0 ||
        strcmp(d.arch, "i386") == 0)
        return 1;
    return 0;
}

char **ncx_vm_build_argv(const ncx_vm_cfg_t *cfg, char *err, int cap) {
    int floppy = cfg && cfg->floppy && cfg->floppy[0];
    if (!cfg || (!cfg->disk && !floppy)) {
        if (err) snprintf(err, (size_t)cap, "не задан диск/флоппи");
        return NULL;
    }
    char qemu[600];
    if (ncx_find_tool("qemu-system-x86_64", qemu, sizeof(qemu)) != 0) {
        if (err)
            snprintf(err, (size_t)cap,
                     "qemu-system-x86_64 не найден — положите его в files/engine/bin/ "
                     "(см. assets/engine/README.txt)");
        return NULL;
    }

    char **av = calloc(48, sizeof(char *));
    if (!av) { if (err) snprintf(err, (size_t)cap, "oom"); return NULL; }
    int n = 0;
    char b[1024];

    av[n++] = strdup(qemu);

    const char *machine = floppy ? "pc" : "q35";
    if (cfg->mode == NCX_MODE_KVM) {
        char mb[64];
        snprintf(mb, sizeof(mb), "%s,accel=kvm", machine);
        av[n++] = strdup("-machine"); av[n++] = strdup(mb);
        av[n++] = strdup("-cpu");     av[n++] = strdup("host");
    } else {
        /* Ультра-оптимизированный TCG: multi-threaded JIT + overcommit PM */
        av[n++] = strdup("-machine"); av[n++] = strdup(machine);
        av[n++] = strdup("-accel");   av[n++] = strdup("tcg,thread=multi");
        av[n++] = strdup("-cpu");
        av[n++] = strdup((cfg->lowmem || floppy) ? "qemu64" : "max");
        if (!floppy) {
            av[n++] = strdup("-overcommit"); av[n++] = strdup("cpu-pm=on");
        }
    }

    snprintf(b, sizeof(b), "%lld", cfg->ram_mb);
    av[n++] = strdup("-m"); av[n++] = strdup(b);
    snprintf(b, sizeof(b), "%d", cfg->smp > 0 ? cfg->smp : 1);
    av[n++] = strdup("-smp"); av[n++] = strdup(b);

    /* Диск: VirtIO + cache=unsafe (кэш в RAM, ТЗ п.2) */
    if (cfg->disk && cfg->disk[0]) {
        snprintf(b, sizeof(b), "file=%s,if=virtio,format=qcow2,cache=unsafe", cfg->disk);
        av[n++] = strdup("-drive"); av[n++] = strdup(b);
    }
    /* Загрузочный floppy (KolibriOS и др.) */
    if (floppy) {
        snprintf(b, sizeof(b), "file=%s,if=floppy,format=raw", cfg->floppy);
        av[n++] = strdup("-drive"); av[n++] = strdup(b);
    }

    if (cfg->cdrom && cfg->cdrom[0]) {
        snprintf(b, sizeof(b), "file=%s,media=cdrom,readonly=on", cfg->cdrom);
        av[n++] = strdup("-drive"); av[n++] = strdup(b);
    }

    /* Сеть: user-mode VirtIO; для floppy — без сети (наш qemu собран без slirp) */
    if (floppy) {
        av[n++] = strdup("-nic"); av[n++] = strdup("none");
    } else {
        av[n++] = strdup("-netdev"); av[n++] = strdup("user,id=n0");
        av[n++] = strdup("-device"); av[n++] = strdup("virtio-net-pci,netdev=n0");
    }

    /* Прямой вывод: SDL без VNC (vnc_banned всегда = 1) */
    if (cfg->headless || (getenv("ANDROID_ROOT") && !getenv("DISPLAY"))) {
        av[n++] = strdup("-display"); av[n++] = strdup("none");
    } else {
        av[n++] = strdup("-display"); av[n++] = strdup("sdl,gl=off");
    }
    av[n++] = strdup("-vga"); av[n++] = strdup(cfg->rgb565 ? "std" : "std");

    /* Ввод: USB-тачпад с абсолютными координатами (прямой клик) */
    if (!floppy) {
        av[n++] = strdup("-usb");
        av[n++] = strdup("-device"); av[n++] = strdup("usb-tablet");
    }

    av[n++] = strdup("-rtc"); av[n++] = strdup("base=localtime");
    av[n++] = strdup("-boot"); av[n++] = strdup(floppy ? "order=a" : "order=c");

    if (cfg->qmp_sock && cfg->qmp_sock[0]) {
        snprintf(b, sizeof(b), "unix:%s,server,nowait", cfg->qmp_sock);
        av[n++] = strdup("-qmp"); av[n++] = strdup(b);
    }

    if (cfg->extra_args && cfg->extra_args[0]) {
        /* пользовательские флаги — токенизируем пробелами (простая схема) */
        char extra[1024];
        snprintf(extra, sizeof(extra), "%s", cfg->extra_args);
        for (char *t = strtok(extra, " \t"); t; t = strtok(NULL, " \t")) {
            av[n++] = strdup(t);
            if (n >= 45) break;
        }
    }
    av[n] = NULL;
    ncx_log("vm argv built: mode=%s ram=%lld smp=%d disk=%s floppy=%s headless=%d",
            ncx_mode_name(cfg->mode), cfg->ram_mb, cfg->smp,
            cfg->disk ? cfg->disk : "-", cfg->floppy ? cfg->floppy : "-",
            cfg->headless);
    return av;
}
