#include "common.h"
#include "psyq/libgte.h"
#include "psyq/libgpu.h"
#include "system/controller.h"
#include "system/memory.h"
#include "battling/actor.h"

// Denominator of a 0..100 percent (misc2's BATTLE_GAUGE_FRACTION_SCALE is the 0..255 one).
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

extern void func_800379C8(char*, ...);
extern char g_StrMessageQueueHeader[];
extern char g_StrMessageQueueValueFormat[];
extern char g_StrMessageQueueFooter[];
extern s32 g_BattleActorDistance2D;
extern u8 g_BattleActionEntryIndices[];
extern u8 g_BattleActionEntryCircleIndices[];
extern s32 g_BattleHitPointX;
extern s32 g_BattleHitPointZ;

typedef struct {
    /* 0x0 */ s32 x;
    /* 0x4 */ s32 y;
    /* 0x8 */ s32 z;
    /* 0xC */ s32 w;
} Vec4; // Size: 0x10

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
    /* 0x02 */ u8 unk2[0x7];
    /* 0x09 */ u8 points[0xF];
    // Stored verbatim into the slot gauge's percent byte (misc2 BattleActorProcessScriptAttack),
    // and message 3 only swaps in its model while this is non-zero.
    /* 0x18 */ u8 percent;
} BattleActionData; // Size: 0x19 (a lower bound)

// One of the actor's eight 0x44-byte effect slots; the layout and the names are
// misc2's, the unit that uses its fields.
typedef struct {
    /* 0x00 */ VECTOR pos;
    /* 0x10 */ VECTOR prevPos;
    /* 0x20 */ SVECTOR velocity;
    /* 0x28 */ SVECTOR direction;
    /* 0x30 */ u8 active;
    /* 0x31 */ u8 scale;
    /* 0x32 */ u8 drawKind;
    /* 0x33 */ u8 mode;
    /* 0x34 */ s32 unk34;
    /* 0x38 */ s32 key;
    /* 0x3C */ s16 percent;
    /* 0x3E */ s16 dirWeight;
    /* 0x40 */ s16 life;
    /* 0x42 */ u8 pad42[0x2];
} BattleEffectSlot; // Size: 0x44

// The word at +0x44 of a slot record, read as flags and as four bytes; the
// layout is misc2's (BattleSlotFlags), the unit that owns the record.
typedef union {
    /* 0x0 */ u32 flags;
    struct {
        /* 0x0 */ u8 unk44;
        /* 0x1 */ u8 state;
        /* 0x2 */ u8 actionId;
        /* 0x3 */ u8 gaugePercent;
    } byte;
} BattleSlotFlags; // Size: 0x4

// One of the actor's sixteen 0x54-byte slot records, misc2's BattleActorSlot: the
// four quad positions a slot animates through and the state machine that walks
// it.
typedef struct {
    /* 0x00 */ Vec4 pos;
    /* 0x10 */ Vec4 prevPos;
    /* 0x20 */ Vec4 endPos;
    /* 0x30 */ Vec4 prevEndPos;
    /* 0x40 */ u8 soundId[0x3];
    /* 0x43 */ u8 partIndex;
    /* 0x44 */ BattleSlotFlags slotFlags;
    /* 0x48 */ u8 updatedFrame;
    /* 0x4C */ s32 key;
    /* 0x50 */ s32 pActionEntry;
} BattleActorSlot; // Size: 0x54

