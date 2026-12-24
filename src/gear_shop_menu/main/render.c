#include "common.h"
#include "system/menu.h"
#include "system/controller.h"
#include "system/archive.h"
#include "system/graphics.h"
#include "system/debug.h"
#include "util/copyspec.h"
#include "gear_shop/gear_shop.h"
#include "libgear/main.h"
#include "system/string.h"
#include "system/memory.h"
#include "system/kernel.h"
#include "menu/main.h"
#include "psyq/memory.h"
#include "system/menu_resource_polys.h"

extern void* alloca(u_int size);

// Menu resource ids: the first texture of a glyph sequence that is stepped one glyph per frame
#define MENU_TEX_SPARKLE_GLYPH_0 0x167
#define MENU_TEX_OPTION_HIGHLIGHT_GLYPH_0 0x172

// Stat label glyphs drawn across the HP, fuel and weight rows of the gear panel
#define MENU_GEAR_STAT_LABEL_GLYPH_COUNT 14

// Sparkle glyphs drawn in the row of sparkles behind the gear panel
#define MENU_SPARKLE_GLYPH_COUNT 3

// Weapon ids below this equip into weapon slot 0, the rest into an extra weapon slot
#define MENU_GEAR_EXTRA_WEAPON_ID_MIN 50

// Fuel is tuned in units of 100 fuel points, each costing 10 GP
#define MENU_FUEL_UNIT_AMOUNT 100
#define MENU_FUEL_UNIT_PRICE 10

// MenuGearStatusPanel.optionMarkerStates values
#define MENU_MARKER_STATE_IDLE 0
#define MENU_MARKER_STATE_HIGHLIGHTING 1
#define MENU_MARKER_STATE_LOOPING 2
#define MENU_MARKER_STATE_RETURNING 3

// MenuGearStatusPanel.optionHighlightState values
#define MENU_HIGHLIGHT_STATE_IDLE 0
#define MENU_HIGHLIGHT_STATE_HIGHLIGHTING 1
#define MENU_HIGHLIGHT_STATE_LOOPING 2
#define MENU_HIGHLIGHT_STATE_REVERSING 3
#define MENU_HIGHLIGHT_STATE_RETURNING 4

// g_GameState.strings id of the first gear name; the name of gear n is at MENU_GEAR_NAME_STRING_ID_FIRST + n
#define MENU_GEAR_NAME_STRING_ID_FIRST 0xB

// MenuManager.subMenuPrevChoice while no option has been selected yet

// Current row and scroll offset while nothing has been drawn yet, so the first frame redraws
#define MENU_ROW_INDEX_NONE 0xFF

// main.c defines these three; retail's callers here saw no prototype. The narrow arguments go
// unmasked, and one GearShopMenuFreePointerCursors call passes a 0 the definition does not take.
extern void GearShopMenuSetStringPrimitives();
extern void GearShopMenuSetQuadVertices();
extern void GearShopMenuFreePointerCursors();

void GearShopMenuShoulderButtonUiInitialize(void) {
    int i;
    int polyIndex;

    for(i = 0; i < 2; i++) {
        MenuResourceBuildScaledPolys(
            g_Menu->resources,
            MENU_TEX_L1_RED_ARROW + i,
            &g_Menu->pShoulderButtonUi->polys[i * 4],
            g_Menu->renderContext,
            g_GearShopShoulderButtonX[i],
            0x64,
            0x1000
        );
    }

    for(i = 0; i < 4; i++) {
        polyIndex = (i * 2 + g_Menu->renderContext);
        GearShopMenuSetQuadVertices(
            &g_Menu->pShoulderButtonUi->vertices[i * 4],
            g_Menu->pShoulderButtonUi->polys[polyIndex].x0,
            g_Menu->pShoulderButtonUi->polys[polyIndex].y0,
            g_Menu->pShoulderButtonUi->polys[polyIndex].x1 - g_Menu->pShoulderButtonUi->polys[polyIndex].x0,
            g_Menu->pShoulderButtonUi->polys[polyIndex].y3 - g_Menu->pShoulderButtonUi->polys[polyIndex].y0
        );
    }

    g_Menu->pShoulderButtonUi->renderContext = g_Menu->renderContext;
}

void GearShopMenuShoulderButtonUiFree(void) {
    g_Menu->pManager->shoulderButtonUiActive = FALSE;
    GearShopMenuUpdateAndRender();
    HeapFree(g_Menu->pShoulderButtonUi);
}

void GearShopMenuAddShopPrims(void) {
    int i;

    if (g_Menu->pManager->shouldRenderShop) {
        for(i = 0; i < MENU_SHOP_PORTRAIT_COUNT; i++) {
            if (g_Menu->pShop->shouldRenderPortraitHighlight[i]) {
                AddPrim(&g_Menu->pGfxEnv->ot[MENU_OT_CONTENT], &g_Menu->pShop->linesPortraitHighlight1[(i*2) + g_Menu->renderContext]);
                AddPrim(&g_Menu->pGfxEnv->ot[MENU_OT_CONTENT], &g_Menu->pShop->linesPortraitHighlight2[(i*2) + g_Menu->renderContext]);
            }
        }

        GearShopMenuRenderString(g_Menu->pShop->explanationsLen, g_Menu->pShop->polysExplanations, g_Menu->pShop->explanationsRenderCtx);
        GearShopMenuRenderString(g_Menu->pShop->equipMarkPrimCount, g_Menu->pShop->polys2D0, g_Menu->pShop->equipMarkRenderCtx);
        GearShopMenuRenderString(g_Menu->pShop->numPortraits, g_Menu->pShop->polysCharacterPortraits, g_Menu->pShop->portraitsRenderCtx);
        for(i = 0; i < SHOP_MAX_ITEMS_IN_VIEW; i++) {
            if (g_Menu->pShop->shouldRenderItemRows[i]) {
                GearShopMenuRenderTransformedQuads(1, g_Menu->pShop->strItemNames[i].vertices, g_Menu->pShop->strItemNames[i].polys, g_Menu->pShop->strItemNames[i].renderContext);
                GearShopMenuRenderTransformedQuads(1, g_Menu->pShop->strItemQuantities[i].vertices, g_Menu->pShop->strItemQuantities[i].polys, g_Menu->pShop->strItemQuantities[i].renderContext);
            }
        }
        if (g_Menu->pShop->shouldRenderStr4530) {
            GearShopMenuRenderTransformedQuads(1, g_Menu->pShop->str4530.vertices, g_Menu->pShop->str4530.polys, g_Menu->pShop->str4530.renderContext);
        }

        if (g_Menu->pShop->shouldRenderItemDesc) {
            GearShopMenuRenderTransformedQuads(1, g_Menu->pShop->strItemDesc.vertices, g_Menu->pShop->strItemDesc.polys, g_Menu->pShop->strItemDesc.renderContext);
        }

        if (g_Menu->pShop->shouldRenderStr44B0) {
            GearShopMenuRenderTransformedQuads(1, g_Menu->pShop->str44B0.vertices, g_Menu->pShop->str44B0.polys, g_Menu->pShop->str44B0.renderContext);
        }

        if (g_Menu->pShop->shouldRenderStr45B0 != 0) {
            GearShopMenuRenderTransformedQuads(1, g_Menu->pShop->str45B0.vertices, g_Menu->pShop->str45B0.polys, g_Menu->pShop->str45B0.renderContext);
        }

        if (g_Menu->pShop->shouldRenderPrices != 0) {
            AddPrim(&g_Menu->pGfxEnv->ot[MENU_OT_CONTENT], &g_Menu->pShop->lines3BF0[g_Menu->renderContext]);
            GearShopMenuRenderString(g_Menu->pShop->goldBeforeStrLen, g_Menu->pShop->polysGoldBefore, g_Menu->pShop->goldBeforeRenderCtx);
            GearShopMenuRenderString(g_Menu->pShop->totalPriceStrLen, g_Menu->pShop->polysTotalPrice, g_Menu->pShop->totalPriceRenderCtx);
            GearShopMenuRenderString(g_Menu->pShop->goldAfterStrLen, g_Menu->pShop->polysGoldAfter, g_Menu->pShop->goldAfterRenderCtx);
            if (g_Menu->pShop->shouldRenderSalesTotal != 0) {
                GearShopMenuRenderString(g_Menu->pShop->salesTotalPrimCount, g_Menu->pShop->polysSalesTotal, g_Menu->pShop->salesTotalRenderCtx);
            }
        }

        for(i = 0; i < SHOP_MAX_ITEMS_IN_VIEW; i++) {
            GearShopMenuRenderString(g_Menu->pShop->inventoryPrimCounts[i], g_Menu->pShop->polysShopInventory[i*4], g_Menu->pShop->inventoryRenderCtxs[i]);
        }

        for(i = 0; i < MENU_SHOP_PORTRAIT_COUNT; i++) {
            GearShopMenuRenderString(g_Menu->pShop->polys27B0PrimCounts[i], g_Menu->pShop->polys27B0[i], g_Menu->pShop->polys27B0RenderCtxs[i]);
            GearShopMenuRenderString(g_Menu->pShop->polys3020PrimCounts[i], g_Menu->pShop->polys3020[i], g_Menu->pShop->polys3020RenderCtxs[i]);
        }
    }
    if (g_Menu->pManager->finalPriceRenderState == MENU_FINAL_PRICE_DRAWN) {
        GearShopMenuRenderString(g_Menu->pShop->finalPriceStrLen, g_Menu->pShop->polysFinalPrice, g_Menu->pShop->finalPriceRenderCtx);
    }
    if (g_Menu->pManager->isPanelActive[MENU_GEAR_SHOP_PANEL_GOLD] != 0) {
        GearShopMenuRenderString(g_Menu->pShop->goldAmountPrimCount, g_Menu->pShop->polysGoldAmount, g_Menu->pShop->goldAmountRenderCtx);
    }
}


/*
 This is the function in gear_shop_menu that calls into LibGear
 */
void GearShopMenuRenderGearModel(void) {
    // most likely: if helper library is loaded into memory
    if (g_Menu->pManager->isPanelActive[MENU_GEAR_SHOP_PANEL_MODEL]) {
        LibGearRenderFrame(&g_Menu->modelMatrix, &g_Menu->viewMatrix, g_Menu->pGfxEnv->otBuffer, g_Menu->renderContext);
    }
}

void GearShopMenuRenderGearPanelStrings(void) {
    s32 i;

    if (g_Menu->pManager->isPanelActive[MENU_GEAR_SHOP_PANEL_EFFECTS] != 0) {
        if (g_Menu->pGearStatusPanel->sparklesActive != 0) {
            GearShopMenuRenderString(g_Menu->pGearStatusPanel->sparklePrimCount, g_Menu->pGearStatusPanel->polysD0, g_Menu->pGearStatusPanel->sparkleRenderContext);
            GearShopMenuRenderString(g_Menu->pGearStatusPanel->sparklePrimCount, &g_Menu->pGearStatusPanel->polysD0[4], g_Menu->pGearStatusPanel->sparkleRenderContext);
            GearShopMenuRenderString(g_Menu->pGearStatusPanel->sparklePrimCount, &g_Menu->pGearStatusPanel->polysD0[8], g_Menu->pGearStatusPanel->sparkleRenderContext);
        }
        for(i = 0; i < 2; i++) {
            if (g_Menu->pGearStatusPanel->optionMarkerStates[i] != MENU_MARKER_STATE_IDLE) {
                GearShopMenuRenderString(g_Menu->pGearStatusPanel->optionMarkerPrimCounts[i], &g_Menu->pGearStatusPanel->polys2B0[(i*0x16)], g_Menu->pGearStatusPanel->optionMarkerRenderContexts[i]);
            }
        }
        if (g_Menu->pGearStatusPanel->optionHighlightState != MENU_HIGHLIGHT_STATE_IDLE) {
            GearShopMenuRenderString(g_Menu->pGearStatusPanel->optionHighlightPrimCount, g_Menu->pGearStatusPanel->polysD00, g_Menu->pGearStatusPanel->optionHighlightRenderContext);
        }
    }
    if (g_Menu->pManager->isPanelActive[MENU_GEAR_SHOP_PANEL_STATS] != 0) {
        GearShopMenuRenderString(1U, g_Menu->pGearStatusPanel->gearName.polys, g_Menu->renderContext);
        GearShopMenuRenderString(MENU_GEAR_STAT_LABEL_GLYPH_COUNT, g_Menu->pGearStatusPanel->polys12A0, g_Menu->pGearStatusPanel->gearStatStringsRenderContext);
        GearShopMenuRenderString(g_Menu->pGearStatusPanel->gearHpStrLen, g_Menu->pGearStatusPanel->polys1700, g_Menu->pGearStatusPanel->gearStatStringsRenderContext);
        GearShopMenuRenderString(g_Menu->pGearStatusPanel->gearMaxHpStrLen, g_Menu->pGearStatusPanel->polys1890, g_Menu->pGearStatusPanel->gearStatStringsRenderContext);
        GearShopMenuRenderString(g_Menu->pGearStatusPanel->gearFuelStrLen, g_Menu->pGearStatusPanel->polys1A20, g_Menu->pGearStatusPanel->gearStatStringsRenderContext);
        GearShopMenuRenderString(g_Menu->pGearStatusPanel->gearMaxFuelStrLen, g_Menu->pGearStatusPanel->polys1BB0, g_Menu->pGearStatusPanel->gearStatStringsRenderContext);
        GearShopMenuRenderString(g_Menu->pGearStatusPanel->gearWeightStrLen, g_Menu->pGearStatusPanel->polys1D40, g_Menu->pGearStatusPanel->gearStatStringsRenderContext);
    }
}

void GearShopMenuAnimateOptionMarkers(void) {
    u16 coords[2][4];
    u8 needsUpdate;
    s32 i;
    s32 k;

    for(i = 0; i < 2; i++) {
        needsUpdate = FALSE;
        if (g_Menu->pGearStatusPanel->optionMarkerStates[i] != MENU_MARKER_STATE_IDLE) {
            switch(g_Menu->pGearStatusPanel->optionMarkerStates[i]) {
            case MENU_MARKER_STATE_HIGHLIGHTING:
                coords[0][i] = g_GearShopOptionMarkerX[i];
                coords[1][i] = g_GearShopOptionMarkerY[(i * 6) + g_GearShopSubmenuRowIndex[(g_Menu->mainMenuChoice << 2) + g_Menu->subMenuChoice]];
                needsUpdate = TRUE;
                break;
            case MENU_MARKER_STATE_LOOPING:
                if (GameRandomByteRange(0, 0xFF) < 0x10) {
                    coords[0][i] = g_GearShopOptionMarkerX[i];
                    coords[1][i] = g_GearShopOptionMarkerY[(i * 6) + GameRandomByteRange(0, 5)];
                    needsUpdate = TRUE;
                }
                break;
            }

            if (needsUpdate) {
                g_Menu->pGearStatusPanel->optionMarkerX[i] = coords[0][i];
                g_Menu->pGearStatusPanel->optionMarkerY[i] = coords[1][i];
            }

            if (g_Menu->pGearStatusPanel->optionMarkerTimers[i] != 0) {
                g_Menu->pGearStatusPanel->optionMarkerTimers[i]--;
                continue;
            }

            g_Menu->pGearStatusPanel->optionMarkerPrimCounts[i] = 0;
            for(k = 0; k < 4; k++) {
                if (g_GearShopOptionMarkerGlyphs[(i * 0x14) + ((g_Menu->pGearStatusPanel->optionMarkerGlyphIndexes[i] << 2) + k)] != MENU_RESOURCE_NONE) {
                    g_Menu->pGearStatusPanel->optionMarkerPrimCounts[i] += MenuResourceBuildScaledPolys(
                        g_Menu->resources,
                        g_GearShopOptionMarkerGlyphs[(i * 0x14) + ((g_Menu->pGearStatusPanel->optionMarkerGlyphIndexes[i] << 2) + k)],
                        &g_Menu->pGearStatusPanel->polys2B0[(i * 0x16) + (g_Menu->pGearStatusPanel->optionMarkerPrimCounts[i] * 2)],
                        g_Menu->renderContext,
                        g_Menu->pGearStatusPanel->optionMarkerX[i],
                        g_Menu->pGearStatusPanel->optionMarkerY[i],
                        0x1000
                    );
                }
            }

            g_Menu->pGearStatusPanel->optionMarkerRenderContexts[i] = g_Menu->renderContext;

            switch(g_Menu->pGearStatusPanel->optionMarkerStates[i]) {
            case MENU_MARKER_STATE_HIGHLIGHTING:
                if (++g_Menu->pGearStatusPanel->optionMarkerGlyphIndexes[i] == 4) {
                    g_Menu->pGearStatusPanel->optionMarkerStates[i] = MENU_MARKER_STATE_LOOPING;
                }
                g_Menu->pGearStatusPanel->optionMarkerTimers[i] = 2;
                break;
            case MENU_MARKER_STATE_LOOPING:
                if (++g_Menu->pGearStatusPanel->optionMarkerGlyphIndexes[i] >= 5) {
                    g_Menu->pGearStatusPanel->optionMarkerGlyphIndexes[i] = 3;
                }
                g_Menu->pGearStatusPanel->optionMarkerTimers[i] = 8;
                break;
            case MENU_MARKER_STATE_RETURNING:
                if (--g_Menu->pGearStatusPanel->optionMarkerGlyphIndexes[i] < 0) {
                    g_Menu->pGearStatusPanel->optionMarkerStates[i] = MENU_MARKER_STATE_IDLE;
                    g_Menu->pGearStatusPanel->sparklesActive = 0;
                }
                g_Menu->pGearStatusPanel->optionMarkerTimers[i] = 2;
                break;
            }
        }
    }
}

