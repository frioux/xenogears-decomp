#ifndef _XENO_SAVE_MENU_NAME_ENTRY_H
#define _XENO_SAVE_MENU_NAME_ENTRY_H

#include "psyq/libgpu.h"
#include "psyq/libgte.h"

// The name entry screen's glyph grid: NAME_ENTRY_GROUP_COUNT blocks side by side,
// each NAME_ENTRY_GROUP_ROWS lines of NAME_ENTRY_GROUP_COLUMNS cells, of which the
// cursor reaches the first NAME_ENTRY_CURSOR_ROWS lines.
#define NAME_ENTRY_GROUP_COUNT 4
#define NAME_ENTRY_GROUP_ROWS 9
#define NAME_ENTRY_GROUP_COLUMNS 6 // five glyphs and a spacer
#define NAME_ENTRY_LINE_COUNT (NAME_ENTRY_GROUP_COUNT * NAME_ENTRY_GROUP_ROWS)
#define NAME_ENTRY_CURSOR_ROWS 5
#define NAME_ENTRY_CURSOR_COLUMNS 23

// Bytes of a name in u16 glyph codes, and in the encoded text of a StringEntry
#define NAME_ENTRY_CODES_SIZE 0x14
#define NAME_ENTRY_NAME_SIZE 0x14
// How many names one visit can set (SystemMenu.nameEntryIds)
#define NAME_ENTRY_NAME_COUNT 3

// Glyph codes of the grid and of the name being edited
#define NAME_ENTRY_GLYPH_BLANK 0x0F // empty cell, and an erased character
#define NAME_ENTRY_GLYPH_PADDING 0x1C // fills the edit buffer past the name
#define NAME_ENTRY_GLYPH_END 0x1F // terminates the name; on the grid, the finish cell
#define NAME_ENTRY_GLYPH_SPACE 0xC3
#define NAME_ENTRY_GLYPH_GAP 0xCF
#define NAME_ENTRY_GLYPH_ROW_END 0xFF
// The space character in a StringEntry's encoded text
#define NAME_ENTRY_TEXT_SPACE 0x4F

// The overlay's work area in g_Menu->pUnusedBuffer (the shops only allocate it).
typedef struct {
    /* 0x000 */ POLY_FT4 polysLabel0[2];
    /* 0x050 */ POLY_FT4 polysLabel1[2];
    /* 0x0A0 */ POLY_FT4 polysLabel2[4];
    /* 0x140 */ POLY_FT4 polysBox[2];
    // The grid's text lines, a prim per render context, then the name being edited
    /* 0x190 */ union {
        POLY_FT4 all[(NAME_ENTRY_LINE_COUNT + 1) * 2];
        POLY_FT4 lines[NAME_ENTRY_LINE_COUNT + 1][2]; // line NAME_ENTRY_LINE_COUNT is the name
    } text;
    /* 0xD20 */ LINE_F3 cursorTopLines[2];
    /* 0xD50 */ LINE_F3 cursorBottomLines[2];
    /* 0xD80 */ LINE_F2 nameCursorLines[2];
    /* 0xDA0 */ SVECTOR boxVertices[4];
    /* 0xDC0 */ SVECTOR nameVertices[4];
    /* 0xDE0 */ u8 labelRenderContext;
    /* 0xDE1 */ u8 boxRenderContext;
    /* 0xDE2 */ u8 gridRenderContext;
    /* 0xDE3 */ u8 nameRenderContext;
    /* 0xDE4 */ u8 cursorRenderContext;
    /* 0xDE5 */ u8 isBuilt;
    /* 0xDE6 */ u8 isAcceptingInput;
    /* 0xDE7 */ u8 blinkTimer;
    /* 0xDE8 */ u8 cursorPosition; // Character of the name the next glyph replaces
    /* 0xDE9 */ u8 maxLength;
    /* 0xDEA */ u8 label2Count;
    /* 0xDEB */ u8 padDEB;
} MenuNameEntry; // Size: 0xDEC

#define NAME_ENTRY ((MenuNameEntry*)g_Menu->pUnusedBuffer)

extern u8 g_NameEntryGlyphGrid[NAME_ENTRY_LINE_COUNT * NAME_ENTRY_GROUP_COLUMNS];

// main/window
void func_801C505C(u_char isInitialization);
void func_801C50C0(u_char isInitialization);
void func_801C5124(u_char isInitialization);
void func_801C5188(u_char isInitialization);
void func_801C51EC(u_char isInitialization);
void func_801C5250(u_char isInitialization);
void func_801C52B4(u_char isInitialization);
void func_801C58B8(void);
void func_801C5A30(void);
void func_801C5ABC(MenuString* pString, int index, s32 texVOffset, u32 attributes);
void func_801C5EAC(void);
void func_801C5F08(void);
void func_801C60BC(void);
void func_801C6408(SVECTOR* pVertices, u_short x, u_short y, u_short width, u_short height);
void func_801C7A18(u_char index);
void func_801C7AA4(u_char windowIndex, u_short x, u_short y, u_short width, u_short height, u_char shouldInitializeHandle, u8 useDefaultMatrix, int zIndex, u_char hasScrollBar);
void func_801C989C(u_char soundEffectId);
void func_801C9C34(void);
void func_801C9D5C(u_char mode);
void func_801C9F1C(void);
void func_801C9F60(void);
void func_801C9F90(void);

// main/save
void NameEntryCreateModalStrings(u_char stringIndex);
void NameEntryFreeModalStrings(void);
void NameEntryFree(void);
void NameEntryBuildPrims(void);
void NameEntryOpen(void);
void NameEntryUploadName(u8* pText);
void NameEntryLoadName(u8* pCodes, u8* pText);
u8 NameEntryGetNameLength(u8* pCodes);
void NameEntryRun(void);
void NameEntryMain(void);

#endif
