#include "common.h"
#include "battle/actor.h"
#include "battle/state.h"

// One slot of the per-slot operator register block at g_BattleSlotRegs (stride 0x40):
// the same arguments in 32-, 16- and 8-bit form. g_BattleSlotRows, g_BattleSlotWordRegs and
// g_BattleSlotByteRegs are its +0x10, +0x20 and +0x30 arrays; the handlers below read the
// operand indexes from the slot's current instruction (BattleCommand) and apply
// the operation to that slot's registers.
typedef struct {
    /* 0x00 */ u8 unk00[0x10];
    /* 0x10 */ u32 dwordRegs[4];
    /* 0x20 */ u16 wordRegs[8];
    /* 0x30 */ u8 byteRegs[0x10];
} BattleOpRegs; // Size: 0x40

// The occupancy a slot must have for BattleStoreCharSlotFlagMask to set its bit; any other
// operand byte sets the bit for every slot.
#define BATTLE_SLOT_TEST_IN_USE 1
#define BATTLE_SLOT_TEST_NOT_IN_USE 2

// Capacity of the candidate buffer the pick handlers below fill with slot indexes: one byte
// per non-party actor slot, which is what the loops that start at MAX_PARTY_MEMBERS walk.
#define BATTLE_OTHER_SLOT_COUNT (BATTLE_ACTOR_SLOT_COUNT - MAX_PARTY_MEMBERS)

// The word array BattleWriteWorkBufferWord addresses inside the block
// g_BattlePrimPool points at (misc1.c writes word 0 of it).
#define BATTLE_WORK_BUFFER_OFFSET 0x394

// Per-slot "can be picked" flag the loops below gate on, one 8-byte record per battle slot.
typedef struct {
    /* 0x0 */ u8 inUse;
    /* 0x1 */ u8 unk1[7];
} BattleSlotFlag; // Size: 0x8

extern BattleOpRegs g_BattleSlotRegs[];
extern BattleSlotFlag g_BattleSlotFlags[];
extern u32 D_800D2C60[];
extern u8 g_BattleNonPartySlotStates[];
extern u8 g_BattlePendingCharIndex;
extern u8 *g_BattlePrimPool;
extern u8 *g_BattleSlotParamTable;
extern BattleTableEntry g_BattleSlotStatusRows[];
extern u8 BattleSlotFlagsC000Clear(u8 arg0);
extern u16 BattleStatusBitMask(u8 arg0);
extern u8 BattleFindFirstMaskedSlot(u16 arg0);
extern void BattleResetSlotDisplayValues(u8 *arg0);
extern u8 BattleSlotFlagsC002ClearRecordIdle(u8 arg0, u8 arg1);
extern s32 BattleSlotWordVarGetSet(u8 slot, u8 reg, u16 value, u8 get);
extern u8 GameRandomByteRange(s32 arg0, u8 arg1);
extern u16 BattleSlotBitMask(u8 arg0);

void BattlePickPartySlotByWordVarBits(BattleCommand **ppCmd, u8 slot) {
    u8 candidates[BATTLE_OTHER_SLOT_COUNT];
    s32 i = 0;
    s32 count = 0;

    g_BattleSlotRegs[slot].wordRegs[(*ppCmd)->operand2] = 0;
    for (; i < MAX_PARTY_MEMBERS; i++) {
        if (BattleSlotFlagsC002ClearRecordIdle(i, 0)) {
            if (g_BattleSlotRegs[slot].wordRegs[(*ppCmd)->operand3] & BattleSlotWordVarGetSet(i, (*ppCmd)->operand1, 0, 1)) {
                candidates[count++] = i;
            }
        }
    }
    if (count != 0) {
        g_BattleSlotRegs[slot].wordRegs[(*ppCmd)->operand2] = BattleSlotBitMask(candidates[GameRandomByteRange(0, count - 1)]);
    }
}

