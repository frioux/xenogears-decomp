#include "common.h"
#include "psyq/libgte.h"
#include "psyq/gtemac.h"
#include "psyq/inline_c.h"
#include "psyq/rand.h"
#include "battling/actor.h"
#include "psyq/libgpu.h"
#include "system/controller.h"
#include "system/memory.h"
#include "battling/option.h"
#include "battling/effect.h"
#include "battling/text.h"
#include "battling/hud.h"
#include "battling/display.h"
#include "battling/mode.h"
#include "main/game.h"
#include "system/font.h"
#include "psyq/stdio.h"

/* Entries of the effect context BattleEffectInitContext allocates. */
#define BATTLE_EFFECT_ENTRY_COUNT 96
/* Points above the gauge base that make one level. */
#define BATTLE_GAUGE_POINTS_PER_LEVEL 20
/* BattleEffectSlot.drawKind: how an effect slot is moved and drawn. */
#define BATTLE_EFFECT_DRAW_HALF_STEPS 0
#define BATTLE_EFFECT_DRAW_SPRITE 1
#define BATTLE_EFFECT_DRAW_TRAIL 2
#define BATTLE_EFFECT_DRAW_LINE_SLOT 3
#define BATTLE_EFFECT_DRAW_FLICKER_TRAIL 4
#define BATTLE_EFFECT_DRAW_FLICKER_LINE 5
// BattlePartMode.mode: what the part animation does when it ends.
#define BATTLE_PART_MODE_ONCE 0 // goes on to next
#define BATTLE_PART_MODE_LOOP 1 // restarts, or goes on to next
#define BATTLE_PART_MODE_HOLD 2 // waits for BATTLE_ACTOR_FLAG_RELEASE_ANIM
#define BATTLE_PART_MODE_STAY 3 // stays on its last frame
// The id of a BATTLE_SCRIPT_ATTACK entry.
#define BATTLE_ATTACK_SHOT 0x20 // the message 3 action, labelled ETHER
#define BATTLE_ATTACK_PROJECTILE_BASE 0x20 // ids 0x21..0x26 launch effect template id - this
#define BATTLE_ATTACK_NO_TRAIL 0x40
// The id of a BATTLE_SCRIPT_EFFECT entry.
// The low bits of a hit's attack id: how the target reacts.
#define BATTLE_HIT_KIND_MASK 7
#define BATTLE_HIT_KIND_NO_LIFT 1
#define BATTLE_HIT_KIND_LIFT 2
#define BATTLE_HIT_KIND_KNOCKBACK 3
// BattleAccumulateGaugePoints: what the gauge is spent on.
#define BATTLE_GAUGE_SPEND_SHOT 1
#define BATTLE_GAUGE_SPEND_DASH 2
#define BATTLE_SCRIPT_STEP_END 0xFF
/* First byte of the script entry a step addresses. */
#define BATTLE_SCRIPT_ATTACK 0
#define BATTLE_SCRIPT_SOUNDS 1
#define BATTLE_SCRIPT_EFFECT 2
#define BATTLE_SCRIPT_CENTER 3
#define BATTLE_SCRIPT_HIDE_PART 4
#define BATTLE_SCRIPT_SHOW_PART 5
/* Effect entries spawned once per call. */
#define BATTLE_SCRIPT_EFFECT_MAX 20
// Denominator of a 0..100 percent (BATTLE_GAUGE_FRACTION_SCALE is the 0..255 one).
#define BATTLE_PERCENT_SCALE 100
// What prevPartIndex holds when the next model has to restart the part animation.
#define BATTLE_PART_INDEX_NONE 0xFF
// The most a facing turns in one frame: the step every BattleStepAngleToward call passes.
#define BATTLE_ANGLE_STEP_PER_FRAME 0x100
// A stick deflection under this is no input at all: the input handler zeroes both the angle
// and the distance it derives from the ramps.
#define BATTLE_INPUT_DEAD_ZONE 0x30
// The four input ramps run 0..this and their resultant distance is clamped to it.
#define BATTLE_INPUT_RAMP_FULL 0x100
// The lowest vy a step may reach: BattleActorApplyImpulse clamps the fall to it.
#define BATTLE_ACTOR_VY_MIN (-0x82)
// g_BattleElapsedFrames stops counting here.
#define BATTLE_ELAPSED_FRAMES_MAX 179999
// The fall speed at which a landing in state 4 bounces back instead of stopping.
#define BATTLE_ACTOR_BOUNCE_VY_MIN 0x40
// The pair is only pushed apart while they are this close: farther apart and the
// edges cannot overlap (BattlePushActorsApart reads it as g_BattleActorDistance2D too).
#define BATTLE_ACTOR_SEPARATION_RANGE_MAX 768
// g_BattleTransitionCountdown is a byte countdown, so BattleStartReplay
// saturates it at this.
#define BATTLE_TRANSITION_COUNTDOWN_MAX 255
// The camera's orbit height over the target is clamped to this, then lifted by one tile.
#define BATTLE_CAMERA_ORBIT_HEIGHT_MAX 768
// g_BattleCameraLerpFrames is re-armed to this once the three lerp divisions are done.
#define BATTLE_CAMERA_LERP_FRAMES_DEFAULT 100
// The orbit BattleOrbitCameraAroundCombatants aims the camera along: its radius is two
// thirds of the pair's separation above this base, and its height over the orbit point
// is the separation above a base of its own.
#define BATTLE_CAMERA_ORBIT_RADIUS_BASE 192
#define BATTLE_CAMERA_HEIGHT_BASE 64
// The camera target sits this far below the pair's midpoint.
#define BATTLE_CAMERA_TARGET_Y_OFFSET 160
// The camera is kept at least this far above the floor it is over, and is pushed straight
// back until it is this far from the actor.
#define BATTLE_CAMERA_FLOOR_CLEARANCE 256
#define BATTLE_CAMERA_MIN_DISTANCE 512
// The countdown value a transition pass starts at: BattleUpdateResultScreen
// resets the scratch state on it, and re-arms to it once the countdown reaches -1.
#define BATTLE_TRANSITION_PASS_START 149
// Below this countdown an actor draws the alternate model (index 0x10) instead of model 0.
#define BATTLE_TRANSITION_MODEL_SWITCH_COUNTDOWN 120
// g_BattleStageLightIndex steps through its sequence over this many rounds.
#define BATTLE_STAGE_LIGHT_ROUND_CYCLE 5
// g_BattlePromptTimer is armed to this at the round reset.
#define BATTLE_PROMPT_TIMER_DEFAULT 90
// Below these counts of g_BattlePromptTimer it shows "FIGHT!!", or the text before it.
#define BATTLE_PROMPT_FIGHT_FRAMES 30
#define BATTLE_PROMPT_READY_FRAMES 60
// Frames the finished round stays on screen.
#define BATTLE_ROUND_OVER_FRAMES 61
// Gauge fractions of BATTLE_GAUGE_FRACTION_SCALE that pick the result code: what is left at
// the end, and how much of the gauge went on shots or on dashing.
#define BATTLE_RESULT_GAUGE_HIGH 0xE0
#define BATTLE_RESULT_GAUGE_LOW 0x10
#define BATTLE_RESULT_SHOT_SPENT_FRACTION 176
#define BATTLE_RESULT_DASH_SPENT_FRACTION 160
// The second player's gauge is not let fall under this fraction in an event battle.
#define BATTLE_EVENT_GAUGE_FLOOR 0x50
// Gauge points a frame of dashing costs.
#define BATTLE_GAUGE_DASH_COST 32
// gaugeWidth of a full gauge.
#define BATTLE_GAUGE_BAR_WIDTH 128
#define BATTLE_GAUGE_FLASH_START 240
// The most stateTimer is left at.
#define BATTLE_ACTOR_STATE_TIMER_MAX 20
#define BATTLE_ACTOR_KNOCKBACK_FRAMES 60
// knockbackReentryTimer as a knockback starts, and the least at which a hit knocks back again.
#define BATTLE_ACTOR_KNOCKBACK_REENTRY_FRAMES 40
#define BATTLE_ACTOR_KNOCKBACK_REENTRY_MIN 38
// This many frames of hit reaction turn the next hit into a knockback.
#define BATTLE_ACTOR_HIT_REACTION_KNOCKBACK_FRAMES 4
// A backstep is only taken while the target is this close.
#define BATTLE_BACKSTEP_RANGE_MAX 512
// How far from the middle of the arena BattleMovePointInsideRadius lets each go.
#define BATTLE_ARENA_RADIUS 16000
#define BATTLE_CAMERA_ORBIT_ARENA_RADIUS 14848
// g_BattleTransitionCountdown as the result screen starts.
#define BATTLE_RESULT_SCREEN_FRAMES 150
// Sounds of BattlePlaySoundEffectById.
#define BATTLE_SOUND_GAUGE_DRAIN 0x2D
#define BATTLE_SOUND_GAUGE_SHORT 0x2E
// The element of BattlePlaySoundEffectByIdx for stepping into a SPLASH cell.
#define BATTLE_SOUND_ELEMENT_SPLASH 0x3A


/* Per-part entry of the sequence table at g_BattlePartModeTable: a mode and the part
   that follows this one, -1 ending the sequence. */
typedef struct {
    /* 0x0 */ u8 mode;
    /* 0x1 */ s8 next;
} BattlePartMode; // Size: 0x2

/* Draw parameters for one effect type, indexed by the caller's type id. */
typedef struct {
    /* 0x0 */ u16 dirWeight;
    /* 0x2 */ u8 drawKind;
    /* 0x3 */ u8 life;
    /* 0x4 */ u8 scale;
    /* 0x5 */ u8 mode;
    /* 0x6 */ u8 soundId;
    /* 0x7 */ u8 pad7;
} BattleEffectTemplate; // Size: 0x8

// One step of a model's script: the entry it runs, and the animation frames it runs on.
typedef struct {
    /* 0x0 */ u8 start;
    /* 0x1 */ u8 end;
    /* 0x2 */ s16 offset; // of the entry, from the start of the script block
} BattleScriptStep; // Size: 0x4

// What a step does (BATTLE_SCRIPT_*), and the one or two model vertices it does it at.
typedef struct {
    /* 0x0 */ u8 type;
    /* 0x1 */ u8 id; // the hit type and flags of an attack, the effect to spawn, or the part to hide or show
    /* 0x2 */ u8 partIndex0; // the first sound of BATTLE_SCRIPT_SOUNDS
    /* 0x3 */ u8 partIndex1; // the second sound of BATTLE_SCRIPT_SOUNDS
    /* 0x4 */ s16 vertexNumber0; // 0 is the part's origin
    /* 0x6 */ s16 vertexNumber1;
} BattleScriptEntry; // Size: 0x8
// One 0x14-byte record per battle slot. The draw code in BattleDrawFrameHud reads
// the same record's +0xC and +0x10 words.
typedef struct {
    /* 0x00 */ char* value;
    /* 0x04 */ u8 percent;
    /* 0x05 */ u8 pad5[0x3];
    // Last value drawn; a change restamps frameStart.
    /* 0x08 */ char* prevValue;
    // 12.4 animation frames, printed as FRAME:%d-%d: the frame the value last
    // changed at, and the actor's current one (BattleActorProcessScriptAttack writes both).
    /* 0x0C */ s32 frameStart;
    /* 0x10 */ s32 frameCurrent;
} BattleSlotGauge; // Size: 0x14

extern BattleEffect *BattleEffectCreateWorkKind(s32, s32);
extern void BattleEffectAllocEntries(BattleEffect *, s32);
extern BattleEffect *g_BattleEffect;
extern s32 g_BattleEffectEntryCount;
extern VECTOR g_BattleEffectPos;
extern MATRIX g_BattleBaseMatrix;
extern void BattleEffectSpawnEntries(BattleEffect *, MATRIX *, s32);
extern void BattleEffectUpdateEntries(BattleEffect *, u8 *, MATRIX *);

// .data
extern BattleEffectTemplate g_BattleEffectTemplateTable[];
INCLUDE_ASSET(.data, object, g_BattleEffectTemplateTable, "disc/battling.bin", 0x21604, 0x38)

extern void BattleNormalizeVectorToShort(VECTOR *, SVECTOR *);
extern void BattlePlayActorSoundPair(BattlingActor *, s32, VECTOR *, s32);
extern s32 g_BattleFrameCounter;
extern void BattleEffectSetColor(CVECTOR *);
extern s32 BattleGetFloorHeightAtPosition(VECTOR *, s32);
extern s32 g_BattleSlotStoreCount;
extern s32 g_BattleMode;
extern void BattlePlaySoundEffectById(s32);
extern char* g_BattleGaugeHighlightValue;
extern void BattlePlaySoundEffectByIdx(BattlingActor *, s32, VECTOR *, s32);
extern void BattleResetPartAnim(BattleAnim *);
extern s32 BattleStepPartAnim(BattleAnim *, s32, s32);
extern s32 BattleIsGaugeAboveFraction(BattlingActor *, s32);
extern s32 g_BattleTransitionFrames;
extern u8 g_BattleIsEventBattle;
extern s32 g_BattleRoundOver;
extern s32 g_BattleRoundOverFrames;
extern s32 g_BattleResultSide;
extern s32 g_BattleBothCombatantsDownCount;
extern u8 g_BattleInputEnabled;
extern u8 g_BattleTextPadIndex;
extern s32 g_BattlePromptTimer;
extern u8 g_BattleRubberBandEnabled;
extern s32 g_BattleRoundNumber;
extern s32 g_BattleAiTargetDistance;
extern s32 g_BattleActorDistance2D;
extern s32 g_BattleFacingAngle;
extern void BattleSetTextCursor(s32, s32);
extern void BattleStartEvent(void);
extern void BattleSetScreenMode(s32);
extern void BattleMarkSlotAndQueueIfAllMarked(s32);
extern s32 BattleGetScreenMode(void);
extern s32 g_BattleHitPointX;
extern s32 g_BattleHitPointZ;
extern s32 g_BattleMotionSpeedScale;
extern BattleSlotGauge g_BattleSlotGauges[];
extern void BattleSetTextScale(s32 scale);
extern u8 g_BattleCameraSpinDirection;
extern s32 BattleActorStopSound(BattlingActor* p, s32 idx);
extern s32 BattleStepAngleToward(s32 value, s32 max, s32 step);
extern u8 g_BattleCameraLerpFrames;
extern s32 g_BattleElapsedFrames;
extern s32 g_BattleCameraRigAngleOffset;
extern s32 g_BattleCameraRigTargetYOffset;
extern s32 g_BattleCameraRigYOffset;
extern s32 g_BattleCameraRigRadius;
extern s32 g_BattleTransitionCountdown;
extern u8 g_BattleStateSlotIndex;
extern u8 g_BattleStageLightIndex;
extern u8 D_800928F0;
extern u8 g_BattleFrameSkipCountdown;
extern s32 g_BattleCameraAngleStep;
extern void BattleRandomizeCameraPosition(void);
extern void BattleResetEvent(void);
extern void BattleApplyOptionWord(void);
extern void BattleEffectCreateWork(void);
extern VECTOR g_BattleCameraTarget;
extern VECTOR g_BattleCameraPos;
// What BattleStartReplay saves for BattleRestoreSavedPositions: actor 1's and actor 0's
// position, then their edge midpoints.
extern VECTOR g_BattleSavedPositions[4];
// The action entry the reset points the actor's pActionEntry at, and its draw-trail byte
// (entry byte 2, which BattleActorProcessScriptAttack tests), which the reset sets through
// its own symbol.
extern BattleActionSlot g_BattleDefaultActionEntry[];
extern u8 g_BattleDefaultActionDrawTrail;
extern void BattleInitSemiTransQuadPacket(BattlingActor* p);
extern void BattleInitActorWork(BattlingActor* p);
extern u8 g_BattleEventStarted;
extern void BattleStartTextScreen(s32);
extern void BattleSetSpriteTimer(s32);
extern void BattleRunActorStateHandler(BattlingActor*);
extern void BattleDispatchWorkState(BattlingActor*);
extern void BattleUpdateEvent(void);
extern void BattleRotateCamera(s32);
extern void BattleEffectUpdateSlots(void);
extern void BattleRandomizeCameraSpin(void);
// Set while the battle's camera debug display is up.
extern s32 g_BattleCameraDebugEnabled;
// The camera tuner's four debug read-outs (the offsets BattleInitCameraAroundActor loads).
extern void BattleStepCameraTargetTowardVector(VECTOR*, s32);
extern void BattleMoveCameraPosTowardVector(VECTOR*, s32);
extern char g_StrBattleResultCom2Victory[];

void BattleResetMessageQueue(BattlingActor* p);
s32 BattleUpdateControllerActuator(BattlingActor* p, s32 duration);
void BattleActorApplyCenterPosition(BattlingActor* p);

// Draws the textured battle floor.
ASM_SOURCE("src/battling/main/misc2", BattleDrawGridSpans);

/* The depth is consumed out of $a2 by gte_ldir123_dp_a2, so the third
   parameter must stay in place. */
void BattleScaleSVectorGpf12(SVECTOR *pIn, SVECTOR *pOut, s32 scale) {
    gte_ldir123_lh(pIn);
    gte_ldir123_dp_a2(scale);
    gte_nop();
    gte_nop();
    gte_gpf12_b();
    gte_stir123_lh(pOut);
}

void BattleScaleSVectorGpf0(SVECTOR *pIn, SVECTOR *pOut, s32 scale) {
    gte_ldir123_lh(pIn);
    gte_ldir123_dp_a2(scale);
    gte_nop();
    gte_nop();
    gte_gpf0_b();
    gte_stir123_lh(pOut);
}

void BattleScaleStridedSVectorGpf12(SVECTOR *pIn, SVECTOR *pOut, s32 scale) {
    gte_ldir123_lh4(pIn);
    gte_ldir123_dp_a2(scale);
    gte_nop();
    gte_nop();
    gte_gpf12_b();
    gte_stir123_lh(pOut);
}

ASM_SOURCE("src/battling/main/misc2", BattleBlurImage);

ASM_SOURCE("src/battling/main/misc2", BattleScaleMatrixColumns);

ASM_SOURCE("src/battling/main/misc2", BattleCopyWords);

void BattleEffectInitContext(void) {
    BattleEffect *pEffect = BattleEffectCreateWorkKind(3, 0);

    pEffect->r = 0x80;
    pEffect->g = 0x80;
    pEffect->b = 0xC0;
    BattleEffectAllocEntries(pEffect, BATTLE_EFFECT_ENTRY_COUNT);
    pEffect->gravity = 4;
    pEffect->angleRange = 0x300;
    pEffect->depthBase = 8;
    pEffect->depthRange = 0x20;
    pEffect->unk68 = 0;
    pEffect->entryLife = 0x20;
    g_BattleEffect = pEffect;
}

void BattleEffectSetMatrix(u8 *pOt, MATRIX *pMatrix) {
    BattleEffect *pEffect = g_BattleEffect;

    pEffect->position.vx = g_BattleEffectPos.vx;
    pEffect->position.vy = g_BattleEffectPos.vy;
    pEffect->position.vz = g_BattleEffectPos.vz;
    pEffect->rotation.vx = 0;
    pEffect->rotation.vy = 0;
    pEffect->rotation.vz = 0;
    BattleEffectSpawnEntries(pEffect, &g_BattleBaseMatrix, g_BattleEffectEntryCount);
    gte_SetTransRotMatrix_gpr(pMatrix);
    BattleEffectUpdateEntries(pEffect, pOt, pMatrix);
}

void BattleSpawnEffectSlot(VECTOR *pPos, VECTOR *pPrevPos, BattlingActor *pActor, s32 type, s32 percent, s32 key) {
    VECTOR motion;
    VECTOR toTarget;
    s32 pad[2];
    BattleEffectTemplate *pEntry;
    BattleEffectSlot *pSlot;
    BattlingActor *pTarget;
    s32 i;

    /* Retail scans nine slots although the actor holds eight, and rejects a
       find at the last index rather than an exhausted scan. */
    for (i = 0; i < BATTLE_EFFECT_SLOT_COUNT + 1; i++) {
        if (pActor->effectSlots[i].active == 0) {
            pSlot = &pActor->effectSlots[i];
            break;
        }
    }
    if (i == BATTLE_EFFECT_SLOT_COUNT) {
        return;
    }
    pTarget = pActor->pTarget;
    toTarget.vx = pTarget->position.vx - pPos->vx;
    toTarget.vy = pTarget->position.vy - pPos->vy - 0x90;
    toTarget.vz = pTarget->position.vz - pPos->vz;
    pEntry = &g_BattleEffectTemplateTable[type];
    if (pPrevPos != NULL) {
        motion.vx = pPos->vx - pPrevPos->vx;
        motion.vy = pPos->vy - pPrevPos->vy;
        motion.vz = pPos->vz - pPrevPos->vz;
    } else {
        motion = toTarget;
    }
    BattleNormalizeVectorToShort(&motion, &pSlot->direction);
    pSlot->dirWeight = pEntry->dirWeight;
    pSlot->scale = pEntry->scale;
    pSlot->life = pEntry->life;
    pSlot->drawKind = pEntry->drawKind;
    pSlot->mode = pEntry->mode;
    pSlot->key = key;
    pSlot->percent = percent;
    if (pEntry->soundId != 0) {
        BattlePlayActorSoundPair(pActor, pEntry->soundId, &pSlot->pos, BATTLE_SOUND_POSITION_FOLLOW);
    }
    BattleScaleSVectorGpf12(&pSlot->direction, &pSlot->velocity, pSlot->scale);
    pSlot->pos = *pPos;
    pSlot->prevPos = pSlot->pos;
    pSlot->active = 1;
}

