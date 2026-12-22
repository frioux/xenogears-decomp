#include "common.h"
#include "field/actor.h"
#include "battle/actor.h"
#include "psyq/libgpu.h"
#include "psyq/libgte.h"
#include "psyq/inline_c.h"
#include "system/animation.h"
#include "system/temp_stack.h"
#include "battle/sprite.h"
#include "battle/state.h"

// The screen radius the slot projection keeps the group inside: under it the frame uses
// the projection's own distance, over it the distance is scaled by radius / this.
#define BATTLE_ANIM_RADIUS_MAX 120


// The 0x20-byte timer work-list task BattleQueueActorSlotTask and BattleAnimTaskAllocArchiveEntry
// queue (TimerWorkListAllocateTask payload 4): a work-list entry followed by the
// 4-byte payload they carry - a pointer for one, an archive index for the other.
typedef struct {
    /* 0x00 */ WorkListEntry entry;
    /* 0x1C */ u32 payload;
} BattleAnimWorkTask; // Size: 0x20

// The sprite colour pulse task (g_BattleSpriteColorTask): the work-list entry, the
// sprite it tints, and the angle it steps each frame.
typedef struct {
    /* 0x00 */ WorkListEntry entry;
    /* 0x1C */ SpriteData *pSpriteData;
    /* 0x20 */ s32 angle;
    /* 0x24 */ u8 unk24[0x4];
} BattleSpriteColorTask; // Size: 0x28

extern s32 g_BattlePendingCameraMode;
extern s16 g_BattleCameraAngles;
extern u8 g_BattleAnimCommandsSuppressed;
extern u8 g_BattleCameraIgnoresGearHeight;

extern void BattleSetCameraMode(s32);
extern u_int HeapFree(void* pMem);
extern void WorkListRemoveTask(void *pEntry);
extern void TimerWorkListRemoveTask(void *pEntry);
extern void func_8001F6B0(u8 *pEntry);
extern s32 rcos(s32 a);
extern s32 rsin(s32 a);
extern void SpriteSetIVec3(IVEC3 *pVector, s32 x, s32 y, s32 z);
extern s32 BattleGetActorHeight(s32 arg0);
extern s32 g_GfxOTDepthShift;
extern MATRIX g_BattleViewMatrix;
extern void TimerWorkListSetTaskCallback(WorkListEntry* pTask, WorkListCallback_t callback);
extern void BattleLoadActorFiles(s32 arg0);
extern void BattleSpawnActorSlotWhenLoaded(BattleAnimWorkTask *pTask);
extern void BattleLoadActorSlotWhenIdle(BattleAnimWorkTask *pTask);
extern s32 ArchiveDataSync(void);
extern u8 *TimerWorkListAllocateTask(void *pData, s32 dataSize);
extern u8 g_FlagTimerWorkListAdds;
extern u8 g_TaskHeapAllocFlags;
extern s32 g_BattlePendingActorTaskCount;
extern u8 g_BattleAnimTaskAllocCount;
extern u32 g_BattleCameraEaseFactor;
extern s32 g_BattleCameraSlotMask;
extern u8 g_BattleActiveAnimTaskCount;
extern s32 g_BattleCameraSmoothing;
extern BattleSpriteColorTask *g_BattleSpriteColorTask;
// The anim tasks the two owner groups run; AnimTask (system/animation.h) is the
// record: entry, the entry the owner list links, then the sprite it animates.
extern AnimTask *g_BattleCameraEyeTask;
extern AnimTask *g_BattleCameraLookAtTask;
extern u16 g_BattleCameraSavedEye[];
extern u16 g_BattleCameraSavedLookAt[];
extern s16 g_BattleCameraWantedEye[];
extern u16 g_BattleCameraWantedLookAt[];
extern void WorkListsRemoveEntriesForData(void *pTask);
extern void AnimScriptTick(SpriteData *pSprite);
extern void SpriteApplyMovementStep(SpriteData *pSprite);
extern void WorkListTaskSetOnFreeCallback(WorkListEntry* pTask, WorkListCallback_t callback);
extern u16 g_BattleCameraFramedDistance;
extern u16 D_80059454;
extern IVEC3 g_BattleAnimPositionGroupA;
extern IVEC3 g_BattleAnimPositionGroupB;
extern void BattleFrameCameraOnSlots(u32 actorMask);
extern s32 g_BattleCameraMode;
extern void BattleCreateModelActorSprite(u32 slot);
extern void BattleActorSyncPositionFromModel(AnimTask *pTask);
extern WorkListEntry* WorkListsAddTasks(u_int allocSize, void* pData, WorkListCallback_t pTimerCallback, WorkListCallback_t pWorkCallback, WorkListCallback_t pOnFreeCallback);
extern void func_80023804(SpriteData *pSprite);
extern void SpriteInitBaseWithInternalStorage(SpriteData *pSprite);
extern void SpriteSetScale(SpriteData *pSprite, s16 scale);
extern u16 g_GfxWorkListCapacity;
extern SpriteAnimPackage g_SpriteAnimPackageDirs5;
extern void BattleCreateActorFromArchive(s32 arg0, s16 arg1, s16 arg2, s16 arg3, s16 arg4);
extern void BattleDrawScene(MATRIX *pMatrix, MATRIX *pLight, s32 arg2, u_long *pOt,
                          s32 packetIndex, SVECTOR *pFrom, SVECTOR *pTo, s32 otIndex);
