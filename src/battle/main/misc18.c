#include "common.h"
#include "main/game.h"
#include "battle/actor.h"


// The timer index the flag-to-timer mapping leaves when a condition flag owns no timer.
#define BATTLE_CONDITION_TIMER_INDEX_NONE 0xF

// The percent chance BattleRollCounterAttack takes to swap the acting and the target
// slot; a target whose characterId is 0 is rolled against the higher one.
#define BATTLE_COUNTER_CHANCE_PERCENT 50
#define BATTLE_COUNTER_CHANCE_PERCENT_CHARACTER_0 60

// The countdown BattleComputeTurnCountdown hands back: a base minus this much per point of agility the
// slot is short of its row's, floored at the base minus the minimum, then jittered by a rand()
// 0..7 shifted down by BATTLE_ACTION_COUNTDOWN_JITTER.
#define BATTLE_ACTION_COUNTDOWN_BASE 165
#define BATTLE_ACTION_COUNTDOWN_MIN 5
#define BATTLE_ACTION_COUNTDOWN_PER_AGILITY 9
#define BATTLE_ACTION_COUNTDOWN_JITTER 4

// The attack amount factor BattleComputeActionAttackValue scales by is a rate in quarters of full:
// it starts at full and every product it scales is divided by it. An effect flag raises it one
// quarter above full.
#define BATTLE_ATTACK_FACTOR_FULL 4
#define BATTLE_ATTACK_FACTOR_RAISED (BATTLE_ATTACK_FACTOR_FULL + 1)

// The row's power is in twentieths: `hp * power / this` leaves the action's amount unchanged.

// The agility stat's cap: BattlePatchInitialPartyStats clamps an agility its equipment bonuses
// pushed past it back down to it.

// The agility BattlePatchInitialPartyStats puts character 8's stat back to.
#define BATTLE_STAT_AGILITY_RESET 7

// The statBonuses indexes that feed agility: BattlePatchInitialPartyStats re-adds them for the
// weight deltas the slot is carrying.
#define BATTLE_AGILITY_BONUS_COUNT 4

// The g_BattleRevivedSlotFlags bit BattleApplyItemToSlot sets when a slot's script condition
// skips the row, and BattleRunItemAction then reads to queue its own action instead.
#define BATTLE_ITEM_NO_EFFECT_FLAG 0x8000

// The two per-actor action row tables BattleWorkBlock carries (see BattleRow): the character one
// at +0x1058 with 0x5F0 bytes per actor, the gear one at +0x2228 with 0x690. rowIndex picks the
// row in either.
#define BATTLE_CHAR_ROW_OFFSET 0x1058
#define BATTLE_GEAR_ROW_OFFSET 0x2228

extern u16 g_BattleSavedDisabledCommands[];
extern u8 g_BattleAgilityPenalties[];
extern u8 g_BattleActorCharIds[];
extern BattleWorkBlock *g_BattleCurWorkBlock;
extern BattleRow *g_BattleCurrentRow;
extern BattleTableEntry *g_BattleActingSlot;
extern u8 g_BattlePartyMemberCount;
extern BattleTableEntry *g_BattleTargetSlotEntry;
extern u8 g_BattleActingSlotIndex;
extern u8 g_BattleCurSlotIndex;
extern u8 g_BattleAmountThirdFlag;
extern BattleSlotState *g_BattleActingSlotState;
extern BattleSlotState *g_BattleCurSlotState;

extern u8 g_BattleOutOfAmmoFlag;

extern u16 g_BattleActionParam;
extern u16 g_BattleRevivedSlotFlags;
extern s32 g_BattleSlotAmounts[];
extern u8 g_BattleSlotStates[];

// The per-slot byte at +0x56 of the same 0x170-byte slot family (BattleTableEntry.characterId),
// which BattleApplyItemToSlot rebuilds from this base rather than reading through the entry it holds.
extern u8 g_BattleSlotCharacterIds[];
// The byte just before g_BattleCommandCellUses, set to 0x30 with that word's 0x8000 bit.
extern u8 g_BattleActionMessageId;
extern void BattleRestoreEtherRowTargets(u8, u8);

// The 0x170-byte per-slot condition table. Its flag word sits at +0x8A
// (BattleTableEntry::accessoryEffectFlags4) and its timer bytes at +0x15C, which the original
// reaches through a second base of its own.
extern BattleTableEntry g_BattleWorkBlock[];
extern u8 g_BattleSlotStateFlags[][0x170];
extern u8 g_BattleSlotConditionTimer1[][0x170];
// The per-slot byte at +0x02 of the same 0x170-byte slot family: BattleComputeActionAttackValue scales a
// character 8 slot's action amount by it / 4.
extern u8 g_BattleSlotEtherAmplifications[][0x170];

// Per-slot entry of the table at 0x800D220E: one word per battle slot, 0x10
// bytes apart. Only the word at +0 is read here.
typedef struct {
    /* 0x0 */ u16 unk0;
    /* 0x2 */ u8 unk2[0xE];
} BattleSlotWordEntry; // Size: 0x10

extern BattleSlotWordEntry D_800D220E[];

extern s32 rand(void);
extern s8 BattleTryApplySlotCondition(u8, u8, u16);
extern void BattleSetSlotConditionTimer(u8, u8, u16, s32);
extern void BattleApplyItemToSlot(u8, u8);
extern void BattleEndItemsOnlyIfNoOtherActive(void);
extern u8 BattleCanMakeSlotItemsOnly(void);
extern void BattleSetConditionMessage(u8, u16);
extern void BattleBoostAmountByAllyHp(u16 *);

