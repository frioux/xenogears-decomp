#include "common.h"
#include "system/graphics.h"
#include "system/memory.h"
#include "psyq/libgpu.h"
#include "psyq/libgte.h"
#include "psyq/inline_c.h"

// The render block func_8002709C allocates: sixteen textured quads, the flat and
// Gouraud rows GfxProjectQuadBanks fills (one bank of each per screen context), then
// the draw state the quads are sized from.
typedef struct {
    POLY_FT4 ft4[16];  // 0x000
    POLY_F4 f4[4];     // 0x280
    POLY_G4 g4[2];     // 0x2E0
    s32 unk328;        // 0x328
    s32 unk32C;        // 0x32C
    s32 unk330;        // 0x330
    s16 unk334;        // 0x334
    s16 unk336;        // 0x336
    s16 unk338;        // 0x338
    u16 unk33A;        // 0x33A
    u16 unk33C;        // 0x33C
    s16 unk33E;        // 0x33E
    s16 unk340;        // 0x340
    u16 unk342;        // 0x342
    s16 unk344;        // 0x344
    s16 unk346;        // 0x346
    s16 unk348;        // 0x348
    s16 unk34A;        // 0x34A
} GfxQuadBanks; // Size: 0x34C

void* func_8002709C(s32 width, s32 height, s32 arg2, s32 arg3, s32 clutX,
                    s32 clutY, s32 arg7, s32 arg8, VECTOR* pVec, u8* pColors,
                    u16 arg11, u16 arg12, u16 arg13) {
    DRAWENV env;
    GfxQuadBanks* pBlock;
    s32 i;

    HeapChangeCurrentUser(4, 0);
    pBlock = HeapAlloc(sizeof(GfxQuadBanks), 0);
    if (pBlock == NULL) {
        return NULL;
    }
    GetDrawEnv(&env);
    pBlock->unk328 = arg2;
    pBlock->unk32C = arg3;
    pBlock->unk33C = pVec->vx;
    pBlock->unk33E = pVec->vy;
    pBlock->unk340 = pVec->vz;
    pBlock->unk346 = arg11;
    pBlock->unk348 = arg12;
    pBlock->unk34A = arg13;
    if (pVec->vz >= 0) {
        pBlock->unk330 = arg8;
    } else {
        pBlock->unk330 = -arg8;
    }
    pBlock->unk334 = width;
    pBlock->unk336 = height;
    pBlock->unk338 = arg7;
    pBlock->unk33A = height % 256;
    for (i = 0; i < 16; i++) {
        SetPolyFT4(&pBlock->ft4[i]);
        SetShadeTex(&pBlock->ft4[i], 1);
        pBlock->ft4[i].clut = GetClut(clutX, clutY);
    }
    if (pColors != NULL) {
        pBlock->unk344 = 1;
        for (i = 0; i < 2; i++) {
            SetPolyF4(&pBlock->f4[i]);
            pBlock->f4[i].r0 = pColors[0];
            pBlock->f4[i].g0 = pColors[1];
            pBlock->f4[i].b0 = pColors[2];
            pBlock->f4[i].x0 = 0;
            pBlock->f4[i].y0 = 0;
            pBlock->f4[i].x1 = 0x140;
            pBlock->f4[i].y1 = 0;
            pBlock->f4[i].x2 = 0;
            pBlock->f4[i].x3 = 0x140;
        }
        pColors += 4;
        for (i = 0; i < 2; i++) {
            pBlock->g4[i].r0 = pColors[0];
            pBlock->g4[i].g0 = pColors[1];
            pBlock->g4[i].b0 = pColors[2];
            pBlock->g4[i].r1 = pColors[0];
            pBlock->g4[i].g1 = pColors[1];
            pBlock->g4[i].b1 = pColors[2];
            pColors += 4;
            pBlock->g4[i].r2 = pColors[0];
            pBlock->g4[i].g2 = pColors[1];
            pBlock->g4[i].b2 = pColors[2];
            pBlock->g4[i].r3 = pColors[0];
            pBlock->g4[i].g3 = pColors[1];
            pBlock->g4[i].b3 = pColors[2];
            pColors -= 4;
            SetPolyG4(&pBlock->g4[i]);
            pBlock->g4[i].x0 = 0;
            pBlock->g4[i].x1 = 0x140;
            pBlock->g4[i].x2 = 0;
            pBlock->g4[i].x3 = 0x140;
        }
        pColors += 4;
        for (i = 2; i < 4; i++) {
            SetPolyF4(&pBlock->f4[i]);
            pBlock->f4[i].r0 = pColors[0];
            pBlock->f4[i].g0 = pColors[1];
            pBlock->f4[i].b0 = pColors[2];
            pBlock->f4[i].x0 = 0;
            pBlock->f4[i].x1 = 0x140;
            pBlock->f4[i].x2 = 0;
            pBlock->f4[i].y2 = 0xF0;
            pBlock->f4[i].x3 = 0x140;
            pBlock->f4[i].y3 = 0xF0;
        }
    } else {
        pBlock->unk344 = 0;
    }
    return pBlock;
}

