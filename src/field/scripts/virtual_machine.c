#include "common.h"
#include "main/game.h"
#include "field/main.h"
#include "field/actor.h"
#include "field/script_vm.h"
#include "field/script_handlers.h"
#include "field/effects.h"
#include "system/memory.h"
#include "system/archive.h"
#include "system/debug.h"
#include "psyq/libgpu.h"
#include "psyq/libcd.h"
#include "field/world.h"
#include "field/state.h"
#include "field/panorama.h"
#include "field/camera.h"
#include "field/text_box.h"
#include "system/animation.h"
#include "libgear/main.h"
#include "system/font.h"
#include "system/kernel.h"
#include "psyq/memory.h"
#include "world_map/world_map.h"

extern char g_FieldScriptVMStackErrorFormat[]; // "STACKERR ACT=%d\n"

// Instructions a VM pass may run: one actor's routine pass per frame, the count a pass is abandoned
// as a runaway script at, and the step the extend-limit opcode adds.
#define FIELD_SCRIPT_VM_ACTOR_INSTRUCTION_LIMIT 8
#define FIELD_SCRIPT_VM_INSTRUCTION_LIMIT 1024
#define FIELD_SCRIPT_VM_INSTRUCTION_LIMIT_EXTEND 32
// Frames per step of the script timer (variable 0xA: minutes in the high byte, seconds low).
#define FIELD_SCRIPT_TIMER_FRAMES_PER_STEP 31

