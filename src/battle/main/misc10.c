#include "common.h"
#include "main/game.h"

// The battle actor slots: g_BattleSlotRecordFlags holds a 0x1C-byte record per slot, and the loops here walk
// the non-party ones. Same value as include/battle/actor.h's BATTLE_ACTOR_SLOT_COUNT; duplicated
// here because this unit does not include that header.
// owned by include/battle/actor.h; this unit carries its own externs and cannot include it
#define BATTLE_ACTOR_SLOT_STRIDE 0x1C

#define BATTLE_ACTOR_SLOT_COUNT 11
// Bytes per slot record in g_BattleSlotRecordFlags: the stride of the byte-indexed walk and of the one flag
// byte read through it.
// The non-party actor slots: slot numbers MAX_PARTY_MEMBERS through BATTLE_ACTOR_SLOT_COUNT - 1,
// which are the ones the slot register file is indexed from 0 for.
#define BATTLE_OTHER_SLOT_COUNT (BATTLE_ACTOR_SLOT_COUNT - MAX_PARTY_MEMBERS)

// The one script opcode BattleExecScriptOpcode has no handler for: it only marks the script, which
// BattleScriptRunReaction (misc4.c) scans for.
#define BATTLE_SCRIPT_OPCODE_MARKER 0x62

// The per-slot battle register file (g_BattleSlotRegs[slot]): the dword, word and
// byte registers the script's comparison ops test against, indexed by the
// operand byte that follows the opcode.
typedef struct {
    /* 0x00 */ u8 unk0[0x10];
    /* 0x10 */ u32 dwordRegs[4];
    /* 0x20 */ u16 wordRegs[8];
    /* 0x30 */ u8 byteRegs[0x10];
} BattleSlotRegs; // Size: 0x40

// A 0x170-byte battle table entry; only the flag word at +0 is read here.
typedef struct {
    /* 0x000 */ u16 flags;
    /* 0x002 */ u8 unk02[0x16E];
} BattleTableEntry; // Size: 0x170

// One area's occupancy record; only its user count is read here.
typedef struct {
    /* 0x0 */ u8 users;
    /* 0x1 */ u8 unk1[3];
} BattleStatusEntry; // Size: 0x4

extern u8 g_BattleSlotRecordFlags[];
extern BattleTableEntry g_BattleSlotEntries[];
extern u8 g_BattleActorCharIds[];
extern u8 *g_BattleDisplayState;
extern BattleStatusEntry g_BattleAreaOccupancy[];
extern u16 g_BattleLivingSlotMask;
extern BattleSlotRegs g_BattleSlotRegs[];

