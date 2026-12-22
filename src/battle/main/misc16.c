#include "common.h"
#include "main/game.h"
#include "battle/actor.h"
#include "battle/battle_work.h"
#include "psyq/libgpu.h"

// The sound the battle menu plays when it refuses an input: the branch that found
// nothing to act on. battle/main/misc12 names the same id for the same call.
#define BATTLE_SOUND_MENU_DENIED 0x4F

// The sprite packages BattleDrawSpriteQuad appends to a slot's draw block, one per
// corner of the quad, each drawn with its own code.
#define BATTLE_SPRITE_PACKAGE_COUNT 4

// The POLY_FT4 prims one sprite package holds (BattleSpritePackage.prims): a package's
// index times this is its first prim in the draw block, a package count times this the
// prims those packages filled.
#define BATTLE_SPRITE_PACKAGE_PRIM_COUNT 2

// The tile prims one tile-row builder fills in a slot's draw block: the two quads at
// tilePrims[row][g_BattlePrimStartIndex] and [g_BattlePrimStartIndex + 2].
#define BATTLE_TILE_QUAD_COUNT 2

// Where a tile-row builder takes its texels from: the low byte of the record for the
// row's texture (g_BattleGraphicsWork).tiles[row + 1] (stride 0x18 from 0xA238,
// battle_work.h), texPageX for u and texPageY 4 bytes later for v. Read as bytes, as
// the original does, because the u coordinate is the page byte's low six bits.
#define BATTLE_TILE_SOURCE_BASE 0xA25C
#define BATTLE_TILE_SOURCE_STRIDE 0x18
#define BATTLE_TILE_SOURCE_V 4

// The two tile-prim lists of the battle draw work block (g_BattleGraphicsWork + 0x641C,
// the second one 0xFA0 further on; battle/main/misc2 spells the same pair):
// packageCounts[j] packages of two POLY_FT4 prims each, built from primStart.
#define BATTLE_TILE_PRIM_LIST_BASE 0x641C
#define BATTLE_TILE_PRIM_LIST_STRIDE 0xFA0
#define BATTLE_TILE_PRIM_LIST_COUNT 2

// One actor's block of the per-actor action-row table g_BattleActionRows: 42 rows per
// actor (BattleRow, 0x28 bytes, actor.h), of which this unit reads flags (+0x0) and
// commandPointCost (+0x24) of the four rows at +0x25. The offset stays an integer:
// indexing a BattleRow array makes gcc form the actor term (arg0 * 0x690) before the
// row term and reach both fields off one base register (464 bytes against retail's
// 468, 87.56%), where retail forms the row term first and re-forms the symbol for
// each read.
// The commands a slot can be given, one per status condition BattleTryUseSlotCommand
// gates on it: statusMasks, codes and damage hold one entry each, the menu's cursor
// walks all of them, and a slot's text index maps to the first of its command codes.
extern u8 g_BattleActionRows[];
extern u8 D_800CEF34[];

// One sprite package of the per-slot draw block: the two POLY_FT4
// BattleDrawSpritePackage writes, i.e. the 0x50-byte stride the block's package
// counter advances by.
typedef struct {
    /* 0x00 */ POLY_FT4 prims[BATTLE_SPRITE_PACKAGE_PRIM_COUNT];
} BattleSpritePackage; // Size: 0x50

// One slot's rect record (g_BattleSlotRects[slot]): the coordinates the draw block
// expands from and the size the expand animation grows to (battle/misc16_r2 reads
// the same record through the same array).
typedef struct {
    /* 0x0 */ u16 x;
    /* 0x2 */ u16 y;
    /* 0x4 */ u16 targetW;
    /* 0x6 */ u16 targetH;
    /* 0x8 */ u16 w;
    /* 0xA */ u16 h;
    /* 0xC */ u8 slot;
    /* 0xD */ u8 padD;
} BattleSlotRect; // Size: 0xE

// One of the two tile-prim lists: the row of POLY_FT4 prims a tile-row builder fills.
typedef struct {
    /* 0x000 */ POLY_FT4 prims[BATTLE_TILE_PRIM_LIST_STRIDE / sizeof(POLY_FT4)];
} BattleTilePrimList; // Size: 0xFA0

extern u8 g_BattleCommandGridIds[];
extern u8 *D_800D329C;
extern u8 *g_BattleGraphicsWork;
extern u8 *g_BattleCommandQueue;
extern s32 g_BattlePrimStartIndex;

// The word at g_BattlePrimStartIndex read as a struct member (g_BattleCurOT + 0x30), so
// that cc1 re-reads it after a store through a prim pointer.
typedef struct {
    s32 index;
} BattlePrimCursor;
#define BATTLE_PRIM_CURSOR (((BattlePrimCursor *)&g_BattlePrimStartIndex)->index)
extern BattleWork *g_BattleDisplayState;
extern BattleSlotGraphics *g_BattleSlotGraphics[];
extern BattleSlotRect *g_BattleSlotRects[];
extern u16 g_SystemPalette1;
extern u16 g_SystemPalette2;
extern u8 D_800CCD38[];
extern u8 D_800CCD3A[];
extern u8 g_BattleCommandCellPanelSprites;
extern u8 D_800D2F7D;
extern u8 D_800D2F7E;
extern u8 D_800D2F7F;
extern u8 D_800D2F80;
extern u8 D_800D2F81;
extern u8 D_800D2F82;
extern u8 D_800D2F83;

