/* nx_squash.c — read-only читалка SquashFS v4 (gzip/RAW), извлечение rootfs.
 *
 * Поддержаны: compression=1 (gzip) через miniz, несжатые блоки/метаблоки.
 * lzma/lzo/xz/lz4/zstd → -2 (движок предлагает внешний unsquashfs).
 */
#define _GNU_SOURCE
#include "ncx.h"

#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "third_party/miniz/miniz.h"

#define SQ_MAGIC 0x73717368u
#define META_MAX 8192
#define INVALID_FRAG 3u

typedef struct {
    FILE *f;
    uint32_t inodes;
    uint32_t block_size;
    uint32_t frag_count;
    uint16_t compression;
    uint16_t flags;
    uint16_t no_ids;
    uint64_t root_pack;
    uint64_t bytes_used;
    uint64_t id_table_start;
    uint64_t inode_table_start;
    uint64_t dir_table_start;
    uint64_t frag_table_start;
    uint64_t export_table_start;
} sq_t;

static uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint64_t rd64(const uint8_t *p) { return (uint64_t)rd32(p) | ((uint64_t)rd32(p + 4) << 32); }

static int sq_open(sq_t *sq, const char *path) {
    memset(sq, 0, sizeof(*sq));
    sq->f = fopen(path, "rb");
    if (!sq->f) return -1;
    uint8_t sb[96];
    if (fread(sb, 1, 96, sq->f) != 96) { fclose(sq->f); return -1; }
    if (rd32(sb) != SQ_MAGIC) { fclose(sq->f); return -1; }
    sq->inodes = rd32(sb + 4);
    sq->block_size = rd32(sb + 12);
    sq->frag_count = rd32(sb + 16);
    sq->compression = rd16(sb + 20);
    sq->flags = rd16(sb + 24);
    sq->no_ids = rd16(sb + 26);
    uint16_t major = rd16(sb + 28);
    if (major != 4) { fclose(sq->f); return -1; }
    sq->root_pack = rd64(sb + 30);
    sq->bytes_used = rd64(sb + 38);
    sq->id_table_start = rd64(sb + 46);
    sq->inode_table_start = rd64(sb + 58);
    sq->dir_table_start = rd64(sb + 66);
    sq->frag_table_start = rd64(sb + 74);
    sq->export_table_start = rd64(sb + 82);
    if (sq->block_size < 4096 || sq->block_size > 1024 * 1024) { fclose(sq->f); return -1; }
    return 0;
}

int ncx_squash_compressor(const char *path) {
    sq_t sq;
    if (sq_open(&sq, path) != 0) return -1;
    int c = sq.compression;
    fclose(sq.f);
    return c;
}

/* Декомпрессия метаблока по позиции comp_off: возвращает длину (≤8192) или <0. */
static int sq_meta(sq_t *sq, uint64_t comp_off, uint8_t *out) {
    if (fseek(sq->f, (long)comp_off, SEEK_SET) != 0) return -1;
    uint8_t hdr[2];
    if (fread(hdr, 1, 2, sq->f) != 2) return -1;
    uint16_t h = rd16(hdr);
    int stored = (h & 0x8000) != 0;
    int len = h & 0x7FFF;
    if (len == 0 || len > 2 * META_MAX) return -1;
    uint8_t *comp = malloc((size_t)len);
    if (!comp) return -1;
    if (fread(comp, 1, (size_t)len, sq->f) != (size_t)len) { free(comp); return -1; }
    int out_len;
    if (stored) {
        out_len = len > META_MAX ? META_MAX : len;
        memcpy(out, comp, (size_t)out_len);
    } else {
        mz_ulong dl = META_MAX;
        out_len = (int)uncompress(out, &dl, comp, (mz_ulong)len);
        if (out_len != MZ_OK) { free(comp); return -1; }
        out_len = (int)dl;
    }
    free(comp);
    return out_len;
}

/* Разрешение inode-ссылки pack → (block_off from inode_table, offset). Читает блок в кэш. */
typedef struct {
    uint64_t block_off;   /* смещение метаблока от начала таблицы */
    int valid;
    uint8_t data[META_MAX];
    int len;
} meta_cache_t;

static int sq_meta_load(sq_t *sq, uint64_t table_start, uint64_t block_off, meta_cache_t *c) {
    if (c->valid && c->block_off == block_off) return 0;
    int n = sq_meta(sq, table_start + block_off, c->data);
    if (n < 0) return -1;
    c->block_off = block_off;
    c->len = n;
    c->valid = 1;
    return 0;
}

/* Узнать смещение СЛЕДУЮЩЕГО метаблока: сумма 2+len. */
static uint64_t sq_meta_next(sq_t *sq, uint64_t table_start, uint64_t block_off) {
    if (fseek(sq->f, (long)(table_start + block_off), SEEK_SET) != 0) return 0;
    uint8_t hdr[2];
    if (fread(hdr, 1, 2, sq->f) != 2) return 0;
    uint16_t h = rd16(hdr);
    return block_off + 2 + (h & 0x7FFF);
}

