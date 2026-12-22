#include "common.h"
#include "psyq/libgpu.h"
#include "system/model.h"
#include "libgear/main.h"
#include "battle/actor.h"
#include "psyq/inline_c.h"
#include "system/memory.h"

#define BATTLE_ACTOR_DEPTH_MAX 0x2D8
#define BATTLE_ACTOR_SHADE_MAX 0x6B
// KeyframeBlock header flags: bit 0 skips the rotation channel, bit 1 the
// translation channel.
#define BATTLE_KEYFRAME_NO_ROTATION 0x1
#define BATTLE_KEYFRAME_NO_TRANSLATION 0x2
#define BATTLE_KEYFRAME_INDEX_NONE 0xFFFF
// A BattleBlock whose tag is 0xFF has no tag (BattleFreeSpriteBlocksByTag is handed
// the ones that do), and a skeleton entry whose index is 0xFFFF owns no mesh part.
#define BATTLE_BLOCK_TAG_NONE 0xFF
#define BATTLE_JOINT_INDEX_NONE 0xFFFF
// The g_BattlePartSlots entries BattleDrawActor builds the actor's view rows from.
#define BATTLE_PART_SLOT_COUNT 2

typedef struct {
    /* 0x0 */ BattleBlock* pBlocks;
    /* 0x4 */ u16 usedCount;
    /* 0x6 */ u16 capacity;
} BattleBlockPool; // Size: 0x8

typedef struct {
    /* 0x0 */ Vertex* pBlocks;
    /* 0x4 */ s16 count;
    /* 0x6 */ u16 unk6;
} BattleSpritePool; // Size: 0x8

typedef struct {
    /* 0x0 */ ModelPart** pParts;
    /* 0x4 */ u32 count;
} BattleModelPartList; // Size: 0x8

typedef struct {
    /* 0x0 */ u16 partIndex;
    /* 0x2 */ u16 parentIndex;
} BattleSkeletonEntry; // Size: 0x4

typedef struct {
    /* 0x00 */ u8 unk00[0x4];
    /* 0x04 */ u16 flags;
    /* 0x06 */ u16 unk06;
    /* 0x08 */ u8 unk08[0x4];
    /* 0x0C */ u16 countA;
    /* 0x0E */ u16 countB;
    /* 0x10 */ u8 unk10[0x8];
} BattleAnimData; // Size: 0x18

// One entry of the battle part-slot table (stride 0x14): the position the
// battle scene lays a part out at, and the divisor its scale is spread over.
typedef struct {
    /* 0x00 */ u16 x;
    /* 0x02 */ u16 y;
    /* 0x04 */ u16 z;
    /* 0x06 */ s16 inUse;
    /* 0x08 */ u8 unk08[0xC];
} BattlePartSlot; // Size: 0x14

// One 0x7C slot of the sprite vertices BattleAllocSpriteSlot hands out: four
// corner coordinates, the interpolation step and the two primitives.
typedef struct {
    /* 0x00 */ u16 x0;
    /* 0x02 */ u16 y0;
    /* 0x04 */ u16 z0;
    /* 0x06 */ u16 pad06;
    /* 0x08 */ u16 x1;
    /* 0x0A */ u16 y1;
    /* 0x0C */ u16 z1;
    /* 0x0E */ s16 is3D; // 0 = the four corners are screen coordinates, 1 = they were projected
    /* 0x10 */ u16 x2;
    /* 0x12 */ u16 y2;
    /* 0x14 */ u16 z2;
    /* 0x16 */ s16 age; // the step the slot is at; 0 = just allocated
    /* 0x18 */ u16 x3;
    /* 0x1A */ u16 y3;
    /* 0x1C */ u16 z3;
    /* 0x1E */ s16 lifetime;
    /* 0x20 */ u16 red;
    /* 0x22 */ u16 green;
    /* 0x24 */ u16 blue;
    /* 0x26 */ s16 redDelta;
    /* 0x28 */ s16 greenDelta;
    /* 0x2A */ s16 blueDelta;
    /* 0x2C */ POLY_FT4 polys[2];
} BattleSpriteSlot; // Size: 0x7C

// One queued sprite tween, stride 0x70 of BattleActor.pEntries: the two model
// positions to interpolate between (start/end), the per-step coordinate history
// the projection writes, and the colour ramp.
typedef struct {
    /* 0x00 */ s16 spriteIndex; // index into pActor->pSprites; negative = idle record
    /* 0x02 */ u8 project3D; // non-zero = start/end are projected to 3D, otherwise to screen
    /* 0x03 */ u8 semiTrans;
    /* 0x04 */ void* pSpritePool; // passed to BattleAllocSpriteSlot
    /* 0x08 */ BattleSpriteSlot* pSlot; // the slot BattleAllocSpriteSlot handed out
    /* 0x0C */ SVECTOR start;
    /* 0x14 */ SVECTOR end;
    /* 0x1C */ DVECTOR projectedStart[8]; // where `start` projects at each of the eight step slots
    /* 0x3C */ DVECTOR projectedEnd[8];   // where `end` projects at each of the eight step slots
    /* 0x5C */ s16 slot; // which of the eight step slots this record is on
    /* 0x5E */ s16 step; // advanced per frame, runs to stepCount
    /* 0x60 */ s16 stepCount;
    /* 0x62 */ u16 lifetime;
    /* 0x64 */ u16 red;
    /* 0x66 */ u16 green;
    /* 0x68 */ u16 blue;
    /* 0x6A */ s16 redDelta;
    /* 0x6C */ s16 greenDelta;
    /* 0x6E */ s16 blueDelta;
} BattleSpriteTween; // Size: 0x70

// One 0x10-byte point of a model list entry: the source position and where its
// projection lands in the packet beside it.
typedef struct {
    /* 0x0 */ u16 vx;
    /* 0x2 */ u16 vy;
    /* 0x4 */ u16 vz;
    /* 0x6 */ s16 spriteIndex; // which sprite's matrix projects this point
    /* 0x8 */ u16 x;
    /* 0xA */ u16 y;
    /* 0xC */ u16 z;
    /* 0xE */ u16 pad0E;
} BattleModelListPoint; // Size: 0x10

// One 0x24-byte entry of BattleActor.pModelListEntries.
typedef struct {
    /* 0x00 */ s16 spriteIndex; // negative = idle entry
    /* 0x02 */ u8 unk02[0x2];
    /* 0x04 */ s16 pointCount;
    /* 0x06 */ u8 unk06[0x4];
    /* 0x0A */ s16 recordCount;
    /* 0x0C */ u8 unk0C[0x2];
    /* 0x0E */ u8 unk0E[0x2];
    /* 0x10 */ u8 unk10[0x4];
    /* 0x14 */ SVECTOR* pPoints;
    /* 0x18 */ BattleModelListPoint* pRecords;
    /* 0x1C */ void** pPackets;
    /* 0x20 */ u8 unk20[0x4];
} BattleModelListEntry; // Size: 0x24

// The three MATRIX slots the battle renderer stages its GTE work in, at the
// start of the PSX scratchpad: the working matrix, the composed rotation and
// the composed light/translation matrix.
typedef struct {
    /* 0x00 */ MATRIX work;
    /* 0x20 */ MATRIX rot;
    /* 0x40 */ MATRIX trans;
} BattleScratchMatrices; // Size: 0x60

extern void* HeapAlloc(u_int allocSize, u_int allocFlags);
extern u_int HeapFree(void* pMem);
extern void HeapChangeCurrentUser(u_int userTag, char** pContentTypes);
extern void BattleResetBlockPool(BattleBlockPool* pPool);
extern void BattleResetSpritePool(BattleSpritePool* pPool);
extern s32 BattleFreeBlock(BattleBlockPool* pPool, BattleBlock* pBlock);
extern u32 ModelResolvePointers(void* pModel);
extern void ModelPartFreeLightData(void* pLightData);
extern void ModelRenderPacket(void* pPart, void* pPacket, u_long* pOT, int flags);
extern void ModelAllocatePackets(ModelPart* pPart, void** ppPacket, void** ppPacketCopy);
extern void ModelInitializePacket(ModelPart* pPart, void* pPacket, s32 packetIndex);
extern void ModelPacketSetBaseTexPage(s16 x, s16 y);
extern void ModelPacketSetBaseClut(s16 x, s16 y);
extern void func_800A3E98(void* pRecord, s32 arg1);
extern void func_800A7948(void* pEntry, SVECTOR* pVec, MATRIX* pMatrix, u_long* pOt, s32 arg4, s32 arg5,
                          s32 arg6);
extern s32 BattleAllocSpriteSlot(void* pPool, s16 arg1);
extern BattlePartSlot g_BattlePartSlots[];
extern u8 g_BattleExtraMatrixFlag;
extern s32 g_GfxOTDepthShift;
extern s16 g_BattleTweenVectorScale;

BattleModelPartList* BattleInitializeMesh(u8* pModel, BattleModelPartList* pList) {
    u32 count;
    u32 i;

    HeapChangeCurrentUser(HEAP_USER_MASA, NULL);
    count = ModelResolvePointers(pModel);
    pList->pParts = HeapAlloc(count * 4, 0);
    pList->count = count;
    if (pList->pParts != NULL) {
        for (i = 0; i < count; i++) {
            pList->pParts[i] = (ModelPart*)(pModel + (0x10 + i * 0x38));
        }
    }
    return pList;
}
BattleSprite* BattleCreateModelSkeleton(BattleModelPartList* pMesh, BattleSkeletonEntry* pEntries, s32 packetIndex,
                            s32 hasTexture, s16 texX, s16 texY, s16 clutX, s16 clutY) {
    int i;
    int numSprites;
    u16 partIndex;
    u16 parentIndex;
    BattleSkeletonEntry* pEntry;
    BattleSprite* pSprites;
    BattleSprite* pSprite;

    HeapChangeCurrentUser(HEAP_USER_MASA, NULL);

    pEntry = pEntries;
    partIndex = pEntry->partIndex;
    numSprites = 0;
    while (partIndex < pMesh->count || partIndex == BATTLE_JOINT_INDEX_NONE) {
        pEntry++;
        partIndex = pEntry->partIndex;
        numSprites++;
    }

    if (numSprites == 0) {
        return NULL;
    }

    // Always account for the root sprite
    numSprites++;

    pSprites = HeapAlloc(numSprites * sizeof(BattleSprite), 0x0);
    if (pSprites == NULL) {
        return NULL;
    }

    pEntry = pEntries;
    pSprite = pSprites + 1;
    i = 1;
    partIndex = pEntry->partIndex;
    parentIndex = pEntry->parentIndex;

    // Root sprite
    pSprites[0].doTransform = 1;
    pSprites[0].doRotate = 1;
    pSprites[0].rotDirection = 1;
    pSprites[0].scale.vx = 0x1000;
    pSprites[0].scale.vy = 0x1000;
    pSprites[0].scale.vz = 0x1000;
    pSprites[0].pParent = NULL;
    pSprites[0].isVisible = 0;
    pSprites[0].jointIndex = BATTLE_JOINT_INDEX_NONE;
    pSprites[0].count = numSprites;
    pSprites[0].pModelPacketBuffer = NULL;
    pSprites[0].pCurModelPacket = NULL;
    pSprites[0].rot[0] = 0;
    pSprites[0].rot[1] = 0;
    pSprites[0].rot[2] = 0;
    pSprites[0].pos[0] = 0;
    pSprites[0].pos[1] = 0;
    pSprites[0].pos[2] = 0;
    pSprites[0].p70 = NULL;
    pSprites[0].p74 = NULL;
    pSprites[0].p78 = NULL;

    while (partIndex < pMesh->count || partIndex == BATTLE_JOINT_INDEX_NONE) {
        if (parentIndex == BATTLE_JOINT_INDEX_NONE) {
            pSprite->pParent = NULL;
        } else {
            pSprite->pParent = &pSprites[parentIndex] + 1;
        }

        pSprite->count = i++;
        pSprite->doTransform = 1;
        pSprite->doRotate = 1;
        pSprite->isVisible = 1;
        pSprite->scale.vx = 0x1000;
        pSprite->scale.vy = 0x1000;
        pSprite->scale.vz = 0x1000;
        pSprite->rotDirection = 0;
        pSprite->scale.pad = 0;
        pSprite->jointIndex = partIndex;

        if (partIndex != BATTLE_JOINT_INDEX_NONE) {
            ModelAllocatePackets(pMesh->pParts[partIndex], &pSprite->pModelPacketBuffer, &pSprite->pCurModelPacket);
            if (pSprite->pModelPacketBuffer == NULL) {
                BattleFreeModelSkeleton(pSprites);
                return NULL;
            }

            if (hasTexture) {
                ModelPacketSetBaseTexPage(texX, texY);
                ModelPacketSetBaseClut(clutX, clutY);
            }

            ModelInitializePacket(pMesh->pParts[partIndex], pSprite->pModelPacketBuffer, packetIndex);
            memcpy(pSprite->pCurModelPacket, pSprite->pModelPacketBuffer, pMesh->pParts[partIndex]->unk20[1].modelPacketSize);
        } else {
            pSprite->pModelPacketBuffer = NULL;
            pSprite->pCurModelPacket = NULL;
        }

        pSprite->rot[0] = 0;
        pSprite->rot[1] = 0;
        pSprite->rot[2] = 0;
        pSprite->pos[0] = 0;
        pSprite->pos[1] = 0;
        pSprite->pos[2] = 0;
        pSprite->p70 = NULL;
        pSprite->p74 = NULL;
        pSprite->p78 = NULL;

        pSprite++;
        pEntry++;

        partIndex = pEntry->partIndex;
        parentIndex = pEntry->parentIndex;
    }

    return pSprites;
}
s32 BattleUpdateSpriteTransforms(BattleSprite* pSprites, s32 scale) {
    MATRIX* pScaleMatrix;
    BattleSprite* pSprite;
    u32 count;
    u32 i;

    pSprite = pSprites;
    pScaleMatrix = (MATRIX*)PSX_SCRATCH;
    pSprite->globalTransform.t[0] = pSprite->pos[0];
    pSprite->globalTransform.t[1] = pSprite->pos[1];
    pSprite->globalTransform.t[2] = pSprite->pos[2];
    count = pSprite->count;
    if (pSprite->rotDirection != 0) {
        RotMatrixYXZ((SVECTOR*)pSprite->rot, &pSprite->globalTransform);
    } else {
        RotMatrix((SVECTOR*)pSprite->rot, &pSprite->globalTransform);
    }
    pScaleMatrix->m[0][0] = (scale * pSprites->scale.vx) >> 12;
    pScaleMatrix->m[0][1] = 0;
    pScaleMatrix->m[0][2] = 0;
    pScaleMatrix->m[1][0] = 0;
    pScaleMatrix->m[1][1] = (scale * pSprites->scale.vy) >> 12;
    pScaleMatrix->m[1][2] = 0;
    pScaleMatrix->m[2][0] = 0;
    pScaleMatrix->m[2][1] = 0;
    pScaleMatrix->m[2][2] = (scale * pSprites->scale.vz) >> 12;
    MulMatrix0(&pSprites->globalTransform, pScaleMatrix, &pSprites->localTransform);
    pSprites->localTransform.t[0] = pSprites->globalTransform.t[0];
    pSprites->localTransform.t[1] = pSprites->globalTransform.t[1];
    pSprites->localTransform.t[2] = pSprites->globalTransform.t[2];
    for (i = 1; i < count; i++) {
        pSprites++;
        if (pSprites->doRotate != 0) {
            if (pSprites->rotDirection != 0) {
                RotMatrixYXZ((SVECTOR*)pSprites->rot, &pSprites->localTransform);
            } else {
                RotMatrix((SVECTOR*)pSprites->rot, &pSprites->localTransform);
            }
            pSprites->doRotate = 0;
        }
        if (pSprites->pParent != NULL && ((BattleSprite*)pSprites->pParent)->doTransform == 1) {
            pSprites->doTransform = 1;
        }
        if (pSprites->doTransform != 0) {
            pSprites->localTransform.t[0] = pSprites->pos[0];
            pSprites->localTransform.t[1] = pSprites->pos[1];
            pSprites->localTransform.t[2] = pSprites->pos[2];
            if (pSprites->pParent != NULL) {
                CompMatrix(&((BattleSprite*)pSprites->pParent)->globalTransform, &pSprites->localTransform,
                           &pSprites->globalTransform);
            } else {
                pSprites->globalTransform = pSprites->localTransform;
            }
        }
    }
    for (i = 1; i < count; i++) {
        pSprite++;
        pSprite->doTransform = 0;
    }
    return count;
}
s32 BattleUpdateScaledSpriteTransforms(BattleSprite* pSprites, s32 scale) {
    BattleSprite* pSprite = pSprites;
    MATRIX* pScaleMatrix = (MATRIX*)PSX_SCRATCH;
    u32 i;
    u32 count;

    pSprites->globalTransform.t[0] = pSprites->pos[0];
    pSprites->globalTransform.t[1] = pSprites->pos[1];
    pSprites->globalTransform.t[2] = pSprites->pos[2];

    count = pSprites->count;

    if (pSprites->rotDirection != 0) {
        RotMatrixYXZ((SVECTOR*)pSprites->rot, &pSprites->globalTransform);
    } else {
        RotMatrix((SVECTOR*)pSprites->rot, &pSprites->globalTransform);
    }

    pScaleMatrix->m[0][0] = (scale * pSprites->scale.vx) >> 0xC;
    pScaleMatrix->m[0][1] = 0;
    pScaleMatrix->m[0][2] = 0;
    pScaleMatrix->m[1][0] = 0;
    pScaleMatrix->m[1][1] = (scale * pSprites->scale.vy) >> 0xC;
    pScaleMatrix->m[1][2] = 0;
    pScaleMatrix->m[2][0] = 0;
    pScaleMatrix->m[2][1] = 0;
    pScaleMatrix->m[2][2] = (scale * pSprites->scale.vz) >> 0xC;

    MulMatrix0(&pSprites->globalTransform, pScaleMatrix, &pSprites->localTransform);

    pSprites->localTransform.t[0] = pSprites->globalTransform.t[0];
    pSprites->localTransform.t[1] = pSprites->globalTransform.t[1];
    pSprites->localTransform.t[2] = pSprites->globalTransform.t[2];

    for (i = 1; i < count; i++) {
        pSprites++;

        if (pSprites->pParent != NULL) {
            if (((BattleSprite*)pSprites->pParent)->doRotate == TRUE) {
                pSprites->doRotate = TRUE;
            }
            if (((BattleSprite*)pSprites->pParent)->doTransform == TRUE) {
                pSprites->doTransform = TRUE;
            }
        }

        if (pSprites->doRotate) {
            MATRIX* pScratch = (MATRIX*)PSX_SCRATCH;

            if (pSprites->rotDirection != 0) {
                RotMatrixYXZ((SVECTOR*)pSprites->rot, &pSprites->localTransform);
            } else {
                RotMatrix((SVECTOR*)pSprites->rot, &pSprites->localTransform);
            }

            pScratch->m[0][0] = pSprites->scale.vx;
            pScratch->m[0][1] = 0;
            pScratch->m[0][2] = 0;
            pScratch->m[1][0] = 0;
            pScratch->m[1][1] = pSprites->scale.vy;
            pScratch->m[1][2] = 0;
            pScratch->m[2][0] = 0;
            pScratch->m[2][1] = 0;
            pScratch->m[2][2] = pSprites->scale.vz;

            MulMatrix0(&pSprites->localTransform, pScratch, &pSprites->localTransform);

            if (pSprites->pParent != NULL) {
                pScratch->m[0][0] = 0x1000000 / ((BattleSprite*)pSprites->pParent)->scale.vx;
                pScratch->m[0][1] = 0;
                pScratch->m[0][2] = 0;
                pScratch->m[1][0] = 0;
                pScratch->m[1][1] = 0x1000000 / ((BattleSprite*)pSprites->pParent)->scale.vy;
                pScratch->m[1][2] = 0;
                pScratch->m[2][0] = 0;
                pScratch->m[2][1] = 0;
                pScratch->m[2][2] = 0x1000000 / ((BattleSprite*)pSprites->pParent)->scale.vz;

                MulMatrix0(pScratch, &pSprites->localTransform, &pSprites->localTransform);
            }
        }

        if (pSprites->doTransform) {
            pSprites->localTransform.t[0] = pSprites->pos[0];
            pSprites->localTransform.t[1] = pSprites->pos[1];
            pSprites->localTransform.t[2] = pSprites->pos[2];

            if (pSprites->pParent != NULL) {
                CompMatrix(&((BattleSprite*)pSprites->pParent)->globalTransform, &pSprites->localTransform,
                           &pSprites->globalTransform);
            } else {
                pSprites->globalTransform = pSprites->localTransform;
            }
        }
    }

    for (i = 1; i < count; i++) {
        pSprite++;
        pSprite->doRotate = FALSE;
        pSprite->doTransform = FALSE;
    }

    return count;
}
void BattleNoOp(void) {
}
void BattleRenderModel(BattleModelPartList* pMesh, BattleSprite* pSkeleton, MATRIX* pLightMatrix,
                   MATRIX* pViewMatrix, s32 arg4, s32 arg5, s32 packetIndex) {
    BattleScratchMatrices* pScratch = (BattleScratchMatrices*)PSX_SCRATCH;
    MATRIX* pRotMatrix = &pScratch->rot;
    MATRIX* pTransMatrix = &pScratch->trans;
    MATRIX* pMatrix = &pScratch->work;
    u_int numChildren;
    u_int i;

    MulMatrix0(pViewMatrix, &pSkeleton->globalTransform, pRotMatrix);
    CompMatrix(pLightMatrix, &pSkeleton->localTransform, pTransMatrix);

    numChildren = pSkeleton->count;
    pSkeleton++;

    for (i = 1; i < numChildren; i++) {
        if (pSkeleton->jointIndex != BATTLE_JOINT_INDEX_NONE) {
            void* pPart;
            void* pPacket;

            MulMatrix0(pRotMatrix, &pSkeleton->globalTransform, pMatrix);
            SetLightMatrix(pMatrix);
            CompMatrix(pTransMatrix, &pSkeleton->globalTransform, pMatrix);
            SetRotMatrix(pMatrix);
            SetTransMatrix(pMatrix);

            pPart = pMesh->pParts[pSkeleton->jointIndex];
            pPacket = ((void**)&pSkeleton->pModelPacketBuffer)[packetIndex];
            ModelRenderPacket(pPart, pPacket, (u_long*)arg5, arg4);
        }
        pSkeleton++;
    }
}
void BattleFreeModelSkeleton(BattleSprite* pSprites) {
    BattleSprite* pSprite;
    s32 i;

    if (pSprites != NULL) {
        pSprite = pSprites;
        for (i = 0; i < pSprites->count; i++, pSprite++) {
            if (pSprite->pModelPacketBuffer != NULL) {
                HeapFree(pSprite->pModelPacketBuffer);
                pSprite->pModelPacketBuffer = NULL;
                pSprite->pCurModelPacket = NULL;
            }
        }
        pSprites->count = 0;
        HeapFree(pSprites);
    }
}
void BattleFreeModelMesh(BattleModelPartList* pList, s32 freeLight) {
    u32 i;

    if (pList != NULL) {
        for (i = 0; i < pList->count; i++) {
            if (pList->pParts != NULL && pList->pParts[i] != NULL && freeLight != 0) {
                ModelPartFreeLightData(pList->pParts[i]);
            }
        }
        if (pList->pParts != NULL) {
            HeapFree(pList->pParts);
            pList->pParts = NULL;
        }
    }
}
/* The stack layout is the function's shape: the memory locals are declared in
   first-use order, and macPoint/tweenVec sit in a nested block so that depth and
   sz (whose address gte_stszotz takes) land below them - without the block every
   sp slot from 0x48 up shifts and ~20 instructions differ.
   Load-bearing spellings, each measured: the tween loop is
   `if (pTween->spriteIndex >= 0) { ... } pTween++;`, so the `++step == 0` continue
   skips the bump exactly as retail does; each tween arm carries its own
   allocate:/done: labels; the 2D arm is the THEN arm and the 3D arm the else;
   pSprite and pSprites are two live copies (walker at sp+0x90, root at sp+0x98)
   and the sprite loop bumps the walker in memory; `(k + pTween->projectedStart)`
   is the only spelling that gives retail's index-first addu.
   Residual: the slot scale is read through BattlePartSlot
   (g_BattlePartSlots[i].x), where retail's object names the field addresses
   D_800D3306/3308/330A (g_BattlePartSlots is 0x800D3304, so those are its +2/+4/+6
   fields), so objdiff reads 99.97%; the linked bytes are identical
   (tools/scripts/check_bin.sh battle: OK). The actor scale is read as `*(u16*)&`
   because actor.h types it `s16` and retail loads it `lhu`. */
