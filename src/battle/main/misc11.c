#include "common.h"
#include "battle/battle_work.h"
#include "main/game.h"
#include "psyq/libgpu.h"
#include "battle/state.h"
#include "battle/menu_row.h"

// One slot's command row (g_BattleCommandQueue + slot * 0x40): the 16 status
// words a slot's commands fill in, and the slot it is linked to.
typedef struct {
    /* 0x00 */ u8 unk0[0x1C];
    /* 0x1C */ u16 statusWords[0x10]; // the slot's status rows: the 16 masks the setup loop ANDs the slot's conditionFlags with, individual entries overwritten per command
    /* 0x3C */ u8 targetSlotId; // slot id whose bitmask is applied with this slot's; 0xFF = none
    /* 0x3D */ u8 unk3D[0x3];
} BattleCommandRow; // Size: 0x40

// Candidate scan order for target selection.
typedef struct {
    /* 0x0 */ u8 cursor;     // next entry of order[] to consider
    /* 0x1 */ u8 order[0xB]; // slot ids, in candidate order
} BattleTargetOrder; // Size: 0xC

extern u8 *g_BattleCommandQueue;

extern u8 *g_BattleEntry3StringTable;
extern u8 *g_BattleDisplayState;
extern u8 *g_BattleSpriteColumnWork;
extern void *g_BattleSlotStringTable;
extern u8 *g_BattlePrimPool;
extern u8 g_BattleCommandCodes[];
extern u8 g_BattleCommandSlotIds[];
extern u8 g_BattleSoundEnabled;
extern u8 g_BattleSlotFlags[];
extern BattleTargetOrder g_BattleTurnScan;
extern u8 g_BattleAutoCommandRunning;
extern u8 g_BattleGaugeMarkYOffsets[][6];
extern u8 *g_BattleGraphicsWork;
extern s32 g_BattlePrimStartIndex[];

