#ifndef _XENO_BATTLING_ACTOR_H
#define _XENO_BATTLING_ACTOR_H

#include "common.h"
#include "psyq/libgte.h"
#include "psyq/libgpu.h"
#include "battling/model.h"
#include "battling/work.h"

// The two flag words of a combatant (g_BattleActor0/g_BattleActor1): `flags` at +0xD0 and
// `stateFlags` at +0xD4, as masks and as bitfields. A copy between fields and most constant field
// writes only compile to retail's code when written as bitfield assignments.

// The entries of g_BattlePartModeTable (values of modelIndex) whose mode and
// next part are rewritten at run time: the event fade's and the victory pose.
#define BATTLE_PART_INDEX_EVENT 10
#define BATTLE_PART_INDEX_VICTORY 16
// The other values of modelIndex, by what picks them.
#define BATTLE_PART_INDEX_STAND 0
#define BATTLE_PART_INDEX_MOVE 1
#define BATTLE_PART_INDEX_AIRBORNE 2
#define BATTLE_PART_INDEX_SHOT 3 // the message 3 action on the ground
#define BATTLE_PART_INDEX_SHOT_AIRBORNE 4
#define BATTLE_PART_INDEX_HIT_UP 5 // the hit reaction for BATTLE_ACTOR_HIT_DIR_UP
#define BATTLE_PART_INDEX_HIT_DOWN 6 // and the one for BATTLE_ACTOR_HIT_DIR_DOWN
#define BATTLE_PART_INDEX_HIT_REPEAT 7 // the alternate for a second hit in one direction
#define BATTLE_PART_INDEX_KNOCKBACK 8
#define BATTLE_PART_INDEX_LYING 9 // follows KNOCKBACK and lasts while knockbackTimer runs
#define BATTLE_PART_INDEX_LYING_HIT 12 // a hit while LYING
#define BATTLE_PART_INDEX_KNOCKED_OUT 13
#define BATTLE_PART_INDEX_BACKSTEP 15
#define BATTLE_PART_INDEX_GUARD 17
#define BATTLE_PART_INDEX_ACTION_BASE 18 // plus BattleActionSlot.modelOffset
// flags bit 0: an action started this frame.
#define BATTLE_ACTOR_FLAG_ACTION_STARTED 0x1
// flags bit 1: guard is held (L1).
#define BATTLE_ACTOR_FLAG_GUARD_INPUT 0x2
// flags bit 2: the guard is up; hits are weakened.
#define BATTLE_ACTOR_FLAG_GUARDING 0x4
// flags bits 3-5: frames the guard has been held, the guardFrames bitfield.
#define BATTLE_ACTOR_FLAG_GUARD_FRAMES_MASK 0x38
// flags bit 6: the computer plays this actor.
#define BATTLE_ACTOR_FLAG_COM 0x40
// flags bit 8: the directions do not move the actor (guarding or in an action).
#define BATTLE_ACTOR_FLAG_MOVE_LOCKED 0x100
// flags bit 10: a held part animation may go on to the next one.
#define BATTLE_ACTOR_FLAG_RELEASE_ANIM 0x400
// flags bit 11: the part animation reached its end.
#define BATTLE_ACTOR_FLAG_ANIM_FINISHED 0x800
// flags bit 12: a new modelIndex was picked.
#define BATTLE_ACTOR_FLAG_MODEL_CHANGE 0x1000
// flags bit 15: the dash button (CROSS) is held.
#define BATTLE_ACTOR_FLAG_DASHING 0x8000
// flags bit 16: dashing as of the previous frame.
#define BATTLE_ACTOR_FLAG_PREV_DASHING 0x10000
// flags bit 17: the camera spin direction this actor's facing is already turned for,
// compared with g_BattleCameraSpinDirection and set from it (BattleUpdateActorMoveInput).
#define BATTLE_ACTOR_FLAG_SPIN_DIR 0x20000
// flags bit 18: the floor carries the actor this frame. BattleActorUpdateGroundMovement clears it
// and sets it again when the floor stops the fall; the walk velocity and its push damping
// only apply while it is set, and message 5 needs both actors on the ground.
#define BATTLE_ACTOR_FLAG_GROUNDED 0x40000
// flags bit 19: the actor's swept points spawn effects.
#define BATTLE_ACTOR_FLAG_SPAWNING_VERTEX_EFFECTS 0x80000
// flags bits 20-22: the direction of the actor's hit reaction. BattleActorUpdateHitReaction
// sets DOWN or UP as it picks the reaction model for the height of hitPosition, and clears the
// field instead when that direction is already set, so repeated hits alternate two models.
#define BATTLE_ACTOR_HIT_DIR_MASK 0x700000
#define BATTLE_ACTOR_HIT_DIR_DOWN 0x100000
#define BATTLE_ACTOR_HIT_DIR_UP 0x200000
// Both direction bits at once: what BattleUpdateActorStatus leaves in the field once
// hitReactionTimer has run out.
#define BATTLE_ACTOR_HIT_DIR_STOP 0x300000
// flags bit 23: the actor is out of gauge.
#define BATTLE_ACTOR_FLAG_KNOCKED_OUT 0x800000
// flags bit 24: BattleUpdateActorMoveInput keeps it set while the input direction points into
// the half-turn window behind the actor's facing; BattleActorTryBackstep refuses
// while it is set.
#define BATTLE_ACTOR_FLAG_FACING_AWAY 0x1000000
// flags bit 25: the next part animation starts with a frame limit of 1.
#define BATTLE_ACTOR_FLAG_SNAP_NEXT_ANIM 0x2000000
// flags bit 26: the attack script entry running can hit.
#define BATTLE_ACTOR_FLAG_ATTACK_ACTIVE 0x4000000
// flags bit 27: the actor is on the second player's side, so it drives gauge record 1,
// Player 2's vibration flag and the right-hand HUD column.
#define BATTLE_ACTOR_FLAG_PLAYER2 0x8000000
// The same bit as an index into the per-side tables.
#define BATTLE_ACTOR_SIDE(p) (((p)->flags >> 27) & 1)
// flags bit 28: the part animation restarts, keeping its frame limit.
#define BATTLE_ACTOR_FLAG_RESTART_ANIM 0x10000000
// flags bits 29-30: the grid cell type BattleGetGridCellAtPosition reports for the actor's
// position, shifted in every frame by BattleActorUpdateGroundMovement.
#define BATTLE_ACTOR_FLAGS_GRID_CELL_MASK 0x60000000
// The two cell types the code treats apart, and the same in the flags field. SPLASH slows the
// actor, stops the dash and the backstep and throws up light blue drops; DUST raises dust.
#define BATTLE_GRID_CELL_SPLASH 1
#define BATTLE_GRID_CELL_DUST 3
#define BATTLE_ACTOR_FLAGS_GRID_CELL_SPLASH 0x20000000
#define BATTLE_ACTOR_FLAGS_GRID_CELL_DUST 0x60000000

