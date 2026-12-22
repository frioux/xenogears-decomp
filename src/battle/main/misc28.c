#include "common.h"
#include "field/actor.h"
#include "battle/actor.h"
#include "psyq/libgpu.h"
#include "battle/sprite.h"
#include "battle/sprite.h"
#include "battle/state.h"
#include "battle/scene.h"

// An effect record is only drawn once its projected depth reaches this.
#define BATTLE_EFFECT_MIN_DRAW_DEPTH 64

// How much each colour channel drops per frame while a record fades out.
#define BATTLE_SHATTER_FADE_STEP 6

// 16.16 fixed point; the integer part is the high half of the word.
typedef union {
    /* 0x0 */ s32 value;
    struct {
        /* 0x0 */ s16 frac;
        /* 0x2 */ s16 whole;
    } parts;
} BattleFixed16; // Size: 0x4

typedef struct {
    /* 0x0 */ u8 tag[0x4]; // AddPrim links the prim here
    /* 0x4 */ u8 r;
    /* 0x5 */ u8 g;
    /* 0x6 */ u8 b;
    /* 0x7 */ u8 pad7;
    /* 0x8 */ long sxy[3][2]; // RotTransPers3 writes one projected screen pair per vertex
} BattleShatterPoly; // Size: 0x20

typedef struct {
    /* 0x00 */ u16 rotX; // the SVECTOR RotMatrix reads at 0x0 of the record in the draw pass
    /* 0x02 */ u16 rotY;
    /* 0x04 */ u16 rotZ;
    /* 0x06 */ u16 pad6;
    /* 0x08 */ u16 rotStepX; // added to rotX every update
    /* 0x0A */ u16 rotStepY;
    /* 0x0C */ u16 rotStepZ;
    /* 0x0E */ u16 padE;
    /* 0x10 */ s32 posX;
    /* 0x14 */ s32 posY;
    /* 0x18 */ s32 posZ;
    /* 0x1C */ u8 pad1C[0x4]; // the unused 4th word of the VECTOR TransMatrix reads at 0x10
    /* 0x20 */ u8 pad20[0x4];
    /* 0x24 */ BattleShatterPoly polys[2];
    /* 0x64 */ s32 timer;
    /* 0x68 */ BattleFixed16 velX;
    /* 0x6C */ BattleFixed16 velY;
    /* 0x70 */ BattleFixed16 velZ;
    /* 0x74 */ u8 pad74[0x4]; // the unused 4th word of the VECTOR the velocities form
    /* 0x78 */ s32 gravity;
} BattleShatterPiece; // Size: 0x7C

// One row of a record set: 20 records per row, 14 rows per set.
typedef BattleShatterPiece BattleShatterRow[20];

typedef struct {
    /* 0x00000 */ u8 unk00000[0x38];
    /* 0x00038 */ s32 frameCount; // zeroed by the spawner, incremented once per update pass
    /* 0x0003C */ BattleShatterPiece entries[2][14][20];
} BattleScreenShatter; // Size: 0x10F7C

typedef struct {
    /* 0x0 */ u8 unk0[0x4];
    /* 0x4 */ BattleScreenShatter *pTable;
} BattleShatterTask; // Size: 0x8

// What SpriteData.pAnimTask points at: first the sprite's timer entry, then at
// 0x1C the entry the per-frame draw pass hangs its callback on.
typedef struct {
    /* 0x00 */ u8 timerEntry[0x1C];
    /* 0x1C */ u8 drawEntry[0x1C];
} BattleSpriteTask; // Size: 0x38

