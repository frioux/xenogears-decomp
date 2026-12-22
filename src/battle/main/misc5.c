#include "common.h"
#include "psyq/libgpu.h"
#include "battle/actor.h"
#include "battle/menu.h"
#include "battle/script.h"

extern u8 *g_BattleDisplayState;
extern u16 g_BattleWordTable[];
extern u8 g_BattleSlotWordRegs[];
extern u8 g_BattleSlotRows[];

// One 0x60-byte entry of the screen slot table at g_BattleTextSlotRects: the VRAM rect the
// slot's text texture is loaded into, the buffer that texture is rendered into,
// the slot's enable flag and the width the rendered string came out at. Only the
// enable flag, set by BattleShowTextSlot, cleared by BattleHideTextSlot and for every slot by
// src/battle/main/misc1.c's BattleHideAllTextSlots, is touched here; the other
// three are written by misc1.c's BattleRunSlotTurn and misc3.c's BattleQueueCommandFA, which
// reach them through the g_BattleTextSlotRects (+0x0), g_BattleTextSlotBuffers (+0x8) and g_BattleTextSlotWidths
// (+0xE) symbols.
typedef struct {
    /* 0x00 */ RECT rect; // the VRAM rect the slot's text texture is loaded into
    /* 0x08 */ u_long *pBuf; // the slot's text buffer, rendered into then loaded through rect
    /* 0x0C */ u8 palette; // index & 1: picks g_SystemPalette2 over g_SystemPalette1, as the menu records' palette
    /* 0x0D */ u8 enabled;
    /* 0x0E */ u8 textWidth; // what SystemRenderStringEntry returns for the slot's string
    /* 0x0F */ u8 padF;
    /* 0x10 */ POLY_FT4 polys[2]; // the slot's text quads, both set from the pointer misc3.c's BattleInitTextSlotPrims walks
} BattleScreenSlot; // Size: 0x60

// The 0x1C-byte slot records seen from 0x18 before them (the address misc27 keeps
// g_BattleTrailRadius at); only the byte at 0x1B, which is BattleSlotPlace.flags, is read here.
typedef struct {
    /* 0x00 */ u8 unk0[0x18]; // the previous record's tail: this base is 0x18 before the tag
    /* 0x18 */ u8 tag; // the same record tag misc8.c and misc9.c read as BattleSlotRecord.tag
    /* 0x19 */ u8 unk19[0x2];
    /* 0x1B */ u8 flags;
} BattleSlotRecord; // Size: 0x1C

extern BattleScreenSlot g_BattleTextSlotRects[];
extern BattleSlotRecord g_BattleSlotRecordsBefore[] __asm__("g_BattleTrailRadius");
extern BattleSlotRegs g_BattleSlotRegs[];

void BattleShowTextSlot(u8 slot) {
    g_BattleDisplayState[0xB4] = 1;
    g_BattleTextSlotRects[slot].enabled = 1;
}

void BattleHideTextSlot(u8 slot) {
    g_BattleDisplayState[0xB4] = 0;
    g_BattleTextSlotRects[slot].enabled = 0;
}

