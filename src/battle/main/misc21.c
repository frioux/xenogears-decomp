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
// The LIBGEAR_* constants and the JointObject view below duplicate
// lib_gear/main/main.c's file-local spellings, where func_800A0838's twin lives.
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

// A JointObject read as an interpolation, its fields named without the union
typedef struct {
    /* 0x0  */ u8 inUse;
    /* 0x1  */ u8 loops;
    /* 0x2  */ u8 opcode;
    /* 0x3  */ u8 type;
    /* 0x4  */ s16 startX;
    /* 0x6  */ s16 startY;
    /* 0x8  */ s16 startZ;
    /* 0xA  */ s16 targetX;
    /* 0xC  */ s16 targetY;
    /* 0xE  */ s16 targetZ;
    /* 0x10 */ s16 curFrame;
    /* 0x12 */ s16 endFrame;
} JointObjectTween; // Size: 0x14

// Steps every joint's queued rotation, translation and scale object by one frame. Returns the
// LIBGEAR_JOINT_UPDATE_* bits: the low byte for objects of type objectType, the next for any.
s32 func_800A0838(BattleBlockPool* pPool, ModelJoint* pSkeleton, u32 objectType, s32 scale) {
    s32 result;
    JointObject* pObject;
    JointObjectTween* pTween; // pObject seen as an interpolation
    u32 i;
    u32 numChildren;
    s16 frame;
    u8* pCursor;
    u8 opcode;
    u8 moveOpcode;
    u8 command;
    s8 delta;
    u8 low;
    SVECTOR vec;
    VECTOR out;
    s32 dist;
    s32 angle;
    s32 maxStep;
    s32 moveX;
    s32 moveY;
    s32 moveZ;
    s32 value;

    result = 0;
    numChildren = pSkeleton->numChildren;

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
                        delta = *(s8*)(pCursor + 1);
                        value = low | (delta << 8);
                        pSkeleton->rotation.vx = value;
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
                        delta = *(s8*)(pCursor + 1);
                        value = low | (delta << 8);
                        pSkeleton->rotation.vy = value;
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
                        delta = *(s8*)(pCursor + 1);
                        value = low | (delta << 8);
                        pSkeleton->rotation.vz = value;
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
                pTween = (JointObjectTween*)pObject;
                frame = pTween->curFrame + 1;
                pSkeleton->rotation.vx = pTween->startX +
                    (pTween->targetX * frame) / pTween->endFrame;
                pSkeleton->rotation.vy = pTween->startY +
                    (pTween->targetY * frame) / pTween->endFrame;
                pSkeleton->rotation.vz = pTween->startZ +
                    (pTween->targetZ * frame) / pTween->endFrame;
                break;

            case LIBGEAR_JOINT_OBJECT_STEP: {
                s16 dx;
                s16 dy;
                s16 dz;

                pTween = (JointObjectTween*)pObject;
                dx = (pTween->targetX - pSkeleton->rotation.vx) / pTween->endFrame;
                dy = (pTween->targetY - pSkeleton->rotation.vy) / pTween->endFrame;
                dz = (pTween->targetZ - pSkeleton->rotation.vz) / pTween->endFrame;
                if ((dx == 0) && (dy == 0) && (dz == 0)) {
                    pTween->curFrame = pTween->endFrame;
                    pSkeleton->rotation.vx = pTween->targetX;
                    pSkeleton->rotation.vy = pTween->targetY;
                    pSkeleton->rotation.vz = pTween->targetZ;
                } else {
                    pSkeleton->rotation.vx += dx;
                    pSkeleton->rotation.vy += dy;
                    pSkeleton->rotation.vz += dz;
                    pObject->curFrame = 0;
                }
                break;
            }

            case LIBGEAR_JOINT_OBJECT_ACCUMULATE:
                pTween = (JointObjectTween*)pObject;
                pTween->startX += pTween->targetX;
                pSkeleton->rotation.vx += pTween->startX;
                pTween->startY += pTween->targetY;
                pSkeleton->rotation.vy += pTween->startY;
                pTween->startZ += pTween->targetZ;
                pSkeleton->rotation.vz += pTween->startZ;
                break;

            case LIBGEAR_JOINT_OPCODE_MOVE_BASE:
            case LIBGEAR_JOINT_OPCODE_MOVE_BASE + 1:
                pTween = (JointObjectTween*)pObject;
                moveX = pTween->targetX - pSkeleton->translation.x;
                moveY = pTween->targetY - pSkeleton->translation.y;
                moveZ = pTween->targetZ - pSkeleton->translation.z;
                dist = SquareRoot0((moveX * moveX) + (moveY * moveY) + (moveZ * moveZ)) + 1;
                angle = (ratan2(-moveX, -moveZ) - pSkeleton->rotation.vy) & LIBGEAR_ANGLE_MASK;
                if (angle >= LIBGEAR_ANGLE_HALF_TURN) {
                    angle -= LIBGEAR_ANGLE_FULL_TURN;
                }
                maxStep = pTween->startY +
                    ((dist + pTween->curFrame) * pTween->startZ) /
                        pTween->startX;
                if ((angle < 0 ? -angle : angle) < maxStep) {
                    pSkeleton->rotation.vy += angle;
                } else if (angle >= 0) {
                    pSkeleton->rotation.vy += maxStep;
                } else {
                    pSkeleton->rotation.vy -= maxStep;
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
                if (pTween->curFrame < LIBGEAR_JOINT_FRAME_ACCUMULATE_MAX) {
                    pTween->curFrame += pTween->endFrame;
                }
                goto rotationDone;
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
                            pTween->targetX = 0;
                            pTween->targetY = 0;
                            pTween->targetZ = 0;
                        }
                    }
                }
            } else {
                if (pObject->type == objectType) {
                    result |= LIBGEAR_JOINT_UPDATE_ADVANCED;
                }
                result |= LIBGEAR_JOINT_UPDATE_ADVANCED_ANY;
            }

        rotationDone:
            pSkeleton->doRotate = TRUE;
            pSkeleton->doTransform = TRUE;
        }

        // Translation channel
        if (pSkeleton->pTranslationObject != NULL) {
            pObject = (JointObject*)pSkeleton->pTranslationObject;
            moveOpcode = pObject->opcode;

            switch (moveOpcode & LIBGEAR_JOINT_OPCODE_MASK) {
            case LIBGEAR_JOINT_OBJECT_SET:
                pCursor = pObject->value.step.pCursor;
                if (!(moveOpcode & LIBGEAR_JOINT_OBJECT_NO_X)) {
                    pSkeleton->translation.x = *(s16*)pCursor;
                    pCursor += 2;
                    pObject->value.step.pCursor += 2;
                }
                if (!(moveOpcode & LIBGEAR_JOINT_OBJECT_NO_Y)) {
                    pSkeleton->translation.y = *(s16*)pCursor;
                    pCursor += 2;
                    pObject->value.step.pCursor += 2;
                }
                if (!(moveOpcode & LIBGEAR_JOINT_OBJECT_NO_Z)) {
                    pSkeleton->translation.z = *(s16*)pCursor;
                    pCursor += 2;
                    pObject->value.step.pCursor += 2;
                }
                break;

            case LIBGEAR_JOINT_OBJECT_RELATIVE:
                if (!(moveOpcode & LIBGEAR_JOINT_OBJECT_NO_X)) {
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
                if (!(moveOpcode & LIBGEAR_JOINT_OBJECT_NO_Y)) {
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
                if (!(moveOpcode & LIBGEAR_JOINT_OBJECT_NO_Z)) {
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
                if (!(moveOpcode & LIBGEAR_JOINT_OBJECT_NO_X)) {
                    vec.vx = *(u16*)pCursor;
                    pCursor += 2;
                    pObject->value.step.pCursor += 2;
                } else {
                    vec.vx = 0;
                }
                if (!(moveOpcode & LIBGEAR_JOINT_OBJECT_NO_Y)) {
                    vec.vy = *(u16*)pCursor;
                    pCursor += 2;
                    pObject->value.step.pCursor += 2;
                } else {
                    vec.vy = 0;
                }
                if (!(moveOpcode & LIBGEAR_JOINT_OBJECT_NO_Z)) {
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
                pTween = (JointObjectTween*)pObject;
                frame = pTween->curFrame + 1;
                pSkeleton->translation.x = pTween->startX +
                    (pTween->targetX * frame) / pTween->endFrame;
                pSkeleton->translation.y = pTween->startY +
                    (pTween->targetY * frame) / pTween->endFrame;
                pSkeleton->translation.z = pTween->startZ +
                    (pTween->targetZ * frame) / pTween->endFrame;
                break;

            case LIBGEAR_JOINT_OBJECT_STEP: {
                s16 dx;
                s16 dy;
                s16 dz;

                pTween = (JointObjectTween*)pObject;
                dx = (pTween->targetX - pSkeleton->translation.x) / pTween->endFrame;
                dy = (pTween->targetY - pSkeleton->translation.y) / pTween->endFrame;
                dz = (pTween->targetZ - pSkeleton->translation.z) / pTween->endFrame;
                if ((dx == 0) && (dy == 0) && (dz == 0)) {
                    pTween->curFrame = pTween->endFrame;
                    pSkeleton->translation.x = pTween->targetX;
                    pSkeleton->translation.y = pTween->targetY;
                    pSkeleton->translation.z = pTween->targetZ;
                } else {
                    pSkeleton->translation.x += dx;
                    pSkeleton->translation.y += dy;
                    pSkeleton->translation.z += dz;
                    pObject->curFrame = 0;
                }
                break;
            }

            case LIBGEAR_JOINT_OBJECT_ACCUMULATE:
                pTween = (JointObjectTween*)pObject;
                pTween->startX += pTween->targetX;
                pSkeleton->translation.x += pTween->startX;
                pTween->startY += pTween->targetY;
                pSkeleton->translation.y += pTween->startY;
                pTween->startZ += pTween->targetZ;
                pSkeleton->translation.z += pTween->startZ;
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
                    if ((moveOpcode & LIBGEAR_JOINT_OPCODE_MASK) < LIBGEAR_JOINT_OPCODE_INTERPOLATE) {
                        pObject->curFrame = 0;
                        pObject->value.step.pCursor = pObject->value.step.pScript;
                    } else {
                        pObject->curFrame = -1;
                        if ((moveOpcode & LIBGEAR_JOINT_OPCODE_MASK) == LIBGEAR_JOINT_OBJECT_ACCUMULATE) {
                            pTween->targetX = 0;
                            pTween->targetY = 0;
                            pTween->targetZ = 0;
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
                pTween = (JointObjectTween*)pObject;
                frame = pTween->curFrame + 1;
                pSkeleton->scale.vx = pTween->startX +
                    (pTween->targetX * frame) / pTween->endFrame;
                pSkeleton->scale.vy = pTween->startY +
                    (pTween->targetY * frame) / pTween->endFrame;
                pSkeleton->scale.vz = pTween->startZ +
                    (pTween->targetZ * frame) / pTween->endFrame;
                break;

            case LIBGEAR_JOINT_OBJECT_STEP: {
                s16 dx;
                s16 dy;
                s16 dz;

                pTween = (JointObjectTween*)pObject;
                dx = (pTween->targetX - pTween->startX) /
                    pTween->endFrame;
                dy = (pTween->targetY - pTween->startY) /
                    pTween->endFrame;
                dz = (pTween->targetZ - pTween->startZ) /
                    pTween->endFrame;
                if ((dx == 0) && (dy == 0) && (dz == 0)) {
                    pTween->curFrame = pTween->endFrame;
                    pSkeleton->scale.vx = pTween->targetX;
                    pSkeleton->scale.vy = pTween->targetY;
                    pSkeleton->scale.vz = pTween->targetZ;
                } else {
                    pTween->startX += dx;
                    pTween->startY += dy;
                    pTween->startZ += dz;
                    pSkeleton->scale.vx = pTween->startX;
                    pSkeleton->scale.vy = pTween->startY;
                    pSkeleton->scale.vz = pTween->startZ;
                    pObject->curFrame = 0;
                }
                break;
            }

            case LIBGEAR_JOINT_OBJECT_ACCUMULATE:
                pTween = (JointObjectTween*)pObject;
                pTween->startX += pTween->targetX;
                pSkeleton->scale.vx += pTween->startX;
                pTween->startY += pTween->targetY;
                pSkeleton->scale.vy += pTween->startY;
                pTween->startZ += pTween->targetZ;
                pSkeleton->scale.vz += pTween->startZ;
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
                        pTween->targetX = 0;
                        pTween->targetY = 0;
                        pTween->targetZ = 0;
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

// PARKED 99.16% (1144 bytes, retail 1144). Residual: six narrow reloads of spilled words that
// gcc 2.6.0 widens to `lw`: `lbu 0x8C(sp)` x2 (flags = blockFlags), `lbu 0x90(sp)` x2 (tag) and
// `lhu 0x10(sp)` x2 (endFrame = frames). Same residual as lib_gear/main/main func_801DF0B4; narrower
// parameter types, casts and address-of were measured and re-lay the frame instead.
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
// PARKED 97.78% (720 bytes, retail 720; 4 differing lines). Residual: in both fills retail emits
// `sb inUse / sb flags / lbu opcode 0(s5) / lbu tag 0x58(sp) / nop / sb tag / sb opcode`, this body
// loads the opcode one slot early (before `sb flags`). Retail reloads the spilled tag with `lbu`, as
// lib_gear/main/main func_801DF7F4 does: with a plain `s32` tag parameter gcc 2.6.0 reloads it with
// `lw`, hence the one-byte BattleTagArg struct. Ruled out: the opcode temp after the flags store
// (712 bytes, the two loads swap), no temp (same), 2.7.2-cdk (94.97%).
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
