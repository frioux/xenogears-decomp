#include "common.h"
#include "field/actor.h"
#include "system/memory.h"
#include "psyq/libgpu.h"

extern void func_8001E148(SpriteData* pSpriteData);
extern void func_8001E3D8(SpriteData* pSpriteData, void* pArg);
extern void func_8001E9BC(SpriteData* pSpriteData, u_long* pOt);
extern void func_8001EE88(SpriteData* pSpriteData, u_long* pOt, s32 depth);
extern void func_8001F1D4(SpriteData* pSpriteData, u_long* pOt, s32 depth);
extern void SpriteApplyDirTransforms(SpriteData* pSpriteData, s32 index, SpriteAnimPackage* pAnimPackage);
extern void SpriteClearDirTransforms(SpriteData* pSpriteData);
extern void GfxQueueImageTransfer(u_long* pAddr, s32 x, s32 y, s32 width, s16 height);

// Rendering-related stuff

// The source rectangle of one animation frame on the animation texture, in
// pixels: the loop below fills x/y from the frame's descriptor entry and the
// palette upload fills the same fields with the clut's position and size.
typedef struct {
    /* 0x0 */ u16 x;
    /* 0x2 */ u16 y;
    /* 0x4 */ u16 w;
    /* 0x6 */ u16 h;
} SpriteFrameRect; // Size: 0x8

// SpriteFrameData's flag word at 0x14.
typedef struct {
    u8 unk0[0x14];
    u32 direction : 3;
    u32 unk3 : 1;
    u32 swapX : 1;
    u32 swapY : 1;
} SpriteQuadFlagsView;

// The frame count in the low byte of SpriteData's 0x40 word, read with lbu.
typedef struct {
    u8 unk0[0x40];
    u8 unk40_0 : 2;
    u8 frameCount : 6;
} SpriteQuadCountView;

// The four contiguous atfree stubs func_8001E3D8 .. func_8001F1D4, split out of
// system/rendering (config/slus_006.64.yaml) because their original object was built
// with cdk -G0: only that emits the addiu in the delay slot of the `jal free` they end
// with. SpriteAnimPackageTestFlag8000/GetFrameCount ride along - they sit inside the run.
extern MATRIX g_GfxBaseMatrix;
extern SVECTOR g_SpriteQuadCorners[4];
extern SVECTOR g_BattleSpriteQuadCorners[4];
extern u16 g_SpritePlaneMasks[16];
extern void* g_GfxCurWorkBuffer;
extern void* g_GfxCurWorkBufferEnd;

// SpriteData's two animation flag words are also read a byte at a time (the
// frame count, the plane mask), which the bitfields in field/actor.h cannot say.
typedef struct {
    /* 0x00 */ u8 unk0[0x3C];
    /* 0x3C */ SpriteFlagWord flags_0x3C;
    /* 0x40 */ SpriteFlagWord flags_0x40;
} SpriteRenderFlagWords; // Size: 0x44

// The whole 0x3C flag word: its bit tests need the raw word, which the bitfields
// in field/actor.h only expose as separate fields.
#define SpriteFlags0x3C(pSpriteData) ((u32)((SpriteRenderFlagWords*)(pSpriteData))->flags_0x3C.flags)