extern void BattleUpdateFrame(void);
extern void HeapFree(void *pMem);
extern void func_8008FC1C(s32, s32, s32, s32, u8);
extern s32 BattleDrawSpritePackage(s32, u8 *, s16, s16);
extern void BattleSetPolyFT4RectH13(POLY_FT4 *p, s16 x, s16 y, u8 u, u8 v, s16 dx);
extern void BattleLoadImageAndSync(RECT *pRect, u_long *pData);
extern void *BattleAllocTextBuffer(s32);
extern void bzero(void *p, s32 n);
extern u8 *GetStringEntry(u8 *, s32);
extern s32 SystemRenderStringEntry(u8 *, void *, s32, s32);
extern u8 g_BattleCommandGridAltIds[];
extern void *BattleAllocHeapBlock(s32, s32);
extern void BattleInitSlotPrims(s32);
extern void func_8008F6E4(s32, u16, u16, u16, u16);
extern void BattleDrawSpriteQuad(u8, s32, s32, s32, u16);
extern void BattleBuildTileRow0Prims(u8, s32, s32, u16);
extern void BattleBuildTileRow1Prims(u8, s32, s32, u16, s32);
extern void BattleBuildTileRow2Prims(u8, s32, s32, u16);
// The fifth argument of BattleBuildTileRow3Prims arrives as an aggregate, not a bare
// u16: gcc 2.6.0 loads a narrow stack parameter into a register in the function
// prologue, while an aggregate parameter stays in the caller's frame, and the
// original reads it with `lhu` at the use (BattleBuildTileRow3Prims's note).
typedef struct {
    /* 0x0 */ u16 height; // the row's height: every y is inset by 8, then advanced by (height - 16) / 2
    /* 0x2 */ u16 unk2;   // unread by this unit
} BattleRowSize; // Size: 0x4
extern void BattleBuildTileRow3Prims(u8, s32, s32, s32, BattleRowSize);
extern void func_80090310(u8, u8);
extern void BattleDrawCommandCellIcons(s32, s32);
extern void BattleDrawMenuEntryString(u8, u8);
extern void *g_BattleSpriteArchive;
extern u8 g_BattleDisplayMode;
extern void BattleSetPrimGrey80BlendModeFromGlobal(POLY_FT4 *);
extern s32 func_800263E4(void *, s32, void *, s32, s16, s16, s32, s32, s32);
extern u16 D_800C324E;
extern u16 D_800C3250;
extern u16 D_800C3252;
extern u16 D_800C323A;
// g_BattleSlotStatusRows and D_800CCDC4 are two bases of the same per-slot table (stride
// 0x170, actor.h's BattleTableEntry): the status mask sits at +0 of the g_BattleSlotStatusRows
// base and the slot's counter at +0 of the D_800CCDC4 base, 0x62 bytes later.
extern BattleTableEntry g_BattleSlotStatusRows[];
extern BattleTableEntry D_800CCDC4[];
extern u8 g_BattleActorCharIds[];
extern s32 BattleMaskHasStatusBit(s32, u8);
extern u8 BattleRunTargetSlotSelection(u16, u8, s32);
extern void BattleClearPrimFlagsThreeSlots(u8);
extern void BattleSetPrimFlagsThreeSlots(u8);
extern void BattlePlaySoundIfEnabled(u8);
extern void BattleSetPolyFT4Rect(POLY_FT4 *, s16, s16, u8, u8, s16, s16);
extern u8 g_BattleSlotTextIndex[];
extern u8 g_BattleMenuEvent;
extern void BattleFreePacketPrimitives(void);
extern void BattleClearFlagC6(void);
extern void BattleFreeSlotBuffers(u8);
extern void BattleDrawCharStatusIfMaskUnset(u8, u8);
extern void BattleStepAnimatedCursorPrim(s32, s32, s32 *, u8 *);
extern void func_800930AC(u8, u8 *, u16 *);
extern void BattleInitPulseTrianglePrims(void);

u8 BattleTryUseSlotCommand(u8 arg0, u8 arg1) {
    u16 statusMasks[BATTLE_SLOT_COMMAND_COUNT];
    u8 flag;
    u8 ret;
    s32 idx;
    u16 trigger;
    u16 cur;
    u16 dmg;

    statusMasks[0] = D_800C324E;
    statusMasks[1] = D_800C3250;
    statusMasks[2] = D_800C3252;
    statusMasks[3] = D_800C323A;
    ret = 0;
    flag = 1;
    idx = (arg1 + BATTLE_ACTION_ROW_FIRST) * sizeof(BattleRow) + arg0 * BATTLE_GEAR_ROW_STRIDE;
    trigger = *(u16 *)(g_BattleActionRows + idx + 0x24); // row's commandPointCost
    cur = D_800CCDC4[arg0].flags;
    dmg = *(u16 *)(g_BattleActionRows + idx); // row's flags
    if (cur >= trigger &&
        (u16)BattleMaskHasStatusBit((u16)g_GameState.conditionRows[g_BattleActorCharIds[arg0]].statusFlags, arg1) != 0 &&
        (g_BattleSlotStatusRows[arg0].flags & statusMasks[arg1]) == 0) {
        BattleClearPrimFlagsThreeSlots(1);
        g_BattleDisplayState->pulseTriangleActive = 1;
        if (BattleRunTargetSlotSelection(dmg, arg0, 0) != 0) {
            D_800CCDC4[arg0].flags -= trigger;
            ret = 1;
        } else {
            g_BattleDisplayState->pulseTriangleActive = 0;
            BattleSetPrimFlagsThreeSlots(arg0);
        }
        flag = 0;
    }
    if (flag != 0) {
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
    }
    return ret;
}
// Runs the slot-command cursor menu: fills each action row's code/damage from the
// slot's status, builds the four status rows, then loops on g_BattleMenuEvent until
// the player confirms or cancels, moving the cursor and starting the chosen command.
// Load-bearing spellings (each measured): `firstRow` is a local so the row biv starts
// at retail's 0x5C8 and the read is based on D_800CEF34 (g_BattleActionRows + 0x24);
// the step call is a plain statement, not a do/while(0), which is what puts `cursor`
// in $s3 and the codes walk in $s2.
u8 BattleRunSlotCommandMenu(u8 arg0) {
    u8 codes[BATTLE_SLOT_COMMAND_COUNT];
    u16 damage[BATTLE_SLOT_COMMAND_COUNT];
    u16 statusMasks[BATTLE_SLOT_COMMAND_COUNT];
    s32 cursorFrame;
    u8 cursorTimer;
    s32 lastCursor;
    s32 firstRow;
    u8 limit;
    u8 state;
    s32 cursor;
    s32 i;

    cursor = 0;
    lastCursor = 0xFF;
    state = 2;
    statusMasks[0] = D_800C324E;
    statusMasks[1] = D_800C3250;
    statusMasks[2] = D_800C3252;
    statusMasks[3] = D_800C323A;
    cursorFrame = 4;
    cursorTimer = 0;
    for (i = 0; i < BATTLE_SLOT_COMMAND_COUNT; i++) {
        codes[i] = 0xFF;
        damage[i] = 0;
    }
    for (i = 0; i < (limit = BATTLE_SLOT_COMMAND_COUNT); i++) {
        if ((u16)BattleMaskHasStatusBit((u16)g_GameState.conditionRows[g_BattleActorCharIds[arg0]].statusFlags, i) != 0 &&
            (g_BattleSlotStatusRows[arg0].flags & statusMasks[i]) == 0) {
            codes[i] = g_BattleSlotTextIndex[arg0 * 0x170] * BATTLE_SLOT_COMMAND_COUNT + i;
            firstRow = BATTLE_ACTION_ROW_FIRST;
            damage[i] = *(u16 *)((u8 *)D_800CEF34 + (firstRow + i) * sizeof(BattleRow) + arg0 * BATTLE_GEAR_ROW_STRIDE);
        }
    }
    g_BattleDisplayState->primListsPending = 0;
    BattleInitSlotGraphics(0, 0x74, 0xA0, 0xAC, 0x38, 0, 1);
    BattleInitSlotGraphics(1, 0x84, 0x4C, 0x9C, 0x50, 0, 1);
    BattleInitSlotGraphics(2, 0x1C, 0xA0, 0x50, 0x18, 0, 1);
    func_800930AC(arg0, codes, damage);
    BattleInitPulseTrianglePrims();
    while (state == 2) {
        if (cursor != lastCursor) {
            BattleDrawCharStatusIfMaskUnset(arg0, cursor);
            lastCursor = cursor;
        }
        BattleStepAnimatedCursorPrim(0x8C, cursor * 0x10 + 0x58, &cursorFrame, &cursorTimer);
        BattleUpdateFrame();
        switch (g_BattleMenuEvent) {
        case 5:
            state = 0;
            break;
        case 4:
            if (BattleTryUseSlotCommand(arg0, cursor) != 0) {
                state = 1;
                g_BattleCommandQueue[0x2E6] = cursor + 0x10;
            }
            break;
        case 1:
            cursor++;
            if (cursor >= limit) {
                cursor = BATTLE_SLOT_COMMAND_COUNT - 1;
            }
            break;
        case 3:
            cursor--;
            if (cursor < 0) {
                cursor = 0;
            }
            break;
        }
    }
    BattleClearPrimFlagsThreeSlots(state);
    BattleFreePacketPrimitives();
    BattleClearFlagC6();
    BattleFreeSlotBuffers(0);
    BattleFreeSlotBuffers(1);
    BattleFreeSlotBuffers(2);
    return state;
}


