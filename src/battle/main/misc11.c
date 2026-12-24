#include "common.h"
#include "system/archive.h"
#include "battle/battle_work.h"
#include "main/game.h"
#include "psyq/libgpu.h"
#include "battle/state.h"
#include "battle/command_queue.h"
#include "battle/combat.h"
#include "battle/menu.h"
#include "battle/scene.h"
#include "system/memory.h"

extern u8 g_BattleAutoCommandRunning;
extern u8 g_BattleGaugeMarkYOffsets[][6];

extern void BattleReleaseEffectSlotIfChar4(u8);
extern void* bzero(u_char* pDst, int size);
extern void BattleBuildSpritePrimLists(u8 slot);
extern void BattleNoOpCallback(u8 slot, s32 mask);

// Gauge marks: one line per point of the maximum below the top one, double
// buffered, and the count lit (one fewer when the gauge is full).
void BattleUpdateGaugeMarks(u8 gaugeMax, u8 gaugeValue) {
    s32 i;

    if (gaugeMax == gaugeValue) {
        gaugeValue--;
    }
    for (i = 0; i < gaugeMax - 1; i++) {
        setXY2(&g_BattleGraphicsWork->gaugeMarks[i * 2 + g_BattleStateWork.bufferIndex],
               0xC, g_BattleGaugeMarkYOffsets[gaugeMax][i] + 0x5E,
               0x12, g_BattleGaugeMarkYOffsets[gaugeMax][i] + 0x5E);
    }
    g_BattleDisplayState->primRowCount = gaugeValue;
    g_BattleDisplayState->primRowStart = g_BattleStateWork.bufferIndex;
}

void BattleFreeSlotStringTable(void) {
    if (g_BattleDisplayState->slotStringTableLoaded != 0) {
        HeapFree(g_BattleSlotStringTable);
        g_BattleDisplayState->slotStringTableLoaded = 0;
    }
}

void BattleLoadSlotStringTable(u8 slot) {
    s32 entryIndex;

    if (g_BattleDisplayState->slotStringTableLoaded != 0) {
        return;
    }
    BattleWaitForArchiveSync();
    if (g_BattleSlotMenuStatus[slot].inGear == 0) {
        entryIndex = 1;
    } else {
        entryIndex = 2;
    }
    BattleSetArchive20Entry3();
    g_BattleSlotStringTable = (void *)BattleAllocHeapBlock(ArchiveDecodeAlignedSize(entryIndex), 0);
    ArchiveReadFileToBuffer(entryIndex, g_BattleSlotStringTable, 0, CdlModeSpeed);
    BattleWaitForArchiveSync();
    g_BattleDisplayState->slotStringTableLoaded = 1;
}

void BattleFreeEntry3StringTable(void) {
    if (g_BattleDisplayState->stringTableLoaded != 0) {
        HeapFree(g_BattleEntry3StringTable);
        g_BattleDisplayState->stringTableLoaded = 0;
    }
}

void BattleLoadEntry3StringTable(u8 slot) {
    s32 pBuffer;

    if (g_BattleDisplayState->stringTableLoaded == 0) {
        BattleWaitForArchiveSync();
        BattleSetArchive20Entry3();
        pBuffer = (s32)BattleAllocHeapBlock(ArchiveDecodeAlignedSize(3), 0);
        g_BattleEntry3StringTable = (u8 *)pBuffer;
        ArchiveReadFileToBuffer(3, (void *)pBuffer, 0, CdlModeSpeed);
        BattleWaitForArchiveSync();
        g_BattleDisplayState->stringTableLoaded = 1;
    }
}

void BattleAllocDrawBuffer(void) {
    u8 *pBuffer;

    pBuffer = (u8 *)BattleAllocHeapBlock(sizeof(BattleSpriteColumnWork), 0);
    g_BattleSpriteColumnWork = (BattleSpriteColumnWork *)pBuffer;
    bzero(pBuffer, sizeof(BattleSpriteColumnWork));
    g_BattleSpriteColumnWork->x = 0xA0;
    g_BattleSpriteColumnWork->y = 0x64;
}

