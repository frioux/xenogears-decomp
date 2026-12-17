#include "common.h"
#include "main/game.h"
#include "battle/actor.h"


// The timer index the flag-to-timer mapping leaves when a condition flag owns no timer.
#define BATTLE_CONDITION_TIMER_INDEX_NONE 0xF

// The percent chance BattleRollPercentAndSwapActiveActor takes to swap the acting and the target
// slot; a target whose characterId is 0 is rolled against the higher one.
#define BATTLE_SWAP_CHANCE_PERCENT 50
#define BATTLE_SWAP_CHANCE_PERCENT_CHARACTER_0 60

// The countdown BattleSelectActionRow hands back: a base minus this much per point of agility the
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

// The agility stat's cap: BattleResetSlotConditionCounters clamps an agility its equipment bonuses
// pushed past it back down to it.

// The agility BattleResetSlotConditionCounters puts character 8's stat back to.
#define BATTLE_STAT_AGILITY_RESET 7

// The statBonuses indexes that feed agility: BattleResetSlotConditionCounters re-adds them for the
// weight deltas the slot is carrying.
#define BATTLE_AGILITY_BONUS_COUNT 4

// The g_BattleCommandCellFlags bit BattleApplyActionRowToSlot sets when a slot's script condition
// skips the row, and BattleInitActiveSlotActions then reads to queue its own action instead.
#define BATTLE_COMMAND_CELL_SKIPPED_FLAG 0x8000

// The actionFlags bit that makes the row's action an ether one: BattleComputeActionAttackValue
// scales its amount from the slot's ether and BattleComputeSlotActionAmount from its etherDefense,
// and BattleRollPercentAndSwapActiveActor leaves the two slots unswapped for it.
#define BATTLE_ROW_FLAG_ETHER_ACTION 0x100

// The slotStates entry a slot is left in when its action does not run: the condition roll failed,
// an effect on the target cancelled it, or its amount source has nothing to apply.
#define BATTLE_SLOT_STATE_SKIPPED 6

// The two per-actor action row tables BattleWorkBlock carries (see BattleRow): the character one
// at +0x1058 with 0x5F0 bytes per actor, the gear one at +0x2228 with 0x690. rowIndex picks the
// row in either.
#define BATTLE_CHAR_ROW_OFFSET 0x1058
#define BATTLE_GEAR_ROW_OFFSET 0x2228

extern u16 g_BattleSavedSlotUnk7A[];
extern u8 g_BattleSlotUnk98Deltas[];
extern u8 g_BattleActorCharIds[];
extern BattleWorkBlock *g_BattleCurWorkBlock;
extern BattleRow *g_BattleCurrentRow;
extern BattleTableEntry *g_BattleActingSlot;
extern u8 g_BattleActorSlotFlagTestMode;
extern BattleTableEntry *g_BattleTargetSlotEntry;
extern u8 g_BattleTargetSlotIndex;
extern u8 g_BattleCurSlotIndex;
extern u8 g_BattleAmountThirdFlag;
extern BattleSlotState *g_BattleTargetSlotState;
extern BattleSlotState *g_BattleCurSlotState;

extern u8 D_800C34AE;

extern u16 g_BattleActionParam;
extern u16 g_BattleCommandCellFlags;
extern s32 g_BattleCurveTargets[];
extern u8 g_BattleCurveTargetModes[];

// The per-slot byte at +0x56 of the same 0x170-byte slot family (BattleTableEntry.characterId),
// which BattleApplyActionRowToSlot rebuilds from this base rather than reading through the entry it holds.
extern u8 g_BattleSlotBank14TextRows[];
// The byte just before g_BattleCommandCellUses, set to 0x30 with that word's 0x8000 bit.
extern u8 g_BattleWaitSkipFlag;
extern void BattleSetSlotEntryFieldsTo2000(u8, u8);

// The 0x170-byte per-slot condition table. Its flag word sits at +0x8A
// (BattleTableEntry::accessoryEffectFlags4) and its timer bytes at +0x15C, which the original
// reaches through a second base of its own.
extern BattleTableEntry g_BattleWorkBlock[];
extern u8 g_BattleSlotConditions[][0x170];
extern u8 D_800CCE44[][0x170];
// The per-slot byte at +0x02 of the same 0x170-byte slot family: BattleComputeActionAttackValue scales a
// character 8 slot's action amount by it / 4.
extern u8 g_BattleSlotAmountPercent[][0x170];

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
extern void BattleApplyActionRowToSlot(u8, u8);
extern void BattleRestoreSlotConditionFlags(void);
extern u8 BattleTestActorSlotFlagsC002ByMode(void);
extern void BattleSetCommandCodeForSlotKindFlag(u8, u16);
extern void func_8009B46C(u16 *);

