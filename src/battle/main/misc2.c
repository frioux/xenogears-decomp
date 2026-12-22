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
// the same object as g_BattlePrimStartIndex, declared as an array so cc1 2.6.0 holds
// its address in a register across a call (a scalar extern is rematerialised).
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
    /* 0x05A0 */ u8 unk5A0[0x1A0];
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

// 92.72% at 2780 bytes / 695 insns against retail 696. Structurally COMPLETE: filtering the 201 differing diff lines for changed OPCODES leaves four (a delay-slot sll vs li+nop, one sll a1,t1,2 vs nop, and a hoisted li a1,0x14 that retail reloads), everything else is register naming. Residual: cc1 2.6.0 does not form retail biv for g_BattleSlotActorIds[slot * 0x1C] (this body emits sll/subu/sll from t1 every pass where retail walks t6 += 0x1C) and rotates the caller-saved set (the width array base is t0 in the panelMode==0 arm and a freshly computed a2 in the else arm, so the source took &width[slot] twice; the texture byte is in a0 and the width word in v0, this body has them swapped).
// LOAD-BEARING SPELLINGS: every prim store is a volatile lvalue and the index is read through g_BattlePrimStartIndexVolatile (same lever as BattleBuildSlotGaugePrims; without them the body collapses); the two quads are POLY_GT4s at gfx+0x5A0 indexed slot*2+primIndex, the panel quad at 6+primIndex; x0/x2 must be spelled origin + slot*0x60 + 0x2D, NOT slot-first (addu operand order, 90.61 with slot-first); the width term of x1/x3 wants (u16)width[slot] + 1, which keeps retail lhu+addiu.
// Tried: slot-first x spelling 90.61, (u16) width term 92.72. Next lever: permuter - structure is right, only allocation and four opcodes differ.
// 94.12% at 2780 bytes / 695 insns against retail 696 - ONE instruction SHORT, so it cannot link.
// WHAT IT TOOK THIS ROUND (92.72 -> 94.12, 201 -> 159 differing lines):
// (1) the actor-id byte offset needs its OWN for-clause IV: `for (slot = 0, actorOff = 0; slot < 3;
//     slot++, actorOff += 0x1C, ...)` with `g_BattleSlotActorIds[actorOff]`. cc1 2.6.0 will not
//     strength-reduce `slot * 0x1C` (it derives 28i as 4*(8i-i) from t1 inline - 3 insns) but it DOES
//     reduce an explicit IV, giving retail's `addiu t6,t6,0x1C` at the loop bottom. 92.72 -> 93.40.
//     Same shape and same reason as battle/main/misc1's parked func_80073538.
// (2) arm B's tail needs a `BattleWork *pState = g_BattleDisplayState;` local assigned BEFORE the
//     clut store and read after it (`if (pState->primListsPending != 0) pState->unk82 = 1;`). That is
//     what keeps the pointer in $a1 across the volatile clut store, as retail does; with two separate
//     `g_BattleDisplayState->` reads the load is emitted after the store with a nop in front of it.
//     93.40 -> 94.12, 181 -> 159 lines, and it also restored retail's prologue exactly (ra,s2,s1,s0
//     saved at 0x2C/0x28/0x24/0x20 and the $s2 slot for the constant 0xC).
// LOAD-BEARING SPELLINGS (all measured): every prim store is a volatile lvalue and the prim index is
// read through g_BattlePrimStartIndexVolatile (same lever as BattleBuildSlotGaugePrims; without them
// the body collapses); the two quads are POLY_GT4s at gfx+0x5A0 indexed slot*2+primIndex, the panel
// quad at 6+primIndex; x0/x2 must be spelled origin + slot*0x60 + 0x2D, NOT slot-first (addu operand
// order, 90.61 with slot-first); the width term of x1/x3 wants (u16)width[slot] + 1, which keeps
// retail's lhu+addiu.
// THE REMAINING ONE INSTRUCTION is the preheader: retail emits `lui v0,%hi(g_BattleSlotCountdownTimers)`
// / `addiu v0,v0,%lo` / `move t4,v0` (3 insns, the address pseudo copied into pTimer) where this body
// emits `lui t4` / `addiu t4` (2). Tried dead this round: `pLimit = g_BattleSlotCountdownTimers - 0xB;`
// in place of `pTimer - 0xB` (byte-identical). Also still off: retail does NOT hoist the 0x14 of the
// panel quad (it re-materialises `li a1,0x14` once per iteration in arm B) while this body keeps it in
// $t9, so retail's constant set is $s0=0x1A,$s1=0x1E,$s2=0xC,$t9=0xCE,$t8=the 0x68DB8BAD magic and
// this body's is $s0,$s1,$s2,$t8=0xCE,$t9=0x14,$t5=magic; and retail schedules the width/poly-index
// loads BELOW the mult/mfhi chain where this body fills that hole with them, and re-forms
// `&width[slot]` twice (t0 in the panelMode==0 arm, a freshly shifted a2 in the else arm).
// Next lever: permuter from this body - the structure is right (695 vs 696, same calls and branches),
// what is left is the constant set and that one preheader copy.
// ROUND 488 re-measured from this body (94.12% / 2780 bytes / 695 insns, 159 differing lines) and
// closed two spellings for good:
// (a) retail's eighth loop IV (`addiu t5,t5,0x8` at the loop bottom, the byte offset of
//     g_BattleSlotFlags, whose access retail does as `lui at / addu at,at,t5 / lbu`) is NOT reachable:
//     spelling it `s32 flagsOff` + `flagsOff += 8` in the for-clause and `g_BattleSlotFlags[flagsOff]`
//     measures 93.85% / 2792 bytes / 698 insns, 190 lines - cse/gcse keeps the explicit IV but the
//     extra loop-live value costs a callee-saved register ($s3 saved, frame 0x30 -> 0x38) and pushes
//     0x1A/0x1E/0xC into $s1/$s2/$s3 and 0x14 into $s0. The 8-IV set and the 7-IV set are not both
//     affordable in one body, so the missing addiu cannot be bought this way.
// (b) moving `pTimer = g_BattleSlotCountdownTimers;` / `pLimit = pTimer - 0xB;` INTO the for-clause
//     init measures 94.10% / 163 lines: it renames pLimit to $t6 and actorOff to $t7 (retail has
//     $t7/$t6) and still emits `lui t4` + `addiu t4` with no `move t4,v0`.
// (c) preset ruled out: try_flags --all --gcc gcc-2.7.2-cdk-psx gives 85.51 for this body (and breaks
//     the unit's matched functions: BattleRenderSlotStatDigits 78.94, BattleInitPanelMove 89.58,
//     BattleAddFourSlotPrims 87.69), so 2.6.0 is the right compiler here.
// ROUND 501: 94.12 -> 95.46%, and the body now has retail's exact size: 2784 bytes / 696 insns
// (the park above was 2780 / 695 and so could never link). Three findings, the first is the lever:
// (a) THE MISSING PREHEADER COPY IS THE TIMER'S STRENGTH-REDUCTION GIV. Dropping the pointer locals
//     and writing the two timer reads as subscripts - `g_BattleSlotCountdownTimers[slot]` and
//     `g_BattleSlotCountdownTimers[slot - 0xB]` - makes loop.c walk both (t4 = base+2*slot,
//     t7 = t4-0x16), and a giv whose init is the address pseudo is copied, so retail's
//     `lui v0,%hi` / `addiu v0,v0,%lo` / `move t4,v0` appears verbatim. 94.12 -> 94.96.
// (b) That is also what makes retail's EIGHTH loop IV affordable: with the two pointer locals gone,
//     an explicit `s32 flagsOff;` + `flagsOff += 8` in the for-clause and `g_BattleSlotFlags[flagsOff]`
//     now gives retail's `addiu t5,t5,8` in the bnez delay slot AND restores retail's frame/save set
//     (`sw s2,40(sp)`), i.e. the 0xC constant gets $s2. 94.96 -> 95.46. The round-488 measurement that
//     ruled this out (93.85 / 2792 / 698, $s3 saved, frame 0x38) was against the POINTER-LOCAL body,
//     where the 8-IV set really was unaffordable - do not re-use that number.
// (c) Tried dead this round: for-clause order `actorOff += 0x1C, slot++, flagsOff += 8` = 95.42 (and it
//     loses the +28 from the loop bottom entirely); `slot++, flagsOff += 8, actorOff += 0x1C` = 95.46
//     with the same 136 lines, but puts actorOff's +28 in the bnez delay slot where retail has flags'
//     +8. The panel quad's 0x14 still stays hoisted in $t9 where retail re-materialises `li a1,0x14`
//     per iteration: equal instruction count, leave it.
// WHAT IS LEFT (136 differing lines, all register naming and preheader statement order):
// (1) the three constants rotate among the saved registers - retail 0x1A->$s0, 0x1E->$s1, 0xC->$s2,
//     this body 0x1A->$s1, 0x1E->$s2, 0xC->$s0. The `li` EMISSION order already is retail's
//     (0x1A, 0x1E, 0xC), so only the hand-out differs.
// (2) the four caller-saved loop values rotate among $t5-$t8: retail actorOff=$t6, flagsOff=$t5,
//     magic=$t8, pLimit=$t7; this body actorOff=$t8, flagsOff=$t6, magic=$t7, pLimit=$t5.
// (3) the actorOff/flagsOff zero-inits sit at the TOP of the preheader; retail emits them at its END
//     (`move t6,zero` after `addiu t7,t4,-22`, `move t5,zero` after the display-state load).
// (4) arm B's clut store folds the +6 into the displacement (`sh a0,0x6E6(v0)` off `gfx+0x34*prim`)
//     where retail adds it to the index (`addiu v1,v1,0x6` ... `sh a0,0x5AE(v1)`) - same size.
// Next lever for (1)/(2): they are allocator hand-outs, so read `cc1 -da -dl -dg` on
// build/src/battle/main/misc2.c.i (the `regs to allocate` list and the priorities) rather than
// trying more spellings; nothing in the source shape moved them in six measured variants.
// Permuter run (3 min, -j 2) from this body: RESULT PERMUTER_BETTER base=2483 best=2318, NOT
// PORTED - the winning candidate changes the signature to `unsigned short func_80075938(void)` and
// hoists `u8 *new_var = &((u8 *)g_BattleGraphicsWork)[0xA248]` for one of the two v2/v3 stores, i.e.
// it is wrong code that happens to rearrange three cosmetic sites. Do not re-run it without a
// different residual.
// 95.46% at 2784 bytes / 696 insns = retail's exact size (was 94.12% / 2780 / 695, one short). Structure closed; residual is register naming only - see the note above.
// ROUND 522: re-measured 95.47 percent at 2784 bytes / 696 insns (retail's exact size), 134
// differing lines - was 136 / 95.46 with the old for-init order.
// (1) NEW LEVER, the for-CLAUSE INIT order is a real knob for the caller-saved IV hand-out:
//     `for (slot = 0, flagsOff = 0, actorOff = 0; ...)` (flagsOff before actorOff) moves
//     actorOff from $t8 to retail's $t6, 136 -> 134 differing lines. 95.46 -> 95.47. Closed.
// (2) The INCREMENT order then decides which +N lands in the bnez delay slot, and only one of
//     the two spellings keeps retail's content there: `slot++, actorOff += 0x1C, flagsOff += 8`
//     puts flagsOff's +8 in the slot (retail) and actorOff's +28 before slot++
//     - `slot++, flagsOff += 8, actorOff += 0x1C` measures the same 134 / 95.47 but swaps the
//     two increments, so keep the first order.
// (3) WHY the rest cannot move: -da -dl -dg (cc1 2.6.0, -O2 -G8) report 16 allocnos for this
//     function and every contested pseudo is a PRIORITY TIE at quotient 0 (integer
//     floor_log2(refs)*refs/live): actorOff 7 refs / 521 insns, flagsOff 7 / 520, magic
//     (0x68DB8BAD) 7 / 519, and the three constants likewise 2 refs over the whole loop. The
//     hand-out among a tied group therefore follows the allocno order, and the measured order
//     among the four caller-saved loop values is the REVERSE of their birth order (v0: born
//     actorOff, flagsOff, magic, pLimit -> handed 24, 14, 15, 13 i.e. pLimit first). Retail's
//     map (flagsOff $t5, actorOff $t6, pLimit $t7, magic $t8) needs flagsOff born LAST, i.e.
//     after the magic pseudo that the loop body creates, which no spelling of a for-init can do.
// (4) Measured dead this round: the declaration order of slot/actorOff/flagsOff (byte-identical,
//     134 lines, same as every other order - do not re-try); dropping the explicit flagsOff IV
//     for `g_BattleSlotFlags[slot * 8]` and letting loop.c make the giv (693 insns / 2772 bytes
//     / 94.96 - THREE short, the IV is required, this re-confirms round 501(b) from the other
//     side).
// (5) What is left, all allocno-order or reorg: the 0x1A / 0x1E / 0xC constants rotate the same
//     way (ours $s1 / $s2 / $s0, retail $s0 / $s1 / $s2, and the `li` emission order is already
//     retail's, so the birth order is right and only the tie order differs); pLimit and magic
//     are swapped within $t5-$t8 for the same reason; arm B's tail emits the displayState load
//     after the clut store where retail hoists it before the index chain; arm B's clut folds the
//     +6 into the displacement. Judge future attempts by the differing-line count, not the fuzzy
//     percentage (95.46 vs 95.47 here is one register).
// ROUND 583: un-parked, re-measured 95.47 percent at 2784 bytes / 696 insns (retail's exact
// size), 134 differing lines - the same body and the same number as round 522. Park stays closed;
// three measurements added, all against THIS body:
// (6) THE HAND-OUT DIRECTION of the tie group is the wall, and it is visible in two data points:
//     ours gives the group's FIRST-born allocno $t8 (this body: for-init order slot, flagsOff,
//     actorOff -> flagsOff $t8, actorOff $t6; round 522's order slot, actorOff, flagsOff ->
//     actorOff $t8), so an init permutation only decides WHICH pseudo takes $t8. Retail gives the
//     LAST-born the LOWEST register (flagsOff $t5, actorOff $t6, pLimit $t7, magic $t8), i.e. the
//     opposite scan direction; actorOff is the only member whose register is the same in both, which
//     is why every permutation tried in rounds 488/501/522/583 lands at 134-136 lines and never
//     below. Same story for the constants, where ours starts the walk one register high
//     (0x1A $s1, 0x1E $s2, 0xC $s0) and retail starts at $s0.
// (7) Presets re-screened on this body with try_flags.sh: gcc-2.7.2 94.44, gcc-2.7.2-cdk 84.65
//     (round 488's 85.51 was a different body), so XenoLibrary / 2.6.0 is confirmed again.
// (8) The other increment order, `actorOff += 0x1C, slot++, flagsOff += 8` (same last-increment
//     slot), measures the same 134 differing lines but 95.42 instead of 95.47 - keep
//     `slot++, actorOff += 0x1C, flagsOff += 8`, which is what the body below has.
// (9) The first arm's one schedule difference is sched2, not statement order: retail stores
//     width[slot] before loading g_BattlePrimStartIndex and builds the poly index below the
//     mult/mfhi chain, ours hoists the prim-index load into the mult's hole. The source already
//     has the store before the first prim store.
// ROUND 660 (redo lane): re-measured 95.47 percent / 2784 bytes / 696 insns (retail's exact size), 134
// differing lines - unchanged, park stays closed. Three measurements against this body:
// (a) DEAD, and it settles round 601(c): taking flagsOff out of the for-init clause
//     (`flagsOff = 0;` as a statement after `g_BattleDisplayState->unk82 = 0;`) is byte-identical
//     except that sched1 then emits `move t8,zero` at preheader position 0, BEFORE `move t1,zero`:
//     95.46 / 696 / 134 lines. So the position of a source IV's init inside the preheader is the
//     SCHEDULER's choice, not the source statement's - which is why retail's `move t6,zero` /
//     `move t5,zero` sit at positions 13 and 17 (interleaved with loop.c hoists and the source
//     load) and no init spelling reaches them.
// (b) PERMUTER (4 min, -j2) from this body: base=2478 best=2405, NOT PORTED. The winner is
//     `s32 primSlotB; ... primSlotB = 6;` between arm B's y3 store and its u0 store, used as the
//     v2 store's index: 95.58 percent and 129 differing lines, but 697 insns / 2788 bytes, i.e. the
//     materialised `li 6` costs the instruction retail folds into the displacement, so it can never
//     link. A bare `do { } while (0)` at the same spot (the barrier alone) is 94.22 / 697 / 177.
// (c) Nothing above moves the four caller-saved IVs or the three saved constants; rounds 522/583/
//     601 already established the hand-out is the reverse of the preheader def order and unreachable.
// ROUND 680 (redo lane): un-parked and re-measured 95.47 percent / 2784 bytes / 696
//     insns (retail's exact size), 134 differing lines - the same body and number as rounds 522/583/601. One
//     spelling measured dead on this body: the round-515 init-CHAIN lever, i.e. the two IV inits lifted out of
//     the for-clause into a statement above it (`actorOff = flagsOff = 0;` then `for (slot = 0; ...)`) = 95.46
//     / 136 lines, so the in-clause order flagsOff, actorOff stays the best. No new best; residual unchanged:
//     the qsort-tie hand-out read in 522(3)/601(c).
// PARKED 96.31% / 2784 bytes / 696 insns (= retail's exact size), 90 differing lines. Only THREE constructs left, all scheduler placement (identical instruction multiset) - see the notes above and the ROUND note below the stub.
// PARKED 96.33% / 2784 bytes / 696 insns (= retail's exact size), 88 differing lines. Only THREE constructs left, all scheduler placement (identical instruction multiset) - see the ROUND 704b2 note below the stub for what was measured.
// ROUND 733 (redo lane): un-parked, re-measured 96.33 percent / 2784 bytes / 696 insns = retail's exact size, 88 differing lines - the same body and number as round 704b2. Three spellings measured dead on THIS body:
// (a) DEAD: the u1/u3 texture sum written byte-first, '((((u8*)gfx)[0xA244] & 0x3F) + width[slot]) * 2', at all four sites, is BYTE-IDENTICAL (96.33 / 88 lines), so the lbu pair's $a0/$v0 mirror is not an operand-order question.
// (b) DEAD: arm B's panel-quad index written 'g_BattlePrimStartIndexVolatile + 6' instead of '6 + ...' at all 17 sites is BYTE-IDENTICAL as well, so the +6-folded-into-the-displacement residual is not an operand-order question either.
// (c) DEAD: hoisting arm A's 'pState = g_BattleDisplayState;' above the clut if/else chain (the obvious way to get retail's ds load in front of the index chain) makes gcc put the load in the beqz delay slot ABOVE the diamond and drops one instruction: 96.62 percent / 2780 bytes / 695 insns - cannot link. Do not retry it without a way to stop the hoist.
// Residual unchanged and now three measured constructs: arm A fills the mult/mfhi hole with the prim-index load (retail stores width[slot] first), arm A's ds-load/clut register mirror, arm B's +6 fold.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc2", func_80075938);
#else
void func_80075938(void) {
    s32 slot;
    s32 actorOff;
    s32 flagsOff;
    s32 width[4];
    BattleWork *pState;
    u16 clut;

    BattleBuildSlotGaugePrims();
    g_BattleDisplayState->unk82 = 0;
    for (slot = 0; slot < 3; slot++) {
        actorOff = slot * 0x1C;
        flagsOff = slot * 8;
        if (g_BattleSlotActorIds[actorOff] != BATTLE_SLOT_CHARACTER_NONE) {
            if (width[slot] < 0) {
                width[slot] = 0;
            }
            if (g_BattleDisplayState->panelMode[slot] == 0) {
                width[slot] = (100 - (g_BattleSlotCountdownTimers[slot] * 100) / g_BattleSlotCountdownTimers[slot - 0xB]) * 5600 / 10000;
                *(volatile s16 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [slot * 2 + g_BattlePrimStartIndexVolatile].x0 =
                    g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot] + slot * 0x60 + 0x2D;
                *(volatile s16 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [slot * 2 + g_BattlePrimStartIndexVolatile].y0 = 0x1A;
                *(volatile s16 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [slot * 2 + g_BattlePrimStartIndexVolatile].x1 =
                    slot * 0x60 + (g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot] + 0x2C) + ((u16)width[slot] + 1);
                *(volatile s16 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [slot * 2 + g_BattlePrimStartIndexVolatile].y1 = 0x1A;
                *(volatile s16 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [slot * 2 + g_BattlePrimStartIndexVolatile].x2 =
                    g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot] + slot * 0x60 + 0x2D;
                *(volatile s16 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [slot * 2 + g_BattlePrimStartIndexVolatile].y2 = 0x1E;
                *(volatile s16 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [slot * 2 + g_BattlePrimStartIndexVolatile].x3 =
                    slot * 0x60 + (g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot] + 0x2C) + ((u16)width[slot] + 1);
                *(volatile s16 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [slot * 2 + g_BattlePrimStartIndexVolatile].y3 = 0x1E;
                *(volatile u8 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [slot * 2 + g_BattlePrimStartIndexVolatile].u0 =
                    (((u8 *)g_BattleGraphicsWork)[0xA244] & 0x3F) * 2;
                *(volatile u8 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [slot * 2 + g_BattlePrimStartIndexVolatile].v0 =
                    ((u8 *)g_BattleGraphicsWork)[0xA248];
                *(volatile u8 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [slot * 2 + g_BattlePrimStartIndexVolatile].u1 =
                    (width[slot] + (((u8 *)g_BattleGraphicsWork)[0xA244] & 0x3F)) * 2;
                *(volatile u8 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [slot * 2 + g_BattlePrimStartIndexVolatile].v1 =
                    ((u8 *)g_BattleGraphicsWork)[0xA248];
                *(volatile u8 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [slot * 2 + g_BattlePrimStartIndexVolatile].u2 =
                    (((u8 *)g_BattleGraphicsWork)[0xA244] & 0x3F) * 2;
                *(volatile u8 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [slot * 2 + g_BattlePrimStartIndexVolatile].v2 =
                    ((u8 *)g_BattleGraphicsWork)[0xA248] + 4;
                *(volatile u8 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [slot * 2 + g_BattlePrimStartIndexVolatile].u3 =
                    (width[slot] + (((u8 *)g_BattleGraphicsWork)[0xA244] & 0x3F)) * 2;
                *(volatile u8 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [slot * 2 + g_BattlePrimStartIndexVolatile].v3 =
                    ((u8 *)g_BattleGraphicsWork)[0xA248] + 4;
                if (((D_800CCD6C[slot * 0xB8] | D_800CCD6E[slot * 0xB8]) & 0x8000) != 0) {
                    clut = ((u16 *)(g_BattleGraphicsWork + 0xA2AC))[3];
                } else if ((g_BattleSlotEntries[slot * 0xB8] & 0x1000) != 0) {
                    clut = ((u16 *)(g_BattleGraphicsWork + 0xA2AC))[2];
                } else {
                    clut = ((u16 *)(g_BattleGraphicsWork + 0xA2AC))[0];
                }
                *(volatile u16 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [slot * 2 + g_BattlePrimStartIndexVolatile].clut = clut;
                pState = g_BattleDisplayState;
                pState->panelActive[slot] = 1;
            } else {
                width[slot] = (100 - g_BattleSlotCountdownTimers[slot]) * 5600 / 10000;
                if (g_BattleSlotFlags[flagsOff] != 0 && g_BattleActorCharIds[slot] != 7) {
                    width[slot] = (D_800CCDC4[slot].flags * 100 / D_800CCDC6[slot].flags) * 5600 / 10000;
                }
                *(volatile s16 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [6 + g_BattlePrimStartIndexVolatile].x0 = 0xC;
                *(volatile s16 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [6 + g_BattlePrimStartIndexVolatile].y0 = 0xCE;
                *(volatile s16 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [6 + g_BattlePrimStartIndexVolatile].x1 = 0xC;
                *(volatile s16 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [6 + g_BattlePrimStartIndexVolatile].y1 = 0xCE - width[slot] * 2;
                *(volatile s16 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [6 + g_BattlePrimStartIndexVolatile].x2 = 0x14;
                *(volatile s16 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [6 + g_BattlePrimStartIndexVolatile].y2 = 0xCE;
                *(volatile s16 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [6 + g_BattlePrimStartIndexVolatile].x3 = 0x14;
                *(volatile s16 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [6 + g_BattlePrimStartIndexVolatile].y3 = 0xCE - width[slot] * 2;
                *(volatile u8 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [6 + g_BattlePrimStartIndexVolatile].u0 =
                    (((u8 *)g_BattleGraphicsWork)[0xA244] & 0x3F) * 2;
                *(volatile u8 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [6 + g_BattlePrimStartIndexVolatile].v0 =
                    ((u8 *)g_BattleGraphicsWork)[0xA248];
                *(volatile u8 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [6 + g_BattlePrimStartIndexVolatile].u1 =
                    (width[slot] + (((u8 *)g_BattleGraphicsWork)[0xA244] & 0x3F)) * 2;
                *(volatile u8 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [6 + g_BattlePrimStartIndexVolatile].v1 =
                    ((u8 *)g_BattleGraphicsWork)[0xA248];
                *(volatile u8 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [6 + g_BattlePrimStartIndexVolatile].u2 =
                    (((u8 *)g_BattleGraphicsWork)[0xA244] & 0x3F) * 2;
                *(volatile u8 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [6 + g_BattlePrimStartIndexVolatile].v2 =
                    ((u8 *)g_BattleGraphicsWork)[0xA248] + 4;
                *(volatile u8 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [6 + g_BattlePrimStartIndexVolatile].u3 =
                    (width[slot] + (((u8 *)g_BattleGraphicsWork)[0xA244] & 0x3F)) * 2;
                *(volatile u8 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [6 + g_BattlePrimStartIndexVolatile].v3 =
                    ((u8 *)g_BattleGraphicsWork)[0xA248] + 4;
                pState = g_BattleDisplayState;
                *(volatile u16 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [6 + g_BattlePrimStartIndexVolatile].clut =
                    ((u16 *)(g_BattleGraphicsWork + 0xA2AC))[1];
                if (pState->primListsPending != 0) {
                    pState->unk82 = 1;
                }
            }
        } else {
            g_BattleDisplayState->panelActive[slot] = 0;
        }
    }
}
#endif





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

/*
97.94% at retail's exact 728 bytes (the body compiles to 724 - ONE instruction short).
What it took, in order: (1) `extern s32 g_BattlePrimStartIndexTable[]
__asm__("g_BattlePrimStartIndex");` plus `pCtx = g_BattlePrimStartIndexTable;` is
what makes cc1 2.6.0 hold that address in $s0 across both func_80025FA8 calls
(retail: `lui s0,%hi` / `addiu s0,%lo`, then `lw a3,0(s0)` twice). A scalar extern,
a pointer local, `&g_...` through mem_addr and a `*(s32 *)` cast all rematerialise
`lui/lw` per call site (95.90 for the whole body). The array type has to be a
SEPARATE declaration with that asm label: retyping the shared scalar breaks the
other functions in this file. This bought 95.90 -> 97.94; add the declaration back
before un-parking.
Residual is exactly two coupled reorg decisions, and both are the lever
[g-rotated-entry-j-to-bottom-test]: retail evaluates the loop condition in the
PREHEADER and `j`s straight to the SINGLE bottom test, so `lbu v0,0x77(state)` /
`j .L80076908` / `sll v0,v0,1` (count*2 in the j delay slot) is the preheader's own
evaluation, and the bottom test body is `lbu / addiu s0,s0,2 / sll v0,v0,1 / slt /
bnez` with `ori a1,0x1` (SetSemiTrans' flag, re-materialised per iteration) in the
bnez delay slot. Every loop spelling gives the ROTATED form instead - the entry's
own inline branch, ONE count*2 (evaluated at the bottom only, which is the missing
4 bytes), the j init `sll s0,s0,1` parked in the j delay slot, and `li a1,0x1`
HOISTED into the preheader (where retail has `nop`). That lever records the shape as
unreachable from any spelling under gcc 2.6.0, 2.7.2 and 2.7.2-cdk (round 398,
battle/main/misc1 func_800723E0, probed with cc1_probe.sh), so the two residuals are
one blocker, not two:
(a) retail has the j init `sll s0,s0,1` BEFORE the second call (inside the arg
setup, right after the second `lhu v0,0x104(v1)`) and `sll v0,v0,1` (the entry
test's count*2) in the `j` delay slot; this body puts the j init in that delay slot
and shares ONE sll between the entry test and the loop bottom, hence 4 bytes short.
Writing `j = idx * 2;` as its own statement before the call puts the sll where
retail has it but takes $s0 earlier, pushes the state pointer into $t0 and scores
95.63 - retail's placement needs the insn at the END of the argument setup, which
no statement order reaches (no scheduler in this unit's preset).
(b) `li a1,0x1` (SetSemiTrans' flag) is re-materialised in the loop back-edge delay
slot in retail; this body hoists it above the loop (the same 4 bytes), which also
frees $a1 and makes the later sizeSteps counter $a1 instead of retail's $a3.
(b) NOTE the third residual, the 2nd call's arg setup: retail emits `sll a2,a2,0x4`
right after `addu a2,a2,s0` and `addiu a2,a2,14184` two slots later, with `sll
s0,s0,0x1` in the slot this body uses for `addiu a2,a2,14184`. Same insn count,
just interleaved - do not chase it before (a)/(b), which are 4 bytes short.
Also tried and measured: `mem_addr primStart = (mem_addr)&g_BattlePrimStartIndex;`
plus `*(s32 *)primStart` (95.90, identical - it folds), and `off` inlined into the
call (identical 97.94 / 724). Two earlier sessions ran 4-minute permuter runs from
91.53 and from this body; both were worthless under objdiff.
   The do/while(0) unit around the two package calls and the 0x104/0x106 updates
   is load-bearing too (permuter find, worth 2 points).
*/
// Re-measured this round after unpark: 97.94%, 724 bytes / 181 insns against retail's 728 / 182.
// The single missing instruction is retail's SECOND count*2 shift. Retail computes 'j = idx * 2' in
// the 2nd func_80025FA8 argument setup (sll s0,s0,1 before the jal) and then emits count*2 twice:
// once in the 'j .L80076908' delay slot at loop entry and once at the loop bottom (sll v0,v0,1
// before slt). This body emits the j init in the 'j' delay slot and the entry jumps INTO the
// bottom's sll, so the two count*2 computations CSE into one: 4 bytes short, and the second
// residual (retail's li a1,1 in the loop-back delay slot vs this body's hoisted copy) is the
// same 4 bytes. Recorded unreachable from any spelling under gcc 2.6.0 / 2.7.2 / 2.7.2-cdk
// (round 398 probe).
// 97.94%, 724 bytes / 181 insns against retail 728 / 182 (re-measured this round after unpark; unchanged).
// The single missing instruction is retail's SECOND count*2 shift, one blocker not two:
// retail computes j = idx*2 inside the 2nd func_80025FA8 argument setup (sll s0,s0,1 mid
// arg stores, at idx's death point) and then emits count*2 twice - once in the 'j .L80076908'
// delay slot at loop entry and once at the loop bottom (sll v0,v0,1 before slt). This body
// emits the j init in the 'j' delay slot and the entry jumps INTO the bottom's sll, so the
// two count*2 computations CSE into one; retail's li a1,1 in the loop-back delay slot vs
// this body's copy in the preheader is the same 4 bytes.
// Tried this round, all identical 97.94 / 724: explicit if(j<count*2){do{...}while(...)}
// preheader (gcc 2.6.0 collapses it back to the for form). Prior rounds, do not repeat:
// j = idx*2 as its own statement before the call (95.63, takes s0 early and pushes the state
// pointer into t0), mem_addr + *(s32 *) primStart (95.90), off inlined into the call (identical),
// and two 4-minute permuter runs (worthless). Lever [g-rotated-entry-j-to-bottom-test] records
// the rotated shape as unreachable from any spelling under gcc 2.6.0 / 2.7.2 / 2.7.2-cdk
// (round 398 cc1_probe.sh).
// 97.94%, 724 bytes / 181 insns against retail 728 / 182 (re-measured this lane, unpark + diff).
// One missing instruction, one blocker: retail emits count*2 TWICE - in the 'j .L80076908' delay slot
// (entry test) and again at the loop bottom before slt - while this body routes the entry 'j' INTO the
// bottom's 'sll', so the two shifts share one block and CSE into one. Coupled to it: retail computes
// 'j = idx * 2' inside the 2nd func_80025FA8 argument setup (sll s0,s0,1 between sll a2,a2,4 and
// addiu a2,a2,14184) and its 'li a1,1' (SetSemiTrans flag) sits in the loop-back bnez delay slot, where
// this body has it in the preheader and a 'nop' in that slot (same 4 bytes; also moves sizeSteps to a1
// instead of retail's a3). Lever [g-rotated-entry-j-to-bottom-test]: probed unreachable from any spelling
// under gcc 2.6.0 / 2.7.2 / 2.7.2-cdk (round 398, cc1_probe.sh). Prior rounds, do not repeat: j = idx*2
// as its own statement before the call (95.63, takes s0 early, pushes the state pointer into t0),
// mem_addr + *(s32 *)primStart (95.90), off inlined into the call (identical 97.94), do/while(0) unit
// around the two package calls + the 0x104/0x106 updates (load-bearing, permuter find, +2 pts),
// explicit if(j<count*2){do..}while preheader (byte-identical), two 4-minute permuter runs (worthless).
// The array-typed extern for g_BattlePrimStartIndex must stay a SEPARATE declaration with that asm label;
// retyping the shared scalar breaks the other functions in this file.
// Round 641 re-measured: 97.94%, 724 bytes vs retail 728 (181 vs 182 insns) - one instruction short, so it cannot link as-is; the residual is retail's 'li a1,1' in the loop-back bnez delay slot plus 'sll s0,s0,1' hoisted before the call, i.e. the rotated-entry shape above. Park unchanged.\n
// Round 662 re-measured (unpark + diff): 97.94%, 724 bytes / 181 insns against retail 728 / 182. The single
// missing instruction is retail's SECOND count*2 shift: retail's entry test computes 'lbu count' then
// 'sll v0,v0,1' in the 'j' delay slot and jumps to the shared 'slt' (target +0x1f8), while this body's
// entry jumps to the shared 'sll' (target +0x1f0) and reuses it, so the two count*2 shifts CSE into one.
// Same 4 bytes: retail re-materialises SetSemiTrans' 'li a1,1' in the loop-back bnez slot where this body
// hoists it to the body top (and the sizeSteps counter is then a1 instead of retail's a3).
// Tried THIS round, each scored: idx reused as the loop variable ('idx *= 2;' + 'for (; idx < ...; idx += 2)')
// 96.70 / 724 (also moves the 2nd call's 'lw a3,0(s0)' one slot), 'while (j < ...) { ...; j += 2; }' identical
// 97.94 / 724, an empty 'do { } while (0);' between 'off2 = ...' and the SetSemiTrans call inside the body
// (aimed at loop.c's hoist of the constant argument) byte-identical 97.94 / 724, preset screens
// try_flags.sh gcc-2.7.2 94.92 and gcc-2.7.2-cdk 90.64 (so the unit's 2.6.0 is right and a preset switch
// cannot buy this). Lever [g-rotated-entry-j-to-bottom-test] stands: retail's shape is a duplicated exit-test
// evaluation cross-jumped onto ONE comparison, which no source spelling reaches in 2.6.0 / 2.7.2 / cdk.
// Round 681: 98.54%, 728 bytes = retail's EXACT size, 182 insns (16 differing lines, down from 29).
// THE POPULATED-ENTRY WALL IS BEATABLE, and this body beats it: levers [g-rotated-entry-j-to-bottom-test]
// records retail's rotated entry (preheader eval + 'j' straight to the single bottom 'slt', count*2 in the
// j delay slot) as unreachable from any spelling - it is reachable. What did it: hoist the loop-index init
// out of the 'for' header to its own statement BEFORE the second func_80025FA8 call, i.e.
// 'k = state->scaledPanelPackageCount; off = k * 0x50 + 0x3768; j = k * 2;' then the call, then
// 'for (; j < state->scaledPanelPackageCount * 2; j += 2)'. The multiply is then emitted before the jal and
// the filler puts it inside the argument setup exactly where retail has 'sll s0,s0,1' (182 insns, 728 bytes);
// with 'for (j = idx * 2; ...)' the init sinks into the preheader after the call and the entry test's
// count*2 CSEs with the bottom one (181 insns, 724 bytes - the old 97.94 park).
// Two edits from the permuter carried the rest of the way (base 655 -> 325 -> 255):
//   (1) 'k = func_80025FA8(...); state->scaledPanelPackageCount += k;' instead of '+=' on the call (96.04),
//   (2) 'unsigned short off' instead of 's32 off' for the idx*0x50+0x3768 package offset (98.18), then
//       reusing that one temp for the count read instead of a separate 'idx' (98.54). off only ever holds
//       idx*0x50+0x3768 <= 0x8718, so the u16 is value-preserving here, not a wrapper.
// Remaining residual, two groups, both pure register choice at retail's exact size (so this body LINKS but
// is not instruction-identical): (a) the count temp sits in $t0 here where retail coalesces it into the
// loop index's callee-saved $s0 ('lbu s0,119(v1)' then in-place 'sll s0,s0,1'; here 'lbu t0,119(v1)' +
// 'sll s0,t0,1'), which also makes the later sizeSteps counter $t0 instead of retail's $a3;
// (b) the 2nd call's context arg 'lw a3,0(s0)' is emitted after the state-pointer 'lui/lw' instead of
// before it (2 instructions displaced, no size change).
// Dead on this body: 'j *= 2' in place (181 insns, the multiply sinks to the entry delay slot again),
// 'for (; idx < ...; idx += 2)' reusing the index as the counter (181), a fourth permuter run from this
// body (PERMUTER_NONE base=255 best=255), and every preset switch (2.7.2 94.92, cdk 90.64 vs 2.6.0 98.54).
// Prior rounds, still dead: 'mem_addr + *(s32*)' primStart (95.90), off inlined into the call (97.94),
// 'j = idx*2' before the call WITHOUT the permuter's two edits (95.63 - the same 182-byte shape, 4 wrong
// registers), do/while(0) around the two package calls + the 0x104/0x106 updates (load-bearing, keep it).
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc2", func_80076710);
#else
void func_80076710(s32 slot) {
    u16 v[8];
    s32 i;
    s32 j;
    s32 k;
    unsigned short off;
    s32 off2;
    s32 *pCtx;

    for (i = 0; i < g_BattleDisplayState->moveSteps; i++) {
        *(s32 *)((u8 *)g_BattleDisplayState + 0x64) -= *(s32 *)((u8 *)g_BattleDisplayState + 0x54);
        *(s32 *)((u8 *)g_BattleDisplayState + 0x6C) += *(s32 *)((u8 *)g_BattleDisplayState + 0x5C);
        v[0] = (*(u32 *)((u8 *)g_BattleDisplayState + 0x64) >> 8) + *(u16 *)((u8 *)g_BattleDisplayState + 0x34);
        v[4] = (*(u32 *)((u8 *)g_BattleDisplayState + 0x6C) >> 8) + *(u16 *)((u8 *)g_BattleDisplayState + 0x44);
    }

    g_BattleDisplayState->moveSteps = 0;
    // a statement unit: this block is scheduled as one, which is what keeps retail's
    // ordering of the two package calls and the 0x104/0x106 updates.
    do {
    pCtx = g_BattlePrimStartIndexTable;
    *(u8 *)((u8 *)g_BattleDisplayState + 0x77) = 0;

    *(u8 *)((u8 *)g_BattleDisplayState + 0x77) =
        func_80025FA8(g_BattleSpriteArchive, 0x52, g_BattleGraphicsWork + 0x3768, *pCtx,
                      v[0], v[4], *(u16 *)((u8 *)g_BattleDisplayState + 0x104),
                      *(u16 *)((u8 *)g_BattleDisplayState + 0x104),
                      *(u16 *)((u8 *)g_BattleDisplayState + 0x106));

    k = *(u8 *)((u8 *)g_BattleDisplayState + 0x77);
    off = k * 0x50 + 0x3768;
    j = k * 2;
    k = func_80025FA8(g_BattleSpriteArchive, 0x53, off + (s32)g_BattleGraphicsWork, *pCtx,
                      v[0], v[4], *(u16 *)((u8 *)g_BattleDisplayState + 0x104),
                      *(u16 *)((u8 *)g_BattleDisplayState + 0x104),
                      *(u16 *)((u8 *)g_BattleDisplayState + 0x106));
    *(u8 *)((u8 *)g_BattleDisplayState + 0x77) += k;

    for (; j < *(u8 *)((u8 *)g_BattleDisplayState + 0x77) * 2; j += 2) {
        off2 = (j + g_BattlePrimStartIndex) * 40 + 0x3768;
        SetSemiTrans((u8 *)(off2 + (s32)g_BattleGraphicsWork), 1);
    }

    *(u8 *)((u8 *)g_BattleDisplayState + 0x87) = *(u8 *)&g_BattlePrimStartIndex;

    for (k = 0; k < g_BattleDisplayState->sizeSteps; k++) {
        *(u16 *)((u8 *)g_BattleDisplayState + 0x104) += 0x66;
        *(u16 *)((u8 *)g_BattleDisplayState + 0x106) += 0x80;
    }
    g_BattleDisplayState->sizeSteps = 0;

    if (v[0] <= *(u32 *)((u8 *)g_BattleDisplayState + 0x3C)) {
        *(u8 *)((u8 *)g_BattleDisplayState + slot + 0x90) = 1;
    }
    } while (0);
    if (v[4] >= *(u32 *)((u8 *)g_BattleDisplayState + 0x4C)) {
        *(u8 *)((u8 *)g_BattleDisplayState + slot + 0x90) = 1;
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