extern void *BattleAllocHeapBlock(s32, s32);
extern void BattleSetArchive20Entry3(void);
extern void BattleReleaseEffectSlotIfChar4(u8);
extern void BattleWaitForArchiveSync(void);
extern int ArchiveDecodeAlignedSize(unsigned int entryIndex);
extern s32 ArchiveReadFileToBuffer(s32 index, u8* pBuffer, u32 arg2, u32 flags);
extern u_int HeapFree(void* pMem);
extern void* bzero(u_char* pDst, int size);
extern u8 *g_BattlePulseTrianglePrims;
extern u8 g_BattleGearAttackLevel;
extern u8 BattleFindTargetSlotInDirection(u8 arg0, u8 arg1);
extern void BattleOpenAmmoWindow(u8 arg0);
extern u16 BattleSlotBitMask(u8 arg0);
extern void BattleFocusCameraOnSlots(s32 slotMask);
extern void BattleApplySlotMaskToEffects(u16 arg0);
extern void BattleClaimPartyGearArea(u8 arg0);
extern void BattleResetSlotEffectWords(u8 arg0);
extern void BattleFinishActorAnimationAndReleaseSlot(s32 index);
extern void BattleLeaveSlotArea(u8 arg0);
extern u8 g_BattleSlotStateFlags[];
extern u8 g_BattleActorCharIds[];
extern u8 g_FieldPlayerWalkmeshMaterial;
// A u16 field of the 0x48-byte records of queued commands.
typedef struct {
    /* 0x0 */ u16 mask;
    /* 0x2 */ u8 unk2[0x46];
} BattleCommandMaskRecord; // Size: 0x48
extern BattleCommandMaskRecord g_BattleCommandSlotMasks[];
extern void BattleHidePulseTriangles(void);
extern void BattleCloseAmmoWindow(u8 arg0, u8 arg1);
extern u16 D_800D2C0C[];
extern void BattleBuildGearActionWork(u8 arg0);
extern void BattleBuildSpritePrimLists(); // called without a prototype
extern void BattleBuildGearFuelDigits(u8 arg0);
extern s32 BattleUpdateFrame(void);
extern u8 BattlePairTargetable(u8 arg0, u8 arg1);
extern u8 BattleClearSlotGuard(u8 arg0);
extern void BattleRollAutoCommand(u8 arg0, u8 *pInfo, u8 *pField);
extern u8 GameRandomByteRange(s32 arg0, u8 arg1);
extern void BattleResetCommandRecords(s32 arg0, s32 arg1);
extern s32 BattleBuildPathToSlotArea(u8 from, u8 to);
extern void BattleInitActorSlotAnimation(s32 arg0, s32 arg1, s32 arg2, s32 arg3);
extern s32 BattleAdvanceCommandStep(u8 arg0, u8 arg1);
extern void BattlePlaySoundWithBaseId(u8 arg0);
extern void BattleCancelActorAction(void);
extern void BattleDrawGaugeCount(void);
extern void BattleDrawCommandSlotRows(u8 arg0, u8 arg1);
extern s32 BattleCheckCommandKeyStatusBit(u8 arg0, u8 arg1);
extern u8 g_BattleGaugeCountdownTable[][8];
extern void BattleQueueOneActorCommand(u8 arg0);
extern void BattleSetSlotGuard(u8 arg0);
extern u8 g_BattleAttackerMovedToArea;
extern u8 g_BattleTargetSlot;
extern u8 g_BattleExitState;
// The 0x170-byte per-slot rows whose first halfword a queued ability spends from.
typedef struct {
    /* 0x0 */ u16 points;
    /* 0x2 */ u8 unk2[0x16E];
} BattleSlotPoints; // Size: 0x170
extern BattleSlotPoints D_800CCD38[];
extern u8 g_BattleCharacterRowCosts[];
extern u8 g_BattleMenuEvent;
extern u8 g_BattleLastMenuEvent;
extern u8 BattleRunFourSlotCommandMenu(u8 arg0);
extern void BattlePlaySoundIfEnabled(u8 arg0);
extern void BattleBeginSlotApproach(u8 arg0);
extern void BattleEnsureTargetSlotInCandidateList(u8 arg0);
extern void BattleInitPulseTrianglePrims(void);
extern void BattleCallInGear(u8 arg0); 
extern u8 BattleRunTwoSlotCommandMenu(u8 arg0);
extern u8 BattleRunQueuedSlotCommands(u8 arg0);
extern void BattleActivateSelectedCommand(u8 arg0);
extern u8 g_BattleTaskListBusy;
extern u8 g_BattleMenuEventHistory;
// The 8-byte per-slot records at g_BattleSlotDisplayValue; only the value is named here.
typedef struct {
    /* 0x0 */ u8 value;
    /* 0x1 */ u8 unk1[7];
} BattleSlotDisplayValue; // Size: 0x8
extern BattleSlotDisplayValue g_BattleSlotDisplayValue[];
// The 0x170-byte per-slot rows whose first halfword is the status mask.
typedef struct {
    /* 0x0 */ u16 status;
    /* 0x2 */ u8 unk2[0x16E];
} BattleSlotStatusRow; // Size: 0x170
extern BattleSlotStatusRow g_BattleSlotStatusRows[];
extern u16 g_BattleSlotEntries[];
// Two rows of one u16 per slot: the display values, then the countdown timers
// (g_BattleSlotCountdownTimers, row 1).
extern u16 g_BattleSlotDisplayValues[][11];
extern u16 g_BattleCommandBitMasks[];
extern u8 D_800D32A4[];
extern u8 g_BattleQueuedCommandsRunning;
extern void BattleClearCommandKey(void);
extern void BattleNoOpCallback(); // called without a prototype
extern s32 BattleBuildMenuPagePrims(u8 arg0, u8 arg1, u8 arg2);
extern s32 BattleAdvanceSlotMenuStateEventCommand(u32 arg0);
extern u32 BattleHandleGearAttackInput(u8 arg0);
extern void BattleAdvanceSlotMenuStateEventDisplay(u8 arg0);
extern void BattleAdvanceSlotMenuStateEventActivate(u8 arg0);
extern void BattleAdvanceSlotMenuStateEventExit(u8 arg0);
extern void BattleAdvanceSlotMenuStateEventFourSlot(u8 arg0);
extern void BattleAdvanceSlotMenuStateEventQueue(u8 arg0);
extern void BattleAdvanceSlotMenuStateEventSubMode(u8 arg0);
extern void BattleAdvanceSlotMenuStateEventEscape(u8 arg0);
extern void BattleAdvanceSlotMenuState(u8 arg0);
extern void BattleAdvanceSlotMenuStateGearAttack(u8 arg0);
extern void BattleAdvanceSlotMenuStateCommandGrid(u8 arg0);
extern void BattleAdvanceSlotMenuStateCharge(u8 arg0);
extern void BattleAdvanceSlotMenuStateAE(u8 arg0);
extern void BattleAdvanceSlotMenuStateSlotFlags(u8 arg0);
extern void BattleAdvanceSlotMenuStateSubMode(u8 arg0);
extern void BattleAdvanceSlotMenuStateGearEscape(u8 arg0);
extern void BattleAdvanceSlotMenuStateText(u8 arg0);