extern void WorkListSetTaskCallback(void *pEntry, void *pCallback);
extern void WorkListRemoveTask(void *pEntry);
extern void TimerWorkListRemoveTask(void *pEntry);
extern u_int HeapFree(void* pMem);
extern void GfxQueueSpriteTileData(void *pArg);
extern void SpritePlayAnimation(SpriteData *pSpriteData, s32 animId);
extern SVECTOR g_BattleShatterUpperVertices[3];
extern SVECTOR g_BattleShatterLowerVertices[3];
extern void ReadGeomOffset(long *ofx, long *ofy);
extern long ReadGeomScreen(void);
extern void SetGeomOffset(long ofx, long ofy);
extern void SetGeomScreen(long h);
extern void SetRotMatrix(MATRIX *m);
extern void SetTransMatrix(MATRIX *m);
extern long RotTransPers3(SVECTOR *v0, SVECTOR *v1, SVECTOR *v2, long *sxy0, long *sxy1, long *sxy2, long *p, long *flag);
extern void AddPrim(void *ot, void *p);
extern void BattleDrawShatter(BattleShatterTask *pTask);
extern u_long *g_GfxCurOT;
extern void SpriteDrawModelPartsInBaseMatrix(void *pTask);
extern long ratan2(long y, long x);
extern void ModelLoadImageList(void *pImg, s32 arg1, s32 arg2, s32 arg3);
extern s32 WorkListsAddTasks(s32 allocSize, s32 pData, void *pFn1, void *pFn2, void *pFn3);
// Some declarations here name an object by this unit's own view type, where the definition has another.
extern void BattleInitScreenShatter(s32 pWork);
extern void BattleCreateShatterTask(void);
extern void BattleUpdateShatter(BattleShatterTask *pTask);
extern void BattleDrawShatterTask(BattleShatterTask *pTask);
extern void BattleDestroyShatterTask(u8 *pTask);
extern s16 SpriteComputeAngleFromPoints(DVECTOR from, DVECTOR to);
extern s32 SpriteScaleValue(void *pSprite, s32 value);
extern void func_801FC4C4(void *pArg0, void *pArg1, void *pBase, s32 arg3, s32 arg4, s32 arg5, s32 arg6, s32 arg7);
extern void SpriteSetDirection(BattleSpriteState *pActor, s16 direction);
extern void SpriteSetFacing(SpriteData* pSpriteData, s32 animId);
extern void SpriteSetSVec(SVECTOR *pVector, s16 x, s16 y, s16 z);
extern void func_801FC53C(void *pArg, s32 arg1, s32 arg2, s32 arg3, s32 arg4, s32 arg5, s32 arg6);
void BattleScriptUploadTextures(s32 unused, u8 *pArgs) {
    s32 pad[3];
    u8 *pData;

    pData = pArgs + ((((s8 *)pArgs)[1] << 8) | pArgs[0]);
    pad[0] = 0;
    pad[1] = 0;
    pad[2] = 0;
    ModelLoadImageList(pData, 0, 0, 0);
}
void BattleSetSpriteModelPartsDraw(SpriteData *pSprite) {
    BattleSpriteTask *pTask;

    pTask = pSprite->pAnimTask;
    WorkListSetTaskCallback(&pTask->drawEntry, SpriteDrawModelPartsInBaseMatrix);
}
void BattleScriptOffsetFrameCluts(BattleSpriteState *pActor, u8 *pArgs) {
    SpriteFrameData *pFrame;
    u8 frameCount;
    s16 i;
    u16 clut;
    s32 xOffset;
    s32 yOffset;
    s32 clutX;
    s32 clutY;

    frameCount = pActor->frameCountAndFlags >> 2;
    pFrame = pActor->pBase->pCurRenderFramesData;
    for (i = 0; i != frameCount; i++) {
        clut = pFrame->clutID;
        xOffset = pArgs[0];
        yOffset = pArgs[1];
        clutX = clut & 0x3F;
        clutY = (clut >> 6) & 0x1FF;
        clutX += xOffset;
        clutY += yOffset;
        pFrame->clutID = clutX | (clutY << 6);
        pFrame++;
    }
}
void BattleScriptPlaySpriteAnimation(s32 unused, u8 *pArgs) {
    SpritePlayAnimation(g_BattleStateWork.slotSprites[pArgs[1]], pArgs[0]);
}
// The actor's own position goes through s32 locals so the loads stay signed
// (retail reads targetPosition with lhu and its own position with lh).
void BattleActorFaceTarget(BattleSpriteState *pActor) {
    DVECTOR from;
    DVECTOR target;
    s32 x;
    s32 z;
    s16 angle;

    x = pActor->position.xWhole;
    from.vx = x;
    z = pActor->position.zWhole;
    from.vy = z;
    target.vx = pActor->targetPosition.x;
    target.vy = pActor->targetPosition.z;
    angle = SpriteComputeAngleFromPoints(target, from);
    SpriteSetDirection(pActor, angle);
    SpriteSetFacing(pActor, angle);
}

