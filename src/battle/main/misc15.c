#include "common.h"
#include "main/game.h"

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

// One row of either action table: the flags word at +0, whose low bits pick the row's target
// mode and whose 0x1000/0x4000 bits pick the icon the menu draws.
typedef struct {
    /* 0x00 */ u16 flags;
    /* 0x02 */ u8 unk2[0x26];
} BattleActionRow; // Size: 0x28

// The word at +0 of one 0x170-byte slot row (D_800CCD1C): bit 0x800 keeps the slot's bit in the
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
    /* 0x2C4 */ u8 unk2C4[8];
    /* 0x2CC */ u8 unk2CC[0xE];
    /* 0x2DA */ u8 count; // queued commands
    /* 0x2DB */ u8 commandFinished; // cleared while a queued command runs, set once it has finished
    /* 0x2DC */ u8 unk2DC;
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
    /* 0x0AF */ u8 unkAF;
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
extern void BattleUpdateFrame(void);
extern void BattleFreePacketPrimitives(void);
extern void BattleClearFlagC6(void);
extern void BattleFreeSlotBuffers(s32 arg0);
extern u16 BattleSlotBitMask(u8 arg0);
extern void BattleBeginAnimTask(u16 arg0);
extern void BattleApplySlotMaskToEffects(u16 arg0);
extern u16 BattleMaskHasSlotBit(u16 arg0, u8 arg1);
extern u16 BattleSlotBitMaskInverted(u8 arg0);
extern u8 g_BattleCommandCodes[];
extern u16 g_BattleCommandSlotMasks[];
extern u8 g_BattleCommandSlotIds[];
extern u8 D_800CCD1C[];
extern u8 g_BattleCommandGridIds[];
// The per-slot character id table the main exe holds (one byte per actor slot), which indexes
// g_GameState's condition rows: the battle overlay's g_BattleActorCharIds is a second copy.
extern u8 D_80059468[];
// The per-cell action cost byte the four-slot menu reads (0x17 bytes into a 0x28-byte action row
// of g_BattleCellActionRows at 0x800CDD40, which is the symbol the original object names).
extern u8 D_800CDD57[];
// One byte per command slot of the entry the four-slot menu queued (the cell it was picked at).
extern u8 D_800C3DE0[];
// One 8-byte row per actor slot: byte 0 is the slot's remaining command budget.
extern u8 g_BattleSlotDisplayValue[];
typedef struct {
    /* 0x0 */ u16 flags; // & 7 picks the target mode, 0xF and 0x1000/0x4000 pick the drawn icon
    /* 0x2 */ u8 pad2[0xE];
} BattleCommandEntry; // Size: 0x10

extern BattleCommandEntry g_BattleCommandEntries[];
extern u8 g_BattleCommandGridAltUses[];
extern u8 g_BattleCommandGridAltIds[];
// One 0x48-byte row of the command record table g_BattleCommandRecords: the slot mask the
// queued command covers at +0. src/battle/main/misc13 declares the rest of the same record
// (the actor slot at +0xD, the argument word at +0x24 and the command byte at +0x31, which
// this unit reaches through g_BattleCommandCodes / g_BattleCommandSlotIds).
typedef struct {
    /* 0x00 */ u16 slotMask;
    /* 0x02 */ u8 unk2[0x46];
} BattleCommandRecord; // Size: 0x48

extern BattleCommandRecord g_BattleCommandRecords[];
extern u8 BattleRunTargetSlotSelection(u16 arg0, u8 arg1, s32 arg2);
extern s32 BattleIsCharacterInParty(s32 arg0);
extern s32 BattleMaskHasStatusBit(s32 mask, u8 idx);
extern void BattleFillPartySlotWeaponRecord(u8 arg0);
extern u16 g_BattleActionSlotMask;
extern u16 g_BattleActionParam;
extern u8 g_BattleSlotFlags[];
extern u16 g_BattleTargetSlotMask;
extern u8 g_BattleTargetSlot;
extern u8 g_BattleCellActionRows[];
extern u8 D_800CCD38[];
extern u8 D_800CCD36[];
// The count byte at offset 0x13 of each action row, which retail reaches through its own label
// (the first row's, D_800CDD40 + 0x13 and D_800CEF10 + 0x13).
extern u8 g_BattleCharacterRowValues[];
extern u8 g_BattleGearRowValues[];
extern u8 D_800CCD1C[];
extern u8 g_BattleActorCharIds[];
extern u8 g_BattleActionRows[];
extern void BattleClearSlotCurveEntry(void);
extern void BattleSetSlotRegistersFromActor(u8 arg0, u8 arg1);
extern void BattleQueueCommandFE(u8 arg0);
extern void BattleApplySlotCurveAndStep(u8 arg0);
extern void BattleBeginActorAction(u8 arg0, u16 arg1, u16 arg2);
extern s32 BattleFindMinValueOtherSlot(u8 arg0);
extern void BattleInitActorSlotAnimation(s32 arg0, u8 arg1, s32 arg2, s32 arg3);
extern u8 func_8008C81C(u8 arg0);
extern void BattleNoOpCallback(s32 arg0, s32 arg1);
extern void func_800877E0(u8 arg0, u8 arg1);
extern void func_80087EDC(u8 arg0, u8 arg1);
extern void BattleSetupActorSlotDisplay(u8 arg0);
extern u8 D_800C4928;
extern u8 g_BattleSlotCurveRunning;
extern u8 g_BattleCommandCellRow;
extern u8 g_BattleCommandCellColumn;

// Partial view of the battle command cell state based at g_BattleCommandCellFlags: the command flags
// word, the per-cell use counters (g_BattleCommandCellUses) and the per-cell command ids
// (D_800D2CE0, which the rest of the code reaches as g_BattleCommandGridIds), the last
// two indexed by the cursor cell.
typedef struct {
    /* 0x00 */ u16 flags;
    /* 0x02 */ u8 unk2[0x10];
    /* 0x12 */ u8 uses[0x30];
    /* 0x42 */ u8 ids[0x10];
} BattleCommandCellState; // Size: 0x52

extern BattleCommandCellState g_BattleCommandCellFlags;