#define SLOT_MENU ((BattleActorSlots *)g_BattleCommandQueue)

// Gauge marks: one line per point of the maximum below the top one, double
// buffered, and the count lit (one fewer when the gauge is full).
void BattleUpdateGaugeMarks(u8 gaugeMax, u8 gaugeValue) {
    s32 i;

    if (gaugeMax == gaugeValue) {
        gaugeValue--;
    }
    for (i = 0; i < gaugeMax - 1; i++) {
        setXY2(&((LINE_F2 *)(g_BattleGraphicsWork + 0x908))[i * 2 + g_BattlePrimStartIndex[0]],
               0xC, g_BattleGaugeMarkYOffsets[gaugeMax][i] + 0x5E,
               0x12, g_BattleGaugeMarkYOffsets[gaugeMax][i] + 0x5E);
    }
    g_BattleDisplayState[0x97] = gaugeValue;
    g_BattleDisplayState[0x98] = *(u8 *)g_BattlePrimStartIndex;
}

void BattleFreeSlotStringTable(void) {
    if (g_BattleDisplayState[0xAE] != 0) {
        HeapFree(g_BattleSlotStringTable);
        g_BattleDisplayState[0xAE] = 0;
    }
}

void BattleLoadSlotStringTable(u8 slot) {
    s32 entryIndex;

    if (g_BattleDisplayState[0xAE] != 0) {
        return;
    }
    BattleWaitForArchiveSync();
    if (g_BattleSlotFlags[slot * 8] == 0) {
        entryIndex = 1;
    } else {
        entryIndex = 2;
    }
    BattleSetArchive20Entry3();
    g_BattleSlotStringTable = (void *)BattleAllocHeapBlock(ArchiveDecodeAlignedSize(entryIndex), 0);
    ArchiveReadFileToBuffer(entryIndex, g_BattleSlotStringTable, 0, 0x80);
    BattleWaitForArchiveSync();
    g_BattleDisplayState[0xAE] = 1;
}

void BattleFreeEntry3StringTable(void) {
    if (g_BattleDisplayState[0x96] != 0) {
        HeapFree(g_BattleEntry3StringTable);
        g_BattleDisplayState[0x96] = 0;
    }
}

void BattleLoadEntry3StringTable(void) {
    s32 pBuffer;

    if (g_BattleDisplayState[0x96] == 0) {
        BattleWaitForArchiveSync();
        BattleSetArchive20Entry3();
        pBuffer = BattleAllocHeapBlock(ArchiveDecodeAlignedSize(3), 0);
        g_BattleEntry3StringTable = (u8 *)pBuffer;
        ArchiveReadFileToBuffer(3, (void *)pBuffer, 0, 0x80);
        BattleWaitForArchiveSync();
        g_BattleDisplayState[0x96] = 1;
    }
}

void BattleAllocDrawBuffer(void) {
    u8 *pBuffer;

    pBuffer = (u8 *)BattleAllocHeapBlock(0x5DA4, 0);
    g_BattleSpriteColumnWork = pBuffer;
    bzero(pBuffer, 0x5DA4);
    *(u16 *)(g_BattleSpriteColumnWork + 0x5D9C) = 0xA0;
    *(u16 *)(g_BattleSpriteColumnWork + 0x5D9E) = 0x64;
}


