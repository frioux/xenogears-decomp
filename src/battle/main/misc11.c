#include "common.h"
#include "battle/battle_work.h"
#include "main/game.h"
#include "psyq/libgpu.h"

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
extern BattleTargetOrder g_BattleTargetScan;
extern u8 D_800C204C;
extern u8 D_800C3202[][6];
extern u8 *g_BattleGraphicsWork;
extern s32 g_BattlePrimStartIndex[];

extern s32 BattleAllocHeapBlock(s32, s32);
extern void BattleSetArchive20Entry3(void);
extern void BattleReleaseEffectSlotIfChar4(u8);
extern void BattleWaitForArchiveSync(void);
extern int ArchiveDecodeAlignedSize(unsigned int entryIndex);
extern void ArchiveReadFileToBuffer(s32 index, void *pBuffer, u32 arg2, u32 flags);
extern void HeapFree(void *pMem);
extern void bzero(void *p, s32 n);
extern u8 *g_BattlePulseTrianglePrims;
extern u8 g_BattleCommandCharIndex;
extern u8 BattleFindTargetSlotInDirection(u8 arg0, u8 arg1);
extern void func_80093B08(u8 arg0);
extern u16 BattleSlotBitMask(u8 arg0);
extern void BattleBeginAnimTask(u16 arg0);
extern void BattleApplySlotMaskToEffects(u16 arg0);
extern void BattleAllocCharSlot(u8 arg0);
extern void BattleResetSlotEffectWords(u8 arg0);
extern void BattleFinishActorAnimationAndReleaseSlot(u8 arg0);
extern void BattleReleaseCharSlot(u8 arg0);
extern u8 g_BattleSlotConditions[];
extern u8 g_BattleSlotReleasedFlags[];
extern u8 g_BattleActorCharIds[];
extern u8 g_FieldPlayerWalkmeshMaterial;
// A u16 field of the 0x48-byte records of queued commands.
typedef struct {
    /* 0x0 */ u16 mask;
    /* 0x2 */ u8 unk2[0x46];
} BattleCommandMaskRecord; // Size: 0x48
extern BattleCommandMaskRecord g_BattleCommandSlotMasks[];
extern BattleCommandMaskRecord g_BattleCommandRecords[];
extern void BattleClearFlagC6(void);
extern void BattleClearSlotFlagsIfChar4(u8 arg0, u8 arg1);
extern u16 D_800D2C0C[];
extern void func_8009A2D4(u8 arg0);
extern void BattleBuildSpritePrimLists(u8 arg0);
extern void BattleDrawSlotValueDigitColumns(u8 arg0);
extern void BattleUpdateFrame(void);
extern u8 BattlePairTargetable(u8 arg0, u8 arg1);
extern void BattleClearSlotFlag15A1(u8 arg0);
extern void BattleRollActorActionCondition(u8 arg0, u8 *pInfo, u8 *pField);
extern u8 GameRandomByteRange(s32 arg0, u8 arg1);
extern void BattleInitSlotRowsForActor(s32 arg0, s32 arg1);
extern s32 func_800877E0(s32 arg0, s32 arg1);
extern void BattleInitActorSlotAnimation(s32 arg0, s32 arg1, s32 arg2, s32 arg3);
extern s32 BattleAdvanceCommandStep(u8 arg0, u8 arg1);
extern void BattlePlaySoundWithBaseId(u8 arg0);
extern void BattleActorInitSpriteFromSlot(void);
extern void BattleDrawCommandRowSprites(void);
extern void BattleDrawCommandSlotRows(u8 arg0, u8 arg1);
extern s32 BattleCheckCommandKeyStatusBit(u8 arg0, u8 arg1);
extern u8 g_BattleGaugeCountdownTable[][8];
extern void BattleQueueOneActorCommand(u8 arg0);
extern void BattleSetSlotFlag15A1(u8 arg0);
extern u8 g_BattleSlotDisplayInitialized;
extern u8 g_BattleTargetSlot;
extern u8 g_BattleExitState;
// The 0x170-byte per-slot rows whose first halfword a queued ability spends from.
typedef struct {
    /* 0x0 */ u16 points;
    /* 0x2 */ u8 unk2[0x16E];
} BattleSlotPoints; // Size: 0x170
extern BattleSlotPoints D_800CCD38[];
extern u8 g_BattleCharacterRowValues[];
extern u8 g_BattleMenuEvent;
extern u8 g_BattleLastMenuEvent;
extern u8 BattleRunFourSlotCommandMenu(u8 arg0);
extern void BattlePlaySoundIfEnabled(u8 arg0);
extern void BattleSetupActorSlotDisplay(u8 arg0);
extern void BattleEnsureTargetSlotInCandidateList(u8 arg0);
extern void BattleInitPulseTrianglePrims(void);
extern void BattleMarkSlotReleased(u8 arg0); 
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
extern u16 D_800C3234[];
extern u8 D_800D32A4[];
extern u8 D_800C4928;
extern void BattleClearCommandSlots(void);
extern void BattleNoOpCallback(s32 arg0, s32 arg1);
extern s32 func_8008D598(u8 arg0, u8 arg1, u8 arg2);
extern s32 BattleAdvanceSlotMenuStateEventCommand(u8 arg0);
extern u32 func_80083948(u8 arg0);
extern void BattleAdvanceSlotMenuStateEventDisplay(u8 arg0);
extern void BattleAdvanceSlotMenuStateEventActivate(u8 arg0);
extern void BattleAdvanceSlotMenuStateEventExit(u8 arg0);
extern void BattleAdvanceSlotMenuStateEventFourSlot(u8 arg0);
extern void BattleAdvanceSlotMenuStateEventQueue(u8 arg0);
extern void BattleAdvanceSlotMenuStateEventSubMode(u8 arg0);
extern void BattleAdvanceSlotMenuStateEventRandom(u8 arg0);
extern void BattleAdvanceSlotMenuState(u8 arg0);
extern void BattleSetActorSlotDisplayMode(u8 arg0);
extern void BattleSetActorSlotMenuMode(u8 arg0);
extern void BattleAdvanceSlotMenuStateCounter(u8 arg0);
extern void BattleAdvanceSlotMenuStateAE(u8 arg0);
extern void BattleAdvanceSlotMenuStateSlotFlags(u8 arg0);
extern void BattleAdvanceSlotMenuStateSubMode(u8 arg0);
extern void BattleAdvanceSlotMenuStateRandom(u8 arg0);
extern void BattleAdvanceSlotMenuStateText(u8 arg0);

