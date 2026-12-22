#include "common.h"
#include "main/game.h"
#include "system/memory.h"
#include "system/menu.h"
#include "menu/gear_window.h"
#include "menu/main.h"

// gear hp/maxHp are 32-bit, so their window numbers have five digits
#define MENU_GEAR_HP_DIGIT_COUNT 5

void MenuParseNumberToDigits(u32 number);

void MenuSetWindowScrollBar(u_char index, u_short x, u_short y, u_short width, u_short height);
void MenuInitializeWindowBorderCorners(u_char index, u_short x, u_short y, u_short width, u_short height);
void MenuSetWindowBorderTop(u_char index, u_short x, u_short y, u_short width);
void MenuSetWindowBorderBottom(u_char index, u_short x, u_short y, u_short width, u_short height);
void MenuSetWindowBorderLeft(u_char index, u_short x, u_short y, u_short height);
void MenuSetWindowBorderRight(u_char index, u_short x, u_short y, u_short width, u_short height);
void MenuSetCharacterPortraitPrims(u_char index, u_char characterId, s32 x, s32 y);
void MenuSetCharacterWindowIcons(u_char index, s32 x, s32 y);
void MenuSetCharacterHpDigits(u_char index, u_char characterId, s32 x, s32 y);
void MenuSetCharacterMpDigits(u_char index, u_char characterId, s32 x, s32 y);
void MenuSetCharacterWideNumberDigits(u_char index, u_char characterId, s32 x, s32 y);
void MenuSetCharacterLevelDigits(u_char index, u_char characterId, s32 x, s32 y);
extern s32 g_MenuCharacterIconX[];
extern s32 g_MenuCharacterIconY[];
extern s32 g_MenuGearWindowIconX[];
extern s32 g_MenuGearWindowIconY[];
extern s32 g_MenuCharacterIconTexIds[];
extern s32 g_MenuGearWindowIconTexIds[];
extern s32 g_MenuCharacterHpDigitsX;
extern s32 g_MenuCharacterMpDigitsX;
extern s32 g_MenuCharacterMpDigitsY;
extern s32 g_MenuCharacterMaxMpDigitsX;
extern s32 g_MenuCharacterMaxMpDigitsY;
extern s32 g_MenuCharacterWideNumberDigitsX;
extern s32 g_MenuCharacterWideNumberDigitsY;
extern s32 g_MenuCharacterWideNumber2DigitsX;
extern s32 g_MenuCharacterWideNumber2DigitsY;
extern s32 g_MenuCharacterHpDigitsY;
extern s32 g_MenuCharacterMaxHpDigitsX;
extern s32 g_MenuCharacterMaxHpDigitsY;
extern s32 g_MenuCharacterNumberOrigins;
extern s32 g_MenuCharacterLevelDigitsY;
extern s32 g_MenuCharacterUnk63DigitsX;
extern s32 g_MenuCharacterUnk63DigitsY;
extern u16 g_MenuCharacterPortraitX;
extern u16 g_MenuCharacterPortraitY;
extern s32 g_MenuNameTextureX[];
extern u8 g_MenuNameTextureY[];
extern u16 g_SystemPalette1;
extern u16 g_SystemPalette2;
void MenuSetFt4QuadVertices(POLY_FT4* pPoly, u_short x, u_short y, u_char u, u_char v, s32 width, s32 height);
void MenuInitializePolyFt4(POLY_FT4* pPoly);

void MenuSetQuadVertices(SVECTOR* pVertices, u16 x, u16 y, u16 width, u16 height);
s32 MenuResourceBuildMirroredPolys(MenuResourceDirectory* pDir, u32 index, POLY_FT4* pPrims, s32 context, s32 x, s32 y, s32 scale, s32 mirrorX, s32 mirrorY);
s32 MenuResourceBuildScaledPolys(MenuResourceDirectory* pDir, u32 index, POLY_FT4* pPrims, s32 context, s32 x, s32 y, s32 scale);
void MenuSetGearWindowNamePrims(u_char index, u_char isGear);
void MenuSetCharacterIconPrims(u_char isGear);
void MenuSetGearWindowHpDigits(u_char index, u_char isGear);
void MenuSetGearWindowMpDigits(u_char index, u_char isGear);
void MenuSetGearWindowLevelDigits(u_char index, u_char isGear);
void MenuSetGearWindowWideNumberPrims(u_char index, u_char isGear);
void MenuSetGearWindowWideNumber2Prims(u_char index, u_char isGear);

void MenuSetWindowScrollBar(u_char index, u_short x, u_short y, u_short width, u_short height) {
    MenuWindow* pWindow = g_Menu->windows[index];

    MenuResourceBuildScaledPolys(g_Menu->resources, MENU_TEX_SCROLL_BAR_ORNAMENT,
                  pWindow->polysScrollBarEnds, g_Menu->renderContext, x, y, 0x1000);
    MenuResourceBuildMirroredPolys(g_Menu->resources, MENU_TEX_SCROLL_BAR_ORNAMENT,
                  &pWindow->polysScrollBarEnds[2], g_Menu->renderContext,
                  x, y + height - 8, 0x1000, 0, 1);
    MenuResourceBuildScaledPolys(g_Menu->resources, MENU_TEX_SCROLL_BAR_EMPTY,
                  pWindow->polysScrollBarEmpty, g_Menu->renderContext, x, y + 8, 0x1000);
    MenuSetQuadVertices(pWindow->vertsScrollBarEnds, x, y, 8, 8);
    MenuSetQuadVertices(&pWindow->vertsScrollBarEnds[4], x, y + height, 8, -8);
    MenuSetQuadVertices(pWindow->vertsScrollBarEmpty, x, y + 8, 8, height - 8);
}

