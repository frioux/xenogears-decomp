#include "common.h"
#include "psyq/libgpu.h"
#include "battle/battle_work.h"
#include "battle/actor.h"
#include "battle/state.h"
#include "battle/menu.h"
#include "battle/scene.h"
#include "system/kernel.h"
#include "battle_end/results.h"
#include "system/string.h"
#include "system/graphics.h"
#include "system/menu_resource_polys.h"

// Packages the panel list built at gfx+0x46A0 holds; BattleAddSpriteColumnPrimLists
// adds all of them every frame.
#define BATTLE_PANEL_LIST_PACKAGE_COUNT 20
// Steps a move advances per frame: BattleInitPanelMove queues this many, each adding
// xStep / yStep to the sprite's offsets.
#define BATTLE_MOVE_STEPS_PER_FRAME 6
// The status icons of the gear panel blink: drawn for the first frames of every period.
#define BATTLE_ICON_BLINK_ON_FRAMES 15
#define BATTLE_ICON_BLINK_PERIOD 21

extern s32 g_BattleRenderString;
// the per-slot table family (stride 0x170) seen from the slot's value pair:
// state.fuel is the slot's current value, state.maxFuel the value it is filled to
// the same table family seen from its other fields: the entry's +0x50 word and the
// two +0xA8 words, indexed 0xB8 words apart (the 0x170-byte stride)
extern BattleSlotGraphics *g_BattleSlotGraphics[];





// Adds every visible part of the battle HUD to the ordering table.
void BattleAddHudPrimLists(void) {
    s32 i;

    for (i = 0; i < g_BattleDisplayState->primRowCount; i++) {
        AddPrim(g_BattleStateWork.pOt + 1, &g_BattleGraphicsWork->gaugeMarks[g_BattleDisplayState->primRowStart + i * 2]);
    }

    for (i = 0; i < 4; i++) {
        BattleAddPrimListToOT((u8 *)g_BattleGraphicsWork->panelPrims[i], g_BattleDisplayState->panelPackageCounts[i],
                              g_BattleDisplayState->panelPrimStart[i]);
    }

    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (g_BattleDisplayState->panelPending[i] != 0) {
            switch (g_BattleGraphicsWork->digitPanels[i].status) {
            case BATTLE_DIGIT_PANEL_GAUGE:
                BattleAddPrimListToOT((u8 *)g_BattleGraphicsWork->digitPanels[i].lists[0], g_BattleGraphicsWork->digitPanels[i].packageCount[0],
                                      g_BattleGraphicsWork->digitPanels[i].primStart);
                break;
            case BATTLE_DIGIT_PANEL_FUEL:
                BattleAddPrimListToOT((u8 *)g_BattleGraphicsWork->digitPanels[i].lists[1], g_BattleGraphicsWork->digitPanels[i].packageCount[1],
                                      g_BattleGraphicsWork->digitPanels[i].primStart);
                break;
            }
            BattleAddPrimListToOT((u8 *)g_BattleGraphicsWork->valuePrims[i], g_BattleDisplayState->valueSpriteCount[i],
                                  g_BattleDisplayState->valueSpritePrimStart[i]);
        }
    }

    if (g_BattleDisplayState->actorSpriteActive != 0) {
        BattleAddPrimListToOT((u8 *)g_BattleGraphicsWork->actorSpritePrims, g_BattleDisplayState->actorSpritePackageCount,
                              g_BattleDisplayState->actorSpritePrimStart);
    }

    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        BattleAddPrimListToOT((u8 *)g_BattleGraphicsWork->statPrims[i], g_BattleDisplayState->statSpriteCount[i],
                              g_BattleDisplayState->statDigitPrimStart[i]);
    }

    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (g_BattleStateWork.slots[i].actorId != BATTLE_SLOT_CHARACTER_NONE) {
            BattleAddPrimListToOT((u8 *)g_BattleGraphicsWork->slotListPrims[i], 1, g_BattleDisplayState->slotListPrimStart);
            if (g_BattleDisplayState->panelPending[i] != 0) {
                BattleAddPrimListToOT((u8 *)g_BattleGraphicsWork->slotPanelPrims[i], g_BattleDisplayState->slotPanelPackageCounts[i],
                                      g_BattleDisplayState->slotPanelPrimStart);
                AddPrim(g_BattleStateWork.pOt + 1, &g_BattleGraphicsWork->gauges[i * 2 + g_BattleStateWork.bufferIndex]);
            }
        }
    }
}

void BattleAddTilePrimLists(void) {
    s32 i;
    s32 offset;
    BattleWork *pWork;

    if (g_BattleDisplayState->primListsPending == 0) {
        return;
    }

    i = 0;
    offset = 0x641C;
    do {
        pWork = g_BattleDisplayState;
        BattleAddPrimListToOT((u8 *)(offset + (s32)g_BattleGraphicsWork), pWork->packageCounts[i], pWork->primStart);
        offset += 0xFA0;
        i++;
    } while (i < 2);
}