// MATCHES (100%) with this body under gcc-2.7.2-cdk-psx -O2 -G8; needs this unit on -G8
// (it is on -G0 in gears.toml). Under -G0: 98.90%, 1500 bytes of 1508.
// The frame needs 12 bytes before the out-depth: `SVECTOR unused; long depth[2];` with
// &depth[1] is a guess at those declarations; review it before calling this plausible.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/rendering_atfree", func_8001E3D8);
#else
void func_8001E3D8(SpriteData* pSpriteData, void* pArg) {
    SpriteFrameData* pFrameData;
    SpriteDirectionTransform* pTransform;
    POLY_FT4* pPrim;
    MATRIX mat;
    SVECTOR rot;
    u_long* pOt;
    s16 count;
    s32 size;
    s32 i;
    s32 n;
    s32 lastPlane;
    s32 offsetX;
    s32 offsetY;
    s16 flipX;
    s32 transX;
    s32 transY;
    s32 tileX;
    s32 tileY;
    s16 drawWidth;
    s16 drawHeight;
    s16 drawTileX;
    s16 drawTileY;
    s32 width;
    s32 height;
    s16 texX;
    s32 texY;
    SVECTOR unused; // never used: the retail frame needs it
    long depth[2];  // only [1] is used
    s32 flag;
    u8 visible;
    s32 texW;
    s32 texH;

    flipX = ((SpriteBitsView*)pSpriteData)->unkAC_2;
    offsetY = (s8)pSpriteData->pBase->offsetY;
    offsetY = offsetY << ((SpriteBitsView*)pSpriteData)->unk40_8;
    offsetX = (s8)pSpriteData->pBase->offsetX;
    offsetX = offsetX << ((SpriteBitsView*)pSpriteData)->unk40_8;
    pFrameData = pSpriteData->pBase->pCurRenderFramesData;
    if (flipX) {
        offsetX = -offsetX;
    }
    count = ((SpriteBitsView*)pSpriteData)->unk40_2;
    lastPlane = -1;
    size = count * sizeof(POLY_FT4);
    if ((u8*)g_GfxCurWorkBuffer + size >= (u8*)g_GfxCurWorkBufferEnd) {
        return;
    }
    i = 0;
    if (count == 0) {
        return;
    }
    do {
        // frames are grouped by layer: only the first frame of a run re-picks the
        // direction transform (and so the matrix the rest of the run is drawn with)
        if (lastPlane != (((SpriteQuadFlagsView*)&pFrameData[i])->direction)) {
            lastPlane = ((SpriteQuadFlagsView*)&pFrameData[i])->direction;
            visible = (g_SpritePlaneMasks[lastPlane] & ((SpriteBitsView*)pSpriteData)->unk3C_8) == 0;
            if (pSpriteData->pBase->pDirTransforms != NULL &&
                (pTransform = (SpriteDirectionTransform*)(lastPlane * sizeof(SpriteDirectionTransform) +
                    (mem_addr)pSpriteData->pBase->pDirTransforms),
                 pTransform->translationX != 0 || pTransform->translationY != 0 || pTransform->rotationZ != 0)) {
                n = ((SpriteBitsView*)pSpriteData)->unk40_8;
                transY = (s8)pTransform->translationY;
                transX = (s8)pTransform->translationX;
                transY <<= n;
                transX <<= n;
                if (((SpriteBitsView*)pSpriteData)->flipX) {
                    transX = -transX;
                }
                transY = transY * pSpriteData->scale / 0x1000;
                transX = transX * pSpriteData->scale / 0x1000;
                rot.vx = pTransform->rotationX;
                rot.vy = ((SpriteDirectionTransform*)(lastPlane * sizeof(SpriteDirectionTransform) +
                                                     (mem_addr)pSpriteData->pBase->pDirTransforms))->rotationY;
                rot.vz = ((SpriteDirectionTransform*)(lastPlane * sizeof(SpriteDirectionTransform) +
                                                     (mem_addr)pSpriteData->pBase->pDirTransforms))->rotationZ;
                if (((SpriteBitsView*)pSpriteData)->flipX) {
                    rot.vz = -rot.vz;
                }
                RotMatrix(&rot, &mat);
                mat.t[0] = pSpriteData->pBase->transformMatrix.t[0] + transX;
                mat.t[1] = pSpriteData->pBase->transformMatrix.t[1] + transY;
                mat.t[2] = pSpriteData->pBase->transformMatrix.t[2];
                SetMulMatrix(&pSpriteData->pBase->transformMatrix, &mat);
                SetTransMatrix(&mat);
            } else {
                SetRotMatrix(&pSpriteData->pBase->transformMatrix);
                SetTransMatrix(&pSpriteData->pBase->transformMatrix);
            }
        }
        if (visible == 0) {
            continue;
        }

        pPrim = g_GfxCurWorkBuffer;
        g_GfxCurWorkBuffer = pPrim + 1;
        setlen(pPrim, 9);
        *(u32*)&pPrim->r0 = pFrameData[i].colorAndCode;
        pPrim->tpage = pFrameData[i].texPage;
        pPrim->clut = pFrameData[i].clutID;
        width = (s16)(pFrameData[i].width + (s8)pFrameData[i].deltaWidth) << ((SpriteBitsView*)pSpriteData)->unk40_8;
        height = (s16)(pFrameData[i].height + (s8)pFrameData[i].deltaHeight) << ((SpriteBitsView*)pSpriteData)->unk40_8;
        tileX = pFrameData[i].tileX << ((SpriteBitsView*)pSpriteData)->unk40_8;
        tileY = pFrameData[i].tileY << ((SpriteBitsView*)pSpriteData)->unk40_8;
        drawWidth = width;
        drawHeight = height;
        drawTileX = tileX;
        drawTileY = tileY;
        if (((SpriteBitsView*)pSpriteData)->flipX) {
            drawWidth = -width;
            drawTileX = -tileX;
        }
        if (((SpriteBitsView*)pSpriteData)->flipY) {
            drawHeight = -height;
            drawTileY = -tileY;
        }

        if (!((SpriteQuadFlagsView*)&pFrameData[i])->swapX) {
            g_BattleSpriteQuadCorners[0].vx = drawTileX;
            g_BattleSpriteQuadCorners[1].vx = drawTileX + drawWidth;
            g_BattleSpriteQuadCorners[2].vx = drawTileX + drawWidth;
            g_BattleSpriteQuadCorners[3].vx = drawTileX;
        } else {
            g_BattleSpriteQuadCorners[0].vx = drawTileX + drawWidth;
            g_BattleSpriteQuadCorners[1].vx = drawTileX;
            g_BattleSpriteQuadCorners[2].vx = drawTileX;
            g_BattleSpriteQuadCorners[3].vx = drawTileX + drawWidth;
        }

        if (!((SpriteQuadFlagsView*)&pFrameData[i])->swapY) {
            g_BattleSpriteQuadCorners[0].vy = drawTileY;
            g_BattleSpriteQuadCorners[1].vy = drawTileY;
            g_BattleSpriteQuadCorners[2].vy = drawTileY + drawHeight;
            g_BattleSpriteQuadCorners[3].vy = drawTileY + drawHeight;
        } else {
            g_BattleSpriteQuadCorners[0].vy = drawTileY + drawHeight;
            g_BattleSpriteQuadCorners[1].vy = drawTileY + drawHeight;
            g_BattleSpriteQuadCorners[2].vy = drawTileY;
            g_BattleSpriteQuadCorners[3].vy = drawTileY;
        }

        g_BattleSpriteQuadCorners[0].vy -= offsetY;
        g_BattleSpriteQuadCorners[1].vy -= offsetY;
        g_BattleSpriteQuadCorners[2].vy -= offsetY;
        g_BattleSpriteQuadCorners[3].vy -= offsetY;
        g_BattleSpriteQuadCorners[0].vx -= offsetX;
        g_BattleSpriteQuadCorners[1].vx -= offsetX;
        g_BattleSpriteQuadCorners[2].vx -= offsetX;
        g_BattleSpriteQuadCorners[3].vx -= offsetX;
        RotTransPers4(&g_BattleSpriteQuadCorners[0], &g_BattleSpriteQuadCorners[1], &g_BattleSpriteQuadCorners[2], &g_BattleSpriteQuadCorners[3], (long*)&pPrim->x0, (long*)&pPrim->x1,
                      (long*)&pPrim->x3, (long*)&pPrim->x2, &depth[1], &flag);

        texX = pFrameData[i].texX;
        texY = pFrameData[i].texY;
        texW = pFrameData[i].width - 1;
        texH = pFrameData[i].height - 1;
        if (pPrim->x3 < pPrim->x0) {
            if (--texX < 0) {
                texX = 0;
                texW--;
            }
        }
        pPrim->u0 = texX;
        pPrim->v0 = texY;
        pPrim->u1 = texX + texW;
        pPrim->v1 = texY;
        pPrim->u2 = texX;
        pPrim->v2 = texY + texH;
        pPrim->u3 = texX + texW;
        pPrim->v3 = texY + texH;

        if ((SpriteFlags0x3C(pSpriteData) >> 27) & 1) {
            pOt = (u_long*)((u8*)pArg - lastPlane * 4);
            addPrim(pOt, pPrim);
        } else {
            addPrim((u_long*)pArg, pPrim);
        }
    } while (++i != ((SpriteQuadCountView*)pSpriteData)->frameCount);
}
#endif