void BattleDrawActor(BattleActor* pActor, MATRIX* pLightMatrix, MATRIX* pViewMatrix, s32 flags,
                   s32 texParam, u_long* pOt, s32 quadIndex) {
    u32 count;
    s32 i;
    s32 j;
    s32 k;
    BattleModelPartList* pMesh;
    BattleSprite* pSprite;
    BattleSprite* pSprites;
    Temp8* pTexture;
    u16 scale16;
    BattleScratchMatrices* pScratch = (BattleScratchMatrices*)PSX_SCRATCH;
    MATRIX* pRotMatrix = &pScratch->rot;
    MATRIX* pTransMatrix = &pScratch->trans;
    s32 scale;
    MATRIX* pMatrix = &pScratch->work;
    BattleModelListEntry* pModelList;
    BattleModelListPoint* pPoint;
    BattleSpriteTween* pTween;
    SVECTOR vec;
    s32 macStart[4];
    s32 macEnd[4];
    s32 depth;
    s32 sz;
    s32 shade;

    if (pActor->doUpdate == 0) {
        return;
    }
    pMesh = pActor->pMesh;
    scale16 = pActor->scale;
    pSprite = pActor->pSprites;
    scale = scale16;
    pSprites = pSprite;
    count = pSprites->count;
    for (i = 0; i < BATTLE_PART_SLOT_COUNT; i++) {
        if (g_BattlePartSlots[i].inUse != 0) {
            s16 dx = g_BattlePartSlots[i].x - (u16)pSprite->pos[0];
            s16 dy = g_BattlePartSlots[i].y -
                     ((pSprite->pos[1] - pActor->height * (scale * pSprite->scale.vy >> 12)) >> 13);
            s16 dz = g_BattlePartSlots[i].z - (u16)pSprite->pos[2];
            s32 denominator = SquareRoot0(dx * dx + dy * dy + dz * dz) + 1;

            pViewMatrix->m[i + 1][0] =
                (dx << 12) / denominator * g_BattlePartSlots[i].inUse / (g_BattlePartSlots[i].inUse + denominator);
            pViewMatrix->m[i + 1][1] =
                (dy << 12) / denominator * g_BattlePartSlots[i].inUse / (g_BattlePartSlots[i].inUse + denominator);
            pViewMatrix->m[i + 1][2] =
                (dz << 12) / denominator * g_BattlePartSlots[i].inUse / (g_BattlePartSlots[i].inUse + denominator);
        } else {
            pViewMatrix->m[i + 1][0] = 0;
            pViewMatrix->m[i + 1][1] = 0;
            pViewMatrix->m[i + 1][2] = 0;
        }
    }
    CompMatrix(pLightMatrix, &pSprite->localTransform, pTransMatrix);
    if ((pActor->flags4A & 1) == 0 && g_BattleExtraMatrixFlag != 0) {
        CompMatrix(&pSprite->localTransform, &pActor->pSprites[1].globalTransform, pMatrix);
        SetRotMatrix(pMatrix);
        SetTransMatrix(pMatrix);
        vec.vx = 0;
        vec.vy = 0;
        vec.vz = 0x1000;
        gte_ldv0(&vec);
        gte_mvmva(1, 0, 0, 0, 0);
        gte_stlvnl(macStart);
        vec.vx = 0;
        vec.vy = 0;
        vec.vz = 0;
        gte_ldv0(&vec);
        gte_mvmva(1, 0, 0, 0, 0);
        gte_stlvnl(macEnd);
        vec.vy = -ratan2(macStart[2] - macEnd[2], macStart[0] - macEnd[0]);
        vec.vx = 0;
        vec.vz = 0;
        RotMatrix(&vec, pRotMatrix);
        pRotMatrix->t[0] = macEnd[0];
        pRotMatrix->t[1] = pActor->groundY;
        pRotMatrix->t[2] = macEnd[2];
        CompMatrix(pLightMatrix, pRotMatrix, pRotMatrix);
        shade = pActor->scale - (pActor->groundY - pActor->pSprites->pos[1]) / 4;
        if (shade < 0) {
            shade = 0;
        }
        pMatrix->m[0][0] = shade;
        pMatrix->m[0][1] = 0;
        pMatrix->m[0][2] = 0;
        pMatrix->m[1][0] = 0;
        pMatrix->m[1][1] = shade;
        pMatrix->m[1][2] = 0;
        pMatrix->m[2][0] = 0;
        pMatrix->m[2][1] = 0;
        pMatrix->m[2][2] = shade;
        MulMatrix(pRotMatrix, pMatrix);
        SetRotMatrix(pRotMatrix);
        SetTransMatrix(pRotMatrix);
        vec.vx = pActor->width;
        vec.vy = 0;
        vec.vz = pActor->depth;
        gte_ldv0(&vec);
        gte_rtps();
        gte_stsxy2(&pActor->polys[quadIndex].x0);
        gte_stszotz(&depth);
        vec.vx = -pActor->width;
        gte_ldv0(&vec);
        gte_rtps();
        gte_stsxy2(&pActor->polys[quadIndex].x1);
        gte_stszotz(&sz);
        if (sz < depth) {
            depth = sz;
        }
        vec.vx = pActor->width;
        vec.vz = -pActor->depth;
        gte_ldv0(&vec);
        gte_rtps();
        gte_stsxy2(&pActor->polys[quadIndex].x2);
        gte_stszotz(&sz);
        if (sz < depth) {
            depth = sz;
        }
        vec.vx = -pActor->width;
        gte_ldv0(&vec);
        gte_rtps();
        gte_stsxy2(&pActor->polys[quadIndex].x3);
        gte_stszotz(&sz);
        if (sz < depth) {
            depth = sz;
        }
        depth >>= g_GfxOTDepthShift;
        addPrim(&pOt[depth], &pActor->polys[quadIndex]);
        if (depth > BATTLE_ACTOR_DEPTH_MAX) {
            depth = BATTLE_ACTOR_DEPTH_MAX;
        }
        pActor->depthShade = BATTLE_ACTOR_SHADE_MAX - depth / 8;
    }
    MulMatrix0(pViewMatrix, &pSprite->globalTransform, pRotMatrix);
    pSprite++;
    for (i = 1; i < count; i++, pSprite++) {
        if (pSprite->jointIndex != BATTLE_JOINT_INDEX_NONE && pSprite->isVisible != 0) {
            MulMatrix0(pRotMatrix, &pSprite->globalTransform, pMatrix);
            SetLightMatrix(pMatrix);
            CompMatrix(pTransMatrix, &pSprite->globalTransform, pMatrix);
            if (pSprite->scale.pad > 0) {
                pMatrix->m[0][0] = *(u16*)&pActor->scale;
                pMatrix->m[0][2] = 0;
                pMatrix->m[1][0] = 0;
                pMatrix->m[1][2] = 0;
                pMatrix->m[2][0] = 0;
                pMatrix->m[2][2] = *(u16*)&pActor->scale;
                if (pSprite->scale.pad == 1) {
                    pMatrix->m[0][1] = pTransMatrix->m[0][1];
                    pMatrix->m[1][1] = pTransMatrix->m[1][1];
                    pMatrix->m[2][1] = pTransMatrix->m[2][1];
                } else {
                    pMatrix->m[0][1] = 0;
                    pMatrix->m[1][1] = *(u16*)&pActor->scale;
                    pMatrix->m[2][1] = 0;
                }
            }
            SetRotMatrix(pMatrix);
            SetTransMatrix(pMatrix);
            ModelRenderPacket(pMesh->pParts[pSprite->jointIndex], ((void**)&pSprite->pModelPacketBuffer)[quadIndex],
                              pOt, flags);
        }
    }
    {
        s32 macPoint[4];
        SVECTOR tweenVec;

        pModelList = (BattleModelListEntry*)pActor->pModelListEntries;
        for (i = 0; i < pActor->numModelListEntries; pModelList++, i++) {
            if (pModelList->spriteIndex < 0) {
                continue;
            }
            tweenVec.vx = -g_BattleTweenVectorScale * rsin(pSprites->rot[1] + 0x400) / 0x1000;
            tweenVec.vz = g_BattleTweenVectorScale * rcos(pSprites->rot[1] + 0x400) / 0x1000;
            tweenVec.vy = pActor->swingOffsetY;
            CompMatrix(&pSprites->localTransform, &pSprites[pModelList->spriteIndex].globalTransform, pMatrix);
            SetRotMatrix(pMatrix);
            SetTransMatrix(pMatrix);
            for (j = 0; j < pModelList->pointCount; j++) {
                gte_ldv0(&pModelList->pPoints[j]);
                gte_mvmva(1, 0, 0, 0, 0);
                gte_stlvnl(macPoint);
                ((u16*)((void**)pModelList->pPackets)[j])[2] = (u16)macPoint[0];
                ((u16*)((void**)pModelList->pPackets)[j])[3] = (u16)macPoint[1];
                ((u16*)((void**)pModelList->pPackets)[j])[4] = (u16)macPoint[2];
            }
            pPoint = pModelList->pRecords;
            for (j = 0; j < pModelList->recordCount; j++, pPoint++) {
                CompMatrix(&pSprites->localTransform, &pSprites[pPoint->spriteIndex].globalTransform, pMatrix);
                SetRotMatrix(pMatrix);
                SetTransMatrix(pMatrix);
                gte_ldv0((SVECTOR*)&pPoint->vx);
                gte_mvmva(1, 0, 0, 0, 0);
                gte_stlvnl(macPoint);
                pPoint->x = (u16)macPoint[0];
                pPoint->y = (u16)macPoint[1];
                pPoint->z = (u16)macPoint[2];
            }
            func_800A7948(pModelList, &tweenVec, pLightMatrix, pOt, quadIndex, scale16, pActor->groundY);
        }
    }
    pTexture = pActor->pTextures;
    for (i = 0; i < pActor->numTextures; i++, pTexture++) {
        func_800A3E98(pTexture, texParam);
    }
    pTween = (BattleSpriteTween*)pActor->pEntries;
    for (i = 0; i < pActor->numEntries; i++) {
        if (pTween->spriteIndex >= 0) {
            pTween->slot = (pTween->slot - 1) & 7;
            if (pTween->project3D == 0) {
                CompMatrix(pTransMatrix, &pSprites[pTween->spriteIndex].globalTransform, pMatrix);
                SetRotMatrix(pMatrix);
                SetTransMatrix(pMatrix);
                gte_ldv0(&pTween->start);
                gte_rtps();
                gte_stsxy2(&pTween->projectedStart[pTween->slot]);
                gte_ldv0(&pTween->end);
                gte_rtps();
                gte_stsxy2(&pTween->projectedEnd[pTween->slot]);
                if (++pTween->step == 0) {
                    continue;
                }
                if (pTween->step > pTween->stepCount) {
                    goto allocate;
                }
                if (pTween->pSlot != NULL) {
                    goto done;
                }
            allocate:
                pTween->step = 1;
                pTween->pSlot = (BattleSpriteSlot*)BattleAllocSpriteSlot(pTween->pSpritePool, pTween->semiTrans);
                pTween->pSlot->is3D = 0;
                pTween->pSlot->age = 0;
                pTween->pSlot->lifetime = pTween->lifetime;
                pTween->pSlot->red = pTween->red;
                pTween->pSlot->green = pTween->green;
                pTween->pSlot->blue = pTween->blue;
                pTween->pSlot->redDelta = pTween->redDelta;
                pTween->pSlot->greenDelta = pTween->greenDelta;
                pTween->pSlot->blueDelta = pTween->blueDelta;
                k = pTween->slot;
                k += pTween->step;
                k &= 7;
                pTween->pSlot->x0 = (k + pTween->projectedStart)->vx;
                pTween->pSlot->y0 = (k + pTween->projectedStart)->vy;
                pTween->pSlot->x2 = (k + pTween->projectedEnd)->vx;
                pTween->pSlot->y2 = (k + pTween->projectedEnd)->vy;
            done:
                pTween->pSlot->x1 = (pTween->slot + pTween->projectedStart)->vx;
                pTween->pSlot->y1 = (pTween->slot + pTween->projectedStart)->vy;
                pTween->pSlot->x3 = (pTween->slot + pTween->projectedEnd)->vx;
                pTween->pSlot->y3 = (pTween->slot + pTween->projectedEnd)->vy;
            } else {
            CompMatrix(&pSprites->localTransform, &pSprites[pTween->spriteIndex].globalTransform, pMatrix);
            SetRotMatrix(pMatrix);
            SetTransMatrix(pMatrix);
            {
                s32 side = pTween->slot & 1;
                DVECTOR* pStart = &pTween->projectedStart[side * 4];
                DVECTOR* pEnd = &pTween->projectedEnd[side * 4];

                gte_ldv0(&pTween->start);
                gte_mvmva(1, 0, 0, 0, 0);
                gte_stlvnl(pStart);
                gte_ldv0(&pTween->end);
                gte_mvmva(1, 0, 0, 0, 0);
                gte_stlvnl(pEnd);
                if (++pTween->step == 0) {
                    continue;
                }
                if (pTween->step > pTween->stepCount) {
                    goto allocate3D;
                }
                if (pTween->pSlot != NULL) {
                    goto done3D;
                }
            allocate3D:
                pTween->step = 1;
                pTween->pSlot = (BattleSpriteSlot*)BattleAllocSpriteSlot(pTween->pSpritePool, pTween->semiTrans);
                pTween->pSlot->is3D = 1;
                pTween->pSlot->age = 0;
                pTween->pSlot->lifetime = pTween->lifetime;
                pTween->pSlot->red = pTween->red;
                pTween->pSlot->green = pTween->green;
                pTween->pSlot->blue = pTween->blue;
                pTween->pSlot->redDelta = pTween->redDelta;
                pTween->pSlot->greenDelta = pTween->greenDelta;
                pTween->pSlot->blueDelta = pTween->blueDelta;
                {
                    s32 other = 1 - side;
                    DVECTOR* pFrom = &pTween->projectedStart[other * 4];
                    DVECTOR* pTo = &pTween->projectedEnd[other * 4];

                    pTween->pSlot->x0 = pFrom[0].vx;
                    pTween->pSlot->y0 = pFrom[1].vx;
                    pTween->pSlot->z0 = pFrom[2].vx;
                    pTween->pSlot->x2 = pTo[0].vx;
                    pTween->pSlot->y2 = pTo[1].vx;
                    pTween->pSlot->z2 = pTo[2].vx;
                }
            done3D:
                pTween->pSlot->x1 = pStart[0].vx;
                pTween->pSlot->y1 = pStart[1].vx;
                pTween->pSlot->z1 = pStart[2].vx;
                pTween->pSlot->x3 = pEnd[0].vx;
                pTween->pSlot->y3 = pEnd[1].vx;
                pTween->pSlot->z3 = pEnd[2].vx;
            }
            }
        }
        pTween++;
    }
}
/* func_800A0838: 1238 insns, 8 calls (BattleFreeBlock x3, SquareRoot0 x2,
   ratan2 x2, ApplyMatrix x1), 127 internal labels and 166 memory writes - a
   state machine over the actor's queued blocks (include/battle/actor.h names
   BattleActor.blockTag 0x3C as "func_800A0838 compares it with each queued
   block's tag and sets that block's result bits"). It OWNS both of this unit's
   .rodata tables, which start at the unit's rodata offset 0xA24:
   jtbl_80070514 (9 case words + a trailing zero word, which is the .align 3 pad
   of the NEXT table, so it is reproducible) and jtbl_8007053C at +0x28 (6
   words). Convert it as C with real switch statements and judge with
   check_bin.sh battle, not diff_func. */

