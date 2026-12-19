/* Тестовый шим AOT-компилятора: экспорт + набор x86-64 функций для
 * дифференциального теста (нативный запуск vs Unicorn ARM64). */
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include "../NativeCoreX86/app/src/main/cpp/nx_aot.h"

struct shim {
    aot_module_t *m;
    uint64_t base;
};
typedef struct shim shim_t;

void *shim_create(int with_hooks) {
    (void)with_hooks;
    shim_t *s = (shim_t *)calloc(1, sizeof(shim_t));
    s->m = aot_module_create(1, "test");
    return s;
}

int shim_translate(void *sh, void *code, uint64_t base, uint64_t len) {
    shim_t *s = (shim_t *)sh;
    if (aot_translate_fn(s->m, (const uint8_t *)code, (uint64_t)base, (uint64_t)len))
        return -1;
    s->base = base;
    return 0;
}

int shim_finalize(void *sh) {
    shim_t *s = (shim_t *)sh;
    return aot_module_finalize(s->m);
}

void *shim_code(void *sh, int *out_len) {
    shim_t *s = (shim_t *)sh;
    return (void *)aot_module_code_ptr(s->m, out_len);
}

uint64_t shim_entry_off(void *sh, uint64_t orig_addr) {
    shim_t *s = (shim_t *)sh;
    return aot_module_entry_off(s->m, orig_addr);
}

void shim_destroy(void *sh) {
    shim_t *s = (shim_t *)sh;
    if (!s) return;
    aot_module_destroy(s->m);
    free(s);
}

/* ===================== тестовые функции ===================== */

__attribute__((noinline, used)) int fn_fib(int n) {
    if (n < 2) return n;
    return fn_fib(n - 1) + fn_fib(n - 2);
}

__attribute__((noinline, used)) int fn_sum(int n) {
    int i, s = 0;
    for (i = 0; i < n; i++) s += i;
    return s;
}

__attribute__((noinline, used)) int fn_max(int a, int b, int c) {
    int r = a;
    if (b > r) r = b;
    if (c > r) r = c;
    return r;
}

__attribute__((noinline, used)) int fn_clamp(int x, int lo, int hi) {
    if (x < lo) return lo;
    if (x > hi) return hi;
    return x;
}

__attribute__((noinline, used)) int fn_gcd(int a, int b) {
    while (b != 0) {
        int t = a % b;
        a = b;
        b = t;
    }
    return a;
}

__attribute__((noinline, used)) long fn_fact(int n) {
    long r = 1;
    int i;
    for (i = 2; i <= n; i++) r *= i;
    return r;
}

__attribute__((noinline, used)) int fn_bits(int x) {
    int c = 0;
    while (x != 0) { c++; x >>= 1; }
    return c;
}

__attribute__((noinline, used)) int fn_len(const char *s) {
    int n = 0;
    while (s[n] != 0) n++;
    return n;
}

__attribute__((noinline, used)) int fn_mix(int a, int b, int c, int d, int e, int f) {
    int r = a * b + c * d - e * f;
    int i;
    if (r > 1000) r = r - 100;
    for (i = 0; i < 3; i++) r += i * a;
    return r;
}

/* внутренние вызовы (call chain внутри модуля) */
__attribute__((noinline)) static int fn_add2(int a) { return a + 2; }
__attribute__((noinline)) static int fn_mul3(int a) { return a * 3; }
__attribute__((noinline, used)) int fn_nest(int a) { return fn_mul3(fn_add2(a)); }

__attribute__((noinline, used)) int fn_absd(int x) { return x < 0 ? -x : x; }

__attribute__((noinline, used)) unsigned fn_byte(unsigned x) {
    return ((x >> 4) & 0xF) | ((x & 0xF) << 4);
}

__attribute__((noinline, used)) int fn_logic(int a, int b) {
    int t = a & b;
    int u = a | b;
    int v = a ^ b;
    return (t ^ u) + (v & ~t);
}

__attribute__((noinline, used)) long fn_lea(long a, long b) {
    long arr[4];
    arr[0] = a; arr[1] = b; arr[2] = a + b; arr[3] = a - b;
    return arr[0] + arr[1] * 2 + arr[2] * 3 + arr[3] * 4;
}

/* локальные переменные через rsp */
__attribute__((noinline, used)) int fn_stack(int n) {
    int a[8];
    int i, s = 0;
    for (i = 0; i < 8; i++) { a[i] = i * n; s += a[i]; }
    return s + a[0] + a[7];
}

__attribute__((noinline, used)) int fn_div(int a, int b) { return a / b; }

__attribute__((noinline, used)) int fn_deep(int n) {
    int s = 0, i, j;
    for (i = 0; i < n; i++) {
        for (j = 0; j < 5; j++) {
            s += i * j;
            if (s > 100000) s -= 1000;
        }
        s ^= i;
    }
    return s;
}
