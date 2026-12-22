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

s32 BattleGetActorConditionCode(u8 arg0) {
    BattleTableEntry* p = (BattleTableEntry*)(arg0 * sizeof(BattleTableEntry) + (u32)g_BattleCurWorkBlock);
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
    BattleTableEntry* p = (BattleTableEntry*)(arg0 * sizeof(BattleTableEntry) + (u32)g_BattleCurWorkBlock);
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
// The odd tail (`hasSum` and two identical arms) keeps `sum` live past the byte copy,
// which is what makes cc1 emit retail's `move` and register choice; found with
// decomp-permuter. Returns BattleRow.chanceBonus (+0x14 of the row) plus
// BattleTableEntry.ether (+0x5B), clamped at 100.
u8 func_8009A258(u8 arg0, u8 arg1) {
    s32 off = arg0 * 0x5F0 + 0x1058;
    u8* p = (u8*)off + (u32)g_BattleCurWorkBlock;
    u8* q;
    short sum;
    int hasSum;
    u8 value;

    p = p + arg1 * 0x28;
    q = (u8*)(arg0 * 0x170) + (u32)g_BattleCurWorkBlock;
    sum = p[0x14];
    sum = sum + q[0x5B];
    value = sum;
    hasSum = sum || value;
    if (value > 0x64) {
        if (hasSum) {
            value = 0x64;
        } else {
            value = 0x64;
        }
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

// PARKED on the unit preset only: this body MATCHES under gcc-2.6.0-psx (retail's 313 insns /
// 1252 bytes; the only lines left are g_BattleWorkBlock+354 / +50 against D_800CCE4A /
// D_800CCD1A, same linked bytes). Under the unit's 2.7.2 it is 96.19%. Every other function of
// this file is 100 under 2.6.0 too (BattleFillPartySlotWeaponRecord once its copy loop is a
// plain `for (i = 0; i < 3; i++)`), so the fix is "battle/main/misc19." in the XenoLibrary paths
// of gears.toml; check_bin.sh battle is OK with that. The else arm's `amount++` reads `amount`
// uninitialised, as retail does.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc19", func_8009A2D4);
#else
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
#endif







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
// operands swap. `i = 0` sits before the fourth test and `i++` leads the loop body: gcc sinks
// a loop-initialiser written anywhere else down to the loop, and these two positions are
// retail's fourth-bne delay slot (`addu $a3,zero,zero`) and its loop body head.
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
    i = 0;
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
    for (; i < 3; ) {
        BattleTableEntry* q = (BattleTableEntry*)(i * 0x170 + (u32)g_BattleCurWorkBlock);

        i++;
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
