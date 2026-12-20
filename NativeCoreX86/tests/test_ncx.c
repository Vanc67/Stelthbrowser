/* test_ncx.c — юнит-тесты переносимых модулей движка NCX на x86_64-хосте.
 *
 * Покрытие: классификатор образов (двойник Kotlin), qcow2-генератор,
 * LowMemGuard-математика, CPU-pinning, ISO9660-чтение (фикстура строится здесь же),
 * JSON-геттер, VHD fixed.
 *
 * Сборка: tools/build_apk.sh → host-этап, либо вручную clang/cc.
 */
#define _GNU_SOURCE
#include "../app/src/main/cpp/ncx.h"
#include "../app/src/main/cpp/nx_aot.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int g_fail = 0;
#define CHECK(cond, name) do { \
    if (cond) { printf("  ok   %s\n", name); } \
    else { printf("  FAIL %s (%s:%d)\n", name, __FILE__, __LINE__); g_fail++; } \
} while (0)

static char TMPDIR[256];

static void put_le16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void put_le32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}

/* ————— 1. Классификатор ————— */
static void test_classify(void) {
    printf("[classify]\n");
    char p[512], det[128];

    /* PE */
    snprintf(p, sizeof(p), "%s/app.exe", TMPDIR);
    FILE *f = fopen(p, "wb");
    uint8_t mz[64] = {'M', 'Z'};
    put_le32(mz + 0x3C, 0x80);
    fwrite(mz, 1, 64, f);
    uint8_t pad[64] = {0};
    fwrite(pad, 1, 64, f);
    uint8_t pe[4] = {'P', 'E', 0, 0};
    fwrite(pe, 1, 4, f);
    fclose(f);
    CHECK(ncx_classify(p, det, sizeof(det)) == NCX_KIND_EXE, "PE → KIND_EXE");

    /* qcow2 */
    snprintf(p, sizeof(p), "%s/d.qcow2", TMPDIR);
    f = fopen(p, "wb");
    uint8_t q[16] = {'Q', 'F', 'I', 0xFB};
    fwrite(q, 1, 16, f);
    fclose(f);
    CHECK(ncx_classify(p, det, sizeof(det)) == NCX_KIND_DISK, "QFI fb → KIND_DISK");

    /* squashfs */
    snprintf(p, sizeof(p), "%s/a.squashfs", TMPDIR);
    f = fopen(p, "wb");
    uint8_t sq[16] = {'h', 's', 'q', 's'};
    fwrite(sq, 1, 16, f);
    fclose(f);
    CHECK(ncx_classify(p, det, sizeof(det)) == NCX_KIND_SQUASH, "hsqs → KIND_SQUASH");

    /* ext4 magic @0x438 */
    snprintf(p, sizeof(p), "%s/root.img", TMPDIR);
    f = fopen(p, "wb");
    uint8_t e4[2048] = {0};
    put_le16(e4 + 0x438, 0xEF53);
    fwrite(e4, 1, sizeof(e4), f);
    fclose(f);
    CHECK(ncx_classify(p, det, sizeof(det)) == NCX_KIND_EXT4, "ext magic → KIND_EXT4");

    /* MBR */
    snprintf(p, sizeof(p), "%s/disk.raw", TMPDIR);
    f = fopen(p, "wb");
    uint8_t mbr[512] = {0};
    mbr[510] = 0x55; mbr[511] = 0xAA;
    fwrite(mbr, 1, 512, f);
    fclose(f);
    CHECK(ncx_classify(p, det, sizeof(det)) == NCX_KIND_DISK, "55AA → KIND_DISK");
}

