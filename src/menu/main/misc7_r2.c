#include "common.h"

#include "main/game.h"
#include "menu/gear_window.h"
#include "system/memory.h"
#include "system/menu.h"

// gear hp/maxHp are 32-bit, so their window numbers have five digits
#define MENU_GEAR_HP_DIGIT_COUNT 5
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




void MenuParseNumberToDigits(u32 number);

// A window's tween state, one per window: &((MenuWindowTween*)g_Menu->windowTweens)[index].
typedef struct {
    /* 0x00 */ s32 startX; // the window's x at offsetX == 0
    /* 0x04 */ s32 endX; // where the tween stops
    /* 0x08 */ s32 startY;
    /* 0x0C */ s32 endY;
    /* 0x10 */ s32 stepX; // added to offsetX per step, in 8.8 fixed point
    /* 0x14 */ s32 stepY;
    /* 0x18 */ s32 offsetX; // x offset from startX, in 8.8 fixed point
    /* 0x1C */ s32 offsetY; // y offset from startY, in 8.8 fixed point
    /* 0x20 */ u8 isDecreasingX; // set when endX < startX
    /* 0x21 */ u8 isDecreasingY; // set when endY < startY
    /* 0x22 */ u8 stepCount; // steps taken per update
    /* 0x23 */ u8 isComplete; // set once the offset reaches its end
} MenuWindowTween; // Size: 0x24

// The gold window's prim buffer (g_Menu->pGoldWindow): the digit prims plus the two
// glyph prims at the tail.
typedef struct {
    /* 0x000 */ POLY_FT4 digitPrims[18]; // two per digit, one per render context
    /* 0x2D0 */ POLY_FT4 glyphPrims[2]; // one per render context, added by MenuAddGoldAndPlayTimePrims
    /* 0x320 */ s32 digitPrimCount;
    /* 0x324 */ u_char renderContext;
} MenuGoldWindow; // Size: 0x328

#define GOLD_WINDOW ((MenuGoldWindow*)g_Menu->pGoldWindow)

void MenuSetWindowScrollBar(u_char a0, u_short a1, u_short a2, u_short a3, u_short a4);
void MenuInitializeWindowBorderCorners(u_char a0, u_short a1, u_short a2, u_short a3, u_short a4);
void MenuSetWindowBorderTop(u_char a0, u_short a1, u_short a2, u_short a3);
void MenuSetWindowBorderBottom(u_char a0, u_short a1, u_short a2, u_short a3, u_short a4);
void MenuSetWindowBorderLeft(u_char a0, u_short a1, u_short a2, u_short a3);
void MenuSetWindowBorderRight(u_char a0, u_short a1, u_short a2, u_short a3, u_short a4);
void MenuSetCharacterPortraitPrims(u_char a0, u_char a1, s32 a2, s32 a3);
void MenuSetCharacterWindowIcons(u_char a0, s32 a1, s32 a2);
void MenuSetCharacterHpDigits(u_char a0, u_char a1, s32 a2, s32 a3);
void MenuSetCharacterMpDigits(u_char a0, u_char a1, s32 a2, s32 a3);
void MenuSetCharacterWideNumberDigits(u_char a0, u_char a1, s32 a2, s32 a3);
void MenuSetCharacterLevelDigits(u_char a0, u_char a1, s32 a2, s32 a3);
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
extern u16 D_801E9D38;
extern u16 D_801E9D3C;
extern u16 g_MenuCharacterPortraitY;
extern s32 g_MenuNameTextureX[];
extern u8 g_MenuNameTextureY[];
extern u16 g_SystemPalette1;
extern u16 g_SystemPalette2;
void MenuSetFt4QuadVertices(POLY_FT4* pPoly, u_short x, u_short y, u_char u, u_char v, s32 width, s32 height);
void MenuInitializePolyFt4(POLY_FT4* pPoly);