void BattleApplyScriptConditionTimer(void) {
    s8 applied = BattleTryApplySlotCondition(g_BattleCurrentRow->chance, g_BattleCurrentRow->conditionKind,
                           g_BattleCurrentRow->conditionFlags);

    if (g_BattleCurrentRow->actionFlags & 0x4000) {
        BattleSetSlotConditionTimer(g_BattleCurSlotIndex, g_BattleCurrentRow->conditionKind, g_BattleCurrentRow->conditionFlags, BATTLE_CONDITION_TIMER_FIXED_COUNT);
    } else {
        BattleSetSlotConditionTimer(g_BattleCurSlotIndex, g_BattleCurrentRow->conditionKind, g_BattleCurrentRow->conditionFlags,
                      g_BattleCurrentRow->power);
        if (applied != 1) {
            BattleWorkBlock *pWork = g_BattleCurWorkBlock;

            pWork->slotStates[g_BattleCurSlotIndex] = BATTLE_SLOT_STATE_SKIPPED;
        }
    }
}
void BattleApplyActorConditionTimer(void) {
    BattleTableEntry *pActor = g_BattleActingSlot;

    if (BattleTryApplySlotCondition(pActor->chance, pActor->conditionKind, pActor->flags) == 1) {
        BattleRow *pRow = g_BattleCurrentRow;

        BattleSetSlotConditionTimer(g_BattleCurSlotIndex, pRow->conditionKind, pRow->conditionFlags, BATTLE_CONDITION_TIMER_FIXED_COUNT);
    }
}
void BattleRollAndClearTargetConditions(void) {
    u8 chance = g_BattleCurrentRow->chance;

    if (chance < rand() % BATTLE_PERCENT_ROLL_RANGE) {
        g_BattleCurWorkBlock->slotStates[g_BattleCurSlotIndex] = BATTLE_SLOT_STATE_SKIPPED;
    } else {
        if (g_BattleCurrentRow->conditionKind & 0x80) {
            g_BattleTargetSlotEntry->activeEffectFlags1 &= 0xC000;
        }
        if (g_BattleCurrentRow->conditionKind & 0x40) {
            g_BattleTargetSlotEntry->activeEffectFlags2 = 0;
            g_BattleTargetSlotEntry->disabledCommands &= 0xFFDF;
        }
        if (g_BattleCurrentRow->conditionKind & 0x20) {
            g_BattleTargetSlotEntry->activeEffectFlags3 = 0;
        }
        if (g_BattleCurrentRow->conditionKind & 0x10) {
            g_BattleTargetSlotEntry->activeEffectFlags4 = 0;
        }
        if (g_BattleCurrentRow->conditionKind & 0x8) {
            g_BattleTargetSlotEntry->activeEffectFlags7 = 0;
        }
    }
}
void BattleRollDrainAction(void) {
    u8 chance;
    u16 base;
    u16 amount;

    switch (g_BattleCurrentRow->chanceSource) {
    case 0:
        chance = g_BattleActingSlot->conditionChance;
        break;
    case 1:
        chance = g_BattleCurrentRow->chance;
        break;
    }

    if (chance < rand() % BATTLE_PERCENT_ROLL_RANGE) {
        g_BattleCurWorkBlock->slotStates[g_BattleCurSlotIndex] = BATTLE_SLOT_STATE_SKIPPED;
        return;
    }

    switch (g_BattleCurrentRow->amountSource) {
    case 0:
        base = g_BattleActingSlot->maxHp;
        break;
    case 1:
        base = g_BattleTargetSlotEntry->maxHp;
        break;
    case 2:
        base = g_BattleActingSlot->maxMp;
        break;
    case 3:
        base = g_BattleTargetSlotEntry->maxMp;
        break;
    }

    amount = base * g_BattleCurrentRow->power / BATTLE_ACTION_POWER_FULL;
    if (g_BattleCurrentRow->amountSource == 5) {
        amount = g_BattleTargetSlotEntry->hp - 1;
    }

    switch (g_BattleCurrentRow->amountSource) {
    case 0:
    case 1:
    case 5:
        g_BattleCurWorkBlock->slotStates[g_BattleActingSlotIndex] = 2;
        g_BattleCurWorkBlock->slotStates[g_BattleCurSlotIndex] = 0;
        g_BattleCurWorkBlock->slotAmounts[g_BattleActingSlotIndex] = amount;
        g_BattleCurWorkBlock->slotAmounts[g_BattleCurSlotIndex] = amount;
        break;
    case 2:
    case 3:
        if ((g_BattleTargetSlotEntry->activeEffectFlags4 | g_BattleTargetSlotEntry->accessoryEffectFlags4) & 0x200) {
            g_BattleCurWorkBlock->slotStates[g_BattleCurSlotIndex] = BATTLE_SLOT_STATE_SKIPPED;
            return;
        }
        g_BattleCurWorkBlock->slotStates[g_BattleActingSlotIndex] = 3;
        g_BattleCurWorkBlock->slotStates[g_BattleCurSlotIndex] = 1;
        g_BattleCurWorkBlock->slotAmounts[g_BattleActingSlotIndex] = amount;
        g_BattleCurWorkBlock->slotAmounts[g_BattleCurSlotIndex] = amount;
        break;
    default:
        return;
    }
}
void BattleRollFormulaDamage(void) {
    u8 chance;

    switch (g_BattleCurrentRow->chanceSource) {
    case 0:
        chance = g_BattleActingSlot->conditionChance;
        break;
    case 1:
        chance = g_BattleCurrentRow->chance;
        break;
    }

    if (chance < rand() % BATTLE_PERCENT_ROLL_RANGE) {
        g_BattleCurWorkBlock->slotStates[g_BattleCurSlotIndex] = BATTLE_SLOT_STATE_SKIPPED;
        return;
    }

    g_BattleCurWorkBlock->slotStates[g_BattleCurSlotIndex] = 0;

    switch (g_BattleCurrentRow->amountSource) {
    case 0:
        if (g_BattleCurWorkBlock->slots[g_BattleCurSlotIndex].state.flags & BATTLE_SLOT_GEAR_STATUS_FLAG) {
            g_BattleCurWorkBlock->slotAmounts[g_BattleCurSlotIndex] =
                ((BattleSlotState *)g_BattleCurSlotState)->hp / g_BattleCurrentRow->power;
        } else {
            g_BattleCurWorkBlock->slotAmounts[g_BattleCurSlotIndex] =
                g_BattleTargetSlotEntry->hp / g_BattleCurrentRow->power;
        }
        break;
    case 1:
        if (g_BattleCurWorkBlock->slots[g_BattleCurSlotIndex].state.flags & BATTLE_SLOT_GEAR_STATUS_FLAG) {
            g_BattleCurWorkBlock->slotAmounts[g_BattleCurSlotIndex] = ((BattleSlotState *)g_BattleCurSlotState)->hp - 1;
        } else {
            g_BattleCurWorkBlock->slotAmounts[g_BattleCurSlotIndex] = g_BattleTargetSlotEntry->hp - 1;
        }
        break;
    case 2:
        if (g_BattleCurWorkBlock->slots[g_BattleActingSlotIndex].state.flags & BATTLE_SLOT_GEAR_STATUS_FLAG) {
            g_BattleCurWorkBlock->slotAmounts[g_BattleCurSlotIndex] =
                g_BattleActingSlotState->maxHp - g_BattleActingSlotState->hp;
        } else {
            g_BattleCurWorkBlock->slotAmounts[g_BattleCurSlotIndex] =
                g_BattleActingSlot->maxHp - g_BattleActingSlot->hp;
        }
        break;
    case 3:
        g_BattleCurWorkBlock->slotAmounts[g_BattleCurSlotIndex] = g_BattleTargetSlotEntry->mp * BATTLE_MP_SCALE;
        break;
    case 4:
        g_BattleCurWorkBlock->slotAmounts[g_BattleCurSlotIndex] = 1;
        break;
    case 5:
        g_BattleCurWorkBlock->slotAmounts[g_BattleCurSlotIndex] = g_BattleTargetSlotEntry->hp;
        break;
    case 6:
        g_BattleCurWorkBlock->slotStates[g_BattleCurSlotIndex] = 0;
        if (g_BattleWorkBlock[g_BattleCurSlotIndex].state.flags & BATTLE_SLOT_GEAR_STATUS_FLAG) {
            g_BattleCurWorkBlock->slotAmounts[g_BattleCurSlotIndex] = ((BattleSlotState *)g_BattleCurSlotState)->maxHp;
            if (((BattleSlotState *)g_BattleCurSlotState)->maxHp > BATTLE_HP_MAX) {
                ((BattleSlotState *)g_BattleCurSlotState)->maxHp = BATTLE_HP_MAX;
            }
        } else {
            g_BattleCurWorkBlock->slotAmounts[g_BattleCurSlotIndex] = g_BattleTargetSlotEntry->maxHp;
            if (g_BattleTargetSlotEntry->maxHp > BATTLE_HP_MAX) {
                g_BattleTargetSlotEntry->maxHp = BATTLE_HP_MAX;
            }
        }
        break;
    case 7:
        if (g_BattleCurWorkBlock->slots[g_BattleCurSlotIndex].state.flags & BATTLE_SLOT_GEAR_STATUS_FLAG) {
            g_BattleCurWorkBlock->slotStates[g_BattleCurSlotIndex] = BATTLE_SLOT_STATE_SKIPPED;
        } else {
            g_BattleTargetSlotEntry->activeEffectFlags1 |= 1;
            g_BattleTargetSlotEntry->activeEffectFlags2 |= 1;
        }
        break;
    }
}
// Scales the action's two power values by element: up when the attacker's element strengthens it or
// meets the target's weakness, down when the target resists it. The element masks are 1, 2, 4 and 8,
// and 1 opposes 2 as 4 opposes 8.
void BattleApplyElementAffinity(u16 *pAttack, u16 *pDefense, u8 *pHitResult) {
    u8 defenderInGear;
    u8 attackerInGear;
    u8 attackElement;
    u8 defenseElement;
    s8 isEther = 0;
    u8 usesGrantedElement = 0;
    s8 hasResist;
    u8 grantedElement;
    u16 flags;
    s8 attackScale;
    u8 defenseScale;

    defenderInGear = g_BattleCurWorkBlock->slots[g_BattleCurSlotIndex].state.flags >> 7;
    attackElement = g_BattleCurrentRow->element & 0x3F;
    defenseElement = g_BattleTargetSlotEntry->element & 0x3F;
    attackerInGear = g_BattleCurWorkBlock->slots[g_BattleActingSlotIndex].state.flags >> 7;
    if (attackerInGear == 0) {
        flags = g_BattleActingSlot->activeEffectFlags7 | g_BattleActingSlot->accessoryEffectFlags7;
    } else {
        flags = g_BattleActingSlotState->activeEffectFlags3 | g_BattleActingSlotState->accessoryEffectFlags3;
    }
    flags >>= 12;
    grantedElement = flags;
    if (g_BattleCurrentRow->actionFlags & 0x100) {
        isEther = 1;
    }
    if (attackElement == 0) {
        if (grantedElement != 0) {
            attackElement = grantedElement;
        }
    }
    if (attackElement & grantedElement) {
        usesGrantedElement = 1;
    }
    attackScale = 10;
    defenseScale = 10;
    if (attackElement & defenseElement) {
        if (g_BattleTargetSlotEntry->element & 0x40) {
            attackScale = 0x12;
        } else {
            attackScale = 0xF;
        }
        if (usesGrantedElement) {
            attackScale += 2;
        }
    }
    hasResist = 0;
    if (defenderInGear == 0) {
        defenseElement = ((g_BattleTargetSlotEntry->activeEffectFlags7 | g_BattleTargetSlotEntry->accessoryEffectFlags7) & 0xF00) >> 8;
        flags = g_BattleTargetSlotEntry->activeEffectFlags7 | g_BattleTargetSlotEntry->accessoryEffectFlags7;
        if (flags & 2) {
            hasResist = 1;
        }
    } else {
        defenseElement = ((((BattleSlotState *)g_BattleCurSlotState)->activeEffectFlags3 |
                    ((BattleSlotState *)g_BattleCurSlotState)->accessoryEffectFlags3) & 0xF00) >> 8;
        flags = ((BattleSlotState *)g_BattleCurSlotState)->activeEffectFlags3 |
                ((BattleSlotState *)g_BattleCurSlotState)->accessoryEffectFlags3;
        if (flags & 2) {
            hasResist = 1;
        }
    }
    if (attackElement & defenseElement) {
        if (isEther) {
            attackScale -= 3;
            if (flags & 4) {
                attackScale -= 3;
            }
            if (flags & 8) {
                *pHitResult = 4;
            }
        }
    }
    if (attackElement & defenseElement) {
        if (hasResist) {
            attackScale -= 3;
            if (flags & 4) {
                attackScale -= 3;
            }
            if (flags & 8) {
                *pHitResult = 4;
            }
        }
    }
    flags = defenseElement << 8;
    switch (attackElement) {
    case 8:
        if (flags & 0x400) {
            attackScale += 3;
        }
        break;
    case 4:
        if (flags & 0x800) {
            attackScale += 3;
        }
        break;
    case 2:
        if (flags & 0x100) {
            attackScale += 3;
        }
        break;
    case 1:
        if (flags & 0x200) {
            attackScale += 3;
        }
        break;
    }
    if (attackScale < 1) {
        attackScale = 1;
    }
    if (defenseScale == 0) {
        defenseScale = 1;
    }
    *pAttack = *pAttack * attackScale / 10;
    *pDefense = defenseScale * *pDefense / 10;
    if (g_BattleActingSlot->accessoryEffectFlags5 & 0x10) {
        *pAttack += *pAttack / 5;
    }
    if (g_BattleTargetSlotEntry->accessoryEffectFlags5 & 0x10) {
        *pDefense += *pDefense / 5;
    }
}















