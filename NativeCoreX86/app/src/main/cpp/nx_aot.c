/* nx_aot.c — ядро AOT-рекомпилятора NCX: x86-64 → ARM64 / ARM32.
 * См. nx_aot.h для модели исполнения (BRK-ворота → ncx_hook_dispatch). */
#include "nx_aot.h"
#include "nx_arm64enc.h"
#include "nx_x86dec.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#define T0 25
#define T1 26
#define T2 27
#define T3 16
#define ZR 31

static const int XR[16] = {
    8, 3, 2, 19, -1, 20, 1, 0,
    4, 5, 10, 11, 21, 22, 23, 24
};

typedef struct { uint64_t x86; uint32_t arm; } lbl_t;
typedef struct { int kind; uint32_t at; uint64_t target; int cc; } fix_t;
enum { FIX_BCOND = 0, FIX_B = 1, FIX_BL = 2 };
typedef struct { uint64_t x86; uint32_t bl_at; uint32_t stub; int hook; int resolved; } imp_t;
typedef struct { uint64_t x86; uint32_t xlen, arm, alen; } fn_t;

struct aot_module {
    int target64;
    char name[80];
    a64_buf_t code;
    fn_t *fns; int nfns, cfns;
    lbl_t *labels; int nlabels, clabels;
    fix_t *fixs; int nfixs, cfixs;
    imp_t *imps; int nimps, cimps;
    aot_resolver_fn resolver;
    aot_stats_t st;
    void *mapped; size_t mapped_len;
};

static void *grow(void *p, int *n, int *c, size_t esz) {
    if (*n >= *c) {
        int nc = *c ? *c * 2 : 64;
        void *np = realloc(p, esz * (size_t)nc);
        if (!np) return NULL;
        p = np; *c = nc;
    }
    return p;
}
static int add_lbl(aot_module_t *m, uint64_t x86, uint32_t arm) {
    m->labels = grow(m->labels, &m->nlabels, &m->clabels, sizeof(lbl_t));
    if (!m->labels) return -1;
    m->labels[m->nlabels++] = (lbl_t){x86, arm};
    return 0;
}
static int add_fix(aot_module_t *m, int kind, uint32_t at, uint64_t target, int cc) {
    m->fixs = grow(m->fixs, &m->nfixs, &m->cfixs, sizeof(fix_t));
    if (!m->fixs) return -1;
    m->fixs[m->nfixs++] = (fix_t){kind, at, target, cc};
    return 0;
}
static int find_lbl(aot_module_t *m, uint64_t x86) {
    for (int i = 0; i < m->nlabels; i++)
        if (m->labels[i].x86 == x86) return i;
    return -1;
}
static int add_imp(aot_module_t *m, uint64_t x86, uint32_t bl_at, int hook) {
    m->imps = grow(m->imps, &m->nimps, &m->cimps, sizeof(imp_t));
    if (!m->imps) return -1;
    m->imps[m->nimps++] = (imp_t){x86, bl_at, 0, hook, 0};
    return 0;
}

static int A(aot_module_t *m) { return a64_off(&m->code); }
static void E(aot_module_t *m, uint32_t insn) { a64_emit(&m->code, insn); }

static void emit_li64(aot_module_t *m, int rd, uint64_t v) {
    if (v <= 0xFFFFFFFFull) {
        E(m, a64_movz(0, rd, (uint32_t)v & 0xFFFF, 0));
        if ((v >> 16) & 0xFFFF) E(m, a64_movk(0, rd, (uint32_t)(v >> 16) & 0xFFFF, 1));
        return;
    }
    if ((int64_t)v < 0 && (v >> 32) == 0xFFFFFFFFull) {
        uint32_t inv = ~(uint32_t)v;
        E(m, a64_movn(0, rd, inv & 0xFFFF, 0));
        if ((inv >> 16) & 0xFFFF) E(m, a64_movk(0, rd, (inv >> 16) & 0xFFFF, 1));
        E(m, a64_movk(1, rd, 0xFFFF, 2));
        E(m, a64_movk(1, rd, 0xFFFF, 3));
        return;
    }
    E(m, a64_movz(1, rd, (uint32_t)v & 0xFFFF, 0));
    if ((v >> 16) & 0xFFFF) E(m, a64_movk(1, rd, (uint32_t)(v >> 16) & 0xFFFF, 1));
    if ((v >> 32) & 0xFFFF) E(m, a64_movk(1, rd, (uint32_t)(v >> 32) & 0xFFFF, 2));
    if ((v >> 48) & 0xFFFF) E(m, a64_movk(1, rd, (uint32_t)(v >> 48) & 0xFFFF, 3));
}
/* вставка байта/слова в регистр (bfi) — сохраняет старшие биты (семантика x86) */
static void emit_bfi(aot_module_t *m, int rd, int rn, int sz) {
    if (sz == 1) E(m, 0x33001C00u | ((uint32_t)rn << 5) | (uint32_t)rd);
    else if (sz == 2) E(m, 0x33000000u | (15u << 10) | ((uint32_t)rn << 5) | (uint32_t)rd);
    else E(m, a64_orr_reg(0, rd, rn, rn));
}
static void emit_read_sp(aot_module_t *m, int rd) { E(m, a64_add_imm(1, rd, 31, 0, 0)); }
static void emit_write_sp(aot_module_t *m, int rn) {
    if (rn != 31) {
        E(m, a64_lsr_imm(1, rn, rn, 4));
        E(m, a64_lsl_imm(1, rn, rn, 4));
    }
    E(m, a64_add_imm(1, 31, rn, 0, 0));
}

/* адрес mem-операнда → rd */

/* корректировка SP с округлением до 16 (A64) */
static void emit_sp_sub(aot_module_t *m, int64_t imm) {
    int64_t v = (imm + 15) & ~15LL;
    while (v > 0) { uint32_t chunk = v > 4095 ? 4095 : (uint32_t)v;
        E(m, a64_sub_imm(1, 31, 31, chunk, 0)); v -= chunk; }
}
static void emit_sp_add(aot_module_t *m, int64_t imm) {
    int64_t v = (imm + 15) & ~15LL;
    while (v > 0) { uint32_t chunk = v > 4095 ? 4095 : (uint32_t)v;
        E(m, a64_add_imm(1, 31, 31, chunk, 0)); v -= chunk; }
}

