/* nx_arm64enc.c — реализация кодировщика A64. */
#include "nx_arm64enc.h"
#include <stdlib.h>
#include <string.h>

void a64_init(a64_buf_t *b) { b->w = NULL; b->n = 0; b->cap = 0; }
void a64_free(a64_buf_t *b) { free(b->w); b->w = NULL; b->n = b->cap = 0; }
void a64_emit(a64_buf_t *b, uint32_t insn) {
    if (b->n >= b->cap) {
        int nc = b->cap ? b->cap * 2 : 64;
        uint32_t *nw = realloc(b->w, (size_t)nc * 4);
        if (!nw) return;
        b->w = nw; b->cap = nc;
    }
    b->w[b->n++] = insn;
}
int a64_off(a64_buf_t *b) { return b->n * 4; }
void a64_patch(a64_buf_t *b, int byte_off, uint32_t insn) {
    int idx = byte_off / 4;
    if (idx >= 0 && idx < b->n) b->w[idx] = insn;
}

#define RS 31  /* zr/sp */

uint32_t a64_movz(int sf, int rd, uint32_t imm16, int hw) {
    return (uint32_t)((sf ? 0xD2800000u : 0x52800000u) | ((hw & 3) << 21) |
                      ((imm16 & 0xFFFF) << 5) | (rd & 31));
}
uint32_t a64_movk(int sf, int rd, uint32_t imm16, int hw) {
    return (uint32_t)((sf ? 0xF2800000u : 0x72800000u) | ((hw & 3) << 21) |
                      ((imm16 & 0xFFFF) << 5) | (rd & 31));
}
uint32_t a64_movn(int sf, int rd, uint32_t imm16, int hw) {
    return (uint32_t)((sf ? 0x92800000u : 0x12800000u) | ((hw & 3) << 21) |
                      ((imm16 & 0xFFFF) << 5) | (rd & 31));
}
uint32_t a64_orr_reg(int sf, int rd, int rn, int rm) {
    /* ORR Rd, Rn, Rm (без хардкода Rn=ZR: 0x3E0 ломал rn!=31) */
    return (uint32_t)((sf ? 0xAA000000u : 0x2A000000u) | ((rm & 31) << 16) |
                      ((rn & 31) << 5) | (rd & 31));
}
static uint32_t addsub_imm(int sf, int op, int s, int rd, int rn, uint32_t imm12, int sh) {
    return (uint32_t)((sf << 31) | (op << 30) | (s << 29) | 0x11000000u |
                      ((sh & 1) << 22) | ((imm12 & 0xFFF) << 10) |
                      ((rn & 31) << 5) | (rd & 31));
}
uint32_t a64_add_imm(int sf, int rd, int rn, uint32_t imm12, int sh) { return addsub_imm(sf,0,0,rd,rn,imm12,sh); }
uint32_t a64_sub_imm(int sf, int rd, int rn, uint32_t imm12, int sh) { return addsub_imm(sf,1,0,rd,rn,imm12,sh); }
uint32_t a64_adds_imm(int sf, int rd, int rn, uint32_t imm12) { return addsub_imm(sf,0,1,rd,rn,imm12,0); }
uint32_t a64_subs_imm(int sf, int rd, int rn, uint32_t imm12) { return addsub_imm(sf,1,1,rd,rn,imm12,0); }

static uint32_t addsub_reg(int sf, int op, int s, int rd, int rn, int rm, int shift, int imm6) {
    return (uint32_t)((sf << 31) | (op << 30) | (s << 29) | 0x0B000000u |
                      ((shift & 3) << 22) | ((rm & 31) << 16) |
                      ((imm6 & 63) << 10) | ((rn & 31) << 5) | (rd & 31));
}
uint32_t a64_add_reg(int sf, int rd, int rn, int rm, int shift, int imm6) { return addsub_reg(sf,0,0,rd,rn,rm,shift,imm6); }
uint32_t a64_sub_reg(int sf, int rd, int rn, int rm, int shift, int imm6) { return addsub_reg(sf,1,0,rd,rn,rm,shift,imm6); }
uint32_t a64_subs_reg(int sf, int rd, int rn, int rm, int shift, int imm6) { return addsub_reg(sf,1,1,rd,rn,rm,shift,imm6); }
uint32_t a64_adds_reg(int sf, int rd, int rn, int rm, int shift, int imm6) { return addsub_reg(sf,0,1,rd,rn,rm,shift,imm6); }