void BattleSteerActorStepTowardTarget(BattleSpriteState *pSprite, u8 *pArgs) {
    SVECTOR targetRot;
    SVECTOR curRot;
    VECTOR diff;
    VECTOR sq;
    VECTOR velocity;
    SVECTOR speedVec;
    MATRIX mtx;
    VECTOR out;
    s32 speed;
    s32 targetLen;
    s32 velocityLen;
    s32 turnRate;
    s16 delta;
    s16 turn;

    diff.vx = pSprite->targetPosition.x - pSprite->position.xWhole;
    diff.vy = pSprite->targetPosition.y - pSprite->position.yWhole;
    diff.vz = pSprite->targetPosition.z - pSprite->position.zWhole;
    Square0(&diff, &sq);
    targetLen = SquareRoot0(sq.vx + sq.vz);
    targetRot.vy = -ratan2(diff.vz, diff.vx);
    targetRot.vz = ratan2(diff.vy, (s16)targetLen);
    targetRot.vx = 0;

    velocity.vx = pSprite->step.x >> 7;
    velocity.vy = pSprite->step.y >> 7;
    velocity.vz = pSprite->step.z >> 7;
    Square0(&velocity, &sq);
    speed = SquareRoot0(sq.vy + sq.vx + sq.vz);
    velocityLen = SquareRoot0(sq.vx + sq.vz);
    curRot.vy = -ratan2(velocity.vz, velocity.vx);
    curRot.vz = ratan2(velocity.vy, (s16)velocityLen);
    curRot.vx = 0;

    turnRate = pArgs[0] << 2;
    delta = ((u16)targetRot.vy - (u16)curRot.vy << 20) >> 20;
    turn = delta;
    if (abs(delta) > turnRate) {
        if (delta < 0) {
            turn = -turnRate;
        } else {
            turn = turnRate;
        }
    }
    curRot.vy += turn;

    delta = ((u16)targetRot.vz - (u16)curRot.vz << 20) >> 20;
    turn = delta;
    if (abs(delta) > turnRate) {
        if (delta < 0) {
            turn = -turnRate;
        } else {
            turn = turnRate;
        }
    }
    curRot.vz += turn;

    SpriteSetSVec(&speedVec, (s16)speed, 0, 0);
    RotMatrix(&curRot, &mtx);
    ApplyMatrix(&mtx, &speedVec, &out);
    pSprite->step.x = out.vx << 7;
    pSprite->step.y = out.vy << 7;
    pSprite->step.z = out.vz << 7;
}