// BattlingActor.typeFlags, set from typeId by BattleInitActor.
#define BATTLE_ACTOR_TYPE_FLAG_NO_VERTEX_EFFECTS 0x1
#define BATTLE_ACTOR_TYPE_FLAG_IGNORES_SPLASH 0x2 // dashes and backsteps in a SPLASH cell
// Keeps full speed on DUST at four times the gauge drain, and is slowed on SPLASH instead.
#define BATTLE_ACTOR_TYPE_FLAG_DUST_AT_FULL_SPEED 0x4

// BattlingActor.stateFlags, besides the two mode fields.
#define BATTLE_ACTOR_STATE_KNOCKBACK_LANDED 0x10
#define BATTLE_ACTOR_STATE_EFFECT_COLOR 0x20 // actor state: its light takes its target's effect colour
#define BATTLE_ACTOR_STATE_DASH_EXHAUSTED 0x40

// The mode field of stateFlags: what the actor's looping sound and effects follow.
#define BATTLE_ACTOR_MODE_STILL 0
#define BATTLE_ACTOR_MODE_MOVE 1
#define BATTLE_ACTOR_MODE_DASH 2
#define BATTLE_ACTOR_MODE_ACTION 3

// BattlingActor.state: MOVING and AIRBORNE are bits, the last two are set on their own.
#define BATTLE_ACTOR_STATE_STILL 0
#define BATTLE_ACTOR_STATE_MOVING 1
#define BATTLE_ACTOR_STATE_AIRBORNE 2
#define BATTLE_ACTOR_STATE_KNOCKBACK 4
#define BATTLE_ACTOR_STATE_KNOCKED_OUT 5