static int emit_addr(aot_module_t *m, const x86_op_t *op, int rd) {
    if (op->type != 2) return -1;
    if (op->base == -2) { emit_li64(m, rd, (uint64_t)op->disp); return 0; }

    int use_sp = (op->base == 4);
    if (use_sp && op->index < 0) {
        int64_t d = op->disp;
        if (d >= -4095 && d <= 4095) {
            if (d >= 0) E(m, a64_add_imm(1, rd, 31, (uint32_t)d, 0));
            else E(m, a64_sub_imm(1, rd, 31, (uint32_t)(-d), 0));
            return 0;
        }
        E(m, a64_add_imm(1, rd, 31, 0, 0));          /* rd = sp */
        emit_li64(m, T3, (uint64_t)d);
        E(m, a64_add_reg(1, rd, rd, T3, 0, 0));
        return 0;
    }

    int base;
    if (use_sp) { E(m, a64_add_imm(1, rd, 31, 0, 0)); base = rd; }
    else if (op->base < 0) { emit_li64(m, rd, 0); base = rd; }
    else base = XR[op->base];

    if (op->index >= 0) {
        int ix = XR[op->index];
        int sh = op->scale == 1 ? 0 : op->scale == 2 ? 1 : op->scale == 4 ? 2 : 3;
        if (rd == base) { E(m, a64_add_lsl(T0, base, ix, sh)); base = T0; }
        else { E(m, a64_add_lsl(rd, base, ix, sh)); base = rd; }
    } else if (rd != base) {
        E(m, a64_orr_reg(1, rd, base, base));
        base = rd;
    }

    int64_t d = op->disp;
    if (d != 0) {
        if (d > 0 && d <= 4095) E(m, a64_add_imm(1, base, base, (uint32_t)d, 0));
        else if (d < 0 && d >= -4095) E(m, a64_sub_imm(1, base, base, (uint32_t)(-d), 0));
        else { emit_li64(m, T3, (uint64_t)d); E(m, a64_add_reg(1, base, base, T3, 0, 0)); }
    }
    if (base != rd) E(m, a64_orr_reg(1, rd, base, base));
    return 0;
}

/* чтение src в rd (reg/mem/imm); sz — размер операнда */
static void emit_read(aot_module_t *m, const x86_op_t *op, int rd, int sf, int sz) {
    if (op->type == 3) { emit_li64(m, rd, (uint64_t)op->imm); return; }
    if (op->type == 1) {
        int r = op->reg;
        if (r == 4) { emit_read_sp(m, rd); return; }
        int ar = XR[r];
        if (rd == ar) return;
        if (sz == 1) E(m, a64_ubfm(0, rd, ar, 0, 7));
        else if (sz == 2) E(m, a64_ubfm(0, rd, ar, 0, 15));
        else E(m, a64_orr_reg(sf, rd, ar, ar));
        return;
    }
    emit_addr(m, op, rd == T0 ? T1 : T0);
    int base = (rd == T0) ? T1 : T0;
    if (sz == 1) E(m, a64_ldrb_imm(rd, base, 0));
    else if (sz == 2) E(m, a64_ldrh_imm(rd, base, 0));
    else if (sz == 4) E(m, a64_ldr_imm(0, rd, base, 0));
    else E(m, a64_ldr_imm(1, rd, base, 0));
}
static void emit_write(aot_module_t *m, const x86_op_t *op, int rn, int sz) {
    if (op->type != 2) return;
    emit_addr(m, op, T0);
    if (sz == 1) E(m, a64_strb_imm(rn, T0, 0));
    else if (sz == 2) E(m, a64_strh_imm(rn, T0, 0));
    else E(m, a64_str_imm(sz == 8, rn, T0, 0));
}

static int xcc_to_a64(int xcc) {
    static const int map[16] = {
        A64_CC_VS, A64_CC_VC, A64_CC_CC, A64_CC_CS,
        A64_CC_EQ, A64_CC_NE, A64_CC_LS, A64_CC_HI,
        A64_CC_MI, A64_CC_PL, -1, -1,
        A64_CC_LT, A64_CC_GE, A64_CC_LE, A64_CC_GT
    };
    return (xcc >= 0 && xcc < 16) ? map[xcc] : -1;
}

static void emit_sp_sub(aot_module_t *m, int64_t imm);
static void emit_sp_add(aot_module_t *m, int64_t imm);

/* ——— ALU ——— */
static int emit_alu(aot_module_t *m, const x86_insn_t *in) {
    int aop = in->aluop;
    int sz = in->opsize;
    int sf = (sz == 8);
    int imm_mode = in->has_imm;
    int64_t imm = in->imm;
    int dst_mem = (in->dst.type == 2);
    int rd, rs;
    int flags = 1;   /* всегда считаем флаги (ленивая живость — см. REPORT) */

    if (sz == 1) {
        /* байтовый ALU: маскируем в T1 (dst) / T0 (src) */
        if (dst_mem) emit_read(m, &in->dst, T1, 0, 1);
        else if (in->dst.reg == 4) { emit_read_sp(m, T1); E(m, a64_ubfm(0, T1, T1, 0, 7)); }
        else E(m, a64_ubfm(0, T1, XR[in->dst.reg], 0, 7));
        if (imm_mode) emit_li64(m, T0, (uint64_t)(imm & 0xFF));
        else if (in->src.type == 1) {
            if (in->src.reg == 4) { emit_read_sp(m, T0); E(m, a64_ubfm(0, T0, T0, 0, 7)); }
            else E(m, a64_ubfm(0, T0, XR[in->src.reg], 0, 7));
        } else emit_read(m, &in->src, T0, 0, 1);
        rd = T1; rs = T0; sf = 0;
        /* запись байта обратно — после операции (кроме cmp/test) */
    } else {
        if (dst_mem) { emit_read(m, &in->dst, T1, sf, sz); rd = T1; }
        else if (in->dst.reg == 4) {
            /* SP: только выравненные корректировки (A64 требует 16-балльность) */
            if (imm_mode && (aop == XALU_ADD || aop == XALU_SUB)) {
                int64_t simm0 = (sz == 4) ? (int32_t)imm : imm;
                if (aop == XALU_ADD && simm0 >= 0) { emit_sp_add(m, simm0); return 0; }
                if (aop == XALU_ADD && simm0 < 0)  { emit_sp_sub(m, -simm0); return 0; }
                if (aop == XALU_SUB && simm0 >= 0) { emit_sp_sub(m, simm0); return 0; }
                if (aop == XALU_SUB && simm0 < 0)  { emit_sp_add(m, -simm0); return 0; }
            }
            emit_read_sp(m, T1); rd = T1;
        }
        else rd = XR[in->dst.reg];

        if (imm_mode) {
            int64_t simm = (sz == 4) ? (int32_t)imm : imm;
            if ((aop == XALU_ADD || aop == XALU_SUB || aop == XALU_CMP) &&
                simm >= 0 && simm <= 4095) {
                if (aop == XALU_ADD) E(m, flags ? a64_adds_imm(sf, rd, rd, (uint32_t)simm)
                                                : a64_add_imm(sf, rd, rd, (uint32_t)simm, 0));
                else if (aop == XALU_SUB) E(m, a64_subs_imm(sf, rd, rd, (uint32_t)simm));
                else E(m, a64_subs_imm(sf, ZR, rd, (uint32_t)simm));
                goto store_back;
            }
            if ((aop == XALU_ADD || aop == XALU_SUB || aop == XALU_CMP) &&
                simm < 0 && simm >= -4095) {
                uint32_t k = (uint32_t)(-simm);
                if (aop == XALU_ADD) E(m, flags ? a64_subs_imm(sf, rd, rd, k) : a64_sub_imm(sf, rd, rd, k, 0));
                else if (aop == XALU_SUB) E(m, a64_adds_imm(sf, rd, rd, k));
                else E(m, a64_adds_imm(sf, ZR, rd, k));
                goto store_back;
            }
            emit_li64(m, T0, (uint64_t)(sz == 4 ? (int32_t)imm : imm));
            rs = T0;
        } else if (in->src.type == 1) {
            if (in->src.reg == 4) { emit_read_sp(m, T0); rs = T0; }
            else rs = XR[in->src.reg];
        } else {
            emit_read(m, &in->src, T0, sf, sz);
            rs = T0;
        }

        switch (aop) {
        case XALU_ADD: E(m, a64_adds_reg(sf, rd, rd, rs, 0, 0)); break;
        case XALU_SUB: E(m, a64_subs_reg(sf, rd, rd, rs, 0, 0)); break;
        case XALU_CMP: E(m, a64_subs_reg(sf, ZR, rd, rs, 0, 0)); break;
        case XALU_AND: E(m, a64_ands_reg(sf, rd, rd, rs, 0, 0)); break;
        case XALU_OR:  E(m, a64_orr_reg_shift(sf, rd, rd, rs, 0, 0)); E(m, a64_ands_reg(sf, ZR, rd, rd, 0, 0)); break;
        case XALU_XOR: E(m, a64_eor_reg(sf, rd, rd, rs, 0, 0)); E(m, a64_ands_reg(sf, ZR, rd, rd, 0, 0)); break;
        case XALU_ADC: case XALU_SBB: return -1;
        default: return -1;
        }
        goto store_back;
    }

    /* байтовый путь: операция над T1/T0 */
    switch (aop) {
    case XALU_ADD: E(m, a64_adds_reg(0, T1, T1, T0, 0, 0)); break;
    case XALU_SUB: E(m, a64_subs_reg(0, T1, T1, T0, 0, 0)); break;
    case XALU_CMP: E(m, a64_subs_reg(0, ZR, T1, T0, 0, 0)); break;
    case XALU_AND: E(m, a64_ands_reg(0, T1, T1, T0, 0, 0)); break;
    case XALU_OR:  E(m, a64_orr_reg_shift(0, T1, T1, T0, 0, 0)); E(m, a64_ands_reg(0, ZR, T1, T1, 0, 0)); break;
    case XALU_XOR: E(m, a64_eor_reg(0, T1, T1, T0, 0, 0)); E(m, a64_ands_reg(0, ZR, T1, T1, 0, 0)); break;
    default: return -1;
    }
    if (aop != XALU_CMP) {
        if (dst_mem) emit_write(m, &in->dst, T1, 1);
        else emit_bfi(m, XR[in->dst.reg], T1, 1);
    }
    return 0;

store_back:
    if (aop == XALU_CMP) return 0;
    if (dst_mem) emit_write(m, &in->dst, rd, sz);
    else if (in->dst.type == 1 && in->dst.reg == 4) emit_write_sp(m, rd);
    return 0;
}

