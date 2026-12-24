#include "common.h"
#include "psyq/stdio.h"
#include "psyq/libapi.h"

extern u32 g_PutcharColumn;
extern u8 _ctype_[];
extern char* g_NullPointerText; // "<NULL>"

void puts(char* str) {
    char ch;
    if (!str)
        str = (char*)&g_NullPointerText;

    while ((ch = *str++)) {
        putchar(ch);
    }
}

void putchar(char ch) {
    if (ch != 0x9) {
        if (ch == 0xa) {
            putchar(0xd);
            g_PutcharColumn = 0;
            write(1, &ch, 1);
            return;
        }
    } else {
        do {
            putchar(0x20);
        } while (g_PutcharColumn & 0x7);
        return;
    }

    if (_ctype_[ch] & 0x97) {
        g_PutcharColumn++;
    }

    write(1, &ch, 1);
}

char toupper(char ch) {
    if (_ctype_[ch] & 0x2) {
        ch -= 0x20;
    }
    return ch;
}

char tolower(char ch) {
    if (_ctype_[ch] & 0x1) {
        ch += 0x20;
    }
    return ch;
}
