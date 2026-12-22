#include "common.h"
#include "battle/actor.h"
#include "battle/command_queue.h"
#include "battle/state.h"
#include "main/game.h"
#include "psyq/libgpu.h"
#include "battle/menu.h"
#include "battle/scene.h"
#include "battle/script.h"

// The hp, mp and fuel amounts BattleComputePeriodicLosses fills, in that order
// (battle/main/misc19.c): BattleApplyPeriodicLosses queues one action per
// non-zero entry.
#define BATTLE_EFFECT_AMOUNT_COUNT 3
// The queue's command key: BattleClearCommandKey clears these bytes and
// BattleCheckCommandKeyStatusBit compares them against a command row's.
#define BATTLE_COMMAND_KEY_LENGTH 7
// Command byte of a slot that holds no command: BattleClearCommandKey and
// BattleResetCommandRecords store it, BattleCheckActorCommandAvailable refuses to
// index through it (queued commands are 0xF4-0xFD, see battle/main/misc4.c).
#define BATTLE_COMMAND_NONE 0xFF
// Command id that goes with a slot's action: BattleAdvanceCommandStep writes it into
// g_BattleCommandSlotIds beside the slot mask (battle/main/misc15.c names the same byte).
#define BATTLE_COMMAND_ID_MARK_SLOTS_DONE 0xF3
// Bit of a slot entry's blockFlags that marks the slot's
// command as already queued; BattleAdvanceCommandStep only records its command when set.
#define BATTLE_COMMAND_ROW_FLAG_QUEUED 0x800
// The command slot rows BattleCheckCommandKeyStatusBit walks (g_BattleCommandSlotRows):
// one per key a queued command can match, the found-row ladder below counting down
// from the last of them.
#define BATTLE_COMMAND_SLOT_COUNT 13
// The rows of the 0x48-byte command record table BattleResetCommandRecords clears.
#define BATTLE_COMMAND_RECORD_COUNT 32
// Bytes of one command column's row text buffer: the size BattleAllocTextBuffer is asked for
// each of the three g_BattleSlotTextBuffers.
#define BATTLE_COMMAND_TEXT_BUFFER_SIZE 30
// The text buffers a command column draws through, and the rows each one holds:
// a drawn row picks its buffer with g_BattleSlotTextBuffers[row / BATTLE_TEXT_ROWS_PER_BUFFER].
#define BATTLE_COMMAND_TEXT_BUFFER_COUNT 3
#define BATTLE_TEXT_ROWS_PER_BUFFER 2
// The most steps a linear move takes in one frame: BattleSetupLinearMove rolls
// g_BattleLerpStepsPerFrame from 1 to it.
#define BATTLE_LERP_STEPS_PER_FRAME_MAX 8
// The last step index g_BattleCommandQueue's step counter walks through.
#define BATTLE_COMMAND_STEP_MAX 8
// The battle slots BattleApplyQueuedCommandAmounts steps and how many of them are character slots
// (BattleLeaveSlotArea is called for the rest).
#define BATTLE_ACTIVE_SLOT_COUNT 11
#define BATTLE_CHAR_SLOT_COUNT 3
// The digit sprite ids BattleDrawGearAttackChoiceRow blits as a slot's value, and the id that means
// "this digit is blank".
#define BATTLE_VALUE_DIGIT_COUNT 4
#define BATTLE_VALUE_DIGIT_NONE 0xFF

extern u8 *g_BattleCommandSlotRows[];
extern u8 *g_BattleCommandStatusBytes[];
extern u8 *g_BattleDisplayState;
extern u8 g_BattleAreaOccupancy[];

extern void BattleApplyQueuedCommandAmounts(u8);
extern void BattleRunItemAction(); // called without a prototype
// Some declarations here name an object by this unit's own view type, where the definition has another.
extern s32 BattleComputePeriodicLosses(u8, s32 *);
extern s32 BattleDrawAttackNameRow(u8, s32, s32, u8, u32 **, u8);
extern u8 g_BattleActorCommandIds[];
extern u16 g_BattleCommandRows[];
extern u8 *g_BattleGraphicsWork;
extern s32 g_BattlePrimStartIndex[];
extern u8 *g_BattleSpriteColumnWork;
// Partial view of the sprite column draw buffer g_BattleSpriteColumnWork points at:
// 0x50 bytes of prim per package in each list's area, then the per-list package counts
// and the prim index each list was built at. (battle/main/misc2.c has the full view.)
typedef struct {
    /* 0x0000 */ u8 unk0[0x5640];
    /* 0x5640 */ u8 commandRowPrims[0x640]; // prims of the lists a command row's sprites go in
    /* 0x5C80 */ u8 statusPrims[0xF0];      // prims of the list the status digits go in
    /* 0x5D70 */ u8 packageCount[0x13];    // packages each list holds
    /* 0x5D83 */ u8 primStart[0x13];       // prim index each list was built at
    /* 0x5D96 */ u8 unk5D96[0xE];
} BattleSpriteColumnBuffer; // Size: 0x5DA4
// the same object as g_BattleSpriteColumnWork, seen as its lists
extern BattleSpriteColumnBuffer *g_BattleSpriteColumns __asm__("g_BattleSpriteColumnWork");
extern u8 g_BattleSlotSpriteColumnIds[];
extern void BattleSetPrimGrey80BlendAdd(u8 *);
extern void BattleSetPrimGrey80BlendSub(u8 *);
extern s32 GetStringEntryFromBank(s32, s32);
extern void BattleInitSpritePrimPair(u8 *, u8, u8);
extern s32 SystemRenderStringEntry(u8 *, void *, s32, s32);
extern s32 BattleDrawSpritePackage(s32, s32, s16, s16);
extern u_long *g_BattleDigitImageBuffers[];
extern void *GetStringEntryFromBank1C(s32, s32);
extern u8 g_BattleCommandStatusMasks[];
extern u8 GameRandomByteRange(s32, u8);
extern u8 g_BattleCommandStepTable[][3];
typedef struct {
    /* 0x0 */ u16 x;
    /* 0x2 */ u16 z;
} BattlePoint; // Size: 0x4

// One tag's area: its path point, then the places its party and its enemy slots stand on.
typedef struct {
    /* 0x00 */ BattlePoint center;
    /* 0x04 */ BattlePoint party[3];
    /* 0x10 */ BattlePoint enemy[4];
} BattleSpot; // Size: 0x20

// Where a tag's slot stands, on the party side and on the enemy side.
typedef struct {
    /* 0x0 */ u16 x;
    /* 0x2 */ u16 z;
    /* 0x4 */ u16 enemyX;
    /* 0x6 */ u16 enemyZ;
} BattleSlotHome; // Size: 0x8

// g_BattleAreaOccupancy, one record per (tag + side offset).
typedef struct {
    /* 0x0 */ u8 users;
    /* 0x1 */ u8 spots; // mask of taken spots
    /* 0x2 */ u8 unk2[2];
} BattleCharSlot; // Size: 0x4

extern BattleCharSlot g_BattleCharSlots[] __asm__("g_BattleAreaOccupancy");

// The paths that start from one tag: the tags they pass through, 0xFF ends a path.
typedef struct {
    u8 steps[8][8]; // [to tag][step]
} BattlePathSteps; // Size: 0x40

typedef struct {
    /* 0x000 */ BattleSpot spots[8];
    /* 0x100 */ BattleSlotHome home[8]; // indexed by tag
    /* 0x140 */ BattlePathSteps paths[8]; // indexed by the tag a path starts from
} BattleSlotLayout;

extern BattleSlotLayout *g_BattleSlotLayout __asm__("g_BattleSlotParamTable");

