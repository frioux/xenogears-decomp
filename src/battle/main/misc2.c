#include "common.h"
#include "psyq/libgpu.h"
#include "battle/battle_work.h"
#include "battle/actor.h"
#include "battle/draw.h"
#include "battle/menu.h"

// Packages the panel list built at gfx+0x46A0 holds; BattleAddSpriteColumnPrimLists
// adds all of them every frame.
#define BATTLE_PANEL_LIST_PACKAGE_COUNT 20
// Steps a move advances per frame: BattleInitPanelMove queues this many, each adding
// xStep / yStep to the sprite's offsets.
#define BATTLE_MOVE_STEPS_PER_FRAME 6

// The colour ramp the pulse triangles fade along: the whole word is stepped,
// the low byte is the shade written into the triangle vertices.
typedef union {
    /* 0x0 */ s32 value;
    /* 0x0 */ u8 level;
} BattleColorRamp;

// g_BattlePulseTrianglePrims: the eight POLY_G3 triangles BattleInitPulseTrianglePrims
// builds, then the ramp and flags BattleUpdatePulseTriangles pulses them with.
typedef struct {
    /* 0x00 */ POLY_G3 prims[8];
    /* 0xE0 */ BattleColorRamp fade;
    /* 0xE4 */ u8 firstPrim; // index of the first triangle drawn this frame
    /* 0xE5 */ u8 fading;    // 1 while fading down, 0 while fading up
    /* 0xE6 */ u8 enabled[4];
} BattlePulseWork; // Size: 0xEA

// Partial view of the sprite column draw buffer g_BattleSpriteColumnWork points at
// (0x5DA4 bytes, allocated by BattleAllocDrawBuffer). 0x0000-0x5D70 is prim data:
// one area per prim list, 0x50 bytes per package of that list, in the order the
// lists were laid out. Each list's package count and prim start are then read from
// a pair at 0x5D70 (statusIconPrims and randomGlyphPrims have their own),
// plus the counter that gates statusIconPrims. A list's count and start are indexed
// independently: the lists are appended in a different order than declared here.
typedef struct {
    /* 0x0000 */ u8 spriteA8Prims[0x3C0]; // sprite 0xA8
    /* 0x03C0 */ u8 cursorColumnPrims[0x960]; // the frame the wandering cursor's x picks
    /* 0x0D20 */ u8 cursorSpriteB9Prims[0x280]; // sprite 0xB9 at the cursor
    /* 0x0FA0 */ u8 cursorSprite82Prims[0x780]; // sprite 0x82 at the cursor
    /* 0x1720 */ u8 columnAddPrims[0xE10];
    /* 0x2530 */ u8 columnSubPrims[0xD70];
    /* 0x32A0 */ u8 cursorRowPrims[0x820]; // the frame the cursor's y picks
    /* 0x3AC0 */ u8 boosterPrims[0x370]; // the booster on or off sprite
    /* 0x3E30 */ u8 unk3E30[0x50];
    /* 0x3E80 */ u8 attackLevelAddPrims[0x550];
    /* 0x43D0 */ u8 attackLevelSubPrims[0x2D0];
    /* 0x46A0 */ u8 randomGlyphPrims[0x640]; // two rows of ten random glyphs, redrawn while the cursor moves
    /* 0x4CE0 */ u8 statusIconPrims[0x190];
    /* 0x4E70 */ u8 attackDigitPrims[0x140];
    /* 0x4FB0 */ u8 hyperChanceDigitPrims[0xF0];
    /* 0x50A0 */ u8 penaltyDigitPrims[0x140];
    /* 0x51E0 */ u8 agilityDigitPrims[0xA0];
    /* 0x5280 */ u8 fuelDigitPrims[0x140];
    /* 0x53C0 */ u8 maxFuelDigitPrims[0x190];
    /* 0x5550 */ u8 textRowPrims[0xF0];
    /* 0x5640 */ u8 commandRowPrims[0x640];
    /* 0x5C80 */ u8 statusPrims[0xF0];
    /* 0x5D70 */ u8 packageCount[0x13]; // packages each list holds
    /* 0x5D83 */ u8 primStart[0x13];    // prim index each list was built at
    /* 0x5D96 */ u8 animPackageCount;   // package count of cursorRowPrims
    /* 0x5D97 */ u8 animPrimStart;      // prim index of cursorRowPrims
    /* 0x5D98 */ u8 panelPrimStart;     // prim index of randomGlyphPrims
    /* 0x5D99 */ u8 unk5D99[0x7];
    /* 0x5DA0 */ u8 listPrimStart;      // prim index statusIconPrims was built at
    /* 0x5DA1 */ u8 listPackageCount;   // packages that list holds
    /* 0x5DA2 */ u16 columnCounter;     // blink counter: statusIconPrims are drawn for 14 of every 21 frames
} BattleSpriteColumnWork; // Size: 0x5DA4

