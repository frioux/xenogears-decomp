#ifndef _XENO_BATTLE_SCRIPT_H
#define _XENO_BATTLE_SCRIPT_H

#include "common.h"
#include "battle/actor.h"

// One command a slot's script queues (g_BattleCommandArgs), which the script fills a byte at a time
// and BattleDispatchCommandRecords walks.
#define BATTLE_COMMAND_ARG_COUNT 32
// Script bytes from this up are conditions rather than opcodes.
#define BATTLE_SCRIPT_COND_ALWAYS 0x80
// The opcode a reaction script is searched for.
#define BATTLE_SCRIPT_OPCODE_MARKER 0x62
typedef struct {
    /* 0x0 */ u8 opcode;
    /* 0x1 */ u8 index; // the action slot to begin, or the variable a variable opcode works on
    /* 0x2 */ u8 actionParam;
    /* 0x3 */ u8 messageStringId; // 0 = no message
    /* 0x4 */ u8 value; // byte operand, or the low byte of a word operand
    /* 0x5 */ u8 valueHigh;
    /* 0x6 */ u16 slotMask;
} BattleCommandArg; // Size: 0x8

// BattleCommandArg.opcode values, named after the handlers that run them.
#define BATTLE_ARG_OP_END 0x00
#define BATTLE_ARG_OP_BEGIN_ACTION_AND_PATCH_QUEUE_MASK 0x01
#define BATTLE_ARG_OP_QUEUE_COMMAND_FD 0x02
#define BATTLE_ARG_OP_QUEUE_COMMAND_FC 0x03
#define BATTLE_ARG_OP_QUEUE_COMMAND_FROM_RECORD_BYTE 0x04
#define BATTLE_ARG_OP_SET_PENDING_ACTOR_MASK 0x05
#define BATTLE_ARG_OP_QUEUE_COMMAND_F9 0x06
#define BATTLE_ARG_OP_QUEUE_COMMAND_FB 0x07
#define BATTLE_ARG_OP_APPLY_COMMAND_BYTE_VAR 0x08
#define BATTLE_ARG_OP_ADD_COMMAND_BYTE_VAR 0x09
#define BATTLE_ARG_OP_APPLY_COMMAND_WORD_VAR 0x0A
#define BATTLE_ARG_OP_ADD_COMMAND_WORD_VAR 0x0B
#define BATTLE_ARG_OP_QUEUE_COMMAND_FA 0x0C
#define BATTLE_ARG_OP_QUEUE_COMMAND_F4 0x0D
#define BATTLE_ARG_OP_QUEUE_COMMAND_F7 0x0E
#define BATTLE_ARG_OP_QUEUE_COMMAND_F6 0x0F
#define BATTLE_ARG_OP_QUEUE_COMMAND_F8 0x10
// No handler: BattleDispatchCommandRecords stops in BattlePrintLanguageErrorLoop.
#define BATTLE_ARG_OP_LANGUAGE_ERROR 0x20

// Where the script's byte and word register operators clamp.
#define BATTLE_BYTE_REG_MAX 0xFF
#define BATTLE_WORD_REG_MAX 0xFFFF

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