void BattleSetupGearCommandPanel(u8 slot) {
    s32 i;
    u8 value;
    u8 digit;
    s32 digitCount;

    BattleBuildGearActionWork(slot);
    for (i = 2; i < 5; i++) {
        value = g_BattleWorkBlock.actionWork.rowCosts[i - 2];
        g_BattleCommandQueue->slots[slot].glyphs[i * 4 + 8] = 0xFF;
        g_BattleCommandQueue->slots[slot].glyphs[i * 4 + 9] = 0xFF;
        g_BattleCommandQueue->slots[slot].glyphs[i * 4 + 10] = 0xFF;
        digit = value / 100;
        digitCount = 0;
        if (digit != 0) {
            value -= digit * 100;
            g_BattleCommandQueue->slots[slot].glyphs[i * 4 + 8] = digit + 0x83;
            digitCount = 1;
        }
        digit = value / 10;
        if (digit != 0 || digitCount != 0) {
            value -= digit * 10;
            g_BattleCommandQueue->slots[slot].glyphs[i * 4 + 8 + digitCount++] = digit + 0x83;
        }
        g_BattleCommandQueue->slots[slot].glyphs[i * 4 + 8 + digitCount] = value + 0x83;
    }
    BattleAllocDrawBuffer();
    if (g_BattleWorkBlock.characterIds[slot] != CHARACTER_ID_CHUCHU) {
        BattleBuildSpritePrimLists(slot);
        BattleUpdateFrame();
        BattleBuildGearFuelDigits(slot);
        BattleUpdateFrame();
        g_BattleDisplayState->gearPanelActive = 1;
        g_BattleDisplayState->actorPrimListsPending = 1;
    }
}

void BattleReleaseSpriteColumnWork(u8 slot) {
    s32 index;

    g_BattleDisplayState->gearPanelActive = 0;
    g_BattleDisplayState->actorPrimListsPending = 0;
    g_BattleDisplayState->spriteWorkListsPending = 0;
    index = slot * 8;
    if (g_BattleSlotInGear[index] == 2) {
        g_BattleSlotInGear[index] = 1;
    }
    HeapFree(g_BattleSpriteColumnWork);
}

