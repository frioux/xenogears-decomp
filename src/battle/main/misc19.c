#include "common.h"
#include "battle/command_queue.h"
#include "battle/actor.h"
#include "main/game.h"
#include "battle/combat.h"
#include "battle/menu.h"
#include "psyq/rand.h"


extern void BattleStoreSlotResults(void);

extern ActionRow* g_BattleCurrentRow;

// The stats BattleResetActorStats gives a slot.
#define BATTLE_STAT_HP_RESET 100
#define BATTLE_STAT_HIT_RESET 20
#define BATTLE_STAT_EVADE_RESET 15

// The commandMask of a character who has every one of the 13 learnable command rows.
#define BATTLE_COMMAND_MASK_ALL 0xFFF8

// Hyper mode: the lowest level that can start it, the chance's cap in percent, and the fuel a
// charge restores without a charge accessory.
#define BATTLE_HYPER_MIN_LEVEL 50
#define BATTLE_HYPER_CHANCE_MAX 99
#define BATTLE_CHARGE_AMOUNT_DEFAULT 30

// accessoryEffectFlags5 bits of BattleBoostAmountByAllyHp's random raise: it doubles the amount
// rather than raising it by half, and it comes up more often.
#define BATTLE_ACCESSORY_SURGE_DOUBLE_FLAG 0x400
#define BATTLE_ACCESSORY_SURGE_LIKELY_FLAG 0x200
extern BattleTableEntry* g_BattleActingSlot;
extern void BattleSetGearHpFromCharacterHp(u8 slot, BattleTableEntry* pSource);
extern BattleSlotState* g_BattleCurSlotState;

// .data
BattleWorkBlock* g_BattleCurWorkBlock = &g_BattleWorkBlock;

s32 BattleGetActorConditionCode(u8 slot) {
    BattleTableEntry* pSlot = &g_BattleCurWorkBlock->slots[slot];
    u16 flags1 = pSlot->activeEffectFlags1;
    u16 flags2;

    if (flags1 & 0x4000) {
        return 8;
    }
    if (flags1 & 0x8000) {
        return 1;
    }
    if (flags1 & 0x2000) {
        return 2;
    }
    flags2 = pSlot->activeEffectFlags2;
    if (flags2 & 0x1000) {
        return 3;
    }
    if (flags2 & 0x2000) {
        return 4;
    }
    if (flags1 & 0x800) {
        return 5;
    }
    if (flags1 & 0x1000) {
        return 6;
    }
    if (flags1 & 0x2) {
        return 3;
    }
    if ((pSlot->activeEffectFlags3 | pSlot->accessoryEffectFlags3) & 0x8000) {
        return 7;
    }
    return pSlot->hp < (pSlot->maxHp >> 3) ? 5 : 0;
}
u16 BattleGetActorStatusEffectBits(u8 slot) {
    BattleTableEntry* pSlot = &g_BattleCurWorkBlock->slots[slot];
    u16 flags1 = pSlot->activeEffectFlags1;
    u16 bits = 0;
    u16 flags;

    if (flags1 & 0x8000) {
        return 0;
    }
    flags = pSlot->activeEffectFlags2;
    if (flags & 0x1000) {
        bits |= 0x8000;
    }
    if (flags & 0x2000) {
        bits |= 0x4000;
    }
    if (flags1 & 0x800) {
        bits |= 0x2000;
    }
    flags = pSlot->activeEffectFlags7 | pSlot->accessoryEffectFlags7;
    if (flags & 0xF00) {
        bits |= (flags & 0xF00) >> 3;
    }
    if (flags & 0xF000) {
        bits |= (flags & 0xF000) >> 3;
    }
    return bits;
}
// ActionRow.chanceBonus (+0x14 of the row) plus BattleTableEntry.ether (+0x5B), clamped
// at 100.
s32 BattleGetEtherSuccessPercent(u8 slot, u8 row) {
    s32 rowsOffset = slot * BATTLE_ACTOR_ROW_STRIDE + BATTLE_CHAR_ROW_OFFSET;
    u8* pRow = (u8*)rowsOffset + (u32)g_BattleCurWorkBlock;
    u8* pSlot;
    u8 percent;

    pRow = pRow + row * sizeof(ActionRow);
    pSlot = (u8*)(slot * sizeof(BattleTableEntry)) + (u32)g_BattleCurWorkBlock;
    percent = pRow[0x14] + pSlot[0x5B];
    if (percent > 100) {
        percent = 100;
    }
    return percent;
}

