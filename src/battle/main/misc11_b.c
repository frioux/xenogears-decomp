#include "common.h"
#include "main/game.h"
#include "psyq/libgpu.h"
#include "battle/menu_row.h"
#include "battle/actor.h"
#include "battle/state.h"

// Played when the pressed menu event has no command bound to it.
#define BATTLE_SOUND_MENU_DENIED 0x4F

// A slot's targetSlot when the command being built has no target yet.
#define BATTLE_SLOT_NONE 0xFF
extern u8 *g_BattleDisplayState;
extern u8 g_BattleCommandCodes[];
extern u8 g_BattleCommandSlotIds[];
extern u8 g_BattleSoundEnabled;
// One slot's 8-byte status record; g_BattleSlotFlags is its +0x1.
typedef struct {
    /* 0x0 */ u8 displayValue;
    /* 0x1 */ u8 inUse;
    /* 0x2 */ u8 unk2[6];
} BattleSlotStatus; // Size: 0x8
extern BattleSlotStatus g_BattleSlotDisplayValue[];
// The per-slot digit panels in the graphics work block (BattleDigitPanel in misc2.c).
typedef struct {
    /* 0x000 */ u8 unk0[0x1E1];
    /* 0x1E1 */ u8 status;
    /* 0x1E2 */ u8 unk1E2[2];
} BattleSlotPanel; // Size: 0x1E4
typedef struct {
    /* 0x0000 */ u8 unk0[0x835C];
    /* 0x835C */ BattleSlotPanel digitPanels[MAX_PARTY_MEMBERS];
} BattleSlotPanelWork;
extern BattleSlotPanelWork *g_BattleGraphicsWork;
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
extern void BattleResetCommandRecords(s32 arg0, s32 arg1);
extern s32 BattleBuildPathToSlotArea(u8 from, u8 to);
extern s32 BattleAdvanceCommandStep(u8 arg0, u8 arg1);
extern void BattlePlaySoundWithBaseId(u8 arg0);
extern void BattleCancelActorAction(void);
extern void BattleDrawGaugeCount(void);
extern void BattleDrawCommandSlotRows(u8 arg0, u8 arg1);
extern s32 BattleCheckCommandKeyStatusBit(u8 arg0, u8 arg1);
extern u16 g_BattleSlotCountdownTimers[];
extern u8 g_BattleGaugeCountdownTable[][8];
extern void BattleQueueOneActorCommand(u8 arg0);
extern void BattleSetSlotGuard(u8 arg0);
extern u8 g_BattleExitState;
extern u8 g_BattleMenuEvent;
extern u8 g_BattleLastMenuEvent;
extern void BattleLoadSlotStringTable(u8 arg0);
extern u8 BattleRunFourSlotCommandMenu(u8 arg0);
extern void BattlePlaySoundIfEnabled(u8 arg0);
extern void BattleBeginSlotApproach(u8 arg0);
extern void BattleEnsureTargetSlotInCandidateList(u8 arg0);
extern void BattleInitPulseTrianglePrims(void);
extern void BattleCallInGear(u8 arg0); 
extern u8 BattleRunTwoSlotCommandMenu(u8 arg0);
extern u8 BattleRunQueuedSlotCommands(u8 arg0);
extern void BattleActivateSelectedCommand(u8 arg0);


extern BattleActorSlots *g_BattleCommandQueue;
extern void BattleAppendCommandRecord(u8 arg0);
extern u8 g_BattleSlotStateFlags[][0x170];
void BattleAdvanceSlotMenuStateEventDisplay(u8 slot) {
    switch (g_BattleMenuEvent) {
    case 4:
    case 6:
    case 7:
        if (g_BattleCommandQueue->slot[slot].targetSlot == BATTLE_SLOT_NONE) {
            BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
            break;
        }
        g_BattleSoundEnabled = 0;
        BattleBeginSlotApproach(slot);
        BattleEnsureTargetSlotInCandidateList(slot);
        BattleInitPulseTrianglePrims();
        g_BattleCommandQueue->menuState = 5;
        break;
    case 1:
        if (g_BattleCommandQueue->slot[slot].commandFlags[11] == 0) {
            g_BattleCommandQueue->menuState = 2;
            break;
        }
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case 2:
        g_BattleCommandQueue->menuState = 3;
        break;
    case 3:
        if (g_BattleCommandQueue->slot[slot].commandFlags[10] == 0) {
            g_BattleCommandQueue->menuState = 4;
            break;
        }
        if (g_BattleCommandQueue->repeatPending != 0
            && g_BattleLastMenuEvent == 3) {
            if (g_BattleCommandQueue->slot[slot].commandFlags[7] != 0) {
                BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
            } else {
                g_BattleCommandQueue->menuState = 0xA;
            }
            g_BattleCommandQueue->repeatPending = 0;
            break;
        }
        g_BattleCommandQueue->repeatPending = 1;
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case 0:
        if (g_BattleCommandQueue->slot[slot].commandFlags[5] == 0) {
            g_BattleCommandQueue->menuState = 7;
            break;
        }
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    }
}

