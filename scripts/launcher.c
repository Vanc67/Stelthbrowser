// EkbDrive.exe — од-файловый запускатель игры «Екатеринбург за рулём» для Windows.
// К концу exe дописан zip (без сжатия, STORE) со всей игрой (dist/).
// При запуске exe распаковывает игру во %TEMP%\EkbDrive и открывает index.html
// в браузере по умолчанию (WebGL2). Сборка: scripts/make_exe.py (zig cc → windows).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#ifdef _WIN32
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#include <windows.h>
#pragma comment(linker, "/SUBSYSTEM:WINDOWS")
#else
// Linux-режим — только для теста логики распаковки SFX (scripts/make_exe.py --test)
#include <sys/stat.h>
#include <unistd.h>
#endif

static uint32_t rd32(const unsigned char *p) { return p[0] | (p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
static uint16_t rd16(const unsigned char *p) { return p[0] | (p[1] << 8); }

int main(void) {
#ifdef _WIN32
    FreeConsole(); // прячем консольное окно (лаунчер GUI)
    wchar_t self[MAX_PATH];
    GetModuleFileNameW(NULL, self, MAX_PATH);
    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    wchar_t dir[MAX_PATH];
    swprintf(dir, MAX_PATH, L"%sEkbDrive", tmp);
    CreateDirectoryW(dir, NULL);
#else
    const char *self = "./EkbDrive-test";
    const char *dir = "./ekb-extract-test";
    mkdir(dir, 0755);
#endif

    FILE *f;
    // открыть самого себя по пути
#ifdef _WIN32
    char selfA[MAX_PATH];
    WideCharToMultiByte(CP_UTF8, 0, self, -1, selfA, MAX_PATH, NULL, NULL);
    f = fopen(selfA, "rb");
#else
    f = fopen(self, "rb");
#endif
    if (!f) { fprintf(stderr, "cannot open self\n"); return 1; }
    fseek(f, 0, SEEK_END);
    long fsize = ftell(f);
    long scan = fsize > 70000 ? 70000 : fsize;
    unsigned char *tail = malloc(scan);
    fseek(f, fsize - scan, SEEK_SET);
    if (fread(tail, 1, scan, f) != (size_t)scan) { fclose(f); return 1; }
    long eocd = -1;
    for (long i = scan - 22; i >= 0; i--)
        if (tail[i] == 0x50 && tail[i+1] == 0x4b && tail[i+2] == 0x05 && tail[i+3] == 0x06) { eocd = fsize - scan + i; break; }
    if (eocd < 0) { fprintf(stderr, "no zip EOCD\n"); fclose(f); return 1; }
    fseek(f, eocd, SEEK_SET);
    unsigned char eh[22];
    if (fread(eh, 1, 22, f) != 22) { fclose(f); return 1; }
    uint16_t n = rd16(eh + 10);
    uint32_t cdSize = rd32(eh + 12), cdOff = rd32(eh + 16);
    // zip дописан в конец exe — все смещения внутри zip относительные от его начала
    long zipBase = eocd - (long)cdSize - (long)cdOff;
    fseek(f, zipBase + cdOff, SEEK_SET);
    unsigned char *cd = malloc(cdSize);
    if (fread(cd, 1, cdSize, f) != cdSize) { fclose(f); return 1; }

    long p = 0;
    int files = 0;
    char indexPath[1024] = "";
    while (p + 46 <= (long)cdSize) {
        if (rd32(cd + p) != 0x02014b50) break;
        uint16_t method = rd16(cd + p + 10);
        uint32_t csize = rd32(cd + p + 20);
        uint16_t nlen = rd16(cd + p + 28), xlen = rd16(cd + p + 30), clen = rd16(cd + p + 32);
        uint32_t lho = rd32(cd + p + 42);
        char name[512];
        if (nlen > 500) break;
        memcpy(name, cd + p + 46, nlen); name[nlen] = 0;
        p += 46 + nlen + xlen + clen;
        if (method != 0) { fprintf(stderr, "entry %s not STORED\n", name); continue; }
        // локальный заголовок (смещение относительно zipBase)
        unsigned char lh[30];
        fseek(f, zipBase + lho, SEEK_SET);
        if (fread(lh, 1, 30, f) != 30 || rd32(lh) != 0x04034b50) { fprintf(stderr, "bad local header %s\n", name); continue; }
        uint16_t ln = rd16(lh + 26), lx = rd16(lh + 28);
        long dataOff = zipBase + lho + 30 + ln + lx;
        // путь назначения
        char out[1200];
#ifdef _WIN32
        snprintf(out, sizeof out, "%s\\%s", dir, name);
#else
        snprintf(out, sizeof out, "%s/%s", dir, name);
#endif
        // создаём каталоги по пути
        for (char *q = out + 1; *q; q++)
            if (*q == '/' || *q == '\\') { *q = 0;
#ifdef _WIN32
                CreateDirectoryA(out, NULL);
#else
                mkdir(out, 0755);
#endif
                *q = '/';
            }
#ifdef _WIN32
        CreateDirectoryA(out, NULL); // на случай корня
#endif
        FILE *o = fopen(out, "wb");
        if (!o) { fprintf(stderr, "cannot write %s\n", out); continue; }
        fseek(f, dataOff, SEEK_SET);
        unsigned char buf[65536];
        uint32_t left = csize;
        while (left) { uint32_t chunk = left > 65536 ? 65536 : left; if (fread(buf, 1, chunk, f) != chunk) break; fwrite(buf, 1, chunk, o); left -= chunk; }
        fclose(o);
        files++;
        if (!strcmp(name, "index.html") || !strcmp(name, "./index.html"))
            snprintf(indexPath, sizeof indexPath, "%s", out);
    }
    fclose(f);
    if (!indexPath[0]) { fprintf(stderr, "index.html not found in zip\n"); return 1; }
#ifdef _WIN32
    wchar_t wpath[MAX_PATH];
    MultiByteToWideChar(CP_UTF8, 0, indexPath, -1, wpath, MAX_PATH);
    HINSTANCE r = ShellExecuteW(NULL, L"open", wpath, NULL, NULL, SW_SHOWNORMAL);
    if ((INT_PTR)r <= 32) {
        MessageBoxW(NULL, L"Не удалось открыть игру в браузере. Откройте вручную:\n%TEMP%\\EkbDrive\\index.html", L"Екатеринбург за рулём", MB_OK | MB_ICONWARNING);
        return 1;
    }
    return 0;
#else
    printf("extracted %d files, index: %s\n", files, indexPath);
    return 0;
#endif
}
