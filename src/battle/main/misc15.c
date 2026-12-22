#include "common.h"
#include "main/game.h"
#include "battle/state.h"

// The sound the battle menu plays when it refuses an input; battle/main/misc12 holds the same
// define for the units that do not include include/battle/actor.h either.
#define BATTLE_SOUND_MENU_DENIED 0x4F
// Command byte of a command record that holds no command: the fill loop that runs before a
// command is queued writes it to every record's byte (battle/main/misc13 has the same define).
#define BATTLE_COMMAND_NONE 0xFF
// The low bits of a g_BattleCommandEntries flags word that pick the target mode.
#define BATTLE_COMMAND_TARGET_MODE_MASK 0x7
// The command id the four-slot menu and the two-slot one queue with a slot's action
// (BattleQueueCommandF3WithSlotMask and BattleActivateSelectedCommand write the same byte).
#define BATTLE_COMMAND_ID_SLOT 0xF3
// The bit of a 0x170-byte slot row's flags word that marks the slot as carrying a queued command.
#define BATTLE_COMMAND_ROW_FLAG_QUEUED 0x800
// The actor slots the u16 slot mask walks, party slots included: BATTLE_ACTOR_SLOT_COUNT and
// BATTLE_PARTY_SLOT_MASK are include/battle/actor.h's, which this unit does not include.
#define BATTLE_ACTOR_SLOT_COUNT 11
#define BATTLE_PARTY_SLOT_MASK 0x7
#define BATTLE_OTHER_SLOT_COUNT (BATTLE_ACTOR_SLOT_COUNT - MAX_PARTY_MEMBERS)
// The digits g_BattleNumberDigits holds, one per: BattleParseNumberToDigits walks them.
#define BATTLE_NUMBER_DIGIT_COUNT 9
// The bytes each actor owns in the two per-actor action tables (include/battle/actor.h's
// BattleRow, which this unit reads as the partial view below).
#define BATTLE_CELL_ACTION_BLOCK_SIZE 0x5F0
#define BATTLE_ACTION_BLOCK_SIZE 0x690
// The eight cells the four-slot command menu moves its cursor over, and the seven of them that
// hold a queued command: cell BATTLE_COMBO_STEP_MAX is the one that confirms.
#define BATTLE_COMBO_CELL_COUNT 8
#define BATTLE_COMBO_STEP_MAX 7

// One row of either action table: the target flags at +0, whose low bits pick the row's target
// mode and whose 0x1000/0x4000 bits pick the icon the menu draws.
typedef struct {
    /* 0x00 */ u16 targetFlags;
    /* 0x02 */ u8 unk2[0x15];
    /* 0x17 */ u8 comboCost;
    /* 0x18 */ u8 unk18[0x10];
} BattleActionRow; // Size: 0x28

// The word at +0 of one 0x170-byte slot row (g_BattleSlotBlockFlags): bit 0x800 keeps the slot's bit in the
// mask BattleQueueCommandF3WithSlotMask queues. src/battle/main/misc13.c declares the same row.
typedef struct {
    /* 0x000 */ u16 flags;
    /* 0x002 */ u8 unk2[0x16E];
} BattleCommandRow; // Size: 0x170

// Command slot descriptor: one 0x40-byte entry per battle actor slot, in the
// head array of the block g_BattleCommandQueue points at.
typedef struct {
    /* 0x00 */ u8 unk0[0x3C];
    /* 0x3C */ u8 targetSlot; // the actor slot this entry targets
    /* 0x3D */ u8 pad3D[3];
} BattleCommandSlot; // Size: 0x40

// Partial view of the battle command queue (g_BattleCommandQueue): the head slot array
// and the queued-command counter. src/battle/main/misc4.c holds the same block
// under the same name.
typedef struct {
    /* 0x000 */ BattleCommandSlot slots[4];
    /* 0x100 */ u8 unk100[0x1C4];
    /* 0x2C4 */ u8 queuedActionIds[8];
    /* 0x2CC */ u8 unk2CC[0xE];
    /* 0x2DA */ u8 count; // queued commands
    /* 0x2DB */ u8 commandFinished; // cleared while a queued command runs, set once it has finished
    /* 0x2DC */ u8 commandCostIndex;
    /* 0x2DD */ u8 unk2DD[9];
    /* 0x2E6 */ u8 commandId; // the picked command: indexes the 0x10-byte g_BattleCommandEntries rows
} BattleCommandQueue; // Size: 0x2E7

// Partial view of the per-frame battle display state (g_BattleDisplayState); the shared
// type is BattleWork in include/battle/battle_work.h.
typedef struct {
    /* 0x000 */ u8 unk0[0x7C];
    /* 0x07C */ u8 slotMarks[3]; // raised for each slot the action's target mask covers
    /* 0x07F */ u8 unk7F[0x1D];
    /* 0x09C */ u8 spriteColumnPending;
    /* 0x09D */ u8 menuColumnPending;
    /* 0x09E */ u8 cursorPending;
    /* 0x09F */ u8 unk9F[0x10];
    /* 0x0AF */ u8 actorSpriteActive;
    /* 0x0B0 */ u8 primFlags[4]; // per slot: prim flags the *PrimFlags*Slots pairs below raise
    /* 0x0B4 */ u8 unkB4[3];
    /* 0x0B7 */ u8 primState; // which prim set is up; BattleAddDisplayStatePrims switches five ways on it, 0 for none
    /* 0x0B8 */ u8 rectExpandActive[7]; // per slot: while set, the slot's rect grows toward its target size
    /* 0x0BF */ u8 rectExpandDone[7]; // per slot: set once w and h reached the target size
    /* 0x0C6 */ u8 pulseTriangleActive;
    /* 0x0C7 */ u8 unkC7[4];
    /* 0x0CB */ u8 primListsPending;
} BattleDisplayState; // Size: 0xCC

