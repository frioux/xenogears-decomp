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
extern void func_8009BE0C(void);

extern BattleRow* g_BattleCurrentRow;
extern u8 g_BattleCommandCharIndex;

// The evade and hit percents BattleResetActorStats puts a slot's stats back to.
#define BATTLE_STAT_EVADE_RESET 20
#define BATTLE_STAT_HIT_RESET 15

// The commandMask of a character who has every one of the 13 learnable command rows.
#define BATTLE_COMMAND_MASK_ALL 0xFFF8
extern u8 g_BattleSlotConditions[][0x170];
extern BattleTableEntry* g_BattleActingSlot;
extern void BattleSetActorScaledHp(u8 arg0, BattleTableEntry* pArg);
extern u8 g_BattleCurSlotIndex;
extern u8* g_BattleCurSlotState;
extern u8 g_BattleActorCharIds[];

s32 BattleGetActorConditionCode(u8 arg0) {
    BattleTableEntry* p = &g_BattleCurWorkBlock->slots[arg0];
    u16 f7C = p->activeEffectFlags1;
    u16 f80;

    if (f7C & 0x4000) {
        return 8;
    }
    if (f7C & 0x8000) {
        return 1;
    }
    if (f7C & 0x2000) {
        return 2;
    }
    f80 = p->activeEffectFlags2;
    if (f80 & 0x1000) {
        return 3;
    }
    if (f80 & 0x2000) {
        return 4;
    }
    if (f7C & 0x800) {
        return 5;
    }
    if (f7C & 0x1000) {
        return 6;
    }
    if (f7C & 0x2) {
        return 3;
    }
    if ((p->activeEffectFlags3 | p->accessoryEffectFlags3) & 0x8000) {
        return 7;
    }
    return p->hp < (p->maxHp >> 3) ? 5 : 0;
}
u16 FieldScriptClearAnimationOverrideIfFlag16(u8 arg0) {
    BattleTableEntry* p = &g_BattleCurWorkBlock->slots[arg0];
    u16 f7C = p->activeEffectFlags1;
    u16 ret = 0;
    u16 f;

    if (f7C & 0x8000) {
        return 0;
    }
    f = p->activeEffectFlags2;
    if (f & 0x1000) {
        ret |= 0x8000;
    }
    if (f & 0x2000) {
        ret |= 0x4000;
    }
    if (f7C & 0x800) {
        ret |= 0x2000;
    }
    f = p->activeEffectFlags7 | p->accessoryEffectFlags7;
    if (f & 0xF00) {
        ret |= (f & 0xF00) >> 3;
    }
    if (f & 0xF000) {
        ret |= (f & 0xF000) >> 3;
    }
    return ret;
}
// BattleRow.chanceBonus (+0x14 of the row) plus BattleTableEntry.ether (+0x5B), clamped
// at 100.
s32 func_8009A258(u8 arg0, u8 arg1) {
    s32 off = arg0 * 0x5F0 + 0x1058;
    u8* p = (u8*)off + (u32)g_BattleCurWorkBlock;
    u8* q;
    u8 value;

    p = p + arg1 * 0x28;
    q = (u8*)(arg0 * 0x170) + (u32)g_BattleCurWorkBlock;
    value = p[0x14] + q[0x5B];
    if (value > 0x64) {
        value = 0x64;
    }
    return value;
}

// The action work record the battle loop reads back at +0x5F24 of the battle work
// block: what the acting slot's action costs, hits for and deals.
typedef struct {
    /* 0x00 */ u16 rowCosts[15]; // the commandPoints cost of each of the actor's gear action rows
    /* 0x1E */ u16 attackAmount; // the slot's attack figure: two stats times the weapon's attack
    /* 0x20 */ u8 unk20[4];
    /* 0x24 */ u16 flags; // the state's active effect bits and the low-hp/evade conditions
    /* 0x26 */ u16 cost; // the action's cost, scaled by the state code it starts from
    /* 0x28 */ u8 stateCode; // the slot state code the action started from
    /* 0x29 */ u8 unk29; // the slot state's agility
    /* 0x2A */ u8 unk2A; // the slot state's penaltyPercent
    /* 0x2B */ u8 unk2B;
    /* 0x2C */ u8 unk2C;
    /* 0x2D */ u8 unk2D;
    /* 0x2E */ u16 amount; // what the action deals
} BattleActionWork; // Size: 0x30