// Fades the prims BattleAddTwoPrimLists later combines: sets the transparency and
// shading bits on each prim of both tile-prim lists, then subtracts the packet's colour
// shift (0x2E0 of the command queue; battle/misc11 names it colorShift) from its
// r0/g0/b0. packageCounts[j] * 2 prims of a row are walked from primStart.
// Every statement re-derives its address from g_BattleGraphicsWork and the two sums are
// associated differently on purpose (row offset first for the tpage read/write, prim
// base first for the three colour stores): that asymmetry is what gives retail's two
// addu operand orders. A pointer local collapses the body to 400 bytes (51.21%), and
// the uniform `row->prims[i].field` spelling shares one base register across the store
// group for 628 bytes (88.97%).
void BattleFadeTilePrimRow(void) {
    u8 found;
    s32 j;
    s32 i;

    found = 0;
    for (j = 0; j < BATTLE_TILE_PRIM_LIST_COUNT; j++) {
        if (g_BattleDisplayState->packageCounts[j] != 0) {
            for (i = 0; i < g_BattleDisplayState->packageCounts[j] * BATTLE_SPRITE_PACKAGE_PRIM_COUNT; i += BATTLE_SPRITE_PACKAGE_PRIM_COUNT) {
                u8 c;

                SetSemiTrans(&((BattleTilePrimList *)(g_BattleGraphicsWork + BATTLE_TILE_PRIM_LIST_BASE +
                                                     j * BATTLE_TILE_PRIM_LIST_STRIDE))->prims[i + g_BattleDisplayState->primStart], 1);
                SetShadeTex(&((BattleTilePrimList *)(g_BattleGraphicsWork + BATTLE_TILE_PRIM_LIST_BASE +
                                                    j * BATTLE_TILE_PRIM_LIST_STRIDE))->prims[i + g_BattleDisplayState->primStart], 0);
                ((POLY_FT4 *)(j * BATTLE_TILE_PRIM_LIST_STRIDE + (i + g_BattleDisplayState->primStart) * sizeof(POLY_FT4) +
                              g_BattleGraphicsWork + BATTLE_TILE_PRIM_LIST_BASE))->tpage |= 0x20;
                c = ((POLY_FT4 *)(j * BATTLE_TILE_PRIM_LIST_STRIDE + (i + g_BattleDisplayState->primStart) * sizeof(POLY_FT4) +
                                  g_BattleGraphicsWork + BATTLE_TILE_PRIM_LIST_BASE))->r0;
                if (c != 0) {
                    found = 1;
                    ((POLY_FT4 *)(g_BattleGraphicsWork + j * BATTLE_TILE_PRIM_LIST_STRIDE + BATTLE_TILE_PRIM_LIST_BASE +
                                  (i + g_BattleDisplayState->primStart) * sizeof(POLY_FT4)))->r0 = c - (*(u8 *)(g_BattleCommandQueue + 0x2E0) << 4);
                    ((POLY_FT4 *)(g_BattleGraphicsWork + j * BATTLE_TILE_PRIM_LIST_STRIDE + BATTLE_TILE_PRIM_LIST_BASE +
                                  (i + g_BattleDisplayState->primStart) * sizeof(POLY_FT4)))->g0 = c - (*(u8 *)(g_BattleCommandQueue + 0x2E0) << 4);
                    ((POLY_FT4 *)(g_BattleGraphicsWork + j * BATTLE_TILE_PRIM_LIST_STRIDE + BATTLE_TILE_PRIM_LIST_BASE +
                                  (i + g_BattleDisplayState->primStart) * sizeof(POLY_FT4)))->b0 = c - (*(u8 *)(g_BattleCommandQueue + 0x2E0) << 4);
                }
            }
        }
    }
    if (found == 0) {
        g_BattleDisplayState->primListsPending = 0;
    }
}

// One entry of a command's tile list (D_800C2F4C[code]) that this page builder walks:
// the command to resolve, the sprite the package is drawn at, and the grey level its
// prims get. 0xFFFF in cmd ends the list.
typedef struct {
    /* 0x0 */ u16 cmd;   // 0xFFFF ends the list; 0x4000 and above selects one of the slot's 0x2C0 entries
    /* 0x2 */ s16 x;
    /* 0x4 */ s16 y;
    /* 0x6 */ u16 shade; // the level the prims are set to; 0x2000 and above gates it on the slot's command flag
} BattleTileRecord; // Size: 0x8

extern BattleTileRecord *D_800C2F4C[];
extern u8 *D_800C3000[];