/* ————— 2. qcow2 ————— */
static void test_qcow(void) {
    printf("[qcow2]\n");
    char p[512];
    snprintf(p, sizeof(p), "%s/out.qcow2", TMPDIR);
    long long size = 1024LL * 1024 * 1024;  /* 1 ГБ */
    int rc = ncx_qcow2_create(p, size, NULL);
    CHECK(rc == 0, "create 1GiB");
    long long got = 0;
    CHECK(ncx_qcow2_probe(p, &got) == 0 && got == size, "probe size == 1GiB");

    FILE *f = fopen(p, "rb");
    uint8_t hdr[96];
    fread(hdr, 1, 96, f);
    fclose(f);
    CHECK(hdr[0] == 'Q' && hdr[3] == 0xFB, "magic");
    uint32_t ver = ((uint32_t)hdr[4] << 24) | (hdr[5] << 16) | (hdr[6] << 8) | hdr[7];
    CHECK(ver == 3, "version 3");
    uint32_t cluster_bits = ((uint32_t)hdr[20] << 24) | (hdr[21] << 16) | (hdr[22] << 8) | hdr[23];
    CHECK(cluster_bits == 16, "cluster_bits 16");
    uint64_t l1_off = 0;
    for (int i = 0; i < 8; i++) l1_off = (l1_off << 8) | hdr[32 + i];
    CHECK(l1_off > 0 && (l1_off % 65536) == 0, "l1_table_offset кластерно выровнен");
    uint64_t rc_off = 0;
    for (int i = 0; i < 8; i++) rc_off = (rc_off << 8) | hdr[40 + i];
    CHECK(rc_off == 65536, "refcount_table @ 64KiB");
    uint32_t ro = ((uint32_t)hdr[88] << 24) | (hdr[89] << 16) | (hdr[90] << 8) | hdr[91];
    CHECK(ro == 4, "refcount_order 4");
    uint32_t hlen = ((uint32_t)hdr[92] << 24) | (hdr[93] << 16) | (hdr[94] << 8) | hdr[95];
    CHECK(hlen == 96, "header_length 96");
    unlink(p);
}

/* ————— 3. LowMemGuard ————— */
static void test_lowmem(void) {
    printf("[lowmem]\n");
    ncx_lowmem_profile_t pr;

    ncx_lowmem_profile(1024, 420, 4, 0, &pr);
    CHECK(pr.enabled == 1, "1 ГБ → lowmem включен");
    CHECK(pr.guest_ram_mb >= 384 && pr.guest_ram_mb <= 512, "RAM гостя в [384,512]");
    CHECK(pr.rgb565 == 1, "RGB565 включен");
    CHECK(pr.smp <= 2, "smp<=2 на слабом");
    CHECK(pr.use_virtio == 1 && strcmp(pr.cache, "unsafe") == 0, "VirtIO + cache=unsafe");

    ncx_lowmem_profile(600, 250, 2, 0, &pr);
    CHECK(pr.enabled == 1 && pr.guest_ram_mb >= 384, "600 МБ → минимум 384");

    ncx_lowmem_profile(4096, 3000, 8, 1, &pr);
    CHECK(pr.enabled == 0, "4 ГБ → lowmem выключен");
    CHECK(pr.guest_ram_mb >= 1024, "4 ГБ → гость ≥1024");
    CHECK(pr.smp <= 4, "smp<=4");
}

/* ————— 4. CPU-pinning ————— */
static void test_cpu(void) {
    printf("[cpu]\n");
    uint64_t m = ncx_big_core_mask(2);
    CHECK(m != 0, "маска непуста");
    int bits = 0;
    for (int i = 0; i < 64; i++) if (m & (1ULL << i)) bits++;
    CHECK(bits <= 2, "не больше limit ядер");
    int r = ncx_pin_self(m);
    CHECK(r == 0, "sched_setaffinity на себе");
}

/* ————— 5. JSON ————— */
static void test_json(void) {
    printf("[json]\n");
    const char *j = "{\"mode\":3,\"lowmem\":true,\"rootfs\":\"/a/b\",\"guest_ram_mb\":448}";
    char buf[64];
    CHECK(ncx_json_get(j, "rootfs", buf, sizeof(buf)) > 0 && strcmp(buf, "/a/b") == 0, "get string");
    CHECK(ncx_json_get_ll(j, "guest_ram_mb", 0) == 448, "get ll");
    CHECK(ncx_json_get_ll(j, "mode", -1) == 3, "get int-as-ll");
    CHECK(ncx_json_get(j, "missing", buf, sizeof(buf)) < 0, "missing key → <0");
}