static uint32_t logical_reg(int opc, int sf, int rd, int rn, int rm, int shift, int imm6) {
    /* opc: 00 and, 01 orr, 10 eor, 11 ands */
    return (uint32_t)((sf << 31) | (opc << 29) | 0x0A000000u |
                      ((shift & 3) << 22) | ((rm & 31) << 16) |
                      ((imm6 & 63) << 10) | ((rn & 31) << 5) | (rd & 31));
}
uint32_t a64_and_reg(int sf, int rd, int rn, int rm, int shift, int imm6)  { return logical_reg(0,sf,rd,rn,rm,shift,imm6); }
uint32_t a64_orr_reg_shift(int sf,int rd,int rn,int rm,int shift,int imm6){ return logical_reg(1,sf,rd,rn,rm,shift,imm6); }
uint32_t a64_eor_reg(int sf, int rd, int rn, int rm, int shift, int imm6)  { return logical_reg(2,sf,rd,rn,rm,shift,imm6); }
uint32_t a64_ands_reg(int sf, int rd, int rn, int rm, int shift, int imm6) { return logical_reg(3,sf,rd,rn,rm,shift,imm6); }
uint32_t a64_orn_reg(int sf, int rd, int rn, int rm) {
    /* orn: opc=01 + N(bit21)=1 */
    return (uint32_t)((sf << 31) | (1u << 29) | 0x0A000000u | (1u << 21) |
                      ((rm & 31) << 16) | ((rn & 31) << 5) | (rd & 31));
}

static uint32_t csel_op(int sf, int op, int rd, int rn, int rm, int cond) {
    /* op: 0 csel, 1 csinc, 2 csinv, 3 csneg */
    return (uint32_t)((sf << 31) | 0x1A800000u | (op << 10) |
                      ((rm & 31) << 16) | ((cond & 15) << 12) |
                      ((rn & 31) << 5) | (rd & 31));
}
uint32_t a64_csel(int sf,int rd,int rn,int rm,int cond){ return csel_op(sf,0,rd,rn,rm,cond); }
uint32_t a64_csinc(int sf,int rd,int rn,int rm,int cond){ return csel_op(sf,1,rd,rn,rm,cond); }
uint32_t a64_csinv(int sf,int rd,int rn,int rm,int cond){ return csel_op(sf,2,rd,rn,rm,cond); }
uint32_t a64_csneg(int sf,int rd,int rn,int rm,int cond){ return csel_op(sf,3,rd,rn,rm,cond); }
uint32_t a64_cset(int sf, int rd, int cond) {
    int inv = cond ^ 1;
    return csel_op(sf, 1, rd, RS, RS, inv);   /* csinc rd, zr, zr, inv */
}

uint32_t a64_b(int32_t imm26)   { return 0x14000000u | ((uint32_t)(imm26 >> 2) & 0x3FFFFFF); }
uint32_t a64_bl(int32_t imm26)  { return 0x94000000u | ((uint32_t)(imm26 >> 2) & 0x3FFFFFF); }
uint32_t a64_bcond(int cond, int32_t byte_off) {
    int32_t imm19 = byte_off >> 2;
    return 0x54000000u | (((uint32_t)imm19 & 0x7FFFF) << 5) | (cond & 15);
}
uint32_t a64_cbz(int sf, int rt, int32_t byte_off) {
    int32_t imm19 = byte_off >> 2;
    return (uint32_t)((sf ? 0xB4000000u : 0x34000000u) |
                      (((uint32_t)imm19 & 0x7FFFF) << 5) | (rt & 31));
}
uint32_t a64_cbnz(int sf, int rt, int32_t byte_off) {
    int32_t imm19 = byte_off >> 2;
    return (uint32_t)((sf ? 0xB5000000u : 0x35000000u) |
                      (((uint32_t)imm19 & 0x7FFFF) << 5) | (rt & 31));
}
uint32_t a64_br(int rn)   { return 0xD61F0000u | ((rn & 31) << 5); }
uint32_t a64_blr(int rn)  { return 0xD63F0000u | ((rn & 31) << 5); }
uint32_t a64_ret(void)    { return 0xD65F03C0u; }   /* ret x30 */
uint32_t a64_brk(uint32_t imm16) { return 0xD4200000u | ((imm16 & 0xFFFF) << 5); }
uint32_t a64_nop(void)    { return 0xD503201Fu; }