// A battle participant as this unit drives it. Only the fields this unit
// touches are named; 0x166A is a lower bound on the real size (other battle
// units reach further).
typedef struct BattleActor {
    /* 0x0000 */ Vec4 position;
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
    // Added to animSpeed when the part animation advances (misc2 BattleActorUpdateAnimation);
    // the movement sets it from the distance and the speed scale.
    /* 0x0052 */ u8 animSpeedBonus;
    /* 0x0053 */ u8 pad53;
    /* 0x0054 */ s32 angle;
    /* 0x0058 */ s32 targetAngle;
    // The actor's model part (misc4's struct ActorPart): its BattleActorSetPartTransform
    // copies the actor's position and angle into it every frame.
    /* 0x005C */ void* pPart;
    // The draw object BattleInitActor creates with BattleCreateObject and links into
    // the part list; BattleUpdateWinnerStatsScreen writes its local matrix (misc10's pObject).
    /* 0x0060 */ u8* pObject;
    /* 0x0064 */ u8 pad64[0x8];
    /* 0x006C */ Vec4 prevPosition;
    // The part timing table indexed by partIndex: a frame limit and a per-frame
    // step per part (misc2's BattlePartTiming), copied from the resource block by
    // misc10's actor init.
    /* 0x007C */ void* pPartTimings;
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
    /* 0x00A0 */ u8 unkA0[0x8];
    // misc4's round reset stores 0x60 here; read nowhere.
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
    // sideBaseAngle + 0x800 in misc4's round reset, which sets sideBaseAngle to
    // -0x400/0x400 for the two sides) and BattleUpdateActorMoveInput adds facingOffset to the
    // facings it computes.
    /* 0x00CC */ u16 sideBaseAngle;
    /* 0x00CE */ s16 facingOffset;
    /* 0x00D0 */ u32 flags;
    /* 0x00D4 */ u32 stateFlags;
    /* 0x00D8 */ struct BattleActor* pTarget;
    /* 0x00DC */ u8 unkDC[0xC];
    /* 0x00E8 */ s32 stateTimer;
    /* 0x00EC */ u8 unkEC[0x4];
    /* 0x00F0 */ s16 hitReactionFrames;
    // BattleUpdateWinnerStatsScreen reads it as a signed halfword and prints it in the battle
    // information screen; nothing writes it, so what it counts is unknown.
    /* 0x00F2 */ s16 unkF2;
    // misc4's round reset stores 1 here; read nowhere.
    /* 0x00F4 */ s32 unkF4;
    /* 0x00F8 */ u8 padF8[0x4];
    /* 0x00FC */ s32 angleOffset;
    /* 0x0100 */ s32 hitType;
    /* 0x0104 */ BattleActorSlot slots[16];
    /* 0x0644 */ s32 gaugePercent;
    /* 0x0648 */ s32 facingAngle;
    /* 0x064C */ BattleEffectSlot effectSlots[8];
    /* 0x086C */ u8 unk86C[0x88];
    // The distance from the actor to the nearest active effect slot and that slot,
    // recorded every frame by BattleActorUpdateEffectSlots (0x10000 when none is active); the state
    // handlers read the target's distance to tell whether it stands in an effect.
    /* 0x08F4 */ u32 nearestEffectDistance;
    /* 0x08F8 */ BattleEffectSlot* pNearestEffect;
    // The model script block BattleInitActor stores the resource record's +0x10 here:
    // its scale word (+0xC), step scale byte (+0xF) and a word at +0x20 are read, and
    // the byte at +0x13 is the radius the slot hit tests below take.
    /* 0x08FC */ u8* pScript;
    // One script offset per model index, the table right after the header: the part
    // animation BattleActorRunModelScript indexes it with modelIndex to find the model's entry
    // list in pScript.
    /* 0x0900 */ s16* pModelScriptOffsets;
    // The part indices BattleUpdatePartDrawFlags walks, one byte each (misc2);
    // BattleInitActor points it into the script block and copies its count from +0xE.
    /* 0x0904 */ u8* pVisiblePartIndices;
    /* 0x0908 */ u8 visiblePartCount;
    /* 0x0909 */ u8 typeId;
    // One bit per actor type (see src/battling/main/misc4.c): bit 1 makes the
    // actor queue message 5, bit 2 quadruples the gauge drain.
    /* 0x090A */ u8 typeFlags;
    // Set to 0xF while the flags word's 0x60000000 bits read 3 and counted down
    // by misc4's BattleActorUpdateVertexPositionsAndEffects, which spawns the ground effect while it runs.
    /* 0x090B */ u8 timer;
    // The angle held while actionPhase 2 plays: BattleActorUpdateVelocity latches the facing
    // target here when the phase starts and copies it into `angle` every frame.
    /* 0x090C */ s16 actionAngle;
    // The model index in effect the last time it was recorded; the model's own
    // animation decides when the actor may start moving.
    /* 0x090E */ u8 savedModelIndex;
    /* 0x090F */ u8 unk90F;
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
    /* 0x091C */ Vec4 effectPosition;
    // One of the two world points whose y words bound the actor; 0x93C is the
    // other (src/battling/main/misc4.c names the pair).
    /* 0x092C */ Vec4 baseVertexPos;
    /* 0x093C */ Vec4 centerPosition;
    // The midpoint of the two bound points above, word for word (misc4's
    // BattleActorUpdateVertexPositionsAndEffects computes it on the way to prevCenterPosition).
    /* 0x094C */ Vec4 midPosition;
    /* 0x095C */ Vec4 prevCenterPosition;
    // The y of the vertex each bound point came from, last frame (misc4's
    // BattleActorUpdateVertexPositionsAndEffects compares them with a 6-unit tolerance).
    /* 0x096C */ s16 prevVertex1Y;
    /* 0x096E */ s16 prevVertex0Y;
    /* 0x0970 */ s32 damage;
    // Where the current hit landed, copied from the hit point or slot by
    // BattleActorResolveHits; the actor is pushed away from it.
    /* 0x0974 */ Vec4 hitPosition;
    /* 0x0984 */ u8 unk984[0x14];
    // The part animation's current frame and its per-call step, handed to
    // BattleActorRunModelScript (misc4 BattleActorInitModelState).
    /* 0x0998 */ s16 animFrame;
    /* 0x099A */ s16 animFrameStep;
    // The part animation's frame limit for this part and its 12.4 frame
    // accumulator (misc2's BattleActorUpdateAnimation, which sets both).
    /* 0x099C */ s16 frameLimit;
    /* 0x099E */ s16 frameAccum;
    /* 0x09A0 */ BattleMessageQueue messageQueue;
    /* 0x09C3 */ u8 actionIndex;
    /* 0x09C4 */ u8 unk9C4[0x8];
    // The actor's state record, the block the pState pointer at 0x15CC points at:
    // misc4's BattleActorInitModelState sets pState to this address, misc2 writes the
    // record's position and flags through it (its BattleActorState).
    /* 0x09CC */ u8 stateRecord[0xC00];
    /* 0x15CC */ void* pState;
    // The animation record misc2's BattleActorAnimData names: BattleUpdateReplay swaps its
    // flags word (+6) and its two frame bytes (+9, +0xA) every frame.
    /* 0x15D0 */ void* pAnimData;
    // The effect tint, copied from the script block's +0x10..+0x12 by BattleInitActor
    // (misc4 hands it to BattleEffectSetColor).
    /* 0x15D4 */ CVECTOR effectColor;
    /* 0x15D8 */ u8 unk15D8[0x10];
    /* 0x15E8 */ s16 unk15E8;
    /* 0x15EA */ s16 unk15EA;
    // Read as two 16-bit words by misc2's BattleComputeScaledFieldDelta.
    /* 0x15EC */ s16 unk15EC;
    /* 0x15EE */ s16 unk15EE;
    // The actor's step scale, copied from its script's byte at +0xF: it multiplies
    // the distance into stepDistance.
    /* 0x15F0 */ s16 stepScale;
    /* 0x15F2 */ s16 moveSpeed;
    /* 0x15F4 */ s16 moveSpeedBase;
    // The round reset sets 0x100 here and 0 at the next word (misc4).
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
} BattleActor; // Size: 0x166A

