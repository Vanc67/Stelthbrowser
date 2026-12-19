/* nx_iso.c — читалка ISO 9660 (PVD + Joliet-имена игнорируем, делаем Rock Ridge NM/SL/PX)
 * и El Torito boot-информации. Извлечение файловой системы LiveCD → каталог.
 * Портативна (юнит-тесты на хосте). */
#define _GNU_SOURCE
#include "ncx.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define SEC 2048u

typedef struct {
    FILE *f;
    uint32_t root_lba, root_size;
    uint32_t block_size;
    long long total_bytes;
} iso_t;

static uint32_t le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }

static int iso_open(iso_t *iso, const char *path) {
    memset(iso, 0, sizeof(*iso));
    iso->f = fopen(path, "rb");
    if (!iso->f) return -1;
    if (fseek(iso->f, 16L * SEC, SEEK_SET) != 0) { fclose(iso->f); return -1; }
    uint8_t d[2048];
    if (fread(d, 1, 2048, iso->f) != 2048 || memcmp(d + 1, "CD001", 5) != 0 || d[0] != 1) {
        fclose(iso->f); return -1;
    }
    uint32_t space = le32(d + 80);
    iso->block_size = le16(d + 128);
    if (iso->block_size < 512) iso->block_size = SEC;
    iso->total_bytes = (long long)space * iso->block_size;
    const uint8_t *root = d + 156;   /* root directory record */
    iso->root_lba = le32(root + 2);
    iso->root_size = le32(root + 10);
    return 0;
}

/* ————— Rock Ridge: SUA после имени записи ————— */
static int susp_start(const uint8_t *rec) {
    int name_len = rec[32];
    int pos = 33 + name_len;
    if (pos & 1) pos++;
    return pos;
}

/* Достаём NM (alternate name) и SL (symlink) + PX (mode). Возвращает RR-имя (или NULL). */
static void rr_parse(const uint8_t *rec, int rec_len, char *name, int namecap,
                     char *link, int linkcap, int *mode_out) {
    name[0] = 0;
    if (link) link[0] = 0;
    int pos = susp_start(rec);
    int cont_pending = 0;
    char cont_block[4096];
    int cont_len = 0;
    int got_nm = 0;

    while (pos + 4 <= rec_len) {
        const uint8_t *e = rec + pos;
        char sig[3] = {(char)e[0], (char)e[1], 0};
        int elen = e[2];
        if (elen < 4 || pos + elen > rec_len) break;

        if (cont_pending && cont_len >= 4) {
            /* продолжение (CE обработан: пока поддерживаем только NM-cont в CE-пути пропускаем) */
        }

        if (strcmp(sig, "NM") == 0) {
            int flags = e[3];
            if (flags & 2) { /* parent */ }
            else {
                int n = elen - 4;
                if (n > 0 && !got_nm) {
                    if (n > namecap - 1) n = namecap - 1;
                    memcpy(name, e + 4, (size_t)n);
                    name[n] = 0;
                    got_nm = 1;
                }
            }
        } else if (strcmp(sig, "SL") == 0 && link) {
            /* компоненты цели */
            int p = 5; /* flags(1)+link_flags(1)+... : e[3]=flags, e[4]=component count?  */
            /* структура SL: sig, len, vers, flags, component_count, components[] */
            int comp_count = e[4];
            p = 5;
            int out = 0;
            for (int c = 0; c < comp_count && p < elen; c++) {
                if (p + 3 > elen) break;
                int cflags = e[p];
                int clen = e[p + 1];
                int ccont = e[p + 2];
                (void)ccont;
                p += 3;
                if (clen <= 0 || p + clen > elen) break;
                if (cflags == 1) { if (out < linkcap - 1) link[out++] = '.'; }
                else if (cflags == 2) { /* parent: '..' пропускаем в целях */ }
                else {
                    for (int k = 0; k < clen && out < linkcap - 1; k++) link[out++] = (char)e[p + k];
                }
                p += clen;
            }
            if (out < linkcap) link[out] = 0;
        } else if (strcmp(sig, "PX") == 0 && mode_out) {
            uint32_t m = le32(e + 4);
            *mode_out = (int)(m & 0xFFF);
        } else if (strcmp(sig, "CE") == 0) {
            /* продолжение в другом блоке: пропускаем (редко для LiveCD-каталогов) */
            cont_pending = 1;
        } else if (strcmp(sig, "ST") == 0) {
            break;
        }
        pos += elen;
    }
    (void)cont_block; (void)cont_len; (void)cont_pending;
}

