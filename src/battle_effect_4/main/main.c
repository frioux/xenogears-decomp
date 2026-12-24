#include "common.h"

#include "psyq/libgte.h"
#include "psyq/libgpu.h"
#include "psyq/memory.h"
#include "system/animation.h"
#include "system/sprite.h"
#include "system/graphics.h"
#include "battle/state.h"
#include "battle/scene.h"
#include "battle/sprite_flags.h"
#include "battle_effect/sprite.h"
#include "battle_effect/effects.h"

// Copies of a sprite side by side, drifting with the step it would have moved by.
typedef struct {
    /* 0x00 */ WorkListEntry timerEntry;
    /* 0x1C */ WorkListEntry workEntry;
    /* 0x38 */ VECTOR offset; // 16.16
    /* 0x48 */ SpriteData *pSprite;
} BattleEffectSpriteRow; // Size: 0x4C

void BattleEffectDrawSpriteRow(WorkListEntry *pTask);
s32 BattleEffectGetFrameBounds(SpriteData *pSprite, s32 *pWidth, s32 *pHeight, BattleEffectBounds *pBounds);
void BattleEffectDrawSpriteQuads(SpriteFrameData *pQuads, s32 count, s32 x, s32 y, s32 otIndex, SpriteData *pSprite);

s32 BattleEffectGetFrameBounds(SpriteData *pSprite, s32 *pWidth, s32 *pHeight, BattleEffectBounds *pBounds) {
    SpriteFrameData *pQuad;
    s32 count;
    s32 i;
    s32 left;
    s32 top;
    s32 right;
    s32 bottom;
    s32 x;
    s32 y;
    s32 width;
    s32 height;

    pBounds->top = BATTLE_EFFECT_BOUNDS_EMPTY;
    pBounds->bottom = -BATTLE_EFFECT_BOUNDS_EMPTY;
    pBounds->left = BATTLE_EFFECT_BOUNDS_EMPTY;
    pBounds->right = -BATTLE_EFFECT_BOUNDS_EMPTY;
    count = pSprite->quadCount;
    pQuad = pSprite->pBase->pCurRenderFramesData;
    for (i = 0; i != count; i++, pQuad++) {
        x = pQuad->tileX;
        width = pQuad->width;
        height = pQuad->height;
        y = pQuad->tileY;
        top = y;
        left = x;
        bottom = y + height;
        right = x + width;
        if (left < pBounds->left) {
            pBounds->left = left;
        }
        if (top < pBounds->top) {
            pBounds->top = top;
        }
        if (pBounds->right < right) {
            pBounds->right = right;
        }
        if (pBounds->bottom < bottom) {
            pBounds->bottom = bottom;
        }
    }
    *pWidth = pBounds->right - pBounds->left;
    *pHeight = pBounds->bottom - pBounds->top;
    return count;
}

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

