#include "common.h"
#include "main/game.h"
#include "system/menu.h"
#include "menu/gear_window.h"
#include "menu/prim_buffer.h"
#include "menu/stat_prims.h"
#include "menu/main.h"

extern u8 g_MenuOverlayIndex;
extern u_char MenuEraseCardSaveFile(void);
extern void MenuSetupPointerCursors(s32 mode);
extern void MenuHidePointerCursors(void);

extern void MenuResetSlotSelection(void);
extern s32 MenuIsSlotUsable(s32 filter);
extern s32 MenuFindFirstValidSlot(s32 filter);
extern u_char MenuConfirmationWindow(u_char textId, u_char secondTextId, u_char waitForChoice);
extern s32 MenuHandleCardSlotInput(s32 filter);
extern void MenuCreateWindow2Strings(u_char stringIndex);
extern void MenuFreeWindow2Strings(void);
extern void MenuPlaySoundEffect(u_char soundEffectId);
extern void MenuRenderFrame(void);
extern s32 g_MenuCardSlotOrder[];
extern u8 g_MenuCardSaveListStale;

// The memory card directory prefix a slot's filename is appended to: g_MenuCardPathPrefix0
// reads "bu00:", g_MenuCardPathPrefix1 "bu10:".
typedef struct {
    /* 0x0 */ u32 deviceName;
    /* 0x4 */ s16 separator;
} MenuCardPrefix; // Size: 0x6

extern MenuCardPrefix g_MenuCardPathPrefix0;
extern MenuCardPrefix g_MenuCardPathPrefix1;

// Reads the save file of the slot MenuResetSlotSelection/MenuFindFirstValidSlot picked
// off the card and erases it from the card. Returns the "stay in the menu" flag, and
// repeats the whole selection loop while the erase was skipped.
// path holds the "bu00:"/"bu10:" card prefix followed by the record's own id string.
u_char MenuEraseCardSaveFile(void) {
    char path[0x40];
    u_char ready = 1;
    s32 repeat = 1;
    u_char result = 0;
    s32 slot;
    s32 i;
    s32 recordIndex;

    MenuResetSlotSelection();
    do {
        if (MenuReadCardSaves() & 0xFF) {
            result = 1;
            break;
        }
        if (ready) {
            ready = 0;
            if (g_Menu->pManager->window2StringsActive) {
                MenuFreeWindow2Strings();
            }
            g_Menu->pCursors->shouldRender[0] = 1;
        }
        if (!MenuIsSlotUsable(0)) {
            slot = MenuFindFirstValidSlot(0);
            g_Menu->pCardData->selectedSlot = slot;
            if (slot == MENU_SLOT_NONE) {
                g_Menu->pCursors->shouldRender[0] = 0;
                g_Menu->pManager->savePreviewBuilt = 0;
                MenuConfirmationWindow(0x62, MENU_WINDOW_TEXT_NONE, 0);
                break;
            }
        }
        g_Menu->pManager->shouldRenderCursors = 1;
        switch (MenuHandleCardSlotInput(0)) {
            case 1:
                g_Menu->pCursors->shouldUpdatePosition[0] = 0;
                g_Menu->pCardData->cardPollMode = 0;
                if (MenuConfirmationWindow(0x56, 0x59, 1) != 0) {
                    MenuCreateWindow2Strings(0x50);
                    g_Menu->pManager->shouldRenderCursors = 0;
                    g_Menu->pManager->savePreviewBuilt = 0;
                    g_Menu->pCardData->previousSelectedSlot = MENU_SLOT_NONE;
                    if (g_Menu->pCardData->selectedSlot < MENU_CARD_SLOT_COUNT) {
                        memcpy(path, &g_MenuCardPathPrefix0, 6);
                    } else {
                        memcpy(path, &g_MenuCardPathPrefix1, 6);
                    }
                    recordIndex = g_Menu->pCardData->slotRecordIndexes[g_MenuCardSlotOrder[g_Menu->pCardData->selectedSlot]];
                    strcat(path, g_Menu->pCardData->records[recordIndex].ids);
                    erase(path);
                    MenuFreeWindow2Strings();
                    g_Menu->soundEffectsEnabled = 1;
                    MenuPlaySoundEffect(0x34);
                    g_Menu->soundEffectsEnabled = 0;
                    MenuConfirmationWindow(0x5C, MENU_WINDOW_TEXT_NONE, 0);
                    g_Menu->pCardData->cardPollMode = 2;
                    while (g_Menu->cardCheckTimer != 1) {
                        MenuRenderFrame();
                    }
                    for (i = 0; i < 0x20; i++) {
                        g_Menu->pCardData->slotRecordIndexes[i] = MENU_SLOT_NONE;
                        g_Menu->pCardData->slotHasGameSave[i] = 0;
                        g_Menu->pCardData->records[i].hasIcon = 0;
                    }
                    g_Menu->pCardData->cardEnumerated[0] = 0;
                    g_Menu->pCardData->cardEnumerated[1] = 0;
                    g_Menu->pCardData->previousCardSlotCounts[0] = MENU_SLOT_NONE;
                    g_Menu->pCardData->previousCardSlotCounts[1] = MENU_SLOT_NONE;
                    g_MenuCardSaveListStale = 1;
                }
                g_Menu->pCursors->shouldUpdatePosition[0] = 1;
                // Falls through: the cursor update above is the last thing the card
                // erase arm does before the selection loop is left.
            case 2:
                repeat = 0;
                break;
        }
    } while (repeat);
    g_Menu->pCardData->cardPollMode = 1;
    g_Menu->unk334 = 1;
    g_Menu->soundEffectsEnabled = 1;
    return result;
}
s32 MenuUpdateSubMenuChoice(u_char saveOnce) {
    u_char result = 1;
    u8 choice;

    MenuSetupPointerCursors(0);
    g_Menu->pManager->shouldRenderCursors = 0;
    choice = g_Menu->subMenuChoice;
    switch (choice) {
        case 0:
            g_Menu->unk334 = 7;
            if (MenuEraseCardSaveFile()) {
                result = 0;
            }
            break;
        case 1:
            g_Menu->unk334 = 6;
            if (MenuCopyCardSaveFile()) {
                result = 0;
            }
            break;
        case 2:
            if (g_MenuOverlayIndex != choice) {
                g_Menu->unk334 = 3;
                if (MenuSaveGameToCard(saveOnce)) {
                    result = 0;
                }
            } else {
                g_Menu->unk334 = 2;
                if (MenuLoadGameFromCard()) {
                    result = 0;
                }
            }
            break;
    }
    MenuHidePointerCursors();
    return result;
}