void BattleAddColumnAndCursorPrimLists(void) {
    if (g_BattleDisplayState->spriteColumnPending != 0) {
        BattleAddPrimListToOT((u8 *)g_BattleGraphicsWork->spriteColumnPrims, g_BattleDisplayState->spriteColumnPackageCount, g_BattleDisplayState->spriteColumnPrimStart);
    }

    if (g_BattleDisplayState->cursorPending != 0) {
        BattleAddPrimListToOT((u8 *)g_BattleGraphicsWork->cursorPrims, g_BattleDisplayState->cursorPackageCount, g_BattleDisplayState->cursorPrimStart);
    }

    if (g_BattleDisplayState->menuColumnPending != 0) {
        BattleAddPrimListToOT((u8 *)g_BattleGraphicsWork->menuColumnPrims, g_BattleDisplayState->menuColumnPackageCount, g_BattleDisplayState->menuColumnPrimStart);
    }
}

void BattleAddGaugeBarAndWindowPrims(void) {
    BattleSlotGraphics *pSlot;
    s32 i;

    AddPrim(g_BattleStateWork.pOt + 1, &g_BattleGraphicsWork->drawModes[g_BattleStateWork.bufferIndex + 2]);

    for (i = 0; i < 4; i++) {
        if (g_BattleDisplayState->panelActive[i] != 0 && g_BattleDisplayMode == BATTLE_DISPLAY_MODE_HUD) {
            AddPrim(g_BattleStateWork.pOt + 1, &g_BattleGraphicsWork->gaugeBars[i * 2 + g_BattleDisplayState->panelPrimStart[i]]);
        }
    }

    AddPrim(g_BattleStateWork.pOt + 1, &g_BattleGraphicsWork->drawModes[g_BattleStateWork.bufferIndex]);

    for (i = 0; i < 7; i++) {
        if (g_BattleDisplayState->primFlags[i] != 0) {
            pSlot = g_BattleSlotGraphics[i];
            BattleAddPrimListToOT((u8 *)pSlot->packagePrims, pSlot->packageCount, pSlot->packagePrimStart);
            AddPrim(g_BattleStateWork.pOt + 1, &pSlot->tilePrims[2][pSlot->packagePrimStart]);
            AddPrim(g_BattleStateWork.pOt + 1, &pSlot->tilePrims[2][pSlot->packagePrimStart + 2]);
            AddPrim(g_BattleStateWork.pOt + 1, &pSlot->tilePrims[3][pSlot->packagePrimStart]);
            AddPrim(g_BattleStateWork.pOt + 1, &pSlot->tilePrims[3][pSlot->packagePrimStart + 2]);
            AddPrim(g_BattleStateWork.pOt + 1, &pSlot->tilePrims[0][pSlot->packagePrimStart]);
            AddPrim(g_BattleStateWork.pOt + 1, &pSlot->tilePrims[0][pSlot->packagePrimStart + 2]);
            AddPrim(g_BattleStateWork.pOt + 1, &pSlot->tilePrims[1][pSlot->packagePrimStart]);
            AddPrim(g_BattleStateWork.pOt + 1, &pSlot->tilePrims[1][pSlot->packagePrimStart + 2]);
            AddPrim(g_BattleStateWork.pOt + 1, &pSlot->prims[pSlot->packagePrimStart]);
            AddPrim(g_BattleStateWork.pOt + 1, &pSlot->drawModes[pSlot->packagePrimStart]);
        }
    }
}

void BattleRenderSlotStatDigits(void) {
    s32 flagOfs;
    s32 i;
    s32 offset;
    s32 shadeMode;

    for (i = 0, offset = 0; i < MAX_PARTY_MEMBERS; i++, offset += BATTLE_ACTOR_SLOT_STRIDE) {
        if (g_BattleDisplayState->statRedrawPending[i] != 0) {
            g_BattleDisplayState->statSpriteCount[i] = 0;
            g_BattleDisplayState->valueSpriteCount[i] = 0;
            flagOfs = i * BATTLE_SLOT_FLAGS_STRIDE; // also what keeps retail's sll in the 0x7F test's delay slot
            if (g_BattleStateWork.slots[i].actorId != BATTLE_SLOT_CHARACTER_NONE) {
                BattleRenderSlotGaugeDigits(i);
                shadeMode = BattleBuildSlotHpDigits(i, g_BattleSlotInGear[flagOfs]);
                if (g_BattleSlotInGear[flagOfs] != 0) {
                    BattleRenderSlotGearHpDigits(i, shadeMode);
                } else {
                    BattleRenderSlotHpAndMaxHpDigits(i, shadeMode);
                }
                g_BattleDisplayState->statDigitPrimStart[i] = *(u8 *)&g_BattleStateWork.bufferIndex;
                g_BattleDisplayState->statRedrawPending[i] = 0;
            }
        }
    }
}
void BattleAddTextQuadPrims(void) {
    if (g_BattleGraphicsWork->pPacketPrims->textPending == 0) {
        return;
    }

    AddPrim(g_BattleStateWork.pOt + 1, &g_BattleGraphicsWork->pPacketPrims->textQuads[0][g_BattleGraphicsWork->pPacketPrims->textPrimStart]);
    AddPrim(g_BattleStateWork.pOt + 1, &g_BattleGraphicsWork->pPacketPrims->textQuads[1][g_BattleGraphicsWork->pPacketPrims->textPrimStart]);
    AddPrim(g_BattleStateWork.pOt + 1, &g_BattleGraphicsWork->pPacketPrims->textQuads[2][g_BattleGraphicsWork->pPacketPrims->textPrimStart]);
    AddPrim(g_BattleStateWork.pOt + 1, &g_BattleGraphicsWork->pPacketPrims->textQuads[3][g_BattleGraphicsWork->pPacketPrims->textPrimStart]);
}
void BattleAddIconQuadPrims(void) {
    AddPrim(g_BattleStateWork.pOt + 1, &g_BattleGraphicsWork->pPacketPrims->rowIconQuads[g_BattleGraphicsWork->pPacketPrims->cellPrimStart]);
    AddPrim(g_BattleStateWork.pOt + 1, &g_BattleGraphicsWork->pPacketPrims->targetIconQuads[g_BattleGraphicsWork->pPacketPrims->cellPrimStart]);
}
void BattleAddLineQuadPrims(void) {
    AddPrim(g_BattleStateWork.pOt + 1, &g_BattleGraphicsWork->pPacketPrims->lineQuads[0][g_BattleGraphicsWork->pPacketPrims->cellPrimStart]);
    AddPrim(g_BattleStateWork.pOt + 1, &g_BattleGraphicsWork->pPacketPrims->lineQuads[1][g_BattleGraphicsWork->pPacketPrims->cellPrimStart]);
}

