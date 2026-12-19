/* nx_arm32enc.h — кодировщик ARMv7 (A32) для этапа ARM32-цели AOT.
 *
 * ARM64-путь активен (target64=1). ARM32-кодировщик — заготовка этапа 2:
 * базовые инструкции ARMv7 (MOV/ADD/SUB/LDR/STR/B/BL/CMP), чтобы модуль
 * компилировался и покрывался тестами кодирования ещё до включения
 * транслятора на 32-битную цель.
 */
#ifndef NX_ARM32ENC_H
#define NX_ARM32ENC_H

#include <stdint.h>

/* MOVW rd, #imm16 / MOVT rd, #imm16 — загрузка 32-бит константы */
uint32_t a32_movw(int rd, uint32_t imm16);
uint32_t a32_movt(int rd, uint32_t imm16);

/* data-processing (register/imm): ADD/SUB/AND/ORR/EOR/CMP */
uint32_t a32_add_imm(int rd, int rn, uint32_t imm8, int rot);
uint32_t a32_sub_imm(int rd, int rn, uint32_t imm8, int rot);
uint32_t a32_add_reg(int rd, int rn, int rm);
uint32_t a32_sub_reg(int rd, int rn, int rm);
uint32_t a32_and_reg(int rd, int rn, int rm);
uint32_t a32_orr_reg(int rd, int rn, int rm);
uint32_t a32_eor_reg(int rd, int rn, int rm);
uint32_t a32_cmp_reg(int rn, int rm);

/* LDR/STR (word, imm offset), LDRB/STRB */
uint32_t a32_ldr_imm(int rt, int rn, uint32_t off12);
uint32_t a32_str_imm(int rt, int rn, uint32_t off12);
uint32_t a32_ldrb_imm(int rt, int rn, uint32_t off12);
uint32_t a32_strb_imm(int rt, int rn, uint32_t off12);

/* ветвления: B / BL / B<cond> (byte offset от текущей инструкции) */
uint32_t a32_b(int32_t byte_off);
uint32_t a32_bl(int32_t byte_off);
uint32_t a32_bcond(int cond, int32_t byte_off);
uint32_t a32_bx_lr(void);

/* умножение/деление ARMv7 */
uint32_t a32_mul(int rd, int rn, int rm);
uint32_t a32_sdiv(int rd, int rn, int rm);   /* v7 */
uint32_t a32_udiv(int rd, int rn, int rm);   /* v7 */

/* кондиции (как A64: 0..15) */
#define A32_CC_EQ 0
#define A32_CC_NE 1
#define A32_CC_CS 2
#define A32_CC_CC 3
#define A32_CC_MI 4
#define A32_CC_PL 5
#define A32_CC_VS 6
#define A32_CC_VC 7
#define A32_CC_HI 8
#define A32_CC_LS 9
#define A32_CC_GE 10
#define A32_CC_LT 11
#define A32_CC_GT 12
#define A32_CC_LE 13
#define A32_CC_AL 14

#endif /* NX_ARM32ENC_H */