// Round 769 (family-leader lane): the body parked below is the R740 body with ONE change, and it
// is the first source-shape finding in nine rounds: retail does NOT keep a separate `pJoint` local.
// Its parameter home at 0x30(sp) is READ, INCREMENTED and STORED at the loop back edge
// (`lw $t3,0x30(sp)` / `addiu $t3,$t3,0x7C` / `sw $t3,0x30(sp)`, .L800A1AF0), which only happens
// when the SOURCE assigns the parameter, so the loop is `for (i = 0; i < numChildren; i++,
// pSkeleton++)` with every `pJoint->` spelled `pSkeleton->`. Measured: 98.55% (was 98.53), 4876
// bytes / 1218 insns (retail 4888 / 1222) and differing rows 668 -> 636, and it fixes the whole
// frame layout the last five notes blamed on an allocator hand-out: the six homes now come out
// a0->0x28, a1->0x30, a2->0x38, a3->0x40, i->0x48, numChildren->0x50 (retail's exactly) and the
// back edge is instruction-for-instruction identical, so R718 fact 1 and R678 fact 3 are CLOSED -
// the spill order was a source-shape difference, not a hand-out. The residual is unchanged and is
// still only the register side: 8 `addu $s6,$s0` pObject copies + 1 `ori` against 5 body-only
// instructions, and the 8-byte frame gap is dead space (retail's saves start at 0x90 against our
// 0x88, so an extra var slot is allocated and unused - the same missing second allocno).
// Also measured this round, dead: block-scoping `maxStep` inside the MOVE_BASE arm (gcc 2.6.0 with
// `{ s32 maxStep; ... }`) is BYTE-IDENTICAL to the file-scope local - it was already block-local, so
// the `local_alloc hands a block-local qty the lowest free callee-saved register` lever does not
// reach retail's `addu $s0,...` maxStep.
// Round 740 (battle family-leader lane): un-parked and re-measured the body below at
// 98.53% / 4876 bytes / 1218 insns against retail's 4888 / 1222 - the R697/R734 numbers
// are not stale, and this body is still the best known for BOTH units that carry this
// function (twin_for.py func_800A0838 -> func_801DDBF8 ratio 1.000; the two .s files are
// instruction-for-instruction identical apart from the free callee, LibGearFreeJointObject
// there and BattleFreeBlock here, so the port is exactly the two substitutions in the
// comment below and nothing else).
// NEW THIS ROUND, the residual as an instruction census instead of a percentage: of 1304
// diff rows only 12 differ in MNEMONIC, every other row is a register operand. Retail-only
// instructions, nine: EIGHT `addu $s6,$s0` (the pObject second-allocno copies; four of the
// eight sit in front of an `addu $a3,$a0` that this body also has) and ONE
// `ori $v0,$zero,0x1` at 0x31440, the TRUE the merged `doRotate`/`doTransform` store pair
// wants, which retail loads in a `beqz` delay slot. Body-only, five: the rotation
// literal-site `sll $v1,$s2,0x10` + `sra $v1,$v1,0x10` pair (retail re-reads
// `lh $v1,0x52($s1)` after the ratan2 jal instead - see the R734 note for why the s16
// rotation field pays for the pair), the `move $a1,$v1` retail keeps in a `bnez` delay slot
// and this body leaves a nop in, one `andi 0x10` + `bnez` pair in the rotation RELATIVE arm
// (the next arm's test repeated), and one `j` that the diff pairs against this body's
// arm-tail `sh`. Nine minus five is the 4 instructions / 12 bytes.
// So the deficit stays one allocator decision: retail splits pObject into two allocnos (the
// copies ARE that split) and keeps `result` in $s5; this body spends $s6 on `result` and
// gives pObject one register. The undefined-behaviour check passes on this body (every local is
// assigned before use on every path: `opcode`/`command` per channel, `delta`/`low`/`literal`
// in the RELATIVE arms, `frame` in the INTERPOLATE arms, `turnAngle` in MOVE_BASE,
// `vec.vx/vy/vz` in each `if`/`else` of the translation ADD arm, `result` initialised at
// entry), so 98.53 is a real score. Three declaration orders were re-measured this round -
// `result` first (shipped), `result` last, and pJoint/pObject swapped - all byte-identical
// at 98.53 / 4876 / 1218, so local declaration order is not the knob.

// Round 697: NEW BEST BODY below, 98.53% / 4876 bytes / 1218 insns against retail's
// 4888 / 1222 - 12 bytes (3-4 instructions) SHORT, so it cannot link yet, but it is
// retail's shape at the three sites the old body got wrong and the only thing left is
// the register side. What changed, one thing: the ROTATION channel's three script-literal
// sites now route the OR through an `s32 literal` temp (the round-602 lever
// e-a-narrow-destination-narrows-the-shift-operand-of-an-or, measured on this function's
// lib_gear twin). Retail has `lb / nop / sll 8` there; the old body had
// `lbu / nop / sll 24 / sra 16` because the destination `pJoint->rotation.vx` is an s16
// field and combine folds the sign-extend into the shift. Two false leads closed, do not
// redo them: the `*(s8*)(pCursor + 1)` spelling (the translation channel's, which does
// emit `lb` there) is BYTE-IDENTICAL at those three sites, and removing one surplus
// instruction with a variable shift (`int new_var = 8; delta << new_var`, a permuter
// candidate that is correct code) measures 98.26% / 4884 / 1220 - on a body at retail's
// size, shrinking is the wrong direction.
// THE WHOLE RESIDUAL IS NOW THE REGISTER SIDE, and where retail's second pObject register
// lives is pinned (grep '($s6)' on the .s: 21 instructions of 1222, all of them the lerp's
// target/start fields): the three LOOPED-ACCUMULATE zero triples (`sh $zero,0xA/0xC/0xE($s6)`
// at 0x31504, 0x31BEC, 0x31FC8, each surrounded by $s0 accesses in the same block), the
// MOVE_BASE arm's trailing curFrame block (0x3142C-0x31454) and the scale channel's STEP
// arm (0x31E80-0x31EB8, the only arm that reads lerp startX/Y/Z instead of pJoint). Two
// registers hold ONE pointer inside a single block there, so the source had a second
// pointer variable live only in the tails; the ten `addu $s6,$s0` are the copies into it
// and the 3-4 missing instructions are what a body which pays for them gets back. A
// per-arm `pObject` copy was measured at 4912 bytes (4 OVER) in round 582's permuter run.
// The previous body (98.25% / 4888 bytes = retail's exact size, no `literal` temp) is at
// git HEAD before this round; it is the linkable-size fallback if the copies are found.
// Round 697: re-measured the R658 body below at 98.25% / 4888 bytes / 1221 insns against
// retail's 4888 / 1222 - the SIZE IS RETAIL'S EXACTLY, so nothing here is stale. Two new
// measured facts, and the residual's full census at the mnemonic level (the 683 differing
// lines reduce to exactly three things; everything else is a register operand):
// 1. WHERE RETAIL'S SECOND pObject REGISTER IS USED, and it is one source construct. $s6
//    appears in only 21 instructions of retail's 1222 (grep '($s6)' on the .s): the three
//    LOOPED-ACCUMULATE zero triples (`sh $zero,0xA/0xC/0xE($s6)` at 0x31504, 0x31BEC,
//    0x31FC8 - one per channel tail, each of whose surrounding instructions use $s0), the
//    MOVE_BASE arm's trailing curFrame block (0x3142C-0x31454), and the scale channel's STEP
//    arm (0x31E80-0x31EB8, the only arm that reads lerp startX/Y/Z instead of pJoint).
//    Every one of those sites is a lerp-target read-modify-write, so the second pointer is
//    the source's lerp-target view, live only inside the tail blocks - NOT a second pObject
//    for the whole arm (a per-arm `pObject` copy was measured at 4912 bytes, 4 OVER retail).
//    The ten `addu $s6,$s0` are the copies into that view; we have 8 and land on retail's
//    byte count by way of 3 extra instructions at the sites in fact 2.
// 2. THE ROTATION CHANNEL'S LITERAL BYTE CANNOT BE BOUGHT, and now we know why: writing it
//    `*(s8*)(pCursor + 1)` (the spelling the translation channel already uses, which emits
//    retail's `lb` there) is BYTE-IDENTICAL at the three rotation sites, because the target
//    is an s16 field: combine sees the truncation and folds sign-extend+<<8 into
//    `lbu / sll 24 / sra 16`, which is 1 instruction MORE than retail's `lb / nop / sll 8`.
//    The translation channel gets `lb` only because its target is s32. So the 3 extra
//    instructions are the price of an s16 store, and any body that removes them is 12 bytes
//    SHORT of retail: measured 98.26% / 4884 / 1220 with the permuter candidate below, i.e.
//    unlinkable. The 3 instructions have to be paid for by the copies of fact 1.
// Permuter, run 4 (4 min, -j2, 931 iterations) from this body: base 4125 -> 3797, and its
// only edit is `int new_var = 8; ... delta << new_var` at the vz site - correct code (a
// variable shift of 8), but it measures 98.26% / 4884 bytes / 1220 insns, 4 bytes SHORT,
// so it is rejected. (objdiff's fuzzy number moved 0.01% on a 4-byte shrink; do not read
// PERMUTER_BETTER on this function as a find - measure the byte count.)
// Round 678: un-parked and re-measured the R658 body below: it still reads 98.25% / 4888
// bytes / 1221 insns against retail's 4888 / 1222, so the R658 numbers are not stale. No
// new match. Three facts pinned this round, all from retail's `.s`, that narrow the one
// residual further than the notes above:
// 1. WHICH SITES NEED $s6. All ten `addu $s6,$s0` copies feed a block that reaches the
//    same object through BOTH registers: the MOVE_BASE arm's trailing curFrame block
//    (`.L800A0F1C: lh $v0,0x10($s6)`, there because maxStep has taken $s0); the
//    LOOPED-ACCUMULATE `targetX/Y/Z = 0` triple (`sh $zero,0xA/0xC/0xE($s6)` three
//    instructions after the same block does `sh $v0,0x10($s0)`, .L800A0FE0); and the SCALE
//    STEP arm's lerp, where the whole `.L800A1970` block reads 0x4/0x6/0x8 through $s6 while
//    its exit delay slot stores `sh $zero,0x10($s0)`. The rest of the function, including
//    the merged tail at .L800A0F48, reads pObject straight out of $s0. So the copies are
//    cross-jump's price for merging those three blocks, not a source-level second pointer.
// 2. THE REGISTER THE COPIES TARGET IS `result` HERE. Retail keeps `result` in $s5
//    (`addu $s5,$zero,$zero` in the prologue, `addu $v0,$s5,$zero` in the epilogue) and
//    spends $s6 on the second pObject allocno; this body puts `result` in $s6, so the
//    conflict is pObject-copy vs `result` for $s6 as much as maxStep vs pObject for $s0.
// 3. THE STACK SLOTS ARE THE SAME SIX, only their occupants differ. Retail's 0x30(sp) is
//    `pJoint`'s spill (the prologue's `sw $a1,0x30` is pJoint = pSkeleton, and the back
//    edge does `lw $t3,0x30(sp)` / `addiu $t3,0x7C` / `sw $t3,0x30(sp)`), not an incoming
//    arg home; pSkeleton itself has no home. Both bodies use {0x28 pPool, 0x30, 0x38
//    objectType, 0x40, 0x48 i, 0x50 numChildren} and differ only in which of {pJoint,
//    objectType, scale} takes 0x30/0x38/0x40. So the whole frame difference is the 8 unused
//    bytes between our spills (top 0x54) and the saves, which start at 0x88 here and 0x90 in
//    retail - R643 already measured that no dead local reaches that (it shifts every slot).
// Round 658: NEW BEST 98.25% / 4888 bytes / 1221 insns (retail 4888 / 1222; was 97.43%).
// The one measured gain: the SCALE channel's tail does NOT re-read `pObject->opcode`.
// Retail caches the masked value at the channel entry and reuses it in the tail:
// `andi $t2,$v0,0xF` (entry, 0x31C30), then in the tail `andi $v1,$t2,0xFF; li $v0,0x5;
// bne $v1,$v0` (0x31FD8) - the redundant `andi 0xff` is a u8 local being re-truncated for
// a comparison, and the cached value lands in a TEMP ($t2), not in the shared `opcode`
// local ($fp in channel 1, $s2 in channel 2, both masked at the tail as `andi $v1,$reg,0xF`).
// So the scale channel owns a separate u8 local (named `command` here) holding
// `pObject->opcode & MASK`, used by its switch AND its tail. Writing the tail as
// `(pObject->opcode & MASK)` inline costs 2 extra instructions (lbu + andi reload) and
// reads 97.43%; assigning the shared `opcode` local instead is R593's rejected 4880-byte
// body. The u8 local gives retail's shapes at both sites for a net 0 instructions.
// Residual (unchanged, one allocator decision): retail carries pObject in BOTH $s0 and
// $s6 (8 `addu $s6,$s0` copies at arm entries here; 10 counting channel 1-2 tails) and
// spills objectType to 0x38(sp) where this body spills it to 0x30(sp), so retail's frame
// is 0xB8 against 0xB0 and the register map differs in 319 rows (all register operands).
// Cause is the one MOVE_BASE contest: retail gives maxStep $s0 (`.L800A0E64 addu $s0,...`),
// which clobbers pObject's home mid-arm, hence the copies and $s6; this body gives maxStep
// $s2 and keeps pObject in $s0, so it needs none and is exactly one instruction short.
// Permuter on this 98.25% body (5 min, -j2, 1061 iters): PERMUTER_BETTER 4125 -> 3797, but
// both edits are dead: the nested `targetZ=(targetY=(targetX=0))` assignment measures
// 98.25% / 4888 / 683 lines exactly (identical), and the other is WRONG CODE - it stores
// `8` into pJoint->rotation.vy and then shifts by `pJoint->rotation.vy`, an extra store
// retail does not have (retail's literal site is `lbu $a0,0x1($v1)` / `lb $v0,0x2($v1)` /
// `sll $v0,$v0,0x8` / `or`, i.e. a signed load, so it also changes the shift operand).
// Round 633: the same body re-measured 97.43% / 4888 bytes / 1221 insns (retail
// 4888 / 1222). New factual corrections to the notes above, all measured this round:
// - The save set is IDENTICAL to retail's (ra + fp + s0-s7 = 10 words, .frame
//   regs=10/0 both sides). The frame is 176 (0xB0) here against retail's 184 (0xB8)
//   purely because retail's local-alloc left two extra DEAD slot words: retail's
//   highest referenced slot is 0x50 and its saves start at 0x90, so 0x54..0x8F is
//   unused. So the 8 bytes are not an extra saved register, as the R582 note guessed.
// - WHY retail makes the ten `addu s6,s0` copies, now pinned: retail's tail block
//   .L800A0F48 uses $s0 for pObject in every access EXCEPT the last group
//   (`sh $zero,0xA($s6)` etc.), so retail carries pObject in two callee-saved
//   registers and copies s0->s6 on every arm exit; the copies land in the load/branch
//   delay slots my compile fills with nops (retail 180 nops, this body 172, no copies).
//   In the MOVE_BASE arm the copy at 0x31314 exists because maxStep takes $s0 there -
//   .L800A0E64 does `addu $s0,$v0,$v1` and clobbers the s0 copy of pObject - while this
//   body gives maxStep $s2 (`addu $18,$2,$3`) and keeps pObject in $s0 for the whole arm.
//   So the residual is one priority contest in global_alloc: pObject (long range, many
//   refs, live from the arm entry to the tail) against maxStep (3 refs over a ~20-insn
//   range that crosses two calls). Whichever wins $s0 decides the whole register map:
//   retail then spills objectType to 0x38(sp)/reloads it as t3,t4 nine times and uses
//   s7 for moveY, this body keeps objectType in a register and puts maxStep in s2.
// - Round 593's permuter candidate (re-read `pObject->opcode` at the ROTATION channel
//   tail) is WRONG CODE: retail's rotation looped arm compares `andi v1,$fp,0xF`
//   (.L800A0FAC), i.e. the cached `opcode` local, not a re-read. Measured anyway:
//   +1 insn, 4892 bytes, 97.38% - rejected.
// - Measured dead this round: splitting the ratan2 out of the turnAngle expression
//   (`angle = ratan2(-moveX,-moveZ); turnAngle = pJoint->rotation.vy; angle = (angle -
//   turnAngle) & MASK;`) - it DOES buy retail's `lh v1,0x52(s1)` AFTER the jal (and the
//   lhu->lh) and frees $s2, but the body drops to 97.20% / 4848 bytes / 1211 insns,
//   40 bytes SHORT, so it cannot link.
// - Preset screen on this body: 2.6.0 (unit flags) 97.43; 2.6.0 -O3 97.43; 2.6.0 -G0
//   97.43; 2.6.0 -O1 75.65; 2.7.2 94.49; 2.7.2-cdk 91.82. The preset is right; this is
//   not a compiler-version residual.