/* Returns nothing, but retail leaves the loop's branch delay slot empty, which
   only a non-void return type reproduces. */
s32 BattleActorUpdateEffectSlots(BattlingActor *pActor) {
    SVECTOR step;
    VECTOR diff;
    SVECTOR unit;
    CVECTOR color;
    BattleEffectSlot *pSlot;
    BattlingActor *pTarget = pActor->pTarget;
    s32 distance;
    s32 i;

    pActor->nearestEffectDistance = 0x10000;
    BattleEffectSetColor(&pActor->effectColor);
    for (i = 0; i < BATTLE_EFFECT_SLOT_COUNT; i++) {
        pSlot = &pActor->effectSlots[i];
        if (pSlot->active) {
            if (--pSlot->life == -1) {
                pSlot->active = 0;
            } else if (BattleGetFloorHeightAtPosition(&pSlot->pos, 0) < pSlot->pos.vy) {
                pSlot->active = 0;
                BattleEffectAddSlotFromVector(pSlot, BATTLE_EFFECT_SHEET_RISING);
                continue;
            } else {
                pSlot->prevPos = pSlot->pos;
                diff.vx = pTarget->midPosition.vx - pSlot->pos.vx;
                diff.vy = pTarget->midPosition.vy - pSlot->pos.vy;
                diff.vz = pTarget->midPosition.vz - pSlot->pos.vz;
                distance = BattleVectorLength(&diff);
                pSlot->distance = distance;
                if (distance < pActor->nearestEffectDistance) {
                    pActor->nearestEffectDistance = distance;
                    pActor->pNearestEffect = pSlot;
                }
                VectorNormalS(&diff, &unit);
                LoadAverageShort12(&unit, &pSlot->direction, pSlot->dirWeight, 0x1000 - pSlot->dirWeight,
                                   &pSlot->direction);
                BattleScaleSVectorGpf12(&pSlot->direction, &pSlot->velocity, pSlot->scale);
                switch (pSlot->drawKind) {
                case BATTLE_EFFECT_DRAW_HALF_STEPS:
                    step.vx = pSlot->velocity.vx;
                    step.vy = pSlot->velocity.vy;
                    step.vz = pSlot->velocity.vz;
                    step.vx /= 2;
                    step.vy /= 2;
                    step.vz /= 2;
                    pSlot->pos.vx += step.vx;
                    pSlot->pos.vy += step.vy;
                    pSlot->pos.vz += step.vz;
                    BattleEffectAddSlotFromVector(&pSlot->pos, BATTLE_EFFECT_SHEET_JITTERED + BATTLE_EFFECT_SHEET_TINTED);
                    pSlot->pos.vx += step.vx;
                    pSlot->pos.vy += step.vy;
                    pSlot->pos.vz += step.vz;
                    BattleEffectAddSlotFromVector(&pSlot->pos, BATTLE_EFFECT_SHEET_JITTERED + BATTLE_EFFECT_SHEET_TINTED);
                    break;
                case BATTLE_EFFECT_DRAW_SPRITE:
                    pSlot->pos.vx += pSlot->velocity.vx;
                    pSlot->pos.vy += pSlot->velocity.vy;
                    pSlot->pos.vz += pSlot->velocity.vz;
                    BattleEffectAddSlotFromVector(&pSlot->pos, BATTLE_EFFECT_SHEET_TINTED);
                    break;
                case BATTLE_EFFECT_DRAW_TRAIL:
                    color.r = 0xFF;
                    color.b = 0x40;
                    color.g = ((g_BattleFrameCounter + i) << 6) - 1;
                    pSlot->pos.vx += pSlot->velocity.vx;
                    pSlot->pos.vy += pSlot->velocity.vy;
                    pSlot->pos.vz += pSlot->velocity.vz;
                    BattleQueueLineQuad(&pSlot->prevPos, &pSlot->pos, &color);
                    break;
                case BATTLE_EFFECT_DRAW_LINE_SLOT:
                    pSlot->pos.vx += pSlot->velocity.vx;
                    pSlot->pos.vy += pSlot->velocity.vy;
                    pSlot->pos.vz += pSlot->velocity.vz;
                    BattleEffectAddLineSlot(BATTLE_ACTOR_SIDE(pActor), &pSlot->pos, pSlot->key, 2);
                    break;
                case BATTLE_EFFECT_DRAW_FLICKER_TRAIL:
                    color.r = color.g = rand() % 191 + 0x40;
                    color.b = 0xFF;
                    pSlot->pos.vx += pSlot->velocity.vx;
                    pSlot->pos.vy += pSlot->velocity.vy;
                    pSlot->pos.vz += pSlot->velocity.vz;
                    BattleQueueLineQuad(&pSlot->prevPos, &pSlot->pos, &color);
                    break;
                case BATTLE_EFFECT_DRAW_FLICKER_LINE:
                    color.r = color.g = rand() % 191 + 0x40;
                    color.b = 0xFF;
                    pSlot->pos.vx += pSlot->velocity.vx;
                    pSlot->pos.vy += pSlot->velocity.vy;
                    pSlot->pos.vz += pSlot->velocity.vz;
                    BattleQueueLineQuad(&pSlot->prevPos, &pSlot->pos, &color);
                    BattleEffectAddLineSlot(BATTLE_ACTOR_SIDE(pActor), &pSlot->pos, pSlot->key, 2);
                    break;
                }
                switch (pSlot->mode) {
                case BATTLE_EFFECT_MODE_FIXED:
                    break;
                case BATTLE_EFFECT_MODE_GROW:
                    if (pSlot->scale < 0x70) {
                        pSlot->scale += 0x10;
                    }
                    break;
                case BATTLE_EFFECT_MODE_HOMING:
                    pSlot->dirWeight = 0x600 - pSlot->life * 0x30;
                    break;
                case BATTLE_EFFECT_MODE_STRAIGHT:
                    pSlot->dirWeight = 0;
                    break;
                }
            }
        }
    }
}

void BattleTransformEntryVertex(BattlingActor *pActor, s32 partIndex, s32 vertexNumber, VECTOR *pOut) {
    BattleModelNode *pNode = pActor->pModelNode->payload.pModel->pNodes[partIndex];

    if (vertexNumber != 0 && pNode->state == BATTLE_NODE_MODEL_PART) {
        gte_SetRotMatrix_gpr(&pNode->rotMatrix);
        gte_ldv0(&pNode->payload.pModelPart->pModelPart->pVertices[vertexNumber - 1]);
        gte_mvmva(1, 0, 0, 0, 0);
        gte_stlvnl(pOut);
        pOut->vx += pActor->position.vx;
        pOut->vy += pActor->position.vy;
        pOut->vz += pActor->position.vz;
    } else {
        pOut->vx = pNode->rotMatrix.t[0] + pActor->position.vx;
        pOut->vy = pNode->rotMatrix.t[1] + pActor->position.vy;
        pOut->vz = pNode->rotMatrix.t[2] + pActor->position.vz;
    }
}

void BattleCommitSlotStates(BattlingActor *pActor) {
    BattleHitSlot *pSlot;
    s32 i;

    for (i = 0; i < BATTLE_HIT_SLOT_COUNT; i++) {
        pSlot = &pActor->slots[i];
        if (pSlot->slotFlags.byte.state == BATTLE_HIT_SLOT_WRITTEN) {
            pSlot->slotFlags.byte.state = BATTLE_HIT_SLOT_PREVIOUS;
        } else {
            pSlot->slotFlags.byte.state = BATTLE_HIT_SLOT_FREE;
        }
    }
}

void BattleStoreSlotPositions(VECTOR *pPos, VECTOR *pEndPos, s32 single, BattleScriptEntry *pEntry, BattleHitSlot *pSlot,
                              s32 partIndex, BattlingActor *pActor) {
    u32 flags;

    single &= 1;
    pSlot->prevPos = pSlot->pos;
    pSlot->prevEndPos = pSlot->endPos;
    pSlot->pos = *pPos;
    pSlot->endPos = *pEndPos;
    flags = pSlot->slotFlags.flags;
    flags &= ~BATTLE_HIT_SLOT_POINT;
    flags |= single << 1;
    pSlot->partIndex = partIndex;
    pSlot->slotFlags.flags = flags;
    pSlot->slotFlags.byte.state = BATTLE_HIT_SLOT_WRITTEN;
    pSlot->slotFlags.byte.gaugePercent = pActor->gaugePercent;
    pSlot->pActionEntry = pActor->pActionEntry;
    pSlot->slotFlags.byte.actionId = pEntry->id;
    g_BattleSlotStoreCount++;
}

s32 BattleActorCanAddGaugePoints(BattlingActor *pActor, s32 points) {
    s32 total;

    total = (s16)pActor->gaugePoints + points;
    if (total > BATTLE_GAUGE_FULL) {
        if ((total - 0xFF1) / BATTLE_GAUGE_POINTS_PER_LEVEL >= pActor->gaugeValue) {
            return 0;
        }
    }
    return 1;
}

s32 BattleAccumulateGaugePoints(BattlingActor *pActor, s32 points, s32 category) {
    s16 total;
    s32 levels;

    if (g_BattleMode == BATTLE_MODE_PRACTICE) {
        return 1;
    }
    if (g_BattleMode == BATTLE_MODE_DEMO) {
        return 1;
    }
    total = pActor->gaugePoints + points;
    pActor->gaugePoints = total;
    if (total < BATTLE_GAUGE_FULL + 1) {
        return 1;
    }
    levels = (total - BATTLE_GAUGE_FULL) / BATTLE_GAUGE_POINTS_PER_LEVEL;
    if (levels >= pActor->gaugeValue) {
        pActor->gaugePoints = total - points;
        pActor->gaugeLevel = 0;
        if (BattleGetScreenMode() != BATTLE_SCREEN_MODE_START_REPLAY) {
            BattlePlaySoundEffectById(BATTLE_SOUND_GAUGE_SHORT);
        }
        return 0;
    }
    pActor->gaugePoints = BATTLE_GAUGE_FULL;
    pActor->gaugeLevel = levels;
    switch (category) {
    case BATTLE_GAUGE_SPEND_SHOT:
        pActor->gaugeLevelsMode1 += (s16)levels;
        break;
    case BATTLE_GAUGE_SPEND_DASH:
        pActor->gaugeLevelsMode2 += (s16)levels;
        break;
    }
    return 1;
}

void BattleActorSpawnScriptEffect(BattlingActor *pActor, BattleScriptEntry *pEntry) {
    VECTOR posA;
    VECTOR posB;
    s32 key;

    key = BattleEffectPackKey(BATTLE_ACTOR_SIDE(pActor), pEntry->partIndex0, pEntry->vertexNumber0, 1);
    BattleTransformEntryVertex(pActor, pEntry->partIndex0, pEntry->vertexNumber0, &posA);
    if (BattleEffectIsTwoVertexType(pEntry->id) != 0) {
        BattleTransformEntryVertex(pActor, pEntry->partIndex1, pEntry->vertexNumber1, &posB);
        if (pEntry->id == BATTLE_SCRIPT_EFFECT_BEAM) {
            BattleEffectAddBeamSlot(BATTLE_ACTOR_SIDE(pActor), &posA, &posB, key);
        } else {
            BattleEffectQueueLineByType((s32)&posA, (s32)&posB, pEntry->id);
        }
        return;
    }
    if (pEntry->partIndex0 != pEntry->partIndex1 || pEntry->vertexNumber0 != pEntry->vertexNumber1) {
        BattleTransformEntryVertex(pActor, pEntry->partIndex1, pEntry->vertexNumber1, &posB);
        posA.vx = (posA.vx + posB.vx) / 2;
        posA.vy = (posA.vy + posB.vy) / 2;
        posA.vz = (posA.vz + posB.vz) / 2;
    }
    BattleEffectSetColor(&pActor->effectColor);
    if (pEntry->id >= BATTLE_SCRIPT_EFFECT_LINE_BASE) {
        BattleEffectAddLineSlot(BATTLE_ACTOR_SIDE(pActor), &posA, key, pEntry->id - BATTLE_SCRIPT_EFFECT_LINE_BASE);
    } else {
        BattleEffectAddSlotFromVector(&posA, pEntry->id);
    }
}

/* found is tested but never set: both search loops return on success, and
   retail keeps the two tests in $a2. */
void BattleActorProcessScriptAttack(BattlingActor *pActor, BattleScriptEntry *pEntry, s32 active) {
    VECTOR posA;
    VECTOR posB;
    BattleHitSlot *pSlot;
    s32 key;
    s32 single;
    s32 percent;
    s32 i;
    u_long unusedFrame[4];
    s32 found;

    key = BattleEffectPackKey(BATTLE_ACTOR_SIDE(pActor), pEntry->partIndex0, pEntry->vertexNumber0, 0);
    if (pEntry->partIndex0 == pEntry->partIndex1 && pEntry->vertexNumber0 == pEntry->vertexNumber1) {
        BattleTransformEntryVertex(pActor, pEntry->partIndex0, pEntry->vertexNumber0, &posA);
        if (pActor->pActionEntry->drawTrail != 0 && (pEntry->id & BATTLE_ATTACK_NO_TRAIL) == 0) {
            BattleEffectAddLineSlot(BATTLE_ACTOR_SIDE(pActor), &posA, key, 0);
        }
        posB = posA;
        single = 1;
    } else {
        BattleTransformEntryVertex(pActor, pEntry->partIndex0, pEntry->vertexNumber0, &posA);
        BattleTransformEntryVertex(pActor, pEntry->partIndex1, pEntry->vertexNumber1, &posB);
        if (pActor->pActionEntry->drawTrail != 0 && (pEntry->id & BATTLE_ATTACK_NO_TRAIL) == 0) {
            BattleEffectAddBeamSlot(BATTLE_ACTOR_SIDE(pActor), &posA, &posB, key);
        }
        single = 0;
    }
    if (active == 0) {
        return;
    }
    if (pEntry->id == BATTLE_ATTACK_SHOT) {
        if ((BattleAccumulateGaugePoints(pActor, pActor->breakThresholdOffset, BATTLE_GAUGE_SPEND_SHOT) != 0 && BattleGetScreenMode() != BATTLE_SCREEN_MODE_START_REPLAY) ||
            (BattleGetScreenMode() == BATTLE_SCREEN_MODE_START_REPLAY && pActor->pNextState->shotFired)) {
            if (single == 0) {
                posA.vx = (posA.vx + posB.vx) / 2;
                posA.vy = (posA.vy + posB.vy) / 2;
                posA.vz = (posA.vz + posB.vz) / 2;
            }
            BattleSpawnEffectSlot(&posA, 0, pActor, 0, pActor->pActionRow->percent, key);
            BattleResetMessageQueue(pActor);
            pActor->pState->shotFired = 1;
        } else {
            BattleEffectAddSlotFromVector(&posA, BATTLE_EFFECT_SHEET_JITTERED + BATTLE_EFFECT_SHEET_RISING);
            BattleResetMessageQueue(pActor);
            pActor->pState->shotFired = 0;
        }
        g_BattleSlotGauges[BATTLE_ACTOR_SIDE(pActor)].frameStart = g_BattleSlotGauges[BATTLE_ACTOR_SIDE(pActor)].frameCurrent = pActor->frameAccum;
        g_BattleSlotGauges[BATTLE_ACTOR_SIDE(pActor)].value = g_BattleSlotGauges[BATTLE_ACTOR_SIDE(pActor)].prevValue = g_BattleGaugeHighlightValue;
        g_BattleSlotGauges[BATTLE_ACTOR_SIDE(pActor)].percent = pActor->pActionRow->percent;
        return;
    }
    if (g_BattleSlotGauges[BATTLE_ACTOR_SIDE(pActor)].prevValue != g_BattleSlotGauges[BATTLE_ACTOR_SIDE(pActor)].value) {
        g_BattleSlotGauges[BATTLE_ACTOR_SIDE(pActor)].frameStart = pActor->frameAccum;
        g_BattleSlotGauges[BATTLE_ACTOR_SIDE(pActor)].prevValue = g_BattleSlotGauges[BATTLE_ACTOR_SIDE(pActor)].value;
    }
    g_BattleSlotGauges[BATTLE_ACTOR_SIDE(pActor)].frameCurrent = pActor->frameAccum;
    percent = pActor->gaugePercent;
    switch (pEntry->id) {
    case 4:
        BattleSpawnEffectSlot(&posA, 0, pActor, 1, percent, key);
        break;
    case 0x21:
    case 0x22:
    case 0x23:
    case 0x24:
    case 0x25:
    case 0x26:
        if (single != 0) {
            BattleSpawnEffectSlot(&posA, 0, pActor, pEntry->id - BATTLE_ATTACK_PROJECTILE_BASE, percent, key);
        } else {
            BattleSpawnEffectSlot(&posA, &posB, pActor, pEntry->id - BATTLE_ATTACK_PROJECTILE_BASE, percent, key);
        }
        break;
    default:
        found = 0;
        for (i = 0; i < BATTLE_HIT_SLOT_COUNT; i++) {
            pSlot = &pActor->slots[i];
            if (pSlot->slotFlags.byte.state == BATTLE_HIT_SLOT_PREVIOUS && pSlot->key == key && pSlot->updatedFrame != g_BattleFrameCounter) {
                BattleStoreSlotPositions(&posA, &posB, single, pEntry, pSlot, pEntry->partIndex0, pActor);
                pSlot->slotFlags.flags &= ~BATTLE_HIT_SLOT_NEW;
                pSlot->updatedFrame = g_BattleFrameCounter;
                return;
            }
        }
        if (!found) {
            for (i = 0; i < BATTLE_HIT_SLOT_COUNT && !found; i++) {
                pSlot = &pActor->slots[i];
                if (pSlot->slotFlags.byte.state == BATTLE_HIT_SLOT_FREE) {
                    BattleStoreSlotPositions(&posA, &posB, single, pEntry, pSlot, pEntry->partIndex0, pActor);
                    pSlot->key = key;
                    pSlot->slotFlags.flags |= BATTLE_HIT_SLOT_NEW;
                    pSlot->updatedFrame = g_BattleFrameCounter;
                    return;
                }
            }
        }
        break;
    }
}

// .data

// The gauge label an ether attack shows, compared by address.
char* g_BattleGaugeHighlightValue = "ETHER";

// The mode and following part of each model part animation, by modelIndex.
extern BattlePartMode g_BattlePartModeTable[];
INCLUDE_ASSET(.data, object, g_BattlePartModeTable, "disc/battling.bin", 0x21640, 0x48)

// For each action index, the action index triangle leads to and then the one circle does.
extern u8 g_BattleActionEntryIndices[];
INCLUDE_ASSET(.data, object, g_BattleActionEntryIndices, "disc/battling.bin", 0x21688, 0x1E)

/* Runs the part's script timeline over count frames from frame. i holds the
   part index, then the script offset, then the list index: separate locals
   allocate differently from retail. */
void BattleActorRunModelScript(BattlingActor *pActor, s16 frame, s16 count) {
    struct {
        u8 pad0[0x10]; // retail addresses the list 0x10 into a local record
        BattleScriptEntry *pSpawned[BATTLE_SCRIPT_EFFECT_MAX];
    } work;
    u8 soundsPlayed;
    BattleScriptStep *pStep;
    BattleScriptEntry *pEntry;
    s32 spawnedCount; /* never initialised in the retail code */
    s32 i;

    if (count == 0) {
        count = 1;
    }
    if (pActor->lastFrame != frame) {
        pActor->lastFrame = frame;
        i = pActor->modelIndex;
        i = pActor->pModelScriptOffsets[i];
        if (i != 0) {
            soundsPlayed = 0;
            g_BattleSlotStoreCount = 0;
            pStep = (BattleScriptStep *)((u8 *)pActor->pScript + i);
            for (count--; count != -1; count--) {
                BattleScriptStep *p = pStep;

                while (p->start != BATTLE_SCRIPT_STEP_END) {
                    if (frame >= p->start && p->end >= frame) {
                        pEntry = (BattleScriptEntry *)((u8 *)pActor->pScript + p->offset);
                        switch (pEntry->type) {
                        case BATTLE_SCRIPT_ATTACK:
                            if (frame == p->start) {
                                pActor->flags |= BATTLE_ACTOR_FLAG_ATTACK_ACTIVE;
                            }
                            BattleActorProcessScriptAttack(pActor, pEntry, (pActor->flags >> 26) & 1);
                            if (frame == p->end) {
                                pActor->flags &= ~BATTLE_ACTOR_FLAG_ATTACK_ACTIVE;
                            }
                            break;
                        case BATTLE_SCRIPT_SOUNDS:
                            if (!soundsPlayed) {
                                BattlePlaySoundEffectByIdx(pActor, pEntry->partIndex0, &pActor->position, BATTLE_SOUND_POSITION_FOLLOW);
                                soundsPlayed = 1;
                                BattlePlaySoundEffectByIdx(pActor, pEntry->partIndex1, &pActor->position, BATTLE_SOUND_POSITION_FOLLOW);
                            }
                            break;
                        case BATTLE_SCRIPT_EFFECT:
                            for (i = 0; i < spawnedCount; i++) {
                                if (work.pSpawned[i] == pEntry) {
                                    goto spawned;
                                }
                            }
                            if (spawnedCount < BATTLE_SCRIPT_EFFECT_MAX) {
                                work.pSpawned[spawnedCount++] = pEntry;
                                BattleActorSpawnScriptEffect(pActor, pEntry);
                            }
                        spawned:
                            break;
                        case BATTLE_SCRIPT_CENTER:
                            BattleActorApplyCenterPosition(pActor);
                            break;
                        case BATTLE_SCRIPT_HIDE_PART:
                            pActor->pModelNode->payload.pModel->pNodes[pEntry->id]->payload.pModelPart->flags |= BATTLE_MODEL_PART_HIDDEN;
                            break;
                        case BATTLE_SCRIPT_SHOW_PART:
                            pActor->pModelNode->payload.pModel->pNodes[pEntry->id]->payload.pModelPart->flags &= ~BATTLE_MODEL_PART_HIDDEN;
                            break;
                        default:
                            continue;
                        }
                    }
                    p++;
                }
                frame++;
            }
        }
        BattleCommitSlotStates(pActor);
    }
}

