#include "common.h"

#include "psyq/libapi.h"
#include "system/menu.h"
#include "system/graphics.h"
#include "psyq/libcd.h"

#define MENU_STAT_BAR_WIDTH_MAX 6400 // width a stat value is scaled into, see the stat bar quads
#define MENU_STAT_LABEL_ROW_COUNT 7 // stat rows in one stat group, and the ids each group of labels owns
#define MENU_STAT_LABEL_SHADE 0x40 // grey the labels of every other stat row are shaded with
#define MENU_STAT_LABEL_PRIM_STRIDE (sizeof(POLY_FT4) * 2) // one prim per render context, so a row of them is two prims apart
#define MENU_STAT_BAR_QUAD_HEIGHT 6 // height of one stat bar quad
// Digits MenuParseNumberToDigits leaves in the tail of g_Menu->digits that the
// stat bar value and the delta beside it are drawn from.
#define MENU_STAT_VALUE_DIGIT_COUNT 4
#define MENU_STAT_DELTA_DIGIT_COUNT 3
#define MENU_STAT_VALUE_DIGIT_START (MENU_MAX_DIGITS - MENU_STAT_VALUE_DIGIT_COUNT)
#define MENU_STAT_DELTA_DIGIT_START (MENU_MAX_DIGITS - MENU_STAT_DELTA_DIGIT_COUNT)

extern u8 g_MenuOverlayIndex; // Index of the menu overlay the menu was entered with
extern u16 D_801EA53C[]; // String IDs of the menu strings
extern u16 D_801EA542[]; // String IDs of the menu strings
extern u16 g_MenuItemRowStringIds[]; // String IDs of the menu strings
extern s32 g_MenuCardSlotTotals;
extern s32 D_801EA904;
extern s32 g_MenuStatBarValue;
extern s32 g_MenuStatBarSavedValue;
extern s32 g_MenuStatBarDelta;
extern s32 g_MenuStatBarValueWidth;
extern s32 g_MenuStatBarDeltaWidth;
extern u8 g_MenuStatBarDeltaColorMode;
extern u8 g_MenuStatBarDeltaSignTexId;
extern s32 D_801E9D78; // X offset of the stat bar value quads
extern s32 D_801E9D7C; // Y offset of the stat bar value quad rows
extern s32 D_801E9D80; // X offset of the stat bar value digits
extern s32 D_801E9D84; // Y offset of the stat bar value digits
extern CdlCB g_MenuSavedCdSyncCallback;
extern CdlCB g_MenuSavedCdReadyCallback;
extern CdlCB g_MenuSavedCdReadCallback;
extern u8 g_MenuSoundModeStringIds[];
extern u8 g_MenuGlyphSjisTable[]; // Glyph id of each character's name strip
extern u16 D_801E9D88[][2]; // Y offset of each equipment row of the equipment panel
extern s32 g_MenuNameTextureX[];
extern s32 D_801EA584[]; // name-strip texture X of the equipment rows
extern u8 g_MenuSubMenuRowXOffsets[];
extern s32 g_MenuShoulderButtonIconTexIds[]; // String IDs of the menu scroll bar textures
extern s32 g_MenuStatRowLabelOffsetX[]; // X offset of each stat row of the stat table
extern s32 g_MenuStatRowLabelOffsetY[]; // Y offset of each stat row of the stat table
extern s32 g_MenuStatRowLabelTexIds[]; // Texture id of each stat row's label, 7 rows per stat group
extern u8* GetWeaponName(s32 itemId);
extern u8* GetGearWeaponName(s32 itemId);
extern u8* GetAccessoryName(s32 itemId);
extern u8* GetGearAccessoryName(s32 itemId);
extern s32 SystemRenderStringEntry(u8* pSrc, void* pDst, s32 length, s32 mode);

#define MENU_CHARACTER_SLOT_COUNT 3 // party slots the character cursor wraps over
#define MENU_STAT_VALUE_COUNT 9 // stat values MenuCopyEquipmentToPanel copies out of the dressing room
#define MENU_EQUIPMENT_ROW_COUNT 5 // rows of the character panel; the two gear panels draw 4

// The buffer g_Menu->pEquipmentPanel points at (HeapAlloc(0x2AC) in MenuLoadEquipmentPanel):
// one MenuString per equipment row, then the ids those rows draw the name of.
typedef struct {
    /* 0x000 */ MenuString strings[MENU_EQUIPMENT_ROW_COUNT];
    /* 0x280 */ u16 statValues[MENU_STAT_VALUE_COUNT];
    /* 0x292 */ u8 unk292[0x2];
    /* 0x294 */ u8 builtRows[MENU_EQUIPMENT_ROW_COUNT]; // one flag per row MenuBuildEquipmentRows drew
    /* 0x299 */ u8 renderContext; // renderContext the string prims were built for
    /* 0x29A */ u8 unk29A[0x2];
    /* 0x29C */ u8 weaponIds[MENU_EQUIPMENT_ROW_COUNT];
    /* 0x2A1 */ u8 extraWeaponIds[MENU_EQUIPMENT_ROW_COUNT];
    /* 0x2A6 */ u8 accessoryIds[MENU_EQUIPMENT_ROW_COUNT];
    /* 0x2AB */ u8 unk2AB;
} MenuEquipmentPanel; // Size: 0x2AC