void BattleRunSlotTurnMenu(u8 slot) {
    s32 i;
    u8 target;

    g_BattleCommandQueue->menuRunning = 1;
    g_BattleCommandQueue->commandAppended = 0;
    g_BattleCommandQueue->eventHandled = 0;
    g_BattleCommandQueue->colorShift = 0;
    g_BattleCommandQueue->commandQueued = 0;
    g_BattleCommandQueue->lastMenuState = BATTLE_MENU_STATE_NONE;
    g_BattleCommandQueue->gaugeSpent = 0;
    g_BattleCommandQueue->endRequested = 0;
    g_BattleCommandQueue->actionRowPlus1 = 0;
    g_BattleCommandQueue->gaugeValue = g_BattleCommandQueue->gaugeMax = g_BattleSlotMenuStatus[slot].gaugeMax;
    g_BattleDisplayState->panelMode[slot] = BATTLE_PANEL_MODE_SHRINK;
    g_BattleCommandQueue->attackCount = 0;
    g_BattleLastMenuEvent = BATTLE_MENU_EVENT_EXIT;
    g_BattleTaskListBusy = 0;
    while (g_BattleDisplayState->panelMode[slot] != BATTLE_PANEL_MODE_SCALED) {
        BattleUpdateFrame();
    }
    g_BattleSoundEnabled = 1;
    BattlePlaySoundIfEnabled(0x5A);
    g_BattleSoundEnabled = 0;
    for (i = 0; i < 0x10; i++) {
        g_BattleCommandQueue->slots[slot].commandDisabled[i] =
            g_BattleWorkBlock.slots[slot].disabledCommands & g_BattleCommandBitMasks[i];
    }
    if (g_BattleWorkBlock.characterIds[slot] == CHARACTER_ID_CHUCHU && g_BattleSlotMenuStatus[slot].inGear != 0) {
        g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_GEAR_BOOSTER] = g_BattleCommandBitMasks[BATTLE_COMMAND_INDEX_GEAR_BOOSTER];
        g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_GEAR_COMMAND] = g_BattleCommandBitMasks[BATTLE_COMMAND_INDEX_GEAR_COMMAND];
    }
    if (g_BattleWorkBlock.characterIds[slot] == CHARACTER_ID_BILLY) {
        if (g_BattleSlotMenuStatus[slot].inGear == 0) {
            if (g_GameState.weaponAmmo[g_GameState.characters[4].extraWeaponIds[0] - AMMO_ITEM_ID_FIRST] == 0) {
                g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_SQUARE_ATTACK] = g_BattleCommandBitMasks[BATTLE_COMMAND_INDEX_SQUARE_ATTACK];
            }
            if (g_GameState.weaponAmmo[g_GameState.characters[4].extraWeaponIds[3] - AMMO_ITEM_ID_FIRST] == 0) {
                g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_CIRCLE_ATTACK] = g_BattleCommandBitMasks[BATTLE_COMMAND_INDEX_CIRCLE_ATTACK];
            }
        } else {
            if (g_GameState.gearWeaponAmmo[g_GameState.gears[g_GameState.characters[4].gearId].extraWeaponIds[0] - AMMO_ITEM_ID_FIRST] == 0) {
                g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_SQUARE_ATTACK] = g_BattleCommandBitMasks[BATTLE_COMMAND_INDEX_SQUARE_ATTACK];
            }
            if (g_GameState.gearWeaponAmmo[g_GameState.gears[g_GameState.characters[g_BattleWorkBlock.characterIds[slot]].gearId].extraWeaponIds[3] - AMMO_ITEM_ID_FIRST] == 0) {
                g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_CIRCLE_ATTACK] = g_BattleCommandBitMasks[BATTLE_COMMAND_INDEX_CIRCLE_ATTACK];
            }
        }
    }
    if (g_BattleSlotMenuStatus[slot].inGear == 0) {
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_ATTACK] == 0) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_ATTACK;
            g_BattleMenuEventHistory.previous = BATTLE_MENU_EVENT_CURSOR_RIGHT;
        } else {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_ABILITY;
            g_BattleMenuEventHistory.previous = BATTLE_MENU_EVENT_CURSOR_UP;
        }
        if (g_BattleWorkBlock.slots[slot].activeEffectFlags1 & 2) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_ITEM;
            g_BattleMenuEventHistory.previous = BATTLE_MENU_EVENT_CURSOR_DOWN;
        }
        BattleAllocDrawBuffer();
    } else {
        if (g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_ATTACK] == 0) {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_GEAR_ATTACK;
            g_BattleMenuEventHistory.previous = BATTLE_MENU_EVENT_CURSOR_RIGHT;
        } else {
            g_BattleCommandQueue->menuState = BATTLE_MENU_STATE_GEAR_ABILITY;
            g_BattleMenuEventHistory.previous = BATTLE_MENU_EVENT_CURSOR_UP;
        }
        BattleSetupGearCommandPanel(slot);
    }
    BattleClearCommandKey();
    BattleClearSlotGuard(slot);
    BattleFocusCameraOnSlots(BattleSlotBitMask(slot) |
        BattleSlotBitMask(g_BattleCommandQueue->slots[slot].targetSlot));
    target = g_BattleCommandQueue->slots[slot].targetSlot;
    if (g_BattleCommandQueue->slots[slot].targetSlot == 0xFF) {
        target = 0;
    }
    BattleSetHighlightedSlots(BattleSlotBitMask(target));
    while (g_BattleCommandQueue->eventHandled == 0 && g_BattleExitState == 0 && g_BattleCommandQueue->commandFinished == 0) {
        if (g_BattleSlotMenuStatus[slot].inGear == 0) {
            BattleUpdateGaugeMarks(g_BattleCommandQueue->gaugeMax, g_BattleCommandQueue->gaugeValue);
        }
        if (g_BattleCommandQueue->lastMenuState != g_BattleCommandQueue->menuState) {
            g_BattleCommandQueue->repeatPending = 0;
            g_BattleCommandQueue->lastMenuState = g_BattleCommandQueue->menuState;
            g_BattleDisplayState->primListsPending = 0;
            g_BattleDisplayState->primStart = BattleBuildMenuPagePrims(slot, g_BattleCommandQueue->menuState, g_BattleCommandQueue->colorShift);
            g_BattleDisplayState->primListsPending = 1;
        }
        if (g_BattleMenuEvent == BATTLE_MENU_EVENT_EXIT) {
            break;
        }
        BattleUpdateFrame();
        if (g_BattleCommandQueue->commandFinished != 0) {
            break;
        }
        if (g_BattleCommandQueue->colorShift == 0) {
            g_BattleSoundEnabled = 1;
        }
        switch (g_BattleCommandQueue->menuState) {
        case BATTLE_MENU_STATE_ATTACK:
            BattleAdvanceSlotMenuStateAttack(slot);
            break;
        case BATTLE_MENU_STATE_ITEM:
            BattleAdvanceSlotMenuStateItem(slot);
            break;
        case BATTLE_MENU_STATE_GUARD:
            BattleAdvanceSlotMenuStateGuard(slot);
            break;
        case BATTLE_MENU_STATE_ABILITY:
            BattleAdvanceSlotMenuStateAbility(slot);
            break;
        case BATTLE_MENU_STATE_ATTACK_INPUT_REDRAW:
            g_BattleCommandQueue->lastMenuState = BATTLE_MENU_STATE_NONE;
            // fallthrough
        case BATTLE_MENU_STATE_ATTACK_INPUT:
            BattleHandleAttackInput(slot);
            break;
        case BATTLE_MENU_STATE_COMBO:
            BattleAdvanceSlotMenuStateCombo(slot);
            break;
        case BATTLE_MENU_STATE_SECOND_ITEM:
            BattleAdvanceSlotMenuStateSecondItem(slot);
            break;
        case BATTLE_MENU_STATE_ESCAPE:
            BattleAdvanceSlotMenuStateEscape(slot);
            break;
        case BATTLE_MENU_STATE_CALL_GEAR:
            BattleAdvanceSlotMenuStateCallGear(slot);
            break;
        case BATTLE_MENU_STATE_GEAR_ATTACK:
            BattleAdvanceSlotMenuStateGearAttack(slot);
            break;
        case BATTLE_MENU_STATE_GEAR_ITEM:
            BattleAdvanceSlotMenuStateGearItem(slot);
            break;
        case BATTLE_MENU_STATE_CHARGE:
            BattleAdvanceSlotMenuStateCharge(slot);
            break;
        case BATTLE_MENU_STATE_GEAR_ABILITY:
            BattleAdvanceSlotMenuStateGearAbility(slot);
            break;
        case BATTLE_MENU_STATE_GEAR_BOOSTER:
            BattleAdvanceSlotMenuStateGearBooster(slot);
            break;
        case BATTLE_MENU_STATE_GEAR_SECOND_ITEM:
            BattleAdvanceSlotMenuStateGearSecondItem(slot);
            break;
        case BATTLE_MENU_STATE_GEAR_ESCAPE:
            BattleAdvanceSlotMenuStateGearEscape(slot);
            break;
        case BATTLE_MENU_STATE_GEAR_COMMAND:
            BattleAdvanceSlotMenuStateGearCommand(slot);
            break;
        case BATTLE_MENU_STATE_GEAR_ATTACK_INPUT_REDRAW:
            g_BattleCommandQueue->lastMenuState = BATTLE_MENU_STATE_NONE;
            // fallthrough
        case BATTLE_MENU_STATE_GEAR_ATTACK_INPUT:
            BattleHandleGearAttackInput(slot);
            break;
        default:
            break;
        }
    }
    g_BattleDisplayState->primListsPending = 0;
    g_BattleDisplayState->actorSpriteActive = 0;
    g_BattleDisplayState->panelMode[slot] = BATTLE_PANEL_MODE_BUILD;
    g_BattleDisplayState->panelActive[slot] = 0;
    if (g_BattleCommandQueue->gaugeSpent != 0) {
        g_BattleSlotMenuStatus[slot].storedGauge += g_BattleCommandQueue->gaugeValue;
        if (g_BattleSlotMenuStatus[slot].storedGauge > 0x1C) {
            g_BattleSlotMenuStatus[slot].storedGauge = 0x1C;
        }
    }
    g_BattleSoundEnabled = 0;
    BattleNoOpCallback(slot, 0x100);
    if (g_BattleCommandQueue->eventHandled != 0 || g_BattleExitState != 0) {
        BattleFreeSlotStringTable();
        BattleFreeEntry3StringTable();
        BattleReleaseSpriteColumnWork(slot);
        BattleReleaseEffectSlotIfChar4(slot);
    }
    g_BattleTurnState.countdowns[slot] = g_BattleTurnState.countdownStarts[slot];
    g_BattleDisplayState->statRedrawPending[slot] = 1;
    g_BattleQueuedCommandsRunning = 0;
}

