#include "common.h"
#include "psyq/libgpu.h"
#include "battle/battle_work.h"
#include "battle/actor.h"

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

// g_BattlePulseTrianglePrims: the eight POLY_G3 triangles BattleInitPulseTriangles
// builds, then the ramp and flags BattleUpdateRotationBuffer pulses them with.
typedef struct {
    /* 0x00 */ POLY_G3 prims[8];
    /* 0xE0 */ BattleColorRamp fade;
    /* 0xE4 */ u8 firstPrim; // index of the first triangle drawn this frame
    /* 0xE5 */ u8 fading;    // 1 while fading down, 0 while fading up
    /* 0xE6 */ u8 enabled[4];
} BattlePulseWork; // Size: 0xEA

// Partial view of the packet prim pool g_BattleGraphicsWork->pPacketPrims points at
// (BATTLE_PACKET_PRIM_POOL_SIZE bytes): the prim index each list of POLY_FT4s is
// drawn at, and the flag gating the four blocks at +0x0.
typedef struct {
    /* 0x000 */ POLY_FT4 prims[0x29];
    /* 0x668 */ u8 ft4PrimIndex;  // prim index of the blocks at +0x0/+0x50/+0xA0/+0xF0
    /* 0x669 */ u8 pending;       // while set, the four blocks at +0x0 have prims to add
    /* 0x66A */ u8 pairPrimIndex; // prim index of the lists at +0x280/+0x2D0/+0x320/+0x370
    /* 0x66B */ u8 pairPrimsPending; // while set, the pair lists and the menu cell list are added
    /* 0x66C */ u8 cellPrimIndex;  // prim index the cell prims were built at
    /* 0x66D */ u8 labelDrawn;     // set once the cell drew its label string
    /* 0x66E */ u8 digitCount;     // digits written into that bank
    /* 0x66F */ u8 numberPrimsPending; // while set, the cell's number prims are added
} BattlePacketPrims; // Size: 0x670

// Partial view of the sprite column draw buffer g_BattleSpriteColumnWork points at
// (0x5DA4 bytes, allocated by BattleAllocDrawBuffer). 0x0000-0x5D70 is prim data:
// one area per prim list, 0x50 bytes per package of that list, in the order the
// lists were laid out. Each list's package count and prim start are then read from
// a pair at 0x5D70 (the 0x4CE0 list and the 20-package panel list have their own),
// plus the counter that gates the 0x4CE0 list. A list's count and start are indexed
// independently: the lists are appended in a different order than declared here.
typedef struct {
    /* 0x0000 */ u8 unk0[0x3C0];
    /* 0x03C0 */ u8 unk3C0[0x960];
    /* 0x0D20 */ u8 unkD20[0x280];
    /* 0x0FA0 */ u8 unkFA0[0x780];
    /* 0x1720 */ u8 unk1720[0xE10];
    /* 0x2530 */ u8 unk2530[0xD70];
    /* 0x32A0 */ u8 unk32A0[0x820];
    /* 0x3AC0 */ u8 unk3AC0[0x370];
    /* 0x3E30 */ u8 unk3E30[0x50];
    /* 0x3E80 */ u8 unk3E80[0x550];
    /* 0x43D0 */ u8 unk43D0[0x2D0];
    /* 0x46A0 */ u8 unk46A0[0x640];
    /* 0x4CE0 */ u8 unk4CE0[0x190];
    /* 0x4E70 */ u8 unk4E70[0x140];
    /* 0x4FB0 */ u8 unk4FB0[0xF0];
    /* 0x50A0 */ u8 unk50A0[0x140];
    /* 0x51E0 */ u8 unk51E0[0xA0];
    /* 0x5280 */ u8 unk5280[0x140];
    /* 0x53C0 */ u8 unk53C0[0x190];
    /* 0x5550 */ u8 unk5550[0xF0];
    /* 0x5640 */ u8 unk5640[0x640];
    /* 0x5C80 */ u8 unk5C80[0xF0];
    /* 0x5D70 */ u8 packageCount[0x13]; // packages each list holds
    /* 0x5D83 */ u8 primStart[0x13];    // prim index each list was built at
    /* 0x5D96 */ u8 animPackageCount;   // package count of the 0x32A0 list
    /* 0x5D97 */ u8 animPrimStart;      // prim index of the 0x32A0 list
    /* 0x5D98 */ u8 panelPrimStart;     // prim index of the 20-package 0x46A0 list
    /* 0x5D99 */ u8 unk5D99[0x7];
    /* 0x5DA0 */ u8 listPrimStart;      // prim index the 0x4CE0 list was built at
    /* 0x5DA1 */ u8 listPackageCount;   // packages that list holds
    /* 0x5DA2 */ u16 columnCounter;     // frames the 0x4CE0 list has been drawn for
} BattleSpriteColumnWork; // Size: 0x5DA4

// the slot's display value, one 8-byte record per slot
typedef struct {
    /* 0x0 */ u8 value;
    /* 0x1 */ u8 unk1[7];
} BattleSlotDisplayValue; // Size: 0x8