void MenuSetPolySemiTransGrey(P_TAG* pTag);
void MenuInitializeWindowBorderCorners(u_char index, u_short x, u_short y, u_short width, u_short height) {
    MenuWindow* pWindow = g_Menu->windows[index];
    u16 left;
    u16 top;
    u16 right;
    u16 bottom;
    s32 i;

    pWindow->borderPrimCount = 0;
    pWindow->borderPrimCount = MenuResourceBuildScaledPolys(g_Menu->resources, MENU_TEX_WINDOW_BORDER_TOP_LEFT,
                                    pWindow->polysWindowBorderCorners,
                                    g_Menu->renderContext, 0, 0, 0x1000)
                    + pWindow->borderPrimCount;
    pWindow->borderPrimCount = MenuResourceBuildScaledPolys(g_Menu->resources, MENU_TEX_WINDOW_BORDER_TOP_RIGHT,
                                    &pWindow->polysWindowBorderCorners[2 * pWindow->borderPrimCount],
                                    g_Menu->renderContext, 0, 0, 0x1000)
                    + pWindow->borderPrimCount;
    pWindow->borderPrimCount = MenuResourceBuildScaledPolys(g_Menu->resources, MENU_TEX_WINDOW_BORDER_BOTTOM_LEFT,
                                    &pWindow->polysWindowBorderCorners[2 * pWindow->borderPrimCount],
                                    g_Menu->renderContext, 0, 0, 0x1000)
                    + pWindow->borderPrimCount;
    pWindow->borderPrimCount = MenuResourceBuildScaledPolys(g_Menu->resources, MENU_TEX_WINDOW_BORDER_BOTTOM_RIGHT,
                                    &pWindow->polysWindowBorderCorners[2 * pWindow->borderPrimCount],
                                    g_Menu->renderContext, 0, 0, 0x1000)
                    + pWindow->borderPrimCount;
    left = x - MENU_WINDOW_BORDER_SIZE;
    top = y + MENU_WINDOW_BORDER_SIZE;
    MenuSetQuadVertices(pWindow->vertsWindowBorderCorners, left, top, 0x10, 0xFFF0);
    right = x + width + MENU_WINDOW_BORDER_SIZE;
    MenuSetQuadVertices(&pWindow->vertsWindowBorderCorners[4], right, top, 0xFFF0, 0xFFF0);
    bottom = y + height - MENU_WINDOW_BORDER_SIZE;
    MenuSetQuadVertices(&pWindow->vertsWindowBorderCorners[8], left, bottom, 0x10, 0x10);
    MenuSetQuadVertices(&pWindow->vertsWindowBorderCorners[12], right, bottom, 0xFFF0, 0x10);
    for (i = 0; i < MENU_WINDOW_BORDER_CORNER_COUNT; i++) {
        MenuSetPolySemiTransGrey((P_TAG*)&pWindow->polysWindowBorderCorners[i * 2 + g_Menu->renderContext]);
    }
}
void MenuSetWindowBorderTop(u_char index, u_short x, u_short y, u_short width) {
    MenuWindow* pWindow = g_Menu->windows[index];
    s32 halfWidth;
    s32 i;

    setUV4(&pWindow->polysWindowBorderTop[g_Menu->renderContext],
           0, 0x84, 7, 0x84,
           0, 0x94, 7, 0x94);
    setUV4(&pWindow->polysWindowBorderTop[g_Menu->renderContext + 2],
           0, 0x84, 7, 0x84,
           0, 0x94, 7, 0x94);
    halfWidth = (width - MENU_WINDOW_BORDER_SIZE * 2) / 2;
    MenuSetQuadVertices(pWindow->vertsWindowBorderTop1, x + MENU_WINDOW_BORDER_SIZE,
                        y - MENU_WINDOW_BORDER_SIZE, halfWidth, 0x10);
    x = halfWidth + MENU_WINDOW_BORDER_SIZE + x;
    MenuSetQuadVertices(pWindow->vertsWindowBorderTop2, x, y - MENU_WINDOW_BORDER_SIZE, halfWidth, 0x10);
    for (i = 0; i < 2; i++) {
        MenuSetPolySemiTransGrey((P_TAG*)&pWindow->polysWindowBorderTop[i * 2 + g_Menu->renderContext]);
    }
}

void MenuSetWindowBorderBottom(u_char index, u_short x, u_short y, u_short width, u_short height) {
    MenuWindow* pWindow = g_Menu->windows[index];
    u16 bottom;
    s32 halfWidth;
    s32 i;

    setUV4(&pWindow->polysWindowBorderBottom[g_Menu->renderContext],
           8, 0x84, 0xF, 0x84,
           8, 0x94, 0xF, 0x94);
    setUV4(&pWindow->polysWindowBorderBottom[g_Menu->renderContext + 2],
           8, 0x84, 0xF, 0x84,
           8, 0x94, 0xF, 0x94);
    bottom = y + height - MENU_WINDOW_BORDER_SIZE;
    halfWidth = (width - MENU_WINDOW_BORDER_SIZE * 2) / 2;
    MenuSetQuadVertices(pWindow->vertsWindowBorderBottom1, x + MENU_WINDOW_BORDER_SIZE, bottom, halfWidth, 0x10);
    x = halfWidth + MENU_WINDOW_BORDER_SIZE + x;
    MenuSetQuadVertices(pWindow->vertsWindowBorderBottom2, x, bottom, halfWidth, 0x10);
    for (i = 0; i < 2; i++) {
        MenuSetPolySemiTransGrey((P_TAG*)&pWindow->polysWindowBorderBottom[i * 2 + g_Menu->renderContext]);
    }
}
void MenuSetWindowBorderLeft(u_char index, u_short x, u_short y, u_short height) {
       MenuWindow* pWindow = g_Menu->windows[index];
       u16 left;
       s32 halfHeight;
       s32 i;
   
       setUV4(&pWindow->polysWindowBorderLeft[g_Menu->renderContext],
              0x10, 0x84, 0x20, 0x84,
              0x10, 0x8B, 0x20, 0x8B);
       setUV4(&pWindow->polysWindowBorderLeft[g_Menu->renderContext + 2],
              0x10, 0x84, 0x20, 0x84,
              0x10, 0x8B, 0x20, 0x8B);
       left = x - 8;
       halfHeight = (height - 0x10) / 2;
       MenuSetQuadVertices(pWindow->vertsWindowBorderLeft1, left, y + 8, 0x10, halfHeight);
       y = halfHeight + 8 + y;
       MenuSetQuadVertices(pWindow->vertsWindowBorderLeft2, left, y, 0x10, halfHeight);
       for (i = 0; i < 2; i++) {
           MenuSetPolySemiTransGrey((P_TAG*)&pWindow->polysWindowBorderLeft[i * 2 + g_Menu->renderContext]);
       }
   }

void MenuSetWindowBorderRight(u_char index, u_short x, u_short y, u_short width, u_short height) {
    MenuWindow* pWindow = g_Menu->windows[index];
    u16 right;
    s32 halfHeight;
    s32 i;

    setUV4(&pWindow->polysWindowBorderRight[g_Menu->renderContext],
           0x10, 0x8C, 0x20, 0x8C,
           0x10, 0x93, 0x20, 0x93);
    setUV4(&pWindow->polysWindowBorderRight[g_Menu->renderContext + 2],
           0x10, 0x8C, 0x20, 0x8C,
           0x10, 0x93, 0x20, 0x93);
    right = x + width - 8;
    halfHeight = (height - 0x10) / 2;
    MenuSetQuadVertices(pWindow->vertsWindowBorderRight1, right, y + 8, 0x10, halfHeight);
    y = halfHeight + 8 + y;
    MenuSetQuadVertices(pWindow->vertsWindowBorderRight2, right, y, 0x10, halfHeight);
    for (i = 0; i < 2; i++) {
        MenuSetPolySemiTransGrey((P_TAG*)&pWindow->polysWindowBorderRight[i * 2 + g_Menu->renderContext]);
    }
}