void BattleApplyScriptConditionTimer(void) {
    s8 ret = BattleTryApplySlotCondition(g_BattleCurrentRow->chance, g_BattleCurrentRow->conditionKind,
                           g_BattleCurrentRow->conditionFlags);

    if (g_BattleCurrentRow->actionFlags & 0x4000) {
        BattleSetSlotConditionTimer(g_BattleCurSlotIndex, g_BattleCurrentRow->conditionKind, g_BattleCurrentRow->conditionFlags, BATTLE_CONDITION_TIMER_FIXED_COUNT);
    } else {
        BattleSetSlotConditionTimer(g_BattleCurSlotIndex, g_BattleCurrentRow->conditionKind, g_BattleCurrentRow->conditionFlags,
                      g_BattleCurrentRow->power);
        if (ret != 1) {
            BattleWorkBlock *p = g_BattleCurWorkBlock;

            p->slotStates[g_BattleCurSlotIndex] = BATTLE_SLOT_STATE_SKIPPED;
        }
    }
}
void BattleApplyActorConditionTimer(void) {
    BattleTableEntry *p = g_BattleActingSlot;

    if (BattleTryApplySlotCondition(p->chance, p->conditionKind, p->flags) == 1) {
        BattleRow *q = g_BattleCurrentRow;

        BattleSetSlotConditionTimer(g_BattleCurSlotIndex, q->conditionKind, q->conditionFlags, BATTLE_CONDITION_TIMER_FIXED_COUNT);
    }
}
void BattleRollAndClearTargetConditions(void) {
    u8 t = g_BattleCurrentRow->chance;

    if (t < rand() % BATTLE_PERCENT_ROLL_RANGE) {
        g_BattleCurWorkBlock->slotStates[g_BattleCurSlotIndex] = BATTLE_SLOT_STATE_SKIPPED;
    } else {
        if (g_BattleCurrentRow->conditionKind & 0x80) {
            g_BattleTargetSlotEntry->activeEffectFlags1 &= 0xC000;
        }
        if (g_BattleCurrentRow->conditionKind & 0x40) {
            g_BattleTargetSlotEntry->activeEffectFlags2 = 0;
            g_BattleTargetSlotEntry->conditionFlags &= 0xFFDF;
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
void BattleRollSlotConditionAction(void) {
    u8 chance;
    u16 hp;
    u16 dmg;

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
        hp = g_BattleActingSlot->maxHp;
        break;
    case 1:
        hp = g_BattleTargetSlotEntry->maxHp;
        break;
    case 2:
        hp = g_BattleActingSlot->maxMp;
        break;
    case 3:
        hp = g_BattleTargetSlotEntry->maxMp;
        break;
    }

    dmg = hp * g_BattleCurrentRow->power / BATTLE_ACTION_POWER_FULL;
    if (g_BattleCurrentRow->amountSource == 5) {
        dmg = g_BattleTargetSlotEntry->hp - 1;
    }

    switch (g_BattleCurrentRow->amountSource) {
    case 0:
    case 1:
    case 5:
        g_BattleCurWorkBlock->slotStates[g_BattleTargetSlotIndex] = 2;
        g_BattleCurWorkBlock->slotStates[g_BattleCurSlotIndex] = 0;
        g_BattleCurWorkBlock->slotAmounts[g_BattleTargetSlotIndex] = dmg;
        g_BattleCurWorkBlock->slotAmounts[g_BattleCurSlotIndex] = dmg;
        break;
    case 2:
    case 3:
        if ((g_BattleTargetSlotEntry->activeEffectFlags4 | g_BattleTargetSlotEntry->accessoryEffectFlags4) & 0x200) {
            g_BattleCurWorkBlock->slotStates[g_BattleCurSlotIndex] = BATTLE_SLOT_STATE_SKIPPED;
            return;
        }
        g_BattleCurWorkBlock->slotStates[g_BattleTargetSlotIndex] = 3;
        g_BattleCurWorkBlock->slotStates[g_BattleCurSlotIndex] = 1;
        g_BattleCurWorkBlock->slotAmounts[g_BattleTargetSlotIndex] = dmg;
        g_BattleCurWorkBlock->slotAmounts[g_BattleCurSlotIndex] = dmg;
        break;
    default:
        return;
    }
}
void BattleSetSlotConditionActionValue(void) {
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
        if (g_BattleCurWorkBlock->slots[g_BattleTargetSlotIndex].state.flags & BATTLE_SLOT_GEAR_STATUS_FLAG) {
            g_BattleCurWorkBlock->slotAmounts[g_BattleCurSlotIndex] =
                g_BattleTargetSlotState->maxHp - g_BattleTargetSlotState->hp;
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
// best 93.85% (round 473 re-measure: 912 bytes = retail's exact 0x390, 227 vs 227 insns, 84 differing lines).
//    WHAT CLOSED: the two element-stride reads were raw u8 casts (pBase + idx*0x170 + 0x15A); they are
//    g_BattleCurWorkBlock->slots[idx].state.flags (0x15A = state.flags at 0xA4+0xB6), and that typed
//    subscript also fixed BOTH base-first 'addu v0,a0,v0' sites. The tail's two 0x10 tests read a u16 at
//    0x32, not equipmentPercents at 0x2E: they are accessoryEffectFlags5. hitB = 0 must be hoisted above
//    the bitAtk if/else (retail's else arm sets it only conditionally); with the init inside that arm gcc
//    if-converts it to sltu and the body is 4 bytes short. weak and hitB are u8.
//    LEFT: one three-register rotation, pivoted on elemDef. Retail: elemAtk=t1, elemDef=t2 (and elem2
//    reuses t2 once elemDef dies), so m/pair sits in v1 and hitB in t0. Here elemDef takes a0 (first free
//    in REG_ALLOC_ORDER after v0/v1), which pushes elem2->v1, m->t0, hitB->t1. Retail also copies before
//    each test ('move v0,t6' / 'move v0,t0') where we test the register directly.
//    TRIED, all worse or equal: weak s32 / hitB s32 (93.80), mul s32 (88.56), elemAtk u16 (232 insns) or
//    s32 (225), elem2 s32 (229), pair u8 (92.62), m u8 (88.06), one pair variable reused as m (93.10),
//    elemAtk/elemDef declaration swap, elemDef statement before elemAtk (92.30) or after bitDef (equal),
//    hitB init at declaration without the statement (93.48). Presets: 2.6.0 is right - 2.7.2 89.81,
//    2.7.2-cdk 85.73, -G0 identical, -O3 identical, -O1 78.43.
//    ROUND 486: THE ROTATION IS ONE CHAIN, READ OFF THE REGISTER USES - elemDef takes a0 (free from the
//    lbu 0x15A on, in the same block as its def), so elem2 (which retail gives elemDef's old t2) takes
//    v1, so m takes t0, so hitB cannot reuse hitA's t0 and takes t1, and finally elemAtk (t1 in retail)
//    is pushed to t2. Every later difference follows: m-in-t0 is why our two `if (m & 4/8)` blocks read
//    t0 where retail reads v1, and the `andi 0xff` after `elemAtk = pair` is combine failing to drop the
//    truncation because our `and` commuted to `pair & elemAtk` (retail's `and v0,t1,v1` keeps elemAtk
//    first, where the mask is provably dead). Fix elemDef's register and the rest is a cascade.
//    MEASURED: one reused `hit` variable for hitA/hitB (retail does put both in $t0, so the single
//    variable was the top hypothesis) 93.82 / 90 lines - it costs weak's $t6 and hitA's $t0, so the two
//    variables are right; dropping `mask` for `(elem2 << 8)` in each case 92.99 / 232 insns; permuter
//    4 min from this body 1830 -> 1570 with an `int new_var = 2; ... if (m & new_var)` allocno nudge,
//    which ports to 93.83 / 228 insns (one over) - rejected, wrong code shape and not closer.
// best 93.85% (round 499 re-measure: 912 bytes = retail exact 0x390, 227 vs 227 insns, 84 differing lines).
//    WHAT CHANGED: elemDef is now the TYPED read `g_BattleTargetSlotEntry->element & 0x3F` (u16 field,
//    low 6 bits) instead of a raw `*(u8 *)&...->element`; gcc narrows u16 & 0x3F to retail own
//    `lbu 0x38` + `andi 0x3f`, so the bytes are identical and the spelling is now real. Keep it.
//    THE WHOLE TAIL REGION IS MIRRORED, not just elemDef: ours has hitA=t1, hitB=t1, elemAtk=t2,
//    elemDef=t0, m=t0, elem2=v1; retail has hitA=t0, hitB=t0, elemAtk=t1, elemDef=t2, elem2=t2, m=v1.
//    Read off our own m18 .s (`move $9,$0` at insn 3 is hitA in t1, retail `addu $t0,$zero,$zero`).
//    The two insn-count deltas follow from the mirror and cancel: ours is 1 SHORT in the bitAtk==0 arm
//    (elem2 reuses pair dead v1, and m takes elemDef just-dead t0 with `move t0,v0`, so retail separate
//    `srl t2,v1,8`/`move v1,v0` collapse) and 1 OVER at `elemAtk = pair`, where the u8 truncation
//    survives as `andi $4,$10,0xff` into a separate a0 temp that retail folds into `and v0,t1,v1`.
//    Retail `if (weak)` is `addu v0,$t6,$zero` + beqz (no andi 0xff); ours emits `andi v0,$t6,0xff`,
//    so retail weak is 32-bit there - but weak s32 measured 93.80 (round 473) and does not flip it.
//    FRESH MEASUREMENTS this round: elemDef u16 93.30 (lhu for retail lbu), elemDef int 93.30,
//    hitA int 93.39 at 908 bytes / 226 insns (wrong size, rejected).
//    WHY IT IS THE SORT AND NOT A SPELLING: local-alloc hands caller-saved registers out in its priority
//    (n_refs / live_length) order, and retail order hitA(3 refs/~82 insns), elemAtk(~6/~123),
//    elemDef(2/~34) is the one that quotient produces; our body ranks elemDef FIRST instead, and both
//    live lengths and ref counts are pinned by retail own instruction stream (its `andi 0xff` keeps
//    hitA/hitB QI, so the mode-size term cannot be widened either - that is what elemDef SI and hitA SI
//    just confirmed). No declaration order, width or operand order moves it.
// ROUND 583: the -dg DUMP IS TAKEN ON THIS BODY (first time for this function) and it turns the
// residual into ONE allocno inversion instead of a mirrored tail. 18 global allocnos, processing order
//   220 82 85 203 180 193 83 78 81 76 86 71 77 72 80 74 79 73
// dispositions 71 t4  72 a1  73 a2  74 t5  76 t2  77 a0  78 v1  79 t6  80 t0  81 t1  82 v1  83 t0
//              85 a3  86 t3  180 a0  193 a0  203 v1  220 a0
// pA(71), pB(72), pFlag(73), bitAtk(74), pair(78), weak(79), hitA(80), mul(85), mul2(86) ALREADY sit in
// retail's registers. CORRECTION to the prose above: hitA is $t0 here, exactly as in retail, so the note's
// 'ours has hitA=t1' reading is stale. The five that differ follow from one value: elem2 is allocno 203
// (5 refs / 16 insns / SI, i.e. the combiner's int temp for (m & 0xF00) >> 8) and it is processed FOURTH
// (priority 2*5*4/16 = 2.5) so it takes $v1; retail gives elem2 $t2 and $v1 to m. Because elem2 lives
// across m's uses, elem2-in-v1 is what forces m(83) to $t0, hitB(81) to $t1, elemAtk(76) to $t2 and
// elemDef(77) to $a0. Priority of m(83, 7 refs / 35 insns / HI) is 2*7*2/35 = 0.8, so m outranks elem2
// only if elem2's allocno is QI (2*5*1/16 = 0.625) - i.e. retail's elem2 really is an 8-bit quantity and
// our combiner widened it to SI when it folded the u8 truncation away. NEXT PROBE: make the elem2 pseudo
// QI without adding an instruction (a use that pins QImode), not another declaration-order spelling.
// This body: 912 bytes = retail's exact 0x390, 227 vs 227 insns, 84 differing lines, all register names.
// ROUND 598 -dg AND -dl ON THIS EXACT BODY (dump: 2.6.0 cc1 -O2 -G8 -da -dl -dg on the unit .i): the round-583 NEXT PROBE above is DEAD, there IS NO SIZE TERM in local-alloc's priority sort (round-526 lever), so making elem2 QI cannot move it. Proof in one line: with a size term elem2 (203: 5 refs / 16 insns / 4 bytes) would score 2.5 and be processed FIRST, but the dump processes it FOURTH, so its quotient is 2*5/16 = 0.625 against m's 2*7/35 = 0.4.
//    THIS ROUND'S DUMP - order 220 82 85 203 180 193 83 78 81 76 86 71 77 72 80 74 79 73,
//    dispositions 71 t4  72 a1  73 a2  74 t5  76 t2  77 a0  78 v1  79 t6  80 t0  81 t1  82 v1
//    83 t0  85 a3  86 t3  180 a0  193 a0  203 v1  220 a0. NINE already sit in retail registers
//    (pA t4, pB a1, pFlag a2, bitAtk t5, weak t6, hitA t0, mul a3, mul2 t3, pair v1). The five that
//    differ are ONE chain off elem2 taking v1: elem2 v1 (retail t2), m t0 (v1), hitB t1 (t0),
//    elemAtk t2 (t1), elemDef a0 (t2).
//    WHAT WOULD PASS elem2: m needs a quotient above 0.625. At 7 refs its live range would have to
//    drop under 22 insns, and retail's own stream pins 35 (OR def to the last andi v1,#8 in the
//    second if block); the floor_log2 step at 8 refs gives 3*8/35 = 0.686, i.e. ONE MORE REFERENCE
//    to m, which is an instruction this body has no room for (both are 227 - retail's exact count).
//    MEASURED DEAD THIS ROUND: m = A; m |= B; in both arms (the round-524 two-step that adds a ref
//    for free elsewhere) 93.32 / 116 differing lines; a do { } while (0); barrier between the
//    m-elem2 group and the first if (elemAtk and elem2) BYTE-IDENTICAL 93.85 / 84 lines. Also noted
//    for whoever returns: this body carries one instruction retail does not (andi v0,t2,0xff after
//    elemAtk = pair - the QI truncation of a value gcc proves under 16 in retail) and is one short
//    elsewhere, so the two cancel in the size.
//    STILL DEAD from earlier rounds: elemDef u16 93.30, elemDef int 93.30, hitA int 93.39 / 908
//    bytes, weak s32 93.80, hitB s32 93.80, mul s32 88.56, elem2 s32 229 insns, hitA+hitB one
//    variable 93.82, pair u8 92.62, m u8 88.06, one pair-as-m variable 93.10, mask dropped 92.99,
//    permuter 4 min 1830 -> 1570 (ports to 93.83 / 228 insns). Preset is right: 2.6.0, with 2.7.2
//    89.81, cdk 85.73, -G0 identical, -O3 identical, -O1 78.43.
// best 93.85% (round 609 re-measure: 912 bytes = retail exact 0x390, 227 vs 227 insns, 84 differing lines).
// ROUND 609: the round-583/598 body re-measured unchanged under XenoBattle260, and the residual is still the
// one allocno chain off elem2 (elem2 v1 / m t0 / hitB t1 / elemAtk t2 / elemDef a0, retail elem2 t2 / m v1 /
// hitB t0 / elemAtk t1 / elemDef t2). NEW MEASUREMENTS this round, all with the unit preset:
// - block splitting does NOT reach the tie: a do { } while (0); barrier at six positions (after the elemDef
//   read, after pair >>= 12, before the first if (elemAtk & elem2), after hitB = 0, before mask = elem2 << 8,
//   before mul = 10) is BYTE-IDENTICAL every time - 93.85 / 84 lines. Lever b-block-barrier is closed here.
// - switch case order in the source (2,1,4,8 / 2,1,8,4 / 1,2,8,4) is BYTE-IDENTICAL; gcc sorts the case
//   nodes, so the switch-layout difference in the diff is a downstream effect, not a source order.
// - SOURCE SIGNAL, unexploited: retail has no andi 0xff on weak, on hitB or after elemAtk = pair, so those
//   three are not QI in retail, but making weak+hitB int only moves 93.85 -> 93.74 / 92 lines (still 227
//   insns) and pair u8 is 92.51, so the truncations are not the pivot.
// - other widths this round: mul2 int 92.05, mul2 u16 and mul2 s8 byte-identical to u8 (width invisible),
//   hitA int 93.39 / 908 bytes, bitAtk int 83.29, pair int 93.68, mask u32 identical, weak+hitB int with
//   mask u32 / mul2 u16 / a (u16) cast on the shift all 93.74.
// Do not spend another spelling here: the -dl/-dg dumps below plus 9 permuter runs (PERMUTER_NONE) pin the
// rank pair, and this round shows neither a block boundary nor a case order moves it either.
// ROUND 652 REDO: re-measured unchanged (93.85% / 912 bytes / 227 vs 227 insns / 84 differing lines) and
// three shapes, no new best. elem2 u16 92.97 / 920 bytes / 229 insns; ONE shared elem2 definition moved
// after the bitAtk if/else 92.12 / 912 / 227 / 136 lines (the andi+srl then sit in one place, so retail does
// compute elem2 per arm - confirmed); an explicit (u8) cast on each assignment BYTE-IDENTICAL (93.85), so
// combine keeps splitting it. THE AXIS IS elem2 LIVE LENGTH, NOT m's REF COUNT: retail's elem2 (t2) lives
// from the arm's andi to the switch's sll t2,8 ~48 insns => 2*5/48 = 0.21, i.e. UNDER m's 0.4, which is why
// m takes v1 there; our allocno 203 spans 16 insns => 0.625 and overtakes it. Any body that makes elem2 one
// long-lived pseudo across both arms flips the whole chain; no spelling found that stops combine from
// re-forming it per block, and adding a reference to m instead needs an instruction the 227-insn stream
// does not have.
// ROUND 672: re-measured 93.85% / 912 bytes / 227 vs 227 insns unchanged. ONE new spelling, no new best: an
// extra per-arm `u16 masked = m & 0xF00; elem2 = masked >> 8;` variable (the round-433 'second C variable'
// move) is BYTE-IDENTICAL to the body below - combine folds it back into the same andi+srl - so the elem2
// allocno cannot be re-shaped by naming its intermediate. Park stays closed: 9 permuter runs (NONE) and the
// -dl/-dg dumps above pin the rank pair.
// ROUND 692: re-measured unchanged under XenoBattle260 (93.85% / 912 bytes = retail exact 0x390 / 227 vs 227
// insns / 84 differing lines, every line a register name). FOUR new spellings, no new best: elem2 two-statement
// in place (elem2 = m & 0xF00; elem2 >>= 8;) 90.87 / 164 lines (it puts andi+srl both in elem2 own register, so
// the andi temp cannot die early as retail v1 does); m u32 93.79 / 916 bytes / 228 insns (rejected: wrong size);
// if (pair & elemAtk) swapped test operands BYTE-IDENTICAL 93.85 (gcc already commutes, so the surviving
// andi 0xff cannot be reached from operand order); dead elem2 initialiser analysed and skipped, both arms define
// it so flow deletes it before local-alloc and the allocno is unchanged. Park stays CLOSED at the elem2
// live-length axis: rounds 583/598 already read the quotients off -dl/-dg and both sides are pinned by
// retail own 227-insn stream, so do not re-open this without a new idea about elem2 liveness.
// ROUND 724: NEW BEST BODY (instruction-wise). objdiff reads 93.21% (912 bytes, retail-exact 0x390) but only 72 differing
// lines against the round-609 body's 84, and objdiff fuzzy is non-monotone, so judge by the instruction diff: the first 72
// instructions of this body are BYTE-IDENTICAL to retail and four of the five registers are retail's (elemAtk t1, elemDef t2,
// hitB t0, mul a3, mul2 t3, weak t6). THE FIND: elemDef and elem2 are ONE SOURCE VARIABLE, not two. Retail gives elemDef t2 at
// 26A28 and elem2 t2 at 26B1C, i.e. the same register reused across a death - ours had elemDef a0 / elem2 v1 because they were
// two pseudos, and elem2's short high-priority allocno then won v1 and rotated the whole chain. Reusing one u8 for both
// assignments (elemDef = (pair & 0xF00) >> 8 in each arm, then elemDef << 8 for mask) deletes the elem2 allocno and the
// rotation collapses: 93.85 -> 93.21 only because objdiff weights the three remaining regions differently.
// Residual after the find, three regions and one tie:
// 1. ONE extra 'andi v0,t1,0xff' after 'move t1,v1' (elemAtk = pair, QI = HI truncation). Retail's elemAtk is never truncated
//    after the move, yet retail DOES truncate it for the ==0 test and again for the switch, so retail's elemAtk is not QI at
//    the and. Measured this round: elemAtk u16 with an explicit '& 0xFF' at the ==0 test and at the switch (the only
//    spelling that reproduces both retail andis) is 89.61 / 932 bytes / 232 insns - rejected, gcc keeps the whole variable
//    HImode and pays sll/srl elsewhere; elemAtk u16 with plain tests loses retail's two andis (not measured, superseded).
// 2. m's home: retail copies it into v1 (pair's dead home) and lets the andi use v1 as scratch, ours copies it into a0 and the
//    andi clobbers v0. Giving m pair's role (one 'pair' variable reused as m) is 92.73 / 916 / 228 - rejected, wrong size.
// 3. the switch comparison tail: retail emits 'bne' where we emit 'beq' for case 8 and orders the 0x400/0x800/0x100 andis
//    differently; source case order is byte-identical (round 609) so this is downstream of the two regions above.
// STILL CLOSED: everything in the earlier notes below (9 permuter runs NONE, block barriers, case order, widths).
// NEXT IDEA for whoever lands here: with elemDef/elem2 now one variable, re-run the permuter from THIS body - the allocno
// landscape is different from the one the nine earlier runs explored.
// BEST 93.79% / 912 bytes (retail 0x390) / 227 vs 227 insns / 68 differing lines, XenoBattle260.
// ROUND 744: NEW BEST (was 93.21). Two permuter finds from the round-724 body, hand-ported, both REAL:
//   (1) mask = hitB; if (mask)   in the second 'if (elemAtk & elemDef)' block -> 93.47, and
//   (2) mask = weak; if (mask)   in the first one                            -> 93.79.
//   A dead copy of the flag into the u16 mask before its test deletes both 'andi v0,tN,0xff' (retail has plain
//   'move v0,t6' / 'move v0,t0'), i.e. it makes weak/hitB HImode-shaped at the test. mask is overwritten later
//   by 'mask = elemDef << 8', so the copies are harmless.
// THIRD permuter find, measured but NOT usable: 'flagBit = 2; if (m & flagBit)' in the bitAtk!=0 arm (an SI
// temporary instead of the literal 2). It buys the m home (retail m in v1, ours was a0) and reads 95.52% /
// 83 lines, but the body is 228 insns / 916 bytes -- retail is 227 / 0x390, so it can never link. int vs
// unsigned int is identical; u16 flagBit is BYTE-IDENTICAL to this body (no change at all). The extra insn is
// region 1's 'andi v0,t1,0xff' (see below): with the SI temp gcc also stops cross-jumping the else arm's
// failing path onto the shared 'and v0,t1,t2' and duplicates it (retail does duplicate it too -- 26B60 delay
// slot + 26B68 join -- so flagBit's arm region is instruction-exact; the +1 is region 1 alone).
// NEXT IDEA for whoever lands here: body = this one + flagBit (95.52, everything but region 1 exact) MINUS one
// instruction. Killing region 1's extra andi (below) would give 227 insns with retail's m home too.
// REMAINING RESIDUAL (3 regions):
// 1. 'andi v0,t1,0xff' after 'move t1,v1' (elemAtk = pair, QI truncation). Retail emits 'and v0,t1,v1' with the
//    raw elemAtk and truncates elemAtk only for the '== 0' test and the switch. Measured this round: elemAtk u16
//    with '& 0xFF' at the ==0 test and at the switch 90.12 / 932 / 232 (whole allocation rotates -- elemAtk is
//    QI, do not widen it); 'if (elemAtk & pair & 0xFF)' and 'elemAtk = (u8)pair' both BYTE-IDENTICAL (no help).
// 2. m's home is v1 (retail) in the flagBit body, a0 in this one; and the andi/srl/move order in the two arms
//    differs by one slot.
// 3. the switch tail: retail 'bne a0,v0' for case 8 with its body inline at 26C10, ours 'beq' (downstream of 2).
// STILL CLOSED: 9 earlier permuter runs, block barriers, source case order, widths, elem2 live-length axis (all
// in the notes below). Region 1 is the single instruction that stands between this park and a linkable 95.5+.
/*
void func_80096494(u16 *pA, u16 *pB, u8 *pFlag) {
    u8 bitAtk;
    u8 bitDef;
    u8 elemAtk;
    u8 elemDef;
    u8 weak = 0;
    u8 hitA = 0;
    u8 hitB;
    u16 pair;
    u16 m;
    u16 mask;
    s8 mul;
    u8 mul2;

    bitAtk = g_BattleCurWorkBlock->slots[g_BattleCurSlotIndex].state.flags >> 7;
    elemAtk = g_BattleCurrentRow->element & 0x3F;
    elemDef = g_BattleTargetSlotEntry->element & 0x3F;
    bitDef = g_BattleCurWorkBlock->slots[g_BattleTargetSlotIndex].state.flags >> 7;
    if (bitDef == 0) {
        pair = g_BattleActingSlot->activeEffectFlags7 | g_BattleActingSlot->accessoryEffectFlags7;
    } else {
        pair = g_BattleTargetSlotState->activeEffectFlags3 | g_BattleTargetSlotState->accessoryEffectFlags3;
    }
    pair >>= 12;
    if (g_BattleCurrentRow->actionFlags & 0x100) {
        weak = 1;
    }
    if (elemAtk == 0) {
        if (pair != 0) {
            elemAtk = pair;
        }
    }
    if (elemAtk & pair) {
        hitA = 1;
    }
    mul = 10;
    mul2 = 10;
    if (elemAtk & elemDef) {
        if (g_BattleTargetSlotEntry->element & 0x40) {
            mul = 0x12;
        } else {
            mul = 0xF;
        }
        if (hitA) {
            mul += 2;
        }
    }
    hitB = 0;
    if (bitAtk == 0) {
        m = g_BattleTargetSlotEntry->activeEffectFlags7 | g_BattleTargetSlotEntry->accessoryEffectFlags7;
        elemDef = (m & 0xF00) >> 8;
        hitB = (m >> 1) & 1;
    } else {
        m = ((BattleSlotState *)g_BattleCurSlotState)->activeEffectFlags3 |
            ((BattleSlotState *)g_BattleCurSlotState)->accessoryEffectFlags3;
        elemDef = (m & 0xF00) >> 8;
        if (m & 2) {
            hitB = 1;
        }
    }
    if (elemAtk & elemDef) {
        mask = weak;
        if (mask) {
            mul -= 3;
            if (m & 4) {
                mul -= 3;
            }
            if (m & 8) {
                *pFlag = 4;
            }
        }
    }
    if (elemAtk & elemDef) {
        mask = hitB;
        if (mask) {
            mul -= 3;
            if (m & 4) {
                mul -= 3;
            }
            if (m & 8) {
                *pFlag = 4;
            }
        }
    }
    mask = elemDef << 8;
    switch (elemAtk) {
    case 1:
        if (mask & 0x200) {
            mul += 3;
        }
        break;
    case 2:
        if (mask & 0x100) {
            mul += 3;
        }
        break;
    case 4:
        if (mask & 0x800) {
            mul += 3;
        }
        break;
    case 8:
        if (mask & 0x400) {
            mul += 3;
        }
        break;
    }
    if (mul < 1) {
        mul = 1;
    }
    if (mul2 == 0) {
        mul2 = 1;
    }
    *pA = *pA * mul / 10;
    *pB = mul2 * *pB / 10;
    if (g_BattleActingSlot->accessoryEffectFlags5 & 0x10) {
        *pA += *pA / 5;
    }
    if (g_BattleTargetSlotEntry->accessoryEffectFlags5 & 0x10) {
        *pB += *pB / 5;
    }
}*/
INCLUDE_ASM("asm/battle/nonmatchings/main/misc18", func_80096494);















void BattleRollPercentAndSetState38(void) {
    s32 t = g_BattleActingSlot->ether + g_BattleCurrentRow->chanceBonus;

    if (rand() % BATTLE_PERCENT_ROLL_RANGE >= t) {
        g_BattleCurWorkBlock->commandCode = 0x38;
        g_BattleAmountThirdFlag = 1;
    }
}
void BattleRollPercentAndSwapActiveActor(void) {
    BattleTableEntry *pTarget;
    u8 *pBase;
    BattleTableEntry *pActor;
    BattleTableEntry *pOld;
    u16 t;
    u8 sel;
    u8 s;
    u8 tmp;
    s32 lim;

    pTarget = g_BattleTargetSlotEntry;
    if (pTarget->activeEffectFlags1 & 0xA000) {
        return;
    }
    t = pTarget->activeEffectFlags2;
    if (t & 0x1000) {
        return;
    }
    sel = g_BattleTargetSlotIndex;
    if (sel < MAX_PARTY_MEMBERS && !(t & 0x2000)) {
        return;
    }
    if (!(pTarget->activeEffectFlags4 & 0x1000)) {
        return;
    }
    t = g_BattleCurrentRow->actionFlags;
    if (t & 0x2000) {
        return;
    }
    if (t & BATTLE_ROW_FLAG_ETHER_ACTION) {
        return;
    }
    pBase = (u8 *)g_BattleCurWorkBlock->slots;
    pActor = (BattleTableEntry *)(pBase + sel * sizeof(*pActor));
    if (pActor->state.flags & BATTLE_SLOT_GEAR_STATUS_FLAG) {
        return;
    }
    lim = BATTLE_SWAP_CHANCE_PERCENT;
    if (pTarget->characterId == 0) {
        lim = BATTLE_SWAP_CHANCE_PERCENT_CHARACTER_0;
    }
    if (lim < rand() % BATTLE_PERCENT_ROLL_RANGE) {
        return;
    }
    if (g_BattleCurrentRow->opcode == 2) {
        return;
    }
    tmp = g_BattleCurSlotIndex;
    s = g_BattleTargetSlotIndex;
    pOld = g_BattleActingSlot;
    g_BattleTargetSlotIndex = tmp;
    g_BattleActingSlot = g_BattleTargetSlotEntry;
    g_BattleTargetSlotEntry = pOld;
    g_BattleCurSlotIndex = s;
    // row table at +0x1378, 0x5F0 bytes per slot (inside BattleWorkBlock's
    // unk450, so it is reached by offset)
    g_BattleCurrentRow = (BattleRow *)((u8 *)g_BattleCurWorkBlock + g_BattleTargetSlotIndex * BATTLE_ACTOR_ROW_STRIDE + 0x1378);
    g_BattleCurWorkBlock->slotStates[g_BattleTargetSlotIndex] = 7;
    g_BattleCurWorkBlock->slotAmounts[g_BattleTargetSlotIndex] = 0;
    g_BattleCurWorkBlock->commandCode = 0x34;
}
/* The evade modifier's read must stay volatile: written plainly cc1 folds the sign extension into
   the load instead of retail's lbu then sll 24/sra 24. The two threshold rolls each need their own
   roll and limit locals, and the first one also stores its roll into `flags` (dead by then) - the
   redefinition is what keeps cc1 from hoisting the limit's addiu into the divider's post-mult
   slots, and a fifth local instead of the reuse costs the 1288-byte frame. */
s32 BattleRollHitResult(void) {
    s32 evade;
    s32 hit;
    s32 low;
    s32 high;
    u16 flags;
    s32 diff;
    s32 roll;
    s32 limit2;
    s32 roll2;
    s32 limit;

    evade = g_BattleActingSlot->evade;
    hit = g_BattleTargetSlotEntry->hit;
    low = 0;
    high = 0;

    if ((g_BattleCurrentRow->actionFlags & 0x40) != 0 &&
        (g_BattleSlotConditions[g_BattleCurSlotIndex][0] & 0x80) != 0) {
        return 3;
    }

    if (g_BattleActingSlot->characterId == 4) {
        if ((g_BattleCurrentRow->weaponSlotFlags & 0x80) != 0 &&
            g_GameState.gearPartsIds[0x6C + g_BattleActingSlot->extraWeaponIds[0]] == 0) {
            D_800C34AE = 1;
            return 3;
        }
        if ((g_BattleCurrentRow->weaponSlotFlags & 0x10) != 0 &&
            g_GameState.gearPartsIds[0x6C + g_BattleActingSlot->extraWeaponIds[3]] == 0) {
            D_800C34AE = 1;
            return 3;
        }
    }

    if ((g_BattleCurrentRow->actionFlags & 0x200) != 0) {
        if ((g_BattleTargetSlotEntry->blockFlags & 0x8) != 0) {
            return 3;
        }
        if ((g_BattleSlotConditions[g_BattleCurSlotIndex][0] & 0x80) != 0) {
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
        low -= 50;
    }
    if ((g_BattleActingSlot->activeEffectFlags3 | g_BattleActingSlot->accessoryEffectFlags3) & 0x1000) {
        low += 30;
    }
    if ((flags & 0x800) != 0) {
        high += 50;
    }

    // A volatile read is what keeps cc1 from folding the sign extension into the load: the
    // byte must come out lbu + sll 24 + sra 24, as retail has it.
    diff = evade + (s8)(*(volatile u8 *)&g_BattleCurrentRow->evadeModifier) - hit;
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
    roll = (flags = rand() % BATTLE_PERCENT_ROLL_RANGE - diff);
    limit = high - 90;
    if ((s16)roll >= (s16)(low - limit)) {
        return 3;
    }
    roll2 = rand() % BATTLE_PERCENT_ROLL_RANGE - diff;
    limit2 = high - 85;
    if ((s16)roll2 >= (s16)(low - limit2)) {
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

    if (g_BattleCurWorkBlock->slots[g_BattleTargetSlotIndex].state.flags & BATTLE_SLOT_GEAR_STATUS_FLAG) {
        for (i = 0; i < 3; i++) {
            weaponAttacks[i] = g_BattleTargetSlotState->weaponData[i].attack;
        }
        attack = g_BattleTargetSlotState->engineOutput * g_BattleTargetSlotState->attack;
        if ((g_BattleTargetSlotState->activeEffectFlags2 | g_BattleTargetSlotState->accessoryEffectFlags2) & 0x1000) {
            attack = attack + g_BattleTargetSlotState->engineOutput * 2;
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
    } else if ((g_BattleCurWorkBlock->slots[g_BattleTargetSlotIndex].state.flags & BATTLE_SLOT_GEAR_STATUS_FLAG) == 0) {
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

    if (g_BattleTargetSlotIndex < MAX_PARTY_MEMBERS) {
        if (g_BattleActingSlot->characterId == 7) {
            func_8009B46C(&amount);
        }
        if (g_BattleActingSlot->characterId == 4 || (g_BattleCurrentRow->element & 0x20)) {
            if (g_BattleTargetSlotEntry->element & 0x20) {
                amount += (u16)amount >> 2;
            }
            if ((*(u32 *)&g_BattleTargetSlotEntry->element & 0x60) == 0x60) {
                amount += (u16)amount >> 2;
            }
        }
        if (g_BattleActingSlot->characterId == 8 && (g_BattleSlotConditions[g_BattleTargetSlotIndex][0] & 0x80) == 0 &&
            (g_BattleCurrentRow->actionFlags & BATTLE_ROW_FLAG_ETHER_ACTION)) {
            amount = amount * g_BattleSlotAmountPercent[g_BattleTargetSlotIndex][0] / 4;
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
s16 BattleComputeSlotActionAmount(void) {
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

    switch (g_BattleCurrentRow->pad1B) {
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
                g_BattleCurWorkBlock->commandCode = 0x39;
                return 0;
            }
            g_BattleTargetSlotEntry->activeEffectFlags7 &= 0xFFF;
        }
        if (flags & 0xF00) {
            if (g_BattleTargetSlotEntry->accessoryEffectFlags7 & 0xF00) {
                g_BattleCurWorkBlock->commandCode = 0x39;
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
            if (BattleTestActorSlotFlagsC002ByMode()) {
                g_BattleTargetSlotEntry->activeEffectFlags1 |= flags;
                g_BattleCurWorkBlock->commandCode = 0x31;
                g_BattleTargetSlotEntry->conditionFlags = 0xFFEF;
            } else {
                g_BattleCurWorkBlock->commandCode = 0x32;
            }
        }
        break;
    case 2:
        g_BattleTargetSlotEntry->activeEffectFlags2 |= flags;
        if (flags & 0x800) {
            g_BattleTargetSlotEntry->conditionFlags |= 0x20;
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

    BattleSetCommandCodeForSlotKindFlag(kind, flags);
    return 1;
}
void BattleClearAllSlotStates(void) {
    s16 i;

    for (i = BATTLE_SLOT_COUNT - 1; i != -1; i--) {
        g_BattleCurWorkBlock->slotStates[i] = BATTLE_SLOT_STATE_CLEARED;
        g_BattleCurWorkBlock->slotAmounts[i] = 0;
    }
}
// PARKED 99.56% (round 448), retail's exact 3024 bytes / 752 instructions, every branch offset
// matching, 76 differing lines left in THREE allocation mirrors:
// (a) the characterId == 4 arms load g_BattleActingSlot into $a2 where retail has $a0, so the
//     workblock pseudo takes $a0 (retail $v1) and its sum is index-first (addu a0,a0,a1) where
//     retail has addu v1,v1,a1;
// (b) the two doubling loops (0x106B / 0x223B) keep the base in $v0 and the index sum in $v1,
//     retail the other way round (same instruction, lui/lw v0 vs lui/lw v1);
// (c) the two halving loops mirror the index through $v1/$v0 and carry their trailing
//     andi v1,a0,0xff across the backedge where retail carries andi v0,a0,0xff.
// ROUND 448 WINS, keep them (permuter-found, both are the DROP-INTERMEDIATE-POINTER shape):
//   99.51 -> 99.52  pDst = (u8*)(pWorkBlock = g_BattleCurWorkBlock) + i * 8 in the characterId
//                   != 4 arm - the embedded temp on THIS arm only (the == 4 arm must stay plain)
//   99.52 -> 99.56  delete `pDst = (u8*)g_BattleCurWorkBlock;` and write the four stores at
//                   0x3F4/0x3F5/0x800/0x801 straight off ((u8*)g_BattleCurWorkBlock + (snapOffset
//                   = i * K)); pDst then only feeds the two arms. 86 -> 76 differing lines.
//   Round 448 permuter: run 1 (906 it, base 370 -> 365, found the pWorkBlock temp), run 2 (1049
//   it, 365 -> 330, found the pDst drop), run 3 (1021 it, base 330 best 330 = PARKED HERE).
// THIS ROUND'S WINS, keep them: the EMBEDDED-ASSIGNMENT temp (an assignment written inside the
// address, lever b-embedded-assignment-temp-for-addu-order) closed 15 of the 59 differing lines
// and is the only spelling that ever moved this function off 98.83:
//   98.83 -> 99.41  ((u16*)((u8*)g_BattleCurWorkBlock + (gearRowOffset = i * 0x690)))[0x140A]
//                   (the 0x2814 store: cc1 now loads the base before the /9 reciprocal)
//   99.41 -> 99.49  the same temp on the six snapshot byte stores at 0x1029..0x102E
//   99.49 -> 99.51  the same temp on the u32/u16 pair at 0x3F4/0x800
//   each edit is one site and the temp must sit INSIDE the address; assigning it in its own
//   statement hoists the base load instead. The temp is s32 snapOffset / gearRowOffset.
// MEASURED (earlier rounds, do not redo; all worse than 99.51):
// - double negation on the six byte stores, (u8*)base - -(i * 8): 98.23, cc1 commoned the
//   negated index into one `negu` and printed `subu`, where retail has addu (+1 instruction).
// - a typed BattleRow view of the row tables, [i * 38 + j].unk12[1]: 96.85; the same cast but
//   keeping i * 0x5F0 and folding +0x1058 into the displacement: 97.76. The typed member write
//   costs the base register retail has, so keep the flat byte subscript.
// - the embedded temp inside the arms' pDst (pDst = (u8*)base + (snapOffset = i * 8)):
//   98.82 and 750 instructions - it breaks the per-arm sll duplication that the byte count needs.
// - index-first source for the six stores, *(u8 *)(i * 8 + (mem_addr)g_BattleCurWorkBlock + K):
//   byte-identical to the base-first subscript (99.41 at the time), so the order is the
//   legitimiser, not the C (lever a-addu-index-first-is-the-legitimiser).
// - PRESET CONFIRMED CLOSED: try_flags.sh on this body gives 2.7.2-cdk 91.23 and plain 2.7.2
//   93.92 against 98.83 under the unit's XenoBattle260, so the unit preset is right.
// Earlier rounds' measurements (still valid): the 3-statement in-place form (pDst = base;
// pDst += i * 8; pDst[k]) gives base-first for ONE site (98.64) but drops to 98.43 across all
// six; the 2-statement pointer local for those six is 98.39; the shared-pDst variant loses three
// instructions (96.04); the in-place pointer inside a row loop moves the hoisted i*0x5F0 from a1
// to a2 (98.43). Eight permuter runs total on this body, 878 iterations the largest before
// round 448's (see above); the residual left is THREE local-alloc mirror pairs of the class
// tools/rounds/levers.md calls unreachable-by-spelling (a-global-allocno-priority-is,
// a-lreg-dump-gives-the): same instructions, registers exchanged. No -dl dump has been taken
// on THIS body yet - that is the cheapest next probe, not another spelling.
// Source facts, do not re-derive: the four growth statements divide by 20 (retail 0x66666667
// >> 3), not 10; the two row tables are 0x26 and 0x2A rows of 0x28 bytes at +0x1058 and +0x2228
// with the flag byte at row +0x13 and must be indexed FLAT or gcc re-forms the base; the gates
// are accessoryEffectFlags4 & 0x2000 (double every row) and accessoryEffectFlags5 & 0x4000
// (halve); the g_GameState tail (0x1930 u16, 0x89A, 0x834, and g_BattleOptionFlags + 9 ==
// g_GameState + 0x2355) must be reached through g_GameState itself, one base and four
// displacements.
// ROUND 461: the -dl DUMP IS TAKEN, and it says the three mirrors are LOCAL-ALLOC hand-outs, so the
// -dg allocno-quotient levers do not apply: every mirrored value is a BLOCK-LOCAL qty ("in block N").
// Recipe: copy build/src/battle/main/misc18.c.i to a scratch dir and run the unit's own cc1 with this
// unit's cc_flags plus -O2 -G8 -da -dl -dg; .lreg/.rtl land next to the input (one container run).
// The 0x106B halving loop is basic block 32; its -dl lines are
//   base load (g_BattleCurWorkBlock)   6 times across 6 insns
//   j * 0x28 chain                     6 times across 3 insns
//   j * 0x28 + i * 0x5F0               6 times across 2 insns
//   j & 0xff                           9 times across 3 insns
//   address + 0x106B                   9 times across 5 insns
// local-alloc sorts by n_deaths/n_refs then live_length, so the base - the only 6-ref qty that lives
// 6 insns - is processed ahead of the andi's 9-ref qty and takes the first free caller register:
// that is THIS body's arrangement (base $v0, chain $v1). Retail's mirror needs the base on the other
// side of the andi's rank, and both counts are pinned by retail's own eleven instructions there, so
// the pair is not a spelling away. A 4th permuter run on this body agrees: PERMUTER_NONE, 928
// iterations, base=330 best=330. Parked on these numbers instead of a 5th run.
// ROUND 546 RE-VERIFIED the parked body under the unit's own XenoBattle260 preset: 99.56%, retail's
// exact 3024 bytes / 752 instructions, 76 differing lines, and the diff is still exactly the three
// mirrors (a)/(b)/(c) below - nothing else has drifted. One more 4-minute permuter run (-j 2) on this
// body: PERMUTER_NONE, 986 iterations, base=330 best=330. With 5+ runs on this body and the -dl dump
// above showing every mirrored value is a block-local local-alloc hand-out, the rank pair is closed;
// do not spend another spelling here - the open work in this unit is elsewhere.
// PARKED 99.56% (re-measured round 549): 3024 bytes / 752 instructions on BOTH sides, so all 76
// residual lines are register names at identical instruction positions - three local-alloc hand-out ties:
// (a) the characterId == 4 arm's two arms pick $a0/$a2 for the g_BattleActingSlot region copy and $v1/$a0
//     for the workblock one;
// (b) the doubling loops (0x106B / 0x223B) hold the base in $v0 and the row offset in $v1, retail the
//     other way round;
// (c) the halving loops carry j & 0xff in $v0 across the backedge where retail carries it in $v1.
// Round 549: a 9th permuter run on this exact body (--minutes 3 -j 2, 629 iterations) is PERMUTER_NONE,
// base=330 best=330, i.e. the same verdict as the 8 runs recorded below.
// NEW OBSERVATION (round 549): retail RELOADS g_BattleActingSlot (lui %hi + lw) dozens of times through the
// loop body instead of holding one long-lived copy, and this body reloads it at exactly the same
// positions, so (a) is NOT one CSE'd pointer handed to the wrong register - it is a short-lived
// per-region copy contending with its neighbours in a tiny block, like (b) and (c). That is why every
// long-lived-value spelling (pointer locals, pgmname declaration orders) measured below moves nothing.
// Source facts, do not re-derive: the four growth statements divide by 20 (retail 0x66666667 >> 3); the
// two row tables are 0x26 and 0x2A rows of 0x28 bytes at +0x1058 and +0x2228 with the flag byte at
// row +0x13 and must be indexed FLAT; the gates are accessoryEffectFlags4 & 0x2000 (double every row)
// and accessoryEffectFlags5 & 0x4000 (halve); the g_GameState tail (0x1930 u16, 0x89A, 0x834, and
// g_BattleOptionFlags + 9 == g_GameState + 0x2355) is reached through g_GameState itself, one base and
// four displacements.
// KEEP (measured wins): the embedded-assignment temps (snapOffset / gearRowOffset written INSIDE the
// address) on the 0x1029..0x102E / 0x3F4 / 0x800 snapshot stores and on the 0x2814 gear-row store, and
// pDst = (u8*)(pWorkBlock = g_BattleCurWorkBlock) + i * 8 in the characterId != 4 arm only (98.83 ->
// 99.56 together).
// CLOSED: -dl dump (round 461) shows the (b)/(c) pair is a local-alloc hand-out order whose ref/live
// counts retail's own eleven instructions pin, and 9 permuter runs agree (PERMUTER_NONE every time).
// Do not spend another spelling here.
/*
void func_80097D5C(void) {
    BattleTableEntry *pSlot;
    u8 i;
    u8 j;
    u8 *pFlags;
    u16 effectFlags;
    u8 *pSlotBytes;
    u8 *pStats;
    u8 *pDst;
    BattleWorkBlock *pWorkBlock;
    s32 gearRowOffset;
    s32 snapOffset;

    for (i = 0; i < 3; i++) {
        if (g_BattleActorCharIds[i] == BATTLE_SLOT_CHARACTER_NONE) {
            continue;
        }
        g_BattleActingSlot = &g_BattleCurWorkBlock->slots[i];
        g_BattleTargetSlotState = &g_BattleActingSlot->state;
        pFlags = &g_BattleActingSlot->state.commandCounter;
        if (g_BattleActorCharIds[i] == 9) {
            g_GameState.characters[9].characterId = 9;
            g_BattleActingSlot->characterId = 9;
        }
        if (g_BattleActorCharIds[i] == 10) {
            g_GameState.characters[10].characterId = 10;
            g_BattleActingSlot->characterId = 10;
        }
        if (g_BattleActingSlot->characterId == 4) {
            pDst = (u8 *)g_BattleCurWorkBlock + i * 8;
            pDst[0x1028] = g_BattleActingSlot->weaponSlot0Attack + g_BattleActingSlot->weaponSlots[2].attack;
        } else {
            pDst = (u8 *)(pWorkBlock = g_BattleCurWorkBlock) + i * 8;
            pDst[0x1028] = g_BattleActingSlot->attack + g_BattleActingSlot->weaponSlot0Attack;
        }
        ((u8 *)g_BattleCurWorkBlock + (snapOffset = i * 8))[0x1029] = g_BattleActingSlot->evade;
        ((u8 *)g_BattleCurWorkBlock + (snapOffset = i * 8))[0x102A] = g_BattleActingSlot->defense + g_BattleActingSlot->defenseFromAccessories;
        ((u8 *)g_BattleCurWorkBlock + (snapOffset = i * 8))[0x102B] = g_BattleActingSlot->hit;
        ((u8 *)g_BattleCurWorkBlock + (snapOffset = i * 8))[0x102C] = g_BattleActingSlot->ether;
        ((u8 *)g_BattleCurWorkBlock + (snapOffset = i * 8))[0x102D] = g_BattleActingSlot->etherDefense;
        ((u8 *)g_BattleCurWorkBlock + (snapOffset = i * 8))[0x102E] = g_BattleActingSlot->agility;
        ((u32 *)((u8 *)g_BattleCurWorkBlock + (snapOffset = i * 8)))[0x3F4] = g_BattleActingSlot->unk3C;
        ((u32 *)((u8 *)g_BattleCurWorkBlock + (snapOffset = i * 8)))[0x3F5] = g_BattleActingSlot->unk40;
        ((u16 *)((u8 *)g_BattleCurWorkBlock + (snapOffset = i * 4)))[0x800] = g_BattleActingSlot->maxHp;
        pSlot = g_BattleActingSlot;
        effectFlags = 0;
        ((u16 *)((u8 *)g_BattleCurWorkBlock + (snapOffset = i * 4)))[0x801] = g_BattleActingSlot->maxMp;
        g_BattleActingSlot->attack += g_BattleActingSlot->attackFromEquipment;
        pSlot->blockFlags = 0;
        g_BattleActingSlot->defense += g_BattleActingSlot->defenseFromEquipment;
        g_BattleActingSlot->agility += g_BattleActingSlot->agilityFromEquipment;
        g_BattleActingSlot->ether += g_BattleActingSlot->etherFromEquipment;
        g_BattleActingSlot->etherDefense += g_BattleActingSlot->etherDefenseFromEquipment;
        g_BattleActingSlot->evade += g_BattleActingSlot->equipmentPercents[0];
        g_BattleActingSlot->hit += g_BattleActingSlot->equipmentPercents[1];
        if (g_BattleActingSlot->agility >= 0x11) {
            g_BattleActingSlot->agility = 0x10;
        }
        if (g_BattleActingSlot->accessoryEffectFlags5 & 0x100) {
            g_BattleActingSlot->evade += g_BattleActingSlot->evade >> 2;
            g_BattleActingSlot->hit += g_BattleActingSlot->hit >> 2;
        }
        g_BattleActingSlot->hp = g_BattleActingSlot->hp + g_BattleActingSlot->maxHp * g_BattleActingSlot->accessoryEffectFlags8 / 20;
        g_BattleActingSlot->mp = g_BattleActingSlot->mp + g_BattleActingSlot->maxMp * g_BattleActingSlot->mpPercentFromAccessories / 20;
        g_BattleActingSlot->maxHp = g_BattleActingSlot->maxHp + g_BattleActingSlot->maxHp * g_BattleActingSlot->accessoryEffectFlags8 / 20;
        g_BattleActingSlot->maxMp = g_BattleActingSlot->maxMp + g_BattleActingSlot->maxMp * g_BattleActingSlot->mpPercentFromAccessories / 20;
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
        pFlags[0] = 0;
        g_BattleTargetSlotState->baseDefense += g_BattleTargetSlotState->defenseFromEquipment;
        g_BattleTargetSlotState->valueBonus += g_BattleTargetSlotState->etherDefenseFromEquipment;
        g_BattleTargetSlotState->weight += g_BattleTargetSlotState->weightFromEquipment
                                          + g_BattleTargetSlotState->unk46;
        g_BattleTargetSlotState->damageReduction += g_BattleTargetSlotState->damageReductionFromEquipment;
        g_BattleTargetSlotState->responsiveness += g_BattleTargetSlotState->responsivenessFromEquipment;
        g_BattleTargetSlotState->agility += g_BattleTargetSlotState->agilityFromEquipment - g_BattleTargetSlotState->weightPenalty;
        g_BattleTargetSlotState->amountMultiplier += g_BattleTargetSlotState->statBonuses[4];
        if (g_BattleTargetSlotState->unk4F != 0 && g_BattleActingSlot->gearId != 0x12) {
            // The offset is formed by an assignment inside the address: cc1 then loads the
            // base before it materialises the /9 reciprocal, which is retail's order.
            ((u16 *)((u8 *)g_BattleCurWorkBlock + (gearRowOffset = i * BATTLE_GEAR_ROW_STRIDE)))[0x140A] =
                g_BattleTargetSlotState->maxHp / 10 * g_BattleTargetSlotState->unk4F * 2 / 9;
            ((u16 *)((u8 *)g_BattleCurWorkBlock + i * 0x690))[0x140A] /= 10;
            ((u16 *)((u8 *)g_BattleCurWorkBlock + i * 0x690))[0x140A] *= 10;
        }
        pFlags[1] = 0;
        if (g_GameState.conditionRows[g_BattleActingSlot->characterId].gearCommandMask & 0x1C00) {
            pFlags[1] = 1;
        }
        if (g_GameState.conditionRows[g_BattleActingSlot->characterId].gearCommandMask & 0x380) {
            pFlags[1] = 2;
        }
        if (g_GameState.conditionRows[g_BattleActingSlot->characterId].gearCommandMask & 0x70) {
            pFlags[1] = 3;
        }
        g_BattleTargetSlotState->attack = g_BattleTargetSlotState->attackPower;
        g_BattleTargetSlotState->unk3E = g_BattleTargetSlotState->attackPower;
        g_BattleTargetSlotState->attack += g_BattleTargetSlotState->statBonuses[6];
        g_BattleTargetSlotState->unk3E += g_BattleTargetSlotState->statBonuses[6];
        if (g_BattleActingSlot->accessoryEffectFlags4 & BATTLE_GEAR_EFFECT_FLAG) {
            for (j = 0; j < 0x26; j++) {
                ((u8 *)g_BattleCurWorkBlock)[i * 0x5F0 + j * 0x28 + 0x106B] <<= 1;
            }
            for (j = 0; j < 0x2A; j++) {
                ((u8 *)g_BattleCurWorkBlock)[i * 0x690 + j * 0x28 + 0x223B] <<= 1;
            }
        }
        if (g_BattleActingSlot->accessoryEffectFlags5 & 0x4000) {
            for (j = 0; j < 0x26; j++) {
                ((u8 *)g_BattleCurWorkBlock)[i * 0x5F0 + j * 0x28 + 0x106B] =
                    (((u8 *)g_BattleCurWorkBlock)[i * 0x5F0 + j * 0x28 + 0x106B] + 1) >> 1;
            }
            for (j = 0; j < 0x2A; j++) {
                ((u8 *)g_BattleCurWorkBlock)[i * 0x690 + j * 0x28 + 0x223B] =
                    (((u8 *)g_BattleCurWorkBlock)[i * 0x690 + j * 0x28 + 0x223B] + 1) >> 1;
            }
        }
        if (*(u8 *)&g_BattleActingSlot->commandPoints >= 50) {
            g_GameState.conditionRows[g_BattleActingSlot->characterId].gearCommandMask |= 8;
        }
        if (g_BattleActingSlot->characterId == 7) {
            g_BattleTargetSlotState->hp = g_BattleActingSlot->hp * BATTLE_ACTOR_HP_SCALE;
            g_BattleTargetSlotState->maxHp = g_BattleActingSlot->maxHp * BATTLE_ACTOR_HP_SCALE;
            pStats = &g_BattleActingSlot->unk57;
            g_BattleTargetSlotState->engineOutput = pStats[1];
            g_BattleTargetSlotState->baseDefense = g_BattleActingSlot->defense * 12;
            g_BattleTargetSlotState->valueBonus = g_BattleActingSlot->etherDefense * 6;
            g_BattleTargetSlotState->agility = g_BattleActingSlot->agility;
            effectFlags = g_BattleTargetSlotState->accessoryEffectFlags1 | 0x3C4;
            g_BattleTargetSlotState->accessoryEffectFlags1 = effectFlags;
            if (g_BattleActingSlot->accessoryEffectFlags2 & BATTLE_GEAR_EFFECT_FLAG) {
                g_BattleTargetSlotState->accessoryEffectFlags1 = effectFlags | 0x1000;
            }
        }
        if (g_BattleActingSlot->gearId == 0xF) {
            g_GameState.conditionRows[g_BattleActingSlot->characterId].statusFlags &= 0x8FFF;
        }
        if (g_BattleActingSlot->gearId == 0x12) {
            g_BattleActingSlot->conditionFlags = 0x238;
            g_BattleTargetSlotState->fuel = 0x26AC;
            g_BattleTargetSlotState->maxFuel = 0x26AC;
            pFlags[1] = 0;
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
    g_BattleActorSlotFlagTestMode = 3;
    for (i = 0; i < 3; i++) {
        if (g_BattleActorCharIds[i] == BATTLE_SLOT_CHARACTER_NONE) {
            g_BattleActorSlotFlagTestMode--;
        }
    }
    for (i = 0; i < 3; i++) {
        g_BattleCurWorkBlock->characterAmounts[i] = 0;
        g_BattleCurWorkBlock->gearAmounts[i] = 0;
    }
}*/
INCLUDE_ASM("asm/battle/nonmatchings/main/misc18", func_80097D5C);


void BattleResetSlotConditionCounters(void) {
    u8 i;
    u8 j;
    u8 v;
    BattleTableEntry *pSlot;
    u16 hp;
    u16 flag;

    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (g_BattleActorCharIds[i] != BATTLE_SLOT_CHARACTER_NONE) {
            pSlot = &g_BattleCurWorkBlock->slots[i];
            g_BattleActingSlot = pSlot;
            hp = pSlot->conditionFlags;
            g_BattleTargetSlotState = &pSlot->state;
            g_BattleSavedSlotUnk7A[i] = hp;
            for (j = 0; j < BATTLE_AGILITY_BONUS_COUNT; j++) {
                v = g_BattleSlotUnk98Deltas[j];
                if (v != 0) {
                    g_BattleTargetSlotState->agility -= v;
                    g_BattleTargetSlotState->agility += g_BattleTargetSlotState->statBonuses[j];
                }
            }
            if (g_BattleTargetSlotState->agility > BATTLE_AGILITY_MAX) {
                g_BattleTargetSlotState->agility = BATTLE_AGILITY_MAX;
            }
        }
    }

    flag = (u16)g_GameState.conditionRows[8].statusFlags;
    g_GameState.characters[8].agility = BATTLE_STAT_AGILITY_RESET;
    if (flag & 0x2000) {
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
u8 BattleSelectActionRow(u8 sel) {
    BattleWorkBlock *pBase = g_BattleCurWorkBlock;
    BattleTableEntry *pActor = (BattleTableEntry *)(sel * sizeof(BattleTableEntry) + (s32)pBase);
    BattleRow *pRow;
    BattleRow *pGearRow;
    s32 rowOffset;
    s32 other;
    s32 t;
    s32 v;
    s32 d;

    g_BattleActingSlot = pActor;
    g_BattleTargetSlotState = &pActor->state;
    rowOffset = BATTLE_CHAR_ROW_OFFSET;

    if (sel < MAX_PARTY_MEMBERS) {
        if ((pActor->state.flags & BATTLE_SLOT_GEAR_STATUS_FLAG) == 0) {
            pRow = (BattleRow *)((u8 *)(sel * BATTLE_ACTOR_ROW_STRIDE + rowOffset) + (s32)pBase +
                                 pBase->rowIndex * sizeof(BattleRow));
            g_BattleCurrentRow = pRow;
            other = pActor->agility;
            t = pRow->agilityOffset;
            if (t < other) {
                v = (other - t) * BATTLE_ACTION_COUNTDOWN_PER_AGILITY;
            } else {
                v = BATTLE_ACTION_COUNTDOWN_PER_AGILITY;
            }
        } else {
            rowOffset = BATTLE_GEAR_ROW_OFFSET;
            pGearRow = (BattleRow *)((u8 *)(sel * BATTLE_GEAR_ROW_STRIDE + rowOffset) + (s32)pBase +
                                     pBase->rowIndex * sizeof(BattleRow));
            g_BattleCurrentRow = pGearRow;
            other = pActor->state.agility;
            t = pGearRow->agilityOffset;
            if (t < other) {
                v = (other - t) * BATTLE_ACTION_COUNTDOWN_PER_AGILITY;
            } else {
                v = BATTLE_ACTION_COUNTDOWN_PER_AGILITY;
            }
        }
    } else {
        v = pActor->agility * BATTLE_ACTION_COUNTDOWN_PER_AGILITY;
    }

    if ((u16)v >= BATTLE_ACTION_COUNTDOWN_BASE + 1) {
        v = BATTLE_ACTION_COUNTDOWN_BASE - BATTLE_ACTION_COUNTDOWN_MIN;
    }
    v = BATTLE_ACTION_COUNTDOWN_BASE - v;
    d = rand() % (BATTLE_ACTION_COUNTDOWN_JITTER * 2) - BATTLE_ACTION_COUNTDOWN_JITTER;
    v -= d;
    BattleRestoreSlotConditionFlags();
    return v;
}
void BattleInitActiveSlotActions(u8 sel) {
    u8 i;
    u16 mask;

    BattleClearAllSlotStates();

    mask = 1;
    for (i = 0; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
        if (g_BattleCurWorkBlock->activeSlotMask & mask) {
            BattleApplyActionRowToSlot(i, sel);
        }
        mask <<= 1;
    }

    *(u16 *)((u8 *)g_BattleCurWorkBlock + 0x5FB0) = D_800D220E[sel].unk0;

    if (g_BattleCommandCellFlags & BATTLE_COMMAND_CELL_SKIPPED_FLAG) {
        g_BattleActionParam = 0xC2;
    }
}
// One 0x10-byte entry of the per-row action table the battle block keeps at +0x5518, indexed
// by the row BattleBeginAction runs: `power` scales every amount the row deals, `flags` says
// which effects it applies and `conditionFlags` is the effect bit word each of those effects
// hands to its condition timer.
typedef struct {
    /* 0x0 */ u8 unk0[0x8];
    /* 0x8 */ u8 power;
    /* 0x9 */ u8 conditionCount;
    /* 0xA */ s16 flags;
    /* 0xC */ s16 conditionFlags;
    /* 0xE */ u8 unkE[0x2];
} BattleActionEntry; // Size: 0x10

// One slot's half of BattleInitActiveSlotActions: applies the row the action runs to `slot` -
// the amount and curve target a damage row sets, the effect words each of its flag bits adds,
// and the slot's own curve mode. A row that set a curve target needs nothing more from this
// function, so the rest runs only for the rows that did not.
void BattleApplyActionRowToSlot(u8 slot, u8 row) {
    BattleTableEntry *pSlot = &g_BattleWorkBlock[slot];
    BattleActionEntry *pAction = (BattleActionEntry *)((u8 *)g_BattleWorkBlock + 0x5518) + row;
    BattleSlotState *pState = &g_BattleWorkBlock[slot].state;
    BattleWorkBlock *pBase = (BattleWorkBlock *)g_BattleWorkBlock;
    u8 curveCount = 0;
    u8 amountScale = 50;
    u8 curveScale = 10;
    u8 i;

    if (pAction->flags & 0x8000) {
        s32 amount = pAction->power * amountScale;
        s32 *pAmounts;
        g_BattleCurveTargetModes[slot] = 2;
        pAmounts = pBase->slotAmounts;
        pAmounts[slot] = amount;
        if (pSlot->accessoryEffectFlags3 & 0x80) {
            g_BattleCurWorkBlock->slotAmounts[slot] *= 2;
        }
        if (pSlot->unk36 & 0x8000) {
            g_BattleCurveTargetModes[slot] = 0;
        }
        curveCount = 1;
    }
    if (pAction->flags & 0x4000) {
        curveCount++;
        g_BattleCurveTargets[slot] = pAction->power * curveScale;
        g_BattleCurveTargetModes[slot] = 3;
    }
    if (curveCount != 0) {
        return;
    }
    if ((g_BattleSlotConditions[slot][0] & 0x80) && pAction->flags != 1) {
        g_BattleWaitSkipFlag = 0x30;
        g_BattleCommandCellFlags |= BATTLE_COMMAND_CELL_SKIPPED_FLAG;
        return;
    }
    if (pAction->flags & 0x2000) {
        pSlot->activeEffectFlags1 &= 0x8000;
    }
    if (pAction->flags & 0x1000) {
        pSlot->activeEffectFlags2 = 0;
        pSlot->conditionFlags &= ~0x20;
    }
    if (pAction->flags & 0x100) {
        if (g_BattleSlotBank14TextRows[slot * sizeof(BattleTableEntry)] == 2) {
            BattleSetSlotEntryFieldsTo2000(slot, 0);
        }
        pSlot->activeEffectFlags1 = 0;
        pSlot->activeEffectFlags2 = 0;
        pSlot->activeEffectFlags3 = 0;
        pSlot->activeEffectFlags4 = 0;
        pSlot->activeEffectFlags7 = 0;
        pSlot->hp = pSlot->maxHp * pAction->power / 10;
        g_BattleCurWorkBlock->unk5FB6 |= 1 << slot;
    }
    if (pAction->flags & 0x800) {
        pSlot->activeEffectFlags3 |= pAction->conditionFlags;
        BattleSetSlotConditionTimer(slot, 5, pAction->conditionFlags, BATTLE_CONDITION_TIMER_FIXED_COUNT);
        BattleSetCommandCodeForSlotKindFlag(5, pAction->conditionFlags);
    }
    if (pAction->flags & 0x400) {
        pSlot->activeEffectFlags4 |= pAction->conditionFlags;
        BattleSetSlotConditionTimer(slot, 7, pAction->conditionFlags, BATTLE_CONDITION_TIMER_FIXED_COUNT);
        BattleSetCommandCodeForSlotKindFlag(7, pAction->conditionFlags);
    }
    if (pAction->flags & 0x200) {
        pSlot->activeEffectFlags7 |= pAction->conditionFlags;
        if (pAction->conditionFlags & 0xF000) {
            if ((pSlot->accessoryEffectFlags7 & 0xF000) == 0) {
                pSlot->activeEffectFlags7 &= 0xFFF;
                pSlot->activeEffectFlags7 |= pAction->conditionFlags;
                BattleSetSlotConditionTimer(slot, 9, pAction->conditionFlags, BATTLE_CONDITION_TIMER_FIXED_COUNT);
                BattleSetCommandCodeForSlotKindFlag(9, pAction->conditionFlags);
            }
        }
        if (pAction->conditionFlags & 0xF00) {
            if ((pSlot->accessoryEffectFlags7 & 0xF00) == 0) {
                pSlot->activeEffectFlags7 &= 0xF0FF;
                pSlot->activeEffectFlags7 |= pAction->conditionFlags;
                BattleSetSlotConditionTimer(slot, 9, pAction->conditionFlags, BATTLE_CONDITION_TIMER_FIXED_COUNT);
                BattleSetCommandCodeForSlotKindFlag(9, pAction->conditionFlags);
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
            g_BattleCurWorkBlock->commandCode = 0x35;
            break;
        case 2:
            g_BattleCurWorkBlock->commandCode = 0x36;
            break;
        case 4:
            g_BattleCurWorkBlock->commandCode = 0x37;
            break;
        }
    }
    if (pAction->flags & 0x80) {
        if (pAction->conditionFlags & 0x2) {
            if (slot >= MAX_PARTY_MEMBERS) {
                g_BattleCurWorkBlock->commandCode = 0x33;
                return;
            }
            if (pAction->conditionCount == 0) {
                if (BattleTestActorSlotFlagsC002ByMode() != 0) {
                    pSlot->activeEffectFlags1 |= pAction->conditionFlags;
                    g_BattleCurWorkBlock->commandCode = 0x31;
                    pSlot->conditionFlags = 0xFFEF;
                } else {
                    g_BattleCurWorkBlock->commandCode = 0x32;
                }
            } else {
                pSlot->activeEffectFlags1 &= ~pAction->conditionFlags;
                pSlot->conditionFlags = g_BattleSavedSlotUnk7A[slot];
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
        BattleSetCommandCodeForSlotKindFlag(0, pAction->conditionFlags);
        break;
    case 12:
        if (pSlot->accessoryEffectFlags2 & pAction->conditionFlags) {
            break;
        }
        pSlot->activeEffectFlags2 |= pAction->conditionFlags;
        BattleSetSlotConditionTimer(slot, 2, pAction->conditionFlags, pAction->conditionCount);
        BattleSetCommandCodeForSlotKindFlag(2, pAction->conditionFlags);
        break;
    case 13:
        pState->penaltyPercent += pAction->conditionFlags;
        g_BattleCurWorkBlock->commandCode = 0x28;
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

u8 BattleTestActorSlotFlagsC002ByMode(void) {
    u8 i;
    u8 n;
    s32 ret = 0;
    s32 mode = g_BattleActorSlotFlagTestMode;

    switch (mode) {
    case 1:
        break;
    case 2:
        n = 0;
        for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
            if (g_BattleCurWorkBlock->slots[i].activeEffectFlags1 & 0xC002) {
                n++;
            }
        }
        if (n == 0) {
            ret = 1;
        }
        break;
    case 3:
        n = 0;
        for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
            if (g_BattleCurWorkBlock->slots[i].activeEffectFlags1 & 0xC002) {
                n++;
            }
        }
        if (n != 2) {
            ret = 1;
        }
        break;
    default:
        break;
    }
    return ret;
}
void BattleSetSlotConditionTimer(u8 slot, u8 kind, u16 flag, s32 count) {
    BattleTableEntry *pEntry;
    u8 *pTimer;
    u8 idx = BATTLE_CONDITION_TIMER_INDEX_NONE;
    u8 val = count;
    u16 bits;

    if (g_BattleWorkBlock[g_BattleTargetSlotIndex].accessoryEffectFlags4 & 0x2000) {
        val *= 2;
    }
    pEntry = &g_BattleWorkBlock[slot];
    if (kind == 0) {
        if (flag != 0x1000) {
            idx = (flag == 0x2000) ? 0 : BATTLE_CONDITION_TIMER_INDEX_NONE;
        } else {
            idx = 1;
        }
    }
    if (kind == 2) {
        switch (flag) {
        case 0x1000:
            idx = 2;
            break;
        case 0x800:
            idx = 3;
            break;
        }
    }
    if (kind == 5) {
        switch (flag) {
        case 0x8000:
            idx = 4;
            break;
        case 0x4000:
            idx = 5;
            break;
        }
    }
    if (kind == 7) {
        switch (flag) {
        case 0x8000:
            idx = 9;
            break;
        case 0x4000:
            idx = 0xA;
            break;
        case 0x1000:
            idx = 0xB;
            break;
        }
    }
    if (kind == 9) {
        switch (flag) {
        case 0x1000:
        case 0x2000:
        case 0x4000:
        case 0x8000:
            idx = 0xC;
            break;
        case 0x100:
        case 0x200:
        case 0x400:
        case 0x800:
            idx = 0xD;
            break;
        }
    }
    if (idx == BATTLE_CONDITION_TIMER_INDEX_NONE) {
        return;
    }
    switch (kind) {
    case 5:
    case 7:
    case 9:
        bits = g_BattleTargetSlotEntry->activeEffectFlags4 | g_BattleTargetSlotEntry->accessoryEffectFlags4;
        if (bits & 5) {
            val *= 2;
        }
        if (bits & 0xA) {
            val >>= 1;
        }
        break;
    }
    if (pEntry->accessoryEffectFlags5 & BATTLE_ACCESSORY_TIMER_DOUBLE_FLAG) {
        switch (kind) {
        case 5:
        case 7:
        case 9:
            val *= 2;
            break;
        }
    }
    pTimer = D_800CCE44[slot];
    pTimer[idx] = val;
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
    u8 *pCnt = (u8 *)(slot * sizeof(BattleTableEntry) + 0x15C + (u32)g_BattleWorkBlock);
    u32 ret;

    if (g_BattleSlotConditions[slot][0] & 0x80) {
        BattleDecrementConditionTimers((BattleTableEntry *)pState, pEntry, pCnt);
        return 0;
    }
    ret = 0;
    if (pEntry->activeEffectFlags1 & 0x1000) {
        pCnt[1] = pCnt[1] + 0xFF;
        if (pCnt[1] == 0) {
            ret |= 0x4000;
            pEntry->activeEffectFlags1 &= 0xEFFF;
        }
    }
    if (pEntry->activeEffectFlags2 & 0x1000) {
        pCnt[2] = pCnt[2] + 0xFF;
        if (pCnt[2] == 0) {
            ret |= 0x2000;
            pEntry->activeEffectFlags2 &= 0xEFFF;
        }
    }
    if (pEntry->activeEffectFlags2 & 0x800) {
        pCnt[3] = pCnt[3] + 0xFF;
        if (pCnt[3] == 0) {
            ret |= 0x1000;
            pEntry->activeEffectFlags2 &= 0xF7FF;
            pEntry->conditionFlags &= 0xFFDF;
        }
    }
    if ((pEntry->activeEffectFlags3 & 0x8000) && !(pEntry->accessoryEffectFlags3 & 0x8000)) {
        pCnt[4] = pCnt[4] + 0xFF;
        if (pCnt[4] == 0) {
            ret |= 0x800;
            pEntry->activeEffectFlags3 &= 0x7FFF;
        }
    }
    if ((pEntry->activeEffectFlags3 & 0x4000) && !(pEntry->accessoryEffectFlags3 & 0x4000)) {
        pCnt[5] = pCnt[5] + 0xFF;
        if (pCnt[5] == 0) {
            ret |= 0x400;
            pEntry->activeEffectFlags3 &= 0xBFFF;
        }
    }
    if ((pEntry->activeEffectFlags3 & 0x2000) && !(pEntry->accessoryEffectFlags3 & 0x2000)) {
        pCnt[6] = pCnt[6] + 0xFF;
        if (pCnt[6] == 0) {
            ret |= 0x200;
            pEntry->activeEffectFlags3 &= 0xDFFF;
        }
    }
    if ((pEntry->activeEffectFlags3 & 0x1000) && !(pEntry->accessoryEffectFlags3 & 0x1000)) {
        pCnt[7] = pCnt[7] + 0xFF;
        if (pCnt[7] == 0) {
            ret |= 0x100;
            pEntry->activeEffectFlags3 &= 0xEFFF;
        }
    }
    if ((pEntry->activeEffectFlags3 & 0x800) && !(pEntry->accessoryEffectFlags3 & 0x800)) {
        pCnt[8] = pCnt[8] + 0xFF;
        if (pCnt[8] == 0) {
            ret |= 0x80;
            pEntry->activeEffectFlags3 &= 0xF7FF;
        }
    }
    if ((pEntry->activeEffectFlags4 & 0x8000) && !(pEntry->accessoryEffectFlags4 & 0x8000)) {
        pCnt[9] = pCnt[9] + 0xFF;
        if (pCnt[9] == 0) {
            ret |= 0x40;
            pEntry->activeEffectFlags4 &= 0x7FFF;
        }
    }
    if ((pEntry->activeEffectFlags4 & 0x4000) && !(pEntry->accessoryEffectFlags4 & 0x4000)) {
        pCnt[0xA] = pCnt[0xA] + 0xFF;
        if (pCnt[0xA] == 0) {
            ret |= 0x20;
            pEntry->activeEffectFlags4 &= 0xBFFF;
        }
    }
    if ((pEntry->activeEffectFlags4 & 0x1000) && !(pEntry->accessoryEffectFlags4 & 0x1000)) {
        pCnt[0xB] = pCnt[0xB] + 0xFF;
        if (pCnt[0xB] == 0) {
            ret |= 0x10;
            pEntry->activeEffectFlags4 &= 0xEFFF;
        }
    }
    if (pEntry->activeEffectFlags7 & 0xF000) {
        if (!(pEntry->accessoryEffectFlags7 & 0xF000)) {
            pCnt[0xC] = pCnt[0xC] + 0xFF;
            if (pCnt[0xC] == 0) {
                ret |= 8;
                pEntry->activeEffectFlags7 &= 0xFFF;
            }
        }
    }
    if (pEntry->activeEffectFlags7 & 0xF00) {
        if (!(pEntry->accessoryEffectFlags7 & 0xF00)) {
            pCnt[0xD] = pCnt[0xD] + 0xFF;
            if (pCnt[0xD] == 0) {
                ret |= 4;
                pEntry->activeEffectFlags7 &= 0xF0FF;
            }
        }
    }
    return ret;
}
void BattleDecrementConditionTimers(BattleTableEntry *p, BattleTableEntry *pOther, u8 *pCnt) {
    if (p->activeEffectFlags1 & 0x200) {
        pCnt[1] = pCnt[1] + 0xFF;
        if (pCnt[1] == 0) {
            p->activeEffectFlags1 &= 0xFDFF;
        }
    }
    if (p->activeEffectFlags1 & 0x100) {
        pCnt[2] = pCnt[2] + 0xFF;
        if (pCnt[2] == 0) {
            p->activeEffectFlags1 &= 0xFEFF;
        }
    }
    if (p->activeEffectFlags1 & 0x80) {
        pCnt[3] = pCnt[3] + 0xFF;
        if (pCnt[3] == 0) {
            p->activeEffectFlags1 &= 0xFF7F;
        }
    }
    if (p->activeEffectFlags1 & 0x20) {
        pCnt[4] = pCnt[4] + 0xFF;
        if (pCnt[4] == 0) {
            p->activeEffectFlags1 &= 0xFFDF;
            pOther->activeEffectFlags1 &= 0xEFFF;
        }
    }
    if (p->activeEffectFlags1 & 0x10) {
        pCnt[5] = pCnt[5] + 0xFF;
        if (pCnt[5] == 0) {
            p->activeEffectFlags1 &= 0xFFEF;
        }
    }
    if (p->activeEffectFlags1 & 0xF000) {
        pCnt[7] = pCnt[7] + 0xFF;
        if (pCnt[7] == 0) {
            p->activeEffectFlags1 &= 0x0FFF;
        }
    }
    if (p->activeEffectFlags1 & 0xF00) {
        pCnt[8] = pCnt[8] + 0xFF;
        if (pCnt[8] == 0) {
            p->activeEffectFlags1 &= 0xF0FF;
        }
    }
    if (p->activeEffectFlags2 & 0x1000) {
        pCnt[0xA] = pCnt[0xA] + 0xFF;
        if (pCnt[0xA] == 0) {
            p->activeEffectFlags2 &= 0xEFFF;
        }
    }
    if (p->activeEffectFlags2 & 0x40) {
        pCnt[0xB] = pCnt[0xB] + 0xFF;
        if (pCnt[0xB] == 0) {
            p->activeEffectFlags2 &= 0xFFBF;
        }
    }
    if (p->activeEffectFlags2 & 0x20) {
        pCnt[0xC] = pCnt[0xC] + 0xFF;
        if (pCnt[0xC] == 0) {
            p->activeEffectFlags2 &= 0xFFDF;
        }
    }
}
void BattleSaveScriptCommandOperandsFromActor(void) {
    u16 ab = g_BattleActingSlot->activeEffectFlags7 | g_BattleActingSlot->accessoryEffectFlags7;

    g_BattleCurWorkBlock->unk5FBC = g_BattleCurrentRow->unk20;
    g_BattleCurWorkBlock->unk5FBD = g_BattleCurrentRow->unk21;
    g_BattleCurWorkBlock->element = g_BattleCurrentRow->element;
    g_BattleCurWorkBlock->unk5FBF = g_BattleCurrentRow->unk23;
    g_BattleCurWorkBlock->unk5FC0 = g_BattleCurWorkBlock->rowIndex;

    ab >>= 12;
    if ((g_BattleCurWorkBlock->element & BATTLE_ELEMENT_MASK) == 0) {
        g_BattleCurWorkBlock->element |= ab;
    }
}
void BattleFilterSlotMaskByGroup(void) {
    if (g_BattleCurWorkBlock->activeSlotMask & BATTLE_PARTY_SLOT_MASK) {
        g_BattleCurWorkBlock->activeSlotMask = g_BattleCurWorkBlock->slotMask & BATTLE_PARTY_SLOT_MASK;
    }
    if (g_BattleCurWorkBlock->activeSlotMask & BATTLE_OTHER_SLOT_MASK) {
        g_BattleCurWorkBlock->activeSlotMask = g_BattleCurWorkBlock->slotMask & BATTLE_OTHER_SLOT_MASK;
    }
}
