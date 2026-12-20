/* nx_img.c — сигнатурный анализ образов + конвертация fixed VHD → raw.
 * Портативен: дублируется юнит-тестами на x86_64-хосте (двойник Kotlin ImageAnalyzer). */
#define _GNU_SOURCE
#include "ncx.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

static uint32_t le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }

static int contains_ci(const char *hay, int n, const char *needle) {
    size_t nl = strlen(needle);
    if (nl == 0 || (size_t)n < nl) return 0;
    for (int i = 0; i + (int)nl <= n; i++) {
        size_t k = 0;
        while (k < nl && tolower((unsigned char)hay[i + k]) == tolower((unsigned char)needle[k])) k++;
        if (k == nl) return 1;
    }
    return 0;
}

int ncx_classify(const char *path, char *detail, int cap) {
    if (detail && cap > 0) detail[0] = 0;
    FILE *f = fopen(path, "rb");
    if (!f) { if (detail) snprintf(detail, cap, "open failed"); return NCX_KIND_UNKNOWN; }

    uint8_t head[4096];
    int n = (int)fread(head, 1, sizeof(head), f);
    if (n < 16) { fclose(f); return NCX_KIND_UNKNOWN; }

    /* MZ → PE/DOS executable */
    if (n > 0x40 && head[0] == 'M' && head[1] == 'Z') {
        uint32_t lfanew = le32(head + 0x3C);
        int is_pe = 0;
        if (lfanew + 4 <= (uint32_t)n) {
            is_pe = head[lfanew] == 'P' && head[lfanew + 1] == 'E' &&
                    head[lfanew + 2] == 0 && head[lfanew + 3] == 0;
        } else {
            uint8_t sig[4];
            if (fseek(f, (long)lfanew, SEEK_SET) == 0 && fread(sig, 1, 4, f) == 4) {
                is_pe = sig[0] == 'P' && sig[1] == 'E' && sig[2] == 0 && sig[3] == 0;
            }
        }
        if (detail) snprintf(detail, cap, is_pe ? "PE32" : "MZ");
        fclose(f);
        return NCX_KIND_EXE;
    }

    /* ISO 9660 @0x8000 */
    int is_iso = 0;
    {
        uint8_t sect[6];
        if (fseek(f, 0x8000, SEEK_SET) == 0 && fread(sect, 1, 6, f) == 6 &&
            memcmp(sect + 1, "CD001", 5) == 0) {
            is_iso = 1;
        }
        fseek(f, 0, SEEK_SET);  /* позиция дальше не важна: всё читается заново */
    }

    if (is_iso) {
        /* маркеры Windows vs LiveLinux + EFI-арх */
        int win = 0, live = 0, efi64 = 0, efi_arm = 0, eltorito = 0;
        enum { CHUNK = 64 * 1024 };
        static char buf[CHUNK];
        long off = 0;
        long limit = 96L * 1024 * 1024;
        long fsize;
        fseek(f, 0, SEEK_END); fsize = ftell(f);
        if (fsize > limit) fsize = limit;
        while (off < fsize) {
            fseek(f, off, SEEK_SET);
            int r = (int)fread(buf, 1, CHUNK, f);
            if (r <= 0) break;
            if (contains_ci(buf, r, "EL TORITO SPECIFICATION")) eltorito = 1;
            if (contains_ci(buf, r, "INSTALL.WIM") || contains_ci(buf, r, "INSTALL.ESD") ||
                contains_ci(buf, r, "ETFSBOOT") || contains_ci(buf, r, "SOURCES\\INSTALL") ||
                contains_ci(buf, r, "SOURCES/INSTALL") || contains_ci(buf, r, "REACTOS"))
                win = 1;
            if (contains_ci(buf, r, "CASPER") || contains_ci(buf, r, "MINIMAL.CP") ||
                contains_ci(buf, r, "UBUNTU") || contains_ci(buf, r, "DEBIAN") ||
                contains_ci(buf, r, "ARCHBOOT") || contains_ci(buf, r, "GNOME") ||
                contains_ci(buf, r, "KDE") || contains_ci(buf, r, "LIVE\\") ||
                contains_ci(buf, r, "LIVE/"))
                live = 1;
            if (contains_ci(buf, r, "BOOTX64.EFI")) efi64 = 1;
            if (contains_ci(buf, r, "BOOTAA64.EFI")) efi_arm = 1;
            if (r < CHUNK) break;
            off += (long)(r - 8 > 0 ? r - 8 : 1);
        }
        int kind = NCX_KIND_LINUX;
        if (win && !live) kind = NCX_KIND_WINDOWS_ISO;
        else if (live) kind = NCX_KIND_LINUX;
        else if (win) kind = NCX_KIND_WINDOWS_ISO;
        if (detail)
            snprintf(detail, cap, "iso %s%s%s%s%s", eltorito ? "eltorito " : "",
                     win ? "win " : "", live ? "live " : "",
                     efi64 ? "efi-x86_64 " : "", efi_arm ? "efi-arm64" : "");
        fclose(f);
        return kind;
    }

    /* Прочие magics */
    if (n >= 4) {
        if (memcmp(head, "QFI\xfb", 4) == 0) {
            if (detail) snprintf(detail, cap, "qcow2");
            fclose(f); return NCX_KIND_DISK;
        }
        if (memcmp(head, "KDMV", 4) == 0) {
            if (detail) snprintf(detail, cap, "vmdk");
            fclose(f); return NCX_KIND_DISK;
        }
        if (memcmp(head, "hsqs", 4) == 0 || memcmp(head, "sqsh", 4) == 0) {
            if (detail) snprintf(detail, cap, "squashfs");
            fclose(f); return NCX_KIND_SQUASH;
        }
        if (memcmp(head, "ANDROID!", 9) == 0) {
            if (detail) snprintf(detail, cap, "boot.img");
            fclose(f); return NCX_KIND_BOOTIMG;
        }
    }
    if (n >= 520 && memcmp(head + 512, "conectix", 8) == 0) {
        if (detail) snprintf(detail, cap, "vhd@512");
        fclose(f); return NCX_KIND_DISK;
    }
    if (n >= 0x43A && le16(head + 0x438) == 0xEF53) {
        if (detail) snprintf(detail, cap, "ext4");
        fclose(f); return NCX_KIND_EXT4;
    }
    if (n >= 520 && memcmp(head + 512, "EFI PART", 8) == 0) {
        if (detail) snprintf(detail, cap, "gpt");
        fclose(f); return NCX_KIND_DISK;
    }
    /* Загрузочный floppy FAT12 (медиа 0xF0): KolibriOS и др. образы 1.44М.
     * ВАЖНО: проверяется ДО общего «55AA → mbr → диск». */
    if (n >= 512 && head[510] == 0x55 && head[511] == 0xAA &&
        le16(head + 11) == 512 && head[21] == 0xF0) {
        int totsec = le16(head + 19);
        int spf = le16(head + 22);
        if (totsec == 2880 && spf > 0) {
            int kolibri = memcmp(head + 3, "KOLIBRI", 7) == 0;
            if (detail) snprintf(detail, cap, "%s",
                                 kolibri ? "kolibrios floppy" : "boot floppy fat12");
            fclose(f); return NCX_KIND_FLOPPY;
        }
    }
    if (n >= 512 && head[510] == 0x55 && head[511] == 0xAA) {
        if (detail) snprintf(detail, cap, "mbr");
        fclose(f); return NCX_KIND_DISK;
    }
    if (detail) snprintf(detail, cap, "no signature");
    fclose(f);
    return NCX_KIND_UNKNOWN;
}