// Parked body: 95.66% / 4876 bytes / 1218 insns against retail's 4888 / 1222
// (12 bytes and 3 instructions SHORT). This is the body lib_gear/main/main parks
// for func_801DDBF8 (twin_for.py ratio 1.000 - the same function, 1238 insns each
// in the two .s files), ported here and re-measured: it scores the same 95.66% in
// this unit, up from the 83.57% body that was parked here. Two substitutions only:
// Temp4* pList -> BattleBlockPool* pPool, LibGearFreeJointObject(pList,
// (Temp3*)pObject) -> BattleFreeBlock(pPool, (BattleBlock*)pObject). The whole
// two-switch state machine, both owned jump tables and the ApplyMatrix site are
// instruction-identical; everything left is register allocation.
// Residual, and all of it is one cause: retail spills objectType (a2) into a home
// slot at 0x38(sp) and reloads it as t3/t4 at nine sites, and it spills scale (a3)
// at 0x40(sp); this body keeps objectType in $s8 and reaches the scale slot only
// where it needs it. That is why the frame is 0xA0 here against retail's 0xB8
// (24 bytes of dead stack on retail's side too) and why the prologue's four
// parameter stores come out a0,a3,a1 here against retail's a0..a3.
// Cause, per the twin's R521 measurement (it merged the twin's two residuals into
// one): retail holds pObject in $s0 AND makes ten `addu s6,s0` copies at arm
// entries - the cross-jump-merged channel tail wanting its input in a fixed
// register, because in the MOVE_BASE arm retail runs maxStep in $s0. Two
// callee-saved registers holding one pointer is what leaves objectType without a
// register. This body's pObject stays in $s0 through the arm, so it needs no copy
// and has $s8 free. Ten copies at ten entries is not a source pseudo, so the three
// short instructions cannot be bought by adding one.
// Measured here (4876 bytes unless noted): declaration order of the MOVE_BASE
// locals (maxStep before dist) - 95.66%, identical. Measured on the twin in R500
// and R521, not re-run here: three separate per-channel pointer locals
// (pRotObject/pTransObject/pScaleObject) 95.46%, and the four SET/ADD arms' double
// cursor advance, the RELATIVE arms' field-advance-before-read and the u8 `low`
// local are already in this body (they are what took the twin 82.84 -> 95.66).
// Known remaining diff in the RELATIVE arms of the rotation channel only: retail
// reads the literal's high byte with `lb` + `sll 8`, this body with `lbu` +
// `sll 24`/`sra 16` (the translation channel's 32-bit LVEC3 target matches).
// Permuter (one 4-minute run, -j2, 219 iterations): PERMUTER_BETTER 7846 -> 7077.
// Ported and measured, then rejected. The candidate's one substantive edit was a
// second copy of pObject inside the scale channel's STEP arm (`pScale = pObject;`
// before `curFrame = 0`, and the arm's tail then using pScale). It is real in
// retail - the SCALE STEP arm does make its copy THERE (`addu s6,s0` at 0x31E30,
// in the arm, not at the channel entry) - but porting it scores 96.04% with 4912
// bytes / 1227 insns against retail's 4888 / 1222 and 781 differing lines, i.e.
// four instructions OVER and 55 more lines than this body: gcc then also reshuffles
// registers this body already has right. objdiff's fuzzy number is not monotone,
// so this body stays. The candidate's other edit (`isLiteral = delta != -0x80`)
// changes nothing on its own (identical score and line count).
// The LIBGEAR_* constants and the JointObject view below duplicate
// lib_gear/main/main.c's file-local spellings; they belong in include/libgear/main.h.
// Temp3::opcode & this mask is the command the queued-object update dispatches on,
// and the update's result bits below. The spellings are lib_gear/main/main.c's, where
// this function also lives; they belong in include/libgear/main.h and are repeated
// here only because that unit defines them file-locally.
#define LIBGEAR_JOINT_OPCODE_MASK 0xF
#define LIBGEAR_JOINT_OBJECT_SET 0
#define LIBGEAR_JOINT_OBJECT_RELATIVE 1
#define LIBGEAR_JOINT_OBJECT_ADD 2
#define LIBGEAR_JOINT_OBJECT_STEP 4
#define LIBGEAR_JOINT_OBJECT_ACCUMULATE 5
#define LIBGEAR_JOINT_OBJECT_NO_X 0x10
#define LIBGEAR_JOINT_OBJECT_NO_Y 0x20
#define LIBGEAR_JOINT_OBJECT_NO_Z 0x40
#define LIBGEAR_SCRIPT_LITERAL -0x80
#define LIBGEAR_JOINT_UPDATE_ADVANCED 0x1
#define LIBGEAR_JOINT_UPDATE_FINISHED 0x2
#define LIBGEAR_JOINT_UPDATE_LOOPED 0x4
#define LIBGEAR_JOINT_UPDATE_ADVANCED_ANY 0x100
#define LIBGEAR_JOINT_UPDATE_FINISHED_ANY 0x200
#define LIBGEAR_JOINT_UPDATE_LOOPED_ANY 0x400
#define LIBGEAR_JOINT_FRAME_ACCUMULATE_MAX 0x7D00
#define LIBGEAR_ANGLE_MASK 0xFFF
#define LIBGEAR_ANGLE_HALF_TURN 0x800
#define LIBGEAR_ANGLE_FULL_TURN 0x1000

// A joint's queued object (Temp3) as the update reads it: bytes 0x4..0xE are a byte
// script while opcode & 0xF is below LIBGEAR_JOINT_OPCODE_INTERPOLATE and an
// interpolation from there up, so they share one union.
typedef struct {
    /* 0x0 */ u8* pScript;
    /* 0x4 */ u8* pCursor;
} JointObjectStep;
typedef struct {
    /* 0x0 */ s16 startX;
    /* 0x2 */ s16 startY;
    /* 0x4 */ s16 startZ;
    /* 0x6 */ s16 targetX;
    /* 0x8 */ s16 targetY;
    /* 0xA */ s16 targetZ;
} JointObjectLerp;
typedef union {
    JointObjectStep step;
    JointObjectLerp lerp;
} JointObjectValue;
typedef struct {
    /* 0x0  */ u8 inUse;
    /* 0x1  */ u8 loops;
    /* 0x2  */ u8 opcode;
    /* 0x3  */ u8 type;
    /* 0x4  */ JointObjectValue value;
    /* 0x10 */ s16 curFrame;
    /* 0x12 */ s16 endFrame;
} JointObject; // Size: 0x14

