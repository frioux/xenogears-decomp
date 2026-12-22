#include "common.h"
#include "menu/gear_window.h"
#include "menu/stat_prims.h"
#include "psyq/libapi.h"
#include "system/menu.h"
#include "system/graphics.h"
#include "psyq/libcd.h"
#include "main/game.h"

#define MENU_STAT_BAR_WIDTH_MAX 6400 // width a stat value is scaled into, see the stat bar quads
#define MENU_STAT_LABEL_SHADE 0x40 // grey the labels of every other stat row are shaded with
#define MENU_STAT_BAR_QUAD_HEIGHT 6 // height of one stat bar quad
// Digits MenuParseNumberToDigits leaves in the tail of g_Menu->digits that the
// stat bar value and the delta beside it are drawn from.
#define MENU_STAT_VALUE_DIGIT_COUNT 4
#define MENU_STAT_DELTA_DIGIT_COUNT 3
#define MENU_STAT_VALUE_DIGIT_START (MENU_MAX_DIGITS - MENU_STAT_VALUE_DIGIT_COUNT)
#define MENU_STAT_DELTA_DIGIT_START (MENU_MAX_DIGITS - MENU_STAT_DELTA_DIGIT_COUNT)

extern u8 g_MenuOverlayIndex; // Index of the menu overlay the menu was entered with
extern u16 g_MenuSaveChoiceStringIds[]; // String IDs of the menu strings
extern u16 g_MenuLoadChoiceStringIds[]; // String IDs of the menu strings
extern u16 g_MenuItemRowStringIds[]; // String IDs of the menu strings
extern s32 g_MenuCardSlotTotals;
extern s32 g_MenuSecondCardSlotTotal;
extern s32 g_MenuStatBarValue;
extern s32 g_MenuStatBarSavedValue;
extern s32 g_MenuStatBarDelta;
extern s32 g_MenuStatBarValueWidth;
extern s32 g_MenuStatBarDeltaWidth;
extern u8 g_MenuStatBarDeltaColorMode;
extern u8 g_MenuStatBarDeltaSignTexId;
extern s32 g_MenuStatBarX; // X offset of the stat bar value quads
extern s32 g_MenuStatBarY; // Y offset of the stat bar value quad rows
extern s32 g_MenuStatDigitsX; // X offset of the stat bar value digits
extern s32 g_MenuStatDigitsY; // Y offset of the stat bar value digits
extern CdlCB g_MenuSavedCdSyncCallback;
extern CdlCB g_MenuSavedCdReadyCallback;
extern CdlCB g_MenuSavedCdReadCallback;
extern u8 g_MenuSoundModeStringIds[];
extern u8 g_MenuGlyphSjisTable[]; // Glyph id of each character's name strip
extern u16 g_MenuEquipmentRowY[][2]; // Y offset of each equipment row of the equipment panel
extern s32 g_MenuNameTextureX[];
extern s32 g_MenuGearNameTextureX[]; // name-strip texture X of the equipment rows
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

void MenuSetupPointerCursors(s32 mode);
void MenuFreeScrollHandle(void);
void MenuFreeWindow(s32 index);
void MenuLoadResourceSet(s32 index);
void MenuSetStatRowLabelQuads(s32 x, s32 y, u_char statGroup);
void MenuDrawStatBars(u_char partySlot, s32 x, s32 y, u_char showDelta, u_char statGroup);
void MenuLoadStringsFromIds(s32 count, void* pStrings, void* pStringIds, void* pFlags);
void MenuSetRowQuadVertices(s32 count, void* pRows, void* pStringIds, void* pXOffsets, void* pFlags, u8 row, u8 col, u8 mode);
void func_801E86C8(s32 arg0);
void MenuSetSubMenuChoicePrims(s32 selected);
void MenuClearBytes(s32 count, void* pBuffer);
s32 SoundGetVolumeMode(void);
void SoundSetVolumeMode(s32 arg0);
void MenuClearGlyphTexture(void);
void MenuFreeCellPrimBlocks(void);
void MenuFreePrimBuffer(void);
void Vsync(s32 mode);
void MenuCloseCardEvents(void);
void MenuRenderFrame(void);
u_char func_801C93A8(void);
void MenuCreateWindow2Strings(s32 stringIndex);
void MenuFreeWindow2Strings(void);
void MenuSetPrimShadingMode(POLY_FT4* pPoly, u_char mode);
void MenuSetWindowBorderShading(s32 mode, u_char index);
s32 func_8002675C(MenuResourceDirectory* pDir, u32 index, POLY_FT4* pPrims, s32 context, s32 x, s32 y, s32 scale);
void MenuSetQuadVertices(SVECTOR* pVertices, u16 x, u16 y, u16 width, u16 height);
void MenuSetPolySemiTransGrey(P_TAG* pTag);
void ResourceHelperGetTexCoords(MenuResourceDirectory* pDir, u32 index, s32* pDirentCount, s32* pTexPageId, s32* pClutX, s32* pClutY, s32* pTexPageX, s32* pTexPageY);

void MenuSetGearWindowQuads(s32 partySlot, u_char showShoulderButtons, u_char isRiding) {
    u_char selected = (isRiding == 0);
    s32 i;

    GEAR_PRIMS->shoulderButtonPrimCount = 0;
    if (showShoulderButtons != 0) {
        for (i = 0; i < 2; i++) {
            func_8002675C(g_Menu->resources, g_MenuShoulderButtonIconTexIds[i],
                          &GEAR_PRIMS->shoulderButtonPrims[i * 2], g_Menu->renderContext, 0x78 + i * 0x20, 0x5A,
                          0x1000);
            MenuSetQuadVertices(GEAR_PRIMS->shoulderButtonVerts[i],
                                GEAR_PRIMS->shoulderButtonPrims[i * 2 + g_Menu->renderContext].x0,
                                GEAR_PRIMS->shoulderButtonPrims[i * 2 + g_Menu->renderContext].y0,
                                GEAR_PRIMS->shoulderButtonPrims[i * 2 + g_Menu->renderContext].x1 -
                                    GEAR_PRIMS->shoulderButtonPrims[i * 2 + g_Menu->renderContext].x0,
                                GEAR_PRIMS->shoulderButtonPrims[i * 2 + g_Menu->renderContext].y3 -
                                    GEAR_PRIMS->shoulderButtonPrims[i * 2 + g_Menu->renderContext].y0);
        }
        MenuSetPolySemiTransGrey((P_TAG*)&GEAR_PRIMS->shoulderButtonPrims[selected * 2 + g_Menu->renderContext]);
        GEAR_PRIMS->shoulderButtonPrims[selected * 2 + g_Menu->renderContext].tpage |= 0x20;
        setRGB0(&GEAR_PRIMS->shoulderButtonPrims[selected * 2 + g_Menu->renderContext], 0x20, 0x20, 0x20);
        GEAR_PRIMS->shoulderButtonRenderContext = g_Menu->renderContext;
        GEAR_PRIMS->shoulderButtonPrimCount = 2;
    }
}

