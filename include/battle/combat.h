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
#define BATTLE_AMOUNT_HALVE_CHANCE_PERCENT 60
#define BATTLE_AMOUNT_HALVE_CHANCE_PERCENT_CHARACTER_0 80

#endif
