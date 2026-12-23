#include "common.h"
#include "battle/battle_work.h"
#include "battle/state.h"
#include "battle/command_queue.h"
#include "battle/combat.h"
#include "battle/menu.h"
#include "battle/scene.h"

// The two slot groups the target search walks: the party's slots 0-2 and the other
// actors' slots 3-10, entered from whichever group the acting slot is not in.
#define BATTLE_PARTY_SLOT_COUNT 3
// Every slot's bit: the eligibility mask BattleSelectTargetCandidates uses when the target may
// come from both groups, where the other two cases narrow it to one group.
#define BATTLE_SLOT_MASK_ALL 0xFFFF

// The kind BattleClearSlotTotals and BattleClearQueuedCommandAmounts store for a slot
// with no amount; BattleRecordCommandAmounts's switch never matches it.
#define BATTLE_SLOT_TOTAL_KIND_NONE 0xFF
// Slot flags bits that make a slot untargetable: BattlePairTargetable and
// BattleActorTargetableWithOverride call it targetable only while they are clear.
#define BATTLE_SLOT_FLAGS_UNTARGETABLE 0xC001

// The target-selection flags word BattleSelectTargetCandidates is given: where the
// target may come from, and how many slots it may hold.
#define BATTLE_TARGET_FLAGS_OTHER_SLOTS 0x1000 // the other actors' slots only
#define BATTLE_TARGET_FLAGS_BOTH_GROUPS 0x2000 // no group narrowing
#define BATTLE_TARGET_FLAGS_GIVEN_SLOT 0x4000 // the given slot and nothing else
#define BATTLE_TARGET_FLAGS_DEAD_ONLY 0x8000 // one slot out of the eligible ones
// Where BattleFindTargetSlotInDirection starts its search: no candidate has been accepted yet, so
// the first one to pass the direction test wins it.
#define BATTLE_TARGET_DISTANCE_NONE 0xFFFFFF

extern u8 g_BattleTargetCandidates[];
extern u8 g_BattleTargetCandidateCount;

void BattleAdvanceSlotMenuStateCallGear(u8 actorSlot) {
    u8 slot;

    slot = actorSlot;
    switch (g_BattleMenuEvent) {
    case BATTLE_MENU_EVENT_CIRCLE:
    case BATTLE_MENU_EVENT_SQUARE:
    case BATTLE_MENU_EVENT_TRIANGLE:
        BattleCallInGear(slot);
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
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_ABILITY] == 0) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_ABILITY;
            break;
        }
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    }
}
void BattleAdvanceSlotMenuStateGearAttack(u8 actorSlot) {
    u8 slot;

    slot = actorSlot;
    switch (g_BattleMenuEvent) {
    case BATTLE_MENU_EVENT_CIRCLE:
    case BATTLE_MENU_EVENT_SQUARE:
    case BATTLE_MENU_EVENT_TRIANGLE:
        if (g_BattleCommandQueue->slots[slot].targetSlot == BATTLE_SLOT_NONE) {
            BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
            break;
        }
        BattleBeginSlotApproach(slot);
        BattleEnsureTargetSlotInCandidateList(slot);
        g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_GEAR_ATTACK_INPUT;
        BattleInitPulseTrianglePrims();
        g_BattleSoundEnabled = 0;
        break;
    case BATTLE_MENU_EVENT_CURSOR_DOWN:
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_GEAR_ITEM] == 0) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_GEAR_ITEM;
            break;
        }
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_LEFT:
        g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_CHARGE;
        break;
    case BATTLE_MENU_EVENT_CURSOR_UP:
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_GEAR_ABILITY] == 0) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_GEAR_ABILITY;
            break;
        }
        if (g_BattleCommandQueue->repeatPending != 0 && g_BattleLastMenuEvent == BATTLE_MENU_EVENT_CURSOR_UP) {
            if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_GEAR_COMMAND] != 0) {
                BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
            } else {
                g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_GEAR_COMMAND;
            }
            g_BattleCommandQueue->repeatPending = 0;
            break;
        }
        g_BattleCommandQueue->repeatPending = 1;
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_RIGHT:
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_GEAR_BOOSTER] == 0) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_GEAR_BOOSTER;
            break;
        }
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    }
}
void BattleAdvanceSlotMenuStateGearItem(u8 actorSlot) {
    u8 slot;

    slot = actorSlot;
    switch (g_BattleMenuEvent) {
    case BATTLE_MENU_EVENT_CIRCLE:
    case BATTLE_MENU_EVENT_SQUARE:
    case BATTLE_MENU_EVENT_TRIANGLE:
        if (BattleRunItemMenu(slot) != 0) {
            BattleActivateSelectedCommand(slot);
        } else {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_GEAR_ITEM;
        }
        break;
    case BATTLE_MENU_EVENT_CURSOR_RIGHT:
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_ATTACK] == 0) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_GEAR_ATTACK;
            break;
        }
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_LEFT:
        g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_CHARGE;
        break;
    case BATTLE_MENU_EVENT_CURSOR_UP:
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_GEAR_ABILITY] == 0) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_GEAR_ABILITY;
            break;
        }
        if (g_BattleCommandQueue->repeatPending != 0 && g_BattleLastMenuEvent == BATTLE_MENU_EVENT_CURSOR_UP) {
            if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_GEAR_COMMAND] != 0) {
                BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
            } else {
                g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_GEAR_COMMAND;
            }
            g_BattleCommandQueue->repeatPending = 0;
            break;
        }
        g_BattleCommandQueue->repeatPending = 1;
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_DOWN:
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_GEAR_ITEM] == 0) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_GEAR_SECOND_ITEM;
            break;
        }
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    }
}
void BattleAdvanceSlotMenuStateCharge(u8 actorSlot) {
    u8 slot;

    slot = actorSlot;
    switch (g_BattleMenuEvent) {
    case BATTLE_MENU_EVENT_CIRCLE:
    case BATTLE_MENU_EVENT_SQUARE:
    case BATTLE_MENU_EVENT_TRIANGLE:
        BattleSetSlotGuard(slot);
        g_BattleWorkBlock.slots[slot].state.fuel = g_BattleWorkBlock.slots[slot].state.fuel + g_BattleWorkBlock.actionWork.chargeAmount;
        if (g_BattleWorkBlock.slots[slot].state.fuel > g_BattleWorkBlock.slots[slot].state.maxFuel) {
            g_BattleWorkBlock.slots[slot].state.fuel = g_BattleWorkBlock.slots[slot].state.maxFuel;
        }
        g_BattleCommandQueue->statRedrawFlags[slot] = 1;
        g_BattleCommandQueue->menuRunning = 0;
        g_BattleCommandQueue->eventHandled = 1;
        break;
    case BATTLE_MENU_EVENT_CURSOR_RIGHT:
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_ATTACK] == 0) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_GEAR_ATTACK;
            break;
        }
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_DOWN:
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_GEAR_ITEM] == 0) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_GEAR_ITEM;
            break;
        }
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_UP:
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_GEAR_ABILITY] == 0) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_GEAR_ABILITY;
            break;
        }
        if (g_BattleCommandQueue->repeatPending != 0 && g_BattleLastMenuEvent == BATTLE_MENU_EVENT_CURSOR_UP) {
            if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_GEAR_COMMAND] != 0) {
                BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
            } else {
                g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_GEAR_COMMAND;
            }
            g_BattleCommandQueue->repeatPending = 0;
            break;
        }
        g_BattleCommandQueue->repeatPending = 1;
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_LEFT:
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_ESCAPE] == 0) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_GEAR_ESCAPE;
            break;
        }
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    }
}
void BattleAdvanceSlotMenuStateGearAbility(u8 actorSlot) {
    u8 slot;

    slot = actorSlot;
    switch (g_BattleMenuEvent) {
    case BATTLE_MENU_EVENT_CIRCLE:
    case BATTLE_MENU_EVENT_SQUARE:
    case BATTLE_MENU_EVENT_TRIANGLE:
        BattleLoadSlotStringTable(slot);
        if (BattleRunAbilityMenu(slot) != 0) {
            BattleQueueOneActorCommand(slot);
        } else {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_GEAR_ABILITY;
        }
        break;
    case BATTLE_MENU_EVENT_CURSOR_RIGHT:
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_ATTACK] == 0) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_GEAR_ATTACK;
            break;
        }
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_DOWN:
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_GEAR_ITEM] == 0) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_GEAR_ITEM;
            break;
        }
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_LEFT:
        g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_CHARGE;
        break;
    case BATTLE_MENU_EVENT_CURSOR_UP:
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_GEAR_COMMAND] == 0) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_GEAR_COMMAND;
            break;
        }
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    }
}