// Builds the acting slot's gear action record at BATTLE_ACTION_WORK_TABLE: row costs, the
// state-scaled cost, the attack figure, the deal amount and the flag word, and may start
// condition timer 7. The else arm's `amount++` reads `amount` uninitialised, as retail does.
// The lines printing g_BattleWorkBlock+354 / +50 against D_800CCE4A / D_800CCD1A link to the
// same bytes.
void func_8009A2D4(u8 arg0) {
    BattleTableEntry* pEntry = &g_BattleWorkBlock[arg0];
    BattleSlotState* pState = (BattleSlotState*)((u8*)&g_BattleWorkBlock[arg0] + 0xA4);
    u8* pCondition = (u8*)&g_BattleWorkBlock[arg0] + 0x148;
    BattleRow* pGearRow =
        (BattleRow*)(arg0 * BATTLE_GEAR_ROW_STRIDE + BATTLE_GEAR_ROW_TABLE + (u32)g_BattleWorkBlock);
    BattleActionWork* pWork = (BattleActionWork*)((u8*)g_BattleWorkBlock + BATTLE_ACTION_WORK_TABLE);
    u_char i;
    u8 amount;

    for (i = 0; i < 15; i++) {
        pWork->rowCosts[i] = pGearRow->commandPointCost;
        pGearRow++;
    }
    if (pState->statBonuses[7] != 0) {
        pWork->cost = pState->statBonuses[7] * pWork->rowCosts[0];
    } else {
        pWork->cost = 0x1E;
    }
    switch (*pCondition) {
    case 1:
    case 2:
    case 3:
        pWork->cost += *pCondition * 20;
        break;
    case 4:
        pWork->cost = pWork->cost * 10;
        break;
    }
    pWork->attackAmount = pState->engineOutput * pState->attack;
    pWork->attackAmount += pState->weaponData[0].attack;
    if (pEntry->characterId == 4) {
        pWork->attackAmount += pState->weaponData[2].attack;
    }
    pWork->unk29 = pState->agility;
    pWork->unk2A = pState->penaltyPercent;
    if (pState->maxHp != pState->hp) {
        amount = (pState->maxHp - pState->hp) / (pState->maxHp / 10);
        if (amount == 0) {
            amount++;
        }
    } else {
        amount++;
    }
    amount = amount * (pEntry->comboCount + 5);
    if ((g_GameState.unk22B6 & 0x4000) == 0) {
        amount = 0;
    }
    if ((u8)pEntry->commandPoints < 0x32) {
        amount = 0;
    }
    if (pEntry->gearId == 3) {
        amount = 0;
    }
    if (pEntry->gearId == 0xF) {
        amount = 0x63;
    }
    if (amount > 0x63) {
        amount = 0x63;
    }
    pWork->amount = amount;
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
        pWork->unk2C = 1;
    } else {
        pWork->unk2C = 0;
    }
    if (*pCondition == 4) {
        pWork->stateCode = 4;
        if (--g_BattleWorkBlock[arg0].state.conditionTimers[7] == 0) {
            pState->activeEffectFlags2 &= 0xBFFF;
            *pCondition = 0;
            pEntry->comboCount = 0;
        }
    } else {
        pWork->stateCode = *pCondition;
        if (*pCondition == 3 && (g_GameState.unk22B6 & 0x4000) != 0) {
            if (rand() % 100 < amount) {
                pState->activeEffectFlags2 |= 0x4000;
                g_BattleWorkBlock[arg0].state.conditionTimers[7] = 3;
                if (g_BattleWorkBlock[arg0].accessoryEffectFlags5 & 0x40) {
                    g_BattleWorkBlock[arg0].state.conditionTimers[7] = 6;
                }
                (*pCondition)++;
            }
        }
    }
}







u8 BattleGetGameCharacterField5(u8 arg0) {
    return g_GameState.characters[arg0].slots[0].unk5;
}

// One 0x10-byte record the battle work block keeps at +0x5818, one per slot,
// holding the slot's character id at +0x6 (the same position the party list in
// g_GameState.characters[4] keeps it).
typedef struct {
    /* 0x0 */ u8 unk0[6];
    /* 0x6 */ u8 characterId;
    /* 0x7 */ u8 unk7[9];
} BattlePartyRecord; // Size: 0x10

// The battle work block's working copy of the party list, one record per slot at
// +0x5818.
typedef struct {
    /* 0x0000 */ u8 unk0000[0x5818];
    /* 0x5818 */ BattlePartyRecord party[BATTLE_SLOT_COUNT];
} BattleWorkBlockParty;