void MenuSetStatRowLabelQuads(s32 x, s32 y, u_char statGroup) {
    s32 texCoords[6]; // Filled and ignored
    s32 start;
    s32 i;
    s32 j;

    ResourceHelperGetTexCoords(g_Menu->resources, MENU_TEX_STRING_DEFENSE, &texCoords[0], &texCoords[1], &texCoords[2],
                               &texCoords[3], &texCoords[4], &texCoords[5]);
    STAT_PRIMS->labelPrimCount = 0;
    for (i = 0; i < MENU_STAT_LABEL_ROW_COUNT - statGroup; i++) {
        start = STAT_PRIMS->labelPrimCount;
        STAT_PRIMS->labelPrimCount += func_8002675C(
            g_Menu->resources, g_MenuStatRowLabelTexIds[statGroup * MENU_STAT_LABEL_ROW_COUNT + i],
            &STAT_PRIMS->labelPrims[start * 2], g_Menu->renderContext, x + g_MenuStatRowLabelOffsetX[i],
            y + g_MenuStatRowLabelOffsetY[i], 0x1000);
        if (i & 1) {
            for (j = start; j < STAT_PRIMS->labelPrimCount; j++) {
                SetShadeTex(&STAT_PRIMS->labelPrims[j * 2 + g_Menu->renderContext], 0);
                setRGB0(&STAT_PRIMS->labelPrims[j * 2 + g_Menu->renderContext], MENU_STAT_LABEL_SHADE,
                        MENU_STAT_LABEL_SHADE, MENU_STAT_LABEL_SHADE);
            }
        }
    }
    for (i = 0; i < STAT_PRIMS->labelPrimCount; i++) {
        MenuSetQuadVertices(STAT_PRIMS->labelVerts[i], STAT_PRIMS->labelPrims[i * 2 + g_Menu->renderContext].x0,
                            STAT_PRIMS->labelPrims[i * 2 + g_Menu->renderContext].y0,
                            STAT_PRIMS->labelPrims[i * 2 + g_Menu->renderContext].x1 -
                                STAT_PRIMS->labelPrims[i * 2 + g_Menu->renderContext].x0,
                            STAT_PRIMS->labelPrims[i * 2 + g_Menu->renderContext].y3 -
                                STAT_PRIMS->labelPrims[i * 2 + g_Menu->renderContext].y0);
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
void MenuSetStatBarValues(u_short value, u_short savedValue, s32 maxValue) {
    s32 diff;

    g_MenuStatBarValue = value;
    g_MenuStatBarSavedValue = savedValue;
    diff = savedValue - value;
    g_MenuStatBarDelta = diff;
    g_MenuStatBarValueWidth = MENU_STAT_BAR_WIDTH_MAX * (100 * value / maxValue) / 10000;
    if (diff >= 0) {
        g_MenuStatBarDeltaColorMode = 2;
        g_MenuStatBarDeltaSignTexId = MENU_TEX_PLUS;
    } else {
        g_MenuStatBarDeltaColorMode = 3;
        g_MenuStatBarDeltaSignTexId = MENU_TEX_MINUS;
        g_MenuStatBarDelta = value - savedValue;
    }
    g_MenuStatBarDeltaWidth = MENU_STAT_BAR_WIDTH_MAX * (100 * g_MenuStatBarDelta / maxValue) / 10000;
}

s32 MenuMaxStatValue(s32 unusedArg, u16* p0, u16* p1) {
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

// Draws the stat bars of a stat panel: each row's value bar and digits and, when
// showDelta is set, the delta bar and signed delta digits beside it. max is an array so
// that it takes the first stack slot, as retail has it. digitCount counts the delta
// digits drawn, so gcc derives their x position from it.
void MenuDrawStatBars(u_char partySlot, s32 x, s32 y, u_char showDelta, u_char statGroup) {
    u16* pStat;
    u16* pSaved;
    s32 max[2];
    s32 digitCount;
    s32 quadX;
    s32 i;
    s32 j;

    if (showDelta == 0) {
        pStat = pSaved = g_Menu->pDressingRoom->statValues;
    } else {
        pStat = (u16*)((u8*)g_Menu->pEquipmentPanel + 0x280);
        pSaved = g_Menu->pDressingRoom->statValues;
    }
    max[0] = MenuMaxStatValue(0, pStat, pSaved);
    for (i = 0; i < MENU_STAT_LABEL_ROW_COUNT - statGroup; i++) {
        STAT_PRIMS->valueCount[i] = 0;
        STAT_PRIMS->deltaCount[i] = 0;
        MenuSetStatBarValues(pStat[i], pSaved[i], max[0]);
        MenuSetStatBarQuadColors(STAT_PRIMS->valueColors[i], 0);
        MenuSetQuadVertices(STAT_PRIMS->valueBar[i],
                            g_MenuStatBarX + x,
                            y + g_MenuStatBarY + i * MENU_DIGIT_SPACING,
                            g_MenuStatBarValueWidth, MENU_STAT_BAR_QUAD_HEIGHT);
        STAT_PRIMS->valueBarContext[i] = g_Menu->renderContext;
        MenuParseNumberToDigits(g_MenuStatBarValue);
        for (j = 0; j < MENU_STAT_VALUE_DIGIT_COUNT; j++) {
            if (g_Menu->digits[MENU_STAT_VALUE_DIGIT_START + j] != MENU_DIGIT_NONE) {
                STAT_PRIMS->valueCount[i] +=
                    func_8002675C(g_Menu->resources, g_Menu->digits[MENU_STAT_VALUE_DIGIT_START + j],
                                  &STAT_PRIMS->valuePrims[i][STAT_PRIMS->valueCount[i] * 2],
                                  g_Menu->renderContext,
                                  x + g_MenuStatDigitsX + j * MENU_DIGIT_SPACING,
                                  y + g_MenuStatDigitsY + i * MENU_DIGIT_SPACING, 0x1000);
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
        if (showDelta != 0) {
            MenuSetStatBarQuadColors(STAT_PRIMS->deltaColors[i], g_MenuStatBarDeltaColorMode);
            if (g_MenuStatBarDeltaColorMode == 2) {
                quadX = g_MenuStatBarX + x + g_MenuStatBarValueWidth;
            } else {
                quadX = g_MenuStatBarX + x + g_MenuStatBarValueWidth - g_MenuStatBarDeltaWidth;
            }
            MenuSetQuadVertices(STAT_PRIMS->deltaBar[i], quadX,
                                y + g_MenuStatBarY + i * MENU_DIGIT_SPACING,
                                g_MenuStatBarDeltaWidth, MENU_STAT_BAR_QUAD_HEIGHT);
            STAT_PRIMS->deltaBarContext[i] = g_Menu->renderContext;
            if (showDelta != 0 && g_MenuStatBarDelta != 0) {
                STAT_PRIMS->deltaCount[i] +=
                    func_8002675C(g_Menu->resources, g_MenuStatBarDeltaSignTexId,
                                  STAT_PRIMS->deltaPrims[i],
                                  g_Menu->renderContext, x + g_MenuStatDigitsX + 0x20,
                                  y + g_MenuStatDigitsY + i * MENU_DIGIT_SPACING, 0x1000);
                MenuParseNumberToDigits(g_MenuStatBarDelta);
                for (j = 0, digitCount = 0; j < MENU_STAT_DELTA_DIGIT_COUNT; j++) {
                    if (g_Menu->digits[MENU_STAT_DELTA_DIGIT_START + j] != MENU_DIGIT_NONE) {
                        STAT_PRIMS->deltaCount[i] +=
                            func_8002675C(g_Menu->resources, g_Menu->digits[MENU_STAT_DELTA_DIGIT_START + j],
                                          &STAT_PRIMS->deltaPrims[i][STAT_PRIMS->deltaCount[i] * 2],
                                          g_Menu->renderContext, x + g_MenuStatDigitsX + 0x28 + digitCount * MENU_DIGIT_SPACING,
                                          y + g_MenuStatDigitsY + i * MENU_DIGIT_SPACING, 0x1000);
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

void MenuDrawStatTable(s32 partySlot, u_char isEquipScreen, s32 showDelta, s32 statGroup) {
    s32 width = 0x98;
    s32 height = 0x26;
    u_char value;

    if (isEquipScreen != 0) {
        width = 0x80;
        height = 0x90;
    }
    value = statGroup;
    MenuSetStatRowLabelQuads(width, height, value);
    MenuDrawStatBars(partySlot, width, height, showDelta, value);
    g_Menu->pManager->shouldRenderStatTable = 1;
    STAT_PRIMS->labelContext = g_Menu->renderContext;
}

void MenuBuildEquipmentRows(u_char partySlot, u_char layout, u_char fromPanel, u_char isGear) {
    s32 rowCount;
    s32 rowX;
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
    pWeaponIds = g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].weaponId;
    pExtraIds = g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].extraWeaponIds;
    pAccessoryIds = g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].accessorySlots;
    if (layout != 0) {
        rowCount = MENU_EQUIPMENT_ROW_COUNT - 1;
        rowX = 0x28;
        rowTableOfs = 9;
        if (layout == 1) {
            rowTableOfs = 5;
        }
        ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->builtRows[MENU_EQUIPMENT_ROW_COUNT - 1] = 0;
    }
    if (isGear != 0) {
        pWeaponIds = g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].gearId].weaponId;
        pExtraIds = g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].gearId].extraWeaponIds;
        pAccessoryIds = g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].gearId].accessorySlots;
    }
    if (fromPanel != 0) {
        pWeaponIds = ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->weaponIds;
        pExtraIds = ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->extraWeaponIds;
        pAccessoryIds = ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->accessoryIds;
    }
    pHeap = HeapAlloc(0x3F6, 0);
    for (i = 0; i < rowCount; i++) {
        switch (i) {
        case 0:
            if (layout != 2) {
                if (isGear == 0) {
                    ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings[0].width = SystemRenderStringEntry(GetWeaponName(pWeaponIds[0]), pHeap, 0x24, 0);
                } else {
                    ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings[0].width = SystemRenderStringEntry(GetGearWeaponName(pWeaponIds[0]), pHeap, 0x24, 0);
                }
            } else if (isGear == 0) {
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
            if (i != MENU_EQUIPMENT_ROW_COUNT - 1 || isGear != 0) {
            if (layout < 2) {
                if (isGear == 0) {
                    ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings[i].width = SystemRenderStringEntry(GetAccessoryName(pAccessoryIds[i - 1]), pHeap, 0x24, i % 2);
                } else if (layout == 0) {
                    if (i == 1) {
                        ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings[i].width = SystemRenderStringEntry(GetGearWeaponName(pWeaponIds[3]), pHeap, 0x24, 1);
                    } else {
                        ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings[i].width = SystemRenderStringEntry(GetGearAccessoryName(pAccessoryIds[i - 2]), pHeap, 0x24, i % 2);
                    }
                } else {
                    ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings[i].width = SystemRenderStringEntry(GetGearAccessoryName(pAccessoryIds[i - 1]), pHeap, 0x24, i % 2);
                }
            } else if (isGear == 0) {
                ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings[i].width = SystemRenderStringEntry(GetWeaponName(pExtraIds[i]), pHeap, 0x24, i % 2);
            } else {
                ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings[i].width = SystemRenderStringEntry(GetGearWeaponName(pExtraIds[i]), pHeap, 0x24, i % 2);
            }
        }
        }
        if (i & 1) {
            loadImage = 1;
        } else if (isGear == 0) {
            loadImage = 0;
        } else if (layout == 0 && i == MENU_EQUIPMENT_ROW_COUNT - 1) {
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
        if (i == MENU_EQUIPMENT_ROW_COUNT - 1 && isGear == 0) {
            ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings[i].polys[g_Menu->renderContext].tpage = GetTPage(0, 0, 0x180, 0);
            ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings[i].polys[g_Menu->renderContext].clut =
                ((g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].gearId + 0xB) & 1) ? g_SystemPalette2 : g_SystemPalette1;
            setUV4(&((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings[i].polys[g_Menu->renderContext],
                   g_MenuGearNameTextureX[partySlot] * 4, g_MenuGlyphSjisTable[partySlot * 4], g_MenuGearNameTextureX[partySlot] * 4 + 0x60, g_MenuGlyphSjisTable[partySlot * 4],
                   g_MenuGearNameTextureX[partySlot] * 4, g_MenuGlyphSjisTable[partySlot * 4] + FONT_LETTER_HEIGHT, g_MenuGearNameTextureX[partySlot] * 4 + 0x60, g_MenuGlyphSjisTable[partySlot * 4] + FONT_LETTER_HEIGHT);
            ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings[i].width = 0x60;
        }
        MenuSetQuadVertices(((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings[i].vertices, rowX,
                            g_MenuEquipmentRowY[i + rowTableOfs][0],
                            ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->strings[i].width, FONT_LETTER_HEIGHT);
        ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->builtRows[i] = 1;
    }
    ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)->renderContext = g_Menu->renderContext;
    g_Menu->pManager->shouldRenderPanel[1] = 1;
    HeapFree(pHeap);
}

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
            MenuLoadStringsFromIds(sizeof(g_Menu->pManager->shouldRenderSoundModeStrings), g_Menu->soundModeStrings, g_MenuSoundModeStringIds, g_Menu->pManager->shouldRenderSoundModeStrings);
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
            MenuSetRowQuadVertices(6, g_Menu->soundModeStrings, g_MenuNameTextureX, g_MenuSubMenuRowXOffsets, g_Menu->pManager->shouldRenderSoundModeStrings,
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
    MenuClearBytes(sizeof(g_Menu->pManager->shouldRenderSoundModeStrings), g_Menu->pManager->shouldRenderSoundModeStrings);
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
    g_Menu->pCardData->cardEvents[0] = OpenEvent(SwCARD, EvSpIOE, EvMdNOINTR, NULL);
    g_Menu->pCardData->cardEvents[1] = OpenEvent(SwCARD, EvSpERROR, EvMdNOINTR, NULL);
    g_Menu->pCardData->cardEvents[2] = OpenEvent(SwCARD, EvSpTIMOUT, EvMdNOINTR, NULL);
    g_Menu->pCardData->cardEvents[3] = OpenEvent(SwCARD, EvSpNEW, EvMdNOINTR, NULL);
    EnableEvent(g_Menu->pCardData->cardEvents[0]);
    EnableEvent(g_Menu->pCardData->cardEvents[1]);
    EnableEvent(g_Menu->pCardData->cardEvents[2]);
    EnableEvent(g_Menu->pCardData->cardEvents[3]);
    ExitCriticalSection();
}

s32 MenuBeginCardOperation(void) {
    MenuCardData* pMenu;
    u_char result = 1;

    MenuCreateWindow2Strings(0x20);
    g_Menu->pManager->window2StringsActive = 1;
    while (g_Menu->transitionEffectState != 0) {
        MenuRenderFrame();
    }
    g_Menu->pCardData->unk4FE7 = 1;
    MenuRenderFrame();
    MenuOpenCardEvents();
    DrawSync(0);
    Vsync(0);
    EnterCriticalSection();
    g_MenuSavedCdSyncCallback = CdSyncCallback(0);
    g_MenuSavedCdReadyCallback = CdReadyCallback(0);
    g_MenuSavedCdReadCallback = CdReadCallback(0);
    ExitCriticalSection();
    pMenu = g_Menu->pCardData;
    pMenu->previousCardStatus[1] = MENU_SLOT_NONE;
    pMenu->previousCardStatus[0] = MENU_SLOT_NONE;
    g_Menu->pCardData->cardEnumerated[0] = 0;
    g_Menu->pCardData->cardEnumerated[1] = 0;
    g_Menu->pCardData->cardPollMode = 2;
    g_Menu->cardCheckTimer = MENU_CARD_CHECK_INTERVAL_FRAMES;
    MenuRenderFrame();
    MenuRenderFrame();
    if (func_801C93A8() == 0) {
        result = 0;
        if (g_Menu->pManager->window2StringsActive != 0) {
            MenuFreeWindow2Strings();
            g_Menu->pManager->window2StringsActive = 0;
        }
    }
    return result;
}
extern u8 g_ShopIndex;
extern u8 g_MenuCharactersAllocated; // Set once the three MenuCharacter records have been allocated
extern u8 g_MenuColumnRowStringIds[];
extern u8 g_MenuPanelRowXOffsets[];
extern s32 g_MenuCharacterLabelXPositions[]; // X positions of the character panel label glyphs, first row of the layout
extern s32 g_MenuGearCharacterLabelXPositions[]; // The same X positions, second row of the layout
extern s32 g_MenuCharacterLabelYPositions[]; // Y positions of the label glyphs of the first row
extern s32 g_MenuGearCharacterLabelYPositions[]; // Y positions of the label glyphs of the second row

void MenuBuildCharacterPrims(MenuCharacter* pCharacter, u_char characterId, u_char localIndex, s32 positionsX, s32 positionsY, u_char isGear);
void MenuSetFt4QuadVertices(POLY_FT4* pPoly, u_short x, u_short y, u_char u, u_char v, s32 width, s32 height);
void MenuSetRowQuadVertices(s32 count, void* pStrings, void* pStringIds, void* pXOffsets, void* pShouldRender,
                            u8 row, u8 col, u8 mode);
void MenuAllocatePrimBuffer(void);
void MenuCreateCellPrimBlocks(void);
void MenuStartOpenAnimation(void);
void MenuTweenCharacterWindows(u_char isCreate, u_char isSubmenuOpening);
s32 MenuBeginCardOperation(void);
void MenuResetSelectionCursorFlags(void);
s32 MenuUpdateSubMenuChoice(u_char saveOnce);
extern u8 g_MenuCardSaveListStale;
extern u8 g_MenuSoftResetEnabled;
void* GetStringEntry(void* pStringData, u32 index);
void MenuSetStringPrimitives(MenuString* pStringList, s32 index, s32 yOffset, s32 flags);
void* GetItemName(int entryId);
s32 SystemRenderStringEntry(u8* pSrc, void* pDst, s32 len, s32 mode);
void SystemDecodeGlyphCodesN(u16* pInput, u8* pOutput, int count);

void MenuShutdown(void) {
    s32 i;

    g_Menu->cardSlotState = 0;
    MenuClearGlyphTexture();
    MenuFreeCellPrimBlocks();
    MenuFreePrimBuffer();
    for (i = 0; i < MENU_CARD_COUNT * MENU_CARD_RECORD_COUNT; i++) {
        g_Menu->pCardData->records[i].hasIcon = 0;
    }
    g_Menu->pCardData->previousCardSlotCounts[0] = MENU_SLOT_NONE;
    g_Menu->pCardData->previousCardSlotCounts[1] = MENU_SLOT_NONE;
    g_MenuSecondCardSlotTotal = 0;
    g_MenuCardSlotTotals = 0;
    DrawSync(0);
    Vsync(0);
    EnterCriticalSection();
    CdSyncCallback(g_MenuSavedCdSyncCallback);
    CdReadyCallback(g_MenuSavedCdReadyCallback);
    CdReadCallback(g_MenuSavedCdReadCallback);
    ExitCriticalSection();
}

void MenuLoadCardChoiceStrings(void) {
    if (g_MenuOverlayIndex != 2) {
        MenuLoadStringsFromIds(sizeof(g_Menu->choiceStrings) / sizeof(g_Menu->choiceStrings[0]), g_Menu->choiceStrings, g_MenuSaveChoiceStringIds,
                               g_Menu->pManager->shouldRenderChoiceStrings);
    } else {
        MenuLoadStringsFromIds(sizeof(g_Menu->choiceStrings) / sizeof(g_Menu->choiceStrings[0]), g_Menu->choiceStrings, g_MenuLoadChoiceStringIds,
                               g_Menu->pManager->shouldRenderChoiceStrings);
    }
}

s32 MenuRunSubMenuChoiceLoop(u8 cancelFails, u8 saveOnce) {
    u8 active;
    u8 firstRun;
    s32 stringSet;
    u8 result;

    active = 1;
    firstRun = 1;
    result = 1;
    stringSet = 0;
    g_MenuSoftResetEnabled = 0;
    g_Menu->subMenuChoice = 2;
    if (g_MenuOverlayIndex == 0 && g_ShopIndex == 0) {
        g_Menu->subMenuChoice = result;
    }
    g_Menu->subMenuPrevChoice = 0xFF;
    MenuLoadCardChoiceStrings();
    MenuRenderFrame();
    while (active != 0) {
        g_Menu->pManager->characterWindowBuilt = 0;
        g_Menu->cardSlotState = 1;
        if (firstRun != 0) {
            MenuAllocatePrimBuffer();
            MenuCreateCellPrimBlocks();
            g_Menu->pCardData->cardStatus[0] = 1;
            g_Menu->pCardData->cardStatus[1] = 1;
            MenuStartOpenAnimation();
            switch (g_MenuOverlayIndex) {
            case 0:
                MenuTweenCharacterWindows(0, 0);
                if (g_ShopIndex == 0) {
                    stringSet = 9;
                }
                break;
            case 2:
                stringSet = 7;
                break;
            case 3:
                break;
            }
            func_801E86C8(stringSet);
            g_Menu->pManager->playTimeDigitsActive = 0;
            firstRun = 0;
            g_Menu->pManager->shouldRenderWindow[1] = 0;
            if ((u_char)MenuBeginCardOperation()) {
                if (g_MenuOverlayIndex != 0) {
                    result = 0;
                }
                break;
            }
            g_Menu->pManager->isPanelActive[5] = 1;
        }
        if (g_MenuCardSaveListStale != 0) {
            MenuCreateWindow2Strings(0x20);
        }
        if (func_801C93A8() != 0) {
            active = 0;
        }
        if (g_MenuCardSaveListStale != 0) {
            MenuFreeWindow2Strings();
            g_MenuCardSaveListStale = 0;
        }
        if (active == 0) {
            break;
        }
        if (g_Menu->subMenuChoice != g_Menu->subMenuPrevChoice) {
            MenuSetRowQuadVertices(6, g_Menu->choiceStrings, g_MenuLoadChoiceStringIds, g_MenuPanelRowXOffsets,
                                   g_Menu->pManager->shouldRenderChoiceStrings, g_Menu->subMenuChoice, 7, 0);
            if (g_MenuOverlayIndex != 2) {
                MenuSetSubMenuChoicePrims(0);
            } else {
                MenuSetSubMenuChoicePrims(7);
            }
            g_Menu->subMenuPrevChoice = g_Menu->subMenuChoice;
        }
        switch (g_Menu->input) {
        case MENU_INPUT_CONFIRM:
            MenuResetSelectionCursorFlags();
            MenuClearBytes(6, g_Menu->pManager->shouldRenderChoiceStrings);
            active = MenuUpdateSubMenuChoice(saveOnce);
            g_Menu->subMenuPrevChoice = 0xFF;
            MenuLoadCardChoiceStrings();
            if (g_MenuOverlayIndex == 2) {
                break;
            }
            // fall-through
        case MENU_INPUT_BACK:
            active = 0;
            if (cancelFails != 0) {
                result = 0;
            }
            break;
        case MENU_INPUT_DOWN:
            if (g_Menu->subMenuChoice != 0) {
                g_Menu->subMenuChoice--;
            } else {
                g_Menu->subMenuChoice = g_Menu->subMenuNumChoices + 0xFF;
            }
            break;
        case MENU_INPUT_UP:
            if (++g_Menu->subMenuChoice >= g_Menu->subMenuNumChoices) {
                g_Menu->subMenuChoice = 0;
            }
            break;
        }
    }
    if (g_Menu->pCardData->cardStatus[0] == 0 && g_Menu->pCardData->cardStatus[1] == 0 && g_MenuOverlayIndex != 0) {
        result = 0;
    }
    g_Menu->pManager->isPanelActive[5] = 0;
    g_Menu->pManager->characterWindowBuilt = 0;
    g_Menu->pManager->shouldRenderPointerCursor = 0;
    g_Menu->pManager->unk3 = 0;
    MenuClearBytes(6, g_Menu->pManager->shouldRenderChoiceStrings);
    MenuCloseCardEvents();
    return result;
}

void MenuInitializeItemPanel(void) {
    MenuItemRows* pMenu;

    MenuSetupPointerCursors(2);
    MenuLoadStringsFromIds(MENU_ITEM_ROW_STRING_COUNT, g_Menu->itemRowStrings, g_MenuItemRowStringIds,
                           g_Menu->pManager->shouldRenderItemRowStrings);
    pMenu = HeapAlloc(sizeof(MenuItemRows), 0);
    g_Menu->pItemRows = pMenu;
    bzero(pMenu, sizeof(MenuItemRows));
    MenuLoadResourceSet(0);
}

void MenuFreeItemPanel(void) {
    MenuFreeScrollHandle();
    MenuFreeWindow(3);
    MenuFreeWindow(4);
    g_Menu->pManager->shouldRenderItemPanel = 0;
    MenuLoadResourceSet(MENU_PANEL_FREE_OFFSET);
    HeapFree(g_Menu->pItemRows->pVramBuffer);
    HeapFree(g_Menu->pItemRows);
    HeapFree(g_Menu->pDressingRoom->pItemsData);
}

// Builds the strings and quads of the sixteen item rows shown from row `topRow` on, and clears
// the id or the quantity of an inventory slot whose other half is zero.
void MenuBuildItemRows(s32 topRow) {
    u8 digitCodes[4];
    u8 text[8];
    RECT rect;
    void* pWorkspace;
    u8 tens;
    u8 itemShade;
    u8 displayFlags;
    s32 x;
    s32 y;
    s32 i;

    pWorkspace = HeapAlloc(0x3F6, 0);
    digitCodes[1] = 0;
    digitCodes[3] = 0;
    for (i = 0; i < 0x10; i++) {
        if (g_GameState.itemIDs[topRow * 2 + i] != 0) {
            if (g_GameState.itemQuantities[topRow * 2 + i] != 0) {
                if (g_GameState.itemQuantities[topRow * 2 + i] >= 0x64) {
                    g_GameState.itemQuantities[topRow * 2 + i] = 0x63;
                }
                g_Menu->pItemRows->itemNameStrings[i].width =
                    SystemRenderStringEntry(GetItemName(g_GameState.itemIDs[topRow * 2 + i]), pWorkspace, 0x24, 0);
                tens = g_GameState.itemQuantities[topRow * 2 + i] / 10;
                digitCodes[0] = tens != 0 ? tens + 0x10 : 0xC3;
                digitCodes[2] = g_GameState.itemQuantities[topRow * 2 + i] % 10 + 0x10;
                SystemDecodeGlyphCodesN((u16*)digitCodes, text, 2);
                g_Menu->pItemRows->itemQuantityStrings[i].width =
                    SystemRenderStringEntry(text, pWorkspace, 0x24, 1);
                rect.x = 0x180 + (i & 1) * 0x18;
                rect.y = 0x80 + (i / 2) * FONT_LETTER_HEIGHT;
                rect.w = 0x28;
                rect.h = FONT_LETTER_HEIGHT;
                LoadImage(&rect, (u_long*)pWorkspace);
                DrawSync(0);
                displayFlags = g_Menu->pDressingRoom->pItemsData[g_GameState.itemIDs[topRow * 2 + i]].displayFlags;
                if ((displayFlags & 0x20) && (g_ShopIndex == 0)) {
                    itemShade = 0;
                } else {
                    itemShade = displayFlags & 0x80;
                }
                MenuSetStringPrimitives(&g_Menu->pItemRows->itemNameStrings[i], i, 0x80, itemShade | 1);
                MenuSetStringPrimitives(&g_Menu->pItemRows->itemQuantityStrings[i], i, 0x80, itemShade | 2);
                y = i / 2;
                x = (i % 2) * 0x88;
                y = y * 0x10 | 0xE;
                MenuSetQuadVertices(g_Menu->pItemRows->itemNameStrings[i].vertices, ((x + 0x28) >> 3) << 3,
                                    y, g_Menu->pItemRows->itemNameStrings[i].width,
                                    FONT_LETTER_HEIGHT);
                MenuSetQuadVertices(g_Menu->pItemRows->itemQuantityStrings[i].vertices, ((x + 0x90) >> 3) << 3,
                                    y, g_Menu->pItemRows->itemQuantityStrings[i].width,
                                    FONT_LETTER_HEIGHT);
                g_Menu->pItemRows->itemNameStrings[i].renderContext = g_Menu->renderContext;
                g_Menu->pItemRows->itemQuantityStrings[i].renderContext = g_Menu->renderContext;
                g_Menu->pItemRows->shouldRenderRows[i] = 1;
            } else {
                g_GameState.itemIDs[topRow * 2 + i] = 0;
                g_Menu->pItemRows->shouldRenderRows[i] = 0;
            }
        } else {
            g_GameState.itemQuantities[topRow * 2 + i] = 0;
            g_Menu->pItemRows->shouldRenderRows[i] = 0;
        }
    }
    HeapFree(pWorkspace);
    g_Menu->pManager->shouldRenderItemPanel = 1;
}

void MenuBuildItemPrims(s32 column, s32 topRow) {
    MenuShopItem* pItem;
    RECT rect;
    void* pImage;
    u8* pItemId;
    u8* pItemIds;
    u16 flags;
    u8 rowAlt;
    s32 quantityXOffset;
    s32 rowFlags;
    u8 row;

    pItemIds = g_GameState.itemIDs;
    pItemId = &pItemIds[topRow * 2 + column];
    if (*pItemId != 0) {
        pImage = HeapAlloc(MENU_ITEM_DESC_IMAGE_BUFFER_SIZE, 0);
        bzero(pImage, MENU_ITEM_DESC_IMAGE_BUFFER_SIZE);
        g_Menu->pItemRows->primGroupStrings[2].width =
            SystemRenderStringEntry(GetStringEntry(g_Menu->pItemRows->pVramBuffer, *pItemId), pImage, 0x39, 0);
        rect.x = 0x140;
        rect.y = 0x4E;
        rect.w = 0x3C;
        rect.h = FONT_LETTER_HEIGHT;
        LoadImage(&rect, pImage);
        DrawSync(0);
        MenuSetStringPrimitives(&g_Menu->pItemRows->primGroupStrings[2], 0, 0, 0);
        MenuSetFt4QuadVertices(&g_Menu->pItemRows->primGroupStrings[2].polys[g_Menu->renderContext], 0x1C, 0xA1, 0, 0x4E,
                               g_Menu->pItemRows->primGroupStrings[2].width, FONT_LETTER_HEIGHT);
        MenuSetQuadVertices(g_Menu->pItemRows->primGroupStrings[2].vertices, 0x1C, 0xA1,
                            g_Menu->pItemRows->primGroupStrings[2].width, FONT_LETTER_HEIGHT);
        HeapFree(pImage);
        quantityXOffset = (g_Menu->pItemRows->itemQuantityStrings[column].width == 0x10) * 4;
        memmove(&g_Menu->pItemRows->primGroupStrings[0], &g_Menu->pItemRows->itemNameStrings[column], sizeof(MenuString));
        memmove(&g_Menu->pItemRows->primGroupStrings[1], &g_Menu->pItemRows->itemQuantityStrings[column],
                sizeof(MenuString));
        MenuSetQuadVertices(g_Menu->pItemRows->primGroupStrings[0].vertices, 0x10, 0x93,
                            g_Menu->pItemRows->itemNameStrings[column].width, FONT_LETTER_HEIGHT);
        MenuSetQuadVertices(g_Menu->pItemRows->primGroupStrings[1].vertices, quantityXOffset | 0x78, 0x93,
                            g_Menu->pItemRows->itemQuantityStrings[column].width, FONT_LETTER_HEIGHT);
        ((P_TAG*)&g_Menu->pItemRows->primGroupStrings[0].polys[g_Menu->renderContext])->r0 = 0x80;
        ((P_TAG*)&g_Menu->pItemRows->primGroupStrings[0].polys[g_Menu->renderContext])->g0 = 0x80;
        ((P_TAG*)&g_Menu->pItemRows->primGroupStrings[0].polys[g_Menu->renderContext])->b0 = 0x80;
        SetSemiTrans(&g_Menu->pItemRows->primGroupStrings[0].polys[g_Menu->renderContext], 0);
        ((P_TAG*)&g_Menu->pItemRows->primGroupStrings[1].polys[g_Menu->renderContext])->r0 = 0x80;
        ((P_TAG*)&g_Menu->pItemRows->primGroupStrings[1].polys[g_Menu->renderContext])->g0 = 0x80;
        ((P_TAG*)&g_Menu->pItemRows->primGroupStrings[1].polys[g_Menu->renderContext])->b0 = 0x80;
        SetSemiTrans(&g_Menu->pItemRows->primGroupStrings[1].polys[g_Menu->renderContext], 0);
        MenuClearBytes(MENU_ITEM_ROW_STRING_COUNT, g_Menu->pManager->shouldRenderItemRowStrings);
        pItem = &g_Menu->pDressingRoom->pItemsData[*pItemId];
        if (pItem->displayFlags & 0xC0) {
            flags = pItem->flags;
            if (flags & 0x4000) {
                row = 2;
            } else {
                rowFlags = flags & 0x1000;
                row = rowFlags == 0;
            }
            MenuSetRowQuadVertices(MENU_ITEM_ROW_STRING_COUNT, g_Menu->itemRowStrings, g_MenuColumnRowStringIds,
                                   g_MenuPanelRowXOffsets, g_Menu->pManager->shouldRenderItemRowStrings, row, 0, 1);
            rowAlt = (pItem->flags & 3) + 3;
            MenuSetRowQuadVertices(MENU_ITEM_ROW_STRING_COUNT, g_Menu->itemRowStrings, g_MenuColumnRowStringIds,
                                   g_MenuPanelRowXOffsets, g_Menu->pManager->shouldRenderItemRowStrings, rowAlt, 0, 1);
            ((P_TAG*)&g_Menu->itemRowStrings[row].polys[g_Menu->renderContext])->r0 = 0x80;
            ((P_TAG*)&g_Menu->itemRowStrings[row].polys[g_Menu->renderContext])->g0 = 0x80;
            ((P_TAG*)&g_Menu->itemRowStrings[row].polys[g_Menu->renderContext])->b0 = 0x80;
            SetSemiTrans(&g_Menu->itemRowStrings[row].polys[g_Menu->renderContext], 0);
            ((P_TAG*)&g_Menu->itemRowStrings[rowAlt].polys[g_Menu->renderContext])->r0 = 0x80;
            ((P_TAG*)&g_Menu->itemRowStrings[rowAlt].polys[g_Menu->renderContext])->g0 = 0x80;
            ((P_TAG*)&g_Menu->itemRowStrings[rowAlt].polys[g_Menu->renderContext])->b0 = 0x80;
            SetSemiTrans(&g_Menu->itemRowStrings[rowAlt].polys[g_Menu->renderContext], 0);
        }
        g_Menu->pItemRows->primGroupStrings[0].renderContext = g_Menu->renderContext;
        g_Menu->pItemRows->primGroupStrings[1].renderContext = g_Menu->renderContext;
        g_Menu->pItemRows->primGroupStrings[2].renderContext = g_Menu->renderContext;
        g_Menu->pItemRows->shouldRenderPrimGroup = 1;
    } else {
        MenuClearBytes(MENU_ITEM_ROW_STRING_COUNT, g_Menu->pManager->shouldRenderItemRowStrings);
        g_Menu->pItemRows->shouldRenderPrimGroup = 0;
    }
}

void MenuInitializeArrowCursor(u_char index) {
    g_Menu->arrowCursors[index] = HeapAlloc(sizeof(MenuArrowCursor), 0);
    bzero(g_Menu->arrowCursors[index], sizeof(MenuArrowCursor));
    g_Menu->arrowCursors[index]->curAnimFrame = MENU_ARROW_CURSOR_LAST_ANIM_FRAME;
    g_Menu->arrowCursors[index]->animFrameDuration = 0;
}

void MenuBuildArrowCursorPrim(s32 position, s32 topRow, u_char layout, u_char cursorIndex) {
    MenuArrowCursor* pCursor;
    u8* pPoly;
    s32 ofsX;
    s32 ofsY;
    SVECTOR* pVertices;
    u16 x;
    u16 y;
    u16 lx0;
    u16 ly0;
    u16 lx1;
    u16 ly1;
    s32 shouldDraw = 1;

    pCursor = g_Menu->arrowCursors[cursorIndex];
    if (++pCursor->animFrameDuration >= MENU_ARROW_CURSOR_ANIM_FRAME_TICKS) {
        pCursor->curAnimFrame--;
        if (pCursor->curAnimFrame < 0) {
            pCursor->curAnimFrame = MENU_ARROW_CURSOR_LAST_ANIM_FRAME;
        }
        pCursor->animFrameDuration = 0;
    }
    switch (layout) {
    case 0:
        ofsX = (position % 2) * 0x88 + 0x1C;
        ofsY = (position / 2) * 0x10 + 0x11;
        break;
    case 1:
        if (position >= topRow * 2 && position < topRow * 2 + 0x10) {
            ofsX = (position % 2) * 0x88 + 0x18;
            ofsY = ((position - topRow * 2) / 2) * 0x10 + 0x11;
        } else {
            shouldDraw = 0;
        }
        break;
    case 2:
        ofsX = (position % 2) * 0x88 + 0x18;
        ofsY = (position / 2) * 0x10 + 0x14;
        break;
    case 3:
        ofsX = 0xA0;
        ofsY = position * 13 + 0x14;
        shouldDraw = 2;
        break;
    }
    if (shouldDraw != 0) {
        func_8002675C(g_Menu->resources, pCursor->curAnimFrame + MENU_TEX_ARROW_CURSOR, (POLY_FT4*)pCursor,
                      g_Menu->renderContext, 0, 0, 0x1000);
        pVertices = pCursor->vertices;
        pPoly = (u8*)pCursor + g_Menu->renderContext * sizeof(POLY_FT4);
        lx0 = *(u16*)(pPoly + 8);
        ly0 = *(u16*)(pPoly + 0xA);
        lx1 = *(u16*)(pPoly + 0x10);
        ly1 = *(u16*)(pPoly + 0x22);
        x = lx0 + ofsX;
        y = ly0 + ofsY;
        MenuSetQuadVertices(pVertices, x, y, lx1 - lx0, ly1 - ly0);
        pCursor->renderContext = g_Menu->renderContext;
        g_Menu->pManager->shouldRenderArrowCursor[cursorIndex] = 1;
    } else {
        g_Menu->pManager->shouldRenderArrowCursor[cursorIndex] = 0;
    }
}
void MenuFreeArrowCursor(u_char index) {
    HeapFree(g_Menu->arrowCursors[index]);
    g_Menu->pManager->shouldRenderArrowCursor[index] = 0;
}

void MenuSetAllPrimsShadingMode(u_char shadingMode) {
    POLY_FT4* pPoly;
    MenuString* pRow;
    MenuString* pRows;
    s32 rc;
    s32 i;

    MenuSetWindowBorderShading(3, shadingMode);
    MenuSetWindowBorderShading(4, shadingMode);
    pPoly = &g_Menu->pScrollHandle->polys[g_Menu->pScrollHandle->renderContext];
    MenuSetPrimShadingMode(pPoly, shadingMode);
    for (i = 0; i < 0x10; i++) {
        pRows = g_Menu->pItemRows->itemNameStrings;
        pRow = &pRows[i];
        if (g_Menu->pItemRows->itemNameStrings[i].polys[pRow->renderContext].r0 != 0x20) {
            MenuSetPrimShadingMode(&pRow->polys[pRow->renderContext], shadingMode);
            rc = g_Menu->pItemRows->itemQuantityStrings[i].renderContext;
            MenuSetPrimShadingMode(&g_Menu->pItemRows->itemQuantityStrings[i].polys[rc], shadingMode);
        }
    }
    for (i = 0; i < 2; i++) {
        pPoly = &g_Menu->arrowCursors[i]->polys[g_Menu->arrowCursors[i]->renderContext];
        MenuSetPrimShadingMode(pPoly, shadingMode);
    }
    pPoly = &g_Menu->pItemRows->primGroupStrings[0].polys[g_Menu->pItemRows->primGroupStrings[0].renderContext];
    MenuSetPrimShadingMode(pPoly, shadingMode);
    pPoly = &g_Menu->pItemRows->primGroupStrings[1].polys[g_Menu->pItemRows->primGroupStrings[1].renderContext];
    MenuSetPrimShadingMode(pPoly, shadingMode);
    pPoly = &g_Menu->pItemRows->primGroupStrings[2].polys[g_Menu->pItemRows->primGroupStrings[2].renderContext];
    MenuSetPrimShadingMode(pPoly, shadingMode);
    for (i = 0; i < 8; i++) {
        pPoly = &g_Menu->itemRowStrings[i].polys[g_Menu->itemRowStrings[i].renderContext];
        MenuSetPrimShadingMode(pPoly, shadingMode);
    }
}

void MenuBuildPartyCharacterPrims(s32 panelKind) {
    MenuCharacter* pCharacter;
    s32* pPositionsX;
    s32* pPositionsY;
    u8 characterId;
    u8 shouldBuild;
    s32 i;

    if (g_MenuCharactersAllocated == 0) {
        for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
            pCharacter = (g_Menu->currentCharacters[i] = HeapAlloc(sizeof(MenuCharacter), 0));
            bzero(pCharacter, sizeof(MenuCharacter));
        }
        g_MenuCharactersAllocated = 1;
    }
    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        bzero(g_Menu->currentCharacters[i], sizeof(MenuCharacter));
    }
    // Retail keeps the gear-position flag in the parameter's own variable: the
    // 0/1 store reuses its register, and a separate local lands in $v0.
    if ((u_char)panelKind != 2) {
        panelKind = 0;
        pPositionsX = g_MenuCharacterLabelXPositions;
        pPositionsY = g_MenuCharacterLabelYPositions;
    } else {
        pPositionsX = g_MenuGearCharacterLabelXPositions;
        pPositionsY = g_MenuGearCharacterLabelYPositions;
        panelKind = 1;
    }
    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        pCharacter = g_Menu->currentCharacters[i];
        characterId = g_Menu->pManager->currentCharacterIDs[i];
        shouldBuild = 1;
        if (characterId != CHARACTER_ID_NONE) {
            if ((u_char)panelKind) {
                shouldBuild = g_GameState.characters[characterId].gearId != GEAR_ID_NONE;
            }
            if (shouldBuild) {
                MenuBuildCharacterPrims(pCharacter, characterId, i, (s32)pPositionsX, (s32)pPositionsY,
                                        (u_char)panelKind);
            }
        } else {
            pCharacter->shouldRender = 0;
        }
    }
    g_Menu->pManager->shouldRenderCharacters = 1;
    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        setXY4(&g_Menu->pCursors->polysCursor[i * 2 + g_Menu->pCursors->renderContexts[i]],
               0x90, i * 0x38 + 0x30, 0xA0, i * 0x38 + 0x30,
               0x90, i * 0x38 + 0x40, 0xA0, i * 0x38 + 0x40);
    }
}
