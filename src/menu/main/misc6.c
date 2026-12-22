#include "common.h"

#include "system/memory.h"
#include "system/menu.h"

// Pixels a window grows by per frame while its opening tween runs
#define MENU_WINDOW_OPEN_STEP 0x20
// MenuLoadCharacterNameTexture id of a gear's name: its gearId plus this
#define MENU_GEAR_NAME_TEXTURE_OFFSET 0xB
// Transition sounds, played as the menu animation starts; system/menu.h's MENU_SOUND_*
// group is the input feedback sounds
#define MENU_SOUND_MENU_OPEN 0x5B
#define MENU_SOUND_MENU_CLOSE 0x5C
#define MENU_SOUND_CHARACTER_WINDOWS_OPEN 0x5D
#define MENU_SOUND_MAIN_MENU_OPEN 0x5E

extern u8 g_MenuOverlayIndex;

void MenuRenderFrame(void);
void MenuSetQuadVertices(SVECTOR* pVertices, u16 x, u16 y, u16 width, u16 height);
void MenuAddDimEffectPrims(void);
void MenuAddScreen0Prims(void);
void MenuAddScreen2Prims(void);
void MenuAddScreen6Prims(void);
s32 func_8002675C(MenuResourceDirectory* pDir, u32 index, POLY_FT4* pPrims, s32 context, s32 x, s32 y, s32 scale);
void MenuPlaySoundEffect(u_char soundEffectId);
void MenuCreateWindow(u_char index, u_short x, u_short y, u_short width, u_short height, u_char animateOpen, u_char useDefaultMatrix, s32 zIndex, u_char hasScrollBar);
void MenuInitializeWindowGraphics(u_char windowIndex);
void MenuFreeWindow(u_char index);
void MenuSetGoldDigits(u_char x, u_char y);
void MenuSetPlayTimeDigitPrims(u_char x, u_char y);
void MenuSetGearWindowContents(u_char index, u_char isGear);
void MenuSetGearWindowQuads(u_char partySlot, u_char showShoulderButtons, u_char isRiding);
void MenuDrawStatTable(u_char partySlot, s32 isEquipScreen, s32 showDelta, u_char statGroup);
void MenuBuildEquipmentRows(u_char partySlot, s32 layout, s32 fromPanel, u_char isGear);

void MenuSetWindow(u_char index, u_short x, u_short y, u_short width, u_short height, u_char useDefaultMatrix, s32 zIndex, u_char hasScrollBar);
void MenuTweenCharacterWindows(u_char isCreate, u_char isSubmenuOpening);
void MenuLoadCharacterNameTexture(u_char nameId, u_char textureSlot);
void MenuRevealSelectionMenu(s32 count, u32* pEntries);
void* GetStringEntry(void* pStringData, u32 index);
s32 SystemRenderStringEntry(u8* pSrc, void* pDst, s32 length, s32 mode);
void MenuSetStringPrimitives(MenuString* pStringList, s32 index, s32 yOffset, s32 flags);

extern u32 g_MenuMainSelectionResourceIds[];
extern u32 g_MenuShoulderButtonArrowX[];
// Entries 7 on of g_MenuCursorXPositions/YPositions, read as halfwords; indexing those arrays
// instead grows MenuSetSubMenuChoiceStringVertices' stack frame by 0x30
extern s16 g_MenuSubMenuCursorXPositions[][2];
extern s16 g_MenuSubMenuCursorYPositions[][2];
extern s16 g_MenuSubMenuChoiceLabelXOffsets[][2];
extern u32 g_MenuShoulderButtonArrowY[];
extern u32 g_MenuPointerCursorX[];
extern u32 g_MenuPointerCursorY[];
extern u32 g_MenuCursorXPositions[9]; // Cursor x positions
extern s32 g_MenuCursorYPositions[9]; // Cursor y positions

void MenuInitializePolyFt4(POLY_FT4* pPoly);
void MenuSetFt4QuadVertices(POLY_FT4* pPoly, u_short x, u_short y, u_char u, u_char v, s32 width, s32 height);
extern s32 g_MenuNameTextureX[];
extern u8 g_MenuNameTextureY[];
extern u8 g_MenuGearNameTextureY[];
extern s32 g_MenuPanelNameX[];
extern s32 g_MenuGearNameTextureX[];
extern u16 g_SystemPalette1;
extern u16 g_SystemPalette2;