void GearShopMenuAnimateOptionHighlight(void) {
    u8 needsUpdate;
    u16 y;
    u16 x;

    if (g_Menu->pGearStatusPanel->optionHighlightState) {
        // update timer?
        if (g_Menu->pGearStatusPanel->optionHighlightTimer != 0) {
            *(s8*)&g_Menu->pGearStatusPanel->optionHighlightTimer -= 1;
            return;
        }

        needsUpdate = FALSE;
        switch(g_Menu->pGearStatusPanel->optionHighlightState) {
            case MENU_HIGHLIGHT_STATE_HIGHLIGHTING:
                x = g_GearShopOptionHighlightX[g_GearShopSubmenuRowIndex[(g_Menu->mainMenuChoice * 4) + g_Menu->subMenuChoice]];
                y = g_GearShopOptionHighlightY[g_GearShopSubmenuRowIndex[(g_Menu->mainMenuChoice * 4) + g_Menu->subMenuChoice]];
                needsUpdate = TRUE;
                break;
            case MENU_HIGHLIGHT_STATE_LOOPING:
                if(GameRandomByteRange(0, 0xFF) < 4) {
                    x = g_GearShopOptionHighlightX[GameRandomByteRange(0, 5)];
                    y = g_GearShopOptionHighlightY[GameRandomByteRange(0, 5)];
                    needsUpdate = TRUE;
                }
                break;
        }

        if(needsUpdate) {
            g_Menu->pGearStatusPanel->optionHighlightX = x;
            g_Menu->pGearStatusPanel->optionHighlightY = y;
        }

        g_Menu->pGearStatusPanel->optionHighlightPrimCount = MenuResourceBuildScaledPolys(g_Menu->resources,
                      g_Menu->pGearStatusPanel->optionHighlightGlyphIndex + MENU_TEX_OPTION_HIGHLIGHT_GLYPH_0,
                      g_Menu->pGearStatusPanel->polysD00,
                      g_Menu->renderContext,
                      g_Menu->pGearStatusPanel->optionHighlightX,
                      g_Menu->pGearStatusPanel->optionHighlightY,
                      0x1000);

        g_Menu->pGearStatusPanel->optionHighlightRenderContext = (u8) g_Menu->renderContext;
        g_Menu->pGearStatusPanel->optionHighlightTimer = 1;

        switch (g_Menu->pGearStatusPanel->optionHighlightState) {
        case MENU_HIGHLIGHT_STATE_HIGHLIGHTING:
            if (++g_Menu->pGearStatusPanel->optionHighlightGlyphIndex >= 3) {
                g_Menu->pGearStatusPanel->optionHighlightState = MENU_HIGHLIGHT_STATE_LOOPING;
            }
            break;
        case MENU_HIGHLIGHT_STATE_LOOPING:
            if (++g_Menu->pGearStatusPanel->optionHighlightGlyphIndex >= 11) {
                g_Menu->pGearStatusPanel->optionHighlightGlyphIndex = 3;
            }
            break;
        case MENU_HIGHLIGHT_STATE_REVERSING:
            g_Menu->pGearStatusPanel->optionHighlightGlyphIndex = 2;
            g_Menu->pGearStatusPanel->optionHighlightState = MENU_HIGHLIGHT_STATE_RETURNING;
            break;
        case MENU_HIGHLIGHT_STATE_RETURNING:
            if (--g_Menu->pGearStatusPanel->optionHighlightGlyphIndex < 0) {
                g_Menu->pGearStatusPanel->optionHighlightState = MENU_HIGHLIGHT_STATE_IDLE;
            }
            break;
        }
    }
}

void GearShopMenuAnimatePanelSparkles(void) {
    MenuGearStatusPanel* pMenu;
    int i;
    short x, y;

    pMenu = g_Menu->pGearStatusPanel;

    if (pMenu->sparklesActive) {
        if(pMenu->sparkleTimer) {
            g_Menu->pGearStatusPanel->sparkleTimer--;
        } else {
            if(GameRandomByteRange(0, 0xFF) < 8) {
                x = g_GearShopSparkleX[GameRandomByteRange(0, 5)];
                y = g_GearShopSparkleY[GameRandomByteRange(0, 5)];
                g_Menu->pGearStatusPanel->sparkleX = x;
                g_Menu->pGearStatusPanel->sparkleY = y;
            }

            for(i = 0; i < MENU_SPARKLE_GLYPH_COUNT; i++) {
                g_Menu->pGearStatusPanel->sparklePrimCount = MenuResourceBuildScaledPolys(
                    g_Menu->resources,
                    g_Menu->pGearStatusPanel->sparkleGlyphIndex + MENU_TEX_SPARKLE_GLYPH_0,
                    &g_Menu->pGearStatusPanel->polysD0[i * 4],
                    g_Menu->renderContext,
                    g_Menu->pGearStatusPanel->sparkleX + i * 0x8,
                    g_Menu->pGearStatusPanel->sparkleY + i * 0xA,
                    0x1000
                );
            }

            g_Menu->pGearStatusPanel->sparkleGlyphIndex ^= 1;
            g_Menu->pGearStatusPanel->sparkleRenderContext = g_Menu->renderContext;
            g_Menu->pGearStatusPanel->sparkleTimer = 4;
        }
    }
}

void GearShopMenuUpdateGearPanelAnimations(void) {
    if (g_Menu->pManager->isPanelActive[MENU_GEAR_SHOP_PANEL_EFFECTS]) {
        GearShopMenuAnimateOptionMarkers();
        GearShopMenuAnimateOptionHighlight();
        GearShopMenuAnimatePanelSparkles();
    }
}

// Render gear name
void GearShopMenuLoadGearNameTexture(u_char stringIndex) {
    RECT rect;

    g_GearShopGearNameBuffer = HeapAlloc(MENU_STRING_IMAGE_BUFFER_SIZE, 0x0);
    bzero(g_GearShopGearNameBuffer, MENU_STRING_IMAGE_BUFFER_SIZE);
    SystemRenderStringEntry(&g_GameState.strings[stringIndex], g_GearShopGearNameBuffer, 0x24, 0);
    setRECT(&rect, 0x180, 0x48, 0x28, FONT_LETTER_HEIGHT);
    LoadImage(&rect, (u32* ) g_GearShopGearNameBuffer);
    DrawSync(0);
    HeapFree(g_GearShopGearNameBuffer);
}

// Render gear stats (Fuel, HP, Weight)
// Resource IDs for text:
// 0x11, 0x19 = HP
// 0xF, 0x1E, 0xE, 0x15 = FUEL
// 0x20, 0xE, 0x12, 0x10, 0x11, 0x1D = WEIGHT
void GearShopMenuBuildGearStatsGraphics(void) {
    int i, j;

    for (j = 0; j < MENU_GEAR_STAT_LABEL_GLYPH_COUNT; j++) {
        MenuResourceBuildScaledPolys(
            g_Menu->resources,
            g_GearShopGearStatLabelGlyphs[j], // Resource ID
            &g_Menu->pGearStatusPanel->polys12A0[j * 2],
            g_Menu->renderContext,
            g_GearShopGearStatLabelX[j], g_GearShopGearStatLabelY[j],
            0x1000
        );
    }

    GearShopMenuParseNumberToDigits(g_GameState.gears[g_gearShopCurrentGearId].hp);
    g_Menu->pGearStatusPanel->gearHpStrLen = 0;
    for (i = 0, j = 0; i < MENU_GEAR_HP_DIGIT_COUNT; i++) {

        if (g_Menu->digits[i + 4] != MENU_DIGIT_NONE) {
            g_Menu->pGearStatusPanel->gearHpStrLen += MenuResourceBuildScaledPolys(
                g_Menu->resources,
                g_Menu->digits[i + 4],
                &g_Menu->pGearStatusPanel->polys1700[g_Menu->pGearStatusPanel->gearHpStrLen * 2],
                g_Menu->renderContext,
                g_GearShopGearHpX + (i * MENU_DIGIT_SPACING), g_GearShopGearHpY,
                0x1000
            );
        }
    }

    GearShopMenuParseNumberToDigits(g_GameState.gears[g_gearShopCurrentGearId].maxHp);
    g_Menu->pGearStatusPanel->gearMaxHpStrLen = 0;
    for (i = 0, j = 0; i < MENU_GEAR_HP_DIGIT_COUNT; i++) {
        if (g_Menu->digits[i + 4] != MENU_DIGIT_NONE) {
            g_Menu->pGearStatusPanel->gearMaxHpStrLen += MenuResourceBuildScaledPolys(
                g_Menu->resources,
                g_Menu->digits[i + 4],
                &g_Menu->pGearStatusPanel->polys1890[g_Menu->pGearStatusPanel->gearMaxHpStrLen * 2],
                g_Menu->renderContext,
                g_GearShopGearMaxHpX + (j * MENU_DIGIT_SPACING), g_GearShopGearMaxHpY,
                0x1000
            );
            j++;
        }
    }

    GearShopMenuParseNumberToDigits(g_GameState.gears[g_gearShopCurrentGearId].fuel);
    g_Menu->pGearStatusPanel->gearFuelStrLen = 0;
    for (i = 0, j = 0; i < MENU_GEAR_FUEL_DIGIT_COUNT; i++) {
        if (g_Menu->digits[i + 5] != MENU_DIGIT_NONE) {
            g_Menu->pGearStatusPanel->gearFuelStrLen += MenuResourceBuildScaledPolys(
                g_Menu->resources,
                g_Menu->digits[i + 5],
                &g_Menu->pGearStatusPanel->polys1A20[g_Menu->pGearStatusPanel->gearFuelStrLen * 2],
                g_Menu->renderContext,
                g_GearShopGearFuelX + (i * MENU_DIGIT_SPACING), g_GearShopGearFuelY,
                0x1000
            );
        }
    }

    GearShopMenuParseNumberToDigits(g_GameState.gears[g_gearShopCurrentGearId].maxFuel);
    g_Menu->pGearStatusPanel->gearMaxFuelStrLen = 0;
    for (i = 0, j = 0; i < MENU_GEAR_FUEL_DIGIT_COUNT; i++) {
        if (g_Menu->digits[i + 5] != MENU_DIGIT_NONE) {
            g_Menu->pGearStatusPanel->gearMaxFuelStrLen += MenuResourceBuildScaledPolys(
                g_Menu->resources,
                g_Menu->digits[i + 5],
                &g_Menu->pGearStatusPanel->polys1BB0[g_Menu->pGearStatusPanel->gearMaxFuelStrLen * 2],
                g_Menu->renderContext,
                g_GearShopGearMaxFuelX + (j * MENU_DIGIT_SPACING), g_GearShopGearMaxFuelY,
                0x1000
            );
            j++;
        }
    }

    GearShopMenuParseNumberToDigits(g_GameState.gears[g_gearShopCurrentGearId].weight);
    g_Menu->pGearStatusPanel->gearWeightStrLen = 0;
    for (i = 0; i < 5; i++) {
        if (g_Menu->digits[i + 4] != MENU_DIGIT_NONE) {
            g_Menu->pGearStatusPanel->gearWeightStrLen += MenuResourceBuildScaledPolys(
                g_Menu->resources,
                g_Menu->digits[i + 4],
                &g_Menu->pGearStatusPanel->polys1D40[g_Menu->pGearStatusPanel->gearWeightStrLen * 2],
                g_Menu->renderContext,
                g_GearShopGearWeightX + (i * MENU_DIGIT_SPACING), g_GearShopGearWeightY,
                0x1000
            );
        }
    }

    // Render the gear name
    GearShopMenuLoadGearNameTexture((g_gearShopCurrentGearId + MENU_GEAR_NAME_STRING_ID_FIRST));

    g_Menu->pGearStatusPanel->gearStatStringsRenderContext = g_Menu->renderContext;
}

void GearShopMenuLoadGearModelFiles(u_char gearId, u8 modelIndex) {
    ArchiveSetIndex(ARCHIVE_DIR_FIELD, 0);

    g_Menu->pGearModelArchiveData[modelIndex]->pModelSource = HeapAlloc(ArchiveDecodeAlignedSize(g_GearShopGearModelFileIds[gearId]), 0);
    ArchiveReadFileToBuffer(g_GearShopGearModelFileIds[gearId], g_Menu->pGearModelArchiveData[modelIndex]->pModelSource, 0, CdlModeSpeed);
    ArchiveCdDataSync(0);

    g_Menu->pGearModelArchiveData[modelIndex]->pModelArchive = HeapAlloc(ArchiveDecodeAlignedSize(g_GearShopGearModelFileIds[gearId] + 1), 0);
    ArchiveReadFileToBuffer(g_GearShopGearModelFileIds[gearId] + 1, g_Menu->pGearModelArchiveData[modelIndex]->pModelArchive, 0, CdlModeSpeed);
    ArchiveCdDataSync(0);

    ArchiveSetIndex(ARCHIVE_DIR_MENUS, 0);
}

void GearShopMenuCreateGearModel(u8 modelIndex, u8 gearId) {
    u8 characterId = 0;

    LibGearCreateModel(
        modelIndex,
        0,
        g_Menu->pGearModelArchiveData[modelIndex]->pModelSource,
        g_Menu->pGearModelArchiveData[modelIndex]->pModelArchive,
        (modelIndex * 64) + 0x200,
        0,
        0,
        modelIndex + 0x1C0,
        &g_Menu->pGearModelArchiveData[modelIndex]->position
    );

    g_LibGearModels[modelIndex]->groundY = g_GearShopGearModelGround[gearId];
    g_LibGearModels[modelIndex]->scale = g_GearShopGearModelScale[gearId];
    g_LibGearModels[1]->pSkeleton->rotation.vy -= 0x400;
    g_LibGearModels[1]->pSkeleton->rotation.vx -= 0x20;
    g_GfxOTDepthShift = 0;

    if(gearId != GEAR_ID_NONE) {
        characterId = g_GearShopGearAnimationIds[gearId];
    }
    LibGearSetModelAnimation(modelIndex, 0, characterId);
    HeapFree(g_Menu->pGearModelArchiveData[modelIndex]->pModelArchive);
    g_Menu->pGearModelArchiveData[modelIndex]->isModelCreated = 1;
    GearShopMenuBuildGearStatsGraphics();
    g_Menu->pManager->isPanelActive[MENU_GEAR_SHOP_PANEL_STATS] = 1;
}

void GearShopMenuOpenGearPanel(void) {
    s32 cameraYIndex;
    g_gearShopTransitionState.start.cameraX = g_gearShopTransitionState.target.cameraX;
    g_gearShopTransitionState.start.cameraY = g_gearShopTransitionState.target.cameraY;
    g_gearShopTransitionState.start.gearY   = g_gearShopTransitionState.target.gearY;
    g_gearShopTransitionState.target.cameraX = g_GearShopGearCameraX[g_gearShopCurrentGearId];
    cameraYIndex = ((g_Menu->mainMenuChoice + (g_gearShopCurrentGearId * 3)) * 4) + g_Menu->subMenuChoice;
    g_gearShopTransitionState.target.cameraY = g_GearShopGearCameraY[cameraYIndex];
    g_gearShopTransitionState.target.gearY = g_GearShopGearRotationY[(g_Menu->mainMenuChoice * 4) + g_Menu->subMenuChoice];
    GearShopMenuComputeTransitionSteps();
    g_Menu->transitionEffectState = MENU_OPEN_ANIMATION|MENU_CLOSE_ANIMATION|MENU_CLOSE_ANIMATION_START;
    g_Menu->pGearStatusPanel->sparklesActive = 1;
    g_Menu->pGearStatusPanel->optionMarkerStates[0] = MENU_MARKER_STATE_HIGHLIGHTING;
    g_Menu->pGearStatusPanel->optionMarkerStates[1] = MENU_MARKER_STATE_HIGHLIGHTING;
    g_Menu->pGearStatusPanel->optionHighlightState = MENU_HIGHLIGHT_STATE_HIGHLIGHTING;
    g_Menu->pGearStatusPanel->sparkleTimer = 0;
    g_Menu->pGearStatusPanel->optionMarkerTimers[0] = 0;
    g_Menu->pGearStatusPanel->optionMarkerTimers[1] = 0;
    g_Menu->pGearStatusPanel->optionHighlightTimer = 0;
    g_Menu->pGearStatusPanel->sparkleGlyphIndex = 0;
    g_Menu->pGearStatusPanel->optionMarkerGlyphIndexes[0] = 0;
    g_Menu->pGearStatusPanel->optionMarkerGlyphIndexes[1] = 0;
    g_Menu->pGearStatusPanel->optionHighlightGlyphIndex = 0;
    g_Menu->pGearStatusPanel->sparkleX = 0x18;
    g_Menu->pGearStatusPanel->sparkleY = 0x6E;
    g_Menu->pManager->isPanelActive[MENU_GEAR_SHOP_PANEL_EFFECTS] = 1;

    while (g_Menu->pGearStatusPanel->optionMarkerStates[0] != MENU_MARKER_STATE_LOOPING) {
        GearShopMenuUpdateAndRender();
    }

    while (g_Menu->pGearStatusPanel->optionHighlightState != MENU_HIGHLIGHT_STATE_LOOPING) {
        GearShopMenuUpdateAndRender();
    }
}

void GearShopMenuCloseGearPanel(void) {
    g_Menu->pGearStatusPanel->optionMarkerStates[0] = MENU_MARKER_STATE_RETURNING;
    g_Menu->pGearStatusPanel->optionMarkerStates[1] = MENU_MARKER_STATE_RETURNING;
    g_Menu->pGearStatusPanel->optionHighlightState = MENU_HIGHLIGHT_STATE_REVERSING;
    g_Menu->pGearStatusPanel->sparkleTimer = 0;
    g_Menu->pGearStatusPanel->optionMarkerTimers[0] = 0;
    g_Menu->pGearStatusPanel->optionMarkerTimers[1] = 0;
    g_Menu->pGearStatusPanel->optionHighlightTimer = 0;
    g_Menu->pManager->isPanelActive[MENU_GEAR_SHOP_PANEL_EFFECTS] = 1;

    pushXYZ(
         0x400, 0, -0x400,
        &g_gearShopTransitionState.target.cameraX,
        &g_gearShopTransitionState.target.cameraY,
        &g_gearShopTransitionState.target.gearY,
        &g_gearShopTransitionState.start.cameraX,
        &g_gearShopTransitionState.start.cameraY,
        &g_gearShopTransitionState.start.gearY

    );

    GearShopMenuComputeTransitionSteps();
    g_Menu->transitionEffectState = MENU_OPEN_ANIMATION|MENU_CLOSE_ANIMATION|MENU_CLOSE_ANIMATION_START;
}

void GearShopMenuSetStatChangeColor(int count, POLY_FT4 *pPolys, u_char mode) {
    int i;

    for(i = 0; i < count; i++) {
        SetShadeTex(&pPolys[(i*2)+g_Menu->renderContext], 0);
        switch(mode) {
            case 0:
                setRGB0(&pPolys[(i*2)+g_Menu->renderContext], 0x80, 0x40, 0x40);
                break;
            case 1:
                setRGB0(&pPolys[(i*2)+g_Menu->renderContext], 0x40, 0x40, 0x80);
                break;
        }
    }
}