/* Запись каталога → безопасное имя файла. */
static void iso_name(const uint8_t *rec, char *out, int cap) {
    int n = rec[32];
    if (n > cap - 1) n = cap - 1;
    memcpy(out, rec + 33, (size_t)n);
    out[n] = 0;
    /* убрать ";1" и точечный суффикс ISO level 1 */
    char *semi = strchr(out, ';');
    if (semi) *semi = 0;
    size_t l = strlen(out);
    if (l > 2 && out[l - 2] == '.' && (out[l - 1] == '0' || out[l - 1] == '1')) out[l - 2] = 0;
}

typedef struct { char *path; uint32_t lba, size; } file_ent_t;

/* DFS-обход каталога. */
static int iso_walk(iso_t *iso, uint32_t lba, uint32_t size, const char *base,
                    file_ent_t **list, int *count, int *cap, int depth) {
    if (depth > 16) return -1;
    uint8_t *buf = malloc(size ? size : 1);
    if (!buf) return -1;
    if (fseek(iso->f, (long)lba * iso->block_size, SEEK_SET) != 0 ||
        fread(buf, 1, size, iso->f) != size) {
        free(buf); return -1;
    }
    uint32_t pos = 0;
    while (pos + 33 < size) {
        const uint8_t *rec = buf + pos;
        int rec_len = rec[0];
        if (rec_len < 33) break;
        if (rec[25] & 0x02 && rec[32] == 1 && (rec[33] == 0 || rec[33] == 1)) {
            pos += (uint32_t)rec_len;   /* "." и ".." */
            continue;
        }
        char iname[256], rrname[256], rlink[256];
        int mode = -1;
        iso_name(rec, iname, sizeof(iname));
        rr_parse(rec, rec_len, rrname, sizeof(rrname), rlink, sizeof(rlink), &mode);
        const char *use = rrname[0] ? rrname : iname;

        uint32_t elba = le32(rec + 2);
        uint32_t esz = le32(rec + 10);
        int is_dir = (rec[25] & 0x02) != 0;

        char child[1024];
        snprintf(child, sizeof(child), "%s/%s", base, use);

        if (is_dir) {
            if (iso_walk(iso, elba, esz, child, list, count, cap, depth + 1) != 0) {
                free(buf); return -1;
            }
        } else {
            if (*count >= *cap) {
                int ncap = *cap ? *cap * 2 : 64;
                file_ent_t *nl = realloc(*list, sizeof(file_ent_t) * (size_t)ncap);
                if (!nl) { free(buf); return -1; }
                *list = nl; *cap = ncap;
            }
            (*list)[*count].path = strdup(child);
            (*list)[*count].lba = elba;
            (*list)[*count].size = esz;
            (*count)++;
        }
        pos += (uint32_t)rec_len;
    }
    free(buf);
    return 0;
}

int ncx_iso_is_iso(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    uint8_t d[6];
    int ok = 0;
    if (fseek(f, 16L * SEC, SEEK_SET) == 0 && fread(d, 1, 6, f) == 6 &&
        d[0] == 1 && memcmp(d + 1, "CD001", 5) == 0) ok = 1;
    fclose(f);
    return ok;
}

