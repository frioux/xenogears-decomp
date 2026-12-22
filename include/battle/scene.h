#ifndef _XENO_BATTLE_SCENE_H
#define _XENO_BATTLE_SCENE_H

#include "common.h"
#include "psyq/libgte.h"
#include "psyq/libgpu.h"
#include "field/actor.h"

// The battle scene: sprite actors, camera, frame loop, effects (misc26-35).
// Declarations two or more units agree on; a unit whose own declaration differs keeps it.

extern u8 *BattleGetFrame(u8 *pBase, s32 index);
extern void BattleStartScreenFade(s32 frames, s32 abr, u8 r, u8 g, u8 b);
extern s32 BattleGetScreenFadeAbr(void);
extern void BattleStartColorTintFade(s32 end, s32 length, s32 blendMode, s16 r, s16 g, s16 b);
extern void BattleCopyTexturePagesToActorSlotAreas(void);

extern void BattleRunScreenShatterTransition(void);

extern void BattleLoadStageActorArchive(s32 stage);
extern s32 BattleStartStageActorAnimation(void);
extern void BattleSetActingSprite(void *pSprite);
extern void BattleRequestStageLoad(s16 stage);
extern void BattleLoadStageActor(s32 stage);
extern void BattleLoadStage(s32 stage);
extern void BattleInitStageDisplay(s32 stage);
extern void BattleWaitArchiveSync(void);
extern void BattleRunExitSequence(s32 mode);
extern void BattleStartActorAction(s32 startIdle, s32 slot, s32 slotMask, s32 returnSlot);
extern void BattleFreeActorArchiveAndSoundSeds(void);
extern void BattleUnloadActorArchive(void);
extern void BattleCancelActorAction(void);
extern void BattleTearDownState(void);

extern void BattleRequestGearCommandRow(void);
extern void BattleLoadActorSlotAnimation(s32 index);
extern void BattleReleaseActorSlot(s32 index);
extern void BattleActorSetFacingFromSideFlag(s32 index);
extern void BattleReloadActorSlot(s32 index);
extern void BattleFreeModelPartySprites(s32 keepSlot);

extern void BattleQueueActorSlotLoad(s32 index);
extern void BattleResetCameraState(void);
extern void BattleUpdateViewAndDrawScene(void);
extern void BattleUpdateCamera(void);
extern void BattleSetPendingCameraMode(s32 value);
extern void BattleFocusCameraOnSlots(s32 slotMask);
extern void BattleSetCameraPitch(s16 pitch);
extern void BattleFrameCameraOnSlots(u32 actorMask);
extern void BattleHoldCamera(void);
extern void BattleFollowSlotsWithCamera(void);

extern void BattleClearHighlightedSlotMask(void);
extern void BattleSetHighlightedSlots(u16 mask);
extern void BattleShowSlotCommandResult(s32 slot);
extern void BattleShowCommandResults(void);
extern void BattleFreeNumberSpriteTaskIfActive(void);
extern void BattleResetNumberSpriteTaskGlobals(void);

extern void BattleSpawnNumberEcho(s32 value);
extern void BattleShowActorAmounts(s32 index, s32 amount0, s32 amount1, s32 amount2);
extern s32 BattleWriteDecimalDigits(s32 value, u8 *pBuf, s32 n, u8 started, s32 base);
extern void BattleRunFrame(void);
extern void BattleReloadStageFile(void);
extern void BattleResetStateGlobals(void);
extern void BattleDestroyState(void);
extern void BattleQueueActorCommandOnTempStack(s32 slot, s32 mask, s32 command);
extern SpriteData *BattleSetCurrentActorSprite(s32 actorIndex);
extern void BattleSetStateStep(s32 step);
extern s32 BattleLoadActorArchiveChunks(void);

extern void BattleShowCommandResultsIfStateExists(void);
extern s32 BattleGetPendingTaskCount(void);
extern s32 BattleIsNumberSpriteTaskActive(void);
extern void BattleRequestStageActorAnim(SpriteData *pSprite);
extern void BattleSetCurrentSpriteAndTarget(s32 slot, s32 targetSlot);
extern void BattleAdvanceToNextTarget(SpriteData *pActor);
extern void BattleTickCountersAndFreeExtraActor(void);
extern void BattleLoadPendingImage(void);
extern void BattleReloadGearActorSlots(void);
extern void BattleLoadSoundWdsFile(void);
extern void BattleResetActorSpritesAfterAction(void);
extern s32 BattlePlayNewDeathAnimations(void);
extern void BattleWaitForActorAnimations(void);

extern void BattleFreeWdsEntry(void);

extern u8 g_BattleAudioFadeStarted;
extern s32 g_BattlePendingActorTaskCount;
extern u16 g_BattleActorSlotDoneMask; // one bit per actor slot, cleared for the slot the init claims
extern s32 g_BattleCommandRowIndex;
extern void *g_BattleActorArchiveBuffer;
extern u32 g_BattleActorArchivePartKey;
extern u8 g_BattleSoundArchiveLoaded;
extern u8 g_BattleImageLoadPending;
extern u8 g_BattleActorArchiveReady; // the stage actor archive's stream file is loaded
extern u8 g_BattleAnimScriptHalted;
extern s32 g_BattleStageActorAnimPending;
extern u8 g_BattleActorSlotMode;
extern u8 g_BattleActorSpritesSuspended;
extern u16 g_BattleActorSlotUsedMask;
extern u8 g_BattleCameraIgnoresGearHeight;
extern u8 g_BattleStageDrawSuppressed;
extern s16 g_BattleDigitTextureIds[];
extern u8 g_BattleHudNumberSuppressed;
extern u8 g_BattleAllActorTasksDone;
extern u_long *g_BattleSavedGfxOT;
extern s32 *g_BattleAudioManager;
extern u16 g_BattleDeathPlayedSlotMask;
extern MATRIX g_BattleViewMatrix;
extern u8 g_BattleSedsLoaded;
extern s32 g_BattleNumberColorMode;
extern u8 g_BattleScreenFadeBlocked; // set while a fade is already being driven outside the battle
extern s16 g_BattleActorListCount;

#endif