void BattleRollWeakenedEther(void) {
    s32 percent = g_BattleActingSlot->ether + g_BattleCurrentRow->chanceBonus;

    if (rand() % BATTLE_PERCENT_ROLL_RANGE >= percent) {
        g_BattleCurWorkBlock->messageStringId = 0x38;
        g_BattleAmountThirdFlag = 1;
    }
}
void BattleRollCounterAttack(void) {
    BattleTableEntry *pTarget;
    u8 *pBase;
    BattleTableEntry *pActor;
    BattleTableEntry *pOldActing;
    u16 flags;
    u8 actingIndex;
    u8 oldActingIndex;
    u8 targetIndex;
    s32 chance;

    pTarget = g_BattleTargetSlotEntry;
    if (pTarget->activeEffectFlags1 & 0xA000) {
        return;
    }
    flags = pTarget->activeEffectFlags2;
    if (flags & 0x1000) {
        return;
    }
    actingIndex = g_BattleActingSlotIndex;
    if (actingIndex < MAX_PARTY_MEMBERS && !(flags & 0x2000)) {
        return;
    }
    if (!(pTarget->activeEffectFlags4 & 0x1000)) {
        return;
    }
    flags = g_BattleCurrentRow->actionFlags;
    if (flags & 0x2000) {
        return;
    }
    if (flags & BATTLE_ROW_FLAG_ETHER_ACTION) {
        return;
    }
    pBase = (u8 *)g_BattleCurWorkBlock->slots;
    pActor = (BattleTableEntry *)(pBase + actingIndex * sizeof(*pActor));
    if (pActor->state.flags & BATTLE_SLOT_GEAR_STATUS_FLAG) {
        return;
    }
    chance = BATTLE_COUNTER_CHANCE_PERCENT;
    if (pTarget->characterId == 0) {
        chance = BATTLE_COUNTER_CHANCE_PERCENT_CHARACTER_0;
    }
    if (chance < rand() % BATTLE_PERCENT_ROLL_RANGE) {
        return;
    }
    if (g_BattleCurrentRow->opcode == 2) {
        return;
    }
    targetIndex = g_BattleCurSlotIndex;
    oldActingIndex = g_BattleActingSlotIndex;
    pOldActing = g_BattleActingSlot;
    g_BattleActingSlotIndex = targetIndex;
    g_BattleActingSlot = g_BattleTargetSlotEntry;
    g_BattleTargetSlotEntry = pOldActing;
    g_BattleCurSlotIndex = oldActingIndex;
    // row table at +0x1378, 0x5F0 bytes per slot (inside BattleWorkBlock's
    // unk450, so it is reached by offset)
    g_BattleCurrentRow = (BattleRow *)((u8 *)g_BattleCurWorkBlock + g_BattleActingSlotIndex * BATTLE_ACTOR_ROW_STRIDE + 0x1378);
    g_BattleCurWorkBlock->slotStates[g_BattleActingSlotIndex] = 7;
    g_BattleCurWorkBlock->slotAmounts[g_BattleActingSlotIndex] = 0;
    g_BattleCurWorkBlock->messageStringId = 0x34;
}
// Rolls whether the action lands: 1 hit, 2 guarded, 3 miss, 5 counterattack. With
// d = hit + hitModifier - evade, rand() % 100 - d misses at 90 and up, moved by the difference of the
// two sides' bonuses; a second roll the same way at 85 guards. A guarding target guards 95 times in 100.
s32 BattleRollHitResult(void) {
    s16 hit;
    s16 evade;
    s16 hitBonus;
    s16 evadeBonus;
    u16 flags;
    s16 diff;
    s16 roll;
    s16 limit;

    hit = g_BattleActingSlot->hit;
    evade = g_BattleTargetSlotEntry->evade;
    hitBonus = 0;
    evadeBonus = 0;

    if ((g_BattleCurrentRow->actionFlags & 0x40) != 0 &&
        (g_BattleSlotStateFlags[g_BattleCurSlotIndex][0] & 0x80) != 0) {
        return 3;
    }

    if (g_BattleActingSlot->characterId == 4) {
        if ((g_BattleCurrentRow->weaponSlotFlags & 0x80) != 0 &&
            g_GameState.gearPartsIds[0x6C + g_BattleActingSlot->extraWeaponIds[0]] == 0) {
            g_BattleOutOfAmmoFlag = 1;
            return 3;
        }
        if ((g_BattleCurrentRow->weaponSlotFlags & 0x10) != 0 &&
            g_GameState.gearPartsIds[0x6C + g_BattleActingSlot->extraWeaponIds[3]] == 0) {
            g_BattleOutOfAmmoFlag = 1;
            return 3;
        }
    }

    if ((g_BattleCurrentRow->actionFlags & 0x200) != 0) {
        if ((g_BattleTargetSlotEntry->blockFlags & 0x8) != 0) {
            return 3;
        }
        if ((g_BattleSlotStateFlags[g_BattleCurSlotIndex][0] & 0x80) != 0) {
            return 3;
        }
    }

    if ((g_BattleCurrentRow->actionFlags & 0x1000) != 0) {
        return 3;
    }
    flags = g_BattleTargetSlotEntry->activeEffectFlags3 | g_BattleTargetSlotEntry->accessoryEffectFlags3;
    if ((flags & 0x100) != 0) {
        return 3;
    }
    if ((g_BattleTargetSlotEntry->activeEffectFlags1 & 0x2000) != 0) {
        return 1;
    }
    if ((g_BattleTargetSlotEntry->activeEffectFlags2 & 0x1000) != 0) {
        return 1;
    }
    if ((g_BattleCurrentRow->actionFlags & 0x8000) != 0) {
        return 1;
    }
    if ((g_BattleCurrentRow->actionFlags & 0x2) != 0) {
        return 5;
    }

    if ((g_BattleActingSlot->activeEffectFlags1 & 0x400) != 0) {
        hitBonus -= 50;
    }
    if ((g_BattleActingSlot->activeEffectFlags3 | g_BattleActingSlot->accessoryEffectFlags3) & 0x1000) {
        hitBonus += 30;
    }
    if ((flags & 0x800) != 0) {
        evadeBonus += 50;
    }

    diff = hit + (s8)g_BattleCurrentRow->hitModifier - evade;
    if ((g_BattleCurWorkBlock->slots[g_BattleCurSlotIndex].state.flags & 1) != 0) {
        if (rand() % BATTLE_PERCENT_ROLL_RANGE < 95) {
            return 2;
        }
        return 1;
    }
    if ((flags & 0x20) != 0) {
        if ((s16)(rand() % BATTLE_PERCENT_ROLL_RANGE - diff) >= 50) {
            return 3;
        }
        return 1;
    }
    if ((g_BattleTargetSlotEntry->activeEffectFlags3 | g_BattleTargetSlotEntry->accessoryEffectFlags3) & 0x40) {
        if ((s16)(rand() % BATTLE_PERCENT_ROLL_RANGE - diff) >= 50) {
            return 2;
        }
        return 1;
    }
    roll = rand() % BATTLE_PERCENT_ROLL_RANGE - diff;
    limit = evadeBonus - 90;
    if (roll >= (s16)(hitBonus - limit)) {
        return 3;
    }
    roll = rand() % BATTLE_PERCENT_ROLL_RANGE - diff;
    limit = evadeBonus - 85;
    if (roll >= (s16)(hitBonus - limit)) {
        return 2;
    }
    return 1;
}
s16 BattleComputeActionAttackValue(void) {
    u8 weaponAttacks[5];
    u16 amount;
    u16 total;
    u16 attack;
    u16 ether;
    u16 pair;
    u8 factor;
    u8 i;

    if (g_BattleCurWorkBlock->slots[g_BattleActingSlotIndex].state.flags & BATTLE_SLOT_GEAR_STATUS_FLAG) {
        for (i = 0; i < 3; i++) {
            weaponAttacks[i] = g_BattleActingSlotState->weaponData[i].attack;
        }
        attack = g_BattleActingSlotState->engineOutput * g_BattleActingSlotState->attack;
        if ((g_BattleActingSlotState->activeEffectFlags2 | g_BattleActingSlotState->accessoryEffectFlags2) & 0x1000) {
            attack = attack + g_BattleActingSlotState->engineOutput * 2;
        }
    } else {
        for (i = 0; i < 4; i++) {
            weaponAttacks[i] = ((GameCharacter *)g_BattleActingSlot)->slots[i].attack;
        }
        attack = g_BattleActingSlot->attack;
    }

    ether = g_BattleActingSlot->ether;
    total = 0;
    if (g_BattleCurrentRow->weaponSlotFlags & 0x80) {
        total += weaponAttacks[0];
    }
    if (g_BattleCurrentRow->weaponSlotFlags & 0x40) {
        total += weaponAttacks[1];
    }
    if (g_BattleCurrentRow->weaponSlotFlags & 0x20) {
        total += weaponAttacks[2];
    }
    if (g_BattleCurrentRow->weaponSlotFlags & 0x10) {
        total += weaponAttacks[3];
    }
    if (g_BattleCurrentRow->weaponSlotFlags & 0x08) {
        total += weaponAttacks[4];
    }
    if ((g_BattleActingSlot->activeEffectFlags7 | g_BattleActingSlot->accessoryEffectFlags7) & 1) {
        total += (u16)total >> 1;
    }

    if (g_BattleCurrentRow->actionFlags & BATTLE_ROW_FLAG_ETHER_ACTION) {
        factor = BATTLE_ATTACK_FACTOR_FULL;
        if ((g_BattleActingSlot->activeEffectFlags4 | g_BattleActingSlot->accessoryEffectFlags4) & 0x8000) {
            factor = BATTLE_ATTACK_FACTOR_RAISED;
        }
        if (g_BattleActingSlot->activeEffectFlags2 & 0x400) {
            factor--;
        }
        ether = (u16)ether * factor / BATTLE_ATTACK_FACTOR_FULL;
        if ((g_BattleActingSlot->activeEffectFlags4 | g_BattleActingSlot->accessoryEffectFlags4) & 0x2000) {
            ether = (u16)ether * 2;
        }
    } else if ((g_BattleCurWorkBlock->slots[g_BattleActingSlotIndex].state.flags & BATTLE_SLOT_GEAR_STATUS_FLAG) == 0) {
        pair = g_BattleActingSlot->activeEffectFlags3 | g_BattleActingSlot->accessoryEffectFlags3;
        factor = BATTLE_ATTACK_FACTOR_FULL;
        if (pair & 0x2000) {
            factor = BATTLE_ATTACK_FACTOR_RAISED;
        }
        if (g_BattleActingSlot->activeEffectFlags1 & 0x200) {
            factor--;
        }
        if (pair & 0x400) {
            factor = factor + 10;
            factor = factor - g_BattleActingSlot->hp / (g_BattleActingSlot->maxHp / 10);
        }
        attack = attack * factor / BATTLE_ATTACK_FACTOR_FULL;
    }

    if (g_BattleCurrentRow->actionFlags & 0x20) {
        attack = 0;
    }

    switch (g_BattleCurrentRow->amountSource) {
    case 0:
        amount = total + attack;
        break;
    case 1:
        amount = ether;
        break;
    case 2:
        if (g_BattleActingSlot->characterId == 4) {
            total = (u16)total * 6 / 10;
        }
        if (g_BattleCurrentRow->actionFlags & BATTLE_ROW_FLAG_ETHER_ACTION) {
            amount = ether * g_BattleCurrentRow->power / BATTLE_ACTION_POWER_FULL;
        } else {
            amount = (total + attack) * g_BattleCurrentRow->power / BATTLE_ACTION_POWER_FULL;
        }
        break;
    }

    if (g_BattleActingSlotIndex < MAX_PARTY_MEMBERS) {
        if (g_BattleActingSlot->characterId == 7) {
            BattleBoostAmountByAllyHp(&amount);
        }
        if (g_BattleActingSlot->characterId == 4 || (g_BattleCurrentRow->element & 0x20)) {
            if (g_BattleTargetSlotEntry->element & 0x20) {
                amount += (u16)amount >> 2;
            }
            if ((*(u32 *)&g_BattleTargetSlotEntry->element & 0x60) == 0x60) {
                amount += (u16)amount >> 2;
            }
        }
        if (g_BattleActingSlot->characterId == 8 && (g_BattleSlotStateFlags[g_BattleActingSlotIndex][0] & 0x80) == 0 &&
            (g_BattleCurrentRow->actionFlags & BATTLE_ROW_FLAG_ETHER_ACTION)) {
            amount = amount * g_BattleSlotEtherAmplifications[g_BattleActingSlotIndex][0] / 4;
        }
        if (g_BattleActingSlot->characterId == 10) {
            amount += amount / 5;
        }
        if ((g_BattleCurrentRow->element & 0x10) && (g_BattleTargetSlotEntry->element & 0x10)) {
            amount += (u16)amount >> 2;
            if (g_BattleTargetSlotEntry->element & 0x10) {
                amount += (u16)amount >> 2;
            }
        }
    }
    return (s16)amount;
}
s16 BattleComputeActionDefenseValue(void) {
    u16 value;
    u16 amount;
    u16 stat;
    u8 i;
    u8 count;
    u16 result;

    if (g_BattleCurWorkBlock->slots[g_BattleCurSlotIndex].state.flags & BATTLE_SLOT_GEAR_STATUS_FLAG) {
        value = g_BattleCurSlotState->baseDefense;
    } else {
        amount = g_BattleTargetSlotEntry->defense;
        value = g_BattleTargetSlotEntry->defenseFromAccessories;
    }

    stat = g_BattleTargetSlotEntry->etherDefense;
    if (g_BattleCurrentRow->actionFlags & BATTLE_ROW_FLAG_ETHER_ACTION) {
        if ((g_BattleTargetSlotEntry->activeEffectFlags4 | g_BattleTargetSlotEntry->accessoryEffectFlags4) & 0x4000) {
            stat = stat + (u32)stat * 2;
            stat = stat >> 1;
        }
    } else {
        if ((g_BattleCurWorkBlock->slots[g_BattleCurSlotIndex].state.flags & BATTLE_SLOT_GEAR_STATUS_FLAG) == 0 &&
            ((g_BattleTargetSlotEntry->activeEffectFlags3 | g_BattleTargetSlotEntry->accessoryEffectFlags3) & 0x100)) {
            amount = (u32)amount * 3 >> 1;
        }
    }
    if (g_BattleCurWorkBlock->slots[g_BattleCurSlotIndex].state.flags & BATTLE_SLOT_GEAR_STATUS_FLAG) {
        amount = 0;
    }

    switch (g_BattleCurrentRow->defenseSource) {
    case 0:
        result = value + amount;
        break;
    case 1:
        result = stat;
        break;
    case 2:
        result = value;
        break;
    }

    if (g_BattleCurWorkBlock->slots[g_BattleCurSlotIndex].state.flags & BATTLE_SLOT_GEAR_STATUS_FLAG) {
        return (s16)result;
    }

    count = 0;
    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (g_BattleCurWorkBlock->slots[i].activeEffectFlags1 & 0x8000) {
            count++;
        }
    }

    if (g_BattleTargetSlotEntry->accessoryEffectFlags5 & 0x4) {
        if (count != 0 && (g_BattleCurrentRow->actionFlags & BATTLE_ROW_FLAG_ETHER_ACTION) == 0) {
            result = (u16)result * (4 - count) / 4;
        }
    }
    if (g_BattleTargetSlotEntry->accessoryEffectFlags5 & 0x2) {
        if (count != 0 && (g_BattleCurrentRow->actionFlags & BATTLE_ROW_FLAG_ETHER_ACTION) == 0) {
            result = (u16)result * (count + 2) / 2;
        }
    }
    if (g_BattleTargetSlotEntry->accessoryEffectFlags5 & 0x1) {
        if (count != 0) {
            result = (u16)result * (count + 2) / 2;
        }
    }

    return (s16)result;
}
void BattleNop(void) {
}
s8 BattleTryApplySlotCondition(u8 chance, u8 kind, u16 flags) {
    if (g_BattleCurWorkBlock->slots[g_BattleCurSlotIndex].state.flags & BATTLE_SLOT_GEAR_STATUS_FLAG) {
        return 0;
    }

    if (chance < rand() % BATTLE_PERCENT_ROLL_RANGE) {
        return 0;
    }

    switch (kind) {
    case 0: {
        u16 mask = flags & 0xFFFD;

        if (g_BattleTargetSlotEntry->accessoryEffectFlags1 & mask) {
            return 0;
        }
        if (flags & 0x1000) {
            g_BattleTargetSlotEntry->activeEffectFlags3 &= 0x7FFF;
        }
        break;
    }
    case 2:
        if (g_BattleTargetSlotEntry->accessoryEffectFlags2 & flags) {
            return 0;
        }
        break;
    case 5:
        if ((g_BattleTargetSlotEntry->activeEffectFlags1 | g_BattleTargetSlotEntry->accessoryEffectFlags1) & 1) {
            return 0;
        }
        if (flags & 0x8000) {
            g_BattleTargetSlotEntry->activeEffectFlags1 &= 0xEFFF;
        }
        break;
    case 7:
        if ((g_BattleTargetSlotEntry->activeEffectFlags2 | g_BattleTargetSlotEntry->accessoryEffectFlags2) & 1) {
            return 0;
        }
        if (flags & 0xA) {
            if (g_BattleTargetSlotEntry->activeEffectFlags4 & 0x5) {
                g_BattleTargetSlotEntry->activeEffectFlags4 &= 0xFFFA;
                return 1;
            }
            break;
        }
        if (flags & 0x5) {
            if (g_BattleTargetSlotEntry->activeEffectFlags4 & 0xA) {
                g_BattleTargetSlotEntry->activeEffectFlags4 &= 0xFFF5;
                return 1;
            }
            break;
        }
        // falls into case 9 when the flags request neither of the 0x8A pair
    case 9:
        if (flags & 0xF000) {
            if (g_BattleTargetSlotEntry->accessoryEffectFlags7 & 0xF000) {
                g_BattleCurWorkBlock->messageStringId = 0x39;
                return 0;
            }
            g_BattleTargetSlotEntry->activeEffectFlags7 &= 0xFFF;
        }
        if (flags & 0xF00) {
            if (g_BattleTargetSlotEntry->accessoryEffectFlags7 & 0xF00) {
                g_BattleCurWorkBlock->messageStringId = 0x39;
                return 0;
            }
            g_BattleTargetSlotEntry->activeEffectFlags7 &= 0xF0FF;
        }
        break;
    }

    switch (kind) {
    case 0:
        g_BattleTargetSlotEntry->activeEffectFlags1 = (flags | g_BattleTargetSlotEntry->activeEffectFlags1) & 0xFFFD;
        if (flags & 0x2) {
            if (BattleCanMakeSlotItemsOnly()) {
                g_BattleTargetSlotEntry->activeEffectFlags1 |= flags;
                g_BattleCurWorkBlock->messageStringId = 0x31;
                g_BattleTargetSlotEntry->disabledCommands = 0xFFEF;
            } else {
                g_BattleCurWorkBlock->messageStringId = 0x32;
            }
        }
        break;
    case 2:
        g_BattleTargetSlotEntry->activeEffectFlags2 |= flags;
        if (flags & 0x800) {
            g_BattleTargetSlotEntry->disabledCommands |= 0x20;
        }
        break;
    case 5:
    case 7:
    case 9: {
        // The per-kind condition words are the u16 run at conditionFlags, so
        // conditionFlags[kind] is activeEffectFlags3 for kind 5 and activeEffectFlags4 for kind 7.
        // The two halves of the sum
        // must be spelled base-first, or gcc puts the address in the index
        // register and the shared store below cannot be cross-jumped.
        mem_addr base;
        u16 *pFlags;

        base = (mem_addr)g_BattleTargetSlotEntry;
        pFlags = (u16 *)(base + (kind * 2));
        pFlags[0x3D] |= flags;
        break;
    }
    }

    BattleSetConditionMessage(kind, flags);
    return 1;
}
void BattleClearAllSlotStates(void) {
    s16 i;

    for (i = BATTLE_SLOT_COUNT - 1; i != -1; i--) {
        g_BattleCurWorkBlock->slotStates[i] = BATTLE_SLOT_STATE_CLEARED;
        g_BattleCurWorkBlock->slotAmounts[i] = 0;
    }
}
// The work block seen as the per-actor snapshot of the stats before equipment is
// added, and the two row tables behind it.
typedef struct {
    u8 attack;
    u8 hit;
    u8 defense;
    u8 evade;
    u8 ether;
    u8 etherDefense;
    u8 agility;
    u8 pad7;
} BattleStatSnapshot;