// Parked body: 97.43% / 4888 bytes / 1221 insns against retail's 4888 / 1222 - the
// SIZE IS RETAIL'S EXACTLY and the one missing instruction is one of retail's ten
// `addu s6,s0` pObject copies. (The same body without the second clamp site's reload
// measures 97.50% / 4892 / 1223; that number is higher and its instruction list is
// one worse, so this is the body kept - objdiff's fuzzy score is not monotone.)
// Round 592: start is the R582 body lib_gear/main/main parks for func_801DDBF8
// (twin_for.py ratio 1.000 - the same function, so the two lanes measure one body);
// substitutions Temp4* pList -> BattleBlockPool* pPool and
// LibGearFreeJointObject(pList, (Temp3*)pObject) -> BattleFreeBlock(pPool,
// (BattleBlock*)pObject). New this round, each measured with diff_func.sh:
// - BOTH `(angle < 0 ? -angle : angle) >= maxStep` clamps are retail's THREE-ARM
//   form, `if ((angle < 0 ? -angle : angle) < maxStep) vy = turnAngle + angle;
//   else if (angle >= 0) vy = turnAngle + maxStep; else vy = turnAngle - maxStep;`
//   - retail adds turnAngle inside EACH arm (`addu v0,a1,a0` / `addu v0,a1,s0` /
//   `subu v0,a1,s0`), so the clamp is not a phi. 96.86 -> 97.50, and it removes the
//   two `nop`+`negu` pairs the twin listed as its residual 3.
// - the SECOND clamp site (rotation.vx, inside MOVE_BASE) must NOT hold the angle in
//   the `turnAngle` local: retail re-reads it with `lh v1,0x50(s1)` AFTER the two
//   calls, so the body reads pJoint->rotation.vx inline at all three arms. Costs the
//   0.07% the twin predicted and buys retail's exact 4888 bytes (97.50 -> 97.43).
// Residual, one allocator decision: retail saves all nine callee-saved registers
// (s0-s7, fp), spills objectType (a2) to 0x38(sp) and reloads it as t3/t4 at nine
// sites while carrying pObject in BOTH $s0 and $s6 (ten `addu s6,s0` at arm entries),
// so its frame is 0xB8; this body keeps objectType in $fp and pObject in $s0 only, so
// it is 0xA8 and exactly one instruction short. That is one allocno hand-out, not a
// spelling: the twin measured parameter-as-cursor, three per-channel pointer locals, a
// re-read of the field after the switch, and declaration order, all dead, and its R582
// permuter found only a per-arm pObject copy (4912 bytes, over). Third residual, 3
// instructions: the rotation channel's literal high byte is `lbu`+`sll 24`+`sra 16`
// here against retail's `lb`+`sll 8` (combine folds the sign-extend into the shift
// because the target is s16). Measured dead: `((s8*)pCursor)[1]`, `pCursor[1]` into the
// s8 local, and swapping the `|` operands - all byte-identical to the shipped text.
// Preset note: this unit compiles with the same cc1 (gcc 2.6.0) as lib_gear/main/main,
// so the twin's percentages port exactly.
// Round 593: un-parked this body, re-measured 97.43% / 4888 bytes / 1221 insns = retail's
// exact 4888 / 1222 (one nop stands where retail's tenth `addu s6,s0` copy is), then ran the
// permuter on it (4 min, -j2, 1000 iterations): PERMUTER_BETTER 4926 -> 4546, and its one
// substantive edit is CORRECT code - the scale channel's tail re-reads `pObject->opcode & 0xF`
// where the rotation/translation channels keep their `opcode` local, so `opcode = pObject->opcode;`
// before that switch and `(opcode & MASK)` in its tail is the symmetric spelling (opcode is not
// written by any scale arm). Ported and measured: 97.75% (higher) but 4880 bytes / 1219 insns -
// TWO instructions SHORT of retail, so it cannot link; rejected and this exact-size body kept.
// Frame is 0xB0 here against retail's 0xB8 and the four parameter homes come out a0/a2/a3/a1
// against retail's a0/a1/a2/a3, i.e. the same allocno hand-out that the residual below describes.
// Round 718: re-measured this body at 98.53% / 4876 bytes / 1218 insns (retail 4888 / 1222) and
// replaced the "668 differing lines" reading with objdiff's per-instruction census, which is the
// whole residual in one line: 1069 instructions identical, 142 DIFF_ARG_MISMATCH (register
// operands only), 5 DIFF_DELETE, 6 DIFF_REPLACE, 2 DIFF_INSERT. Only 13 rows are structural; every
// other row is the allocno hand-out below. Two measurements are new:
// - The five parameter/home slots are the same set, assigned in a different order: this body spills
//   a0->0x28, a2->0x30, a3->0x38, a1->0x40, i->0x48 and has vars=120 (frame 0xB0); retail spills
//   a0->0x28, a1->0x30, a2->0x38, a3->0x40, i->0x48, numChildren->0x50 with vars=128 (frame 0xB8).
//   numChildren gets no home here (it stays in a register), so retail's 8 extra frame bytes and its
//   nine `lw $t3,0x38(sp)` objectType reloads are one consequence of that hand-out, not a second
//   residual. The ApplyMatrix site is the same shape on both sides (`lw $t4,<home of pSkeleton>` /
//   `addiu $a0,$t4,0x2C`), so the source is equivalent there.
// - turnAngle as a 32-bit local is the shape of retail's LOAD (`lh $v1,0x52($s1)`; the s16 local
//   needs `lhu` + `sll` + `sra`), and that is what the permuter's only edit pointed at (u32
//   turnAngle, base 3186 -> 3003 over 1027 iterations). MEASURED, s32 and u32 spellings both:
//   98.46% / 4868 bytes / 1216 insns - the load becomes one instruction and the body then lacks two
//   MORE than it already does, so it moves 8 bytes further from retail and cannot link. Rejected;
//   the s16 spelling stays because it is the closer size. Same trap as R697's `literal` temp: on a
//   body 12 bytes SHORT, any change that shortens is wrong by construction, and PERMUTER_BETTER on
//   this function is a falling mismatch count, not a find.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc21", func_800A0838);
#else
s32 func_800A0838(BattleBlockPool* pPool, ModelJoint* pSkeleton, u32 objectType, s32 scale) {
    s32 result;
    JointObject* pObject;
    // R769: no pJoint local, the parameter itself is the induction variable
    u32 i;
    u32 numChildren;
    s16 frame;
    u8* pCursor;
    u8 opcode;
    u8 command;
    s8 delta;
    u8 low;
    SVECTOR vec;
    VECTOR out;
    s16 dx;
    s16 dy;
    s16 dz;
    s32 dist;
    s32 angle;
    s32 maxStep;
    s32 moveX;
    s32 moveY;
    s32 moveZ;
    s16 turnAngle;
    s32 literal;

    result = 0;
    numChildren = pSkeleton->numChildren;
    // R769: (pJoint = pSkeleton dropped)

    for (i = 0; i < numChildren; i++, pSkeleton++) {

        // Rotation channel
        if (pSkeleton->pRotationObject != NULL) {
            pObject = (JointObject*)pSkeleton->pRotationObject;
            opcode = pObject->opcode;

            switch (opcode & LIBGEAR_JOINT_OPCODE_MASK) {
            case LIBGEAR_JOINT_OBJECT_SET:
                pCursor = pObject->value.step.pCursor;
                if (!(opcode & LIBGEAR_JOINT_OBJECT_NO_X)) {
                    pSkeleton->rotation.vx = *(u16*)pCursor;
                    pCursor += 2;
                    pObject->value.step.pCursor += 2;
                }
                if (!(opcode & LIBGEAR_JOINT_OBJECT_NO_Y)) {
                    pSkeleton->rotation.vy = *(u16*)pCursor;
                    pCursor += 2;
                    pObject->value.step.pCursor += 2;
                }
                if (!(opcode & LIBGEAR_JOINT_OBJECT_NO_Z)) {
                    pSkeleton->rotation.vz = *(u16*)pCursor;
                    pCursor += 2;
                    pObject->value.step.pCursor += 2;
                }
                break;

            case LIBGEAR_JOINT_OBJECT_RELATIVE:
                if (!(opcode & LIBGEAR_JOINT_OBJECT_NO_X)) {
                    delta = *(s8*)pObject->value.step.pCursor++;
                    if (delta != LIBGEAR_SCRIPT_LITERAL) {
                        pSkeleton->rotation.vx += delta;
                    } else {
                        pCursor = pObject->value.step.pCursor;
                        pObject->value.step.pCursor++;
                        low = pCursor[0];
                        pObject->value.step.pCursor++;
                        delta = pCursor[1];
                        literal = low | (delta << 8);
                        pSkeleton->rotation.vx = literal;
                    }
                }
                if (!(opcode & LIBGEAR_JOINT_OBJECT_NO_Y)) {
                    delta = *(s8*)pObject->value.step.pCursor++;
                    if (delta != LIBGEAR_SCRIPT_LITERAL) {
                        pSkeleton->rotation.vy += delta;
                    } else {
                        pCursor = pObject->value.step.pCursor;
                        pObject->value.step.pCursor++;
                        low = pCursor[0];
                        pObject->value.step.pCursor++;
                        delta = pCursor[1];
                        literal = low | (delta << 8);
                        pSkeleton->rotation.vy = literal;
                    }
                }
                if (!(opcode & LIBGEAR_JOINT_OBJECT_NO_Z)) {
                    delta = *(s8*)pObject->value.step.pCursor++;
                    if (delta != LIBGEAR_SCRIPT_LITERAL) {
                        pSkeleton->rotation.vz += delta;
                    } else {
                        pCursor = pObject->value.step.pCursor;
                        pObject->value.step.pCursor++;
                        low = pCursor[0];
                        pObject->value.step.pCursor++;
                        delta = pCursor[1];
                        literal = low | (delta << 8);
                        pSkeleton->rotation.vz = literal;
                    }
                }
                break;

            case LIBGEAR_JOINT_OBJECT_ADD:
                pCursor = pObject->value.step.pCursor;
                if (!(opcode & LIBGEAR_JOINT_OBJECT_NO_X)) {
                    pSkeleton->rotation.vx += *(u16*)pCursor;
                    pCursor += 2;
                    pObject->value.step.pCursor += 2;
                }
                if (!(opcode & LIBGEAR_JOINT_OBJECT_NO_Y)) {
                    pSkeleton->rotation.vy += *(u16*)pCursor;
                    pCursor += 2;
                    pObject->value.step.pCursor += 2;
                }
                if (!(opcode & LIBGEAR_JOINT_OBJECT_NO_Z)) {
                    pSkeleton->rotation.vz += *(u16*)pCursor;
                    pCursor += 2;
                    pObject->value.step.pCursor += 2;
                }
                break;

            case LIBGEAR_JOINT_OPCODE_INTERPOLATE:
                frame = pObject->curFrame + 1;
                pSkeleton->rotation.vx = pObject->value.lerp.startX +
                    (pObject->value.lerp.targetX * frame) / pObject->endFrame;
                pSkeleton->rotation.vy = pObject->value.lerp.startY +
                    (pObject->value.lerp.targetY * frame) / pObject->endFrame;
                pSkeleton->rotation.vz = pObject->value.lerp.startZ +
                    (pObject->value.lerp.targetZ * frame) / pObject->endFrame;
                break;

            case LIBGEAR_JOINT_OBJECT_STEP:
                dx = (pObject->value.lerp.targetX - pSkeleton->rotation.vx) / pObject->endFrame;
                dy = (pObject->value.lerp.targetY - pSkeleton->rotation.vy) / pObject->endFrame;
                dz = (pObject->value.lerp.targetZ - pSkeleton->rotation.vz) / pObject->endFrame;
                if ((dx == 0) && (dy == 0) && (dz == 0)) {
                    pObject->curFrame = pObject->endFrame;
                    pSkeleton->rotation.vx = pObject->value.lerp.targetX;
                    pSkeleton->rotation.vy = pObject->value.lerp.targetY;
                    pSkeleton->rotation.vz = pObject->value.lerp.targetZ;
                } else {
                    pSkeleton->rotation.vx += dx;
                    pSkeleton->rotation.vy += dy;
                    pSkeleton->rotation.vz += dz;
                    pObject->curFrame = 0;
                }
                break;

            case LIBGEAR_JOINT_OBJECT_ACCUMULATE:
                pObject->value.lerp.startX += pObject->value.lerp.targetX;
                pSkeleton->rotation.vx += pObject->value.lerp.startX;
                pObject->value.lerp.startY += pObject->value.lerp.targetY;
                pSkeleton->rotation.vy += pObject->value.lerp.startY;
                pObject->value.lerp.startZ += pObject->value.lerp.targetZ;
                pSkeleton->rotation.vz += pObject->value.lerp.startZ;
                break;

            case LIBGEAR_JOINT_OPCODE_MOVE_BASE:
            case LIBGEAR_JOINT_OPCODE_MOVE_BASE + 1:
                moveX = pObject->value.lerp.targetX - pSkeleton->translation.x;
                moveY = pObject->value.lerp.targetY - pSkeleton->translation.y;
                moveZ = pObject->value.lerp.targetZ - pSkeleton->translation.z;
                dist = SquareRoot0((moveX * moveX) + (moveY * moveY) + (moveZ * moveZ)) + 1;
                turnAngle = pSkeleton->rotation.vy;
                angle = (ratan2(-moveX, -moveZ) - turnAngle) & LIBGEAR_ANGLE_MASK;
                if (angle >= LIBGEAR_ANGLE_HALF_TURN) {
                    angle -= LIBGEAR_ANGLE_FULL_TURN;
                }
                maxStep = pObject->value.lerp.startY +
                    ((dist + pObject->curFrame) * pObject->value.lerp.startZ) /
                        pObject->value.lerp.startX;
                if ((angle < 0 ? -angle : angle) < maxStep) {
                    pSkeleton->rotation.vy = turnAngle + angle;
                } else if (angle >= 0) {
                    pSkeleton->rotation.vy = turnAngle + maxStep;
                } else {
                    pSkeleton->rotation.vy = turnAngle - maxStep;
                }
                if ((opcode & LIBGEAR_JOINT_OPCODE_MASK) == LIBGEAR_JOINT_OPCODE_MOVE_BASE) {
                    angle = (ratan2(moveY, SquareRoot0((moveX * moveX) + (moveZ * moveZ))) -
                                pSkeleton->rotation.vx) &
                        LIBGEAR_ANGLE_MASK;
                    if (angle >= LIBGEAR_ANGLE_HALF_TURN) {
                        angle -= LIBGEAR_ANGLE_FULL_TURN;
                    }
                    if ((angle < 0 ? -angle : angle) < maxStep) {
                        pSkeleton->rotation.vx = pSkeleton->rotation.vx + angle;
                    } else if (angle >= 0) {
                        pSkeleton->rotation.vx = pSkeleton->rotation.vx + maxStep;
                    } else {
                        pSkeleton->rotation.vx = pSkeleton->rotation.vx - maxStep;
                    }
                }
                if (pObject->curFrame < LIBGEAR_JOINT_FRAME_ACCUMULATE_MAX) {
                    pObject->curFrame += pObject->endFrame;
                }
                break;
            }

            pObject->curFrame++;
            if (pObject->curFrame >= pObject->endFrame) {
                if (pObject->loops == 0) {
                    if (pObject->type == objectType) {
                        result |= LIBGEAR_JOINT_UPDATE_FINISHED;
                    }
                    result |= LIBGEAR_JOINT_UPDATE_FINISHED_ANY;
                    BattleFreeBlock(pPool, (BattleBlock*)pObject);
                    pSkeleton->pRotationObject = NULL;
                } else {
                    if (pObject->type == objectType) {
                        result |= LIBGEAR_JOINT_UPDATE_LOOPED;
                    }
                    result |= LIBGEAR_JOINT_UPDATE_LOOPED_ANY;
                    if ((opcode & LIBGEAR_JOINT_OPCODE_MASK) < LIBGEAR_JOINT_OPCODE_INTERPOLATE) {
                        pObject->curFrame = 0;
                        pObject->value.step.pCursor = pObject->value.step.pScript;
                    } else {
                        pObject->curFrame = -1;
                        if ((opcode & LIBGEAR_JOINT_OPCODE_MASK) == LIBGEAR_JOINT_OBJECT_ACCUMULATE) {
                            pObject->value.lerp.targetX = 0;
                            pObject->value.lerp.targetY = 0;
                            pObject->value.lerp.targetZ = 0;
                        }
                    }
                }
            } else {
                if (pObject->type == objectType) {
                    result |= LIBGEAR_JOINT_UPDATE_ADVANCED;
                }
                result |= LIBGEAR_JOINT_UPDATE_ADVANCED_ANY;
            }

            pSkeleton->doRotate = TRUE;
            pSkeleton->doTransform = TRUE;
        }

        // Translation channel
        if (pSkeleton->pTranslationObject != NULL) {
            pObject = (JointObject*)pSkeleton->pTranslationObject;
            opcode = pObject->opcode;

            switch (opcode & LIBGEAR_JOINT_OPCODE_MASK) {
            case LIBGEAR_JOINT_OBJECT_SET:
                pCursor = pObject->value.step.pCursor;
                if (!(opcode & LIBGEAR_JOINT_OBJECT_NO_X)) {
                    pSkeleton->translation.x = *(s16*)pCursor;
                    pCursor += 2;
                    pObject->value.step.pCursor += 2;
                }
                if (!(opcode & LIBGEAR_JOINT_OBJECT_NO_Y)) {
                    pSkeleton->translation.y = *(s16*)pCursor;
                    pCursor += 2;
                    pObject->value.step.pCursor += 2;
                }
                if (!(opcode & LIBGEAR_JOINT_OBJECT_NO_Z)) {
                    pSkeleton->translation.z = *(s16*)pCursor;
                    pCursor += 2;
                    pObject->value.step.pCursor += 2;
                }
                break;

            case LIBGEAR_JOINT_OBJECT_RELATIVE:
                if (!(opcode & LIBGEAR_JOINT_OBJECT_NO_X)) {
                    delta = *(s8*)pObject->value.step.pCursor++;
                    if (delta != LIBGEAR_SCRIPT_LITERAL) {
                        pSkeleton->translation.x += delta;
                    } else {
                        pCursor = pObject->value.step.pCursor;
                        pObject->value.step.pCursor++;
                        low = pCursor[0];
                        pObject->value.step.pCursor++;
                        delta = *(s8*)(pCursor + 1);
                        pSkeleton->translation.x = low | (delta << 8);
                    }
                }
                if (!(opcode & LIBGEAR_JOINT_OBJECT_NO_Y)) {
                    delta = *(s8*)pObject->value.step.pCursor++;
                    if (delta != LIBGEAR_SCRIPT_LITERAL) {
                        pSkeleton->translation.y += delta;
                    } else {
                        pCursor = pObject->value.step.pCursor;
                        pObject->value.step.pCursor++;
                        low = pCursor[0];
                        pObject->value.step.pCursor++;
                        delta = *(s8*)(pCursor + 1);
                        pSkeleton->translation.y = low | (delta << 8);
                    }
                }
                if (!(opcode & LIBGEAR_JOINT_OBJECT_NO_Z)) {
                    delta = *(s8*)pObject->value.step.pCursor++;
                    if (delta != LIBGEAR_SCRIPT_LITERAL) {
                        pSkeleton->translation.z += delta;
                    } else {
                        pCursor = pObject->value.step.pCursor;
                        pObject->value.step.pCursor++;
                        low = pCursor[0];
                        pObject->value.step.pCursor++;
                        delta = *(s8*)(pCursor + 1);
                        pSkeleton->translation.z = low | (delta << 8);
                    }
                }
                break;

            case LIBGEAR_JOINT_OBJECT_ADD:
                pCursor = pObject->value.step.pCursor;
                if (!(opcode & LIBGEAR_JOINT_OBJECT_NO_X)) {
                    vec.vx = *(u16*)pCursor;
                    pCursor += 2;
                    pObject->value.step.pCursor += 2;
                } else {
                    vec.vx = 0;
                }
                if (!(opcode & LIBGEAR_JOINT_OBJECT_NO_Y)) {
                    vec.vy = *(u16*)pCursor;
                    pCursor += 2;
                    pObject->value.step.pCursor += 2;
                } else {
                    vec.vy = 0;
                }
                if (!(opcode & LIBGEAR_JOINT_OBJECT_NO_Z)) {
                    vec.vz = *(u16*)pCursor;
                    pCursor += 2;
                    pObject->value.step.pCursor += 2;
                } else {
                    vec.vz = 0;
                }
                vec.vx = (vec.vx * pSkeleton->scale.vx) >> 12;
                vec.vy = (vec.vy * pSkeleton->scale.vy) >> 12;
                vec.vz = (vec.vz * pSkeleton->scale.vz) >> 12;
                ApplyMatrix(&pSkeleton->globalTransform, &vec, &out);
                pSkeleton->translation.x += (scale * out.vx) >> 12;
                pSkeleton->translation.y += (scale * out.vy) >> 12;
                pSkeleton->translation.z += (scale * out.vz) >> 12;
                break;

            case LIBGEAR_JOINT_OPCODE_INTERPOLATE:
                frame = pObject->curFrame + 1;
                pSkeleton->translation.x = pObject->value.lerp.startX +
                    (pObject->value.lerp.targetX * frame) / pObject->endFrame;
                pSkeleton->translation.y = pObject->value.lerp.startY +
                    (pObject->value.lerp.targetY * frame) / pObject->endFrame;
                pSkeleton->translation.z = pObject->value.lerp.startZ +
                    (pObject->value.lerp.targetZ * frame) / pObject->endFrame;
                break;

            case LIBGEAR_JOINT_OBJECT_STEP:
                dx = (pObject->value.lerp.targetX - pSkeleton->translation.x) / pObject->endFrame;
                dy = (pObject->value.lerp.targetY - pSkeleton->translation.y) / pObject->endFrame;
                dz = (pObject->value.lerp.targetZ - pSkeleton->translation.z) / pObject->endFrame;
                if ((dx == 0) && (dy == 0) && (dz == 0)) {
                    pObject->curFrame = pObject->endFrame;
                    pSkeleton->translation.x = pObject->value.lerp.targetX;
                    pSkeleton->translation.y = pObject->value.lerp.targetY;
                    pSkeleton->translation.z = pObject->value.lerp.targetZ;
                } else {
                    pSkeleton->translation.x += dx;
                    pSkeleton->translation.y += dy;
                    pSkeleton->translation.z += dz;
                    pObject->curFrame = 0;
                }
                break;

            case LIBGEAR_JOINT_OBJECT_ACCUMULATE:
                pObject->value.lerp.startX += pObject->value.lerp.targetX;
                pSkeleton->translation.x += pObject->value.lerp.startX;
                pObject->value.lerp.startY += pObject->value.lerp.targetY;
                pSkeleton->translation.y += pObject->value.lerp.startY;
                pObject->value.lerp.startZ += pObject->value.lerp.targetZ;
                pSkeleton->translation.z += pObject->value.lerp.startZ;
                break;
            }

            pObject->curFrame++;
            if (pObject->curFrame >= pObject->endFrame) {
                if (pObject->loops == 0) {
                    if (pObject->type == objectType) {
                        result |= LIBGEAR_JOINT_UPDATE_FINISHED;
                    }
                    result |= LIBGEAR_JOINT_UPDATE_FINISHED_ANY;
                    BattleFreeBlock(pPool, (BattleBlock*)pObject);
                    pSkeleton->pTranslationObject = NULL;
                } else {
                    if (pObject->type == objectType) {
                        result |= LIBGEAR_JOINT_UPDATE_LOOPED;
                    }
                    result |= LIBGEAR_JOINT_UPDATE_LOOPED_ANY;
                    if ((opcode & LIBGEAR_JOINT_OPCODE_MASK) < LIBGEAR_JOINT_OPCODE_INTERPOLATE) {
                        pObject->curFrame = 0;
                        pObject->value.step.pCursor = pObject->value.step.pScript;
                    } else {
                        pObject->curFrame = -1;
                        if ((opcode & LIBGEAR_JOINT_OPCODE_MASK) == LIBGEAR_JOINT_OBJECT_ACCUMULATE) {
                            pObject->value.lerp.targetX = 0;
                            pObject->value.lerp.targetY = 0;
                            pObject->value.lerp.targetZ = 0;
                        }
                    }
                }
            } else {
                if (pObject->type == objectType) {
                    result |= LIBGEAR_JOINT_UPDATE_ADVANCED;
                }
                result |= LIBGEAR_JOINT_UPDATE_ADVANCED_ANY;
            }

            pSkeleton->doTransform = TRUE;
        }

        // Scale channel; it has no script form, so its opcode starts at the interpolation
        if (pSkeleton->pScaleObject != NULL) {
            pObject = (JointObject*)pSkeleton->pScaleObject;
            command = pObject->opcode & LIBGEAR_JOINT_OPCODE_MASK;
            switch (command) {
            case LIBGEAR_JOINT_OPCODE_INTERPOLATE:
                frame = pObject->curFrame + 1;
                pSkeleton->scale.vx = pObject->value.lerp.startX +
                    (pObject->value.lerp.targetX * frame) / pObject->endFrame;
                pSkeleton->scale.vy = pObject->value.lerp.startY +
                    (pObject->value.lerp.targetY * frame) / pObject->endFrame;
                pSkeleton->scale.vz = pObject->value.lerp.startZ +
                    (pObject->value.lerp.targetZ * frame) / pObject->endFrame;
                break;

            case LIBGEAR_JOINT_OBJECT_STEP:
                dx = (pObject->value.lerp.targetX - pObject->value.lerp.startX) /
                    pObject->endFrame;
                dy = (pObject->value.lerp.targetY - pObject->value.lerp.startY) /
                    pObject->endFrame;
                dz = (pObject->value.lerp.targetZ - pObject->value.lerp.startZ) /
                    pObject->endFrame;
                if ((dx == 0) && (dy == 0) && (dz == 0)) {
                    pObject->curFrame = pObject->endFrame;
                    pSkeleton->scale.vx = pObject->value.lerp.targetX;
                    pSkeleton->scale.vy = pObject->value.lerp.targetY;
                    pSkeleton->scale.vz = pObject->value.lerp.targetZ;
                } else {
                    pObject->value.lerp.startX += dx;
                    pObject->value.lerp.startY += dy;
                    pObject->value.lerp.startZ += dz;
                    pSkeleton->scale.vx = pObject->value.lerp.startX;
                    pSkeleton->scale.vy = pObject->value.lerp.startY;
                    pSkeleton->scale.vz = pObject->value.lerp.startZ;
                    pObject->curFrame = 0;
                }
                break;

            case LIBGEAR_JOINT_OBJECT_ACCUMULATE:
                pObject->value.lerp.startX += pObject->value.lerp.targetX;
                pSkeleton->scale.vx += pObject->value.lerp.startX;
                pObject->value.lerp.startY += pObject->value.lerp.targetY;
                pSkeleton->scale.vy += pObject->value.lerp.startY;
                pObject->value.lerp.startZ += pObject->value.lerp.targetZ;
                pSkeleton->scale.vz += pObject->value.lerp.startZ;
                break;
            }

            pObject->curFrame++;
            if (pObject->curFrame >= pObject->endFrame) {
                if (pObject->loops == 0) {
                    if (pObject->type == objectType) {
                        result |= LIBGEAR_JOINT_UPDATE_FINISHED;
                    }
                    result |= LIBGEAR_JOINT_UPDATE_FINISHED_ANY;
                    BattleFreeBlock(pPool, (BattleBlock*)pObject);
                    pSkeleton->pScaleObject = NULL;
                } else {
                    if (pObject->type == objectType) {
                        result |= LIBGEAR_JOINT_UPDATE_LOOPED;
                    }
                    result |= LIBGEAR_JOINT_UPDATE_LOOPED_ANY;
                    pObject->curFrame = -1;
                    if (command == LIBGEAR_JOINT_OBJECT_ACCUMULATE) {
                        pObject->value.lerp.targetX = 0;
                        pObject->value.lerp.targetY = 0;
                        pObject->value.lerp.targetZ = 0;
                    }
                }
            } else {
                if (pObject->type == objectType) {
                    result |= LIBGEAR_JOINT_UPDATE_ADVANCED;
                }
                result |= LIBGEAR_JOINT_UPDATE_ADVANCED_ANY;
            }

            pSkeleton->doRotate = TRUE;
            pSkeleton->doTransform = TRUE;
        }
    }

    return result;
}
#endif
// Three load-bearing shapes: `i` carries the unk06 read (`i = (s16)pHeader->unk06;
// skipFirst = i == 0;`) so one pseudo spans both uses and the loop counter reuses its
// register; the (s16) cast is needed because unk06 is a u16 field; and the s32 return
// is what emits the epilogue's `andi v0,t3,0xFFFF`, which reorg pulls into the loop's
// back-edge delay slot (it is dead on the looping path, so nothing else reproduces it).
s32 BattleApplySpriteAnimFrame(BattleSprite* pSprites, s16* pFrame) {
    BattleSprite* pSprite;
    BattleBlock* pBlock;
    u16 numA;
    u16 numB;
    u16 countA;
    u16 countB;
    u16 animFlags;
    u16 numSprites;
    s32 skipFirst;
    s32 i;
    s32 x;
    s32 y;
    s32 z;
    s32 stride;
    BattleAnimData* pHeader;

    pHeader = (BattleAnimData*)pFrame;
    numA = 0;
    numB = 0;
    i = (s16)pHeader->unk06;
    skipFirst = i == 0;
    countA = pHeader->countA;
    countB = pHeader->countB;
    animFlags = pHeader->flags;
    pFrame += sizeof(BattleAnimData) / sizeof(*pFrame);
    if (skipFirst) {
        stride = countA + 1;
        pFrame += stride * 3;
    }
    numSprites = pSprites->count - 1;
    pSprite = pSprites;
    for (i = 0; i < numSprites; i++) {
        pSprite++;
        if (!(animFlags & BATTLE_KEYFRAME_NO_ROTATION) && numA < countA) {
            x = *pFrame++;
            y = *pFrame++;
            z = *pFrame++;
            numA++;
            if (pSprite->rot[0] != x || pSprite->rot[1] != y || pSprite->rot[2] != z) {
                pBlock = pSprite->p70;
                if (pBlock == NULL || pBlock->tag != BATTLE_BLOCK_TAG_NONE) {
                    pSprite->rot[0] = x;
                    pSprite->rot[1] = y;
                    pSprite->rot[2] = z;
                    pSprite->doTransform = 1;
                    pSprite->doRotate = 1;
                }
            }
        }
        if (!(animFlags & BATTLE_KEYFRAME_NO_TRANSLATION) && numB < countB) {
            x = *pFrame++;
            y = *pFrame++;
            z = *pFrame++;
            numB++;
            if (pSprite->pos[0] != x || pSprite->pos[1] != y || pSprite->pos[2] != z) {
                pBlock = pSprite->p74;
                if (pBlock == NULL || pBlock->tag != BATTLE_BLOCK_TAG_NONE) {
                    pSprite->pos[0] = x;
                    pSprite->pos[1] = y;
                    pSprite->pos[2] = z;
                    pSprite->doTransform = 1;
                }
            }
        }
    }
    return numSprites;
}