s32 BattleFindLowestCountdownOtherSlot(u8 slot) {
    s32 best = 0xFF;
    s32 i = g_BattleTurnState.scanCursor;
    s32 bestSlot;
    s32 candidate;

    do {
        candidate = g_BattleTurnState.scanOrder[i];
        i++;
        if (g_BattleTurnState.countdowns[candidate] < best && candidate != slot) {
            bestSlot = candidate;
            best = *(u8 *)&g_BattleTurnState.countdowns[candidate];
        }
        if (i == sizeof(g_BattleTurnState.scanOrder)) {
            i = 0;
        }
    } while (i != g_BattleTurnState.scanCursor);
    return bestSlot;
}

void BattleQueueCommandFE(u8 slot) {
    g_BattleStateWork.commands[g_BattleCommandQueue->count].command = 0xFE;
    g_BattleStateWork.commands[g_BattleCommandQueue->count].actorSlot = slot;
    g_BattleSoundEnabled = 0;
}

void BattleFinishCommandAndFreeMenuAssets(void) {
    g_BattleCommandQueue->commandFinished = 1;
    if (g_BattleCommandQueue->actorIndex < MAX_PARTY_MEMBERS && g_BattleAutoCommandRunning == 0) {
        BattleFreeSlotStringTable();
        BattleFreeEntry3StringTable();
        BattleReleaseSpriteColumnWork(g_BattleCommandQueue->actorIndex);
        BattleReleaseEffectSlotIfChar4(g_BattleCommandQueue->actorIndex);
    }
}

