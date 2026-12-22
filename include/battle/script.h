#ifndef _XENO_BATTLE_SCRIPT_H
#define _XENO_BATTLE_SCRIPT_H

#include "common.h"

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

extern u8 g_BattleNonPartySlotStates[];

#endif