typedef struct {
    /* 0x00 */ u8 unk0[0x10];
    /* 0x10 */ u8 statDigits[3][4];
    // One word per command: the character's command bit for it, so nonzero means
    // the slot may use it. The menu handlers test one word per menu event.
    /* 0x1C */ u16 commandFlags[16];
    /* 0x3C */ u8 targetSlot; // the slot this one targets, 0xFF for none
    /* 0x3D */ u8 unk3D[0x3];
} BattleActorSlot; // Size: 0x40

// 0x2F8-byte block of actor slots plus the slot menu state that follows them.
typedef struct {
    /* 0x000 */ BattleActorSlot slot[0xB];
    /* 0x2C0 */ u8 unk2C0[0x4];
    /* 0x2C4 */ u8 queuedActionIds[0x7]; // 0xFF for no entry; BattleRunQueuedSlotCommands passes each to BattleBeginActorAction
    /* 0x2CB */ u8 unk2CB;
    /* 0x2CC */ u8 commandKey[7];
    /* 0x2D3 */ u8 actorIndex; // the slot the queued command is being built for
    /* 0x2D4 */ u8 gaugeValue; // the reading the menu spends, the second index of the g_BattleGaugeCountdownTable[max * 8 + value] pair
    /* 0x2D5 */ u8 gaugeMax; // its value at menu entry, the first index of that pair and the row func_8007FBE0 draws
    /* 0x2D6 */ u8 commandKeyLength; // commandKey bytes filled, 0 for no command
    /* 0x2D7 */ u8 unk2D7[0x3];
    /* 0x2DA */ u8 count; // queued commands, the row the command tables are indexed by
    /* 0x2DB */ u8 commandFinished; // 0 while a queued command runs, 1 once it has; BattleWaitWhileStateIs8 and func_80079778 spin on it
    /* 0x2DC */ u8 unk2DC;
    /* 0x2DD */ u8 menuState; // the state each menu event handler switches to
    /* 0x2DE */ u8 eventHandled; // handlers set it to release the update wait loop
    /* 0x2DF */ u8 gaugeCost; // gauge points the confirmed command spends; BattleAdvanceCommandStep also uses it as the step index into the action-id table
    /* 0x2E0 */ u8 colorShift; // subtracted from each colour byte of the slot's prims after << 4
    /* 0x2E1 */ u8 commandQueued; // set when a handler queued its command, so its next call returns at once
    /* 0x2E2 */ u8 lastMenuState; // the menuState the current frame was built for
    /* 0x2E3 */ u8 gaugeSpent; // set when a confirmed command spent gauge; func_80080160 then folds the leftover reading into the slot display value
    /* 0x2E4 */ u8 unk2E4;
    /* 0x2E5 */ u8 unk2E5;
    /* 0x2E6 */ u8 commandId; // the picked command, indexes the 0x10-byte command entry rows
    /* 0x2E7 */ u8 unk2E7;
    /* 0x2E8 */ u8 targetSlot; // the slot being selected, the menu's copy of slot[].targetSlot
    /* 0x2E9 */ u8 commandAppended; // set once BattleAppendCommandRecord has run; both append paths return at once
    /* 0x2EA */ u8 menuRunning; // 1 while a slot menu run is in progress; cleared together with eventHandled
    /* 0x2EB */ u8 charRedrawFlags[0xB];
    /* 0x2F6 */ u8 repeatPending; // the last event was this one, so take it as a repeat
    /* 0x2F7 */ u8 unk2F7;
} BattleActorSlots; // Size: 0x2F8