void MenuSetupPointerCursors(s32 arg0);
void MenuFreeScrollHandle(void);
void MenuFreeWindow(s32 arg0);
void MenuLoadResourceSet(s32 arg0);
void MenuSetStatRowLabelQuads(s32 arg0, s32 arg1, u_char arg2);
void func_801D8644(u_char arg0, s32 arg1, s32 arg2, u_char arg3, u_char arg4);
void MenuLoadStringsFromIds(s32 count, void* pStrings, void* pStringIds, void* pFlags);
void MenuSetRowQuadVertices(s32 arg0, void* pArg1, void* pArg2, void* pArg3, void* pArg4, u8 arg5, u8 arg6, u8 arg7);
void func_801E86C8(s32 arg0);
void MenuSetSubMenuChoicePrims(s32 arg0);
void MenuClearBytes(s32 arg0, void* pArg1);
s32 SoundGetVolumeMode(void);
void SoundSetVolumeMode(s32 arg0);
void MenuClearGlyphTexture(void);
void MenuFreeCellPrimBlocks(void);
void MenuFreePrimBuffer(void);
void Vsync(s32 mode);
void MenuCloseCardEvents(void);
void MenuRenderFrame(void);
u_char func_801C93A8(void);
void MenuCreateWindow2Strings(s32 arg0);
void MenuFreeWindow2Strings(void);
void MenuSetPrimShadingMode(POLY_FT4* pPoly, u_char mode);
void func_801E8F60(s32 mode, u_char index);
s32 func_8002675C(MenuResourceDirectory* pDir, u32 index, POLY_FT4* pPrims, s32 context, s32 x, s32 y, s32 scale);
void MenuSetQuadVertices(SVECTOR* pVertices, u16 x, u16 y, u16 width, u16 height);
void MenuSetPolySemiTransGrey(P_TAG* pTag);
void ResourceHelperGetTexCoords(MenuResourceDirectory* pDir, u32 index, s32* pDirentCount, s32* pTexPageId, s32* pClutX, s32* pClutY, s32* pTexPageX, s32* pTexPageY);

/* The two address shapes the gear window block needs, both measured:
   the `tpage |= 0x20` read-modify-write only takes retail's base-first `addu`
   with the double-negated offset (lever c-a-double-negated-offset-flips), and the
   loop's four vertex reads only with a base pointer kept apart from the scaled
   offset (lever b-pointer-local-holding-base). Spelling the block as a typed
   POLY_FT4 struct measures 64.37% (592 bytes) - the pointer becomes a hoisted
   loop-invariant - so the byte offsets stay casts here. */
void MenuSetGearWindowQuads(s32 arg0, u_char arg1, u_char arg2) {
    u_char selected = (arg2 == 0);
    u8* pEntry;
    u8* pBase;
    s32 off;
    s32 i;

    ((u8*)g_Menu->pGearWindowPrims)[0x2AED] = 0;
    if (arg1 != 0) {
        for (i = 0; i < 2; i++) {
            func_8002675C(g_Menu->resources, g_MenuShoulderButtonIconTexIds[i],
                          (POLY_FT4*)((u8*)g_Menu->pGearWindowPrims + 0x1E00 + i * 0x50),
                          g_Menu->renderContext, 0x78 + i * 0x20, 0x5A, 0x1000);
            off = (g_Menu->renderContext + i * MENU_RENDER_CONTEXT_COUNT) * 0x28;
            pBase = (u8*)g_Menu->pGearWindowPrims;
            pEntry = pBase + off;
            MenuSetQuadVertices((SVECTOR*)((u8*)g_Menu->pGearWindowPrims + 0x2AA0 + i * 0x20),
                          *(u16*)(pEntry + 0x1E08), *(u16*)(pEntry + 0x1E0A),
                          *(u16*)(pEntry + 0x1E10) - *(u16*)(pEntry + 0x1E08),
                          *(u16*)(pEntry + 0x1E22) - *(u16*)(pEntry + 0x1E0A));
        }
        MenuSetPolySemiTransGrey((P_TAG*)((u8*)g_Menu->pGearWindowPrims + 0x1E00 + (g_Menu->renderContext + selected * MENU_RENDER_CONTEXT_COUNT) * 0x28));
        *(u16*)((u8*)g_Menu->pGearWindowPrims - -((g_Menu->renderContext + selected * MENU_RENDER_CONTEXT_COUNT) * sizeof(POLY_FT4)) + 0x1E16) |= 0x20;
        *(u8*)((u8*)g_Menu->pGearWindowPrims + (g_Menu->renderContext + selected * MENU_RENDER_CONTEXT_COUNT) * 0x28 + 0x1E04) = 0x20;
        *(u8*)((u8*)g_Menu->pGearWindowPrims + (g_Menu->renderContext + selected * MENU_RENDER_CONTEXT_COUNT) * 0x28 + 0x1E05) = 0x20;
        *(u8*)((u8*)g_Menu->pGearWindowPrims + (g_Menu->renderContext + selected * MENU_RENDER_CONTEXT_COUNT) * 0x28 + 0x1E06) = 0x20;
        ((u8*)g_Menu->pGearWindowPrims)[0x2AEE] = *(u8*)&g_Menu->renderContext;
        ((u8*)g_Menu->pGearWindowPrims)[0x2AED] = 2;
    }
}

