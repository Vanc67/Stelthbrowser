/* nx_aot.h — статический AOT-рекомпилятор NCX: x86/x86-64 → ARM64/ARM32.
 *
 * Принцип (как в нативных портах ПК-игр): на этапе подготовки образа текст
 * x86-функций переводится в нативные инструкции ARM и кэшируется на диске
 * (engine/aot/…). Во время работы гостя ЦП выполняет уже готовый ARM-код.
 *
 * Системные вызовы и внешние вызовы проходят через BRK-ворота →
 * ncx_hook_dispatch (файлы/сокеты — напрямую в ядро Android, без виртуальных
 * IDE/SATA-контроллеров). Графика: DDraw/D3D-хуки → GLES2 (nx_gles.c).
 */
#ifndef NX_AOT_H
#define NX_AOT_H

#include <stdint.h>

typedef struct aot_module aot_module_t;

typedef struct {
    int translated;        /* функций переведено */
    int unsupported;       /* функций отклонено (непокрытые опкоды/фиксации) */
    int64_t x86_bytes;     /* исходных байт */
    int64_t arm_bytes;     /* переведённых байт */
    int target64;          /* 1=arm64, 0=arm32 */
} aot_stats_t;

/* резолвер внешних адресов: возвращает hook-id (>=0) или -1 (неизвестен) */
typedef int (*aot_resolver_fn)(uint64_t x86_addr, const char *name_hint);

aot_module_t *aot_module_create(int target64, const char *name);
void aot_module_destroy(aot_module_t *m);
void aot_module_set_resolver(aot_module_t *m, aot_resolver_fn fn);

/* Перевод одной x86-функции (addr — виртуальный адрес начала, len — размер).
 * Возвращает 0 (ok) либо -1 (непокрыто → функция остаётся на интерпретации). */
int aot_translate_fn(aot_module_t *m, const uint8_t *code, uint64_t addr, uint64_t len);

/* Фиксация всех переходов/импортов. Возвращает 0. */
int aot_module_finalize(aot_module_t *m);

/* Кэш на диске */
int aot_module_save(aot_module_t *m, const char *path);
aot_module_t *aot_module_load(const char *path);

/* Превращение кэша в исполняемую память (mmap RW→RX). NULL при ошибке. */
void *aot_module_materialize(aot_module_t *m);
/* ARM-адрес входа функции (относительно базы) либо 0 */
uint64_t aot_module_entry(aot_module_t *m, uint64_t x86_addr);
void aot_module_stats(aot_module_t *m, aot_stats_t *out);
/* хост-доступ: сырой байт-код модуля (для тестов/кэша) */
const uint8_t *aot_module_code_ptr(aot_module_t *m, int *nbytes);
/* ARM-смещение входа (относительно базы модуля) либо 0 */
uint64_t aot_module_entry_off(aot_module_t *m, uint64_t x86_addr);

/* ——— Преп-компиляция файла образа (PE/ELF/загрузочный сектор) ——— */
/* Анализирует контейнер (MZ→PE32/PE32+, \x7fELF→ELF64, иначе — сырые
 * байты/загрузочный сектор), находит исполняемые секции (.text), переводит
 * функции (границы — по RET, пропуская padding) и сохраняет модуль в
 * cache_dir/<hash>.aot. out — статистика (можно NULL). 0 — ок. */
int ncx_aot_precompile(const char *path, const char *cache_dir, aot_stats_t *out);

/* ——— Хук-диспетчер (общий с nx_hooks.c) ——— */
/* hook_id: 0x8000|номер = внешний вызов (libc/Win32), 0x4000|nr = linux syscall.
 * regs — 16 x86-регистров в порядке {rax,rcx,rdx,rbx,rsp,rbp,rsi,rdi,r8..r15}
 * в форме ARM-значений (уже отмапленных). Возвращает 0; ret кладётся в regs[0]. */
int ncx_hook_dispatch(int hook_id, uint64_t *regs, uint64_t *ret_out);

/* Идентификаторы хуков (совпадают с известными libc-символами по имени) */
enum {
    NCX_HOOK_NONE = 0,
    NCX_HOOK_EXIT, NCX_HOOK_OPEN, NCX_HOOK_CLOSE, NCX_HOOK_READ, NCX_HOOK_WRITE,
    NCX_HOOK_LSEEK, NCX_HOOK_STAT, NCX_HOOK_MKDIR, NCX_HOOK_UNLINK,
    NCX_HOOK_SOCKET, NCX_HOOK_CONNECT, NCX_HOOK_SEND, NCX_HOOK_RECV, NCX_HOOK_BIND, NCX_HOOK_LISTEN,
    NCX_HOOK_MEMCPY, NCX_HOOK_MEMSET, NCX_HOOK_MEMMOVE, NCX_HOOK_STRLEN,
    NCX_HOOK_STRCMP, NCX_HOOK_STRNCPY, NCX_HOOK_MALLOC, NCX_HOOK_FREE,
    NCX_HOOK_WRITE_FULL,          /* write → наш лог/канал */
    NCX_HOOK_GFX_PRESENT,         /* DirectDraw/D3D Present → GLES2/shm */
    NCX_HOOK_GFX_BLIT,
    NCX_HOOK_GFX_FILL,
    NCX_HOOK_D3D_CLEAR,
    NCX_HOOK_D3D_DRAW,
    NCX_HOOK_COUNT
};

/* имя символа → hook id (-1 если неизвестен) */
int ncx_hook_id_by_name(const char *name);
const char *ncx_hook_name(int id);

/* Регистрация callback-реализаций (задаёт движок/ядро) */
typedef int (*ncx_hook_fn)(uint64_t *regs, uint64_t *ret);
void ncx_hook_register(int id, ncx_hook_fn fn);
void ncx_hooks_init_default(void);   /* файл/сеть/графика по умолчанию */

#endif