/* TEST: флаги без записи */
static int emit_test(aot_module_t *m, const x86_insn_t *in) {
    int sz = in->opsize;
    int sf = (sz == 8);
    int a = T1, b = T0;
    if (sz == 1) {
        if (in->dst.type == 1) E(m, a64_ubfm(0, T1, XR[in->dst.reg], 0, 7));
        else emit_read(m, &in->dst, T1, 0, 1);
        if (in->has_imm) emit_li64(m, T0, (uint64_t)(in->imm & 0xFF));
        else if (in->src.type == 1) E(m, a64_ubfm(0, T0, XR[in->src.reg], 0, 7));
        else emit_read(m, &in->src, T0, 0, 1);
        E(m, a64_ands_reg(0, ZR, a, b, 0, 0));
        return 0;
    }
    if (in->dst.type == 1) {
        if (in->dst.reg == 4) { emit_read_sp(m, T1); a = T1; }
        else a = XR[in->dst.reg];
    } else emit_read(m, &in->dst, T1, sf, sz), a = T1;

    if (in->has_imm) { emit_li64(m, T0, (uint64_t)(sz == 4 ? (int32_t)in->imm : in->imm)); b = T0; }
    else if (in->src.type == 1) {
        if (in->src.reg == 4) { emit_read_sp(m, T0); b = T0; }
        else b = XR[in->src.reg];
    } else emit_read(m, &in->src, T0, sf, sz), b = T0;

    E(m, a64_ands_reg(sf, ZR, a, b, 0, 0));
    return 0;
}

/* SHIFT: dst >>= / <<= n (+TST для NZ) */
static int emit_shift(aot_module_t *m, const x86_insn_t *in) {
    int sz = in->opsize;
    int sf = (sz == 8);
    int dst_mem = (in->dst.type == 2);
    int rd;
    if (dst_mem) { emit_read(m, &in->dst, T1, sf, sz); rd = T1; }
    else if (in->dst.reg == 4) { emit_read_sp(m, T1); rd = T1; }
    else rd = XR[in->dst.reg];

    int op = in->shiftop;
    if (op == XSH_ROL) return -1;

    if (in->has_imm) {
        int sh = (int)in->imm;
        if (sh == 0) {
            if (dst_mem) emit_write(m, &in->dst, rd, sz);
            else if (in->dst.type == 1 && in->dst.reg == 4) emit_write_sp(m, rd);
            return 0;
        }
        if (op == XSH_SHL) E(m, a64_lsl_imm(sf, rd, rd, sh));
        else if (op == XSH_SHR) E(m, a64_lsr_imm(sf, rd, rd, sh));
        else E(m, a64_asr_imm(sf, rd, rd, sh));
    } else {
        /* CL (rcx→x3) или регистр-счётчик */
        int rn;
        if (in->src.type == 1 && in->src.reg == 4) { emit_read_sp(m, T0); rn = T0; }
        else if (in->src.type == 1) rn = XR[in->src.reg];
        else { emit_read(m, &in->src, T0, 0, 4); rn = T0; }
        if (op == XSH_SHL) E(m, a64_lslv(sf, rd, rd, rn));
        else if (op == XSH_SHR) E(m, a64_lsrv(sf, rd, rd, rn));
        else E(m, a64_asrv(sf, rd, rd, rn));
    }
    E(m, a64_ands_reg(sf, ZR, rd, rd, 0, 0));   /* NZ (C/V — ограничение, см. REPORT) */
    if (dst_mem) emit_write(m, &in->dst, rd, sz);
    else if (in->dst.type == 1 && in->dst.reg == 4) emit_write_sp(m, rd);
    return 0;
}

