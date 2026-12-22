#include "common.h"
#include "psyq/libgte.h"
#include "system/controller.h"

// flags bit 18: cleared at the top of every movement update and set when the floor
// stops the actor's fall, i.e. the actor stands on the ground this frame (misc3
// gates its walking velocity on it).
#define BATTLE_ACTOR_FLAG_GROUNDED 0x40000
// flags bits 29-30: the grid cell type BattleGetGridCellAtPosition reports for the
// actor's position, shifted in every frame by BattleActorUpdateGroundMovement.
#define BATTLE_ACTOR_FLAGS_GRID_CELL_MASK 0x60000000
// g_BattleElapsedFrames stops counting here.
#define BATTLE_ELAPSED_FRAMES_MAX 179999
// The fall speed at which a landing in state 4 bounces back instead of stopping.
#define BATTLE_ACTOR_BOUNCE_VY_MIN 0x40
// The pair is only pushed apart while they are this close: farther apart and the
// edges cannot overlap (BattlePushActorsApart reads it as g_BattleActorDistance2D too).
#define BATTLE_ACTOR_SEPARATION_RANGE_MAX 768
// A quarter of the 12-bit angle rcos/rsin/ratan2 work in: the base facing each side
// starts at (misc3's BATTLE_ANGLE_HALF_TURN is the half turn of the same space).
#define BATTLE_ANGLE_QUARTER_TURN 0x400
// g_BattleTransitionCountdown is a byte countdown, so BattleSaveActorVectors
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
// The countdown value a transition pass starts at: BattleUpdateCombatantPairTransition
// resets the scratch state on it, and re-arms to it once the countdown reaches -1.
#define BATTLE_TRANSITION_PASS_START 149
// Below this countdown an actor draws the alternate model (index 0x10) instead of model 0.
#define BATTLE_TRANSITION_MODEL_SWITCH_COUNTDOWN 120
// g_BattleStageLightIndex steps through its sequence over this many rounds.
#define BATTLE_STAGE_LIGHT_ROUND_CYCLE 5
// g_BattlePromptTimer is armed to this at the round reset.
#define BATTLE_PROMPT_TIMER_DEFAULT 90

extern s32 g_BattleMotionSpeedScale;
extern s32 g_BattleBothCombatantsDownCount;
extern s32 g_BattleElapsedFrames;
extern s32 g_BattleRoundNumber;
extern s16 g_BattleCombatant1DownCount;
extern s16 g_BattleCombatant0DownCount;
extern s16 g_BattleMotionSpeedScaleOption;
extern u8 g_BattleTextPadIndex;
extern u8 g_BattleFrameRateLevel;
extern u8 g_BattlePlayer1ComControlled;
extern u8 g_BattlePlayer2ComControlled;
extern u8 g_BattleMotionSpeedLevel;
extern u8 g_BattleAiBehaviorLevel;
typedef struct {
    /* 0x00 */ u8 pad00[0x2C];
    // Tested for zero to pick the scratch slot in BattleResetScratchState.
    /* 0x2C */ s16 flags;
} UnkA884; // Size: unknown

extern s32 g_BattleRoundOverFrames;
extern s32 g_BattleCameraRigAngleOffset;
extern s32 g_BattleCameraRigTargetYOffset;
extern s32 g_BattleCameraRigYOffset;
extern s32 g_BattleCameraRigRadius;
extern s32 g_BattleTransitionCountdown;
extern s32 g_BattleActorDistance2D;
extern s32 g_BattleResultSide;
extern s32 g_BattleCameraTarget;
extern u8* g_BattleEffect;
extern UnkA884* D_8009790C;
extern UnkA884* D_80099028;
extern u8 g_BattleScratchVariantTag;
extern u8 g_BattleScratchVariantValue;
extern s32 g_BattleSceneOriginYMirror;
extern s32 g_BattleSceneOriginY;
extern s32 D_8009879C;
extern s32 D_80097080;
extern s32 g_BattleCameraTargetY;
extern s32 g_BattleCameraTargetZ;
extern s32 g_BattleCameraPos;
extern s32 g_BattleCameraPosY;
extern s32 g_BattleCameraPosZ;
extern u8 g_BattleStateSlotIndex;
extern s32 g_BattleSavedPositions;
extern s32 D_80092A38;
extern s32 D_80092A44;
extern s32 D_80092A48;
extern s32 D_80092A54;
extern s32 D_80092A58;
extern s32 D_80092A64;
extern s32 D_80092A68;
extern s32 D_80099068;
extern s32 D_8009794C;
extern s32 D_80099088;
extern s32 D_8009796C;
extern s32 D_80098798;
extern s32 D_8009707C;
extern s16 D_800987F8;
extern s16 D_800970DC;
extern u8 g_BattleCameraSpinDirection;
extern u8 g_BattleStageLightIndex;
extern u8 g_BattleInputEnabled;
extern u8 D_800928F0;
extern u8 g_BattleReinitFlag;
extern u8 g_BattleReinitValue;
extern u8 g_BattleFrameSkipCountdown;
extern u8 g_BattleTransitionFlag;
extern u8 g_BattleCameraLerpFrames;
extern u8 g_BattleOptionOn;
extern u8 g_BattleFacingUpdateEnabled;
extern s32 g_BattleDrawFlags;
extern s32 g_BattleMode;
extern char g_StrBattleReplay[];
extern u8 g_BattleResultCode;
extern s32 g_BattleCameraAngleStep;
extern s32 g_BattleRoundOver;
extern s32 g_BattlePromptTimer;
extern s32 g_BattleTransitionFrames;
extern s32 g_BattleEffectEntryCount;

extern void BattleEffectInitContext(void);
extern s32 rand(void);
extern void BattleClearSpriteTables();
extern void BattleEffectClearEntrySlots();
extern void BattleEffectClearSlots();
extern void BattleClearTextSpriteEntries();
extern void BattleInitSoundSlots();
extern void func_80074BA4();
extern void func_80078F00();
extern void BattleRandomizeCameraPosition(void);
extern void BattleEffectSetSpawnTimer();
extern void BattleClearInitFlag(void);
extern void SystemStringReset();
extern u8 g_BattleMessageWindow[];
extern void func_80074678();
extern void BattleTransformEntryVertex();
extern void BattleEffectSetColor();
extern s32 func_8007CD44();
extern void BattleEffectAddSlotFromVector();
extern void BattleSpawnSpriteEntries();
extern void func_8007DC74();
extern s32 BattleGetFloorHeightAtPosition();
extern u32 BattleGetGridCellAtPosition();
extern void BattleMovePointInsideRadius();
extern void BattleUpdateControllerActuator();
extern s32 BattleGetScreenMode();
extern void BattleApplyOptionWord(void);
extern void BattleEffectCreateWork(void);
extern void BattlePlayActorSoundPair();
extern void BattlePlaySoundEffectByIdx();
extern void func_8008ED6C();

// A 32-bit component vector; the actor's motion and edge fields are this wide.
typedef struct {
    /* 0x0 */ s32 x;
    /* 0x4 */ s32 y;
    /* 0x8 */ s32 z;
    /* 0xC */ s32 w;
} Vec4; // Size: 0x10

typedef struct ActorScript ActorScript;
typedef struct ActorPart ActorPart;
typedef struct Actor Actor;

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
    // The script's step scale, copied to the actor's 0x15F0 by func_80078F00.
    /* 0xF */ u8 stepScale;
    /* 0x10 */ u8 pad10[0x10];
    /* 0x20 */ u16 facing;
    /* 0x22 */ u8 pad22[0x2];
    // The actor's camera rig: func_8007A768 copies these into g_BattleCameraRigAngleOffset..92674,
    // which BattleUpdateCameraPosition feeds to rcos/rsin to orbit the camera around the actor.
    /* 0x24 */ s16 cameraAngleOffset;
    /* 0x26 */ s16 cameraYOffset;
    // The camera's look-at height: BattleUpdateCameraPosition subtracts it from the actor's y.
    /* 0x28 */ s16 cameraTargetYOffset;
    /* 0x2A */ s16 cameraRadius;
}; // Size: unknown

// One 0xC-byte record of the state-slot array at 0x9CC: p->pState and
// p->pNextState point at the two records g_BattleStateSlotIndex selects, one per
// actor.  The two 16-bit words the flag helpers read-modify-write are its 0x6 and
// 0xA fields; BattleUpdateCombatantPair sets the bytes at 0x9 and 0xA with the 0x1000 flag.
typedef struct {
    /* 0x0 */ u8 pad00[0x6];
    /* 0x6 */ u16 flags;
    /* 0x8 */ u8 pad08[0x1];
    /* 0x9 */ u8 unk9;
    /* 0xA */ u8 unkA;
    /* 0xB */ u8 unkB;
} ActorStateSlot; // Size: 0xC