void BattleAddDisplayStatePrims(void) {
    switch (g_BattleDisplayState->primState) {
    case BATTLE_PRIM_STATE_ABILITY_MENU:
        BattleAddTextQuadPrims();
        if (g_BattleGraphicsWork->pPacketPrims->textPending != 0) {
            AddPrim(g_BattleStateWork.pOt + 1, &g_BattleGraphicsWork->pPacketPrims->cellPanelQuads[g_BattleGraphicsWork->pPacketPrims->numberPrimStart]);
            AddPrim(g_BattleStateWork.pOt + 1, &g_BattleGraphicsWork->pPacketPrims->numberQuads[0][g_BattleGraphicsWork->pPacketPrims->numberPrimStart]);
            AddPrim(g_BattleStateWork.pOt + 1, &g_BattleGraphicsWork->pPacketPrims->numberQuads[1][g_BattleGraphicsWork->pPacketPrims->numberPrimStart]);
            AddPrim(g_BattleStateWork.pOt + 1, &g_BattleGraphicsWork->pPacketPrims->numberQuads[2][g_BattleGraphicsWork->pPacketPrims->numberPrimStart]);
            AddPrim(g_BattleStateWork.pOt + 1, &g_BattleGraphicsWork->pPacketPrims->numberQuads[3][g_BattleGraphicsWork->pPacketPrims->numberPrimStart]);
            AddPrim(g_BattleStateWork.pOt + 1, &g_BattleGraphicsWork->pPacketPrims->cellFrameQuads[g_BattleGraphicsWork->pPacketPrims->numberPrimStart]);
        }
        if (g_BattleGraphicsWork->pPacketPrims->cellPending != 0) {
            if (g_BattleGraphicsWork->pPacketPrims->digitCount != 0) {
                AddPrim(g_BattleStateWork.pOt + 1, &g_BattleGraphicsWork->pPacketPrims->cellIconQuads[g_BattleGraphicsWork->pPacketPrims->numberPrimStart]);
            }
            AddPrim(g_BattleStateWork.pOt + 1, &g_BattleGraphicsWork->pPacketPrims->titleQuads[g_BattleGraphicsWork->pPacketPrims->cellPrimStart]);
            BattleAddPrimListToOT(
                g_BattleGraphicsWork->pPacketPrims->digitQuads,
                g_BattleGraphicsWork->pPacketPrims->digitCount,
                g_BattleGraphicsWork->pPacketPrims->cellPrimStart);
            BattleAddLineQuadPrims();
            BattleAddIconQuadPrims();
        }
        break;
    case BATTLE_PRIM_STATE_COMMAND_GRID:
        BattleAddTextQuadPrims();
        if (g_BattleGraphicsWork->pPacketPrims->cellPending != 0) {
            AddPrim(g_BattleStateWork.pOt + 1, &g_BattleGraphicsWork->pPacketPrims->titleQuads[g_BattleGraphicsWork->pPacketPrims->cellPrimStart]);
            AddPrim(g_BattleStateWork.pOt + 1, &g_BattleGraphicsWork->pPacketPrims->digitQuads[g_BattleGraphicsWork->pPacketPrims->cellPrimStart]);
        }
        if (g_BattleGraphicsWork->pPacketPrims->labelDrawn != 0) {
            BattleAddIconQuadPrims();
            BattleAddLineQuadPrims();
        }
        break;
    case BATTLE_PRIM_STATE_COMBO_MENU:
        BattleAddTextQuadPrims();
        if (g_BattleGraphicsWork->pPacketPrims->numberPending != 0) {
            AddPrim(g_BattleStateWork.pOt + 1, &g_BattleGraphicsWork->pPacketPrims->gouraudQuads[g_BattleGraphicsWork->pPacketPrims->numberPrimStart]);
            AddPrim(g_BattleStateWork.pOt + 1, &g_BattleGraphicsWork->pPacketPrims->flatQuads[g_BattleGraphicsWork->pPacketPrims->numberPrimStart]);
        }
        break;
    case BATTLE_PRIM_STATE_COMMAND_LIST:
        BattleAddTextQuadPrims();
        if (g_BattleGraphicsWork->pPacketPrims->cellPending != 0) {
            if (g_BattleGraphicsWork->pPacketPrims->digitCount != 0) {
                AddPrim(g_BattleStateWork.pOt + 1, &g_BattleGraphicsWork->pPacketPrims->cellIconQuads[g_BattleGraphicsWork->pPacketPrims->numberPrimStart]);
            }
            AddPrim(g_BattleStateWork.pOt + 1, &g_BattleGraphicsWork->pPacketPrims->titleQuads[g_BattleGraphicsWork->pPacketPrims->cellPrimStart]);
            BattleAddLineQuadPrims();
            BattleAddIconQuadPrims();
        }
        break;
    case BATTLE_PRIM_STATE_AMMO_WINDOW:
        BattleAddTextQuadPrims();
        break;
    }
}

