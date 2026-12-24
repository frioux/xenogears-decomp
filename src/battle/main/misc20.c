#include "common.h"
#include "battle/actor.h"
#include "battle/command_queue.h"
#include "main/game.h"
#include "battle/combat.h"
#include "battle/menu.h"

// The percent chance BattleResolveGearSlotActionState takes the target's activeEffectFlags2 bit
// 0x2000 and the acting slot's activeEffectFlags1 bit 0x1000 off the target.
#define BATTLE_EFFECT_REMOVE_CHANCE_PERCENT 80

// The row's power is in twentieths: `power * stat / this` leaves the action's amount unchanged.

// A slot's penalty percent scales an action's value by (100 - it) / 100, and a full one would leave
// nothing, so BattleTryApplyGearCondition clamps it one step below.
#define BATTLE_PERCENT_FULL 100
#define BATTLE_PENALTY_PERCENT_MAX 99

// etherAmplification is in quarter units, this being the value that leaves the action's amount
// unchanged.
#define BATTLE_AMOUNT_MULTIPLIER_UNCHANGED 4

// The amount BattleComputeGearActionAmount clamps an action's value to before storing it in the work block.

extern ActionRow *g_BattleCurrentRow;
extern BattleTableEntry *g_BattleActingSlot;
extern BattleTableEntry *g_BattleTargetSlotEntry;
extern BattleSlotState *g_BattleCurSlotState;
extern BattleSlotState *g_BattleActingSlotState;
extern u8 *g_BattleActingAttackLevel;
// .data
// The same for a gear's action row.
void (*g_BattleRowOpcodeHandlers[11])(void) = {
    BattleComputeGearActionAmount,
    BattleApplyGearRowCondition,
    BattleClearDefensePenalty,
    BattleComputeGearAccessoryHealAmount,
    BattleComputeGearRowHealAmount,
    BattleStartTargetHyperMode,
    BattleComputeFuelLossAmount,
    BattleComputeFuelGainAmount,
    BattleClearGearConditions,
    BattleRollFormulaDamage,
    BattleComputeGearRowEtherHealAmount,
};
extern s8 BattleTryApplyGearCondition(u8);
extern s32 BattleRollGearHitResult(void);
extern void BattleRestoreEtherRowTargets(); // called without a prototype

