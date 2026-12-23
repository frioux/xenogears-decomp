#include "common.h"

#include "psyq/libgte.h"
#include "system/animation.h"
#include "system/sprite.h"
#include "system/graphics.h"
#include "battle_effect/sprite.h"

// Copies of a sprite side by side, drifting with the step it would have moved by.
typedef struct {
    /* 0x00 */ WorkListEntry timerEntry;
    /* 0x1C */ WorkListEntry workEntry;
    /* 0x38 */ VECTOR offset; // 16.16
    /* 0x48 */ SpriteData *pSprite;
} BattleEffectSpriteRow; // Size: 0x4C

void BattleEffectDrawSpriteRow(WorkListEntry *pTask);
s32 func_801FC000(SpriteData *pSprite, s32 *pWidth, s32 *pHeight, BattleEffectBounds *pBounds);
void func_801FC168(SpriteFrameData *pQuads, s32 count, s32 x, s32 y, s32 otIndex, SpriteData *pSprite);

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

void BattleEffectDrawSpriteRow(WorkListEntry *pTask) {
    SVECTOR corner;
    VECTOR translation;
    DVECTOR screen;
    BattleEffectBounds bounds;
    s32 sxy;
    s32 flag;
    s32 width;
    s32 height;
    BattleEffectSpriteRow *pRow;
    SpriteData *pSprite;
    SpriteData *pLinked;
    SpriteFrameData *pQuads;
    s32 otIndex;
    s32 count;
    s32 x;
    s32 y;

    pRow = pTask->pData;
    pSprite = pRow->pSprite;
    corner.vx = pSprite->position.x >> 16;
    corner.vy = pSprite->position.y >> 16;
    corner.vz = pSprite->position.z >> 16;
    SetRotMatrix(&g_GfxBaseMatrix);
    SetTransMatrix(&g_GfxBaseMatrix);
    otIndex = (RotTransPers(&corner, (long *)&sxy, (long *)&sxy, (long *)&flag) >> g_GfxOTDepthShift) +
              pSprite->otDepthOffset;
    if (flag & 0x8000) {
        otIndex = 0;
    }
    pSprite->otDepth = otIndex;

    if (pSprite->ignoresBaseMatrix) {
        SpriteUpdateTransformMatrix(pSprite);
        translation.vx = pSprite->position.x >> 16;
        translation.vy = pSprite->position.y >> 16;
        translation.vz = pSprite->position.z >> 16;
        TransMatrix(&pSprite->pBase->transformMatrix, &translation);
        SetRotMatrix(&pSprite->pBase->transformMatrix);
        SetTransMatrix(&pSprite->pBase->transformMatrix);
        if (pSprite->drawnAtBack) {
            otIndex = 0xFFF;
        } else {
            otIndex = pSprite->otDepthOffset;
        }
        if ((u32)(otIndex - 1) >= 0xFFF) {
            return;
        }
    } else {
        if (pSprite->usesLinkedOtDepth) {
            // pLinked is never set: the draw this was copied from reads the
            // linked sprite through the same pointer as the rest.
            pLinked = pLinked->pLinkedSprite;
            otIndex = pLinked->otDepth;
        }
        if ((u32)(otIndex - 1) >= 0xFFF) {
            return;
        }
        SpriteLoadGteTransform(pSprite);
    }

    count = func_801FC000(pSprite, &width, &height, &bounds);
    pQuads = pSprite->pBase->pCurRenderFramesData;
    corner.vz = 0;
    corner.vy = bounds.top;
    y = pRow->offset.vy >> 16;
    x = pRow->offset.vx >> 16;
    for (;;) {
        corner.vx = bounds.left + x;
        RotTransPers(&corner, (long *)&screen, (long *)&sxy, (long *)&sxy);
        if (screen.vx > 0x140) {
            break;
        }
        func_801FC168(pQuads, count, x, y, otIndex, pSprite);
        x += width;
    }
    corner.vy = bounds.top;
    y = pRow->offset.vy >> 16;
    x = pRow->offset.vx >> 16;
    for (;;) {
        corner.vx = bounds.right + x;
        RotTransPers(&corner, (long *)&screen, (long *)&sxy, (long *)&sxy);
        if (screen.vx < 0) {
            break;
        }
        func_801FC168(pQuads, count, x, y, otIndex, pSprite);
        x -= width;
    }
}

void BattleEffectCreateSpriteRow(SpriteData *pSprite) {
    BattleEffectSpriteRow *pRow;

    pRow = (BattleEffectSpriteRow *)WorkListsAddTasks(sizeof(BattleEffectSpriteRow), pSprite->pAnimTask,
                                                      (WorkListCallback_t)BattleEffectUpdateSpriteRow,
                                                      (WorkListCallback_t)BattleEffectDrawSpriteRow, NULL);
    pRow->pSprite = pSprite;
    pSprite->flags_0xAC.flags |= 0x20;
    pRow->offset.vx = 0;
    pRow->offset.vy = 0;
    pRow->offset.vz = 0;
}