uint32_t a64_madd(int sf,int rd,int rn,int rm,int ra){
    return (uint32_t)((sf<<31)|0x1B000000u|((rm&31)<<16)|((ra&31)<<10)|((rn&31)<<5)|(rd&31));
}
uint32_t a64_mul(int sf,int rd,int rn,int rm){ return a64_madd(sf,rd,rn,rm,31); }
uint32_t a64_smulh(int rd,int rn,int rm){
    return 0x9B407C00u | ((rm&31)<<16) | ((rn&31)<<5) | (rd&31);
}
uint32_t a64_umulh(int rd,int rn,int rm){
    return 0x9BC07C00u | ((rm&31)<<16) | ((rn&31)<<5) | (rd&31);
}
uint32_t a64_smull(int rd,int rn,int rm){
    return 0x9B207C00u | ((rm&31)<<16) | ((rn&31)<<5) | (rd&31);
}
uint32_t a64_umull(int rd,int rn,int rm){
    return 0x9B20FC00u | ((rm&31)<<16) | ((rn&31)<<5) | (rd&31);
}
uint32_t a64_msub(int sf,int rd,int rn,int rm,int ra){
    return (uint32_t)((sf<<31)|0x1B008000u|((rm&31)<<16)|((ra&31)<<10)|((rn&31)<<5)|(rd&31));
}
uint32_t a64_sdiv(int sf,int rd,int rn,int rm){
    return (uint32_t)((sf<<31)|0x1AC00C00u|((rm&31)<<16)|((rn&31)<<5)|(rd&31));
}
uint32_t a64_udiv(int sf,int rd,int rn,int rm){
    return (uint32_t)((sf<<31)|0x1AC00800u|((rm&31)<<16)|((rn&31)<<5)|(rd&31));
}
uint32_t a64_lslv(int sf,int rd,int rn,int rm){ return (uint32_t)((sf<<31)|0x1AC02000u|((rm&31)<<16)|((rn&31)<<5)|(rd&31)); }
uint32_t a64_lsrv(int sf,int rd,int rn,int rm){ return (uint32_t)((sf<<31)|0x1AC02400u|((rm&31)<<16)|((rn&31)<<5)|(rd&31)); }
uint32_t a64_asrv(int sf,int rd,int rn,int rm){ return (uint32_t)((sf<<31)|0x1AC02800u|((rm&31)<<16)|((rn&31)<<5)|(rd&31)); }
uint32_t a64_rorv(int sf,int rd,int rn,int rm){ return (uint32_t)((sf<<31)|0x1AC02C00u|((rm&31)<<16)|((rn&31)<<5)|(rd&31)); }

uint32_t a64_ubfm(int sf,int rd,int rn,int immr,int imms){
    return (uint32_t)((sf<<31)|0x53000000u|((sf&1)<<22)|((immr&63)<<16)|((imms&63)<<10)|((rn&31)<<5)|(rd&31));
}
uint32_t a64_sbfm(int sf,int rd,int rn,int immr,int imms){
    return (uint32_t)((sf<<31)|0x13000000u|((sf&1)<<22)|((immr&63)<<16)|((imms&63)<<10)|((rn&31)<<5)|(rd&31));
}
uint32_t a64_lsl_imm(int sf,int rd,int rn,int sh){
    int width = sf ? 64 : 32;
    if (sh == 0) return a64_orr_reg(sf,rd,rn,rn);
    return a64_ubfm(sf,rd,rn,(width - sh) % width, width - 1 - sh);
}
uint32_t a64_lsr_imm(int sf,int rd,int rn,int sh){
    int width = sf ? 64 : 32;
    if (sh == 0) return a64_orr_reg(sf,rd,rn,rn);
    return a64_ubfm(sf,rd,rn,sh,width-1);
}
uint32_t a64_asr_imm(int sf,int rd,int rn,int sh){
    int width = sf ? 64 : 32;
    if (sh == 0) return a64_orr_reg(sf,rd,rn,rn);
    return a64_sbfm(sf,rd,rn,sh,width-1);
}
uint32_t a64_uxtb(int rd,int rn){ return a64_ubfm(0,rd,rn,0,7); }
uint32_t a64_uxth(int rd,int rn){ return a64_ubfm(0,rd,rn,0,15); }
uint32_t a64_sxtb(int sf,int rd,int rn){ return a64_sbfm(sf,rd,rn,0,7); }
uint32_t a64_sxth(int sf,int rd,int rn){ return a64_sbfm(sf,rd,rn,0,15); }
uint32_t a64_sxtw(int rd,int rn){ return a64_sbfm(1,rd,rn,0,31); }