void BattleAdvanceSlotMenuStateGearBooster(u8 actorSlot) {
    u8 slot;

    slot = actorSlot;
    switch (g_BattleMenuEvent) {
    case BATTLE_MENU_EVENT_CIRCLE:
    case BATTLE_MENU_EVENT_SQUARE:
    case BATTLE_MENU_EVENT_TRIANGLE:
        if ((g_BattleWorkBlock.slots[slot].state.activeEffectFlags2 & 0x8000) != 0) {
            g_BattleWorkBlock.slots[slot].state.activeEffectFlags2 &= 0x7FFF;
            g_BattleWorkBlock.slots[slot].activeEffectFlags3 &= 0x7FFF;
        } else {
            g_BattleWorkBlock.slots[slot].state.activeEffectFlags1 &= 0xFFDF;
            g_BattleWorkBlock.slots[slot].activeEffectFlags1 &= 0xEFFF;
            g_BattleWorkBlock.slots[slot].state.activeEffectFlags2 |= 0x8000;
            g_BattleWorkBlock.slots[slot].activeEffectFlags3 |= 0x8000;
        }
        g_BattleCommandQueue->eventHandled = 1;
        break;
    case BATTLE_MENU_EVENT_CURSOR_DOWN:
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_GEAR_ITEM] == 0) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_GEAR_SECOND_ITEM;
            break;
        }
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_LEFT:
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_ESCAPE] == 0) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_GEAR_ESCAPE;
            break;
        }
        if (g_BattleCommandQueue->repeatPending != 0 && g_BattleLastMenuEvent == BATTLE_MENU_EVENT_CURSOR_LEFT) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_CHARGE;
            g_BattleCommandQueue->repeatPending = 0;
            break;
        }
        g_BattleCommandQueue->repeatPending = 1;
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_UP:
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_GEAR_COMMAND] == 0) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_GEAR_COMMAND;
            break;
        }
        if (g_BattleCommandQueue->repeatPending != 0 && g_BattleLastMenuEvent == BATTLE_MENU_EVENT_CURSOR_UP) {
            if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_GEAR_ABILITY] != 0) {
                BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
            } else {
                g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_GEAR_ABILITY;
            }
            g_BattleCommandQueue->repeatPending = 0;
            break;
        }
        g_BattleCommandQueue->repeatPending = 1;
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_RIGHT:
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_ATTACK] == 0) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_GEAR_ATTACK;
            break;
        }
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    }
}
void BattleAdvanceSlotMenuStateGearSecondItem(u8 actorSlot) {
    u8 slot;

    slot = actorSlot;
    switch (g_BattleMenuEvent) {
    case BATTLE_MENU_EVENT_CIRCLE:
    case BATTLE_MENU_EVENT_SQUARE:
    case BATTLE_MENU_EVENT_TRIANGLE:
        if (BattleRunItemMenu(slot) != 0) {
            BattleActivateSelectedCommand(slot);
        } else {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_GEAR_SECOND_ITEM;
        }
        break;
    case BATTLE_MENU_EVENT_CURSOR_RIGHT:
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_GEAR_BOOSTER] == 0) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_GEAR_BOOSTER;
            break;
        }
        if (g_BattleCommandQueue->repeatPending != 0 && g_BattleLastMenuEvent == BATTLE_MENU_EVENT_CURSOR_RIGHT) {
            if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_ATTACK] != 0) {
                BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
            } else {
                g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_GEAR_ATTACK;
            }
            g_BattleCommandQueue->repeatPending = 0;
            break;
        }
        g_BattleCommandQueue->repeatPending = 1;
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_LEFT:
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_ESCAPE] == 0) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_GEAR_ESCAPE;
            break;
        }
        if (g_BattleCommandQueue->repeatPending != 0 && g_BattleLastMenuEvent == BATTLE_MENU_EVENT_CURSOR_LEFT) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_CHARGE;
            g_BattleCommandQueue->repeatPending = 0;
            break;
        }
        g_BattleCommandQueue->repeatPending = 1;
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_UP:
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_GEAR_COMMAND] == 0) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_GEAR_COMMAND;
            break;
        }
        if (g_BattleCommandQueue->repeatPending != 0 && g_BattleLastMenuEvent == BATTLE_MENU_EVENT_CURSOR_UP) {
            if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_GEAR_ABILITY] != 0) {
                BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
            } else {
                g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_GEAR_ABILITY;
            }
            g_BattleCommandQueue->repeatPending = 0;
            break;
        }
        g_BattleCommandQueue->repeatPending = 1;
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_DOWN:
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_GEAR_ITEM] == 0) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_GEAR_ITEM;
            break;
        }
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    }
}
extern s32 BattleTryEscape(u8 slot);
void BattleAdvanceSlotMenuStateGearEscape(u8 actorSlot) {
    u8 slot;

    slot = actorSlot;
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
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_GEAR_BOOSTER] == 0) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_GEAR_BOOSTER;
            break;
        }
        if (g_BattleCommandQueue->repeatPending != 0 && g_BattleLastMenuEvent == BATTLE_MENU_EVENT_CURSOR_RIGHT) {
            if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_ATTACK] != 0) {
                BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
            } else {
                g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_GEAR_ATTACK;
            }
            g_BattleCommandQueue->repeatPending = 0;
            break;
        }
        g_BattleCommandQueue->repeatPending = 1;
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_DOWN:
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_GEAR_ITEM] == 0) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_GEAR_SECOND_ITEM;
            break;
        }
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_UP:
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_GEAR_COMMAND] == 0) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_GEAR_COMMAND;
            break;
        }
        if (g_BattleCommandQueue->repeatPending != 0 && g_BattleLastMenuEvent == BATTLE_MENU_EVENT_CURSOR_UP) {
            if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_GEAR_ABILITY] != 0) {
                BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
            } else {
                g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_GEAR_ABILITY;
            }
            g_BattleCommandQueue->repeatPending = 0;
            break;
        }
        g_BattleCommandQueue->repeatPending = 1;
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_LEFT:
        g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_CHARGE;
        break;
    }
}
extern void BattleLoadEntry3StringTable(u8 slot);
void BattleAdvanceSlotMenuStateGearCommand(u8 actorSlot) {
    u8 slot;

    slot = actorSlot;
    switch (g_BattleMenuEvent) {
    case BATTLE_MENU_EVENT_CIRCLE:
    case BATTLE_MENU_EVENT_SQUARE:
    case BATTLE_MENU_EVENT_TRIANGLE:
        BattleLoadEntry3StringTable(slot);
        if (BattleRunSlotCommandMenu(slot) != 0) {
            BattleQueueOneActorCommand(slot);
        } else {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_GEAR_COMMAND;
        }
        break;
    case BATTLE_MENU_EVENT_CURSOR_RIGHT:
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_GEAR_BOOSTER] == 0) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_GEAR_BOOSTER;
            break;
        }
        if (g_BattleCommandQueue->repeatPending != 0 && g_BattleLastMenuEvent == BATTLE_MENU_EVENT_CURSOR_RIGHT) {
            if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_ATTACK] != 0) {
                BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
            } else {
                g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_GEAR_ATTACK;
            }
            g_BattleCommandQueue->repeatPending = 0;
            break;
        }
        g_BattleCommandQueue->repeatPending = 1;
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_DOWN:
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_GEAR_ITEM] == 0) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_GEAR_SECOND_ITEM;
            break;
        }
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_LEFT:
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_ESCAPE] == 0) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_GEAR_ESCAPE;
            break;
        }
        if (g_BattleCommandQueue->repeatPending != 0 && g_BattleLastMenuEvent == BATTLE_MENU_EVENT_CURSOR_LEFT) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_CHARGE;
            g_BattleCommandQueue->repeatPending = 0;
            break;
        }
        g_BattleCommandQueue->repeatPending = 1;
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_UP:
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_GEAR_ABILITY] == 0) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_GEAR_ABILITY;
            break;
        }
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    }
}
u32 BattleHandleGearAttackInput(u8 actorSlot) {
    u8 ok;
    u8 first;
    s32 button;
    s32 row;
    u16 fuel;

    ok = button = 0;
    fuel = g_BattleWorkBlock.slots[actorSlot].state.fuel;
    g_BattleSoundEnabled = 0;
    if (g_BattleCommandQueue->commandQueued != 0) {
        return;
    }
    BattleInitTargetSlotFlags(actorSlot);
    switch (g_BattleMenuEvent) {
    case BATTLE_MENU_EVENT_CROSS:
        first = 1;
        if (g_BattleCommandQueue->attackCount != 0 && g_BattleWorkBlock.actionWork.attackLevel != BATTLE_ATTACK_LEVEL_HYPER) {
            BattleQueueCommandFE(actorSlot);
            g_BattleCommandQueue->commandQueued = 1;
            first = 0;
        }
        if (first != 0) {
            g_BattleDisplayState->spriteWorkListsPending = 0;
            BattleCancelActorAction();
            g_BattleSoundEnabled = 1;
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_GEAR_ATTACK;
            BattleHidePulseTriangles();
            if (g_BattleWorkBlock.actionWork.attackLevel != BATTLE_ATTACK_LEVEL_HYPER) {
                BattleCloseAmmoWindow(actorSlot, 1);
            } else {
                g_BattleCommandQueue->attackCount = 0;
                g_BattleCommandQueue->commandKeyLength = 0;
            }
        }
        break;
    case BATTLE_MENU_EVENT_CIRCLE:
        if (g_BattleCommandQueue->slots[actorSlot].commandDisabled[BATTLE_COMMAND_INDEX_CIRCLE_ATTACK] != 0) {
            g_BattleMenuEvent = BATTLE_MENU_EVENT_CROSS;
            BattlePlaySoundWithBaseId(BATTLE_SOUND_MENU_DENIED);
        }
        break;
    case BATTLE_MENU_EVENT_TRIANGLE:
        if (g_BattleCommandQueue->slots[actorSlot].commandDisabled[BATTLE_COMMAND_INDEX_TRIANGLE_ATTACK] != 0) {
            g_BattleMenuEvent = BATTLE_MENU_EVENT_CROSS;
            BattlePlaySoundWithBaseId(BATTLE_SOUND_MENU_DENIED);
        }
        break;
    case BATTLE_MENU_EVENT_SQUARE:
        if (g_BattleCommandQueue->slots[actorSlot].commandDisabled[BATTLE_COMMAND_INDEX_SQUARE_ATTACK] != 0) {
            g_BattleMenuEvent = BATTLE_MENU_EVENT_CROSS;
            BattlePlaySoundWithBaseId(BATTLE_SOUND_MENU_DENIED);
        }
        break;
    }
    if (g_BattleCommandQueue->commandAppended == 0) {
        switch (g_BattleMenuEvent) {
        case BATTLE_MENU_EVENT_CURSOR_RIGHT:
            g_BattleCommandQueue->targetSlot = BattleFindTargetSlotInDirection(g_BattleCommandQueue->targetSlot, BATTLE_TARGET_DIRECTION_RIGHT);
            BattlePlaySoundWithBaseId(BATTLE_SOUND_MENU_MOVE);
            break;
        case BATTLE_MENU_EVENT_CURSOR_DOWN:
            g_BattleCommandQueue->targetSlot = BattleFindTargetSlotInDirection(g_BattleCommandQueue->targetSlot, BATTLE_TARGET_DIRECTION_DOWN);
            BattlePlaySoundWithBaseId(BATTLE_SOUND_MENU_MOVE);
            break;
        case BATTLE_MENU_EVENT_CURSOR_LEFT:
            g_BattleCommandQueue->targetSlot = BattleFindTargetSlotInDirection(g_BattleCommandQueue->targetSlot, BATTLE_TARGET_DIRECTION_LEFT);
            BattlePlaySoundWithBaseId(BATTLE_SOUND_MENU_MOVE);
            break;
        case BATTLE_MENU_EVENT_CURSOR_UP:
            g_BattleCommandQueue->targetSlot = BattleFindTargetSlotInDirection(g_BattleCommandQueue->targetSlot, BATTLE_TARGET_DIRECTION_UP);
            BattlePlaySoundWithBaseId(BATTLE_SOUND_MENU_MOVE);
            break;
        }
    }
    g_BattleDisplayState->statRedrawPending[actorSlot] = 1;
    if (g_BattleCommandQueue->attackCount != 0) {
        if (g_BattleWorkBlock.actionWork.attackLevel != BATTLE_ATTACK_LEVEL_HYPER
            && (g_BattleWorkBlock.actionWork.attackLevel == 0 || g_BattleWorkBlock.actionWork.attackLevel - 1 < g_BattleCommandQueue->commandKey[0])) {
            BattleQueueCommandFE(actorSlot);
            g_BattleCommandQueue->commandQueued = 1;
            return;
        }
        if (BattleMaskHasSlotBit(g_BattleDeadSlotMask,
                                 g_BattleCommandQueue->slots[actorSlot].targetSlot) != 0) {
            BattleQueueCommandFE(actorSlot);
            g_BattleCommandQueue->commandQueued = 1;
            return;
        }
    }
    switch (g_BattleMenuEvent) {
    default:
        if (g_BattleWorkBlock.actionWork.attackLevel == BATTLE_ATTACK_LEVEL_HYPER && g_BattleCommandQueue->attackCount == 0) {
            g_BattleCommandQueue->attackCount = g_BattleCommandQueue->attackCount + 1;
            BattleDrawGearAttackChoices(0xFF, actorSlot);
        }
        break;
    case BATTLE_MENU_EVENT_CIRCLE:
        button++;
    case BATTLE_MENU_EVENT_TRIANGLE:
        button++;
    case BATTLE_MENU_EVENT_SQUARE:
        button++;
        if (g_BattleWorkBlock.actionWork.attackLevel == BATTLE_ATTACK_LEVEL_HYPER && g_BattleCommandQueue->attackCount == 0) {
            g_BattleCommandQueue->attackCount = g_BattleCommandQueue->attackCount + 1;
            BattleDrawGearAttackChoices(0xFF, actorSlot);
            break;
        }
        if (BattleCheckActorCommandAvailable(button - 1, actorSlot) == 0) {
            break;
        }
        // The costs are rows of three: a first command's, one row per command already chosen, and
        // the row of hyper mode (attack level 4).
        if (g_BattleCommandQueue->commandKeyLength == 0) {
            if (fuel - g_BattleWorkBlock.actionWork.rowCosts[button - 1] >= 0) {
                ok = 1;
            }
        } else if (g_BattleWorkBlock.actionWork.attackLevel == BATTLE_ATTACK_LEVEL_HYPER) {
            row = button + 12;
            if (fuel - g_BattleWorkBlock.actionWork.rowCosts[row - 1] >= 0) {
                ok = 1;
            }
        } else {
            row = g_BattleCommandQueue->commandKey[0] * 3;
            if (fuel - g_BattleWorkBlock.actionWork.rowCosts[row + button + 2] >= 0) {
                ok = 1;
            }
        }
        if (ok != 0) {
            BattlePlaySoundWithBaseId(BATTLE_SOUND_MENU_DECIDE);
            g_BattleTaskListBusy = 1;
            BattleAppendCommandRecord(actorSlot);
            if (g_BattleCommandQueue->commandKeyLength != 0) {
                g_BattleCommandQueue->endRequested = g_BattleCommandQueue->endRequested + 1;
            }
            if (g_BattleDisplayState->primListsPending != 0) {
                g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_GEAR_ATTACK_INPUT_REDRAW;
                g_BattleCommandQueue->lastMenuState = BATTLE_SLOT_NONE;
                g_BattleCommandQueue->colorShift = 1;
            } else {
                g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_GEAR_ATTACK_INPUT;
                g_BattleCommandQueue->lastMenuState = BATTLE_MENU_STATE_GEAR_ATTACK_INPUT;
            }
            g_BattleCommandQueue->endRequested =
                BattleDrawGearAttackChoices(button - 1, actorSlot) == 0;
            BattleAdvanceCommandStep(actorSlot, button);
            g_BattleWorkBlock.slots[actorSlot].state.fuel =
                g_BattleWorkBlock.slots[actorSlot].state.fuel - g_BattleWorkBlock.actionWork.rowCosts[g_BattleCommandQueue->actionRowPlus1 - 1];
            BattleBuildGearFuelDigits(actorSlot);
            g_BattleCommandQueue->attackCount = g_BattleCommandQueue->attackCount + 1;
        } else {
            g_BattleSoundEnabled = 1;
            BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
            g_BattleSoundEnabled = 0;
        }
        if (g_BattleCommandQueue->endRequested != 0) {
            BattleQueueCommandFE(actorSlot);
            g_BattleCommandQueue->commandQueued = 1;
        }
        break;
    case BATTLE_MENU_EVENT_CROSS:
        break;
    }
}

