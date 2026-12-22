#include "common.h"
#include "psyq/libgpu.h"
#include "main/game.h"
#include "system/controller.h"
#include "system/memory.h"
#include "system/archive.h"
#include "system/font.h"

// SystemString.flags bits
#define SYSTEM_STRING_FLAG_PERSISTENT 0x2    // the only flag a reset keeps
#define SYSTEM_STRING_FLAG_STOPPED 0x8       // rendering stopped, stopCode says why
#define SYSTEM_STRING_FLAG_DATA_OVERRIDE 0x80 // pCur is an override of pPrev
#define SYSTEM_STRING_FLAG_WAITING 0x200     // a wait opcode is running
#define SYSTEM_STRING_FLAG_BUFFER_POP 0x4    // a buffer pop has happened; skip the next
#define SYSTEM_STRING_FLAG_UPLOAD_HOLD 0x40  // do not upload the rows to VRAM yet
// The row count passed maxChars, so the oldest row of the window moves up
#define SYSTEM_STRING_FLAG_ROW_OVERFLOW 0x1

// The string index a game state string id maps to when it names no string
#define SYSTEM_STRING_INDEX_NONE 0xFF

// Distance, in VRAM units, between two rendered rows of a string
#define SYSTEM_STRING_LINE_HEIGHT 14

// Bytes one width unit of a row occupies in the glyph buffer: one u16 on each of
// the lineHeight VRAM rows the glyph spread touches
#define SYSTEM_STRING_CHAR_BUFFER_UNIT_BYTES (SYSTEM_STRING_LINE_HEIGHT * 2)

// A row's image rect is this many width units wider than the row it holds
#define SYSTEM_STRING_IMAGE_PAD_WIDTH 3

// The clear tile a string is erased with overhangs its text box: this far left
// and up, and this much wider and taller
#define SYSTEM_STRING_CLEAR_MARGIN_X 7
#define SYSTEM_STRING_CLEAR_MARGIN_Y 5
#define SYSTEM_STRING_CLEAR_PAD_WIDTH 0xD
#define SYSTEM_STRING_CLEAR_PAD_HEIGHT 0xA

// lineOffset value that means no offset
#define SYSTEM_STRING_LINE_OFFSET_NONE 0xFF

// Primitive code of the free-size tile a rendered string's text is erased with
#define SYSTEM_STRING_TILE_CODE 0x60

// The tile's packet length in words past its tag word: the tag, the color/code
// word and the two coordinate/size words
#define SYSTEM_STRING_TILE_TAG_LEN 3

// One entry of the glyph code table: the two bytes that identify a glyph
typedef struct {
    /* 0x0 */ u8 firstByte;
    /* 0x1 */ u8 secondByte;
} SystemGlyphEntry; // Size: 0x2

// Glyph code table (system data bank 0x1B) and the codes it holds
#define SYSTEM_GLYPH_CODE_COUNT 324
#define SYSTEM_GLYPH_CODE_END 0xFFFF
#define SYSTEM_GLYPH_CODE_NOT_FOUND 0x8000

// Height, in VRAM units, of the glyph strip one rendered row of text occupies;
// two character slots share a strip
#define SYSTEM_GLYPH_STRIP_HEIGHT 13

// A rendered row's width is counted in units of this many VRAM units: maxWidth,
// lineWidth and rowWidth are width units, a packet's coordinates are VRAM units
#define SYSTEM_STRING_VRAM_UNITS_PER_WIDTH 4

// Width, in VRAM units, of one texture page: a row's sprites are split into a
// first half up to this and a second half past it
#define SYSTEM_TEXTURE_PAGE_WIDTH 0x100

// Width, in VRAM units, one glyph advances the line
#define SYSTEM_GLYPH_WIDTH_NARROW 2
#define SYSTEM_GLYPH_WIDTH_WIDE 3

// The digits of a number glyph set, then the two codes after them; a set is
// this many codes apart from the next in the glyph table
#define SYSTEM_NUMBER_GLYPH_DIGIT_COUNT 10
#define SYSTEM_NUMBER_GLYPH_MINUS 10
#define SYSTEM_NUMBER_GLYPH_PLUS 11
#define SYSTEM_NUMBER_GLYPH_SET_STRIDE 16

// Slots from the terminator that ends the digits back to the sign slot
#define SYSTEM_NUMBER_GLYPH_SLOT_COUNT (SYSTEM_NUMBER_GLYPH_DIGIT_COUNT + 1)

// Place value of the most significant digit SystemFormatNumberGlyphs takes
// first: the divisor its digit loop starts at
#define SYSTEM_NUMBER_GLYPH_FIRST_DIVISOR 1000000000

// Palette in g_SystemPaletteData: this many colors in one row, in two CLUTs
#define SYSTEM_PALETTE_COLOR_COUNT 32
#define SYSTEM_PALETTE_CLUT_COLOR_COUNT 16

extern void* g_SystemDataFile;
extern void* g_SystemFontFile;
extern SystemDataEntries* g_SystemDataEntries;

extern u8 g_SystemPaletteData[];
extern s16 g_SystemPalette1;
extern s16 g_SystemPalette2;

// Header at the start of the font file. Glyph bitmaps are 0x16 bytes each
// (0x16 * code is how func_80034FFC addresses one) and start at 0x2's offset.
typedef struct {
    /* 0x0 */ u16 unk0;
    /* 0x2 */ u16 glyphDataOffset;
    /* 0x4 */ u16 leadByte;              // first byte of a two-byte code
    /* 0x6 */ u16 doubleByteGlyphOffset; // bias added to a two-byte glyph's address
    /* 0x8 */ u16 narrowGlyphCount;      // this many codes from 0xC draw 2px wide
    /* 0xA */ u16 narrowTrailByteCount;  // trail bytes below this draw 2px wide
    /* 0xC */ u16 singleByteCodeBase;
} SystemFontFileHeader; // Size: 0xE

// Font file metrics, filled in by SystemInitializeFont
extern void* g_SystemFontGlyphData;
extern int g_SystemFontLeadByte;
extern int g_SystemFontDoubleByteGlyphOffset;
extern int g_SystemFontNarrowGlyphCount;
extern int g_SystemFontNarrowTrailByteCount;
extern int g_SystemFontSingleByteCodeBase;

// Scratch buffer the number/glyph converters write to
extern u8 g_SystemGlyphDecodeBuffer[];

// Digit buffer: the digits, then the terminator slot. The sign is written in
// front of the digits, at g_SystemNumberGlyphBuffer[-1].
extern u16 g_SystemNumberGlyphBuffer[];


// One row of a rendered string. SystemStringInit sets the sprites up as free-size
// textured rects (code 0x64) and the rect up for LoadImage, which uploads the
// row's glyphs to it; func_80034888 draws one sprite per render context.
typedef struct {
    /* 0x00 */ SPRT sprt[2][2];  // [render context][first/second half: split at 0x100 VRAM units]
    /* 0x50 */ RECT imageRect;   // VRAM rect the row's glyphs are uploaded to
    /* 0x58 */ s16 rowWidth;  // right edge of the row in units of 4 VRAM units
    /* 0x5A */ u8 paletteIndex;  // picks g_SystemPalette1 or g_SystemPalette2
    /* 0x5B */ u8 unk5B;
    /* 0x5C */ u8 textureV;      // VRAM y of this row's glyphs
    /* 0x5D */ u8 unk5D;
    /* 0x5E */ s16 clut;         // g_SystemPalette1 or g_SystemPalette2
} SystemStringChar; // Size: 0x60

// Free-size tile (code 0x60) whose r,g,b,code word the game writes in one
// store; spelling the colour as setRGB0's three byte stores plus setcode gives
// four sb where the original has one sw (measured: 12 bytes over).
typedef struct {
    /* 0x0 */ u_long tag;      // addr:24, len:8
    /* 0x4 */ u_long colorCode; // r, g, b, primitive code
    /* 0x8 */ s16 x0;
    /* 0xA */ s16 y0;
    /* 0xC */ s16 w;
    /* 0xE */ s16 h;
} SystemStringTile; // Size: 0x10

typedef struct SystemStringNode {
    /* 0x0 */ struct SystemStringNode* pNext;
    /* 0x4 */ void* pData;
} SystemStringNode; // Size: 0x8

// A rendered string: glyph buffer, palette and the stack of data buffers that
// the renderer walks.
typedef struct {
    /* 0x00 */ s16 lineWidth;
    /* 0x02 */ s16 charIndex;
    /* 0x04 */ s16 x;
    /* 0x06 */ s16 y;
    /* 0x08 */ s16 spriteWidth;  // (maxWidth | 1) * 4, the width of a row's sprites
    /* 0x0A */ s16 maxWidth;     // lineWidth wraps here
    /* 0x0C */ s16 maxChars;
    /* 0x0E */ s16 textureY;     // VRAM y the rows' glyph strips start at
    /* 0x10 */ u16 flags;
    /* 0x12 */ s16 imageWidth;   // LoadImage RECT width of a row's glyph strip
    /* 0x14 */ s16 lineHeight;
    /* 0x16 */ s16 scrollRow;   // first row shown; charIndex - scrollRow is the row
    /* 0x18 */ s16 rowCount;    // rows started so far, taken mod maxChars + 1 for the palette
    /* 0x1A */ undefined8 unk1A[2];
    /* 0x1C */ void* pCur;
    /* 0x20 */ void* pPrev;
    /* 0x24 */ undefined8 unk24[4];
    /* 0x28 */ SystemStringChar* pChars;
    /* 0x2C */ void* pCharBuffer;
    /* 0x30 */ DR_MODE drawMode[2];
    /* 0x48 */ SystemStringTile clearTile[2];
    /* 0x68 */ u8 unk68;
    /* 0x69 */ u8 unk69;
    /* 0x6A */ u8 unk6A;
    /* 0x6B */ u8 stopCode;     // why rendering stopped: 1 end of text, 2/3 a stop code
    /* 0x6C */ u8 waiting;      // a wait opcode ran; the next draw consumes it and stops advancing
    /* 0x6D */ undefined8 unk6D;
    /* 0x6E */ u8 lineOffset;
    /* 0x6F */ undefined8 unk6F;
    /* 0x70 */ s32 args[4];      // values the number opcodes format into the text
    /* 0x80 */ s16 stringRef;    // bank in the high byte, entry index in the low byte
    /* 0x82 */ s16 bufferCount;
    /* 0x84 */ s16 waitFrames;   // frames left to wait; 0 while running
    /* 0x86 */ s16 charDelay;    // frames left before the next character
    /* 0x88 */ s16 charDelayReload;
    /* 0x8A */ undefined8 unk8A[2];
    /* 0x8C */ SystemStringNode* pBufferStack;
} SystemString; // Size: 0x90

// The static text object SystemRenderStringEntry renders one entry through,
// and the single row of glyph sprites it uses as that string's char buffer
// (SystemStringInit allocates one instead; this path must not).
extern SystemString g_SystemString;
extern SystemStringChar g_SystemStringChars;
// g_SystemString.pChars, named separately because the typed store comes out 0x28(a0)
// off the live base pointer, 4 bytes short of retail (232 vs 236).
extern void* D_8005A000;

void SystemStringInit(SystemString* pString, s16 vramX, s16 vramY, s16 x, s16 y, s16 maxWidth, s16 maxChars) {
    int i;
    int row;
    int odd;

    pString->x = x;
    pString->flags = 0;
    pString->waitFrames = 0;
    pString->pBufferStack = NULL;
    pString->bufferCount = 0;
    pString->lineHeight = SYSTEM_STRING_LINE_HEIGHT;
    pString->unk68 = 1;
    pString->unk69 = 1;
    pString->maxWidth = maxWidth;
    pString->waiting = 0;
    pString->unk6A = 0;
    pString->unk6D = 0;
    pString->stopCode = 0;
    pString->lineOffset = SYSTEM_STRING_LINE_OFFSET_NONE;
    pString->textureY = vramY;
    pString->y = y;
    pString->maxChars = maxChars;
    pString->maxWidth |= 1;
    pString->spriteWidth = pString->maxWidth << 2;
    pString->imageWidth = pString->maxWidth + SYSTEM_STRING_IMAGE_PAD_WIDTH;

    HeapSetCurrentContentType(HEAP_CONTENT_MES_WORK);
    pString->pChars = HeapAlloc(pString->maxChars * sizeof(SystemStringChar), HEAP_ALLOC_BEST_FIT);
    HeapSetCurrentContentType(HEAP_CONTENT_MES_IMAGE);
    pString->pCharBuffer = HeapAlloc(pString->imageWidth * SYSTEM_STRING_CHAR_BUFFER_UNIT_BYTES, HEAP_ALLOC_BEST_FIT);

    setlen(&pString->clearTile[0], SYSTEM_STRING_TILE_TAG_LEN);
    pString->clearTile[0].colorCode = SYSTEM_STRING_TILE_CODE << 24; // r,g,b = 0, code in the top byte
    setXY0Fast(&pString->clearTile[0], pString->x - SYSTEM_STRING_CLEAR_MARGIN_X, pString->y - SYSTEM_STRING_CLEAR_MARGIN_Y);
    setWHFast(&pString->clearTile[0],
              pString->maxWidth * SYSTEM_STRING_VRAM_UNITS_PER_WIDTH + SYSTEM_STRING_CLEAR_PAD_WIDTH,
              pString->maxChars * pString->lineHeight + SYSTEM_STRING_CLEAR_PAD_HEIGHT);
    SetSemiTrans(&pString->clearTile[0], 1);
    pString->clearTile[1] = pString->clearTile[0];

    for (i = 0; i < pString->maxChars; i++) {
        setXY0Fast(&pString->pChars[i].sprt[0][0], pString->x, pString->y + pString->lineHeight * i);
        setXY0Fast(&pString->pChars[i].sprt[0][1], pString->x + SYSTEM_TEXTURE_PAGE_WIDTH, pString->y + pString->lineHeight * i);
        row = i / 2;
        odd = i & 1;

        setWHFast(&pString->pChars[i].sprt[0][0],
                  pString->spriteWidth > SYSTEM_TEXTURE_PAGE_WIDTH ? SYSTEM_TEXTURE_PAGE_WIDTH
                                                                 : pString->spriteWidth,
                  SYSTEM_GLYPH_STRIP_HEIGHT);
        setWHFast(&pString->pChars[i].sprt[0][1],
                  pString->spriteWidth <= SYSTEM_TEXTURE_PAGE_WIDTH
                      ? 0 : pString->spriteWidth - (SYSTEM_TEXTURE_PAGE_WIDTH - 0x10),
                  SYSTEM_GLYPH_STRIP_HEIGHT);

        setUV0Fast(&pString->pChars[i].sprt[0][0], (vramX & 0x3F) * 4, (vramY + row * SYSTEM_GLYPH_STRIP_HEIGHT) & 0xFF);
        setUV0Fast(&pString->pChars[i].sprt[0][1], (vramX & 0x3F) * 4, (vramY + row * SYSTEM_GLYPH_STRIP_HEIGHT) & 0xFF);

        setSprt(&pString->pChars[i].sprt[0][0]);
        setSprt(&pString->pChars[i].sprt[0][1]);
        setShadeTex(&pString->pChars[i].sprt[0][0], 1);
        setShadeTex(&pString->pChars[i].sprt[0][1], 1);

        pString->pChars[i].sprt[1][0] = pString->pChars[i].sprt[0][0];
        pString->pChars[i].sprt[1][1] = pString->pChars[i].sprt[0][1];

        pString->pChars[i].imageRect.x = vramX;
        pString->pChars[i].imageRect.y = vramY + row * SYSTEM_GLYPH_STRIP_HEIGHT;
        pString->pChars[i].imageRect.w = pString->imageWidth;
        pString->pChars[i].imageRect.h = SYSTEM_GLYPH_STRIP_HEIGHT;
        pString->pChars[i].rowWidth = 0;
        pString->pChars[i].clut = odd ? g_SystemPalette2 : g_SystemPalette1;
        pString->pChars[i].textureV = vramY + row * SYSTEM_GLYPH_STRIP_HEIGHT;
        pString->pChars[i].paletteIndex = odd;
        pString->pChars[i].unk5B = i;
    }

    SetDrawMode(&pString->drawMode[0], 0, 0, GetTPage(0, 0, vramX, vramY), NULL);
    SetDrawMode(&pString->drawMode[1], 0, 0, GetTPage(0, 0, vramX + 0x40, vramY), NULL);
}