// The three text buffers one command column renders its rows through: allocated per
// draw, handed to BattleDrawAttackNameRow in pairs, freed at the end.
extern u_long *g_BattleSlotTextBuffers[BATTLE_COMMAND_TEXT_BUFFER_COUNT];
extern s32 BattleDrawGearAttackChoiceRow(u8, s32, s32, u8, u_long **);
extern u_int HeapFree(void* pMem);

// Applies the amounts of queued command `row` to every slot: damage and healing of hp (the gear's when
// the slot is in one), of the entry's +4/+6 pair and of its +0x90/+0x92 pair. A slot whose hp runs out
// gets flag 0x8000 and its bit in the dead mask; a slot that already has the flag only gets the bit.
void BattleApplyQueuedCommandAmounts(u8 row) {
    s32 i;
    u8 slot;

    for (i = 0; i < BATTLE_ACTIVE_SLOT_COUNT; i++) {
        if (g_BattleSlotEnabledFlags[i] == 0) {
            continue;
        }
        if (g_BattleStateWork.work.slots[i].activeEffectFlags1 & 0x8000) {
            g_BattleStateWork.deadSlotMask |= BattleSlotBitMask(i);
            continue;
        }
        switch (g_BattleStateWork.commands[row].kinds[i]) {
        case 0:
        case 5:
        case 7:
        case 8:
            if (g_BattleStateWork.slots[i].isGear == 0) {
                if ((s16)g_BattleStateWork.work.slots[i].hp - (s16)g_BattleStateWork.commands[row].amounts[i] > 0) {
                    g_BattleStateWork.work.slots[i].hp -= g_BattleStateWork.commands[row].amounts[i];
                } else {
                    g_BattleStateWork.work.slots[i].hp = 0;
                    slot = i;
                    g_BattleStateWork.deadSlotMask |= BattleSlotBitMask(slot);
                    g_BattleStateWork.work.slots[i].activeEffectFlags1 |= 0x8000;
                    if (i >= BATTLE_CHAR_SLOT_COUNT) {
                        BattleLeaveSlotArea(slot);
                    }
                }
            } else {
                if ((s32)(g_BattleStateWork.work.slots[i].state.hp - g_BattleStateWork.commands[row].amounts[i]) > 0) {
                    g_BattleStateWork.work.slots[i].state.hp -= g_BattleStateWork.commands[row].amounts[i];
                } else {
                    g_BattleStateWork.work.slots[i].state.hp = 0;
                    slot = i;
                    g_BattleStateWork.deadSlotMask |= BattleSlotBitMask(slot);
                    g_BattleStateWork.work.slots[i].state.activeEffectFlags1 |= 0x8000;
                    g_BattleStateWork.work.slots[i].activeEffectFlags1 |= 0x8000;
                    if (i >= BATTLE_CHAR_SLOT_COUNT) {
                        BattleLeaveSlotArea(slot);
                    }
                }
            }
            g_BattleCommandQueue->statRedrawFlags[i] = 1;
            break;
        case 2:
            if (g_BattleStateWork.slots[i].isGear != 0 && g_BattleRestorePilotStats == 0) {
                if ((g_BattleStateWork.work.slots[i].state.hp += g_BattleStateWork.commands[row].amounts[i]) > g_BattleStateWork.work.slots[i].state.maxHp) {
                    g_BattleStateWork.work.slots[i].state.hp = g_BattleStateWork.work.slots[i].state.maxHp;
                }
            } else {
                if ((g_BattleStateWork.work.slots[i].hp += g_BattleStateWork.commands[row].amounts[i]) > g_BattleStateWork.work.slots[i].maxHp) {
                    g_BattleStateWork.work.slots[i].hp = g_BattleStateWork.work.slots[i].maxHp;
                }
            }
            g_BattleCommandQueue->statRedrawFlags[i] = 1;
            break;
        case 1:
        case 9:
            if ((s16)g_BattleStateWork.work.slots[i].mp - (s16)g_BattleStateWork.commands[row].amounts[i] > 0) {
                g_BattleStateWork.work.slots[i].mp -= g_BattleStateWork.commands[row].amounts[i];
            } else {
                g_BattleStateWork.work.slots[i].mp = 0;
            }
            break;
        case 3:
            if (g_BattleStateWork.slots[i].isGear == 0 || g_BattleRestorePilotStats != 0) {
                if ((g_BattleStateWork.work.slots[i].mp += g_BattleStateWork.commands[row].amounts[i]) > g_BattleStateWork.work.slots[i].maxMp) {
                    g_BattleStateWork.work.slots[i].mp = g_BattleStateWork.work.slots[i].maxMp;
                }
            }
            break;
        case 10:
            if (g_BattleStateWork.work.slots[i].state.fuel - g_BattleStateWork.commands[row].amounts[i] > 0) {
                g_BattleStateWork.work.slots[i].state.fuel -= g_BattleStateWork.commands[row].amounts[i];
            } else {
                g_BattleStateWork.work.slots[i].state.fuel = 0;
            }
            g_BattleCommandQueue->statRedrawFlags[i] = 1;
            break;
        case 11:
            if ((g_BattleStateWork.work.slots[i].state.fuel += g_BattleStateWork.commands[row].amounts[i]) > g_BattleStateWork.work.slots[i].state.maxFuel) {
                g_BattleStateWork.work.slots[i].state.fuel = g_BattleStateWork.work.slots[i].state.maxFuel;
            }
            g_BattleCommandQueue->statRedrawFlags[i] = 1;
            break;
        }
    }
}

// One of a slot entry's effect flag words with the same bits as granted by a worn accessory after it.
typedef struct {
    /* 0x0 */ u16 active;
    /* 0x2 */ u16 accessory;
} BattleSlotEffectFlags; // Size: 0x4

void BattleRestoreSlotHpAndClearEffects(u8 slot) {
    s32 i = 2;
    BattleSlotEffectFlags *pFlags;

    g_BattleWorkBlock.slots[(u8)slot].hp = g_BattleWorkBlock.slots[(u8)slot].maxHp;

    pFlags = (BattleSlotEffectFlags *)&g_BattleWorkBlock.slots[(u8)slot].activeEffectFlags2;
    for (; i >= 0; i -= 2) {
        pFlags->active = 0;
        pFlags--;
    }

    i = 4;
    pFlags = (BattleSlotEffectFlags *)&g_BattleWorkBlock.slots[(u8)slot].activeEffectFlags7;
    for (; i >= 0; i -= 2) {
        pFlags->active = 0;
        pFlags--;
    }
}