u8 BattlePairTargetable(u8 actorSlot, u8 targetSlot) {
    u8 targetable;

    targetable = 0;
    if (g_BattleTurnState.slotEnabled[targetSlot] != 0) {
        if (g_BattleStateWork.slots[targetSlot].flags == 0) {
            if (g_BattleSlotMenuStatus[targetSlot].inGear == 0) {
                if (g_BattleSlotLayout->paths[g_BattleStateWork.slots[actorSlot].area].steps[g_BattleStateWork.slots[targetSlot].area][0] == 0) {
                    targetable = (g_BattleWorkBlock.slots[targetSlot].activeEffectFlags1 & BATTLE_SLOT_FLAGS_UNTARGETABLE) == 0;
                }
            } else if ((g_BattleWorkBlock.slots[targetSlot].state.activeEffectFlags1 & BATTLE_SLOT_FLAGS_UNTARGETABLE) == 0) {
                targetable = 1;
            }
        }
    }
    return targetable;
}
u8 BattleActorTargetableWithOverride(u8 targetSlot, u8 ignoreFlags) {
    u8 targetable;

    targetable = 0;
    if (g_BattleTurnState.slotEnabled[targetSlot] != 0) {
        if (g_BattleStateWork.slots[targetSlot].flags == 0) {
            if (g_BattleSlotMenuStatus[targetSlot].inGear == 0) {
                if (ignoreFlags == 0) {
                    targetable = (g_BattleWorkBlock.slots[targetSlot].activeEffectFlags1 & BATTLE_SLOT_FLAGS_UNTARGETABLE) == 0;
                } else {
                    targetable = 1;
                }
            } else {
                if (ignoreFlags == 0) {
                    if ((g_BattleWorkBlock.slots[targetSlot].state.activeEffectFlags1 & BATTLE_SLOT_FLAGS_UNTARGETABLE) == 0) {
                        targetable = 1;
                    }
                } else {
                    targetable = 1;
                }
            }
        }
    }
    return targetable;
}
u8 BattleBuildTargetCandidateListByArea(u8 actorSlot) {
    s32 i;
    s32 n;
    s32 count;
    u8 tmp;
    u8 list[BATTLE_SLOT_COUNT];
    u8 sameArea[BATTLE_SLOT_COUNT];
    u8 *p;

    g_BattleTargetCandidateCount = 0;
    for (i = 0; i < BATTLE_SLOT_COUNT; i++) {
        list[i] = BATTLE_SLOT_NONE;
        g_BattleTargetCandidates[i] = BATTLE_SLOT_NONE;
        sameArea[i] = 0;
    }
    if (actorSlot < BATTLE_PARTY_SLOT_COUNT) {
        i = BATTLE_PARTY_SLOT_COUNT;
        count = 0;
        p = list;
        for (; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
            if (BattlePairTargetable(actorSlot, i) != 0) {
                *p = i;
                p++;
                count++;
                g_BattleTargetCandidateCount++;
            }
        }
    } else {
        i = 0;
        count = 0;
        p = list;
        for (; i < BATTLE_PARTY_SLOT_COUNT; i++) {
            if (BattlePairTargetable(actorSlot, i) != 0) {
                *p = i;
                p++;
                count++;
                g_BattleTargetCandidateCount++;
            }
        }
    }
    n = 0;
    for (i = 0; i < count; i++) {
        if (g_BattleStateWork.slots[actorSlot].area == g_BattleStateWork.slots[list[i]].area) {
            g_BattleTargetCandidates[n] = list[i];
            list[i] = BATTLE_SLOT_NONE;
            sameArea[n] = 1;
            n++;
        }
    }
    for (i = 0; i < count; i++) {
        if (list[i] != BATTLE_SLOT_NONE) {
            g_BattleTargetCandidates[n] = list[i];
            n++;
        }
    }
    if (sameArea[0] != 0) {
        for (i = 1; i < count; i++) {
            if (sameArea[i] != 0
                && g_BattleWorkBlock.slots[g_BattleTargetCandidates[0]].hp > g_BattleWorkBlock.slots[g_BattleTargetCandidates[i]].hp) {
                tmp = g_BattleTargetCandidates[0];
                g_BattleTargetCandidates[0] = g_BattleTargetCandidates[i];
                g_BattleTargetCandidates[i] = tmp;
            }
        }
    } else {
        for (i = 1; i < count; i++) {
            if (g_BattleWorkBlock.slots[g_BattleTargetCandidates[0]].hp > g_BattleWorkBlock.slots[g_BattleTargetCandidates[i]].hp) {
                tmp = g_BattleTargetCandidates[0];
                g_BattleTargetCandidates[0] = g_BattleTargetCandidates[i];
                g_BattleTargetCandidates[i] = tmp;
            }
        }
    }
    return g_BattleTargetCandidates[0];
}