// A loaded file/archive header: a count followed by that many offsets, each
// relative to the start of the header.
typedef struct {
    /* 0x0 */ u32 count;
    /* 0x4 */ u32 offsets[1];
} SystemOffsetTable; // Size: 0x8

unsigned int ResolveArchiveEntryPointers(SystemOffsetTable* pTable) {
    u32 i;
    mem_addr base = (mem_addr)pTable;
    for (i = 1; i <= pTable->count; i++) {
        pTable->offsets[i - 1] += base;
    }

    return pTable->count;
}

// Same as ResolveArchiveEntryPointers, but no return value
void ResolveFileEntryPointers(SystemOffsetTable* pTable) {
    u32 i;
    mem_addr base = (mem_addr)pTable;

    for (i = 1; i <= pTable->count; i++) {
        pTable->offsets[i - 1] += base;
    }
}

void* GetSystemFontFile(void) {
    return g_SystemFontFile;
}

void* GetSystemDataFile(void) {
    return g_SystemDataFile;
}

void SystemFreeFont(void) {
    HeapUnpinBlock(g_SystemFontFile);
    HeapFree(g_SystemFontFile);
    g_SystemFontFile = NULL;
}

void SystemFreeData(void) {
    HeapUnpinBlock(g_SystemDataFile);
    HeapFree(g_SystemDataFile);
    g_SystemDataFile = NULL;
}


void SystemInitializeFont(SystemFontFileHeader* pFontFile) {
    u8* pFontBytes;
    int dataOffset;

    if (pFontFile == NULL) {
        HeapSetCurrentContentType(HEAP_CONTENT_NONE);
        return;
    }

    HeapPinBlock(pFontFile);
    g_SystemFontFile = pFontFile;
    g_SystemFontGlyphData = pFontFile;
    // The header words are read through a byte cursor, not as pFontFile->field:
    // as field lvalues gcc hoists all six loads above the two pointer stores and
    // retail interleaves each load with its store (66.5% vs 100%). Six u16
    // locals and a do/while block around them only reach 72.9%.
    pFontBytes = (u8*)pFontFile;
    dataOffset = *(u16*)(pFontBytes + offsetof(SystemFontFileHeader, glyphDataOffset));
    g_SystemFontLeadByte = *(u16*)(pFontBytes + offsetof(SystemFontFileHeader, leadByte));
    g_SystemFontDoubleByteGlyphOffset = *(u16*)(pFontBytes + offsetof(SystemFontFileHeader, doubleByteGlyphOffset));
    g_SystemFontNarrowGlyphCount = *(u16*)(pFontBytes + offsetof(SystemFontFileHeader, narrowGlyphCount));
    g_SystemFontNarrowTrailByteCount = *(u16*)(pFontBytes + offsetof(SystemFontFileHeader, narrowTrailByteCount));
    g_SystemFontSingleByteCodeBase = *(u16*)(pFontBytes + offsetof(SystemFontFileHeader, singleByteCodeBase));
    g_SystemFontGlyphData = pFontBytes + dataOffset;
}

void SystemInitializeData(void* pSystemData) {
    if (pSystemData == 0) {
        HeapSetCurrentContentType(HEAP_CONTENT_NONE);
        return;
    }
    HeapPinBlock(pSystemData);
    g_SystemDataFile = pSystemData;
    g_SystemDataEntries = pSystemData;
    ResolveArchiveEntryPointers(pSystemData);
    g_SystemDataEntries++;
}

void SystemInitialize(void* pSystemFont, void* pSystemData) {
    SystemInitializeFont(pSystemFont);
    SystemInitializeData(pSystemData);
}


void SystemTransferPaletteToVRAM(short xDest, short yDest) {
    RECT dest;
    setRECT(&dest, xDest, yDest, SYSTEM_PALETTE_COLOR_COUNT, 1);
    LoadImage(&dest, &g_SystemPaletteData);
    g_SystemPalette1 = GetClut(xDest, yDest);
    g_SystemPalette2 = GetClut(xDest + SYSTEM_PALETTE_CLUT_COLOR_COUNT, yDest);
}

// A string bank: two header words, then one u16 offset per entry, each
// relative to the start of the bank. The entry itself is the string.
typedef struct {
    /* 0x0 */ u16 unk0;
    /* 0x2 */ u16 unk2;
    /* 0x4 */ u16 offsets[1];
} SystemStringBank; // Size: 0x6

void* GetStringEntry(void* stringData, u32 entry) {
    SystemStringBank* pBank = stringData;
    return (u8*)pBank + pBank->offsets[entry];
}

// One dialog's window size
typedef struct {
    /* 0x0 */ u8 width;
    /* 0x1 */ u8 height;
} DialogDimensions; // Size: 0x2

// Dialog data: a header, then (dimensionOffset entries past it) one
// DialogDimensions per dialog, in dialog order.
typedef struct {
    /* 0x0 */ u16 dimensionOffset;
    /* 0x2 */ u16 unk2;
    /* 0x4 */ u16 unk4;
    /* 0x6 */ DialogDimensions dimensions[1];
} DialogDataHeader; // Size: 0x8

u8 DialogGetWidth(DialogDataHeader* pDialogData, int dialogIndex) {
    DialogDimensions* pDimensions = &pDialogData->dimensions[pDialogData->dimensionOffset] + dialogIndex;
    return pDimensions->width;
}

u8 DialogGetHeight(DialogDataHeader* pDialogData, int dialogIndex) {
    DialogDimensions* pDimensions = &pDialogData->dimensions[pDialogData->dimensionOffset] + dialogIndex;
    return pDimensions->height;
}

// The banks the getters below index are SYSTEM_STRING_BANK_* in system/archive.h
void* GetStringEntryFromBank(int groupIndex, int entryId) {
    return GetStringEntry(g_SystemDataEntries->entries[groupIndex], entryId);
}

void* GetStringEntryFromBank10(int entryId) {
    return GetStringEntry(g_SystemDataEntries->entries[0x10], entryId);
}

void* GetAccessoryName(int entryId) {
    return GetStringEntry(g_SystemDataEntries->entries[SYSTEM_STRING_BANK_ACCESSORY], entryId);
}

void* GetItemName(int entryId) {
    return GetStringEntry(g_SystemDataEntries->entries[SYSTEM_STRING_BANK_ITEM], entryId);
}

void* GetWeaponName(int entryId) {
    return GetStringEntry(g_SystemDataEntries->entries[SYSTEM_STRING_BANK_WEAPON], entryId);
}

void* GetStringEntryFromBank18(int entryId) {
    return GetStringEntry(g_SystemDataEntries->entries[0x18], entryId);
}

void* GetStringEntryFromBank19(int entryId) {
    return GetStringEntry(g_SystemDataEntries->entries[0x19], entryId);
}

void* GetStringEntryFromBank12(int entryId) {
    return GetStringEntry(g_SystemDataEntries->entries[0x12], entryId);
}

void* GetStringEntryFromBank14(int entryId) {
    return GetStringEntry(g_SystemDataEntries->entries[0x14], entryId);
}

void* GetStringEntryFromBank13(int entryId) {
    return GetStringEntry(g_SystemDataEntries->entries[0x13], entryId);
}

void* GetStringEntryFromBank15(int entryId) {
    return GetStringEntry(g_SystemDataEntries->entries[0x15], entryId);
}

void* GetStringEntryFromBank1B(int entryId) {
    return GetStringEntry(g_SystemDataEntries->entries[SYSTEM_STRING_BANK_GLYPH], entryId);
}

void* GetStringEntryFromBank1C(int groupIndex, int entryId) {
    return GetStringEntry(g_SystemDataEntries->entries[0x1C + groupIndex], entryId);
}

void* GetStringEntryFromBank30(int entryId) {
    return GetStringEntry(g_SystemDataEntries->entries[0x30], entryId);
}

void* GetGearAccessoryName(int entryId) {
    return GetStringEntry(g_SystemDataEntries->entries[SYSTEM_STRING_BANK_GEAR_ACCESSORY], entryId);
}

void* GetGearWeaponName(int entryId) {
    return GetStringEntry(g_SystemDataEntries->entries[SYSTEM_STRING_BANK_GEAR_WEAPON], entryId);
}

void* GetStringEntryFromBank34(int entryId) {
    return GetStringEntry(g_SystemDataEntries->entries[0x34], entryId);
}

void SystemDecodeGlyphCodes(u16* pInput) {
    SystemGlyphEntry* pGlyphTable = g_SystemDataEntries->entries[SYSTEM_STRING_BANK_GLYPH];
    u8* pOutput = g_SystemGlyphDecodeBuffer;
    SystemGlyphEntry* pEntry;

    while (*pInput != SYSTEM_GLYPH_CODE_END) {
        // index-first address sum: the typed subscript pGlyphTable[*pInput]
        // emits the commuted addu and measures 99.67%
        pEntry = (SystemGlyphEntry*)((*pInput) * sizeof(SystemGlyphEntry) + (mem_addr)pGlyphTable);
        pInput++;

        if (pEntry->firstByte) {
            *pOutput++ = pEntry->firstByte;
            *pOutput++ = pEntry->secondByte;
        } else {
            *pOutput++ = pEntry->secondByte;
        }
    }

    *pOutput = 0;
}

void SystemDecodeGlyphCodesN(u16* pInput, u8* pOutput, int count) {
    int i;
    SystemGlyphEntry* pGlyphTable = g_SystemDataEntries->entries[SYSTEM_STRING_BANK_GLYPH];
    SystemGlyphEntry* pEntry;

    for(i = count-1; i != -1; i--) {
        pEntry = (SystemGlyphEntry*)((*pInput) * sizeof(SystemGlyphEntry) + (mem_addr)pGlyphTable);
        pInput++;

        if(pEntry->firstByte) {
            *pOutput++ = pEntry->firstByte;
            *pOutput++ = pEntry->secondByte;

        } else {
            *pOutput++ = pEntry->secondByte;
        }
    }

    *pOutput = 0;
}

int SystemFindGlyphCode(u8 firstByte, u8 secondByte) {
    s16 i;
    SystemGlyphEntry* pGlyph = g_SystemDataEntries->entries[SYSTEM_STRING_BANK_GLYPH];

    for (i = 0; i < SYSTEM_GLYPH_CODE_COUNT; i++) {
        if (pGlyph[i].firstByte == firstByte && pGlyph[i].secondByte == secondByte) {
            return i;
        }
    }

    return SYSTEM_GLYPH_CODE_NOT_FOUND;
}

int SystemEncodeGlyphCodes(u8* pInput, u16* pOutput) {
    int c = *pInput++;
    int glyph;
    u8 firstByte;
    u8 secondByte;

    while (c != 0) {
        if (c < g_SystemFontLeadByte) {
            firstByte = 0;
            secondByte = c;
        } else {
            firstByte = c;
            secondByte = *pInput++;
        }
        glyph = SystemFindGlyphCode(firstByte, secondByte);
        *pOutput++ = glyph;

        if ((u16)glyph == SYSTEM_GLYPH_CODE_NOT_FOUND) {
            return -1;
        }

        c = *pInput++;
    }

    return 0;
}

int SystemStringGetUnk6B(SystemString* pString) {
    if (pString->flags & SYSTEM_STRING_FLAG_STOPPED) {
        return pString->stopCode;
    }

    return 0;
}

void SystemFormatNumberGlyphs(int value, int glyphOffset, int flag) {
    u32 divisor = SYSTEM_NUMBER_GLYPH_FIRST_DIVISOR;
    u16* pDigit = g_SystemNumberGlyphBuffer;
    u16* pEnd;
    u16* pScan;
    int i;
    int sign = flag;
    s32 v;

    v = value;
    glyphOffset *= SYSTEM_NUMBER_GLYPH_SET_STRIDE;

    if (sign != 0) {
        if (v >= 0) {
            sign = SYSTEM_NUMBER_GLYPH_PLUS;
        } else {
            v = -v;
            sign = SYSTEM_NUMBER_GLYPH_MINUS;
        }
    }

    for (i = 0; i < SYSTEM_NUMBER_GLYPH_DIGIT_COUNT; i++) {
        pDigit[i] = v / divisor + glyphOffset;
        v %= divisor;
        divisor /= 10;
    }

    pEnd = &g_SystemNumberGlyphBuffer[SYSTEM_NUMBER_GLYPH_DIGIT_COUNT];
    pScan = pEnd - SYSTEM_NUMBER_GLYPH_SLOT_COUNT;
    pEnd[0] = SYSTEM_GLYPH_CODE_END;
    pEnd[-SYSTEM_NUMBER_GLYPH_SLOT_COUNT] = glyphOffset;

    /* pEnd keeps the scan start so the end is re-formed as pEnd + 10 inside
       the loop; hoisting it here makes cse fold it to pEnd - 2 and reorg
       steal it into the bne delay slot. */
    pEnd = pScan;

    if ((glyphOffset & 0xFFF0) == glyphOffset) {
        for (;;) {
            if (pScan == pEnd + SYSTEM_NUMBER_GLYPH_DIGIT_COUNT) {
                goto scanDone;
            }
            pScan++;
            if (*pScan != glyphOffset) {
                goto scanDone;
            }
        }
    }
scanDone:

    if (sign != 0) {
        *--pScan = sign + glyphOffset;
    }

    SystemDecodeGlyphCodes(pScan);
}

void SystemStringSetCurrentData(SystemString* pString, void* pData) {
    void* pOld = pString->pCur;

    pString->pCur = pData;
    pString->pPrev = pOld;
    pString->flags |= SYSTEM_STRING_FLAG_DATA_OVERRIDE;
}