s32 BattleActorDeltaUnk15E8(BattleActor* pActor, BattleActor* pOther) {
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



extern s32 BattleSegmentHitsCircle(s32 x1, s32 y1, s32 x2, s32 y2, s32 x3, s32 y3, s32 r);

s32 BattleSlotQuadHitTestCircle(BattleActor* pQuad, s32 x, s32 z, s32 radius) {
    s32 hit;

    g_BattleHitPointX = x;
    g_BattleHitPointZ = z;
    hit = BattleSegmentHitsCircle(pQuad->vx, pQuad->vz, pQuad->position.x, pQuad->position.z, x, z, radius);
    if (hit) {
        hit = TRUE;
        goto done;
    }
    hit = BattleSegmentHitsCircle(pQuad->steerVx, pQuad->steerVz, pQuad->pushVx, pQuad->pushVz, x, z, radius);
    if (hit) {
        hit = TRUE;
        goto done;
    }
    hit = BattleSegmentHitsCircle(pQuad->position.x, pQuad->position.z, pQuad->pushVx, pQuad->pushVz, x, z, radius);
    if (hit) {
        hit = TRUE;
        goto done;
    }
    hit = BattleSegmentHitsCircle(pQuad->vx, pQuad->vz, pQuad->steerVx, pQuad->steerVz, x, z, radius) != 0;
done:
    return hit;
}


extern s32 BattleSegmentHitTestCircle(s32 x1, s32 y1, s32 x2, s32 y2, s32 x3, s32 y3, s32 r);
extern void BattleCommitSlotStates(BattleActor* p);
extern s32 g_BattleEffectEntryCount;
extern Vec4 g_BattleEffectPos;

s32 BattleActorResolveHits(BattleActor* pActor) {
    BattleEffectSlot* pShot;
    BattleActorSlot* pHitSlot;
    Vec4 centerPos;
    Vec4 basePos;
    Vec4 hitPos;
    Vec4 bestHitPos;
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
    centerPos = pActor->centerPosition;
    basePos = pActor->baseVertexPos;
    damage = 0;
    hitType = 0;
    for (i = 0; i < 8; i++) {
        pShot = &pActor->pTarget->effectSlots[i];
        if (!pShot->active) {
            continue;
        }
        hit = 0;
        if (basePos.y < pShot->pos.vy && pShot->pos.vy < centerPos.y) {
            amount = ((pShot->pos.vy - centerPos.y) << 12) / (basePos.y - centerPos.y);
            hitPos.x = (((amount * (basePos.x - centerPos.x))) >> 12) + centerPos.x;
            hitPos.y = (((amount * (basePos.y - centerPos.y))) >> 12) + centerPos.y;
            hitPos.z = (((amount * (basePos.z - centerPos.z))) >> 12) + centerPos.z;
            hit = BattleSegmentHitTestCircle(pShot->prevPos.vx, pShot->prevPos.vz, pShot->pos.vx, pShot->pos.vz, hitPos.x, hitPos.z, pActor->pScript[0x13]);
        } else if (pShot->unk34 < pActor->pScript[0x13]) {
            amount = __builtin_abs(basePos.y - pShot->prevPos.vy);
            dCenter = __builtin_abs(centerPos.y - pShot->prevPos.vy);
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
            if (basePos.y < pHitSlot->pos.y && pHitSlot->pos.y < centerPos.y) {
                amount = ((pHitSlot->pos.y - centerPos.y) << 12) / (basePos.y - centerPos.y);
                hitPos.x = (((amount * (basePos.x - centerPos.x))) >> 12) + centerPos.x;
                hitPos.y = (((amount * (basePos.y - centerPos.y))) >> 12) + centerPos.y;
                hitPos.z = (((amount * (basePos.z - centerPos.z))) >> 12) + centerPos.z;
                hit = BattleSegmentHitTestCircle(pHitSlot->prevPos.x, pHitSlot->prevPos.z, pHitSlot->pos.x, pHitSlot->pos.z, hitPos.x, hitPos.z, pActor->pScript[0x13]);
            }
        } else {
            amount = (pHitSlot->pos.y + pHitSlot->prevPos.y + pHitSlot->endPos.y + pHitSlot->prevEndPos.y) / 4;
            if (basePos.y < amount && amount < centerPos.y) {
                amount = ((amount - centerPos.y) << 12) / (basePos.y - centerPos.y);
                hitPos.x = (((amount * (basePos.x - centerPos.x))) >> 12) + centerPos.x;
                hitPos.y = (((amount * (basePos.y - centerPos.y))) >> 12) + centerPos.y;
                hitPos.z = (((amount * (basePos.z - centerPos.z))) >> 12) + centerPos.z;
                hit = BattleSlotQuadHitTestCircle((BattleActor*)pHitSlot, hitPos.x, hitPos.z, pActor->pScript[0x13]);
            }
        }
        if (!hit) {
            continue;
        }
        pActor->pTarget->flags &= ~0x4000000;
        hitPos.x = g_BattleHitPointX;
        hitPos.z = g_BattleHitPointZ;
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





void BattleQueueMessage(BattleActor* p, u8 message) {
    u8 idx;

    if (p->messageQueue.count < sizeof(p->messageQueue.buf)) {
        idx = p->messageQueue.writeIdx;
        p->messageQueue.writeIdx = idx + 1;
        p->messageQueue.buf[idx & (sizeof(p->messageQueue.buf) - 1)] = message;
        p->messageQueue.count++;
    }
}

s32 BattleDequeueMessage(BattleActor* p) {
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

void BattleResetMessageQueue(BattleActor* p) {
    p->messageQueue.count = 0;
    p->messageQueue.writeIdx = 0;
    p->messageQueue.readIdx = 0;
    p->actionIndex = 0;
}

void BattlePrintMessageQueue(BattleActor* p) {
    s32 i;
    s32 idx;

    idx = p->messageQueue.readIdx;
    func_800379C8(g_StrMessageQueueHeader);
    for (i = 0; i < p->messageQueue.count; i++) {
        func_800379C8(g_StrMessageQueueValueFormat, p->messageQueue.buf[(idx++) & (sizeof(p->messageQueue.buf) - 1)]);
    }
    func_800379C8(g_StrMessageQueueFooter);
}

extern s32 BattleGetScreenMode(void);
extern void BattleSetTextCursor(s32 a0, s32 a1);
extern s32 g_BattleMotionSpeedScale;
extern u8 g_BattlePlayer2Vibration;
extern u8 g_BattlePlayer1Vibration;
extern u32 g_BattleActionGaugeValues[];
// One 0x14-byte record per battle slot. The draw code in BattleDrawFrameHud reads
// the same record's +0xC and +0x10 words.
typedef struct {
    /* 0x00 */ u32 value;
    /* 0x04 */ u8 percent;
    /* 0x05 */ u8 pad5[0x3];
    // Last value drawn; a change restamps frameStart (misc4 names the same record).
    /* 0x08 */ u32 prevValue;
    // 12.4 animation frames, printed as FRAME:%d-%d: the frame the value last
    // changed at, and the actor's current one (misc2 BattleActorProcessScriptAttack writes both).
    /* 0x0C */ s32 frameStart;
    /* 0x10 */ s32 frameCurrent;
} BattleSlotGauge; // Size: 0x14

extern BattleSlotGauge g_BattleSlotGauges[];

void BattleActorBeginFrame(BattleActor* p) {
    BattleActionData* pActionData;

    p->stepDistance = 0;
    p->hitType = 0;
    if (BattleGetScreenMode() != 7) {
        ((ActorFlagBits*)&p->flags)->dashing = 0;
        ((ActorFlagBits*)&p->flags)->guardInput = 0;
    }
    p->moveSpeed = p->moveSpeedBase * g_BattleMotionSpeedScale >> 8;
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

extern void BattleSetTextScale(s32 scale);
extern void BattleDrawTextLeft(char* pStr);
extern s32 g_BattleMode;
extern s32 g_BattleGaugeHighlightValue;
extern char g_StrGaugeValueFormat[];
extern char g_StrGaugePercentFormat[];
extern char g_StrGaugeFrameFormat[];

// The three later gauge reads reach g_BattleSlotGauges with the record offsets folded in
// where retail's object names D_80096FBC/FC4/FC8 -- the same three addresses, so
// the linked bytes are identical and diff_func.sh prints MATCH at retail's 428
// bytes; objdiff stops at 99.72% on that relocation spelling alone.
void BattleDrawFrameHud(BattleActor* p) {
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
    Sprintf(buf, g_StrGaugeValueFormat, g_BattleSlotGauges[BATTLE_ACTOR_SIDE(p)].value);
    if (g_BattleSlotGauges[BATTLE_ACTOR_SIDE(p)].value == g_BattleGaugeHighlightValue) {
        textScale = 0xE7;
    } else {
        textScale = 0x100;
    }
    BattleSetTextScale(textScale);
    BattleDrawTextLeft(buf);
    BattleSetTextScale(0x100);
    BattleSetTextCursor(x + 0x34, y);
    Sprintf(buf, g_StrGaugePercentFormat, g_BattleSlotGauges[BATTLE_ACTOR_SIDE(p)].percent);
    BattleDrawTextLeft(buf);
    BattleSetTextCursor(x, y + 0x14);
    y = g_BattleSlotGauges[BATTLE_ACTOR_SIDE(p)].frameStart >> 4;
    Sprintf(buf, g_StrGaugeFrameFormat, y, g_BattleSlotGauges[BATTLE_ACTOR_SIDE(p)].frameCurrent >> 4);
    BattleDrawTextLeft(buf);
}

/* non-void return type: as void gcc fills the beq delay slots that retail
   leaves as nop. */
short BattleActorTryBackstep(BattleActor* p) {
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

extern u8 g_BattleCameraSpinDirection;
extern s32 ControllerGetType(s32 controllerIndex);
extern u8 ControllerStickToAnalogX(s32 buttonState);
extern u8 ControllerStickToAnalogY(s32 buttonState);

/* The spin-direction switch reads p->flags into a FRESH local and stores it only
   after the two angle updates. Written as a read-modify-write in place, or through
   the function's own `flags` local, gcc drops retail's reload of 0xD0 (4 bytes
   short) or swaps the registers of the mask and the loaded word. */
s32 BattleUpdateActorMoveInput(BattleActor* p) {
    u16 buttons;
    u16 released;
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
        released = g_C2ButtonStateReleased;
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
        released = g_C1ButtonStateReleased;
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
    if (released & CTRL_BTN_TRIANGLE) {
        BattleQueueMessage(p, 1);
        p->message12Count++;
    }
    if (released & CTRL_BTN_CIRCLE) {
        BattleQueueMessage(p, 2);
        p->message12Count++;
    }
    if (released & CTRL_BTN_R1) {
        BattleQueueMessage(p, 3);
        p->message3Count++;
    }
    if (released & CTRL_BTN_SQUARE) {
        BattleResetMessageQueue(p);
        BattleQueueMessage(p, 4);
    }
    if (buttons & CTRL_BTN_CROSS) {
        p->flags |= 0x8000;
    }
    if (released & CTRL_BTN_CROSS) {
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






extern u8 g_BattleIsEventBattle;
extern s32 g_BattleFacingAngle;
extern s32 BattleIsGaugeAboveFraction(BattleActor* p, s32 v);
extern void BattlePlaySoundEffectById(s32 arg);

/* Non-void return type with bare returns: as void gcc fills the beq delay slots
   that retail leaves as nop. */
s32 BattleUpdateActorStatus(BattleActor* p) {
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
        if (p->floorY - 0x30 < p->position.y) {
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
BattleActor* p;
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

void BattleActorBeginKnockback(BattleActor* p, s32 angle, s32 shift, s32 lift) {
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
s32 BattleUpdateControllerActuator(BattleActor* p, s32 duration) {
    u32 flags;

    if (BattleGetScreenMode() == 4) {
        return;
    }
    flags = p->flags;
    if (flags & BATTLE_ACTOR_FLAG_PLAYER2) {
        if (g_BattleMode != 2 && g_BattleMode != 4) {
            return;
        }
        if (!(g_BattlePlayer2Vibration & 1)) {
            return;
        }
        if (flags & 0x40) {
            return;
        }
        ControllerSetActuatorDuration(1, duration);
    } else {
        if (!(g_BattlePlayer1Vibration & 1)) {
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
short BattleActorUpdateHitReaction(BattleActor* p) {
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
        midHeight = (p->baseVertexPos.y - p->centerPosition.y) * 2 / 3 + p->centerPosition.y;
        if (p->hitPosition.y < midHeight) {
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
    pushAngle = ratan2(p->position.x - p->hitPosition.x, p->position.z - p->hitPosition.z);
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

u8* BattleActorSelectActionEntry(BattleActor* p, s32 isTriangle) {
    s32 idx;

    idx = p->actionIndex * 2;
    if (isTriangle != 0) {
        p->actionIndex = g_BattleActionEntryIndices[idx];
    } else {
        p->actionIndex = g_BattleActionEntryCircleIndices[idx];
    }
    return p->pActionEntries + p->actionIndex * 4;
}

void BattleActorStartVertexEffects(BattleActor* p) {
    p->flags |= 0x80000;
}

extern s32 BattleEffectAddSlotFromVector(Vec4* pVec, s32 action);
extern s32 BattleActorStopSound(u8* p, s32 idx);
extern void BattlePlayActorSoundPair(u8* p, s32 idx, void* pData, s32 flags);
extern s32 BattleStepAngleToward(s32 value, s32 max, s32 step);
extern s32 BattleAccumulateGaugePoints(BattleActor* p, s32 points, s32 mode);
extern u8 g_BattleCameraLerpFrames;

void BattleUpdateActorState(BattleActor* p) {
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
                BattleEffectAddSlotFromVector(&p->centerPosition, 9);
                p->vy -= 0x8C;
                p->state |= 2;
                BattleActorStopSound((u8*)p, 0xA);
                BattlePlayActorSoundPair((u8*)p, 0xA, &p->centerPosition, 2);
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
        p->animSpeedBonus = p->distance * p->moveSpeed / 4096;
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
    p->stepDistance = p->distance * p->stepScale * p->moveSpeed >> 16;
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

void BattleActorApplyCenterPosition(BattleActor* p) {
    p->position = p->centerPosition;
    p->modelIndex = 0;
    p->state = 0;
    p->actionPhase = 0;
    p->flags |= 0x2000000;
}


extern s32 g_BattleAiTargetDistance;
extern u8 g_BattleRubberBandEnabled;
extern s32 BattleStepAngleToward(s32 value, s32 max, s32 step);
extern u8 g_BattleCameraLerpFrames;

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
     one delta at a time. A `Vec4 target = p->pTarget->position;` copy at the head
     of the block gets the pipelined shape but costs 0x10 of frame (0x40 vs 0x30),
     which is the wrong trade. The switch on ((p->flags >> 29) & 3) needs its
     operand in a local (`gridCell`) to get retail's slti pivot; pushRetention must be
     `= 0x80` before the switch with an empty case 2, otherwise gcc emits a flat
     compare chain.
*/
void BattleActorUpdateVelocity(BattleActor* p) {
    s32 speed;
    s32 facingTarget;
    s32 pushRetention;
    s32 gridCell;

    p->prevPosition = p->position;
    p->prevCenterPosition = p->centerPosition;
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
    if (p->steerSpeed != 0 && p->position.y == p->floorY) {
        p->steerSpeed = p->steerSpeed * 0xA0 / 256;
        p->steerVx = -(rcos(facingTarget) * p->steerSpeed) >> 12;
        p->steerVz = -(rsin(facingTarget) * p->steerSpeed) >> 12;
        p->vx += p->steerVx;
        p->vy += p->steerVy;
        p->vz += p->steerVz;
    }
    if (g_BattleAiTargetDistance >= 0x281 && g_BattleRubberBandEnabled != 0) {
        Vec4 delta;

        delta.x = p->pTarget->position.x;
        delta.y = p->pTarget->position.y;
        delta.z = p->pTarget->position.z;
        delta.x -= p->position.x;
        delta.y -= p->position.y;
        delta.z -= p->position.z;
        delta.x /= 48;
        delta.y /= 48;
        delta.z /= 48;
        p->vx += delta.x;
        p->vy += delta.y;
        p->vz += delta.z;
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


extern s32 BattleVectorDistance2D(Vec4*, Vec4*);

// Returns the index of the edge the segment pFrom..pTo meets, and writes the
// edge's vector to *ppEdge.
s32 BattleActorSelectEdgeForSegment(Vec4* pFrom, Vec4* pTo, BattleActor* pEdges, Vec4** ppEdge) {
    s32 dz;
    s32 dx;
    s32 side0;
    s32 side1;
    s32 side2;
    s32 prod1;
    s32 prod2;

    dz = pFrom->z - pTo->z;
    dx = pTo->x - pFrom->x;
    side0 = dz * pEdges->prevPosition.x + dx * pEdges->prevPosition.z + pFrom->x * pTo->z - pTo->x * pFrom->z;
    side1 = dz * pEdges->baseVertexPos.x + dx * pEdges->baseVertexPos.z + pFrom->x * pTo->z - pTo->x * pFrom->z;
    side2 = dz * pEdges->centerPosition.x + dx * pEdges->centerPosition.z + pFrom->x * pTo->z - pTo->x * pFrom->z;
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
            if (BattleVectorDistance2D(&pEdges->centerPosition, pFrom) < dist92C) {
                *ppEdge = &pEdges->baseVertexPos;
            } else {
                *ppEdge = &pEdges->centerPosition;
            }
            return 0;
        }
        *ppEdge = &pEdges->baseVertexPos;
        return 1;
    }
    if (prod2 < 0) {
        *ppEdge = &pEdges->centerPosition;
        return 2;
    }
    {
        s32 dist92C = BattleVectorDistance2D(&pEdges->baseVertexPos, pFrom);
        if (dist92C < BattleVectorDistance2D(&pEdges->centerPosition, pFrom)) {
            *ppEdge = &pEdges->baseVertexPos;
        } else {
            *ppEdge = &pEdges->centerPosition;
        }
    }
    return 3;
}
