#include "common.h"
#include "battle/actor.h"
#include "main/game.h"
#include "battle/state.h"

// The two slot-argument values BattleDwordRegSetFromSlotArgs can load a dword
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

// One of the 8-byte per-slot "can be picked" records at g_BattleSlotFlags; only
// its first byte is read here.
typedef struct {
    /* 0x0 */ u8 inUse;
    /* 0x1 */ u8 unk1[0x7];
} BattleSlotFlag; // Size: 0x8

extern BattleSlotFlag g_BattleSlotFlags[];

// One slot of the per-slot operator argument block at g_BattleSlotFileCount (stride
// 0x170): g_BattleWorkBlock + 0x100, i.e. the BattleTableEntry rows seen from
// BattleSlotState +0x5C. +0x04 and +0x08 are the state's scaled hp and maxHp,
// which BattleDwordRegSetFromSlotArgs reads and BattleSlotArgsStoreDwordFromReg
// writes. The writers below put one argument word into it as a dword, as a
// word, and as its two bytes, hence the byte-by-byte fields.
typedef struct {
    /* 0x00 */ u8 unk00[0x4];
    /* 0x04 */ u32 hp; // BattleSlotState.hp: BattleDwordRegSetFromSlotArgs copies it into a dword register
    /* 0x08 */ u32 maxHp; // BattleSlotState.maxHp: BattleSlotArgsStoreDwordFromReg stores into it when operand2 is 0
    /* 0x0C */ u8 unk0C[0x40];
    /* 0x4C */ u32 unk4C;
    /* 0x50 */ u8 unk50;
    /* 0x51 */ u8 unk51;
    /* 0x52 */ u8 unk52;
    /* 0x53 */ u8 unk53;
    /* 0x54 */ u8 unk54;
    /* 0x55 */ u8 unk55;
    /* 0x56 */ u16 unk56;
    /* 0x58 */ u8 unk58[0x118];
} BattleSlotArgs; // Size: 0x170

extern BattleSlotArgs g_BattleSlotFileCount[];

// One 8-byte row of the 0x100-byte battle command argument grid at
// g_BattleCommandArgs, which battle/main/misc4 names BattleCommandArg and walks
// actor by actor. A row's field is chosen by the instruction's operand1, so
// BattleStoreCommandBytes reaches it as a byte of the row.
typedef struct {
    /* 0x0 */ u8 opcode;
    /* 0x1 */ u8 unk1;
    /* 0x2 */ u8 unk2;
    /* 0x3 */ u8 unk3;
    /* 0x4 */ u8 unk4;
    /* 0x5 */ u8 unk5;
    /* 0x6 */ u16 slotMask;
} BattleCommandArg; // Size: 0x8

extern BattleCommandArg g_BattleCommandArgs[];

u8 GameRandomByteRange(int, u8);
extern u16 BattleRandomRange(u16 arg0, u16 arg1);
u8 BattleSlotFlagsC002ClearRecordIdle(u8, u8);
u16 BattleSlotBitMask(u8);
extern u8 BattleFindFirstFlagTableMatch(u16 arg0);
extern s32 BattleSlotByteVarGetSet(u8 slot, u8 reg, u8 value, u8 get);
extern s32 BattleSlotWordVarGetSet(u8 slot, u8 reg, u16 value, u8 get);