// Actor pointer at 0x15CC, aimed at the actor's own 0x9CC.

// The rotation block p->pPart->pRotation points at; the reset copies the script's
// facing word into all three of its components.
typedef struct {
    /* 0x00 */ u8 pad00[0x10];
    /* 0x10 */ SVECTOR rotation;
} ActorPartRot; // Size: 0x18

// Layout recovered from the offsets this unit touches; only those are known.
struct ActorPart {
    /* 0x00 */ u8 pad00[0x4];
    /* 0x04 */ ActorPartRot* pRotation;
    /* 0x08 */ u8 pad08[0x2C];
    /* 0x34 */ s32 x;
    /* 0x38 */ s32 y;
    /* 0x3C */ s32 z;
    /* 0x40 */ u8 pad40[0x6];
    // The actor's angle, copied in every frame by BattleActorSetPartTransform.
    /* 0x46 */ s16 angle;
}; // Size: unknown

// One of the actor's sixteen 0x54-byte model records; the reset clears the byte
// at the end of every one of them.
typedef struct {
    /* 0x00 */ u8 pad00[0x51];
    /* 0x51 */ u8 unk51;
    /* 0x52 */ u8 pad52[0x2];
} ActorModelRecord; // Size: 0x54

// One of the eight 0x44-byte slot records at 0x64C (src/battling/main/misc2
// walks the same array); the reset clears its in-use byte and its life.
typedef struct {
    /* 0x00 */ u8 pad00[0x30];
    /* 0x30 */ u8 inUse;
    /* 0x31 */ u8 pad31[0xF];
    /* 0x40 */ s16 life;
    /* 0x42 */ u8 pad42[0x2];
} ActorSlotRecord; // Size: 0x44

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

// One 0x14-byte record per battle slot, the same table src/battling/main/misc3
// reads; the reset clears everything but the pointer and the gauge byte.
typedef struct {
    /* 0x0 */ u32 value;
    /* 0x4 */ u8 percent;
    /* 0x5 */ u8 pad5[0x3];
    // Last frame's value; a change restamps frameStart (misc2 func_800740E4).
    /* 0x8 */ u32 prevValue;
    // The two 12.4 animation frames misc3's HUD draws as FRAME:%d-%d.
    /* 0xC */ u32 frameStart;
    /* 0x10 */ u32 frameCurrent;
} BattleSlotReset; // Size: 0x14

extern BattleSlotReset g_BattleSlotGauges[];

extern u32 D_8006FC74[];
// The two bytes D_8009264C carries; the reset points the actor's 0x84 slot at it
// and sets the flag, which retail reaches by its own name 0x8009264E.
extern u8 D_8009264C[];
extern u8 D_8009264E;

extern void BattleResetMessageQueue(Actor* p);
extern void BattleActorResetUnk15D8(UnkStruct1* p);
extern void BattleInitSemiTransQuadPacket(Actor* p);
extern void BattleInitActorWork(Actor* p);

struct Actor {
    /* 0x000 */ s32 x;
    /* 0x004 */ s32 y;
    /* 0x008 */ s32 z;
    /* 0x00C */ u8 pad0C[0x4];
    /* 0x010 */ s32 vx;
    /* 0x014 */ s32 vy;
    /* 0x018 */ s32 vz;
    /* 0x01C */ u8 pad1C[0x4];
    /* 0x020 */ s32 pushVx;
    /* 0x024 */ s32 pushVy;
    /* 0x028 */ s32 pushVz;
    /* 0x02C */ u8 pad2C[0x1C];
    // Cleared together with the round's message queues while g_BattleRoundOver is up.
    /* 0x048 */ s32 unk48;
    /* 0x04C */ u8 modelIndex;
    /* 0x04D */ u8 pad4D;
    /* 0x04E */ u8 prevPartIndex;
    // Per-frame part animation advance in 1/16-frame units; src/battling/main/misc2
    // (func_80074BA4) recomputes it from the part's timing table, the reset sets 0x10.
    /* 0x04F */ u8 animSpeed;
    /* 0x050 */ u8 pad50[0x2];
    /* 0x052 */ u8 animSpeedBonus;
    /* 0x053 */ u8 pad53;
    // Added to the script's camera angle and fed to rcos/rsin (BattleUpdateCameraPosition).
    /* 0x054 */ s32 angle;
    /* 0x058 */ u8 pad58[0x4];
    /* 0x05C */ ActorPart* pPart;
    /* 0x060 */ u8 pad60[0xC];
    // The position x,y,z,pad copied here before the frame's movement
    // (BattleUpdateCombatantPair); BattlePushActorsApart takes the angle between two of them.
    /* 0x06C */ Vec4 prevPosition;
    /* 0x07C */ u8 pad7C[0x8];
    /* 0x084 */ u8* pActionEntry;
    /* 0x088 */ u8 pad88[0x10];
    /* 0x098 */ s32 stepForward;
    /* 0x09C */ s32 stepBack;
    /* 0x0A0 */ u8 padA0[0x8];
    /* 0x0A8 */ s32 unkA8;
    /* 0x0AC */ u8 padAC[0x4];
    /* 0x0B0 */ s32 floorY;
    /* 0x0B4 */ s16 gaugeValue;
    /* 0x0B6 */ s16 gaugePoints;
    /* 0x0B8 */ s16 prevGaugeValue;
    /* 0x0BA */ s16 gaugeLevel;
    /* 0x0BC */ s16 gaugeMax;
    /* 0x0BE */ s16 breakThresholdOffset;
    /* 0x0C0 */ u8 gaugeWidth;
    /* 0x0C1 */ u8 prevGaugeWidth;
    // Frames of hit flash left, drained 0x10 at a time (src/battling/main/misc3).
    /* 0x0C2 */ u8 flashTimer;
    /* 0x0C3 */ u8 actionPhaseTimer;
    /* 0x0C4 */ u8 state;
    /* 0x0C5 */ u8 actionPhase;
    /* 0x0C6 */ u8 prevState;
    /* 0x0C7 */ u8 padC7;
    // Frames left in the current step; the same field misc3 counts down per frame.
    /* 0x0C8 */ s16 moveEndTimer;
    /* 0x0CA */ s16 moveTimer;
    // The actor's 12-bit base facing for its side: the round reset sets 0x400 for
    // one combatant and -0x400 for the other (misc3's sideBaseAngle).
    /* 0x0CC */ s16 sideBaseAngle;
    // Offset added to every facing this actor computes; derived from sideBaseAngle
    // by BattleUpdateActorMoveInput and set to sideBaseAngle + 0x800 by the reset below.
    /* 0x0CE */ s16 facingOffset;
    /* 0x0D0 */ u32 flags;
    /* 0x0D4 */ u32 stateFlags;
    /* 0x0D8 */ u8 padD8[0x10];
    /* 0x0E8 */ s32 stateTimer;
    /* 0x0EC */ u8 padEC[0x8];
    /* 0x0F4 */ s32 unkF4;
    /* 0x0F8 */ ActorModelRecord unkF8[16];
    /* 0x638 */ u8 pad638[0x14];
    /* 0x64C */ ActorSlotRecord effectSlots[8];
    /* 0x86C */ u8 pad86C[0x90];
    /* 0x8FC */ ActorScript* pScript;
    /* 0x900 */ u8 pad900[0x9];
    // Selects the record g_BattleResultRecords holds that the result screen prints.
    /* 0x909 */ u8 unk909;
    // Bits set per actor type (func_80084C88 stores one per typeId); func_8007920C
    // tests bit 0 before spawning the ground effect, misc3 bits 1 and 2.
    /* 0x90A */ u8 typeFlags;
    /* 0x90B */ u8 timer;
    /* 0x90C */ u8 pad90C[0x4];
    // Frames left before the gauge sound repeats (misc3 BattleUpdateSlotGaugeDisplay).
    /* 0x910 */ u8 soundTimer;
    /* 0x911 */ u8 pad911[0x3];
    // Counts down after an action entry was rejected; while it runs no action is
    // entered (src/battling/main/misc3).
    /* 0x914 */ s16 actionWaitTimer;
    // Frames the current move keeps being re-entered; the round reset clears it
    // (misc3 sets 0x28 when a move begins and decrements it per frame).
    /* 0x916 */ s16 moveReentryTimer;
    /* 0x918 */ u8 pad918[0x14];
    // Two world points whose y words bound the actor vertically; BattlePushActorsApart
    // compares them with the other actor's before pushing the two apart.
    /* 0x92C */ Vec4 baseVertexPos;
    /* 0x93C */ Vec4 edgeMidPos;
    // Mean of the two points above, word for word (func_8007920C); BattleUpdateCameraPosition
    // copies all four words out as the actor's draw position.
    /* 0x94C */ Vec4 midPosition;
    // The 0x93C block as it was before this frame's update: BattleUpdateCombatantPair copies
    // it here, and func_8007920C compares its .y with the new one.
    /* 0x95C */ Vec4 prevEdgeMidPos;
    // Last frame's y of the vertexIndex0 and vertexIndex1 vertices, compared
    // with a 6-unit tolerance in func_8007920C.
    /* 0x96C */ s16 prevVertex1Y;
    /* 0x96E */ s16 prevVertex0Y;
    // Gauge damage applied by this frame's update, then cleared (misc3 BattleUpdateActorStatus).
    /* 0x970 */ s32 gaugeDamage;
    /* 0x974 */ u8 pad974[0x24];
    /* 0x998 */ s16 animFrame;
    /* 0x99A */ s16 animFrameStep;
    /* 0x99C */ u8 pad99C[0x27];
    /* 0x9C3 */ u8 actionIndex;
    /* 0x9C4 */ u8 pad9C4[0x8];
    // One record per state the actor can be put in; g_BattleStateSlotIndex walks it
    // a record at a time as the battle advances.
    /* 0x9CC */ ActorStateSlot stateSlots[256];
    /* 0x15CC */ ActorStateSlot* pState;
    // The record after pState's, the one BattleUpdateCombatantPair sets up for the next state.
    /* 0x15D0 */ ActorStateSlot* pNextState;
    // The colour the effects this actor spawns are tinted with: func_8007920C
    // passes it to BattleEffectSetColor, which takes a Color4.
    /* 0x15D4 */ CVECTOR effectColor;
    /* 0x15D8 */ UnkStruct1 unk15D8;
    /* 0x15E6 */ u8 pad15E6[0xA];
    /* 0x15F0 */ s16 stepScale;
    // 0x15F4 times the battle-wide g_BattleMotionSpeedScale: the scale the
    // per-frame step and part animation actually use (set by misc3
    // BattleUpdateSlotGaugeDisplay).
    /* 0x15F2 */ s16 speedScale;
    // The actor's own scale, copied from the script byte at 0xC.
    /* 0x15F4 */ s16 baseSpeedScale;
    /* 0x15F6 */ s16 unk15F6;
    /* 0x15F8 */ s16 unk15F8;
    /* 0x15FA */ u8 pad15FA[0x5A];
    // Gauge levels this actor accumulated in each of the two categories; the
    // battle result code compares them with fractions of gaugeMax
    // (misc2 BattleAccumulateGaugePoints, BattleSetResultCode).
    /* 0x1654 */ s32 gaugeLevelsMode1;
    /* 0x1658 */ s32 gaugeLevelsMode2;
    // Counters BattleUpdateActorMoveInput bumps as it queues messages: message12Count for each
    // message 1 or 2, message3Count for each message 3.
    /* 0x165C */ s32 message3Count;
    /* 0x1660 */ s32 message12Count;
    /* 0x1664 */ u8 pad1664[0x4];
    // Moves committed for this actor; the round reset below clears it (misc18
    // reads it as its moveCount).
    /* 0x1668 */ s16 moveCount;
}; // Size: unknown