#define SLOT_MENU ((BattleActorSlots *)g_BattleCommandQueue)

// Gauge marks: one line per point of the maximum below the top one, double
// buffered, and the count lit (one fewer when the gauge is full).
void func_8007FBE0(u8 arg0, u8 arg1) {
    s32 i;

    if (arg0 == arg1) {
        arg1--;
    }
    for (i = 0; i < arg0 - 1; i++) {
        setXY2(&((LINE_F2 *)(g_BattleGraphicsWork + 0x908))[i * 2 + g_BattlePrimStartIndex[0]],
               0xC, D_800C3202[arg0][i] + 0x5E,
               0x12, D_800C3202[arg0][i] + 0x5E);
    }
    g_BattleDisplayState[0x97] = arg1;
    g_BattleDisplayState[0x98] = *(u8 *)g_BattlePrimStartIndex;
}

void BattleFreeStringTableAE(void) {
    if (g_BattleDisplayState[0xAE] != 0) {
        HeapFree(g_BattleSlotStringTable);
        g_BattleDisplayState[0xAE] = 0;
    }
}

void BattleLoadStringTableAE(u8 arg0) {
    s32 type;

    if (g_BattleDisplayState[0xAE] != 0) {
        return;
    }
    BattleWaitForArchiveSync();
    if (g_BattleSlotFlags[arg0 * 8] == 0) {
        type = 1;
    } else {
        type = 2;
    }
    BattleSetArchive20Entry3();
    g_BattleSlotStringTable = (void *)BattleAllocHeapBlock(ArchiveDecodeAlignedSize(type), 0);
    ArchiveReadFileToBuffer(type, g_BattleSlotStringTable, 0, 0x80);
    BattleWaitForArchiveSync();
    g_BattleDisplayState[0xAE] = 1;
}

void BattleFreeStringTable96(void) {
    if (g_BattleDisplayState[0x96] != 0) {
        HeapFree(g_BattleEntry3StringTable);
        g_BattleDisplayState[0x96] = 0;
    }
}

void BattleLoadStringTable96(void) {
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
    *(volatile u16 *)(g_BattleSpriteColumnWork + 0x5D9C) = 0xA0;
    *(volatile u16 *)(g_BattleSpriteColumnWork + 0x5D9E) = 0x64;
}