extern SVECTOR g_BattleCameraEye;
extern SVECTOR g_BattleCameraLookAt;
extern SVECTOR g_BattleCameraUp;
// the X, Y and Z offsets (misc26 names each), read here as one vector
extern SVECTOR g_BattleCameraShakeOffsetX;
extern u8 g_BattleSlotDrawSuppressed;

extern IVEC3 *g_BattleCameraSweepCenter;
extern s32 g_BattleCameraSweepRadius;
extern s16 g_BattleCameraSweepAngle;

// The battle camera: the eye and look-at point g_BattleCameraEye and g_BattleCameraLookAt are
// eased towards, the rotation built from their difference and the distance between them.
typedef struct {
    /* 0x00 */ s32 unk0;
    /* 0x04 */ SVECTOR wantedEye;
    /* 0x0C */ SVECTOR wantedLookAt;
    /* 0x14 */ SVEC rotation;
    /* 0x1A */ u16 unk1A;
    /* 0x1C */ s32 distance;
} BattleCamera; // Size: 0x20

extern BattleCamera g_BattleCamera;


// The three actor-slot spawn positions the slot allocator hands out, one pair each.
typedef struct {
    /* 0x0 */ s16 x;
    /* 0x2 */ s16 y;
} BattleActorSlotPos; // Size: 0x4

extern BattleActorSlotPos g_BattleActorSlotSpawnPos[3];
extern u16 g_BattleActorSlotUsedMask;
extern u8 g_BattleAllActorTasksDone;


// Battle-side view of a battle actor's SpriteData (include/field/actor.h); the same
// record src/battle/main/misc30.c views. Its 0x2E/0x30/0x36/0x38 fields are unnamed
// spans in BattleSpriteState, which other battle units' matches depend on.
typedef struct {
    /* 0x00 */ BattleFixed16Vector position;
    /* 0x0C */ u8 unkC[0x22];
    /* 0x2E */ s16 otDepth; // projected depth + field_0x30, 0 when the projection clips
    /* 0x30 */ s16 field_0x30;
    /* 0x32 */ u8 unk32[0x4];
    /* 0x36 */ u16 height;
    /* 0x38 */ u16 halfHeight;
    /* 0x3A */ u8 unk3A[0x6E];
    /* 0xA8 */ u32 flags_0xA8;
    /* 0xAC */ u32 flags_0xAC;
} BattleActorSprite; // Size: 0xB0

// The three position halves go through TWO temporaries: the first load lands in $v1
// because $v0 still holds the height, and a single temp shared by all three costs the
// register split (99.61%).
void BattleUpdateActorSpriteDepth(u8 *pTask) {
    BattleActorSprite *pSprite;
    SVECTOR vec;
    long sxy;
    long flag;
    s32 nOTOffset;
    s32 x;
    s32 yz;

    pSprite = *(BattleActorSprite **)(pTask + 4);
    pSprite->height = BattleGetActorHeight(SPRITE_SLOT(pSprite));
    pSprite->halfHeight = pSprite->height / 2;
    x = pSprite->position.xWhole;
    vec.vx = x;
    yz = pSprite->position.yWhole;
    vec.vy = yz;
    yz = pSprite->position.zWhole;
    vec.vz = yz;
    SetRotMatrix(&g_BattleViewMatrix);
    SetTransMatrix(&g_BattleViewMatrix);
    nOTOffset = (RotTransPers(&vec, &sxy, &sxy, &flag) >> g_GfxOTDepthShift) +
                pSprite->field_0x30;
    if (flag & 0x8000) {
        nOTOffset = 0;
    }
    pSprite->otDepth = nOTOffset;
}

void BattleFreeActorSpriteTask(u8 *pEntry) {
    u32 unused[2];
    WorkListRemoveTask(pEntry + 0x1C);
    TimerWorkListRemoveTask(pEntry);
    HeapFree(pEntry);
}
// Creates the sprite of an empty actor slot, standing at the slot's spawn point.

