#include "common.h"
#include "psyq/libgte.h"
#include "psyq/gtemac.h"
#include "psyq/inline_c.h"
#include "psyq/rand.h"
#include "battling/actor.h"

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

/* Battle actor layout, recovered from the offsets this unit touches. */
typedef struct {
    /* 0x00 */ s32 vx;
    /* 0x04 */ s32 vy;
    /* 0x08 */ s32 vz;
    /* 0x0C */ s32 w;
} BattleQuad; // Size: 0x10

/* 0x44 is read and written as one word and its upper bytes one at a time. */
typedef union {
    /* 0x0 */ u32 flags;
    struct {
        /* 0x0 */ u8 unk44;
        /* 0x1 */ u8 state;
        /* 0x2 */ u8 actionId;
        /* 0x3 */ u8 gaugePercent;
    } byte;
} BattleSlotFlags; // Size: 0x4

typedef struct {
    /* 0x00 */ BattleQuad pos;
    /* 0x10 */ BattleQuad prevPos;
    /* 0x20 */ BattleQuad endPos;
    /* 0x30 */ BattleQuad prevEndPos;
    /* 0x40 */ u8 soundId[0x3];
    /* 0x43 */ u8 partIndex;
    /* 0x44 */ BattleSlotFlags slotFlags;
    /* 0x48 */ u8 updatedFrame;
    /* 0x4C */ s32 key;
    /* 0x50 */ s32 pActionEntry;
} BattleActorSlot; // Size: 0x54

typedef struct {
    /* 0x0 */ s16 x;
    /* 0x2 */ s16 y;
    /* 0x4 */ s16 z;
    /* 0x6 */ u16 flags;
    /* 0x8 */ u8 index;
    /* 0x9 */ u8 frameDelta;
    /* 0xA */ u8 frameLimit;
} BattleActorState;

typedef struct {
    /* 0x0 */ u8 pad0[0x6];
    /* 0x6 */ u16 flags;
    /* 0x8 */ u8 index;
    /* 0x9 */ u8 frameDelta;
    /* 0xA */ u8 frameLimit;
} BattleActorAnimData;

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

/* The model object's part tables. */
typedef struct {
    /* 0x0 */ s16 count;
    /* 0x2 */ u8 pad02[0x2];
    /* 0x4 */ BattlePart **pParts;
    /* 0x8 */ BattlePartAnim *pAnims;
} BattleModel;

/* Actor+0x5C points at this wrapper; its 0x4 field is the model object. */
typedef struct {
    /* 0x0 */ u8 pad0[0x4];
    /* 0x4 */ BattleModel *pModel;
} BattleModelLink; // Size: 0x8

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

/* One of the 0x44-byte effect slots the actor owns at +0x64C; src/battling/
   main/misc4.c clears the same records (in-use byte and life). */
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