void BattleAddSpriteColumnPrimLists(void) {
    u16 counter;

    if (g_BattleDisplayState->actorPrimListsPending != 0) {
        BattleAddPrimListToOT((u8 *)g_BattleSpriteColumnWork->attackLevelAddPrims, g_BattleSpriteColumnWork->packageCount[7],
                      g_BattleSpriteColumnWork->primStart[3]);
        BattleAddPrimListToOT((u8 *)g_BattleSpriteColumnWork->fuelDigitPrims, g_BattleSpriteColumnWork->packageCount[12],
                      g_BattleSpriteColumnWork->primStart[8]);
        BattleAddPrimListToOT((u8 *)g_BattleSpriteColumnWork->maxFuelDigitPrims, g_BattleSpriteColumnWork->packageCount[13],
                      g_BattleSpriteColumnWork->primStart[9]);
        BattleAddPrimListToOT((u8 *)g_BattleSpriteColumnWork->attackLevelSubPrims, g_BattleSpriteColumnWork->packageCount[15],
                      g_BattleSpriteColumnWork->primStart[11]);
    }

    if (g_BattleDisplayState->gearPanelActive == 0) {
        return;
    }

    BattleAddPrimListToOT((u8 *)g_BattleSpriteColumnWork->randomGlyphPrims, BATTLE_PANEL_LIST_PACKAGE_COUNT,
                  g_BattleSpriteColumnWork->panelPrimStart);
    BattleAddPrimListToOT((u8 *)g_BattleSpriteColumnWork->spriteA8Prims, g_BattleSpriteColumnWork->packageCount[0],
                  g_BattleSpriteColumnWork->primStart[15]);
    BattleAddPrimListToOT((u8 *)g_BattleSpriteColumnWork->columnAddPrims, g_BattleSpriteColumnWork->packageCount[4],
                  g_BattleSpriteColumnWork->primStart[0]);

    counter = g_BattleSpriteColumnWork->columnCounter + 1;
    g_BattleSpriteColumnWork->columnCounter = counter;
    if ((s16)counter < BATTLE_ICON_BLINK_ON_FRAMES) {
        BattleAddPrimListToOT((u8 *)g_BattleSpriteColumnWork->statusIconPrims, g_BattleSpriteColumnWork->listPackageCount,
                      g_BattleSpriteColumnWork->listPrimStart);
    } else if ((s16)counter >= BATTLE_ICON_BLINK_PERIOD) {
        g_BattleSpriteColumnWork->columnCounter = 0;
    }

    BattleAddPrimListToOT((u8 *)g_BattleSpriteColumnWork->boosterPrims, g_BattleSpriteColumnWork->packageCount[5],
                  g_BattleSpriteColumnWork->primStart[1]);
    BattleAddPrimListToOT((u8 *)g_BattleSpriteColumnWork->unk3E30, g_BattleSpriteColumnWork->packageCount[6],
                  g_BattleSpriteColumnWork->primStart[2]);
    BattleAddPrimListToOT((u8 *)g_BattleSpriteColumnWork->attackDigitPrims, g_BattleSpriteColumnWork->packageCount[8],
                  g_BattleSpriteColumnWork->primStart[4]);
    BattleAddPrimListToOT((u8 *)g_BattleSpriteColumnWork->hyperChanceDigitPrims, g_BattleSpriteColumnWork->packageCount[9],
                  g_BattleSpriteColumnWork->primStart[5]);
    BattleAddPrimListToOT((u8 *)g_BattleSpriteColumnWork->penaltyDigitPrims, g_BattleSpriteColumnWork->packageCount[10],
                  g_BattleSpriteColumnWork->primStart[6]);
    BattleAddPrimListToOT((u8 *)g_BattleSpriteColumnWork->agilityDigitPrims, g_BattleSpriteColumnWork->packageCount[11],
                  g_BattleSpriteColumnWork->primStart[7]);
    BattleAddPrimListToOT((u8 *)g_BattleSpriteColumnWork->columnSubPrims, g_BattleSpriteColumnWork->packageCount[14],
                  g_BattleSpriteColumnWork->primStart[10]);
    BattleAddPrimListToOT((u8 *)g_BattleSpriteColumnWork->cursorRowPrims, g_BattleSpriteColumnWork->animPackageCount,
                  g_BattleSpriteColumnWork->animPrimStart);
    BattleAddPrimListToOT((u8 *)g_BattleSpriteColumnWork->cursorColumnPrims, g_BattleSpriteColumnWork->packageCount[1],
                  g_BattleSpriteColumnWork->primStart[16]);
    BattleAddPrimListToOT((u8 *)g_BattleSpriteColumnWork->cursorSpriteB9Prims, g_BattleSpriteColumnWork->packageCount[2],
                  g_BattleSpriteColumnWork->primStart[17]);
    BattleAddPrimListToOT((u8 *)g_BattleSpriteColumnWork->cursorSprite82Prims, g_BattleSpriteColumnWork->packageCount[3],
                  g_BattleSpriteColumnWork->primStart[18]);
}
void BattleUpdatePulseTriangles(void) {
    s32 i;

    if (g_BattleDisplayState->pulseTriangleActive == 0) {
        return;
    }

    if (g_BattlePulseTrianglePrims->fading != 0) {
        g_BattlePulseTrianglePrims->fade.value -= 4;
        if (g_BattlePulseTrianglePrims->fade.value < 0x40) {
            g_BattlePulseTrianglePrims->fading = 0;
            g_BattlePulseTrianglePrims->fade.value = 0x40;
        }
    } else {
        g_BattlePulseTrianglePrims->fade.value += 4;
        if (g_BattlePulseTrianglePrims->fade.value >= 0x100) {
            g_BattlePulseTrianglePrims->fading = 1;
            g_BattlePulseTrianglePrims->fade.value = 0xFC;
        }
    }

    i = 0;
    do {
        if (g_BattlePulseTrianglePrims->enabled[i] != 0) {
            // Retail re-derives the packet address at each store instead of keeping it in
            // a register, which only the explicit offset form above produces; the typed
            // g_BattlePulseTrianglePrims->prims[i] form shares it and measures 91.78%.
            ((POLY_G3 *)((i * 2 + g_BattlePulseTrianglePrims->firstPrim) * sizeof(POLY_G3) +
                         (s32)g_BattlePulseTrianglePrims))
                ->r0 = g_BattlePulseTrianglePrims->fade.level;
            ((POLY_G3 *)((i * 2 + g_BattlePulseTrianglePrims->firstPrim) * sizeof(POLY_G3) +
                         (s32)g_BattlePulseTrianglePrims))
                ->g0 = 0;
            ((POLY_G3 *)((i * 2 + g_BattlePulseTrianglePrims->firstPrim) * sizeof(POLY_G3) +
                         (s32)g_BattlePulseTrianglePrims))
                ->b0 = 0;
            AddPrim(g_BattleStateWork.pOt + 1,
                    (u8 *)((i * 2 + g_BattlePulseTrianglePrims->firstPrim) * sizeof(POLY_G3) +
                           (s32)g_BattlePulseTrianglePrims));
        }
        i++;
    } while (i < 4);
}
void BattleAddThreePrimLists(void) {
    if (g_BattleDisplayState->spriteWorkListsPending == 0) {
        return;
    }

    BattleAddPrimListToOT((u8 *)g_BattleSpriteColumnWork->textRowPrims, g_BattleSpriteColumnWork->packageCount[16],
                  g_BattleSpriteColumnWork->primStart[12]);
    BattleAddPrimListToOT((u8 *)g_BattleSpriteColumnWork->commandRowPrims, g_BattleSpriteColumnWork->packageCount[17],
                  g_BattleSpriteColumnWork->primStart[13]);
    BattleAddPrimListToOT((u8 *)g_BattleSpriteColumnWork->statusPrims, g_BattleSpriteColumnWork->packageCount[18],
                  g_BattleSpriteColumnWork->primStart[14]);
}

