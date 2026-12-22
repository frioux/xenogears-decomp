#ifndef _XENO_FIELD_STATE_H
#define _XENO_FIELD_STATE_H

#include "field/main.h"
#include "field/actor.h"

#define FIELD_MODEL_SLOT_COUNT 4
#define FIELD_MOTION_SLOT_COUNT 3
#define FIELD_SKIN_SLOT_COUNT 32

// Field state the script handlers set and the update and render code reads. Like FieldWorld it
// is ONE object in the original: retail reaches the screen shake from &fogEnabled, reloads each
// member after a store through a pointer, and never addresses one as small data.
typedef struct {
    /* 0x000 */ s16 textBoxInUseMask;
    /* 0x002 */ FieldControl control;
    /* 0x008 */ s32 frameDelay;
    /* 0x00C */ s32 actorAllocCount;
    /* 0x010 */ SVECTOR rotationVector;
    /* 0x018 */ s16 polarVectorScale;
    /* 0x01A */ s16 fogEnabled;
    /* 0x01C */ u8 fogNearR;
    /* 0x01D */ u8 fogNearG;
    /* 0x01E */ u8 fogNearB;
    /* 0x01F */ u8 pad1F;
    /* 0x020 */ u8 fogFarR;
    /* 0x021 */ u8 fogFarG;
    /* 0x022 */ u8 fogFarB;
    /* 0x023 */ u8 pad23;
    /* 0x024 */ s16 fogNearDistance;
    /* 0x026 */ s16 fogFarDistance;
    /* 0x028 */ u8 clearColorR;
    /* 0x029 */ u8 clearColorG;
    /* 0x02A */ u8 clearColorB;
    /* 0x02B */ u8 partySlotMask;
    /* 0x02C */ SVEC rotationVectorPair[2];
    /* 0x038 */ s16 soundMaxDistance;
    /* 0x03A */ s16 screenShakeStepX; // Added to screenShakeOffset, and to a shaken model's position
    /* 0x03C */ s16 screenShakeStepZ;
    /* 0x03E */ s16 screenShakeStepY;
    /* 0x040 */ s16 actorUpdateAngle;
    /* 0x042 */ undefined16 pad42;
    /* 0x044 */ s32 soundSlotId;
    /* 0x048 */ VECTOR screenShakeOffset;
    /* 0x058 */ u8 partyMoveInProgress;
    /* 0x059 */ u8 cameraAtFollowTargetY;
    /* 0x05A */ u8 partyMoveStepRan;
    /* 0x05B */ u8 playerWalkForced;
    /* 0x05C */ u8 randomEncounterFlag;
    /* 0x05D */ u8 compassDisabled;
    /* 0x05E */ u8 screenShakeMode; // Low seven bits: which models shake; 0x80: draw them even off screen
    /* 0x05F */ u8 pad5F;
    /* 0x060 */ s16 scriptRenderContextIndex;
    /* 0x062 */ s16 textScaleDivisor;
    /* 0x064 */ s32 cameraSnapFrames;
    /* 0x068 */ s16 modelSlotArchiveBase[FIELD_MODEL_SLOT_COUNT]; // Each model slot's archive entry
    /* 0x070 */ s16 modelAnimationIds[FIELD_MODEL_SLOT_COUNT];
    /* 0x078 */ SVECTOR modelSlotVectors[FIELD_MODEL_SLOT_COUNT];
    /* 0x098 */ s32 modelSlotScales[FIELD_MODEL_SLOT_COUNT]; // The model's own scale, 0x1000 is 1.0
    /* 0x0A8 */ SVEC unkA8[FIELD_MODEL_SLOT_COUNT];
    /* 0x0C0 */ undefined8 unkC0[0x8];
    /* 0x0C8 */ s16 motionSlotSteps[16];
    /* 0x0E8 */ u8 backgroundR;
    /* 0x0E9 */ u8 backgroundG;
    /* 0x0EA */ u8 backgroundB;
    /* 0x0EB */ u8 modelSpriteRow[FIELD_MODEL_SLOT_COUNT];
    /* 0x0EF */ u8 padEF;
    /* 0x0F0 */ s32 modelSlotCount;
    /* 0x0F4 */ s32 sceneReloadFlags;
    /* 0x0F8 */ s32 playerActorIndex;
    /* 0x0FC */ u16 skinWdsBankIndices[16];
    /* 0x11C */ s16 pendingWdsBankIndex;
    /* 0x11E */ undefined16 pad11E;
    /* 0x120 */ s32 skinSlotTimer; // Counts down from skinSlotPeriod
    /* 0x124 */ s32 skinSlotPeriod;
    /* 0x128 */ s32 skinSlotCount;
    /* 0x12C */ u16 skinSlots[FIELD_SKIN_SLOT_COUNT];
    /* 0x16C */ s16 soundProximitySource;
    /* 0x16E */ s16 motionSlotActorIds[FIELD_MOTION_SLOT_COUNT]; // -1 when the slot is free
    /* 0x174 */ SVECTOR motionSlotPathStart[FIELD_MOTION_SLOT_COUNT];
    /* 0x18C */ SVECTOR motionSlotPathEnd[FIELD_MOTION_SLOT_COUNT];
    /* 0x1A4 */ s32 motionSlotFrameCount[FIELD_MOTION_SLOT_COUNT];
    /* 0x1B0 */ SVECTOR motionSlotTargetPositions[FIELD_MOTION_SLOT_COUNT];
    /* 0x1C8 */ u16 soundElementMask;
    /* 0x1CA */ u16 playerActorIndex16;
    /* 0x1CC */ s16 talkRepeatFrames; // What talkRepeatTimer restarts from
    /* 0x1CE */ s16 talkRepeatTimer;
    /* 0x1D0 */ s16 unk1D0;
    /* 0x1D2 */ s16 currentModelAnimationId;
    /* 0x1D4 */ s16 walkAbortCount;
    /* 0x1D6 */ s16 gearObjectCapacity;
    /* 0x1D8 */ s16 playerWalkmeshMaterialOverride;
    /* 0x1DA */ s16 playerActorPartySlot;
    /* 0x1DC */ s32 savedPlayerScriptFlags;
    /* 0x1E0 */ u8 alternatePadAngles;
    /* 0x1E1 */ u8 wdsSoundEffectBankIndex;
    /* 0x1E2 */ u8 scriptSoundEffectBank;
    /* 0x1E3 */ u8 fogDisabled;
    /* 0x1E4 */ u8 pauseDisabled;
} FieldState; // Size: 0x1E8