// BattlingActor.actionPhase.
#define BATTLE_ACTION_PHASE_NONE 0
#define BATTLE_ACTION_PHASE_ACTION 2
#define BATTLE_ACTION_PHASE_BACKSTEP 4

// The messages BattleQueueMessage takes; BattleDequeueMessage returns NONE from an empty queue.
#define BATTLE_MESSAGE_NONE 0
#define BATTLE_MESSAGE_ATTACK_TRIANGLE 1
#define BATTLE_MESSAGE_ATTACK_CIRCLE 2
#define BATTLE_MESSAGE_SHOT 3 // R1
#define BATTLE_MESSAGE_JUMP 4 // SQUARE
#define BATTLE_MESSAGE_BACKSTEP 5

// Indices into BattlingActor.pSoundTable (BattlePlayActorSoundPair, BattleActorStopSound).
#define BATTLE_ACTOR_SOUND_MOVE 7
#define BATTLE_ACTOR_SOUND_DASH_START 8
#define BATTLE_ACTOR_SOUND_DASH 9
#define BATTLE_ACTOR_SOUND_JUMP 10
#define BATTLE_ACTOR_SOUND_HIT 12
#define BATTLE_ACTOR_SOUND_LAND 13
#define BATTLE_ACTOR_SOUND_BACKSTEP 14
#define BATTLE_ACTOR_SOUND_GUARD 15

// What BattlePlayActorSoundPair's and BattlePlaySoundEffectByIdx's position mode asks for.
#define BATTLE_SOUND_POSITION_UNPLACED 0 // full volume, centred
#define BATTLE_SOUND_POSITION_FIXED 1    // placed where the position was at the start
#define BATTLE_SOUND_POSITION_FOLLOW 2   // placed by the position pointer, every frame

// BattlingActor.animSpeed for one frame of animation a frame.
#define BATTLE_ANIM_SPEED_NORMAL 16
// An unsigned stick axis reads this at rest; subtracting it gives a signed deflection.
#define BATTLE_STICK_AXIS_CENTER 0x80

// gaugePoints fills up to this.
#define BATTLE_GAUGE_FULL 0x1000
// The gauge a round starts with.
#define BATTLE_GAUGE_VALUE_MAX 300
// Denominator of a 0..255 gauge fraction.
#define BATTLE_GAUGE_FRACTION_SCALE 255

#define BATTLE_HIT_SLOT_COUNT 16
#define BATTLE_EFFECT_SLOT_COUNT 8
// BattleHitSlotFlags.byte.flags
#define BATTLE_HIT_SLOT_NEW 0x1 // written into a free slot this frame: not tested yet
#define BATTLE_HIT_SLOT_POINT 0x2 // both ends of the edge are one point
// BattleHitSlotFlags.byte.state; BattleCommitSlotStates ages them each frame.
#define BATTLE_HIT_SLOT_FREE 0
#define BATTLE_HIT_SLOT_PREVIOUS 1 // written by the last script frame: it can hit
#define BATTLE_HIT_SLOT_WRITTEN 2