// Builds the acting slot's gear action record at the work block's actionWork and rolls hyper mode.
// The chance is (tenths of the gear's hp lost) * (5 + hyperChanceBonus) percent, at most 99, for a
// level 50 pilot; at attack level 3 a successful roll starts three turns of it (condition timer 7).
// The else arm's `hyperModeChance++` reads it uninitialised, as retail does.
void BattleBuildGearActionWork(u8 slot) {
    BattleTableEntry* pEntry = &g_BattleWorkBlock.slots[slot];
    BattleSlotState* pState = &g_BattleWorkBlock.slots[slot].state;
    u8* pAttackLevel = (u8*)&g_BattleWorkBlock.slots[slot] + 0x148;
    ActionRow* pGearRow =
        (ActionRow*)(slot * BATTLE_GEAR_ROW_STRIDE + BATTLE_GEAR_ROW_OFFSET + (u32)&g_BattleWorkBlock);
    BattleActionWork* pWork = &g_BattleWorkBlock.actionWork;
    u_char i;
    u8 hyperModeChance;

    for (i = 0; i < BATTLE_GEAR_ROW_COST_COUNT; i++) {
        pWork->rowCosts[i] = pGearRow->fuelCost;
        pGearRow++;
    }
    if (pState->accessoryBonuses[GEAR_ACCESSORY_BONUS_CHARGE] != 0) {
        pWork->chargeAmount = pState->accessoryBonuses[GEAR_ACCESSORY_BONUS_CHARGE] * pWork->rowCosts[0];
    } else {
        pWork->chargeAmount = BATTLE_CHARGE_AMOUNT_DEFAULT;
    }
    switch (*pAttackLevel) {
    case 1:
    case 2:
    case 3:
        pWork->chargeAmount += *pAttackLevel * 20;
        break;
    case BATTLE_ATTACK_LEVEL_HYPER:
        pWork->chargeAmount = pWork->chargeAmount * 10;
        break;
    }
    pWork->attackAmount = pState->engineOutput * pState->attack;
    pWork->attackAmount += pState->weaponData[0].attack;
    if (pEntry->characterId == CHARACTER_ID_BILLY) {
        pWork->attackAmount += pState->weaponData[2].attack;
    }
    pWork->agility = pState->agility;
    pWork->defensePenaltyPercent = pState->defensePenaltyPercent;
    if (pState->maxHp != pState->hp) {
        hyperModeChance = (pState->maxHp - pState->hp) / (pState->maxHp / 10);
        if (hyperModeChance == 0) {
            hyperModeChance++;
        }
    } else {
        hyperModeChance++;
    }
    hyperModeChance = hyperModeChance * (pEntry->hyperChanceBonus + 5);
    if ((g_GameState.progressFlags & GAME_PROGRESS_HYPER_MODE) == 0) {
        hyperModeChance = 0;
    }
    if (pEntry->level < BATTLE_HYPER_MIN_LEVEL) {
        hyperModeChance = 0;
    }
    if (pEntry->gearId == 3) {
        hyperModeChance = 0;
    }
    if (pEntry->gearId == 0xF) {
        hyperModeChance = BATTLE_HYPER_CHANCE_MAX;
    }
    if (hyperModeChance > BATTLE_HYPER_CHANCE_MAX) {
        hyperModeChance = BATTLE_HYPER_CHANCE_MAX;
    }
    pWork->hyperModeChance = hyperModeChance;
    pWork->flags = 0;
    if (pState->activeEffectFlags1 & 0x100) {
        pWork->flags |= 0x8000;
    }
    if (pState->activeEffectFlags1 & 0x200) {
        pWork->flags |= 0x4000;
    }
    if (pState->activeEffectFlags1 & 0x80) {
        pWork->flags |= 0x2000;
    }
    if (pState->activeEffectFlags1 & 0x10) {
        pWork->flags |= 0x1000;
    }
    if (*(u16*)((u8*)pState + 0x38) < (*(u16*)((u8*)pState + 0x3A) >> 3)) {
        pWork->flags |= 0x800;
    } else {
        pWork->flags &= 0xF7FF;
    }
    if (*(u16*)((u8*)pState + 0x38) == 0) {
        pState->activeEffectFlags2 &= 0x7FFF;
        pEntry->activeEffectFlags3 &= 0x7FFF;
    }
    if (pState->activeEffectFlags2 & 0x8000) {
        pWork->boosterActive = 1;
    } else {
        pWork->boosterActive = 0;
    }
    if (*pAttackLevel == BATTLE_ATTACK_LEVEL_HYPER) {
        pWork->attackLevel = BATTLE_ATTACK_LEVEL_HYPER;
        if (--g_BattleWorkBlock.slots[slot].state.conditionTimers[BATTLE_CONDITION_TIMER_HYPER] == 0) {
            pState->activeEffectFlags2 &= 0xBFFF;
            *pAttackLevel = 0;
            pEntry->hyperChanceBonus = 0;
        }
    } else {
        pWork->attackLevel = *pAttackLevel;
        if (*pAttackLevel == BATTLE_ATTACK_LEVEL_HYPER - 1 && (g_GameState.progressFlags & GAME_PROGRESS_HYPER_MODE) != 0) {
            if (rand() % BATTLE_PERCENT_ROLL_RANGE < hyperModeChance) {
                pState->activeEffectFlags2 |= 0x4000;
                g_BattleWorkBlock.slots[slot].state.conditionTimers[BATTLE_CONDITION_TIMER_HYPER] = BATTLE_HYPER_TURNS;
                if (g_BattleWorkBlock.slots[slot].accessoryEffectFlags5 & BATTLE_ACCESSORY_TIMER_DOUBLE_FLAG) {
                    g_BattleWorkBlock.slots[slot].state.conditionTimers[BATTLE_CONDITION_TIMER_HYPER] = BATTLE_HYPER_TURNS * 2;
                }
                (*pAttackLevel)++;
            }
        }
    }
}

u8 BattleGetGameCharacterField5(u8 characterId) {
    return g_GameState.characters[characterId].weaponData[0].unk5;
}

s32 BattleIsAmmoForEquippedWeapon(u8 recordIndex) {
    BattleAmmoRecord* pRecord = &g_BattleCurWorkBlock->ammo[recordIndex];
    u8 id = pRecord->weaponId;

    s32 found;

    if (g_GameState.characters[CHARACTER_ID_BILLY].weaponData[0].weaponId == id) {
        found = TRUE;
    } else if (g_GameState.characters[CHARACTER_ID_BILLY].weaponData[1].weaponId == id) {
        found = TRUE;
    } else if (g_GameState.characters[CHARACTER_ID_BILLY].weaponData[2].weaponId == id) {
        found = TRUE;
    } else {
        found = g_GameState.characters[CHARACTER_ID_BILLY].weaponData[3].weaponId == id;
    }
    return found;
}