#define MENU_LABEL_GLYPH_COUNT 9 // glyph ids per character label row (isGear picks the row)
#define MENU_LABEL_GLYPH_NONE 0xFFFF // g_MenuCharacterLabelGlyphIds entry with no glyph
#define MENU_EQUIPMENT_PANEL_ROW_COUNT 5 // rows of the equipment panel (g_Menu->pEquipmentPanel)
#define MENU_CHARACTER_CELL_TIMER_FRAMES 15 // characterCellTimer wraps at this frame count
#define MENU_CHARACTER_CELL_FRAME_COUNT 6 // frames in one character cell animation cycle
#define MENU_SELECTION_TINT_DISABLED 0x20 // r0/g0/b0 of a disabled selection menu prim
#define MENU_SELECTION_TINT_NORMAL 0x80 // r0/g0/b0 of an enabled one
#define MENU_TEX_BALL_CURSOR_13_ACTIVE 0x122 // MENU_TEX_BALL_CURSOR_13 in its active form, drawn beside the selected memory card

void MenuParseNumberToDigits(u32 number);
s32 MenuResourceBuildScaledPolys(MenuResourceDirectory* pDir, u32 index, POLY_FT4* pPrims, s32 context, s32 x, s32 y, s32 scale);
extern s32 g_MenuCharacterLabelGlyphIds[];
extern s32 g_MenuNameTextureX[];
extern u8 g_MenuNameTextureY[];
extern u16 g_SystemPalette1;
extern u16 g_SystemPalette2;
void MenuInitializePolyFt4(POLY_FT4* pPoly);
void MenuSetPolyFT4Rect(POLY_FT4* pPoly, u_short x, u_short y, u_char u, u_char v, s32 width, s32 height);

// Character info window: the LV/HP/MP label glyphs and the small portrait, then
// the prim that holds them. isGear picks the glyph/UV row, the prim width and the
// palette source (the character's own parity or its gear's).
void MenuBuildCharacterLabelsAndPortrait(MenuCharacter* pCharacter, u_char characterIndex, u_char localIndex, s32 positionsX, s32 positionsY, u_char isGear) {
    POLY_FT4* pPoly;
    s32* pPositionsX = (s32*)positionsX;
    s32 i;
    u_short width;
    s32 textureX;

    pCharacter->descriptionStringsLength = 0;
    for (i = 0; i < MENU_LABEL_GLYPH_COUNT; i++) {
        if (g_MenuCharacterLabelGlyphIds[isGear * MENU_LABEL_GLYPH_COUNT + i] != MENU_LABEL_GLYPH_NONE) {
            pCharacter->descriptionStringsLength += MenuResourceBuildScaledPolys(
                g_Menu->resources, g_MenuCharacterLabelGlyphIds[isGear * MENU_LABEL_GLYPH_COUNT + i],
                &pCharacter->polysDescriptionStrings[pCharacter->descriptionStringsLength * 2],
                g_Menu->renderContext,
                pPositionsX[i],
                localIndex * 0x38 + ((s32*)positionsY)[i],
                0x1000);
        }
    }
    MenuResourceBuildScaledPolys(g_Menu->resources, localIndex + MENU_TEX_PORTRAIT_PARTY_MEMBER_1, pCharacter->polysPortraitSmall,
                  g_Menu->renderContext, pPositionsX[9], localIndex * 0x38 + ((s32*)positionsY)[9], 0x1000);
    MenuInitializePolyFt4(&pCharacter->polysName[g_Menu->renderContext]);
    pCharacter->polysName[g_Menu->renderContext].tpage = GetTPage(0, 0, 0x180, 0);
    if (isGear == 0) {
        pCharacter->polysName[g_Menu->renderContext].clut = characterIndex % 2 ? g_SystemPalette2 : g_SystemPalette1;
    } else {
        pCharacter->polysName[g_Menu->renderContext].clut =
            g_GameState.characters[characterIndex].gearId & 1 ? g_SystemPalette1 : g_SystemPalette2;
    }
    width = isGear * 24 + 0x48;
    textureX = g_MenuNameTextureX[isGear * 3 + localIndex];
    pPoly = &pCharacter->polysName[g_Menu->renderContext];
    MenuSetPolyFT4Rect(pPoly,
                           pPositionsX[16], ((s32*)positionsY)[16] + localIndex * 0x38,
                           (textureX << 2) & 0xFC,
                           g_MenuNameTextureY[(isGear * 3 + localIndex) * 4],
                           width, FONT_LETTER_HEIGHT);
}
void MenuBuildCharacterLevelDigits(MenuCharacter* pCharacter, u_char characterIndex, u_char localIndex, s32 positionsX, s32 positionsY) {
    s32* pPositionsY = (s32*)positionsY;
    s32 i;
    u_short width;
    s32 textureX;
    u_char digit;

    MenuParseNumberToDigits(g_GameState.characters[characterIndex].level);
    pCharacter->levelStringLength = 0;
    for (i = 0; i < MENU_LEVEL_DIGIT_COUNT; i++) {
        digit = g_Menu->digits[i + 6];
        if (digit != MENU_DIGIT_NONE) {
            pCharacter->levelStringLength += MenuResourceBuildScaledPolys(
                g_Menu->resources, digit,
                &pCharacter->polysLevelString[pCharacter->levelStringLength * 2],
                g_Menu->renderContext,
                i * MENU_DIGIT_SPACING + ((s32*)positionsX)[10],
                localIndex * 0x38 + pPositionsY[10],
                0x1000);
        }
    }
    MenuParseNumberToDigits(g_GameState.characters[characterIndex].unk63);
    pCharacter->unk63DigitsPrimCount = 0;
}