void BattleSetActionSlotMaskForCharacter3(void) {
    u8 i = 0;
    s32 characterId = CHARACTER_ID_BALTHO; /* local, not a literal: the compare constant must live in a
                       register outside the loop */
    u16 *pMask = &g_BattleWorkBlock.activeSlotMask;

    for (; i < MAX_PARTY_MEMBERS; i++) {
        if (g_BattleWorkBlock.slots[i].characterId == characterId) {
            *pMask = 1 << i;
        }
    }
}
void BattleRunGearActionRow(void) {
    BattleTableEntry *pSlot;
    u16 flags;
    u16 mask;
    u32 actor;
    u8 one;

    if (g_BattleActingSlotIndex < MAX_PARTY_MEMBERS) {
        g_BattleCurrentRow = (ActionRow *)((u8 *)g_BattleCurWorkBlock +
                                   (g_BattleCurWorkBlock->actorIndex * BATTLE_GEAR_ROW_STRIDE + BATTLE_GEAR_ROW_OFFSET) +
                                   g_BattleCurWorkBlock->rowIndex * sizeof(ActionRow));
    } else {
        g_BattleCurrentRow = (ActionRow *)((u8 *)g_BattleCurWorkBlock +
                                   (g_BattleCurWorkBlock->rowIndex * sizeof(ActionRow) + BATTLE_GEAR_ROW_OFFSET +
                                    MAX_PARTY_MEMBERS * BATTLE_GEAR_ROW_STRIDE));
    }
    BattleRestoreEtherRowTargets(g_BattleActingSlotIndex);
    actor = g_BattleCurWorkBlock->actorIndex;
    g_BattleAmountThirdFlag = 0;
    g_BattleActingAttackLevel = &g_BattleCurWorkBlock->slots[actor].state.attackLevel;
    if (g_BattleCurrentRow->actionFlags & BATTLE_ROW_FLAG_ETHER_ACTION) {
        if (g_BattleActingSlot->characterId == CHARACTER_ID_ELLY) {
            BattleRollWeakenedEther();
        }
    }
    if (g_BattleActingSlot->gearId == 5 || g_BattleActingSlot->gearId == 0xD) {
        if (g_BattleCurWorkBlock->rowIndex == 1) {
            g_BattleCurrentRow->element = g_BattleActingSlotState->weaponData[1].attack;
        }
    }
    mask = 1;
    g_BattleCurSlotIndex = 0;
    do {
        if (g_BattleCurWorkBlock->activeSlotMask & mask) {
            pSlot = &g_BattleCurWorkBlock->slots[g_BattleCurSlotIndex];
            g_BattleTargetSlotEntry = pSlot;
            g_BattleCurSlotState = &pSlot->state;
            g_BattleTargetAttackLevel = &pSlot->state.attackLevel;
            BattleSelectRowForTargetOnFoot();
            g_BattleRowOpcodeHandlers[g_BattleCurrentRow->opcode]();
            if (g_BattleCurWorkBlock->slotStates[g_BattleCurSlotIndex] == BATTLE_SLOT_STATE_HP_DAMAGE) {
                one = 1;
                flags = g_BattleCurrentRow->actionFlags;
                if (!(flags & BATTLE_ROW_FLAG_ACTOR_CONDITION_TIMER)) {
                    one = 0;
                    if (!(flags & BATTLE_ROW_FLAG_SCRIPT_CONDITION_TIMER)) {
                        goto skip;
                    }
                }
                BattleTryApplyGearCondition(one);
            }
        skip:
            g_BattleCurWorkBlock->actionParam = g_BattleCurrentRow->actionParam;
            BattleResolveGearSlotActionState();
            BattleSyncEvadeEffectFromGear(g_BattleCurSlotIndex);
        }
        g_BattleCurSlotIndex++;
        mask <<= 1;
    } while (g_BattleCurSlotIndex < BATTLE_ACTOR_SLOT_COUNT);
    if (g_BattleActingSlot->characterId == CHARACTER_ID_BILLY) {
        BattleSpendGearAmmo();
    }
    BattleStoreLastGearActionInfo();
}
void BattleResolveGearSlotActionState(void) {
    s32 percent;

    if (g_BattleActingSlotIndex < MAX_PARTY_MEMBERS) {
        if (g_BattleCurWorkBlock->rowIndex < 3) {
            if (++g_BattleActingAttackLevel[0] > g_BattleActingAttackLevel[1]) {
                g_BattleActingAttackLevel[0]--;
            }
        }
        if (g_BattleCurWorkBlock->rowIndex >= 3 && g_BattleCurWorkBlock->rowIndex < 6) {
            g_BattleActingAttackLevel[0] = g_BattleWorkBlock.actionWork.attackLevel + 0xFF;
        }
        if (g_BattleCurWorkBlock->rowIndex >= 6 && g_BattleCurWorkBlock->rowIndex < 9) {
            g_BattleActingAttackLevel[0] = g_BattleWorkBlock.actionWork.attackLevel + 0xFE;
        }
        if (g_BattleCurWorkBlock->rowIndex >= 9 && g_BattleCurWorkBlock->rowIndex < 12) {
            g_BattleActingAttackLevel[0] = g_BattleWorkBlock.actionWork.attackLevel + 0xFD;
        }
        if (g_BattleCurWorkBlock->rowIndex >= 3 && g_BattleCurWorkBlock->rowIndex < 12) {
            g_BattleActingSlot->hyperChanceBonus += (u32)g_BattleCurWorkBlock->rowIndex / 3;
        }
        if (g_BattleCurWorkBlock->rowIndex == 5) {
            g_BattleActingSlot->hyperChanceBonus += 1;
        }
        if (g_BattleCurWorkBlock->rowIndex == 8) {
            g_BattleActingSlot->hyperChanceBonus += 2;
        }
        if (g_BattleCurWorkBlock->rowIndex == 11) {
            g_BattleActingSlot->hyperChanceBonus += 3;
        }
    }
    if (g_BattleCurWorkBlock->slotStates[g_BattleCurSlotIndex] == BATTLE_SLOT_STATE_HP_DAMAGE) {
        if (g_BattleTargetSlotEntry->activeEffectFlags2 & 0x2000) {
            if (rand() % BATTLE_PERCENT_ROLL_RANGE < BATTLE_EFFECT_REMOVE_CHANCE_PERCENT) {
                g_BattleTargetSlotEntry->activeEffectFlags2 &= 0xDFFF;
                g_BattleCurSlotState->activeEffectFlags1 &= 0xEFFF;
            }
        }
    }
    if (g_BattleCurWorkBlock->slotStates[g_BattleCurSlotIndex] == BATTLE_SLOT_STATE_FUEL_LOSS) {
        if (g_BattleCurSlotState->accessoryEffectFlags1 & 0x80) {
            g_BattleCurWorkBlock->slotAmounts[g_BattleCurSlotIndex] = 0;
        }
    }
    if (g_BattleCurWorkBlock->slotStates[g_BattleCurSlotIndex] == BATTLE_SLOT_STATE_HP_DAMAGE) {
        if (g_BattleTargetSlotEntry->accessoryEffectFlags5 & BATTLE_ACCESSORY_AMOUNT_HALVE_FLAG) {
            if (g_BattleTargetSlotEntry->characterId == CHARACTER_ID_FEI) {
                percent = BATTLE_AMOUNT_HALVE_CHANCE_PERCENT_CHARACTER_0;
            } else {
                percent = BATTLE_AMOUNT_HALVE_CHANCE_PERCENT;
            }
            if (rand() % BATTLE_PERCENT_ROLL_RANGE < percent) {
                g_BattleCurWorkBlock->slotAmounts[g_BattleCurSlotIndex] =
                    (u32)g_BattleCurWorkBlock->slotAmounts[g_BattleCurSlotIndex] >> 1;
            } else {
                g_BattleCurWorkBlock->slotAmounts[g_BattleCurSlotIndex] +=
                    (u32)g_BattleCurWorkBlock->slotAmounts[g_BattleCurSlotIndex] >> 1;
            }
        }
        if (g_BattleTargetSlotEntry->accessoryEffectFlags5 & 0x20) {
            g_BattleCurWorkBlock->slotStates[g_BattleActingSlotIndex] = BATTLE_SLOT_STATE_HP_DAMAGE;
            g_BattleCurWorkBlock->slotAmounts[g_BattleActingSlotIndex] =
                g_BattleCurWorkBlock->slotAmounts[g_BattleCurSlotIndex];
        }
    }
    if (g_BattleTargetSlotEntry->accessoryEffectFlags4 & 0x200) {
        if (g_BattleCurWorkBlock->slotStates[g_BattleCurSlotIndex] == BATTLE_SLOT_STATE_MP_DAMAGE) {
            g_BattleCurWorkBlock->slotAmounts[g_BattleCurSlotIndex] = 0;
        }
    }
}
void BattleStoreLastGearActionInfo(void) {
    u16 targetFlags = g_BattleActingSlotState->activeEffectFlags3;
    u16 accessoryFlags = g_BattleActingSlot->accessoryEffectFlags4;
    u16 elementBits;

    g_BattleCurWorkBlock->kindFlags = g_BattleCurrentRow->kindFlags;
    g_BattleCurWorkBlock->unk5FBD = g_BattleCurrentRow->unk21;
    g_BattleCurWorkBlock->element = g_BattleCurrentRow->element;
    g_BattleCurWorkBlock->unk5FBF = g_BattleCurrentRow->unk23;
    g_BattleCurWorkBlock->savedRowIndex = g_BattleCurWorkBlock->rowIndex;
    elementBits = (targetFlags | accessoryFlags) >> 12;
    if ((g_BattleCurWorkBlock->element & BATTLE_ELEMENT_MASK) == 0) {
        g_BattleCurWorkBlock->element |= elementBits;
    }
}
void BattleSelectRowForTargetOnFoot(void) {
    if (g_BattleCurWorkBlock->rowIndex >= 12 && g_BattleCurWorkBlock->rowIndex < 15 &&
        !(g_BattleCurWorkBlock->slots[g_BattleCurSlotIndex].state.flags & BATTLE_SLOT_GEAR_STATUS_FLAG)) {
        g_BattleCurrentRow += 3;
    } else if (g_BattleCurWorkBlock->rowIndex < 3 &&
               !(g_BattleCurWorkBlock->slots[g_BattleCurSlotIndex].state.flags & BATTLE_SLOT_GEAR_STATUS_FLAG)) {
        g_BattleCurrentRow += 15;
    }
}
void BattleSyncEvadeEffectFromGear(u8 slot) {
    BattleSlotState *pState = &g_BattleWorkBlock.slots[slot].state;
    BattleTableEntry *pSlot = &g_BattleWorkBlock.slots[slot];
    u16 effectFlags;

    if (pState->activeEffectFlags2 & 0x200) {
        effectFlags = pSlot->activeEffectFlags3 | 0x20;
    } else {
        effectFlags = pSlot->activeEffectFlags3 & 0xFFDF;
    }
    pSlot->activeEffectFlags3 = effectFlags;
}
void BattleComputeGearActionAmount(void) {
    u16 atkValue;
    u16 defValue;
    s8 command;
    s32 rate;
    s32 amount;
    s32 mulAtk;
    s32 mulDef;
    s32 amountSource;
    u8 reduction;

    rate = g_BattleCurrentRow->power;
    command = BattleRollGearHitResult();
    atkValue = BattleComputeGearAttackValue();
    defValue = BattleComputeGearDefenseValue();
    BattleApplyElementAffinity(&atkValue, &defValue, &command);
    if ((g_BattleActingSlotState->activeEffectFlags2 | g_BattleActingSlotState->accessoryEffectFlags2) & 8) {
        atkValue += atkValue / 5;
    }
    if ((g_BattleActingSlotState->activeEffectFlags2 | g_BattleActingSlotState->accessoryEffectFlags2) & 2) {
        atkValue += atkValue / 10;
    }
    if ((g_BattleActingSlotState->activeEffectFlags2 | g_BattleActingSlotState->accessoryEffectFlags2) & 4) {
        atkValue -= atkValue / 5;
    }
    if ((g_BattleActingSlotState->activeEffectFlags2 | g_BattleActingSlotState->accessoryEffectFlags2) & 1) {
        atkValue -= atkValue / 10;
    }
    if ((g_BattleCurSlotState->activeEffectFlags2 | g_BattleCurSlotState->accessoryEffectFlags2) & 4) {
        defValue += defValue / 5;
    }
    if ((g_BattleCurSlotState->activeEffectFlags2 | g_BattleCurSlotState->accessoryEffectFlags2) & 1) {
        defValue += defValue / 10;
    }
    if ((g_BattleCurSlotState->activeEffectFlags2 | g_BattleCurSlotState->accessoryEffectFlags2) & 8) {
        defValue -= defValue / 5;
    }
    if ((g_BattleCurSlotState->activeEffectFlags2 | g_BattleCurSlotState->accessoryEffectFlags2) & 2) {
        defValue -= defValue / 10;
    }
    if (g_BattleCurrentRow->element & 0x10) {
        if (!(g_BattleTargetSlotEntry->accessoryEffectFlags2 & 0x40)) {
            g_BattleTargetSlotEntry->activeEffectFlags2 |= 0x40;
        }
        if ((g_BattleActingSlotState->activeEffectFlags3 | g_BattleActingSlotState->accessoryEffectFlags3) & 0x4000) {
            g_BattleWorkBlock.slotStates[g_BattleActingSlotIndex] = BATTLE_SLOT_STATE_MP_HEAL;
            g_BattleWorkBlock.slotAmounts[g_BattleActingSlotIndex] =
                (u16)(g_BattleActingSlot->maxMp / 10) * 2;
        }
        if ((g_BattleActingSlotState->activeEffectFlags3 | g_BattleActingSlotState->accessoryEffectFlags3) & 0x1000) {
            g_BattleWorkBlock.slotStates[g_BattleActingSlotIndex] = BATTLE_SLOT_STATE_HP_HEAL;
            g_BattleWorkBlock.slotAmounts[g_BattleActingSlotIndex] = g_BattleActingSlotState->maxHp / 10 * 2;
        }
    }
    if (g_BattleCurrentRow->element & 0x20) {
        if (!(g_BattleTargetSlotEntry->accessoryEffectFlags2 & 0x80)) {
            g_BattleTargetSlotEntry->activeEffectFlags2 |= 0x80;
        }
    }
    if (g_BattleTargetSlotEntry->activeEffectFlags2 & 0x40) {
        defValue -= defValue >> 2;
        g_BattleTargetSlotEntry->activeEffectFlags2 &= ~0x40;
    }
    if (g_BattleActingSlot->activeEffectFlags2 & 0x80) {
        atkValue -= atkValue >> 2;
        g_BattleActingSlot->activeEffectFlags2 &= ~0x80;
    }
    if (g_BattleCurrentRow->actionFlags & BATTLE_ROW_FLAG_FULL_POWER) {
        rate = BATTLE_ACTION_POWER_FULL;
    }
    if (g_BattleCurrentRow->actionFlags & BATTLE_ROW_FLAG_ETHER_ACTION) {
        mulAtk = 5;
        mulDef = 4;
    } else {
        mulAtk = 4;
        mulDef = 3;
    }
    if (defValue != 0) {
        amount = mulAtk * atkValue - mulDef * defValue;
    } else {
        amount = mulAtk * atkValue;
    }
    amountSource = g_BattleCurrentRow->amountSource;
    if (amountSource >= 0) {
        if (amountSource < BATTLE_AMOUNT_SOURCE_ACTOR_MAX_MP) {
            amount = rate * amount / BATTLE_ACTION_POWER_FULL;
        }
    }
    if (amount <= 0) {
        amount = 0;
    } else if (amount < 15) {
        amount += rand() % 3;
    } else {
        amount += rand() % (amount / 15 + 2);
    }
    if (g_BattleCurrentRow->statusMask != 0) {
        amount = BattleApplyAccessoryResistance(amount);
    }
    switch (command) {
    case BATTLE_HIT_RESULT_HIT:
        g_BattleCurWorkBlock->slotStates[g_BattleCurSlotIndex] = BATTLE_SLOT_STATE_HP_DAMAGE;
        break;
    case BATTLE_HIT_RESULT_GUARDED:
        g_BattleCurWorkBlock->slotStates[g_BattleCurSlotIndex] = BATTLE_SLOT_STATE_GUARDED;
        reduction = g_BattleCurSlotState->guardReduction;
        if (reduction >= BATTLE_ACTION_POWER_FULL / 2) {
            reduction = BATTLE_ACTION_POWER_FULL / 2 - 1;
        }
        if (amount != 0) {
            amount = amount * (BATTLE_ACTION_POWER_FULL / 2 - reduction) / BATTLE_ACTION_POWER_FULL;
        }
        break;
    case BATTLE_HIT_RESULT_MISS:
        amount = 0;
        g_BattleCurWorkBlock->slotStates[g_BattleCurSlotIndex] = BATTLE_SLOT_STATE_MISS;
        break;
    case BATTLE_HIT_RESULT_HEAL:
        g_BattleCurWorkBlock->slotStates[g_BattleCurSlotIndex] = BATTLE_SLOT_STATE_HP_HEAL;
        break;
    }
    if (g_BattleAmountThirdFlag != 0) {
        if ((g_BattleCurrentRow->actionFlags & BATTLE_ROW_FLAG_ETHER_ACTION) && amount != 0) {
            amount /= 3;
        }
    }
    if (amount > BATTLE_ACTION_AMOUNT_MAX) {
        amount = BATTLE_ACTION_AMOUNT_MAX;
    }
    if (amount < 0) {
        amount = 0;
    }
    g_BattleCurWorkBlock->slotAmounts[g_BattleCurSlotIndex] = amount;
}
void BattleApplyGearRowCondition(void) {
    BattleWorkBlock *pWork;
    u8 slot;

    if (BattleTryApplyGearCondition(0) == 0) {
        pWork = g_BattleCurWorkBlock;
        slot = g_BattleCurSlotIndex;
        pWork->slotStates[slot] = BATTLE_SLOT_STATE_SKIPPED;
    }
}
s32 BattleRollGearHitResult(void) {
    s32 penalty = 0;
    s16 limit = 0;
    u16 evade;
    s16 hit;
    s16 chance;
    s16 rollC;
    s16 rollD;
    u8 roundCount;

    if ((g_BattleCurrentRow->actionFlags & 0x200) && (*(u16 *)((u8 *)g_BattleTargetSlotEntry + 0x34) & 8)) {
        return BATTLE_HIT_RESULT_MISS;
    }
    if (g_BattleCurrentRow->actionFlags & BATTLE_ROW_FLAG_ALWAYS_MISS) {
        return BATTLE_HIT_RESULT_MISS;
    }
    if ((g_BattleTargetSlotEntry->activeEffectFlags3 | g_BattleTargetSlotEntry->accessoryEffectFlags3) & 0x100) {
        return BATTLE_HIT_RESULT_MISS;
    }
    if (g_BattleTargetSlotEntry->activeEffectFlags1 & 0x2000) {
        return BATTLE_HIT_RESULT_HIT;
    }
    if (g_BattleTargetSlotEntry->activeEffectFlags2 & 0x1000) {
        return BATTLE_HIT_RESULT_HIT;
    }
    if (g_BattleCurrentRow->actionFlags & BATTLE_ROW_FLAG_ALWAYS_HIT) {
        return BATTLE_HIT_RESULT_HIT;
    }
    evade = g_BattleTargetSlotEntry->evade;
    roundCount = g_GameState.gearWeaponAmmo[g_BattleActingSlotState->extraWeaponIds[0] - AMMO_ITEM_ID_FIRST];
    hit = g_BattleActingSlot->hit;
    if (!roundCount) {
        hit += g_BattleActingSlotState->responsiveness;
    }
    if (g_BattleCurSlotState->responsiveness != 0) {
        evade = g_BattleCurSlotState->responsiveness / 2 + evade;
    }
    if (g_BattleActingSlot->characterId == CHARACTER_ID_BILLY) {
        if ((g_BattleCurrentRow->weaponSlotFlags & 0x80) && !roundCount) {
            return BATTLE_HIT_RESULT_MISS;
        }
        if ((g_BattleCurrentRow->weaponSlotFlags & 0x20) &&
            g_GameState.gearWeaponAmmo[g_BattleActingSlotState->extraWeaponIds[3] - AMMO_ITEM_ID_FIRST] == 0) {
            return BATTLE_HIT_RESULT_MISS;
        }
    }
    if ((g_BattleActingSlotState->activeEffectFlags2 | g_BattleActingSlotState->accessoryEffectFlags2) & 0x800) {
        hit += (s16)hit / 2;
    }
    if (g_BattleActingSlotState->activeEffectFlags1 & 0x10) {
        penalty = 60;
    }
    if (g_BattleCurrentRow->actionFlags & BATTLE_ROW_FLAG_ALWAYS_MISS) {
        return BATTLE_HIT_RESULT_MISS;
    }
    if (g_BattleCurWorkBlock->slots[g_BattleCurSlotIndex].state.flags & BATTLE_SLOT_GEAR_STATUS_FLAG) {
        if ((g_BattleCurSlotState->activeEffectFlags2 | g_BattleCurSlotState->accessoryEffectFlags2) & 0x400) {
            evade += (s16)evade / 2;
        }
        if (g_BattleCurSlotState->activeEffectFlags1 & 0x10) {
            limit = 30;
        }
        if (g_BattleCurSlotState->activeEffectFlags1 & 0xC00) {
            return BATTLE_HIT_RESULT_HIT;
        }
    } else {
        hit = (s16)hit / 2;
        if (g_BattleTargetSlotEntry->activeEffectFlags1 & 0x2000) {
            return BATTLE_HIT_RESULT_HIT;
        }
        if (g_BattleTargetSlotEntry->activeEffectFlags2 & 0x1000) {
            return BATTLE_HIT_RESULT_HIT;
        }
        if ((g_BattleTargetSlotEntry->activeEffectFlags3 | g_BattleTargetSlotEntry->accessoryEffectFlags3) & 0x800) {
            evade += (s16)evade / 2;
        }
    }
    if (g_BattleCurWorkBlock->slots[g_BattleCurSlotIndex].state.flags & BATTLE_SLOT_GUARD_FLAG) {
        if (rand() % BATTLE_PERCENT_ROLL_RANGE < 95) {
            return BATTLE_HIT_RESULT_GUARDED;
        }
        return BATTLE_HIT_RESULT_HIT;
    }
    chance = hit + (s8)g_BattleCurrentRow->hitModifier - evade;
    if ((g_BattleTargetSlotEntry->activeEffectFlags3 | g_BattleTargetSlotEntry->accessoryEffectFlags3) & 0x20) {
        if ((s16)(rand() % BATTLE_PERCENT_ROLL_RANGE - chance) >= 50) {
            return BATTLE_HIT_RESULT_MISS;
        }
        return BATTLE_HIT_RESULT_HIT;
    }
    if ((g_BattleTargetSlotEntry->activeEffectFlags3 | g_BattleTargetSlotEntry->accessoryEffectFlags3) & 0x40) {
        if ((s16)(rand() % BATTLE_PERCENT_ROLL_RANGE - chance) >= 50) {
            return BATTLE_HIT_RESULT_GUARDED;
        }
        return BATTLE_HIT_RESULT_HIT;
    }
    rollC = rand() % BATTLE_PERCENT_ROLL_RANGE - chance;
    limit = limit + 85;
    limit = limit - penalty;
    if (rollC >= limit) {
        return BATTLE_HIT_RESULT_MISS;
    }
    rollD = rand() % BATTLE_PERCENT_ROLL_RANGE - chance;
    if (rollD >= limit) {
        return BATTLE_HIT_RESULT_GUARDED;
    }
    return BATTLE_HIT_RESULT_HIT;
}