void BattleApplyPeriodicLosses(u8 slot) {
    s32 amounts[BATTLE_EFFECT_AMOUNT_COUNT];
    s32 i;

    amounts[0] = amounts[1] = amounts[2] = 0;
    if (BattleComputePeriodicLosses(slot, amounts) != 0) {
        for (i = 0; i < BATTLE_EFFECT_AMOUNT_COUNT; i++) {
            if (amounts[i] != 0) {
                g_BattleCommandQueue->count = 0;
                BattleClearQueuedCommandAmounts();
                g_BattleActorCommandIds[slot] = i + 8;
                g_BattleCommandRows[slot] = amounts[i];
                BattleApplyQueuedCommandAmounts(g_BattleCommandQueue->count);
            }
        }
        BattleShowActorAmounts(slot, amounts[0], amounts[1], amounts[2]);
    }
}
void BattleBeginItemAction(s32 actorSlot, u16 slotMask, u16 param) {
    u16 stateFlags = g_BattleLivingSlotMask;

    g_BattleDeadSlotMask = 0;
    g_BattleWorkBlock.activeSlotMask = slotMask;
    g_BattleWorkBlock.livingSlotMask = stateFlags;
    BattleRunItemAction(param);
}
void BattleResolveQueuedCommand(u8 commandRow) {
    u8 row = commandRow;

    BattleRecordCommandAmounts(row);
    BattleApplyQueuedCommandAmounts(row);
    g_BattleDisplayState[0xAD] = 0;
}
void BattleBeginActorAction(u8 actorSlot, u16 slotMask, u16 param) {
    BattleCommandQueue *pQueue = g_BattleCommandQueue;
    u16 stateFlags = g_BattleLivingSlotMask;
    u8 step;

    g_BattleDeadSlotMask = 0;
    g_BattleWorkBlock.actorIndex = actorSlot;
    step = pQueue->actionRowPlus1;
    g_BattleWorkBlock.activeSlotMask = slotMask;
    g_BattleWorkBlock.actionParam = param;
    g_BattleWorkBlock.livingSlotMask = stateFlags;
    g_BattleWorkBlock.rowIndex = step + 0xFF;
    BattleRunCurrentActionRow();
}
// The base's assignment has to sit inside the `0x9C8 +` sum: as a separate local
// gcc reassociates the constant onto the base register and the delay-slot addu
// comes out base-first (70.44%).
void BattleDrawGaugeCount(void) {
    s32 count;
    u8 *pWork;
    u8 *pWork2;
    u8 *pWork3;

    g_BattleDisplayState[0x7B] = 0;
    count = BattleDrawSpritePackage(g_BattleCommandQueue->gaugeValue + 0xF, (s32)((g_BattleDisplayState[0x7B] * 0x50) + (0x9C8 + (s32)(pWork = g_BattleGraphicsWork))), 0x2A, 0xD0);
    g_BattleDisplayState[0x7B] += count;
    count = BattleDrawSpritePackage(0x19, (s32)((g_BattleDisplayState[0x7B] * 0x50) + (0x9C8 + (s32)(pWork2 = g_BattleGraphicsWork))), 0x32, 0xD0);
    g_BattleDisplayState[0x7B] += count;
    count = BattleDrawSpritePackage(g_BattleCommandQueue->gaugeMax + 0xF, (s32)((g_BattleDisplayState[0x7B] * 0x50) + (0x9C8 + (s32)(pWork3 = g_BattleGraphicsWork))), 0x3A, 0xD0);
    g_BattleDisplayState[0x7B] += count;
    g_BattleDisplayState[0xA4] = g_BattlePrimStartIndex[0];
}
void BattleClearCommandKey(void) {
    s32 i;

    for (i = 0; i < BATTLE_COMMAND_KEY_LENGTH; i++) {
        g_BattleCommandQueue->commandKey[i] = BATTLE_COMMAND_NONE;
    }
    g_BattleCommandQueue->commandKeyLength = 0;
}
// Walks the 13 command slots looking for the row whose 7-byte key matches the
// queue's; the arm ladder below counts the found row DOWN from 12 into j, which
// is why each case falls through into the next.
s32 BattleCheckCommandKeyStatusBit(u8 menuEvent, u8 slot) {
    s32 i;
    s32 j;
    s32 result = 0;
    s32 matched;
    u8 *pRow;
    u8 *pEntry;

    if (g_BattleCommandQueue->commandKeyLength == 0) {
        goto done;
    }
    if (menuEvent != 4) {
        goto done;
    }
    i = 0;
    for (; i < BATTLE_COMMAND_SLOT_COUNT; i++) {
        pRow = g_BattleCommandSlotRows[i];
        for (j = 0; j < BATTLE_COMMAND_KEY_LENGTH; j++) {
            if (g_BattleCommandQueue->commandKey[j] != pRow[j]) {
                matched = 0;
                break;
            }
            matched = 1;
        }
        j = 0;
        if (matched) {
            break;
        }
    }
    matched = i;
    switch (matched) {
    case 0:
        j++;
    case 1:
        j++;
    case 2:
        j++;
    case 3:
        j++;
    case 4:
        j++;
    case 5:
        j++;
    case 6:
        j++;
    case 7:
        j++;
    case 8:
        j++;
    case 9:
        j++;
    case 10:
        j++;
    case 11:
        j++;
    case BATTLE_COMMAND_SLOT_COUNT - 1:
        pEntry = g_BattleCommandStatusBytes[g_BattleWorkBlock.slots[slot].characterId];
        if (BattleMaskHasStatusBit(g_GameState.skillRows[g_BattleWorkBlock.characterIds[slot]].commandMask,
                                        pEntry[0xC - j]) != 0) {
            result = 1;
        }
    }
done:
    return result;
}
s32 BattleDrawAttackNameRow(u8 slot, s32 textRow, s32 line, u8 stringIndex, u32 **ppBuffer, u8 lineOffset) {
    s32 y;
    s32 column;
    s32 half;
    s32 width;
    s32 linesDown;
    u16 x;
    u8 w;
    u32 yMasked;
    RECT rect;

    column = textRow / 2;
    half = textRow % 2;
    BattleInitSpritePrimPair((u8 *)(s32)(textRow * 0x50 + (0x5550 + (s32)g_BattleSpriteColumnWork)), half, 3);
    width = SystemRenderStringEntry((u8 *)GetStringEntryFromBank(g_BattleWorkBlock.characterIds[slot], stringIndex), *ppBuffer, 0x1B, half);
    rect.x = column * 0x1E + 0x3C0;
    rect.y = 0x1A;
    rect.w = 0x1E;
    rect.h = 0xD;
    LoadImage(&rect, *ppBuffer);
    linesDown = lineOffset + 1;
    line = line + linesDown;
    y = line * 0x10 + 0x50;
    y = y + textRow * 4;
    yMasked = y & 0xFFFC;
    x = (0xC8 - textRow * 0x10) & 0xFFF8;
    w = (column * 0x78) & 0xF8;
    BattleSetPolyFT4RectH13((POLY_FT4 *)(s32)((textRow * 2 + g_BattlePrimStartIndex[0]) * 0x28 + (0x5550 + (s32)g_BattleSpriteColumnWork)),
                  yMasked,
                  x,
                  w,
                  0x1A,
                  width);
    g_BattleSpriteColumnWork[0x5D80]++;
    textRow++;
    return textRow;
}