typedef struct {
    u8 pad0[0xFD0];
    struct { u32 unk3C; u32 unk40; } words[3];
    u8 padFE8[0x1000 - 0xFE8];
    struct { u16 hp; u16 mp; } maxPoints[3];
    u8 pad100C[0x1028 - 0x100C];
    BattleStatSnapshot stats[3];
    u8 pad1040[0x1058 - 0x1040];
    BattleRow rows[3][38];
    BattleRow gearRows[3][42];
} BattleSnapshotView;

#define WORK ((BattleSnapshotView *)g_BattleCurWorkBlock)

void BattleInitPartyStats(void) {
    BattleTableEntry *pActor;
    u8 i;
    u8 j;
    u8 *pAttackLevel;
    u16 effectFlags;
    u8 *pSlotBytes;
    u8 *pStats;

    for (i = 0; i < 3; i++) {
        if (g_BattleActorCharIds[i] == BATTLE_SLOT_CHARACTER_NONE) {
            continue;
        }
        g_BattleActingSlot = &g_BattleCurWorkBlock->slots[i];
        g_BattleActingSlotState = &g_BattleActingSlot->state;
        pAttackLevel = &g_BattleActingSlot->state.attackLevel;
        if (g_BattleActorCharIds[i] == 9) {
            g_GameState.characters[9].characterId = 9;
            g_BattleActingSlot->characterId = 9;
        }
        if (g_BattleActorCharIds[i] == 10) {
            g_GameState.characters[10].characterId = 10;
            g_BattleActingSlot->characterId = 10;
        }
        if (g_BattleActingSlot->characterId == 4) {
            WORK->stats[i].attack = g_BattleActingSlot->weaponSlot0Attack + g_BattleActingSlot->weaponSlots[2].attack;
        } else {
            WORK->stats[i].attack = g_BattleActingSlot->attack + g_BattleActingSlot->weaponSlot0Attack;
        }
        WORK->stats[i].hit = g_BattleActingSlot->hit;
        WORK->stats[i].defense = g_BattleActingSlot->defense + g_BattleActingSlot->defenseFromAccessories;
        WORK->stats[i].evade = g_BattleActingSlot->evade;
        WORK->stats[i].ether = g_BattleActingSlot->ether;
        WORK->stats[i].etherDefense = g_BattleActingSlot->etherDefense;
        WORK->stats[i].agility = g_BattleActingSlot->agility;
        WORK->words[i].unk3C = g_BattleActingSlot->unk3C;
        WORK->words[i].unk40 = g_BattleActingSlot->unk40;
        WORK->maxPoints[i].hp = g_BattleActingSlot->maxHp;
        pActor = g_BattleActingSlot;
        effectFlags = 0;
        WORK->maxPoints[i].mp = g_BattleActingSlot->maxMp;
        g_BattleActingSlot->attack += g_BattleActingSlot->attackFromEquipment;
        pActor->blockFlags = 0;
        g_BattleActingSlot->defense += g_BattleActingSlot->defenseFromEquipment;
        g_BattleActingSlot->agility += g_BattleActingSlot->agilityFromEquipment;
        g_BattleActingSlot->ether += g_BattleActingSlot->etherFromEquipment;
        g_BattleActingSlot->etherDefense += g_BattleActingSlot->etherDefenseFromEquipment;
        g_BattleActingSlot->hit += g_BattleActingSlot->equipmentPercents[0];
        g_BattleActingSlot->evade += g_BattleActingSlot->equipmentPercents[1];
        if (g_BattleActingSlot->agility >= 0x11) {
            g_BattleActingSlot->agility = 0x10;
        }
        if (g_BattleActingSlot->accessoryEffectFlags5 & 0x100) {
            g_BattleActingSlot->hit += g_BattleActingSlot->hit >> 2;
            g_BattleActingSlot->evade += g_BattleActingSlot->evade >> 2;
        }
        g_BattleActingSlot->hp = g_BattleActingSlot->hp + g_BattleActingSlot->maxHp * g_BattleActingSlot->hpBonusTwentieths / 20;
        g_BattleActingSlot->mp = g_BattleActingSlot->mp + g_BattleActingSlot->maxMp * g_BattleActingSlot->mpBonusTwentieths / 20;
        g_BattleActingSlot->maxHp = g_BattleActingSlot->maxHp + g_BattleActingSlot->maxHp * g_BattleActingSlot->hpBonusTwentieths / 20;
        g_BattleActingSlot->maxMp = g_BattleActingSlot->maxMp + g_BattleActingSlot->maxMp * g_BattleActingSlot->mpBonusTwentieths / 20;
        if (g_BattleActingSlot->hp >= 1000) {
            g_BattleActingSlot->hp = 999;
        }
        if (g_BattleActingSlot->mp >= 100) {
            g_BattleActingSlot->mp = 99;
        }
        if (g_BattleActingSlot->maxHp >= 1000) {
            g_BattleActingSlot->maxHp = 999;
        }
        if (g_BattleActingSlot->maxMp >= 100) {
            g_BattleActingSlot->maxMp = 99;
        }
        pSlotBytes = (u8 *)&g_BattleCurWorkBlock->slots[i];
        pSlotBytes[0x158] = 5;
        pSlotBytes[0x159] = 5;
        pAttackLevel[0] = 0;
        g_BattleActingSlotState->baseDefense += g_BattleActingSlotState->defenseFromEquipment;
        g_BattleActingSlotState->baseEtherDefense += g_BattleActingSlotState->etherDefenseFromEquipment;
        g_BattleActingSlotState->weight += g_BattleActingSlotState->weightFromEquipment
                                          + g_BattleActingSlotState->unk46;
        g_BattleActingSlotState->guardReduction += g_BattleActingSlotState->guardReductionFromEquipment;
        g_BattleActingSlotState->responsiveness += g_BattleActingSlotState->responsivenessFromEquipment;
        g_BattleActingSlotState->agility += g_BattleActingSlotState->agilityFromEquipment - g_BattleActingSlotState->weightPenalty;
        g_BattleActingSlotState->etherAmplification += g_BattleActingSlotState->statBonuses[4];
        if (g_BattleActingSlotState->accessoryHealTenths != 0 && g_BattleActingSlot->gearId != 0x12) {
            // The offset is formed by an assignment inside the address: cc1 then loads the
            // base before it materialises the /9 reciprocal, which is retail's order.
            WORK->gearRows[i][37].fuelCost =
                g_BattleActingSlotState->maxHp / 10 * g_BattleActingSlotState->accessoryHealTenths * 2 / 9;
            WORK->gearRows[i][37].fuelCost /= 10;
            WORK->gearRows[i][37].fuelCost *= 10;
        }
        pAttackLevel[1] = 0;
        if (g_GameState.conditionRows[g_BattleActingSlot->characterId].gearCommandMask & 0x1C00) {
            pAttackLevel[1] = 1;
        }
        if (g_GameState.conditionRows[g_BattleActingSlot->characterId].gearCommandMask & 0x380) {
            pAttackLevel[1] = 2;
        }
        if (g_GameState.conditionRows[g_BattleActingSlot->characterId].gearCommandMask & 0x70) {
            pAttackLevel[1] = 3;
        }
        g_BattleActingSlotState->attack = g_BattleActingSlotState->attackPower;
        g_BattleActingSlotState->unk3E = g_BattleActingSlotState->attackPower;
        g_BattleActingSlotState->attack += g_BattleActingSlotState->statBonuses[6];
        g_BattleActingSlotState->unk3E += g_BattleActingSlotState->statBonuses[6];
        if (g_BattleActingSlot->accessoryEffectFlags4 & BATTLE_ACCESSORY4_DOUBLE_ETHER) {
            for (j = 0; j < 0x26; j++) {
                WORK->rows[i][j].mpCost <<= 1;
            }
            for (j = 0; j < 0x2A; j++) {
                WORK->gearRows[i][j].mpCost <<= 1;
            }
        }
        if (g_BattleActingSlot->accessoryEffectFlags5 & 0x4000) {
            for (j = 0; j < 0x26; j++) {
                WORK->rows[i][j].mpCost =
                    (WORK->rows[i][j].mpCost + 1) >> 1;
            }
            for (j = 0; j < 0x2A; j++) {
                WORK->gearRows[i][j].mpCost =
                    (WORK->gearRows[i][j].mpCost + 1) >> 1;
            }
        }
        if (g_BattleActingSlot->level >= 50) {
            g_GameState.conditionRows[g_BattleActingSlot->characterId].gearCommandMask |= 8;
        }
        if (g_BattleActingSlot->characterId == 7) {
            g_BattleActingSlotState->hp = g_BattleActingSlot->hp * BATTLE_ACTOR_HP_SCALE;
            g_BattleActingSlotState->maxHp = g_BattleActingSlot->maxHp * BATTLE_ACTOR_HP_SCALE;
            pStats = &g_BattleActingSlot->unk57;
            g_BattleActingSlotState->engineOutput = pStats[1];
            g_BattleActingSlotState->baseDefense = g_BattleActingSlot->defense * 12;
            g_BattleActingSlotState->baseEtherDefense = g_BattleActingSlot->etherDefense * 6;
            g_BattleActingSlotState->agility = g_BattleActingSlot->agility;
            effectFlags = g_BattleActingSlotState->accessoryEffectFlags1 | 0x3C4;
            g_BattleActingSlotState->accessoryEffectFlags1 = effectFlags;
            if (g_BattleActingSlot->accessoryEffectFlags2 & BATTLE_EFFECT2_AUTO_COMMAND) {
                g_BattleActingSlotState->accessoryEffectFlags1 = effectFlags | 0x1000;
            }
        }
        if (g_BattleActingSlot->gearId == 0xF) {
            g_GameState.conditionRows[g_BattleActingSlot->characterId].statusFlags &= 0x8FFF;
        }
        if (g_BattleActingSlot->gearId == 0x12) {
            g_BattleActingSlot->disabledCommands = 0x238;
            g_BattleActingSlotState->fuel = 0x26AC;
            g_BattleActingSlotState->maxFuel = 0x26AC;
            pAttackLevel[1] = 0;
            g_GameState.conditionRows[3].statusFlags = 0x8000;
        }
        if (g_GameState.fieldScriptMemory[0] >= 0xE7) {
            if ((((u8 *)&g_GameState)[0x2355] & 0x80) == 0) {
                ((u8 *)&g_GameState)[0x89A] = 0x27;
                ((u8 *)&g_GameState)[0x834] = 0x1E;
                ((u8 *)&g_GameState)[0x2355] |= 0x80;
            }
        }
    }
    g_BattlePartyMemberCount = 3;
    for (i = 0; i < 3; i++) {
        if (g_BattleActorCharIds[i] == BATTLE_SLOT_CHARACTER_NONE) {
            g_BattlePartyMemberCount--;
        }
    }
    for (i = 0; i < 3; i++) {
        g_BattleCurWorkBlock->characterDamageTaken[i] = 0;
        g_BattleCurWorkBlock->gearDamageTaken[i] = 0;
    }
}


