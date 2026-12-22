#include "common.h"
#include "battle/actor.h"
#include "main/game.h"

// The battle work block's per-actor gear action-row table: 0x2A rows of 0x28 bytes
// per actor at +0x2228.
#define BATTLE_GEAR_ROW_TABLE 0x2228
// The action work record the current action is built in, inside the block's work area.
#define BATTLE_ACTION_WORK_TABLE 0x5F24

extern BattleWorkBlock* g_BattleCurWorkBlock;
extern BattleTableEntry g_BattleWorkBlock[];

extern int rand(void);
extern void BattleStoreSlotResults(void);

extern BattleRow* g_BattleCurrentRow;
extern u8 g_BattleGearAttackLevel;

// The stats BattleResetActorStats gives a slot.
#define BATTLE_STAT_HP_RESET 100
#define BATTLE_STAT_HIT_RESET 20
#define BATTLE_STAT_EVADE_RESET 15

// The commandMask of a character who has every one of the 13 learnable command rows.
#define BATTLE_COMMAND_MASK_ALL 0xFFF8
extern u8 g_BattleSlotStateFlags[][0x170];
extern BattleTableEntry* g_BattleActingSlot;
extern void BattleSetGearHpFromCharacterHp(u8 slot, BattleTableEntry* pSource);
extern u8 g_BattleCurSlotIndex;
extern u8* g_BattleCurSlotState;
extern u8 g_BattleActorCharIds[];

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
// BattleRow.chanceBonus (+0x14 of the row) plus BattleTableEntry.ether (+0x5B), clamped
// at 100.
s32 BattleGetEtherSuccessPercent(u8 slot, u8 row) {
    s32 rowsOffset = slot * 0x5F0 + 0x1058;
    u8* pRow = (u8*)rowsOffset + (u32)g_BattleCurWorkBlock;
    u8* pSlot;
    u8 percent;

    pRow = pRow + row * 0x28;
    pSlot = (u8*)(slot * 0x170) + (u32)g_BattleCurWorkBlock;
    percent = pRow[0x14] + pSlot[0x5B];
    if (percent > 0x64) {
        percent = 0x64;
    }
    return percent;
}

// The action work record the battle loop reads back at +0x5F24 of the battle work
// block: the figures the gear command panel shows for the acting slot.
typedef struct {
    /* 0x00 */ u16 rowCosts[15]; // the fuel each of the actor's gear action rows costs
    /* 0x1E */ u16 attackAmount; // the slot's attack figure: two stats times the weapon's attack
    /* 0x20 */ u8 unk20[4];
    /* 0x24 */ u16 flags; // the state's active effect bits and the low-hp/evade conditions
    /* 0x26 */ u16 chargeAmount; // fuel the charge command restores: more at each attack level, tenfold in hyper mode
    /* 0x28 */ u8 attackLevel;
    /* 0x29 */ u8 agility; // the slot state's
    /* 0x2A */ u8 defensePenaltyPercent; // the slot state's
    /* 0x2B */ u8 unk2B;
    /* 0x2C */ u8 boosterActive;
    /* 0x2D */ u8 unk2D;
    /* 0x2E */ u16 hyperModeChance; // percent
} BattleActionWork; // Size: 0x30

