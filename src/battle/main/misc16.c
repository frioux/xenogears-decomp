#include "common.h"
#include "main/game.h"
#include "battle/actor.h"
#include "battle/battle_work.h"
#include "psyq/libgpu.h"
#include "battle/draw.h"
#include "battle/menu_row.h"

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
// tilePrims[row][buffer] and [buffer + 2].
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
// expands from and the size the expand animation grows to.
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
extern BattleGraphicsWork *g_BattleGraphicsWork;
#define BATTLE_GRAPHICS_BYTES ((u8 *)g_BattleGraphicsWork)
extern u8 *g_BattleCommandQueue;
extern s32 g_BattlePrimStartIndex[];

extern BattleWork *g_BattleDisplayState;
extern BattleSlotGraphics *g_BattleSlotGraphics[];
extern BattleSlotRect *g_BattleSlotRects[];
extern u16 g_SystemPalette1;
extern u16 g_SystemPalette2;
extern u8 g_BattleCommandCellPanelSprites;
extern u8 D_800D2F7D;
extern u8 D_800D2F7E;
extern u8 D_800D2F7F;
extern u8 D_800D2F80;
extern u8 D_800D2F81;
extern u8 D_800D2F82;
extern u8 D_800D2F83;

extern s32 BattleUpdateFrame(void);
extern u_int HeapFree(void* pMem);
extern void func_8008FC1C(s32, s32, s32, s32, u8);
extern s32 BattleDrawSpritePackage(s32, u8 *, s16, s16);
extern void BattleSetPolyFT4RectH13(POLY_FT4 *p, u16 x, u16 y, u8 u, u8 v, u8 dx);
extern void BattleLoadImageAndSync(RECT *pRect, u_long *pData);
extern void *BattleAllocTextBuffer(s32);
extern void* bzero(u_char* pDst, int size);
extern u8 *GetStringEntry(u8 *, s32);
extern s32 SystemRenderStringEntry(u8 *, void *, s32, s32);
extern u8 g_BattleCommandGridAltIds[];
extern void *BattleAllocHeapBlock(s32, s32);
extern void BattleInitSlotPrims(u8 index);
extern void func_8008F6E4(s32, u16, u16, u16, u16);
extern void BattleDrawSpriteQuad(u8, s32, s32, s32, u16);
extern void BattleBuildTileRow0Prims(u8, s32, s32, u16);
extern void BattleBuildTileRow1Prims(u8, s32, s32, u16, s32);
extern void BattleBuildTileRow2Prims(u8, s32, s32, u16);
extern void BattleBuildTileRow3Prims(u8, s32, s32, s32, u16);
extern void func_80090310(u8, u8);
extern void BattleDrawCommandCellIcons(u8 arg0, u8 arg1);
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
extern u16 BattleMaskHasStatusBit(u16, u8);
extern u8 BattleRunTargetSlotSelection(u16 arg0, u8 arg1, u8 arg2);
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

// Owned by include/system/menu.h, which this unit does not include.
#define MENU_ITEM_DESC_IMAGE_BUFFER_SIZE 0x618

// The text buffers BattleAllocTextBuffer hands out for one name string: the shared
// menu cell's (the same size is passed as the render length), and a command row's.
#define BATTLE_MENU_NAME_BUFFER_SIZE 57
#define BATTLE_COMMAND_ROW_NAME_BUFFER_SIZE 27

// The width of one digit glyph: its atlas x is the digit times it, and it is drawn this
// wide. battle/main/misc17 names the same glyph for the status digits.
#define BATTLE_STATUS_DIGIT_WIDTH 8

// Cells of the battle command grid, and the rows of item names the menu draws.
#define BATTLE_COMMAND_CELL_COUNT 48
#define BATTLE_COMMAND_ROW_COUNT 32
// The grid holds the two rows of a cell BATTLE_COMMAND_CELL_ROW_STEP cells apart.
#define BATTLE_COMMAND_CELL_ROW_STEP 16

#define BATTLE_CURSOR_STEP_FRAMES 3
#define BATTLE_CURSOR_FRAME_MAX 4
extern u8 g_BattleCommandCellUses[];
extern u8 D_800D2CC0[]; // the second 16-entry half of g_BattleCommandCellUses
extern u_long *g_BattleDigitImageBuffers[];
extern u_long *g_BattleDigitImageBuffersAlt[] __asm__("g_BattleDigitImageBuffers");
extern u_long *g_BattleTextWorkspace;
extern void BattleAllocPacketPrimitives(void);
extern void BattleLoadActionRowGraphics(void);
extern void *GetItemName(s32);

// One 0x170-byte battle slot row (D_800CCD1C): the two command-count words the menu
// draws as digit pairs. battle/main/misc15 declares the same 0x170-byte row.
typedef struct {
    /* 0x000 */ u8 unk0[0x1C];
    /* 0x01C */ u16 unk1C;
    /* 0x01E */ u16 unk1E;
    /* 0x020 */ u8 unk20[0x150];
} BattleSlotCommandRow; // Size: 0x170
extern BattleSlotCommandRow D_800CCD1C[];