void GearShopMenuUpdateCharacterPortraits(void) {
    int i;
    int characterIndex;
    int numCharacters;

    g_Menu->pManager->shouldRenderShop = 1;

    // This loop seems horribly inefficient, because for each character index, all
    // portraits are recomputed and the entire menu redrawn...
    for (i = 1; i < MAX_GAME_CHARACTERS + 1; i++) {
        g_Menu->pShop->numPortraits = 0;

        numCharacters = 0;
        for (characterIndex = 0; characterIndex < i; characterIndex++) {
            if (g_Menu->availableCharacters[characterIndex]) {
                g_Menu->pShop->numPortraits += MenuResourceBuildScaledPolys(
                    g_Menu->resources, characterIndex + MENU_TEX_CHARACTER_PORTRAITS_SMALL,
                    &g_Menu->pShop->polysCharacterPortraits[numCharacters * 2],
                    g_Menu->renderContext,
                    g_GearShopCharacterPortraitX[numCharacters], 166,
                    0x1000
                );
                numCharacters++;
            }
        }

        g_Menu->pShop->portraitsRenderCtx = g_Menu->renderContext;
        GearShopMenuUpdateAndRender();
    }
}

void GearShopMenuSetAvailableCharacterCount(void) {
    int i;

    for(i = 0; i < MAX_GAME_CHARACTERS; i++) {
        if(g_Menu->availableCharacters[i]) {
            g_gearShopAvailableCharacterCount += 1;
        }
    }
}

void GearShopMenuChangeCurrentGear(u_char mode) {
    int characterIndex;
    int index;
    int tmp;

    if ((g_Menu->transitionEffectState == MENU_ANIMATION_DONE) && (g_gearShopAvailableCharacterCount >= MENU_SHOULDER_BUTTON_MIN_CHARACTERS)) {
        // Cycle to next or previous character
        index = g_gearShopCurCharacterIndex;
        if (mode == MENU_CYCLE_TO_NEXT) {
            index++;
            if (index >= g_gearShopAvailableCharacterCount) {
                index = 0;
            }
        } else {
            index--;
            if (index < 0) {
                index = g_gearShopAvailableCharacterCount - 1;
            }
        }
        g_gearShopCurCharacterIndex = index;

        index++;
        for (characterIndex = -1; index != 0; characterIndex++) {
            if (g_Menu->availableCharacters[++characterIndex]) {
                index--;
            }
            characterIndex--;
        }

        GearShopMenuUpdateAndRender();
        g_Menu->pGearModelArchiveData[1]->isModelCreated = 0;
        LibGearFreeModel(1);
        GearShopMenuUpdateAndRender();
        GearShopMenuLoadGearModelFiles(g_GameState.characters[characterIndex].gearId, 1);
        g_gearShopCurrentGearId = g_GameState.characters[characterIndex].gearId;
        GearShopMenuCreateGearModel(1, g_GameState.characters[characterIndex].gearId);
        GearShopMenuUpdateAndRender();
    }
}

void GearShopMenuBuildPurchaseExplanations(u8 renderContext) {
    int i;

    g_Menu->pShop->explanationsLen = 0;
    for(i = 0; i < 4; i++) {
        g_Menu->pShop->explanationsLen += MenuResourceBuildScaledPolys(
            g_Menu->resources,
            g_GearShopPurchaseExplanationGlyphs[(renderContext*4) + i],
            &g_Menu->pShop->polysExplanations[g_Menu->pShop->explanationsLen*2],
            g_Menu->renderContext,
            g_GearShopPurchaseExplanationX[(renderContext*4) + i],
            g_GearShopPurchaseExplanationY[(renderContext*4) + i],
            0x1000
        );

    }

    g_Menu->pShop->explanationsRenderCtx = g_Menu->renderContext;
}

void GearShopMenuBuildSellExplanations(void) {
    int i;

    g_Menu->pShop->explanationsLen = 0;

    for(i = 0; i < 2; i++) {
        g_Menu->pShop->explanationsLen += MenuResourceBuildScaledPolys(
            g_Menu->resources,
            g_GearShopSellExplanationGlyphs[i],
            &g_Menu->pShop->polysExplanations[g_Menu->pShop->explanationsLen*2],
            g_Menu->renderContext,
            g_GearShopSellExplanationX[i],
            g_GearShopSellExplanationY[i],
            0x1000
        );
    }

    g_Menu->pShop->explanationsRenderCtx = g_Menu->renderContext;
}

void GearShopMenuBuildTransactionSummary(u32 startingBalance, u32 totalPrice, u32 newBalance, u32 salesTotal, u8 renderSalesTotal) {
    int i;

    for(i = 0; i < 2; i++) {
        SetLineF2(&g_Menu->pShop->lines3BF0[i]);
        setRGB0(&g_Menu->pShop->lines3BF0[i], 0xFF, 0xFF, 0xFF);
        setXY2(&g_Menu->pShop->lines3BF0[i],
                g_GearShopTotalPriceX - 8 - renderSalesTotal * 16,
                g_GearShopTotalPriceY + 9 - renderSalesTotal * 8,
                g_GearShopTotalPriceX + 0x4e - renderSalesTotal * 16,
                g_GearShopTotalPriceY + 9 - renderSalesTotal * 8
               );
    }

    GearShopMenuParseNumberToDigits(startingBalance);

    g_Menu->pShop->goldBeforeStrLen = 0;
    for(i = 0; i < MENU_MAX_DIGITS; i++) {
        if(g_Menu->digits[i] != MENU_DIGIT_NONE) {
            g_Menu->pShop->goldBeforeStrLen += MenuResourceBuildScaledPolys(
                g_Menu->resources,
                g_Menu->digits[i],
                &g_Menu->pShop->polysGoldBefore[g_Menu->pShop->goldBeforeStrLen*2],
                g_Menu->renderContext,
                ((i * MENU_DIGIT_SPACING) + g_GearShopGoldBeforeX) - (renderSalesTotal * 0x10),
                g_GearShopGoldBeforeY - (renderSalesTotal * 0x10),
                0x1000
            );
        }
    }
    g_Menu->pShop->goldBeforeRenderCtx = (u8) g_Menu->renderContext;

    GearShopMenuParseNumberToDigits(totalPrice);
    g_Menu->pShop->totalPriceStrLen = 0;
    for(i = 0; i < MENU_MAX_DIGITS; i++) {
        if(g_Menu->digits[i] != MENU_DIGIT_NONE) {
            g_Menu->pShop->totalPriceStrLen += MenuResourceBuildScaledPolys(
                g_Menu->resources,
                g_Menu->digits[i],
                &g_Menu->pShop->polysTotalPrice[g_Menu->pShop->totalPriceStrLen*2],
                g_Menu->renderContext,
                ((i * MENU_DIGIT_SPACING) + g_GearShopTotalPriceX) - (renderSalesTotal * 0x10),
                g_GearShopTotalPriceY - (renderSalesTotal * 0x10),
                0x1000
            );
        }
    }
    g_Menu->pShop->totalPriceRenderCtx = (u8) g_Menu->renderContext;

    GearShopMenuParseNumberToDigits(newBalance);
    g_Menu->pShop->goldAfterStrLen = 0;
    for(i = 0; i < MENU_MAX_DIGITS; i++) {
        if(g_Menu->digits[i] != MENU_DIGIT_NONE) {
            g_Menu->pShop->goldAfterStrLen += MenuResourceBuildScaledPolys(
                g_Menu->resources,
                g_Menu->digits[i],
                &g_Menu->pShop->polysGoldAfter[g_Menu->pShop->goldAfterStrLen*2],
                g_Menu->renderContext,
                ((i * MENU_DIGIT_SPACING) + g_GearShopGoldAfterX) - (renderSalesTotal * 0x10),
                g_GearShopGoldAfterY - (renderSalesTotal * 8), 0x1000U
            );
        }
    }
    g_Menu->pShop->goldAfterRenderCtx = (u8) g_Menu->renderContext;

    g_Menu->pShop->salesTotalPrimCount = 0;
    g_Menu->pShop->shouldRenderSalesTotal = 0;

    if (renderSalesTotal) {
        GearShopMenuParseNumberToDigits(salesTotal);
        for(i = 0; i < MENU_MAX_DIGITS; i++) {
            if(g_Menu->digits[i] != MENU_DIGIT_NONE) {
                g_Menu->pShop->salesTotalPrimCount += MenuResourceBuildScaledPolys(
                    g_Menu->resources,
                    g_Menu->digits[i],
                    &g_Menu->pShop->polysSalesTotal[(g_Menu->pShop->salesTotalPrimCount)*2],
                    g_Menu->renderContext,
                    ((i * MENU_DIGIT_SPACING) + g_GearShopTotalPriceX) - (renderSalesTotal * 0x10),
                    g_GearShopTotalPriceY - (renderSalesTotal * 8),
                    0x1000
                );
            }
        }
        g_Menu->pShop->salesTotalRenderCtx = (u8) g_Menu->renderContext;
        g_Menu->pShop->shouldRenderSalesTotal = 1;
    }
    g_Menu->pShop->shouldRenderPrices = 1;
}

void GearShopMenuBuildFinalPriceGraphics(int number, u8 isFuelPrice) {

    s32 i;
    s32 x;
    s32 y;

    x = 0x68;
    y = 0x54;
    if (isFuelPrice) {
        x = 0x50;
        y = 0x64;
    }
    i = 0;
    GearShopMenuParseNumberToDigits(number);
    g_Menu->pShop->finalPriceStrLen = 0;
    for(i = 0; i < MENU_MAX_DIGITS; i++) {
        if (g_Menu->digits[i] != MENU_DIGIT_NONE) {
            g_Menu->pShop->finalPriceStrLen += MenuResourceBuildScaledPolys(
                g_Menu->resources,
                g_Menu->digits[i],
                &g_Menu->pShop->polysFinalPrice[g_Menu->pShop->finalPriceStrLen*2],
                g_Menu->renderContext,
                x + 3,
                y,
                0x1000
            );
        }
        x += MENU_DIGIT_SPACING;
    }
    g_Menu->pShop->finalPriceRenderCtx = g_Menu->renderContext;
    g_Menu->pManager->finalPriceRenderState = MENU_FINAL_PRICE_BUILT;
}

void GearShopMenuBuildGoldGraphics(u32 value) {
    int i;

    GearShopMenuParseNumberToDigits(value);
    g_Menu->pShop->goldAmountPrimCount = 0;

    for(i = 0; i < MENU_MAX_DIGITS; i++) {
        if(g_Menu->digits[i] != MENU_DIGIT_NONE) {
            g_Menu->pShop->goldAmountPrimCount += MenuResourceBuildScaledPolys(
                g_Menu->resources,
                g_Menu->digits[i],
                &g_Menu->pShop->polysGoldAmount[g_Menu->pShop->goldAmountPrimCount * 2],
                g_Menu->renderContext,
                0xAA + (i * MENU_DIGIT_SPACING),
                0xAE,
                0x1000
            );
        }
    }

    g_Menu->pShop->goldAmountPrimCount += MenuResourceBuildScaledPolys(
        g_Menu->resources,
        0x10,
        &g_Menu->pShop->polysGoldAmount[g_Menu->pShop->goldAmountPrimCount * 2],
        g_Menu->renderContext,
        0xF2,
        0xAE,
        0x1000
    );
    g_Menu->pShop->goldAmountRenderCtx = g_Menu->renderContext;
    g_Menu->pManager->isPanelActive[MENU_GEAR_SHOP_PANEL_GOLD] = 1;
}

void GearShopMenuResetShopUi(u8 freeWindows) {
    int i;

    g_Menu->pManager->shouldRenderShop = 0;
    g_Menu->pShop->shouldRenderItemDesc = 0;
    g_Menu->pShop->shouldRenderStr44B0 = 0;
    g_Menu->pShop->shouldRenderPrices = 0;
    g_Menu->pShop->explanationsLen = 0;
    g_Menu->pShop->equipMarkPrimCount = 0;
    g_Menu->pShop->numPortraits = 0;
    for(i = 0; i < MENU_SHOP_PORTRAIT_COUNT; i++) {
        g_Menu->pShop->shouldRenderPortraitHighlight[i] = 0;
        g_Menu->pShop->polys27B0PrimCounts[i] = 0;
        g_Menu->pShop->polys3020PrimCounts[i] = 0;
    }
    for(i = 0; i < SHOP_MAX_ITEMS_IN_VIEW; i++) {
        g_Menu->pShop->shouldRenderItemRows[i] = 0;
        g_Menu->pShop->inventoryPrimCounts[i] = 0;
    }

    g_Menu->pShop->shouldRenderStr4530 = 0;
    if (freeWindows) {
        GearShopMenuFreeWindow(2);
        GearShopMenuFreeWindow(3);
        GearShopMenuFreeScrollBarHandle();
        GearShopMenuFreeArrowCursor(0);
    }
}

s32 GearShopMenuBuildEquippedCharacterMask(u8 itemId, u8 itemType) {
    int i;
    int j;
    u8 found;
    u16 result = 0;

    if(itemId) {
        for(i = 0; i < MENU_AVAILABLE_CHARACTER_COUNT; i++) {
            found = FALSE;
            if (g_Menu->availableCharacters[i]) {
                found = FALSE;

                switch(itemType) {
                    case ITEM_TYPE_GEAR_FRAME:
                        if(g_GameState.gears[g_GameState.characters[i].gearId].frameId == itemId) {
                            found = TRUE;
                        }
                        break;
                    case ITEM_TYPE_GEAR_ARMOR:
                        if(g_GameState.gears[g_GameState.characters[i].gearId].armorId == itemId) {
                            found = TRUE;
                        }
                        break;
                    case ITEM_TYPE_GEAR_ENGINE:
                        if(g_GameState.gears[g_GameState.characters[i].gearId].engineId == itemId) {
                            found = TRUE;
                            break;
                        }

                        break;
                    case ITEM_TYPE_GEAR_WEAPON:
                        for(j = 0; j < 4; j++) {
                            if (itemId < MENU_GEAR_EXTRA_WEAPON_ID_MIN) {
                                if(g_GameState.gears[g_GameState.characters[i].gearId].weaponId[j] == itemId) {
                                    found = TRUE;
                                    break;
                                }
                            } else {
                                if(g_GameState.gears[g_GameState.characters[i].gearId].extraWeaponIds[j] == itemId) {
                                    found = TRUE;
                                    break;
                                }
                            }
                        }
                        break;
                    case ITEM_TYPE_GEAR_ACCESSORY:
                        for(j = 0; j < 3; j++) {
                            if(g_GameState.gears[g_GameState.characters[i].gearId].accessorySlots[j] == itemId) {
                                found = TRUE;
                                break;
                            }
                        }
                        break;
                }
            }
            if(found) {
                result |= GearShopMenuGetGearEquipFlags(g_GameState.characters[i].gearId);
            }
        }
    }

    return result;
}

u32 GearShopMenuBuildSellItemDetails(u8 itemId, u8 itemType) {
    RECT rect;
    u8 _pad[0x10];
    u8 priceGlyphCodes[0xE];
    u8 priceText[0xE];
    int places[5]; // sp48
    GearAccessory* pAccessory;
    GearWeapon* pWeapon;
    s16* pUnused;
    s32 quotient;
    u8 didRounding;
    s32 j; // s0
    s32 k; // s2
    s32 equippedMask;
    s32 price;
    s32 equipFlags;
    s32 sellPrice;
    u8 gearId;
    u8* pImageBuffer;


    equipFlags = 0;
    places[0] = 1;
    places[1] = 10;
    places[2] = 100;
    places[3] = 1000;
    places[4] = 10000;

    pImageBuffer = HeapAlloc(MENU_ITEM_DESC_IMAGE_BUFFER_SIZE, 0U);
    bzero(pImageBuffer, MENU_ITEM_DESC_IMAGE_BUFFER_SIZE);
    bzero(priceGlyphCodes, sizeof(priceGlyphCodes));
    if (itemType != ITEM_TYPE_GEAR_ACCESSORY) {
        if (itemType == ITEM_TYPE_GEAR_WEAPON) {
            g_Menu->pShop->strItemDesc.width = SystemRenderStringEntry(GetGearWeaponName(itemId), pImageBuffer, 0x39U, 0U);
            equipFlags = g_Menu->pDressingRoom->pGearWeapons[itemId].equipFlags;
            sellPrice = g_Menu->pDressingRoom->pGearWeapons[itemId].price >> 1;
            price = sellPrice;
        }
        // @bug if itemType != 3 or 4 then sellPrice is never set but still returned
    } else {
        g_Menu->pShop->strItemDesc.width = SystemRenderStringEntry(GetGearAccessoryName(itemId), pImageBuffer, 0x39U, 0U);
        pAccessory = &g_Menu->pDressingRoom->pGearAccessories[itemId];
        equipFlags = pAccessory->equipFlags;
        sellPrice = pAccessory->price >> 1;
        price = sellPrice;
    }
    equippedMask = GearShopMenuBuildEquippedCharacterMask(itemId, itemType);
    didRounding = FALSE;
    for(j = 4, k = 0; j > 0; k++, j--) {
        quotient = price / places[j];
        if(quotient || didRounding) {
            priceGlyphCodes[k * 2] = quotient + MENU_GLYPH_DIGIT_0;
            didRounding = TRUE;
            price -= (quotient * places[j]);
        } else {
            priceGlyphCodes[k * 2] = MENU_GLYPH_BLANK;
        }
    }
    priceGlyphCodes[8] = (price % 10) + MENU_GLYPH_DIGIT_0;
    SystemDecodeGlyphCodesN((u16* ) &priceGlyphCodes, priceText, 5);
    g_Menu->pShop->str44B0.width = SystemRenderStringEntry(&priceText, pImageBuffer, 0x39U, 1U);
    setRECT((RECT*)&rect, 0x140, 0x4E, 0x3C, FONT_LETTER_HEIGHT);
    LoadImage((RECT*)&rect, (u32* ) pImageBuffer);
    DrawSync(0);
    GearShopMenuSetStringPrimitives(&g_Menu->pShop->strItemDesc, 0, 0, 0U);
    GearShopMenuSetStringPrimitives(&g_Menu->pShop->str44B0, 0, 0, 0U);
    g_Menu->pShop->str44B0.polys[g_Menu->renderContext].clut = g_SystemPalette2;
    GearShopMenuSetPolyFT4Rect(&g_Menu->pShop->strItemDesc.polys[g_Menu->renderContext], 0x2C, 0x12, 0U, 0x4EU, g_Menu->pShop->strItemDesc.width, FONT_LETTER_HEIGHT);
    GearShopMenuSetPolyFT4Rect(&g_Menu->pShop->str44B0.polys[g_Menu->renderContext], 0x98, 0x12, 0U, 0x4EU, g_Menu->pShop->str44B0.width, FONT_LETTER_HEIGHT);
    GearShopMenuSetQuadVertices(g_Menu->pShop->strItemDesc.vertices, 0x2C, 0x12, g_Menu->pShop->strItemDesc.width, FONT_LETTER_HEIGHT);
    GearShopMenuSetQuadVertices(g_Menu->pShop->str44B0.vertices, 0x98, 0x12, g_Menu->pShop->str44B0.width, FONT_LETTER_HEIGHT);
    g_Menu->pShop->strItemDesc.renderContext = g_Menu->renderContext;
    g_Menu->pShop->str44B0.renderContext = g_Menu->renderContext;
    HeapFree(pImageBuffer);
    if (itemId & 0xFF) {
        g_Menu->pShop->shouldRenderItemDesc = 1;
        g_Menu->pShop->shouldRenderStr44B0 = 1;
    } else {
        g_Menu->pShop->shouldRenderItemDesc = 0;
        g_Menu->pShop->shouldRenderStr44B0 = 0;
    }
    g_Menu->pShop->equipMarkPrimCount = 0;
    ;
    for (k = 0, j = 0; k < MENU_AVAILABLE_CHARACTER_COUNT; k++) {
        if (g_Menu->availableCharacters[k] != 0) {
            gearId = g_GameState.characters[k].gearId;
            if (GearShopMenuGearCanEquip(equipFlags, gearId) != 0) {
                g_Menu->pShop->shouldRenderPortraitHighlight[j] = 1;
            } else {
                g_Menu->pShop->shouldRenderPortraitHighlight[j] = 0;
            }
            if (GearShopMenuGearCanEquip(equippedMask, gearId) != 0) {
                g_Menu->pShop->equipMarkPrimCount += MenuResourceBuildScaledPolys(g_Menu->resources, MENU_TEX_EQUIP_MARK, &g_Menu->pShop->polys2D0[g_Menu->pShop->equipMarkPrimCount * 2], g_Menu->renderContext, g_GearShopCharacterPortraitX[j] + 0xE, 0xB4, 0x1000U);
            }
            j += 1;
        }
    }
    g_Menu->pShop->equipMarkRenderCtx = (u8) g_Menu->renderContext;
    return sellPrice;
}