void MenuSetQuadVertices(SVECTOR* pVertices, u16 x, u16 y, u16 width, u16 height);
s32 func_800263E4(MenuResourceDirectory* pDir, u32 index, POLY_FT4* pPrims, s32 context, s32 x, s32 y, s32 scale, s32 mirrorX, s32 mirrorY);
s32 func_8002675C(MenuResourceDirectory* pDir, u32 index, POLY_FT4* pPrims, s32 context, s32 x, s32 y, s32 scale);
void MenuSetGearWindowNamePrims(u_char index, u_char characterId);
void MenuSetCharacterIconPrims(u_char characterId);
void MenuSetGearWindowHpDigits(u_char index, u_char characterId);
void MenuSetGearWindowMpDigits(u_char index, u_char characterId);
void MenuSetGearWindowLevelDigits(u_char index, u_char characterId);
void MenuSetGearWindowWideNumberPrims(u_char index, u_char characterId);
void MenuSetGearWindowWideNumber2Prims(u_char index, u_char characterId);
void func_801D7884(u_char index, u_char characterId);

void MenuSetGoldDigits(s32 x, s32 y) {
    s32 i;

    MenuParseNumberToDigits(g_GameState.gold);
    GOLD_WINDOW->digitPrimCount = 0;
    for (i = 0; i < MENU_MAX_DIGITS; i++) {
        if (g_Menu->digits[i] != MENU_DIGIT_NONE) {
            GOLD_WINDOW->digitPrimCount += func_8002675C(
                g_Menu->resources, g_Menu->digits[i], &GOLD_WINDOW->digitPrims[GOLD_WINDOW->digitPrimCount * 2],
                g_Menu->renderContext, x + i * MENU_DIGIT_SPACING, y, 0x1000);
        }
    }
    func_8002675C(g_Menu->resources, MENU_TEX_GOLD_GLYPH, GOLD_WINDOW->glyphPrims, g_Menu->renderContext, x + 0x50, y,
                  0x1000);
    g_Menu->pManager->goldDigitsActive = 1;
    GOLD_WINDOW->renderContext = g_Menu->renderContext;
}
void MenuSetPlayTimeDigitPrims(s32 x, s32 y) {
    s32 i;

    // Hours, minutes and seconds, each with its own x spacing.
    for (i = 0; i < MENU_PLAY_TIME_MINUTES_INDEX; i++) {
        func_8002675C(g_Menu->resources, g_Menu->playTimeDigitIds[i], g_Menu->pPlayTimeDigits->polys[i],
                      g_Menu->renderContext, x + i * MENU_DIGIT_SPACING, y, 0x1000);
    }
    for (i = MENU_PLAY_TIME_MINUTES_INDEX; i < MENU_PLAY_TIME_SECONDS_INDEX; i++) {
        func_8002675C(g_Menu->resources, g_Menu->playTimeDigitIds[i], g_Menu->pPlayTimeDigits->polys[i],
                      g_Menu->renderContext, x + i * MENU_DIGIT_SPACING + MENU_DIGIT_SPACING, y, 0x1000);
    }
    for (i = MENU_PLAY_TIME_SECONDS_INDEX; i < (s32)ARRAY_COUNT(g_Menu->playTimeDigitIds); i++) {
        func_8002675C(g_Menu->resources, g_Menu->playTimeDigitIds[i], g_Menu->pPlayTimeDigits->polys[i],
                      g_Menu->renderContext, x + i * MENU_DIGIT_SPACING + MENU_DIGIT_SPACING * 2, y, 0x1000);
    }
    func_8002675C(g_Menu->resources, MENU_TEX_PLAY_TIME_COLON, g_Menu->pPlayTimeDigits->polys[7],
                  g_Menu->renderContext, x + MENU_DIGIT_SPACING * 3, y, 0x1000);
    func_8002675C(g_Menu->resources, MENU_TEX_PLAY_TIME_COLON, g_Menu->pPlayTimeDigits->polys[9],
                  g_Menu->renderContext, x + MENU_DIGIT_SPACING * 6, y, 0x1000);
    g_Menu->pPlayTimeDigits->renderContext = g_Menu->renderContext;
}
void MenuSetGearWindowNamePrims(u_char index, u_char row) {
    s32 rowOffset = row ? MENU_GEAR_ROW_WIDTH : 0;
    POLY_FT4* pPrim;
    s32 texX;
    u16 width;

    func_8002675C(g_Menu->resources, index + MENU_TEX_PORTRAIT_PARTY_MEMBER_1, GEAR_PRIMS->portraitPrims,
                  g_Menu->renderContext, MENU_GEAR_ROW_WIDTH - rowOffset, 0xE, 0x1000);
    MenuSetQuadVertices(GEAR_PRIMS->portraitVerts, GEAR_PRIMS->portraitPrims[g_Menu->renderContext].x0,
                        GEAR_PRIMS->portraitPrims[g_Menu->renderContext].y0, 0x30, 0x30);
    MenuInitializePolyFt4(&GEAR_PRIMS->namePrims[g_Menu->renderContext]);
    GEAR_PRIMS->namePrims[g_Menu->renderContext].tpage = GetTPage(0, 0, 0x180, 0);
    if (row == 0) {
        GEAR_PRIMS->namePrims[g_Menu->renderContext].clut = (g_Menu->pManager->currentCharacterIDs[index] & 1) ? g_SystemPalette2 : g_SystemPalette1;
    } else {
        GEAR_PRIMS->namePrims[g_Menu->renderContext].clut = ((g_GameState.characters[g_Menu->pManager->currentCharacterIDs[index]].gearId + 0xB) & 1) ? g_SystemPalette2 : g_SystemPalette1;
    }
    width = MENU_GEAR_ROW_WIDTH * row + 0x48;
    texX = g_MenuNameTextureX[3 * row + index];
    MenuSetFt4QuadVertices(&GEAR_PRIMS->namePrims[g_Menu->renderContext], 0, 0, (texX << 2) & 0xFC,
                           g_MenuNameTextureY[(3 * row + index) * 4], width, FONT_LETTER_HEIGHT);
    MenuSetQuadVertices(GEAR_PRIMS->nameVerts, D_801E9D38 - rowOffset, D_801E9D3C, width, FONT_LETTER_HEIGHT);
}
void MenuSetCharacterIconPrims(u_char characterId) {
    s32 i;

    GEAR_PRIMS->iconPrimCount = 0;
    for (i = 0; i < MENU_ICON_TEXTURE_COUNT; i++) {
        if (g_MenuGearWindowIconTexIds[characterId * MENU_ICON_TEXTURE_COUNT + i] != MENU_ICON_NONE) {
            GEAR_PRIMS->iconPrimCount += func_8002675C(
                g_Menu->resources, g_MenuGearWindowIconTexIds[characterId * MENU_ICON_TEXTURE_COUNT + i],
                &GEAR_PRIMS->iconPrims[GEAR_PRIMS->iconPrimCount * 2], g_Menu->renderContext,
                g_MenuGearWindowIconX[characterId * MENU_ICON_TEXTURE_COUNT + i],
                g_MenuGearWindowIconY[characterId * MENU_ICON_TEXTURE_COUNT + i], 0x1000);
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
void MenuSetGearWindowHpDigits(u_char index, u_char characterId) {
    s32 count;
    s32 digitOffset;
    s32 x;
    s32 i;

    if (characterId == 0) {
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
            GEAR_PRIMS->hpPrimCount += func_8002675C(
                g_Menu->resources, g_Menu->digits[digitOffset + i],
                &GEAR_PRIMS->hpPrims[GEAR_PRIMS->hpPrimCount * 2], g_Menu->renderContext,
                x + i * MENU_DIGIT_SPACING - characterId * MENU_GEAR_ROW_WIDTH, g_MenuGearWindowHpY, 0x1000);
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

    if (characterId == 0) {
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
            GEAR_PRIMS->maxHpPrimCount += func_8002675C(
                g_Menu->resources, g_Menu->digits[digitOffset + i],
                &GEAR_PRIMS->maxHpPrims[GEAR_PRIMS->maxHpPrimCount * 2], g_Menu->renderContext,
                x - characterId * MENU_GEAR_ROW_WIDTH, characterId * 8 + g_MenuGearWindowMaxHpY, 0x1000);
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
extern s32 D_801E9D00;
extern s32 D_801E9D04;
extern s32 D_801E9D08;
extern s32 D_801E9D0C;

// The gear window's mp (character: two digits) or fuel (gear: four digits) numbers:
// the same two digit-prim passes and quad pass as the stat numbers above.
void MenuSetGearWindowMpDigits(u_char index, u_char characterId) {
    s32 count;
    s32 digitOffset;
    s32 x;
    s32 y;
    s32 i;

    if (characterId == 0) {
        count = MENU_MP_DIGIT_COUNT;
        digitOffset = MENU_MAX_DIGITS - count;
        x = D_801E9D00;
        y = D_801E9D04;
        MenuParseNumberToDigits(g_GameState.characters[g_Menu->pManager->currentCharacterIDs[index]].mp);
    } else {
        count = MENU_GEAR_FUEL_DIGIT_COUNT;
        digitOffset = MENU_MAX_DIGITS - count;
        x = D_801E9D00;
        y = D_801E9D04 + 8;
        MenuParseNumberToDigits(
            g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[index]].gearId].fuel);
    }
    GEAR_PRIMS->mpPrimCount = 0;
    for (i = 0; i < count; i++) {
        if (g_Menu->digits[digitOffset + i] != MENU_DIGIT_NONE) {
            GEAR_PRIMS->mpPrimCount += func_8002675C(
                g_Menu->resources, g_Menu->digits[digitOffset + i],
                &GEAR_PRIMS->mpPrims[GEAR_PRIMS->mpPrimCount * 2], g_Menu->renderContext,
                x + i * MENU_DIGIT_SPACING - characterId * MENU_GEAR_ROW_WIDTH, y, 0x1000);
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

    if (characterId == 0) {
        MenuParseNumberToDigits(g_GameState.characters[g_Menu->pManager->currentCharacterIDs[index]].maxMp);
        x = D_801E9D08;
        y = D_801E9D0C;
    } else {
        MenuParseNumberToDigits(
            g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[index]].gearId].maxFuel);
        x = D_801E9D08 - 0x20;
        y = D_801E9D0C + 0x10;
    }
    GEAR_PRIMS->maxMpPrimCount = 0;
    for (i = 0; i < count; i++) {
        if (g_Menu->digits[digitOffset + i] != MENU_DIGIT_NONE) {
            GEAR_PRIMS->maxMpPrimCount += func_8002675C(
                g_Menu->resources, g_Menu->digits[digitOffset + i],
                &GEAR_PRIMS->maxMpPrims[GEAR_PRIMS->maxMpPrimCount * 2], g_Menu->renderContext,
                x - characterId * MENU_GEAR_ROW_WIDTH, y, 0x1000);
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
void MenuSetGearWindowLevelDigits(u_char index, u_char row) {
    s32 i;

    MenuParseNumberToDigits(g_GameState.characters[g_Menu->pManager->currentCharacterIDs[index]].level);
    GEAR_PRIMS->levelPrimCount = 0;
    for (i = 0; i < MENU_LEVEL_DIGIT_COUNT; i++) {
        if (g_Menu->digits[6 + i] != MENU_DIGIT_NONE) {
            GEAR_PRIMS->levelPrimCount += func_8002675C(
                g_Menu->resources, g_Menu->digits[6 + i],
                &GEAR_PRIMS->levelPrims[GEAR_PRIMS->levelPrimCount * 2], g_Menu->renderContext,
                g_MenuGearWindowLevelX + i * MENU_DIGIT_SPACING - row * MENU_GEAR_ROW_WIDTH, g_MenuGearWindowLevelY, 0x1000);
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
            GEAR_PRIMS->unk63PrimCount += func_8002675C(
                g_Menu->resources, g_Menu->digits[6 + i],
                &GEAR_PRIMS->unk63Prims[GEAR_PRIMS->unk63PrimCount * 2], g_Menu->renderContext,
                g_MenuGearWindowUnk63X + i * MENU_DIGIT_SPACING - row * MENU_GEAR_ROW_WIDTH, g_MenuGearWindowUnk63Y, 0x1000);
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
extern s32 D_801E9D30;
extern s32 D_801E9D34;
// The gear window's two stat numbers (unk44, unk48 of the character): each is
// drawn as up to eight digits, then every prim it produced is grown to its glyph box.
void MenuSetGearWindowWideNumberPrims(u_char index, u_char characterId) {
    s32 offset;
    s32 i;

    MenuParseNumberToDigits(g_GameState.characters[g_Menu->pManager->currentCharacterIDs[index]].unk3C);
    offset = characterId * MENU_GEAR_ROW_WIDTH;
    GEAR_PRIMS->wideNumberPrimCount = 0;
    for (i = 0; i < MENU_MAX_DIGITS - 1; i++) {
        if (g_Menu->digits[1 + i] != MENU_DIGIT_NONE) {
            GEAR_PRIMS->wideNumberPrimCount += func_8002675C(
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
    offset = characterId * MENU_GEAR_ROW_WIDTH;
    GEAR_PRIMS->wideNumber2PrimCount = 0;
    for (i = 0; i < MENU_MAX_DIGITS - 1; i++) {
        if (g_Menu->digits[1 + i] != MENU_DIGIT_NONE) {
            GEAR_PRIMS->wideNumber2PrimCount += func_8002675C(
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
void MenuSetGearWindowWideNumber2Prims(u_char index, u_char characterId) {
    s32 offset;
    s32 i;

    MenuParseNumberToDigits(g_GameState.characters[g_Menu->pManager->currentCharacterIDs[index]].unk44);
    offset = characterId * MENU_GEAR_ROW_WIDTH;
    GEAR_PRIMS->wideNumber3PrimCount = 0;
    for (i = 0; i < MENU_WIDE_NUMBER_DIGIT_COUNT; i++) {
        if (g_Menu->digits[2 + i] != MENU_DIGIT_NONE) {
            GEAR_PRIMS->wideNumber3PrimCount += func_8002675C(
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
    offset = characterId * MENU_GEAR_ROW_WIDTH;
    GEAR_PRIMS->wideNumber4PrimCount = 0;
    for (i = 0; i < MENU_WIDE_NUMBER_DIGIT_COUNT; i++) {
        if (g_Menu->digits[2 + i] != MENU_DIGIT_NONE) {
            GEAR_PRIMS->wideNumber4PrimCount += func_8002675C(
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

// Draws one number into the gear window: row 0 is the character's stat value with
// its tenths digit, row 1 the gear's weight.
void func_801D7884(u_char index, u_char row) {
    u16 tensDigit;
    u16 scaled;
    u16 hundreds;
    s32 remainder;
    s32 count;
    s32 digitOffset;
    s32 x;
    s32 i;

    if (row == 0) {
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
        x = D_801E9D30;
    } else {
        MenuParseNumberToDigits(g_GameState.gears[*(u8*)((u8*)&g_GameState + 0x30C +
                                                         g_Menu->pManager->currentCharacterIDs[index] *
                                                             sizeof(GameCharacter))]
                                    .weight);
        count = 5;
        digitOffset = 4;
        x = D_801E9D30 + 8;
    }
    GEAR_PRIMS->digitPrimCount = 0;
    for (i = 0; i < count; i++) {
        if (g_Menu->digits[digitOffset + i] != MENU_DIGIT_NONE) {
            GEAR_PRIMS->digitPrimCount +=
                func_8002675C(g_Menu->resources, g_Menu->digits[digitOffset + i],
                              &GEAR_PRIMS->digitPrims[GEAR_PRIMS->digitPrimCount * 2], g_Menu->renderContext,
                              x + i * MENU_DIGIT_SPACING - row * 24, row * 8 + D_801E9D34, 0x1000);
        }
    }
    if (row == 0) {
        GEAR_PRIMS->digitPrimCount +=
            func_8002675C(g_Menu->resources, tensDigit, &GEAR_PRIMS->digitPrims[GEAR_PRIMS->digitPrimCount * 2],
                          g_Menu->renderContext, D_801E9D30 + 0x20, D_801E9D34, 0x1000);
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





void MenuSetGearWindowContents(u_char index, u_char characterId) {
    MenuSetGearWindowNamePrims(index, characterId);
    MenuSetCharacterIconPrims(characterId);
    MenuSetGearWindowHpDigits(index, characterId);
    MenuSetGearWindowMpDigits(index, characterId);
    MenuSetGearWindowLevelDigits(index, characterId);
    MenuSetGearWindowWideNumber2Prims(index, characterId);
    func_801D7884(index, characterId);
    MenuSetGearWindowWideNumberPrims(index, characterId);
    g_Menu->pManager->shouldRenderUnk358Prims = 1;
    GEAR_PRIMS->renderContext = g_Menu->renderContext;
}