// MATCHES (100%) with this body under gcc-2.7.2-cdk-psx -O2 -G8; needs this unit on -G8
// (it is on -G0 in gears.toml). Under -G0: 98.29%, 1192 bytes of 1196.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/rendering_atfree", func_8001E9BC);
#else
void func_8001E9BC(SpriteData* pSpriteData, u_long* pOt) {
    MATRIX mat;
    SVECTOR vec;
    VECTOR vecResult;
    VECTOR scale;
    SpriteFrameData* pFrameData;
    POLY_FT4* pPrim;
    s32 count;
    s32 lastPlane;
    u8 visible;
    s32 i;
    s32 tileX;
    s32 tileY;
    s32 width;
    s32 height;
    s16 drawWidth;
    s16 drawHeight;
    s16 drawTileX;
    s16 drawTileY;
    s32 depth;
    s32 flag;

    mat = g_GfxBaseMatrix;

    vec.vx = pSpriteData->position.x >> 16;
    vec.vy = pSpriteData->position.y >> 16;
    vec.vz = pSpriteData->position.z >> 16;

    scale.vx = pSpriteData->scale;
    scale.vy = pSpriteData->scale / 2;
    scale.vz = 0;
    ScaleMatrixL(&mat, &scale);

    vec.vy = pSpriteData->groundY;
    ApplyMatrix(&g_GfxBaseMatrix, &vec, &vecResult);
    mat.t[0] += vecResult.vx;
    mat.t[1] += vecResult.vy;
    mat.t[2] += vecResult.vz;
    SetRotMatrix(&mat);
    SetTransMatrix(&mat);

    count = ((SpriteQuadCountView*)pSpriteData)->frameCount;
    pFrameData = pSpriteData->pBase->pCurRenderFramesData;
    lastPlane = -1;
    if ((u8*)g_GfxCurWorkBuffer + count * sizeof(POLY_FT4) >= (u8*)g_GfxCurWorkBufferEnd) {
        return;
    }
    if (count == 0) {
        return;
    }

    for (i = 0; i != ((SpriteQuadCountView*)pSpriteData)->frameCount; i++) {
        if (lastPlane != ((SpriteQuadFlagsView*)&pFrameData[i])->direction) {
            lastPlane = ((SpriteQuadFlagsView*)&pFrameData[i])->direction;
            visible = (g_SpritePlaneMasks[lastPlane] & ((SpriteBitsView*)pSpriteData)->unk3C_8) == 0;
        }
        if (visible == 0) {
            continue;
        }

        width = (s16)(pFrameData[i].width + (s8)pFrameData[i].deltaWidth) << ((SpriteBitsView*)pSpriteData)->unk40_8;
        height = (s16)(pFrameData[i].height + (s8)pFrameData[i].deltaHeight) << ((SpriteBitsView*)pSpriteData)->unk40_8;
        tileX = pFrameData[i].tileX << ((SpriteBitsView*)pSpriteData)->unk40_8;
        tileY = pFrameData[i].tileY << ((SpriteBitsView*)pSpriteData)->unk40_8;
        drawWidth = width;
        drawHeight = height;
        drawTileX = tileX;
        drawTileY = tileY;

        if (((SpriteBitsView*)pSpriteData)->flipX) {
            drawWidth = -width;
            drawTileX = -tileX;
        }
        if (((SpriteBitsView*)pSpriteData)->flipY != ((SpriteQuadFlagsView*)&pFrameData[i])->swapY) {
            drawHeight = -height;
            drawTileY = -tileY;
        }

        if (!((SpriteQuadFlagsView*)&pFrameData[i])->swapX) {
            g_SpriteQuadCorners[0].vx = drawTileX;
            g_SpriteQuadCorners[1].vx = drawTileX + drawWidth;
            g_SpriteQuadCorners[2].vx = drawTileX + drawWidth;
            g_SpriteQuadCorners[3].vx = drawTileX;
        } else {
            g_SpriteQuadCorners[0].vx = drawTileX + drawWidth;
            g_SpriteQuadCorners[1].vx = drawTileX;
            g_SpriteQuadCorners[2].vx = drawTileX;
            g_SpriteQuadCorners[3].vx = drawTileX + drawWidth;
        }

        if (!((SpriteQuadFlagsView*)&pFrameData[i])->swapY) {
            g_SpriteQuadCorners[2].vz = drawTileY + drawHeight;
            g_SpriteQuadCorners[3].vz = drawTileY + drawHeight;
            g_SpriteQuadCorners[0].vz = drawTileY;
            g_SpriteQuadCorners[1].vz = drawTileY;
        } else {
            g_SpriteQuadCorners[2].vz = drawTileY;
            g_SpriteQuadCorners[3].vz = drawTileY;
            g_SpriteQuadCorners[0].vz = drawTileY + drawHeight;
            g_SpriteQuadCorners[1].vz = drawTileY + drawHeight;
        }

        pPrim = g_GfxCurWorkBuffer;
        g_GfxCurWorkBuffer = pPrim + 1;
        setPolyFT4(pPrim);
        setRGB0(pPrim, 0, 0, 0);

        RotAverage4(&g_SpriteQuadCorners[0], &g_SpriteQuadCorners[1], &g_SpriteQuadCorners[2], &g_SpriteQuadCorners[3], (long*)&pPrim->x0, (long*)&pPrim->x1,
            (long*)&pPrim->x3, (long*)&pPrim->x2, &depth, &flag);

        pPrim->y0 = pPrim->y1 = (s16)(pPrim->y0 + pPrim->y1) / 2;
        pPrim->y2 = pPrim->y3 = (s16)(pPrim->y2 + pPrim->y3) / 2;
        pPrim->tpage = pFrameData[i].texPage;
        pPrim->clut = pFrameData[i].clutID;
        setUVWH(pPrim, pFrameData[i].texX, pFrameData[i].texY, pFrameData[i].width - 1, pFrameData[i].height - 1);

        addPrim(pOt, pPrim);
    }
}
#endif