u8 BattleFindFirstMaskedSlot(u16 slotMask) {
    s32 i;

    for (i = 0; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
        if (BattleMaskHasSlotBit(slotMask, i) != 0) {
            break;
        }
    }
    return i;
}
// Reads or writes byte variable `reg` of slot `slot`: a zero `pRead` stores
// `value` into it, a non-zero one returns its current value.
s32 BattleSlotByteVarGetSet(u8 slot, u8 reg, u8 value, u8 get) {
    u8 *p;
    u8 result;

    switch (reg) {
    case 0:
        p = &g_BattleWorkBlock.slots[slot].weaponSlot0Attack;
        break;
    case 1:
        p = &g_BattleWorkBlock.slots[slot].characterId;
        break;
    case 2:
        p = &g_BattleWorkBlock.slots[slot].state.engineOutput;
        break;
    case 3:
        p = &g_BattleWorkBlock.slots[slot].state.attack;
        break;
    case 4:
        p = &g_BattleWorkBlock.slots[slot].attack;
        break;
    case 5:
        p = &g_BattleWorkBlock.slots[slot].defense;
        break;
    case 6:
        p = &g_BattleWorkBlock.slots[slot].agility;
        break;
    case 7:
        p = &g_BattleWorkBlock.slots[slot].defenseFromAccessories;
        break;
    case 8:
        p = &g_BattleWorkBlock.slots[slot].unk5D;
        break;
    case 9:
        p = &g_BattleWorkBlock.slots[slot].ether;
        break;
    case 10:
        p = &g_BattleWorkBlock.slots[slot].etherDefense;
        break;
    case 11:
        p = &g_BattleWorkBlock.slots[slot].hit;
        break;
    case 12:
        p = &g_BattleWorkBlock.slots[slot].evade;
        break;
    case 13:
        p = &g_BattleWorkBlock.slots[slot].conditionChance;
        break;
    case 14:
        p = &g_BattleWorkBlock.slots[slot].unk61;
        break;
    case 15:
        p = &g_BattleWorkBlock.slots[slot].scriptVars[0];
        break;
    case 16:
        p = &g_BattleWorkBlock.slots[slot].scriptVars[1];
        break;
    case 17:
        p = &g_BattleWorkBlock.slots[slot].scriptVars[2];
        break;
    case 18:
        p = &g_BattleWorkBlock.slots[slot].scriptVars[3];
        break;
    case 19:
        p = &g_BattleWorkBlock.slots[slot].state.agility;
        break;
    case 20:
        p = &g_BattleWorkBlock.slots[slot].state.weaponData[0].attack;
        break;
    case 21:
        p = &g_BattleWorkBlock.slots[slot].state.guardReduction;
        break;
    case 22:
        p = &g_BattleWorkBlock.slots[slot].state.unk9D;
        break;
    case 23:
        p = &g_BattleWorkBlock.slots[slot].state.etherAmplification;
        break;
    }
    if (get == 0) {
        *p = value;
    } else {
        result = *p;
    }
    return result;
}
// The 16-bit half of the variable-register file read/written by BattleSlotByteVarGetSet:
// word variable `reg` of slot `slot`, stored when `get` is zero and returned
// otherwise.
s32 BattleSlotWordVarGetSet(u8 slot, u8 reg, u16 value, u8 get) {
    u16 *p;
    u16 result;

    switch (reg) {
    case 0:
        p = &g_BattleWorkBlock.slots[slot].maxHp;
        break;
    case 1:
        p = &g_BattleWorkBlock.slots[slot].hp;
        break;
    case 2:
        p = &g_BattleWorkBlock.slots[slot].activeEffectFlags1;
        break;
    case 3:
        p = &g_BattleWorkBlock.slots[slot].accessoryEffectFlags1;
        break;
    case 4:
        p = &g_BattleWorkBlock.slots[slot].activeEffectFlags2;
        break;
    case 5:
        p = &g_BattleWorkBlock.slots[slot].accessoryEffectFlags2;
        break;
    case 6:
        p = &g_BattleWorkBlock.slots[slot].activeEffectFlags3;
        break;
    case 7:
        p = &g_BattleWorkBlock.slots[slot].accessoryEffectFlags3;
        break;
    case 8:
        p = &g_BattleWorkBlock.slots[slot].activeEffectFlags4;
        break;
    case 9:
        p = &g_BattleWorkBlock.slots[slot].accessoryEffectFlags4;
        break;
    case 10:
        p = &g_BattleWorkBlock.slots[slot].activeEffectFlags7;
        break;
    case 11:
        p = &g_BattleWorkBlock.slots[slot].accessoryEffectFlags7;
        break;
    case 12:
        p = &g_BattleWorkBlock.slots[slot].state.unk6C;
        break;
    case 13:
        p = &g_BattleWorkBlock.slots[slot].state.baseDefense;
        break;
    case 14:
        p = &g_BattleWorkBlock.slots[slot].state.baseEtherDefense;
        break;
    case 15:
        p = &g_BattleWorkBlock.slots[slot].state.activeEffectFlags1;
        break;
    case 16:
        p = &g_BattleWorkBlock.slots[slot].state.accessoryEffectFlags1;
        break;
    case 17:
        p = &g_BattleWorkBlock.slots[slot].state.activeEffectFlags2;
        break;
    case 18:
        p = &g_BattleWorkBlock.slots[slot].state.accessoryEffectFlags2;
        break;
    case 19:
        p = &g_BattleWorkBlock.slots[slot].state.activeEffectFlags3;
        break;
    case 20:
        p = &g_BattleWorkBlock.slots[slot].state.accessoryEffectFlags3;
        break;
    case 21:
        p = &g_BattleWorkBlock.slots[slot].blockFlags;
        break;
    case 22:
        p = &g_BattleWorkBlock.slots[slot].affinityFlags;
        break;
    case 23:
        p = &g_BattleWorkBlock.slots[slot].element;
        break;
    }
    if (get == 0) {
        *p = value;
    } else {
        result = *p;
    }
    return result;
}
u8 BattleSlotFlagsC002ClearRecordIdle(u8 slot, u8 ignoreFlag20) {
    u8 result = 0;

    if (g_BattleSlotEnabledFlags[slot] != 0 && g_BattleSlotRecordsBefore[slot].flags == 0 &&
        (g_BattleWorkBlock.slots[slot].activeEffectFlags1 & 0xC002) == 0) {
        if (ignoreFlag20 != 0) {
            result = 1;
        } else {
            u32 blocked = g_BattleWorkBlock.slots[slot].activeEffectFlags3 & 0x20;

            result = blocked == 0;
        }
    }
    return result;
}
u8 BattleSlotFlagsC002Clear(u8 slot, u8 ignoreFlag20) {
    u8 result = 0;

    if (g_BattleSlotEnabledFlags[slot] != 0) {
        if ((g_BattleWorkBlock.slots[slot].activeEffectFlags1 & 0xC002) == 0) {
            result = 1;
            if (ignoreFlag20 == 0) {
                u32 blocked = g_BattleWorkBlock.slots[slot].activeEffectFlags3 & 0x20;

                result = blocked == 0;
            }
        }
    }
    return result;
}
u8 BattleSlotFlagsC000ClearRecordIdle(u8 slot) {
    u8 result = 0;

    if (g_BattleSlotEnabledFlags[slot] != 0 && g_BattleSlotRecordsBefore[slot].flags == 0) {
        result = (g_BattleWorkBlock.slots[slot].activeEffectFlags1 & 0xC000) == 0;
    }
    return result;
}
s32 BattleGridWriteOpcodeRow(BattleCommand **pCommand, u8 *pGrid, u8 unused, u8 row) {
    u8 *pRow = (u8 *)(row * 8 + (mem_addr)pGrid);

    pRow[0] = 0x80;
    pRow[1] = (*pCommand)->opcode;
    pRow[2] = (*pCommand)->operand1;
    pRow[3] = (*pCommand)->operand2;
    pRow[4] = (*pCommand)->operand3;
    row++;
    return row;
}
s32 BattleGridWriteByteAdvanceRow(BattleCommand **pCommand, u8 *pGrid, u8 row) {
    BattleCommand *p = *pCommand;

    pGrid[row * 8 + p->operand1] = p->operand2;
    if ((*pCommand)->operand1 == 0) {
        row++;
    }
    return row;
}
void BattleGridWriteByteReg(BattleCommand **pCommand, u8 *pGrid, u8 slot, u8 row) {
    BattleCommand *p = *pCommand;
    s32 index = row * 8 + p->operand1;
    u8 *pRow = g_BattleSlotRegs[slot].byteRegs;

    pGrid[index] = pRow[p->operand2];
}
void BattleGridCopyRow(BattleCommand **pCommand, u8 *pGrid) {
    BattleCommand *p;
    s32 i;

    for (i = 0; i < 8; i++) {
        p = *pCommand;
        pGrid[p->operand2 * 8 + i] = pGrid[p->operand1 * 8 + i];
    }
}
void BattleByteRegSetImm(BattleCommand **pCommand, u8 slot) {
    BattleCommand *p = *pCommand;
    u8 *pRow = g_BattleSlotRegs[slot].byteRegs;

    pRow[p->operand1] = p->operand2;
}
void BattleWordRegSetImm(BattleCommand **pCommand, u8 slot) {
    BattleCommand *p = *pCommand;
    u16 val = p->operand2 | (p->operand3 << 8);
    mem_addr regFileBase;

    // separate assignment: gcc materialises the base before the value loads if it is an initializer
    regFileBase = (mem_addr)g_BattleSlotWordRegs;
    *((u16 *)((p->operand1 << 1) + (slot * 0x40 + regFileBase))) = val;
}
void BattleDwordRegSetImm(BattleCommand **pCommand, u8 slot) {
    BattleCommand *p = *pCommand;
    u32 val = ((p->operand3 << 8) + p->operand2) * 0x10;

    g_BattleSlotRegs[slot].dwordRegs[p->operand1] = val;
}
void BattleWordTableStoreImm(BattleCommand **pCommand) {
    BattleCommand *p = *pCommand;

    g_BattleWordTable[p->operand1] = p->operand2;
}
void BattleByteRegAddImmClamp(BattleCommand **pCommand, u8 slot) {
    BattleCommand *p = *pCommand;
    u8 *pRow = g_BattleSlotRegs[slot].byteRegs;
    s32 v = pRow[p->operand1] + p->operand2;
    u8 res = v;

    if (v >= 0x100) {
        res = 0xFF;
    }
    pRow[p->operand1] = res;
}

