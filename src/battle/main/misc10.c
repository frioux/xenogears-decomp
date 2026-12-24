#include "common.h"
#include "battle/actor.h"
#include "battle/battle_work.h"
#include "battle/state.h"
#include "main/game.h"
#include "battle/menu.h"
#include "battle/script.h"

// The opcodes of BattleExecScriptOpcode, named after their handlers.
#define BATTLE_SCRIPT_OP_GRID_WRITE_BYTE_ADVANCE_ROW 0x01
#define BATTLE_SCRIPT_OP_GRID_WRITE_BYTE_REG 0x02
#define BATTLE_SCRIPT_OP_GRID_COPY_ROW 0x03
#define BATTLE_SCRIPT_OP_BYTE_REG_SET_IMM 0x04
#define BATTLE_SCRIPT_OP_WORD_REG_SET_IMM 0x05
#define BATTLE_SCRIPT_OP_DWORD_REG_SET_IMM 0x06
#define BATTLE_SCRIPT_OP_WORD_TABLE_STORE_IMM 0x07
#define BATTLE_SCRIPT_OP_BYTE_REG_ADD_IMM_CLAMP 0x08
#define BATTLE_SCRIPT_OP_BYTE_REG_SUB_IMM_CLAMP 0x09
#define BATTLE_SCRIPT_OP_BYTE_REG_MUL_IMM_CLAMP 0x0A
#define BATTLE_SCRIPT_OP_BYTE_REG_DIV_IMM 0x0B
#define BATTLE_SCRIPT_OP_BYTE_REG_MOD_IMM 0x0C
#define BATTLE_SCRIPT_OP_BYTE_REG_AND_IMM 0x0D
#define BATTLE_SCRIPT_OP_BYTE_REG_OR_IMM 0x0E
#define BATTLE_SCRIPT_OP_BYTE_REG_XOR_IMM 0x0F
#define BATTLE_SCRIPT_OP_WORD_REG_ADD_IMM_CLAMP 0x10
#define BATTLE_SCRIPT_OP_WORD_REG_SUB_IMM_CLAMP 0x11
#define BATTLE_SCRIPT_OP_WORD_REG_MUL_IMM_CLAMP 0x12
#define BATTLE_SCRIPT_OP_WORD_REG_DIV_IMM 0x13
#define BATTLE_SCRIPT_OP_WORD_REG_MOD_IMM 0x14
#define BATTLE_SCRIPT_OP_WORD_REG_AND_IMM 0x15
#define BATTLE_SCRIPT_OP_WORD_REG_OR_IMM 0x16
#define BATTLE_SCRIPT_OP_WORD_REG_XOR_IMM 0x17
#define BATTLE_SCRIPT_OP_BYTE_REG_ADD_CLAMP 0x18
#define BATTLE_SCRIPT_OP_BYTE_REG_SUB_CLAMP 0x19
#define BATTLE_SCRIPT_OP_BYTE_REG_MUL_CLAMP 0x1A
#define BATTLE_SCRIPT_OP_BYTE_REG_DIV 0x1B
#define BATTLE_SCRIPT_OP_BYTE_REG_MOD 0x1C
#define BATTLE_SCRIPT_OP_BYTE_REG_AND 0x1D
#define BATTLE_SCRIPT_OP_BYTE_REG_OR 0x1E
#define BATTLE_SCRIPT_OP_BYTE_REG_XOR 0x1F
#define BATTLE_SCRIPT_OP_WORD_REG_ADD_CLAMP 0x20
#define BATTLE_SCRIPT_OP_WORD_REG_SUB_CLAMP 0x21
#define BATTLE_SCRIPT_OP_WORD_REG_MUL_CLAMP 0x22
#define BATTLE_SCRIPT_OP_WORD_REG_DIV 0x23
#define BATTLE_SCRIPT_OP_WORD_REG_MOD 0x24
#define BATTLE_SCRIPT_OP_WORD_REG_AND 0x25
#define BATTLE_SCRIPT_OP_WORD_REG_OR 0x26
#define BATTLE_SCRIPT_OP_WORD_REG_XOR 0x27
#define BATTLE_SCRIPT_OP_SLOT_SET_BYTE_FIELD 0x28
#define BATTLE_SCRIPT_OP_SLOT_SET_WORD_FIELD 0x29
#define BATTLE_SCRIPT_OP_BYTE_REG_SET_FROM_MATCHED_SLOT 0x2A
#define BATTLE_SCRIPT_OP_BYTE_REG_COPY_TO_MATCHED_SLOT 0x2B
#define BATTLE_SCRIPT_OP_WORD_REG_COPY_FROM_MATCHED_SLOT 0x2C
#define BATTLE_SCRIPT_OP_WORD_REG_COPY_TO_MATCHED_SLOT 0x2D
#define BATTLE_SCRIPT_OP_DWORD_REG_SET_FROM_GEAR_HP_OR_GOLD 0x2E
#define BATTLE_SCRIPT_OP_SLOT_STORE_GEAR_HP_FROM_DWORD_REG 0x2F
#define BATTLE_SCRIPT_OP_WORD_TABLE_LOAD_REG 0x30
#define BATTLE_SCRIPT_OP_WORD_TABLE_STORE_REG 0x31
#define BATTLE_SCRIPT_OP_BYTE_REG_SET_REG 0x32
#define BATTLE_SCRIPT_OP_WORD_REG_SET_REG 0x33
#define BATTLE_SCRIPT_OP_DWORD_REG_SET_REG 0x34
#define BATTLE_SCRIPT_OP_WORD_REG_SET_FROM_BYTE_REG 0x35
#define BATTLE_SCRIPT_OP_DWORD_REG_SET_FROM_WORD_REG 0x36
#define BATTLE_SCRIPT_OP_CLEAR_BYTE_REGS 0x37
#define BATTLE_SCRIPT_OP_CLEAR_WORD_REGS 0x38
#define BATTLE_SCRIPT_OP_SLOT_STORE_WORD0 0x39
#define BATTLE_SCRIPT_OP_SLOT_STORE_WORD7_A 0x3A
#define BATTLE_SCRIPT_OP_SLOT_STORE_WORD_HIGH_BYTES 0x3B
#define BATTLE_SCRIPT_OP_SLOT_STORE_WORD_LOW_BYTES 0x3C
#define BATTLE_SCRIPT_OP_STORE_COMMAND_BYTES 0x3D
#define BATTLE_SCRIPT_OP_BYTE_REG_SET_RANDOM 0x3E
#define BATTLE_SCRIPT_OP_WORD_REG_SET_RANDOM_RANGE 0x3F
#define BATTLE_SCRIPT_OP_PICK_PARTY_SLOT_ON_FOOT 0x40
#define BATTLE_SCRIPT_OP_PICK_PARTY_SLOT_ON_FOOT_IN_SAME_AREA 0x41
#define BATTLE_SCRIPT_OP_PICK_ACTOR_SLOT_ON_FOOT_IN_SAME_AREA 0x42
#define BATTLE_SCRIPT_OP_PICK_PARTY_SLOT_ON_FOOT_IN_OTHER_AREA 0x43
#define BATTLE_SCRIPT_OP_PICK_ACTOR_SLOT_ON_FOOT_IN_OTHER_AREA 0x44
#define BATTLE_SCRIPT_OP_PICK_PARTY_SLOT_BY_LOWEST_COUNTDOWN 0x45
#define BATTLE_SCRIPT_OP_PICK_OTHER_ACTOR_SLOT_BY_LOWEST_COUNTDOWN 0x46
#define BATTLE_SCRIPT_OP_PICK_PARTY_SLOT_BY_LOWEST_HP 0x47
#define BATTLE_SCRIPT_OP_PICK_ACTOR_SLOT_BY_LOWEST_HP 0x48
#define BATTLE_SCRIPT_OP_PICK_PARTY_SLOT_IN_GEAR_IN_SAME_AREA 0x49
#define BATTLE_SCRIPT_OP_PICK_PARTY_SLOT_IN_GEAR 0x4A
#define BATTLE_SCRIPT_OP_PICK_ACTOR_SLOT_IN_GEAR 0x4B
#define BATTLE_SCRIPT_OP_STORE_PARTY_SLOT_IN_AREA_COUNT 0x4C
#define BATTLE_SCRIPT_OP_STORE_ACTOR_SLOT_IN_AREA_COUNT 0x4D
#define BATTLE_SCRIPT_OP_BYTE_REG_SET_FROM_AREA_PAIR 0x4E
#define BATTLE_SCRIPT_OP_STORE_PARTY_SLOT_SAME_AREA_COUNT 0x4F
#define BATTLE_SCRIPT_OP_STORE_ACTOR_SLOT_SAME_AREA_COUNT 0x50
#define BATTLE_SCRIPT_OP_STORE_COMMAND_USE_COUNT 0x51
#define BATTLE_SCRIPT_OP_GRID_WRITE_WORD_REG 0x52
#define BATTLE_SCRIPT_OP_STORE_GOLD_WORD32 0x53
#define BATTLE_SCRIPT_OP_PICK_SLOT_BY_CHARACTER_ID 0x54
#define BATTLE_SCRIPT_OP_DWORD_REG_SET_SLOT_STATE 0x55
#define BATTLE_SCRIPT_OP_PICK_ACTOR_SLOT_WITH_FLAG80 0x56
#define BATTLE_SCRIPT_OP_PICK_PARTY_SLOT_WITH_EFFECT8000 0x57
#define BATTLE_SCRIPT_OP_STORE_CHAR_SLOT_FLAGS_C000_CLEAR_COUNT 0x58
#define BATTLE_SCRIPT_OP_STORE_ACTOR_SLOT_FLAGS_C000_CLEAR_COUNT 0x59
#define BATTLE_SCRIPT_OP_PICK_PARTY_SLOT_BY_LOWEST_GEAR_HP 0x5A
#define BATTLE_SCRIPT_OP_PICK_ACTOR_SLOT_BY_LOWEST_HP_IN_GEAR 0x5B
#define BATTLE_SCRIPT_OP_PICK_PARTY_SLOT_BY_WORD_VAR_BITS 0x5C
#define BATTLE_SCRIPT_OP_PICK_ACTOR_SLOT_BY_WORD_VAR_BITS 0x5D
#define BATTLE_SCRIPT_OP_PICK_PARTY_SLOT_BY_WORD_VAR_BITS_IN_GEAR 0x5E
#define BATTLE_SCRIPT_OP_PICK_ACTOR_SLOT_BY_WORD_VAR_BITS_IN_GEAR 0x5F
#define BATTLE_SCRIPT_OP_PICK_PARTY_SLOT_BY_WORD_VAR_BITS_INCLUDING_EFFECT20 0x60
#define BATTLE_SCRIPT_OP_PICK_PARTY_SLOT_BY_WORD_VAR_BITS_IN_GEAR_INCLUDING_EFFECT20 0x61
#define BATTLE_SCRIPT_OP_SET_ACTOR_SLOT_FLAGS_AND_AREA 0x63
#define BATTLE_SCRIPT_OP_WORD_REG_SET_SLOT_BIT_MASK 0x64
#define BATTLE_SCRIPT_OP_STORE_PARTY_SLOT_LIVE_MASK 0x65
#define BATTLE_SCRIPT_OP_STORE_ACTOR_SLOT_LIVE_MASK 0x66
#define BATTLE_SCRIPT_OP_STORE_PARTY_SLOT_SAME_AREA_MASK 0x67
#define BATTLE_SCRIPT_OP_STORE_ACTOR_SLOT_SAME_AREA_MASK 0x68
#define BATTLE_SCRIPT_OP_CLEAR_SLOT_AMOUNT_SET_STATE4 0x69
#define BATTLE_SCRIPT_OP_DWORD_REG_ADD 0x6A
#define BATTLE_SCRIPT_OP_DWORD_REG_SUB 0x6B
#define BATTLE_SCRIPT_OP_DWORD_REG_MUL_IMM 0x6C
#define BATTLE_SCRIPT_OP_DWORD_REG_DIV_IMM 0x6D
#define BATTLE_SCRIPT_OP_WRITE_WORK_BUFFER_WORD 0x70
#define BATTLE_SCRIPT_OP_SET_PARTY_COMMAND_DISABLED 0x71
#define BATTLE_SCRIPT_OP_AREA_PAIR_VALUE_STORE_IMM 0x72
#define BATTLE_SCRIPT_OP_SET_FORCED_TURN_SLOT 0x73
#define BATTLE_SCRIPT_OP_RESET_COUNTDOWNS 0x74

