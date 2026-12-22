#include "common.h"
#include "battle/actor.h"
#include "main/game.h"
#include "battle/state.h"
#include "battle/menu.h"
#include "battle/script.h"

// The two slot-argument values BattleDwordRegSetFromGearHpOrGold can load a dword
// register from, selected by the instruction's operand2: the slot state's hp, or
// the party's gold.
#define BATTLE_SLOT_ARG_SOURCE_HP 1
#define BATTLE_SLOT_ARG_SOURCE_GOLD 2

// One slot of the per-slot operator register block at g_BattleSlotRegs (stride 0x40):
// the same arguments in 32-, 16- and 8-bit form. g_BattleSlotRows, g_BattleSlotWordRegs,
// g_BattleSlotByteRegs and D_800D343F are its +0x10, +0x20, +0x30 and +0x3F, and the two
// cursors at +0x00/+0x08 are those include/battle/actor.h's BattleSlotRegs names.
typedef struct {
    /* 0x00 */ u8 *pScriptCursor;
    /* 0x04 */ u8 unk04[0x4];
    /* 0x08 */ u8 *pScanCursor;
    /* 0x0C */ u8 unk0C[0x4];
    /* 0x10 */ u32 dwordRegs[4];
    /* 0x20 */ u16 wordRegs[8];
    /* 0x30 */ u8 byteRegs[0x10];
} BattleOpRegs; // Size: 0x40

extern BattleOpRegs g_BattleSlotRegs[];
extern u16 g_BattleWordTable[];


// One 8-byte row of the 0x100-byte battle command argument grid at
// g_BattleCommandArgs, which battle/main/misc4 names BattleCommandArg and walks
// actor by actor. A row's field is chosen by the instruction's operand1, so
// BattleStoreCommandBytes reaches it as a byte of the row.
typedef struct {
    /* 0x0 */ u8 opcode;
    /* 0x1 */ u8 index;
    /* 0x2 */ u8 actionParam;
    /* 0x3 */ u8 messageStringId;
    /* 0x4 */ u8 value;
    /* 0x5 */ u8 valueHigh;
    /* 0x6 */ u16 slotMask;
} BattleCommandArg; // Size: 0x8

extern BattleCommandArg g_BattleCommandArgs[];

u8 GameRandomByteRange(int, u8);