void GearShopMenuRenderSellItemRows(s32 scrollOffset, u8* pItemIds, u8* pItemTypes, u8* pItemSellQtys, u8* pItemQtys) {
    RECT rect;
    u8 digitGlyphs[0xE]; // sp28: the five glyph codes of the quantity
    u8 decodedGlyphs[0xE]; // sp38
    int places[5]; // sp48
    u32 polyColor;
    s32 quotient;
    u8 didRounding;
    RECT* pRect;
    s32 j;
    s32 k;
    u8 itemType;
    u8 tensDigit;
    u8 onesDigit;
    s32 qty;
    int i;
    void* pWorkspace;

    places[0] = 1;
    places[1] = 10;
    places[2] = 100;
    places[3] = 1000;
    places[4] = 10000;

    pWorkspace = HeapAlloc(MENU_STRING_IMAGE_BUFFER_SIZE, 0);

    for (i = 0; i < SHOP_MAX_ITEMS_IN_VIEW; i++) {
        pRect = &rect;
        bzero(digitGlyphs, sizeof(digitGlyphs));
        g_Menu->pShop->inventoryPrimCounts[i] = 0;
        polyColor = 0x1000;
        if (pItemIds[scrollOffset + i]) {
            qty = pItemQtys[scrollOffset + i];
            itemType = pItemTypes[scrollOffset + i];
            if (itemType != ITEM_TYPE_GEAR_ACCESSORY) {
                if (itemType == ITEM_TYPE_GEAR_WEAPON) {
                    g_Menu->pShop->strItemNames[i].width = SystemRenderStringEntry(GetGearWeaponName(pItemIds[scrollOffset + i]), pWorkspace, 0x24U, 0U);
                }
            } else {
                g_Menu->pShop->strItemNames[i].width = SystemRenderStringEntry(GetGearAccessoryName(pItemIds[scrollOffset + i]), pWorkspace, 0x24U, 0U);
            }
            didRounding = FALSE;
            for (j = 4, k = 0; j > 0; k++, j--) {
                quotient = qty / places[j];
                if (quotient || didRounding) {
                    ((u8*)pRect)[8 + k * 2] = MENU_GLYPH_DIGIT_0;
                    ((u8*)pRect)[8 + k * 2] = quotient + ((u8*)pRect)[8 + k * 2];
                    didRounding = TRUE;
                    qty -= (quotient * places[j]);
                } else {
                    ((u8*)pRect)[8 + k * 2] = MENU_GLYPH_BLANK;
                }
            }
            ((u8*)pRect)[16] = (qty % 10) + MENU_GLYPH_DIGIT_0;
            SystemDecodeGlyphCodesN((u16*)((u8*)&rect + 8), decodedGlyphs, 5);
            g_Menu->pShop->strItemQuantities[i].width = SystemRenderStringEntry(decodedGlyphs, pWorkspace, 0x24U, 1U);
            setRECT(&rect, 0x180 + (i & 1) * 0x18, 0x80 + (i / 2) * FONT_LETTER_HEIGHT, 0x28, FONT_LETTER_HEIGHT);
            LoadImage(pRect, pWorkspace);
            GearShopMenuSetStringPrimitives(&g_Menu->pShop->strItemNames[i], i, 0x80, MENU_STRING_ATTR_SOLID + 1);
            GearShopMenuSetQuadVertices(g_Menu->pShop->strItemNames[i].vertices, 0x24, 0x32 + FONT_LETTER_HEIGHT * i, g_Menu->pShop->strItemNames[i].width, FONT_LETTER_HEIGHT);
            setRECT(&rect, 0x180 + (i & 1) * 0x18, 0x80 + (i / 2) * FONT_LETTER_HEIGHT, 0x28, FONT_LETTER_HEIGHT);
            LoadImage(pRect, pWorkspace);
            DrawSync(0);
            GearShopMenuSetStringPrimitives(&g_Menu->pShop->strItemQuantities[i], i, 0x80, MENU_STRING_ATTR_SOLID + 2);
            GearShopMenuSetQuadVertices(g_Menu->pShop->strItemQuantities[i].vertices, 0x8C, 0x32 + FONT_LETTER_HEIGHT * i, g_Menu->pShop->strItemQuantities[i].width, FONT_LETTER_HEIGHT);
            g_Menu->pShop->strItemNames[i].renderContext = g_Menu->renderContext;
            g_Menu->pShop->strItemNames[i].renderContext = g_Menu->renderContext;
            g_Menu->pShop->shouldRenderItemRows[i] = 1;
            if (pItemSellQtys[scrollOffset + i]) {
                g_Menu->pShop->inventoryPrimCounts[i] += MenuResourceBuildScaledPolys(g_Menu->resources, MENU_TEX_MINUS, g_Menu->pShop->polysShopInventory[i * 4], g_Menu->renderContext, 0xB4, 0x36 + FONT_LETTER_HEIGHT * i, polyColor);
                tensDigit = pItemSellQtys[scrollOffset + i] / 10;
                if (tensDigit) {
                    g_Menu->pShop->inventoryPrimCounts[i] += MenuResourceBuildScaledPolys(g_Menu->resources, tensDigit, &g_Menu->pShop->polysShopInventory[i * 4][g_Menu->pShop->inventoryPrimCounts[i] * 2], g_Menu->renderContext, 0xBC, 0x36 + FONT_LETTER_HEIGHT * i, polyColor);
                }
                onesDigit = pItemSellQtys[scrollOffset + i] % 10;
                g_Menu->pShop->inventoryPrimCounts[i] += MenuResourceBuildScaledPolys(g_Menu->resources, onesDigit, &g_Menu->pShop->polysShopInventory[i * 4][g_Menu->pShop->inventoryPrimCounts[i] * 2], g_Menu->renderContext, 0xC4, 0x36 + FONT_LETTER_HEIGHT * i, polyColor);
                g_Menu->pShop->inventoryRenderCtxs[i] = g_Menu->renderContext;
            }
        } else {
            g_Menu->pShop->shouldRenderItemRows[i] = 0;
        }
    }

    HeapFree(pWorkspace);
}


/*
 * Finalizes the sale.
 *
 * newBalance: the amount of GP the player has, will be clipped to MAX_GOLD_AMOUNT
 * pItemIds: a coalesced version of the player's inventory
 * pItemSellQtys: how many of each item in the pItemIds array were sold in the transaction
 * listLength: the size of the pItemIds / pItemSellQtys arrays
 * pInventoryItemIds: pointer to the actual game state containing un-coalesced inventory
 * pInventoryQtys: pointer to the actual game state contaning how many of each item the player owns
 * pItemTypes: unused
 * isBulkSale: set to TRUE if the sales transaction actually affects the player's inventory.
 * flag2: unused
 *
 */

void GearShopMenuFinalizeSalesTransaction(s32 newBalance, u8* pItemIds, u8* pItemSellQtys, s32 listLength, u8* pInventoryItemIds, u8* pInventoryQtys, u8* pUnused, u8 isBulkSale, u8 ignored) {
    s32 cartIndex, inventoryIndex;

    GearShopMenuPlaySoundEffect(MENU_SOUND_TRANSACTION_COMPLETE);
    g_GameState.gold = (u32) newBalance;
    if ((u32) newBalance > MAX_GOLD_AMOUNT) {
        g_GameState.gold = MAX_GOLD_AMOUNT;
    }
    if (isBulkSale) {

        /*
         * indexes in pItemIds and pItemSellQtys are corrlated, and indexes in pInventoryItemIds and pInventoryQtys are correlated, but
         * the two lists do not correlate because the former has been defragmented. So, what we do here is iterate over the defragmented
         * list, and then search the fragmented list for the matching key (pItemId[i] == pInventoryItemIds[j]) and updating the quantities
         * accordingly.
         */

        for(cartIndex = 0; cartIndex < listLength; cartIndex++) {
            if(pItemIds[cartIndex]) {
                for(inventoryIndex = 0; inventoryIndex < listLength; inventoryIndex++) {
                    if(pItemIds[cartIndex] == pInventoryItemIds[inventoryIndex]) {
                        pInventoryQtys[inventoryIndex] -= pItemSellQtys[cartIndex];
                        if(pInventoryQtys[inventoryIndex] == 0) {
                            pInventoryItemIds[inventoryIndex] = 0;
                        }
                    }
                }
            }
       }
    }
}

void GearShopMenuSellMenu(s32 listLength, u8* pInventoryItemIds, u8* pInventoryQtys, int itemType, u8 flag1, u8 *unused, u8 flag2) {
    u8 continueProcessing = TRUE;
    u8 redrawWindows = TRUE;
    u8 redrawTransactionSummary = TRUE;
    int rowIndex = 0;
    int newRowIndex = MENU_ROW_INDEX_NONE;
    int scrollOffset = 0;

    int newScrollOffset = MENU_ROW_INDEX_NONE;

    u8 *pItemIds = alloca(listLength); // sp60
    u8 *pItemTypes = alloca(listLength); // sp68
    u8 *pItemSellQtys = alloca(listLength);    // s7
    u8 *pItemIsOwned = alloca(listLength);    // sp70

    u8 *pItemQtys; // sp78
    int currentGold;    // sp80
    int projectedBalance; // s4
    int itemPrice;
    int cartTotal = 0;
    int itemCount; // sp90
    int i;

    currentGold = g_GameState.gold;
    pItemQtys = alloca(listLength);
    projectedBalance = g_GameState.gold;

    // first, zero out the lists; we cheat here because we know the item type will be the same, so we just populate that list now.
    for(i = 0; i < listLength; i++) {
        pItemQtys[i] = 0;
        pItemIsOwned[i] = 0;
        pItemSellQtys[i] = 0;
        pItemIds[i] = 0;
        pItemTypes[i] = itemType;
    }

    // now coalesce the items & quantities, eliminating empty slots in the inventory list
    itemType = 0;
    for(i = 0; i < listLength; i++) {
        if(pInventoryItemIds[i] && pInventoryQtys[i]) {
            pItemIds[itemType] = pInventoryItemIds[i];
            pItemQtys[itemType] = pInventoryQtys[i];
            pItemIsOwned[itemType] = 1;
            itemType++;
        }
    }

    itemCount = itemType;
    GearShopMenuInitializeArrowCursor(0);

    while(continueProcessing) {
        GearShopMenuUpdateAndRender();

        if(scrollOffset != newScrollOffset || redrawTransactionSummary) {
            GearShopMenuRenderSellItemRows(scrollOffset, pItemIds, pItemTypes, pItemSellQtys, pItemQtys);
            GearShopMenuUpdateScrollBarHandle(0xC, 0x32, 0x3C, itemCount, scrollOffset);
        }

        if ((rowIndex != newRowIndex) || (scrollOffset != newScrollOffset)) {
            newRowIndex = rowIndex;
            newScrollOffset = scrollOffset;
            itemPrice = GearShopMenuBuildSellItemDetails(pItemIds[scrollOffset+rowIndex], pItemTypes[scrollOffset+rowIndex]);
            g_Menu->pManager->shouldRenderShop = 1;
        }

        GearShopMenuUpdateArrowCursor(rowIndex, scrollOffset, 0, 0);

        if (redrawWindows) {
            GearShopMenuInitializeWindow(2, 0xC, 0x2A, 0xC4, 0x74, 0, 1, 4, 1);
            GearShopMenuInitializeWindow(3, 0x20, 0xE, 0xFC, 0x14, 0, 1, 4, 0);
            GearShopMenuUpdateCharacterPortraits();
            GearShopMenuBuildSellExplanations();
            redrawWindows = FALSE;
        }
        if (redrawTransactionSummary) {
            GearShopMenuBuildTransactionSummary(currentGold, cartTotal, projectedBalance, 0, 0);
            redrawTransactionSummary = FALSE;
        }

        switch(g_Menu->input) {
            case MENU_INPUT_CONFIRM:
                if (cartTotal) {
                    GearShopMenuPlaySoundEffect(MENU_SOUND_CONFIRM);
                    g_Menu->pManager->shouldRenderShop = 0;
                    g_Menu->pManager->shouldRenderWindow[2] = 0;
                    g_Menu->pManager->shouldRenderWindow[3] = 0;
                    g_Menu->pManager->scrollHandleActive = 0;
                    continueProcessing = FALSE;
                    g_Menu->pManager->shouldRenderArrowCursor[0] = 0;
                    GearShopMenuInitializePointerCursors(MENU_CURSORS_FOLLOW);
                    GearShopMenuBuildFinalPriceGraphics(cartTotal, 0);
                    if(GearShopMenuShowModal(MENU_STRING_CONFIRM_SELL, MENU_STRING_NONE, TRUE)) {

                        GearShopMenuFinalizeSalesTransaction(projectedBalance, pItemIds, pItemSellQtys, listLength, pInventoryItemIds, pInventoryQtys, pItemTypes, flag1, flag2);
                    } else {
                        continueProcessing = TRUE;
                        g_Menu->pManager->shouldRenderWindow[2] = TRUE;
                        g_Menu->pManager->shouldRenderWindow[3] = TRUE;
                        g_Menu->pManager->scrollHandleActive = TRUE;
                        newScrollOffset = MENU_ROW_INDEX_NONE;
                        newRowIndex = MENU_ROW_INDEX_NONE;
                        g_Menu->pManager->shouldRenderArrowCursor[0] = TRUE;
                    }
                    GearShopMenuFreePointerCursors();
                } else {
                    GearShopMenuPlaySoundEffect(MENU_SOUND_ERROR);
                }
                break;
            case MENU_INPUT_BACK:
                continueProcessing = FALSE;
                if (cartTotal != 0) {
                    g_Menu->pManager->shouldRenderShop = 0;
                    g_Menu->pManager->shouldRenderWindow[2] = 0;
                    g_Menu->pManager->shouldRenderWindow[3] = 0;
                    g_Menu->pManager->scrollHandleActive = 0;
                    g_Menu->pManager->shouldRenderArrowCursor[0] = 0;
                    GearShopMenuInitializePointerCursors(0U);
                    if(!GearShopMenuShowModal(0x92, MENU_STRING_NONE, 1)) {
                        continueProcessing = TRUE;
                        g_Menu->pManager->shouldRenderWindow[2] = TRUE;
                        g_Menu->pManager->shouldRenderWindow[3] = TRUE;
                        g_Menu->pManager->scrollHandleActive = TRUE;
                        newScrollOffset = MENU_ROW_INDEX_NONE;

                        newRowIndex = MENU_ROW_INDEX_NONE;
                        g_Menu->pManager->shouldRenderArrowCursor[0] = TRUE;
                    }
                    GearShopMenuFreePointerCursors();
                }
                break;
            case MENU_INPUT_DOWN:
                rowIndex += 1;
                if (rowIndex >= SHOP_MAX_ITEMS_IN_VIEW) {
                    rowIndex = SHOP_MAX_ITEMS_IN_VIEW - 1;
                    scrollOffset += 1;
                    if ((itemCount - SHOP_MAX_ITEMS_IN_VIEW) < scrollOffset) {
                        scrollOffset -= 1;
                    }
                }
                break;
            case MENU_INPUT_UP:
                rowIndex -= 1;
                if (rowIndex < 0) {
                    scrollOffset -= 1;
                    rowIndex = 0;
                    if (scrollOffset < 0) {
                        scrollOffset = 0;
                    }
                }
                break;
            case MENU_INPUT_RIGHT:
                if (pItemIsOwned[scrollOffset + rowIndex] && pItemQtys[scrollOffset + rowIndex] - 1 >= 0) {
                    redrawTransactionSummary = 1;
                    cartTotal += itemPrice;
                    projectedBalance += itemPrice;
                    pItemSellQtys[scrollOffset+rowIndex]++;
                    pItemQtys[scrollOffset + rowIndex]--;
                }
                break;
            case MENU_INPUT_LEFT:
                if (pItemIsOwned[scrollOffset + rowIndex] && pItemSellQtys[scrollOffset+rowIndex]-1 >= 0) {
                    cartTotal -= itemPrice;
                    redrawTransactionSummary = 1;
                    pItemQtys[scrollOffset + rowIndex]++;
                    pItemSellQtys[scrollOffset+rowIndex]--;
                    projectedBalance -= itemPrice;
                }
                break;
        }
    }
}

