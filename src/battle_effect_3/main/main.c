#include "common.h"

#include "psyq/libgte.h"
#include "psyq/libgpu.h"
#include "system/animation.h"
#include "system/graphics.h"
#include "system/memory.h"
#include "battle/state.h"
#include "battle/model.h"
extern void *memcpy(u_char *pDst, u_char *pSrc, int size);
#include "psyq/rand.h"
#include "battle_effect/effects.h"

// One of a sprite's quads flying apart.
typedef struct {
    /* 0x00 */ SVECTOR rotation;
    /* 0x08 */ SVECTOR rotationSpeed;
    /* 0x10 */ VECTOR position; // 16.16
    /* 0x20 */ VECTOR velocity; // 16.16
    /* 0x30 */ s32 gravity;
    /* 0x34 */ SVECTOR vertices[4];
} BattleEffectShard; // Size: 0x54

// Heads each polygon's packet in the model.
typedef struct {
    /* 0x0 */ u8 primLength; // words of the GPU packet built from it, less the tag
    /* 0x1 */ u8 length;     // words that follow
    /* 0x2 */ u8 flags;
    /* 0x3 */ u8 code; // the GPU command: 8 quad, 0x10 gouraud, 4 textured
} BattleEffectShatterPacket;

typedef struct {
    /* 0x00 */ WorkListEntry timerEntry;
    /* 0x1C */ WorkListEntry workEntry;
    /* 0x38 */ MATRIX transform;
    /* 0x58 */ s32 count;
    /* 0x5C */ s32 framesLeft;
    /* 0x60 */ u8 unk60[0x4];
    /* 0x64 */ u8 *pPrims[2]; // the polygons of each frame buffer; one block
    /* 0x6C */ BattleModelFrame *pModel;
    /* 0x70 */ BattleEffectShard *pShards;
} BattleEffectShatter;

extern SVECTOR g_BattleEffectShatterOrigin; // the origin the shards fly from
extern void BattleCalcLookAtRotation(SVECTOR *pFrom, SVECTOR *pTo, u16 *pRot);

void BattleEffectDrawShatter(WorkListEntry *pTask);

void BattleEffectDestroyShatter(WorkListEntry *pTask) {
    BattleEffectShatter *pShatter = pTask->pData;

    HeapFree(pShatter->pShards);
    GfxQueueSpriteTileData(pShatter->pPrims[0]);
    WorkListRemoveTask(&pShatter->workEntry);
    TimerWorkListRemoveTask(&pShatter->timerEntry);
    HeapFree(pShatter);
}

void BattleEffectUpdateShatter(WorkListEntry *pTask) {
    BattleEffectShatter *pShatter;
    BattleEffectShard *pShard;
    s32 count;
    s32 i;

    pShatter = pTask->pData;
    count = pShatter->count;
    pShard = pShatter->pShards;
    for (i = 0; i != count; i++) {
        addVector(&pShard->position, &pShard->velocity);
        addVector(&pShard->rotation, &pShard->rotationSpeed);
        pShard->velocity.vy += pShard->gravity;
        pShard++;
    }
    if (--pShatter->framesLeft < 0) {
        pTask->onFreeCallback(pTask);
    }
}