void MenuBuildCharacterHpMpDigits(MenuCharacter* pCharacter, u_char characterIndex, u_char localIndex, s32 positionsX, s32 positionsY, u_char isGear) {
    s32* pY = (s32*)positionsY;
    s32 glyphCount;
    s32 glyphBase;
    s32 i;
    s32 j;
    u_char digit;

    if (isGear == 0) {
        MenuParseNumberToDigits(g_GameState.characters[characterIndex].hp);
        glyphCount = 3;
        glyphBase = 6;
    } else {
        MenuParseNumberToDigits(g_GameState.gears[g_GameState.characters[characterIndex].gearId].hp);
        glyphCount = 5;
        glyphBase = 4;
    }
    pCharacter->hpStringLength = 0;
    for (i = 0; i < glyphCount; i++) {
        digit = g_Menu->digits[glyphBase + i];
        if (digit != MENU_DIGIT_NONE) {
            pCharacter->hpStringLength += MenuResourceBuildScaledPolys(g_Menu->resources, digit,
                &pCharacter->polysHpString[pCharacter->hpStringLength * 2], g_Menu->renderContext,
                i * MENU_DIGIT_SPACING + ((s32*)positionsX)[12], localIndex * 0x38 + pY[12], 0x1000);
        }
    }
    if (isGear == 0) {
        MenuParseNumberToDigits(g_GameState.characters[characterIndex].maxHp);
    } else {
        MenuParseNumberToDigits(g_GameState.gears[g_GameState.characters[characterIndex].gearId].maxHp);
    }
    pCharacter->maxHpStringLength = 0;
    for (i = 0, j = 0; i < glyphCount; i++) {
        digit = g_Menu->digits[glyphBase + i];
        if (digit != MENU_DIGIT_NONE) {
            pCharacter->maxHpStringLength += MenuResourceBuildScaledPolys(g_Menu->resources, digit,
                &pCharacter->polysMaxHpString[pCharacter->maxHpStringLength * 2], g_Menu->renderContext,
                j * MENU_DIGIT_SPACING + ((s32*)positionsX)[13], localIndex * 0x38 + pY[13], 0x1000);
            j++;
        }
    }
    if (isGear == 0) {
        MenuParseNumberToDigits(g_GameState.characters[characterIndex].mp);
        pCharacter->mpStringLength = 0;
        for (i = 0; i < 2; i++) {
            digit = g_Menu->digits[7 + i];
            if (digit != MENU_DIGIT_NONE) {
                pCharacter->mpStringLength += MenuResourceBuildScaledPolys(g_Menu->resources, digit,
                    &pCharacter->polysMpString[pCharacter->mpStringLength * 2], g_Menu->renderContext,
                    i * MENU_DIGIT_SPACING + ((s32*)positionsX)[14], localIndex * 0x38 + pY[14], 0x1000);
            }
        }
        MenuParseNumberToDigits(g_GameState.characters[characterIndex].maxMp);
        pCharacter->maxMpStringLength = 0;
        for (i = 0, j = 0; i < 2; i++) {
            digit = g_Menu->digits[7 + i];
            if (digit != MENU_DIGIT_NONE) {
                pCharacter->maxMpStringLength += MenuResourceBuildScaledPolys(g_Menu->resources, digit,
                    &pCharacter->polysMaxMpString[pCharacter->maxMpStringLength * 2], g_Menu->renderContext,
                    j * MENU_DIGIT_SPACING + ((s32*)positionsX)[15], localIndex * 0x38 + pY[15], 0x1000);
                j++;
            }
        }
    }
}