extern u8 g_DebugPageIndex;
extern u8 *g_BattleGraphicsWork;
extern u8 g_BattleDisplayMode;
extern u8 g_BattleFrameDrawSuppressed;
extern u8 *g_BattleCurOT[];
extern s32 g_BattleRenderString;
extern BattlePrimPool *g_BattlePrimPool;
extern s32 g_BattlePrimStartIndex;
// the same object as g_BattlePrimStartIndex, declared as an array: stores through prim
// pointers may then alias it, so it is re-read after each one.
extern s32 g_BattlePrimStartIndexTable[] __asm__("g_BattlePrimStartIndex");
extern void *g_BattleSpriteArchive;
extern BattleWork *g_BattleDisplayState;
extern BattlePulseWork *g_BattlePulseTrianglePrims;
extern u16 g_BattleSlotScreenOrigins[];
extern u8 g_BattleSlotPageIndex;
extern u8 g_BattleActorCharIds[];
extern BattleSpriteColumnWork *g_BattleSpriteColumnWork;
extern u8 g_BattleSlotActorIds[];
extern u8 g_BattleSlotFlags[];
extern BattleSlotDisplayValue g_BattleSlotDisplayValue[];
// the per-slot table family (stride 0x170) seen from the slot's value pair:
// D_800CCDC4 is the slot's current value, D_800CCDC6 the value it is filled to
// the same object, read through a volatile lvalue: retail re-reads it (and so
// re-derives the whole prim address) before every store
extern volatile s32 g_BattlePrimStartIndexVolatile __asm__("g_BattlePrimStartIndex");
extern BattleTableEntry D_800CCDC4[];
extern BattleTableEntry D_800CCDC6[];
// the same table family seen from its other fields: the entry's +0x50 word and the
// two +0xA8 words, indexed 0xB8 words apart (the 0x170-byte stride)
extern u16 g_BattleSlotEntries[];
extern u16 D_800CCD6C[];
extern u16 D_800CCD6E[];
extern s16 g_BattleSlotCountdownTimers[];
extern BattleSlotGraphics *g_BattleSlotGraphics[];

extern u8 g_BattlePrimBuffer[];

// The draw state at g_BattleCurOT: the current ordering table and, 0x30 bytes in,
// the prim index g_BattlePrimStartIndex names.
typedef struct {
    /* 0x00 */ u8 *pOT;
    /* 0x04 */ u8 unk4[0x2C];
    /* 0x30 */ s32 primStart;
} BattleDrawState; // Size: 0x34
extern BattleDrawState g_BattleDrawState __asm__("g_BattleCurOT");

// The text slot table, 0x60 bytes per slot: the slot's two quads (from
// g_BattlePrimBuffer), and further on its on-screen flag and text width.
typedef struct {
    /* 0x00 */ POLY_FT4 polys[2];
    /* 0x50 */ u8 unk50[0x10];
} BattleTextSlotPrims; // Size: 0x60
extern BattleTextSlotPrims g_BattleTextSlotPrims[] __asm__("g_BattlePrimBuffer");
extern u8 g_BattleTextSlotVisible[][0x60];
extern u8 g_BattleTextSlotFlags[][0x60];