// Parking note, round 445 - all of it measured, not guessed.
// SIZES: retail is 508 instructions (2032 bytes), frame 0x48, cc1 vars=16. This
// body is 512 instructions (2048 bytes), frame 0x40, vars=8 -> 87.71%. The OLD
// note's "521 against retail's 540, NINETEEN short" was wrong: those are objdump
// line counts (label rows + relocations + the 16 jtbl words). Retail is 508 and the
// old body was 521, so it was THIRTEEN TOO LONG. The old note's other point, the
// 8-byte frame, is real: retail's source had two more spilled pseudos.
// FIXED THIS ROUND, in order of what they bought:
// 1. The row block recomputed the char offset once per store (77.74 -> 82.99). A
//    local `index = pString->charIndex` and pChars[index].x five times is retail's
//    shape: it keeps charIndex in t0 across all five stores and reloads only the
//    pChars base, because the sb/sh stores alias the struct. Reading
//    pString->charIndex each time makes gcc reload it after every store.
// 2. The opcode 0 arm was SEMANTICALLY WRONG in the old park (82.99 -> 87.47). It is
//    not `waitFrames = pCur[2]; pCur += 3`. Retail 0x34044: if (flags &
//    DATA_OVERRIDE) { flags &= ~DATA_OVERRIDE; pCur = pPrev + 1; continue; } else
//    { flags |= STOPPED; stopCode = 1; waiting = 1; return; }.
// 3. Case 0x5: retail has ONE SystemStringSetCurrentData per arm (0x342D8) fed by a
//    pData local, and the bridge's GetStringEntry (entries[0x1A], 0) is its own call
//    site (0x34298). Writing it that way is 87.16 / 512; three separate calls is
//    87.47 / 516 and gcc merges two of them into the shared tail. Kept the smaller
//    one: neither links, and 512 is two instructions closer to 508.
// 4. `u16 index`, not s32: retail tests `index < 0x80` with sltiu and s32 gave slti
//    (87.16 -> 87.71, same bytes).
// STILL OPEN: 4 extra instructions. (a) Retail has an `andi 0xFFFF` after the u8 load
// in three places (the opcode test, case 0x1, case 0x5's index) that gcc emits for
// no spelling tried here - it looks like a u8 -> u16 conversion of an int-punned
// load, and the opcode test has an `andi 0xFF` in front of it as well. (b) The
// frame/vars gap above. (c) Register allocation: retail holds pCur in a1 across the
// loop head (lbu a0,0(a1), lbu v1,1(a1)) where this body uses v1, and the case index
// is a3 there vs a1 here. (d) Case 0x9/0xA/0xC: retail sets the two
// SystemFormatNumberGlyphs flag args in the case bodies before the shared tail
// starts, so its tail begins at the index read; assigning them to locals first does
// not reproduce it (gcc folds the constants back - measured, no change).
// TRIED AND REJECTED: count++ placed after the SetCurrentData call (87.73 but 517
// instructions); preset is right (this body 87.71, gcc-2.6.0 87.55, gcc-2.7.2-cdk
// 80.76 - do not re-screen it).
// STILL VALID FROM THE OLD NOTE: the outer dispatch is an if/else chain in the order
// 0, 3, 0xF, 2, 1, draw (as a switch gcc emits a second jump table, 65.28%); the 0xF
// sub-switch is a real 16-case switch in ascending order whose table lands at +0 of
// this unit's .rodata range; `row` must be s32; textureV sums as `row / 2 * 13 +
// textureY` but imageRect.y as `textureY + row / 2 * 13` (opposite addu operand
// order, still open).
// pCur is void* in SystemString (this file's own struct) so the script is read
// through a u8 pointer; retyping pCur would not be safe for the matched neighbours.
//
// ROUND 458, re-measured from the un-parked body: 512 insns / 2048 bytes, 87.71%
// (retail 508 / 2032). Two findings, both measured, one of them a dead end proven:
// A. The `andi 0xFF` + `andi 0xFFFF` pair at the opcode test (0x34034) CANNOT be
//    reached by any cast. cc1_probe.sh over this unit's cc1 (2.7.2): `u8 b = p[0];
//    u16 opcode = b;`, `opcode = p[0] & 0xFF`, `opcode = (u16)(u8)p[0]`, and the
//    same three inside a `for(;;)` loop over `u8*`/`u8**` all fold the range of the
//    lbu and emit NEITHER mask. Retail's pair therefore means the byte's range was
//    UNKNOWN to retail's cc1 - it did not come straight from that lbu - so no
//    spelling of `opcode` alone will produce it. Stop looking there.
// B. A `u8* pScript = pString->pCur;` local at the loop head, used for every read
//    and every `pCur + N` store (lever a-second-pointer-alias-carries-the-reads-
//    retail-names), collapses the body to 483 insns / 1932 bytes = 78.24%: retail
//    demonstrably RE-READS pString->pCur after each struct store (`lw v0,0x1C(s0);
//    addiu v0,v0,3; sw v0,0x1C(s0)` in every arm), so the local is wrong for the
//    increment sites. Only the loop head (pCur held in a1 across the dispatch,
//    `lbu v1,0x1(a1)` for the 0xF sub-opcode) and case 0x2's offset-1 read want one,
//    so a pointer local is not the shape; the residual register tie in (c) above
//    stays open.
// ROUND 555, re-measured from the un-parked body: 512 insns / 2048 bytes, 87.82%
// (retail 508 / 2032, frame 0x48 vs this body's 0x40). Everything in the round-445
// and round-458 notes still holds; only the item below is new.
// NEW, and it matched: the row block's index is its OWN s32 local, not the u16
// `index` the script arms use. Retail loads the field with `lh` (0x246DC) and
// keeps row in a3 with the index in t0; `u16 index = pString->charIndex` makes cc1
// emit `lhu` and swap the two registers. A separate `s32 charIndex` reproduces
// retail's load and roles and takes the whole row block to instruction-exact
// (87.71 -> 87.82). The u16 `index` must stay for the script arms: case 0x5's
// `sltiu` and its andi 0xffff depend on it.
// TRIED THIS ROUND AND REJECTED:
// - a `u8* pScript = pString->pCur` local at the loop head used ONLY for the
//   opcode read and the 0xF sub-opcode read (retail holds pCur in a1 across the
//   dispatch): no change at all, 87.82 / 512. gcc CSEs it back to the field.
// - permuter, 4 min -j 2: base=7507 best=6527 PERMUTER_BETTER, but its edit moved
//   case 0xF's `g_ControllerButtonMappings[pCur[2]]` read AFTER the `pCur += 2`
//   store, i.e. it reads the wrong byte. Wrong code, not ported.
// - cc1_probe with four spellings of the opcode read (unsigned-int:8 bitfield
//   struct, plain byte struct, u8 pointer, bitfield through a byte-pointer cast):
//   none emits the andi 0xFF + andi 0xFFFF pair. Round 458's verdict stands.
// STILL OPEN: 4 instructions over. Retail has EIGHT jal sites to this body's SIX,
// so its cross-jumping kept two GetStringEntry/SetCurrentData sites apart that
// this body merges (case 0x5's bridge call and the number-glyph arms). That, the
// 8-byte frame gap and the loop-head register tie are one problem: retail's source
// had more live pseudos, which is why it spills two more vars and holds pCur in a1.
// ROUND 556, re-measured from the un-parked body: 512 insns / 2048 bytes, 87.82%
// (matches round 555). Then ONE new finding, which closed:
// FIXED, and it matched: firstByte and secondByte are u16 locals, not s32. Retail
// masks both at the SystemGetGlyphWidth use site (0x34500: andi s2,a3,0xffff,
// andi s1,a1,0xffff); s32 locals emit NO mask, which is what the round-555 body was
// missing there (87.82 -> 88.84, 512 -> 513 insns, 2052 bytes). It also brings the
// glyph arms to retail shape (move s1,a1 / move s2,a1 for secondByte/firstByte).
// Note the two masks are the SAME construct as the still-open opcode pair
// (andi 0xff then andi 0xffff) and the case-0xF mapping index (andi v0,a3,0xffff
// before the g_ControllerButtonMappings read): retail masks EVERY u16 use, so one
// cause covers all of them and the five spellings probed in rounds 458/555 never
// reached it.
// TRIED AND REJECTED THIS ROUND: pString->pCur = (u8*)pString->pCur + advance
// (swapped C operands, for retail 0x3457C addu v0,s5,v0): identical 88.84 / 513
// insns / 2052 bytes, no change at all.
// PARKED AT THE STOP RULE: 3 scored runs this round, best 88.84, 5 instructions and
// 20 bytes over with retail frame 0x48 vs 0x40. Everything in the round-445/458/555
// notes below still holds; the gap is the same one problem (retail source had more
// live u16 pseudos, so it spills two more vars and keeps pCur in a1).
// ROUND 632, three scored runs, no new best: still 513 insns / 2052 bytes / 88.84%.
// PRESET IS NOT THE QUESTION: try_flags scores this exact body 88.84 under Default,
// 88.68 under gcc-2.6.0, 81.90 under gcc-2.7.2-cdk and 82.91 at -O3. No gears.toml
// change is wanted here.
// THE FRAME GAP IS NOT A SAVED REGISTER: both bodies save s0-s6 + ra (7 regs, 32
// bytes of saves) and both store exactly one outgoing stack word (0x10(sp),
// func_80034FFC's 5th argument), yet retail's frame is 0x48 with its saves starting
// at 0x28 and this body's 0x40 with them at 0x20. Retail therefore reserves EIGHT
// more bytes of locals/args than this body, and no instruction in its body reads or
// writes them (0x20..0x27). Both also compile the loop's `!= -1` constant into s6
// identically (one `li s6,0x1` in the loop preheader, shared by case 0's two
// 1-stores at 0x34074/0x3407C and the two `== 1` compares at 0x344BC/0x344CC), so
// round 555's read that the extra frame is a hoisted constant is wrong.
// THE RESIDUAL IS CROSS-JUMPING, and that is where the 5 instructions go: retail has
// EIGHT jal sites, this body SIX. Retail keeps case 0x5's SetCurrentData call
// (0x342D8, with `addu a0,s0,zero` already in the `sltiu 0x80` branch's delay slot)
// and case 0x5's GetStringEntry fallback (0x342AC) apart from the shared
// GetStringEntry + SetCurrentData tail (0x34474 / 0x34480) that cases 3, 4, 6, 7, 8
// and 0xF jump to. This body merges both into that one tail, so case 0x5's count++
// lands in the `bnez` delay slot instead of retail's SetCurrentData delay slot
// (0x342DC), pString is not materialised in a0 at the branch, and the loop head ends
// up with opcode in a1 / pCur in a2 where retail has opcode in a3 / pCur in a1 (retail
// keeps a1 == pCur live across the whole dispatch: `lbu v1,1(a1)` for the 0xF
// sub-opcode at 0x34090 and `lbu a1,1(a1)` for the inline glyph's second byte at
// 0x344F8). 343 differing lines, all downstream of that one tie.
// TRIED THIS ROUND AND REJECTED: local DECLARATION order (moved `opcode` to the top
// of the list, for the allocator's pseudo-number tie-break): byte-identical output,
// 88.84 / 2052. Everything else in the round-445/458/555/556 notes stands; the
// 0xFF-then-0xFFFF opcode mask pair still has no spelling (probed five times).
// ROUND 646, re-measured from the un-parked body: 513 insns / 2052 bytes / 88.84%
// (retail 508 / 2032). Two new measurements, neither a find:
// (a) `count++` moved between the pCur store and the SystemFormatNumberGlyphs call in
//     cases 0x9/0xA/0xC (retail schedules the increment into that jal's delay slot,
//     0x343C4, so its source order was store-then-increment): BYTE-IDENTICAL output,
//     88.84 / 513. gcc hoists it to the top of the arm either way (one shared tail).
// (b) `count++` moved to immediately BEFORE case 0x5's SystemStringSetCurrentData
//     (after the if/else chain, not after the call as round 445 tried): 515 insns /
//     2060 bytes / 88.39% - worse, reverted.
// WHERE THE SIX jal SITES REALLY COME FROM: one SystemStringSetCurrentData call in
// this body serves case 0x5's bridge, the 0x9/0xA/0xC glyph arms AND the 0x34480
// tail, and one GetStringEntry serves case 0x5's fallback and the 0x34474 tail, so
// the merge happens in jump optimization over whole call expressions - not in the
// tail's spelling. The three things retail's source keeps apart are the ARGUMENT
// setups (0x342DC `addiu s3,s3,1` in the call's delay slot, 0x343C8
// `lui/addiu a1,%lo(g_SystemGlyphDecodeBuffer)`, 0x34484 `addu a1,v0,zero`), and both
// count++ experiments above prove count++ is not what separates them. The one shape
// not yet tried: give the glyph arms a `void*` local for g_SystemGlyphDecodeBuffer
// (assigned once before the loop) so their `la` cannot fold into the tail's.
// ALSO NEW, equal cost: the loop bottom sits one slot earlier here than in retail.
// Retail 0x34478 puts `addiu s3,s3,-1` in the GetStringEntry jal delay slot and
// `addiu v0,zero,-1` in the j delay slot; this body puts `addu $19,$19,-1` in the j
// delay slot and falls into a shared `li v0,-1`. Both paths are 7 instructions.
// Preset re-confirmed NOT the question: 88.84 Default / 88.68 gcc-2.6.0 / 81.90
// gcc-2.7.2-cdk / 82.91 at -O3. All round-445/458/555/556/632 findings stand.
// ROUND 662: re-measured from the un-parked body 88.84 / 2052 bytes / 513 insns
// (retail 508 / 2032), then TWO edits took it to 90.65 / 2076 / 519 insns and the
// call structure finally EQUALS retail's eight jal sites (GetStringEntry x2,
// SystemStringSetCurrentData x3, SystemFormatNumberGlyphs, SystemGetGlyphWidth,
// func_80034FFC).
// (a) THE UNMERGE, +1.76 points: case 0x5 is written as three separate
//     SystemStringSetCurrentData CALLS, one per arm of its if/else chain, with
//     `count++;` after the chain and no pData local. A pData phi made case 0x5's
//     call site rtx-identical to the shared tail's, so jump.c absorbed it; three
//     call expressions stop that (levers: a-pointer-local-in-one-copy-of-a-
//     twice-written-tail-breaks-the-cross-jump, and the write-the-two-arms-as-two-
//     calls one). 88.84 / 2052 -> 90.60 / 2076 bytes, differing lines 343 -> 307.
// (b) case 0x4 through a `s16 stringRef` local, +0.05: retail loads `lh 128(s0)`
//     (signed field), keeps the raw value in a1 and masks a copy into v1 for the
//     switch; reading it into the u16 `index` made gcc emit `lhu` and drop the a1
//     copy. 90.65 / 2076, differing lines 307 -> 297.
// RESIDUAL, each 1-2 instructions, none tried yet:
//  - the loop head is one instruction SHORT: retail has `andi a3,a0,0xFF` then
//    `andi v1,a3,0xFFFF` (QImode -> HImode -> SImode); this body emits only the
//    second, so `u16 opcode = pCur[0]` is not retail's spelling (a u8 local in
//    between folds away, not measured).
//  - retail's six entry-string arms each end `j tail` + `move a1,a3` (index copied
//    into the argument register, entry address already in a0); this body puts
//    `addu s3,s3,1` in that slot instead, so its count++ sits in the arm while
//    retail keeps count++ at the TOP of the arm.
//  - BIGGEST, and the home of most of the +44 bytes: retail's three glyph arms
//    (0x9/0xA/0xC) jump into a shared block that BEGINS at `lbu a3,2(v0)` (0x343A8),
//    i.e. all three share the index read AND the pCur advance; this body repeats
//    that six-instruction prefix in each arm and only shares from the
//    SystemFormatNumberGlyphs jal onward.
//  - retail's frame is 0x48 / vars 16 against this body's 0x40 / vars 8, and NEITHER
//    body spills anything (only the 5th argument at 0x10(sp)), so the extra 8 bytes
//    are a dead slot, not a local this body is missing.
// Preset NOT the question (already measured 88.68 under gcc-2.6.0, 81.90 under cdk,
// 82.91 at -O3); the jump table is this unit's own, so a full match here would print
// MATCH with jtbl_80018A7C against .rodata and need check_bin.sh to sign it off.
// ROUND 682: re-measured from an UN-PARKED body (90.65 / 2076 / 519 insns, which
// reproduces rounds 662's number) and taken to 93.08 / 2008 bytes / 502 insns
// (retail 508 / 2032). Three finds, all source shape, each measured alone:
// (a) THE GLYPH ARMS SHARE A BLOCK. Written as `sign`/`plus` assignments plus
//     `goto formatNumber`, case 0xC falling into the label, the label reading the
//     index, advancing pCur, formatting and setting the data: that IS retail's
//     0x343A8 block, and it removes 12 of the 16 repeated instructions.
//     90.65 -> 91.77 / 2012.
// (b) case 0xB is `pString->unk6D = ((u8*)pString->pCur)[2];` BEFORE the advance and
//     not through an index local: the store between the two pCur reads stops the CSE
//     and gives retail's double `lw v0,28(s0)` / `lw v1,28(s0)` pair. 91.77 -> 92.73.
// (c) each of the three glyph arms loads the pointer into a `u8* pCur` local BETWEEN
//     the `sign` and the `plus` assignment (retail: `move a1,zero; lw v0,28(s0);
//     j 0x343A8; move a2,zero`), so pCur is live in a register across the dispatch.
//     92.73 -> 93.08 / 2008.
// RESIDUAL IS NOW 6 INSTRUCTIONS, each named and each measured against:
//  - loop head misses retail's `andi a3,a0,0xff` (QImode -> HImode -> SImode). A
//    `u8 opcodeByte` intermediate is BYTE-IDENTICAL (it folds, as the 646 note
//    guessed); `pCur = (u8*)pString->pCur; opcode = pCur[0];` at the head scores
//    93.04 with 246 differing lines (worse, reverted).
//  - case 0x4: retail `lh v1,128(s0); move a1,v1; andi v1,v1,0xff00`, this body
//    `lhu a1,128(s0); andi v1,a1,0xff00`. gcc proves the sign bits are dead (both uses
//    masked) and picks the zero-extending load; the `move` is the allocator keeping the
//    raw value in a1 for the six bank arms. No spelling found that moves it.
//  - cases 0x6/0x7/0x8: retail keeps `addiu s3,s3,1` at the TOP of the arm and puts
//    `move a1,a3` in the `j tail` delay slot; this body puts the increment in the slot.
//    Writing `count++;` first in those three arms is BYTE-IDENTICAL (gcc sinks it).
//  - the 0x9/0xA arms: retail has TWO copies of `lw v0,28(s0); j 0x343A8;
//    move a2,zero`, this body ONE - jump.c cross-jumped the identical 3-instruction
//    suffix of the two arms. (c) is what the arms should look like and it still
//    merged, so the un-merge is not reachable from a `sign`/`plus` spelling. 3 insns.
//  - retail's frame is 0x48 with a dead 8-byte slot at 0x20..0x27; this body's 0x40.
// Preset re-screened on THIS body: gcc-2.7.2-cdk 84.55, so no (Default stands).
// ROUND 703, un-parked and re-measured from round 682's body (93.08 / 2008 / 502 insns,
// confirming it) then taken to 94.03 / 2012 bytes / 503 insns (retail 508 / 2032).
// THE FIND, and it is a live-pseudo count, exactly as round 632 predicted: retail keeps FOUR
// values from the loop head's one byte, so the allocator puts pCur in a1 (ours had it in a2).
// Adding an extra live pseudo that carries the same byte across the dispatch,
// 'byte = pCur[0]; byteValue = byte; opcode = byteValue;' with 'secondByte = byte' in the
// inline-glyph path (retail masks a0 there: andi a1,a0,0xff), flipped the whole downstream
// register set: 93.08 -> 93.64 with 'opcode = load; byte = opcode', then 94.03 with the
// s32 hop in between. pCur now sits in a1 (retail's) and the branch targets' low halves
// line up (112c etc.). NOT realistic C yet: byteValue is a pure copy of byte - the next
// agent should look for the construct that gives the same live-pseudo count honestly.
// WHAT THE LAST TWO INSTRUCTIONS OF THE PAIR REALLY ARE: retail is 'andi a3,a0,0xff' then
// 'andi v1,a3,0xffff' (QImode value of UNKNOWN range -> SImode, then S->H truncation).
// Ours is 'move a0,a2; andi v1,a0,0xffff' - same count, and the move is there BECAUSE the
// s32 hop exists. An explicit '(s32)byte' cast instead of the extra variable folds back to
// 93.08 (byte-identical to the round-682 body), so the extra VARIABLE, not the conversions,
// is what the allocator reacts to. Four spellings of the range-unknown mask were probed in
// rounds 458/555 and none reaches andi 0xff; do not re-probe.
// REMAINING, unchanged: retail's duplicated [lw v0,28(s0)/j/move a2,zero] glyph-arm tail
// (3 insns, jump.c cross-jumped ours; a sign/plus spelling did not stop it in round 682 and
// case-0x4's 'lh v1,128(s0); move a1,v1' vs our 'lhu a1,128(s0)' (the struct field
// stringRef may really be s16 - ours loads lhu, so it is declared u16 here), and the 8-byte
// frame gap (0x48 vs 0x40, dead slot at 0x20..0x27, no instruction touches it).
// Preset re-screened on this body by rounds 682/702: cdk 84.55, 2.6.0 88.68, -O3 82.91.
// ROUND 723: re-measured the un-parked body at 94.03 / 2012 bytes / 503 insns (retail 2032 / 508),
// then recovered retail's FRAME with the dead-array lever (tools/rounds/levers.md
// 'an-unused-local-array-is-...'): adding 'u_long scratch[2];' as the first local takes the
// frame 0x40 -> retail's 0x48 (vars 8 -> 16) and every save offset to retail's (0x28..0x44):
// 94.06% / 2012 / 503, differing lines 229 -> 193, and the whole prologue + first 121
// instructions now match. THAT LEVER IS THE ROUND'S FIND and it is not realistic C yet: retail's
// 16 bytes of vars are dead (nothing touches 0x18..0x27), so the honest source is the 8-byte
// local retail really had - the next agent should look for a used 8-byte local (a RECT-shaped
// temp) that earns the slot instead.
// REMAINING 20 BYTES = 5 INSTRUCTIONS, and they are ALL jump.c identity merges, not registers:
//  (1) the three 0x6/0x7/0x8 arms: retail keeps its own 'addu a1,a3,zero' (index -> arg1) in
//      each arm's j delay slot and 'count++' at the arm top; ours merges the four identical
//      copies (incl. case 0xF) into one block 'move ,' + jal, so the delay slot takes the
//      count++ instead. 2 insns.
//  (2) the 0x9/0x9 arms: retail has TWO copies of [lw v0,28(s0) / j formatNumber / a2=0]; ours
//      cross-jumped them into one shared block. 3 insns. Confirmed this round NOT to be a
//      duplicated-source artifact: writing the formatNumber body out in all three arms (no
//      goto) measures 91.25 / 2080 / 520 - gcc does not merge those bodies, so retail's source
//      did not duplicate them either.
//  (3) tried and dead this round: reordering 'case 0xA' to the end of the switch (92.49 / 201).
// ROUND 733: 94.06 -> 97.00 (2012 -> 2020 bytes, 503 -> 505 insns; retail 2032 / 508, 3 insns left).
// THE FIND: case 0xF's lookup index must go through the u16 local -
// 'index = pCur[2]; pCur += 2; count++; GetStringEntry(entries[0x31], g_ControllerButtonMappings[index])'
// instead of 'index = g_ControllerButtonMappings[pCur[2]]'. Retail masks the byte first
// ('andi v0,a3,0xFFFF' before 'addu at,at,v0'), because the index EXPRESSION is u16 there;
// ours had no mask at all. Routing it through 'index' earns retail's andi and re-arranges the
// whole arm set (2012 -> 2020 bytes). Generalises: the mask in front of a table index is
// decided by the type of the index expression, not by the array element type.
// 'count++;' first in the 0x6/0x7/0x8 arms is byte-identical again on THIS body (2020 / 505),
// so sched2 and not the source order decides where count++ lands.
// REMAINING 3 insns, one per 0x6/0x7/0x8 arm: retail keeps 'addiu s3,s3,1' at the arm top and
// its own 'addu a1,a3,zero' in the j delay slot (3 insns/arm); ours sinks count++ into that
// delay slot and hoists the a1 copy into the shared 'jal GetStringEntry' block (2 insns/arm).
// case 0xF now loads a1 straight from the lookup (retail's shape), so the hoist is purely the
// three arms agreeing on the value. Not reachable by reordering count++.
// Preset re-screen on THIS body: gcc-2.6.0 96.83, gcc-2.7.2-cdk 86.82 - Default stands.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/system", func_80033DF0);
#else
void func_80033DF0(SystemString* pString) {
    u_long scratch[2];
    s32 count;
    u16 index;
    u16 firstByte;
    u16 secondByte;
    s32 advance;
    u16 width;
    u16 opcode;
    u8 byte;
    s32 byteValue;
    s32 row;
    s32 charIndex;
    s16 stringRef;
    void* pData;
    s32 sign;
    s32 plus;
    u8* pCur;

    count = pString->unk69;

    // The line is full: move to the next row of the window
    if (pString->lineWidth > pString->maxWidth) {
        pString->lineWidth = 0;
        pString->charIndex++;
        pString->rowCount++;

        if (pString->charIndex >= pString->maxChars) {
            pString->charIndex = 0;
            pString->flags |= SYSTEM_STRING_FLAG_ROW_OVERFLOW;
        }

        if (pString->flags & SYSTEM_STRING_FLAG_ROW_OVERFLOW) {
            pString->pChars[pString->scrollRow].rowWidth = 0;
            pString->scrollRow++;

            if (pString->scrollRow >= pString->maxChars) {
                pString->scrollRow = 0;
            }
        }

        row = pString->rowCount % (pString->maxChars + 1);
        charIndex = pString->charIndex;
        pString->pChars[charIndex].textureV = row / 2 * SYSTEM_GLYPH_STRIP_HEIGHT + pString->textureY;
        pString->pChars[charIndex].clut = (row & 1) ? g_SystemPalette2 : g_SystemPalette1;
        pString->pChars[charIndex].paletteIndex = row & 1;
        pString->pChars[charIndex].unk5B = row;
        pString->pChars[charIndex].imageRect.y = pString->textureY + row / 2 * SYSTEM_GLYPH_STRIP_HEIGHT;
    }

    if (pString->waiting != 0) {
        pString->waiting = 0;
        pString->flags &= ~SYSTEM_STRING_FLAG_BUFFER_POP;
        return;
    }

    while (--count != -1) {
        byte = ((u8*)pString->pCur)[0];
        byteValue = byte;
        opcode = byteValue;

        if (opcode == 0x0) {
            // end of the entry: go back to the data the override replaced, or stop
            if (pString->flags & SYSTEM_STRING_FLAG_DATA_OVERRIDE) {
                pString->flags &= ~SYSTEM_STRING_FLAG_DATA_OVERRIDE;
                pString->pCur = (u8*)pString->pPrev + 1;
                continue;
            }

            pString->flags |= SYSTEM_STRING_FLAG_STOPPED;
            pString->stopCode = 1;
            pString->waiting = 1;
            return;
        } else if (opcode == 0x3) {
            // end of the entry
            pString->stopCode = 3;
            pString->flags |= SYSTEM_STRING_FLAG_STOPPED;
            pString->pCur = (u8*)pString->pCur + 1;
            return;
        } else if (opcode == 0xF) {
            switch (((u8*)pString->pCur)[1]) {
            case 0x0: // end of the entry: wait, then resume after these three bytes
                pString->waitFrames = ((u8*)pString->pCur)[2];
                pString->pCur = (u8*)pString->pCur + 3;
                return;
            case 0x1: // set the delay one glyph is drawn with
                index = ((u8*)pString->pCur)[2];

                if (index != 0) {
                    count += index;
                    pString->unk6A = pString->unk68;
                    pString->unk68 = index;
                    pString->unk69 = index;
                } else {
                    pString->unk68 = pString->unk6A;
                    pString->unk69 = pString->unk6A;
                    pString->unk6A = 0;
                }

                pString->pCur = (u8*)pString->pCur + 3;
                break;
            case 0x2: // end of the entry: wait, then resume after these three bytes
                pString->waitFrames = ((u8*)pString->pCur)[2];
                pString->pCur = (u8*)pString->pCur + 3;
                pString->waiting = 1;
                return;
            case 0x3: // render a string of the bank the next byte names
                index = ((u8*)pString->pCur)[2];
                secondByte = ((u8*)pString->pCur)[3];
                count++;
                pString->pCur = (u8*)pString->pCur + 3;
                SystemStringSetCurrentData(pString, GetStringEntry(g_SystemDataEntries->entries[index], secondByte));
                break;
            case 0x4: // render the string stringRef names
                stringRef = pString->stringRef;
                pString->pCur = (u8*)pString->pCur + 1;

                switch (stringRef & 0xFF00) {
                case 0x000:
                    SystemStringSetCurrentData(
                        pString, GetStringEntry(g_SystemDataEntries->entries[SYSTEM_STRING_BANK_ITEM], stringRef & 0xFF));
                    break;
                case 0x100:
                    SystemStringSetCurrentData(
                        pString, GetStringEntry(g_SystemDataEntries->entries[SYSTEM_STRING_BANK_WEAPON], stringRef & 0xFF));
                    break;
                case 0x200:
                    SystemStringSetCurrentData(pString, GetStringEntry(g_SystemDataEntries->entries[SYSTEM_STRING_BANK_ACCESSORY],
                                                                      stringRef & 0xFF));
                    break;
                case 0x300:
                    SystemStringSetCurrentData(pString, GetStringEntry(g_SystemDataEntries->entries[SYSTEM_STRING_BANK_GEAR_WEAPON],
                                                                      stringRef & 0xFF));
                    break;
                case 0x400:
                    SystemStringSetCurrentData(pString, GetStringEntry(g_SystemDataEntries->entries[SYSTEM_STRING_BANK_GEAR_ACCESSORY],
                                                                      stringRef & 0xFF));
                    break;
                }
                break;
            case 0x5: // render one of the game state's strings
                index = ((u8*)pString->pCur)[2];
                pString->pCur = (u8*)pString->pCur + 2;

                if (index < 0x80) {
                    SystemStringSetCurrentData(pString, &g_GameState.strings[index]);
                } else if (((u8*)&g_GameState.fieldScriptMemory[0x1C2])[index] == SYSTEM_STRING_INDEX_NONE) {
                    SystemStringSetCurrentData(pString, GetStringEntry(g_SystemDataEntries->entries[0x1A], 0));
                } else {
                    SystemStringSetCurrentData(
                        pString, &g_GameState.strings[((u8*)&g_GameState.fieldScriptMemory[0x1C2])[index]]);
                }

                count++;
                break;
            case 0x6: // render a string of the weapon bank
                count++;
                index = ((u8*)pString->pCur)[2];
                pString->pCur = (u8*)pString->pCur + 2;
                SystemStringSetCurrentData(pString,
                                           GetStringEntry(g_SystemDataEntries->entries[SYSTEM_STRING_BANK_WEAPON], index));
                break;
            case 0x7: // render a string of bank 0x18
                count++;
                index = ((u8*)pString->pCur)[2];
                pString->pCur = (u8*)pString->pCur + 2;
                SystemStringSetCurrentData(pString, GetStringEntry(g_SystemDataEntries->entries[0x18], index));
                break;
            case 0x8: // render a string of bank 0x19
                count++;
                index = ((u8*)pString->pCur)[2];
                pString->pCur = (u8*)pString->pCur + 2;
                SystemStringSetCurrentData(pString, GetStringEntry(g_SystemDataEntries->entries[0x19], index));
                break;
            case 0x9: // draw one of the string's numbers
                sign = 0;
                pCur = (u8*)pString->pCur;
                plus = 0;
                goto formatNumber;
            case 0xA: // draw one of the string's numbers, with a sign
                sign = 1;
                pCur = (u8*)pString->pCur;
                plus = 0;
                goto formatNumber;
            case 0xB: // set the offset a row is drawn at
                pString->unk6D = ((u8*)pString->pCur)[2];
                pString->pCur = (u8*)pString->pCur + 2;
                break;
            case 0xC: // draw one of the string's numbers, with a plus sign
                sign = 1;
                pCur = (u8*)pString->pCur;
                plus = 1;
            formatNumber:
                index = pCur[2];
                count++;
                pString->pCur = pCur + 2;
                SystemFormatNumberGlyphs(pString->args[index], sign, plus);
                SystemStringSetCurrentData(pString, g_SystemGlyphDecodeBuffer);
                break;
            case 0xD: // end of the entry: wait on the upload before going on
                pString->waitFrames = ((u8*)pString->pCur)[2];
                pString->pCur = (u8*)pString->pCur + 3;
                pString->waiting = 1;
                pString->flags |= SYSTEM_STRING_FLAG_WAITING;
                return;
            case 0xE: // set the delay between two glyphs
                index = ((u8*)pString->pCur)[2];
                pString->unk6A = pString->unk68;
                pString->unk68 = 1;
                pString->unk69 = 1;
                pString->pCur = (u8*)pString->pCur + 3;
                pString->charDelayReload = index;
                pString->charDelay = index;
                return;
            case 0xF: // render the string a button's name comes from
                index = ((u8*)pString->pCur)[2];
                pString->pCur = (u8*)pString->pCur + 2;
                count++;
                SystemStringSetCurrentData(pString,
                                           GetStringEntry(g_SystemDataEntries->entries[0x31], g_ControllerButtonMappings[index]));
                break;
            }
        } else if (opcode == 0x2) {
            // stop, and let the caller decide what to do with the string
            pString->stopCode = 2;
            pString->flags |= SYSTEM_STRING_FLAG_STOPPED | SYSTEM_STRING_FLAG_UPLOAD_HOLD;
            pString->pCur = (u8*)pString->pCur + 1;

            if (((u8*)pString->pCur)[0] == 1) {
                pString->pCur = (u8*)pString->pCur + 1;
            }

            return;
        } else if (opcode == 0x1) {
            // the line is full whatever is left of it: wrap on the next call
            pString->lineWidth = 100;
            pString->pCur = (u8*)pString->pCur + 1;
            return;
        } else {
            // any other byte is a glyph code
            advance = 1;

            if (opcode < g_SystemFontLeadByte) {
                firstByte = 0;
                secondByte = byte;
            } else {
                firstByte = opcode;
                secondByte = ((u8*)pString->pCur)[1];
                advance = 2;
            }

            width = SystemGetGlyphWidth(firstByte, secondByte);

            // The glyph does not fit on this line: the wrap happens on the next call
            if (pString->maxWidth < pString->lineWidth + width) {
                pString->lineWidth += width;
                return;
            }

            func_80034FFC(firstByte, secondByte, (u16*)pString->pCharBuffer + pString->lineWidth, pString->imageWidth,
                          pString->pChars[pString->charIndex].paletteIndex);
            pString->pCur = advance + (u8*)pString->pCur;
            pString->lineWidth += width;
            pString->pChars[pString->charIndex].rowWidth = pString->lineWidth;
        }
    }
}
#endif

















