#include "common.h"
#include "main/game.h"
#include "psyq/libgpu.h"
#include "battle/command_queue.h"
#include "battle/actor.h"
#include "battle/battle_work.h"
#include "battle/state.h"
#include "battle/combat.h"
#include "battle/menu.h"
#include "battle/scene.h"

void BattleAdvanceSlotMenuStateAttack(u8 slot) {
    switch (g_BattleMenuEvent) {
    case BATTLE_MENU_EVENT_CIRCLE:
    case BATTLE_MENU_EVENT_SQUARE:
    case BATTLE_MENU_EVENT_TRIANGLE:
        if (g_BattleCommandQueue->slots[slot].targetSlot == BATTLE_SLOT_NONE) {
            BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
            break;
        }
        g_BattleSoundEnabled = 0;
        BattleBeginSlotApproach(slot);
        BattleEnsureTargetSlotInCandidateList(slot);
        BattleInitPulseTrianglePrims();
        g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_ATTACK_INPUT;
        break;
    case BATTLE_MENU_EVENT_CURSOR_DOWN:
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_ITEM] == 0) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_ITEM;
            break;
        }
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_LEFT:
        g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_GUARD;
        break;
    case BATTLE_MENU_EVENT_CURSOR_UP:
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_ABILITY] == 0) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_ABILITY;
            break;
        }
        if (g_BattleCommandQueue->repeatPending != 0
            && g_BattleLastMenuEvent == BATTLE_MENU_EVENT_CURSOR_UP) {
            if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_CALL_GEAR] != 0) {
                BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
            } else {
                g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_CALL_GEAR;
            }
            g_BattleCommandQueue->repeatPending = 0;
            break;
        }
        g_BattleCommandQueue->repeatPending = 1;
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_RIGHT:
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_COMBO] == 0) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_COMBO;
            break;
        }
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    }
}

void BattleAdvanceSlotMenuStateItem(u8 slot) {
    switch (g_BattleMenuEvent) {
    case BATTLE_MENU_EVENT_CIRCLE:
    case BATTLE_MENU_EVENT_SQUARE:
    case BATTLE_MENU_EVENT_TRIANGLE:
        if (BattleRunItemMenu(slot) != 0) {
            BattleActivateSelectedCommand(slot);
        } else {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_ITEM;
        }
        break;
    case BATTLE_MENU_EVENT_CURSOR_RIGHT:
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_ATTACK] == 0) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_ATTACK;
            break;
        }
        if (g_BattleCommandQueue->repeatPending != 0 && g_BattleLastMenuEvent == BATTLE_MENU_EVENT_CURSOR_RIGHT) {
            if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_COMBO] != 0) {
                BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
            } else {
                g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_COMBO;
            }
            g_BattleCommandQueue->repeatPending = 0;
            break;
        }
        g_BattleCommandQueue->repeatPending = 1;
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_LEFT:
        g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_GUARD;
        break;
    case BATTLE_MENU_EVENT_CURSOR_UP:
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_ABILITY] == 0) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_ABILITY;
            break;
        }
        if (g_BattleCommandQueue->repeatPending != 0 && g_BattleLastMenuEvent == BATTLE_MENU_EVENT_CURSOR_UP) {
            if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_CALL_GEAR] != 0) {
                BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
            } else {
                g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_CALL_GEAR;
            }
            g_BattleCommandQueue->repeatPending = 0;
            break;
        }
        g_BattleCommandQueue->repeatPending = 1;
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_DOWN:
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_ITEM] == 0) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_SECOND_ITEM;
            break;
        }
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    }
}

void BattleAdvanceSlotMenuStateGuard(u8 slot) {
    switch (g_BattleMenuEvent) {
    case BATTLE_MENU_EVENT_CIRCLE:
    case BATTLE_MENU_EVENT_SQUARE:
    case BATTLE_MENU_EVENT_TRIANGLE:
        BattleSetSlotGuard(slot);
        g_BattleCommandQueue->menuRunning = 0;
        g_BattleCommandQueue->eventHandled = 1;
        break;
    case BATTLE_MENU_EVENT_CURSOR_RIGHT:
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_ATTACK] == 0) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_ATTACK;
            break;
        }
        if (g_BattleCommandQueue->repeatPending != 0 && g_BattleLastMenuEvent == BATTLE_MENU_EVENT_CURSOR_RIGHT) {
            if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_COMBO] != 0) {
                BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
            } else {
                g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_COMBO;
            }
            g_BattleCommandQueue->repeatPending = 0;
            break;
        }
        g_BattleCommandQueue->repeatPending = 1;
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_DOWN:
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_ITEM] == 0) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_ITEM;
            break;
        }
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_UP:
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_ABILITY] == 0) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_ABILITY;
            break;
        }
        if (g_BattleCommandQueue->repeatPending != 0 && g_BattleLastMenuEvent == BATTLE_MENU_EVENT_CURSOR_UP) {
            if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_CALL_GEAR] != 0) {
                BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
            } else {
                g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_CALL_GEAR;
            }
            g_BattleCommandQueue->repeatPending = 0;
            break;
        }
        g_BattleCommandQueue->repeatPending = 1;
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_LEFT:
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_ESCAPE] == 0) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_ESCAPE;
            break;
        }
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    }
}