void MenuBuildCharacterPrims(MenuCharacter* pCharacter, u_char characterId, u_char partySlot, s32 positionsX, s32 positionsY, u_char isGear) {
    MenuBuildCharacterLabelsAndPortrait(pCharacter, characterId, partySlot, positionsX, positionsY, isGear);
    MenuBuildCharacterLevelDigits(pCharacter, characterId, partySlot, positionsX, positionsY);
    MenuBuildCharacterHpMpDigits(pCharacter, characterId, partySlot, positionsX, positionsY, isGear);
    pCharacter->shouldRender = 1;
    pCharacter->renderContext = g_Menu->renderContext;
}
void MenuRenderTransformedQuads(s32 count, SVECTOR* pVertices, POLY_FT4* pPolys, s32 renderContext) {
    s32 i;
    long interpolated;
    long flag;

    for (i = 0; i < count; i++) {
        RotTransPers4(&pVertices[4 * i], &pVertices[4 * i + 1], &pVertices[4 * i + 2],
                      &pVertices[4 * i + 3], (long*)&pPolys[2 * i + renderContext].x0,
                      (long*)&pPolys[2 * i + renderContext].x1, (long*)&pPolys[2 * i + renderContext].x2,
                      (long*)&pPolys[2 * i + renderContext].x3, &interpolated, &flag);
        AddPrim(&g_Menu->pGfxEnv->ot[4], &pPolys[2 * i + renderContext]);
    }
}
void MenuRenderString(int length, POLY_FT4* pPolys, int renderContext) {
    s32 i;

    for (i = 0; i < length; i++) {
        AddPrim(&g_Menu->pGfxEnv->ot[4], &pPolys[2 * i + renderContext]);
    }
}
void MenuAddPointerCursorPrims(void) {
    AddPrim(&g_Menu->pGfxEnv->ot[4],
            &g_Menu->pCursorPrims->drModes1[g_Menu->pCursorPrims->drawModeRenderContext]);
    if (g_Menu->pManager->shouldRenderPointerCursor) {
        AddPrim(&g_Menu->pGfxEnv->ot[4],
                &g_Menu->pCursorPrims->polysPointerCursor[g_Menu->pCursorPrims->cursorRenderContext]);
    }
}
void MenuRenderPointerCursors(void) {
    s32 i;

    if (g_Menu->pManager->shouldRenderCursors) {
        for (i = 0; i < MENU_MAX_NUM_CURSORS; i++) {
            if (g_Menu->pCursors->shouldRender[i]) {
                AddPrim(&g_Menu->pGfxEnv->ot[4],
                        &g_Menu->pCursors->polysCursor[2 * i + g_Menu->pCursors->renderContexts[i]]);
            }
        }
    }
}
// Gold window prim block (g_Menu->pGoldWindow), the same layout misc7's
// MenuSetGoldDigits builds: the nine digit quads, the 'G' glyph quad per render
// context, then the digit count the quads were packed from.
typedef struct {
    /* 0x000 */ POLY_FT4 digitPrims[18]; // Two per digit, one per render context
    /* 0x2D0 */ POLY_FT4 glyphPrims[2];  // One per render context
    /* 0x320 */ s32 digitPrimCount;
    /* 0x324 */ u_char renderContext;
} MenuGoldWindow; // Size: 0x328
void MenuAddGoldAndPlayTimePrims(void) {
    if (g_Menu->pManager->goldDigitsActive) {
        MenuRenderString(((MenuGoldWindow*)g_Menu->pGoldWindow)->digitPrimCount,
                         ((MenuGoldWindow*)g_Menu->pGoldWindow)->digitPrims,
                         ((MenuGoldWindow*)g_Menu->pGoldWindow)->renderContext);
        AddPrim(&g_Menu->pGfxEnv->ot[4],
                &((MenuGoldWindow*)g_Menu->pGoldWindow)->glyphPrims[((MenuGoldWindow*)g_Menu->pGoldWindow)->renderContext]);
    }
    if (g_Menu->pManager->playTimeDigitsActive) {
        MenuRenderString(7, g_Menu->pPlayTimeDigits->polys[0], g_Menu->pPlayTimeDigits->renderContext);
        MenuRenderString(4, g_Menu->pPlayTimeDigits->polys[7], g_Menu->pPlayTimeDigits->renderContext);
    }
}
void MenuAddCharacterWindowPrims(void) {
    s32 i;
    MenuCharacterWindow* pWindow;

    for (i = 0; i < MENU_CHARACTER_WINDOW_COUNT; i++) {
        pWindow = g_Menu->characterWindows[i];
        if (g_Menu->pManager->shouldRenderCharacterWindows[i]) {
            AddPrim(&g_Menu->pGfxEnv->ot[4], &pWindow->polysPortrait[pWindow->renderContext]);
            AddPrim(&g_Menu->pGfxEnv->ot[4],
                    &pWindow->polysName[pWindow->renderContext]);
            MenuRenderString(pWindow->iconsPrimCount, pWindow->polysIcons, pWindow->renderContext);
            MenuRenderString(pWindow->hpPrimCount, pWindow->polysHp, pWindow->renderContext);
            MenuRenderString(pWindow->maxHpPrimCount, pWindow->polysMaxHp, pWindow->renderContext);
            MenuRenderString(pWindow->mpPrimCount, pWindow->polysMp, pWindow->renderContext);
            MenuRenderString(pWindow->maxMpPrimCount, pWindow->polysMaxMp, pWindow->renderContext);
            MenuRenderString(pWindow->wideNumberPrimCount, pWindow->polysWideNumber, pWindow->renderContext);
            MenuRenderString(pWindow->levelPrimCount, pWindow->polysLevel, pWindow->renderContext);
        }
    }
}
void MenuAddGearWindowPrims(void) {
    if (g_Menu->pManager->shouldRenderGearWindow) {
        MenuRenderTransformedQuads(1, GEAR_PRIMS->portraitVerts, GEAR_PRIMS->portraitPrims, GEAR_PRIMS->renderContext);
        MenuRenderTransformedQuads(1, GEAR_PRIMS->nameVerts, GEAR_PRIMS->namePrims, GEAR_PRIMS->renderContext);
        MenuRenderTransformedQuads(GEAR_PRIMS->shoulderButtonPrimCount, GEAR_PRIMS->shoulderButtonVerts[0], GEAR_PRIMS->shoulderButtonPrims, GEAR_PRIMS->shoulderButtonRenderContext);
        MenuRenderTransformedQuads(GEAR_PRIMS->iconPrimCount, GEAR_PRIMS->iconVerts[0], GEAR_PRIMS->iconPrims, GEAR_PRIMS->renderContext);
        MenuRenderTransformedQuads(GEAR_PRIMS->hpPrimCount, GEAR_PRIMS->hpVerts[0], GEAR_PRIMS->hpPrims, GEAR_PRIMS->renderContext);
        MenuRenderTransformedQuads(GEAR_PRIMS->maxHpPrimCount, GEAR_PRIMS->maxHpVerts[0], GEAR_PRIMS->maxHpPrims, GEAR_PRIMS->renderContext);
        MenuRenderTransformedQuads(GEAR_PRIMS->mpPrimCount, GEAR_PRIMS->mpVerts[0], GEAR_PRIMS->mpPrims, GEAR_PRIMS->renderContext);
        MenuRenderTransformedQuads(GEAR_PRIMS->maxMpPrimCount, GEAR_PRIMS->maxMpVerts[0], GEAR_PRIMS->maxMpPrims, GEAR_PRIMS->renderContext);
        MenuRenderTransformedQuads(GEAR_PRIMS->levelPrimCount, GEAR_PRIMS->levelVerts[0], GEAR_PRIMS->levelPrims, GEAR_PRIMS->renderContext);
        MenuRenderTransformedQuads(GEAR_PRIMS->wideNumberPrimCount, GEAR_PRIMS->wideNumberVerts[0], GEAR_PRIMS->wideNumberPrims, GEAR_PRIMS->renderContext);
        MenuRenderTransformedQuads(GEAR_PRIMS->wideNumber3PrimCount, GEAR_PRIMS->wideNumber3Verts[0], GEAR_PRIMS->wideNumber3Prims, GEAR_PRIMS->renderContext);
        MenuRenderTransformedQuads(GEAR_PRIMS->digitPrimCount, GEAR_PRIMS->digitVerts[0], GEAR_PRIMS->digitPrims, GEAR_PRIMS->renderContext);
    }
}
void MenuAddStatBarPrims(void) {
    s32 i;
    long interpolated;
    long flag;

    for (i = 0; i < MENU_STAT_LABEL_ROW_COUNT; i++) {
        if (STAT_PRIMS->built[i]) {
            if (STAT_PRIMS->deltaDrawn) {
                RotTransPers4(&STAT_PRIMS->deltaBar[i][0], &STAT_PRIMS->deltaBar[i][1], &STAT_PRIMS->deltaBar[i][2], &STAT_PRIMS->deltaBar[i][3],
                              (long*)&STAT_PRIMS->deltaColors[i][STAT_PRIMS->deltaBarContext[i]].x0, (long*)&STAT_PRIMS->deltaColors[i][STAT_PRIMS->deltaBarContext[i]].x1,
                              (long*)&STAT_PRIMS->deltaColors[i][STAT_PRIMS->deltaBarContext[i]].x2, (long*)&STAT_PRIMS->deltaColors[i][STAT_PRIMS->deltaBarContext[i]].x3,
                              &interpolated, &flag);
                AddPrim(&g_Menu->pGfxEnv->ot[4], &STAT_PRIMS->deltaColors[i][STAT_PRIMS->deltaBarContext[i]]);
                MenuRenderTransformedQuads(STAT_PRIMS->deltaCount[i], STAT_PRIMS->deltaVerts[i][0], STAT_PRIMS->deltaPrims[i],
                                           STAT_PRIMS->deltaContext[i]);
            }
            RotTransPers4(&STAT_PRIMS->valueBar[i][0], &STAT_PRIMS->valueBar[i][1], &STAT_PRIMS->valueBar[i][2], &STAT_PRIMS->valueBar[i][3],
                          (long*)&STAT_PRIMS->valueColors[i][STAT_PRIMS->valueBarContext[i]].x0, (long*)&STAT_PRIMS->valueColors[i][STAT_PRIMS->valueBarContext[i]].x1,
                          (long*)&STAT_PRIMS->valueColors[i][STAT_PRIMS->valueBarContext[i]].x2, (long*)&STAT_PRIMS->valueColors[i][STAT_PRIMS->valueBarContext[i]].x3,
                          &interpolated, &flag);
            AddPrim(&g_Menu->pGfxEnv->ot[4], &STAT_PRIMS->valueColors[i][STAT_PRIMS->valueBarContext[i]]);
            MenuRenderTransformedQuads(STAT_PRIMS->valueCount[i], STAT_PRIMS->valueVerts[i][0], STAT_PRIMS->valuePrims[i],
                                       STAT_PRIMS->valueContext[i]);
        }
    }
}