// The tile records (BattleTileTexture) with their page coordinates as 16-bit values
// (misc3.c's view of them).
typedef struct {
    /* 0x00 */ s32 tp;
    /* 0x04 */ s32 clutX;
    /* 0x08 */ s32 clutY;
    /* 0x0C */ u8 texPageX;
    /* 0x0D */ u8 padD[3];
    /* 0x10 */ u8 texPageY;
    /* 0x11 */ u8 pad11[3];
    /* 0x14 */ s32 unk14;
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
#define TILES ((BattleTilePageCoords *)(g_BattleGraphicsWork + 0xA238))
// the four cluts the slot gauge bars are drawn with
#define GAUGE_CLUTS ((u16 *)(g_BattleGraphicsWork + 0xA2AC))
// g_BattleSlotActorIds viewed as its 0x1C-byte rows.
extern u8 g_BattleSlotActorIdRows[][0x1C] __asm__("g_BattleSlotActorIds");

extern s32 func_8002675C(void *pDir, s32 index, void *pPrims, s32 context, s16 x, s16 y, s16 scale);
extern void BattleSetPolyFT4RectH13(POLY_FT4 *p, u16 x, s16 y, u8 u, u8 v, u8 dx);
extern void BattleAddPrimListToOT(u8 *pDest, s32 packageCount, s32 primStart);
extern void BattleRenderActorSplitDigitPanel(s32 index, u8 arg1);
extern void BattleRenderActorStatDigits(s32 index, u8 arg1);
extern s32 func_80072F38(s32 index, u8 arg1);
extern void BattleRenderActorValueDigits(s32 index);
extern s32 func_80025FA8(void *pDir, s32 id, u8 *pPrim, s32 context, u16 x, u16 y, u16 u, u16 v, u16 w);

// Adds every visible part of the battle HUD to the ordering table.
void func_80073B64(void) {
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
















void BattleAddTwoPrimLists(void) {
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

void BattleAddThreeFlaggedPrimLists(void) {
    if (g_BattleDisplayState->spriteColumnPending != 0) {
        BattleAddPrimListToOT(g_BattleGraphicsWork + 0xBA8, g_BattleDisplayState->spriteColumnPackageCount, g_BattleDisplayState->spriteColumnPrimStart);
    }

    if (g_BattleDisplayState->cursorPending != 0) {
        BattleAddPrimListToOT(g_BattleGraphicsWork + 0x27C8, g_BattleDisplayState->cursorPackageCount, g_BattleDisplayState->cursorPrimStart);
    }

    if (g_BattleDisplayState->menuColumnPending != 0) {
        BattleAddPrimListToOT(g_BattleGraphicsWork + 0x1E68, g_BattleDisplayState->menuColumnPackageCount, g_BattleDisplayState->menuColumnPrimStart);
    }
}

void BattleAddPanelAndSlotPrimLists(void) {
    BattleSlotGraphics *pSlot;
    s32 i;
    u32 primOfs;
    u32 slotPrimOfs;
    u32 primOfs2;

    primOfs = g_BattlePrimStartIndex * 12 + 0x8920;
    AddPrim(g_BattleCurOT[0] + 4, (u8 *)(primOfs + (u32)g_BattleGraphicsWork));

    for (i = 0; i < 4; i++) {
        if (g_BattleDisplayState->panelActive[i] != 0 && g_BattleDisplayMode == 1) {
            slotPrimOfs = (i * 2 + g_BattleDisplayState->panelPrimStart[i]) * 52 + 0x5A0;
            AddPrim(g_BattleCurOT[0] + 4, (u8 *)(slotPrimOfs + (u32)g_BattleGraphicsWork));
        }
    }

    primOfs2 = g_BattlePrimStartIndex * 12 + 0x8908;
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
    s32 value;

    for (i = 0, offset = 0; i < MAX_PARTY_MEMBERS; i++, offset += BATTLE_ACTOR_SLOT_STRIDE) {
        if (g_BattleDisplayState->slotMarks[i] != 0) {
            g_BattleDisplayState->statSpriteCount[i] = 0;
            g_BattleDisplayState->valueSpriteCount[i] = 0;
            flagOfs = i * BATTLE_SLOT_FLAGS_STRIDE; // also what keeps retail's sll in the 0x7F test's delay slot
            if (g_BattleSlotActorIds[offset] != BATTLE_SLOT_CHARACTER_NONE) {
                BattleRenderActorValueDigits(i);
                value = func_80072F38(i, g_BattleSlotFlags[flagOfs]);
                if (g_BattleSlotFlags[flagOfs] != 0) {
                    BattleRenderActorStatDigits(i, value);
                } else {
                    BattleRenderActorSplitDigitPanel(i, value);
                }
                g_BattleDisplayState->statDigitPrimStart[i] = *(u8 *)&g_BattlePrimStartIndex;
                g_BattleDisplayState->slotMarks[i] = 0;
            }
        }
    }
}
void BattleAddFourSlotPrims(void) {
    BattlePacketPrims *p;

    p = ((BattleGraphicsWork *)g_BattleGraphicsWork)->pPacketPrims;
    if (p->pending == 0) {
        return;
    }

    // Each AddPrim re-reads pPacketPrims, as retail does. The integer sum below (not
    // &p->prims[i + n]) is also retail's: the subscript form puts the base first in the
    // addu and measures 99.43%.

    AddPrim(g_BattleCurOT[0] + 4, (u8 *)(p->ft4PrimIndex * sizeof(POLY_FT4) + (s32)p));
    p = ((BattleGraphicsWork *)g_BattleGraphicsWork)->pPacketPrims;
    AddPrim(g_BattleCurOT[0] + 4, (u8 *)(p->ft4PrimIndex * sizeof(POLY_FT4) + (0x50 + (s32)p)));
    p = ((BattleGraphicsWork *)g_BattleGraphicsWork)->pPacketPrims;
    AddPrim(g_BattleCurOT[0] + 4, (u8 *)(p->ft4PrimIndex * sizeof(POLY_FT4) + (0xA0 + (s32)p)));
    p = ((BattleGraphicsWork *)g_BattleGraphicsWork)->pPacketPrims;
    AddPrim(g_BattleCurOT[0] + 4, (u8 *)(p->ft4PrimIndex * sizeof(POLY_FT4) + (0xF0 + (s32)p)));
}
void BattleAddPrimPair320(void) {
    BattlePacketPrims *p;

    p = ((BattleGraphicsWork *)g_BattleGraphicsWork)->pPacketPrims;
    AddPrim(g_BattleCurOT[0] + 4, (u8 *)(p->pairPrimIndex * sizeof(POLY_FT4) + (0x320 + (s32)p)));
    p = ((BattleGraphicsWork *)g_BattleGraphicsWork)->pPacketPrims;
    AddPrim(g_BattleCurOT[0] + 4, (u8 *)(p->pairPrimIndex * sizeof(POLY_FT4) + (0x370 + (s32)p)));
}
void BattleAddPrimPair280(void) {
    BattlePacketPrims *p;

    p = ((BattleGraphicsWork *)g_BattleGraphicsWork)->pPacketPrims;
    AddPrim(g_BattleCurOT[0] + 4, (u8 *)(p->pairPrimIndex * sizeof(POLY_FT4) + (0x280 + (s32)p)));
    p = ((BattleGraphicsWork *)g_BattleGraphicsWork)->pPacketPrims;
    AddPrim(g_BattleCurOT[0] + 4, (u8 *)(p->pairPrimIndex * sizeof(POLY_FT4) + (0x2D0 + (s32)p)));
}

void BattleAddDisplayStatePrims(void) {
    BattlePacketPrims *p;

    switch (g_BattleDisplayState->primState) {
    case 1:
        BattleAddFourSlotPrims();
        p = ((BattleGraphicsWork *)g_BattleGraphicsWork)->pPacketPrims;
        if (p->pending != 0) {
            AddPrim(g_BattleCurOT[0] + 4, (u8 *)(p->cellPrimIndex * sizeof(POLY_FT4) + (0x410 + (s32)p)));
            p = ((BattleGraphicsWork *)g_BattleGraphicsWork)->pPacketPrims;
            AddPrim(g_BattleCurOT[0] + 4, (u8 *)(p->cellPrimIndex * sizeof(POLY_FT4) + (0x460 + (s32)p)));
            p = ((BattleGraphicsWork *)g_BattleGraphicsWork)->pPacketPrims;
            AddPrim(g_BattleCurOT[0] + 4, (u8 *)(p->cellPrimIndex * sizeof(POLY_FT4) + (0x4B0 + (s32)p)));
            p = ((BattleGraphicsWork *)g_BattleGraphicsWork)->pPacketPrims;
            AddPrim(g_BattleCurOT[0] + 4, (u8 *)(p->cellPrimIndex * sizeof(POLY_FT4) + (0x500 + (s32)p)));
            p = ((BattleGraphicsWork *)g_BattleGraphicsWork)->pPacketPrims;
            AddPrim(g_BattleCurOT[0] + 4, (u8 *)(p->cellPrimIndex * sizeof(POLY_FT4) + (0x550 + (s32)p)));
            p = ((BattleGraphicsWork *)g_BattleGraphicsWork)->pPacketPrims;
            AddPrim(g_BattleCurOT[0] + 4, (u8 *)(p->cellPrimIndex * sizeof(POLY_FT4) + (0x5A0 + (s32)p)));
        }
        p = ((BattleGraphicsWork *)g_BattleGraphicsWork)->pPacketPrims;
        if (p->pairPrimsPending != 0) {
            if (p->digitCount != 0) {
                AddPrim(g_BattleCurOT[0] + 4, (u8 *)(p->cellPrimIndex * sizeof(POLY_FT4) + (0x3C0 + (s32)p)));
            }
            p = ((BattleGraphicsWork *)g_BattleGraphicsWork)->pPacketPrims;
            AddPrim(g_BattleCurOT[0] + 4, (u8 *)(p->pairPrimIndex * sizeof(POLY_FT4) + (0x140 + (s32)p)));
            BattleAddPrimListToOT(
                (u8 *)((BattleGraphicsWork *)g_BattleGraphicsWork)->pPacketPrims + 0x190,
                ((BattlePacketPrims *)((BattleGraphicsWork *)g_BattleGraphicsWork)->pPacketPrims)->digitCount,
                ((BattlePacketPrims *)((BattleGraphicsWork *)g_BattleGraphicsWork)->pPacketPrims)->pairPrimIndex);
            BattleAddPrimPair280();
            BattleAddPrimPair320();
        }
        break;
    case 2:
        BattleAddFourSlotPrims();
        p = ((BattleGraphicsWork *)g_BattleGraphicsWork)->pPacketPrims;
        if (p->pairPrimsPending != 0) {
            AddPrim(g_BattleCurOT[0] + 4, (u8 *)(p->pairPrimIndex * sizeof(POLY_FT4) + (0x140 + (s32)p)));
            p = ((BattleGraphicsWork *)g_BattleGraphicsWork)->pPacketPrims;
            AddPrim(g_BattleCurOT[0] + 4, (u8 *)(p->pairPrimIndex * sizeof(POLY_FT4) + (0x190 + (s32)p)));
        }
        if (((BattlePacketPrims *)((BattleGraphicsWork *)g_BattleGraphicsWork)->pPacketPrims)->labelDrawn != 0) {
            BattleAddPrimPair320();
            BattleAddPrimPair280();
        }
        break;
    case 3:
        BattleAddFourSlotPrims();
        p = ((BattleGraphicsWork *)g_BattleGraphicsWork)->pPacketPrims;
        if (p->numberPrimsPending != 0) {
            AddPrim(g_BattleCurOT[0] + 4, (u8 *)(p->cellPrimIndex * 36 + (0x5F0 + (s32)p)));
            p = ((BattleGraphicsWork *)g_BattleGraphicsWork)->pPacketPrims;
            AddPrim(g_BattleCurOT[0] + 4, (u8 *)(p->cellPrimIndex * 24 + (0x638 + (s32)p)));
        }
        break;
    case 4:
        BattleAddFourSlotPrims();
        p = ((BattleGraphicsWork *)g_BattleGraphicsWork)->pPacketPrims;
        if (p->pairPrimsPending != 0) {
            if (p->digitCount != 0) {
                AddPrim(g_BattleCurOT[0] + 4, (u8 *)(p->cellPrimIndex * sizeof(POLY_FT4) + (0x3C0 + (s32)p)));
            }
            p = ((BattleGraphicsWork *)g_BattleGraphicsWork)->pPacketPrims;
            AddPrim(g_BattleCurOT[0] + 4, (u8 *)(p->pairPrimIndex * sizeof(POLY_FT4) + (0x140 + (s32)p)));
            BattleAddPrimPair280();
            BattleAddPrimPair320();
        }
        break;
    case 5:
        BattleAddFourSlotPrims();
        break;
    }
}

void BattleAddSpriteColumnPrimLists(void) {
    u16 counter;

    if (g_BattleDisplayState->actorPrimListsPending != 0) {
        BattleAddPrimListToOT(g_BattleSpriteColumnWork->unk3E80, g_BattleSpriteColumnWork->packageCount[7],
                      g_BattleSpriteColumnWork->primStart[3]);
        BattleAddPrimListToOT(g_BattleSpriteColumnWork->unk5280, g_BattleSpriteColumnWork->packageCount[12],
                      g_BattleSpriteColumnWork->primStart[8]);
        BattleAddPrimListToOT(g_BattleSpriteColumnWork->unk53C0, g_BattleSpriteColumnWork->packageCount[13],
                      g_BattleSpriteColumnWork->primStart[9]);
        BattleAddPrimListToOT(g_BattleSpriteColumnWork->unk43D0, g_BattleSpriteColumnWork->packageCount[15],
                      g_BattleSpriteColumnWork->primStart[11]);
    }

    if (g_BattleDisplayState->actorDrawActive == 0) {
        return;
    }

    BattleAddPrimListToOT(g_BattleSpriteColumnWork->unk46A0, BATTLE_PANEL_LIST_PACKAGE_COUNT,
                  g_BattleSpriteColumnWork->panelPrimStart);
    BattleAddPrimListToOT(g_BattleSpriteColumnWork->unk0, g_BattleSpriteColumnWork->packageCount[0],
                  g_BattleSpriteColumnWork->primStart[15]);
    BattleAddPrimListToOT(g_BattleSpriteColumnWork->unk1720, g_BattleSpriteColumnWork->packageCount[4],
                  g_BattleSpriteColumnWork->primStart[0]);

    counter = g_BattleSpriteColumnWork->columnCounter + 1;
    g_BattleSpriteColumnWork->columnCounter = counter;
    if ((s16)counter < 15) {
        BattleAddPrimListToOT(g_BattleSpriteColumnWork->unk4CE0, g_BattleSpriteColumnWork->listPackageCount,
                      g_BattleSpriteColumnWork->listPrimStart);
    } else if ((s16)counter >= 21) {
        g_BattleSpriteColumnWork->columnCounter = 0;
    }

    BattleAddPrimListToOT(g_BattleSpriteColumnWork->unk3AC0, g_BattleSpriteColumnWork->packageCount[5],
                  g_BattleSpriteColumnWork->primStart[1]);
    BattleAddPrimListToOT(g_BattleSpriteColumnWork->unk3E30, g_BattleSpriteColumnWork->packageCount[6],
                  g_BattleSpriteColumnWork->primStart[2]);
    BattleAddPrimListToOT(g_BattleSpriteColumnWork->unk4E70, g_BattleSpriteColumnWork->packageCount[8],
                  g_BattleSpriteColumnWork->primStart[4]);
    BattleAddPrimListToOT(g_BattleSpriteColumnWork->unk4FB0, g_BattleSpriteColumnWork->packageCount[9],
                  g_BattleSpriteColumnWork->primStart[5]);
    BattleAddPrimListToOT(g_BattleSpriteColumnWork->unk50A0, g_BattleSpriteColumnWork->packageCount[10],
                  g_BattleSpriteColumnWork->primStart[6]);
    BattleAddPrimListToOT(g_BattleSpriteColumnWork->unk51E0, g_BattleSpriteColumnWork->packageCount[11],
                  g_BattleSpriteColumnWork->primStart[7]);
    BattleAddPrimListToOT(g_BattleSpriteColumnWork->unk2530, g_BattleSpriteColumnWork->packageCount[14],
                  g_BattleSpriteColumnWork->primStart[10]);
    BattleAddPrimListToOT(g_BattleSpriteColumnWork->unk32A0, g_BattleSpriteColumnWork->animPackageCount,
                  g_BattleSpriteColumnWork->animPrimStart);
    BattleAddPrimListToOT(g_BattleSpriteColumnWork->unk3C0, g_BattleSpriteColumnWork->packageCount[1],
                  g_BattleSpriteColumnWork->primStart[16]);
    BattleAddPrimListToOT(g_BattleSpriteColumnWork->unkD20, g_BattleSpriteColumnWork->packageCount[2],
                  g_BattleSpriteColumnWork->primStart[17]);
    BattleAddPrimListToOT(g_BattleSpriteColumnWork->unkFA0, g_BattleSpriteColumnWork->packageCount[3],
                  g_BattleSpriteColumnWork->primStart[18]);
}
void BattleUpdateRotationBuffer(void) {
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

    BattleAddPrimListToOT(g_BattleSpriteColumnWork->unk5550, g_BattleSpriteColumnWork->packageCount[16],
                  g_BattleSpriteColumnWork->primStart[12]);
    BattleAddPrimListToOT(g_BattleSpriteColumnWork->unk5640, g_BattleSpriteColumnWork->packageCount[17],
                  g_BattleSpriteColumnWork->primStart[13]);
    BattleAddPrimListToOT(g_BattleSpriteColumnWork->unk5C80, g_BattleSpriteColumnWork->packageCount[18],
                  g_BattleSpriteColumnWork->primStart[14]);
}

void BattleAddPrimAndRenderObject(void) {
    BattlePrimPool *pPool;
    s32 off;

    if (g_BattleDisplayState->packagePending != 0) {
        pPool = g_BattlePrimPool;
        // the cast over the sum keeps retail's product-first addu; &pPool->prims[i] is base-first (99.74%)
        off = pPool->primIndex * sizeof(POLY_FT4) + 0x7A4;
        AddPrim(g_BattleCurOT[0] + 4, (u8 *)(off + (s32)pPool));
    }

    if (g_BattleDisplayState->objectRenderPending != 0) {
        func_80034888(g_BattleRenderString, g_BattleCurOT[0] + 4, g_BattlePrimStartIndex);
    }
}

// One POLY_FT4 per visible text slot: slot 0 at the top of the screen, the
// others along the bottom, two rows of text per texture row pair.
void func_8007500C(void) {
    s32 i;

    for (i = 0; i < 8; i++) {
        if (g_BattleTextSlotVisible[i][0] != 0) {
            if (i == 0) {
                BattleSetPolyFT4RectH13(&g_BattleTextSlotPrims[i].polys[g_BattleDrawState.primStart],
                                        0x40 - (g_BattleTextSlotFlags[i][0] >> 1), 0x2C, 0, 0,
                                        g_BattleTextSlotFlags[i][0]);
            } else {
                BattleSetPolyFT4RectH13(&g_BattleTextSlotPrims[i].polys[g_BattleDrawState.primStart],
                                        0x9A - (g_BattleTextSlotFlags[i][0] >> 1), 0xCA, 0,
                                        (i / 2) * 13, g_BattleTextSlotFlags[i][0]);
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
            *(volatile s16 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].x0 = slot * 0x60 + (g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot] + 0x28);
            *(volatile s16 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].y0 = 0x22;
            *(volatile s16 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].x1 = slot * 0x60 + (g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot] + 0x28) + g_BattleSlotDisplayValue[slot].value * 2;
            *(volatile s16 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].y1 = 0x22;
            *(volatile s16 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].x2 = slot * 0x60 + (g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot] + 0x28);
            *(volatile s16 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].y2 = 0x26;
            *(volatile s16 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].x3 = slot * 0x60 + (g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot] + 0x28) + g_BattleSlotDisplayValue[slot].value * 2;
            *(volatile s16 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].y3 = 0x26;
            *(volatile u8 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].r0 = 0;
            *(volatile u8 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].g0 = 0xFF;
            *(volatile u8 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].b0 = 0;
            ((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].r1 = 0;
            *(volatile u8 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].g1 = 0xFF;
            ((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].b1 = 0;
            break;
        case 2:
            value = D_800CCDC4[slot].flags;
            full = D_800CCDC6[slot].flags;
            // the gauge is 56 pixels wide at 100 percent
            width = value * 100 / full * 5600 / 10000;
            *(volatile s16 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].x0 = slot * 0x60 + (g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot] + 0x28);
            *(volatile s16 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].y0 = 0x22;
            *(volatile s16 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].x1 = slot * 0x60 + 0x28 + g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot] + width;
            *(volatile s16 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].y1 = 0x22;
            *(volatile s16 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].x2 = slot * 0x60 + (g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot] + 0x28);
            *(volatile s16 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].y2 = 0x26;
            *(volatile s16 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].x3 = slot * 0x60 + 0x28 + g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot] + width;
            *(volatile s16 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].y3 = 0x26;
            if (value >= full / 4) {
                *(volatile u8 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].r0 = 0;
                *(volatile u8 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].g0 = 0;
                *(volatile u8 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].b0 = 0xFF;
                *(volatile u8 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].r1 = 0;
                *(volatile u8 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].g1 = 0;
                ((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].b1 = 0xFF;
            } else if (value >= full / 8) {
                *(volatile u8 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].r0 = 0xFF;
                *(volatile u8 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].g0 = 0xFF;
                *(volatile u8 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].b0 = 0;
                *(volatile u8 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].r1 = 0xFF;
                *(volatile u8 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].g1 = 0xFF;
                ((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].b1 = 0;
            } else {
                *(volatile u8 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].r0 = 0xFF;
                *(volatile u8 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].g0 = 0x7F;
                *(volatile u8 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].b0 = 0x7F;
                *(volatile u8 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].r1 = 0xFF;
                *(volatile u8 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].g1 = 0x7F;
                ((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].b1 = 0x7F;
            }
            break;
        }
    }
}

// Draws each party slot's gauge: the bar under its panel while the panel is being built
// (the countdown timer), otherwise the vertical bar at the bottom left.
void func_80075938(void) {
    s32 slot;
    s32 width[4];
    s32 flagsOff;
    u16 clut;

    BattleBuildSlotGaugePrims();
    g_BattleDisplayState->unk82 = 0;
    for (slot = 0; slot < 3; slot++) {
        flagsOff = slot * BATTLE_SLOT_FLAGS_STRIDE;
        if (g_BattleSlotActorIdRows[slot][0] != BATTLE_SLOT_CHARACTER_NONE) {
            if (width[slot] < 0) {
                width[slot] = 0;
            }
            if (g_BattleDisplayState->panelMode[slot] == 0) {
                width[slot] = (100 - (g_BattleSlotCountdownTimers[slot] * 100) / g_BattleSlotCountdownTimers[slot - 0xB]) * 5600 / 10000;
                setXY4(&HUD_PRIMS->gaugeBars[slot * 2 + g_BattlePrimStartIndexTable[0]],
                       g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot] + slot * 0x60 + 0x2D, 0x1A,
                       slot * 0x60 + (g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot] + 0x2C) + ((u16)width[slot] + 1), 0x1A,
                       g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot] + slot * 0x60 + 0x2D, 0x1E,
                       slot * 0x60 + (g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot] + 0x2C) + ((u16)width[slot] + 1), 0x1E);
                setUVWH(&HUD_PRIMS->gaugeBars[slot * 2 + g_BattlePrimStartIndexTable[0]],
                        (TILES[0].texPageX & 0x3F) << 1, TILES[0].texPageY, width[slot] * 2, 4);
                if (((D_800CCD6C[slot * 0xB8] | D_800CCD6E[slot * 0xB8]) & 0x8000) != 0) {
                    clut = GAUGE_CLUTS[3];
                } else if ((g_BattleSlotEntries[slot * 0xB8] & 0x1000) != 0) {
                    clut = GAUGE_CLUTS[2];
                } else {
                    clut = GAUGE_CLUTS[0];
                }
                HUD_PRIMS->gaugeBars[slot * 2 + g_BattlePrimStartIndexTable[0]].clut = clut;
                g_BattleDisplayState->panelActive[slot] = 1;
            } else {
                width[slot] = (100 - g_BattleSlotCountdownTimers[slot]) * 5600 / 10000;
                if (g_BattleSlotFlags[flagsOff] != 0 && g_BattleActorCharIds[slot] != 7) {
                    width[slot] = (D_800CCDC4[slot].flags * 100 / D_800CCDC6[slot].flags) * 5600 / 10000;
                }
                setXY4(&HUD_PRIMS->gaugeBars[6 + g_BattlePrimStartIndexTable[0]],
                       0xC, 0xCE, 0xC, 0xCE - width[slot] * 2, 0x14, 0xCE, 0x14, 0xCE - width[slot] * 2);
                setUVWH(&HUD_PRIMS->gaugeBars[6 + g_BattlePrimStartIndexTable[0]],
                        (TILES[0].texPageX & 0x3F) << 1, TILES[0].texPageY, width[slot] * 2, 4);
                HUD_PRIMS->gaugeBars[6 + g_BattlePrimStartIndexTable[0]].clut = GAUGE_CLUTS[1];
                if (g_BattleDisplayState->primListsPending != 0) {
                    g_BattleDisplayState->unk82 = 1;
                }
            }
        } else {
            g_BattleDisplayState->panelActive[slot] = 0;
        }
    }
}





