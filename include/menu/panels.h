#ifndef MENU_PANELS_H
#define MENU_PANELS_H

#include "common.h"
#include "psyq/libgpu.h"
#include "system/menu.h"

// Blocks SystemMenu points at with a void*.

// The gold window's prims, g_Menu->pGoldWindow: the nine digit quads, the 'G' glyph quad and
// how many digits were built.
typedef struct {
    /* 0x000 */ POLY_FT4 digitPrims[9 * 2]; // Two per digit, one per render context
    /* 0x2D0 */ POLY_FT4 glyphPrims[2]; // One per render context
    /* 0x320 */ s32 digitPrimCount;
    /* 0x324 */ u_char renderContext;
} MenuGoldWindow; // Size: 0x328

#define GOLD_WINDOW ((MenuGoldWindow*)g_Menu->pGoldWindow)

// The memory card progress bar, g_Menu->pCardProgressBar: the bar quad and its two captions,
// then the fill that drives the quad's width.
typedef struct {
    /* 0x000 */ POLY_F4 quads[2]; // The bar quad, one per render context
    /* 0x030 */ POLY_FT4 captionGlyphs[12][2]; // A twelve glyph string, one prim per render context
    /* 0x3F0 */ POLY_FT4 blinkingGlyphs[2][2]; // A two glyph string
    /* 0x490 */ u8 unk490[0x320];
    /* 0x7B0 */ s32 fillWidth; // Grows by fillStep per frame while filling, wraps past 0x100
    /* 0x7B4 */ s32 fillStep;
    /* 0x7B8 */ u_char renderContext; // Picks this frame's prim out of every pair above
    /* 0x7B9 */ u8 pad7B9[3];
} MenuCardProgressBar; // Size: 0x7BC

// pCardProgressBar is a void*, so every access reloads and re-casts it, as retail does: a
// pointer local must not be used in its place.
#define CARD_PROGRESS_BAR ((MenuCardProgressBar*)g_Menu->pCardProgressBar)

#define MENU_EQUIPMENT_ROW_COUNT 5 // rows of the character panel; the two gear panels draw 4
#define MENU_STAT_VALUE_COUNT 9 // entries of MenuDressingRoom.statValues

// The equipment panel, g_Menu->pEquipmentPanel: one string per equipment row, the stat values
// before the change being tried, and the ids the rows draw the name of.
typedef struct {
    /* 0x000 */ MenuString strings[MENU_EQUIPMENT_ROW_COUNT];
    /* 0x280 */ u16 statValues[MENU_STAT_VALUE_COUNT];
    /* 0x292 */ u8 pad292[0x2];
    /* 0x294 */ u8 shouldRenderRows[MENU_EQUIPMENT_ROW_COUNT]; // Set for each row MenuBuildEquipmentRows drew
    /* 0x299 */ u_char renderContext; // The context the row prims were built for
    /* 0x29A */ u8 pad29A[0x2];
    /* 0x29C */ u8 weaponIds[MENU_EQUIPMENT_ROW_COUNT];
    /* 0x2A1 */ u8 extraWeaponIds[MENU_EQUIPMENT_ROW_COUNT];
    /* 0x2A6 */ u8 accessoryIds[MENU_EQUIPMENT_ROW_COUNT];
    /* 0x2AB */ u8 pad2AB;
} MenuEquipmentPanel; // Size: 0x2AC

#define EQUIPMENT_PANEL ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)

// One row of the action tables MenuDressingRoom.pCharacterSlots[] and pGearBlocks[] point at,
// as far as the menu reads it. The battle overlay has the whole row as BattleRow.
typedef struct {
    /* 0x00 */ u16 targetFlags;
    /* 0x02 */ u8 unk2[0xF];
    /* 0x11 */ u8 power; // multiplies the user's ether into the hp a heal restores
    /* 0x12 */ u8 unk12;
    /* 0x13 */ u8 mpCost;
    /* 0x14 */ u8 unk14[0x3];
    /* 0x17 */ u8 comboCost;
    /* 0x18 */ u8 unk18[0xC];
    /* 0x24 */ u16 fuelCost;
    /* 0x26 */ u8 unk26[0x2];
} MenuActionRow; // Size: 0x28

#endif