extern void GfxDrawPanoramaStrips(GfxQuadBanks* pBlock, s32 left, s32 top, s32 span,
                          u_long* pOT, s32 bank);

// Projects the eye and at points into the block's two banks: the first row of
// flat quads and the gouraud row are placed at the projected eye height, the
// second flat row at the projected at height. `span` is the distance between
// the two points scaled into 0..0x100. Returns the projected eye y.
s32 GfxProjectQuadBanks(GfxQuadBanks* pBlock, SVECTOR* pFrom, SVECTOR* pTo,
                  MATRIX* pMatrix, u_long* pOT, s32 band) {
    SVECTOR proj1;
    SVECTOR proj2;
    VECTOR delta;
    SVECTOR work;
    SVECTOR normal;
    s32 angle;
    s16 level;
    s16 y;

    if (pBlock == NULL) {
        return 0;
    }

    delta.vx = pTo->vx - pFrom->vx;
    delta.vy = 0;
    delta.vz = pTo->vz - pFrom->vz;
    VectorNormalS(&delta, &normal);

    // The normal is scaled by how far the eye sits from the plane and added to
    // the point, so the quad row follows the camera.
    work.vx = (normal.vx * pBlock->unk340) / 0x1000 + (u16)pTo->vx;
    work.vy = pBlock->unk33E;
    work.vz = (normal.vz * pBlock->unk340) / 0x1000 + (u16)pTo->vz;

    SetRotMatrix(pMatrix);
    SetTransMatrix(pMatrix);
    gte_ldv0(&work);
    gte_rtps();
    gte_stsxy(&proj1);

    if (pBlock->unk348 != 0) {
        delta.vx = pTo->vx - pFrom->vx;
        delta.vy = pTo->vy - pFrom->vy;
        delta.vz = pTo->vz - pFrom->vz;
        level = (SquareRoot0(delta.vx * delta.vx + delta.vy * delta.vy +
                             delta.vz * delta.vz) -
                 pBlock->unk34A) /
                pBlock->unk348;
        if (level < 0) {
            level = 0;
        }
        if (level > 0x100) {
            level = 0x100;
        }
    } else {
        level = 0;
    }

    angle = pBlock->unk328 * pBlock->unk330 * (ratan2(delta.vx, delta.vz) & 0xFFF);
    GfxDrawPanoramaStrips(pBlock, angle / 0x1000, proj1.vy, level, pOT, band);

    if (pBlock->unk344 > 0) {
        proj1.vx = proj1.vy - (u16)pBlock->unk32C;
        if (proj1.vx > 0xF0) {
            proj1.vx = 0xF0;
        }
        if (proj1.vx > 0) {
            pBlock->f4[band].y2 = proj1.vx;
            pBlock->f4[band].y3 = proj1.vx;
            addPrim(pOT, &pBlock->f4[band]);
        }

        // The at point is projected a second time, this one scaled by unk346.
        work.vx = ((normal.vx * pBlock->unk340) / 0x1000 * pBlock->unk346) /
                      0x100 +
                  (u16)pTo->vx;
        work.vy = (pBlock->unk33E * pBlock->unk346) / 0x100;
        work.vz = ((normal.vz * pBlock->unk340) / 0x1000 * pBlock->unk346) /
                      0x100 +
                  (u16)pTo->vz;
        gte_ldv0(&work);
        gte_rtps();
        gte_stsxy(&proj2);

        if (proj2.vy - proj1.vy > 0xF0) {
            proj2.vy = proj1.vy + 0xF0;
        }
        if (proj2.vy >= 0) {
            if (proj1.vy < 0xF0) {
                pBlock->g4[band].y0 = proj1.vy;
                pBlock->g4[band].y1 = proj1.vy;
                pBlock->g4[band].y2 = proj2.vy;
                pBlock->g4[band].y3 = proj2.vy;
                addPrim(pOT, &pBlock->g4[band]);
            }
        }
        if (proj2.vy < 0) {
            y = 0;
        } else {
            y = proj2.vy;
        }
        if (y < 0xF0) {
            pBlock->f4[band + 2].y0 = y;
            pBlock->f4[band + 2].y1 = y;
            addPrim(pOT, &pBlock->f4[band + 2]);
        }
    }
    return proj1.vy;
}