// Indexed by the opcode byte
ScriptVMHandler g_FieldScriptVMHandlers[0x100] = {
    /* 0x00 */ FieldScriptVMHandlerEndScript,
    /* 0x01 */ FieldScriptVMHandlerJmp,
    /* 0x02 */ FieldScriptVMHandlerConditionalJmp,
    /* 0x03 */ FieldScriptVMHandlerOpenTextBoxMode2,
    /* 0x04 */ FieldScriptVMHandlerStopAndRetargetQueuedScripts,
    /* 0x05 */ FieldScriptVMHandlerCallScriptShort,
    /* 0x06 */ FieldScriptVMHandlerCallScript,
    /* 0x07 */ FieldScriptVMHandlerStartActorScript,
    /* 0x08 */ FieldScriptVMHandlerStartActorScriptAndWaitForStart,
    /* 0x09 */ FieldScriptVMHandlerStartActorScriptAndWaitForEnd,
    /* 0x0A */ FieldScriptHandleTriggerZone2D,
    /* 0x0B */ FieldScriptVMHandlerSetActorModelFromSpriteIndex,
    /* 0x0C */ FieldScriptVMHandlerPlayerControlLoop,
    /* 0x0D */ FieldScriptVMHandlerReturn,
    /* 0x0E */ (ScriptVMHandler)FieldScriptVMAdvanceIpReturnAlt,
    /* 0x0F */ (ScriptVMHandler)FieldScriptVMAdvanceIpReturn,
    /* 0x10 */ FieldScriptVMHandlerMoveActorAtSpeedUnbounded,
    /* 0x11 */ FieldScriptVMHandlerMoveActorAtSpeedWithFrameCount,
    /* 0x12 */ FieldScriptVMHandlerChangeMapWithFade,
    /* 0x13 */ FieldScriptVMHandlerNop,
    /* 0x14 */ FieldScriptVMHandlerUnlockPlayerControl,
    /* 0x15 */ FieldScriptVMHandlerLockPlayerControl,
    /* 0x16 */ FieldScriptVMHandlerSetActorModelFromPartySlot,
    /* 0x17 */ FieldScriptVMHandlerSetActorZone2D,
    /* 0x18 */ FieldScriptVMHandlerSetActorCollisionSize,
    /* 0x19 */ FieldScriptVMHandlerMoveActorToIndirectPosition,
    /* 0x1A */ FieldScriptVMHandlerSnapActorToWalkmesh,
    /* 0x1B */ FieldScriptVMHandlerMoveActorToIndirectPositionWithWalkmesh,
    /* 0x1C */ FieldScriptVMHandlerSetActorYFromArgument,
    /* 0x1D */ FieldScriptVMHandlerMoveActorToPosition,
    /* 0x1E */ FieldScriptVMHandlerClearActorYOverride,
    /* 0x1F */ FieldScriptVMHandlerSetActorFlagsFromArgument,
    /* 0x20 */ FieldScriptVMHandlerSetScriptFlagsFromArgument,
    /* 0x21 */ FieldScriptVMHandlerSetActorMoveSpeed,
    /* 0x22 */ FieldScriptVMHandlerShowActor,
    /* 0x23 */ FieldScriptVMHandlerHideActor,
    /* 0x24 */ FieldScriptVMHandlerShowActorById,
    /* 0x25 */ FieldScriptVMHandlerHideActorById,
    /* 0x26 */ FieldScriptVMHandlerSleep,
    /* 0x27 */ FieldScriptVMHandlerDisableActorAndResetMotion,
    /* 0x28 */ FieldScriptVMHandlerEnableActorVM,
    /* 0x29 */ FieldScriptVMHandlerDisableAndHideActor,
    /* 0x2A */ FieldScriptVMHandlerDisableDialogActivation,
    /* 0x2B */ FieldScriptVMHandlerEnableDialogActivation,
    /* 0x2C */ FieldScriptVMHandlerPlayAnimation,
    /* 0x2D */ FieldScriptVMHandlerGetActorPosition,
    /* 0x2E */ FieldScriptVMHandlerGetActorDirection,
    /* 0x2F */ FieldScriptVMWriteCurCharacterID,
    /* 0x30 */ FieldScriptVMWritePartyLeaderCharacterID,
    /* 0x31 */ FieldScriptCheckControllerInputMaskPressed,
    /* 0x32 */ FieldScriptCheckControllerInputMaskLatched,
    /* 0x33 */ FieldScriptClearLatchedButtons,
    /* 0x34 */ FieldScriptWriteInventoryItemQuantity,
    /* 0x35 */ FieldScriptVMHandlerVariableAssign,
    /* 0x36 */ FieldScriptVMHandlerVariableSetTrue,
    /* 0x37 */ FieldScriptVMHandlerVariableSetFalse,
    /* 0x38 */ FieldScriptVMHandlerVariableAdd,
    /* 0x39 */ FieldScriptVMHandlerVariableSub,
    /* 0x3A */ FieldScriptVMHandlerVariableSetBit,
    /* 0x3B */ FieldScriptVMHandlerVariableUnsetBit,
    /* 0x3C */ FieldScriptVMHandlerIncVariable,
    /* 0x3D */ FieldScriptVMHandlerDecVariable,
    /* 0x3E */ FieldScriptVMHandlerVariableAND,
    /* 0x3F */ FieldScriptVMHandlerVariableOR,
    /* 0x40 */ FieldScriptVMHandlerVariableXOR,
    /* 0x41 */ FieldScriptVMHandlerLShiftVariable,
    /* 0x42 */ FieldScriptVMHandlerRShiftVariable,
    /* 0x43 */ FieldScriptVMHandlerRandVariable,
    /* 0x44 */ FieldScriptVMHandlerWalkInDirection,
    /* 0x45 */ FieldScriptVMHandlerMoveInDirection,
    /* 0x46 */ FieldScriptVMHandlerSetActorPositionOffsetFromRotation,
    /* 0x47 */ FieldScriptVMHandlerMapTransitionOffset,
    /* 0x48 */ FieldScriptVMHandlerCopyScriptByte,
    /* 0x49 */ FieldScriptVMHandlerCopyScriptShort,
    /* 0x4A */ FieldScriptVMHandlerWalkToPositionUnbounded,
    /* 0x4B */ FieldScriptVMHandlerWalkToPosition,
    /* 0x4C */ FieldScriptVMHandlerContinueMovementUnbounded,
    /* 0x4D */ FieldScriptVMHandlerContinueMovement,
    /* 0x4E */ FieldScriptVMHandlerWalkByOffsetUnbounded,
    /* 0x4F */ FieldScriptVMHandlerWalkByOffset,
    /* 0x50 */ FieldScriptVMHandlerMoveByOffsetUnbounded,
    /* 0x51 */ FieldScriptVMHandlerMoveByOffset,
    /* 0x52 */ FieldScriptVMHandlerWalkToActorUnbounded,
    /* 0x53 */ FieldScriptVMHandlerWalkToActor,
    /* 0x54 */ FieldScriptVMHandlerMoveToActorUnbounded,
    /* 0x55 */ FieldScriptVMHandlerMoveToActor,
    /* 0x56 */ FieldScriptVMHandlerChangeToWorldMap,
    /* 0x57 */ FieldScriptVMHandlerJumpActor,
    /* 0x58 */ FieldScriptVMHandlerSetCurrentActorRotation,
    /* 0x59 */ FieldScriptVMHandlerWanderWithStops,
    /* 0x5A */ FieldScriptVMHandlerResetActorMovement,
    /* 0x5B */ FieldResetCurrentActorMovement,
    /* 0x5C */ FieldScriptVMHandlerSetUpPartyGearActor,
    /* 0x5D */ FieldScriptPlayAnimationAndClearFlag16,
    /* 0x5E */ FieldScriptClearAnimationOverrideIfFlag16,
    /* 0x5F */ FieldScriptSetCurActorRotationFromTable,
    /* 0x60 */ FieldScriptResetCameraTargetMovement,
    /* 0x61 */ FieldScriptSetCameraTargetMovementFrom,
    /* 0x62 */ FieldScriptSetCameraTargetMovementDestToActor,
    /* 0x63 */ FieldScriptSetCameraTargetMovementDest,
    /* 0x64 */ FieldScriptResetCameraPosMovement,
    /* 0x65 */ FieldScriptSetCameraPosMovementFrom,
    /* 0x66 */ FieldScriptSetCameraPosMovementDestToActor,
    /* 0x67 */ FieldScriptSetActorDirection,
    /* 0x68 */ FieldScriptSetActorDirectionRelativeToCamera,
    /* 0x69 */ FieldScriptVMHandlerSetCurActorRotation,
    /* 0x6A */ FieldScriptSetCurActorDirectionRelativeToCamera,
    /* 0x6B */ FieldScriptRotateActorClockwise,
    /* 0x6C */ FieldScriptRotateActorCounterClockwise,
    /* 0x6D */ FieldScriptCos,
    /* 0x6E */ FieldScriptSin,
    /* 0x6F */ FieldScriptSetCurActorRotationTowardActor,
    /* 0x70 */ FieldScriptSetCurActorRotationTowardPartySlot,
    /* 0x71 */ FieldScriptVMHandlerStartBattle,
    /* 0x72 */ FieldScriptLoadWdsBankMuted,
    /* 0x73 */ FieldScriptConfigureDefaultParticleBank,
    /* 0x74 */ FieldScriptPlaySoundOnPair3,
    /* 0x75 */ FieldScriptLoadWdsBank,
    /* 0x76 */ FieldScriptVMUnlockCameraRotation,
    /* 0x77 */ FieldScriptVMLockCameraRotation,
    /* 0x78 */ FieldScriptVMHandlerWaitForFileLoad,
    /* 0x79 */ FieldScriptVMHandlerRestoreHp,
    /* 0x7A */ FieldScriptVMHandlerRestoreMp,
    /* 0x7B */ FieldScriptVMHandlerDecreasePartyHp,
    /* 0x7C */ FieldScriptVMHandlerIncreasePartyMp,
    /* 0x7D */ FieldScriptVMHandlerDecreasePartyMp,
    /* 0x7E */ FieldScriptVMHandlerIncreasePartyMp2,
    /* 0x7F */ FieldScriptVMHandlerSetControlAngle,
    /* 0x80 */ FieldScriptVMHandlerSetWalkmeshMaterialByte,
    /* 0x81 */ FieldScriptVMHandlerOrWalkmeshMaterialByte,
    /* 0x82 */ FieldScriptVMHandlerWriteWalkmeshMaterialByte,
    /* 0x83 */ FieldScriptVMHandlerAndWalkmeshMaterialByte,
    /* 0x84 */ FieldScriptCheckScenarioFlagsLessThan,
    /* 0x85 */ FieldScriptCheckScenarioFlagsGreaterThan,
    /* 0x86 */ FieldScriptCheckScenarioFlagsEqual,
    /* 0x87 */ FieldScriptSetScenarioFlags,
    /* 0x88 */ FieldScriptGetScenarioFlags,
    /* 0x89 */ FieldScriptCheckActorDistance,
    /* 0x8A */ FieldScriptCheckActorOnScreen,
    /* 0x8B */ FieldScriptJumpUnlessInventoryHasItem,
    /* 0x8C */ FieldScriptAddInventoryItem,
    /* 0x8D */ FieldScriptRemoveInventoryItem,
    /* 0x8E */ FieldScriptCheckGoldAmount,
    /* 0x8F */ FieldScriptIncreaseGold,
    /* 0x90 */ FieldScriptDecreaseGold,
    /* 0x91 */ FieldScriptCheckPartyMember,
    /* 0x92 */ FieldScriptVMHandlerResetScriptSlots,
    /* 0x93 */ FieldScriptVMHandlerAllocateActorModelSlot,
    /* 0x94 */ FieldScriptVMHandlerSetTimer,
    /* 0x95 */ FieldScriptVMHandlerSetTimerFlags,
    /* 0x96 */ FieldScriptVMHandlerStopTimer,
    /* 0x97 */ FieldScriptSetAutoRotateDirections,
    /* 0x98 */ FieldScriptVMHandlerChangeMap,
    /* 0x99 */ FieldScriptEnterScriptedCamera,
    /* 0x9A */ FieldScriptExitScriptedCamera,
    /* 0x9B */ FieldScriptSetCameraInterpolationStep,
    /* 0x9C */ FieldScriptVMHandlerWaitForTextBoxClose,
    /* 0x9D */ FieldScriptSetSceneScaleInterpolation,
    /* 0x9E */ FieldScriptSaveCameraState,
    /* 0x9F */ FieldScriptRestoreCameraState,
    /* 0xA0 */ FieldScriptSetSceneProjection,
    /* 0xA1 */ FieldScriptSetBlockedDirections,
    /* 0xA2 */ FieldScriptVMWaitWhileSceneFlagSet,
    /* 0xA3 */ FieldScriptSetCameraPosMovementDest,
    /* 0xA4 */ FieldScriptSetSceneDIPInterpolation,
    /* 0xA5 */ FieldScriptWriteCameraDirection,
    /* 0xA6 */ FieldScriptVMHandlerSkipInstructions,
    /* 0xA7 */ FieldScriptVMHandlerUpdatePlayerControl,
    /* 0xA8 */ FieldScriptVMHandlerMulVariableWithRand,
    /* 0xA9 */ FieldScriptVMHandlerSetTextBoxChoiceLines,
    /* 0xAA */ FieldScriptSetCurActorRotationFromTableRelativeToCamera,
    /* 0xAB */ FieldScriptResetCameraMovements,
    /* 0xAC */ FieldScriptStartCameraMovement,
    /* 0xAD */ FieldScriptWriteCameraTweenTarget,
    /* 0xAE */ FieldScriptWriteCameraTweenPosition,
    /* 0xAF */ FieldScriptWriteOrSetCameraAngleY,
    /* 0xB0 */ FieldScriptWriteOrSetCameraDIP,
    /* 0xB1 */ FieldScriptWriteOrSetCameraDistance,
    /* 0xB2 */ FieldScriptVMWaitWhileSceneFlagSet2,
    /* 0xB3 */ FieldScriptFadeIn,
    /* 0xB4 */ FieldScriptFadeOut,
    /* 0xB5 */ FieldScriptSetSceneAngleInterpolation,
    /* 0xB6 */ FieldScriptSetSceneScreenZInterpolation,
    /* 0xB7 */ FieldScriptVMDisableCameraFloorClamp,
    /* 0xB8 */ FieldScriptVMEnableCameraFloorClamp,
    /* 0xB9 */ FieldScriptJumpUnlessCharacterFlag,
    /* 0xBA */ FieldScriptSetCharacterFlag,
    /* 0xBB */ FieldScriptClearCharacterFlag,
    /* 0xBC */ FieldScriptVMHandlerSetActorModelFromSpriteIndex0,
    /* 0xBD */ FieldScriptVMHandlerAddCurrentActorRotX,
    /* 0xBE */ FieldScriptVMHandlerSubCurrentActorRotX,
    /* 0xBF */ FieldScriptVMHandlerAddCurrentActorRotY,
    /* 0xC0 */ FieldScriptVMHandlerSubCurrentActorRotY,
    /* 0xC1 */ FieldScriptVMHandlerAddCurrentActorRotZ,
    /* 0xC2 */ FieldScriptVMHandlerSubCurrentActorRotZ,
    /* 0xC3 */ FieldScriptVMHandlerStopVM,
    /* 0xC4 */ FieldScriptVMHandlerStepActorRotationOn,
    /* 0xC5 */ FieldScriptVMHandlerStepActorRotationOff,
    /* 0xC6 */ FieldScriptVMHandlerExtendInstructionLimit,
    /* 0xC7 */ FieldScriptVMStartSceneAngleRotation,
    /* 0xC8 */ FieldScriptVMStartSceneAngleRotation2,
    /* 0xC9 */ FieldScriptCheckTriggerZone2D,
    /* 0xCA */ FieldScriptAtan2,
    /* 0xCB */ FieldScriptCheckTriggerZone,
    /* 0xCC */ FieldScriptHandleTriggerZone,
    /* 0xCD */ FieldScriptVMHandlerDisableTouchActivation,
    /* 0xCE */ FieldScriptVMHandlerEnableTouchActivation,
    /* 0xCF */ FieldScriptVMHandlerSetTextBoxLayoutFromBytes,
    /* 0xD0 */ FieldScriptVMHandlerSetTextBoxLayoutFromArguments,
    /* 0xD1 */ FieldScriptVMHandlerNoOp,
    /* 0xD2 */ FieldScriptVMHandlerOpenTextBoxMode0,
    /* 0xD3 */ FieldScriptVMHandlerOpenTextBoxMode1,
    /* 0xD4 */ FieldScriptVMHandlerOpenTextBoxForActor,
    /* 0xD5 */ FieldScriptVMHandlerSetControllerBtnMask,
    /* 0xD6 */ FieldScriptVMHandlerSetFrameDelayAndTextScale,
    /* 0xD7 */ FieldScriptVMHandlerSetActorModelRotationX,
    /* 0xD8 */ FieldScriptVMHandlerSetActorModelRotationY,
    /* 0xD9 */ FieldScriptVMHandlerSetActorModelRotationZ,
    /* 0xDA */ FieldScriptVMHandlerCreateLineScroll,
    /* 0xDB */ FieldScriptVMHandlerSetActorScriptWorkWord,
    /* 0xDC */ FieldScriptVMHandlerSwapVariables,
    /* 0xDD */ FieldScriptVMHandlerSetActorSpriteClip,
    /* 0xDE */ FieldScriptVMHandlerVariableMul,
    /* 0xDF */ FieldScriptVMHandlerVariableDiv,
    /* 0xE0 */ FieldScriptVMHandlerSetActorSpriteClipByIndex,
    /* 0xE1 */ FieldScriptVMHandlerDrawImage,
    /* 0xE2 */ FieldScriptCheckControllerInputExactPressed,
    /* 0xE3 */ FieldScriptCheckControllerInputExactLatched,
    /* 0xE4 */ FieldScriptVMHandlerEmpty,
    /* 0xE5 */ FieldScriptVMHandlerSetFog,
    /* 0xE6 */ FieldScriptVMHandlerSetScrollLimits,
    /* 0xE7 */ FieldScriptVMHandlerSetClearColor,
    /* 0xE8 */ FieldScriptVMHandlerStepActorMoveOn,
    /* 0xE9 */ FieldScriptVMHandlerStepActorMoveOff,
    /* 0xEA */ FieldScriptVMHandlerMapTransition,
    /* 0xEB */ FieldScriptWriteRotatedCirclePointFromArgs,
    /* 0xEC */ FieldScriptWriteRotatedCirclePointFromMovement,
    /* 0xED */ FieldScriptWriteCameraMovementParameter,
    /* 0xEE */ FieldScriptCopyCameraMovementParameter,
    /* 0xEF */ FieldScriptWaitForCameraMovement,
    /* 0xF0 */ FieldScriptWriteCameraDistanceDipAndAngle,
    /* 0xF1 */ FieldScriptSetFadeParameters,
    /* 0xF2 */ FieldScriptStartCameraShake,
    /* 0xF3 */ FieldScriptWriteCameraMovementDestAnglesAndDistance,
    /* 0xF4 */ FieldScriptVMHandlerCloseTextBoxOrClearDialogParams,
    /* 0xF5 */ FieldScriptVMHandlerOpenTextBoxMode3,
    /* 0xF6 */ FieldScriptSetActorMovementFlag,
    /* 0xF7 */ FieldScriptSetRandomEncounterParams,
    /* 0xF8 */ FieldScriptModifyActorFlags,
    /* 0xF9 */ FieldScriptSetParentActor,
    /* 0xFA */ FieldScriptVMHandlerRotateActor,
    /* 0xFB */ FieldScriptJumpUnlessVariableBitSet,
    /* 0xFC */ FieldScriptVMHandlerOpenTextBoxWithActorFace,
    /* 0xFD */ FieldScriptVMHandlerNop,
    /* 0xFE */ FieldScriptVM2Run,
    /* 0xFF */ FieldScriptVMHandlerNop,
};