void BattleAdvanceSlotMenuStateEventActivate(u8 slot) {
    switch (g_BattleMenuEvent) {
    case 4:
    case 6:
    case 7:
        if (BattleRunTwoSlotCommandMenu(slot) != 0) {
            BattleActivateSelectedCommand(slot);
        } else {
            g_BattleCommandQueue->menuState = 2;
        }
        break;
    case 0:
        if (g_BattleCommandQueue->slot[slot].commandFlags[9] == 0) {
            g_BattleCommandQueue->menuState = 1;
            break;
        }
        if (g_BattleCommandQueue->repeatPending != 0 && g_BattleLastMenuEvent == 0) {
            if (g_BattleCommandQueue->slot[slot].commandFlags[5] != 0) {
                BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
            } else {
                g_BattleCommandQueue->menuState = 7;
            }
            g_BattleCommandQueue->repeatPending = 0;
            break;
        }
        g_BattleCommandQueue->repeatPending = 1;
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case 2:
        g_BattleCommandQueue->menuState = 3;
        break;
    case 3:
        if (g_BattleCommandQueue->slot[slot].commandFlags[10] == 0) {
            g_BattleCommandQueue->menuState = 4;
            break;
        }
        if (g_BattleCommandQueue->repeatPending != 0 && g_BattleLastMenuEvent == 3) {
            if (g_BattleCommandQueue->slot[slot].commandFlags[7] != 0) {
                BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
            } else {
                g_BattleCommandQueue->menuState = 0xA;
            }
            g_BattleCommandQueue->repeatPending = 0;
            break;
        }
        g_BattleCommandQueue->repeatPending = 1;
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case 1:
        if (g_BattleCommandQueue->slot[slot].commandFlags[11] == 0) {
            g_BattleCommandQueue->menuState = 8;
            break;
        }
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    }
}

void BattleAdvanceSlotMenuStateEventExit(u8 slot) {
    switch (g_BattleMenuEvent) {
    case 4:
    case 6:
    case 7:
        BattleSetSlotGuard(slot);
        g_BattleCommandQueue->menuRunning = 0;
        g_BattleCommandQueue->eventHandled = 1;
        break;
    case 0:
        if (g_BattleCommandQueue->slot[slot].commandFlags[9] == 0) {
            g_BattleCommandQueue->menuState = 1;
            break;
        }
        if (g_BattleCommandQueue->repeatPending != 0 && g_BattleLastMenuEvent == 0) {
            if (g_BattleCommandQueue->slot[slot].commandFlags[5] != 0) {
                BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
            } else {
                g_BattleCommandQueue->menuState = 7;
            }
            g_BattleCommandQueue->repeatPending = 0;
            break;
        }
        g_BattleCommandQueue->repeatPending = 1;
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case 1:
        if (g_BattleCommandQueue->slot[slot].commandFlags[11] == 0) {
            g_BattleCommandQueue->menuState = 2;
            break;
        }
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case 3:
        if (g_BattleCommandQueue->slot[slot].commandFlags[10] == 0) {
            g_BattleCommandQueue->menuState = 4;
            break;
        }
        if (g_BattleCommandQueue->repeatPending != 0 && g_BattleLastMenuEvent == 3) {
            if (g_BattleCommandQueue->slot[slot].commandFlags[7] != 0) {
                BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
            } else {
                g_BattleCommandQueue->menuState = 0xA;
            }
            g_BattleCommandQueue->repeatPending = 0;
            break;
        }
        g_BattleCommandQueue->repeatPending = 1;
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case 2:
        if (g_BattleCommandQueue->slot[slot].commandFlags[8] == 0) {
            g_BattleCommandQueue->menuState = 9;
            break;
        }
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    }
}