// Fills one bank of the block's textured quads: up to eight strips of the panorama
// starting at `left`, wrapped at its width and scaled by `span`.
void GfxDrawPanoramaStrips(GfxQuadBanks* pBlock, s32 left, s32 top, s32 span, u_long* pOT, s32 bank) {
    POLY_FT4* pPrim;
    s32 half;
    s16 x;
    s16 rows;
    s16 col;
    s16 texX;
    s16 uOffset;
    s16 u;
    s16 width;
    s16 height;
    s32 i;
    s16 y;

    half = (0x140 - (pBlock->unk328 << 8) / (span + 0x100)) / 2;
    half += half * span / 0x100;
    col = (s16)(left - half) % pBlock->unk328;
    if (col < 0) {
        col += pBlock->unk328;
    }
    if (top < 0 || top > pBlock->unk32C + 0xF0) {
        rows = 0;
    } else {
        rows = (pBlock->unk32C << 8) / (span + 0x100);
    }
    x = 0;
    pPrim = &pBlock->ft4[(bank & 1) * 8];
    if (rows <= 0) {
        return;
    }
    uOffset = (pBlock->unk334 - pBlock->unk334 / 64 * 64) << (2 - pBlock->unk338);
    for (i = 0; i < 8; i++) {
        texX = pBlock->unk334 + (col >> (2 - pBlock->unk338));
        u = (col + uOffset) & ((0x100 >> pBlock->unk338) - 1);
        width = 0x100 - u;
        if (col + width > pBlock->unk328) {
            width = pBlock->unk328 - col;
        }
        height = (width << 8) / (span + 0x100);
        if (x + height > 0x140) {
            height = 0x140 - x;
            width = height * (span + 0x100) / 0x100;
        }
        col = (s16)(col + width) % pBlock->unk328;
        y = top;
        setXY4(pPrim, x, top - rows, x + height, top - rows, x, y, x + height, y);
        setUV4(pPrim, u, pBlock->unk33A, u + width - 1, pBlock->unk33A, u, pBlock->unk33A + pBlock->unk32C,
               u + width - 1, pBlock->unk33A + pBlock->unk32C);
        pPrim->tpage = GetTPage(pBlock->unk338, 0, texX / 64 * 64, pBlock->unk336 / 256 * 256);
        addPrim(pOT, pPrim);
        x += height;
        if (x >= 0x140) {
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
    u16 x, u16 y, u16 modulus, s16 width, s16 numLines, u16 destX, u16 destY, s8* pData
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
    pLineScroll->pData = pData;
    pLineScroll->height = width / numLines;
    
    pWork = HeapAlloc(numLines * sizeof(u_short), 0);
    pLineScroll->unk14 = pWork;
    if (pWork == 0) {
        pLineScroll = NULL;
    } else {
        for (i = 0; i < numLines; i++) {
            pLineScroll->unk14[i] = 0;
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

    if (!pLineScroll->unk14) {
        return;
    }

    srcRect.y = pLineScroll->y;
    srcRect.h = pLineScroll->height;
    destY = pLineScroll->destY;
    
    for (i = 0; i < pLineScroll->numLines; i++) {
        pLineScroll->unk14[i] += pLineScroll->pData[i];

        // Divide pLineScroll->unk14[i] by 0x10 and modulo it
        remainder = (u32) (((pLineScroll->unk14[i] << 0x10) >> 0x14) & 0xFFFF) % pLineScroll->modulus;
        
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
    if (pLineScroll->unk14) {
        HeapFree(pLineScroll->unk14);
        pLineScroll->unk14 = NULL;
    }
}