// Row origins and texture-space u/v of one drawn string; the u/v pair is the low
// half of a 4-byte entry, so both arrays are indexed with the entry, not the halfword.
typedef struct {
    /* 0x0 */ u16 x;
    /* 0x2 */ u16 y;
} MenuStringTextureOrigin; // Size: 0x4

extern MenuStringTextureOrigin g_MenuPanelNameY[];

void MenuAddScreenPrims(void) {
    if (g_Menu->shouldDrawMenu) {
        switch (g_MenuOverlayIndex) {
            case 0:
                MenuAddScreen0Prims();
                break;
            case 2:
                MenuAddScreen2Prims();
                break;
            case 6:
                MenuAddScreen6Prims();
                break;
        }
    }
    MenuAddDimEffectPrims();
}
void MenuUpdateTransitionEffect(void) {
    SystemMenu *pMenu = g_Menu;

    switch (pMenu->transitionEffectState) {
        case MENU_CLOSE_ANIMATION_START:
            pMenu->translation.vz = 0x200;
            pMenu->rotation.vx = pMenu->rotation.vy = pMenu->rotation.vz = 0;
            pMenu->translation.vx = pMenu->translation.vy = 0;
            pMenu->transitionEffectState = MENU_CLOSE_ANIMATION;
            break;
        case MENU_OPEN_ANIMATION_START:
            pMenu->translation.vz = 0x800;
            pMenu->rotation.vx = pMenu->rotation.vy = pMenu->rotation.vz = 0;
            pMenu->translation.vx = pMenu->translation.vy = 0;
            pMenu->transitionEffectState = MENU_OPEN_ANIMATION;
            break;
        case MENU_CLOSE_ANIMATION:
            pMenu->rotation.vy -= 0x60;
            pMenu->translation.vz += 0x40;
            if (pMenu->translation.vz >= 0xE00) {
                pMenu->transitionEffectState = MENU_ANIMATION_DONE;
            }
            break;
        case MENU_OPEN_ANIMATION:
            pMenu->rotation.vx += 0x7C;
            pMenu->translation.vz -= 0x30;
            if (pMenu->translation.vz < 0x200) {
                pMenu->translation.vz = 0x200;
                pMenu->rotation.vz = 0;
                pMenu->rotation.vx = 0;
                pMenu->rotation.vy = 0;
                pMenu->transitionEffectState = MENU_ANIMATION_DONE;
            }
            break;
    }
    RotMatrix(&g_Menu->rotation, &g_Menu->matTransform);
    TransMatrix(&g_Menu->matTransform, &g_Menu->translation);
    SetRotMatrix(&g_Menu->matTransform);
    SetTransMatrix(&g_Menu->matTransform);
}
void MenuStartOpenAnimation(void) {
    g_Menu->transitionEffectState = MENU_OPEN_ANIMATION_START;
    MenuPlaySoundEffect(MENU_SOUND_MENU_OPEN);
}
void MenuStartCloseAnimation(void) {
    g_Menu->transitionEffectState = MENU_CLOSE_ANIMATION_START;
    MenuPlaySoundEffect(MENU_SOUND_MENU_CLOSE);
}
void MenuMovePointerCursor(s32 slot, u8 doInit) {
    func_8002675C(g_Menu->resources, MENU_TEX_POINTER_CURSOR, g_Menu->pCursorPrims->polysPointerCursor, g_Menu->renderContext, g_MenuCursorXPositions[slot], g_MenuCursorYPositions[slot], 0x1000);
    g_Menu->pCursorPrims->cursorRenderContext = (u8)g_Menu->renderContext;

    if (doInit) {
        // Shaded rectangle of shadeWidth width with green lines around it
        setXY4(&g_Menu->pCursorPrims->polyG4s[g_Menu->renderContext],
               g_MenuCursorXPositions[slot] + 0x14, g_MenuCursorYPositions[slot] - 0x24,
               g_MenuCursorXPositions[slot] + (g_Menu->pCursorPrims->shadeWidth + 0x14), g_MenuCursorYPositions[slot] - 0x24,
               g_MenuCursorXPositions[slot] + 0x14, g_MenuCursorYPositions[slot] - 0x14,
               g_MenuCursorXPositions[slot] + (g_Menu->pCursorPrims->shadeWidth + 0x14), g_MenuCursorYPositions[slot] - 0x14);

        setXY3(&g_Menu->pCursorPrims->lines1[g_Menu->renderContext],
               g_MenuCursorXPositions[slot] + 0x14, g_MenuCursorYPositions[slot] - 0x24,
               g_MenuCursorXPositions[slot] + (g_Menu->pCursorPrims->shadeWidth + 0x14), g_MenuCursorYPositions[slot] - 0x24,
               g_MenuCursorXPositions[slot] + (g_Menu->pCursorPrims->shadeWidth + 0x14), g_MenuCursorYPositions[slot] - 0x14);

        setXY3(&g_Menu->pCursorPrims->lines2[g_Menu->renderContext],
               g_MenuCursorXPositions[slot] + 0x14, g_MenuCursorYPositions[slot] - 0x24,
               g_MenuCursorXPositions[slot] + 0x14, g_MenuCursorYPositions[slot] - 0x14,
               g_MenuCursorXPositions[slot] + (g_Menu->pCursorPrims->shadeWidth + 0x14), g_MenuCursorYPositions[slot] - 0x14);

        g_Menu->pCursorPrims->drawModeRenderContext = (u8)g_Menu->renderContext;
        g_Menu->pManager->unk3 = 1;
    }
}
void MenuResetSelectionCursorFlags(void) {
    g_Menu->pManager->shouldRenderPointerCursor = 0;
    g_Menu->pManager->unk3 = 0;
}
void MenuSetupPointerCursors(u_char mode) {
    s32 i;

    g_Menu->pManager->shouldRenderCursors = 0;
    switch (mode) {
        case 0:
            g_Menu->pManager->shouldRenderCursors = 1;
            g_Menu->pCursors->shouldUpdatePosition[0] = 1;
            g_Menu->pCursors->shouldUpdatePosition[1] = 1;
        case 2:
            for (i = 0; i < MENU_MAX_NUM_CURSORS; i++) {
                func_8002675C(g_Menu->resources, MENU_TEX_POINTER_CURSOR, &g_Menu->pCursors->polysCursor[i * 2],
                              g_Menu->renderContext, g_MenuPointerCursorX[i], g_MenuPointerCursorY[i], 0x800);
                g_Menu->pCursors->renderContexts[i] = (u_char)g_Menu->renderContext;
            }
            break;
        case 1:
            break;
        case 3:
            func_8002675C(g_Menu->resources, MENU_TEX_POINTER_CURSOR, g_Menu->pCursors->polysCursor,
                          g_Menu->renderContext, 0, 0, 0x800);
            g_Menu->pCursors->renderContexts[0] = (u_char)g_Menu->renderContext;
            break;
    }
}
void MenuHidePointerCursors(void) {
    g_Menu->pManager->shouldRenderCursors = 0;
}
extern u_char g_MenuSubMenuChoiceLabelStringIds[]; // String IDs of the menu strings
extern u16 g_MenuSubMenuChoiceLabelX[];
extern u16 g_MenuSubMenuChoiceLabelY[];