void BattleAdvanceSlotMenuStateEventFourSlot(u8 slot) {
    switch (g_BattleMenuEvent) {
    case 4:
    case 6:
    case 7:
        BattleLoadSlotStringTable(slot);
        if (BattleRunFourSlotCommandMenu(slot) != 0) {
            BattleQueueOneActorCommand(slot);
        } else {
            g_BattleCommandQueue->menuState = 4;
        }
        break;
    case 0:
        if (g_BattleCommandQueue->slot[slot].commandFlags[9] == 0) {
            g_BattleCommandQueue->menuState = 1;
            break;
        }
        if (g_BattleCommandQueue->repeatPending != 0 && g_BattleLastMenuEvent == 0) {
            if (g_BattleCommandQueue->slot[slot].commandFlags[5] != 0) {
                BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
            } else {
                g_BattleCommandQueue->menuState = 7;
            }
            g_BattleCommandQueue->repeatPending = 0;
            break;
        }
        g_BattleCommandQueue->repeatPending = 1;
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case 1:
        if (g_BattleCommandQueue->slot[slot].commandFlags[11] == 0) {
            g_BattleCommandQueue->menuState = 2;
            break;
        }
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case 2:
        g_BattleCommandQueue->menuState = 3;
        break;
    case 3:
        if (g_BattleCommandQueue->slot[slot].commandFlags[7] == 0) {
            g_BattleCommandQueue->menuState = 0xA;
            break;
        }
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    }
}

