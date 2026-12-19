/* nx_hooks.c — диспетчер хуков AOT-движения.
 *
 * Ворота BRK из переведённого кода (см. nx_aot.c) попадают сюда:
 *   • 0x4000|nr  — linux-системный вызов (номер в стиле x86-64), аргументы
 *                  по SysV (rdi,rsi,rdx,rcx,r8,r9). Реализация — напрямую
 *                  POSIX-вызовы хоста Android: файлы идут в реальную ФС
 *                  приложения, сокеты — в ядро Linux. Никаких виртуальных
 *                  IDE/SATA-контроллеров.
 *   • 0x8000|id  — внешний вызов (libc/Win32-импорт): memcpy/malloc/строки
 *                  считаются в памяти процесса напрямую; графика
 *                  (NCX_HOOK_GFX_*) уходит в nx_gles.c → OpenGL ES.
 *
 * regs — 16 значений в порядке {rax,rcx,rdx,rbx,rsp,rbp,rsi,rdi,r8..r15}.
 * Аргументы SysV: rdi=regs[7], rsi=regs[6], rdx=regs[2], rcx=regs[1],
 * r8=regs[8], r9=regs[9]; результат → regs[0] (rax).
 */
#include "nx_aot.h"
#include "nx_gles.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

/* ——— таблица имён → id ——— */
static const struct { const char *name; int id; } NAME_MAP[] = {
    {"exit", NCX_HOOK_EXIT},     {"_exit", NCX_HOOK_EXIT},
    {"open", NCX_HOOK_OPEN},     {"_open", NCX_HOOK_OPEN}, {"open64", NCX_HOOK_OPEN},
    {"close", NCX_HOOK_CLOSE},
    {"read", NCX_HOOK_READ},
    {"write", NCX_HOOK_WRITE},
    {"lseek", NCX_HOOK_LSEEK},   {"_lseek", NCX_HOOK_LSEEK}, {"lseek64", NCX_HOOK_LSEEK},
    {"stat", NCX_HOOK_STAT},     {"stat64", NCX_HOOK_STAT}, {"fstat", NCX_HOOK_STAT},
    {"mkdir", NCX_HOOK_MKDIR},   {"_mkdir", NCX_HOOK_MKDIR},
    {"unlink", NCX_HOOK_UNLINK}, {"remove", NCX_HOOK_UNLINK},
    {"socket", NCX_HOOK_SOCKET},
    {"connect", NCX_HOOK_CONNECT},
    {"send", NCX_HOOK_SEND},     {"sendto", NCX_HOOK_SEND},
    {"recv", NCX_HOOK_RECV},     {"recvfrom", NCX_HOOK_RECV},
    {"bind", NCX_HOOK_BIND},
    {"listen", NCX_HOOK_LISTEN},
    {"memcpy", NCX_HOOK_MEMCPY}, {"_memcpy", NCX_HOOK_MEMCPY},
    {"memset", NCX_HOOK_MEMSET}, {"_memset", NCX_HOOK_MEMSET},
    {"memmove", NCX_HOOK_MEMMOVE},
    {"strlen", NCX_HOOK_STRLEN},
    {"strcmp", NCX_HOOK_STRCMP},
    {"strncmp", NCX_HOOK_STRNCPY},
    {"malloc", NCX_HOOK_MALLOC},
    {"free", NCX_HOOK_FREE},     {"_free", NCX_HOOK_FREE},
    {"write_full", NCX_HOOK_WRITE_FULL},
    {"D3D Present", NCX_HOOK_GFX_PRESENT}, {"Present", NCX_HOOK_GFX_PRESENT},
    {"Blt", NCX_HOOK_GFX_BLIT},  {"BitBlt", NCX_HOOK_GFX_BLIT},
    {"Fill", NCX_HOOK_GFX_FILL},
    {"Clear", NCX_HOOK_D3D_CLEAR},
    {"Draw", NCX_HOOK_D3D_DRAW},
};