// One row of the command table g_BattleCommandEntries; the flags word picks the icon
// the cell draws (battle/main/misc15 declares the same 0x10-byte row).
typedef struct {
    /* 0x0 */ u16 flags;
    /* 0x2 */ u8 pad2[0xE];
} BattleCommandEntry; // Size: 0x10
extern BattleCommandEntry g_BattleCommandEntries[];
// Per-row icon sprite coordinates and palette picker, indexed by the row times four.
extern u8 D_800D2F69[];
extern u8 D_800D2F6A[];
extern u8 D_800D2F6B[];
extern u8 g_BattleActionRowIconSprites[];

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
        BattleMaskHasStatusBit((u16)g_GameState.conditionRows[g_BattleActorCharIds[arg0]].statusFlags, arg1) != 0 &&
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
        if (BattleMaskHasStatusBit((u16)g_GameState.conditionRows[g_BattleActorCharIds[arg0]].statusFlags, i) != 0 &&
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

                SetSemiTrans(&((BattleTilePrimList *)(BATTLE_GRAPHICS_BYTES + BATTLE_TILE_PRIM_LIST_BASE +
                                                     j * BATTLE_TILE_PRIM_LIST_STRIDE))->prims[i + g_BattleDisplayState->primStart], 1);
                SetShadeTex(&((BattleTilePrimList *)(BATTLE_GRAPHICS_BYTES + BATTLE_TILE_PRIM_LIST_BASE +
                                                    j * BATTLE_TILE_PRIM_LIST_STRIDE))->prims[i + g_BattleDisplayState->primStart], 0);
                ((POLY_FT4 *)(j * BATTLE_TILE_PRIM_LIST_STRIDE + (i + g_BattleDisplayState->primStart) * sizeof(POLY_FT4) +
                              BATTLE_GRAPHICS_BYTES + BATTLE_TILE_PRIM_LIST_BASE))->tpage |= 0x20;
                c = ((POLY_FT4 *)(j * BATTLE_TILE_PRIM_LIST_STRIDE + (i + g_BattleDisplayState->primStart) * sizeof(POLY_FT4) +
                                  BATTLE_GRAPHICS_BYTES + BATTLE_TILE_PRIM_LIST_BASE))->r0;
                if (c != 0) {
                    found = 1;
                    ((POLY_FT4 *)(BATTLE_GRAPHICS_BYTES + j * BATTLE_TILE_PRIM_LIST_STRIDE + BATTLE_TILE_PRIM_LIST_BASE +
                                  (i + g_BattleDisplayState->primStart) * sizeof(POLY_FT4)))->r0 = c - (*(u8 *)(g_BattleCommandQueue + 0x2E0) << 4);
                    ((POLY_FT4 *)(BATTLE_GRAPHICS_BYTES + j * BATTLE_TILE_PRIM_LIST_STRIDE + BATTLE_TILE_PRIM_LIST_BASE +
                                  (i + g_BattleDisplayState->primStart) * sizeof(POLY_FT4)))->g0 = c - (*(u8 *)(g_BattleCommandQueue + 0x2E0) << 4);
                    ((POLY_FT4 *)(BATTLE_GRAPHICS_BYTES + j * BATTLE_TILE_PRIM_LIST_STRIDE + BATTLE_TILE_PRIM_LIST_BASE +
                                  (i + g_BattleDisplayState->primStart) * sizeof(POLY_FT4)))->b0 = c - (*(u8 *)(g_BattleCommandQueue + 0x2E0) << 4);
                }
            }
        }
    }
    if (found == 0) {
        g_BattleDisplayState->primListsPending = 0;
    }
}

// A command's tile list: four halfwords per tile (command, x, y, shade), 0xFFFF in the command
// ending the list. A command of 0x4000 and above names a byte of the slot's queue row instead of a
// sprite; the shade is the grey the prims get, 0x2000 and above gating it on a command flag.
#define BATTLE_TILE_RECORD_SIZE 4
extern u16 *D_800C2F4C[];

// What a page draws: per prim list, which of the two lists (0xFF for none) and which tile list.
typedef struct {
    /* 0x0 */ u8 lists[2];
    /* 0x2 */ u8 codes[2];
} BattleTilePage; // Size: 0x4
extern BattleTilePage *D_800C3000[];

// The command queue as the tile pages read it.
typedef struct {
    /* 0x000 */ BattleSlotMenuRow rows[11];
    /* 0x2C0 */ u8 drawnGlyphs[4]; // the row bytes the last page resolved, by the command's low two bits
} BattleTileQueue;

// The two tile-prim lists as a member of the draw work block.
typedef struct {
    /* 0x0000 */ u8 unk0[BATTLE_TILE_PRIM_LIST_BASE];
    /* 0x641C */ BattleTilePrimList lists[BATTLE_TILE_PRIM_LIST_COUNT];
} BattleTilePrimWork;

#define BATTLE_TILE_PRIM_LISTS (((BattleTilePrimWork *)g_BattleGraphicsWork)->lists)

