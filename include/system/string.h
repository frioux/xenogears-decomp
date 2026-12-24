#ifndef _XENO_SYSTEM_STRING_H
#define _XENO_SYSTEM_STRING_H

#include "psyq/libgpu.h"

// SystemString.flags bits
#define SYSTEM_STRING_FLAG_NO_BACKDROP 0x2   // no tile behind the text; the only flag a reset keeps
#define SYSTEM_STRING_FLAG_STOPPED 0x8       // rendering stopped, stopCode says why
#define SYSTEM_STRING_FLAG_DATA_OVERRIDE 0x80 // pCur is an override of pPrev
#define SYSTEM_STRING_FLAG_SKIPPABLE_WAIT 0x200     // the running wait can be cut short, see SystemStringClearStateFlags
#define SYSTEM_STRING_FLAG_ACTIVE 0x4    // a pushed buffer is being typed out
#define SYSTEM_STRING_FLAG_PAGE_BREAK 0x40  // stop code 2: hold until resumed, then clear the rows
// The text passed the last row, so the oldest row of the window moves up
#define SYSTEM_STRING_FLAG_ROW_OVERFLOW 0x1
#define SYSTEM_STRING_FLAG_CLEAR_ROWS 0x20     // restart at the top with every row empty
#define SYSTEM_STRING_FLAG_FAST_FORWARD 0x100 // type three times the glyphs this frame
#define SYSTEM_STRING_FLAG_UPLOAD_WAIT 0x10 // an upload is in flight a frame longer

// highlightRow value that highlights no row
#define SYSTEM_STRING_HIGHLIGHT_ROW_NONE 0xFF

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

// SystemStringInit and SystemStringSetHighlightRow are declared by their callers: the field
// overlay passes ints, without the narrowing the definitions' s16 and u8 parameters imply.
extern int SystemStringGetStopCode(SystemString* pString);
extern void SystemStringSetCurrentData(SystemString* pString, void* pData);
extern void SystemStringTypeText(SystemString* pString);
extern void SystemStringClearStateFlags(SystemString* pString);
extern void SystemStringResetIfIdle(SystemString* pString);
extern void SystemStringFreeBufferStack(SystemString* pString);
extern void SystemStringReset(SystemString* pString);
extern void SystemStringFree(SystemString* pString);
extern int SystemStringPushBuffer(SystemString* pString, void* pData);
extern int SystemStringGetColumnOffset(SystemString* pString);
extern int SystemStringGetRowOffset(SystemString* pString);
extern void SystemStringSetColor(SystemString* pString, u8 red, u8 green, u8 blue);
extern void SystemStringClearHighlightRow(SystemString* pString);
extern void SystemStringUpdateAndDraw(SystemString* pString, u_long* pOt, int context);

extern void* GetAccessoryName(int entryId);
extern void* GetGearAccessoryName(int entryId);
extern void* GetGearWeaponName(int entryId);
extern void* GetStringEntryFromBank(int groupIndex, int entryId);
extern void* GetStringEntryFromBank12(int entryId);
extern void* GetStringEntryFromBank14(int entryId);
extern void* GetStringEntryFromBank30(int entryId);
extern void* GetStringEntryFromBank34(int entryId);
extern void* GetWeaponName(int entryId);
extern int SystemRenderStringEntry(void* pCur, void* pCharBuffer, int maxWidth, int plane);
extern void* GetStringEntry(void* stringData, u32 entry);
extern void SystemTransferPaletteToVRAM(short xDest, short yDest);

extern int DialogGetHeight(DialogDataHeader* pDialogData, int dialogIndex);
extern int DialogGetWidth(DialogDataHeader* pDialogData, int dialogIndex);
extern void* GetItemName(int entryId);
extern void* GetStringEntryFromBank1C(int groupIndex, int entryId);
extern void SystemDecodeGlyphCodesN(u16* pInput, u8* pOutput, int count);
extern int SystemEncodeGlyphCodes(u8* pInput, u16* pOutput);
extern void SystemInitializeData(void* pSystemData);
extern void SystemInitializeFont(SystemFontFileHeader* pFontFile);
extern void SystemStringSetHighlightRow(SystemString* pString, s32 row);

extern void SystemFontDrawGlyph(u16 firstByte, u16 secondByte, u16* pDest, s16 rowStride, int plane);
extern int SystemGetGlyphWidth(u16 firstByte, u16 secondByte);

extern void SystemStringInit(SystemString* pString, s16 vramX, s16 vramY, s16 x, s16 y, s16 maxWidth, s16 maxRows);

#endif