void BattleAdvanceSlotMenuStateAbility(u8 slot) {
    switch (g_BattleMenuEvent) {
    case BATTLE_MENU_EVENT_CIRCLE:
    case BATTLE_MENU_EVENT_SQUARE:
    case BATTLE_MENU_EVENT_TRIANGLE:
        BattleLoadSlotStringTable(slot);
        if (BattleRunAbilityMenu(slot) != 0) {
            BattleQueueOneActorCommand(slot);
        } else {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_ABILITY;
        }
        break;
    case BATTLE_MENU_EVENT_CURSOR_RIGHT:
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_ATTACK] == 0) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_ATTACK;
            break;
        }
        if (g_BattleCommandQueue->repeatPending != 0 && g_BattleLastMenuEvent == BATTLE_MENU_EVENT_CURSOR_RIGHT) {
            if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_COMBO] != 0) {
                BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
            } else {
                g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_COMBO;
            }
            g_BattleCommandQueue->repeatPending = 0;
            break;
        }
        g_BattleCommandQueue->repeatPending = 1;
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_DOWN:
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_ITEM] == 0) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_ITEM;
            break;
        }
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_LEFT:
        g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_GUARD;
        break;
    case BATTLE_MENU_EVENT_CURSOR_UP:
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_CALL_GEAR] == 0) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_CALL_GEAR;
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
    BattleSetHighlightedSlots(BattleSlotBitMask(g_BattleCommandQueue->targetSlot));
    for (i = 0; i < 4; i++) {
        if (BattleFindTargetSlotInDirection(g_BattleCommandQueue->targetSlot, i) != g_BattleCommandQueue->targetSlot) {
            g_BattlePulseTrianglePrims->enabled[i] = 1;
        } else {
            g_BattlePulseTrianglePrims->enabled[i] = 0;
        }
    }
    if (g_BattleWorkBlock.actionWork.attackLevel != BATTLE_ATTACK_LEVEL_HYPER) {
        BattleOpenAmmoWindow(slot);
    }
}
void BattleAppendCommandRecord(u8 slot) {
    if (g_BattleCommandQueue->commandAppended != 0) {
        return;
    }
    g_BattleCommandQueue->commandAppended = 1;
    BattleSetHighlightedSlots(0);
    g_BattleCommandQueue->slots[slot].targetSlot = g_BattleCommandQueue->targetSlot;
    BattleFreeSlotStringTable();
    BattleFreeEntry3StringTable();
    BattleHidePulseTriangles();
    BattleFocusCameraOnSlots((u16)(BattleSlotBitMask(slot) | BattleSlotBitMask(g_BattleCommandQueue->slots[slot].targetSlot)));
    if (g_BattleWorkBlock.characterIds[slot] != CHARACTER_ID_BILLY) {
        g_BattleStateWork.commands[g_BattleCommandQueue->count].actorSlot = slot;
        g_BattleStateWork.commands[g_BattleCommandQueue->count].command = 0xFD;
        g_BattleStateWork.commands[g_BattleCommandQueue->count].param = 0;
        g_BattleStateWork.commands[g_BattleCommandQueue->count].slotMask =
            BattleSlotBitMask(g_BattleCommandQueue->slots[slot].targetSlot);
        g_BattleCommandQueue->count++;
    }
    BattleCloseAmmoWindow(slot, 0);
}
s32 BattleHandleAttackInput(u8 slot) {
    s32 remain;
    g_BattleSoundEnabled = 0;
    if (g_BattleCommandQueue->commandQueued != 0) {
        return;
    }
    g_BattleCommandQueue->gaugeCost = 0;
    BattleInitTargetSlotFlags(slot);
    switch (g_BattleMenuEvent) {
    case BATTLE_MENU_EVENT_CROSS:
        if (g_BattleCommandQueue->gaugeValue
            != g_BattleCommandQueue->gaugeMax) {
            BattleQueueCommandFE(slot);
            g_BattleCommandQueue->commandQueued = 1;
            break;
        }
        BattleCancelActorAction();
        g_BattleSoundEnabled = 1;
        g_BattleDisplayState->actorSpritePackageCount = 0;
        g_BattleDisplayState->actorSpriteActive = 0;
        g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_ATTACK;
        BattleHidePulseTriangles();
        BattleCloseAmmoWindow(slot, 1);
        break;
    case BATTLE_MENU_EVENT_CIRCLE:
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_CIRCLE_ATTACK] != 0) {
            g_BattleMenuEvent = BATTLE_MENU_EVENT_CROSS;
            BattlePlaySoundWithBaseId(BATTLE_SOUND_MENU_DENIED);
        }
        break;
    case BATTLE_MENU_EVENT_TRIANGLE:
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_TRIANGLE_ATTACK] != 0) {
            g_BattleMenuEvent = BATTLE_MENU_EVENT_CROSS;
            BattlePlaySoundWithBaseId(BATTLE_SOUND_MENU_DENIED);
        }
        break;
    case BATTLE_MENU_EVENT_SQUARE:
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_SQUARE_ATTACK] != 0) {
            g_BattleMenuEvent = BATTLE_MENU_EVENT_CROSS;
            BattlePlaySoundWithBaseId(BATTLE_SOUND_MENU_DENIED);
        }
    }
    if (g_BattleCommandQueue->commandAppended == 0) {
        switch (g_BattleMenuEvent) {
        case BATTLE_MENU_EVENT_CURSOR_RIGHT:
            g_BattleCommandQueue->targetSlot =
                BattleFindTargetSlotInDirection(g_BattleCommandQueue->targetSlot, BATTLE_TARGET_DIRECTION_RIGHT);
            BattleResetCommandRecords(g_BattleCommandQueue->actorIndex,
                                      g_BattleCommandQueue->targetSlot);
            BattlePlaySoundWithBaseId(BATTLE_SOUND_MENU_MOVE);
            break;
        case BATTLE_MENU_EVENT_CURSOR_DOWN:
            g_BattleCommandQueue->targetSlot =
                BattleFindTargetSlotInDirection(g_BattleCommandQueue->targetSlot, BATTLE_TARGET_DIRECTION_DOWN);
            BattleResetCommandRecords(g_BattleCommandQueue->actorIndex,
                                      g_BattleCommandQueue->targetSlot);
            BattlePlaySoundWithBaseId(BATTLE_SOUND_MENU_MOVE);
            break;
        case BATTLE_MENU_EVENT_CURSOR_LEFT:
            g_BattleCommandQueue->targetSlot =
                BattleFindTargetSlotInDirection(g_BattleCommandQueue->targetSlot, BATTLE_TARGET_DIRECTION_LEFT);
            BattleResetCommandRecords(g_BattleCommandQueue->actorIndex,
                                      g_BattleCommandQueue->targetSlot);
            BattlePlaySoundWithBaseId(BATTLE_SOUND_MENU_MOVE);
            break;
        case BATTLE_MENU_EVENT_CURSOR_UP:
            g_BattleCommandQueue->targetSlot =
                BattleFindTargetSlotInDirection(g_BattleCommandQueue->targetSlot, BATTLE_TARGET_DIRECTION_UP);
            BattleResetCommandRecords(g_BattleCommandQueue->actorIndex,
                                      g_BattleCommandQueue->targetSlot);
            BattlePlaySoundWithBaseId(BATTLE_SOUND_MENU_MOVE);
            break;
        }
        BattleBuildPathToSlotArea(slot, g_BattleCommandQueue->targetSlot);
    }
    g_BattleDisplayState->actorSpriteActive = 1;
    switch (g_BattleMenuEvent) {
    case BATTLE_MENU_EVENT_CROSS:
        break;
    case BATTLE_MENU_EVENT_CIRCLE:
        if ((u8)BattleCheckCommandKeyStatusBit(BATTLE_MENU_EVENT_CIRCLE, slot) != 0) {
            remain = g_BattleCommandQueue->gaugeValue - 3;
            if (remain >= 0) {
                g_BattleCommandQueue->endRequested++;
            }
        }
        g_BattleCommandQueue->gaugeCost++;
    case BATTLE_MENU_EVENT_TRIANGLE:
        g_BattleCommandQueue->gaugeCost++;
    case BATTLE_MENU_EVENT_SQUARE:
        g_BattleCommandQueue->gaugeCost++;
        if (g_BattleCommandQueue->gaugeValue
                - g_BattleCommandQueue->gaugeCost >= 0) {
            BattlePlaySoundWithBaseId(BATTLE_SOUND_MENU_DECIDE);
            BattleAppendCommandRecord(slot);
            if (g_BattleDisplayState->primListsPending != 0) {
                g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_ATTACK_INPUT_REDRAW;
                g_BattleCommandQueue->lastMenuState = BATTLE_MENU_STATE_NONE;
                g_BattleCommandQueue->colorShift = 1;
            } else {
                g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_ATTACK_INPUT;
                g_BattleCommandQueue->lastMenuState = BATTLE_MENU_STATE_ATTACK_INPUT;
            }
            g_BattleCommandQueue->gaugeValue =
                g_BattleCommandQueue->gaugeValue
                - g_BattleCommandQueue->gaugeCost;
            BattleDrawGaugeCount();
            BattleDrawAttackChoices(g_BattleMenuEvent, slot);
            g_BattleCommandQueue->chainFinished =
                BattleAdvanceCommandStep(slot, g_BattleCommandQueue->gaugeCost);
            g_BattleTurnState.countdowns[slot] =
                (g_BattleGaugeCountdownTable[g_BattleCommandQueue->gaugeMax - BATTLE_GAUGE_MIN]
                            [g_BattleCommandQueue->gaugeValue] * 100) / 56;
            g_BattleCommandQueue->gaugeSpent = 1;
        } else {
            BattlePlaySoundWithBaseId(BATTLE_SOUND_MENU_DENIED);
        }
        if (g_BattleCommandQueue->gaugeValue == 0) {
            BattleQueueCommandFE(slot);
            g_BattleCommandQueue->commandQueued = 1;
        }
        if (g_BattleCommandQueue->chainFinished != 0) {
            BattleQueueCommandFE(slot);
            g_BattleCommandQueue->commandQueued = 1;
        }
        break;
    }
}
void BattleAdvanceSlotMenuStateCombo(u8 slot) {
    switch (g_BattleMenuEvent) {
    case BATTLE_MENU_EVENT_CIRCLE:
    case BATTLE_MENU_EVENT_SQUARE:
    case BATTLE_MENU_EVENT_TRIANGLE:
        if (g_BattleCommandQueue->slots[slot].targetSlot == BATTLE_SLOT_NONE) {
            BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
            break;
        }
        if (BattleRunQueuedSlotCommands(slot) != 0) {
            g_BattleCommandQueue->commandQueued = 1;
            break;
        }
        g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_COMBO;
        g_BattleCommandQueue->lastMenuState = BATTLE_MENU_STATE_NONE;
        break;
    case BATTLE_MENU_EVENT_CURSOR_DOWN:
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_ITEM] == 0) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_SECOND_ITEM;
            break;
        }
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_LEFT:
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_ESCAPE] == 0) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_ESCAPE;
            break;
        }
        if (g_BattleCommandQueue->repeatPending != 0
            && g_BattleLastMenuEvent == BATTLE_MENU_EVENT_CURSOR_LEFT) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_GUARD;
            g_BattleCommandQueue->repeatPending = 0;
            break;
        }
        g_BattleCommandQueue->repeatPending = 1;
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_UP:
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_CALL_GEAR] == 0) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_CALL_GEAR;
            break;
        }
        if (g_BattleCommandQueue->repeatPending != 0
            && g_BattleLastMenuEvent == BATTLE_MENU_EVENT_CURSOR_UP) {
            if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_ABILITY] != 0) {
                BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
            } else {
                g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_ABILITY;
            }
            g_BattleCommandQueue->repeatPending = 0;
            break;
        }
        g_BattleCommandQueue->repeatPending = 1;
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_RIGHT:
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_ATTACK] == 0) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_ATTACK;
            break;
        }
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    }
}