/* ————— VHD: fixed disk = raw + футер «conectix» в конце ————— */
long long ncx_vhd_data_size(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    fseek(f, 0, SEEK_END);
    long long sz = (long long)ftell(f);
    if (sz < 512) { fclose(f); return -1; }
    /* футер в конце (fixed) или на 512 (dynamic) */
    uint8_t footer[512];
    int fixed = 0;
    if (fseek(f, sz - 512, SEEK_SET) == 0 && fread(footer, 1, 512, f) == 512 &&
        memcmp(footer, "conectix", 8) == 0) {
        fixed = 1;
    }
    fclose(f);
    if (!fixed) return -1;
    /* VHD footer: disk size u64 BE @40, current size u64 BE @48 */
    uint64_t cur = ((uint64_t)footer[48] << 56) | ((uint64_t)footer[49] << 48) |
                   ((uint64_t)footer[50] << 40) | ((uint64_t)footer[51] << 32) |
                   ((uint64_t)footer[52] << 24) | ((uint64_t)footer[53] << 16) |
                   ((uint64_t)footer[54] << 8) | (uint64_t)footer[55];
    return (long long)cur;
}

int ncx_vhd_fixed_to_raw(const char *src, const char *dst, void (*cb)(int pct)) {
    long long data = ncx_vhd_data_size(src);
    if (data <= 0) return -1;
    FILE *in = fopen(src, "rb");
    if (!in) return -1;
    FILE *out = fopen(dst, "wb");
    if (!out) { fclose(in); return -1; }

    char buf[256 * 1024];
    long long done = 0;
    int last = -1;
    while (done < data) {
        size_t want = sizeof(buf);
        if ((long long)want > data - done) want = (size_t)(data - done);
        size_t r = fread(buf, 1, want, in);
        if (r == 0) break;
        if (fwrite(buf, 1, r, out) != r) { fclose(in); fclose(out); return -1; }
        done += (long long)r;
        if (cb) {
            int pct = (int)(done * 100 / data);
            if (pct != last) { cb(pct); last = pct; }
        }
    }
    fclose(in);
    fclose(out);
    if (cb) cb(100);
    return done == data ? 0 : -1;
}
