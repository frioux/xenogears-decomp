#ifndef _XENO_BATTLE_SCENE_H
#define _XENO_BATTLE_SCENE_H

#include "common.h"
#include "psyq/libgte.h"
#include "psyq/libgpu.h"
#include "field/actor.h"
#include "system/sound.h"
#include "system/menu_resources.h"
#include "battle/actor.h"

// The battle scene: sprite actors, camera, frame loop, effects (misc26-35).
// Declarations two or more units agree on; a unit whose own declaration differs keeps it.

// What the frame loop runs an actor's action with (g_BattleState; NULL while no action runs).
typedef struct BattleState {
    /* 0x00 */ u8 unk0[0x4];
    /* 0x04 */ BattleActorSprite *pCurSprite;
    /* 0x08 */ void (*pUpdate)(struct BattleState *pState); // the state machine's body; the frame loop calls through it
    /* 0x0C */ u8 unkC[0x10];
    /* 0x1C */ s32 stateStep; // the step pUpdate is on
    /* 0x20 */ s32 initialActorIndex; // saved at battle start; the init hands it to BattleSetCurrentActorSprite again
    /* 0x24 */ s32 actorIndex; // the slot pCurSprite stands in
    /* 0x28 */ u32 partKey; // the target's actor slot (SPRITE_SLOT)
    /* 0x2C */ s32 pathIndex; // cursor into g_BattleStateWork.path
    /* 0x30 */ s32 unk30;
    /* 0x34 */ s32 pendingRowRuns; // gear command rows requested and not run yet
    /* 0x38 */ u8 unk38[0x8];
    /* 0x40 */ s32 savedActorSlot; // the slot BattleLoadActorSlotAnimation reloads when the battle ends
    /* 0x44 */ s32 targetDistance; // measured by BattleStartMoveToTargetPosition; a moving step ends once it grows
    /* 0x48 */ u8 actionDone; // set when the current step's action has finished; state 4 waits on it
    /* 0x49 */ u8 pendingStep; // stateStep copied by BattlePostStateStep, run once and cleared
    /* 0x4A */ u8 actorActionQueued; // set when the row's command started an actor action, cleared by the next dispatch
    /* 0x4B */ u8 pad4B;
    /* 0x4C */ BattleActorSprite *pTargetSprite; // the actor BattleActorSnapToTargetAndFace is aimed at
} BattleState; // Size: 0x50

extern BattleState *g_BattleState;

// The VRAM positions of the three actor slots' texture areas; a loaded slot's sprite takes one.
typedef struct {
    /* 0x0 */ s16 x;
    /* 0x2 */ s16 y;
} BattleActorSlotPos; // Size: 0x4

extern BattleActorSlotPos g_BattleActorSlotTexturePos[3];

// The camera's wanted position, which g_BattleCameraEye and g_BattleCameraLookAt are eased towards,
// and what the frame is drawn with.
typedef struct {
    /* 0x00 */ s32 unk0;
    /* 0x04 */ SVECTOR wantedEye;
    /* 0x0C */ SVECTOR wantedLookAt;
    /* 0x14 */ SVECTOR rotation; // the direction from the eye to the look-at point
    /* 0x1C */ s32 distance; // between the eye and the look-at point
    /* 0x20 */ MATRIX viewMatrix;
    /* 0x40 */ s32 updateEnd; // VSync(1) once the frame's work is queued
    /* 0x44 */ s32 drawEnd; // and again after DrawSync
    /* 0x48 */ s32 startVsync; // VSync(-1) when the frame began
} BattleCamera; // Size: 0x4C

extern BattleCamera g_BattleCamera;
extern SVECTOR g_BattleCameraEye;
extern SVECTOR g_BattleCameraLookAt;
extern SVECTOR g_BattleCameraShakeOffset; // added to the view matrix\'s translation

static inline void BattleCopyVector(SVECTOR *pDst, SVECTOR *pSrc) {
    pDst->vx = pSrc->vx;
    pDst->vy = pSrc->vy;
    pDst->vz = pSrc->vz;
}

extern SoundFile *g_BattleSoundBankSecondary;

extern void BattleDrawSpritePartQuad(MenuResourceSprite *pPart, u32 color);

// The matrix the number effects draw with: its t[2] is set to the geom screen distance.
extern MATRIX g_BattleGeomMatrix;

extern void BattleSpawnNumberPopup(BattleActorSprite *pSprite, s32 value, s32 kind);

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
extern void BattleLoadEffectOverlay(void);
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
extern u16 g_BattleActorSlotUsedMask;
extern u8 g_BattleCameraIgnoresGearHeight;
extern u8 g_BattleStageDrawSuppressed;
extern s16 g_BattleDigitTextureIds[];
extern u8 g_BattleHudNumberSuppressed;
extern u8 g_BattleAllActorTasksDone;
extern u_long *g_BattleSavedGfxOT;
extern s32 *g_BattleAudioManager;
extern u16 g_BattleDeathPlayedSlotMask;
extern u8 g_BattleSedsLoaded;
extern s32 g_BattleNumberColorMode;
extern u8 g_BattleScreenFadeBlocked; // set while a fade is already being driven outside the battle
extern s16 g_BattleActorListCount;

extern void BattleUpdateStateStep(BattleState* pState);
extern MenuResourceDirectory *g_BattleSpriteArchive;
extern SoundWDSEntry *g_BattleWdsEntry;


// The display, the first slot after the party and the length of the battle fades.
// g_BattleCameraMode, as BattleSetCameraMode takes it and BattleUpdateCamera switches on it.
#define BATTLE_CAMERA_MODE_OFF 0
#define BATTLE_CAMERA_MODE_FRAME_SLOTS 1
#define BATTLE_CAMERA_MODE_SCRIPT 2
#define BATTLE_CAMERA_MODE_SWEEP 3
#define BATTLE_CAMERA_MODE_HOLD 4 // eases to where it already wants to be

// The size of each of the two GPU work buffers a battle draws with.
#define BATTLE_GFX_WORK_BUFFER_SIZE 0x5000
// Sprite archive packages: the digits of a battle number (first of ten) and the miss mark.
#define BATTLE_SPRITE_NUMBER_DIGIT_FIRST 0x72
#define BATTLE_SPRITE_MISS 0x7C
#define BATTLE_DISP_WIDTH 320
#define BATTLE_DISP_HEIGHT 224
// The GTE screen offset the battle's own view projects around.
#define BATTLE_GEOM_OFFSET_X 160
#define BATTLE_GEOM_OFFSET_Y 164
#define BATTLE_FIRST_ACTOR_SLOT 3
#define BATTLE_FADE_FRAME_COUNT 40
#define BATTLE_TARGET_POSITION_NONE 0xFFFF

extern void BattleCreateActorDistanceTask(SpriteData *pSpriteData, s32 minDistance, void (*pOnArrive)(SpriteData *));
extern void BattleFreeSoundSeds(void);
extern void BattleInitDispEnvAndDrawEnv(void);
extern void BattleStartMoveToTargetPosition(BattleActorSprite *pSprite, s32 animId);

extern void BattleActorFaceTarget(BattleActorSprite *pActor, u8 *pArgs);

extern void BattleActorSetStepTowardTarget(BattleActorSprite *pSprite, u8 *pArgs);

struct BattleActorScriptFile;
struct BattleModelFiles;
extern void BattleCreateActor(s32 slot, u16 flags, struct BattleActorScriptFile *pPartBuffer, struct BattleModelFiles *pModelBuffer, s16 textureX, s16 textureY, s16 clutX, s16 clutY, s16 *pSpawnPos);

#endif