void BattleSetActorFlag34(u8 index) {
    g_BattlePrimPool->slots[index].commandState = BATTLE_SLOT_COMMAND_DONE;
}

void BattleRunAutoSlotCommand(u8 slot) {
    u8 action[8];
    u8 targets[BATTLE_ACTOR_SLOT_COUNT];
    u8 isDeclined = 1;
    u8 cost;
    s32 i;
    s32 count;
    s32 actionRow;
    s32 result;

    BattleUpdateFrame();
    for (i = 0; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
        targets[i] = 0xFF;
    }
    g_BattleCommandQueue->menuRunning = 1;
    g_BattleCommandQueue->eventHandled = 0;
    BattleClearSlotGuard(slot);
    BattleRollAutoCommand(slot, action, (u8 *)&g_BattleCommandQueue->slots[slot].commandDisabled[BATTLE_COMMAND_INDEX_CALL_GEAR]);
    if (action[0] == BATTLE_AUTO_ACTION_ATTACK || action[0] == BATTLE_AUTO_ACTION_ABILITY) {
        count = 0;
        for (i = 0; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
            if (BattlePairTargetable(slot, i) != 0) {
                targets[count++] = i;
            }
        }
        while ((g_BattleTargetSlot = targets[GameRandomByteRange(0, BATTLE_ACTOR_SLOT_COUNT - 1)]) == 0xFF ||
               g_BattleTargetSlot == slot) {
        }
    }
    BattleResetCommandRecords(slot, g_BattleTargetSlot);
    g_BattleCommandQueue->slots[slot].targetSlot = g_BattleTargetSlot;
    BattleFocusCameraOnSlots(BattleSlotBitMask(slot) | BattleSlotBitMask(g_BattleCommandQueue->slots[slot].targetSlot));
    BattleUpdateFrame();
    g_BattleAutoCommandRunning = 1;
    switch (action[0]) {
    case BATTLE_AUTO_ACTION_ATTACK:
        g_BattleAttackerMovedToArea = 0;
        if (g_BattleWorkBlock.characterIds[slot] != CHARACTER_ID_BILLY) {
            g_BattleStateWork.commands[g_BattleCommandQueue->count].actorSlot = slot;
            g_BattleStateWork.commands[g_BattleCommandQueue->count].command = 0xFD;
            g_BattleStateWork.commands[g_BattleCommandQueue->count].param = 0;
            g_BattleStateWork.commands[g_BattleCommandQueue->count].slotMask =
                BattleSlotBitMask(g_BattleCommandQueue->slots[slot].targetSlot);
            g_BattleCommandQueue->count++;
        }
        if (g_BattleSlotMenuStatus[slot].inGear == 0) {
            g_BattleCommandQueue->actionRowPlus1 = 0;
        } else {
            g_BattleCommandQueue->actionRowPlus1 = action[1];
        }
        result = BattleBuildPathToSlotArea(slot, g_BattleCommandQueue->slots[slot].targetSlot);
        isDeclined = 0;
        BattleStartActorAction(result, slot, g_BattleCommandQueue->slots[slot].targetSlot, BattleFindLowestCountdownOtherSlot(slot));
        BattleAdvanceCommandStep(slot, action[1] + 1);
        BattleQueueCommandFE(slot);
        break;
    case BATTLE_AUTO_ACTION_ABILITY:
        actionRow = action[1] + 0x16;
        cost = g_BattleWorkBlock.actorRows[slot][actionRow].mpCost;
        if (g_BattleWorkBlock.slots[slot].mp >= cost) {
            g_BattleWorkBlock.slots[slot].mp -= cost;
            g_BattleCommandQueue->commandId = action[1];
            BattleQueueOneActorCommand(slot);
            isDeclined = 0;
        }
        break;
    case BATTLE_AUTO_ACTION_CALL_GEAR:
        BattleCallInGear(slot);
        isDeclined = 0;
        g_BattleCommandQueue->eventHandled = 1;
        break;
    }
    if (isDeclined != 0) {
        BattleSetSlotGuard(slot);
        g_BattleCommandQueue->menuRunning = 0;
        g_BattleCommandQueue->eventHandled = 1;
    }
    while (g_BattleCommandQueue->eventHandled == 0 && g_BattleExitState == 0 && g_BattleCommandQueue->commandFinished == 0) {
        BattleUpdateFrame();
    }
    g_BattleAutoCommandRunning = 0;
}