void BattleCreateModelActorSprite(u32 slot) {
    BattleStateWork *pWork;
    AnimTask *pTask;
    SpriteData *pSprite;
    u8 savedFlagAdds;
    s32 scale;
    s32 dx;
    s32 dy;
    pWork = &g_BattleStateWork;
    if (pWork->slotSprites[slot] != NULL) {
        return;
    }
    savedFlagAdds = g_FlagTimerWorkListAdds;
    g_FlagTimerWorkListAdds = 0;
    pTask = WorkListsAddTasks(sizeof(AnimTask), NULL, BattleActorSyncPositionFromModel,
                              BattleUpdateActorSpriteDepth, BattleFreeActorSpriteTask);
    pSprite = &pTask->spriteData;
    pSprite->field_0x6C = pTask;
    pTask->task1.unk4 = pSprite;
    pTask->task2.unk4 = pSprite;
    func_80023804(pSprite);
    SpriteInitBaseWithInternalStorage(pSprite);
    ((SpriteBitsView *)pSprite)->animType = 4;
    ((SpriteBitsView *)pSprite)->type = 0;
    pSprite->field_0x6C = pTask;
    ((SpriteBitsView *)pSprite)->unkA8_0 = 0;
    ((SpriteDataI3 *)pSprite->field_0x7C)->field_0x8 = 0;
    ((SpriteDataI3 *)pSprite->field_0x7C)->field_0xC = 0;
    // the original stores the work-list capacity here and overwrites it with the
    // sprite's own scale below; the first store is dead but is in the object
    scale = 0x2000;
    pSprite->field_0x82 = g_GfxWorkListCapacity;
    pSprite->position.x = pWork->slots[slot].x << 16;
    pSprite->position.z = pWork->slots[slot].z << 16;
    pSprite->position.y = 0;
    pSprite->field_0x36 = BattleGetActorHeight(slot);
    pSprite->field_0x38 = (u16)pSprite->field_0x36 / 2;
    pSprite->field_0x82 = scale;
    SpriteSetScale(pSprite, scale);
    pSprite->pVramData = &g_SpriteAnimPackageDirs5;
    pWork->slotSprites[slot] = pSprite;
    pWork->slotEffects[slot] = pTask;
    pSprite->pSpecialAnimFile = NULL;
    pSprite->pDefaultAnimFile = NULL;
    g_FlagTimerWorkListAdds = savedFlagAdds;
    SPRITE_SLOT(pSprite) = slot;
}

void BattleSpawnActorSlot(BattleAnimWorkTask *pTask) {
    s32 i;
    u16 slotBit;
    u32 payload;
    BattleActorSlotPos *pSlotPosTable;
    BattleActorSlotPos *pSlotPos;

    for (i = 0, slotBit = 1; i != 3; i++, slotBit <<= 1) {
        if ((g_BattleActorSlotUsedMask & slotBit) == 0) {
            g_BattleActorSlotUsedMask |= slotBit;
            break;
        }
    }
    // the base and the sum live in two variables: retail forms the table address
    // before it scales the index
    pSlotPosTable = g_BattleActorSlotSpawnPos;
    pSlotPos = pSlotPosTable + i;
    // the payload is a word for the slot's owner and a halfword for its target angle
    BattleCreateActorFromArchive(pTask->payload, pSlotPos->x, pSlotPos->y, 0,
                  (s16)(*(u16 *)&pTask->payload + 0x1C0));
    // read before the decrement so the count store fills the call's delay slot
    payload = pTask->payload;
    g_BattleAnimTaskAllocCount--;
    BattleCreateModelActorSprite(payload);
    pTask->entry.onFreeCallback(pTask);
    g_BattlePendingActorTaskCount--;
    if (g_BattlePendingActorTaskCount == 0) {
        g_BattleAllActorTasksDone = 1;
    }
}
void BattleSpawnActorSlotWhenLoaded(BattleAnimWorkTask *pTask) {
    u8 *pBlock;

    if (ArchiveDataSync() == 0) {
        pBlock = HeapAlloc(0x1000, 1);
        SetTempStack(pBlock + 0xF00);
        BattleSpawnActorSlot(pTask);
        ResetTempStack();
        HeapFree(pBlock);
    }
}

void BattleAnimTaskAllocArchiveEntry(BattleAnimWorkTask *pTask) {
    BattleLoadActorFiles(pTask->payload);
    g_BattleAnimTaskAllocCount++;
    TimerWorkListSetTaskCallback(pTask, BattleSpawnActorSlotWhenLoaded);
}
void BattleLoadActorSlotWhenIdle(BattleAnimWorkTask *pTask) {
    u8 *pBlock;

    if (ArchiveDataSync() == 0 && g_BattleAnimTaskAllocCount == 0) {
        pBlock = HeapAlloc(0x1000, 1);
        SetTempStack(pBlock + 0xF00);
        BattleAnimTaskAllocArchiveEntry(pTask);
        ResetTempStack();
        HeapFree(pBlock);
    }
}