void GearShopMenuSellPartsMenu(void) {
    GearShopMenuSellMenu(
        MAX_INVENTORY_ITEMS,
        g_GameState.gearPartsIds,
        g_GameState.gearPartsQty,
        ITEM_TYPE_GEAR_ACCESSORY, 1,
        g_GameState.gearPartsQty,
        0
    );
}

void GearShopMenuSellWeaponsMenu(void) {
    GearShopMenuSellMenu(
        MAX_INVENTORY_WEAPONS,
        g_GameState.gearWeaponsIds,
        g_GameState.gearWeaponsQty,
        ITEM_TYPE_GEAR_WEAPON, 1,
        g_GameState.gearWeaponsQty,
        0
    );
}

void GearShopMenuSellModeMenuHandleSelectedOption(u_char offset) {
    int choice;
    u8 freeWindows = 1;
    g_Menu->pManager->shouldRenderPointerCursor = 0;
    g_Menu->pManager->unk3 = 0;
    g_Menu->pManager->shouldRenderSubmenuStrings = 0;
    GearShopMenuClearBytes(4, g_Menu->pManager->shouldRenderStrings);

    // Here, subMenuChoice 0 and 1 correspond to Weapons and Parts
    choice = g_Menu->subMenuChoice + (offset * 3);

    // The functions here goes into and will run the actual sell menus
    switch (choice) {
        case MENU_CHOICE_GEAR_PARTS:
            GearShopMenuSellPartsMenu();
            break;

        case MENU_CHOICE_GEAR_WEAPONS:
            GearShopMenuSellWeaponsMenu();
            break;
    }

    GearShopMenuResetShopUi(freeWindows);
    g_Menu->pManager->shouldRenderSubmenuStrings = 1;
    g_Menu->pManager->shouldRenderPointerCursor = 1;
    g_Menu->pManager->unk3 = 1;
    GearShopMenuRenderMenuStringsToVram(4, g_Menu->optionStrings, &g_GearShopSubmenuStringIds, g_Menu->pManager->shouldRenderStrings);
}

void GearShopMenuBuildGearPartNameGraphics(u8 itemType) {
    RECT rect;

    u32* pWorkspace;
    u8 itemId;
    void* pNames;

    pWorkspace = HeapAlloc(MENU_STRING_IMAGE_BUFFER_SIZE, 0);

    switch (itemType) {
        case ITEM_TYPE_GEAR_ARMOR:
            itemId = g_GameState.gears[g_gearShopCurrentGearId].armorId;
            pNames = g_Menu->pShop->pGearArmorNames;
            g_Menu->pShop->str4530.width = SystemRenderStringEntry(GetStringEntry(pNames, itemId), pWorkspace, 0x24, 0);
            break;
        case ITEM_TYPE_GEAR_FRAME:
            itemId = g_GameState.gears[g_gearShopCurrentGearId].frameId;
            pNames = g_Menu->pShop->pGearFrameNames;
            g_Menu->pShop->str4530.width = SystemRenderStringEntry(GetStringEntry(pNames, itemId), pWorkspace, 0x24, 0);
            break;
        case ITEM_TYPE_GEAR_ENGINE:
            itemId = g_GameState.gears[g_gearShopCurrentGearId].engineId;
            pNames = g_Menu->pShop->pGearEngineNames;
            g_Menu->pShop->str4530.width = SystemRenderStringEntry(GetStringEntry(pNames, itemId), pWorkspace, 0x24, 0);
            break;
    }

    setRECT(&rect, 408, 180, 40, FONT_LETTER_HEIGHT);
    LoadImage((RECT* ) &rect, pWorkspace);
    GearShopMenuSetStringPrimitives(&g_Menu->pShop->str4530, 9, 128, MENU_STRING_ATTR_SOLID + 1);
    GearShopMenuSetQuadVertices(g_Menu->pShop->str4530.vertices, 212, 142, g_Menu->pShop->str4530.width, FONT_LETTER_HEIGHT);
    DrawSync(0);
    g_Menu->pShop->str4530.renderContext = g_Menu->renderContext;
    g_Menu->pShop->shouldRenderStr4530 = 1;
    HeapFree(pWorkspace);
}

typedef struct {
    /* 0x00 */ RECT rect;
    /* 0x08 */ u8 codes[0x10]; // glyph codes of the price, two bytes each
    /* 0x18 */ u8 text[0x10];
    /* 0x28 */ s32 places[5];
} GearShopRowWork; // Size: 0x3C

// Builds the eight visible rows of the buy list, flags the affordable ones and returns
// the sell value of the part the current gear would trade in.
// https://decomp.me/scratch/5HauM
s32 GearShopMenuRenderBuyItemRows(s32 scrollOffset, s32 funds, u8* pItemAffordable) {
    GearShopRowWork work;
    u32 polyColor;
    s32 quotient;
    u8 didRounding;
    u32 equipFlags;
    s32 sellPrice;
    s32 price;
    s32 value;
    u8 itemType;
    u8 tensDigit;
    u8 onesDigit;
    s32 j;
    s32 k;
    void* pWorkspace;
    s32 i;
    GearShopRowWork* pWork;
    GearArmor* pArmor;
    GearFrame* pFrame;
    GearEngine* pEngine;
    GearAccessory* pAccessory;

    work.places[0] = 1;
    work.places[1] = 10;
    work.places[2] = 100;
    work.places[3] = 1000;
    work.places[4] = 10000;

    pWorkspace = HeapAlloc(MENU_STRING_IMAGE_BUFFER_SIZE, 0);
    i = 0;
    pWork = &work;

    for (; i < 8; i++) {
        pItemAffordable[i] = 0;
        bzero(work.codes, 0xE);
        g_Menu->pShop->inventoryPrimCounts[i] = 0;
        if (g_Menu->shopItemIDs[scrollOffset + i]) {
            itemType = g_Menu->shopItemTypes[scrollOffset + i];
            switch (itemType) {
                case ITEM_TYPE_GEAR_ARMOR:
                    pArmor = &g_Menu->pDressingRoom->pGearArmor[g_GameState.gears[g_gearShopCurrentGearId].armorId];
                    sellPrice = pArmor->price >> 1;
                    g_Menu->pShop->strItemNames[i].width = SystemRenderStringEntry(GetStringEntry(g_Menu->pShop->pGearArmorNames, g_Menu->shopItemIDs[scrollOffset + i]), pWorkspace, 0x24, 0);
                    pArmor = &g_Menu->pDressingRoom->pGearArmor[g_Menu->shopItemIDs[scrollOffset + i]];
                    value = pArmor->price;
                    price = value;
                    equipFlags = pArmor->equipFlags;
                    break;
                case ITEM_TYPE_GEAR_FRAME:
                    pFrame = &g_Menu->pDressingRoom->pGearFrames[g_GameState.gears[g_gearShopCurrentGearId].frameId];
                    sellPrice = pFrame->price >> 1;
                    g_Menu->pShop->strItemNames[i].width = SystemRenderStringEntry(GetStringEntry(g_Menu->pShop->pGearFrameNames, g_Menu->shopItemIDs[scrollOffset + i]), pWorkspace, 0x24, 0);
                    pFrame = &g_Menu->pDressingRoom->pGearFrames[g_Menu->shopItemIDs[scrollOffset + i]];
                    value = pFrame->price;
                    price = value;
                    equipFlags = pFrame->equipFlags;
                    break;
                case ITEM_TYPE_GEAR_ENGINE:
                    pEngine = &g_Menu->pDressingRoom->pGearEngines[g_GameState.gears[g_gearShopCurrentGearId].engineId];
                    sellPrice = pEngine->price >> 1;
                    g_Menu->pShop->strItemNames[i].width = SystemRenderStringEntry(GetStringEntry(g_Menu->pShop->pGearEngineNames, g_Menu->shopItemIDs[scrollOffset + i]), pWorkspace, 0x24, 0);
                    pEngine = &g_Menu->pDressingRoom->pGearEngines[g_Menu->shopItemIDs[scrollOffset + i]];
                    value = pEngine->price;
                    price = value;
                    equipFlags = pEngine->equipFlags;
                    break;
                case ITEM_TYPE_GEAR_WEAPON:
                    g_Menu->pShop->strItemNames[i].width = SystemRenderStringEntry(GetGearWeaponName(g_Menu->shopItemIDs[scrollOffset + i]), pWorkspace, 0x24, 0);
                    value = g_Menu->pDressingRoom->pGearWeapons[g_Menu->shopItemIDs[scrollOffset + i]].price;
                    price = value;
                    equipFlags = -1;
                    break;
                case ITEM_TYPE_GEAR_ACCESSORY:
                    g_Menu->pShop->strItemNames[i].width = SystemRenderStringEntry(GetGearAccessoryName(g_Menu->shopItemIDs[scrollOffset + i]), pWorkspace, 0x24, 0);
                    pAccessory = &g_Menu->pDressingRoom->pGearAccessories[g_Menu->shopItemIDs[scrollOffset + i]];
                    value = pAccessory->price;
                    price = value;
                    equipFlags = -1;
                    break;
            }
            if (funds >= price) {
                if (GearShopMenuGearCanEquip(equipFlags, g_gearShopCurrentGearId)) {
                    pItemAffordable[i] = MENU_STRING_ATTR_SOLID;
                }
            }
            didRounding = FALSE;
            for (j = 4, k = 0; j > 0; k++, j--) {
                quotient = value / pWork->places[j];
                if (quotient || didRounding) {
                    pWork->codes[k * 2] = quotient + 0x10;
                    didRounding = TRUE;
                    value -= (quotient * pWork->places[j]);
                } else {
                    pWork->codes[k * 2] = 0xC3;
                }
            }
            pWork->codes[8] = (value % 10) + 0x10;
            SystemDecodeGlyphCodesN((u16*)work.codes, work.text, 5);
            g_Menu->pShop->strItemQuantities[i].width = SystemRenderStringEntry(work.text, pWorkspace, 0x24, 1);
            setRECT(&work.rect, 0x180 + (i & 1) * 0x18, 0x80 + (i / 2) * FONT_LETTER_HEIGHT, 0x28, FONT_LETTER_HEIGHT);
            LoadImage(&pWork->rect, pWorkspace);
            GearShopMenuSetStringPrimitives(&g_Menu->pShop->strItemNames[i], i, 0x80, pItemAffordable[i] + 1);
            GearShopMenuSetQuadVertices(g_Menu->pShop->strItemNames[i].vertices, 0x24, 0x32 + FONT_LETTER_HEIGHT * i, g_Menu->pShop->strItemNames[i].width, FONT_LETTER_HEIGHT);
            setRECT(&work.rect, 0x180 + (i & 1) * 0x18, 0x80 + (i / 2) * FONT_LETTER_HEIGHT, 0x28, FONT_LETTER_HEIGHT);
            LoadImage(&pWork->rect, pWorkspace);
            DrawSync(0);
            GearShopMenuSetStringPrimitives(&g_Menu->pShop->strItemQuantities[i], i, 0x80, pItemAffordable[i] + 2);
            GearShopMenuSetQuadVertices(g_Menu->pShop->strItemQuantities[i].vertices, 0x8C, 0x32 + FONT_LETTER_HEIGHT * i, g_Menu->pShop->strItemQuantities[i].width, FONT_LETTER_HEIGHT);
            g_Menu->pShop->strItemNames[i].renderContext = g_Menu->renderContext;
            // stored twice in the original
            g_Menu->pShop->strItemNames[i].renderContext = g_Menu->renderContext;
            g_Menu->pShop->shouldRenderItemRows[i] = 1;
            if (g_Menu->pShop->curItemQuantities[scrollOffset + i]) {
                polyColor = 0x1000;
                g_Menu->pShop->inventoryPrimCounts[i] += MenuResourceBuildScaledPolys(g_Menu->resources, 0xF1, g_Menu->pShop->polysShopInventory[i * 4], g_Menu->renderContext, 0xB4, 0x36 + FONT_LETTER_HEIGHT * i, polyColor);
                tensDigit = g_Menu->pShop->curItemQuantities[scrollOffset + i] / 10;
                if (tensDigit) {
                    g_Menu->pShop->inventoryPrimCounts[i] += MenuResourceBuildScaledPolys(g_Menu->resources, tensDigit, &g_Menu->pShop->polysShopInventory[i * 4][g_Menu->pShop->inventoryPrimCounts[i] * 2], g_Menu->renderContext, 0xBC, 0x36 + FONT_LETTER_HEIGHT * i, polyColor);
                }
                onesDigit = g_Menu->pShop->curItemQuantities[scrollOffset + i] % 10;
                g_Menu->pShop->inventoryPrimCounts[i] += MenuResourceBuildScaledPolys(g_Menu->resources, onesDigit, &g_Menu->pShop->polysShopInventory[i * 4][g_Menu->pShop->inventoryPrimCounts[i] * 2], g_Menu->renderContext, 0xC4, 0x36 + FONT_LETTER_HEIGHT * i, polyColor);
                g_Menu->pShop->inventoryRenderCtxs[i] = g_Menu->renderContext;
            }
        } else {
            g_Menu->pShop->shouldRenderItemRows[i] = 0;
        }
    }

    HeapFree(pWorkspace);
    return sellPrice;
}


void GearShopMenuComputeEquipStatDelta(s32* pDelta, s8* pIsImprovement, u8 itemId, u8 itemType, u8 characterId) {
    s16 oldValue[2];
    s16 newValue[2];
    u8 itemSlots[8];

    u8 gearId;
    u8 changeDetected;
    int i;
    u32 smallest;
    u8 leastDefense = 0xFF;
    GearAccessory* pAccessory;
    GearWeapon* pWeaponList;
    GearAccessory* pCurAccesory;


    gearId = g_GameState.characters[characterId].gearId;

    itemSlots[0] = g_GameState.gears[gearId].weaponId[0];

    itemSlots[1] = g_GameState.gears[gearId].extraWeaponIds[0];
    itemSlots[2] = g_GameState.gears[gearId].extraWeaponIds[1];
    itemSlots[3] = g_GameState.gears[gearId].extraWeaponIds[2];
    itemSlots[4] = g_GameState.gears[gearId].extraWeaponIds[3];

    itemSlots[5] = g_GameState.gears[gearId].accessorySlots[0];
    itemSlots[6] = g_GameState.gears[gearId].accessorySlots[1];
    itemSlots[7] = g_GameState.gears[gearId].accessorySlots[2];

    switch(itemType) {
        case ITEM_TYPE_GEAR_WEAPON:
            // This **may** be a check to see if the weapon belongs to Billy or not,
            // since Billy uses guns w/ ammo which needs special handling? This should be double checked though.
            if (itemId < MENU_GEAR_EXTRA_WEAPON_ID_MIN) {
                g_GameState.gears[gearId].weaponId[0] = itemId;
            } else {
                pWeaponList = g_Menu->pDressingRoom->pGearWeapons;

                for(i = 0; i < 4; i++) {
                    if(g_Menu->pDressingRoom->pGearWeapons[g_GameState.gears[gearId].extraWeaponIds[i]].equipGroup == pWeaponList[itemId].equipGroup) {
                        g_GameState.gears[gearId].extraWeaponIds[i] = itemId;
                    }
                }
            }
            break;
        case ITEM_TYPE_GEAR_ACCESSORY:
            changeDetected = TRUE;
            pAccessory = &g_Menu->pDressingRoom->pGearAccessories[itemId];

            for (i = 0; i < 3; i++) {
                int index = itemSlots[5+i];
                pCurAccesory = &g_Menu->pDressingRoom->pGearAccessories[index];

                if (pCurAccesory->equipGroup && pCurAccesory->equipGroup == pAccessory->equipGroup) {
                    changeDetected = FALSE;
                    g_GameState.gears[gearId].accessorySlots[i] = itemId;
                }
            }

            leastDefense = 0xFF;
            if (changeDetected) {
                for (i = 0; i < 3; i++) {
                    int index = itemSlots[5+i];
                    pCurAccesory = &g_Menu->pDressingRoom->pGearAccessories[index];
                    if (leastDefense >= pCurAccesory->defense) {
                        leastDefense = pCurAccesory->defense;
                        smallest = i;
                    }
                }
                g_GameState.gears[gearId].accessorySlots[smallest] = itemId;
            }
            break;
    }

    GearShopMenuRecalculateGearStats(g_Menu->pDressingRoom, g_GameState.characters[characterId].gearId);
    GearShopMenuFillDressingRoomStats(g_Menu->pDressingRoom, g_GameState.characters[characterId].gearId);

    oldValue[0] = g_Menu->pDressingRoom->totalAttack;
    oldValue[1] = g_Menu->pDressingRoom->totalDefense;
    newValue[0] = g_Menu->pShop->previousTotalAttacks[characterId];
    newValue[1] = g_Menu->pShop->previousTotalDefenses[characterId];

    for(i = 0; i < 2; i++) {
        if(oldValue[i] >= newValue[i]) {
            pDelta[i] = oldValue[i] - newValue[i];
            pIsImprovement[i] = FALSE;
        } else {
            pDelta[i] = newValue[i] - oldValue[i];
            pIsImprovement[i] = TRUE;
        }
    }

    g_GameState.gears[gearId].weaponId[0] = itemSlots[0];
    g_GameState.gears[gearId].extraWeaponIds[0] = itemSlots[1];
    g_GameState.gears[gearId].extraWeaponIds[1] = itemSlots[2];
    g_GameState.gears[gearId].extraWeaponIds[2] = itemSlots[3];
    g_GameState.gears[gearId].extraWeaponIds[3] = itemSlots[4];
    g_GameState.gears[gearId].accessorySlots[0] = itemSlots[5];
    g_GameState.gears[gearId].accessorySlots[1] = itemSlots[6];
    g_GameState.gears[gearId].accessorySlots[2] = itemSlots[7];

    GearShopMenuRecalculateGearStats(g_Menu->pDressingRoom, g_GameState.characters[characterId].gearId);
}