typedef struct Actor Actor;
struct Actor {
    /* 0x000 */ s32 x;
    /* 0x004 */ s32 y;
    /* 0x008 */ s32 z;
    /* 0x00C */ u8 pad0C[0x40];
    /* 0x04C */ u8 partIndex;
    /* 0x04D */ u8 pad4D;
    /* 0x04E */ u8 prevPartIndex;
    /* 0x04F */ u8 animSpeed;
    /* 0x050 */ s16 lastFrame;
    /* 0x052 */ u8 animSpeedBonus;
    /* 0x053 */ u8 pad53;
    /* 0x054 */ s32 angle;
    /* 0x058 */ u8 pad58[0x4];
    /* 0x05C */ BattleModelLink *pModelLink;
    /* 0x060 */ u8 pad60[0x1C];
    /* 0x07C */ BattlePartTiming *pPartTimings;
    /* 0x080 */ u8 pad80[0x4];
    /* 0x084 */ s32 pActionEntry;
    /* 0x088 */ u8 pad88[0x2C];
    /* 0x0B4 */ s16 gaugeValue;
    /* 0x0B6 */ u16 gaugePoints;
    /* 0x0B8 */ u8 padB8[0x2];
    /* 0x0BA */ s16 gaugeLevel;
    /* 0x0BC */ s16 gaugeMax;
    /* 0x0BE */ s16 breakThresholdOffset;
    /* 0x0C0 */ u8 padC0[0x10];
    /* 0x0D0 */ u32 flags;
    /* 0x0D4 */ u8 padD4[0x4];
    /* 0x0D8 */ Actor *pTarget;
    /* 0x0DC */ u8 padDC[0x28];
    /* 0x104 */ BattleActorSlot slots[16];
    /* 0x644 */ u32 gaugePercent;
    /* 0x648 */ u8 pad648[0x4];
    /* 0x64C */ BattleEffectSlot effectSlots[8];
    /* 0x86C */ u8 pad86C[0x88];
    /* 0x8F4 */ s32 nearestEffectDistance;
    /* 0x8F8 */ BattleEffectSlot *pNearestEffect;
    /* 0x8FC */ u8 *pScript;
    /* 0x900 */ s16 *pModelScriptOffsets; // one script offset per model index
    /* 0x904 */ u8 *pVisiblePartIndices;
    /* 0x908 */ u8 visiblePartCount;
    /* 0x909 */ u8 typeId;
    /* 0x90A */ u8 pad90A[0x4];
    /* 0x90E */ u8 savedModelIndex;
    /* 0x90F */ u8 pad90F[0x3D];
    /* 0x94C */ VECTOR midPosition;
    /* 0x95C */ u8 pad95C[0x3C];
    /* 0x998 */ s16 animFrame;
    /* 0x99A */ s16 frameDelta;
    /* 0x99C */ s16 frameLimit;
    /* 0x99E */ s16 frameAccum;
    /* 0x9A0 */ u8 pad9A0[0xC2C];
    /* 0x15CC */ BattleActorState *pState;
    /* 0x15D0 */ BattleActorAnimData *pAnimData;
    /* 0x15D4 */ u8 effectColor;
    /* 0x15D5 */ u8 pad15D5[0x17];
    /* 0x15EC */ s16 unk15EC;
    /* 0x15EE */ s16 unk15EE;
    /* 0x15F0 */ u8 pad15F0[0x2];
    /* 0x15F2 */ s16 speedScale;
    /* 0x15F4 */ u8 pad15F4[0xC];
    /* 0x1600 */ u8 *pActionData;
    /* 0x1604 */ u8 pad1604[0x50];
    /* 0x1654 */ s32 gaugeLevelsMode1;
    /* 0x1658 */ s32 gaugeLevelsMode2;
}; // Size: unknown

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

/* Hand-written assembly, down to the nop after its return: the shaded grid renderer saves
   registers below $sp without a frame and has unpadded GTE commands and `add`. */
INCLUDE_ASM("asm/battling/nonmatchings/main/misc2", func_80072D18);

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

INCLUDE_ASM("asm/battling/nonmatchings/main/misc2", func_8007313C);

/* Hand-written assembly: hand-scheduled GTE loads and MVMVAs, temps $t1-$t6 with $v0/$v1 free. */
INCLUDE_ASM("asm/battling/nonmatchings/main/misc2", func_800731F8);

/* Hand-written assembly: a leaf whose word-copy loop runs through $t0 with $v0 free. */
INCLUDE_ASM("asm/battling/nonmatchings/main/misc2", func_800732AC);







extern BattleEffect *BattleEffectCreateWorkKind(s32, s32);
extern void BattleEffectAllocEntries(BattleEffect *, s32);
extern BattleEffect *g_BattleEffect;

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

extern s32 g_BattleEffectEntryCount;
/* One vector; misc3 writes it whole. */
extern VECTOR g_BattleEffectPos;
extern MATRIX g_BattleBaseMatrix;
extern void BattleEffectSpawnEntries(BattleEffect *, MATRIX *, s32);
extern void BattleEffectUpdateEntries(BattleEffect *, u8 *, MATRIX *);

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

extern BattleEffectTemplate g_BattleEffectTemplateTable[];
extern void BattleNormalizeVectorToShort(VECTOR *, SVECTOR *);
extern void BattlePlayActorSoundPair(u8 *, s32, void *, s32);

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
    toTarget.vx = pTarget->x - pPos->vx;
    toTarget.vy = pTarget->y - pPos->vy - 0x90;
    toTarget.vz = pTarget->z - pPos->vz;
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
extern s32 g_BattleFrameCounter;
extern void BattleEffectAddLineSlot(s32, void *, s32, s32);
extern void BattleEffectAddSlotFromVector(void *, s32);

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