extern u8 g_DebugPageIndex;
extern BattleGraphicsWork *g_BattleGraphicsWork;
extern s32 g_BattleRenderString;
extern BattlePrimPool *g_BattlePrimPool;
extern s32 g_BattlePrimStartIndex[];
extern void *g_BattleSpriteArchive;
extern BattleWork *g_BattleDisplayState;
extern BattlePulseWork *g_BattlePulseTrianglePrims;
extern BattleSpriteColumnWork *g_BattleSpriteColumnWork;
// the per-slot table family (stride 0x170) seen from the slot's value pair:
// g_BattleSlotFuels is the slot's current value, g_BattleSlotMaxFuels the value it is filled to
extern BattleTableEntry g_BattleSlotFuels[];
extern BattleTableEntry g_BattleSlotMaxFuels[];
// the same table family seen from its other fields: the entry's +0x50 word and the
// two +0xA8 words, indexed 0xB8 words apart (the 0x170-byte stride)
extern u16 g_BattleSlotEntries[];
extern s16 g_BattleSlotCountdownTimers[];
extern BattleSlotGraphics *g_BattleSlotGraphics[];

extern BattleDrawState g_BattleDrawState __asm__("g_BattleCurOT");

// The text slot table, 0x60 bytes per slot: the slot's two quads (from
// g_BattlePrimBuffer), and further on its on-screen flag and text width.
typedef struct {
    /* 0x00 */ POLY_FT4 polys[2];
    /* 0x50 */ u8 unk50[0x10];
} BattleTextSlotPrims; // Size: 0x60
extern BattleTextSlotPrims g_BattleTextSlotPrims[] __asm__("g_BattlePrimBuffer");
extern u8 g_BattleTextSlotVisible[][0x60];
extern u8 g_BattleTextSlotWidths[][0x60];

// The tile records (BattleTileTexture) with their page coordinates as 16-bit values
// (misc3.c's view of them).
typedef struct {
    /* 0x00 */ s32 direntCount;
    /* 0x04 */ s32 tp;
    /* 0x08 */ s32 clutX;
    /* 0x0C */ s32 clutY;
    /* 0x10 */ u8 texPageX;
    /* 0x11 */ u8 pad11[3];
    /* 0x14 */ u8 texPageY;
    /* 0x15 */ u8 pad15[3];
} BattleTilePageCoords; // Size: 0x18

// Partial view of g_BattleGraphicsWork as the HUD draws it. A "list" is packages of
// 0x50 bytes (two POLY_FT4, one per render context).
typedef struct {
    /* 0x000 */ u8 lists[2][0xA0];
    /* 0x140 */ u8 unk140[0xA0];
    /* 0x1E0 */ u8 primStart;
    /* 0x1E1 */ u8 status; // which of the two lists is drawn: 1 the first, 2 the second
    /* 0x1E2 */ u8 packageCount[2];
} BattleDigitPanel; // Size: 0x1E4
typedef struct {
    /* 0x0000 */ u8 slotPanelLists[3][0x1E0];
    /* 0x05A0 */ POLY_GT4 gaugeBars[8]; // a pair per render context: the three slots' bars, then the vertical one
    /* 0x0740 */ POLY_G4 gauges[6];
    /* 0x0818 */ u8 slotLists[3][0x50];
    /* 0x0908 */ TILE rowPrims[12];
    /* 0x09C8 */ u8 actorList[0x2440];
    /* 0x2E08 */ u8 panelLists[4][0x320];
    /* 0x3A88 */ u8 statLists[3][0xC80];
    /* 0x6008 */ u8 valueLists[3][0x140];
    /* 0x63C8 */ u8 unk63C8[0x1F94];
    /* 0x835C */ BattleDigitPanel digitPanels[3];
} BattleHudPrims;
#define HUD_PRIMS ((BattleHudPrims *)g_BattleGraphicsWork)
#define TILES ((BattleTilePageCoords *)g_BattleGraphicsWork->tiles)
// g_BattleSlotActorIds viewed as its 0x1C-byte rows.
extern u8 g_BattleSlotActorIdRows[][0x1C] __asm__("g_BattleSlotActorIds");

extern s32 MenuResourceBuildScaledPolys(void *pDir, s32 index, void *pPrims, s32 context, s16 x, s16 y, s16 scale);
// Some declarations here name an object by this unit's own view type, where the definition has another.
extern void BattleAddPrimListToOT(u8 *pDest, s32 packageCount, s32 primStart);
extern s32 MenuResourceBuildRotatedPolys(void *pDir, s32 id, u8 *pPrim, s32 context, u16 x, u16 y, u16 u, u16 v, u16 w);