typedef struct {
    u32 actionStarted : 1;
    u32 guardInput : 1;
    u32 guarding : 1;
    u32 guardFrames : 3;
    u32 comControlled : 1;
    u32 : 3;
    u32 releaseAnim : 1;
    u32 animFinished : 1;
    u32 modelChange : 1;
    u32 : 2;
    u32 dashing : 1;
    u32 prevDashing : 1; // dashing as of the previous frame
    u32 spinDir : 1;
    u32 grounded : 1;
    u32 spawningVertexEffects : 1;
    u32 hitDir : 3;
    u32 knockedOut : 1;
    u32 facingAway : 1;
    u32 snapNextAnim : 1;
    u32 attackActive : 1;
    u32 side : 1;
    u32 : 1;
    u32 gridCell : 2;
} ActorFlagBits;

typedef struct {
    u32 mode : 2;
    u32 prevMode : 2; // mode as of the previous frame; a change restarts the mode's effects and sound
    u32 knockbackLanded : 1;
    u32 litByAttacker : 1;
    u32 dashExhausted : 1;
} ActorStateBits;

// One action an actor can take, a row of its model block's action table.
typedef struct {
    /* 0x0 */ u8 modelOffset; // the animation is 0x12 + this; 0: no such action
    /* 0x1 */ u8 lunge;
    /* 0x2 */ u8 drawTrail;
    /* 0x3 */ u8 flags;
} BattleActionSlot; // Size: 0x4

#define BATTLE_ACTION_SLOT_COUNT 14

// What a fighter's actions do, one row per fighter type (g_BattleFighterActionRows).
typedef struct {
    /* 0x00 */ s16 scale; // the percentage actionPercents are scaled by
    /* 0x02 */ u8 unk2[0x2];
    /* 0x04 */ s16 requiredProgress; // the fighter is offered once g_GameState.fieldScriptMemory[0] reaches it
    /* 0x06 */ u8 actionChances[4]; // copied into the BattleWork by BattleLoadWorkActionChances
    /* 0x0A */ u8 actionPercents[BATTLE_ACTION_SLOT_COUNT]; // gauge percent action n + 1 takes; 0: not available
    // The percent of the message 3 action, whose hits are effect slots; message 3 only swaps in
    // its model while this is non-zero.
    /* 0x18 */ u8 percent;
    /* 0x19 */ u8 unk19[0x7];
} BattleActionRow; // Size: 0x20

extern BattleActionRow* g_BattleFighterActionRows;

typedef struct {
    /* 0x0 */ u8 frameLimit;
    /* 0x1 */ u8 animSpeed;
} BattlePartTiming; // Size: 0x2

// The head of the script block of an actor's model block. One s16 script offset per model index
// follows it (BattlingActor.pModelScriptOffsets).
typedef struct {
    /* 0x00 */ u8 basePartIndex;
    /* 0x01 */ u8 partIndex0;
    /* 0x02 */ u8 partIndex1;
    /* 0x03 */ u8 radius;
    /* 0x04 */ s16 vertexIndex0;
    /* 0x06 */ s16 vertexIndex1;
    /* 0x08 */ s16 baseVertexIndex;
    /* 0x0A */ u8 unkA[0x2];
    /* 0x0C */ u16 speedScale; // 8.8, copied into the actor's speedScale and baseSpeedScale
    /* 0x0E */ u8 hiddenPartCount;
    /* 0x0F */ u8 stepScale;
    /* 0x10 */ u8 effectColorR;
    /* 0x11 */ u8 effectColorG;
    /* 0x12 */ u8 effectColorB;
    /* 0x13 */ u8 hitRadius; // of the hit tests in BattleActorResolveHits
    // The result screen's view of the actor: BattleInitRenderScene copies these into the
    // g_BattleRender* globals.
    /* 0x14 */ s16 renderAngleX;
    /* 0x16 */ s16 renderAngleYStep;
    /* 0x18 */ s16 renderOffsetY;
    /* 0x1A */ s16 renderOffsetZ;
    /* 0x1C */ s16 renderModelScale;
    /* 0x1E */ u16 renderAngleY;
    /* 0x20 */ u16 modelScale; // BattleModel.scale during a round
    /* 0x22 */ u8 unk22[0x2];
    // The actor's camera rig: BattleInitCameraAroundActor copies these into the
    // g_BattleCameraRig* globals, which BattleUpdateCameraPosition feeds to rcos/rsin to orbit the
    // camera around the actor.
    /* 0x24 */ s16 cameraAngleOffset;
    /* 0x26 */ s16 cameraYOffset;
    // The camera's look-at height: BattleUpdateCameraPosition subtracts it from the actor's y.
    /* 0x28 */ s16 cameraTargetYOffset;
    /* 0x2A */ s16 cameraRadius;
    // Tested for zero to pick the scratch slot in BattleResetResultScene.
    /* 0x2C */ s16 flags;
    /* 0x2E */ u8 unk2E[0x2];
    /* 0x30 */ s32 hiddenPartIndicesOffset; // from the start of this block
} BattleActorScript; // Size: 0x34

