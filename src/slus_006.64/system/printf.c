#include "common.h"
#include "psyq/stdarg.h"

typedef void (*SystemPrintfPutCharFunc)(int);

extern SystemPrintfPutCharFunc g_SystemPrintfPutCharFunc;

void SystemPrintfSetPutCharFunc(SystemPrintfPutCharFunc pPutCharFunc) {
    g_SystemPrintfPutCharFunc = pPutCharFunc;
}

void SystemPrintfPutChar(int c) {
    g_SystemPrintfPutCharFunc(c);
}

// SystemVPrintf: retail's printf formatter, output through SystemPrintfPutChar.
// The third parameter is the caller's va_list (font.c passes `args` straight from
// FontPrintf), so every argument read is `va_arg(ap, s32)`; that is what emits
// retail's `addu ap,ap,4` / `lw v0,-4(ap)` pair. The spec struct is the 16 bytes at
// g_SystemPrintfDefaultFormat (.bss) copied per conversion: flags word, width, prec, base.
#define SYSTEM_PRINTF_WORK_SIZE 0x100

#define SYSTEM_PRINTF_FLAG_LEFT    0x01
#define SYSTEM_PRINTF_FLAG_PLUS    0x02
#define SYSTEM_PRINTF_FLAG_ZERO    0x04
#define SYSTEM_PRINTF_FLAG_PRECSET 0x08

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
} SystemPrintfFormat; // Size: 0x10

extern SystemPrintfFormat g_SystemPrintfDefaultFormat;
int SystemVPrintf(char* pUnused, const char* pFormat, va_list ap) {
    char work[SYSTEM_PRINTF_WORK_SIZE];
    SystemPrintfFormat fmt;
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
        fmt = g_SystemPrintfDefaultFormat;
        for (;;) {
            c = *++pFormat;
            if (c == '-') {
                fmt.u.flags |= SYSTEM_PRINTF_FLAG_LEFT;
                continue;
            }
            if (c == '+') {
                fmt.u.flags |= SYSTEM_PRINTF_FLAG_PLUS;
                continue;
            }
            if (c == ' ') {
                fmt.u.byte.sign = ' ';
                continue;
            }
            if (c == '0') {
                fmt.u.flags |= SYSTEM_PRINTF_FLAG_ZERO;
                continue;
            }
            break;
        }
        if (c == '*') {
            fmt.width = va_arg(ap, s32);
            if (fmt.width < 0) {
                fmt.width = -fmt.width;
                fmt.u.flags |= SYSTEM_PRINTF_FLAG_LEFT;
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
                fmt.u.flags |= SYSTEM_PRINTF_FLAG_PRECSET;
        }
        p = &work[SYSTEM_PRINTF_WORK_SIZE];
        if (fmt.u.flags & SYSTEM_PRINTF_FLAG_LEFT)
            fmt.u.flags &= ~SYSTEM_PRINTF_FLAG_ZERO;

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
                } else if (fmt.u.flags & SYSTEM_PRINTF_FLAG_PLUS) {
                    fmt.u.byte.sign = '+';
                }
                fmt.base = 10;
                goto number;

            case 'u':
                value = va_arg(ap, s32);
                fmt.u.byte.sign = 0;
                fmt.base = 10;

            number:
                if (!(fmt.u.flags & SYSTEM_PRINTF_FLAG_PRECSET)) {
                    if (fmt.u.flags & SYSTEM_PRINTF_FLAG_ZERO) {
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
                fmt.u.flags |= SYSTEM_PRINTF_FLAG_PRECSET;
                // fall through

            case 'X':
                pDigit = "0123456789ABCDEF";
                goto hex;

            case 'x':
                pDigit = "0123456789abcdef";

            hex:
                value = va_arg(ap, s32);
                if (!(fmt.u.flags & SYSTEM_PRINTF_FLAG_PRECSET)) {
                    if (fmt.u.flags & SYSTEM_PRINTF_FLAG_ZERO)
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
                if (!(fmt.u.flags & SYSTEM_PRINTF_FLAG_PRECSET)) {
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
                SystemPrintfPutChar(c);
                count++;
                continue;
        }

    copyOut:
        if (len < fmt.width && !(fmt.u.flags & SYSTEM_PRINTF_FLAG_LEFT)) {
            do {
                SystemPrintfPutChar(' ');
                count++;
            } while (len < --fmt.width);
        }
        for (i = 0; i < len; i++) {
            SystemPrintfPutChar(p[i]);
        }
        count += len;
        for (; len < fmt.width; len++) {
            SystemPrintfPutChar(' ');
            count++;
        }
    }

done:
    return count;
}
