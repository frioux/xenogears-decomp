// Private to the overlay that lets the player name a character or gear.
#ifndef NAME_ENTRY_NAME_ENTRY_H
#define NAME_ENTRY_NAME_ENTRY_H

#include "system/menu.h"

// g_ShopIndex is the menu's argument. For name entry, arguments below this are
// character ids; the rest index NameEntryTable.gearPortraitIds
#define NAME_ENTRY_CHARACTER_ARGUMENT_END 11

// The name entry screen's glyph grid: NAME_ENTRY_GROUP_COUNT blocks side by side,
// each NAME_ENTRY_GROUP_ROWS lines of NAME_ENTRY_GROUP_COLUMNS cells, of which the
// cursor reaches the first NAME_ENTRY_CURSOR_ROWS lines.
#define NAME_ENTRY_GROUP_COUNT 4
#define NAME_ENTRY_GROUP_ROWS 9
#define NAME_ENTRY_GROUP_COLUMNS 6 // five glyphs and a spacer
#define NAME_ENTRY_GROUP_GLYPHS (NAME_ENTRY_GROUP_COLUMNS - 1)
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
    /* 0x000 */ POLY_FT4 title0IconPolys[2]; // Left of g_Menu->titleStrings[0]
    /* 0x050 */ POLY_FT4 title3IconPolys[2]; // Left of g_Menu->titleStrings[3]
    /* 0x0A0 */ POLY_FT4 finishCellPolys[2 * 2]; // Indexed [poly * 2 + render context]
    /* 0x140 */ POLY_FT4 portraitPolys[2];
    // The grid's text lines, a prim per render context, then the name being edited
    /* 0x190 */ union {
        POLY_FT4 all[(NAME_ENTRY_LINE_COUNT + 1) * 2];
        POLY_FT4 lines[NAME_ENTRY_LINE_COUNT + 1][2]; // line NAME_ENTRY_LINE_COUNT is the name
    } text;
    /* 0xD20 */ LINE_F3 gridCursorTopLines[2];
    /* 0xD50 */ LINE_F3 gridCursorBottomLines[2];
    /* 0xD80 */ LINE_F2 nameCursorLines[2]; // Blinking underline below the next letter
    /* 0xDA0 */ SVECTOR portraitVertices[4];
    /* 0xDC0 */ SVECTOR nameVertices[4];
    /* 0xDE0 */ u8 iconRenderContext; // Of the title icon and finish cell polys
    /* 0xDE1 */ u8 portraitRenderContext;
    /* 0xDE2 */ u8 gridRenderContext;
    /* 0xDE3 */ u8 nameRenderContext;
    /* 0xDE4 */ u8 gridCursorRenderContext;
    /* 0xDE5 */ u8 shouldRenderPortrait; // Also the name
    /* 0xDE6 */ u8 shouldRenderGrid; // Also the icons and both cursors
    /* 0xDE7 */ u8 blinkTimer;
    /* 0xDE8 */ u8 cursorPosition; // Character of the name the next glyph replaces
    /* 0xDE9 */ u8 maxLength;
    /* 0xDEA */ u8 finishCellPolyCount;
    /* 0xDEB */ u8 unkDEB;
} NameEntryScreen; // Size: 0xDEC

#define NAME_ENTRY ((NameEntryScreen*)g_Menu->pUnusedBuffer)

// What name entry shows and edits, by menu argument
typedef struct {
    /* 0x00 */ u8 gearPortraitIds[0x20]; // Indexed by argument - NAME_ENTRY_CHARACTER_ARGUMENT_END
    /* 0x20 */ u8 nameIds[1][NAME_ENTRY_NAME_COUNT]; // Indexed by argument
} NameEntryTable;

extern u8 g_NameEntryGlyphGrid[NAME_ENTRY_LINE_COUNT * NAME_ENTRY_GROUP_COLUMNS];

// main/window
void NameEntryInitialize(void);
void NameEntryCardDataManager(u_char isInitialization);
void NameEntryManagerManager(u_char isInitialization);
void NameEntrySelectionMenuManager(u_char isInitialization);
void NameEntrySubMenuPrimsManager(u_char isInitialization);
void NameEntryDressingRoomManager(u_char isInitialization);
void NameEntryCursorPrimsManager(u_char isInitialization);
void NameEntryScreenManager(u_char isInitialization);
void NameEntryResetRenderContext(void);
void NameEntrySetStringPrimitives(MenuString* pString, int index, s32 texVOffset, u32 attributes);
void NameEntryInitializeMenuStrings(void);
void NameEntryInitializeWindowBorders(void);
void NameEntryHidePointerCursor(void);
void NameEntryInitializeCursorPrims(void);
void NameEntrySetQuadVertices(SVECTOR* pVertices, u_short x, u_short y, u_short width, u_short height);
void NameEntrySetPolySemiTransGrey(P_TAG* pPrim);
void NameEntrySetWindow(u_char index, u_short x, u_short y, u_short width, u_short height, u_char useDefaultMatrix, int zIndex, u_char hasScrollBar);
void NameEntryFreeWindow(u_char index);
void NameEntryInitializeWindow(u_char windowIndex, u_short x, u_short y, u_short width, u_short height, u_char shouldInitializeHandle, u8 useDefaultMatrix, int zIndex, u_char hasScrollBar);
void NameEntryPlaySoundEffect(u_char soundEffectId);
void NameEntryPollInput(void);
void NameEntryUpdateAndRender(void);
void NameEntryInitializePointerCursors(u_char mode);
void NameEntryFreePointerCursors(void);
void NameEntryStartOpenAnimation(void);
void NameEntryStartCloseMenuTransition(void);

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