/* ================================================================ ПЕРЕВОД */
static int translate_fn_arm64(aot_module_t *m, const uint8_t *code, uint64_t addr, uint64_t len) {
    x86_insn_t *ins = NULL;
    uint64_t *iaddr = NULL;
    int n = 0, cap = 0, failed = 0;
    uint64_t pos = 0;

    while (pos < len) {
        x86_insn_t in;
        if (x86_decode(code + pos, (int)(len - pos), addr + pos, &in) != 0 || !in.valid || in.len <= 0) { failed = 1; break; }
        if (n >= cap) {
            int nc = cap ? cap * 2 : 64;
            x86_insn_t *ni = realloc(ins, sizeof(x86_insn_t) * (size_t)nc);
            uint64_t *na = realloc(iaddr, sizeof(uint64_t) * (size_t)nc);
            if (!ni || !na) { free(ni); free(na); failed = 1; break; }
            ins = ni; iaddr = na; cap = nc;
        }
        ins[n] = in; iaddr[n] = addr + pos; n++;
        pos += (uint64_t)in.len;
    }
    if (failed || n == 0) { free(ins); free(iaddr); return -1; }

    int mark_nlabels = m->nlabels, mark_nfixs = m->nfixs, mark_nimps = m->nimps, mark_code = A(m);

    /* проверки */
    for (int i = 0; i < n; i++) {
        const x86_insn_t *in = &ins[i];
        if (in->iclass == XICLASS_UNSUPPORTED) failed = 1;
        if (in->iclass == XICLASS_JCC && xcc_to_a64(in->cc) < 0) failed = 1;
        if (in->iclass == XICLASS_CMOVCC && xcc_to_a64(in->cc) < 0) failed = 1;
        if (in->iclass == XICLASS_SETCC && xcc_to_a64(in->cc) < 0) failed = 1;
        if (in->iclass == XICLASS_ALU && (in->aluop == XALU_ADC || in->aluop == XALU_SBB)) failed = 1;
        if (in->iclass == XICLASS_SHIFT && in->shiftop == XSH_ROL) failed = 1;
        if (in->iclass == XICLASS_DIV && in->opsize == 8) failed = 1;
        if (in->iclass == XICLASS_ALU && in->opsize == 2) failed = 1;
        if (in->iclass == XICLASS_IMUL1 && in->opsize == 2) failed = 1;
        if (in->iclass == XICLASS_JMP && in->rel == 0) failed = 1;   /* jmp rm — через метку не резолвим */
        if (in->iclass == XICLASS_CALL && in->rel == 0) failed = 1;  /* call rm — без resolver-GOT */
        const x86_op_t *ops[3] = {&in->dst, &in->src, &in->src2};
        for (int k = 0; k < 3; k++) {
            const x86_op_t *o = ops[k];
            if (o->present && o->type == 2 && o->base == 5 && o->disp >= 16) failed = 1; /* стековые аргументы >6 */
            if (o->present && o->type == 2 && o->base == 5 && o->disp < 0 && 0) {}
        }
    }
    if (failed) { free(ins); free(iaddr); m->nlabels = mark_nlabels; m->nfixs = mark_nfixs; m->nimps = mark_nimps; m->code.n = mark_code; return -1; }

    int has_call = 0;
    for (int i = 0; i < n; i++) if (ins[i].iclass == XICLASS_CALL) has_call = 1;
    /* метка insn0 — ДО пролога: рекурсия/внешние переходы на вход перезапускают
     * сохранение LR (каждая активация должна сохранить свой x30). */
    add_lbl(m, iaddr[0], (uint32_t)A(m));
    if (has_call) E(m, 0xF81F0FE0u | 30u);     /* str x30, [sp, #-16]! */

    for (int i = 0; i < n && !failed; i++) {
        const x86_insn_t *in = &ins[i];
        int sf = (in->opsize == 8);
        int sz = in->opsize ? in->opsize : 4;
        if (i > 0) add_lbl(m, iaddr[i], (uint32_t)A(m));

        switch (in->iclass) {
        case XICLASS_NOP:
            E(m, a64_nop());
            break;

        case XICLASS_MOV: {
            if (in->has_imm) {
                if (in->dst.type == 1) {
                    int rd = XR[in->dst.reg];
                    if (in->dst.reg == 4) {
                        emit_li64(m, T0, (uint64_t)in->imm); emit_write_sp(m, T0);
                    } else if (sz == 1) {
                        emit_li64(m, T0, (uint64_t)(in->imm & 0xFF)); emit_bfi(m, rd, T0, 1);
                    } else if (sz == 2) {
                        emit_li64(m, T0, (uint64_t)(in->imm & 0xFFFF)); emit_bfi(m, rd, T0, 2);
                    } else if (sz == 4) {
                        E(m, a64_movz(0, rd, (uint32_t)in->imm & 0xFFFF, 0));
                        if (((uint32_t)in->imm >> 16) & 0xFFFF)
                            E(m, a64_movk(0, rd, ((uint32_t)in->imm >> 16) & 0xFFFF, 1));
                    } else emit_li64(m, rd, (uint64_t)in->imm);
                } else {
                    if (sz == 1) emit_li64(m, T0, (uint64_t)(in->imm & 0xFF));
                    else if (sz == 2) emit_li64(m, T0, (uint64_t)(in->imm & 0xFFFF));
                    else if (sz == 4) emit_li64(m, T0, (uint64_t)(uint32_t)in->imm);
                    else emit_li64(m, T0, (uint64_t)in->imm);
                    emit_write(m, &in->dst, T0, sz);
                }
                break;
            }
            /* reg/mem ← reg/mem */
            int dst_is_rsp = (in->dst.type == 1 && in->dst.reg == 4);
            int src_is_rsp = (in->src.type == 1 && in->src.reg == 4);

            if ((sz == 1 || sz == 2) && in->dst.type == 1 && in->src.type == 1 && !src_is_rsp && !dst_is_rsp) {
                emit_bfi(m, XR[in->dst.reg], XR[in->src.reg], sz);
                break;
            }
            if ((sz == 1 || sz == 2) && in->dst.type == 1 && in->src.type == 1 && src_is_rsp) {
                emit_read_sp(m, T0); emit_bfi(m, XR[in->dst.reg], T0, sz);
                break;
            }

            int rsrc;
            if (src_is_rsp) { emit_read_sp(m, T0); rsrc = T0; }
            else if (in->src.type == 1) rsrc = XR[in->src.reg];
            else { emit_read(m, &in->src, T0, sf, sz); rsrc = T0; }

            if (dst_is_rsp) { emit_write_sp(m, rsrc); break; }
            if (in->dst.type == 1) {
                if (sz == 1 || sz == 2) emit_bfi(m, XR[in->dst.reg], rsrc, sz);
                else if (XR[in->dst.reg] != rsrc) E(m, a64_orr_reg(sf, XR[in->dst.reg], rsrc, rsrc));
            } else emit_write(m, &in->dst, rsrc, sz);
            break;
        }

        case XICLASS_MOVZX: {
            int sasz = in->aluop;
            if (in->src.type == 1) {
                int rs = XR[in->src.reg];
                int rd = XR[in->dst.reg];
                if (sasz == 1) E(m, a64_ubfm(0, rd, rs, 0, 7));
                else E(m, a64_ubfm(0, rd, rs, 0, 15));
            } else {
                int rd = XR[in->dst.reg];
                emit_addr(m, &in->src, T0);
                E(m, sasz == 1 ? a64_ldrb_imm(rd, T0, 0) : a64_ldrh_imm(rd, T0, 0));
                /* ldrb/ldrh в w-регистр обнуляют верх — это совпадает с x86 movzx r64 ✓ */
            }
            break;
        }

        case XICLASS_MOVSX: {
            if (in->aluop == 100) {
                if (in->opsize == 8) E(m, a64_sxtw(8, 8));
                else E(m, a64_sxth(0, 8, 8));
                break;
            }
            int sasz = in->aluop;
            int rd = XR[in->dst.reg];
            if (in->src.type == 1) {
                int rs = XR[in->src.reg];
                E(m, sz == 8 ? (sasz == 1 ? a64_sxtb(1, rd, rs) : a64_sxth(1, rd, rs))
                             : (sasz == 1 ? a64_sxtb(0, rd, rs) : a64_sxth(0, rd, rs)));
            } else {
                emit_addr(m, &in->src, T0);
                E(m, sz == 8 ? (sasz == 1 ? a64_ldrsb_imm(1, rd, T0, 0) : a64_ldrsh_imm(1, rd, T0, 0))
                             : (sasz == 1 ? a64_ldrsb_imm(0, rd, T0, 0) : a64_ldrsh_imm(0, rd, T0, 0)));
            }
            break;
        }

        case XICLASS_MOVSXD: {
            int rd = XR[in->dst.reg];
            if (in->src.type == 1) E(m, a64_sxtw(rd, XR[in->src.reg]));
            else { emit_addr(m, &in->src, T0); E(m, a64_ldrsw_imm(rd, T0, 0)); }
            break;
        }

        case XICLASS_LEA: {
            int rd = (in->dst.reg == 4) ? T2 : XR[in->dst.reg];
            if (in->src.type == 2) emit_addr(m, &in->src, rd);
            else if (in->src.type == 1) {
                if (in->src.reg == 4) emit_read_sp(m, rd);
                else E(m, a64_orr_reg(1, rd, XR[in->src.reg], XR[in->src.reg]));
            } else emit_li64(m, rd, (uint64_t)in->src.imm);
            if (sz == 4 && in->dst.reg != 4) E(m, a64_orr_reg(0, rd, rd, rd));  /* lea r32 → нулевое расширение */
            if (in->dst.reg == 4) emit_write_sp(m, rd);
            break;
        }

        case XICLASS_PUSH: {
            int rt;
            if (in->has_imm) { emit_li64(m, T0, (uint64_t)in->imm); rt = T0; }
            else if (in->dst.type == 1) {
                if (in->dst.reg == 4) { emit_read_sp(m, T0); rt = T0; }
                else rt = XR[in->dst.reg];
            } else { emit_read(m, &in->dst, T0, 1, 8); rt = T0; }
            E(m, 0xF81F0FE0u | ((uint32_t)rt & 31));   /* str rt, [sp, #-16]! */
            break;
        }
        case XICLASS_POP: {
            int rt;
            int to_rsp = (in->dst.type == 1 && in->dst.reg == 4);
            if (to_rsp) rt = T2;
            else if (in->dst.type == 1) rt = XR[in->dst.reg];
            else rt = T0;
            E(m, 0xF8400400u | (16u << 12) | (31u << 5) | ((uint32_t)rt & 31));
            if (to_rsp) emit_write_sp(m, T2);
            break;
        }

        case XICLASS_ALU:
            if (emit_alu(m, in) != 0) failed = 1;
            break;
        case XICLASS_TEST:
            if (emit_test(m, in) != 0) failed = 1;
            break;
        case XICLASS_SHIFT:
            if (emit_shift(m, in) != 0) failed = 1;
            break;

        case XICLASS_INC:
        case XICLASS_DEC: {
            int is_inc = (in->iclass == XICLASS_INC);
            int dst_mem = (in->dst.type == 2);
            int rd;
            if (dst_mem) { emit_read(m, &in->dst, T1, sf, sz); rd = T1; }
            else if (in->dst.reg == 4) { emit_read_sp(m, T1); rd = T1; }
            else rd = XR[in->dst.reg];
            if (sz == 1) E(m, is_inc ? a64_adds_imm(0, rd, rd, 1) : a64_subs_imm(0, rd, rd, 1));
            else E(m, is_inc ? a64_adds_imm(sf, rd, rd, 1) : a64_subs_imm(sf, rd, rd, 1));
            if (dst_mem) emit_write(m, &in->dst, rd, sz);
            else if (in->dst.type == 1 && in->dst.reg == 4) emit_write_sp(m, rd);
            else if (in->dst.type == 1 && sz == 1) { /* w-запись уже обнулила верх — x86 inc r8 обновляет только байт! */
                /* коррекция: inc r8 байтовый — верх должен сохраниться. Но inc/mem8 в x86
                 * через «inc r/m8» при dst=reg8: вставляем байт обратно. Здесь rd — полный
                 * регистр, значение байта уже в младшем; верх ПОТЕРЯН (adds_imm w). */
                /* восстановить верх невозможно — поэтому байтовый INC/DEC делаем иначе: */
                failed = 1;   /* отказ честно: инкремент байтового регистра */
            }
            break;
        }
        case XICLASS_NOT: {
            int dst_mem = (in->dst.type == 2);
            int rd;
            if (dst_mem) { emit_read(m, &in->dst, T1, sf, sz); rd = T1; }
            else rd = XR[in->dst.reg];
            E(m, a64_orn_reg(sf, rd, ZR, rd));
            if (in->dst.type == 1 && in->dst.reg == 4) emit_write_sp(m, rd);
            break;
        }
        case XICLASS_NEG: {
            int dst_mem = (in->dst.type == 2);
            int rd;
            if (dst_mem) { emit_read(m, &in->dst, T1, sf, sz); rd = T1; }
            else rd = XR[in->dst.reg];
            E(m, a64_subs_reg(sf, rd, ZR, rd, 0, 0));   /* neg = subs rd, zr, rd */
            if (dst_mem) emit_write(m, &in->dst, rd, sz);
            else if (in->dst.type == 1 && in->dst.reg == 4) emit_write_sp(m, rd);
            break;
        }

        case XICLASS_IMUL: {   /* 0F AF: rd *= src */
            int rd = XR[in->dst.reg];
            if (in->src.type == 1) E(m, a64_mul(sf, rd, rd, XR[in->src.reg]));
            else { emit_read(m, &in->src, T0, sf, sz); E(m, a64_mul(sf, rd, rd, T0)); }
            break;
        }
        case XICLASS_IMUL3: {  /* 69/6B */
            int rd = XR[in->dst.reg];
            emit_li64(m, T0, (uint64_t)(sz == 4 ? (int32_t)in->imm : in->imm));
            if (in->src.type == 1) E(m, a64_mul(sf, rd, XR[in->src.reg], T0));
            else { emit_read(m, &in->src, T1, sf, sz); E(m, a64_mul(sf, rd, T1, T0)); }
            break;
        }
        case XICLASS_IMUL1: {  /* F7 /4,/5 → rdx:rax */
            if (sz == 4) {
                int u = (in->aluop == 0);
                if (in->dst.type == 1) E(m, u ? a64_umull(T0, 8, XR[in->dst.reg])
                                              : a64_smull(T0, 8, XR[in->dst.reg]));
                else { emit_read(m, &in->dst, T1, 0, 4); E(m, u ? a64_umull(T0, 8, T1) : a64_smull(T0, 8, T1)); }
                E(m, a64_orr_reg(0, 8, T0, T0));        /* rax = низ */
                E(m, a64_lsr_imm(1, T1, T0, 32));
                E(m, a64_orr_reg(0, 2, T1, T1));        /* rdx = верх (w-запись → верх 0 ✓) */
            } else {
                int u = (in->aluop == 0);
                if (in->dst.type == 1) E(m, a64_mul(1, 8, 8, XR[in->dst.reg]));
                else { emit_read(m, &in->dst, T1, 1, 8); E(m, a64_mul(1, 8, 8, T1)); }
                /* высокая часть */
                if (in->dst.type == 1) E(m, u ? a64_umulh(2, 8, XR[in->dst.reg]) : a64_smulh(2, 8, XR[in->dst.reg]));
                else E(m, u ? a64_umulh(2, 8, T1) : a64_smulh(2, 8, T1));
            }
            break;
        }
        case XICLASS_DIV: {    /* 32-бит: rdx:rax / rm → rax,rdx */
            int signed_ = in->aluop;
            /* делитель */
            if (in->dst.type == 1) E(m, a64_orr_reg(1, T2, XR[in->dst.reg], XR[in->dst.reg]));
            else { emit_read(m, &in->dst, T2, 1, 4); }
            /* делимое: (edx<<32)|eax */
            E(m, a64_lsl_imm(1, T1, 2, 32));            /* edx (уже знак/ноль расширено w-записью CDQ) */
            E(m, a64_ubfm(1, T0, 8, 0, 31));            /* eax нулевое расширение */
            E(m, a64_orr_reg(1, T1, T1, T0));
            /* делитель → знаковый64 */
            E(m, signed_ ? a64_sxtw(T2, T2) : a64_orr_reg(1, T2, T2, T2));
            E(m, signed_ ? a64_sdiv(1, T3, T1, T2) : a64_udiv(1, T3, T1, T2));
            E(m, a64_msub(1, T0, T3, T2, T1));           /* остаток = делимое - q*делитель: ra - rn*rm */
            E(m, a64_orr_reg(0, 8, T3, T3));             /* quotient → rax */
            E(m, a64_orr_reg(0, 2, T0, T0));             /* остаток → rdx */
            break;
        }

        case XICLASS_CDQ: {
            if (in->opsize == 8) { E(m, a64_orr_reg(1, 2, 8, 8)); E(m, a64_asr_imm(1, 2, 2, 63)); }
            else { E(m, a64_orr_reg(0, 2, 8, 8)); E(m, a64_asr_imm(0, 2, 2, 31)); }
            break;
        }

        case XICLASS_JMP: {
            if (in->target < addr || in->target >= addr + len) { failed = 1; break; } /* внешний jmp */
            add_fix(m, FIX_B, (uint32_t)A(m), in->target, 0);
            E(m, a64_b(0));
            break;
        }
        case XICLASS_JCC: {
            int cc = xcc_to_a64(in->cc);
            if (cc < 0) { failed = 1; break; }
            if (in->target < addr || in->target >= addr + len) { failed = 1; break; }
            add_fix(m, FIX_BCOND, (uint32_t)A(m), in->target, cc);
            E(m, a64_bcond(cc, 0));
            break;
        }
        case XICLASS_CALL: {
            /* внутренний вызов: метка уже есть (назад) либо цель внутри
             * текущей функции (вперёд, резолв на finalize); иначе — импорт */
            if (find_lbl(m, in->target) >= 0 ||
                (in->target >= addr && in->target < addr + len)) {
                add_fix(m, FIX_BL, (uint32_t)A(m), in->target, 0);
            } else {
                int hook = m->resolver ? m->resolver(in->target, NULL) : -1;
                if (hook < 0) { failed = 1; break; }
                add_imp(m, in->target, (uint32_t)A(m), hook);
            }
            E(m, a64_bl(0));
            break;
        }
        case XICLASS_RET:
            if (has_call) E(m, 0xF8400400u | (16u << 12) | (31u << 5) | 30u);  /* ldr x30,[sp],#16 */
            E(m, a64_orr_reg(1, 0, 8, 8));   /* mov x0, x8 */
            E(m, a64_ret());
            break;

        case XICLASS_LEAVE:
            E(m, a64_add_imm(1, 31, 20, 0, 0));                         /* mov sp, x20 */
            E(m, 0xF8400400u | (16u << 12) | (31u << 5) | 20u);         /* ldr x20,[sp],#16 */
            break;

        case XICLASS_SETCC: {
            int cc = xcc_to_a64(in->cc);
            if (cc < 0) { failed = 1; break; }
            E(m, a64_cset(0, T0, cc));
            if (in->dst.type == 1) emit_bfi(m, XR[in->dst.reg], T0, 1);
            else { emit_write(m, &in->dst, T0, 1); }
            break;
        }
        case XICLASS_CMOVCC: {
            int cc = xcc_to_a64(in->cc);
            if (cc < 0) { failed = 1; break; }
            int rd = XR[in->dst.reg];
            if (in->src.type == 1) E(m, a64_csel(sf, rd, XR[in->src.reg], rd, cc));
            else { emit_read(m, &in->src, T0, sf, sz); E(m, a64_csel(sf, rd, T0, rd, cc)); }
            break;
        }

        case XICLASS_SYSCALL:
            E(m, a64_brk(0x4000));  /* nr берётся из rax рантайм; inline-resume */
            break;
        case XICLASS_INT:
            E(m, a64_brk(0x4000u | ((uint32_t)in->imm & 0xFFF)));
            break;
        case XICLASS_INT3:
            E(m, a64_brk(0x2FFF));
            break;
        case XICLASS_UD:
            failed = 1;
            break;

        default:
            failed = 1;
            break;
        }
    }

    if (failed) {
        m->nlabels = mark_nlabels;
        m->nfixs = mark_nfixs;
        m->nimps = mark_nimps;
        m->code.n = mark_code;
        free(ins); free(iaddr);
        return -1;
    }

    m->fns = grow(m->fns, &m->nfns, &m->cfns, sizeof(fn_t));
    if (!m->fns) { free(ins); free(iaddr); return -1; }
    m->fns[m->nfns++] = (fn_t){addr, (uint32_t)len, (uint32_t)mark_code, (uint32_t)(A(m) - mark_code)};
    m->st.translated++;
    m->st.x86_bytes += (int64_t)len;
    m->st.arm_bytes += (int64_t)(A(m) - mark_code);
    free(ins); free(iaddr);
    return 0;
}


