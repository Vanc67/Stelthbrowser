/* nx_render.c — прямой кадровый буфер в shared memory (POSIX) + канал ввода.
 *
 * По схеме из ТЗ: без VNC. Движок пишет RGB565-кадры в memfd/mmap-файл
 * (на старых ядрах без memfd — regular file в data/engine), UI читает тот же
 * диапазон через JNI NewDirectByteBuffer и рисует в Bitmap.
 */
#define _GNU_SOURCE
#include "ncx.h"

#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

#define FB_MAGIC 0x4E434642u /* 'NCFB' */
#define MAX_W 4096
#define MAX_H 4096

static struct {
    ncx_fb_meta_t *meta;
    unsigned char *pixels;   /* 2 буфера: stride*h*2 * 2 */
    size_t px_bytes;
    int fd;
    int is_memfd;
    char path[512];
} g_fb = {0};

static int fb_open(int w, int h) {
    if (g_fb.meta) ncx_fb_destroy();
    if (w < 64 || h < 64 || w > MAX_W || h > MAX_H) return -1;

    size_t one = (size_t)w * h * 2;
    size_t total = sizeof(ncx_fb_meta_t) + one * 2;
    int fd = -1;

#if defined(__NR_memfd_create)
    fd = (int)syscall(__NR_memfd_create, "ncx-fb", 0u);
    if (fd < 0) {
        /* запасной путь: file-backed shared memory (POSIX shm через файл) */
    }
#endif
    g_fb.is_memfd = (fd >= 0);
    if (fd < 0) {
        snprintf(g_fb.path, sizeof(g_fb.path), "%s/engine/fb.mem", ncx_data_dir());
        fd = open(g_fb.path, O_RDWR | O_CREAT | O_TRUNC, 0600);
        if (fd < 0) return -1;
    }
    if (ftruncate(fd, (off_t)total) != 0) { close(fd); return -1; }

    void *m = mmap(NULL, total, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (m == MAP_FAILED) { close(fd); return -1; }

    g_fb.fd = fd;
    g_fb.meta = (ncx_fb_meta_t *)m;
    g_fb.pixels = (unsigned char *)m + sizeof(ncx_fb_meta_t);
    g_fb.px_bytes = one;
    memset(m, 0, sizeof(ncx_fb_meta_t));
    g_fb.meta->magic = FB_MAGIC;
    g_fb.meta->w = (uint32_t)w;
    g_fb.meta->h = (uint32_t)h;
    g_fb.meta->format = 565;
    g_fb.meta->stride_px = (uint32_t)w;
    ncx_log("fb created: %dx%d rgb565, %s, %zu bytes", w, h,
            g_fb.is_memfd ? "memfd" : "file", total);
    return 0;
}

int ncx_fb_create(int w, int h) { return fb_open(w, h); }

void ncx_fb_destroy(void) {
    if (g_fb.meta) {
        size_t total = sizeof(ncx_fb_meta_t) + g_fb.px_bytes * 2;
        munmap((void *)g_fb.meta, total);
    }
    if (g_fb.fd > 0) close(g_fb.fd);
    if (g_fb.path[0] && !g_fb.is_memfd) unlink(g_fb.path);
    memset(&g_fb, 0, sizeof(g_fb));
    g_fb.fd = -1;
}

int ncx_fb_present_rgb565(const void *px, int w, int h) {
    if (!g_fb.meta || !px) return -1;
    if ((uint32_t)w != g_fb.meta->w || (uint32_t)h != g_fb.meta->h) {
        if (fb_open(w, h) != 0) return -1;
    }
    unsigned char *dst = g_fb.pixels + ((g_fb.meta->frame_id & 1u) * g_fb.px_bytes);
    size_t n = (size_t)w * h * 2;
    /* seqlock: нечётное значение = «запись в процессе» */
    g_fb.meta->seq = g_fb.meta->seq | 1u;
    memcpy(dst, px, n);
    g_fb.meta->frame_id++;
    g_fb.meta->seq = g_fb.meta->seq + 1u; /* стало чётным */
    return 0;
}

const ncx_fb_meta_t *ncx_fb_meta(void) { return g_fb.meta; }

const void *ncx_fb_pixels(void) { return g_fb.pixels; }

int ncx_fb_render_argb(int *out, int max_pixels) {
    if (!g_fb.meta || !out) return -1;
    /* ждём чётный seq (кадр дочитан) — одна перечитка на практике */
    uint32_t seq = g_fb.meta->seq;
    if (seq & 1u) { seq = g_fb.meta->seq; }
    uint32_t frame = g_fb.meta->frame_id;
    const unsigned char *src = g_fb.pixels + (((frame + 1) & 1u) * g_fb.px_bytes);
    int w = (int)g_fb.meta->w, h = (int)g_fb.meta->h;
    int need = w * h;
    if (need <= 0 || need > max_pixels) return -1;

    const uint16_t *p = (const uint16_t *)(const void *)src;
    for (int i = 0; i < need; i++) {
        uint16_t v = p[i];
        int r = (v >> 11) & 0x1F, g = (v >> 5) & 0x3F, b = v & 0x1F;
        r = (r << 3) | (r >> 2);
        g = (g << 2) | (g >> 4);
        b = (b << 3) | (b >> 2);
        out[i] = 0xFF000000 | (r << 16) | (g << 8) | b;
    }
    (void)seq;
    return (int)frame;
}

/* ————— канал ввода: FIFO, который читает дочерний движок ————— */
static char g_input_fifo[512];

int ncx_input_open_channel(void) {
    snprintf(g_input_fifo, sizeof(g_input_fifo), "%s/engine/input.pipe", ncx_data_dir());
    unlink(g_input_fifo);
    if (mkfifo(g_input_fifo, 0666) != 0 && errno != EEXIST) {
        g_input_fifo[0] = 0;
        return -1;
    }
    return 0;
}

int ncx_input_push(const char *event) {
    if (!g_input_fifo[0]) {
        if (ncx_input_open_channel() != 0) return -1;
    }
    /* O_NONBLOCK: если читателя нет — событие просто теряется, не блокируем UI */
    int fd = open(g_input_fifo, O_WRONLY | O_NONBLOCK);
    if (fd < 0) return -1;
    char line[256];
    int n = snprintf(line, sizeof(line), "%s\n", event);
    ssize_t w = write(fd, line, (size_t)n);
    close(fd);
    return w == n ? 0 : -1;
}
