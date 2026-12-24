#include "common.h"
#include "battle/actor.h"
#include "psyq/libgpu.h"
#include "psyq/libgte.h"
#include "psyq/inline_c.h"
#include "system/graphics.h"
#include "system/temp_stack.h"
#include "battle/model.h"
#include "system/memory.h"

#define BATTLE_TWEEN_STEP_MAX 7
#define BATTLE_PART_NO_JOINT 0xFFFF
// From this mode on the region is rendered through its rows (BattleFadeColorMatrix and
// BattleBlendColorMatrix); the modes below it keep the pixel buffer as the image.
#define BATTLE_IMAGE_MODE_ROW_BASED 4
// Top of the interpolation level the BattleOffsetBy* helpers walk and BattleScale/BlendImageRegion
// scale by: GfxFadePalette clamps the level it is handed here.
#define BATTLE_INTERPOLATE_FRAME_MAX 32


// Some declarations here name an object by this unit's own view type, where the definition has another.
// LibGearTextureAnimation.mode: fade or blend, of VRAM pixels or of colour matrix rows.
#define BATTLE_TEXANIM_MODE_FADE_PALETTE 0
#define BATTLE_TEXANIM_MODE_BLEND_PALETTE 1
#define BATTLE_TEXANIM_MODE_FADE_MATRIX 4
#define BATTLE_TEXANIM_MODE_BLEND_MATRIX 5
// Its flags: the low two nibbles say how the source and start buffers are filled, the bits
// above which buffers to allocate.
#define BATTLE_TEXANIM_FILL_COPY 1
#define BATTLE_TEXANIM_FILL_FLAT 2
#define BATTLE_TEXANIM_RESULT_PIXELS 0x100
#define BATTLE_TEXANIM_START_PIXELS 0x200
#define BATTLE_TEXANIM_SOURCE_PIXELS 0x400
#define BATTLE_TEXANIM_NO_START_MASK 0xFD0F  // fades have no start buffer
#define BATTLE_TEXANIM_NO_RESULT_MASK 0xFEFF // the matrix modes have no result buffer
#define BATTLE_TEXANIM_NO_FRAME 0xFFFF

extern s16 g_BattleCircleCount;
extern u16 *g_BattleCircles;
extern s32 g_BattleStageSkeleton;
extern LineScroll g_BattleLineScrolls[];

extern BattleActor *g_BattleStageActor;
extern void *g_BattleStageMesh; // the stage mesh BattleDrawStageModel draws

// One row of the colour matrix LibGearTextureAnimation.pRows points at.
typedef struct {
    /* 0x0 */ s16 pixels[3];
} BattleTexelRow; // Size: 0x6

s32 BattleAllocTrailQuad(LibGearTrailPool *pPool, s16 semiTrans) {
    LibGearTrailQuad *pSpr;
    s16 index;

    index = pPool->curIndex;
    if (index < pPool->capacity) {
        pSpr = &pPool->pQuads[index];
        if (pSpr->age == -1) {
            pPool->curIndex = index + 1;
            while (pPool->curIndex < pPool->capacity) {
                LibGearTrailQuad *pNext = &pPool->pQuads[pPool->curIndex];

                if (pNext->age == -1) {
                    break;
                }
                pPool->curIndex++;
            }
            SetSemiTrans(&pSpr->polys[0], semiTrans);
            SetSemiTrans(&pSpr->polys[1], semiTrans);
            return (s32)pSpr;
        }
    }
    return (s32)&pPool->pQuads[pPool->capacity];
}

s32 BattleFreeTrailQuad(LibGearTrailPool *pPool, LibGearTrailQuad *pEnd) {
    s32 count = ((mem_addr)pEnd - (mem_addr)pPool->pQuads) / sizeof(LibGearTrailQuad);

    if (pPool->curIndex >= count) {
        pPool->curIndex = count;
    }
    pEnd->age = -1;
    return count;
}