void BattleInitTargetSlotFlags(s32 slot) {
    s32 i;

    if (g_BattleCommandQueue->commandAppended != 0) {
        return;
    }
    BattleFocusCameraOnSlots(BattleSlotBitMask(g_BattleCommandQueue->targetSlot));
    BattleApplySlotMaskToEffects(BattleSlotBitMask(g_BattleCommandQueue->targetSlot));
    for (i = 0; i < 4; i++) {
        if (BattleFindTargetSlotInDirection(g_BattleCommandQueue->targetSlot, i) != g_BattleCommandQueue->targetSlot) {
            (g_BattlePulseTrianglePrims + i)[0xE6] = 1;
        } else {
            (g_BattlePulseTrianglePrims + i)[0xE6] = 0;
        }
    }
    if (g_BattleGearAttackLevel != 4) {
        BattleOpenAmmoWindow(slot);
    }
}
void BattleAppendCommandRecord(u8 slot) {
    if (g_BattleCommandQueue->commandAppended != 0) {
        return;
    }
    g_BattleCommandQueue->commandAppended = 1;
    BattleApplySlotMaskToEffects(0);
    g_BattleCommandQueue->slot[slot].targetSlot = g_BattleCommandQueue->targetSlot;
    BattleFreeSlotStringTable();
    BattleFreeEntry3StringTable();
    BattleHidePulseTriangles();
    BattleFocusCameraOnSlots((u16)(BattleSlotBitMask(slot) | BattleSlotBitMask(g_BattleCommandQueue->slot[slot].targetSlot)));
    if (g_BattleActorCharIds[slot] != 4) {
        g_BattleCommandCodes[g_BattleCommandQueue->count * 0x48] = slot;
        g_BattleCommandSlotIds[g_BattleCommandQueue->count * 0x48] = 0xFD;
        g_BattleCommandSlotMasks[g_BattleCommandQueue->count].mask = 0;
        g_BattleCommandRecords[g_BattleCommandQueue->count].slotMask =
            BattleSlotBitMask(g_BattleCommandQueue->slot[slot].targetSlot);
        g_BattleCommandQueue->count++;
    }
    BattleCloseAmmoWindow(slot, 0);
}
s32 BattleAdvanceSlotMenuStateEventCommand(u8 slot) {
    s32 remain;
    g_BattleSoundEnabled = 0;
    if (g_BattleCommandQueue->commandQueued != 0) {
        return;
    }
    g_BattleCommandQueue->gaugeCost = 0;
    BattleInitTargetSlotFlags(slot);
    switch (g_BattleMenuEvent) {
    case 5:
        if (g_BattleCommandQueue->gaugeValue
            != g_BattleCommandQueue->gaugeMax) {
            BattleQueueCommandFE(slot);
            g_BattleCommandQueue->commandQueued = 1;
            break;
        }
        BattleCancelActorAction();
        g_BattleSoundEnabled = 1;
        g_BattleDisplayState[0x7B] = 0;
        g_BattleDisplayState[0xAF] = 0;
        g_BattleCommandQueue->menuState = 1;
        BattleHidePulseTriangles();
        BattleCloseAmmoWindow(slot, 1);
        break;
    case 4:
        if (g_BattleCommandQueue->slot[slot].commandFlags[2] != 0) {
            g_BattleMenuEvent = 5;
            BattlePlaySoundWithBaseId(BATTLE_SOUND_MENU_DENIED);
        }
        break;
    case 7:
        if (g_BattleCommandQueue->slot[slot].commandFlags[1] != 0) {
            g_BattleMenuEvent = 5;
            BattlePlaySoundWithBaseId(BATTLE_SOUND_MENU_DENIED);
        }
        break;
    case 6:
        if (g_BattleCommandQueue->slot[slot].commandFlags[0] != 0) {
            g_BattleMenuEvent = 5;
            BattlePlaySoundWithBaseId(BATTLE_SOUND_MENU_DENIED);
        }
    }
    if (g_BattleCommandQueue->commandAppended == 0) {
        switch (g_BattleMenuEvent) {
        case 0:
            g_BattleCommandQueue->targetSlot =
                BattleFindTargetSlotInDirection(g_BattleCommandQueue->targetSlot, 0);
            BattleResetCommandRecords(g_BattleCommandQueue->actorIndex,
                                      g_BattleCommandQueue->targetSlot);
            BattlePlaySoundWithBaseId(0x4C);
            break;
        case 1:
            g_BattleCommandQueue->targetSlot =
                BattleFindTargetSlotInDirection(g_BattleCommandQueue->targetSlot, 1);
            BattleResetCommandRecords(g_BattleCommandQueue->actorIndex,
                                      g_BattleCommandQueue->targetSlot);
            BattlePlaySoundWithBaseId(0x4C);
            break;
        case 2:
            g_BattleCommandQueue->targetSlot =
                BattleFindTargetSlotInDirection(g_BattleCommandQueue->targetSlot, 2);
            BattleResetCommandRecords(g_BattleCommandQueue->actorIndex,
                                      g_BattleCommandQueue->targetSlot);
            BattlePlaySoundWithBaseId(0x4C);
            break;
        case 3:
            g_BattleCommandQueue->targetSlot =
                BattleFindTargetSlotInDirection(g_BattleCommandQueue->targetSlot, 3);
            BattleResetCommandRecords(g_BattleCommandQueue->actorIndex,
                                      g_BattleCommandQueue->targetSlot);
            BattlePlaySoundWithBaseId(0x4C);
            break;
        }
        BattleBuildPathToSlotArea(slot, g_BattleCommandQueue->targetSlot);
    }
    g_BattleDisplayState[0xAF] = 1;
    switch (g_BattleMenuEvent) {
    case 5:
        break;
    case 4:
        if ((u8)BattleCheckCommandKeyStatusBit(4, slot) != 0) {
            remain = g_BattleCommandQueue->gaugeValue - 3;
            if (remain >= 0) {
                g_BattleCommandQueue->unk2E4++;
            }
        }
        g_BattleCommandQueue->gaugeCost++;
    case 7:
        g_BattleCommandQueue->gaugeCost++;
    case 6:
        g_BattleCommandQueue->gaugeCost++;
        if (g_BattleCommandQueue->gaugeValue
                - g_BattleCommandQueue->gaugeCost >= 0) {
            BattlePlaySoundWithBaseId(0x4D);
            BattleAppendCommandRecord(slot);
            if (g_BattleDisplayState[0xCB] != 0) {
                g_BattleCommandQueue->menuState = 0x64;
                g_BattleCommandQueue->lastMenuState = 0xFF;
                g_BattleCommandQueue->colorShift = 1;
            } else {
                g_BattleCommandQueue->menuState = 5;
                g_BattleCommandQueue->lastMenuState = 5;
            }
            g_BattleCommandQueue->gaugeValue =
                g_BattleCommandQueue->gaugeValue
                - g_BattleCommandQueue->gaugeCost;
            BattleDrawGaugeCount();
            BattleDrawCommandSlotRows(g_BattleMenuEvent, slot);
            g_BattleCommandQueue->unk2E5 =
                BattleAdvanceCommandStep(slot, g_BattleCommandQueue->gaugeCost);
            g_BattleSlotCountdownTimers[slot] =
                (g_BattleGaugeCountdownTable[g_BattleCommandQueue->gaugeMax]
                            [g_BattleCommandQueue->gaugeValue] * 100) / 56;
            g_BattleCommandQueue->gaugeSpent = 1;
        } else {
            BattlePlaySoundWithBaseId(BATTLE_SOUND_MENU_DENIED);
        }
        if (g_BattleCommandQueue->gaugeValue == 0) {
            BattleQueueCommandFE(slot);
            g_BattleCommandQueue->commandQueued = 1;
        }
        if (g_BattleCommandQueue->unk2E5 != 0) {
            BattleQueueCommandFE(slot);
            g_BattleCommandQueue->commandQueued = 1;
        }
        break;
    }
}
void BattleAdvanceSlotMenuStateEventQueue(u8 slot) {
    switch (g_BattleMenuEvent) {
    case 4:
    case 6:
    case 7:
        if (g_BattleCommandQueue->slot[slot].targetSlot == BATTLE_SLOT_NONE) {
            BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
            break;
        }
        if (BattleRunQueuedSlotCommands(slot) != 0) {
            g_BattleCommandQueue->commandQueued = 1;
            break;
        }
        g_BattleCommandQueue->menuState = 7;
        g_BattleCommandQueue->lastMenuState = 0xFF;
        break;
    case 1:
        if (g_BattleCommandQueue->slot[slot].commandFlags[11] == 0) {
            g_BattleCommandQueue->menuState = 8;
            break;
        }
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case 2:
        if (g_BattleCommandQueue->slot[slot].commandFlags[8] == 0) {
            g_BattleCommandQueue->menuState = 9;
            break;
        }
        if (g_BattleCommandQueue->repeatPending != 0
            && g_BattleLastMenuEvent == 2) {
            g_BattleCommandQueue->menuState = 3;
            g_BattleCommandQueue->repeatPending = 0;
            break;
        }
        g_BattleCommandQueue->repeatPending = 1;
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case 3:
        if (g_BattleCommandQueue->slot[slot].commandFlags[7] == 0) {
            g_BattleCommandQueue->menuState = 0xA;
            break;
        }
        if (g_BattleCommandQueue->repeatPending != 0
            && g_BattleLastMenuEvent == 3) {
            if (g_BattleCommandQueue->slot[slot].commandFlags[10] != 0) {
                BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
            } else {
                g_BattleCommandQueue->menuState = 4;
            }
            g_BattleCommandQueue->repeatPending = 0;
            break;
        }
        g_BattleCommandQueue->repeatPending = 1;
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case 0:
        if (g_BattleCommandQueue->slot[slot].commandFlags[9] == 0) {
            g_BattleCommandQueue->menuState = 1;
            break;
        }
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    }
}

