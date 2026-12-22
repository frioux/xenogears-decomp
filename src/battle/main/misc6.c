#include "common.h"
#include "battle/actor.h"
#include "battle/script.h"

// One slot of the per-slot operator register block at g_BattleSlotRegs (stride 0x40):
// the same register file in 32-, 16- and 8-bit form. g_BattleSlotRows, g_BattleSlotWordRegs and
// g_BattleSlotByteRegs are its +0x10, +0x20 and +0x30 arrays; the handlers below read the
// three operand indexes from the slot's current instruction (BattleCommand) and
// apply the operation to that slot's registers.
typedef struct {
    /* 0x00 */ u8 unk00[0x10];
    /* 0x10 */ u32 dwordRegs[4];
    /* 0x20 */ u16 wordRegs[8];
    /* 0x30 */ u8 byteRegs[0x10];
} BattleOpRegs; // Size: 0x40

extern BattleOpRegs g_BattleSlotRegs[];

// The clamp of an unsigned 16-bit register: the operators that can overflow a word
// register saturate at its largest value before storing.
#define BATTLE_WORD_REG_MAX 0xFFFF

// The immediate in a command's second and third operand bytes, low byte first.
#define BATTLE_COMMAND_IMM16(pCmd) (((pCmd)->operand3 << 8) + (pCmd)->operand2)