extern FieldState g_FieldState __asm__("g_FieldTextBoxInUseMask");

// The names splat's symbols give the members. A .c file that includes this header must not
// declare any of them itself; one that does not still sees the separate externs.
#define g_FieldTextBoxInUseMask (g_FieldState.textBoxInUseMask)
#define g_FieldControl (g_FieldState.control)
#define g_FieldFrameDelay (g_FieldState.frameDelay)
#define g_FieldActorAllocCount (g_FieldState.actorAllocCount)
#define g_FieldRotationVector (g_FieldState.rotationVector)
#define g_FieldPolarVectorScale (g_FieldState.polarVectorScale)
#define g_FieldFogEnabled (g_FieldState.fogEnabled)
#define g_FieldFogNearR (g_FieldState.fogNearR)
#define g_FieldFogNearG (g_FieldState.fogNearG)
#define g_FieldFogNearB (g_FieldState.fogNearB)
#define g_FieldFogFarR (g_FieldState.fogFarR)
#define g_FieldFogFarG (g_FieldState.fogFarG)
#define g_FieldFogFarB (g_FieldState.fogFarB)
#define g_FieldFogNearDistance (g_FieldState.fogNearDistance)
#define g_FieldFogFarDistance (g_FieldState.fogFarDistance)
#define g_FieldClearColorR (g_FieldState.clearColorR)
#define g_FieldClearColorG (g_FieldState.clearColorG)
#define g_FieldClearColorB (g_FieldState.clearColorB)
#define g_FieldPartySlotMask (g_FieldState.partySlotMask)
#define g_FieldRotationVectorPair (g_FieldState.rotationVectorPair)
#define g_FieldSoundMaxDistance (g_FieldState.soundMaxDistance)
#define g_FieldActorUpdateAngle (g_FieldState.actorUpdateAngle)
#define g_FieldSoundSlotId (g_FieldState.soundSlotId)
#define g_FieldScreenShakeOffsetX (g_FieldState.screenShakeOffset.vx)
#define g_FieldScreenShakeOffsetY (g_FieldState.screenShakeOffset.vy)
#define g_FieldScreenShakeOffsetZ (g_FieldState.screenShakeOffset.vz)
#define g_FieldPartyMoveInProgress (g_FieldState.partyMoveInProgress)
#define g_FieldCameraAtFollowTargetY (g_FieldState.cameraAtFollowTargetY)
#define g_FieldPartyMoveStepRan (g_FieldState.partyMoveStepRan)
#define g_FieldPlayerWalkForced (g_FieldState.playerWalkForced)
#define g_FieldRandomEncounterFlag (g_FieldState.randomEncounterFlag)
#define g_FieldCompassDisabled (g_FieldState.compassDisabled)
#define g_FieldScreenShakeMode (g_FieldState.screenShakeMode)
#define g_FieldScriptRenderContextIndex (g_FieldState.scriptRenderContextIndex)
#define g_FieldTextScaleDivisor (g_FieldState.textScaleDivisor)
#define g_FieldCameraSnapFrames (g_FieldState.cameraSnapFrames)
#define g_FieldActorModelSlotArchiveBase (g_FieldState.modelSlotArchiveBase)
#define g_FieldModelAnimationIds (g_FieldState.modelAnimationIds)
#define g_FieldMotionSlotSteps (g_FieldState.motionSlotSteps)
#define g_FieldBackgroundR (g_FieldState.backgroundR)
#define g_FieldBackgroundG (g_FieldState.backgroundG)
#define g_FieldBackgroundB (g_FieldState.backgroundB)
#define g_FieldActorModelSpriteRow (g_FieldState.modelSpriteRow)
#define g_FieldActorModelSlotCount (g_FieldState.modelSlotCount)
#define g_FieldSceneReloadFlags (g_FieldState.sceneReloadFlags)
#define g_PlayerActorIndex (g_FieldState.playerActorIndex)
#define g_FieldSkinWdsBankIndices (g_FieldState.skinWdsBankIndices)
#define g_FieldPendingWdsBankIndex (g_FieldState.pendingWdsBankIndex)
#define g_FieldRandomSkinSlotPeriod (g_FieldState.skinSlotPeriod)
#define g_FieldSoundProximitySource (g_FieldState.soundProximitySource)
#define g_FieldMotionSlotActorIds (g_FieldState.motionSlotActorIds)
#define g_FieldMotionSlotPathStart (g_FieldState.motionSlotPathStart)
#define g_FieldMotionSlotPathEnd (g_FieldState.motionSlotPathEnd)
#define g_FieldMotionSlotFrameCount (g_FieldState.motionSlotFrameCount)
#define g_FieldMotionSlotTargetPositions (g_FieldState.motionSlotTargetPositions)
#define g_FieldSoundElementMask (g_FieldState.soundElementMask)
#define g_FieldPlayerActorIndex16 (g_FieldState.playerActorIndex16)
#define g_Unknown_800B2344 (g_FieldState.unk1D0)
#define g_FieldCurrentModelAnimationId (g_FieldState.currentModelAnimationId)
#define g_FieldWalkAbortCount (g_FieldState.walkAbortCount)
#define g_FieldGearObjectCapacity (g_FieldState.gearObjectCapacity)
#define g_FieldPlayerWalkmeshMaterialOverride (g_FieldState.playerWalkmeshMaterialOverride)
#define g_FieldPlayerActorPartySlot (g_FieldState.playerActorPartySlot)
#define g_FieldSavedPlayerScriptFlags (g_FieldState.savedPlayerScriptFlags)
#define g_FieldAlternatePadAngles (g_FieldState.alternatePadAngles)
#define g_FieldWdsSoundEffectBankIndex (g_FieldState.wdsSoundEffectBankIndex)
#define g_FieldScriptSoundEffectBank (g_FieldState.scriptSoundEffectBank)
#define g_FieldFogDisabled (g_FieldState.fogDisabled)
#define g_FieldPauseDisabled (g_FieldState.pauseDisabled)

#endif