// Loads an ammo type into character 4's guns: finds the equipped gun the ammo's weapon id fits
// (`defaultRow` when none does), copies the ammo's attack and condition over that gun's record,
// refills its rounds, and does the same in the slot entry of character 4 if in the party.
void BattleLoadAmmo(u8 itemId, u8 defaultRow) {
    BattleAmmoRecord* pRecord = &g_BattleCurWorkBlock->ammo[itemId - AMMO_ITEM_ID_FIRST];
    u8 id = pRecord->weaponId;
    u8 row;
    u8 i;

    row = defaultRow;

    if (g_GameState.characters[CHARACTER_ID_BILLY].weaponData[0].weaponId == id) {
        row = 0;
    }
    if (g_GameState.characters[CHARACTER_ID_BILLY].weaponData[1].weaponId == id) {
        row = 1;
    }
    if (g_GameState.characters[CHARACTER_ID_BILLY].weaponData[2].weaponId == id) {
        row = 2;
    }
    if (g_GameState.characters[CHARACTER_ID_BILLY].weaponData[3].weaponId == id) {
        row = 3;
    }
    g_GameState.characters[CHARACTER_ID_BILLY].weaponData[row].attack = pRecord->attack;
    g_GameState.characters[CHARACTER_ID_BILLY].weaponData[row].conditionKind = pRecord->conditionKind;
    g_GameState.characters[CHARACTER_ID_BILLY].weaponData[row].chance = pRecord->chance;
    g_GameState.characters[CHARACTER_ID_BILLY].weaponData[row].conditionKind = pRecord->conditionKind;
    g_GameState.characters[CHARACTER_ID_BILLY].extraWeaponIds[row] = itemId;
    g_GameState.gearPartsIds[0x6C + itemId] = pRecord->roundCount;
    g_GameState.characters[CHARACTER_ID_BILLY].extraWeaponIds[row] = itemId;
    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        BattleTableEntry* pBlockSlot = (BattleTableEntry*)(i * sizeof(BattleTableEntry) + (u32)g_BattleCurWorkBlock);

        if (pBlockSlot->characterId == CHARACTER_ID_BILLY) {
            pBlockSlot->weaponData[row].attack = pRecord->attack;
            pBlockSlot->weaponData[row].conditionKind = pRecord->conditionKind;
            pBlockSlot->weaponData[row].chance = pRecord->chance;
            pBlockSlot->weaponData[row].conditionKind = pRecord->conditionKind;
            pBlockSlot->extraWeaponIds[row] = itemId;
        }
    }
}

s32 BattleTryEscape(u8 slot) {
    g_BattleCurWorkBlock->rowIndex = 0;
    if (rand() % BATTLE_PERCENT_ROLL_RANGE < 50) {
        BattleStoreSlotResults();
        return 1;
    }
    return 0;
}

void BattleSetSlotGuard(u8 slot) {
    g_BattleCurWorkBlock->rowIndex = 0;
    g_BattleCurWorkBlock->slots[slot].state.flags |= BATTLE_SLOT_GUARD_FLAG;
    if ((g_BattleCurWorkBlock->slots[slot].state.flags & BATTLE_SLOT_GEAR_STATUS_FLAG) &&
        (g_BattleCurWorkBlock->slots[slot].state.accessoryEffectFlags2 & 0x10)) {
        g_BattleCurWorkBlock->slots[slot].state.activeEffectFlags1 &= 0xFE4F;
        g_BattleCurWorkBlock->slots[slot].activeEffectFlags1 &= 0xEFFF;
    }
    if (g_BattleWorkBlock.actionWork.attackLevel == BATTLE_ATTACK_LEVEL_HYPER) {
        g_BattleCurWorkBlock->messageStringId = 0x3D;
    }
}

void BattleClearSlotGuard(u8 slot) {
    g_BattleCurWorkBlock->slots[slot].state.flags &= ~BATTLE_SLOT_GUARD_FLAG;
}