int GearShopMenuFindInventoryQuantity(u8* index, u8* haystack, s32 size, u8 needle) {
    int i;
    u8 result = 0;

    for(i = 0; i < size; i++) {
        if(index[i] == needle) {
            result = haystack[i];
            break;
        }
    }

    return result;
}

void GearShopMenuBuildItemQuantityHeld(u8 itemType, u8 itemId) {
    RECT rect; // sp18
    u8 digitBuffer[4]; // sp20
    u8 stringBuffer[4]; // sp28
    u8 isValid = FALSE;

    u8 *pIdList;
    u8 *pQtyList;
    int listSize;
    u32 *pWorkspace;
    u16 qtyHeld;

    if(itemType != ITEM_TYPE_GEAR_ACCESSORY) {
        if(itemType == ITEM_TYPE_GEAR_WEAPON) {
            pIdList = g_GameState.gearWeaponsIds;
            pQtyList = g_GameState.gearWeaponsQty;
            listSize = MAX_INVENTORY_WEAPONS;
            isValid = TRUE;
        }
    } else {
        pIdList = g_GameState.gearPartsIds;
        pQtyList = g_GameState.gearPartsQty;
        listSize = MAX_INVENTORY_ITEMS;
        isValid = TRUE;
    }

    if (isValid) {
        g_gearShopCurrentItemQuantityHeld = qtyHeld = GearShopMenuFindInventoryQuantity(pIdList, pQtyList, listSize, itemId);

        pWorkspace = HeapAlloc(MENU_STRING_IMAGE_BUFFER_SIZE, 0U);
        digitBuffer[1] = 0;
        digitBuffer[3] = 0;
        digitBuffer[0] = ((qtyHeld / 10) == 0) ? MENU_GLYPH_BLANK : (qtyHeld / 10) + MENU_GLYPH_DIGIT_0;
        digitBuffer[2] = (qtyHeld % 10) + MENU_GLYPH_DIGIT_0;

        SystemDecodeGlyphCodesN((u16 *)digitBuffer, stringBuffer, 2);
        g_Menu->pShop->str45B0.width = SystemRenderStringEntry(stringBuffer, pWorkspace, 0x24, 1);
        setRECT(&rect, 0x198, 0xB4, 0x28, FONT_LETTER_HEIGHT);
        LoadImage(&rect, pWorkspace);
        DrawSync(0);

        GearShopMenuSetStringPrimitives(&g_Menu->pShop->str45B0, 9, 0x80, MENU_STRING_ATTR_SOLID + 2);
        GearShopMenuSetQuadVertices(g_Menu->pShop->str45B0.vertices, 0xF8, 0x8E, g_Menu->pShop->str45B0.width, FONT_LETTER_HEIGHT);
        g_Menu->pShop->str45B0.renderContext = g_Menu->renderContext;
        g_Menu->pShop->shouldRenderStr45B0 = 1;
        HeapFree(pWorkspace);
    }
}

s32 GearShopMenuBuildPurchaseItemDetails(s32 rowIndex, s32 scrollOffset, u8 *unused) {
    int currentItem = scrollOffset + rowIndex;

    u8 gearId;
    u8 *pStringBuffer;
    int price, totalPrice;
    u8 itemId = g_Menu->shopItemIDs[currentItem];
    u8 itemType = g_Menu->shopItemTypes[currentItem];
    int i, j, currentSlot;
    RECT rect;
    int statDelta[2];
    u8 isImprovement[2];
    GearArmor *pArmor;
    GearFrame *pFrame;
    GearEngine *pEngine;
    GearWeapon *pWeapon;
    GearAccessory *pAccessory;
    int equipFlags;
    int xPos;

    pStringBuffer = HeapAlloc(MENU_ITEM_DESC_IMAGE_BUFFER_SIZE, 0);
    bzero(pStringBuffer, MENU_ITEM_DESC_IMAGE_BUFFER_SIZE);

    equipFlags = 0;
    switch(itemType) {
        case ITEM_TYPE_GEAR_ARMOR:
            g_Menu->pShop->strItemDesc.width = SystemRenderStringEntry(GetStringEntry(g_Menu->pShop->pGearFrameDescriptions, itemId), (u32* ) pStringBuffer, 0x39U, 0U);
            pArmor = &g_Menu->pDressingRoom->pGearArmor[itemId];

            price = pArmor->price;
            equipFlags = pArmor->equipFlags;
            break;
        case ITEM_TYPE_GEAR_FRAME:
            g_Menu->pShop->strItemDesc.width = SystemRenderStringEntry(GetStringEntry(g_Menu->pShop->pGearEngineDescriptions, itemId), (u32* ) pStringBuffer, 0x39U, 0U);
            pFrame = &g_Menu->pDressingRoom->pGearFrames[itemId];
            price = pFrame->price;
            equipFlags = pFrame->equipFlags;
            break;
        case ITEM_TYPE_GEAR_ENGINE:
            g_Menu->pShop->strItemDesc.width = SystemRenderStringEntry(GetStringEntry(g_Menu->pShop->pAmmoDescriptions, itemId), (u32* ) pStringBuffer, 0x39U, 0U);
            pEngine = &g_Menu->pDressingRoom->pGearEngines[itemId];
            price = pEngine->price;
            equipFlags = pEngine->equipFlags;
            break;
        case ITEM_TYPE_GEAR_WEAPON:
            g_Menu->pShop->strItemDesc.width = SystemRenderStringEntry(GetStringEntry(g_Menu->pShop->pWeaponDescriptions, itemId), (u32* ) pStringBuffer, 0x39U, 0U);
            pWeapon = &g_Menu->pDressingRoom->pGearWeapons[itemId];
            price = pWeapon->price;
            equipFlags = pWeapon->equipFlags;
            break;
        case ITEM_TYPE_GEAR_ACCESSORY:
            g_Menu->pShop->strItemDesc.width = SystemRenderStringEntry(GetStringEntry(g_Menu->pShop->pAccessoryDescriptions, itemId), (u32* ) pStringBuffer, 0x39U, 0U);
            pAccessory = &g_Menu->pDressingRoom->pGearAccessories[itemId];
            price = pAccessory->price;
            equipFlags = pAccessory->equipFlags;
            break;
    }

    totalPrice = GearShopMenuBuildEquippedCharacterMask(itemId, itemType);
    setRECT(&rect, 0x140, 0x4E, 0x3C, FONT_LETTER_HEIGHT);
    LoadImage(&rect, (u32 *)pStringBuffer);
    DrawSync(0);
    GearShopMenuSetStringPrimitives(&g_Menu->pShop->strItemDesc, 0, 0, 0U);
    GearShopMenuSetPolyFT4Rect(&g_Menu->pShop->strItemDesc.polys[g_Menu->renderContext], 0x2C, 0x12, 0, 0x4E, (s32) g_Menu->pShop->strItemDesc.width, FONT_LETTER_HEIGHT);
    GearShopMenuSetQuadVertices(g_Menu->pShop->strItemDesc.vertices, 0x2C, 0x12, g_Menu->pShop->strItemDesc.width, FONT_LETTER_HEIGHT);

    g_Menu->pShop->strItemDesc.renderContext = g_Menu->renderContext;
    HeapFree(pStringBuffer);
    if(itemId) {
        g_Menu->pShop->shouldRenderItemDesc = TRUE;
    } else {
        g_Menu->pShop->shouldRenderItemDesc = FALSE                                ;
    }

    g_Menu->pShop->equipMarkPrimCount = 0;

    xPos = 0x49;
    for(i = 0, currentSlot = 0; i < MENU_AVAILABLE_CHARACTER_COUNT; i++) {
        if(g_Menu->availableCharacters[i] != 0) {
            gearId = g_GameState.characters[i].gearId;
            if(GearShopMenuGearCanEquip(equipFlags, gearId)) {
                g_Menu->pShop->shouldRenderPortraitHighlight[currentSlot] = TRUE;
            } else {
                g_Menu->pShop->shouldRenderPortraitHighlight[currentSlot] = FALSE;
            }

            if(GearShopMenuGearCanEquip(totalPrice, gearId)) {
                g_Menu->pShop->equipMarkPrimCount += MenuResourceBuildScaledPolys(
                    g_Menu->resources,
                    MENU_TEX_EQUIP_MARK,
                    &g_Menu->pShop->polys2D0[g_Menu->pShop->equipMarkPrimCount*2],
                    g_Menu->renderContext,
                    g_GearShopCharacterPortraitX[currentSlot] + 0xE,
                    0xB4,
                    0x1000
                );
            }
            g_Menu->pShop->polys27B0PrimCounts[currentSlot] = 0;
            g_Menu->pShop->polys3020PrimCounts[currentSlot] = 0;
            if( (u8)(itemType + 0xFD) < 2 && g_Menu->pShop->shouldRenderPortraitHighlight[currentSlot]) {
                statDelta[1] = 0;
                statDelta[0] = 0;
                GearShopMenuComputeEquipStatDelta(&statDelta[0], &isImprovement[0], itemId, itemType, (u8)i);
                if(statDelta[0]) {
                    GearShopMenuParseNumberToDigits(statDelta[0]);
                    for(j = 0; j < 3; j++) {
                        if(g_Menu->digits[6+j] != MENU_DIGIT_NONE) {
                            g_Menu->pShop->polys27B0PrimCounts[currentSlot] += MenuResourceBuildScaledPolys(
                                g_Menu->resources,
                                g_Menu->digits[6+j],
                                &g_Menu->pShop->polys27B0[currentSlot][g_Menu->pShop->polys27B0PrimCounts[currentSlot]*2],
                                g_Menu->renderContext,
                                (currentSlot * FONT_LETTER_HEIGHT * 2) + xPos + (MENU_DIGIT_SPACING*j),
                                0xBE,
                                0x1000U);
                        }
                    }
                    GearShopMenuSetStatChangeColor(g_Menu->pShop->polys27B0PrimCounts[currentSlot], &g_Menu->pShop->polys27B0[currentSlot], isImprovement[0]);
                    g_Menu->pShop->polys27B0RenderCtxs[currentSlot] = g_Menu->renderContext;
                }

                if(statDelta[1]) {
                    GearShopMenuParseNumberToDigits(statDelta[1]);
                    for(j = 0; j < 3; j++) {
                        if(g_Menu->digits[6+j] != MENU_DIGIT_NONE) {
                            g_Menu->pShop->polys3020PrimCounts[currentSlot] += MenuResourceBuildScaledPolys(
                                g_Menu->resources,
                                g_Menu->digits[6+j],
                                &g_Menu->pShop->polys3020[currentSlot][g_Menu->pShop->polys3020PrimCounts[currentSlot]*2],
                                g_Menu->renderContext,
                                (currentSlot * FONT_LETTER_HEIGHT * 2) + xPos + (MENU_DIGIT_SPACING*j),
                                0xC6,
                                0x1000U);
                        }
                    }
                    GearShopMenuSetStatChangeColor(g_Menu->pShop->polys3020PrimCounts[currentSlot], &g_Menu->pShop->polys3020[currentSlot], isImprovement[1]);
                    g_Menu->pShop->polys3020RenderCtxs[currentSlot] = g_Menu->renderContext;
                }
            }
            currentSlot++;
        }

    }
    g_Menu->pShop->equipMarkRenderCtx = g_Menu->renderContext;
    GearShopMenuBuildItemQuantityHeld(itemType, itemId);
    return price;
}

void GearShopMenuFinalizePurchase(u32 newBalance) {
    s32 inventoryIndex;
    s32 itemIndex;
    u8 notFound;

    GearShopMenuPlaySoundEffect(MENU_SOUND_TRANSACTION_COMPLETE);
    g_GameState.gold = newBalance;

    if (newBalance > MAX_GOLD_AMOUNT) {
        g_GameState.gold = MAX_GOLD_AMOUNT;
    }
    for(itemIndex = 0; itemIndex < MAX_SHOP_ITEMS; itemIndex++) {
        if ((g_Menu->shopItemIDs[itemIndex] != 0) && (g_Menu->pShop->curItemQuantities[itemIndex] != 0)) {
            switch (g_Menu->shopItemTypes[itemIndex]) {
            case ITEM_TYPE_GEAR_ARMOR:
                g_GameState.gears[g_gearShopCurrentGearId].armorId = g_Menu->shopItemIDs[itemIndex];
                break;
            case ITEM_TYPE_GEAR_FRAME:
                g_GameState.gears[g_gearShopCurrentGearId].frameId = g_Menu->shopItemIDs[itemIndex];
                break;
            case ITEM_TYPE_GEAR_ENGINE:
                g_GameState.gears[g_gearShopCurrentGearId].engineId = g_Menu->shopItemIDs[itemIndex];
                break;
            case ITEM_TYPE_GEAR_WEAPON:
                notFound = 1;

                for(inventoryIndex = 0; inventoryIndex < MAX_INVENTORY_WEAPONS; inventoryIndex++) {
                    if (g_GameState.gearWeaponsIds[inventoryIndex] == g_Menu->shopItemIDs[itemIndex]) {
                        notFound = 0;

                        if( (g_GameState.gearWeaponsQty[inventoryIndex] = g_GameState.gearWeaponsQty[inventoryIndex] + g_Menu->pShop->curItemQuantities[itemIndex]) > MAX_ITEM_QUANTITY) {
                            g_GameState.gearWeaponsQty[inventoryIndex] = MAX_ITEM_QUANTITY;
                        }
                    }
                }

                if(notFound) {
                    for(inventoryIndex = 0; inventoryIndex < MAX_INVENTORY_WEAPONS; inventoryIndex++) {
                        if (g_GameState.gearWeaponsIds[inventoryIndex] == 0) {
                            g_GameState.gearWeaponsIds[inventoryIndex] = g_Menu->shopItemIDs[itemIndex];
                            g_GameState.gearWeaponsQty[inventoryIndex] = g_Menu->pShop->curItemQuantities[itemIndex];
                            break;
                        }
                    }
                }
                break;
            case ITEM_TYPE_GEAR_ACCESSORY:
                notFound = 1;
                for(inventoryIndex = 0; inventoryIndex < MAX_INVENTORY_ITEMS; inventoryIndex++) {
                    if (g_GameState.gearPartsIds[inventoryIndex] == g_Menu->shopItemIDs[itemIndex]) {
                        notFound = 0;
                        if( (g_GameState.gearPartsQty[inventoryIndex] = g_GameState.gearPartsQty[inventoryIndex] + g_Menu->pShop->curItemQuantities[itemIndex]) > MAX_ITEM_QUANTITY) {
                            g_GameState.gearPartsQty[inventoryIndex] = MAX_ITEM_QUANTITY;
                        }
                    }
                }

                if(notFound) {
                    for(inventoryIndex = 0; inventoryIndex < MAX_INVENTORY_ITEMS; inventoryIndex++) {
                        if (g_GameState.gearPartsIds[inventoryIndex] == 0) {
                            g_GameState.gearPartsIds[inventoryIndex] = g_Menu->shopItemIDs[itemIndex];
                            g_GameState.gearPartsQty[inventoryIndex] = g_Menu->pShop->curItemQuantities[itemIndex];
                            break;
                        }
                    }
                }
                break;
            }
        }
    }
}


u8 GearShopMenuIsGearItemUpgrade(s32 itemId) {
    u8 equipped;
    u8 itemType = g_Menu->shopItemTypes[itemId];
    u8 result = TRUE;

    switch(itemType) {
        case ITEM_TYPE_GEAR_ARMOR:
            equipped = g_GameState.gears[g_gearShopCurrentGearId].armorId;
            if(equipped >= g_Menu->shopItemIDs[itemId]) {
                result = FALSE;
            }
            break;
        case ITEM_TYPE_GEAR_FRAME:
            equipped = g_GameState.gears[g_gearShopCurrentGearId].frameId;
            if(equipped >= g_Menu->shopItemIDs[itemId]) {
                result = FALSE;
            }
            break;
        case ITEM_TYPE_GEAR_ENGINE:
            equipped = g_GameState.gears[g_gearShopCurrentGearId].engineId;
            if(equipped >= g_Menu->shopItemIDs[itemId]) {
                result = FALSE;
            }
            break;
    }

    return result;
}