// The command handlers BattleExecScriptOpcode and BattleScriptEvalCondition dispatch to.
extern void BattleAreaPairValueStoreImm(BattleCommand **ppCmd);
extern void BattleByteRegAddClamp(BattleCommand **ppCommand, u8 slot);
extern void BattleByteRegAddImmClamp(BattleCommand **pCommand, u8 slot);
extern void BattleByteRegAnd(BattleCommand **ppCommand, u8 slot);
extern void BattleByteRegAndImm(BattleCommand **pCommand, u8 slot);
extern s32 BattleByteRegCopyToMatchedSlot(BattleCommand **ppCommand, u8 slot, u8 row);
extern void BattleByteRegDiv(BattleCommand **ppCommand, u8 slot);
extern void BattleByteRegDivImm(BattleCommand **pCommand, u8 slot);
extern s32 BattleByteRegEqImm(BattleCommand **ppCmd, u8 slot);
extern s32 BattleByteRegLeImm(BattleCommand **ppCmd, u8 slot);
extern void BattleByteRegMod(BattleCommand **ppCommand, u8 slot);
extern void BattleByteRegModImm(BattleCommand **pCommand, u8 slot);
extern void BattleByteRegMulClamp(BattleCommand **ppCommand, u8 slot);
extern void BattleByteRegMulImmClamp(BattleCommand **pCommand, u8 slot);
extern void BattleByteRegOr(BattleCommand **ppCommand, u8 slot);
extern void BattleByteRegOrImm(BattleCommand **pCommand, u8 slot);
extern void BattleByteRegSetFromMatchedSlot(BattleCommand **ppCommand, u8 slot);
extern void BattleByteRegSetImm(BattleCommand **pCommand, u8 slot);
extern void BattleByteRegSetRandom(BattleCommand **ppCommand, u8 slot);
extern void BattleByteRegSetReg(BattleCommand **ppCommand, u8 slot);
extern void BattleByteRegSubClamp(BattleCommand **ppCommand, u8 slot);
extern void BattleByteRegSubImmClamp(BattleCommand **pCommand, u8 slot);
extern void BattleByteRegXor(BattleCommand **ppCommand, u8 slot);
extern void BattleByteRegXorImm(BattleCommand **pCommand, u8 slot);
extern void BattleDwordRegAdd(BattleCommand **ppCmd, u8 slot);
extern void BattleDwordRegDivImm(BattleCommand **ppCmd, u8 slot);
extern void BattleDwordRegMulImm(BattleCommand **ppCmd, u8 slot);
extern void BattleDwordRegSetFromGearHpOrGold(BattleCommand **ppCommand, u8 slot);
extern void BattleDwordRegSetFromWordReg(BattleCommand **ppCommand, u8 slot);
extern void BattleDwordRegSetImm(BattleCommand **pCommand, u8 slot);
extern void BattleDwordRegSetReg(BattleCommand **ppCommand, u8 slot);
extern void BattleDwordRegSetSlotState(BattleCommand **ppArgs, u8 row);
extern void BattleDwordRegSub(BattleCommand **ppCmd, u8 slot);
extern void BattleGridCopyRow(BattleCommand **pCommand, u8 *pGrid);
extern s32 BattleGridWriteByteAdvanceRow(BattleCommand **pCommand, u8 *pGrid, u8 row);
extern void BattleGridWriteByteReg(BattleCommand **pCommand, u8 *pGrid, u8 slot, u8 row);
extern s32 BattleGridWriteOpcodeRow(BattleCommand **pCommand, u8 *pGrid, u8 unused, u8 row);
extern void BattleGridWriteWordReg(BattleCommand **ppArgs, u8 *pGrid, u8 slot, u8 row);
extern void BattlePickActorSlotByLowestHp(BattleCommand **ppArgs, u8 row);
extern void BattlePickActorSlotByLowestHpInGear(BattleCommand **ppArgs, u8 row);
extern void BattlePickActorSlotByWordVarBits(BattleCommand **ppCmd, u8 slot);
extern void BattlePickActorSlotByWordVarBitsInGear(BattleCommand **ppCmd, u8 slot);
extern void BattlePickActorSlotInGear(BattleCommand **ppArgs, u8 row);
extern void BattlePickActorSlotOnFootInOtherArea(BattleCommand **ppArgs, u8 row);
extern void BattlePickActorSlotOnFootInSameArea(BattleCommand **ppCommand, u8 actorIndex);
extern void BattlePickActorSlotWithFlag80(BattleCommand **ppArgs, u8 row);
extern void BattlePickOtherActorSlotByLowestCountdown(BattleCommand **ppArgs, u8 row);
extern void BattlePickPartySlotByLowestCountdown(BattleCommand **ppArgs, u8 row);
extern void BattlePickPartySlotByLowestGearHp(BattleCommand **ppArgs, u8 row);
extern void BattlePickPartySlotByLowestHp(BattleCommand **ppArgs, u8 row);
extern void BattlePickPartySlotByWordVarBits(BattleCommand **ppCmd, u8 slot);
extern void BattlePickPartySlotByWordVarBitsInGear(BattleCommand **ppCmd, u8 slot);
extern void BattlePickPartySlotByWordVarBitsInGearIncludingEffect20(BattleCommand **ppCmd, u8 slot);
extern void BattlePickPartySlotByWordVarBitsIncludingEffect20(BattleCommand **ppCmd, u8 slot);
extern void BattlePickPartySlotInGear(BattleCommand **ppArgs, u8 row);
extern void BattlePickPartySlotInGearInSameArea(BattleCommand **ppArgs, u8 row);
extern void BattlePickPartySlotOnFoot(BattleCommand **ppCommand, u8 actorIndex);
extern void BattlePickPartySlotOnFootInOtherArea(BattleCommand **ppArgs, u8 row);
extern void BattlePickPartySlotOnFootInSameArea(BattleCommand **ppCommand, u8 actorIndex);
extern void BattlePickPartySlotWithEffect8000(BattleCommand **ppArgs, u8 row);
extern void BattlePickSlotByCharacterId(BattleCommand **ppArgs, u8 row);
extern void BattleResetCountdowns(void);
extern void BattleSetActorSlotFlagsAndArea(BattleCommand **ppCmd, s32 slot);
extern void BattleSetForcedTurnSlot(BattleCommand **ppCmd, u8 slot);
extern s32 BattleSlotStoreGearHpFromDwordReg(BattleCommand **ppCommand, u8 slot, u8 row);
extern void BattleSlotStoreWord0(BattleCommand **ppCommand, u8 slot);
extern void BattleSlotStoreWord7A(BattleCommand **ppCommand, u8 slot);
extern void BattleSlotStoreWordHighBytes(BattleCommand **ppCommand, u8 slot);
extern void BattleSlotStoreWordLowBytes(BattleCommand **ppCommand, u8 slot);
extern void BattleStoreActorSlotFlagsC000ClearCount(BattleCommand **ppArgs, u8 row);
extern void BattleStoreActorSlotInAreaCount(BattleCommand **ppArgs, u8 row);
extern void BattleStoreActorSlotLiveMask(BattleCommand **ppCmd, u8 slot);
extern void BattleStoreActorSlotSameAreaCount(BattleCommand **ppArgs, u8 row);
extern void BattleStoreActorSlotSameAreaMask(BattleCommand **ppCmd, u8 slot);
extern void BattleStoreCharSlotFlagsC000ClearCount(BattleCommand **ppArgs, u8 row);
extern void BattleStoreCommandBytes(BattleCommand **ppCommand, u8 *pArgs, u8 row);
extern void BattleStoreCommandUseCount(BattleCommand **ppArgs, u8 row);
extern void BattleStoreGoldWord32(BattleCommand **ppArgs, u8 row);
extern void BattleStorePartySlotInAreaCount(BattleCommand **ppArgs, u8 row);
extern void BattleStorePartySlotLiveMask(BattleCommand **ppCmd, u8 slot);
extern void BattleStorePartySlotSameAreaCount(BattleCommand **ppArgs, u8 row);
extern void BattleStorePartySlotSameAreaMask(BattleCommand **ppCmd, u8 slot);
extern void BattleWordRegAddClamp(BattleCommand **ppCommand, u8 slot);
extern void BattleWordRegAddImmClamp(BattleCommand **pCommand, u8 slot);
extern void BattleWordRegAnd(BattleCommand **ppCommand, u8 slot);
extern void BattleWordRegAndImm(BattleCommand **ppCommand, u8 slot);
extern void BattleWordRegCopyFromMatchedSlot(BattleCommand **ppCommand, u8 slot);
extern s32 BattleWordRegCopyToMatchedSlot(BattleCommand **ppCommand, u8 slot, u8 row);
extern void BattleWordRegDiv(BattleCommand **ppCommand, u8 slot);
extern void BattleWordRegDivImm(BattleCommand **ppCommand, u8 slot);
extern s32 BattleWordRegEqImm(BattleCommand **ppCmd, u8 slot);
extern void BattleWordRegMod(BattleCommand **ppCommand, u8 slot);
extern void BattleWordRegModImm(BattleCommand **ppCommand, u8 slot);
extern void BattleWordRegMulClamp(BattleCommand **ppCommand, u8 slot);
extern void BattleWordRegMulImmClamp(BattleCommand **ppCommand, u8 slot);
extern void BattleWordRegOr(BattleCommand **ppCommand, u8 slot);
extern void BattleWordRegOrImm(BattleCommand **ppCommand, u8 slot);
extern void BattleWordRegSetFromByteReg(BattleCommand **ppCommand, u8 slot);
extern void BattleWordRegSetImm(BattleCommand **pCommand, u8 slot);
extern void BattleWordRegSetRandomRange(BattleCommand **ppCommand, u8 slot);
extern void BattleWordRegSetReg(BattleCommand **ppCommand, u8 slot);
extern void BattleWordRegSetSlotBitMask(BattleCommand **ppCmd, u8 slot);
extern void BattleWordRegSubClamp(BattleCommand **ppCommand, u8 slot);
extern void BattleWordRegSubImmClamp(BattleCommand **ppCommand, u8 slot);
extern void BattleWordRegXor(BattleCommand **ppCommand, u8 slot);
extern void BattleWordRegXorImm(BattleCommand **ppCommand, u8 slot);
extern void BattleWordTableLoadReg(BattleCommand **ppCommand, u8 slot);
extern void BattleWordTableStoreImm(BattleCommand **pCommand);
extern void BattleWordTableStoreReg(BattleCommand **ppCommand, u8 slot);
extern void BattleWriteWorkBufferWord(BattleCommand **ppCmd);