int ncx_hook_id_by_name(const char *name) {
    if (!name) return -1;
    for (size_t i = 0; i < sizeof(NAME_MAP) / sizeof(NAME_MAP[0]); i++)
        if (strcmp(NAME_MAP[i].name, name) == 0) return NAME_MAP[i].id;
    return -1;
}

const char *ncx_hook_name(int id) {
    for (size_t i = 0; i < sizeof(NAME_MAP) / sizeof(NAME_MAP[0]); i++)
        if (NAME_MAP[i].id == id) return NAME_MAP[i].name;
    return NULL;
}

/* ——— таблица callback-реализаций ——— */
static ncx_hook_fn g_hooks[NCX_HOOK_COUNT];

void ncx_hook_register(int id, ncx_hook_fn fn) {
    if (id > 0 && id < NCX_HOOK_COUNT) g_hooks[id] = fn;
}

/* ——— дефолтные реализации внешних вызовов ——— */
static int h_memcpy(uint64_t *r, uint64_t *ret) {
    *ret = (uint64_t)(uintptr_t)memcpy((void *)(uintptr_t)r[7], (const void *)(uintptr_t)r[6], (size_t)r[2]);
    return 0;
}
static int h_memset(uint64_t *r, uint64_t *ret) {
    *ret = (uint64_t)(uintptr_t)memset((void *)(uintptr_t)r[7], (int)r[6], (size_t)r[2]);
    return 0;
}
static int h_memmove(uint64_t *r, uint64_t *ret) {
    *ret = (uint64_t)(uintptr_t)memmove((void *)(uintptr_t)r[7], (const void *)(uintptr_t)r[6], (size_t)r[2]);
    return 0;
}
static int h_strlen(uint64_t *r, uint64_t *ret) {
    *ret = (uint64_t)strlen((const char *)(uintptr_t)r[7]);
    return 0;
}
static int h_strcmp(uint64_t *r, uint64_t *ret) {
    *ret = (uint64_t)(int64_t)strcmp((const char *)(uintptr_t)r[7], (const char *)(uintptr_t)r[6]);
    return 0;
}
static int h_strncmp(uint64_t *r, uint64_t *ret) {
    *ret = (uint64_t)(int64_t)strncmp((const char *)(uintptr_t)r[7], (const char *)(uintptr_t)r[6], (size_t)r[2]);
    return 0;
}
static int h_malloc(uint64_t *r, uint64_t *ret) {
    (void)r;
    *ret = (uint64_t)(uintptr_t)malloc((size_t)r[7]);
    return 0;
}
static int h_free(uint64_t *r, uint64_t *ret) {
    (void)ret;
    free((void *)(uintptr_t)r[7]);
    return 0;
}
static int h_exit(uint64_t *r, uint64_t *ret) {
    (void)ret;
    /* гостевой exit — не убиваем процесс: помечаем код возврата */
    *ret = (uint64_t)(int)(r[7] & 0xFF);
    return 0;
}
static int h_write_full(uint64_t *r, uint64_t *ret) {
    size_t n = (size_t)r[2];
    const char *p = (const char *)(uintptr_t)r[6];
    fwrite(p, 1, n, stderr);
    *ret = n;
    return 0;
}
static int h_gfx_present(uint64_t *r, uint64_t *ret) {
    /* rdi = ptr rgb565, rsi = w, rdx = h */
    *ret = (uint64_t)(int64_t)ncx_gles_present((const void *)(uintptr_t)r[7],
                                               (int)r[6], (int)r[2]);
    return 0;
}
static int h_gfx_blit(uint64_t *r, uint64_t *ret) {
    *ret = (uint64_t)(int64_t)ncx_gles_blit((const void *)(uintptr_t)r[7],
                                            (int)r[6], (int)r[2],
                                            (int)r[1], (int)r[8], (int)r[9], (int)r[4]);
    return 0;
}
static int h_gfx_fill(uint64_t *r, uint64_t *ret) {
    *ret = (uint64_t)(int64_t)ncx_gles_fill((int)r[7], (int)r[6], (int)r[2],
                                            (int)r[1], (uint32_t)r[8]);
    return 0;
}
static int h_d3d_clear(uint64_t *r, uint64_t *ret) {
    *ret = (uint64_t)(int64_t)ncx_gles_fill(0, 0, 0, 0, (uint32_t)r[7]);
    return 0;
}
static int h_d3d_draw(uint64_t *r, uint64_t *ret) {
    /* DrawPrimitive → кадр уже в fb движка; выводим на экран (present) */
    (void)r;
    *ret = 0;
    return 0;
}