u8 BattleBuildTargetCandidateListByGroup(u8 group, u8 ignoreFlags, u8 partyFirst) {
    s32 i;
    s32 j;
    s32 n;
    s32 count1;
    u8 start1;
    s32 count2 = 0;
    u8 start2;
    u8 *p;
    u8 fill;

    fill = BATTLE_SLOT_NONE;
    i = BATTLE_SLOT_COUNT - 1;
    p = g_BattleTargetCandidates + 0xB;
    for (; i >= 0; i--) {
        *p-- = fill;
    }
    switch (group) {
    case 0:
        start1 = BATTLE_PARTY_SLOT_COUNT;
        count1 = BATTLE_OTHER_SLOT_COUNT;
        break;
    case 1:
        start1 = 0;
        count1 = BATTLE_PARTY_SLOT_COUNT;
        break;
    case 2:
        if (partyFirst == 0) {
            start1 = BATTLE_PARTY_SLOT_COUNT;
            count1 = BATTLE_OTHER_SLOT_COUNT;
            start2 = 0;
            count2 = BATTLE_PARTY_SLOT_COUNT;
        } else {
            start1 = 0;
            count1 = BATTLE_PARTY_SLOT_COUNT;
            start2 = BATTLE_PARTY_SLOT_COUNT;
            count2 = BATTLE_OTHER_SLOT_COUNT;
        }
        break;
    }
    n = 0;
    g_BattleTargetCandidateCount = 0;
    g_BattleTargetSlotMask = 0;
    for (i = start1; --count1 >= 0; i++) {
        j = i;
        if (BattleActorTargetableWithOverride(j, ignoreFlags) != 0) {
            g_BattleTargetCandidates[n] = j;
            g_BattleTargetSlotMask |= BattleSlotBitMask(j);
            n++;
            g_BattleTargetCandidateCount++;
        }
    }
    for (i = start2; --count2 >= 0; i++) {
        j = i;
        if (BattleActorTargetableWithOverride(j, ignoreFlags) != 0) {
            g_BattleTargetCandidates[n] = j;
            g_BattleTargetSlotMask |= BattleSlotBitMask(j);
            n++;
            g_BattleTargetCandidateCount++;
        }
    }
    return g_BattleTargetCandidates[0];
}
u8 BattleBuildOtherSlotTargetList(u8 actorSlot) {
    s32 i;
    s32 j;
    s32 n;
    s32 remaining;
    u8 *p;
    u8 fill;

    remaining = BATTLE_OTHER_SLOT_COUNT;
    fill = BATTLE_SLOT_NONE;
    i = BATTLE_SLOT_COUNT - 1;
    p = g_BattleTargetCandidates + 0xB;
    for (; i >= 0; i--) {
        *p-- = fill;
    }
    n = 0;
    g_BattleTargetCandidateCount = 0;
    g_BattleTargetSlotMask = 0;
    for (i = BATTLE_PARTY_SLOT_COUNT; --remaining >= 0; i++) {
        j = i;
        if (BattlePairTargetable(actorSlot, j) != 0) {
            g_BattleTargetCandidates[n] = j;
            g_BattleTargetSlotMask |= BattleSlotBitMask(j);
            n++;
            g_BattleTargetCandidateCount++;
        }
    }
    return g_BattleTargetCandidates[0];
}