// PARKED 95.16% (1692 bytes / 423 insns, retail's size), gcc 2.6.3. Residual is allocation and
// spill-slot order: the listIndex and codes cursors take swapped saved registers and stack slots
// (retail 0x30/0x28, ours the reverse) and the rest follows. Ruled out: typed POLY_FT4 [2][100] list
// view with setRGB0 (12 insns short), declaration order, initialising rowOffset first.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc16", func_8008D598);
#else
s32 func_8008D598(u8 arg0, u8 arg1, u8 arg2) {
    u16 listIndex[2];
    u8 codes[2];
    s32 rowOffset;
    s32 cmd;
    u32 action;
    s32 count;
    s32 level;
    s32 *pPrimStart;
    s32 i;
    s32 r;
    s32 j;
    u8 grey;

    if (arg2 != 0) {
        BattleFadeTilePrimRow();
        return g_BattleDisplayState->primStart;
    }
    for (i = 0; i < 2; i++) {
        listIndex[i] = D_800C3000[arg1][i];
        codes[i] = D_800C3000[arg1][i + 2];
        g_BattleDisplayState->packageCounts[i] = 0;
    }
    rowOffset = arg0 << 6;
    for (i = 0; i < 2; i++) {
        if (listIndex[i] == 0xFF) {
            break;
        }
        for (r = 0; (cmd = D_800C2F4C[codes[i]][r].cmd) != 0xFFFF; r++) {
            if (cmd >= 0x4000) {
                (g_BattleCommandQueue + (cmd & 3))[0x2C0] = (g_BattleCommandQueue + rowOffset)[cmd & 0xFF];
                action = (g_BattleCommandQueue + rowOffset)[cmd & 0xFF];
                if (action == 0xFF) {
                    continue;
                }
            } else {
                action = cmd;
            }
            count = g_BattleDisplayState->packageCounts[listIndex[i]];
            j = count * 2;
            g_BattleDisplayState->packageCounts[listIndex[i]] += BattleDrawSpritePackage(
                action,
                (u8 *)(listIndex[i] * BATTLE_TILE_PRIM_LIST_STRIDE + BATTLE_TILE_PRIM_LIST_BASE + g_BattleGraphicsWork) +
                    count * sizeof(BattleSpritePackage),
                D_800C2F4C[codes[i]][r].x, D_800C2F4C[codes[i]][r].y);
            level = (D_800C2F4C[codes[i]][r].shade & 0xFF) >> 1;
            if (D_800C2F4C[codes[i]][r].shade >= 0x2000) {
                level = 0x10;
                if (((u16 *)(g_BattleCommandQueue + rowOffset + 0x1C))[D_800C2F4C[codes[i]][r].shade & 0xF] == 0) {
                    level = (D_800C2F4C[codes[i]][r].shade & 0xF0) >> 1;
                }
            }
            if (level != 0) {
                if (j < g_BattleDisplayState->packageCounts[listIndex[i]] * 2) {
                    pPrimStart = &g_BattlePrimStartIndex;
                    for (; j < g_BattleDisplayState->packageCounts[listIndex[i]] * 2; j += 2) {
                        SetSemiTrans((POLY_FT4 *)(listIndex[i] * BATTLE_TILE_PRIM_LIST_STRIDE + BATTLE_TILE_PRIM_LIST_BASE +
                                                  g_BattleGraphicsWork + (j + *pPrimStart) * sizeof(POLY_FT4)), 1);
                        SetShadeTex((POLY_FT4 *)(listIndex[i] * BATTLE_TILE_PRIM_LIST_STRIDE + BATTLE_TILE_PRIM_LIST_BASE +
                                                 g_BattleGraphicsWork + (j + *pPrimStart) * sizeof(POLY_FT4)), 0);
                        ((POLY_FT4 *)((j + g_BattlePrimStartIndex) * sizeof(POLY_FT4) +
                                      (listIndex[i] * BATTLE_TILE_PRIM_LIST_STRIDE + BATTLE_TILE_PRIM_LIST_BASE +
                                       g_BattleGraphicsWork)))->r0 = level;
                        ((POLY_FT4 *)((j + g_BattlePrimStartIndex) * sizeof(POLY_FT4) +
                                      (listIndex[i] * BATTLE_TILE_PRIM_LIST_STRIDE + BATTLE_TILE_PRIM_LIST_BASE +
                                       g_BattleGraphicsWork)))->g0 = level;
                        ((POLY_FT4 *)((j + g_BattlePrimStartIndex) * sizeof(POLY_FT4) +
                                      (listIndex[i] * BATTLE_TILE_PRIM_LIST_STRIDE + BATTLE_TILE_PRIM_LIST_BASE +
                                       g_BattleGraphicsWork)))->b0 = level;
                        ((POLY_FT4 *)((j + g_BattlePrimStartIndex) * sizeof(POLY_FT4) +
                                      (listIndex[i] * BATTLE_TILE_PRIM_LIST_STRIDE + BATTLE_TILE_PRIM_LIST_BASE +
                                       g_BattleGraphicsWork)))->tpage |= 0x20;
                    }
                }
            } else {
                if (j < g_BattleDisplayState->packageCounts[listIndex[i]] * 2) {
                    grey = 0x80;
                    for (; j < g_BattleDisplayState->packageCounts[listIndex[i]] * 2; j += 2) {
                        ((POLY_FT4 *)((j + g_BattlePrimStartIndex) * sizeof(POLY_FT4) +
                                      (listIndex[i] * BATTLE_TILE_PRIM_LIST_STRIDE + BATTLE_TILE_PRIM_LIST_BASE +
                                       g_BattleGraphicsWork)))->r0 = grey;
                        ((POLY_FT4 *)((j + g_BattlePrimStartIndex) * sizeof(POLY_FT4) +
                                      (listIndex[i] * BATTLE_TILE_PRIM_LIST_STRIDE + BATTLE_TILE_PRIM_LIST_BASE +
                                       g_BattleGraphicsWork)))->g0 = grey;
                        ((POLY_FT4 *)((j + g_BattlePrimStartIndex) * sizeof(POLY_FT4) +
                                      (listIndex[i] * BATTLE_TILE_PRIM_LIST_STRIDE + BATTLE_TILE_PRIM_LIST_BASE +
                                       g_BattleGraphicsWork)))->b0 = grey;
                    }
                }
            }
        }
    }
    return g_BattlePrimStartIndex;
}
#endif














// The per-slot draw block is a raw POLY_FT4 pool (0x28 stride) that
// BattleDrawSpriteQuad appends 0x50-byte sprite packages to; BattleSlotGraphics
// names the prims inside it, so the two views of the pool base are cast from it.
// The prim view is formed inside the loop on purpose: hoisting it above the four
// package calls gives it a second register to keep alive across them.
void BattleDrawSpriteQuad(u8 arg0, s32 arg1, s32 arg2, s32 arg3, u16 arg4) {
    u8 codes[BATTLE_SPRITE_PACKAGE_COUNT];
    BattleSlotGraphics *p;
    BattleSpritePackage *pPackage;
    POLY_FT4 *pPrims;
    s16 dx;
    s16 dy;
    s32 i;

    p = g_BattleSlotGraphics[arg0];
    if (g_BattleDisplayMode != 0) {
        codes[0] = 0x4A;
        codes[1] = 0x4C;
        codes[2] = 0x4F;
        codes[3] = 0x51;
    } else {
        codes[0] = 0xF0;
        codes[1] = 0xF2;
        codes[2] = 0xF5;
        codes[3] = 0xF7;
    }
    p->packageCount = 0;
    pPackage = (BattleSpritePackage *)p->primBuffer;
    p->packageCount = BattleDrawSpritePackage(codes[0], (u8 *)&pPackage[p->packageCount], (s16)arg1, (s16)arg2) + p->packageCount;
    dy = arg2; // the sum must go through dy: dy + arg4 keeps retail's addu operand order
    dx = arg1 + arg3 - 8;
    p->packageCount = BattleDrawSpritePackage(codes[1], (u8 *)&pPackage[p->packageCount], dx, (s16)dy) + p->packageCount;
    dy = (s16)(dy + arg4 - 8);
    p->packageCount = BattleDrawSpritePackage(codes[2], (u8 *)&pPackage[p->packageCount], (s16)arg1, dy) + p->packageCount;
    p->packageCount = BattleDrawSpritePackage(codes[3], (u8 *)&pPackage[p->packageCount], dx, dy) + p->packageCount;
    for (i = 0; i < BATTLE_SPRITE_PACKAGE_COUNT; i++) {
        pPrims = (POLY_FT4 *)p->primBuffer;
        BattleSetPrimGrey80BlendModeFromGlobal(&pPrims[i * BATTLE_SPRITE_PACKAGE_PRIM_COUNT + g_BattlePrimStartIndex]);
    }
}