void MenuAddStatTablePrims(void) {
    if (g_Menu->pManager->shouldRenderStatTable) {
        MenuRenderTransformedQuads(STAT_PRIMS->labelPrimCount, STAT_PRIMS->labelVerts[0], STAT_PRIMS->labelPrims, STAT_PRIMS->labelContext);
        MenuAddStatBarPrims();
    }
}
// Equipment panel block (g_Menu->pEquipmentPanel, 0x2AC bytes, allocated in misc10):
// five rows of a quad prim per render context plus its four source vertices, then one
// visibility flag per row.
typedef struct {
    /* 0x00 */ POLY_FT4 prims[2]; // One per render context
    /* 0x50 */ SVECTOR verts[4];
    /* 0x70 */ RECT vramDest; // rows are MenuStrings (misc8 declares them as such)
    /* 0x78 */ void* pVramBuffer;
    /* 0x7C */ u8 palette;
    /* 0x7D */ u8 renderContext;
    /* 0x7E */ u8 width;
    /* 0x7F */ u8 hasVertices;
} MenuEquipmentPanelRow; // Size: 0x80
typedef struct {
    /* 0x000 */ MenuEquipmentPanelRow rows[MENU_EQUIPMENT_PANEL_ROW_COUNT];
    /* 0x280 */ u16 statValues[9];
    /* 0x292 */ u8 pad292[0x2];
    /* 0x294 */ u8 shouldRenderRows[MENU_EQUIPMENT_PANEL_ROW_COUNT];
    /* 0x299 */ u_char renderContext;
    /* 0x29A */ u8 pad29A[0x2];
    /* 0x29C */ u8 weaponIds[MENU_EQUIPMENT_PANEL_ROW_COUNT];
    /* 0x2A1 */ u8 extraWeaponIds[MENU_EQUIPMENT_PANEL_ROW_COUNT];
    /* 0x2A6 */ u8 accessoryIds[MENU_EQUIPMENT_PANEL_ROW_COUNT];
    /* 0x2AB */ u8 pad2AB;
} MenuEquipmentPanel; // Size: 0x2AC

#define EQUIPMENT_PANEL ((MenuEquipmentPanel*)g_Menu->pEquipmentPanel)

void MenuAddEquipmentPanelPrims(void) {
    s32 i;

    if (g_Menu->pManager->shouldRenderPanel[1]) {
        for (i = 0; i < MENU_EQUIPMENT_PANEL_ROW_COUNT; i++) {
            if (EQUIPMENT_PANEL->shouldRenderRows[i]) {
                MenuRenderTransformedQuads(1, EQUIPMENT_PANEL->rows[i].verts, EQUIPMENT_PANEL->rows[i].prims,
                                           EQUIPMENT_PANEL->renderContext);
            }
        }
    }
}
// The selection menu's own prims.  Every cursor and text quad is re-tinted (0x20
// dimmed while the option is disabled, 0x80 normal) the frame the disabled state
// changes, then both prim runs go into the ordering table.  Each store re-reads
// g_Menu->pSelectionMenu: the prim block is reached through two global loads and
// every store invalidates them.
void MenuAddSelectionMenuPrims(void) {
    if (!g_Menu->pManager->shouldRenderSelectionMenu) {
        return;
    }
    if (g_Menu->pSelectionMenu->isDisabled != g_Menu->pSelectionMenu->isDisabledRendered) {
        s32 i;

        if (g_Menu->pSelectionMenu->isDisabled) {
            for (i = 0; i < g_Menu->pSelectionMenu->numTexts; i++) {
                SetSemiTrans(&g_Menu->pSelectionMenu->polysTexts[i * 2 + g_Menu->pSelectionMenu->textsRenderCtx], 1);
                SetShadeTex(&g_Menu->pSelectionMenu->polysTexts[i * 2 + g_Menu->pSelectionMenu->textsRenderCtx], 0);
                g_Menu->pSelectionMenu->polysTexts[i * 2 + g_Menu->pSelectionMenu->textsRenderCtx].tpage |= 0x20;
                setRGB0(&g_Menu->pSelectionMenu->polysTexts[i * 2 + g_Menu->pSelectionMenu->textsRenderCtx], MENU_SELECTION_TINT_DISABLED, MENU_SELECTION_TINT_DISABLED, MENU_SELECTION_TINT_DISABLED);
            }
            for (i = 0; i < g_Menu->pSelectionMenu->numCursors; i++) {
                SetSemiTrans(&g_Menu->pSelectionMenu->polysCursors[i * 2 + g_Menu->pSelectionMenu->cursorsRenderCtx], 1);
                SetShadeTex(&g_Menu->pSelectionMenu->polysCursors[i * 2 + g_Menu->pSelectionMenu->cursorsRenderCtx], 0);
                g_Menu->pSelectionMenu->polysCursors[i * 2 + g_Menu->pSelectionMenu->cursorsRenderCtx].tpage |= 0x20;
                setRGB0(&g_Menu->pSelectionMenu->polysCursors[i * 2 + g_Menu->pSelectionMenu->cursorsRenderCtx], MENU_SELECTION_TINT_DISABLED, MENU_SELECTION_TINT_DISABLED, MENU_SELECTION_TINT_DISABLED);
            }
        } else {
            for (i = 0; i < g_Menu->pSelectionMenu->numTexts; i++) {
                SetSemiTrans(&g_Menu->pSelectionMenu->polysTexts[i * 2 + g_Menu->pSelectionMenu->textsRenderCtx], 0);
                SetShadeTex(&g_Menu->pSelectionMenu->polysTexts[i * 2 + g_Menu->pSelectionMenu->textsRenderCtx], 0);
                g_Menu->pSelectionMenu->polysTexts[i * 2 + g_Menu->pSelectionMenu->textsRenderCtx].tpage |= 0x20;
                setRGB0(&g_Menu->pSelectionMenu->polysTexts[i * 2 + g_Menu->pSelectionMenu->textsRenderCtx], MENU_SELECTION_TINT_NORMAL, MENU_SELECTION_TINT_NORMAL, MENU_SELECTION_TINT_NORMAL);
            }
            for (i = 0; i < g_Menu->pSelectionMenu->numCursors; i++) {
                SetSemiTrans(&g_Menu->pSelectionMenu->polysCursors[i * 2 + g_Menu->pSelectionMenu->cursorsRenderCtx], 0);
                SetShadeTex(&g_Menu->pSelectionMenu->polysCursors[i * 2 + g_Menu->pSelectionMenu->cursorsRenderCtx], 0);
                g_Menu->pSelectionMenu->polysCursors[i * 2 + g_Menu->pSelectionMenu->cursorsRenderCtx].tpage |= 0x20;
                setRGB0(&g_Menu->pSelectionMenu->polysCursors[i * 2 + g_Menu->pSelectionMenu->cursorsRenderCtx], MENU_SELECTION_TINT_NORMAL, MENU_SELECTION_TINT_NORMAL, MENU_SELECTION_TINT_NORMAL);
            }
        }
        g_Menu->pSelectionMenu->isDisabledRendered = g_Menu->pSelectionMenu->isDisabled;
    }
    MenuRenderString(g_Menu->pSelectionMenu->numTexts, g_Menu->pSelectionMenu->polysTexts,
                     g_Menu->pSelectionMenu->textsRenderCtx);
    MenuRenderString(g_Menu->pSelectionMenu->numCursors, g_Menu->pSelectionMenu->polysCursors,
                     g_Menu->pSelectionMenu->cursorsRenderCtx);
}
void MenuAddSubMenuPrims(void) {
    if (g_Menu->pManager->shouldRenderSubmenuStrings) {
        MenuRenderString(g_Menu->pSubmenuPrims->polys500PrimCount, g_Menu->pSubmenuPrims->polys500, g_Menu->pSubmenuPrims->polys500RenderCtx);
        MenuRenderString(g_Menu->pSubmenuPrims->polys0PrimCount, g_Menu->pSubmenuPrims->polys0, g_Menu->pSubmenuPrims->polys0RenderCtx);
    }
}
void MenuAddCardSlotCellPrims(void) {
    s32 i;
    u8 character;
    MenuCellPrimBlock* pBlock;
    long interpolated;
    long flag;

    if (g_Menu->cardSlotState != MENU_CARD_SLOT_STATE_READY) {
        return;
    }
    character = g_Menu->pCardData->slotRecordIndexes[g_MenuCardSlotOrder[g_Menu->pCardData->selectedSlot]];
    for (i = 0; i < MENU_CARD_COUNT * MENU_CARD_RECORD_COUNT; i++) {
        u8 valid = 1;
        if (character != g_Menu->pCardData->slotRecordIndexes[i]) {
            continue;
        }
        if (character == MENU_SLOT_NONE) {
            valid = i == g_MenuCardSlotOrder[g_Menu->pCardData->selectedSlot];
        }
        if (!valid) {
            continue;
        }
        pBlock = g_Menu->pCellPrimBlocks[i];
        setRGB0(&pBlock->shades[g_Menu->renderContext],
                g_Menu->characterCellShade, g_Menu->characterCellShade, g_Menu->characterCellShade);
        RotTransPers4(&pBlock->quadVerts[0], &pBlock->quadVerts[1], &pBlock->quadVerts[2], &pBlock->quadVerts[3],
                      (long*)&pBlock->shades[g_Menu->renderContext].x0, (long*)&pBlock->shades[g_Menu->renderContext].x1,
                      (long*)&pBlock->shades[g_Menu->renderContext].x2, (long*)&pBlock->shades[g_Menu->renderContext].x3,
                      &interpolated, &flag);
        AddPrim(&g_Menu->pGfxEnv->ot[4], &pBlock->shades[g_Menu->renderContext]);
        AddPrim(&g_Menu->pGfxEnv->ot[4], &pBlock->drawModes[g_Menu->renderContext]);
    }
}