// ROUND 704b2 (redo lane): 95.47 -> 96.33% / 2784 bytes / 696 insns (retail's exact size), 134 -> 88
// differing lines. **THE GIV LEVER, and it retires the "allocator/qsort wall" reading above.** Writing
// the two byte offsets as STATEMENTS at the top of the body instead of as for-clause IVs:
//     for (slot = 0; slot < 3; slot++) { actorOff = slot * 0x1C; flagsOff = slot * 8; ...
// makes loop.c strength-reduce BOTH products, so their init copies are emitted at the END of the
// preheader (`move t6,zero` / `move t5,zero`, exactly retail's positions 20 and 23) instead of at
// source position 2. With that one change the whole 33-instruction preheader AND the 8-IV loop bottom
// (addiu t2,368 / t4,2 / a3,2 / t3,96 / t7,2 / t6,28 / t1,1 / t5,8 in the bnez slot) are now
// byte-identical to retail, and the register hand-out that rounds 522/583/601/660/680 called a
// priority-tie/qsort wall is identical too (0x1A $s0, 0x1E $s1, 0xC $s2, flagsOff $t5, actorOff $t6,
// pLimit $t7, magic $t8). So "cc1 2.6.0 will not strength-reduce slot * 0x1C" (round 476, note above)
// is true only while the product is written INLINE in the subscript.
// WHAT IS LEFT: three constructs, all SCHEDULER placement at retail's instruction count and multiset.
// (1) arm A: retail stores width[slot] before loading g_BattlePrimStartIndex and builds the poly index
//     below the mult/mfhi chain; this body fills the mult latency hole with that load (so the index
//     register is $a0 here, $v0 there). `do { } while (0);` between the width store and the first prim
//     store MEASURED DEAD: 697 insns / 177 lines / 94.22 - barriers cost code in this body (same as the
//     round-660(b) arm-B barrier), so do not re-try them.
// (2) arm A: retail hoists the g_BattleDisplayState load for `panelActive[slot] = 1` above the clut
//     index chain ($a0 + early `addu a0,a0,t1`); this body emits it after the volatile clut store ($v0).
// (3) arm B: retail adds the panel quad's +6 to the prim INDEX (`addiu v1,v1,6`, then displacement
//     0x5AE); gcc folds the 6*0x34 into the displacement (0x6E6). MEASURED DEAD: `s32 panelSlot =
//     6 + g_BattlePrimStartIndexVolatile;` makes gcc hoist the whole index chain out of the loop and
//     collapses the function to 569 insns / 76.71 - never spell it with a local.
// (4) cosmetic leftovers: the texture-byte pair is $a0/$v0 swapped twice, and one reorg row
//     (`sll a2,t1,0x2` in the beqz slot vs `li v0,0x7`).