// The condition codes of BattleScriptEvalCondition, named after their tests; codes from
// BATTLE_SCRIPT_COND_ALWAYS up are conditions, those below are opcodes.
#define BATTLE_SCRIPT_COND_ALWAYS 0x80
#define BATTLE_SCRIPT_COND_BYTE_REG_EQ_IMM 0x81
#define BATTLE_SCRIPT_COND_WORD_REG_EQ_IMM 0x82
#define BATTLE_SCRIPT_COND_BYTE_REG_LE_IMM 0x83
#define BATTLE_SCRIPT_COND_WORD_REG_LE_IMM 0x84
#define BATTLE_SCRIPT_COND_BYTE_REG_GE_IMM 0x85
#define BATTLE_SCRIPT_COND_WORD_REG_GE_IMM 0x86
#define BATTLE_SCRIPT_COND_BYTE_REG_EQ_REG 0x87
#define BATTLE_SCRIPT_COND_WORD_REG_EQ_REG 0x88
#define BATTLE_SCRIPT_COND_BYTE_REG_LE_REG 0x89
#define BATTLE_SCRIPT_COND_WORD_REG_LE_REG 0x8A
#define BATTLE_SCRIPT_COND_BYTE_REG_TEST_IMM 0x8B
#define BATTLE_SCRIPT_COND_WORD_REG_TEST_IMM 0x8C
#define BATTLE_SCRIPT_COND_BYTE_REG_TEST_REG 0x8D
#define BATTLE_SCRIPT_COND_WORD_REG_TEST_REG 0x8E
#define BATTLE_SCRIPT_COND_BYTE_REG_NE_IMM 0x8F
#define BATTLE_SCRIPT_COND_WORD_REG_NE_IMM 0x90
#define BATTLE_SCRIPT_COND_BYTE_REG_NE_REG 0x91
#define BATTLE_SCRIPT_COND_WORD_REG_NE_REG 0x92
#define BATTLE_SCRIPT_COND_DWORD_REG_EQ_REG 0x93
#define BATTLE_SCRIPT_COND_DWORD_REG_LE_REG 0x94
#define BATTLE_SCRIPT_COND_TABLE_ENTRY_FLAG8000 0x95
#define BATTLE_SCRIPT_COND_AREA_HAS_NO_USERS 0x96
#define BATTLE_SCRIPT_COND_PARTY_SLOTS01_NOT_LIVING 0x97
#define BATTLE_SCRIPT_COND_OTHER_SLOTS_ALL_FLAG80 0x98
#define BATTLE_SCRIPT_COND_OR 0x99
#define BATTLE_SCRIPT_COND_ALWAYS_9A 0x9A
#define BATTLE_SCRIPT_COND_ACTOR_SLOT_HAS_FLAG80 0x9B

