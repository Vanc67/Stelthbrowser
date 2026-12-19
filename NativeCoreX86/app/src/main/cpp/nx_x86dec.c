/* nx_x86dec.c — декодер x86/x86-64 для AOT-рекомпилятора NCX (подмножество). */
#include "nx_x86dec.h"

#include <string.h>

static int need(const uint8_t *c, int len, int at) { return len - at; }

/* ModRM/SIB/disp разбор */
typedef struct {
    int mod, reg, rm;
    int has_sib, sib_scale, sib_index, sib_base;
    int disp_size;      /* 0,1,4 */
    int rip_rel;
    int consumed;       /* сколько байт после opcode+modrm */
} modrm_t;

static int parse_modrm(const uint8_t *c, int avail, int addr32, modrm_t *m) {
    if (avail < 1) return -1;
    uint8_t b = c[0];
    m->mod = b >> 6;
    m->reg = (b >> 3) & 7;
    m->rm = b & 7;
    m->has_sib = 0; m->disp_size = 0; m->rip_rel = 0;
    m->consumed = 1;
    int p = 1;

    if (m->rm == 4 && m->mod != 3) {       /* SIB (только при mod!=3: mod=3 rm=4 = регистр rsp/r12) */
        if (avail < 2) return -1;
        uint8_t s = c[1];
        m->has_sib = 1;
        m->sib_scale = 1 << (s >> 6);
        m->sib_index = (s >> 3) & 7;
        m->sib_base = s & 7;
        m->consumed = 2;
        p = 2;
    }
    if (m->mod == 0) {
        if (m->rm == 5 && !addr32) { m->rip_rel = 1; m->disp_size = 4; }      /* RIP+disp32 */
        else if (m->has_sib && m->sib_base == 5 && !addr32) m->disp_size = 4;  /* [sib+disp32] */
        else if (addr32 && m->rm == 5) m->disp_size = 4;                       /* [ebp+disp32] в a32 */
    } else if (m->mod == 1) m->disp_size = 1;
    else if (m->mod == 2) m->disp_size = 4;

    if (m->disp_size) {
        if (avail < p + m->disp_size) return -1;
        p += m->disp_size;
    }
    m->consumed = p;
    return 0;
}

static int64_t read_disp(const uint8_t *c, int size) {
    if (size == 1) return (int8_t)c[0];
    if (size == 4) return (int32_t)(c[0] | (c[1] << 8) | (c[2] << 16) | ((uint32_t)c[3] << 24));
    return 0;
}

/* раскладка операндов: reg→ x86-номер (0..15 с учётом REX) */
static int ext(int base3, int rex_bit) { return base3 + (rex_bit << 3); }

static void set_reg(x86_op_t *o, int reg, int size) {
    o->present = 1; o->type = 1; o->reg = reg; o->size = size;
    o->base = -1; o->index = -1; o->scale = 1;
}

static void fill_mem(x86_op_t *o, const modrm_t *m, int rex_b, int rex_x,
                     int64_t disp, int rip_off, uint64_t rip, int size) {
    o->present = 1; o->type = 2; o->size = size;
    o->index = -1; o->scale = 1;
    if (m->rip_rel) {
        o->base = -2; /* RIP-relative */
        o->disp = rip + (uint64_t)rip_off + disp;  /* абсолютный адрес */
        return;
    }
    if (m->has_sib) {
        if (m->mod == 0 && m->sib_base == 5) o->base = -1;   /* [disp32+index] */
        else o->base = ext(m->sib_base, rex_b);
        if (m->sib_index != 4) { o->index = ext(m->sib_index, rex_x); o->scale = m->sib_scale; }
        o->disp = disp;
    } else {
        o->base = ext(m->rm, rex_b);
        o->disp = disp;
    }
    if (m->mod == 0 && !m->has_sib && m->rm == 5 && !rex_b) { /* покрыто rip_rel выше */ }
}