/* ————— структуры inode ————— */
typedef struct {
    uint16_t type;      /* &7: 1=dir 2=file 3=link */
    uint16_t mode;
    uint64_t start_block;   /* file: абсолютное смещение данных */
    uint32_t fragment;
    uint32_t frag_offset;
    uint32_t file_size;
    int n_blocks;
    uint64_t src_blk;    /* метаблок inode (для дочитывания block_list) */
    uint32_t src_off;
    /* dir */
    uint32_t dir_start;  /* offset от dir_table_start */
    uint16_t dir_offset;
    uint16_t dir_size;
    /* symlink */
    const uint8_t *link_tgt;
    uint32_t link_len;
} sq_inode_t;

static int sq_read_inode(sq_t *sq, uint64_t pack, sq_inode_t *in, meta_cache_t *cache) {
    uint64_t blk = (pack >> 16) & 0xFFFFFFFF;
    uint64_t off = pack & 0xFFFF;
    memset(in, 0, sizeof(*in));
    if (sq_meta_load(sq, sq->inode_table_start, blk, cache) != 0) return -1;
    if (off + 16 > (uint64_t)cache->len) return -1;
    const uint8_t *p = cache->data + off;
    in->type = rd16(p);
    in->mode = rd16(p + 2);
    in->src_blk = blk;
    in->src_off = (uint32_t)off;
    uint16_t t = in->type & 7;
    if (t == 2) {  /* regular */
        if (off + 36 > (uint64_t)cache->len) return -1;
        in->start_block = rd64(p + 16);
        in->fragment = rd32(p + 24);
        in->frag_offset = rd32(p + 28);
        in->file_size = rd32(p + 32);
        /* v4: block_list идёт сразу за file_size (offset 36); число блоков:
         *   с фрагментом (fragment != 3): полных блоков = file_size / block_size
         *   без фрагмента: ceil(file_size / block_size) */
        int has_frag = in->fragment != INVALID_FRAG;
        in->n_blocks = has_frag
            ? (int)(in->file_size / sq->block_size)
            : (int)((in->file_size + sq->block_size - 1) / sq->block_size);
        return 0;
    } else if (t == 1) { /* dir */
        if (off + 28 > (uint64_t)cache->len) return -1;
        in->dir_start = rd32(p + 16);
        in->dir_size = rd16(p + 24);
        in->dir_offset = rd16(p + 26);
        return 0;
    } else if (t == 3) { /* symlink */
        if (off + 20 > (uint64_t)cache->len) return -1;
        uint32_t tgt_size = rd32(p + 16);
        if (off + 20 + tgt_size > (uint64_t)cache->len) return -1;
        in->link_tgt = p + 20;
        in->link_len = tgt_size;
        return 0;
    }
    return 0; /* прочие типы — пропуск */
}

/* Сбор файлов (2-фазный: обход → извлечение). */
typedef struct { char *path; uint64_t pack; uint32_t size; uint16_t type; uint16_t mode; } sq_ent_t;

typedef struct {
    sq_ent_t *v;
    int n, cap;
    long long total;
} sq_list_t;

static int list_add(sq_list_t *L, const char *path, uint64_t pack, uint32_t size, uint16_t type, uint16_t mode) {
    if (L->n >= L->cap) {
        int nc = L->cap ? L->cap * 2 : 64;
        sq_ent_t *nv = realloc(L->v, sizeof(sq_ent_t) * (size_t)nc);
        if (!nv) return -1;
        L->v = nv; L->cap = nc;
    }
    L->v[L->n].path = strdup(path);
    L->v[L->n].pack = pack;
    L->v[L->n].size = size;
    L->v[L->n].type = type;
    L->v[L->n].mode = mode;
    L->n++;
    return 0;
}