void BattlePickActorSlotByWordVarBits(BattleCommand **ppCmd, u8 slot) {
    u8 candidates[BATTLE_OTHER_SLOT_COUNT];
    s32 count = 0;
    s32 i;

    g_BattleSlotRegs[slot].wordRegs[(*ppCmd)->operand2] = 0;
    for (i = MAX_PARTY_MEMBERS; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
        if (BattleSlotFlagsC002ClearRecordIdle(i, 0)) {
            if (g_BattleSlotRegs[slot].wordRegs[(*ppCmd)->operand3] & BattleSlotWordVarGetSet(i, (*ppCmd)->operand1, 0, 1)) {
                candidates[count++] = i;
            }
        }
    }
    if (count != 0) {
        g_BattleSlotRegs[slot].wordRegs[(*ppCmd)->operand2] = BattleSlotBitMask(candidates[GameRandomByteRange(0, count - 1)]);
    }
}

void BattlePickPartySlotByWordVarBitsInGear(BattleCommand **ppCmd, u8 slot) {
    u8 candidates[BATTLE_OTHER_SLOT_COUNT];
    s32 i = 0;
    s32 count = 0;

    g_BattleSlotRegs[slot].wordRegs[(*ppCmd)->operand2] = 0;
    for (; i < MAX_PARTY_MEMBERS; i++) {
        if (BattleSlotFlagsC002ClearRecordIdle(i, 0) && g_BattleSlotFlags[i].inUse != 0) {
            if (g_BattleSlotRegs[slot].wordRegs[(*ppCmd)->operand3] & BattleSlotWordVarGetSet(i, (*ppCmd)->operand1, 0, 1)) {
                candidates[count++] = i;
            }
        }
    }
    if (count != 0) {
        g_BattleSlotRegs[slot].wordRegs[(*ppCmd)->operand2] = BattleSlotBitMask(candidates[GameRandomByteRange(0, count - 1)]);
    }
}

void BattlePickActorSlotByWordVarBitsInGear(BattleCommand **ppCmd, u8 slot) {
    u8 candidates[BATTLE_OTHER_SLOT_COUNT];
    s32 i = MAX_PARTY_MEMBERS;
    s32 count = 0;

    g_BattleSlotRegs[slot].wordRegs[(*ppCmd)->operand2] = 0;
    for (; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
        if (BattleSlotFlagsC002ClearRecordIdle(i, 0) && g_BattleSlotFlags[i].inUse != 0) {
            if (g_BattleSlotRegs[slot].wordRegs[(*ppCmd)->operand3] & BattleSlotWordVarGetSet(i, (*ppCmd)->operand1, 0, 1)) {
                candidates[count++] = i;
            }
        }
    }
    if (count != 0) {
        g_BattleSlotRegs[slot].wordRegs[(*ppCmd)->operand2] = BattleSlotBitMask(candidates[GameRandomByteRange(0, count - 1)]);
    }
}

void BattlePickPartySlotByWordVarBitsAnyEffect20(BattleCommand **ppCmd, u8 slot) {
    u8 candidates[BATTLE_OTHER_SLOT_COUNT];
    s32 i = 0;
    s32 count = 0;

    g_BattleSlotRegs[slot].wordRegs[(*ppCmd)->operand2] = 0;
    for (; i < MAX_PARTY_MEMBERS; i++) {
        if (BattleSlotFlagsC002ClearRecordIdle(i, 1)) {
            if (g_BattleSlotRegs[slot].wordRegs[(*ppCmd)->operand3] & BattleSlotWordVarGetSet(i, (*ppCmd)->operand1, 0, 1)) {
                candidates[count++] = i;
            }
        }
    }
    if (count != 0) {
        g_BattleSlotRegs[slot].wordRegs[(*ppCmd)->operand2] = BattleSlotBitMask(candidates[GameRandomByteRange(0, count - 1)]);
    }
}

void BattlePickPartySlotByWordVarBitsInGearAnyEffect20(BattleCommand **ppCmd, u8 slot) {
    u8 candidates[BATTLE_OTHER_SLOT_COUNT];
    s32 i = 0;
    s32 count = 0;

    g_BattleSlotRegs[slot].wordRegs[(*ppCmd)->operand2] = 0;
    for (; i < MAX_PARTY_MEMBERS; i++) {
        if (BattleSlotFlagsC002ClearRecordIdle(i, 1) && g_BattleSlotFlags[i].inUse != 0) {
            if (g_BattleSlotRegs[slot].wordRegs[(*ppCmd)->operand3] & BattleSlotWordVarGetSet(i, (*ppCmd)->operand1, 0, 1)) {
                candidates[count++] = i;
            }
        }
    }
    if (count != 0) {
        g_BattleSlotRegs[slot].wordRegs[(*ppCmd)->operand2] = BattleSlotBitMask(candidates[GameRandomByteRange(0, count - 1)]);
    }
}