// The stat digit sprites of one slot: rows 2..4 of 4 bytes each from 0x08 of
// its command row, 0xFF blank, 0x83 the digit zero.
#define STAT_DIGITS(slot) (g_BattleCommandQueue + ((slot) << 6))

// PARKED 94.66% under 2.7.2 (468 bytes, retail 468). This body is 100% when the unit is
// built with gcc-2.6.3-psx (battle.bin checksum OK with all of misc11 on it): the whole
// residual is the compiler. Add "battle/main/misc11." to the XenoLibrary paths in
// gears.toml, then park.py unpark.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc11", func_8007FF14);
#else
void func_8007FF14(u8 arg0) {
    s32 i;
    u8 v;
    u8 n;
    s32 digits;

    func_8009A2D4(arg0);
    for (i = 2; i < 5; i++) {
        v = D_800D2C0C[i - 2];
        STAT_DIGITS(arg0)[i * 4 + 8] = 0xFF;
        STAT_DIGITS(arg0)[i * 4 + 9] = 0xFF;
        STAT_DIGITS(arg0)[i * 4 + 10] = 0xFF;
        n = v / 100;
        digits = 0;
        if (n != 0) {
            v -= n * 100;
            STAT_DIGITS(arg0)[i * 4 + 8] = n + 0x83;
            digits = 1;
        }
        n = v / 10;
        if (n != 0 || digits != 0) {
            v -= n * 10;
            STAT_DIGITS(arg0)[i * 4 + digits++ + 8] = n + 0x83;
        }
        STAT_DIGITS(arg0)[i * 4 + digits + 8] = v + 0x83;
    }
    BattleAllocDrawBuffer();
    if (g_BattleActorCharIds[arg0] != 7) {
        BattleBuildSpritePrimLists(arg0);
        BattleUpdateFrame();
        BattleDrawSlotValueDigitColumns(arg0);
        BattleUpdateFrame();
        g_BattleDisplayState[0xAD] = 1;
        g_BattleDisplayState[0xC7] = 1;
    }
}
#endif



void BattleResetActorDrawState(u8 arg0) {
    s32 index;

    g_BattleDisplayState[0xAD] = 0;
    g_BattleDisplayState[0xC7] = 0;
    g_BattleDisplayState[0xA8] = 0;
    index = arg0 * 8;
    if (g_BattleSlotFlags[index] == 2) {
        g_BattleSlotFlags[index] = 1;
    }
    HeapFree(g_BattleSpriteColumnWork);
}