void MenuUploadStringTextures(MenuString* pStringList, u_char* pStringIdList, s32 yOffset, s32 count);

void MenuLoadSubMenuChoiceStrings(u_char show) {
    s32 i;

    if (show != 0) {
        MenuUploadStringTextures(g_Menu->subMenuChoiceStrings, g_MenuSubMenuChoiceLabelStringIds, 4, 6);
        for (i = 0; i < 3; i++) {
            MenuSetQuadVertices(g_Menu->subMenuChoiceStrings[i + 3].vertices, g_MenuSubMenuChoiceLabelX[i * 2], g_MenuSubMenuChoiceLabelY[i * 2], g_Menu->subMenuChoiceStrings[i + 3].width, FONT_LETTER_HEIGHT);
            g_Menu->subMenuChoiceStrings[i + 3].renderContext = (u_char)g_Menu->renderContext;
            g_Menu->subMenuChoiceStrings[i + 3].hasVertices = 1;
            g_Menu->pManager->shouldRenderSubMenuChoiceStrings[i + 3] = 1;
        }
    } else {
        for (i = 0; i < 3; i++) {
            g_Menu->pManager->shouldRenderSubMenuChoiceStrings[i] = 0;
        }
    }
}

void MenuClearSubMenuChoiceFlags(void) {
    int i;

    for (i = 0; i < 6; i++) {
        g_Menu->pManager->shouldRenderSubMenuChoiceStrings[i] = 0;
    }
}
void MenuSetSubMenuChoiceStringVertices(void) {
    // Unused stack that rounds the frame up to retail's 0x60 (0x50 and 99.98 without it)
    u8 pad[0x48];

    MenuLoadSubMenuChoiceStrings(0);
    // Each store re-forms the prim address from g_Menu, so the sum stays inline: a
    // POLY_FT4* local is 496 bytes/65.41 and polys[renderContext] 660 bytes/93.62.
    (g_Menu->subMenuChoiceStrings[g_Menu->subMenuChoice].polys + g_Menu->renderContext)->x0 = g_MenuSubMenuCursorXPositions[g_Menu->subMenuChoice][0] + 0x16 + g_MenuSubMenuChoiceLabelXOffsets[g_Menu->subMenuChoice][0];
    (g_Menu->subMenuChoiceStrings[g_Menu->subMenuChoice].polys + g_Menu->renderContext)->y0 = g_MenuSubMenuCursorYPositions[g_Menu->subMenuChoice][0] - 0x22;
    (g_Menu->subMenuChoiceStrings[g_Menu->subMenuChoice].polys + g_Menu->renderContext)->x1 = g_MenuSubMenuCursorXPositions[g_Menu->subMenuChoice][0] + 0x16 + g_MenuSubMenuChoiceLabelXOffsets[g_Menu->subMenuChoice][0] + g_Menu->subMenuChoiceStrings[g_Menu->subMenuChoice].width;
    (g_Menu->subMenuChoiceStrings[g_Menu->subMenuChoice].polys + g_Menu->renderContext)->y1 = g_MenuSubMenuCursorYPositions[g_Menu->subMenuChoice][0] - 0x22;
    (g_Menu->subMenuChoiceStrings[g_Menu->subMenuChoice].polys + g_Menu->renderContext)->x2 = g_MenuSubMenuCursorXPositions[g_Menu->subMenuChoice][0] + 0x16 + g_MenuSubMenuChoiceLabelXOffsets[g_Menu->subMenuChoice][0];
    (g_Menu->subMenuChoiceStrings[g_Menu->subMenuChoice].polys + g_Menu->renderContext)->y2 = g_MenuSubMenuCursorYPositions[g_Menu->subMenuChoice][0] - 0x15;
    (g_Menu->subMenuChoiceStrings[g_Menu->subMenuChoice].polys + g_Menu->renderContext)->x3 = g_MenuSubMenuCursorXPositions[g_Menu->subMenuChoice][0] + 0x16 + g_MenuSubMenuChoiceLabelXOffsets[g_Menu->subMenuChoice][0] + g_Menu->subMenuChoiceStrings[g_Menu->subMenuChoice].width;
    (g_Menu->subMenuChoiceStrings[g_Menu->subMenuChoice].polys + g_Menu->renderContext)->y3 = g_MenuSubMenuCursorYPositions[g_Menu->subMenuChoice][0] - 0x15;
    g_Menu->subMenuChoiceStrings[g_Menu->subMenuChoice].renderContext = (u_char)g_Menu->renderContext;
    g_Menu->pManager->shouldRenderSubMenuChoiceStrings[g_Menu->subMenuChoice] = 1;
}
void MenuCreateGoldWindow(void) {
    MenuCreateWindow(0, 0xD4, 0xB2, 0x60, 0x10, 0, 0, 4, 0);
    MenuSetGoldDigits(0xD8, 0xB6);
}
void MenuCreatePlayTimeWindow(void) {
    MenuCreateWindow(1, 0xCC, 0xC6, 0x50, 0x10, 0, 0, 4, 0);
    MenuSetPlayTimeDigitPrims(0xD0, 0xCA);
    g_Menu->pManager->playTimeDigitsActive = 1;
}
void MenuUpdatePlayTimeDigits(void) {
    if (g_Menu->pManager->playTimeDigitsActive != 0) {
        MenuSetPlayTimeDigitPrims(0xD0, 0xCA);
    }
}
void MenuStartWindowTween(s32 startX, s32 startY, s32 endX, s32 endY, u_char stepCount, u_char index);
void MenuUpdateWindowTween(u_char index);
void MenuSetCharacterWindowContents(u_char index, u_char characterId);
void MenuLoadStringsFromIds(s32 count, void* pStrings, void* pStringIds, void* pRenderFlags);
void MenuClearBytes(s32 count, void* pBytes);