extern BattleCommandQueue *g_BattleCommandQueue;
extern u8 g_BattleNumberDigits[];
extern BattleDisplayState *g_BattleDisplayState;
extern u8 g_BattleSoundEnabled;
extern int ArchiveDataSync(void);
extern void BattlePlaySoundWithBaseId(u8 arg0);
extern s32 BattleUpdateFrame(void);
extern void BattleFreePacketPrimitives(void);
extern void BattleHidePulseTriangles(void);
extern void BattleFreeSlotBuffers(u8 arg0);
extern u16 BattleSlotBitMask(u8 arg0);
extern void BattleFocusCameraOnSlots(s32 slotMask);
extern void BattleApplySlotMaskToEffects(u16 arg0);
extern u16 BattleMaskHasSlotBit(u16 arg0, u8 arg1);
extern u16 BattleSlotBitMaskInverted(u8 arg0);
extern u8 g_BattleCommandCodes[];
extern u16 g_BattleCommandSlotMasks[];
extern u8 g_BattleCommandSlotIds[];
extern u8 g_BattleSlotBlockFlags[];
extern u8 g_BattleCommandGridIds[];
// The per-slot character id table the main exe holds (one byte per actor slot), which indexes
// g_GameState's condition rows: the battle overlay's g_BattleActorCharIds is a second copy.
extern u8 D_80059468[];
// One byte per command slot of the entry the four-slot menu queued (the cell it was picked at).
extern u8 g_BattleComboPickedCells[];
typedef struct {
    /* 0x0 */ u16 flags; // & 7 picks the target mode, 0xF and 0x1000/0x4000 pick the drawn icon
    /* 0x2 */ u8 pad2[0xE];
} BattleCommandEntry; // Size: 0x10

extern BattleCommandEntry g_BattleCommandEntries[];
extern u8 g_BattleCommandGridAltUses[];
extern u8 g_BattleCommandGridAltIds[];
extern u8 BattleRunTargetSlotSelection(u16 arg0, u8 arg1, u8 arg2);
extern s32 BattleIsAmmoForEquippedWeapon(); // called without a prototype
extern u16 BattleMaskHasStatusBit(u16 mask, u8 idx);
extern void BattleLoadAmmo(); // called without a prototype
extern u16 g_BattleActionSlotMask[]; // the array view keeps its address in a register, as retail does
extern u16 g_BattleActionParam;
// g_BattleSlotMenuStatus[0].inGear, for code that steps a byte offset
extern u8 g_BattleSlotFlags[];
extern u16 g_BattleTargetSlotMask;
extern u8 g_BattleTargetSlot;
extern u8 g_BattleCharacterActionRows[];
extern u8 g_BattleSlotMps[];
extern u8 g_BattleSlotMaxHps[];
// The count byte at offset 0x13 of each action row, which retail reaches through its own label
// (the first row's, D_800CDD40 + 0x13 and D_800CEF10 + 0x13).
extern u8 g_BattleCharacterRowCosts[];
extern u8 g_BattleGearRowCosts[];
extern u8 g_BattleSlotBlockFlags[];
extern u8 g_BattleActorCharIds[];
extern u8 g_BattleGearActionRows[];
extern void BattleClearQueuedCommandAmounts(void);
extern void BattleSetSlotRegistersFromActor(u8 arg0, u8 arg1);
extern void BattleQueueCommandFE(u8 arg0);
extern void BattleResolveQueuedCommand(u8 arg0);
extern void BattleBeginActorAction(u8 arg0, u16 arg1, u16 arg2);
extern s32 BattleFindLowestCountdownOtherSlot(u8 arg0);
extern void BattleInitActorSlotAnimation(s32 arg0, s32 slot, s32 arg2, s32 arg3);
extern u8 BattleRunComboMenu(u8 arg0);
extern void BattleNoOpCallback(); // called without a prototype
extern s32 BattleBuildPathToSlotArea(u8 from, u8 to);
extern void BattleMoveSlotToTargetArea(u8 arg0, u8 arg1);
extern void BattleBeginSlotApproach(u8 arg0);
extern u8 g_BattleQueuedCommandsRunning;
extern u8 g_BattleRestorePilotStats;
extern u8 g_BattleCommandCellRow;
extern u8 g_BattleCommandCellColumn;

// Partial view of the battle command cell state based at g_BattleRevivedSlotFlags: the command flags
// word, the per-cell use counters (g_BattleCommandCellUses) and the per-cell command ids
// (D_800D2CE0, which the rest of the code reaches as g_BattleCommandGridIds), the last
// two indexed by the cursor cell.
typedef struct {
    /* 0x00 */ u16 flags;
    /* 0x02 */ u8 unk2[0x10];
    /* 0x12 */ u8 uses[0x30];
    /* 0x42 */ u8 ids[0x10];
} BattleCommandCellState; // Size: 0x52

extern BattleCommandCellState g_BattleRevivedSlotFlags;