// The second set, indexed by the byte that follows opcode 0xFE
ScriptVMHandler g_FieldScriptVMHandlers2[0xE3] = {
    /* 0x00 */ FieldScriptNoOpHandler,
    /* 0x01 */ FieldScriptVMHandlerWander,
    /* 0x02 */ FieldScriptCheckActorOnScreenWithMargin,
    /* 0x03 */ FieldScriptSetActorScaleUniform,
    /* 0x04 */ FieldScriptSetSpriteMotionScale,
    /* 0x05 */ FieldScriptCheckActorWalkmeshId,
    /* 0x06 */ FieldScriptCheckActorWalkmeshMaterial,
    /* 0x07 */ FieldScriptSetActorUpdateWhenOffscreen,
    /* 0x08 */ FieldScriptSetActorScale,
    /* 0x09 */ FieldScriptSetActorHidden,
    /* 0x0A */ FieldScriptSetVariableBit,
    /* 0x0B */ FieldScriptClearVariableBit,
    /* 0x0C */ FieldScriptSetRotationVectorPair,
    /* 0x0D */ FieldScriptSetActorFaceId,
    /* 0x0E */ FieldScriptFadeAudioVolume,
    /* 0x0F */ FieldScriptFadeAudioNote,
    /* 0x10 */ FieldScriptFadeAudioTempoScale,
    /* 0x11 */ FieldScriptFadeAudioPan,
    /* 0x12 */ FieldScriptSetAudioMuteFlags,
    /* 0x13 */ FieldScriptSetActorSoundParams0,
    /* 0x14 */ FieldScriptSetActorSoundParams80,
    /* 0x15 */ FieldScriptVMHandlerSetActorModelFromSpriteIndexWithClut,
    /* 0x16 */ FieldScriptFreeScriptArgs,
    /* 0x17 */ FieldScriptSetActorRotationTowardActor,
    /* 0x18 */ FieldScriptAddPartyMemberShort,
    /* 0x19 */ FieldScriptRemovePartyMemberSlot,
    /* 0x1A */ FieldScriptFinishPartyModelLoad,
    /* 0x1B */ FieldScriptScrollModelTextureUVs,
    /* 0x1C */ FieldScriptVMHandlerTeleportActor,
    /* 0x1D */ FieldScriptVMHandlerSetScreenShakeSteps,
    /* 0x1E */ FieldScriptVMHandlerReloadSceneMapData,
    /* 0x1F */ FieldScriptVMHandlerPartyMemberBoardGear,
    /* 0x20 */ FieldScriptVMHandlerPartyMemberLeaveGear,
    /* 0x21 */ FieldScriptVMHandlerSetActorModelFromPartyMember,
    /* 0x22 */ FieldScriptWriteSceneScreenZ,
    /* 0x23 */ FieldScriptVMMovePartyToTargets,
    /* 0x24 */ FieldScriptVMMovePartyToLeader,
    /* 0x25 */ FieldScriptSetCameraAtFollowTargetY,
    /* 0x26 */ FieldScriptInitializeDistortion,
    /* 0x27 */ FieldScriptHandleDistortion,
    /* 0x28 */ FieldScriptWriteCurrentActorScriptFlags1,
    /* 0x29 */ FieldScriptWriteCurrentActorScriptFlags2,
    /* 0x2A */ FieldScriptWriteCurrentActorFlags1,
    /* 0x2B */ FieldScriptWriteCurrentActorFlags2,
    /* 0x2C */ FieldScriptWriteActorScriptFlags1,
    /* 0x2D */ FieldScriptWriteActorScriptFlags2,
    /* 0x2E */ FieldScriptWriteActorFlags3,
    /* 0x2F */ FieldScriptWriteActorFlags4,
    /* 0x30 */ FieldScriptJumpIfCurrentActorScriptFlags1,
    /* 0x31 */ FieldScriptJumpIfCurrentActorScriptFlags2,
    /* 0x32 */ FieldScriptJumpIfCurrentActorFlags1,
    /* 0x33 */ FieldScriptJumpIfCurrentActorFlags2,
    /* 0x34 */ FieldScriptJumpIfActorScriptFlags1,
    /* 0x35 */ FieldScriptJumpIfActorScriptFlags2,
    /* 0x36 */ FieldScriptJumpIfActorFlags1,
    /* 0x37 */ FieldScriptJumpIfActorFlags2,
    /* 0x38 */ FieldScriptWriteActorDistance,
    /* 0x39 */ FieldScriptSetPolarVectorScale,
    /* 0x3A */ FieldScriptSetPartyFrMaskBit,
    /* 0x3B */ FieldScriptClearPartyFrMaskBit,
    /* 0x3C */ FieldScriptSetGearModelAnimation,
    /* 0x3D */ FieldScriptSetLightDirection,
    /* 0x3E */ FieldScriptSetLightColor,
    /* 0x3F */ FieldScriptSetBackgroundColor,
    /* 0x40 */ FieldScriptVMHandlerWriteLineScrollByte,
    /* 0x41 */ FieldScriptPartyMemberRideGear,
    /* 0x42 */ FieldScriptPartyMemberDisembarkGear,
    /* 0x43 */ FieldScriptVMForcePlayerWalk,
    /* 0x44 */ FieldScriptVMResetPartyMovement,
    /* 0x45 */ FieldScriptSetDefaultAnimationId,
    /* 0x46 */ FieldScriptSetActorModelDrivenMotion,
    /* 0x47 */ FieldScriptSetGearUpdateAngle,
    /* 0x48 */ FieldScriptSetCameraRotation,
    /* 0x49 */ FieldScriptClearParentActor,
    /* 0x4A */ FieldScriptLoadSpecialAnimArchive,
    /* 0x4B */ FieldScriptLoadSpecialAnimFile,
    /* 0x4C */ FieldScriptSetInvertedAnimationIdAndClearFlag,
    /* 0x4D */ FieldScriptSetInvertedAnimationId,
    /* 0x4E */ FieldScriptFreeSpecialAnimFile,
    /* 0x4F */ FieldScriptVMEnableMenu,
    /* 0x50 */ FieldScriptVMDisableMenu,
    /* 0x51 */ FieldScriptEnableCompass,
    /* 0x52 */ FieldScriptDisableCompass,
    /* 0x53 */ FieldScriptVMUnlockPlayerUi,
    /* 0x54 */ FieldScriptVMLockPlayerUi,
    /* 0x55 */ FieldScriptVMHandlerRequestMainMenu,
    /* 0x56 */ FieldScriptVMHandlerRequestMemberChange,
    /* 0x57 */ FieldScriptVMHandlerRequestLoadGameMenu,
    /* 0x58 */ FieldScriptVMHandlerRequestNameEntry,
    /* 0x59 */ FieldScriptVMHandlerOpenShop,
    /* 0x5A */ FieldScriptVMHandlerRequestGearShop,
    /* 0x5B */ FieldScriptSetActorUpdateAngle,
    /* 0x5C */ FieldScriptVMHandlerUpdateActorModelSlot,
    /* 0x5D */ FieldScriptPlaySoundOnPair3WithLevels,
    /* 0x5E */ FieldScriptSetSpriteBlendMode,
    /* 0x5F */ FieldScriptSetCurrentActorColors,
    /* 0x60 */ FieldScriptStartStream,
    /* 0x61 */ FieldScriptWaitForStreamReady,
    /* 0x62 */ FieldScriptSetSoundElementVolume,
    /* 0x63 */ FieldScriptSetSoundElementPan,
    /* 0x64 */ FieldScriptWaitSoundElementStopped,
    /* 0x65 */ FieldScriptPlaySoundOnPair,
    /* 0x66 */ FieldScriptPlaySoundOnPairWithLevels,
    /* 0x67 */ FieldScriptStartStepStream,
    /* 0x68 */ FieldScriptVMHandlerWalkPlayerToPosition,
    /* 0x69 */ FieldScriptWriteCharacterWeight,
    /* 0x6A */ FieldScriptSetOtIndex,
    /* 0x6B */ FieldScriptSetCharacterWeight,
    /* 0x6C */ FieldScriptClearControllerFlag,
    /* 0x6D */ FieldScriptInitializeCameraFromScene,
    /* 0x6E */ FieldScriptSetSceneAngleY,
    /* 0x6F */ FieldScriptSetRotationVector,
    /* 0x70 */ FieldScriptSetScreenShakeMode,
    /* 0x71 */ FieldScriptVMHandlerWriteActorRotation,
    /* 0x72 */ FieldScriptVMHandlerWriteInterpolatedAngle,
    /* 0x73 */ FieldScriptVMHandlerWriteDistance2D,
    /* 0x74 */ FieldScriptVMHandlerDebugPrintVariable,
    /* 0x75 */ FieldScriptVMHandlerWriteActorRotationByIndex,
    /* 0x76 */ FieldScriptVMHandlerWriteDistance3D,
    /* 0x77 */ FieldScriptScreenImageHandler,
    /* 0x78 */ FieldScriptNoOpHandler3,
    /* 0x79 */ FieldScriptNoOpHandler2,
    /* 0x7A */ FieldScriptNoOpHandler1,
    /* 0x7B */ FieldScriptNoOpHandler8,
    /* 0x7C */ FieldScriptNoOpHandler5,
    /* 0x7D */ FieldScriptNoOpHandler6,
    /* 0x7E */ FieldScriptNoOpHandler7,
    /* 0x7F */ FieldScriptWaitForTransitionBusyFlag,
    /* 0x80 */ FieldScriptSetPanoramaImage,
    /* 0x81 */ FieldScriptSetPanoramaHorizon,
    /* 0x82 */ FieldScriptSetPanoramaColors,
    /* 0x83 */ FieldScriptVMHandlerChangeGameState,
    /* 0x84 */ FieldScriptVMHandlerStartBattleWithResumeMap,
    /* 0x85 */ FieldScriptWriteStreamFramePosition,
    /* 0x86 */ FieldScriptSetSuppressPanorama,
    /* 0x87 */ FieldScriptVMHandlerWaitForFieldRequest,
    /* 0x88 */ FieldScriptSetDistanceLightColor,
    /* 0x89 */ FieldScriptSetDistanceLightPosition,
    /* 0x8A */ FieldScriptSetSoundProximitySource,
    /* 0x8B */ FieldScriptWritePartySlotOfActor,
    /* 0x8C */ FieldScriptSetSoundElementVolumeFade,
    /* 0x8D */ FieldScriptSetSoundElementMask,
    /* 0x8E */ FieldScriptSetScreenScroll,
    /* 0x8F */ FieldScriptInitializeParticleSystemByActorIndex,
    /* 0x90 */ FieldScriptInitializeParticleBank,
    /* 0x91 */ FieldScriptSetParticleBankPosition,
    /* 0x92 */ FieldScriptSetParticleBankPhysics,
    /* 0x93 */ FieldScriptSetParticleBankParameters,
    /* 0x94 */ FieldScriptSetParticleBankScale,
    /* 0x95 */ FieldScriptSetParticleBankColor,
    /* 0x96 */ FieldScriptParticlesInitialize,
    /* 0x97 */ FieldScriptStopParticleActor,
    /* 0x98 */ FieldScriptSetSoundMaxDistance,
    /* 0x99 */ FieldScriptSetMainMenuMode,
    /* 0x9A */ FieldScriptSetActorColors,
    /* 0x9B */ FieldScriptStartFade1,
    /* 0x9C */ FieldScriptStartFade2,
    /* 0x9D */ FieldScriptStartFade3,
    /* 0x9E */ FieldScriptSetClipDimensions,
    /* 0x9F */ FieldScriptSetCharacterLocked,
    /* 0xA0 */ FieldScriptStartStreamWithSeds,
    /* 0xA1 */ FieldScriptSetCharacterGear,
    /* 0xA2 */ FieldScriptWaitForWdsBankLoad,
    /* 0xA3 */ FieldScriptStoreOrRestoreScreenImage,
    /* 0xA4 */ FieldScriptRestoreAllGearHpAndFuel,
    /* 0xA5 */ FieldScriptSetParticleBankMotion,
    /* 0xA6 */ FieldScriptSetActorTexPosition,
    /* 0xA7 */ FieldScriptSetActorTexPositionPair,
    /* 0xA8 */ FieldScriptWriteCurCameraTarget,
    /* 0xA9 */ FieldScriptWriteCurCameraPosition,
    /* 0xAA */ FieldScriptSetPlayerActorIndexMirror,
    /* 0xAB */ FieldScriptVMHandlerIncreasePartyGearHp,
    /* 0xAC */ FieldScriptVMHandlerDecreasePartyGearHp,
    /* 0xAD */ FieldScriptVMHandlerWritePartyMemberHp,
    /* 0xAE */ FieldScriptSetJumpButtonAction,
    /* 0xAF */ FieldScriptTransformPointByGearModelMatrix,
    /* 0xB0 */ FieldScriptLoadWdsSoundFile,
    /* 0xB1 */ FieldScriptInitSpriteSheet,
    /* 0xB2 */ FieldScriptVMHandlerSetPartyMemberHp,
    /* 0xB3 */ FieldScriptVMHandlerSetPartyMemberMp,
    /* 0xB4 */ FieldScriptVMHandlerWritePartyMemberMp,
    /* 0xB5 */ FieldScriptVMHandlerAbortWalk,
    /* 0xB6 */ FieldScriptSetPlayerActor,
    /* 0xB7 */ FieldScriptSetGearToggleBlockedOverride,
    /* 0xB8 */ FieldScriptSetSoundEffectBank,
    /* 0xB9 */ FieldScriptWriteWorldMapScriptPosition,
    /* 0xBA */ FieldScriptSetWorldMapScriptPosition,
    /* 0xBB */ FieldScriptWriteWorldMapState,
    /* 0xBC */ FieldScriptSetWorldMapState,
    /* 0xBD */ FieldScriptSetParticleBankRangeMode,
    /* 0xBE */ FieldScriptEnableTextRender,
    /* 0xBF */ FieldScriptStartBattling,
    /* 0xC0 */ FieldScriptWriteBattleResultCode,
    /* 0xC1 */ FieldScriptWritePartySpriteAnimSignal,
    /* 0xC2 */ FieldScriptInitializeParticleSystem,
    /* 0xC3 */ FieldScriptVMHandlerHideActorSpriteAndShadow,
    /* 0xC4 */ FieldScriptVMHandlerHideActorSpriteAndShadowById,
    /* 0xC5 */ FieldScriptAttachActorToGearJoint,
    /* 0xC6 */ FieldScriptAddPartyMember,
    /* 0xC7 */ FieldScriptWriteCharacterGearId,
    /* 0xC8 */ FieldScriptSetParticleBankDirections0,
    /* 0xC9 */ FieldScriptSetParticleBankDirections4,
    /* 0xCA */ FieldScriptVMHandlerReleaseActorModel,
    /* 0xCB */ FieldScriptVMHandlerStepStream,
    /* 0xCC */ FieldScriptVMHandlerWaitWhileFieldModeSet,
    /* 0xCD */ FieldScriptVMHandlerStoreDiscNumber,
    /* 0xCE */ FieldScriptVMHandlerSetGearObjectCapacity,
    /* 0xCF */ FieldScriptVMHandlerRequestMemberChangeWithMap,
    /* 0xD0 */ FieldScriptCopyCharacter,
    /* 0xD1 */ FieldScriptUnlockHyperMode,
    /* 0xD2 */ FieldScriptNoOp3,
    /* 0xD3 */ FieldScriptWriteScaledU16Pair,
    /* 0xD4 */ FieldScriptHandleSpriteOperations,
    /* 0xD5 */ FieldScriptWriteWaypointModelPosition,
    /* 0xD6 */ FieldScriptWriteDriftModelPosition,
    /* 0xD7 */ FieldScriptSetDriftModelPosition,
    /* 0xD8 */ FieldScriptSetFogDisabled,
    /* 0xD9 */ FieldScriptSetAlternatePadAngles,
    /* 0xDA */ FieldScriptVMHandlerRequestDiscChange,
    /* 0xDB */ FieldScriptVMHandlerRestoreCharacterHpAndMp,
    /* 0xDC */ FieldScriptSetActorModelSpriteRow,
    /* 0xDD */ FieldScriptRunPaletteFade,
    /* 0xDE */ FieldScriptSetCharacterStatusFlags,
    /* 0xDF */ FieldScriptSetScreenMode,
    /* 0xE0 */ FieldScriptSetPauseDisabled,
    /* 0xE1 */ FieldScriptCopyGear,
    /* 0xE2 */ FieldScriptSoftReset,
};