extern u8 g_MenuMainRowStringIds[];

void MenuTweenCharacterWindows(u_char isCreate, u_char isSubmenuOpening) {
    u_char characterId;
    s32 i;

    if (isCreate) {
        MenuLoadStringsFromIds(8, g_Menu->optionStrings, g_MenuMainRowStringIds, g_Menu->pManager->shouldRenderStrings);
        MenuStartWindowTween(0x100, 0x86, 0x60, 6, 8, 0);
        MenuStartWindowTween(0x108, 0x3E, 0x68, 0x3E, 8, 1);
        MenuStartWindowTween(0x110, -0xA, 0x70, 0x76, 8, 2);
    } else {
        MenuClearBytes(8, g_Menu->pManager->shouldRenderStrings);
        MenuStartWindowTween(0x60, 6, 0x100, 0x86, 8, 0);
        MenuStartWindowTween(0x68, 0x3E, 0x108, 0x3E, 8, 1);
        MenuStartWindowTween(0x70, 0x76, 0x110, -0xA, 8, 2);
    }

    // Wait for the three character panels to finish tweening in
    while (!g_Menu->windowTweens[0].isComplete
        && !g_Menu->windowTweens[1].isComplete
        && !g_Menu->windowTweens[2].isComplete) {
        for (i = 0; i < MENU_CHARACTER_WINDOW_COUNT; i++) {
            characterId = g_Menu->pManager->currentCharacterIDs[i];
            if (characterId != CHARACTER_ID_NONE) {
                MenuSetCharacterWindowContents(i, characterId);
            }
        }
        MenuRenderFrame();
        for (i = 0; i < MENU_CHARACTER_WINDOW_COUNT; i++) {
            if (g_Menu->pManager->currentCharacterIDs[i] != CHARACTER_ID_NONE) {
                MenuUpdateWindowTween(i);
            }
        }
    }

    if (isCreate) {
        g_Menu->windowTweens[0].startX = 0x60;
        g_Menu->windowTweens[0].startY = 6;
        g_Menu->windowTweens[1].startX = 0x68;
        g_Menu->windowTweens[1].startY = 0x3E;
        g_Menu->windowTweens[2].startX = 0x70;
        g_Menu->windowTweens[2].startY = 0x76;
        g_Menu->windowTweens[0].offsetX =
            g_Menu->windowTweens[0].offsetY = 0;
        g_Menu->windowTweens[1].offsetX =
            g_Menu->windowTweens[1].offsetY = 0;
        g_Menu->windowTweens[2].offsetX =
            g_Menu->windowTweens[2].offsetY = 0;
        for (i = 0; i < MENU_CHARACTER_WINDOW_COUNT; i++) {
            characterId = g_Menu->pManager->currentCharacterIDs[i];
            if (characterId != CHARACTER_ID_NONE) {
                MenuSetCharacterWindowContents(i, characterId);
            }
        }
        MenuPlaySoundEffect(MENU_SOUND_CHARACTER_WINDOWS_OPEN);
        if (!isSubmenuOpening) {
            MenuCreateGoldWindow();
        }
        g_Menu->pManager->shouldRenderWindow[1] = 1;
        g_Menu->pManager->playTimeDigitsActive = 1;
    } else {
        g_Menu->pManager->shouldRenderCharacterWindows[0] =
            g_Menu->pManager->shouldRenderCharacterWindows[1] =
            g_Menu->pManager->shouldRenderCharacterWindows[2] = 0;
        if (!isSubmenuOpening) {
            g_Menu->pManager->shouldRenderWindow[0] = 0;
            g_Menu->pManager->goldDigitsActive = 0;
        }
    }
    MenuRenderFrame();
}

