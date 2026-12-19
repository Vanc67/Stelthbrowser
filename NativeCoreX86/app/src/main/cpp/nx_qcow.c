/* nx_qcow.c — создание «пустого» диска qcow2 (совместим с QEMU) без qemu-img.
 *
 * Раскладка (кластер 64 KiB, версия 3 без расширенных refcount):
 *   [0]         заголовок (QFI fb)
 *   [1]         refcount table (1 кластер — хватает на 8192 кластера refblock'ов)
 *   [2..]       refcount blocks (1 блок покрывает 32768 кластеров = 2 ГБ)
 *   [..]        L1 table (один кластер: до 8192 L1-записей → до 4 ПБ)
 *   [..]        L2 blocks (1 кластер = 8192 × 64 КиБ = 512 МиБ гостевых данных)
 * Все метаданные помечены refcount=1, данные неаллоцированы (sparse).
 */
#define _GNU_SOURCE
#include "ncx.h"

#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define CLUSTER (64 * 1024)
#define CLUSTER_BITS 16
#define QCOW_MAGIC 0x514649FBu /* 'QFI\xfb' BE-prefixed в файле: байты Q F I fb */

static void put_be32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);  p[3] = (uint8_t)v;
}
static void put_be64(uint8_t *p, uint64_t v) {
    put_be32(p, (uint32_t)(v >> 32));
    put_be32(p + 4, (uint32_t)v);
}

int ncx_qcow2_create(const char *path, long long size_bytes, void (*cb)(long long, long long)) {
    if (size_bytes < (long long)CLUSTER * 16) size_bytes = (long long)CLUSTER * 16;
    long long total_clusters = (size_bytes + CLUSTER - 1) / CLUSTER;

    long long rc_blocks = (total_clusters + 32767) / 32768;
    if (rc_blocks < 1) rc_blocks = 1;
    long long l2_count = (total_clusters + 8191) / 8192;
    if (l2_count < 1) l2_count = 1;
    long long l1_count = (l2_count + 8191) / 8192;
    if (l1_count < 1) l1_count = 1;

    /* раскладка кластеров */
    long long rc_table_cl = 1;
    long long rc_blocks_cl = rc_table_cl + 1;
    long long l1_cl = rc_blocks_cl + rc_blocks;
    long long l2_cl = l1_cl + l1_count;
    long long meta_clusters = l2_cl + l2_count;

    FILE *f = fopen(path, "wb");
    if (!f) return -1;

    /* ——— заголовок (раскладка QCowHeader, big-endian) ——— */
    uint8_t hdr[96];
    memset(hdr, 0, sizeof(hdr));
    hdr[0] = 'Q'; hdr[1] = 'F'; hdr[2] = 'I'; hdr[3] = 0xFB;
    put_be32(hdr + 4, 3);                       /* version 3 */
    put_be64(hdr + 8, 0);                       /* backing_file_offset */
    put_be32(hdr + 16, 0);                      /* backing_file_size */
    put_be32(hdr + 20, CLUSTER_BITS);           /* cluster_bits = 16 */
    put_be64(hdr + 24, (uint64_t)size_bytes);   /* size */
    put_be64(hdr + 32, (uint64_t)(l1_cl * CLUSTER));    /* l1_table_offset */
    put_be64(hdr + 40, (uint64_t)(rc_table_cl * CLUSTER)); /* refcount_table_offset */
    put_be32(hdr + 48, 1);                      /* refcount_table_clusters */
    put_be32(hdr + 52, 0);                      /* nb_snapshots */
    put_be64(hdr + 56, 0);                      /* snapshots_offset */
    put_be64(hdr + 64, 0);                      /* incompatible_features (без EXTENDED_REFCOUNTS) */
    put_be64(hdr + 72, 0);                      /* compatible_features */
    put_be64(hdr + 80, 0);                      /* autoclear_features */
    put_be32(hdr + 88, 4);                      /* refcount_order = 4 → u16 */
    put_be32(hdr + 92, 96);                     /* header_length */
    if (fwrite(hdr, 1, 96, f) != 96) { fclose(f); return -1; }

    long long total_written = meta_clusters;
    long long written = 0;

    /* заголовочный кластер дозаполняем нулями до конца */
    uint8_t *zero = calloc(1, CLUSTER);
    if (!zero) { fclose(f); return -1; }
    if (fwrite(zero, 1, CLUSTER - 96, f) != CLUSTER - 96) { free(zero); fclose(f); return -1; }
    written = 1;
    if (cb) cb(written, total_written);

    /* ——— refcount table: 1 кластер, i-я запись = смещение i-го rc-block'а ——— */
    memset(zero, 0, CLUSTER);
    for (long long i = 0; i < rc_blocks; i++) {
        put_be64(zero + i * 8, (uint64_t)((rc_blocks_cl + i) * CLUSTER));
    }
    if (fwrite(zero, 1, CLUSTER, f) != CLUSTER) { free(zero); fclose(f); return -1; }
    written++;
    if (cb) cb(written, total_written);

    /* ——— refcount blocks: u16 на каждый кластер гостя; свои кластеры = 1 ——— */
    for (long long b = 0; b < rc_blocks; b++) {
        memset(zero, 0, CLUSTER);
        long long cluster_from = b * 32768;
        for (long long i = 0; i < 32768; i++) {
            long long cl = cluster_from + i;
            if (cl < meta_clusters) {
                zero[i * 2] = 1;  /* LE u16 = 1 */
            } else if (cl < total_clusters) {
                /* неаллоцировано: 0 */
            } else {
                zero[i * 2] = 1;  /* за пределом образа — помечаем, чтобы выглядело занятым */
            }
        }
        /* последний блок может вылезать за total_clusters — уже учтено */
        if (fwrite(zero, 1, CLUSTER, f) != CLUSTER) { free(zero); fclose(f); return -1; }
        written++;
        if (cb) cb(written, total_written);
    }

    /* ——— L1 table ——— */
    memset(zero, 0, CLUSTER);
    if (fwrite(zero, 1, CLUSTER, f) != CLUSTER) { free(zero); fclose(f); return -1; } /* L1[i] = 0 (нет L2!) */
    written++;
    if (cb) cb(written, total_written);

    /* ——— L2 blocks (пустые: все гостевые кластеры неаллоцированы) ——— */
    for (long long i = 0; i < l2_count; i++) {
        memset(zero, 0, CLUSTER);
        if (fwrite(zero, 1, CLUSTER, f) != CLUSTER) { free(zero); fclose(f); return -1; }
        written++;
        if (cb) cb(written, total_written);
    }

    free(zero);
    /* Пробрасываем реальный размер (sparse): установим файловый размер как есть —
     * метаданные уже занимают ровно meta_clusters кластеров; данные не выделяем. */
    fflush(f);
    fclose(f);
    if (cb) cb(total_written, total_written);
    ncx_log("qcow2 created: %s size=%lld clusters_meta=%lld l1=%lld l2=%lld",
            path, size_bytes, meta_clusters, l1_count, l2_count);
    return 0;
}

int ncx_qcow2_probe(const char *path, long long *size_out) {
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    uint8_t hdr[104];
    int n = (int)fread(hdr, 1, sizeof(hdr), f);
    fclose(f);
    if (n < 104) return -1;
    if (!(hdr[0] == 'Q' && hdr[1] == 'F' && hdr[2] == 'I' && hdr[3] == 0xFB)) return -1;
    uint64_t size = 0;
    for (int i = 0; i < 8; i++) size = (size << 8) | hdr[24 + i];
    if (size_out) *size_out = (long long)size;
    return 0;
}