// 2488 bytes / 622 insns = retail's exact size and instruction count;
// tools/scripts/check_bin.sh battle prints OK, so every byte is retail's.
// objdiff reads 99.86 only through two folds it cannot do: the two jtbl_
// operands (.rodata + table-relative lw offset) and `lbu 86(at)` for the typed
// g_BattleWorkBlock.slots[slot] access (the original names g_BattleSlotCharacterIds). The last
// displaced pair closed by writing `drawn = 1;` AFTER the BattleDrawAttackNameRow call:
// written before it, sched1 hoists `li s7,1` to the head of the join block and
// the `move a1,s5` argument copy sinks below the slot * 0x170 chain (99.41).
void BattleDrawAttackChoices(u8 menuEvent, u8 slot) {
    s32 i;
    s32 j;
    s32 matched;
    s32 offset;
    s32 row;
    s32 drawn;
    u8 spriteId;
    u8 *pRow;

    row = 0;
    drawn = 0;
    // a byte-offset walk of the three pointers: retail's counter steps by 4 and stops at 12
    for (offset = 0; offset < BATTLE_COMMAND_TEXT_BUFFER_COUNT * 4; offset += 4) {
        *(u_long **)((u8 *)g_BattleSlotTextBuffers + offset) = BattleAllocTextBuffer(BATTLE_COMMAND_TEXT_BUFFER_SIZE);
    }
    g_BattleCommandQueue->commandKey[g_BattleCommandQueue->commandKeyLength] = menuEvent + 0xFC;
    g_BattleCommandQueue->commandKeyLength = g_BattleCommandQueue->commandKeyLength + 1;
    if (g_BattleCommandQueue->endRequested != 0) {
        g_BattleCommandQueue->commandKey[g_BattleCommandQueue->commandKeyLength - 1] = BATTLE_COMMAND_NONE;
    }
    for (i = 0; i < BATTLE_COMMAND_SLOT_COUNT; i++) {
        pRow = g_BattleCommandSlotRows[i];
        for (j = 0; j < BATTLE_COMMAND_KEY_LENGTH; j++) {
            if (g_BattleCommandQueue->commandKey[j] != pRow[j]) {
                matched = 0;
                break;
            }
            matched = 1;
        }
        if (matched) {
            break;
        }
    }
    matched = i;
    if (g_BattleCommandQueue->endRequested != 0) {
        g_BattleCommandQueue->commandKey[g_BattleCommandQueue->commandKeyLength - 1] = menuEvent + 0xFC;
    }
    g_BattleSpriteColumns->packageCount[0x11] = 0;
    g_BattleSpriteColumns->packageCount[0x10] = 0;
    for (i = 0; i < g_BattleCommandQueue->commandKeyLength; i++) {
        switch (g_BattleCommandQueue->commandKey[i]) {
        case 0:
            spriteId = 0x5D;
            break;
        case 2:
            spriteId = 0x5E;
            break;
        case 3:
            spriteId = 0x5F;
            break;
        }
        g_BattleSpriteColumns->packageCount[0x11] += BattleDrawSpritePackage(spriteId,
                                    (s32)((g_BattleSpriteColumns->packageCount[0x11] * 0x50) +
                                          (s32)g_BattleSpriteColumns->commandRowPrims),
                                    i * 0x10 + 0x50, 0xD0 - row * 0x10);
    }
    j = 0;
    switch (matched) {
    case 0:
        j++;
    case 1:
        j++;
    case 2:
        j++;
    case 3:
        j++;
    case 4:
        j++;
    case 5:
        j++;
    case 6:
        j++;
    case 7:
        j++;
    case 8:
        j++;
    case 9:
        j++;
    case 10:
        j++;
    case 11:
        j++;
    case BATTLE_COMMAND_SLOT_COUNT - 1:
        if (BattleMaskHasStatusBit(g_GameState.skillRows[g_BattleWorkBlock.characterIds[slot]].commandMask,
                                        g_BattleCommandStatusBytes[g_BattleWorkBlock.slots[slot].characterId][0xC - j]) != 0) {
            if (g_BattleCommandQueue->slots[slot].commandDisabled[2] == 0) {
                if (g_BattleCommandQueue->endRequested == 0) {
                    g_BattleSpriteColumns->packageCount[0x11] += BattleDrawSpritePackage(7,
                                                (s32)((g_BattleSpriteColumns->packageCount[0x11] * 0x50) +
                                                      (s32)g_BattleSpriteColumns->commandRowPrims),
                                                i * 0x10 + 0x50, 0xD0 - row * 0x10);
                } else {
                    i -= 1;
                }
                row = BattleDrawAttackNameRow(slot, row, i,
                                    g_BattleCommandStatusBytes[g_BattleWorkBlock.slots[slot].characterId][0xC - j],
                                    &g_BattleSlotTextBuffers[row / BATTLE_TEXT_ROWS_PER_BUFFER], 0);
                drawn = 1;
            }
        }
        break;
    }
    if (g_BattleCommandQueue->endRequested != 0 && drawn != 0) {
        g_BattleSpriteColumns->primStart[0xD] = g_BattlePrimStartIndex[0];
        g_BattleCommandQueue->actionRowPlus1 = g_BattleCommandStatusBytes[g_BattleWorkBlock.slots[slot].characterId][0xC - j] + 8;
        g_BattleSpriteColumns->primStart[0xC] = g_BattlePrimStartIndex[0];
        g_BattleDisplayState[0xA8] = 1;
        BattleUpdateFrame();
        for (offset = 0; offset < BATTLE_COMMAND_TEXT_BUFFER_COUNT * 4; offset += 4) {
            HeapFree(*(u_long **)((u8 *)g_BattleSlotTextBuffers + offset));
        }
        return;
    }
    j = 0;
    switch (matched) {
    case 0:
        j++;
    case 1:
        j++;
    case 2:
        j++;
    case 3:
        j++;
    case 4:
        j++;
    case 5:
        j++;
    case 8:
        if (BattleMaskHasStatusBit(g_GameState.skillRows[g_BattleWorkBlock.characterIds[slot]].commandMask,
                                        g_BattleCommandStatusBytes[g_BattleWorkBlock.slots[slot].characterId][0x13 - j]) != 0) {
            if (g_BattleCommandQueue->slots[slot].commandDisabled[0] == 0) {
                if (g_BattleCommandQueue->slots[slot].commandDisabled[2] == 0) {
                    g_BattleSpriteColumns->packageCount[0x11] += BattleDrawSpritePackage(8,
                                                (s32)((g_BattleSpriteColumns->packageCount[0x11] * 0x50) +
                                                      (s32)g_BattleSpriteColumns->commandRowPrims),
                                                i * 0x10 + 0x54, 0xD0 - row * 0x10);
                    g_BattleSpriteColumns->packageCount[0x11] += BattleDrawSpritePackage(7,
                                                (s32)((g_BattleSpriteColumns->packageCount[0x11] * 0x50) +
                                                      (s32)g_BattleSpriteColumns->commandRowPrims),
                                                (i + 1) * 0x10 + 0x54, 0xD0 - row * 0x10);
                    row = BattleDrawAttackNameRow(slot, row, i,
                                        g_BattleCommandStatusBytes[g_BattleWorkBlock.slots[slot].characterId][0x13 - j],
                                        &g_BattleSlotTextBuffers[row / BATTLE_TEXT_ROWS_PER_BUFFER], 1);
                }
            }
        }
        break;
    }
    j = 0;
    switch (matched) {
    case 0:
        j++;
    case 1:
        j++;
    case 3:
        if (BattleMaskHasStatusBit(g_GameState.skillRows[g_BattleWorkBlock.characterIds[slot]].commandMask,
                                        g_BattleCommandStatusBytes[g_BattleWorkBlock.slots[slot].characterId][0x16 - j]) != 0) {
            if (g_BattleCommandQueue->slots[slot].commandDisabled[1] == 0) {
                if (g_BattleCommandQueue->slots[slot].commandDisabled[2] == 0) {
                    g_BattleSpriteColumns->packageCount[0x11] += BattleDrawSpritePackage(9,
                                                (s32)((g_BattleSpriteColumns->packageCount[0x11] * 0x50) +
                                                      (s32)g_BattleSpriteColumns->commandRowPrims),
                                                i * 0x10 + 0x58, 0xD0 - row * 0x10);
                    g_BattleSpriteColumns->packageCount[0x11] += BattleDrawSpritePackage(7,
                                                (s32)((g_BattleSpriteColumns->packageCount[0x11] * 0x50) +
                                                      (s32)g_BattleSpriteColumns->commandRowPrims),
                                                (i + 1) * 0x10 + 0x58, 0xD0 - row * 0x10);
                    BattleDrawAttackNameRow(slot, row, i,
                                  g_BattleCommandStatusBytes[g_BattleWorkBlock.slots[slot].characterId][0x16 - j],
                                  &g_BattleSlotTextBuffers[row / BATTLE_TEXT_ROWS_PER_BUFFER], 1);
                }
            }
        }
        break;
    }
    g_BattleSpriteColumns->primStart[0xD] = g_BattlePrimStartIndex[0];
    g_BattleSpriteColumns->primStart[0xC] = g_BattlePrimStartIndex[0];
    g_BattleDisplayState[0xA8] = 1;
    BattleUpdateFrame();
    for (offset = 0; offset < BATTLE_COMMAND_TEXT_BUFFER_COUNT * 4; offset += 4) {
        HeapFree(*(u_long **)((u8 *)g_BattleSlotTextBuffers + offset));
    }
}

