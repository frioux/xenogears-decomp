#ifndef MENU_GEAR_WINDOW_H
#define MENU_GEAR_WINDOW_H

#include "common.h"
#include "system/menu.h"

// The gear window's prim buffer, g_Menu->pGearWindowPrims: quads first, then the vertices
// each quad is transformed from, then how many quads each group built. Every quad array
// holds two per item, one per render context, and is indexed [item * 2 + renderContext].
typedef struct {
    /* 0x0000 */ POLY_FT4 portraitPrims[2];
    /* 0x0050 */ POLY_FT4 namePrims[2];
    /* 0x00A0 */ POLY_FT4 iconPrims[33 * 2];
    /* 0x0AF0 */ POLY_FT4 levelPrims[3 * 2];
    /* 0x0BE0 */ POLY_FT4 unk63Prims[3 * 2]; // GameCharacter.unk63
    /* 0x0CD0 */ POLY_FT4 wideNumberPrims[8 * 2]; // GameCharacter.unk3C
    /* 0x0F50 */ POLY_FT4 wideNumber2Prims[8 * 2]; // GameCharacter.unk40
    /* 0x11D0 */ POLY_FT4 wideNumber3Prims[7 * 2]; // GameCharacter.unk44
    /* 0x1400 */ POLY_FT4 wideNumber4Prims[7 * 2]; // GameCharacter.unk48
    /* 0x1630 */ POLY_FT4 hpPrims[5 * 2];
    /* 0x17C0 */ POLY_FT4 maxHpPrims[5 * 2];
    /* 0x1950 */ POLY_FT4 mpPrims[5 * 2]; // mp, or a gear's fuel
    /* 0x1AE0 */ POLY_FT4 maxMpPrims[5 * 2];
    /* 0x1C70 */ POLY_FT4 digitPrims[5 * 2]; // the number func_801D7884 draws
    /* 0x1E00 */ POLY_FT4 shoulderButtonPrims[2 * 2];
    /* 0x1EA0 */ SVECTOR portraitVerts[4];
    /* 0x1EC0 */ SVECTOR nameVerts[4];
    /* 0x1EE0 */ SVECTOR iconVerts[33][4];
    /* 0x2300 */ SVECTOR levelVerts[3][4];
    /* 0x2360 */ SVECTOR unk63Verts[3][4];
    /* 0x23C0 */ SVECTOR wideNumberVerts[8][4];
    /* 0x24C0 */ SVECTOR wideNumber2Verts[8][4];
    /* 0x25C0 */ SVECTOR wideNumber3Verts[7][4];
    /* 0x26A0 */ SVECTOR wideNumber4Verts[7][4];
    /* 0x2780 */ SVECTOR hpVerts[5][4];
    /* 0x2820 */ SVECTOR maxHpVerts[5][4];
    /* 0x28C0 */ SVECTOR mpVerts[5][4];
    /* 0x2960 */ SVECTOR maxMpVerts[5][4];
    /* 0x2A00 */ SVECTOR digitVerts[5][4];
    /* 0x2AA0 */ SVECTOR shoulderButtonVerts[2][4];
    /* 0x2AE0 */ u_char renderContext;
    /* 0x2AE1 */ u8 levelPrimCount;
    /* 0x2AE2 */ u8 unk63PrimCount;
    /* 0x2AE3 */ u8 wideNumberPrimCount;
    /* 0x2AE4 */ u8 wideNumber2PrimCount;
    /* 0x2AE5 */ u8 wideNumber3PrimCount;
    /* 0x2AE6 */ u8 wideNumber4PrimCount;
    /* 0x2AE7 */ u8 hpPrimCount;
    /* 0x2AE8 */ u8 maxHpPrimCount;
    /* 0x2AE9 */ u8 mpPrimCount;
    /* 0x2AEA */ u8 maxMpPrimCount;
    /* 0x2AEB */ u8 digitPrimCount;
    /* 0x2AEC */ u8 iconPrimCount;
    /* 0x2AED */ u8 shoulderButtonPrimCount;
    /* 0x2AEE */ u_char shoulderButtonRenderContext;
    /* 0x2AEF */ u8 pad2AEF;
} MenuGearWindowPrims; // Size: 0x2AF0

#define GEAR_PRIMS ((MenuGearWindowPrims*)g_Menu->pGearWindowPrims)

#endif