// PARKED 97.62% under 2.7.2 (2432 bytes, retail 2436). This body is 100% when the unit is
// built with gcc-2.6.3-psx (battle.bin checksum OK with all of misc11 on it): the whole
// residual is the compiler. Add "battle/main/misc11." to the XenoLibrary paths in
// gears.toml, then park.py unpark.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc11", func_80080160);
#else
void func_80080160(u8 arg0) {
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
    SLOT_MENU->unk2DC = 0;
    SLOT_MENU->gaugeValue = SLOT_MENU->gaugeMax = D_800D32A4[arg0 * 8];
    ((BattleWork *)g_BattleDisplayState)->panelMode[arg0] = 3;
    SLOT_MENU->unk2E7 = 0;
    g_BattleLastMenuEvent = 0xFF;
    g_BattleTaskListBusy = 0;
    while (((BattleWork *)g_BattleDisplayState)->panelMode[arg0] != 1) {
        BattleUpdateFrame();
    }
    g_BattleSoundEnabled = 1;
    BattlePlaySoundIfEnabled(0x5A);
    g_BattleSoundEnabled = 0;
    for (i = 0; i < 0x10; i++) {
        SLOT_MENU->slot[arg0].commandFlags[i] =
            g_BattleSlotStatusRows[arg0].status & D_800C3234[i];
    }
    if (g_BattleActorCharIds[arg0] == 7 && g_BattleSlotFlags[arg0 * 8] != 0) {
        SLOT_MENU->slot[arg0].commandFlags[13] = D_800C3234[13];
        SLOT_MENU->slot[arg0].commandFlags[4] = D_800C3234[4];
    }
    if (g_BattleActorCharIds[arg0] == 4) {
        if (g_BattleSlotFlags[arg0 * 8] == 0) {
            if (((u8 *)&g_GameState + 0x2286)[g_GameState.characters[4].extraWeaponIds[0]] == 0) {
                SLOT_MENU->slot[arg0].commandFlags[0] = D_800C3234[0];
            }
            if (((u8 *)&g_GameState + 0x2286)[g_GameState.characters[4].extraWeaponIds[3]] == 0) {
                SLOT_MENU->slot[arg0].commandFlags[2] = D_800C3234[2];
            }
        } else {
            if (((u8 *)&g_GameState + 0x22B6)[g_GameState.gears[g_GameState.characters[4].gearId].extraWeaponIds[0]] == 0) {
                SLOT_MENU->slot[arg0].commandFlags[0] = D_800C3234[0];
            }
            if (((u8 *)&g_GameState + 0x22B6)[g_GameState.gears[g_GameState.characters[g_BattleActorCharIds[arg0]].gearId].extraWeaponIds[3]] == 0) {
                SLOT_MENU->slot[arg0].commandFlags[2] = D_800C3234[2];
            }
        }
    }
    if (g_BattleSlotFlags[arg0 * 8] == 0) {
        if (SLOT_MENU->slot[arg0].commandFlags[9] == 0) {
            SLOT_MENU->menuState = 1;
            g_BattleMenuEventHistory = 0;
        } else {
            SLOT_MENU->menuState = 4;
            g_BattleMenuEventHistory = 3;
        }
        if (g_BattleSlotEntries[arg0 * 0xB8] & 2) {
            SLOT_MENU->menuState = 2;
            g_BattleMenuEventHistory = 1;
        }
        BattleAllocDrawBuffer();
    } else {
        if (SLOT_MENU->slot[arg0].commandFlags[9] == 0) {
            SLOT_MENU->menuState = 0x10;
            g_BattleMenuEventHistory = 0;
        } else {
            SLOT_MENU->menuState = 0x13;
            g_BattleMenuEventHistory = 3;
        }
        func_8007FF14(arg0);
    }
    BattleClearCommandSlots();
    BattleClearSlotFlag15A1(arg0);
    BattleBeginAnimTask(BattleSlotBitMask(arg0) |
        BattleSlotBitMask(SLOT_MENU->slot[arg0].targetSlot));
    target = SLOT_MENU->slot[arg0].targetSlot;
    if (SLOT_MENU->slot[arg0].targetSlot == 0xFF) {
        target = 0;
    }
    BattleApplySlotMaskToEffects(BattleSlotBitMask(target));
    while (SLOT_MENU->eventHandled == 0 && g_BattleExitState == 0 && SLOT_MENU->commandFinished == 0) {
        if (g_BattleSlotFlags[arg0 * 8] == 0) {
            func_8007FBE0(SLOT_MENU->gaugeMax, SLOT_MENU->gaugeValue);
        }
        if (SLOT_MENU->lastMenuState != SLOT_MENU->menuState) {
            SLOT_MENU->repeatPending = 0;
            SLOT_MENU->lastMenuState = SLOT_MENU->menuState;
            g_BattleDisplayState[0xCB] = 0;
            g_BattleDisplayState[0xA3] = func_8008D598(arg0, SLOT_MENU->menuState, SLOT_MENU->colorShift);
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
            BattleAdvanceSlotMenuStateEventDisplay(arg0);
            break;
        case 0x2:
            BattleAdvanceSlotMenuStateEventActivate(arg0);
            break;
        case 0x3:
            BattleAdvanceSlotMenuStateEventExit(arg0);
            break;
        case 0x4:
            BattleAdvanceSlotMenuStateEventFourSlot(arg0);
            break;
        case 0x64:
            SLOT_MENU->lastMenuState = 0xFF;
            // fallthrough
        case 0x5:
            BattleAdvanceSlotMenuStateEventCommand(arg0);
            break;
        case 0x7:
            BattleAdvanceSlotMenuStateEventQueue(arg0);
            break;
        case 0x8:
            BattleAdvanceSlotMenuStateEventSubMode(arg0);
            break;
        case 0x9:
            BattleAdvanceSlotMenuStateEventRandom(arg0);
            break;
        case 0xA:
            BattleAdvanceSlotMenuState(arg0);
            break;
        case 0x10:
            BattleSetActorSlotDisplayMode(arg0);
            break;
        case 0x11:
            BattleSetActorSlotMenuMode(arg0);
            break;
        case 0x12:
            BattleAdvanceSlotMenuStateCounter(arg0);
            break;
        case 0x13:
            BattleAdvanceSlotMenuStateAE(arg0);
            break;
        case 0x15:
            BattleAdvanceSlotMenuStateSlotFlags(arg0);
            break;
        case 0x16:
            BattleAdvanceSlotMenuStateSubMode(arg0);
            break;
        case 0x17:
            BattleAdvanceSlotMenuStateRandom(arg0);
            break;
        case 0x18:
            BattleAdvanceSlotMenuStateText(arg0);
            break;
        case 0x65:
            SLOT_MENU->lastMenuState = 0xFF;
            // fallthrough
        case 0x19:
            func_80083948(arg0);
            break;
        default:
            break;
        }
    }
    g_BattleDisplayState[0xCB] = 0;
    g_BattleDisplayState[0xAF] = 0;
    ((BattleWork *)g_BattleDisplayState)->panelMode[arg0] = 0;
    ((BattleWork *)g_BattleDisplayState)->panelActive[arg0] = 0;
    if (SLOT_MENU->gaugeSpent != 0) {
        g_BattleSlotDisplayValue[arg0].value += SLOT_MENU->gaugeValue;
        if (g_BattleSlotDisplayValue[arg0].value > 0x1C) {
            g_BattleSlotDisplayValue[arg0].value = 0x1C;
        }
    }
    g_BattleSoundEnabled = 0;
    BattleNoOpCallback(arg0, 0x100);
    if (SLOT_MENU->eventHandled != 0 || g_BattleExitState != 0) {
        BattleFreeStringTableAE();
        BattleFreeStringTable96();
        BattleResetActorDrawState(arg0);
        BattleReleaseEffectSlotIfChar4(arg0);
    }
    g_BattleSlotDisplayValues[1][arg0] = g_BattleSlotDisplayValues[0][arg0];
    ((BattleWork *)g_BattleDisplayState)->slotMarks[arg0] = 1;
    D_800C4928 = 0;
}
#endif

