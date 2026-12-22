#ifndef MENU_PRIM_BUFFER_H
#define MENU_PRIM_BUFFER_H

#include "common.h"
#include "main/game.h"
#include "psyq/libgpu.h"

#define MENU_GLYPH_CELL_COUNT 0x20 // glyph cells of the menu font, one quad pair each in the prim buffer
#define MENU_ICON_COUNT 16 // icon quads packed in the shared prim buffer
#define MENU_PLAY_TIME_GLYPH_COUNT 11 // glyph quads of the play time string in the shared prim buffer

// One party slot's prim context in the scratch prim buffer g_Menu->pPrimBuffer
// (allocated in misc11's MenuAllocatePrimBuffer): the portrait quad, the slot label,
// the six three-digit stat strings, the highlight quad, then the counts and render
// contexts those strings were packed with.  The prims of one string hold two per
// glyph, one per render context, which is what the [glyph][context] shapes are.
typedef struct {
    /* 0x000 */ POLY_FT4 portrait[2]; // Portrait quad, one prim per render context
    /* 0x050 */ POLY_FT4 labelGlyphs[9][2];
    /* 0x320 */ POLY_FT4 statGlyphs0[3][2];
    /* 0x410 */ POLY_FT4 statGlyphs1[3][2];
    /* 0x500 */ POLY_FT4 statGlyphs2[3][2];
    /* 0x5F0 */ POLY_FT4 statGlyphs3[3][2];
    /* 0x6E0 */ POLY_FT4 statGlyphs4[2][2];
    /* 0x780 */ POLY_FT4 statGlyphs5[2][2];
    /* 0x820 */ POLY_FT4 highlight[2];
    /* 0x870 */ u8 statCount0;
    /* 0x871 */ u8 statCount1;
    /* 0x872 */ u8 statCount2;
    /* 0x873 */ u8 statCount3;
    /* 0x874 */ u8 statCount4;
    /* 0x875 */ u8 statCount5;
    /* 0x876 */ u_char labelRenderContext;
    /* 0x877 */ u_char renderContext;
    /* 0x878 */ u_char enabled; // Packed by MenuDrawCharacterSlots, 0 = the slot stays blank
    /* 0x879 */ u_char highlightRenderContext;
    /* 0x87A */ u_char labelGlyphCount;
    /* 0x87B */ u8 pad87B;
} MenuSlotPrimBlock; // Size: 0x87C

// The scratch prim buffer g_Menu->pPrimBuffer.
typedef struct {
    /* 0x0000 */ POLY_FT4 glyphQuads[MENU_GLYPH_CELL_COUNT * 2]; // Menu glyph cells, indexed [cell * 2 + renderContext]
    /* 0x0A00 */ POLY_FT4 slotHighlightQuads[2]; // Quad behind a party slot, one per render context
    /* 0x0A50 */ POLY_G4 slotHighlightShades[2]; // Dim quad drawn behind the highlight
    /* 0x0A98 */ MenuSlotPrimBlock slots[MAX_PARTY_MEMBERS];
    /* 0x240C */ POLY_FT4 playTimeGlyphs[MENU_PLAY_TIME_GLYPH_COUNT][2];
    /* 0x277C */ POLY_FT4 iconQuads[MENU_ICON_COUNT * 2]; // Indexed [icon * 2 + renderContext]
    /* 0x2C7C */ POLY_FT4 saveNumberPrims[4][2];
    /* 0x2DBC */ u8 slotPrimsBuilt; // Set by misc12's MenuUpdateCharacterWindow once the slots were packed
} MenuPrimBuffer; // Size: 0x2DC0

// One character cell's prims, g_Menu->pCellPrimBlocks[] (allocated in misc11's
// MenuCreateCellPrimBlocks): the glyph quad, the two border lines and the shade behind
// it, one of each per render context, then the vertices they are transformed from.
typedef struct {
    /* 0x000 */ POLY_FT4 quads[2];
    /* 0x050 */ LINE_F3 lines[2][2]; // [line][render context]
    /* 0x0B0 */ POLY_F4 shades[2];
    /* 0x0E0 */ SVECTOR quadVerts[4]; // Source vertices of quads and shades
    /* 0x100 */ SVECTOR lineVerts[2][4]; // Source vertices of lines[line]
    /* 0x140 */ DR_MODE drawModes[2];
} MenuCellPrimBlock; // Size: 0x158

#endif