/* ————— 6. ISO9660: фикстура + извлечение ————— */
static int iso_dir_rec(uint8_t *rec, int is_dir, uint32_t lba, uint32_t size,
                       const uint8_t *name, int nlen) {
    int total = 33 + nlen;
    if (total & 1) total++;
    memset(rec, 0, (size_t)total);
    rec[0] = (uint8_t)total;
    put_le32(rec + 2, lba);
    put_le32(rec + 6, lba);   /* BE — тут little-запись поплыла бы; парсер читает LE@2 */
    put_le32(rec + 10, size);
    put_le32(rec + 14, size);
    rec[25] = is_dir ? 0x02 : 0x00;
    rec[28] = 1; rec[29] = 0; rec[30] = 1; rec[31] = 0;  /* vol seq */
    rec[32] = (uint8_t)nlen;
    memcpy(rec + 33, name, (size_t)nlen);
    return total;
}

/* NB: BE-поля пишем через прямую укладку (тест использует ЛЕ-хост). */
static int iso_dir_rec_be(uint8_t *rec, int is_dir, uint32_t lba, uint32_t size,
                          const uint8_t *name, int nlen) {
    int total = 33 + nlen;
    if (total & 1) total++;
    memset(rec, 0, (size_t)total);
    rec[0] = (uint8_t)total;
    /* extent LE и BE */
    put_le32(rec + 2, lba);
    rec[6] = (uint8_t)(lba >> 24); rec[7] = (uint8_t)(lba >> 16);
    rec[8] = (uint8_t)(lba >> 8);  rec[9] = (uint8_t)lba;
    put_le32(rec + 10, size);
    rec[14] = (uint8_t)(size >> 24); rec[15] = (uint8_t)(size >> 16);
    rec[16] = (uint8_t)(size >> 8);  rec[17] = (uint8_t)size;
    rec[25] = is_dir ? 0x02 : 0x00;
    rec[28] = 1; rec[30] = 1;
    rec[32] = (uint8_t)nlen;
    memcpy(rec + 33, name, (size_t)nlen);
    (void)iso_dir_rec;
    return total;
}