// Store instruction pointer + 5 on stack
void FieldScriptVMHandlerCallScript(void) {
    if (g_FieldScriptVMCurActor->flags12C.fields.scriptStackDepth != SCRIPT_MAX_STACK_SIZE) {
        g_FieldScriptVMCurActor->scriptPointersStack[g_FieldScriptVMCurActor->flags12C.fields.scriptStackDepth] = g_FieldScriptVMCurActor->scriptInstructionPointer + 5;
        g_FieldScriptVMCurActor->scriptInstructionPointer = FieldScriptVMGetInstructionArgument(1);
        g_FieldScriptVMCurActor->flags12C.fields.scriptStackDepth++;
        return;
    }

    // Error
    if (g_FieldSystemMode == SYSTEM_MODE_PC_HDD) {
        FontPrintfThunk(g_FieldScriptVMStackErrorFormat, g_FieldCurActorIndex);
    }
    g_FieldScriptVMStopFlag = 1;
}

// Store instruction pointer + 3 on stack
void FieldScriptVMHandlerCallScriptShort(void) {
    if (g_FieldScriptVMCurActor->flags12C.fields.scriptStackDepth != SCRIPT_MAX_STACK_SIZE) {
        g_FieldScriptVMCurActor->scriptPointersStack[g_FieldScriptVMCurActor->flags12C.fields.scriptStackDepth] = g_FieldScriptVMCurActor->scriptInstructionPointer + 3;
        g_FieldScriptVMCurActor->scriptInstructionPointer = FieldScriptVMGetInstructionArgument(1);
        g_FieldScriptVMCurActor->flags12C.fields.scriptStackDepth++;
        return;
    }
    
    // Error
    if (g_FieldSystemMode == SYSTEM_MODE_PC_HDD) {
        FontPrintfThunk(g_FieldScriptVMStackErrorFormat, g_FieldCurActorIndex);
    }
    g_FieldScriptVMStopFlag = 1;
}

// Restore instruction pointer from stack
void FieldScriptVMHandlerReturn(void) {
    // Error, invalid stack value
    if (!g_FieldScriptVMCurActor->flags12C.fields.scriptStackDepth) {
        if (g_FieldSystemMode == SYSTEM_MODE_PC_HDD) {
            FontPrintfThunk(g_FieldScriptVMStackErrorFormat, g_FieldCurActorIndex);
        }
        g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].priority = ACTOR_SCRIPT_PRIORITY_NONE;
        g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].scriptId = ACTOR_SCRIPT_SCRIPT_ID_NONE;
        g_FieldScriptVMScriptEndFlag = 1;
        g_FieldScriptVMStopFlag = 1;
        return;
    }
    
    g_FieldScriptVMCurActor->flags12C.fields.scriptStackDepth--;
    g_FieldScriptVMCurActor->scriptInstructionPointer = g_FieldScriptVMCurActor->scriptPointersStack[g_FieldScriptVMCurActor->flags12C.fields.scriptStackDepth];
}

void FieldScriptVMHandlerResetScriptSlots(void) {
    int i;
    
    for (i = 0; i < ACTOR_MAX_NUM_SCRIPTS; i++) {
        g_FieldScriptVMCurActor->scripts[i].waitTimer = 0;
        g_FieldScriptVMCurActor->scripts[i].state = SCRIPT_STATE_IDLE;
        g_FieldScriptVMCurActor->scripts[i].priority = ACTOR_SCRIPT_PRIORITY_NONE;
        g_FieldScriptVMCurActor->scripts[i].currentIP = ACTOR_SCRIPT_CURRENT_IP_NONE;
        g_FieldScriptVMCurActor->scripts[i].isInUse = 0;
        g_FieldScriptVMCurActor->scripts[i].scriptId = ACTOR_SCRIPT_SCRIPT_ID_NONE;
        g_FieldScriptVMCurActor->scripts[i].moveFramesLeft = FIELD_MOVE_FRAMES_UNSET;
        g_FieldScriptVMCurActor->scripts[i].moveMode = FIELD_MOVE_MODE_POSITION;
    }

    g_FieldScriptVMCurActor->curScriptIndex = 0;
    g_FieldScriptVMCurActor->waitScriptIndex = 0;
    g_FieldScriptVMCurActor->dialogFlags = 0;
    g_FieldScriptVMStopFlag = 1;
    g_FieldScriptVMCurActor->flags12C.fields.scriptStackDepth = 0;
}