u16 BattleComputeGearAttackValue(void) {
    u16 ret = BattleComputeActionAttackValue();
    u16 effectFlags;
    u32 multiplier;
    s32 appliedMultiplier;
    if (g_BattleCurrentRow->actionFlags & BATTLE_ROW_FLAG_ETHER_ACTION) {
        effectFlags = g_BattleActingSlotState->activeEffectFlags1;
        multiplier = g_BattleActingSlotState->etherAmplification;
        if ((effectFlags & 0x100) || multiplier == 0) {
            appliedMultiplier = BATTLE_AMOUNT_MULTIPLIER_UNCHANGED;
        } else {
            appliedMultiplier = multiplier;
        }
        ret = appliedMultiplier * ret / BATTLE_AMOUNT_MULTIPLIER_UNCHANGED;
        if ((g_BattleActingSlotState->activeEffectFlags2 | g_BattleActingSlotState->accessoryEffectFlags2) & 0x40) {
            ret = ret + ((ret & 0xFFFF) >> 1);
        }
    }
    return ret;
}
u16 BattleComputeGearDefenseValue(void) {
    u16 ret = BattleComputeActionDefenseValue();
    u16 bonus;
    u8 penalty;

    if (g_BattleCurrentRow->actionFlags & BATTLE_ROW_FLAG_ETHER_ACTION) {
        penalty = g_BattleCurSlotState->defensePenaltyPercent;
        bonus = g_BattleCurSlotState->baseEtherDefense;
        if (penalty != 0 && bonus != 0) {
            bonus = bonus * (BATTLE_PERCENT_FULL - penalty) / BATTLE_PERCENT_FULL;
        }
        if (g_BattleCurWorkBlock->slots[g_BattleCurSlotIndex].state.flags & BATTLE_SLOT_GEAR_STATUS_FLAG) {
            ret = ret + bonus;
        }
        if ((g_BattleCurSlotState->activeEffectFlags2 | g_BattleCurSlotState->accessoryEffectFlags2) & 0x20) {
            ret = ret + (ret >> 1);
        }
    } else {
        penalty = g_BattleCurSlotState->defensePenaltyPercent;
        if (penalty != 0) {
            ret = ret * (BATTLE_PERCENT_FULL - penalty) / BATTLE_PERCENT_FULL;
        }
    }
    return ret;
}
s32 BattleApplyAccessoryResistance(s32 amount) {
    u16 mask = g_BattleCurrentRow->statusMask;
    u8 i;
    u8 idx; /* left unassigned when the scan finds no bit, as in retail */
    u8 penalty;

    for (i = 0; i < sizeof(g_BattleCurSlotState->accessoryResistances); i++) {
        if (mask & (0x8000 >> i)) {
            idx = i;
            break;
        }
    }
    penalty = g_BattleCurSlotState->accessoryResistances[idx];
    if (penalty != 0) {
        if (penalty < BATTLE_ACCESSORY_RESISTANCE_FULL) {
            amount = amount * (BATTLE_ACCESSORY_RESISTANCE_FULL - penalty) / BATTLE_ACCESSORY_RESISTANCE_FULL;
        } else {
            amount = 0;
        }
    }
    return amount;
}
s8 BattleTryApplyGearCondition(u8 useWeapon) {
    s8 chance;
    u8 kind;
    u16 flags;
    u8 amount;
    BattleTableEntry *pEntry;
    BattleTableEntry *pSlot;

    pEntry = &g_BattleCurWorkBlock->slots[g_BattleCurSlotIndex];
    pSlot = pEntry;
    if (useWeapon != 0) {
        chance = (s8)g_BattleActingSlotState->weaponData[0].chance;
        kind = g_BattleActingSlotState->weaponData[0].conditionKind;
        flags = g_BattleActingSlotState->weaponData[0].flags;
        amount = BATTLE_CONDITION_TIMER_FIXED_COUNT;
    } else {
        chance = (s8)g_BattleCurrentRow->chance;
        kind = g_BattleCurrentRow->conditionKind;
        flags = g_BattleCurrentRow->conditionFlags;
        amount = g_BattleCurrentRow->power;
    }
    if (!(g_BattleCurWorkBlock->slots[g_BattleCurSlotIndex].state.flags &
          BATTLE_SLOT_GEAR_STATUS_FLAG)) {
        return 0;
    }
    if (chance < rand() % BATTLE_PERCENT_ROLL_RANGE) {
        return 0;
    }
    switch (kind) {
    case BATTLE_GEAR_CONDITION_KIND_FLAGS1:
        if ((flags & 0x20) && (g_BattleCurSlotState->activeEffectFlags2 & 0x8000)) {
            g_BattleCurSlotState->activeEffectFlags2 &= 0x7FFF;
            g_BattleTargetSlotEntry->activeEffectFlags3 &= 0x7FFF;
            return 1;
        }
        break;
    case BATTLE_GEAR_CONDITION_KIND_FLAGS2:
        if (flags & 0xA) {
            if (g_BattleCurSlotState->activeEffectFlags2 & 5) {
                g_BattleCurSlotState->activeEffectFlags2 &= 0xFFFA;
                return 1;
            }
        } else if (flags & 5) {
            if (g_BattleCurSlotState->activeEffectFlags2 & 0xA) {
                g_BattleCurSlotState->activeEffectFlags2 &= 0xFFF5;
                return 1;
            }
        }
        break;
    }
    if (kind == BATTLE_GEAR_CONDITION_KIND_FLAGS1) {
        if (flags & g_BattleCurSlotState->accessoryEffectFlags1) {
            return 0;
        }
        switch (flags) {
        case 0x400:
            pSlot->state.conditionTimers[1] = amount;
            g_BattleCurSlotState->activeEffectFlags1 &= 0xFBFF;
            pEntry->activeEffectFlags1 |= 0x2000;
            break;
        case 0x1000:
            g_BattleCurSlotState->activeEffectFlags1 &= 0xEFFF;
            pEntry->activeEffectFlags2 |= 0x2000;
            break;
        case 0x200:
            pSlot->state.conditionTimers[2] = amount;
            break;
        case 0x100:
            pSlot->state.conditionTimers[3] = amount;
            break;
        case 0x80:
            pSlot->state.conditionTimers[4] = amount;
            break;
        case 0x20:
            pSlot->state.conditionTimers[5] = amount;
            pEntry->activeEffectFlags1 |= 0x1000;
            break;
        case 0x10:
            pSlot->state.conditionTimers[6] = amount;
            break;
        }
        g_BattleCurSlotState->activeEffectFlags1 |= flags;
    }
    if (kind == BATTLE_GEAR_CONDITION_KIND_FLAGS2) {
        g_BattleCurSlotState->activeEffectFlags2 |= flags;
        switch (flags) {
        case 0x1000:
            pSlot->state.conditionTimers[0xB] = amount;
            break;
        case 0x40:
            pSlot->state.conditionTimers[0xC] = amount;
            break;
        case 0x20:
            pSlot->state.conditionTimers[0xD] = amount;
            break;
        }
    }
    if (kind == BATTLE_GEAR_CONDITION_KIND_FLAGS3) {
        if (flags & 0xF000) {
            if (g_BattleCurSlotState->accessoryEffectFlags3 & 0xF000) {
                return 0;
            }
            g_BattleCurSlotState->activeEffectFlags3 =
                (g_BattleCurSlotState->activeEffectFlags3 & 0xFFF) | flags;
            pSlot->state.conditionTimers[8] = amount;
        }
        if (flags & 0xF00) {
            if (g_BattleCurSlotState->accessoryEffectFlags3 & 0xF00) {
                return 0;
            }
            g_BattleCurSlotState->activeEffectFlags3 =
                (g_BattleCurSlotState->activeEffectFlags3 & 0xF0FF) | flags;
            pSlot->state.conditionTimers[9] = amount;
        }
    }
    if (kind == BATTLE_GEAR_CONDITION_KIND_CLEAR_FLAGS3) {
        g_BattleCurSlotState->activeEffectFlags3 &= ~flags;
    }
    if (kind == BATTLE_GEAR_CONDITION_KIND_DEFENSE_PENALTY) {
        if (!(g_BattleCurSlotState->accessoryEffectFlags1 & 0x40)) {
            g_BattleCurSlotState->defensePenaltyPercent += flags;
            if (g_BattleCurSlotState->defensePenaltyPercent >= BATTLE_PERCENT_FULL) {
                g_BattleCurSlotState->defensePenaltyPercent = BATTLE_PENALTY_PERCENT_MAX;
            }
            kind = BATTLE_GEAR_CONDITION_KIND_FLAGS1;
            flags = 0x40;
        }
    }
    if (kind == BATTLE_GEAR_CONDITION_KIND_HP_SHARE_DAMAGE) {
        g_BattleCurWorkBlock->slotStates[g_BattleCurSlotIndex] = BATTLE_SLOT_STATE_HP_DAMAGE;
        g_BattleCurWorkBlock->slotAmounts[g_BattleCurSlotIndex] = g_BattleCurSlotState->hp / flags;
    }
    if (kind == BATTLE_GEAR_CONDITION_KIND_ALL_BUT_1_HP) {
        g_BattleCurWorkBlock->slotStates[g_BattleCurSlotIndex] = BATTLE_SLOT_STATE_HP_DAMAGE;
        g_BattleCurWorkBlock->slotAmounts[g_BattleCurSlotIndex] = g_BattleCurSlotState->hp - 1;
    }
    if (kind == BATTLE_GEAR_CONDITION_KIND_CLEAR_EFFECTS) {
        g_BattleCurSlotState->activeEffectFlags2 = 0;
        g_BattleCurSlotState->activeEffectFlags3 = 0;
        if (flags == 1) {
            g_BattleCurSlotState->accessoryEffectFlags2 = 0;
            g_BattleCurSlotState->accessoryEffectFlags3 = 0;
        }
    }
    if (kind == 0x10) {
        g_BattleCurSlotState->activeEffectFlags1 |= 1;
        g_BattleTargetSlotEntry->activeEffectFlags1 |= 0x80;
    }
    if (kind == 0xF) {
        g_BattleCurSlotState->activeEffectFlags1 &= 0xFFFE;
        g_BattleTargetSlotEntry->activeEffectFlags1 &= 0xFF7F;
    }
    BattleSetGearConditionMessage(kind, flags);
    return 1;
}
void BattleClearDefensePenalty(void) {
    g_BattleCurSlotState->defensePenaltyPercent = 0;
}
void BattleComputeGearAccessoryHealAmount(void) {
    BattleSlotState *pState = g_BattleCurSlotState;
    u32 product = pState->accessoryHealTenths * pState->maxHp;
    u32 amount = product / 10;

    g_BattleCurWorkBlock->slotStates[g_BattleCurSlotIndex] = BATTLE_SLOT_STATE_HP_HEAL;
    g_BattleCurWorkBlock->slotAmounts[g_BattleCurSlotIndex] = amount;
}
void BattleComputeGearRowHealAmount(void) {
    u32 product = g_BattleCurrentRow->power * g_BattleCurSlotState->maxHp;
    u32 amount = product / BATTLE_ACTION_POWER_FULL;

    g_BattleCurWorkBlock->slotStates[g_BattleCurSlotIndex] = BATTLE_SLOT_STATE_HP_HEAL;
    g_BattleCurWorkBlock->slotAmounts[g_BattleCurSlotIndex] = amount;
}
void BattleComputeGearRowEtherHealAmount(void) {
    s32 amount = g_BattleActingSlot->ether * g_BattleCurrentRow->power;

    g_BattleCurWorkBlock->slotStates[g_BattleCurSlotIndex] = BATTLE_SLOT_STATE_HP_HEAL;
    g_BattleCurWorkBlock->slotAmounts[g_BattleCurSlotIndex] = amount;
}
void BattleStartTargetHyperMode(void) {
    g_BattleTargetAttackLevel[0] = BATTLE_ATTACK_LEVEL_HYPER;
    g_BattleWorkBlock.slots[g_BattleCurSlotIndex].state.conditionTimers[BATTLE_CONDITION_TIMER_HYPER] = BATTLE_HYPER_TURNS;
}
void BattleComputeFuelLossAmount(void) {
    s32 product = g_BattleCurSlotState->maxFuel * g_BattleCurrentRow->power;
    s32 amount = product / BATTLE_ACTION_POWER_FULL;

    g_BattleCurWorkBlock->slotStates[g_BattleCurSlotIndex] = BATTLE_SLOT_STATE_FUEL_LOSS;
    g_BattleCurWorkBlock->slotAmounts[g_BattleCurSlotIndex] = amount;
}
void BattleComputeFuelGainAmount(void) {
    s32 product = g_BattleCurSlotState->maxFuel * g_BattleCurrentRow->power;
    s32 amount = product / BATTLE_ACTION_POWER_FULL;

    g_BattleCurWorkBlock->slotStates[g_BattleCurSlotIndex] = BATTLE_SLOT_STATE_FUEL_GAIN;
    g_BattleCurWorkBlock->slotAmounts[g_BattleCurSlotIndex] = amount;
}
void BattleClearGearConditions(void) {
    BattleSlotState *pState = g_BattleCurSlotState;
    BattleTableEntry *pSlot = g_BattleTargetSlotEntry;

    pState->activeEffectFlags1 &= 0xF80B;
    pSlot->disabledCommands &= ~BATTLE_COMMAND_BIT(BATTLE_COMMAND_INDEX_ABILITY);
}
s32 BattleIsGearAmmoForEquippedWeapon(u8 index) {
    BattleGearAmmoRecord *pRec = &g_BattleCurWorkBlock->gearAmmo[index];
    u8 weaponId = pRec->weaponId;
    u8 gearId = g_GameState.characters[CHARACTER_ID_BILLY].gearId;

    if (g_GameState.gears[gearId].weaponData[0].weaponId == weaponId ||
        g_GameState.gears[gearId].weaponData[1].weaponId == weaponId) {
        return 1;
    }
    return g_GameState.gears[gearId].weaponData[2].weaponId == weaponId;
}
void BattleLoadGearAmmo(u8 index) {
    BattleGearAmmoRecord *pRecord = &g_BattleCurWorkBlock->gearAmmo[index - AMMO_ITEM_ID_FIRST];
    u8 weaponId = pRecord->weaponId;
    u8 gearId = g_GameState.characters[CHARACTER_ID_BILLY].gearId;
    u8 weaponSlot;
    u8 i;

    if (g_GameState.gears[gearId].weaponData[0].weaponId == weaponId) {
        weaponSlot = 0;
    }
    if (g_GameState.gears[gearId].weaponData[1].weaponId == weaponId) {
        weaponSlot = 1;
    }
    if (g_GameState.gears[gearId].weaponData[2].weaponId == weaponId) {
        weaponSlot = 3;
    }
    g_GameState.gears[gearId].weaponData[weaponSlot].attack = pRecord->attack;
    g_GameState.gears[gearId].weaponData[weaponSlot].conditionKind = pRecord->conditionKind;
    g_GameState.gears[gearId].weaponData[weaponSlot].chance = pRecord->chance;
    g_GameState.gears[gearId].weaponData[weaponSlot].conditionKind = pRecord->conditionKind;
    g_GameState.gears[gearId].extraWeaponIds[weaponSlot] = index;
    g_GameState.gearPartsIds[0x6C + index] = pRecord->roundCount;
    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if ((g_BattleCurWorkBlock->slots + i)->characterId == CHARACTER_ID_BILLY) {
            g_BattleCurWorkBlock->slots[i].state.weaponData[weaponSlot].attack = pRecord->attack;
            g_BattleCurWorkBlock->slots[i].state.weaponData[weaponSlot].conditionKind = pRecord->conditionKind;
            g_BattleCurWorkBlock->slots[i].state.weaponData[weaponSlot].chance = pRecord->chance;
            g_BattleCurWorkBlock->slots[i].state.weaponData[weaponSlot].conditionKind = pRecord->conditionKind;
            g_BattleCurWorkBlock->slots[i].state.extraWeaponIds[weaponSlot] = index;
        }
    }
}
void BattleSpendGearAmmo(void) {
    s32 weaponId;

    switch (g_BattleCurWorkBlock->rowIndex) {
    case 0:
        weaponId = g_BattleActingSlotState->extraWeaponIds[0];
        if (g_GameState.gearWeaponAmmo[weaponId - AMMO_ITEM_ID_FIRST] != 0) {
            g_GameState.gearWeaponAmmo[weaponId - AMMO_ITEM_ID_FIRST] = g_GameState.gearWeaponAmmo[weaponId - AMMO_ITEM_ID_FIRST] + 0xFF;
        }
        break;
    case 3:
    case 4:
    case 5:
    case 6:
    case 7:
    case 8:
    case 9:
    case 10:
    case 11:
    case 12:
    case 13:
    case 14:
        weaponId = g_BattleActingSlotState->extraWeaponIds[0];
        if (g_GameState.gearWeaponAmmo[weaponId - AMMO_ITEM_ID_FIRST] != 0) {
            g_GameState.gearWeaponAmmo[weaponId - AMMO_ITEM_ID_FIRST] = g_GameState.gearWeaponAmmo[weaponId - AMMO_ITEM_ID_FIRST] + 0xFF;
        }
        weaponId = g_BattleActingSlotState->extraWeaponIds[3];
        if (g_GameState.gearWeaponAmmo[weaponId - AMMO_ITEM_ID_FIRST] != 0) {
            g_GameState.gearWeaponAmmo[weaponId - AMMO_ITEM_ID_FIRST] = g_GameState.gearWeaponAmmo[weaponId - AMMO_ITEM_ID_FIRST] + 0xFF;
        }
        break;
    case 15:
        weaponId = g_BattleActingSlotState->extraWeaponIds[0];
        if (g_GameState.gearWeaponAmmo[weaponId - AMMO_ITEM_ID_FIRST] != 0) {
            g_GameState.gearWeaponAmmo[weaponId - AMMO_ITEM_ID_FIRST] = g_GameState.gearWeaponAmmo[weaponId - AMMO_ITEM_ID_FIRST] + 0xFF;
        }
        break;
    case 2:
    case 17:
        weaponId = g_BattleActingSlotState->extraWeaponIds[3];
        if (g_GameState.gearWeaponAmmo[weaponId - AMMO_ITEM_ID_FIRST] != 0) {
            g_GameState.gearWeaponAmmo[weaponId - AMMO_ITEM_ID_FIRST] = g_GameState.gearWeaponAmmo[weaponId - AMMO_ITEM_ID_FIRST] + 0xFF;
        }
        break;
    case 1:
    case 16:
    default:
        return;
    }
}
void BattleSetGearConditionMessage(u8 kind, u16 flag) {
    switch (kind) {
    case BATTLE_GEAR_CONDITION_KIND_FLAGS1:
        switch (flag) {
        case 0x400:
            g_BattleCurWorkBlock->messageStringId = 0x24;
            break;
        case 0x200:
            g_BattleCurWorkBlock->messageStringId = 0x25;
            break;
        case 0x100:
            g_BattleCurWorkBlock->messageStringId = 0x26;
            break;
        case 0x80:
            g_BattleCurWorkBlock->messageStringId = 0x27;
            break;
        case 0x40:
            g_BattleCurWorkBlock->messageStringId = 0x28;
            break;
        case 0x20:
            g_BattleCurWorkBlock->messageStringId = 0x29;
            break;
        case 0x10:
            g_BattleCurWorkBlock->messageStringId = 0x2A;
            break;
        case 4:
            g_BattleCurWorkBlock->messageStringId = 0x2B;
            break;
        }
        break;
    case BATTLE_GEAR_CONDITION_KIND_FLAGS2:
        switch (flag) {
        case 0x1000:
            g_BattleCurWorkBlock->messageStringId = 0x2D;
            break;
        case 0x800:
            g_BattleCurWorkBlock->messageStringId = 0x2E;
            break;
        case 0x400:
            g_BattleCurWorkBlock->messageStringId = 0x2F;
            break;
        case 0x40:
            g_BattleCurWorkBlock->messageStringId = 0x15;
            break;
        case 0x20:
            g_BattleCurWorkBlock->messageStringId = 0x16;
            break;
        case 8:
        case 2:
            g_BattleCurWorkBlock->messageStringId = 0x19;
            break;
        case 4:
        case 1:
            g_BattleCurWorkBlock->messageStringId = 0x1A;
            break;
        }
        break;
    case BATTLE_GEAR_CONDITION_KIND_FLAGS3:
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