void BattleRenderTrailQuads(LibGearTrailPool *pBuffer, MATRIX *pMatrix, s32 step, u_long *pOt, s32 packet) {
    LibGearTrailQuad *pSpr;
    long otz;
    s32 i;

    SetRotMatrix(pMatrix);
    SetTransMatrix(pMatrix);

    pSpr = pBuffer->pQuads;
    for (i = 0; i < pBuffer->capacity; i++, pSpr++) {
        if (pSpr->age == -1) {
            continue;
        }
        if (pSpr->age >= pSpr->lifetime) {
            BattleFreeTrailQuad(pBuffer, pSpr);
            continue;
        }

        pSpr->polys[packet].r0 = pSpr->red >> 6;
        pSpr->polys[packet].g0 = pSpr->green >> 6;
        pSpr->polys[packet].b0 = pSpr->blue >> 6;

        if (pSpr->is3D == 0) {
            setXY4(&pSpr->polys[packet], pSpr->x0, pSpr->y0, pSpr->x1, pSpr->y1, pSpr->x2, pSpr->y2,
                   pSpr->x3, pSpr->y3);
            addPrim(pOt, &pSpr->polys[packet]);
        } else {
            gte_ldv3((SVECTOR *)&pSpr->x0, (SVECTOR *)&pSpr->x1, (SVECTOR *)&pSpr->x2);
            gte_rtpt();
            gte_stsxy3((long *)&pSpr->polys[packet].x0, (long *)&pSpr->polys[packet].x1,
                       (long *)&pSpr->polys[packet].x2);
            gte_stszotz(&otz);
            otz >>= g_GfxOTDepthShift;

            gte_ldv0((SVECTOR *)&pSpr->x3);
            gte_rtps();
            gte_stsxy((long *)&pSpr->polys[packet].x3);

            addPrim(&pOt[otz], &pSpr->polys[packet]);
        }

        pSpr->age += step;
        pSpr->red -= pSpr->redDelta * step;
        pSpr->green -= pSpr->greenDelta * step;
        pSpr->blue -= pSpr->blueDelta * step;
    }
}
s32 BattleInitializeTrail(LibGearTrail *pTrail, LibGearTrailPool *pPool, s16 spriteIndex, s32 project3D, s16 numFrames,
                  u16 lifetime, u8 startRed, u8 startGreen, u8 startBlue, u8 endRed, u8 endGreen, u8 endBlue,
                  s16 startVx, s16 startVy, s16 startVz, s16 endVx, s16 endVy, s16 endVz, u16 semiTrans) {
    if (pTrail != 0) {
        pTrail->isSemiTrans = semiTrans;
        pTrail->age = -1;
        pTrail->jointIndex = spriteIndex;
        pTrail->is3D = project3D;
        pTrail->pQuadPool = pPool;
        pTrail->sourceA.vx = startVx;
        pTrail->sourceA.vy = startVy;
        pTrail->sourceA.vz = startVz;
        pTrail->sourceB.vx = endVx;
        pTrail->sourceB.vy = endVy;
        pTrail->sourceB.vz = endVz;
        pTrail->slot = 0;
        if (numFrames < BATTLE_TWEEN_STEP_MAX) {
            pTrail->numFrames = numFrames;
        } else {
            pTrail->numFrames = BATTLE_TWEEN_STEP_MAX;
        }
        pTrail->red = startRed * 64;
        pTrail->green = startGreen * 64;
        pTrail->blue = startBlue * 64;
        pTrail->redDelta = (pTrail->red - endRed * 64) / (s16)lifetime;
        pTrail->greenDelta = (pTrail->green - endGreen * 64) / (s16)lifetime;
        pTrail->blueDelta = (pTrail->blue - endBlue * 64) / (s16)lifetime;
        pTrail->lifetime = lifetime;
        pTrail->pQuad = 0;
        return 0;
    }
}
void BattleStopSpriteTrail(s16 *pSpriteIndex, s32 quadIndex) {
    *pSpriteIndex = -1;
}
s16 BattleInterpolateSine(s16 angle, s16 divisor, s16 base) {
    return base + (rsin(angle) + 0x1000) / divisor;
}
s16 BattleInterpolateRise(s16 angle, s16 divisor, s16 base) {
    s16 value = base + angle / divisor;

    if (value > BATTLE_INTERPOLATE_FRAME_MAX) {
        return -1;
    }
    return value;
}
/* byte-exact under maspsx --expand-div; the Default preset does not pass it, so
   the div-by-zero trap sequence is missing from our object (99.41% otherwise).
s16 BattleInterpolateRise(s16 angle, s16 divisor, s16 base) {
    s16 result = base + angle / divisor;

    if (result >= 0x21) {
        return -1;
    }
    return result;
}
*/
s16 BattleInterpolateFall(s16 angle, s16 divisor, s16 base) {
    return base - angle / divisor;
}
s16 BattleInterpolateFallClamped(s16 angle, s16 divisor, s16 base) {
    s16 value = BATTLE_INTERPOLATE_FRAME_MAX - angle / divisor;

    if (value < base) {
        value = base;
    }
    return value;
}