int x86_decode(const uint8_t *code, int len, uint64_t rip, x86_insn_t *out) {
    memset(out, 0, sizeof(*out));
    out->cc = XCC_NONE;
    out->dst.base = -1; out->dst.index = -1;
    out->src.base = -1; out->src.index = -1;
    out->src2.base = -1; out->src2.index = -1;
    if (len <= 0) return -1;

    int i = 0;
    int rex_w = 0, rex_r = 0, rex_x = 0, rex_b = 0, rex = 0;
    int op66 = 0, addr32 = 0, rep = 0, lock = 0;

    /* префиксы */
    for (;;) {
        if (i >= len) return -1;
        uint8_t p = code[i];
        if (p == 0x66) { op66 = 1; i++; }
        else if (p == 0x67) { addr32 = 1; i++; }
        else if (p == 0xF0) { lock = 1; i++; }
        else if (p == 0xF2) { rep = 2; i++; }
        else if (p == 0xF3) { rep = 1; i++; }
        else if (p >= 0x40 && p <= 0x4F) { rex = 1; rex_w = (p >> 3) & 1; rex_r = (p >> 2) & 1; rex_x = (p >> 1) & 1; rex_b = p & 1; i++; }
        else if (p == 0x26 || p == 0x2E || p == 0x36 || p == 0x3E ||
                 p == 0x64 || p == 0x65) { i++; }  /* сегментные префиксы (cs-nop и т.п.) — игнорируем */
        else break;
    }

    int opsize = rex_w ? 8 : (op66 ? 2 : 4);   /* в long mode по умолчанию 32 (расширяется) */
    int start = i;
    if (i >= len) return -1;
    uint8_t op = code[i++];

    /* двухбайтовые 0F */
    int two = 0, op2 = 0;
    if (op == 0x0F) {
        if (i >= len) return -1;
        two = 1; op2 = code[i++];
    }

    out->lock = lock;
    out->rep = rep;

    /* ——— вспомогательные: ModRM-инструкции ——— */
    #define DECODE_MODRM() \
        modrm_t m; \
        if (parse_modrm(code + i, len - i, addr32, &m) != 0) return -1; \
        int mrm_consumed = m.consumed;

    int msize = opsize;   /* размер mem/регистра-операнда */

    if (!two) {
        /* ============ однобайтовые опкоды ============ */
        switch (op) {
        case 0x90: /* NOP / xchg rax,rax */
            if (rex_b) { /* xchg r8,rax */ out->iclass = XICLASS_UNSUPPORTED; out->len = i; out->valid = 1; out->unsupported_reason = 90; return 0; }
            out->iclass = XICLASS_NOP; out->len = i; out->valid = 1; return 0;

        case 0x68: /* push imm32 */
            if (need(code, len, i) < 4) return -1;
            out->iclass = XICLASS_PUSH; out->has_imm = 1;
            out->imm = (int32_t)(code[i] | (code[i+1] << 8) | (code[i+2] << 16) | ((uint32_t)code[i+3] << 24));
            i += 4; out->len = i; out->valid = 1; return 0;
        case 0x6A: /* push imm8 */
            if (need(code, len, i) < 1) return -1;
            out->iclass = XICLASS_PUSH; out->has_imm = 1; out->imm = (int8_t)code[i];
            i += 1; out->len = i; out->valid = 1; return 0;

        default:
            break;
        }
        if (op >= 0x50 && op <= 0x57) {         /* push r64 */
            out->iclass = XICLASS_PUSH;
            set_reg(&out->dst, ext(op - 0x50, rex_b), 8);
            out->len = i; out->valid = 1; return 0;
        }
        if (op >= 0x58 && op <= 0x5F) {         /* pop r64 */
            out->iclass = XICLASS_POP;
            set_reg(&out->dst, ext(op - 0x58, rex_b), 8);
            out->len = i; out->valid = 1; return 0;
        }
        if (op >= 0x70 && op <= 0x7F) {         /* jcc rel8 */
            if (need(code, len, i) < 1) return -1;
            out->iclass = XICLASS_JCC; out->cc = op & 0xF;
            out->target = rip + (uint64_t)(i + 1) + (int8_t)code[i];
            out->rel = 1; i += 1; out->len = i; out->valid = 1; return 0;
        }
        if (op == 0xEB) {                       /* jmp rel8 */
            if (need(code, len, i) < 1) return -1;
            out->iclass = XICLASS_JMP;
            out->target = rip + (uint64_t)(i + 1) + (int8_t)code[i];
            out->rel = 1; i += 1; out->len = i; out->valid = 1; return 0;
        }
        if (op == 0xE9) {                       /* jmp rel32 */
            if (need(code, len, i) < 4) return -1;
            out->iclass = XICLASS_JMP;
            out->target = rip + (uint64_t)(i + 4) + (int32_t)(code[i] | (code[i+1] << 8) | (code[i+2] << 16) | ((uint32_t)code[i+3] << 24));
            out->rel = 1; i += 4; out->len = i; out->valid = 1; return 0;
        }
        if (op == 0xE8) {                       /* call rel32 */
            if (need(code, len, i) < 4) return -1;
            out->iclass = XICLASS_CALL;
            out->target = rip + (uint64_t)(i + 4) + (int32_t)(code[i] | (code[i+1] << 8) | (code[i+2] << 16) | ((uint32_t)code[i+3] << 24));
            out->rel = 1; i += 4; out->len = i; out->valid = 1; return 0;
        }
        if (op == 0xC3) { out->iclass = XICLASS_RET; out->len = i; out->valid = 1; return 0; }
        if (op == 0xC2) { /* ret imm16 — неподдерживаемо (редко) */
            if (need(code, len, i) < 2) return -1;
            out->iclass = XICLASS_UNSUPPORTED; out->unsupported_reason = 0xC2;
            i += 2; out->len = i; out->valid = 1; return 0;
        }
        if (op == 0xC9) { out->iclass = XICLASS_LEAVE; out->len = i; out->valid = 1; return 0; }
        if (op == 0xCC) { out->iclass = XICLASS_INT3; out->len = i; out->valid = 1; return 0; }
        if (op == 0xCD) {                       /* int imm8 → ворота хуков */
            if (need(code, len, i) < 1) return -1;
            out->iclass = XICLASS_INT; out->imm = code[i];
            i += 1; out->len = i; out->valid = 1; return 0;
        }
        if (op == 0xF4) { out->iclass = XICLASS_UD; out->len = i; out->valid = 1; return 0; }
        if (op == 0x98) { out->iclass = XICLASS_MOVSX; out->opsize = opsize; /* cdqe: eax→rax */
            set_reg(&out->dst, 0, opsize); set_reg(&out->src, 0, 4);
            out->aluop = 100; /* маркер: cdqe/cwde */
            out->len = i; out->valid = 1; return 0; }
        if (op == 0x99) { out->iclass = XICLASS_CDQ; out->opsize = opsize;
            out->len = i; out->valid = 1; return 0; }

        if (op == 0xB0 || op == 0xB1 || op == 0xB2 || op == 0xB3 ||
            op == 0xB4 || op == 0xB5 || op == 0xB6 || op == 0xB7) { /* mov r8, imm8 */
            if (need(code, len, i) < 1) return -1;
            out->iclass = XICLASS_MOV;
            set_reg(&out->dst, ext(op - 0xB0, rex_b), 1);
            out->has_imm = 1; out->imm = code[i];
            out->opsize = 1;
            i += 1; out->len = i; out->valid = 1; return 0;
        }
        if (op >= 0xB8 && op <= 0xBF) {         /* mov r, imm32/imm64 */
            int sz = rex_w ? 8 : (op66 ? 2 : 4);
            if (need(code, len, i) < sz) return -1;
            out->iclass = XICLASS_MOV;
            set_reg(&out->dst, ext(op - 0xB8, rex_b), sz);
            out->has_imm = 1;
            if (sz == 8) {
                uint64_t v = 0;
                for (int k = 0; k < 8; k++) v |= (uint64_t)code[i + k] << (8 * k);
                out->imm = (int64_t)v;
            } else if (sz == 4) out->imm = (int32_t)(code[i] | (code[i+1] << 8) | (code[i+2] << 16) | ((uint32_t)code[i+3] << 24));
            else out->imm = (uint16_t)(code[i] | (code[i+1] << 8));
            out->opsize = sz;
            i += sz; out->len = i; out->valid = 1; return 0;
        }

        /* группы с ModRM */
        switch (op) {
        case 0x80: case 0x81: case 0x82: case 0x83: {  /* ALU rm, imm */
            DECODE_MODRM();
            int sz = (op == 0x80 || op == 0x82) ? 1 : opsize;
            int isz = (op == 0x83) ? 1 : (op == 0x81 ? (op66 ? 2 : 4) : 1);
            if (need(code, len, i + mrm_consumed) < isz) return -1;
            out->iclass = XICLASS_ALU;
            out->aluop = m.reg;
            out->opsize = sz;
            /* dst = rm */
            if (m.mod == 3) set_reg(&out->dst, ext(m.rm, rex_b), sz);
            else {
                int64_t d = m.disp_size ? read_disp(code + i + mrm_consumed - m.disp_size, m.disp_size) : 0;
                fill_mem(&out->dst, &m, rex_b, rex_x, d, (i + mrm_consumed) - start, rip + (i + mrm_consumed), sz);
            }
            out->has_imm = 1;
            out->imm = isz == 1 ? (int8_t)code[i + mrm_consumed]
                    : isz == 2 ? (int16_t)(code[i+mrm_consumed] | (code[i+mrm_consumed+1] << 8))
                               : (int32_t)(code[i+mrm_consumed] | (code[i+mrm_consumed+1] << 8) | (code[i+mrm_consumed+2] << 16) | ((uint32_t)code[i+mrm_consumed+3] << 24));
            i += mrm_consumed + isz;
            out->len = i; out->valid = 1; return 0;
        }
        case 0x84: case 0x85: {                 /* TEST rm, r */
            DECODE_MODRM();
            int sz = (op == 0x84) ? 1 : opsize;
            out->iclass = XICLASS_TEST; out->opsize = sz;
            if (m.mod == 3) set_reg(&out->dst, ext(m.rm, rex_b), sz);
            else {
                int64_t d = m.disp_size ? read_disp(code + i + mrm_consumed - m.disp_size, m.disp_size) : 0;
                fill_mem(&out->dst, &m, rex_b, rex_x, d, i + mrm_consumed, rip + (i + mrm_consumed), sz);
            }
            set_reg(&out->src, ext(m.reg, rex_r), sz);
            i += mrm_consumed; out->len = i; out->valid = 1; return 0;
        }
        case 0x63: {                            /* MOVSXD r64, r/m32 */
            DECODE_MODRM();
            int sz = rex_w ? 8 : 4;
            out->iclass = XICLASS_MOVSXD; out->opsize = sz;
            set_reg(&out->dst, ext(m.reg, rex_r), sz);
            if (m.mod == 3) set_reg(&out->src, ext(m.rm, rex_b), 4);
            else {
                int64_t d = m.disp_size ? read_disp(code + i + mrm_consumed - m.disp_size, m.disp_size) : 0;
                fill_mem(&out->src, &m, rex_b, rex_x, d, i + mrm_consumed, rip + (i + mrm_consumed), 4);
            }
            i += mrm_consumed; out->len = i; out->valid = 1; return 0;
        }
        case 0x69: case 0x6B: {                 /* IMUL r, rm, imm */
            DECODE_MODRM();
            int sz = opsize;
            int isz = (op == 0x6B) ? 1 : (op66 ? 2 : 4);
            if (need(code, len, i + mrm_consumed) < isz) return -1;
            out->iclass = XICLASS_IMUL3; out->opsize = sz;
            set_reg(&out->dst, ext(m.reg, rex_r), sz);
            if (m.mod == 3) set_reg(&out->src, ext(m.rm, rex_b), sz);
            else {
                int64_t d = m.disp_size ? read_disp(code + i + mrm_consumed - m.disp_size, m.disp_size) : 0;
                fill_mem(&out->src, &m, rex_b, rex_x, d, i + mrm_consumed, rip + (i + mrm_consumed), sz);
            }
            out->has_imm = 1;
            out->imm = isz == 1 ? (int8_t)code[i + mrm_consumed]
                    : isz == 2 ? (int16_t)(code[i+mrm_consumed] | (code[i+mrm_consumed+1] << 8))
                               : (int32_t)(code[i+mrm_consumed] | (code[i+mrm_consumed+1] << 8) | (code[i+mrm_consumed+2] << 16) | ((uint32_t)code[i+mrm_consumed+3] << 24));
            i += mrm_consumed + isz;
            out->len = i; out->valid = 1; return 0;
        }
        case 0x86: case 0x87: {                 /* XCHG — редко → unsupported */
            DECODE_MODRM();
            i += mrm_consumed;
            out->iclass = XICLASS_UNSUPPORTED; out->unsupported_reason = op;
            out->len = i; out->valid = 1; return 0;
        }
        case 0x88: case 0x89: case 0x8A: case 0x8B: { /* MOV */
            DECODE_MODRM();
            int sz = (op == 0x88 || op == 0x8A) ? 1 : opsize;
            out->iclass = XICLASS_MOV; out->opsize = sz;
            int to_reg = (op == 0x8A || op == 0x8B);   /* 8A/8B: dst=reg */
            if (m.mod == 3) {
                if (to_reg) { set_reg(&out->dst, ext(m.reg, rex_r), sz); set_reg(&out->src, ext(m.rm, rex_b), sz); }
                else        { set_reg(&out->dst, ext(m.rm, rex_b), sz); set_reg(&out->src, ext(m.reg, rex_r), sz); }
            } else {
                int64_t d = m.disp_size ? read_disp(code + i + mrm_consumed - m.disp_size, m.disp_size) : 0;
                x86_op_t memop;
                fill_mem(&memop, &m, rex_b, rex_x, d, i + mrm_consumed, rip + (i + mrm_consumed), sz);
                if (to_reg) { set_reg(&out->dst, ext(m.reg, rex_r), sz); out->src = memop; }
                else { out->dst = memop; set_reg(&out->src, ext(m.reg, rex_r), sz); }
            }
            i += mrm_consumed; out->len = i; out->valid = 1; return 0;
        }
        case 0x8D: {                            /* LEA */
            DECODE_MODRM();
            if (m.mod == 3) return -1;
            out->iclass = XICLASS_LEA; out->opsize = opsize;
            set_reg(&out->dst, ext(m.reg, rex_r), opsize);
            int64_t d = m.disp_size ? read_disp(code + i + mrm_consumed - m.disp_size, m.disp_size) : 0;
            fill_mem(&out->src, &m, rex_b, rex_x, d, i + mrm_consumed, rip + (i + mrm_consumed), opsize);
            i += mrm_consumed; out->len = i; out->valid = 1; return 0;
        }
        case 0x8F: {                            /* POP rm */
            DECODE_MODRM();
            out->iclass = XICLASS_POP; out->opsize = 8;
            if (m.mod == 3) set_reg(&out->dst, ext(m.rm, rex_b), 8);
            else {
                int64_t d = m.disp_size ? read_disp(code + i + mrm_consumed - m.disp_size, m.disp_size) : 0;
                fill_mem(&out->dst, &m, rex_b, rex_x, d, i + mrm_consumed, rip + (i + mrm_consumed), 8);
            }
            i += mrm_consumed; out->len = i; out->valid = 1; return 0;
        }
        case 0xC0: case 0xC1: case 0xD0: case 0xD1: case 0xD2: case 0xD3: {
            DECODE_MODRM();
            int sz = (op == 0xC0 || op == 0xD0 || op == 0xD2) ? 1 : opsize;
            out->iclass = XICLASS_SHIFT; out->shiftop = m.reg; out->opsize = sz;
            if (m.mod == 3) set_reg(&out->dst, ext(m.rm, rex_b), sz);
            else {
                int64_t d = m.disp_size ? read_disp(code + i + mrm_consumed - m.disp_size, m.disp_size) : 0;
                fill_mem(&out->dst, &m, rex_b, rex_x, d, i + mrm_consumed, rip + (i + mrm_consumed), sz);
            }
            if (op == 0xC0 || op == 0xC1) {
                if (need(code, len, i + mrm_consumed) < 1) return -1;
                out->has_imm = 1; out->imm = code[i + mrm_consumed];
                i += mrm_consumed + 1;
            } else if (op == 0xD2 || op == 0xD3) {
                set_reg(&out->src, 1, 1);  /* CL */
                i += mrm_consumed;
            } else { out->has_imm = 1; out->imm = 1; i += mrm_consumed; }
            out->len = i; out->valid = 1; return 0;
        }
        case 0xC6: case 0xC7: {                 /* MOV rm, imm */
            DECODE_MODRM();
            int sz = (op == 0xC6) ? 1 : opsize;
            int isz = (op == 0xC6) ? 1 : (op66 ? 2 : 4);
            if (need(code, len, i + mrm_consumed) < isz) return -1;
            out->iclass = XICLASS_MOV; out->opsize = sz;
            if (m.mod == 3) set_reg(&out->dst, ext(m.rm, rex_b), sz);
            else {
                int64_t d = m.disp_size ? read_disp(code + i + mrm_consumed - m.disp_size, m.disp_size) : 0;
                fill_mem(&out->dst, &m, rex_b, rex_x, d, i + mrm_consumed, rip + (i + mrm_consumed), sz);
            }
            out->has_imm = 1;
            out->imm = isz == 1 ? (int8_t)code[i + mrm_consumed]
                    : isz == 2 ? (int16_t)(code[i+mrm_consumed] | (code[i+mrm_consumed+1] << 8))
                               : (int32_t)(code[i+mrm_consumed] | (code[i+mrm_consumed+1] << 8) | (code[i+mrm_consumed+2] << 16) | ((uint32_t)code[i+mrm_consumed+3] << 24));
            i += mrm_consumed + isz;
            out->len = i; out->valid = 1; return 0;
        }
        case 0xF6: case 0xF7: {                 /* TEST/NOT/NEG/MUL/IMUL/DIV rm */
            DECODE_MODRM();
            int sz = (op == 0xF6) ? 1 : opsize;
            int sub = m.reg;
            if (sub == 0 || sub == 1) {         /* TEST rm, imm */
                int isz = (op == 0xF6) ? 1 : (op66 ? 2 : 4);
                if (need(code, len, i + mrm_consumed) < isz) return -1;
                out->iclass = XICLASS_TEST; out->opsize = sz;
                if (m.mod == 3) set_reg(&out->dst, ext(m.rm, rex_b), sz);
                else {
                    int64_t d = m.disp_size ? read_disp(code + i + mrm_consumed - m.disp_size, m.disp_size) : 0;
                    fill_mem(&out->dst, &m, rex_b, rex_x, d, i + mrm_consumed, rip + (i + mrm_consumed), sz);
                }
                out->has_imm = 1;
                out->imm = isz == 1 ? (int8_t)code[i + mrm_consumed]
                        : isz == 2 ? (int16_t)(code[i+mrm_consumed] | (code[i+mrm_consumed+1] << 8))
                                   : (int32_t)(code[i+mrm_consumed] | (code[i+mrm_consumed+1] << 8) | (code[i+mrm_consumed+2] << 16) | ((uint32_t)code[i+mrm_consumed+3] << 24));
                i += mrm_consumed + isz;
                out->len = i; out->valid = 1; return 0;
            }
            if (sub == 2 || sub == 3) {         /* NOT / NEG */
                out->iclass = (sub == 2) ? XICLASS_NOT : XICLASS_NEG; out->opsize = sz;
                if (m.mod == 3) set_reg(&out->dst, ext(m.rm, rex_b), sz);
                else {
                    int64_t d = m.disp_size ? read_disp(code + i + mrm_consumed - m.disp_size, m.disp_size) : 0;
                    fill_mem(&out->dst, &m, rex_b, rex_x, d, i + mrm_consumed, rip + (i + mrm_consumed), sz);
                }
                i += mrm_consumed; out->len = i; out->valid = 1; return 0;
            }
            if (sub == 4 || sub == 5) {          /* MUL/IMUL rm → rdx:rax (однооперандный) */
                out->iclass = XICLASS_IMUL1; out->opsize = sz;
                out->aluop = (sub == 5);         /* 1=signed */
                if (m.mod == 3) set_reg(&out->dst, ext(m.rm, rex_b), sz);
                else {
                    int64_t d = m.disp_size ? read_disp(code + i + mrm_consumed - m.disp_size, m.disp_size) : 0;
                    fill_mem(&out->dst, &m, rex_b, rex_x, d, i + mrm_consumed, rip + (i + mrm_consumed), sz);
                }
                i += mrm_consumed; out->len = i; out->valid = 1; return 0;
            }
            if ((sub == 6 || sub == 7) && sz == 4) {  /* DIV/IDIV rm32 → rax/rdx */
                out->iclass = XICLASS_DIV; out->opsize = 4;
                out->aluop = (sub == 7);        /* 1=signed */
                if (m.mod == 3) set_reg(&out->dst, ext(m.rm, rex_b), 4);
                else {
                    int64_t d = m.disp_size ? read_disp(code + i + mrm_consumed - m.disp_size, m.disp_size) : 0;
                    fill_mem(&out->dst, &m, rex_b, rex_x, d, i + mrm_consumed, rip + (i + mrm_consumed), 4);
                }
                i += mrm_consumed; out->len = i; out->valid = 1; return 0;
            }
            out->iclass = XICLASS_UNSUPPORTED; out->unsupported_reason = 0xF70 + sub;
            i += mrm_consumed; out->len = i; out->valid = 1; return 0;
        }
        case 0xFE: case 0xFF: {
            DECODE_MODRM();
            int sub = m.reg;
            if (sub == 0 || sub == 1) {          /* INC/DEC rm (FE только byte) */
                int sz = (op == 0xFE) ? 1 : opsize;
                out->iclass = sub == 0 ? XICLASS_INC : XICLASS_DEC; out->opsize = sz;
                if (m.mod == 3) set_reg(&out->dst, ext(m.rm, rex_b), sz);
                else {
                    int64_t d = m.disp_size ? read_disp(code + i + mrm_consumed - m.disp_size, m.disp_size) : 0;
                    fill_mem(&out->dst, &m, rex_b, rex_x, d, i + mrm_consumed, rip + (i + mrm_consumed), sz);
                }
                i += mrm_consumed; out->len = i; out->valid = 1; return 0;
            }
            if (op == 0xFF && (sub == 2 || sub == 3)) { /* CALL/JMP rm */
                out->iclass = (sub == 2) ? XICLASS_CALL : XICLASS_JMP;
                out->opsize = 8;
                if (m.mod == 3) set_reg(&out->dst, ext(m.rm, rex_b), 8);
                else {
                    int64_t d = m.disp_size ? read_disp(code + i + mrm_consumed - m.disp_size, m.disp_size) : 0;
                    fill_mem(&out->dst, &m, rex_b, rex_x, d, i + mrm_consumed, rip + (i + mrm_consumed), 8);
                }
                i += mrm_consumed; out->len = i; out->valid = 1; return 0;
            }
            if (op == 0xFF && sub == 6) {        /* PUSH rm */
                out->iclass = XICLASS_PUSH; out->opsize = 8;
                if (m.mod == 3) set_reg(&out->dst, ext(m.rm, rex_b), 8);
                else {
                    int64_t d = m.disp_size ? read_disp(code + i + mrm_consumed - m.disp_size, m.disp_size) : 0;
                    fill_mem(&out->dst, &m, rex_b, rex_x, d, i + mrm_consumed, rip + (i + mrm_consumed), 8);
                }
                i += mrm_consumed; out->len = i; out->valid = 1; return 0;
            }
            out->iclass = XICLASS_UNSUPPORTED; out->unsupported_reason = op * 16 + sub;
            i += mrm_consumed; out->len = i; out->valid = 1; return 0;
        }
        case 0xA8: case 0xA9: {                  /* TEST al/eax, imm */
            int isz = (op == 0xA8) ? 1 : (op66 ? 2 : 4);
            if (need(code, len, i) < isz) return -1;
            out->iclass = XICLASS_TEST; out->opsize = isz;
            set_reg(&out->dst, 0, isz);   /* al/eax/rax */
            out->has_imm = 1;
            out->imm = isz == 1 ? (int8_t)code[i]
                    : isz == 2 ? (int16_t)(code[i] | (code[i+1] << 8))
                               : (int32_t)(code[i] | (code[i+1] << 8) | (code[i+2] << 16) | ((uint32_t)code[i+3] << 24));
            i += isz; out->len = i; out->valid = 1; return 0;
        }
        case 0xA0: case 0xA1: case 0xA2: case 0xA3: { /* mov al/eax, [moffs] — редко → unsupported */
            int isz = (op == 0xA0 || op == 0xA2) ? 1 : (rex_w ? 8 : 4);
            if (need(code, len, i) < (addr32 ? 4 : 8)) return -1;
            i += addr32 ? 4 : 8;
            out->iclass = XICLASS_UNSUPPORTED; out->unsupported_reason = op;
            out->len = i; out->valid = 1; return 0;
        }
        case 0x00: case 0x01: case 0x02: case 0x03:   /* ALU r/m,r | r,r/m (часто в коде) */
        case 0x04: case 0x05:
        case 0x08: case 0x09: case 0x0A: case 0x0B: case 0x0C: case 0x0D:
        case 0x10: case 0x11: case 0x12: case 0x13: case 0x14: case 0x15:  /* ADC */
        case 0x18: case 0x19: case 0x1A: case 0x1B: case 0x1C: case 0x1D:  /* SBB */
        case 0x20: case 0x21: case 0x22: case 0x23: case 0x24: case 0x25:  /* AND */
        case 0x28: case 0x29: case 0x2A: case 0x2B: case 0x2C: case 0x2D:  /* SUB */
        case 0x30: case 0x31: case 0x32: case 0x33: case 0x34: case 0x35:  /* XOR */
        case 0x38: case 0x39: case 0x3A: case 0x3B: case 0x3C: case 0x3D:  /* CMP */
        {
            int alu = (op >> 3) & 7;
            int dir = op & 2;                    /* 0: rm←rm op r (dst=rm), 1: r←r op rm */
            int acc_form = (op & 4) != 0;         /* al/eax, imm */
            int sz = (op & 1) ? opsize : 1;
            out->iclass = XICLASS_ALU; out->aluop = alu; out->opsize = sz;
            if (acc_form) {
                set_reg(&out->dst, 0, sz);
                int isz = (sz == 1) ? 1 : (op66 ? 2 : 4);
                if (need(code, len, i) < isz) return -1;
                out->has_imm = 1;
                out->imm = isz == 1 ? (int8_t)code[i]
                        : isz == 2 ? (int16_t)(code[i] | (code[i+1] << 8))
                                   : (int32_t)(code[i] | (code[i+1] << 8) | (code[i+2] << 16) | ((uint32_t)code[i+3] << 24));
                i += isz; out->len = i; out->valid = 1; return 0;
            }
            DECODE_MODRM();
            if (m.mod == 3) {
                if (dir) { set_reg(&out->dst, ext(m.reg, rex_r), sz); set_reg(&out->src, ext(m.rm, rex_b), sz); }
                else     { set_reg(&out->dst, ext(m.rm, rex_b), sz); set_reg(&out->src, ext(m.reg, rex_r), sz); }
            } else {
                int64_t d = m.disp_size ? read_disp(code + i + mrm_consumed - m.disp_size, m.disp_size) : 0;
                x86_op_t memop;
                fill_mem(&memop, &m, rex_b, rex_x, d, i + mrm_consumed, rip + (i + mrm_consumed), sz);
                if (dir) { set_reg(&out->dst, ext(m.reg, rex_r), sz); out->src = memop; }
                else     { out->dst = memop; set_reg(&out->src, ext(m.reg, rex_r), sz); }
            }
            i += mrm_consumed; out->len = i; out->valid = 1; return 0;
        }
        default: break;
        }

        /* непокрытый однобайтовый */
        out->iclass = XICLASS_UNSUPPORTED; out->unsupported_reason = op;
        out->len = i; out->valid = 1; return 0;
    }

    /* ============ 0F двухбайтовые ============ */
    switch (op2) {
    case 0x05: out->iclass = XICLASS_SYSCALL; out->len = i; out->valid = 1; return 0;
    case 0x0B: out->iclass = XICLASS_UD; out->len = i; out->valid = 1; return 0;
    case 0x1E: { /* ENDBR64 = F3 0F 1E FA → NOP (gcc -fcf-protection) */
        if (rep == 1 && need(code, len, i) >= 1 && code[i] == 0xFA) {
            i += 1; out->iclass = XICLASS_NOP; out->len = i; out->valid = 1; return 0;
        }
        out->iclass = XICLASS_UNSUPPORTED; out->unsupported_reason = 0x1E;
        out->len = i; out->valid = 1; return 0;
    }
    case 0x1F: { /* multi-byte NOP rm */
        DECODE_MODRM();
        i += mrm_consumed;
        out->iclass = XICLASS_NOP; out->len = i; out->valid = 1; return 0;
    }
    default: break;
    }
    if (op2 >= 0x80 && op2 <= 0x8F) {           /* jcc rel32 */
        if (need(code, len, i) < 4) return -1;
        out->iclass = XICLASS_JCC; out->cc = op2 & 0xF;
        out->target = rip + (uint64_t)(i + 4) + (int32_t)(code[i] | (code[i+1] << 8) | (code[i+2] << 16) | ((uint32_t)code[i+3] << 24));
        out->rel = 1; i += 4; out->len = i; out->valid = 1; return 0;
    }
    if (op2 >= 0x40 && op2 <= 0x4F) {           /* cmovcc */
        DECODE_MODRM();
        int sz = opsize;
        out->iclass = XICLASS_CMOVCC; out->cc = op2 & 0xF; out->opsize = sz;
        set_reg(&out->dst, ext(m.reg, rex_r), sz);
        if (m.mod == 3) set_reg(&out->src, ext(m.rm, rex_b), sz);
        else {
            int64_t d = m.disp_size ? read_disp(code + i + mrm_consumed - m.disp_size, m.disp_size) : 0;
            fill_mem(&out->src, &m, rex_b, rex_x, d, i + mrm_consumed, rip + (i + mrm_consumed), sz);
        }
        i += mrm_consumed; out->len = i; out->valid = 1; return 0;
    }
    if (op2 >= 0x90 && op2 <= 0x9F) {           /* setcc rm8 */
        DECODE_MODRM();
        out->iclass = XICLASS_SETCC; out->cc = op2 & 0xF; out->opsize = 1;
        if (m.mod == 3) set_reg(&out->dst, ext(m.rm, rex_b), 1);
        else {
            int64_t d = m.disp_size ? read_disp(code + i + mrm_consumed - m.disp_size, m.disp_size) : 0;
            fill_mem(&out->dst, &m, rex_b, rex_x, d, i + mrm_consumed, rip + (i + mrm_consumed), 1);
        }
        i += mrm_consumed; out->len = i; out->valid = 1; return 0;
    }
    switch (op2) {
    case 0xAF: {                                /* imul r, rm */
        DECODE_MODRM();
        int sz = opsize;
        out->iclass = XICLASS_IMUL; out->opsize = sz;
        set_reg(&out->dst, ext(m.reg, rex_r), sz);
        if (m.mod == 3) set_reg(&out->src, ext(m.rm, rex_b), sz);
        else {
            int64_t d = m.disp_size ? read_disp(code + i + mrm_consumed - m.disp_size, m.disp_size) : 0;
            fill_mem(&out->src, &m, rex_b, rex_x, d, i + mrm_consumed, rip + (i + mrm_consumed), sz);
        }
        i += mrm_consumed; out->len = i; out->valid = 1; return 0;
    }
    case 0xB6: case 0xB7: case 0xBE: case 0xBF: { /* movzx/movsx r, rm8/rm16 */
        DECODE_MODRM();
        int ssz = (op2 == 0xB6 || op2 == 0xBE) ? 1 : 2;
        int dsz = opsize;
        out->iclass = (op2 == 0xB6 || op2 == 0xB7) ? XICLASS_MOVZX : XICLASS_MOVSX;
        out->opsize = dsz;
        out->aluop = ssz;                        /* исходный размер */
        set_reg(&out->dst, ext(m.reg, rex_r), dsz);
        if (m.mod == 3) set_reg(&out->src, ext(m.rm, rex_b), ssz);
        else {
            int64_t d = m.disp_size ? read_disp(code + i + mrm_consumed - m.disp_size, m.disp_size) : 0;
            fill_mem(&out->src, &m, rex_b, rex_x, d, i + mrm_consumed, rip + (i + mrm_consumed), ssz);
        }
        i += mrm_consumed; out->len = i; out->valid = 1; return 0;
    }
    case 0xA3: case 0xAB: case 0xA9: case 0xB3: case 0xBB: case 0xBA: { /* bt/bts/btr/btc */
        DECODE_MODRM(); i += mrm_consumed;
        out->iclass = XICLASS_UNSUPPORTED; out->unsupported_reason = 0x0FA3;
        out->len = i; out->valid = 1; return 0;
    }
    default:
        out->iclass = XICLASS_UNSUPPORTED; out->unsupported_reason = 0x0F00 | op2;
        out->len = i; out->valid = 1; return 0;
    }
    #undef DECODE_MODRM
}