// Builds the acting slot's gear action record at BATTLE_ACTION_WORK_TABLE and rolls hyper mode.
// The chance is (tenths of the gear's hp lost) * (5 + hyperChanceBonus) percent, at most 99, for a
// level 50 pilot; at attack level 3 a successful roll starts three turns of it (condition timer 7).
// The else arm's `hyperModeChance++` reads it uninitialised, as retail does.
// The lines printing g_BattleWorkBlock+354 / +50 against D_800CCE4A / D_800CCD1A link to the
// same bytes.
void BattleBuildGearActionWork(u8 slot) {
    BattleTableEntry* pEntry = &g_BattleWorkBlock[slot];
    BattleSlotState* pState = (BattleSlotState*)((u8*)&g_BattleWorkBlock[slot] + 0xA4);
    u8* pAttackLevel = (u8*)&g_BattleWorkBlock[slot] + 0x148;
    BattleRow* pGearRow =
        (BattleRow*)(slot * BATTLE_GEAR_ROW_STRIDE + BATTLE_GEAR_ROW_TABLE + (u32)g_BattleWorkBlock);
    BattleActionWork* pWork = (BattleActionWork*)((u8*)g_BattleWorkBlock + BATTLE_ACTION_WORK_TABLE);
    u_char i;
    u8 hyperModeChance;

    for (i = 0; i < 15; i++) {
        pWork->rowCosts[i] = pGearRow->fuelCost;
        pGearRow++;
    }
    if (pState->statBonuses[7] != 0) {
        pWork->chargeAmount = pState->statBonuses[7] * pWork->rowCosts[0];
    } else {
        pWork->chargeAmount = 0x1E;
    }
    switch (*pAttackLevel) {
    case 1:
    case 2:
    case 3:
        pWork->chargeAmount += *pAttackLevel * 20;
        break;
    case 4:
        pWork->chargeAmount = pWork->chargeAmount * 10;
        break;
    }
    pWork->attackAmount = pState->engineOutput * pState->attack;
    pWork->attackAmount += pState->weaponData[0].attack;
    if (pEntry->characterId == 4) {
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
    if ((g_GameState.unk22B6 & 0x4000) == 0) {
        hyperModeChance = 0;
    }
    if (pEntry->level < 50) {
        hyperModeChance = 0;
    }
    if (pEntry->gearId == 3) {
        hyperModeChance = 0;
    }
    if (pEntry->gearId == 0xF) {
        hyperModeChance = 0x63;
    }
    if (hyperModeChance > 0x63) {
        hyperModeChance = 0x63;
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
    if (*pAttackLevel == 4) {
        pWork->attackLevel = 4;
        if (--g_BattleWorkBlock[slot].state.conditionTimers[7] == 0) {
            pState->activeEffectFlags2 &= 0xBFFF;
            *pAttackLevel = 0;
            pEntry->hyperChanceBonus = 0;
        }
    } else {
        pWork->attackLevel = *pAttackLevel;
        if (*pAttackLevel == 3 && (g_GameState.unk22B6 & 0x4000) != 0) {
            if (rand() % 100 < hyperModeChance) {
                pState->activeEffectFlags2 |= 0x4000;
                g_BattleWorkBlock[slot].state.conditionTimers[7] = 3;
                if (g_BattleWorkBlock[slot].accessoryEffectFlags5 & 0x40) {
                    g_BattleWorkBlock[slot].state.conditionTimers[7] = 6;
                }
                (*pAttackLevel)++;
            }
        }
    }
}







u8 BattleGetGameCharacterField5(u8 characterId) {
    return g_GameState.characters[characterId].slots[0].unk5;
}

// One 0x10-byte record the battle work block keeps at +0x5818, one per slot,
// holding the slot's character id at +0x6 (the same position the party list in
// g_GameState.characters[4] keeps it).
typedef struct {
    /* 0x0 */ u8 unk0[6];
    /* 0x6 */ u8 characterId;
    /* 0x7 */ u8 unk7[9];
} BattleAmmoRecord; // Size: 0x10

// The battle work block's working copy of the party list, one record per slot at
// +0x5818.
typedef struct {
    /* 0x0000 */ u8 unk0000[0x5818];
    /* 0x5818 */ BattleAmmoRecord party[BATTLE_SLOT_COUNT];
} BattleAmmoTableView;

s32 BattleIsAmmoForEquippedWeapon(u8 recordIndex) {
    BattleAmmoRecord* pRecord = &((BattleAmmoTableView*)g_BattleCurWorkBlock)->party[recordIndex];
    u8 id = pRecord->characterId;

    s32 found;

    if (g_GameState.characters[4].slots[0].characterId == id) {
        found = TRUE;
    } else if (g_GameState.characters[4].slots[1].characterId == id) {
        found = TRUE;
    } else if (g_GameState.characters[4].slots[2].characterId == id) {
        found = TRUE;
    } else {
        found = g_GameState.characters[4].slots[3].characterId == id;
    }
    return found;
}

// Fills battle party slot record `row` of g_GameState.characters[4] (the party the battle
// is fought with) from the work block's own copy at +0x54F8, then copies the same three
// condition bytes into every block slot whose character is 4 (the four-weapon character),
// which is what gives that character's guns their conditions.
// Load-bearing shapes, all measured: the store addresses must be written as MEMBERS of the
// g_GameState struct (`characters[4].slots[row].attack`), which is what lets gcc hand maspsx
// the `sym+const(reg)` operand that becomes retail's `lui $at / addu $at,$at,$reg / sb
// %lo(sym+const)($at)`; a `((u8*)&g_GameState)[N]` spelling CSEs one base register and is
// 76.74%. The pRecord offset in `recordOffset` is its own statement or gcc moves the 0x54F8 addend onto the
// block pointer (`addiu` on the wrong register), and `pBlockSlot` is spelled index-first or the `addu`
// operands swap.
void BattleLoadAmmo(u8 recordIndex, u8 defaultRow) {
    s32 recordOffset;
    u8* pRecord;
    u8 id;
    u8 row;
    u8 i;

    recordOffset = recordIndex * 0x10 + 0x54F8;
    pRecord = (u8*)recordOffset + (u32)g_BattleCurWorkBlock;
    id = pRecord[6];
    row = defaultRow;

    if (g_GameState.characters[4].slots[0].characterId == id) {
        row = 0;
    }
    if (g_GameState.characters[4].slots[1].characterId == id) {
        row = 1;
    }
    if (g_GameState.characters[4].slots[2].characterId == id) {
        row = 2;
    }
    if (g_GameState.characters[4].slots[3].characterId == id) {
        row = 3;
    }
    g_GameState.characters[4].slots[row].attack = pRecord[0xC];
    g_GameState.characters[4].slots[row].conditionKind = pRecord[0xB];
    g_GameState.characters[4].slots[row].chance = pRecord[0xA];
    g_GameState.characters[4].slots[row].conditionKind = pRecord[0xB];
    g_GameState.characters[4].extraWeaponIds[row] = recordIndex;
    g_GameState.gearPartsIds[0x6C + recordIndex] = pRecord[3];
    g_GameState.characters[4].extraWeaponIds[row] = recordIndex;
    for (i = 0; i < 3; i++) {
        BattleTableEntry* pBlockSlot = (BattleTableEntry*)(i * 0x170 + (u32)g_BattleCurWorkBlock);

        if (pBlockSlot->characterId == 4) {
            GameCharacterSlot* pSlot = (GameCharacterSlot*)((u8*)pBlockSlot + row * 8);

            pSlot->attack = pRecord[0xC];
            pSlot->conditionKind = pRecord[0xB];
            pSlot->chance = pRecord[0xA];
            pSlot->conditionKind = pRecord[0xB];
            pBlockSlot->extraWeaponIds[row] = recordIndex;
        }
    }
}


s32 BattleTryEscape(void) {
    g_BattleCurWorkBlock->rowIndex = 0;
    if (rand() % 100 < 50) {
        BattleStoreSlotResults();
        return 1;
    }
    return 0;
}

void BattleSetSlotGuard(u8 slot) {
    g_BattleCurWorkBlock->rowIndex = 0;
    g_BattleCurWorkBlock->slots[slot].state.flags |= 1;
    if ((g_BattleCurWorkBlock->slots[slot].state.flags & BATTLE_SLOT_GEAR_STATUS_FLAG) &&
        (g_BattleCurWorkBlock->slots[slot].state.accessoryEffectFlags2 & 0x10)) {
        g_BattleCurWorkBlock->slots[slot].state.activeEffectFlags1 &= 0xFE4F;
        g_BattleCurWorkBlock->slots[slot].activeEffectFlags1 &= 0xEFFF;
    }
    if (g_BattleGearAttackLevel == 4) {
        g_BattleCurWorkBlock->messageStringId = 0x3D;
    }
}

void BattleClearSlotGuard(u8 slot) {
    g_BattleCurWorkBlock->slots[slot].state.flags &= ~1;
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
        BattleRow* pRow = g_BattleCurWorkBlock->gearRows[slot];

        pRow[21].targetFlags = BATTLE_ROW_TARGETS_PARTY;
        pRow[23].targetFlags = BATTLE_ROW_TARGETS_PARTY;
        pRow[24].targetFlags = BATTLE_ROW_TARGETS_PARTY;
        pRow[25].targetFlags = BATTLE_ROW_TARGETS_PARTY;
        pRow[26].targetFlags = BATTLE_ROW_TARGETS_PARTY;
        pRow[27].targetFlags = BATTLE_ROW_TARGETS_PARTY;
        pRow[28].targetFlags = BATTLE_ROW_TARGETS_PARTY;
    } else {
        BattleRow* pRow = g_BattleCurWorkBlock->actorRows[slot];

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
        BattleRow* pRow = g_BattleCurWorkBlock->gearRows[slot];

        pRow[21].targetFlags = BATTLE_ROW_TARGETS_ANY_ONE;
        pRow[23].targetFlags = BATTLE_ROW_TARGETS_ANY_ONE;
        pRow[24].targetFlags = BATTLE_ROW_TARGETS_ANY_ONE;
        pRow[25].targetFlags = BATTLE_ROW_TARGETS_ANY_ONE;
        pRow[26].targetFlags = BATTLE_ROW_TARGETS_ANY_ONE;
        pRow[27].targetFlags = BATTLE_ROW_TARGETS_ANY_ONE;
        pRow[28].targetFlags = BATTLE_ROW_TARGETS_ANY_ONE;
        g_BattleCurWorkBlock->slots[slot].state.activeEffectFlags2 &= ~BATTLE_GEAR_EFFECT2_PARTY_ETHER;
    } else {
        BattleRow* pRow = g_BattleCurWorkBlock->actorRows[slot];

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

// Retail's own symbol for the flag word this clears is D_800CCD68, which is
// g_BattleWorkBlock + 0x80, i.e. the table's activeEffectFlags2; only the addend of
// the relocation differs. The typed access is what keeps the address a symbol plus
// the index register (the byte-pointer spelling makes gcc hoist the base out of the
// loop and costs the function an instruction).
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
    if (characterId == 7) {
        BattleSetGearHpFromCharacterHp(slot, pSlot);
    }
    if (pSlot->characterId == 3) {
        for (i = MAX_PARTY_MEMBERS; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
            g_BattleWorkBlock[i].activeEffectFlags2 &= ~0x20;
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
    g_GameState.conditionRows[0].commandMask = BATTLE_COMMAND_MASK_ALL;
    *(u16 *)&g_GameState.conditionRows[0].characterConditionMask = 0xFF00;
    g_GameState.conditionRows[0].gearCommandMask = 0xFFFF;
    *(u16 *)&g_GameState.conditionRows[0].gearConditionMask = 0xFE00;
    *(u16 *)&g_GameState.conditionRows[0].statusFlags = 0xF000;
    g_GameState.conditionRows[0].unk1B = 7;
    g_GameState.conditionRows[1].commandMask = 0xFFE0;
    *(u16 *)&g_GameState.conditionRows[1].characterConditionMask = 0xFFF0;
    g_GameState.conditionRows[1].gearCommandMask = 0xFFFF;
    *(u16 *)&g_GameState.conditionRows[1].gearConditionMask = 0xFFF0;
    *(u16 *)&g_GameState.conditionRows[1].statusFlags = 0xC000;
    g_GameState.conditionRows[1].unk1B = 7;
    g_GameState.conditionRows[2].commandMask = 0xFFE0;
    *(u16 *)&g_GameState.conditionRows[2].characterConditionMask = 0xFFE0;
    g_GameState.conditionRows[2].gearCommandMask = 0xFFFF;
    *(u16 *)&g_GameState.conditionRows[2].gearConditionMask = 0xFF00;
    *(u16 *)&g_GameState.conditionRows[2].statusFlags = 0x8000;
    g_GameState.conditionRows[2].unk1B = 7;
    g_GameState.conditionRows[3].commandMask = 0xFFE0;
    *(u16 *)&g_GameState.conditionRows[3].characterConditionMask = 0xFFC0;
    g_GameState.conditionRows[3].gearCommandMask = 0xFFFF;
    *(u16 *)&g_GameState.conditionRows[3].gearConditionMask = 0xFF00;
    *(u16 *)&g_GameState.conditionRows[3].statusFlags = 0xF000;
    g_GameState.conditionRows[3].unk1B = 7;
    g_GameState.conditionRows[4].commandMask = 0xFFC0;
    *(u16 *)&g_GameState.conditionRows[4].characterConditionMask = 0xFFC0;
    g_GameState.conditionRows[4].gearCommandMask = 0xFFFF;
    *(u16 *)&g_GameState.conditionRows[4].gearConditionMask = 0xFC00;
    *(u16 *)&g_GameState.conditionRows[4].statusFlags = 0xE000;
    g_GameState.conditionRows[4].unk1B = 7;
    g_GameState.conditionRows[5].commandMask = 0xFFC0;
    *(u16 *)&g_GameState.conditionRows[5].characterConditionMask = 0xF000;
    g_GameState.conditionRows[5].gearCommandMask = 0xFFFF;
    *(u16 *)&g_GameState.conditionRows[5].gearConditionMask = 0xF000;
    *(u16 *)&g_GameState.conditionRows[5].statusFlags = 0x8000;
    g_GameState.conditionRows[5].unk1B = 7;
    g_GameState.conditionRows[6].commandMask = 0xFFC0;
    *(u16 *)&g_GameState.conditionRows[6].characterConditionMask = 0xFF00;
    g_GameState.conditionRows[6].gearCommandMask = 0xFFFF;
    *(u16 *)&g_GameState.conditionRows[6].gearConditionMask = 0xFF00;
    *(u16 *)&g_GameState.conditionRows[6].statusFlags = 0x8000;
    g_GameState.conditionRows[6].unk1B = 7;
    g_GameState.conditionRows[7].commandMask = 0x0000;
    *(u16 *)&g_GameState.conditionRows[7].characterConditionMask = 0xFF00;
    g_GameState.conditionRows[7].gearCommandMask = 0x0000;
    *(u16 *)&g_GameState.conditionRows[7].gearConditionMask = 0xFF00;
    *(u16 *)&g_GameState.conditionRows[7].statusFlags = 0x0000;
    g_GameState.conditionRows[7].unk1B = 7;
    g_GameState.conditionRows[8].commandMask = 0x0000;
    *(u16 *)&g_GameState.conditionRows[8].characterConditionMask = 0xF800;
    g_GameState.conditionRows[8].gearCommandMask = 0xFFFF;
    *(u16 *)&g_GameState.conditionRows[8].gearConditionMask = 0x0000;
    *(u16 *)&g_GameState.conditionRows[8].statusFlags = 0xE000;
    g_GameState.conditionRows[8].unk1B = 7;
    g_GameState.conditionRows[9].commandMask = 0xFFE0;
    *(u16 *)&g_GameState.conditionRows[9].characterConditionMask = 0xFFE0;
    g_GameState.conditionRows[9].gearCommandMask = 0xFFFF;
    *(u16 *)&g_GameState.conditionRows[9].gearConditionMask = 0xFFE0;
    *(u16 *)&g_GameState.conditionRows[9].statusFlags = 0x8000;
    g_GameState.conditionRows[9].unk1B = 7;
    g_GameState.conditionRows[10].commandMask = 0xFFC0;
    *(u16 *)&g_GameState.conditionRows[10].characterConditionMask = 0xFF00;
    g_GameState.conditionRows[10].gearCommandMask = 0xFFFF;
    *(u16 *)&g_GameState.conditionRows[10].gearConditionMask = 0xFF00;
    *(u16 *)&g_GameState.conditionRows[10].statusFlags = 0xC000;
    g_GameState.conditionRows[10].unk1B = 7;
}

void BattleBoostAmountByAllyHp(u16* pAmount) {
    u8 count = 0;
    u8 i;
    s32 multiplier;
    u16 flags;
    s32 chance;

    for (i = 0; i < 3; i++) {
        BattleTableEntry* pSlot = &((BattleTableEntry*)g_BattleCurWorkBlock)[i];
        BattleSlotState* pState = &pSlot->state;

        if (pSlot->characterId == 0) {
            if (g_BattleSlotStateFlags[i][0] & BATTLE_SLOT_GEAR_STATUS_FLAG) {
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
        if (pSlot->characterId == 3) {
            if (g_BattleSlotStateFlags[i][0] & BATTLE_SLOT_GEAR_STATUS_FLAG) {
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
    chance = 0xA;
    flags = g_BattleActingSlot->accessoryEffectFlags5;
    multiplier = (flags & 0x400) ? 4 : 3;
    if (flags & 0x200) {
        chance = 0x3C;
    }
    if (rand() % 100 < chance) {
        *pAmount = (multiplier * *pAmount) >> 1;
    }
}













void BattleSetConditionMessage(u8 kind, u16 flag) {
    switch (kind) {
    case 0:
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
    case 2:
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
    case 5:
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
    case 7:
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
    case 9:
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
    BattleTableEntry* pSlot = &g_BattleWorkBlock[slot];
    u16 mask;
    u8 count;
    u8 bit;

    if (g_BattleSlotStateFlags[slot][0] & BATTLE_SLOT_GEAR_STATUS_FLAG) {
        mask = 1;
    } else {
        if (rand() % BATTLE_PERCENT_ROLL_RANGE < 10 && !(pSlot->disabledCommands & 0x100) && *pStatus == 0) {
            *pInfo = 4;
            return;
        }
        switch (pSlot->characterId) {
        case 3:
            mask = 0xC3C0;
            count = 0xA;
            break;
        case 4:
            mask = 0xDF80;
            count = 10;
            break;
        case 5:
            mask = 0x1000;
            count = 4;
            break;
        case 7:
            mask = 0xE000;
            count = 3;
            break;
        case 0:
        case 8:
            mask = 0xC000;
            count = 2;
            break;
        case 2:
        case 9:
            mask = 0xBFE0;
            count = 11;
            break;
        case 1:
        case 6:
        case 10:
            mask = 0xF000;
            count = 4;
            break;
        }
        if (rand() % BATTLE_PERCENT_ROLL_RANGE < 25 && !(pSlot->disabledCommands & 0x20)) {
            *pInfo = 2;
            bit = rand() % count;
            if (g_GameState.conditionRows[pSlot->characterId].characterConditionMask & ((0x8000 >> bit) & mask)) {
                pInfo[1] = bit;
                return;
            }
        }
        if (pSlot->characterId == 8) {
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
    g_BattleCurWorkBlock->slotStates[g_BattleCurSlotIndex] = 2;
    g_BattleCurWorkBlock->slotAmounts[g_BattleCurSlotIndex] =
        (u32)(g_BattleCurrentRow->power * ((BattleSlotState*)g_BattleCurSlotState)->maxHp) / 20;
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
        if (g_BattleActorCharIds[i] == BATTLE_SLOT_CHARACTER_NONE) {
            continue;
        }
        p = &g_BattleWorkBlock[i];
        pState = (BattleSlotState*)((u8*)&g_BattleWorkBlock[i] + 0xA4);
        pChar = &g_GameState.characters[p->characterId];
        pGear = &g_GameState.gears[p->gearId];
        if (p->characterId == 7 && (g_BattleSlotStateFlags[i][0] & BATTLE_SLOT_GEAR_STATUS_FLAG)) {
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
        for (j = 0; j < BATTLE_STAT_WEIGHT_COUNT; j++) {
            pChar->statWeights[j] = p->statWeights[j];
        }
        pChar->actionCount = p->exactKillCount;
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
// typed `&g_BattleWorkBlock[slot].state` / `.state.unkA4` spellings derive the
// second one from the first and lose two registers (94.69%).
u8 BattleGetActorActionConditionMask(u8 slot) {
    BattleTableEntry* pEntry = &g_BattleWorkBlock[slot];
    BattleSlotState* pState = (BattleSlotState*)((u8*)&g_BattleWorkBlock[slot] + 0xA4);
    u8* pAttackLevel = (u8*)&g_BattleWorkBlock[slot] + 0x148;
    s32 attackFlag = pState->activeEffectFlags1 & 0x400;
    u8 mask = attackFlag != 0;

    if (pState->hp < ((u32)pState->maxHp >> 3)) {
        if (!(pEntry->affinityFlags & 1)) {
            mask |= BATTLE_ACTION_CONDITION_LOW_HP;
        }
    }
    if (*pAttackLevel == 4) {
        mask |= 4;
    }
    return mask;
}
void BattleStartSlotHyperMode(u8 slot) {
    g_BattleWorkBlock[slot].state.attackLevel = 4;
    g_BattleWorkBlock[slot].state.conditionTimers[7] = 3;
    g_GameState.conditionRows[0].statusFlags |= 0x4000;
}