/* ================================================================ PRECOMPILE */
static uint32_t fnv1a(const void *p, size_t n) {
    const uint8_t *b = (const uint8_t *)p;
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; i++) { h ^= b[i]; h *= 16777619u; }
    return h;
}

static int read_all(const char *path, uint8_t **out, size_t *out_len) {
    int fd = open(path, O_RDONLY);
    if (fd < 0) return -1;
    struct stat st;
    if (fstat(fd, &st) != 0 || st.st_size <= 0 || st.st_size > 256 * 1024 * 1024) {
        close(fd);
        return -1;
    }
    uint8_t *buf = (uint8_t *)malloc((size_t)st.st_size);
    if (!buf) { close(fd); return -1; }
    size_t got = 0;
    while (got < (size_t)st.st_size) {
        ssize_t r = read(fd, buf + got, (size_t)st.st_size - got);
        if (r <= 0) break;
        got += (size_t)r;
    }
    close(fd);
    if (got == 0) { free(buf); return -1; }
    *out = buf;
    *out_len = got;
    return 0;
}

/* PE: найти исполняемую секцию → (raw_off, size, rva) */
static int pe_text(const uint8_t *b, size_t n, size_t *off, size_t *sz, uint32_t *rva) {
    if (n < 0x40 || b[0] != 'M' || b[1] != 'Z') return -1;
    uint32_t lfanew = *(const uint32_t *)(b + 0x3C);
    if ((size_t)lfanew + 24 >= n || *(const uint32_t *)(b + lfanew) != 0x00004550u)
        return -1;
    uint16_t nsec = *(const uint16_t *)(b + lfanew + 6);
    uint16_t optsz = *(const uint16_t *)(b + lfanew + 20);
    size_t secoff = (size_t)lfanew + 24 + optsz;
    int found = 0;
    size_t best_off = 0, best_sz = 0;
    uint32_t best_rva = 0;
    for (int i = 0; i < nsec; i++) {
        size_t so = secoff + (size_t)i * 40;
        if (so + 40 > n) break;
        uint32_t vsz = *(const uint32_t *)(b + so + 8);
        uint32_t va  = *(const uint32_t *)(b + so + 12);
        uint32_t rsz = *(const uint32_t *)(b + so + 16);
        uint32_t ro  = *(const uint32_t *)(b + so + 20);
        uint32_t chr = *(const uint32_t *)(b + so + 36);
        int exec = (chr & 0x20000000u) != 0;
        int is_text = memcmp(b + so, ".text", 5) == 0;
        if ((exec || is_text) && rsz && (size_t)ro + rsz <= n) {
            if (!found || is_text) {
                best_off = ro; best_sz = rsz; best_rva = va;
                found = 1;
                if (is_text) break;
            }
            (void)vsz;
        }
    }
    if (!found) return -1;
    *off = best_off; *sz = best_sz; *rva = best_rva;
    return 0;
}