s32 BattleIsCharacterInParty(u8 arg0) {
    BattlePartyRecord* pRecord = &((BattleWorkBlockParty*)g_BattleCurWorkBlock)->party[arg0];
    u8 id = pRecord->characterId;

    s32 ret;

    if (g_GameState.characters[4].slots[0].characterId == id) {
        ret = TRUE;
    } else if (g_GameState.characters[4].slots[1].characterId == id) {
        ret = TRUE;
    } else if (g_GameState.characters[4].slots[2].characterId == id) {
        ret = TRUE;
    } else {
        ret = g_GameState.characters[4].slots[3].characterId == id;
    }
    return ret;
}

// Fills battle party slot record `row` of g_GameState.characters[4] (the party the battle
// is fought with) from the work block's own copy at +0x54F8, then copies the same three
// condition bytes into every block slot whose character is 4 (the four-weapon character),
// which is what gives that character's guns their conditions.
// Load-bearing shapes, all measured: the store addresses must be written as MEMBERS of the
// g_GameState struct (`characters[4].slots[row].attack`), which is what lets gcc hand maspsx
// the `sym+const(reg)` operand that becomes retail's `lui $at / addu $at,$at,$reg / sb
// %lo(sym+const)($at)`; a `((u8*)&g_GameState)[N]` spelling CSEs one base register and is
// 76.74%. The p offset in `off` is its own statement or gcc moves the 0x54F8 addend onto the
// block pointer (`addiu` on the wrong register), and `q` is spelled index-first or the `addu`
// operands swap.
void BattleFillPartySlotWeaponRecord(u8 arg0, u8 arg1) {
    s32 off;
    u8* p;
    u8 id;
    u8 row;
    u8 i;

    off = arg0 * 0x10 + 0x54F8;
    p = (u8*)off + (u32)g_BattleCurWorkBlock;
    id = p[6];
    row = arg1;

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
    g_GameState.characters[4].slots[row].attack = p[0xC];
    g_GameState.characters[4].slots[row].conditionKind = p[0xB];
    g_GameState.characters[4].slots[row].chance = p[0xA];
    g_GameState.characters[4].slots[row].conditionKind = p[0xB];
    g_GameState.characters[4].extraWeaponIds[row] = arg0;
    g_GameState.gearPartsIds[0x6C + arg0] = p[3];
    g_GameState.characters[4].extraWeaponIds[row] = arg0;
    for (i = 0; i < 3; i++) {
        BattleTableEntry* q = (BattleTableEntry*)(i * 0x170 + (u32)g_BattleCurWorkBlock);

        if (q->characterId == 4) {
            GameCharacterSlot* pSlot = (GameCharacterSlot*)((u8*)q + row * 8);

            pSlot->attack = p[0xC];
            pSlot->conditionKind = p[0xB];
            pSlot->chance = p[0xA];
            pSlot->conditionKind = p[0xB];
            q->extraWeaponIds[row] = arg0;
        }
    }
}


s32 BattleResetRowIndexAndMaybeRefreshStats(void) {
    g_BattleCurWorkBlock->rowIndex = 0;
    if (rand() % 100 < 50) {
        func_8009BE0C();
        return 1;
    }
    return 0;
}

void BattleSetSlotFlag15A1(u8 arg0) {
    g_BattleCurWorkBlock->rowIndex = 0;
    g_BattleCurWorkBlock->slots[arg0].state.flags |= 1;
    if ((g_BattleCurWorkBlock->slots[arg0].state.flags & BATTLE_SLOT_GEAR_STATUS_FLAG) &&
        (g_BattleCurWorkBlock->slots[arg0].state.accessoryEffectFlags2 & 0x10)) {
        g_BattleCurWorkBlock->slots[arg0].state.activeEffectFlags1 &= 0xFE4F;
        g_BattleCurWorkBlock->slots[arg0].activeEffectFlags1 &= 0xEFFF;
    }
    if (g_BattleCommandCharIndex == 4) {
        g_BattleCurWorkBlock->commandCode = 0x3D;
    }
}

void BattleClearSlotFlag15A1(u8 arg0) {
    g_BattleCurWorkBlock->slots[arg0].state.flags &= ~1;
}