s32 BattleFindMinValueOtherSlot(u8 arg0) {
    s32 best = 0xFF;
    s32 i = g_BattleTargetScan.cursor;
    s32 sel;
    s32 idx;
    // g_BattleSlotCountdownTimers is 0x2F bytes past the ring; retail forms the
    // table off the ring base (addiu t3,v0,0x2F), so naming the symbol costs 4 bytes.
    s16 *pTimers = (s16 *)((u8 *)&g_BattleTargetScan + 0x2F);

    do {
        idx = g_BattleTargetScan.order[i];
        i++;
        if (pTimers[idx] < best && idx != arg0) {
            sel = idx;
            best = *(u8 *)&pTimers[idx];
        }
        if (i == sizeof(g_BattleTargetScan.order)) {
            i = 0;
        }
    } while (i != g_BattleTargetScan.cursor);
    return sel;
}

void BattleQueueCommandFE(u8 color) {
    g_BattleCommandSlotIds[g_BattleCommandQueue[0x2DA] * 0x48] = 0xFE;
    g_BattleCommandCodes[g_BattleCommandQueue[0x2DA] * 0x48] = color;
    g_BattleSoundEnabled = 0;
}

void BattleSetFlag2DBAndReleaseAssets(void) {
    g_BattleCommandQueue[0x2DB] = 1;
    if (g_BattleCommandQueue[0x2D3] < 3 && D_800C204C == 0) {
        BattleFreeStringTableAE();
        BattleFreeStringTable96();
        BattleResetActorDrawState(g_BattleCommandQueue[0x2D3]);
        BattleReleaseEffectSlotIfChar4(g_BattleCommandQueue[0x2D3]);
    }
}