const char *x86_class_name(int iclass) {
    switch (iclass) {
        case XICLASS_MOV: return "mov";
        case XICLASS_MOVZX: return "movzx";
        case XICLASS_MOVSX: return "movsx";
        case XICLASS_LEA: return "lea";
        case XICLASS_PUSH: return "push";
        case XICLASS_POP: return "pop";
        case XICLASS_ALU: return "alu";
        case XICLASS_TEST: return "test";
        case XICLASS_IMUL: return "imul";
        case XICLASS_SHIFT: return "shift";
        case XICLASS_NOT: return "not";
        case XICLASS_NEG: return "neg";
        case XICLASS_INC: return "inc";
        case XICLASS_DEC: return "dec";
        case XICLASS_JMP: return "jmp";
        case XICLASS_JCC: return "jcc";
        case XICLASS_CALL: return "call";
        case XICLASS_RET: return "ret";
        case XICLASS_LEAVE: return "leave";
        case XICLASS_SETCC: return "setcc";
        case XICLASS_CMOVCC: return "cmovcc";
        case XICLASS_CDQ: return "cdq";
        case XICLASS_SYSCALL: return "syscall";
        case XICLASS_INT3: return "int3";
        case XICLASS_INT: return "int";
        case XICLASS_NOP: return "nop";
        case XICLASS_UD: return "ud";
        case XICLASS_MOVSXD: return "movsxd";
        case XICLASS_IMUL3: return "imul3";
        case XICLASS_DIV: return "div";
        case XICLASS_IMUL1: return "imul1";
        default: return "unsupported";
    }
}