// Sets up an animated image: picks which of the three pixel buffers it needs from flags, fills them
// from VRAM, from pRows or with a flat colour, and stores the interpolation parameters.
LibGearTextureAnimation *BattleInitializeTextureAnimation(LibGearTextureAnimation *pImage, void *pTarget, u16 mode, u32 flags,
                                 s16 (*pRows)[3], s16 x0, s16 y0, s16 colour0,
                                 s16 x1, s16 y1, s16 colour1, s16 x, s16 y, u32 requestedWidth,
                                 u32 requestedHeight, s16 angleStep, s16 divisor, s16 offset,
                                 s16 (*pInterpolate)(u16 angle, s16 divisor, s16 offset)) {
    RECT rect;
    u16 modeSel = mode;
    u16 w = requestedWidth;
    u16 h = requestedHeight;
    u16 colour;
    u16 fill;
    u16 mask = flags;
    int half;
    int row;
    int col;

    if (pImage->isLoaded != 0) {
        return NULL;
    }

    HeapChangeCurrentUser(4, 0);

    pImage->isLoaded = 1;
    pImage->mode = modeSel;
    pImage->isDirty = 0;
    pImage->pTarget = pTarget;
    pImage->angle = 0;
    pImage->prevFrame = BATTLE_TEXANIM_NO_FRAME;
    pImage->angleStep = angleStep;
    pImage->divisor = divisor;
    pImage->offset = offset;
    pImage->pInterpolate = pInterpolate;
    pImage->pRows = (s16 *)pRows;

    if ((mode & 1) == 0) {
        mask = flags & BATTLE_TEXANIM_NO_START_MASK;
    }
    if (mode & 4) {
        mask &= BATTLE_TEXANIM_NO_RESULT_MASK;
    }
    if ((s16)requestedWidth == 0) {
        w = 0x100;
    }
    if ((s16)requestedHeight == 0) {
        h = 0x100;
    }

    switch (modeSel) {
        case BATTLE_TEXANIM_MODE_FADE_PALETTE:
        case BATTLE_TEXANIM_MODE_BLEND_PALETTE:
            half = ((s16)w + 1) / 2;
            w = half * 2;
            pImage->rect.x = x;
            pImage->rect.y = y;
            pImage->rect.w = w;
            pImage->rect.h = h;
            pImage->pixelCount = w * h;
            if (mask & BATTLE_TEXANIM_RESULT_PIXELS) {
                pImage->pResultPixels = HeapAlloc((s16)w * (s16)h * 2, 0);
            }
            if (mask & BATTLE_TEXANIM_START_PIXELS) {
                pImage->pStartPixels = HeapAlloc((s16)w * (s16)h * 2, 0);
            }
            if (mask & BATTLE_TEXANIM_SOURCE_PIXELS) {
                pImage->pPixels = HeapAlloc((s16)w * (s16)h * 2, 0);
            }
            switch (mask & 0xF) {
                case BATTLE_TEXANIM_FILL_COPY:
                    rect.x = x0;
                    rect.y = y0;
                    rect.w = w;
                    rect.h = h;
                    StoreImage(&rect, pImage->pPixels);
                    DrawSync(0);
                    break;
                case BATTLE_TEXANIM_FILL_FLAT:
                    fill = (((colour0 & 0x3F) << 10) + ((y0 & 0x1F) << 5)) | (x0 & 0x1F);
                    for (row = 0; row < (s16)w * (s16)h; row++) {
                        pImage->pPixels[row] = fill;
                    }
                    break;
            }
            switch ((mask >> 4) & 0xF) {
                case BATTLE_TEXANIM_FILL_COPY:
                    rect.x = x1;
                    rect.y = y1;
                    rect.w = w;
                    rect.h = h;
                    StoreImage(&rect, pImage->pStartPixels);
                    DrawSync(0);
                    break;
                case BATTLE_TEXANIM_FILL_FLAT:
                    fill = (((colour1 & 0x3F) << 10) + ((y1 & 0x1F) << 5)) | (x1 & 0x1F);
                    for (row = 0; row < (s16)w * (s16)h; row++) {
                        pImage->pStartPixels[row] = fill;
                    }
                    break;
            }
            break;
        case BATTLE_TEXANIM_MODE_FADE_MATRIX:
        case BATTLE_TEXANIM_MODE_BLEND_MATRIX:
            pImage->rect.x = x;
            pImage->rect.y = y;
            pImage->rect.w = w;
            pImage->rect.h = h;
            pImage->pixelCount = w * h;
            if (mask & BATTLE_TEXANIM_RESULT_PIXELS) {
                pImage->pResultPixels = HeapAlloc((s16)w * (s16)h * 2, 0);
            }
            if (mask & BATTLE_TEXANIM_START_PIXELS) {
                pImage->pStartPixels = HeapAlloc((s16)w * (s16)h * 2, 0);
            }
            if (mask & BATTLE_TEXANIM_SOURCE_PIXELS) {
                pImage->pPixels = HeapAlloc((s16)w * (s16)h * 2, 0);
            }
            switch (mask & 0xF) {
                case BATTLE_TEXANIM_FILL_COPY:
                    for (row = 0; row < (s16)h; row++) {
                        for (col = 0; col < (s16)w; col++) {
                            pImage->pPixels[row * (s16)w + col] = pRows[(s16)y0 + row][(s16)x0 + col];
                        }
                    }
                    break;
                case BATTLE_TEXANIM_FILL_FLAT:
                    for (row = 0; row < (s16)h; row++) {
                        for (col = 0; col < (s16)w; col++) {
                            switch (((s16)y + row) % 3) {
                                case 0:
                                    colour = x0;
                                    break;
                                case 1:
                                    colour = y0;
                                    break;
                                case 2:
                                    colour = colour0;
                                    break;
                            }
                            pImage->pPixels[row * (s16)w + col] = colour;
                        }
                    }
                    break;
            }
            switch ((mask >> 4) & 0xF) {
                case BATTLE_TEXANIM_FILL_COPY:
                    for (row = 0; row < (s16)h; row++) {
                        for (col = 0; col < (s16)w; col++) {
                            pImage->pStartPixels[row * (s16)w + col] = pRows[(s16)y1 + row][(s16)x1 + col];
                        }
                    }
                    break;
                case BATTLE_TEXANIM_FILL_FLAT:
                    for (row = 0; row < (s16)h; row++) {
                        for (col = 0; col < (s16)w; col++) {
                            switch (((s16)y + row) % 3) {
                                case 0:
                                    colour = x1;
                                    break;
                                case 1:
                                    colour = y1;
                                    break;
                                case 2:
                                    colour = colour1;
                                    break;
                            }
                            pImage->pStartPixels[row * (s16)w + col] = colour;
                        }
                    }
                    break;
            }
            break;
    }

    return pImage;
}


