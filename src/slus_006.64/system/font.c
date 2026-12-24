#include "common.h"

#include "psyq/stdarg.h"
#include "system/font.h"
#include "system/memory.h"
#include "psyq/memory.h"
#include "system/archive.h"

extern void AddPrimSprt16();

// One primitive buffer per render context
#define NUM_FONT_BUFFERS 2
#define FONT_PRIM_CODE_SPRT_16 0x7D
#define FONT_PRIM_CODE_SPRT_8 0x75
#define FONT_CLUT_WHITE 0x7FFF

typedef void (*SystemPrintfPutCharFunc)(int);

// .data
SystemPrintfPutCharFunc g_SystemPrintfPutCharFunc = FontAddLetterPrimitive;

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

extern void* g_FontClutData;
extern RECT g_FontClutDest;
extern void* g_FontExternalBuffer; // Non-heap allocated Font?
extern void* g_EmbeddedFontFile; // Default embedded font file?

void FontSetFlag(u_short flag) {
    g_Font->flags |= flag;
}

void FontRemoveFlag(u_short flag) {
    g_Font->flags &= ~flag;
}

int FontGetFlags(void) {
    return g_Font->flags;
}

void FontSetLetterFlag(u_short flag) {
    g_Font->letterFlags |= flag;
}

void FontRemoveLetterFlag(u_short flag) {
    g_Font->letterFlags &= ~flag;
}

int FontGetLetterFlags(void) {
    return g_Font->letterFlags;
}

void FontSetLetterWidth(short newLetterWidth) {
    g_Font->letterWidth = newLetterWidth;
}

void FontSetRowHeight(short newRowHeight) {
    g_Font->rowHeight = newRowHeight;
}

void FontSetCurLetterX(short newX) {
    g_Font->curX = newX;
}

void FontSetCurLetterY(short newY) {
    g_Font->curY = newY;
}

void FontSetColor(int red, int green, int blue) {
    g_Font->r = red;
    g_Font->g = green;
    g_Font->b = blue;
    
    // Shading
    if ((red < FONT_COLOR_NEUTRAL) || (green < FONT_COLOR_NEUTRAL) || (blue < FONT_COLOR_NEUTRAL))
        g_Font->primitiveCode &= ~FONT_PRIM_RAW_TEXTURE;
    else
        g_Font->primitiveCode |= FONT_PRIM_RAW_TEXTURE;
}

void FontLoadClut(short color, u_short clearColor) {
    short* pClutData;
    int i;
    int j;

    pClutData = &g_FontClutData;
    
    for (i = 0; i < 8; i++) {
        *pClutData++ = clearColor;
        *pClutData++ = color;
    }
    
    if (i < 0xC) {
        while (i < 0xC) {
            *pClutData++ = clearColor;
            *pClutData++ = clearColor;
            *pClutData++ = color;
            *pClutData++ = color;
            i++;
        };
    }
    
    while (i < 0xE) {
        for (j = 3; j >= 0; j--)
            *pClutData++ = clearColor;

        for (j = 3; j >= 0; j--)
            *pClutData++ = color;
        
        i++;
    }

    for (j = 7; j >= 0; j--)
        *pClutData++ = clearColor;

    for (j = 8; j < 0x10; j++)
        *pClutData++ = color;

    LoadImage(&g_FontClutDest, &g_FontClutData);
}

int FontGetDefaultLetterWidth(void) {
    return g_Font->letterWidth;
}

int FontGetDefaultLetterHeight(void) {
    return g_Font->rowHeight;
}

int FontGetCurLetterX(void) {
    return g_Font->curX;
}

int FontGetCurLetterY(void) {
    return g_Font->curY;
}

int FontGetCurLetterCount(void) {
    return g_Font->curNumLetters;
}

void FontStoreCurrentPositions(void) {
    g_Font->storedPosX = g_Font->curX;
    g_Font->storedPosY = g_Font->curY;
    g_Font->storedRowX = g_Font->nextRowX;
}

void FontRestoreCurrentPositions(void) {
    g_Font->curX = g_Font->storedPosX;
    g_Font->curY = g_Font->storedPosY;
    g_Font->nextRowX = g_Font->storedRowX;
}