// The exit test's giv compare prints `%hi/%lo(g_BattleTargetCandidates) + 11` where
// splat's asm names the same address (0x800C3E9B) D_800C3E9B, so the linked bytes are
// identical and only objdiff's relocation spelling differs.
u8 BattleFindTargetSlotInDirection(u8 fromSlot, u8 direction) {
    u8 nearest;
    u16 targetCoord;
    u16 fromCoord;
    s32 i;
    s32 angle;
    s32 inDirection;
    s32 dx;
    s32 dy;
    s32 distance;
    s32 bestDistance;

    bestDistance = BATTLE_TARGET_DISTANCE_NONE;
    nearest = fromSlot;
    i = 0;
    do {
        if (g_BattleTargetCandidates[i] != BATTLE_SLOT_NONE && g_BattleTargetCandidates[i] != fromSlot) {
            inDirection = 0;
            angle = ratan2(g_BattleStateWork.slots[g_BattleTargetCandidates[i]].z - g_BattleStateWork.slots[fromSlot].z,
                           g_BattleStateWork.slots[g_BattleTargetCandidates[i]].x - g_BattleStateWork.slots[fromSlot].x);
            switch (direction) {
            case BATTLE_TARGET_DIRECTION_RIGHT:
                if ((u16)(angle + 0x200) < 0x400) {
                    inDirection = 1;
                }
                break;
            case BATTLE_TARGET_DIRECTION_DOWN:
                if ((u16)(angle + 0x600) < 0x400) {
                    inDirection = 1;
                }
                break;
            case BATTLE_TARGET_DIRECTION_LEFT:
                if ((u16)(angle + 0x800) < 0x200) {
                    inDirection = 1;
                }
                if ((u16)(angle - 0x600) < 0x201) {
                    inDirection = 1;
                }
                break;
            case BATTLE_TARGET_DIRECTION_UP:
                if ((u16)(angle - 0x200) < 0x400) {
                    inDirection = 1;
                }
                break;
            }
            if (inDirection != 0) {
                targetCoord = g_BattleStateWork.slots[g_BattleTargetCandidates[i]].z;
                fromCoord = g_BattleStateWork.slots[fromSlot].z;
                dy = targetCoord - fromCoord;
                distance = dy < 0 ? (fromCoord - targetCoord) * (fromCoord - targetCoord) : dy * dy;
                targetCoord = g_BattleStateWork.slots[g_BattleTargetCandidates[i]].x;
                fromCoord = g_BattleStateWork.slots[fromSlot].x;
                dx = targetCoord - fromCoord;
                distance += dx < 0 ? (fromCoord - targetCoord) * (fromCoord - targetCoord) : dx * dx;
                if (distance < bestDistance) {
                    bestDistance = distance;
                    nearest = g_BattleTargetCandidates[i];
                }
            }
        }
    } while (++i < BATTLE_ACTOR_SLOT_COUNT);
    return nearest;
}