// Yield / Stop, but change IP conditionally
void FieldScriptVMHandlerStopAndRetargetQueuedScripts(void) {
    int i;

    for (i = 0; i < ACTOR_MAX_NUM_SCRIPTS; i++) {
        if (g_FieldScriptVMCurActor->scripts[i].priority == ACTOR_SCRIPT_PRIORITY_UPDATE) {
            g_FieldScriptVMCurActor->scripts[i].currentIP = FieldScriptGetBytecodeOffset(g_FieldCurActorIndex, ACTOR_ROUTINE_UPDATE);
        }
    }

    g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].priority = ACTOR_SCRIPT_PRIORITY_NONE;
    g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].scriptId = ACTOR_SCRIPT_SCRIPT_ID_NONE;
    g_FieldScriptVMStopFlag = 1;
}

// Yield / Stop Handler
void FieldScriptVMHandlerEndScript(void) {
    g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].priority = ACTOR_SCRIPT_PRIORITY_NONE;
    g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].scriptId = ACTOR_SCRIPT_SCRIPT_ID_NONE;
    g_FieldScriptVMScriptEndFlag = 1;
    g_FieldScriptVMStopFlag = 1;
}

void FieldScriptVMHandlerConditionalJmp(void) {
    int nValue2;
    int nValue1;
    int nArgumentsType;
    int nCondCheck;
    int nCondResult;
    int nConditionType;

    nValue2 = 0;
    nValue1 = 0;
    nArgumentsType = SCRIPT_READ_U8_REL(5) & FIELD_SCRIPT_VM_OPERANDS_MASK;
    switch (nArgumentsType) {
    case FIELD_SCRIPT_VM_OPERANDS_VAR_VAR:
        nValue1 = FieldScriptVMGetVariableValue(FieldScriptVMGetInstructionArgument(1) & 0xFFFF);
        nValue2 = FieldScriptVMGetVariableValue(FieldScriptVMGetInstructionArgument(3) & 0xFFFF);
        if (FieldScriptVMGetVariableSign(FieldScriptVMGetInstructionArgument(1) & 0xFFFF) != FIELD_SCRIPT_VM_VAR_SIGNED) {
            nValue2 = (u_short)nValue2;
        } else {
            nValue2 = (short)nValue2;
        }
        break;
    case FIELD_SCRIPT_VM_OPERANDS_VAR_IMM:
        nValue1 = FieldScriptVMGetVariableValue(FieldScriptVMGetInstructionArgument(1) & 0xFFFF);
        nValue2 = FieldScriptVMGetInstructionArgumentS16(3);
        if (FieldScriptVMGetVariableSign(FieldScriptVMGetInstructionArgument(1) & 0xFFFF) != FIELD_SCRIPT_VM_VAR_SIGNED) {
            nValue2 = (u_short)nValue2;
        }
        break;
    case FIELD_SCRIPT_VM_OPERANDS_IMM_VAR:
        nValue1 = FieldScriptVMGetInstructionArgumentS16(1);
        nValue2 = FieldScriptVMGetVariableValue(FieldScriptVMGetInstructionArgument(3) & 0xFFFF);
        if (FieldScriptVMGetVariableSign(FieldScriptVMGetInstructionArgument(3) & 0xFFFF) != FIELD_SCRIPT_VM_VAR_SIGNED) {
            nValue1 = (u_short)nValue1;
        }
        break;
    case FIELD_SCRIPT_VM_OPERANDS_IMM_IMM:
        nValue1 = FieldScriptVMGetInstructionArgumentS16(1);
        nValue2 = FieldScriptVMGetInstructionArgumentS16(3);
        break;
    }
    
    nCondResult = 0;
    nConditionType = SCRIPT_READ_U8_REL(5) & FIELD_SCRIPT_VM_COND_MASK;
    switch (nConditionType) {
        case FIELD_SCRIPT_VM_COND_EQUAL:
            if (nValue1 == nValue2) nCondResult++;
            break;
        case FIELD_SCRIPT_VM_COND_NOT_EQUAL2:
            if (nValue1 != nValue2) nCondResult++;
            break;
        case FIELD_SCRIPT_VM_COND_GT:
            nCondCheck = nValue2 < nValue1;
            if (nCondCheck) nCondResult++;
            break;
        case FIELD_SCRIPT_VM_COND_LT:
            nCondCheck = nValue1 < nValue2;
            if (nCondCheck) nCondResult++;
            break;
        case FIELD_SCRIPT_VM_COND_GTE:
            if (nValue1 >= nValue2) nCondResult++;
            break;
        case FIELD_SCRIPT_VM_COND_LTE:
            if (nValue2 >= nValue1) nCondResult++;
            break;
        case FIELD_SCRIPT_VM_COND_AND:
            nCondCheck = nValue1 & nValue2;
            if (nCondCheck) nCondResult++;
            break;
        case FIELD_SCRIPT_VM_COND_NOT_EQUAL:
            if (nValue1 != nValue2) nCondResult++;
            break;
        case FIELD_SCRIPT_VM_COND_OR:
            nCondCheck = nValue1 | nValue2;
            if (nCondCheck) nCondResult++;
            break;
        case FIELD_SCRIPT_VM_COND_AND2:
            nCondCheck = nValue1 & nValue2;
            if (nCondCheck) nCondResult++;
            break;
        case FIELD_SCRIPT_VM_COND_AND_NOT:
            nCondCheck = ~nValue1 & nValue2;
            if (nCondCheck) nCondResult++;
            break;
    }
    
    if (nCondResult == 1) {
        g_FieldScriptVMCurActor->scriptInstructionPointer = g_FieldScriptVMCurActor->scriptInstructionPointer + 8;
    } else {
        g_FieldScriptVMCurActor->scriptInstructionPointer = FieldScriptVMGetInstructionArgument(6);
    }
}

void FieldScriptVMHandlerJmp(void) {
    g_FieldScriptVMCurActor->scriptInstructionPointer = FieldScriptVMGetInstructionArgument(1);
}

void FieldScriptVMHandlerExtendInstructionLimit(void) {
    g_FieldScriptMaxInstructionCount += FIELD_SCRIPT_VM_INSTRUCTION_LIMIT_EXTEND;
    g_FieldScriptVMCurActor->scriptInstructionPointer++;
}

int FieldScriptVMRun(int maxInstructionCount) {
    int nInstructionCount;
    u_short nInstructionPointer;
    u_char nHandlerIndex;

    g_FieldScriptVMStopFlag = 0;
    g_FieldScriptMaxInstructionCount = maxInstructionCount;

    for (nInstructionCount = 0; nInstructionCount < g_FieldScriptMaxInstructionCount; nInstructionCount++) {
        if (nInstructionCount > FIELD_SCRIPT_VM_INSTRUCTION_LIMIT) {
            if (g_FieldSystemMode == SYSTEM_MODE_PC_HDD) {
                FontPrintfThunk("EVENTLOOP ERROR ACT=%d\n", g_FieldCurActorIndex); // Error printing
            }
            return;
        }
        nInstructionPointer = g_FieldScriptVMCurActor->scriptInstructionPointer;
        nHandlerIndex = SCRIPT_READ_U8(nInstructionPointer);
        g_FieldScriptVMHandlers[nHandlerIndex]();

        if (g_FieldScriptVMScriptEndFlag == 0) {
            g_FieldScriptMaxInstructionCount = FIELD_SCRIPT_VM_INSTRUCTION_LIMIT_NONE;
        }

        // Various exit checks
        if ((g_FieldEntryRoutineFinished != 0 && (g_FieldScriptBattleGate == FIELD_GATE_OPEN ||  g_FieldWorldMapGate == FIELD_GATE_OPEN ||  g_FieldMapTransitionGate == FIELD_GATE_OPEN))) {
            return;
        }

        if (g_FieldScriptVMStopFlag == 1 && g_FieldScriptVMScriptEndFlag == g_FieldScriptVMStopFlag) {
            return;
        }

    }

}

// Gives every actor a turn: its lowest-priority-number script slot runs until it yields.
void FieldScriptRunActorRoutines(void) {
    int i;
    int j;
    int nActorCount;
    int nMinPriority;
    u_short nInstructionPointer;
    ActorData* pActor;

    if (g_FieldMode == FIELD_MODE_PLAYBACK) {
        nActorCount = 1;
    } else {
        nActorCount = g_FieldActiveActorCount;
    }
    g_FieldPlayerInputEnabled = 0;
    g_FieldTextBoxOpenCount = 0;

    for (i = 0; i < nActorCount; i++) {
        if (!(g_FieldActors[i].status & 0xF00)) {
            continue;
        }

        if (g_FieldActors[i].pActorData->flags & ACTOR_SCRIPT_FLAG_EXCLUDE_ROUTINE) {
            continue;
        }

        if (g_FieldEntryRoutineFinished != 0 && (g_FieldScriptBattleGate == FIELD_GATE_OPEN || g_FieldWorldMapGate == FIELD_GATE_OPEN || g_FieldMapTransitionGate == FIELD_GATE_OPEN)) {
            return;
        }

        g_FieldScriptVMCurFieldActor = &g_FieldActors[i];
        g_FieldCurActorIndex = i;
        g_FieldScriptVMCurActor = g_FieldScriptVMCurFieldActor->pActorData;
        g_FieldScriptVMCurActor->scriptFlags.flags &= ~0x1000000;

        // Pick the script slot with the lowest priority
        nMinPriority = ACTOR_SCRIPT_PRIORITY_NONE;
        if (g_FieldPartyMoveInProgress != 0) {
            for (j = 0; j < MAX_PARTY_MEMBERS; j++) {
                if (g_FieldPartyActorSlots[j] != ACTOR_ID_INVALID && g_FieldPartyActorSlots[j] == i) {
                    goto next_actor;
                }
            }
        }

        for (j = 0; j < ACTOR_MAX_NUM_SCRIPTS; j++) {
            if (g_FieldScriptVMCurActor->scripts[j].priority <= nMinPriority) {
                nMinPriority = g_FieldScriptVMCurActor->scripts[j].priority;
                g_FieldScriptVMCurActor->curScriptIndex = j;
            }
        }

        if (nMinPriority == ACTOR_SCRIPT_PRIORITY_NONE) {
            nInstructionPointer = FieldScriptGetBytecodeOffset(i, ACTOR_ROUTINE_UPDATE);
            pActor = g_FieldScriptVMCurActor;
            pActor->scripts[0].currentIP = nInstructionPointer;
            pActor->curScriptIndex = 0;
            pActor->scripts[0].priority = ACTOR_SCRIPT_PRIORITY_UPDATE;
        }

        nInstructionPointer = g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].currentIP;
        g_FieldScriptVMScriptEndFlag = 1;
        g_FieldScriptVMCurActor->scriptInstructionPointer = nInstructionPointer;
        if (!(g_FieldScriptVMCurActor->scriptFlags.flags & FIELD_SCRIPT_FLAG_DISABLED)) {
            FieldScriptVMRun(FIELD_SCRIPT_VM_ACTOR_INSTRUCTION_LIMIT);
        }
        g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].currentIP = g_FieldScriptVMCurActor->scriptInstructionPointer;

    next_actor:
        ;
    }
}