/* ELF64: найти SHT_PROGBITS+SHF_EXECINSTR секцию → (off, size, addr) */
static int elf_text(const uint8_t *b, size_t n, size_t *off, size_t *sz, uint64_t *addr) {
    if (n < 64 || b[0] != 0x7F || b[1] != 'E' || b[2] != 'L' || b[3] != 'F') return -1;
    if (b[4] != 2 || b[5] != 1) return -1;                 /* ELF64 LE */
    uint64_t shoff = *(const uint64_t *)(b + 40);
    uint16_t shentsz = *(const uint16_t *)(b + 58);
    uint16_t shnum = *(const uint16_t *)(b + 60);
    uint16_t shstrndx = *(const uint16_t *)(b + 62);
    if (!shoff || !shnum || (size_t)shoff + (size_t)shnum * shentsz > n) return -1;
    const uint8_t *shstr = b + shoff + (size_t)shstrndx * shentsz;
    uint64_t stroff = *(const uint64_t *)(shstr + 24);
    size_t strsz = (size_t)*(const uint64_t *)(shstr + 32);
    if (stroff + strsz > n) return -1;
    int found = 0;
    size_t best_off = 0, best_sz = 0;
    uint64_t best_addr = 0;
    for (int i = 0; i < shnum; i++) {
        const uint8_t *sh = b + shoff + (size_t)i * shentsz;
        uint32_t name = *(const uint32_t *)sh;
        uint32_t type = *(const uint32_t *)(sh + 4);
        uint64_t flags = *(const uint64_t *)(sh + 8);
        uint64_t soff = *(const uint64_t *)(sh + 24);
        uint64_t ssize = *(const uint64_t *)(sh + 32);
        if (type != 1 || !(flags & 4)) continue;          /* PROGBITS + EXEC */
        if (!ssize || soff + ssize > n) continue;
        const char *nm = (const char *)(b + stroff + name);
        int is_text = (stroff + name < stroff + strsz && strcmp(nm, ".text") == 0);
        if (!found || is_text) {
            best_off = (size_t)soff; best_sz = (size_t)ssize; best_addr = *(const uint64_t *)(sh + 16);
            found = 1;
            if (is_text) break;
        }
    }
    if (!found) return -1;
    *off = best_off; *sz = best_sz; *addr = best_addr;
    return 0;
}