void SystemStringClearStateFlags(SystemString* pString) {
    pString->flags &= ~SYSTEM_STRING_FLAG_STOPPED;

    if (pString->flags & SYSTEM_STRING_FLAG_WAITING) {
        pString->waitFrames = 0;
        pString->waiting = 0;
        pString->flags &= ~SYSTEM_STRING_FLAG_WAITING;
    }
}

void SystemStringResetIfIdle(SystemString* pString) {
    if (pString->waitFrames == 0) {
        pString->waiting = 0;
        pString->flags &= SYSTEM_STRING_FLAG_PERSISTENT;
    }
}

void SystemStringFreeBufferStack(SystemString* pString) {
    SystemStringNode* pNode;
    SystemStringNode* pOld;

    if (pString->waitFrames != 0) {
        return;
    }

    pNode = pString->pBufferStack;

    while (pNode != NULL) {
        pOld = pNode;
        pNode = pNode->pNext;
        HeapFree(pOld);
    }

    pString->pBufferStack = NULL;
    pString->bufferCount = 0;
}

void SystemStringReset(SystemString* pString) {
    pString->waiting = 0;
    pString->waitFrames = 0;
    pString->flags &= SYSTEM_STRING_FLAG_PERSISTENT;
    SystemStringFreeBufferStack(pString);
}