// The stat digit sprites of one slot: rows 2..4 of 4 bytes each from 0x08 of
// its command row, 0xFF blank, 0x83 the digit zero.
#define STAT_DIGITS(slot) (g_BattleCommandQueue + ((slot) << 6))

void BattleSetupGearCommandPanel(u8 slot) {
    s32 i;
    u8 value;
    u8 digit;
    s32 digitCount;

    BattleBuildGearActionWork(slot);
    for (i = 2; i < 5; i++) {
        value = D_800D2C0C[i - 2];
        STAT_DIGITS(slot)[i * 4 + 8] = 0xFF;
        STAT_DIGITS(slot)[i * 4 + 9] = 0xFF;
        STAT_DIGITS(slot)[i * 4 + 10] = 0xFF;
        digit = value / 100;
        digitCount = 0;
        if (digit != 0) {
            value -= digit * 100;
            STAT_DIGITS(slot)[i * 4 + 8] = digit + 0x83;
            digitCount = 1;
        }
        digit = value / 10;
        if (digit != 0 || digitCount != 0) {
            value -= digit * 10;
            STAT_DIGITS(slot)[i * 4 + digitCount++ + 8] = digit + 0x83;
        }
        STAT_DIGITS(slot)[i * 4 + digitCount + 8] = value + 0x83;
    }
    BattleAllocDrawBuffer();
    if (g_BattleActorCharIds[slot] != 7) {
        BattleBuildSpritePrimLists(slot);
        BattleUpdateFrame();
        BattleBuildGearFuelDigits(slot);
        BattleUpdateFrame();
        g_BattleDisplayState[0xAD] = 1;
        g_BattleDisplayState[0xC7] = 1;
    }
}



void BattleResetActorDrawState(u8 slot) {
    s32 index;

    g_BattleDisplayState[0xAD] = 0;
    g_BattleDisplayState[0xC7] = 0;
    g_BattleDisplayState[0xA8] = 0;
    index = slot * 8;
    if (g_BattleSlotFlags[index] == 2) {
        g_BattleSlotFlags[index] = 1;
    }
    HeapFree(g_BattleSpriteColumnWork);
}

