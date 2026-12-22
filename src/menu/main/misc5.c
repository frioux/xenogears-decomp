#include "common.h"

#include "system/menu.h"

extern void MenuRenderTransformedQuads(s32 count, SVECTOR* pVertices, POLY_FT4* pPolys, u_char renderContext);
extern void MenuAddCharacterPrims(MenuCharacter* pCharacter, s32 flag);
extern void MenuRenderString(u_char length, void* pPolys, u_char renderContext);
extern void MenuRenderQuad(SVECTOR* pVertices, POLY_FT4* pPolys, s32 polyIndex, s32 otIndex);
extern void MenuRenderWindow(s32 menuIndex, u_char hasScrollBar);

extern void MenuAddSubMenuPrims(void);
extern void MenuAddCellGridPrims(void);
extern void MenuAddCharacterSlotPrims(void);
extern void MenuRenderWindows(void);
extern void MenuAddTitleStringPrims(void);
extern void MenuDelayLoop8(void);
extern void MenuAddSubMenuStringPrims(void);
extern void MenuDelayLoop6(void);
extern void MenuAddItemRowStringPrims(void);
extern void MenuAddCharacterRowStringPrims(void);
extern void MenuAddCommandHeadingPrim(void);
extern void MenuAddModalStringPrims(void);
extern void MenuAddGearChoicePrims(void);
extern void MenuAddSoundModePrims(void);
extern void MenuAddSpriteGroupPrims(void);
extern void MenuRenderSelectionCursor(void);
extern void MenuRenderPointerCursors(void);
extern void MenuAddSelectionMenuPrims(void);
extern void MenuUpdateWindowAnimations(void);
extern void MenuAddCharacterWindowPrims(void);
extern void MenuAddGearWindowPrims(void);
extern void MenuAddStatTablePrims(void);
extern void MenuAddEquipmentPanelPrims(void);
extern void MenuAddGoldAndPlayTimePrims(void);
extern void MenuAddItemPanelPrims(void);
extern void MenuAddAbilityPanelPrims(void);
extern void MenuAddEquipListPrims(void);
extern void MenuAddCommandPanelPrims(void);

void MenuRenderWindow(s32 menuIndex, u_char hasScrollBar) {
    MenuWindow* pWindow;
    s32 i;
    long interpolated;
    long flag;

    pWindow = g_Menu->windows[menuIndex];
    for (i = 0; i < 4; i++) {
        MenuRenderQuad(&pWindow->vertsWindowBorderCorners[i * 4], &pWindow->polysWindowBorderCorners[i * 2],
                      pWindow->renderContext, pWindow->zIndex);
    }
    if (hasScrollBar & 0xFF) {
        for (i = 0; i < 2; i++) {
            MenuRenderQuad(&pWindow->vertsScrollBarEnds[i * 4], &pWindow->polysScrollBarEnds[i * 2],
                          pWindow->renderContext, pWindow->zIndex);
        }
        MenuRenderQuad(&pWindow->vertsScrollBarEmpty[0], &pWindow->polysScrollBarEmpty[0], pWindow->renderContext,
                      pWindow->zIndex);
    }
    MenuRenderQuad(&pWindow->vertsWindowBorderTop1[0], &pWindow->polysWindowBorderTop[0], pWindow->renderContext,
                  pWindow->zIndex);
    MenuRenderQuad(&pWindow->vertsWindowBorderTop2[0], &pWindow->polysWindowBorderTop[2], pWindow->renderContext,
                  pWindow->zIndex);
    MenuRenderQuad(&pWindow->vertsWindowBorderBottom1[0], &pWindow->polysWindowBorderBottom[0],
                  pWindow->renderContext, pWindow->zIndex);
    MenuRenderQuad(&pWindow->vertsWindowBorderBottom2[0], &pWindow->polysWindowBorderBottom[2],
                  pWindow->renderContext, pWindow->zIndex);
    MenuRenderQuad(&pWindow->vertsWindowBorderLeft1[0], &pWindow->polysWindowBorderLeft[0], pWindow->renderContext,
                  pWindow->zIndex);
    MenuRenderQuad(&pWindow->vertsWindowBorderLeft2[0], &pWindow->polysWindowBorderLeft[2], pWindow->renderContext,
                  pWindow->zIndex);
    MenuRenderQuad(&pWindow->vertsWindowBorderRight1[0], &pWindow->polysWindowBorderRight[0],
                  pWindow->renderContext, pWindow->zIndex);
    MenuRenderQuad(&pWindow->vertsWindowBorderRight2[0], &pWindow->polysWindowBorderRight[2],
                  pWindow->renderContext, pWindow->zIndex);
    RotTransPers4(&pWindow->vertsBackground[0], &pWindow->vertsBackground[1], &pWindow->vertsBackground[2],
                  &pWindow->vertsBackground[3], (long*)&pWindow->polysBackground[pWindow->renderContext].x0,
                  (long*)&pWindow->polysBackground[pWindow->renderContext].x1,
                  (long*)&pWindow->polysBackground[pWindow->renderContext].x2,
                  (long*)&pWindow->polysBackground[pWindow->renderContext].x3, &interpolated, &flag);
    AddPrim(&g_Menu->pGfxEnv->ot[pWindow->zIndex], &pWindow->polysBackground[pWindow->renderContext]);
    AddPrim(&g_Menu->pGfxEnv->ot[pWindow->zIndex], &pWindow->drawModes[pWindow->renderContext]);
}

