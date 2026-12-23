#include "common.h"

#include "psyq/libgte.h"
#include "system/animation.h"
#include "system/sprite.h"
#include "battle_effect/sprite.h"

// Copies of a sprite side by side, drifting with the step it would have moved by.
typedef struct {
    /* 0x00 */ WorkListEntry timerEntry;
    /* 0x1C */ WorkListEntry workEntry;
    /* 0x38 */ VECTOR offset; // 16.16
    /* 0x48 */ SpriteData *pSprite;
} BattleEffectSpriteRow; // Size: 0x4C

void func_801FC508(WorkListEntry *pTask);

// Parked at 94.1% (ours 58 insns vs retail 59). Residual: retail loads tileY into v0 and copies it
// (move t0,v0), and shifts quadCount in place; ours reads it straight into t0. Tried: statement
// order of the four edges, local types, indexed quads.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle_effect_4/nonmatchings/main/main", func_801FC000);
#else
s32 func_801FC000(SpriteData *pSprite, s32 *pWidth, s32 *pHeight, BattleEffectBounds *pBounds) {
    SpriteFrameData *pQuad;
    s32 count;
    s32 i;
    s32 x;
    s32 y;
    s32 right;
    s32 bottom;

    pBounds->top = 0x400;
    pBounds->bottom = -0x400;
    pBounds->left = 0x400;
    pBounds->right = -0x400;
    count = pSprite->quadCount;
    pQuad = pSprite->pBase->pCurRenderFramesData;
    for (i = 0; i != count; i++) {
        y = pQuad->tileY;
        bottom = y + pQuad->height;
        x = pQuad->tileX;
        right = x + pQuad->width;
        if (x < pBounds->left) {
            pBounds->left = x;
        }
        if (y < pBounds->top) {
            pBounds->top = y;
        }
        if (pBounds->right < right) {
            pBounds->right = right;
        }
        if (pBounds->bottom < bottom) {
            pBounds->bottom = bottom;
        }
        pQuad++;
    }
    *pWidth = pBounds->right - pBounds->left;
    *pHeight = pBounds->bottom - pBounds->top;
    return count;
}
#endif

void BattleEffectUpdateSpriteRow(WorkListEntry *pTask) {
    BattleEffectSpriteRow *pRow;
    SpriteData *pSprite;

    pRow = pTask->pData;
    pSprite = pRow->pSprite;
    pRow->offset.vx += pSprite->step.x;
    pRow->offset.vy += pSprite->step.y;
    pRow->offset.vz += pSprite->step.z;
    pSprite->position.x -= pSprite->step.x;
    pSprite->position.y -= pSprite->step.y;
    pSprite->position.z -= pSprite->step.z;
}

INCLUDE_ASM("asm/battle_effect_4/nonmatchings/main/main", func_801FC168);

INCLUDE_ASM("asm/battle_effect_4/nonmatchings/main/main", func_801FC508);

void BattleEffectCreateSpriteRow(SpriteData *pSprite) {
    BattleEffectSpriteRow *pRow;

    pRow = (BattleEffectSpriteRow *)WorkListsAddTasks(sizeof(BattleEffectSpriteRow), pSprite->pAnimTask,
                                                      (WorkListCallback_t)BattleEffectUpdateSpriteRow,
                                                      (WorkListCallback_t)func_801FC508, NULL);
    pRow->pSprite = pSprite;
    pSprite->flags_0xAC.flags |= 0x20;
    pRow->offset.vx = 0;
    pRow->offset.vy = 0;
    pRow->offset.vz = 0;
}