static void build_iso(const char *path, int windows_flavor) {
    const uint32_t SEC = 2048;
    FILE *f = fopen(path, "wb");
    /* 0..15 нули */
    uint8_t z[2048] = {0};
    for (int i = 0; i < 16; i++) fwrite(z, 1, SEC, f);
    (void)windows_flavor;

    /* PVD (sector 16) */
    uint8_t pvd[2048] = {0};
    pvd[0] = 1;
    memcpy(pvd + 1, "CD001", 5);
    pvd[6] = 1;
    memset(pvd + 8, ' ', 32);   /* system id */
    memset(pvd + 40, 'N', 32);  /* volume id */
    put_le32(pvd + 80, 30);     /* volume space size (LE) */
    pvd[84] = 0; pvd[85] = 0; pvd[86] = 0; pvd[87] = 30;  /* BE */
    put_le16(pvd + 128, 2048);  /* logical block size LE */
    pvd[130] = 8; pvd[131] = 0; /* BE */
    /* root dir record @156: extent=19, size=2048 */
    {
        uint8_t *r = pvd + 156;
        r[0] = 34;
        put_le32(r + 2, 19);
        r[6] = 0; r[7] = 0; r[8] = 0; r[9] = 19;
        put_le32(r + 10, 2048);
        r[14] = 0; r[15] = 0; r[16] = 8; r[17] = 0;
        r[25] = 0x02;
        r[28] = 1; r[30] = 1;
        r[32] = 1; r[33] = 0;
    }
    fwrite(pvd, 1, SEC, f);

    /* Terminator (sector 17) */
    uint8_t term[2048] = {0};
    term[0] = 0xFF;
    memcpy(term + 1, "CD001", 5);
    term[6] = 1;
    fwrite(term, 1, SEC, f);

    /* sector 18: пусто (загрузочная запись необязательна) */
    fwrite(z, 1, SEC, f);

    /* sector 19: корневой каталог (live: CASPER; win: INSTALL.WIM) */
    uint8_t dir[2048] = {0};
    int pos = 0;
    static const uint8_t dot[1] = {0}, dotdot[1] = {1};
    pos += iso_dir_rec_be(dir + pos, 1, 19, 2048, dot, 1);
    pos += iso_dir_rec_be(dir + pos, 1, 19, 2048, dotdot, 1);
    const char *hello = "HELLO NCX";
    pos += iso_dir_rec_be(dir + pos, 0, 24, (uint32_t)strlen(hello),
                          (const uint8_t *)"HELLO.TXT", 9);
    const char *wimg = "FAKEWIM";
    const char *cfg = "ubuntu-live";
    if (!windows_flavor) {
        pos += iso_dir_rec_be(dir + pos, 1, 20, 2048, (const uint8_t *)"CASPER", 6);
    } else {
        pos += iso_dir_rec_be(dir + pos, 0, 25, (uint32_t)strlen(wimg),
                              (const uint8_t *)"INSTALL.WIM", 11);
    }
    fwrite(dir, 1, SEC, f);

    /* sector 20: casper/ (только live) */
    if (!windows_flavor) {
        uint8_t cdir[2048] = {0};
        int cp = 0;
        cp += iso_dir_rec_be(cdir + cp, 1, 20, 2048, dot, 1);
        cp += iso_dir_rec_be(cdir + cp, 1, 19, 2048, dotdot, 1);
        cp += iso_dir_rec_be(cdir + cp, 0, 26, (uint32_t)strlen(cfg),
                             (const uint8_t *)"UBUNTU.CFG", 10);
        fwrite(cdir, 1, SEC, f);
    } else {
        fwrite(z, 1, SEC, f);
    }

    /* sectors 21..23: пусто (под страховку) */
    fwrite(z, 1, SEC, f);
    fwrite(z, 1, SEC, f);
    fwrite(z, 1, SEC, f);

    /* sector 24: содержимое HELLO.TXT */
    fwrite(hello, 1, strlen(hello), f);
    uint8_t pad[2048 - 9] = {0};
    fwrite(pad, 1, sizeof(pad), f);

    /* sector 25: INSTALL.WIM (win) / пусто (live) */
    if (windows_flavor) {
        fwrite(wimg, 1, strlen(wimg), f);
        uint8_t pad2[2048 - 7] = {0};
        fwrite(pad2, 1, sizeof(pad2), f);
    } else {
        fwrite(z, 1, SEC, f);
    }

    /* sector 26: UBUNTU.CFG (live) / пусто (win) */
    if (!windows_flavor) {
        fwrite(cfg, 1, strlen(cfg), f);
        uint8_t pad3[2048 - 11] = {0};
        fwrite(pad3, 1, sizeof(pad3), f);
    } else {
        fwrite(z, 1, SEC, f);
    }

    /* sectors 27..29 добить (volume space = 30) */
    fwrite(z, 1, SEC, f);
    fwrite(z, 1, SEC, f);
    fwrite(z, 1, SEC, f);
    fclose(f);
}