void FontPrintf(char* pFormat, ...) {
    va_list args;
    
    if (g_Font) {
        va_start(args, pFormat);
        SystemVPrintf(0, pFormat, args);
        va_end(args);
    }
}

void FontSetPositionsByOffset(short xOffset, short yOffset) {
    if (g_Font) {
        g_Font->curX = g_Font->startX + xOffset;
        g_Font->curY = g_Font->startY + yOffset;
    }
}

void FontSetPositionsByOffsetClamped(int offsetX, int offsetY) {
    short nNewPosX;

    if (g_Font) {
        if (offsetX < 0)
            offsetX = 0;
        
        if (offsetY < 0)
            offsetY = 0;
        
        nNewPosX = g_Font->startX + offsetX;
        g_Font->curX = nNewPosX;
        g_Font->nextRowX = nNewPosX;
        g_Font->curY = g_Font->startY + offsetY;
    }
}

void FontAddLetterPrimitive(int letter) {
    Font* pFont;
    int nAsciiLetter;
    short nU0;
    short nV0;
    int nLetterWidth;

    pFont = g_Font;
    nAsciiLetter = letter;
    
    if (pFont && 
        (pFont->curY + pFont->rowHeight) <= (pFont->startY + pFont->areaHeight) && 
        pFont->curNumLetters <= pFont->maxNumLetters
    ) {
        
        if (nAsciiLetter < ' ') {
            if (nAsciiLetter == '\n') {
                pFont->curX = pFont->nextRowX;
                pFont->curY = pFont->curY + pFont->rowHeight;
            }     
        } else {
            if ((pFont->letterFlags & FONT_LETTER_ALL_UPPERCASE) && (nAsciiLetter >= '`'))
                nAsciiLetter -= 'a' - 'A';
            nAsciiLetter = nAsciiLetter - ' ';
            
            if (pFont->letterFlags & FONT_LETTER_PROPORTIONAL)
                nLetterWidth = pFont->letterWidths[nAsciiLetter];
            else
                nLetterWidth = pFont->letterWidth;
            
            if ((pFont->curX + nLetterWidth) >= (pFont->startX + pFont->areaWidth)) {
                if (!(pFont->flags & FONT_FLAG_NO_WRAP)) {
                    pFont->curX = pFont->nextRowX;
                    pFont->curY = pFont->curY + pFont->rowHeight;
                } else {
                    return;
                }
            }
            
            if (nAsciiLetter) {
                // Color + primitive code
                *(int*)&pFont->pLetterRenderPacket->r0 = *(int*)&pFont->r;

                setXY0Fast(pFont->pLetterRenderPacket, pFont->curX, pFont->curY);

                if (pFont->letterFlags & FONT_LETTER_16x16) {
                    pFont->pLetterRenderPacket->clut = pFont->letterClutIds[(nAsciiLetter & 0x18) >> 3];

                    nU0 = (nAsciiLetter & 7) * 0x10;
                    nV0 = (nAsciiLetter & 0x60) >> 1;
                    setUV0Fast(pFont->pLetterRenderPacket, nU0, pFont->vramLetterOffsetX + nV0);
                } else {
                    pFont->pLetterRenderPacket->clut =  pFont->letterClutIds[(nAsciiLetter & 0x30) >> 4];

                    nU0 = (nAsciiLetter & 0xF) * 8;
                    nV0 = (nAsciiLetter & 0xC0) >> 3;
                    setUV0Fast(pFont->pLetterRenderPacket, nU0, pFont->vramLetterOffsetX + nV0);
                }
                
                pFont->pLetterRenderPacket++;
                pFont->curNumLetters++;
            }
            
            pFont->curX += nLetterWidth;
        }
    }
}

