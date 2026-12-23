#include "common.h"

#include "psyq/libgte.h"
#include "psyq/libgpu.h"
#include "psyq/memory.h"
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
u8 BattleEffectDrawSpriteQuads(SpriteFrameData *pQuads, s32 count, s32 x, s32 y, SpriteData *pSprite);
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

u8 BattleEffectDrawSpriteQuads(SpriteFrameData *pQuads, s32 count, s32 x, s32 y, SpriteData *pSprite) {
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
    s32 otIndex;
    s32 visible;

    visible = 0;
    memset(corners, 0, sizeof(corners));
    if ((POLY_FT4 *)g_GfxCurWorkBuffer + count >= (POLY_FT4 *)g_GfxCurWorkBufferEnd) {
        return;
    }
    for (i = 0; i != count; i++, pQuads++) {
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
        if (corners[1].vx < 0) {
            continue;
        }
        if (corners[0].vx < 0) {
            corners[0].vx = 0;
            corners[3].vx = 0;
        }
        otIndex = RotAverage4(&corners[0], &corners[1], &corners[2], &corners[3], (long *)&pPrim->x0, (long *)&pPrim->x1,
                    (long *)&pPrim->x3, (long *)&pPrim->x2, (long *)&sxy, (long *)&flag) >>
                  g_GfxOTDepthShift;
        otIndex += pSprite->otDepthOffset;
        if (flag & 0x8000 || (u32)(otIndex - 1) >= 0xFFF) {
            continue;
        }
        u = pQuads->texX;
        v = pQuads->texY;
        uvWidth = pQuads->width - 1;
        uvHeight = pQuads->height - 1;
        setUV4(pPrim, u, v, u + uvWidth, v, u, v + uvHeight, u + uvWidth, v + uvHeight);
        addPrim(&g_GfxCurOT[otIndex], pPrim);
        if (((u16)(pPrim->x0 - 1) < 319 && (u16)(pPrim->y0 - 1) < 223) ||
            ((u16)(pPrim->x1 - 1) < 319 && (u16)(pPrim->y1 - 1) < 223) ||
            ((u16)(pPrim->x2 - 1) < 319 && (u16)(pPrim->y2 - 1) < 223) ||
            ((u16)(pPrim->x3 - 1) < 319 && (u16)(pPrim->y3 - 1) < 223)) {
            visible++;
        }
    }
    return visible;
}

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
        BattleEffectDrawSpriteQuads(pQuads, count, x, 0, pSprite);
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