void MenuRenderWindows(void) {
    s32 i;
    SVECTOR rot;
    VECTOR trans;
    MATRIX m;
    long unk48[2]; // unused: the original frame keeps 8 bytes after the matrix

    for (i = 0; i < 7; i++) {
        if (g_Menu->pManager->shouldRenderWindow[i]) {
            if (g_Menu->windows[i]->useDefaultMatrix == 0) {
                PushMatrix();
                rot.vx = rot.vy = rot.vz = 0;
                trans.vx = trans.vy = 0;
                trans.vz = 0x200;
                RotMatrix(&rot, &m);
                TransMatrix(&m, &trans);
                SetRotMatrix(&m);
                SetTransMatrix(&m);
                MenuRenderWindow(i, g_Menu->windows[i]->hasScrollBar);
                PopMatrix();
            } else {
                MenuRenderWindow(i, g_Menu->windows[i]->hasScrollBar);
            }
        }
    }
}

void MenuAddTitleStringPrims(void) {
    s32 i;

    for (i = 0; i < 4; i++) {
        if (g_Menu->pManager->shouldRenderTitleStrings[i]) {
            AddPrim(&g_Menu->pGfxEnv->ot[4],
                &g_Menu->titleStrings[i].polys[g_Menu->titleStrings[i].renderContext]);
        }
    }
}

void MenuDelayLoop8(void) {
    s32 i;

    for (i = 7; i >= 0; i--) {
    }
}

void MenuAddSubMenuStringPrims(void) {
    s32 i;

    for (i = 0; i < 6; i++) {
        if (g_Menu->pManager->shouldRenderSubMenuChoiceStrings[i] && g_Menu->subMenuChoiceStrings[i].hasVertices) {
            MenuRenderTransformedQuads(1, g_Menu->subMenuChoiceStrings[i].vertices, g_Menu->subMenuChoiceStrings[i].polys,
                g_Menu->subMenuChoiceStrings[i].renderContext);
        }
    }
}

void MenuDelayLoop6(void) {
    s32 i;

    for (i = 5; i >= 0; i--) {
    }
}

void MenuAddItemRowStringPrims(void) {
    s32 i;

    for (i = 0; i < 8; i++) {
        if (g_Menu->pManager->shouldRenderItemRowStrings[i]) {
            MenuRenderTransformedQuads(1, g_Menu->itemRowStrings[i].vertices, g_Menu->itemRowStrings[i].polys,
                g_Menu->itemRowStrings[i].renderContext);
        }
    }
}

void MenuAddCharacterRowStringPrims(void) {
    s32 i;

    for (i = 0; i < 6; i++) {
        if (g_Menu->pManager->shouldRenderCharacterRowStrings[i]) {
            MenuRenderTransformedQuads(1, g_Menu->characterRowStrings[i].vertices, g_Menu->characterRowStrings[i].polys,
                g_Menu->characterRowStrings[i].renderContext);
        }
    }
}

void MenuAddCommandHeadingPrim(void) {

    if (g_Menu->pManager->shouldRenderCommandHeadingStrings[0]) {
        AddPrim(&g_Menu->pGfxEnv->ot[4], &g_Menu->commandHeadingStrings[0].polys[g_Menu->commandHeadingStrings[0].renderContext]);
    }
}