void BattleAdvanceSlotMenuStateEventSubMode(u8 slot) {
    switch (g_BattleMenuEvent) {
    case 4:
    case 6:
    case 7:
        if (BattleRunTwoSlotCommandMenu(slot) != 0) {
            BattleActivateSelectedCommand(slot);
        } else {
            g_BattleCommandQueue->menuState = 8;
        }
        break;
    case 0:
        if (g_BattleCommandQueue->slot[slot].commandFlags[5] == 0) {
            g_BattleCommandQueue->menuState = 7;
            break;
        }
        if (g_BattleCommandQueue->repeatPending != 0 && g_BattleLastMenuEvent == 0) {
            if (g_BattleCommandQueue->slot[slot].commandFlags[9] != 0) {
                BattlePlaySoundIfEnabled(0x4F);
            } else {
                g_BattleCommandQueue->menuState = 1;
            }
            g_BattleCommandQueue->repeatPending = 0;
            break;
        }
        g_BattleCommandQueue->repeatPending = 1;
        BattlePlaySoundIfEnabled(0x4F);
        break;
    case 2:
        if (g_BattleCommandQueue->slot[slot].commandFlags[8] == 0) {
            g_BattleCommandQueue->menuState = 9;
            break;
        }
        if (g_BattleCommandQueue->repeatPending != 0 && g_BattleLastMenuEvent == 2) {
            g_BattleCommandQueue->menuState = 3;
            g_BattleCommandQueue->repeatPending = 0;
            break;
        }
        g_BattleCommandQueue->repeatPending = 1;
        BattlePlaySoundIfEnabled(0x4F);
        break;
    case 3:
        if (g_BattleCommandQueue->slot[slot].commandFlags[7] == 0) {
            g_BattleCommandQueue->menuState = 0xA;
            break;
        }
        if (g_BattleCommandQueue->repeatPending != 0 && g_BattleLastMenuEvent == 3) {
            if (g_BattleCommandQueue->slot[slot].commandFlags[10] != 0) {
                BattlePlaySoundIfEnabled(0x4F);
            } else {
                g_BattleCommandQueue->menuState = 4;
            }
            g_BattleCommandQueue->repeatPending = 0;
            break;
        }
        g_BattleCommandQueue->repeatPending = 1;
        BattlePlaySoundIfEnabled(0x4F);
        break;
    case 1:
        if (g_BattleCommandQueue->slot[slot].commandFlags[11] == 0) {
            g_BattleCommandQueue->menuState = 2;
            break;
        }
        BattlePlaySoundIfEnabled(0x4F);
        break;
    }
}

