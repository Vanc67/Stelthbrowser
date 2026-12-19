/* nx_arm32enc.c — кодировщик ARMv7 (A32), этап 2 AOT (ARM32-цель). */
#include "nx_arm32enc.h"

/* MOVW: cond 0011 0000 imm4 rd imm12 */
uint32_t a32_movw(int rd, uint32_t imm16) {
    return 0xE3000000u | ((imm16 & 0xF000u) << 4) | ((uint32_t)(rd & 15) << 12) |
           (imm16 & 0xFFFu);
}
/* MOVT: cond 0011 0100 … */
uint32_t a32_movt(int rd, uint32_t imm16) {
    return 0xE3400000u | ((imm16 & 0xF000u) << 4) | ((uint32_t)(rd & 15) << 12) |
           (imm16 & 0xFFFu);
}

/* data-processing immediate: cond 00 I opcode S rn rd imm12 */
static uint32_t dp_imm(int opcode, int rd, int rn, uint32_t imm8, int rot) {
    return 0xE2000000u | ((uint32_t)(opcode & 15) << 21) |
           ((uint32_t)(rn & 15) << 16) | ((uint32_t)(rd & 15) << 12) |
           ((uint32_t)(rot & 15) << 8) | (imm8 & 0xFFu);
}
/* register: cond 000 opcode S rn rd (00000) rm */
static uint32_t dp_reg(int opcode, int rd, int rn, int rm) {
    return 0xE0000000u | ((uint32_t)(opcode & 15) << 21) |
           ((uint32_t)(rn & 15) << 16) | ((uint32_t)(rd & 15) << 12) |
           (uint32_t)(rm & 15);
}

uint32_t a32_add_imm(int rd, int rn, uint32_t imm8, int rot) { return dp_imm(4, rd, rn, imm8, rot); }
uint32_t a32_sub_imm(int rd, int rn, uint32_t imm8, int rot) { return dp_imm(2, rd, rn, imm8, rot); }
uint32_t a32_add_reg(int rd, int rn, int rm) { return dp_reg(4, rd, rn, rm); }
uint32_t a32_sub_reg(int rd, int rn, int rm) { return dp_reg(2, rd, rn, rm); }
uint32_t a32_and_reg(int rd, int rn, int rm) { return dp_reg(0, rd, rn, rm); }
uint32_t a32_orr_reg(int rd, int rn, int rm) { return dp_reg(12, rd, rn, rm); }
uint32_t a32_eor_reg(int rd, int rn, int rm) { return dp_reg(1, rd, rn, rm); }
uint32_t a32_cmp_reg(int rn, int rm) { return dp_reg(10 | 8, 0, rn, rm); } /* S=1, rd=0 */

/* LDR/STR imm: cond 01 I P U B W L rn rt imm12 */
static uint32_t ldstr_imm(int l, int b, int rt, int rn, uint32_t off12) {
    return 0xE4000000u | (1u << 24) | (1u << 23) | ((uint32_t)(b) << 22) |
           ((uint32_t)(l) << 20) | ((uint32_t)(rn & 15) << 16) |
           ((uint32_t)(rt & 15) << 12) | (off12 & 0xFFFu);
}
uint32_t a32_ldr_imm(int rt, int rn, uint32_t off12)  { return ldstr_imm(1, 0, rt, rn, off12); }
uint32_t a32_str_imm(int rt, int rn, uint32_t off12)  { return ldstr_imm(0, 0, rt, rn, off12); }
uint32_t a32_ldrb_imm(int rt, int rn, uint32_t off12) { return ldstr_imm(1, 1, rt, rn, off12); }
uint32_t a32_strb_imm(int rt, int rn, uint32_t off12) { return ldstr_imm(0, 1, rt, rn, off12); }

/* B/BL: cond 101 L signed_imm24 (в словах) */
static uint32_t b_off(int l, int32_t byte_off) {
    int32_t words = byte_off >> 2;
    return 0xEA000000u | ((uint32_t)(l) << 24) | ((uint32_t)words & 0x00FFFFFFu);
}
uint32_t a32_b(int32_t byte_off) { return b_off(0, byte_off); }
uint32_t a32_bl(int32_t byte_off) { return b_off(1, byte_off); }
uint32_t a32_bcond(int cond, int32_t byte_off) {
    int32_t words = byte_off >> 2;
    return 0x0A000000u | ((uint32_t)(cond & 15) << 28) | ((uint32_t)words & 0x00FFFFFFu);
}
/* BX lr = E12FFF1E */
uint32_t a32_bx_lr(void) { return 0xE12FFF1Eu; }

/* MUL rd, rm, rn: cond 0000 000 S rd rn 1001 rm */
uint32_t a32_mul(int rd, int rn, int rm) {
    return 0xE0000090u | ((uint32_t)(rd & 15) << 16) | ((uint32_t)(rn & 15) << 8) |
           (uint32_t)(rm & 15);
}
/* SDIV/UDIV (ARMv7VE): cond 0111 0101 rd 1111 rm 0001 rn / 0011 */
uint32_t a32_sdiv(int rd, int rn, int rm) {
    return 0xE710F010u | ((uint32_t)(rd & 15) << 16) | ((uint32_t)(rm & 15) << 8) |
           (uint32_t)(rn & 15);
}
uint32_t a32_udiv(int rd, int rn, int rm) {
    return 0xE730F010u | ((uint32_t)(rd & 15) << 16) | ((uint32_t)(rm & 15) << 8) |
           (uint32_t)(rn & 15);
}