void MenuSetStatRowLabelQuads(s32 x, s32 y, u_char statGroup) {
    s32 texCoords[6]; // Filled and ignored
    s32 primOffset;
    s32 start;
    s32 i;
    s32 j;

    ResourceHelperGetTexCoords(g_Menu->resources, MENU_TEX_STRING_DEFENSE, &texCoords[0], &texCoords[1], &texCoords[2], &texCoords[3], &texCoords[4], &texCoords[5]);
    ((u8*)g_Menu->unk35C)[0x32F3] = 0;
    for (i = 0; i < MENU_STAT_LABEL_ROW_COUNT - statGroup; i++) {
        start = ((u8*)g_Menu->unk35C)[0x32F3];
        ((u8*)g_Menu->unk35C)[0x32F3] += func_8002675C(g_Menu->resources, g_MenuStatRowLabelTexIds[statGroup * MENU_STAT_LABEL_ROW_COUNT + i], (POLY_FT4*)((u8*)g_Menu->unk35C + start * MENU_STAT_LABEL_PRIM_STRIDE), g_Menu->renderContext, x + g_MenuStatRowLabelOffsetX[i], y + g_MenuStatRowLabelOffsetY[i], 0x1000);
        if (i & 1) {
            for (j = start; j < ((u8*)g_Menu->unk35C)[0x32F3]; j++) {
                SetShadeTex((POLY_FT4*)((u8*)g_Menu->unk35C + (g_Menu->renderContext + j * MENU_RENDER_CONTEXT_COUNT) * sizeof(POLY_FT4)), 0);
                ((POLY_FT4*)((u8*)g_Menu->unk35C + (g_Menu->renderContext + j * MENU_RENDER_CONTEXT_COUNT) * sizeof(POLY_FT4)))->r0 = MENU_STAT_LABEL_SHADE;
                ((POLY_FT4*)((u8*)g_Menu->unk35C + (g_Menu->renderContext + j * MENU_RENDER_CONTEXT_COUNT) * sizeof(POLY_FT4)))->g0 = MENU_STAT_LABEL_SHADE;
                ((POLY_FT4*)((u8*)g_Menu->unk35C + (g_Menu->renderContext + j * MENU_RENDER_CONTEXT_COUNT) * sizeof(POLY_FT4)))->b0 = MENU_STAT_LABEL_SHADE;
            }
        }
    }
    for (i = 0; i < ((u8*)g_Menu->unk35C)[0x32F3]; i++) {
        primOffset = (g_Menu->renderContext + i * MENU_RENDER_CONTEXT_COUNT) * sizeof(POLY_FT4);
        MenuSetQuadVertices((SVECTOR*)((u8*)g_Menu->unk35C + 0x2420) + i * 4,
                      ((POLY_FT4*)((u8*)g_Menu->unk35C + primOffset))->x0,
                      ((POLY_FT4*)((u8*)g_Menu->unk35C + primOffset))->y0,
                      ((POLY_FT4*)((u8*)g_Menu->unk35C + primOffset))->x1 - ((volatile POLY_FT4*)(primOffset + (u32)g_Menu->unk35C))->x0,
                      ((POLY_FT4*)((u8*)g_Menu->unk35C + primOffset))->y3 - ((volatile POLY_FT4*)(primOffset + (u32)g_Menu->unk35C))->y0);
    }
}