u8 BattleCheckActorCommandAvailable(u8 commandIndex, u8 slot) {
    u8 ok = 1;
    u8 idx;

    idx = commandIndex + (g_BattleCommandQueue->commandKey[0] + 1) * 3;
    if (g_BattleCommandQueue->commandKeyLength != 0) {
        if (g_BattleWorkBlock.actionWork.attackLevel == 4) {
            idx = commandIndex + 0xC;
        }
        if (BattleMaskHasStatusBit(g_GameState.skillRows[g_BattleWorkBlock.characterIds[slot]].gearCommandMask,
                               g_BattleCommandStatusMasks[idx]) != 0) {
            if (g_BattleCommandQueue->commandKey[0] != BATTLE_COMMAND_NONE && g_BattleWorkBlock.actionWork.attackLevel != 4 && g_BattleWorkBlock.actionWork.attackLevel < g_BattleCommandQueue->commandKey[0] + 1) {
                ok = 0;
            }
        } else {
            ok = 0;
        }
    }
    return ok;
}
s32 BattleDrawGearAttackChoiceRow(u8 slot, s32 textRow, s32 line, u8 commandIndex, u_long **ppBuffer) {
    RECT rect;
    RECT digitRects[BATTLE_VALUE_DIGIT_COUNT];
    s32 count;
    s32 column;
    s32 half;
    s32 quad;
    s32 primOffset;
    s32 x;
    s32 width;
    s32 y;
    u32 yMasked;
    u16 xArg;
    s32 y2;
    u32 y2Masked;
    u16 xArg2;
    s32 i;
    u_long **ppImage;

    count = 0;
    column = textRow / 2;
    half = textRow % 2;
    quad = textRow * 4;
    primOffset = textRow * 0x50;
    BattleInitSpritePrimPair((u8 *)(s32)(primOffset + (0x5550 + (s32)g_BattleSpriteColumnWork)), half, 3);
    width = SystemRenderStringEntry(
        (u8 *)GetStringEntryFromBank1C(g_BattleWorkBlock.slots[(u8)slot].gearId,
                                       g_BattleCommandStatusMasks[(u8)commandIndex]),
        *ppBuffer, 0x1B, half);
    rect.x = column * 0x1E + 0x3C0;
    rect.y = 0x1A;
    rect.w = 0x1E;
    rect.h = 0xD;
    LoadImage(&rect, *ppBuffer);
    y = quad + (line + 1) * 0x10;
    y = y + 0x86;
    yMasked = y & 0xFFFE;
    xArg = (0xC8 - textRow * 0x10) & 0xFFF8;
    BattleSetPolyFT4RectH13((POLY_FT4 *)(s32)((textRow * 2  + g_BattlePrimStartIndex[0]) * 0x28 +
                                              (0x5550 + (s32)g_BattleSpriteColumnWork)),
                            yMasked, xArg, (column * 0x78) & 0xF8, 0x1A, width & 0xFF);
    BattleInitSpritePrimPair((u8 *)(s32)(primOffset + (0x5C80 + (s32)g_BattleSpriteColumnWork)), 0, 3);
    BattleParseNumberToDigits(*(u16 *)((u8 *)g_BattlePrimStartIndex + (u8)commandIndex * 2 + 0x60D8));
    x = textRow * 8 + 0x3DE;
    for (i = 0; i < BATTLE_VALUE_DIGIT_COUNT; i++) {
        if (g_BattleValueDigitSpriteIds[i] != BATTLE_VALUE_DIGIT_NONE) {
            setRECT(&digitRects[count], x + count * 2, 0, 6, 0xD);
            ppImage = &g_BattleDigitImageBuffers[g_BattleValueDigitSpriteIds[i]];
            BattleLoadImageAndSync(&digitRects[count], *ppImage);
            count++;
        }
    }
    y2 = textRow * 4 + (line + 1) * 0x10;
    y2 = y2 + 0xEA;
    y2Masked = y2 & 0xFFFE;
    xArg2 = (0xC8 - textRow * 0x10) & 0xFFF8;
    BattleSetPolyFT4RectH13((POLY_FT4 *)(s32)((textRow * 2  + g_BattlePrimStartIndex[0]) * 0x28 +
                                              (0x5C80 + (s32)g_BattleSpriteColumnWork)),
                            y2Masked, xArg2, (textRow * 0x20 + 0x78) & 0xF8, 0, (count * 8) & 0xFF);
    g_BattleSpriteColumnWork[0x5D80]++;
    g_BattleSpriteColumnWork[0x5D82]++;
    textRow++;
    return textRow;
}