// Changes current actor to the top of the field actor array and runs a script routine on it
void FieldScriptRunFirstActorRoutine(int scriptRoutineIndex) {
    int i;
    ActorData* pNewActor;

    // Change current actor to the first actor in the list
    g_FieldScriptVMCurFieldActor = g_FieldActors;
    g_FieldScriptVMCurActor = g_FieldScriptVMCurFieldActor->pActorData;
    pNewActor = HeapAlloc(sizeof(ActorData), 0x1);
    *pNewActor = *g_FieldScriptVMCurFieldActor->pActorData;

    // Reset all event slots
    for (i = 0; i < ACTOR_MAX_NUM_SCRIPTS; i++) {
        g_FieldScriptVMCurActor->scripts[i].waitTimer = 0;
        g_FieldScriptVMCurActor->scripts[i].state = SCRIPT_STATE_IDLE;
        g_FieldScriptVMCurActor->scripts[i].priority = ACTOR_SCRIPT_PRIORITY_NONE;
        g_FieldScriptVMCurActor->scripts[i].currentIP = ACTOR_SCRIPT_CURRENT_IP_NONE;
        g_FieldScriptVMCurActor->scripts[i].isInUse = 0x0;
        g_FieldScriptVMCurActor->scripts[i].scriptId = ACTOR_SCRIPT_SCRIPT_ID_NONE;
        g_FieldScriptVMCurActor->scripts[i].moveFramesLeft = FIELD_MOVE_FRAMES_UNSET;
        g_FieldScriptVMCurActor->scripts[i].moveMode = FIELD_MOVE_MODE_POSITION;
    }
    
    g_FieldCurActorIndex = 0;
    g_FieldEntryRoutineFinished = 0;
    g_FieldScriptVMScriptEndFlag = 0;

    // Run entry point routine
    g_FieldScriptVMCurActor->scriptInstructionPointer = FieldScriptGetBytecodeOffset(0, scriptRoutineIndex);
    FieldScriptVMRun(FIELD_SCRIPT_VM_INSTRUCTION_LIMIT_NONE);
    g_FieldEntryRoutineFinished = 1;

    // Running VM bytecode will likely have changed some fields, so they are copied back into the top
    // of the actor array.
    *g_FieldScriptVMCurFieldActor->pActorData = *pNewActor;
    HeapFree(pNewActor);
}

void FieldScriptRunFirstActorRoutine3(void) {
    g_FieldScriptRoutineRunning = 1;
    FieldScriptRunFirstActorRoutine(ACTOR_ROUTINE_TOUCH);
    FieldPartyApplyGearRideChanges();
    g_FieldScriptRoutineRunning = 0;
}


// Restore the models' animations on return to the field, then apply the screen
// shake to the actors the scripts are not moving
void FieldRestoreActorsOnReturn(void) {
    int i;
    ActorData* pActorData;
    VECTOR unused; // the original frame has 16 bytes nothing touches

    if (!g_GamePartySkinsInitialized) {
        return;
    }

    FieldScriptRunFirstActorRoutine(ACTOR_ROUTINE_TALK);
    FieldPartyRestoreGearFlags();

    for (i = 0; i < g_FieldActorModelSlotCount; i++) {
        LibGearSetModelAnimation(i, 0, g_FieldModelAnimationIds[i]);
    }

    pActorData = g_FieldActors[g_PlayerActorIndex].pActorData;
    i = pActorData->canInteract;
    if (i != ACTOR_ID_INVALID) {
        pActorData->position.vy -= 8;
    }

    for (i = 0; i < g_FieldNumActors; i++) {
        if (i < g_FieldActiveActorCount) {
            if (g_FieldActors[i].pActorData->flags12C.fields.extraRotationAxis) {
                continue;
            }
        } else if ((g_FieldScreenShakeMode & FIELD_SCREEN_SHAKE_MODE_MASK) == 0) {
            g_FieldActors[i].transformMatrix.t[0] += g_FieldState.screenShakeOffset.vx;
            g_FieldActors[i].transformMatrix.t[1] += g_FieldState.screenShakeOffset.vy;
            g_FieldActors[i].transformMatrix.t[2] += g_FieldState.screenShakeOffset.vz;
        }

        if ((g_FieldScreenShakeMode & FIELD_SCREEN_SHAKE_MODE_MASK) == 1) {
            g_FieldActors[i].transformMatrix.t[0] += g_FieldState.screenShakeOffset.vx;
            g_FieldActors[i].transformMatrix.t[1] += g_FieldState.screenShakeOffset.vy;
            g_FieldActors[i].transformMatrix.t[2] += g_FieldState.screenShakeOffset.vz;
        }
    }
}

void FieldLoadActorAnimationFiles(void) {
    ActorData* pActor;
    FieldActor* pFieldActors;
    int i;
    void* pData;

    if (g_GamePartySkinsInitialized) {
        // Read animation files
        for (i = 0; i < g_FieldActiveActorCount; i++) {
            ArchiveSetIndex(ARCHIVE_DIR_FIELD, 0x0);
            pActor = g_FieldActors[i].pActorData;
            if (pActor->specialAnimArchiveIndex != -1) {
                g_FieldScriptVMCurActor = pActor;
                pData = HeapAlloc(ArchiveDecodeAlignedSize(pActor->specialAnimArchiveIndex, pActor) + 8, 0x0);
                g_FieldScriptVMCurActor->pSpecialAnimFile = pData;
                ArchiveReadFileToBuffer(g_FieldScriptVMCurActor->specialAnimArchiveIndex, pData, 0, CdlModeSpeed); // Read from disc into buffer
                ArchiveCdDataSync(0);
            }
        }

        // Set Special animation file
        for (i = 0; i < g_FieldActiveActorCount; i++) {
            pFieldActors = g_FieldActors;
            pActor = pFieldActors[i].pActorData;
            if (pActor->specialAnimArchiveIndex != -1) {
                SpriteSetSpecialAnimFile(pFieldActors[i].pSpriteData, pActor->pSpecialAnimFile);
            }
        }
        
        FieldRestoreActorAnimStates();
        
        if (g_FieldEffects.distortion.isActive) {
            FieldDistortionInitialize(1);
        }
        
        FieldScriptMemoryWriteU16(0x10, 0x0);
        FieldScriptWritePartyMemberIDs();

        // Apply rotation and scale
        for (i = 0; i < g_FieldActiveActorCount; i++) {
            FieldActorApplyRotationAndScale(i);
        }
    }
}

extern void FieldRestoreStateFromSaveBlock(void);
extern void FieldCreateActorSprite(int actorIndex, int spriteId, void* pAnimFile, int modelKind, int clutIndex, int spriteVariant,
                          int skipAnimTick);

#define SPRITE_TEX_POSITIONS(i) (g_FieldActors[i].pSpriteData->pAnimState->pTexPositions)