static void test_iso(void) {
    printf("[iso9660]\n");
    char p[512], out[512];
    snprintf(p, sizeof(p), "%s/live.iso", TMPDIR);
    build_iso(p, 0);

    CHECK(ncx_iso_is_iso(p) == 1, "распознан как ISO");
    char det[256];
    int kind = ncx_classify(p, det, sizeof(det));
    CHECK(kind == NCX_KIND_LINUX, "Live-ISO → KIND_LINUX (CASPER)");
    CHECK(strstr(det, "live") != NULL, "деталь содержит live");

    char boot[512];
    ncx_iso_boot_info(p, boot, sizeof(boot));
    CHECK(strstr(boot, "\"bios\"") != NULL, "boot info json");

    snprintf(out, sizeof(out), "%s/iso_out", TMPDIR);
    int rc = ncx_iso_extract(p, out, NULL);
    CHECK(rc == 0, "extract rc=0");

    char fp[600], buf[64];
    snprintf(fp, sizeof(fp), "%s/HELLO.TXT", out);
    int n = ncx_read_file(fp, buf, sizeof(buf));
    CHECK(n > 0 && strncmp(buf, "HELLO NCX", 9) == 0, "HELLO.TXT содержимое");

    snprintf(fp, sizeof(fp), "%s/CASPER/UBUNTU.CFG", out);
    n = ncx_read_file(fp, buf, sizeof(buf));
    CHECK(n > 0 && strncmp(buf, "ubuntu-live", 11) == 0, "вложенный файл CASPER/UBUNTU.CFG");

    /* Windows-флакор: INSTALL.WIM без живых маркеров */
    char wp[512], wdet[256];
    snprintf(wp, sizeof(wp), "%s/win.iso", TMPDIR);
    build_iso(wp, 1);
    kind = ncx_classify(wp, wdet, sizeof(wdet));
    CHECK(kind == NCX_KIND_WINDOWS_ISO, "Win-ISO → KIND_WINDOWS_ISO");
    CHECK(strstr(wdet, "win") != NULL, "деталь содержит win");
}

/* ————— 7. VHD fixed ————— */
static void test_vhd(void) {
    printf("[vhd]\n");
    char p[512];
    snprintf(p, sizeof(p), "%s/fixed.vhd", TMPDIR);
    FILE *f = fopen(p, "wb");
    uint8_t data[4096];
    memset(data, 0xAB, sizeof(data));
    fwrite(data, 1, sizeof(data), f);
    uint8_t footer[512] = {0};
    memcpy(footer, "conectix", 8);
    /* disk size u64 BE @40 и current size u64 BE @48 */
    uint64_t csz = 4096;
    for (int i = 0; i < 8; i++) {
        footer[40 + i] = (uint8_t)(csz >> (56 - 8 * i));
        footer[48 + i] = (uint8_t)(csz >> (56 - 8 * i));
    }
    fwrite(footer, 1, 512, f);
    fclose(f);

    long long sz = ncx_vhd_data_size(p);
    CHECK(sz == 4096, "vhd current size = 4096");

    char raw[512];
    snprintf(raw, sizeof(raw), "%s/from_vhd.raw", TMPDIR);
    CHECK(ncx_vhd_fixed_to_raw(p, raw, NULL) == 0, "vhd → raw rc=0");
    char buf[16];
    int n = ncx_read_file(raw, buf, sizeof(buf));
    CHECK(n > 0 && (uint8_t)buf[0] == 0xAB, "raw данные на месте");
    unlink(p); unlink(raw);
}

/* ————— 8. lowmem pressure/swap базово ————— */
static void test_pressure(void) {
    printf("[pressure]\n");
    int pr = ncx_lowmem_pressure();
    CHECK(pr >= 0 && pr <= 100, "pressure 0..100");
}

