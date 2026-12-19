/* nx_arm64enc.h — кодировщик ARM64 (A64) для AOT-рекомпилятора NCX.
 * Все инструкции — бит-в-бит по ARM ARM (A64), без внешних зависимостей. */
#ifndef NX_ARM64ENC_H
#define NX_ARM64ENC_H

#include <stdint.h>
#include <stddef.h>

/* буфер машинного кода */
typedef struct {
    uint32_t *w;        /* код выравнен по 4 */
    int n, cap;
} a64_buf_t;

void a64_init(a64_buf_t *b);
void a64_free(a64_buf_t *b);
void a64_emit(a64_buf_t *b, uint32_t insn);
int  a64_off(a64_buf_t *b);            /* смещение в байтах */
void a64_patch(a64_buf_t *b, int byte_off, uint32_t insn);

/* ——— фундаментальные энкодеры ——— */
uint32_t a64_movz(int sf, int rd, uint32_t imm16, int hw);
uint32_t a64_movk(int sf, int rd, uint32_t imm16, int hw);
uint32_t a64_movn(int sf, int rd, uint32_t imm16, int hw);
uint32_t a64_orr_reg(int sf, int rd, int rn, int rm);           /* MOV rd, rm */
uint32_t a64_add_imm(int sf, int rd, int rn, uint32_t imm12, int sh);
uint32_t a64_sub_imm(int sf, int rd, int rn, uint32_t imm12, int sh);
uint32_t a64_adds_imm(int sf, int rd, int rn, uint32_t imm12);  /* cmp rn, #imm = subs zr */
uint32_t a64_subs_imm(int sf, int rd, int rn, uint32_t imm12);
uint32_t a64_add_reg(int sf, int rd, int rn, int rm, int shift /*0 lsl,1 lsr,2 asr*/, int imm6);
uint32_t a64_sub_reg(int sf, int rd, int rn, int rm, int shift, int imm6);
uint32_t a64_subs_reg(int sf, int rd, int rn, int rm, int shift, int imm6); /* cmp=rd31 */
uint32_t a64_adds_reg(int sf, int rd, int rn, int rm, int shift, int imm6);
uint32_t a64_and_reg(int sf, int rd, int rn, int rm, int shift, int imm6);
uint32_t a64_orr_reg_shift(int sf, int rd, int rn, int rm, int shift, int imm6);
uint32_t a64_eor_reg(int sf, int rd, int rn, int rm, int shift, int imm6);
uint32_t a64_ands_reg(int sf, int rd, int rn, int rm, int shift, int imm6); /* tst=rd31 */
uint32_t a64_orn_reg(int sf, int rd, int rn, int rm);           /* mvn rd, rm */
uint32_t a64_csel(int sf, int rd, int rn, int rm, int cond);
uint32_t a64_csinc(int sf, int rd, int rn, int rm, int cond);
uint32_t a64_csinv(int sf, int rd, int rn, int rm, int cond);
uint32_t a64_csneg(int sf, int rd, int rn, int rm, int cond);
uint32_t a64_cset(int sf, int rd, int cond);                    /* csinc rd,zr,zr,inv(cond) */
uint32_t a64_b(int32_t imm26);
uint32_t a64_bl(int32_t imm26);
uint32_t a64_bcond(int cond, int32_t imm19);
uint32_t a64_cbz(int sf, int rt, int32_t imm19);
uint32_t a64_cbnz(int sf, int rt, int32_t imm19);
uint32_t a64_br(int rn);
uint32_t a64_blr(int rn);
uint32_t a64_ret(void);                                        /* ret x30 */
uint32_t a64_brk(uint32_t imm16);
uint32_t a64_nop(void);
uint32_t a64_madd(int sf, int rd, int rn, int rm, int ra);
uint32_t a64_mul(int sf, int rd, int rn, int rm);
uint32_t a64_smulh(int rd, int rn, int rm);
uint32_t a64_umulh(int rd, int rn, int rm);
uint32_t a64_smull(int rd, int rn, int rm);                    /* xd = wn*wm (знак) */
uint32_t a64_umull(int rd, int rn, int rm);
uint32_t a64_msub(int sf, int rd, int rn, int rm, int ra);     /* ra - rn*rm */
uint32_t a64_sdiv(int sf, int rd, int rn, int rm);
uint32_t a64_udiv(int sf, int rd, int rn, int rm);
uint32_t a64_lslv(int sf, int rd, int rn, int rm);
uint32_t a64_lsrv(int sf, int rd, int rn, int rm);
uint32_t a64_asrv(int sf, int rd, int rn, int rm);
uint32_t a64_rorv(int sf, int rd, int rn, int rm);
uint32_t a64_ubfm(int sf, int rd, int rn, int immr, int imms);
uint32_t a64_sbfm(int sf, int rd, int rn, int immr, int imms);
uint32_t a64_lsl_imm(int sf, int rd, int rn, int sh);           /* ubfm */
uint32_t a64_lsr_imm(int sf, int rd, int rn, int sh);
uint32_t a64_asr_imm(int sf, int rd, int rn, int sh);
uint32_t a64_uxtb(int rd, int rn);                              /* 32 */
uint32_t a64_uxth(int rd, int rn);
uint32_t a64_sxtb(int sf, int rd, int rn);
uint32_t a64_sxth(int sf, int rd, int rn);
uint32_t a64_sxtw(int rd, int rn);                              /* x = w */
/* память (безиндексный базовый, scaled/unscaled) */
uint32_t a64_str_imm(int sf, int rt, int rn, int byte_off);     /* сам выберёт форму (caller ловит флаг) */
uint32_t a64_ldr_imm(int sf, int rt, int rn, int byte_off);
uint32_t a64_ldrb_imm(int rt, int rn, int byte_off);
uint32_t a64_ldrh_imm(int rt, int rn, int byte_off);
uint32_t a64_ldrsb_imm(int sf, int rt, int rn, int byte_off);
uint32_t a64_ldrsh_imm(int sf, int rt, int rn, int byte_off);
uint32_t a64_ldrsw_imm(int rt, int rn, int byte_off);
uint32_t a64_strb_imm(int rt, int rn, int byte_off);
uint32_t a64_strh_imm(int rt, int rn, int byte_off);
/* индексная адресация: add tmp, base, index, lsl #scale (+disp через add_imm) */
uint32_t a64_add_lsl(int rd, int rn, int rm, int shift);        /* shift=0..3 log2 */
uint32_t a64_adr(int rd, int32_t byte_off);                     /* PC+off */

/* условные константы */
#define A64_CC_EQ 0
#define A64_CC_NE 1
#define A64_CC_CS 2   /* hs */
#define A64_CC_CC 3   /* lo */
#define A64_CC_MI 4
#define A64_CC_PL 5
#define A64_CC_VS 6
#define A64_CC_VC 7
#define A64_CC_HI 8
#define A64_CC_LS 9
#define A64_CC_GE 10
#define A64_CC_LT 11
#define A64_CC_GT 12
#define A64_CC_LE 13
#define A64_CC_AL 14

#endif