void BattleAdvanceSlotMenuStateSecondItem(u8 slot) {
    switch (g_BattleMenuEvent) {
    case BATTLE_MENU_EVENT_CIRCLE:
    case BATTLE_MENU_EVENT_SQUARE:
    case BATTLE_MENU_EVENT_TRIANGLE:
        if (BattleRunItemMenu(slot) != 0) {
            BattleActivateSelectedCommand(slot);
        } else {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_SECOND_ITEM;
        }
        break;
    case BATTLE_MENU_EVENT_CURSOR_RIGHT:
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_COMBO] == 0) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_COMBO;
            break;
        }
        if (g_BattleCommandQueue->repeatPending != 0 && g_BattleLastMenuEvent == BATTLE_MENU_EVENT_CURSOR_RIGHT) {
            if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_ATTACK] != 0) {
                BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
            } else {
                g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_ATTACK;
            }
            g_BattleCommandQueue->repeatPending = 0;
            break;
        }
        g_BattleCommandQueue->repeatPending = 1;
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_LEFT:
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_ESCAPE] == 0) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_ESCAPE;
            break;
        }
        if (g_BattleCommandQueue->repeatPending != 0 && g_BattleLastMenuEvent == BATTLE_MENU_EVENT_CURSOR_LEFT) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_GUARD;
            g_BattleCommandQueue->repeatPending = 0;
            break;
        }
        g_BattleCommandQueue->repeatPending = 1;
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_UP:
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_CALL_GEAR] == 0) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_CALL_GEAR;
            break;
        }
        if (g_BattleCommandQueue->repeatPending != 0 && g_BattleLastMenuEvent == BATTLE_MENU_EVENT_CURSOR_UP) {
            if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_ABILITY] != 0) {
                BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
            } else {
                g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_ABILITY;
            }
            g_BattleCommandQueue->repeatPending = 0;
            break;
        }
        g_BattleCommandQueue->repeatPending = 1;
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_DOWN:
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_ITEM] == 0) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_ITEM;
            break;
        }
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    }
}