void BattleUpdatePartDrawFlags(BattlingActor *pActor) {
    BattleModelNode **pNodes = pActor->pModelNode->payload.pModel->pNodes;
    s32 i;

    for (i = 0; i < pActor->pModelNode->payload.pModel->nodeCount; i++) {
        BattleModelNode *pNode = pNodes[i];

        if (pNode->state == BATTLE_NODE_MODEL_PART) {
            pNode->payload.pModelPart->flags &= ~BATTLE_MODEL_PART_HIDDEN;
        }
    }
    for (i = 0; i < pActor->hiddenPartCount; i++) {
        BattleModelNode *pNode = pNodes[pActor->pHiddenPartIndices[i]];

        pNode->payload.pModelPart->flags |= BATTLE_MODEL_PART_HIDDEN;
    }
    if (pActor->typeId == 0xD) {
        pNodes[0xD]->payload.pModelPart->flags |= BATTLE_MODEL_PART_HIDDEN;
    }
}

void BattleActorApplyAnimationCommand(BattlingActor *pActor) {
    BattleReplayFrame *pState = pActor->pState;
    BattleReplayFrame *pData = pActor->pNextState;
    BattleAnim *pAnim;

    pActor->position.vx = pState->x;
    pActor->position.vy = pState->y;
    pActor->position.vz = pState->z;
    pActor->modelIndex = pData->index;
    pActor->angle = pState->angle;
    pAnim = &pActor->pModelNode->payload.pModel->pAnims[pData->index];
    if (pData->modelChange) {
        BattleUpdatePartDrawFlags(pActor);
        BattleResetPartAnim(pAnim);
    }
    BattleActorRunModelScript(pActor, pAnim->frame, pActor->pNextState->frameDelta);
    if (pData->frameLimit != 0) {
        BattleStepPartAnim(pAnim, pData->frameDelta, pData->frameLimit);
    }
}

void BattleActorUpdateAnimation(BattlingActor *pActor) {
    BattleReplayFrame *pState = pActor->pState;
    BattlePartMode *pMode;
    BattleAnim *pAnim;
    s32 ended;
    s32 i;
    u16 prevAccum;
    s32 frames;
    s32 oldFrames;
    u8 partIndex;
    s32 flags;
    s32 stateFrameLimit = 0;
    s32 stateFrameDelta = 0;

    pState->angle = pActor->angle;
    pState->x = pActor->position.vx;
    pState->y = pActor->position.vy;
    pState->z = pActor->position.vz;
    pState->index = pActor->modelIndex;
    pMode = &g_BattlePartModeTable[pActor->modelIndex];
    pAnim = &pActor->pModelNode->payload.pModel->pAnims[pActor->modelIndex];
    pState->modelChange = 0;
    partIndex = pActor->modelIndex;
    if ((u8)partIndex != pActor->prevPartIndex || (pActor->flags & BATTLE_ACTOR_FLAG_RESTART_ANIM) != 0) {
        pMode = &g_BattlePartModeTable[partIndex];
        pActor->prevPartIndex = partIndex;
        pActor->flags = (pActor->flags | BATTLE_ACTOR_FLAG_MODEL_CHANGE) & ~BATTLE_ACTOR_FLAG_ANIM_FINISHED;
        if ((pActor->flags & BATTLE_ACTOR_FLAG_RESTART_ANIM) == 0) {
            pActor->frameLimit = pActor->pPartTimings[pActor->modelIndex].frameLimit;
        }
        if (pActor->flags & BATTLE_ACTOR_FLAG_SNAP_NEXT_ANIM) {
            pActor->frameLimit = 1;
            pActor->flags &= ~BATTLE_ACTOR_FLAG_SNAP_NEXT_ANIM;
        }
        pActor->animSpeed = (pActor->pPartTimings[pActor->modelIndex].animSpeed * pActor->speedScale) / 256;
        pAnim = &pActor->pModelNode->payload.pModel->pAnims[pActor->modelIndex];
        BattleUpdatePartDrawFlags(pActor);
        BattleResetPartAnim(pAnim);
        pActor->frameAccum = 0;
        pActor->lastFrame = -1;
        pActor->flags &= ~BATTLE_ACTOR_FLAG_RESTART_ANIM;
        pState->modelChange = 1;
        if (pMode->mode == BATTLE_PART_MODE_HOLD) {
            pActor->savedModelIndex = pActor->modelIndex;
        } else {
            pActor->savedModelIndex = 0;
        }
    }
    i = 0;
    prevAccum = pActor->frameAccum;
    oldFrames = prevAccum << 16;
    pActor->frameAccum = prevAccum + (pActor->animSpeed + pActor->animSpeedBonus);
    frames = ((pActor->frameAccum << 16) >> 20) - (oldFrames >> 20);
    pActor->animFrame = pAnim->frame;
    pActor->animFrameStep = frames;
    while (i < frames) {
        if (pActor->frameLimit != 1) {
            pActor->frameLimit--;
            if (pActor->frameLimit < 1) {
                pActor->frameLimit = 1;
            }
        }
        i++;
    }
    switch (pMode->mode) {
    case BATTLE_PART_MODE_ONCE:
        if ((pActor->flags & BATTLE_ACTOR_FLAG_ANIM_FINISHED) == 0) {
            ended = BattleStepPartAnim(pAnim, frames, pActor->frameLimit);
            stateFrameDelta = frames;
            stateFrameLimit = pActor->frameLimit;
            flags = pActor->flags;
            flags &= ~BATTLE_ACTOR_FLAG_ANIM_FINISHED;
            flags |= (ended & 1) << 11;
            pActor->flags = flags;
            if (pActor->flags & BATTLE_ACTOR_FLAG_ANIM_FINISHED) {
                if (pMode->next == -1) {
                    pActor->flags &= ~BATTLE_ACTOR_FLAG_MODEL_CHANGE;
                } else {
                    pActor->modelIndex = pMode->next;
                }
            }
        }
        break;
    case BATTLE_PART_MODE_LOOP:
        pActor->flags &= ~BATTLE_ACTOR_FLAG_MODEL_CHANGE;
        ended = BattleStepPartAnim(pAnim, frames, pActor->frameLimit);
        stateFrameDelta = frames;
        stateFrameLimit = pActor->frameLimit;
        flags = pActor->flags;
        flags &= ~BATTLE_ACTOR_FLAG_ANIM_FINISHED;
        flags |= (ended & 1) << 11;
        pActor->flags = flags;
        if (pActor->flags & BATTLE_ACTOR_FLAG_ANIM_FINISHED) {
            pActor->flags |= BATTLE_ACTOR_FLAG_RESTART_ANIM;
            if (pMode->next != -1) {
                pActor->modelIndex = pMode->next;
            }
        }
        break;
    case BATTLE_PART_MODE_HOLD:
        pActor->flags &= ~BATTLE_ACTOR_FLAG_MODEL_CHANGE;
        if ((pActor->flags & BATTLE_ACTOR_FLAG_ANIM_FINISHED) == 0) {
            ended = BattleStepPartAnim(pAnim, frames, pActor->frameLimit);
            stateFrameDelta = frames;
            stateFrameLimit = pActor->frameLimit;
            flags = pActor->flags;
            flags &= ~BATTLE_ACTOR_FLAG_ANIM_FINISHED;
            flags |= (ended & 1) << 11;
            pActor->flags = flags;
        }
        if (pActor->flags & BATTLE_ACTOR_FLAG_RELEASE_ANIM) {
            if (pMode->next == -1) {
                pActor->flags &= ~BATTLE_ACTOR_FLAG_MODEL_CHANGE;
            } else {
                pActor->modelIndex = pMode->next;
            }
            pActor->flags &= ~BATTLE_ACTOR_FLAG_RELEASE_ANIM;
        }
        break;
    case BATTLE_PART_MODE_STAY:
        if ((pActor->flags & BATTLE_ACTOR_FLAG_ANIM_FINISHED) == 0) {
            ended = BattleStepPartAnim(pAnim, frames, pActor->frameLimit);
            stateFrameDelta = frames;
            stateFrameLimit = pActor->frameLimit;
            flags = pActor->flags;
            flags &= ~BATTLE_ACTOR_FLAG_ANIM_FINISHED;
            flags |= (ended & 1) << 11;
            pActor->flags = flags;
        }
        break;
    }
    pState->frameDelta = stateFrameDelta;
    pState->frameLimit = stateFrameLimit;
}

void BattleSetResultCode(s32 won) {
    BattlingActor *pActor = &g_BattleActor1;
    BattlingActor *pTarget;
    s16 gaugeMax;
    s32 highThreshold;
    s32 lowThreshold;

    if (won != 0) {
        if (BattleIsGaugeAboveFraction(pActor, BATTLE_RESULT_GAUGE_HIGH) != 0) {
            g_BattleResultCode = BATTLE_RESULT_CODE_WIN_HIGH_GAUGE;
            return;
        }
        if (BattleIsGaugeAboveFraction(pActor, BATTLE_RESULT_GAUGE_LOW) != 0) {
            g_BattleResultCode = BATTLE_RESULT_CODE_WIN;
            return;
        }
        g_BattleResultCode = BATTLE_RESULT_CODE_WIN_LOW_GAUGE;
        return;
    }
    if (g_BattleActor1.message12Count == 0 && g_BattleActor1.message3Count == 0) {
        g_BattleResultCode = BATTLE_RESULT_CODE_LOSS_NO_ATTACK;
        return;
    }
    if (g_BattleActor1.message3Count == 0) {
        g_BattleResultCode = BATTLE_RESULT_CODE_LOSS_NO_SHOT;
        return;
    }
    gaugeMax = pActor->gaugeMax;
    highThreshold = (gaugeMax * BATTLE_RESULT_SHOT_SPENT_FRACTION) / BATTLE_GAUGE_FRACTION_SCALE;
    if (highThreshold < pActor->gaugeLevelsMode1) {
        g_BattleResultCode = BATTLE_RESULT_CODE_LOSS_SHOT_SPENT;
        return;
    }
    lowThreshold = (gaugeMax * BATTLE_RESULT_DASH_SPENT_FRACTION) / BATTLE_GAUGE_FRACTION_SCALE;
    if (lowThreshold < pActor->gaugeLevelsMode2) {
        g_BattleResultCode = BATTLE_RESULT_CODE_LOSS_DASH_SPENT;
        return;
    }
    if (highThreshold < pActor->gaugeLevelsMode2 + pActor->gaugeLevelsMode1) {
        g_BattleResultCode = BATTLE_RESULT_CODE_LOSS_BOTH_SPENT;
        return;
    }
    pTarget = pActor->pTarget;
    if (BattleIsGaugeAboveFraction(pTarget, BATTLE_RESULT_GAUGE_HIGH) != 0) {
        g_BattleResultCode = BATTLE_RESULT_CODE_LOSS_FOE_HIGH_GAUGE;
        return;
    }
    if (BattleIsGaugeAboveFraction(pTarget, BATTLE_RESULT_GAUGE_LOW) != 0) {
        g_BattleResultCode = BATTLE_RESULT_CODE_LOSS;
        return;
    }
    g_BattleResultCode = BATTLE_RESULT_CODE_LOSS_FOE_LOW_GAUGE;
}

void BattleUpdateRoundOverState(BattlingActor *pFirst, BattlingActor *pSecond) {
    char text[0x10];
    s32 screenMode;

    g_BattleTransitionFrames++;
    BattleSetTextCursor(0xA0, 0x64);
    if (!BattleIsGaugeAboveFraction(pFirst, 0x60) || !BattleIsGaugeAboveFraction(pSecond, 0x60)) {
        if (g_BattleIsEventBattle != 0 && !BattleCheckPositionPastMapCenter(pFirst) &&
            !BattleCheckPositionPastMapCenter(pSecond)) {
            g_BattlePartModeTable[BATTLE_PART_INDEX_EVENT].mode = BATTLE_PART_MODE_LOOP;
            g_BattlePartModeTable[BATTLE_PART_INDEX_EVENT].next = BATTLE_PART_INDEX_EVENT;
            BattleStartEvent();
        }
    }
    if (g_BattleRoundOver != 0) {
        if (g_BattleRoundOverFrames++ >= BATTLE_ROUND_OVER_FRAMES) {
            if (g_BattleResultSide == BATTLE_RESULT_DRAW) {
                screenMode = BATTLE_SCREEN_MODE_ROUND_END;
            } else {
                screenMode = BATTLE_SCREEN_MODE_START_REPLAY;
            }
            BattleSetScreenMode(screenMode);
            printf("gm");
            HeapAlloc(1, 0);
            printf(" fin\n");
        }
        if (g_BattleResultSide == BATTLE_RESULT_DRAW) {
            BattleDrawTextCentered("DRAW GAME");
        } else {
            BattleDrawTextCentered("KNOCK OUT!!");
        }
    } else if (pFirst->flags & BATTLE_ACTOR_FLAG_KNOCKED_OUT) {
        if (pSecond->flags & BATTLE_ACTOR_FLAG_KNOCKED_OUT) {
            g_BattleRoundOver = 1;
            g_BattleInputEnabled = 0;
            g_BattleResultSide = BATTLE_RESULT_DRAW;
            g_BattleBothCombatantsDownCount++;
        } else {
            u32 flags;

            g_BattleActor0.downCount++;
            g_BattleInputEnabled = 0;
            flags = pSecond->flags;
            g_BattleRoundOver = 1;
            g_BattleResultSide = BATTLE_RESULT_PLAYER2_WIN;
            if (flags & BATTLE_ACTOR_FLAG_COM) {
                g_BattleTextPadIndex = 0;
            } else {
                g_BattleTextPadIndex = 1;
            }
            BattleSetResultCode(0);
        }
    } else if (pSecond->flags & BATTLE_ACTOR_FLAG_KNOCKED_OUT) {
        g_BattleActor1.downCount++;
        g_BattleRoundOver = 1;
        g_BattleInputEnabled = 0;
        g_BattleResultSide = BATTLE_RESULT_PLAYER1_WIN;
        g_BattleTextPadIndex = 0;
        BattleSetResultCode(1);
        if ((pSecond->flags & BATTLE_ACTOR_FLAG_COM) && g_BattleMode != BATTLE_MODE_COM_VS_COM) {
            printf("00");
            HeapAlloc(1, 2);
            printf(" fin\n");
            BattleMarkSlotAndQueueIfAllMarked(pSecond->typeId);
            printf("11");
            HeapAlloc(1, 2);
            printf(" ctrl\n");
        }
    }
    if (g_BattlePromptTimer != 0) {
        if (g_BattlePromptTimer < BATTLE_PROMPT_FIGHT_FRAMES) {
            if (BattleGetScreenMode() != BATTLE_SCREEN_MODE_TUTORIAL && g_BattleMode != BATTLE_MODE_PRACTICE) {
                BattleDrawTextCentered("FIGHT!!");
            }
            g_BattleInputEnabled = 1;
        } else if (g_BattlePromptTimer < BATTLE_PROMPT_READY_FRAMES) {
            if (BattleGetScreenMode() != BATTLE_SCREEN_MODE_TUTORIAL) {
                if (g_BattleMode == BATTLE_MODE_PRACTICE) {
                    BattleDrawTextCentered("START");
                    if (g_BattleRubberBandEnabled != 0) {
                        BattleDrawTextCentered("");
                        BattleDrawTextCentered("RUBBER BAND MODE");
                    }
                } else {
                    BattleDrawTextCentered("READY");
                    if (g_BattleRubberBandEnabled != 0) {
                        BattleDrawTextCentered("");
                        BattleDrawTextCentered("RUBBER BAND BATTLE");
                    }
                }
            }
        } else {
            if (BattleGetScreenMode() != BATTLE_SCREEN_MODE_TUTORIAL) {
                if (g_BattleMode == BATTLE_MODE_PRACTICE) {
                    BattleDrawTextCentered("PRACTICE");
                    if (g_BattleRubberBandEnabled != 0) {
                        BattleDrawTextCentered("");
                        BattleDrawTextCentered("RUBBER BAND MODE");
                    }
                } else {
                    sprintf(text, "ROUND %d", g_BattleRoundNumber);
                    BattleDrawTextCentered(text);
                    if (g_BattleRubberBandEnabled != 0) {
                        BattleDrawTextCentered("");
                        BattleDrawTextCentered("RUBBER BAND BATTLE");
                    }
                }
            }
        }
        g_BattlePromptTimer--;
    }
    g_BattleAiTargetDistance = BattleVectorDistance(pFirst, pSecond);
    g_BattleActorDistance2D = BattleVectorDistance2D(pFirst, pSecond);
    g_BattleFacingAngle = ratan2(pFirst->position.vx - pSecond->position.vx,
                                 pFirst->position.vz - pSecond->position.vz);
}

s32 BattleComputeScaledFieldDelta(BattlingActor *pActor, BattlingActor *pOther, s32 scale) {
    return (pOther->unk15EC * scale) / 32 - pActor->unk15EE;
}

s32 BattleActorDeltaUnk15E8(BattlingActor* pActor, BattlingActor* pOther) {
    return pOther->unk15EA - pActor->unk15E8;
}

void BattleNoop2(void) {
}

// The circle test of BattleSegmentHitTestCircle without the closest-approach
// point: returns 1 when the segment (x1,y1)-(x2,y2) comes within radius r of
// (x3,y3), everything in 12-bit fixed point.
s32 BattleSegmentHitsCircle(s32 x1, s32 y1, s32 x2, s32 y2, s32 x3, s32 y3, s32 radius) {
    VECTOR segment;
    VECTOR vSq;
    s32 relX;
    s32 relY;
    s32 length;
    s32 dirX;
    s32 dirY;
    s32 along;
    s32 cross;
    s32 discriminant;
    s32 hit;
    s32 exNy;

    segment.vx = x2 - x1;
    segment.vy = y2 - y1;
    segment.vz = radius;
    relX = x3 - x1;
    relY = y3 - y1;
    Square0(&segment, &vSq);
    length = SquareRoot0(vSq.vx + vSq.vy);
    if (length == 0) {
        return 0;
    }
    dirX = (segment.vx << 12) / length;
    dirY = (segment.vy << 12) / length;
    along = (relX * dirX + relY * dirY) / 4096;
    exNy = relX * dirY;
    cross = (relY * dirX - exNy) / 4096;
    discriminant = cross * cross - vSq.vz;
    hit = discriminant < 0;
    if (along < 0) {
        return 0;
    }
    if (length + radius < along) {
        return 0;
    }
    return hit;
}

// The closest approach of the segment (x1,y1)-(x2,y2) to the circle at
// (x3,y3) with radius r, in 12-bit fixed point: returns 1 when the segment
// passes through the circle and stores that point in g_BattleHitPointX/g_BattleHitPointZ.
s32 BattleSegmentHitTestCircle(s32 x1, s32 y1, s32 x2, s32 y2, s32 x3, s32 y3, s32 radius) {
    VECTOR segment;
    VECTOR vSq;
    s32 relX;
    s32 relY;
    s32 length;
    s32 dirX;
    s32 dirY;
    s32 along;
    s32 cross;
    s32 discriminant;
    s32 hit;
    s32 exNy;

    segment.vx = x2 - x1;
    segment.vy = y2 - y1;
    segment.vz = radius;
    relX = x3 - x1;
    relY = y3 - y1;
    Square0(&segment, &vSq);
    length = SquareRoot0(vSq.vx + vSq.vy);
    if (length == 0) {
        return 0;
    }
    dirX = (segment.vx << 12) / length;
    dirY = (segment.vy << 12) / length;
    along = (relX * dirX + relY * dirY) / 4096;
    exNy = relX * dirY;
    cross = (relY * dirX - exNy) / 4096;
    discriminant = cross * cross - vSq.vz;
    hit = discriminant < 0;
    if (along < 0) {
        hit = 0;
    }
    if (length + radius < along) {
        hit = 0;
    }
    if (hit) {
        if (discriminant < 0) {
            discriminant = -discriminant;
        }
        discriminant = along - SquareRoot0(discriminant);
        g_BattleHitPointX = (discriminant * dirX) / 4096 + x1;
        g_BattleHitPointZ = (discriminant * dirY) / 4096 + y1;
    }
    return hit;
}

s32 BattleSlotQuadHitTestCircle(BattleHitSlot* pSlot, s32 x, s32 z, s32 radius) {
    s32 hit;

    g_BattleHitPointX = x;
    g_BattleHitPointZ = z;
    hit = BattleSegmentHitsCircle(pSlot->prevPos.vx, pSlot->prevPos.vz, pSlot->pos.vx, pSlot->pos.vz, x, z, radius);
    if (hit) {
        hit = TRUE;
        goto done;
    }
    hit = BattleSegmentHitsCircle(pSlot->prevEndPos.vx, pSlot->prevEndPos.vz, pSlot->endPos.vx, pSlot->endPos.vz, x, z, radius);
    if (hit) {
        hit = TRUE;
        goto done;
    }
    hit = BattleSegmentHitsCircle(pSlot->pos.vx, pSlot->pos.vz, pSlot->endPos.vx, pSlot->endPos.vz, x, z, radius);
    if (hit) {
        hit = TRUE;
        goto done;
    }
    hit = BattleSegmentHitsCircle(pSlot->prevPos.vx, pSlot->prevPos.vz, pSlot->prevEndPos.vx, pSlot->prevEndPos.vz, x, z, radius) != 0;
done:
    return hit;
}