static int sq_walk(sq_t *sq, uint64_t dir_pack, const char *base, sq_list_t *L, int depth) {
    if (depth > 16) return -1;
    sq_inode_t din;
    meta_cache_t cache = {0};
    if (sq_read_inode(sq, dir_pack, &din, &cache) != 0) return -1;
    if ((din.type & 7) != 1) return -1;

    /* читаем поток каталога (может пересекать метаблоки) */
    uint8_t data[META_MAX];
    uint64_t block_off = din.dir_start;
    int dlen = sq_meta(sq, sq->dir_table_start + block_off, data);
    if (dlen < 0) return -1;
    int off = din.dir_offset;
    uint32_t remain = din.dir_size;
    int idx = 0; /* счётчик метаблоков каталога (для header.index) */
    (void)idx;

    while (remain >= 8) {
        if (off >= dlen) {
            block_off = sq_meta_next(sq, sq->dir_table_start, block_off);
            dlen = sq_meta(sq, sq->dir_table_start + block_off, data);
            if (dlen < 0) return -1;
            off = 0;
        }
        if (off + 12 > dlen) { /* header не влез — перейдём в следующий блок */
            block_off = sq_meta_next(sq, sq->dir_table_start, block_off);
            dlen = sq_meta(sq, sq->dir_table_start + block_off, data);
            if (dlen < 0) return -1;
            off = 0;
            continue;
        }
        const uint8_t *h = data + off;
        uint32_t h_count = rd32(h + 8) + 1;
        uint32_t ino_blk = rd32(h);        /* offset метаблока inode-таблицы */
        off += 12;
        remain -= 12;
        for (uint32_t e = 0; e < h_count && remain >= 8; e++) {
            if (off + 8 > dlen) {
                block_off = sq_meta_next(sq, sq->dir_table_start, block_off);
                dlen = sq_meta(sq, sq->dir_table_start + block_off, data);
                if (dlen < 0) return -1;
                off = 0;
            }
            const uint8_t *de = data + off;
            uint16_t ino_off = rd16(de);
            uint16_t etype = rd16(de + 4);
            uint16_t nl = (uint16_t)(rd16(de + 6) + 1);
            char name[256];
            if (nl > 255) nl = 255;
            memcpy(name, de + 8, nl);
            name[nl] = 0;
            off += 8 + nl;
            remain -= (uint32_t)(8 + nl);

            uint64_t child_pack = ((uint64_t)ino_blk << 16) | ino_off;
            char cpath[1200];
            snprintf(cpath, sizeof(cpath), "%s/%s", base, name);

            uint16_t t = etype & 7;
            if (t == 1) {
                if (sq_walk(sq, child_pack, cpath, L, depth + 1) != 0) return -1;
            } else if (t == 2) {
                sq_inode_t fi;
                meta_cache_t ic = {0};
                if (sq_read_inode(sq, child_pack, &fi, &ic) == 0) {
                    list_add(L, cpath, child_pack, fi.file_size, etype, fi.mode);
                    L->total += fi.file_size;
                }
            } else if (t == 3) {
                list_add(L, cpath, child_pack, 0, etype, 0777);
            } else {
                /* dev/fifo/socket — пропускаем (в контейнере не нужны) */
            }
        }
    }
    return 0;
}

/* Фрагмент: (start_block из таблицы, size) */
static int sq_frag_entry(sq_t *sq, uint32_t frag_idx, uint64_t *start, uint32_t *csize) {
    if (frag_idx == INVALID_FRAG || frag_idx >= sq->frag_count) return -1;
    uint64_t table_ptrs_off = sq->frag_table_start;
    int idx_in_ptr = (int)(frag_idx / (4096 / 16));  /* 16 байт на entry, 4096-entry? */
    /* таблица: массив u64 указателей на метаблоки (по 4096/16=256 entries) */
    if (fseek(sq->f, (long)(table_ptrs_off + (uint64_t)idx_in_ptr * 8), SEEK_SET) != 0) return -1;
    uint8_t pb[8];
    if (fread(pb, 1, 8, sq->f) != 8) return -1;
    uint64_t meta_off = rd64(pb);
    uint8_t buf[META_MAX];
    int len = sq_meta(sq, meta_off, buf);
    if (len < 0) return -1;
    int i = (int)(frag_idx % 256);
    if ((i + 1) * 16 > len) return -1;
    const uint8_t *e = buf + i * 16;
    *start = rd64(e);
    *csize = rd32(e + 8);
    return 0;
}

/* Дочитывание block_list из inode-потока (может пересекать метаблоки). */
static int sq_read_blocklist(sq_t *sq, const sq_inode_t *fi, uint32_t *out) {
    uint64_t blk = fi->src_blk;
    uint32_t off = fi->src_off + 36;
    uint8_t data[META_MAX];
    int dlen = sq_meta(sq, sq->inode_table_start + blk, data);
    if (dlen < 0) return -1;
    for (int i = 0; i < fi->n_blocks; i++) {
        while (off + 4 > (uint32_t)dlen) {
            blk = sq_meta_next(sq, sq->inode_table_start, blk);
            dlen = sq_meta(sq, sq->inode_table_start + blk, data);
            if (dlen < 0) return -1;
            off = 0;
        }
        out[i] = rd32(data + off);
        off += 4;
    }
    return 0;
}