/* обход кода: пропуск padding, границы функций — по RET */
static int translate_region(aot_module_t *m, const uint8_t *code, size_t len,
                           uint64_t base, aot_stats_t *st) {
    size_t pos = 0;
    while (pos < len) {
        /* padding: int3 / nop / длинные nop 0F 1F… */
        if (code[pos] == 0x00 || code[pos] == 0x90 || code[pos] == 0xCC) { pos++; continue; }
        if (code[pos] == 0x66 && pos + 1 < len && code[pos + 1] == 0x90) { pos += 2; continue; }
        if (code[pos] == 0x0F && pos + 1 < len && code[pos + 1] == 0x1F) {
            x86_insn_t in;
            if (x86_decode(code + pos, (int)(len - pos), base + pos, &in) == 0 && in.valid) {
                pos += (size_t)in.len;
                continue;
            }
        }
        /* функция: декодируем до RET (с потолком — защита от мусора) */
        size_t start = pos, p = pos;
        int done = 0;
        while (p < len && p - start < 65536) {
            x86_insn_t in;
            if (x86_decode(code + p, (int)(len - p), base + p, &in) != 0 || !in.valid ||
                in.len <= 0)
                break;
            p += (size_t)in.len;
            if (in.iclass == XICLASS_RET) { done = 1; break; }
        }
        if (!done) break;                    /* хвост не разобрался — стоп */
        size_t flen = p - start;
        if (aot_translate_fn(m, code + start, base + start, (uint64_t)flen) == 0) {
            if (st) { st->translated++; st->x86_bytes += (int64_t)flen; }
        } else {
            if (st) st->unsupported++;
        }
        pos = p;
    }
    return 0;
}

int ncx_aot_precompile(const char *path, const char *cache_dir, aot_stats_t *out) {
    if (!path) return -1;
    aot_stats_t local;
    if (!out) out = &local;
    memset(out, 0, sizeof(*out));
    out->target64 = 1;

    uint8_t *buf = NULL;
    size_t n = 0;
    if (read_all(path, &buf, &n) != 0) return -1;

    size_t off = 0, sz = 0;
    uint64_t base = 0;
    int kind = 0; /* 1=PE 2=ELF 3=raw */
    uint32_t rva32 = 0;
    if (pe_text(buf, n, &off, &sz, &rva32) == 0) {
        kind = 1;
        base = rva32;
    } else if (elf_text(buf, n, &off, &sz, &base) == 0) {
        kind = 2;
    } else {
        /* загрузочный сектор / сырой образ: первый трек целиком (≤8 КиБ) */
        kind = 3;
        off = 0;
        sz = n < 8192 ? n : 8192;
        base = 0;
    }
    if (off + sz > n) { free(buf); return -1; }

    aot_module_t *m = aot_module_create(1, "prep");
    if (!m) { free(buf); return -1; }
    translate_region(m, buf + off, sz, base, out);
    aot_module_finalize(m);

    int rc = 0;
    if (out->translated > 0 && cache_dir) {
        char cpath[1024];
        uint32_t h = fnv1a(buf + off, sz);
        snprintf(cpath, sizeof(cpath), "%s/%08x.aot", cache_dir, h);
        rc = aot_module_save(m, cpath);
    }
    aot_module_stats(m, out);
    aot_module_destroy(m);
    free(buf);
    (void)kind;
    return rc;
}

