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

/* Entries of the effect context BattleEffectInitContext allocates. */
#define BATTLE_EFFECT_ENTRY_COUNT 96
/* Points above the gauge base that make one level. */
#define BATTLE_GAUGE_POINTS_PER_LEVEL 20
/* Denominator of a 0..255 gauge fraction. */
#define BATTLE_GAUGE_FRACTION_SCALE 255
/* Bit 0 of BattlePartDraw.flags: the part is drawn. */
#define BATTLE_PART_DRAW_VISIBLE 0x1
/* BattlePart.type of a part placed by its own matrix. */
#define BATTLE_PART_TYPE_MATRIX 1
/* BattleEffectSlot.drawKind: how an effect slot is moved and drawn. */
#define BATTLE_EFFECT_DRAW_HALF_STEPS 0
#define BATTLE_EFFECT_DRAW_SPRITE 1
#define BATTLE_EFFECT_DRAW_TRAIL 2
#define BATTLE_EFFECT_DRAW_LINE_SLOT 3
#define BATTLE_EFFECT_DRAW_FLICKER_TRAIL 4
#define BATTLE_EFFECT_DRAW_FLICKER_LINE 5
/* BattleEffectSlot.mode: what changes over the slot's life. */
#define BATTLE_EFFECT_MODE_FIXED 0
#define BATTLE_EFFECT_MODE_GROW 1
#define BATTLE_EFFECT_MODE_HOMING 2
#define BATTLE_EFFECT_MODE_STRAIGHT 3
#define BATTLE_SCRIPT_STEP_END 0xFF
/* First byte of the script entry a step addresses. */
#define BATTLE_SCRIPT_ATTACK 0
#define BATTLE_SCRIPT_SOUNDS 1
#define BATTLE_SCRIPT_EFFECT 2
#define BATTLE_SCRIPT_CENTER 3
#define BATTLE_SCRIPT_SHOW_PART 4
#define BATTLE_SCRIPT_HIDE_PART 5
/* Effect entries spawned once per call. */
#define BATTLE_SCRIPT_EFFECT_MAX 20
// Denominator of a 0..100 percent (BATTLE_GAUGE_FRACTION_SCALE is the 0..255 one).
#define BATTLE_PERCENT_SCALE 100
// What prevPartIndex holds when the next model has to restart the part animation.
#define BATTLE_PART_INDEX_NONE 0xFF
// Half a turn of the 12-bit angle rcos/rsin/ratan2 work in.
#define BATTLE_ANGLE_HALF_TURN 0x800
// A quarter turn of it: BattleUpdateActorMoveInput reads the raw stick axes in the other
// argument order, so it turns that angle a quarter to compare it with direction.
#define BATTLE_ANGLE_QUARTER_TURN 0x400
// The most a facing turns in one frame: the step every BattleStepAngleToward call passes.
#define BATTLE_ANGLE_STEP_PER_FRAME 0x100
// An unsigned stick axis reads this at rest; BattleUpdateActorMoveInput subtracts it to get
// a signed deflection.
#define BATTLE_STICK_AXIS_CENTER 0x80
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

typedef struct Actor Actor;
typedef struct ActorScript ActorScript;
typedef struct ActorPart ActorPart;

// The ring buffer of pending battle messages (32 entries): writeIdx advances on
// a push, readIdx on a pop, and count holds the number queued.
typedef struct {
    /* 0x00 */ u8 buf[0x20];
    /* 0x20 */ u8 writeIdx;
    /* 0x21 */ u8 readIdx;
    /* 0x22 */ u8 count;
} BattleMessageQueue; // Size: 0x23

// The action data p->pActionData points at: a 16-bit scale word at +0 and, from
// +9, one byte per action index (the slot gauge display turns the current
// action's byte into a percentage of the scale).
typedef struct {
    /* 0x00 */ s16 scale;
    /* 0x02 */ u8 pad2[0x7];
    /* 0x09 */ u8 points[0xF];
    // Stored verbatim into the slot gauge's percent byte (BattleActorProcessScriptAttack),
    // and message 3 only swaps in its model while this is non-zero.
    /* 0x18 */ u8 percent;
} BattleActionData; // Size: 0x19 (a lower bound)

/* One of the 0x44-byte effect slots the actor owns at +0x64C. */
typedef struct {
    /* 0x00 */ VECTOR pos;
    /* 0x10 */ VECTOR prevPos;
    /* 0x20 */ SVECTOR velocity;
    /* 0x28 */ SVECTOR direction;
    /* 0x30 */ u8 active;
    /* 0x31 */ u8 scale;
    /* 0x32 */ u8 drawKind;
    /* 0x33 */ u8 mode;
    /* 0x34 */ s32 distance; // to the target's mid position
    /* 0x38 */ s32 key;
    /* 0x3C */ s16 percent;
    /* 0x3E */ s16 dirWeight;
    /* 0x40 */ s16 life;
    /* 0x42 */ u8 pad42[0x2];
} BattleEffectSlot; // Size: 0x44

/* 0x44 is read and written as one word and its upper bytes one at a time. */
typedef union {
    /* 0x0 */ u32 flags;
    struct {
        /* 0x0 */ u8 flags;
        /* 0x1 */ u8 state;
        /* 0x2 */ u8 actionId;
        /* 0x3 */ u8 gaugePercent;
    } byte;
} BattleSlotFlags; // Size: 0x4

// One of the actor's sixteen 0x54-byte slot records: the
// four quad positions a slot animates through and the state machine that walks
// it.
typedef struct {
    /* 0x00 */ VECTOR pos;
    /* 0x10 */ VECTOR prevPos;
    /* 0x20 */ VECTOR endPos;
    /* 0x30 */ VECTOR prevEndPos;
    /* 0x40 */ u8 soundId[0x3];
    /* 0x43 */ u8 partIndex;
    /* 0x44 */ BattleSlotFlags slotFlags;
    /* 0x48 */ u8 updatedFrame;
    /* 0x4C */ s32 key;
    /* 0x50 */ u8* pActionEntry;
} BattleActorSlot; // Size: 0x54

// One 0xC-byte record of the actor's stateSlots: p->pState and p->pNextState point at the
// two records g_BattleStateSlotIndex selects, and a replay plays them back.
typedef struct {
    /* 0x0 */ s16 x;
    /* 0x2 */ s16 y;
    /* 0x4 */ s16 z;
    /* 0x6 */ u16 flags;
    /* 0x8 */ u8 index;
    /* 0x9 */ u8 frameDelta;
    /* 0xA */ u8 frameLimit;
    /* 0xB */ u8 padB;
} BattleActorState; // Size: 0xC

typedef struct {
    /* 0x0 */ u8 pad0[0x8];
    /* 0x8 */ SVECTOR *pVerts;
} BattleMesh;

/* Draw state of one model part; bit 0 of flags is its visibility. */
typedef struct {
    /* 0x00 */ u32 flags;
    /* 0x04 */ u8 pad04[0x10];
    /* 0x14 */ BattleMesh *pMesh;
} BattlePartDraw;

/* One model part. A part of type 1 is placed by its own matrix, any other by
   the translation that matrix carries. */
typedef struct {
    /* 0x00 */ s32 type;
    /* 0x04 */ BattlePartDraw *pDraw;
    /* 0x08 */ u8 pad08[0x44];
    /* 0x4C */ MATRIX matrix;
} BattlePart; // Size: 0x6C

/* Per-part animation record in the model's part table. */
typedef struct {
    /* 0x00 */ u8 pad00[0x12];
    /* 0x12 */ s16 frame;
} BattlePartAnim; // Size: 0x14

/* The model object: its part tables and the rotation the round reset sets from the
   script's facing. */
typedef struct {
    /* 0x00 */ s16 count;
    /* 0x02 */ u8 pad02[0x2];
    /* 0x04 */ BattlePart **pParts;
    /* 0x08 */ BattlePartAnim *pAnims;
    /* 0x0C */ u8 pad0C[0x4];
    /* 0x10 */ SVECTOR rotation;
} BattleModel;

/* Per-part entry of the sequence table at g_BattlePartModeTable: a mode and the part
   that follows this one, -1 ending the sequence. */
typedef struct {
    /* 0x0 */ u8 mode;
    /* 0x1 */ s8 next;
} BattlePartMode; // Size: 0x2

/* Per-part timing table an actor points at from +0x7C. */
typedef struct {
    /* 0x0 */ u8 frameLimit;
    /* 0x1 */ u8 animSpeed;
} BattlePartTiming; // Size: 0x2

// Layout recovered from the offsets this unit touches; only those are known.
struct ActorScript {
    /* 0x0 */ u8 basePartIndex;
    /* 0x1 */ u8 partIndex0;
    /* 0x2 */ u8 partIndex1;
    /* 0x3 */ u8 radius;
    /* 0x4 */ s16 vertexIndex0;
    /* 0x6 */ s16 vertexIndex1;
    /* 0x8 */ s16 baseVertexIndex;
    /* 0xA */ u8 padA[0x2];
    // The actor's own speed scale in 8.8, the source of the two scales at 0x15F2/0x15F4.
    /* 0xC */ u16 speedScale;
    /* 0xE */ u8 padE[0x1];
    // The script's step scale, copied to the actor's 0x15F0 by BattleActorResetForRound.
    /* 0xF */ u8 stepScale;
    /* 0x10 */ u8 pad10[0x3];
    // The radius of the hit tests in BattleActorResolveHits.
    /* 0x13 */ u8 hitRadius;
    /* 0x14 */ u8 pad14[0xC];
    /* 0x20 */ u16 facing;
    /* 0x22 */ u8 pad22[0x2];
    // The actor's camera rig: BattleInitCameraAroundActor copies these into g_BattleCameraRigAngleOffset..92674,
    // which BattleUpdateCameraPosition feeds to rcos/rsin to orbit the camera around the actor.
    /* 0x24 */ s16 cameraAngleOffset;
    /* 0x26 */ s16 cameraYOffset;
    // The camera's look-at height: BattleUpdateCameraPosition subtracts it from the actor's y.
    /* 0x28 */ s16 cameraTargetYOffset;
    /* 0x2A */ s16 cameraRadius;
}; // Size: unknown

// Layout recovered from the offsets this unit touches; only those are known.
struct ActorPart {
    /* 0x00 */ u8 pad00[0x4];
    /* 0x04 */ BattleModel* pModel;
    /* 0x08 */ u8 pad08[0x2C];
    /* 0x34 */ s32 x;
    /* 0x38 */ s32 y;
    /* 0x3C */ s32 z;
    /* 0x40 */ u8 pad40[0x6];
    // The actor's angle, copied in every frame by BattleActorSetPartTransform.
    /* 0x46 */ s16 angle;
}; // Size: unknown

// The 0x10-byte block the reset zeroes at p + 0x15D8.
typedef struct {
    /* 0x0 */ s16 unk0;
    /* 0x2 */ s16 unk2;
    /* 0x4 */ s16 unk4;
    /* 0x6 */ s16 unk6;
    /* 0x8 */ s16 unk8;
    /* 0xA */ s16 unkA;
    /* 0xC */ s16 unkC;
} UnkStruct1; // Size: 0xE