void BattleSetSlotEntryFieldsTo1(u8 arg0) {
    u16 f;

    if (g_BattleCurWorkBlock->slots[arg0].state.flags & BATTLE_SLOT_GEAR_STATUS_FLAG) {
        f = g_BattleCurWorkBlock->slots[arg0].state.activeEffectFlags2 & BATTLE_GEAR_EFFECT_FLAG;
    } else {
        f = g_BattleCurWorkBlock->slots[arg0].activeEffectFlags4 & BATTLE_ACTOR_EFFECT_FLAG;
    }
    if (f == 0) {
        return;
    }
    if (g_BattleCurWorkBlock->slots[arg0].state.flags & BATTLE_SLOT_GEAR_STATUS_FLAG) {
        BattleRow* pRow = g_BattleCurWorkBlock->gearRows[arg0];

        pRow[21].flags = 1;
        pRow[23].flags = 1;
        pRow[24].flags = 1;
        pRow[25].flags = 1;
        pRow[26].flags = 1;
        pRow[27].flags = 1;
        pRow[28].flags = 1;
    } else {
        BattleRow* pRow = g_BattleCurWorkBlock->actorRows[arg0];

        pRow[22].flags = 1;
        pRow[24].flags = 1;
        pRow[25].flags = 1;
        pRow[26].flags = 1;
        pRow[27].flags = 1;
        pRow[28].flags = 1;
        pRow[29].flags = 1;
        pRow[30].flags = 1;
        pRow[31].flags = 1;
        pRow[32].flags = 1;
    }
}
void BattleSetSlotEntryFieldsTo2000(u8 arg0, u8 arg1) {
    u16 f;

    if (arg1 != 0 && !(g_BattleCurrentRow->actionFlags & BATTLE_ROW_FLAG_ETHER_ACTION)) {
        return;
    }
    if (g_BattleCurWorkBlock->slots[arg0].state.flags & BATTLE_SLOT_GEAR_STATUS_FLAG) {
        f = g_BattleCurWorkBlock->slots[arg0].state.activeEffectFlags2 & BATTLE_GEAR_EFFECT_FLAG;
    } else {
        f = g_BattleCurWorkBlock->slots[arg0].activeEffectFlags4 & BATTLE_ACTOR_EFFECT_FLAG;
    }
    if (f == 0) {
        return;
    }
    if (g_BattleCurWorkBlock->slots[arg0].state.flags & BATTLE_SLOT_GEAR_STATUS_FLAG) {
        BattleRow* pRow = g_BattleCurWorkBlock->gearRows[arg0];

        pRow[21].flags = BATTLE_GEAR_EFFECT_FLAG;
        pRow[23].flags = BATTLE_GEAR_EFFECT_FLAG;
        pRow[24].flags = BATTLE_GEAR_EFFECT_FLAG;
        pRow[25].flags = BATTLE_GEAR_EFFECT_FLAG;
        pRow[26].flags = BATTLE_GEAR_EFFECT_FLAG;
        pRow[27].flags = BATTLE_GEAR_EFFECT_FLAG;
        pRow[28].flags = BATTLE_GEAR_EFFECT_FLAG;
        g_BattleCurWorkBlock->slots[arg0].state.activeEffectFlags2 &= ~BATTLE_GEAR_EFFECT_FLAG;
    } else {
        BattleRow* pRow = g_BattleCurWorkBlock->actorRows[arg0];

        pRow[22].flags = BATTLE_GEAR_EFFECT_FLAG;
        pRow[24].flags = BATTLE_GEAR_EFFECT_FLAG;
        pRow[25].flags = BATTLE_GEAR_EFFECT_FLAG;
        pRow[26].flags = BATTLE_GEAR_EFFECT_FLAG;
        pRow[27].flags = BATTLE_GEAR_EFFECT_FLAG;
        pRow[28].flags = BATTLE_GEAR_EFFECT_FLAG;
        pRow[29].flags = BATTLE_GEAR_EFFECT_FLAG;
        pRow[30].flags = BATTLE_GEAR_EFFECT_FLAG;
        pRow[31].flags = BATTLE_GEAR_EFFECT_FLAG;
        pRow[32].flags = BATTLE_GEAR_EFFECT_FLAG;
        g_BattleCurWorkBlock->slots[arg0].activeEffectFlags4 &= ~BATTLE_ACTOR_EFFECT_FLAG;
    }
}