void BattleActorSetStepTowardTarget(BattleSpriteState *pSprite) {
    SVECTOR rot;
    VECTOR diff;
    VECTOR sq;
    SVECTOR vec;
    MATRIX mtx;
    VECTOR out;
    s32 len;
    s16 zero;

    zero = 0;
    diff.vx = pSprite->targetPosition.x - pSprite->position.xWhole;
    diff.vy = pSprite->targetPosition.y - pSprite->position.yWhole;
    diff.vz = pSprite->targetPosition.z - pSprite->position.zWhole;
    Square0(&diff, &sq);
    len = SquareRoot0(sq.vx + sq.vz);
    rot.vy = -ratan2(diff.vz, diff.vx);
    rot.vz = ratan2(diff.vy, len);
    rot.vx = 0;
    pSprite->direction = rot.vy;
    SpriteSetSVec(&vec, (pSprite->moveSpeed << 9) >> 16, zero, zero);
    RotMatrix(&rot, &mtx);
    ApplyMatrix(&mtx, &vec, &out);
    pSprite->step.x = out.vx << 7;
    pSprite->step.y = out.vy << 7;
    pSprite->step.z = out.vz << 7;
}
void BattleScriptLoadFixed3(u32 *pOut, s8 *pArgs) {
    pArgs += (pArgs[1] << 8) | (u8)pArgs[0];
    pOut[0] = ((pArgs[1] << 8) | (u8)pArgs[0]) << 16;
    pOut[1] = ((pArgs[3] << 8) | (u8)pArgs[2]) << 16;
    pOut[2] = ((pArgs[5] << 8) | (u8)pArgs[4]) << 16;
}
void BattleReadScriptHalfwords3(u16 *pOut, s8 *pArgs) {
    s32 x;
    s32 y;
    s32 z;

    pArgs += (pArgs[1] << 8) | (u8)pArgs[0];
    x = (pArgs[1] * 256) | (u8)pArgs[0];
    pOut[0] = x;
    y = (pArgs[3] * 256) | (u8)pArgs[2];
    pOut[1] = y;
    z = (pArgs[5] * 256) | (u8)pArgs[4];
    pOut[2] = z;
}
void BattleScriptAddHalfwords3(u16 *pOut, s8 *pArgs) {
    s32 value;

    pArgs += (pArgs[1] << 8) | (u8)pArgs[0];
    value = (pArgs[1] << 8) | (u8)pArgs[0];
    pOut[0] += value;
    value = (pArgs[3] << 8) | (u8)pArgs[2];
    pOut[1] += value;
    value = (pArgs[5] << 8) | (u8)pArgs[4];
    pOut[2] += value;
}
void BattleActorCopyLinkedStep(SpriteData *pSprite) {
    SpriteData *pSrc;

    pSrc = pSprite->pLinkedSprite;
    pSprite->step.x = pSrc->step.x;
    pSprite->step.y = pSrc->step.y;
    pSprite->step.z = pSrc->step.z;
}
void BattleScriptCall801FC4C4WithActorState(SpriteData *pSprite, s8 *pArg) {
    s32 x2;
    s8 *p;
    s32 x1;
    s32 x3;

    p = pArg + ((pArg[1] << 8) | (u8)pArg[0]);
    if (pSprite->extraScale != 0) {
        x1 = SpriteScaleValue(pSprite, (p[1] << 3) | (u8)p[0]) << 8;
        x2 = SpriteScaleValue(pSprite, (u8)p[2]) << 16;
        x3 = SpriteScaleValue(pSprite, (u8)p[3]) << 16;
    } else {
        x1 = ((p[1] << 3) | (u8)p[0]) << 5;
        x2 = (u8)p[2] << 13;
        x3 = (u8)p[3] << 13;
    }
    func_801FC4C4(pSprite->pBase->pDirTransforms, pSprite->pBase->pFramesData,
                  &pSprite->pBase->transformMatrix, x1, x2, x3, (u8)p[4] << 4, (u8)p[5] << 2);
    pSprite->pBase->pDirTransforms = NULL;
    pSprite->pBase->pFramesData = NULL;
    pSprite->pBase->pCurRenderFramesData = NULL;
}
void BattleScriptCall801FC53CWithScaledBytes(u8 *pArg, s8 *pArgs) {
    pArgs += (pArgs[1] << 8) | (u8)pArgs[0];
    func_801FC53C(pArg, (u8)pArgs[0] << 4, (u8)pArgs[1], pArgs[2] << 3, (u8)pArgs[3] << 3, pArgs[4] << 3, (u8)pArgs[5]);
}
void BattleStartScreenShatter(void) {
    RECT rect;

    rect.x = 0;
    rect.y = 0;
    rect.w = 0x140;
    rect.h = 0xE0;
    MoveImage(&rect, 0x2C0, 0x100);
    BattleCreateShatterTask();
}
void BattleSetRotationZFromVelocity(BattleSpriteState *pSprite) {
    pSprite->pBase->rotation.z = ratan2(pSprite->step.y >> 8, pSprite->step.x >> 8);
    pSprite->flags |= 0x10000000;
}
void BattleSetRotationXFromVelocity(BattleSpriteState *pSprite) {
    pSprite->pBase->rotation.x = ratan2(pSprite->step.z >> 8, pSprite->step.x >> 8);
    pSprite->flags |= 0x10000000;
}
void BattleSetRotationFromVelocity(BattleSpriteState *pSprite) {
    VECTOR vec;
    VECTOR sq;
    s32 len;

    vec.vx = pSprite->step.x >> 8;
    vec.vy = pSprite->step.y >> 8;
    vec.vz = pSprite->step.z >> 8;
    if (vec.vz == 0) {
        vec.vz = 4;
    }
    Square0(&vec, &sq);
    len = SquareRoot0(sq.vx + sq.vz);
    pSprite->pBase->rotation.y = -ratan2(vec.vz, vec.vx);
    pSprite->pBase->rotation.z = ratan2(vec.vy, len);
    pSprite->pBase->rotation.x = 0;
    pSprite->flags |= 0x10000000;
}
void BattleClearSpriteDirectionTransforms(SpriteData *pSprite) {
    s32 i;

    if (pSprite->pBase == NULL) {
        return;
    }
    if (pSprite->pBase->pDirTransforms == NULL) {
        return;
    }
    for (i = 0; i != 8; i++) {
        (i + pSprite->pBase->pDirTransforms->dirTransforms)->translationX = 0;
        (i + pSprite->pBase->pDirTransforms->dirTransforms)->translationY = 0;
        (i + pSprite->pBase->pDirTransforms->dirTransforms)->rotationX = 0;
        (i + pSprite->pBase->pDirTransforms->dirTransforms)->rotationY = 0;
        (i + pSprite->pBase->pDirTransforms->dirTransforms)->rotationZ = 0;
    }
    pSprite->pBase->offsetX = 0;
    pSprite->pBase->offsetY = 0;
}
void BattleActorRotateStepZ(BattleSpriteState *pSprite, s8 *pArgs) {
    SVECTOR rotation;
    MATRIX mtx;
    VECTOR vec;
    s16 zero;
    s32 z;

    zero = 0;
    z = pArgs[0] << 4;
    SpriteSetSVec(&rotation, zero, zero, z);
    RotMatrix(&rotation, &mtx);
    ApplyMatrixLV(&mtx, (VECTOR *)&pSprite->step, &vec);
    pSprite->step.x = vec.vx;
    pSprite->step.y = vec.vy;
    pSprite->step.z = vec.vz;
}
// Ages every live record of the table one frame: a record with a timer still
// running only counts down, the rest fade their colours toward the clamp, drift
// by their fixed-point velocity, spin by their step, and damp those velocities
// by a sixteenth of themselves before gravity is added back.
// The three velocities go through s32 temporaries: read straight into the
// SVECTOR gcc widens with lhu + sll/sra where retail sign-extends at the load.
// pRows is re-derived inside the middle loop because retail re-reads the spilled
// table pointer once per row set; hoisting it to the outer loop keeps the table
// in a register and loses retail's extra frame slot, reload and biv chain.
void BattleUpdateShatter(BattleShatterTask *pTask) {
    BattleScreenShatter *pTable;
    BattleShatterRow *pRows;
    BattleShatterPiece *pEntry;
    BattleShatterPoly *pColor;
    BattleStateWork *pState;
    SVECTOR vel;
    s32 vx;
    s32 vy;
    s32 vz;
    s32 i;
    s32 j;
    s32 k;

    pTable = pTask->pTable;
    pTable->frameCount++;
    for (i = 0; i != 2; i++) {
        for (j = 0; j != 14; j++) {
            // retail re-derives the row base from the spilled table once per row
            // set, and does it after the inner loop's counter is cleared
            for (k = 0, pRows = pTable->entries[i]; k != 20; k++) {
                pEntry = &pRows[j][k];
                if (pEntry->timer != 0) {
                    pEntry->timer--;
                    continue;
                }
                pState = &g_BattleStateWork;
                pColor = &pEntry->polys[pState->bufferIndex];
                pColor->r = SpriteColorAddClamp(pColor->r, -BATTLE_SHATTER_FADE_STEP);
                pColor->g = SpriteColorAddClamp(pColor->g, -BATTLE_SHATTER_FADE_STEP);
                pColor->b = SpriteColorAddClamp(pColor->b, -BATTLE_SHATTER_FADE_STEP);
                vx = pEntry->velX.parts.whole;
                vel.vx = vx;
                vy = pEntry->velY.parts.whole;
                vel.vy = vy;
                vz = pEntry->velZ.parts.whole;
                vel.vz = vz;
                pEntry->posX += vel.vx;
                pEntry->posY += vel.vy;
                pEntry->posZ += vel.vz;
                pEntry->rotX += pEntry->rotStepX;
                pEntry->rotY += pEntry->rotStepY;
                pEntry->rotZ += pEntry->rotStepZ;
                pEntry->velY.value -= pEntry->velY.value / 16;
                pEntry->velX.value -= pEntry->velX.value / 16;
                pEntry->velZ.value -= pEntry->velZ.value / 16;
                pEntry->velY.value += pEntry->gravity;
            }
        }
    }
}