s32 BattleActorResolveHits(BattlingActor* pActor) {
    BattleEffectSlot* pShot;
    BattleHitSlot* pHitSlot;
    VECTOR centerPos;
    VECTOR basePos;
    VECTOR hitPos;
    VECTOR bestHitPos;
    s32 i;
    s32 hit;
    s32 amount;
    s32 hitType;
    s32 hitCount;
    s32 damage;
    s32 dCenter;
    s32 dPos;
    s32 hitAngle;
    u16 reentryTimer;
    s32 stateTimer;

    hitCount = 0;
    centerPos = pActor->edgeMidPos;
    basePos = pActor->baseVertexPos;
    damage = 0;
    hitType = 0;
    for (i = 0; i < BATTLE_EFFECT_SLOT_COUNT; i++) {
        pShot = &pActor->pTarget->effectSlots[i];
        if (!pShot->active) {
            continue;
        }
        hit = 0;
        if (basePos.vy < pShot->pos.vy && pShot->pos.vy < centerPos.vy) {
            amount = ((pShot->pos.vy - centerPos.vy) << 12) / (basePos.vy - centerPos.vy);
            hitPos.vx = (((amount * (basePos.vx - centerPos.vx))) >> 12) + centerPos.vx;
            hitPos.vy = (((amount * (basePos.vy - centerPos.vy))) >> 12) + centerPos.vy;
            hitPos.vz = (((amount * (basePos.vz - centerPos.vz))) >> 12) + centerPos.vz;
            hit = BattleSegmentHitTestCircle(pShot->prevPos.vx, pShot->prevPos.vz, pShot->pos.vx, pShot->pos.vz, hitPos.vx, hitPos.vz, pActor->pScript->hitRadius);
        } else if (pShot->distance < pActor->pScript->hitRadius) {
            amount = __builtin_abs(basePos.vy - pShot->prevPos.vy);
            dCenter = __builtin_abs(centerPos.vy - pShot->prevPos.vy);
            dPos = __builtin_abs(pShot->pos.vy - pShot->prevPos.vy);
            if (amount < dCenter) {
                if (amount < dPos) {
                    hit = 1;
                    hitPos = basePos;
                }
            } else if (dCenter < dPos) {
                hit = 1;
                hitPos = centerPos;
            }
        }
        if (!hit) {
            continue;
        }
        pActor->lightAlpha = 0xFF;
        pActor->stateFlags |= BATTLE_ACTOR_STATE_EFFECT_COLOR;
        amount = pShot->percent;
        hitAngle = (ratan2(pShot->velocity.vx, pShot->velocity.vz) - pActor->angle) & 0xFFF;
        if ((u32)(hitAngle - 0x601) >= 0x3FF) {
            if (pActor->flags & BATTLE_ACTOR_FLAG_GUARDING) {
                BattlePlayActorSoundPair(pActor, BATTLE_ACTOR_SOUND_GUARD, &hitPos, BATTLE_SOUND_POSITION_FIXED);
                amount = amount / 2;
                pActor->lightAlpha = 0x80;
            } else {
                BattlePlayActorSoundPair(pActor, BATTLE_ACTOR_SOUND_HIT, &hitPos, BATTLE_SOUND_POSITION_FIXED);
            }
        } else {
            amount = amount * 2;
            hitType = BATTLE_HIT_KIND_LIFT + 1;
            BattlePlayActorSoundPair(pActor, BATTLE_ACTOR_SOUND_HIT, &hitPos, BATTLE_SOUND_POSITION_FIXED);
        }
        stateTimer = pActor->stateTimer;
        reentryTimer = pActor->knockbackReentryTimer;
        pActor->stateTimer = (stateTimer += amount * 2 / 3);
        pActor->knockbackReentryTimer = (reentryTimer += amount * 2 / 3);
        pActor->effectPosition = hitPos;
        if (amount) {
            hitCount++;
        }
        g_BattleEffectPos = hitPos;
        g_BattleEffectEntryCount = 0x10;
        pActor->hitReactionTimer = amount / 3 + 12;
        damage = amount;
        bestHitPos = hitPos;
        pShot->active = 0;
        break;
    }
    for (i = 0; i < BATTLE_HIT_SLOT_COUNT; i++) {
        pHitSlot = &pActor->pTarget->slots[i];
        if (pHitSlot->slotFlags.byte.state != BATTLE_HIT_SLOT_PREVIOUS) {
            continue;
        }
        if (pHitSlot->slotFlags.flags & BATTLE_HIT_SLOT_NEW) {
            continue;
        }
        hit = 0;
        if (pHitSlot->slotFlags.flags & BATTLE_HIT_SLOT_POINT) {
            if (basePos.vy < pHitSlot->pos.vy && pHitSlot->pos.vy < centerPos.vy) {
                amount = ((pHitSlot->pos.vy - centerPos.vy) << 12) / (basePos.vy - centerPos.vy);
                hitPos.vx = (((amount * (basePos.vx - centerPos.vx))) >> 12) + centerPos.vx;
                hitPos.vy = (((amount * (basePos.vy - centerPos.vy))) >> 12) + centerPos.vy;
                hitPos.vz = (((amount * (basePos.vz - centerPos.vz))) >> 12) + centerPos.vz;
                hit = BattleSegmentHitTestCircle(pHitSlot->prevPos.vx, pHitSlot->prevPos.vz, pHitSlot->pos.vx, pHitSlot->pos.vz, hitPos.vx, hitPos.vz, pActor->pScript->hitRadius);
            }
        } else {
            amount = (pHitSlot->pos.vy + pHitSlot->prevPos.vy + pHitSlot->endPos.vy + pHitSlot->prevEndPos.vy) / 4;
            if (basePos.vy < amount && amount < centerPos.vy) {
                amount = ((amount - centerPos.vy) << 12) / (basePos.vy - centerPos.vy);
                hitPos.vx = (((amount * (basePos.vx - centerPos.vx))) >> 12) + centerPos.vx;
                hitPos.vy = (((amount * (basePos.vy - centerPos.vy))) >> 12) + centerPos.vy;
                hitPos.vz = (((amount * (basePos.vz - centerPos.vz))) >> 12) + centerPos.vz;
                hit = BattleSlotQuadHitTestCircle(pHitSlot, hitPos.vx, hitPos.vz, pActor->pScript->hitRadius);
            }
        }
        if (!hit) {
            continue;
        }
        pActor->pTarget->flags &= ~BATTLE_ACTOR_FLAG_ATTACK_ACTIVE;
        hitPos.vx = g_BattleHitPointX;
        hitPos.vz = g_BattleHitPointZ;
        if (pActor->flags & BATTLE_ACTOR_FLAG_GUARDING) {
            BattlePlayActorSoundPair(pActor, BATTLE_ACTOR_SOUND_GUARD, &hitPos, BATTLE_SOUND_POSITION_FIXED);
            amount = pHitSlot->slotFlags.byte.gaugePercent >> 1;
            g_BattleEffectPos = hitPos;
            g_BattleEffectEntryCount = 4;
            pActor->lightAlpha = 0xC0;
            pActor->stateFlags |= BATTLE_ACTOR_STATE_EFFECT_COLOR;
        } else {
            BattlePlayActorSoundPair(pActor, pHitSlot->soundId, &hitPos, BATTLE_SOUND_POSITION_FIXED);
            BattleEffectAddSlotFromVector(&hitPos, BATTLE_EFFECT_SHEET_HIT);
            g_BattleEffectPos = hitPos;
            g_BattleEffectEntryCount = 0x10;
            pActor->lightAlpha = 0xFF;
            pActor->stateFlags &= ~BATTLE_ACTOR_STATE_EFFECT_COLOR;
            amount = pHitSlot->slotFlags.byte.gaugePercent;
        }
        pActor->hitReactionTimer = amount;
        pActor->stateTimer += amount * 6 / 5;
        pActor->knockbackReentryTimer += amount * 6 / 5;
        pActor->effectPosition = hitPos;
        if (amount) {
            hitCount++;
        }
        if (damage < amount) {
            damage = amount;
            bestHitPos = pHitSlot->pos;
            hitType = pHitSlot->slotFlags.byte.actionId;
        }
        BattleCommitSlotStates(pActor->pTarget);
        break;
    }
    if (hitCount) {
        pActor->hitType = hitType + 1;
        pActor->damage = damage;
        pActor->hitPosition = bestHitPos;
        pActor->hitsTaken++;
    } else {
        pActor->hitType = 0;
    }
    return 0;
}

void BattleQueueMessage(BattlingActor* p, u8 message) {
    u8 idx;

    if (p->messageQueue.count < sizeof(p->messageQueue.buf)) {
        idx = p->messageQueue.writeIdx;
        p->messageQueue.writeIdx = idx + 1;
        p->messageQueue.buf[idx & (sizeof(p->messageQueue.buf) - 1)] = message;
        p->messageQueue.count++;
    }
}

s32 BattleDequeueMessage(BattlingActor* p) {
    u8 idx;
    u8 message;

    if (p->messageQueue.count == 0) {
        return 0;
    }
    idx = p->messageQueue.readIdx++;
    message = p->messageQueue.buf[idx & (sizeof(p->messageQueue.buf) - 1)];
    p->messageQueue.count--;
    return message;
}

void BattleResetMessageQueue(BattlingActor* p) {
    p->messageQueue.count = 0;
    p->messageQueue.writeIdx = 0;
    p->messageQueue.readIdx = 0;
    p->actionIndex = 0;
}

void BattlePrintMessageQueue(BattlingActor* p) {
    s32 i;
    s32 idx;

    idx = p->messageQueue.readIdx;
    FontPrintfThunk("%s:");
    for (i = 0; i < p->messageQueue.count; i++) {
        FontPrintfThunk("%d", p->messageQueue.buf[(idx++) & (sizeof(p->messageQueue.buf) - 1)]);
    }
    FontPrintfThunk("\n");
}

// The combo of each action index, as the frame HUD prints it.
char* g_BattleActionGaugeValues[] = {
    "", "A", "B", "AA", "AB", "BA", "BB", "AAA", "AAB", "ABA", "ABB", "BAA", "BAB", "BBA", "BBB",
};

void BattleActorBeginFrame(BattlingActor* p) {
    BattleActionRow* pActionRow;

    p->stepDistance = 0;
    p->hitType = 0;
    if (BattleGetScreenMode() != BATTLE_SCREEN_MODE_TUTORIAL) {
        ((ActorFlagBits*)&p->flags)->dashing = 0;
        ((ActorFlagBits*)&p->flags)->guardInput = 0;
    }
    p->speedScale = p->baseSpeedScale * g_BattleMotionSpeedScale >> 8;
    ((ActorFlagBits*)&p->flags)->spawningVertexEffects = 0;
    if (!(p->flags & BATTLE_ACTOR_FLAG_PLAYER2)) {
        BattleSetTextCursor(0x28, 0x28);
    } else {
        BattleSetTextCursor(0xF0, 0x28);
    }
    if (p->actionIndex != 0) {
        g_BattleSlotGauges[BATTLE_ACTOR_SIDE(p)].value = g_BattleActionGaugeValues[p->actionIndex];
        pActionRow = p->pActionRow;
        g_BattleSlotGauges[BATTLE_ACTOR_SIDE(p)].percent = (pActionRow->actionPercents[p->actionIndex - 1] * pActionRow->scale) / BATTLE_PERCENT_SCALE;
    }
}

void BattleDrawFrameHud(BattlingActor* p) {
    char buf[0x10];
    s32 y;
    s32 x;
    s32 textScale;

    y = 0xA;
    x = 0x14;
    if (p->flags & BATTLE_ACTOR_FLAG_PLAYER2) {
        x = 0xB4;
    }
    if (g_BattleMode != BATTLE_MODE_PRACTICE) {
        y = 0xB2;
    }
    BattleSetTextCursor(x, y);
    sprintf(buf, "%s", g_BattleSlotGauges[BATTLE_ACTOR_SIDE(p)].value);
    if (g_BattleSlotGauges[BATTLE_ACTOR_SIDE(p)].value == g_BattleGaugeHighlightValue) {
        textScale = 0xE7;
    } else {
        textScale = 0x100;
    }
    BattleSetTextScale(textScale);
    BattleDrawTextLeft(buf);
    BattleSetTextScale(0x100);
    BattleSetTextCursor(x + 0x34, y);
    sprintf(buf, "STR:%d", g_BattleSlotGauges[BATTLE_ACTOR_SIDE(p)].percent);
    BattleDrawTextLeft(buf);
    BattleSetTextCursor(x, y + 0x14);
    y = g_BattleSlotGauges[BATTLE_ACTOR_SIDE(p)].frameStart >> 4;
    sprintf(buf, "FRAME:%d-%d", y, g_BattleSlotGauges[BATTLE_ACTOR_SIDE(p)].frameCurrent >> 4);
    BattleDrawTextLeft(buf);
}

/* non-void return type: as void gcc fills the beq delay slots that retail
   leaves as nop. */
short BattleActorTryBackstep(BattlingActor* p) {
    u32 flags;

    if (g_BattleActorDistance2D >= BATTLE_BACKSTEP_RANGE_MAX + 1) {
        return;
    }
    if (p->actionPhase == BATTLE_ACTION_PHASE_BACKSTEP) {
        return;
    }
    flags = p->flags;
    if (flags & BATTLE_ACTOR_FLAG_FACING_AWAY) {
        return;
    }
    if (!(flags & BATTLE_ACTOR_FLAG_GROUNDED)) {
        return;
    }
    if (!(p->pTarget->flags & BATTLE_ACTOR_FLAG_GROUNDED)) {
        return;
    }
    if ((flags & BATTLE_ACTOR_FLAGS_GRID_CELL_MASK) != BATTLE_ACTOR_FLAGS_GRID_CELL_SPLASH || (p->typeFlags & BATTLE_ACTOR_TYPE_FLAG_IGNORES_SPLASH)) {
        BattleResetMessageQueue(p);
        BattleQueueMessage(p, BATTLE_MESSAGE_BACKSTEP);
    }
}

/* The spin-direction switch reads p->flags into a FRESH local and stores it only
   after the two angle updates. Written as a read-modify-write in place, or through
   the function's own `flags` local, gcc drops retail's reload of 0xD0 (4 bytes
   short) or swaps the registers of the mask and the loaded word. */
s32 BattleUpdateActorMoveInput(BattlingActor* p) {
    u16 buttons;
    u16 newPresses;
    u8 stickX;
    u8 stickY;
    s32 isAnalog;
    s32 rampStep;
    s32 decayStep;
    s32 canMove;
    s32 axisY;
    s32 axisX;
    s32 stickAngle;
    s32 moveAngle;
    s32 distance;
    s32 limit;
    s32 diff;
    u32 flags;
    u32 spinFlags;

    if (p->flags & BATTLE_ACTOR_FLAG_PLAYER2) {
        isAnalog = (u32)(ControllerGetType(1) - CONTROLLER_TYPE_ANALOG_PAD) < 2;
        buttons = g_C2ButtonState;
        newPresses = g_C2ButtonStateNewlyPressed;
        if (isAnalog) {
            stickX = g_C2LeftStickXAxis;
            stickY = g_C2LeftStickYAxis;
        } else {
            stickX = ControllerStickToAnalogX(g_C2ButtonState);
            stickY = ControllerStickToAnalogY(g_C2ButtonState);
        }
    } else {
        isAnalog = (u32)(ControllerGetType(CONTROLLER_TYPE_NONE) - CONTROLLER_TYPE_ANALOG_PAD) < 2;
        buttons = g_C1ButtonState;
        newPresses = g_C1ButtonStateNewlyPressed;
        if (isAnalog) {
            stickX = g_C1LeftStickXAxis;
            stickY = g_C1LeftStickYAxis;
        } else {
            stickX = ControllerStickToAnalogX(g_C1ButtonState);
            stickY = ControllerStickToAnalogY(g_C1ButtonState);
        }
    }
    flags = p->flags;
    if (flags & BATTLE_ACTOR_FLAG_COM) {
        return;
    }
    if (g_BattleCameraSpinDirection != ((flags >> 17) & 1)) {
        if (g_BattleCameraSpinDirection != 0) {
            p->facingOffset = -p->sideBaseAngle;
        } else {
            p->facingOffset = p->sideBaseAngle;
        }
        spinFlags = p->flags;
        spinFlags &= ~BATTLE_ACTOR_FLAG_SPIN_DIR;
        spinFlags |= (g_BattleCameraSpinDirection & 1) << 17;
        p->facingAngle += BATTLE_ANGLE_HALF_TURN;
        p->angleOffset += BATTLE_ANGLE_HALF_TURN;
        p->flags = spinFlags;
    }
    if (newPresses & CTRL_BTN_TRIANGLE) {
        BattleQueueMessage(p, BATTLE_MESSAGE_ATTACK_TRIANGLE);
        p->message12Count++;
    }
    if (newPresses & CTRL_BTN_CIRCLE) {
        BattleQueueMessage(p, BATTLE_MESSAGE_ATTACK_CIRCLE);
        p->message12Count++;
    }
    if (newPresses & CTRL_BTN_R1) {
        BattleQueueMessage(p, BATTLE_MESSAGE_SHOT);
        p->message3Count++;
    }
    if (newPresses & CTRL_BTN_SQUARE) {
        BattleResetMessageQueue(p);
        BattleQueueMessage(p, BATTLE_MESSAGE_JUMP);
    }
    if (buttons & CTRL_BTN_CROSS) {
        p->flags |= BATTLE_ACTOR_FLAG_DASHING;
    }
    if (newPresses & CTRL_BTN_CROSS) {
        BattleResetMessageQueue(p);
    }
    decayStep = p->inputDecayStep;
    if (buttons & CTRL_BTN_L1) {
        p->flags |= BATTLE_ACTOR_FLAG_GUARD_INPUT;
        BattleResetMessageQueue(p);
        p->flags |= BATTLE_ACTOR_FLAG_MOVE_LOCKED;
        decayStep *= 4;
    } else {
        p->flags &= ~BATTLE_ACTOR_FLAG_GUARD_FRAMES_MASK;
    }
    if ((p->flags & BATTLE_ACTOR_FLAGS_GRID_CELL_MASK) == BATTLE_ACTOR_FLAGS_GRID_CELL_DUST && !(p->typeFlags & BATTLE_ACTOR_TYPE_FLAG_DUST_AT_FULL_SPEED)) {
        rampStep = p->inputRampStep / 2;
    } else {
        rampStep = p->inputRampStep;
    }
    if ((p->flags & BATTLE_ACTOR_FLAGS_GRID_CELL_MASK) == BATTLE_ACTOR_FLAGS_GRID_CELL_SPLASH && (p->typeFlags & BATTLE_ACTOR_TYPE_FLAG_DUST_AT_FULL_SPEED)) {
        rampStep = p->inputRampStep / 2;
    }
    if (p->flags & BATTLE_ACTOR_FLAG_MOVE_LOCKED) {
        decayStep = decayStep * 2 / 3;
        canMove = 0;
    } else {
        canMove = 1;
    }
    axisY = (stickY - BATTLE_STICK_AXIS_CENTER) * 2;
    axisX = (stickX - BATTLE_STICK_AXIS_CENTER) * 2;
    stickAngle = ratan2(axisY, axisX) + p->facingOffset;
    if (buttons & (CTRL_BTN_UP | CTRL_BTN_RIGHT | CTRL_BTN_DOWN | CTRL_BTN_LEFT)) {
        if ((buttons & CTRL_BTN_UP) && canMove) {
            p->inputUp += rampStep;
            if (p->inputUp > BATTLE_INPUT_RAMP_FULL) {
                p->inputUp = BATTLE_INPUT_RAMP_FULL;
            }
        } else {
            p->inputUp -= decayStep;
            if (p->inputUp < 0) {
                p->inputUp = 0;
            }
        }
        if ((buttons & CTRL_BTN_DOWN) && canMove) {
            p->inputDown += rampStep;
            if (p->inputDown > BATTLE_INPUT_RAMP_FULL) {
                p->inputDown = BATTLE_INPUT_RAMP_FULL;
            }
        } else {
            p->inputDown -= decayStep;
            if (p->inputDown < 0) {
                p->inputDown = 0;
            }
        }
        if ((buttons & CTRL_BTN_LEFT) && canMove) {
            p->inputLeft += rampStep;
            if (p->inputLeft > BATTLE_INPUT_RAMP_FULL) {
                p->inputLeft = BATTLE_INPUT_RAMP_FULL;
            }
        } else {
            p->inputLeft -= decayStep;
            if (p->inputLeft < 0) {
                p->inputLeft = 0;
            }
        }
        if ((buttons & CTRL_BTN_RIGHT) && canMove) {
            p->inputRight += rampStep;
            if (p->inputRight > BATTLE_INPUT_RAMP_FULL) {
                p->inputRight = BATTLE_INPUT_RAMP_FULL;
            }
        } else {
            p->inputRight -= decayStep;
            if (p->inputRight < 0) {
                p->inputRight = 0;
            }
        }
        if (!(buttons & (CTRL_BTN_UP | CTRL_BTN_RIGHT | CTRL_BTN_DOWN | CTRL_BTN_LEFT))) {
            stickAngle = 0;
        }
    } else {
        if (SquareRoot0(axisY * axisY + axisX * axisX) < BATTLE_INPUT_DEAD_ZONE) {
            stickAngle = 0;
        }
        if (axisY < 0 && canMove) {
            limit = __builtin_abs(axisY);
            p->inputUp += rampStep;
            if (p->inputUp > limit) {
                p->inputUp = limit;
            }
        } else {
            p->inputUp -= decayStep;
            if (p->inputUp < 0) {
                p->inputUp = 0;
            }
        }
        if (axisY > 0 && canMove) {
            p->inputDown += rampStep;
            if (p->inputDown > axisY) {
                p->inputDown = axisY;
            }
        } else {
            p->inputDown -= decayStep;
            if (p->inputDown < 0) {
                p->inputDown = 0;
            }
        }
        if (axisX < 0 && canMove) {
            limit = __builtin_abs(axisX);
            p->inputLeft += rampStep;
            if (p->inputLeft > limit) {
                p->inputLeft = limit;
            }
        } else {
            p->inputLeft -= decayStep;
            if (p->inputLeft < 0) {
                p->inputLeft = 0;
            }
        }
        if (axisX > 0 && canMove) {
            p->inputRight += rampStep;
            if (p->inputRight > axisX) {
                p->inputRight = axisX;
            }
        } else {
            p->inputRight -= decayStep;
            if (p->inputRight < 0) {
                p->inputRight = 0;
            }
        }
    }
    axisY = p->inputUp - p->inputDown;
    axisX = p->inputRight - p->inputLeft;
    moveAngle = ratan2(axisX, axisY);
    distance = SquareRoot0(axisY * axisY + axisX * axisX);
    if (distance > BATTLE_INPUT_RAMP_FULL) {
        distance = BATTLE_INPUT_RAMP_FULL;
    }
    if (distance < BATTLE_INPUT_DEAD_ZONE) {
        distance = 0;
    }
    p->distance = distance;
    if (distance != 0) {
        p->targetAngle = moveAngle + p->facingOffset;
    } else {
        p->targetAngle = 0;
    }
    stickAngle &= 0xFFF;
    if ((u32)(stickAngle - 0x201) < 0x3FF) {
        BattleActorTryBackstep(p);
        p->flags |= BATTLE_ACTOR_FLAG_FACING_AWAY;
    } else {
        p->flags &= ~BATTLE_ACTOR_FLAG_FACING_AWAY;
    }
    if ((p->flags & BATTLE_ACTOR_FLAG_SPAWNING_VERTEX_EFFECTS) && p->distance != 0) {
        diff = __builtin_abs((moveAngle & 0xFFF) - ((ratan2(stickY - BATTLE_STICK_AXIS_CENTER, stickX - BATTLE_STICK_AXIS_CENTER) + BATTLE_ANGLE_QUARTER_TURN) & 0xFFF));
        if (diff >= 0x201) {
            p->flags |= BATTLE_ACTOR_FLAG_SPAWNING_VERTEX_EFFECTS;
        }
    }
}