void SystemStringFree(SystemString* pString) {
    SystemStringReset(pString);
    HeapFree(pString->pChars);
    HeapFree(pString->pCharBuffer);
}

int SystemStringPushBuffer(SystemString* pString, void* pData) {
    SystemStringNode* pCur = pString->pBufferStack;
    SystemStringNode* pNode;

    pString->bufferCount++;
    HeapSetCurrentContentType(HEAP_CONTENT_MES_CUE);
    pNode = HeapAlloc(sizeof(SystemStringNode), HEAP_ALLOC_BEST_FIT);
    pNode->pData = pData;
    pNode->pNext = NULL;

    if (pCur == NULL) {
        pString->pBufferStack = pNode;
        return pString->bufferCount;
    }

    while (pCur->pNext != NULL) {
        pCur = pCur->pNext;
    }

    pCur->pNext = pNode;

    return pString->bufferCount;
}

int SystemStringGetColumnOffset(SystemString* pString) {
    return pString->x + pString->lineWidth * SYSTEM_STRING_VRAM_UNITS_PER_WIDTH;
}

int SystemStringGetRowOffset(SystemString* pString) {
    int row = pString->charIndex - pString->scrollRow;

    if (row < 0) {
        row = pString->maxChars - 1;
    }

    return pString->y + row * pString->lineHeight;
}

void SystemStringSetColor(SystemString* pString, u8 red, u8 green, u8 blue) {
    SystemStringChar* pChar;
    int i;

    for (i = 0; i < pString->maxChars; i++) {
        pChar = &pString->pChars[i];

        pChar->sprt[1][1].r0 = red;
        pChar->sprt[1][0].r0 = red;
        pChar->sprt[0][1].r0 = red;
        pChar->sprt[0][0].r0 = red;
        pChar->sprt[1][1].g0 = green;
        pChar->sprt[1][0].g0 = green;
        pChar->sprt[0][1].g0 = green;
        pChar->sprt[0][0].g0 = green;
        pChar->sprt[1][1].b0 = blue;
        pChar->sprt[1][0].b0 = blue;
        pChar->sprt[0][1].b0 = blue;
        pChar->sprt[0][0].b0 = blue;
    }
}

void SystemStringSetLineOffset(SystemString* pString, u8 value) {
    pString->lineOffset = value;
}

void SystemStringClearLineOffset(SystemString* pString) {
    pString->lineOffset = SYSTEM_STRING_LINE_OFFSET_NONE;
}

// Width, in the units a row's width is counted in (4 VRAM units), at which the
// row's glyphs cross from the first texture page into the second
#define SYSTEM_STRING_PAGE_SPLIT_WIDTH 0x40

// A rendered string's flag bits that this unit only sets and clears
#define SYSTEM_STRING_FLAG_WRAPPED 0x20     // the row wrapped: relayout from the top
#define SYSTEM_STRING_FLAG_PALETTE_DOUBLE 0x100 // the palette holds two codes per glyph
#define SYSTEM_STRING_FLAG_UPLOAD_WAIT 0x10 // an upload is in flight a frame longer

// AddPrim inlined: the clear tile goes into the ordering table through the
// two-word link below, the row sprites through func_80031798 and the draw mode
// through the AddPrim function itself.
#define SystemLinkPrim(pOt, pPrim)                                                             \
    (*(u_long*)(pPrim) = (*(u_long*)(pPrim) & 0xFF000000) | (*(u_long*)(pOt) & 0xFFFFFF),       \
     *(u_long*)(pOt) = (*(u_long*)(pOt) & 0xFF000000) | ((u_long)(pPrim) & 0xFFFFFF))

extern void func_80031798(void* pOt, void* pPrim);


// 99.97%, 1572 bytes / 393 instructions - retail's EXACT size, instruction count,
// schedule AND register map. The residual is TWO instructions that differ only in
// their addressing form: retail reads and writes the tile word as `lw/sw a0,72(a3)`
// (base `a3` = pString + context*0x10, the array's 0x48 folded into the
// displacement), where this body goes through the `pTileWord` local and so gets
// `lw/sw a0,0(a1)` (a1 = the same address, materialised).
// - ROUND 597: READING THE TILE WORD THROUGH THE POINTER BETWEEN THE TWO set*Fast
//   CALLS IS THE SCHEDULE FIX, and it also hands back retail's register map (offset
//   a1, mask a2, base a3, word a0, 0xFF000000 v1): `pTileWord = (u_long*)&
//   pString->clearTile[context]; setXY0Fast(...); tag = *pTileWord; setWHFast(...);
//   *pTileWord = (tag & 0xFF000000) | (*(u_long*)pOt & 0xFFFFFF);` measures 98.03 ->
//   99.97 with 34 -> 4 differing lines. BOTH the load and the store have to go
//   through the pointer: pointer load + typed store is 99.87 / 18 lines with the base
//   in `$a2`, typed load + pointer store 98.65 / 34. The cost is the addressing form
//   above - cse gives the mem the pointer's register where retail kept base+offset
//   and used the materialised address only for the OT mask. Every spelling that keeps
//   base+offset (`pString->clearTile[context].tag`, a `mem_addr` local holding the
//   mask's address, `pTileWord[0]`) drops the schedule back to 98.0x, so the two
//   halves are one trade-off, not two residuals. Permuter from the 99.97 body, 3 min
//   / 1985 iterations: base=20 best=20, nothing found.
// - THE 98.99 BODY THIS REPLACED (pTileWord assigned first, the tag read only inside
//   the store statement) put the `lui 0xff00` in the `mult` window and the word load
//   (`lw v1,0(a0)`) after the or chain, 34 differing lines; two earlier permuter runs
//   (525 -> 485 on its own metric, no objdiff gain) found no better schedule and the
//   second find measured 98.75, rejected.
// - THE 2-INSTRUCTION GAP THAT HELD THIS AT 97.26 IS CLOSED BY AN EMPTY
//   `do { } while (0);` BETWEEN THE unk69 STORE AND THE `if (flags & 0x40)` TEST: the
//   loop note is a basic-block boundary, so sched2 can no longer steal the flags
//   `lhu 0x10(s0)` into the preceding block's `lbu` delay slot. 97.26 -> 97.93 and
//   retail's 393 instructions. A volatile lvalue does NOT work (measured,
//   byte-identical at 97.26) - the empty loop is the barrier.
// - THE FOUR `addu v1,s2,v1` SITES (the `code |= 1` / `&= ~1` flag writes) WANT THE
//   CONTEXT TERM FIRST IN THE SOURCE SUM: addressing the row through a
//   SystemStringChar view whose address is `context * sizeof(sprt row) +
//   (u32)&pChars[row]` emits retail's operand order where the plain
//   `pChars[row].sprt[context][1].code` subscript canonicalises index-first
//   (97.93 -> 98.03). Retail has BOTH orders in this function - the sprite stores at
//   0x34B2C are index-first, these flag writes at 0x34AA0 are not - so it is per
//   site, and only the flags needed the flip.
// - THE TAIL'S TILE-WORD POINTER LOCAL IS THE PERMUTER'S FIND (base 905 -> 525):
//   assigning `pTileWord = (u_long*)&pString->clearTile[context]` and reading the tag
//   through it moves the load to the position retail has; 98.03 -> 98.99.
// - ROUND 473 RE-MEASURED THE THREE REALISTIC SPELLINGS OF THE LINK, all
//   98.03% / 1572 / 393 with the SAME 34 differing lines: `SystemLinkPrim(pOt,
//   &pString->clearTile[context])` (the macro above), the same with `.tag`, and two
//   statements with a `u_long tag` local (copy-propagated away). They put the tag
//   load at base+offset (`lw v1,72(a2)`) as retail has it, but then sched2 puts the
//   `lui 0xff00` in the mult window instead of the load and the whole a-register
//   map rotates one step (base a2, addr a0, mask a3, word v1 against retail's a3,
//   a1, a2, a0). So the pTileWord local below is worth 0.96% for its SCHEDULE, not
//   its spelling; any realistic rewrite has to recover that schedule first.
// - ROUND 548: A NAMED `pOtLink = pOt[0] & 0xFFFFFF;` LOCAL IS A PARTIAL RECOVERY OF
//   THAT SCHEDULE IN A REALISTIC SPELLING (round-473's three spellings were 98.03):
//   it takes the typed body to 98.51% / 1572 / 393 with 36 differing lines, keeping
//   retail's tag load shape (`lw v0,72(a2)` at base+offset) while moving the
//   `0xFF000000` `lui` later than the un-named form does; still not retail's window
//   (`lui a1,0xff00` early, tag load after the `sw v0,84(a2)`). Combining it with the
//   `pTileWord` local below measures the same 98.99 as `pTileWord` alone but with 36
//   differing lines instead of 34, so the plain `pTileWord` body is kept. Two more
//   permuter runs from the 98.51 body: the first is the `pOtLink` find, the second
//   (base 730 -> 567) proposes `tag = 0xFF000000; tag = (tag & tag) | pOtLink;` which
//   DELETES the tile's tag bits - wrong code, rejected, so no further permuter run.
//   A `do { } while (0)` around only the two link stores (base `$a3`) measures 32
//   differing lines but 96.66%: the whole mult window empties and reorg refills it.
// - ROUND 554, TWO MORE SPELLINGS OF THE LINK, both below the pTileWord body: taking
//   the OT mask's address from the tile pointer as well (`pTileWord[0] = ...` and
//   `(u_long)pTileWord & 0xFFFFFF`) measures 98.50% / 1572 / 393 with 40 differing
//   lines - the mask `lui` then lands AFTER `sw v0,84(a2)` (retail has it just
//   before) and `t0` is lost to `a3` at the two row stores; the `.tag` store plus a
//   named address local for the OT mask measures 98.03% / 1572 / 393 / 34 lines, so
//   naming the address does not buy back what the tile POINTER local buys. The
//   residual is unchanged: which instruction fills the `mult` window.
// - A `do { } while (0)` AROUND ONLY THE LINK puts the base in `$a3` (retail's) but
//   the block boundary also keeps the mask `lui/ori` and the address out of the mult
//   window: one load-delay nop appears, 394 insns / 1576 bytes, 96.87%. Around all
//   three clear-tile statements: base back in `$a2`, 393 / 1572, 98.31%. Retail needs
//   the base in `$a3` AND the hoist, i.e. no boundary, which is what the pTileWord
//   body gets apart from the window's two occupants.
// - THE REGISTER MAP IS RETAIL'S: s1 = row*0x60 (the derived giv), s2 =
//   context*0x28, s3 = row, s4 = i - that follows from the reset loop counting with
//   `row` (a local `j` there mirrors s3/s4).
// - STILL VALID FROM THE EARLIER NOTE: no pChar/pSprite locals (retail re-reads
//   pChars for every store and re-forms the sprite address each time); the row-reset
//   loop counts with `row` itself (that is what puts row in s3 and i in s4); the
//   buffer pop needs `pNode = pString->pBufferStack;` first; the unk6A block needs
//   the second `unk69` store; the frame is 0x80; loop 2's width clamp must stay an
//   if/else (a ternary costs 0.99%).
// - ROUND 598 RE-ATTACKED THE "cse hands the mem the pointer's register" CLAIM BY
//   FORCING THE STRUCT BASE TO STAY LIVE: three more bodies, all 98.03% / 1572 / 393
//   with 34 differing lines, so the claim holds. (a) both tag accesses typed
//   (`pString->clearTile[context].tag`, no pointer local) and (b) the same with
//   `pTileWord` assigned after setXY0Fast and used only by the OT mask both put the
//   load at retail's base+offset shape (`lw v1,72(a1)`) but place the tag LOAD after
//   the `lui 0xff00` instead of in the mult window, and rotate the a-register map one
//   step (base a1, addr a0, mask a3, word v1 against retail's a3, a1, a2, a0). A
//   pointer whose only consumer is the mask does not hoist the address computation
//   either - sched still places `addiu a0,a0,72` / `addu a0,s0,a0` after the mult
//   window, so keeping the base live buys nothing.
// - MECHANISM (why the two halves really are one trade): the load's placement is
//   decided by whether its ADDRESS is a fresh pseudo. With the tile pointer local
//   (`pTileWord` then, `pTile` in the parked body - the typing changes nothing here)
//   the address
//   chain `addiu a1,a1,72` / `addu a1,s0,a1` is defined inside the mult window and
//   the load lands right after it (retail's slots); with the folded base+0x48
//   operand the address is free, sched places the load as late as possible (right
//   before the and/or chain), AND the allocator gives that late word `$v1`, which
//   `mult v1,v0` reads - so even a hoist is then illegal. Retail has base+0x48 with
//   its word in `$a0`, i.e. both at once; no body reached it, and a 3-minute
//   permuter from the 99.97 body was already flat (base=20 best=20).
// - ROUND 608: THE PARKED BODY IS NOW A TYPED SPELLING - `SystemStringTile* pTile`
//   in place of the `u_long* pTileWord` cast - and it measures the SAME 99.97% / 1572
//   bytes / 393 insns with the same 4 differing lines, so the cast bought nothing and
//   is gone. Re-measured from this spelling: the FULLY typed body (no pointer local,
//   `pString->clearTile[context].tag` for both the load and the store, the mask's
//   address re-formed) is 98.02% / 1572 / 393 with 34 differing lines - retail's
//   `72(a3)` addressing WITH the a-register map mirrored one step (base a1, addr a0,
//   mask a3, 0xff00 a2 against retail's a3, a1, a2, v1) and the tag load sunk below
//   the `or v0,v0,v1` chain, i.e. the same trade-off the note above records, not a
//   new residual. Preset screens on the parked body: gcc-2.7.2-cdk 95.81, `-O3`
//   99.97 (the -O2 body exactly), `-G0` compile-failed, so the preset is not it.
//   Permuter from THIS body, 3 min / 1192 iterations: base=20 best=20, flat (the
//   pTileWord body was flat too, over 1985 iterations).
// PARKED 99.97% / 1572 bytes / 393 insns (retail's exact size, count and register map): the only residual is the tile word's addressing form, 0(a1) here against retail's 72(a3).
#ifndef NON_MATCHING
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/system", func_80034888);
#else
void func_80034888(SystemString* pString, u_long* pOt, int context) {
    SystemStringNode* pNode;
    SystemStringTile* pTile;
    u_long tag;
    int i;
    int row;

    if (!(pString->flags & SYSTEM_STRING_FLAG_BUFFER_POP)) {
        if (pString->bufferCount == 0) {
            return;
        }

        pNode = pString->pBufferStack;
        pString->pCur = pNode->pData;
        pString->pBufferStack = pString->pBufferStack->pNext;
        HeapFree(pNode);

        pString->bufferCount--;
        pString->flags = (pString->flags & SYSTEM_STRING_FLAG_PERSISTENT) | 0x24;
        if (pString->unk6A != 0) {
            pString->unk68 = pString->unk6A;
            pString->unk69 = pString->unk6A;
            pString->unk6A = 0;
        }
        pString->unk69 = pString->unk68;
        pString->charDelayReload = 0;
        pString->charDelay = 0;
    }

    pString->unk69 = (pString->flags & SYSTEM_STRING_FLAG_PALETTE_DOUBLE) ? pString->unk68 * 3 : pString->unk68;
    do {
    } while (0);

    if (pString->flags & SYSTEM_STRING_FLAG_UPLOAD_HOLD) {
        if (!(pString->flags & SYSTEM_STRING_FLAG_STOPPED)) {
            pString->flags = (pString->flags & ~SYSTEM_STRING_FLAG_UPLOAD_HOLD) | SYSTEM_STRING_FLAG_WRAPPED;
        }
    }

    if (pString->flags & SYSTEM_STRING_FLAG_WRAPPED) {
        pString->scrollRow = 0;
        pString->rowCount = 0;
        pString->charIndex = 0;
        pString->lineWidth = 0;
        pString->pChars[0].textureV = pString->textureY;
        pString->pChars[0].clut = g_SystemPalette1;
        pString->pChars[0].paletteIndex = 0;
        pString->pChars[0].imageRect.y = pString->textureY;
        for (row = 0; row < pString->maxChars; row++) {
            pString->pChars[row].rowWidth = 0;
        }
        pString->flags &= ~(SYSTEM_STRING_FLAG_WRAPPED | 0x1);
    }

    row = pString->scrollRow;
    for (i = 0; i < pString->maxChars; i++) {
        if (row >= pString->maxChars) {
            row = 0;
        }

        if (pString->lineOffset != i) {
            ((SystemStringChar *)(context * sizeof(pString->pChars[0].sprt[0]) + (u32)&pString->pChars[row]))->sprt[0][1].code |= 1;
        } else {
            ((SystemStringChar *)(context * sizeof(pString->pChars[0].sprt[0]) + (u32)&pString->pChars[row]))->sprt[0][1].code &= ~1;
        }

        // The second half of the row is only drawn when the row is wider than
        // one texture page
        if (pString->pChars[row].rowWidth > SYSTEM_STRING_PAGE_SPLIT_WIDTH) {
            pString->pChars[row].sprt[context][1].v0 = pString->pChars[row].textureV;
            pString->pChars[row].sprt[context][1].clut = pString->pChars[row].clut;
            pString->pChars[row].sprt[context][1].y0 = pString->y + pString->lineHeight * i;
            pString->pChars[row].sprt[context][1].w =
                (pString->pChars[row].rowWidth - SYSTEM_STRING_PAGE_SPLIT_WIDTH) * 4;
            func_80031798(pOt, &pString->pChars[row].sprt[context][1]);
        }
        row++;
    }

    AddPrim(pOt, &pString->drawMode[1]);

    row = pString->scrollRow;
    for (i = 0; i < pString->maxChars; i++) {
        if (row >= pString->maxChars) {
            row = 0;
        }

        if (pString->lineOffset != i) {
            ((SystemStringChar *)(context * sizeof(pString->pChars[0].sprt[0]) + (u32)&pString->pChars[row]))->sprt[0][0].code |= 1;
        } else {
            ((SystemStringChar *)(context * sizeof(pString->pChars[0].sprt[0]) + (u32)&pString->pChars[row]))->sprt[0][0].code &= ~1;
        }

        // The first half of a row is a whole texture page wide as soon as the
        // row's width passes the split
        if (pString->pChars[row].rowWidth != 0) {
            pString->pChars[row].sprt[context][0].v0 = pString->pChars[row].textureV;
            pString->pChars[row].sprt[context][0].clut = pString->pChars[row].clut;
            pString->pChars[row].sprt[context][0].y0 = pString->y + pString->lineHeight * i;
            if (pString->pChars[row].rowWidth > SYSTEM_STRING_PAGE_SPLIT_WIDTH) {
                pString->pChars[row].sprt[context][0].w = SYSTEM_TEXTURE_PAGE_WIDTH;
            } else {
                pString->pChars[row].sprt[context][0].w = pString->pChars[row].rowWidth * 4;
            }
            func_80031798(pOt, &pString->pChars[row].sprt[context][0]);
        }
        row++;
    }

    if (pString->waitFrames != 0) {
        pString->waitFrames--;
    } else if (pString->charDelay != 0) {
        pString->charDelay--;
    } else {
        pString->charDelay = pString->charDelayReload;

        if (!(pString->flags & (SYSTEM_STRING_FLAG_UPLOAD_HOLD | SYSTEM_STRING_FLAG_STOPPED |
                                SYSTEM_STRING_FLAG_UPLOAD_WAIT))) {
            func_80033DF0(pString);
            LoadImage(&pString->pChars[pString->charIndex].imageRect, pString->pCharBuffer);
        }
    }

    if (pString->waitFrames != 0) {
        if (--pString->waitFrames == -1) {
            pString->flags &= ~SYSTEM_STRING_FLAG_UPLOAD_WAIT;
        }
    }

    if (!(pString->flags & SYSTEM_STRING_FLAG_PERSISTENT)) {
        pTile = &pString->clearTile[context];
        setXY0Fast(&pString->clearTile[context], pString->x - SYSTEM_STRING_CLEAR_MARGIN_X,
                   pString->y - SYSTEM_STRING_CLEAR_MARGIN_Y);
        tag = pTile->tag;
        setWHFast(&pString->clearTile[context], (pString->maxWidth | 1) * 4 + SYSTEM_STRING_CLEAR_PAD_WIDTH,
                  pString->maxChars * pString->lineHeight + SYSTEM_STRING_CLEAR_PAD_HEIGHT);
        pTile->tag = (tag & 0xFF000000) | (*(u_long*)pOt & 0xFFFFFF);
        *(u_long*)pOt = (*(u_long*)pOt & 0xFF000000) | ((u_long)pTile & 0xFFFFFF);
    }

    pString->flags &= ~SYSTEM_STRING_FLAG_PALETTE_DOUBLE;
    AddPrim(pOt, &pString->drawMode[0]);
}
#endif