void BattleAddPackagePrimAndString(void) {
    if (g_BattleDisplayState->packagePending != 0) {
        AddPrim(g_BattleStateWork.pOt + 1, &g_BattlePrimPool->prims[g_BattlePrimPool->primIndex]);
    }

    if (g_BattleDisplayState->stringPending != 0) {
        SystemStringUpdateAndDraw(g_BattleRenderString, g_BattleStateWork.pOt + 1, g_BattleStateWork.bufferIndex);
    }
}

// One POLY_FT4 per visible text slot: slot 0 at the top of the screen, the
// others along the bottom, two rows of text per texture row pair.
void BattleAddTextSlotPrims(void) {
    s32 i;

    for (i = 0; i < BATTLE_TEXT_SLOT_COUNT; i++) {
        if (g_BattleTextSlots[i].enabled != 0) {
            if (i == 0) {
                BattleSetPolyFT4RectH13(&g_BattleTextSlots[i].polys[g_BattleStateWork.bufferIndex],
                                        0x40 - (g_BattleTextSlots[i].textWidth >> 1), 0x2C, 0, 0,
                                        g_BattleTextSlots[i].textWidth);
            } else {
                BattleSetPolyFT4RectH13(&g_BattleTextSlots[i].polys[g_BattleStateWork.bufferIndex],
                                        0x9A - (g_BattleTextSlots[i].textWidth >> 1), 0xCA, 0,
                                        (i / 2) * 13, g_BattleTextSlots[i].textWidth);
            }
            AddPrim(g_BattleStateWork.pOt + 1, &g_BattleTextSlots[i].polys[g_BattleStateWork.bufferIndex]);
        }
    }
}