// The tag argument arrives as a 1-byte struct, not a u8: cc1 2.6.0 gives a byte scalar
// parameter a pseudo it hoists and spills (`lw`), while a 1-byte aggregate stays in memory
// and is read in place - retail's `lbu` at the store.
typedef struct {
    u8 tag;
} BattleTagArg;

// 99.16% - 1144 bytes / 286 insns = retail's EXACT size, so this body can link. PARKED: the 8
// remaining differing lines are TWO sites, both a reload of a spilled pseudo that retail NARROWED and we
// widen, and neither is reachable from source (permuter run 3 min / 1218 iterations from this body = NONE,
// base = best).
// (a) `lbu t0,0x8C(sp)` x2 vs our `lw` for `pBlock->flags = blockFlags` (6th parm): retail's byte store
//     carried `(subreg:QI (mem:SI 0x8C))` and reload narrowed it to a byte-0 read of the arg home. The
//     same param must ALSO be SImode MEM, because retail masks in place with `lw/andi 0x1/sw 0x8C(sp)`.
// (b) `lhu t0,0x10(sp)` x2 vs our `lw` for `pBlock->endFrame = frames` (4th parm, spilled at 0x10 by
//     `sw a3` + `sw 1`): retail narrowed a `(subreg:HI (reg:SI))` reload to the HIGH half of the slot;
//     we widen-load and store the low half.
// MEASURED THIS ROUND, do not redo:
//   (1) 6th parm as the 1-byte BattleTagArg aggregate (`blockFlags.tag &= 1`) gives retail's `lbu 0x8C`
//       but turns the entry mask into `lbu/andi/sb 0x8C` - still 99.16%, i.e. the two sites trade.
//   (2) try_flags on this function: 2.6.0/unit flags 99.16, 2.7.2 98.74, 2.7.2-cdk 92.62 - and the
//       unit's matched functions break under 2.7.2 (BattleUpdateSpriteTransforms 99.81), so no preset.
// R664 PORT (this is the battle twin of lib_gear func_801DF0B4): the 7th parameter (tag) is the 1-byte
// struct BattleTagArg, not u32 - a byte SCALAR parm gets a pseudo cc1 hoists and spills (lw), a 1-byte
// aggregate stays in memory and is read in place. 98.74 -> 99.16, 12 -> 8 lines, no other change.
// EARLIER PARK NOTES (kept: 95.94/98.74 history, 12-line residual, address-of the params measured at
// 94.59% with the frame re-laid to 0x70, u8 local copy-propagated away, 4-byte union param read lw):
//    Ported the STRUCTURE from the lib_gear sibling func_801DF0B4 (same 286-insn body): tag test on the
//    QUEUED block first, BattleAllocBlock as the NULL else, one shared 'if (pBlock != NULL) INIT else FREE'
//    after it, the tag-0xFF and rot/pos-equal edges both going to a label below the FREE block, plus
//    retail's init store order (inUse, flags, opcode, tag) - 95.94% / 288 insns -> 98.74% / 286.
//    '*(u8*)&blockFlags' does reach retail's widths (lbu 132(sp) / lbu 136(sp) / lhu 124(sp)) but taking
//    the address re-lays the frame to 0x70 with the args at 0x80/0x84/0x88, 1136 bytes / 284 / 94.59%.
//    6th parm written as a 4-byte UNION { u32 word; u8 byte; } keeps the word RMW and the frame but the
//    byte read is still lw. 4th parm as a 2-byte struct gives the lhu read but 'sra a3,0x10 / sh a3,16(sp)'
//    entries and 288 / 1152 / 97.93.
// levers.md: j-a-byte-store-of-a-spilled-parameter-reloads-wide (round-664 counter-case does not extend
// to a slot retail itself accesses wide) and e-a-slot-written-word-and-read-halfword.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc21", func_800A1CF4);
#else
s32 func_800A1CF4(BattleBlockPool* pPool, BattleSprite* pSprites, s16* pFrame, u32 frames,
                  u32 absolute, u32 blockFlags, BattleTagArg tagArg) {
    BattleBlock* pBlock;
    BattleBlock* pStaleBlock;
    BattleSprite* pSprite;
    u16 countA;
    u16 numA;
    u16 countB;
    u16 numB;
    u16 numSprites;
    u16 animFlags;
    s32 skipFirst;
    s32 x;
    s32 y;
    s32 z;
    s32 i;

    if (frames == 0) {
        frames = 1;
    }
    numA = 0;
    numB = 0;
    blockFlags &= 1;
    countA = ((BattleAnimData*)pFrame)->countA;
    i = (s16)((BattleAnimData*)pFrame)->unk06;
    skipFirst = i == 0;
    countB = ((BattleAnimData*)pFrame)->countB;
    absolute &= 1;
    animFlags = ((BattleAnimData*)pFrame)->flags;
    pFrame += 12;
    if (skipFirst) {
        pFrame += (countA + 1) * 3;
    }
    numSprites = pSprites->count - 1;
    pSprite = pSprites;
    for (i = 0; i < numSprites; i++) {
        pSprite++;
        if (!(animFlags & 1) && numA < countA) {
            x = *pFrame++;
            y = *pFrame++;
            z = *pFrame++;
            numA++;
            if (pSprite->rot[0] != x || pSprite->rot[1] != y || pSprite->rot[2] != z) {
                if (pSprite->p70 != NULL) {
                    pBlock = pSprite->p70;
                    if (pBlock->tag == 0xFF) {
                        goto rotDone;
                    }
                } else {
                    pBlock = BattleAllocBlock(pPool);
                }
                if (pBlock != NULL) {
                    pBlock->inUse = 1;
                    pBlock->flags = blockFlags;
                    pBlock->opcode = absolute + 3;
                    pBlock->tag = tagArg.tag;
                    pBlock->startX = pSprite->rot[0];
                    pBlock->startY = pSprite->rot[1];
                    pBlock->startZ = pSprite->rot[2];
                    x = (x - pSprite->rot[0]) & 0xFFF;
                    if (x >= 0x800) {
                        x -= 0x1000;
                    }
                    pBlock->targetX = x;
                    y = (y - pSprite->rot[1]) & 0xFFF;
                    if (y >= 0x800) {
                        y -= 0x1000;
                    }
                    pBlock->targetY = y;
                    z = (z - pSprite->rot[2]) & 0xFFF;
                    if (z >= 0x800) {
                        z -= 0x1000;
                    }
                    pBlock->targetZ = z;
                    if (absolute) {
                        pBlock->targetX += pSprite->rot[0];
                        pBlock->targetY += pSprite->rot[1];
                        pBlock->targetZ += pSprite->rot[2];
                    }
                    pBlock->curFrame = 0;
                    pBlock->endFrame = frames;
                    pSprite->p70 = pBlock;
                    goto rotDone;
                }
            }
        }
        pStaleBlock = pSprite->p70;
        if (pStaleBlock != NULL && pStaleBlock->tag != 0xFF) {
            BattleFreeBlock(pPool, pStaleBlock);
            pSprite->p70 = NULL;
        }
    rotDone:
        if (!(animFlags & 2) && numB < countB) {
            x = *pFrame++;
            y = *pFrame++;
            z = *pFrame++;
            numB++;
            if (pSprite->pos[0] != x || pSprite->pos[1] != y || pSprite->pos[2] != z) {
                if (pSprite->p74 != NULL) {
                    pBlock = pSprite->p74;
                    if (pBlock->tag == 0xFF) {
                        goto posDone;
                    }
                } else {
                    pBlock = BattleAllocBlock(pPool);
                }
                if (pBlock != NULL) {
                    pBlock->inUse = 1;
                    pBlock->flags = blockFlags;
                    pBlock->opcode = absolute + 3;
                    pBlock->tag = tagArg.tag;
                    pBlock->startX = pSprite->pos[0];
                    pBlock->startY = pSprite->pos[1];
                    pBlock->startZ = pSprite->pos[2];
                    if (absolute) {
                        pBlock->targetX = x;
                        pBlock->targetY = y;
                        pBlock->targetZ = z;
                    } else {
                        pBlock->targetX = x - pSprite->pos[0];
                        pBlock->targetY = y - pSprite->pos[1];
                        pBlock->targetZ = z - pSprite->pos[2];
                    }
                    pBlock->curFrame = 0;
                    pBlock->endFrame = frames;
                    pSprite->p74 = pBlock;
                    goto posDone;
                }
            }
        }
        pStaleBlock = pSprite->p74;
        if (pStaleBlock != NULL && pStaleBlock->tag != 0xFF) {
            BattleFreeBlock(pPool, pStaleBlock);
            pSprite->p74 = NULL;
        }
    posDone:;
    }
    return numSprites;
}
#endif