s32 BattleWordRegLeImm(u8 **ppCommand, u8 slot) {
    u8 *pCommand = *ppCommand;
    u16 value = pCommand[2] | (pCommand[3] << 8);

    return value >= g_BattleSlotRegs[slot].wordRegs[pCommand[1]];
}
s32 BattleByteRegGeImm(u8 **ppCommand, u8 slot) {
    u8 *pCommand = *ppCommand;

    return !(g_BattleSlotRegs[slot].byteRegs[pCommand[1]] < pCommand[2]);
}
s32 BattleWordRegGeImm(u8 **ppCommand, u8 slot) {
    u8 *pCommand = *ppCommand;
    u16 value = pCommand[2] | (pCommand[3] << 8);

    return g_BattleSlotRegs[slot].wordRegs[pCommand[1]] >= value;
}
s32 BattleByteRegEqReg(u8 **ppCommand, u8 slot) {
    u8 *pCommand = *ppCommand;

    return g_BattleSlotRegs[slot].byteRegs[pCommand[1]] == g_BattleSlotRegs[slot].byteRegs[pCommand[2]];
}
s32 BattleWordRegEqReg(u8 **ppCommand, u8 slot) {
    u8 *pCommand = *ppCommand;

    return g_BattleSlotRegs[slot].wordRegs[pCommand[1]] == g_BattleSlotRegs[slot].wordRegs[pCommand[2]];
}
s32 BattleByteRegLeReg(u8 **ppCommand, u8 slot) {
    u8 *pCommand = *ppCommand;

    return g_BattleSlotRegs[slot].byteRegs[pCommand[1]] <= g_BattleSlotRegs[slot].byteRegs[pCommand[2]];
}
s32 BattleWordRegLeReg(u8 **ppCommand, u8 slot) {
    u8 *pCommand = *ppCommand;

    return g_BattleSlotRegs[slot].wordRegs[pCommand[1]] <= g_BattleSlotRegs[slot].wordRegs[pCommand[2]];
}
s32 BattleByteRegTestImm(u8 **ppCommand, u8 slot) {
    u8 *pCommand = *ppCommand;
    s32 value = g_BattleSlotRegs[slot].byteRegs[pCommand[1]];

    value &= pCommand[2];
    return value != 0;
}
s32 BattleWordRegTestImm(u8 **ppCommand, u8 slot) {
    u8 *pCommand = *ppCommand;
    u16 value = pCommand[2] + (pCommand[3] << 8);

    return (g_BattleSlotRegs[slot].wordRegs[pCommand[1]] & value) != 0;
}
s32 BattleByteRegTestReg(u8 **ppCommand, u8 slot) {
    u8 *pCommand = *ppCommand;
    u8 lhs = g_BattleSlotRegs[slot].byteRegs[pCommand[1]];

    return (g_BattleSlotRegs[slot].byteRegs[pCommand[2]] & lhs) != 0;
}
s32 BattleWordRegTestReg(u8 **ppCommand, u8 slot) {
    u8 *pCommand = *ppCommand;

    return (g_BattleSlotRegs[slot].wordRegs[pCommand[1]] & g_BattleSlotRegs[slot].wordRegs[pCommand[2]]) != 0;
}
s32 BattleByteRegNeImm(u8 **ppCommand, u8 slot) {
    u8 *pCommand = *ppCommand;

    return (g_BattleSlotRegs[slot].byteRegs[pCommand[1]] ^ pCommand[2]) != 0;
}
s32 BattleWordRegNeImm(u8 **ppCommand, u8 slot) {
    u8 *pCommand = *ppCommand;
    u16 value = pCommand[2] | (pCommand[3] << 8);

    return (g_BattleSlotRegs[slot].wordRegs[pCommand[1]] ^ value) != 0;
}
s32 BattleByteRegNeReg(u8 **ppCommand, u8 slot) {
    u8 *pCommand = *ppCommand;

    return (g_BattleSlotRegs[slot].byteRegs[pCommand[1]] ^ g_BattleSlotRegs[slot].byteRegs[pCommand[2]]) != 0;
}
s32 BattleWordRegNeReg(u8 **ppCommand, u8 slot) {
    u8 *pCommand = *ppCommand;

    return (g_BattleSlotRegs[slot].wordRegs[pCommand[1]] ^ g_BattleSlotRegs[slot].wordRegs[pCommand[2]]) != 0;
}
s32 BattleDwordRegEqReg(u8 **ppCommand, u8 slot) {
    u8 *pCommand = *ppCommand;

    return (g_BattleSlotRegs[slot].dwordRegs[pCommand[1]] ^ g_BattleSlotRegs[slot].dwordRegs[pCommand[2]]) == 0;
}
s32 BattleDwordRegLeReg(u8 **ppCommand, u8 slot) {
    u8 *pCommand = *ppCommand;

    return g_BattleSlotRegs[slot].dwordRegs[pCommand[1]] <= g_BattleSlotRegs[slot].dwordRegs[pCommand[2]];
}
s32 BattleTableEntryFlag8000(u8 **ppCommand) {
    u8 *pCommand = *ppCommand;

    return g_BattleSlotEntries[pCommand[1]].flags >> 15;
}
s32 BattleAreaHasNoUsers(u8 **ppCommand) {
    u8 *pCommand = *ppCommand;

    return g_BattleAreaOccupancy[pCommand[1]].users == 0;
}
s32 BattlePartySlots01NotLiving(void) {
    return (g_BattleLivingSlotMask & 3) == 0;
}
s32 BattleOtherSlotsAllFlag80(void) {
    s32 result = 1;
    s32 i = 0;
    s32 flagOffset = MAX_PARTY_MEMBERS * BATTLE_ACTOR_SLOT_STRIDE;

    for (; i < BATTLE_OTHER_SLOT_COUNT; i++) {
        if ((g_BattleLivingSlotMask >> 5) != 0) {
            if ((g_BattleSlotRecordFlags[flagOffset] & 0x80) == 0) {
                result = 0;
                break;
            }
        }
        flagOffset += BATTLE_ACTOR_SLOT_STRIDE;
    }

    return result;
}
s32 BattleActorSlotHasFlag80(u8 actorIndex) {
    s32 slot = actorIndex + MAX_PARTY_MEMBERS;

    return g_BattleSlotRecordFlags[slot * BATTLE_ACTOR_SLOT_STRIDE] >> 7;
}
// The per-opcode handlers BattleExecScriptOpcode dispatches to. They live in misc4..misc9.c
// and in the still-unmatched stubs of this overlay; the grid-write ones take the
// byte grid pArgs (0x100 bytes of 8-byte rows) as their second argument.
extern u8 g_BattleCommandArgs[];