// A battle participant as this unit drives it. Only the fields this unit
// touches are named; 0x166A is a lower bound on the real size (other battle
// units reach further).
struct Actor {
    /* 0x0000 */ VECTOR position;
    // The three VECTOR triples below carry the Psy-Q VECTOR's unused fourth word at
    // 0x1C/0x2C/0x3C: nothing in any binary accesses those, so they are pad.
    /* 0x0010 */ s32 vx;
    /* 0x0014 */ s32 vy;
    /* 0x0018 */ s32 vz;
    /* 0x001C */ u8 pad1C[0x4];
    /* 0x0020 */ s32 pushVx;
    /* 0x0024 */ s32 pushVy;
    /* 0x0028 */ s32 pushVz;
    /* 0x002C */ u8 pad2C[0x4];
    /* 0x0030 */ s32 steerVx;
    /* 0x0034 */ s32 steerVy;
    /* 0x0038 */ s32 steerVz;
    /* 0x003C */ u8 pad3C[0x4];
    /* 0x0040 */ s32 stepDistance;
    /* 0x0044 */ s32 steerSpeed;
    /* 0x0048 */ s32 distance;
    /* 0x004C */ u8 modelIndex;
    /* 0x004D */ u8 pad4D;
    /* 0x004E */ u8 prevPartIndex;
    /* 0x004F */ u8 animSpeed;
    /* 0x0050 */ s16 lastFrame;
    // Added to animSpeed when the part animation advances (BattleActorUpdateAnimation);
    // the movement sets it from the distance and the speed scale.
    /* 0x0052 */ u8 animSpeedBonus;
    /* 0x0053 */ u8 pad53;
    /* 0x0054 */ s32 angle;
    /* 0x0058 */ s32 targetAngle;
    // The actor's model part: BattleActorSetPartTransform
    // copies the actor's position and angle into it every frame.
    /* 0x005C */ ActorPart* pPart;
    // The draw object BattleInitActor creates with BattleCreateObject and links into
    // the part list; BattleUpdateWinnerStatsScreen writes its local matrix (misc10's pObject).
    /* 0x0060 */ u8* pObject;
    /* 0x0064 */ u8 pad64[0x8];
    /* 0x006C */ VECTOR prevPosition;
    // The part timing table indexed by partIndex: a frame limit and a per-frame
    // step per part, copied from the resource block by
    // misc10's actor init.
    /* 0x007C */ BattlePartTiming* pPartTimings;
    /* 0x0080 */ u8* pActionEntries;
    /* 0x0084 */ u8* pActionEntry;
    // Ramped 0..0x100 deflection of one input direction each: BattleUpdateActorMoveInput
    // charges the direction a 0xF000 flag bit or the stick axis selects and
    // decays the other three; (right - left, up - down) give distance and
    // targetAngle.
    /* 0x0088 */ s32 inputLeft;
    /* 0x008C */ s32 inputUp;
    /* 0x0090 */ s32 inputRight;
    /* 0x0094 */ s32 inputDown;
    // Per-frame charge and decay applied to those four ramps (BattleUpdateActorMoveInput).
    /* 0x0098 */ s32 inputRampStep;
    /* 0x009C */ s32 inputDecayStep;
    /* 0x00A0 */ u8 padA0[0x8];
    // The round reset stores 0x60 here; read nowhere.
    /* 0x00A8 */ s32 unkA8;
    /* 0x00AC */ u8 padAC[0x4];
    /* 0x00B0 */ s32 floorY;
    /* 0x00B4 */ s16 gaugeValue;
    /* 0x00B6 */ s16 gaugePoints;
    /* 0x00B8 */ s16 prevGaugeValue;
    /* 0x00BA */ s16 gaugeLevel;
    /* 0x00BC */ s16 gaugeMax;
    /* 0x00BE */ s16 breakThresholdOffset;
    /* 0x00C0 */ u8 gaugeWidth;
    /* 0x00C1 */ u8 prevGaugeWidth;
    /* 0x00C2 */ u8 flashTimer;
    /* 0x00C3 */ u8 actionPhaseTimer;
    /* 0x00C4 */ u8 state;
    /* 0x00C5 */ u8 actionPhase;
    /* 0x00C6 */ u8 prevState;
    /* 0x00C7 */ u8 padC7;
    // Frames of hit reaction left: BattleActorResolveHits sets it from the hit's amount,
    // BattleUpdateActorStatus counts it down, and at zero hitReactionFrames is cleared and
    // hitDir set to BATTLE_ACTOR_HIT_DIR_STOP.
    /* 0x00C8 */ s16 hitReactionTimer;
    /* 0x00CA */ s16 knockbackTimer;
    // A 12-bit angle pair: facingOffset is always derived from sideBaseAngle (its
    // negated value when the camera spin direction flips, itself otherwise, or
    // sideBaseAngle + 0x800 in the round reset, which sets sideBaseAngle to
    // -0x400/0x400 for the two sides) and BattleUpdateActorMoveInput adds facingOffset to the
    // facings it computes.
    /* 0x00CC */ s16 sideBaseAngle;
    /* 0x00CE */ s16 facingOffset;
    /* 0x00D0 */ u32 flags;
    /* 0x00D4 */ u32 stateFlags;
    /* 0x00D8 */ struct Actor* pTarget;
    /* 0x00DC */ u8 padDC[0xC];
    /* 0x00E8 */ s32 stateTimer;
    /* 0x00EC */ u8 padEC[0x4];
    /* 0x00F0 */ s16 hitReactionFrames;
    // Rounds this actor was knocked out in; BattleUpdateWinnerStatsScreen prints it.
    /* 0x00F2 */ s16 downCount;
    // The round reset stores 1 here; read nowhere.
    /* 0x00F4 */ s32 unkF4;
    /* 0x00F8 */ u8 padF8[0x4];
    /* 0x00FC */ s32 angleOffset;
    /* 0x0100 */ s32 hitType;
    /* 0x0104 */ BattleActorSlot slots[16];
    /* 0x0644 */ s32 gaugePercent;
    /* 0x0648 */ s32 facingAngle;
    /* 0x064C */ BattleEffectSlot effectSlots[8];
    /* 0x086C */ u8 pad86C[0x88];
    // The distance from the actor to the nearest active effect slot and that slot,
    // recorded every frame by BattleActorUpdateEffectSlots (0x10000 when none is active); the state
    // handlers read the target's distance to tell whether it stands in an effect.
    /* 0x08F4 */ s32 nearestEffectDistance;
    /* 0x08F8 */ BattleEffectSlot* pNearestEffect;
    // The model script block BattleInitActor stores the resource record's +0x10 here:
    // its scale word (+0xC), step scale byte (+0xF) and a word at +0x20 are read, and
    // the byte at +0x13 is the radius the slot hit tests below take.
    /* 0x08FC */ ActorScript* pScript;
    // One script offset per model index, the table right after the header: the part
    // animation BattleActorRunModelScript indexes it with modelIndex to find the model's entry
    // list in pScript.
    /* 0x0900 */ s16* pModelScriptOffsets;
    // The part indices BattleUpdatePartDrawFlags walks, one byte each;
    // BattleInitActor points it into the script block and copies its count from +0xE.
    /* 0x0904 */ u8* pVisiblePartIndices;
    /* 0x0908 */ u8 visiblePartCount;
    /* 0x0909 */ u8 typeId;
    // One bit per actor type (BattleInitActor stores them): bit 1 makes the
    // actor queue message 5, bit 2 quadruples the gauge drain.
    /* 0x090A */ u8 typeFlags;
    // Set to 0xF while the flags word's 0x60000000 bits read 3 and counted down
    // by BattleActorUpdateVertexPositionsAndEffects, which spawns the ground effect while it runs.
    /* 0x090B */ u8 dustStepTimer;
    // The angle held while actionPhase 2 plays: BattleActorUpdateVelocity latches the facing
    // target here when the phase starts and copies it into `angle` every frame.
    /* 0x090C */ s16 actionAngle;
    // The model index in effect the last time it was recorded; the model's own
    // animation decides when the actor may start moving.
    /* 0x090E */ u8 savedModelIndex;
    /* 0x090F */ u8 pad90F;
    /* 0x0910 */ u8 soundTimer;
    /* 0x0911 */ u8 actionCount;
    /* 0x0912 */ u8 pad912[0x2];
    // Counts down after an action entry was rejected; while it runs the queue is
    // flushed each frame and no action is entered.
    /* 0x0914 */ s16 actionWaitTimer;
    // Set to 0x28 with stateTimer when a knockback begins (BattleActorBeginKnockback) and
    // advanced by the same step as stateTimer in BattleActorResolveHits, but decremented
    // per frame instead: while it reads >= 0x26 another hit knocks the actor back again
    // (BattleActorUpdateHitReaction).
    /* 0x0916 */ s16 knockbackReentryTimer;
    // The actor's stage-light intensity, set when a hit lands on the actor and drained
    // 0x18 a frame by misc9's light pass (BattleFadeActorLights).
    /* 0x0918 */ u8 lightAlpha;
    /* 0x0919 */ u8 pad919[0x3];
    // The point the hit effect spawned at: BattleActorResolveHits stores the same words it
    // copies into g_BattleEffectPos/Y/Z here.
    /* 0x091C */ VECTOR effectPosition;
    // One of the two world points whose y words bound the actor; 0x93C is the
    // other of the pair.
    /* 0x092C */ VECTOR baseVertexPos;
    /* 0x093C */ VECTOR edgeMidPos;
    // The midpoint of the two bound points above, word for word
    // (BattleActorUpdateVertexPositionsAndEffects computes it on the way to prevEdgeMidPos).
    /* 0x094C */ VECTOR midPosition;
    /* 0x095C */ VECTOR prevEdgeMidPos;
    // The y of the vertex each bound point came from, last frame
    // (BattleActorUpdateVertexPositionsAndEffects compares them with a 6-unit tolerance).
    /* 0x096C */ s16 prevVertex1Y;
    /* 0x096E */ s16 prevVertex0Y;
    /* 0x0970 */ s32 damage;
    // Where the current hit landed, copied from the hit point or slot by
    // BattleActorResolveHits; the actor is pushed away from it.
    /* 0x0974 */ VECTOR hitPosition;
    /* 0x0984 */ u8 pad984[0x14];
    // The part animation's current frame and its per-call step, handed to
    // BattleActorRunModelScript (BattleActorInitModelState).
    /* 0x0998 */ s16 animFrame;
    /* 0x099A */ s16 animFrameStep;
    // The part animation's frame limit for this part and its 12.4 frame
    // accumulator (BattleActorUpdateAnimation sets both).
    /* 0x099C */ s16 frameLimit;
    /* 0x099E */ s16 frameAccum;
    /* 0x09A0 */ BattleMessageQueue messageQueue;
    /* 0x09C3 */ u8 actionIndex;
    /* 0x09C4 */ u8 pad9C4[0x8];
    // One record per state the actor can be put in; g_BattleStateSlotIndex walks it
    // a record at a time as the battle advances.
    /* 0x09CC */ BattleActorState stateSlots[256];
    /* 0x15CC */ BattleActorState* pState;
    // The record after pState's, the one BattleUpdateReplay sets up for the next state.
    /* 0x15D0 */ BattleActorState* pNextState;
    // The effect tint, copied from the script block's +0x10..+0x12 by BattleInitActor
    // (handed to BattleEffectSetColor).
    /* 0x15D4 */ CVECTOR effectColor;
    /* 0x15D8 */ UnkStruct1 unk15D8;
    /* 0x15E6 */ u8 pad15E6[0x2];
    /* 0x15E8 */ s16 unk15E8;
    /* 0x15EA */ s16 unk15EA;
    // Read as two 16-bit words by BattleComputeScaledFieldDelta.
    /* 0x15EC */ s16 unk15EC;
    /* 0x15EE */ s16 unk15EE;
    // The actor's step scale, copied from its script's byte at +0xF: it multiplies
    // the distance into stepDistance.
    /* 0x15F0 */ s16 stepScale;
    /* 0x15F2 */ s16 speedScale;
    /* 0x15F4 */ s16 baseSpeedScale;
    // The round reset sets 0x100 here and 0 at the next word.
    /* 0x15F6 */ s16 unk15F6;
    /* 0x15F8 */ s16 unk15F8;
    /* 0x15FA */ u8 pad15FA[0x2];
    // The per-slot work record the state handlers run on (misc17's and misc18's pWork).
    /* 0x15FC */ void* pWork;
    /* 0x1600 */ BattleActionData* pActionData;
    // The two 0x28-byte semi-transparent flat-textured quad packets
    // BattleInitSemiTransQuadPacket fills, the second a copy of the first.
    /* 0x1604 */ POLY_FT4 quadPackets[2];
    // The gauge levels this actor gained in each of two categories:
    // BattleAccumulateGaugePoints adds the levels it gains to the one its mode
    // argument selects (1 or 2).
    /* 0x1654 */ s32 gaugeLevelsMode1;
    /* 0x1658 */ s32 gaugeLevelsMode2;
    // Counters the input handler bumps as it queues messages: message12Count for
    // each message 1 or 2, message3Count for each message 3. No reader in this
    // overlay.
    /* 0x165C */ s32 message3Count;
    /* 0x1660 */ s32 message12Count;
    // The sound table BattleSetActorSoundTable picks by typeId; misc17 indexes it
    // with a byte index.
    /* 0x1664 */ u8* pSoundTable;
    // Bumped by BattleActorResolveHits for every frame in which a hit lands on the actor;
    // the round reset clears it (misc18 compares it with savedHitsTaken).
    /* 0x1668 */ u16 hitsTaken;
}; // Size: 0x166A

/* The 0x60-entry effect context allocated by BattleEffectInitContext. The
   same record src/battling/main/misc16.c declares in full. */
typedef struct {
    /* 0x00 */ s16 gravity;
    /* 0x02 */ u8 pad02[0x12];
    /* 0x14 */ s16 x;
    /* 0x16 */ s16 y;
    /* 0x18 */ s16 z;
    /* 0x1A */ u8 pad1A[0x1A];
    /* 0x34 */ s16 rotX;
    /* 0x36 */ s16 rotY;
    /* 0x38 */ s16 rotZ;
    /* 0x3A */ u8 pad3A[0xA];
    /* 0x44 */ s16 angleRange;
    /* 0x46 */ s16 unk46;
    /* 0x48 */ s16 depthBase;
    /* 0x4A */ s16 depthRange;
    /* 0x4C */ u8 pad4C[0x1C];
    /* 0x68 */ s16 unk68;
    /* 0x6A */ s16 entryLife;
    /* 0x6C */ u8 pad6C[0x8];
    /* 0x74 */ u8 r;
    /* 0x75 */ u8 g;
    /* 0x76 */ u8 b;
} BattleEffect; // Size: unknown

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

/* One step of a part's script timeline: the entry at offset is active from
   frame start to frame end. A start of 0xFF ends the list. */