void MenuSetStatBarQuadColors(POLY_G4* pPolys, u_char mode) {
    POLY_G4* pPoly;
    u8 rgb[3];
    s32 i;

    switch (mode) {
    case 0:
        rgb[0] = 0xFF;
        rgb[1] = 0x80;
        rgb[2] = 0x80;
        break;
    case 1:
        rgb[0] = 0x80;
        rgb[1] = 0xFF;
        rgb[2] = 0x80;
        break;
    case 2:
        rgb[0] = 0xFF;
        rgb[1] = 0;
        rgb[2] = 0;
        break;
    case 3:
        rgb[0] = 0;
        rgb[1] = 0;
        rgb[2] = 0xFF;
        break;
    }
    for (i = 0; i < MENU_RENDER_CONTEXT_COUNT; i++) {
        pPoly = &pPolys[i];
        SetPolyG4(pPoly);
        pPoly->r0 = rgb[0];
        pPoly->g0 = rgb[1];
        pPoly->b0 = rgb[2];
        pPoly->r1 = rgb[0];
        pPoly->g1 = rgb[1];
        pPoly->b1 = rgb[2];
        pPoly->r2 = 0;
        pPoly->g2 = 0;
        pPoly->b2 = 0;
        pPoly->r3 = 0;
        pPoly->g3 = 0;
        pPoly->b3 = 0;
    }
}
void MenuSetStatBarTileColors(POLY_FT4* pPolys, u_char mode, u_char count, u_char startIndex) {
    POLY_FT4* pPoly;
    u8 rgb[3];
    s32 i;

    rgb[1] = 0x40;
    switch (mode) {
    case 0:
        rgb[0] = 0x80;
        rgb[2] = 0x40;
        break;
    case 1:
        rgb[0] = 0x40;
        rgb[2] = 0x80;
        break;
    case 2:
        rgb[0] = 0x40;
        rgb[2] = 0x40;
        break;
    }
    for (i = 0; i < count; i++) {
        pPoly = &pPolys[startIndex + i * MENU_RENDER_CONTEXT_COUNT];
        SetShadeTex(pPoly, 0);
        pPoly->r0 = rgb[0];
        pPoly->g0 = rgb[1];
        pPoly->b0 = rgb[2];
    }
}
void MenuSetStatBarValues(u_short arg0, u_short arg1, s32 arg2) {
    s32 diff;

    g_MenuStatBarValue = arg0;
    g_MenuStatBarSavedValue = arg1;
    diff = arg1 - arg0;
    g_MenuStatBarDelta = diff;
    g_MenuStatBarValueWidth = MENU_STAT_BAR_WIDTH_MAX * (100 * arg0 / arg2) / 10000;
    if (diff >= 0) {
        g_MenuStatBarDeltaColorMode = 2;
        g_MenuStatBarDeltaSignTexId = MENU_TEX_PLUS;
    } else {
        g_MenuStatBarDeltaColorMode = 3;
        g_MenuStatBarDeltaSignTexId = MENU_TEX_MINUS;
        g_MenuStatBarDelta = arg0 - arg1;
    }
    g_MenuStatBarDeltaWidth = MENU_STAT_BAR_WIDTH_MAX * (100 * g_MenuStatBarDelta / arg2) / 10000;
}

s32 MenuMaxStatValue(s32 unusedArg, volatile u16* p0, volatile u16* p1) {
    SVECTOR unusedFrame[3]; // original allocates a 0x18 frame it never writes
    u16 max = 0;
    s32 i;

    for (i = 0; i < MENU_STAT_LABEL_ROW_COUNT; p0++) {
        i++;
        if (max < *p0) {
            max = *p0;
        }
    }
    for (i = 0; i < MENU_STAT_LABEL_ROW_COUNT; p1++) {
        i++;
        if (max < *p1) {
            max = *p1;
        }
    }

    return max;
}

// The stat value panel prims in g_Menu->unk35C (HeapAlloc(0x32F4) in misc10).
typedef struct {
    /* 0x0000 */ u8 unk0[0xEB0];
    /* 0x0EB0 */ POLY_FT4 valuePrims[7][8];
    /* 0x1770 */ POLY_FT4 deltaPrims[7][8];
    /* 0x2030 */ POLY_G4 valueColors[7][2];
    /* 0x2228 */ POLY_G4 deltaColors[7][2];
    /* 0x2420 */ u8 unk2420[0x5E0];
    /* 0x2A00 */ SVECTOR valueVerts[7][4][4];
    /* 0x2D80 */ SVECTOR deltaVerts[7][4][4];
    /* 0x3100 */ SVECTOR valueBar[7][4];
    /* 0x31E0 */ SVECTOR deltaBar[7][4];
    /* 0x32C0 */ u8 valueCount[7];
    /* 0x32C7 */ u8 valueContext[7];
    /* 0x32CE */ u8 deltaCount[7];
    /* 0x32D5 */ u8 deltaContext[7];
    /* 0x32DC */ u8 valueBarContext[7];
    /* 0x32E3 */ u8 deltaBarContext[7];
    /* 0x32EA */ u8 built[7];
    /* 0x32F1 */ u8 unk32F1;
    /* 0x32F2 */ u8 deltaDrawn;
} MenuStatValuePrims;
#define STAT_PRIMS ((MenuStatValuePrims*)g_Menu->unk35C)

