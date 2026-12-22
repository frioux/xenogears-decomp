#include "common.h"
#include "system/graphics.h"
#include "system/memory.h"
#include "psyq/libgpu.h"
#include "psyq/libgte.h"
#include "psyq/inline_c.h"

// The render block GfxPanoramaCreate allocates: sixteen textured quads, the flat and
// Gouraud rows GfxProjectQuadBanks fills (one bank of each per screen context), then
// the draw state the quads are sized from.
typedef struct {
    POLY_FT4 ft4[16];  // 0x000
    POLY_F4 f4[4];     // 0x280
    POLY_G4 g4[2];     // 0x2E0
    s32 imageWidth;      // 0x328: texels; the strips wrap here
    s32 imageHeight;        // 0x32C
    s32 repeatsPerTurn;  // 0x330: images per full turn of the view; negated for a negative distance
    s16 vramX;        // 0x334
    s16 vramY;        // 0x336
    s16 colorMode;        // 0x338
    u16 texV;        // 0x33A
    u16 offsetX;         // 0x33C: stored, never read here
    s16 worldY;        // 0x33E
    s16 distance;        // 0x340
    u16 unk342;        // 0x342
    s16 hasBackdrop;        // 0x344
    s16 floorScale;      // 0x346: 0x100 = 1.0; scales the second projected point
    s16 shrinkDistance;  // 0x348: view distance per shrink step; 0 keeps full size
    s16 shrinkStart;        // 0x34A
} GfxQuadBanks; // Size: 0x34C

void* GfxPanoramaCreate(s32 vramX, s32 vramY, s32 imageWidth, s32 imageHeight, s32 clutX,
                    s32 clutY, s32 colorMode, s32 repeatsPerTurn, VECTOR* pPlacement, u8* pColors,
                    u16 floorScale, u16 shrinkDistance, u16 shrinkStart) {
    DRAWENV env;
    GfxQuadBanks* pPanorama;
    s32 i;

    HeapChangeCurrentUser(4, 0);
    pPanorama = HeapAlloc(sizeof(GfxQuadBanks), 0);
    if (pPanorama == NULL) {
        return NULL;
    }
    GetDrawEnv(&env);
    pPanorama->imageWidth = imageWidth;
    pPanorama->imageHeight = imageHeight;
    pPanorama->offsetX = pPlacement->vx;
    pPanorama->worldY = pPlacement->vy;
    pPanorama->distance = pPlacement->vz;
    pPanorama->floorScale = floorScale;
    pPanorama->shrinkDistance = shrinkDistance;
    pPanorama->shrinkStart = shrinkStart;
    if (pPlacement->vz >= 0) {
        pPanorama->repeatsPerTurn = repeatsPerTurn;
    } else {
        pPanorama->repeatsPerTurn = -repeatsPerTurn;
    }
    pPanorama->vramX = vramX;
    pPanorama->vramY = vramY;
    pPanorama->colorMode = colorMode;
    pPanorama->texV = vramY % 256;
    for (i = 0; i < 16; i++) {
        SetPolyFT4(&pPanorama->ft4[i]);
        SetShadeTex(&pPanorama->ft4[i], 1);
        pPanorama->ft4[i].clut = GetClut(clutX, clutY);
    }
    if (pColors != NULL) {
        pPanorama->hasBackdrop = 1;
        for (i = 0; i < 2; i++) {
            SetPolyF4(&pPanorama->f4[i]);
            pPanorama->f4[i].r0 = pColors[0];
            pPanorama->f4[i].g0 = pColors[1];
            pPanorama->f4[i].b0 = pColors[2];
            pPanorama->f4[i].x0 = 0;
            pPanorama->f4[i].y0 = 0;
            pPanorama->f4[i].x1 = 0x140;
            pPanorama->f4[i].y1 = 0;
            pPanorama->f4[i].x2 = 0;
            pPanorama->f4[i].x3 = 0x140;
        }
        pColors += 4;
        for (i = 0; i < 2; i++) {
            pPanorama->g4[i].r0 = pColors[0];
            pPanorama->g4[i].g0 = pColors[1];
            pPanorama->g4[i].b0 = pColors[2];
            pPanorama->g4[i].r1 = pColors[0];
            pPanorama->g4[i].g1 = pColors[1];
            pPanorama->g4[i].b1 = pColors[2];
            pColors += 4;
            pPanorama->g4[i].r2 = pColors[0];
            pPanorama->g4[i].g2 = pColors[1];
            pPanorama->g4[i].b2 = pColors[2];
            pPanorama->g4[i].r3 = pColors[0];
            pPanorama->g4[i].g3 = pColors[1];
            pPanorama->g4[i].b3 = pColors[2];
            pColors -= 4;
            SetPolyG4(&pPanorama->g4[i]);
            pPanorama->g4[i].x0 = 0;
            pPanorama->g4[i].x1 = 0x140;
            pPanorama->g4[i].x2 = 0;
            pPanorama->g4[i].x3 = 0x140;
        }
        pColors += 4;
        for (i = 2; i < 4; i++) {
            SetPolyF4(&pPanorama->f4[i]);
            pPanorama->f4[i].r0 = pColors[0];
            pPanorama->f4[i].g0 = pColors[1];
            pPanorama->f4[i].b0 = pColors[2];
            pPanorama->f4[i].x0 = 0;
            pPanorama->f4[i].x1 = 0x140;
            pPanorama->f4[i].x2 = 0;
            pPanorama->f4[i].y2 = 0xF0;
            pPanorama->f4[i].x3 = 0x140;
            pPanorama->f4[i].y3 = 0xF0;
        }
    } else {
        pPanorama->hasBackdrop = 0;
    }
    return pPanorama;
}