s32 func_8008D598(u8 arg0, u8 arg1, u8 arg2) {
    u16 listIndex[2];
    u8 codes[2];
    s32 cmd;
    u32 action;
    s32 level;
    s32 i;
    s32 r;
    s32 first;
    s32 j;

    if (arg2 != 0) {
        BattleFadeTilePrimRow();
        return g_BattleDisplayState->primStart;
    }
    for (i = 0; i < 2; i++) {
        listIndex[i] = D_800C3000[arg1]->lists[i];
        codes[i] = D_800C3000[arg1]->codes[i];
        g_BattleDisplayState->packageCounts[i] = 0;
    }
    for (i = 0; i < 2; i++) {
        if (listIndex[i] == 0xFF) {
            break;
        }
        r = 0;
        while ((cmd = D_800C2F4C[codes[i]][r]) != 0xFFFF) {
            if (cmd >= 0x4000) {
                ((BattleTileQueue *)g_BattleCommandQueue)->drawnGlyphs[cmd & 3] = ((BattleTileQueue *)g_BattleCommandQueue)->rows[arg0].glyphs[cmd & 0xFF];
                action = ((BattleTileQueue *)g_BattleCommandQueue)->rows[arg0].glyphs[cmd & 0xFF];
                if (action == 0xFF) {
                    r += BATTLE_TILE_RECORD_SIZE;
                    continue;
                }
            } else {
                action = cmd;
            }
            first = g_BattleDisplayState->packageCounts[listIndex[i]] * 2;
            g_BattleDisplayState->packageCounts[listIndex[i]] += BattleDrawSpritePackage(
                action,
                (u8 *)&BATTLE_TILE_PRIM_LISTS[listIndex[i]].prims[g_BattleDisplayState->packageCounts[listIndex[i]] * BATTLE_SPRITE_PACKAGE_PRIM_COUNT],
                D_800C2F4C[codes[i]][r + 1], D_800C2F4C[codes[i]][r + 2]);
            level = (D_800C2F4C[codes[i]][r + 3] & 0xFF) >> 1;
            if (D_800C2F4C[codes[i]][r + 3] >= 0x2000) {
                level = 0x10;
                if (((BattleTileQueue *)g_BattleCommandQueue)->rows[arg0].commandFlags[D_800C2F4C[codes[i]][r + 3] & 0xF] == 0) {
                    level = (D_800C2F4C[codes[i]][r + 3] & 0xF0) >> 1;
                }
            }
            if (level != 0) {
                for (j = first; j < g_BattleDisplayState->packageCounts[listIndex[i]] * 2; j += 2) {
                    SetSemiTrans(&BATTLE_TILE_PRIM_LISTS[listIndex[i]].prims[j + g_BattlePrimStartIndex[0]], 1);
                    SetShadeTex(&BATTLE_TILE_PRIM_LISTS[listIndex[i]].prims[j + g_BattlePrimStartIndex[0]], 0);
                    setRGB0(&BATTLE_TILE_PRIM_LISTS[listIndex[i]].prims[j + g_BattlePrimStartIndex[0]], level, level, level);
                    BATTLE_TILE_PRIM_LISTS[listIndex[i]].prims[j + g_BattlePrimStartIndex[0]].tpage |= 0x20;
                }
            } else {
                for (j = first; j < g_BattleDisplayState->packageCounts[listIndex[i]] * 2; j += 2) {
                    setRGB0(&BATTLE_TILE_PRIM_LISTS[listIndex[i]].prims[j + g_BattlePrimStartIndex[0]], 0x80, 0x80, 0x80);
                }
            }
            r += BATTLE_TILE_RECORD_SIZE;
        }
    }
    return g_BattlePrimStartIndex[0];
}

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
        BattleSetPrimGrey80BlendModeFromGlobal(&pPrims[i * BATTLE_SPRITE_PACKAGE_PRIM_COUNT + g_BattlePrimStartIndex[0]]);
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
    setXY4(&p->tilePrims[0][g_BattlePrimStartIndex[0]],
           x, y = arg2 + 0xFFF8,
           mid = x + (arg3 - 16) / 2, y,
           x, arg2 + 8,
           mid, arg2 + 8);
    setXY4(&p->tilePrims[0][g_BattlePrimStartIndex[0] + 2],
           mid, y,
           mid + (arg3 - 16) / 2, y,
           mid, arg2 + 8,
           mid + (arg3 - 16) / 2, arg2 + 8);
    setUVWH(&p->tilePrims[0][g_BattlePrimStartIndex[0]], ((BATTLE_GRAPHICS_BYTES[BATTLE_TILE_SOURCE_BASE] & 0x3F) << 1),
            BATTLE_GRAPHICS_BYTES[BATTLE_TILE_SOURCE_BASE + BATTLE_TILE_SOURCE_V], 7, 16);
    setUVWH(&p->tilePrims[0][g_BattlePrimStartIndex[0] + 2], ((BATTLE_GRAPHICS_BYTES[BATTLE_TILE_SOURCE_BASE] & 0x3F) << 1),
            BATTLE_GRAPHICS_BYTES[BATTLE_TILE_SOURCE_BASE + BATTLE_TILE_SOURCE_V], 7, 16);
    for (i = 0; i < BATTLE_TILE_QUAD_COUNT; i++) {
        BattleSetPrimGrey80BlendModeFromGlobal(&p->tilePrims[0][g_BattlePrimStartIndex[0] + i * 2]);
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
    setXY4(&p->tilePrims[1][g_BattlePrimStartIndex[0]],
           left, bottom = arg2 + arg4 - 8,
           right = left + (arg3 - 16) / 2, bottom,
           left, arg2 + arg4 + 8,
           right, arg2 + arg4 + 8);
    setXY4(&p->tilePrims[1][g_BattlePrimStartIndex[0] + 2],
           right, bottom,
           right + (arg3 - 16) / 2, bottom,
           right, arg2 + arg4 + 8,
           right + (arg3 - 16) / 2, arg2 + arg4 + 8);
    setUVWH(&p->tilePrims[1][g_BattlePrimStartIndex[0]], ((BATTLE_GRAPHICS_BYTES[BATTLE_TILE_SOURCE_BASE + BATTLE_TILE_SOURCE_STRIDE] & 0x3F) << 1) - 8,
            BATTLE_GRAPHICS_BYTES[BATTLE_TILE_SOURCE_BASE + BATTLE_TILE_SOURCE_STRIDE + BATTLE_TILE_SOURCE_V], 7, 16);
    setUVWH(&p->tilePrims[1][g_BattlePrimStartIndex[0] + 2], ((BATTLE_GRAPHICS_BYTES[BATTLE_TILE_SOURCE_BASE + BATTLE_TILE_SOURCE_STRIDE] & 0x3F) << 1) - 8,
            BATTLE_GRAPHICS_BYTES[BATTLE_TILE_SOURCE_BASE + BATTLE_TILE_SOURCE_STRIDE + BATTLE_TILE_SOURCE_V], 7, 16);
    for (i = 0; i < BATTLE_TILE_QUAD_COUNT; i++) {
        BattleSetPrimGrey80BlendModeFromGlobal(&p->tilePrims[1][g_BattlePrimStartIndex[0] + i * 2]);
    }
}