// Fills the cell glyph quads of the cells [start, end): one prim per chunk of the
// record, reduced against the chunk's own vertex ring.  Retail re-reads the chunk
// count and the colour table per iteration and emits `j++` ahead of the count load,
// so the counter is bumped at the end of the body, not in the for clause.
void MenuBuildCellGlyphQuads(s32 start, s32 primIndex, s32 end) {
    s32 i;
    s32 j;
    s32 last = end;
    s32 prim;
    MenuCellPrimBlock* pBlock;
    u16 clut;

    i = start;
    prim = primIndex;
    for (; i < last; i++) {
        if (g_Menu->pCardData->records[i].hasIcon) {
            for (j = 0; j < g_Menu->pCardData->chunks[i].blockCount; ) {
                pBlock = g_Menu->pCellPrimBlocks[prim];
                setUV4(&pBlock->quads[g_Menu->renderContext],
                       i * 16, g_Menu->pCardData->records[i].iconFrameV[g_Menu->characterCellFrame * 4], i * 16 + 16, g_Menu->pCardData->records[i].iconFrameV[g_Menu->characterCellFrame * 4],
                       i * 16, g_Menu->pCardData->records[i].iconFrameV[g_Menu->characterCellFrame * 4] + 16, i * 16 + 16, g_Menu->pCardData->records[i].iconFrameV[g_Menu->characterCellFrame * 4] + 16);
                clut = GetClut(i * 16, i / 16 + 0x1C1);
                pBlock->quads[g_Menu->renderContext].clut = clut;
                MenuRenderTransformedQuads(1, pBlock->quadVerts, pBlock->quads, g_Menu->renderContext);
                j++;
                prim++;
            }
        }
    }
}

// Cursor and glyph prim block of one memory card, in MenuCardData's anonymous blob at 0x4D94
// (one block per card): a cursor prim per render context, then the card's slot number's
// glyph prims, each glyph also a context pair.
typedef struct {
    /* 0x00 */ POLY_FT4 cursors[2]; // Cursor prim, one per render context
    /* 0x50 */ POLY_FT4 glyphs[4]; // Glyph j's prim for context c at 2 * j + c
} MenuCardPrimBlock; // Size: 0xF0

void MenuRenderCardSlotPrims(void) {
    MenuCardData* pData;
    u_char useAlt;
    u8 rendered[MENU_CARD_COUNT];
    // retail's frame is 0x58 with its save block at 0x30: 8 bytes of its local area at
    // 0x22..0x2F are never touched, which only an unused local reproduces.
    u8 unusedFrame[8];
    s32 x0;
    s32 x1;
    s32 y;
    s32 scale;
    s32 base;
    s32 count;
    s32 slotOffset;
    s32 i;
    s32 j;

    rendered[1] = 0;
    rendered[0] = 0;
    if (g_Menu->cardSlotState) {
        i = 0;
        y = 0x36;
        scale = 0x1000;
        base = 0x4D94;
        x1 = 0x1B;
        x0 = 0x1E;
        for (; i < MENU_CARD_COUNT; i++) {
            pData = g_Menu->pCardData;
            if (pData->cardStatus[i] && g_Menu->pManager->isPanelActive[5]) {
                useAlt = 1;
                if (g_Menu->pManager->shouldRenderCursors && i == g_MenuCardSlotOrder[pData->selectedSlot] / MENU_CARD_RECORD_COUNT) {
                    useAlt = 0;
                }
                if (useAlt) {
                    MenuResourceBuildScaledPolys(g_Menu->resources, MENU_TEX_BALL_CURSOR_13, ((MenuCardPrimBlock*)((u8*)g_Menu->pCardData + base))->cursors,
                                  g_Menu->renderContext, x0, y, scale);
                } else {
                    MenuResourceBuildScaledPolys(g_Menu->resources, MENU_TEX_BALL_CURSOR_13_ACTIVE, ((MenuCardPrimBlock*)((u8*)g_Menu->pCardData + base))->cursors,
                                  g_Menu->renderContext, x0, y, scale);
                }
                count = MenuResourceBuildScaledPolys(g_Menu->resources, i + 0x162,
                                      ((MenuCardPrimBlock*)((u8*)g_Menu->pCardData + base))->glyphs,
                                      g_Menu->renderContext, x1, y, scale);
                rendered[i] = 1;
            }
            // rendered[i] is set only by the branch above, which is what defines count.
            if (rendered[i]) {
                j = 0;
                if (count > 0) {
                    slotOffset = base;
                    do {
                        AddPrim(&g_Menu->pGfxEnv->ot[4],
                                &((MenuCardPrimBlock*)((u8*)g_Menu->pCardData + slotOffset))->glyphs[2 * j + g_Menu->renderContext]);
                    } while (++j < count);
                }
                AddPrim(&g_Menu->pGfxEnv->ot[4],
                        &((MenuCardPrimBlock*)((u8*)g_Menu->pCardData + base))->cursors[g_Menu->renderContext]);
            }
            base += sizeof(MenuCardPrimBlock);
            x1 += 0x90;
            x0 += 0x90;
        }
    }
}

