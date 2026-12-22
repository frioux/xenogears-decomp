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

// One actor's block of the per-actor action-row table g_BattleGearActionRows: 42 rows per
// actor (BattleRow, 0x28 bytes, actor.h), of which this unit reads flags (+0x0) and
// fuelCost (+0x24) of the four rows at +0x25. The offset stays an integer:
// indexing a BattleRow array makes gcc form the actor term (slot * 0x690) before the
// row term and reach both fields off one base register (464 bytes against retail's
// 468, 87.56%), where retail forms the row term first and re-forms the symbol for
// each read.
// The commands a slot can be given, one per status condition BattleTryUseSlotCommand
// gates on it: statusMasks, codes and costs hold one entry each, the menu's cursor
// walks all of them, and a slot's text index maps to the first of its command codes.
extern u8 g_BattleGearActionRows[];
extern u8 g_BattleGearRowFuelCosts[];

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
extern u8 *g_BattleItemDescStringTable;
extern BattleGraphicsWork *g_BattleGraphicsWork;
#define BATTLE_GRAPHICS_BYTES ((u8 *)g_BattleGraphicsWork)
extern u8 *g_BattleCommandQueue;
extern s32 g_BattlePrimStartIndex[];

extern BattleWork *g_BattleDisplayState;
extern BattleSlotGraphics *g_BattleSlotGraphics[];
extern BattleSlotRect *g_BattleSlotRects[];
extern u16 g_SystemPalette1;
extern u16 g_SystemPalette2;
extern u8 g_BattleCommandCellPanelSprites[];

extern s32 BattleUpdateFrame(void);
extern u_int HeapFree(void* pMem);
extern void BattleBuildMenuColumnFrame(s32, s32, s32, s32, u8);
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
extern void BattleLayoutSlotGraphics(s32, u16, u16, u16, u16);
extern void BattleDrawSpriteQuad(u8, s32, s32, s32, u16);
extern void BattleBuildTileRow0Prims(u8, s32, s32, u16);
extern void BattleBuildTileRow1Prims(u8, s32, s32, u16, s32);
extern void BattleBuildTileRow2Prims(u8, s32, s32, u16);
extern void BattleBuildTileRow3Prims(u8, s32, s32, s32, u16);
extern void BattleDrawItemTitle(u8, u8);
extern void BattleDrawCommandCellIcons(u8 column, u8 cellRow);
extern void BattleDrawMenuEntryString(u8, u8);
extern void *g_BattleSpriteArchive;
extern u8 g_BattleDisplayMode;
extern void BattleSetPrimGrey80BlendModeFromGlobal(POLY_FT4 *);
extern s32 func_800263E4(void *, s32, void *, s32, s16, s16, s32, s32, s32);
// g_BattleSlotDisabledCommands and g_BattleSlotFuels are two bases of the same per-slot table (stride
// 0x170, actor.h's BattleTableEntry): the status mask sits at +0 of the g_BattleSlotDisabledCommands
// base and the slot's counter at +0 of the g_BattleSlotFuels base, 0x62 bytes later.
extern BattleTableEntry g_BattleSlotDisabledCommands[];
extern BattleTableEntry g_BattleSlotFuels[];
extern u8 g_BattleActorCharIds[];
extern u16 BattleMaskHasStatusBit(u16, u8);
extern u8 BattleRunTargetSlotSelection(u16 arg0, u8 arg1, u8 arg2);
extern void BattleClearPrimFlagsThreeSlots(u8);
extern void BattleSetPrimFlagsThreeSlots(u8);
extern void BattlePlaySoundIfEnabled(u8);
extern void BattleSetPolyFT4Rect(POLY_FT4 *, s16, s16, u8, u8, s16, s16);
extern u8 g_BattleSlotGearIds[];
extern u8 g_BattleMenuEvent;
extern void BattleFreePacketPrimitives(void);
extern void BattleHidePulseTriangles(void);
extern void BattleFreeSlotBuffers(u8);
extern void BattleDrawSlotCommandDetail(u8, u8);
extern void BattleStepAnimatedCursorPrim(s32, s32, s32 *, u8 *);
extern void BattleDrawSlotCommandList(u8, u8 *, u16 *);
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
extern u8 g_BattleCommandCellUsesSecondHalf[]; // the second 16-entry half of g_BattleCommandCellUses
extern u_long *g_BattleDigitImageBuffers[];
// a second name for the buffers: with one, the digit loads do not match
extern u_long *g_BattleDigitImageBuffersAlt[] __asm__("g_BattleDigitImageBuffers");
extern u_long *g_BattleTextWorkspace;
extern void BattleAllocPacketPrimitives(void);
extern void BattleLoadActionRowGraphics(void);
extern void *GetItemName(s32);

// One 0x170-byte battle slot row (g_BattleSlotBlockFlags): the mp and maxMp the menu draws
// as digit pairs. battle/main/misc15 declares the same 0x170-byte row.
typedef struct {
    /* 0x000 */ u8 unk0[0x1C];
    /* 0x01C */ u16 mp;
    /* 0x01E */ u16 maxMp;
    /* 0x020 */ u8 unk20[0x150];
} BattleSlotCommandRow; // Size: 0x170
extern BattleSlotCommandRow g_BattleSlotBlockFlags[];

// One row of the command table g_BattleCommandEntries; the flags word picks the icon
// the cell draws (battle/main/misc15 declares the same 0x10-byte row).
typedef struct {
    /* 0x0 */ u16 flags;
    /* 0x2 */ u8 pad2[0xE];
} BattleCommandEntry; // Size: 0x10
extern BattleCommandEntry g_BattleCommandEntries[];
// Per-row icon sprite coordinates and palette picker, indexed by the row times four.
extern u8 g_BattleActionRowIconAltPalettes[];
extern u8 g_BattleActionRowIconUs[];
extern u8 g_BattleActionRowIconVs[];
extern u8 g_BattleActionRowIconSprites[];
extern u16 g_BattleCommandBitMasks[];