// ROUND 601 (redo lane): un-parked and re-measured 95.47 percent / 2784 bytes / 696 insns =
// retail's exact size, 134 differing lines (54 diff rows, all but three a register NAME). Two
// measured and one diagnostic, all against the body below:
// (a) DEAD: an empty `do { } while (0);` between `g_BattleDisplayState->unk82 = 0;` and the `for`
//     is byte-identical (95.47 / 134 lines). The 2.6.0 block barrier that closed battle/misc33 and
//     world_map/misc6 has nothing to split here - the for-init already starts a block.
// (b) DEAD: `for (slot = 0, actorOff = 0, flagsOff = 0; ...)` = 95.46 / 136 lines. Re-confirms
//     round 522 on this body: the for-init order flagsOff-first is the one to keep.
// (c) THE DIAGNOSTIC THAT CLOSES THE HAND-OUT: the caller-saved hand-out is the exact REVERSE of
//     the preheader's def order. Retail's own preheader emits magic(0x68DB8BAD) at insn 2,
//     pLimit(timerBase-0xB) at 12, actorOff's `move t6,zero` at 13, flagsOff's `move t5,zero` at
//     15, and its hand-out is t5 flagsOff / t6 actorOff / t7 pLimit / t8 magic - a clean
//     reversal. Ours emits the two source inits at preheader positions 2-3 and the loop.c
//     invariants after them (magic 5, pLimit 13), so our IVs can never be born last: every
//     for-init permutation moves WHICH of the two takes t8 and none can put flagsOff after magic.
//     The only shape whose IV inits are born from strength_reduce instead of the source is already
//     measured dead on the instruction count (rounds 501b/522(4): 693 insns, 3 short). Same
//     reading for the 0x1A/0x1E/0xC set: their source birth order IS retail's emission order and
//     the hand-out is a 3-cycle of it (qsort tie, all three 2-ref), i.e. not reachable from C.
// (d) The three non-register rows, all at retail's size: arm B's clut store folds the +6 into the
//     displacement where retail adds it to the index, and the panelActive address chain plus the
//     `sll a2,t1,2` / `li v0,0x7` pair sit in each other's delay slots (reorg). Won't move the
//     hand-out.