extern Actor g_BattleActor1;
extern Actor g_BattleActor0;

extern s32 BattleActorSelectEdgeForSegment(Vec4* pFrom, Vec4* pTo, Actor* pEdges, Vec4** ppEdge);

// Pushes two actors apart along the perpendicular of the segment between their
// previous positions when their vertical spans meet, sharing the push between them
// by the length of their velocity vectors.  Gives up while the pair is farther
// apart than BATTLE_ACTOR_SEPARATION_RANGE_MAX.
s32 BattlePushActorsApart(Actor* p, Actor* q) {
    s32 tmp[4]; // unused: reproduces the original's 0x10-byte frame slot
    Vec4 edge1;
    Vec4 edge2;
    Vec4 mid;
    Vec4 perp;
    Vec4* pEdge1;
    Vec4* pEdge2;
    Vec4* pPrev;
    s32 radiusP;
    s32 radiusQ;
    s32 radiusSum;
    s32 dist;
    s32 dist0; // reused: holds the first edge distance, then the push angle
    s32 dist2;
    s32 lenP;
    s32 lenQ;
    s32 lenSum;

    if (g_BattleActorDistance2D > BATTLE_ACTOR_SEPARATION_RANGE_MAX) {
        return;
    }
    if ((p->edgeMidPos.y < q->baseVertexPos.y && q->edgeMidPos.y < p->edgeMidPos.y) ||
        (q->baseVertexPos.y < p->baseVertexPos.y && p->baseVertexPos.y < q->edgeMidPos.y) ||
        (q->edgeMidPos.y < p->baseVertexPos.y && p->edgeMidPos.y < q->edgeMidPos.y) ||
        (p->baseVertexPos.y < q->baseVertexPos.y && q->baseVertexPos.y < p->edgeMidPos.y)) {
        mid.x = (p->prevPosition.x + q->prevPosition.x) / 2;
        mid.z = (p->prevPosition.z + q->prevPosition.z) / 2;
        perp.z = (q->prevPosition.x - p->prevPosition.x) + mid.z;
        perp.x = (p->prevPosition.z - q->prevPosition.z) + mid.x;
        radiusP = p->pScript->radius;
        radiusQ = q->pScript->radius;
        BattleActorSelectEdgeForSegment(&mid, &perp, p, &pEdge1);
        BattleActorSelectEdgeForSegment(&mid, &perp, q, &pEdge2);
        edge1 = *pEdge1;
        edge2 = *pEdge2;
        edge1.x -= p->prevPosition.x;
        edge1.y -= p->prevPosition.y;
        edge1.z -= p->prevPosition.z;
        edge2.x -= q->prevPosition.x;
        edge2.y -= q->prevPosition.y;
        edge2.z -= q->prevPosition.z;
        edge1.x += p->x;
        edge1.y += p->y;
        edge1.z += p->z;
        edge2.x += q->x;
        edge2.y += q->y;
        edge2.z += q->z;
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
            dist0 = ratan2(p->prevPosition.x - q->prevPosition.x, p->prevPosition.z - q->prevPosition.z);
            lenP = BattleVectorLength2D(&p->vx);
            lenQ = BattleVectorLength2D(&q->vx);
            lenSum = lenP + lenQ;
            if (lenSum == 0) {
                lenQ = 1;
                lenP = 1;
                lenSum = 2;
            }
            lenP = ((lenP * dist) << 8) / lenSum;
            lenQ = ((lenQ * dist) << 8) / lenSum;
            p->x += (rcos(dist0) * lenQ) >> 20;
            p->z += (rsin(dist0) * lenQ) >> 20;
            q->x -= (rcos(dist0) * lenP) >> 20;
            q->z -= (rsin(dist0) * lenP) >> 20;
        }
    }
}

void BattleActorUpdateGroundMovement(Actor* p) {
    s32 tmp[4]; // unused: reproduces the original's 0x10-byte frame slot

    p->floorY = BattleGetFloorHeightAtPosition(p, 1);
    p->flags = (p->flags & ~BATTLE_ACTOR_FLAGS_GRID_CELL_MASK) |
               (((BattleGetGridCellAtPosition(p) >> 24) & 3) << 29);
    if ((p->flags & BATTLE_ACTOR_FLAGS_GRID_CELL_MASK) == BATTLE_ACTOR_FLAGS_GRID_CELL_MASK) {
        p->timer = 15;
    }
    BattleMovePointInsideRadius(p, &p->vx, 0x3E80);
    p->flags &= ~BATTLE_ACTOR_FLAG_GROUNDED;
    if (p->floorY < p->y + p->vy) {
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
        p->y = p->floorY;
    }
    p->x += p->vx;
    p->y += p->vy;
    p->z += p->vz;
}