void MenuSetWindow(u_char index, u_short x, u_short y, u_short width, u_short height,
                   u_char useDefaultMatrix, s32 zIndex, u_char hasScrollBar) {
    MenuWindow* pWindow = g_Menu->windows[index];

    g_Menu->pManager->shouldRenderWindow[index] = 0;
    MenuSetQuadVertices(pWindow->vertsBackground, x, y, width, height);
    MenuInitializeWindowBorderCorners(index, x, y, width, height);
    MenuSetWindowBorderTop(index, x, y, width);
    MenuSetWindowBorderBottom(index, x, y, width, height);
    MenuSetWindowBorderLeft(index, x, y, height);
    MenuSetWindowBorderRight(index, x, y, width, height);
    if (hasScrollBar != 0) {
        MenuSetWindowScrollBar(index, x, y, width, height);
    }
    pWindow->hasScrollBar = hasScrollBar;
    pWindow->useDefaultMatrix = useDefaultMatrix;
    pWindow->zIndex = zIndex;
    pWindow->renderContext = g_Menu->renderContext;
    g_Menu->pManager->shouldRenderWindow[index] = 1;
}
void MenuFreeWindow(u_char index) {
    g_Menu->pManager->shouldRenderWindow[index] = 0;
    g_Menu->pManager->isWindowOpening[index] = 0;
    HeapFree(g_Menu->windows[index]);
    HeapFree(g_Menu->windowParameters[index]);
}
void MenuSetCharacterPortraitPrims(u_char index, u_char characterId, s32 x, s32 y) {
    MenuCharacterWindow* pWindow = g_Menu->characterWindows[index];
    u8* pBase;
    s32 texX;

    MenuResourceBuildScaledPolys(g_Menu->resources, index + MENU_TEX_PORTRAIT_PARTY_MEMBER_1,
                  pWindow->polysPortrait, g_Menu->renderContext, x, y, 0x1000);
    MenuInitializePolyFt4(&pWindow->polysName[g_Menu->renderContext]);
    pWindow->polysName[g_Menu->renderContext].tpage = GetTPage(0, 0, 0x180, 0);
    // The clut store stays byte arithmetic: a POLY_FT4 member access charges the
    // +0x50 of polysName to the address and drops retail's 0x5E displacement.
    pBase = (u8*)pWindow + g_Menu->renderContext * sizeof(POLY_FT4);
    if (g_Menu->pManager->currentCharacterIDs[index] & 1) {
        *(u16*)(pBase + 0x5E) = g_SystemPalette2;
    } else {
        *(u16*)(pBase + 0x5E) = g_SystemPalette1;
    }
    texX = g_MenuNameTextureX[index];
    MenuSetFt4QuadVertices(&pWindow->polysName[g_Menu->renderContext], g_MenuCharacterPortraitX + x,
                           g_MenuCharacterPortraitY + y, ((texX << 1) << 1) & 0xFC, g_MenuNameTextureY[index * 4],
                           0x48, 0xD);
}
void MenuSetCharacterWindowIcons(u_char index, s32 x, s32 y) {
    MenuCharacterWindow* pWindow = g_Menu->characterWindows[index];
    s32 i;

    pWindow->iconsPrimCount = 0;
    for (i = 0; i < MENU_CHARACTER_ICON_COUNT; i++) {
        if (g_MenuCharacterIconTexIds[i] != MENU_RESOURCE_NONE) {
            pWindow->iconsPrimCount += MenuResourceBuildScaledPolys(
                g_Menu->resources,
                g_MenuCharacterIconTexIds[i],
                &pWindow->polysIcons[pWindow->iconsPrimCount * 2],
                g_Menu->renderContext,
                x + g_MenuCharacterIconX[i],
                y + g_MenuCharacterIconY[i],
                0x1000);
        }
    }
}
void MenuSetCharacterHpDigits(u_char index, u_char characterId, s32 x, s32 y) {
    MenuCharacterWindow* pWindow = g_Menu->characterWindows[index];
    s32 i;
    s32 n;

    MenuParseNumberToDigits(g_GameState.characters[characterId].hp);
    pWindow->hpPrimCount = 0;
    for (i = 0; i < MENU_HP_DIGIT_COUNT; i++) {
        if (g_Menu->digits[6 + i] != MENU_DIGIT_NONE) {
            pWindow->hpPrimCount += MenuResourceBuildScaledPolys(
                g_Menu->resources, g_Menu->digits[6 + i],
                &pWindow->polysHp[pWindow->hpPrimCount * 2],
                g_Menu->renderContext, x + g_MenuCharacterHpDigitsX + i * MENU_DIGIT_SPACING,
                y + g_MenuCharacterHpDigitsY, 0x1000);
        }
    }
    i = 0;
    MenuParseNumberToDigits(g_GameState.characters[characterId].maxHp);
    pWindow->maxHpPrimCount = 0;
    n = 0;
    for (; i < MENU_HP_DIGIT_COUNT; ) {
        u8 digit = g_Menu->digits[6 + i++];

        if (digit != MENU_DIGIT_NONE) {
            pWindow->maxHpPrimCount += MenuResourceBuildScaledPolys(
                g_Menu->resources, digit,
                &pWindow->polysMaxHp[pWindow->maxHpPrimCount * 2],
                g_Menu->renderContext, x + g_MenuCharacterMaxHpDigitsX + n * MENU_DIGIT_SPACING,
                y + g_MenuCharacterMaxHpDigitsY, 0x1000);
            n++;
        }
    }
}
void MenuSetCharacterMpDigits(u_char index, u_char characterId, s32 x, s32 y) {
    MenuCharacterWindow* pWindow = g_Menu->characterWindows[index];
    s32 i;
    s32 n;

    MenuParseNumberToDigits(g_GameState.characters[characterId].mp);
    pWindow->mpPrimCount = 0;
    for (i = 0; i < MENU_MP_DIGIT_COUNT; i++) {
        if (g_Menu->digits[7 + i] != MENU_DIGIT_NONE) {
            pWindow->mpPrimCount += MenuResourceBuildScaledPolys(
                g_Menu->resources, g_Menu->digits[7 + i],
                &pWindow->polysMp[pWindow->mpPrimCount * 2],
                g_Menu->renderContext, x + g_MenuCharacterMpDigitsX + i * MENU_DIGIT_SPACING,
                y + g_MenuCharacterMpDigitsY, 0x1000);
        }
    }
    i = 0;
    MenuParseNumberToDigits(g_GameState.characters[characterId].maxMp);
    pWindow->maxMpPrimCount = 0;
    n = 0;
    for (; i < MENU_MP_DIGIT_COUNT; ) {
        u8 digit = g_Menu->digits[7 + i++];

        if (digit != MENU_DIGIT_NONE) {
            pWindow->maxMpPrimCount += MenuResourceBuildScaledPolys(
                g_Menu->resources, digit,
                &pWindow->polysMaxMp[pWindow->maxMpPrimCount * 2],
                g_Menu->renderContext, x + g_MenuCharacterMaxMpDigitsX + n * MENU_DIGIT_SPACING,
                y + g_MenuCharacterMaxMpDigitsY, 0x1000);
            n++;
        }
    }
}
void MenuSetCharacterWideNumberDigits(u_char index, u_char characterId, s32 x, s32 y) {
    MenuCharacterWindow* pWindow = g_Menu->characterWindows[index];
    s32 i;

    MenuParseNumberToDigits(g_GameState.characters[characterId].unk44);
    pWindow->wideNumberPrimCount = 0;
    for (i = 0; i < MENU_WIDE_NUMBER_DIGIT_COUNT; i++) {
        if (g_Menu->digits[2 + i] != MENU_DIGIT_NONE) {
            pWindow->wideNumberPrimCount += MenuResourceBuildScaledPolys(
                g_Menu->resources, g_Menu->digits[2 + i],
                &pWindow->polysWideNumber[pWindow->wideNumberPrimCount * 2],
                g_Menu->renderContext, x + g_MenuCharacterWideNumberDigitsX + i * MENU_DIGIT_SPACING,
                y + g_MenuCharacterWideNumberDigitsY, 0x1000);
        }
    }
    MenuParseNumberToDigits(g_GameState.characters[characterId].unk48);
    pWindow->wideNumber2PrimCount = 0;
    for (i = 0; i < MENU_WIDE_NUMBER_DIGIT_COUNT; i++) {
        if (g_Menu->digits[2 + i] != MENU_DIGIT_NONE) {
            pWindow->wideNumber2PrimCount += MenuResourceBuildScaledPolys(
                g_Menu->resources, g_Menu->digits[2 + i],
                &pWindow->polysWideNumber2[pWindow->wideNumber2PrimCount * 2],
                g_Menu->renderContext, x + g_MenuCharacterWideNumber2DigitsX + i * MENU_DIGIT_SPACING,
                y + g_MenuCharacterWideNumber2DigitsY, 0x1000);
        }
    }
}
void MenuSetCharacterLevelDigits(u_char index, u_char characterId, s32 x, s32 y) {
    MenuCharacterWindow* pWindow = g_Menu->characterWindows[index];
    s32 i;

    MenuParseNumberToDigits(g_GameState.characters[characterId].level);
    pWindow->levelPrimCount = 0;
    for (i = 0; i < MENU_LEVEL_DIGIT_COUNT; i++) {
        if (g_Menu->digits[6 + i] != MENU_DIGIT_NONE) {
            pWindow->levelPrimCount += MenuResourceBuildScaledPolys(
                g_Menu->resources, g_Menu->digits[6 + i],
                &pWindow->polysLevel[pWindow->levelPrimCount * 2],
                g_Menu->renderContext, x + g_MenuCharacterNumberOrigins + i * MENU_DIGIT_SPACING, y + g_MenuCharacterLevelDigitsY,
                0x1000);
        }
    }
    MenuParseNumberToDigits(g_GameState.characters[characterId].unk63);
    pWindow->unk63DigitsPrimCount = 0;
    for (i = 0; i < MENU_LEVEL_DIGIT_COUNT; i++) {
        if (g_Menu->digits[6 + i] != MENU_DIGIT_NONE) {
            pWindow->unk63DigitsPrimCount += MenuResourceBuildScaledPolys(
                g_Menu->resources, g_Menu->digits[6 + i],
                &pWindow->polysUnk63Digits[pWindow->unk63DigitsPrimCount * 2],
                g_Menu->renderContext, x + g_MenuCharacterUnk63DigitsX + i * MENU_DIGIT_SPACING, y + g_MenuCharacterUnk63DigitsY,
                0x1000);
        }
    }
    for (i = 0; i < pWindow->unk63DigitsPrimCount; i++) {
        SetShadeTex(&pWindow->polysUnk63Digits[i * 2 + g_Menu->renderContext], 0);
        setRGB0(&pWindow->polysUnk63Digits[i * 2 + g_Menu->renderContext], 0, 0x80, 0);
    }
}