u8 BattleDrawGearAttackChoices(u8 commandIndex, u8 slot) {
    s32 i;
    u8 maskIdx;
    u8 spriteId;
    s32 offset;
    s32 row;
    s32 result;
    u8 idx;
    s32 entryOffset;
    s32 count;

    idx = (commandIndex + 1) * 3;
    row = 0;
    result = 0;
    entryOffset = g_BattleCommandQueue->slots[slot].targetSlot * 0x170;
    if ((*(u8 *)(entryOffset + (u32)&g_BattleWorkBlock.slots[0].state.flags) & 0x80) == 0 && g_BattleWorkBlock.actionWork.attackLevel != 4) {
        g_BattleCommandQueue->actionRowPlus1 = g_BattleCommandStatusMasks[commandIndex];
        return 1;
    }
    if ((g_BattleWorkBlock.actionWork.attackLevel != 0 && g_BattleWorkBlock.actionWork.attackLevel - 1 >= commandIndex) ||
        g_BattleCommandQueue->attackCount != 0) {
        for (offset = 0; offset < 12; offset += 4) {
            *(u_long **)((u8 *)g_BattleSlotTextBuffers + offset) = BattleAllocTextBuffer(0x1E);
        }
        g_BattleCommandQueue->commandKey[g_BattleCommandQueue->commandKeyLength] = commandIndex;
        g_BattleCommandQueue->commandKeyLength = g_BattleCommandQueue->commandKeyLength + 1;
        if (g_BattleCommandQueue->endRequested != 0) {
            g_BattleCommandQueue->commandKey[g_BattleCommandQueue->commandKeyLength - 1] = BATTLE_COMMAND_NONE;
            g_BattleCommandQueue->commandKey[g_BattleCommandQueue->commandKeyLength - 1] = commandIndex;
            idx = commandIndex + (g_BattleCommandQueue->commandKey[0] + 1) * 3;
        }
        g_BattleSpriteColumnWork[0x5D81] = 0;
        g_BattleSpriteColumnWork[0x5D80] = 0;
        g_BattleSpriteColumnWork[0x5D82] = 0;
        for (i = 0; i < g_BattleCommandQueue->commandKeyLength; i++) {
            if (g_BattleCommandQueue->commandKey[i] == BATTLE_COMMAND_NONE) {
                continue;
            }
            switch (g_BattleCommandQueue->commandKey[i]) {
            case 0:
                spriteId = 0x5E;
                break;
            case 1:
                spriteId = 0x5F;
                break;
            case 2:
                spriteId = 0x5D;
                break;
            }
            count = BattleDrawSpritePackage(spriteId,
                                        (s32)((g_BattleSpriteColumnWork[0x5D81] * 0x50) +
                                             (0x5640 + (s32)g_BattleSpriteColumnWork)),
                                        i * 0x10 + 0x80, 0xD0 - row * 0x10);
            g_BattleSpriteColumnWork[0x5D81] += count;
        }
        if (g_BattleWorkBlock.actionWork.attackLevel == 4) {
            if (commandIndex == BATTLE_COMMAND_NONE) {
                idx = 0xC;
            } else {
                idx = commandIndex + 0xC;
            }
        }
        maskIdx = idx;
        if (BattleMaskHasStatusBit(g_GameState.skillRows[g_BattleWorkBlock.characterIds[slot]].gearCommandMask,
                                        g_BattleCommandStatusMasks[maskIdx]) != 0) {
            if (g_BattleCommandQueue->endRequested == 0) {
                if (g_BattleCommandQueue->slots[slot].commandDisabled[0] == 0) {
                    count = BattleDrawSpritePackage(8,
                                                (s32)((g_BattleSpriteColumnWork[0x5D81] * 0x50) +
                                                     (0x5640 + (s32)g_BattleSpriteColumnWork)),
                                                i * 0x10 + 0x80, 0xD0 - row * 0x10);
                    g_BattleSpriteColumnWork[0x5D81] += count;
                    row = BattleDrawGearAttackChoiceRow(slot, row, i - 1, maskIdx,
                                        &g_BattleSlotTextBuffers[row / 2]);
                }
            } else {
                row = BattleDrawGearAttackChoiceRow(slot, row, i - 1, maskIdx,
                                    &g_BattleSlotTextBuffers[row / 2]);
            }
            result = 1;
        }
        if (g_BattleCommandQueue->endRequested != 0 && result != 0) {
            result = 0;
            if (g_BattleCommandQueue->commandKey[0] == BATTLE_COMMAND_NONE) {
                idx = commandIndex + 0xC;
            }
            g_BattleSpriteColumnWork[0x5D90] = g_BattlePrimStartIndex[0];
            g_BattleCommandQueue->actionRowPlus1 = g_BattleCommandStatusMasks[idx];
            g_BattleSpriteColumnWork[0x5D8F] = g_BattlePrimStartIndex[0];
            g_BattleSpriteColumnWork[0x5D91] = g_BattlePrimStartIndex[0];
            g_BattleDisplayState[0xA8] = 1;
            BattleUpdateFrame();
            for (offset = 0; offset < 12; offset += 4) {
                HeapFree(*(u_long **)((u8 *)g_BattleSlotTextBuffers + offset));
            }
            return result;
        }
        g_BattleCommandQueue->actionRowPlus1 = commandIndex;
        if (g_BattleWorkBlock.actionWork.attackLevel != 4) {
            maskIdx = (commandIndex + 1) * 3 + 1;
        } else {
            maskIdx = 0xD;
        }
        if (BattleMaskHasStatusBit(g_GameState.skillRows[g_BattleWorkBlock.characterIds[slot]].gearCommandMask,
                                        g_BattleCommandStatusMasks[maskIdx]) != 0 &&
            g_BattleCommandQueue->slots[slot].commandDisabled[1] == 0) {
            count = BattleDrawSpritePackage(9,
                                        (s32)((g_BattleSpriteColumnWork[0x5D81] * 0x50) +
                                             (0x5640 + (s32)g_BattleSpriteColumnWork)),
                                        i * 0x10 + 0x84, 0xD0 - row * 0x10);
            result = 1;
            g_BattleSpriteColumnWork[0x5D81] += count;
            row = BattleDrawGearAttackChoiceRow(slot, row, i, maskIdx, &g_BattleSlotTextBuffers[row / 2]);
        }
        if (g_BattleWorkBlock.actionWork.attackLevel != 4) {
            maskIdx = (commandIndex + 1) * 3 + 2;
        } else {
            maskIdx = 0xE;
        }
        if (BattleMaskHasStatusBit(g_GameState.skillRows[g_BattleWorkBlock.characterIds[slot]].gearCommandMask,
                                        g_BattleCommandStatusMasks[maskIdx]) != 0 &&
            g_BattleCommandQueue->slots[slot].commandDisabled[2] == 0) {
            count = BattleDrawSpritePackage(7,
                                        (s32)((g_BattleSpriteColumnWork[0x5D81] * 0x50) +
                                             (0x5640 + (s32)g_BattleSpriteColumnWork)),
                                        i * 0x10 + 0x88, 0xD0 - row * 0x10);
            result = 1;
            g_BattleSpriteColumnWork[0x5D81] += count;
            BattleDrawGearAttackChoiceRow(slot, row, i, maskIdx, &g_BattleSlotTextBuffers[row / 2]);
        }
        g_BattleSpriteColumnWork[0x5D90] = g_BattlePrimStartIndex[0];
        g_BattleSpriteColumnWork[0x5D8F] = g_BattlePrimStartIndex[0];
        g_BattleSpriteColumnWork[0x5D91] = g_BattlePrimStartIndex[0];
        g_BattleDisplayState[0xA8] = 1;
        BattleUpdateFrame();
        for (offset = 0; offset < 12; offset += 4) {
            HeapFree(*(u_long **)((u8 *)g_BattleSlotTextBuffers + offset));
        }
    } else {
        g_BattleCommandQueue->actionRowPlus1 = commandIndex;
        result = 1;
    }
    return result;
}

// Fills the movement path with the points a slot passes through on its way to another slot's area.
// Returns 1 for character 4.
s32 BattleBuildPathToSlotArea(u8 from, u8 to) {
    s32 i;
    s32 isChar4;

    isChar4 = 0;
    for (i = 0; i < 9; i++) {
        g_BattleStateWork.path[i].x = 0xFFFF;
        g_BattleStateWork.path[i].z = 0xFFFF;
    }
    g_BattleStateWork.path[0].x = g_BattleStateWork.slots[from].x;
    g_BattleStateWork.path[0].z = g_BattleStateWork.slots[from].z;
    g_BattleStateWork.path[0].isLast = 0;
    for (i = 1; i < 8; i++) {
        if (g_BattleSlotLayout->paths[g_BattleStateWork.slots[from].area].steps[g_BattleStateWork.slots[to].area][i] == 0xFF) {
            break;
        }
        g_BattleStateWork.path[i].x = g_BattleSlotLayout->spots[g_BattleSlotLayout->paths[g_BattleStateWork.slots[from].area].steps[g_BattleStateWork.slots[to].area][i] & 7].center.x;
        g_BattleStateWork.path[i].z = g_BattleSlotLayout->spots[g_BattleSlotLayout->paths[g_BattleStateWork.slots[from].area].steps[g_BattleStateWork.slots[to].area][i] & 7].center.z;
        g_BattleStateWork.path[i].isLast = g_BattleSlotLayout->paths[g_BattleStateWork.slots[from].area].steps[g_BattleStateWork.slots[to].area][i] & 0x80;
    }
    if (g_BattleWorkBlock.characterIds[from] == 4) {
        isChar4 = 1;
    }
    return isChar4;
}

void BattleResetCommandRecords(s32 actorSlot, s32 targetSlot) {
    s32 i;

    for (i = 0; i < BATTLE_COMMAND_RECORD_COUNT; i++) {
        g_BattleCommandRecords[i].command = BATTLE_COMMAND_NONE;
        g_BattleCommandRecords[i].actorSlot = actorSlot;
        g_BattleCommandRecords[i].slotMask = BattleSlotBitMask(targetSlot);
    }
}