void BattleSetEtherRowsTargetParty(u8 slot) {
    u16 effect;

    if (g_BattleCurWorkBlock->slots[slot].state.flags & BATTLE_SLOT_GEAR_STATUS_FLAG) {
        effect = g_BattleCurWorkBlock->slots[slot].state.activeEffectFlags2 & BATTLE_GEAR_EFFECT2_PARTY_ETHER;
    } else {
        effect = g_BattleCurWorkBlock->slots[slot].activeEffectFlags4 & BATTLE_EFFECT4_PARTY_ETHER;
    }
    if (effect == 0) {
        return;
    }
    if (g_BattleCurWorkBlock->slots[slot].state.flags & BATTLE_SLOT_GEAR_STATUS_FLAG) {
        ActionRow* pRow = g_BattleCurWorkBlock->gearRows[slot];

        pRow[21].targetFlags = BATTLE_ROW_TARGETS_PARTY;
        pRow[23].targetFlags = BATTLE_ROW_TARGETS_PARTY;
        pRow[24].targetFlags = BATTLE_ROW_TARGETS_PARTY;
        pRow[25].targetFlags = BATTLE_ROW_TARGETS_PARTY;
        pRow[26].targetFlags = BATTLE_ROW_TARGETS_PARTY;
        pRow[27].targetFlags = BATTLE_ROW_TARGETS_PARTY;
        pRow[28].targetFlags = BATTLE_ROW_TARGETS_PARTY;
    } else {
        ActionRow* pRow = g_BattleCurWorkBlock->actorRows[slot];

        pRow[22].targetFlags = BATTLE_ROW_TARGETS_PARTY;
        pRow[24].targetFlags = BATTLE_ROW_TARGETS_PARTY;
        pRow[25].targetFlags = BATTLE_ROW_TARGETS_PARTY;
        pRow[26].targetFlags = BATTLE_ROW_TARGETS_PARTY;
        pRow[27].targetFlags = BATTLE_ROW_TARGETS_PARTY;
        pRow[28].targetFlags = BATTLE_ROW_TARGETS_PARTY;
        pRow[29].targetFlags = BATTLE_ROW_TARGETS_PARTY;
        pRow[30].targetFlags = BATTLE_ROW_TARGETS_PARTY;
        pRow[31].targetFlags = BATTLE_ROW_TARGETS_PARTY;
        pRow[32].targetFlags = BATTLE_ROW_TARGETS_PARTY;
    }
}
void BattleRestoreEtherRowTargets(u8 slot, u8 etherOnly) {
    u16 effect;

    if (etherOnly != 0 && !(g_BattleCurrentRow->actionFlags & BATTLE_ROW_FLAG_ETHER_ACTION)) {
        return;
    }
    if (g_BattleCurWorkBlock->slots[slot].state.flags & BATTLE_SLOT_GEAR_STATUS_FLAG) {
        effect = g_BattleCurWorkBlock->slots[slot].state.activeEffectFlags2 & BATTLE_GEAR_EFFECT2_PARTY_ETHER;
    } else {
        effect = g_BattleCurWorkBlock->slots[slot].activeEffectFlags4 & BATTLE_EFFECT4_PARTY_ETHER;
    }
    if (effect == 0) {
        return;
    }
    if (g_BattleCurWorkBlock->slots[slot].state.flags & BATTLE_SLOT_GEAR_STATUS_FLAG) {
        ActionRow* pRow = g_BattleCurWorkBlock->gearRows[slot];

        pRow[21].targetFlags = BATTLE_ROW_TARGETS_ANY_ONE;
        pRow[23].targetFlags = BATTLE_ROW_TARGETS_ANY_ONE;
        pRow[24].targetFlags = BATTLE_ROW_TARGETS_ANY_ONE;
        pRow[25].targetFlags = BATTLE_ROW_TARGETS_ANY_ONE;
        pRow[26].targetFlags = BATTLE_ROW_TARGETS_ANY_ONE;
        pRow[27].targetFlags = BATTLE_ROW_TARGETS_ANY_ONE;
        pRow[28].targetFlags = BATTLE_ROW_TARGETS_ANY_ONE;
        g_BattleCurWorkBlock->slots[slot].state.activeEffectFlags2 &= ~BATTLE_GEAR_EFFECT2_PARTY_ETHER;
    } else {
        ActionRow* pRow = g_BattleCurWorkBlock->actorRows[slot];

        pRow[22].targetFlags = BATTLE_ROW_TARGETS_ANY_ONE;
        pRow[24].targetFlags = BATTLE_ROW_TARGETS_ANY_ONE;
        pRow[25].targetFlags = BATTLE_ROW_TARGETS_ANY_ONE;
        pRow[26].targetFlags = BATTLE_ROW_TARGETS_ANY_ONE;
        pRow[27].targetFlags = BATTLE_ROW_TARGETS_ANY_ONE;
        pRow[28].targetFlags = BATTLE_ROW_TARGETS_ANY_ONE;
        pRow[29].targetFlags = BATTLE_ROW_TARGETS_ANY_ONE;
        pRow[30].targetFlags = BATTLE_ROW_TARGETS_ANY_ONE;
        pRow[31].targetFlags = BATTLE_ROW_TARGETS_ANY_ONE;
        pRow[32].targetFlags = BATTLE_ROW_TARGETS_ANY_ONE;
        g_BattleCurWorkBlock->slots[slot].activeEffectFlags4 &= ~BATTLE_EFFECT4_PARTY_ETHER;
    }
}

s32 BattleComputePeriodicLosses(u8 slot, u32* pAmounts) {
    BattleTableEntry* pSlot = &g_BattleCurWorkBlock->slots[slot];
    u16 flags1 = pSlot->activeEffectFlags1;
    u16 amount;
    s32 any = 0;

    if (flags1 & 0x8000) {
        return 0;
    }
    if (flags1 & 0x800) {
        amount = pSlot->maxHp / 20;
        *pAmounts = amount;
        any = 1;
    }
    pAmounts++;
    if (pSlot->activeEffectFlags2 & 0x200) {
        amount = pSlot->maxMp / 20;
        *pAmounts = amount;
        any = 1;
    }
    if (pSlot->state.activeEffectFlags1 & 0x200) {
        amount = pSlot->maxMp / 20;
        *pAmounts = amount;
        any = 1;
    }
    pAmounts++;
    *pAmounts = 0;
    if (pSlot->state.activeEffectFlags1 & 0x80) {
        amount = pSlot->state.maxFuel / 50;
        *pAmounts = amount;
        any = 1;
    }
    if (pSlot->state.activeEffectFlags2 & 0x8000) {
        amount = pSlot->state.maxFuel / 50;
        *pAmounts += amount;
        any = 1;
    }
    return any;
}