s32 GearShopMenuPurchaseDialog(u8 isBuyMenu, u8 disableQuantitySelection) {
    u8 itemAffordable[8]; // sp28
    int i; // s0
    u8 *pTotalStringIds; // s0
    u8 continueProcessing = TRUE; // s3
    u8 redrawWindows = TRUE; // sp40
    u8 redrawTransactionSummary = TRUE; // fp
    int rowIndex = 0; // s4
    int newRowIndex = MENU_ROW_INDEX_NONE; // sp48
    int scrollOffset = 0; // s2
    int newScrollOffset = MENU_ROW_INDEX_NONE; // sp50
    int cartTotal = 0; // s6
    int current_gold; // sp58
    int newProjectedRemainingFunds; // sp60
    int sellPrice; // sp68
    int salesTotal; // sp70
    u8 purchaseConfirmStringId1; // sp78
    u8 purchaseConfirmStringId2; // sp80
    int totalWindowX; // sp88
    int totalWindowWidth; // sp90
    int numItems; // sp98
    int projectedRemainingFunds; // s5
    int itemPrice; // s7

    current_gold = g_GameState.gold;
    purchaseConfirmStringId1 = 0x8F;
    purchaseConfirmStringId2 = MENU_STRING_NONE;
    totalWindowX = 0xE0;
    projectedRemainingFunds = current_gold;
    newProjectedRemainingFunds = projectedRemainingFunds;
    salesTotal = 0;
    totalWindowWidth = 0x40;
    for(i = 0; i < MAX_GAME_CHARACTERS; i++) {
        if(g_GameState.characters[i].gearId != GEAR_ID_NONE) {
            GearShopMenuRecalculateGearStats(g_Menu->pDressingRoom, g_GameState.characters[i].gearId);
            GearShopMenuFillDressingRoomStats(g_Menu->pDressingRoom, g_GameState.characters[i].gearId);
            g_Menu->pShop->previousTotalAttacks[i] = g_Menu->pDressingRoom->totalAttack;
            g_Menu->pShop->previousTotalDefenses[i] = g_Menu->pDressingRoom->totalDefense;
        }
    }

    bzero(g_Menu->shopItemIDs, MAX_SHOP_ITEMS);
    bzero(g_Menu->shopItemTypes, MAX_SHOP_ITEMS);
    bzero(g_Menu->pShop->curItemQuantities, MAX_SHOP_ITEMS);

    for(i = 0; i < MAX_GEAR_SHOP_ITEMS; i++) {
        u_char *table = (u_char *)g_Menu->pShop->gearShopItemTables;
        g_Menu->shopItemIDs[i] = table[((isBuyMenu * 3) + g_Menu->subMenuChoice) * MAX_GEAR_SHOP_ITEMS + i];
        g_Menu->shopItemTypes[i] = (isBuyMenu * 3) + g_Menu->subMenuChoice;
    }

    numItems = g_GearShopInventoryCounts[(isBuyMenu * 3) + g_Menu->subMenuChoice];
    g_Menu->pSelectionMenu->isDisabled = 1;
    GearShopMenuInitializeArrowCursor(0);

     while(continueProcessing) {
        GearShopMenuUpdateAndRender();

        if ((scrollOffset != newScrollOffset) || (redrawTransactionSummary)) {
            if (disableQuantitySelection) {
                sellPrice = GearShopMenuRenderBuyItemRows(scrollOffset, newProjectedRemainingFunds, itemAffordable);
            } else {
                sellPrice = GearShopMenuRenderBuyItemRows(scrollOffset, projectedRemainingFunds, itemAffordable);
            }
            GearShopMenuUpdateScrollBarHandle(12, 50, 60, numItems, scrollOffset);
        }

        if ((rowIndex != newRowIndex) || (scrollOffset != newScrollOffset)) {
            newRowIndex = rowIndex;
            itemPrice = GearShopMenuBuildPurchaseItemDetails(rowIndex, scrollOffset, itemAffordable);
            newScrollOffset = scrollOffset;
            g_Menu->pManager->shouldRenderShop = 1;
            if (disableQuantitySelection) {
                totalWindowX = 0xC8;
                projectedRemainingFunds = newProjectedRemainingFunds;
                totalWindowWidth = 0x70; // 112
                redrawTransactionSummary = TRUE;
                cartTotal = 0;
                salesTotal = 0;
                if (itemAffordable[rowIndex]) {
                    cartTotal = itemPrice;
                    projectedRemainingFunds -= itemPrice;
                    salesTotal = sellPrice;
                    projectedRemainingFunds += sellPrice;
                }
            }
        }

        GearShopMenuUpdateArrowCursor(rowIndex, scrollOffset, 0, 0);

            if (redrawWindows) {
                // void GearShopMenuInitializeWindow(u_char windowIndex, u_short x, u_short y, u_short width, u_short height, u_char shouldInitializeHandle, u8 arg6, int zIndex, u_char hasScrollbar)
                GearShopMenuInitializeWindow(2, 0xC, 0x2A, 0xC4 - (disableQuantitySelection * 0x14), 0x74, 0, 1, 4, 1);
                GearShopMenuInitializeWindow(3, 0x20, 0xE, 0xFCU, 0x14U, 0U, 1, 4, 0);
                GearShopMenuInitializeWindow(5, totalWindowX, 0x7A, totalWindowWidth, 0x24, FALSE, 1, 4, FALSE);
                pTotalStringIds = g_GearShopPurchaseTotalStringIds;
                GearShopMenuRenderMenuStringsToVram(2, g_Menu->optionStrings, (s8* ) pTotalStringIds, (s8* ) g_Menu->pManager->shouldRenderStrings);
                GearShopMenuSetMenuStringPosition(2, g_Menu->optionStrings, (s32) pTotalStringIds, g_GearShopMenuStringPadding, g_Menu->pManager->shouldRenderStrings, disableQuantitySelection, 0, 1);
                if (disableQuantitySelection) {
                    GearShopMenuBuildGearPartNameGraphics(g_Menu->subMenuChoice + (isBuyMenu * 3));
                }
                GearShopMenuUpdateCharacterPortraits();
                GearShopMenuBuildPurchaseExplanations(disableQuantitySelection);
                redrawWindows = FALSE;
            }

        if (redrawTransactionSummary) {
            GearShopMenuBuildTransactionSummary(current_gold, cartTotal, projectedRemainingFunds, salesTotal, disableQuantitySelection);
            redrawTransactionSummary = FALSE;
        }
        switch (g_Menu->input) {
            case MENU_INPUT_CONFIRM:

                if (cartTotal != 0) {
                    GearShopMenuPlaySoundEffect(MENU_SOUND_CONFIRM);
                    g_Menu->pManager->shouldRenderShop = FALSE;
                    g_Menu->pManager->shouldRenderWindow[2] = FALSE;
                    g_Menu->pManager->shouldRenderWindow[3] = FALSE;
                    g_Menu->pManager->scrollHandleActive = FALSE;
                    g_Menu->pManager->shouldRenderArrowCursor[0] = FALSE;
                    g_Menu->pManager->shouldRenderWindow[5] = FALSE;
                    continueProcessing = FALSE;
                    g_Menu->pManager->shouldRenderStrings[disableQuantitySelection] = FALSE;
                    if (disableQuantitySelection) {
                        if (GearShopMenuIsGearItemUpgrade(scrollOffset + rowIndex) & 0xFF) {
                            purchaseConfirmStringId1 = MENU_STRING_CONFIRM_PURCHASE;
                        } else {
                            purchaseConfirmStringId1 = MENU_STRING_NOT_AN_UPGRADE;
                            purchaseConfirmStringId2 = MENU_STRING_BUY_ANYWAY;
                        }
                    } else {
                        GearShopMenuBuildFinalPriceGraphics(cartTotal, 0);
                    }
                    GearShopMenuInitializePointerCursors(MENU_CURSORS_FOLLOW);
                    if (GearShopMenuShowModal(purchaseConfirmStringId1, purchaseConfirmStringId2, TRUE) != MENU_CHOICE_NO) {
                        if (disableQuantitySelection) {
                            g_Menu->pShop->curItemQuantities[scrollOffset + rowIndex] = 1;
                        }
                        GearShopMenuFinalizePurchase(projectedRemainingFunds);
                    } else {
                        continueProcessing = TRUE;
                        g_Menu->pManager->shouldRenderWindow[2] = TRUE;
                        g_Menu->pManager->shouldRenderWindow[3] = TRUE;
                        g_Menu->pManager->shouldRenderWindow[5] = TRUE;
                        g_Menu->pManager->shouldRenderStrings[disableQuantitySelection] = TRUE;
                        g_Menu->pManager->scrollHandleActive = TRUE;
                        newScrollOffset = MENU_ROW_INDEX_NONE;
                        newRowIndex = MENU_ROW_INDEX_NONE;
                        g_Menu->pManager->shouldRenderArrowCursor[0] = TRUE;
                    }
                    GearShopMenuFreePointerCursors();
                    purchaseConfirmStringId2 = MENU_STRING_NONE;
                } else {
                    GearShopMenuPlaySoundEffect(MENU_SOUND_ERROR);
                }
                break;
            case MENU_INPUT_BACK:
                g_Menu->pManager->shouldRenderWindow[5] = FALSE;
                continueProcessing = FALSE;
                g_Menu->pManager->shouldRenderStrings[disableQuantitySelection] = 0;
                if(cartTotal && !disableQuantitySelection) {
                    g_Menu->pManager->shouldRenderShop = 0;
                    g_Menu->pManager->shouldRenderWindow[2] = 0;
                    g_Menu->pManager->shouldRenderWindow[3] = 0;
                    g_Menu->pManager->scrollHandleActive = 0;
                    g_Menu->pManager->shouldRenderArrowCursor[0] = 0;
                    GearShopMenuInitializePointerCursors(0U);
                    // display the "Cancel all purchases?" modal; returns 1 for "yes" and 0 for "no"
                    if (GearShopMenuShowModal(MENU_STRING_CANCEL_ALL_PURCHASES, MENU_STRING_NONE, TRUE) == MENU_CHOICE_NO) { // user chose "no" so reactivate the windows and keep on
                        continueProcessing = TRUE;
                        g_Menu->pManager->shouldRenderWindow[2] = 1;
                        g_Menu->pManager->shouldRenderWindow[3] = 1;
                        g_Menu->pManager->shouldRenderWindow[5] = 1;
                        g_Menu->pManager->shouldRenderStrings[0] = 1;
                        g_Menu->pManager->scrollHandleActive = 1;
                        newScrollOffset = MENU_ROW_INDEX_NONE;
                        newRowIndex = MENU_ROW_INDEX_NONE;
                        g_Menu->pManager->shouldRenderArrowCursor[0] = 1;

                    }
                    GearShopMenuFreePointerCursors();
                }
                break;
            case MENU_INPUT_DOWN:
                rowIndex += 1;

                if (rowIndex >= SHOP_MAX_ITEMS_IN_VIEW) {
                    rowIndex = SHOP_MAX_ITEMS_IN_VIEW - 1;
                    scrollOffset += 1;
                    if ((numItems - SHOP_MAX_ITEMS_IN_VIEW) < scrollOffset) {
                        scrollOffset -= 1;
                    }
                }
                break;
            case MENU_INPUT_UP:
                rowIndex -= 1;

                if (rowIndex < 0) {
                    scrollOffset -= 1;
                    rowIndex = 0;
                    if (scrollOffset < 0) {
                        scrollOffset = 0;
                    }
                }
                break;
            case MENU_INPUT_RIGHT:
                if(itemAffordable[rowIndex]) {
                    if(!disableQuantitySelection) {
                        if ((g_Menu->pShop->curItemQuantities[scrollOffset + rowIndex] + 1 + (g_gearShopCurrentItemQuantityHeld)) <= MAX_ITEM_QUANTITY) {
                            cartTotal += itemPrice;
                            projectedRemainingFunds -= itemPrice;
                            redrawTransactionSummary = TRUE;
                            g_Menu->pShop->curItemQuantities[scrollOffset + rowIndex]++;
                        }
                    }
                }

                break;
            case MENU_INPUT_LEFT:
                if(!disableQuantitySelection) {
                    if(g_Menu->pShop->curItemQuantities[scrollOffset+rowIndex]) {
                        cartTotal -= itemPrice;
                        projectedRemainingFunds += itemPrice;
                        redrawTransactionSummary = TRUE;
                        g_Menu->pShop->curItemQuantities[scrollOffset+rowIndex] += 0xFF;
                    }
                }
                break;
        }
    }
    g_Menu->pShop->shouldRenderStr45B0 = 0;
    GearShopMenuFreeWindow(5);
    GearShopMenuClearBytes(2, (s8* ) g_Menu->pManager->shouldRenderStrings);
    GearShopMenuResetShopUi(1);
    return 1;
}

// Handles the logic for the "Fuel" option under "Tune up"
void GearShopMenuTuneUpFuel(void) {
    u8 serviceKind;
    u8 restoreHp;
    s32 isConfirmationPrompt;
    u16 fuelUnits;
    s32 fuelCost;
    u16 maxFuel;
    u8 promptStringId;

    restoreHp = FALSE;
    promptStringId = 0xA6;
    serviceKind = GEAR_SHOP_SERVICE_REFUEL;
    isConfirmationPrompt = TRUE;
    if(g_GameState.gears[g_gearShopCurrentGearId].maxFuel == g_GameState.gears[g_gearShopCurrentGearId].fuel) {
        promptStringId = 0xB5;
        if(g_GameState.gears[g_gearShopCurrentGearId].hp == g_GameState.gears[g_gearShopCurrentGearId].maxHp) {
            promptStringId = 0xB8;
            serviceKind = GEAR_SHOP_SERVICE_NONE;
            isConfirmationPrompt = FALSE;
        } else {
            serviceKind = GEAR_SHOP_SERVICE_REPAIR;
        }
    }

    fuelUnits = (g_GameState.gears[g_gearShopCurrentGearId].maxFuel - g_GameState.gears[g_gearShopCurrentGearId].fuel) / MENU_FUEL_UNIT_AMOUNT;
    if(fuelUnits == 0) {
        fuelUnits = 1;
    }

    fuelCost = fuelUnits * MENU_FUEL_UNIT_PRICE;

    GearShopMenuInitializeWindow(5, 0xA2, 0xA6, 0x60, 0x14, 0, 1, 4, 0);
    GearShopMenuBuildGoldGraphics(g_GameState.gold);
    if (serviceKind != GEAR_SHOP_SERVICE_NONE) {
        GearShopMenuBuildFinalPriceGraphics(fuelCost, 1);
    }
    GearShopMenuUpdateAndRender();
    GearShopMenuInitializePointerCursors(MENU_CURSORS_FOLLOW);
    if (GearShopMenuShowModal(promptStringId, MENU_STRING_NONE, isConfirmationPrompt) != 0) {
        g_Menu->pManager->finalPriceRenderState = MENU_FINAL_PRICE_OFF;
        switch (serviceKind) {
            case GEAR_SHOP_SERVICE_REFUEL:
                if (g_GameState.gold < fuelCost) {
                    if (GearShopMenuShowModal(0xA9U, MENU_STRING_NONE, 1) != 0) {
                        if (g_GameState.gold != 0) {
                            restoreHp = TRUE;
                        }

                        fuelCost = g_GameState.gold / MENU_FUEL_UNIT_PRICE;
                        g_GameState.gears[g_gearShopCurrentGearId].fuel += ((fuelCost) * MENU_FUEL_UNIT_AMOUNT);
                        g_GameState.gold %= MENU_FUEL_UNIT_PRICE;
                        maxFuel = g_GameState.gears[g_gearShopCurrentGearId].maxFuel;
                        if (maxFuel < g_GameState.gears[g_gearShopCurrentGearId].fuel) {
                            g_GameState.gears[g_gearShopCurrentGearId].fuel = maxFuel;
                        }
                    }
                } else {
                    g_GameState.gold -= fuelCost;
                    g_GameState.gears[g_gearShopCurrentGearId].fuel = g_GameState.gears[g_gearShopCurrentGearId].maxFuel;
                    restoreHp = TRUE;
                }
            break;
            case GEAR_SHOP_SERVICE_REPAIR:
                restoreHp = TRUE;
                break;
        }
    }
    if (restoreHp != FALSE) {
        g_GameState.gears[g_gearShopCurrentGearId].hp = g_GameState.gears[g_gearShopCurrentGearId].maxHp;
        GearShopMenuPlaySoundEffect(MENU_SOUND_TRANSACTION_COMPLETE);
    }
    GearShopMenuFreePointerCursors(0);
    g_Menu->pManager->isPanelActive[MENU_GEAR_SHOP_PANEL_GOLD] = 0;
    GearShopMenuFreeWindow(5);
}


u_char GearShopMenuResetTuneUpSubmenu(void) {
    g_Menu->pManager->shouldRenderPointerCursor = 0;
    g_Menu->pManager->unk3 = 0;
    GearShopMenuClearBytes(4, g_Menu->pManager->shouldRenderStrings);
    GearShopMenuResetShopUi(0);
    return 2;
}

// Called if we chose "Tune up", dispatches into the correct menu based on
// the submenu choice
void GearShopMenuTuneUpMenuHandleSelectedOption(void) {
    switch(g_Menu->subMenuChoice) {
        case MENU_CHOICE_ARMOR:
        case MENU_CHOICE_FRAME:
        case MENU_CHOICE_ENGINE:
            GearShopMenuPurchaseDialog(0, 1);
            GearShopMenuRecalculateGearStats(g_Menu->pDressingRoom, g_gearShopCurrentGearId);
            break;
        case MENU_CHOICE_FUEL:
            GearShopMenuTuneUpFuel();
    }
}