void ncx_hooks_init_default(void) {
    ncx_hook_register(NCX_HOOK_MEMCPY, h_memcpy);
    ncx_hook_register(NCX_HOOK_MEMSET, h_memset);
    ncx_hook_register(NCX_HOOK_MEMMOVE, h_memmove);
    ncx_hook_register(NCX_HOOK_STRLEN, h_strlen);
    ncx_hook_register(NCX_HOOK_STRCMP, h_strcmp);
    ncx_hook_register(NCX_HOOK_STRNCPY, h_strncmp);
    ncx_hook_register(NCX_HOOK_MALLOC, h_malloc);
    ncx_hook_register(NCX_HOOK_FREE, h_free);
    ncx_hook_register(NCX_HOOK_EXIT, h_exit);
    ncx_hook_register(NCX_HOOK_WRITE_FULL, h_write_full);
    ncx_hook_register(NCX_HOOK_GFX_PRESENT, h_gfx_present);
    ncx_hook_register(NCX_HOOK_GFX_BLIT, h_gfx_blit);
    ncx_hook_register(NCX_HOOK_GFX_FILL, h_gfx_fill);
    ncx_hook_register(NCX_HOOK_D3D_CLEAR, h_d3d_clear);
    ncx_hook_register(NCX_HOOK_D3D_DRAW, h_d3d_draw);
    /* POSIX-хуки открыты по умолчанию: реализуются в syscall-ветке ниже */
}

/* ——— linux-системные вызовы (номера x86-64) ——— */
#define X64_NR_read      0
#define X64_NR_write     1
#define X64_NR_open      2
#define X64_NR_close     3
#define X64_NR_stat      4
#define X64_NR_fstat     5
#define X64_NR_lseek     8
#define X64_NR_mmap      9
#define X64_NR_mprotect  10
#define X64_NR_brk       12
#define X64_NR_pread64   17
#define X64_NR_pwrite64  18
#define X64_NR_access    21
#define X64_NR_nanosleep 35
#define X64_NR_socket    41
#define X64_NR_connect   42
#define X64_NR_sendto    44
#define X64_NR_recvfrom  45
#define X64_NR_bind      49
#define X64_NR_listen    50
#define X64_NR_accept    43
#define X64_NR_exit      60
#define X64_NR_gettimeofday 96
#define X64_NR_getpid    39
#define X64_NR_exit_group 231
#define X64_NR_clock_gettime 228

static int64_t sys_errno(void) { return -errno; }