// Advances an animated image and redraws it when the interpolated frame changed, then copies the
// part of it that overlaps pTarget into that image's pixels. Returns the frame, -1 when unused.
s32 BattleUpdateTextureAnimation(LibGearTextureAnimation *pImage, s32 frameStep) {
    LibGearTextureAnimation *pTarget;
    RECT srcRect;
    RECT dstRect;
    s16 frame;
    s16 pixelCount;
    s32 result;
    int x;
    int y;
    u16 *pDstBase;
    u16 *pSrcBase;

    if (pImage->isLoaded == 0) {
        return -1;
    }

    pImage->angle += pImage->angleStep * (frameStep + 1);
    frame = pImage->pInterpolate(pImage->angle, pImage->divisor, pImage->offset);
    if (frame < 0) {
        BattleFreeTextureAnimation(pImage);
        return frame;
    }

    result = pImage->prevFrame;
    if (frame != result) {
        pImage->prevFrame = frame;

        switch (pImage->mode) {
        case BATTLE_TEXANIM_MODE_FADE_PALETTE:
            GfxFadePalette(pImage->pixelCount, frame, pImage->pResultPixels, pImage->pPixels);
            if (pImage->pTarget == 0) {
                LoadImage(&pImage->rect, pImage->pResultPixels);
            }
            break;
        case BATTLE_TEXANIM_MODE_BLEND_PALETTE:
            pixelCount = pImage->pixelCount;
            GfxBlendPalette(pixelCount, frame, pImage->pResultPixels, pImage->pStartPixels, pImage->pPixels);
            if (pImage->pTarget == 0) {
                LoadImage(&pImage->rect, pImage->pResultPixels);
            }
            break;
        case BATTLE_TEXANIM_MODE_FADE_MATRIX:
            BattleFadeColorMatrix(pImage, frame);
            break;
        case BATTLE_TEXANIM_MODE_BLEND_MATRIX:
            BattleBlendColorMatrix(pImage, frame);
            break;
        }

        pTarget = pImage->pTarget;
        if (pTarget == 0) {
            return frame;
        }
        if (pTarget->isLoaded == 0) {
            return frame;
        }

        // Clip the copy to the overlap of the two regions
        if (pTarget->rect.x < pImage->rect.x) {
            dstRect.x = pImage->rect.x - pTarget->rect.x;
            srcRect.x = 0;
            dstRect.w = pTarget->rect.x + pTarget->rect.w - pImage->rect.x;
        } else {
            dstRect.x = 0;
            srcRect.x = pTarget->rect.x - pImage->rect.x;
            dstRect.w = pImage->rect.x + pImage->rect.w - pTarget->rect.x;
        }
        if (pTarget->rect.y < pImage->rect.y) {
            dstRect.y = pImage->rect.y - pTarget->rect.y;
            srcRect.y = 0;
            dstRect.h = pTarget->rect.y + pTarget->rect.h - pImage->rect.y;
        } else {
            dstRect.y = 0;
            srcRect.y = pTarget->rect.y - pImage->rect.y;
            dstRect.h = pImage->rect.y + pImage->rect.h - pTarget->rect.y;
        }

        if (dstRect.w > 0 && dstRect.h > 0) {
            pTarget->isDirty = 1;
            pDstBase = pTarget->pPixels;
            if (pTarget->mode < BATTLE_TEXANIM_MODE_FADE_MATRIX) {
                pSrcBase = pImage->pResultPixels;
                for (y = 0; y < dstRect.h; y++) {
                    for (x = 0; x < dstRect.w; x++) {
                        (pDstBase + dstRect.x + x)[(dstRect.y + y) * pTarget->rect.w] =
                            (pSrcBase + srcRect.x + x)[(srcRect.y + y) * pImage->rect.w];
                    }
                }
            } else {
                for (y = 0; y < dstRect.h; y++) {
                    for (x = 0; x < dstRect.w; x++) {
                        (pDstBase + dstRect.x + x)[(dstRect.y + y) * pTarget->rect.w] =
                            ((BattleTexelRow *)pImage->pRows)[srcRect.y + y].pixels[srcRect.x + x];
                    }
                }
            }
        }

        result = frame;
    }

    return result;
}

