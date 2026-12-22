#include "common.h"
#include "psyq/libgpu.h"
#include "main/game.h"
#include "system/controller.h"
#include "system/memory.h"
#include "system/archive.h"
#include "system/font.h"

// SystemString.flags bits
#define SYSTEM_STRING_FLAG_NO_BACKDROP 0x2   // no tile behind the text; the only flag a reset keeps
#define SYSTEM_STRING_FLAG_STOPPED 0x8       // rendering stopped, stopCode says why
#define SYSTEM_STRING_FLAG_DATA_OVERRIDE 0x80 // pCur is an override of pPrev
#define SYSTEM_STRING_FLAG_SKIPPABLE_WAIT 0x200     // the running wait can be cut short, see SystemStringClearStateFlags
#define SYSTEM_STRING_FLAG_ACTIVE 0x4    // a pushed buffer is being typed out
#define SYSTEM_STRING_FLAG_PAGE_BREAK 0x40  // stop code 2: hold until resumed, then clear the rows
// The text passed the last row, so the oldest row of the window moves up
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

// The backdrop tile drawn behind a string overhangs its text box: this far left
// and up, and this much wider and taller
#define SYSTEM_STRING_BACKDROP_MARGIN_X 7
#define SYSTEM_STRING_BACKDROP_MARGIN_Y 5
#define SYSTEM_STRING_BACKDROP_PAD_WIDTH 0xD
#define SYSTEM_STRING_BACKDROP_PAD_HEIGHT 0xA

// highlightRow value that means no offset
#define SYSTEM_STRING_HIGHLIGHT_ROW_NONE 0xFF

// Primitive code of the free-size backdrop tile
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
// (0x16 * code is how SystemFontDrawGlyph addresses one) and start at 0x2's offset.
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
// row's glyphs to it; SystemStringUpdateAndDraw draws one sprite per render context.
typedef struct {
    /* 0x00 */ SPRT sprt[2][2];  // [render context][first/second half: split at 0x100 VRAM units]
    /* 0x50 */ RECT imageRect;   // VRAM rect the row's glyphs are uploaded to
    /* 0x58 */ s16 rowWidth;  // right edge of the row in units of 4 VRAM units
    /* 0x5A */ u8 paletteIndex;  // picks g_SystemPalette1 or g_SystemPalette2
    /* 0x5B */ u8 stripSlot;
    /* 0x5C */ u8 textureV;      // VRAM y of this row's glyphs
    /* 0x5D */ u8 unk5D;
    /* 0x5E */ s16 clut;         // g_SystemPalette1 or g_SystemPalette2
} SystemStringRow; // Size: 0x60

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
    /* 0x02 */ s16 curRow;
    /* 0x04 */ s16 x;
    /* 0x06 */ s16 y;
    /* 0x08 */ s16 spriteWidth;  // (maxWidth | 1) * 4, the width of a row's sprites
    /* 0x0A */ s16 maxWidth;     // lineWidth wraps here
    /* 0x0C */ s16 maxRows;
    /* 0x0E */ s16 textureY;     // VRAM y the rows' glyph strips start at
    /* 0x10 */ u16 flags;
    /* 0x12 */ s16 imageWidth;   // LoadImage RECT width of a row's glyph strip
    /* 0x14 */ s16 lineHeight;
    /* 0x16 */ s16 scrollRow;   // first row shown; curRow - scrollRow is the row
    /* 0x18 */ s16 rowsStarted;    // rows started so far, taken mod maxRows + 1 for the palette
    /* 0x1A */ undefined8 unk1A[2];
    /* 0x1C */ void* pCur;
    /* 0x20 */ void* pPrev;
    /* 0x24 */ undefined8 unk24[4];
    /* 0x28 */ SystemStringRow* pRows;
    /* 0x2C */ void* pCharBuffer;
    /* 0x30 */ DR_MODE drawMode[2];
    /* 0x48 */ SystemStringTile backdropTile[2];
    /* 0x68 */ u8 glyphsPerStep;    // codes SystemStringTypeText processes per call
    /* 0x69 */ u8 glyphBudget;      // the count for this frame
    /* 0x6A */ u8 savedGlyphsPerStep;
    /* 0x6B */ u8 stopCode;     // why rendering stopped: 1 end of text, 2/3 a stop code
    /* 0x6C */ u8 endPending;      // the entry is over: the next call drops SYSTEM_STRING_FLAG_ACTIVE instead of typing
    /* 0x6D */ undefined8 unk6D;
    /* 0x6E */ u8 highlightRow;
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
extern SystemStringRow g_SystemStringRow;
// g_SystemString.pRows, named separately because the typed store comes out 0x28(a0)
// off the live base pointer, 4 bytes short of retail (232 vs 236).
extern void* g_SystemStringRowsAlias;