void BattleEnsureTargetSlotInCandidateList(u8 actorSlot) {
    s32 found;
    s32 i;

    g_BattleCommandQueue->targetSlot = g_BattleCommandQueue->slots[actorSlot].targetSlot;
    found = 0;
    BattleBuildTargetCandidateListByArea(actorSlot);
    for (i = 0; i < g_BattleTargetCandidateCount; i++) {
        if (g_BattleTargetCandidates[i] == g_BattleCommandQueue->slots[actorSlot].targetSlot) {
            found++;
            break;
        }
    }
    if (found == 0) {
        g_BattleCommandQueue->targetSlot = g_BattleTargetCandidates[0];
    }
}
s32 BattleSelectTargetSlotLoop(u8 actorSlot) {
    u8 targetSlot;
    u8 markedSlot;
    u8 state;

    targetSlot = g_BattleCommandQueue->targetSlot;
    state = 2;
    g_BattleMenuEvent = BATTLE_MENU_EVENT_IDLE;
    while (1) {
        while (g_BattleMenuEvent == BATTLE_MENU_EVENT_IDLE) {
            markedSlot = targetSlot;
            BattleFocusCameraOnSlots(BattleSlotBitMask(actorSlot) | BattleSlotBitMask(markedSlot));
            BattleSetHighlightedSlots(BattleSlotBitMask(markedSlot));
            BattleUpdateFrame();
        }
        switch (g_BattleMenuEvent) {
        case BATTLE_MENU_EVENT_CIRCLE:
        case BATTLE_MENU_EVENT_SQUARE:
        case BATTLE_MENU_EVENT_TRIANGLE:
            state = 1;
            g_BattleCommandQueue->slots[actorSlot].targetSlot = targetSlot;
            break;
        case BATTLE_MENU_EVENT_CROSS:
            BattleFocusCameraOnSlots(BattleSlotBitMask(actorSlot) |
                          BattleSlotBitMask(g_BattleCommandQueue->slots[actorSlot].targetSlot));
            state = 0;
            BattleSetHighlightedSlots(BattleSlotBitMask(g_BattleCommandQueue->slots[actorSlot].targetSlot));
            break;
        case BATTLE_MENU_EVENT_CURSOR_RIGHT:
            targetSlot = BattleFindTargetSlotInDirection(targetSlot, BATTLE_TARGET_DIRECTION_RIGHT);
            break;
        case BATTLE_MENU_EVENT_CURSOR_DOWN:
            targetSlot = BattleFindTargetSlotInDirection(targetSlot, BATTLE_TARGET_DIRECTION_DOWN);
            break;
        case BATTLE_MENU_EVENT_CURSOR_LEFT:
            targetSlot = BattleFindTargetSlotInDirection(targetSlot, BATTLE_TARGET_DIRECTION_LEFT);
            break;
        case BATTLE_MENU_EVENT_CURSOR_UP:
            targetSlot = BattleFindTargetSlotInDirection(targetSlot, BATTLE_TARGET_DIRECTION_UP);
            break;
        }
        g_BattleMenuEvent = BATTLE_MENU_EVENT_IDLE;
        if (state != 2) {
            break;
        }
    }
    return state;
}