void BattleEffectDrawSpriteQuads(SpriteFrameData *pQuads, s32 count, s32 x, s32 y, s32 otIndex, SpriteData *pSprite) {
    SVECTOR corners[4];
    s32 sxy;
    s32 flag;
    POLY_FT4 *pPrim;
    s32 i;
    s16 left;
    s16 top;
    u8 width;
    u8 height;
    s16 u;
    s16 v;
    s16 uvWidth;
    s16 uvHeight;

    memset(corners, 0, sizeof(corners));
    if ((POLY_FT4 *)g_GfxCurWorkBuffer + count >= (POLY_FT4 *)g_GfxCurWorkBufferEnd) {
        return;
    }
    for (i = 0; i != count; i++) {
        pPrim = g_GfxCurWorkBuffer;
        g_GfxCurWorkBuffer = pPrim + 1;
        setlen(pPrim, 9);
        *(u32 *)&pPrim->r0 = pQuads->colorAndCode;
        pPrim->tpage = pQuads->texPage;
        pPrim->clut = pQuads->clutID;

        width = pQuads->width;
        height = pQuads->height;
        left = pQuads->tileX;
        top = pQuads->tileY;
        if (!pQuads->swapX) {
            corners[0].vx = left;
            corners[1].vx = width + left;
            corners[2].vx = width + left;
            corners[3].vx = left;
        } else {
            corners[0].vx = width + left;
            corners[1].vx = left;
            corners[2].vx = left;
            corners[3].vx = width + left;
        }
        if (!pQuads->swapY) {
            corners[0].vy = top;
            corners[1].vy = top;
            corners[2].vy = height + top;
            corners[3].vy = height + top;
        } else {
            corners[0].vy = height + top;
            corners[1].vy = height + top;
            corners[2].vy = top;
            corners[3].vy = top;
        }
        corners[0].vx += x;
        corners[1].vx += x;
        corners[2].vx += x;
        corners[3].vx += x;
        corners[0].vy += y;
        corners[1].vy += y;
        corners[2].vy += y;
        corners[3].vy += y;
        corners[0].vx <<= pSprite->coordShift;
        corners[1].vx <<= pSprite->coordShift;
        corners[2].vx <<= pSprite->coordShift;
        corners[3].vx <<= pSprite->coordShift;
        corners[0].vy <<= pSprite->coordShift;
        corners[1].vy <<= pSprite->coordShift;
        corners[2].vy <<= pSprite->coordShift;
        corners[3].vy <<= pSprite->coordShift;
        RotAverage4(&corners[0], &corners[1], &corners[2], &corners[3], (long *)&pPrim->x0, (long *)&pPrim->x1,
                    (long *)&pPrim->x3, (long *)&pPrim->x2, (long *)&sxy, (long *)&flag);

        u = pQuads->texX;
        v = pQuads->texY;
        uvWidth = pQuads->width - 1;
        uvHeight = pQuads->height - 1;
        setUV4(pPrim, u, v, u + uvWidth, v, u, v + uvHeight, u + uvWidth, v + uvHeight);
        addPrim(&g_GfxCurOT[otIndex], pPrim);
        pQuads++;
    }
}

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
            otIndex = BATTLE_OT_TAG_COUNT - 1;
        } else {
            otIndex = pSprite->otDepthOffset;
        }
        if ((u32)(otIndex - 1) >= BATTLE_OT_TAG_COUNT - 1) {
            return;
        }
    } else {
        if (pSprite->usesLinkedOtDepth) {
            // pLinked is never set: the draw this was copied from reads the
            // linked sprite through the same pointer as the rest.
            pLinked = pLinked->pLinkedSprite;
            otIndex = pLinked->otDepth;
        }
        if ((u32)(otIndex - 1) >= BATTLE_OT_TAG_COUNT - 1) {
            return;
        }
        SpriteLoadGteTransform(pSprite);
    }

    count = BattleEffectGetFrameBounds(pSprite, &width, &height, &bounds);
    pQuads = pSprite->pBase->pCurRenderFramesData;
    corner.vz = 0;
    corner.vy = bounds.top;
    y = pRow->offset.vy >> 16;
    x = pRow->offset.vx >> 16;
    for (;;) {
        corner.vx = bounds.left + x;
        RotTransPers(&corner, (long *)&screen, (long *)&sxy, (long *)&sxy);
        if (screen.vx > BATTLE_DISP_WIDTH) {
            break;
        }
        BattleEffectDrawSpriteQuads(pQuads, count, x, y, otIndex, pSprite);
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
        BattleEffectDrawSpriteQuads(pQuads, count, x, y, otIndex, pSprite);
        x -= width;
    }
}

void BattleEffectCreateSpriteRow(SpriteData *pSprite) {
    BattleEffectSpriteRow *pRow;

    pRow = (BattleEffectSpriteRow *)WorkListsAddTasks(sizeof(BattleEffectSpriteRow), pSprite->pAnimTask,
                                                      (WorkListCallback_t)BattleEffectUpdateSpriteRow,
                                                      (WorkListCallback_t)BattleEffectDrawSpriteRow, NULL);
    pRow->pSprite = pSprite;
    pSprite->flags_0xAC.flags |= BATTLE_SCRIPT_FLAG_AC_OWNS_WORK_ENTRIES;
    pRow->offset.vx = 0;
    pRow->offset.vy = 0;
    pRow->offset.vz = 0;
}