void BattleRunSlotTurnMenu(u8 slot) {
    s32 i;
    u8 target;

    SLOT_MENU->menuRunning = 1;
    SLOT_MENU->commandAppended = 0;
    SLOT_MENU->eventHandled = 0;
    SLOT_MENU->colorShift = 0;
    SLOT_MENU->commandQueued = 0;
    SLOT_MENU->lastMenuState = 0xFF;
    SLOT_MENU->gaugeSpent = 0;
    SLOT_MENU->unk2E4 = 0;
    SLOT_MENU->commandCostIndex = 0;
    SLOT_MENU->gaugeValue = SLOT_MENU->gaugeMax = D_800D32A4[slot * 8];
    ((BattleWork *)g_BattleDisplayState)->panelMode[slot] = 3;
    SLOT_MENU->unk2E7 = 0;
    g_BattleLastMenuEvent = 0xFF;
    g_BattleTaskListBusy = 0;
    while (((BattleWork *)g_BattleDisplayState)->panelMode[slot] != 1) {
        BattleUpdateFrame();
    }
    g_BattleSoundEnabled = 1;
    BattlePlaySoundIfEnabled(0x5A);
    g_BattleSoundEnabled = 0;
    for (i = 0; i < 0x10; i++) {
        SLOT_MENU->slot[slot].commandFlags[i] =
            g_BattleSlotStatusRows[slot].status & g_BattleCommandBitMasks[i];
    }
    if (g_BattleActorCharIds[slot] == 7 && g_BattleSlotFlags[slot * 8] != 0) {
        SLOT_MENU->slot[slot].commandFlags[13] = g_BattleCommandBitMasks[13];
        SLOT_MENU->slot[slot].commandFlags[4] = g_BattleCommandBitMasks[4];
    }
    if (g_BattleActorCharIds[slot] == 4) {
        if (g_BattleSlotFlags[slot * 8] == 0) {
            if (((u8 *)&g_GameState + 0x2286)[g_GameState.characters[4].extraWeaponIds[0]] == 0) {
                SLOT_MENU->slot[slot].commandFlags[0] = g_BattleCommandBitMasks[0];
            }
            if (((u8 *)&g_GameState + 0x2286)[g_GameState.characters[4].extraWeaponIds[3]] == 0) {
                SLOT_MENU->slot[slot].commandFlags[2] = g_BattleCommandBitMasks[2];
            }
        } else {
            if (((u8 *)&g_GameState + 0x22B6)[g_GameState.gears[g_GameState.characters[4].gearId].extraWeaponIds[0]] == 0) {
                SLOT_MENU->slot[slot].commandFlags[0] = g_BattleCommandBitMasks[0];
            }
            if (((u8 *)&g_GameState + 0x22B6)[g_GameState.gears[g_GameState.characters[g_BattleActorCharIds[slot]].gearId].extraWeaponIds[3]] == 0) {
                SLOT_MENU->slot[slot].commandFlags[2] = g_BattleCommandBitMasks[2];
            }
        }
    }
    if (g_BattleSlotFlags[slot * 8] == 0) {
        if (SLOT_MENU->slot[slot].commandFlags[9] == 0) {
            SLOT_MENU->menuState = 1;
            g_BattleMenuEventHistory = 0;
        } else {
            SLOT_MENU->menuState = 4;
            g_BattleMenuEventHistory = 3;
        }
        if (g_BattleSlotEntries[slot * 0xB8] & 2) {
            SLOT_MENU->menuState = 2;
            g_BattleMenuEventHistory = 1;
        }
        BattleAllocDrawBuffer();
    } else {
        if (SLOT_MENU->slot[slot].commandFlags[9] == 0) {
            SLOT_MENU->menuState = 0x10;
            g_BattleMenuEventHistory = 0;
        } else {
            SLOT_MENU->menuState = 0x13;
            g_BattleMenuEventHistory = 3;
        }
        BattleSetupGearCommandPanel(slot);
    }
    BattleClearCommandKey();
    BattleClearSlotGuard(slot);
    BattleFocusCameraOnSlots(BattleSlotBitMask(slot) |
        BattleSlotBitMask(SLOT_MENU->slot[slot].targetSlot));
    target = SLOT_MENU->slot[slot].targetSlot;
    if (SLOT_MENU->slot[slot].targetSlot == 0xFF) {
        target = 0;
    }
    BattleApplySlotMaskToEffects(BattleSlotBitMask(target));
    while (SLOT_MENU->eventHandled == 0 && g_BattleExitState == 0 && SLOT_MENU->commandFinished == 0) {
        if (g_BattleSlotFlags[slot * 8] == 0) {
            BattleUpdateGaugeMarks(SLOT_MENU->gaugeMax, SLOT_MENU->gaugeValue);
        }
        if (SLOT_MENU->lastMenuState != SLOT_MENU->menuState) {
            SLOT_MENU->repeatPending = 0;
            SLOT_MENU->lastMenuState = SLOT_MENU->menuState;
            g_BattleDisplayState[0xCB] = 0;
            g_BattleDisplayState[0xA3] = BattleBuildMenuPagePrims(slot, SLOT_MENU->menuState, SLOT_MENU->colorShift);
            g_BattleDisplayState[0xCB] = 1;
        }
        if (g_BattleMenuEvent == 0xFF) {
            break;
        }
        BattleUpdateFrame();
        if (SLOT_MENU->commandFinished != 0) {
            break;
        }
        if (SLOT_MENU->colorShift == 0) {
            g_BattleSoundEnabled = 1;
        }
        switch (SLOT_MENU->menuState) {
        case 0x1:
            BattleAdvanceSlotMenuStateEventDisplay(slot);
            break;
        case 0x2:
            BattleAdvanceSlotMenuStateEventActivate(slot);
            break;
        case 0x3:
            BattleAdvanceSlotMenuStateEventExit(slot);
            break;
        case 0x4:
            BattleAdvanceSlotMenuStateEventFourSlot(slot);
            break;
        case 0x64:
            SLOT_MENU->lastMenuState = 0xFF;
            // fallthrough
        case 0x5:
            BattleAdvanceSlotMenuStateEventCommand(slot);
            break;
        case 0x7:
            BattleAdvanceSlotMenuStateEventQueue(slot);
            break;
        case 0x8:
            BattleAdvanceSlotMenuStateEventSubMode(slot);
            break;
        case 0x9:
            BattleAdvanceSlotMenuStateEventEscape(slot);
            break;
        case 0xA:
            BattleAdvanceSlotMenuState(slot);
            break;
        case 0x10:
            BattleAdvanceSlotMenuStateGearAttack(slot);
            break;
        case 0x11:
            BattleAdvanceSlotMenuStateCommandGrid(slot);
            break;
        case 0x12:
            BattleAdvanceSlotMenuStateCharge(slot);
            break;
        case 0x13:
            BattleAdvanceSlotMenuStateAE(slot);
            break;
        case 0x15:
            BattleAdvanceSlotMenuStateSlotFlags(slot);
            break;
        case 0x16:
            BattleAdvanceSlotMenuStateSubMode(slot);
            break;
        case 0x17:
            BattleAdvanceSlotMenuStateGearEscape(slot);
            break;
        case 0x18:
            BattleAdvanceSlotMenuStateText(slot);
            break;
        case 0x65:
            SLOT_MENU->lastMenuState = 0xFF;
            // fallthrough
        case 0x19:
            BattleHandleGearAttackInput(slot);
            break;
        default:
            break;
        }
    }
    g_BattleDisplayState[0xCB] = 0;
    g_BattleDisplayState[0xAF] = 0;
    ((BattleWork *)g_BattleDisplayState)->panelMode[slot] = 0;
    ((BattleWork *)g_BattleDisplayState)->panelActive[slot] = 0;
    if (SLOT_MENU->gaugeSpent != 0) {
        g_BattleSlotDisplayValue[slot].value += SLOT_MENU->gaugeValue;
        if (g_BattleSlotDisplayValue[slot].value > 0x1C) {
            g_BattleSlotDisplayValue[slot].value = 0x1C;
        }
    }
    g_BattleSoundEnabled = 0;
    BattleNoOpCallback(slot, 0x100);
    if (SLOT_MENU->eventHandled != 0 || g_BattleExitState != 0) {
        BattleFreeSlotStringTable();
        BattleFreeEntry3StringTable();
        BattleResetActorDrawState(slot);
        BattleReleaseEffectSlotIfChar4(slot);
    }
    g_BattleSlotDisplayValues[1][slot] = g_BattleSlotDisplayValues[0][slot];
    ((BattleWork *)g_BattleDisplayState)->slotMarks[slot] = 1;
    g_BattleQueuedCommandsRunning = 0;
}