// Subtracts operand2 from the slot's byte register operand1, clamping at 0.
void BattleByteRegSubImmClamp(BattleCommand **pCommand, u8 slot) {
    BattleCommand *p = *pCommand;
    u8 *pRow = g_BattleSlotRegs[slot].byteRegs;
    s32 v = pRow[p->operand1] - p->operand2;
    u8 res = v;

    if (v < 0) {
        res = 0;
    }
    pRow[p->operand1] = res;
}
void BattleByteRegMulImmClamp(BattleCommand **pCommand, u8 slot) {
    u8 *pRow = g_BattleSlotRegs[slot].byteRegs;
    BattleCommand *p = *pCommand;
    s16 v = pRow[p->operand1] * p->operand2;

    if (v > 0xFF) {
        v = 0xFF;
    }
    pRow[p->operand1] = v;
}

void BattleByteRegDivImm(BattleCommand **pCommand, u8 slot) {
    BattleCommand *p = *pCommand;
    u8 *pRow = g_BattleSlotRegs[slot].byteRegs;

    pRow[p->operand1] /= p->operand2;
}
void BattleByteRegModImm(BattleCommand **pCommand, u8 slot) {
    BattleCommand *p = *pCommand;
    u8 *pRow = g_BattleSlotRegs[slot].byteRegs;

    pRow[p->operand1] %= p->operand2;
}
void BattleByteRegAndImm(BattleCommand **pCommand, u8 slot) {
    BattleCommand *p = *pCommand;
    u8 *pRow = g_BattleSlotRegs[slot].byteRegs;

    pRow[p->operand1] &= p->operand2;
}
void BattleByteRegOrImm(BattleCommand **pCommand, u8 slot) {
    BattleCommand *p = *pCommand;
    u8 *pRow = g_BattleSlotRegs[slot].byteRegs;

    pRow[p->operand1] |= p->operand2;
}
void BattleByteRegXorImm(BattleCommand **pCommand, u8 slot) {
    BattleCommand *p = *pCommand;
    u8 *pRow = g_BattleSlotRegs[slot].byteRegs;

    pRow[p->operand1] ^= p->operand2;
}
void BattleWordRegAddImmClamp(BattleCommand **pCommand, u8 slot) {
    BattleCommand *pCmd = *pCommand;
    s32 value = g_BattleSlotRegs[slot].wordRegs[pCmd->operand1] + ((pCmd->operand3 << 8) + pCmd->operand2);

    if (value > 0xFFFF) {
        value = 0xFFFF;
    }
    g_BattleSlotRegs[slot].wordRegs[pCmd->operand1] = value;
}