void BattleAdvanceSlotMenuStateEscape(u8 slot) {
    switch (g_BattleMenuEvent) {
    case BATTLE_MENU_EVENT_CIRCLE:
    case BATTLE_MENU_EVENT_SQUARE:
    case BATTLE_MENU_EVENT_TRIANGLE:
        if (BattleTryEscape(g_BattleCommandQueue->actorIndex) != 0) {
            g_BattleExitState = BATTLE_EXIT_ESCAPED;
        }
        g_BattleCommandQueue->eventHandled = 1;
        break;
    case BATTLE_MENU_EVENT_CURSOR_RIGHT:
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_COMBO] == 0) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_COMBO;
            break;
        }
        if (g_BattleCommandQueue->repeatPending != 0 && g_BattleLastMenuEvent == BATTLE_MENU_EVENT_CURSOR_RIGHT) {
            if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_ATTACK] != 0) {
                BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
            } else {
                g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_ATTACK;
            }
            g_BattleCommandQueue->repeatPending = 0;
            break;
        }
        g_BattleCommandQueue->repeatPending = 1;
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_DOWN:
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_ITEM] == 0) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_SECOND_ITEM;
            break;
        }
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_UP:
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_CALL_GEAR] == 0) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_CALL_GEAR;
            break;
        }
        if (g_BattleCommandQueue->repeatPending != 0 && g_BattleLastMenuEvent == BATTLE_MENU_EVENT_CURSOR_UP) {
            if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_ABILITY] != 0) {
                BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
            } else {
                g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_ABILITY;
            }
            g_BattleCommandQueue->repeatPending = 0;
            break;
        }
        g_BattleCommandQueue->repeatPending = 1;
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_LEFT:
        g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_GUARD;
        break;
    }
}

void BattleCallInGear(u8 slot) {
    s32 i;

    BattleClaimPartyGearArea(slot);
    BattleResetSlotEffectWords(slot);
    BattleReloadActorSlot(slot);
    g_BattleWorkBlock.slots[slot].state.flags |= BATTLE_SLOT_GEAR_STATUS_FLAG;
    BattleLeaveSlotArea(slot);
    g_BattleSlotMenuStatus[slot].inGear = 2;
    if (g_BattleWorkBlock.characterIds[slot] != CHARACTER_ID_CHUCHU) {
        g_BattleGraphicsWork->digitPanels[slot].status = BATTLE_DIGIT_PANEL_FUEL;
    }
    g_BattleStateWork.slots[slot].isGear = 1;
    g_BattleCommandQueue->statRedrawFlags[slot] = 1;
    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (g_GameState.partyMembers[i] == g_BattleWorkBlock.characterIds[slot] && g_FieldGearToggleBlocked == 0) {
            g_GameState.gearRide[i] = 1;
        }
    }
}