void MenuSetCharacterWindowContents(u_char index, u_char characterId) {
    MenuCharacterWindow* pWindow;
    s32 x;
    s32 y;

    if (index == CHARACTER_ID_NONE) {
        return;
    }
    pWindow = g_Menu->characterWindows[index];
    x = g_Menu->windowTweens[index].offsetX / 256 + g_Menu->windowTweens[index].startX;
    y = g_Menu->windowTweens[index].offsetY / 256 + g_Menu->windowTweens[index].startY;
    MenuSetCharacterPortraitPrims(index, characterId, x, y);
    MenuSetCharacterWindowIcons(index, x, y);
    MenuSetCharacterHpDigits(index, characterId, x, y);
    MenuSetCharacterMpDigits(index, characterId, x, y);
    MenuSetCharacterWideNumberDigits(index, characterId, x, y);
    MenuSetCharacterLevelDigits(index, characterId, x, y);
    g_Menu->pManager->shouldRenderCharacterWindows[index] = 1;
    pWindow->renderContext = g_Menu->renderContext;
}
// Gold window prims (g_Menu->pGoldWindow): the nine digit quads, the 'G' glyph quad
// per render context and the digit count the quads are packed from.
typedef struct {
    /* 0x000 */ POLY_FT4 digitPrims[18]; // two per digit, one per render context
    /* 0x2D0 */ POLY_FT4 glyphPrims[2]; // one per render context, added by MenuAddGoldAndPlayTimePrims
    /* 0x320 */ s32 digitPrimCount;
    /* 0x324 */ u_char renderContext;
} MenuGoldWindow; // Size: 0x328
#define MENU_GEAR_FUEL_DIGIT_COUNT 4

// x pixels one gear window row takes: the window's width grows by it per row, and a
// row's number, name and portrait start that much further left than the row before
#define MENU_GEAR_ROW_WIDTH 24

// the icon texture id tables hold one entry per slot of the character's icon strip
#define MENU_ICON_TEXTURE_COUNT 24
#define MENU_ICON_NONE 0xFFFF

// the 'G' glyph drawn after the gold amount
#define MENU_TEX_GOLD_GLYPH 0x10

// the play time is HHH:MM:SS, so the minutes start at digit slot 3 of
// g_Menu->playTimeDigitIds and the seconds at slot 5
#define MENU_PLAY_TIME_MINUTES_INDEX 3
#define MENU_PLAY_TIME_SECONDS_INDEX 5

#define GOLD_WINDOW ((MenuGoldWindow*)g_Menu->pGoldWindow)