static int do_syscall(int nr, uint64_t *r, uint64_t *ret) {
    switch (nr) {
    case X64_NR_read:
        *ret = (uint64_t)(int64_t)read((int)r[7], (void *)(uintptr_t)r[6], (size_t)r[2]);
        if ((int64_t)*ret < 0) *ret = (uint64_t)sys_errno();
        return 0;
    case X64_NR_write:
        *ret = (uint64_t)(int64_t)write((int)r[7], (const void *)(uintptr_t)r[6], (size_t)r[2]);
        if ((int64_t)*ret < 0) *ret = (uint64_t)sys_errno();
        return 0;
    case X64_NR_open: {
        /* flags x86-64 = linux-generic, совпадают с Android */
        int fd = open((const char *)(uintptr_t)r[7], (int)r[6], (mode_t)r[1]);
        *ret = (uint64_t)(int64_t)fd;
        if (fd < 0) *ret = (uint64_t)sys_errno();
        return 0;
    }
    case X64_NR_close:
        *ret = (uint64_t)(int64_t)close((int)r[7]);
        if ((int64_t)*ret < 0) *ret = (uint64_t)sys_errno();
        return 0;
    case X64_NR_lseek:
        *ret = (uint64_t)(int64_t)lseek((int)r[7], (off_t)r[6], (int)r[2]);
        if ((int64_t)*ret < 0) *ret = (uint64_t)sys_errno();
        return 0;
    case X64_NR_fstat: {
        struct stat st;
        int rc = fstat((int)r[7], &st);
        if (rc == 0 && r[6]) memcpy((void *)(uintptr_t)r[6], &st,
                                    sizeof(st) < 144 ? sizeof(st) : 144);
        *ret = (uint64_t)(int64_t)rc;
        if (rc < 0) *ret = (uint64_t)sys_errno();
        return 0;
    }
    case X64_NR_stat: {
        struct stat st;
        int rc = stat((const char *)(uintptr_t)r[7], &st);
        if (rc == 0 && r[6]) memcpy((void *)(uintptr_t)r[6], &st,
                                    sizeof(st) < 144 ? sizeof(st) : 144);
        *ret = (uint64_t)(int64_t)rc;
        if (rc < 0) *ret = (uint64_t)sys_errno();
        return 0;
    }
    case X64_NR_access:
        *ret = (uint64_t)(int64_t)access((const char *)(uintptr_t)r[7], (int)r[6]);
        if ((int64_t)*ret < 0) *ret = (uint64_t)sys_errno();
        return 0;
    case X64_NR_socket:
        *ret = (uint64_t)(int64_t)socket((int)r[7], (int)r[6], (int)r[2]);
        if ((int64_t)*ret < 0) *ret = (uint64_t)sys_errno();
        return 0;
    case X64_NR_connect: {
        int rc = connect((int)r[7], (const struct sockaddr *)(uintptr_t)r[6], (socklen_t)r[2]);
        *ret = (uint64_t)(int64_t)rc;
        if (rc < 0) *ret = (uint64_t)sys_errno();
        return 0;
    }
    case X64_NR_bind: {
        int rc = bind((int)r[7], (const struct sockaddr *)(uintptr_t)r[6], (socklen_t)r[2]);
        *ret = (uint64_t)(int64_t)rc;
        if (rc < 0) *ret = (uint64_t)sys_errno();
        return 0;
    }
    case X64_NR_listen:
        *ret = (uint64_t)(int64_t)listen((int)r[7], (int)r[6]);
        if ((int64_t)*ret < 0) *ret = (uint64_t)sys_errno();
        return 0;
    case X64_NR_accept: {
        int rc = accept((int)r[7], (struct sockaddr *)(uintptr_t)r[6],
                        r[2] ? (socklen_t *)(uintptr_t)r[2] : NULL);
        *ret = (uint64_t)(int64_t)rc;
        if (rc < 0) *ret = (uint64_t)sys_errno();
        return 0;
    }
    case X64_NR_sendto:
        *ret = (uint64_t)(int64_t)sendto((int)r[7], (const void *)(uintptr_t)r[6],
                                         (size_t)r[2], (int)r[1],
                                         (const struct sockaddr *)(uintptr_t)r[8],
                                         (socklen_t)r[9]);
        if ((int64_t)*ret < 0) *ret = (uint64_t)sys_errno();
        return 0;
    case X64_NR_recvfrom:
        *ret = (uint64_t)(int64_t)recvfrom((int)r[7], (void *)(uintptr_t)r[6],
                                           (size_t)r[2], (int)r[1],
                                           (struct sockaddr *)(uintptr_t)r[8],
                                           r[9] ? (socklen_t *)(uintptr_t)r[9] : NULL);
        if ((int64_t)*ret < 0) *ret = (uint64_t)sys_errno();
        return 0;
    case X64_NR_gettimeofday: {
        struct timespec ts;
        clock_gettime(CLOCK_REALTIME, &ts);
        if (r[7]) {
            uint64_t *tv = (uint64_t *)(uintptr_t)r[7];
            tv[0] = (uint64_t)ts.tv_sec;
            tv[1] = (uint64_t)ts.tv_nsec / 1000;
        }
        *ret = 0;
        return 0;
    }
    case X64_NR_clock_gettime: {
        struct timespec ts;
        clock_gettime((clockid_t)r[6], &ts);
        if (r[7]) {
            uint64_t *tp = (uint64_t *)(uintptr_t)r[7];
            tp[0] = (uint64_t)ts.tv_sec;
            tp[1] = (uint64_t)ts.tv_nsec;
        }
        *ret = (uint64_t)(int64_t)0;
        return 0;
    }
    case X64_NR_nanosleep: {
        struct timespec req, rem;
        const struct timespec *rq = (const struct timespec *)(uintptr_t)r[7];
        req.tv_sec = (time_t)rq->tv_sec;
        req.tv_nsec = (long)rq->tv_nsec;
        (void)rq;
        *ret = (uint64_t)(int64_t)nanosleep(&req, r[6] ? &rem : NULL);
        if ((int64_t)*ret < 0) *ret = (uint64_t)sys_errno();
        return 0;
    }
    case X64_NR_getpid:
        *ret = (uint64_t)getpid();
        return 0;
    case X64_NR_exit:
    case X64_NR_exit_group:
        *ret = (uint64_t)(r[7] & 0xFF);   /* гостевой выход — код в rax */
        return 0;
    case X64_NR_brk:
    case X64_NR_mmap:
    case X64_NR_mprotect:
        *ret = (uint64_t)sys_errno();     /* -ENOSYS: память гостя — TCG-слой */
        return 0;
    default:
        *ret = (uint64_t)(-(int64_t)ENOSYS);
        return 0;
    }
}