void MenuCreateMainMenu(void) {
    s32 i;
    s32 j;
    u_char menuCharacterId;
    u_char characterIndex;
    u_char gearId;

    if (g_MenuOverlayIndex == 0) {
        for (i = 0; i < 2; i++) {
            g_Menu->windows[i] = HeapAlloc(sizeof(MenuWindow), 0);
            bzero(g_Menu->windows[i], sizeof(MenuWindow));
            g_Menu->windowParameters[i] = HeapAlloc(sizeof(MenuWindowParameters), 0);
            bzero(g_Menu->windowParameters[i], sizeof(MenuWindowParameters));
            MenuInitializeWindowGraphics(i);
        }
        MenuPlaySoundEffect(MENU_SOUND_MAIN_MENU_OPEN);
    }

    for (j = 0; j < MENU_CHARACTER_WINDOW_COUNT; j++) {
        menuCharacterId = g_Menu->pManager->currentCharacterIDs[j];
        if (menuCharacterId != CHARACTER_ID_NONE) {
            characterIndex = j;
            MenuLoadCharacterNameTexture(menuCharacterId, characterIndex * 2);
            gearId = g_GameState.characters[g_Menu->pManager->currentCharacterIDs[j]].gearId;
            if (gearId != GEAR_ID_NONE) {
                MenuLoadCharacterNameTexture(gearId + MENU_GEAR_NAME_TEXTURE_OFFSET, 6 + (j << 1));
            } else {
                MenuLoadCharacterNameTexture(GEAR_ID_NONE, 6 + (j << 1));
            }
        }
    }
    MenuRevealSelectionMenu(8, g_MenuMainSelectionResourceIds);
    MenuTweenCharacterWindows(1, 0);
    MenuCreatePlayTimeWindow();
}