u16 BattleGetSameAreaSlotMask(void) {
    s32 i;
    u16 mask;

    mask = 0;
    for (i = 0; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
        if (BattleMaskHasSlotBit(g_BattleTargetSlotMask, i) != 0) {
            if (g_BattleStateWork.slots[g_BattleTargetSlot].area == g_BattleStateWork.slots[i].area) {
                mask |= BattleSlotBitMask(i);
            }
        }
    }
    return mask;
}
// flags IS the flags word (it is reassigned per flagsMode below): keeping it a
// parameter, rather than copying it into a local, is what makes gcc home it
// into $s6 before slot's copy in the entry block.
u16 BattleSelectTargetCandidates(u16 flags, u16 givenFlags, u8 slot, u8 flagsMode, u8 otherSlotsOnly) {
    s32 i;
    s32 n;
    s32 ignoreFlags;
    s32 entryOffset;
    s32 flagsOffset;
    u16 mask;
    u8 group;
    u8 partyFirst;
    u8 *p;
    u8 fill;

    ignoreFlags = 0;
    switch (flagsMode) {
    case 0:
        flags = givenFlags;
        break;
    case 1:
        flags = BATTLE_TARGET_FLAGS_OTHER_SLOTS | BATTLE_TARGET_FLAGS_BOTH_GROUPS;
        break;
    case 2:
        flags = 0x2001;
        break;
    }
    if ((flags & BATTLE_TARGET_FLAGS_DEAD_ONLY) != 0) {
        ignoreFlags = 1;
    }
    if ((flags & BATTLE_TARGET_FLAGS_OTHER_SLOTS) != 0) {
        partyFirst = 0;
        group = 0;
        mask = ~BATTLE_PARTY_SLOT_MASK;
    } else {
        partyFirst = 1;
        group = 1;
        mask = BATTLE_PARTY_SLOT_MASK;
    }
    if ((flags & BATTLE_TARGET_FLAGS_BOTH_GROUPS) != 0) {
        group = 2;
        mask = BATTLE_SLOT_MASK_ALL;
    }
    if (otherSlotsOnly != 0) {
        g_BattleTargetSlot = BattleBuildOtherSlotTargetList(slot);
    } else {
        g_BattleTargetSlot = BattleBuildTargetCandidateListByGroup(group, ignoreFlags, partyFirst);
    }
    g_BattleTargetSlotMask &= mask;
    if ((flags & BATTLE_TARGET_FLAGS_DEAD_ONLY) != 0) {
        n = 0;
        g_BattleTargetSlot = BATTLE_SLOT_NONE;
        for (i = 0, entryOffset = 0, flagsOffset = 0; i < BATTLE_ACTOR_SLOT_COUNT; i++, flagsOffset += BATTLE_SLOT_FLAGS_STRIDE) {
            if (BattleMaskHasSlotBit(g_BattleTargetSlotMask, i) != 0) {
                if (g_BattleSlotInGear[flagsOffset] == 0) {
                    if ((*(u16 *)((u8 *)&g_BattleWorkBlock.slots[0].activeEffectFlags1 + entryOffset) & 0x8000) != 0) {
                        g_BattleTargetSlot = i;
                        g_BattleTargetCandidates[n] = i;
                        n++;
                    } else {
                        g_BattleTargetSlotMask &= BattleSlotBitMaskInverted(i);
                    }
                } else {
                    if ((*(u16 *)((u8 *)&g_BattleWorkBlock.slots[0].state.activeEffectFlags1 + entryOffset) & 0x8000) != 0) {
                        g_BattleTargetSlot = i;
                        g_BattleTargetCandidates[n] = i;
                        n++;
                    } else {
                        g_BattleTargetSlotMask &= BattleSlotBitMaskInverted(i);
                    }
                }
            }
            entryOffset += sizeof(BattleTableEntry);
        }
        while (n < BATTLE_ACTOR_SLOT_COUNT) {
            g_BattleTargetCandidates[n] = BATTLE_SLOT_NONE;
            n++;
        }
    } else if ((flags & BATTLE_TARGET_FLAGS_GIVEN_SLOT) != 0) {
        g_BattleTargetSlot = slot;
        g_BattleTargetSlotMask = BattleSlotBitMask(slot);
        fill = BATTLE_SLOT_NONE;
        n = BATTLE_ACTOR_SLOT_COUNT - 1;
        p = g_BattleTargetCandidates + 0xA;
        for (; n >= 0; n--) {
            *p-- = fill;
        }
    }
    return flags & 0xFFFF;
}
u8 BattleRunTargetSlotSelection(u16 targetFlags, u8 actorSlot, u8 otherSlotsOnly) {
    s32 i;
    u16 mask;
    u8 state;
    u8 lastEvent;
    u8 nextSlot;

    lastEvent = BATTLE_MENU_EVENT_NONE;
    BattleSelectTargetCandidates(targetFlags, targetFlags, actorSlot, 0, otherSlotsOnly);
    mask = g_BattleTargetSlotMask;
    state = g_BattleTargetSlot == BATTLE_SLOT_NONE;
    while (state == 0) {
        BattleUpdateFrame();
        switch (targetFlags & 0xF) {
        case 0:
            BattleSetHighlightedSlots(BattleSlotBitMask(g_BattleTargetSlot));
            BattleFocusCameraOnSlots(BattleSlotBitMask(g_BattleTargetSlot));
            break;
        case 1:
            BattleSetHighlightedSlots(g_BattleTargetSlotMask);
            BattleFocusCameraOnSlots(g_BattleTargetSlotMask);
            break;
        case 2:
            mask = BattleGetSameAreaSlotMask();
            BattleSetHighlightedSlots(mask);
            BattleFocusCameraOnSlots(mask);
            break;
        }
        switch (g_BattleMenuEvent) {
        case BATTLE_MENU_EVENT_CROSS:
            state = 1;
            break;
        case BATTLE_MENU_EVENT_CIRCLE:
            g_BattleTargetSlotMask = mask;
            state = 2;
            break;
        case BATTLE_MENU_EVENT_CURSOR_RIGHT:
            nextSlot = BattleFindTargetSlotInDirection(g_BattleTargetSlot, BATTLE_TARGET_DIRECTION_RIGHT);
            if (BattleMaskHasSlotBit(g_BattleTargetSlotMask, nextSlot) != 0) {
                g_BattleTargetSlot = nextSlot;
            }
            break;
        case BATTLE_MENU_EVENT_CURSOR_DOWN:
            nextSlot = BattleFindTargetSlotInDirection(g_BattleTargetSlot, BATTLE_TARGET_DIRECTION_DOWN);
            if (BattleMaskHasSlotBit(g_BattleTargetSlotMask, nextSlot) != 0) {
                g_BattleTargetSlot = nextSlot;
            }
            break;
        case BATTLE_MENU_EVENT_CURSOR_LEFT:
            nextSlot = BattleFindTargetSlotInDirection(g_BattleTargetSlot, BATTLE_TARGET_DIRECTION_LEFT);
            if (BattleMaskHasSlotBit(g_BattleTargetSlotMask, nextSlot) != 0) {
                g_BattleTargetSlot = nextSlot;
            }
            break;
        case BATTLE_MENU_EVENT_CURSOR_UP:
            nextSlot = BattleFindTargetSlotInDirection(g_BattleTargetSlot, BATTLE_TARGET_DIRECTION_UP);
            if (BattleMaskHasSlotBit(g_BattleTargetSlotMask, nextSlot) != 0) {
                g_BattleTargetSlot = nextSlot;
            }
            break;
        case BATTLE_MENU_EVENT_SQUARE:
        case BATTLE_MENU_EVENT_TRIANGLE:
            break;
        }
        if (g_BattleMenuEvent != lastEvent) {
            lastEvent = g_BattleMenuEvent;
            for (i = 0; i < BATTLE_TARGET_DIRECTION_COUNT; i++) {
                if (BattleFindTargetSlotInDirection(g_BattleTargetSlot, i) != g_BattleTargetSlot) {
                    g_BattlePulseTrianglePrims->enabled[i] = 1;
                } else {
                    g_BattlePulseTrianglePrims->enabled[i] = 0;
                }
            }
        }
    }
    return state - 1;
}
u32 BattleActorPosXGreaterThan(u8 slotA, u8 slotB) {
    return g_BattleStateWork.slots[slotA].x > g_BattleStateWork.slots[slotB].x;
}
void BattleClearSlotTotals(void) {
    s32 i;

    for (i = 0; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
        g_BattleSlotTotalKinds[i] = BATTLE_SLOT_TOTAL_KIND_NONE;
        g_BattleSlotTotals[i] = 0;
    }
}
void BattleClearQueuedCommandAmounts(void) {
    s32 i;

    for (i = 0; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
        g_BattleStateWork.commands[g_BattleCommandQueue->count].amounts[i] = 0;
        g_BattleStateWork.commands[g_BattleCommandQueue->count].kinds[i] = BATTLE_SLOT_TOTAL_KIND_NONE;
        g_BattleStateWork.commands[g_BattleCommandQueue->count].numberValues[i] = 0;
        g_BattleStateWork.commands[g_BattleCommandQueue->count].colorModes[i] = BATTLE_SLOT_TOTAL_KIND_NONE;
    }
}
void BattleRecordCommandAmounts(u8 commandRow) {
    s32 i;

    for (i = 0; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
        g_BattleStateWork.commands[commandRow].amounts[i] = (u16)g_BattleWorkBlock.slotAmounts[i];
        g_BattleStateWork.commands[commandRow].kinds[i] = g_BattleSlotStates[i];
        switch (g_BattleSlotStates[i]) {
        case BATTLE_SLOT_STATE_HP_DAMAGE:
        case BATTLE_SLOT_STATE_GUARDED:
            if (g_BattleSlotTotalKinds[i] == BATTLE_SLOT_STATE_HP_DAMAGE || g_BattleSlotTotalKinds[i] == BATTLE_SLOT_STATE_GUARDED) {
                g_BattleSlotTotals[i] = g_BattleSlotTotals[i] + (u16)g_BattleWorkBlock.slotAmounts[i];
            } else if (g_BattleSlotTotalKinds[i] == BATTLE_SLOT_STATE_HP_HEAL) {
                if ((s16)(u16)g_BattleWorkBlock.slotAmounts[i] - (s16)g_BattleSlotTotals[i] >= 0) {
                    g_BattleSlotTotals[i] = (s16)(u16)g_BattleWorkBlock.slotAmounts[i] - (s16)g_BattleSlotTotals[i];
                    g_BattleSlotTotalKinds[i] = BATTLE_SLOT_STATE_HP_DAMAGE;
                } else {
                    g_BattleSlotTotals[i] = (s16)g_BattleSlotTotals[i] - (s16)(u16)g_BattleWorkBlock.slotAmounts[i];
                }
            } else {
                g_BattleSlotTotals[i] = (u16)g_BattleWorkBlock.slotAmounts[i];
                g_BattleSlotTotalKinds[i] = g_BattleSlotStates[i];
            }
            break;
        case BATTLE_SLOT_STATE_HP_HEAL:
            if (g_BattleSlotTotalKinds[i] == BATTLE_SLOT_STATE_HP_HEAL) {
                g_BattleSlotTotals[i] = g_BattleSlotTotals[i] + (u16)g_BattleWorkBlock.slotAmounts[i];
            } else if (g_BattleSlotTotalKinds[i] == BATTLE_SLOT_STATE_HP_DAMAGE || g_BattleSlotTotalKinds[i] == BATTLE_SLOT_STATE_GUARDED) {
                if ((s16)(u16)g_BattleWorkBlock.slotAmounts[i] - (s16)g_BattleSlotTotals[i] < 0) {
                    g_BattleSlotTotals[i] = (s16)g_BattleSlotTotals[i] - (s16)(u16)g_BattleWorkBlock.slotAmounts[i];
                } else {
                    g_BattleSlotTotals[i] = (s16)(u16)g_BattleWorkBlock.slotAmounts[i] - (s16)g_BattleSlotTotals[i];
                    g_BattleSlotTotalKinds[i] = BATTLE_SLOT_STATE_HP_HEAL;
                }
            } else {
                g_BattleSlotTotals[i] = (u16)g_BattleWorkBlock.slotAmounts[i];
                g_BattleSlotTotalKinds[i] = g_BattleSlotStates[i];
            }
            break;
        }
        g_BattleStateWork.commands[commandRow].numberValues[i] = g_BattleSlotTotals[i];
        g_BattleStateWork.commands[commandRow].colorModes[i] = g_BattleSlotTotalKinds[i];
    }
}