/* Non-void return type with bare returns: as void gcc fills the beq delay slots
   that retail leaves as nop. */
s32 BattleUpdateActorStatus(BattlingActor* p) {
    if (p->flashTimer != 0) {
        p->flashTimer -= 0x10;
    }
    if (p->state == BATTLE_ACTOR_STATE_KNOCKED_OUT) {
        return;
    }
    if (p->stateTimer >= BATTLE_ACTOR_STATE_TIMER_MAX + 1) {
        p->stateTimer = BATTLE_ACTOR_STATE_TIMER_MAX;
    }
    if (p->stateTimer != 0) {
        p->stateTimer--;
    } else {
        ((ActorFlagBits*)&p->flags)->modelChange = 0;
    }
    if (p->knockbackReentryTimer != 0) {
        p->knockbackReentryTimer--;
    }
    if (p->actionWaitTimer != 0) {
        p->actionWaitTimer--;
    }
    if (p->hitReactionTimer != 0) {
        p->hitReactionTimer--;
    } else {
        p->hitReactionFrames = 0;
        ((ActorFlagBits*)&p->flags)->hitDir = BATTLE_ACTOR_HIT_DIR_STOP >> 20;
    }
    if (p->actionPhaseTimer != 0) {
        p->actionPhase = BATTLE_ACTION_PHASE_BACKSTEP;
        p->actionPhaseTimer--;
    } else if (p->actionPhase == BATTLE_ACTION_PHASE_BACKSTEP) {
        p->actionPhase = BATTLE_ACTION_PHASE_NONE;
    }
    if (p->knockbackTimer != 0) {
        p->knockbackTimer--;
    }
    if (p->gaugePoints != 0) {
        if (p->state & BATTLE_ACTOR_STATE_MOVING) {
            if ((p->flags & BATTLE_ACTOR_FLAGS_GRID_CELL_MASK) == BATTLE_ACTOR_FLAGS_GRID_CELL_DUST) {
                if (p->typeFlags & BATTLE_ACTOR_TYPE_FLAG_DUST_AT_FULL_SPEED) {
                    p->gaugePoints -= 8;
                } else {
                    p->gaugePoints -= 2;
                }
            } else if ((p->flags & BATTLE_ACTOR_FLAGS_GRID_CELL_MASK) == BATTLE_ACTOR_FLAGS_GRID_CELL_SPLASH) {
                p->gaugePoints -= 6;
            } else {
                p->gaugePoints -= 4;
            }
        } else {
            p->gaugePoints -= 8;
        }
        if (p->gaugePoints < 0) {
            p->gaugePoints = 0;
        }
    }
    if (p->state == BATTLE_ACTOR_STATE_KNOCKBACK) {
        if (p->knockbackTimer == 0) {
            p->state = BATTLE_ACTOR_STATE_STILL;
            p->actionPhase = BATTLE_ACTION_PHASE_NONE;
        }
    } else {
        if (p->floorY - 0x30 < p->position.vy) {
            p->state &= ~BATTLE_ACTOR_STATE_AIRBORNE;
        }
        if (p->distance != 0) {
            p->state |= BATTLE_ACTOR_STATE_MOVING;
        } else {
            p->state &= ~1;
        }
    }
    if (((ActorFlagBits*)&p->flags)->animFinished) {
        switch (p->savedModelIndex) {
        case BATTLE_PART_INDEX_LYING:
            if (p->knockbackTimer == 0) {
                ((ActorFlagBits*)&p->flags)->releaseAnim = 1;
            }
            break;
        case BATTLE_PART_INDEX_BACKSTEP:
            if (p->actionPhase != BATTLE_ACTION_PHASE_BACKSTEP) {
                ((ActorFlagBits*)&p->flags)->releaseAnim = 1;
            }
            break;
        case BATTLE_PART_INDEX_AIRBORNE:
            if (p->state & BATTLE_ACTOR_STATE_AIRBORNE) {
                ((ActorFlagBits*)&p->flags)->releaseAnim = 1;
            }
            break;
        }
    }
    p->gaugeValue -= p->gaugeLevel;
    p->gaugeValue -= p->damage;
    if (p->gaugeLevel != 0) {
        if (p->soundTimer == 0) {
            if (BattleGetScreenMode() != BATTLE_SCREEN_MODE_START_REPLAY) {
                BattlePlaySoundEffectById(BATTLE_SOUND_GAUGE_DRAIN);
            }
            p->soundTimer = 0x14;
        }
        p->soundTimer--;
    } else {
        p->soundTimer = 0;
    }
    if (g_BattleIsEventBattle != 0 && BattleIsGaugeAboveFraction(p, BATTLE_EVENT_GAUGE_FLOOR) == 0 && (p->flags & BATTLE_ACTOR_FLAG_PLAYER2)) {
        p->gaugeValue = p->gaugeMax * BATTLE_EVENT_GAUGE_FLOOR / 0x100;
    }
    if (p->gaugeValue < 0) {
        p->gaugeValue = 0;
    }
    if (p->prevGaugeValue != p->gaugeValue) {
        p->prevGaugeValue = p->gaugeValue;
        p->prevGaugeWidth = p->gaugeWidth;
        p->gaugeWidth = (p->gaugeValue * BATTLE_GAUGE_BAR_WIDTH + p->gaugeMax - 1) / p->gaugeMax;
        if (p->gaugeWidth == 1) {
            p->gaugeWidth = 2;
        }
        p->flashTimer = BATTLE_GAUGE_FLASH_START;
    }
    p->gaugeLevel = 0;
    p->damage = 0;
    if (g_BattleMode != BATTLE_MODE_PRACTICE && p->gaugeValue == 0 && g_BattleMode != BATTLE_MODE_DEMO && !((ActorFlagBits*)&p->flags)->knockedOut) {
        p->modelIndex = BATTLE_PART_INDEX_KNOCKED_OUT;
        p->prevPartIndex = BATTLE_PART_INDEX_NONE;
        ((ActorFlagBits*)&p->flags)->modelChange = 1;
        p->state = BATTLE_ACTOR_STATE_KNOCKED_OUT;
        p->actionPhase = BATTLE_ACTION_PHASE_NONE;
        ((ActorFlagBits*)&p->flags)->releaseAnim = 1;
        p->vy -= 0x50;
        if (p->flags & BATTLE_ACTOR_FLAG_PLAYER2) {
            p->pushVx -= rcos(g_BattleFacingAngle) >> 9;
            p->pushVz -= rsin(g_BattleFacingAngle) >> 9;
        } else {
            p->pushVx += rcos(g_BattleFacingAngle) >> 9;
            p->pushVz += rsin(g_BattleFacingAngle) >> 9;
        }
        ((ActorFlagBits*)&p->flags)->knockedOut = 1;
        BattleUpdateControllerActuator(p, 0x14);
        p->hitType = 0;
    }
    return;
}

/* Old-style definition and a non-void return both matter: BattleActorBeginKnockback
   calls it with one argument, and as void gcc fills the beqz delay slot with the
   clamp's addiu where retail leaves a nop. */
char BattleActorApplyImpulse(p, angle, shift, lift)
BattlingActor* p;
s32 angle;
s32 shift;
s32 lift;
{
    p->pushVx += rcos(angle) >> shift;
    p->pushVz += rsin(angle) >> shift;
    if (p->vy >= -0x8B) {
        p->vy -= lift;
    }
    if (p->vy < BATTLE_ACTOR_VY_MIN) {
        p->vy = BATTLE_ACTOR_VY_MIN;
    }
}

void BattleActorBeginKnockback(BattlingActor* p, s32 angle, s32 shift, s32 lift) {
    p->flags |= BATTLE_ACTOR_FLAG_MODEL_CHANGE;
    p->modelIndex = BATTLE_PART_INDEX_KNOCKBACK;
    p->prevPartIndex = BATTLE_PART_INDEX_NONE;
    p->knockbackTimer = BATTLE_ACTOR_KNOCKBACK_FRAMES;
    p->knockbackReentryTimer = BATTLE_ACTOR_KNOCKBACK_REENTRY_FRAMES;
    p->stateTimer = BATTLE_ACTOR_KNOCKBACK_REENTRY_FRAMES;
    p->state = BATTLE_ACTOR_STATE_KNOCKBACK;
    p->actionPhase = BATTLE_ACTION_PHASE_NONE;
    p->stateFlags &= ~BATTLE_ACTOR_STATE_KNOCKBACK_LANDED;
    p->flags &= ~BATTLE_ACTOR_FLAG_RELEASE_ANIM;
    BattleActorApplyImpulse(p, angle, shift, lift);
}

/* non-void return type, bare returns: as void gcc fills the beqz/beq delay
   slots that retail leaves as nop. */
s32 BattleUpdateControllerActuator(BattlingActor* p, s32 duration) {
    u32 flags;

    if (BattleGetScreenMode() == BATTLE_SCREEN_MODE_START_REPLAY) {
        return;
    }
    flags = p->flags;
    if (flags & BATTLE_ACTOR_FLAG_PLAYER2) {
        if (g_BattleMode != BATTLE_MODE_VS_PLAYER && g_BattleMode != BATTLE_MODE_PRACTICE) {
            return;
        }
        if (!(g_BattleOptionBytes.player2Vibration & 1)) {
            return;
        }
        if (flags & BATTLE_ACTOR_FLAG_COM) {
            return;
        }
        ControllerSetActuatorDuration(1, duration);
    } else {
        if (!(g_BattleOptionBytes.player1Vibration & 1)) {
            return;
        }
        if (flags & BATTLE_ACTOR_FLAG_COM) {
            return;
        }
        ControllerSetActuatorDuration(0, duration);
    }
    return;
}

/* Non-void return type: as void gcc fills the beq delay slots that retail
   leaves as nop. */
short BattleActorUpdateHitReaction(BattlingActor* p) {
    s32 targetDistance;
    s32 pushAngle;
    s32 rumbleDuration;
    s32 midHeight;
    s32 hasLift;
    u32 flags;

    rumbleDuration = 4;
    p->hitReactionFrames++;
    if (p->knockbackTimer != 0) {
        if (p->modelIndex == BATTLE_PART_INDEX_LYING) {
            p->modelIndex = BATTLE_PART_INDEX_LYING_HIT;
            p->prevPartIndex = BATTLE_PART_INDEX_NONE;
            p->flags |= BATTLE_ACTOR_FLAG_MODEL_CHANGE;
            goto done;
        }
    } else {
        flags = p->flags;
        if (flags & BATTLE_ACTOR_FLAG_GUARDING) {
            rumbleDuration = 2;
            goto done;
        }
        midHeight = (p->baseVertexPos.vy - p->edgeMidPos.vy) * 2 / 3 + p->edgeMidPos.vy;
        if (p->hitPosition.vy < midHeight) {
            if ((flags & BATTLE_ACTOR_HIT_DIR_MASK) == BATTLE_ACTOR_HIT_DIR_DOWN) {
                p->modelIndex = BATTLE_PART_INDEX_HIT_REPEAT;
                p->prevPartIndex = BATTLE_PART_INDEX_NONE;
                p->flags = (p->flags | BATTLE_ACTOR_FLAG_MODEL_CHANGE) & ~BATTLE_ACTOR_HIT_DIR_MASK;
            } else {
                p->modelIndex = BATTLE_PART_INDEX_HIT_DOWN;
                p->prevPartIndex = BATTLE_PART_INDEX_NONE;
                p->flags = ((p->flags | BATTLE_ACTOR_FLAG_MODEL_CHANGE) & ~BATTLE_ACTOR_HIT_DIR_MASK) | BATTLE_ACTOR_HIT_DIR_DOWN;
            }
        } else {
            if ((flags & BATTLE_ACTOR_HIT_DIR_MASK) == BATTLE_ACTOR_HIT_DIR_UP) {
                p->modelIndex = BATTLE_PART_INDEX_HIT_REPEAT;
                p->prevPartIndex = BATTLE_PART_INDEX_NONE;
                p->flags = (p->flags | BATTLE_ACTOR_FLAG_MODEL_CHANGE) & ~BATTLE_ACTOR_HIT_DIR_MASK;
            } else {
                p->modelIndex = BATTLE_PART_INDEX_HIT_UP;
                p->prevPartIndex = BATTLE_PART_INDEX_NONE;
                p->flags = ((p->flags | BATTLE_ACTOR_FLAG_MODEL_CHANGE) & ~BATTLE_ACTOR_HIT_DIR_MASK) | BATTLE_ACTOR_HIT_DIR_UP;
            }
        }
    }
    pushAngle = ratan2(p->position.vx - p->hitPosition.vx, p->position.vz - p->hitPosition.vz);
    targetDistance = BattleVectorDistance2D(&p->position, p->pTarget);
    if (targetDistance < BattleVectorDistance2D(&p->hitPosition, p->pTarget)) {
        pushAngle += BATTLE_ANGLE_HALF_TURN;
    }
    hasLift = 1;
    switch ((p->hitType - 1) & BATTLE_HIT_KIND_MASK) {
    case BATTLE_HIT_KIND_LIFT:
        p->modelIndex = BATTLE_PART_INDEX_HIT_DOWN;
        p->prevPartIndex = BATTLE_PART_INDEX_NONE;
        p->flags |= BATTLE_ACTOR_FLAG_MODEL_CHANGE;
        BattleActorApplyImpulse(p, pushAngle, 0xC, 0x64);
        break;
    case BATTLE_HIT_KIND_KNOCKBACK:
        BattleActorBeginKnockback(p, pushAngle, 0xB, 0x80);
        break;
    case BATTLE_HIT_KIND_NO_LIFT:
        hasLift = 0;
        /* fallthrough */
    default:
        if (p->knockbackReentryTimer >= BATTLE_ACTOR_KNOCKBACK_REENTRY_MIN || p->hitReactionFrames >= BATTLE_ACTOR_HIT_REACTION_KNOCKBACK_FRAMES) {
            BattleActorBeginKnockback(p, pushAngle, 0xA, 0xA0);
            rumbleDuration = 0xF;
            p->stateTimer = 0;
            p->knockbackReentryTimer = 0;
        } else {
            BattleActorApplyImpulse(p, pushAngle, 0xA, -hasLift & 0x1E);
        }
        break;
    }
done:
    BattleUpdateControllerActuator(p, rumbleDuration);
}

BattleActionSlot* BattleActorSelectActionEntry(BattlingActor* p, s32 isTriangle) {
    s32 idx;

    idx = p->actionIndex * 2;
    if (isTriangle != 0) {
        p->actionIndex = g_BattleActionEntryIndices[idx];
    } else {
        p->actionIndex = g_BattleActionEntryIndices[idx + 1];
    }
    return &p->pActions[p->actionIndex];
}

void BattleActorStartVertexEffects(BattlingActor* p) {
    p->flags |= BATTLE_ACTOR_FLAG_SPAWNING_VERTEX_EFFECTS;
}