// Draws the stat bars of a stat panel: each row's value bar and digits and, when
// arg3 is set, the delta bar and signed delta digits beside it. max is an array so
// that it takes the first stack slot, as retail has it. digitCount counts the delta
// digits drawn, so gcc derives their x position from it.
void func_801D8644(u_char arg0, s32 arg1, s32 arg2, u_char arg3, u_char arg4) {
    u16* pStat;
    u16* pSaved;
    s32 max[2];
    s32 digitCount;
    s32 quadX;
    s32 i;
    s32 j;

    if (arg3 == 0) {
        pStat = pSaved = g_Menu->pDressingRoom->statValues;
    } else {
        pStat = (u16*)((u8*)g_Menu->pEquipmentPanel + 0x280);
        pSaved = g_Menu->pDressingRoom->statValues;
    }
    max[0] = MenuMaxStatValue(0, pStat, pSaved);
    for (i = 0; i < MENU_STAT_LABEL_ROW_COUNT - arg4; i++) {
        STAT_PRIMS->valueCount[i] = 0;
        STAT_PRIMS->deltaCount[i] = 0;
        MenuSetStatBarValues(pStat[i], pSaved[i], max[0]);
        MenuSetStatBarQuadColors(STAT_PRIMS->valueColors[i], 0);
        MenuSetQuadVertices(STAT_PRIMS->valueBar[i],
                            D_801E9D78 + arg1,
                            arg2 + D_801E9D7C + i * MENU_DIGIT_SPACING,
                            g_MenuStatBarValueWidth, MENU_STAT_BAR_QUAD_HEIGHT);
        STAT_PRIMS->valueBarContext[i] = g_Menu->renderContext;
        MenuParseNumberToDigits(g_MenuStatBarValue);
        for (j = 0; j < MENU_STAT_VALUE_DIGIT_COUNT; j++) {
            if (g_Menu->digits[MENU_STAT_VALUE_DIGIT_START + j] != MENU_DIGIT_NONE) {
                STAT_PRIMS->valueCount[i] +=
                    func_8002675C(g_Menu->resources, g_Menu->digits[MENU_STAT_VALUE_DIGIT_START + j],
                                  &STAT_PRIMS->valuePrims[i][STAT_PRIMS->valueCount[i] * 2],
                                  g_Menu->renderContext,
                                  arg1 + D_801E9D80 + j * MENU_DIGIT_SPACING,
                                  arg2 + D_801E9D84 + i * MENU_DIGIT_SPACING, 0x1000);
            }
        }
        for (j = 0; j < STAT_PRIMS->valueCount[i]; j++) {
            MenuSetQuadVertices(STAT_PRIMS->valueVerts[i][j],
                                STAT_PRIMS->valuePrims[i][j * 2 + g_Menu->renderContext].x0,
                                STAT_PRIMS->valuePrims[i][j * 2 + g_Menu->renderContext].y0,
                                STAT_PRIMS->valuePrims[i][j * 2 + g_Menu->renderContext].x1 -
                                    STAT_PRIMS->valuePrims[i][j * 2 + g_Menu->renderContext].x0,
                                STAT_PRIMS->valuePrims[i][j * 2 + g_Menu->renderContext].y3 -
                                    STAT_PRIMS->valuePrims[i][j * 2 + g_Menu->renderContext].y0);
        }
        if (i & 1) {
            MenuSetStatBarTileColors(STAT_PRIMS->valuePrims[i], 2, STAT_PRIMS->valueCount[i],
                                     g_Menu->renderContext);
        }
        STAT_PRIMS->valueContext[i] = g_Menu->renderContext;
        if (arg3 != 0) {
            MenuSetStatBarQuadColors(STAT_PRIMS->deltaColors[i], g_MenuStatBarDeltaColorMode);
            if (g_MenuStatBarDeltaColorMode == 2) {
                quadX = D_801E9D78 + arg1 + g_MenuStatBarValueWidth;
            } else {
                quadX = D_801E9D78 + arg1 + g_MenuStatBarValueWidth - g_MenuStatBarDeltaWidth;
            }
            MenuSetQuadVertices(STAT_PRIMS->deltaBar[i], quadX,
                                arg2 + D_801E9D7C + i * MENU_DIGIT_SPACING,
                                g_MenuStatBarDeltaWidth, MENU_STAT_BAR_QUAD_HEIGHT);
            STAT_PRIMS->deltaBarContext[i] = g_Menu->renderContext;
            if (arg3 != 0 && g_MenuStatBarDelta != 0) {
                STAT_PRIMS->deltaCount[i] +=
                    func_8002675C(g_Menu->resources, g_MenuStatBarDeltaSignTexId,
                                  STAT_PRIMS->deltaPrims[i],
                                  g_Menu->renderContext, arg1 + D_801E9D80 + 0x20,
                                  arg2 + D_801E9D84 + i * MENU_DIGIT_SPACING, 0x1000);
                MenuParseNumberToDigits(g_MenuStatBarDelta);
                for (j = 0, digitCount = 0; j < MENU_STAT_DELTA_DIGIT_COUNT; j++) {
                    if (g_Menu->digits[MENU_STAT_DELTA_DIGIT_START + j] != MENU_DIGIT_NONE) {
                        STAT_PRIMS->deltaCount[i] +=
                            func_8002675C(g_Menu->resources, g_Menu->digits[MENU_STAT_DELTA_DIGIT_START + j],
                                          &STAT_PRIMS->deltaPrims[i][STAT_PRIMS->deltaCount[i] * 2],
                                          g_Menu->renderContext, arg1 + D_801E9D80 + 0x28 + digitCount * MENU_DIGIT_SPACING,
                                          arg2 + D_801E9D84 + i * MENU_DIGIT_SPACING, 0x1000);
                        digitCount++;
                    }
                }
                for (j = 0; j < STAT_PRIMS->deltaCount[i]; j++) {
                    MenuSetQuadVertices(STAT_PRIMS->deltaVerts[i][j],
                                        STAT_PRIMS->deltaPrims[i][j * 2 + g_Menu->renderContext].x0,
                                        STAT_PRIMS->deltaPrims[i][j * 2 + g_Menu->renderContext].y0,
                                        STAT_PRIMS->deltaPrims[i][j * 2 + g_Menu->renderContext].x1 -
                                            STAT_PRIMS->deltaPrims[i][j * 2 + g_Menu->renderContext].x0,
                                        STAT_PRIMS->deltaPrims[i][j * 2 + g_Menu->renderContext].y3 -
                                            STAT_PRIMS->deltaPrims[i][j * 2 + g_Menu->renderContext].y0);
                }
                MenuSetStatBarTileColors(STAT_PRIMS->deltaPrims[i], g_MenuStatBarDeltaColorMode - 2,
                                         STAT_PRIMS->deltaCount[i], g_Menu->renderContext);
                STAT_PRIMS->deltaContext[i] = g_Menu->renderContext;
                STAT_PRIMS->deltaDrawn = 1;
            }
        }
        STAT_PRIMS->built[i] = 1;
    }
}