void BattlePatchInitialPartyStats(void) {
    u8 i;
    u8 j;
    u8 delta;
    BattleTableEntry *pSlot;
    u16 disabledCommands;
    u16 statusFlags;

    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (g_BattleActorCharIds[i] != BATTLE_SLOT_CHARACTER_NONE) {
            pSlot = &g_BattleCurWorkBlock->slots[i];
            g_BattleActingSlot = pSlot;
            disabledCommands = pSlot->disabledCommands;
            g_BattleActingSlotState = &pSlot->state;
            g_BattleSavedDisabledCommands[i] = disabledCommands;
            for (j = 0; j < BATTLE_AGILITY_BONUS_COUNT; j++) {
                delta = g_BattleAgilityPenalties[j];
                if (delta != 0) {
                    g_BattleActingSlotState->agility -= delta;
                    g_BattleActingSlotState->agility += g_BattleActingSlotState->statBonuses[j];
                }
            }
            if (g_BattleActingSlotState->agility > BATTLE_AGILITY_MAX) {
                g_BattleActingSlotState->agility = BATTLE_AGILITY_MAX;
            }
        }
    }

    statusFlags = (u16)g_GameState.conditionRows[8].statusFlags;
    g_GameState.characters[8].agility = BATTLE_STAT_AGILITY_RESET;
    if (statusFlags & 0x2000) {
        g_GameState.conditionRows[8].characterConditionMask |= 0x800;
    }
    if (g_GameState.fieldScriptMemory[0] < 187) {
        g_GameState.gears[0].attackPower = 10;
        g_GameState.gears[1].attackPower = 10;
        g_GameState.gears[11].attackPower = 9;
        g_GameState.gears[12].attackPower = 9;
        g_GameState.gears[13].attackPower = 8;
        g_GameState.gears[14].attackPower = 12;
        g_GameState.gears[15].attackPower = 12;
        g_GameState.gears[13].frameId = 0x58;
        g_GameState.gears[7].engineId = 0;
        g_GameState.gears[15].armorId = 0x28;
    }
}
// Points the acting slot, its state and the current action row at `sel` and returns the
// countdown its caller stores: a base minus nine per row the slot still has to reach, jittered.
// The row comes from the character table or, when the slot's status flags say gear, the gear
// table. Each arm needs its OWN row-pointer local - with one shared local cc1 gives the second
// arm's last add a fresh register (99.68%) instead of accumulating into the pointer as retail does.
u8 BattleComputeTurnCountdown(u8 sel) {
    BattleWorkBlock *pWork = g_BattleCurWorkBlock;
    BattleTableEntry *pActor = (BattleTableEntry *)(sel * sizeof(BattleTableEntry) + (s32)pWork);
    BattleRow *pRow;
    BattleRow *pGearRow;
    s32 rowOffset;
    s32 agility;
    s32 rowOffsetAgility;
    s32 countdown;
    s32 jitter;

    g_BattleActingSlot = pActor;
    g_BattleActingSlotState = &pActor->state;
    rowOffset = BATTLE_CHAR_ROW_OFFSET;

    if (sel < MAX_PARTY_MEMBERS) {
        if ((pActor->state.flags & BATTLE_SLOT_GEAR_STATUS_FLAG) == 0) {
            pRow = (BattleRow *)((u8 *)(sel * BATTLE_ACTOR_ROW_STRIDE + rowOffset) + (s32)pWork +
                                 pWork->rowIndex * sizeof(BattleRow));
            g_BattleCurrentRow = pRow;
            agility = pActor->agility;
            rowOffsetAgility = pRow->agilityOffset;
            if (rowOffsetAgility < agility) {
                countdown = (agility - rowOffsetAgility) * BATTLE_ACTION_COUNTDOWN_PER_AGILITY;
            } else {
                countdown = BATTLE_ACTION_COUNTDOWN_PER_AGILITY;
            }
        } else {
            rowOffset = BATTLE_GEAR_ROW_OFFSET;
            pGearRow = (BattleRow *)((u8 *)(sel * BATTLE_GEAR_ROW_STRIDE + rowOffset) + (s32)pWork +
                                     pWork->rowIndex * sizeof(BattleRow));
            g_BattleCurrentRow = pGearRow;
            agility = pActor->state.agility;
            rowOffsetAgility = pGearRow->agilityOffset;
            if (rowOffsetAgility < agility) {
                countdown = (agility - rowOffsetAgility) * BATTLE_ACTION_COUNTDOWN_PER_AGILITY;
            } else {
                countdown = BATTLE_ACTION_COUNTDOWN_PER_AGILITY;
            }
        }
    } else {
        countdown = pActor->agility * BATTLE_ACTION_COUNTDOWN_PER_AGILITY;
    }

    if ((u16)countdown >= BATTLE_ACTION_COUNTDOWN_BASE + 1) {
        countdown = BATTLE_ACTION_COUNTDOWN_BASE - BATTLE_ACTION_COUNTDOWN_MIN;
    }
    countdown = BATTLE_ACTION_COUNTDOWN_BASE - countdown;
    jitter = rand() % (BATTLE_ACTION_COUNTDOWN_JITTER * 2) - BATTLE_ACTION_COUNTDOWN_JITTER;
    countdown -= jitter;
    BattleEndItemsOnlyIfNoOtherActive();
    return countdown;
}
void BattleRunItemAction(u8 row) {
    u8 i;
    u16 mask;

    BattleClearAllSlotStates();

    mask = 1;
    for (i = 0; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
        if (g_BattleCurWorkBlock->activeSlotMask & mask) {
            BattleApplyItemToSlot(i, row);
        }
        mask <<= 1;
    }

    *(u16 *)((u8 *)g_BattleCurWorkBlock + 0x5FB0) = D_800D220E[row].unk0;

    if (g_BattleRevivedSlotFlags & BATTLE_ITEM_NO_EFFECT_FLAG) {
        g_BattleActionParam = 0xC2;
    }
}
// One 0x10-byte entry of the per-row action table the battle block keeps at +0x5518, indexed
// by the row BattleBeginItemAction runs: `power` scales every amount the row deals, `flags` says
// which effects it applies and `conditionFlags` is the effect bit word each of those effects
// hands to its condition timer.
typedef struct {
    /* 0x0 */ u8 unk0[0x8];
    /* 0x8 */ u8 power;
    /* 0x9 */ u8 conditionCount;
    /* 0xA */ s16 flags;
    /* 0xC */ s16 conditionFlags;
    /* 0xE */ u8 unkE[0x2];
} BattleItemEntry; // Size: 0x10