void BattlePlaySoundIfEnabled(u8 soundId) {
    if (g_BattleSoundEnabled != 0) {
        BattlePlaySoundWithBaseId(soundId);
    }
}
void BattleParseNumberToDigits(u32 value) {
    s32 i;
    u32 divisor;

    divisor = 100000000;
    for (i = 0; i < BATTLE_NUMBER_DIGIT_COUNT; i++) {
        g_BattleNumberDigits[i] = value / divisor;
        value %= divisor;
        divisor /= 10;
    }
    for (i = 1; i < BATTLE_NUMBER_DIGIT_COUNT; i++) {
        if (g_BattleNumberDigits[i] == 0) {
            g_BattleNumberDigits[i - 1] = 0xFF;
        } else {
            if (g_BattleNumberDigits[i - 1] == 0) {
                g_BattleNumberDigits[i - 1] = 0xFF;
            }
            break;
        }
    }
}
void BattleSetArchive20Entry0(void) {
    ArchiveSetIndex(0x20, 0);
}
void BattleSetArchive20Entry2(void) {
    ArchiveSetIndex(0x20, 2);
}
void BattleSetArchive20Entry3(void) {
    ArchiveSetIndex(0x20, 3);
}
void *BattleAllocHeapBlock(s32 size, s32 flags) {
    HeapChangeCurrentUser(2, 0);
    return HeapAlloc(size, flags);
}
void *BattleAllocTextBuffer(s32 width) {
    HeapChangeCurrentUser(2, 0);
    return HeapAlloc((width + 3) * 26, 0);
}
void BattleWaitForArchiveSync(void) {
    while (ArchiveDataSync() != 0) {
        BattleUpdateFrame();
    }
}
void BattleQueueCommandF3WithSlotMask(u16 slotMask, u8 actorSlot) {
    u16 mask;
    s32 i;
    s32 off;
    u8 idx;

    mask = slotMask & ~BATTLE_PARTY_SLOT_MASK;
    for (i = 0, off = MAX_PARTY_MEMBERS * sizeof(BattleCommandRow); i < BATTLE_OTHER_SLOT_COUNT; i++) {
        idx = i + MAX_PARTY_MEMBERS;
        if (BattleMaskHasSlotBit(mask, idx) != 0) {
            if ((((BattleCommandRow *)(g_BattleSlotBlockFlags + off))->flags & 0x800) == 0) {
                mask &= BattleSlotBitMaskInverted(idx);
            }
        }
        off += sizeof(BattleCommandRow);
    }
    if (mask == 0) {
        return;
    }
    g_BattleCommandCodes[g_BattleCommandQueue->count * sizeof(BattleCommandRecord)] = actorSlot;
    g_BattleCommandSlotIds[g_BattleCommandQueue->count * sizeof(BattleCommandRecord)] = 0xF3;
    g_BattleCommandSlotMasks[g_BattleCommandQueue->count * 36] = mask;
    g_BattleCommandQueue->count = g_BattleCommandQueue->count + 1;
}

// Fills the 32 command records with BATTLE_COMMAND_NONE, then queues the
// command the cursor picked (commandId picks the row, actorSlot the acting actor slot) and
// spins until the queued command has finished.
void BattleQueueOneActorCommand(u8 actorSlot) {
    s32 off;
    s32 i;
    u16 mask;
    u16 targetMode;
    BattleActionRow *pRow;

    g_BattleSoundEnabled = 0;
    BattleApplySlotMaskToEffects(0);
    for (i = 0; i < BATTLE_COMMAND_RECORD_COUNT; i++) {
        g_BattleCommandRecords[i].command = 0xFF;
    }
    if (g_BattleSlotMenuStatus[actorSlot].inGear == 0) {
        g_BattleCommandQueue->commandCostIndex = g_BattleCommandQueue->commandId + 0x17;
        off = (g_BattleCommandQueue->commandId + 0x16) * sizeof(BattleActionRow) +
              actorSlot * BATTLE_CELL_ACTION_BLOCK_SIZE;
        pRow = (BattleActionRow *)(g_BattleCharacterActionRows + off);
        targetMode = pRow->targetFlags & BATTLE_COMMAND_TARGET_MODE_MASK;
    } else {
        g_BattleCommandQueue->commandCostIndex = g_BattleCommandQueue->commandId + 0x16;
        off = (g_BattleCommandQueue->commandId + 0x15) * sizeof(BattleActionRow) +
              actorSlot * BATTLE_ACTION_BLOCK_SIZE;
        pRow = (BattleActionRow *)(g_BattleGearActionRows + off);
        targetMode = pRow->targetFlags & BATTLE_COMMAND_TARGET_MODE_MASK;
    }
    if (targetMode != 0) {
        mask = g_BattleTargetSlotMask;
    } else {
        mask = BattleSlotBitMask(g_BattleTargetSlot);
    }
    BattleQueueCommandF3WithSlotMask(mask, actorSlot);
    BattleClearQueuedCommandAmounts();
    BattleBeginActorAction(actorSlot, mask, g_BattleCommandQueue->commandCostIndex - 1);
    BattleResolveQueuedCommand(g_BattleCommandQueue->count);
    mask = BattleSlotBitMask(actorSlot);
    BattleFocusCameraOnSlots(g_BattleActionSlotMask[0] | mask);
    BattleInitActorSlotAnimation(1, actorSlot, g_BattleCommandQueue->slots[actorSlot].targetSlot, BattleFindLowestCountdownOtherSlot(actorSlot));
    g_BattleCommandSlotIds[g_BattleCommandQueue->count * sizeof(BattleCommandRecord)] = g_BattleActionParam;
    g_BattleCommandCodes[g_BattleCommandQueue->count * sizeof(BattleCommandRecord)] = actorSlot;
    g_BattleCommandRecords[g_BattleCommandQueue->count].slotMask = g_BattleActionSlotMask[0];
    for (i = MAX_PARTY_MEMBERS; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
        if (BattleMaskHasSlotBit(g_BattleActionSlotMask[0], i) != 0) {
            BattleSetSlotRegistersFromActor(actorSlot, i);
        }
    }
    g_BattleCommandQueue->count = g_BattleCommandQueue->count + 1;
    BattleQueueCommandFE(actorSlot);
    while (g_BattleCommandQueue->commandFinished == 0) {
        BattleUpdateFrame();
    }
}