void FontResetLetterRendering(void) {
    short nStartX;
    short nStartY;
    int nContext;
    u_char nPrimitiveCode;
    
    nContext = g_Font->letterFlags & FONT_LETTER_RENDER_CONTEXT;
    nStartY = g_Font->startY;
    nPrimitiveCode = g_Font->primitiveCode & ~FONT_PRIM_RAW_TEXTURE;
    g_Font->pLetterRenderPacket = g_Font->pPrimBuffers[nContext];
    nStartX = g_Font->startX;
    g_Font->curNumLetters = 0;
    g_Font->curY = nStartY;
    g_Font->storedPosY = nStartY;
    g_Font->curX = nStartX;
    g_Font->storedPosX = nStartX;
    g_Font->nextRowX = nStartX;
    g_Font->storedRowX = nStartX;
    g_Font->primitiveCode = nPrimitiveCode;
}

void FontDrawLetters(void* ot) {
    Font* pFont;
    int nNumLetters;
    void* pPrim;
    void* pPrimBuffer;
    short nContext;
    short bShouldDrawPrimitives;
    void* pOtag;

    pFont = g_Font;
    pOtag = ot;
    
    if (pFont) {
        bShouldDrawPrimitives = 0;

        // Switch render context
        if (pFont->flags & FONT_FLAG_SINGLE_BUFFER) {
            nContext = 0;
            pFont->letterFlags &= ~FONT_LETTER_RENDER_CONTEXT;
        } else {
            nContext = pFont->letterFlags & FONT_LETTER_RENDER_CONTEXT;
            if (nContext) {
                pFont->letterFlags &= ~FONT_LETTER_RENDER_CONTEXT;
            } else {
                pFont->letterFlags |= FONT_LETTER_RENDER_CONTEXT;
            }
        }
        
        if ((pOtag == NULL) || (pOtag == -1)) {
            DrawSync(0);
            pOtag = &pFont->pPrimBuffersStart[nContext];
            bShouldDrawPrimitives = 1;
            TermPrim(pOtag);
        }
        
        nNumLetters = pFont->curNumLetters;
        pPrimBuffer = pFont->pPrimBuffers[nContext];
        while (nNumLetters) {
            pPrim = pPrimBuffer;
            pPrimBuffer += sizeof(SPRT_16);
            AddPrimSprt16(pOtag, pPrim);
            nNumLetters--;
        }

        AddPrim(pOtag, &pFont->texpageSettings[nContext]);

        if (pFont->flags & FONT_FLAG_BACKGROUND) {
            AddPrimTile(pOtag, &pFont->bgTiles[nContext]);
        }
        
        FontResetLetterRendering();
        if (bShouldDrawPrimitives) {
            DrawOTag(pOtag);
        }
    }
}

void FontSetExternalBuffer(void* pFont) {
    g_FontExternalBuffer = pFont;
}

void FontFree(void) {
    if (g_Font) {
        g_HeapDebugPrintfFn = FontPrintf;
        if (g_FontExternalBuffer == NULL)
            HeapFree(g_Font);
        g_Font = NULL;
    }
    g_FontExternalBuffer = NULL;
}