void BattleBeginSlotApproach(u8 actorSlot) {
    s32 isChar4;

    BattleDrawGaugeCount();
    BattleResetCommandRecords(actorSlot, g_BattleCommandQueue->slots[actorSlot].targetSlot);
    g_BattleSoundEnabled = 0;
    isChar4 = BattleBuildPathToSlotArea(actorSlot, g_BattleCommandQueue->slots[actorSlot].targetSlot);
    BattleStartActorAction(isChar4, actorSlot, g_BattleCommandQueue->slots[actorSlot].targetSlot, BattleFindLowestCountdownOtherSlot(actorSlot));
    g_BattleSoundEnabled = 1;
    g_BattleAttackerMovedToArea = 0;
}
// One step of the actor's command pick: advances the queue's step and records the action.
s32 BattleAdvanceCommandStep(u8 actorSlot, u8 buttonIndex) {
    u8 slot;
    u8 count;
    s32 commandNo;
    s32 stepNo;
    u16 step; // u16, not s32: keeps the step byte in $a1 and masks it in place
    s32 done;

    done = 0;
    if (g_BattleAttackerMovedToArea == 0) {
        if (g_BattleSlotMenuStatus[actorSlot].inGear == 0) {
            if (g_BattleWorkBlock.characterIds[actorSlot] != 4) {
                BattleMoveSlotToTargetArea(actorSlot, g_BattleCommandQueue->slots[actorSlot].targetSlot);
            }
        } else {
            BattleMoveGearSlotToTargetArea(actorSlot, g_BattleCommandQueue->slots[actorSlot].targetSlot);
        }
        g_BattleAttackerMovedToArea = 1;
    }
    BattleClearQueuedCommandAmounts();
    if (g_BattleSlotMenuStatus[actorSlot].inGear == 0) {
        if (g_BattleCommandQueue->actionRowPlus1 < BATTLE_COMMAND_STEP_MAX) {
            commandNo = buttonIndex;
            g_BattleCommandQueue->actionRowPlus1 = g_BattleCommandStepTable[g_BattleCommandQueue->actionRowPlus1][commandNo];
        } else {
            step = g_BattleCommandQueue->actionRowPlus1 - BATTLE_COMMAND_STEP_MAX;
            if (BattleMaskHasStatusBit(
                           *(u16 *)((u8 *)&g_GameState + 0x16C0 + g_BattleWorkBlock.characterIds[actorSlot] * 0x20),
                           step) != 0) {
                done = 1;
            } else {
                g_BattleCommandQueue->actionRowPlus1 = BATTLE_COMMAND_STEP_MAX - 1;
            }
        }
    } else {
        g_BattleCommandQueue->actionRowPlus1 = g_BattleCommandQueue->actionRowPlus1 + 1;
    }
    slot = actorSlot;
    if (g_BattleWorkBlock.slots[g_BattleCommandQueue->slots[slot].targetSlot].blockFlags & BATTLE_COMMAND_ROW_FLAG_QUEUED) {
        g_BattleCommandCodes[g_BattleCommandQueue->count * sizeof(BattleCommandRecord)] = actorSlot;
        g_BattleCommandSlotIds[g_BattleCommandQueue->count * sizeof(BattleCommandRecord)] = BATTLE_COMMAND_ID_MARK_SLOTS_DONE;
        g_BattleCommandRecords[g_BattleCommandQueue->count].param =
            BattleSlotBitMask(g_BattleCommandQueue->slots[slot].targetSlot);
        g_BattleCommandQueue->count = g_BattleCommandQueue->count + 1;
    }
    BattleBeginActorAction(slot, (u16)BattleSlotBitMask(g_BattleCommandQueue->slots[slot].targetSlot),
                           g_BattleCommandQueue->actionRowPlus1 - 1);
    count = g_BattleCommandQueue->count;
    g_BattleCommandCodes[g_BattleCommandQueue->count * sizeof(BattleCommandRecord)] = actorSlot;
    g_BattleCommandRecords[g_BattleCommandQueue->count].slotMask = g_BattleWorkBlock.activeSlotMask;
    g_BattleCommandSlotIds[g_BattleCommandQueue->count * sizeof(BattleCommandRecord)] = *(u8 *)&g_BattleWorkBlock.actionParam;
    g_BattleCommandQueue->count = g_BattleCommandQueue->count + 1;
    BattleSetSlotRegistersFromActor(slot, g_BattleCommandQueue->slots[slot].targetSlot);
    if (g_BattleCommandQueue->slots[slot].targetSlot >= BATTLE_CHAR_SLOT_COUNT) {
        stepNo = (u8)BattleScriptRunReaction(g_BattleCommandQueue->slots[slot].targetSlot);
        if (stepNo != 0) {
            done = 1;
        }
    }
    BattleResolveQueuedCommand(count);
    return done;
}
// Moves a slot into the target slot's area, onto the first of its four spots that is free. The +8 half of
// g_BattleCharSlots is only used for an enemy in a party slot's area.
void BattleMoveSlotToTargetArea(u8 slot, u8 target) {
    u8 sel;
    u8 side;
    s32 i;

    if (g_BattleStateWork.slots[slot].area == g_BattleStateWork.slots[target].area) {
        return;
    }
    side = (slot >= BATTLE_CHAR_SLOT_COUNT) * 8;
    sel = (target < BATTLE_CHAR_SLOT_COUNT) * side;
    if (g_BattleCharSlots[g_BattleStateWork.slots[target].area + sel].users >= 4) {
        return;
    }
    BattleLeaveSlotArea(slot);
    g_BattleCharSlots[g_BattleStateWork.slots[target].area + sel].users++;
    for (i = 0; i < 4; i++) {
        if ((u16)BattleMaskHasSlotBit(g_BattleCharSlots[g_BattleStateWork.slots[target].area + sel].spots, i) == 0) {
            break;
        }
    }
    g_BattleStateWork.slots[slot].area = g_BattleStateWork.slots[target].area;
    g_BattleStateWork.slots[slot].spot = i;
    g_BattleCharSlots[g_BattleStateWork.slots[slot].area + sel].spots |= BattleSlotBitMask(g_BattleStateWork.slots[slot].spot);
    if (slot < BATTLE_CHAR_SLOT_COUNT) {
        g_BattleStateWork.slots[slot].x = g_BattleSlotLayout->spots[g_BattleStateWork.slots[slot].area].party[g_BattleStateWork.slots[slot].spot].x;
        g_BattleStateWork.slots[slot].z = g_BattleSlotLayout->spots[g_BattleStateWork.slots[slot].area].party[g_BattleStateWork.slots[slot].spot].z;
    } else {
        g_BattleStateWork.slots[slot].x = g_BattleSlotLayout->spots[g_BattleStateWork.slots[slot].area].enemy[g_BattleStateWork.slots[slot].spot].x;
        g_BattleStateWork.slots[slot].z = g_BattleSlotLayout->spots[g_BattleStateWork.slots[slot].area].enemy[g_BattleStateWork.slots[slot].spot].z;
    }
}