/* ——— память ——— */
static int offs_fits_scaled(int off, int scale) {
    return off >= 0 && (off % scale) == 0 && (off / scale) < 4096;
}
uint32_t a64_ldr_imm(int sf,int rt,int rn,int byte_off){
    int scale = sf ? 8 : 4;
    if (offs_fits_scaled(byte_off, scale))
        return (uint32_t)((sf?0xF9400000u:0xB9400000u)|(((uint32_t)(byte_off/scale)&0xFFF)<<10)|((rn&31)<<5)|(rt&31));
    /* unscaled (imm9) — вызывающий обязан проверить диапазон ±256 */
    return (uint32_t)((sf?0xF8400000u:0xB8400000u)|(((uint32_t)byte_off&0x1FF)<<12)|((rn&31)<<5)|(rt&31));
}
uint32_t a64_str_imm(int sf,int rt,int rn,int byte_off){
    int scale = sf ? 8 : 4;
    if (offs_fits_scaled(byte_off, scale))
        return (uint32_t)((sf?0xF9000000u:0xB9000000u)|(((uint32_t)(byte_off/scale)&0xFFF)<<10)|((rn&31)<<5)|(rt&31));
    return (uint32_t)((sf?0xF8000000u:0xB8000000u)|(((uint32_t)byte_off&0x1FF)<<12)|((rn&31)<<5)|(rt&31));
}
uint32_t a64_ldrb_imm(int rt,int rn,int byte_off){
    if (byte_off >= 0 && byte_off < 4096)
        return 0x39400000u | ((uint32_t)byte_off << 10) | ((rn&31)<<5) | (rt&31);
    return 0x38400000u | (((uint32_t)byte_off & 0x1FF) << 12) | ((rn&31)<<5) | (rt&31);
}
uint32_t a64_ldrh_imm(int rt,int rn,int byte_off){
    if (byte_off >= 0 && byte_off % 2 == 0 && byte_off / 2 < 4096)
        return 0x79400000u | ((uint32_t)(byte_off/2) << 10) | ((rn&31)<<5) | (rt&31);
    return 0x78400000u | (((uint32_t)byte_off & 0x1FF) << 12) | ((rn&31)<<5) | (rt&31);
}
uint32_t a64_ldrsb_imm(int sf,int rt,int rn,int byte_off){
    uint32_t base = sf ? 0x39800000u : 0x38800000u;   /* sf=1 → 64-бит назначение */
    if (byte_off >= 0 && byte_off < 4096)
        return base | ((uint32_t)byte_off << 10) | ((rn&31)<<5) | (rt&31);
    return (sf?0x38C00000u:0x38C00000u) | (((uint32_t)byte_off & 0x1FF) << 12) | ((rn&31)<<5) | (rt&31);
}
uint32_t a64_ldrsh_imm(int sf,int rt,int rn,int byte_off){
    uint32_t base = sf ? 0x79800000u : 0x78800000u;
    if (byte_off >= 0 && byte_off % 2 == 0 && byte_off / 2 < 4096)
        return base | ((uint32_t)(byte_off/2) << 10) | ((rn&31)<<5) | (rt&31);
    return 0x78C00000u | (((uint32_t)byte_off & 0x1FF) << 12) | ((rn&31)<<5) | (rt&31);
}
uint32_t a64_ldrsw_imm(int rt,int rn,int byte_off){
    if (byte_off >= 0 && byte_off % 4 == 0 && byte_off / 4 < 4096)
        return 0xB9800000u | ((uint32_t)(byte_off/4) << 10) | ((rn&31)<<5) | (rt&31);
    return 0xB8C00000u | (((uint32_t)byte_off & 0x1FF) << 12) | ((rn&31)<<5) | (rt&31);
}
uint32_t a64_strb_imm(int rt,int rn,int byte_off){
    if (byte_off >= 0 && byte_off < 4096)
        return 0x39000000u | ((uint32_t)byte_off << 10) | ((rn&31)<<5) | (rt&31);
    return 0x38000000u | (((uint32_t)byte_off & 0x1FF) << 12) | ((rn&31)<<5) | (rt&31);
}
uint32_t a64_strh_imm(int rt,int rn,int byte_off){
    if (byte_off >= 0 && byte_off % 2 == 0 && byte_off / 2 < 4096)
        return 0x79000000u | ((uint32_t)(byte_off/2) << 10) | ((rn&31)<<5) | (rt&31);
    return 0x78000000u | (((uint32_t)byte_off & 0x1FF) << 12) | ((rn&31)<<5) | (rt&31);
}
uint32_t a64_add_lsl(int rd,int rn,int rm,int shift){
    /* ADD Xd, Xn, Xm, LSL #shift — shifted form, bit21=0 */
    return (uint32_t)0x8B000000u | ((shift & 63) << 10) | ((rm&31)<<16) | ((rn&31)<<5) | (rd&31);
}
uint32_t a64_adr(int rd,int32_t byte_off){
    uint32_t immlo = (uint32_t)(byte_off & 3);
    uint32_t immhi = (uint32_t)((byte_off >> 2) & 0x7FFFF);
    return 0x10000000u | (immlo << 29) | (immhi << 5) | (rd&31);
}