void MenuDrawStatTable(s32 arg0, u_char arg1, s32 arg2, s32 arg3) {
    s32 width = 0x98;
    s32 height = 0x26;
    u_char value;

    if (arg1 != 0) {
        width = 0x80;
        height = 0x90;
    }
    value = arg3;
    MenuSetStatRowLabelQuads(width, height, value);
    func_801D8644(arg0, width, height, arg2, value);
    g_Menu->pManager->shouldRenderUnk35C = 1;
    g_Menu->unk35C->renderContext = *(u_char*)&g_Menu->renderContext;
}

// 99.78%, exact size (2144 b). Only residual: retail stores rowX with sw (0x28(sp) slot) and
// loads it with lhu at the MenuSetQuadVertices call; as s16 ours stores it with sh. As s32 the call
// gets lw + andi (539 insns, 99.33); a local s16-x prototype gives lw (2 lines) but breaks
// func_801D8644. Union/struct/array/volatile spellings of rowX are all worse.
// The pExtraIds[i] subscript (not a walking pointer) is what gives retail's registers.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/menu/nonmatchings/main/misc8", func_801D8EA4);
#else
void func_801D8EA4(u_char arg0, u_char arg1, u_char arg2, u_char arg3) {
    s32 rowCount;
    s16 rowX;
    s32 rowTableOfs;
    RECT rect;
    u8* pWeaponIds;
    u8* pExtraIds;
    u8* pAccessoryIds;
    u8* pHeap;
    u16 palette;
    u_char loadImage;
    s32 i;

    rowCount = MENU_EQUIPMENT_ROW_COUNT;
    rowX = 0xD0;
    rowTableOfs = 0;
    pWeaponIds = g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg0]].weaponId;
    pExtraIds = g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg0]].extraWeaponIds;
    pAccessoryIds = g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg0]].accessorySlots;
    if (arg1 != 0) {
        rowCount = MENU_EQUIPMENT_ROW_COUNT - 1;
        rowX = 0x28;
        rowTableOfs = 9;
        if (arg1 == 1) {
            rowTableOfs = 5;
        }
        ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->builtRows[MENU_EQUIPMENT_ROW_COUNT - 1] = 0;
    }
    if (arg3 != 0) {
        pWeaponIds = g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg0]].gearId].weaponId;
        pExtraIds = g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg0]].gearId].extraWeaponIds;
        pAccessoryIds = g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg0]].gearId].accessorySlots;
    }
    if (arg2 != 0) {
        pWeaponIds = ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->weaponIds;
        pExtraIds = ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->extraWeaponIds;
        pAccessoryIds = ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->accessoryIds;
    }
    pHeap = HeapAlloc(0x3F6, 0);
    for (i = 0; i < rowCount; i++) {
        switch (i) {
        case 0:
            if (arg1 != 2) {
                if (arg3 == 0) {
                    ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings[0].width = SystemRenderStringEntry(GetWeaponName(pWeaponIds[0]), pHeap, 0x24, 0);
                } else {
                    ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings[0].width = SystemRenderStringEntry(GetGearWeaponName(pWeaponIds[0]), pHeap, 0x24, 0);
                }
            } else if (arg3 == 0) {
                ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings[0].width = SystemRenderStringEntry(GetWeaponName(pExtraIds[0]), pHeap, 0x24, 0);
            } else {
                ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings[0].width = SystemRenderStringEntry(GetGearWeaponName(pExtraIds[0]), pHeap, 0x24, 0);
            }
            break;
        case 1:
        case 2:
        case 3:
        case MENU_EQUIPMENT_ROW_COUNT - 1:
            // The character panel leaves its fifth row empty on the character screen.
            if (i != MENU_EQUIPMENT_ROW_COUNT - 1 || arg3 != 0) {
            if (arg1 < 2) {
                if (arg3 == 0) {
                    ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings[i].width = SystemRenderStringEntry(GetAccessoryName(pAccessoryIds[i - 1]), pHeap, 0x24, i % 2);
                } else if (arg1 == 0) {
                    if (i == 1) {
                        ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings[i].width = SystemRenderStringEntry(GetGearWeaponName(pWeaponIds[3]), pHeap, 0x24, 1);
                    } else {
                        ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings[i].width = SystemRenderStringEntry(GetGearAccessoryName(pAccessoryIds[i - 2]), pHeap, 0x24, i % 2);
                    }
                } else {
                    ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings[i].width = SystemRenderStringEntry(GetGearAccessoryName(pAccessoryIds[i - 1]), pHeap, 0x24, i % 2);
                }
            } else if (arg3 == 0) {
                ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings[i].width = SystemRenderStringEntry(GetWeaponName(pExtraIds[i]), pHeap, 0x24, i % 2);
            } else {
                ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings[i].width = SystemRenderStringEntry(GetGearWeaponName(pExtraIds[i]), pHeap, 0x24, i % 2);
            }
        }
        }
        if (i & 1) {
            loadImage = 1;
        } else if (arg3 == 0) {
            loadImage = 0;
        } else if (arg1 == 0 && i == MENU_EQUIPMENT_ROW_COUNT - 1) {
            loadImage = 1;
        }
        if (loadImage != 0) {
            rect.x = 0x140 + ((i / 2) & 1) * 0x20;
            rect.y = 0x27 + (i / 4) * FONT_LETTER_HEIGHT;
            rect.w = 0x28;
            rect.h = FONT_LETTER_HEIGHT;
            LoadImage(&rect, pHeap);
            DrawSync(0);
        }
        MenuSetStringPrimitives(&((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings[i], i, 0xC, 0);
        if (i == MENU_EQUIPMENT_ROW_COUNT - 1 && arg3 == 0) {
            ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings[i].polys[g_Menu->renderContext].tpage = GetTPage(0, 0, 0x180, 0);
            ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings[i].polys[g_Menu->renderContext].clut =
                ((g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg0]].gearId + 0xB) & 1) ? g_SystemPalette2 : g_SystemPalette1;
            ((POLY_FT4*)(g_Menu->renderContext * sizeof(POLY_FT4) + (u32)(((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings + i)))->u0 = D_801EA584[arg0] * 4;
            ((POLY_FT4*)(g_Menu->renderContext * sizeof(POLY_FT4) + (u32)(((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings + i)))->v0 = g_MenuGlyphSjisTable[arg0 * 4];
            ((POLY_FT4*)(g_Menu->renderContext * sizeof(POLY_FT4) + (u32)(((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings + i)))->u1 = D_801EA584[arg0] * 4 + 0x60;
            ((POLY_FT4*)(g_Menu->renderContext * sizeof(POLY_FT4) + (u32)(((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings + i)))->v1 = g_MenuGlyphSjisTable[arg0 * 4];
            ((POLY_FT4*)(g_Menu->renderContext * sizeof(POLY_FT4) + (u32)(((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings + i)))->u2 = D_801EA584[arg0] * 4;
            ((POLY_FT4*)(g_Menu->renderContext * sizeof(POLY_FT4) + (u32)(((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings + i)))->v2 = g_MenuGlyphSjisTable[arg0 * 4] + FONT_LETTER_HEIGHT;
            ((POLY_FT4*)(g_Menu->renderContext * sizeof(POLY_FT4) + (u32)(((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings + i)))->u3 = D_801EA584[arg0] * 4 + 0x60;
            ((POLY_FT4*)(g_Menu->renderContext * sizeof(POLY_FT4) + (u32)(((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings + i)))->v3 = g_MenuGlyphSjisTable[arg0 * 4] + FONT_LETTER_HEIGHT;
            ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings[i].width = 0x60;
        }
        MenuSetQuadVertices(((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings[i].vertices, rowX,
                            D_801E9D88[i + rowTableOfs][0],
                            ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings[i].width, FONT_LETTER_HEIGHT);
        ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->builtRows[i] = 1;
    }
    ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->renderContext = g_Menu->renderContext;
    g_Menu->pManager->shouldRenderPanel[1] = 1;
    HeapFree(pHeap);
}
#endif














// Steps the character cursor one slot in `direction` (0 down, 1 up) and returns
// the first slot it lands on that `gearScreen` selects: an assigned character
// (currentCharacterIDs) or a live gear screen (isGearScreenActive).
s32 MenuStepPartySlot(s32 slot, u_char direction, u_char gearScreen) {
    switch (direction) {
    case 0:
        while (1) {
            if (++slot >= MENU_CHARACTER_SLOT_COUNT) {
                slot = 0;
            }
            if (gearScreen == 0) {
                if (g_Menu->pManager->currentCharacterIDs[slot] != CHARACTER_ID_NONE) {
                    break;
                }
            } else if (g_Menu->pManager->isGearScreenActive[slot] != 0) {
                break;
            }
        }
        break;
    case 1:
        while (1) {
            if (--slot < 0) {
                slot = MENU_CHARACTER_SLOT_COUNT - 1;
            }
            if (gearScreen == 0) {
                if (g_Menu->pManager->currentCharacterIDs[slot] != CHARACTER_ID_NONE) {
                    break;
                }
            } else if (g_Menu->pManager->isGearScreenActive[slot] != 0) {
                break;
            }
        }
        break;
    }
    return slot;
}



s32 MenuRunSoundModeMenu(void) {
    u_char quit = 1;
    u_char firstPass = 1;
    u_char accepted = 0;
    s32 choice;

    do {
        MenuRenderFrame();
        if (firstPass != 0) {
            MenuLoadStringsFromIds(sizeof(g_Menu->pManager->shouldRenderStrings1BE0), g_Menu->unk1BE0, g_MenuSoundModeStringIds, g_Menu->pManager->shouldRenderStrings1BE0);
            func_801E86C8(0);
            g_Menu->subMenuPrevChoice = MENU_CHOICE_NONE;
            switch (SoundGetVolumeMode()) {
            case 0:
                choice = 0;
                break;
            case 1:
                choice = 2;
                break;
            case 2:
                choice = 1;
                break;
            }
            g_Menu->subMenuChoice = choice;
            firstPass = 0;
        }
        if (g_Menu->subMenuChoice != g_Menu->subMenuPrevChoice) {
            MenuSetRowQuadVertices(6, g_Menu->unk1BE0, g_MenuNameTextureX, g_MenuSubMenuRowXOffsets, g_Menu->pManager->shouldRenderStrings1BE0,
                          g_Menu->subMenuChoice, 7, 0);
            MenuSetSubMenuChoicePrims(0);
            g_Menu->subMenuPrevChoice = g_Menu->subMenuChoice;
        }
        switch (g_Menu->input) {
        case MENU_INPUT_CONFIRM:
            accepted = 1;
        case MENU_INPUT_BACK:
            quit = 0;
            break;
        case MENU_INPUT_DOWN:
            if (g_Menu->subMenuChoice != 0) {
                g_Menu->subMenuChoice--;
            } else {
                g_Menu->subMenuChoice = g_Menu->subMenuNumChoices - 1;
            }
            break;
        case MENU_INPUT_UP:
            if (++g_Menu->subMenuChoice >= g_Menu->subMenuNumChoices) {
                g_Menu->subMenuChoice = 0;
            }
            break;
        }
    } while (quit != 0);
    if (accepted != 0) {
        switch (g_Menu->subMenuChoice) {
        case 0:
            choice = 0;
            break;
        case 1:
            choice = 2;
            break;
        case 2:
            choice = 1;
            break;
        }
        SoundSetVolumeMode(choice);
    }
    MenuClearBytes(sizeof(g_Menu->pManager->shouldRenderStrings1BE0), g_Menu->pManager->shouldRenderStrings1BE0);
    g_Menu->pManager->shouldRenderPointerCursor = 0;
    g_Menu->pManager->unk3 = 0;
    return 1;
}

void MenuOpenCardEvents(void) {
    MenuCloseCardEvents();
    Vsync(0);
    InitCARD(1);
    StartCARD();
    _bu_init();
    DrawSync(0);
    Vsync(0);
    EnterCriticalSection();
    g_Menu->menuUnk2->cardEvents[0] = OpenEvent(SwCARD, EvSpIOE, EvMdNOINTR, NULL);
    g_Menu->menuUnk2->cardEvents[1] = OpenEvent(SwCARD, EvSpERROR, EvMdNOINTR, NULL);
    g_Menu->menuUnk2->cardEvents[2] = OpenEvent(SwCARD, EvSpTIMOUT, EvMdNOINTR, NULL);
    g_Menu->menuUnk2->cardEvents[3] = OpenEvent(SwCARD, EvSpNEW, EvMdNOINTR, NULL);
    EnableEvent(g_Menu->menuUnk2->cardEvents[0]);
    EnableEvent(g_Menu->menuUnk2->cardEvents[1]);
    EnableEvent(g_Menu->menuUnk2->cardEvents[2]);
    EnableEvent(g_Menu->menuUnk2->cardEvents[3]);
    ExitCriticalSection();
}