// The same move for a slot that needs a whole area (BattleAdvanceCommandStep calls it for the slots
// whose inGear byte is set): only into an area nobody of its kind is in.
void BattleMoveGearSlotToTargetArea(u8 slot, u8 target) {
    u8 sel;
    s32 isParty;

    if (g_BattleStateWork.slots[slot].area == g_BattleStateWork.slots[target].area) {
        return;
    }
    isParty = slot < BATTLE_CHAR_SLOT_COUNT;
    if (target < BATTLE_CHAR_SLOT_COUNT) {
        sel = isParty ? 0x10 : 0x18;
    } else {
        sel = 0x10;
    }
    if (g_BattleCharSlots[g_BattleStateWork.slots[target].area + sel].users != 0) {
        return;
    }
    BattleLeaveSlotArea(slot);
    g_BattleStateWork.slots[slot].area = g_BattleStateWork.slots[target].area;
    g_BattleStateWork.slots[slot].spot = 0;
    g_BattleCharSlots[g_BattleStateWork.slots[slot].area + sel].users = 1;
    g_BattleCharSlots[g_BattleStateWork.slots[slot].area + sel].spots = 1;
    if (slot < BATTLE_CHAR_SLOT_COUNT) {
        g_BattleStateWork.slots[slot].x = g_BattleSlotLayout->home[g_BattleStateWork.slots[slot].area].x;
        g_BattleStateWork.slots[slot].z = g_BattleSlotLayout->home[g_BattleStateWork.slots[slot].area].z;
    } else {
        g_BattleStateWork.slots[slot].x = g_BattleSlotLayout->home[g_BattleStateWork.slots[slot].area].enemyX;
        g_BattleStateWork.slots[slot].z = g_BattleSlotLayout->home[g_BattleStateWork.slots[slot].area].enemyZ;
    }
}

void BattleLeaveSlotArea(u8 slot) {
    u8 sel;

    sel = (slot >= BATTLE_CHAR_SLOT_COUNT) * 8;
    if (g_BattleSlotMenuStatus[slot].inGear != 0) {
        sel |= 0x10;
    }
    g_BattleCharSlots[g_BattleSlotRecords[slot].area + sel].users--;
    g_BattleCharSlots[g_BattleSlotRecords[slot].area + sel].spots &= BattleSlotBitMaskInverted(g_BattleSlotRecords[slot].spot);
}

/* The body below reproduces retail's TRAMPOLINE, which plain spellings miss: the
   skip path is `j .Lstore` with `addu a2,v1` in its delay slot, placed BEFORE the
   find loop, and the loop's break branches back into it (cross-jumping of
   `sel = rec` from the else arm with `sel = i` from the break). It needs `sel` as
   a SEPARATE variable from `rec` that is NOT initialised before the if: on the
   loop-exhausted path the original leaves it undefined (retail's `sb $a2` there
   reads the same unset register), so this is the one body shape that matches - a
   well-defined `rec = i; break;` spelling has no second assignment for cse to
   merge and puts the loop straight after the test. */
void BattleClaimPartyGearArea(u8 slot) {
    u8 rec;
    u8 sel;
    s32 i;

    rec = g_BattleSlotRecords[slot].area;
    if (g_BattleCharSlots[rec + 0x10].users == 0) {
        sel = rec;
    } else {
        for (i = 0; i < 8; i++) {
            if (g_BattleCharSlots[i + 0x10].users == 0) {
                sel = i;
                break;
            }
        }
    }
    g_BattleSlotRecords[slot].area = sel;
    g_BattleSlotRecords[slot].spot = 0;
    g_BattleCharSlots[g_BattleSlotRecords[slot].area + 0x10].spots = 1;
    g_BattleCharSlots[g_BattleSlotRecords[slot].area + 0x10].users = 1;
    g_BattleSlotRecords[slot].x = g_BattleSlotLayout->home[g_BattleSlotRecords[slot].area].x;
    g_BattleSlotRecords[slot].z = g_BattleSlotLayout->home[g_BattleSlotRecords[slot].area].z;
}

u8 BattleIsEnemyGearInSlotArea(u8 slot) {
    return g_BattleAreaOccupancy[(((u8 *)g_BattleSlotRecords)[slot * BATTLE_ACTOR_SLOT_STRIDE] + 0x18) << 2];
}
// Draws the two sprite-column halves of the slot display: two package draws per half
// followed by the blend pass over the prims each one appended.
void BattleDrawSlotSpriteColumns(void) {
    s32 i;

    for (i = 0; i < 2; i++) {
        g_BattleSpriteColumnWork[0x5D74] += BattleDrawSpritePackage(g_BattleSlotSpriteColumnIds[i], (s32)(g_BattleSpriteColumnWork[0x5D74] * 0x50 + (0x1720 + (s32)g_BattleSpriteColumnWork)), 0xA0, 0x64);
    }
    g_BattleSpriteColumnWork[0x5D83] = g_BattlePrimStartIndex[0];
    g_BattleSpriteColumnWork[0x5D70] = BattleDrawSpritePackage(0xA8, (s32)(g_BattleSpriteColumnWork[0x5D70] * 0x50 + (s32)g_BattleSpriteColumnWork), 0xA0, 0x64);
    g_BattleSpriteColumnWork[0x5D92] = g_BattlePrimStartIndex[0];
    for (i = 0; i < g_BattleSpriteColumnWork[0x5D74]; i++) {
        BattleSetPrimGrey80BlendAdd((u8 *)((i * 2 + g_BattleSpriteColumnWork[0x5D83]) * 0x28 + (0x1720 + (s32)g_BattleSpriteColumnWork)));
    }
    for (i = 0; i < g_BattleSpriteColumnWork[0x5D70]; i++) {
        BattleSetPrimGrey80BlendAdd((u8 *)((i * 2 + g_BattleSpriteColumnWork[0x5D92]) * 0x28 + (s32)g_BattleSpriteColumnWork));
    }
    for (i = 2; i < 4; i++) {
        g_BattleSpriteColumnWork[0x5D7E] += BattleDrawSpritePackage(g_BattleSlotSpriteColumnIds[i], (s32)(g_BattleSpriteColumnWork[0x5D7E] * 0x50 + (0x2530 + (s32)g_BattleSpriteColumnWork)), 0xA0, 0x64);
    }
    g_BattleSpriteColumnWork[0x5D8D] = g_BattlePrimStartIndex[0];
    for (i = 0; i < g_BattleSpriteColumnWork[0x5D7E]; i++) {
        BattleSetPrimGrey80BlendSub((u8 *)((i * 2 + g_BattleSpriteColumnWork[0x5D8D]) * 0x28 + (0x2530 + (s32)g_BattleSpriteColumnWork)));
    }
}
void BattleSetupLinearMove(s32 startX, s32 startY, s32 targetX, s32 targetY) {
    s32 dx;
    s32 dy;

    g_BattleLerpStartX = startX;
    g_BattleLerpStartY = startY;
    g_BattleLerpTargetX = targetX;
    g_BattleLerpTargetY = targetY;
    if (targetX == startX || targetY == startY) {
        return;
    }
    if (targetX < startX) {
        dx = startX - targetX;
        g_BattleLerpDirX = 1;
    } else {
        dx = targetX - startX;
        g_BattleLerpDirX = 0;
    }
    if (targetY < startY) {
        dy = startY - targetY;
        g_BattleLerpDirY = 1;
    } else {
        dy = targetY - startY;
        g_BattleLerpDirY = 0;
    }
    if (dy <= dx) {
        g_BattleLerpStepX = 0x100;
        g_BattleLerpStepY = (dy << 8) / dx;
    } else {
        g_BattleLerpStepY = 0x100;
        g_BattleLerpStepX = (dx << 8) / dy;
    }
    g_BattleLerpFracX = 0;
    g_BattleLerpFracY = 0;
    g_BattleLerpStepsPerFrame = GameRandomByteRange(1, BATTLE_LERP_STEPS_PER_FRAME_MAX);
    g_BattleLerpDone = 0;
}