void BattleSetActorSlotFlags(BattleCommand **ppCmd, s32 slot) {
    s32 actorSlot = (slot & 0xFF) + MAX_PARTY_MEMBERS;

    g_BattleSlotRecords[actorSlot].flags = (*ppCmd)->operand1;
    if ((*ppCmd)->operand1 & 0x80) {
        BattleMoveSlotToTargetArea((u8)(slot + MAX_PARTY_MEMBERS), (u8)(slot + MAX_PARTY_MEMBERS));
    } else {
        BattleLeaveSlotArea((u8)(slot + MAX_PARTY_MEMBERS));
    }
}
void BattleWordRegSetSlotBitMask(BattleCommand **ppCmd, u8 slot) {
    g_BattleSlotRegs[slot].wordRegs[(*ppCmd)->operand1] = BattleSlotBitMask(slot + MAX_PARTY_MEMBERS);
}

void BattleStoreCharSlotFlagMask(BattleCommand **ppCmd, u8 slot) {
    u16 mask = 0;
    s32 i;

    for (i = MAX_PARTY_MEMBERS - 1; i >= 0; i--) {
        if (BattleSlotFlagsC000Clear(i)) {
            switch ((*ppCmd)->operand2) {
            case BATTLE_SLOT_TEST_IN_USE:
                if (g_BattleSlotFlags[i].inUse != 0) {
                    mask |= 1;
                }
                break;
            case BATTLE_SLOT_TEST_NOT_IN_USE:
                if (g_BattleSlotFlags[i].inUse == 0) {
                    mask |= 1;
                }
                break;
            default:
                mask |= 1;
                break;
            }
        }
        mask <<= 1;
    }
    g_BattleSlotRegs[slot].wordRegs[(*ppCmd)->operand1] = mask >> 1;
}

void BattleStoreActorSlotFlagMask(BattleCommand **ppCmd, u8 slot) {
    u16 mask = 0;
    s32 i;

    for (i = BATTLE_ACTOR_SLOT_COUNT - 1; i >= MAX_PARTY_MEMBERS; i--) {
        if (BattleSlotFlagsC000Clear(i)) {
            switch ((*ppCmd)->operand2) {
            case BATTLE_SLOT_TEST_IN_USE:
                if (g_BattleSlotFlags[i].inUse != 0) {
                    mask |= 1;
                }
                break;
            case BATTLE_SLOT_TEST_NOT_IN_USE:
                if (g_BattleSlotFlags[i].inUse == 0) {
                    mask |= 1;
                }
                break;
            default:
                mask |= 1;
                break;
            }
        }
        mask <<= 1;
    }
    g_BattleSlotRegs[slot].wordRegs[(*ppCmd)->operand1] = mask << 2;
}

void BattleStoreCharSlotMatchedTagMask(BattleCommand **ppCmd, u8 slot) {
    u16 mask = 0;
    s32 i;

    for (i = MAX_PARTY_MEMBERS - 1; i >= 0; i--) {
        if (BattleSlotFlagsC000Clear(i)) {
            if (g_BattleSlotRecords[BattleFindFirstMaskedSlot(g_BattleSlotRegs[slot].wordRegs[(*ppCmd)->operand2])].tag
                == g_BattleSlotRecords[i].tag) {
                mask |= 1;
            }
        }
        mask <<= 1;
    }
    g_BattleSlotRegs[slot].wordRegs[(*ppCmd)->operand1] = mask >> 1;
}