void BattleClearPrimFlagsFourSlots(u8 keepHidden) {
    g_BattleDisplayState->spriteColumnPending = g_BattleDisplayState->menuColumnPending = g_BattleDisplayState->cursorPending = 0;
    g_BattleDisplayState->primFlags[0] = g_BattleDisplayState->primFlags[1] = g_BattleDisplayState->primFlags[2] = g_BattleDisplayState->primFlags[3] = 0;
    g_BattleDisplayState->primState = 0;
    if (keepHidden == 0) {
        g_BattleDisplayState->primListsPending = 1;
    }
}
void BattleSetPrimFlagsFourSlots(u8 actorSlot) {
    u16 slotMask;

    g_BattleDisplayState->spriteColumnPending = g_BattleDisplayState->menuColumnPending = g_BattleDisplayState->cursorPending = 1;
    g_BattleDisplayState->primFlags[0] = g_BattleDisplayState->primFlags[1] = g_BattleDisplayState->primFlags[2] = g_BattleDisplayState->primFlags[3] = 1;
    g_BattleDisplayState->primState = 1;
    slotMask = BattleSlotBitMask(actorSlot) | BattleSlotBitMask(g_BattleCommandQueue->slots[actorSlot].targetSlot);
    BattleFocusCameraOnSlots(slotMask);
    BattleApplySlotMaskToEffects(BattleSlotBitMask(g_BattleCommandQueue->slots[actorSlot].targetSlot));
}
// Charges actorSlot's action budget (a u16 per slot) for the cell at (column, row): the row
// comes from the party action table or, for a slot whose flags are set, the gear one, and it
// yields both the argument BattleRunTargetSlotSelection picks the target with and the cost. The
// cost is charged only when the character carries the row's status bit and the target selection
// ran; otherwise the menu-denied sound plays. Returns 1 when the cost was paid.
u8 BattleTrySpendSlotMp(u8 actorSlot, u8 column, u8 row) {
    u8 result;
    u8 refused;
    u8 known;
    u16 targetFlags;
    u8 mpCost;
    s32 off;
    u8 bitIndex;

    result = 0;
    refused = 1;
    known = 0;
    if (g_BattleSlotMenuStatus[actorSlot].inGear == 0) {
        bitIndex = column + row * 2;
        off = (row * 2 + column + 0x16) * sizeof(BattleActionRow) + actorSlot * BATTLE_CELL_ACTION_BLOCK_SIZE;
        targetFlags = ((BattleActionRow *)(g_BattleCharacterActionRows + off))->targetFlags;
        mpCost = g_BattleCharacterRowCosts[off];
        known = BattleMaskHasStatusBit((u16)g_GameState.conditionRows[g_BattleActorCharIds[actorSlot]].characterConditionMask, bitIndex) != 0;
    } else {
        bitIndex = column + row * 2;
        off = (row * 2 + column + 0x15) * sizeof(BattleActionRow) + actorSlot * BATTLE_ACTION_BLOCK_SIZE;
        targetFlags = ((BattleActionRow *)(g_BattleGearActionRows + off))->targetFlags;
        mpCost = g_BattleGearRowCosts[off];
        if (BattleMaskHasStatusBit((u16)g_GameState.conditionRows[g_BattleActorCharIds[actorSlot]].gearConditionMask, bitIndex) != 0) {
            known = 1;
        }
    }
    // The three accesses to this row's flags word spell the same address through different labels
    // (gcc merges a repeated symbol + index address into one register and drops three instructions).
    if (*(u16 *)(g_BattleSlotMps + actorSlot * sizeof(BattleCommandRow)) >= mpCost && known != 0) {
        BattleClearPrimFlagsFourSlots(1);
        g_BattleDisplayState->pulseTriangleActive = 1;
        if (BattleRunTargetSlotSelection(targetFlags, actorSlot, 0) != 0) {
            *(u16 *)(g_BattleSlotMaxHps + actorSlot * sizeof(BattleCommandRow) + 2) =
                *(u16 *)(g_BattleSlotBlockFlags + actorSlot * sizeof(BattleCommandRow) + 0x1C) - mpCost;
            result = 1;
        } else {
            g_BattleDisplayState->pulseTriangleActive = 0;
            BattleSetPrimFlagsFourSlots(actorSlot);
        }
        refused = 0;
    }
    if (refused != 0) {
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
    }
    return result;
}

extern u8 g_BattleMenuEvent;
extern u8 g_BattleCursorScrollState;
extern s32 g_BattleCursorScrollY;
extern u8 BattleTrySpendSlotMp(u8 arg0, u8 arg1, u8 arg2);
extern void BattleInitSlotGraphics(s32 arg0, s32 arg1, s32 arg2, s32 arg3, u16 arg4, u8 arg5, u8 arg6);
extern void BattleBuildAbilityMenu(u8 arg0);
extern void BattleInitPulseTrianglePrims(void);
extern void BattleDrawAbilityDetailIfLearned(u8 arg0, u8 arg1, u8 arg2);
extern void BattleBuildSpriteColumn8(s32 arg0);
extern void BattleDrawAbilityListText(s32 arg0);
extern void BattleStepAnimatedCursorPrim(s32 arg0, s32 arg1, s32 *pIndex, u8 *pCount);