void BattleResetSlotEffectWords(u8 slot) {
    BattleTableEntry* pSlot;
    u16 flags2;
    s32 characterId;
    u8 i;

    g_BattleCurWorkBlock->rowIndex = 0;
    pSlot = &g_BattleCurWorkBlock->slots[slot];
    flags2 = pSlot->activeEffectFlags2;
    characterId = pSlot->characterId;
    pSlot->activeEffectFlags1 = 0;
    pSlot->activeEffectFlags3 = 0;
    pSlot->activeEffectFlags4 = 0;
    pSlot->activeEffectFlags7 = 0;
    pSlot->activeEffectFlags2 = flags2 & BATTLE_EFFECT2_AUTO_COMMAND;
    if (characterId == CHARACTER_ID_CHUCHU) {
        BattleSetGearHpFromCharacterHp(slot, pSlot);
    }
    if (pSlot->characterId == CHARACTER_ID_BALTHO) {
        for (i = MAX_PARTY_MEMBERS; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
            g_BattleWorkBlock.slots[i].activeEffectFlags2 &= ~0x20;
        }
    }
}
void BattleSpendAmmo(void) {
    u8 rowIndex = g_BattleCurWorkBlock->rowIndex;
    s32 partIndex;

    switch (rowIndex) {
    case 0:
    case 1:
    case 2:
    case 3:
        partIndex = g_BattleActingSlot->extraWeaponIds[0];
        break;
    case 4:
    case 5:
        return;
    case 6:
        partIndex = g_BattleActingSlot->extraWeaponIds[3];
        break;
    case 7:
    case 8:
    case 9:
    case 10:
    case 11:
    case 12:
    case 13:
    case 14:
    case 15:
    case 16:
    case 17:
    case 18:
    case 19:
        partIndex = g_BattleActingSlot->extraWeaponIds[0];
        if (g_GameState.gearPartsIds[0x6C + partIndex]) {
            g_GameState.gearPartsIds[0x6C + partIndex] = g_GameState.gearPartsIds[0x6C + partIndex] + 0xFF;
        }
        partIndex = g_BattleActingSlot->extraWeaponIds[3];
        break;
    default:
        return;
    }
    if (g_GameState.gearPartsIds[0x6C + partIndex]) {
        g_GameState.gearPartsIds[0x6C + partIndex] = g_GameState.gearPartsIds[0x6C + partIndex] + 0xFF;
    }
}

void BattleResetActorStats(void) {
    u8 i;

    for (i = 1; i < MAX_PARTY_MEMBERS; i++) {
        BattleTableEntry* pSlot = (BattleTableEntry*)(i * sizeof(BattleTableEntry) + (u32)g_BattleCurWorkBlock);

        pSlot->hp = BATTLE_STAT_HP_RESET;
        pSlot->maxHp = BATTLE_STAT_HP_RESET;
        pSlot->hit = BATTLE_STAT_HIT_RESET;
        pSlot->evade = BATTLE_STAT_EVADE_RESET;
        pSlot->disabledCommands = BATTLE_DISABLED_COMMANDS_RESET;
        pSlot->state.attackLevelMax = 0;
    }
}

void BattleSetGearHpFromCharacterHp(u8 slot, BattleTableEntry* pSource) {
    BattleTableEntry* pSlot = &g_BattleCurWorkBlock->slots[slot];
    BattleSlotState* pState = &pSlot->state;

    if (pSource->maxHp * BATTLE_ACTOR_HP_SCALE > BATTLE_SCALED_HP_MAX) {
        if (pSource->hp * BATTLE_ACTOR_HP_SCALE > BATTLE_SCALED_HP_MAX) {
            pSlot->state.hp = BATTLE_SCALED_HP_MAX;
        } else {
            pSlot->state.hp = pSource->hp * BATTLE_ACTOR_HP_SCALE;
        }
        // only this store goes through the state pointer ($a3 = p + 0xA4) in retail
        pState->maxHp = BATTLE_SCALED_HP_MAX;
    } else {
        pSlot->state.hp = pSource->hp * BATTLE_ACTOR_HP_SCALE;
        pSlot->state.maxHp = pSource->maxHp * BATTLE_ACTOR_HP_SCALE;
    }
}