// Primitive code of the free-size textured rects a rendered row's sprites are
#define SYSTEM_STRING_RECT_CODE 0x64

// Render string entry to a buffer
int SystemRenderStringEntry(void* pCur, void* pCharBuffer, int mode, int flag) {
    SystemString* pString = &g_SystemString;
    int primitiveCode;

    g_SystemString.maxWidth = mode;
    g_SystemString.maxChars = 1;
    g_SystemString.maxWidth = mode | 1;
    g_SystemString.spriteWidth = (s16)(mode | 1) * SYSTEM_STRING_VRAM_UNITS_PER_WIDTH;
    primitiveCode = SYSTEM_STRING_RECT_CODE;
    g_SystemString.pCur = pCur;
    g_SystemString.imageWidth = (mode | 1) + SYSTEM_STRING_IMAGE_PAD_WIDTH;
    g_SystemString.unk68 = 1;
    do {
        g_SystemString.waitFrames = 0;
        g_SystemString.waiting = 0;
        g_SystemString.unk6A = 0;
        g_SystemString.pCharBuffer = pCharBuffer;
        g_SystemString.flags = 0;
        g_SystemString.charIndex = 0;
        g_SystemString.lineWidth = 0;
        g_SystemString.unk69 = primitiveCode;
    } while (0);
    D_8005A000 = &g_SystemStringChars;
    g_SystemStringChars.rowWidth = 0;
    g_SystemStringChars.paletteIndex = flag & 1;

    // The do/while block above and the two hoisted locals are load-bearing:
    // without them gcc hoists the constant stores above the group (28.31%), and
    // pString is what puts the group's lui/addiu for $a0 at its head.
    func_80033DF0(pString);

    return g_SystemString.pChars->rowWidth * SYSTEM_STRING_VRAM_UNITS_PER_WIDTH;
}


int SystemGetGlyphWidth(u16 first, u16 second) {
    if (first == 0) {
        if (second - g_SystemFontSingleByteCodeBase < g_SystemFontNarrowGlyphCount) {
            return SYSTEM_GLYPH_WIDTH_NARROW;
        }

        return SYSTEM_GLYPH_WIDTH_WIDE;
    }

    if (first == g_SystemFontLeadByte) {
        if (second < g_SystemFontNarrowTrailByteCount) {
            return SYSTEM_GLYPH_WIDTH_NARROW;
        }
    }

    return SYSTEM_GLYPH_WIDTH_WIDE;
}

// Bytes one glyph takes in the font file's glyph table: 11 words of 8 pixels,
// one bit per pixel
#define SYSTEM_FONT_GLYPH_SIZE 0x16
// Rows of a glyph bitmap
#define SYSTEM_FONT_GLYPH_ROW_COUNT 11
// Bytes the double-byte glyph table spends on one lead byte: 0x100 trail bytes
// of 0x16 bytes each
#define SYSTEM_FONT_LEAD_BYTE_STRIDE 0x1600

// Two glyph sets share a texture page, so a 4bpp pixel holds one set in bits 0-1
// and the other in bits 2-3: a destination row is cleared with the other set's
// pair before this glyph is written into it
#define SYSTEM_FONT_PLANE0_CLEAR 0xCCCC
#define SYSTEM_FONT_PLANE1_CLEAR 0x3333

// Byte value whose doubled code names the dummy glyph
#define SYSTEM_FONT_DUMMY_CODE 0xFF

// Dummy glyph bitmap the renderer draws for the dummy code (0x16 bytes)
extern u16 g_SystemFontDummyGlyph[];

// One glyph set's copy of the row loop: SHIFT is the set's bit offset inside a
// 4bpp pixel of the destination row and CLEAR_PIXELS the other set's pair, which
// every word the glyph is drawn into is cleared with first.
#define SYSTEM_FONT_DRAW_GLYPH_SET(SHIFT, CLEAR_PIXELS)                              \
    pDest[0] &= CLEAR_PIXELS;                                                        \
    pDest[1] &= CLEAR_PIXELS;                                                        \
    pDest[2] &= CLEAR_PIXELS;                                                        \
    pDest += rowStride;                                                              \
    pDest[0] &= CLEAR_PIXELS;                                                        \
    pDest[1] &= CLEAR_PIXELS;                                                        \
    pDest[2] &= CLEAR_PIXELS;                                                        \
    for (i = 0; i < SYSTEM_FONT_GLYPH_ROW_COUNT;                                     \
         i++, pDest += rowStride) {                                                 \
        (pDest + rowStride)[0] &= CLEAR_PIXELS;                                      \
        (pDest + rowStride)[1] &= CLEAR_PIXELS;                                      \
        (pDest + rowStride)[2] &= CLEAR_PIXELS;                                      \
        word = *pGlyph++;                                                            \
        mask = (word & 0x80) ? (0x222 << SHIFT) : 0;                                 \
        if (word & 0x40) mask |= (0x2220 << SHIFT);                                  \
        if (word & 0x20) mask |= (0x2200 << SHIFT);                                  \
        bits = (word & 0x10) ? (mask | (0x2000 << SHIFT)) : mask;                    \
        (pDest - rowStride)[0] |= bits;                                              \
        (pDest + rowStride)[0] |= bits;                                              \
        bitsW = word;                                                                \
        mask = (bitsW & 0x80) ? (0x212 << SHIFT) : 0;                                 \
        if (bitsW & 0x40) mask |= (0x2120 << SHIFT);                                  \
        if (bitsW & 0x20) mask |= (0x1200 << SHIFT);                                  \
        pDest[0] |= ((bitsW & 0x10) ? (0x2000 << SHIFT) : 0) | mask;                                                            \
        mask = (word & 0x08) ? (0x222 << SHIFT)                                      \
                             : ((word & 0x10) ? (0x22 << SHIFT)                      \
                                              : ((word >> (4 - SHIFT)) & (2 << SHIFT))); \
        if (word & 0x04) mask |= (0x2220 << SHIFT);                                  \
        if (word & 0x02) mask |= (0x2200 << SHIFT);                                  \
        bits = (word & 0x01) ? (mask | (0x2000 << SHIFT)) : mask;                    \
        (pDest - rowStride)[1] |= bits;                                              \
        (pDest + rowStride)[1] |= bits;                                              \
        mask = (bitsW >> (4 - SHIFT)) & (2 << SHIFT);                                 \
        if (bitsW & 0x10) mask |= (0x21 << SHIFT);                                    \
        if (bitsW & 0x08) mask |= (0x212 << SHIFT);                                   \
        if (bitsW & 0x04) mask |= (0x2120 << SHIFT);                                  \
        if (bitsW & 0x02) mask |= (0x1200 << SHIFT);                                  \
        pDest[1] |= ((bitsW & 0x01) ? (0x2000 << SHIFT) : 0) | mask;                                                            \
        mask = (word & 0x8000) ? (0x222 << SHIFT)                                    \
                               : ((word & 0x01) ? (0x22 << SHIFT)                    \
                                                : ((word << SHIFT) & (2 << SHIFT))); \
        if (word & 0x4000) mask |= (0x2220 << SHIFT);                                \
        if (word & 0x2000) mask |= (0x2200 << SHIFT);                                \
        bits = (word & 0x1000) ? (mask | (0x2000 << SHIFT)) : mask;                  \
        (pDest - rowStride)[2] |= bits;                                              \
        (pDest + rowStride)[2] |= bits;                                              \
        mask = (bitsW << SHIFT) & (2 << SHIFT);                                       \
        if (bitsW & 0x01) mask |= (0x21 << SHIFT);                                    \
        if (bitsW & 0x8000) mask |= (0x212 << SHIFT);                                 \
        if (bitsW & 0x4000) mask |= (0x2120 << SHIFT);                                \
        if (bitsW & 0x2000) mask |= (0x1200 << SHIFT);                                \
        pDest[2] |= ((bitsW & 0x1000) ? (0x2000 << SHIFT) : 0) | mask;                                                            \
    }

