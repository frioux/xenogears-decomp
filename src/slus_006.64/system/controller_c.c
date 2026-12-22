#include "common.h"
#include "system/controller.h"
#include "system/memory.h"

#include "psyq/stdarg.h"

typedef void (*ControllerPrintFunc)(int);

extern ControllerPrintFunc D_80050594;

extern int ControllerIsStateStackFull(void);
extern void ControllerResetState(void);

void ControllerMergeStates(void) {
    u_short nC2PressedOnce;
    u_short nC1PressedOnce;
    u_short nC2Released;
    u_short nC1Released;
    u_short nC2ButtonState;
    u_short nC1ButtonState;

    nC2PressedOnce = 0;
    nC1PressedOnce = 0;
    nC2Released = 0;
    nC1Released = 0;
    nC2ButtonState = 0;
    nC1ButtonState = 0;

    if (ControllerIsStateStackFull()) {
        ControllerResetState();
    } else {
        while (ControllerPopState()) {
            nC1ButtonState |= g_C1ButtonState;
            nC2ButtonState |= g_C2ButtonState;
            nC1Released |= g_C1ButtonStateReleased;
            nC2Released |= g_C2ButtonStateReleased;
            nC1PressedOnce |= g_C1ButtonStatePressedOnce;
            nC2PressedOnce |= g_C2ButtonStatePressedOnce;
        }
    }

    g_C1ButtonState = nC1ButtonState;
    g_C2ButtonState = nC2ButtonState;
    g_C1ButtonStateReleased = nC1Released;
    g_C2ButtonStateReleased = nC2Released;
    g_C1ButtonStatePressedOnce = nC1PressedOnce;
    g_C2ButtonStatePressedOnce = nC2PressedOnce;
}

extern char D_80018ACC[]; // "%02x "
extern char D_80018AD4[]; // "\n"
extern char D_80018AD8[]; // "%04x\n"

void ControllerDebugPrintBuffer(u_char* pBuffer) {
    int nCurAddr;
    int nEndAddr;
    int nSize;

    nSize = (pBuffer[CONTROLLER_TYPE] & 0xF) * 2 + 2;
    if (nSize != 0) {
        nCurAddr = (int)pBuffer;
        nEndAddr = nSize + nCurAddr;
        do {
            FontPrintf(D_80018ACC, *(u_char*)nCurAddr);
            nCurAddr++;
        } while (nCurAddr < nEndAddr);
    }
    FontPrintf(D_80018AD4);
    if (pBuffer[CONTROLLER_STATUS] == 0) {
        if ((pBuffer[CONTROLLER_TYPE] & 0xF0) == CONTROLLER_INTERNAL_TYPE_DIGITAL_PAD) {
            FontPrintf(D_80018AD8, (~pBuffer[CONTROLLER_BUTTONS_2] & 0xFF) |
                ((pBuffer[CONTROLLER_BUTTONS_1] << 8) ^ 0xFF00));
        }
    }
}

extern char D_80018AE0[]; // "vect0 %02x %02x\n"
extern char D_80018AF4[]; // "vect1 %02x %02x\n"
extern char D_80018B08[]; // "PADD %04x %04x\n"
extern char D_80018B18[]; // "%04x %04x %04x %04x\n"

extern int ControllerGetButtonState(int controllerIndex);
extern int ControllerPopState(void);

void ControllerDebugPrint(void) {
    u_char* pBuffer;

    pBuffer = g_C1Buffer;
    ControllerDebugPrintBuffer(pBuffer);
    ControllerDebugPrintBuffer(pBuffer + CONTROLLER_BUFFER_SIZE);
    FontPrintf(D_80018AE0, g_C1LeftStickXAxis, g_C1LeftStickYAxis);
    FontPrintf(D_80018AF4, g_C2LeftStickXAxis, g_C2LeftStickYAxis);
    FontPrintf(D_80018B08, g_C1ButtonState, g_C2ButtonState);
    while (ControllerPopState()) {
        FontPrintf(D_80018B18, ControllerGetButtonState(0), g_C1ButtonState,
            g_C1ButtonStateReleased, g_C1ButtonStatePressedOnce);
    }
}

void ControllerSetPrintFunc(ControllerPrintFunc pPrintFunc) {
    D_80050594 = pPrintFunc;
}

void ControllerPrintChar(int c) {
    D_80050594(c);
}