void BattleQueueActorSlotTask(s32 index) {
    u8 savedFlagAdds;
    BattleAnimWorkTask *pTask;
    s32 pendingCount;

    savedFlagAdds = g_FlagTimerWorkListAdds;
    g_FlagTimerWorkListAdds = 0;
    g_TaskHeapAllocFlags = 1;
    pTask = (BattleAnimWorkTask *)TimerWorkListAllocateTask(NULL, 4);
    TimerWorkListSetTaskCallback(pTask, BattleLoadActorSlotWhenIdle);
    // the counter is read into a local first: retail puts the payload store in the
    // load-delay slot of that read, which a plain ++ cannot
    pendingCount = g_BattlePendingActorTaskCount;
    pTask->payload = index;
    g_TaskHeapAllocFlags = 0;
    g_BattlePendingActorTaskCount = pendingCount + 1;
    g_FlagTimerWorkListAdds = savedFlagAdds;
}
void BattleResetCameraState(void) {
    g_BattleCameraEaseFactor = 0x200;
    g_BattleCameraSlotMask = -1;
    g_BattleActiveAnimTaskCount = 0;
    g_BattleCameraSmoothing = 1;
    BattleSetCameraMode(0);
}
void BattleBuildMatrixFromThreeVectors(MATRIX *pMatrix, SVECTOR *pEye, SVECTOR *pTarget, SVECTOR *pUp) {
    VECTOR vTmp;
    VECTOR forward;
    VECTOR right;
    VECTOR down;

    SpriteSetIVec3((IVEC3 *)&vTmp, pTarget->vx - pEye->vx, pTarget->vy - pEye->vy, pTarget->vz - pEye->vz);
    down.vx = pUp->vx;
    down.vy = pUp->vy;
    down.vz = pUp->vz;
    VectorNormal(&vTmp, &forward);
    OuterProduct12(&down, &forward, &vTmp);
    VectorNormal(&vTmp, &right);
    OuterProduct12(&forward, &right, &vTmp);
    VectorNormal(&vTmp, &down);
    pMatrix->m[0][0] = right.vx;
    pMatrix->m[0][1] = right.vy;
    pMatrix->m[0][2] = right.vz;
    pMatrix->m[1][0] = down.vx;
    pMatrix->m[1][1] = down.vy;
    pMatrix->m[1][2] = down.vz;
    pMatrix->m[2][0] = forward.vx;
    pMatrix->m[2][1] = forward.vy;
    pMatrix->m[2][2] = forward.vz;
    PushMatrix();
    ApplyMatrix(pMatrix, pEye, &vTmp);
    pMatrix->t[0] = -vTmp.vx;
    pMatrix->t[1] = -vTmp.vy;
    pMatrix->t[2] = -vTmp.vz;
    PopMatrix();
}
// Rebuilds the battle view matrix from the camera eye, look-at and up vectors, adds the shake
// offset to its translation, then draws the scene with the state block's ordering table and buffer.
void BattleUpdateViewAndDrawScene(void) {
    s32 *pViewTrans;

    BattleBuildMatrixFromThreeVectors(&g_BattleViewMatrix, &g_BattleCameraEye, &g_BattleCameraLookAt,
                                      &g_BattleCameraUp);
    // retail reaches the matrix translation from a base 0x20 below the matrix (that addend is
    // retail's own; the plain g_BattleViewMatrix.t[i] spelling is 224 bytes, one insn short)
    pViewTrans = (s32 *)((u8 *)&g_BattleViewMatrix - 0x20);
    pViewTrans[0xD] += g_BattleCameraShakeOffsetX.vx;
    pViewTrans[0xE] += g_BattleCameraShakeOffsetX.vy;
    pViewTrans[0xF] += g_BattleCameraShakeOffsetX.vz;
    if (g_BattleSlotDrawSuppressed == 0) {
        BattleDrawScene(&g_BattleViewMatrix, NULL, 0, g_BattleStateWork.pOt, g_BattleStateWork.bufferIndex,
                      &g_BattleCameraEye, &g_BattleCameraLookAt, 0x1000);
    }
}

