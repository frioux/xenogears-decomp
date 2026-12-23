#ifndef _XENO_BATTLE_EVENT_H
#define _XENO_BATTLE_EVENT_H

#include "common.h"
#include "battle/actor.h"
#include "system/animation.h"
#include "system/sprite.h"

// The battle event overlay runs a script of the battle's scripted scenes: up to 16 threads of
// byte code whose state is the head of g_BattlePrimPool. Each instruction handler takes the
// running thread and the instruction, and returns the instruction's length.

// The loaded event data (g_BattleEventData).
typedef struct {
    /* 0x00 */ u8 unk0[0x40];
    /* 0x40 */ u32 threadCount;
} BattleEventData;

extern BattleEventData *g_BattleEventData;

// g_BattleWorkBlock.slots[0].state.flags: the original reaches it as a variable of its own.
extern u8 g_BattleLeaderStateFlags;

// Per actor slot: a move instruction has been started and is being waited for.
extern u8 g_BattleEventMoveStarted[];

// misc1
extern u16 func_801E5768(void *pThread);
extern void func_801E57F8(u8 *pInstruction, u8 count, u8 rawMask, u8 flagged);
extern u8 func_801E5A98(u8 id);

// misc2
extern void func_801E7CD0(s16 wdsIndex, u8 volume);
extern void func_801E7DE4(s32 volume, s32 frames);

extern void BattleSetCameraMode(s32 state);
extern void BattlePostStateStep(SpriteData *pSprite);
extern void BattleFreeActorAnimTask(void *pArg);
extern void BattleActorTickAnimScript(AnimTask *pTask);
extern void BattleActorDrawProjected(AnimTask *pTask);
extern void BattleLoadSoundEffectFilesAndPlay(s32 entryIndex, s32 variant);
extern void BattleSetupGearCommandPanel(s32 slot);
extern void BattleReleaseSpriteColumnWork(s32 slot);
extern s32 BattleCollectMaskedSlotActors(u16 mask, void **pOut, s32 pTarget);
extern s16 BattleAngleToTarget(BattleActorSprite *pSprite);
extern s16 BattleAngleToSprite(BattleActorSprite *pFrom, BattleActorSprite *pTo);
extern void SpriteSetDirection(SpriteData *pSprite, s16 direction);
extern BattleActorSprite *g_BattleActorList[];
extern BattleActor *g_BattleActors[];

// The instruction handlers: misc1, misc2
extern s32 func_801E5C1C(u8 thread);
extern s32 func_801E5CE4(u8 thread, u8 *pInstruction);
extern s32 func_801E5D24(u8 thread, u8 *pInstruction);
extern s32 func_801E5DCC(u8 thread, u8 *pInstruction);
extern s32 func_801E5EF8(u8 thread, u8 *pInstruction);
extern s32 func_801E5F8C(u8 thread, u8 *pInstruction);
extern s32 func_801E6084(u8 thread, u8 *pInstruction);
extern s32 func_801E60E8(u8 thread, u8 *pInstruction);
extern s32 func_801E6118(u8 thread, u8 *pInstruction);
extern s32 func_801E6144(u8 thread, u8 *pInstruction);
extern s32 func_801E61B4(u8 thread, u8 *pInstruction);
extern s32 func_801E6224(u8 thread, u8 *pInstruction);
extern s32 func_801E6294(u8 thread, u8 *pInstruction);
extern s32 func_801E6304(u8 thread, u8 *pInstruction);
extern s32 func_801E633C(u8 thread, u8 *pInstruction);
extern s32 func_801E6374(u8 thread, u8 *pInstruction);
extern s32 func_801E63E4(u8 thread, u8 *pInstruction);
extern s32 func_801E6454(u8 thread, u8 *pInstruction);
extern s32 func_801E64C4(u8 thread, u8 *pInstruction);
extern s32 func_801E6534(u8 thread, u8 *pInstruction);
extern s32 func_801E65A4(u8 thread, u8 *pInstruction);
extern s32 func_801E65FC(u8 thread, u8 *pInstruction);
extern s32 func_801E6660(u8 thread, u8 *pInstruction);
extern s32 func_801E66D8(u8 thread, u8 *pInstruction);
extern s32 func_801E71D4(u8 thread, u8 *pInstruction);
extern s32 func_801E7230(u8 thread, u8 *pInstruction);
extern s32 func_801E7278(u8 thread, u8 *pInstruction);
extern s32 func_801E7314(u8 thread, u8 *pInstruction);
extern s32 func_801E7358(u8 thread, u8 *pInstruction);
extern s32 func_801E736C(u8 thread, u8 *pInstruction);
extern s32 func_801E7380(u8 thread, u8 *pInstruction);
extern s32 func_801E73D4(u8 thread, u8 *pInstruction);
extern s32 func_801E746C(u8 thread, u8 *pInstruction);
extern s32 func_801E748C(u8 thread, u8 *pInstruction);
extern s32 func_801E74A0(u8 thread, u8 *pInstruction);
extern s32 func_801E74E0(u8 thread, u8 *pInstruction);
extern s32 func_801E7700(u8 thread, u8 *pInstruction);
extern s32 func_801E775C(u8 thread, u8 *pInstruction);
extern s32 func_801E7770(u8 thread, u8 *pInstruction);
extern s32 func_801E77E4(u8 thread, u8 *pInstruction);
extern s32 func_801E786C(u8 thread, u8 *pInstruction);
extern s32 func_801E78A8(u8 thread, u8 *pInstruction);
extern s32 func_801E79E0(u8 thread, u8 *pInstruction);
extern s32 func_801E7B58(u8 thread, u8 *pInstruction);
extern s32 func_801E7C0C(u8 thread, u8 *pInstruction);
extern s32 func_801E7914(u8 thread, u8 *pInstruction);
extern s32 func_801E7B08(u8 thread, u8 *pInstruction);
extern s32 func_801E74B8(u8 thread, u8 *pInstruction);
extern s32 func_801E75F0(u8 thread, u8 *pInstruction);
extern s32 func_801E7B2C(u8 thread, u8 *pInstruction);
extern s32 func_801E7424(u8 thread, u8 *pInstruction);
extern s32 func_801E7660(u8 thread, u8 *pInstruction);
extern s32 func_801E7684(u8 thread, u8 *pInstruction);