void BattleDrawFrameScreenMode1(void) {
    if (g_BattleFrameDrawSuppressed == 0) {
        BattleExpandSlotRects();
        BattleRenderSlotStatDigits();
        func_80075938();
        func_80073538();
        BattleAddScrollRowPrims();
        func_80073B64();
        BattleAddTwoPrimLists();
        BattleAddThreeFlaggedPrimLists();
        func_8007500C();
        BattleAddThreePrimLists();
        BattleAddDisplayStatePrims();
        BattleUpdateRotationBuffer();
        BattleAddPanelAndSlotPrimLists();
        func_80088B80();
        BattleAddSpriteColumnPrimLists();
    }
}


void func_800764B4(void) {
    g_DebugPageIndex = 0;
    BattleExpandSlotRects();
    func_801DE594();
    BattleAddPanelAndSlotPrimLists();
}

void BattleDrawFrameScreenMode2(void) {
    BattleExpandSlotRects();
    func_80073538();
    BattleAddThreeFlaggedPrimLists();
    func_8007500C();
    BattleAddPrimAndRenderObject();
    BattleAddPanelAndSlotPrimLists();
    func_80088B80();
    BattleAddSpriteColumnPrimLists();
}

void BattleDrawFrameByScreenMode(void) {
    switch (g_BattleDisplayMode) {
    case 0:
        func_800764B4();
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
    u16 *pOrigin;
    mem_addr origins;
    s32 index;
    s32 base;
    s32 offset;
    s32 offset2;
    s32 height;
    u32 divisor;
    s32 scaled;

    index = g_BattleSlotPageIndex * 3 + slot;
    origins = (mem_addr)g_BattleSlotScreenOrigins;
    pOrigin = (u16 *)(index * 2 + origins);
    base = *pOrigin;
    g_BattleDisplayState->y = 0x1C;
    offset = base + 0x48;
    g_BattleDisplayState->x = slot * 0x60 + offset;
    if (g_BattleSlotFlags[slot * BATTLE_SLOT_FLAGS_STRIDE] != 0 && g_BattleActorCharIds[slot] != 7) {
        offset2 = *pOrigin + 0x44;
        g_BattleDisplayState->y = 0x24;
        g_BattleDisplayState->x = slot * 0x60 + offset2;
    }

    g_BattleDisplayState->xTarget = 0x10;
    g_BattleDisplayState->yTarget = 0x98;
    pWork = g_BattleDisplayState;
    height = pWork->x - 5;
    pWork->xStep = height - pWork->xTarget;
    divisor = pWork->y + 5;
    pWork->yStep = pWork->yTarget - divisor;
    divisor = pWork->yStep;
    scaled = (pWork->xStep << 8) / divisor;
    pWork->panelScale = 0x800;
    g_BattleDisplayState->moveSteps = BATTLE_MOVE_STEPS_PER_FRAME;
    pWork->yStep = 0x100;
    pWork->xOffset = 0;
    pWork->yOffset = 0;
    pWork->panelAngle = 0;
    pWork->xStep = scaled;
    g_BattleDisplayState->sizeSteps = 1;
    g_BattleDisplayState->panelMode[slot]--;
}

// Steps the panel move of the slot and draws the panel at its current scale and angle.
// 96.40%, 728 bytes / 182 insns = retail's size. Residual: only the second func_80025FA8
// setup. Retail loads the package count straight into s0 (lbu s0,0x77(v1)), forms a2 =
// s0*80, and doubles s0 in place late in the argument setup (sll s0,s0,1 before lw
// g_BattleGraphicsWork); ours loads it into v1 and emits sll s0,v1,1 first, so the state
// pointer moves to t0. Ruled out: count*2 as statement/for-init/comma/inside do-while, count
// in its own s32/u8 local, the call result in a temp, POLY_FT4 indexing for arg 3
// (first*40); doubling after the call sinks into the entry-test delay slot (181 insns).
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc2", func_80076710);
#else
void func_80076710(s32 slot) {
    u16 x[4];
    u16 y[4];
    s32 i;
    s32 first;

    for (i = 0; i < g_BattleDisplayState->moveSteps; i++) {
        g_BattleDisplayState->xOffset -= g_BattleDisplayState->xStep;
        g_BattleDisplayState->yOffset += g_BattleDisplayState->yStep;
        x[0] = ((u32)g_BattleDisplayState->xOffset >> 8) + g_BattleDisplayState->x;
        y[0] = ((u32)g_BattleDisplayState->yOffset >> 8) + g_BattleDisplayState->y;
    }
    g_BattleDisplayState->moveSteps = 0;

    g_BattleDisplayState->scaledPanelPackageCount = 0;
    g_BattleDisplayState->scaledPanelPackageCount = func_80025FA8(g_BattleSpriteArchive, 0x52,
        HUD_PRIMS->panelLists[3], g_BattlePrimStartIndexTable[0], x[0], y[0], g_BattleDisplayState->panelScale,
        g_BattleDisplayState->panelScale, g_BattleDisplayState->panelAngle);
    first = g_BattleDisplayState->scaledPanelPackageCount * 2;
    g_BattleDisplayState->scaledPanelPackageCount += func_80025FA8(g_BattleSpriteArchive, 0x53,
        HUD_PRIMS->panelLists[3] + g_BattleDisplayState->scaledPanelPackageCount * 0x50, g_BattlePrimStartIndexTable[0],
        x[0], y[0], g_BattleDisplayState->panelScale, g_BattleDisplayState->panelScale,
        g_BattleDisplayState->panelAngle);
    // Every package that is not a digit is drawn semi-transparent.
    for (; first < g_BattleDisplayState->scaledPanelPackageCount * 2; first += 2) {
        SetSemiTrans(&((POLY_FT4 *)HUD_PRIMS->panelLists[3])[first + g_BattlePrimStartIndexTable[0]], 1);
    }
    g_BattleDisplayState->scaledPanelPrimStart = g_BattlePrimStartIndexTable[0];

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
#endif







void BattleLoadImageAndSync(RECT *pRect, u_long *pData) {
    LoadImage(pRect, pData);
    DrawSync(0);
}


void BattleDrawSpritePackage(s32 arg0, s32 arg1, s16 arg2, s16 arg3) {
    func_8002675C(g_BattleSpriteArchive, arg0, arg1, g_BattlePrimStartIndex, arg2, arg3, 0x1000);
}

void BattleDrawSpritePackageHalfScale(s32 arg0, s32 arg1, s16 arg2, s16 arg3) {
    func_8002675C(g_BattleSpriteArchive, arg0, arg1, g_BattlePrimStartIndex, arg2, arg3, 0x800);
}