void BattleEffectDrawShatter(WorkListEntry *pTask) {
    MATRIX base;
    VECTOR translation;
    MATRIX matrix;
    s32 sxy0;
    s32 sxy1;
    s32 sxy2;
    s32 sxy3;
    s32 p;
    s32 flag;
    BattleEffectShatter *pShatter;
    BattleEffectShard *pShard;
    BattleEffectShatterPacket *pPacket;
    u8 *pPrim;
    s32 code;
    s32 count;
    s32 i;

    pShatter = pTask->pData;
    CompMatrix(&g_GfxBaseMatrix, &pShatter->transform, &base);
    pShard = pShatter->pShards;
    pPrim = pShatter->pPrims[g_BattleStateWork.bufferIndex];
    pPacket = (BattleEffectShatterPacket *)(pShatter->pModel->primsOffset + (u32)pShatter->pModel);
    count = pShatter->count;
    for (i = 0; i != count; i++, pShard++) {
        translation.vx = ((s16 *)&pShard->position.vx)[1];
        translation.vy = ((s16 *)&pShard->position.vy)[1];
        translation.vz = ((s16 *)&pShard->position.vz)[1];
        TransMatrix(&matrix, &translation);
        RotMatrix(&pShard->rotation, &matrix);
        CompMatrix(&base, &matrix, &matrix);
        SetTransMatrix(&matrix);
        SetRotMatrix(&matrix);
        code = pPacket->code & BATTLE_PRIM_KIND_MASK;
        if (code & BATTLE_PRIM_QUAD) {
            RotTransPers4(&pShard->vertices[0], &pShard->vertices[1], &pShard->vertices[2], &pShard->vertices[3],
                          (long *)&sxy0, (long *)&sxy1, (long *)&sxy2, (long *)&sxy3, (long *)&p, (long *)&flag);
        } else {
            RotTransPers3(&pShard->vertices[0], &pShard->vertices[1], &pShard->vertices[2], (long *)&sxy0,
                          (long *)&sxy1, (long *)&sxy2, (long *)&p, (long *)&flag);
        }
        AddPrim(g_GfxCurOT, pPrim);
        switch (code) {
        case 0: // F3
            *(s32 *)&((POLY_F3 *)pPrim)->x0 = sxy0;
            *(s32 *)&((POLY_F3 *)pPrim)->x1 = sxy1;
            *(s32 *)&((POLY_F3 *)pPrim)->x2 = sxy2;
            break;
        case BATTLE_PRIM_QUAD: // F4
            *(s32 *)&((POLY_F4 *)pPrim)->x0 = sxy0;
            *(s32 *)&((POLY_F4 *)pPrim)->x1 = sxy1;
            *(s32 *)&((POLY_F4 *)pPrim)->x2 = sxy2;
            *(s32 *)&((POLY_F4 *)pPrim)->x3 = sxy3;
            break;
        case BATTLE_PRIM_TEXTURED: // FT3
            *(s32 *)&((POLY_FT3 *)pPrim)->x0 = sxy0;
            *(s32 *)&((POLY_FT3 *)pPrim)->x1 = sxy1;
            *(s32 *)&((POLY_FT3 *)pPrim)->x2 = sxy2;
            break;
        case BATTLE_PRIM_GOURAUD: // G3
            *(s32 *)&((POLY_G3 *)pPrim)->x0 = sxy0;
            *(s32 *)&((POLY_G3 *)pPrim)->x1 = sxy1;
            *(s32 *)&((POLY_G3 *)pPrim)->x2 = sxy2;
            break;
        case BATTLE_PRIM_TEXTURED | BATTLE_PRIM_GOURAUD: // GT3
            *(s32 *)&((POLY_GT3 *)pPrim)->x0 = sxy0;
            *(s32 *)&((POLY_GT3 *)pPrim)->x1 = sxy1;
            *(s32 *)&((POLY_GT3 *)pPrim)->x2 = sxy2;
            break;
        case BATTLE_PRIM_TEXTURED | BATTLE_PRIM_QUAD: // FT4
            *(s32 *)&((POLY_FT4 *)pPrim)->x0 = sxy0;
            *(s32 *)&((POLY_FT4 *)pPrim)->x1 = sxy1;
            *(s32 *)&((POLY_FT4 *)pPrim)->x2 = sxy2;
            *(s32 *)&((POLY_FT4 *)pPrim)->x3 = sxy3;
            break;
        case BATTLE_PRIM_QUAD | BATTLE_PRIM_GOURAUD: // G4
            *(s32 *)&((POLY_G4 *)pPrim)->x0 = sxy0;
            *(s32 *)&((POLY_G4 *)pPrim)->x1 = sxy1;
            *(s32 *)&((POLY_G4 *)pPrim)->x2 = sxy2;
            *(s32 *)&((POLY_G4 *)pPrim)->x3 = sxy3;
            break;
        case BATTLE_PRIM_TEXTURED | BATTLE_PRIM_QUAD | BATTLE_PRIM_GOURAUD: // GT4
            *(s32 *)&((POLY_GT4 *)pPrim)->x0 = sxy0;
            *(s32 *)&((POLY_GT4 *)pPrim)->x1 = sxy1;
            *(s32 *)&((POLY_GT4 *)pPrim)->x2 = sxy2;
            *(s32 *)&((POLY_GT4 *)pPrim)->x3 = sxy3;
            break;
        }
        pPrim += (pPacket->primLength + 1) * 4;
        pPacket = (BattleEffectShatterPacket *)((u8 *)pPacket + (pPacket->length + 1) * 4);
    }
}