void BattleSetActorFlag34(u8 index) {
    u8 *pEntry = g_BattlePrimPool;

    pEntry += index * 0x38;
    pEntry[0x34] = 1;
}

// PARKED 97.22% under 2.7.2 (1216 bytes, retail 1224). This body is 100% when the unit is
// built with gcc-2.6.3-psx (battle.bin checksum OK with all of misc11 on it): the whole
// residual is the compiler. Add "battle/main/misc11." to the XenoLibrary paths in
// gears.toml, then park.py unpark.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc11", func_80080C94);
#else
void func_80080C94(u8 arg0) {
    u8 info[8];
    u8 buf[0xB];
    u8 ret = 1;
    u8 cost;
    s32 i;
    s32 count;
    s32 row;
    s32 result;

    BattleUpdateFrame();
    for (i = 0; i < 0xB; i++) {
        buf[i] = 0xFF;
    }
    SLOT_MENU->menuRunning = 1;
    SLOT_MENU->eventHandled = 0;
    BattleClearSlotFlag15A1(arg0);
    BattleRollActorActionCondition(arg0, info, (u8 *)&SLOT_MENU->slot[arg0].commandFlags[7]);
    if (info[0] == 1 || info[0] == 2) {
        count = 0;
        for (i = 0; i < 0xB; i++) {
            if (BattlePairTargetable(arg0, i) != 0) {
                buf[count++] = i;
            }
        }
        while ((g_BattleTargetSlot = buf[GameRandomByteRange(0, 0xA)]) == 0xFF ||
               g_BattleTargetSlot == arg0) {
        }
    }
    BattleInitSlotRowsForActor(arg0, g_BattleTargetSlot);
    SLOT_MENU->slot[arg0].targetSlot = g_BattleTargetSlot;
    BattleBeginAnimTask(BattleSlotBitMask(arg0) | BattleSlotBitMask(SLOT_MENU->slot[arg0].targetSlot));
    BattleUpdateFrame();
    D_800C204C = 1;
    switch (info[0]) {
    case 1:
        g_BattleSlotDisplayInitialized = 0;
        if (g_BattleActorCharIds[arg0] != 4) {
            g_BattleCommandCodes[SLOT_MENU->count * 0x48] = arg0;
            g_BattleCommandSlotIds[SLOT_MENU->count * 0x48] = 0xFD;
            g_BattleCommandSlotMasks[SLOT_MENU->count].mask = 0;
            g_BattleCommandRecords[SLOT_MENU->count].mask =
                BattleSlotBitMask(SLOT_MENU->slot[arg0].targetSlot);
            SLOT_MENU->count++;
        }
        if (g_BattleSlotFlags[arg0 * 8] == 0) {
            SLOT_MENU->unk2DC = 0;
        } else {
            SLOT_MENU->unk2DC = info[1];
        }
        result = func_800877E0(arg0, SLOT_MENU->slot[arg0].targetSlot);
        ret = 0;
        BattleInitActorSlotAnimation(result, arg0, SLOT_MENU->slot[arg0].targetSlot, BattleFindMinValueOtherSlot(arg0));
        BattleAdvanceCommandStep(arg0, info[1] + 1);
        BattleQueueCommandFE(arg0);
        break;
    case 2:
        row = info[1] + 0x16;
        cost = g_BattleCharacterRowValues[arg0 * 0x5F0 + row * 0x28];
        if (D_800CCD38[arg0].points >= cost) {
            D_800CCD38[arg0].points -= cost;
            SLOT_MENU->commandId = info[1];
            BattleQueueOneActorCommand(arg0);
            ret = 0;
        }
        break;
    case 4:
        BattleMarkSlotReleased(arg0);
        ret = 0;
        SLOT_MENU->eventHandled = 1;
        break;
    }
    if (ret != 0) {
        BattleSetSlotFlag15A1(arg0);
        SLOT_MENU->menuRunning = 0;
        SLOT_MENU->eventHandled = 1;
    }
    while (SLOT_MENU->eventHandled == 0 && g_BattleExitState == 0 && SLOT_MENU->commandFinished == 0) {
        BattleUpdateFrame();
    }
    D_800C204C = 0;
}
#endif