int ncx_hook_dispatch(int hook_id, uint64_t *regs, uint64_t *ret_out) {
    if (!regs || !ret_out) return -1;

    if ((hook_id & 0x4000) == 0x4000) {
        /* системный вызов: номер в младших битах */
        return do_syscall(hook_id & 0x3FFF, regs, ret_out);
    }
    if ((hook_id & 0x8000) == 0x8000) {
        int id = hook_id & 0x7FFF;
        if (id > 0 && id < NCX_HOOK_COUNT && g_hooks[id])
            return g_hooks[id](regs, ret_out);
        /* без callback — пробуем дефолтные POSIX-хуки */
        switch (id) {
        case NCX_HOOK_OPEN:  return do_syscall(X64_NR_open, regs, ret_out);
        case NCX_HOOK_CLOSE: return do_syscall(X64_NR_close, regs, ret_out);
        case NCX_HOOK_READ:  return do_syscall(X64_NR_read, regs, ret_out);
        case NCX_HOOK_WRITE: return do_syscall(X64_NR_write, regs, ret_out);
        case NCX_HOOK_LSEEK: return do_syscall(X64_NR_lseek, regs, ret_out);
        case NCX_HOOK_STAT:  return do_syscall(X64_NR_fstat, regs, ret_out);
        case NCX_HOOK_SOCKET:   return do_syscall(X64_NR_socket, regs, ret_out);
        case NCX_HOOK_CONNECT:  return do_syscall(X64_NR_connect, regs, ret_out);
        case NCX_HOOK_SEND:     return do_syscall(X64_NR_sendto, regs, ret_out);
        case NCX_HOOK_RECV:     return do_syscall(X64_NR_recvfrom, regs, ret_out);
        case NCX_HOOK_BIND:     return do_syscall(X64_NR_bind, regs, ret_out);
        case NCX_HOOK_LISTEN:   return do_syscall(X64_NR_listen, regs, ret_out);
        default:
            *ret_out = (uint64_t)(-(int64_t)ENOSYS);
            return 0;
        }
    }
    return -1;
}