void BattleFreeTextureAnimation(LibGearTextureAnimation *pImage) {
    if (pImage->isLoaded != 0) {
        if (pImage->pPixels != 0) {
            if (pImage->mode < BATTLE_IMAGE_MODE_ROW_BASED) {
                LoadImage(&pImage->rect, pImage->pPixels);
            }
            HeapFree(pImage->pPixels);
            pImage->pPixels = 0;
        }
        if (pImage->pStartPixels != 0) {
            HeapFree(pImage->pStartPixels);
            pImage->pStartPixels = 0;
        }
        if (pImage->pResultPixels != 0) {
            HeapFree(pImage->pResultPixels);
            pImage->pResultPixels = 0;
        }
        pImage->isLoaded = 0;
    }
}
void BattleFadeColorMatrix(LibGearTextureAnimation *pImage, s16 scale) {
    s32 i;
    s32 j;
    u16 *pSrc = pImage->pPixels;

    for (i = 0; i < pImage->rect.h; i++) {
        for (j = 0; j < pImage->rect.w; j++) {
            s16 *pRow = &pImage->pRows[(pImage->rect.y + i) * 3];

            pRow[pImage->rect.x + j] = *pSrc * scale / BATTLE_INTERPOLATE_FRAME_MAX;
            pSrc++;
        }
    }
}
void BattleBlendColorMatrix(LibGearTextureAnimation *pImage, s16 scale) {
    s32 i;
    s32 j;
    u16 *pSrc1 = pImage->pPixels;
    u16 *pSrc2 = pImage->pStartPixels;

    for (i = 0; i < pImage->rect.h; i++) {
        for (j = 0; j < pImage->rect.w; j++) {
            s16 *pRow = &pImage->pRows[(pImage->rect.y + i) * 3];

            pRow[pImage->rect.x + j] = *pSrc2 + (*pSrc1 - *pSrc2) * scale / BATTLE_INTERPOLATE_FRAME_MAX;
            pSrc1++;
            pSrc2++;
        }
    }
}