// One archive entry of a fighter: BattleRelocateBlockPointers rebases its pointers, which are
// stored against the address in pSelf.
typedef struct BattleModelBlock {
    /* 0x00 */ struct BattlePartSet* pPartList;
    /* 0x04 */ u8* pModelData; // the 0x38-byte ModelPart records the part descriptors index
    /* 0x08 */ struct BattleScriptTable* pAnimScripts;
    /* 0x0C */ u8* pTimImage; // a TIM, uploaded to the tpage and clut BattleSetTpageAndClut set
    /* 0x10 */ BattleActorScript* pScript;
    /* 0x14 */ BattlePartTiming* pPartTimings;
    /* 0x18 */ BattleActionSlot* pActions;
    /* 0x1C */ struct BattleModelBlock* pSelf;
    /* 0x20 */ u8* pImage; // a 256-colour clut, then the 4bpp images BattleInitActor uploads
    /* 0x24 */ u8* unk24;
} BattleModelBlock; // Size: 0x28

// The ring buffer of pending battle messages (32 entries): writeIdx advances on
// a push, readIdx on a pop, and count holds the number queued.
typedef struct {
    /* 0x00 */ u8 buf[0x20];
    /* 0x20 */ u8 writeIdx;
    /* 0x21 */ u8 readIdx;
    /* 0x22 */ u8 count;
} BattleMessageQueue; // Size: 0x23

// A projectile the message 3 action launches (BattleSpawnEffectSlot).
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

typedef union {
    /* 0x0 */ u32 flags;
    struct {
        /* 0x0 */ u8 flags;
        /* 0x1 */ u8 state;
        /* 0x2 */ u8 actionId;
        /* 0x3 */ u8 gaugePercent;
    } byte;
} BattleHitSlotFlags; // Size: 0x4

// The edge an attack script entry sweeps through the air, between two model vertices, this frame
// and the last (BattleActorProcessScriptAttack). The target tests the swept quad for a hit.
typedef struct {
    /* 0x00 */ VECTOR pos;
    /* 0x10 */ VECTOR prevPos;
    /* 0x20 */ VECTOR endPos;
    /* 0x30 */ VECTOR prevEndPos;
    /* 0x40 */ s16 soundId;
    /* 0x42 */ u8 unk42;
    /* 0x43 */ u8 partIndex;
    /* 0x44 */ BattleHitSlotFlags slotFlags;
    /* 0x48 */ u8 updatedFrame;
    /* 0x4C */ s32 key;
    /* 0x50 */ BattleActionSlot* pActionEntry;
} BattleHitSlot; // Size: 0x54