/* ————— 9. AOT: трансляция мини-функции + precompile PE-фикстуры ————— */
static void test_aot(void) {
    printf("[aot]\n");
    /* int f(int a){ return a+2; } — gcc O0: 89 f8; 83 c0 02; c3 */
    static const uint8_t code[] = {0x89, 0xF8, 0x83, 0xC0, 0x02, 0xC3};
    aot_module_t *m = aot_module_create(1, "t");
    CHECK(m != NULL, "aot_module_create");
    CHECK(aot_translate_fn(m, code, 0x1000, sizeof(code)) == 0, "translate a+2");
    CHECK(aot_module_finalize(m) == 0, "finalize");
    int n = 0;
    const uint8_t *p = aot_module_code_ptr(m, &n);
    CHECK(p != NULL && n >= 4, "code size >= 4");
    CHECK(aot_module_entry_off(m, 0x1000) == 0, "entry off = 0");
    /* ARM64: prologue-less тело начинается с mov w8, w0 (0x2A0003E8) */
    uint32_t w0 = 0;
    memcpy(&w0, p, 4);
    CHECK(w0 == 0x2A000008u, "первый op = mov w8, w0 (orr w8,w0,w0)");
    aot_stats_t st;
    aot_module_stats(m, &st);
    CHECK(st.translated == 1 && st.x86_bytes == (int64_t)sizeof(code), "stats");
    aot_module_destroy(m);

    /* PE-фикстура: MZ + PE + секция .text с той же функцией */
    char pe[1024];
    memset(pe, 0, sizeof(pe));
    pe[0] = 'M'; pe[1] = 'Z';
    put_le32((uint8_t *)pe + 0x3C, 0x80);
    pe[0x80] = 'P'; pe[0x81] = 'E';
    put_le16((uint8_t *)pe + 0x84, 0x8664);      /* Machine x86-64 */
    put_le16((uint8_t *)pe + 0x86, 1);           /* NumberOfSections */
    put_le16((uint8_t *)pe + 0x94, 0xF0);        /* SizeOfOptionalHeader */
    put_le16((uint8_t *)pe + 0x98, 0x20000000 >> 16); /* Characteristics (мл. 16 — исправим ниже) */
    /* Optional header @0x98: Magic PE32+ */
    put_le16((uint8_t *)pe + 0x98, 0x20B);
    /* секция @0x98+0xF0 = 0x188 */
    size_t sec = 0x188;
    memcpy(pe + sec, ".text", 5);
    put_le32((uint8_t *)pe + sec + 8, 0x100);    /* VirtualSize */
    put_le32((uint8_t *)pe + sec + 12, 0x1000);  /* VirtualAddress */
    put_le32((uint8_t *)pe + sec + 16, 6);       /* SizeOfRawData */
    put_le32((uint8_t *)pe + sec + 20, 0x200);   /* PointerToRawData */
    put_le32((uint8_t *)pe + sec + 36, 0x20000000u); /* IMAGE_SCN_MEM_EXECUTE */
    memcpy(pe + 0x200, code, sizeof(code));
    char pef[300];
    snprintf(pef, sizeof(pef), "%s/mini.exe", TMPDIR);
    FILE *f = fopen(pef, "wb");
    fwrite(pe, 1, 0x300, f);
    fclose(f);
    char cache[300];
    snprintf(cache, sizeof(cache), "%s/aot", TMPDIR);
    ncx_mkdirs(cache);
    aot_stats_t pst;
    CHECK(ncx_aot_precompile(pef, cache, &pst) == 0, "precompile PE");
    CHECK(pst.translated == 1, "PE: 1 функция");
    CHECK(pst.x86_bytes == 6, "PE: 6 байт .text");
    unlink(pef);
}

/* ————— 10. hooks: имена, диспетчер syscall/вызовов ————— */
static void test_hooks(void) {
    printf("[hooks]\n");
    ncx_hooks_init_default();
    CHECK(ncx_hook_id_by_name("memcpy") == NCX_HOOK_MEMCPY, "id memcpy");
    CHECK(ncx_hook_id_by_name("socket") == NCX_HOOK_SOCKET, "id socket");
    CHECK(ncx_hook_id_by_name("no_such") == -1, "id unknown");
    CHECK(strcmp(ncx_hook_name(NCX_HOOK_WRITE), "write") == 0, "name write");

    uint64_t regs[16] = {0};
    uint64_t ret = 0;
    /* getpid-подобный: syscall getpid=39 → >0 */
    CHECK(ncx_hook_dispatch(0x4000 | 39, regs, &ret) == 0 && ret > 0, "syscall getpid");
    /* write(2) в stderr: rdi=2, rsi=ptr, rdx=len */
    static const char msg[] = "hooks-write-test\n";
    regs[7] = 2;
    regs[6] = (uint64_t)(uintptr_t)msg;
    regs[2] = sizeof(msg) - 1;
    CHECK(ncx_hook_dispatch(0x4000 | 1, regs, &ret) == 0 && ret == sizeof(msg) - 1,
          "syscall write(2)");
    /* внешний вызов strlen */
    regs[7] = (uint64_t)(uintptr_t)"hello";
    CHECK(ncx_hook_dispatch(0x8000 | NCX_HOOK_STRLEN, regs, &ret) == 0 && ret == 5,
          "hook strlen");
    /* memcpy */
    char dst[8];
    regs[7] = (uint64_t)(uintptr_t)dst;
    regs[6] = (uint64_t)(uintptr_t)"abc";
    regs[2] = 4;
    CHECK(ncx_hook_dispatch(0x8000 | NCX_HOOK_MEMCPY, regs, &ret) == 0 &&
          memcmp(dst, "abc", 4) == 0, "hook memcpy");
}