void SystemStringInit(SystemString* pString, s16 vramX, s16 vramY, s16 x, s16 y, s16 maxWidth, s16 maxRows) {
    int i;
    int row;
    int odd;

    pString->x = x;
    pString->flags = 0;
    pString->waitFrames = 0;
    pString->pBufferStack = NULL;
    pString->bufferCount = 0;
    pString->lineHeight = SYSTEM_STRING_LINE_HEIGHT;
    pString->glyphsPerStep = 1;
    pString->glyphBudget = 1;
    pString->maxWidth = maxWidth;
    pString->endPending = 0;
    pString->savedGlyphsPerStep = 0;
    pString->unk6D = 0;
    pString->stopCode = 0;
    pString->highlightRow = SYSTEM_STRING_HIGHLIGHT_ROW_NONE;
    pString->textureY = vramY;
    pString->y = y;
    pString->maxRows = maxRows;
    pString->maxWidth |= 1;
    pString->spriteWidth = pString->maxWidth << 2;
    pString->imageWidth = pString->maxWidth + SYSTEM_STRING_IMAGE_PAD_WIDTH;

    HeapSetCurrentContentType(HEAP_CONTENT_MES_WORK);
    pString->pRows = HeapAlloc(pString->maxRows * sizeof(SystemStringRow), HEAP_ALLOC_BEST_FIT);
    HeapSetCurrentContentType(HEAP_CONTENT_MES_IMAGE);
    pString->pCharBuffer = HeapAlloc(pString->imageWidth * SYSTEM_STRING_CHAR_BUFFER_UNIT_BYTES, HEAP_ALLOC_BEST_FIT);

    setlen(&pString->backdropTile[0], SYSTEM_STRING_TILE_TAG_LEN);
    pString->backdropTile[0].colorCode = SYSTEM_STRING_TILE_CODE << 24; // r,g,b = 0, code in the top byte
    setXY0Fast(&pString->backdropTile[0], pString->x - SYSTEM_STRING_BACKDROP_MARGIN_X, pString->y - SYSTEM_STRING_BACKDROP_MARGIN_Y);
    setWHFast(&pString->backdropTile[0],
              pString->maxWidth * SYSTEM_STRING_VRAM_UNITS_PER_WIDTH + SYSTEM_STRING_BACKDROP_PAD_WIDTH,
              pString->maxRows * pString->lineHeight + SYSTEM_STRING_BACKDROP_PAD_HEIGHT);
    SetSemiTrans(&pString->backdropTile[0], 1);
    pString->backdropTile[1] = pString->backdropTile[0];

    for (i = 0; i < pString->maxRows; i++) {
        setXY0Fast(&pString->pRows[i].sprt[0][0], pString->x, pString->y + pString->lineHeight * i);
        setXY0Fast(&pString->pRows[i].sprt[0][1], pString->x + SYSTEM_TEXTURE_PAGE_WIDTH, pString->y + pString->lineHeight * i);
        row = i / 2;
        odd = i & 1;

        setWHFast(&pString->pRows[i].sprt[0][0],
                  pString->spriteWidth > SYSTEM_TEXTURE_PAGE_WIDTH ? SYSTEM_TEXTURE_PAGE_WIDTH
                                                                 : pString->spriteWidth,
                  SYSTEM_GLYPH_STRIP_HEIGHT);
        setWHFast(&pString->pRows[i].sprt[0][1],
                  pString->spriteWidth <= SYSTEM_TEXTURE_PAGE_WIDTH
                      ? 0 : pString->spriteWidth - (SYSTEM_TEXTURE_PAGE_WIDTH - 0x10),
                  SYSTEM_GLYPH_STRIP_HEIGHT);

        setUV0Fast(&pString->pRows[i].sprt[0][0], (vramX & 0x3F) * 4, (vramY + row * SYSTEM_GLYPH_STRIP_HEIGHT) & 0xFF);
        setUV0Fast(&pString->pRows[i].sprt[0][1], (vramX & 0x3F) * 4, (vramY + row * SYSTEM_GLYPH_STRIP_HEIGHT) & 0xFF);

        setSprt(&pString->pRows[i].sprt[0][0]);
        setSprt(&pString->pRows[i].sprt[0][1]);
        setShadeTex(&pString->pRows[i].sprt[0][0], 1);
        setShadeTex(&pString->pRows[i].sprt[0][1], 1);

        pString->pRows[i].sprt[1][0] = pString->pRows[i].sprt[0][0];
        pString->pRows[i].sprt[1][1] = pString->pRows[i].sprt[0][1];

        pString->pRows[i].imageRect.x = vramX;
        pString->pRows[i].imageRect.y = vramY + row * SYSTEM_GLYPH_STRIP_HEIGHT;
        pString->pRows[i].imageRect.w = pString->imageWidth;
        pString->pRows[i].imageRect.h = SYSTEM_GLYPH_STRIP_HEIGHT;
        pString->pRows[i].rowWidth = 0;
        pString->pRows[i].clut = odd ? g_SystemPalette2 : g_SystemPalette1;
        pString->pRows[i].textureV = vramY + row * SYSTEM_GLYPH_STRIP_HEIGHT;
        pString->pRows[i].paletteIndex = odd;
        pString->pRows[i].stripSlot = i;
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

int SystemStringGetStopCode(SystemString* pString) {
    if (pString->flags & SYSTEM_STRING_FLAG_STOPPED) {
        return pString->stopCode;
    }

    return 0;
}

void SystemFormatNumberGlyphs(int value, int glyphSetBase, int showSign) {
    u32 divisor = SYSTEM_NUMBER_GLYPH_FIRST_DIVISOR;
    u16* pDigit = g_SystemNumberGlyphBuffer;
    u16* pEnd;
    u16* pScan;
    int i;
    int sign = showSign;
    s32 remaining;

    remaining = value;
    glyphSetBase *= SYSTEM_NUMBER_GLYPH_SET_STRIDE;

    if (sign != 0) {
        if (remaining >= 0) {
            sign = SYSTEM_NUMBER_GLYPH_PLUS;
        } else {
            remaining = -remaining;
            sign = SYSTEM_NUMBER_GLYPH_MINUS;
        }
    }

    for (i = 0; i < SYSTEM_NUMBER_GLYPH_DIGIT_COUNT; i++) {
        pDigit[i] = remaining / divisor + glyphSetBase;
        remaining %= divisor;
        divisor /= 10;
    }

    pEnd = &g_SystemNumberGlyphBuffer[SYSTEM_NUMBER_GLYPH_DIGIT_COUNT];
    pScan = pEnd - SYSTEM_NUMBER_GLYPH_SLOT_COUNT;
    pEnd[0] = SYSTEM_GLYPH_CODE_END;
    pEnd[-SYSTEM_NUMBER_GLYPH_SLOT_COUNT] = glyphSetBase;

    /* pEnd keeps the scan start so the end is re-formed as pEnd + 10 inside
       the loop; hoisting it here makes cse fold it to pEnd - 2 and reorg
       steal it into the bne delay slot. */
    pEnd = pScan;

    if ((glyphSetBase & 0xFFF0) == glyphSetBase) {
        for (;;) {
            if (pScan == pEnd + SYSTEM_NUMBER_GLYPH_DIGIT_COUNT) {
                goto scanDone;
            }
            pScan++;
            if (*pScan != glyphSetBase) {
                goto scanDone;
            }
        }
    }
scanDone:

    if (sign != 0) {
        *--pScan = sign + glyphSetBase;
    }

    SystemDecodeGlyphCodes(pScan);
}

void SystemStringSetCurrentData(SystemString* pString, void* pData) {
    void* pOld = pString->pCur;

    pString->pCur = pData;
    pString->pPrev = pOld;
    pString->flags |= SYSTEM_STRING_FLAG_DATA_OVERRIDE;
}

void SystemStringTypeText(SystemString* pString) {
    s32 count;
    u16 code;
    u16 secondByte;
    s32 advance;
    u16 width;
    s32 byte;
    s32 row;
    s32 curRow;
    s16 stringRef;
    s32 sign;
    s32 plus;
    u8* pCur;

    count = pString->glyphBudget;

    // The line is full: move to the next row of the window
    if (pString->lineWidth > pString->maxWidth) {
        pString->lineWidth = 0;
        pString->curRow++;
        pString->rowsStarted++;

        if (pString->curRow >= pString->maxRows) {
            pString->curRow = 0;
            pString->flags |= SYSTEM_STRING_FLAG_ROW_OVERFLOW;
        }

        if (pString->flags & SYSTEM_STRING_FLAG_ROW_OVERFLOW) {
            pString->pRows[pString->scrollRow].rowWidth = 0;
            pString->scrollRow++;

            if (pString->scrollRow >= pString->maxRows) {
                pString->scrollRow = 0;
            }
        }

        row = pString->rowsStarted % (pString->maxRows + 1);
        curRow = pString->curRow;
        pString->pRows[curRow].textureV = row / 2 * SYSTEM_GLYPH_STRIP_HEIGHT + pString->textureY;
        pString->pRows[curRow].clut = (row & 1) ? g_SystemPalette2 : g_SystemPalette1;
        pString->pRows[curRow].paletteIndex = row & 1;
        pString->pRows[curRow].stripSlot = row;
        pString->pRows[curRow].imageRect.y = pString->textureY + row / 2 * SYSTEM_GLYPH_STRIP_HEIGHT;
    }

    if (pString->endPending != 0) {
        pString->endPending = 0;
        pString->flags &= ~SYSTEM_STRING_FLAG_ACTIVE;
        return;
    }

    // code holds the byte being interpreted, then whatever argument it takes
    while (--count != -1) {
        byte = ((u8*)pString->pCur)[0];
        code = (u8)byte;

        if (code == 0x0) {
            // end of the entry: go back to the data the override replaced, or stop
            if (pString->flags & SYSTEM_STRING_FLAG_DATA_OVERRIDE) {
                pString->flags &= ~SYSTEM_STRING_FLAG_DATA_OVERRIDE;
                pString->pCur = (u8*)pString->pPrev + 1;
                continue;
            }

            pString->flags |= SYSTEM_STRING_FLAG_STOPPED;
            pString->stopCode = 1;
            pString->endPending = 1;
            return;
        } else if (code == 0x3) {
            // end of the entry
            pString->stopCode = 3;
            pString->flags |= SYSTEM_STRING_FLAG_STOPPED;
            pString->pCur = (u8*)pString->pCur + 1;
            return;
        } else if (code == 0xF) {
            switch (((u8*)pString->pCur)[1]) {
            case 0x0: // end of the entry: wait, then resume after these three bytes
                pString->waitFrames = ((u8*)pString->pCur)[2];
                pString->pCur = (u8*)pString->pCur + 3;
                return;
            case 0x1: // set how many codes a step types, 0 restores
                code = ((u8*)pString->pCur)[2];

                if (code != 0) {
                    count += code;
                    pString->savedGlyphsPerStep = pString->glyphsPerStep;
                    pString->glyphsPerStep = code;
                    pString->glyphBudget = code;
                } else {
                    pString->glyphsPerStep = pString->savedGlyphsPerStep;
                    pString->glyphBudget = pString->savedGlyphsPerStep;
                    pString->savedGlyphsPerStep = 0;
                }

                pString->pCur = (u8*)pString->pCur + 3;
                break;
            case 0x2: // end of the entry: wait, then resume after these three bytes
                pString->waitFrames = ((u8*)pString->pCur)[2];
                pString->pCur = (u8*)pString->pCur + 3;
                pString->endPending = 1;
                return;
            case 0x3: // render a string of the bank the next byte names
                code = ((u8*)pString->pCur)[2];
                secondByte = ((u8*)pString->pCur)[3];
                count++;
                pString->pCur = (u8*)pString->pCur + 3;
                SystemStringSetCurrentData(pString, GetStringEntry(g_SystemDataEntries->entries[code], secondByte));
                break;
            case 0x4: // render the string stringRef names
                pString->pCur = (u8*)pString->pCur + 1;

                switch ((stringRef = pString->stringRef) & 0xFF00) {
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
                code = ((u8*)pString->pCur)[2];
                pString->pCur = (u8*)pString->pCur + 2;

                if (code < 0x80) {
                    SystemStringSetCurrentData(pString, &g_GameState.strings[code]);
                } else if (((u8*)&g_GameState.fieldScriptMemory[0x1C2])[code] == SYSTEM_STRING_INDEX_NONE) {
                    SystemStringSetCurrentData(pString, GetStringEntry(g_SystemDataEntries->entries[0x1A], 0));
                } else {
                    SystemStringSetCurrentData(
                        pString, &g_GameState.strings[((u8*)&g_GameState.fieldScriptMemory[0x1C2])[code]]);
                }

                count++;
                break;
            case 0x6: // render a string of the weapon bank
                count++;
                code = ((u8*)pString->pCur)[2];
                pString->pCur = (u8*)pString->pCur + 2;
                SystemStringSetCurrentData(pString,
                                           GetStringEntry(g_SystemDataEntries->entries[SYSTEM_STRING_BANK_WEAPON], code));
                break;
            case 0x7: // render a string of bank 0x18
                count++;
                code = ((u8*)pString->pCur)[2];
                pString->pCur = (u8*)pString->pCur + 2;
                SystemStringSetCurrentData(pString, GetStringEntry(g_SystemDataEntries->entries[0x18], code));
                break;
            case 0x8: // render a string of bank 0x19
                count++;
                code = ((u8*)pString->pCur)[2];
                pString->pCur = (u8*)pString->pCur + 2;
                SystemStringSetCurrentData(pString, GetStringEntry(g_SystemDataEntries->entries[0x19], code));
                break;
            case 0x9: // draw one of the string's numbers
                sign = 0;
                plus = 0;
                pCur = (u8*)pString->pCur;
                goto formatNumber;
            case 0xA: // draw one of the string's numbers, with a sign
                sign = 1;
                pCur = (u8*)pString->pCur;
                plus = 0;
                goto formatNumber;
            case 0xB:
                pString->unk6D = ((u8*)pString->pCur)[2];
                pString->pCur = (u8*)pString->pCur + 2;
                break;
            case 0xC: // draw one of the string's numbers, with a plus sign
                sign = 1;
                pCur = (u8*)pString->pCur;
                plus = 1;
            formatNumber:
                code = pCur[2];
                count++;
                pString->pCur = pCur + 2;
                SystemFormatNumberGlyphs(pString->args[code], sign, plus);
                SystemStringSetCurrentData(pString, g_SystemGlyphDecodeBuffer);
                break;
            case 0xD: // end of the entry: wait on the upload before going on
                pString->waitFrames = ((u8*)pString->pCur)[2];
                pString->pCur = (u8*)pString->pCur + 3;
                pString->endPending = 1;
                pString->flags |= SYSTEM_STRING_FLAG_SKIPPABLE_WAIT;
                return;
            case 0xE: // set the delay between two glyphs
                pString->savedGlyphsPerStep = pString->glyphsPerStep;
                pString->glyphsPerStep = 1;
                pString->glyphBudget = 1;
                pString->charDelay = pString->charDelayReload = ((u8*)pString->pCur)[2];
                pString->pCur = (u8*)pString->pCur + 3;
                return;
            case 0xF: // render the string a button's name comes from
                code = ((u8*)pString->pCur)[2];
                pString->pCur = (u8*)pString->pCur + 2;
                count++;
                SystemStringSetCurrentData(pString,
                                           GetStringEntry(g_SystemDataEntries->entries[0x31], g_ControllerButtonMappings[code]));
                break;
            }
        } else if (code == 0x2) {
            // stop, and let the caller decide what to do with the string
            pString->stopCode = 2;
            pString->flags |= SYSTEM_STRING_FLAG_STOPPED | SYSTEM_STRING_FLAG_PAGE_BREAK;
            pString->pCur = (u8*)pString->pCur + 1;

            if (((u8*)pString->pCur)[0] == 1) {
                pString->pCur = (u8*)pString->pCur + 1;
            }

            return;
        } else if (code == 0x1) {
            // the line is full whatever is left of it: wrap on the next call
            pString->lineWidth = 100;
            pString->pCur = (u8*)pString->pCur + 1;
            return;
        } else {
            // any other byte is a glyph code
            advance = 1;

            if (code < g_SystemFontLeadByte) {
                code = 0;
                secondByte = (u8)byte;
            } else {
                secondByte = ((u8*)pString->pCur)[1];
                advance = 2;
            }

            width = SystemGetGlyphWidth(code, secondByte);

            // The glyph does not fit on this line: the wrap happens on the next call
            if (pString->maxWidth < pString->lineWidth + width) {
                pString->lineWidth += width;
                return;
            }

            SystemFontDrawGlyph(code, secondByte, (u16*)pString->pCharBuffer + pString->lineWidth, pString->imageWidth,
                          pString->pRows[pString->curRow].paletteIndex);
            pString->pCur = (void*)(advance + (mem_addr)pString->pCur);
            pString->lineWidth += width;
            pString->pRows[pString->curRow].rowWidth = pString->lineWidth;
        }
    }
}

















void SystemStringClearStateFlags(SystemString* pString) {
    pString->flags &= ~SYSTEM_STRING_FLAG_STOPPED;

    if (pString->flags & SYSTEM_STRING_FLAG_SKIPPABLE_WAIT) {
        pString->waitFrames = 0;
        pString->endPending = 0;
        pString->flags &= ~SYSTEM_STRING_FLAG_SKIPPABLE_WAIT;
    }
}

void SystemStringResetIfIdle(SystemString* pString) {
    if (pString->waitFrames == 0) {
        pString->endPending = 0;
        pString->flags &= SYSTEM_STRING_FLAG_NO_BACKDROP;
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
    pString->endPending = 0;
    pString->waitFrames = 0;
    pString->flags &= SYSTEM_STRING_FLAG_NO_BACKDROP;
    SystemStringFreeBufferStack(pString);
}

void SystemStringFree(SystemString* pString) {
    SystemStringReset(pString);
    HeapFree(pString->pRows);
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
    int row = pString->curRow - pString->scrollRow;

    if (row < 0) {
        row = pString->maxRows - 1;
    }

    return pString->y + row * pString->lineHeight;
}

void SystemStringSetColor(SystemString* pString, u8 red, u8 green, u8 blue) {
    SystemStringRow* pRow;
    int i;

    for (i = 0; i < pString->maxRows; i++) {
        pRow = &pString->pRows[i];

        pRow->sprt[1][1].r0 = red;
        pRow->sprt[1][0].r0 = red;
        pRow->sprt[0][1].r0 = red;
        pRow->sprt[0][0].r0 = red;
        pRow->sprt[1][1].g0 = green;
        pRow->sprt[1][0].g0 = green;
        pRow->sprt[0][1].g0 = green;
        pRow->sprt[0][0].g0 = green;
        pRow->sprt[1][1].b0 = blue;
        pRow->sprt[1][0].b0 = blue;
        pRow->sprt[0][1].b0 = blue;
        pRow->sprt[0][0].b0 = blue;
    }
}

void SystemStringSetHighlightRow(SystemString* pString, u8 row) {
    pString->highlightRow = row;
}

void SystemStringClearHighlightRow(SystemString* pString) {
    pString->highlightRow = SYSTEM_STRING_HIGHLIGHT_ROW_NONE;
}

// Width, in the units a row's width is counted in (4 VRAM units), at which the
// row's glyphs cross from the first texture page into the second
#define SYSTEM_STRING_PAGE_SPLIT_WIDTH 0x40

// A rendered string's flag bits that this unit only sets and clears
#define SYSTEM_STRING_FLAG_CLEAR_ROWS 0x20     // restart at the top with every row empty
#define SYSTEM_STRING_FLAG_FAST_FORWARD 0x100 // type three times the glyphs this frame
#define SYSTEM_STRING_FLAG_UPLOAD_WAIT 0x10 // an upload is in flight a frame longer

// AddPrim inlined: the backdrop tile goes into the ordering table through the
// two-word link below, the row sprites through func_80031798 and the draw mode
// through the AddPrim function itself.
#define SystemLinkPrim(pOt, pPrim)                                                             \
    (*(u_long*)(pPrim) = (*(u_long*)(pPrim) & 0xFF000000) | (*(u_long*)(pOt) & 0xFFFFFF),       \
     *(u_long*)(pOt) = (*(u_long*)(pOt) & 0xFF000000) | ((u_long)(pPrim) & 0xFFFFFF))

extern void func_80031798(void* pOt, void* pPrim);


void SystemStringUpdateAndDraw(SystemString* pString, u_long* pOt, int context) {
    SystemStringNode* pNode;
    int i;
    int row;

    if (!(pString->flags & SYSTEM_STRING_FLAG_ACTIVE)) {
        if (pString->bufferCount == 0) {
            return;
        }

        pNode = pString->pBufferStack;
        pString->pCur = pNode->pData;
        pString->pBufferStack = pString->pBufferStack->pNext;
        HeapFree(pNode);

        pString->bufferCount--;
        pString->flags = (pString->flags & SYSTEM_STRING_FLAG_NO_BACKDROP) | 0x24;
        if (pString->savedGlyphsPerStep != 0) {
            pString->glyphsPerStep = pString->savedGlyphsPerStep;
            pString->glyphBudget = pString->savedGlyphsPerStep;
            pString->savedGlyphsPerStep = 0;
        }
        pString->glyphBudget = pString->glyphsPerStep;
        pString->charDelayReload = 0;
        pString->charDelay = 0;
    }

    if (pString->flags & SYSTEM_STRING_FLAG_FAST_FORWARD) {
        pString->glyphBudget = pString->glyphsPerStep * 3;
    } else {
        pString->glyphBudget = pString->glyphsPerStep;
    }

    if (pString->flags & SYSTEM_STRING_FLAG_PAGE_BREAK) {
        if (!(pString->flags & SYSTEM_STRING_FLAG_STOPPED)) {
            pString->flags = (pString->flags & ~SYSTEM_STRING_FLAG_PAGE_BREAK) | SYSTEM_STRING_FLAG_CLEAR_ROWS;
        }
    }

    if (pString->flags & SYSTEM_STRING_FLAG_CLEAR_ROWS) {
        pString->scrollRow = 0;
        pString->rowsStarted = 0;
        pString->curRow = 0;
        pString->lineWidth = 0;
        pString->pRows[0].textureV = pString->textureY;
        pString->pRows[0].clut = g_SystemPalette1;
        pString->pRows[0].paletteIndex = 0;
        pString->pRows[0].imageRect.y = pString->textureY;
        for (row = 0; row < pString->maxRows; row++) {
            pString->pRows[row].rowWidth = 0;
        }
        pString->flags &= ~(SYSTEM_STRING_FLAG_CLEAR_ROWS | 0x1);
    }

    row = pString->scrollRow;
    for (i = 0; i < pString->maxRows; i++) {
        if (row >= pString->maxRows) {
            row = 0;
        }

        setShadeTex(&pString->pRows[row].sprt[context][1], pString->highlightRow != i);

        // The second half of the row is only drawn when the row is wider than
        // one texture page
        if (pString->pRows[row].rowWidth > SYSTEM_STRING_PAGE_SPLIT_WIDTH) {
            pString->pRows[row].sprt[context][1].v0 = pString->pRows[row].textureV;
            pString->pRows[row].sprt[context][1].clut = pString->pRows[row].clut;
            pString->pRows[row].sprt[context][1].y0 = pString->y + pString->lineHeight * i;
            pString->pRows[row].sprt[context][1].w =
                (pString->pRows[row].rowWidth - SYSTEM_STRING_PAGE_SPLIT_WIDTH) * 4;
            func_80031798(pOt, &pString->pRows[row].sprt[context][1]);
        }
        row++;
    }

    AddPrim(pOt, &pString->drawMode[1]);

    row = pString->scrollRow;
    for (i = 0; i < pString->maxRows; i++) {
        if (row >= pString->maxRows) {
            row = 0;
        }

        setShadeTex(&pString->pRows[row].sprt[context][0], pString->highlightRow != i);

        // The first half of a row is a whole texture page wide as soon as the
        // row's width passes the split
        if (pString->pRows[row].rowWidth != 0) {
            pString->pRows[row].sprt[context][0].v0 = pString->pRows[row].textureV;
            pString->pRows[row].sprt[context][0].clut = pString->pRows[row].clut;
            pString->pRows[row].sprt[context][0].y0 = pString->y + pString->lineHeight * i;
            if (pString->pRows[row].rowWidth > SYSTEM_STRING_PAGE_SPLIT_WIDTH) {
                pString->pRows[row].sprt[context][0].w = SYSTEM_TEXTURE_PAGE_WIDTH;
            } else {
                pString->pRows[row].sprt[context][0].w = pString->pRows[row].rowWidth * 4;
            }
            func_80031798(pOt, &pString->pRows[row].sprt[context][0]);
        }
        row++;
    }

    if (pString->waitFrames != 0) {
        pString->waitFrames--;
    } else if (pString->charDelay != 0) {
        pString->charDelay--;
    } else {
        pString->charDelay = pString->charDelayReload;

        if (!(pString->flags & (SYSTEM_STRING_FLAG_PAGE_BREAK | SYSTEM_STRING_FLAG_STOPPED |
                                SYSTEM_STRING_FLAG_UPLOAD_WAIT))) {
            SystemStringTypeText(pString);
            LoadImage(&pString->pRows[pString->curRow].imageRect, pString->pCharBuffer);
        }
    }

    if (pString->waitFrames != 0) {
        if (--pString->waitFrames == -1) {
            pString->flags &= ~SYSTEM_STRING_FLAG_UPLOAD_WAIT;
        }
    }

    if (!(pString->flags & SYSTEM_STRING_FLAG_NO_BACKDROP)) {
        setXY0Fast(&pString->backdropTile[context], pString->x - SYSTEM_STRING_BACKDROP_MARGIN_X,
                   pString->y - SYSTEM_STRING_BACKDROP_MARGIN_Y);
        setWHFast(&pString->backdropTile[context], (pString->maxWidth | 1) * 4 + SYSTEM_STRING_BACKDROP_PAD_WIDTH,
                  pString->maxRows * pString->lineHeight + SYSTEM_STRING_BACKDROP_PAD_HEIGHT);
        addPrim(pOt, &pString->backdropTile[context]);
    }

    pString->flags &= ~SYSTEM_STRING_FLAG_FAST_FORWARD;
    AddPrim(pOt, &pString->drawMode[0]);
}







// Glyph budget that types a whole entry in one SystemStringTypeText call
#define SYSTEM_STRING_ENTRY_GLYPH_BUDGET 100

// Render string entry to a buffer
int SystemRenderStringEntry(void* pCur, void* pCharBuffer, int maxWidth, int plane) {
    SystemString* pString = &g_SystemString;
    int glyphBudget;

    g_SystemString.maxWidth = maxWidth;
    g_SystemString.maxRows = 1;
    g_SystemString.maxWidth = maxWidth | 1;
    g_SystemString.spriteWidth = (s16)(maxWidth | 1) * SYSTEM_STRING_VRAM_UNITS_PER_WIDTH;
    glyphBudget = SYSTEM_STRING_ENTRY_GLYPH_BUDGET;
    g_SystemString.pCur = pCur;
    g_SystemString.imageWidth = (maxWidth | 1) + SYSTEM_STRING_IMAGE_PAD_WIDTH;
    g_SystemString.glyphsPerStep = 1;
    do {
        g_SystemString.waitFrames = 0;
        g_SystemString.endPending = 0;
        g_SystemString.savedGlyphsPerStep = 0;
        g_SystemString.pCharBuffer = pCharBuffer;
        g_SystemString.flags = 0;
        g_SystemString.curRow = 0;
        g_SystemString.lineWidth = 0;
        g_SystemString.glyphBudget = glyphBudget;
    } while (0);
    g_SystemStringRowsAlias = &g_SystemStringRow;
    g_SystemStringRow.rowWidth = 0;
    g_SystemStringRow.paletteIndex = plane & 1;

    // The do/while block above and the two hoisted locals are load-bearing:
    // without them gcc hoists the constant stores above the group (28.31%), and
    // pString is what puts the group's lui/addiu for $a0 at its head.
    SystemStringTypeText(pString);

    return g_SystemString.pRows->rowWidth * SYSTEM_STRING_VRAM_UNITS_PER_WIDTH;
}


int SystemGetGlyphWidth(u16 firstByte, u16 secondByte) {
    if (firstByte == 0) {
        if (secondByte - g_SystemFontSingleByteCodeBase < g_SystemFontNarrowGlyphCount) {
            return SYSTEM_GLYPH_WIDTH_NARROW;
        }

        return SYSTEM_GLYPH_WIDTH_WIDE;
    }

    if (firstByte == g_SystemFontLeadByte) {
        if (secondByte < g_SystemFontNarrowTrailByteCount) {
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

// The pixels PIXELS of a destination word when the glyph row in `word` has BIT set
#define SYSTEM_FONT_PIXEL(BIT, PIXELS) ((word & (BIT)) ? (PIXELS) : 0)

// One glyph set's copy of the row loop: SHIFT is the set's bit offset inside a
// 4bpp pixel of the destination row and CLEAR_PIXELS the other set's pair, which
// every word the glyph is drawn into is cleared with first. A set bit draws its
// own pixel in color 1 and an outline in color 2 around it: the rows above and
// below get the same `bits`, the glyph's own row the pixel between two outline pixels.
#define SYSTEM_FONT_DRAW_GLYPH_SET(SHIFT, CLEAR_PIXELS)                                                      \
    pDest[0] &= CLEAR_PIXELS;                                                                                \
    pDest[1] &= CLEAR_PIXELS;                                                                                \
    pDest[2] &= CLEAR_PIXELS;                                                                                \
    pDest += rowStride;                                                                                      \
    pDest[0] &= CLEAR_PIXELS;                                                                                \
    pDest[1] &= CLEAR_PIXELS;                                                                                \
    pDest[2] &= CLEAR_PIXELS;                                                                                \
    for (i = 0; i < SYSTEM_FONT_GLYPH_ROW_COUNT; pDest += rowStride, i++) {                                  \
        pDest[rowStride] &= CLEAR_PIXELS;                                                                    \
        pDest[rowStride + 1] &= CLEAR_PIXELS;                                                                \
        pDest[rowStride + 2] &= CLEAR_PIXELS;                                                                \
        word = *pGlyph++;                                                                                    \
        bits = SYSTEM_FONT_PIXEL(0x80, 0x222 << SHIFT) | SYSTEM_FONT_PIXEL(0x40, 0x2220 << SHIFT) |          \
               SYSTEM_FONT_PIXEL(0x20, 0x2200 << SHIFT) | SYSTEM_FONT_PIXEL(0x10, 0x2000 << SHIFT);          \
        pDest[-rowStride] |= bits;                                                                           \
        pDest[rowStride] |= bits;                                                                            \
        pDest[0] |= SYSTEM_FONT_PIXEL(0x80, 0x212 << SHIFT) | SYSTEM_FONT_PIXEL(0x40, 0x2120 << SHIFT) |     \
                    SYSTEM_FONT_PIXEL(0x20, 0x1200 << SHIFT) | SYSTEM_FONT_PIXEL(0x10, 0x2000 << SHIFT);     \
        bits = SYSTEM_FONT_PIXEL(0x20, 0x2 << SHIFT) | SYSTEM_FONT_PIXEL(0x10, 0x22 << SHIFT) |              \
               SYSTEM_FONT_PIXEL(0x8, 0x222 << SHIFT) | SYSTEM_FONT_PIXEL(0x4, 0x2220 << SHIFT) |            \
               SYSTEM_FONT_PIXEL(0x2, 0x2200 << SHIFT) | SYSTEM_FONT_PIXEL(0x1, 0x2000 << SHIFT);            \
        pDest[-rowStride + 1] |= bits;                                                                       \
        pDest[rowStride + 1] |= bits;                                                                        \
        pDest[1] |= SYSTEM_FONT_PIXEL(0x20, 0x2 << SHIFT) | SYSTEM_FONT_PIXEL(0x10, 0x21 << SHIFT) |         \
                    SYSTEM_FONT_PIXEL(0x8, 0x212 << SHIFT) | SYSTEM_FONT_PIXEL(0x4, 0x2120 << SHIFT) |       \
                    SYSTEM_FONT_PIXEL(0x2, 0x1200 << SHIFT) | SYSTEM_FONT_PIXEL(0x1, 0x2000 << SHIFT);       \
        bits = SYSTEM_FONT_PIXEL(0x2, 0x2 << SHIFT) | SYSTEM_FONT_PIXEL(0x1, 0x22 << SHIFT) |                \
               SYSTEM_FONT_PIXEL(0x8000, 0x222 << SHIFT) | SYSTEM_FONT_PIXEL(0x4000, 0x2220 << SHIFT) |      \
               SYSTEM_FONT_PIXEL(0x2000, 0x2200 << SHIFT) | SYSTEM_FONT_PIXEL(0x1000, 0x2000 << SHIFT);      \
        pDest[-rowStride + 2] |= bits;                                                                       \
        pDest[rowStride + 2] |= bits;                                                                        \
        pDest[2] |= SYSTEM_FONT_PIXEL(0x2, 0x2 << SHIFT) | SYSTEM_FONT_PIXEL(0x1, 0x21 << SHIFT) |           \
                    SYSTEM_FONT_PIXEL(0x8000, 0x212 << SHIFT) | SYSTEM_FONT_PIXEL(0x4000, 0x2120 << SHIFT) | \
                    SYSTEM_FONT_PIXEL(0x2000, 0x1200 << SHIFT) | SYSTEM_FONT_PIXEL(0x1000, 0x2000 << SHIFT); \
    }

// Draw one glyph bitmap into a rendered row's pixel buffer, spreading each
// bitmap row over the row above and the row below it. pDest points one row into
// the buffer, rowStride is the buffer's row width in pixels and plane picks
// which of the two glyph sets of the page the pixels belong to.
void SystemFontDrawGlyph(u16 firstByte, u16 secondByte, u16* pDest, s16 rowStride, int plane) {
    u16* pGlyph;
    u16 word;
    u16 bits;
    int i;
    int glyphSet = plane;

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

    if (glyphSet == 0) {
        SYSTEM_FONT_DRAW_GLYPH_SET(0, SYSTEM_FONT_PLANE0_CLEAR)
    } else {
        SYSTEM_FONT_DRAW_GLYPH_SET(2, SYSTEM_FONT_PLANE1_CLEAR)
    }
}






