// The camera update's mode half: the switch fills the wanted eye and look-at for
// the current mode, the depth-cued block eases the camera along the gap, and the
// tail derives the frame's rotation and distance from that gap. Three things here are
// load-bearing rather than stylistic: `case 0: break;` because that case count is what
// makes cc1 emit retail's beq/slti chain instead of a pivot-2 tree, the IVEC3 word reads
// because gcc's store-high-part peephole turns `sh (sra (lw p) 16)` into retail's
// `lh 2/6/A`, and `gap[0] | gap[2] | gap[1]` because retail's OR tree tests
// the horizontal pair before y.
//
// Stack layout: retail's frame puts the case-3 SVECTOR pair AND the depth-cue vector in
// the same slot at 0x10, which is what block scoping both of them here does - this cc1
// shares a slot only between sibling blocks, and function-scope locals take the low
// slots first. The tail's VECTORs therefore sit in their own block behind two dead ones:
// retail's frame has 16-byte holes at 0x20, 0x30 and 0x50, and a declared-but-unused
// local of that size is the only thing that reproduces them.
void BattleUpdateCamera(void) {
    IVEC3 *pSource;
    s16 *pStates;
    s32 horizLen;

    switch (g_BattleCameraMode) {
    case 0:
        break;
    case 1:
        BattleFrameCameraOnSlots(g_BattleCameraSlotMask);
        break;
    case 2:
        g_BattleCameraWantedEye[0] = g_BattleAnimPositionGroupA.x >> 16;
        g_BattleCameraWantedEye[1] = g_BattleAnimPositionGroupA.y >> 16;
        g_BattleCameraWantedEye[2] = g_BattleAnimPositionGroupA.z >> 16;
        g_BattleCameraWantedEye[4] = g_BattleAnimPositionGroupB.x >> 16;
        pStates = g_BattleCameraWantedEye + 4;
        pStates[1] = g_BattleAnimPositionGroupB.y >> 16;
        pStates[2] = g_BattleAnimPositionGroupB.z >> 16;
        break;
    case 3:
        {
            SVECTOR target;
            SVECTOR eye;

            pSource = g_BattleCameraSweepCenter;
            target.vx = pSource->x >> 16;
            eye.vx = target.vx;
            target.vy = pSource->y >> 16;
            target.vz = pSource->z >> 16;
            // the angle sweeps the second vector off the first along the y/z plane
            eye.vz = target.vz - rsin(g_BattleCameraSweepAngle) * g_BattleCameraSweepRadius / 4096;
            eye.vy = target.vy - rcos(g_BattleCameraSweepAngle) * g_BattleCameraSweepRadius / 4096;
            g_BattleCamera.wantedEye = eye;
            g_BattleCamera.wantedLookAt = target;
        }
        break;
    }

    if (g_BattleCameraSmoothing == 1) {
        s32 gap[3];

        // the depth cue value scales the gap, so a small gap does not move the slot
        gte_lddp(g_BattleCameraEaseFactor);
        gap[0] = g_BattleCamera.wantedEye.vx - g_BattleCameraEye.vx;
        gap[1] = g_BattleCamera.wantedEye.vy - g_BattleCameraEye.vy;
        gap[2] = g_BattleCamera.wantedEye.vz - g_BattleCameraEye.vz;
        gte_ldlvl(gap);
        gte_gpf12();
        gte_stlvl(gap);
        if ((gap[0] | gap[2] | gap[1]) != 0) {
            g_BattleCameraEye.vx += gap[0];
            g_BattleCameraEye.vy += gap[1];
            g_BattleCameraEye.vz += gap[2];
        } else {
            // the group pointer is what keeps retail's second and third field reads on
            // the subobject address rather than on the frame's base register
            SVECTOR *pEye;

            pEye = &g_BattleCamera.wantedEye;
            g_BattleCameraEye.vx = pEye->vx;
            g_BattleCameraEye.vy = pEye->vy;
            g_BattleCameraEye.vz = pEye->vz;
        }
        gap[0] = g_BattleCamera.wantedLookAt.vx - g_BattleCameraLookAt.vx;
        gap[1] = g_BattleCamera.wantedLookAt.vy - g_BattleCameraLookAt.vy;
        gap[2] = g_BattleCamera.wantedLookAt.vz - g_BattleCameraLookAt.vz;
        gte_ldlvl(gap);
        gte_gpf12();
        gte_stlvl(gap);
        if ((gap[0] | gap[2] | gap[1]) != 0) {
            g_BattleCameraLookAt.vx += gap[0];
            g_BattleCameraLookAt.vy += gap[1];
            g_BattleCameraLookAt.vz += gap[2];
        } else {
            SVECTOR *pTarget;

            pTarget = &g_BattleCamera.wantedLookAt;
            g_BattleCameraLookAt.vx = pTarget->vx;
            g_BattleCameraLookAt.vy = pTarget->vy;
            g_BattleCameraLookAt.vz = pTarget->vz;
        }
    }

    {
        // the three dead VECTORs are retail's frame holes (see above)
        VECTOR spareA;
        VECTOR spareB;
        VECTOR delta;
        VECTOR spareC;
        VECTOR square;

        // the camera's rotation and distance are built from the eye to look-at gap
        delta.vx = g_BattleCameraLookAt.vx - g_BattleCameraEye.vx;
        delta.vy = g_BattleCameraLookAt.vy - g_BattleCameraEye.vy;
        delta.vz = g_BattleCameraLookAt.vz - g_BattleCameraEye.vz;
        Square0(&delta, &square);
        horizLen = SquareRoot0(square.vx + square.vz);
        g_BattleCamera.distance = SquareRoot0(square.vx + square.vy + square.vz);
        g_BattleCamera.rotation.y = -ratan2(delta.vz, delta.vx);
        g_BattleCamera.rotation.x = -ratan2(delta.vy, horizLen);
        g_BattleCamera.rotation.z = 0;
    }
}