void BattleEffectCreateShatter(void *pData, u8 *pPrims, MATRIX *pTransform, s32 gravity, s32 speed,
                   s32 speedRange, s32 spinRange, s32 frames) {
    SVECTOR center;
    SVECTOR rotation;
    VECTOR velocity;
    MATRIX matrix;
    BattleModelFrame *pModel;
    BattleEffectShatter *pShatter;
    BattleEffectShard *pShard;
    u8 *pBuffer;
    BattleEffectShatterPacket *pPacket;
    SVECTOR *pVertices;
    SVECTOR *pCorner0;
    SVECTOR *pCorner1;
    SVECTOR *pCorner2;
    SVECTOR *pCorner3;
    s32 size;
    s32 code;
    s32 count;
    s32 spin;
    s32 i;

    pShatter = (BattleEffectShatter *)WorkListsAddTasks(sizeof(BattleEffectShatter), NULL,
                                                        (WorkListCallback_t)BattleEffectUpdateShatter,
                                                        (WorkListCallback_t)BattleEffectDrawShatter,
                                                        (WorkListCallback_t)BattleEffectDestroyShatter);
    pModel = pData;
    pShatter->pModel = pModel;
    count = pModel->primCount;
    pShatter->count = count;
    pShard = HeapAlloc(count * sizeof(BattleEffectShard), 0);
    pShatter->pShards = pShard;
    pShatter->transform = *pTransform;
    pShatter->framesLeft = frames;
    size = BattleGetPrimitiveBufferSize(pModel);
    if (pPrims == NULL) {
        pBuffer = HeapAlloc(size * 2, 0);
        BattleExpandModelPrims(pModel, pBuffer, 0, 1);
        memcpy(pBuffer + size, pBuffer, size);
    } else {
        pBuffer = pPrims;
    }
    pShatter->pPrims[0] = pBuffer;
    pShatter->pPrims[1] = pBuffer + size;
    pPacket = (BattleEffectShatterPacket *)(pModel->primsOffset + (u32)pModel);
    pVertices = (SVECTOR *)(pModel->vertexOffset + (u32)pModel);
    for (i = 0; i != count; i++) {
        code = pPacket->code & BATTLE_PRIM_KIND_MASK;
        code |= ((pPacket->flags ^ 1) & 1) << 8;
        switch (code) {
        case 0:
            pCorner0 = (SVECTOR *)(((u16 *)pPacket)[4] * sizeof(SVECTOR) + (u32)pVertices);
            pCorner1 = (SVECTOR *)(((u16 *)pPacket)[5] * sizeof(SVECTOR) + (u32)pVertices);
            pCorner2 = (SVECTOR *)(((u16 *)pPacket)[6] * sizeof(SVECTOR) + (u32)pVertices);
            break;
        case BATTLE_PRIM_GOURAUD:
            pCorner0 = (SVECTOR *)(((u16 *)pPacket)[8] * sizeof(SVECTOR) + (u32)pVertices);
            pCorner1 = (SVECTOR *)(((u16 *)pPacket)[9] * sizeof(SVECTOR) + (u32)pVertices);
            pCorner2 = (SVECTOR *)(((u16 *)pPacket)[10] * sizeof(SVECTOR) + (u32)pVertices);
            break;
        case BATTLE_PRIM_QUAD | BATTLE_PRIM_GOURAUD:
            pCorner0 = (SVECTOR *)(((u16 *)pPacket)[10] * sizeof(SVECTOR) + (u32)pVertices);
            pCorner1 = (SVECTOR *)(((u16 *)pPacket)[11] * sizeof(SVECTOR) + (u32)pVertices);
            pCorner2 = (SVECTOR *)(((u16 *)pPacket)[12] * sizeof(SVECTOR) + (u32)pVertices);
            pCorner3 = (SVECTOR *)(((u16 *)pPacket)[13] * sizeof(SVECTOR) + (u32)pVertices);
            break;
        case BATTLE_PRIM_QUAD:
            pCorner0 = (SVECTOR *)(((u16 *)pPacket)[4] * sizeof(SVECTOR) + (u32)pVertices);
            pCorner1 = (SVECTOR *)(((u16 *)pPacket)[5] * sizeof(SVECTOR) + (u32)pVertices);
            pCorner2 = (SVECTOR *)(((u16 *)pPacket)[6] * sizeof(SVECTOR) + (u32)pVertices);
            pCorner3 = (SVECTOR *)(((u16 *)pPacket)[7] * sizeof(SVECTOR) + (u32)pVertices);
            break;
        case BATTLE_PRIM_TEXTURED:
            pCorner0 = (SVECTOR *)(((u16 *)pPacket)[10] * sizeof(SVECTOR) + (u32)pVertices);
            pCorner1 = (SVECTOR *)(((u16 *)pPacket)[11] * sizeof(SVECTOR) + (u32)pVertices);
            pCorner2 = (SVECTOR *)(((u16 *)pPacket)[12] * sizeof(SVECTOR) + (u32)pVertices);
            break;
        case BATTLE_PRIM_TEXTURED | BATTLE_PRIM_GOURAUD:
            pCorner0 = (SVECTOR *)(((u16 *)pPacket)[14] * sizeof(SVECTOR) + (u32)pVertices);
            pCorner1 = (SVECTOR *)(((u16 *)pPacket)[15] * sizeof(SVECTOR) + (u32)pVertices);
            pCorner2 = (SVECTOR *)(((u16 *)pPacket)[16] * sizeof(SVECTOR) + (u32)pVertices);
            break;
        case BATTLE_PRIM_TEXTURED | BATTLE_PRIM_QUAD:
            pCorner0 = (SVECTOR *)(((u16 *)pPacket)[12] * sizeof(SVECTOR) + (u32)pVertices);
            pCorner1 = (SVECTOR *)(((u16 *)pPacket)[13] * sizeof(SVECTOR) + (u32)pVertices);
            pCorner2 = (SVECTOR *)(((u16 *)pPacket)[14] * sizeof(SVECTOR) + (u32)pVertices);
            pCorner3 = (SVECTOR *)(((u16 *)pPacket)[15] * sizeof(SVECTOR) + (u32)pVertices);
            break;
        case BATTLE_PRIM_TEXTURED | BATTLE_PRIM_QUAD | BATTLE_PRIM_GOURAUD:
            pCorner0 = (SVECTOR *)(((u16 *)pPacket)[18] * sizeof(SVECTOR) + (u32)pVertices);
            pCorner1 = (SVECTOR *)(((u16 *)pPacket)[19] * sizeof(SVECTOR) + (u32)pVertices);
            pCorner2 = (SVECTOR *)(((u16 *)pPacket)[20] * sizeof(SVECTOR) + (u32)pVertices);
            pCorner3 = (SVECTOR *)(((u16 *)pPacket)[21] * sizeof(SVECTOR) + (u32)pVertices);
            break;
        case BATTLE_PRIM_NO_COLORS:
            pCorner0 = (SVECTOR *)(((u16 *)pPacket)[5] * sizeof(SVECTOR) + (u32)pVertices);
            pCorner1 = (SVECTOR *)(((u16 *)pPacket)[6] * sizeof(SVECTOR) + (u32)pVertices);
            pCorner2 = (SVECTOR *)(((u16 *)pPacket)[7] * sizeof(SVECTOR) + (u32)pVertices);
            break;
        case BATTLE_PRIM_GOURAUD | BATTLE_PRIM_NO_COLORS:
            pCorner0 = (SVECTOR *)(((u16 *)pPacket)[8] * sizeof(SVECTOR) + (u32)pVertices);
            pCorner1 = (SVECTOR *)(((u16 *)pPacket)[11] * sizeof(SVECTOR) + (u32)pVertices);
            pCorner2 = (SVECTOR *)(((u16 *)pPacket)[13] * sizeof(SVECTOR) + (u32)pVertices);
            break;
        case BATTLE_PRIM_QUAD | BATTLE_PRIM_NO_COLORS:
            pCorner0 = (SVECTOR *)(((u16 *)pPacket)[5] * sizeof(SVECTOR) + (u32)pVertices);
            pCorner1 = (SVECTOR *)(((u16 *)pPacket)[6] * sizeof(SVECTOR) + (u32)pVertices);
            pCorner2 = (SVECTOR *)(((u16 *)pPacket)[7] * sizeof(SVECTOR) + (u32)pVertices);
            pCorner3 = (SVECTOR *)(((u16 *)pPacket)[8] * sizeof(SVECTOR) + (u32)pVertices);
            break;
        case BATTLE_PRIM_TEXTURED | BATTLE_PRIM_NO_COLORS:
            pCorner0 = (SVECTOR *)(((u16 *)pPacket)[9] * sizeof(SVECTOR) + (u32)pVertices);
            pCorner1 = (SVECTOR *)(((u16 *)pPacket)[10] * sizeof(SVECTOR) + (u32)pVertices);
            pCorner2 = (SVECTOR *)(((u16 *)pPacket)[11] * sizeof(SVECTOR) + (u32)pVertices);
            break;
        case BATTLE_PRIM_TEXTURED | BATTLE_PRIM_GOURAUD | BATTLE_PRIM_NO_COLORS:
            pCorner0 = (SVECTOR *)(((u16 *)pPacket)[9] * sizeof(SVECTOR) + (u32)pVertices);
            pCorner1 = (SVECTOR *)(((u16 *)pPacket)[11] * sizeof(SVECTOR) + (u32)pVertices);
            pCorner2 = (SVECTOR *)(((u16 *)pPacket)[13] * sizeof(SVECTOR) + (u32)pVertices);
            break;
        case BATTLE_PRIM_TEXTURED | BATTLE_PRIM_QUAD | BATTLE_PRIM_NO_COLORS:
            pCorner0 = (SVECTOR *)(((u16 *)pPacket)[11] * sizeof(SVECTOR) + (u32)pVertices);
            pCorner1 = (SVECTOR *)(((u16 *)pPacket)[12] * sizeof(SVECTOR) + (u32)pVertices);
            pCorner2 = (SVECTOR *)(((u16 *)pPacket)[13] * sizeof(SVECTOR) + (u32)pVertices);
            pCorner3 = (SVECTOR *)(((u16 *)pPacket)[14] * sizeof(SVECTOR) + (u32)pVertices);
            break;
        case BATTLE_PRIM_QUAD | BATTLE_PRIM_GOURAUD | BATTLE_PRIM_NO_COLORS:
        case BATTLE_PRIM_TEXTURED | BATTLE_PRIM_QUAD | BATTLE_PRIM_GOURAUD | BATTLE_PRIM_NO_COLORS:
            pCorner0 = (SVECTOR *)(((u16 *)pPacket)[11] * sizeof(SVECTOR) + (u32)pVertices);
            pCorner1 = (SVECTOR *)(((u16 *)pPacket)[13] * sizeof(SVECTOR) + (u32)pVertices);
            pCorner2 = (SVECTOR *)(((u16 *)pPacket)[15] * sizeof(SVECTOR) + (u32)pVertices);
            pCorner3 = (SVECTOR *)(((u16 *)pPacket)[17] * sizeof(SVECTOR) + (u32)pVertices);
            break;
        }
        if (code & BATTLE_PRIM_QUAD) {
            center = *pCorner0;
            center.vx += pCorner1->vx;
            center.vy += pCorner1->vy;
            center.vz += pCorner1->vz;
            center.vx += pCorner2->vx;
            center.vy += pCorner2->vy;
            center.vz += pCorner2->vz;
            center.vx += pCorner3->vx;
            center.vy += pCorner3->vy;
            center.vz += pCorner3->vz;
            center.vx /= 4;
            center.vy /= 4;
            center.vz /= 4;
        } else {
            center = *pCorner0;
            center.vx += pCorner1->vx;
            center.vy += pCorner1->vy;
            center.vz += pCorner1->vz;
            center.vx += pCorner2->vx;
            center.vy += pCorner2->vy;
            center.vz += pCorner2->vz;
            center.vx /= 3;
            center.vy /= 3;
            center.vz /= 3;
            pCorner3 = pCorner2;
        }
        pShard->vertices[0].vx = pCorner0->vx - center.vx;
        pShard->vertices[0].vy = pCorner0->vy - center.vy;
        pShard->vertices[0].vz = pCorner0->vz - center.vz;
        pShard->vertices[1].vx = pCorner1->vx - center.vx;
        pShard->vertices[1].vy = pCorner1->vy - center.vy;
        pShard->vertices[1].vz = pCorner1->vz - center.vz;
        pShard->vertices[2].vx = pCorner2->vx - center.vx;
        pShard->vertices[2].vy = pCorner2->vy - center.vy;
        pShard->vertices[2].vz = pCorner2->vz - center.vz;
        pShard->vertices[3].vx = pCorner3->vx - center.vx;
        pShard->vertices[3].vy = pCorner3->vy - center.vy;
        pShard->vertices[3].vz = pCorner3->vz - center.vz;
        pShard->position.vx = center.vx << 16;
        pShard->position.vy = center.vy << 16;
        pShard->position.vz = center.vz << 16;
        spin = (rand() & 0xFF) * speedRange / 256;
        velocity.vy = 0;
        velocity.vz = 0;
        velocity.vx = speed + spin;
        BattleCalcLookAtRotation(&center, &g_BattleEffectShatterOrigin, (u16 *)&rotation);
        RotMatrix(&rotation, &matrix);
        ApplyMatrixLV(&matrix, &velocity, &velocity);
        pShard->velocity.vx = velocity.vx;
        pShard->velocity.vy = velocity.vy;
        pShard->velocity.vz = velocity.vz;
        pShard->rotation.vx = 0;
        pShard->rotation.vy = 0;
        pShard->rotation.vz = 0;
        spin = (rand() & 0xFF) * spinRange / 256;
        spin -= spin / 2;
        pShard->rotationSpeed.vx = spin;
        spin = (rand() & 0xFF) * spinRange / 256;
        spin -= spin / 2;
        pShard->rotationSpeed.vy = spin;
        spin = (rand() & 0xFF) * spinRange / 256;
        spin -= spin / 2;
        pShard->rotationSpeed.vz = spin;
        pShard->gravity = gravity;
        pShard++;
        pPacket = (BattleEffectShatterPacket *)((u8 *)pPacket + (pPacket->length + 1) * 4);
    }
}
