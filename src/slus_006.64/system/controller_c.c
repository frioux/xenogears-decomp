#include "common.h"
#include "system/controller.h"
#include "system/memory.h"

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

// Round 713: a 60-minute lane ported psyq/libc_sprintf.c's formatter (this is
// ControllerPrintf; its output goes through ControllerPrintChar). That port
// measures 78.01% / 1488 bytes / 372 insns against retail's 388 and names the
// state struct (16 bytes copied from D_8005A1CC, the sign at byte 1 of the flags
// word); what is left is the frame and the register allocation, not the algorithm.
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/controller_c", func_80036718);

/*
#define CONTROLLER_PRINT_WORK_SIZE 0x100
#define CONTROLLER_PRINT_FLAG_LEFT 0x1
#define CONTROLLER_PRINT_FLAG_PLUS 0x2
#define CONTROLLER_PRINT_FLAG_ZERO 0x4
#define CONTROLLER_PRINT_FLAG_PRECSET 0x8

// The flags word and the sign character share the spec's first word: the flags
// are read and rewritten whole, the sign is byte 1 of the same word.
typedef struct {
    union {
        // 0x0 u32 flags;
        struct {
            // 0x0 u8 bits;
            // 0x1 char sign;
            // 0x2 u8 pad2[2];
        } byte;
    } u;
    // 0x4 s32 width;
    // 0x8 s32 prec;
    // 0xC s32 base;
} ControllerPrintFormat; // Size: 0x10

extern ControllerPrintFormat D_8005A1CC;
extern const char D_80018B30[]; // "0123456789ABCDEF"
extern const char D_80018B44[]; // "0123456789abcdef"
extern void* memchr(u_char* pSrc, u_char ch, int size);

int func_80036718(char* pUnused, char* pFormat, s32* pArgs) {
    char work[CONTROLLER_PRINT_WORK_SIZE];
    ControllerPrintFormat fmt;
    char* p;
    u_char* pEnd;
    const char* pDigit;
    s32 c;
    s32 count;
    s32 len;
    s32 base;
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
            fmt.width = *pArgs++;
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
                fmt.prec = *pArgs++;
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
                value = *pArgs++;
                base = 2;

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

            case 'd':
            case 'i':
                value = *pArgs++;
                if ((s32)value < 0) {
                    value = -value;
                    fmt.u.byte.sign = '-';
                } else if (fmt.u.flags & CONTROLLER_PRINT_FLAG_PLUS) {
                    fmt.u.byte.sign = '+';
                }
                base = 10;
                goto number;

            case 'u':
                value = *pArgs++;
                base = 10;
                goto unsignedNumber;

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
                value = *pArgs++;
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
                *--p = *pArgs++;
                len = 1;
                goto copyOut;

            case 's':
                p = (char*)*pArgs++;
                if (fmt.u.flags & CONTROLLER_PRINT_FLAG_PRECSET) {
                    pEnd = (u_char*)memchr((u_char*)p, 0, fmt.prec);
                    if (pEnd != NULL)
                        len = pEnd - (u_char*)p;
                    else
                        len = fmt.prec;
                } else {
                    len = strlen(p);
                }
                goto copyOut;

            case 'n':
                p = (char*)*pArgs++;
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
            pEnd = (u_char*)p + len;
            do {
                ControllerPrintChar(*p);
                p++;
            } while ((u_char*)p < pEnd);
        }
        count += len;
        if (len < fmt.width) {
            do {
                ControllerPrintChar(' ');
            } while (++len < fmt.width);
        }

    next:
        c = *++pFormat;
    }

done:
    return count;
}
*/