void MenuSetGoldDigits(s32 x, s32 y) {
    s32 i;

    MenuParseNumberToDigits(g_GameState.gold);
    GOLD_WINDOW->digitPrimCount = 0;
    for (i = 0; i < MENU_MAX_DIGITS; i++) {
        if (g_Menu->digits[i] != MENU_DIGIT_NONE) {
            GOLD_WINDOW->digitPrimCount += MenuResourceBuildScaledPolys(
                g_Menu->resources, g_Menu->digits[i], &GOLD_WINDOW->digitPrims[GOLD_WINDOW->digitPrimCount * 2],
                g_Menu->renderContext, x + i * MENU_DIGIT_SPACING, y, 0x1000);
        }
    }
    MenuResourceBuildScaledPolys(g_Menu->resources, MENU_TEX_GOLD_GLYPH, GOLD_WINDOW->glyphPrims, g_Menu->renderContext, x + 0x50, y,
                  0x1000);
    g_Menu->pManager->goldDigitsActive = 1;
    GOLD_WINDOW->renderContext = g_Menu->renderContext;
}
void MenuSetPlayTimeDigitPrims(s32 x, s32 y) {
    s32 i;

    // Hours, minutes and seconds, each with its own x spacing.
    for (i = 0; i < MENU_PLAY_TIME_MINUTES_INDEX; i++) {
        MenuResourceBuildScaledPolys(g_Menu->resources, g_Menu->playTimeDigitIds[i], g_Menu->pPlayTimeDigits->polys[i],
                      g_Menu->renderContext, x + i * MENU_DIGIT_SPACING, y, 0x1000);
    }
    for (i = MENU_PLAY_TIME_MINUTES_INDEX; i < MENU_PLAY_TIME_SECONDS_INDEX; i++) {
        MenuResourceBuildScaledPolys(g_Menu->resources, g_Menu->playTimeDigitIds[i], g_Menu->pPlayTimeDigits->polys[i],
                      g_Menu->renderContext, x + i * MENU_DIGIT_SPACING + MENU_DIGIT_SPACING, y, 0x1000);
    }
    for (i = MENU_PLAY_TIME_SECONDS_INDEX; i < (s32)ARRAY_COUNT(g_Menu->playTimeDigitIds); i++) {
        MenuResourceBuildScaledPolys(g_Menu->resources, g_Menu->playTimeDigitIds[i], g_Menu->pPlayTimeDigits->polys[i],
                      g_Menu->renderContext, x + i * MENU_DIGIT_SPACING + MENU_DIGIT_SPACING * 2, y, 0x1000);
    }
    MenuResourceBuildScaledPolys(g_Menu->resources, MENU_TEX_PLAY_TIME_COLON, g_Menu->pPlayTimeDigits->polys[7],
                  g_Menu->renderContext, x + MENU_DIGIT_SPACING * 3, y, 0x1000);
    MenuResourceBuildScaledPolys(g_Menu->resources, MENU_TEX_PLAY_TIME_COLON, g_Menu->pPlayTimeDigits->polys[9],
                  g_Menu->renderContext, x + MENU_DIGIT_SPACING * 6, y, 0x1000);
    g_Menu->pPlayTimeDigits->renderContext = g_Menu->renderContext;
}
void MenuSetGearWindowNamePrims(u_char index, u_char isGear) {
    s32 rowOffset = isGear ? MENU_GEAR_ROW_WIDTH : 0;
    POLY_FT4* pPrim;
    s32 texX;
    u16 width;

    MenuResourceBuildScaledPolys(g_Menu->resources, index + MENU_TEX_PORTRAIT_PARTY_MEMBER_1, GEAR_PRIMS->portraitPrims,
                  g_Menu->renderContext, MENU_GEAR_ROW_WIDTH - rowOffset, 0xE, 0x1000);
    MenuSetQuadVertices(GEAR_PRIMS->portraitVerts, GEAR_PRIMS->portraitPrims[g_Menu->renderContext].x0,
                        GEAR_PRIMS->portraitPrims[g_Menu->renderContext].y0, 0x30, 0x30);
    MenuInitializePolyFt4(&GEAR_PRIMS->namePrims[g_Menu->renderContext]);
    GEAR_PRIMS->namePrims[g_Menu->renderContext].tpage = GetTPage(0, 0, 0x180, 0);
    if (isGear == 0) {
        GEAR_PRIMS->namePrims[g_Menu->renderContext].clut = (g_Menu->pManager->currentCharacterIDs[index] & 1) ? g_SystemPalette2 : g_SystemPalette1;
    } else {
        GEAR_PRIMS->namePrims[g_Menu->renderContext].clut = ((g_GameState.characters[g_Menu->pManager->currentCharacterIDs[index]].gearId + 0xB) & 1) ? g_SystemPalette2 : g_SystemPalette1;
    }
    width = MENU_GEAR_ROW_WIDTH * isGear + 0x48;
    texX = g_MenuNameTextureX[3 * isGear + index];
    MenuSetFt4QuadVertices(&GEAR_PRIMS->namePrims[g_Menu->renderContext], 0, 0, (texX << 2) & 0xFC,
                           g_MenuNameTextureY[(3 * isGear + index) * 4], width, FONT_LETTER_HEIGHT);
    MenuSetQuadVertices(GEAR_PRIMS->nameVerts, g_MenuGearWindowNameX - rowOffset, g_MenuGearWindowNameY, width, FONT_LETTER_HEIGHT);
}
void MenuSetCharacterIconPrims(u_char isGear) {
    s32 i;

    GEAR_PRIMS->iconPrimCount = 0;
    for (i = 0; i < MENU_ICON_TEXTURE_COUNT; i++) {
        if (g_MenuGearWindowIconTexIds[isGear * MENU_ICON_TEXTURE_COUNT + i] != MENU_ICON_NONE) {
            GEAR_PRIMS->iconPrimCount += MenuResourceBuildScaledPolys(
                g_Menu->resources, g_MenuGearWindowIconTexIds[isGear * MENU_ICON_TEXTURE_COUNT + i],
                &GEAR_PRIMS->iconPrims[GEAR_PRIMS->iconPrimCount * 2], g_Menu->renderContext,
                g_MenuGearWindowIconX[isGear * MENU_ICON_TEXTURE_COUNT + i],
                g_MenuGearWindowIconY[isGear * MENU_ICON_TEXTURE_COUNT + i], 0x1000);
        }
    }
    for (i = 0; i < GEAR_PRIMS->iconPrimCount; i++) {
        MenuSetQuadVertices(GEAR_PRIMS->iconVerts[i], GEAR_PRIMS->iconPrims[i * 2 + g_Menu->renderContext].x0,
                            GEAR_PRIMS->iconPrims[i * 2 + g_Menu->renderContext].y0,
                            GEAR_PRIMS->iconPrims[i * 2 + g_Menu->renderContext].x1 -
                                GEAR_PRIMS->iconPrims[i * 2 + g_Menu->renderContext].x0,
                            GEAR_PRIMS->iconPrims[i * 2 + g_Menu->renderContext].y3 -
                                GEAR_PRIMS->iconPrims[i * 2 + g_Menu->renderContext].y0);
    }
}
extern s32 g_MenuGearWindowHpX;
extern s32 g_MenuGearWindowHpY;
extern s32 g_MenuGearWindowMaxHpX;
extern s32 g_MenuGearWindowMaxHpY;

// The character (3 digits) or gear (5 digits) hp and maxHp window numbers: two
// digit-prim passes and the quad pass that grows each prim to its glyph box.
void MenuSetGearWindowHpDigits(u_char index, u_char isGear) {
    s32 count;
    s32 digitOffset;
    s32 x;
    s32 i;

    if (isGear == 0) {
        count = MENU_HP_DIGIT_COUNT;
        digitOffset = MENU_MAX_DIGITS - count;
        x = g_MenuGearWindowHpX;
        MenuParseNumberToDigits(g_GameState.characters[g_Menu->pManager->currentCharacterIDs[index]].hp);
    } else {
        count = MENU_GEAR_HP_DIGIT_COUNT;
        digitOffset = MENU_MAX_DIGITS - count;
        x = g_MenuGearWindowHpX + 8;
        MenuParseNumberToDigits(
            g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[index]].gearId].hp);
    }
    GEAR_PRIMS->hpPrimCount = 0;
    for (i = 0; i < count; i++) {
        if (g_Menu->digits[digitOffset + i] != MENU_DIGIT_NONE) {
            GEAR_PRIMS->hpPrimCount += MenuResourceBuildScaledPolys(
                g_Menu->resources, g_Menu->digits[digitOffset + i],
                &GEAR_PRIMS->hpPrims[GEAR_PRIMS->hpPrimCount * 2], g_Menu->renderContext,
                x + i * MENU_DIGIT_SPACING - isGear * MENU_GEAR_ROW_WIDTH, g_MenuGearWindowHpY, 0x1000);
        }
    }
    for (i = 0; i < GEAR_PRIMS->hpPrimCount; i++) {
        MenuSetQuadVertices(GEAR_PRIMS->hpVerts[i], GEAR_PRIMS->hpPrims[i * 2 + g_Menu->renderContext].x0,
                            GEAR_PRIMS->hpPrims[i * 2 + g_Menu->renderContext].y0,
                            GEAR_PRIMS->hpPrims[i * 2 + g_Menu->renderContext].x1 -
                                GEAR_PRIMS->hpPrims[i * 2 + g_Menu->renderContext].x0,
                            GEAR_PRIMS->hpPrims[i * 2 + g_Menu->renderContext].y3 -
                                GEAR_PRIMS->hpPrims[i * 2 + g_Menu->renderContext].y0);
    }

    if (isGear == 0) {
        MenuParseNumberToDigits(g_GameState.characters[g_Menu->pManager->currentCharacterIDs[index]].maxHp);
        x = g_MenuGearWindowMaxHpX;
    } else {
        MenuParseNumberToDigits(
            g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[index]].gearId].maxHp);
        x = g_MenuGearWindowMaxHpX - 0x20;
    }
    GEAR_PRIMS->maxHpPrimCount = 0;
    for (i = 0; i < count; i++) {
        if (g_Menu->digits[digitOffset + i] != MENU_DIGIT_NONE) {
            GEAR_PRIMS->maxHpPrimCount += MenuResourceBuildScaledPolys(
                g_Menu->resources, g_Menu->digits[digitOffset + i],
                &GEAR_PRIMS->maxHpPrims[GEAR_PRIMS->maxHpPrimCount * 2], g_Menu->renderContext,
                x - isGear * MENU_GEAR_ROW_WIDTH, isGear * 8 + g_MenuGearWindowMaxHpY, 0x1000);
            x += MENU_DIGIT_SPACING;
        }
    }
    for (i = 0; i < GEAR_PRIMS->maxHpPrimCount; i++) {
        MenuSetQuadVertices(GEAR_PRIMS->maxHpVerts[i], GEAR_PRIMS->maxHpPrims[i * 2 + g_Menu->renderContext].x0,
                            GEAR_PRIMS->maxHpPrims[i * 2 + g_Menu->renderContext].y0,
                            GEAR_PRIMS->maxHpPrims[i * 2 + g_Menu->renderContext].x1 -
                                GEAR_PRIMS->maxHpPrims[i * 2 + g_Menu->renderContext].x0,
                            GEAR_PRIMS->maxHpPrims[i * 2 + g_Menu->renderContext].y3 -
                                GEAR_PRIMS->maxHpPrims[i * 2 + g_Menu->renderContext].y0);
    }
}