// Builds the two greyscale quads of tile row 2, the left edge of a box arg3 tall.
void BattleBuildTileRow2Prims(u8 arg0, s32 arg1, s32 arg2, u16 arg3) {
    BattleSlotGraphics *p;
    s32 left;
    s32 top;
    s32 i;

    p = g_BattleSlotGraphics[arg0];
    setXY4(&p->tilePrims[2][g_BattlePrimStartIndex[0]],
           left = arg1 + 0xFFF8, top = arg2 + 8,
           arg1 + 8, top,
           left, top + (arg3 - 16) / 2,
           arg1 + 8, top + (arg3 - 16) / 2);
    setXY4(&p->tilePrims[2][g_BattlePrimStartIndex[0] + 2],
           left, top + (arg3 - 16) / 2,
           arg1 + 8, top + (arg3 - 16) / 2,
           left, top + (arg3 - 16) / 2 + (arg3 - 16) / 2,
           arg1 + 8, top + (arg3 - 16) / 2 + (arg3 - 16) / 2);
    setUVWH(&p->tilePrims[2][g_BattlePrimStartIndex[0]], ((BATTLE_GRAPHICS_BYTES[BATTLE_TILE_SOURCE_BASE + 2 * BATTLE_TILE_SOURCE_STRIDE] & 0x3F) << 1) + 14,
            BATTLE_GRAPHICS_BYTES[BATTLE_TILE_SOURCE_BASE + 2 * BATTLE_TILE_SOURCE_STRIDE + BATTLE_TILE_SOURCE_V], 16, 7);
    setUVWH(&p->tilePrims[2][g_BattlePrimStartIndex[0] + 2], ((BATTLE_GRAPHICS_BYTES[BATTLE_TILE_SOURCE_BASE + 2 * BATTLE_TILE_SOURCE_STRIDE] & 0x3F) << 1) + 14,
            BATTLE_GRAPHICS_BYTES[BATTLE_TILE_SOURCE_BASE + 2 * BATTLE_TILE_SOURCE_STRIDE + BATTLE_TILE_SOURCE_V], 16, 7);
    for (i = 0; i < BATTLE_TILE_QUAD_COUNT; i++) {
        BattleSetPrimGrey80BlendModeFromGlobal(&p->tilePrims[2][g_BattlePrimStartIndex[0] + i * 2]);
    }
}

// Builds the two greyscale quads of tile row 3, the row shifted to the right end of
// arg1..arg1 + arg3 (the box's right edge).
void BattleBuildTileRow3Prims(u8 arg0, s32 arg1, s32 arg2, s32 arg3, u16 arg4) {
    BattleSlotGraphics *p;
    s32 centre;
    s32 left;
    s32 top;
    s32 half;
    s32 i;

    p = g_BattleSlotGraphics[arg0];
    centre = arg1 + arg3;
    setXY4(&p->tilePrims[3][g_BattlePrimStartIndex[0]],
           left = centre - 8, top = arg2 + 8,
           centre + 8, top,
           left, top + (half = (arg4 - 16) / 2),
           centre + 8, top + half);
    setXY4(&p->tilePrims[3][g_BattlePrimStartIndex[0] + 2],
           left, top + half,
           centre + 8, top + half,
           left, top + half + half,
           centre + 8, top + half + half);
    setUVWH(&p->tilePrims[3][g_BattlePrimStartIndex[0]], ((BATTLE_GRAPHICS_BYTES[BATTLE_TILE_SOURCE_BASE + 3 * BATTLE_TILE_SOURCE_STRIDE] & 0x3F) << 1) + 14,
            BATTLE_GRAPHICS_BYTES[BATTLE_TILE_SOURCE_BASE + 3 * BATTLE_TILE_SOURCE_STRIDE + BATTLE_TILE_SOURCE_V], 16, 7);
    setUVWH(&p->tilePrims[3][g_BattlePrimStartIndex[0] + 2], ((BATTLE_GRAPHICS_BYTES[BATTLE_TILE_SOURCE_BASE + 3 * BATTLE_TILE_SOURCE_STRIDE] & 0x3F) << 1) + 14,
            BATTLE_GRAPHICS_BYTES[BATTLE_TILE_SOURCE_BASE + 3 * BATTLE_TILE_SOURCE_STRIDE + BATTLE_TILE_SOURCE_V], 16, 7);
    for (i = 0; i < BATTLE_TILE_QUAD_COUNT; i++) {
        BattleSetPrimGrey80BlendModeFromGlobal(&p->tilePrims[3][g_BattlePrimStartIndex[0] + i * 2]);
    }
}

// Lays out a slot's draw block: the two gouraud quads, the sprite packages and the four tile rows.
void func_8008F6E4(s32 arg0, u16 arg1, u16 arg2, u16 arg3, u16 arg4) {
    BattleSlotGraphics *p;
    u8 index;

    index = arg0;
    p = g_BattleSlotGraphics[index];
    g_BattleDisplayState->primFlags[index] = 0;
    setXYWH(&p->prims[g_BattlePrimStartIndex[0]], arg1, arg2, arg3, arg4);
    BattleDrawSpriteQuad(index, arg1, arg2, arg3, arg4);
    BattleBuildTileRow0Prims(index, arg1, arg2, arg3);
    BattleBuildTileRow1Prims(index, arg1, arg2, arg3, arg4);
    BattleBuildTileRow2Prims(index, arg1, arg2, arg4);
    BattleBuildTileRow3Prims(index, arg1, arg2, arg3, arg4);
    p->packagePrimStart = *(u8 *)&g_BattlePrimStartIndex[0];
    g_BattleDisplayState->primFlags[index] = 1;
}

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

