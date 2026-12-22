#ifndef _XENO_BATTLE_SCRIPT_H
#define _XENO_BATTLE_SCRIPT_H

#include "common.h"

// One command a slot's script queues (g_BattleCommandArgs), which the script fills a byte at a time
// and BattleDispatchCommandRecords walks.
#define BATTLE_COMMAND_ARG_COUNT 32
typedef struct {
    /* 0x0 */ u8 opcode;
    /* 0x1 */ u8 index; // the action slot to begin, or the variable a variable opcode works on
    /* 0x2 */ u8 actionParam;
    /* 0x3 */ u8 messageStringId; // 0 = no message
    /* 0x4 */ u8 value; // byte operand, or the low byte of a word operand
    /* 0x5 */ u8 valueHigh;
    /* 0x6 */ u16 slotMask;
} BattleCommandArg; // Size: 0x8

// The script flags of one non-party slot (slot number less MAX_PARTY_MEMBERS).
typedef struct {
    /* 0x0 */ u8 hasScanScript; // the script at BattleSlotRegs.pScanCursor is to be run
    /* 0x1 */ u8 hasRunScript;  // and the one at pRunCursor
    /* 0x2 */ u8 targeted;      // the current action's slot mask includes the slot
    /* 0x3 */ u8 removed;       // set by BattleQueueCommandF9: the slot no longer counts as active
} BattleSlotScriptFlags; // Size: 0x4

// Who stands in one area: indexed by the area plus 0 for party members on foot, 8 for enemies on
// foot, 0x10 for party gears and 0x18 for enemy gears.
typedef struct {
    /* 0x0 */ u8 users;
    /* 0x1 */ u8 spots; // mask of taken spots
    /* 0x2 */ u8 unk2[2];
} BattleAreaOccupancy; // Size: 0x4

extern BattleCommandArg g_BattleCommandArgs[BATTLE_COMMAND_ARG_COUNT];
extern BattleSlotScriptFlags g_BattleSlotScriptFlags[];
extern BattleAreaOccupancy g_BattleAreaOccupancy[];

// The battle AI script interpreter's helpers (misc4-10).
// Declarations two or more units agree on; a unit whose own declaration differs keeps it.

extern void BattleRunActorCommands(u8 actorSlot);
extern void BattleSetSlotRegistersFromActor(u8 actorSlot, u8 targetSlot);
extern void BattleScriptCursorSkipWord(u8** pCursor);
extern s32 BattleScriptRunReaction(u8 actorSlot);
extern void BattleScriptRunTargetedSlotScripts(void);

extern void BattleShowTextSlot(u8 slot);
extern void BattleHideTextSlot(u8 slot);
extern u8 BattleFindFirstMaskedSlot(u16 slotMask);
extern s32 BattleSlotByteVarGetSet(u8 slot, u8 reg, u8 value, u8 get);
extern s32 BattleSlotWordVarGetSet(u8 slot, u8 reg, u16 value, u8 get);
extern u8 BattleSlotFlagsC002ClearRecordIdle(u8 slot, u8 ignoreFlag20);
extern u8 BattleSlotFlagsC002Clear(u8 slot, u8 ignoreFlag20);
extern u8 BattleSlotFlagsC000ClearRecordIdle(u8 slot);

extern void BattleSlotSetByteField(u8 **ppCommand, u8 slot);
extern void BattleSlotSetWordField(u8 **ppCommand, u8 slot);

extern void BattleClearByteRegs(u8 slot);
extern void BattleClearWordRegs(u8 slot);

extern void BattleByteRegSetFromAreaPair(u8 **ppCommand, u8 slot);

extern void BattleClearSlotAmountSetState4(u8 slot);

extern s32 BattleExecScriptOpcode(u8 **ppCommand, u8 slot, u8 row);
extern s32 BattleScriptEvalCondition(u8 **pCursor, u8 slot);


#endif