// The gear window's mp (character: two digits) or fuel (gear: four digits) numbers:
// the same two digit-prim passes and quad pass as the stat numbers above.
void MenuSetGearWindowMpDigits(u_char index, u_char isGear) {
    s32 count;
    s32 digitOffset;
    s32 x;
    s32 y;
    s32 i;

    if (isGear == 0) {
        count = MENU_MP_DIGIT_COUNT;
        digitOffset = MENU_MAX_DIGITS - count;
        x = g_MenuGearWindowMpX;
        y = g_MenuGearWindowMpY;
        MenuParseNumberToDigits(g_GameState.characters[g_Menu->pManager->currentCharacterIDs[index]].mp);
    } else {
        count = MENU_GEAR_FUEL_DIGIT_COUNT;
        digitOffset = MENU_MAX_DIGITS - count;
        x = g_MenuGearWindowMpX;
        y = g_MenuGearWindowMpY + 8;
        MenuParseNumberToDigits(
            g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[index]].gearId].fuel);
    }
    GEAR_PRIMS->mpPrimCount = 0;
    for (i = 0; i < count; i++) {
        if (g_Menu->digits[digitOffset + i] != MENU_DIGIT_NONE) {
            GEAR_PRIMS->mpPrimCount += MenuResourceBuildScaledPolys(
                g_Menu->resources, g_Menu->digits[digitOffset + i],
                &GEAR_PRIMS->mpPrims[GEAR_PRIMS->mpPrimCount * 2], g_Menu->renderContext,
                x + i * MENU_DIGIT_SPACING - isGear * MENU_GEAR_ROW_WIDTH, y, 0x1000);
        }
    }
    for (i = 0; i < GEAR_PRIMS->mpPrimCount; i++) {
        MenuSetQuadVertices(GEAR_PRIMS->mpVerts[i], GEAR_PRIMS->mpPrims[i * 2 + g_Menu->renderContext].x0,
                            GEAR_PRIMS->mpPrims[i * 2 + g_Menu->renderContext].y0,
                            GEAR_PRIMS->mpPrims[i * 2 + g_Menu->renderContext].x1 -
                                GEAR_PRIMS->mpPrims[i * 2 + g_Menu->renderContext].x0,
                            GEAR_PRIMS->mpPrims[i * 2 + g_Menu->renderContext].y3 -
                                GEAR_PRIMS->mpPrims[i * 2 + g_Menu->renderContext].y0);
    }

    if (isGear == 0) {
        MenuParseNumberToDigits(g_GameState.characters[g_Menu->pManager->currentCharacterIDs[index]].maxMp);
        x = g_MenuGearWindowMaxMpX;
        y = g_MenuGearWindowMaxMpY;
    } else {
        MenuParseNumberToDigits(
            g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[index]].gearId].maxFuel);
        x = g_MenuGearWindowMaxMpX - 0x20;
        y = g_MenuGearWindowMaxMpY + 0x10;
    }
    GEAR_PRIMS->maxMpPrimCount = 0;
    for (i = 0; i < count; i++) {
        if (g_Menu->digits[digitOffset + i] != MENU_DIGIT_NONE) {
            GEAR_PRIMS->maxMpPrimCount += MenuResourceBuildScaledPolys(
                g_Menu->resources, g_Menu->digits[digitOffset + i],
                &GEAR_PRIMS->maxMpPrims[GEAR_PRIMS->maxMpPrimCount * 2], g_Menu->renderContext,
                x - isGear * MENU_GEAR_ROW_WIDTH, y, 0x1000);
            x += MENU_DIGIT_SPACING;
        }
    }
    for (i = 0; i < GEAR_PRIMS->maxMpPrimCount; i++) {
        MenuSetQuadVertices(GEAR_PRIMS->maxMpVerts[i], GEAR_PRIMS->maxMpPrims[i * 2 + g_Menu->renderContext].x0,
                            GEAR_PRIMS->maxMpPrims[i * 2 + g_Menu->renderContext].y0,
                            GEAR_PRIMS->maxMpPrims[i * 2 + g_Menu->renderContext].x1 -
                                GEAR_PRIMS->maxMpPrims[i * 2 + g_Menu->renderContext].x0,
                            GEAR_PRIMS->maxMpPrims[i * 2 + g_Menu->renderContext].y3 -
                                GEAR_PRIMS->maxMpPrims[i * 2 + g_Menu->renderContext].y0);
    }
}
extern s32 g_MenuGearWindowLevelX;
extern s32 g_MenuGearWindowLevelY;
extern s32 g_MenuGearWindowUnk63X;
extern s32 g_MenuGearWindowUnk63Y;