// One slot's half of BattleRunItemAction: applies the row the action runs to `slot` -
// the amount a damage row sets, the effect words each of its flag bits adds,
// and the slot's own state. A row that set an amount needs nothing more from this
// function, so the rest runs only for the rows that did not.
void BattleApplyItemToSlot(u8 slot, u8 row) {
    BattleTableEntry *pSlot = &g_BattleWorkBlock[slot];
    BattleItemEntry *pAction = (BattleItemEntry *)((u8 *)g_BattleWorkBlock + 0x5518) + row;
    BattleSlotState *pState = &g_BattleWorkBlock[slot].state;
    BattleWorkBlock *pBase = (BattleWorkBlock *)g_BattleWorkBlock;
    u8 amountCount = 0;
    u8 amountScale = 50;
    u8 mpScale = 10;
    u8 i;

    if (pAction->flags & 0x8000) {
        s32 amount = pAction->power * amountScale;
        s32 *pAmounts;
        g_BattleSlotStates[slot] = 2;
        pAmounts = pBase->slotAmounts;
        pAmounts[slot] = amount;
        if (pSlot->accessoryEffectFlags3 & 0x80) {
            g_BattleCurWorkBlock->slotAmounts[slot] *= 2;
        }
        if (pSlot->affinityFlags & 0x8000) {
            g_BattleSlotStates[slot] = 0;
        }
        amountCount = 1;
    }
    if (pAction->flags & 0x4000) {
        amountCount++;
        g_BattleSlotAmounts[slot] = pAction->power * mpScale;
        g_BattleSlotStates[slot] = 3;
    }
    if (amountCount != 0) {
        return;
    }
    if ((g_BattleSlotStateFlags[slot][0] & 0x80) && pAction->flags != 1) {
        g_BattleActionMessageId = 0x30;
        g_BattleRevivedSlotFlags |= BATTLE_ITEM_NO_EFFECT_FLAG;
        return;
    }
    if (pAction->flags & 0x2000) {
        pSlot->activeEffectFlags1 &= 0x8000;
    }
    if (pAction->flags & 0x1000) {
        pSlot->activeEffectFlags2 = 0;
        pSlot->disabledCommands &= ~0x20;
    }
    if (pAction->flags & 0x100) {
        if (g_BattleSlotCharacterIds[slot * sizeof(BattleTableEntry)] == 2) {
            BattleRestoreEtherRowTargets(slot, 0);
        }
        pSlot->activeEffectFlags1 = 0;
        pSlot->activeEffectFlags2 = 0;
        pSlot->activeEffectFlags3 = 0;
        pSlot->activeEffectFlags4 = 0;
        pSlot->activeEffectFlags7 = 0;
        pSlot->hp = pSlot->maxHp * pAction->power / 10;
        g_BattleCurWorkBlock->revivedSlotMask |= 1 << slot;
    }
    if (pAction->flags & 0x800) {
        pSlot->activeEffectFlags3 |= pAction->conditionFlags;
        BattleSetSlotConditionTimer(slot, 5, pAction->conditionFlags, BATTLE_CONDITION_TIMER_FIXED_COUNT);
        BattleSetConditionMessage(5, pAction->conditionFlags);
    }
    if (pAction->flags & 0x400) {
        pSlot->activeEffectFlags4 |= pAction->conditionFlags;
        BattleSetSlotConditionTimer(slot, 7, pAction->conditionFlags, BATTLE_CONDITION_TIMER_FIXED_COUNT);
        BattleSetConditionMessage(7, pAction->conditionFlags);
    }
    if (pAction->flags & 0x200) {
        pSlot->activeEffectFlags7 |= pAction->conditionFlags;
        if (pAction->conditionFlags & 0xF000) {
            if ((pSlot->accessoryEffectFlags7 & 0xF000) == 0) {
                pSlot->activeEffectFlags7 &= 0xFFF;
                pSlot->activeEffectFlags7 |= pAction->conditionFlags;
                BattleSetSlotConditionTimer(slot, 9, pAction->conditionFlags, BATTLE_CONDITION_TIMER_FIXED_COUNT);
                BattleSetConditionMessage(9, pAction->conditionFlags);
            }
        }
        if (pAction->conditionFlags & 0xF00) {
            if ((pSlot->accessoryEffectFlags7 & 0xF00) == 0) {
                pSlot->activeEffectFlags7 &= 0xF0FF;
                pSlot->activeEffectFlags7 |= pAction->conditionFlags;
                BattleSetSlotConditionTimer(slot, 9, pAction->conditionFlags, BATTLE_CONDITION_TIMER_FIXED_COUNT);
                BattleSetConditionMessage(9, pAction->conditionFlags);
            }
        }
    }
    if (pAction->flags & 0x20) {
        pSlot->accessoryEffectFlags1 |= 0x3F7C;
    }
    if (pAction->flags & 0x10) {
        pSlot->accessoryEffectFlags1 |= 0xFFFE;
    }
    if (pAction->flags & 0x8) {
        ((u16 *)&pSlot->activeEffectFlags3)[pAction->power] = 0;
        switch (pAction->power) {
        case 0:
            g_BattleCurWorkBlock->messageStringId = 0x35;
            break;
        case 2:
            g_BattleCurWorkBlock->messageStringId = 0x36;
            break;
        case 4:
            g_BattleCurWorkBlock->messageStringId = 0x37;
            break;
        }
    }
    if (pAction->flags & 0x80) {
        if (pAction->conditionFlags & 0x2) {
            if (slot >= MAX_PARTY_MEMBERS) {
                g_BattleCurWorkBlock->messageStringId = 0x33;
                return;
            }
            if (pAction->conditionCount == 0) {
                if (BattleCanMakeSlotItemsOnly() != 0) {
                    pSlot->activeEffectFlags1 |= pAction->conditionFlags;
                    g_BattleCurWorkBlock->messageStringId = 0x31;
                    pSlot->disabledCommands = 0xFFEF;
                } else {
                    g_BattleCurWorkBlock->messageStringId = 0x32;
                }
            } else {
                pSlot->activeEffectFlags1 &= ~pAction->conditionFlags;
                pSlot->disabledCommands = g_BattleSavedDisabledCommands[slot];
            }
        }
    }
    if (pAction->flags != 1) {
        return;
    }
    switch (pAction->power) {
    case 10:
        pSlot->element = 0;
        pSlot->element = pAction->conditionFlags;
        break;
    case 11:
        if (pSlot->accessoryEffectFlags1 & pAction->conditionFlags) {
            break;
        }
        pSlot->activeEffectFlags1 |= pAction->conditionFlags;
        BattleSetSlotConditionTimer(slot, 0, pAction->conditionFlags, pAction->conditionCount);
        BattleSetConditionMessage(0, pAction->conditionFlags);
        break;
    case 12:
        if (pSlot->accessoryEffectFlags2 & pAction->conditionFlags) {
            break;
        }
        pSlot->activeEffectFlags2 |= pAction->conditionFlags;
        BattleSetSlotConditionTimer(slot, 2, pAction->conditionFlags, pAction->conditionCount);
        BattleSetConditionMessage(2, pAction->conditionFlags);
        break;
    case 13:
        pState->defensePenaltyPercent += pAction->conditionFlags;
        g_BattleCurWorkBlock->messageStringId = 0x28;
        break;
    case 14:
        g_GameState.characters[pSlot->characterId].unk44 = 1;
        g_GameState.characters[pSlot->characterId].unk48 = 1;
        break;
    case 15:
        for (i = 0; i < BATTLE_STAT_WEIGHT_COUNT; i++) {
            pSlot->statWeights[i] += 10;
        }
        break;
    }
}