void MenuAddModalStringPrims(void) {
    s32 i;
    MenuString* pString;

    if (g_Menu->pManager->shouldRenderModalStrings == 0) {
        return;
    }
    for (i = 0; i < 3; i++) {
        pString = g_Menu->modalStrings[i];
        if (pString->hasVertices) {
            MenuRenderTransformedQuads(1, pString->vertices, pString->polys, pString->renderContext);
        } else {
            AddPrim(&g_Menu->pGfxEnv->ot[4], &pString->polys[pString->renderContext]);
        }
    }
}

void MenuAddGearChoicePrims(void) {
    s32 i;

    for (i = 0; i < 6; i++) {
        if (g_Menu->pManager->shouldRenderGearChoiceStrings[i] && g_Menu->gearChoiceStrings[i].hasVertices) {
            MenuRenderTransformedQuads(1, g_Menu->gearChoiceStrings[i].vertices, g_Menu->gearChoiceStrings[i].polys,
                          g_Menu->gearChoiceStrings[i].renderContext);
        }
    }
}

void MenuAddSoundModePrims(void) {
    s32 i;

    for (i = 0; i < 4; i++) {
        if (g_Menu->pManager->shouldRenderSoundModeStrings[i]) {
            AddPrim(&g_Menu->pGfxEnv->ot[4], &g_Menu->soundModeStrings[i].polys[g_Menu->soundModeStrings[i].renderContext]);
        }
    }
}

void MenuAddSpriteGroupPrims(void) {
    MenuAddTitleStringPrims();
    MenuDelayLoop8();
    MenuAddSubMenuStringPrims();
    MenuDelayLoop6();
    MenuAddGearChoicePrims();
    MenuAddSoundModePrims();
    MenuAddItemRowStringPrims();
    MenuAddCharacterRowStringPrims();
    MenuAddCommandHeadingPrim();
    MenuAddModalStringPrims();
}

void MenuAddDimEffectPrims(void) {
    AddPrim(&g_Menu->pGfxEnv->ot[8], &g_Menu->pCursorPrims->polysDimEffect[g_Menu->renderContext]);
    AddPrim(&g_Menu->pGfxEnv->ot[8], &g_Menu->pCursorPrims->drawModeDimEffect[g_Menu->renderContext]);
}
void MenuAddCharacterPrims(MenuCharacter* pCharacter, s32 flag) {
    if (pCharacter->shouldRender == 0) {
        return;
    }
    AddPrim(&g_Menu->pGfxEnv->ot[4], &pCharacter->polysPortraitSmall[pCharacter->renderContext]);
    AddPrim(&g_Menu->pGfxEnv->ot[4], &pCharacter->polysName[pCharacter->renderContext]);
    MenuRenderString(pCharacter->descriptionStringsLength, pCharacter, pCharacter->renderContext);
    MenuRenderString(pCharacter->levelStringLength, pCharacter->polysLevelString, pCharacter->renderContext);
    MenuRenderString(pCharacter->polys5F0PrimCount, pCharacter->polys5F0, pCharacter->renderContext);
    MenuRenderString(pCharacter->hpStringLength, pCharacter->polysHpString, pCharacter->renderContext);
    MenuRenderString(pCharacter->maxHpStringLength, pCharacter->polysMaxHpString, pCharacter->renderContext);
    MenuRenderString(pCharacter->mpStringLength, pCharacter->polysMpString, pCharacter->renderContext);
    MenuRenderString(pCharacter->maxMpStringLength, pCharacter->polysMaxMpString, pCharacter->renderContext);
    if (flag & 0xFF) {
        MenuRenderString(5, pCharacter->polys2D0, pCharacter->renderContext);
    }
}
void MenuAddCurrentCharacterPrims(void) {
    s32 i;

    if (g_Menu->pManager->shouldRenderCharacters) {
        for (i = 0; i < 3; i++) {
            MenuAddCharacterPrims(g_Menu->currentCharacters[i], 1);
        }
    }
}

void MenuAddScrollHandlePrims(void) {
    if (g_Menu->pManager->scrollHandleActive) {
        MenuRenderTransformedQuads(1, g_Menu->pScrollHandle->vertices, g_Menu->pScrollHandle->polys,
                      g_Menu->pScrollHandle->renderContext);
    }
}

void MenuAddShoulderButtonPrims(void) {
    if (g_Menu->pManager->shoulderButtonUiActive) {
        MenuRenderTransformedQuads(4, g_Menu->pShoulderButtonUi->vertices, g_Menu->pShoulderButtonUi->polys,
                      g_Menu->pShoulderButtonUi->renderContext);
    }
}