// Builds every actor's sprite from the source its script data selected, swaps the party's
// riders onto their gear's sprites, then (on a fresh entry) runs each actor's script VM.
void FieldCreateActorSprites(void) {
    ActorData* pActor;
    FieldSpriteDataBlob* pSpriteDataBlob;
    void* pSwap;
    void* pSpriteData;
    u16 offset;
    int i;

    if (g_GamePartySkinsInitialized) {
        FieldRestoreStateFromSaveBlock();

        for (i = 0; i < g_FieldActiveActorCount; i++) {
            pActor = g_FieldActors[i].pActorData;
            if (!(pActor->spriteSource & FIELD_SPRITE_SOURCE_MAP)) {
                FieldCreateActorSprite(i, pActor->spriteId, g_PartyDataBuffers[pActor->spriteSource],
                              pActor->flags130.fields.modelKind, pActor->flags134.fields.clutIndex,
                              g_FieldActors[i].pActorData->spriteSource,
                              g_FieldActors[i].pActorData->flags134.fields.skipAnimTick);
            } else {
                FieldCreateActorSprite(i, pActor->spriteId,
                              (void*)(((FieldSpriteDataBlob*)g_FieldSpriteData)->offsets[pActor->spriteSource & FIELD_SPRITE_SOURCE_INDEX_MASK] + (s32)g_FieldSpriteData),
                              pActor->flags130.fields.modelKind, pActor->flags134.fields.clutIndex,
                              g_FieldActors[i].pActorData->spriteSource,
                              g_FieldActors[i].pActorData->flags134.fields.skipAnimTick);

            switch (g_FieldActors[i].pActorData->flags12C.fields.altTexCount) {
            case 1:
                SpriteAllocTexPositions(g_FieldActors[i].pSpriteData, 2, 0);
                SPRITE_TEX_POSITIONS(i)[1].x = g_FieldActors[i].pActorData->flags12C.fields.altTexX0;
                SPRITE_TEX_POSITIONS(i)[1].y = g_FieldActors[i].pActorData->flags130.fields.altTexY0;
                break;
            case 2:
                SpriteAllocTexPositions(g_FieldActors[i].pSpriteData, 3, 0);
                SPRITE_TEX_POSITIONS(i)[1].x = g_FieldActors[i].pActorData->flags12C.fields.altTexX0;
                SPRITE_TEX_POSITIONS(i)[1].y = g_FieldActors[i].pActorData->flags130.fields.altTexY0;
                SPRITE_TEX_POSITIONS(i)[2].x = g_FieldActors[i].pActorData->flags130.fields.altTexX1;
                SPRITE_TEX_POSITIONS(i)[2].y = g_FieldActors[i].pActorData->flags130.fields.altTexY1;
                break;
            }
            }
        }

        // A party member riding a gear shows the gear's sprite, so the two actors' sprites are
        // handed over; a rider on foot gets its own model flagged instead.
        if (g_FieldSceneReloadFlags) {
            for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
                if (g_FieldPartyActorSlots[i] != ACTOR_ID_INVALID) {
                    if (g_pGameState->gearRide[i]) {
                        FieldActor* pActors = g_FieldActors;
                        pSwap = pActors[g_FieldPartyActorSlots[i]].pSpriteData;
                        pSpriteData = pActors[g_FieldPartyGearActorIndices[i]].pSpriteData;
                        pActors[g_FieldPartyActorSlots[i]].pSpriteData = pSpriteData;
                        g_FieldActors[g_FieldPartyGearActorIndices[i]].pSpriteData = pSwap;

                        g_FieldActors[g_FieldPartyGearActorIndices[i]].pActorData->scriptFlags.flags |= FIELD_SCRIPT_FLAG_TYPE_ROBOT;
                        g_FieldActors[g_FieldPartyGearActorIndices[i]].pActorData->scriptFlags.flags &= ~(FIELD_SCRIPT_FLAG_TYPE_PEOPLE | FIELD_SCRIPT_FLAG_TYPE_PLAYER);
                        g_FieldActors[g_FieldPartyGearActorIndices[i]].status |= ACTOR_STATUS_INVISIBLE;
                    } else {
                        g_FieldActors[g_FieldPartyGearActorIndices[i]].pActorData->scriptFlags.flags |= FIELD_SCRIPT_FLAG_TYPE_PLAYER;
                        g_FieldActors[g_FieldPartyGearActorIndices[i]].pActorData->scriptFlags.flags &= ~(FIELD_SCRIPT_FLAG_TYPE_PEOPLE | FIELD_SCRIPT_FLAG_TYPE_ROBOT);
                    }
                }
            }
        }
    } else {
        FieldScriptMemoryWriteU16(0x10, 0x0);
        FieldScriptWritePartyMemberIDs();

        for (i = 0; i < g_FieldActiveActorCount; i++) {
            g_FieldScriptVMCurFieldActor = &g_FieldActors[i];
            g_FieldCurActorIndex = i;
            g_FieldScriptVMCurActor = g_FieldScriptVMCurFieldActor->pActorData;
            offset = FieldScriptGetBytecodeOffset(i, ACTOR_ROUTINE_TALK);
            g_FieldScriptVMCurActor->scriptInstructionPointer = offset;
            if (SCRIPT_READ_U8(offset) == FIELD_SCRIPT_OPCODE_END_SCRIPT) {
                g_FieldScriptVMCurActor->flags |= ACTOR_FLAG_TALK_DISABLED;
            }

            g_FieldScriptVMCurFieldActor = &g_FieldActors[i];
            g_FieldCurActorIndex = i;
            g_FieldScriptVMCurActor = g_FieldScriptVMCurFieldActor->pActorData;
            g_FieldScriptVMCurActor->scriptInstructionPointer = FieldScriptGetBytecodeOffset(i, ACTOR_ROUTINE_INIT);
        }

        for (i = 0; i < g_FieldActiveActorCount; i++) {
            g_FieldScriptVMCurFieldActor = &g_FieldActors[i];
            g_FieldCurActorIndex = i;
            g_FieldScriptSpritesBuilt = 0;
            g_FieldScriptVMScriptEndFlag = 0;
            g_FieldScriptVMCurActor = g_FieldScriptVMCurFieldActor->pActorData;
            FieldScriptVMRun(FIELD_SCRIPT_VM_INSTRUCTION_LIMIT_NONE);

            // The script chose no sprite of its own, so the actor takes the blob's first one.
            if (g_FieldScriptSpritesBuilt == 0) {
                pSpriteDataBlob = g_FieldSpriteData;
                FieldCreateActorSprite(i, 0, (void*)(pSpriteDataBlob->offsets[0] + (s32)pSpriteDataBlob), 0, 0, FIELD_SPRITE_SOURCE_MAP, 0);
                g_FieldScriptVMCurActor->flags |= ACTOR_FLAG_HIDDEN;
            }
        }
    }
}

void FieldScriptVMHandlerNop(void) {
    g_FieldScriptVMCurActor->scriptInstructionPointer++;
}

// Script files contains a sections of sign bits for variables. 
// This function is a bit of a convoluted way to check if a bit in section of data is set or not.
int FieldScriptVMGetVariableSign(int index) {
    return -((g_FieldCurScriptFile->signBits[index >> 6] & (1 << ((index >> 1) & 0x1F))) != 0);
}

int FieldScriptVMGetVariableValue(int index) {
    if (!(g_FieldCurScriptFile->signBits[index >> 6] & (1 << ((index >> 1) & 0x1F)))) {
        return (s16)g_FieldScriptMemory[index >> 1];
    } else {
        return g_FieldScriptMemory[index >> 1];
    }
}

// The counterpart of FieldScriptVMGetVariableValue. A signed and an unsigned store are the same
// instruction, so the compiler drops the test of the sign bit.
void FieldScriptMemoryWriteU16(int index, int value) {
    if (!(g_FieldCurScriptFile->signBits[index >> 6] & (1 << ((index >> 1) & 0x1F)))) {
        ((s16*)g_FieldScriptMemory)[index >> 1] = value;
    } else {
        g_FieldScriptMemory[index >> 1] = value;
    }
}

// scriptIndex here refers to the index of the script, which will (always?) correspond to an entity index
// routineIndex is an index into the offset table, which points to a bytecode routine in that script.
int FieldScriptGetBytecodeOffset(int scriptIndex, int routineIndex) {
    u_short* pOffsets;
    int nOffset;

    pOffsets = g_FieldCurScriptFile->routines[0].offsets;
    nOffset = (scriptIndex * (SCRIPT_OFFSET_TABLE_SIZE / sizeof(u_short)) + routineIndex);
    return pOffsets[nOffset];
}

void FieldScriptWritePartyMemberIDs(void) {
    FieldScriptMemoryWriteU16(SCRIPT_VAR_PARTY_MEMBER_1, g_GamePartyMembers[0]);
    FieldScriptMemoryWriteU16(SCRIPT_VAR_PARTY_MEMBER_2, g_GamePartyMembers[1]);
    FieldScriptMemoryWriteU16(SCRIPT_VAR_PARTY_MEMBER_3, g_GamePartyMembers[2]);
}

void FieldScriptSyncMemoryWithGameState(void) {
    int i;

    g_pGameState->mapNum = g_GameSceneMapNum;
    g_pGameState->wdsBankIndex = g_GameRequestedWdsBankIndex;
    g_pGameState->nextMapFlags = g_pGameState->fieldScriptMemory[SCRIPT_VAR_NEXT_MAP_FLAGS >> 1];
    g_pGameState->entryAngle = g_pGameState->fieldScriptMemory[SCRIPT_VAR_CAMERA_DIRECTION >> 1] << 9;
    FieldScriptMemoryWriteU16(SCRIPT_VAR_BATTLE_CLOCK, g_BattleClock);
    FieldScriptMemoryWriteU16(SCRIPT_VAR_DISC_CHANGE_REQUEST, g_GameDiscChangeRequest);
    FieldScriptMemoryWriteU16(SCRIPT_VAR_PLAYER_DIRECTION, FieldGetPlayerActorDirection() & 0xFFFF);
    FieldScriptMemoryWriteU16(SCRIPT_VAR_CAMERA_DIRECTION, FieldGetCameraDirection() & 0xFFFF);
    FieldScriptMemoryWriteU16(SCRIPT_VAR_SCENE_DIP, g_Scene.sceneDIP);
    FieldScriptMemoryWriteU16(SCRIPT_VAR_MAP_NUM, g_GameSceneMapNum);
    FieldScriptWritePartyMemberIDs();

    for (i = 0; i < FIELD_SCRIPT_MEMORY_SAVED_COUNT; i++) {
        g_pGameState->fieldScriptMemory[i] = g_FieldScriptMemory[i];
    }
}

// Only ever zeroed
extern s32 D_8004F2F4;

// Refreshes the script memory from the field state, and steps the script timer every 31 frames
void FieldScriptUpdateMemoryEachFrame(void) {
    int i;
    int nValue;
    int nLow;
    int nHigh;

    if (g_FieldScriptMemoryUpdateLocked == 1) {
        return;
    }

    g_FieldScriptButtonsLatched |= g_FieldP1ButtonsHeld;
    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        g_pGameState->partyMembers[i] = g_GamePartyMembers[i];
    }

    FieldScriptSyncMemoryWithGameState();
    D_8004F2F4 = 0;
    g_FieldScriptTimerFrameCounter++;

    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (g_pGameState->gearRide[i] == 1) {
            FieldScriptWritePartyMemberPosition(i);
        }
    }

    if (g_FieldScriptTimerFrameCounter >= FIELD_SCRIPT_TIMER_FRAMES_PER_STEP) {
        g_FieldScriptTimerFrameCounter = 0;

        // Count the script timer up or down
        if (!(g_FieldScriptTimerFlags & FIELD_SCRIPT_TIMER_STOPPED)) {
            nValue = FieldScriptVMGetVariableValue(SCRIPT_VAR_EVENT_TIME);
            nLow = nValue & 0xFF;
            nHigh = (nValue >> 8) & 0xFF;

            if (!(g_FieldScriptTimerFlags & FIELD_SCRIPT_TIMER_COUNT_DOWN)) {
                if (nLow != 0xFF3B) {
                    nLow++;
                    if (nLow >= 61) {
                        nLow = 0;
                        nHigh++;
                    }
                }
            } else {
                if (nLow == 0) {
                    if (nHigh != 0) {
                        nLow = 59;
                        nHigh--;
                    }
                } else {
                    nLow--;
                }
            }

            FieldScriptMemoryWriteU16(SCRIPT_VAR_EVENT_TIME, (nHigh << 8) | (nLow & 0xFF));
        }
    }

    FieldScriptMemoryWriteU16(SCRIPT_VAR_SYSTEM_TIME_LOW, g_PlayTimeSeconds | (g_PlayTimeMinutes << 8));
    FieldScriptMemoryWriteU16(SCRIPT_VAR_SYSTEM_TIME_HIGH, g_PlayTimeHours);

    FieldScriptMemoryWriteU16(SCRIPT_VAR_PLAYER_POS_X, ((s16*)&g_FieldActors[g_PlayerActorIndex].pActorData->position)[1]);
    FieldScriptMemoryWriteU16(SCRIPT_VAR_PLAYER_POS_Z, ((s16*)&g_FieldActors[g_PlayerActorIndex].pActorData->position)[5]);
    FieldScriptMemoryWriteU16(SCRIPT_VAR_PLAYER_POS_Y, ((s16*)&g_FieldActors[g_PlayerActorIndex].pActorData->position)[3]);
}