s32 SpriteAnimPackageTestFlag8000(u8* pFlags) {
    return pFlags[1] >> 7;
}

s32 SpriteAnimPackageGetFrameCount(u16* pFlags) {
    return (*pFlags >> 9) & 0x3F;
}

// MATCHES (100%) with this body under gcc-2.7.2-cdk-psx -O2 -G8; needs this unit on -G8
// (it is on -G0 in gears.toml). Under -G0: 98.14%, 840 bytes of 844.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/rendering_atfree", func_8001EE88);
#else
void func_8001EE88(SpriteData* pSpriteData, u_long* pOt, s32 depth) {
    SpriteFrameData* pFrameData;
    POLY_FT4* pPrim;
    s16 count;
    s32 i;
    long zDepth;
    long flag;
    s32 tileX;
    s32 tileY;
    s32 width;
    s32 height;
    s32 yMin;
    s32 yMax;
    s32 clip;
    s16 texX;
    s32 texY;
    s32 texWidth;
    s32 texHeight;

    depth <<= ((SpriteBitsView*)pSpriteData)->unk40_8;
    count = ((SpriteBitsView*)pSpriteData)->unk40_2;
    pFrameData = pSpriteData->pBase->pCurRenderFramesData;
    if ((u8*)g_GfxCurWorkBuffer + count * sizeof(POLY_FT4) >= (u8*)g_GfxCurWorkBufferEnd) {
        return;
    }
    if (count == 0) {
        return;
    }
    i = 0;
    do {
        pPrim = g_GfxCurWorkBuffer;
        g_GfxCurWorkBuffer = pPrim + 1;
        setlen(pPrim, 9);
        *(u32*)&pPrim->r0 = pFrameData[i].colorAndCode;
        pPrim->tpage = pFrameData[i].texPage;
        pPrim->clut = pFrameData[i].clutID;
        tileX = pFrameData[i].tileX;
        width = pFrameData[i].width + (s8)pFrameData[i].deltaWidth;
        tileY = pFrameData[i].tileY;
        height = pFrameData[i].height + (s8)pFrameData[i].deltaHeight;
        width <<= ((SpriteBitsView*)pSpriteData)->unk40_8;
        height <<= ((SpriteBitsView*)pSpriteData)->unk40_8;
        tileX <<= ((SpriteBitsView*)pSpriteData)->unk40_8;
        tileY <<= ((SpriteBitsView*)pSpriteData)->unk40_8;
        if (((SpriteBitsView*)pSpriteData)->flipX) {
            width = -width;
            tileX = -tileX;
        }
        if (((SpriteBitsView*)pSpriteData)->flipY) {
            height = -height;
            tileY = -tileY;
        }

        if (!((SpriteQuadFlagsView*)&pFrameData[i])->swapX) {
            g_BattleSpriteQuadCorners[0].vx = tileX;
            g_BattleSpriteQuadCorners[1].vx = tileX + width;
            g_BattleSpriteQuadCorners[2].vx = tileX + width;
            g_BattleSpriteQuadCorners[3].vx = tileX;
        } else {
            g_BattleSpriteQuadCorners[0].vx = tileX + width;
            g_BattleSpriteQuadCorners[1].vx = tileX;
            g_BattleSpriteQuadCorners[2].vx = tileX;
            g_BattleSpriteQuadCorners[3].vx = tileX + width;
        }

        if (height > 0) {
            yMin = tileY;
            yMax = tileY + height;
        } else {
            yMin = tileY + height;
            yMax = tileY;
        }
        if (depth < yMin) {
            continue;
        }
        clip = 0;
        if (depth < yMax) {
            clip = yMax - depth;
        }
        height -= clip;
        if (height < 0) {
            tileY -= clip;
        }

        if (!((SpriteQuadFlagsView*)&pFrameData[i])->swapY) {
            g_BattleSpriteQuadCorners[0].vy = tileY;
            g_BattleSpriteQuadCorners[1].vy = tileY;
            g_BattleSpriteQuadCorners[2].vy = tileY + height;
            g_BattleSpriteQuadCorners[3].vy = tileY + height;
        } else {
            g_BattleSpriteQuadCorners[0].vy = tileY + height;
            g_BattleSpriteQuadCorners[1].vy = tileY + height;
            g_BattleSpriteQuadCorners[2].vy = tileY;
            g_BattleSpriteQuadCorners[3].vy = tileY;
        }

        RotAverage4(&g_BattleSpriteQuadCorners[0], &g_BattleSpriteQuadCorners[1], &g_BattleSpriteQuadCorners[2],
            &g_BattleSpriteQuadCorners[3], (long*)&pPrim->x0, (long*)&pPrim->x1, (long*)&pPrim->x3,
            (long*)&pPrim->x2, &zDepth, &flag);

        clip >>= ((SpriteBitsView*)pSpriteData)->unk40_8;
        texY = pFrameData[i].texY;
        if (height > 0) {
            texHeight = pFrameData[i].height;
            texHeight -= clip;
        } else {
            texY -= clip;
            texHeight = pFrameData[i].height;
            texHeight -= clip;
        }
        texX = pFrameData[i].texX;
        texWidth = pFrameData[i].width;
        if (pPrim->x3 < pPrim->x0) {
            texX--;
            if (texX < 0) {
                texX = 0;
                texWidth--;
            }
        }
        setUVWH(pPrim, texX, texY, texWidth, texHeight);
        addPrim(pOt, pPrim);
    } while (++i != ((SpriteQuadCountView*)pSpriteData)->frameCount);
}
#endif