// One frame of an actor as a replay plays it back: BattlingActor.pState and pNextState point at the
// two records g_BattleStateSlotIndex selects.
typedef struct {
    /* 0x0 */ s16 x;
    /* 0x2 */ s16 y;
    /* 0x4 */ s16 z;
    /* 0x6 */ s16 angle : 12;
    /* 0x7 */ s16 modelChange : 1; // the animation restarts
    /* 0x7 */ s16 dashing : 1;
    /* 0x7 */ s16 spawningVertexEffects : 1;
    /* 0x7 */ s16 shotFired : 1; // the message 3 attack launched its effect slot
    /* 0x8 */ u8 index;
    /* 0x9 */ u8 frameDelta;
    /* 0xA */ u8 frameLimit;
    /* 0xB */ s16 guarding : 1;
} BattleReplayFrame; // Size: 0xC

// Seven halfwords BattleActorResetUnk15D8 sets for a round (0x100, 0, 0x10, 0, 0, 0x30, 0x30);
// nothing reads them.
typedef struct {
    /* 0x0 */ s16 unk0;
    /* 0x2 */ s16 unk2;
    /* 0x4 */ s16 unk4;
    /* 0x6 */ s16 unk6;
    /* 0x8 */ s16 unk8;
    /* 0xA */ s16 unkA;
    /* 0xC */ s16 unkC;
} UnkStruct1; // Size: 0xE

typedef struct BattlingActor {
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
    // The root node of the actor's model: BattleActorSetPartTransform copies the actor's
    // position and angle into it every frame.
    /* 0x005C */ BattleModelNode* pModelNode;
    // The node BattleInitActor creates as pModelNode's parent: its local matrix is the camera's.
    /* 0x0060 */ BattleModelNode* pObject;
    /* 0x0064 */ u8 pad64[0x8];
    /* 0x006C */ VECTOR prevPosition;
    // The part timing table indexed by partIndex: a frame limit and a per-frame
    // step per part, from the actor's model block (BattleInitActor).
    /* 0x007C */ BattlePartTiming* pPartTimings;
    /* 0x0080 */ BattleActionSlot* pActions;
    /* 0x0084 */ BattleActionSlot* pActionEntry; // the action in progress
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
    /* 0x00D8 */ struct BattlingActor* pTarget;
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
    /* 0x0104 */ BattleHitSlot slots[BATTLE_HIT_SLOT_COUNT];
    /* 0x0644 */ s32 gaugePercent;
    /* 0x0648 */ s32 facingAngle;
    /* 0x064C */ BattleEffectSlot effectSlots[BATTLE_EFFECT_SLOT_COUNT];
    /* 0x086C */ u8 pad86C[0x88];
    // The distance from the actor to the nearest active effect slot and that slot,
    // recorded every frame by BattleActorUpdateEffectSlots (0x10000 when none is active); the state
    // handlers read the target's distance to tell whether it stands in an effect.
    /* 0x08F4 */ s32 nearestEffectDistance;
    /* 0x08F8 */ BattleEffectSlot* pNearestEffect;
    /* 0x08FC */ BattleActorScript* pScript;
    // One script offset per model index, the table right after the header: the part
    // animation BattleActorRunModelScript indexes it with modelIndex to find the model's entry
    // list in pScript.
    /* 0x0900 */ s16* pModelScriptOffsets;
    // The model nodes BattleUpdatePartDrawFlags hides, one byte each, from the script block.
    /* 0x0904 */ u8* pHiddenPartIndices;
    /* 0x0908 */ u8 hiddenPartCount;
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
    // The enabled actions whose action slot has flags set, and the others (BattleInitActor).
    /* 0x0911 */ u8 flaggedActionCount;
    /* 0x0912 */ u8 unflaggedActionCount;
    /* 0x0913 */ u8 pad913;
    // Counts down after an action entry was rejected; while it runs the queue is
    // flushed each frame and no action is entered.
    /* 0x0914 */ s16 actionWaitTimer;
    // Set to 0x28 with stateTimer when a knockback begins (BattleActorBeginKnockback) and
    // advanced by the same step as stateTimer in BattleActorResolveHits, but decremented
    // per frame instead: while it reads >= 0x26 another hit knocks the actor back again
    // (BattleActorUpdateHitReaction).
    /* 0x0916 */ s16 knockbackReentryTimer;
    // The actor's stage-light intensity, set when a hit lands on the actor and drained
    // 0x18 a frame by BattleFadeActorLights.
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
    // The last 256 frames of the actor, a ring g_BattleStateSlotIndex walks.
    /* 0x09CC */ BattleReplayFrame stateSlots[256];
    /* 0x15CC */ BattleReplayFrame* pState;
    // The record after pState's.
    /* 0x15D0 */ BattleReplayFrame* pNextState;
    // The effect tint, copied from the script block's +0x10..+0x12 by BattleInitActor
    // (handed to BattleEffectSetColor).
    /* 0x15D4 */ CVECTOR effectColor;
    /* 0x15D8 */ UnkStruct1 unk15D8;
    /* 0x15E6 */ u8 pad15E6[0x2];
    /* 0x15E8 */ s16 unk15E8;
    /* 0x15EA */ s16 unk15EA;
    // Read by BattleComputeScaledFieldDelta.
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
    /* 0x15FC */ BattleWork* pWork;
    /* 0x1600 */ BattleActionRow* pActionRow;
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
    // The sound table BattleSetActorSoundTable picks by typeId, indexed by
    // sound id.
    /* 0x1664 */ u8* pSoundTable;
    // Bumped by BattleActorResolveHits for every frame in which a hit lands on the actor;
    // the round reset clears it (BattleWork.savedHitsTaken is compared with it).
    /* 0x1668 */ s16 hitsTaken;
} BattlingActor; // Size: 0x166C