void MenuAddItemPanelPrims(void) {
    s32 i;

    if (g_Menu->pManager->shouldRenderItemPanel == 0) {
        return;
    }
    for (i = 0; i < 16; i++) {
        if (g_Menu->pItemRows->shouldRenderRows[i]) {
            MenuRenderTransformedQuads(1, g_Menu->pItemRows->itemNameStrings[i].vertices, g_Menu->pItemRows->itemNameStrings[i].polys,
                g_Menu->pItemRows->itemNameStrings[i].renderContext);
            MenuRenderTransformedQuads(1, g_Menu->pItemRows->itemQuantityStrings[i].vertices, g_Menu->pItemRows->itemQuantityStrings[i].polys,
                g_Menu->pItemRows->itemQuantityStrings[i].renderContext);
        }
    }
    if (g_Menu->pItemRows->shouldRenderPrimGroup) {
        MenuRenderTransformedQuads(1, g_Menu->pItemRows->primGroupStrings[0].vertices, g_Menu->pItemRows->primGroupStrings[0].polys,
            g_Menu->pItemRows->primGroupStrings[0].renderContext);
        MenuRenderTransformedQuads(1, g_Menu->pItemRows->primGroupStrings[1].vertices, g_Menu->pItemRows->primGroupStrings[1].polys,
            g_Menu->pItemRows->primGroupStrings[1].renderContext);
        MenuRenderTransformedQuads(1, g_Menu->pItemRows->primGroupStrings[2].vertices, g_Menu->pItemRows->primGroupStrings[2].polys,
            g_Menu->pItemRows->primGroupStrings[2].renderContext);
    }
}
void MenuAddAbilityPanelPrims(void) {
    s32 i;

    if (g_Menu->pManager->shouldRenderPanel[0] == 0) {
        return;
    }
    for (i = 0; i < 14; i++) {
        if (g_Menu->pAbilityPanel->columnFlags[i]) {
            MenuRenderTransformedQuads(1, g_Menu->pAbilityPanel->strings[i].vertices, g_Menu->pAbilityPanel->strings[i].polys,
                g_Menu->pAbilityPanel->strings[i].renderContext);
            MenuRenderTransformedQuads(1, g_Menu->pAbilityPanel->strings[i + 14].vertices, g_Menu->pAbilityPanel->strings[i + 14].polys,
                ((MenuAbilityPanelRowStrings*)g_Menu->pAbilityPanel)->shadedRowStrings[i].renderContext);
        }
    }
    if (g_Menu->pAbilityPanel->shouldRenderColumnHeadings) {
        MenuRenderTransformedQuads(1, g_Menu->pAbilityPanel->strings[28].vertices, g_Menu->pAbilityPanel->strings[28].polys,
            g_Menu->pAbilityPanel->strings[28].renderContext);
        MenuRenderTransformedQuads(1, g_Menu->pAbilityPanel->strings[29].vertices, g_Menu->pAbilityPanel->strings[29].polys,
            g_Menu->pAbilityPanel->strings[29].renderContext);
        for (i = 0; i < 2; i++) {
            MenuRenderTransformedQuads(1, g_Menu->pAbilityPanel->strings[i + 30].vertices, g_Menu->pAbilityPanel->strings[i + 30].polys,
                ((MenuAbilityPanelRowStrings*)g_Menu->pAbilityPanel)->headingStrings[i].renderContext);
        }
    }
    MenuRenderTransformedQuads(1, g_Menu->pAbilityPanel->strings[32].vertices, g_Menu->pAbilityPanel->strings[32].polys,
        g_Menu->pAbilityPanel->strings[32].renderContext);
}
void MenuAddEquipListPrims(void) {
    s32 i;

    if (g_Menu->pManager->shouldRenderPanel[2] == 0) {
        return;
    }
    for (i = 0; i < 8; i++) {
        if (g_Menu->pCharacterSpriteRecords->shouldRenderRows[i]) {
            MenuRenderTransformedQuads(1, g_Menu->pCharacterSpriteRecords->itemNameStrings[i].vertices, g_Menu->pCharacterSpriteRecords->itemNameStrings[i].polys,
                g_Menu->pCharacterSpriteRecords->itemNameStrings[i].renderContext);
            MenuRenderTransformedQuads(1, g_Menu->pCharacterSpriteRecords->itemQuantityStrings[i].vertices, g_Menu->pCharacterSpriteRecords->itemQuantityStrings[i].polys,
                g_Menu->pCharacterSpriteRecords->itemQuantityStrings[i].renderContext);
        }
    }
    MenuRenderTransformedQuads(1, g_Menu->pCharacterSpriteRecords->nameString.vertices, g_Menu->pCharacterSpriteRecords->nameString.polys,
        g_Menu->pCharacterSpriteRecords->nameString.renderContext);
    if (g_Menu->pCharacterSpriteRecords->shouldRenderStrings880[0]) {
        for (i = 0; i < 3; i++) {
            MenuRenderTransformedQuads(1, g_Menu->pCharacterSpriteRecords->slotStrings[i].vertices, g_Menu->pCharacterSpriteRecords->slotStrings[i].polys,
                g_Menu->pCharacterSpriteRecords->slotStrings[i].renderContext);
        }
    }
}