void BattleBuildSlotGaugePrims(void) {
    s32 slot;
    u32 value;
    u32 full;
    u32 width;

    for (slot = 0; slot < MAX_PARTY_MEMBERS; slot++) {
        switch (g_BattleGraphicsWork->digitPanels[slot].status) {
        case BATTLE_DIGIT_PANEL_GAUGE:
            // a value bar: two pixels per unit of the slot's display value, drawn green
            setXY4(&g_BattleGraphicsWork->gauges[slot * 2 + g_BattleStateWork.bufferIndex],
                   slot * 0x60 + (g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot] + 0x28), 0x22,
                   slot * 0x60 + (g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot] + 0x28) + g_BattleSlotMenuStatus[slot].storedGauge * 2, 0x22,
                   slot * 0x60 + (g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot] + 0x28), 0x26,
                   slot * 0x60 + (g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot] + 0x28) + g_BattleSlotMenuStatus[slot].storedGauge * 2, 0x26);
            setRGB0(&g_BattleGraphicsWork->gauges[slot * 2 + g_BattleStateWork.bufferIndex], 0, 0xFF, 0);
            setRGB1(&g_BattleGraphicsWork->gauges[slot * 2 + g_BattleStateWork.bufferIndex], 0, 0xFF, 0);
            break;
        case BATTLE_DIGIT_PANEL_FUEL:
            value = g_BattleWorkBlock.slots[slot].state.fuel;
            full = g_BattleWorkBlock.slots[slot].state.maxFuel;
            // the gauge is 56 pixels wide at 100 percent
            width = value * 100 / full * 5600 / 10000;
            setXY4(&g_BattleGraphicsWork->gauges[slot * 2 + g_BattleStateWork.bufferIndex],
                   slot * 0x60 + (g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot] + 0x28), 0x22,
                   slot * 0x60 + 0x28 + g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot] + width, 0x22,
                   slot * 0x60 + (g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot] + 0x28), 0x26,
                   slot * 0x60 + 0x28 + g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot] + width, 0x26);
            if (value >= full / 4) {
                setRGB0(&g_BattleGraphicsWork->gauges[slot * 2 + g_BattleStateWork.bufferIndex], 0, 0, 0xFF);
                setRGB1(&g_BattleGraphicsWork->gauges[slot * 2 + g_BattleStateWork.bufferIndex], 0, 0, 0xFF);
            } else if (value >= full / 8) {
                setRGB0(&g_BattleGraphicsWork->gauges[slot * 2 + g_BattleStateWork.bufferIndex], 0xFF, 0xFF, 0);
                setRGB1(&g_BattleGraphicsWork->gauges[slot * 2 + g_BattleStateWork.bufferIndex], 0xFF, 0xFF, 0);
            } else {
                setRGB0(&g_BattleGraphicsWork->gauges[slot * 2 + g_BattleStateWork.bufferIndex], 0xFF, 0x7F, 0x7F);
                setRGB1(&g_BattleGraphicsWork->gauges[slot * 2 + g_BattleStateWork.bufferIndex], 0xFF, 0x7F, 0x7F);
            }
            break;
        }
    }
}