extern u8* g_WorldMapSaveCursor;
extern s32 g_SavedGearRide[3];

// Pulls the field state that FieldSaveStateToSaveBlock pushed into the save block back out, one memcpy per block,
// then each actor's rotation/status/ActorData and the script memory.
void FieldRestoreStateFromSaveBlock(void) {
    int i;
    void* pScriptWorkWords;
    ActorData* pActorData;
    FieldActor* pFieldActor;
    int nStatus;

    g_WorldMapSaveCursor = (u8*)&g_WorldMapSaveBlock;
    g_FieldNumActors = *(u8*)&g_WorldMapSaveBlock;
    g_WorldMapSaveCursor += 4;
    memcpy(&g_FieldPanorama, g_WorldMapSaveCursor, sizeof(FieldPanorama));

    g_WorldMapSaveCursor += 0x38;
    memcpy((u8*)&g_Scene + 0xC4, g_WorldMapSaveCursor, 0x74);

    g_WorldMapSaveCursor += 0x74;
    memcpy(g_FieldWalkmeshMaterialFlags, g_WorldMapSaveCursor, 0x400);

    g_WorldMapSaveCursor += 0x400;
    memcpy(&g_FieldEffects, g_WorldMapSaveCursor, 0x2E4);

    g_WorldMapSaveCursor += 0x2E4;
    memcpy(&g_CameraEye, g_WorldMapSaveCursor, 0x1C8);

    g_WorldMapSaveCursor += 0x1C8;

    for (i = 0; i < g_FieldActiveActorCount; i++) {
        pFieldActor = &g_FieldActors[i];
        memcpy(&pFieldActor->rotation, g_WorldMapSaveCursor, 8);
        g_WorldMapSaveCursor += 8;
        memcpy(&nStatus, g_WorldMapSaveCursor, 4);
        g_FieldActors[i].status = nStatus;

        pActorData = g_FieldActors[i].pActorData;
        pScriptWorkWords = pActorData->pScriptWorkWords;
        g_WorldMapSaveCursor += 0x34;
        memcpy(pActorData, g_WorldMapSaveCursor, sizeof(ActorData));
        g_FieldActors[i].pActorData->pScriptWorkWords = pScriptWorkWords;
        g_WorldMapSaveCursor += sizeof(ActorData);

        if (g_FieldActors[i].pActorData->flags134.flags & FIELD_ACTOR_HAS_TARGET_TRACK) {
            g_FieldActors[i].pActorData->pTargetTrack = HeapAlloc(sizeof(FieldActorTargetTrack), 0);
            memcpy(g_FieldActors[i].pActorData->pTargetTrack, g_WorldMapSaveCursor, sizeof(FieldActorTargetTrack));
            g_WorldMapSaveCursor += sizeof(FieldActorTargetTrack);
        }
        if (g_FieldActors[i].pActorData->flags12C.fields.hasScriptArgs) {
            g_FieldActors[i].pActorData->pScriptArgs = HeapAlloc(sizeof(FieldScriptArgs), 0);
            memcpy(g_FieldActors[i].pActorData->pScriptArgs, g_WorldMapSaveCursor, sizeof(FieldScriptArgs));
            g_WorldMapSaveCursor += sizeof(FieldScriptArgs);
        }
    }

    memcpy(g_FieldScriptMemory, g_WorldMapSaveCursor, sizeof(g_FieldScriptMemory));
    g_WorldMapSaveCursor += sizeof(g_FieldScriptMemory);
}

// Pull back the field state FieldSaveStateToSaveBlock pushed into the world map save block.
void FieldRestoreActorAnimStates(void) {
    int i;
    int nDiff;
    u8* pData;
    ActorData* pActorData;

    g_WorldMapSaveCursor = (u8*)&g_WorldMapSaveBlock;
    g_FieldNumActors = g_WorldMapSaveCursor[0];
    g_WorldMapSaveCursor += 0x3C;
    memcpy((u8*)&g_Scene + 0xC4, g_WorldMapSaveCursor, 0x74);
    g_WorldMapSaveCursor += 0x920;

    nDiff = 0;
    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (g_SavedGearRide[i] != g_pGameState->gearRide[i]) {
            nDiff++;
        }
    }

    for (i = 0; i < g_FieldActiveActorCount; i++) {
        pActorData = g_FieldActors[i].pActorData;
        pData = g_WorldMapSaveCursor;
        g_WorldMapSaveCursor += sizeof(FieldActorTargetTrack);
        if (pActorData->specialAnimArchiveIndex != -1 && pActorData->animationOverride != FIELD_ANIMATION_OVERRIDE_NONE) {
            *(u_short*)(pData + 0x20) = pActorData->animationOverride;
        }

        if (!(g_FieldActors[i].pActorData->flags & 0x1000000)) {
            if (g_FieldSceneReloadFlags == 0) {
                SpriteRestoreAnimState(g_FieldActors[i].pSpriteData, g_WorldMapSaveCursor);
            } else if (!(g_FieldActors[i].pActorData->scriptFlags.flags & (FIELD_SCRIPT_FLAG_TYPE_ROBOT | FIELD_SCRIPT_FLAG_TYPE_PLAYER)) || nDiff == 0) {
                // On a scene reload a party actor's sprite is only kept while nobody's ride changed
                SpriteRestoreAnimState(g_FieldActors[i].pSpriteData, g_WorldMapSaveCursor);
            }
        }

        g_WorldMapSaveCursor += 0x168;
        if (g_FieldActors[i].pActorData->flags134.flags & FIELD_ACTOR_HAS_TARGET_TRACK) {
            g_WorldMapSaveCursor += sizeof(FieldActorTargetTrack);
        }
        if (g_FieldActors[i].pActorData->flags12C.fields.hasScriptArgs) {
            g_WorldMapSaveCursor += sizeof(FieldScriptArgs);
        }
    }
}

// Push the field state the world map overwrites into the save block, one memcpy per
// block, then the actors' animation state and the script memory. FieldRestoreActorAnimStates
// pulls it back.
void FieldSaveStateToSaveBlock(void) {
    ActorData* pActorData;
    u8* pDst;
    SVECTOR* pRot;
    s32 nStatus;
    s32 nSaveSize;
    int i;

    g_WorldMapSaveCursor = (u8*)&g_WorldMapSaveBlock;
    *(u8*)&g_WorldMapSaveBlock = g_FieldNumActors;
    g_WorldMapSaveCursor += 4;
    memcpy(g_WorldMapSaveCursor, &g_FieldPanorama, sizeof(FieldPanorama));

    g_WorldMapSaveCursor += 0x38;
    memcpy(g_WorldMapSaveCursor, (u8*)&g_Scene + 0xC4, 0x74);

    g_WorldMapSaveCursor += 0x74;
    memcpy(g_WorldMapSaveCursor, g_FieldWalkmeshMaterialFlags, 0x400);

    g_WorldMapSaveCursor += 0x400;
    memcpy(g_WorldMapSaveCursor, &g_FieldEffects, 0x2E4);

    g_WorldMapSaveCursor += 0x2E4;
    memcpy(g_WorldMapSaveCursor, &g_CameraEye, 0x1C8);

    g_WorldMapSaveCursor += 0x1C8;

    for (i = 0; i < g_FieldActiveActorCount; i++) {
        pRot = &g_FieldActors[i].rotation;
        memcpy(g_WorldMapSaveCursor, pRot, 8);
        nStatus = (u_short)g_FieldActors[i].status;
        pDst = (g_WorldMapSaveCursor = g_WorldMapSaveCursor + 8);
        memcpy(pDst, &nStatus, 4);

        pDst = (g_WorldMapSaveCursor = g_WorldMapSaveCursor + 4);
        SpriteSaveAnimState(g_FieldActors[i].pSpriteData, pDst);

        g_WorldMapSaveCursor += 0x30;
        memcpy(g_WorldMapSaveCursor, g_FieldActors[i].pActorData, sizeof(ActorData));

        pDst = (g_WorldMapSaveCursor = g_WorldMapSaveCursor + sizeof(ActorData));
        pActorData = g_FieldActors[i].pActorData;
        if (pActorData->flags134.flags & FIELD_ACTOR_HAS_TARGET_TRACK) {
            memcpy(pDst, pActorData->pTargetTrack, sizeof(FieldActorTargetTrack));
            g_WorldMapSaveCursor += sizeof(FieldActorTargetTrack);
        }
        pActorData = g_FieldActors[i].pActorData;
        if (pActorData->flags12C.fields.hasScriptArgs) {
            memcpy(g_WorldMapSaveCursor, pActorData->pScriptArgs, sizeof(FieldScriptArgs));
            g_WorldMapSaveCursor += sizeof(FieldScriptArgs);
        }
    }

    memcpy(g_WorldMapSaveCursor, g_FieldScriptMemory, sizeof(g_FieldScriptMemory));
    g_WorldMapSaveCursor += sizeof(g_FieldScriptMemory);

    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        g_SavedGearRide[i] = g_pGameState->gearRide[i];
    }

    nSaveSize = (s32)g_WorldMapSaveCursor;
    i = (s32)&g_WorldMapSaveBlock;
    if (g_FieldSystemMode == SYSTEM_MODE_PC_HDD) {
        nSaveSize -= i;
        FontPrintfThunk("SAVESIZE=%d %x\n", nSaveSize, nSaveSize);
    }
}

void FieldCopyScreenToFadeTexture(void) {
    FieldCopyScreenToVram(0x2c0,0x100);
}

void FieldCopyScreenToVram(int x, int y) {
    RECT rect;

    rect.w = SCREEN_WIDTH;
    rect.y = 0;
    rect.x = 0;
    rect.h = SCREEN_HEIGHT;
    SetGeomScreen(512);
    MoveImage(&rect, x, y);
    FieldRenderSync();
}