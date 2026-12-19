/* nx_x86dec.h — декодер x86/x86-64 (подмножество, достаточное для скомпилированного
 * целочисленного кода и системных загрузчиков) для AOT-рекомпилятора NCX.
 *
 * Покрытие: REX/66/67/F2/F3 префиксы, ModRM+SIB, базовые ALU, MOV/MOVZX/MOVSX,
 * LEA, PUSH/POP, Jcc/JMP/CALL/RET/LEAVE, SETcc/CMOVcc, IMUL, сдвиги, TEST/NOT/NEG,
 * INC/DEC, SYSCALL/INT, ENDER64 как NOP. Непокрытое → is_unsupported (честный
 * отказ функции, она остаётся на интерпретации Box/QEMU). */
#ifndef NX_X86DEC_H
#define NX_X86DEC_H

#include <stdint.h>

/* условные коды (значения = биты ARM cc) */
enum {
    XCC_O = 0, XCC_NO = 1, XCC_B = 2, XCC_AE = 3,
    XCC_E = 4, XCC_NE = 5, XCC_BE = 6, XCC_A = 7,
    XCC_S = 8, XCC_NS = 9, XCC_P = 10, XCC_NP = 11,
    XCC_L = 12, XCC_GE = 13, XCC_LE = 14, XCC_G = 15,
    XCC_NONE = -1
};

enum {
    XICLASS_NONE = 0, XICLASS_MOV, XICLASS_MOVZX, XICLASS_MOVSX, XICLASS_LEA,
    XICLASS_PUSH, XICLASS_POP, XICLASS_ALU, XICLASS_TEST, XICLASS_IMUL,
    XICLASS_SHIFT, XICLASS_NOT, XICLASS_NEG, XICLASS_INC, XICLASS_DEC,
    XICLASS_JMP, XICLASS_JCC, XICLASS_CALL, XICLASS_RET, XICLASS_LEAVE,
    XICLASS_SETCC, XICLASS_CMOVCC, XICLASS_CDQ, XICLASS_SYSCALL,
    XICLASS_INT3, XICLASS_INT, XICLASS_NOP, XICLASS_UD, XICLASS_UNSUPPORTED,
    XICLASS_MOVSXD, XICLASS_IMUL3, XICLASS_DIV, XICLASS_IMUL1
};

/* подоперации ALU (поле ModRM.reg группы) */
enum { XALU_ADD = 0, XALU_OR = 1, XALU_ADC = 2, XALU_SBB = 3,
       XALU_AND = 4, XALU_SUB = 5, XALU_XOR = 6, XALU_CMP = 7 };
/* подоперации сдвигов */
enum { XSH_ROL = 0, XSH_ROR = 1, XSH_SHL = 4, XSH_SHR = 5, XSH_SAR = 7 };

typedef struct {
    int present;
    int type;        /* 0=нет, 1=reg, 2=mem, 3=imm */
    int reg;         /* 0..15 */
    int base;        /* 0..15; -1 нет; -2 = RIP-relative */
    int index;       /* -1 нет */
    int scale;       /* 1,2,4,8 */
    int64_t disp;
    int64_t imm;
    int size;        /* размер операнда в байтах: 1,2,4,8 */
} x86_op_t;

typedef struct {
    int valid;
    int unsupported;
    int len;                 /* длина в байтах */
    int iclass;              /* XICLASS_* */
    int aluop;               /* для ALU: XALU_* */
    int shiftop;             /* для SHIFT: XSH_* */
    int cc;                  /* для JCC/SETCC/CMOVCC */
    int opsize;              /* 1,2,4,8 — итоговый размер операнда */
    int rep;                 /* 0xF3=1, 0xF2=2 */
    int lock;
    x86_op_t dst, src, src2; /* dst=ModRM.rm, src=ModRM.reg (обычно) */
    int64_t imm;
    int has_imm;
    uint64_t target;         /* абсолютная цель прямого jmp/call (rip+rel) */
    int rel;                 /* есть ли относительный target */
    int unsupported_reason;  /* 0 ок, иначе код причины */
} x86_insn_t;

/* декодирует одну инструкцию; rip — адрес СЛЕДУЮЩЕЙ инструкции (для rip-rel/rel32)
 * len — доступно байт. Возвращает 0 и заполняет out; при ошибке возвращает -1. */
int x86_decode(const uint8_t *code, int len, uint64_t rip, x86_insn_t *out);

const char *x86_class_name(int iclass);

#endif