u8 BattleRunFourSlotCommandMenu(u8 actorSlot) {
    u8 i;
    u8 j;
    u8 result;
    u8 prevI;
    u8 prevJ;
    s32 prevY;
    s32 primIndex;
    u8 primCount;
    u32 iv;

    i = 0;
    j = 0;
    prevI = 0xFF;
    prevJ = 0xFF;
    prevY = 0xFFFF;
    result = 2;
    primIndex = 4;
    primCount = 0;
    g_BattleCursorScrollY = 0;
    g_BattleCursorScrollState = 0;
    g_BattleDisplayState->primListsPending = 0;
    BattleInitSlotGraphics(0, 0x1C, 0xA0, 0xAC, 0x38, 0, 1);
    BattleInitSlotGraphics(1, 0x20, 0x2C, 0x118, 0x70, 0, 1);
    BattleInitSlotGraphics(2, 0xD0, 0xA4, 0x50, 0x18, 0, 1);
    BattleInitSlotGraphics(3, 0xE6, 0xC0, 0x4C, 0x18, 0, 1);
    BattleBuildAbilityMenu(actorSlot);
    BattleInitPulseTrianglePrims();
    do {
        if (i != prevI || j != prevJ) {
            BattleDrawAbilityDetailIfLearned(actorSlot, i, j);
            prevI = i;
            prevJ = j;
        }
        if (g_BattleCursorScrollY != prevY) {
            BattleBuildSpriteColumn8(g_BattleCursorScrollY);
            BattleDrawAbilityListText(g_BattleCursorScrollY);
            prevY = g_BattleCursorScrollY;
        }
        iv = i;
        BattleStepAnimatedCursorPrim((iv & 1) * 128 + (iv & 1) * 4 + 0x2A, (iv >> 1) * 16 + 0x38, &primIndex, &primCount);
        BattleUpdateFrame();
        switch (g_BattleMenuEvent) {
        case 5:
            result = 0;
            break;
        case 4:
            if (BattleTrySpendSlotMp(actorSlot, i, j) != 0) {
                result = 1;
                g_BattleCommandQueue->commandId = i + j * 2;
            }
            break;
        case 0:
            if (j * 2 + i != 0xF) {
                if (i + 1 == 0xC) {
                    g_BattleCursorScrollState = 1;
                } else {
                    i++;
                }
            }
            break;
        case 2:
            if (j * 2 + i > 0) {
                if (i == 0 && j != 0) {
                    g_BattleCursorScrollState = 2;
                } else {
                    i--;
                }
            }
            break;
        case 1:
            if (j * 2 + i < 0xE) {
                if (i + 2 >= 0xC) {
                    g_BattleCursorScrollState = 3;
                } else {
                    i += 2;
                }
            }
            break;
        case 3:
            if (j * 2 + i >= 2) {
                if (i < 2 && j != 0) {
                    g_BattleCursorScrollState = 4;
                } else {
                    i -= 2;
                }
            }
            break;
        }
        // Each arm stores the same expression it compares against, so the scroll
        // target is computed once and reaches the store in the compare's register.
        switch (g_BattleCursorScrollState) {
        case 1:
            if (g_BattleCursorScrollY >= (j + 1) * 16) {
                g_BattleCursorScrollY = (j + 1) * 16;
                j++;
                i--;
                g_BattleCursorScrollState = 0;
            }
            break;
        case 2:
            if (g_BattleCursorScrollY < (j - 1) * 16) {
                g_BattleCursorScrollY = (j - 1) * 16;
                j--;
                i++;
                g_BattleCursorScrollState = 0;
            }
            break;
        case 3:
            if (g_BattleCursorScrollY >= (j + 1) * 16) {
                g_BattleCursorScrollY = (j + 1) * 16;
                j++;
                g_BattleCursorScrollState = 0;
            }
            break;
        case 4:
            if (g_BattleCursorScrollY < (j - 1) * 16) {
                g_BattleCursorScrollY = (j - 1) * 16;
                j--;
                g_BattleCursorScrollState = 0;
            }
            break;
        }
    } while (result == 2);
    BattleClearPrimFlagsFourSlots(result);
    BattleFreePacketPrimitives();
    BattleHidePulseTriangles();
    BattleFreeSlotBuffers(0);
    BattleFreeSlotBuffers(1);
    BattleFreeSlotBuffers(2);
    BattleFreeSlotBuffers(3);
    return result;
}
void BattleActivateSelectedCommand(u8 actorSlot) {
    s32 targetMode;
    u16 mask;
    s32 i;
    BattleCommandCellState *pCell;
    u8 *pUses;
    u8 *pIds;

    g_BattleSoundEnabled = 0;
    BattleApplySlotMaskToEffects(0);
    for (i = 0; i < BATTLE_COMMAND_RECORD_COUNT; i++) {
        g_BattleCommandRecords[i].command = BATTLE_COMMAND_NONE;
    }
    BattleInitActorSlotAnimation(1, actorSlot, g_BattleCommandQueue->slots[actorSlot].targetSlot, BattleFindLowestCountdownOtherSlot(actorSlot));
    targetMode = g_BattleCommandEntries[g_BattleCommandQueue->commandId].flags & BATTLE_COMMAND_TARGET_MODE_MASK;
    if (targetMode != 0) {
        mask = g_BattleTargetSlotMask;
    } else {
        mask = BattleSlotBitMask(g_BattleTargetSlot);
    }
    BattleQueueCommandF3WithSlotMask(mask, actorSlot);
    BattleClearQueuedCommandAmounts();
    BattleBeginAction(actorSlot, mask, g_BattleCommandQueue->commandId);
    pCell = &g_BattleRevivedSlotFlags;
    if ((pCell->flags & 0x8000) == 0) {
        pUses = pCell->uses;
        if (--pUses[g_BattleCommandCellRow * 2 + g_BattleCommandCellColumn] == 0) {
            pIds = pCell->ids;
            pIds[g_BattleCommandCellRow * 2 + g_BattleCommandCellColumn] = 0;
        }
    }
    g_BattleRestorePilotStats = 1;
    BattleResolveQueuedCommand(g_BattleCommandQueue->count);
    g_BattleRestorePilotStats = 0;
    g_BattleCommandSlotIds[g_BattleCommandQueue->count * sizeof(BattleCommandRecord)] = 0xF5;
    g_BattleCommandSlotMasks[g_BattleCommandQueue->count * 36] = g_BattleActionParam;
    g_BattleCommandCodes[g_BattleCommandQueue->count * sizeof(BattleCommandRecord)] = actorSlot;
    g_BattleCommandRecords[g_BattleCommandQueue->count].slotMask = g_BattleActionSlotMask[0];
    for (i = MAX_PARTY_MEMBERS; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
        if (BattleMaskHasSlotBit(g_BattleActionSlotMask[0], i) != 0) {
            BattleSetSlotRegistersFromActor(actorSlot, i);
        }
    }
    g_BattleCommandQueue->count = g_BattleCommandQueue->count + 1;
    BattleQueueCommandFE(actorSlot);
    while (g_BattleCommandQueue->commandFinished == 0) {
        BattleUpdateFrame();
    }
    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (BattleMaskHasSlotBit(mask, i) != 0) {
            g_BattleDisplayState->slotMarks[i] = 1;
        }
    }
}
void BattleClearPrimFlagsTwoSlots(u8 keepHidden) {
    g_BattleDisplayState->spriteColumnPending = g_BattleDisplayState->menuColumnPending = g_BattleDisplayState->cursorPending = 0;
    g_BattleDisplayState->primFlags[0] = g_BattleDisplayState->primFlags[1] = 0;
    g_BattleDisplayState->primState = 0;
    if (keepHidden == 0) {
        g_BattleDisplayState->primListsPending = 1;
    }
}
void BattleSetPrimFlagsTwoSlots(u8 actorSlot) {
    u16 slotMask;

    g_BattleDisplayState->spriteColumnPending = g_BattleDisplayState->menuColumnPending = g_BattleDisplayState->cursorPending = 1;
    g_BattleDisplayState->primFlags[0] = g_BattleDisplayState->primFlags[1] = 1;
    g_BattleDisplayState->primState = 2;
    slotMask = BattleSlotBitMask(actorSlot) | BattleSlotBitMask(g_BattleCommandQueue->slots[actorSlot].targetSlot);
    BattleFocusCameraOnSlots(slotMask);
    BattleApplySlotMaskToEffects(BattleSlotBitMask(g_BattleCommandQueue->slots[actorSlot].targetSlot));
}
s32 BattleActivateTwoSlotCommand(u8 actorSlot, u8 column, u8 row, u8 page) {
    u8 commandId;
    u16 targetFlags;
    s32 result;

    result = 0;
    targetFlags = g_BattleCommandEntries[g_BattleCommandGridIds[row * 2 + column]].flags;
    if (page == 0) {
        commandId = g_BattleCommandGridIds[row * 2 + column];
    } else {
        commandId = g_BattleCommandGridAltIds[row * 2 + column];
    }
    if (commandId != 0) {
        if (page == 0) {
            BattleClearPrimFlagsTwoSlots(1);
            g_BattleDisplayState->pulseTriangleActive = 1;
            if (BattleRunTargetSlotSelection(targetFlags, actorSlot, 0) != 0) {
                result = 1;
            } else {
                g_BattleDisplayState->pulseTriangleActive = 0;
                BattleSetPrimFlagsTwoSlots(actorSlot);
            }
        } else if (BattleIsAmmoForEquippedWeapon(commandId - 0x32) != 0) {
            BattleLoadAmmo(commandId);
            commandId = g_BattleCommandGridAltUses[row * 2 + column] - 1;
            g_BattleCommandGridAltUses[row * 2 + column] = commandId;
            if (commandId == 0) {
                g_BattleCommandGridAltIds[row * 2 + column] = 0;
            }
            result = 2;
        }
    } else {
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
    }
    return result;
}
extern void BattleBuildCommandGridText(u8 arg0, u8 arg1, u8 arg2);
extern void BattleDrawMenuCell(u8 arg0, u8 arg1, u8 arg2);
extern void BattleDrawColumnSpriteCells(s32 arg0);
extern void BattleDrawItemListText(s32 arg0);