void BattleInitItemInventoryAndConditionMasks(void) {
    u_char i;

    for (i = 1; i < 48; i++) {
        g_GameState.itemIDs[i] = i;
        g_GameState.itemQuantities[i] = MAX_ITEM_QUANTITY;
    }
    g_GameState.skillRows[0].commandMask = BATTLE_COMMAND_MASK_ALL;
    *(u16 *)&g_GameState.skillRows[0].characterEtherMask = 0xFF00;
    g_GameState.skillRows[0].gearCommandMask = 0xFFFF;
    *(u16 *)&g_GameState.skillRows[0].gearEtherMask = 0xFE00;
    *(u16 *)&g_GameState.skillRows[0].statusFlags = 0xF000;
    g_GameState.skillRows[0].gaugeMax = BATTLE_GAUGE_MAX;
    g_GameState.skillRows[1].commandMask = 0xFFE0;
    *(u16 *)&g_GameState.skillRows[1].characterEtherMask = 0xFFF0;
    g_GameState.skillRows[1].gearCommandMask = 0xFFFF;
    *(u16 *)&g_GameState.skillRows[1].gearEtherMask = 0xFFF0;
    *(u16 *)&g_GameState.skillRows[1].statusFlags = 0xC000;
    g_GameState.skillRows[1].gaugeMax = BATTLE_GAUGE_MAX;
    g_GameState.skillRows[2].commandMask = 0xFFE0;
    *(u16 *)&g_GameState.skillRows[2].characterEtherMask = 0xFFE0;
    g_GameState.skillRows[2].gearCommandMask = 0xFFFF;
    *(u16 *)&g_GameState.skillRows[2].gearEtherMask = 0xFF00;
    *(u16 *)&g_GameState.skillRows[2].statusFlags = 0x8000;
    g_GameState.skillRows[2].gaugeMax = BATTLE_GAUGE_MAX;
    g_GameState.skillRows[3].commandMask = 0xFFE0;
    *(u16 *)&g_GameState.skillRows[3].characterEtherMask = 0xFFC0;
    g_GameState.skillRows[3].gearCommandMask = 0xFFFF;
    *(u16 *)&g_GameState.skillRows[3].gearEtherMask = 0xFF00;
    *(u16 *)&g_GameState.skillRows[3].statusFlags = 0xF000;
    g_GameState.skillRows[3].gaugeMax = BATTLE_GAUGE_MAX;
    g_GameState.skillRows[4].commandMask = 0xFFC0;
    *(u16 *)&g_GameState.skillRows[4].characterEtherMask = 0xFFC0;
    g_GameState.skillRows[4].gearCommandMask = 0xFFFF;
    *(u16 *)&g_GameState.skillRows[4].gearEtherMask = 0xFC00;
    *(u16 *)&g_GameState.skillRows[4].statusFlags = 0xE000;
    g_GameState.skillRows[4].gaugeMax = BATTLE_GAUGE_MAX;
    g_GameState.skillRows[5].commandMask = 0xFFC0;
    *(u16 *)&g_GameState.skillRows[5].characterEtherMask = 0xF000;
    g_GameState.skillRows[5].gearCommandMask = 0xFFFF;
    *(u16 *)&g_GameState.skillRows[5].gearEtherMask = 0xF000;
    *(u16 *)&g_GameState.skillRows[5].statusFlags = 0x8000;
    g_GameState.skillRows[5].gaugeMax = BATTLE_GAUGE_MAX;
    g_GameState.skillRows[6].commandMask = 0xFFC0;
    *(u16 *)&g_GameState.skillRows[6].characterEtherMask = 0xFF00;
    g_GameState.skillRows[6].gearCommandMask = 0xFFFF;
    *(u16 *)&g_GameState.skillRows[6].gearEtherMask = 0xFF00;
    *(u16 *)&g_GameState.skillRows[6].statusFlags = 0x8000;
    g_GameState.skillRows[6].gaugeMax = BATTLE_GAUGE_MAX;
    g_GameState.skillRows[7].commandMask = 0x0000;
    *(u16 *)&g_GameState.skillRows[7].characterEtherMask = 0xFF00;
    g_GameState.skillRows[7].gearCommandMask = 0x0000;
    *(u16 *)&g_GameState.skillRows[7].gearEtherMask = 0xFF00;
    *(u16 *)&g_GameState.skillRows[7].statusFlags = 0x0000;
    g_GameState.skillRows[7].gaugeMax = BATTLE_GAUGE_MAX;
    g_GameState.skillRows[8].commandMask = 0x0000;
    *(u16 *)&g_GameState.skillRows[8].characterEtherMask = 0xF800;
    g_GameState.skillRows[8].gearCommandMask = 0xFFFF;
    *(u16 *)&g_GameState.skillRows[8].gearEtherMask = 0x0000;
    *(u16 *)&g_GameState.skillRows[8].statusFlags = 0xE000;
    g_GameState.skillRows[8].gaugeMax = BATTLE_GAUGE_MAX;
    g_GameState.skillRows[9].commandMask = 0xFFE0;
    *(u16 *)&g_GameState.skillRows[9].characterEtherMask = 0xFFE0;
    g_GameState.skillRows[9].gearCommandMask = 0xFFFF;
    *(u16 *)&g_GameState.skillRows[9].gearEtherMask = 0xFFE0;
    *(u16 *)&g_GameState.skillRows[9].statusFlags = 0x8000;
    g_GameState.skillRows[9].gaugeMax = BATTLE_GAUGE_MAX;
    g_GameState.skillRows[10].commandMask = 0xFFC0;
    *(u16 *)&g_GameState.skillRows[10].characterEtherMask = 0xFF00;
    g_GameState.skillRows[10].gearCommandMask = 0xFFFF;
    *(u16 *)&g_GameState.skillRows[10].gearEtherMask = 0xFF00;
    *(u16 *)&g_GameState.skillRows[10].statusFlags = 0xC000;
    g_GameState.skillRows[10].gaugeMax = BATTLE_GAUGE_MAX;
}

void BattleBoostAmountByAllyHp(u16* pAmount) {
    u8 count = 0;
    u8 i;
    s32 multiplier;
    u16 flags;
    s32 chance;

    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        BattleTableEntry* pSlot = &((BattleTableEntry*)g_BattleCurWorkBlock)[i];
        BattleSlotState* pState = &pSlot->state;

        if (pSlot->characterId == CHARACTER_ID_FEI) {
            if (g_BattleWorkBlock.slots[i].state.flags & BATTLE_SLOT_GEAR_STATUS_FLAG) {
                if (pState->hp < (pState->maxHp >> 1)) {
                    count++;
                }
                if (pState->hp < (pState->maxHp >> 2)) {
                    count++;
                }
            } else {
                if (pSlot->hp < (pSlot->maxHp >> 1)) {
                    count++;
                }
                if (pSlot->hp < (pSlot->maxHp >> 2)) {
                    count++;
                }
            }
        }
        if (pSlot->characterId == CHARACTER_ID_BALTHO) {
            if (g_BattleWorkBlock.slots[i].state.flags & BATTLE_SLOT_GEAR_STATUS_FLAG) {
                if (pState->hp < (pState->maxHp >> 1)) {
                    count++;
                }
                if (pState->hp < (pState->maxHp >> 2)) {
                    count++;
                }
            } else {
                if (pSlot->hp < (pSlot->maxHp >> 1)) {
                    count++;
                }
                if (pSlot->hp < (pSlot->maxHp >> 2)) {
                    count++;
                }
            }
        }
    }
    if (count != 0) {
        *pAmount += count * (*pAmount >> 1);
    }
    chance = 10;
    flags = g_BattleActingSlot->accessoryEffectFlags5;
    multiplier = (flags & BATTLE_ACCESSORY_SURGE_DOUBLE_FLAG) ? 4 : 3;
    if (flags & BATTLE_ACCESSORY_SURGE_LIKELY_FLAG) {
        chance = 60;
    }
    if (rand() % BATTLE_PERCENT_ROLL_RANGE < chance) {
        *pAmount = (multiplier * *pAmount) >> 1;
    }
}