void BattleFreeCameraTask(AnimTask *pTask) {
    SpriteData *pSprite;

    pSprite = pTask->task1.unk4;
    if ((pSprite->field_0x40 >> 13 & 0xF) == 0xA) {
        if (g_BattleCameraEyeTask == pTask) {
            g_BattleCameraEyeTask = NULL;
            if (g_BattleAnimCommandsSuppressed == 0) {
                g_BattleCameraWantedEye[0] = g_BattleCameraSavedEye[0];
                g_BattleCameraWantedEye[1] = g_BattleCameraSavedEye[1];
                g_BattleCameraWantedEye[2] = g_BattleCameraSavedEye[2];
            }
        }
    } else if (g_BattleCameraLookAtTask == pTask) {
        g_BattleCameraLookAtTask = NULL;
        if (g_BattleAnimCommandsSuppressed == 0) {
            g_BattleCameraWantedLookAt[0] = g_BattleCameraSavedLookAt[0];
            g_BattleCameraWantedLookAt[1] = g_BattleCameraSavedLookAt[1];
            g_BattleCameraWantedLookAt[2] = g_BattleCameraSavedLookAt[2];
        }
    }
    if (((u32)pSprite->flags_0xAC.flags >> 5) & 1) {
        WorkListsRemoveEntriesForData(pTask);
    }
    TimerWorkListRemoveTask(pTask);
    WorkListRemoveTask(&pTask->task2);
    HeapFree(pTask);
    g_BattleActiveAnimTaskCount--;
    if (g_BattleActiveAnimTaskCount == 0) {
        BattleSetCameraMode(g_BattlePendingCameraMode);
    }
}
void BattleCameraTaskTick(AnimTask *pTask) {
    SpriteData *pSprite;

    pSprite = pTask->task1.unk4;
    AnimScriptTick(pSprite);
    SpriteApplyMovementStep(pSprite);
    if ((pSprite->field_0x40 >> 13 & 0xF) == 0xA) {
        g_BattleAnimPositionGroupA.x = pSprite->position.x;
        g_BattleAnimPositionGroupA.y = pSprite->position.y;
        g_BattleAnimPositionGroupA.z = pSprite->position.z;
    } else {
        g_BattleAnimPositionGroupB.x = pSprite->position.x;
        g_BattleAnimPositionGroupB.y = pSprite->position.y;
        g_BattleAnimPositionGroupB.z = pSprite->position.z;
    }
    if (pSprite->pSpriteBytecode == NULL) {
        pTask->task1.onFreeCallback(pTask);
        return;
    }
    if ((((u32)pSprite->flags_0xAC.flags >> 6) & 1) == 0) {
        return;
    }
    AnimScriptTick(pSprite);
    SpriteApplyMovementStep(pSprite);
    if ((pSprite->field_0x40 >> 13 & 0xF) == 0xA) {
        g_BattleAnimPositionGroupA.x = pSprite->position.x;
        g_BattleAnimPositionGroupA.y = pSprite->position.y;
        g_BattleAnimPositionGroupA.z = pSprite->position.z;
    } else {
        g_BattleAnimPositionGroupB.x = pSprite->position.x;
        g_BattleAnimPositionGroupB.y = pSprite->position.y;
        g_BattleAnimPositionGroupB.z = pSprite->position.z;
    }
    if (pSprite->pSpriteBytecode == NULL) {
        pTask->task1.onFreeCallback(pTask);
    }
}
void BattleInitCameraTask(AnimTask *pTask) {
    SpriteData *pSprite;
    AnimTask *pOwner;

    pSprite = &pTask->spriteData;
    if ((pSprite->field_0x40 >> 13 & 0xF) == 0xA) {
        pOwner = g_BattleCameraEyeTask;
        if (pOwner != NULL) {
            if ((u16)pOwner->spriteData.curSpriteFrame != 1 && (u16)pSprite->curSpriteFrame == 1) {
                pOwner->task1.onFreeCallback(pOwner);
                g_BattleCameraEyeTask = pTask;
            } else {
                pSprite->animScriptWaitTimer = 0;
                pSprite->pSpriteBytecode = NULL;
            }
        } else {
            g_BattleCameraEyeTask = pTask;
            g_BattleCameraSavedEye[0] = g_BattleCameraWantedEye[0];
            g_BattleCameraSavedEye[1] = g_BattleCameraWantedEye[1];
            g_BattleCameraSavedEye[2] = g_BattleCameraWantedEye[2];
        }
    } else {
        pOwner = g_BattleCameraLookAtTask;
        if (pOwner != NULL) {
            if ((u16)pOwner->spriteData.curSpriteFrame != 1 && (u16)pSprite->curSpriteFrame == 1) {
                pOwner->task1.onFreeCallback(pOwner);
                g_BattleCameraLookAtTask = pTask;
            } else {
                pSprite->animScriptWaitTimer = 0;
                pSprite->pSpriteBytecode = NULL;
            }
        } else {
            g_BattleCameraLookAtTask = pTask;
            g_BattleCameraSavedLookAt[0] = g_BattleCameraWantedLookAt[0];
            g_BattleCameraSavedLookAt[1] = g_BattleCameraWantedLookAt[1];
            g_BattleCameraSavedLookAt[2] = g_BattleCameraWantedLookAt[2];
        }
    }
    g_BattleActiveAnimTaskCount++;
    if (((u32)pSprite->flags_0xAC.flags >> 2) & 1) {
        pSprite->direction = 0x800;
    } else {
        pSprite->direction = 0;
    }
    WorkListTaskSetOnFreeCallback(pTask, BattleFreeCameraTask);
    TimerWorkListSetTaskCallback(pTask, BattleCameraTaskTick);
    BattleSetCameraMode(2);
}
// case 4 before case 2: this gcc emits switch bodies in source order.

void BattleSetCameraMode(s32 state) {
    s16 *pGroupBStates;

    g_BattleCameraMode = state;
    g_BattleCameraSmoothing = 1;
    switch (state) {
    case 4:
        g_BattleCameraSmoothing = 5;
        break;
    case 2:
        g_BattleAnimPositionGroupA.x = g_BattleCameraWantedEye[0] << 16;
        g_BattleAnimPositionGroupA.y = g_BattleCameraWantedEye[1] << 16;
        g_BattleAnimPositionGroupA.z = g_BattleCameraWantedEye[2] << 16;
        // the original walks a pointer for the second group: retail adds 8 to the
        // table base and reads the following angles off the new address
        pGroupBStates = g_BattleCameraWantedEye + 4;
        g_BattleAnimPositionGroupB.x = pGroupBStates[0] << 16;
        g_BattleAnimPositionGroupB.y = pGroupBStates[1] << 16;
        g_BattleAnimPositionGroupB.z = pGroupBStates[2] << 16;
        break;
    default:
        if (g_BattleCameraEyeTask != NULL) {
            g_BattleCameraEyeTask->task1.onFreeCallback(g_BattleCameraEyeTask);
            g_BattleCameraEyeTask = NULL;
        }
        if (g_BattleCameraLookAtTask != NULL) {
            g_BattleCameraLookAtTask->task1.onFreeCallback(g_BattleCameraLookAtTask);
            g_BattleCameraLookAtTask = NULL;
        }
        break;
    }
}