u8 BattleCanMakeSlotItemsOnly(void) {
    u8 i;
    u8 count;
    s32 allowed = 0;
    s32 mode = g_BattlePartyMemberCount;

    switch (mode) {
    case 1:
        break;
    case 2:
        count = 0;
        for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
            if (g_BattleCurWorkBlock->slots[i].activeEffectFlags1 & 0xC002) {
                count++;
            }
        }
        if (count == 0) {
            allowed = 1;
        }
        break;
    case 3:
        count = 0;
        for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
            if (g_BattleCurWorkBlock->slots[i].activeEffectFlags1 & 0xC002) {
                count++;
            }
        }
        if (count != 2) {
            allowed = 1;
        }
        break;
    default:
        break;
    }
    return allowed;
}
void BattleSetSlotConditionTimer(u8 slot, u8 kind, u16 flag, s32 count) {
    BattleTableEntry *pEntry;
    u8 *pTimer;
    u8 timerIndex = BATTLE_CONDITION_TIMER_INDEX_NONE;
    u8 duration = count;
    u16 bits;

    if (g_BattleWorkBlock[g_BattleActingSlotIndex].accessoryEffectFlags4 & 0x2000) {
        duration *= 2;
    }
    pEntry = &g_BattleWorkBlock[slot];
    if (kind == 0) {
        if (flag != 0x1000) {
            timerIndex = (flag == 0x2000) ? 0 : BATTLE_CONDITION_TIMER_INDEX_NONE;
        } else {
            timerIndex = 1;
        }
    }
    if (kind == 2) {
        switch (flag) {
        case 0x1000:
            timerIndex = 2;
            break;
        case 0x800:
            timerIndex = 3;
            break;
        }
    }
    if (kind == 5) {
        switch (flag) {
        case 0x8000:
            timerIndex = 4;
            break;
        case 0x4000:
            timerIndex = 5;
            break;
        }
    }
    if (kind == 7) {
        switch (flag) {
        case 0x8000:
            timerIndex = 9;
            break;
        case 0x4000:
            timerIndex = 0xA;
            break;
        case 0x1000:
            timerIndex = 0xB;
            break;
        }
    }
    if (kind == 9) {
        switch (flag) {
        case 0x1000:
        case 0x2000:
        case 0x4000:
        case 0x8000:
            timerIndex = 0xC;
            break;
        case 0x100:
        case 0x200:
        case 0x400:
        case 0x800:
            timerIndex = 0xD;
            break;
        }
    }
    if (timerIndex == BATTLE_CONDITION_TIMER_INDEX_NONE) {
        return;
    }
    switch (kind) {
    case 5:
    case 7:
    case 9:
        bits = g_BattleTargetSlotEntry->activeEffectFlags4 | g_BattleTargetSlotEntry->accessoryEffectFlags4;
        if (bits & 5) {
            duration *= 2;
        }
        if (bits & 0xA) {
            duration >>= 1;
        }
        break;
    }
    if (pEntry->accessoryEffectFlags5 & BATTLE_ACCESSORY_TIMER_DOUBLE_FLAG) {
        switch (kind) {
        case 5:
        case 7:
        case 9:
            duration *= 2;
            break;
        }
    }
    pTimer = g_BattleSlotConditionTimer1[slot];
    pTimer[timerIndex] = duration;
}
// Rolls one slot's condition timers down and returns the mask of the conditions
// that expired this frame. Each armed flag word (0x7C..0x8E) owns one timer byte
// at entry+0x15C, i.e. state.conditionTimers[1], and the 0x84/0x88 tests are a pair: the
// low halfword's flag armed with the high halfword's copy of it clear. The timer
// and state pointers are formed off the symbol base, not off pEntry: the original
// keeps that second base in a register of its own.
u16 BattleDecrementSlotConditionTimers(u8 slot) {
    BattleTableEntry *pEntry = &g_BattleWorkBlock[slot];
    BattleSlotState *pState = (BattleSlotState *)(slot * sizeof(BattleTableEntry) + 0xA4 + (u32)g_BattleWorkBlock);
    u8 *pTimers = (u8 *)(slot * sizeof(BattleTableEntry) + 0x15C + (u32)g_BattleWorkBlock);
    u32 expired;

    if (g_BattleSlotStateFlags[slot][0] & 0x80) {
        BattleDecrementGearConditionTimers((BattleTableEntry *)pState, pEntry, pTimers);
        return 0;
    }
    expired = 0;
    if (pEntry->activeEffectFlags1 & 0x1000) {
        pTimers[1] = pTimers[1] + 0xFF;
        if (pTimers[1] == 0) {
            expired |= 0x4000;
            pEntry->activeEffectFlags1 &= 0xEFFF;
        }
    }
    if (pEntry->activeEffectFlags2 & 0x1000) {
        pTimers[2] = pTimers[2] + 0xFF;
        if (pTimers[2] == 0) {
            expired |= 0x2000;
            pEntry->activeEffectFlags2 &= 0xEFFF;
        }
    }
    if (pEntry->activeEffectFlags2 & 0x800) {
        pTimers[3] = pTimers[3] + 0xFF;
        if (pTimers[3] == 0) {
            expired |= 0x1000;
            pEntry->activeEffectFlags2 &= 0xF7FF;
            pEntry->disabledCommands &= 0xFFDF;
        }
    }
    if ((pEntry->activeEffectFlags3 & 0x8000) && !(pEntry->accessoryEffectFlags3 & 0x8000)) {
        pTimers[4] = pTimers[4] + 0xFF;
        if (pTimers[4] == 0) {
            expired |= 0x800;
            pEntry->activeEffectFlags3 &= 0x7FFF;
        }
    }
    if ((pEntry->activeEffectFlags3 & 0x4000) && !(pEntry->accessoryEffectFlags3 & 0x4000)) {
        pTimers[5] = pTimers[5] + 0xFF;
        if (pTimers[5] == 0) {
            expired |= 0x400;
            pEntry->activeEffectFlags3 &= 0xBFFF;
        }
    }
    if ((pEntry->activeEffectFlags3 & 0x2000) && !(pEntry->accessoryEffectFlags3 & 0x2000)) {
        pTimers[6] = pTimers[6] + 0xFF;
        if (pTimers[6] == 0) {
            expired |= 0x200;
            pEntry->activeEffectFlags3 &= 0xDFFF;
        }
    }
    if ((pEntry->activeEffectFlags3 & 0x1000) && !(pEntry->accessoryEffectFlags3 & 0x1000)) {
        pTimers[7] = pTimers[7] + 0xFF;
        if (pTimers[7] == 0) {
            expired |= 0x100;
            pEntry->activeEffectFlags3 &= 0xEFFF;
        }
    }
    if ((pEntry->activeEffectFlags3 & 0x800) && !(pEntry->accessoryEffectFlags3 & 0x800)) {
        pTimers[8] = pTimers[8] + 0xFF;
        if (pTimers[8] == 0) {
            expired |= 0x80;
            pEntry->activeEffectFlags3 &= 0xF7FF;
        }
    }
    if ((pEntry->activeEffectFlags4 & 0x8000) && !(pEntry->accessoryEffectFlags4 & 0x8000)) {
        pTimers[9] = pTimers[9] + 0xFF;
        if (pTimers[9] == 0) {
            expired |= 0x40;
            pEntry->activeEffectFlags4 &= 0x7FFF;
        }
    }
    if ((pEntry->activeEffectFlags4 & 0x4000) && !(pEntry->accessoryEffectFlags4 & 0x4000)) {
        pTimers[0xA] = pTimers[0xA] + 0xFF;
        if (pTimers[0xA] == 0) {
            expired |= 0x20;
            pEntry->activeEffectFlags4 &= 0xBFFF;
        }
    }
    if ((pEntry->activeEffectFlags4 & 0x1000) && !(pEntry->accessoryEffectFlags4 & 0x1000)) {
        pTimers[0xB] = pTimers[0xB] + 0xFF;
        if (pTimers[0xB] == 0) {
            expired |= 0x10;
            pEntry->activeEffectFlags4 &= 0xEFFF;
        }
    }
    if (pEntry->activeEffectFlags7 & 0xF000) {
        if (!(pEntry->accessoryEffectFlags7 & 0xF000)) {
            pTimers[0xC] = pTimers[0xC] + 0xFF;
            if (pTimers[0xC] == 0) {
                expired |= 8;
                pEntry->activeEffectFlags7 &= 0xFFF;
            }
        }
    }
    if (pEntry->activeEffectFlags7 & 0xF00) {
        if (!(pEntry->accessoryEffectFlags7 & 0xF00)) {
            pTimers[0xD] = pTimers[0xD] + 0xFF;
            if (pTimers[0xD] == 0) {
                expired |= 4;
                pEntry->activeEffectFlags7 &= 0xF0FF;
            }
        }
    }
    return expired;
}
void BattleDecrementGearConditionTimers(BattleTableEntry *pState, BattleTableEntry *pEntry, u8 *pTimers) {
    if (pState->activeEffectFlags1 & 0x200) {
        pTimers[1] = pTimers[1] + 0xFF;
        if (pTimers[1] == 0) {
            pState->activeEffectFlags1 &= 0xFDFF;
        }
    }
    if (pState->activeEffectFlags1 & 0x100) {
        pTimers[2] = pTimers[2] + 0xFF;
        if (pTimers[2] == 0) {
            pState->activeEffectFlags1 &= 0xFEFF;
        }
    }
    if (pState->activeEffectFlags1 & 0x80) {
        pTimers[3] = pTimers[3] + 0xFF;
        if (pTimers[3] == 0) {
            pState->activeEffectFlags1 &= 0xFF7F;
        }
    }
    if (pState->activeEffectFlags1 & 0x20) {
        pTimers[4] = pTimers[4] + 0xFF;
        if (pTimers[4] == 0) {
            pState->activeEffectFlags1 &= 0xFFDF;
            pEntry->activeEffectFlags1 &= 0xEFFF;
        }
    }
    if (pState->activeEffectFlags1 & 0x10) {
        pTimers[5] = pTimers[5] + 0xFF;
        if (pTimers[5] == 0) {
            pState->activeEffectFlags1 &= 0xFFEF;
        }
    }
    if (pState->activeEffectFlags1 & 0xF000) {
        pTimers[7] = pTimers[7] + 0xFF;
        if (pTimers[7] == 0) {
            pState->activeEffectFlags1 &= 0x0FFF;
        }
    }
    if (pState->activeEffectFlags1 & 0xF00) {
        pTimers[8] = pTimers[8] + 0xFF;
        if (pTimers[8] == 0) {
            pState->activeEffectFlags1 &= 0xF0FF;
        }
    }
    if (pState->activeEffectFlags2 & 0x1000) {
        pTimers[0xA] = pTimers[0xA] + 0xFF;
        if (pTimers[0xA] == 0) {
            pState->activeEffectFlags2 &= 0xEFFF;
        }
    }
    if (pState->activeEffectFlags2 & 0x40) {
        pTimers[0xB] = pTimers[0xB] + 0xFF;
        if (pTimers[0xB] == 0) {
            pState->activeEffectFlags2 &= 0xFFBF;
        }
    }
    if (pState->activeEffectFlags2 & 0x20) {
        pTimers[0xC] = pTimers[0xC] + 0xFF;
        if (pTimers[0xC] == 0) {
            pState->activeEffectFlags2 &= 0xFFDF;
        }
    }
}
void BattleStoreLastActionInfo(void) {
    u16 grantedElement = g_BattleActingSlot->activeEffectFlags7 | g_BattleActingSlot->accessoryEffectFlags7;

    g_BattleCurWorkBlock->unk5FBC = g_BattleCurrentRow->unk20;
    g_BattleCurWorkBlock->unk5FBD = g_BattleCurrentRow->unk21;
    g_BattleCurWorkBlock->element = g_BattleCurrentRow->element;
    g_BattleCurWorkBlock->unk5FBF = g_BattleCurrentRow->unk23;
    g_BattleCurWorkBlock->savedRowIndex = g_BattleCurWorkBlock->rowIndex;

    grantedElement >>= 12;
    if ((g_BattleCurWorkBlock->element & BATTLE_ELEMENT_MASK) == 0) {
        g_BattleCurWorkBlock->element |= grantedElement;
    }
}
void BattleWidenSlotMaskToGroup(void) {
    if (g_BattleCurWorkBlock->activeSlotMask & BATTLE_PARTY_SLOT_MASK) {
        g_BattleCurWorkBlock->activeSlotMask = g_BattleCurWorkBlock->livingSlotMask & BATTLE_PARTY_SLOT_MASK;
    }
    if (g_BattleCurWorkBlock->activeSlotMask & BATTLE_OTHER_SLOT_MASK) {
        g_BattleCurWorkBlock->activeSlotMask = g_BattleCurWorkBlock->livingSlotMask & BATTLE_OTHER_SLOT_MASK;
    }
}