void BattleSetConditionMessage(u8 kind, u16 flag) {
    switch (kind) {
    case BATTLE_CONDITION_KIND_FLAGS1:
        switch (flag) {
        case 0x2000:
            g_BattleCurWorkBlock->messageStringId = 1;
            break;
        case 0x1000:
            g_BattleCurWorkBlock->messageStringId = 2;
            break;
        case 0x800:
            g_BattleCurWorkBlock->messageStringId = 3;
            break;
        case 0x400:
            g_BattleCurWorkBlock->messageStringId = 4;
            break;
        case 0x200:
            g_BattleCurWorkBlock->messageStringId = 5;
            break;
        case 0x1:
            g_BattleCurWorkBlock->messageStringId = 8;
            break;
        }
        break;
    case BATTLE_CONDITION_KIND_FLAGS2:
        switch (flag) {
        case 0x2000:
            g_BattleCurWorkBlock->messageStringId = 9;
            break;
        case 0x1000:
            g_BattleCurWorkBlock->messageStringId = 0xA;
            break;
        case 0x800:
            g_BattleCurWorkBlock->messageStringId = 0xB;
            break;
        case 0x400:
            g_BattleCurWorkBlock->messageStringId = 0xC;
            break;
        case 0x1:
            g_BattleCurWorkBlock->messageStringId = 0xD;
            break;
        case 0x20:
            g_BattleCurWorkBlock->messageStringId = 7;
            break;
        }
        break;
    case BATTLE_CONDITION_KIND_FLAGS3:
        switch (flag) {
        case 0x8000:
            g_BattleCurWorkBlock->messageStringId = 0xE;
            break;
        case 0x4000:
            g_BattleCurWorkBlock->messageStringId = 0xF;
            break;
        case 0x2000:
            g_BattleCurWorkBlock->messageStringId = 0x10;
            break;
        case 0x1000:
            g_BattleCurWorkBlock->messageStringId = 0x11;
            break;
        case 0x800:
            g_BattleCurWorkBlock->messageStringId = 0x12;
            break;
        case 0x1800:
            g_BattleCurWorkBlock->messageStringId = 0x13;
            break;
        }
        break;
    case BATTLE_CONDITION_KIND_FLAGS4:
        switch (flag) {
        case 0x8000:
            g_BattleCurWorkBlock->messageStringId = 0x15;
            break;
        case 0x4000:
            g_BattleCurWorkBlock->messageStringId = 0x16;
            break;
        case 0x1000:
            g_BattleCurWorkBlock->messageStringId = 0x18;
            break;
        case 0x8:
        case 0x2:
            g_BattleCurWorkBlock->messageStringId = 0x19;
            break;
        case 0x1:
        case 0x4:
            g_BattleCurWorkBlock->messageStringId = 0x1A;
            break;
        }
        break;
    case BATTLE_CONDITION_KIND_FLAGS7:
        switch (flag) {
        case 0x8000:
            g_BattleCurWorkBlock->messageStringId = 0x1B;
            break;
        case 0x4000:
            g_BattleCurWorkBlock->messageStringId = 0x1C;
            break;
        case 0x2000:
            g_BattleCurWorkBlock->messageStringId = 0x1D;
            break;
        case 0x1000:
            g_BattleCurWorkBlock->messageStringId = 0x1E;
            break;
        case 0x400:
            g_BattleCurWorkBlock->messageStringId = 0x1F;
            break;
        case 0x800:
            g_BattleCurWorkBlock->messageStringId = 0x20;
            break;
        case 0x100:
            g_BattleCurWorkBlock->messageStringId = 0x21;
            break;
        case 0x200:
            g_BattleCurWorkBlock->messageStringId = 0x22;
            break;
        }
        break;
    }
}