// Fills tile row 0's two greyscale quads at the slot's current prim index (the corners of
// both, then the texcoords of both), then sets their blend mode. The row runs from 8 pixels
// above arg2 to 8 below, each quad half of arg3 - 16 wide.
void BattleBuildTileRow0Prims(u8 arg0, s32 arg1, s32 arg2, u16 arg3) {
    BattleSlotGraphics *p;
    s32 x;
    s32 y;
    s32 mid;
    s32 i;

    p = g_BattleSlotGraphics[arg0];
    x = arg1 + 8;
    setXY4(&p->tilePrims[0][BATTLE_PRIM_CURSOR],
           x, y = arg2 + 0xFFF8,
           mid = x + (arg3 - 16) / 2, y,
           x, arg2 + 8,
           mid, arg2 + 8);
    setXY4(&p->tilePrims[0][BATTLE_PRIM_CURSOR + 2],
           mid, y,
           mid + (arg3 - 16) / 2, y,
           mid, arg2 + 8,
           mid + (arg3 - 16) / 2, arg2 + 8);
    setUVWH(&p->tilePrims[0][BATTLE_PRIM_CURSOR], ((g_BattleGraphicsWork[BATTLE_TILE_SOURCE_BASE] & 0x3F) << 1),
            g_BattleGraphicsWork[BATTLE_TILE_SOURCE_BASE + BATTLE_TILE_SOURCE_V], 7, 16);
    setUVWH(&p->tilePrims[0][BATTLE_PRIM_CURSOR + 2], ((g_BattleGraphicsWork[BATTLE_TILE_SOURCE_BASE] & 0x3F) << 1),
            g_BattleGraphicsWork[BATTLE_TILE_SOURCE_BASE + BATTLE_TILE_SOURCE_V], 7, 16);
    for (i = 0; i < BATTLE_TILE_QUAD_COUNT; i++) {
        BattleSetPrimGrey80BlendModeFromGlobal(&p->tilePrims[0][BATTLE_PRIM_CURSOR + i * 2]);
    }
}

// Builds the two greyscale quads of tile row 1, the bottom edge of a box arg4 tall.
void BattleBuildTileRow1Prims(u8 arg0, s32 arg1, s32 arg2, u16 arg3, s32 arg4) {
    BattleSlotGraphics *p;
    s32 left;
    s32 bottom;
    s32 right;
    s32 i;

    p = g_BattleSlotGraphics[arg0];
    left = arg1 + 8;
    setXY4(&p->tilePrims[1][BATTLE_PRIM_CURSOR],
           left, bottom = arg2 + arg4 - 8,
           right = left + (arg3 - 16) / 2, bottom,
           left, arg2 + arg4 + 8,
           right, arg2 + arg4 + 8);
    setXY4(&p->tilePrims[1][BATTLE_PRIM_CURSOR + 2],
           right, bottom,
           right + (arg3 - 16) / 2, bottom,
           right, arg2 + arg4 + 8,
           right + (arg3 - 16) / 2, arg2 + arg4 + 8);
    setUVWH(&p->tilePrims[1][BATTLE_PRIM_CURSOR], ((g_BattleGraphicsWork[BATTLE_TILE_SOURCE_BASE + BATTLE_TILE_SOURCE_STRIDE] & 0x3F) << 1) - 8,
            g_BattleGraphicsWork[BATTLE_TILE_SOURCE_BASE + BATTLE_TILE_SOURCE_STRIDE + BATTLE_TILE_SOURCE_V], 7, 16);
    setUVWH(&p->tilePrims[1][BATTLE_PRIM_CURSOR + 2], ((g_BattleGraphicsWork[BATTLE_TILE_SOURCE_BASE + BATTLE_TILE_SOURCE_STRIDE] & 0x3F) << 1) - 8,
            g_BattleGraphicsWork[BATTLE_TILE_SOURCE_BASE + BATTLE_TILE_SOURCE_STRIDE + BATTLE_TILE_SOURCE_V], 7, 16);
    for (i = 0; i < BATTLE_TILE_QUAD_COUNT; i++) {
        BattleSetPrimGrey80BlendModeFromGlobal(&p->tilePrims[1][BATTLE_PRIM_CURSOR + i * 2]);
    }
}

// Builds the two greyscale quads of tile row 2, the left edge of a box arg3 tall.
void BattleBuildTileRow2Prims(u8 arg0, s32 arg1, s32 arg2, u16 arg3) {
    BattleSlotGraphics *p;
    s32 left;
    s32 top;
    s32 i;

    p = g_BattleSlotGraphics[arg0];
    setXY4(&p->tilePrims[2][BATTLE_PRIM_CURSOR],
           left = arg1 + 0xFFF8, top = arg2 + 8,
           arg1 + 8, top,
           left, top + (arg3 - 16) / 2,
           arg1 + 8, top + (arg3 - 16) / 2);
    setXY4(&p->tilePrims[2][BATTLE_PRIM_CURSOR + 2],
           left, top + (arg3 - 16) / 2,
           arg1 + 8, top + (arg3 - 16) / 2,
           left, top + (arg3 - 16) / 2 + (arg3 - 16) / 2,
           arg1 + 8, top + (arg3 - 16) / 2 + (arg3 - 16) / 2);
    setUVWH(&p->tilePrims[2][BATTLE_PRIM_CURSOR], ((g_BattleGraphicsWork[BATTLE_TILE_SOURCE_BASE + 2 * BATTLE_TILE_SOURCE_STRIDE] & 0x3F) << 1) + 14,
            g_BattleGraphicsWork[BATTLE_TILE_SOURCE_BASE + 2 * BATTLE_TILE_SOURCE_STRIDE + BATTLE_TILE_SOURCE_V], 16, 7);
    setUVWH(&p->tilePrims[2][BATTLE_PRIM_CURSOR + 2], ((g_BattleGraphicsWork[BATTLE_TILE_SOURCE_BASE + 2 * BATTLE_TILE_SOURCE_STRIDE] & 0x3F) << 1) + 14,
            g_BattleGraphicsWork[BATTLE_TILE_SOURCE_BASE + 2 * BATTLE_TILE_SOURCE_STRIDE + BATTLE_TILE_SOURCE_V], 16, 7);
    for (i = 0; i < BATTLE_TILE_QUAD_COUNT; i++) {
        BattleSetPrimGrey80BlendModeFromGlobal(&p->tilePrims[2][BATTLE_PRIM_CURSOR + i * 2]);
    }
}

