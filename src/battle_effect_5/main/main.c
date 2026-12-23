#include "common.h"

#include "psyq/libgte.h"
#include "system/animation.h"
#include "system/sprite.h"
#include "system/graphics.h"
#include "battle_effect/sprite.h"

// Copies of a sprite side by side, scrolling at its move speed.
typedef struct {
    /* 0x00 */ WorkListEntry timerEntry;
    /* 0x1C */ WorkListEntry workEntry;
    /* 0x38 */ VECTOR offset;   // 16.16
    /* 0x48 */ VECTOR position; // where the sprite was
    /* 0x58 */ SpriteData *pSprite;
} BattleEffectSpriteScroll; // Size: 0x5C

void BattleEffectDrawSpriteScroll(WorkListEntry *pTask);
u8 func_801FC110(SpriteFrameData *pQuads, s32 count, s32 x, s32 y, SpriteData *pSprite);
s32 func_801FC000(SpriteData *pSprite, s32 *pWidth, s32 *pHeight, BattleEffectBounds *pBounds);

// Parked at 94.1% (ours 58 insns vs retail 59). Residual: retail loads tileY into v0 and copies it
// (move t0,v0), and shifts quadCount in place; ours reads it straight into t0. Tried: statement
// order of the four edges, local types, indexed quads.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle_effect_5/nonmatchings/main/main", func_801FC000);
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

void BattleEffectUpdateSpriteScroll(WorkListEntry *pTask) {
    BattleEffectSpriteScroll *pScroll = pTask->pData;

    pScroll->offset.vx -= pScroll->pSprite->moveSpeed;
}

INCLUDE_ASM("asm/battle_effect_5/nonmatchings/main/main", func_801FC110);

void BattleEffectDrawSpriteScroll(WorkListEntry *pTask) {
    SVECTOR corner;
    BattleEffectBounds bounds;
    MATRIX matrix;
    VECTOR translation;
    s32 width;
    s32 height;
    BattleEffectSpriteScroll *pScroll;
    SpriteData *pSprite;
    SpriteFrameData *pQuads;
    s32 count;
    s32 x;
    s32 i;

    pScroll = pTask->pData;
    pSprite = pScroll->pSprite;
    pSprite->position.x = pScroll->position.vx;
    pSprite->position.y = pScroll->position.vy;
    pSprite->position.z = pScroll->position.vz;
    count = func_801FC000(pSprite, &width, &height, &bounds);
    SpriteUpdateTransformMatrix(pSprite);
    translation.vx = ((s16 *)&pSprite->position.x)[1];
    translation.vy = ((s16 *)&pSprite->position.y)[1];
    translation.vz = ((s16 *)&pSprite->position.z)[1];
    TransMatrix(&pSprite->pBase->transformMatrix, &translation);
    CompMatrix(&g_GfxBaseMatrix, &pSprite->pBase->transformMatrix, &matrix);
    SetRotMatrix(&matrix);
    SetTransMatrix(&matrix);
    x = ((s16 *)&pScroll->offset.vx)[1] % width - width;
    pQuads = pSprite->pBase->pCurRenderFramesData;
    for (i = 0; i != 16; i++) {
        func_801FC110(pQuads, count, x, 0, pSprite);
        x += width;
    }
}

void BattleEffectCreateSpriteScroll(SpriteData *pSprite) {
    BattleEffectSpriteScroll *pScroll;

    pScroll = (BattleEffectSpriteScroll *)WorkListsAddTasks(sizeof(BattleEffectSpriteScroll), pSprite->pAnimTask,
                                                            (WorkListCallback_t)BattleEffectUpdateSpriteScroll,
                                                            (WorkListCallback_t)BattleEffectDrawSpriteScroll, NULL);
    pScroll->pSprite = pSprite;
    pSprite->flags_0xAC.flags |= 0x20;
    pScroll->offset.vx = 0;
    pScroll->offset.vy = 0;
    pScroll->offset.vz = 0;
    pScroll->position.vx = pSprite->position.x;
    pScroll->position.vy = pSprite->position.y;
    pScroll->position.vz = pSprite->position.z;
}