void BattleUpdateActorState(BattlingActor* p) {
    BattleActionSlot* pAction;
    s32 lunge;

    if (p->state == BATTLE_ACTOR_STATE_KNOCKED_OUT) {
        return;
    }
    if (p->hitType != 0) {
        BattleActorUpdateHitReaction(p);
        return;
    }
    lunge = 0;
    if (p->stateTimer != 0) {
        BattleResetMessageQueue(p);
        return;
    }
    ((ActorFlagBits*)&p->flags)->actionStarted = 0;
    if (p->actionWaitTimer != 0) {
        BattleResetMessageQueue(p);
    }
    if (((ActorFlagBits*)&p->flags)->animFinished) {
        if (p->actionPhase != BATTLE_ACTION_PHASE_BACKSTEP) {
            p->actionPhase = BATTLE_ACTION_PHASE_NONE;
        }
    }
    if (p->actionPhase == BATTLE_ACTION_PHASE_NONE && p->state != BATTLE_ACTOR_STATE_KNOCKBACK) {
        switch (BattleDequeueMessage(p)) {
        case BATTLE_MESSAGE_ATTACK_TRIANGLE:
            if (p->actionWaitTimer == 0) {
                pAction = BattleActorSelectActionEntry(p, 1);
                goto actionEntry;
            }
            break;
        case BATTLE_MESSAGE_ATTACK_CIRCLE:
            if (p->actionWaitTimer == 0) {
                pAction = BattleActorSelectActionEntry(p, 0);
                goto actionEntry;
            }
            break;
        actionEntry:
            if (!(p->state & BATTLE_ACTOR_STATE_AIRBORNE)) {
                if (pAction->modelOffset != 0) {
                    p->modelIndex = pAction->modelOffset + BATTLE_PART_INDEX_ACTION_BASE;
                    p->prevPartIndex = BATTLE_PART_INDEX_NONE;
                    ((ActorFlagBits*)&p->flags)->modelChange = 1;
                    if (pAction->lunge != 0) {
                        lunge = 1;
                    }
                    ((ActorFlagBits*)&p->flags)->actionStarted = 1;
                    p->actionPhase = BATTLE_ACTION_PHASE_ACTION;
                    p->pActionEntry = pAction;
                    p->gaugePercent = p->pActionRow->actionPercents[p->actionIndex - 1] * p->pActionRow->scale / BATTLE_PERCENT_SCALE;
                } else {
                    p->actionWaitTimer = 0xF;
                    BattleResetMessageQueue(p);
                }
            }
            break;
        case BATTLE_MESSAGE_NONE:
            BattleResetMessageQueue(p);
            break;
        case BATTLE_MESSAGE_SHOT:
            if (p->actionWaitTimer == 0 && p->pActionRow->percent != 0 && p->typeId != 0x29) {
                if (p->state & BATTLE_ACTOR_STATE_AIRBORNE) {
                    p->modelIndex = BATTLE_PART_INDEX_SHOT_AIRBORNE;
                    p->prevPartIndex = BATTLE_PART_INDEX_NONE;
                    ((ActorFlagBits*)&p->flags)->modelChange = 1;
                } else {
                    p->modelIndex = BATTLE_PART_INDEX_SHOT;
                    p->prevPartIndex = BATTLE_PART_INDEX_NONE;
                    ((ActorFlagBits*)&p->flags)->modelChange = 1;
                }
                lunge = 1;
                p->actionPhase = BATTLE_ACTION_PHASE_ACTION;
                ((ActorFlagBits*)&p->flags)->actionStarted = 1;
            }
            break;
        case BATTLE_MESSAGE_JUMP:
            if (p->knockbackTimer != 0) {
                return;
            }
            if (!(p->state & BATTLE_ACTOR_STATE_AIRBORNE)) {
                BattleEffectAddSlotFromVector(&p->edgeMidPos, BATTLE_EFFECT_SHEET_JITTERED + BATTLE_EFFECT_SHEET_RISING);
                p->vy -= 0x8C;
                p->state |= BATTLE_ACTOR_STATE_AIRBORNE;
                BattleActorStopSound(p, BATTLE_ACTOR_SOUND_JUMP);
                BattlePlayActorSoundPair(p, BATTLE_ACTOR_SOUND_JUMP, &p->edgeMidPos, BATTLE_SOUND_POSITION_FOLLOW);
            }
            break;
        case BATTLE_MESSAGE_BACKSTEP:
            p->modelIndex = BATTLE_PART_INDEX_BACKSTEP;
            p->prevPartIndex = BATTLE_PART_INDEX_NONE;
            ((ActorFlagBits*)&p->flags)->modelChange = 1;
            BattlePlayActorSoundPair(p, BATTLE_ACTOR_SOUND_BACKSTEP, &p->position, BATTLE_SOUND_POSITION_FOLLOW);
            p->actionPhaseTimer = 6;
            p->actionPhase = BATTLE_ACTION_PHASE_BACKSTEP;
            break;
        }
    }
    p->animSpeedBonus = 0;
    ((ActorFlagBits*)&p->flags)->guarding = 0;
    switch (p->state) {
    case BATTLE_ACTOR_STATE_STILL:
        p->targetAngle = 0;
        switch (p->actionPhase) {
        case BATTLE_ACTION_PHASE_NONE:
            if (((ActorFlagBits*)&p->flags)->guardInput) {
                p->modelIndex = BATTLE_PART_INDEX_GUARD;
                if (((ActorFlagBits*)&p->flags)->guardFrames == 2) {
                    ((ActorFlagBits*)&p->flags)->guarding = 1;
                } else {
                    ((ActorFlagBits*)&p->flags)->guardFrames++;
                }
            } else {
                p->modelIndex = BATTLE_PART_INDEX_STAND;
            }
            break;
        case BATTLE_ACTION_PHASE_ACTION:
            if (lunge != 0) {
                p->steerSpeed += 0x40;
            }
            break;
        case BATTLE_ACTION_PHASE_BACKSTEP:
            BattleActorStartVertexEffects(p);
            break;
        }
        p->angleOffset = BattleStepAngleToward(p->angleOffset, p->targetAngle, BATTLE_ANGLE_STEP_PER_FRAME);
        break;
    case BATTLE_ACTOR_STATE_MOVING:
        p->animSpeedBonus = p->distance * p->speedScale / 4096;
        switch (p->actionPhase) {
        case BATTLE_ACTION_PHASE_NONE:
            p->modelIndex = BATTLE_PART_INDEX_MOVE;
            break;
        case BATTLE_ACTION_PHASE_ACTION:
            if (lunge != 0) {
                p->steerSpeed += 0x40;
            }
            break;
        case BATTLE_ACTION_PHASE_BACKSTEP:
            BattleActorStartVertexEffects(p);
            break;
        }
        p->angleOffset = BattleStepAngleToward(p->angleOffset, p->targetAngle, BATTLE_ANGLE_STEP_PER_FRAME);
        if ((p->flags & BATTLE_ACTOR_FLAGS_GRID_CELL_MASK) == BATTLE_ACTOR_FLAGS_GRID_CELL_SPLASH && !(p->typeFlags & BATTLE_ACTOR_TYPE_FLAG_IGNORES_SPLASH)) {
            ((ActorFlagBits*)&p->flags)->dashing = 0;
        }
        break;
    case BATTLE_ACTOR_STATE_AIRBORNE:
        p->distance = 0;
        p->steerSpeed = 0;
        p->targetAngle = 0;
        if (p->actionPhase == BATTLE_ACTION_PHASE_NONE) {
            p->modelIndex = BATTLE_PART_INDEX_AIRBORNE;
        }
        break;
    case BATTLE_ACTOR_STATE_MOVING | BATTLE_ACTOR_STATE_AIRBORNE:
        if (p->actionPhase == BATTLE_ACTION_PHASE_NONE) {
            p->modelIndex = BATTLE_PART_INDEX_AIRBORNE;
        }
        break;
    case BATTLE_ACTOR_STATE_KNOCKBACK:
        p->distance = 0;
        break;
    }
    p->stepDistance = p->distance * p->stepScale * p->speedScale >> 16;
    if (!(p->flags & BATTLE_ACTOR_FLAG_DASHING)) {
        p->stateFlags &= ~BATTLE_ACTOR_STATE_DASH_EXHAUSTED;
    }
    if (p->flags & BATTLE_ACTOR_FLAG_DASHING) {
        if (p->actionPhase == BATTLE_ACTION_PHASE_NONE && !(p->stateFlags & BATTLE_ACTOR_STATE_DASH_EXHAUSTED) && p->stepDistance >= 0x31 && (u32)(p->state - BATTLE_ACTOR_STATE_AIRBORNE) >= 2) {
            if (BattleAccumulateGaugePoints(p, BATTLE_GAUGE_DASH_COST, BATTLE_GAUGE_SPEND_DASH) != 0) {
                p->stepDistance *= 2;
                p->animSpeedBonus *= 2;
            } else {
                ((ActorFlagBits*)&p->flags)->dashing = 0;
                p->stateFlags |= BATTLE_ACTOR_STATE_DASH_EXHAUSTED;
            }
            if (g_BattleCameraLerpFrames >= 2) {
                g_BattleCameraLerpFrames = 1;
            }
        }
    }
    if (p->state == BATTLE_ACTOR_STATE_STILL || (p->stateFlags & BATTLE_ACTOR_STATE_DASH_EXHAUSTED)) {
        ((ActorFlagBits*)&p->flags)->dashing = 0;
    }
}

void BattleActorApplyCenterPosition(BattlingActor* p) {
    p->position = p->edgeMidPos;
    p->modelIndex = BATTLE_PART_INDEX_STAND;
    p->state = BATTLE_ACTOR_STATE_STILL;
    p->actionPhase = BATTLE_ACTION_PHASE_NONE;
    p->flags |= BATTLE_ACTOR_FLAG_SNAP_NEXT_ANIM;
}

/* 89.19%: every call, both lerp limiter paths, the actionPhase==4 reset, the 0x40000
   cos/sin pair, the p->steerSpeed steer block, the g_BattleAiTargetDistance target-follow block and
   the final fade all line up, and the frame is retail's exactly (0x30, s0/s1/s2,
   delta at sp+0x10). Three residuals, all allocator/scheduling, no structure:
   - the p->actionPhase==2 block: retail keeps the 0xFFF7FFFF mask in $a0, the 0x90C
     value in $v1 and the flags in $v0, and its two `sw 0xD0` stores are merged by
     cross-jumping into one at the join; ours uses $v0/$a0/$v1 and sinks the store
     into the following `if (p->flags & 0x40000)` arm. Declaring a shared `u32
     flags` local and storing once after the if/else removes the duplicate store
     but gcc then sinks it 2 instructions late (worth 1 store, lost elsewhere).
   - every `mult` here yields `mfhi $t1` in retail and `mfhi $a3` in ours (6
     sites); the multiset is otherwise identical.
   - the g_BattleAiTargetDistance block: retail issues all three p->pTarget loads first (raw
     values spilled to sp+0x10..0x18) and pipelines the three mults; ours computes
     one delta at a time. A `VECTOR target = p->pTarget->position;` copy at the head
     of the block gets the pipelined shape but costs 0x10 of frame (0x40 vs 0x30),
     which is the wrong trade. The switch on ((p->flags >> 29) & 3) needs its
     operand in a local (`gridCell`) to get retail's slti pivot; pushRetention must be
     `= 0x80` before the switch with an empty case 2, otherwise gcc emits a flat
     compare chain.
*/
void BattleActorUpdateVelocity(BattlingActor* p) {
    s32 speed;
    s32 facingTarget;
    s32 pushRetention;
    s32 gridCell;

    p->prevPosition = p->position;
    p->prevEdgeMidPos = p->edgeMidPos;
    speed = p->stepDistance;
    facingTarget = g_BattleFacingAngle;
    if (p->flags & BATTLE_ACTOR_FLAG_PLAYER2) {
        facingTarget += BATTLE_ANGLE_HALF_TURN;
    }
    if (p->state == BATTLE_ACTOR_STATE_STILL) {
        if (p->angleOffset != 0) {
            p->facingAngle = facingTarget;
        } else {
            p->facingAngle = BattleStepAngleToward(p->facingAngle, facingTarget, BATTLE_ANGLE_STEP_PER_FRAME);
        }
        if (g_BattleCameraLerpFrames >= 5) {
            g_BattleCameraLerpFrames = 4;
        }
    } else if (p->state == BATTLE_ACTOR_STATE_MOVING) {
        if (g_BattleActorDistance2D >= 0x101) {
            if (p->angleOffset != 0) {
                p->facingAngle = facingTarget;
            } else {
                p->facingAngle = BattleStepAngleToward(p->facingAngle, facingTarget, BATTLE_ANGLE_STEP_PER_FRAME);
            }
        }
        if (g_BattleCameraLerpFrames >= 3) {
            g_BattleCameraLerpFrames = 2;
        }
    }
    if (p->actionPhase == BATTLE_ACTION_PHASE_BACKSTEP) {
        speed = -(p->actionPhaseTimer * 0x50) / 3;
        p->angle = facingTarget;
        p->facingAngle = facingTarget;
        p->angleOffset = 0;
        p->stepDistance = 0;
        p->inputDown = 0;
        p->inputUp = 0;
        p->inputLeft = 0;
        p->inputRight = 0;
    } else {
        p->angle = p->facingAngle + p->angleOffset;
    }
    if (p->actionPhase == BATTLE_ACTION_PHASE_ACTION) {
        if ((p->flags & 1) || (p->state & BATTLE_ACTOR_STATE_AIRBORNE)) {
            p->actionAngle = facingTarget;
        }
        p->angle = p->actionAngle;
        p->flags = (p->flags | BATTLE_ACTOR_FLAG_MOVE_LOCKED) & ~BATTLE_ACTOR_FLAG_SPAWNING_VERTEX_EFFECTS;
    } else {
        p->flags &= ~BATTLE_ACTOR_FLAG_MOVE_LOCKED;
    }
    if (p->flags & BATTLE_ACTOR_FLAG_GROUNDED) {
        p->vx = -(rcos(p->facingAngle + p->angleOffset) * speed) >> 12;
        p->vz = -(rsin(p->facingAngle + p->angleOffset) * speed) >> 12;
    } else {
        p->flags &= ~BATTLE_ACTOR_FLAG_SPAWNING_VERTEX_EFFECTS;
    }
    p->vy += 0xA;
    if (p->steerSpeed != 0 && p->position.vy == p->floorY) {
        p->steerSpeed = p->steerSpeed * 0xA0 / 256;
        p->steerVx = -(rcos(facingTarget) * p->steerSpeed) >> 12;
        p->steerVz = -(rsin(facingTarget) * p->steerSpeed) >> 12;
        p->vx += p->steerVx;
        p->vy += p->steerVy;
        p->vz += p->steerVz;
    }
    if (g_BattleAiTargetDistance >= 0x281 && g_BattleRubberBandEnabled != 0) {
        VECTOR delta;

        delta.vx = p->pTarget->position.vx;
        delta.vy = p->pTarget->position.vy;
        delta.vz = p->pTarget->position.vz;
        delta.vx -= p->position.vx;
        delta.vy -= p->position.vy;
        delta.vz -= p->position.vz;
        delta.vx /= 48;
        delta.vy /= 48;
        delta.vz /= 48;
        p->vx += delta.vx;
        p->vy += delta.vy;
        p->vz += delta.vz;
    }
    gridCell = (p->flags >> 29) & 3;
    pushRetention = 0x80;
    switch (gridCell) {
    case BATTLE_GRID_CELL_SPLASH:
        pushRetention = 0;
        break;
    case 0:
        pushRetention = 0xFF;
        break;
    case 2:
        break;
    case BATTLE_GRID_CELL_DUST:
        pushRetention = 0;
        break;
    }
    if (p->state == BATTLE_ACTOR_STATE_KNOCKBACK) {
        pushRetention = 0xFF;
    }
    if (p->flags & BATTLE_ACTOR_FLAG_GROUNDED) {
        p->pushVx = p->pushVx * pushRetention / 256;
        p->pushVz = p->pushVz * pushRetention / 256;
    }
    p->vx += p->pushVx;
    p->vy += p->pushVy;
    p->vz += p->pushVz;
}

// Returns the index of the edge the segment pFrom..pTo meets, and writes the
// edge's vector to *ppEdge.
s32 BattleActorSelectEdgeForSegment(VECTOR* pFrom, VECTOR* pTo, BattlingActor* pEdges, VECTOR** ppEdge) {
    s32 dz;
    s32 dx;
    s32 side0;
    s32 side1;
    s32 side2;
    s32 prod1;
    s32 prod2;

    dz = pFrom->vz - pTo->vz;
    dx = pTo->vx - pFrom->vx;
    side0 = dz * pEdges->prevPosition.vx + dx * pEdges->prevPosition.vz + pFrom->vx * pTo->vz - pTo->vx * pFrom->vz;
    side1 = dz * pEdges->baseVertexPos.vx + dx * pEdges->baseVertexPos.vz + pFrom->vx * pTo->vz - pTo->vx * pFrom->vz;
    side2 = dz * pEdges->edgeMidPos.vx + dx * pEdges->edgeMidPos.vz + pFrom->vx * pTo->vz - pTo->vx * pFrom->vz;
    if (side0 < 0) {
        side0 = -1;
    } else if (side0 > 0) {
        side0 = 1;
    }
    if (side1 < 0) {
        side1 = -1;
    } else if (side1 > 0) {
        side1 = 1;
    }
    if (side2 < 0) {
        side2 = -1;
    } else if (side2 > 0) {
        side2 = 1;
    }
    prod1 = side1 * side0;
    prod2 = side2 * side0;
    if (prod1 < 0) {
        if (prod2 < 0) {
            s32 dist92C = BattleVectorDistance2D(&pEdges->baseVertexPos, pFrom);
            if (BattleVectorDistance2D(&pEdges->edgeMidPos, pFrom) < dist92C) {
                *ppEdge = &pEdges->baseVertexPos;
            } else {
                *ppEdge = &pEdges->edgeMidPos;
            }
            return 0;
        }
        *ppEdge = &pEdges->baseVertexPos;
        return 1;
    }
    if (prod2 < 0) {
        *ppEdge = &pEdges->edgeMidPos;
        return 2;
    }
    {
        s32 dist92C = BattleVectorDistance2D(&pEdges->baseVertexPos, pFrom);
        if (dist92C < BattleVectorDistance2D(&pEdges->edgeMidPos, pFrom)) {
            *ppEdge = &pEdges->baseVertexPos;
        } else {
            *ppEdge = &pEdges->edgeMidPos;
        }
    }
    return 3;
}

// Pushes two actors apart along the perpendicular of the segment between their
// previous positions when their vertical spans meet, sharing the push between them
// by the length of their velocity vectors.  Gives up while the pair is farther
// apart than BATTLE_ACTOR_SEPARATION_RANGE_MAX.
s32 BattlePushActorsApart(BattlingActor* p, BattlingActor* q) {
    s32 tmp[4]; // unused: reproduces the original's 0x10-byte frame slot
    VECTOR edge1;
    VECTOR edge2;
    VECTOR mid;
    VECTOR perp;
    VECTOR* pEdge1;
    VECTOR* pEdge2;
    VECTOR* pPrev;
    s32 radiusP;
    s32 radiusQ;
    s32 radiusSum;
    s32 dist;
    s32 dist0; // reused: holds the first edge distance, then the push angle
    s32 dist2;
    s32 speedP;
    s32 speedQ;
    s32 speedSum;

    if (g_BattleActorDistance2D > BATTLE_ACTOR_SEPARATION_RANGE_MAX) {
        return;
    }
    if ((p->edgeMidPos.vy < q->baseVertexPos.vy && q->edgeMidPos.vy < p->edgeMidPos.vy) ||
        (q->baseVertexPos.vy < p->baseVertexPos.vy && p->baseVertexPos.vy < q->edgeMidPos.vy) ||
        (q->edgeMidPos.vy < p->baseVertexPos.vy && p->edgeMidPos.vy < q->edgeMidPos.vy) ||
        (p->baseVertexPos.vy < q->baseVertexPos.vy && q->baseVertexPos.vy < p->edgeMidPos.vy)) {
        mid.vx = (p->prevPosition.vx + q->prevPosition.vx) / 2;
        mid.vz = (p->prevPosition.vz + q->prevPosition.vz) / 2;
        perp.vz = (q->prevPosition.vx - p->prevPosition.vx) + mid.vz;
        perp.vx = (p->prevPosition.vz - q->prevPosition.vz) + mid.vx;
        radiusP = p->pScript->radius;
        radiusQ = q->pScript->radius;
        BattleActorSelectEdgeForSegment(&mid, &perp, p, &pEdge1);
        BattleActorSelectEdgeForSegment(&mid, &perp, q, &pEdge2);
        edge1 = *pEdge1;
        edge2 = *pEdge2;
        edge1.vx -= p->prevPosition.vx;
        edge1.vy -= p->prevPosition.vy;
        edge1.vz -= p->prevPosition.vz;
        edge2.vx -= q->prevPosition.vx;
        edge2.vy -= q->prevPosition.vy;
        edge2.vz -= q->prevPosition.vz;
        edge1.vx += p->position.vx;
        edge1.vy += p->position.vy;
        edge1.vz += p->position.vz;
        edge2.vx += q->position.vx;
        edge2.vy += q->position.vy;
        edge2.vz += q->position.vz;
        dist = BattleVectorDistance2D(&edge1, &edge2);
        radiusSum = radiusP + radiusQ;
        if (dist < radiusSum) {
            pPrev = &p->prevPosition;
            dist0 = BattleVectorDistance2D(pPrev, &edge1);
            dist2 = BattleVectorDistance2D(pPrev, &edge2);
            if (dist2 < dist0) {
                dist += radiusSum;
            } else {
                dist = radiusSum - dist;
            }
            dist0 = ratan2(p->prevPosition.vx - q->prevPosition.vx, p->prevPosition.vz - q->prevPosition.vz);
            speedP = BattleVectorLength2D(&p->vx);
            speedQ = BattleVectorLength2D(&q->vx);
            speedSum = speedP + speedQ;
            if (speedSum == 0) {
                speedQ = 1;
                speedP = 1;
                speedSum = 2;
            }
            speedP = ((speedP * dist) << 8) / speedSum;
            speedQ = ((speedQ * dist) << 8) / speedSum;
            p->position.vx += (rcos(dist0) * speedQ) >> 20;
            p->position.vz += (rsin(dist0) * speedQ) >> 20;
            q->position.vx -= (rcos(dist0) * speedP) >> 20;
            q->position.vz -= (rsin(dist0) * speedP) >> 20;
        }
    }
}

void BattleActorUpdateGroundMovement(BattlingActor* p) {
    s32 tmp[4]; // unused: reproduces the original's 0x10-byte frame slot

    p->floorY = BattleGetFloorHeightAtPosition(p, 1);
    p->flags = (p->flags & ~BATTLE_ACTOR_FLAGS_GRID_CELL_MASK) |
               (((BattleGetGridCellAtPosition(p) >> 24) & 3) << 29);
    if ((p->flags & BATTLE_ACTOR_FLAGS_GRID_CELL_MASK) == BATTLE_ACTOR_FLAGS_GRID_CELL_DUST) {
        p->dustStepTimer = 15;
    }
    BattleMovePointInsideRadius(p, &p->vx, BATTLE_ARENA_RADIUS);
    p->flags &= ~BATTLE_ACTOR_FLAG_GROUNDED;
    if (p->floorY < p->position.vy + p->vy) {
        p->flags |= BATTLE_ACTOR_FLAG_GROUNDED;
        if (p->state == BATTLE_ACTOR_STATE_KNOCKBACK) {
            if (!(p->stateFlags & BATTLE_ACTOR_STATE_KNOCKBACK_LANDED)) {
                BattlePlayActorSoundPair(p, BATTLE_ACTOR_SOUND_LAND, &p->position, BATTLE_SOUND_POSITION_FOLLOW);
                BattleUpdateControllerActuator(p, 6);
            }
            p->stateFlags |= BATTLE_ACTOR_STATE_KNOCKBACK_LANDED;
            if (p->vy >= BATTLE_ACTOR_BOUNCE_VY_MIN) {
                p->vy = -p->vy / 3;
            } else {
                p->vy = 0;
            }
        } else {
            p->vy = 0;
        }
        p->position.vy = p->floorY;
    }
    p->position.vx += p->vx;
    p->position.vy += p->vy;
    p->position.vz += p->vz;
}

void BattleActorSetPartTransform(BattlingActor* p) {
    p->pModelNode->position.vx = p->position.vx;
    p->pModelNode->position.vy = p->position.vy;
    p->pModelNode->position.vz = p->position.vz;
    p->pModelNode->rotation.vy = p->angle;
}

void BattleActorResetUnk15D8(UnkStruct1* p) {
    p->unk0 = 0x100;
    p->unk4 = 0x10;
    p->unk2 = 0;
    p->unk6 = 0;
    p->unk8 = 0;
    p->unkA = 0x30;
    p->unkC = 0x30;
}

// Empties one side's gauge display.
#define RESET_SLOT_GAUGE(side)                                \
    do {                                                      \
        g_BattleSlotGauges[side].value = "";     \
        g_BattleSlotGauges[side].prevValue = 0;               \
        g_BattleSlotGauges[side].percent = 0;                 \
        g_BattleSlotGauges[side].frameStart = 0;              \
        g_BattleSlotGauges[side].frameCurrent = 0;            \
    } while (0)