void BattleFreeSlotBuffers(u8 arg0) {
    g_BattleDisplayState->primFlags[arg0] = 0;
    g_BattleDisplayState->rectExpandActive[arg0] = 0;
    BattleUpdateFrame();
    HeapFree(g_BattleSlotGraphics[arg0]);
    HeapFree(g_BattleSlotRects[arg0]);
}

/* Retail reloads each clamp field inside the arm (the compare operands are dead across
   the branch).
   Load-bearing: the >= polarity, and the base-first spelling `*(pFlags + i + 0xB8)`
   (an array subscript emits the addu index-first, -0.25%). */
void BattleExpandSlotRects(void) {
    BattleSlotRect *p;
    u8 *pFlags;
    u8 count;
    u16 x;
    u16 y;
    s32 i;

    for (i = 0; i < 7; i++) {
        pFlags = (u8 *)g_BattleDisplayState;
        p = g_BattleSlotRects[i];
        if (*(pFlags + i + 0xB8) == 0) {
            continue;
        }
        if (*(pFlags + i + 0xBF) != 0) {
            continue;
        }
        count = 0;
        if (p->w + 0x20 >= p->targetW) {
            p->w = p->targetW;
            count++;
        } else {
            p->w += 0x20;
        }
        if (p->h + 0x20 >= p->targetH) {
            p->h = p->targetH;
            count++;
        } else {
            p->h += 0x20;
        }
        if (count == 2) {
            *((u8 *)g_BattleDisplayState + i + 0xBF) = 1;
        }
        x = p->x + (p->targetW >> 1) - (p->w >> 1);
        y = p->y + (p->targetH >> 1) - (p->h >> 1);
        func_8008F6E4(p->slot, x, y, p->w, p->h);
    }
}

// Builds the menu column's sprite packages: rowCount images one above the other, the closing image
// and one full-scale image under them.
void func_8008FC1C(s32 arg0, s32 arg1, s32 arg2, s32 arg3, u8 rowCount) {
    s32 i;
    s16 x;
    s16 lastY;
    s16 imageY;
    s16 rowsY;

    g_BattleDisplayState->menuColumnPackageCount = 0;
    x = arg0;
    lastY = arg1;
    imageY = arg2;
    rowsY = arg3;
    for (i = 0; i < rowCount; i++) {
        g_BattleDisplayState->menuColumnPackageCount += BattleDrawSpritePackage(0x65,
            (u8 *)g_BattleGraphicsWork + (g_BattleDisplayState->menuColumnPackageCount * 0x50 + 0x1E68), x, rowsY + i * 8);
    }
    g_BattleDisplayState->menuColumnPackageCount += BattleDrawSpritePackage(0x64,
        (u8 *)g_BattleGraphicsWork + (g_BattleDisplayState->menuColumnPackageCount * 0x50 + 0x1E68), x, lastY);
    g_BattleDisplayState->menuColumnPackageCount += func_800263E4(g_BattleSpriteArchive, 0x64,
        (u8 *)g_BattleGraphicsWork + (g_BattleDisplayState->menuColumnPackageCount * 0x50 + 0x1E68),
        g_BattlePrimStartIndex[0], x, imageY, 0x1000, 0, 1);
    g_BattleDisplayState->menuColumnPrimStart = g_BattlePrimStartIndex[0];
    g_BattleDisplayState->menuColumnPending = 1;
}

void BattleInitMenuColumnPrims(void) {
    func_8008FC1C(0x20, 0x5C, 0xCC, 0x60, 0xE);
}