u8 BattleRunTwoSlotCommandMenu(u8 actorSlot) {
    u8 i;
    u8 j;
    u8 prevI;
    u8 prevJ;
    s32 prevY;
    u8 result;
    /* pagePending and page are bytes on purpose: typed as words, cse shares pagePending's
       constant 1 with the 7th argument of the two calls and retail's `li s0,1` disappears. */
    u8 pagePending;
    u8 page;
    u8 redraw;
    s32 primIndex;
    u8 primCount;
    u32 iv;
    u8 activation;

    i = 0;
    j = 0;
    prevI = 0xFF;
    prevJ = 0xFF;
    prevY = 0xFFFF;
    result = 2;
    pagePending = 1;
    page = 0;
    redraw = 1;
    primIndex = 4;
    primCount = 0;
    g_BattleCursorScrollY = 0;
    g_BattleCursorScrollState = 0;
    g_BattleDisplayState->primListsPending = 0;
    BattleInitSlotGraphics(0, 0x20, 0x58, 0x118, 0x78, 0, 1);
    BattleInitSlotGraphics(1, 0x10, 0x2C, 0x128, 0x28, 0, 1);
    BattleInitPulseTrianglePrims();
    do {
        if (pagePending != 0) {
            BattleBuildCommandGridText(actorSlot, pagePending - 1, redraw);
            page = pagePending - 1;
            pagePending = 0;
            redraw = 0;
        }
        if (i != prevI || j != prevJ) {
            BattleDrawMenuCell(i, j, page);
            prevI = i;
            prevJ = j;
        }
        if (g_BattleCursorScrollY != prevY) {
            BattleDrawColumnSpriteCells(g_BattleCursorScrollY / 13 * 2);
            BattleDrawItemListText(g_BattleCursorScrollY);
            prevY = g_BattleCursorScrollY;
        }
        iv = i;
        BattleStepAnimatedCursorPrim((iv & 1) * 128 | ((iv & 1) * 2 + 0x2A), (iv >> 1) * 13 + 0x63,
                                     &primIndex, &primCount);
        BattleUpdateFrame();
        switch (g_BattleMenuEvent) {
        case 5:
            result = 0;
            break;
        case 4:
            activation = BattleActivateTwoSlotCommand(actorSlot, i, j, page);
            switch (activation) {
            case 1:
                g_BattleCommandQueue->commandId = g_BattleCommandGridIds[j * 2 + i];
                g_BattleCommandCellColumn = i;
                g_BattleCommandCellRow = j;
                result = 1;
                break;
            case 2:
                pagePending = 2;
                break;
            }
            break;
        case 0:
            if (j * 2 + i != 0x2F) {
                if (i + 1 == 0x10) {
                    g_BattleCursorScrollState = 1;
                } else {
                    i++;
                }
            }
            break;
        case 2:
            if (j * 2 + i > 0) {
                if (i == 0 && j != 0) {
                    g_BattleCursorScrollState = 2;
                } else {
                    i--;
                }
            }
            break;
        case 1:
            if (j * 2 + i < 0x2E) {
                if (i + 2 >= 0x10) {
                    g_BattleCursorScrollState = 3;
                } else {
                    i += 2;
                }
            }
            break;
        case 3:
            if (j * 2 + i >= 2) {
                if (i < 2 && j != 0) {
                    g_BattleCursorScrollState = 4;
                } else {
                    i -= 2;
                }
            }
            break;
        }
        switch (g_BattleCursorScrollState) {
        case 1:
            g_BattleCursorScrollY = (j + 1) * 13;
            j++;
            i--;
            g_BattleCursorScrollState = 0;
            break;
        case 2:
            g_BattleCursorScrollY = (j - 1) * 13;
            j--;
            i++;
            g_BattleCursorScrollState = 0;
            break;
        case 3:
            g_BattleCursorScrollY = (j + 1) * 13;
            j++;
            g_BattleCursorScrollState = 0;
            break;
        case 4:
            g_BattleCursorScrollY = (j - 1) * 13;
            j--;
            g_BattleCursorScrollState = 0;
            break;
        }
    } while (result == 2);
    BattleClearPrimFlagsTwoSlots(result);
    BattleFreePacketPrimitives();
    BattleHidePulseTriangles();
    BattleFreeSlotBuffers(0);
    BattleFreeSlotBuffers(1);
    return result;
}