s32 BattleFindLowestCountdownOtherSlot(u8 slot) {
    s32 best = 0xFF;
    s32 i = g_BattleTurnScan.cursor;
    s32 bestSlot;
    s32 candidate;
    // g_BattleSlotCountdownTimers is 0x2F bytes past the ring; retail forms the
    // table off the ring base (addiu t3,v0,0x2F), so naming the symbol costs 4 bytes.
    s16 *pTimers = (s16 *)((u8 *)&g_BattleTurnScan + 0x2F);

    do {
        candidate = g_BattleTurnScan.order[i];
        i++;
        if (pTimers[candidate] < best && candidate != slot) {
            bestSlot = candidate;
            best = *(u8 *)&pTimers[candidate];
        }
        if (i == sizeof(g_BattleTurnScan.order)) {
            i = 0;
        }
    } while (i != g_BattleTurnScan.cursor);
    return bestSlot;
}

void BattleQueueCommandFE(u8 slot) {
    g_BattleCommandSlotIds[g_BattleCommandQueue[0x2DA] * 0x48] = 0xFE;
    g_BattleCommandCodes[g_BattleCommandQueue[0x2DA] * 0x48] = slot;
    g_BattleSoundEnabled = 0;
}

void BattleFinishCommandAndFreeMenuAssets(void) {
    g_BattleCommandQueue[0x2DB] = 1;
    if (g_BattleCommandQueue[0x2D3] < 3 && g_BattleAutoCommandRunning == 0) {
        BattleFreeSlotStringTable();
        BattleFreeEntry3StringTable();
        BattleResetActorDrawState(g_BattleCommandQueue[0x2D3]);
        BattleReleaseEffectSlotIfChar4(g_BattleCommandQueue[0x2D3]);
    }
}

