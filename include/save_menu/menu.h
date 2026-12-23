// Private to the save menu overlay (memory card save/load and name entry).
#ifndef SAVE_MENU_MENU_H
#define SAVE_MENU_MENU_H

#include "system/menu.h"

#define SAVE_MENU_GLYPH_COUNT 36

// g_ShopIndex is the menu's argument. For name entry, arguments below this are
// character ids; the rest index SaveMenuNameEntryTable.gearPortraitIds
#define SAVE_MENU_CHARACTER_ARGUMENT_END 11

// The name entry screen's prims, held in g_Menu->pUnusedBuffer
typedef struct {
    /* 0x000 */ POLY_FT4 captionPolys[2];
    /* 0x050 */ POLY_FT4 subCaptionPolys[2];
    /* 0x0A0 */ POLY_FT4 markPolys[2 * 2]; // Indexed [mark * 2 + render context]
    /* 0x140 */ POLY_FT4 portraitPolys[2];
    /* 0x190 */ POLY_FT4 glyphPolys[SAVE_MENU_GLYPH_COUNT * 2]; // Indexed [glyph * 2 + render context]
    /* 0xCD0 */ POLY_FT4 typedNamePolys[2];
    /* 0xD20 */ LINE_F3 frameTopLines[2];
    /* 0xD50 */ LINE_F3 frameBottomLines[2];
    /* 0xD80 */ LINE_F2 cursorLines[2]; // Blinking underline below the next letter
    /* 0xDA0 */ SVECTOR portraitVertices[4];
    /* 0xDC0 */ SVECTOR typedNameVertices[4];
    /* 0xDE0 */ u8 captionRenderContext; // Of the caption, sub caption and mark polys
    /* 0xDE1 */ u8 portraitRenderContext;
    /* 0xDE2 */ u8 glyphRenderContext;
    /* 0xDE3 */ u8 typedNameRenderContext;
    /* 0xDE4 */ u8 frameRenderContext;
    /* 0xDE5 */ u8 shouldRenderPortrait; // Also the typed name
    /* 0xDE6 */ u8 shouldRender;
    /* 0xDE7 */ u8 cursorBlinkTimer;
    /* 0xDE8 */ u8 cursorColumn;
    /* 0xDE9 */ u8 maxNameLength;
    /* 0xDEA */ u8 markCount;
    /* 0xDEB */ u8 padDEB;
} SaveMenuNameEntry; // Size: 0xDEC

// What name entry shows and edits, by menu argument
typedef struct {
    /* 0x00 */ u8 gearPortraitIds[0x20]; // Indexed by argument - SAVE_MENU_CHARACTER_ARGUMENT_END
    /* 0x20 */ u8 nameIds[1][3]; // Indexed by argument
} SaveMenuNameEntryTable;

#define SAVE_MENU_NAME_ENTRY ((SaveMenuNameEntry*)g_Menu->pUnusedBuffer)

void SaveMenuInitialize(void);
void SaveMenuCardDataManager(u_char isInitialization);
void SaveMenuManagerManager(u_char isInitialization);
void SaveMenuSelectionMenuManager(u_char isInitialization);
void SaveMenuSubMenuPrimsManager(u_char isInitialization);
void SaveMenuDressingRoomManager(u_char isInitialization);
void SaveMenuCursorPrimsManager(u_char isInitialization);
void SaveMenuNameEntryManager(u_char isInitialization);
void SaveMenuResetRenderContext(void);
void SaveMenuInitializeMenuStrings(void);
void SaveMenuInitializeWindowBorders(void);
void SaveMenuHidePointerCursor(void);
void SaveMenuInitializeCursorPrims(void);
void SaveMenuSetQuadVertices(SVECTOR* pVertices, u_short x, u_short y, u_short width, u_short height);
void SaveMenuSetPolySemiTransGrey(P_TAG* pPrim);
void SaveMenuSetWindow(u_char index, u_short x, u_short y, u_short width, u_short height, u_char useDefaultMatrix, int zIndex, u_char hasScrollBar);
void SaveMenuFreeWindow(u_char index);
void SaveMenuInitializeWindow(u_char windowIndex, u_short x, u_short y, u_short width, u_short height, u_char shouldInitializeHandle, u8 useDefaultMatrix, int zIndex, u_char hasScrollBar);
void SaveMenuPlaySoundEffect(u_char soundEffectId);
void SaveMenuPollInput(void);
void SaveMenuUpdateAndRender(void);
void SaveMenuInitializePointerCursors(u_char mode);
void SaveMenuFreePointerCursors(void);
void SaveMenuStartOpenAnimation(void);
void SaveMenuStartCloseMenuTransition(void);

#endif