// MATCHES (100%) with this body under gcc-2.7.2-cdk-psx -O2 -G8; needs this unit on -G8
// (it is on -G0 in gears.toml). Under -G0: 98.18%, 856 bytes of 860 (g_GfxCurWorkBuffer's
// address is shared between the load and the store).
#ifndef NON_MATCHING
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/rendering_atfree", func_8001F1D4);
#else
void func_8001F1D4(SpriteData* pSpriteData, u_long* pOt, s32 depth) {
    SpriteFrameData* pFrameData;
    POLY_FT4* pPrim;
    s16 count;
    s32 i;
    long zDepth;
    long flag;
    s32 tileX;
    s32 tileY;
    s32 width;
    s32 height;
    s32 yMin;
    s32 yMax;
    s32 clip;
    s16 texX;
    s32 texY;
    s32 texWidth;
    s32 texHeight;

    depth <<= ((SpriteBitsView*)pSpriteData)->unk40_8;
    count = ((SpriteBitsView*)pSpriteData)->unk40_2;
    pFrameData = pSpriteData->pBase->pCurRenderFramesData;
    if ((u8*)g_GfxCurWorkBuffer + count * sizeof(POLY_FT4) >= (u8*)g_GfxCurWorkBufferEnd) {
        return;
    }
    if (count == 0) {
        return;
    }
    i = 0;
    do {
        pPrim = g_GfxCurWorkBuffer;
        g_GfxCurWorkBuffer = pPrim + 1;
        setlen(pPrim, 9);
        *(u32*)&pPrim->r0 = pFrameData[i].colorAndCode;
        pPrim->tpage = pFrameData[i].texPage;
        pPrim->clut = pFrameData[i].clutID;
        tileX = pFrameData[i].tileX;
        width = pFrameData[i].width + (s8)pFrameData[i].deltaWidth;
        tileY = pFrameData[i].tileY;
        height = pFrameData[i].height + (s8)pFrameData[i].deltaHeight;
        width <<= ((SpriteBitsView*)pSpriteData)->unk40_8;
        height <<= ((SpriteBitsView*)pSpriteData)->unk40_8;
        tileX <<= ((SpriteBitsView*)pSpriteData)->unk40_8;
        tileY <<= ((SpriteBitsView*)pSpriteData)->unk40_8;
        if (((SpriteBitsView*)pSpriteData)->flipX) {
            width = -width;
            tileX = -tileX;
        }
        if (((SpriteBitsView*)pSpriteData)->flipY) {
            height = -height;
            tileY = -tileY;
        }

        if (!((SpriteQuadFlagsView*)&pFrameData[i])->swapX) {
            g_BattleSpriteQuadCorners[0].vx = tileX;
            g_BattleSpriteQuadCorners[1].vx = tileX + width;
            g_BattleSpriteQuadCorners[2].vx = tileX + width;
            g_BattleSpriteQuadCorners[3].vx = tileX;
        } else {
            g_BattleSpriteQuadCorners[0].vx = tileX + width;
            g_BattleSpriteQuadCorners[1].vx = tileX;
            g_BattleSpriteQuadCorners[2].vx = tileX;
            g_BattleSpriteQuadCorners[3].vx = tileX + width;
        }

        if (height > 0) {
            yMin = tileY;
            yMax = tileY + height;
        } else {
            yMin = tileY + height;
            yMax = tileY;
        }
        if (yMax < depth) {
            continue;
        }
        clip = 0;
        if (yMin < depth) {
            clip = depth - yMin;
        }
        if (height > 0) {
            tileY += clip;
            height -= clip;
        } else {
            tileY += clip;
            height += clip;
        }

        if (!((SpriteQuadFlagsView*)&pFrameData[i])->swapY) {
            g_BattleSpriteQuadCorners[0].vy = tileY;
            g_BattleSpriteQuadCorners[1].vy = tileY;
            g_BattleSpriteQuadCorners[2].vy = tileY + height;
            g_BattleSpriteQuadCorners[3].vy = tileY + height;
        } else {
            g_BattleSpriteQuadCorners[0].vy = tileY + height;
            g_BattleSpriteQuadCorners[1].vy = tileY + height;
            g_BattleSpriteQuadCorners[2].vy = tileY;
            g_BattleSpriteQuadCorners[3].vy = tileY;
        }

        RotAverage4(&g_BattleSpriteQuadCorners[0], &g_BattleSpriteQuadCorners[1], &g_BattleSpriteQuadCorners[2],
            &g_BattleSpriteQuadCorners[3], (long*)&pPrim->x0, (long*)&pPrim->x1, (long*)&pPrim->x3,
            (long*)&pPrim->x2, &zDepth, &flag);

        clip >>= ((SpriteBitsView*)pSpriteData)->unk40_8;
        if (height > 0) {
            tileY = pFrameData[i].texY;
            tileY += clip;
            texHeight = pFrameData[i].height;
        } else {
            tileY = pFrameData[i].texY;
            tileY -= clip;
            texHeight = pFrameData[i].height;
        }
        texHeight -= clip;
        texX = pFrameData[i].texX;
        texWidth = pFrameData[i].width;
        if (pPrim->x3 < pPrim->x0) {
            texX--;
            if (texX < 0) {
                texX = 0;
                texWidth--;
            }
        }
        setUVWH(pPrim, texX, tileY, texWidth, texHeight);
        addPrim(pOt, pPrim);
    } while (++i != ((SpriteQuadCountView*)pSpriteData)->frameCount);
}
#endif

