// The two load-bearing spellings, both measured: the digit table is named through two
// gcc objects (an `__asm__`-labelled alias) so loop.c has no loop-invariant table base to
// hoist, and the row store uses an embedded assignment so `bufs + i` forms base-first.
// unusedFrame[8] is the 8 bytes of local retail's frame has at 0xC8 (never read or written).
void BattleBuildCommandGridText(u8 arg0, u8 arg1, u8 arg2) {
    void *bufs[BATTLE_COMMAND_ROW_COUNT];
    RECT nameRect;
    RECT tensRect;
    RECT onesRect;
    RECT tens2Rect;
    RECT ones2Rect;
    RECT blankRect;
    u8 unusedFrame[8];
    u8 cellUses[BATTLE_COMMAND_CELL_COUNT];
    u8 cellIds[BATTLE_COMMAND_CELL_COUNT];
    void *pBuf;
    void **pSlot;
    u8 tens;
    s32 i;

    if (arg2 != 0) {
        BattleAllocPacketPrimitives();
        BattleLoadActionRowGraphics();
        func_8008FC1C(0x20, 0x5C, 0xCC, 0x60, 0xE);
    }
    pBuf = BattleAllocTextBuffer(BATTLE_MENU_NAME_BUFFER_SIZE);
    g_BattleTextWorkspace = pBuf;
    bzero(pBuf, MENU_ITEM_DESC_IMAGE_BUFFER_SIZE);
    blankRect.x = BATTLE_TEXT_TEX_PAGE_X;
    blankRect.y = 0;
    blankRect.w = 0x3C;
    blankRect.h = BATTLE_TEXT_ROW_HEIGHT;
    BattleLoadImageAndSync(&blankRect, g_BattleTextWorkspace);
    for (i = 0; i < BATTLE_COMMAND_CELL_COUNT; i++) {
        cellIds[i] = g_BattleCommandGridIds[i];
        cellUses[i] = g_BattleCommandCellUses[i];
    }
    for (i = 0; i < BATTLE_COMMAND_ROW_COUNT; i++) {
        pBuf = BattleAllocTextBuffer(BATTLE_COMMAND_ROW_NAME_BUFFER_SIZE);
        // The embedded assignment is what makes cc1 form `bufs + i` base-first
        // (`addu s0,v0,v1`) after the call instead of index-first before it.
        *(pSlot = bufs + i) = pBuf;
        bzero(pBuf, BATTLE_TEXT_BUFFER_BYTES);
        nameRect.x = 0x380 + (i % 2) * 0x1E;
        nameRect.y = 0x100 + (i / 2) * BATTLE_TEXT_ROW_HEIGHT;
        nameRect.w = 0x1E;
        nameRect.h = BATTLE_TEXT_ROW_HEIGHT;
        tensRect.x = BATTLE_TEXT_TEX_PAGE_X + (i % 2) * 0x10;
        tensRect.y = 0x100 + (i / 2) * BATTLE_TEXT_ROW_HEIGHT;
        tensRect.w = 6;
        tensRect.h = BATTLE_TEXT_ROW_HEIGHT;
        onesRect.x = 0x3C2 + (i % 2) * 0x10;
        onesRect.y = 0x100 + (i / 2) * BATTLE_TEXT_ROW_HEIGHT;
        onesRect.w = 6;
        onesRect.h = BATTLE_TEXT_ROW_HEIGHT;
        tens2Rect.x = 0x3C4 + (i % 2) * 0x10;
        tens2Rect.y = 0x100 + (i / 2) * BATTLE_TEXT_ROW_HEIGHT;
        tens2Rect.w = 6;
        tens2Rect.h = BATTLE_TEXT_ROW_HEIGHT;
        ones2Rect.x = 0x3C6 + (i % 2) * 0x10;
        ones2Rect.y = 0x100 + (i / 2) * BATTLE_TEXT_ROW_HEIGHT;
        ones2Rect.w = 6;
        ones2Rect.h = BATTLE_TEXT_ROW_HEIGHT;
        if (cellIds[i] != 0) {
            SystemRenderStringEntry(GetItemName(cellIds[i]), bufs[i], BATTLE_COMMAND_ROW_NAME_BUFFER_SIZE, 0);
        }
        if (cellIds[i + BATTLE_COMMAND_CELL_ROW_STEP] != 0) {
            SystemRenderStringEntry(GetItemName(cellIds[i + BATTLE_COMMAND_CELL_ROW_STEP]), bufs[i], BATTLE_COMMAND_ROW_NAME_BUFFER_SIZE, 1);
        }
        BattleLoadImageAndSync(&nameRect, bufs[i]);
        tens = cellUses[i] / 10;
        if (tens != 0) {
            BattleLoadImageAndSync(&tensRect, g_BattleDigitImageBuffersAlt[tens]);
        } else {
            BattleLoadImageAndSync(&tensRect, g_BattleTextWorkspace);
        }
        if (cellIds[i] != 0) {
            BattleLoadImageAndSync(&onesRect, g_BattleDigitImageBuffers[cellUses[i] % 10]);
        } else {
            BattleLoadImageAndSync(&onesRect, g_BattleTextWorkspace);
        }
        if (D_800D2CC0[i] / 10 != 0) {
            BattleLoadImageAndSync(&tens2Rect, g_BattleDigitImageBuffersAlt[cellUses[i + BATTLE_COMMAND_CELL_ROW_STEP] / 10]);
        } else {
            BattleLoadImageAndSync(&tens2Rect, g_BattleTextWorkspace);
        }
        if (cellIds[i + BATTLE_COMMAND_CELL_ROW_STEP] != 0) {
            BattleLoadImageAndSync(&ones2Rect, g_BattleDigitImageBuffers[cellUses[i + BATTLE_COMMAND_CELL_ROW_STEP] % 10]);
        } else {
            BattleLoadImageAndSync(&ones2Rect, g_BattleTextWorkspace);
        }
    }
    for (i = 0; i < BATTLE_COMMAND_ROW_COUNT; i++) {
        HeapFree(bufs[i]);
    }
    HeapFree(g_BattleTextWorkspace);
    BattleUpdateFrame();
    // The prim pool's column-bank flag byte; battle/main/misc17 writes this same
    // 0x668/0x669 pair with the raw index, so the pool stays a u8* here.
    g_BattleGraphicsWork->pPacketPrims->textPending = 1;
    g_BattleDisplayState->primState = 2;
}

void BattleDrawColumnSpriteCells(s32 arg0) {
    s32 i;
    s32 offset;
    s32 ofs;
    s32 size;
    s32 sum;

    g_BattleDisplayState->spriteColumnPackageCount = 0;
    i = 0;
    offset = 0x68;
next:
    sum = arg0 - 4;
    ofs = g_BattleDisplayState->spriteColumnPackageCount * 0x50;
    ofs += 0xBA8;
    size = BattleDrawSpritePackage(0x66, (u8 *)(ofs + (s32)g_BattleGraphicsWork), 0x20, offset + sum);
    g_BattleDisplayState->spriteColumnPackageCount = size + g_BattleDisplayState->spriteColumnPackageCount;
    offset += 8;
    i++;
    if (i < 9) {
        goto next;
    }
    g_BattleDisplayState->spriteColumnPrimStart = *(u8 *)&g_BattlePrimStartIndex;
    g_BattleDisplayState->spriteColumnPending = 1;
}