void BattleByteRegSetMatched(BattleCommand **ppCommand, u8 slot) {
    u16 *pWordRegs = g_BattleSlotRegs[slot].wordRegs;
    u8 matchedSlot = BattleFindFirstFlagTableMatch(pWordRegs[(*ppCommand)->operand3]);
    u8 varValue = BattleSlotByteVarGetSet(matchedSlot, (*ppCommand)->operand2, 0, 1);
    u8 *pByteRegs = g_BattleSlotRegs[slot].byteRegs;

    pByteRegs[(*ppCommand)->operand1] = varValue;
}
s32 BattleByteRegCopyToMatchedSlot(BattleCommand **ppCommand, u8 slot, u8 row) {
    u8 nextRow = row;
    u8 matchedSlot = BattleFindFirstFlagTableMatch(g_BattleSlotRegs[slot].wordRegs[(*ppCommand)->operand3]);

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
    u8 matchedSlot = BattleFindFirstFlagTableMatch(pWordRegs[(*ppCommand)->operand3]);

    pWordRegs[(*ppCommand)->operand1] = BattleSlotWordVarGetSet(matchedSlot, (*ppCommand)->operand2, 0, 1);
}
s32 BattleWordRegCopyToMatchedSlot(BattleCommand **ppCommand, u8 slot, u8 row) {
    u16 *pWordRegs = g_BattleSlotRegs[slot].wordRegs;
    u8 nextRow = row;
    u8 matchedSlot = BattleFindFirstFlagTableMatch(pWordRegs[(*ppCommand)->operand3]);

    if (matchedSlot < MAX_PARTY_MEMBERS) {
        g_BattleCommandArgs[0].opcode = 0x20;
        nextRow = row + 1;
    } else {
        BattleSlotWordVarGetSet(matchedSlot, (*ppCommand)->operand2, pWordRegs[(*ppCommand)->operand1], 0);
    }
    return nextRow;
}
void BattleDwordRegSetFromSlotArgs(BattleCommand **ppCommand, u8 slot) {
    switch ((*ppCommand)->operand2) {
    case BATTLE_SLOT_ARG_SOURCE_HP: {
        u8 matchedSlot = BattleFindFirstFlagTableMatch(g_BattleSlotRegs[slot].wordRegs[(*ppCommand)->operand3]);

        g_BattleSlotRegs[slot].dwordRegs[(*ppCommand)->operand1] = g_BattleSlotFileCount[matchedSlot].hp;
        break;
    }
    case BATTLE_SLOT_ARG_SOURCE_GOLD:
        g_BattleSlotRegs[slot].dwordRegs[(*ppCommand)->operand1] = g_GameState.gold;
        break;
    }
}
s32 BattleSlotArgsStoreDwordFromReg(BattleCommand **ppCommand, u8 slot, u8 row) {
    u8 nextRow = row;
    u8 matchedSlot = BattleFindFirstFlagTableMatch(g_BattleSlotRegs[slot].wordRegs[(*ppCommand)->operand3]);

    if (matchedSlot < MAX_PARTY_MEMBERS) {
        g_BattleCommandArgs[0].opcode = 0x20;
        nextRow = row + 1;
    } else if ((*ppCommand)->operand2 == 0) {
        g_BattleSlotFileCount[matchedSlot].maxHp = g_BattleSlotRegs[slot].dwordRegs[(*ppCommand)->operand1];
    } else {
        g_BattleSlotFileCount[matchedSlot].hp = g_BattleSlotRegs[slot].dwordRegs[(*ppCommand)->operand1];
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
void BattleSlotStoreDwordFromWordReg(BattleCommand **ppCommand, u8 slot) {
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

    g_BattleSlotFileCount[actorSlot].unk4C = (*ppCommand)->operand1 | hi;
}
void BattleSlotStoreWord7A(BattleCommand **ppCommand, u8 slot) {
    u32 value = (*ppCommand)->operand1 | ((*ppCommand)->operand2 << 8);
    s32 actorSlot = slot + MAX_PARTY_MEMBERS;

    g_BattleSlotFileCount[actorSlot].unk56 = value;
}
void BattleSlotStoreWordHighBytes(BattleCommand **ppCommand, u8 slot) {
    s32 actorSlot = slot + MAX_PARTY_MEMBERS;

    g_BattleSlotFileCount[actorSlot].unk55 = (*ppCommand)->operand1;
    g_BattleSlotFileCount[actorSlot].unk53 = (*ppCommand)->operand2;
    g_BattleSlotFileCount[actorSlot].unk51 = (*ppCommand)->operand3;
}
void BattleSlotStoreWordLowBytes(BattleCommand **ppCommand, u8 slot) {
    s32 actorSlot = slot + MAX_PARTY_MEMBERS;

    g_BattleSlotFileCount[actorSlot].unk54 = (*ppCommand)->operand1;
    g_BattleSlotFileCount[actorSlot].unk52 = (*ppCommand)->operand2;
    g_BattleSlotFileCount[actorSlot].unk50 = (*ppCommand)->operand3;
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
void BattlePickRandomFreeCharSlot(BattleCommand **ppCommand, u8 actorIndex) {
    u8 tried[MAX_PARTY_MEMBERS];

    tried[0] = tried[1] = tried[2] = 0;
    g_BattleSlotRegs[actorIndex].wordRegs[(*ppCommand)->operand1] = 0;
    while ((tried[0] & tried[1] & tried[2]) == 0) {
        u8 partySlot = GameRandomByteRange(0, MAX_PARTY_MEMBERS - 1);

        if (tried[partySlot] == 0) {
            if (BattleSlotFlagsC002ClearRecordIdle(partySlot, (*ppCommand)->operand2) != 0 && g_BattleSlotFlags[partySlot].inUse == 0) {
                g_BattleSlotRegs[actorIndex].wordRegs[(*ppCommand)->operand1] = BattleSlotBitMask(partySlot);
                break;
            }
            tried[partySlot] = 1;
        }
    }
}
void BattlePickFreeCharSlotWithSameTag(BattleCommand **ppCommand, u8 actorIndex) {
    u8 tried[MAX_PARTY_MEMBERS];

    tried[0] = tried[1] = tried[2] = 0;
    g_BattleSlotRegs[actorIndex].wordRegs[(*ppCommand)->operand1] = 0;
    while ((tried[0] & tried[1] & tried[2]) == 0) {
        u8 partySlot = GameRandomByteRange(0, MAX_PARTY_MEMBERS - 1);

        if (tried[partySlot] == 0) {
            if (BattleSlotFlagsC002ClearRecordIdle(partySlot, (*ppCommand)->operand2) != 0
                && g_BattleSlotRecords[actorIndex + MAX_PARTY_MEMBERS].tag == g_BattleSlotRecords[partySlot].tag
                && g_BattleSlotFlags[partySlot].inUse == 0) {
                g_BattleSlotRegs[actorIndex].wordRegs[(*ppCommand)->operand1] = BattleSlotBitMask(partySlot);
                break;
            }
            tried[partySlot] = 1;
        }
    }
}
void BattlePickFreeActorSlotWithSameTag(BattleCommand **ppCommand, u8 actorIndex) {
    u8 candidates[BATTLE_ACTOR_SLOT_COUNT - MAX_PARTY_MEMBERS];
    s32 i = MAX_PARTY_MEMBERS;
    s32 count = 0;

    g_BattleSlotRegs[actorIndex].wordRegs[(*ppCommand)->operand1] = 0;
    for (; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
        if (BattleSlotFlagsC002ClearRecordIdle(i, (*ppCommand)->operand2) != 0
            && g_BattleSlotRecords[actorIndex + MAX_PARTY_MEMBERS].tag == g_BattleSlotRecords[i].tag
            && g_BattleSlotFlags[i].inUse == 0) {
            candidates[count++] = i;
        }
    }
    if (count != 0) {
        g_BattleSlotRegs[actorIndex].wordRegs[(*ppCommand)->operand1] = BattleSlotBitMask(candidates[GameRandomByteRange(0, count - 1)]);
    }
}