void BattleSetActorFlag34(u8 index) {
    u8 *pEntry = g_BattlePrimPool;

    pEntry += index * 0x38;
    pEntry[0x34] = 1;
}

void BattleRunAutoSlotCommand(u8 slot) {
    u8 action[8];
    u8 targets[0xB];
    u8 isDeclined = 1;
    u8 cost;
    s32 i;
    s32 count;
    s32 actionRow;
    s32 result;

    BattleUpdateFrame();
    for (i = 0; i < 0xB; i++) {
        targets[i] = 0xFF;
    }
    SLOT_MENU->menuRunning = 1;
    SLOT_MENU->eventHandled = 0;
    BattleClearSlotGuard(slot);
    BattleRollAutoCommand(slot, action, (u8 *)&SLOT_MENU->slot[slot].commandFlags[7]);
    if (action[0] == 1 || action[0] == 2) {
        count = 0;
        for (i = 0; i < 0xB; i++) {
            if (BattlePairTargetable(slot, i) != 0) {
                targets[count++] = i;
            }
        }
        while ((g_BattleTargetSlot = targets[GameRandomByteRange(0, 0xA)]) == 0xFF ||
               g_BattleTargetSlot == slot) {
        }
    }
    BattleResetCommandRecords(slot, g_BattleTargetSlot);
    SLOT_MENU->slot[slot].targetSlot = g_BattleTargetSlot;
    BattleFocusCameraOnSlots(BattleSlotBitMask(slot) | BattleSlotBitMask(SLOT_MENU->slot[slot].targetSlot));
    BattleUpdateFrame();
    g_BattleAutoCommandRunning = 1;
    switch (action[0]) {
    case 1:
        g_BattleAttackerMovedToArea = 0;
        if (g_BattleActorCharIds[slot] != 4) {
            g_BattleCommandCodes[SLOT_MENU->count * 0x48] = slot;
            g_BattleCommandSlotIds[SLOT_MENU->count * 0x48] = 0xFD;
            g_BattleCommandSlotMasks[SLOT_MENU->count].mask = 0;
            g_BattleCommandRecords[SLOT_MENU->count].slotMask =
                BattleSlotBitMask(SLOT_MENU->slot[slot].targetSlot);
            SLOT_MENU->count++;
        }
        if (g_BattleSlotFlags[slot * 8] == 0) {
            SLOT_MENU->commandCostIndex = 0;
        } else {
            SLOT_MENU->commandCostIndex = action[1];
        }
        result = BattleBuildPathToSlotArea(slot, SLOT_MENU->slot[slot].targetSlot);
        isDeclined = 0;
        BattleInitActorSlotAnimation(result, slot, SLOT_MENU->slot[slot].targetSlot, BattleFindLowestCountdownOtherSlot(slot));
        BattleAdvanceCommandStep(slot, action[1] + 1);
        BattleQueueCommandFE(slot);
        break;
    case 2:
        actionRow = action[1] + 0x16;
        cost = g_BattleCharacterRowCosts[slot * 0x5F0 + actionRow * 0x28];
        if (D_800CCD38[slot].points >= cost) {
            D_800CCD38[slot].points -= cost;
            SLOT_MENU->commandId = action[1];
            BattleQueueOneActorCommand(slot);
            isDeclined = 0;
        }
        break;
    case 4:
        BattleCallInGear(slot);
        isDeclined = 0;
        SLOT_MENU->eventHandled = 1;
        break;
    }
    if (isDeclined != 0) {
        BattleSetSlotGuard(slot);
        SLOT_MENU->menuRunning = 0;
        SLOT_MENU->eventHandled = 1;
    }
    while (SLOT_MENU->eventHandled == 0 && g_BattleExitState == 0 && SLOT_MENU->commandFinished == 0) {
        BattleUpdateFrame();
    }
    g_BattleAutoCommandRunning = 0;
}