void BattleActorResetForRound(BattlingActor* p) {
    BattleModelNode* pModelNode;
    BattleModel* pModel;
    BattleActorScript* pScript;
    u16 modelScale;
    s16 speedScale;
    s32 i;

    pModelNode = p->pModelNode;
    pScript = p->pScript;
    p->position.vz = 0;
    p->position.vy = 0;
    p->position.vx = 0;
    p->vz = 0;
    p->vy = 0;
    p->vx = 0;
    p->pushVz = 0;
    p->pushVy = 0;
    p->pushVx = 0;
    pModel = pModelNode->payload.pModel;
    modelScale = pScript->modelScale;
    pModel->scale.vz = modelScale;
    pModel->scale.vy = modelScale;
    pModel->scale.vx = modelScale;
    p->inputRampStep = 0x10;
    p->inputDecayStep = 0x10;
    p->unkA8 = 0x60;
    p->gaugeValue = BATTLE_GAUGE_VALUE_MAX;
    p->prevGaugeValue = BATTLE_GAUGE_VALUE_MAX;
    p->gaugeMax = BATTLE_GAUGE_VALUE_MAX;
    p->breakThresholdOffset = 0x480;
    p->flashTimer = BATTLE_GAUGE_FLASH_START;
    p->angle = 0;
    p->state = BATTLE_ACTOR_STATE_STILL;
    p->actionPhase = BATTLE_ACTION_PHASE_NONE;
    p->gaugePoints = 0;
    p->gaugeLevel = 0;
    p->soundTimer = 0;
    p->gaugeWidth = 0x7F;
    p->prevGaugeWidth = 0x7F;
    p->damage = 0;
    p->actionIndex = 0;
    p->stateTimer = 0;
    p->knockbackReentryTimer = 0;
    p->hitReactionTimer = 0;
    p->knockbackTimer = 0;
    for (i = 0; i < BATTLE_EFFECT_SLOT_COUNT; i++) {
        p->effectSlots[i].active = 0;
        p->effectSlots[i].life = 0;
    }
    for (i = BATTLE_HIT_SLOT_COUNT - 1; i >= 0; i--) {
        p->slots[i].slotFlags.byte.state = BATTLE_HIT_SLOT_FREE;
    }
    p->unkF4 = 1;
    BattleResetMessageQueue(p);
    p->prevPartIndex = BATTLE_PART_INDEX_NONE;
    ((ActorFlagBits*)&p->flags)->modelChange = 0;
    ((ActorFlagBits*)&p->flags)->snapNextAnim = 1;
    ((ActorFlagBits*)&p->flags)->spinDir = 1;
    p->modelIndex = BATTLE_PART_INDEX_STAND;
    p->actionPhaseTimer = 0;
    p->facingOffset = p->sideBaseAngle + 0x800;
    ((ActorStateBits*)&p->stateFlags)->prevMode = BATTLE_ACTOR_MODE_STILL;
    ((ActorStateBits*)&p->stateFlags)->mode = BATTLE_ACTOR_MODE_STILL;
    ((ActorFlagBits*)&p->flags)->knockedOut = 0;
    p->stepScale = pScript->stepScale;
    speedScale = pScript->speedScale;
    p->unk15F6 = 0x100;
    p->unk15F8 = 0;
    p->gaugeLevelsMode1 = 0;
    p->gaugeLevelsMode2 = 0;
    p->message3Count = 0;
    p->message12Count = 0;
    p->dustStepTimer = 0;
    ((ActorFlagBits*)&p->flags)->guarding = 0;
    ((ActorFlagBits*)&p->flags)->guardInput = 0;
    ((ActorFlagBits*)&p->flags)->guardFrames = 0;
    p->baseSpeedScale = speedScale;
    p->speedScale = speedScale;
    ((ActorStateBits*)&p->stateFlags)->knockbackLanded = 0;
    p->pActionEntry = g_BattleDefaultActionEntry;
    g_BattleDefaultActionDrawTrail = 1;
    RESET_SLOT_GAUGE(BATTLE_ACTOR_SIDE(p));
    BattleInitActorWork(p);
    BattleActorResetUnk15D8(&p->unk15D8);
    BattleInitSemiTransQuadPacket(p);
    p->actionWaitTimer = 0;
    p->hitsTaken = 0;
    ((ActorStateBits*)&p->stateFlags)->dashExhausted = 0;
}

void BattleActorUpdateVertexPositionsAndEffects(BattlingActor* p) {
    BattleActorScript* pScript = p->pScript;
    s32 points[3][4];
    s32 side;

    BattleTransformEntryVertex(p, pScript->partIndex0, pScript->vertexIndex0, points[0]);
    BattleTransformEntryVertex(p, pScript->partIndex1, pScript->vertexIndex1, points[1]);
    p->edgeMidPos.vx = (points[0][0] + points[1][0]) / 2;
    p->edgeMidPos.vy = (points[0][1] + points[1][1]) / 2;
    p->edgeMidPos.vz = (points[0][2] + points[1][2]) / 2;

    if ((p->flags & BATTLE_ACTOR_FLAG_SPAWNING_VERTEX_EFFECTS) && (p->flags & BATTLE_ACTOR_FLAGS_GRID_CELL_MASK) != BATTLE_ACTOR_FLAGS_GRID_CELL_SPLASH && !(p->typeFlags & BATTLE_ACTOR_TYPE_FLAG_NO_VERTEX_EFFECTS)) {
        BattleEffectAddSlotFromVector(points[0], BATTLE_EFFECT_SHEET_JITTERED + BATTLE_EFFECT_SHEET_RISING);
        BattleEffectAddSlotFromVector(points[1], BATTLE_EFFECT_SHEET_JITTERED + BATTLE_EFFECT_SHEET_RISING);
    }

    if (p->dustStepTimer != 0) {
        if (points[0][1] + 0x40 > p->floorY - 0x20) {
            if (p->prevVertex0Y + 6 < points[0][1]) {
                BattleSpawnSpriteEntries(points[0], 0x20);
            }
        }
        if (points[1][1] + 0x40 > p->floorY - 0x20) {
            if (p->prevVertex1Y + 6 < points[1][1]) {
                BattleSpawnSpriteEntries(points[1], 0x20);
            }
        }
        p->dustStepTimer--;
    }

    if ((p->flags & BATTLE_ACTOR_FLAGS_GRID_CELL_MASK) == BATTLE_ACTOR_FLAGS_GRID_CELL_SPLASH) {
        BattleSpawnParticleSlots(&p->edgeMidPos, &p->prevEdgeMidPos);
    }

    if (BattleGetScreenMode() != BATTLE_SCREEN_MODE_TUTORIAL && (p->flags & BATTLE_ACTOR_FLAGS_GRID_CELL_MASK) == BATTLE_ACTOR_FLAGS_GRID_CELL_SPLASH && p->edgeMidPos.vy >= 0x81 &&
        p->prevEdgeMidPos.vy < 0x80) {
        BattlePlaySoundEffectByIdx(p, BATTLE_SOUND_ELEMENT_SPLASH, &p->edgeMidPos, BATTLE_SOUND_POSITION_FOLLOW);
    }

    p->prevVertex0Y = points[0][1];
    p->prevVertex1Y = points[1][1];
    BattleTransformEntryVertex(p, pScript->basePartIndex, pScript->baseVertexIndex, &p->baseVertexPos);

    p->baseVertexPos.vy -= 0x38;
    p->midPosition.vx = (p->edgeMidPos.vx + p->baseVertexPos.vx) / 2;
    p->midPosition.vz = (p->edgeMidPos.vz + p->baseVertexPos.vz) / 2;
    p->midPosition.vy = (p->edgeMidPos.vy + p->baseVertexPos.vy) / 2;

    if ((p->flags & BATTLE_ACTOR_FLAG_DASHING) && p->actionPhase == BATTLE_ACTION_PHASE_NONE && (p->state & BATTLE_ACTOR_STATE_MOVING)) {
        BattleEffectSetColor(&p->effectColor);
        side = BATTLE_ACTOR_SIDE(p);
        BattleEffectAddBeamSlot(side, &p->baseVertexPos, &p->edgeMidPos, side);
        if (!(p->flags & BATTLE_ACTOR_FLAG_PREV_DASHING)) {
            BattleActorStopSound(p, BATTLE_ACTOR_SOUND_DASH_START);
            BattlePlayActorSoundPair(p, BATTLE_ACTOR_SOUND_DASH_START, &p->edgeMidPos, BATTLE_SOUND_POSITION_FOLLOW);
        }
    }

    if (p->actionPhase != BATTLE_ACTION_PHASE_BACKSTEP) {
        if (p->state != BATTLE_ACTOR_STATE_MOVING) {
            ((ActorStateBits*)&p->stateFlags)->mode = BATTLE_ACTOR_MODE_STILL;
        } else {
            ((ActorStateBits*)&p->stateFlags)->mode = BATTLE_ACTOR_MODE_MOVE;
            if (p->flags & BATTLE_ACTOR_FLAG_DASHING) {
                ((ActorStateBits*)&p->stateFlags)->mode = BATTLE_ACTOR_MODE_DASH;
            }
        }
        if (p->actionPhase == BATTLE_ACTION_PHASE_ACTION) {
            ((ActorStateBits*)&p->stateFlags)->mode = BATTLE_ACTOR_MODE_ACTION;
        }
    }

    if (((ActorStateBits*)&p->stateFlags)->mode != ((ActorStateBits*)&p->stateFlags)->prevMode) {
        switch (((ActorStateBits*)&p->stateFlags)->mode) {
        case BATTLE_ACTOR_MODE_STILL:
        case BATTLE_ACTOR_MODE_ACTION:
            BattleActorStopSound(p, BATTLE_ACTOR_SOUND_MOVE);
            BattleActorStopSound(p, BATTLE_ACTOR_SOUND_DASH);
            break;
        case BATTLE_ACTOR_MODE_MOVE:
            BattlePlayActorSoundPair(p, BATTLE_ACTOR_SOUND_MOVE, &p->position, BATTLE_SOUND_POSITION_FOLLOW);
            BattleActorStopSound(p, BATTLE_ACTOR_SOUND_DASH);
            break;
        case BATTLE_ACTOR_MODE_DASH:
            BattlePlayActorSoundPair(p, BATTLE_ACTOR_SOUND_DASH, &p->edgeMidPos, BATTLE_SOUND_POSITION_FOLLOW);
            BattleActorStopSound(p, BATTLE_ACTOR_SOUND_MOVE);
            break;
        }
    }

    ((ActorFlagBits*)&p->flags)->prevDashing = ((ActorFlagBits*)&p->flags)->dashing;
    p->prevState = p->state;
    ((ActorStateBits*)&p->stateFlags)->prevMode = ((ActorStateBits*)&p->stateFlags)->mode;
}

// Aim the camera at the two combatants: the facing angle and their distance are
// published for the rest of the battle code, the camera target is mirrored on their
// midpoint, and the camera orbits to the nearer of the two candidate points on an
// orbit of radius dist*2/3 + 0xC0, moving a fraction of the way each frame.
// 'height = dist + 0x40;' has to be its own statement and the y of posA has to be
// written before its x: together they are what puts retail's addiu of the height in
// the clamp's delay slot and computes targetY - height above the rcos call.
void BattleOrbitCameraAroundCombatants(BattlingActor* p1, BattlingActor* p2) {
    VECTOR posA;
    VECTOR posB;
    s32 angle;
    s32 dist2d;
    s32 dist;
    s32 radius;
    s32 lenA;
    s32 lenB;
    s32 height;

    if (g_BattleEventStarted != 0) {
        return;
    }
    angle = ratan2(p1->position.vx - p2->position.vx, p1->position.vz - p2->position.vz);
    dist2d = BattleVectorDistance2D(&p1->position, &p2->position);
    g_BattleFacingAngle = angle;
    g_BattleActorDistance2D = dist2d;
    dist = BattleVectorDistance(&p1->position, &p2->position);
    radius = dist * 2 / 3 + BATTLE_CAMERA_ORBIT_RADIUS_BASE;
    g_BattleCameraTarget.vx = (p1->position.vx + p2->position.vx) / 2;
    g_BattleCameraTarget.vy = (p1->position.vy + p2->position.vy) / 2 - BATTLE_CAMERA_TARGET_Y_OFFSET;
    g_BattleCameraTarget.vz = (p1->position.vz + p2->position.vz) / 2;

    // The two candidate points on the orbit, seen from the camera. Their y words are
    // never set here - retail reads the frame slot back unset - but the length test
    // below is 2D, so only x and z matter.
    posA.vx = g_BattleCameraTarget.vx + ((rcos(angle - BATTLE_ANGLE_QUARTER_TURN) * radius) >> 12);
    posA.vz = g_BattleCameraTarget.vz + ((rsin(angle - BATTLE_ANGLE_QUARTER_TURN) * radius) >> 12);
    posB.vx = g_BattleCameraTarget.vx + ((rcos(angle + BATTLE_ANGLE_QUARTER_TURN) * radius) >> 12);
    posB.vz = g_BattleCameraTarget.vz + ((rsin(angle + BATTLE_ANGLE_QUARTER_TURN) * radius) >> 12);
    posA.vx -= g_BattleCameraPos.vx;
    posA.vy -= g_BattleCameraPos.vy;
    posA.vz -= g_BattleCameraPos.vz;
    posB.vx -= g_BattleCameraPos.vx;
    posB.vy -= g_BattleCameraPos.vy;
    posB.vz -= g_BattleCameraPos.vz;
    lenA = BattleVectorLength2D(&posA);
    lenB = BattleVectorLength2D(&posB);
    if (lenB < lenA) {
        g_BattleCameraAngleStep = BATTLE_ANGLE_QUARTER_TURN;
        g_BattleCameraSpinDirection = 0;
    } else {
        g_BattleCameraAngleStep = -BATTLE_ANGLE_QUARTER_TURN;
        g_BattleCameraSpinDirection = 1;
    }

    // The camera's height over the orbit point follows the pair's separation, and is
    // kept above the ground by one tile.
    dist /= 4;
    if (dist > BATTLE_CAMERA_ORBIT_HEIGHT_MAX) {
        dist = BATTLE_CAMERA_ORBIT_HEIGHT_MAX;
    }
    height = dist + BATTLE_CAMERA_HEIGHT_BASE;
    posA.vy = g_BattleCameraTarget.vy - height;
    posA.vx = g_BattleCameraTarget.vx + ((rcos(angle + g_BattleCameraAngleStep) * radius) >> 12);
    posA.vz = g_BattleCameraTarget.vz + ((rsin(angle + g_BattleCameraAngleStep) * radius) >> 12);
    posB.vx = (posA.vx - g_BattleCameraPos.vx) / g_BattleCameraLerpFrames;
    posB.vz = (posA.vz - g_BattleCameraPos.vz) / g_BattleCameraLerpFrames;
    BattleMovePointInsideRadius(&g_BattleCameraPos, &posB, BATTLE_CAMERA_ORBIT_ARENA_RADIUS);
    g_BattleCameraPos.vx += posB.vx;
    g_BattleCameraPos.vz += posB.vz;
    // Reusing lenA (dead since the length test) rather than a local of its own: a
    // fresh pseudo here lands in v0, and retail keeps the value in the s0 that the
    // camera position's address dies in.
    lenA = BattleGetFloorHeightAtPosition(&g_BattleCameraPos, 0) - BATTLE_CAMERA_FLOOR_CLEARANCE;
    if (lenA < posA.vy) {
        posA.vy = lenA;
    }
    g_BattleCameraPos.vy += (posA.vy - g_BattleCameraPos.vy) / g_BattleCameraLerpFrames;
    g_BattleCameraLerpFrames = BATTLE_CAMERA_LERP_FRAMES_DEFAULT;
}

void BattleInitOptionDefaults(void) {
    BattleEffectInitContext();
    BattleEffectCreateWork();
    BattleApplyOptionWord();
    g_BattleOptionBytes.player1ComControlled = 1;
    g_BattleOptionBytes.motionSpeedLevel = 3;
    g_BattleMotionSpeedScale = BATTLE_MOTION_SPEED_SCALE_NORMAL;
    g_BattleOptionBytes.player2ComControlled = 0;
    g_BattleOptionBytes.frameRateLevel = 0;
    g_BattleOptionBytes.aiBehaviorLevel = BATTLE_AI_BEHAVIOR_BYSTANDER;
    g_BattleOptionBytes.motionSpeedScale = BATTLE_MOTION_SPEED_SCALE_NORMAL;
}

void BattleNoop(void) {
}

void BattleResetState(void) {
    g_BattleRoundNumber = 0;
    g_BattleActor1.downCount = 0;
    g_BattleActor0.downCount = 0;
    g_BattleBothCombatantsDownCount = 0;
    g_BattleElapsedFrames = 0;
    g_BattleTextPadIndex = 0;
}

// char return (value unused): retail's `beqz` delay slot holds a nop, and a void
// return lets gcc reorg steal the first insn of the if-body into it.
char BattleResetForNextRound(void) {
    g_BattleActor1.sideBaseAngle = BATTLE_ANGLE_QUARTER_TURN;
    g_BattleActor0.sideBaseAngle = -BATTLE_ANGLE_QUARTER_TURN;
    BattleActorResetForRound(&g_BattleActor1);
    BattleActorResetForRound(&g_BattleActor0);
    BattleEffectClearEntrySlots(g_BattleEffect);
    BattleClearSpriteTables();
    BattleEffectClearSlots();
    BattleRandomizeCameraPosition();
    g_BattleCameraSpinDirection = 1;
    g_BattleCameraAngleStep = -1;
    BattleEffectSetSpawnTimer(0);
    g_BattleRoundOver = 0;
    g_BattleRoundOverFrames = 0;
    g_BattleResultSide = BATTLE_RESULT_PLAYER1_WIN;
    g_BattlePromptTimer = BATTLE_PROMPT_TIMER_DEFAULT;
    g_BattleTransitionFrames = 0;
    g_BattleEffectEntryCount = 0;
    BattleClearTextSpriteEntries();
    g_BattleResultCode = 0;
    BattleInitSoundSlots();
    BattleResetEvent();
    g_BattleInputEnabled = 0;
    D_800928F0 = 0;
    g_BattlePartModeTable[BATTLE_PART_INDEX_EVENT].mode = BATTLE_PART_MODE_ONCE;
    g_BattlePartModeTable[BATTLE_PART_INDEX_EVENT].next = 0;
    g_BattleFrameSkipCountdown = 0;
    g_BattleRoundNumber++;
    SystemStringReset(&g_BattleMessageWindow);
    g_BattleOptionBytes.frameRateLevel = 0;
    if (g_BattleTransitionFlag != 0) {
        switch ((g_BattleRoundNumber - 1) % BATTLE_STAGE_LIGHT_ROUND_CYCLE) {
        case 3:
            g_BattleStageLightIndex = 1;
            break;
        case 4:
            g_BattleStageLightIndex = 2;
            break;
        default:
            g_BattleStageLightIndex = 0;
            break;
        }
    }
}

void BattleActorRecordReplayFlags(BattlingActor* p) {
    p->pState->guarding = ((ActorFlagBits*)&p->flags)->guarding;
    p->pState->dashing = ((ActorFlagBits*)&p->flags)->dashing;
    p->pState->spawningVertexEffects = ((ActorFlagBits*)&p->flags)->spawningVertexEffects;
}

void BattleActorLoadReplayFlags(BattlingActor* p) {
    ((ActorFlagBits*)&p->flags)->guarding = p->pState->guarding;
    ((ActorFlagBits*)&p->flags)->dashing = p->pState->dashing;
    ((ActorFlagBits*)&p->flags)->spawningVertexEffects = p->pState->spawningVertexEffects;
}

void BattleResetRoundOverFrames(void) {
    g_BattleRoundOverFrames = 0;
}