// Adds every visible part of the battle HUD to the ordering table.
void BattleAddHudPrimLists(void) {
    s32 i;

    for (i = 0; i < g_BattleDisplayState->primRowCount; i++) {
        AddPrim(g_BattleDrawState.pOT + 4, &HUD_PRIMS->rowPrims[g_BattleDisplayState->primRowStart + i * 2]);
    }

    for (i = 0; i < 4; i++) {
        BattleAddPrimListToOT(HUD_PRIMS->panelLists[i], g_BattleDisplayState->panelPackageCounts[i],
                              g_BattleDisplayState->panelPrimStart[i]);
    }

    for (i = 0; i < 3; i++) {
        if (g_BattleDisplayState->panelPending[i] != 0) {
            switch (HUD_PRIMS->digitPanels[i].status) {
            case 1:
                BattleAddPrimListToOT(HUD_PRIMS->digitPanels[i].lists[0], HUD_PRIMS->digitPanels[i].packageCount[0],
                                      HUD_PRIMS->digitPanels[i].primStart);
                break;
            case 2:
                BattleAddPrimListToOT(HUD_PRIMS->digitPanels[i].lists[1], HUD_PRIMS->digitPanels[i].packageCount[1],
                                      HUD_PRIMS->digitPanels[i].primStart);
                break;
            }
            BattleAddPrimListToOT(HUD_PRIMS->valueLists[i], g_BattleDisplayState->valueSpriteCount[i],
                                  g_BattleDisplayState->valueSpritePrimStart[i]);
        }
    }

    if (g_BattleDisplayState->actorSpriteActive != 0) {
        BattleAddPrimListToOT(HUD_PRIMS->actorList, g_BattleDisplayState->actorSpritePackageCount,
                              g_BattleDisplayState->actorSpritePrimStart);
    }

    for (i = 0; i < 3; i++) {
        BattleAddPrimListToOT(HUD_PRIMS->statLists[i], g_BattleDisplayState->statSpriteCount[i],
                              g_BattleDisplayState->statDigitPrimStart[i]);
    }

    for (i = 0; i < 3; i++) {
        if (g_BattleSlotActorIdRows[i][0] != BATTLE_SLOT_CHARACTER_NONE) {
            BattleAddPrimListToOT(HUD_PRIMS->slotLists[i], 1, g_BattleDisplayState->slotListPrimStart);
            if (g_BattleDisplayState->panelPending[i] != 0) {
                BattleAddPrimListToOT(HUD_PRIMS->slotPanelLists[i], g_BattleDisplayState->slotPanelPackageCounts[i],
                                      g_BattleDisplayState->slotPanelPrimStart);
                AddPrim(g_BattleDrawState.pOT + 4, &HUD_PRIMS->gauges[i * 2 + g_BattleDrawState.primStart]);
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
        BattleAddPrimListToOT((u8 *)g_BattleGraphicsWork + 0xBA8, g_BattleDisplayState->spriteColumnPackageCount, g_BattleDisplayState->spriteColumnPrimStart);
    }

    if (g_BattleDisplayState->cursorPending != 0) {
        BattleAddPrimListToOT((u8 *)g_BattleGraphicsWork + 0x27C8, g_BattleDisplayState->cursorPackageCount, g_BattleDisplayState->cursorPrimStart);
    }

    if (g_BattleDisplayState->menuColumnPending != 0) {
        BattleAddPrimListToOT((u8 *)g_BattleGraphicsWork + 0x1E68, g_BattleDisplayState->menuColumnPackageCount, g_BattleDisplayState->menuColumnPrimStart);
    }
}

void BattleAddGaugeBarAndWindowPrims(void) {
    BattleSlotGraphics *pSlot;
    s32 i;
    u32 primOfs;
    u32 slotPrimOfs;
    u32 primOfs2;

    primOfs = g_BattlePrimStartIndex[0] * 12 + 0x8920;
    AddPrim(g_BattleCurOT[0] + 4, (u8 *)(primOfs + (u32)g_BattleGraphicsWork));

    for (i = 0; i < 4; i++) {
        if (g_BattleDisplayState->panelActive[i] != 0 && g_BattleDisplayMode == 1) {
            slotPrimOfs = (i * 2 + g_BattleDisplayState->panelPrimStart[i]) * 52 + 0x5A0;
            AddPrim(g_BattleCurOT[0] + 4, (u8 *)(slotPrimOfs + (u32)g_BattleGraphicsWork));
        }
    }

    primOfs2 = g_BattlePrimStartIndex[0] * 12 + 0x8908;
    AddPrim(g_BattleCurOT[0] + 4, (u8 *)(primOfs2 + (u32)g_BattleGraphicsWork));

    for (i = 0; i < 7; i++) {
        if (g_BattleDisplayState->primFlags[i] != 0) {
            pSlot = g_BattleSlotGraphics[i];
            BattleAddPrimListToOT((u8 *)pSlot, pSlot->packageCount, pSlot->packagePrimStart);
            AddPrim(g_BattleCurOT[0] + 4, &((u8 *)pSlot)[pSlot->packagePrimStart * sizeof(POLY_FT4) + 0x280]);
            AddPrim(g_BattleCurOT[0] + 4, &((u8 *)pSlot)[pSlot->packagePrimStart * sizeof(POLY_FT4) + 0x2D0]);
            AddPrim(g_BattleCurOT[0] + 4, &((u8 *)pSlot)[pSlot->packagePrimStart * sizeof(POLY_FT4) + 0x320]);
            AddPrim(g_BattleCurOT[0] + 4, &((u8 *)pSlot)[pSlot->packagePrimStart * sizeof(POLY_FT4) + 0x370]);
            AddPrim(g_BattleCurOT[0] + 4, &((u8 *)pSlot)[pSlot->packagePrimStart * sizeof(POLY_FT4) + 0x140]);
            AddPrim(g_BattleCurOT[0] + 4, &((u8 *)pSlot)[pSlot->packagePrimStart * sizeof(POLY_FT4) + 0x190]);
            AddPrim(g_BattleCurOT[0] + 4, &((u8 *)pSlot)[pSlot->packagePrimStart * sizeof(POLY_FT4) + 0x1E0]);
            AddPrim(g_BattleCurOT[0] + 4, &((u8 *)pSlot)[pSlot->packagePrimStart * sizeof(POLY_FT4) + 0x230]);
            AddPrim(g_BattleCurOT[0] + 4, &((u8 *)pSlot)[pSlot->packagePrimStart * sizeof(POLY_G4) + 0x3C0]);
            AddPrim(g_BattleCurOT[0] + 4, &((u8 *)pSlot)[pSlot->packagePrimStart * sizeof(DR_MODE) + 0x408]);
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
            if (g_BattleSlotActorIds[offset] != BATTLE_SLOT_CHARACTER_NONE) {
                BattleRenderSlotGaugeDigits(i);
                shadeMode = BattleBuildSlotHpDigits(i, g_BattleSlotInGear[flagOfs]);
                if (g_BattleSlotInGear[flagOfs] != 0) {
                    BattleRenderSlotGearHpDigits(i, shadeMode);
                } else {
                    BattleRenderSlotHpAndMaxHpDigits(i, shadeMode);
                }
                g_BattleDisplayState->statDigitPrimStart[i] = *(u8 *)&g_BattlePrimStartIndex[0];
                g_BattleDisplayState->statRedrawPending[i] = 0;
            }
        }
    }
}
void BattleAddTextQuadPrims(void) {
    if (g_BattleGraphicsWork->pPacketPrims->textPending == 0) {
        return;
    }

    AddPrim(g_BattleCurOT[0] + 4, &g_BattleGraphicsWork->pPacketPrims->textQuads[0][g_BattleGraphicsWork->pPacketPrims->textPrimStart]);
    AddPrim(g_BattleCurOT[0] + 4, &g_BattleGraphicsWork->pPacketPrims->textQuads[1][g_BattleGraphicsWork->pPacketPrims->textPrimStart]);
    AddPrim(g_BattleCurOT[0] + 4, &g_BattleGraphicsWork->pPacketPrims->textQuads[2][g_BattleGraphicsWork->pPacketPrims->textPrimStart]);
    AddPrim(g_BattleCurOT[0] + 4, &g_BattleGraphicsWork->pPacketPrims->textQuads[3][g_BattleGraphicsWork->pPacketPrims->textPrimStart]);
}
void BattleAddIconQuadPrims(void) {
    AddPrim(g_BattleCurOT[0] + 4, &g_BattleGraphicsWork->pPacketPrims->rowIconQuads[g_BattleGraphicsWork->pPacketPrims->cellPrimStart]);
    AddPrim(g_BattleCurOT[0] + 4, &g_BattleGraphicsWork->pPacketPrims->targetIconQuads[g_BattleGraphicsWork->pPacketPrims->cellPrimStart]);
}
void BattleAddLineQuadPrims(void) {
    AddPrim(g_BattleCurOT[0] + 4, &g_BattleGraphicsWork->pPacketPrims->lineQuads[0][g_BattleGraphicsWork->pPacketPrims->cellPrimStart]);
    AddPrim(g_BattleCurOT[0] + 4, &g_BattleGraphicsWork->pPacketPrims->lineQuads[1][g_BattleGraphicsWork->pPacketPrims->cellPrimStart]);
}

void BattleAddDisplayStatePrims(void) {
    switch (g_BattleDisplayState->primState) {
    case 1:
        BattleAddTextQuadPrims();
        if (g_BattleGraphicsWork->pPacketPrims->textPending != 0) {
            AddPrim(g_BattleCurOT[0] + 4, &g_BattleGraphicsWork->pPacketPrims->cellPanelQuads[g_BattleGraphicsWork->pPacketPrims->numberPrimStart]);
            AddPrim(g_BattleCurOT[0] + 4, &g_BattleGraphicsWork->pPacketPrims->numberQuads[0][g_BattleGraphicsWork->pPacketPrims->numberPrimStart]);
            AddPrim(g_BattleCurOT[0] + 4, &g_BattleGraphicsWork->pPacketPrims->numberQuads[1][g_BattleGraphicsWork->pPacketPrims->numberPrimStart]);
            AddPrim(g_BattleCurOT[0] + 4, &g_BattleGraphicsWork->pPacketPrims->numberQuads[2][g_BattleGraphicsWork->pPacketPrims->numberPrimStart]);
            AddPrim(g_BattleCurOT[0] + 4, &g_BattleGraphicsWork->pPacketPrims->numberQuads[3][g_BattleGraphicsWork->pPacketPrims->numberPrimStart]);
            AddPrim(g_BattleCurOT[0] + 4, &g_BattleGraphicsWork->pPacketPrims->cellFrameQuads[g_BattleGraphicsWork->pPacketPrims->numberPrimStart]);
        }
        if (g_BattleGraphicsWork->pPacketPrims->cellPending != 0) {
            if (g_BattleGraphicsWork->pPacketPrims->digitCount != 0) {
                AddPrim(g_BattleCurOT[0] + 4, &g_BattleGraphicsWork->pPacketPrims->cellIconQuads[g_BattleGraphicsWork->pPacketPrims->numberPrimStart]);
            }
            AddPrim(g_BattleCurOT[0] + 4, &g_BattleGraphicsWork->pPacketPrims->titleQuads[g_BattleGraphicsWork->pPacketPrims->cellPrimStart]);
            BattleAddPrimListToOT(
                g_BattleGraphicsWork->pPacketPrims->digitQuads,
                g_BattleGraphicsWork->pPacketPrims->digitCount,
                g_BattleGraphicsWork->pPacketPrims->cellPrimStart);
            BattleAddLineQuadPrims();
            BattleAddIconQuadPrims();
        }
        break;
    case 2:
        BattleAddTextQuadPrims();
        if (g_BattleGraphicsWork->pPacketPrims->cellPending != 0) {
            AddPrim(g_BattleCurOT[0] + 4, &g_BattleGraphicsWork->pPacketPrims->titleQuads[g_BattleGraphicsWork->pPacketPrims->cellPrimStart]);
            AddPrim(g_BattleCurOT[0] + 4, &g_BattleGraphicsWork->pPacketPrims->digitQuads[g_BattleGraphicsWork->pPacketPrims->cellPrimStart]);
        }
        if (g_BattleGraphicsWork->pPacketPrims->labelDrawn != 0) {
            BattleAddIconQuadPrims();
            BattleAddLineQuadPrims();
        }
        break;
    case 3:
        BattleAddTextQuadPrims();
        if (g_BattleGraphicsWork->pPacketPrims->numberPending != 0) {
            AddPrim(g_BattleCurOT[0] + 4, &g_BattleGraphicsWork->pPacketPrims->gouraudQuads[g_BattleGraphicsWork->pPacketPrims->numberPrimStart]);
            AddPrim(g_BattleCurOT[0] + 4, &g_BattleGraphicsWork->pPacketPrims->flatQuads[g_BattleGraphicsWork->pPacketPrims->numberPrimStart]);
        }
        break;
    case 4:
        BattleAddTextQuadPrims();
        if (g_BattleGraphicsWork->pPacketPrims->cellPending != 0) {
            if (g_BattleGraphicsWork->pPacketPrims->digitCount != 0) {
                AddPrim(g_BattleCurOT[0] + 4, &g_BattleGraphicsWork->pPacketPrims->cellIconQuads[g_BattleGraphicsWork->pPacketPrims->numberPrimStart]);
            }
            AddPrim(g_BattleCurOT[0] + 4, &g_BattleGraphicsWork->pPacketPrims->titleQuads[g_BattleGraphicsWork->pPacketPrims->cellPrimStart]);
            BattleAddLineQuadPrims();
            BattleAddIconQuadPrims();
        }
        break;
    case 5:
        BattleAddTextQuadPrims();
        break;
    }
}

void BattleAddSpriteColumnPrimLists(void) {
    u16 counter;

    if (g_BattleDisplayState->actorPrimListsPending != 0) {
        BattleAddPrimListToOT(g_BattleSpriteColumnWork->attackLevelAddPrims, g_BattleSpriteColumnWork->packageCount[7],
                      g_BattleSpriteColumnWork->primStart[3]);
        BattleAddPrimListToOT(g_BattleSpriteColumnWork->fuelDigitPrims, g_BattleSpriteColumnWork->packageCount[12],
                      g_BattleSpriteColumnWork->primStart[8]);
        BattleAddPrimListToOT(g_BattleSpriteColumnWork->maxFuelDigitPrims, g_BattleSpriteColumnWork->packageCount[13],
                      g_BattleSpriteColumnWork->primStart[9]);
        BattleAddPrimListToOT(g_BattleSpriteColumnWork->attackLevelSubPrims, g_BattleSpriteColumnWork->packageCount[15],
                      g_BattleSpriteColumnWork->primStart[11]);
    }

    if (g_BattleDisplayState->gearPanelActive == 0) {
        return;
    }

    BattleAddPrimListToOT(g_BattleSpriteColumnWork->randomGlyphPrims, BATTLE_PANEL_LIST_PACKAGE_COUNT,
                  g_BattleSpriteColumnWork->panelPrimStart);
    BattleAddPrimListToOT(g_BattleSpriteColumnWork->spriteA8Prims, g_BattleSpriteColumnWork->packageCount[0],
                  g_BattleSpriteColumnWork->primStart[15]);
    BattleAddPrimListToOT(g_BattleSpriteColumnWork->columnAddPrims, g_BattleSpriteColumnWork->packageCount[4],
                  g_BattleSpriteColumnWork->primStart[0]);

    counter = g_BattleSpriteColumnWork->columnCounter + 1;
    g_BattleSpriteColumnWork->columnCounter = counter;
    if ((s16)counter < 15) {
        BattleAddPrimListToOT(g_BattleSpriteColumnWork->statusIconPrims, g_BattleSpriteColumnWork->listPackageCount,
                      g_BattleSpriteColumnWork->listPrimStart);
    } else if ((s16)counter >= 21) {
        g_BattleSpriteColumnWork->columnCounter = 0;
    }

    BattleAddPrimListToOT(g_BattleSpriteColumnWork->boosterPrims, g_BattleSpriteColumnWork->packageCount[5],
                  g_BattleSpriteColumnWork->primStart[1]);
    BattleAddPrimListToOT(g_BattleSpriteColumnWork->unk3E30, g_BattleSpriteColumnWork->packageCount[6],
                  g_BattleSpriteColumnWork->primStart[2]);
    BattleAddPrimListToOT(g_BattleSpriteColumnWork->attackDigitPrims, g_BattleSpriteColumnWork->packageCount[8],
                  g_BattleSpriteColumnWork->primStart[4]);
    BattleAddPrimListToOT(g_BattleSpriteColumnWork->hyperChanceDigitPrims, g_BattleSpriteColumnWork->packageCount[9],
                  g_BattleSpriteColumnWork->primStart[5]);
    BattleAddPrimListToOT(g_BattleSpriteColumnWork->penaltyDigitPrims, g_BattleSpriteColumnWork->packageCount[10],
                  g_BattleSpriteColumnWork->primStart[6]);
    BattleAddPrimListToOT(g_BattleSpriteColumnWork->agilityDigitPrims, g_BattleSpriteColumnWork->packageCount[11],
                  g_BattleSpriteColumnWork->primStart[7]);
    BattleAddPrimListToOT(g_BattleSpriteColumnWork->columnSubPrims, g_BattleSpriteColumnWork->packageCount[14],
                  g_BattleSpriteColumnWork->primStart[10]);
    BattleAddPrimListToOT(g_BattleSpriteColumnWork->cursorRowPrims, g_BattleSpriteColumnWork->animPackageCount,
                  g_BattleSpriteColumnWork->animPrimStart);
    BattleAddPrimListToOT(g_BattleSpriteColumnWork->cursorColumnPrims, g_BattleSpriteColumnWork->packageCount[1],
                  g_BattleSpriteColumnWork->primStart[16]);
    BattleAddPrimListToOT(g_BattleSpriteColumnWork->cursorSpriteB9Prims, g_BattleSpriteColumnWork->packageCount[2],
                  g_BattleSpriteColumnWork->primStart[17]);
    BattleAddPrimListToOT(g_BattleSpriteColumnWork->cursorSprite82Prims, g_BattleSpriteColumnWork->packageCount[3],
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
            AddPrim(g_BattleCurOT[0] + 4,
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

    BattleAddPrimListToOT(g_BattleSpriteColumnWork->textRowPrims, g_BattleSpriteColumnWork->packageCount[16],
                  g_BattleSpriteColumnWork->primStart[12]);
    BattleAddPrimListToOT(g_BattleSpriteColumnWork->commandRowPrims, g_BattleSpriteColumnWork->packageCount[17],
                  g_BattleSpriteColumnWork->primStart[13]);
    BattleAddPrimListToOT(g_BattleSpriteColumnWork->statusPrims, g_BattleSpriteColumnWork->packageCount[18],
                  g_BattleSpriteColumnWork->primStart[14]);
}

void BattleAddPackagePrimAndString(void) {
    BattlePrimPool *pPool;
    s32 off;

    if (g_BattleDisplayState->packagePending != 0) {
        pPool = g_BattlePrimPool;
        // the cast over the sum keeps retail's product-first addu; &pPool->prims[i] is base-first (99.74%)
        off = pPool->primIndex * sizeof(POLY_FT4) + 0x7A4;
        AddPrim(g_BattleCurOT[0] + 4, (u8 *)(off + (s32)pPool));
    }

    if (g_BattleDisplayState->stringPending != 0) {
        SystemStringUpdateAndDraw(g_BattleRenderString, g_BattleCurOT[0] + 4, g_BattlePrimStartIndex[0]);
    }
}

// One POLY_FT4 per visible text slot: slot 0 at the top of the screen, the
// others along the bottom, two rows of text per texture row pair.
void BattleAddTextSlotPrims(void) {
    s32 i;

    for (i = 0; i < 8; i++) {
        if (g_BattleTextSlotVisible[i][0] != 0) {
            if (i == 0) {
                BattleSetPolyFT4RectH13(&g_BattleTextSlotPrims[i].polys[g_BattleDrawState.primStart],
                                        0x40 - (g_BattleTextSlotWidths[i][0] >> 1), 0x2C, 0, 0,
                                        g_BattleTextSlotWidths[i][0]);
            } else {
                BattleSetPolyFT4RectH13(&g_BattleTextSlotPrims[i].polys[g_BattleDrawState.primStart],
                                        0x9A - (g_BattleTextSlotWidths[i][0] >> 1), 0xCA, 0,
                                        (i / 2) * 13, g_BattleTextSlotWidths[i][0]);
            }
            AddPrim(g_BattleDrawState.pOT + 4, &g_BattleTextSlotPrims[i].polys[g_BattleDrawState.primStart]);
        }
    }
}

void BattleBuildSlotGaugePrims(void) {
    s32 slot;
    u32 value;
    u32 full;
    u32 width;
    u8 *pGraphics;
    u8 *pSlotGraphics;

    for (slot = 0; slot < MAX_PARTY_MEMBERS; slot++) {
        pGraphics = (u8 *)g_BattleGraphicsWork;
        pSlotGraphics = pGraphics + slot * 0x1E4;
        // 0x853D is the slot's (0x1E4 stride) status byte in the graphics work block.
        switch (pSlotGraphics[0x853D]) {
        case 1:
            // a value bar: two pixels per unit of the slot's display value, drawn green
            setXY4(&HUD_PRIMS->gauges[slot * 2 + g_BattlePrimStartIndex[0]],
                   slot * 0x60 + (g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot] + 0x28), 0x22,
                   slot * 0x60 + (g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot] + 0x28) + g_BattleSlotMenuStatus[slot].storedGauge * 2, 0x22,
                   slot * 0x60 + (g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot] + 0x28), 0x26,
                   slot * 0x60 + (g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot] + 0x28) + g_BattleSlotMenuStatus[slot].storedGauge * 2, 0x26);
            setRGB0(&HUD_PRIMS->gauges[slot * 2 + g_BattlePrimStartIndex[0]], 0, 0xFF, 0);
            setRGB1(&HUD_PRIMS->gauges[slot * 2 + g_BattlePrimStartIndex[0]], 0, 0xFF, 0);
            break;
        case 2:
            value = g_BattleSlotFuels[slot].flags;
            full = g_BattleSlotMaxFuels[slot].flags;
            // the gauge is 56 pixels wide at 100 percent
            width = value * 100 / full * 5600 / 10000;
            setXY4(&HUD_PRIMS->gauges[slot * 2 + g_BattlePrimStartIndex[0]],
                   slot * 0x60 + (g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot] + 0x28), 0x22,
                   slot * 0x60 + 0x28 + g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot] + width, 0x22,
                   slot * 0x60 + (g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot] + 0x28), 0x26,
                   slot * 0x60 + 0x28 + g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot] + width, 0x26);
            if (value >= full / 4) {
                setRGB0(&HUD_PRIMS->gauges[slot * 2 + g_BattlePrimStartIndex[0]], 0, 0, 0xFF);
                setRGB1(&HUD_PRIMS->gauges[slot * 2 + g_BattlePrimStartIndex[0]], 0, 0, 0xFF);
            } else if (value >= full / 8) {
                setRGB0(&HUD_PRIMS->gauges[slot * 2 + g_BattlePrimStartIndex[0]], 0xFF, 0xFF, 0);
                setRGB1(&HUD_PRIMS->gauges[slot * 2 + g_BattlePrimStartIndex[0]], 0xFF, 0xFF, 0);
            } else {
                setRGB0(&HUD_PRIMS->gauges[slot * 2 + g_BattlePrimStartIndex[0]], 0xFF, 0x7F, 0x7F);
                setRGB1(&HUD_PRIMS->gauges[slot * 2 + g_BattlePrimStartIndex[0]], 0xFF, 0x7F, 0x7F);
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
    for (slot = 0; slot < 3; slot++) {
        flagsOff = slot * BATTLE_SLOT_FLAGS_STRIDE;
        if (g_BattleSlotActorIdRows[slot][0] != BATTLE_SLOT_CHARACTER_NONE) {
            if (width[slot] < 0) {
                width[slot] = 0;
            }
            if (g_BattleDisplayState->panelMode[slot] == 0) {
                width[slot] = (100 - (g_BattleSlotCountdownTimers[slot] * 100) / g_BattleSlotCountdownTimers[slot - 0xB]) * 5600 / 10000;
                setXY4(&HUD_PRIMS->gaugeBars[slot * 2 + g_BattlePrimStartIndex[0]],
                       g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot] + slot * 0x60 + 0x2D, 0x1A,
                       slot * 0x60 + (g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot] + 0x2C) + ((u16)width[slot] + 1), 0x1A,
                       g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot] + slot * 0x60 + 0x2D, 0x1E,
                       slot * 0x60 + (g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot] + 0x2C) + ((u16)width[slot] + 1), 0x1E);
                setUVWH(&HUD_PRIMS->gaugeBars[slot * 2 + g_BattlePrimStartIndex[0]],
                        (TILES[0].texPageX & 0x3F) << 1, TILES[0].texPageY, width[slot] * 2, 4);
                if (((g_BattleSlotActiveEffectFlags3[slot * 0xB8] | g_BattleSlotAccessoryEffectFlags3[slot * 0xB8]) & 0x8000) != 0) {
                    clut = g_BattleGraphicsWork->gaugeCluts[3];
                } else if ((g_BattleSlotEntries[slot * 0xB8] & 0x1000) != 0) {
                    clut = g_BattleGraphicsWork->gaugeCluts[2];
                } else {
                    clut = g_BattleGraphicsWork->gaugeCluts[0];
                }
                HUD_PRIMS->gaugeBars[slot * 2 + g_BattlePrimStartIndex[0]].clut = clut;
                g_BattleDisplayState->panelActive[slot] = 1;
            } else {
                width[slot] = (100 - g_BattleSlotCountdownTimers[slot]) * 5600 / 10000;
                if (g_BattleSlotInGear[flagsOff] != 0 && g_BattleActorCharIds[slot] != 7) {
                    width[slot] = (g_BattleSlotFuels[slot].flags * 100 / g_BattleSlotMaxFuels[slot].flags) * 5600 / 10000;
                }
                setXY4(&HUD_PRIMS->gaugeBars[6 + g_BattlePrimStartIndex[0]],
                       0xC, 0xCE, 0xC, 0xCE - width[slot] * 2, 0x14, 0xCE, 0x14, 0xCE - width[slot] * 2);
                setUVWH(&HUD_PRIMS->gaugeBars[6 + g_BattlePrimStartIndex[0]],
                        (TILES[0].texPageX & 0x3F) << 1, TILES[0].texPageY, width[slot] * 2, 4);
                HUD_PRIMS->gaugeBars[6 + g_BattlePrimStartIndex[0]].clut = g_BattleGraphicsWork->gaugeCluts[1];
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
    func_801DE594();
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
    case 0:
        BattleDrawFrameScreenMode0();
        break;
    case 1:
        BattleDrawFrameScreenMode1();
        break;
    case 2:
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
    if (g_BattleSlotMenuStatus[slot].inGear != 0 && g_BattleActorCharIds[slot] != 7) {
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
        HUD_PRIMS->panelLists[3], g_BattlePrimStartIndex[0], x[0], y[0], g_BattleDisplayState->panelScale,
        g_BattleDisplayState->panelScale, g_BattleDisplayState->panelAngle);
    first = g_BattleDisplayState->scaledPanelPackageCount * 2;
    g_BattleDisplayState->scaledPanelPackageCount += MenuResourceBuildRotatedPolys(g_BattleSpriteArchive, 0x53,
        HUD_PRIMS->panelLists[3] + g_BattleDisplayState->scaledPanelPackageCount * 0x50, g_BattlePrimStartIndex[0],
        x[0], y[0], g_BattleDisplayState->panelScale, g_BattleDisplayState->panelScale,
        g_BattleDisplayState->panelAngle);
    // Every package that is not a digit is drawn semi-transparent.
    for (j = first; j < g_BattleDisplayState->scaledPanelPackageCount * 2; j += 2) {
        SetSemiTrans(&((POLY_FT4 *)HUD_PRIMS->panelLists[3])[j + g_BattlePrimStartIndex[0]], 1);
    }
    g_BattleDisplayState->scaledPanelPrimStart = g_BattlePrimStartIndex[0];

    for (i = 0; i < g_BattleDisplayState->sizeSteps; i++) {
        g_BattleDisplayState->panelScale += 0x66;
        g_BattleDisplayState->panelAngle += 0x80;
    }
    g_BattleDisplayState->sizeSteps = 0;

    if (x[0] <= (u32)g_BattleDisplayState->xTarget) {
        g_BattleDisplayState->panelMode[slot] = 1;
    }
    if (y[0] >= (u32)g_BattleDisplayState->yTarget) {
        g_BattleDisplayState->panelMode[slot] = 1;
    }
}

void BattleLoadImageAndSync(RECT *pRect, u_long *pData) {
    LoadImage(pRect, pData);
    DrawSync(0);
}

s32 BattleDrawSpritePackage(s32 id, s32 pPrims, s16 x, s16 y) {
    return MenuResourceBuildScaledPolys(g_BattleSpriteArchive, id, pPrims, g_BattlePrimStartIndex[0], x, y, 0x1000);
}

s32 BattleDrawSpritePackageHalfScale(s32 id, s32 pPrims, s16 x, s16 y) {
    return MenuResourceBuildScaledPolys(g_BattleSpriteArchive, id, pPrims, g_BattlePrimStartIndex[0], x, y, 0x800);
}