extern BattlingActor g_BattleActor0;
extern BattlingActor g_BattleActor1;

extern void *BattleAllocLineSlot(s32 *pStart, s32 *pEnd, s32 colorMask);
extern s32 BattleCheckPositionPastMapCenter(VECTOR* pPos);
extern void BattleDrawActorShadow(BattlingActor *pActor, u_long *pOt, MATRIX *pMatrix);
extern void BattleDrawEffectImage(u8* pOt, s32 shadeLevel, s32 drawTile);
extern void BattleEffectSetMatrix(u8 *pOt, MATRIX *pMatrix);
extern void BattleInitSoundSlots(void);
extern void BattleQueueGaugeBarPrims(u8* pOt, POLY_F4* pBase, s32 value, s32 isFlipped);
extern void BattleQueueGaugePrims(BattlingActor *pActor0, BattlingActor *pActor1);
extern void BattleQueueMessage(BattlingActor* p, u8 message);
extern BattleModelBlock *BattleRelocateBlockPointers(BattleModelBlock *pData);
extern s32 BattleVectorDistance(s32 *pFrom, s32 *pTo);
extern s32 BattleVectorDistance2D(s32 *pFrom, s32 *pTo);
extern s32 BattleVectorLength(s32 *pVector);
extern s32 BattleVectorLength2D(s32 *pVector);

extern void BattleUpdateActorApproach(BattlingActor* pActor, s16 targetAngle, s16 maxDistance);

/* BattleEffectSlot.mode: what changes over the slot's life. */
#define BATTLE_EFFECT_MODE_FIXED 0
#define BATTLE_EFFECT_MODE_GROW 1
#define BATTLE_EFFECT_MODE_HOMING 2
#define BATTLE_EFFECT_MODE_STRAIGHT 3

extern void BattleEnterWorkState1(BattlingActor* pActor);
extern void BattleEnterWorkState2(BattlingActor* pActor, s32 unused);
extern void BattleEnterWorkState3(BattlingActor* pActor, s32 unused);

extern short BattleActorTryBackstep(BattlingActor* p);

extern void BattleQueueRandomMessages(BattlingActor* pActor);

#endif
