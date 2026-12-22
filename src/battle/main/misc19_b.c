#include "common.h"
#include "battle/actor.h"
#include "main/game.h"

// The evade and hit percents BattleResetActorStats puts a slot's stats back to.
#define BATTLE_STAT_EVADE_RESET 20
#define BATTLE_STAT_HIT_RESET 15

// The commandMask of a character who has every one of the 13 learnable command rows.
#define BATTLE_COMMAND_MASK_ALL 0xFFF8

extern BattleWorkBlock* g_BattleCurWorkBlock;
extern BattleTableEntry g_BattleWorkBlock[];
extern u8 g_BattleSlotConditions[][0x170];
extern BattleTableEntry* g_BattleActingSlot;

extern int rand(void);
extern void BattleSetActorScaledHp(u8 arg0, BattleTableEntry* pArg);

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
    p = (BattleTableEntry*)(arg0 * sizeof(BattleTableEntry) + (u32)g_BattleCurWorkBlock);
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
    BattleTableEntry* p = (BattleTableEntry*)(arg0 * sizeof(BattleTableEntry) + (u32)g_BattleCurWorkBlock);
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

// PARKED 97.74% (536 bytes = retail's size, 134 insns, 96 differing lines, every one a
// register name). Residual = three allocator placements, each already closed either by
// arithmetic on retail's own stream or by a measured probe:
// (1) the loop's caller-saved rotation - retail count=$a0, temp i*0x170=$a1, p=$a2;
// ours temp=$a0, p=$a1, count=$a2. CORRECTS the older note here: p (pseudo 77, 20 refs
// over 34 insns = 2.353) and the temp (84, 6/6 = 2.0) are NOT block-local - both sit in
// the 14-entry global allocno list, ranked above count (73, 19 refs over 63 insns =
// 1.206) and below max (87, 16/20 = 3.2) and cur (88, 16/18 = 3.556), and -dg's order
// `88 87 77 84 73 74 136 86 72 135 137` is strictly monotone in
// floor_log2(refs)*refs/live, so this is the global quotient, not local-alloc's scan
// start. Retail's count in $a0 needs a quotient over cur's 3.556, i.e. a live range
// under 21 insns at 19 refs on a counter retail's own loop carries over 63: 2.95x, park
// (a-a-near-miss-allocno-quotient's 2x rule).
// (2) the tail's callee-saved mirror - retail limit=$s0 / drop=$s1 / arg0=$s2; ours
// arg0=$s0 / drop=$s1 / limit=$s2. Same dump: flags 0.5 -> $v1, arg0 (72, 6 refs over 97)
// 0.124 -> $s0, drop (135, 3/25) 0.12 -> $s1, limit (137, 3/34) 0.088 -> $s2, monotone;
// retail needs limit handed out before arg0, i.e. limit's live range under 24 insns,
// while retail's own `li s0,0xa` .. `slt v0,v0,s0` spans the rand call (37 insns).
// (3) the three mfhi/mflo read-backs - retail reads them in place (mflo v1), 2.7.2
// writes a reload scratch (mflo t1). PROVEN on this body by -da -dl: the copies print as
// `(insn 333 ... (set (reg:SI 9 t1) (reg:SI 65 lo)) -1 (nil))` and `(insn 336 ...
// (reg:SI 64 hi)) -1 (nil))`, numbered past the function's own stream (it ends at 300)
// with no generating insn, so they are reload's, not allocnos; lever
// f-a-27x-mflo-destination-is-a-reload-scratch-not-an-allocno.
// Measured dead over rounds 426/556/565/576, do not repeat: i declared before count;
// max/cur hoisted to function scope; max/cur assignment order (cur first); u8 drop;
// base-first &g_BattleCurWorkBlock->slots[i] (97.70 - it also loses retail's
// addu a2,a1,v1 operand order) against the index-first cast kept below (97.74); the two
// flag reads as g_BattleWorkBlock[i].state.flags (97.55 - loses retail's
// lui $at / addu $at form) against the g_BattleSlotConditions[i][0] extern the sibling
// units misc18/misc19_r1 use (kept); an empty do-while barrier at the top of the
// function re-ranks block-locals only and cannot reach a loop-carried counter.
// The second *arg0 read needs the volatile-lvalue cast or gcc CSEs it away and the body
// comes out 4 bytes short of retail. Preset: this body scores 2.7.2 97.74 / 2.6.0 97.96
// / 2.7.2-cdk 94.63, and the unit screen under 2.6.0 is MIXED (BattleResetSlotEffectWords
// 99.64, BattleDecrementGearPartUse 99.79, BattleInitItemInventoryAndConditionMasks
// 99.38, BattleSetCommandCodeForSlotKindFlag 99.96, only BattleResetActorStats and
// BattleSetActorScaledHp stay 100.00), so the preset switch that would fix (3) is not
// available for this file. Re-measured unchanged in rounds 576/614/641/662: 97.74% / 536
// bytes / 134 insns, and -O3 measures the same 97.74 while -G0 does not compile. The
// two older half-verdicts this note used are replaced by the -da/-dl dump above: the
// rotation is the global allocno quotient (a-a-near-miss-allocno-quotient /
// a-lreg-dump-gives-the-), not a-whole-caller-saved-rotation-in-a-counting-loop, and
// the mflo destinations are reload scratch under 2.7.2. permute.sh cannot
// help this body: its randomizer rejects it before the first candidate ("conversion to
// non-scalar type requested" from the randomized base), while the parked base.c compiles
// clean under the unit's own cc1. Round 695: that is the permuter's own cpp, not the casts -
// its preprocessed temp is 2489 lines where plain `cpp` on the same base.c gives 2241, so the
// base never reaches cc1. Also measured in round 695: an explicit `u32 offset = i * sizeof(...)`
// local in the loop is byte-identical (97.74 / 536 / 134), and 2.7.2-cdk with -G0 compiles this
// body and scores 91.12. Round 741 re-measured un-parked at 97.74 / 536 / 134 (96 differing
// lines) and added two more byte-identical dead ends on the two axes the note's arithmetic
// leaves open: the tail's three locals declared limit-first (the hand-out is quotient-monotone,
// so the pseudo number does not matter), and `u32 offset` hoisted OUT of the loop and assigned
// at its head (gcc forwards the single def, so the allocno is unchanged).
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc19_b", func_8009B46C);
#else
void func_8009B46C(u16* arg0) {
    u8 count = 0;
    u8 i;

    for (i = 0; i < 3; i++) {
        BattleTableEntry* p = (BattleTableEntry*)(i * sizeof(BattleTableEntry) + (u32)g_BattleCurWorkBlock);
        BattleSlotState* pState = &p->state;
        u32 max;
        u32 cur;

        if (p->characterId == 0) {
            if (g_BattleSlotConditions[i][0] & BATTLE_SLOT_GEAR_STATUS_FLAG) {
                max = p->state.maxHp;
                cur = p->state.hp;
            } else {
                max = p->maxHp;
                cur = p->hp;
            }
            if (cur < (max >> 1)) {
                count++;
            }
            if (cur < (max >> 2)) {
                count++;
            }
        }
        if (p->characterId == 3) {
            if (g_BattleSlotConditions[i][0] & BATTLE_SLOT_GEAR_STATUS_FLAG) {
                max = pState->maxHp;
                cur = pState->hp;
            } else {
                max = p->maxHp;
                cur = p->hp;
            }
            if (cur < (max >> 1)) {
                count++;
            }
            if (cur < (max >> 2)) {
                count++;
            }
        }
    }
    {
        s32 drop;
        u16 flags;
        s32 limit = 0xA;

        if (count != 0) {
            *arg0 = *(volatile u16*)arg0 + count * (*arg0 >> 1);
        }
        flags = g_BattleActingSlot->accessoryEffectFlags5;
        drop = (flags & 0x400) ? 4 : 3;
        if (flags & 0x200) {
            limit = 0x3C;
        }
        if (rand() % 100 < limit) {
            *arg0 = (drop * *arg0) >> 1;
        }
    }
}
#endif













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