// Draws each party slot's gauge: the bar under its panel while the panel is being built
// (the countdown timer), otherwise the vertical bar at the bottom left.
void BattleBuildPartyGaugePrims(void) {
    s32 slot;
    s32 width[4];
    s32 flagsOff;
    u16 clut;

    BattleBuildSlotGaugePrims();
    g_BattleDisplayState->panelActive[3] = 0;
    for (slot = 0; slot < MAX_PARTY_MEMBERS; slot++) {
        flagsOff = slot * BATTLE_SLOT_FLAGS_STRIDE;
        if (g_BattleStateWork.slots[slot].actorId != BATTLE_SLOT_CHARACTER_NONE) {
            if (width[slot] < 0) {
                width[slot] = 0;
            }
            if (g_BattleDisplayState->panelMode[slot] == BATTLE_PANEL_MODE_BUILD) {
                width[slot] = (100 - (g_BattleTurnState.countdowns[slot] * 100) / g_BattleTurnState.countdownStarts[slot]) * 5600 / 10000;
                setXY4(&g_BattleGraphicsWork->gaugeBars[slot * 2 + g_BattleStateWork.bufferIndex],
                       g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot] + slot * 0x60 + 0x2D, 0x1A,
                       slot * 0x60 + (g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot] + 0x2C) + ((u16)width[slot] + 1), 0x1A,
                       g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot] + slot * 0x60 + 0x2D, 0x1E,
                       slot * 0x60 + (g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot] + 0x2C) + ((u16)width[slot] + 1), 0x1E);
                setUVWH(&g_BattleGraphicsWork->gaugeBars[slot * 2 + g_BattleStateWork.bufferIndex],
                        (g_BattleGraphicsWork->tiles[0].texPageX & 0x3F) << 1, g_BattleGraphicsWork->tiles[0].texPageY, width[slot] * 2, 4);
                if (((g_BattleWorkBlock.slots[slot].activeEffectFlags3 | g_BattleWorkBlock.slots[slot].accessoryEffectFlags3) & 0x8000) != 0) {
                    clut = g_BattleGraphicsWork->gaugeCluts[3];
                } else if ((g_BattleWorkBlock.slots[slot].activeEffectFlags1 & 0x1000) != 0) {
                    clut = g_BattleGraphicsWork->gaugeCluts[2];
                } else {
                    clut = g_BattleGraphicsWork->gaugeCluts[0];
                }
                g_BattleGraphicsWork->gaugeBars[slot * 2 + g_BattleStateWork.bufferIndex].clut = clut;
                g_BattleDisplayState->panelActive[slot] = 1;
            } else {
                width[slot] = (100 - g_BattleTurnState.countdowns[slot]) * 5600 / 10000;
                if (g_BattleSlotInGear[flagsOff] != 0 && g_BattleWorkBlock.characterIds[slot] != CHARACTER_ID_CHUCHU) {
                    width[slot] = (g_BattleWorkBlock.slots[slot].state.fuel * 100 / g_BattleWorkBlock.slots[slot].state.maxFuel) * 5600 / 10000;
                }
                setXY4(&g_BattleGraphicsWork->gaugeBars[6 + g_BattleStateWork.bufferIndex],
                       0xC, 0xCE, 0xC, 0xCE - width[slot] * 2, 0x14, 0xCE, 0x14, 0xCE - width[slot] * 2);
                setUVWH(&g_BattleGraphicsWork->gaugeBars[6 + g_BattleStateWork.bufferIndex],
                        (g_BattleGraphicsWork->tiles[0].texPageX & 0x3F) << 1, g_BattleGraphicsWork->tiles[0].texPageY, width[slot] * 2, 4);
                g_BattleGraphicsWork->gaugeBars[6 + g_BattleStateWork.bufferIndex].clut = g_BattleGraphicsWork->gaugeCluts[1];
                if (g_BattleDisplayState->primListsPending != 0) {
                    g_BattleDisplayState->panelActive[3] = 1;
                }
            }
        } else {
            g_BattleDisplayState->panelActive[slot] = 0;
        }
    }
}

void BattleDrawFrameScreenMode1(void) {
    if (g_BattleFrameDrawSuppressed == 0) {
        BattleExpandSlotRects();
        BattleRenderSlotStatDigits();
        BattleBuildPartyGaugePrims();
        BattleUpdateSlotPanels();
        BattleAddTurnMarkerPrims();
        BattleAddHudPrimLists();
        BattleAddTilePrimLists();
        BattleAddColumnAndCursorPrimLists();
        BattleAddTextSlotPrims();
        BattleAddThreePrimLists();
        BattleAddDisplayStatePrims();
        BattleUpdatePulseTriangles();
        BattleAddGaugeBarAndWindowPrims();
        BattleDrawGearPanelWanderingCursor();
        BattleAddSpriteColumnPrimLists();
    }
}

void BattleDrawFrameScreenMode0(void) {
    g_DebugPageIndex = 0;
    BattleExpandSlotRects();
    BattleEndDrawResultPrims();
    BattleAddGaugeBarAndWindowPrims();
}

void BattleDrawFrameScreenMode2(void) {
    BattleExpandSlotRects();
    BattleUpdateSlotPanels();
    BattleAddColumnAndCursorPrimLists();
    BattleAddTextSlotPrims();
    BattleAddPackagePrimAndString();
    BattleAddGaugeBarAndWindowPrims();
    BattleDrawGearPanelWanderingCursor();
    BattleAddSpriteColumnPrimLists();
}

void BattleDrawFrameByScreenMode(void) {
    switch (g_BattleDisplayMode) {
    case BATTLE_DISPLAY_MODE_RESULTS:
        BattleDrawFrameScreenMode0();
        break;
    case BATTLE_DISPLAY_MODE_HUD:
        BattleDrawFrameScreenMode1();
        break;
    case BATTLE_DISPLAY_MODE_EVENT:
        BattleDrawFrameScreenMode2();
        break;
    }
}

