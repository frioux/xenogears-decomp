#ifndef MENU_STAT_PRIMS_H
#define MENU_STAT_PRIMS_H

#include "common.h"
#include "system/menu.h"

#define MENU_STAT_LABEL_ROW_COUNT 7 // stat rows in one stat group, and the ids each group of labels owns

// The stat table's prims in g_Menu->unk35C (HeapAlloc(0x32F4) in misc10): the row labels,
// then each row's value and delta digits and bars. Every quad array holds two per item,
// one per render context, and is indexed [item * 2 + renderContext].
typedef struct {
    /* 0x0000 */ POLY_FT4 labelPrims[47 * 2];
    /* 0x0EB0 */ POLY_FT4 valuePrims[MENU_STAT_LABEL_ROW_COUNT][4 * 2];
    /* 0x1770 */ POLY_FT4 deltaPrims[MENU_STAT_LABEL_ROW_COUNT][4 * 2];
    /* 0x2030 */ POLY_G4 valueColors[MENU_STAT_LABEL_ROW_COUNT][2];
    /* 0x2228 */ POLY_G4 deltaColors[MENU_STAT_LABEL_ROW_COUNT][2];
    /* 0x2420 */ SVECTOR labelVerts[47][4];
    /* 0x2A00 */ SVECTOR valueVerts[MENU_STAT_LABEL_ROW_COUNT][4][4];
    /* 0x2D80 */ SVECTOR deltaVerts[MENU_STAT_LABEL_ROW_COUNT][4][4];
    /* 0x3100 */ SVECTOR valueBar[MENU_STAT_LABEL_ROW_COUNT][4];
    /* 0x31E0 */ SVECTOR deltaBar[MENU_STAT_LABEL_ROW_COUNT][4];
    /* 0x32C0 */ u8 valueCount[MENU_STAT_LABEL_ROW_COUNT];
    /* 0x32C7 */ u8 valueContext[MENU_STAT_LABEL_ROW_COUNT];
    /* 0x32CE */ u8 deltaCount[MENU_STAT_LABEL_ROW_COUNT];
    /* 0x32D5 */ u8 deltaContext[MENU_STAT_LABEL_ROW_COUNT];
    /* 0x32DC */ u8 valueBarContext[MENU_STAT_LABEL_ROW_COUNT];
    /* 0x32E3 */ u8 deltaBarContext[MENU_STAT_LABEL_ROW_COUNT];
    /* 0x32EA */ u8 built[MENU_STAT_LABEL_ROW_COUNT];
    /* 0x32F1 */ u8 labelContext;
    /* 0x32F2 */ u8 deltaDrawn;
    /* 0x32F3 */ u8 labelPrimCount;
} MenuStatPrims; // Size: 0x32F4

#define STAT_PRIMS ((MenuStatPrims*)g_Menu->unk35C)

#endif