void BattleByteRegSetFromMatchedSlot(BattleCommand **ppCommand, u8 slot) {
    u16 *pWordRegs = g_BattleSlotRegs[slot].wordRegs;
    u8 matchedSlot = BattleFindFirstMaskedSlot(pWordRegs[(*ppCommand)->operand3]);
    u8 varValue = BattleSlotByteVarGetSet(matchedSlot, (*ppCommand)->operand2, 0, 1);
    u8 *pByteRegs = g_BattleSlotRegs[slot].byteRegs;

    pByteRegs[(*ppCommand)->operand1] = varValue;
}
s32 BattleByteRegCopyToMatchedSlot(BattleCommand **ppCommand, u8 slot, u8 row) {
    u8 nextRow = row;
    u8 matchedSlot = BattleFindFirstMaskedSlot(g_BattleSlotRegs[slot].wordRegs[(*ppCommand)->operand3]);

    if (matchedSlot < MAX_PARTY_MEMBERS) {
        g_BattleCommandArgs[0].opcode = 0x20;
        nextRow = row + 1;
    } else {
        BattleSlotByteVarGetSet(matchedSlot, (*ppCommand)->operand2, g_BattleSlotRegs[slot].byteRegs[(*ppCommand)->operand1], 0);
    }
    return nextRow;
}
void BattleWordRegCopyFromMatchedSlot(BattleCommand **ppCommand, u8 slot) {
    u16 *pWordRegs = g_BattleSlotRegs[slot].wordRegs;
    u8 matchedSlot = BattleFindFirstMaskedSlot(pWordRegs[(*ppCommand)->operand3]);

    pWordRegs[(*ppCommand)->operand1] = BattleSlotWordVarGetSet(matchedSlot, (*ppCommand)->operand2, 0, 1);
}
s32 BattleWordRegCopyToMatchedSlot(BattleCommand **ppCommand, u8 slot, u8 row) {
    u16 *pWordRegs = g_BattleSlotRegs[slot].wordRegs;
    u8 nextRow = row;
    u8 matchedSlot = BattleFindFirstMaskedSlot(pWordRegs[(*ppCommand)->operand3]);

    if (matchedSlot < MAX_PARTY_MEMBERS) {
        g_BattleCommandArgs[0].opcode = 0x20;
        nextRow = row + 1;
    } else {
        BattleSlotWordVarGetSet(matchedSlot, (*ppCommand)->operand2, pWordRegs[(*ppCommand)->operand1], 0);
    }
    return nextRow;
}
void BattleDwordRegSetFromGearHpOrGold(BattleCommand **ppCommand, u8 slot) {
    switch ((*ppCommand)->operand2) {
    case BATTLE_SLOT_ARG_SOURCE_HP: {
        u8 matchedSlot = BattleFindFirstMaskedSlot(g_BattleSlotRegs[slot].wordRegs[(*ppCommand)->operand3]);

        g_BattleSlotRegs[slot].dwordRegs[(*ppCommand)->operand1] = g_BattleWorkBlock.slots[matchedSlot].state.hp;
        break;
    }
    case BATTLE_SLOT_ARG_SOURCE_GOLD:
        g_BattleSlotRegs[slot].dwordRegs[(*ppCommand)->operand1] = g_GameState.gold;
        break;
    }
}
s32 BattleSlotStoreGearHpFromDwordReg(BattleCommand **ppCommand, u8 slot, u8 row) {
    u8 nextRow = row;
    u8 matchedSlot = BattleFindFirstMaskedSlot(g_BattleSlotRegs[slot].wordRegs[(*ppCommand)->operand3]);

    if (matchedSlot < MAX_PARTY_MEMBERS) {
        g_BattleCommandArgs[0].opcode = 0x20;
        nextRow = row + 1;
    } else if ((*ppCommand)->operand2 == 0) {
        g_BattleWorkBlock.slots[matchedSlot].state.maxHp = g_BattleSlotRegs[slot].dwordRegs[(*ppCommand)->operand1];
    } else {
        g_BattleWorkBlock.slots[matchedSlot].state.hp = g_BattleSlotRegs[slot].dwordRegs[(*ppCommand)->operand1];
    }
    return nextRow;
}
void BattleWordTableLoadReg(BattleCommand **ppCommand, u8 slot) {
    BattleCommand *pCmd = *ppCommand;

    g_BattleSlotRegs[slot].wordRegs[pCmd->operand1] = g_BattleWordTable[pCmd->operand2];
}
void BattleWordTableStoreReg(BattleCommand **ppCommand, u8 slot) {
    u16 *pWordRegs = g_BattleSlotRegs[slot].wordRegs;
    BattleCommand *pCmd = *ppCommand;

    g_BattleWordTable[pCmd->operand2] = pWordRegs[pCmd->operand1];
}
void BattleByteRegSetReg(BattleCommand **ppCommand, u8 slot) {
    u8 *pByteRegs = g_BattleSlotRegs[slot].byteRegs;
    BattleCommand *pCmd = *ppCommand;

    pByteRegs[pCmd->operand2] = pByteRegs[pCmd->operand1];
}
void BattleWordRegSetReg(BattleCommand **ppCommand, u8 slot) {
    BattleCommand *pCmd = *ppCommand;

    g_BattleSlotRegs[slot].wordRegs[pCmd->operand2] = g_BattleSlotRegs[slot].wordRegs[pCmd->operand1];
}
void BattleDwordRegSetReg(BattleCommand **ppCommand, u8 slot) {
    BattleCommand *pCmd = *ppCommand;

    g_BattleSlotRegs[slot].dwordRegs[pCmd->operand2] = g_BattleSlotRegs[slot].dwordRegs[pCmd->operand1];
}
void BattleWordRegSetFromByteReg(BattleCommand **ppCommand, u8 slot) {
    BattleCommand *pCmd = *ppCommand;

    g_BattleSlotRegs[slot].wordRegs[pCmd->operand2] = g_BattleSlotRegs[slot].byteRegs[pCmd->operand1];
}
void BattleDwordRegSetFromWordReg(BattleCommand **ppCommand, u8 slot) {
    BattleCommand *pCmd = *ppCommand;

    g_BattleSlotRegs[slot].dwordRegs[pCmd->operand2] = g_BattleSlotRegs[slot].wordRegs[pCmd->operand1];
}
void BattleClearByteRegs(u8 slot) {
    s32 i;

    for (i = 15; i >= 0; i--) {
        g_BattleSlotRegs[slot].byteRegs[i] = 0;
    }
}
void BattleClearWordRegs(u8 slot) {
    s32 i;

    for (i = 7; i >= 0; i--) {
        g_BattleSlotRegs[slot].wordRegs[i] = 0;
    }
}
void BattleSlotStoreWord0(BattleCommand **ppCommand, u8 slot) {
    s32 actorSlot = slot + MAX_PARTY_MEMBERS;
    s32 hi = (*ppCommand)->operand2 << 8;

    g_BattleWorkBlock.slots[actorSlot].state.unkA8 = (*ppCommand)->operand1 | hi;
}
void BattleSlotStoreWord7A(BattleCommand **ppCommand, u8 slot) {
    u32 value = (*ppCommand)->operand1 | ((*ppCommand)->operand2 << 8);
    s32 actorSlot = slot + MAX_PARTY_MEMBERS;

    g_BattleWorkBlock.slots[actorSlot].state.unkB2 = value;
}
void BattleSlotStoreWordHighBytes(BattleCommand **ppCommand, u8 slot) {
    s32 actorSlot = slot + MAX_PARTY_MEMBERS;

    g_BattleWorkBlock.slots[actorSlot].state.unkAC[2][1] = (*ppCommand)->operand1;
    g_BattleWorkBlock.slots[actorSlot].state.unkAC[1][1] = (*ppCommand)->operand2;
    g_BattleWorkBlock.slots[actorSlot].state.unkAC[0][1] = (*ppCommand)->operand3;
}
void BattleSlotStoreWordLowBytes(BattleCommand **ppCommand, u8 slot) {
    s32 actorSlot = slot + MAX_PARTY_MEMBERS;

    g_BattleWorkBlock.slots[actorSlot].state.unkAC[2][0] = (*ppCommand)->operand1;
    g_BattleWorkBlock.slots[actorSlot].state.unkAC[1][0] = (*ppCommand)->operand2;
    g_BattleWorkBlock.slots[actorSlot].state.unkAC[0][0] = (*ppCommand)->operand3;
}
void BattleStoreCommandBytes(BattleCommand **ppCommand, u8 *pArgs, u8 row) {
    (pArgs + (row * sizeof(BattleCommandArg) + (*ppCommand)->operand1))[0] = (*ppCommand)->operand2;
    (pArgs + (row * sizeof(BattleCommandArg) + (*ppCommand)->operand1))[1] = (*ppCommand)->operand3;
}
void BattleByteRegSetRandom(BattleCommand **ppCommand, u8 slot) {
    u8 value = GameRandomByteRange(0, (*ppCommand)->operand2);
    u8 *pByteRegs = g_BattleSlotRegs[slot].byteRegs;

    pByteRegs[(*ppCommand)->operand1] = value;
}
void BattleWordRegSetRandomRange(BattleCommand **ppCommand, u8 slot) {
    u16 value = BattleRandomRange(0, (*ppCommand)->operand2 | ((*ppCommand)->operand3 << 8));
    u16 *pWordRegs = g_BattleSlotRegs[slot].wordRegs;

    pWordRegs[(*ppCommand)->operand1] = value;
}
void BattlePickPartySlotOnFoot(BattleCommand **ppCommand, u8 actorIndex) {
    u8 tried[MAX_PARTY_MEMBERS];

    tried[0] = tried[1] = tried[2] = 0;
    g_BattleSlotRegs[actorIndex].wordRegs[(*ppCommand)->operand1] = 0;
    while ((tried[0] & tried[1] & tried[2]) == 0) {
        u8 partySlot = GameRandomByteRange(0, MAX_PARTY_MEMBERS - 1);

        if (tried[partySlot] == 0) {
            if (BattleSlotFlagsC002ClearRecordIdle(partySlot, (*ppCommand)->operand2) != 0 && g_BattleSlotMenuStatus[partySlot].inGear == 0) {
                g_BattleSlotRegs[actorIndex].wordRegs[(*ppCommand)->operand1] = BattleSlotBitMask(partySlot);
                break;
            }
            tried[partySlot] = 1;
        }
    }
}
void BattlePickPartySlotOnFootInSameArea(BattleCommand **ppCommand, u8 actorIndex) {
    u8 tried[MAX_PARTY_MEMBERS];

    tried[0] = tried[1] = tried[2] = 0;
    g_BattleSlotRegs[actorIndex].wordRegs[(*ppCommand)->operand1] = 0;
    while ((tried[0] & tried[1] & tried[2]) == 0) {
        u8 partySlot = GameRandomByteRange(0, MAX_PARTY_MEMBERS - 1);

        if (tried[partySlot] == 0) {
            if (BattleSlotFlagsC002ClearRecordIdle(partySlot, (*ppCommand)->operand2) != 0
                && g_BattleStateWork.slots[actorIndex + MAX_PARTY_MEMBERS].area == g_BattleStateWork.slots[partySlot].area
                && g_BattleSlotMenuStatus[partySlot].inGear == 0) {
                g_BattleSlotRegs[actorIndex].wordRegs[(*ppCommand)->operand1] = BattleSlotBitMask(partySlot);
                break;
            }
            tried[partySlot] = 1;
        }
    }
}
void BattlePickActorSlotOnFootInSameArea(BattleCommand **ppCommand, u8 actorIndex) {
    u8 candidates[BATTLE_ACTOR_SLOT_COUNT - MAX_PARTY_MEMBERS];
    s32 i = MAX_PARTY_MEMBERS;
    s32 count = 0;

    g_BattleSlotRegs[actorIndex].wordRegs[(*ppCommand)->operand1] = 0;
    for (; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
        if (BattleSlotFlagsC002ClearRecordIdle(i, (*ppCommand)->operand2) != 0
            && g_BattleStateWork.slots[actorIndex + MAX_PARTY_MEMBERS].area == g_BattleStateWork.slots[i].area
            && g_BattleSlotMenuStatus[i].inGear == 0) {
            candidates[count++] = i;
        }
    }
    if (count != 0) {
        g_BattleSlotRegs[actorIndex].wordRegs[(*ppCommand)->operand1] = BattleSlotBitMask(candidates[GameRandomByteRange(0, count - 1)]);
    }
}