void MenuDrawGearScreen(u_char partySlot, u_char isGear) {
    MenuSetGearWindowContents(partySlot, isGear);
    MenuSetGearWindowQuads(partySlot, isGear, g_GameState.gearRide[partySlot]);
    MenuRenderFrame();
    MenuDrawStatTable(partySlot, 0, 0, isGear);
    MenuRenderFrame();
    MenuBuildEquipmentRows(partySlot, 0, 0, isGear);
}
void MenuCreateWindow2Strings(u_char stringIndex) {
    MenuWindowParameters* pWindowParams;
    MenuString* pString;
    int i;
    int xPosition;

    MenuCreateWindow(2, 0x7A, 0x96, 0xBC, 0x40, 1, 1, 4, 0);
    pWindowParams = g_Menu->windowParameters[2];
    while (!pWindowParams->isOpen) {
        MenuRenderFrame();
    }
    xPosition = 0x84;

    for (i = 0; i < 4; i++) {
        g_Menu->modalStrings[i] = HeapAlloc(sizeof(MenuString), 0);
        bzero(g_Menu->modalStrings[i], sizeof(MenuString));

        // Even entries own a VRAM buffer; the odd one below them shares it
        if (!(i & 1)) {
            g_Menu->modalStrings[i]->pVramBuffer = HeapAlloc(0x5CA, 0);
            g_Menu->modalStrings[i]->vramDest.x = 320;
            g_Menu->modalStrings[i]->vramDest.y = ((i / 2) * FONT_LETTER_HEIGHT) + 78;
            g_Menu->modalStrings[i]->vramDest.w = 58;
            g_Menu->modalStrings[i]->vramDest.h = FONT_LETTER_HEIGHT;
            continue;
        }

        g_Menu->modalStrings[i]->pVramBuffer = g_Menu->modalStrings[i - 1]->pVramBuffer;
    }

    for (i = 0; i < 3; i++) {
        pString = g_Menu->modalStrings[i];
        pString->width = SystemRenderStringEntry(GetStringEntry(g_Menu->pStringBank, stringIndex + i),
            pString->pVramBuffer, 0x36, i % 2);
        MenuSetStringPrimitives(pString, i, 0, 0);
        MenuSetFt4QuadVertices(&pString->polys[g_Menu->renderContext], xPosition, (i * 16) + 0xA0, 0,
            (i / 2) * FONT_LETTER_HEIGHT + 0x4E, pString->width, FONT_LETTER_HEIGHT);
        MenuSetQuadVertices(pString->vertices, xPosition, (i * 16) + 0xA0, pString->width, FONT_LETTER_HEIGHT);
        pString->renderContext = (u_char)g_Menu->renderContext;
        pString->hasVertices = 1;
    }

    LoadImage(&g_Menu->modalStrings[0]->vramDest, g_Menu->modalStrings[0]->pVramBuffer);
    LoadImage(&g_Menu->modalStrings[2]->vramDest, g_Menu->modalStrings[2]->pVramBuffer);
    DrawSync(0);

    g_Menu->pManager->shouldRenderModalStrings = 1;
    HeapFree(g_Menu->modalStrings[0]->pVramBuffer);
    HeapFree(g_Menu->modalStrings[2]->pVramBuffer);
    MenuRenderFrame();
    MenuRenderFrame();
}
void MenuFreeWindow2Strings(void) {
    s32 i;

    if (g_Menu->pManager->shouldRenderWindow[2] != 0) {
        MenuFreeWindow(2);
        g_Menu->pManager->shouldRenderModalStrings = 0;
        for (i = 0; i < 4; i++) {
            HeapFree(g_Menu->modalStrings[i]);
        }
    }
    MenuRenderFrame();
}
void MenuCreateScrollHandle(s32 x, s32 y, s32 height) {
    if (g_Menu->pManager->scrollHandleActive == 0) {
        g_Menu->pScrollHandle = HeapAlloc(0x74, 0);
        bzero(g_Menu->pScrollHandle, 0x74);
    }
    func_8002675C(g_Menu->resources, MENU_TEX_SCROLL_BAR_HANDLE, (POLY_FT4*)g_Menu->pScrollHandle, g_Menu->renderContext, x, y, 0x1000);
    MenuSetQuadVertices(g_Menu->pScrollHandle->vertices, x, y, 8, height);
    // the original reads renderContext as a byte here, but as a word for the arg above
    g_Menu->pScrollHandle->renderContext = (u_char)g_Menu->renderContext;
    g_Menu->pManager->scrollHandleActive = 1;
}
void MenuFreeScrollHandle(void) {
    g_Menu->pManager->scrollHandleActive = 0;
    HeapFree(g_Menu->pScrollHandle);
}
void MenuCreateShoulderButtonUi(u_char position, u_char forGears) {
    s32 i;

    if ((forGears == 0 ? g_Menu->availableCharacterCount : g_Menu->gearCharacterCount) == 1) {
        return;
    }

    if (g_Menu->pManager->isPanelActive[4] == 0) {
        g_Menu->pShoulderButtonUi = HeapAlloc(sizeof(MenuShoulderButtonUi), 0);
        bzero(g_Menu->pShoulderButtonUi, sizeof(MenuShoulderButtonUi));
        g_Menu->pManager->isPanelActive[4] = 1;
    }

    for (i = 0; i < 2; i++) {
        func_8002675C(g_Menu->resources, MENU_TEX_L1_RED_ARROW + i, &g_Menu->pShoulderButtonUi->polys[i * 4], g_Menu->renderContext, g_MenuShoulderButtonArrowX[i], g_MenuShoulderButtonArrowY[position], 0x1000);
    }

    for (i = 0; i < 4; i++) {
        MenuShoulderButtonUi* pUi = g_Menu->pShoulderButtonUi;
        POLY_FT4* pPoly = pUi->polys;
        s32 polyIndex = i * 2 + g_Menu->renderContext;
        SVECTOR* pVertices = g_Menu->pShoulderButtonUi->vertices + i * 4;

        pPoly += polyIndex;
        MenuSetQuadVertices(pVertices, pPoly->x0, pPoly->y0, pPoly->x1 - pPoly->x0, pPoly->y3 - pPoly->y0);
    }

    g_Menu->pShoulderButtonUi->renderContext = (u_char)g_Menu->renderContext;
    g_Menu->pManager->shoulderButtonUiActive = 1;
}
void MenuFreeShoulderButtonUi(void) {
    if (g_Menu->pManager->isPanelActive[4] != 0) {
        g_Menu->pManager->shoulderButtonUiActive = 0;
        g_Menu->pManager->isPanelActive[4] = 0;
        HeapFree(g_Menu->pShoulderButtonUi);
    }
}
void MenuSetStringTexturePrims(MenuString* pString, u_char index, u_char isGear, u_char row) {
    s32 originY;
    s32 u;
    s32 width;
    s32 v;

    MenuInitializePolyFt4(&pString->polys[g_Menu->renderContext]);
    pString->polys[g_Menu->renderContext].tpage = GetTPage(0, 0, 0x180, 0);

    // The FT4 call is duplicated per arm and only the vertices quad is shared: with
    // both shared, gcc keeps FONT_LETTER_HEIGHT in a callee-saved register across
    // the first call and the frame costs an instruction.
    if (isGear == 0) {
        width = 0x48;
        pString->polys[g_Menu->renderContext].clut =
            (g_Menu->pManager->currentCharacterIDs[index] & 1) ? g_SystemPalette2 : g_SystemPalette1;
        originY = g_MenuPanelNameX[row] - 0x24;
        u = g_MenuNameTextureX[index] << 2;
        v = g_MenuNameTextureY[index * 4];
        MenuSetFt4QuadVertices(&pString->polys[g_Menu->renderContext], originY, g_MenuPanelNameY[row].x, u & 0xFC, v, width, FONT_LETTER_HEIGHT);
    } else {
        width = 0x60;
        pString->polys[g_Menu->renderContext].clut =
            ((g_GameState.characters[g_Menu->pManager->currentCharacterIDs[index]].gearId + MENU_GEAR_NAME_TEXTURE_OFFSET) & 1) ? g_SystemPalette2 : g_SystemPalette1;
        originY = g_MenuPanelNameX[row] - 0x30;
        u = g_MenuGearNameTextureX[index] << 2;
        v = g_MenuGearNameTextureY[index * 4];
        MenuSetFt4QuadVertices(&pString->polys[g_Menu->renderContext], originY, g_MenuPanelNameY[row].x, u & 0xFC, v, width, FONT_LETTER_HEIGHT);
    }
    MenuSetQuadVertices(pString->vertices, originY, g_MenuPanelNameY[row].x, width, FONT_LETTER_HEIGHT);
    pString->renderContext = (u_char)g_Menu->renderContext;
}