// The one script opcode BattleExecScriptOpcode has no handler for: it only marks the script, which
// BattleScriptRunReaction (misc4.c) scans for.
#define BATTLE_SCRIPT_OPCODE_MARKER 0x62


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

    return g_BattleWorkBlock.slots[pCommand[1]].activeEffectFlags1 >> 15;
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
            if ((((BattleSlotPlace *)((u8 *)g_BattleStateWork.slots + flagOffset))->flags & 0x80) == 0) {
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

    return g_BattleStateWork.slots[slot].flags >> 7;
}
// The per-opcode handlers BattleExecScriptOpcode dispatches to. They live in misc4..misc9.c
// and in the still-unmatched stubs of this overlay; the grid-write ones take the
// byte grid pArgs (0x100 bytes of 8-byte rows) as their second argument.

// The definitions (misc4-9) take the script position as BattleCommand **; the opcode table here holds them all as u8 **.
extern void BattleSetPartyCommandDisabled(BattleCommand **ppCmd, u8 slot);

// Comparison opcodes whose definitions live in misc9.c.

s32 BattleExecScriptOpcode(u8 **ppCommand, u8 slot, u8 row) {
    u8 *pCommand = *ppCommand;
    u8 *pArgs = (u8 *)g_BattleCommandArgs;

    switch (pCommand[0]) {
    case BATTLE_SCRIPT_OP_GRID_WRITE_BYTE_ADVANCE_ROW:
        row = BattleGridWriteByteAdvanceRow(ppCommand, pArgs, row);
        break;
    case BATTLE_SCRIPT_OP_GRID_WRITE_BYTE_REG:
        BattleGridWriteByteReg(ppCommand, pArgs, slot, row);
        break;
    case BATTLE_SCRIPT_OP_GRID_COPY_ROW:
        BattleGridCopyRow(ppCommand, pArgs);
        break;
    case BATTLE_SCRIPT_OP_BYTE_REG_SET_IMM:
        BattleByteRegSetImm(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_WORD_REG_SET_IMM:
        BattleWordRegSetImm(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_DWORD_REG_SET_IMM:
        BattleDwordRegSetImm(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_WORD_TABLE_STORE_IMM:
        BattleWordTableStoreImm(ppCommand);
        break;
    case BATTLE_SCRIPT_OP_BYTE_REG_ADD_IMM_CLAMP:
        BattleByteRegAddImmClamp(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_BYTE_REG_SUB_IMM_CLAMP:
        BattleByteRegSubImmClamp(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_BYTE_REG_MUL_IMM_CLAMP:
        BattleByteRegMulImmClamp(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_BYTE_REG_DIV_IMM:
        BattleByteRegDivImm(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_BYTE_REG_MOD_IMM:
        BattleByteRegModImm(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_BYTE_REG_AND_IMM:
        BattleByteRegAndImm(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_BYTE_REG_OR_IMM:
        BattleByteRegOrImm(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_BYTE_REG_XOR_IMM:
        BattleByteRegXorImm(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_WORD_REG_ADD_IMM_CLAMP:
        BattleWordRegAddImmClamp(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_WORD_REG_SUB_IMM_CLAMP:
        BattleWordRegSubImmClamp(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_WORD_REG_MUL_IMM_CLAMP:
        BattleWordRegMulImmClamp(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_WORD_REG_DIV_IMM:
        BattleWordRegDivImm(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_WORD_REG_MOD_IMM:
        BattleWordRegModImm(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_WORD_REG_AND_IMM:
        BattleWordRegAndImm(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_WORD_REG_OR_IMM:
        BattleWordRegOrImm(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_WORD_REG_XOR_IMM:
        BattleWordRegXorImm(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_BYTE_REG_ADD_CLAMP:
        BattleByteRegAddClamp(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_BYTE_REG_SUB_CLAMP:
        BattleByteRegSubClamp(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_BYTE_REG_MUL_CLAMP:
        BattleByteRegMulClamp(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_BYTE_REG_DIV:
        BattleByteRegDiv(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_BYTE_REG_MOD:
        BattleByteRegMod(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_BYTE_REG_AND:
        BattleByteRegAnd(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_BYTE_REG_OR:
        BattleByteRegOr(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_BYTE_REG_XOR:
        BattleByteRegXor(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_WORD_REG_ADD_CLAMP:
        BattleWordRegAddClamp(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_WORD_REG_SUB_CLAMP:
        BattleWordRegSubClamp(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_WORD_REG_MUL_CLAMP:
        BattleWordRegMulClamp(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_WORD_REG_DIV:
        BattleWordRegDiv(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_WORD_REG_MOD:
        BattleWordRegMod(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_WORD_REG_AND:
        BattleWordRegAnd(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_WORD_REG_OR:
        BattleWordRegOr(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_WORD_REG_XOR:
        BattleWordRegXor(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_SLOT_SET_BYTE_FIELD:
        BattleSlotSetByteField(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_SLOT_SET_WORD_FIELD:
        BattleSlotSetWordField(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_BYTE_REG_SET_FROM_MATCHED_SLOT:
        BattleByteRegSetFromMatchedSlot(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_BYTE_REG_COPY_TO_MATCHED_SLOT:
        row = BattleByteRegCopyToMatchedSlot(ppCommand, slot, row);
        break;
    case BATTLE_SCRIPT_OP_WORD_REG_COPY_FROM_MATCHED_SLOT:
        BattleWordRegCopyFromMatchedSlot(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_WORD_REG_COPY_TO_MATCHED_SLOT:
        row = BattleWordRegCopyToMatchedSlot(ppCommand, slot, row);
        break;
    case BATTLE_SCRIPT_OP_DWORD_REG_SET_FROM_GEAR_HP_OR_GOLD:
        BattleDwordRegSetFromGearHpOrGold(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_SLOT_STORE_GEAR_HP_FROM_DWORD_REG:
        row = BattleSlotStoreGearHpFromDwordReg(ppCommand, slot, row);
        break;
    case BATTLE_SCRIPT_OP_WORD_TABLE_LOAD_REG:
        BattleWordTableLoadReg(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_WORD_TABLE_STORE_REG:
        BattleWordTableStoreReg(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_BYTE_REG_SET_REG:
        BattleByteRegSetReg(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_WORD_REG_SET_REG:
        BattleWordRegSetReg(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_DWORD_REG_SET_REG:
        BattleDwordRegSetReg(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_WORD_REG_SET_FROM_BYTE_REG:
        BattleWordRegSetFromByteReg(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_DWORD_REG_SET_FROM_WORD_REG:
        BattleDwordRegSetFromWordReg(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_CLEAR_BYTE_REGS:
        BattleClearByteRegs(slot);
        break;
    case BATTLE_SCRIPT_OP_CLEAR_WORD_REGS:
        BattleClearWordRegs(slot);
        break;
    case BATTLE_SCRIPT_OP_SLOT_STORE_WORD0:
        BattleSlotStoreWord0(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_SLOT_STORE_WORD7_A:
        BattleSlotStoreWord7A(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_SLOT_STORE_WORD_HIGH_BYTES:
        BattleSlotStoreWordHighBytes(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_SLOT_STORE_WORD_LOW_BYTES:
        BattleSlotStoreWordLowBytes(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_STORE_COMMAND_BYTES:
        BattleStoreCommandBytes(ppCommand, pArgs, row);
        break;
    case BATTLE_SCRIPT_OP_BYTE_REG_SET_RANDOM:
        BattleByteRegSetRandom(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_WORD_REG_SET_RANDOM_RANGE:
        BattleWordRegSetRandomRange(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_PICK_PARTY_SLOT_ON_FOOT:
        BattlePickPartySlotOnFoot(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_PICK_PARTY_SLOT_ON_FOOT_IN_SAME_AREA:
        BattlePickPartySlotOnFootInSameArea(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_PICK_ACTOR_SLOT_ON_FOOT_IN_SAME_AREA:
        BattlePickActorSlotOnFootInSameArea(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_PICK_PARTY_SLOT_ON_FOOT_IN_OTHER_AREA:
        BattlePickPartySlotOnFootInOtherArea(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_PICK_ACTOR_SLOT_ON_FOOT_IN_OTHER_AREA:
        BattlePickActorSlotOnFootInOtherArea(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_PICK_PARTY_SLOT_BY_LOWEST_COUNTDOWN:
        BattlePickPartySlotByLowestCountdown(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_PICK_OTHER_ACTOR_SLOT_BY_LOWEST_COUNTDOWN:
        BattlePickOtherActorSlotByLowestCountdown(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_PICK_PARTY_SLOT_BY_LOWEST_HP:
        BattlePickPartySlotByLowestHp(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_PICK_ACTOR_SLOT_BY_LOWEST_HP:
        BattlePickActorSlotByLowestHp(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_PICK_PARTY_SLOT_IN_GEAR_IN_SAME_AREA:
        BattlePickPartySlotInGearInSameArea(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_PICK_PARTY_SLOT_IN_GEAR:
        BattlePickPartySlotInGear(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_PICK_ACTOR_SLOT_IN_GEAR:
        BattlePickActorSlotInGear(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_STORE_PARTY_SLOT_IN_AREA_COUNT:
        BattleStorePartySlotInAreaCount(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_STORE_ACTOR_SLOT_IN_AREA_COUNT:
        BattleStoreActorSlotInAreaCount(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_BYTE_REG_SET_FROM_AREA_PAIR:
        BattleByteRegSetFromAreaPair(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_STORE_PARTY_SLOT_SAME_AREA_COUNT:
        BattleStorePartySlotSameAreaCount(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_STORE_ACTOR_SLOT_SAME_AREA_COUNT:
        BattleStoreActorSlotSameAreaCount(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_STORE_COMMAND_USE_COUNT:
        BattleStoreCommandUseCount(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_GRID_WRITE_WORD_REG:
        BattleGridWriteWordReg(ppCommand, pArgs, slot, row);
        break;
    case BATTLE_SCRIPT_OP_STORE_GOLD_WORD32:
        BattleStoreGoldWord32(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_PICK_SLOT_BY_CHARACTER_ID:
        BattlePickSlotByCharacterId(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_DWORD_REG_SET_SLOT_STATE:
        BattleDwordRegSetSlotState(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_PICK_ACTOR_SLOT_WITH_FLAG80:
        BattlePickActorSlotWithFlag80(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_PICK_PARTY_SLOT_WITH_EFFECT8000:
        BattlePickPartySlotWithEffect8000(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_STORE_CHAR_SLOT_FLAGS_C000_CLEAR_COUNT:
        BattleStoreCharSlotFlagsC000ClearCount(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_STORE_ACTOR_SLOT_FLAGS_C000_CLEAR_COUNT:
        BattleStoreActorSlotFlagsC000ClearCount(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_PICK_PARTY_SLOT_BY_LOWEST_GEAR_HP:
        BattlePickPartySlotByLowestGearHp(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_PICK_ACTOR_SLOT_BY_LOWEST_HP_IN_GEAR:
        BattlePickActorSlotByLowestHpInGear(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_PICK_PARTY_SLOT_BY_WORD_VAR_BITS:
        BattlePickPartySlotByWordVarBits(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_PICK_ACTOR_SLOT_BY_WORD_VAR_BITS:
        BattlePickActorSlotByWordVarBits(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_PICK_PARTY_SLOT_BY_WORD_VAR_BITS_IN_GEAR:
        BattlePickPartySlotByWordVarBitsInGear(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_PICK_ACTOR_SLOT_BY_WORD_VAR_BITS_IN_GEAR:
        BattlePickActorSlotByWordVarBitsInGear(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_PICK_PARTY_SLOT_BY_WORD_VAR_BITS_INCLUDING_EFFECT20:
        BattlePickPartySlotByWordVarBitsIncludingEffect20(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_PICK_PARTY_SLOT_BY_WORD_VAR_BITS_IN_GEAR_INCLUDING_EFFECT20:
        BattlePickPartySlotByWordVarBitsInGearIncludingEffect20(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OPCODE_MARKER: // no handler: it only marks the script (BattleScriptRunReaction)
        break;
    case BATTLE_SCRIPT_OP_SET_ACTOR_SLOT_FLAGS_AND_AREA:
        BattleSetActorSlotFlagsAndArea(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_WORD_REG_SET_SLOT_BIT_MASK:
        BattleWordRegSetSlotBitMask(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_STORE_PARTY_SLOT_LIVE_MASK:
        BattleStorePartySlotLiveMask(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_STORE_ACTOR_SLOT_LIVE_MASK:
        BattleStoreActorSlotLiveMask(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_STORE_PARTY_SLOT_SAME_AREA_MASK:
        BattleStorePartySlotSameAreaMask(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_STORE_ACTOR_SLOT_SAME_AREA_MASK:
        BattleStoreActorSlotSameAreaMask(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_CLEAR_SLOT_AMOUNT_SET_STATE4:
        BattleClearSlotAmountSetState4(slot);
        break;
    case BATTLE_SCRIPT_OP_DWORD_REG_ADD:
        BattleDwordRegAdd(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_DWORD_REG_SUB:
        BattleDwordRegSub(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_DWORD_REG_MUL_IMM:
        BattleDwordRegMulImm(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_DWORD_REG_DIV_IMM:
        BattleDwordRegDivImm(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_WRITE_WORK_BUFFER_WORD:
        BattleWriteWorkBufferWord(ppCommand);
        break;
    case BATTLE_SCRIPT_OP_SET_PARTY_COMMAND_DISABLED:
        BattleSetPartyCommandDisabled(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_AREA_PAIR_VALUE_STORE_IMM:
        BattleAreaPairValueStoreImm(ppCommand);
        break;
    case BATTLE_SCRIPT_OP_SET_FORCED_TURN_SLOT:
        BattleSetForcedTurnSlot(ppCommand, slot);
        break;
    case BATTLE_SCRIPT_OP_RESET_COUNTDOWNS:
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
        case BATTLE_SCRIPT_COND_ALWAYS:
        case BATTLE_SCRIPT_COND_ALWAYS_9A:
            result = 1;
            break;
        case BATTLE_SCRIPT_COND_OR:
            isOr = 1;
            break;
        case BATTLE_SCRIPT_COND_BYTE_REG_EQ_IMM:
            result = BattleByteRegEqImm(pCursor, slot);
            break;
        case BATTLE_SCRIPT_COND_WORD_REG_EQ_IMM:
            result = BattleWordRegEqImm(pCursor, slot);
            break;
        case BATTLE_SCRIPT_COND_BYTE_REG_LE_IMM:
            result = BattleByteRegLeImm(pCursor, slot);
            break;
        case BATTLE_SCRIPT_COND_WORD_REG_LE_IMM:
            result = BattleWordRegLeImm(pCursor, slot);
            break;
        case BATTLE_SCRIPT_COND_BYTE_REG_GE_IMM:
            result = BattleByteRegGeImm(pCursor, slot);
            break;
        case BATTLE_SCRIPT_COND_WORD_REG_GE_IMM:
            result = BattleWordRegGeImm(pCursor, slot);
            break;
        case BATTLE_SCRIPT_COND_BYTE_REG_EQ_REG:
            result = BattleByteRegEqReg(pCursor, slot);
            break;
        case BATTLE_SCRIPT_COND_WORD_REG_EQ_REG:
            result = BattleWordRegEqReg(pCursor, slot);
            break;
        case BATTLE_SCRIPT_COND_BYTE_REG_LE_REG:
            result = BattleByteRegLeReg(pCursor, slot);
            break;
        case BATTLE_SCRIPT_COND_WORD_REG_LE_REG:
            result = BattleWordRegLeReg(pCursor, slot);
            break;
        case BATTLE_SCRIPT_COND_BYTE_REG_TEST_IMM:
            result = BattleByteRegTestImm(pCursor, slot);
            break;
        case BATTLE_SCRIPT_COND_WORD_REG_TEST_IMM:
            result = BattleWordRegTestImm(pCursor, slot);
            break;
        case BATTLE_SCRIPT_COND_BYTE_REG_TEST_REG:
            result = BattleByteRegTestReg(pCursor, slot);
            break;
        case BATTLE_SCRIPT_COND_WORD_REG_TEST_REG:
            result = BattleWordRegTestReg(pCursor, slot);
            break;
        case BATTLE_SCRIPT_COND_BYTE_REG_NE_IMM:
            result = BattleByteRegNeImm(pCursor, slot);
            break;
        case BATTLE_SCRIPT_COND_WORD_REG_NE_IMM:
            result = BattleWordRegNeImm(pCursor, slot);
            break;
        case BATTLE_SCRIPT_COND_BYTE_REG_NE_REG:
            result = BattleByteRegNeReg(pCursor, slot);
            break;
        case BATTLE_SCRIPT_COND_WORD_REG_NE_REG:
            result = BattleWordRegNeReg(pCursor, slot);
            break;
        case BATTLE_SCRIPT_COND_DWORD_REG_EQ_REG:
            result = BattleDwordRegEqReg(pCursor, slot);
            break;
        case BATTLE_SCRIPT_COND_DWORD_REG_LE_REG:
            result = BattleDwordRegLeReg(pCursor, slot);
            break;
        case BATTLE_SCRIPT_COND_TABLE_ENTRY_FLAG8000:
            result = BattleTableEntryFlag8000(pCursor);
            break;
        case BATTLE_SCRIPT_COND_AREA_HAS_NO_USERS:
            result = BattleAreaHasNoUsers(pCursor);
            break;
        case BATTLE_SCRIPT_COND_PARTY_SLOTS01_NOT_LIVING:
            result = BattlePartySlots01NotLiving();
            break;
        case BATTLE_SCRIPT_COND_OTHER_SLOTS_ALL_FLAG80:
            result = BattleOtherSlotsAllFlag80();
            break;
        case BATTLE_SCRIPT_COND_ACTOR_SLOT_HAS_FLAG80:
            result = BattleActorSlotHasFlag80(slot);
            break;
        }
        BattleScriptCursorSkipWord(pCursor);
        if (!isOr) {
            break;
        }
        anyTrue |= result;
        if ((*pCursor)[0] < BATTLE_SCRIPT_COND_ALWAYS) {
            result = anyTrue;
            break;
        }
    }
    return result;
}

void BattleReleaseEffectSlotIfChar4(u8 slot) {
    if (g_BattleWorkBlock.characterIds[slot] == CHARACTER_ID_BILLY && g_BattleDisplayState->effectSlotActive != 0) {
        BattleFreeSlotBuffers(0);
        BattleFreePacketPrimitives();
        g_BattleDisplayState->effectSlotActive = 0;
    }
}
