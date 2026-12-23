#include "common.h"

#include "psyq/libgte.h"
#include "psyq/libgpu.h"
#include "system/animation.h"
#include "system/graphics.h"
#include "system/memory.h"
#include "battle/state.h"

// One of a sprite's quads flying apart.
typedef struct {
    /* 0x00 */ SVECTOR rotation;
    /* 0x08 */ SVECTOR rotationSpeed;
    /* 0x10 */ VECTOR position; // 16.16
    /* 0x20 */ VECTOR velocity; // 16.16
    /* 0x30 */ s32 gravity;
    /* 0x34 */ SVECTOR vertices[4];
} BattleEffectShard; // Size: 0x54

typedef struct {
    /* 0x00 */ u8 unk0[0x10];
    /* 0x10 */ u32 packetsOffset; // from the start of the model
} BattleEffectShatterModel;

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
    /* 0x6C */ BattleEffectShatterModel *pModel;
    /* 0x70 */ BattleEffectShard *pShards;
} BattleEffectShatter;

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

// Parked at 98.8% (199 of 199 instructions, gcc-2.7.2-cdk). Residual: the jump table dispatch only:
// retail loads the table address before shifting the index (lui in the branch delay slot, index
// into v1); ours shifts first and uses t0 for the address. Tried: code type, switching on the
// expression.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle_effect_3/nonmatchings/main/main", func_801FC1A8);
#else
void func_801FC1A8(WorkListEntry *pTask) {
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
    pPacket = (BattleEffectShatterPacket *)(pShatter->pModel->packetsOffset + (u32)pShatter->pModel);
    count = pShatter->count;
    for (i = 0; i != count; i++, pShard++) {
        translation.vx = pShard->position.vx >> 16;
        translation.vy = pShard->position.vy >> 16;
        translation.vz = pShard->position.vz >> 16;
        TransMatrix(&matrix, &translation);
        RotMatrix(&pShard->rotation, &matrix);
        CompMatrix(&base, &matrix, &matrix);
        SetTransMatrix(&matrix);
        SetRotMatrix(&matrix);
        code = pPacket->code & 0x1C;
        if (code & 8) {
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
        case 8: // F4
            *(s32 *)&((POLY_F4 *)pPrim)->x0 = sxy0;
            *(s32 *)&((POLY_F4 *)pPrim)->x1 = sxy1;
            *(s32 *)&((POLY_F4 *)pPrim)->x2 = sxy2;
            *(s32 *)&((POLY_F4 *)pPrim)->x3 = sxy3;
            break;
        case 4:    // FT3
        case 0x10: // G3
            *(s32 *)&((POLY_G3 *)pPrim)->x0 = sxy0;
            *(s32 *)&((POLY_G3 *)pPrim)->x1 = sxy1;
            *(s32 *)&((POLY_G3 *)pPrim)->x2 = sxy2;
            break;
        case 0x14: // GT3
            *(s32 *)&((POLY_GT3 *)pPrim)->x0 = sxy0;
            *(s32 *)&((POLY_GT3 *)pPrim)->x1 = sxy1;
            *(s32 *)&((POLY_GT3 *)pPrim)->x2 = sxy2;
            break;
        case 0xC:  // FT4
        case 0x18: // G4
            *(s32 *)&((POLY_G4 *)pPrim)->x0 = sxy0;
            *(s32 *)&((POLY_G4 *)pPrim)->x1 = sxy1;
            *(s32 *)&((POLY_G4 *)pPrim)->x2 = sxy2;
            *(s32 *)&((POLY_G4 *)pPrim)->x3 = sxy3;
            break;
        case 0x1C: // GT4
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
#endif

INCLUDE_ASM("asm/battle_effect_3/nonmatchings/main/main", func_801FC4C4);