void BattleTransformLights(BattleActor **ppActors) {
    u16 *pZ;
    u16 *pY;
    u16 *pX;
    void *pMatrix;
    s32 k;

    pMatrix = PSX_SCRATCH;
    pZ = &g_BattleLights[0].z;
    pY = pZ - 1;
    pX = pZ - 2;
    k = 0;
    do {
        if (g_BattleLights[k].strength != 0) {
            s16 index = g_BattleLights[k].actorSlot;
            BattleActor *pActor;

            if (index >= 0 && (pActor = ppActors[index]) != 0) {
                BattleSprite *pSprites = pActor->pSprites;
                BattleSprite *pJoint = &pSprites[g_BattleLights[k].jointIndex + 1];
                s32 vec[4];

                CompMatrix(&pSprites->localTransform, &pJoint->globalTransform, pMatrix);
                SetRotMatrix(pMatrix);
                SetTransMatrix(pMatrix);
                gte_ldv0(&g_BattleLights[k].offset);
                gte_mvmva(1, 0, 0, 0, 0);
                gte_stlvnl(vec);
                *pX = *(u16 *)&vec[0];
                *pY = *(u16 *)&vec[1];
                *pZ = *(u16 *)&vec[2];
            } else {
                *pX = g_BattleLights[k].offset.vx;
                *pY = g_BattleLights[k].offset.vy;
                *pZ = g_BattleLights[k].offset.vz;
            }
        }
        pZ += 10;
        pY += 10;
        pX += 10;
        k++;
    } while ((s32)pZ < (s32)&g_BattleLights[BATTLE_LIGHT_COUNT].z);
}
// Draws the battle scene: advances the texture animations, rebuilds the colour
// tint on the scratchpad stack, then draws the stage parts and ground layers.
void BattleDrawScene(MATRIX *pMatrix, MATRIX *pLight, s32 unused, u_long *pOt, s32 packetIndex,
                   SVECTOR *pEye, SVECTOR *pLookAt, s32 otIndex) {
    BattleActor *pList;
    LibGearTextureAnimation *pImage;
    s32 i;

    if (pLight != NULL) {
        SetLightMatrix(pLight);
    }
    pList = g_BattleStageActor;
    pImage = pList->pTextures;
    for (i = 0; i < g_BattleStageActor->numTextures; i++, pImage++) {
        BattleUpdateTextureAnimation(pImage, g_BattleActorStepIncrement);
    }
    SetTempStack(SCRATCH_STACK_TOP);
    BattleApplyStageColorTints();
    ResetTempStack();
    for (i = 0; i < 2; i++) {
        GfxLineScrollUpdate(&g_BattleLineScrolls[i]);
    }
    if (g_BattleStageSkeleton != 0) {
        BattleDrawStageModel(g_BattleStageMesh, (BattleSprite *)g_BattleStageSkeleton, pMatrix,
                      (s32)pLight, unused, pOt, packetIndex, otIndex);
    }
    for (i = 0; i < 2; i++) {
        GfxProjectQuadBanks(g_BattleStageQuadBanks[i], pEye, pLookAt, pMatrix, pOt + otIndex - 1,
                            packetIndex);
    }
    BattleDrawScrollingBackdrop(g_BattleBackdropData, pEye, pLookAt, pMatrix, pOt + otIndex - 1, packetIndex);
}
void BattleFreeSceneResources(void) {
    s32 i;

    BattleFreeActor(BATTLE_EXTRA_ACTOR_SLOT);
    g_BattleStageSkeleton = 0;
    i = 0;
    if (g_BattleStageData != 0) {
        HeapFree(g_BattleStageData);
    }
    g_BattleStageData = 0;
    for (; i < 2;) {
        if (g_BattleStageQuadBanks[i] != 0) {
            HeapFreeIfNotNull(g_BattleStageQuadBanks[i]);
        }
        g_BattleStageQuadBanks[i++] = 0;
    }
    i = 0;
    if (g_BattleBackdropData != 0) {
        HeapFree(g_BattleBackdropData);
    }
    g_BattleBackdropData = 0;
    for (; i < 2; i++) {
        GfxLineScrollFree(&g_BattleLineScrolls[i]);
    }
}
void BattleDrawStageModel(ModelMesh *pMesh, BattleSprite *pSkeleton, MATRIX *pMatrix,
                   s32 unusedLight, s32 unused, u_long *pOt, s32 packetIndex, s32 otIndex) {
    MATRIX *pMat = (MATRIX *)((u8 *)PSX_SCRATCH + 0x40);
    s32 oldShift;
    u_int numChildren;
    u_int i;
    s32 flags;
    u_int drawModeMinusOne;

    oldShift = g_GfxOTDepthShift;
    numChildren = pSkeleton->count - 1;
    pSkeleton++;
    for (i = 0; i < numChildren; i++, pSkeleton++) {
        if (pSkeleton->jointIndex != BATTLE_PART_NO_JOINT && pSkeleton->isVisible != 0) {
            CompMatrix(pMatrix, &pSkeleton->globalTransform, pMat);
            // the draw mode - 1 modulo 2^16, so modes 0 and 1 both land below 2
            drawModeMinusOne = (u16)pSkeleton->scale.pad + 0xFFFF;
            if ((u16)drawModeMinusOne < 2) {
                pMat->m[0][0] = 0x1000;
                pMat->m[0][2] = 0;
                pMat->m[1][0] = 0;
                pMat->m[1][2] = 0;
                pMat->m[2][0] = 0;
                pMat->m[2][2] = 0x1000;
                if ((s16)pSkeleton->scale.pad == BATTLE_JOINT_DRAW_UPRIGHT) {
                    pMat->m[0][1] = pMatrix->m[0][1];
                    pMat->m[1][1] = pMatrix->m[1][1];
                    pMat->m[2][1] = pMatrix->m[2][1];
                } else {
                    pMat->m[0][1] = 0;
                    pMat->m[1][1] = 0x1000;
                    pMat->m[2][1] = 0;
                }
            }
            SetRotMatrix(pMat);
            SetTransMatrix(pMat);
            switch ((s16)pSkeleton->scale.pad) {
            case 4:
                flags = 2;
                break;
            case 5:
                flags = 3;
                break;
            case 6:
                flags = 4;
                break;
            case 7:
                flags = 5;
                break;
            default:
                flags = 0;
                break;
            }
            if ((s16)pSkeleton->scale.pad == 0) {
                void *pPart = pMesh->pParts[pSkeleton->jointIndex];

                g_GfxOTDepthShift = 0x10;
                ModelRenderPacket(pPart, (&pSkeleton->pModelPacketBuffer)[packetIndex], pOt + otIndex - 1,
                                  flags);
            } else {
                g_GfxOTDepthShift = oldShift;
                ModelRenderPacket(pMesh->pParts[pSkeleton->jointIndex],
                                  (&pSkeleton->pModelPacketBuffer)[packetIndex], pOt, flags);
            }
        }
    }
    g_GfxOTDepthShift = oldShift;
}
s32 BattlePushTargetOutOfCircles(u16 *pPos, s16 *pTarget) {
    s32 result = 0;
    u16 *pSrc = g_BattleCircles;
    s32 i;

    for (i = 0; i < g_BattleCircleCount; i++) {
        s32 dx = *pSrc++ - pPos[0];
        s32 dz = *pSrc++ - pPos[2];
        s16 limit = *pSrc++;
        s32 offsetX = pTarget[0] - (s16)dx;
        s32 offsetZ = pTarget[2] - (s16)dz;
        s32 dist = SquareRoot0(offsetX * offsetX + offsetZ * offsetZ) + 1;

        if (dist < limit) {
            pTarget[0] = dx + offsetX * limit / dist;
            pTarget[2] = dz + offsetZ * limit / dist;
            result = 1;
            break;
        }
    }
    return result;
}
void BattlePushActorOutOfCircles(void *actor) {
    s16 x;
    s16 z;
    s16 radius;
    u16 *pSrc = g_BattleCircles;
    s32 i;

    for (i = 0; i < g_BattleCircleCount; i++) {
        x = *pSrc++;
        z = *pSrc++;
        radius = *pSrc++;
        BattlePushActorOutOfCircle((s32)actor, x, z, BattleGetActorRadius((s32)actor) + radius);
    }
}