/* ————— Floppy: классификация FAT12 + argv qemu ————— */
static void write_floppy(const char *path, const char *oem) {
    uint8_t b[512];
    memset(b, 0, sizeof(b));
    memcpy(b + 3, oem, 8);
    put_le16(b + 11, 512);   /* bytes/sector */
    b[13] = 1;               /* sectors/cluster */
    put_le16(b + 14, 1);     /* reserved sectors */
    b[16] = 2;               /* number of FATs */
    put_le16(b + 17, 224);   /* root entries */
    put_le16(b + 19, 2880);  /* total sectors (1.44M) */
    b[21] = 0xF0;            /* media descriptor */
    put_le16(b + 22, 9);     /* sectors per FAT */
    put_le16(b + 24, 18);    /* sectors per track */
    put_le16(b + 26, 2);     /* heads */
    b[510] = 0x55; b[511] = 0xAA;
    FILE *f = fopen(path, "wb");
    fwrite(b, 1, sizeof(b), f);
    fclose(f);
}

static void test_floppy(void) {
    printf("[floppy]\n");
    char p[512], det[128];

    snprintf(p, sizeof(p), "%s/kolibri.img", TMPDIR);
    write_floppy(p, "KOLIBRI ");
    int k = ncx_classify(p, det, sizeof(det));
    CHECK(k == NCX_KIND_FLOPPY, "KOLIBRI OEM → KIND_FLOPPY");
    CHECK(strstr(det, "kolibri") != NULL, "detail содержит kolibri");

    snprintf(p, sizeof(p), "%s/other.img", TMPDIR);
    write_floppy(p, "MSDOS5.0");
    k = ncx_classify(p, det, sizeof(det));
    CHECK(k == NCX_KIND_FLOPPY, "чужой OEM FAT12 → KIND_FLOPPY");
    CHECK(strstr(det, "kolibri") == NULL, "detail без kolibri");
}

static void free_argv(char **av) {
    if (!av) return;
    for (char **q = av; *q; q++) free(*q);
    free(av);
}