void MenuCreateWindow(u_char index, u_short x, u_short y, u_short width, u_short height, u_char animateOpen, u_char useDefaultMatrix, s32 zIndex, u_char hasScrollBar) {
    MenuWindowParameters* pParams;

    if (index >= 2) {
        g_Menu->windows[index] = HeapAlloc(sizeof(MenuWindow), 0);
        bzero(g_Menu->windows[index], sizeof(MenuWindow));
        g_Menu->windowParameters[index] = HeapAlloc(sizeof(MenuWindowParameters), 0);
        bzero(g_Menu->windowParameters[index], sizeof(MenuWindowParameters));
        MenuInitializeWindowGraphics(index);
    }

    pParams = g_Menu->windowParameters[index];
    if (animateOpen != 0) {
        pParams->index = index;
        pParams->isOpen = 0;
        pParams->x = x;
        pParams->y = y;
        pParams->width = width;
        pParams->height = height;
        pParams->curWidth = 0;
        pParams->curHeight = 0;
        g_Menu->pManager->isWindowOpening[index] = 1;
        pParams->useDefaultMatrix = useDefaultMatrix;
        pParams->zIndex = zIndex;
        return;
    }

    MenuSetWindow(index, x, y, width, height, useDefaultMatrix, zIndex, hasScrollBar);
}