void func_80090310(u8 arg0, u8 arg1) {
    s32 index;
    s32 vofs;
    s32 u;
    s32 v;

    index = arg1 * 2 + arg0;
    vofs = 0;
    if (index >= 0x11) {
        index -= 0x10;
        vofs = 0x10;
        g_BattleGraphicsWork->pPacketPrims->titleQuads[g_BattlePrimStartIndex[0]].clut = g_SystemPalette2;
    } else {
        g_BattleGraphicsWork->pPacketPrims->titleQuads[g_BattlePrimStartIndex[0]].clut = g_SystemPalette1;
    }
    v = index / 2 * 13;
    u = index % 2 * 0x78;
    BattleSetPolyFT4RectH13(&g_BattleGraphicsWork->pPacketPrims->titleQuads[g_BattlePrimStartIndex[0]], 0x18, 0x33, u & 0xF8, v & 0xFF, 0x60);
    BattleSetPolyFT4RectH13(&g_BattleGraphicsWork->pPacketPrims->digitQuads[g_BattlePrimStartIndex[0]], 0x84, 0x33, (index % 2 << 6 | vofs) & 0xD0, v & 0xFF, 0x10);
}

void BattleDrawCommandCellIcons(u8 arg0, u8 arg1) {
    u16 flags;
    s32 row;
    u8 col;

    flags = g_BattleCommandEntries[g_BattleCommandGridIds[arg1 * 2 + arg0]].flags;
    if (flags & 0x4000) {
        row = 9;
    } else if (flags & 0x1000) {
        row = 7;
    } else {
        row = 8;
    }
    switch (flags & 0xF) {
    case 0:
        col = 0xC;
        break;
    case 1:
        col = 0xD;
        break;
    case 2:
        col = 0x15;
        break;
    }
    BattleSetPolyFT4RectH13(&g_BattleGraphicsWork->pPacketPrims->rowIconQuads[g_BattlePrimStartIndex[0]],
                            0xA8, 0x33, D_800D2F6A[row * 4], D_800D2F6B[row * 4],
                            g_BattleActionRowIconSprites[row * 4]);
    g_BattleGraphicsWork->pPacketPrims->rowIconQuads[g_BattlePrimStartIndex[0]].clut =
        D_800D2F69[row * 4] != 0 ? g_SystemPalette2 : g_SystemPalette1;
    BattleSetPolyFT4RectH13(&g_BattleGraphicsWork->pPacketPrims->targetIconQuads[g_BattlePrimStartIndex[0]],
                            0xD0, 0x33, D_800D2F6A[col * 4], D_800D2F6B[col * 4],
                            g_BattleActionRowIconSprites[col * 4]);
    g_BattleGraphicsWork->pPacketPrims->targetIconQuads[g_BattlePrimStartIndex[0]].clut =
        D_800D2F69[col * 4] != 0 ? g_SystemPalette2 : g_SystemPalette1;
}


void BattleDrawMenuEntryString(u8 arg0, u8 arg1) {
    RECT rect;
    u8 *pBuf;
    s32 index;
    s32 len;

    index = g_BattleCommandGridIds[arg1 * 2 + arg0];
    pBuf = (u8 *)BattleAllocTextBuffer(BATTLE_MENU_NAME_BUFFER_SIZE);
    bzero(pBuf, MENU_ITEM_DESC_IMAGE_BUFFER_SIZE);
    len = SystemRenderStringEntry(GetStringEntry(D_800D329C, index), pBuf, BATTLE_MENU_NAME_BUFFER_SIZE, 0);
    rect.x = BATTLE_TEXT_TEX_PAGE_X;
    rect.y = 0;
    rect.w = 0x3C;
    rect.h = BATTLE_TEXT_ROW_HEIGHT;
    BattleLoadImageAndSync(&rect, pBuf);
    BattleSetPolyFT4RectH13(&g_BattleGraphicsWork->pPacketPrims->lineQuads[0][g_BattlePrimStartIndex[0]], 0x30, 0x42, 0, 0, len & 0xFF);
    HeapFree(pBuf);
}


void BattleDrawMenuCell(u8 arg0, u8 arg1, u8 arg2) {
    u8 flag;

    if (arg2 == 0) {
        flag = g_BattleCommandGridIds[arg1 * 2 + arg0];
    } else {
        flag = g_BattleCommandGridAltIds[arg1 * 2 + arg0];
    }
    g_BattleGraphicsWork->pPacketPrims->labelDrawn = 0;
    func_80090310(arg0, arg1);
    if (flag != 0 && arg2 == 0) {
        BattleDrawMenuEntryString(arg0, arg1);
        BattleDrawCommandCellIcons(arg0, arg1);
        g_BattleGraphicsWork->pPacketPrims->labelDrawn = 1;
    }
    g_BattleGraphicsWork->pPacketPrims->cellPrimStart = ((u8 *)g_BattlePrimStartIndex)[0];
    g_BattleGraphicsWork->pPacketPrims->cellPending = 1;
}
void func_8009093C(s32 arg0) {
    s32 index;
    s32 vofs;

    index = arg0;
    vofs = 0;
    if (index >= 0x68) {
        index -= 0x68;
        vofs = 0x10;
        g_BattleGraphicsWork->pPacketPrims->textQuads[0][g_BattlePrimStartIndex[0]].clut = g_SystemPalette2;
        g_BattleGraphicsWork->pPacketPrims->textQuads[1][g_BattlePrimStartIndex[0]].clut = g_SystemPalette2;
    } else {
        g_BattleGraphicsWork->pPacketPrims->textQuads[0][g_BattlePrimStartIndex[0]].clut = g_SystemPalette1;
        g_BattleGraphicsWork->pPacketPrims->textQuads[1][g_BattlePrimStartIndex[0]].clut = g_SystemPalette1;
    }
    BattleSetPolyFT4Rect(&g_BattleGraphicsWork->pPacketPrims->textQuads[0][g_BattlePrimStartIndex[0]], 0x30, 0x60, 0, index, 0x60, 0x68);
    BattleSetPolyFT4Rect(&g_BattleGraphicsWork->pPacketPrims->textQuads[1][g_BattlePrimStartIndex[0]], 0xB4, 0x60, 0x78, index, 0x60, 0x68);
    BattleSetPolyFT4Rect(&g_BattleGraphicsWork->pPacketPrims->textQuads[2][g_BattlePrimStartIndex[0]], 0x98, 0x60, vofs, index, 0x10, 0x68);
    BattleSetPolyFT4Rect(&g_BattleGraphicsWork->pPacketPrims->textQuads[3][g_BattlePrimStartIndex[0]], 0x11C, 0x60, vofs | 0x40, index, 0x10, 0x68);
    g_BattleGraphicsWork->pPacketPrims->textPrimStart = g_BattlePrimStartIndex[0];
}

