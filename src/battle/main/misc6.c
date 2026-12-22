#include "common.h"
#include "battle/actor.h"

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

void BattleWordRegSubImmClamp(BattleCommand **p, u8 index) {
    BattleCommand *pCmd = *p;
    s32 value = g_BattleSlotRegs[index].wordRegs[pCmd->operand1] - BATTLE_COMMAND_IMM16(pCmd);

    if (value < 0) {
        value = 0;
    }
    g_BattleSlotRegs[index].wordRegs[pCmd->operand1] = value;
}
void BattleWordRegMulImmClamp(BattleCommand **p, u8 index) {
    BattleCommand *pCmd = *p;
    s32 value = g_BattleSlotRegs[index].wordRegs[pCmd->operand1] * BATTLE_COMMAND_IMM16(pCmd);

    if (value > BATTLE_WORD_REG_MAX) {
        value = BATTLE_WORD_REG_MAX;
    }
    g_BattleSlotRegs[index].wordRegs[pCmd->operand1] = value;
}
void BattleWordRegDivImm(BattleCommand **p, u8 index) {
    BattleCommand *pCmd = *p;

    g_BattleSlotRegs[index].wordRegs[pCmd->operand1] /= BATTLE_COMMAND_IMM16(pCmd);
}
void BattleWordRegModImm(BattleCommand **p, u8 index) {
    BattleCommand *pCmd = *p;

    g_BattleSlotRegs[index].wordRegs[pCmd->operand1] %= BATTLE_COMMAND_IMM16(pCmd);
}
void BattleWordRegAndImm(BattleCommand **p, u8 index) {
    BattleCommand *pCmd = *p;

    g_BattleSlotRegs[index].wordRegs[pCmd->operand1] &= BATTLE_COMMAND_IMM16(pCmd);
}
void BattleWordRegOrImm(BattleCommand **p, u8 index) {
    BattleCommand *pCmd = *p;

    g_BattleSlotRegs[index].wordRegs[pCmd->operand1] |= BATTLE_COMMAND_IMM16(pCmd);
}
void BattleWordRegXorImm(BattleCommand **p, u8 index) {
    BattleCommand *pCmd = *p;

    g_BattleSlotRegs[index].wordRegs[pCmd->operand1] ^= BATTLE_COMMAND_IMM16(pCmd);
}
void BattleByteRegAddClamp(BattleCommand **p, u8 index) {
    u8 *pRegs = g_BattleSlotRegs[index].byteRegs;
    BattleCommand *pCmd = *p;
    s32 value = pRegs[pCmd->operand1] + pRegs[pCmd->operand2];
    u8 result = value;

    if (value > 0xFF) {
        result = 0xFF;
    }
    pRegs[pCmd->operand3] = result;
}
void BattleByteRegSubClamp(BattleCommand **p, u8 index) {
    u8 *pRegs = g_BattleSlotRegs[index].byteRegs;
    BattleCommand *pCmd = *p;
    s32 value = pRegs[pCmd->operand1] - pRegs[pCmd->operand2];
    u8 result = value;

    if (value < 0) {
        result = 0;
    }
    pRegs[pCmd->operand3] = result;
}
void BattleByteRegMulClamp(BattleCommand **p, u8 index) {
    u8 *pRegs = g_BattleSlotRegs[index].byteRegs;
    BattleCommand *pCmd = *p;
    s16 value = pRegs[pCmd->operand1] * pRegs[pCmd->operand2];

    if (value > 0xFF) {
        value = 0xFF;
    }
    pRegs[pCmd->operand3] = value;
}
void BattleByteRegDiv(BattleCommand **p, u8 index) {
    u8 *pRegs = g_BattleSlotRegs[index].byteRegs;
    BattleCommand *pCmd = *p;

    pRegs[pCmd->operand3] = pRegs[pCmd->operand1] / pRegs[pCmd->operand2];
}
void BattleByteRegMod(BattleCommand **p, u8 index) {
    u8 *pRegs = g_BattleSlotRegs[index].byteRegs;
    BattleCommand *pCmd = *p;

    pRegs[pCmd->operand3] = pRegs[pCmd->operand1] % pRegs[pCmd->operand2];
}
void BattleByteRegAnd(BattleCommand **p, u8 index) {
    u8 *pRegs = g_BattleSlotRegs[index].byteRegs;
    BattleCommand *pCmd = *p;

    pRegs[pCmd->operand3] = pRegs[pCmd->operand1] & pRegs[pCmd->operand2];
}
void BattleByteRegOr(BattleCommand **p, u8 index) {
    u8 *pRegs = g_BattleSlotRegs[index].byteRegs;
    BattleCommand *pCmd = *p;

    pRegs[pCmd->operand3] = pRegs[pCmd->operand1] | pRegs[pCmd->operand2];
}
void BattleByteRegXor(BattleCommand **p, u8 index) {
    u8 *pRegs = g_BattleSlotRegs[index].byteRegs;
    BattleCommand *pCmd = *p;

    pRegs[pCmd->operand3] = pRegs[pCmd->operand1] ^ pRegs[pCmd->operand2];
}
void BattleWordRegAddClamp(BattleCommand **p, u8 index) {
    u16 *pRegs = g_BattleSlotRegs[index].wordRegs;
    BattleCommand *pCmd = *p;
    s32 value = pRegs[pCmd->operand1] + pRegs[pCmd->operand2];

    if (value > 0xFFFF) {
        value = 0xFFFF;
    }
    pRegs[pCmd->operand3] = value;
}
void BattleWordRegSubClamp(BattleCommand **p, u8 index) {
    u16 *pRegs = g_BattleSlotRegs[index].wordRegs;
    BattleCommand *pCmd = *p;
    s32 value = pRegs[pCmd->operand1] - pRegs[pCmd->operand2];

    if (value < 0) {
        value = 0;
    }
    pRegs[pCmd->operand3] = value;
}
void BattleWordRegMulClamp(BattleCommand **p, u8 index) {
    u16 *pRegs = g_BattleSlotRegs[index].wordRegs;
    BattleCommand *pCmd = *p;
    s32 value = pRegs[pCmd->operand1] * pRegs[pCmd->operand2];

    if (value > 0xFFFF) {
        value = 0xFFFF;
    }
    pRegs[pCmd->operand3] = value;
}
void BattleWordRegDiv(BattleCommand **p, u8 index) {
    u16 *pRegs = g_BattleSlotRegs[index].wordRegs;
    BattleCommand *pCmd = *p;

    pRegs[pCmd->operand3] = pRegs[pCmd->operand1] / pRegs[pCmd->operand2];
}
void BattleWordRegMod(BattleCommand **p, u8 index) {
    u16 *pRegs = g_BattleSlotRegs[index].wordRegs;
    BattleCommand *pCmd = *p;

    pRegs[pCmd->operand3] = pRegs[pCmd->operand1] % pRegs[pCmd->operand2];
}
void BattleWordRegAnd(BattleCommand **p, u8 index) {
    BattleCommand *pCmd = *p;

    g_BattleSlotRegs[index].wordRegs[pCmd->operand3] =
        g_BattleSlotRegs[index].wordRegs[pCmd->operand1] & g_BattleSlotRegs[index].wordRegs[pCmd->operand2];
}

void BattleWordRegOr(BattleCommand **p, u8 index) {
    BattleCommand *pCmd = *p;

    g_BattleSlotRegs[index].wordRegs[pCmd->operand3] =
        g_BattleSlotRegs[index].wordRegs[pCmd->operand1] | g_BattleSlotRegs[index].wordRegs[pCmd->operand2];
}

void BattleWordRegXor(BattleCommand **p, u8 index) {
    BattleCommand *pCmd = *p;

    g_BattleSlotRegs[index].wordRegs[pCmd->operand3] =
        g_BattleSlotRegs[index].wordRegs[pCmd->operand1] ^ g_BattleSlotRegs[index].wordRegs[pCmd->operand2];
}

void BattleSlotSetByteField(u8 **p, u8 index) {
    u8 *pArgs = *p;

    BattleSlotByteVarGetSet((u8)(index + 3), pArgs[1], pArgs[2], 0);
}
void BattleSlotSetWordField(u8 **p, u8 index) {
    u8 *pArgs = *p;

    BattleSlotWordVarGetSet((u8)(index + 3), pArgs[1], pArgs[2] | (pArgs[3] << 8), 0);
}