void MenuUpdateWindowAnimations(void) {
    u_char flag;
    int i;
    MenuWindowParameters* pWindowInfo;

    for (i = 0; i < MENU_MAX_NUM_WINDOWS; i++) {
        pWindowInfo = g_Menu->windowParameters[i];
        if ((g_Menu->pManager->isWindowOpening[i]) && pWindowInfo->isOpen == 0) {
            flag = 0;

            if ((pWindowInfo->curWidth + MENU_WINDOW_OPEN_STEP) >= pWindowInfo->width) {
                pWindowInfo->curWidth = pWindowInfo->width;
                flag += 1;
            } else {
                pWindowInfo->curWidth += MENU_WINDOW_OPEN_STEP;
            }

            if ((pWindowInfo->curHeight + MENU_WINDOW_OPEN_STEP) >= pWindowInfo->height) {
                pWindowInfo->curHeight = pWindowInfo->height;
                flag += 1;
            } else {
                pWindowInfo->curHeight += MENU_WINDOW_OPEN_STEP;
            }

            if (flag == 2) {
                pWindowInfo->isOpen = 1;
            }

            MenuSetWindow(
                pWindowInfo->index,
                (pWindowInfo->x + (pWindowInfo->width / 2)) - (pWindowInfo->curWidth / 2),
                (pWindowInfo->y + (pWindowInfo->height / 2)) - (pWindowInfo->curHeight / 2),
                pWindowInfo->curWidth,
                pWindowInfo->curHeight,
                pWindowInfo->useDefaultMatrix,
                pWindowInfo->zIndex,
                pWindowInfo->hasScrollBar
            );
        }
    }
}