void BattleDrawShatterTask(BattleShatterTask *pTask) {
    g_BattleSavedGfxOT = g_GfxCurOT;
    BattleDrawShatter(pTask);
}
/* Draws every live record of the effect table under its own 160/112/512 GTE
   setup: each record's rotation and position are transformed, and its
   colours[idx] prim (tag, r/g/b, then a screen pair per vertex at +8/+0x10/+0x18)
   is projected by RotTransPers3 and linked into the saved ordering table at
   depth >> 6.  A record whose posZ is nearer than 0x40 is skipped; the dimmer
   index is the state block's bufferIndex, and i selects the vertex
   set g_BattleShatterUpperVertices or g_BattleShatterLowerVertices.
   otIndex keeps the >> 6 ahead of the ordering-table load. */

void BattleDrawShatter(BattleShatterTask *pTask) {
    long geomOffset[2];
    MATRIX mtx;
    long depth;
    long flag;
    BattleScreenShatter *pTable;
    BattleShatterPiece *pEntry;
    BattleShatterPoly *pColor;
    SVECTOR *pVertices;
    BattleStateWork *pState;
    s32 screen;
    s32 otIndex;
    s32 i;
    s32 j;
    s32 k;

    pTable = pTask->pTable;
    ReadGeomOffset(geomOffset, geomOffset + 1);
    screen = ReadGeomScreen();
    SetGeomOffset(160, 112);
    SetGeomScreen(512);
    for (i = 0; i != 2; i++) {
        for (j = 0; j != 14; j++) {
            for (k = 0; k != 20; k++) {
                pEntry = &pTable->entries[i][j][k];
                pState = &g_BattleStateWork;
                pColor = &pEntry->polys[pState->bufferIndex];
                if (pEntry->posZ < BATTLE_EFFECT_MIN_DRAW_DEPTH) {
                    continue;
                }
                RotMatrix((SVECTOR *)pEntry, &mtx);
                TransMatrix(&mtx, (VECTOR *)&pEntry->posX);
                SetRotMatrix(&mtx);
                SetTransMatrix(&mtx);
                if (i == 0) {
                    pVertices = g_BattleShatterUpperVertices;
                } else {
                    pVertices = g_BattleShatterLowerVertices;
                }
                otIndex = RotTransPers3(pVertices, pVertices + 1, pVertices + 2, pColor->sxy[0],
                                        pColor->sxy[1], pColor->sxy[2], &depth, &flag) >> 6;
                AddPrim(g_BattleSavedGfxOT + otIndex, pColor);
            }
        }
    }
    SetGeomOffset(geomOffset[0], geomOffset[1]);
    SetGeomScreen(screen);
}

void BattleDrawSyncAndFree(void *p) {
    DrawSync(0);
    HeapFree(p);
}
void BattleDestroyShatterTask(u8 *pTask) {
    WorkListRemoveTask(pTask + 0x1C);
    TimerWorkListRemoveTask(pTask);
    GfxQueueSpriteTileData(pTask);
}
void BattleCreateShatterTask(void) {
    BattleInitScreenShatter(WorkListsAddTasks(0x10F7C, 0, BattleUpdateShatter, BattleDrawShatterTask, BattleDestroyShatterTask));
}