static void test_vm_argv(void) {
    printf("[vm argv]\n");
    /* фейковый qemu в data_dir/files/engine/bin (приоритет ncx_find_tool) */
    char dir[512], tool[600];
    snprintf(dir, sizeof(dir), "%s/files/engine/bin", TMPDIR);
    ncx_mkdirs(dir);
    snprintf(tool, sizeof(tool), "%s/qemu-system-x86_64", dir);
    FILE *tf = fopen(tool, "wb");
    fprintf(tf, "#!/bin/sh\nexit 0\n");
    fclose(tf);
    chmod(tool, 0755);

    char fp[512];
    snprintf(fp, sizeof(fp), "%s/kolibri.img", TMPDIR);
    write_floppy(fp, "KOLIBRI ");

    ncx_vm_cfg_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.mode = NCX_MODE_TCG;
    cfg.ram_mb = 64;
    cfg.smp = 1;
    cfg.floppy = fp;
    cfg.headless = 1;
    char err[512] = "";
    char **av = ncx_vm_build_argv(&cfg, err, sizeof(err));
    CHECK(av != NULL, "floppy argv собран");
    if (av) {
        int has_floppy = 0, has_order_a = 0, has_pc = 0, has_none = 0,
            has_virtio_net = 0, has_tablet = 0, has_qemu64 = 0, has_nic_none = 0;
        for (int i = 0; av[i]; i++) {
            if (strcmp(av[i], "-drive") == 0 && av[i+1] && strstr(av[i+1], "if=floppy")) has_floppy = 1;
            if (strcmp(av[i], "-boot") == 0 && av[i+1] && strcmp(av[i+1], "order=a") == 0) has_order_a = 1;
            if (strcmp(av[i], "-machine") == 0 && av[i+1] && strcmp(av[i+1], "pc") == 0) has_pc = 1;
            if (strcmp(av[i], "-display") == 0 && av[i+1] && strcmp(av[i+1], "none") == 0) has_none = 1;
            if (strstr(av[i], "virtio-net")) has_virtio_net = 1;
            if (strcmp(av[i], "-device") == 0 && av[i+1] && strcmp(av[i+1], "usb-tablet") == 0) has_tablet = 1;
            if (strcmp(av[i], "-cpu") == 0 && av[i+1] && strcmp(av[i+1], "qemu64") == 0) has_qemu64 = 1;
            if (strcmp(av[i], "-nic") == 0 && av[i+1] && strcmp(av[i+1], "none") == 0) has_nic_none = 1;
        }
        CHECK(has_floppy, "-drive if=floppy");
        CHECK(has_order_a, "-boot order=a");
        CHECK(has_pc, "-machine pc");
        CHECK(has_none, "-display none (headless)");
        CHECK(!has_virtio_net, "нет virtio-net");
        CHECK(!has_tablet, "нет usb-tablet");
        CHECK(has_qemu64, "-cpu qemu64");
        CHECK(has_nic_none, "-nic none (без slirp)");
        free_argv(av);
    }

    /* режим диска не сломан */
    memset(&cfg, 0, sizeof(cfg));
    cfg.mode = NCX_MODE_TCG;
    cfg.ram_mb = 512;
    cfg.smp = 2;
    cfg.disk = "/tmp/x.qcow2";
    av = ncx_vm_build_argv(&cfg, err, sizeof(err));
    CHECK(av != NULL, "disk argv собран");
    if (av) {
        int has_q35 = 0, has_order_c = 0, has_virtio = 0, has_net = 0, has_sdl = 0;
        for (int i = 0; av[i]; i++) {
            if (strcmp(av[i], "-machine") == 0 && av[i+1] && strcmp(av[i+1], "q35") == 0) has_q35 = 1;
            if (strcmp(av[i], "-boot") == 0 && av[i+1] && strcmp(av[i+1], "order=c") == 0) has_order_c = 1;
            if (av[i+1] && strstr(av[i+1], "if=virtio")) has_virtio = 1;
            if (strstr(av[i], "user,id=n0")) has_net = 1;
            if (strcmp(av[i], "-display") == 0 && av[i+1] && strcmp(av[i+1], "sdl,gl=off") == 0) has_sdl = 1;
        }
        CHECK(has_q35, "disk: -machine q35");
        CHECK(has_order_c, "disk: order=c");
        CHECK(has_virtio, "disk: if=virtio");
        CHECK(has_net, "disk: netdev user");
        CHECK(has_sdl, "disk: display sdl (без headless)");
        free_argv(av);
    }
}

int main(void) {
    snprintf(TMPDIR, sizeof(TMPDIR), "/tmp/ncxtest-%d", (int)getpid());
    ncx_mkdirs(TMPDIR);
    ncx_set_data_dir(TMPDIR);

    test_classify();
    test_qcow();
    test_lowmem();
    test_cpu();
    test_json();
    test_iso();
    test_vhd();
    test_pressure();
    test_aot();
    test_hooks();
    test_floppy();
    test_vm_argv();

    printf("\n%s: %d failed\n", g_fail ? "FAILED" : "PASSED", g_fail);
    return g_fail ? 1 : 0;
}
