#include "common.h"
#include "field/actor.h"
#include "battle/actor.h"
#include "psyq/libgpu.h"
#include "battle/state.h"
#include "battle/tasks.h"
#include "battle/scene.h"
#include "battle/script.h"
#include "system/graphics.h"
#include "system/memory.h"
#include "system/model.h"
#include "psyq/abs.h"

// An effect record is only drawn once its projected depth reaches this.
#define BATTLE_EFFECT_MIN_DRAW_DEPTH 64

// How much each colour channel drops per frame while a record fades out.
#define BATTLE_SHATTER_FADE_STEP 6

// One row of the pieces.
typedef BattleShatterPiece BattleShatterRow[BATTLE_SHATTER_COLS];

extern SVECTOR g_BattleShatterUpperVertices[3];
extern SVECTOR g_BattleShatterLowerVertices[3];
// Some declarations here name an object by this unit's own view type, where the definition has another.
extern void BattleCreateShatterTask(void);
extern void BattleDrawShatterTask(WorkListEntry *pTask);
extern void BattleDestroyShatterTask(BattleScreenShatter *pTask);
extern void BattleEffectCreateShatter(void *pArg0, void *pArg1, void *pBase, s32 arg3, s32 arg4, s32 arg5, s32 arg6, s32 arg7);
extern void SpriteSetDirection(BattleActorSprite *pActor, s16 direction);
extern void BattleEffectCreateWave(void *pArg, s32 arg1, s32 arg2, s32 arg3, s32 arg4, s32 arg5, s32 arg6);
void BattleScriptUploadTextures(s32 unused, u8 *pArgs) {
    s32 pad[3];
    u8 *pData;

    pData = pArgs + ((((s8 *)pArgs)[1] << 8) | pArgs[0]);
    pad[0] = 0;
    pad[1] = 0;
    pad[2] = 0;
    // the last three arguments of ModelLoadImageList are not passed
    ((void (*)(u32 *, s32, s32, s32))ModelLoadImageList)(pData, 0, 0, 0);
}
void BattleSetSpriteModelPartsDraw(SpriteData *pSprite, u8 *pArgs) {
    AnimTask *pTask;

    pTask = pSprite->pAnimTask;
    WorkListSetTaskCallback(&pTask->task2, (WorkListCallback_t)SpriteDrawModelPartsInBaseMatrix);
}
void BattleScriptOffsetFrameCluts(BattleActorSprite *pActor, u8 *pArgs) {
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
void BattleActorFaceTarget(BattleActorSprite *pActor, u8 *pArgs) {
    DVECTOR from;
    DVECTOR target;
    s32 x;
    s32 z;
    s16 angle;

    x = pActor->position.parts.xWhole;
    from.vx = x;
    z = pActor->position.parts.zWhole;
    from.vy = z;
    target.vx = pActor->targetPosition.x;
    target.vy = pActor->targetPosition.z;
    angle = SpriteComputeAngleFromPoints(target, from);
    SpriteSetDirection(pActor, angle);
    SpriteSetFacing(pActor, angle);
}

void BattleSteerActorStepTowardTarget(BattleActorSprite *pSprite, u8 *pArgs) {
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

    diff.vx = pSprite->targetPosition.x - pSprite->position.parts.xWhole;
    diff.vy = pSprite->targetPosition.y - pSprite->position.parts.yWhole;
    diff.vz = pSprite->targetPosition.z - pSprite->position.parts.zWhole;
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

void BattleActorSetStepTowardTarget(BattleActorSprite *pSprite, u8 *pArgs) {
    SVECTOR rot;
    VECTOR diff;
    VECTOR sq;
    SVECTOR vec;
    MATRIX mtx;
    VECTOR out;
    s32 len;
    s16 zero;

    zero = 0;
    diff.vx = pSprite->targetPosition.x - pSprite->position.parts.xWhole;
    diff.vy = pSprite->targetPosition.y - pSprite->position.parts.yWhole;
    diff.vz = pSprite->targetPosition.z - pSprite->position.parts.zWhole;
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
void BattleActorCopyLinkedStep(SpriteData *pSprite, u8 *pArgs) {
    SpriteData *pSrc;

    pSrc = pSprite->pLinkedSprite;
    pSprite->step.x = pSrc->step.x;
    pSprite->step.y = pSrc->step.y;
    pSprite->step.z = pSrc->step.z;
}
void BattleScriptShatterModel(SpriteData *pSprite, s8 *pArg) {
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
    BattleEffectCreateShatter(pSprite->pBase->pDirTransforms, pSprite->pBase->pFramesData,
                  &pSprite->pBase->transformMatrix, x1, x2, x3, (u8)p[4] << 4, (u8)p[5] << 2);
    pSprite->pBase->pDirTransforms = NULL;
    pSprite->pBase->pFramesData = NULL;
    pSprite->pBase->pCurRenderFramesData = NULL;
}
void BattleScriptCreateWave(u8 *pArg, s8 *pArgs) {
    pArgs += (pArgs[1] << 8) | (u8)pArgs[0];
    BattleEffectCreateWave(pArg, (u8)pArgs[0] << 4, (u8)pArgs[1], pArgs[2] << 3, (u8)pArgs[3] << 3, pArgs[4] << 3, (u8)pArgs[5]);
}
void BattleStartScreenShatter(SpriteData *pSprite, u8 *pArgs) {
    RECT rect;

    rect.x = 0;
    rect.y = 0;
    rect.w = BATTLE_DISP_WIDTH;
    rect.h = BATTLE_DISP_HEIGHT;
    MoveImage(&rect, BATTLE_TRANSITION_VRAM_X, BATTLE_TRANSITION_VRAM_Y);
    BattleCreateShatterTask();
}
void BattleSetRotationZFromVelocity(SpriteData *pSprite, u8 *pArgs) {
    pSprite->pBase->rotation.z = ratan2(pSprite->step.y >> 8, pSprite->step.x >> 8);
    pSprite->transformDirty = 1;
}
void BattleSetRotationXFromVelocity(SpriteData *pSprite, u8 *pArgs) {
    pSprite->pBase->rotation.x = ratan2(pSprite->step.z >> 8, pSprite->step.x >> 8);
    pSprite->transformDirty = 1;
}
void BattleSetRotationFromVelocity(SpriteData *pSprite, u8 *pArgs) {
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
    pSprite->transformDirty = 1;
}
void BattleClearSpriteDirectionTransforms(SpriteData *pSprite, u8 *pArgs) {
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
void BattleActorRotateStepZ(BattleActorSprite *pSprite, s8 *pArgs) {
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
void BattleUpdateShatter(WorkListEntry *pTask) {
    BattleScreenShatter *pTable;
    BattleShatterRow *pRows;
    BattleShatterPiece *pEntry;
    POLY_FT3 *pColor;
    BattleStateWork *pState;
    SVECTOR vel;
    s32 vx;
    s32 vy;
    s32 vz;
    s32 i;
    s32 j;
    s32 k;

    pTable = pTask->pData;
    pTable->frameCount++;
    for (i = 0; i != 2; i++) {
        for (j = 0; j != BATTLE_SHATTER_ROWS; j++) {
            // retail re-derives the row base from the spilled table once per row
            // set, and does it after the inner loop's counter is cleared
            for (k = 0, pRows = pTable->pieces[i]; k != BATTLE_SHATTER_COLS; k++) {
                pEntry = &pRows[j][k];
                if (pEntry->timer != 0) {
                    pEntry->timer--;
                    continue;
                }
                pState = &g_BattleStateWork;
                pColor = &pEntry->polys[pState->bufferIndex];
                pColor->r0 = SpriteColorAddClamp(pColor->r0, -BATTLE_SHATTER_FADE_STEP);
                pColor->g0 = SpriteColorAddClamp(pColor->g0, -BATTLE_SHATTER_FADE_STEP);
                pColor->b0 = SpriteColorAddClamp(pColor->b0, -BATTLE_SHATTER_FADE_STEP);
                vx = pEntry->velocity.vx >> 16;
                vel.vx = vx;
                vy = pEntry->velocity.vy >> 16;
                vel.vy = vy;
                vz = pEntry->velocity.vz >> 16;
                vel.vz = vz;
                pEntry->pos.vx += vel.vx;
                pEntry->pos.vy += vel.vy;
                pEntry->pos.vz += vel.vz;
                pEntry->rot.vx += pEntry->rotStep.vx;
                pEntry->rot.vy += pEntry->rotStep.vy;
                pEntry->rot.vz += pEntry->rotStep.vz;
                pEntry->velocity.vy -= pEntry->velocity.vy / 16;
                pEntry->velocity.vx -= pEntry->velocity.vx / 16;
                pEntry->velocity.vz -= pEntry->velocity.vz / 16;
                pEntry->velocity.vy += pEntry->gravity;
            }
        }
    }
}

void BattleDrawShatterTask(WorkListEntry *pTask) {
    g_BattleSavedGfxOT = g_GfxCurOT;
    BattleDrawShatter(pTask);
}
// Draws every piece under its own 160/112/512 GTE setup. A piece nearer than
// BATTLE_EFFECT_MIN_DRAW_DEPTH is skipped. otIndex keeps the >> 6 ahead of the
// ordering-table load.
void BattleDrawShatter(WorkListEntry *pTask) {
    long geomOffset[2];
    MATRIX mtx;
    long depth;
    long flag;
    BattleScreenShatter *pTable;
    BattleShatterPiece *pEntry;
    POLY_FT3 *pColor;
    SVECTOR *pVertices;
    BattleStateWork *pState;
    s32 screen;
    s32 otIndex;
    s32 i;
    s32 j;
    s32 k;

    pTable = pTask->pData;
    ReadGeomOffset(geomOffset, geomOffset + 1);
    screen = ReadGeomScreen();
    SetGeomOffset(BATTLE_DISP_WIDTH / 2, BATTLE_DISP_HEIGHT / 2);
    SetGeomScreen(512);
    for (i = 0; i != 2; i++) {
        for (j = 0; j != BATTLE_SHATTER_ROWS; j++) {
            for (k = 0; k != BATTLE_SHATTER_COLS; k++) {
                pEntry = &pTable->pieces[i][j][k];
                pState = &g_BattleStateWork;
                pColor = &pEntry->polys[pState->bufferIndex];
                if (pEntry->pos.vz < BATTLE_EFFECT_MIN_DRAW_DEPTH) {
                    continue;
                }
                RotMatrix(&pEntry->rot, &mtx);
                TransMatrix(&mtx, &pEntry->pos);
                SetRotMatrix(&mtx);
                SetTransMatrix(&mtx);
                if (i == 0) {
                    pVertices = g_BattleShatterUpperVertices;
                } else {
                    pVertices = g_BattleShatterLowerVertices;
                }
                otIndex = RotTransPers3(pVertices, pVertices + 1, pVertices + 2, (long *)&pColor->x0,
                                        (long *)&pColor->x1, (long *)&pColor->x2, &depth, &flag) >> 6;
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
void BattleDestroyShatterTask(BattleScreenShatter *pTask) {
    WorkListRemoveTask(&pTask->workEntry);
    TimerWorkListRemoveTask(&pTask->timerEntry);
    GfxQueueSpriteTileData(pTask);
}
void BattleCreateShatterTask(void) {
    BattleInitScreenShatter(WorkListsAddTasks(sizeof(BattleScreenShatter), 0, (WorkListCallback_t)BattleUpdateShatter, (WorkListCallback_t)BattleDrawShatterTask, (WorkListCallback_t)BattleDestroyShatterTask));
}
