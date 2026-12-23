#include "common.h"

#include "psyq/libgte.h"
#include "psyq/libgpu.h"
#include "system/animation.h"
#include "system/graphics.h"
#include "system/memory.h"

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
    /* 0x00 */ WorkListEntry timerEntry;
    /* 0x1C */ WorkListEntry workEntry;
    /* 0x38 */ u8 unk38[0x20];
    /* 0x58 */ s32 count;
    /* 0x5C */ s32 framesLeft;
    /* 0x60 */ u8 unk60[0x4];
    /* 0x64 */ void *pPrims; // the quads of both frame buffers
    /* 0x68 */ u8 unk68[0x8];
    /* 0x70 */ BattleEffectShard *pShards;
} BattleEffectShatter;

void BattleEffectDestroyShatter(WorkListEntry *pTask) {
    BattleEffectShatter *pShatter = pTask->pData;

    HeapFree(pShatter->pShards);
    GfxQueueSpriteTileData(pShatter->pPrims);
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

INCLUDE_ASM("asm/battle_effect_3/nonmatchings/main/main", func_801FC1A8);

INCLUDE_ASM("asm/battle_effect_3/nonmatchings/main/main", func_801FC4C4);