extern void BattleActorRotateStepZ(BattleActorSprite *pSprite, s8 *pArgs);
extern void BattleActorSnapToTargetAndFace(BattleActorSprite* pSprite, BattleActorSprite* pTarget);
extern void BattleActorStartJumpToTarget(BattleActorSprite* pSprite);
extern void BattleActorUpdateFallMotion(BattleActorSprite* pSprite);
extern void BattleActorUpdateGroundHeightAndTriangle(BattleActorSprite* pSprite);
extern void BattleCollectRowActorsAndLinkTarget(BattleActorSprite *pSprite);
extern void BattleLoadActorArchiveFile(BattleActorSprite *pSprite);
extern void BattleScriptOffsetFrameCluts(BattleActorSprite *pActor, u8 *pArgs);
extern void BattleSetActorTargetFromPathPosition(BattleActorSprite *pSprite);
extern void BattleSteerActorStepTowardTarget(BattleActorSprite *pSprite, u8 *pArgs);
extern void BattleStepActorAlongPath(BattleActorSprite *pActor, BattleActorSprite *pTarget);

// Command ids and row flags of the action rows.
#define BATTLE_COMMAND_NONE 0xFF
#define BATTLE_COMMAND_ID_MARK_SLOTS_DONE 0xF3 // ORs the row's slot mask into g_BattleActorSlotDoneMask
#define BATTLE_COMMAND_ID_ROW_ANIM 0xF4 // plays the row's animation while its stage file loads
#define BATTLE_COMMAND_ID_ROW_ANIM_QUEUE 0xF5 // the same, and queues the pending command to run after
#define BATTLE_COMMAND_ID_FOCUS_CAMERA 0xF6 // hands the row's slot mask to BattleFocusCameraOnSlots
#define BATTLE_COMMAND_ID_ROW_WAIT_TIMER 0xF7 // arms g_BattleCommandRowWaitTimer from the row
#define BATTLE_COMMAND_ID_HIDE_TEXT 0xF8 // BattleHideTextSlot with the row's argument
#define BATTLE_COMMAND_ID_SHOW_TEXT 0xFA // BattleShowTextSlot with the row's argument
#define BATTLE_COMMAND_ID_REMOVE_SLOT 0xF9 // queued by BattleQueueCommandF9 as it marks the slot removed
#define BATTLE_COMMAND_ID_COPY_SLOT 0xFB // the row's actor takes over the slot the argument names
#define BATTLE_COMMAND_ROW_FLAG_QUEUED 0x800

#endif