void BattleWordRegSubImmClamp(BattleCommand **ppCommand, u8 slot) {
    BattleCommand *pCmd = *ppCommand;
    s32 value = g_BattleSlotRegs[slot].wordRegs[pCmd->operand1] - BATTLE_COMMAND_IMM16(pCmd);

    if (value < 0) {
        value = 0;
    }
    g_BattleSlotRegs[slot].wordRegs[pCmd->operand1] = value;
}
void BattleWordRegMulImmClamp(BattleCommand **ppCommand, u8 slot) {
    BattleCommand *pCmd = *ppCommand;
    s32 value = g_BattleSlotRegs[slot].wordRegs[pCmd->operand1] * BATTLE_COMMAND_IMM16(pCmd);

    if (value > BATTLE_WORD_REG_MAX) {
        value = BATTLE_WORD_REG_MAX;
    }
    g_BattleSlotRegs[slot].wordRegs[pCmd->operand1] = value;
}
void BattleWordRegDivImm(BattleCommand **ppCommand, u8 slot) {
    BattleCommand *pCmd = *ppCommand;

    g_BattleSlotRegs[slot].wordRegs[pCmd->operand1] /= BATTLE_COMMAND_IMM16(pCmd);
}
void BattleWordRegModImm(BattleCommand **ppCommand, u8 slot) {
    BattleCommand *pCmd = *ppCommand;

    g_BattleSlotRegs[slot].wordRegs[pCmd->operand1] %= BATTLE_COMMAND_IMM16(pCmd);
}
void BattleWordRegAndImm(BattleCommand **ppCommand, u8 slot) {
    BattleCommand *pCmd = *ppCommand;

    g_BattleSlotRegs[slot].wordRegs[pCmd->operand1] &= BATTLE_COMMAND_IMM16(pCmd);
}
void BattleWordRegOrImm(BattleCommand **ppCommand, u8 slot) {
    BattleCommand *pCmd = *ppCommand;

    g_BattleSlotRegs[slot].wordRegs[pCmd->operand1] |= BATTLE_COMMAND_IMM16(pCmd);
}
void BattleWordRegXorImm(BattleCommand **ppCommand, u8 slot) {
    BattleCommand *pCmd = *ppCommand;

    g_BattleSlotRegs[slot].wordRegs[pCmd->operand1] ^= BATTLE_COMMAND_IMM16(pCmd);
}
void BattleByteRegAddClamp(BattleCommand **ppCommand, u8 slot) {
    u8 *pRegs = g_BattleSlotRegs[slot].byteRegs;
    BattleCommand *pCmd = *ppCommand;
    s32 value = pRegs[pCmd->operand1] + pRegs[pCmd->operand2];
    u8 result = value;

    if (value > 0xFF) {
        result = 0xFF;
    }
    pRegs[pCmd->operand3] = result;
}
void BattleByteRegSubClamp(BattleCommand **ppCommand, u8 slot) {
    u8 *pRegs = g_BattleSlotRegs[slot].byteRegs;
    BattleCommand *pCmd = *ppCommand;
    s32 value = pRegs[pCmd->operand1] - pRegs[pCmd->operand2];
    u8 result = value;

    if (value < 0) {
        result = 0;
    }
    pRegs[pCmd->operand3] = result;
}
void BattleByteRegMulClamp(BattleCommand **ppCommand, u8 slot) {
    u8 *pRegs = g_BattleSlotRegs[slot].byteRegs;
    BattleCommand *pCmd = *ppCommand;
    s16 value = pRegs[pCmd->operand1] * pRegs[pCmd->operand2];

    if (value > 0xFF) {
        value = 0xFF;
    }
    pRegs[pCmd->operand3] = value;
}
void BattleByteRegDiv(BattleCommand **ppCommand, u8 slot) {
    u8 *pRegs = g_BattleSlotRegs[slot].byteRegs;
    BattleCommand *pCmd = *ppCommand;

    pRegs[pCmd->operand3] = pRegs[pCmd->operand1] / pRegs[pCmd->operand2];
}
void BattleByteRegMod(BattleCommand **ppCommand, u8 slot) {
    u8 *pRegs = g_BattleSlotRegs[slot].byteRegs;
    BattleCommand *pCmd = *ppCommand;

    pRegs[pCmd->operand3] = pRegs[pCmd->operand1] % pRegs[pCmd->operand2];
}
void BattleByteRegAnd(BattleCommand **ppCommand, u8 slot) {
    u8 *pRegs = g_BattleSlotRegs[slot].byteRegs;
    BattleCommand *pCmd = *ppCommand;

    pRegs[pCmd->operand3] = pRegs[pCmd->operand1] & pRegs[pCmd->operand2];
}
void BattleByteRegOr(BattleCommand **ppCommand, u8 slot) {
    u8 *pRegs = g_BattleSlotRegs[slot].byteRegs;
    BattleCommand *pCmd = *ppCommand;

    pRegs[pCmd->operand3] = pRegs[pCmd->operand1] | pRegs[pCmd->operand2];
}
void BattleByteRegXor(BattleCommand **ppCommand, u8 slot) {
    u8 *pRegs = g_BattleSlotRegs[slot].byteRegs;
    BattleCommand *pCmd = *ppCommand;

    pRegs[pCmd->operand3] = pRegs[pCmd->operand1] ^ pRegs[pCmd->operand2];
}
void BattleWordRegAddClamp(BattleCommand **ppCommand, u8 slot) {
    u16 *pRegs = g_BattleSlotRegs[slot].wordRegs;
    BattleCommand *pCmd = *ppCommand;
    s32 value = pRegs[pCmd->operand1] + pRegs[pCmd->operand2];

    if (value > 0xFFFF) {
        value = 0xFFFF;
    }
    pRegs[pCmd->operand3] = value;
}
void BattleWordRegSubClamp(BattleCommand **ppCommand, u8 slot) {
    u16 *pRegs = g_BattleSlotRegs[slot].wordRegs;
    BattleCommand *pCmd = *ppCommand;
    s32 value = pRegs[pCmd->operand1] - pRegs[pCmd->operand2];

    if (value < 0) {
        value = 0;
    }
    pRegs[pCmd->operand3] = value;
}
void BattleWordRegMulClamp(BattleCommand **ppCommand, u8 slot) {
    u16 *pRegs = g_BattleSlotRegs[slot].wordRegs;
    BattleCommand *pCmd = *ppCommand;
    s32 value = pRegs[pCmd->operand1] * pRegs[pCmd->operand2];

    if (value > 0xFFFF) {
        value = 0xFFFF;
    }
    pRegs[pCmd->operand3] = value;
}
void BattleWordRegDiv(BattleCommand **ppCommand, u8 slot) {
    u16 *pRegs = g_BattleSlotRegs[slot].wordRegs;
    BattleCommand *pCmd = *ppCommand;

    pRegs[pCmd->operand3] = pRegs[pCmd->operand1] / pRegs[pCmd->operand2];
}
void BattleWordRegMod(BattleCommand **ppCommand, u8 slot) {
    u16 *pRegs = g_BattleSlotRegs[slot].wordRegs;
    BattleCommand *pCmd = *ppCommand;

    pRegs[pCmd->operand3] = pRegs[pCmd->operand1] % pRegs[pCmd->operand2];
}
void BattleWordRegAnd(BattleCommand **ppCommand, u8 slot) {
    BattleCommand *pCmd = *ppCommand;

    g_BattleSlotRegs[slot].wordRegs[pCmd->operand3] =
        g_BattleSlotRegs[slot].wordRegs[pCmd->operand1] & g_BattleSlotRegs[slot].wordRegs[pCmd->operand2];
}

void BattleWordRegOr(BattleCommand **ppCommand, u8 slot) {
    BattleCommand *pCmd = *ppCommand;

    g_BattleSlotRegs[slot].wordRegs[pCmd->operand3] =
        g_BattleSlotRegs[slot].wordRegs[pCmd->operand1] | g_BattleSlotRegs[slot].wordRegs[pCmd->operand2];
}

void BattleWordRegXor(BattleCommand **ppCommand, u8 slot) {
    BattleCommand *pCmd = *ppCommand;

    g_BattleSlotRegs[slot].wordRegs[pCmd->operand3] =
        g_BattleSlotRegs[slot].wordRegs[pCmd->operand1] ^ g_BattleSlotRegs[slot].wordRegs[pCmd->operand2];
}

void BattleSlotSetByteField(u8 **ppCommand, u8 slot) {
    u8 *pArgs = *ppCommand;

    BattleSlotByteVarGetSet((u8)(slot + 3), pArgs[1], pArgs[2], 0);
}
void BattleSlotSetWordField(u8 **ppCommand, u8 slot) {
    u8 *pArgs = *ppCommand;

    BattleSlotWordVarGetSet((u8)(slot + 3), pArgs[1], pArgs[2] | (pArgs[3] << 8), 0);
}