s32 GearShopMenuShopModeSubmenu(void) {
    u8 continueProcessing = TRUE;
    u8 redrawWindows = TRUE;
    u8 stringIdOffset = 0;

    if ((g_Menu->mainMenuChoice == MENU_MAIN_CHOICE_TUNE_UP) && !GearShopMenuResetTuneUpSubmenu()) return 1;

    g_Menu->subMenuChoice = 0;
    g_Menu->subMenuPrevChoice = MENU_CHOICE_NONE;
    if (g_Menu->mainMenuChoice == MENU_MAIN_CHOICE_TUNE_UP) {
        g_Menu->subMenuChoice = MENU_CHOICE_FUEL;
        stringIdOffset = 4;
    }

    while(continueProcessing) {
            GearShopMenuUpdateAndRender();
            if (g_Menu->transitionEffectState == MENU_ANIMATION_DONE) {
                if (g_gearShopAvailableCharacterCount >= MENU_SHOULDER_BUTTON_MIN_CHARACTERS) {
                    g_Menu->pManager->shoulderButtonUiActive = 1;
                }
            }
            if (redrawWindows) {
                GearShopMenuRenderMenuStringsToVram(4, g_Menu->optionStrings, &g_GearShopSubmenuStringIds[stringIdOffset], (s8* ) g_Menu->pManager->shouldRenderStrings);
                GearShopMenuRevealSubMenuChoicePrims(0);
                redrawWindows = FALSE;
            }
            if (g_Menu->subMenuChoice != g_Menu->subMenuPrevChoice) {
                GearShopMenuSetMenuStringPosition(4, g_Menu->optionStrings, (s32) &g_GearShopSubmenuStringIds[stringIdOffset], &g_GearShopMenuStringPadding[stringIdOffset], g_Menu->pManager->shouldRenderStrings, g_Menu->subMenuChoice, 4, 0);
                GearShopMenuSetSubMenuChoicePrims(0);
                g_Menu->subMenuPrevChoice = g_Menu->subMenuChoice;
            }
            if (g_Menu->pGearStatusPanel->optionMarkerStates[0] == MENU_MARKER_STATE_IDLE) {
                g_Menu->pManager->isPanelActive[MENU_GEAR_SHOP_PANEL_STATS] = 1;
                g_Menu->pManager->isPanelActive[MENU_GEAR_SHOP_PANEL_EFFECTS] = 0;
            }

            switch (g_Menu->input) {
                case MENU_INPUT_CONFIRM:
                    g_Menu->pManager->shouldRenderPointerCursor = 0;
                    g_Menu->pManager->unk3 = 0;
                    g_Menu->pManager->shouldRenderSubmenuStrings = 0;
                    g_Menu->pManager->isPanelActive[MENU_GEAR_SHOP_PANEL_STATS] = 0;
                    GearShopMenuClearBytes(4, (s8* ) g_Menu->pManager->shouldRenderStrings);
                    GearShopMenuPlaySoundEffect(MENU_SOUND_CONFIRM);
                    GearShopMenuOpenGearPanel();
                    g_Menu->pManager->shoulderButtonUiActive = 0;
                    switch (g_Menu->mainMenuChoice) {              /* switch 2; irregular */
                        case MENU_MAIN_CHOICE_SELL:
                            GearShopMenuSellModeMenuHandleSelectedOption(1);
                            break;
                        case MENU_MAIN_CHOICE_BUY:
                            GearShopMenuPurchaseDialog(1, 0);
                            break;
                        case MENU_MAIN_CHOICE_TUNE_UP:
                            GearShopMenuTuneUpMenuHandleSelectedOption();
                            break;
                    }
                    GearShopMenuCloseGearPanel();
                    GearShopMenuUpdateAndRender();
                    GearShopMenuBuildGearStatsGraphics();
                    GearShopMenuUpdateAndRender();
                    g_Menu->pManager->shouldRenderPointerCursor = 1;
                    g_Menu->pManager->unk3 = 1;
                    g_Menu->pManager->shouldRenderSubmenuStrings = 1;
                    GearShopMenuRenderMenuStringsToVram(4, g_Menu->optionStrings, &g_GearShopSubmenuStringIds[stringIdOffset], (s8* ) g_Menu->pManager->shouldRenderStrings);
                    g_Menu->subMenuPrevChoice = MENU_CHOICE_NONE;
                case MENU_INPUT_LEFT:                             /* switch 1 */
                case MENU_INPUT_SQUARE:             /* switch 1 */
                case MENU_INPUT_TRIANGLE:           /* switch 1 */
                case MENU_INPUT_IDLE:                             /* switch 1 */
                    break;
                case MENU_INPUT_BACK:                             /* switch 1 */
                    continueProcessing = 0;
                    break;
                case MENU_INPUT_DOWN:                             /* switch 1 */
                    if (g_Menu->subMenuChoice != 0) {
                        *(s8*)&g_Menu->subMenuChoice -= 1;
                    } else {
                        g_Menu->subMenuChoice = g_Menu->subMenuNumChoices + 0xFF;
                    }
                    break;
                case MENU_INPUT_UP:                             /* switch 1 */
                    if ( ++g_Menu->subMenuChoice >= (u8) g_Menu->subMenuNumChoices) {
                        g_Menu->subMenuChoice = 0;
                    }
                    break;
                case MENU_INPUT_NEXT:                             /* switch 1 */
                    GearShopMenuChangeCurrentGear(0);
                    break;
                case MENU_INPUT_PREV:                            /* switch 1 */
                    GearShopMenuChangeCurrentGear(1);
                    break;
            }
    }
    g_Menu->pManager->shouldRenderPointerCursor = 0;
    g_Menu->pManager->unk3 = 0;
    GearShopMenuClearBytes(4, (s8* ) g_Menu->pManager->shouldRenderStrings);

    return 1;
}

void GearShopMenuInitializeGearView(void) {
    s32 firstAvailable = 0;

    LibGearInitialize(0x40);

    g_Menu->viewMatrix.m[0][0] = 0x546;
    g_Menu->viewMatrix.m[0][1] = -0xE39;
    g_Menu->viewMatrix.m[0][2] = 0x546;
    g_Menu->viewMatrix.m[1][0] = 0;
    g_Menu->viewMatrix.m[1][1] = 0;
    g_Menu->viewMatrix.m[1][2] = 0;
    g_Menu->viewMatrix.m[2][0] = 0;
    g_Menu->viewMatrix.m[2][1] = 0;
    g_Menu->viewMatrix.m[2][2] = 0;

    g_Menu->colorMatrix.m[0][0] = 0x600;
    g_Menu->colorMatrix.m[0][1] = 0;
    g_Menu->colorMatrix.m[0][2] = 0;
    g_Menu->colorMatrix.m[1][0] = 0x600;
    g_Menu->colorMatrix.m[1][1] = 0;
    g_Menu->colorMatrix.m[1][2] = 0;
    g_Menu->colorMatrix.m[2][0] = 0x600;
    g_Menu->colorMatrix.m[2][1] = 0;
    g_Menu->colorMatrix.m[2][2] = 0;

    g_LibGearColorMatrix = (s16*)&g_Menu->colorMatrix;
    SetBackColor(0x3C, 0x3C, 0x3C);

    g_Menu->gfxEnvs[0].otBuffer = g_MenuGfxEnvOtBuffer0[0];
    g_Menu->gfxEnvs[1].otBuffer = g_MenuGfxEnvOtBuffer0[1];

    g_Menu->pGearModelArchiveData[0] = HeapAlloc(sizeof(SystemMenuArchiveData), 0);
    bzero(g_Menu->pGearModelArchiveData[0], sizeof(SystemMenuArchiveData));

    g_Menu->pGearModelArchiveData[1] = HeapAlloc(sizeof(SystemMenuArchiveData), 0);
    bzero(g_Menu->pGearModelArchiveData[1], sizeof(SystemMenuArchiveData));

    while(g_Menu->availableCharacters[firstAvailable] == 0) {
        firstAvailable++;
    }

    g_gearShopCurrentGearId = g_GameState.characters[firstAvailable].gearId;

    GearShopMenuLoadGearModelFiles(g_gearShopCurrentGearId, 1);
    GearShopMenuSetAvailableCharacterCount();
}

void GearShopMenuFreeGearView(void) {
    while (g_Menu->transitionEffectState != MENU_ANIMATION_DONE) {
        GearShopMenuUpdateAndRender();
    }

    g_GearShopDebugEnabled = 0;
    g_Menu->pManager->isPanelActive[MENU_GEAR_SHOP_PANEL_MODEL] = 0;
    GearShopMenuUpdateAndRender();
    LibGearShutdown();
    g_Menu->pGearModelArchiveData[0]->isModelCreated = 0;
    g_Menu->pGearModelArchiveData[1]->isModelCreated = 0;
    HeapFree(g_Menu->pGearModelArchiveData[0]);
    HeapFree(g_Menu->pGearModelArchiveData[1]);
}

void GearShopMenuFillDressingRoomStats(MenuDressingRoom* pView, u_char gearId) {
    GameGear* pGear;
    GameCharacter* pPilot;
    u_short ether;
    int etherModifier;

    if(g_GameState.progressFlags & GAME_PROGRESS_EMERADA2_COPIED) {
        g_GearShopGearPilotIds[9] = 0xA;
    }

    pGear = &g_GameState.gears[gearId];
    pPilot = &g_GameState.characters[g_GearShopGearPilotIds[gearId]];

    pView->hp = pGear->hp;
    pView->maxHp = pGear->maxHp;
    pView->totalDefense = pGear->baseDefense + pGear->defenseFromEquipment;

    pView->totalEtherDefense = pPilot->etherDefense + pPilot->etherDefenseFromEquipment + pGear->etherDefenseFromEquipment + pGear->baseEtherDefense;
    pView->totalWeight = pGear->weight + pGear->weightFromEquipment;
    pView->unkAA = pGear->unk6A;
    pView->fuel = pGear->fuel;
    pView->maxFuel = pGear->maxFuel;

    ether = pGear->engineOutput * (pGear->attackPower + pGear->accessoryBonuses[GEAR_ACCESSORY_BONUS_ATTACK]);

    if(gearId == 0x5 || gearId == 0xD) {
        etherModifier = ((pGear->weaponData[0].attack + pGear->weaponData[2].attack) * 6) / 10;
        pView->totalAttack = etherModifier + ether;
    } else {
        pView->totalAttack = pGear->weaponData[0].attack + ether;
    }

    pView->totalResponsiveness = pGear->responsivenessFromFrame + pGear->responsivenessFromEquipment;
    pView->totalAgility = pGear->agility - pGear->weightPenalty;
    pView->totalEtherAmplification = pGear->etherAmplification;
    pView->unkB5 = pGear->unk9D;
    pView->guardReduction = pGear->guardReduction;
}

void GearShopMenuRecalculateGearStats(MenuDressingRoom* pDressingRoom, u8 gearId) {
    GearShopMenuApplyGearFrame(pDressingRoom, gearId);
    GearShopMenuApplyGearEngine(pDressingRoom, gearId);
    GearShopMenuApplyGearArmor(pDressingRoom, gearId);
    GearShopMenuApplyGearAccessories(pDressingRoom, gearId);
    GearShopMenuApplyGearWeapons(pDressingRoom, gearId);
}

void GearShopMenuApplyGearFrame(MenuDressingRoom* pDressingRoom, u_char gearIndex) {
    GameGear* pGear;
    GearFrame* pFrame;
    u_char previewId;

    pGear = &g_GameState.gears[gearIndex];
    pFrame = pDressingRoom->pGearFrames;
    previewId = pGear->frameId;
    pFrame = &pFrame[previewId];

    pGear->maxHp = pFrame->hp;

    pGear->weight = pFrame->weight;
    pGear->agility = pFrame->agility;
    pGear->etherAmplification = pFrame->etherAmplification;
    pGear->unk9D = pFrame->unk16;
    pGear->responsivenessFromFrame = pFrame->responsiveness;
    if (pGear->maxHp < pGear->hp) {
        pGear->hp = pGear->maxHp;
    }
}

void GearShopMenuApplyGearArmor(MenuDressingRoom* menu, u_char gearIndex) {
    GameGear* pGear;
    GearArmor* itemList;
    GearArmor* pItem;

    pGear = &g_GameState.gears[gearIndex];
    itemList = menu->pGearArmor
;
    pItem = &itemList[pGear->armorId];

    pGear->baseDefense = pItem->baseDefense;
    pGear->baseEtherDefense = pItem->baseEtherDefense;
}

void GearShopMenuApplyGearEngine(MenuDressingRoom* shopInfo, u8 gearId) {
    GameGear* pGear;
    GearEngine *item;
    u16 fuel;
    u8 itemId;

    pGear = &g_GameState.gears[gearId];
    itemId = pGear->engineId;
    item = shopInfo->pGearEngines;
    fuel = pGear->fuel;
    item = &item[itemId];

    pGear->maxFuel = item->maxFuel;
    pGear->engineOutput = item->powerOutput;
    pGear->unk3D = item->unkD;
    pGear->unk3E = item->attack;
    pGear->attack = item->attack;

    if (pGear->maxFuel < fuel) {
        pGear->fuel = pGear->maxFuel;
    }
}


void GearShopMenuApplyGearAccessories(MenuDressingRoom* dressingRoom, u8 gearId) {
    GameGear* pGear;
    GearAccessory* pAccessory;
    u8 accessoryInd;
    u8 i;
    u8 characterId;
    u16 *pFlags1, *pFlags2;

    pGear = &g_GameState.gears[gearId];
    characterId = g_GearShopGearPilotIds[gearId];

    pFlags1 = &g_GameState.skillRows[characterId].gearCommandMask;
    pFlags2 = &g_GameState.skillRows[characterId].statusFlags;

    pGear->defenseFromEquipment = 0;
    pGear->etherDefenseFromEquipment = 0;
    pGear->weightFromEquipment = 0;
    pGear->accessoryEffectFlags9 = 0;
    pGear->guardReductionFromEquipment = 0;
    pGear->responsivenessFromEquipment = 0;
    pGear->agilityFromEquipment = 0;
    pGear->accessoryHealTenths = 0;
    pGear->accessoryEffectFlags4 = 0;


    for(i = 0; i < 16; i++) {
        pGear->accessoryResistances[i] = 0;
    }

    for(i = 0; i < 4; i++) {
        pGear->agilityPenaltyOffsets[i] = 0;
    }

    for (i = 0; i < GEAR_ACCESSORY_BONUS_COUNT; i++) {
        pGear->accessoryBonuses[i] = 0;
    }

    pGear->etherAmplificationFromEquipment = 0;
    pGear->accessoryEffectFlags1 = 0;
    pGear->accessoryEffectFlags2 = 0;
    pGear->accessoryEffectFlags3 &= 0xF000;
    *pFlags1 &= 0xDB7F;

    for(accessoryInd = 0; accessoryInd < 3; accessoryInd++) {
        pAccessory = dressingRoom->pGearAccessories;
        pAccessory += pGear->accessorySlots[accessoryInd];

        pGear->defenseFromEquipment += pAccessory->defense;
        pGear->etherDefenseFromEquipment += pAccessory->etherDefense;
        pGear->weightFromEquipment += pAccessory->weight;
        pGear->guardReductionFromEquipment += pAccessory->guardReduction;
        pGear->responsivenessFromEquipment += pAccessory->responsiveness;

        for(i = 0; i < 4; i++) {
            pGear->agilityPenaltyOffsets[i] += pAccessory->agilityPenaltyOffsets[i];
        }

        switch(pAccessory->effectType) {
            case 1:
                pGear->accessoryEffectFlags1 |= pAccessory->effectFlags;
                break;
            case 2:
                pGear->accessoryEffectFlags2 |= pAccessory->effectFlags;
                break;
            case 3:
                pGear->accessoryEffectFlags3 |= pAccessory->effectFlags;
                break;
            case 4:
                for(i = 0; i < 16; i++) {
                    pGear->accessoryEffectFlags4 |= pAccessory->effectFlags;
                    if(pAccessory->effectFlags & (0x8000 >> i)) {
                        pGear->accessoryResistances[i] += pAccessory->effectAmount;
                    }
                }
                break;
            case 5:
                pGear->accessoryHealTenths += pAccessory->effectFlags;
                break;
            case 6:
                if( (*pFlags1 & 0x1000) && (*pFlags1 & 0x800) )
                    *pFlags1 |= 0x400;
                break;
            case 7:
                if( (*pFlags1 & 0x200) && (*pFlags1 & 0x100) )
                    *pFlags1 |= 0x80;
                break;
            case 8:
                if( (*pFlags1 & 0x40) && (*pFlags1 & 0x20) ) {
                    *pFlags1 |= 0x10;
                }
                break;
            case 9:
                pGear->accessoryEffectFlags9 |= pAccessory->effectFlags;
            case 10:
                pGear->accessoryBonuses[GEAR_ACCESSORY_BONUS_ATTACK] += (u8) pAccessory->effectFlags;
                break;
            case 11:
                pGear->accessoryBonuses[GEAR_ACCESSORY_BONUS_CHARGE] += (u8) pAccessory->effectFlags;
                break;
        }
    }

    pGear->weightPenalty = GearShopMenuGetGearWeightClassExcess(gearId);
    if (pGear->accessoryHealTenths) {
        *pFlags2 |= 0x8000;
    }
    else if (gearId == g_GameState.characters[g_GearShopGearPilotIds[gearId]].gearId) {
        *pFlags2 &= 0x7FFF;
    }
}

void GearShopMenuApplyGearWeapons(MenuDressingRoom* dressingRoom, u8 gearId) {
    GameGear* pGear = &g_GameState.gears[gearId];
    GearWeapon *pList = dressingRoom->pGearWeapons;
    GearWeapon *pWeapon;

    pWeapon = dressingRoom->pGearWeapons;
    pWeapon += pGear->weaponId[0];
    pGear->weaponData[0].attack = pWeapon->attack;
    pGear->weaponData[0].flags = pWeapon->flags;
    pGear->weaponData[0].chance = pWeapon->chance;
    pGear->weaponData[0].conditionKind = pWeapon->conditionKind;

    pGear->weaponFileIndex = pWeapon->weaponFileIndex;
    pGear->weaponAnimIndexBase[0] = pWeapon->weaponAnimIndexBase[0];
    pGear->weaponAnimIndexBase[1] = pWeapon->weaponAnimIndexBase[1];
    pGear->weaponAnimIndexBase[2] = pWeapon->weaponAnimIndexBase[2];

    if (pGear->weaponData[0].conditionKind == MENU_WEAPON_CONDITION_EQUIP_FLAGS) {
        pGear->accessoryEffectFlags3 = pGear->accessoryEffectFlags3 & 0xFFF;
        pGear->accessoryEffectFlags3 |= pGear->weaponData[0].flags;
    }
    if ((gearId == 5) || (gearId == 0xD)) {
        pWeapon = dressingRoom->pGearWeapons;
        pWeapon += pGear->extraWeaponIds[0];

        pGear->weaponData[0].attack = pWeapon->attack;
        pGear->weaponData[0].flags = pWeapon->flags;
        pGear->weaponData[0].chance = pWeapon->chance;
        pGear->weaponData[0].conditionKind = pWeapon->conditionKind;
        pGear->weaponAnimIndexBase[0] = pWeapon->weaponAnimIndexBase[0];

        pWeapon = dressingRoom->pGearWeapons;
        pWeapon += pGear->extraWeaponIds[1];
        pGear->weaponData[1].attack = pWeapon->attack;
        pGear->weaponData[1].flags = pWeapon->flags;
        pGear->weaponData[1].chance = pWeapon->chance;
        pGear->weaponData[1].conditionKind = pWeapon->conditionKind;
        pGear->weaponAnimIndexBase[1] = pWeapon->weaponAnimIndexBase[1];

        pWeapon = dressingRoom->pGearWeapons;
        pWeapon += pGear->extraWeaponIds[3];
        pGear->weaponData[2].attack = pWeapon->attack;
        pGear->weaponData[2].flags = pWeapon->flags;
        pGear->weaponData[2].chance = pWeapon->chance;
        pGear->weaponData[2].conditionKind = pWeapon->conditionKind;
        pGear->weaponAnimIndexBase[2] = pWeapon->weaponAnimIndexBase[2];
    }
}

s32 GearShopMenuGetGearWeightClassExcess(u8 index) {
    GameGear* pGear;
    s32 penalty;
    u8 result;

    pGear = &g_GameState.gears[index];
    penalty = (s32) ((pGear->weightFromEquipment / MENU_WEIGHT_POINTS_PER_CLASS) - pGear->baseWeightClass) / 2;
    result = penalty;
    if (penalty << 16 < 0) {
        result = 0;
    }
    return result;
}