// Builds the two greyscale quads of tile row 3, the row shifted to the right end of
// arg1..arg1 + arg3 (the box's right edge).
void BattleBuildTileRow3Prims(u8 arg0, s32 arg1, s32 arg2, s32 arg3, BattleRowSize arg4) {
    BattleSlotGraphics *p;
    s32 centre;
    s32 left;
    s32 top;
    s32 half;
    s32 i;

    p = g_BattleSlotGraphics[arg0];
    centre = arg1 + arg3;
    setXY4(&p->tilePrims[3][BATTLE_PRIM_CURSOR],
           left = centre - 8, top = arg2 + 8,
           centre + 8, top,
           left, top + (half = (arg4.height - 16) / 2),
           centre + 8, top + half);
    setXY4(&p->tilePrims[3][BATTLE_PRIM_CURSOR + 2],
           left, top + half,
           centre + 8, top + half,
           left, top + half + half,
           centre + 8, top + half + half);
    setUVWH(&p->tilePrims[3][BATTLE_PRIM_CURSOR], ((g_BattleGraphicsWork[BATTLE_TILE_SOURCE_BASE + 3 * BATTLE_TILE_SOURCE_STRIDE] & 0x3F) << 1) + 14,
            g_BattleGraphicsWork[BATTLE_TILE_SOURCE_BASE + 3 * BATTLE_TILE_SOURCE_STRIDE + BATTLE_TILE_SOURCE_V], 16, 7);
    setUVWH(&p->tilePrims[3][BATTLE_PRIM_CURSOR + 2], ((g_BattleGraphicsWork[BATTLE_TILE_SOURCE_BASE + 3 * BATTLE_TILE_SOURCE_STRIDE] & 0x3F) << 1) + 14,
            g_BattleGraphicsWork[BATTLE_TILE_SOURCE_BASE + 3 * BATTLE_TILE_SOURCE_STRIDE + BATTLE_TILE_SOURCE_V], 16, 7);
    for (i = 0; i < BATTLE_TILE_QUAD_COUNT; i++) {
        BattleSetPrimGrey80BlendModeFromGlobal(&p->tilePrims[3][BATTLE_PRIM_CURSOR + i * 2]);
    }
}

// Fills both greyscale quads' corners at the slot's current prim index, draws the
// slot's four sprite packages and records the prim index they were built at. The
// callees take wider-than-u16 coordinates, so each argument is truncated once here.
/* 68.50% at 540 bytes against retail's 528 (135 instructions against 132), up from
   the previous park's 65.12%. Two measured wins over that body:
   (1) retail forms the quads' right/bottom edges ONCE, early - `addu t0,t0,s5` sits
   in the prologue and `addu t1,t1,s4` just before the third store - so `right` and
   `bottom` are u16 locals assigned from the params first; sums inline in the stores
   cost 65.12 -> 68.42.
   (2) the store address is spelled index-first, `(g_BattlePrimStartIndex + p->prims)`,
   which makes the final `addu` retail's `addu v0,v0,s2` (index term + base) instead of
   `addu v0,s1,v0`; 68.42 -> 68.50. Same spelling as the four BattleBuildTileRow*Prims.
   THE REMAINING GAP, named: retail masks each coordinate IN PLACE on its callee-saved
   copy (`andi s5,s5,0xffff` then `move a3,s5`), interleaved among the eight stores in
   the order w,h,y,x, so it needs six callee-saved registers (s0=y s1=x s2=p s3=index
   s4=h s5=w) and no copy. gcc here moves the whole first call's argument setup to the
   TOP of the function (four masks in x,y,w,h order plus `move a0/a1/a2/a3`), which
   keeps the raw params live, so every narrowed value becomes a second pseudo: seven
   callee-saved registers (s6 for the masked x), one extra save/restore pair, and the
   third extra instruction is the `sh zero,18(sp)` half of the BattleRowSize copy. That
   hoist is the one thing no spelling tried changes.
   Measured and no better: u16 x/y/w/h locals fed from the params (byte-identical);
   s32 right/bottom; all four coordinates left inline in the stores; a 4-minute
   permuter run (2479 iterations) whose best edit wraps the last four stores and the
   five calls in a do/while(0) - +0.18% only, not ported.
   BattleRowSize as a UNION {u32 word; u16 height;} (so the caller can pass one `sw`
   like retail's `sw s4,0x10(sp)`) gives exactly 132 instructions and 528 bytes, but
   with a frame of 64 against retail's 56, because constructing the aggregate
   materialises a temp in the frame - and it drops BattleBuildTileRow3Prims to 99.20%,
   the union being SImode, whose `lhu a0,0x10(sp)` at the use becomes `lw` at entry
   plus `andi`. Only a 4-byte, align-2 parameter keeps that callee at 100.00%, and it
   always costs two `sh` here, so the two shapes are incompatible (the previous park
   note found the same wall from the other side).
   To resume: find why gcc 2.6.0 hoists this first call's register-argument setup to
   the entry block when retail keeps it at the call site; the rest of the diff is that
   hoist and the register assignment it forces.
   ROUND 550 (redo lane): re-measured unchanged at 68.50% (540 bytes / 135 insns against
   retail's 528 / 132). cc1's own .s output proves the hoist is cc1's, not the assembler's:
   the first call's whole a0..a3 setup (`move $4,$18` / `andi $21,$11,0xffff` /
   `move $5,$21` ...) is emitted BEFORE the eight stores. That placement is also why no
   spelling coalesces the extend in place - an in-place `andi s1,s1,0xffff` at the entry
   block would destroy the raw value the stores still need, so the extended value must
   take a second register (s6) and cost the eighth save. Retail's four extends sit at
   0x1F750 / 0x1F7B0 / 0x1F7D0 / 0x1F810, i.e. at each value's LAST RAW USE, which is what
   in-place coalescing looks like: retail's cc1 left the setup at the call site. The
   hoist, not the allocator, is the whole residual.
   MEASURED WORSE (do not redo): params used directly - no u16 locals at all, the eight
   stores and all five calls on arg1..arg4 with the sums inline (`arg1 + arg3`,
   `arg2 + arg4`): 65.23% at 544 bytes / 136 insns. CSE still collapses each sum to one
   `addu`, so the shape only loses the early `right`/`bottom` placement.
   PRESET SCREEN (first for this function): 2.7.2 68.50, 2.7.2-cdk 66.19, 2.6.0 68.50 -
   no compiler win, the unit's 2.6.0 is right for this stub too.
   ROUND 596 (redo lane, re-measured after un-parking): unchanged 68.50% / 540 bytes /
   135 instructions against retail's 528 / 132. Two axes closed, both BYTE-IDENTICAL to
   the body below, so do not retry them: u16 locals versus the raw parameters (gcc cse
   folds them into one value; round 550's 65.23% came from the SUMS being inline, not
   from the locals), and an empty `do { } while (0);` between the store group and the
   five calls (the whole body is one basic block and the residual is a register
   quantity, not statement order).
   WHERE THE EXTRA REGISTER IS (corrects the note above): cc1 emits each extension as a
   NEW pseudo off the raw parameter copy - `andi $22,$8` (s6 off x's t0), `andi $21,$9`
   (s5 off y's t1), `andi $16,$20` (s0 off h's s4) - and only w coalesces in place
   (`andi $19,$19`). So the eighth save is h's: raw h lives in s4 to its last use and
   the extended h takes s0 (plus s6 for x). Retail has ONE register per coordinate
   because its extension is in place on the local (`andi s1,s1,0xffff` after the last
   raw store), i.e. retail's local_alloc combined the dying input with the new output
   and 2.6.0 here does not. No spelling tried moves that decision; a permuter run
   (round 550, 2479 iterations) found only +0.18%.
   The 3 extra instructions are exactly that save/restore pair plus the second
   `sh zero,18(sp)` half of the BattleRowSize copy (retail passes the aggregate's whole
   word with one `sw`; the union spelling that does it reads 132/528 but costs 8 frame
   bytes and drops the matched BattleBuildTileRow3Prims to 99.20%, so it is not
   available while that callee stays as it is).
   ROUND 6xx (redo lane, four more scored runs, no new best; best 68.50):
   The parameter TYPES are not the residual and not even observable: the same body
   with `s32` parameters is BYTE-IDENTICAL to the u16 one (68.50, 540/135), and the
   fifth parameter is loaded with `lw` in both, so the load width says nothing about
   the declared type (a u16 stack parameter loads with `lw` here and with `lhu` in a
   one-call snippet). Do not spend another run on the signature.
   MEASURED WORSE (respect the note above; these are the numbers): `s32` parameters
   with the eight stores and five calls on the raw parameters and only right/bottom
   as locals - 61.67%, 548 bytes, 137 instructions, NINE callee-saved registers,
   because all five parameters then stay live from entry to the first call;
   u16 x/y/w/h locals with right/bottom as s32 from the raw parameters - 65.23%,
   544/136, which is exactly round 550's inline-sums number, so the sums are NOT the
   thing that promotes the coordinates.
   PROBE, and the reason this is a wall: cc1_probe.sh with the same shape (four u16
   parameters, a u16 sum, eight volatile-indexed `sh` stores, ONE call taking all
   four) reproduces the hoist exactly - `andi s19,s8,0xffff` / `move a1,s19` at the
   top, six saves - with no sums, no volatile reload and one call. So gcc 2.6.0
   creates the HImode-to-SImode argument conversion in the entry block for ANY body
   of this shape, and retail's late, in-place masks cannot be written as implicit
   narrow values at all. The only spelling left that would place a mask late is an
   explicit SImode mask expression at the call sites (`arg1 & 0xffff`, CSEd to one
   per coordinate) - which is not source a programmer wrote - or another compiler,
   and the preset screen above already closed that.
   Verdict: leave it a stub. 68.50% / 540 bytes / 135 instructions is the shape.
*/