void BattleSetPendingCameraMode(s32 value) {
    g_BattlePendingCameraMode = value;
}
void BattleFocusCameraOnSlots(s32 slotMask) {
    if (g_BattleAnimCommandsSuppressed == 0) {
        BattleSetCameraMode(1);
        BattleFrameCameraOnSlots(slotMask);
    }
    D_80059454 = g_BattleCameraFramedDistance;
}
void BattleSetCameraPitch(s16 pitch) {
    g_BattleCameraAngles = pitch;
}

static inline void BattleCopyVector(SVECTOR *pDst, SVECTOR *pSrc) {
    pDst->vx = pSrc->vx;
    pDst->vy = pSrc->vy;
    pDst->vz = pSrc->vz;
}

// Frames the battle view on the sprites of the slots in actorMask: aims at the middle of
// their bounding box, projects each one from there and backs off far enough to fit the
// widest of them on screen.
void BattleFrameCameraOnSlots(u32 actorMask) {
    VECTOR total;
    SVECTOR eye;
    SVECTOR target;
    MATRIX frameMatrix;
    VECTOR projected;
    SVECTOR vertex;
    SVECTOR sxy;
    SVECTOR zeroVec;
    long gteOut[2];
    MATRIX nearMatrix;
    VECTOR nearScreen;
    SVECTOR nearVec;
    MATRIX farMatrix;
    VECTOR farScreen;
    SVECTOR farVec;
    SpriteData *pSprite;
    s32 i;
    u16 bit;
    s32 spriteCount;
    s32 maxX;
    s32 minX;
    s32 maxY;
    s32 minY;
    s32 maxZ;
    s32 minZ;
    s32 distance;
    s32 radius;
    s32 scale;

    memset(&total, 0, sizeof(total));
    distance = 0;
    g_BattleCameraSlotMask = actorMask;
    for (i = 0, spriteCount = 0, bit = actorMask; i != BATTLE_ACTOR_SLOT_COUNT; i++, bit >>= 1) {
        if ((bit & 1) != 0 && g_BattleStateWork.slots[i].flags == 0) {
            pSprite = g_BattleStateWork.slotSprites[i];
            if (pSprite != NULL) {
                spriteCount++;
                total.vx += pSprite->position.x >> 1;
                total.vy += pSprite->position.y >> 1;
                total.vz += pSprite->position.z >> 1;
            }
        }
    }
    if (spriteCount == 0) {
        return;
    }
    total.vx = total.vx / spriteCount * 2;
    total.vy = total.vy / spriteCount * 2;
    total.vz = total.vz / spriteCount * 2;
    maxX = minX = total.vx;
    maxZ = minZ = total.vz;
    maxY = minY = total.vy;

    for (i = 0, bit = actorMask; i != BATTLE_ACTOR_SLOT_COUNT; i++, bit >>= 1) {
        if ((bit & 1) != 0 && g_BattleStateWork.slots[i].flags == 0) {
            pSprite = g_BattleStateWork.slotSprites[i];
            if (pSprite != NULL) {
                if (maxX < pSprite->position.x) {
                    maxX = pSprite->position.x;
                }
                if (pSprite->position.x < minX) {
                    minX = pSprite->position.x;
                }
                if (maxZ < pSprite->position.z) {
                    maxZ = pSprite->position.z;
                }
                if (pSprite->position.z < minZ) {
                    minZ = pSprite->position.z;
                }
                if (maxY < pSprite->position.y) {
                    maxY = pSprite->position.y;
                }
                if (pSprite->position.y < minY) {
                    minY = pSprite->position.y;
                }
            }
        }
    }
    total.vx = (minX + maxX) / 2;
    total.vy = (maxY + minY) / 2;
    total.vz = (minZ + maxZ) / 2;
    total.vx >>= 16;
    total.vy >>= 16;
    total.vz >>= 16;
    RotMatrixZYX((SVECTOR *)&g_BattleCameraAngles, &frameMatrix);
    zeroVec.vx = 0;
    zeroVec.vy = 0;
    zeroVec.vz = ReadGeomScreen() * 8;
    ApplyMatrix(&frameMatrix, &zeroVec, &projected);
    eye.vx = total.vx;
    eye.vy = total.vy;
    eye.vz = total.vz;
    target.vx = total.vx;
    target.vy = total.vy;
    target.vz = total.vz;
    eye.vx -= projected.vx;
    eye.vy += projected.vy;
    eye.vz -= projected.vz;
    BattleBuildMatrixFromThreeVectors(&frameMatrix, &eye, &target, &g_BattleCameraUp);
    SetRotMatrix(&frameMatrix);
    SetTransMatrix(&frameMatrix);
    for (i = 0, bit = actorMask; i != BATTLE_ACTOR_SLOT_COUNT; i++, bit >>= 1) {
        if ((bit & 1) != 0 && g_BattleStateWork.slots[i].flags == 0) {
            pSprite = g_BattleStateWork.slotSprites[i];
            if (pSprite != NULL) {
                vertex.vx = pSprite->position.x >> 16;
                vertex.vy = pSprite->position.y >> 16;
                vertex.vz = pSprite->position.z >> 16;
                RotTransPers(&vertex, (long *)&sxy, &gteOut[0], &gteOut[1]);
                sxy.vx -= 160;
                sxy.vy -= 164;
                sxy.vx <<= 2;
                sxy.vy <<= 2;
                radius = sxy.vx * sxy.vx;
                radius += sxy.vy * sxy.vy;
                if (distance < radius) {
                    distance = radius;
                }

                if (g_BattleStateWork.slots[i].isGear != 0 && g_BattleCameraIgnoresGearHeight == 0) {
                    vertex.vy -= pSprite->field_0x36;
                    RotTransPers(&vertex, (long *)&sxy, &gteOut[0], &gteOut[1]);
                    sxy.vx -= 160;
                    sxy.vy -= 164;
                    sxy.vx <<= 2;
                    sxy.vy <<= 2;
                    radius = sxy.vx * sxy.vx;
                    radius += sxy.vy * sxy.vy;
                    if (distance < radius) {
                        distance = radius;
                    }
                }
            }
        }
    }
    distance = SquareRoot0(distance);
    if (distance < BATTLE_ANIM_RADIUS_MAX) {
        RotMatrixZYX((SVECTOR *)&g_BattleCameraAngles, &nearMatrix);
        nearVec.vx = 0;
        nearVec.vy = 0;
        nearVec.vz = ReadGeomScreen() * 2;
        *(s32 *)&g_BattleCameraFramedDistance = ReadGeomScreen() * 2;
        // the projected vertex and its screen point are done with, and hold the result
        ApplyMatrix(&nearMatrix, &nearVec, (VECTOR *)&vertex);
        eye.vx = total.vx;
        eye.vy = total.vy;
        eye.vz = total.vz;
        target.vx = total.vx;
        target.vy = total.vy;
        target.vz = total.vz;
        eye.vx -= ((VECTOR *)&vertex)->vx;
        eye.vy += ((VECTOR *)&vertex)->vy;
        eye.vz -= ((VECTOR *)&vertex)->vz;
        BattleCopyVector(&g_BattleCamera.wantedEye, &eye);
        BattleCopyVector(&g_BattleCamera.wantedLookAt, &target);
    } else {
        scale = distance * 0x4000 / BATTLE_ANIM_RADIUS_MAX;
        scale *= 2;
        scale *= ReadGeomScreen();
        scale >>= 14;
        *(s32 *)&g_BattleCameraFramedDistance = scale;
        RotMatrixZYX((SVECTOR *)&g_BattleCameraAngles, &farMatrix);
        farVec.vx = 0;
        farVec.vy = 0;
        farVec.vz = scale;
        ApplyMatrix(&farMatrix, &farVec, &nearScreen);
        eye.vx = total.vx;
        eye.vy = total.vy;
        eye.vz = total.vz;
        target.vx = total.vx;
        target.vy = total.vy;
        target.vz = total.vz;
        eye.vx -= nearScreen.vx;
        eye.vy += nearScreen.vy;
        eye.vz -= nearScreen.vz;
        BattleCopyVector(&g_BattleCamera.wantedEye, &eye);
        BattleCopyVector(&g_BattleCamera.wantedLookAt, &target);
    }
}