void BattleStoreActorSlotMatchedTagMask(BattleCommand **ppCmd, u8 slot) {
    u16 mask = 0;
    s32 i;

    for (i = BATTLE_ACTOR_SLOT_COUNT - 1; i >= MAX_PARTY_MEMBERS; i--) {
        if (BattleSlotFlagsC000Clear(i)) {
            if (g_BattleSlotRecords[BattleFindFirstMaskedSlot(g_BattleSlotRegs[slot].wordRegs[(*ppCmd)->operand2])].tag
                == g_BattleSlotRecords[i].tag) {
                mask |= 1;
            }
        }
        mask <<= 1;
    }
    g_BattleSlotRegs[slot].wordRegs[(*ppCmd)->operand1] = mask << 2;
}

void BattleClearSlotAmountSetState4(u8 slot) {
    D_800D2C60[slot] = 0;
    g_BattleNonPartySlotStates[slot] = 4;
}
void BattleDwordRegAdd(BattleCommand **ppCmd, u8 slot) {
    BattleCommand *pCmd = *ppCmd;

    g_BattleSlotRegs[slot].dwordRegs[pCmd->operand3] =
        g_BattleSlotRegs[slot].dwordRegs[pCmd->operand1] + g_BattleSlotRegs[slot].dwordRegs[pCmd->operand2];
}
void BattleDwordRegSub(BattleCommand **ppCmd, u8 slot) {
    BattleCommand *pCmd = *ppCmd;

    g_BattleSlotRegs[slot].dwordRegs[pCmd->operand3] =
        g_BattleSlotRegs[slot].dwordRegs[pCmd->operand1] - g_BattleSlotRegs[slot].dwordRegs[pCmd->operand2];
}
void BattleDwordRegMulImm(BattleCommand **ppCmd, u8 slot) {
    BattleCommand *pCmd = *ppCmd;

    g_BattleSlotRegs[slot].dwordRegs[pCmd->operand1] *= pCmd->operand2;
}
void BattleDwordRegDivImm(BattleCommand **ppCmd, u8 slot) {
    BattleCommand *pCmd = *ppCmd;

    g_BattleSlotRegs[slot].dwordRegs[pCmd->operand1] /= pCmd->operand2;
}
void BattleWriteWorkBufferWord(BattleCommand **ppCmd) {
    BattleCommand *pCmd = *ppCmd;

    ((u16 *)(g_BattlePrimPool + BATTLE_WORK_BUFFER_OFFSET))[pCmd->operand1] = pCmd->operand2;
}
void BattleSetPartyConditionBit(BattleCommand **ppCmd) {
    u8 set = (*ppCmd)->operand2 != 0;
    s32 i;

    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (set) {
            g_BattleSlotStatusRows[i].flags |= BattleStatusBitMask((*ppCmd)->operand1 + 7);
        } else {
            g_BattleSlotStatusRows[i].flags &= ~BattleStatusBitMask((*ppCmd)->operand1 + 7);
        }
    }
}
void BattleAreaPairValueStoreImm(BattleCommand **ppCmd) {
    BattleCommand *pCmd = *ppCmd;
    s32 offset = pCmd->operand2 * 8 + pCmd->operand1 * 0x40;

    g_BattleSlotParamTable[(u32)(offset + 0x140)] = pCmd->operand3;
}
void BattleSetPendingCharIndex(BattleCommand **ppCmd, u8 slot) {
    g_BattlePendingCharIndex = BattleFindFirstMaskedSlot(g_BattleSlotRegs[slot].wordRegs[(*ppCmd)->operand1]) + 1;
}
void BattleResetDisplayValues(void) {
    u8 slotBytes[0x10];

    BattleResetSlotDisplayValues(slotBytes);
}
s32 BattleByteRegEqImm(BattleCommand **ppCmd, u8 slot) {
    return g_BattleSlotRegs[slot].byteRegs[(*ppCmd)->operand1] == (*ppCmd)->operand2;
}
s32 BattleWordRegEqImm(BattleCommand **ppCmd, u8 slot) {
    BattleCommand *pCmd = *ppCmd;
    s32 value = pCmd->operand2 | (pCmd->operand3 << 8);

    return g_BattleSlotRegs[slot].wordRegs[pCmd->operand1] == value;
}
s32 BattleByteRegLeImm(BattleCommand **ppCmd, u8 slot) {
    return g_BattleSlotRegs[slot].byteRegs[(*ppCmd)->operand1] <= (*ppCmd)->operand2;
}