void BattleFreeSlotPrims(u8 freeBuffers) {
    g_BattleDisplayState->spriteColumnPending = g_BattleDisplayState->menuColumnPending = g_BattleDisplayState->cursorPending = 0;
    g_BattleDisplayState->primState = 0;
    if (freeBuffers != 0) {
        g_BattleDisplayState->pulseTriangleActive = 0;
        BattleFreeSlotBuffers(0);
        BattleFreeSlotBuffers(1);
        BattleUpdateFrame();
        BattleFreePacketPrimitives();
        BattleHidePulseTriangles();
    } else {
        g_BattleDisplayState->primFlags[0] = g_BattleDisplayState->primFlags[1] = 0;
    }
}
void BattleSetPrimFlagsTwoSlotsMode3(u8 actorSlot) {
    u16 slotMask;

    g_BattleDisplayState->spriteColumnPending = g_BattleDisplayState->menuColumnPending = g_BattleDisplayState->cursorPending = 1;
    g_BattleDisplayState->primState = 3;
    g_BattleDisplayState->primFlags[0] = g_BattleDisplayState->primFlags[1] = 1;
    slotMask = BattleSlotBitMask(actorSlot) | BattleSlotBitMask(g_BattleCommandQueue->slots[actorSlot].targetSlot);
    BattleFocusCameraOnSlots(slotMask);
    BattleApplySlotMaskToEffects(BattleSlotBitMask(g_BattleCommandQueue->slots[actorSlot].targetSlot));
}
// The four-slot command menu's exit phase: BattleRunComboMenu's return value picks the branch -- a
// cancelled or confirmed menu just clears the display, otherwise this walks the commands the
// player queued (g_BattleCommandQueue->queuedActionIds) and queues each one as a battle command, then
// waits for the queue to run dry. Returns 1 while the queued commands are being run, 0 when
// the menu ended without any.
u8 BattleRunQueuedSlotCommands(u8 actorSlot) {
    s32 result;
    s32 i;
    s32 off;

    result = 1;
    if ((BattleRunComboMenu(actorSlot) & 0xFF) != 0) {
        BattleNoOpCallback(actorSlot, 0x100);
        BattleFreeSlotPrims(1);
        g_BattleDisplayState->primListsPending = result;
        result = 0;
    } else {
        BattleNoOpCallback(actorSlot, 0x80);
        g_BattleDisplayState->actorSpriteActive = 0;
        BattleFreeSlotPrims(1);
        g_BattleSoundEnabled = 0;
        BattleApplySlotMaskToEffects(0);
        g_BattleCommandQueue->slots[actorSlot].targetSlot = g_BattleTargetSlot;
        BattleBuildPathToSlotArea(actorSlot, g_BattleCommandQueue->slots[actorSlot].targetSlot);
        g_BattleQueuedCommandsRunning = result;
        BattleBeginSlotApproach(actorSlot);
        if ((((BattleCommandRow *)(g_BattleSlotBlockFlags + g_BattleCommandQueue->slots[actorSlot].targetSlot * sizeof(BattleCommandRow)))->flags & BATTLE_COMMAND_ROW_FLAG_QUEUED) != 0) {
            g_BattleCommandCodes[g_BattleCommandQueue->count * sizeof(BattleCommandRecord)] = actorSlot;
            g_BattleCommandSlotIds[g_BattleCommandQueue->count * sizeof(BattleCommandRecord)] = BATTLE_COMMAND_ID_SLOT;
            g_BattleCommandSlotMasks[g_BattleCommandQueue->count * 36] = BattleSlotBitMask(g_BattleCommandQueue->slots[actorSlot].targetSlot);
            g_BattleCommandQueue->count = g_BattleCommandQueue->count + 1;
        }
        for (i = 0; i < BATTLE_COMBO_STEP_MAX; i++) {
            if (g_BattleCommandQueue->queuedActionIds[i] != BATTLE_COMMAND_NONE) {
                g_BattleCommandQueue->commandCostIndex = g_BattleCommandQueue->queuedActionIds[i] + 8;
                BattleBeginActorAction(actorSlot, BattleSlotBitMask(g_BattleCommandQueue->slots[actorSlot].targetSlot), g_BattleCommandQueue->commandCostIndex - 1);
                BattleResolveQueuedCommand(g_BattleCommandQueue->count);
                // The queue count is re-read for each of the two records: the store between
                // them can alias the queue, so the second index is not the first one's value.
                off = g_BattleCommandQueue->count * sizeof(BattleCommandRecord);
                g_BattleCommandSlotIds[off] = g_BattleCommandQueue->commandCostIndex - 1;
                off = g_BattleCommandQueue->count * sizeof(BattleCommandRecord);
                g_BattleCommandCodes[off] = actorSlot;
                g_BattleCommandRecords[g_BattleCommandQueue->count].slotMask = g_BattleActionSlotMask[0];
                g_BattleCommandQueue->count = g_BattleCommandQueue->count + 1;
            }
        }
        BattleQueueCommandFE(actorSlot);
        BattleMoveSlotToTargetArea(actorSlot, g_BattleCommandQueue->slots[actorSlot].targetSlot);
        while (g_BattleCommandQueue->commandFinished == 0) {
            BattleUpdateFrame();
        }
    }
    return result;
}