void MenuDrawCardSlotCellLines(void) {
    MenuCellPrimBlock* pBlock;
    long interpolated;
    long flag;
    u8 character;
    u8 valid;
    s32 i;

    if (g_Menu->cardSlotState == 0) {
        return;
    }
    character = g_Menu->pCardData->slotRecordIndexes[g_MenuCardSlotOrder[g_Menu->pCardData->selectedSlot]];
    for (i = 0; i < MENU_CARD_COUNT * MENU_CARD_RECORD_COUNT; i++) {
        pBlock = g_Menu->pCellPrimBlocks[i];
        if (!g_Menu->pCardData->cardStatus[i / MENU_CARD_RECORD_COUNT]) {
            continue;
        }
        if (i / MENU_CARD_RECORD_COUNT * MENU_CARD_RECORD_COUNT == i - 15) {
            continue;
        }
        valid = 0;
        if (character == g_Menu->pCardData->slotRecordIndexes[i] && g_Menu->cardSlotState == MENU_CARD_SLOT_STATE_READY) {
            valid = 1;
            if (character == MENU_SLOT_NONE) {
                valid = i == g_MenuCardSlotOrder[g_Menu->pCardData->selectedSlot];
            }
        }
        if (valid) {
            setRGB0(&pBlock->lines[0][g_Menu->renderContext], 0xFF, 0, 0);
            setRGB0(&pBlock->lines[1][g_Menu->renderContext], 0xFF, 0, 0);
        } else {
            setRGB0(&pBlock->lines[0][g_Menu->renderContext], 0, 0xFF, 0);
            setRGB0(&pBlock->lines[1][g_Menu->renderContext], 0, 0xFF, 0);
        }
        RotTransPers3(&pBlock->lineVerts[0][0], &pBlock->lineVerts[0][1], &pBlock->lineVerts[0][3],
                      (long*)&pBlock->lines[0][g_Menu->renderContext].x0,
                      (long*)&pBlock->lines[0][g_Menu->renderContext].x1,
                      (long*)&pBlock->lines[0][g_Menu->renderContext].x2, &interpolated, &flag);
        AddPrim(&g_Menu->pGfxEnv->ot[4], &pBlock->lines[0][g_Menu->renderContext]);
        RotTransPers3(&pBlock->lineVerts[1][0], &pBlock->lineVerts[1][2], &pBlock->lineVerts[1][3],
                      (long*)&pBlock->lines[1][g_Menu->renderContext].x0,
                      (long*)&pBlock->lines[1][g_Menu->renderContext].x1,
                      (long*)&pBlock->lines[1][g_Menu->renderContext].x2, &interpolated, &flag);
        AddPrim(&g_Menu->pGfxEnv->ot[4], &pBlock->lines[1][g_Menu->renderContext]);
    }
}
// Memory card progress bar (g_Menu->pCardProgressBar), allocated in MenuSetCardProgressBarState:
// the bar quad MenuRenderCardProgressBar draws, one per render context, its two captions and
// the fill that drives the quad's width.
typedef struct {
    /* 0x000 */ POLY_F4 quads[2];          // The bar quad, one per render context
    /* 0x030 */ POLY_FT4 captionGlyphs[12][2];  // A twelve glyph string, one prim per render context
    /* 0x3F0 */ POLY_FT4 blinkingGlyphs[2][2];    // A two glyph string
    /* 0x490 */ u8 pad490[0x320];
    /* 0x7B0 */ s32 fillWidth;               // Grows by fillStep per frame while filling, wraps past 0x100
    /* 0x7B4 */ s32 fillStep;
    /* 0x7B8 */ u_char renderContext;       // Picks this frame's prim out of every pair above
    /* 0x7B9 */ u8 pad7B9[7];
} MenuCardProgressBar; // Size: 0x7C0
void MenuRenderCardProgressBar(void) {
    s32 value;

    if (g_Menu->pManager->cardProgressBarState == 0) {
        return;
    }
    setXY4(&((MenuCardProgressBar*)g_Menu->pCardProgressBar)->quads[((MenuCardProgressBar*)g_Menu->pCardProgressBar)->renderContext],
           0x20, 0x61, ((MenuCardProgressBar*)g_Menu->pCardProgressBar)->fillWidth + 0x20, 0x61,
           0x20, 0x68, ((MenuCardProgressBar*)g_Menu->pCardProgressBar)->fillWidth + 0x20, 0x68);
    if (g_Menu->idleFrameCount % 6 >= 4 || g_Menu->pManager->cardProgressBarState == 2) {
        MenuRenderString(2, ((MenuCardProgressBar*)g_Menu->pCardProgressBar)->blinkingGlyphs[0],
                         ((MenuCardProgressBar*)g_Menu->pCardProgressBar)->renderContext);
    }
    MenuRenderString(12, ((MenuCardProgressBar*)g_Menu->pCardProgressBar)->captionGlyphs[0],
                     ((MenuCardProgressBar*)g_Menu->pCardProgressBar)->renderContext);
    AddPrim(&g_Menu->pGfxEnv->ot[4],
            &((MenuCardProgressBar*)g_Menu->pCardProgressBar)->quads[((MenuCardProgressBar*)g_Menu->pCardProgressBar)->renderContext]);
    if (g_Menu->pManager->cardProgressBarState == 1) {
        value = ((MenuCardProgressBar*)g_Menu->pCardProgressBar)->fillWidth + ((MenuCardProgressBar*)g_Menu->pCardProgressBar)->fillStep;
        ((MenuCardProgressBar*)g_Menu->pCardProgressBar)->fillWidth = value;
        if (value >= 0x101) {
            ((MenuCardProgressBar*)g_Menu->pCardProgressBar)->fillWidth = 0;
        }
    }
}
void MenuAddCardScreenPrims(void) {
    MenuAddCardSlotCellPrims();
    MenuBuildCellGlyphQuads(0, 0, MENU_CARD_RECORD_COUNT);
    MenuBuildCellGlyphQuads(MENU_CARD_RECORD_COUNT, MENU_CARD_RECORD_COUNT, MENU_CARD_COUNT * MENU_CARD_RECORD_COUNT);
    MenuDrawCardSlotCellLines();
    MenuRenderCardSlotPrims();
    MenuRenderCardProgressBar();
    if (++g_Menu->characterCellTimer == MENU_CHARACTER_CELL_TIMER_FRAMES) {
        g_Menu->characterCellTimer = 0;
        if (++g_Menu->characterCellFrame == MENU_CHARACTER_CELL_FRAME_COUNT) {
            g_Menu->characterCellFrame = 0;
        }
    }
    if (!g_Menu->characterCellShadeReversing) {
        g_Menu->characterCellShade += 4;
        if (g_Menu->characterCellShade >= 0x81) {
            g_Menu->characterCellShadeReversing = 1;
            g_Menu->characterCellShade = 0x7C;
        }
    } else {
        g_Menu->characterCellShade -= 4;
        if (g_Menu->characterCellShade < 0) {
            g_Menu->characterCellShadeReversing = 0;
            g_Menu->characterCellShade = 4;
        }
    }
}
// Draws the preview of the selected card save: without party slot prims the menu glyph cells
// and the selected character's portrait quad, with one the per-slot portrait, label and
// stat strings plus the slot highlight, then the dim quad behind them.  Runs while
// savePreviewBuilt is set.
void MenuAddSavePreviewPrims(void) {
    s32 i;

    if (!g_Menu->pManager->savePreviewBuilt) {
        return;
    }
    if (g_Menu->pPrimBuffer->slotPrimsBuilt == 0) {
        MenuRenderString(MENU_GLYPH_CELL_COUNT, g_Menu->pPrimBuffer->glyphQuads,
                         g_Menu->renderContext);
        setUV4(&g_Menu->pPrimBuffer->slotHighlightQuads[g_Menu->renderContext],
               g_Menu->pCardData->slotRecordIndexes[g_MenuCardSlotOrder[g_Menu->pCardData->selectedSlot]] * 16, g_Menu->pCardData->records[g_Menu->pCardData->slotRecordIndexes[g_MenuCardSlotOrder[g_Menu->pCardData->selectedSlot]]].iconFrameV[g_Menu->characterCellFrame * 4], g_Menu->pCardData->slotRecordIndexes[g_MenuCardSlotOrder[g_Menu->pCardData->selectedSlot]] * 16 + 0xF, g_Menu->pCardData->records[g_Menu->pCardData->slotRecordIndexes[g_MenuCardSlotOrder[g_Menu->pCardData->selectedSlot]]].iconFrameV[g_Menu->characterCellFrame * 4],
               g_Menu->pCardData->slotRecordIndexes[g_MenuCardSlotOrder[g_Menu->pCardData->selectedSlot]] * 16, g_Menu->pCardData->records[g_Menu->pCardData->slotRecordIndexes[g_MenuCardSlotOrder[g_Menu->pCardData->selectedSlot]]].iconFrameV[g_Menu->characterCellFrame * 4] + 0xF, g_Menu->pCardData->slotRecordIndexes[g_MenuCardSlotOrder[g_Menu->pCardData->selectedSlot]] * 16 + 0xF, g_Menu->pCardData->records[g_Menu->pCardData->slotRecordIndexes[g_MenuCardSlotOrder[g_Menu->pCardData->selectedSlot]]].iconFrameV[g_Menu->characterCellFrame * 4] + 0xF);
        g_Menu->pPrimBuffer->slotHighlightQuads[g_Menu->renderContext].clut =
            GetClut(g_Menu->pCardData->slotRecordIndexes[g_MenuCardSlotOrder[g_Menu->pCardData->selectedSlot]] * 16,
                    g_Menu->pCardData->slotRecordIndexes[g_MenuCardSlotOrder[g_Menu->pCardData->selectedSlot]] / 16 + 0x1C1);
        AddPrim(&g_Menu->pGfxEnv->ot[4],
                &g_Menu->pPrimBuffer->slotHighlightQuads[g_Menu->renderContext]);
    } else {
        for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
            if (g_Menu->pPrimBuffer->slots[i].enabled) {
                MenuRenderString(g_Menu->pPrimBuffer->slots[i].labelGlyphCount,
                                 g_Menu->pPrimBuffer->slots[i].labelGlyphs[0],
                                 g_Menu->pPrimBuffer->slots[i].labelRenderContext);
                MenuRenderString(g_Menu->pPrimBuffer->slots[i].statCount0,
                                 g_Menu->pPrimBuffer->slots[i].statGlyphs0[0],
                                 g_Menu->pPrimBuffer->slots[i].renderContext);
                MenuRenderString(g_Menu->pPrimBuffer->slots[i].statCount1,
                                 g_Menu->pPrimBuffer->slots[i].statGlyphs1[0],
                                 g_Menu->pPrimBuffer->slots[i].renderContext);
                MenuRenderString(g_Menu->pPrimBuffer->slots[i].statCount2,
                                 g_Menu->pPrimBuffer->slots[i].statGlyphs2[0],
                                 g_Menu->pPrimBuffer->slots[i].renderContext);
                MenuRenderString(g_Menu->pPrimBuffer->slots[i].statCount3,
                                 g_Menu->pPrimBuffer->slots[i].statGlyphs3[0],
                                 g_Menu->pPrimBuffer->slots[i].renderContext);
                MenuRenderString(g_Menu->pPrimBuffer->slots[i].statCount4,
                                 g_Menu->pPrimBuffer->slots[i].statGlyphs4[0],
                                 g_Menu->pPrimBuffer->slots[i].renderContext);
                MenuRenderString(g_Menu->pPrimBuffer->slots[i].statCount5,
                                 g_Menu->pPrimBuffer->slots[i].statGlyphs5[0],
                                 g_Menu->pPrimBuffer->slots[i].renderContext);
                AddPrim(&g_Menu->pGfxEnv->ot[4],
                        &g_Menu->pPrimBuffer->slots[i].portrait[
                            g_Menu->pPrimBuffer->slots[0].renderContext]);
                AddPrim(&g_Menu->pGfxEnv->ot[4],
                        &g_Menu->pPrimBuffer->slots[i].highlight[
                            g_Menu->pPrimBuffer->slots[i].highlightRenderContext]);
            }
        }
        MenuRenderString(MENU_PLAY_TIME_GLYPH_COUNT, g_Menu->pPrimBuffer->playTimeGlyphs[0],
                         g_Menu->pPrimBuffer->slots[0].renderContext);
        MenuRenderString(4, g_Menu->pPrimBuffer->saveNumberPrims[0],
                         g_Menu->pPrimBuffer->slots[0].renderContext);
        MenuRenderString(MENU_ICON_COUNT, g_Menu->pPrimBuffer->iconQuads,
                         g_Menu->pPrimBuffer->slots[0].renderContext);
    }
    AddPrim(&g_Menu->pGfxEnv->ot[4],
            &g_Menu->pPrimBuffer->slotHighlightShades[g_Menu->renderContext]);
}
void MenuRenderQuad(SVECTOR* pVertices, POLY_FT4* pPolys, s32 polyIndex, s32 otIndex) {
    long interpolated;
    long flag;

    RotTransPers4(&pVertices[0], &pVertices[1], &pVertices[2], &pVertices[3],
                  (long*)&pPolys[polyIndex].x0, (long*)&pPolys[polyIndex].x1,
                  (long*)&pPolys[polyIndex].x2, (long*)&pPolys[polyIndex].x3,
                  &interpolated, &flag);
    AddPrim(&g_Menu->pGfxEnv->ot[otIndex], &pPolys[polyIndex]);
}