extern void BattleByteRegAddClamp(u8 **ppCommand, u8 slot);
extern void BattleByteRegAddImmClamp(u8 **ppCommand, u8 slot);
extern void BattleByteRegAnd(u8 **ppCommand, u8 slot);
extern void BattleByteRegAndImm(u8 **ppCommand, u8 slot);
extern void BattleByteRegDiv(u8 **ppCommand, u8 slot);
extern void BattleByteRegDivImm(u8 **ppCommand, u8 slot);
extern void BattleByteRegMod(u8 **ppCommand, u8 slot);
extern void BattleByteRegModImm(u8 **ppCommand, u8 slot);
extern void BattleByteRegMulClamp(u8 **ppCommand, u8 slot);
extern void BattleByteRegOr(u8 **ppCommand, u8 slot);
extern void BattleByteRegOrImm(u8 **ppCommand, u8 slot);
extern void BattleByteRegSetImm(u8 **ppCommand, u8 slot);
extern void BattleByteRegSetFromMatchedSlot(u8 **ppCommand, u8 slot);
extern void BattleByteRegSetRandom(u8 **ppCommand, u8 slot);
extern void BattleByteRegSetReg(u8 **ppCommand, u8 slot);
extern void BattleByteRegSubClamp(u8 **ppCommand, u8 slot);
extern void BattleByteRegSubImmClamp(u8 **ppCommand, u8 slot);
extern void BattleByteRegXor(u8 **ppCommand, u8 slot);
extern void BattleByteRegXorImm(u8 **ppCommand, u8 slot);
extern void BattleClearByteRegs(u8 slot);
extern void BattleClearSlotAmountSetState4(u8 slot);
extern void BattleClearWordRegs(u8 slot);
extern void BattleDwordRegDivImm(u8 **ppCommand, u8 slot);
extern void BattleAreaPairValueStoreImm(u8 **ppCommand);
extern void BattleGridCopyRow(u8 **ppCommand, u8 *pArgs);
extern s32 BattleGridWriteByteAdvanceRow(u8 **ppCommand, u8 *pArgs, u8 row);
extern void BattleGridWriteByteReg(u8 **ppCommand, u8 *pArgs, u8 slot, u8 row);
extern s32 BattleGridWriteOpcodeRow(u8 **ppCommand, u8 *pArgs, u8 slot, u8 row);
extern void BattlePickActorSlotByLowestHp(u8 **ppCommand, u8 slot);
extern void BattlePickActorSlotByLowestHpInGear(u8 **ppCommand, u8 slot);
extern void BattlePickOtherActorSlotByLowestCountdown(u8 **ppCommand, u8 slot);
extern void BattlePickActorSlotOnFootInOtherArea(u8 **ppCommand, u8 slot);
extern void BattlePickActorSlotWithFlag80(u8 **ppCommand, u8 slot);
extern void BattlePickPartySlotWithEffect8000(u8 **ppCommand, u8 slot);
extern void BattlePickPartySlotInGear(u8 **ppCommand, u8 slot);
extern void BattlePickPartySlotByLowestGearHp(u8 **ppCommand, u8 slot);
extern void BattlePickPartySlotByLowestHp(u8 **ppCommand, u8 slot);
extern void BattlePickPartySlotByLowestCountdown(u8 **ppCommand, u8 slot);
extern void BattlePickPartySlotOnFootInOtherArea(u8 **ppCommand, u8 slot);
extern void BattlePickPartySlotInGearInSameArea(u8 **ppCommand, u8 slot);
extern void BattlePickSlotByCharacterId(u8 **ppCommand, u8 slot);
extern void BattlePickActorSlotInGear(u8 **ppCommand, u8 slot);
extern void BattleResetCountdowns();
extern void BattleSetForcedTurnSlot(u8 **ppCommand, u8 slot);
extern void BattleSetActorSlotFlagsAndArea(u8 **ppCommand, s32 slot);
extern void BattleSlotSetByteField(u8 **ppCommand, u8 slot);
extern void BattleSlotSetWordField(u8 **ppCommand, u8 slot);
extern void BattleDwordRegSetFromWordReg(u8 **ppCommand, u8 slot);
extern void BattleSlotStoreWord0(u8 **ppCommand, u8 slot);
extern void BattleSlotStoreWord7A(u8 **ppCommand, u8 slot);
extern void BattleSlotStoreWordHighBytes(u8 **ppCommand, u8 slot);
extern void BattleSlotStoreWordLowBytes(u8 **ppCommand, u8 slot);
extern void BattleStoreActorSlotFlagsC000ClearCount(u8 **ppCommand, u8 slot);
extern void BattleStoreActorSlotSameAreaCount(u8 **ppCommand, u8 slot);
extern void BattleStoreActorSlotInAreaCount(u8 **ppCommand, u8 slot);
extern void BattleStorePartySlotLiveMask(u8 **ppCommand, u8 slot);
extern void BattleStoreCharSlotFlagsC000ClearCount(u8 **ppCommand, u8 slot);
extern void BattleStorePartySlotSameAreaCount(u8 **ppCommand, u8 slot);
extern void BattleStorePartySlotInAreaCount(u8 **ppCommand, u8 slot);
extern void BattleStoreCommandUseCount(u8 **ppCommand, u8 slot);
extern void BattleStoreGoldWord32(u8 **ppCommand, u8 slot);
extern void BattleByteRegSetFromAreaPair(u8 **ppCommand, u8 slot);
extern void BattleDwordRegSetSlotState(u8 **ppCommand, u8 slot);
extern void BattleWordRegAddClamp(u8 **ppCommand, u8 slot);
extern void BattleWordRegAddImmClamp(u8 **ppCommand, u8 slot);
extern void BattleWordRegAnd(u8 **ppCommand, u8 slot);
extern void BattleWordRegAndImm(u8 **ppCommand, u8 slot);
extern void BattleWordRegCopyFromMatchedSlot(u8 **ppCommand, u8 slot);
extern s32 BattleWordRegCopyToMatchedSlot(u8 **ppCommand, u8 slot, u8 row);
extern void BattleWordRegDiv(u8 **ppCommand, u8 slot);
extern void BattleWordRegMod(u8 **ppCommand, u8 slot);
extern void BattleWordRegMulClamp(u8 **ppCommand, u8 slot);
extern void BattleWordRegOr(u8 **ppCommand, u8 slot);
extern void BattleWordRegOrImm(u8 **ppCommand, u8 slot);
extern void BattleWordRegSetImm(u8 **ppCommand, u8 slot);
extern void BattleWordRegSetRandomRange(u8 **ppCommand, u8 slot);
extern void BattleWordRegSetReg(u8 **ppCommand, u8 slot);
extern void BattleWordRegSetSlotBitMask(u8 **ppCommand, s32 slot);
extern void BattleWordRegSubClamp(u8 **ppCommand, u8 slot);
extern void BattleWordRegXor(u8 **ppCommand, u8 slot);
extern void BattleWordRegXorImm(u8 **ppCommand, u8 slot);
extern void BattleWordTableStoreImm(u8 **ppCommand);
extern void BattleWordTableStoreReg(u8 **ppCommand, u8 slot);
extern void BattleGridWriteWordReg(u8 **ppCommand, u8 *pArgs, u8 slot, u8 row);
extern void BattleWriteWorkBufferWord(u8 **ppCommand);
extern void BattleDwordRegSetImm(u8 **ppCommand, u8 slot);
extern void BattleByteRegMulImmClamp(u8 **ppCommand, u8 slot);
extern void BattleWordRegSubImmClamp(u8 **ppCommand, u8 slot);
extern void BattleWordRegMulImmClamp(u8 **ppCommand, u8 slot);
extern void BattleWordRegDivImm(u8 **ppCommand, u8 slot);
extern void BattleWordRegModImm(u8 **ppCommand, u8 slot);
extern s32 BattleByteRegCopyToMatchedSlot(u8 **ppCommand, u8 slot, u8 row);
extern void BattleDwordRegSetFromGearHpOrGold(u8 **ppCommand, u8 slot);
extern s32 BattleSlotStoreGearHpFromDwordReg(u8 **ppCommand, u8 slot, u8 row);
extern void BattleWordTableLoadReg(u8 **ppCommand, u8 slot);
extern void BattleDwordRegSetReg(u8 **ppCommand, u8 slot);
extern void BattleWordRegSetFromByteReg(u8 **ppCommand, u8 slot);
extern void BattleStoreCommandBytes(u8 **ppCommand, u8 *pArgs, u8 row);
extern void BattlePickPartySlotOnFoot(u8 **ppCommand, u8 slot);
extern void BattlePickPartySlotOnFootInSameArea(u8 **ppCommand, u8 slot);
extern void BattlePickActorSlotOnFootInSameArea(u8 **ppCommand, u8 slot);
extern void BattlePickPartySlotByWordVarBits(u8 **ppCommand, s32 slot);
extern void BattlePickActorSlotByWordVarBits(u8 **ppCommand, s32 slot);
extern void BattlePickPartySlotByWordVarBitsInGear(u8 **ppCommand, s32 slot);
extern void BattlePickActorSlotByWordVarBitsInGear(u8 **ppCommand, s32 slot);
extern void BattlePickPartySlotByWordVarBitsIncludingEffect20(u8 **ppCommand, s32 slot);
extern void BattlePickPartySlotByWordVarBitsInGearIncludingEffect20(u8 **ppCommand, s32 slot);
extern void BattleStoreActorSlotLiveMask(u8 **ppCommand, u8 slot);
extern void BattleStorePartySlotSameAreaMask(u8 **ppCommand, u8 slot);
extern void BattleStoreActorSlotSameAreaMask(u8 **ppCommand, u8 slot);
extern void BattleDwordRegAdd(u8 **ppCommand, u8 slot);
extern void BattleDwordRegSub(u8 **ppCommand, u8 slot);
extern void BattleDwordRegMulImm(u8 **ppCommand, u8 slot);
extern void BattleSetPartyCommandDisabled(); // called without a prototype