/* ROUND 6xx (redo lane, 4 scored runs): the typed flag write
   `g_BattleDisplayState->primFlags[index]` (battle_work.h, +0xB0) instead of a
   `((u8 *)g_BattleDisplayState)[index + 0xB0]` cast is a NEW BEST: 70.89% / 536 bytes /
   134 instructions (was 68.50 / 540 / 135). It saves the second base add: retail's
   final flag store and the one at entry share the `addu v0,v0,s3` base.
   MEASURED IDENTICAL (do not redo): `right = arg1 + arg3; bottom = arg2 + arg4;` from
   the raw parameters instead of from the u16 locals - byte-for-byte the same object
   (70.89 / 536 / 134), gcc CSEs the parameter copy into the local.
   THE TWO RESIDUALS LEFT, both structural:
   1. three of the four u16 extensions land in FRESH callee-saved registers (`andi
      s6,t0,0xffff` / `andi s5,t1,0xffff` / `andi s0,s4,0xffff` + `move aX,sX`), where
      retail masks IN PLACE (`andi s1,s1` / `andi s0,s0` / `andi s4,s4`, then a plain
      `addu a1,s1`). Ours needs an eighth callee-saved slot (raw h stays in s4, masked
      h takes s0), i.e. the extra save/restore pair. Only w coalesces, because its raw
      value dies at the right-edge add before the mask.
   2. `BattleBuildTileRow3Prims(index, x, y, w, (BattleRowSize){h, 0})` is two `sh`
      stores (16(sp) and 18(sp)); retail stores the whole word with ONE `sw s4,0x10(sp)`.
      A 4-byte BLKmode aggregate cannot be built in a register, so the single `sw` needs
      the callee's 5th parameter to be a plain narrow/word type - and that declaration
      lives on the matched BattleBuildTileRow3Prims in this file, whose body then reads
      99.20% (previous lane's union experiment). So this stub cannot close while that
      callee keeps its BattleRowSize parameter: report it rather than re-trying shapes.
   Verdict: park at 70.89%. */