u8 BattleTryUseSlotCommand(u8 slot, u8 command) {
    u16 statusMasks[BATTLE_SLOT_COMMAND_COUNT];
    u8 denied;
    u8 used;
    s32 rowOffset;
    u16 cost;
    u16 fuel;
    u16 rowFlags;

    statusMasks[0] = g_BattleCommandBitMasks[13];
    statusMasks[1] = g_BattleCommandBitMasks[14];
    statusMasks[2] = g_BattleCommandBitMasks[15];
    statusMasks[3] = g_BattleCommandBitMasks[3];
    used = 0;
    denied = 1;
    rowOffset = (command + BATTLE_ACTION_ROW_FIRST) * sizeof(BattleRow) + slot * BATTLE_GEAR_ROW_STRIDE;
    cost = *(u16 *)(g_BattleGearActionRows + rowOffset + 0x24); // row's fuelCost
    fuel = g_BattleSlotFuels[slot].flags;
    rowFlags = *(u16 *)(g_BattleGearActionRows + rowOffset); // row's flags
    if (fuel >= cost &&
        BattleMaskHasStatusBit((u16)g_GameState.conditionRows[g_BattleActorCharIds[slot]].statusFlags, command) != 0 &&
        (g_BattleSlotDisabledCommands[slot].flags & statusMasks[command]) == 0) {
        BattleClearPrimFlagsThreeSlots(1);
        g_BattleDisplayState->pulseTriangleActive = 1;
        if (BattleRunTargetSlotSelection(rowFlags, slot, 0) != 0) {
            g_BattleSlotFuels[slot].flags -= cost;
            used = 1;
        } else {
            g_BattleDisplayState->pulseTriangleActive = 0;
            BattleSetPrimFlagsThreeSlots(slot);
        }
        denied = 0;
    }
    if (denied != 0) {
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
    }
    return used;
}
// Runs the slot-command cursor menu: fills each action row's code/cost from the
// slot's status, builds the four status rows, then loops on g_BattleMenuEvent until
// the player confirms or cancels, moving the cursor and starting the chosen command.
// Load-bearing spellings (each measured): `firstRow` is a local so the row biv starts
// at retail's 0x5C8 and the read is based on g_BattleGearRowFuelCosts (g_BattleGearActionRows + 0x24);
// the step call is a plain statement, not a do/while(0), which is what puts `cursor`
// in $s3 and the codes walk in $s2.
u8 BattleRunSlotCommandMenu(u8 slot) {
    u8 codes[BATTLE_SLOT_COMMAND_COUNT];
    u16 costs[BATTLE_SLOT_COMMAND_COUNT];
    u16 statusMasks[BATTLE_SLOT_COMMAND_COUNT];
    s32 cursorFrame;
    u8 cursorTimer;
    s32 lastCursor;
    s32 firstRow;
    u8 commandCount;
    u8 result;
    s32 cursor;
    s32 i;

    cursor = 0;
    lastCursor = 0xFF;
    result = 2;
    statusMasks[0] = g_BattleCommandBitMasks[13];
    statusMasks[1] = g_BattleCommandBitMasks[14];
    statusMasks[2] = g_BattleCommandBitMasks[15];
    statusMasks[3] = g_BattleCommandBitMasks[3];
    cursorFrame = 4;
    cursorTimer = 0;
    for (i = 0; i < BATTLE_SLOT_COMMAND_COUNT; i++) {
        codes[i] = 0xFF;
        costs[i] = 0;
    }
    for (i = 0; i < (commandCount = BATTLE_SLOT_COMMAND_COUNT); i++) {
        if (BattleMaskHasStatusBit((u16)g_GameState.conditionRows[g_BattleActorCharIds[slot]].statusFlags, i) != 0 &&
            (g_BattleSlotDisabledCommands[slot].flags & statusMasks[i]) == 0) {
            codes[i] = g_BattleSlotGearIds[slot * 0x170] * BATTLE_SLOT_COMMAND_COUNT + i;
            firstRow = BATTLE_ACTION_ROW_FIRST;
            costs[i] = *(u16 *)((u8 *)g_BattleGearRowFuelCosts + (firstRow + i) * sizeof(BattleRow) + slot * BATTLE_GEAR_ROW_STRIDE);
        }
    }
    g_BattleDisplayState->primListsPending = 0;
    BattleInitSlotGraphics(0, 0x74, 0xA0, 0xAC, 0x38, 0, 1);
    BattleInitSlotGraphics(1, 0x84, 0x4C, 0x9C, 0x50, 0, 1);
    BattleInitSlotGraphics(2, 0x1C, 0xA0, 0x50, 0x18, 0, 1);
    BattleDrawSlotCommandList(slot, codes, costs);
    BattleInitPulseTrianglePrims();
    while (result == 2) {
        if (cursor != lastCursor) {
            BattleDrawSlotCommandDetail(slot, cursor);
            lastCursor = cursor;
        }
        BattleStepAnimatedCursorPrim(0x8C, cursor * 0x10 + 0x58, &cursorFrame, &cursorTimer);
        BattleUpdateFrame();
        switch (g_BattleMenuEvent) {
        case 5:
            result = 0;
            break;
        case 4:
            if (BattleTryUseSlotCommand(slot, cursor) != 0) {
                result = 1;
                g_BattleCommandQueue[0x2E6] = cursor + 0x10;
            }
            break;
        case 1:
            cursor++;
            if (cursor >= commandCount) {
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
    BattleClearPrimFlagsThreeSlots(result);
    BattleFreePacketPrimitives();
    BattleHidePulseTriangles();
    BattleFreeSlotBuffers(0);
    BattleFreeSlotBuffers(1);
    BattleFreeSlotBuffers(2);
    return result;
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
void BattleFadeTilePrimLists(void) {
    u8 stillLit;
    s32 j;
    s32 i;

    stillLit = 0;
    for (j = 0; j < BATTLE_TILE_PRIM_LIST_COUNT; j++) {
        if (g_BattleDisplayState->packageCounts[j] != 0) {
            for (i = 0; i < g_BattleDisplayState->packageCounts[j] * BATTLE_SPRITE_PACKAGE_PRIM_COUNT; i += BATTLE_SPRITE_PACKAGE_PRIM_COUNT) {
                u8 color;

                SetSemiTrans(&((BattleTilePrimList *)(BATTLE_GRAPHICS_BYTES + BATTLE_TILE_PRIM_LIST_BASE +
                                                     j * BATTLE_TILE_PRIM_LIST_STRIDE))->prims[i + g_BattleDisplayState->primStart], 1);
                SetShadeTex(&((BattleTilePrimList *)(BATTLE_GRAPHICS_BYTES + BATTLE_TILE_PRIM_LIST_BASE +
                                                    j * BATTLE_TILE_PRIM_LIST_STRIDE))->prims[i + g_BattleDisplayState->primStart], 0);
                ((POLY_FT4 *)(j * BATTLE_TILE_PRIM_LIST_STRIDE + (i + g_BattleDisplayState->primStart) * sizeof(POLY_FT4) +
                              BATTLE_GRAPHICS_BYTES + BATTLE_TILE_PRIM_LIST_BASE))->tpage |= 0x20;
                color = ((POLY_FT4 *)(j * BATTLE_TILE_PRIM_LIST_STRIDE + (i + g_BattleDisplayState->primStart) * sizeof(POLY_FT4) +
                                  BATTLE_GRAPHICS_BYTES + BATTLE_TILE_PRIM_LIST_BASE))->r0;
                if (color != 0) {
                    stillLit = 1;
                    ((POLY_FT4 *)(BATTLE_GRAPHICS_BYTES + j * BATTLE_TILE_PRIM_LIST_STRIDE + BATTLE_TILE_PRIM_LIST_BASE +
                                  (i + g_BattleDisplayState->primStart) * sizeof(POLY_FT4)))->r0 = color - (*(u8 *)(g_BattleCommandQueue + 0x2E0) << 4);
                    ((POLY_FT4 *)(BATTLE_GRAPHICS_BYTES + j * BATTLE_TILE_PRIM_LIST_STRIDE + BATTLE_TILE_PRIM_LIST_BASE +
                                  (i + g_BattleDisplayState->primStart) * sizeof(POLY_FT4)))->g0 = color - (*(u8 *)(g_BattleCommandQueue + 0x2E0) << 4);
                    ((POLY_FT4 *)(BATTLE_GRAPHICS_BYTES + j * BATTLE_TILE_PRIM_LIST_STRIDE + BATTLE_TILE_PRIM_LIST_BASE +
                                  (i + g_BattleDisplayState->primStart) * sizeof(POLY_FT4)))->b0 = color - (*(u8 *)(g_BattleCommandQueue + 0x2E0) << 4);
                }
            }
        }
    }
    if (stillLit == 0) {
        g_BattleDisplayState->primListsPending = 0;
    }
}

// A command's tile list: four halfwords per tile (command, x, y, shade), 0xFFFF in the command
// ending the list. A command of 0x4000 and above names a byte of the slot's queue row instead of a
// sprite; the shade is the grey the prims get, 0x2000 and above gating it on a command flag.
#define BATTLE_TILE_RECORD_SIZE 4
extern u16 *g_BattleMenuTileLists[];

// What a page draws: per prim list, which of the two lists (0xFF for none) and which tile list.
typedef struct {
    /* 0x0 */ u8 lists[2];
    /* 0x2 */ u8 codes[2];
} BattleTilePage; // Size: 0x4
extern BattleTilePage *g_BattleMenuPages[];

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

s32 BattleBuildMenuPagePrims(u8 slot, u8 page, u8 colorShift) {
    u16 primLists[2];
    u8 tileListIds[2];
    s32 command;
    u32 spriteId;
    s32 shade;
    s32 i;
    s32 offset;
    s32 firstPrim;
    s32 j;

    if (colorShift != 0) {
        BattleFadeTilePrimLists();
        return g_BattleDisplayState->primStart;
    }
    for (i = 0; i < 2; i++) {
        primLists[i] = g_BattleMenuPages[page]->lists[i];
        tileListIds[i] = g_BattleMenuPages[page]->codes[i];
        g_BattleDisplayState->packageCounts[i] = 0;
    }
    for (i = 0; i < 2; i++) {
        if (primLists[i] == 0xFF) {
            break;
        }
        offset = 0;
        while ((command = g_BattleMenuTileLists[tileListIds[i]][offset]) != 0xFFFF) {
            if (command >= 0x4000) {
                ((BattleTileQueue *)g_BattleCommandQueue)->drawnGlyphs[command & 3] = ((BattleTileQueue *)g_BattleCommandQueue)->rows[slot].glyphs[command & 0xFF];
                spriteId = ((BattleTileQueue *)g_BattleCommandQueue)->rows[slot].glyphs[command & 0xFF];
                if (spriteId == 0xFF) {
                    offset += BATTLE_TILE_RECORD_SIZE;
                    continue;
                }
            } else {
                spriteId = command;
            }
            firstPrim = g_BattleDisplayState->packageCounts[primLists[i]] * 2;
            g_BattleDisplayState->packageCounts[primLists[i]] += BattleDrawSpritePackage(
                spriteId,
                (u8 *)&BATTLE_TILE_PRIM_LISTS[primLists[i]].prims[g_BattleDisplayState->packageCounts[primLists[i]] * BATTLE_SPRITE_PACKAGE_PRIM_COUNT],
                g_BattleMenuTileLists[tileListIds[i]][offset + 1], g_BattleMenuTileLists[tileListIds[i]][offset + 2]);
            shade = (g_BattleMenuTileLists[tileListIds[i]][offset + 3] & 0xFF) >> 1;
            if (g_BattleMenuTileLists[tileListIds[i]][offset + 3] >= 0x2000) {
                shade = 0x10;
                if (((BattleTileQueue *)g_BattleCommandQueue)->rows[slot].commandDisabled[g_BattleMenuTileLists[tileListIds[i]][offset + 3] & 0xF] == 0) {
                    shade = (g_BattleMenuTileLists[tileListIds[i]][offset + 3] & 0xF0) >> 1;
                }
            }
            if (shade != 0) {
                for (j = firstPrim; j < g_BattleDisplayState->packageCounts[primLists[i]] * 2; j += 2) {
                    SetSemiTrans(&BATTLE_TILE_PRIM_LISTS[primLists[i]].prims[j + g_BattlePrimStartIndex[0]], 1);
                    SetShadeTex(&BATTLE_TILE_PRIM_LISTS[primLists[i]].prims[j + g_BattlePrimStartIndex[0]], 0);
                    setRGB0(&BATTLE_TILE_PRIM_LISTS[primLists[i]].prims[j + g_BattlePrimStartIndex[0]], shade, shade, shade);
                    BATTLE_TILE_PRIM_LISTS[primLists[i]].prims[j + g_BattlePrimStartIndex[0]].tpage |= 0x20;
                }
            } else {
                for (j = firstPrim; j < g_BattleDisplayState->packageCounts[primLists[i]] * 2; j += 2) {
                    setRGB0(&BATTLE_TILE_PRIM_LISTS[primLists[i]].prims[j + g_BattlePrimStartIndex[0]], 0x80, 0x80, 0x80);
                }
            }
            offset += BATTLE_TILE_RECORD_SIZE;
        }
    }
    return g_BattlePrimStartIndex[0];
}

// The per-slot draw block is a raw POLY_FT4 pool (0x28 stride) that
// BattleDrawSpriteQuad appends 0x50-byte sprite packages to; BattleSlotGraphics
// names the prims inside it, so the two views of the pool base are cast from it.
// The prim view is formed inside the loop on purpose: hoisting it above the four
// package calls gives it a second register to keep alive across them.
void BattleDrawSpriteQuad(u8 slot, s32 x, s32 y, s32 width, u16 height) {
    u8 spriteIds[BATTLE_SPRITE_PACKAGE_COUNT];
    BattleSlotGraphics *pGraphics;
    BattleSpritePackage *pPackage;
    POLY_FT4 *pPrims;
    s16 dx;
    s16 dy;
    s32 i;

    pGraphics = g_BattleSlotGraphics[slot];
    if (g_BattleDisplayMode != 0) {
        spriteIds[0] = 0x4A;
        spriteIds[1] = 0x4C;
        spriteIds[2] = 0x4F;
        spriteIds[3] = 0x51;
    } else {
        spriteIds[0] = 0xF0;
        spriteIds[1] = 0xF2;
        spriteIds[2] = 0xF5;
        spriteIds[3] = 0xF7;
    }
    pGraphics->packageCount = 0;
    pPackage = (BattleSpritePackage *)pGraphics->primBuffer;
    pGraphics->packageCount = BattleDrawSpritePackage(spriteIds[0], (u8 *)&pPackage[pGraphics->packageCount], (s16)x, (s16)y) + pGraphics->packageCount;
    dy = y; // the sum must go through dy: dy + height keeps retail's addu operand order
    dx = x + width - 8;
    pGraphics->packageCount = BattleDrawSpritePackage(spriteIds[1], (u8 *)&pPackage[pGraphics->packageCount], dx, (s16)dy) + pGraphics->packageCount;
    dy = (s16)(dy + height - 8);
    pGraphics->packageCount = BattleDrawSpritePackage(spriteIds[2], (u8 *)&pPackage[pGraphics->packageCount], (s16)x, dy) + pGraphics->packageCount;
    pGraphics->packageCount = BattleDrawSpritePackage(spriteIds[3], (u8 *)&pPackage[pGraphics->packageCount], dx, dy) + pGraphics->packageCount;
    for (i = 0; i < BATTLE_SPRITE_PACKAGE_COUNT; i++) {
        pPrims = (POLY_FT4 *)pGraphics->primBuffer;
        BattleSetPrimGrey80BlendModeFromGlobal(&pPrims[i * BATTLE_SPRITE_PACKAGE_PRIM_COUNT + g_BattlePrimStartIndex[0]]);
    }
}

// Fills tile row 0's two greyscale quads at the slot's current prim index (the corners of
// both, then the texcoords of both), then sets their blend mode. The row runs from 8 pixels
// above boxY to 8 below, each quad half of width - 16 wide.
void BattleBuildTileRow0Prims(u8 slot, s32 boxX, s32 boxY, u16 width) {
    BattleSlotGraphics *pGraphics;
    s32 x;
    s32 y;
    s32 mid;
    s32 i;

    pGraphics = g_BattleSlotGraphics[slot];
    x = boxX + 8;
    setXY4(&pGraphics->tilePrims[0][g_BattlePrimStartIndex[0]],
           x, y = boxY + 0xFFF8,
           mid = x + (width - 16) / 2, y,
           x, boxY + 8,
           mid, boxY + 8);
    setXY4(&pGraphics->tilePrims[0][g_BattlePrimStartIndex[0] + 2],
           mid, y,
           mid + (width - 16) / 2, y,
           mid, boxY + 8,
           mid + (width - 16) / 2, boxY + 8);
    setUVWH(&pGraphics->tilePrims[0][g_BattlePrimStartIndex[0]], ((BATTLE_GRAPHICS_BYTES[BATTLE_TILE_SOURCE_BASE] & 0x3F) << 1),
            BATTLE_GRAPHICS_BYTES[BATTLE_TILE_SOURCE_BASE + BATTLE_TILE_SOURCE_V], 7, 16);
    setUVWH(&pGraphics->tilePrims[0][g_BattlePrimStartIndex[0] + 2], ((BATTLE_GRAPHICS_BYTES[BATTLE_TILE_SOURCE_BASE] & 0x3F) << 1),
            BATTLE_GRAPHICS_BYTES[BATTLE_TILE_SOURCE_BASE + BATTLE_TILE_SOURCE_V], 7, 16);
    for (i = 0; i < BATTLE_TILE_QUAD_COUNT; i++) {
        BattleSetPrimGrey80BlendModeFromGlobal(&pGraphics->tilePrims[0][g_BattlePrimStartIndex[0] + i * 2]);
    }
}

// Builds the two greyscale quads of tile row 1, the bottom edge of a box `height` tall.
void BattleBuildTileRow1Prims(u8 slot, s32 boxX, s32 boxY, u16 width, s32 height) {
    BattleSlotGraphics *pGraphics;
    s32 left;
    s32 bottom;
    s32 right;
    s32 i;

    pGraphics = g_BattleSlotGraphics[slot];
    left = boxX + 8;
    setXY4(&pGraphics->tilePrims[1][g_BattlePrimStartIndex[0]],
           left, bottom = boxY + height - 8,
           right = left + (width - 16) / 2, bottom,
           left, boxY + height + 8,
           right, boxY + height + 8);
    setXY4(&pGraphics->tilePrims[1][g_BattlePrimStartIndex[0] + 2],
           right, bottom,
           right + (width - 16) / 2, bottom,
           right, boxY + height + 8,
           right + (width - 16) / 2, boxY + height + 8);
    setUVWH(&pGraphics->tilePrims[1][g_BattlePrimStartIndex[0]], ((BATTLE_GRAPHICS_BYTES[BATTLE_TILE_SOURCE_BASE + BATTLE_TILE_SOURCE_STRIDE] & 0x3F) << 1) - 8,
            BATTLE_GRAPHICS_BYTES[BATTLE_TILE_SOURCE_BASE + BATTLE_TILE_SOURCE_STRIDE + BATTLE_TILE_SOURCE_V], 7, 16);
    setUVWH(&pGraphics->tilePrims[1][g_BattlePrimStartIndex[0] + 2], ((BATTLE_GRAPHICS_BYTES[BATTLE_TILE_SOURCE_BASE + BATTLE_TILE_SOURCE_STRIDE] & 0x3F) << 1) - 8,
            BATTLE_GRAPHICS_BYTES[BATTLE_TILE_SOURCE_BASE + BATTLE_TILE_SOURCE_STRIDE + BATTLE_TILE_SOURCE_V], 7, 16);
    for (i = 0; i < BATTLE_TILE_QUAD_COUNT; i++) {
        BattleSetPrimGrey80BlendModeFromGlobal(&pGraphics->tilePrims[1][g_BattlePrimStartIndex[0] + i * 2]);
    }
}

// Builds the two greyscale quads of tile row 2, the left edge of a box `height` tall.
void BattleBuildTileRow2Prims(u8 slot, s32 boxX, s32 boxY, u16 height) {
    BattleSlotGraphics *pGraphics;
    s32 left;
    s32 top;
    s32 i;

    pGraphics = g_BattleSlotGraphics[slot];
    setXY4(&pGraphics->tilePrims[2][g_BattlePrimStartIndex[0]],
           left = boxX + 0xFFF8, top = boxY + 8,
           boxX + 8, top,
           left, top + (height - 16) / 2,
           boxX + 8, top + (height - 16) / 2);
    setXY4(&pGraphics->tilePrims[2][g_BattlePrimStartIndex[0] + 2],
           left, top + (height - 16) / 2,
           boxX + 8, top + (height - 16) / 2,
           left, top + (height - 16) / 2 + (height - 16) / 2,
           boxX + 8, top + (height - 16) / 2 + (height - 16) / 2);
    setUVWH(&pGraphics->tilePrims[2][g_BattlePrimStartIndex[0]], ((BATTLE_GRAPHICS_BYTES[BATTLE_TILE_SOURCE_BASE + 2 * BATTLE_TILE_SOURCE_STRIDE] & 0x3F) << 1) + 14,
            BATTLE_GRAPHICS_BYTES[BATTLE_TILE_SOURCE_BASE + 2 * BATTLE_TILE_SOURCE_STRIDE + BATTLE_TILE_SOURCE_V], 16, 7);
    setUVWH(&pGraphics->tilePrims[2][g_BattlePrimStartIndex[0] + 2], ((BATTLE_GRAPHICS_BYTES[BATTLE_TILE_SOURCE_BASE + 2 * BATTLE_TILE_SOURCE_STRIDE] & 0x3F) << 1) + 14,
            BATTLE_GRAPHICS_BYTES[BATTLE_TILE_SOURCE_BASE + 2 * BATTLE_TILE_SOURCE_STRIDE + BATTLE_TILE_SOURCE_V], 16, 7);
    for (i = 0; i < BATTLE_TILE_QUAD_COUNT; i++) {
        BattleSetPrimGrey80BlendModeFromGlobal(&pGraphics->tilePrims[2][g_BattlePrimStartIndex[0] + i * 2]);
    }
}

// Builds the two greyscale quads of tile row 3, the row shifted to the right end of
// boxX..boxX + width (the box's right edge).
void BattleBuildTileRow3Prims(u8 slot, s32 boxX, s32 boxY, s32 width, u16 height) {
    BattleSlotGraphics *pGraphics;
    s32 centre;
    s32 left;
    s32 top;
    s32 half;
    s32 i;

    pGraphics = g_BattleSlotGraphics[slot];
    centre = boxX + width;
    setXY4(&pGraphics->tilePrims[3][g_BattlePrimStartIndex[0]],
           left = centre - 8, top = boxY + 8,
           centre + 8, top,
           left, top + (half = (height - 16) / 2),
           centre + 8, top + half);
    setXY4(&pGraphics->tilePrims[3][g_BattlePrimStartIndex[0] + 2],
           left, top + half,
           centre + 8, top + half,
           left, top + half + half,
           centre + 8, top + half + half);
    setUVWH(&pGraphics->tilePrims[3][g_BattlePrimStartIndex[0]], ((BATTLE_GRAPHICS_BYTES[BATTLE_TILE_SOURCE_BASE + 3 * BATTLE_TILE_SOURCE_STRIDE] & 0x3F) << 1) + 14,
            BATTLE_GRAPHICS_BYTES[BATTLE_TILE_SOURCE_BASE + 3 * BATTLE_TILE_SOURCE_STRIDE + BATTLE_TILE_SOURCE_V], 16, 7);
    setUVWH(&pGraphics->tilePrims[3][g_BattlePrimStartIndex[0] + 2], ((BATTLE_GRAPHICS_BYTES[BATTLE_TILE_SOURCE_BASE + 3 * BATTLE_TILE_SOURCE_STRIDE] & 0x3F) << 1) + 14,
            BATTLE_GRAPHICS_BYTES[BATTLE_TILE_SOURCE_BASE + 3 * BATTLE_TILE_SOURCE_STRIDE + BATTLE_TILE_SOURCE_V], 16, 7);
    for (i = 0; i < BATTLE_TILE_QUAD_COUNT; i++) {
        BattleSetPrimGrey80BlendModeFromGlobal(&pGraphics->tilePrims[3][g_BattlePrimStartIndex[0] + i * 2]);
    }
}

// Lays out a slot's draw block: the two gouraud quads, the sprite packages and the four tile rows.
void BattleLayoutSlotGraphics(s32 slot, u16 x, u16 y, u16 width, u16 height) {
    BattleSlotGraphics *pGraphics;
    u8 index;

    index = slot;
    pGraphics = g_BattleSlotGraphics[index];
    g_BattleDisplayState->primFlags[index] = 0;
    setXYWH(&pGraphics->prims[g_BattlePrimStartIndex[0]], x, y, width, height);
    BattleDrawSpriteQuad(index, x, y, width, height);
    BattleBuildTileRow0Prims(index, x, y, width);
    BattleBuildTileRow1Prims(index, x, y, width, height);
    BattleBuildTileRow2Prims(index, x, y, height);
    BattleBuildTileRow3Prims(index, x, y, width, height);
    pGraphics->packagePrimStart = *(u8 *)&g_BattlePrimStartIndex[0];
    g_BattleDisplayState->primFlags[index] = 1;
}

// Allocates a slot's draw block and rect list on first use, then either fills the
// rect list from the four coordinates and marks the slot dirty (expand) or hands
// them to BattleLayoutSlotGraphics and advances the frame (updateFrame).
void BattleInitSlotGraphics(s32 slotIndex, s32 x, s32 y, s32 width, u16 height, u8 expand, u8 updateFrame) {
    u16 slot;
    u8 index;
    BattleSlotRect *pRect;
    void *pBlock;

    slot = slotIndex;
    index = slot; // two steps: the u16 copy is what puts slotIndex in s2, the u8 index in s1
    if (g_BattleDisplayState->primFlags[index] == 0) {
        pBlock = BattleAllocHeapBlock(sizeof(BattleSlotGraphics), 0);
        g_BattleSlotGraphics[index] = pBlock;
        bzero(pBlock, sizeof(BattleSlotGraphics));
        pBlock = BattleAllocHeapBlock(sizeof(BattleSlotRect), 0);
        g_BattleSlotRects[index] = pBlock;
        bzero(pBlock, sizeof(BattleSlotRect));
        BattleInitSlotPrims(index);
    }
    if (expand != 0) {
        pRect = g_BattleSlotRects[index];
        pRect->slot = slotIndex;
        pRect->x = x;
        pRect->y = y;
        pRect->targetW = width;
        pRect->targetH = height;
        pRect->w = 0;
        pRect->h = 0;
        g_BattleDisplayState->rectExpandDone[index] = 0;
        g_BattleDisplayState->rectExpandActive[index] = 1;
    } else {
        BattleLayoutSlotGraphics(index, x, y, width, height);
        if (updateFrame != 0) {
            BattleUpdateFrame();
        }
    }
}

void BattleFreeSlotBuffers(u8 slot) {
    g_BattleDisplayState->primFlags[slot] = 0;
    g_BattleDisplayState->rectExpandActive[slot] = 0;
    BattleUpdateFrame();
    HeapFree(g_BattleSlotGraphics[slot]);
    HeapFree(g_BattleSlotRects[slot]);
}

/* Retail reloads each clamp field inside the arm (the compare operands are dead across
   the branch).
   Load-bearing: the >= polarity, and the base-first spelling `*(pFlags + i + 0xB8)`
   (an array subscript emits the addu index-first, -0.25%). */
void BattleExpandSlotRects(void) {
    BattleSlotRect *pRect;
    u8 *pFlags;
    u8 doneCount;
    u16 x;
    u16 y;
    s32 i;

    for (i = 0; i < 7; i++) {
        pFlags = (u8 *)g_BattleDisplayState;
        pRect = g_BattleSlotRects[i];
        if (*(pFlags + i + 0xB8) == 0) {
            continue;
        }
        if (*(pFlags + i + 0xBF) != 0) {
            continue;
        }
        doneCount = 0;
        if (pRect->w + 0x20 >= pRect->targetW) {
            pRect->w = pRect->targetW;
            doneCount++;
        } else {
            pRect->w += 0x20;
        }
        if (pRect->h + 0x20 >= pRect->targetH) {
            pRect->h = pRect->targetH;
            doneCount++;
        } else {
            pRect->h += 0x20;
        }
        if (doneCount == 2) {
            *((u8 *)g_BattleDisplayState + i + 0xBF) = 1;
        }
        x = pRect->x + (pRect->targetW >> 1) - (pRect->w >> 1);
        y = pRect->y + (pRect->targetH >> 1) - (pRect->h >> 1);
        BattleLayoutSlotGraphics(pRect->slot, x, y, pRect->w, pRect->h);
    }
}

// Builds the menu column's sprite packages: rowCount images one above the other, the closing image
// and one full-scale image under them.
void BattleBuildMenuColumnFrame(s32 columnX, s32 topCapY, s32 bottomCapY, s32 bodyY, u8 rowCount) {
    s32 i;
    s16 x;
    s16 topY;
    s16 bottomY;
    s16 rowY;

    g_BattleDisplayState->menuColumnPackageCount = 0;
    x = columnX;
    topY = topCapY;
    bottomY = bottomCapY;
    rowY = bodyY;
    for (i = 0; i < rowCount; i++) {
        g_BattleDisplayState->menuColumnPackageCount += BattleDrawSpritePackage(0x65,
            (u8 *)g_BattleGraphicsWork + (g_BattleDisplayState->menuColumnPackageCount * 0x50 + 0x1E68), x, rowY + i * 8);
    }
    g_BattleDisplayState->menuColumnPackageCount += BattleDrawSpritePackage(0x64,
        (u8 *)g_BattleGraphicsWork + (g_BattleDisplayState->menuColumnPackageCount * 0x50 + 0x1E68), x, topY);
    g_BattleDisplayState->menuColumnPackageCount += func_800263E4(g_BattleSpriteArchive, 0x64,
        (u8 *)g_BattleGraphicsWork + (g_BattleDisplayState->menuColumnPackageCount * 0x50 + 0x1E68),
        g_BattlePrimStartIndex[0], x, bottomY, 0x1000, 0, 1);
    g_BattleDisplayState->menuColumnPrimStart = g_BattlePrimStartIndex[0];
    g_BattleDisplayState->menuColumnPending = 1;
}

void BattleInitMenuColumnPrims(void) {
    BattleBuildMenuColumnFrame(0x20, 0x5C, 0xCC, 0x60, 0xE);
}

// The two load-bearing spellings, both measured: the digit table is named through two
// gcc objects (an `__asm__`-labelled alias) so loop.c has no loop-invariant table base to
// hoist, and the row store uses an embedded assignment so `bufs + i` forms base-first.
// unusedFrame[8] is the 8 bytes of local retail's frame has at 0xC8 (never read or written).
void BattleBuildCommandGridText(u8 slot, u8 page, u8 loadGraphics) {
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

    if (loadGraphics != 0) {
        BattleAllocPacketPrimitives();
        BattleLoadActionRowGraphics();
        BattleBuildMenuColumnFrame(0x20, 0x5C, 0xCC, 0x60, 0xE);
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
        if (g_BattleCommandCellUsesSecondHalf[i] / 10 != 0) {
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

void BattleDrawColumnSpriteCells(s32 scrollY) {
    s32 i;
    s32 offset;
    s32 ofs;
    s32 count;
    s32 baseY;

    g_BattleDisplayState->spriteColumnPackageCount = 0;
    i = 0;
    offset = 0x68;
next:
    baseY = scrollY - 4;
    ofs = g_BattleDisplayState->spriteColumnPackageCount * 0x50;
    ofs += 0xBA8;
    count = BattleDrawSpritePackage(0x66, (u8 *)(ofs + (s32)g_BattleGraphicsWork), 0x20, offset + baseY);
    g_BattleDisplayState->spriteColumnPackageCount = count + g_BattleDisplayState->spriteColumnPackageCount;
    offset += 8;
    i++;
    if (i < 9) {
        goto next;
    }
    g_BattleDisplayState->spriteColumnPrimStart = *(u8 *)&g_BattlePrimStartIndex;
    g_BattleDisplayState->spriteColumnPending = 1;
}

void BattleDrawItemTitle(u8 column, u8 row) {
    s32 cell;
    s32 digitU;
    s32 u;
    s32 v;

    cell = row * 2 + column;
    digitU = 0;
    if (cell >= 0x11) {
        cell -= 0x10;
        digitU = 0x10;
        g_BattleGraphicsWork->pPacketPrims->titleQuads[g_BattlePrimStartIndex[0]].clut = g_SystemPalette2;
    } else {
        g_BattleGraphicsWork->pPacketPrims->titleQuads[g_BattlePrimStartIndex[0]].clut = g_SystemPalette1;
    }
    v = cell / 2 * 13;
    u = cell % 2 * 0x78;
    BattleSetPolyFT4RectH13(&g_BattleGraphicsWork->pPacketPrims->titleQuads[g_BattlePrimStartIndex[0]], 0x18, 0x33, u & 0xF8, v & 0xFF, 0x60);
    BattleSetPolyFT4RectH13(&g_BattleGraphicsWork->pPacketPrims->digitQuads[g_BattlePrimStartIndex[0]], 0x84, 0x33, (cell % 2 << 6 | digitU) & 0xD0, v & 0xFF, 0x10);
}

void BattleDrawCommandCellIcons(u8 column, u8 cellRow) {
    u16 flags;
    s32 row;
    u8 col;

    flags = g_BattleCommandEntries[g_BattleCommandGridIds[cellRow * 2 + column]].flags;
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
                            0xA8, 0x33, g_BattleActionRowIconUs[row * 4], g_BattleActionRowIconVs[row * 4],
                            g_BattleActionRowIconSprites[row * 4]);
    g_BattleGraphicsWork->pPacketPrims->rowIconQuads[g_BattlePrimStartIndex[0]].clut =
        g_BattleActionRowIconAltPalettes[row * 4] != 0 ? g_SystemPalette2 : g_SystemPalette1;
    BattleSetPolyFT4RectH13(&g_BattleGraphicsWork->pPacketPrims->targetIconQuads[g_BattlePrimStartIndex[0]],
                            0xD0, 0x33, g_BattleActionRowIconUs[col * 4], g_BattleActionRowIconVs[col * 4],
                            g_BattleActionRowIconSprites[col * 4]);
    g_BattleGraphicsWork->pPacketPrims->targetIconQuads[g_BattlePrimStartIndex[0]].clut =
        g_BattleActionRowIconAltPalettes[col * 4] != 0 ? g_SystemPalette2 : g_SystemPalette1;
}


void BattleDrawMenuEntryString(u8 column, u8 row) {
    RECT rect;
    u8 *pBuf;
    s32 itemId;
    s32 width;

    itemId = g_BattleCommandGridIds[row * 2 + column];
    pBuf = (u8 *)BattleAllocTextBuffer(BATTLE_MENU_NAME_BUFFER_SIZE);
    bzero(pBuf, MENU_ITEM_DESC_IMAGE_BUFFER_SIZE);
    width = SystemRenderStringEntry(GetStringEntry(g_BattleItemDescStringTable, itemId), pBuf, BATTLE_MENU_NAME_BUFFER_SIZE, 0);
    rect.x = BATTLE_TEXT_TEX_PAGE_X;
    rect.y = 0;
    rect.w = 0x3C;
    rect.h = BATTLE_TEXT_ROW_HEIGHT;
    BattleLoadImageAndSync(&rect, pBuf);
    BattleSetPolyFT4RectH13(&g_BattleGraphicsWork->pPacketPrims->lineQuads[0][g_BattlePrimStartIndex[0]], 0x30, 0x42, 0, 0, width & 0xFF);
    HeapFree(pBuf);
}


void BattleDrawMenuCell(u8 column, u8 row, u8 page) {
    u8 itemId;

    if (page == 0) {
        itemId = g_BattleCommandGridIds[row * 2 + column];
    } else {
        itemId = g_BattleCommandGridAltIds[row * 2 + column];
    }
    g_BattleGraphicsWork->pPacketPrims->labelDrawn = 0;
    BattleDrawItemTitle(column, row);
    if (itemId != 0 && page == 0) {
        BattleDrawMenuEntryString(column, row);
        BattleDrawCommandCellIcons(column, row);
        g_BattleGraphicsWork->pPacketPrims->labelDrawn = 1;
    }
    g_BattleGraphicsWork->pPacketPrims->cellPrimStart = ((u8 *)g_BattlePrimStartIndex)[0];
    g_BattleGraphicsWork->pPacketPrims->cellPending = 1;
}
void BattleDrawItemListText(s32 scrollY) {
    s32 v;
    s32 digitU;

    v = scrollY;
    digitU = 0;
    if (v >= 0x68) {
        v -= 0x68;
        digitU = 0x10;
        g_BattleGraphicsWork->pPacketPrims->textQuads[0][g_BattlePrimStartIndex[0]].clut = g_SystemPalette2;
        g_BattleGraphicsWork->pPacketPrims->textQuads[1][g_BattlePrimStartIndex[0]].clut = g_SystemPalette2;
    } else {
        g_BattleGraphicsWork->pPacketPrims->textQuads[0][g_BattlePrimStartIndex[0]].clut = g_SystemPalette1;
        g_BattleGraphicsWork->pPacketPrims->textQuads[1][g_BattlePrimStartIndex[0]].clut = g_SystemPalette1;
    }
    BattleSetPolyFT4Rect(&g_BattleGraphicsWork->pPacketPrims->textQuads[0][g_BattlePrimStartIndex[0]], 0x30, 0x60, 0, v, 0x60, 0x68);
    BattleSetPolyFT4Rect(&g_BattleGraphicsWork->pPacketPrims->textQuads[1][g_BattlePrimStartIndex[0]], 0xB4, 0x60, 0x78, v, 0x60, 0x68);
    BattleSetPolyFT4Rect(&g_BattleGraphicsWork->pPacketPrims->textQuads[2][g_BattlePrimStartIndex[0]], 0x98, 0x60, digitU, v, 0x10, 0x68);
    BattleSetPolyFT4Rect(&g_BattleGraphicsWork->pPacketPrims->textQuads[3][g_BattlePrimStartIndex[0]], 0x11C, 0x60, digitU | 0x40, v, 0x10, 0x68);
    g_BattleGraphicsWork->pPacketPrims->textPrimStart = g_BattlePrimStartIndex[0];
}

void BattleStepAnimatedCursorPrim(s32 x, s32 y, s32 *pFrame, u8 *pTimer) {
    if (++*pTimer >= BATTLE_CURSOR_STEP_FRAMES) {
        if (--*pFrame < 0) {
            *pFrame = BATTLE_CURSOR_FRAME_MAX;
        }
        *pTimer = 0;
    }
    // The typed field (cursorPackageCount) makes cc1 hoist the prim-index load
    // above this store, which costs retail's load-delay nop (180 bytes -> 172).
    *(s32 *)((u8 *)g_BattleDisplayState + 0x100) =
        BattleDrawSpritePackage(*pFrame + 0xE0, (u8 *)g_BattleGraphicsWork + 0x27C8, x, y);
    g_BattleDisplayState->cursorPrimStart = g_BattlePrimStartIndex[0];
    g_BattleDisplayState->cursorPending = 1;
}
// The two ones-digit blocks keep the digit in the argument expression instead of a named
// local: storing it in the reused u16 local makes local-alloc put the remainder's `subu`
// in the subtrahend's register (`subu v0,a3,v0`) where retail keeps it in place
// (`subu a3,a3,v0`). The `(u16)` casts are retail's `andi 0xffff`.
void BattleDrawSlotMpDigits(u8 slot) {
    u16 glyphU;
    u16 digit;

    digit = g_BattleSlotBlockFlags[slot].mp / 10;
    if (digit != 0) {
        BattleSetPolyFT4RectH13(&g_BattleGraphicsWork->pPacketPrims->numberQuads[0][g_BattlePrimStartIndex[0]],
                                0x104, 0xC6, (digit * BATTLE_STATUS_DIGIT_WIDTH + 0x78) & 0xF8, 0, BATTLE_STATUS_DIGIT_WIDTH);
    }
    BattleSetPolyFT4RectH13(&g_BattleGraphicsWork->pPacketPrims->numberQuads[1][g_BattlePrimStartIndex[0]],
                            0x10C, 0xC6, (u16)((g_BattleSlotBlockFlags[slot].mp % 10) * BATTLE_STATUS_DIGIT_WIDTH + 0x78) & 0xF8, 0, BATTLE_STATUS_DIGIT_WIDTH);
    digit = g_BattleSlotBlockFlags[slot].maxMp / 10;
    if (digit != 0) {
        glyphU = (u16)(digit * BATTLE_STATUS_DIGIT_WIDTH + 0x78);
        BattleSetPolyFT4RectH13(&g_BattleGraphicsWork->pPacketPrims->numberQuads[2][g_BattlePrimStartIndex[0]],
                                0x11C, 0xC6, glyphU & 0xF8, 0, BATTLE_STATUS_DIGIT_WIDTH);
    }
    BattleSetPolyFT4RectH13(&g_BattleGraphicsWork->pPacketPrims->numberQuads[3][g_BattlePrimStartIndex[0]],
                            0x124, 0xC6, (u16)((g_BattleSlotBlockFlags[slot].maxMp % 10) * BATTLE_STATUS_DIGIT_WIDTH + 0x78) & 0xF8, 0, BATTLE_STATUS_DIGIT_WIDTH);
}

void BattleDrawCommandCellFrames(u8 slot) {

    BattleSetPolyFT4RectH13(&g_BattleGraphicsWork->pPacketPrims->cellIconQuads[g_BattlePrimStartIndex[0]],
                            0xA8, 0xA6, g_BattleActionRowIconSprites[0x1A], g_BattleActionRowIconSprites[0x1B], g_BattleActionRowIconSprites[0x18]);
    g_BattleGraphicsWork->pPacketPrims->cellIconQuads[g_BattlePrimStartIndex[0]].clut =
        g_BattleActionRowIconSprites[0x19] != 0 ? g_SystemPalette2 : g_SystemPalette1;
    BattleSetPolyFT4RectH13(&g_BattleGraphicsWork->pPacketPrims->cellPanelQuads[g_BattlePrimStartIndex[0]],
                            0xEC, 0xC6, g_BattleCommandCellPanelSprites[2], g_BattleCommandCellPanelSprites[3], g_BattleCommandCellPanelSprites[0]);
    g_BattleGraphicsWork->pPacketPrims->cellPanelQuads[g_BattlePrimStartIndex[0]].clut =
        g_BattleCommandCellPanelSprites[1] != 0 ? g_SystemPalette2 : g_SystemPalette1;
    BattleDrawSlotMpDigits(slot);
    BattleDrawSpritePackage(0x71, (u8 *)g_BattleGraphicsWork->pPacketPrims->cellFrameQuads, 0x118, 0xD1);
    g_BattleGraphicsWork->pPacketPrims->numberPrimStart = ((u8 *)g_BattlePrimStartIndex)[0];
}