void BattleAdvanceSlotMenuStateEventEscape(u8 slot) {
    switch (g_BattleMenuEvent) {
    case 4:
    case 6:
    case 7:
        if (BattleTryEscape(g_BattleCommandQueue->actorIndex) != 0) {
            g_BattleExitState = 0x40;
        }
        g_BattleCommandQueue->eventHandled = 1;
        break;
    case 0:
        if (g_BattleCommandQueue->slot[slot].commandFlags[5] == 0) {
            g_BattleCommandQueue->menuState = 7;
            break;
        }
        if (g_BattleCommandQueue->repeatPending != 0 && g_BattleLastMenuEvent == 0) {
            if (g_BattleCommandQueue->slot[slot].commandFlags[9] != 0) {
                BattlePlaySoundIfEnabled(0x4F);
            } else {
                g_BattleCommandQueue->menuState = 1;
            }
            g_BattleCommandQueue->repeatPending = 0;
            break;
        }
        g_BattleCommandQueue->repeatPending = 1;
        BattlePlaySoundIfEnabled(0x4F);
        break;
    case 1:
        if (g_BattleCommandQueue->slot[slot].commandFlags[11] == 0) {
            g_BattleCommandQueue->menuState = 8;
            break;
        }
        BattlePlaySoundIfEnabled(0x4F);
        break;
    case 3:
        if (g_BattleCommandQueue->slot[slot].commandFlags[7] == 0) {
            g_BattleCommandQueue->menuState = 0xA;
            break;
        }
        if (g_BattleCommandQueue->repeatPending != 0 && g_BattleLastMenuEvent == 3) {
            if (g_BattleCommandQueue->slot[slot].commandFlags[10] != 0) {
                BattlePlaySoundIfEnabled(0x4F);
            } else {
                g_BattleCommandQueue->menuState = 4;
            }
            g_BattleCommandQueue->repeatPending = 0;
            break;
        }
        g_BattleCommandQueue->repeatPending = 1;
        BattlePlaySoundIfEnabled(0x4F);
        break;
    case 2:
        g_BattleCommandQueue->menuState = 3;
        break;
    }
}

void BattleCallInGear(u8 slot) {
    s32 i;

    BattleClaimPartyGearArea(slot);
    BattleResetSlotEffectWords(slot);
    BattleFinishActorAnimationAndReleaseSlot(slot);
    g_BattleSlotStateFlags[slot][0] |= 0x80;
    BattleLeaveSlotArea(slot);
    g_BattleSlotDisplayValue[slot].inUse = 2;
    if (g_BattleActorCharIds[slot] != 7) {
        g_BattleGraphicsWork->digitPanels[slot].status = 2;
    }
    g_BattleSlotRecords[slot].isGear = 1;
    g_BattleCommandQueue->charRedrawFlags[slot] = 1;
    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (g_GameState.partyMembers[i] == g_BattleActorCharIds[slot] && g_FieldPlayerWalkmeshMaterial == 0) {
            g_GameState.gearRide[i] = 1;
        }
    }
}