void BattleActorSetPartTransform(Actor* p) {
    p->pPart->x = p->x;
    p->pPart->y = p->y;
    p->pPart->z = p->z;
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

// Parked at 98.71% (780 bytes, 195 insns, both retail's). Residual: retail reloads flags for the
// 0xFF7FFFFF mask right after the first flags store ('lw v0,208' before 'addiu/sh') and stores
// stateFlags before flags; ours does the reload three instructions later and swaps the stores.
// The gauge stores differ from retail only in relocation names. No match from statement order,
// or from mixing bitfield and mask spellings of the flag updates (the bitfields that matched
// func_8007920C).
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battling/nonmatchings/main/misc4", func_80078F00);
#else
void func_80078F00(Actor* p) {
    ActorPart* pPart;
    ActorPartRot* pRot;
    ActorScript* pScript;
    u16 face;
    s16 speed;
    u32 stateFlags;
    u32 clearMask;
    s32 i;

    pPart = p->pPart;
    pScript = p->pScript;
    p->z = 0;
    p->y = 0;
    p->x = 0;
    p->vz = 0;
    p->vy = 0;
    p->vx = 0;
    p->pushVz = 0;
    p->pushVy = 0;
    p->pushVx = 0;
    pRot = pPart->pRotation;
    face = pScript->facing;
    pRot->rotation.vz = face;
    pRot->rotation.vy = face;
    pRot->rotation.vx = face;
    p->stepForward = 0x10;
    p->stepBack = 0x10;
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
    p->gaugeDamage = 0;
    p->actionIndex = 0;
    p->stateTimer = 0;
    p->moveReentryTimer = 0;
    p->moveEndTimer = 0;
    p->moveTimer = 0;
    for (i = 0; i < 8; i++) {
        p->effectSlots[i].inUse = 0;
        p->effectSlots[i].life = 0;
    }
    for (i = 0xF; i >= 0; i--) {
        p->unkF8[i].unk51 = 0;
    }
    p->unkF4 = 1;
    BattleResetMessageQueue(p);
    p->prevPartIndex = 0xFF;
    stateFlags = p->stateFlags & ~0xC;
    clearMask = 0xFF7FFFFF;
    p->modelIndex = 0;
    p->actionPhaseTimer = 0;
    p->flags = (p->flags & ~0x1000) | 0x2000000;
    p->flags |= 0x20000;
    p->facingOffset = p->sideBaseAngle + 0x800;
    do {
    } while (0);
    p->flags &= clearMask;
    stateFlags &= ~3;
    p->stateFlags = stateFlags;
    p->stepScale = pScript->stepScale;
    speed = pScript->speedScale;
    p->unk15F6 = 0x100;
    p->unk15F8 = 0;
    p->gaugeLevelsMode1 = 0;
    p->gaugeLevelsMode2 = 0;
    p->message3Count = 0;
    p->message12Count = 0;
    p->timer = 0;
    p->flags &= ~4;
    p->flags &= ~2;
    p->flags &= ~0x38;
    p->baseSpeedScale = speed;
    p->speedScale = speed;
    p->stateFlags &= ~0x10;
    p->pActionEntry = D_8009264C;
    D_8009264E = 1;
    do {
    } while (0);
    g_BattleSlotGauges[(p->flags >> 27) & 1].value = (u32)D_8006FC74;
    g_BattleSlotGauges[(p->flags >> 27) & 1].prevValue = 0;
    g_BattleSlotGauges[(p->flags >> 27) & 1].percent = 0;
    g_BattleSlotGauges[(p->flags >> 27) & 1].frameStart = 0;
    g_BattleSlotGauges[(p->flags >> 27) & 1].frameCurrent = 0;
    BattleInitActorWork(p);
    BattleActorResetUnk15D8(&p->unk15D8);
    BattleInitSemiTransQuadPacket(p);
    p->actionWaitTimer = 0;
    p->moveCount = 0;
    p->stateFlags &= ~0x40;
}
#endif










// Bitfield views of Actor's flags and stateFlags words. The copies of one field into another
// below only compile to retail's code when written as bitfield assignments.
typedef struct {
    u32 : 15;
    u32 bit15 : 1;
    // bit15 as of the previous frame.
    u32 prevBit15 : 1;
} ActorFlagBits;

typedef struct {
    u32 mode : 2;
    // mode as of the previous frame; a change restarts the mode's effects and sound.
    u32 prevMode : 2;
} ActorStateBits;

void func_8007920C(Actor* p) {
    ActorScript* pScript = p->pScript;
    s32 pos[3][4];
    s32 flag;

    BattleTransformEntryVertex(p, pScript->partIndex0, pScript->vertexIndex0, pos[0]);
    BattleTransformEntryVertex(p, pScript->partIndex1, pScript->vertexIndex1, pos[1]);
    p->edgeMidPos.x = (pos[0][0] + pos[1][0]) / 2;
    p->edgeMidPos.y = (pos[0][1] + pos[1][1]) / 2;
    p->edgeMidPos.z = (pos[0][2] + pos[1][2]) / 2;

    if ((p->flags & 0x80000) && (p->flags & 0x60000000) != 0x20000000 && !(p->typeFlags & 1)) {
        BattleEffectAddSlotFromVector(pos[0], 9);
        BattleEffectAddSlotFromVector(pos[1], 9);
    }

    if (p->timer != 0) {
        if (pos[0][1] + 0x40 > p->floorY - 0x20) {
            if (p->prevVertex0Y + 6 < pos[0][1]) {
                BattleSpawnSpriteEntries(pos[0], 0x20);
            }
        }
        if (pos[1][1] + 0x40 > p->floorY - 0x20) {
            if (p->prevVertex1Y + 6 < pos[1][1]) {
                BattleSpawnSpriteEntries(pos[1], 0x20);
            }
        }
        p->timer--;
    }

    if ((p->flags & 0x60000000) == 0x20000000) {
        func_8007DC74(&p->edgeMidPos, &p->prevEdgeMidPos);
    }

    if (BattleGetScreenMode() != 7 && (p->flags & 0x60000000) == 0x20000000 && p->edgeMidPos.y >= 0x81 &&
        p->prevEdgeMidPos.y < 0x80) {
        BattlePlaySoundEffectByIdx(p, 0x3A, &p->edgeMidPos, 2);
    }

    p->prevVertex0Y = pos[0][1];
    p->prevVertex1Y = pos[1][1];
    BattleTransformEntryVertex(p, pScript->basePartIndex, pScript->baseVertexIndex, &p->baseVertexPos);

    p->baseVertexPos.y -= 0x38;
    p->midPosition.x = (p->edgeMidPos.x + p->baseVertexPos.x) / 2;
    p->midPosition.z = (p->edgeMidPos.z + p->baseVertexPos.z) / 2;
    p->midPosition.y = (p->edgeMidPos.y + p->baseVertexPos.y) / 2;

    if ((p->flags & 0x8000) && p->actionPhase == 0 && (p->state & 1)) {
        BattleEffectSetColor(&p->effectColor);
        flag = (p->flags >> 27) & 1;
        func_8007CD44(flag, &p->baseVertexPos, &p->edgeMidPos, flag);
        if (!(p->flags & 0x10000)) {
            func_8008ED6C(p, 8);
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
            func_8008ED6C(p, 7);
            func_8008ED6C(p, 9);
            break;
        case 1:
            BattlePlayActorSoundPair(p, 7, p, 2);
            func_8008ED6C(p, 9);
            break;
        case 2:
            BattlePlayActorSoundPair(p, 9, &p->edgeMidPos, 2);
            func_8008ED6C(p, 7);
            break;
        }
    }

    ((ActorFlagBits*)&p->flags)->prevBit15 = ((ActorFlagBits*)&p->flags)->bit15;
    p->prevState = p->state;
    ((ActorStateBits*)&p->stateFlags)->prevMode = ((ActorStateBits*)&p->stateFlags)->mode;
}









extern u8 g_BattleInitDone;
extern s32 g_BattleFacingAngle;
// The camera target's and the camera position's x words, declared a second time as
// arrays: taking the address of a scalar folds back to the symbol at every use, while
// an array decays to a value, which is what makes cc1 hold `&g_BattleCameraTarget` in
// a callee-saved register across the rcos/rsin calls as retail does.
extern s32 g_BattleCameraTargetAddr[] __asm__("g_BattleCameraTarget");
extern s32 g_BattleCameraPosAddr[] __asm__("g_BattleCameraPos");
extern s32 BattleVectorDistance2D(Vec4*, Vec4*);
extern s32 BattleVectorLength2D(Vec4*);

// Aim the camera at the two combatants: the facing angle and their distance are
// published for the rest of the battle code, the camera target is mirrored on their
// midpoint, and the camera orbits to the nearer of the two candidate points on an
// orbit of radius dist*2/3 + 0xC0, moving a fraction of the way each frame.
// 'height = dist + 0x40;' has to be its own statement and the y of posA has to be
// written before its x: together they are what puts retail's addiu of the height in
// the clamp's delay slot and computes targetY - height above the rcos call.
void BattleOrbitCameraAroundCombatants(Actor* p1, Actor* p2) {
    Vec4 posA;
    Vec4 posB;
    s32 angle;
    s32 dist2d;
    s32 dist;
    s32 radius;
    s32 lenA;
    s32 lenB;
    s32 height;
    s32* pTargetX;
    s32* pCamPos;
    s32* pZ;

    if (g_BattleInitDone != 0) {
        return;
    }
    angle = ratan2(p1->x - p2->x, p1->z - p2->z);
    dist2d = BattleVectorDistance2D((Vec4*)p1, (Vec4*)p2);
    g_BattleFacingAngle = angle;
    g_BattleActorDistance2D = dist2d;
    dist = BattleVectorDistance((Vec4*)p1, (Vec4*)p2);
    radius = dist * 2 / 3 + BATTLE_CAMERA_ORBIT_RADIUS_BASE;
    pTargetX = g_BattleCameraTargetAddr;
    *pTargetX = (p1->x + p2->x) / 2;
    g_BattleCameraTargetY = (p1->y + p2->y) / 2 - BATTLE_CAMERA_TARGET_Y_OFFSET;
    pZ = &p2->z;
    g_BattleCameraTargetZ = (p1->z + *pZ) / 2;

    // The two candidate points on the orbit, seen from the camera. Their y words are
    // never set here - retail reads the frame slot back unset - but the length test
    // below is 2D, so only x and z matter.
    posA.x = *pTargetX + ((rcos(angle - BATTLE_ANGLE_QUARTER_TURN) * radius) >> 12);
    posA.z = g_BattleCameraTargetZ + ((rsin(angle - BATTLE_ANGLE_QUARTER_TURN) * radius) >> 12);
    posB.x = *pTargetX + ((rcos(angle + BATTLE_ANGLE_QUARTER_TURN) * radius) >> 12);
    posB.z = g_BattleCameraTargetZ + ((rsin(angle + BATTLE_ANGLE_QUARTER_TURN) * radius) >> 12);
    posA.x -= g_BattleCameraPos;
    posA.y -= g_BattleCameraPosY;
    posA.z -= g_BattleCameraPosZ;
    posB.x -= g_BattleCameraPos;
    posB.y -= g_BattleCameraPosY;
    posB.z -= g_BattleCameraPosZ;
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
    posA.y = g_BattleCameraTargetY - height;
    posA.x = g_BattleCameraTarget + ((rcos(angle + g_BattleCameraAngleStep) * radius) >> 12);
    posA.z = g_BattleCameraTargetZ + ((rsin(angle + g_BattleCameraAngleStep) * radius) >> 12);
    pCamPos = g_BattleCameraPosAddr;
    posB.x = (posA.x - *pCamPos) / g_BattleCameraLerpFrames;
    posB.z = (posA.z - g_BattleCameraPosZ) / g_BattleCameraLerpFrames;
    BattleMovePointInsideRadius((Vec4*)pCamPos, &posB, 0x3A00);
    *pCamPos += posB.x;
    g_BattleCameraPosZ += posB.z;
    // Reusing lenA (dead since the length test) rather than a local of its own: a
    // fresh pseudo here lands in v0, and retail keeps the value in the s0 that the
    // camera position's address dies in.
    lenA = BattleGetFloorHeightAtPosition((Vec4*)pCamPos, 0) - BATTLE_CAMERA_FLOOR_CLEARANCE;
    if (lenA < posA.y) {
        posA.y = lenA;
    }
    g_BattleCameraPosY += (posA.y - g_BattleCameraPosY) / g_BattleCameraLerpFrames;
    g_BattleCameraLerpFrames = BATTLE_CAMERA_LERP_FRAMES_DEFAULT;
}

void BattleInitOptionDefaults(void) {
    BattleEffectInitContext();
    BattleEffectCreateWork();
    BattleApplyOptionWord();
    g_BattlePlayer1ComControlled = 1;
    g_BattleMotionSpeedLevel = 3;
    g_BattleMotionSpeedScale = 0x100;
    g_BattlePlayer2ComControlled = 0;
    g_BattleFrameRateLevel = 0;
    g_BattleAiBehaviorLevel = 0;
    g_BattleMotionSpeedScaleOption = 0x100;
}

void BattleNoop(void) {
}

void BattleResetState(void) {
    g_BattleRoundNumber = 0;
    g_BattleCombatant1DownCount = 0;
    g_BattleCombatant0DownCount = 0;
    g_BattleBothCombatantsDownCount = 0;
    g_BattleElapsedFrames = 0;
    g_BattleTextPadIndex = 0;
}

// char return (value unused): retail's `beqz` delay slot holds a nop, and a void
// return lets gcc reorg steal the first insn of the if-body into it.
char BattleResetForNextRound(void) {    g_BattleActor1.sideBaseAngle = BATTLE_ANGLE_QUARTER_TURN;
    g_BattleActor0.sideBaseAngle = -BATTLE_ANGLE_QUARTER_TURN;
    func_80078F00(&g_BattleActor1);
    func_80078F00(&g_BattleActor0);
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
    BattleClearInitFlag();
    g_BattleInputEnabled = 0;
    D_800928F0 = 0;
    g_BattleReinitFlag = 0;
    g_BattleReinitValue = 0;
    g_BattleFrameSkipCountdown = 0;
    g_BattleRoundNumber++;
    SystemStringReset(g_BattleMessageWindow);
    g_BattleFrameRateLevel = 0;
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

void BattleActorSetUnk15CCFlags(Actor* p) {
    *(u16*)&p->pState->unkA = (*(u16*)&p->pState->unkA & 0xFEFF) | ((p->flags << 6) & 0x100);
    p->pState->flags = (p->pState->flags & 0xDFFF) | ((p->flags >> 2) & 0x2000);
    p->pState->flags = (p->pState->flags & 0xBFFF) | ((p->flags >> 5) & 0x4000);
}

void BattleActorLoadUnk15CCFlags(Actor* p) {
    u32 flag;
    u32 signBit = 0x80000000; // a literal here gives `sll 17; srl 31`, retail has `sll 17; slti 0`
    u32 masked;

    p->flags = (p->flags & ~4) | ((*(u16*)&p->pState->unkA >> 6) & 4);
    p->flags = (p->flags & 0xFFFF7FFF) | ((p->pState->flags << 2) & 0x8000);
    masked = p->flags & 0xFFF7FFFF;
    flag = ((p->pState->flags << 17) & signBit) != 0;
    p->flags = masked | (flag << 19);
}

void BattleResetUnk92640(void) {
    g_BattleRoundOverFrames = 0;
}

extern s32 ControllerIsStateStackFull(void);
extern void ControllerResetState(void);
extern s32 ControllerPopState(void);
extern s32 ControllerGetType(s32);
extern void BattleUpdateActorMoveInput(Actor*);
extern void BattleUpdateRoundOverState(Actor*, Actor*);
extern void BattleUpdateActorStatus(Actor*);
extern void BattleUpdateActorState(Actor*);
extern void BattleActorUpdateVelocity(Actor*);
extern void func_80074BA4(Actor* p);
extern void BattleStartTextScreen(s32);
extern void FontSetPositionsByOffsetClamped(s32, s32);
extern void BattleSetSpriteTimer(s32);
extern void BattleRunActorStateHandler(Actor*);
extern void BattleDispatchWorkState(Actor*);
extern void BattleStepDisplayState(void);

extern void BattleSetTextCursor(s32, s32);
extern void BattleDrawTextLeft(char*);
extern void func_80073644(Actor*);
extern void BattleUpdateSlotGaugeDisplay(Actor*);
extern void ControllerMergeStates(void);
extern void BattleSetScreenMode(s32);
extern void BattleRotateCamera(s32);
extern void BattleActorApplyAnimationCommand(Actor*);
extern void BattleEffectUpdateSlots(void);
extern void BattleEffectQueueLineByType(Vec4*, Vec4*, s32);
extern void BattleRandomizeCameraSpin(void);
extern void BattleCommitActorMoveStep(Actor*);
extern void func_8007920C(Actor*);

// The battle's frame update for the combatant pair: frame skipping, the state-slot pair, the
// gauge/animation refresh, the input pass and the ground, edge and effect updates.
//
// Parked at 99.96% (1068 bytes, 267 insns, both retail's). Residual: p1's flags chain ends
// 'or a2,v1,v0 / sw a2,208(s1)' where retail has v1. Any spelling that gives the chain v1 (fresh
// local, bitfield, inline helper) lets the g_BattleFrameRateLevel load sink: 96.31%, 1072 bytes,
// wherever the g_BattleFrameSkipCountdown store sits. do-while(0) spans reach 98.80% at best.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battling/nonmatchings/main/misc4", func_80079DF0);
#else
void func_80079DF0(Actor* p1, Actor* p2) {
    s32 value;

    if (g_BattleFrameSkipCountdown != 0) {
        g_BattleFrameSkipCountdown--;
        return;
    }

    value = g_BattleFrameRateLevel;
    p1->pState = &p1->stateSlots[g_BattleStateSlotIndex];
    p2->pState = &p2->stateSlots[g_BattleStateSlotIndex];
    p1->pNextState = p1->pState;
    g_BattleStateSlotIndex++;
    p2->pNextState = p2->pState;
    g_BattleFrameSkipCountdown = value;

    // The same scratch local holds both words: retail keeps the flags word in the
    // register the frame rate was loaded into.
    value = (p1->flags & ~0x40) | ((g_BattlePlayer1ComControlled & 1) << 6);
    p1->flags = value;
    p2->flags = (p2->flags & ~0x40) | ((g_BattlePlayer2ComControlled & 1) << 6);

    func_80073644(p1);
    func_80073644(p2);
    BattleUpdateSlotGaugeDisplay(p1);
    BattleUpdateSlotGaugeDisplay(p2);

    g_BattleEffectEntryCount = 0;
    BattleCommitActorMoveStep(p1);
    BattleCommitActorMoveStep(p2);

    FontSetPositionsByOffsetClamped(0xA, 0x60);
    BattleSetSpriteTimer(0);

    if (g_BattleInputEnabled != 0) {
        if (ControllerIsStateStackFull() != 0) {
            ControllerResetState();
        } else {
            while (ControllerPopState() != 0) {
                if ((((g_C1ButtonStateReleased | g_C2ButtonStateReleased) & CTRL_BTN_START) &&
                     g_BattlePromptTimer < 0x14) ||
                    ControllerGetType(0) == 0 ||
                    (ControllerGetType(1) == 0 && g_BattleMode == 2)) {
                    if ((g_C1ButtonStateReleased & CTRL_BTN_START) || ControllerGetType(0) == 0) {
                        g_BattleTextPadIndex = 0;
                    } else if (p2->flags & 0x40) {
                        // Leaves the pad index alone and skips the facing update below.
                        goto skipFacing;
                    } else {
                        g_BattleTextPadIndex = 1;
                    }
                    if (g_BattleFacingUpdateEnabled == 0) {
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
        p1->unk48 = 0;
        p2->unk48 = 0;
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
    BattleStepDisplayState();
    func_80074BA4(p1);
    func_80074BA4(p2);
    BattleActorSetUnk15CCFlags(p1);
    BattleActorSetUnk15CCFlags(p2);
    func_8007920C(p1);
    func_8007920C(p2);
    func_80074678(p1, p1->animFrame, p1->animFrameStep);
    func_80074678(p2, p2->animFrame, p2->animFrameStep);
    BattleEffectUpdateSlots();
    if (g_BattleOptionOn != 0) {
        BattleEffectQueueLineByType(&p1->midPosition, &p2->midPosition, 0x13);
    }
}
#endif

void BattleSaveActorVectors(s32 unk0) {
    if (unk0 < BATTLE_TRANSITION_COUNTDOWN_MAX) {
        g_BattleTransitionCountdown = unk0 - 2;
        g_BattleStateSlotIndex -= unk0;
    } else {
        g_BattleTransitionCountdown = BATTLE_TRANSITION_COUNTDOWN_MAX;
    }
    *(VECTOR*)&g_BattleSavedPositions = *(VECTOR*)&g_BattleActor1;
    *(VECTOR*)&D_80092A44 = *(VECTOR*)&g_BattleActor0;
    *(VECTOR*)&D_80092A54 = *(VECTOR*)&D_80099068;
    *(VECTOR*)&D_80092A64 = *(VECTOR*)&D_8009794C;
    D_80092A68 = 0x100;
    D_80092A58 = 0x100;
    D_80092A48 = 0x100;
    D_80092A38 = 0x100;
}

// One frame of the battle's own update, run on both combatants: it points their
// state-slot pair at this frame's records, hands the input to BattleRotateCamera,
// refreshes the gauges and animation and the two cached vectors the edge code
// compares, and counts the transition down.
void BattleUpdateCombatantPair(Actor* p1, Actor* p2) {
    ActorStateSlot* pSlot1;
    ActorStateSlot* pSlot2;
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
        p1->pNextState->unkA = 1;
        p2->pNextState->unkA = 1;
        p1->pNextState->unk9 = 1;
        p2->pNextState->unk9 = 1;
    }

    if (g_BattleDrawFlags & 8) {
        BattleSetTextCursor(0x10, 0x10);
        BattleDrawTextLeft(g_StrBattleReplay);
    }

    func_80073644(p1);
    func_80073644(p2);
    BattleUpdateSlotGaugeDisplay(p1);
    BattleUpdateSlotGaugeDisplay(p2);

    p1->prevEdgeMidPos = p1->edgeMidPos;
    p2->prevEdgeMidPos = p2->edgeMidPos;
    p1->prevPosition = *(Vec4*)&p1->x;
    p2->prevPosition = *(Vec4*)&p2->x;

    g_BattleEffectEntryCount = 0;
    if (g_BattleCameraLerpFrames >= 2) {
        g_BattleCameraLerpFrames = 1;
    }

    ControllerMergeStates();
    if (g_BattleTextPadIndex == 1) {
        if (g_C2ButtonStateReleased & CTRL_BTN_CIRCLE) {
            BattleSetScreenMode(8);
        }
        buttons = g_C2ButtonState;
    } else {
        if (g_C1ButtonStateReleased & CTRL_BTN_CIRCLE) {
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

    BattleActorLoadUnk15CCFlags(p1);
    BattleActorLoadUnk15CCFlags(p2);
    func_8007920C(p1);
    func_8007920C(p2);
    BattleCommitActorMoveStep(p1);
    BattleCommitActorMoveStep(p2);
    BattleEffectUpdateSlots();

    if (g_BattleOptionOn != 0) {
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

void BattleActorSetModelByTimer(Actor* p) {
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

void BattleActorSetModelIndex9(Actor* p) {
    g_BattleMotionSpeedScale = 0x100;
    p->animSpeed = 0x10;
    p->animSpeedBonus = 0;
    p->modelIndex = 9;
    p->flags |= 0x2000400;
}

// Retail's size. Only residual: in the camera target block p->z loads into $a0 where retail uses $a1.
// Probe that matches: `do { y = p->y; ...; g_BattleCameraTarget = *pX; } while (0);` around the five
// statements up to the x store (it is not a macro body: it splits the target's x/y/z). Lead: the
// original copies p's x/y/z to the camera target through one macro or inline, or a block ends after
// the x store. Ruled out: no pX/y locals, reading g_BattleCameraTargetY back, Vec4 and s32[] views.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battling/nonmatchings/main/misc4", func_8007A768);
#else
void func_8007A768(Actor* p) {
    ActorScript* pScript = p->pScript;
    s32* pX;
    s32 r;
    s32 y;

    g_BattleCameraRigAngleOffset = pScript->cameraAngleOffset;
    g_BattleCameraRigTargetYOffset = pScript->cameraTargetYOffset;
    g_BattleCameraRigYOffset = pScript->cameraYOffset;
    g_BattleCameraRigRadius = pScript->cameraRadius;
    SetGeomScreen(0x200);
    r = rand();
    y = p->y;
    g_BattleCameraTargetY = y;
    pX = &p->x;
    y -= 0x400;
    g_BattleCameraTarget = *pX;
    g_BattleCameraPosY = y - g_BattleCameraRigYOffset;
    g_BattleCameraTargetZ = p->z;
    g_BattleCameraPos = g_BattleCameraTarget + (((rcos(r) << 2) * g_BattleCameraRigRadius) >> 12);
    g_BattleCameraPosZ = g_BattleCameraTargetZ + (((rsin(r) << 2) * g_BattleCameraRigRadius) >> 12);
}
#endif





void BattleResetScratchState(void) {
    UnkA884* p;
    s32 v;

    BattleClearSpriteTables();
    BattleEffectClearEntrySlots(g_BattleEffect);
    BattleEffectClearSlots();
    BattleClearTextSpriteEntries();
    BattleInitSoundSlots();
    p = (g_BattleResultSide != 0) ? D_8009790C : D_80099028;
    if (p->flags != 0) {
        g_BattleScratchVariantTag = 1;
        v = 0x10;
    } else {
        g_BattleScratchVariantTag = 2;
        v = -1;
    }
    g_BattleScratchVariantValue = v;
    g_BattleSceneOriginYMirror = 0x100;
    g_BattleSceneOriginY = 0x100;
    D_8009879C = 0x100;
    D_80097080 = 0x100;
}

// Set while the battle's camera debug display is up.
extern s32 g_BattleCameraDebugEnabled;

// The camera tuner's four debug read-outs (the offsets func_8007A768 loads).
extern char g_StrCameraAngleFormat[];
extern char g_StrCameraRefFormat[];
extern char g_StrCameraCamFormat[];
extern char g_StrCameraLenFormat[];

extern s32 BattleVectorDistance(Vec4*, Vec4*);
extern void BattleStepCameraTargetTowardVector(Vec4*, s32);
extern void BattleMoveCameraPosTowardVector(Vec4*, s32);
extern void func_800379C8(char*, s32);

// Places the battle camera on the actor's midpoint, at the orbit the tuner's
// offsets give, then closes the last stretch two units a frame until the camera
// is within 0x200 of the actor.  While the debug display flag is up the d-pad and
// the shoulder buttons move the orbit offsets and print all four of them.
void BattleUpdateCameraPosition(Actor* p) {
    Vec4* pCam;
    Vec4 pos;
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
        func_800379C8(g_StrCameraAngleFormat, g_BattleCameraRigAngleOffset & 0xFFF);
        func_800379C8(g_StrCameraRefFormat, g_BattleCameraRigTargetYOffset);
        func_800379C8(g_StrCameraCamFormat, g_BattleCameraRigYOffset);
        func_800379C8(g_StrCameraLenFormat, g_BattleCameraRigRadius);
    }

    pos = p->midPosition;
    pos.y = p->y - g_BattleCameraRigTargetYOffset;
    BattleStepCameraTargetTowardVector(&pos, 8);
    pos.y = p->y - g_BattleCameraRigYOffset;
    pos.x = p->x + ((rcos(p->angle + g_BattleCameraRigAngleOffset) * g_BattleCameraRigRadius) >> 12);
    pos.z = p->z + ((rsin(p->angle + g_BattleCameraRigAngleOffset) * g_BattleCameraRigRadius) >> 12);
    BattleMoveCameraPosTowardVector(&pos, 0x10);

    pCam = (Vec4*)&g_BattleCameraPos;
    while (BattleVectorDistance(pCam, (Vec4*)p) < BATTLE_CAMERA_MIN_DISTANCE) {
        g_BattleCameraPosY -= 2;
        pCam->x -= 2;
    }
}

extern void func_8007A768(Actor* p);

// Best attempt: 88.89%, 472 bytes, 118 instructions (retail: 117, 472 bytes).
//    Reached from BattleSetScreenMode: it puts the pair back where the transition
//    saved them, re-seeds the cached camera vectors and points the camera rig at the
//    side the result belongs to.
//    Every 16-byte block move already has retail's exact shape - the four that touch
//    an actor base come out 3 loads / 3 stores / load / nop / store, the other four
//    2/2/2/2 - so the residual is register allocation plus one tail instruction.
//    Retail keeps &g_BattleActor1 in $t0 and &g_BattleActor0 in $a3 across the whole
//    function, uses $a0/$a1 as the mid copies' destination/source base and $v0/$v1 as
//    their temps; ours puts &g_BattleActor1 in $v1, which pushes the temps to
//    $v0/$a0 and the bases to $a1/$a2. Cause: gcc lets the tail's pActor copy
//    coalesce with the register already holding &g_BattleActor1, so that arm needs no
//    instruction and the tail becomes "beqz v0 / nop / move v1,a3 / jal / move a0,v1"
//    where retail has "bnez v0 / addu a0,a3,zero / addu a0,t0,zero / jal". In retail
//    pActor is therefore a separate pseudo in $a0 (a move in BOTH arms), and the
//    allocator hands the two actor addresses the late registers.
//    Measured, do not repeat: the plain eight VECTOR assignments with the ternary
//    inline 88.89; the same with an Actor* pActor local and if/else 88.89; a VECTOR*
//    local for the D_8009794C source 88.89; the condition spelled "== 0" with the arms
//    swapped 87.01; the two actor copies typed as g_BattleActorN.prevPosition (which
//    is what D_80098798 / D_8009707C are: actor+0x6C) 88.76; VECTOR* locals for both
//    actor bases (the older park) 78.58; a 12-byte copy plus a separate word 52/50.
//    Preset screen on the best body: gcc-2.7.2-cdk 69.84, gcc-2.6.0 88.89, -O3 88.89,
//    so the unit's Default preset is right. A 4-minute permuter run reported
//    PERMUTER_ZERO on a candidate that adds a dead "else if (new_var)" arm and a
//    VECTOR* local for the copy-6 source; porting that local alone reproduces 88.89
//    byte for byte, so the ZERO is a scoring artefact, not a find.
//    Untried lead: levers.md's a-semantically-empty-branch-on - a semantically empty
//    two-arm gate around the tail call is what raises a pointer's allocno priority, so
//    try gating the func_8007A768 call on pActor before spending another lane on the
//    allocator by hand.
//    Evidence for the next agent: the four sources of the first four copies are
//    g_BattleSavedPositions + 0/0x10/0x20/0x30, i.e. a Vec4[4] of saved vectors (the
//    D_80092A38/48/58/68 words BattleSaveActorVectors sets to 0x100 are their .y), and
//    the two destinations at the end are g_BattleActor0.prevPosition /
//    g_BattleActor1.prevPosition filled from each actor's own offset 0.
//    ROUND 433, re-measured from this body: 88.89% / 472 bytes / 118 insns, unchanged.
//    Both remaining leads tried and dead: a semantically empty two-arm gate on pActor
//    around the tail call (if (pActor) func_8007A768(pActor); else func_8007A768(pActor))
//    is 87.35% / 484 bytes / 121 insns - the extra test costs a register and the tail
//    grows by three instructions; and "pActor = &g_BattleActor1; if (side) pActor =
//    &g_BattleActor0;" (default-then-override) is byte-identical to the two-arm if/else,
//    88.89% / 118 insns. Do not retry either. The whole residual is one local-alloc
//    decision - &g_BattleActor1 in $t0 (retail) against $v1 (here) - and every other
//    register in the function follows from it: retail's temps are then $v0/$v1/$a0 with
//    the source in $a1, ours $v0/$a0/$a1 with the source in $a2. So one register, six
//    diff hunks.
//    ROUND 433b: also tried the source-shaped form of the park's own evidence - ONE
//    VECTOR* pSrc and ONE VECTOR* pDst variable reused by all eight copies (which is
//    what retail's reused $a1/$a0 look like) - byte-identical 88.89%: gcc coalesces
//    each pointer assignment into the per-copy address pseudo, so the copies keep
//    their own allocnos. Only a value that is a real computation (BattlePushActorsApart in
//    this unit needed exactly that) survives as one long-lived pseudo.
// ROUND 487: re-measured from the un-parked body: 88.89% / 472 bytes / 118 insns, unchanged.
// Also tried the tail as a call argument, func_8007A768(g_BattleResultSide != 0 ? &g_BattleActor0 : &g_BattleActor1) - byte-identical 88.89, so the argument pseudo coalesces the same way. lever.py's regalloc entries all describe CALLEE-saved pairs under global-alloc; this is one caller-saved pseudo inside a single basic block (local-alloc), so no lever applies. Do not re-brief without a -da/-dl dump of the local-alloc priorities.
// ROUND 500: re-measured 88.89% / 472 bytes / 118 insns (retail 472 / 117), unchanged. No new best; the park below is the four-round body and every lead in the note under it is measured dead.
// 
// ROUND 609: NEW BEST 96.45% / 468 bytes / 117 insns = retail's EXACT size and insn count; 6 differing lines, ALL in the final select.
//    What the 96.45 body does differently (three things, all measured): the 'pActor = &g_BattleActor0;' statement sits BETWEEN copy 1 and copy 2 (that is what moves retail's lui/addiu of g_BattleActor0 to its position right before copy 2; placed at the top of the function instead the address crosses the SetGeomScreen call and lands in $s0 for 92.90% / 476 / 119, and with no such statement at all the body is the old 88.89%), and the select after copy 8 is default-then-override ('if (side == 0) pActor = &g_BattleActor1;' with pActor already &g_BattleActor0), which is what makes retail's bnez.
//    Residual, named: retail's selected pointer IS in $a0 ('move a0,a3' fills the bnez delay slot, 'move a0,t0' is the arm, 'nop' in the jal slot); this body coalesces pActor with the &g_BattleActor0 pseudo in $a3, so the same two moves come out as 'move a3,t0' plus 'move a0,a3' in the jal delay slot. An explicit if/else with both arms, and copy 8 reading '*pActor' instead of '&g_BattleActor0', are both byte-identical to this body (6 lines), so neither breaks the coalescing.
//    Evidence that nothing else is wrong: with the select moved above copy 8 (block order deliberately wrong, 81.45%) instructions 1..127 are identical to retail, so every copy and every address register is reproducible; the whole residual is those 4 tail insns.
//    Also measured this round: -fschedule-insns does not hoist the g_BattleResultSide load above copy 8 in a cc1 probe, so retail's early load is source order, not the scheduler.
// ROUND 618: re-measured the 96.45% body unchanged (468 bytes / 117 insns = retail's exact). Two more shapes measured dead: (a) splitting the early default into a second local 'pDefault' copied to pActor at the tail (pActor = pDefault; if (side==0) pActor = &g_BattleActor1;) - gcc COALESCES the two locals, the actor1 address drops from t0 to a3 and the body rotates to 87.01% / 472 / 118; (b) gcc-2.7.2-cdk on the 96.45 body is 70.77, so the tail shape is not a compiler-version question. Residual unchanged and named: retail keeps the SELECTED pointer in a0 (copy in both arms, a3/t0 sources) where this body coalesces pActor with the &g_BattleActor0 pseudo in a3.
// ROUND 641: re-un-parked and re-measured from the live body: 96.45% / 468 bytes / 117 insns = retail's EXACT size and insn count, 6 differing lines, all in the final select (retail bnez + move a0,a3 in the delay slot + move a0,t0 in the arm + nop in the jal slot; this body nop, move a3,t0, move a0,a3 in the jal slot). local-alloc merges the pActor copy with the &g_BattleActor0 pseudo in a3, so the copy moves from the bnez delay slot to the jal slot; byte count and insn count are identical, so only the placement of one move differs. No new shape found this round (the round-609/618 list stands: pDefault copy and gcc-2.7.2-cdk both measured dead).
// ROUND 661: re-un-parked and re-measured 96.45% / 468 bytes / 117 insns = retail's EXACT size and insn count, the same 6 differing lines (nop + move a3,t0 + move a0,a3 in the jal slot against retail's move a0,a3 in the bnez slot + move a0,t0 + nop). Three more tail spellings measured dead on this body, all keeping the mid 'pActor = &g_BattleActor0;' that fixes the copy addresses: (1) copy 8 reading *pActor plus the select handed straight to the call as a ternary - 88.89% / 472 / 118, the g_BattleResultSide load leaves its retail position above copy 8 (copy 8 must read *(VECTOR*)&g_BattleActor0); (2) the same select as an EMBEDDED assignment, func_8007A768(pActor = cond ? ... : ...) - byte-identical 96.45 / 468 / 117, the coalescer ties pActor to the a3 address pseudo exactly as it does for a plain if/else; (3) the arms INVERTED (if (g_BattleResultSide != 0) pActor = &g_BattleActor0; else ...) - 87.35% / 476 / 119, block order rotates and the beqz lands after copy 8. The residual is therefore confirmed unsourceable, not unexplored: lever a-a-surviving-copy-of-a-live-pointer-re-allocates-the-whole-function records the same finding on this very function ('a copy of an ADDRESS coalesces into the per-copy pseudo').
void BattleRestoreSavedPositions(void) {
    g_BattleTransitionCountdown = 150;
    g_BattleMotionSpeedScale = 0x100;
    SetGeomScreen(0x200);
    *(VECTOR*)&g_BattleActor1 = *(VECTOR*)&g_BattleSavedPositions;
    *(VECTOR*)&g_BattleActor0 = *(VECTOR*)&D_80092A44;
    *(VECTOR*)&D_80099068 = *(VECTOR*)&D_80092A54;
    *(VECTOR*)&D_8009794C = *(VECTOR*)&D_80092A64;
    *(VECTOR*)&D_80099088 = *(VECTOR*)&D_80099068;
    *(VECTOR*)&D_8009796C = *(VECTOR*)&D_8009794C;
    *(VECTOR*)&D_80098798 = *(VECTOR*)&g_BattleActor1;
    *(VECTOR*)&D_8009707C = *(VECTOR*)&g_BattleActor0;
    if (g_BattleResultSide == 0) {
        func_8007A768(&g_BattleActor1);
    } else {
        func_8007A768(&g_BattleActor0);
    }
}














extern char g_StrBattleMoveCheck3[];
extern char g_StrBattleResultVictor[];
extern char g_StrBattleResult1PlayerVictory[];
extern char g_StrBattleResultCom1Victory[];
extern char g_StrBattleResultDefeated[];
extern char D_8006FDC8[];
extern char g_StrBattleResultCom2Victory[];
extern char g_StrBattleResultByFormat[];
extern s32 Sprintf(char*, char*, ...);
extern void BattleByteRegTestReg(char*);

// A 0xC-byte record of the table the result screen's value comes from, one per
// actor type; only the first word is read here.
typedef struct {
    /* 0x0 */ s32 value;
    /* 0x4 */ s32 unk4;
    /* 0x8 */ s32 unk8;
} BattleResultRecord; // Size: 0xC

extern BattleResultRecord g_BattleResultRecords[];

// The battle's closing pass for the combatant pair.  It walks the transition
// countdown's two ends (resetting the scratch state at its start, reopening it at
// its end), sets the pad state up for the START prompt, picks the camera rig of the
// side the result belongs to together with the line the debug read-out shows, then
// runs the ground, model and animation updates for both actors.
void BattleUpdateCombatantPairTransition(Actor* p1, Actor* p2) {
    char buf[0x40];
    u16 buttons;
    s32 floorY;

    if (g_BattleTransitionCountdown == BATTLE_TRANSITION_PASS_START) {
        BattleResetScratchState();
    }
    p1->flags &= ~0x40;
    p2->flags &= ~0x40;
    BattleUpdateSlotGaugeDisplay(p1);
    BattleUpdateSlotGaugeDisplay(p2);
    g_BattleEffectEntryCount = 0;
    ControllerMergeStates();
    if (g_BattleTextPadIndex == 1) {
        buttons = g_C2ButtonStateReleased;
    } else {
        buttons = g_C1ButtonStateReleased;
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
            BattleByteRegTestReg(g_StrBattleResultVictor);
            break;
        case 2:
            BattleByteRegTestReg(g_StrBattleResult1PlayerVictory);
            break;
        case 3:
            BattleByteRegTestReg(g_StrBattleResultCom1Victory);
            break;
        }
        break;
    case 1:
        BattleUpdateCameraPosition(p2);
        switch (g_BattleMode) {
        case 1:
            BattleByteRegTestReg(g_StrBattleResultDefeated);
            Sprintf(buf, g_StrBattleResultByFormat, g_BattleResultRecords[p2->unk909].value);
            BattleByteRegTestReg(buf);
            break;
        case 2:
            BattleByteRegTestReg(D_8006FDC8);
            break;
        case 3:
            BattleByteRegTestReg(g_StrBattleResultCom2Victory);
            break;
        }
        break;
    case 2:
        BattleByteRegTestReg(g_StrBattleMoveCheck3);
        break;
    }

    floorY = BattleGetFloorHeightAtPosition(&g_BattleCameraPos, 0) - g_BattleCameraRigYOffset;
    if (floorY < g_BattleCameraPosY) {
        g_BattleCameraPosY = floorY;
    }

    p1->unk48 = 0;
    p2->unk48 = 0;
    BattleResetMessageQueue(p1);
    BattleResetMessageQueue(p2);
    BattleUpdateSlotGaugeDisplay(p1);
    BattleUpdateSlotGaugeDisplay(p2);
    g_BattleEffectEntryCount = 0;
    BattleActorUpdateVelocity(p1);
    BattleActorUpdateVelocity(p2);
    BattleActorUpdateGroundMovement(p2);
    BattleActorUpdateGroundMovement(p1);
    BattlePushActorsApart(p1, p2);
    BattleActorSetPartTransform(p2);
    BattleActorSetPartTransform(p1);
    if (p1->flags & 0x800000) {
        BattleActorSetModelByTimer(p2);
        BattleActorSetModelIndex9(p1);
    } else {
        BattleActorSetModelByTimer(p1);
        BattleActorSetModelIndex9(p2);
    }
    func_80074BA4(p1);
    func_80074BA4(p2);
    func_8007920C(p1);
    func_8007920C(p2);
    func_80074678(p1, p1->animFrame, p1->animFrameStep);
    func_80074678(p2, p2->animFrame, p2->animFrameStep);
    BattleEffectUpdateSlots();
}

void BattleActorInitModelState(Actor* p, u8 unk4C) {
    p->pState = (ActorStateSlot*)((u8*)p + 0x9CC);
    p->animSpeed = 0x10;
    p->modelIndex = unk4C;
    p->animSpeedBonus = 0;
    g_BattleMotionSpeedScale = 0x100;
    func_80074BA4(p);
    func_80074678(p, p->animFrame, p->animFrameStep);
}