void BattleRollAutoCommand(u8 slot, u8* pInfo, s16* pStatus) {
    BattleTableEntry* pSlot = &g_BattleWorkBlock.slots[slot];
    u16 mask;
    u8 count;
    u8 bit;

    if (g_BattleWorkBlock.slots[slot].state.flags & BATTLE_SLOT_GEAR_STATUS_FLAG) {
        mask = 1;
    } else {
        if (rand() % BATTLE_PERCENT_ROLL_RANGE < 10 && !(pSlot->disabledCommands & BATTLE_COMMAND_BIT(BATTLE_COMMAND_INDEX_CALL_GEAR)) && *pStatus == 0) {
            *pInfo = BATTLE_AUTO_ACTION_CALL_GEAR;
            return;
        }
        switch (pSlot->characterId) {
        case CHARACTER_ID_BALTHO:
            mask = 0xC3C0;
            count = 0xA;
            break;
        case CHARACTER_ID_BILLY:
            mask = 0xDF80;
            count = 10;
            break;
        case CHARACTER_ID_LICO:
            mask = 0x1000;
            count = 4;
            break;
        case CHARACTER_ID_CHUCHU:
            mask = 0xE000;
            count = 3;
            break;
        case CHARACTER_ID_FEI:
        case CHARACTER_ID_MARIA:
            mask = 0xC000;
            count = 2;
            break;
        case CHARACTER_ID_SHITAN:
        case CHARACTER_ID_SHITAN2:
            mask = 0xBFE0;
            count = 11;
            break;
        case CHARACTER_ID_ELLY:
        case CHARACTER_ID_EMERADA:
        case CHARACTER_ID_EMERADA2:
            mask = 0xF000;
            count = 4;
            break;
        }
        if (rand() % BATTLE_PERCENT_ROLL_RANGE < 25 && !(pSlot->disabledCommands & BATTLE_COMMAND_BIT(BATTLE_COMMAND_INDEX_ABILITY))) {
            *pInfo = BATTLE_AUTO_ACTION_ABILITY;
            bit = rand() % count;
            if (g_GameState.skillRows[pSlot->characterId].characterEtherMask & ((0x8000 >> bit) & mask)) {
                pInfo[1] = bit;
                return;
            }
        }
        if (pSlot->characterId == CHARACTER_ID_MARIA) {
            *pInfo = 0;
            pInfo[1] = 0;
            return;
        }
        mask = 1;
    }
    *pInfo = mask;
    if (rand() % BATTLE_PERCENT_ROLL_RANGE < 80) {
        if (rand() % BATTLE_PERCENT_ROLL_RANGE >= 60) {
            pInfo[1] = mask;
        } else {
            pInfo[1] = 0;
        }
    } else {
        pInfo[1] = 2;
    }
}
void BattleComputeGearHealAmount(void) {
    g_BattleCurWorkBlock->slotStates[g_BattleCurSlotIndex] = BATTLE_SLOT_STATE_HP_HEAL;
    g_BattleCurWorkBlock->slotAmounts[g_BattleCurSlotIndex] =
        (u32)(g_BattleCurrentRow->power * g_BattleCurSlotState->maxHp) / 20;
}
void BattleStoreSlotResults(void) {
    BattleTableEntry* p;
    BattleSlotState* pState;
    GameCharacter* pChar;
    GameGear* pGear;
    s32 gearId;
    u32 frame[2]; // cc1 reserves retail's 8-byte empty stack frame only for a local it can size
    u8 i;
    u8 j;

    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (g_BattleWorkBlock.characterIds[i] == BATTLE_SLOT_CHARACTER_NONE) {
            continue;
        }
        p = &g_BattleWorkBlock.slots[i];
        pState = (BattleSlotState*)((u8*)&g_BattleWorkBlock.slots[i] + 0xA4);
        pChar = &g_GameState.characters[p->characterId];
        pGear = &g_GameState.gears[p->gearId];
        if (p->characterId == CHARACTER_ID_CHUCHU && (g_BattleWorkBlock.slots[i].state.flags & BATTLE_SLOT_GEAR_STATUS_FLAG)) {
            p->hp = (pState->hp + 1) / BATTLE_ACTOR_HP_SCALE;
            if (p->hp == 0) {
                p->hp = 1;
            }
        }
        pChar->hp = p->hp;
        pChar->mp = p->mp;
        if (pChar->hp > pChar->maxHp) {
            pChar->hp = pChar->maxHp;
        }
        if (pChar->mp > pChar->maxMp) {
            pChar->mp = pChar->maxMp;
        }
        for (j = 0; j < BATTLE_ROW_USE_COUNT_ROWS; j++) {
            pChar->rowUseCounts[j] = p->rowUseCounts[j];
        }
        pChar->exactKillCount = p->exactKillCount;
        if (p->activeEffectFlags1 & 0xC000) {
            pChar->hp = 1;
        }
        gearId = p->gearId;
        if (gearId < 0) {
            continue;
        }
        // gear id 7 is not a gear and 17 and up are out of range: only a real gear's record is copied
        if (gearId >= 7) {
            if (gearId >= 17) {
                continue;
            }
            if (gearId <= 7) {
                continue;
            }
        }
        pGear->hp = pState->hp;
        pGear->fuel = pState->fuel;
        if (pGear->hp > pGear->maxHp) {
            pGear->hp = pGear->maxHp;
        }
        if (pGear->fuel > pGear->maxFuel) {
            pGear->fuel = pGear->maxFuel;
        }
        if (pState->activeEffectFlags1 & 0x8000) {
            pGear->hp = pGear->maxHp / 10;
        }
    }
}

// The state base (+0xA4) and the condition byte inside it (+0xA4 again) are formed
// from the slot table base before the slot stride is added, as retail does; the
// typed `&g_BattleWorkBlock.slots[slot].state` / `.state.unkA4` spellings derive the
// second one from the first and lose two registers (94.69%).
u8 BattleGetActorActionConditionMask(u8 slot) {
    BattleTableEntry* pEntry = &g_BattleWorkBlock.slots[slot];
    BattleSlotState* pState = &g_BattleWorkBlock.slots[slot].state;
    u8* pAttackLevel = (u8*)&g_BattleWorkBlock.slots[slot] + 0x148;
    s32 attackFlag = pState->activeEffectFlags1 & 0x400;
    u8 mask = attackFlag != 0;

    if (pState->hp < ((u32)pState->maxHp >> 3)) {
        if (!(pEntry->affinityFlags & 1)) {
            mask |= BATTLE_ACTION_CONDITION_LOW_HP;
        }
    }
    if (*pAttackLevel == BATTLE_ATTACK_LEVEL_HYPER) {
        mask |= 4;
    }
    return mask;
}
void BattleStartSlotHyperMode(u8 slot) {
    g_BattleWorkBlock.slots[slot].state.attackLevel = BATTLE_ATTACK_LEVEL_HYPER;
    g_BattleWorkBlock.slots[slot].state.conditionTimers[BATTLE_CONDITION_TIMER_HYPER] = BATTLE_HYPER_TURNS;
    g_GameState.skillRows[0].statusFlags |= 0x4000;
}