s32 BattleFillSlotEffectAmounts(u8 arg0, u32* arg1) {
    BattleTableEntry* p = &g_BattleCurWorkBlock->slots[arg0];
    u16 f = p->activeEffectFlags1;
    u16 val;
    s32 ret = 0;

    if (f & 0x8000) {
        return 0;
    }
    if (f & 0x800) {
        val = p->maxHp / 20;
        *arg1 = val;
        ret = 1;
    }
    arg1++;
    if (p->activeEffectFlags2 & 0x200) {
        val = p->maxMp / 20;
        *arg1 = val;
        ret = 1;
    }
    if (p->state.activeEffectFlags1 & 0x200) {
        val = p->maxMp / 20;
        *arg1 = val;
        ret = 1;
    }
    arg1++;
    *arg1 = 0;
    if (p->state.activeEffectFlags1 & 0x80) {
        val = p->state.maxFuel / 50;
        *arg1 = val;
        ret = 1;
    }
    if (p->state.activeEffectFlags2 & 0x8000) {
        val = p->state.maxFuel / 50;
        *arg1 += val;
        ret = 1;
    }
    return ret;
}

// Retail's own symbol for the flag word this clears is D_800CCD68, which is
// g_BattleWorkBlock + 0x80, i.e. the table's activeEffectFlags2; only the addend of
// the relocation differs. The typed access is what keeps the address a symbol plus
// the index register (the byte-pointer spelling makes gcc hoist the base out of the
// loop and costs the function an instruction).
void BattleResetSlotEffectWords(u8 arg0) {
    BattleTableEntry* p;
    u16 keep;
    s32 characterId;
    u8 i;

    g_BattleCurWorkBlock->rowIndex = 0;
    p = &g_BattleCurWorkBlock->slots[arg0];
    keep = p->activeEffectFlags2;
    characterId = p->characterId;
    p->activeEffectFlags1 = 0;
    p->activeEffectFlags3 = 0;
    p->activeEffectFlags4 = 0;
    p->activeEffectFlags7 = 0;
    p->activeEffectFlags2 = keep & BATTLE_GEAR_EFFECT_FLAG;
    if (characterId == 7) {
        BattleSetActorScaledHp(arg0, p);
    }
    if (p->characterId == 3) {
        for (i = MAX_PARTY_MEMBERS; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
            g_BattleWorkBlock[i].activeEffectFlags2 &= ~0x20;
        }
    }
}
void BattleDecrementGearPartUse(void) {
    u8 sel = g_BattleCurWorkBlock->rowIndex;
    s32 idx;

    switch (sel) {
    case 0:
    case 1:
    case 2:
    case 3:
        idx = g_BattleActingSlot->extraWeaponIds[0];
        break;
    case 4:
    case 5:
        return;
    case 6:
        idx = g_BattleActingSlot->extraWeaponIds[3];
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
        idx = g_BattleActingSlot->extraWeaponIds[0];
        if (g_GameState.gearPartsIds[0x6C + idx]) {
            g_GameState.gearPartsIds[0x6C + idx] = g_GameState.gearPartsIds[0x6C + idx] + 0xFF;
        }
        idx = g_BattleActingSlot->extraWeaponIds[3];
        break;
    default:
        return;
    }
    if (g_GameState.gearPartsIds[0x6C + idx]) {
        g_GameState.gearPartsIds[0x6C + idx] = g_GameState.gearPartsIds[0x6C + idx] + 0xFF;
    }
}

void BattleResetActorStats(void) {
    u8 i;

    for (i = 1; i < MAX_PARTY_MEMBERS; i++) {
        BattleTableEntry* p = (BattleTableEntry*)(i * sizeof(BattleTableEntry) + (u32)g_BattleCurWorkBlock);

        p->hp = BATTLE_STAT_PERCENT_MAX;
        p->maxHp = BATTLE_STAT_PERCENT_MAX;
        p->evade = BATTLE_STAT_EVADE_RESET;
        p->hit = BATTLE_STAT_HIT_RESET;
        p->conditionFlags = BATTLE_CONDITION_FLAGS_RESET;
        p->state.commandCounterMax = 0;
    }
}