extern void GfxDrawPanoramaStrips(GfxQuadBanks* pBlock, s32 left, s32 top, s32 shrink,
                          u_long* pOT, s32 bank);

// Projects the point ahead of the camera's target and lays one bank of the block
// out around it: the image strips end at its screen y, the first flat row fills
// above them, and the gouraud and second flat rows fill below, split at a second
// projection scaled by floorScale. The strips shrink as the eye moves away from
// the target (0..0x100 past shrinkStart). Returns the first projected y.
s32 GfxProjectQuadBanks(GfxQuadBanks* pBlock, SVECTOR* pEye, SVECTOR* pAt,
                  MATRIX* pMatrix, u_long* pOT, s32 bank) {
    SVECTOR eyeScreen;
    SVECTOR floorScreen;
    VECTOR delta;
    SVECTOR work;
    SVECTOR normal;
    s32 angle;
    s16 shrink;
    s16 y;

    if (pBlock == NULL) {
        return 0;
    }

    delta.vx = pAt->vx - pEye->vx;
    delta.vy = 0;
    delta.vz = pAt->vz - pEye->vz;
    VectorNormalS(&delta, &normal);

    // The normal is scaled by how far the eye sits from the plane and added to
    // the point, so the quad row follows the camera.
    work.vx = (normal.vx * pBlock->distance) / 0x1000 + (u16)pAt->vx;
    work.vy = pBlock->worldY;
    work.vz = (normal.vz * pBlock->distance) / 0x1000 + (u16)pAt->vz;

    SetRotMatrix(pMatrix);
    SetTransMatrix(pMatrix);
    gte_ldv0(&work);
    gte_rtps();
    gte_stsxy(&eyeScreen);

    if (pBlock->shrinkDistance != 0) {
        delta.vx = pAt->vx - pEye->vx;
        delta.vy = pAt->vy - pEye->vy;
        delta.vz = pAt->vz - pEye->vz;
        shrink = (SquareRoot0(delta.vx * delta.vx + delta.vy * delta.vy +
                             delta.vz * delta.vz) -
                 pBlock->shrinkStart) /
                pBlock->shrinkDistance;
        if (shrink < 0) {
            shrink = 0;
        }
        if (shrink > 0x100) {
            shrink = 0x100;
        }
    } else {
        shrink = 0;
    }

    angle = pBlock->imageWidth * pBlock->repeatsPerTurn * (ratan2(delta.vx, delta.vz) & 0xFFF);
    GfxDrawPanoramaStrips(pBlock, angle / 0x1000, eyeScreen.vy, shrink, pOT, bank);

    if (pBlock->hasBackdrop > 0) {
        eyeScreen.vx = eyeScreen.vy - (u16)pBlock->imageHeight;
        if (eyeScreen.vx > 0xF0) {
            eyeScreen.vx = 0xF0;
        }
        if (eyeScreen.vx > 0) {
            pBlock->f4[bank].y2 = eyeScreen.vx;
            pBlock->f4[bank].y3 = eyeScreen.vx;
            addPrim(pOT, &pBlock->f4[bank]);
        }

        // The at point is projected a second time, this one scaled by floorScale.
        work.vx = ((normal.vx * pBlock->distance) / 0x1000 * pBlock->floorScale) /
                      0x100 +
                  (u16)pAt->vx;
        work.vy = (pBlock->worldY * pBlock->floorScale) / 0x100;
        work.vz = ((normal.vz * pBlock->distance) / 0x1000 * pBlock->floorScale) /
                      0x100 +
                  (u16)pAt->vz;
        gte_ldv0(&work);
        gte_rtps();
        gte_stsxy(&floorScreen);

        if (floorScreen.vy - eyeScreen.vy > 0xF0) {
            floorScreen.vy = eyeScreen.vy + 0xF0;
        }
        if (floorScreen.vy >= 0) {
            if (eyeScreen.vy < 0xF0) {
                pBlock->g4[bank].y0 = eyeScreen.vy;
                pBlock->g4[bank].y1 = eyeScreen.vy;
                pBlock->g4[bank].y2 = floorScreen.vy;
                pBlock->g4[bank].y3 = floorScreen.vy;
                addPrim(pOT, &pBlock->g4[bank]);
            }
        }
        if (floorScreen.vy < 0) {
            y = 0;
        } else {
            y = floorScreen.vy;
        }
        if (y < 0xF0) {
            pBlock->f4[bank + 2].y0 = y;
            pBlock->f4[bank + 2].y1 = y;
            addPrim(pOT, &pBlock->f4[bank + 2]);
        }
    }
    return eyeScreen.vy;
}

