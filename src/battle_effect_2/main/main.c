#include "common.h"

#include "system/animation.h"
#include "psyq/libgte.h"
#include "psyq/libgpu.h"
#include "system/sprite.h"
#include "system/graphics.h"
#include "battle/state.h"
#include "battle_effect/effects.h"

// The sprite is drawn in horizontal rows this tall, each shifted on its own.
#define BATTLE_EFFECT_WAVE_ROW_HEIGHT 4

// A sprite drawn in rows four lines high, each moved along x by a wave.
typedef struct {
    /* 0x00 */ WorkListEntry timerEntry;
    /* 0x1C */ WorkListEntry workEntry;
    /* 0x38 */ SpriteData *pSprite;
    /* 0x3C */ s32 amplitude;
    /* 0x40 */ s32 amplitudeStep;  // per row, 24.8
    /* 0x44 */ s32 rowAngle;       // the angle between rows, 24.8
    /* 0x48 */ s32 rowAngleStep;   // added to it per row
    /* 0x4C */ s32 angle;          // the first row's
    /* 0x50 */ s32 angleSpeed;     // added to it per frame
} BattleEffectWave; // Size: 0x54

void BattleEffectDrawWave(WorkListEntry *pTask);

void BattleEffectUpdateWave(WorkListEntry *pTask) {
    BattleEffectWave *pWave = pTask->pData;

    pWave->angle += pWave->angleSpeed;
}

void BattleEffectDrawWave(WorkListEntry *pTask) {
    SVECTOR corner;
    VECTOR translation;
    s32 sxy;
    s32 flag;
    BattleEffectWave *pWave;
    SpriteData *pSprite;
    SpriteData *pLinked;
    SpriteFrameData *pQuad;
    POLY_FT4 *pPrim;
    s32 otIndex;
    s32 angle;
    s32 rowAngle;
    s32 amplitude;
    s32 offset;
    s32 nextOffset;
    s32 row;
    s16 x;
    s16 y;
    s32 top;
    u8 u;
    u8 width;

    pWave = pTask->pData;
    pSprite = pWave->pSprite;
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

    angle = pWave->angle;
    offset = rcos(angle) * pWave->amplitude / ONE;
    pQuad = pSprite->pBase->pCurRenderFramesData;
    amplitude = pWave->amplitude << 8;
    rowAngle = pWave->rowAngle << 8;
    row = pQuad->tileY + pQuad->height - BATTLE_EFFECT_WAVE_ROW_HEIGHT;
    top = pQuad->tileY;
    u = pQuad->texX;
    width = pQuad->width;
    for (; top < row; row -= BATTLE_EFFECT_WAVE_ROW_HEIGHT) {
        nextOffset = rcos(angle) * (amplitude >> 8) / ONE;
        pPrim = g_GfxCurWorkBuffer;
        if (pPrim + 1 >= (POLY_FT4 *)g_GfxCurWorkBufferEnd) {
            return;
        }
        g_GfxCurWorkBuffer = pPrim + 1;
        setlen(pPrim, 9);
        *(u32 *)&pPrim->r0 = pQuad->colorAndCode;
        pPrim->tpage = pQuad->texPage;
        pPrim->clut = pQuad->clutID;

        x = pQuad->tileX;
        g_SpriteQuadCorners[0].vx = x + nextOffset;
        g_SpriteQuadCorners[1].vx = x + width + nextOffset;
        g_SpriteQuadCorners[2].vx = x + width + offset;
        g_SpriteQuadCorners[3].vx = x + offset;
        y = pQuad->tileY + pQuad->height + row;
        g_SpriteQuadCorners[0].vy = y;
        g_SpriteQuadCorners[1].vy = y;
        g_SpriteQuadCorners[2].vy = y + BATTLE_EFFECT_WAVE_ROW_HEIGHT;
        g_SpriteQuadCorners[3].vy = y + BATTLE_EFFECT_WAVE_ROW_HEIGHT;
        g_SpriteQuadCorners[0].vx <<= pSprite->coordShift;
        g_SpriteQuadCorners[1].vx <<= pSprite->coordShift;
        g_SpriteQuadCorners[2].vx <<= pSprite->coordShift;
        g_SpriteQuadCorners[3].vx <<= pSprite->coordShift;
        g_SpriteQuadCorners[0].vy <<= pSprite->coordShift;
        g_SpriteQuadCorners[1].vy <<= pSprite->coordShift;
        g_SpriteQuadCorners[2].vy <<= pSprite->coordShift;
        g_SpriteQuadCorners[3].vy <<= pSprite->coordShift;
        RotTransPers4(&g_SpriteQuadCorners[0], &g_SpriteQuadCorners[1], &g_SpriteQuadCorners[2],
                      &g_SpriteQuadCorners[3], (long *)&pPrim->x0, (long *)&pPrim->x1, (long *)&pPrim->x3,
                      (long *)&pPrim->x2, (long *)&sxy, (long *)&flag);

        pPrim->u0 = u;
        pPrim->v0 = pQuad->texY + pQuad->height + row;
        pPrim->u1 = u + width;
        pPrim->v1 = pQuad->texY + pQuad->height + row;
        pPrim->u2 = u;
        pPrim->v2 = pQuad->texY + pQuad->height + row + BATTLE_EFFECT_WAVE_ROW_HEIGHT;
        pPrim->u3 = u + width;
        pPrim->v3 = pQuad->texY + pQuad->height + row + BATTLE_EFFECT_WAVE_ROW_HEIGHT;
        offset = nextOffset;
        if (!(flag & 0x8000) && otIndex < BATTLE_OT_TAG_COUNT) {
            AddPrim(&g_GfxCurOT[otIndex], pPrim);
        }
        angle += rowAngle >> 8;
        rowAngle += pWave->rowAngleStep;
        amplitude += pWave->amplitudeStep;
    }
}

void BattleEffectCreateWave(SpriteData *pSprite, s32 angle, s32 amplitude, s32 amplitudeStep, s32 rowAngle, s32 rowAngleStep,
                   s32 angleSpeed) {
    BattleEffectWave *pWave;

    pWave = (BattleEffectWave *)WorkListsAddTasks(sizeof(BattleEffectWave), pSprite->pAnimTask,
                                                  (WorkListCallback_t)BattleEffectUpdateWave,
                                                  (WorkListCallback_t)BattleEffectDrawWave, NULL);
    pWave->pSprite = pSprite;
    pWave->amplitude = amplitude;
    pWave->amplitudeStep = amplitudeStep;
    pWave->rowAngle = rowAngle;
    pWave->rowAngleStep = rowAngleStep;
    pWave->angle = angle;
    pWave->angleSpeed = angleSpeed;
}