void BattleDrawScrollingBackdrop(BattleBackdrop *pArg, SVECTOR *pEye, SVECTOR *pLookAt, MATRIX *pMatrix,
                   u_long *pOt, s32 index) {
    u_long unusedFrame[2];
    MATRIX rotGrid;
    MATRIX rotFlat;
    SVECTOR rot;
    VECTOR vec;
    DVECTOR cornerSxy;
    DVECTOR faceSxy;
    VECTOR dir;
    SVECTOR corner;
    SVECTOR normal;
    s32 nclip;
    SVECTOR *pVert;
    s32 n;
    s32 angle;
    s32 zoom;
    s32 row;
    s32 col;
    s16 uOffset;
    s16 vOffset;
    s16 halfPeriod;
    s16 uBase;
    s16 vBase;

    if (pArg == 0) {
        return;
    }

    addPrim(pOt, &pArg->otPrims[index + 2]);

    dir.vx = pLookAt->vx - pEye->vx;
    dir.vy = 0;
    dir.vz = pLookAt->vz - pEye->vz;
    VectorNormalS(&dir, &normal);

    corner.vx = normal.vx * pArg->faceScale / 0x1000 + pLookAt->vx;
    corner.vy = pArg->topY;
    corner.vz = normal.vz * pArg->faceScale / 0x1000 + pLookAt->vz;
    SetRotMatrix(pMatrix);
    SetTransMatrix(pMatrix);
    gte_ldv0(&corner);
    gte_rtps();
    gte_stsxy(&cornerSxy);
    cornerSxy.vx = cornerSxy.vy;
    if (cornerSxy.vy >= 0xF1) {
        cornerSxy.vy = 0xF0;
    }

    corner.vx = (normal.vx * pArg->faceScale / 0x1000) * pArg->nearScale / 256 + pLookAt->vx;
    corner.vy = pArg->topY * pArg->nearScale / 256;
    corner.vz = (normal.vz * pArg->faceScale / 0x1000) * pArg->nearScale / 256 + pLookAt->vz;
    gte_ldv0(&corner);
    gte_rtps();
    gte_stsxy(&faceSxy);
    if (faceSxy.vy >= 0) {
        if (cornerSxy.vy < 0xF0) {
            pArg->gradQuads[index + 2].y0 = cornerSxy.vy;
            pArg->gradQuads[index + 2].y1 = cornerSxy.vy;
            pArg->gradQuads[index + 2].y2 = faceSxy.vy;
            pArg->gradQuads[index + 2].y3 = faceSxy.vy;
            addPrim(pOt, &pArg->gradQuads[index + 2]);
        }
    }
    if (faceSxy.vy < 0) {
        faceSxy.vy = 0;
    }
    if (faceSxy.vy < 0xF0) {
        pArg->flatQuads[index + 2].y0 = faceSxy.vy;
        pArg->flatQuads[index + 2].y1 = faceSxy.vy;
        addPrim(pOt, &pArg->flatQuads[index + 2]);
    }

    corner.vx = (normal.vx * pArg->faceScale / 0x1000) * pArg->farScale / 256 + pLookAt->vx;
    corner.vy = pArg->topY * pArg->farScale / 256;
    corner.vz = (normal.vz * pArg->faceScale / 0x1000) * pArg->farScale / 256 + pLookAt->vz;
    gte_ldv0(&corner);
    gte_rtps();
    gte_stsxy(&faceSxy);
    faceSxy.vy = cornerSxy.vy * 2 - faceSxy.vy - 8;
    if (cornerSxy.vx >= 0 && cornerSxy.vx < 0x1E0 && faceSxy.vy < 0xF0) {
        pArg->gradQuads[index].y0 = cornerSxy.vx;
        pArg->gradQuads[index].y1 = cornerSxy.vx;
        pArg->gradQuads[index].y2 = faceSxy.vy;
        pArg->gradQuads[index].y3 = faceSxy.vy;
        addPrim(pOt, &pArg->gradQuads[index]);
    }

    vec.vx = pLookAt->vx - pEye->vx;
    vec.vy = 0;
    vec.vz = pLookAt->vz - pEye->vz;
    angle = ratan2(pLookAt->vy - pEye->vy, SquareRoot0(vec.vx * vec.vx + vec.vz * vec.vz));
    // the grid is seen edge on as the part turns away, so the projection shortens with the pitch
    zoom = (angle - 0x100) * pArg->pitchScale / 0x200 * (0x400 - (angle < 0 ? -angle : angle)) / 0x400;
    SetGeomScreen(pArg->geomScreen);
    rot.vx = 0;
    rot.vy = -ratan2(vec.vx, vec.vz);
    rot.vz = 0;
    RotMatrix(&rot, &rotFlat);
    rotFlat.t[0] = 0;
    rotFlat.t[1] = 0;
    rotFlat.t[2] = 0;
    rot.vx = zoom;
    rot.vy = -rot.vy;
    RotMatrixYXZ(&rot, &rotGrid);
    VectorNormalS(&vec, &rot);
    vec.vx = pEye->vx + rot.vx * 2;
    vec.vy = pEye->vy / 4 - pArg->heightOffset;
    vec.vz = pEye->vz + rot.vz * 2;
    rotGrid.t[0] = vec.vx;
    rotGrid.t[1] = vec.vy;
    rotGrid.t[2] = vec.vz;
    CompMatrix(&rotGrid, &rotFlat, &rotGrid);
    CompMatrix(pMatrix, &rotGrid, &rotGrid);
    SetRotMatrix(&rotGrid);
    SetTransMatrix(&rotGrid);

    pArg->scrollX += pArg->scrollStepX;
    pArg->scrollY += pArg->scrollStepY;
    uBase = (pArg->scrollX / 16 + vec.vx / 12) & (pArg->texPeriod - 1);
    vBase = (pArg->scrollY / 16 + vec.vz / 12) & (pArg->texPeriod - 1);

    n = index * 64; // each index has its own 8x8 bank of quads
    pVert = &pArg->verts[0][0];
    halfPeriod = pArg->texPeriod / 2;
    for (row = 0; row < 8; row++) {
        for (col = 0; col < 8; col++, n++, pVert++) {
            gte_ldv3(pVert, pVert + 1, pVert + 9);
            gte_rtpt();
            gte_nclip();
            gte_stopz(&nclip);
            if (nclip >= 0) {
                gte_stsxy3(&pArg->quads[n].x0, &pArg->quads[n].x1, &pArg->quads[n].x2);
                gte_ldv0(pVert + 10);
                gte_rtps();
                gte_stsxy(&pArg->quads[n].x3);
                uOffset = (col & 1) * halfPeriod;
                vOffset = (row & 1) * halfPeriod;
                setUV4(&pArg->quads[n], uBase + uOffset, vBase + vOffset, uBase + uOffset + halfPeriod - 1,
                       vBase + vOffset, uBase + uOffset, vBase + vOffset + halfPeriod - 1,
                       uBase + uOffset + halfPeriod - 1, vBase + vOffset + halfPeriod - 1);
                addPrim(pOt, &pArg->quads[n]);
            }
        }
        pVert++;
    }

    SetGeomScreen(0x200);
    if (cornerSxy.vy >= 0) {
        pArg->flatQuads[index].y2 = cornerSxy.vy;
        pArg->flatQuads[index].y3 = cornerSxy.vy;
        addPrim(pOt, &pArg->flatQuads[index]);
    }
    addPrim(pOt, &pArg->otPrims[index]);
}