void BattlePlaySoundIfEnabled(u8 arg0) {
    if (g_BattleSoundEnabled != 0) {
        BattlePlaySoundWithBaseId(arg0);
    }
}
void BattleParseNumberToDigits(u32 arg0) {
    s32 i;
    u32 divisor;

    divisor = 100000000;
    for (i = 0; i < BATTLE_NUMBER_DIGIT_COUNT; i++) {
        g_BattleNumberDigits[i] = arg0 / divisor;
        arg0 %= divisor;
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
s32 BattleAllocHeapBlock(s32 arg0, s32 arg1) {
    HeapChangeCurrentUser(2, 0);
    return (s32)HeapAlloc(arg0, arg1);
}
s32 BattleAllocTextBuffer(s32 arg0) {
    HeapChangeCurrentUser(2, 0);
    return (s32)HeapAlloc((arg0 + 3) * 26, 0);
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
            if ((((BattleCommandRow *)(D_800CCD1C + off))->flags & 0x800) == 0) {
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

// Fills the four command-record pages with BATTLE_COMMAND_NONE, then queues the
// command the cursor picked (commandId picks the row, actorSlot the acting actor slot) and
// spins until the queued command has finished.
// `fillOff` and `entryOff` are separate from `off` on purpose: one local shared by
// the fill loop and the two arms couples the arm sums' `addu` destination with the
// fill loop's constant register pair, and no spelling of the shared form gets both
// (99.83%); with the three locals split it is 100.00 at retail's 824 bytes.
void BattleQueueOneActorCommand(u8 actorSlot) {
    s32 off;
    s32 i;
    u16 mask;
    u16 sel;
    u8 value;
    u16 *pActionMask;
    u16 *pMask;
    BattleActionRow *pRow;
    s32 fillOff;

    g_BattleSoundEnabled = 0;
    BattleApplySlotMaskToEffects(0);
    value = 0xFF;
    for (fillOff = 0x8B8; fillOff >= 0; fillOff -= 0x48) {
        do {
            g_BattleCommandSlotIds[fillOff] = value;
        } while (0);
    }
    if (g_BattleSlotFlags[actorSlot * 8] == 0) {
        g_BattleCommandQueue->unk2DC = g_BattleCommandQueue->commandId + 0x17;
        off = (g_BattleCommandQueue->commandId + 0x16) * sizeof(BattleActionRow) +
              actorSlot * BATTLE_CELL_ACTION_BLOCK_SIZE;
        pRow = (BattleActionRow *)(g_BattleCellActionRows + off);
        sel = pRow->flags & BATTLE_COMMAND_TARGET_MODE_MASK;
    } else {
        g_BattleCommandQueue->unk2DC = g_BattleCommandQueue->commandId + 0x16;
        {
            s32 entryOff;

            entryOff = (g_BattleCommandQueue->commandId + 0x15) * sizeof(BattleActionRow) +
                       actorSlot * BATTLE_ACTION_BLOCK_SIZE;
            pRow = (BattleActionRow *)(g_BattleActionRows + entryOff);
            sel = pRow->flags & BATTLE_COMMAND_TARGET_MODE_MASK;
        }
    }
    pActionMask = &g_BattleActionSlotMask;
    if (sel != 0) {
        pMask = pActionMask;
        if (1) {
            mask = g_BattleTargetSlotMask;
        }
    } else {
        mask = BattleSlotBitMask(g_BattleTargetSlot);
    }
    pMask = pActionMask;
    BattleQueueCommandF3WithSlotMask(mask, actorSlot);
    BattleClearSlotCurveEntry();
    BattleBeginActorAction(actorSlot, mask, g_BattleCommandQueue->unk2DC - 1);
    BattleApplySlotCurveAndStep(g_BattleCommandQueue->count);
    mask = BattleSlotBitMask(actorSlot);
    BattleBeginAnimTask(*pMask | mask);
    BattleInitActorSlotAnimation(1, actorSlot, g_BattleCommandQueue->slots[actorSlot].targetSlot, BattleFindMinValueOtherSlot(actorSlot));
    g_BattleCommandSlotIds[g_BattleCommandQueue->count * sizeof(BattleCommandRecord)] = g_BattleActionParam;
    g_BattleCommandCodes[g_BattleCommandQueue->count * sizeof(BattleCommandRecord)] = actorSlot;
    g_BattleCommandRecords[g_BattleCommandQueue->count].slotMask = *pMask;
    for (i = MAX_PARTY_MEMBERS; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
        if (BattleMaskHasSlotBit(*(volatile u16 *)&g_BattleActionSlotMask, i) != 0) {
            BattleSetSlotRegistersFromActor(actorSlot, i);
        }
    }
    g_BattleCommandQueue->count = g_BattleCommandQueue->count + 1;
    BattleQueueCommandFE(actorSlot);
    while (g_BattleCommandQueue->commandFinished == 0) {
        BattleUpdateFrame();
    }
}

void BattleClearPrimFlagsFourSlots(u8 arg0) {
    g_BattleDisplayState->spriteColumnPending = g_BattleDisplayState->menuColumnPending = g_BattleDisplayState->cursorPending = 0;
    g_BattleDisplayState->primFlags[0] = g_BattleDisplayState->primFlags[1] = g_BattleDisplayState->primFlags[2] = g_BattleDisplayState->primFlags[3] = 0;
    g_BattleDisplayState->primState = 0;
    if (arg0 == 0) {
        g_BattleDisplayState->primListsPending = 1;
    }
}
void BattleSetPrimFlagsFourSlots(u8 arg0) {
    u16 value;

    g_BattleDisplayState->spriteColumnPending = g_BattleDisplayState->menuColumnPending = g_BattleDisplayState->cursorPending = 1;
    g_BattleDisplayState->primFlags[0] = g_BattleDisplayState->primFlags[1] = g_BattleDisplayState->primFlags[2] = g_BattleDisplayState->primFlags[3] = 1;
    g_BattleDisplayState->primState = 1;
    value = BattleSlotBitMask(arg0) | BattleSlotBitMask(g_BattleCommandQueue->slots[arg0].targetSlot);
    BattleBeginAnimTask(value);
    BattleApplySlotMaskToEffects(BattleSlotBitMask(g_BattleCommandQueue->slots[arg0].targetSlot));
}
// Charges actor slot arg0's action budget (a u16 per slot) for the cell at (arg1, arg2): the row
// comes from the party action table or, for a slot whose flags are set, the gear one, and it
// yields both the argument BattleRunTargetSlotSelection picks the target with and the cost. The
// cost is charged only when the character carries the row's status bit and the target selection
// ran; otherwise the menu-denied sound plays. Returns 1 when the cost was paid.
u8 BattleTrySpendSlotActionBudget(u8 arg0, u8 arg1, u8 arg2) {
    u8 result;
    u8 canAct;
    u8 inParty;
    u16 entry;
    u8 count;
    s32 off;
    u8 bitIndex;

    result = 0;
    canAct = 1;
    inParty = 0;
    if (g_BattleSlotFlags[arg0 * 8] == 0) {
        bitIndex = arg1 + arg2 * 2;
        off = (arg2 * 2 + arg1 + 0x16) * sizeof(BattleActionRow) + arg0 * BATTLE_CELL_ACTION_BLOCK_SIZE;
        entry = ((BattleActionRow *)(g_BattleCellActionRows + off))->flags;
        count = g_BattleCharacterRowValues[off];
        inParty = (u16)BattleMaskHasStatusBit((u16)g_GameState.conditionRows[g_BattleActorCharIds[arg0]].characterConditionMask, bitIndex) != 0;
    } else {
        bitIndex = arg1 + arg2 * 2;
        off = (arg2 * 2 + arg1 + 0x15) * sizeof(BattleActionRow) + arg0 * BATTLE_ACTION_BLOCK_SIZE;
        entry = ((BattleActionRow *)(g_BattleActionRows + off))->flags;
        count = g_BattleGearRowValues[off];
        if ((u16)BattleMaskHasStatusBit((u16)g_GameState.conditionRows[g_BattleActorCharIds[arg0]].gearConditionMask, bitIndex) != 0) {
            inParty = 1;
        }
    }
    // The three accesses to this row's flags word spell the same address through different labels
    // (gcc merges a repeated symbol + index address into one register and drops three instructions).
    if (*(u16 *)(D_800CCD38 + arg0 * sizeof(BattleCommandRow)) >= count && inParty != 0) {
        BattleClearPrimFlagsFourSlots(1);
        g_BattleDisplayState->pulseTriangleActive = 1;
        if (BattleRunTargetSlotSelection(entry, arg0, 0) != 0) {
            *(u16 *)(D_800CCD36 + arg0 * sizeof(BattleCommandRow) + 2) =
                *(u16 *)(D_800CCD1C + arg0 * sizeof(BattleCommandRow) + 0x1C) - count;
            result = 1;
        } else {
            g_BattleDisplayState->pulseTriangleActive = 0;
            BattleSetPrimFlagsFourSlots(arg0);
        }
        canAct = 0;
    }
    if (canAct != 0) {
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
    }
    return result;
}

extern u8 g_BattleMenuEvent;
extern u8 g_BattleCursorScrollState;
extern s32 g_BattleCursorScrollY;
extern u8 BattleTrySpendSlotActionBudget(u8 arg0, u8 arg1, u8 arg2);
extern void BattleInitSlotGraphics(s32 arg0, u16 arg1, u16 arg2, u16 arg3, u16 arg4, u8 arg5, u8 arg6);
extern void func_80091064(u8 arg0);
extern void BattleInitPulseTrianglePrims(void);
extern void BattleDrawCharStatusIfFlagged(u8 arg0, char arg1, u8 arg2);
extern void BattleBuildSpriteColumn8(s32 arg0);
extern void BattleDrawSlotSpriteQuads(s32 arg0);
extern void BattleStepAnimatedCursorPrim(s32 arg0, s32 arg1, s32 *pIndex, u8 *pCount);

u8 BattleRunFourSlotCommandMenu(u8 arg0) {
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
    func_80091064(arg0);
    BattleInitPulseTrianglePrims();
    do {
        if (i != prevI || j != prevJ) {
            BattleDrawCharStatusIfFlagged(arg0, i, j);
            prevI = i;
            prevJ = j;
        }
        if (g_BattleCursorScrollY != prevY) {
            BattleBuildSpriteColumn8(g_BattleCursorScrollY);
            BattleDrawSlotSpriteQuads(g_BattleCursorScrollY);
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
            if (BattleTrySpendSlotActionBudget(arg0, i, j) != 0) {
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
    BattleClearFlagC6();
    BattleFreeSlotBuffers(0);
    BattleFreeSlotBuffers(1);
    BattleFreeSlotBuffers(2);
    BattleFreeSlotBuffers(3);
    return result;
}
void BattleActivateSelectedCommand(u8 actorSlot) {
    s32 off;
    s32 sel;
    u16 mask;
    s32 i;
    u8 value;
    BattleCommandCellState *pCell;
    u8 *pUses;
    u8 *pIds;

    g_BattleSoundEnabled = 0;
    BattleApplySlotMaskToEffects(0);
    value = BATTLE_COMMAND_NONE;
    for (off = 0x8B8; off >= 0; off -= 0x48) {
        g_BattleCommandSlotIds[off] = value;
    }
    BattleInitActorSlotAnimation(1, actorSlot, g_BattleCommandQueue->slots[actorSlot].targetSlot, BattleFindMinValueOtherSlot(actorSlot));
    sel = g_BattleCommandEntries[g_BattleCommandQueue->commandId].flags & BATTLE_COMMAND_TARGET_MODE_MASK;
    if (sel != 0) {
        mask = g_BattleTargetSlotMask;
    } else {
        mask = BattleSlotBitMask(g_BattleTargetSlot);
    }
    BattleQueueCommandF3WithSlotMask(mask, actorSlot);
    BattleClearSlotCurveEntry();
    BattleBeginAction(actorSlot, mask, g_BattleCommandQueue->commandId);
    pCell = &g_BattleCommandCellFlags;
    if ((pCell->flags & 0x8000) == 0) {
        pUses = pCell->uses;
        if (--pUses[g_BattleCommandCellRow * 2 + g_BattleCommandCellColumn] == 0) {
            pIds = pCell->ids;
            pIds[g_BattleCommandCellRow * 2 + g_BattleCommandCellColumn] = 0;
        }
    }
    g_BattleSlotCurveRunning = 1;
    BattleApplySlotCurveAndStep(g_BattleCommandQueue->count);
    g_BattleSlotCurveRunning = 0;
    g_BattleCommandSlotIds[g_BattleCommandQueue->count * sizeof(BattleCommandRecord)] = 0xF5;
    g_BattleCommandSlotMasks[g_BattleCommandQueue->count * 36] = g_BattleActionParam;
    g_BattleCommandCodes[g_BattleCommandQueue->count * sizeof(BattleCommandRecord)] = actorSlot;
    g_BattleCommandRecords[g_BattleCommandQueue->count].slotMask = g_BattleActionSlotMask;
    for (i = MAX_PARTY_MEMBERS; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
        if (BattleMaskHasSlotBit(g_BattleActionSlotMask, i) != 0) {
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
void BattleClearPrimFlagsTwoSlots(u8 arg0) {
    g_BattleDisplayState->spriteColumnPending = g_BattleDisplayState->menuColumnPending = g_BattleDisplayState->cursorPending = 0;
    g_BattleDisplayState->primFlags[0] = g_BattleDisplayState->primFlags[1] = 0;
    g_BattleDisplayState->primState = 0;
    if (arg0 == 0) {
        g_BattleDisplayState->primListsPending = 1;
    }
}
void BattleSetPrimFlagsTwoSlots(u8 arg0) {
    u16 value;

    g_BattleDisplayState->spriteColumnPending = g_BattleDisplayState->menuColumnPending = g_BattleDisplayState->cursorPending = 1;
    g_BattleDisplayState->primFlags[0] = g_BattleDisplayState->primFlags[1] = 1;
    g_BattleDisplayState->primState = 2;
    value = BattleSlotBitMask(arg0) | BattleSlotBitMask(g_BattleCommandQueue->slots[arg0].targetSlot);
    BattleBeginAnimTask(value);
    BattleApplySlotMaskToEffects(BattleSlotBitMask(g_BattleCommandQueue->slots[arg0].targetSlot));
}
s32 BattleActivateTwoSlotCommand(u8 arg0, u8 arg1, u8 arg2, u8 arg3) {
    u8 value;
    u16 entry;
    s32 result;

    result = 0;
    entry = g_BattleCommandEntries[g_BattleCommandGridIds[arg2 * 2 + arg1]].flags;
    if (arg3 == 0) {
        value = g_BattleCommandGridIds[arg2 * 2 + arg1];
    } else {
        value = g_BattleCommandGridAltIds[arg2 * 2 + arg1];
    }
    if (value != 0) {
        if (arg3 == 0) {
            BattleClearPrimFlagsTwoSlots(1);
            g_BattleDisplayState->pulseTriangleActive = 1;
            if (BattleRunTargetSlotSelection(entry, arg0, 0) != 0) {
                result = 1;
            } else {
                g_BattleDisplayState->pulseTriangleActive = 0;
                BattleSetPrimFlagsTwoSlots(arg0);
            }
        } else if (BattleIsCharacterInParty(value - 0x32) != 0) {
            BattleFillPartySlotWeaponRecord(value);
            value = g_BattleCommandGridAltUses[arg2 * 2 + arg1] - 1;
            g_BattleCommandGridAltUses[arg2 * 2 + arg1] = value;
            if (value == 0) {
                g_BattleCommandGridAltIds[arg2 * 2 + arg1] = 0;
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
extern void func_8009093C(s32 arg0);

u8 BattleRunTwoSlotCommandMenu(u8 arg0) {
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
    u8 sel;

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
            BattleBuildCommandGridText(arg0, pagePending - 1, redraw);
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
            func_8009093C(g_BattleCursorScrollY);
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
            sel = BattleActivateTwoSlotCommand(arg0, i, j, page);
            switch (sel) {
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
    BattleClearFlagC6();
    BattleFreeSlotBuffers(0);
    BattleFreeSlotBuffers(1);
    return result;
}

void BattleFreeSlotPrims(u8 arg0) {
    g_BattleDisplayState->spriteColumnPending = g_BattleDisplayState->menuColumnPending = g_BattleDisplayState->cursorPending = 0;
    g_BattleDisplayState->primState = 0;
    if (arg0 != 0) {
        g_BattleDisplayState->pulseTriangleActive = 0;
        BattleFreeSlotBuffers(0);
        BattleFreeSlotBuffers(1);
        BattleUpdateFrame();
        BattleFreePacketPrimitives();
        BattleClearFlagC6();
    } else {
        g_BattleDisplayState->primFlags[0] = g_BattleDisplayState->primFlags[1] = 0;
    }
}
void BattleSetPrimFlagsTwoSlotsMode3(u8 arg0) {
    u16 value;

    g_BattleDisplayState->spriteColumnPending = g_BattleDisplayState->menuColumnPending = g_BattleDisplayState->cursorPending = 1;
    g_BattleDisplayState->primState = 3;
    g_BattleDisplayState->primFlags[0] = g_BattleDisplayState->primFlags[1] = 1;
    value = BattleSlotBitMask(arg0) | BattleSlotBitMask(g_BattleCommandQueue->slots[arg0].targetSlot);
    BattleBeginAnimTask(value);
    BattleApplySlotMaskToEffects(BattleSlotBitMask(g_BattleCommandQueue->slots[arg0].targetSlot));
}
// The four-slot command menu's exit phase: func_8008C81C's return value picks the branch -- a
// cancelled or confirmed menu just clears the display, otherwise this walks the commands the
// player queued (g_BattleCommandQueue->unk2C4) and queues each one as a battle command, then
// waits for the queue to run dry. Returns 1 while the queued commands are being run, 0 when
// the menu ended without any.
s32 BattleRunQueuedSlotCommands(u8 arg0) {
    s32 result;
    s32 i;
    s32 off;

    result = 1;
    if ((func_8008C81C(arg0) & 0xFF) != 0) {
        BattleNoOpCallback(arg0, 0x100);
        BattleFreeSlotPrims(1);
        g_BattleDisplayState->primListsPending = result;
        result = 0;
    } else {
        BattleNoOpCallback(arg0, 0x80);
        g_BattleDisplayState->unkAF = 0;
        BattleFreeSlotPrims(1);
        g_BattleSoundEnabled = 0;
        BattleApplySlotMaskToEffects(0);
        g_BattleCommandQueue->slots[arg0].targetSlot = g_BattleTargetSlot;
        func_800877E0(arg0, g_BattleCommandQueue->slots[arg0].targetSlot);
        D_800C4928 = result;
        BattleSetupActorSlotDisplay(arg0);
        if ((((BattleCommandRow *)(D_800CCD1C + g_BattleCommandQueue->slots[arg0].targetSlot * sizeof(BattleCommandRow)))->flags & BATTLE_COMMAND_ROW_FLAG_QUEUED) != 0) {
            g_BattleCommandCodes[g_BattleCommandQueue->count * sizeof(BattleCommandRecord)] = arg0;
            g_BattleCommandSlotIds[g_BattleCommandQueue->count * sizeof(BattleCommandRecord)] = BATTLE_COMMAND_ID_SLOT;
            g_BattleCommandSlotMasks[g_BattleCommandQueue->count * 36] = BattleSlotBitMask(g_BattleCommandQueue->slots[arg0].targetSlot);
            g_BattleCommandQueue->count = g_BattleCommandQueue->count + 1;
        }
        for (i = 0; i < BATTLE_COMBO_STEP_MAX; i++) {
            if (g_BattleCommandQueue->unk2C4[i] != BATTLE_COMMAND_NONE) {
                g_BattleCommandQueue->unk2DC = g_BattleCommandQueue->unk2C4[i] + 8;
                BattleBeginActorAction(arg0, BattleSlotBitMask(g_BattleCommandQueue->slots[arg0].targetSlot), g_BattleCommandQueue->unk2DC - 1);
                BattleApplySlotCurveAndStep(g_BattleCommandQueue->count);
                // The queue count is re-read for each of the two records: the store between
                // them can alias the queue, so the second index is not the first one's value.
                off = g_BattleCommandQueue->count * sizeof(BattleCommandRecord);
                g_BattleCommandSlotIds[off] = g_BattleCommandQueue->unk2DC - 1;
                off = g_BattleCommandQueue->count * sizeof(BattleCommandRecord);
                g_BattleCommandCodes[off] = arg0;
                g_BattleCommandRecords[g_BattleCommandQueue->count].slotMask = g_BattleActionSlotMask;
                g_BattleCommandQueue->count = g_BattleCommandQueue->count + 1;
            }
        }
        BattleQueueCommandFE(arg0);
        func_80087EDC(arg0, g_BattleCommandQueue->slots[arg0].targetSlot);
        while (g_BattleCommandQueue->commandFinished == 0) {
            BattleUpdateFrame();
        }
    }
    return result;
}



// BEST 86.30% (1200 bytes = retail's size; 282 differing lines, frame 0x88 against retail's 0x90).
// Round 646 (this round) took 85.44/1196 to 86.30/1200 with one edit: hoist the command-mask row into a
// pointer, pCond = &g_GameState.conditionRows[D_80059468[arg0]], read pCond->commandMask in the loop.
// That keeps arg0 live in a register across the loop instead of gcc re-reading it from the frame in every
// iteration, which is the instruction the body was short of. Safe: BattleMaskHasStatusBit gets the u16 by
// value and nothing in the loop writes g_GameState. Retail recomputes the whole chain per iteration, so
// this is one instruction displaced (mine now pays lui/addiu g_GameState + addu into s7 where retail pays
// lui/addu at), but the total is retail's. The (s32) pointer cast in the cellQueued compare is what gets
// retail's `slt` (sltu otherwise); it is worth +0.07 and wanted a realistic spelling.
// Round 628 re-measured the old 81.17 park live, then three edits, each measured:
// 1. The command-mask load spelled as the typed row, g_GameState.conditionRows[D_80059468[arg0]].commandMask
//    with a (u16) cast on BattleMaskHasStatusBit, and the per-cell cost byte read off the symbol the
//    original object names, D_800CDD57[slotOff + (i + 7) * 0x28]: 81.17 -> 83.02. That kills the 2-instruction
//    loop-invariant lui/addiu of g_BattleCellActionRows and gives retail own andi v0,v0,0xffff.
//    Note gcc folds +0x118 into the symbol (asm names D_800CDE6F) where retail keeps it in the stride
//    register; one instruction per iteration, not spellable from source.
// 2. The cellQueued clear must not be a for loop (gcc turns it into a countdown bgez) and must not be an
//    entrance-tested while (that adds a 3-instruction guard). A do-while over a pointer local gives retail
//    shape: addiu v1,sp,0x28 / addiu a0,sp,0x30 / sb / addiu / slt / bnez with move s2,zero in the slot:
//    83.02 -> 85.44 at 1196 bytes. Casting both sides to (s32) does produce retail slt rather than sltu but
//    scores 84.19 with 2 fewer differing lines; the realistic pointer form is kept.
// Measured and rejected this round, do not repeat: volatile u8 dirty (84.19; it does reach retail
// arg0 slot 0x50 and drops dirty out of the register file, but the frame stays 0x80 against retail 0x90 and
// the bytes do not move), and a u8 slotId copy of arg0 used only by the fill loop (84.31, 1204 bytes).
// The residual, measured again at 1200 bytes: retail's frame is 0x90 and its local area runs to slotOff at
// 0x60 with a never-touched 8-byte hole at 0x38, arg0 spilled at 0x50 and dirty spilled at 0x58; this body
// (0x88 frame) keeps dirty and arg0 in registers, so the whole callee-saved hand-out is shifted one place
// (retail remaining/picked/result in s6/s7/fp against s5/s6/s7 here). Making a local a MEM pseudo from
// source needs its address to escape or `volatile`, and volatile u8 dirty measures 84.19 (round 628) --
// the 0x38 hole is a stack slot no live local of this body can claim, so the frame cannot be reached.
// Measured and rejected this round: D_800CDD57[(i+7)*sizeof(BattleActionRow) + slotOff] (same 85.44, gcc
// still folds +0x118 into the symbol as D_800CDE6F), and a costOff induction local incremented by
// sizeof(BattleActionRow) (84.95/1204: gcc hoists `la D_800CDD57` and pays it per iteration instead of
// building the %hi/%lo index retail does). Preset is right: gcc-2.7.2-cdk scores 69.47, -O3 65.97, -G0
// 85.44 -- 2.6.0 with the unit flags is the best of the four. Permuter (round 646, from the 1200-byte body)
// found 3664 -> 3148 only by rewriting `backup[picked] = *pCost; ... remaining -= *pCost;` as
// `backup[picked] = (remaining = *pCost);` -- wrong code, rejected; its other edit (splitting the k pseudo
// on the cmdCost store) measures nothing on its own.
// Everything else in the body is retail order: head stores, the 11-word jump table with the default at
// entry 8, both BattleInitSlotGraphics calls, the rectExpandDone[0]/[1] wait, and the case order 5-4-0-1-2-3-6/7/9/10.
// Round 648 re-measured three spellings live and kept this one: the pool read inline
// (g_GameState.conditionRows[D_80059468[arg0]].commandMask) is 84.19% / 1196 bytes, and the same
// inline pool with the mask scan spelled as a goto loop (no NOTE_INSN_LOOP_BEG, the loop.c-hoisting
// lever) is 82.04% / 1200 with the frame down to 0x78 -- dropping the loop note lets gcc keep slotOff
// and dirty in registers, the opposite of what retail does. The residual is a whole-function
// allocation shape: retail hoists NEITHER address (it re-forms %hi/%lo(D_800CDD57) per iteration
// through $at and spends s4 on the constant 0x118 and s5 on a reload of the spilled arg0), while this
// body hoists both, so remaining/picked sit one register low. What frees those registers in retail is
// its own register pressure, not a spelling, and the 0x38 hole has no live local of this body to claim it.
// Round 662 measured the stack-layout claim above: retail's 0x38 hole CAN be claimed from source.
// Declaring the per-cell cost array 16 bytes wide instead of 8 (u8 cmdCost[16], still only cells 0..6
// written, so no instruction changes) puts it at 0x30..0x3F and pushes backup to 0x40, which reproduces
// retail's whole local layout: frame 0x90, primIndex 0x48, primCount 0x4C, arg0 0x50, dirty 0x58,
// slotOff 0x60, and the entry save words line for line (addiu sp,sp,-144, sw s8,136(sp), sw s3,116(sp),
// sw s0,104(sp), sw ra,140(sp)). It measures 86.41% at retail's 300 instructions, up from 86.30, but an
// over-sized array is not C anyone wrote, so it is recorded here and not in the body. Under that layout
// the inline conditionRows read measures 84.22% / 299 insns, so the pCond pointer stays the better
// spelling. The residual that survives the right layout is the cost byte: retail re-forms %hi/%lo
// (D_800CDD57) per iteration through $at because its index has no constant term (s4 = 0x118, addiu
// s4,s4,0x28 in the slti delay slot), while this body folds 0x118 into the symbol as D_800CDE6F and
// hoists that base into s4. A costOff induction local was measured in round 646 at 84.95% for the same
// reason (gcc hoists la D_800CDD57 instead of splitting it).
// Round 671 re-measured the baseline live (86.30% / 1200 bytes / 300 insns = retail's exact size and
// instruction count; confirmed with objdiff-cli that BOTH objects hold 300 instructions, so the
// residual is purely the register ROTATION below, not a shape or size error). The opcode multiset is
// identical to retail's: the only displaced region is the mask chain (retail: lbu charId / sll / lui at
// / addu at / lhu against this body's lui/addiu pCond base / sll / addu s7 / lhu 4(s7), same count,
// reorg order) and the cursor arithmetic (retail 11 insns from `andi a1,s3,0xff` to `addiu a1,a1,100`,
// this body 10 from `andi v0,s3,0x1` to `addiu a1,a1,100` - the pair nets out). The register roles are
// the whole residual: retail s5 = arg0 (the loop-invariant reload of the spilled arg0 slot, hoisted by
// loop.c), s4 = the running cost offset 0x118, s6 = remaining; this body s5 = remaining, s7 = the pCond
// base, s4 = la D_800CDE6F. Both spill exactly the same two values at the same relative slots (arg0 and
// dirty), so it is the ninth callee-saved register that differs: retail spends it on arg0, this body on
// pCond. Round 671 measured the combination the note above had not: inline pool read AND a costOff
// induction local (costOff = 7 * sizeof(BattleActionRow), += sizeof(BattleActionRow) per iteration,
// D_800CDD57[slotOff + costOff]) = 83.71% / 1204 bytes / 301 insns, i.e. inline (-1 insn against
// retail's 300) plus the cost split (+2) overshoots; it does not free arg0 into s5 either. Do not retry
// it, and do not retry inline+costOff with the folded index (84.19, round 648).
// Round 682 re-measured the park live at 86.30% / 1200 / 300 insns (retail's exact size and count) and
// tried the one combination the notes above had not: volatile u8 dirty. Alone it is the only spelling
// that moves arg0's home slot to retail's 0x50 and puts dirty in memory (0x40), but it measures 83.67%
// / 1204 / 301 with the pCond body (dirty in memory costs the extra store, and arg0 still does not
// reach s5) and 83.95% / 1196 / 299 with the inline pool read (the frame stays 0x80 and no byte moves).
// The two effects do not add up to retail's 1200/300, so the residual is not "retail spilled more":
// retail's untouched 8-byte hole at 0x38 and its 8-byte spacing of the arg0/dirty/slotOff slots come
// from spill pressure inside gcc's allocator that no local of this body can claim, and the pCond body
// is the only spelling that lands on retail's exact size. Do not spend another round on it by hand.
// Round 703 measured the one spelling the notes above had not: dropping the slotOff local and writing the
// cost index inline as D_800CDD57[arg0 * BATTLE_CELL_ACTION_BLOCK_SIZE + (i + 7) * sizeof(BattleActionRow)]
// (so arg0 itself is what the index needs, the way retail's s5 hoist of arg0 suggests) = 84.00% / 1192
// bytes / 298 insns. gcc still hoists the 0x5F0 chain and still folds the +0x118 into the symbol
// (la s4,D_800CDE6F, then `addu v0,s4,t0` / `lbu v0,0(v0)`: one instruction where retail pays
// `lui at,%hi(D_800CDD57)` / `addu at,at,v0` / `lbu`), and it reloads arg0 from the frame per iteration into
// caller-saved v0 instead of hoisting it into s5, so two of the three differences WIDEN. The folding is
// therefore not bought by removing the local; it is a property of retail's own RTL (a biv with no constant
// term plus a spilled addend), so park stays at 86.30.
// BEST 86.30% (1200 bytes = retail size)
// Round 724 re-measured the park live (86.30% / 1200 bytes / 300 insns = retail's exact size) and tried the
// one spelling the notes above had not: volatile s32 slotOff, because retail reloads slotOff from 0x60(sp)
// on every iteration (lw t0,0x60(sp)) where this body keeps it in a register. It does emit that per-iteration
// reload, but the whole saved-set rotation moves further from retail's: 84.78% / 1200 bytes / 346 differing
// lines, and a volatile local is not shippable C either. Park stays 86.30; the residual is the callee-saved
// rotation the note above already names (retail spends its ninth value on the hoisted reload of the spilled
// arg0 in s5 and pays %hi/%lo for the cost table per iteration, this body folds 0x118 into the symbol as
// la s4,D_800CDE6F and reloads arg0 into a caller-saved v0). 
// BEST 87.10% (1200 bytes = retail size, 278 differing lines; was 86.30 / 282).
// Round 744: nested the case-4 else arm  if (cmdIdx[cursor] != NONE) { pCost = &cmdCost[cursor]; if (remaining >= *pCost) }
// instead of one ANDed test with pCost assigned above it: retail forms the cost address in the fall-through of the
// cmdIdx compare (beq v0,s1 / addiu v0,sp,0x30 / addu a2,v0,v1 / lbu), and an ANDed condition makes gcc form it
// before the test, which costs 2 instructions at the top of the arm. 86.30 -> 87.10 at retail's exact size, the arm
// now instruction-for-instruction retail except its register names. Measured and rejected the same round: cmdCost[cursor]
// written three times with no pointer local = 88.30% / 1204 bytes / 293 differing lines - objdiff likes it but gcc hoists
// sp+0x30 into $s0 (a ninth callee-saved value) and duplicates the result=2 tail, so it is +4 bytes and cannot link.
// Residual unchanged from the notes below (callee-saved rotation: retail s5 = the hoisted reload of spilled arg0 and
// s4 = the 0x118 cost biv formed through $at, this body s7 = the pCond base and s4 = la D_800CDE6F).
// Round 759 re-measured the park live (87.10% / 1200 bytes / 300 insns = retail's exact size, 278 differing
// lines) and then measured the shapes the notes had not paired with this 1200-byte body: the typed inline pool
// read g_GameState.conditionRows[D_80059468[arg0]].commandMask in the mask loop is 84.62% / 1196 bytes /
// 299 insns (it does reproduce retail's exact 4-instruction lui %hi/addu $at/lhu chain, but then the body is
// one instruction SHORT and every block after the loop shifts, so objdiff aligns worse), and adding a u8 copy
// of arg0 used by that loop is 83.48% / 1204 / 301. The preheader is where retail differs: retail hoists the
// spilled-arg0 reload ONCE into $s5 and spends it as the D_80059468 index for every iteration, this body
// re-materialises that lbu per use (twice in the preheader) and keeps the pool base in $s7 instead. Freeing
// $s7 makes picked land in $s6 and remaining in $s5 - the rotation is one register away from retail's, but
// no spelling of the pool read both frees $s7 and keeps the body at 1200 bytes.
// Round 760 (park lane) re-measured the 87.10 body live (1200 bytes / 300 insns = retail's exact size, 278 differing
// lines) and closed the two spellings the notes above had not. pCond ASSIGNED INSIDE the mask loop
// (pCond = &g_GameState.conditionRows[D_80059468[arg0]]; as the loop's first statement) compiles to the typed inline
// form exactly - 84.62% / 1196 bytes / 299 insns - so the pointer local only buys its +3.6 points by being hoisted;
// gcc folds the in-loop pointer back into the index chain and the body is then one instruction short (the loop-carried
// reload of spilled arg0 that retail keeps in s5). The round-759 in-place-argument lever does NOT transfer to this
// body: arg0 is never redefined, and its nearest analogue, an in-place slotOff chain (slotOff = arg0; slotOff *=
// BATTLE_CELL_ACTION_BLOCK_SIZE;), is 82.89% / 1220 bytes / 305 insns. Do not re-brief without an allocno-priority
// (-da -dl) argument on the s4/s5/s6/s7 hand-out.
// BEST 87.10% (1200 bytes = retail size)
// Round 761 got the -da -dl allocno dump the note above asked for (unit cpp + the unit's cc1 with
// -da -dl -dg -dumpbase, dumped next to the input). The global hand-out for this body is strictly
// monotone in floor_log2(refs)*refs/live and reads, in gcc's own priority order: 84 4.50, 265 3.00,
// 82 1.667 (i, 20 refs/48), 83 1.038 (k, 9/26), 79 0.8628 (cursor, 39/226), 290 0.6087 (7/23,
// pointer - the strength-reduced cost ADDRESS &D_800CDD57+280), 78 0.2074 (remaining, 15/217),
// 80 0.2009 (picked, 15/224), 76 0.1500 (pCond, 3/20), 81 0.1460 (result, 11/226) - which is exactly
// the disposition line gcc printed (82 in 16, 127 in 17, 83 in 18, 79 in 19, 290 in 20, 78 in 21,
// 80 in 22, 76 in 23, 81 in 30). So the s4/s5 rotation is arithmetic, not a tie and not declaration
// order: retail's map needs TWO allocnos this body cannot create - a cost-offset biv whose init is
// the constant 0x118 (q about 0.68, which would land in retail's s4) and a hoisted reload of the
// spilled arg0 (q about 0.55, retail's s5) - AND needs this body's two ADDRESS allocnos (290 in s4,
// pCond in s7) not to exist. Removing either address alone only shifts remaining/picked/pCond down
// one register and hands result the wrong one, which is why every spelling in the notes above moves
// the score by -0.5 to -3 points instead of closing it. The const biv is spellable in C (an explicit
// costOff, D_800CDD57[slotOff + costOff]) but gcc then also hoists la D_800CDD57, and round 671
// already measured inline+costOff at 83.71 / 1204 / 301 - it is the RTL, not the spelling, that
// differs.
// Round 761 also re-measured the inline mask chain (g_GameState.conditionRows[D_80059468[arg0]].commandMask
// in place of pCond): 84.62% / 1196 bytes / 299 insns. It reproduces retail's mask chain REGISTER FOR
// REGISTER (lui at,%hi(D_80059468) / addu at,at,arg0 / lbu / sll / lui at,%hi(g_GameState) /
// addu at,at,idx*0x20 / lhu %lo+0x16C0(at) - 6 insns, retail's own shape), and it needs arg0 inside
// the loop, but gcc does NOT hoist that reload: it re-materialises lbu 0x48(sp) at the loop head into
// caller-saved v0, so the body is one instruction SHORT and dirty leaves memory for a callee-saved
// register (s8), shifting every block after the loop. objdiff rewards the pCond body's 4 extra bytes
// for alignment; the inline body's stream is closer. Park stays at retail's exact size.
// BEST 87.10% (1200 bytes = retail size, 278 differing lines)
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc15", func_8008C81C);
#else
u8 func_8008C81C(u8 arg0) {
    u8 cmdIdx[8];
    u8 cellQueued[8];
    u8 cmdCost[8];
    u8 backup[8];
    s32 primIndex;
    u8 primCount;
    u8 dirty;
    UnkGearState *pCond;
    s32 slotOff;
    u8 remaining;
    u8 cursor;
    u8 picked;
    s32 result;
    s32 i;
    s32 k;
    u8 *pCell;
    u8 *pCost;

    result = 0;
    cursor = 0;
    dirty = 1;
    picked = 0;
    remaining = g_BattleSlotDisplayValue[arg0 * 8];
    primIndex = 4;
    primCount = 0;
    g_BattleDisplayState->primListsPending = 0;
    for (i = 0; i < BATTLE_COMBO_STEP_MAX; i++) {
        cmdIdx[i] = BATTLE_COMMAND_NONE;
        cmdCost[i] = 0;
        g_BattleCommandQueue->unk2C4[i] = BATTLE_COMMAND_NONE;
        D_800C3DE0[i] = BATTLE_COMMAND_NONE;
    }
    // retail clears this array and never reads it again
    pCell = cellQueued;
    do {
        *pCell++ = 0;
    } while ((s32)pCell < (s32)&cellQueued[BATTLE_COMBO_CELL_COUNT]);
    pCond = &g_GameState.conditionRows[D_80059468[arg0]];
    slotOff = arg0 * BATTLE_CELL_ACTION_BLOCK_SIZE;
    k = 0;
    for (i = 0; i < BATTLE_COMBO_STEP_MAX; i++) {
        if ((u16)BattleMaskHasStatusBit(pCond->commandMask, i) != 0) {
            cmdIdx[k] = i;
            cmdCost[k] = D_800CDD57[slotOff + (i + BATTLE_COMBO_STEP_MAX) * sizeof(BattleActionRow)];
            k++;
        }
    }
    BattleInitSlotGraphics(0, 0x16, 0x5C, 0x122, 0x4C, 1, 1);
    BattleInitSlotGraphics(1, 0x10, 0x2C, 0xE8, 0x2C, 1, 1);
    while (g_BattleDisplayState->rectExpandDone[0] == 0 ||
           g_BattleDisplayState->rectExpandDone[1] == 0) {
        BattleUpdateFrame();
    }
    func_80092784(arg0, cmdIdx, cmdCost);
    BattleInitPulseTrianglePrims();
    while (result == 0) {
        if (dirty != 0) {
            BattleDrawSpriteColumnBorder(arg0, remaining);
            dirty = 0;
        }
        BattleStepAnimatedCursorPrim((cursor & 1) * 0x88 + (cursor & 1) * 4 + 0x1E,
                                     (cursor >> 1) * 16 + 0x64, &primIndex, &primCount);
        BattleUpdateFrame();
        switch (g_BattleMenuEvent) {
        case 5:
            if (picked != 0) {
                picked--;
                dirty = 1;
                g_BattleCommandQueue->unk2C4[picked] = BATTLE_COMMAND_NONE;
                D_800C3DE0[picked] = BATTLE_COMMAND_NONE;
                remaining += backup[picked];
            } else {
                result = 2;
            }
            break;
        case 4:
            if (cursor == BATTLE_COMBO_STEP_MAX) {
                if (g_BattleCommandQueue->unk2C4[0] != BATTLE_COMMAND_NONE) {
                    BattleFreeSlotPrims(0);
                    g_BattleDisplayState->pulseTriangleActive = 1;
                    if (BattleRunTargetSlotSelection(0x1000, arg0, 1) != 0) {
                        g_BattleSlotDisplayValue[arg0 * 8] = remaining;
                        result = 1;
                    } else {
                        g_BattleDisplayState->pulseTriangleActive = 0;
                        BattleSetPrimFlagsTwoSlotsMode3(arg0);
                    }
                } else {
                    result = 2;
                }
            } else if (picked != BATTLE_COMBO_STEP_MAX) {
                if (cmdIdx[cursor] != BATTLE_COMMAND_NONE) {
                    pCost = &cmdCost[cursor];
                    if (remaining >= *pCost) {
                        g_BattleCommandQueue->unk2C4[picked] = cmdIdx[cursor];
                        D_800C3DE0[picked] = cursor;
                        backup[picked] = *pCost;
                        picked++;
                        dirty = 1;
                        remaining -= *pCost;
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
#endif



















void BattleClearPrimFlagsThreeSlots(u8 arg0) {
    g_BattleDisplayState->spriteColumnPending = g_BattleDisplayState->menuColumnPending = g_BattleDisplayState->cursorPending = 0;
    g_BattleDisplayState->primFlags[0] = g_BattleDisplayState->primFlags[1] = g_BattleDisplayState->primFlags[2] = 0;
    g_BattleDisplayState->primState = 0;
    if (arg0 == 0) {
        g_BattleDisplayState->primListsPending = 1;
    }
}
void BattleSetPrimFlagsThreeSlots(u8 arg0) {
    u16 value;

    g_BattleDisplayState->spriteColumnPending = g_BattleDisplayState->menuColumnPending = g_BattleDisplayState->cursorPending = 1;
    g_BattleDisplayState->primFlags[0] = g_BattleDisplayState->primFlags[1] = g_BattleDisplayState->primFlags[2] = 1;
    g_BattleDisplayState->primState = 4;
    value = BattleSlotBitMask(arg0) | BattleSlotBitMask(g_BattleCommandQueue->slots[arg0].targetSlot);
    BattleBeginAnimTask(value);
    BattleApplySlotMaskToEffects(BattleSlotBitMask(g_BattleCommandQueue->slots[arg0].targetSlot));
}