void BattleHoldCamera(void) {
    if (g_BattleAnimCommandsSuppressed == 0) {
        BattleSetCameraMode(4);
    }
}

void BattleFollowSlotsWithCamera(void) {
    if (g_BattleAnimCommandsSuppressed == 0) {
        BattleSetCameraMode(1);
    }
}

void BattleSetSpriteColorFromAngle(u8 *pEntry, s32 angle) {
    s32 color;

    color = rcos(angle << 6);
    color += 0x1000;
    color >>= 6;
    color += 0x80;
    if (color >= 0x100) {
        color = 0xFF;
    }
    pEntry[0x28] = color;
    pEntry[0x29] = color;
    pEntry[0x2A] = color;
    func_8001F6B0(pEntry);
}
void BattleFreeSpriteColorTask(void) {
    BattleSpriteColorTask *pTask;

    pTask = g_BattleSpriteColorTask;
    if (pTask != NULL) {
        pTask->pSpriteData->prim |= 1;
        TimerWorkListRemoveTask(pTask);
        HeapFree(pTask);
        g_BattleSpriteColorTask = NULL;
    }
}

void BattleSpriteColorTaskTick(BattleSpriteColorTask *pTask) {
    s32 color;
    s32 angle;
    SpriteData *pSpriteData;
    /* the incoming $a0 only survives the angle load; the rest reads a saved copy */
    BattleSpriteColorTask *pSaved = pTask;

    angle = pTask->angle << 6;
    pSpriteData = pSaved->pSpriteData;
    color = rcos(angle);
    color += 0x1000;
    color >>= 6;
    color += 0x80;
    if (color >= 0x100) {
        color = 0xFF;
    }
    pSpriteData->red = color;
    color = rsin(angle);
    color += 0x1000;
    color >>= 6;
    color += 0x80;
    if (color >= 0x100) {
        color = 0xFF;
    }
    pSpriteData->green = color;
    pSpriteData->blue = color;
    func_8001F6B0(pSpriteData);
    pSaved->angle += 1;
}