// Command-combo menu: draws the slot's commands, lets the player queue them within the cost budget,
// returns 0/1 for confirmed/cancelled.
u8 BattleRunComboMenu(u8 actorSlot) {
    u8 cmdIdx[16];
    u8 cmdCost[16];
    u8 backup[8];
    s32 primIndex;
    u8 primCount;
    u8 dirty;
    u8 *pCost;
    s32 rowOff;
    u8 remaining;
    u8 cursor;
    u8 picked;
    s32 result;
    s32 i;
    s32 cellCount;
    u32 cell;

    result = 0;
    cursor = 0;
    dirty = 1;
    picked = 0;
    remaining = g_BattleSlotMenuStatus[actorSlot].storedGauge;
    primIndex = 4;
    primCount = 0;
    g_BattleDisplayState->primListsPending = 0;
    for (i = 0; i < BATTLE_COMBO_STEP_MAX; i++) {
        cmdIdx[i] = BATTLE_COMMAND_NONE;
        cmdCost[i] = 0;
        g_BattleCommandQueue->queuedActionIds[i] = BATTLE_COMMAND_NONE;
        g_BattleComboPickedCells[i] = BATTLE_COMMAND_NONE;
    }
    // the menu has 8 cells; the upper half of both tables is spare
    for (i = BATTLE_COMBO_CELL_COUNT; i < 16; i++) {
        cmdIdx[i] = 0;
    }
    cellCount = 0;
    for (i = 0; i < BATTLE_COMBO_STEP_MAX; i++) {
        if (BattleMaskHasStatusBit(g_GameState.conditionRows[D_80059468[actorSlot]].commandMask, i) != 0) {
            pCost = &cmdCost[cellCount];
            cmdIdx[cellCount] = i;
            rowOff = (i + BATTLE_COMBO_STEP_MAX) * sizeof(BattleActionRow) + actorSlot * BATTLE_CELL_ACTION_BLOCK_SIZE;
            *pCost = ((BattleActionRow *)(g_BattleCharacterActionRows + rowOff))->comboCost;
            cellCount++;
        }
    }
    BattleInitSlotGraphics(0, 0x16, 0x5C, 0x122, 0x4C, 1, 1);
    BattleInitSlotGraphics(1, 0x10, 0x2C, 0xE8, 0x2C, 1, 1);
    while (g_BattleDisplayState->rectExpandDone[0] == 0 ||
           g_BattleDisplayState->rectExpandDone[1] == 0) {
        BattleUpdateFrame();
    }
    BattleBuildComboMenu(actorSlot, cmdIdx, cmdCost);
    BattleInitPulseTrianglePrims();
    while (result == 0) {
        if (dirty != 0) {
            BattleDrawComboGauge(actorSlot, remaining);
            dirty = 0;
        }
        cell = cursor;
        BattleStepAnimatedCursorPrim((cell & 1) * 0x88 + 0x1E + (cell & 1) * 4,
                                     (cell >> 1) * 16 + 0x64, &primIndex, &primCount);
        BattleUpdateFrame();
        switch (g_BattleMenuEvent) {
        case 5:
            if (picked != 0) {
                picked--;
                remaining += backup[picked];
                dirty = 1;
                g_BattleCommandQueue->queuedActionIds[picked] = BATTLE_COMMAND_NONE;
                g_BattleComboPickedCells[picked] = BATTLE_COMMAND_NONE;
            } else {
                result = 2;
            }
            break;
        case 4:
            if (cursor == BATTLE_COMBO_STEP_MAX) {
                if (g_BattleCommandQueue->queuedActionIds[0] == BATTLE_COMMAND_NONE) {
                    result = 2;
                } else {
                    BattleFreeSlotPrims(0);
                    g_BattleDisplayState->pulseTriangleActive = 1;
                    if (BattleRunTargetSlotSelection(0x1000, actorSlot, 1) != 0) {
                        g_BattleSlotMenuStatus[actorSlot].storedGauge = remaining;
                        result = 1;
                    } else {
                        g_BattleDisplayState->pulseTriangleActive = 0;
                        BattleSetPrimFlagsTwoSlotsMode3(actorSlot);
                    }
                }
            } else if (picked != BATTLE_COMBO_STEP_MAX) {
                if (cmdIdx[cursor] != BATTLE_COMMAND_NONE) {
                    if (remaining >= cmdCost[cursor]) {
                        g_BattleCommandQueue->queuedActionIds[picked] = cmdIdx[cursor];
                        g_BattleComboPickedCells[picked] = cursor;
                        remaining -= cmdCost[cursor];
                        backup[picked] = cmdCost[cursor];
                        picked++;
                        dirty = 1;
                    }
                }
            }
            break;
        case 0:
            if (++cursor >= BATTLE_COMBO_CELL_COUNT) {
                cursor--;
            }
            break;
        case 1:
            cursor += 2;
            if (cursor >= BATTLE_COMBO_CELL_COUNT) {
                cursor -= 2;
            }
            break;
        case 2:
            if (cursor != 0) {
                cursor--;
            }
            break;
        case 3:
            if (cursor >= 2) {
                cursor -= 2;
            }
            break;
        case 6:
        case 7:
        case 9:
        case 10:
            cursor = BATTLE_COMBO_STEP_MAX;
            break;
        }
    }
    return result - 1;
}



















void BattleClearPrimFlagsThreeSlots(u8 keepHidden) {
    g_BattleDisplayState->spriteColumnPending = g_BattleDisplayState->menuColumnPending = g_BattleDisplayState->cursorPending = 0;
    g_BattleDisplayState->primFlags[0] = g_BattleDisplayState->primFlags[1] = g_BattleDisplayState->primFlags[2] = 0;
    g_BattleDisplayState->primState = 0;
    if (keepHidden == 0) {
        g_BattleDisplayState->primListsPending = 1;
    }
}
void BattleSetPrimFlagsThreeSlots(u8 actorSlot) {
    u16 slotMask;

    g_BattleDisplayState->spriteColumnPending = g_BattleDisplayState->menuColumnPending = g_BattleDisplayState->cursorPending = 1;
    g_BattleDisplayState->primFlags[0] = g_BattleDisplayState->primFlags[1] = g_BattleDisplayState->primFlags[2] = 1;
    g_BattleDisplayState->primState = 4;
    slotMask = BattleSlotBitMask(actorSlot) | BattleSlotBitMask(g_BattleCommandQueue->slots[actorSlot].targetSlot);
    BattleFocusCameraOnSlots(slotMask);
    BattleApplySlotMaskToEffects(BattleSlotBitMask(g_BattleCommandQueue->slots[actorSlot].targetSlot));
}