void BattleSetActorScaledHp(u8 arg0, BattleTableEntry* pArg) {
    BattleTableEntry* p = &g_BattleCurWorkBlock->slots[arg0];
    BattleSlotState* pState = &p->state;

    if (pArg->maxHp * BATTLE_ACTOR_HP_SCALE > BATTLE_SCALED_HP_MAX) {
        if (pArg->hp * BATTLE_ACTOR_HP_SCALE > BATTLE_SCALED_HP_MAX) {
            p->state.hp = BATTLE_SCALED_HP_MAX;
        } else {
            p->state.hp = pArg->hp * BATTLE_ACTOR_HP_SCALE;
        }
        // only this store goes through the state pointer ($a3 = p + 0xA4) in retail
        pState->maxHp = BATTLE_SCALED_HP_MAX;
    } else {
        p->state.hp = pArg->hp * BATTLE_ACTOR_HP_SCALE;
        p->state.maxHp = pArg->maxHp * BATTLE_ACTOR_HP_SCALE;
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

void func_8009B46C(u16* arg0) {
    u8 count = 0;
    u8 i;
    s32 drop;
    u16 flags;
    s32 limit;

    for (i = 0; i < 3; i++) {
        BattleTableEntry* p = &((BattleTableEntry*)g_BattleCurWorkBlock)[i];
        BattleSlotState* pState = &p->state;

        if (p->characterId == 0) {
            if (g_BattleSlotConditions[i][0] & BATTLE_SLOT_GEAR_STATUS_FLAG) {
                if (pState->hp < (pState->maxHp >> 1)) {
                    count++;
                }
                if (pState->hp < (pState->maxHp >> 2)) {
                    count++;
                }
            } else {
                if (p->hp < (p->maxHp >> 1)) {
                    count++;
                }
                if (p->hp < (p->maxHp >> 2)) {
                    count++;
                }
            }
        }
        if (p->characterId == 3) {
            if (g_BattleSlotConditions[i][0] & BATTLE_SLOT_GEAR_STATUS_FLAG) {
                if (pState->hp < (pState->maxHp >> 1)) {
                    count++;
                }
                if (pState->hp < (pState->maxHp >> 2)) {
                    count++;
                }
            } else {
                if (p->hp < (p->maxHp >> 1)) {
                    count++;
                }
                if (p->hp < (p->maxHp >> 2)) {
                    count++;
                }
            }
        }
    }
    if (count != 0) {
        *arg0 += count * (*arg0 >> 1);
    }
    limit = 0xA;
    flags = g_BattleActingSlot->accessoryEffectFlags5;
    drop = (flags & 0x400) ? 4 : 3;
    if (flags & 0x200) {
        limit = 0x3C;
    }
    if (rand() % 100 < limit) {
        *arg0 = (drop * *arg0) >> 1;
    }
}













void BattleSetCommandCodeForSlotKindFlag(u8 arg0, u16 arg1) {
    switch (arg0) {
    case 0:
        switch (arg1) {
        case 0x2000:
            g_BattleCurWorkBlock->commandCode = 1;
            break;
        case 0x1000:
            g_BattleCurWorkBlock->commandCode = 2;
            break;
        case 0x800:
            g_BattleCurWorkBlock->commandCode = 3;
            break;
        case 0x400:
            g_BattleCurWorkBlock->commandCode = 4;
            break;
        case 0x200:
            g_BattleCurWorkBlock->commandCode = 5;
            break;
        case 0x1:
            g_BattleCurWorkBlock->commandCode = 8;
            break;
        }
        break;
    case 2:
        switch (arg1) {
        case 0x2000:
            g_BattleCurWorkBlock->commandCode = 9;
            break;
        case 0x1000:
            g_BattleCurWorkBlock->commandCode = 0xA;
            break;
        case 0x800:
            g_BattleCurWorkBlock->commandCode = 0xB;
            break;
        case 0x400:
            g_BattleCurWorkBlock->commandCode = 0xC;
            break;
        case 0x1:
            g_BattleCurWorkBlock->commandCode = 0xD;
            break;
        case 0x20:
            g_BattleCurWorkBlock->commandCode = 7;
            break;
        }
        break;
    case 5:
        switch (arg1) {
        case 0x8000:
            g_BattleCurWorkBlock->commandCode = 0xE;
            break;
        case 0x4000:
            g_BattleCurWorkBlock->commandCode = 0xF;
            break;
        case 0x2000:
            g_BattleCurWorkBlock->commandCode = 0x10;
            break;
        case 0x1000:
            g_BattleCurWorkBlock->commandCode = 0x11;
            break;
        case 0x800:
            g_BattleCurWorkBlock->commandCode = 0x12;
            break;
        case 0x1800:
            g_BattleCurWorkBlock->commandCode = 0x13;
            break;
        }
        break;
    case 7:
        switch (arg1) {
        case 0x8000:
            g_BattleCurWorkBlock->commandCode = 0x15;
            break;
        case 0x4000:
            g_BattleCurWorkBlock->commandCode = 0x16;
            break;
        case 0x1000:
            g_BattleCurWorkBlock->commandCode = 0x18;
            break;
        case 0x8:
        case 0x2:
            g_BattleCurWorkBlock->commandCode = 0x19;
            break;
        case 0x1:
        case 0x4:
            g_BattleCurWorkBlock->commandCode = 0x1A;
            break;
        }
        break;
    case 9:
        switch (arg1) {
        case 0x8000:
            g_BattleCurWorkBlock->commandCode = 0x1B;
            break;
        case 0x4000:
            g_BattleCurWorkBlock->commandCode = 0x1C;
            break;
        case 0x2000:
            g_BattleCurWorkBlock->commandCode = 0x1D;
            break;
        case 0x1000:
            g_BattleCurWorkBlock->commandCode = 0x1E;
            break;
        case 0x400:
            g_BattleCurWorkBlock->commandCode = 0x1F;
            break;
        case 0x800:
            g_BattleCurWorkBlock->commandCode = 0x20;
            break;
        case 0x100:
            g_BattleCurWorkBlock->commandCode = 0x21;
            break;
        case 0x200:
            g_BattleCurWorkBlock->commandCode = 0x22;
            break;
        }
        break;
    }
}


void BattleRollActorActionCondition(u8 arg0, u8* pInfo, s16* pStatus) {
    BattleTableEntry* p = &g_BattleWorkBlock[arg0];
    u16 mask;
    u8 count;
    u8 bit;

    if (g_BattleSlotConditions[arg0][0] & BATTLE_SLOT_GEAR_STATUS_FLAG) {
        mask = 1;
    } else {
        if (rand() % BATTLE_PERCENT_ROLL_RANGE < 10 && !(p->conditionFlags & 0x100) && *pStatus == 0) {
            *pInfo = 4;
            return;
        }
        switch (p->characterId) {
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
        if (rand() % BATTLE_PERCENT_ROLL_RANGE < 25 && !(p->conditionFlags & 0x20)) {
            *pInfo = 2;
            bit = rand() % count;
            if (g_GameState.conditionRows[p->characterId].characterConditionMask & ((0x8000 >> bit) & mask)) {
                pInfo[1] = bit;
                return;
            }
        }
        if (p->characterId == 8) {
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
void BattleSetSlotActionStateAndAmount(void) {
    g_BattleCurWorkBlock->slotStates[g_BattleCurSlotIndex] = 2;
    g_BattleCurWorkBlock->slotAmounts[g_BattleCurSlotIndex] =
        (u32)(g_BattleCurrentRow->power * ((BattleSlotState*)g_BattleCurSlotState)->maxHp) / 20;
}
void func_8009BE0C(void) {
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
        if (p->characterId == 7 && (g_BattleSlotConditions[i][0] & BATTLE_SLOT_GEAR_STATUS_FLAG)) {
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
        pChar->actionCount = p->actionCount;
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
// typed `&g_BattleWorkBlock[arg0].state` / `.state.unkA4` spellings derive the
// second one from the first and lose two registers (94.69%).
u8 BattleGetActorActionConditionMask(u8 arg0) {
    BattleTableEntry* pEntry = &g_BattleWorkBlock[arg0];
    BattleSlotState* pState = (BattleSlotState*)((u8*)&g_BattleWorkBlock[arg0] + 0xA4);
    u8* pCondition = (u8*)&g_BattleWorkBlock[arg0] + 0x148;
    s32 flag = pState->activeEffectFlags1 & 0x400;
    u8 ret = flag != 0;

    if (pState->hp < ((u32)pState->maxHp >> 3)) {
        if (!(pEntry->unk36 & 1)) {
            ret |= BATTLE_ACTION_CONDITION_LOW_HP;
        }
    }
    if (*pCondition == 4) {
        ret |= 4;
    }
    return ret;
}
void BattleSetSlotFields148And162(u8 arg0) {
    g_BattleWorkBlock[arg0].state.commandCounter = 4;
    g_BattleWorkBlock[arg0].state.conditionTimers[7] = 3;
    g_GameState.conditionRows[0].statusFlags |= 0x4000;
}
