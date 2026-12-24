#ifndef _XENO_BATTLE_COMBAT_H
#define _XENO_BATTLE_COMBAT_H

#include "common.h"

// The battle setup and the combat arithmetic (misc18-20).
// Declarations two or more units agree on; a unit whose own declaration differs keeps it.

extern void BattleApplyScriptConditionTimer(void);
extern void BattleApplyActorConditionTimer(void);
extern void BattleApplyElementAffinity(u16 *pAttack, u16 *pDefense, u8 *pHitResult);
extern void BattleRollWeakenedEther(void);
extern void BattleRollCounterAttack(void);
extern s32 BattleRollHitResult(void);
extern s16 BattleComputeActionAttackValue(void);
extern s16 BattleComputeActionDefenseValue(void);
extern void BattleClearAllSlotStates(void);
extern void BattlePatchInitialPartyStats(void);
extern u16 BattleDecrementSlotConditionTimers(u8 slot);
extern void BattleStoreLastActionInfo(void);

extern void BattleBuildGearActionWork(u8 slot);
extern void BattleSetSlotGuard(u8 slot);
extern void BattleSetEtherRowsTargetParty(u8 slot);
extern void BattleResetSlotEffectWords(u8 slot);
extern void BattleBoostAmountByAllyHp(u16* pAmount);
extern void BattleSetConditionMessage(u8 kind, u16 flag);
extern u8 BattleGetActorActionConditionMask(u8 slot);

extern void BattleRunGearActionRow(void);

extern u8 g_BattleActingSlotIndex;
extern u8 g_BattleCurSlotIndex;
extern u8 g_BattleSlotCharacterIds[]; // BattleTableEntry.characterId of slot 0, one every 0x170 bytes
extern u8 g_BattleAmountThirdFlag;

extern void BattleClearSlotGuard(u8 slot);
extern s32 BattleComputePeriodicLosses(u8 slot, u32* pAmounts);
extern void BattleRollAutoCommand(u8 slot, u8* pInfo, s16* pStatus);

// Chances, in percent, that an amount is halved.
// BattleRollHitResult's outcome, which BattleApplyElementAffinity may turn into a heal.
#define BATTLE_HIT_RESULT_HIT 1
#define BATTLE_HIT_RESULT_GUARDED 2
#define BATTLE_HIT_RESULT_MISS 3
#define BATTLE_HIT_RESULT_HEAL 4
#define BATTLE_HIT_RESULT_COUNTER 5
// ActionRow.chanceSource: whose chance the condition is rolled with.
#define BATTLE_CHANCE_SOURCE_ACTOR 0
#define BATTLE_CHANCE_SOURCE_ROW 1
// ActionRow.amountSource for a drain: what the amount is a share of.
#define BATTLE_AMOUNT_SOURCE_ACTOR_MAX_HP 0
#define BATTLE_AMOUNT_SOURCE_TARGET_MAX_HP 1
#define BATTLE_AMOUNT_SOURCE_ACTOR_MAX_MP 2
#define BATTLE_AMOUNT_SOURCE_TARGET_MAX_MP 3
#define BATTLE_AMOUNT_SOURCE_ALL_BUT_1_HP 5 // all of the target's HP but one point
// The condition kind of BattleTryApplySlotCondition: which activeEffectFlags word the flags join.
#define BATTLE_CONDITION_KIND_FLAGS1 0
#define BATTLE_CONDITION_KIND_FLAGS2 2
#define BATTLE_CONDITION_KIND_FLAGS3 5
#define BATTLE_CONDITION_KIND_FLAGS4 7
#define BATTLE_CONDITION_KIND_FLAGS7 9
// The gear side's condition kinds (BattleTryApplyGearCondition): which state.activeEffectFlags word
// the flags join, then the kinds that do something else with them.
#define BATTLE_GEAR_CONDITION_KIND_FLAGS1 0
#define BATTLE_GEAR_CONDITION_KIND_FLAGS2 1
#define BATTLE_GEAR_CONDITION_KIND_FLAGS3 3
#define BATTLE_GEAR_CONDITION_KIND_CLEAR_FLAGS3 0xA
#define BATTLE_GEAR_CONDITION_KIND_DEFENSE_PENALTY 0xB // flags is the percent added
#define BATTLE_GEAR_CONDITION_KIND_HP_SHARE_DAMAGE 0xC // hp / flags
#define BATTLE_GEAR_CONDITION_KIND_ALL_BUT_1_HP 0xD
#define BATTLE_GEAR_CONDITION_KIND_CLEAR_EFFECTS 0xE
// An item or cure row's conditionKind bits: which of those words it clears.
#define BATTLE_CONDITION_CLEAR_FLAGS1 0x80
#define BATTLE_CONDITION_CLEAR_FLAGS2 0x40
#define BATTLE_CONDITION_CLEAR_FLAGS3 0x20
#define BATTLE_CONDITION_CLEAR_FLAGS4 0x10
#define BATTLE_CONDITION_CLEAR_FLAGS7 0x8

#define BATTLE_AMOUNT_HALVE_CHANCE_PERCENT 60
#define BATTLE_AMOUNT_HALVE_CHANCE_PERCENT_CHARACTER_0 80

extern s32 BattleApplyAccessoryResistance(s32 amount);
extern u16 BattleComputeGearAttackValue(void);
extern u16 BattleComputeGearDefenseValue(void);
extern void BattleDecrementGearConditionTimers(BattleTableEntry *pState, BattleTableEntry *pEntry, u8 *pTimers);
extern void BattleResolveGearSlotActionState(void);
extern void BattleSelectRowForTargetOnFoot(void);
extern void BattleSetGearConditionMessage(u8 kind, u16 flag);
extern void BattleSpendAmmo(void);
extern void BattleSpendGearAmmo(void);
extern void BattleStoreLastGearActionInfo(void);
extern void BattleSyncEvadeEffectFromGear(u8 slot);
extern s32 BattleTryEscape(u8 slot);

// The action row handlers (g_BattleActionHandlers, g_BattleRowOpcodeHandlers).
extern void BattleComputeActionAmount(void);
extern void BattleComputeEtherHealAmount(void);
extern void BattleRollDrainAction(void);
extern void BattleRollFormulaDamage(void);
extern void BattleRollAndClearTargetConditions(void);
extern void BattleComputeReviveAmount(void);
extern void BattleComputeGearHealAmount(void);
extern void BattleComputeGearActionAmount(void);
extern void BattleApplyGearRowCondition(void);
extern void BattleClearDefensePenalty(void);
extern void BattleComputeGearAccessoryHealAmount(void);
extern void BattleComputeGearRowHealAmount(void);
extern void BattleStartTargetHyperMode(void);
extern void BattleComputeFuelLossAmount(void);
extern void BattleComputeFuelGainAmount(void);
extern void BattleClearGearConditions(void);
extern void BattleComputeGearRowEtherHealAmount(void);

#endif