// The gear window's level number and the character's unk63: both are parsed into the
// same g_Menu->digits[6..8] slots and drawn as three digits, then every prim each
// number produced is grown to its glyph box.
void MenuSetGearWindowLevelDigits(u_char index, u_char isGear) {
    s32 i;

    MenuParseNumberToDigits(g_GameState.characters[g_Menu->pManager->currentCharacterIDs[index]].level);
    GEAR_PRIMS->levelPrimCount = 0;
    for (i = 0; i < MENU_LEVEL_DIGIT_COUNT; i++) {
        if (g_Menu->digits[6 + i] != MENU_DIGIT_NONE) {
            GEAR_PRIMS->levelPrimCount += MenuResourceBuildScaledPolys(
                g_Menu->resources, g_Menu->digits[6 + i],
                &GEAR_PRIMS->levelPrims[GEAR_PRIMS->levelPrimCount * 2], g_Menu->renderContext,
                g_MenuGearWindowLevelX + i * MENU_DIGIT_SPACING - isGear * MENU_GEAR_ROW_WIDTH, g_MenuGearWindowLevelY, 0x1000);
        }
    }
    for (i = 0; i < GEAR_PRIMS->levelPrimCount; i++) {
        MenuSetQuadVertices(GEAR_PRIMS->levelVerts[i], GEAR_PRIMS->levelPrims[i * 2 + g_Menu->renderContext].x0,
                            GEAR_PRIMS->levelPrims[i * 2 + g_Menu->renderContext].y0,
                            GEAR_PRIMS->levelPrims[i * 2 + g_Menu->renderContext].x1 -
                                GEAR_PRIMS->levelPrims[i * 2 + g_Menu->renderContext].x0,
                            GEAR_PRIMS->levelPrims[i * 2 + g_Menu->renderContext].y3 -
                                GEAR_PRIMS->levelPrims[i * 2 + g_Menu->renderContext].y0);
    }

    MenuParseNumberToDigits(g_GameState.characters[g_Menu->pManager->currentCharacterIDs[index]].unk63);
    GEAR_PRIMS->unk63PrimCount = 0;
    for (i = 0; i < MENU_LEVEL_DIGIT_COUNT; i++) {
        if (g_Menu->digits[6 + i] != MENU_DIGIT_NONE) {
            GEAR_PRIMS->unk63PrimCount += MenuResourceBuildScaledPolys(
                g_Menu->resources, g_Menu->digits[6 + i],
                &GEAR_PRIMS->unk63Prims[GEAR_PRIMS->unk63PrimCount * 2], g_Menu->renderContext,
                g_MenuGearWindowUnk63X + i * MENU_DIGIT_SPACING - isGear * MENU_GEAR_ROW_WIDTH, g_MenuGearWindowUnk63Y, 0x1000);
        }
    }
    for (i = 0; i < GEAR_PRIMS->unk63PrimCount; i++) {
        SetShadeTex(&GEAR_PRIMS->unk63Prims[i * 2 + g_Menu->renderContext], 0);
        setRGB0(&GEAR_PRIMS->unk63Prims[i * 2 + g_Menu->renderContext], 0, 0x80, 0);
        MenuSetQuadVertices(GEAR_PRIMS->unk63Verts[i], GEAR_PRIMS->unk63Prims[i * 2 + g_Menu->renderContext].x0,
                            GEAR_PRIMS->unk63Prims[i * 2 + g_Menu->renderContext].y0,
                            GEAR_PRIMS->unk63Prims[i * 2 + g_Menu->renderContext].x1 -
                                GEAR_PRIMS->unk63Prims[i * 2 + g_Menu->renderContext].x0,
                            GEAR_PRIMS->unk63Prims[i * 2 + g_Menu->renderContext].y3 -
                                GEAR_PRIMS->unk63Prims[i * 2 + g_Menu->renderContext].y0);
    }
}
extern s32 g_MenuGearWindowWideNumberX;
extern s32 g_MenuGearWindowWideNumberY;
extern s32 g_MenuGearWindowWideNumber2X;
extern s32 g_MenuGearWindowWideNumber2Y;
extern s32 g_MenuGearWindowWideNumber3X;
extern s32 g_MenuGearWindowWideNumber3Y;
extern s32 g_MenuGearWindowWideNumber4X;
extern s32 g_MenuGearWindowWideNumber4Y;
// The gear window's two stat numbers (unk3C, unk40 of the character): each is
// drawn as up to eight digits, then every prim it produced is grown to its glyph box.
void MenuSetGearWindowWideNumberPrims(u_char index, u_char isGear) {
    s32 offset;
    s32 i;

    MenuParseNumberToDigits(g_GameState.characters[g_Menu->pManager->currentCharacterIDs[index]].unk3C);
    offset = isGear * MENU_GEAR_ROW_WIDTH;
    GEAR_PRIMS->wideNumberPrimCount = 0;
    for (i = 0; i < MENU_MAX_DIGITS - 1; i++) {
        if (g_Menu->digits[1 + i] != MENU_DIGIT_NONE) {
            GEAR_PRIMS->wideNumberPrimCount += MenuResourceBuildScaledPolys(
                g_Menu->resources, g_Menu->digits[1 + i],
                &GEAR_PRIMS->wideNumberPrims[GEAR_PRIMS->wideNumberPrimCount * 2], g_Menu->renderContext,
                g_MenuGearWindowWideNumberX + i * MENU_DIGIT_SPACING - offset, g_MenuGearWindowWideNumberY, 0x1000);
        }
    }
    for (i = 0; i < GEAR_PRIMS->wideNumberPrimCount; i++) {
        MenuSetQuadVertices(GEAR_PRIMS->wideNumberVerts[i], GEAR_PRIMS->wideNumberPrims[i * 2 + g_Menu->renderContext].x0,
                            GEAR_PRIMS->wideNumberPrims[i * 2 + g_Menu->renderContext].y0,
                            GEAR_PRIMS->wideNumberPrims[i * 2 + g_Menu->renderContext].x1 -
                                GEAR_PRIMS->wideNumberPrims[i * 2 + g_Menu->renderContext].x0,
                            GEAR_PRIMS->wideNumberPrims[i * 2 + g_Menu->renderContext].y3 -
                                GEAR_PRIMS->wideNumberPrims[i * 2 + g_Menu->renderContext].y0);
    }

    MenuParseNumberToDigits(g_GameState.characters[g_Menu->pManager->currentCharacterIDs[index]].unk40);
    offset = isGear * MENU_GEAR_ROW_WIDTH;
    GEAR_PRIMS->wideNumber2PrimCount = 0;
    for (i = 0; i < MENU_MAX_DIGITS - 1; i++) {
        if (g_Menu->digits[1 + i] != MENU_DIGIT_NONE) {
            GEAR_PRIMS->wideNumber2PrimCount += MenuResourceBuildScaledPolys(
                g_Menu->resources, g_Menu->digits[1 + i],
                &GEAR_PRIMS->wideNumber2Prims[GEAR_PRIMS->wideNumber2PrimCount * 2], g_Menu->renderContext,
                g_MenuGearWindowWideNumber2X + i * MENU_DIGIT_SPACING - offset, g_MenuGearWindowWideNumber2Y, 0x1000);
        }
    }
    for (i = 0; i < GEAR_PRIMS->wideNumber2PrimCount; i++) {
        MenuSetQuadVertices(GEAR_PRIMS->wideNumber2Verts[i], GEAR_PRIMS->wideNumber2Prims[i * 2 + g_Menu->renderContext].x0,
                            GEAR_PRIMS->wideNumber2Prims[i * 2 + g_Menu->renderContext].y0,
                            GEAR_PRIMS->wideNumber2Prims[i * 2 + g_Menu->renderContext].x1 -
                                GEAR_PRIMS->wideNumber2Prims[i * 2 + g_Menu->renderContext].x0,
                            GEAR_PRIMS->wideNumber2Prims[i * 2 + g_Menu->renderContext].y3 -
                                GEAR_PRIMS->wideNumber2Prims[i * 2 + g_Menu->renderContext].y0);
    }
}
void MenuSetGearWindowWideNumber2Prims(u_char index, u_char isGear) {
    s32 offset;
    s32 i;

    MenuParseNumberToDigits(g_GameState.characters[g_Menu->pManager->currentCharacterIDs[index]].unk44);
    offset = isGear * MENU_GEAR_ROW_WIDTH;
    GEAR_PRIMS->wideNumber3PrimCount = 0;
    for (i = 0; i < MENU_WIDE_NUMBER_DIGIT_COUNT; i++) {
        if (g_Menu->digits[2 + i] != MENU_DIGIT_NONE) {
            GEAR_PRIMS->wideNumber3PrimCount += MenuResourceBuildScaledPolys(
                g_Menu->resources, g_Menu->digits[2 + i],
                &GEAR_PRIMS->wideNumber3Prims[GEAR_PRIMS->wideNumber3PrimCount * 2], g_Menu->renderContext,
                g_MenuGearWindowWideNumber3X + i * MENU_DIGIT_SPACING - offset, g_MenuGearWindowWideNumber3Y, 0x1000);
        }
    }
    for (i = 0; i < GEAR_PRIMS->wideNumber3PrimCount; i++) {
        MenuSetQuadVertices(GEAR_PRIMS->wideNumber3Verts[i], GEAR_PRIMS->wideNumber3Prims[i * 2 + g_Menu->renderContext].x0,
                            GEAR_PRIMS->wideNumber3Prims[i * 2 + g_Menu->renderContext].y0,
                            GEAR_PRIMS->wideNumber3Prims[i * 2 + g_Menu->renderContext].x1 -
                                GEAR_PRIMS->wideNumber3Prims[i * 2 + g_Menu->renderContext].x0,
                            GEAR_PRIMS->wideNumber3Prims[i * 2 + g_Menu->renderContext].y3 -
                                GEAR_PRIMS->wideNumber3Prims[i * 2 + g_Menu->renderContext].y0);
    }

    MenuParseNumberToDigits(g_GameState.characters[g_Menu->pManager->currentCharacterIDs[index]].unk48);
    offset = isGear * MENU_GEAR_ROW_WIDTH;
    GEAR_PRIMS->wideNumber4PrimCount = 0;
    for (i = 0; i < MENU_WIDE_NUMBER_DIGIT_COUNT; i++) {
        if (g_Menu->digits[2 + i] != MENU_DIGIT_NONE) {
            GEAR_PRIMS->wideNumber4PrimCount += MenuResourceBuildScaledPolys(
                g_Menu->resources, g_Menu->digits[2 + i],
                &GEAR_PRIMS->wideNumber4Prims[GEAR_PRIMS->wideNumber4PrimCount * 2], g_Menu->renderContext,
                g_MenuGearWindowWideNumber4X + i * MENU_DIGIT_SPACING - offset, g_MenuGearWindowWideNumber4Y, 0x1000);
        }
    }
    for (i = 0; i < GEAR_PRIMS->wideNumber4PrimCount; i++) {
        MenuSetQuadVertices(GEAR_PRIMS->wideNumber4Verts[i], GEAR_PRIMS->wideNumber4Prims[i * 2 + g_Menu->renderContext].x0,
                            GEAR_PRIMS->wideNumber4Prims[i * 2 + g_Menu->renderContext].y0,
                            GEAR_PRIMS->wideNumber4Prims[i * 2 + g_Menu->renderContext].x1 -
                                GEAR_PRIMS->wideNumber4Prims[i * 2 + g_Menu->renderContext].x0,
                            GEAR_PRIMS->wideNumber4Prims[i * 2 + g_Menu->renderContext].y3 -
                                GEAR_PRIMS->wideNumber4Prims[i * 2 + g_Menu->renderContext].y0);
    }
}