// The battle's frame update for the combatant pair: frame skipping, the state-slot pair, the
// gauge/animation refresh, the input pass and the ground, edge and effect updates.
void BattleUpdateFight(BattlingActor* p1, BattlingActor* p2) {
    if (g_BattleFrameSkipCountdown != 0) {
        g_BattleFrameSkipCountdown--;
        return;
    }

    g_BattleFrameSkipCountdown = g_BattleOptionBytes.frameRateLevel;
    p1->pState = &p1->stateSlots[g_BattleStateSlotIndex];
    p2->pState = &p2->stateSlots[g_BattleStateSlotIndex];
    p1->pNextState = p1->pState;
    g_BattleStateSlotIndex++;
    p2->pNextState = p2->pState;
    ((ActorFlagBits*)&p1->flags)->comControlled = g_BattleOptionBytes.player1ComControlled;
    ((ActorFlagBits*)&p2->flags)->comControlled = g_BattleOptionBytes.player2ComControlled;

    BattleActorUpdateEffectSlots(p1);
    BattleActorUpdateEffectSlots(p2);
    BattleActorBeginFrame(p1);
    BattleActorBeginFrame(p2);

    g_BattleEffectEntryCount = 0;
    BattleActorResolveHits(p1);
    BattleActorResolveHits(p2);

    FontSetPositionsByOffsetClamped(0xA, 0x60);
    BattleSetSpriteTimer(0);

    if (g_BattleInputEnabled != 0) {
        if (ControllerIsStateStackFull() != 0) {
            ControllerResetState();
        } else {
            while (ControllerPopState() != 0) {
                if ((((g_C1ButtonStateNewlyPressed | g_C2ButtonStateNewlyPressed) & CTRL_BTN_START) &&
                     g_BattlePromptTimer < 0x14) ||
                    ControllerGetType(0) == 0 ||
                    (ControllerGetType(1) == 0 && g_BattleMode == BATTLE_MODE_VS_PLAYER)) {
                    if ((g_C1ButtonStateNewlyPressed & CTRL_BTN_START) || ControllerGetType(0) == 0) {
                        g_BattleTextPadIndex = 0;
                    } else if (p2->flags & BATTLE_ACTOR_FLAG_COM) {
                        // Leaves the pad index alone and skips the facing update below.
                        goto skipFacing;
                    } else {
                        g_BattleTextPadIndex = 1;
                    }
                    if (g_BattleIsEventBattle == 0) {
                        if (g_BattleMode == BATTLE_MODE_PRACTICE) {
                            BattleStartTextScreen(BATTLE_TEXT_SCREEN_PRACTICE_PAUSE);
                        } else {
                            BattleStartTextScreen(BATTLE_TEXT_SCREEN_PAUSE);
                        }
                    }
skipFacing:
                    ;
                }
                BattleUpdateActorMoveInput(p1);
                BattleUpdateActorMoveInput(p2);
            }
        }
    } else {
        ControllerMergeStates();
    }

    if (g_BattleInputEnabled != 0) {
        if (g_BattleElapsedFrames != BATTLE_ELAPSED_FRAMES_MAX) {
            g_BattleElapsedFrames++;
        }
        if (g_BattleMode == BATTLE_MODE_PRACTICE) {
            BattleRunActorStateHandler(p2);
        } else {
            BattleDispatchWorkState(p1);
            BattleDispatchWorkState(p2);
        }
    }

    if (g_BattleRoundOver != 0) {
        p1->distance = 0;
        p2->distance = 0;
        BattleResetMessageQueue(p1);
        BattleResetMessageQueue(p2);
    }

    BattleUpdateRoundOverState(p1, p2);
    BattleUpdateActorStatus(p1);
    BattleUpdateActorStatus(p2);
    FontSetPositionsByOffsetClamped(0x4A, 0);
    BattleUpdateActorState(p1);
    FontSetPositionsByOffsetClamped(0x6A, 0);
    BattleUpdateActorState(p2);
    FontSetPositionsByOffsetClamped(0xA, 0x80);
    BattleActorUpdateVelocity(p1);
    BattleActorUpdateVelocity(p2);
    BattleActorUpdateGroundMovement(p2);
    BattleActorUpdateGroundMovement(p1);
    BattlePushActorsApart(p1, p2);
    BattleActorSetPartTransform(p2);
    BattleActorSetPartTransform(p1);
    BattleUpdateEvent();
    BattleActorUpdateAnimation(p1);
    BattleActorUpdateAnimation(p2);
    BattleActorRecordReplayFlags(p1);
    BattleActorRecordReplayFlags(p2);
    BattleActorUpdateVertexPositionsAndEffects(p1);
    BattleActorUpdateVertexPositionsAndEffects(p2);
    BattleActorRunModelScript(p1, p1->animFrame, p1->animFrameStep);
    BattleActorRunModelScript(p2, p2->animFrame, p2->animFrameStep);
    BattleEffectUpdateSlots();
    if (g_BattleRubberBandEnabled != 0) {
        BattleEffectQueueLineByType((s32)&p1->midPosition, (s32)&p2->midPosition, BATTLE_SCRIPT_EFFECT_BOLT_RED_WHITE);
    }
}

void BattleStartReplay(s32 frameCount) {
    if (frameCount < BATTLE_TRANSITION_COUNTDOWN_MAX) {
        g_BattleTransitionCountdown = frameCount - 2;
        g_BattleStateSlotIndex -= frameCount;
    } else {
        g_BattleTransitionCountdown = BATTLE_TRANSITION_COUNTDOWN_MAX;
    }
    g_BattleSavedPositions[0] = g_BattleActor1.position;
    g_BattleSavedPositions[1] = g_BattleActor0.position;
    g_BattleSavedPositions[2] = g_BattleActor1.edgeMidPos;
    g_BattleSavedPositions[3] = g_BattleActor0.edgeMidPos;
    g_BattleSavedPositions[3].vy = 0x100;
    g_BattleSavedPositions[2].vy = 0x100;
    g_BattleSavedPositions[1].vy = 0x100;
    g_BattleSavedPositions[0].vy = 0x100;
}

// One frame of the battle's own update, run on both combatants: it points their
// state-slot pair at this frame's records, hands the input to BattleRotateCamera,
// refreshes the gauges and animation and the two cached vectors the edge code
// compares, and counts the transition down.
void BattleUpdateReplay(BattlingActor* p1, BattlingActor* p2) {
    BattleReplayFrame* pSlot1;
    BattleReplayFrame* pSlot2;
    u8 slot;
    u8 nextSlot;
    s32 buttons;
    u32 cell;

    slot = g_BattleStateSlotIndex;
    nextSlot = slot + 1;
    pSlot1 = &p1->stateSlots[slot];
    pSlot2 = &p2->stateSlots[slot];
    g_BattleStateSlotIndex = nextSlot;
    p1->pState = pSlot1;
    p2->pState = pSlot2;
    p1->pNextState = &p1->stateSlots[nextSlot];
    p2->pNextState = &p2->stateSlots[nextSlot];

    if (g_BattleTransitionCountdown == BATTLE_TRANSITION_COUNTDOWN_MAX) {
        p1->pNextState->modelChange = 1;
        p2->pNextState->modelChange = 1;
        p1->pNextState->frameLimit = 1;
        p2->pNextState->frameLimit = 1;
        p1->pNextState->frameDelta = 1;
        p2->pNextState->frameDelta = 1;
    }

    if (g_BattleFrameCounter & 8) {
        BattleSetTextCursor(0x10, 0x10);
        BattleDrawTextLeft("REPLAY");
    }

    BattleActorUpdateEffectSlots(p1);
    BattleActorUpdateEffectSlots(p2);
    BattleActorBeginFrame(p1);
    BattleActorBeginFrame(p2);

    p1->prevEdgeMidPos = p1->edgeMidPos;
    p2->prevEdgeMidPos = p2->edgeMidPos;
    p1->prevPosition = p1->position;
    p2->prevPosition = p2->position;

    g_BattleEffectEntryCount = 0;
    if (g_BattleCameraLerpFrames >= 2) {
        g_BattleCameraLerpFrames = 1;
    }

    ControllerMergeStates();
    if (g_BattleTextPadIndex == 1) {
        if (g_C2ButtonStateNewlyPressed & CTRL_BTN_CIRCLE) {
            BattleSetScreenMode(BATTLE_SCREEN_MODE_RESTORE_POSITIONS);
        }
        buttons = g_C2ButtonState;
    } else {
        if (g_C1ButtonStateNewlyPressed & CTRL_BTN_CIRCLE) {
            BattleSetScreenMode(BATTLE_SCREEN_MODE_RESTORE_POSITIONS);
        }
        buttons = g_C1ButtonState;
    }
    BattleRotateCamera(buttons);

    BattleActorApplyAnimationCommand(p1);
    BattleActorApplyAnimationCommand(p2);
    BattleActorSetPartTransform(p1);
    BattleActorSetPartTransform(p2);

    cell = BattleGetGridCellAtPosition(p1);
    p1->flags = (p1->flags & ~BATTLE_ACTOR_FLAGS_GRID_CELL_MASK) | ((cell & 0x3000000) << 5);
    cell = BattleGetGridCellAtPosition(p2);
    p2->flags = (p2->flags & ~BATTLE_ACTOR_FLAGS_GRID_CELL_MASK) | ((cell & 0x3000000) << 5);

    BattleActorLoadReplayFlags(p1);
    BattleActorLoadReplayFlags(p2);
    BattleActorUpdateVertexPositionsAndEffects(p1);
    BattleActorUpdateVertexPositionsAndEffects(p2);
    BattleActorResolveHits(p1);
    BattleActorResolveHits(p2);
    BattleEffectUpdateSlots();

    if (g_BattleRubberBandEnabled != 0) {
        BattleEffectQueueLineByType((s32)&p1->midPosition, (s32)&p2->midPosition, BATTLE_SCRIPT_EFFECT_BOLT_RED_WHITE);
    }
    if (g_BattleTransitionCountdown == BATTLE_TRANSITION_COUNTDOWN_MAX) {
        BattleRandomizeCameraSpin();
    }
    if (g_BattleTransitionCountdown == 0) {
        BattleSetScreenMode(BATTLE_SCREEN_MODE_RESTORE_POSITIONS);
    }
    g_BattleTransitionCountdown--;
}

void BattleActorSetVictoryAnim(BattlingActor* p) {
    g_BattleMotionSpeedScale = BATTLE_MOTION_SPEED_SCALE_NORMAL;
    if (g_BattleTransitionCountdown < BATTLE_TRANSITION_MODEL_SWITCH_COUNTDOWN) {
        p->animSpeed = BATTLE_ANIM_SPEED_NORMAL;
        p->animSpeedBonus = 0;
        p->modelIndex = BATTLE_PART_INDEX_VICTORY;
        p->flags |= BATTLE_ACTOR_FLAG_RELEASE_ANIM;
    } else {
        p->animSpeed = BATTLE_ANIM_SPEED_NORMAL;
        p->animSpeedBonus = 0;
        p->modelIndex = BATTLE_PART_INDEX_STAND;
        p->flags |= BATTLE_ACTOR_FLAG_RELEASE_ANIM;
    }
}

void BattleActorSetDefeatAnim(BattlingActor* p) {
    g_BattleMotionSpeedScale = BATTLE_MOTION_SPEED_SCALE_NORMAL;
    p->animSpeed = BATTLE_ANIM_SPEED_NORMAL;
    p->animSpeedBonus = 0;
    p->modelIndex = BATTLE_PART_INDEX_LYING;
    p->flags |= BATTLE_ACTOR_FLAG_SNAP_NEXT_ANIM | BATTLE_ACTOR_FLAG_RELEASE_ANIM;
}

// Loads the script's camera offsets and puts the camera at a random angle round the actor.
void BattleInitCameraAroundActor(BattlingActor* p) {
    BattleActorScript* pScript = p->pScript;
    s32 angle;
    s32 y;

    g_BattleCameraRigAngleOffset = pScript->cameraAngleOffset;
    g_BattleCameraRigTargetYOffset = pScript->cameraTargetYOffset;
    g_BattleCameraRigYOffset = pScript->cameraYOffset;
    g_BattleCameraRigRadius = pScript->cameraRadius;
    SetGeomScreen(BATTLE_PROJECTION_DISTANCE_CLOSEUP);
    angle = rand();
    y = p->position.vy;
    g_BattleCameraTarget.vy = y;
    g_BattleCameraTarget.vx = p->position.vx;
    g_BattleCameraTarget.vz = p->position.vz;
    y -= 0x400;
    g_BattleCameraPos.vy = y - g_BattleCameraRigYOffset;
    g_BattleCameraPos.vx = g_BattleCameraTarget.vx + (((rcos(angle) << 2) * g_BattleCameraRigRadius) >> 12);
    g_BattleCameraPos.vz = g_BattleCameraTarget.vz + (((rsin(angle) << 2) * g_BattleCameraRigRadius) >> 12);
}

void BattleResetResultScene(void) {
    BattleActorScript* pWinnerScript;
    s32 variantValue;

    BattleClearSpriteTables();
    BattleEffectClearEntrySlots(g_BattleEffect);
    BattleEffectClearSlots();
    BattleClearTextSpriteEntries();
    BattleInitSoundSlots();
    pWinnerScript = (g_BattleResultSide != 0) ? g_BattleActor0.pScript : g_BattleActor1.pScript;
    if (pWinnerScript->flags != 0) {
        g_BattlePartModeTable[BATTLE_PART_INDEX_VICTORY].mode = BATTLE_PART_MODE_LOOP;
        variantValue = BATTLE_PART_INDEX_VICTORY;
    } else {
        g_BattlePartModeTable[BATTLE_PART_INDEX_VICTORY].mode = BATTLE_PART_MODE_HOLD;
        variantValue = -1;
    }
    g_BattlePartModeTable[BATTLE_PART_INDEX_VICTORY].next = variantValue;
    g_BattleActor1.position.vy = 0x100;
    g_BattleActor0.position.vy = 0x100;
    g_BattleActor1.prevPosition.vy = 0x100;
    g_BattleActor0.prevPosition.vy = 0x100;
}

// Places the battle camera on the actor's midpoint, at the orbit the tuner's
// offsets give, then closes the last stretch two units a frame until the camera
// is within 0x200 of the actor.  While the debug display flag is up the d-pad and
// the shoulder buttons move the orbit offsets and print all four of them.
void BattleUpdateCameraPosition(BattlingActor* p) {
    VECTOR pos;
    u16 buttons;

    if (g_BattleCameraDebugEnabled != 0) {
        buttons = g_C1ButtonState;
        if (buttons & CTRL_BTN_UP) {
            g_BattleCameraRigTargetYOffset += 4;
        }
        if (buttons & CTRL_BTN_DOWN) {
            g_BattleCameraRigTargetYOffset -= 4;
        }
        if (buttons & CTRL_BTN_TRIANGLE) {
            g_BattleCameraRigYOffset += 4;
        }
        if (buttons & CTRL_BTN_CROSS) {
            g_BattleCameraRigYOffset -= 4;
        }
        if (buttons & CTRL_BTN_RIGHT) {
            g_BattleCameraRigAngleOffset -= 0x20;
        }
        if (buttons & CTRL_BTN_LEFT) {
            g_BattleCameraRigAngleOffset += 0x20;
        }
        if (buttons & CTRL_BTN_R1) {
            g_BattleCameraRigRadius -= 0x10;
        }
        if (buttons & CTRL_BTN_R2) {
            g_BattleCameraRigRadius += 0x10;
        }
        FontPrintfThunk("ANG %x\n", g_BattleCameraRigAngleOffset & 0xFFF);
        FontPrintfThunk("REF %x\n", g_BattleCameraRigTargetYOffset);
        FontPrintfThunk("CAM %x\n", g_BattleCameraRigYOffset);
        FontPrintfThunk("LEN %x\n", g_BattleCameraRigRadius);
    }

    pos = p->midPosition;
    pos.vy = p->position.vy - g_BattleCameraRigTargetYOffset;
    BattleStepCameraTargetTowardVector(&pos, 8);
    pos.vy = p->position.vy - g_BattleCameraRigYOffset;
    pos.vx = p->position.vx + ((rcos(p->angle + g_BattleCameraRigAngleOffset) * g_BattleCameraRigRadius) >> 12);
    pos.vz = p->position.vz + ((rsin(p->angle + g_BattleCameraRigAngleOffset) * g_BattleCameraRigRadius) >> 12);
    BattleMoveCameraPosTowardVector(&pos, 0x10);

    while (BattleVectorDistance(&g_BattleCameraPos, &p->position) < BATTLE_CAMERA_MIN_DISTANCE) {
        g_BattleCameraPos.vy -= 2;
        g_BattleCameraPos.vx -= 2;
    }
}

// Puts both actors back where BattleStartReplay saved them, copies the positions to the previous
// ones, and points the camera at the side the result belongs to.
void BattleRestoreSavedPositions(void) {
    g_BattleTransitionCountdown = BATTLE_RESULT_SCREEN_FRAMES;
    g_BattleMotionSpeedScale = BATTLE_MOTION_SPEED_SCALE_NORMAL;
    SetGeomScreen(BATTLE_PROJECTION_DISTANCE_CLOSEUP);
    g_BattleActor1.position = g_BattleSavedPositions[0];
    g_BattleActor0.position = g_BattleSavedPositions[1];
    g_BattleActor1.edgeMidPos = g_BattleSavedPositions[2];
    g_BattleActor0.edgeMidPos = g_BattleSavedPositions[3];
    g_BattleActor1.prevEdgeMidPos = g_BattleActor1.edgeMidPos;
    g_BattleActor0.prevEdgeMidPos = g_BattleActor0.edgeMidPos;
    g_BattleActor1.prevPosition = g_BattleActor1.position;
    g_BattleActor0.prevPosition = g_BattleActor0.position;
    if (g_BattleResultSide == BATTLE_RESULT_PLAYER1_WIN) {
        BattleInitCameraAroundActor(&g_BattleActor1);
    } else {
        BattleInitCameraAroundActor(&g_BattleActor0);
    }
}

// The battle's closing pass for the combatant pair.  It walks the transition
// countdown's two ends (resetting the scratch state at its start, reopening it at
// its end), sets the pad state up for the START prompt, picks the camera rig of the
// side the result belongs to together with the line the debug read-out shows, then
// runs the ground, model and animation updates for both actors.
void BattleUpdateResultScreen(BattlingActor* p1, BattlingActor* p2) {
    char buf[0x40];
    u16 buttons;
    s32 floorY;

    if (g_BattleTransitionCountdown == BATTLE_TRANSITION_PASS_START) {
        BattleResetResultScene();
    }
    p1->flags &= ~BATTLE_ACTOR_FLAG_COM;
    p2->flags &= ~BATTLE_ACTOR_FLAG_COM;
    BattleActorBeginFrame(p1);
    BattleActorBeginFrame(p2);
    g_BattleEffectEntryCount = 0;
    ControllerMergeStates();
    if (g_BattleTextPadIndex == 1) {
        buttons = g_C2ButtonStateNewlyPressed;
    } else {
        buttons = g_C1ButtonStateNewlyPressed;
    }
    if (buttons & CTRL_BTN_CIRCLE) {
        BattleSetScreenMode(BATTLE_SCREEN_MODE_ROUND_END);
    }

    g_BattleTransitionCountdown--;
    if (g_BattleTransitionCountdown == -1) {
        if (g_BattleCameraDebugEnabled == 0 || g_BattleMode == BATTLE_MODE_COM_VS_COM) {
            BattleSetScreenMode(BATTLE_SCREEN_MODE_ROUND_END);
        } else {
            p1->flags |= BATTLE_ACTOR_FLAG_SNAP_NEXT_ANIM;
            g_BattleTransitionCountdown = BATTLE_TRANSITION_PASS_START;
            p2->flags |= BATTLE_ACTOR_FLAG_SNAP_NEXT_ANIM;
        }
    }
    BattleSetTextCursor(0xA0, 0xA0);

    switch (g_BattleResultSide) {
    case BATTLE_RESULT_PLAYER1_WIN:
        BattleUpdateCameraPosition(p1);
        switch (g_BattleMode) {
        case BATTLE_MODE_VS_COM:
            BattleDrawTextCentered("YOU WERE VICTORIOUS");
            break;
        case BATTLE_MODE_VS_PLAYER:
            BattleDrawTextCentered("1PLAYER VICTORY");
            break;
        case BATTLE_MODE_COM_VS_COM:
            BattleDrawTextCentered("COM1 VICTORY");
            break;
        }
        break;
    case BATTLE_RESULT_PLAYER2_WIN:
        BattleUpdateCameraPosition(p2);
        switch (g_BattleMode) {
        case BATTLE_MODE_VS_COM:
            BattleDrawTextCentered("YOU WERE DEFEATED");
            sprintf(buf, "     BY %s", g_BattleFighterRecords[p2->typeId].pName);
            BattleDrawTextCentered(buf);
            break;
        case BATTLE_MODE_VS_PLAYER:
            BattleDrawTextCentered("2PLAYER VICTORY");
            break;
        case BATTLE_MODE_COM_VS_COM:
            BattleDrawTextCentered(g_StrBattleResultCom2Victory);
            break;
        }
        break;
    case BATTLE_RESULT_DRAW:
        BattleDrawTextCentered("DRAW GAME");
        break;
    }

    floorY = BattleGetFloorHeightAtPosition(&g_BattleCameraPos, 0) - g_BattleCameraRigYOffset;
    if (floorY < g_BattleCameraPos.vy) {
        g_BattleCameraPos.vy = floorY;
    }

    p1->distance = 0;
    p2->distance = 0;
    BattleResetMessageQueue(p1);
    BattleResetMessageQueue(p2);
    BattleActorBeginFrame(p1);
    BattleActorBeginFrame(p2);
    g_BattleEffectEntryCount = 0;
    BattleActorUpdateVelocity(p1);
    BattleActorUpdateVelocity(p2);
    BattleActorUpdateGroundMovement(p2);
    BattleActorUpdateGroundMovement(p1);
    BattlePushActorsApart(p1, p2);
    BattleActorSetPartTransform(p2);
    BattleActorSetPartTransform(p1);
    if (p1->flags & BATTLE_ACTOR_FLAG_KNOCKED_OUT) {
        BattleActorSetVictoryAnim(p2);
        BattleActorSetDefeatAnim(p1);
    } else {
        BattleActorSetVictoryAnim(p1);
        BattleActorSetDefeatAnim(p2);
    }
    BattleActorUpdateAnimation(p1);
    BattleActorUpdateAnimation(p2);
    BattleActorUpdateVertexPositionsAndEffects(p1);
    BattleActorUpdateVertexPositionsAndEffects(p2);
    BattleActorRunModelScript(p1, p1->animFrame, p1->animFrameStep);
    BattleActorRunModelScript(p2, p2->animFrame, p2->animFrameStep);
    BattleEffectUpdateSlots();
}

void BattleActorInitModelState(BattlingActor* p, u8 modelIndex) {
    p->pState = p->stateSlots;
    p->animSpeed = BATTLE_ANIM_SPEED_NORMAL;
    p->modelIndex = modelIndex;
    p->animSpeedBonus = 0;
    g_BattleMotionSpeedScale = BATTLE_MOTION_SPEED_SCALE_NORMAL;
    BattleActorUpdateAnimation(p);
    BattleActorRunModelScript(p, p->animFrame, p->animFrameStep);
}