// ControllerPrintf: retail's printf formatter, output through ControllerPrintChar.
// The third parameter is the caller's va_list (font.c passes `args` straight from
// FontPrintf), so every argument read is `va_arg(ap, s32)`; that is what emits
// retail's `addu ap,ap,4` / `lw v0,-4(ap)` pair. The spec struct is the 16 bytes at
// D_8005A1CC (.bss) copied per conversion: flags word, width, prec, base.
// PARKED - BEST 94.16% (1492 bytes / 373 insns; retail is 1472 / 368, so the body is
// 20 bytes long and cannot link as it stands). The body is retail's apart from one
// mirrored callee-saved pair: retail keeps the work pointer `p` in $s0 and `len` in
// $s1, this build has `len` in $s0 and `p` in $s1. Everything else in the saved set is
// retail's exact map ($s2 = the copy-out end address, $s3 = ap, $s4 = pFormat, $s5 =
// count, $s6 = '+', $s7 = '-'), the frame is 0x148 and the 33-entry switch table is
// the stub's own jtbl_80018B58. The remaining 5 instructions are load-delay/j-slot
// fills retail gets and this schedule does not, starting with the entry block (retail
// emits `lbu a0,0(s4)` third, this body after the last save, so it pays a nop and puts
// `move s5,zero` in the `beqz` slot where retail puts `sw s0,288(sp)`).
// -dl on this body (build/src/slus_006.64/system/controller_c.c.lreg): p 76 refs /
// 164 insns = 6*10000/165 = 363, len 72 / 89 = 666, so floor_log2(refs)*10000/live
// puts len ahead of p and the hand-out gives it the lower register. Flipping it needs
// p above 666, i.e. len's live range over 166 insns or p at 1024 refs. Round 731
// checked the length side against retail's own stream: len is defined once in each arm
// (`addu s1,zero,zero` at 0x80036A04 and 0x80036B08) and p at exactly one site
// (`addiu s0,sp,0x110` at 0x80036918), which is this body's 89 and 164, so retail's
// own instruction stream pins both and no spelling that keeps the 368 instructions
// moves the pair (lever.py regalloc/callee-saved/swapped tie agrees: unreachable).
// WHAT CLOSED THE PARK 78.01 -> 94.16, keep all of it: the argument reads are
// `va_arg(ap, ...)` (a plain `s32*` gives `lw` then `addiu`, retail has the reverse);
// the shared number block is written AFTER `case 'u'/'w'` so `case 'b'` has its own
// `goto unsignedNumber` (retail's 'b' arm jumps over 'd'/'i'/'u'); the copy-out end is
// an `s32 nEndAddr` computed in the copy loop (retail's `addu s2,s1,s0` + signed
// `slt`), NOT a char* bound, which is also what puts p in a callee-saved slot above
// the block-local it shares; the second pad loop increments `count` as well as `len`.
// MEASURED WORSE, do not retry: a char* pEnd in the copy loop with `p < pEnd` (93.82,
// also `sltu` where retail has `slt`); `if (PRECSET) memchr else strlen` with strlen
// inline (91.50); the old 78.01 body with s32* pArgs and no `case 'w'`. Round 731:
// `c = *pFormat;` written before `count = 0;` in the entry block is BYTE-IDENTICAL
// (same 1492 bytes, same 262 differing lines), so the entry lbu and its nop are not a
// statement-order question either.
// twin_for.py: no twin (psyq/libc_sprintf's Sprintf is the same program, but it writes
// a buffer with memmove instead of a controller print hook, so its body does not port).
// Round 740 named the 5 extra instructions, and they are ONE signature: a `lbu` from
// pFormat that retail hoists above a store to a fmt slot (and fills the load-delay with
// that store) this schedule leaves after it with a nop. (1) entry: retail emits
// `lbu a0,0(s4)` third (0x80036724), before eight saves, and puts `sw s0,288(sp)` in the
// `beqz` slot; this body saves first, so it pays a nop and `move s5,zero` takes the
// slot. (2)+(3) the width and the precision digit loops: retail's order is
// `addu`/`lbu`/`sw ...(sp)`, this body's is `addu`/`sw`/`lbu`/`nop`. (4) the `*`
// precision fetch: retail `lw v0,-4(s3)` then `lbu a0,0(s4)` then `sw v0,280(sp)` in
// the `j` slot. (5) the default arm: this body adds `li a0,0x25` before the jal
// (the cse-known constant rematerialised) where retail calls through a0 as it stands.
// MEASURED round 740, do not retry: `while ((c = *pFormat) != 0)` with the entry load
// folded into the condition is BYTE-IDENTICAL (1492 / 373, same diffs); hoisting the
// digit into a local so the load precedes the store in source order
// (`nDigit = c - '0'; c = *++pFormat; fmt.width = fmt.width * 10 + nDigit;`, same in the
// precision loop) gives 88.64% / 1500 bytes.
// PRESET screened round 740: gcc 2.6.0 gives 93.37 for this function AND drops the
// already-matched ControllerMergeStates to 85.15, so the unit cannot switch; cdk does not
// compile the unit at all. The preset is not the answer here.
// ROUND 749 re-measured live (not stale): 94.16% / 1492 bytes / 373 insns, the same diff.
// New negative on the round-740 LEAD: `ControllerPrintFormat fmt;` declared BEFORE
// `char work[0x100];` (the reading where p = &work[0x100] no longer lands on &fmt, so the
// two cannot alias) is 94.01% / 1492 bytes / 373 insns with 372 differing lines - the stack
// offsets move, so the retailer's work-then-fmt order is load-bearing and the aliasing
// question is not reachable by declaration order either. `-O3` screens 89.39.
// LEAD for the next body: all 5 residuals are the same question -- what lets this cc1
// hoist a `char*` load above a store to a fmt stack slot. The one spelling not tried is a
// fmt home the compiler can see p cannot reach; note that `p = &work[0x100]` sits exactly
// at &fmt, so the original source itself makes them alias.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/controller_c", func_80036718);
#else
#define CONTROLLER_PRINT_WORK_SIZE 0x100