typedef struct {
    /* 0x0 */ u8 start;
    /* 0x1 */ u8 end;
    /* 0x2 */ s16 offset;
} BattleScriptStep; // Size: 0x4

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

typedef struct {
    /* 0x00 */ u8 pad00[0x2C];
    // Tested for zero to pick the scratch slot in BattleResetResultScene.
    /* 0x2C */ s16 flags;
} BattleActorScriptView; // Size: unknown

// A 0xC-byte record of the table the result screen's value comes from, one per
// actor type; only the first word is read here.
typedef struct {
    /* 0x0 */ s32 pName;
    /* 0x4 */ s32 unk4;
    /* 0x8 */ s32 unk8;
} BattleResultRecord; // Size: 0xC

extern BattleEffect *BattleEffectCreateWorkKind(s32, s32);
extern void BattleEffectAllocEntries(BattleEffect *, s32);
extern BattleEffect *g_BattleEffect;
extern s32 g_BattleEffectEntryCount;
extern VECTOR g_BattleEffectPos;
extern MATRIX g_BattleBaseMatrix;
extern void BattleEffectSpawnEntries(BattleEffect *, MATRIX *, s32);
extern void BattleEffectUpdateEntries(BattleEffect *, u8 *, MATRIX *);
extern BattleEffectTemplate g_BattleEffectTemplateTable[];
extern void BattleNormalizeVectorToShort(VECTOR *, SVECTOR *);
extern void BattlePlayActorSoundPair(u8 *, s32, void *, s32);
extern s32 g_BattleFrameCounter;
extern void BattleEffectAddLineSlot(s32, void *, s32, s32);
extern void BattleEffectSetColor(u8 *);
extern s32 BattleGetFloorHeightAtPosition(VECTOR *, s32);
extern s32 BattleVectorLength(VECTOR *);
extern void BattleQueueLineQuad(VECTOR *, VECTOR *, CVECTOR *);
extern s32 g_BattleSlotStoreCount;
extern s32 g_BattleMode;
extern void BattlePlaySoundEffectById(s32);
extern s32 g_BattleGaugeHighlightValue;
extern s32 BattleEffectPackKey(s32, u8, s16, s32);
extern void BattleEffectAddBeamSlot(s32, void *, void *, s32);
extern void BattleEffectQueueLineByType(VECTOR *, VECTOR *, s32);
extern void BattlePlaySoundEffectByIdx(Actor *, s32, u8 *, s32);
extern void BattleResetPartAnim(BattlePartAnim *);
extern s32 BattleStepPartAnim(BattlePartAnim *, s32, s32);
extern BattlePartMode g_BattlePartModeTable[];
extern u8 g_BattleResultCode;
extern s32 BattleIsGaugeAboveFraction(Actor *, s32);
extern s32 g_BattleTransitionFrames;
extern u8 g_BattleIsEventBattle;
extern u8 g_BattleReinitFlag;
extern u8 g_BattleReinitValue;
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
extern s32 BattleCheckPositionPastMapCenter(u8 *);
extern void BattleStartEvent(void);
extern void BattleSetScreenMode(s32);
extern void BattleMarkSlotAndQueueIfAllMarked(s32);
extern s32 BattleGetScreenMode(void);
extern s32 Sprintf(char *, char *, ...);
extern s32 BattleVectorDistance(u8 *, u8 *);
extern s32 BattleVectorDistance2D(u8 *, u8 *);
extern void FontPrintfThunk(char*, ...);
extern u8 g_BattleActionEntryIndices[];
extern u8 g_BattleActionEntryCircleIndices[];
extern s32 g_BattleHitPointX;
extern s32 g_BattleHitPointZ;
extern s32 g_BattleMotionSpeedScale;
extern BattleSlotGauge g_BattleSlotGauges[];
extern void BattleSetTextScale(s32 scale);
extern void BattleDrawTextLeft(char* pStr);
extern u8 g_BattleCameraSpinDirection;
extern s32 ControllerGetType(s32 controllerIndex);
extern u8 ControllerStickToAnalogX(s32 buttonState);
extern u8 ControllerStickToAnalogY(s32 buttonState);
extern s32 BattleEffectAddSlotFromVector(VECTOR* pVec, s32 action);
extern s32 BattleActorStopSound(u8* p, s32 idx);
extern s32 BattleStepAngleToward(s32 value, s32 max, s32 step);
extern u8 g_BattleCameraLerpFrames;
extern s32 g_BattleElapsedFrames;
extern s32 g_BattleCameraRigAngleOffset;
extern s32 g_BattleCameraRigTargetYOffset;
extern s32 g_BattleCameraRigYOffset;
extern s32 g_BattleCameraRigRadius;
extern s32 g_BattleTransitionCountdown;
extern BattleActorScriptView* g_pBattleActor0Script;
extern BattleActorScriptView* g_pBattleActor1Script;
extern u8 g_BattleScratchVariantTag;
extern u8 g_BattleScratchVariantValue;
extern u8 g_BattleStateSlotIndex;
extern u8 g_BattleStageLightIndex;
extern u8 D_800928F0;
extern u8 g_BattleFrameSkipCountdown;
extern u8 g_BattleTransitionFlag;
extern s32 g_BattleCameraAngleStep;
extern s32 rand(void);
extern void BattleClearSpriteTables();
extern void BattleEffectClearEntrySlots();
extern void BattleEffectClearSlots();
extern void BattleClearTextSpriteEntries();
extern void BattleInitSoundSlots();
extern void BattleRandomizeCameraPosition(void);
extern void BattleEffectSetSpawnTimer();
extern void BattleResetEvent(void);
extern void SystemStringReset();
extern u8 g_BattleMessageWindow[];
extern void BattleSpawnSpriteEntries();
extern void BattleSpawnParticleSlots();
extern u32 BattleGetGridCellAtPosition();
extern void BattleMovePointInsideRadius();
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
extern u8 g_BattleDefaultActionEntry[];
extern u8 g_BattleDefaultActionDrawTrail;
extern void BattleInitSemiTransQuadPacket(Actor* p);
extern void BattleInitActorWork(Actor* p);
extern Actor g_BattleActor1;
extern Actor g_BattleActor0;
extern u8 g_BattleEventStarted;
extern s32 BattleVectorLength2D(VECTOR*);
extern s32 ControllerIsStateStackFull(void);
extern void ControllerResetState(void);
extern s32 ControllerPopState(void);
extern void BattleStartTextScreen(s32);
extern void FontSetPositionsByOffsetClamped(s32, s32);
extern void BattleSetSpriteTimer(s32);
extern void BattleRunActorStateHandler(Actor*);
extern void BattleDispatchWorkState(Actor*);
extern void BattleUpdateEvent(void);
extern void ControllerMergeStates(void);
extern void BattleRotateCamera(s32);
extern void BattleEffectUpdateSlots(void);
extern void BattleRandomizeCameraSpin(void);
// Set while the battle's camera debug display is up.
extern s32 g_BattleCameraDebugEnabled;
// The camera tuner's four debug read-outs (the offsets BattleInitCameraAroundActor loads).
extern void BattleStepCameraTargetTowardVector(VECTOR*, s32);
extern void BattleMoveCameraPosTowardVector(VECTOR*, s32);
extern char g_StrBattleResultCom2Victory[];
extern void BattleDrawTextCentered(char*);
extern BattleResultRecord g_BattleResultRecords[];

void BattleResetMessageQueue(Actor* p);
s32 BattleUpdateControllerActuator(Actor* p, s32 duration);
void BattleActorApplyCenterPosition(Actor* p);

/* Hand-written assembly, down to the nop after its return: the shaded grid renderer saves
   registers below $sp without a frame and has unpadded GTE commands and `add`. */
INCLUDE_ASM("asm/battling/nonmatchings/main/misc2", BattleDrawGridSpans);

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

INCLUDE_ASM("asm/battling/nonmatchings/main/misc2", BattleBlurImage);

/* Hand-written assembly: hand-scheduled GTE loads and MVMVAs, temps $t1-$t6 with $v0/$v1 free. */
INCLUDE_ASM("asm/battling/nonmatchings/main/misc2", BattleScaleMatrixColumns);

/* Hand-written assembly: plain C (`do { w = *pSrc++; *pDst++ = w; } while (pSrc != pEnd);`)
   gives the same eight instructions with the word in $v0. Retail has it in $t0, which no
   local cc1 (gcc 2.6.0 to 2.8.0, -O0 to -O3) takes in a leaf while $v0 is free. */
INCLUDE_ASM("asm/battling/nonmatchings/main/misc2", BattleCopyWords);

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

    pEffect->x = g_BattleEffectPos.vx;
    pEffect->y = g_BattleEffectPos.vy;
    pEffect->z = g_BattleEffectPos.vz;
    pEffect->rotX = 0;
    pEffect->rotY = 0;
    pEffect->rotZ = 0;
    BattleEffectSpawnEntries(pEffect, &g_BattleBaseMatrix, g_BattleEffectEntryCount);
    gte_SetTransRotMatrix_gpr(pMatrix);
    BattleEffectUpdateEntries(pEffect, pOt, pMatrix);
}

void BattleSpawnEffectSlot(VECTOR *pPos, VECTOR *pPrevPos, Actor *pActor, s32 type, s32 percent, s32 key) {
    VECTOR motion;
    VECTOR toTarget;
    s32 pad[2];
    BattleEffectTemplate *pEntry;
    BattleEffectSlot *pSlot;
    Actor *pTarget;
    s32 i;

    /* Retail scans nine slots although the actor holds eight, and rejects a
       find at the last index rather than an exhausted scan. */
    for (i = 0; i < 9; i++) {
        if (pActor->effectSlots[i].active == 0) {
            pSlot = &pActor->effectSlots[i];
            break;
        }
    }
    if (i == 8) {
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
        BattlePlayActorSoundPair(pActor, pEntry->soundId, pSlot, 2);
    }
    BattleScaleSVectorGpf12(&pSlot->direction, &pSlot->velocity, pSlot->scale);
    pSlot->pos = *pPos;
    pSlot->prevPos = pSlot->pos;
    pSlot->active = 1;
}

/* Returns nothing, but retail leaves the loop's branch delay slot empty, which
   only a non-void return type reproduces. */