// ROUND 6xx (redo lane 2, 2 scored runs): un-parked and re-measured, unchanged at
//    70.89% / 536 bytes / 134 instructions against retail 528 / 132.
//    NEW DATUM - the parameter types are pinned by the matched CALLER, not by this body:
//    the retail BattleInitSlotGraphics masks before the jal (andi a1,$s4,0xFFFF and
//    andi a2,$s6,0xFFFF at 1FF1C/1FF20), so the four coordinates really are narrow u16
//    parameter declarations, and the s32-parameter axis is closed by evidence rather
//    than by a score (an s32 prototype also conflicts with the caller patch of this
//    declaration). Round 6xx note above is right that the body itself cannot show it.
//    RESIDUAL, unchanged and named: (a) 2 instructions for the eighth callee-saved slot
//    holding the zero-extended x (sw $s6,48(sp) / lw $s6), because cc1 own .s puts
//    andi $22,$8,0xffff / move $5,$22 in the ENTRY block together with the dead hoisted
//    argument setup of the first call, so the extended value lives across the raw one and
//    cannot coalesce in place the way retail andi $s1,$s1 does; (b) sh h,16(sp) plus
//    sh zero,18(sp) for the BattleRowSize aggregate where retail has one sw, because a
//    4-byte BLKmode aggregate cannot be built in a register and the SImode spelling that
//    can (union) costs the frame 8 bytes and drops the matched BattleBuildTileRow3Prims
//    to 99.20%. Verdict: park at 70.89%; no new lever measured.
// ROUND 6xx (redo lane 3, 3 scored runs, no new best; best 70.89 / 536 / 134):
//    RESIDUAL (b) IS NOW EVIDENCE, NOT A GUESS - the retail caller and the retail callee
//    disagree about the 5th parameter's width, i.e. they were compiled in different TUs:
//    the matched BattleBuildTileRow3Prims loads its 5th argument with `lhu a0,0x30(sp)`
//    (a 2-byte parameter), while retail's caller here writes 4 bytes with ONE
//    `sw s4,0x10(sp)`. So the caller's TU had a 4-byte prototype for that argument
//    (BattleDrawSpriteQuad and BattleBuildTileRow1Prims agree: both `sw` from here, and
//    Row1 loads its 5th argument with `lw`). One C file cannot declare both, so this
//    stub can only reach 132 / 528 by changing the matched callee's 5th parameter type -
//    an integration decision, not a spelling.
//    MEASURED WORSE: SImode coordinates (`s32 x,y,w,h,right,bottom` off the same u16
//    parameters): 68.06% / 532 bytes / 133 insns - it DOES close (b), one `sw` for the
//    stack argument, but the raw SImode parameters then stay live next to four masked
//    copies: s0-s7 all live, 64-byte frame, and the masks are still not in place
//    (`andi s2,a1,0xffff` + `move a1,s2`).
//    MEASURED BYTE-IDENTICAL (do not redo): moving `bottom = y + h;` out of the entry
//    block down to just before its first store (retail's `addu t1,t1,s4` sits between the
//    third and fourth stores) - same object, 70.89 / 536 / 134, cc1 hoists the sum anyway.
//    RESIDUAL (a), unchanged: the four `andi 0xffff` land in the ENTRY block writing fresh
//    pseudos (`andi s6,t0,0xffff` / `move a1,s6`) where retail masks in place after each
//    value's last raw store; retail can therefore hide the masks in load-delay slots and
//    the whole hand-out rotates from that one extra live value.
// ROUND 754 (redo lane): un-parked and re-measured: unchanged 70.89% / 536 bytes / 134 insns
//   against retail 528 / 132. NEW DATUM (measured worse, do not retry): splitting the four
//   call arguments into explicit SImode locals assigned after the store block (`s32 cx = x;`
//   etc. before the first call, so the narrowing could be placed late) gives NINE
//   callee-saved registers: 67.67% / 552 bytes / 138 insns, 64-byte frame.
//   NEW DATUM (byte-identical, do not retry): writing the bottom sum as an embedded
//   assignment in its first store (`->y2 = bottom = y + h;`) is the same object as the
//   plain statement - cc1 hoists the sum into the entry block either way, so statement
//   position cannot move it. That closes the last spelling axis for residual (a).
//   Verdict: unchanged; the two residuals are the ones the notes below name.
/* ROUND 759 (redo lane): un-parked, re-measured 70.89% / 536 bytes / 134 insns against
//   retail 528 / 132, and the STOP RULE fired with no new best. NEW DATUMS, all measured,
//   do not retry:
//   - Using the ARGUMENTS DIRECTLY in the eight stores and the five calls (no x/y/w/h
//     locals at all) is BYTE-IDENTICAL to the parked local-based body: 70.89 / 536 / 134.
//     So the four locals are free and the argument-only form is the realistic spelling of the park.
//   - One empty `do { } while (0);` around the eight store statements: BYTE-IDENTICAL
//     (70.89 / 536 / 134). It does not move the four `andi`, so the entry-block placement
//     is not a sched1 block-boundary artifact: cc1 2.6.0 emits the zero-extends -- the
//     call-argument widenings of the four HImode parameters -- early in the RTL, and the
//     `sw sN` prologue saves then cluster in front of them.
//   - `s32 cx,cy,cw,ch` locals assigned from the four parameters after the store block
//     (with the barrier above): 9 callee-saved, 64-byte frame, and the masks are STILL
//     in the entry block -- 67.x%, so the SImode-argument route stays dead.
//   RESIDUAL, named: retail masks each of the four HImode parameters IN PLACE
//   (`andi s1,s1,0xffff`, `andi s0,s0`, `andi s5,s5`, `andi s4,s4`) immediately AFTER that
//   value's last raw `sh`, so the widened value reuses the HImode value's register and the
//   function needs only seven callee-saved slots. Ours gives each widening a fresh
//   callee-saved register in the entry block (s6/s5/s3/s0) and keeps the raw values
//   (t0/t1/t3/s4) alive for the stores, i.e. one extra save/restore pair (+8 bytes) and the
//   whole hand-out rotates. In-place masking is only reachable when the widened pseudo and
//   the HImode pseudo can share a register, which needs the masking to be after the last
//   raw use -- and that is precisely what cc1 2.6.0 will not do for a widening it creates
//   for a call argument in this straight-line body. Left parked.
//   Second residual (unchanged, an integration decision): the Row3 5th argument as
//   `(BattleRowSize){arg4, 0}` is two `sh` (0x10/0x12) where retail stores one word
//   `sw s4,0x10(sp)`; a plain u16/narrow 5th parameter on BattleBuildTileRow3Prims would
//   give the single `sw`, but that declaration belongs to the matched callee in this file. */
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc16", func_8008F6E4);
#else
void func_8008F6E4(s32 arg0, u16 arg1, u16 arg2, u16 arg3, u16 arg4) {
    BattleSlotGraphics *p;
    u16 right;
    u16 bottom;
    u8 index;

    index = arg0;
    right = arg1 + arg3;
    bottom = arg2 + arg4;
    p = g_BattleSlotGraphics[index];
    g_BattleDisplayState->primFlags[index] = 0;
    (g_BattlePrimStartIndex + p->prims)->x0 = arg1;
    (g_BattlePrimStartIndex + p->prims)->y0 = arg2;
    (g_BattlePrimStartIndex + p->prims)->x1 = right;
    (g_BattlePrimStartIndex + p->prims)->y1 = arg2;
    (g_BattlePrimStartIndex + p->prims)->x2 = arg1;
    (g_BattlePrimStartIndex + p->prims)->y2 = bottom;
    (g_BattlePrimStartIndex + p->prims)->x3 = right;
    (g_BattlePrimStartIndex + p->prims)->y3 = bottom;
    BattleDrawSpriteQuad(index, arg1, arg2, arg3, arg4);
    BattleBuildTileRow0Prims(index, arg1, arg2, arg3);
    BattleBuildTileRow1Prims(index, arg1, arg2, arg3, arg4);
    BattleBuildTileRow2Prims(index, arg1, arg2, arg4);
    BattleBuildTileRow3Prims(index, arg1, arg2, arg3, (BattleRowSize){arg4, 0});
    p->packagePrimStart = *(u8 *)&g_BattlePrimStartIndex;
    g_BattleDisplayState->primFlags[index] = 1;
}
#endif










// Allocates a slot's draw block and rect list on first use, then either fills the
// rect list from the four coordinates and marks the slot dirty (arg5) or hands
// them to func_8008F6E4 and advances the frame (arg6).
void BattleInitSlotGraphics(s32 arg0, s32 arg1, s32 arg2, s32 arg3, u16 arg4, u8 arg5, u8 arg6) {
    u16 slot;
    u8 index;
    BattleSlotRect *pRect;
    void *q;

    slot = arg0;
    index = slot; // two steps: the u16 copy is what puts arg0 in s2, the u8 index in s1
    if (g_BattleDisplayState->primFlags[index] == 0) {
        q = BattleAllocHeapBlock(sizeof(BattleSlotGraphics), 0);
        g_BattleSlotGraphics[index] = q;
        bzero(q, sizeof(BattleSlotGraphics));
        q = BattleAllocHeapBlock(sizeof(BattleSlotRect), 0);
        g_BattleSlotRects[index] = q;
        bzero(q, sizeof(BattleSlotRect));
        BattleInitSlotPrims(index);
    }
    if (arg5 != 0) {
        pRect = g_BattleSlotRects[index];
        pRect->slot = arg0;
        pRect->x = arg1;
        pRect->y = arg2;
        pRect->targetW = arg3;
        pRect->targetH = arg4;
        pRect->w = 0;
        pRect->h = 0;
        g_BattleDisplayState->rectExpandDone[index] = 0;
        g_BattleDisplayState->rectExpandActive[index] = 1;
    } else {
        func_8008F6E4(index, arg1, arg2, arg3, arg4);
        if (arg6 != 0) {
            BattleUpdateFrame();
        }
    }
}