// Draw one glyph bitmap into a rendered row's pixel buffer, spreading each
// bitmap row over the row above and the row below it. pDest points one row into
// the buffer, rowStride is the buffer's row width in pixels and plane picks
// which of the two glyph sets of the page the pixels belong to.
// PARKED (body below with its barriers: 69.57%, 406 insns / 1624 bytes; retail
// 424 / 1696). Every operation and
// block/arm order is retail's, and the body now carries retail's pointer
// induction variables: pDest, (pDest + rowStride), pAbove = pDest - rowStride
// and pRow2 = pDest + 2 (retail's a2 / t1 / t2 / t3, all four advanced by the
// stride in the loop tail, the stride in t4). Two of the four count as derived
// givs from pDest, so writing them as source pointers is what reproduces them.
// THE RESIDUAL IS ONE CROSS-BLOCK CSE, AND THE FLAG THAT TURNS IT OFF IS NOT
// USABLE. Retail tests every bit twice per iteration: 0x80/0x40/0x20/0x10 in the
// above/below row group and again in the pDest group, 0x8000/0x01/0x4000/0x2000/
// 0x1000 in the above[2]/below[2] group and again in the pRow2[0] group. This
// compile shares the (word & bit) result between the two groups: the andi
// histogram is 71 against retail's 91 (0x40/0x20/0x80 twice against four times,
// 0x8/0x2/0x1 six against eight), with 2 sltu and 2 negu missing, and the 25
// spare nops maspsx fills the freed load-delay slots with make the total
// instruction count close.
//   -O2 -G8 (unit)                       68.91   -O3  same   -O1  worse
//   -O2 -G8 -fno-cse-skip-blocks         78.02 on THIS body (392 cc1 insns, 1688
//   bytes) and its andi histogram is 91, exactly retail's - the flag reproduces
//   the recomputation, so the missing CSEs are retail's compile, not retail's C.
//   Reducing the whole unit with it costs exactly ONE matched body: SystemStringInit
//   99.66 (its 'addu a0,t0,v0 / sw a1,16(a0)' becomes 'addiu a0,v0,16 / sw a1,0(a0)').
//   Every other matched function stays 100.00; SystemFormatNumberGlyphs 99.82 and
//   SystemRenderStringEntry 97.12 are below 100 under the unit preset too and are
//   unchanged by the flag. So this unit needs a c-range SPLIT (this function on a
//   -fno-cse-skip-blocks preset), not a unit switch - an orchestrator decision.
//   Body shapes measured under the flag as well: the four-pointer pBelow form
//   (pRow2/pBelow/pAbove/pDest all advanced in the loop tail) is 63.75 there and
//   60.77 under the unit preset, so (pDest + rowStride) inline stays.
// Bodies measured against the assembly this round, all under the unit preset:
//   pDest + (pDest +/- rowStride) + pRow2 pointer   69.57  406 insns  (this one,
//                                                   with the six barriers)
//   the same body, no barriers                      68.91  403
//   the same without pRow2 (pDest[1], pDest[2])     68.50  399
//   all four pointers as source variables           62.89  413 - gcc splits
//   extra givs for the pAbove[1]/pAbove[2] accesses, retail uses displacements
//   pDest only, +/- rowStride re-formed per iteration 67.44 389 (previous round)
// 2.6.0 scores 64.95 and 2.7.2-cdk 62.19 on this shape, so Default is right.
// PARKED 69.57% (406 insns / 1624 bytes; retail 424 / 1696); the same body without
// the six barriers is 68.91 (403 / 1612). Opcode histogram re-counted this round
// against retail's object: andi 71 vs 91, nop 41 vs 16, addu 35 vs 23, or 24 vs 18,
// sll 18 vs 14, bnez 18 vs 12, j 12 vs 7, addiu 7 vs 11, sltu/negu 2 vs 4, and the
// load/store counts are exact (lhu 38, sh 36, subu 7, srl 4, slti 2, sra 2, bne 2).
// So every remaining difference is the cross-block CSE of the (word & bit) tests
// plus the register pressure it frees; no store, load or arm order is off.
// The barrier lever: six 'do { } while (0);', one before each mask group, is worth
// +0.66 (571 differing lines from 640). Barriers after each 'if (word & b) mask |= c;'
// instead measure 68.91, i.e. nothing. The barriers are a lever, not retail's source.
// The group ORDER cannot be changed to break the CSE: the six groups' stores
// interleave (above, below, current per word) and gcc keeps store order.
// Still unreachable, so this needs a compiler flag, not more shapes: retail's exact
// andi histogram 91 appears under -fno-cse-skip-blocks (round 562: 78.02% on this
// body), which no source shape reproduces.
// PARKED 78.04% (429 insns / 1716 bytes; retail 424 / 1696) - up from 69.57 this round.
// THE CROSS-BLOCK CSE IS BEATEN FROM SOURCE, no compiler flag needed. The old note here
// said only volatile or a clobber could stop cc1 sharing the six redunant bit tests; the
// handle is CSE's per-MODE keying (levers a-constant-cse-is-per-mode and
// n-a-duplicated-bit-test-needs-a-different-rtl-spelling): the odd mask groups test the
// u16 local 'word' (HImode), the even ones test 'bitsW = word', a u32 local (SImode).
// The andi histogram goes to retail's (the two groups are no longer one pseudo), the
// zero-extension of a value that came from an lhu is free, and the score went
// 69.57 -> 72.51 with the G2 group alone -> 78.04 with G2/G4/G6, 406 -> 422 -> 429 insns
// (retail 424). Rewriting the three 'if (word & 0x2000-bit) mask |= C;' as assignments
// from a ternary is code-identical (gcc canonicalises them).
// Residual (5 insns over), all giv/scheduling, no store or load count off:
//  - two extra givs off pDest: 'addiu t5,pAbove+4' and 'addiu t6,pDest+2' where retail
//    uses displacements 0x2/0x4 off t2/t1 (tried: n/a this round)
//  - retail recomputes rowStride*2 with two 'sll 1' where this body folds the sign
//    extension into 'sra 0xf'
//  - the pre-loop clear order is 4,0,2 in retail and 0,4,2 here; the SAME source
//    statements give 0,4,2 in-loop in retail too, so that is sched1, not source order
//  - 'move t0,a0' is after the 5th-argument load here and before it in retail
// Previous measurements (same body family, unit preset): pDest+(pDest+/-rowStride)+pRow2
// 69.57; no barriers 68.91; without pRow2 68.50; all four pointers as source variables
// 62.89; 2.6.0 64.95; cdk 62.19. -fno-cse-skip-blocks reproduces retail's andi count but
// is not needed now that the mode split does it.
// PARKED 78.28% (425 insns / 1700 bytes; retail 424 / 1696) - up from 69.57 this round.
// THE CROSS-BLOCK CSE IS BEATEN FROM SOURCE, no compiler flag needed. The old note said
// only volatile or a clobber could stop cc1 sharing the six redundant bit tests; the
// handle is CSE's per-MODE keying (levers a-constant-cse-is-per-mode and
// n-a-duplicated-bit-test-needs-a-different-rtl-spelling): the odd mask groups test the
// u16 local 'word' (HImode), the even ones test 'bitsW = word', a u32 local (SImode).
// The andi histogram then reaches retail's, the zero-extension of a value that came from
// an lhu is free, and the score went 69.57 -> 72.51 with the G2 group alone -> 78.04 with
// G2/G4/G6 -> 78.28 with the middle row's words 2/1 written as pDest[2]/pDest[1] and the
// pRow2 pointer dropped. Insns 406 -> 422 -> 429 -> 425 (retail 424), bytes 1624 -> 1700
// (retail 1696). Writing the three 'if (word & 0x2000-bit) mask |= C;' as assignments from
// a ternary is code-identical (gcc canonicalises them), so they are left as statements.
// RESIDUAL IS NOW TWO SCHEDULING/GIV LINES, not structure:
//  - 'addiu t3,pAbove+4' - a giv for pAbove[2], where retail uses the displacement
//    0x4(); every access, the store counts and the loop shape are retail's otherwise
//  - retail re-forms rowStride*2 with two 'sll 1' after its 'sll a3,16 / sra 16' where this
//    body folds the pair into 'sra 0xf'; that is the one instruction of the 425 vs 424
//  - pre-loop clear order is 4,0,2 in retail and 0,4,2 here, but the SAME statements give
//    0,4,2 in-loop in retail, so it is sched1 and not source order
//  - 'move t0,a0' sits after the 5th-argument load here, before it in retail
// NEXT on this function: try '(pDest - rowStride)[0..2]' spellings to kill the pAbove giv
// (the note's 67.44 measurement predates the mode split, so re-measure it), and try a
// 's32 stride = rowStride' local to keep the two 'sll 1's. Permuter never run on this
// body; it is a candidate once the giv is gone.
// Previous measurements (same body family, unit preset): 69.57 without the mode split,
// 68.91 without the barriers, 68.50 without pRow2, 62.89 all four pointers as source
// variables, 2.6.0 64.95, cdk 62.19. -fno-cse-skip-blocks reproduces retail's andi count
// but is no longer needed.
// PARKED 82.70% (418 insns / 1672 bytes; retail 424 / 1696) - re-measured this round
// under the unit preset, best of six bodies. The mode split below (odd mask groups test
// the u16 'word', even ones the u32 copy 'bitsW') still reproduces retail's andi histogram
// (91), and each group's last bit now goes through a SEPARATE 'bits' local, which is what
// gives retail's 'ori a1,v1,0x2000 / move a1,v1' copy instead of an in-place ori: that
// alone took the differing lines from 375 to 343 at the same size.
// BUILT AND MEASURED THIS ROUND, none matching:
//   no barriers + mode split + bits        82.70%  418/1672  <-- this body
//   no barriers + plain body + bits, under -fno-cse-skip-blocks  82.72%  418/1672
//     (that pair is the evidence for the flag: with the flag the andi count is EXACTLY
//      retail's 91 and 'word' still sits in the wrong register, so the flag is not the wall)
//   mode split + bits, six 'do { } while (0);' barriers   77.09%  425/1700
//   plain body (no mode split) + bits, unit flags         69.83%  402/1608
//   plain body + bits + barriers, -fno-cse-skip-blocks    77.07%  423/1692
// THE SIX 'do { } while (0);' BARRIERS COST SEVEN INSTRUCTIONS: every one of them lands a
// nop in a branch delay slot, which is why the barrier bodies read 425/1700 and the
// barrier-free ones 418/1672. Retail fills those slots, so the barriers are wrong here even
// though the note below recommends them.
// THE RESIDUAL IS ONE EXTRA POINTER IV. Retail runs the loop with FOUR advancing pointers
// (a2 pDest, t1 below, t2 pAbove, t3 pDest+4) and reaches pAbove[1]/pAbove[2] as 2(t2)/4(t2);
// every body here gets a FIFTH, pAbove+4 ('addiu t4,t5,4'), so the allocator pushes 'word'
// out of t0 into a3 and i/stride from t5/t4 to t7/t6. Kill that giv and the register set is
// retail's. Tried and measured worse or equal: all four pointers as source variables (62.89),
// pDest+/-rowStride re-formed per iteration (67.44), pRow2 dropped, no barriers, the flag.
// ALSO STILL OFF: retail keeps the two 'sll 1' of rowStride*2 (this body folds them into one
// 'sll a3,16 / sra 0xf'), the pre-loop clear stores 4,0,2 in retail and 0,4,2 here, and
// 'move t0,a0' precedes the 5th-argument load in retail.
// PARKED 82.73% (419 insns / 1676 bytes; retail 424 / 1696) - best of eight bodies, re-measured
// this round. NEW THIS ROUND: the three above-row accesses are spelled '(pDest - rowStride)[0..2]'
// instead of through a 'pAbove' source pointer (the note below's named NEXT step). That KILLS the
// FIFTH pointer induction variable: the loop tail now has retail's THREE 'addu ptr,ptr,stride'
// (t1/t2/t3) plus pDest in the bnez delay slot, where the pAbove-pointer body had four plus pDest
// (the extra was 'addiu t4,t5,4', a giv minted for pAbove[2]). 418/1672 -> 419/1676 is the one
// extra instruction this costs: gcc now recomputes the above-row base per group
// ('subu v1,pDest,stride' before each of the three groups, v1 a temp) instead of carrying it in a
// register, so retail's t2 is still missing and i/word still sit in t7/t0 rather than a1/t0.
// THE RESIDUAL IS STILL ONE REGISTER: retail's live set is {a2 pDest, t1 below, t2 pAbove,
// t3 pDest+4, t4 stride, t5 i, a0 pGlyph}; this body has no pAbove register at all, so the
// allocator keeps i in t7 and the mask temps use a1/a3. The pDest+4 giv (t3) IS reproduced
// ('-2(t3)'/'0(t3)' for pDest[1]/pDest[2]), so only the above-row base placement differs.
// ALSO STILL OFF (unchanged): retail re-forms 2*stride with two 'sll 1' after its 'sll 16/sra 16'
// where this body folds the pair into 'sra 0xf'; the pre-loop clear stores 4,0,2 in retail and
// 0,4,2 here (the same statements give 0,4,2 in-loop in retail, so sched1); 'move t0,a0' sits
// after the 5th-argument load here and before it in retail.
// TO GET THE 82.70/418/1672 BODY BACK (structure-correct, pAbove carried in a register): declare
// 'u16* pAbove;', add 'pAbove = pDest - rowStride;' after the 'pDest += rowStride;' in the macro's
// preheader, put 'pAbove += rowStride,' back in the for-clause and spell the three above-row
// accesses 'pAbove[k]'. Its one named residual is the extra 'addiu t4,t5,4' giv.
// Previous measurements: 82.70 (pAbove pointer) 418/1672; -fno-cse-skip-blocks on the plain body
// 82.72 418/1672; six barriers 77.09 425/1700; plain body (no mode split) 69.83 402/1608; pDest
// +/- rowStride re-formed per iteration 67.44; all four pointers as source variables 62.89;
// 2.6.0 64.95; cdk 62.19. The mode split (u16 'word' vs u32 'bitsW' per group) is what reproduces
// retail's andi histogram (91); the separate 'bits' local is what gives retail's
// 'ori a1,v1,0x2000 / move a1,v1' copy. Permuter: below 99%, so not run.
// ROUND 653, re-measured from the un-parked body: 419 insns / 1676 bytes / 82.73% (retail 424 /
// 1696), so the body below is still the best of the eight. NOTE that the ROUND 632 and 646 entries
// further up (0x48 vs 0x40 frame, eight jal sites, GetStringEntry) describe func_80033DF0's parking,
// NOT this function: retail's .s here has no stack frame at all (it opens with 'addu t0,a0,zero' and
// never touches sp), so no frame size or spill count is part of this residual.
// NEW THIS ROUND, MEASURED AND REJECTED: the note's untried NEXT item, a s32 'stride = rowStride'
// local feeding the macro's pointer arithmetic (so retail's two 'sll v1,a3,1' survive): 420 insns /
// 1680 bytes / 80.72%, worse - gcc keeps one folded shift and the extra local costs a register.
// THE RESIDUAL IS ONE REGISTER, confirmed line by line against retail's loop: retail carries FOUR row
// pointers (a2 current, t1 below, t2 above, t3 current+4) plus t4 stride, t5 i and a0 glyph; this
// body has no above-row register, so it re-forms 'subu v1,pDest,stride' before each of the three OR
// groups, and the allocator then keeps the below pointer in t2 where retail has t1 and the mask in a1
// where retail has v1. Spelling the above row through a pAbove source pointer kills those three subus
// and puts the below pointer in t1 (418/1672, 82.70%) but mints a pAbove+4 giv ('addiu t4,t5,4'),
// which costs the register back, so both spellings tie at ~82.7. The +4 giv is the real blocker:
// retail's three above-row accesses are displacements 2(t2)/4(t2) off one pointer and no tried shape
// stops loop.c splitting off a +4 giv for the third. The four-pointer form (pRow2/pBelow/pAbove/pDest
// all advanced in the tail) measures 60.77 under this preset, and -fno-cse-skip-blocks is not needed
// any more now the mode split reproduces retail's andi count.
// ROUND 665, THREE scored runs this round, best unchanged: 82.73% / 419 insns / 1676 bytes (retail 424 / 1696).
// NEW, MEASURED AND REJECTED (both from the note below's untried list, neither a find):
//  (a) pAbove as a SOURCE POINTER ASSIGNED ONCE PER ITERATION at the loop top ('u16* pAbove;' + 'pAbove = pDest - rowStride;' as the first statement of the body), so the three 'subu v1,a2,t4' become one per iteration and the above-row accesses are pAbove[0..2] at displacements 0/2/4: 412 insns / 1648 bytes / 82.09%, 542 differing lines - WORSE. It also loses the +4 giv but the allocator then keeps the below pointer in t2 and 'word' in t0, so it does not reach retail's register set either.
//  (b) the glyph word read as a u32 and truncated ('bitsW = *pGlyph++; word = bitsW;', dropping the 'bitsW = word;' at the second group): this DELETES the three 'andi t1,t0,0xffff' per iteration, so every bit test runs on t0 in both groups exactly as retail's stream reads: 411 insns / 1644 bytes / 76.67%, 575 differing lines - MUCH worse. cse then merges the SImode tests with the HImode ones (the andi histogram falls from 91 to ~58) and rebuilds the cross-block tie the mode split was bought to break, which confirms the HImode 'word' + SImode copy 'bitsW = word' (i.e. the 'andi ...,0xffff' the mode split pays for) is what reproduces retail's 91-andi loop. Retail emits no 0xffff inside the loop at all ('grep -o andi' on its .s: the four 0xffff are entry-code argument masks), so the andis it does have are the recomputations, and no spelling reached in nine rounds both recomputes and skips the extension.
// Everything under this note still stands: the residual is ONE REGISTER (retail carries t1 below / t2 above / t3 pDest+4 / t4 stride / t5 i / a0 glyph; this body has no above-row register and re-forms 'subu v1,a2,t4' three times per iteration), plus the two 'sll 1' of rowStride*2, the 4,0,2 vs 0,4,2 pre-loop clear and 'move t0,a0' after the 5th-argument load. Preset re-confirmed not the question (82.73 Default / 82.91 -O3 / 81.90 cdk / 88.68 is func_80033DF0, not this). Below 99%, so the permuter does not apply.
// ROUND 698, two scored runs, best unchanged: 82.73% / 419 insns / 1676 bytes / 515 differing lines
// re-confirmed from the un-parked body (retail 424 / 1696).
// NEW, MEASURED AND REJECTED: 'bitsW = word;' moved from its mid-group position (right after the
// first above/below store pair) to the loop top, immediately after the glyph load: 82.45% /
// 419 / 1676, 523 differing lines - worse. Keep the copy where the second group starts; the
// placement is the difference between the copy dying into the second group's tests and being
// live across the whole first group.
// NEW NEGATIVE, AND THE FLAG QUESTION NARROWED: hand-ran the unit's own cc1 (gcc-2.7.2-psx,
// unit flags plus -fno-cse-skip-blocks) on the current .i and read the raw .s. The flag still
// folds the preheader to 'sll 16 / sra 0xf' with ONE 'sll 1' for pDest's advance. Retail's
// preheader instead is 'sll v1,a3,16 / sra v1,16' then TWO 'sll 1' ('sll v0,v1,1' feeding
// addu a2 / move t4, and 'sll v1,v1,1' feeding 'subu t2,a2,v1'), both recomputations of the
// same (sext(rowStride) << 1) inside ONE basic block with no branch between. cse merges
// same-block identical expressions in every configuration, so that second sll cannot come
// from any source spelling of the offset nor from the flag - it can only have been minted
// AFTER cse, by loop.c creating the above-row giv's initial value, i.e. retail's t2 came
// from strength-reducing source-level '(pDest - rowStride)[k]' accesses (no pAbove source
// variable), which this gcc does not perform (this body re-forms 'subu v1,a2,t4' per group
// instead). Practical consequence for the c-range split proposal: a -fno-cse-skip-blocks
// preset would fix the andi count and free the tenth register but would STILL leave the
// preheader (sra 0xf + one sll, no 'subu t2' setup, no t2 live) short of retail's, so the
// flag split is necessary and NOT sufficient; the function's original compile differs from
// the unit preset in more than that one flag.
// ROUND 674, the flag matrix measured (best unchanged under unit flags). try_flags.sh cannot
// pass a two-token --opt (it word-splits `opts=($opt)`), so each row below is a hand-run cc1
// with the unit flags plus one change, scored with objdiff-cli against
// expected/asm/slus_006.64/system/system.s.o:
//   body                                 unit (-O2 -G8)   -O2 -fno-cse-skip-blocks
//   mode split, (pDest - rowStride)       82.73 / 1676     82.73 / 1676  (the flag adds nothing:
//   inline (the park below)                                             the split already
//                                                                       recomputes)
//   plain, one HImode 'word', inline      74.57 / 1608     83.29 / 1676  <- BEST OVERALL
//   plain, same + a pAbove source ptr     74.75 / 1620     82.75 / 1672
// The flag is worth +8.72 on the plain body because it reproduces retail's 91-andi loop with no
// zero-extension, and that extension ('andi t1,t0,0xffff') is the only thing spending the loop's
// tenth register. It still stops at 83.29 (8 insns short) because the above-row pointer never
// becomes an induction variable: the flagged plain loop carries {a0 glyph, a1 mask, a2 pDest,
// a3 bits, t1 below, t2 pDest+4, t3 stride, t4 i, t5 word} and re-forms 'subu v1,a2,t3' before
// each of the three above groups with t0 FREE. Retail's is those nine plus t2 above, and its
// mask/bits pair is v1/a1 rather than a1/a3. So a c-range split preset carrying
// -fno-cse-skip-blocks for this function is a prerequisite, not the whole answer.
// NEXT: un-park the PLAIN body under such a preset (plain = delete 'u32 bitsW;' and
// 'bitsW = word;', read every 'bitsW' in the macro as 'word') and hunt the tenth register there.
// ROUND 700 redo lane: un-parked and re-measured 82.73% / 419 insns / 1676 bytes (retail 424 / 1696), 515 differing lines. Re-tried the pAbove source pointer (81.81 / 416 / 1664): it does NOT mint above+4 only, it replaces the above giv with a recomputed 'addu pDest+4' in the bnez delay slot, so the register set is just as wrong and the body is 3 insns shorter. m2c_draft gives the four-pointer form already measured at 62.89. twin_for: no twin in the repo. Single-register residual as described above: retail carries the above-row base in t2 (displacements 0/2/4); no spelling reached mints it without also minting a +4 companion giv, and its absence is what forces this body's mask/bits pair into a1/a3 instead of retail's v1/a1.
// ROUND 700 (b): a THIRD spelling, 'pAbove = pDest;' taken BEFORE the 'pDest += rowStride' (so the
// pointer needs no subtraction at all, the value retail's 'subu t2,a2,v1' produces) measures 77.85 / 416 /
// 1664: loop.c still mints the +4 companion ('addu t4,pAbove,4', cleared row read through it), so the loop
// carries FIVE pointers and two of retail's four lose their registers. With three uses at 0/2/4 on an
// independent source pointer this cc1 always picks the HIGH address (+4, displacements -4/-2/0) while
// retail's t2 is the +0 giv; the current row is the only one where both agree.
// ROUND 720: THE ABOVE-ROW GIV IS REACHABLE, AND THE HANDLE IS PLUS vs MINUS, not a source pointer.
// loop.c's general_induction_var makes a giv out of '(pDest + invariant)' (which is why retail's BELOW
// row comes out as one register at 0/2/4 displacements, as this body's already does) but declines
// '(pDest - invariant)', which is why every 'pDest - rowStride' spelling recomputes 'subu v1,a2,t4'
// per group. So negate the stride into a local and ADD it: 's16 backStride = -rowStride;' with the
// three above-row stores written '(pDest + backStride)[k]' gives retail's FOUR-pointer loop for the
// first time (preheader 'addu t2,a2,t5' below / 'addu t3,a2,v0' above / 'addiu t4,a2,4' current+4, and
// the loop tail advancing all four: 'addu t4,t4,t5 / addu t2,t2,t5 / addu t3,t3,t5 / ... addu a2,a2,t5
// in the bnez slot' = retail's shape). MEASURED 82.42 / 1676 bytes / 419 insns, 575 differing lines -
// slightly WORSE than the park below (82.73 / 515 lines) because it costs one 'negu t1,a3' and that
// negu takes $t1, so the three pointers land one register higher than retail's {t1 below, t2 above,
// t3 cur+4} (ours are {t2,t3,t4}) while the preheader re-forms 2*stride as 'sll v0,t1,0x10 / sra 0xf'
// instead of retail's 'sll v1,v1,1 / subu t2,a2,v1'. NEXT on this: free $t1 - the negu's live range
// ends in the preheader but overlaps the below pointer's initial value, so the SPACING of the two
// giv inits is what to attack (they are emitted in giv-record order: below's first loop access is the
// row clear, above's is group 1, so below is born first and t1 is taken). Moving the negu down to just
// before the 'plane' test instead: 82.04 / 1680 / 420 insns (worse - it stops being a delay-slot fill).
// ROUND 740 (redo lane), three scored runs, best unchanged: the body below re-measures 82.73 / 419 insns
// / 1676 bytes / 515 differing lines (retail 424 / 1696). Re-tried the round-720 negated-stride body two
// ways and found WHERE ITS EXTRA REGISTER GOES, which is the useful part:
//   's16 backStride = -rowStride;' as the declaration initializer   82.42 / 419 / 1676, 575 lines
//   'backStride = -rowStride;' as the first statement of the macro preheader   82.33 / 420 / 1680, 554
// Both give retail's four row pointers with the above row at displacements 0/2/4 off ONE register (the
// shape '(pDest - rowStride)[k]' never reaches), but the whole set sits one register high: ours
// {below t2, above t3, cur+4 t4, stride t5, i t6} against retail's {t1..t5}. The preheader variant proves
// the negu is NOT the thief (there it is a two-instruction $2 scratch); the thief is THE MODE SPLIT: the
// SImode copy 'bitsW = word' is allocated $9 = t1 in every body that has it ('andi $9,$8,0xffff', once per
// iteration), and t1 is exactly retail's below-row giv register. So the trick that reproduces retail's
// 91-andi loop also takes the register that makes retail's pointer set line up; the copy-free plain body
// under -fno-cse-skip-blocks lands in the same place (82.72 / 418 / 1672), so the flag only trades one
// offset for another. NEXT: a recomputation spelling that needs NO loop-carried SImode copy - two copies
// of the bit tests where only one is HImode and the other re-reads the word, or the lhu'd value tested
// directly in one group and through the u32 copy nowhere. Do not re-probe the negu's placement.
// ROUND 756 (redo lane), re-measured and TRIED THE ROUND-740 'NEXT' - no new best, park stands.
// Re-measured from the un-parked body: 82.73% / 419 insns / 1676 bytes / 515 differing lines (retail
// 424 / 1696), so the parked number is real. Preset re-confirmed on THIS body: gcc-2.6.0 scores it
// 81.71, so the unit's Default preset is right for it too.
// THE 'NEXT' IS NOW MEASURED SHUT: backStride (round 720) plus THREE per-group SImode copies
// ('u32 bitsW2/bitsW3/bitsW4', each assigned '= word' at its own group head) measures 81.85% / 422
// insns / 1688 bytes / 538 lines. cse merges the three copies back into ONE loop-carried Imode value
// - the .s has a single 'andi $8,$9,0xffff' per iteration - so a per-group copy cannot free a
// register, and the body confirms round 740's diagnosis directly: it DOES now mint retail's
// four-pointer preheader ('addu $10,$6,$13' below / 'addu $11,$6,$2' above, two 'sll 16 / sra 15'),
// with the row pointers in $t2/$t3 = retail's $t1/$t2 shifted one high because 'word' and its SImode
// copy hold $t1/$t0. Retail has NO zero-extension in the loop at all, so its source had no copy; no
// spelling that keeps the recomputation (the mode split) also frees the register the copy costs.
// Nothing else re-tried: every other axis this note lists as measured (declaration order, count++
// placement, pAbove source pointer, negu placement, u32-load-then-truncate, -fno-cse-skip-blocks)
// stays as recorded above.
// ROUND 770 (redo lane), best unchanged at 82.73% / 419 insns / 1676 bytes / 515 differing lines (retail 424 / 1696); re-measured from the un-parked body first.
// TWO NEW MEASUREMENTS, both from round 674/720/756's open ends, neither a find:
//  (a) backStride (round 720's 's16 backStride = -rowStride;' with '(pDest + backStride)[k]') COMBINED
//      with the PLAIN body (round 674's shape: no 'u32 bitsW', every test on the u16 'word') under the
//      unit preset: 74.27% / 398 insns / 1592 bytes / 525 lines. What it proves: the negated stride alone
//      mints ALL FOUR row pointers with no mode split at all (preheader 'addu $8,$6,$15' below /
//      'sll $2,$10,16 / sra $2,15 / addu $13,$6,$2' above / 'addu $14,$6,4' cur+4, tail advancing
//      all four), so round 740's reading that the mode split buys the four-pointer shape is wrong - the
//      plus-form giv does. The plain body loses only the recomputation (cse merges the two groups' tests
//      back into one pseudo) and that is where the 8 points go.
//  (b) the same body under -fno-cse-skip-blocks, measured through a patched try_flags (--opt cannot pass
//      the two-token flag and maspsx rejects it, so the probe used a /tmp copy that keeps the opt string
//      unsplit and strips -fno-* from the maspsx command line): 83.20%. That is the first measurement of
//      the flag WITH the negated stride, i.e. round 674's named NEXT, and it CLOSES it: the flag restores
//      the 91-andi recomputation but the pointers still do not land in retail's t1..t5, so the flag is
//      necessary and not sufficient (round 698's conclusion holds with the giv now present).
// The park below (mode split + inline '(pDest - rowStride)') still beats both shippable bodies at 82.73,
// and no untried axis is left in the notes: giv geometry (pAbove pointer, backStride, per-iteration
// re-form, four pointers as source variables), the mode split and its per-group variants, barriers,
// declaration order, count++ placement, u32-load-then-truncate, and the flag matrix are all measured.
// The 5-insn gap and the register set are downstream of retail having no zero-extension in the loop at
// all (its source had no copy) while cse then needs the copy to recompute: a c-range-split preset is the
// only remaining route and (b) shows even that stops ~17 points short.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/system", func_80034FFC);
#else
void func_80034FFC(u16 firstByte, u16 secondByte, u16* pDest, s16 rowStride, int plane) {
    u16* pGlyph;
    u16 word;
    u32 bitsW;
    int mask;
    int bits;
    int i;

    if (firstByte == 0) {
        pGlyph = (u16*)((u8*)g_SystemFontGlyphData +
                        (secondByte - g_SystemFontSingleByteCodeBase) * SYSTEM_FONT_GLYPH_SIZE);
    } else if (firstByte == SYSTEM_FONT_DUMMY_CODE && secondByte == SYSTEM_FONT_DUMMY_CODE) {
        pGlyph = g_SystemFontDummyGlyph;
    } else {
        pGlyph = (u16*)((u8*)g_SystemFontGlyphData + secondByte * SYSTEM_FONT_GLYPH_SIZE +
                        g_SystemFontDoubleByteGlyphOffset +
                        (firstByte - g_SystemFontLeadByte) * SYSTEM_FONT_LEAD_BYTE_STRIDE);
    }

    if (plane == 0) {
        SYSTEM_FONT_DRAW_GLYPH_SET(0, SYSTEM_FONT_PLANE0_CLEAR)
    } else {
        SYSTEM_FONT_DRAW_GLYPH_SET(2, SYSTEM_FONT_PLANE1_CLEAR)
    }
}
#endif






