void BattleStepAnimatedCursorPrim(s32 arg0, s32 arg1, s32 *pIndex, u8 *pCount) {
    if (++*pCount >= BATTLE_CURSOR_STEP_FRAMES) {
        if (--*pIndex < 0) {
            *pIndex = BATTLE_CURSOR_FRAME_MAX;
        }
        *pCount = 0;
    }
    // The typed field (cursorPackageCount) makes cc1 hoist the prim-index load
    // above this store, which costs retail's load-delay nop (180 bytes -> 172).
    *(s32 *)((u8 *)g_BattleDisplayState + 0x100) =
        BattleDrawSpritePackage(*pIndex + 0xE0, (u8 *)g_BattleGraphicsWork + 0x27C8, arg0, arg1);
    g_BattleDisplayState->cursorPrimStart = g_BattlePrimStartIndex[0];
    g_BattleDisplayState->cursorPending = 1;
}
// The two ones-digit blocks keep the digit in the argument expression instead of a `d`
// local: storing it in the reused u16 local makes local-alloc put the remainder's `subu`
// in the subtrahend's register (`subu v0,a3,v0`) where retail keeps it in place
// (`subu a3,a3,v0`). The `(u16)` casts are retail's `andi 0xffff`.
void BattleDrawSlotNumberDigits(u8 arg0) {
    u16 u;
    u16 d;

    d = D_800CCD1C[arg0].unk1C / 10;
    if (d != 0) {
        BattleSetPolyFT4RectH13(&g_BattleGraphicsWork->pPacketPrims->numberQuads[0][g_BattlePrimStartIndex[0]],
                                0x104, 0xC6, (d * BATTLE_STATUS_DIGIT_WIDTH + 0x78) & 0xF8, 0, BATTLE_STATUS_DIGIT_WIDTH);
    }
    BattleSetPolyFT4RectH13(&g_BattleGraphicsWork->pPacketPrims->numberQuads[1][g_BattlePrimStartIndex[0]],
                            0x10C, 0xC6, (u16)((D_800CCD1C[arg0].unk1C % 10) * BATTLE_STATUS_DIGIT_WIDTH + 0x78) & 0xF8, 0, BATTLE_STATUS_DIGIT_WIDTH);
    d = D_800CCD1C[arg0].unk1E / 10;
    if (d != 0) {
        u = (u16)(d * BATTLE_STATUS_DIGIT_WIDTH + 0x78);
        BattleSetPolyFT4RectH13(&g_BattleGraphicsWork->pPacketPrims->numberQuads[2][g_BattlePrimStartIndex[0]],
                                0x11C, 0xC6, u & 0xF8, 0, BATTLE_STATUS_DIGIT_WIDTH);
    }
    BattleSetPolyFT4RectH13(&g_BattleGraphicsWork->pPacketPrims->numberQuads[3][g_BattlePrimStartIndex[0]],
                            0x124, 0xC6, (u16)((D_800CCD1C[arg0].unk1E % 10) * BATTLE_STATUS_DIGIT_WIDTH + 0x78) & 0xF8, 0, BATTLE_STATUS_DIGIT_WIDTH);
}

void BattleDrawCommandCellFrames(u8 arg0) {

    BattleSetPolyFT4RectH13(&g_BattleGraphicsWork->pPacketPrims->cellIconQuads[g_BattlePrimStartIndex[0]],
                            0xA8, 0xA6, D_800D2F82, D_800D2F83, D_800D2F80);
    g_BattleGraphicsWork->pPacketPrims->cellIconQuads[g_BattlePrimStartIndex[0]].clut =
        D_800D2F81 != 0 ? g_SystemPalette2 : g_SystemPalette1;
    BattleSetPolyFT4RectH13(&g_BattleGraphicsWork->pPacketPrims->cellPanelQuads[g_BattlePrimStartIndex[0]],
                            0xEC, 0xC6, D_800D2F7E, D_800D2F7F, g_BattleCommandCellPanelSprites);
    g_BattleGraphicsWork->pPacketPrims->cellPanelQuads[g_BattlePrimStartIndex[0]].clut =
        D_800D2F7D != 0 ? g_SystemPalette2 : g_SystemPalette1;
    BattleDrawSlotNumberDigits(arg0);
    BattleDrawSpritePackage(0x71, (u8 *)g_BattleGraphicsWork->pPacketPrims->cellFrameQuads, 0x118, 0xD1);
    g_BattleGraphicsWork->pPacketPrims->numberPrimStart = ((u8 *)g_BattlePrimStartIndex)[0];
}
