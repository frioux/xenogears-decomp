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
int func_80036718(char* pUnused, const char* pFormat, va_list ap) {
    char work[CONTROLLER_PRINT_WORK_SIZE];
    ControllerPrintFormat fmt;
    char* p;
    char* pEnd;
    s32 i;
    const char* pDigit;
    s32 c;
    s32 count;
    s32 len;
    u32 value;

    count = 0;
    for (c = *pFormat; c != 0; c = *++pFormat) {
        if (c != '%')
            goto literal;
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
                value = va_arg(ap, s32);
                fmt.u.byte.sign = 0;
                fmt.base = 2;
                goto number;

            case 'd':
            case 'i':
                value = va_arg(ap, s32);
                if ((s32)value < 0) {
                    value = -value;
                    fmt.u.byte.sign = '-';
                } else if (fmt.u.flags & CONTROLLER_PRINT_FLAG_PLUS) {
                    fmt.u.byte.sign = '+';
                }
                fmt.base = 10;
                goto number;

            case 'u':
            case 'w':
                value = va_arg(ap, s32);
                fmt.u.byte.sign = 0;
                fmt.base = 10;

            number:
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
                value = va_arg(ap, s32);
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
                continue;

            default:
                if (c != '%')
                    goto done;
            literal:
                ControllerPrintChar(c);
                count++;
                continue;
        }

    copyOut:
        if (len < fmt.width && !(fmt.u.flags & CONTROLLER_PRINT_FLAG_LEFT)) {
            do {
                ControllerPrintChar(' ');
                count++;
            } while (len < --fmt.width);
        }
        for (i = 0; i < len; i++) {
            ControllerPrintChar(p[i]);
        }
        count += len;
        for (; len < fmt.width; len++) {
            ControllerPrintChar(' ');
            count++;
        }
    }

done:
    return count;
}