#define CONTROLLER_PRINT_FLAG_LEFT    0x01
#define CONTROLLER_PRINT_FLAG_PLUS    0x02
#define CONTROLLER_PRINT_FLAG_ZERO    0x04
#define CONTROLLER_PRINT_FLAG_PRECSET 0x08

// The flags and the sign/pad character share the spec's first word: the flags
// are read and rewritten whole, the character is byte 1 of the same word.
typedef struct {
    union {
        // 0x0
        u32 flags;
        struct {
            // 0x0
            u8 bits;
            // 0x1
            char sign;
            // 0x2
            u8 pad2[2];
        } byte;
    } u;
    // 0x4
    s32 width;
    // 0x8
    s32 prec;
    // 0xC
    u32 base;
} ControllerPrintFormat; // Size: 0x10

extern const char D_80018B30[]; // "0123456789ABCDEF"
extern const char D_80018B44[]; // "0123456789abcdef"
extern ControllerPrintFormat D_8005A1CC;
int func_80036718(char* pUnused, char* pFormat, va_list ap) {
    char work[CONTROLLER_PRINT_WORK_SIZE];
    ControllerPrintFormat fmt;
    char* p;
    char* pEnd;
    s32 nEndAddr;
    const char* pDigit;
    s32 c;
    s32 count;
    s32 len;
    u32 base;
    u32 value;

    count = 0;
    c = *pFormat;
    while (c != 0) {
        if (c != '%') {
            ControllerPrintChar(c);
            count++;
            goto next;
        }
        fmt = D_8005A1CC;
        for (;;) {
            c = *++pFormat;
            if (c == '-') {
                fmt.u.flags |= CONTROLLER_PRINT_FLAG_LEFT;
                continue;
            }
            if (c == '+') {
                fmt.u.flags |= CONTROLLER_PRINT_FLAG_PLUS;
                continue;
            }
            if (c == ' ') {
                fmt.u.byte.sign = ' ';
                continue;
            }
            if (c == '0') {
                fmt.u.flags |= CONTROLLER_PRINT_FLAG_ZERO;
                continue;
            }
            break;
        }
        if (c == '*') {
            fmt.width = va_arg(ap, s32);
            if (fmt.width < 0) {
                fmt.width = -fmt.width;
                fmt.u.flags |= CONTROLLER_PRINT_FLAG_LEFT;
            }
            c = *++pFormat;
        } else {
            while ((u32)(c - '0') < 10) {
                fmt.width = fmt.width * 10 + (c - '0');
                c = *++pFormat;
            }
        }
        if (c == '.') {
            c = *++pFormat;
            if (c == '*') {
                fmt.prec = va_arg(ap, s32);
                c = *++pFormat;
            } else {
                while ((u32)(c - '0') < 10) {
                    fmt.prec = fmt.prec * 10 + (c - '0');
                    c = *++pFormat;
                }
            }
            if (fmt.prec >= 0)
                fmt.u.flags |= CONTROLLER_PRINT_FLAG_PRECSET;
        }
        p = &work[CONTROLLER_PRINT_WORK_SIZE];
        if (fmt.u.flags & CONTROLLER_PRINT_FLAG_LEFT)
            fmt.u.flags &= ~CONTROLLER_PRINT_FLAG_ZERO;

        switch (c) {
            case 'b':
                do {
                    value = va_arg(ap, s32);
                } while (0);
                base = 2;
                goto unsignedNumber;

            case 'd':
            case 'i':
                do {
                    value = va_arg(ap, s32);
                } while (0);
                if ((s32)value < 0) {
                    value = -value;
                    fmt.u.byte.sign = '-';
                } else if (fmt.u.flags & CONTROLLER_PRINT_FLAG_PLUS) {
                    fmt.u.byte.sign = '+';
                }
                base = 10;
                goto number;

            case 'u':
            case 'w':
                do {
                    value = va_arg(ap, s32);
                } while (0);
                base = 10;

            unsignedNumber:
                fmt.u.byte.sign = 0;

            number:
                fmt.base = base;
                if (!(fmt.u.flags & CONTROLLER_PRINT_FLAG_PRECSET)) {
                    if (fmt.u.flags & CONTROLLER_PRINT_FLAG_ZERO) {
                        fmt.prec = fmt.width;
                        if (fmt.u.byte.sign != 0)
                            fmt.prec--;
                    }
                    if (fmt.prec <= 0)
                        fmt.prec = 1;
                }
                len = 0;
                while (value != 0) {
                    *--p = value % fmt.base + '0';
                    value /= fmt.base;
                    len++;
                }
                while (len < fmt.prec) {
                    *--p = '0';
                    len++;
                }
                if (fmt.u.byte.sign != 0) {
                    *--p = fmt.u.byte.sign;
                    len++;
                }
                goto copyOut;

            case 'p':
                fmt.prec = 8;
                fmt.u.flags |= CONTROLLER_PRINT_FLAG_PRECSET;
                // fall through

            case 'X':
                pDigit = D_80018B30;
                goto hex;

            case 'x':
                pDigit = D_80018B44;

            hex:
                do {
                    value = va_arg(ap, s32);
                } while (0);
                if (!(fmt.u.flags & CONTROLLER_PRINT_FLAG_PRECSET)) {
                    if (fmt.u.flags & CONTROLLER_PRINT_FLAG_ZERO)
                        fmt.prec = fmt.width;
                    if (fmt.prec <= 0)
                        fmt.prec = 1;
                }
                len = 0;
                while (value != 0) {
                    *--p = pDigit[value & 0xF];
                    value >>= 4;
                    len++;
                }
                while (len < fmt.prec) {
                    *--p = '0';
                    len++;
                }
                goto copyOut;

            case 'c':
                *--p = va_arg(ap, s32);
                len = 1;
                goto copyOut;

            case 's':
                p = va_arg(ap, char*);
                if (!(fmt.u.flags & CONTROLLER_PRINT_FLAG_PRECSET)) {
                    len = strlen(p);
                } else {
                    pEnd = memchr(p, 0, fmt.prec);
                    if (pEnd != NULL)
                        len = pEnd - p;
                    else
                        len = fmt.prec;
                }
                goto copyOut;

            case 'n':
                p = va_arg(ap, char*);
                *(s32*)p = count;
                goto next;

            default:
                if (c != '%')
                    goto done;
                ControllerPrintChar(c);
                count++;
                goto next;
        }

    copyOut:
        if (len < fmt.width) {
            if (!(fmt.u.flags & CONTROLLER_PRINT_FLAG_LEFT)) {
                do {
                    ControllerPrintChar(' ');
                    count++;
                } while (len < --fmt.width);
            }
        }
        if (len > 0) {
            nEndAddr = (s32)p + len;
            do {
                ControllerPrintChar(*p);
                p++;
            } while ((s32)p < nEndAddr);
        }
        count += len;
        if (len < fmt.width) {
            do {
                ControllerPrintChar(' ');
                count++;
            } while (++len < fmt.width);
        }

    next:
        c = *++pFormat;
    }

done:
    return count;
}
#endif