void BattleFreeSpriteBlocksByFlags(BattleBlockPool* pPool, BattleSprite* pSprites, s32 index, u32 flags) {
    BattleSprite* pSprite;

    pSprite = pSprites;
    if (index < pSprite->count) {
        pSprite += index;
        if (pSprite->p70 != NULL && (flags & 1)) {
            BattleFreeBlock(pPool, pSprite->p70);
            pSprite->p70 = NULL;
        }
        if (pSprite->p74 != NULL && (flags & 2)) {
            BattleFreeBlock(pPool, pSprite->p74);
            pSprite->p74 = NULL;
        }
        if (pSprite->p78 != NULL && (flags & 4)) {
            BattleFreeBlock(pPool, pSprite->p78);
            pSprite->p78 = NULL;
        }
    }
}
BattleBlockPool* BattleCreateBlockPool(BattleBlockPool* pPool, s32 count) {
    if (count <= 0) {
        return NULL;
    }
    pPool->capacity = count;
    HeapChangeCurrentUser(HEAP_USER_MASA, NULL);
    pPool->pBlocks = HeapAlloc(count * sizeof(BattleBlock), 0);
    if (pPool->pBlocks != NULL) {
        BattleResetBlockPool(pPool);
        return pPool;
    }
    return NULL;
}
void BattleFreeBlockPool(BattleBlockPool* pPool) {
    BattleBlock* pBlocks = pPool->pBlocks;

    pPool->usedCount = 0;
    if (pBlocks != NULL) {
        HeapFree(pBlocks);
    }
    pPool->pBlocks = NULL;
}
void BattleResetBlockPool(BattleBlockPool* pPool) {
    BattleBlock* pBlock;
    s32 i;

    if (pPool->pBlocks != NULL) {
        pBlock = pPool->pBlocks;
        pPool->usedCount = 0;
        for (i = 0; i < pPool->capacity; i++) {
            pBlock->inUse = 0;
            pBlock++;
        }
    }
}
BattleBlock* BattleAllocBlock(BattleBlockPool* pPool) {
    BattleBlock* pBlock;

    if (pPool->usedCount < pPool->capacity) {
        pBlock = &pPool->pBlocks[pPool->usedCount];
        if (pBlock->inUse == 0) {
            pPool->usedCount++;
            while (pPool->usedCount < pPool->capacity &&
                   pPool->pBlocks[pPool->usedCount].inUse != 0) {
                pPool->usedCount++;
            }
            return pBlock;
        }
    }
    return NULL;
}
s32 BattleFreeBlock(BattleBlockPool* pPool, BattleBlock* pBlock) {
    s32 index;

    if (pBlock == NULL) {
        return -1;
    }
    index = (u32)((u8*)pBlock - (u8*)pPool->pBlocks) / sizeof(BattleBlock);
    if (index < pPool->usedCount) {
        pPool->usedCount = index;
    }
    pBlock->inUse = 0;
    return index;
}
/* Round 583: 95.83%, 712 bytes vs retail's 720 / 178 insns vs 180 (the body in
// git at f7591945c's parent measured 94.33% at retail's EXACT 720/180 - it is the
// same body without the tableOffset temp; keep it in mind as the linkable shape).
//    Five changes this round, each measured (85.01 -> 90.47 -> 92.35 -> 94.33 -> 95.83),
//    ported from lib_gear's closed twin func_801DF7F4:
//    1. `flags &= 1;` ON THE PARAMETER, not a flagA local: retail masks it in place
//       (`andi s6,s6,0x1`, s6 = a3) and the whole callee-saved hand-out follows.
//    2. the inverted NULL test with TWO pseudos (`pLoaded` tested, `pBlock` filled):
//       retail's `lw v0,-4(s0)` / `beqz` / `addu v1,v0,zero` join copy.
//    3. the 3rd parameter IS the frame cursor (`u16* pFrame`, header read through
//       ((BattleAnimData*)pFrame)), so retail's `addiu s1,s1,0x18` is in place and
//       the prologue/header block (`lhu 6(s1)`, `lhu 0xC(s1)`, `lhu 0xA(s0)`, ...)
//       now matches retail instruction for instruction. There are no C callers.
//    4. `pBlock->opcode = pBytes[n];` BEFORE `pBlock->tag = tagArg.tag;` - that one swap
//       put our fill block at retail's size (182 -> 180 insns, 728 -> 720 bytes).
//    5. `tableOffset = pFrame[0];` into a temp before the curFrame/endFrame stores
//       (found by the permuter, 1430 -> 1104; semantics unchanged) - retail's
//       `lhu v0,0(s1)` sits between the tag/opcode stores and the two `sh`.
//    Residual, ONE class, both halves: retail reads the 5th (stack) argument with
//    `lbu t0,0x58(sp)` and needs a delay-slot `nop`; `u32 tag` gives `lw` (no nop,
//    gcc fills the slot with the opcode lbu) and that is exactly the 2 instructions
//    / 8 bytes we are short. `u8 tag` makes gcc copy the argument to a fresh stack
//    slot: 724/181 at 91.73%, and a `u8 tagByte = tag;` local 728/182 at 93.12%, so
//    both are measured dead ends. Everything else - prologue, saved set ($s0-$s8,
//    $fp ordering), loop tail, both free tails, the frame size 0x48 and the only
//    spilled local (`limit` at 0x10(sp)) - is retail's.
//    The free tails still read the queued block into $a1 where retail's fill uses
//    $v1 (retail's two arms got different registers; ours coalesced both onto $a1).
//    Two findings from the older body, still true:
//    1. BUG in every version before round 552:
//    1. BUG in every earlier version of this body: the loop tail was
//       `pFrame += 3` on a u16*, i.e. +6 bytes after the +2 of the p70 half, so
//       8 bytes a pass where retail advances 6 (`addiu s1,s1,2` then `+0x4`).
//       `pFrame += 2` is the fix. The wrong stride cost no bytes (one addiu
//       either way), so neither objdiff nor the size ever showed it.
//    2. the null test belongs on the OTHER side: `if (pBlock != NULL) { if
//       (pBlock->tag == 0xFF) goto next; } else { pBlock = BattleAllocBlock(...) }`
//       instead of `if (pBlock == NULL) {alloc} else if (tag) goto`. Found by the
//       permuter (base 3636 -> best 3034) and worth 75.12 -> 80.12 alone; the
//       same inversion in the p74 half (which the permuter never reached) took it
//       to 85.01 and dropped the duplicated NULL test.
//    Residuals, both localised to the block-init sequence:
//    a. +2 instructions, exactly one extra nop in each fill block. Ours is
//       `sb inUse / sb flags / lw t0,0x58(sp) / nop / sb tag / lbu opcode / ... /
//       lhu pFrame[0] / nop / addu`, retail's is `sb / sb / lbu opcode /
//       lbu t0,0x58(sp) / nop / sb tag / sb opcode / lhu pFrame[0] / sh / sh /
//       addu`: retail's two consecutive lbu share one delay nop and its lhu is
//       filled by the two sh. Same store order, different scheduling. `u8 tag`
//       gives retail's `lbu` reload but gcc then copies the argument to a stack
//       slot and the body grows to 732/183 (85.31).
//    b. the {s6,s7,fp} rotation: retail flagA=s6, 0xFF=s7, endFrame=fp; ours
//       flagA=s8, 0xFF=s6, endFrame=s7, and pSprites keeps a second register
//       ($s5) alive across the preheader where retail walks s0 itself.
//    lib_gear's identical func_801DF7F4 is parked too. */
// Round 583: 95.83%, 712 bytes vs retail's 720 / 178 insns vs 180 (prior body: 94.33% at retail's exact 720/180).
// Round 617: 97.81%, 712 bytes vs retail's 720 / 178 insns vs 180 (was 95.83 with a `u32 tag`).
//    The lever is the TYPE of the 5th parameter. `u32 tag` compiles to
//    `lw t0,0x58(sp)` where retail has `lbu t0,0x58(sp)`, and a plain `u8 tag`
//    makes cc1 2.6.0 give the byte parm a pseudo that it hoists into the entry
//    block and spills (frame 0x50, 716/179, 95.67) - so the byte has to arrive as
//    a 1-byte STRUCT (BattleTagArg above): a BLK-mode memory parm gets no pseudo,
//    and `lbu t0,0x58(sp)` then matches retail at retail's own frame 0x48.
//    Still not a match: both halves are 1 instruction / 4 bytes short. Retail
//    schedules `lbu v0,0(s5)` (opcode) BEFORE `lbu t0,0x58(sp)` (tag) and leaves
//    the tag load's delay slot empty (maspsx nop); we emit the two loads the
//    other way round and fill that slot with the opcode lbu. Writing the tag
//    store first in C is 728/182, 95.71. Two more residuals, measured:
//    the fill arm reads `move a1,v0` / `sb ...,(a1)` where retail uses `$v1` for
//    the fill and `$a1` only for the free tail, and `addu v0,v0,s3` where retail
//    has `addu v0,s3,v0` - `&pTable[tableOffset]` and `tableOffset +
//    (u32)pTable` are both byte-identical to `pTable + tableOffset` here.
//    Everything else (frame, saved set, preheader, both free tails, loop tail) is
//    retail's instruction for instruction.
// Round 635: re-measured 97.81%, 712 bytes / 178 insns vs retail's 720/180 - the note below is exact, nothing stale. The residual is a SHARED BLOCKER with lib_gear/main/main's byte-identical twin func_801DF7F4 (parked 96.84% there): retail's two fills are IDENTICAL 5-insn groups (lbu opcode; lbu tag; nop; sb tag; sb opcode) while gcc 2.6.0 emits 4 (opcode load hoisted, the tag load filling its delay slot) for every statement order - the twin lane measured both orders, the temp-local spelling and all twelve declaration permutations, all byte-identical. New this round: gcc-2.7.2-cdk 95.02 on this body, so the unit's 2.6.0 preset is not the gap.\n
// Round 645: 97.81%, 712 bytes / 178 insns vs retail's 720/180 - re-measured, and the
//    round-644 lever 3 (the twin's complete KeyframeBlock type in place of this unit's
//    truncated BattleAnimData) is byte-NEUTRAL on this body: 97.81 either way, so it is
//    now spelled through KeyframeBlock and can stay.
//    NEW this round: the exact-size half of the blocker is measured, and it is ONE
//    scheduling decision apart. Dropping the tableOffset temp and reading pFrame[0]
//    inline in the pointer add (pValue = (mem_addr)(pTable + pFrame[0]);) puts the two
//    fill loads in retail's order (lbu opcode at 0(s5) BEFORE lbu tag at 0x58(sp)), and
//    the body then measures retail's EXACT 720 bytes / 180 insns - but sched2 fills the
//    tag load's delay slot with the two curFrame/endFrame sh stores and pushes the
//    lhu pFrame[0] past them behind a nop, so the block is retail's multiset in the
//    wrong order: 95.83%, 56 differing lines. Retail's block is
//    sb/sb/lbu opcode/lbu tag/nop/sb tag/sb opcode/lhu/sh/sh/addu/sw/sw, this body's is
//    sb/sb/lbu/lbu/sh/sh/sb/sb/lhu/nop/addu/sw/sw (the inline form; the temp form is one
//    insn short because its tag load's slot is filled by the opcode load).
//    So the two halves are now pinned: the tableOffset temp buys retail's sh/lhu ORDER
//    and costs the load order (with it gcc swaps BOTH pairs: lbu tag/lbu opcode then
//    sb tag/sb opcode), while the inline form buys the load order and costs the sh
//    order. Everything else in the function (prologue, saved set, frame 0x48,
//    preheader, both free tails, loop tail, the lbu 0x58(sp) stack-argument read) is
//    retail's on both bodies.
//    Measured dead this round: the free arms reading through pLoaded instead of pBlock
//    (97.09, 100 differing lines - it splits the fill's pseudo off $a1 and makes the
//    rest worse), and the tag store written before the opcode store (95.71, 728/182:
//    with the temp both loads then keep a nop each, +2 insns). Still open on both
//    halves: the fill arm holds retail's $v1 in $a1 (retail's free tail uses $a1, so
//    its fill and free arms are two different pseudos) and retail's addu v0,s3,v0
//    against this body's addu v0,v0,s3 (the inline form above gets retail's operand
//    order for free, so that row follows the load order).
// Round 645: 97.92%, 712 bytes / 178 insns against retail 720/180 - the best body so far.
//    What bought it (measured, off the 97.81 park): dropping the tableOffset temp and
//    reading pFrame[0] inline in the pointer add, placed BETWEEN the tag store and the
//    curFrame/endFrame stores. That one statement move fixes the lhu/sh order AND the
//    addu operand order for free (retail s "addu v0,s3,v0"; every earlier body had
//    "addu v0,v0,s3"), so the whole fill block is now retail instruction for instruction
//    except the two loads.
//    THE ONLY RESIDUAL LEFT, and it is one instruction per half: retail loads the opcode
//    (lbu v0,0(s5)) BEFORE the tag (lbu t0,0x58(sp)) and therefore has to leave the tag
//    load s delay slot empty (nop); this body emits them the other way round and fills
//    that slot with the opcode load, so both halves are 1 insn / 4 bytes short (712 vs
//    720). Nothing else differs: prologue, saved set, frame 0x48, preheader, the
//    lbu 0x58(sp) stack-argument read from the BattleTagArg struct (round 617 lever), both
//    free tails, loop tail and the addu operand order are all retail.
//    Measured dead this round, do not redo: KeyframeBlock type (byte-neutral here, kept
//    because it is the twin s header and reads correctly); tableOffset temp (buys the
//    load order s opposite - swap BOTH pairs - and loses the sh/lhu and addu rows);
//    tableOffset inline at its old position after the sh s (720/180, retail s exact size,
//    but sched2 fills the tag load s slot with the two sh stores and pushes the lhu past
//    them behind a nop: 95.83); free arms reading pLoaded instead of pBlock (97.09);
//    tag store before opcode store (95.71, 728/182, both loads then keep a nop).
//    The register row that remains: our fill arm holds retail s $v1 in $a1 (retail s free
//    tail uses $a1, i.e. its fill and free arms are two pseudos; ours coalesce).
// Round 659: 98.64%, 712 bytes / 178 insns against retail's 720 / 180 - a NEW best off the
//    round-645 park (97.92). What closed the whole 90-line register row: the FREE arms get
//    their own variable (pFreed) instead of reusing pBlock. With one shared pBlock, gcc
//    coalesced the fill arm and the free arm into a single pseudo and every use ran in $a1;
//    with two variables the fill block is $v1 and the free tail $a1 - retail's exact split.
//    Store order, addu operand order, frame 0x48, saved set, preheader, both free tails and
//    the loop tail are all retail's from there.
//    THE ONLY RESIDUAL, 1 insn / 4 bytes per half: retail's fill is sb inUse / sb flags /
//    lbu opcode 0(s5) / lbu tag 0x58(sp) / nop / sb tag / sb opcode; this body gets sb/sb /
//    lbu tag / lbu opcode / sb tag / sb opcode. Both loads are independent and sched2 hoists
//    the tag load above the opcode load because that hides BOTH load delays (0 nops), while
//    retail's order leaves the tag load's slot empty (1 nop). Retail's schedule is the worse
//    one; no C spelling asks for it.
//    PROOF of that mechanism, in this same TU: the matched sibling BattleSetupSpriteKeyframe-
//    Objects emits retail's exact 5-insn fill (lbu opcode / lbu tag / nop / sb tag / sb
//    opcode) - because ITS pBytes is reloaded from a stack slot right before the load, so
//    hoisting the tag load over it would cost a nop and sched2 leaves the order alone. This
//    function keeps pBytes in $s5 (retail does too: addiu s5,s1,4 in the beq delay), so the
//    swap is free and sched2 takes it.
//    Measured dead this round, do not redo: opcode/tag temps ahead of the stores (copy-
//    propagated away, byte-identical 712); the opcode temp live ACROSS the two sb stores
//    (720 / 180 = retail's exact size, but the load lands one insn EARLY, before sb inUse,
//    and in $a0 not $v0 - 97.72; closest body yet, the shape to build on if that load can be
//    sunk by one); store order tag-then-opcode with the split pseudo (728 / 182, 96.54 -
//    both loads keep a nop, same as the round-583 note with the shared pseudo, so that axis
//    is closed either way). Still open on every body: the fill and free arms are now two
//    pseudos but retail's fill also differs in nothing else.
// Round 668: this body is 97.78 percent, 720 bytes / 180 insns = retail s EXACT size and count, with FOUR differing lines. Parked instead of the older 98.64 body (712 bytes / 178 insns, 8 bytes SHORT, unlinkable): this one is one statement position from retail.
// Body: an `opcode` temp read AFTER sb inUse and BEFORE sb flags, stores tag-then-opcode.
// What it buys: the opcode load is pinned below sb v0,0(v1) by a WAR on $v0 (retail s own register) and cannot be SINKED across a store while the store cannot be hoisted above it, so the emitted order is the RTL order; both loads now sit in retail s slots.
// ONLY RESIDUAL, both fills: the opcode load is one slot early - retail has sb inUse / sb flags / lbu v0 / lbu t0 / nop / sb t0 / sb v0, this body sb inUse / lbu v0 / sb flags / lbu t0 / nop / sb t0 / sb v0.
// Measured DEAD this round, do not redo: the load statement placed after the flags store (retail s own slot) is copy-propagated into the opcode store and collapses to the 712 four-insn fill - three spellings (u8 temp, u32 temp, tag store between the load and its use); the load statement before sb inUse gives 720/180 but in $a0 a slot early the other way (97.72); an empty do-while around the flags store (712, and it moves pPool into $s5); the tag-as-temp pair (folds to 712); temp plus inline tag store (728/182).
// Round 688 re-measure (redo lane), all against retail 720 bytes / 180 insns: this body 97.78% / 720 / 4 differing lines, nothing stale.
// Also dead this round, one run each, do not redo: the temp AFTER the flags store with the tag store between it and its use (712 / 178, 98.64 - sched2 emits lbu tag / lbu opcode / sb tag / sb opcode, i.e. it swaps the two independent loads and the tag delay slot is filled by the opcode load); the DIRECT spelling with no temp at all (`pBlock->opcode = pBytes[N]; pBlock->tag = tagArg.tag;`, the round-597 lever that gives the lib_gear twin retail's fill) which is byte-identical to that 712 body here - same swap; and an empty do { } while (0); placed BETWEEN the opcode load and the tag store to pin the load order, byte-identical 712 (this unit's do-while barrier does nothing in this fill block: the swap it would have to block is between two independent LOADS, and sched2 only needs a register conflict to leave them alone, which two simultaneously-live temps cannot have).
// The mechanism, stated once: in the 720 body the opcode load is pinned BETWEEN sb inUse (WAR on its own $v0) and sb flags (a store sched2 cannot sink a load across), so it keeps RTL order one slot early; drop sb flags below it (the 712 bodies) and the two loads become adjacent and swappable, and sched2 always swaps them because that hides both load delays and costs retail its nop. Retail's own order needs the tag load to depend on the opcode load, which no C spelling of two independent reads can express.
// Round 741 re-measure + preset screen, do not redo: live body 97.78% / 720 / 180, retail's EXACT size and insn count, 4 differing lines (the opcode lbu one slot early in both fills). gcc-2.7.2-cdk on this exact body 94.97, so the load slot is not a compiler-version question (round 635's 95.02 was the 712 body). Retailed order needs the opcode lbu AFTER sb flags; with the temp before the flags store the emitted stream IS the source stream and sched2 moves nothing, with it after the flags store the two loads go adjacent and sched2 swaps them (712/178, 8 bytes short, unlinkable) - and gcc 2.6.0 sched2 never hoists a load across a store, which is why the 720 body cannot have both. Twin lib_gear/main/main func_801DF7F4 is the same function and is proved dead the same way (its round-693 -fno-schedule-insns2 probe: retail's fill IS the pre-sched2 order, and -fno-schedule-insns2 drops 49 of this unit's 69 functions).
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc21", func_800A2434);
#else
s32 func_800A2434(BattleBlockPool* pPool, BattleSprite* pSprites, u16* pFrame, u32 flags, BattleTagArg tagArg) {
    BattleBlock* pBlock;
    BattleBlock* pLoaded;
    BattleBlock* pFreed;
    u16 countA;
    u16 limit;
    u16 countB;
    u16 animFlags;
    u16 endFrame;
    u8* pTable;
    u8* pBytes;
    u8 opcode;
    mem_addr pValue;
    s32 i;

    if (((KeyframeBlock*)pFrame)->type != 0) {
        BattleFreeAllSpriteBlocks(pPool, pSprites);
        BattleApplySpriteAnimFrame(pSprites, pFrame);
        return 1;
    }
    flags &= 1;
    countA = ((KeyframeBlock*)pFrame)->numRotFrames;
    limit = pSprites->count;
    countB = ((KeyframeBlock*)pFrame)->numTransFrames;
    if (countA + 1 < limit) {
        limit = countA + 1;
    }
    endFrame = ((KeyframeBlock*)pFrame)->endFrame;
    if (flags == 0) {
        endFrame--;
    }
    animFlags = ((KeyframeBlock*)pFrame)->flags;
    pFrame += sizeof(KeyframeBlock) / sizeof(*pFrame);
    pTable = (u8*)pFrame + (countA + 1) * 6;
    if (!(animFlags & 1)) {
        pTable += countA * 6;
    }
    if (!(animFlags & 2)) {
        pTable += countB * 6;
    }
    for (i = 0; i < limit; i++) {
        pBytes = (u8*)pFrame + 4;
        if (pFrame[0] != 0xFFFF) {
            pLoaded = pSprites->p70;
            if (pLoaded != NULL) {
                pBlock = pLoaded;
                if (pBlock->tag == 0xFF) {
                    goto next1;
                }
            } else {
                pBlock = BattleAllocBlock(pPool);
            }
            if (pBlock != NULL) {
                pBlock->inUse = 1;
                opcode = pBytes[0];
                pBlock->flags = flags;
                pBlock->tag = tagArg.tag;
                pBlock->opcode = opcode;
                pValue = (mem_addr)(pTable + pFrame[0]);
                pBlock->curFrame = 0;
                pBlock->endFrame = endFrame;
                *(u32*)&pBlock->startX = pValue;
                *(u32*)&pBlock->startZ = pValue;
                pSprites->p70 = pBlock;
            }
        } else {
            pFreed = pSprites->p70;
            if (pFreed != NULL && i != 0 && pFreed->tag != 0xFF) {
                BattleFreeBlock(pPool, pFreed);
                pSprites->p70 = NULL;
            }
        }
    next1:
        pFrame++;
        if (pFrame[0] != 0xFFFF) {
            pLoaded = pSprites->p74;
            if (pLoaded != NULL) {
                pBlock = pLoaded;
                if (pBlock->tag == 0xFF) {
                    goto next2;
                }
            } else {
                pBlock = BattleAllocBlock(pPool);
            }
            if (pBlock != NULL) {
                pBlock->inUse = 1;
                opcode = pBytes[1];
                pBlock->flags = flags;
                pBlock->tag = tagArg.tag;
                pBlock->opcode = opcode;
                pValue = (mem_addr)(pTable + pFrame[0]);
                pBlock->curFrame = 0;
                pBlock->endFrame = endFrame;
                *(u32*)&pBlock->startX = pValue;
                *(u32*)&pBlock->startZ = pValue;
                pSprites->p74 = pBlock;
            }
        } else {
            pFreed = pSprites->p74;
            if (pFreed != NULL && i != 0 && pFreed->tag != 0xFF) {
                BattleFreeBlock(pPool, pFreed);
                pSprites->p74 = NULL;
            }
        }
    next2:
        pFrame += 2;
        pSprites++;
    }
    return 0;
}
#endif






