void MenuAddCommandPanelPrims(void) {
    s32 i;

    if (g_Menu->pManager->shouldRenderPanel[3] == 0) {
        return;
    }
    for (i = 0; i < 13; i++) {
        if (g_Menu->pCommandPanel->shouldRender[i]) {
            AddPrim(&g_Menu->pGfxEnv->ot[4],
                &g_Menu->pCommandPanel->slotStrings[i].polys[g_Menu->pCommandPanel->slotStrings[i].renderContext]);
            AddPrim(&g_Menu->pGfxEnv->ot[4],
                &g_Menu->pCommandPanel->numberStrings[i].polys[g_Menu->pCommandPanel->slotStrings[i].renderContext]);
        }
    }
    MenuRenderTransformedQuads(1, g_Menu->pCommandPanel->nameString.vertices, g_Menu->pCommandPanel->nameString.polys,
        g_Menu->pCommandPanel->nameString.renderContext);
    for (i = 0; i < 13; i++) {
        MenuRenderString(g_Menu->pCommandPanel->digitPrimCount[i], g_Menu->pCommandPanel->digitPrims[i][0], g_Menu->pCommandPanel->rowRenderContext[i]);
        if (g_Menu->pCommandPanel->hasBar[i]) {
            AddPrim(&g_Menu->pGfxEnv->ot[4], &g_Menu->pCommandPanel->bars[i][g_Menu->pCommandPanel->barPrimIndex[i]]);
        }
    }
}
void MenuAddArrowCursorPrims(void) {
    s32 i;

    for (i = 0; i < 2; i++) {
        if (g_Menu->pManager->shouldRenderArrowCursor[i]) {
            MenuRenderTransformedQuads(1, g_Menu->arrowCursors[i]->vertices, g_Menu->arrowCursors[i]->polys,
                          g_Menu->arrowCursors[i]->renderContext);
        }
    }
}
void MenuAddScreen0Prims(void) {
    MenuUpdateWindowAnimations();
    MenuAddSpriteGroupPrims();
    MenuRenderPointerCursors();
    MenuRenderSelectionCursor();
    MenuAddCharacterSlotPrims();
    MenuAddCellGridPrims();
    MenuAddCharacterWindowPrims();
    MenuAddGearWindowPrims();
    MenuAddStatTablePrims();
    MenuAddEquipmentPanelPrims();
    MenuAddGoldAndPlayTimePrims();
    MenuAddCurrentCharacterPrims();
    MenuAddArrowCursorPrims();
    MenuAddItemPanelPrims();
    MenuAddAbilityPanelPrims();
    MenuAddEquipListPrims();
    MenuAddCommandPanelPrims();
    MenuAddScrollHandlePrims();
    MenuAddShoulderButtonPrims();
    MenuRenderWindows();
    MenuAddSelectionMenuPrims();
    MenuAddSubMenuPrims();
}

void MenuAddScreen2Prims(void) {
    MenuUpdateWindowAnimations();
    MenuAddSpriteGroupPrims();
    MenuRenderPointerCursors();
    MenuRenderSelectionCursor();
    MenuAddCharacterSlotPrims();
    MenuAddCellGridPrims();
    MenuAddSelectionMenuPrims();
    MenuAddSubMenuPrims();
    MenuRenderWindows();
}

void MenuAddScreen6Prims(void) {
    MenuUpdateWindowAnimations();
    MenuRenderPointerCursors();
    MenuAddSpriteGroupPrims();
    MenuRenderSelectionCursor();
    MenuAddCharacterSlotPrims();
    MenuAddCellGridPrims();
    MenuRenderWindows();
    MenuAddSubMenuPrims();
}