// misc3
extern s32 BattleEventOpPlayMusic(u8 thread, u8 *pInstruction);
extern s32 BattleEventOpLoadMusicMuted(u8 thread, u8 *pInstruction);
extern s32 BattleEventOpFadeMusicVolume(u8 thread, u8 *pInstruction);
extern s32 BattleEventOpMuteMusic(u8 thread, u8 *pInstruction);
extern s32 BattleEventOpPlaySoundEffect(u8 thread, u8 *pInstruction);
extern s32 BattleEventOpNop(u8 thread, u8 *pInstruction);
extern s32 BattleEventOpStopMusic(u8 thread, u8 *pInstruction);
extern s32 BattleEventOpNop2(u8 thread, u8 *pInstruction);
extern s32 BattleEventOpPutLeaderInGear(u8 thread, u8 *pInstruction);
extern s32 BattleEventOpPlayActorAnimation(u8 thread, u8 *pInstruction);
extern s32 BattleEventOpReplayActorAnimation(u8 thread, u8 *pInstruction);
extern s32 BattleEventOpStopActor(u8 thread, u8 *pInstruction);
extern s32 BattleEventOpClearActorScriptWait(u8 thread, u8 *pInstruction);
extern s32 BattleEventOpRunActorToPoint(u8 thread, u8 *pInstruction);
extern s32 BattleEventOpMoveActorToPoint(u8 thread, u8 *pInstruction);
extern s32 BattleEventOpSetSoundVolume(u8 thread, u8 *pInstruction);
extern s32 BattleEventOpSetupGearPanel(u8 thread, u8 *pInstruction);
extern s32 BattleEventOpReleaseSpriteColumn(u8 thread, u8 *pInstruction);
extern s32 BattleEventOpClearActorCountdowns(u8 thread, u8 *pInstruction);
extern s32 BattleEventOpAttackAnimation(u8 thread, u8 *pInstruction);
extern s32 BattleEventOpRunActorStageAnimation(u8 thread, u8 *pInstruction);
extern s32 BattleEventOpUnloadActorArchive(u8 thread, u8 *pInstruction);
extern s32 BattleEventOpPlaySoundEffectFiles(u8 thread, u8 *pInstruction);
extern void BattleEventRunScripts(s32 arg);
extern void BattleEventActorAnimDone(SpriteData *pSprite);

// misc4
extern void BattleEventPlayActorAnimation(s32 slot, s32 animId);
extern void BattleEventReplayActorAnimation(s32 slot);
extern void BattleEventStopActor(s32 slot);
extern void BattleEventClearActorScriptWait(s32 slot);
extern void BattleEventActorArrived(SpriteData *pSprite);
extern void BattleEventRunActorToPoint(s16 slot, s16 x, s16 y, s16 z);
extern void BattleEventMoveActorToPoint(s16 slot, s16 x, s16 y, s16 z);
extern void BattleEventLoadActorStageFile(s32 slot, s32 stageIndex);
extern void BattleEventRunActorStageAnimation(s32 slot, u8 targetSlot);
extern void BattleEventAimActorAt(s32 slot, u16 targetSlot);
extern void BattleEventPlayPropAnimation(AnimTask *pProp, s32 animId);
extern AnimTask *BattleEventSpawnProp(SpriteAnimPackageFileHeader *pAnimFile, SVEC *pPosition);
extern void BattleEventFreeProp(AnimTask *pProp);
extern void BattleEventHoldCamera(void);

#endif