s32 BattleSetupSpriteKeyframeObjects(BattleBlockPool* pPool, BattleSprite* pSprites, u16* pFrame, u32 flags,
                  BattleTagArg tagArg) {
    u8* pBytes;
    u16 numRotFrames;
    u16 numTransFrames;
    u16 count;
    u16 endFrame;
    KeyframeBlock* pKeyframes;
    u16 rotFrame;
    u16 transFrame;
    u16 blockFlags;
    u16* pValues;
    u8* pVertexBase;
    u8* pVertex;
    BattleBlock* pObject;
    BattleBlock* pLoaded;
    s32 i;

    pKeyframes = (KeyframeBlock*)pFrame;
    if (pKeyframes->type != 0) {
        BattleFreeAllSpriteBlocks(pPool, pSprites);
        BattleApplySpriteAnimFrame(pSprites, (s16*)pFrame);
        return 1;
    }

    flags &= 0x1;
    numRotFrames = pKeyframes->numRotFrames;
    rotFrame = 0;
    count = pSprites->count;
    numTransFrames = pKeyframes->numTransFrames;
    transFrame = 0;
    if (numRotFrames + 1 < count) {
        count = numRotFrames + 1;
    }
    endFrame = pKeyframes->endFrame;
    if (flags == 0) {
        endFrame--;
    }
    blockFlags = pKeyframes->flags;

    pFrame += sizeof(KeyframeBlock) / sizeof(*pFrame);
    pValues = pFrame + (numRotFrames + 1) * 3;
    pVertexBase = (u8*)pValues;
    if (!(blockFlags & BATTLE_KEYFRAME_NO_ROTATION)) {
        pVertexBase += numRotFrames * 6;
    }
    if (!(blockFlags & BATTLE_KEYFRAME_NO_TRANSLATION)) {
        pVertexBase += numTransFrames * 6;
    }

    for (i = 0; i < count; i++) {
        pBytes = (u8*)pFrame + 4;
        if (pFrame[0] != BATTLE_KEYFRAME_INDEX_NONE) {
            pLoaded = pSprites->p70;
            if (pLoaded != NULL) {
                pObject = pLoaded;
                if (pObject->tag == BATTLE_BLOCK_TAG_NONE) {
                    goto skipRotation;
                }
            } else {
                pObject = BattleAllocBlock(pPool);
            }
            if (!(blockFlags & BATTLE_KEYFRAME_NO_ROTATION) && i != 0 && rotFrame < numRotFrames) {
                pSprites->rot[0] = *pValues++;
                pSprites->rot[1] = *pValues++;
                pSprites->rot[2] = *pValues++;
                rotFrame++;
                pSprites->doTransform = 1;
                pSprites->doRotate = 1;
            }
            if (pObject != NULL) {
                pObject->inUse = 1;
                pObject->flags = flags;
                pObject->opcode = pBytes[0];
                pObject->tag = tagArg.tag;
                pVertex = pVertexBase + pFrame[0];
                pObject->curFrame = 0;
                pObject->endFrame = endFrame;
                *(u32*)&pObject->startX = (u32)pVertex;
                *(u32*)&pObject->startZ = (u32)pVertex;
                pSprites->p70 = pObject;
            }
        } else {
        skipRotation:
            if (!(blockFlags & BATTLE_KEYFRAME_NO_ROTATION) && i != 0 && rotFrame < numRotFrames) {
                pValues += 3;
                rotFrame++;
            }
        }

        pFrame++;
        if (pFrame[0] != BATTLE_KEYFRAME_INDEX_NONE) {
            pLoaded = pSprites->p74;
            if (pLoaded != NULL) {
                pObject = pLoaded;
                if (pObject->tag == BATTLE_BLOCK_TAG_NONE) {
                    goto skipTranslation;
                }
            } else {
                pObject = BattleAllocBlock(pPool);
            }
            if (!(blockFlags & BATTLE_KEYFRAME_NO_TRANSLATION) && i != 0 && transFrame < numTransFrames) {
                pSprites->pos[0] = *(s16*)pValues++;
                pSprites->pos[1] = *(s16*)pValues++;
                pSprites->pos[2] = *(s16*)pValues++;
                transFrame++;
                pSprites->doTransform = 1;
            }
            if (pObject != NULL) {
                pObject->inUse = 1;
                pObject->flags = flags;
                pObject->opcode = pBytes[1];
                pObject->tag = tagArg.tag;
                pVertex = pVertexBase + pFrame[0];
                pObject->curFrame = 0;
                pObject->endFrame = endFrame;
                *(u32*)&pObject->startX = (u32)pVertex;
                *(u32*)&pObject->startZ = (u32)pVertex;
                pSprites->p74 = pObject;
            }
        } else {
        skipTranslation:
            if (!(blockFlags & BATTLE_KEYFRAME_NO_TRANSLATION) && i != 0 && transFrame < numTransFrames) {
                pValues += 3;
                transFrame++;
            }
        }

        pFrame += 2;
        pSprites++;
    }

    return 0;
}







void BattleFreeAllSpriteBlocks(BattleBlockPool* pPool, BattleSprite* pSprites) {
    BattleBlock* pBlock;
    BattleSprite* pSprite;
    s32 i;
    s32 count;

    count = pSprites->count;
    pSprite = pSprites;
    for (i = 0; i < count; i++, pSprite++) {
        pBlock = pSprite->p70;
        if (pBlock != NULL && pBlock->tag != BATTLE_BLOCK_TAG_NONE) {
            BattleFreeBlock(pPool, pBlock);
            pSprite->p70 = NULL;
        }
        pBlock = pSprite->p74;
        if (pBlock != NULL && pBlock->tag != BATTLE_BLOCK_TAG_NONE) {
            BattleFreeBlock(pPool, pBlock);
            pSprite->p74 = NULL;
        }
        pBlock = pSprite->p78;
        if (pBlock != NULL && pBlock->tag != BATTLE_BLOCK_TAG_NONE) {
            BattleFreeBlock(pPool, pBlock);
            pSprite->p78 = NULL;
        }
    }
}
void BattleFreeSpriteBlocksByTag(BattleBlockPool* pPool, BattleSprite* pSprites, u8 tag) {
    BattleBlock* pBlock;
    BattleSprite* pSprite;
    s32 i;
    s32 count;

    count = pSprites->count;
    pSprite = pSprites;
    for (i = 0; i < count; i++, pSprite++) {
        pBlock = pSprite->p70;
        if (pBlock != NULL && pBlock->tag == tag) {
            BattleFreeBlock(pPool, pBlock);
            pSprite->p70 = NULL;
        }
        pBlock = pSprite->p74;
        if (pBlock != NULL && pBlock->tag == tag) {
            BattleFreeBlock(pPool, pBlock);
            pSprite->p74 = NULL;
        }
        pBlock = pSprite->p78;
        if (pBlock != NULL && pBlock->tag == tag) {
            BattleFreeBlock(pPool, pBlock);
            pSprite->p78 = NULL;
        }
    }
}
BattleSpritePool* BattleCreateSpritePool(BattleSpritePool* pPool, s32 count) {
    HeapChangeCurrentUser(HEAP_USER_MASA, NULL);
    pPool->count = count;
    pPool->unk6 = 0;
    pPool->pBlocks = HeapAlloc((count + 1) * sizeof(Vertex), 0);
    if (pPool->pBlocks != NULL) {
        BattleResetSpritePool(pPool);
        return pPool;
    }
    return NULL;
}
void BattleFreeSpritePool(BattleBlockPool* pPool) {
    BattleBlock* pBlocks = pPool->pBlocks;

    pPool->usedCount = 0;
    pPool->capacity = 0;
    if (pBlocks != NULL) {
        HeapFree(pBlocks);
    }
    pPool->pBlocks = NULL;
}
void BattleResetSpritePool(BattleSpritePool* pPool) {
    int i;
    int j;
    Vertex* pVertex;

    pVertex = pPool->pBlocks;
    for (i = 0; i < pPool->count + 1; i++) {
        pVertex->age = -1;
        pVertex->lifetime = 0;

        for (j = 0; j < 2; j++) {
            SetPolyFT4(&pVertex->polys[j]);
            SetSemiTrans(&pVertex->polys[j], 1);
            pVertex->polys[j].clut = GetClut(0, 0x1CD);
            pVertex->polys[j].tpage = GetTPage(0, 1, 0x380, 0x0);
            setUV4(&pVertex->polys[j], 0x0, 0xC1, 0x0, 0xC1, 0xF, 0xC1, 0xF, 0xC1);
        }

        pVertex++;
    }
}