extern void BattleScriptCursorSkipWord(u8 **ppCommand);
// Comparison opcodes whose definitions live in misc9.c.
extern s32 BattleByteRegEqImm(u8 **ppCommand, u8 slot);
extern s32 BattleWordRegEqImm(u8 **ppCommand, s32 slot);
extern s32 BattleByteRegLeImm(u8 **ppCommand, u8 slot);

s32 BattleExecScriptOpcode(u8 **ppCommand, u8 slot, u8 row) {
    u8 *pCommand = *ppCommand;
    u8 *pArgs = g_BattleCommandArgs;

    switch (pCommand[0]) {
    case 0x01:
        row = BattleGridWriteByteAdvanceRow(ppCommand, pArgs, row);
        break;
    case 0x02:
        BattleGridWriteByteReg(ppCommand, pArgs, slot, row);
        break;
    case 0x03:
        BattleGridCopyRow(ppCommand, pArgs);
        break;
    case 0x04:
        BattleByteRegSetImm(ppCommand, slot);
        break;
    case 0x05:
        BattleWordRegSetImm(ppCommand, slot);
        break;
    case 0x06:
        BattleDwordRegSetImm(ppCommand, slot);
        break;
    case 0x07:
        BattleWordTableStoreImm(ppCommand);
        break;
    case 0x08:
        BattleByteRegAddImmClamp(ppCommand, slot);
        break;
    case 0x09:
        BattleByteRegSubImmClamp(ppCommand, slot);
        break;
    case 0x0A:
        BattleByteRegMulImmClamp(ppCommand, slot);
        break;
    case 0x0B:
        BattleByteRegDivImm(ppCommand, slot);
        break;
    case 0x0C:
        BattleByteRegModImm(ppCommand, slot);
        break;
    case 0x0D:
        BattleByteRegAndImm(ppCommand, slot);
        break;
    case 0x0E:
        BattleByteRegOrImm(ppCommand, slot);
        break;
    case 0x0F:
        BattleByteRegXorImm(ppCommand, slot);
        break;
    case 0x10:
        BattleWordRegAddImmClamp(ppCommand, slot);
        break;
    case 0x11:
        BattleWordRegSubImmClamp(ppCommand, slot);
        break;
    case 0x12:
        BattleWordRegMulImmClamp(ppCommand, slot);
        break;
    case 0x13:
        BattleWordRegDivImm(ppCommand, slot);
        break;
    case 0x14:
        BattleWordRegModImm(ppCommand, slot);
        break;
    case 0x15:
        BattleWordRegAndImm(ppCommand, slot);
        break;
    case 0x16:
        BattleWordRegOrImm(ppCommand, slot);
        break;
    case 0x17:
        BattleWordRegXorImm(ppCommand, slot);
        break;
    case 0x18:
        BattleByteRegAddClamp(ppCommand, slot);
        break;
    case 0x19:
        BattleByteRegSubClamp(ppCommand, slot);
        break;
    case 0x1A:
        BattleByteRegMulClamp(ppCommand, slot);
        break;
    case 0x1B:
        BattleByteRegDiv(ppCommand, slot);
        break;
    case 0x1C:
        BattleByteRegMod(ppCommand, slot);
        break;
    case 0x1D:
        BattleByteRegAnd(ppCommand, slot);
        break;
    case 0x1E:
        BattleByteRegOr(ppCommand, slot);
        break;
    case 0x1F:
        BattleByteRegXor(ppCommand, slot);
        break;
    case 0x20:
        BattleWordRegAddClamp(ppCommand, slot);
        break;
    case 0x21:
        BattleWordRegSubClamp(ppCommand, slot);
        break;
    case 0x22:
        BattleWordRegMulClamp(ppCommand, slot);
        break;
    case 0x23:
        BattleWordRegDiv(ppCommand, slot);
        break;
    case 0x24:
        BattleWordRegMod(ppCommand, slot);
        break;
    case 0x25:
        BattleWordRegAnd(ppCommand, slot);
        break;
    case 0x26:
        BattleWordRegOr(ppCommand, slot);
        break;
    case 0x27:
        BattleWordRegXor(ppCommand, slot);
        break;
    case 0x28:
        BattleSlotSetByteField(ppCommand, slot);
        break;
    case 0x29:
        BattleSlotSetWordField(ppCommand, slot);
        break;
    case 0x2A:
        BattleByteRegSetFromMatchedSlot(ppCommand, slot);
        break;
    case 0x2B:
        row = BattleByteRegCopyToMatchedSlot(ppCommand, slot, row);
        break;
    case 0x2C:
        BattleWordRegCopyFromMatchedSlot(ppCommand, slot);
        break;
    case 0x2D:
        row = BattleWordRegCopyToMatchedSlot(ppCommand, slot, row);
        break;
    case 0x2E:
        BattleDwordRegSetFromGearHpOrGold(ppCommand, slot);
        break;
    case 0x2F:
        row = BattleSlotStoreGearHpFromDwordReg(ppCommand, slot, row);
        break;
    case 0x30:
        BattleWordTableLoadReg(ppCommand, slot);
        break;
    case 0x31:
        BattleWordTableStoreReg(ppCommand, slot);
        break;
    case 0x32:
        BattleByteRegSetReg(ppCommand, slot);
        break;
    case 0x33:
        BattleWordRegSetReg(ppCommand, slot);
        break;
    case 0x34:
        BattleDwordRegSetReg(ppCommand, slot);
        break;
    case 0x35:
        BattleWordRegSetFromByteReg(ppCommand, slot);
        break;
    case 0x36:
        BattleDwordRegSetFromWordReg(ppCommand, slot);
        break;
    case 0x37:
        BattleClearByteRegs(slot);
        break;
    case 0x38:
        BattleClearWordRegs(slot);
        break;
    case 0x39:
        BattleSlotStoreWord0(ppCommand, slot);
        break;
    case 0x3A:
        BattleSlotStoreWord7A(ppCommand, slot);
        break;
    case 0x3B:
        BattleSlotStoreWordHighBytes(ppCommand, slot);
        break;
    case 0x3C:
        BattleSlotStoreWordLowBytes(ppCommand, slot);
        break;
    case 0x3D:
        BattleStoreCommandBytes(ppCommand, pArgs, row);
        break;
    case 0x3E:
        BattleByteRegSetRandom(ppCommand, slot);
        break;
    case 0x3F:
        BattleWordRegSetRandomRange(ppCommand, slot);
        break;
    case 0x40:
        BattlePickPartySlotOnFoot(ppCommand, slot);
        break;
    case 0x41:
        BattlePickPartySlotOnFootInSameArea(ppCommand, slot);
        break;
    case 0x42:
        BattlePickActorSlotOnFootInSameArea(ppCommand, slot);
        break;
    case 0x43:
        BattlePickPartySlotOnFootInOtherArea(ppCommand, slot);
        break;
    case 0x44:
        BattlePickActorSlotOnFootInOtherArea(ppCommand, slot);
        break;
    case 0x45:
        BattlePickPartySlotByLowestCountdown(ppCommand, slot);
        break;
    case 0x46:
        BattlePickOtherActorSlotByLowestCountdown(ppCommand, slot);
        break;
    case 0x47:
        BattlePickPartySlotByLowestHp(ppCommand, slot);
        break;
    case 0x48:
        BattlePickActorSlotByLowestHp(ppCommand, slot);
        break;
    case 0x49:
        BattlePickPartySlotInGearInSameArea(ppCommand, slot);
        break;
    case 0x4A:
        BattlePickPartySlotInGear(ppCommand, slot);
        break;
    case 0x4B:
        BattlePickActorSlotInGear(ppCommand, slot);
        break;
    case 0x4C:
        BattleStorePartySlotInAreaCount(ppCommand, slot);
        break;
    case 0x4D:
        BattleStoreActorSlotInAreaCount(ppCommand, slot);
        break;
    case 0x4E:
        BattleByteRegSetFromAreaPair(ppCommand, slot);
        break;
    case 0x4F:
        BattleStorePartySlotSameAreaCount(ppCommand, slot);
        break;
    case 0x50:
        BattleStoreActorSlotSameAreaCount(ppCommand, slot);
        break;
    case 0x51:
        BattleStoreCommandUseCount(ppCommand, slot);
        break;
    case 0x52:
        BattleGridWriteWordReg(ppCommand, pArgs, slot, row);
        break;
    case 0x53:
        BattleStoreGoldWord32(ppCommand, slot);
        break;
    case 0x54:
        BattlePickSlotByCharacterId(ppCommand, slot);
        break;
    case 0x55:
        BattleDwordRegSetSlotState(ppCommand, slot);
        break;
    case 0x56:
        BattlePickActorSlotWithFlag80(ppCommand, slot);
        break;
    case 0x57:
        BattlePickPartySlotWithEffect8000(ppCommand, slot);
        break;
    case 0x58:
        BattleStoreCharSlotFlagsC000ClearCount(ppCommand, slot);
        break;
    case 0x59:
        BattleStoreActorSlotFlagsC000ClearCount(ppCommand, slot);
        break;
    case 0x5A:
        BattlePickPartySlotByLowestGearHp(ppCommand, slot);
        break;
    case 0x5B:
        BattlePickActorSlotByLowestHpInGear(ppCommand, slot);
        break;
    case 0x5C:
        BattlePickPartySlotByWordVarBits(ppCommand, slot);
        break;
    case 0x5D:
        BattlePickActorSlotByWordVarBits(ppCommand, slot);
        break;
    case 0x5E:
        BattlePickPartySlotByWordVarBitsInGear(ppCommand, slot);
        break;
    case 0x5F:
        BattlePickActorSlotByWordVarBitsInGear(ppCommand, slot);
        break;
    case 0x60:
        BattlePickPartySlotByWordVarBitsIncludingEffect20(ppCommand, slot);
        break;
    case 0x61:
        BattlePickPartySlotByWordVarBitsInGearIncludingEffect20(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OPCODE_MARKER: // no handler: it only marks the script (BattleScriptRunReaction)
        break;
    case 0x63:
        BattleSetActorSlotFlagsAndArea(ppCommand, slot);
        break;
    case 0x64:
        BattleWordRegSetSlotBitMask(ppCommand, slot);
        break;
    case 0x65:
        BattleStorePartySlotLiveMask(ppCommand, slot);
        break;
    case 0x66:
        BattleStoreActorSlotLiveMask(ppCommand, slot);
        break;
    case 0x67:
        BattleStorePartySlotSameAreaMask(ppCommand, slot);
        break;
    case 0x68:
        BattleStoreActorSlotSameAreaMask(ppCommand, slot);
        break;
    case 0x69:
        BattleClearSlotAmountSetState4(slot);
        break;
    case 0x6A:
        BattleDwordRegAdd(ppCommand, slot);
        break;
    case 0x6B:
        BattleDwordRegSub(ppCommand, slot);
        break;
    case 0x6C:
        BattleDwordRegMulImm(ppCommand, slot);
        break;
    case 0x6D:
        BattleDwordRegDivImm(ppCommand, slot);
        break;
    case 0x70:
        BattleWriteWorkBufferWord(ppCommand);
        break;
    case 0x71:
        BattleSetPartyCommandDisabled(ppCommand, slot);
        break;
    case 0x72:
        BattleAreaPairValueStoreImm(ppCommand);
        break;
    case 0x73:
        BattleSetForcedTurnSlot(ppCommand, slot);
        break;
    case 0x74:
        BattleResetCountdowns();
        break;
    default:
        row = BattleGridWriteOpcodeRow(ppCommand, pArgs, slot, row);
        break;
    }

    BattleScriptCursorSkipWord(ppCommand);
    return row & 0xFF;
}

s32 BattleScriptEvalCondition(u8 **pCursor, u8 slot) {
    u8 result = 0;
    u8 isOr = 0;
    u8 anyTrue = 0;

    while (1) {
        switch ((*pCursor)[0]) {
        case 0x80:
        case 0x9A:
            result = 1;
            break;
        case 0x99:
            isOr = 1;
            break;
        case 0x81:
            result = BattleByteRegEqImm(pCursor, slot);
            break;
        case 0x82:
            result = BattleWordRegEqImm(pCursor, slot);
            break;
        case 0x83:
            result = BattleByteRegLeImm(pCursor, slot);
            break;
        case 0x84:
            result = BattleWordRegLeImm(pCursor, slot);
            break;
        case 0x85:
            result = BattleByteRegGeImm(pCursor, slot);
            break;
        case 0x86:
            result = BattleWordRegGeImm(pCursor, slot);
            break;
        case 0x87:
            result = BattleByteRegEqReg(pCursor, slot);
            break;
        case 0x88:
            result = BattleWordRegEqReg(pCursor, slot);
            break;
        case 0x89:
            result = BattleByteRegLeReg(pCursor, slot);
            break;
        case 0x8A:
            result = BattleWordRegLeReg(pCursor, slot);
            break;
        case 0x8B:
            result = BattleByteRegTestImm(pCursor, slot);
            break;
        case 0x8C:
            result = BattleWordRegTestImm(pCursor, slot);
            break;
        case 0x8D:
            result = BattleByteRegTestReg(pCursor, slot);
            break;
        case 0x8E:
            result = BattleWordRegTestReg(pCursor, slot);
            break;
        case 0x8F:
            result = BattleByteRegNeImm(pCursor, slot);
            break;
        case 0x90:
            result = BattleWordRegNeImm(pCursor, slot);
            break;
        case 0x91:
            result = BattleByteRegNeReg(pCursor, slot);
            break;
        case 0x92:
            result = BattleWordRegNeReg(pCursor, slot);
            break;
        case 0x93:
            result = BattleDwordRegEqReg(pCursor, slot);
            break;
        case 0x94:
            result = BattleDwordRegLeReg(pCursor, slot);
            break;
        case 0x95:
            result = BattleTableEntryFlag8000(pCursor);
            break;
        case 0x96:
            result = BattleAreaHasNoUsers(pCursor);
            break;
        case 0x97:
            result = BattlePartySlots01NotLiving();
            break;
        case 0x98:
            result = BattleOtherSlotsAllFlag80();
            break;
        case 0x9B:
            result = BattleActorSlotHasFlag80(slot);
            break;
        }
        BattleScriptCursorSkipWord(pCursor);
        if (!isOr) {
            break;
        }
        anyTrue |= result;
        if ((*pCursor)[0] < 0x80) {
            result = anyTrue;
            break;
        }
    }
    return result;
}



void BattleReleaseEffectSlotIfChar4(u8 slot) {
    if (g_BattleActorCharIds[slot] == 4 && g_BattleDisplayState[0x8E] != 0) {
        BattleFreeSlotBuffers(0);
        BattleFreePacketPrimitives();
        g_BattleDisplayState[0x8E] = 0;
    }
}