int ncx_iso_extract(const char *iso_path, const char *out_dir, void (*cb)(int, int, const char *)) {
    iso_t iso;
    if (iso_open(&iso, iso_path) != 0) return -1;
    if (cb) cb(NCX_STAGE_EXTRACT, 1, "чтение каталога ISO");

    file_ent_t *files = NULL;
    int count = 0, cap = 0;
    if (iso_walk(&iso, iso.root_lba, iso.root_size, "", &files, &count, &cap, 0) != 0) {
        fclose(iso.f); return -1;
    }
    ncx_mkdirs(out_dir);

    long long total = 0;
    for (int i = 0; i < count; i++) total += files[i].size;
    long long done = 0;
    char full[1400];
    for (int i = 0; i < count; i++) {
        snprintf(full, sizeof(full), "%s%s", out_dir, files[i].path);
        /* mkdirs родителя */
        char *slash = strrchr(full, '/');
        if (slash) { *slash = 0; ncx_mkdirs(full); *slash = '/'; }

        if (fseek(iso.f, (long)files[i].lba * iso.block_size, SEEK_SET) == 0) {
            FILE *out = fopen(full, "wb");
            if (out) {
                char buf[64 * 1024];
                uint32_t rem = files[i].size;
                while (rem > 0) {
                    size_t want = rem < sizeof(buf) ? rem : sizeof(buf);
                    size_t r = fread(buf, 1, want, iso.f);
                    if (r == 0) break;
                    fwrite(buf, 1, r, out);
                    rem -= (uint32_t)r;
                }
                fclose(out);
            }
        }
        done += files[i].size;
        if (cb && total > 0) {
            int pct = (int)(done * 80 / total);
            if (i * 100 / (count ? count : 1) % 5 == 0)
                cb(NCX_STAGE_EXTRACT, pct, files[i].path);
        }
        free(files[i].path);
    }
    free(files);
    fclose(iso.f);
    if (cb) cb(NCX_STAGE_EXTRACT, 100, "ISO распакован");
    ncx_log("iso extracted: %d files -> %s", count, out_dir);
    return 0;
}

/* ————— El Torito ————— */
int ncx_iso_boot_info(const char *path, char *out, int cap) {
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    int bios = 0, efi = 0, catalog_lba = 0;
    char arch[16] = "x86";
    for (int s = 16; s < 32; s++) {
        uint8_t d[2048];
        if (fseek(f, (long)s * SEC, SEEK_SET) != 0 || fread(d, 1, 2048, f) != 2048) break;
        if (d[0] == 0xFF) break;
        if (d[0] == 0 && memcmp(d + 7, "EL TORITO SPECIFICATION", 22) == 0) {
            bios = 1;
            catalog_lba = (int)le32(d + 0x47);
        }
    }
    if (bios && catalog_lba > 0) {
        uint8_t cat[2048];
        if (fseek(f, (long)catalog_lba * SEC, SEEK_SET) == 0 &&
            fread(cat, 1, 2048, f) == 2048) {
            /* validation entry: platform @1 (0=x86, 0xEF=EFI) */
            if (cat[0] == 1) {
                if (cat[1] == 0xEF) { efi = 1; bios = 0; snprintf(arch, sizeof(arch), "efi"); }
            }
            /* default entry @64: media type */
            if (cat[64] == 0x88 && cat[65] == 4) {
                /* жёсткий диск — далее секции; ищем EFI-секцию */
                for (int sec = 1; sec < 8; sec++) {
                    int off = 64 + sec * 32;
                    if (off + 32 > 2048) break;
                    if (cat[off + 0x10 + 1] == 0xEF) { efi = 1; snprintf(arch, sizeof(arch), "efi"); break; }
                    if (cat[off + 1] == 0xEF) { efi = 1; snprintf(arch, sizeof(arch), "efi"); break; }
                }
            }
        }
    }
    fclose(f);
    return snprintf(out, cap,
        "{\"bios\":%s,\"efi\":%s,\"arch\":\"%s\",\"catalog_lba\":%d}",
        bios ? "true" : "false", efi ? "true" : "false", arch, catalog_lba);
}