static int sq_write_file(sq_t *sq, sq_ent_t *ent, const char *root, long long *done, long long total,
                         void (*cb)(int, const char *)) {
    sq_inode_t fi;
    meta_cache_t ic = {0};
    if (sq_read_inode(sq, ent->pack, &fi, &ic) != 0) return -1;

    char full[1400];
    snprintf(full, sizeof(full), "%s%s", root, ent->path);
    char *slash = strrchr(full, '/');
    if (slash) { *slash = 0; ncx_mkdirs(full); *slash = '/'; }

    FILE *out = fopen(full, "wb");
    if (!out) return -1;

    uint8_t *buf = malloc(sq->block_size + 64);
    if (!buf) { fclose(out); return -1; }

    /* данные-блоки */
    if (fi.n_blocks > 0 && fi.start_block > 0) {
        uint32_t *bl = malloc(sizeof(uint32_t) * (size_t)fi.n_blocks);
        if (bl && sq_read_blocklist(sq, &fi, bl) == 0 &&
            fseek(sq->f, (long)fi.start_block, SEEK_SET) == 0) {
            for (int i = 0; i < fi.n_blocks; i++) {
                uint32_t sz = bl[i];
                int stored = (sz & (1u << 24)) != 0;
                uint32_t len = sz & ~(1u << 24);
                if (len == 0) continue;
                if (len > sq->block_size + 64) break;
                if (fread(buf, 1, len, sq->f) != len) break;
                if (stored) {
                    fwrite(buf, 1, len, out);
                    *done += len;
                } else {
                    mz_ulong dl = sq->block_size + 64;
                    if (uncompress(buf, &dl, buf, len) != MZ_OK) { ncx_log("squashfs: inflate fail %s", ent->path); break; }
                    fwrite(buf, 1, dl, out);
                    *done += (long long)dl;
                }
                if (cb && total > 0) cb((int)(*done * 100 / total), ent->path);
            }
        }
        free(bl);
    }

    /* фрагмент (хвост файла) */
    if (fi.fragment != INVALID_FRAG && fi.file_size > 0) {
        uint64_t fstart; uint32_t fcsz;
        if (sq_frag_entry(sq, fi.fragment, &fstart, &fcsz) == 0) {
            uint32_t rem = fi.file_size - (uint32_t)fi.n_blocks * sq->block_size;
            if (rem > 0 && fcsz > 0 && (fcsz & ~(1u << 24)) <= sq->block_size + 64 &&
                fseek(sq->f, (long)(fstart + fi.frag_offset), SEEK_SET) == 0) {
                uint8_t *fbuf = malloc(fcsz);
                uint8_t *dst = malloc(sq->block_size + 64);
                if (fbuf && dst && fread(fbuf, 1, fcsz, sq->f) == fcsz) {
                    if (fcsz & (1u << 24)) {
                        uint32_t l = fcsz & ~(1u << 24);
                        fwrite(fbuf, 1, rem < l ? rem : l, out);
                    } else {
                        mz_ulong dl = sq->block_size + 64;
                        if (uncompress(dst, &dl, fbuf, fcsz) == MZ_OK) {
                            fwrite(dst, 1, rem < dl ? rem : dl, out);
                        }
                    }
                }
                free(fbuf); free(dst);
            }
        }
    }
    free(buf);
    fclose(out);

    /* права: PX уже в mode; иначе — ELF/shebang → 0755 */
    int mode = fi.mode ? (fi.mode & 0xFFF) : 0;
    if (mode == 0) {
        mode = 0644;
        FILE *chk = fopen(full, "rb");
        if (chk) {
            uint8_t mag[4] = {0};
            if (fread(mag, 1, 4, chk) == 4) {
                if (mag[0] == 0x7F && mag[1] == 'E') mode = 0755;
                else if (mag[0] == '#' && mag[1] == '!') mode = 0755;
            }
            fclose(chk);
        }
    }
    chmod(full, (mode_t)mode);
    return 0;
}

int ncx_squash_extract(const char *path, const char *out_dir, void (*cb)(int, const char *)) {
    sq_t sq;
    if (sq_open(&sq, path) != 0) return -1;
    if (sq.compression != 1 && sq.compression != 0) {
        fclose(sq.f);
        ncx_log("squashfs: compression=%d unsupported (gzip only)", sq.compression);
        return -2;
    }
    if (cb) cb(1, "чтение дерева SquashFS");

    sq_list_t L = {0};
    if (sq_walk(&sq, sq.root_pack, "", &L, 0) != 0) {
        for (int i = 0; i < L.n; i++) free(L.v[i].path);
        free(L.v); fclose(sq.f);
        return -1;
    }
    ncx_mkdirs(out_dir);
    ncx_log("squashfs: %d files, %lld bytes", L.n, L.total);

    long long done = 0;
    for (int i = 0; i < L.n; i++) {
        sq_write_file(&sq, &L.v[i], out_dir, &done, L.total, cb);
        free(L.v[i].path);
    }
    free(L.v);
    fclose(sq.f);
    if (cb) cb(100, "rootfs распакован");
    return 0;
}