// Draws one number into the gear window: for a character (isGear 0) body weight in kilograms and
// tenths, converted to pounds, for a gear the gear's weight.
void MenuSetGearWindowWeightDigits(u_char index, u_char isGear) {
    u16 tensDigit;
    u16 scaled;
    u16 hundreds;
    s32 remainder;
    s32 count;
    s32 digitOffset;
    s32 x;
    s32 i;

    if (isGear == 0) {
        s32 characterOffset = g_Menu->pManager->currentCharacterIDs[index] * sizeof(GameCharacter);

        // tensDigit holds the stat fraction first; retail's register order needs the reuse.
        tensDigit = *(u8*)((u8*)&g_GameState + 0x2E5 + characterOffset);
        scaled = ((*(u8*)((u8*)&g_GameState + 0x2E4 + characterOffset) +
                   *(u8*)((u8*)&g_GameState + 0x2E3 + characterOffset)) *
                      10 +
                  tensDigit) *
                 22;
        hundreds = scaled / 100;
        remainder = scaled - hundreds * 100;
        count = 3;
        digitOffset = 6;
        tensDigit = remainder / 10;
        MenuParseNumberToDigits(hundreds);
        x = g_MenuGearWindowWeightX;
    } else {
        MenuParseNumberToDigits(g_GameState.gears[*(u8*)((u8*)&g_GameState + 0x30C +
                                                         g_Menu->pManager->currentCharacterIDs[index] *
                                                             sizeof(GameCharacter))]
                                    .weight);
        count = 5;
        digitOffset = 4;
        x = g_MenuGearWindowWeightX + 8;
    }
    GEAR_PRIMS->digitPrimCount = 0;
    for (i = 0; i < count; i++) {
        if (g_Menu->digits[digitOffset + i] != MENU_DIGIT_NONE) {
            GEAR_PRIMS->digitPrimCount +=
                MenuResourceBuildScaledPolys(g_Menu->resources, g_Menu->digits[digitOffset + i],
                              &GEAR_PRIMS->digitPrims[GEAR_PRIMS->digitPrimCount * 2], g_Menu->renderContext,
                              x + i * MENU_DIGIT_SPACING - isGear * 24, isGear * 8 + g_MenuGearWindowWeightY, 0x1000);
        }
    }
    if (isGear == 0) {
        GEAR_PRIMS->digitPrimCount +=
            MenuResourceBuildScaledPolys(g_Menu->resources, tensDigit, &GEAR_PRIMS->digitPrims[GEAR_PRIMS->digitPrimCount * 2],
                          g_Menu->renderContext, g_MenuGearWindowWeightX + 0x20, g_MenuGearWindowWeightY, 0x1000);
    }
    for (i = 0; i < GEAR_PRIMS->digitPrimCount; i++) {
        MenuSetQuadVertices(GEAR_PRIMS->digitVerts[i], GEAR_PRIMS->digitPrims[i * 2 + g_Menu->renderContext].x0,
                            GEAR_PRIMS->digitPrims[i * 2 + g_Menu->renderContext].y0,
                            GEAR_PRIMS->digitPrims[i * 2 + g_Menu->renderContext].x1 -
                                GEAR_PRIMS->digitPrims[i * 2 + g_Menu->renderContext].x0,
                            GEAR_PRIMS->digitPrims[i * 2 + g_Menu->renderContext].y3 -
                                GEAR_PRIMS->digitPrims[i * 2 + g_Menu->renderContext].y0);
    }
}

void MenuSetGearWindowContents(u_char index, u_char isGear) {
    MenuSetGearWindowNamePrims(index, isGear);
    MenuSetCharacterIconPrims(isGear);
    MenuSetGearWindowHpDigits(index, isGear);
    MenuSetGearWindowMpDigits(index, isGear);
    MenuSetGearWindowLevelDigits(index, isGear);
    MenuSetGearWindowWideNumber2Prims(index, isGear);
    MenuSetGearWindowWeightDigits(index, isGear);
    MenuSetGearWindowWideNumberPrims(index, isGear);
    g_Menu->pManager->shouldRenderGearWindow = 1;
    GEAR_PRIMS->renderContext = g_Menu->renderContext;
}