s32 BattleGetTriangleVertexTable(void) {
    return (s32)g_BattleTriangleVertices;
}

s32 BattleGetTriangleEntryTable(void) {
    return (s32)g_BattleTriangles;
}

s32 BattleFindTriangleContainingPoint(SVECTOR *pPoint) {
    BattleTriangle *pEntry;
    s32 i;

    if (g_BattleTriangleVertices != 0 && g_BattleTriangles != 0) {
        for (i = 0; i < g_BattleTriangleCount; i++) {
            pEntry = &g_BattleTriangles[i];
            if (BattleTestPointInTriangle(&g_BattleTriangleVertices[pEntry->vertexIndex0],
                                          &g_BattleTriangleVertices[pEntry->vertexIndex1],
                                          &g_BattleTriangleVertices[pEntry->vertexIndex2], pPoint) == -1) {
                return i;
            }
        }
    }
    return -1;
}

s32 BattleProjectPointOntoIndexedTriangle(s32 pPoint, s32 index, s32 pNormal) {
    BattleTriangle *pEntry;

    if (g_BattleTriangleVertices == 0 || g_BattleTriangles == 0 || index < 0) {
        return -1;
    }
    pEntry = &g_BattleTriangles[index];
    BattleProjectPointOntoTriangle(&g_BattleTriangleVertices[pEntry->vertexIndex0],
                                   &g_BattleTriangleVertices[pEntry->vertexIndex1],
                                   &g_BattleTriangleVertices[pEntry->vertexIndex2], (SVECTOR *)pPoint, (VECTOR *)pNormal);
    return g_BattleTriangles[index].unkC;
}
