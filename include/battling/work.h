#ifndef _XENO_BATTLING_WORK_H
#define _XENO_BATTLING_WORK_H

#include "common.h"

typedef union {
    /* 0x0 */ u32 flags;
    /* 0x0 */ struct {
        /* 0x0 */ u32 random : 8;
        // A second rand() 0xFF roll against actionChance0 that then passes only 3 times in 10
        // (BattleRollWorkActionFlags); nothing tests it.
        /* 0x0 */ u32 reducedActionChance0Roll : 1;
        // The outcome of the rand() 0xFF roll BattleRollWorkActionFlags takes against each
        // of the work's action chances.
        /* 0x0 */ u32 actionChance0Roll : 1;
        /* 0x0 */ u32 actionChance1Roll : 1;
        /* 0x0 */ u32 actionChance2Roll : 1;
        // The rand() & 1 coin flip BattleRollWorkActionFlags takes: BattleUpdateWorkState0 sends the
        // actor into state 1 (approach and queue messages) when it reads set and
        // into state 2 when it reads clear.
        /* 0x0 */ u32 attackRoll : 1;
        // BattleDispatchWorkState copies this bit into the actor's flags bit 1.
        /* 0x0 */ u32 setFlag2 : 1;
        /* 0x0 */ u32 pad2C : 18;
    } bits;
    /* 0x0 */ struct {
        /* 0x0 */ u16 pad2C;
        /* 0x2 */ u8 effectReactCount;
        /* 0x3 */ u8 pad2F;
    } bytes;
} BattleWorkFlags;

// BattleWork.state.
#define BATTLE_AI_STATE_WAIT 0    // stand, and counter or attack
#define BATTLE_AI_STATE_ATTACK 1  // queue attacks
#define BATTLE_AI_STATE_RETREAT 2 // move away until actionDistance apart
#define BATTLE_AI_STATE_ADVANCE 3 // move toward the target

// BattleWork.phase, the sub-state of BATTLE_AI_STATE_WAIT.
#define BATTLE_AI_PHASE_DELAY 0 // waits out the delay and then may attack
#define BATTLE_AI_PHASE_BREAK 1 // waits for the actor to drop below its break threshold

// The state of the routines that play a computer-controlled actor, one per side.
typedef struct {
    /* 0x00 */ struct BattlingActor* pOwner;
    /* 0x04 */ s16 delay;
    /* 0x06 */ u8 unk6;
    /* 0x07 */ u8 unk7;
    /* 0x08 */ u8 state;
    /* 0x09 */ u8 ticks;
    /* 0x0A */ s16 targetAngle;
    /* 0x0C */ s16 maxDistance;
    /* 0x0E */ u8 setFlag8000;
    /* 0x0F */ u8 difficulty;
    /* 0x10 */ s32 actionChance0;
    /* 0x14 */ s32 actionChance1;
    /* 0x18 */ s32 actionChance2;
    /* 0x1C */ s32 actionChance3;
    // The sub-state of state 0: 0 waits out the delay and then may attack,
    // 1 waits until the actor drops below its break threshold (BattleUpdateWorkState0).
    /* 0x20 */ s32 phase;
    /* 0x24 */ s32 breakThreshold;
    // The 2D distance the state-2 handler waits for before it takes the action
    // (rand() % 1536 + 0x100 at state entry, compared with g_BattleActorDistance2D).
    /* 0x28 */ s32 actionDistance;
    /* 0x2C */ BattleWorkFlags flags;
    // The owner's hitsTaken as of the last BattleRollWorkActionFlags, which the state-0
    // handler compares with the live one.
    /* 0x30 */ s16 savedHitsTaken;
    /* 0x32 */ u16 pad32;
} BattleWork; // Size: 0x34

// BattleWorkFlags bits, as masks of the whole word.
#define BATTLE_WORK_FLAG_ACTION_CHANCE0 0x200
#define BATTLE_WORK_FLAG_ACTION_CHANCE1 0x400
#define BATTLE_WORK_FLAG_ACTION_CHANCE2 0x800
#define BATTLE_WORK_FLAG_GUARD 0x2000 // setFlag2: the COM holds guard

// Shared by several units.
extern s32 g_BattleActorDistance2D;
extern s32 g_BattleAiTargetDistance;
extern u8 g_BattleBarTexV;
extern MATRIX g_BattleBaseMatrix;
extern s32 g_BattleButtonState;
extern s32 g_BattleButtonStateNewlyPressed;
extern s32 g_BattleButtonStatePressRepeat;
extern s32 g_BattleCameraAngleStep;
extern u8 g_BattleCameraLerpFrames;
extern VECTOR g_BattleCameraPos;
extern u8 g_BattleCameraSpinDirection;
extern u8 g_BattleControlFlags;
extern s32 g_BattleCursor0Offset;
extern s32 g_BattleCursor0Step;
extern s32 g_BattleCursor1Offset;
extern s32 g_BattleCursor1Step;
extern s32 g_BattleCursorIndex0;
extern s32 g_BattleCursorIndex1;
extern s32 g_BattleEffectGridNext;
extern s32 g_BattleElapsedFrames;
extern s32 g_BattleEntryCount;
extern u8 g_BattleEventStarted;
extern s32 g_BattleFacingAngle;
extern s32 g_BattleFloorOutlineArc;
extern u8 g_BattleFogColors; // g_BattleBackdropQuads[0].r0; retail's object names this byte itself
extern s32 g_BattleFrameCounter;
extern DR_TPAGE g_BattleHudTpagePrims[4];
extern u8 g_BattleInputEnabled;
extern u8 g_BattleIsEventBattle;
extern s32 g_BattleMode;
extern s32 g_BattleMotionSpeedScale;
extern s32 g_BattleMultiplyNodeMatrices;
extern s32 g_BattlePrevCursorIndex0;
extern s32 g_BattlePrevCursorIndex1;
extern s32 g_BattleResultSide;
extern s32 g_BattleRoundNumber;
extern u8 g_BattleRubberBandEnabled;
extern s32 g_BattleSavedScreenMode;
extern MATRIX g_BattleScaleMatrix;
extern s32 g_BattleScreenMode;
extern s32 g_BattleSlot0TextColor;
extern s32 g_BattleSlot1TextColor;
extern s32 g_BattleSlotConfirmFlags;
extern s32 g_BattleSlotConfirmLatched;
extern s32 g_BattleSpriteArchiveFreed;
extern u8 g_BattleStageLightIndex;
extern s32 g_BattleStateAdvanceRequested;
extern s32 g_BattleTextEntryCursor;
extern u8 g_BattleTextPadIndex;
extern s32 g_BattleTextPrimCount;
extern u8 g_BattleTextSpriteEntry0;
extern u8 g_BattleTextSpriteEntry1;
extern s32 g_BattleTransitionCountdown;
extern s32 g_BattleTransitionFrames;

#endif