void BattleInitPanelMove(s32 slot) {
    BattleWork *pWork;
    u16 *pOriginX;
    mem_addr origins;
    s32 index;
    s32 originX;
    s32 offset;
    s32 offset2;
    s32 xStart;
    u32 yValue;
    s32 slope;

    index = g_BattleSlotPageIndex * 3 + slot;
    origins = (mem_addr)g_BattleSlotScreenOrigins;
    pOriginX = (u16 *)(index * 2 + origins);
    originX = *pOriginX;
    g_BattleDisplayState->y = 0x1C;
    offset = originX + 0x48;
    g_BattleDisplayState->x = slot * 0x60 + offset;
    if (g_BattleSlotMenuStatus[slot].inGear != 0 && g_BattleWorkBlock.characterIds[slot] != CHARACTER_ID_CHUCHU) {
        offset2 = *pOriginX + 0x44;
        g_BattleDisplayState->y = 0x24;
        g_BattleDisplayState->x = slot * 0x60 + offset2;
    }

    g_BattleDisplayState->xTarget = 0x10;
    g_BattleDisplayState->yTarget = 0x98;
    pWork = g_BattleDisplayState;
    xStart = pWork->x - 5;
    pWork->xStep = xStart - pWork->xTarget;
    yValue = pWork->y + 5;
    pWork->yStep = pWork->yTarget - yValue;
    yValue = pWork->yStep;
    slope = (pWork->xStep << 8) / yValue;
    pWork->panelScale = 0x800;
    g_BattleDisplayState->moveSteps = BATTLE_MOVE_STEPS_PER_FRAME;
    pWork->yStep = 0x100;
    pWork->xOffset = 0;
    pWork->yOffset = 0;
    pWork->panelAngle = 0;
    pWork->xStep = slope;
    g_BattleDisplayState->sizeSteps = 1;
    g_BattleDisplayState->panelMode[slot]--;
}

// Steps the panel move of the slot and draws the panel at its current scale and angle.
void BattleStepPanelMove(s32 slot) {
    u16 x[4];
    u16 y[4];
    s32 i;
    s32 first;
    s32 j;

    for (i = 0; i < g_BattleDisplayState->moveSteps; i++) {
        g_BattleDisplayState->xOffset -= g_BattleDisplayState->xStep;
        g_BattleDisplayState->yOffset += g_BattleDisplayState->yStep;
        x[0] = ((u32)g_BattleDisplayState->xOffset >> 8) + g_BattleDisplayState->x;
        y[0] = ((u32)g_BattleDisplayState->yOffset >> 8) + g_BattleDisplayState->y;
    }
    g_BattleDisplayState->moveSteps = 0;

    g_BattleDisplayState->scaledPanelPackageCount = 0;
    g_BattleDisplayState->scaledPanelPackageCount = MenuResourceBuildRotatedPolys(g_BattleSpriteArchive, 0x52,
        (u8 *)g_BattleGraphicsWork->scaledPanelPrims, g_BattleStateWork.bufferIndex, x[0], y[0], g_BattleDisplayState->panelScale,
        g_BattleDisplayState->panelScale, g_BattleDisplayState->panelAngle);
    first = g_BattleDisplayState->scaledPanelPackageCount * 2;
    g_BattleDisplayState->scaledPanelPackageCount += MenuResourceBuildRotatedPolys(g_BattleSpriteArchive, 0x53,
        (u8 *)&g_BattleGraphicsWork->scaledPanelPrims[g_BattleDisplayState->scaledPanelPackageCount * 2], g_BattleStateWork.bufferIndex,
        x[0], y[0], g_BattleDisplayState->panelScale, g_BattleDisplayState->panelScale,
        g_BattleDisplayState->panelAngle);
    // Every package that is not a digit is drawn semi-transparent.
    for (j = first; j < g_BattleDisplayState->scaledPanelPackageCount * 2; j += 2) {
        SetSemiTrans(&g_BattleGraphicsWork->scaledPanelPrims[j + g_BattleStateWork.bufferIndex], 1);
    }
    g_BattleDisplayState->scaledPanelPrimStart = g_BattleStateWork.bufferIndex;

    for (i = 0; i < g_BattleDisplayState->sizeSteps; i++) {
        g_BattleDisplayState->panelScale += 0x66;
        g_BattleDisplayState->panelAngle += 0x80;
    }
    g_BattleDisplayState->sizeSteps = 0;

    if (x[0] <= (u32)g_BattleDisplayState->xTarget) {
        g_BattleDisplayState->panelMode[slot] = BATTLE_PANEL_MODE_SCALED;
    }
    if (y[0] >= (u32)g_BattleDisplayState->yTarget) {
        g_BattleDisplayState->panelMode[slot] = BATTLE_PANEL_MODE_SCALED;
    }
}

void BattleLoadImageAndSync(RECT *pRect, u_long *pData) {
    LoadImage(pRect, pData);
    DrawSync(0);
}

s32 BattleDrawSpritePackage(s32 id, POLY_FT4 *pPrims, s16 x, s16 y) {
    return MenuResourceBuildScaledPolys(g_BattleSpriteArchive, id, pPrims, g_BattleStateWork.bufferIndex, x, y, 0x1000);
}

s32 BattleDrawSpritePackageHalfScale(s32 id, POLY_FT4 *pPrims, s16 x, s16 y) {
    return MenuResourceBuildScaledPolys(g_BattleSpriteArchive, id, pPrims, g_BattleStateWork.bufferIndex, x, y, 0x800);
}