/* ================================================================ API */
aot_module_t *aot_module_create(int target64, const char *name) {
    aot_module_t *m = calloc(1, sizeof(*m));
    if (!m) return NULL;
    m->target64 = target64;
    a64_init(&m->code);
    snprintf(m->name, sizeof(m->name), "%s", name ? name : "aot");
    m->st.target64 = target64;
    return m;
}
void aot_module_destroy(aot_module_t *m) {
    if (!m) return;
    if (m->mapped) munmap(m->mapped, m->mapped_len);
    a64_free(&m->code);
    free(m->fns); free(m->labels); free(m->fixs); free(m->imps);
    free(m);
}
void aot_module_set_resolver(aot_module_t *m, aot_resolver_fn fn) { if (m) m->resolver = fn; }

int aot_translate_fn(aot_module_t *m, const uint8_t *code, uint64_t addr, uint64_t len) {
    if (!m || !code || !len) return -1;
    if (!m->target64) return -1;   /* ARM32 — этап 2 (см. REPORT) */
    return translate_fn_arm64(m, code, addr, len);
}

int aot_module_finalize(aot_module_t *m) {
    if (!m) return -1;
    /* стабы внешних вызовов */
    for (int i = 0; i < m->nimps; i++) {
        if (m->imps[i].resolved) continue;
        uint32_t stub = (uint32_t)A(m);
        E(m, a64_brk(0x8000u | ((uint32_t)m->imps[i].hook & 0xFFF)));  /* LR-resume */
        /* все imp с тем же x86 → тот же stub */
        for (int j = i; j < m->nimps; j++)
            if (m->imps[j].x86 == m->imps[i].x86) {
                m->imps[j].stub = stub;
                m->imps[j].resolved = 1;
            }
    }
    /* патч фиксаций */
    for (int i = 0; i < m->nfixs; i++) {
        fix_t *f = &m->fixs[i];
        int li = find_lbl(m, f->target);
        if (li < 0) return -1;
        int32_t rel = (int32_t)(m->labels[li].arm - f->at);
        if (f->kind == FIX_BCOND) a64_patch(&m->code, (int)f->at, a64_bcond(f->cc, rel));
        else if (f->kind == FIX_B) a64_patch(&m->code, (int)f->at, a64_b(rel));
        else a64_patch(&m->code, (int)f->at, a64_bl(rel));
    }
    /* патч BL к импортам */
    for (int i = 0; i < m->nimps; i++) {
        int32_t rel = (int32_t)(m->imps[i].stub - m->imps[i].bl_at);
        a64_patch(&m->code, (int)m->imps[i].bl_at, a64_bl(rel));
    }
    return 0;
}

/* BCOND-фиксация теряет cc: храним исходную инструкцию — исправим: */
/* (fix хранит только смещение; поэтому в FIX_BCOND запомним cc в поле target>>60?) —
 * Проще: пересобираем bcond из сохранённого cc. Добавим хранение cc в fix_t.kind: */

int aot_module_save(aot_module_t *m, const char *path) {
    if (!m) return -1;
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    struct { char magic[8]; int32_t ver, target64, nfns, nlabels, nfixs, nimps; uint32_t code_bytes; } h;
    memcpy(h.magic, "NCAOT01", 8);
    h.ver = 1; h.target64 = m->target64; h.nfns = m->nfns;
    h.nlabels = m->nlabels; h.nfixs = m->nfixs; h.nimps = m->nimps;
    h.code_bytes = (uint32_t)(m->code.n * 4);
    fwrite(&h, sizeof(h), 1, f);
    fwrite(m->code.w, 4, (size_t)m->code.n, f);
    if (m->nfns) fwrite(m->fns, sizeof(fn_t), (size_t)m->nfns, f);
    if (m->nlabels) fwrite(m->labels, sizeof(lbl_t), (size_t)m->nlabels, f);
    if (m->nfixs) fwrite(m->fixs, sizeof(fix_t), (size_t)m->nfixs, f);
    if (m->nimps) fwrite(m->imps, sizeof(imp_t), (size_t)m->nimps, f);
    fclose(f);
    return 0;
}

aot_module_t *aot_module_load(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    struct { char magic[8]; int32_t ver, target64, nfns, nlabels, nfixs, nimps; uint32_t code_bytes; } h;
    if (fread(&h, sizeof(h), 1, f) != 1 || memcmp(h.magic, "NCAOT01", 8) != 0) { fclose(f); return NULL; }
    aot_module_t *m = aot_module_create(h.target64, "loaded");
    m->nfns = h.nfns; m->nlabels = h.nlabels; m->nfixs = h.nfixs; m->nimps = h.nimps;
    m->cfns = h.nfns; m->clabels = h.nlabels; m->cfixs = h.nfixs; m->cimps = h.nimps;
    int nwords = (int)(h.code_bytes / 4);
    m->code.w = malloc((size_t)nwords * 4);
    m->code.n = nwords; m->code.cap = nwords;
    if (fread(m->code.w, 4, (size_t)nwords, f) != (size_t)nwords) { fclose(f); aot_module_destroy(m); return NULL; }
    if (h.nfns) { m->fns = malloc(sizeof(fn_t) * (size_t)h.nfns); fread(m->fns, sizeof(fn_t), (size_t)h.nfns, f); }
    if (h.nlabels) { m->labels = malloc(sizeof(lbl_t) * (size_t)h.nlabels); fread(m->labels, sizeof(lbl_t), (size_t)h.nlabels, f); }
    if (h.nfixs) { m->fixs = malloc(sizeof(fix_t) * (size_t)h.nfixs); fread(m->fixs, sizeof(fix_t), (size_t)h.nfixs, f); }
    if (h.nimps) { m->imps = malloc(sizeof(imp_t) * (size_t)h.nimps); fread(m->imps, sizeof(imp_t), (size_t)h.nimps, f); }
    fclose(f);
    return m;
}

void *aot_module_materialize(aot_module_t *m) {
    if (!m || m->mapped) return m ? m->mapped : NULL;
    size_t sz = (size_t)m->code.n * 4;
    if (sz == 0) return NULL;
    void *p = mmap(NULL, sz, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) return NULL;
    memcpy(p, m->code.w, sz);
    if (mprotect(p, sz, PROT_READ | PROT_EXEC) != 0) { munmap(p, sz); return NULL; }
    m->mapped = p;
    m->mapped_len = sz;
    return p;
}

uint64_t aot_module_entry(aot_module_t *m, uint64_t x86_addr) {
    if (!m) return 0;
    for (int i = 0; i < m->nfns; i++)
        if (m->fns[i].x86 == x86_addr)
            return (uint64_t)(uintptr_t)((uint8_t *)m->mapped + m->fns[i].arm);
    return 0;
}
void aot_module_stats(aot_module_t *m, aot_stats_t *out) {
    if (m && out) *out = m->st;
}
const uint8_t *aot_module_code_ptr(aot_module_t *m, int *nbytes) {
    if (!m) { if (nbytes) *nbytes = 0; return NULL; }
    if (nbytes) *nbytes = m->code.n * 4;
    return (const uint8_t *)m->code.w;
}
uint64_t aot_module_entry_off(aot_module_t *m, uint64_t x86_addr) {
    if (!m) return 0;
    for (int i = 0; i < m->nfns; i++)
        if (m->fns[i].x86 == x86_addr) return m->fns[i].arm;
    return 0;
}