void* FontLoadFont(int startX, int startY, int width, int height, int maxLetters, unsigned int flags,  int texpageX, int texpageY, int clutX, int clutY, void* pCompressedFontFile) {
    RECT rect;
    short nStartX;
    short nStartY;
    short nHeightFlag;
    short nHeight;
    short bUse16x16Sprite;
    int nAllocSize;
    u_char nMode;
    FontFile* pFontFile;
    void* pPacket;
    void* pImageData;
    Font* pFont;
    int nAllocMode;

    // Allocate Font
    if (g_FontExternalBuffer == NULL) {
        HeapSetCurrentContentType(HEAP_CONTENT_LS_FONT);

        if (!(flags & FONT_FLAG_SINGLE_BUFFER)) {
            nAllocSize = (maxLetters * (NUM_FONT_BUFFERS * sizeof(SPRT_16))) + sizeof(Font);
        } else {
            nAllocSize = (maxLetters * sizeof(SPRT_16));
            nAllocSize += sizeof(Font);
        }
        
        nAllocMode = ((flags >> 2) ^ 1) & 1;
        pImageData = HeapAlloc(nAllocSize, nAllocMode);
    } else {
        pImageData = g_FontExternalBuffer;
    }
    pFont = pImageData;
    // Set primitive buffer based on letter size?
    pPacket = pFont + 1;
    pFont->pPrimBuffers[0] = pPacket;
    if (flags & FONT_FLAG_SINGLE_BUFFER) {
        pFont->pPrimBuffers[1] = pPacket;
    } else {
        pFont->pPrimBuffers[1] = (void* ) (pPacket + (maxLetters * sizeof(SPRT_16)));
    }

    // Decompress font file
    if (pCompressedFontFile == NULL)
        pCompressedFontFile = &g_EmbeddedFontFile;
    pFontFile = LZSSHeapDecompress(pCompressedFontFile, 0);
    
    nMode = pFontFile->mode;
    bUse16x16Sprite = nMode & FONT_FILE_16x16;
    nHeightFlag = nMode & FONT_FILE_TALL;
    pFont->letterWidth = pFontFile->letterWidth;
    pFont->rowHeight = pFontFile->rowHeight;
    
    if (flags & FONT_FLAG_SHORT_ROWS) {
        nHeightFlag = 0;
    }

    nStartX = startX;
    nStartY = startY;
    pFont->startX = nStartX;
    pFont->curX = nStartX;
    pFont->flags = flags;
    pFont->startY = nStartY;
    pFont->curY = nStartY;
    pFont->areaWidth = width;
    pFont->areaHeight = height;
    
    // Default Color
    pFont->b = 0xFF;
    pFont->g = 0xFF;
    pFont->r = 0xFF;
    
    pFont->maxNumLetters = maxLetters;
    pFont->curNumLetters = 0;
    pFont->letterFlags = 0;
   
    
    if (bUse16x16Sprite) {
        pFont->primitiveCode = FONT_PRIM_CODE_SPRT_16; // SPRT_16, with shading
    } else {
        pFont->primitiveCode = FONT_PRIM_CODE_SPRT_8; // SPRT_8, with shading
    }
    
    pFont->vramLetterOffsetX = texpageY;
    if (nHeightFlag == 0) {
        pFont->letterFlags |= FONT_LETTER_ALL_UPPERCASE;
    }
    
    if (bUse16x16Sprite) {
        nHeight = 0x20;
        pFont->letterFlags |= FONT_LETTER_16x16;
        if (nHeightFlag)
            nHeight = 0x30;
    } else {
        nHeight = 0x8;
        if (nHeightFlag)
            nHeight = 0x10;
    }
    
    rect.x = texpageX;
    rect.y = texpageY;
    rect.w = 0x20;
    rect.h = nHeight;
    
    pImageData = pFontFile + 1;
    if (!pFont->letterWidth) {
        pFont->letterFlags |= FONT_LETTER_PROPORTIONAL;
        memmove(&pFont->letterWidths, pImageData, sizeof(pFont->letterWidths));
        pImageData = (void*)pFontFile + (sizeof(FontFile) + sizeof(pFont->letterWidths));
    }
    
    LoadImage(&rect, pImageData);
    pFont->texpage = GetTPage(0, 0, texpageX, texpageY);
    rect.w = 0x40;
    rect.x = clutX;
    rect.y = clutY;
    rect.h = 0x1;
    pFont->letterClutIds[0] = GetClut(clutX, clutY);
    pFont->letterClutIds[1] = GetClut(clutX + 0x10, clutY);
    pFont->letterClutIds[2] = GetClut(clutX + 0x20, clutY);
    pFont->letterClutIds[3] = GetClut(clutX + 0x30, clutY);

    g_FontClutDest = rect;
    FontLoadClut(FONT_CLUT_WHITE, 0);

    SetDrawTPage(&pFont->texpageSettings[0], 0, 0, pFont->texpage);
    SetDrawTPage(&pFont->texpageSettings[1], 0, 0, pFont->texpage);

    setTile(&pFont->bgTiles[0]);
    setRGB0(&pFont->bgTiles[0], 0x0, 0x0, 0x0);  
    setXY0Fast(&pFont->bgTiles[0], startX, startY);
    setWHFast(&pFont->bgTiles[0], width, height);
    setSemiTrans(&pFont->bgTiles[0], 1);
    pFont->bgTiles[1] = pFont->bgTiles[0];
    
    g_Font = pFont;
    FontResetLetterRendering();
    HeapFree(pFontFile);
    return pFont;
}