s32 BattleActorUpdateEffectSlots(Actor *pActor) {
    SVECTOR step;
    VECTOR diff;
    SVECTOR unit;
    CVECTOR color;
    BattleEffectSlot *pSlot;
    Actor *pTarget = pActor->pTarget;
    s32 distance;
    s32 i;

    pActor->nearestEffectDistance = 0x10000;
    BattleEffectSetColor(&pActor->effectColor);
    for (i = 0; i < 8; i++) {
        pSlot = &pActor->effectSlots[i];
        if (pSlot->active) {
            if (--pSlot->life == -1) {
                pSlot->active = 0;
            } else if (BattleGetFloorHeightAtPosition(&pSlot->pos, 0) < pSlot->pos.vy) {
                pSlot->active = 0;
                BattleEffectAddSlotFromVector(pSlot, 1);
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
                    BattleEffectAddSlotFromVector(&pSlot->pos, 0xA);
                    pSlot->pos.vx += step.vx;
                    pSlot->pos.vy += step.vy;
                    pSlot->pos.vz += step.vz;
                    BattleEffectAddSlotFromVector(&pSlot->pos, 0xA);
                    break;
                case BATTLE_EFFECT_DRAW_SPRITE:
                    pSlot->pos.vx += pSlot->velocity.vx;
                    pSlot->pos.vy += pSlot->velocity.vy;
                    pSlot->pos.vz += pSlot->velocity.vz;
                    BattleEffectAddSlotFromVector(&pSlot->pos, 2);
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

void BattleTransformEntryVertex(Actor *pActor, s32 partIndex, s32 vertexNumber, VECTOR *pOut) {
    BattlePart *pPart = pActor->pPart->pModel->pParts[partIndex];

    if (vertexNumber != 0 && pPart->type == BATTLE_PART_TYPE_MATRIX) {
        gte_SetRotMatrix_gpr(&pPart->matrix);
        gte_ldv0(&pPart->pDraw->pMesh->pVerts[vertexNumber - 1]);
        gte_mvmva(1, 0, 0, 0, 0);
        gte_stlvnl(pOut);
        pOut->vx += pActor->position.vx;
        pOut->vy += pActor->position.vy;
        pOut->vz += pActor->position.vz;
    } else {
        pOut->vx = pPart->matrix.t[0] + pActor->position.vx;
        pOut->vy = pPart->matrix.t[1] + pActor->position.vy;
        pOut->vz = pPart->matrix.t[2] + pActor->position.vz;
    }
}

void BattleCommitSlotStates(Actor *pActor) {
    BattleActorSlot *pSlot;
    s32 i;

    for (i = 0; i < 16; i++) {
        pSlot = &pActor->slots[i];
        if (pSlot->slotFlags.byte.state == 2) {
            pSlot->slotFlags.byte.state = 1;
        } else {
            pSlot->slotFlags.byte.state = 0;
        }
    }
}

void BattleStoreSlotPositions(VECTOR *pPos, VECTOR *pEndPos, s32 single, u8 *pEntry, BattleActorSlot *pSlot,
                              s32 partIndex, Actor *pActor) {
    u32 flags;

    single &= 1;
    pSlot->prevPos = pSlot->pos;
    pSlot->prevEndPos = pSlot->endPos;
    pSlot->pos = *pPos;
    pSlot->endPos = *pEndPos;
    flags = pSlot->slotFlags.flags;
    flags &= ~2;
    flags |= single << 1;
    pSlot->partIndex = partIndex;
    pSlot->slotFlags.flags = flags;
    pSlot->slotFlags.byte.state = 2;
    pSlot->slotFlags.byte.gaugePercent = pActor->gaugePercent;
    pSlot->pActionEntry = pActor->pActionEntry;
    pSlot->slotFlags.byte.actionId = pEntry[1];
    g_BattleSlotStoreCount++;
}

s32 BattleActorCanAddGaugePoints(Actor *pActor, s32 points) {
    s32 total;

    total = (s16)pActor->gaugePoints + points;
    if (total > 0x1000) {
        if ((total - 0xFF1) / BATTLE_GAUGE_POINTS_PER_LEVEL >= pActor->gaugeValue) {
            return 0;
        }
    }
    return 1;
}

s32 BattleAccumulateGaugePoints(Actor *pActor, s32 points, s32 category) {
    s16 total;
    s32 levels;

    if (g_BattleMode == 4) {
        return 1;
    }
    if (g_BattleMode == 6) {
        return 1;
    }
    total = pActor->gaugePoints + points;
    pActor->gaugePoints = total;
    if (total < 0x1001) {
        return 1;
    }
    levels = (total - 0x1000) / BATTLE_GAUGE_POINTS_PER_LEVEL;
    if (levels >= pActor->gaugeValue) {
        pActor->gaugePoints = total - points;
        pActor->gaugeLevel = 0;
        if (BattleGetScreenMode() != 4) {
            BattlePlaySoundEffectById(0x2E);
        }
        return 0;
    }
    pActor->gaugePoints = 0x1000;
    pActor->gaugeLevel = levels;
    switch (category) {
    case 1:
        pActor->gaugeLevelsMode1 += (s16)levels;
        break;
    case 2:
        pActor->gaugeLevelsMode2 += (s16)levels;
        break;
    }
    return 1;
}

void BattleActorSpawnScriptEffect(Actor *pActor, u8 *pEntry) {
    VECTOR posA;
    VECTOR posB;
    s32 key;

    key = BattleEffectPackKey(BATTLE_ACTOR_SIDE(pActor), pEntry[2], *(s16 *)(pEntry + 4), 1);
    BattleTransformEntryVertex(pActor, pEntry[2], *(s16 *)(pEntry + 4), &posA);
    if (BattleEffectIsTwoVertexType(pEntry[1]) != 0) {
        BattleTransformEntryVertex(pActor, pEntry[3], *(s16 *)(pEntry + 6), &posB);
        if (pEntry[1] == 0x10) {
            BattleEffectAddBeamSlot(BATTLE_ACTOR_SIDE(pActor), &posA, &posB, key);
        } else {
            BattleEffectQueueLineByType(&posA, &posB, pEntry[1]);
        }
        return;
    }
    if (pEntry[2] != pEntry[3] || *(s16 *)(pEntry + 4) != *(s16 *)(pEntry + 6)) {
        BattleTransformEntryVertex(pActor, pEntry[3], *(s16 *)(pEntry + 6), &posB);
        posA.vx = (posA.vx + posB.vx) / 2;
        posA.vy = (posA.vy + posB.vy) / 2;
        posA.vz = (posA.vz + posB.vz) / 2;
    }
    BattleEffectSetColor(&pActor->effectColor);
    if (pEntry[1] >= 0x20) {
        BattleEffectAddLineSlot(BATTLE_ACTOR_SIDE(pActor), &posA, key, pEntry[1] - 0x20);
    } else {
        BattleEffectAddSlotFromVector(&posA, pEntry[1]);
    }
}

/* found is tested but never set: both search loops return on success, and
   retail keeps the two tests in $a2. */
void BattleActorProcessScriptAttack(Actor *pActor, u8 *pEntry, s32 active) {
    VECTOR posA;
    VECTOR posB;
    BattleActorSlot *pSlot;
    s32 key;
    s32 single;
    s32 percent;
    s32 i;
    u_long unusedFrame[4];
    s32 found;

    key = BattleEffectPackKey(BATTLE_ACTOR_SIDE(pActor), pEntry[2], *(s16 *)(pEntry + 4), 0);
    if (pEntry[2] == pEntry[3] && *(s16 *)(pEntry + 4) == *(s16 *)(pEntry + 6)) {
        BattleTransformEntryVertex(pActor, pEntry[2], *(s16 *)(pEntry + 4), &posA);
        if (pActor->pActionEntry[2] != 0 && (pEntry[1] & 0x40) == 0) {
            BattleEffectAddLineSlot(BATTLE_ACTOR_SIDE(pActor), &posA, key, 0);
        }
        posB = posA;
        single = 1;
    } else {
        BattleTransformEntryVertex(pActor, pEntry[2], *(s16 *)(pEntry + 4), &posA);
        BattleTransformEntryVertex(pActor, pEntry[3], *(s16 *)(pEntry + 6), &posB);
        if (pActor->pActionEntry[2] != 0 && (pEntry[1] & 0x40) == 0) {
            BattleEffectAddBeamSlot(BATTLE_ACTOR_SIDE(pActor), &posA, &posB, key);
        }
        single = 0;
    }
    if (active == 0) {
        return;
    }
    if (pEntry[1] == 0x20) {
        if ((BattleAccumulateGaugePoints(pActor, pActor->breakThresholdOffset, 1) != 0 && BattleGetScreenMode() != 4) ||
            (BattleGetScreenMode() == 4 && (pActor->pNextState->flags & 0x8000) != 0)) {
            if (single == 0) {
                posA.vx = (posA.vx + posB.vx) / 2;
                posA.vy = (posA.vy + posB.vy) / 2;
                posA.vz = (posA.vz + posB.vz) / 2;
            }
            BattleSpawnEffectSlot(&posA, 0, pActor, 0, pActor->pActionData->percent, key);
            BattleResetMessageQueue(pActor);
            pActor->pState->flags |= 0x8000;
        } else {
            BattleEffectAddSlotFromVector(&posA, 9);
            BattleResetMessageQueue(pActor);
            pActor->pState->flags &= 0x7FFF;
        }
        g_BattleSlotGauges[BATTLE_ACTOR_SIDE(pActor)].frameStart = g_BattleSlotGauges[BATTLE_ACTOR_SIDE(pActor)].frameCurrent = pActor->frameAccum;
        g_BattleSlotGauges[BATTLE_ACTOR_SIDE(pActor)].value = g_BattleSlotGauges[BATTLE_ACTOR_SIDE(pActor)].prevValue = g_BattleGaugeHighlightValue;
        g_BattleSlotGauges[BATTLE_ACTOR_SIDE(pActor)].percent = pActor->pActionData->percent;
        return;
    }
    if (g_BattleSlotGauges[BATTLE_ACTOR_SIDE(pActor)].prevValue != g_BattleSlotGauges[BATTLE_ACTOR_SIDE(pActor)].value) {
        g_BattleSlotGauges[BATTLE_ACTOR_SIDE(pActor)].frameStart = pActor->frameAccum;
        g_BattleSlotGauges[BATTLE_ACTOR_SIDE(pActor)].prevValue = g_BattleSlotGauges[BATTLE_ACTOR_SIDE(pActor)].value;
    }
    g_BattleSlotGauges[BATTLE_ACTOR_SIDE(pActor)].frameCurrent = pActor->frameAccum;
    percent = pActor->gaugePercent;
    switch (pEntry[1]) {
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
            BattleSpawnEffectSlot(&posA, 0, pActor, pEntry[1] - 0x20, percent, key);
        } else {
            BattleSpawnEffectSlot(&posA, &posB, pActor, pEntry[1] - 0x20, percent, key);
        }
        break;
    default:
        found = 0;
        for (i = 0; i < 16; i++) {
            pSlot = &pActor->slots[i];
            if (pSlot->slotFlags.byte.state == 1 && pSlot->key == key && pSlot->updatedFrame != g_BattleFrameCounter) {
                BattleStoreSlotPositions(&posA, &posB, single, pEntry, pSlot, pEntry[2], pActor);
                pSlot->slotFlags.flags &= ~1;
                pSlot->updatedFrame = g_BattleFrameCounter;
                return;
            }
        }
        if (!found) {
            for (i = 0; i < 16 && !found; i++) {
                pSlot = &pActor->slots[i];
                if (pSlot->slotFlags.byte.state == 0) {
                    BattleStoreSlotPositions(&posA, &posB, single, pEntry, pSlot, pEntry[2], pActor);
                    pSlot->key = key;
                    pSlot->slotFlags.flags |= 1;
                    pSlot->updatedFrame = g_BattleFrameCounter;
                    return;
                }
            }
        }
        break;
    }
}

INCLUDE_RODATA("asm/battling/nonmatchings/main/misc2", g_StrBattleEther);

/* Runs the part's script timeline over count frames from frame. i holds the
   part index, then the script offset, then the list index: separate locals
   allocate differently from retail. */
void BattleActorRunModelScript(Actor *pActor, s16 frame, s16 count) {
    struct {
        u8 pad0[0x10]; // retail addresses the list 0x10 into a local record
        u8 *pSpawned[BATTLE_SCRIPT_EFFECT_MAX];
    } work;
    u8 soundsPlayed;
    BattleScriptStep *pStep;
    u8 *pEntry;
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
                        pEntry = (u8 *)pActor->pScript + p->offset;
                        switch (pEntry[0]) {
                        case BATTLE_SCRIPT_ATTACK:
                            if (frame == p->start) {
                                pActor->flags |= 0x4000000;
                            }
                            BattleActorProcessScriptAttack(pActor, pEntry, (pActor->flags >> 26) & 1);
                            if (frame == p->end) {
                                pActor->flags &= ~0x4000000;
                            }
                            break;
                        case BATTLE_SCRIPT_SOUNDS:
                            if (!soundsPlayed) {
                                BattlePlaySoundEffectByIdx(pActor, pEntry[2], (u8 *)pActor, 2);
                                soundsPlayed = 1;
                                BattlePlaySoundEffectByIdx(pActor, pEntry[3], (u8 *)pActor, 2);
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
                        case BATTLE_SCRIPT_SHOW_PART:
                            pActor->pPart->pModel->pParts[pEntry[1]]->pDraw->flags |= BATTLE_PART_DRAW_VISIBLE;
                            break;
                        case BATTLE_SCRIPT_HIDE_PART:
                            pActor->pPart->pModel->pParts[pEntry[1]]->pDraw->flags &= ~BATTLE_PART_DRAW_VISIBLE;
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

void BattleUpdatePartDrawFlags(Actor *pActor) {
    BattlePart **pParts = pActor->pPart->pModel->pParts;
    s32 i;

    for (i = 0; i < pActor->pPart->pModel->count; i++) {
        BattlePart *pPart = pParts[i];

        if (pPart->type == BATTLE_PART_TYPE_MATRIX) {
            pPart->pDraw->flags &= ~BATTLE_PART_DRAW_VISIBLE;
        }
    }
    for (i = 0; i < pActor->visiblePartCount; i++) {
        BattlePart *pPart = pParts[pActor->pVisiblePartIndices[i]];

        pPart->pDraw->flags |= BATTLE_PART_DRAW_VISIBLE;
    }
    if (pActor->typeId == 0xD) {
        pParts[0xD]->pDraw->flags |= BATTLE_PART_DRAW_VISIBLE;
    }
}

void BattleActorApplyAnimationCommand(Actor *pActor) {
    BattleActorState *pState = pActor->pState;
    BattleActorState *pData = pActor->pNextState;
    BattlePartAnim *pAnim;

    pActor->position.vx = pState->x;
    pActor->position.vy = pState->y;
    pActor->position.vz = pState->z;
    pActor->modelIndex = pData->index;
    pActor->angle = (pState->flags << 20) >> 20;
    pAnim = &pActor->pPart->pModel->pAnims[pData->index];
    if (pData->flags & 0x1000) {
        BattleUpdatePartDrawFlags(pActor);
        BattleResetPartAnim(pAnim);
    }
    BattleActorRunModelScript(pActor, pAnim->frame, pActor->pNextState->frameDelta);
    if (pData->frameLimit != 0) {
        BattleStepPartAnim(pAnim, pData->frameDelta, pData->frameLimit);
    }
}

void BattleActorUpdateAnimation(Actor *pActor) {
    BattleActorState *pState = pActor->pState;
    BattlePartMode *pMode;
    BattlePartAnim *pAnim;
    s32 ended;
    s32 i;
    u16 prevAccum;
    s32 frames;
    s32 oldFrames;
    u8 partIndex;
    s32 flags;
    s32 stateFrameLimit = 0;
    s32 stateFrameDelta = 0;

    pState->flags = (pState->flags & 0xF000) | (pActor->angle & 0xFFF);
    pState->x = pActor->position.vx;
    pState->y = pActor->position.vy;
    pState->z = pActor->position.vz;
    pState->index = pActor->modelIndex;
    pMode = &g_BattlePartModeTable[pActor->modelIndex];
    pAnim = &pActor->pPart->pModel->pAnims[pActor->modelIndex];
    pState->flags &= ~0x1000;
    partIndex = pActor->modelIndex;
    if ((u8)partIndex != pActor->prevPartIndex || (pActor->flags & 0x10000000) != 0) {
        pMode = &g_BattlePartModeTable[partIndex];
        pActor->prevPartIndex = partIndex;
        pActor->flags = (pActor->flags | 0x1000) & ~0x800;
        if ((pActor->flags & 0x10000000) == 0) {
            pActor->frameLimit = pActor->pPartTimings[pActor->modelIndex].frameLimit;
        }
        if (pActor->flags & 0x02000000) {
            pActor->frameLimit = 1;
            pActor->flags &= ~0x02000000;
        }
        pActor->animSpeed = (pActor->pPartTimings[pActor->modelIndex].animSpeed * pActor->speedScale) / 256;
        pAnim = &pActor->pPart->pModel->pAnims[pActor->modelIndex];
        BattleUpdatePartDrawFlags(pActor);
        BattleResetPartAnim(pAnim);
        pActor->frameAccum = 0;
        pActor->lastFrame = -1;
        pActor->flags &= ~0x10000000;
        pState->flags |= 0x1000;
        if (pMode->mode == 2) {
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
    case 0:
        if ((pActor->flags & 0x800) == 0) {
            ended = BattleStepPartAnim(pAnim, frames, pActor->frameLimit);
            stateFrameDelta = frames;
            stateFrameLimit = pActor->frameLimit;
            flags = pActor->flags;
            flags &= ~0x800;
            flags |= (ended & 1) << 11;
            pActor->flags = flags;
            if (pActor->flags & 0x800) {
                if (pMode->next == -1) {
                    pActor->flags &= ~0x1000;
                } else {
                    pActor->modelIndex = pMode->next;
                }
            }
        }
        break;
    case 1:
        pActor->flags &= ~0x1000;
        ended = BattleStepPartAnim(pAnim, frames, pActor->frameLimit);
        stateFrameDelta = frames;
        stateFrameLimit = pActor->frameLimit;
        flags = pActor->flags;
        flags &= ~0x800;
        flags |= (ended & 1) << 11;
        pActor->flags = flags;
        if (pActor->flags & 0x800) {
            pActor->flags |= 0x10000000;
            if (pMode->next != -1) {
                pActor->modelIndex = pMode->next;
            }
        }
        break;
    case 2:
        pActor->flags &= ~0x1000;
        if ((pActor->flags & 0x800) == 0) {
            ended = BattleStepPartAnim(pAnim, frames, pActor->frameLimit);
            stateFrameDelta = frames;
            stateFrameLimit = pActor->frameLimit;
            flags = pActor->flags;
            flags &= ~0x800;
            flags |= (ended & 1) << 11;
            pActor->flags = flags;
        }
        if (pActor->flags & 0x400) {
            if (pMode->next == -1) {
                pActor->flags &= ~0x1000;
            } else {
                pActor->modelIndex = pMode->next;
            }
            pActor->flags &= ~0x400;
        }
        break;
    case 3:
        if ((pActor->flags & 0x800) == 0) {
            ended = BattleStepPartAnim(pAnim, frames, pActor->frameLimit);
            stateFrameDelta = frames;
            stateFrameLimit = pActor->frameLimit;
            flags = pActor->flags;
            flags &= ~0x800;
            flags |= (ended & 1) << 11;
            pActor->flags = flags;
        }
        break;
    }
    pState->frameDelta = stateFrameDelta;
    pState->frameLimit = stateFrameLimit;
}

void BattleSetResultCode(s32 won) {
    Actor *pActor = &g_BattleActor1;
    Actor *pTarget;
    s16 gaugeMax;
    s32 highThreshold;
    s32 lowThreshold;

    if (won != 0) {
        if (BattleIsGaugeAboveFraction(pActor, 0xE0) != 0) {
            g_BattleResultCode = 2;
            return;
        }
        if (BattleIsGaugeAboveFraction(pActor, 0x10) != 0) {
            g_BattleResultCode = 1;
            return;
        }
        g_BattleResultCode = 3;
        return;
    }
    if (g_BattleActor1.message12Count == 0 && g_BattleActor1.message3Count == 0) {
        g_BattleResultCode = 0x88;
        return;
    }
    if (g_BattleActor1.message3Count == 0) {
        g_BattleResultCode = 0x82;
        return;
    }
    gaugeMax = pActor->gaugeMax;
    highThreshold = (gaugeMax * 176) / BATTLE_GAUGE_FRACTION_SCALE;
    if (highThreshold < pActor->gaugeLevelsMode1) {
        g_BattleResultCode = 0x83;
        return;
    }
    lowThreshold = (gaugeMax * 160) / BATTLE_GAUGE_FRACTION_SCALE;
    if (lowThreshold < pActor->gaugeLevelsMode2) {
        g_BattleResultCode = 0x84;
        return;
    }
    if (highThreshold < pActor->gaugeLevelsMode2 + pActor->gaugeLevelsMode1) {
        g_BattleResultCode = 0x85;
        return;
    }
    pTarget = pActor->pTarget;
    if (BattleIsGaugeAboveFraction(pTarget, 0xE0) != 0) {
        g_BattleResultCode = 0x86;
        return;
    }
    if (BattleIsGaugeAboveFraction(pTarget, 0x10) != 0) {
        g_BattleResultCode = 0x81;
        return;
    }
    g_BattleResultCode = 0x87;
}

void BattleUpdateRoundOverState(Actor *pFirst, Actor *pSecond) {
    char text[0x10];
    s32 screenMode;

    g_BattleTransitionFrames++;
    BattleSetTextCursor(0xA0, 0x64);
    if (!BattleIsGaugeAboveFraction(pFirst, 0x60) || !BattleIsGaugeAboveFraction(pSecond, 0x60)) {
        if (g_BattleIsEventBattle != 0 && !BattleCheckPositionPastMapCenter(pFirst) &&
            !BattleCheckPositionPastMapCenter(pSecond)) {
            g_BattleReinitFlag = 1;
            g_BattleReinitValue = 0xA;
            BattleStartEvent();
        }
    }
    if (g_BattleRoundOver != 0) {
        if (g_BattleRoundOverFrames++ >= 0x3D) {
            if (g_BattleResultSide == 2) {
                screenMode = 2;
            } else {
                screenMode = 4;
            }
            BattleSetScreenMode(screenMode);
            printf("gm");
            HeapAlloc(1, 0);
            printf(" fin\n");
        }
        if (g_BattleResultSide == 2) {
            BattleDrawTextCentered("DRAW GAME");
        } else {
            BattleDrawTextCentered("KNOCK OUT!!");
        }
    } else if (pFirst->flags & 0x800000) {
        if (pSecond->flags & 0x800000) {
            g_BattleRoundOver = 1;
            g_BattleInputEnabled = 0;
            g_BattleResultSide = 2;
            g_BattleBothCombatantsDownCount++;
        } else {
            u32 flags;

            g_BattleActor0.downCount++;
            g_BattleInputEnabled = 0;
            flags = pSecond->flags;
            g_BattleRoundOver = 1;
            g_BattleResultSide = 1;
            if (flags & 0x40) {
                g_BattleTextPadIndex = 0;
            } else {
                g_BattleTextPadIndex = 1;
            }
            BattleSetResultCode(0);
        }
    } else if (pSecond->flags & 0x800000) {
        g_BattleActor1.downCount++;
        g_BattleRoundOver = 1;
        g_BattleInputEnabled = 0;
        g_BattleResultSide = 0;
        g_BattleTextPadIndex = 0;
        BattleSetResultCode(1);
        if ((pSecond->flags & 0x40) && g_BattleMode != 3) {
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
        if (g_BattlePromptTimer < 0x1E) {
            if (BattleGetScreenMode() != 7 && g_BattleMode != 4) {
                BattleDrawTextCentered("FIGHT!!");
            }
            g_BattleInputEnabled = 1;
        } else if (g_BattlePromptTimer < 0x3C) {
            if (BattleGetScreenMode() != 7) {
                if (g_BattleMode == 4) {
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
            if (BattleGetScreenMode() != 7) {
                if (g_BattleMode == 4) {
                    BattleDrawTextCentered("PRACTICE");
                    if (g_BattleRubberBandEnabled != 0) {
                        BattleDrawTextCentered("");
                        BattleDrawTextCentered("RUBBER BAND MODE");
                    }
                } else {
                    Sprintf(text, "ROUND %d", g_BattleRoundNumber);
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

s32 BattleComputeScaledFieldDelta(Actor *pActor, Actor *pOther, s32 scale) {
    return (pOther->unk15EC * scale) / 32 - pActor->unk15EE;
}

s32 BattleActorDeltaUnk15E8(Actor* pActor, Actor* pOther) {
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

s32 BattleSlotQuadHitTestCircle(Actor* pQuad, s32 x, s32 z, s32 radius) {
    s32 hit;

    g_BattleHitPointX = x;
    g_BattleHitPointZ = z;
    hit = BattleSegmentHitsCircle(pQuad->vx, pQuad->vz, pQuad->position.vx, pQuad->position.vz, x, z, radius);
    if (hit) {
        hit = TRUE;
        goto done;
    }
    hit = BattleSegmentHitsCircle(pQuad->steerVx, pQuad->steerVz, pQuad->pushVx, pQuad->pushVz, x, z, radius);
    if (hit) {
        hit = TRUE;
        goto done;
    }
    hit = BattleSegmentHitsCircle(pQuad->position.vx, pQuad->position.vz, pQuad->pushVx, pQuad->pushVz, x, z, radius);
    if (hit) {
        hit = TRUE;
        goto done;
    }
    hit = BattleSegmentHitsCircle(pQuad->vx, pQuad->vz, pQuad->steerVx, pQuad->steerVz, x, z, radius) != 0;
done:
    return hit;
}

s32 BattleActorResolveHits(Actor* pActor) {
    BattleEffectSlot* pShot;
    BattleActorSlot* pHitSlot;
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
    for (i = 0; i < 8; i++) {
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
        pActor->stateFlags |= 0x20;
        amount = pShot->percent;
        hitAngle = (ratan2(pShot->velocity.vx, pShot->velocity.vz) - pActor->angle) & 0xFFF;
        if ((u32)(hitAngle - 0x601) >= 0x3FF) {
            if (pActor->flags & 4) {
                BattlePlayActorSoundPair((u8*)pActor, 0xF, &hitPos, 1);
                amount = amount / 2;
                pActor->lightAlpha = 0x80;
            } else {
                BattlePlayActorSoundPair((u8*)pActor, 0xC, &hitPos, 1);
            }
        } else {
            amount = amount * 2;
            hitType = 3;
            BattlePlayActorSoundPair((u8*)pActor, 0xC, &hitPos, 1);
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
    for (i = 0; i < 16; i++) {
        pHitSlot = &pActor->pTarget->slots[i];
        if (pHitSlot->slotFlags.byte.state != 1) {
            continue;
        }
        if (pHitSlot->slotFlags.flags & 1) {
            continue;
        }
        hit = 0;
        if (pHitSlot->slotFlags.flags & 2) {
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
                hit = BattleSlotQuadHitTestCircle((Actor*)pHitSlot, hitPos.vx, hitPos.vz, pActor->pScript->hitRadius);
            }
        }
        if (!hit) {
            continue;
        }
        pActor->pTarget->flags &= ~0x4000000;
        hitPos.vx = g_BattleHitPointX;
        hitPos.vz = g_BattleHitPointZ;
        if (pActor->flags & 4) {
            BattlePlayActorSoundPair((u8*)pActor, 0xF, &hitPos, 1);
            amount = pHitSlot->slotFlags.byte.gaugePercent >> 1;
            g_BattleEffectPos = hitPos;
            g_BattleEffectEntryCount = 4;
            pActor->lightAlpha = 0xC0;
            pActor->stateFlags |= 0x20;
        } else {
            BattlePlayActorSoundPair((u8*)pActor, *(s16*)pHitSlot->soundId, &hitPos, 1);
            BattleEffectAddSlotFromVector(&hitPos, 0);
            g_BattleEffectPos = hitPos;
            g_BattleEffectEntryCount = 0x10;
            pActor->lightAlpha = 0xFF;
            pActor->stateFlags &= ~0x20;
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

void BattleQueueMessage(Actor* p, u8 message) {
    u8 idx;

    if (p->messageQueue.count < sizeof(p->messageQueue.buf)) {
        idx = p->messageQueue.writeIdx;
        p->messageQueue.writeIdx = idx + 1;
        p->messageQueue.buf[idx & (sizeof(p->messageQueue.buf) - 1)] = message;
        p->messageQueue.count++;
    }
}

s32 BattleDequeueMessage(Actor* p) {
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

void BattleResetMessageQueue(Actor* p) {
    p->messageQueue.count = 0;
    p->messageQueue.writeIdx = 0;
    p->messageQueue.readIdx = 0;
    p->actionIndex = 0;
}

void BattlePrintMessageQueue(Actor* p) {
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

void BattleActorBeginFrame(Actor* p) {
    BattleActionData* pActionData;

    p->stepDistance = 0;
    p->hitType = 0;
    if (BattleGetScreenMode() != 7) {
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
        pActionData = p->pActionData;
        g_BattleSlotGauges[BATTLE_ACTOR_SIDE(p)].percent = (pActionData->points[p->actionIndex] * pActionData->scale) / BATTLE_PERCENT_SCALE;
    }
}

void BattleDrawFrameHud(Actor* p) {
    char buf[0x10];
    s32 y;
    s32 x;
    s32 textScale;

    y = 0xA;
    x = 0x14;
    if (p->flags & BATTLE_ACTOR_FLAG_PLAYER2) {
        x = 0xB4;
    }
    if (g_BattleMode != 4) {
        y = 0xB2;
    }
    BattleSetTextCursor(x, y);
    Sprintf(buf, "%s", g_BattleSlotGauges[BATTLE_ACTOR_SIDE(p)].value);
    if (g_BattleSlotGauges[BATTLE_ACTOR_SIDE(p)].value == g_BattleGaugeHighlightValue) {
        textScale = 0xE7;
    } else {
        textScale = 0x100;
    }
    BattleSetTextScale(textScale);
    BattleDrawTextLeft(buf);
    BattleSetTextScale(0x100);
    BattleSetTextCursor(x + 0x34, y);
    Sprintf(buf, "STR:%d", g_BattleSlotGauges[BATTLE_ACTOR_SIDE(p)].percent);
    BattleDrawTextLeft(buf);
    BattleSetTextCursor(x, y + 0x14);
    y = g_BattleSlotGauges[BATTLE_ACTOR_SIDE(p)].frameStart >> 4;
    Sprintf(buf, "FRAME:%d-%d", y, g_BattleSlotGauges[BATTLE_ACTOR_SIDE(p)].frameCurrent >> 4);
    BattleDrawTextLeft(buf);
}

/* non-void return type: as void gcc fills the beq delay slots that retail
   leaves as nop. */
short BattleActorTryBackstep(Actor* p) {
    u32 flags;

    if (g_BattleActorDistance2D >= 0x201) {
        return;
    }
    if (p->actionPhase == 4) {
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
    if ((flags & BATTLE_ACTOR_FLAGS_GRID_CELL_MASK) != 0x20000000 || (p->typeFlags & 2)) {
        BattleResetMessageQueue(p);
        BattleQueueMessage(p, 5);
    }
}

/* The spin-direction switch reads p->flags into a FRESH local and stores it only
   after the two angle updates. Written as a read-modify-write in place, or through
   the function's own `flags` local, gcc drops retail's reload of 0xD0 (4 bytes
   short) or swaps the registers of the mask and the loaded word. */
s32 BattleUpdateActorMoveInput(Actor* p) {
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
    if (flags & 0x40) {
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
        BattleQueueMessage(p, 1);
        p->message12Count++;
    }
    if (newPresses & CTRL_BTN_CIRCLE) {
        BattleQueueMessage(p, 2);
        p->message12Count++;
    }
    if (newPresses & CTRL_BTN_R1) {
        BattleQueueMessage(p, 3);
        p->message3Count++;
    }
    if (newPresses & CTRL_BTN_SQUARE) {
        BattleResetMessageQueue(p);
        BattleQueueMessage(p, 4);
    }
    if (buttons & CTRL_BTN_CROSS) {
        p->flags |= 0x8000;
    }
    if (newPresses & CTRL_BTN_CROSS) {
        BattleResetMessageQueue(p);
    }
    decayStep = p->inputDecayStep;
    if (buttons & CTRL_BTN_L1) {
        p->flags |= 2;
        BattleResetMessageQueue(p);
        p->flags |= 0x100;
        decayStep *= 4;
    } else {
        p->flags &= ~0x38;
    }
    if ((p->flags & BATTLE_ACTOR_FLAGS_GRID_CELL_MASK) == 0x60000000 && !(p->typeFlags & 4)) {
        rampStep = p->inputRampStep / 2;
    } else {
        rampStep = p->inputRampStep;
    }
    if ((p->flags & BATTLE_ACTOR_FLAGS_GRID_CELL_MASK) == 0x20000000 && (p->typeFlags & 4)) {
        rampStep = p->inputRampStep / 2;
    }
    if (p->flags & 0x100) {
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
    if ((p->flags & 0x80000) && p->distance != 0) {
        diff = __builtin_abs((moveAngle & 0xFFF) - ((ratan2(stickY - BATTLE_STICK_AXIS_CENTER, stickX - BATTLE_STICK_AXIS_CENTER) + BATTLE_ANGLE_QUARTER_TURN) & 0xFFF));
        if (diff >= 0x201) {
            p->flags |= 0x80000;
        }
    }
}

/* Non-void return type with bare returns: as void gcc fills the beq delay slots
   that retail leaves as nop. */
s32 BattleUpdateActorStatus(Actor* p) {
    if (p->flashTimer != 0) {
        p->flashTimer -= 0x10;
    }
    if (p->state == 5) {
        return;
    }
    if (p->stateTimer >= 0x15) {
        p->stateTimer = 0x14;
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
        p->actionPhase = 4;
        p->actionPhaseTimer--;
    } else if (p->actionPhase == 4) {
        p->actionPhase = 0;
    }
    if (p->knockbackTimer != 0) {
        p->knockbackTimer--;
    }
    if (p->gaugePoints != 0) {
        if (p->state & 1) {
            if ((p->flags & BATTLE_ACTOR_FLAGS_GRID_CELL_MASK) == 0x60000000) {
                if (p->typeFlags & 4) {
                    p->gaugePoints -= 8;
                } else {
                    p->gaugePoints -= 2;
                }
            } else if ((p->flags & BATTLE_ACTOR_FLAGS_GRID_CELL_MASK) == 0x20000000) {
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
    if (p->state == 4) {
        if (p->knockbackTimer == 0) {
            p->state = 0;
            p->actionPhase = 0;
        }
    } else {
        if (p->floorY - 0x30 < p->position.vy) {
            p->state &= ~2;
        }
        if (p->distance != 0) {
            p->state |= 1;
        } else {
            p->state &= ~1;
        }
    }
    if (((ActorFlagBits*)&p->flags)->animFinished) {
        switch (p->savedModelIndex) {
        case 9:
            if (p->knockbackTimer == 0) {
                ((ActorFlagBits*)&p->flags)->releaseAnim = 1;
            }
            break;
        case 0xF:
            if (p->actionPhase != 4) {
                ((ActorFlagBits*)&p->flags)->releaseAnim = 1;
            }
            break;
        case 2:
            if (p->state & 2) {
                ((ActorFlagBits*)&p->flags)->releaseAnim = 1;
            }
            break;
        }
    }
    p->gaugeValue -= p->gaugeLevel;
    p->gaugeValue -= p->damage;
    if (p->gaugeLevel != 0) {
        if (p->soundTimer == 0) {
            if (BattleGetScreenMode() != 4) {
                BattlePlaySoundEffectById(0x2D);
            }
            p->soundTimer = 0x14;
        }
        p->soundTimer--;
    } else {
        p->soundTimer = 0;
    }
    if (g_BattleIsEventBattle != 0 && BattleIsGaugeAboveFraction(p, 0x50) == 0 && (p->flags & 0x8000000)) {
        p->gaugeValue = p->gaugeMax * 0x50 / 0x100;
    }
    if (p->gaugeValue < 0) {
        p->gaugeValue = 0;
    }
    if (p->prevGaugeValue != p->gaugeValue) {
        p->prevGaugeValue = p->gaugeValue;
        p->prevGaugeWidth = p->gaugeWidth;
        p->gaugeWidth = (p->gaugeValue * 0x80 + p->gaugeMax - 1) / p->gaugeMax;
        if (p->gaugeWidth == 1) {
            p->gaugeWidth = 2;
        }
        p->flashTimer = 0xF0;
    }
    p->gaugeLevel = 0;
    p->damage = 0;
    if (g_BattleMode != 4 && p->gaugeValue == 0 && g_BattleMode != 6 && !((ActorFlagBits*)&p->flags)->knockedOut) {
        p->modelIndex = 0xD;
        p->prevPartIndex = BATTLE_PART_INDEX_NONE;
        ((ActorFlagBits*)&p->flags)->modelChange = 1;
        p->state = 5;
        p->actionPhase = 0;
        ((ActorFlagBits*)&p->flags)->releaseAnim = 1;
        p->vy -= 0x50;
        if (p->flags & 0x8000000) {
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
Actor* p;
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

void BattleActorBeginKnockback(Actor* p, s32 angle, s32 shift, s32 lift) {
    p->flags |= BATTLE_ACTOR_FLAG_MODEL_CHANGE;
    p->modelIndex = 8;
    p->prevPartIndex = BATTLE_PART_INDEX_NONE;
    p->knockbackTimer = 0x3C;
    p->knockbackReentryTimer = 0x28;
    p->stateTimer = 0x28;
    p->state = 4;
    p->actionPhase = 0;
    p->stateFlags &= ~0x10;
    p->flags &= ~0x400;
    BattleActorApplyImpulse(p, angle, shift, lift);
}

/* non-void return type, bare returns: as void gcc fills the beqz/beq delay
   slots that retail leaves as nop. */
s32 BattleUpdateControllerActuator(Actor* p, s32 duration) {
    u32 flags;

    if (BattleGetScreenMode() == 4) {
        return;
    }
    flags = p->flags;
    if (flags & BATTLE_ACTOR_FLAG_PLAYER2) {
        if (g_BattleMode != 2 && g_BattleMode != 4) {
            return;
        }
        if (!(g_BattleOptionBytes.player2Vibration & 1)) {
            return;
        }
        if (flags & 0x40) {
            return;
        }
        ControllerSetActuatorDuration(1, duration);
    } else {
        if (!(g_BattleOptionBytes.player1Vibration & 1)) {
            return;
        }
        if (flags & 0x40) {
            return;
        }
        ControllerSetActuatorDuration(0, duration);
    }
    return;
}

/* Non-void return type: as void gcc fills the beq delay slots that retail
   leaves as nop. */
short BattleActorUpdateHitReaction(Actor* p) {
    s32 targetDistance;
    s32 pushAngle;
    s32 rumbleDuration;
    s32 midHeight;
    s32 hasLift;
    u32 flags;

    rumbleDuration = 4;
    p->hitReactionFrames++;
    if (p->knockbackTimer != 0) {
        if (p->modelIndex == 9) {
            p->modelIndex = 0xC;
            p->prevPartIndex = BATTLE_PART_INDEX_NONE;
            p->flags |= BATTLE_ACTOR_FLAG_MODEL_CHANGE;
            goto done;
        }
    } else {
        flags = p->flags;
        if (flags & 4) {
            rumbleDuration = 2;
            goto done;
        }
        midHeight = (p->baseVertexPos.vy - p->edgeMidPos.vy) * 2 / 3 + p->edgeMidPos.vy;
        if (p->hitPosition.vy < midHeight) {
            if ((flags & BATTLE_ACTOR_HIT_DIR_MASK) == BATTLE_ACTOR_HIT_DIR_DOWN) {
                p->modelIndex = 7;
                p->prevPartIndex = BATTLE_PART_INDEX_NONE;
                p->flags = (p->flags | BATTLE_ACTOR_FLAG_MODEL_CHANGE) & ~BATTLE_ACTOR_HIT_DIR_MASK;
            } else {
                p->modelIndex = 6;
                p->prevPartIndex = BATTLE_PART_INDEX_NONE;
                p->flags = ((p->flags | BATTLE_ACTOR_FLAG_MODEL_CHANGE) & ~BATTLE_ACTOR_HIT_DIR_MASK) | BATTLE_ACTOR_HIT_DIR_DOWN;
            }
        } else {
            if ((flags & BATTLE_ACTOR_HIT_DIR_MASK) == BATTLE_ACTOR_HIT_DIR_UP) {
                p->modelIndex = 7;
                p->prevPartIndex = BATTLE_PART_INDEX_NONE;
                p->flags = (p->flags | BATTLE_ACTOR_FLAG_MODEL_CHANGE) & ~BATTLE_ACTOR_HIT_DIR_MASK;
            } else {
                p->modelIndex = 5;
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
    switch ((p->hitType - 1) & 7) {
    case 2:
        p->modelIndex = 6;
        p->prevPartIndex = BATTLE_PART_INDEX_NONE;
        p->flags |= BATTLE_ACTOR_FLAG_MODEL_CHANGE;
        BattleActorApplyImpulse(p, pushAngle, 0xC, 0x64);
        break;
    case 3:
        BattleActorBeginKnockback(p, pushAngle, 0xB, 0x80);
        break;
    case 1:
        hasLift = 0;
        /* fallthrough */
    default:
        if (p->knockbackReentryTimer >= 0x26 || p->hitReactionFrames >= 4) {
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

u8* BattleActorSelectActionEntry(Actor* p, s32 isTriangle) {
    s32 idx;

    idx = p->actionIndex * 2;
    if (isTriangle != 0) {
        p->actionIndex = g_BattleActionEntryIndices[idx];
    } else {
        p->actionIndex = g_BattleActionEntryCircleIndices[idx];
    }
    return p->pActionEntries + p->actionIndex * 4;
}

void BattleActorStartVertexEffects(Actor* p) {
    p->flags |= 0x80000;
}

void BattleUpdateActorState(Actor* p) {
    u8* pAction;
    s32 lunge;

    if (p->state == 5) {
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
        if (p->actionPhase != 4) {
            p->actionPhase = 0;
        }
    }
    if (p->actionPhase == 0 && p->state != 4) {
        switch (BattleDequeueMessage(p)) {
        case 1:
            if (p->actionWaitTimer == 0) {
                pAction = BattleActorSelectActionEntry(p, 1);
                goto actionEntry;
            }
            break;
        case 2:
            if (p->actionWaitTimer == 0) {
                pAction = BattleActorSelectActionEntry(p, 0);
                goto actionEntry;
            }
            break;
        actionEntry:
            if (!(p->state & 2)) {
                if (pAction[0] != 0) {
                    p->modelIndex = pAction[0] + 0x12;
                    p->prevPartIndex = BATTLE_PART_INDEX_NONE;
                    ((ActorFlagBits*)&p->flags)->modelChange = 1;
                    if (pAction[1] != 0) {
                        lunge = 1;
                    }
                    ((ActorFlagBits*)&p->flags)->actionStarted = 1;
                    p->actionPhase = 2;
                    p->pActionEntry = pAction;
                    p->gaugePercent = p->pActionData->points[p->actionIndex] * p->pActionData->scale / BATTLE_PERCENT_SCALE;
                } else {
                    p->actionWaitTimer = 0xF;
                    BattleResetMessageQueue(p);
                }
            }
            break;
        case 0:
            BattleResetMessageQueue(p);
            break;
        case 3:
            if (p->actionWaitTimer == 0 && p->pActionData->percent != 0 && p->typeId != 0x29) {
                if (p->state & 2) {
                    p->modelIndex = 4;
                    p->prevPartIndex = BATTLE_PART_INDEX_NONE;
                    ((ActorFlagBits*)&p->flags)->modelChange = 1;
                } else {
                    p->modelIndex = 3;
                    p->prevPartIndex = BATTLE_PART_INDEX_NONE;
                    ((ActorFlagBits*)&p->flags)->modelChange = 1;
                }
                lunge = 1;
                p->actionPhase = 2;
                ((ActorFlagBits*)&p->flags)->actionStarted = 1;
            }
            break;
        case 4:
            if (p->knockbackTimer != 0) {
                return;
            }
            if (!(p->state & 2)) {
                BattleEffectAddSlotFromVector(&p->edgeMidPos, 9);
                p->vy -= 0x8C;
                p->state |= 2;
                BattleActorStopSound((u8*)p, 0xA);
                BattlePlayActorSoundPair((u8*)p, 0xA, &p->edgeMidPos, 2);
            }
            break;
        case 5:
            p->modelIndex = 0xF;
            p->prevPartIndex = BATTLE_PART_INDEX_NONE;
            ((ActorFlagBits*)&p->flags)->modelChange = 1;
            BattlePlayActorSoundPair((u8*)p, 0xE, p, 2);
            p->actionPhaseTimer = 6;
            p->actionPhase = 4;
            break;
        }
    }
    p->animSpeedBonus = 0;
    ((ActorFlagBits*)&p->flags)->guarding = 0;
    switch (p->state) {
    case 0:
        p->targetAngle = 0;
        switch (p->actionPhase) {
        case 0:
            if (((ActorFlagBits*)&p->flags)->guardInput) {
                p->modelIndex = 0x11;
                if (((ActorFlagBits*)&p->flags)->guardFrames == 2) {
                    ((ActorFlagBits*)&p->flags)->guarding = 1;
                } else {
                    ((ActorFlagBits*)&p->flags)->guardFrames++;
                }
            } else {
                p->modelIndex = 0;
            }
            break;
        case 2:
            if (lunge != 0) {
                p->steerSpeed += 0x40;
            }
            break;
        case 4:
            BattleActorStartVertexEffects(p);
            break;
        }
        p->angleOffset = BattleStepAngleToward(p->angleOffset, p->targetAngle, BATTLE_ANGLE_STEP_PER_FRAME);
        break;
    case 1:
        p->animSpeedBonus = p->distance * p->speedScale / 4096;
        switch (p->actionPhase) {
        case 0:
            p->modelIndex = 1;
            break;
        case 2:
            if (lunge != 0) {
                p->steerSpeed += 0x40;
            }
            break;
        case 4:
            BattleActorStartVertexEffects(p);
            break;
        }
        p->angleOffset = BattleStepAngleToward(p->angleOffset, p->targetAngle, BATTLE_ANGLE_STEP_PER_FRAME);
        if ((p->flags & BATTLE_ACTOR_FLAGS_GRID_CELL_MASK) == 0x20000000 && !(p->typeFlags & 2)) {
            ((ActorFlagBits*)&p->flags)->dashing = 0;
        }
        break;
    case 2:
        p->distance = 0;
        p->steerSpeed = 0;
        p->targetAngle = 0;
        if (p->actionPhase == 0) {
            p->modelIndex = 2;
        }
        break;
    case 3:
        if (p->actionPhase == 0) {
            p->modelIndex = 2;
        }
        break;
    case 4:
        p->distance = 0;
        break;
    }
    p->stepDistance = p->distance * p->stepScale * p->speedScale >> 16;
    if (!(p->flags & 0x8000)) {
        p->stateFlags &= ~0x40;
    }
    if (p->flags & 0x8000) {
        if (p->actionPhase == 0 && !(p->stateFlags & 0x40) && p->stepDistance >= 0x31 && (u32)(p->state - 2) >= 2) {
            if (BattleAccumulateGaugePoints(p, 0x20, 2) != 0) {
                p->stepDistance *= 2;
                p->animSpeedBonus *= 2;
            } else {
                ((ActorFlagBits*)&p->flags)->dashing = 0;
                p->stateFlags |= 0x40;
            }
            if (g_BattleCameraLerpFrames >= 2) {
                g_BattleCameraLerpFrames = 1;
            }
        }
    }
    if (p->state == 0 || (p->stateFlags & 0x40)) {
        ((ActorFlagBits*)&p->flags)->dashing = 0;
    }
}

void BattleActorApplyCenterPosition(Actor* p) {
    p->position = p->edgeMidPos;
    p->modelIndex = 0;
    p->state = 0;
    p->actionPhase = 0;
    p->flags |= 0x2000000;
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
void BattleActorUpdateVelocity(Actor* p) {
    s32 speed;
    s32 facingTarget;
    s32 pushRetention;
    s32 gridCell;

    p->prevPosition = p->position;
    p->prevEdgeMidPos = p->edgeMidPos;
    speed = p->stepDistance;
    facingTarget = g_BattleFacingAngle;
    if (p->flags & 0x8000000) {
        facingTarget += BATTLE_ANGLE_HALF_TURN;
    }
    if (p->state == 0) {
        if (p->angleOffset != 0) {
            p->facingAngle = facingTarget;
        } else {
            p->facingAngle = BattleStepAngleToward(p->facingAngle, facingTarget, BATTLE_ANGLE_STEP_PER_FRAME);
        }
        if (g_BattleCameraLerpFrames >= 5) {
            g_BattleCameraLerpFrames = 4;
        }
    } else if (p->state == 1) {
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
    if (p->actionPhase == 4) {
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
    if (p->actionPhase == 2) {
        if ((p->flags & 1) || (p->state & 2)) {
            p->actionAngle = facingTarget;
        }
        p->angle = p->actionAngle;
        p->flags = (p->flags | 0x100) & 0xFFF7FFFF;
    } else {
        p->flags &= ~0x100;
    }
    if (p->flags & BATTLE_ACTOR_FLAG_GROUNDED) {
        p->vx = -(rcos(p->facingAngle + p->angleOffset) * speed) >> 12;
        p->vz = -(rsin(p->facingAngle + p->angleOffset) * speed) >> 12;
    } else {
        p->flags &= 0xFFF7FFFF;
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
    case 1:
        pushRetention = 0;
        break;
    case 0:
        pushRetention = 0xFF;
        break;
    case 2:
        break;
    case 3:
        pushRetention = 0;
        break;
    }
    if (p->state == 4) {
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
s32 BattleActorSelectEdgeForSegment(VECTOR* pFrom, VECTOR* pTo, Actor* pEdges, VECTOR** ppEdge) {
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
s32 BattlePushActorsApart(Actor* p, Actor* q) {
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

void BattleActorUpdateGroundMovement(Actor* p) {
    s32 tmp[4]; // unused: reproduces the original's 0x10-byte frame slot

    p->floorY = BattleGetFloorHeightAtPosition(p, 1);
    p->flags = (p->flags & ~BATTLE_ACTOR_FLAGS_GRID_CELL_MASK) |
               (((BattleGetGridCellAtPosition(p) >> 24) & 3) << 29);
    if ((p->flags & BATTLE_ACTOR_FLAGS_GRID_CELL_MASK) == BATTLE_ACTOR_FLAGS_GRID_CELL_MASK) {
        p->dustStepTimer = 15;
    }
    BattleMovePointInsideRadius(p, &p->vx, 0x3E80);
    p->flags &= ~BATTLE_ACTOR_FLAG_GROUNDED;
    if (p->floorY < p->position.vy + p->vy) {
        p->flags |= BATTLE_ACTOR_FLAG_GROUNDED;
        if (p->state == 4) {
            if (!(p->stateFlags & 0x10)) {
                BattlePlayActorSoundPair(p, 0xD, p, 2);
                BattleUpdateControllerActuator(p, 6);
            }
            p->stateFlags |= 0x10;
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

void BattleActorSetPartTransform(Actor* p) {
    p->pPart->x = p->position.vx;
    p->pPart->y = p->position.vy;
    p->pPart->z = p->position.vz;
    p->pPart->angle = p->angle;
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

void BattleActorResetForRound(Actor* p) {
    ActorPart* pPart;
    BattleModel* pRot;
    ActorScript* pScript;
    u16 facing;
    s16 speedScale;
    s32 i;

    pPart = p->pPart;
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
    pRot = pPart->pModel;
    facing = pScript->facing;
    pRot->rotation.vz = facing;
    pRot->rotation.vy = facing;
    pRot->rotation.vx = facing;
    p->inputRampStep = 0x10;
    p->inputDecayStep = 0x10;
    p->unkA8 = 0x60;
    p->gaugeValue = 0x12C;
    p->prevGaugeValue = 0x12C;
    p->gaugeMax = 0x12C;
    p->breakThresholdOffset = 0x480;
    p->flashTimer = 0xF0;
    p->angle = 0;
    p->state = 0;
    p->actionPhase = 0;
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
    for (i = 0; i < 8; i++) {
        p->effectSlots[i].active = 0;
        p->effectSlots[i].life = 0;
    }
    for (i = 0xF; i >= 0; i--) {
        p->slots[i].slotFlags.byte.state = 0;
    }
    p->unkF4 = 1;
    BattleResetMessageQueue(p);
    p->prevPartIndex = 0xFF;
    ((ActorFlagBits*)&p->flags)->modelChange = 0;
    ((ActorFlagBits*)&p->flags)->snapNextAnim = 1;
    ((ActorFlagBits*)&p->flags)->spinDir = 1;
    p->modelIndex = 0;
    p->actionPhaseTimer = 0;
    p->facingOffset = p->sideBaseAngle + 0x800;
    ((ActorStateBits*)&p->stateFlags)->prevMode = 0;
    ((ActorStateBits*)&p->stateFlags)->mode = 0;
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

void BattleActorUpdateVertexPositionsAndEffects(Actor* p) {
    ActorScript* pScript = p->pScript;
    s32 points[3][4];
    s32 side;

    BattleTransformEntryVertex(p, pScript->partIndex0, pScript->vertexIndex0, points[0]);
    BattleTransformEntryVertex(p, pScript->partIndex1, pScript->vertexIndex1, points[1]);
    p->edgeMidPos.vx = (points[0][0] + points[1][0]) / 2;
    p->edgeMidPos.vy = (points[0][1] + points[1][1]) / 2;
    p->edgeMidPos.vz = (points[0][2] + points[1][2]) / 2;

    if ((p->flags & 0x80000) && (p->flags & BATTLE_ACTOR_FLAGS_GRID_CELL_MASK) != 0x20000000 && !(p->typeFlags & 1)) {
        BattleEffectAddSlotFromVector(points[0], 9);
        BattleEffectAddSlotFromVector(points[1], 9);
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

    if ((p->flags & BATTLE_ACTOR_FLAGS_GRID_CELL_MASK) == 0x20000000) {
        BattleSpawnParticleSlots(&p->edgeMidPos, &p->prevEdgeMidPos);
    }

    if (BattleGetScreenMode() != 7 && (p->flags & BATTLE_ACTOR_FLAGS_GRID_CELL_MASK) == 0x20000000 && p->edgeMidPos.vy >= 0x81 &&
        p->prevEdgeMidPos.vy < 0x80) {
        BattlePlaySoundEffectByIdx(p, 0x3A, &p->edgeMidPos, 2);
    }

    p->prevVertex0Y = points[0][1];
    p->prevVertex1Y = points[1][1];
    BattleTransformEntryVertex(p, pScript->basePartIndex, pScript->baseVertexIndex, &p->baseVertexPos);

    p->baseVertexPos.vy -= 0x38;
    p->midPosition.vx = (p->edgeMidPos.vx + p->baseVertexPos.vx) / 2;
    p->midPosition.vz = (p->edgeMidPos.vz + p->baseVertexPos.vz) / 2;
    p->midPosition.vy = (p->edgeMidPos.vy + p->baseVertexPos.vy) / 2;

    if ((p->flags & 0x8000) && p->actionPhase == 0 && (p->state & 1)) {
        BattleEffectSetColor(&p->effectColor);
        side = BATTLE_ACTOR_SIDE(p);
        BattleEffectAddBeamSlot(side, &p->baseVertexPos, &p->edgeMidPos, side);
        if (!(p->flags & 0x10000)) {
            BattleActorStopSound(p, 8);
            BattlePlayActorSoundPair(p, 8, &p->edgeMidPos, 2);
        }
    }

    if (p->actionPhase != 4) {
        if (p->state != 1) {
            ((ActorStateBits*)&p->stateFlags)->mode = 0;
        } else {
            ((ActorStateBits*)&p->stateFlags)->mode = 1;
            if (p->flags & 0x8000) {
                ((ActorStateBits*)&p->stateFlags)->mode = 2;
            }
        }
        if (p->actionPhase == 2) {
            ((ActorStateBits*)&p->stateFlags)->mode = 3;
        }
    }

    if (((ActorStateBits*)&p->stateFlags)->mode != ((ActorStateBits*)&p->stateFlags)->prevMode) {
        switch (((ActorStateBits*)&p->stateFlags)->mode) {
        case 0:
        case 3:
            BattleActorStopSound(p, 7);
            BattleActorStopSound(p, 9);
            break;
        case 1:
            BattlePlayActorSoundPair(p, 7, p, 2);
            BattleActorStopSound(p, 9);
            break;
        case 2:
            BattlePlayActorSoundPair(p, 9, &p->edgeMidPos, 2);
            BattleActorStopSound(p, 7);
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
void BattleOrbitCameraAroundCombatants(Actor* p1, Actor* p2) {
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
    BattleMovePointInsideRadius(&g_BattleCameraPos, &posB, 0x3A00);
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
    g_BattleMotionSpeedScale = 0x100;
    g_BattleOptionBytes.player2ComControlled = 0;
    g_BattleOptionBytes.frameRateLevel = 0;
    g_BattleOptionBytes.aiBehaviorLevel = 0;
    g_BattleOptionBytes.motionSpeedScale = 0x100;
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
    g_BattleResultSide = 0;
    g_BattlePromptTimer = BATTLE_PROMPT_TIMER_DEFAULT;
    g_BattleTransitionFrames = 0;
    g_BattleEffectEntryCount = 0;
    BattleClearTextSpriteEntries();
    g_BattleResultCode = 0;
    BattleInitSoundSlots();
    BattleResetEvent();
    g_BattleInputEnabled = 0;
    D_800928F0 = 0;
    g_BattleReinitFlag = 0;
    g_BattleReinitValue = 0;
    g_BattleFrameSkipCountdown = 0;
    g_BattleRoundNumber++;
    SystemStringReset(g_BattleMessageWindow);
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

void BattleActorRecordReplayFlags(Actor* p) {
    *(u16*)&p->pState->frameLimit = (*(u16*)&p->pState->frameLimit & 0xFEFF) | ((p->flags << 6) & 0x100);
    p->pState->flags = (p->pState->flags & 0xDFFF) | ((p->flags >> 2) & 0x2000);
    p->pState->flags = (p->pState->flags & 0xBFFF) | ((p->flags >> 5) & 0x4000);
}

void BattleActorLoadReplayFlags(Actor* p) {
    u32 dustBit;
    u32 signBit = 0x80000000; // a literal here gives `sll 17; srl 31`, retail has `sll 17; slti 0`
    u32 masked;

    p->flags = (p->flags & ~4) | ((*(u16*)&p->pState->frameLimit >> 6) & 4);
    p->flags = (p->flags & 0xFFFF7FFF) | ((p->pState->flags << 2) & 0x8000);
    masked = p->flags & 0xFFF7FFFF;
    dustBit = ((p->pState->flags << 17) & signBit) != 0;
    p->flags = masked | (dustBit << 19);
}

void BattleResetRoundOverFrames(void) {
    g_BattleRoundOverFrames = 0;
}

// The battle's frame update for the combatant pair: frame skipping, the state-slot pair, the
// gauge/animation refresh, the input pass and the ground, edge and effect updates.
void BattleUpdateFight(Actor* p1, Actor* p2) {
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
                    (ControllerGetType(1) == 0 && g_BattleMode == 2)) {
                    if ((g_C1ButtonStateNewlyPressed & CTRL_BTN_START) || ControllerGetType(0) == 0) {
                        g_BattleTextPadIndex = 0;
                    } else if (p2->flags & 0x40) {
                        // Leaves the pad index alone and skips the facing update below.
                        goto skipFacing;
                    } else {
                        g_BattleTextPadIndex = 1;
                    }
                    if (g_BattleIsEventBattle == 0) {
                        if (g_BattleMode == 4) {
                            BattleStartTextScreen(2);
                        } else {
                            BattleStartTextScreen(1);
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
        if (g_BattleMode == 4) {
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
        BattleEffectQueueLineByType(&p1->midPosition, &p2->midPosition, 0x13);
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
void BattleUpdateReplay(Actor* p1, Actor* p2) {
    BattleActorState* pSlot1;
    BattleActorState* pSlot2;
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
        p1->pNextState->flags |= 0x1000;
        p2->pNextState->flags |= 0x1000;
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
            BattleSetScreenMode(8);
        }
        buttons = g_C2ButtonState;
    } else {
        if (g_C1ButtonStateNewlyPressed & CTRL_BTN_CIRCLE) {
            BattleSetScreenMode(8);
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
        BattleEffectQueueLineByType(&p1->midPosition, &p2->midPosition, 0x13);
    }
    if (g_BattleTransitionCountdown == BATTLE_TRANSITION_COUNTDOWN_MAX) {
        BattleRandomizeCameraSpin();
    }
    if (g_BattleTransitionCountdown == 0) {
        BattleSetScreenMode(8);
    }
    g_BattleTransitionCountdown--;
}

void BattleActorSetVictoryAnim(Actor* p) {
    g_BattleMotionSpeedScale = 0x100;
    if (g_BattleTransitionCountdown < BATTLE_TRANSITION_MODEL_SWITCH_COUNTDOWN) {
        p->animSpeed = 0x10;
        p->animSpeedBonus = 0;
        p->modelIndex = 0x10;
        p->flags |= 0x400;
    } else {
        p->animSpeed = 0x10;
        p->animSpeedBonus = 0;
        p->modelIndex = 0;
        p->flags |= 0x400;
    }
}

void BattleActorSetDefeatAnim(Actor* p) {
    g_BattleMotionSpeedScale = 0x100;
    p->animSpeed = 0x10;
    p->animSpeedBonus = 0;
    p->modelIndex = 9;
    p->flags |= 0x2000400;
}

// Loads the script's camera offsets and puts the camera at a random angle round the actor.
void BattleInitCameraAroundActor(Actor* p) {
    ActorScript* pScript = p->pScript;
    s32 angle;
    s32 y;

    g_BattleCameraRigAngleOffset = pScript->cameraAngleOffset;
    g_BattleCameraRigTargetYOffset = pScript->cameraTargetYOffset;
    g_BattleCameraRigYOffset = pScript->cameraYOffset;
    g_BattleCameraRigRadius = pScript->cameraRadius;
    SetGeomScreen(0x200);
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
    BattleActorScriptView* pWinnerScript;
    s32 variantValue;

    BattleClearSpriteTables();
    BattleEffectClearEntrySlots(g_BattleEffect);
    BattleEffectClearSlots();
    BattleClearTextSpriteEntries();
    BattleInitSoundSlots();
    pWinnerScript = (g_BattleResultSide != 0) ? g_pBattleActor0Script : g_pBattleActor1Script;
    if (pWinnerScript->flags != 0) {
        g_BattleScratchVariantTag = 1;
        variantValue = 0x10;
    } else {
        g_BattleScratchVariantTag = 2;
        variantValue = -1;
    }
    g_BattleScratchVariantValue = variantValue;
    g_BattleActor1.position.vy = 0x100;
    g_BattleActor0.position.vy = 0x100;
    g_BattleActor1.prevPosition.vy = 0x100;
    g_BattleActor0.prevPosition.vy = 0x100;
}

// Places the battle camera on the actor's midpoint, at the orbit the tuner's
// offsets give, then closes the last stretch two units a frame until the camera
// is within 0x200 of the actor.  While the debug display flag is up the d-pad and
// the shoulder buttons move the orbit offsets and print all four of them.
void BattleUpdateCameraPosition(Actor* p) {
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
    g_BattleTransitionCountdown = 150;
    g_BattleMotionSpeedScale = 0x100;
    SetGeomScreen(0x200);
    g_BattleActor1.position = g_BattleSavedPositions[0];
    g_BattleActor0.position = g_BattleSavedPositions[1];
    g_BattleActor1.edgeMidPos = g_BattleSavedPositions[2];
    g_BattleActor0.edgeMidPos = g_BattleSavedPositions[3];
    g_BattleActor1.prevEdgeMidPos = g_BattleActor1.edgeMidPos;
    g_BattleActor0.prevEdgeMidPos = g_BattleActor0.edgeMidPos;
    g_BattleActor1.prevPosition = g_BattleActor1.position;
    g_BattleActor0.prevPosition = g_BattleActor0.position;
    if (g_BattleResultSide == 0) {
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
void BattleUpdateResultScreen(Actor* p1, Actor* p2) {
    char buf[0x40];
    u16 buttons;
    s32 floorY;

    if (g_BattleTransitionCountdown == BATTLE_TRANSITION_PASS_START) {
        BattleResetResultScene();
    }
    p1->flags &= ~0x40;
    p2->flags &= ~0x40;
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
        BattleSetScreenMode(2);
    }

    g_BattleTransitionCountdown--;
    if (g_BattleTransitionCountdown == -1) {
        if (g_BattleCameraDebugEnabled == 0 || g_BattleMode == 3) {
            BattleSetScreenMode(2);
        } else {
            p1->flags |= 0x2000000;
            g_BattleTransitionCountdown = BATTLE_TRANSITION_PASS_START;
            p2->flags |= 0x2000000;
        }
    }
    BattleSetTextCursor(0xA0, 0xA0);

    switch (g_BattleResultSide) {
    case 0:
        BattleUpdateCameraPosition(p1);
        switch (g_BattleMode) {
        case 1:
            BattleDrawTextCentered("YOU WERE VICTORIOUS");
            break;
        case 2:
            BattleDrawTextCentered("1PLAYER VICTORY");
            break;
        case 3:
            BattleDrawTextCentered("COM1 VICTORY");
            break;
        }
        break;
    case 1:
        BattleUpdateCameraPosition(p2);
        switch (g_BattleMode) {
        case 1:
            BattleDrawTextCentered("YOU WERE DEFEATED");
            Sprintf(buf, "     BY %s", g_BattleResultRecords[p2->typeId].pName);
            BattleDrawTextCentered(buf);
            break;
        case 2:
            BattleDrawTextCentered("2PLAYER VICTORY");
            break;
        case 3:
            BattleDrawTextCentered(g_StrBattleResultCom2Victory);
            break;
        }
        break;
    case 2:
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
    if (p1->flags & 0x800000) {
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

void BattleActorInitModelState(Actor* p, u8 modelIndex) {
    p->pState = (BattleActorState*)((u8*)p + 0x9CC);
    p->animSpeed = 0x10;
    p->modelIndex = modelIndex;
    p->animSpeedBonus = 0;
    g_BattleMotionSpeedScale = 0x100;
    BattleActorUpdateAnimation(p);
    BattleActorRunModelScript(p, p->animFrame, p->animFrameStep);
}
