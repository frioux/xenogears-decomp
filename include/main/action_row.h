#ifndef _XENO_ACTION_ROW_H
#define _XENO_ACTION_ROW_H

#include "common.h"

// One row of the per-actor action tables: a character's or gear's attacks, ethers and
// commands. The battle work block holds them at +0x1058 (0x5F0 bytes per actor) and +0x2228
// (0x690 bytes per actor), the menu behind MenuDressingRoom.pCharacterSlots[] and pGearBlocks[].
// The row currently in use is pointed to by g_BattleCurrentRow. The fields the battle
// units read by name are the ones named here; +0x14 is read as a byte and +0x27 as an s8.
typedef struct {
    /* 0x00 */ u16 targetFlags; // which slots the row can aim at (BattleSelectTargetCandidates)
    /* 0x02 */ u16 actionParam; // published as the work block's actionParam
    /* 0x04 */ u8 pad04[0x4];
    /* 0x08 */ u16 statusMask; // the attributes accessoryResistances can resist, one bit each
    /* 0x0A */ u16 actionFlags;
    /* 0x0C */ u8 unk0C[0x4];
    /* 0x10 */ u8 weaponSlotFlags; // which weapon slots the row needs a gear part for (character 4, the one with four guns): bit 0x80 extraWeaponIds[0], 0x10 and 0x20 extraWeaponIds[3]
    /* 0x11 */ u8 power; // twentieths for an attack; heals multiply or divide by it as each handler says
    /* 0x12 */ u8 unk12;
    /* 0x13 */ u8 mpCost;     // what selecting or running the row costs: BattleTrySpendSlotMp and misc11's queued-command handler compare it with the slot's mp and subtract it, misc17 draws it as the row's number, and BattleInitPartyStats doubles or halves it for every row of both tables
    /* 0x14 */ u8 chanceBonus; // plus the slot's ether, the percent chance of character 1's ether running at full strength
    /* 0x15 */ u8 hitModifier; // read as s8, added to the attacker's hit in the hit-chance roll
    /* 0x16 */ u8 opcode; // selects the handler from the g_BattleRowOpcodeHandlers table
    /* 0x17 */ u8 comboCost; // what the row costs in the 7-cell combo menu: BattleRunComboMenu reads it per command and subtracts it from g_BattleSlotMenuStatus[slot].storedGauge when the command is picked
    /* 0x18 */ u8 chanceSource; // which field the condition chance is read from
    /* 0x19 */ u8 pad19;
    /* 0x1A */ u8 amountSource; // which stat the condition amount is scaled from
    /* 0x1B */ u8 defenseSource; // which defence the action is resisted by
    /* 0x1C */ u8 chance; // percent, rolled against rand() % 100
    /* 0x1D */ u8 conditionKind; // passed as the kind to BattleSetSlotConditionTimer
    /* 0x1E */ u16 conditionFlags; // passed as its flag word; its bits pick the condition word to clear
    // One bit per kind of row in the game's tables: 0x80 the plain attacks (a character's rows 0-6),
    // 0x40 the combo menu's commands (7-13), 0x20 the stronger attacks after them (14-19), 0x10 ethers
    // (22 on). BattleStoreLastActionInfo hands this and the next three bytes to the target's script;
    // unk21 and unk23 are 0 in the characters' rows.
    /* 0x20 */ u8 kindFlags;
    /* 0x21 */ u8 unk21;
    /* 0x22 */ u8 element; // attack element, low 6 bits; copied from the equipped weapon
    /* 0x23 */ u8 unk23;
    /* 0x24 */ u16 fuelCost; // gear rows: BattleTryUseSlotCommand takes it off state.fuel
    /* 0x26 */ u8 pad26;
    /* 0x27 */ s8 agilityOffset; // subtracted from the slot's agility in the action countdown,
                                 // (agility - it) * 9 (BattleComputeTurnCountdown); at or above it the countdown is a flat 9
} ActionRow; // Size: 0x28

#endif