// Fills one bank of the block's textured quads: up to eight strips of the panorama
// starting at `left`, wrapped at its width and scaled by `span`.
void GfxDrawPanoramaStrips(GfxQuadBanks* pBlock, s32 left, s32 top, s32 shrink, u_long* pOT, s32 bank) {
    POLY_FT4* pPrim;
    s32 half;
    s16 screenX;
    s16 drawHeight;
    s16 column;
    s16 texX;
    s16 uOffset;
    s16 u;
    s16 texWidth;
    s16 drawWidth;
    s32 i;
    s16 y;

    half = (0x140 - (pBlock->imageWidth << 8) / (shrink + 0x100)) / 2;
    half += half * shrink / 0x100;
    column = (s16)(left - half) % pBlock->imageWidth;
    if (column < 0) {
        column += pBlock->imageWidth;
    }
    if (top < 0 || top > pBlock->imageHeight + 0xF0) {
        drawHeight = 0;
    } else {
        drawHeight = (pBlock->imageHeight << 8) / (shrink + 0x100);
    }
    screenX = 0;
    pPrim = &pBlock->ft4[(bank & 1) * 8];
    if (drawHeight <= 0) {
        return;
    }
    uOffset = (pBlock->vramX - pBlock->vramX / 64 * 64) << (2 - pBlock->colorMode);
    for (i = 0; i < 8; i++) {
        texX = pBlock->vramX + (column >> (2 - pBlock->colorMode));
        u = (column + uOffset) & ((0x100 >> pBlock->colorMode) - 1);
        texWidth = 0x100 - u;
        if (column + texWidth > pBlock->imageWidth) {
            texWidth = pBlock->imageWidth - column;
        }
        drawWidth = (texWidth << 8) / (shrink + 0x100);
        if (screenX + drawWidth > 0x140) {
            drawWidth = 0x140 - screenX;
            texWidth = drawWidth * (shrink + 0x100) / 0x100;
        }
        column = (s16)(column + texWidth) % pBlock->imageWidth;
        y = top;
        setXY4(pPrim, screenX, top - drawHeight, screenX + drawWidth, top - drawHeight, screenX, y, screenX + drawWidth, y);
        setUV4(pPrim, u, pBlock->texV, u + texWidth - 1, pBlock->texV, u, pBlock->texV + pBlock->imageHeight,
               u + texWidth - 1, pBlock->texV + pBlock->imageHeight);
        pPrim->tpage = GetTPage(pBlock->colorMode, 0, texX / 64 * 64, pBlock->vramY / 256 * 256);
        addPrim(pOT, pPrim);
        screenX += drawWidth;
        if (screenX >= 0x140) {
            break;
        }
        pPrim++;
    }
}