extern void BattleEffectSetColor(u8 *);
extern s32 BattleGetFloorHeightAtPosition(VECTOR *, s32);
extern s32 BattleVectorLength(VECTOR *);
extern void BattleQueueLineQuad(VECTOR *, VECTOR *, CVECTOR *);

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
    BattlePart *pPart = pActor->pModelLink->pModel->pParts[partIndex];

    if (vertexNumber != 0 && pPart->type == BATTLE_PART_TYPE_MATRIX) {
        gte_SetRotMatrix_gpr(&pPart->matrix);
        gte_ldv0(&pPart->pDraw->pMesh->pVerts[vertexNumber - 1]);
        gte_mvmva(1, 0, 0, 0, 0);
        gte_stlvnl(pOut);
        pOut->vx += pActor->x;
        pOut->vy += pActor->y;
        pOut->vz += pActor->z;
    } else {
        pOut->vx = pPart->matrix.t[0] + pActor->x;
        pOut->vy = pPart->matrix.t[1] + pActor->y;
        pOut->vz = pPart->matrix.t[2] + pActor->z;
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

extern s32 g_BattleSlotStoreCount;

void BattleStoreSlotPositions(BattleQuad *pPos, BattleQuad *pEndPos, s32 single, u8 *pEntry, BattleActorSlot *pSlot,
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














extern s32 g_BattleMode;
extern void BattlePlaySoundEffectById(s32);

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




extern s32 g_BattleFrameCounter;
extern s32 g_BattleGaugeHighlightValue;
/* Per-side gauge record; the later fields are separate D_ symbols in the
   symbol table (0x80096FBC/FC0/FC4/FC8). misc3 and misc4 declare the same
   0x14-byte record. */
typedef struct {
    /* 0x00 */ u32 value;
    /* 0x04 */ u8 percent;
    /* 0x05 */ u8 pad5[0x3];
    /* 0x08 */ u32 prevValue;
    /* 0x0C */ u32 frameStart;
    /* 0x10 */ u32 frameCurrent;
} BattleSlotGauge; // Size: 0x14

extern BattleSlotGauge g_BattleSlotGauges[];
extern s32 BattleEffectPackKey(s32, u8, s16, s32);
extern void BattleEffectAddBeamSlot(s32, void *, void *, s32);
extern void BattleEffectQueueLineByType(VECTOR *, VECTOR *, s32);
extern void BattleEffectAddLineSlot(s32, void *, s32, s32);
extern void BattleEffectAddSlotFromVector(void *, s32);
extern void BattleResetMessageQueue(Actor *);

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
        if (((u8 *)pActor->pActionEntry)[2] != 0 && (pEntry[1] & 0x40) == 0) {
            BattleEffectAddLineSlot(BATTLE_ACTOR_SIDE(pActor), &posA, key, 0);
        }
        posB = posA;
        single = 1;
    } else {
        BattleTransformEntryVertex(pActor, pEntry[2], *(s16 *)(pEntry + 4), &posA);
        BattleTransformEntryVertex(pActor, pEntry[3], *(s16 *)(pEntry + 6), &posB);
        if (((u8 *)pActor->pActionEntry)[2] != 0 && (pEntry[1] & 0x40) == 0) {
            BattleEffectAddBeamSlot(BATTLE_ACTOR_SIDE(pActor), &posA, &posB, key);
        }
        single = 0;
    }
    if (active == 0) {
        return;
    }
    if (pEntry[1] == 0x20) {
        if ((BattleAccumulateGaugePoints(pActor, pActor->breakThresholdOffset, 1) != 0 && BattleGetScreenMode() != 4) ||
            (BattleGetScreenMode() == 4 && (pActor->pAnimData->flags & 0x8000) != 0)) {
            if (single == 0) {
                posA.vx = (posA.vx + posB.vx) / 2;
                posA.vy = (posA.vy + posB.vy) / 2;
                posA.vz = (posA.vz + posB.vz) / 2;
            }
            BattleSpawnEffectSlot(&posA, 0, pActor, 0, pActor->pActionData[0x18], key);
            BattleResetMessageQueue(pActor);
            pActor->pState->flags |= 0x8000;
        } else {
            BattleEffectAddSlotFromVector(&posA, 9);
            BattleResetMessageQueue(pActor);
            pActor->pState->flags &= 0x7FFF;
        }
        g_BattleSlotGauges[BATTLE_ACTOR_SIDE(pActor)].frameStart = g_BattleSlotGauges[BATTLE_ACTOR_SIDE(pActor)].frameCurrent = pActor->frameAccum;
        g_BattleSlotGauges[BATTLE_ACTOR_SIDE(pActor)].value = g_BattleSlotGauges[BATTLE_ACTOR_SIDE(pActor)].prevValue = g_BattleGaugeHighlightValue;
        g_BattleSlotGauges[BATTLE_ACTOR_SIDE(pActor)].percent = pActor->pActionData[0x18];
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

/* One step of a part's script timeline: the entry at offset is active from
   frame start to frame end. A start of 0xFF ends the list. */
typedef struct {
    /* 0x0 */ u8 start;
    /* 0x1 */ u8 end;
    /* 0x2 */ s16 offset;
} BattleScriptStep; // Size: 0x4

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

extern void BattlePlaySoundEffectByIdx(Actor *, s32, u8 *, s32);
extern void BattleActorApplyCenterPosition(Actor *);
extern void BattleCommitSlotStates(Actor *);
void BattleActorSpawnScriptEffect(Actor *pActor, u8 *pEntry);
void BattleActorProcessScriptAttack(Actor *pActor, u8 *pEntry, s32 active);

/* Runs the part's script timeline over count frames from frame. i holds the
   part index, then the script offset, then the list index: separate locals
   allocate differently from retail. */
void BattleActorRunModelScript(Actor *pActor, s16 frame, s16 count) {
    struct {
        u8 unk0[0x10]; // retail addresses the list 0x10 into a local record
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
        i = pActor->partIndex;
        i = pActor->pModelScriptOffsets[i];
        if (i != 0) {
            soundsPlayed = 0;
            g_BattleSlotStoreCount = 0;
            pStep = (BattleScriptStep *)(pActor->pScript + i);
            for (count--; count != -1; count--) {
                BattleScriptStep *p = pStep;

                while (p->start != BATTLE_SCRIPT_STEP_END) {
                    if (frame >= p->start && p->end >= frame) {
                        pEntry = pActor->pScript + p->offset;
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
                            pActor->pModelLink->pModel->pParts[pEntry[1]]->pDraw->flags |= BATTLE_PART_DRAW_VISIBLE;
                            break;
                        case BATTLE_SCRIPT_HIDE_PART:
                            pActor->pModelLink->pModel->pParts[pEntry[1]]->pDraw->flags &= ~BATTLE_PART_DRAW_VISIBLE;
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
    BattlePart **pParts = pActor->pModelLink->pModel->pParts;
    s32 i;

    for (i = 0; i < pActor->pModelLink->pModel->count; i++) {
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



extern void BattleActorRunModelScript(Actor *, s16, s16);
extern void BattleResetPartAnim(BattlePartAnim *);
extern s32 BattleStepPartAnim(BattlePartAnim *, s32, s32);
extern BattlePartMode g_BattlePartModeTable[];

void BattleActorApplyAnimationCommand(Actor *pActor) {
    BattleActorState *pState = pActor->pState;
    BattleActorAnimData *pData = pActor->pAnimData;
    BattlePartAnim *pAnim;

    pActor->x = pState->x;
    pActor->y = pState->y;
    pActor->z = pState->z;
    pActor->partIndex = pData->index;
    pActor->angle = (pState->flags << 20) >> 20;
    pAnim = &pActor->pModelLink->pModel->pAnims[pData->index];
    if (pData->flags & 0x1000) {
        BattleUpdatePartDrawFlags(pActor);
        BattleResetPartAnim(pAnim);
    }
    BattleActorRunModelScript(pActor, pAnim->frame, pActor->pAnimData->frameDelta);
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
    pState->x = pActor->x;
    pState->y = pActor->y;
    pState->z = pActor->z;
    pState->index = pActor->partIndex;
    pMode = &g_BattlePartModeTable[pActor->partIndex];
    pAnim = &pActor->pModelLink->pModel->pAnims[pActor->partIndex];
    pState->flags &= ~0x1000;
    partIndex = pActor->partIndex;
    if ((u8)partIndex != pActor->prevPartIndex || (pActor->flags & 0x10000000) != 0) {
        pMode = &g_BattlePartModeTable[partIndex];
        pActor->prevPartIndex = partIndex;
        pActor->flags = (pActor->flags | 0x1000) & ~0x800;
        if ((pActor->flags & 0x10000000) == 0) {
            pActor->frameLimit = pActor->pPartTimings[pActor->partIndex].frameLimit;
        }
        if (pActor->flags & 0x02000000) {
            pActor->frameLimit = 1;
            pActor->flags &= ~0x02000000;
        }
        pActor->animSpeed = (pActor->pPartTimings[pActor->partIndex].animSpeed * pActor->speedScale) / 256;
        pAnim = &pActor->pModelLink->pModel->pAnims[pActor->partIndex];
        BattleUpdatePartDrawFlags(pActor);
        BattleResetPartAnim(pAnim);
        pActor->frameAccum = 0;
        pActor->lastFrame = -1;
        pActor->flags &= ~0x10000000;
        pState->flags |= 0x1000;
        if (pMode->mode == 2) {
            pActor->savedModelIndex = pActor->partIndex;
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
    pActor->frameDelta = frames;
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
                    pActor->partIndex = pMode->next;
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
                pActor->partIndex = pMode->next;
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
                pActor->partIndex = pMode->next;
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
extern Actor g_BattleActor1;
extern s32 g_BattleActor1Message12Count;
extern s32 g_BattleActor1Message3Count;
extern u8 g_BattleResultCode;
extern s32 BattleIsGaugeAboveFraction(Actor *, s32);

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
    if (g_BattleActor1Message12Count == 0 && g_BattleActor1Message3Count == 0) {
        g_BattleResultCode = 0x88;
        return;
    }
    if (g_BattleActor1Message3Count == 0) {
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

/* Load-bearing spellings: the two down counters are unbounded-ARRAY externs (a
   scalar makes maspsx emit the bare `sw sym` macro instead of lui/addiu through
   a saved register), and the facing-angle tail reads the actor positions through
   a BattleQuad view - the raw `*(s32 *)(p + 0)` form makes gcc order the two x
   loads after the g_BattleActorDistance2D store. */
extern s32 g_BattleTransitionFrames;
extern u8 g_BattleIsEventBattle;
extern u8 g_BattleReinitFlag;
extern u8 g_BattleReinitValue;
extern s32 g_BattleRoundOver;
extern s32 g_BattleRoundOverFrames;
extern s32 g_BattleResultSide;
extern s32 g_BattleBothCombatantsDownCount;
extern u8 g_BattleInputEnabled;
extern u16 g_BattleCombatant0DownCount[];
extern u8 g_BattleTextPadIndex;
extern s32 g_BattleMode;
extern u16 g_BattleCombatant1DownCount[];
extern s32 g_BattlePromptTimer;
extern u8 g_BattleRubberBandEnabled;
extern s32 g_BattleRoundNumber;
extern s32 g_BattleAiTargetDistance;
extern s32 g_BattleActorDistance2D;
extern s32 g_BattleFacingAngle;
extern u8 g_StrBattleDebugGm[];
extern u8 g_StrBattleDebugFin[];
extern u8 g_StrBattleDrawGame[];
extern u8 g_StrBattleKnockOut[];
extern u8 g_StrBattleDebug00[];
extern u8 g_StrBattleDebug11[];
extern u8 g_StrBattleDebugCtrl[];
extern u8 g_StrBattleFight[];
extern u8 g_StrBattleStart[];
extern u8 g_StrBattleEmpty[];
extern u8 g_StrBattleRubberBandMode[];
extern u8 g_StrBattleReady[];
extern u8 g_StrBattleRubberBandBattle[];
extern u8 g_StrBattlePractice[];
extern u8 g_StrBattleRoundFormat[];
extern void BattleSetTextCursor(s32, s32);
extern s32 BattleCheckPositionPastMapCenter(u8 *);
extern void BattleStartEvent(void);
extern void BattleSetScreenMode(s32);
extern void BattleDrawTextCentered(u8 *);
extern void BattleMarkSlotAndQueueIfAllMarked(s32);
extern s32 BattleGetScreenMode(void);
extern s32 Sprintf(char *, char *, ...);
extern s32 BattleVectorDistance(u8 *, u8 *);
extern s32 BattleVectorDistance2D(u8 *, u8 *);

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
            printf(g_StrBattleDebugGm);
            HeapAlloc(1, 0);
            printf(g_StrBattleDebugFin);
        }
        if (g_BattleResultSide == 2) {
            BattleDrawTextCentered(g_StrBattleDrawGame);
        } else {
            BattleDrawTextCentered(g_StrBattleKnockOut);
        }
    } else if (pFirst->flags & 0x800000) {
        if (pSecond->flags & 0x800000) {
            g_BattleRoundOver = 1;
            g_BattleInputEnabled = 0;
            g_BattleResultSide = 2;
            g_BattleBothCombatantsDownCount++;
        } else {
            u32 flags;

            g_BattleCombatant0DownCount[0]++;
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
        g_BattleCombatant1DownCount[0]++;
        g_BattleRoundOver = 1;
        g_BattleInputEnabled = 0;
        g_BattleResultSide = 0;
        g_BattleTextPadIndex = 0;
        BattleSetResultCode(1);
        if ((pSecond->flags & 0x40) && g_BattleMode != 3) {
            printf(g_StrBattleDebug00);
            HeapAlloc(1, 2);
            printf(g_StrBattleDebugFin);
            BattleMarkSlotAndQueueIfAllMarked(pSecond->typeId);
            printf(g_StrBattleDebug11);
            HeapAlloc(1, 2);
            printf(g_StrBattleDebugCtrl);
        }
    }
    if (g_BattlePromptTimer != 0) {
        if (g_BattlePromptTimer < 0x1E) {
            if (BattleGetScreenMode() != 7 && g_BattleMode != 4) {
                BattleDrawTextCentered(g_StrBattleFight);
            }
            g_BattleInputEnabled = 1;
        } else if (g_BattlePromptTimer < 0x3C) {
            if (BattleGetScreenMode() != 7) {
                if (g_BattleMode == 4) {
                    BattleDrawTextCentered(g_StrBattleStart);
                    if (g_BattleRubberBandEnabled != 0) {
                        BattleDrawTextCentered(g_StrBattleEmpty);
                        BattleDrawTextCentered(g_StrBattleRubberBandMode);
                    }
                } else {
                    BattleDrawTextCentered(g_StrBattleReady);
                    if (g_BattleRubberBandEnabled != 0) {
                        BattleDrawTextCentered(g_StrBattleEmpty);
                        BattleDrawTextCentered(g_StrBattleRubberBandBattle);
                    }
                }
            }
        } else {
            if (BattleGetScreenMode() != 7) {
                if (g_BattleMode == 4) {
                    BattleDrawTextCentered(g_StrBattlePractice);
                    if (g_BattleRubberBandEnabled != 0) {
                        BattleDrawTextCentered(g_StrBattleEmpty);
                        BattleDrawTextCentered(g_StrBattleRubberBandMode);
                    }
                } else {
                    Sprintf(text, g_StrBattleRoundFormat, g_BattleRoundNumber);
                    BattleDrawTextCentered(text);
                    if (g_BattleRubberBandEnabled != 0) {
                        BattleDrawTextCentered(g_StrBattleEmpty);
                        BattleDrawTextCentered(g_StrBattleRubberBandBattle);
                    }
                }
            }
        }
        g_BattlePromptTimer--;
    }
    g_BattleAiTargetDistance = BattleVectorDistance(pFirst, pSecond);
    g_BattleActorDistance2D = BattleVectorDistance2D(pFirst, pSecond);
    g_BattleFacingAngle = ratan2(((BattleQuad *)pFirst)->vx - ((BattleQuad *)pSecond)->vx,
                                 ((BattleQuad *)pFirst)->vz - ((BattleQuad *)pSecond)->vz);
}

s32 BattleComputeScaledFieldDelta(Actor *pActor, Actor *pOther, s32 scale) {
    return (pOther->unk15EC * scale) / 32 - pActor->unk15EE;
}