void HeapFreeIfNotNull(void* pData) {
    if (pData) {
        HeapFree(pData);
    }
}

LineScroll* GfxLineScrollInitialize(LineScroll* pLineScroll, 
    u16 x, u16 y, u16 modulus, s16 width, s16 numLines, u16 destX, u16 destY, s8* pSpeeds
) {
    u_short* pWork;
    int i;

    HeapChangeCurrentUser(HEAP_USER_MASA, 0);
    pLineScroll->x = x;
    pLineScroll->y = y;
    pLineScroll->modulus = modulus;
    pLineScroll->width = width;
    pLineScroll->numLines = numLines;
    pLineScroll->destX = destX;
    pLineScroll->destY = destY;
    pLineScroll->pSpeeds = pSpeeds;
    pLineScroll->height = width / numLines;
    
    pWork = HeapAlloc(numLines * sizeof(u_short), 0);
    pLineScroll->pPositions = pWork;
    if (pWork == 0) {
        pLineScroll = NULL;
    } else {
        for (i = 0; i < numLines; i++) {
            pLineScroll->pPositions[i] = 0;
        }
    }
    return pLineScroll;
}

void GfxLineScrollUpdate(LineScroll* pLineScroll) {
    RECT srcRect;
    int i;
    u16 destY;
    u16 offset;
    u16 remainder;

    if (!pLineScroll->pPositions) {
        return;
    }

    srcRect.y = pLineScroll->y;
    srcRect.h = pLineScroll->height;
    destY = pLineScroll->destY;
    
    for (i = 0; i < pLineScroll->numLines; i++) {
        pLineScroll->pPositions[i] += pLineScroll->pSpeeds[i];

        // Divide pLineScroll->pPositions[i] by 0x10 and modulo it
        remainder = (u32) (((pLineScroll->pPositions[i] << 0x10) >> 0x14) & 0xFFFF) % pLineScroll->modulus;
        
        offset = pLineScroll->modulus - remainder;
        
        srcRect.x = pLineScroll->x;
        srcRect.w = remainder;
        MoveImage(&srcRect, pLineScroll->destX + offset, destY);
        
        srcRect.x = remainder + pLineScroll->x;
        srcRect.w = offset;
        MoveImage(&srcRect, pLineScroll->destX, destY);
        
        destY += pLineScroll->height;
        srcRect.y += pLineScroll->height;
    }
}

void GfxLineScrollFree(LineScroll* pLineScroll) {
    if (pLineScroll->pPositions) {
        HeapFree(pLineScroll->pPositions);
        pLineScroll->pPositions = NULL;
    }
}
