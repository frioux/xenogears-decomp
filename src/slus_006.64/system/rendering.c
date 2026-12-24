#include "common.h"
#include "system/sprite.h"
#include "system/memory.h"
#include "psyq/libgpu.h"
#include "system/animation.h"
#include "system/graphics.h"

extern void SpriteDrawShadow(SpriteData* pSpriteData, u_long* pOt);
extern void SpriteDrawFrameQuadsTop(SpriteData* pSpriteData, u_long* pOt, s32 depth);
extern void SpriteDrawFrameQuadsBottom(SpriteData* pSpriteData, u_long* pOt, s32 depth);
extern void SpriteApplyDirTransforms(SpriteData* pSpriteData, s32 index, SpriteAnimPackage* pAnimPackage);
extern SVEC2 g_SpriteVramSlotPair[];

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

// The header of an animation file's frame table
#define SPRITE_FRAMES_COUNT_MASK 0x1FF
#define SPRITE_FRAMES_RESIDENT 0x8000 // the images are in VRAM already (SpriteBuildResidentFrame)
// The first byte of a frame's block
#define SPRITE_BLOCK_QUAD_COUNT_MASK 0x3F
#define SPRITE_BLOCK_WIDE_OFFSETS 0x80 // the quads' offsets are 16-bit
// A frame entry byte with SPRITE_ENTRY_CONTROL set is not a quad: with SPRITE_ENTRY_TRANSFORM
// it sets the direction transform it names, else it modifies the next quad.
#define SPRITE_ENTRY_CONTROL 0x80
#define SPRITE_ENTRY_TRANSFORM 0x40
#define SPRITE_ENTRY_TRANSLATE 0x20
#define SPRITE_ENTRY_ROTATE 0x10
#define SPRITE_ENTRY_DIRECTION_MASK 0x7
#define SPRITE_ENTRY_SWAP_Y 0x4
#define SPRITE_ENTRY_DELTA_HEIGHT 0x2
#define SPRITE_ENTRY_DELTA_WIDTH 0x1
// Where SpriteNextVramSlot places the images of a SPRITE_ANIM_TYPE_VRAM_SLOT sprite
#define SPRITE_VRAM_SLOT_X 0x300
#define SPRITE_VRAM_SLOT_Y 0x140
#define SPRITE_VRAM_SLOT_ROW_WIDTH 64
#define SPRITE_VRAM_SLOT_ROW_HEIGHT 64
#define SPRITE_VRAM_SLOT_ROW_COUNT 3

// Allocate directions array
void SpriteEnsureDirTransforms(SpriteData* pSpriteData) {
    if (pSpriteData->pBase->pDirTransforms == 0) {
        pSpriteData->pBase->pDirTransforms = HeapAlloc(sizeof(SpriteDirectionTransforms), 0);
        SpriteClearDirTransforms(pSpriteData);
    }
}

void SpriteBuildResidentFrame(SpriteData* pSpriteData, s32 frameIndex, SpriteAnimPackage* pAnimPackage) {
    SpriteFrameData* pFrameData;
    u8* pFrames;
    u16* pOffsets;
    u16 texY;
    u16 defaultMode;
    u32 color;
    u32 count;
    u8 hasWideOffsets;
    SpriteData* pOwner;
    u8* pBlock;
    u8* pEntry;
    u8* pSprite;
    u16 texX;
    u16* pTexPosition;
    SVEC2* pTexEntry;
    u8 entryFlags;
    s32 scaled36;
    SVEC2* pSlotPairs;
    s32 dir;
    s32 clutBase;
    s16 tpageMode;
    s32 i;
    s16 rotZ;
    u16* pTexPositions;
    s32 spriteFlags;

    pFrames = pAnimPackage->pFrames;
    pBlock = (u8*)((mem_addr)((u16*)pFrames)[frameIndex] + (mem_addr)pFrames);
    scaled36 = pBlock[3] * pSpriteData->scale;
    hasWideOffsets = *pBlock & SPRITE_BLOCK_WIDE_OFFSETS;
    count = *pBlock & SPRITE_BLOCK_QUAD_COUNT_MASK;
    pOffsets = (u16*)(pBlock + 4);
    pEntry = pBlock + (count * 2 + 4);
    pFrameData = pSpriteData->pBase->pCurRenderFramesData;
    pOwner = pSpriteData;
    pSpriteData->height = scaled36 / 0x1000;
    pSpriteData->halfHeight = pBlock[1] * pSpriteData->scale / 0x1000;
    texY = (u8)pAnimPackage->tex.y;
    defaultMode = pSpriteData->blendMode;
    color = *(u32*)&pSpriteData->red;
    dir = 4;

    for (i = 0; i != count; i++, pEntry += 3) {
        pFrameData[i].deltaHeight = 0;
        pFrameData[i].deltaWidth = 0;
        pFrameData[i].swapY = 0;
    nextFlags:
        entryFlags = *pEntry;
        if (entryFlags & SPRITE_ENTRY_CONTROL) {
            pEntry++;
            if (entryFlags & SPRITE_ENTRY_TRANSFORM) {
                dir = entryFlags & SPRITE_ENTRY_DIRECTION_MASK;
                if (pSpriteData->pBase->pDirTransforms == 0) {
                    pSpriteData->pBase->pDirTransforms = HeapAlloc(sizeof(SpriteDirectionTransforms), 0);
                    SpriteClearDirTransforms(pSpriteData);
                }
                if (entryFlags & SPRITE_ENTRY_TRANSLATE) {
                    (dir + pSpriteData->pBase->pDirTransforms->dirTransforms)->translationX = *pEntry++;
                    (dir + pSpriteData->pBase->pDirTransforms->dirTransforms)->translationY = *pEntry++;
                }
                if (entryFlags & SPRITE_ENTRY_ROTATE) {
                    rotZ = *pEntry++ << 4;
                    (dir + pSpriteData->pBase->pDirTransforms->dirTransforms)->rotationZ = rotZ;
                } else {
                    (dir + pSpriteData->pBase->pDirTransforms->dirTransforms)->rotationZ = 0;
                }
            } else {
                if (entryFlags & SPRITE_ENTRY_SWAP_Y) {
                    pFrameData[i].swapY = 1;
                }
                if (entryFlags & SPRITE_ENTRY_DELTA_WIDTH) {
                    pFrameData[i].deltaWidth = *pEntry++;
                }
                if (entryFlags & SPRITE_ENTRY_DELTA_HEIGHT) {
                    pFrameData[i].deltaHeight = *pEntry++;
                }
            }
            goto nextFlags;
        }

        pSprite = (u8*)(*pOffsets++ + (mem_addr)pFrames);
        spriteFlags = *pSprite;
        if (spriteFlags & 1) {
            pFrameData[i].is8Bit = 1;
            texX = (pAnimPackage->tex.x & 0x3F) >> 1;
        } else {
            pFrameData[i].is8Bit = 0;
            texX = (pAnimPackage->tex.x & 0x3F) >> 2;
        }

        tpageMode = (*pEntry >> 4) & 3;
        clutBase = *pEntry & 0xF;
        pFrameData[i].colorAndCode = color;
        if (tpageMode == 0) {
            tpageMode = defaultMode;
        }
        if (tpageMode != 0) {
            ((u8*)&pFrameData[i])[0x13] |= SPRITE_PRIM_SEMI_TRANS;
            tpageMode--;
        }

        if ((spriteFlags >> 4) & 1) {
            pSprite++;
            spriteFlags |= *pSprite << 8;
            pSlotPairs = g_SpriteVramSlotPair;
            pTexEntry = (SVEC2*)((mem_addr)pSlotPairs + ((spriteFlags << 1) & 0x1C));
            pFrameData[i].texPage = GetTPage(spriteFlags & 1, tpageMode, pTexEntry->x, pTexEntry->y);
            pFrameData[i].clutID = GetClut((spriteFlags >> 1) & 0xF0, ((spriteFlags >> 9) & 0xF) + 0x1CC);
        } else {
            if (SPRITE_BITS(pOwner)->hasFieldAnimState == 1 &&
                (pTexPositions = (u16*)pOwner->pAnimState->pTexPositions) != 0) {
                pTexPosition = (u16*)(((spriteFlags << 1) & 0x1C) + (mem_addr)pTexPositions);
                texY = pTexPosition[1] & 0xFF;
                texX = (pTexPosition[0] & 0x3F) >> 2;
                pFrameData[i].texPage = getTPage(spriteFlags & 1, tpageMode, pTexPosition[0], (s16)pTexPosition[1]);
            } else {
                pFrameData[i].texPage = getTPage(spriteFlags & 1, tpageMode,
                    pAnimPackage->tex.x + ((spriteFlags << 5) & 0x1C0), pAnimPackage->tex.y);
            }
            pFrameData[i].clutID = getClut(pAnimPackage->clut.x + clutBase * 16, pAnimPackage->clut.y);
        }

        pFrameData[i].direction = dir;
        pFrameData[i].texX = texX + pSprite[1];
        pFrameData[i].texY = texY + pSprite[2];
        pFrameData[i].width = pSprite[3];
        pFrameData[i].height = pSprite[4];
        pFrameData[i].swapX = *pEntry >> 6;

        if (hasWideOffsets != 0) {
            pFrameData[i].tileX = pEntry[1] | ((s8)pEntry[2] << 8);
            pFrameData[i].tileY = pEntry[3] | ((s8)pEntry[4] << 8);
            pEntry += 2;
        } else {
            pFrameData[i].tileX = (s8)pEntry[1];
            pFrameData[i].tileY = (s8)pEntry[2];
        }
    }
    pSpriteData->quadCount = i;
}

void SpriteBuildFrame(SpriteData* pSpriteData, s32 animFrame, SpriteAnimPackage* pAnimPackage) {
    SpriteFrameData* pFrameData;
    SVEC2 tex;
    SpriteFrameRect rect;
    u8* pFrames;
    u32 defaultMode;
    u32 color;
    s32 texX4;
    s32 texX8;
    s32 texY;
    u32 count;
    u8 hasWideOffsets;
    u8* pBlock;
    u8* pSprite;
    u8* pEntry;
    u16* pPalette;
    u16* pDescriptor;
    SVEC2* pTexRect;
    u8 entryFlags;
    s32 spriteFlags;
    s32 scaled36;
    u32 vramWidth;
    s32 dir;
    s32 clutBase;
    s32 texX;
    s32 frameX;
    s16 tpageMode;
    s32 i;
    s16 rotZ;

    pSpriteData->frameQueued = 0;
    pSpriteData->skipsDroppedFrameTransforms = 0;
    pFrames = pAnimPackage->pFrames;
    pFrameData = pSpriteData->pBase->pCurRenderFramesData;
    if (animFrame < (*(u16*)pFrames & SPRITE_FRAMES_COUNT_MASK) + 1) {
        if (pSpriteData->paletteDirty) {
            pSpriteData->paletteDirty = 0;
            pPalette = pAnimPackage->pPalette;
            if (*pPalette != 0) {
                rect.x = pAnimPackage->clut.x;
                rect.y = pAnimPackage->clut.y;
                rect.w = *pPalette << 4;
                rect.h = 1;
                GfxQueueImageTransfer(
                    (u_long*)&pPalette[*pPalette * (pSpriteData->paletteIndex << 4) + 2],
                    pAnimPackage->clut.x, pAnimPackage->clut.y, (s16)(*pPalette << 4), 1);
            }
        }
        if (*(u16*)pFrames & SPRITE_FRAMES_RESIDENT) {
            SpriteBuildResidentFrame(pSpriteData, animFrame, pAnimPackage);
            return;
        }
        pBlock = (u8*)((mem_addr)((u16*)pFrames)[animFrame] + (mem_addr)pFrames);
        tex = ((SpriteAnimPackage*)pSpriteData->pVramData)->tex;
        if (pSpriteData->animType == SPRITE_ANIM_TYPE_VRAM_SLOT) {
            SpriteNextVramSlot(&tex, pBlock[4]);
        }
        scaled36 = pBlock[3] * pSpriteData->scale;
        hasWideOffsets = *pBlock & SPRITE_BLOCK_WIDE_OFFSETS;
        count = *pBlock & SPRITE_BLOCK_QUAD_COUNT_MASK;
        pDescriptor = (u16*)(pBlock + 6);
        pEntry = pBlock + (count * 4 + 6);
        pSpriteData->height = scaled36 / 0x1000;
        pSpriteData->halfHeight = pBlock[1] * pSpriteData->scale / 0x1000;
        defaultMode = pSpriteData->blendMode;
        texX4 = (tex.x & 0x3F) << 2;
        texX8 = (tex.x & 0x3F) << 1;
        texY = (u8)tex.y;
        color = *(u32*)&pSpriteData->red;
        dir = 4;

        for (i = 0; i != count; i++, pEntry += 3) {
            pFrameData[i].deltaHeight = 0;
            pFrameData[i].deltaWidth = 0;
            pFrameData[i].swapY = 0;
        nextFlags:
            entryFlags = *pEntry;
            if (entryFlags & SPRITE_ENTRY_CONTROL) {
                pEntry++;
                if (entryFlags & SPRITE_ENTRY_TRANSFORM) {
                    if (pSpriteData->pBase->pDirTransforms == 0) {
                        pSpriteData->pBase->pDirTransforms = HeapAlloc(sizeof(SpriteDirectionTransforms), 0);
                        SpriteClearDirTransforms(pSpriteData);
                    }
                    dir = entryFlags & SPRITE_ENTRY_DIRECTION_MASK;
                    if (entryFlags & SPRITE_ENTRY_TRANSLATE) {
                        (dir + pSpriteData->pBase->pDirTransforms->dirTransforms)->translationX = *pEntry++;
                        (dir + pSpriteData->pBase->pDirTransforms->dirTransforms)->translationY = *pEntry++;
                    }
                    if (entryFlags & SPRITE_ENTRY_ROTATE) {
                        rotZ = *pEntry++ << 4;
                        (dir + pSpriteData->pBase->pDirTransforms->dirTransforms)->rotationZ = rotZ;
                    } else {
                        (dir + pSpriteData->pBase->pDirTransforms->dirTransforms)->rotationZ = 0;
                    }
                } else {
                    if (entryFlags & SPRITE_ENTRY_SWAP_Y) {
                        pFrameData[i].swapY = 1;
                    }
                    if (entryFlags & SPRITE_ENTRY_DELTA_WIDTH) {
                        pFrameData[i].deltaWidth = *pEntry++;
                    }
                    if (entryFlags & SPRITE_ENTRY_DELTA_HEIGHT) {
                        pFrameData[i].deltaHeight = *pEntry++;
                    }
                }
                goto nextFlags;
            }

            pSprite = (u8*)(pDescriptor[0] * 4 + (mem_addr)pFrames);
            frameX = pDescriptor[1] & 0x1F;
            rect.x = frameX;
            rect.y = (pDescriptor[1] >> 5) & 0x3F;
            pDescriptor += 2;
            spriteFlags = *(u16*)(pSprite + 2);
            if (spriteFlags & 1) {
                vramWidth = pSprite[0] >> 1;
                texX = texX8 + frameX * 2;
                pFrameData[i].is8Bit = 1;
            } else {
                vramWidth = pSprite[0] >> 2;
                texX = texX4 + frameX * 4;
                pFrameData[i].is8Bit = 0;
            }
            pFrameData[i].texX = texX;
            pFrameData[i].direction = dir;
            pFrameData[i].texY = rect.y + texY;
            pFrameData[i].width = pSprite[0];
            pFrameData[i].height = pSprite[1];
            pFrameData[i].swapX = *pEntry >> 6;

            tpageMode = (*pEntry >> 4) & 3;
            clutBase = *pEntry & 0xF;
            pFrameData[i].colorAndCode = color;
            if (tpageMode == 0) {
                tpageMode = defaultMode;
            }
            if (tpageMode != 0) {
                ((u8*)&pFrameData[i])[0x13] |= SPRITE_PRIM_SEMI_TRANS;
                tpageMode--;
            }
            pFrameData[i].texPage = getTPage(spriteFlags & 1, tpageMode, tex.x, tex.y);
            pFrameData[i].clutID = GetClut(pAnimPackage->clut.x + clutBase * 16, pAnimPackage->clut.y);
            GfxQueueImageTransfer((u_long*)(pSprite + 4), (s16)(tex.x + rect.x), (s16)(tex.y + rect.y), vramWidth, pSprite[1]);

            if (hasWideOffsets != 0) {
                pFrameData[i].tileX = pEntry[1] | ((s8)pEntry[2] << 8);
                pFrameData[i].tileY = pEntry[3] | ((s8)pEntry[4] << 8);
                pEntry += 2;
            } else {
                pFrameData[i].tileX = (s8)pEntry[1];
                pFrameData[i].tileY = (s8)pEntry[2];
            }
        }
        pSpriteData->quadCount = i;
        GfxQueueImageTransfer(0, tex.x, tex.y, pBlock[4], pBlock[5]);
    }
}

void SpriteLoadGteTransform(SpriteData* pSpriteData) {
    SVECTOR position;
    VECTOR vec;
    MATRIX* pMatrix;
    s32 xOffset;
    s32 yOffset;

    if ((g_IsBattle != 0) || (g_GfxSpritesUseBaseMatrix != 0)) {
        SpriteUpdateTransformMatrix(pSpriteData);
    }

    yOffset = (s8)pSpriteData->pBase->offsetY;
    yOffset <<= pSpriteData->coordShift;
    xOffset = (s8)pSpriteData->pBase->offsetX;
    xOffset <<= pSpriteData->coordShift;

    if (SPRITE_BITS(pSpriteData)->mirrored) {
        xOffset = -xOffset;
    }

    yOffset = yOffset * pSpriteData->scale / 0x1000;
    xOffset = xOffset * pSpriteData->scale / 0x1000;

    position.vx = pSpriteData->position.x >> 0x10;
    position.vy = pSpriteData->position.y >> 0x10;
    position.vz = pSpriteData->position.z >> 0x10;
    ApplyMatrix(&g_GfxBaseMatrix, &position, &vec);
    pMatrix = &pSpriteData->pBase->transformMatrix;
    pMatrix->t[0] = g_GfxBaseMatrix.t[0] + vec.vx + xOffset;
    pMatrix->t[1] = g_GfxBaseMatrix.t[1] + vec.vy + yOffset;
    pMatrix->t[2] = g_GfxBaseMatrix.t[2] + vec.vz;
    SetRotMatrix(pMatrix);
    SetTransMatrix(pMatrix);
}

void SpriteDrawFrame(SpriteData* pSpriteData, void* pOt) {
    SpriteLoadGteTransform(pSpriteData);
    SpriteDrawFrameQuads(pSpriteData, pOt);

    if (pSpriteData->hasShadow) {
        SpriteDrawShadow(pSpriteData, pOt);
    }
}

void SpriteDrawFrameKeepTop(SpriteData* pSpriteData, void* pOt, s32 clipY) {
    SpriteLoadGteTransform(pSpriteData);
    SpriteDrawFrameQuadsTop(pSpriteData, pOt, clipY);

    if (pSpriteData->hasShadow) {
        SpriteDrawShadow(pSpriteData, pOt);
    }
}

void SpriteDrawFrameKeepBottom(SpriteData* pSpriteData, void* pOt, s32 clipY) {
    SpriteLoadGteTransform(pSpriteData);
    SpriteDrawFrameQuadsBottom(pSpriteData, pOt, clipY);

    if (pSpriteData->hasShadow) {
        SpriteDrawShadow(pSpriteData, pOt);
    }
}

extern SVECTOR g_SpriteShadowCorners[4];
extern u16 g_SpritePlaneMasks[16];

// Retail's frame has 12 unused bytes before the out-depth; `unused` and depth[0] stand in
// for whatever the original declared there.
void SpriteDrawFrameQuads(SpriteData* pSpriteData, void* pOrderingEntry) {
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
    s32 lastDirection;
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

    flipX = SPRITE_BITS(pSpriteData)->mirrored;
    offsetY = (s8)pSpriteData->pBase->offsetY;
    offsetY = offsetY << pSpriteData->coordShift;
    offsetX = (s8)pSpriteData->pBase->offsetX;
    offsetX = offsetX << pSpriteData->coordShift;
    pFrameData = pSpriteData->pBase->pCurRenderFramesData;
    if (flipX) {
        offsetX = -offsetX;
    }
    count = pSpriteData->quadCount;
    lastDirection = -1;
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
        if (lastDirection != pFrameData[i].direction) {
            lastDirection = pFrameData[i].direction;
            visible = (g_SpritePlaneMasks[lastDirection] & pSpriteData->hiddenPlanes) == 0;
            if (pSpriteData->pBase->pDirTransforms != NULL &&
                (pTransform = (SpriteDirectionTransform*)(lastDirection * sizeof(SpriteDirectionTransform) +
                    (mem_addr)pSpriteData->pBase->pDirTransforms),
                 pTransform->translationX != 0 || pTransform->translationY != 0 || pTransform->rotationZ != 0)) {
                n = pSpriteData->coordShift;
                transY = (s8)pTransform->translationY;
                transX = (s8)pTransform->translationX;
                transY <<= n;
                transX <<= n;
                if (pSpriteData->flipX) {
                    transX = -transX;
                }
                transY = transY * pSpriteData->scale / 0x1000;
                transX = transX * pSpriteData->scale / 0x1000;
                rot.vx = pTransform->rotationX;
                rot.vy = ((SpriteDirectionTransform*)(lastDirection * sizeof(SpriteDirectionTransform) +
                                                     (mem_addr)pSpriteData->pBase->pDirTransforms))->rotationY;
                rot.vz = ((SpriteDirectionTransform*)(lastDirection * sizeof(SpriteDirectionTransform) +
                                                     (mem_addr)pSpriteData->pBase->pDirTransforms))->rotationZ;
                if (pSpriteData->flipX) {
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
        width = (s16)(pFrameData[i].width + (s8)pFrameData[i].deltaWidth) << pSpriteData->coordShift;
        height = (s16)(pFrameData[i].height + (s8)pFrameData[i].deltaHeight) << pSpriteData->coordShift;
        tileX = pFrameData[i].tileX << pSpriteData->coordShift;
        tileY = pFrameData[i].tileY << pSpriteData->coordShift;
        drawWidth = width;
        drawHeight = height;
        drawTileX = tileX;
        drawTileY = tileY;
        if (pSpriteData->flipX) {
            drawWidth = -width;
            drawTileX = -tileX;
        }
        if (pSpriteData->flipY) {
            drawHeight = -height;
            drawTileY = -tileY;
        }

        if (!pFrameData[i].swapX) {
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

        if (!pFrameData[i].swapY) {
            g_SpriteQuadCorners[0].vy = drawTileY;
            g_SpriteQuadCorners[1].vy = drawTileY;
            g_SpriteQuadCorners[2].vy = drawTileY + drawHeight;
            g_SpriteQuadCorners[3].vy = drawTileY + drawHeight;
        } else {
            g_SpriteQuadCorners[0].vy = drawTileY + drawHeight;
            g_SpriteQuadCorners[1].vy = drawTileY + drawHeight;
            g_SpriteQuadCorners[2].vy = drawTileY;
            g_SpriteQuadCorners[3].vy = drawTileY;
        }

        g_SpriteQuadCorners[0].vy -= offsetY;
        g_SpriteQuadCorners[1].vy -= offsetY;
        g_SpriteQuadCorners[2].vy -= offsetY;
        g_SpriteQuadCorners[3].vy -= offsetY;
        g_SpriteQuadCorners[0].vx -= offsetX;
        g_SpriteQuadCorners[1].vx -= offsetX;
        g_SpriteQuadCorners[2].vx -= offsetX;
        g_SpriteQuadCorners[3].vx -= offsetX;
        RotTransPers4(&g_SpriteQuadCorners[0], &g_SpriteQuadCorners[1], &g_SpriteQuadCorners[2], &g_SpriteQuadCorners[3], (long*)&pPrim->x0, (long*)&pPrim->x1,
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

        if (pSpriteData->offsetsOtByPlane) {
            pOt = (u_long*)((u8*)pOrderingEntry - lastDirection * 4);
            addPrim(pOt, pPrim);
        } else {
            addPrim((u_long*)pOrderingEntry, pPrim);
        }
    } while (++i != pSpriteData->quadCount);
}

void SpriteDrawShadow(SpriteData* pSpriteData, u_long* pOt) {
    MATRIX mat;
    SVECTOR vec;
    VECTOR vecResult;
    VECTOR scale;
    SpriteFrameData* pFrameData;
    POLY_FT4* pPrim;
    s32 lastDirection;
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

    pFrameData = pSpriteData->pBase->pCurRenderFramesData;
    lastDirection = -1;
    if ((u8*)g_GfxCurWorkBuffer + pSpriteData->quadCount * sizeof(POLY_FT4) >= (u8*)g_GfxCurWorkBufferEnd) {
        return;
    }

    for (i = 0; i != pSpriteData->quadCount; i++) {
        if (lastDirection != pFrameData[i].direction) {
            lastDirection = pFrameData[i].direction;
            visible = (g_SpritePlaneMasks[lastDirection] & pSpriteData->hiddenPlanes) == 0;
        }
        if (visible == 0) {
            continue;
        }

        width = (s16)(pFrameData[i].width + (s8)pFrameData[i].deltaWidth) << pSpriteData->coordShift;
        height = (s16)(pFrameData[i].height + (s8)pFrameData[i].deltaHeight) << pSpriteData->coordShift;
        tileX = pFrameData[i].tileX << pSpriteData->coordShift;
        tileY = pFrameData[i].tileY << pSpriteData->coordShift;
        drawWidth = width;
        drawHeight = height;
        drawTileX = tileX;
        drawTileY = tileY;

        if (pSpriteData->flipX) {
            drawWidth = -width;
            drawTileX = -tileX;
        }
        if (pSpriteData->flipY != pFrameData[i].swapY) {
            drawHeight = -height;
            drawTileY = -tileY;
        }

        if (!pFrameData[i].swapX) {
            g_SpriteShadowCorners[0].vx = drawTileX;
            g_SpriteShadowCorners[1].vx = drawTileX + drawWidth;
            g_SpriteShadowCorners[2].vx = drawTileX + drawWidth;
            g_SpriteShadowCorners[3].vx = drawTileX;
        } else {
            g_SpriteShadowCorners[0].vx = drawTileX + drawWidth;
            g_SpriteShadowCorners[1].vx = drawTileX;
            g_SpriteShadowCorners[2].vx = drawTileX;
            g_SpriteShadowCorners[3].vx = drawTileX + drawWidth;
        }

        if (!pFrameData[i].swapY) {
            g_SpriteShadowCorners[2].vz = drawTileY + drawHeight;
            g_SpriteShadowCorners[3].vz = drawTileY + drawHeight;
            g_SpriteShadowCorners[0].vz = drawTileY;
            g_SpriteShadowCorners[1].vz = drawTileY;
        } else {
            g_SpriteShadowCorners[2].vz = drawTileY;
            g_SpriteShadowCorners[3].vz = drawTileY;
            g_SpriteShadowCorners[0].vz = drawTileY + drawHeight;
            g_SpriteShadowCorners[1].vz = drawTileY + drawHeight;
        }

        pPrim = g_GfxCurWorkBuffer;
        g_GfxCurWorkBuffer = pPrim + 1;
        setPolyFT4(pPrim);
        setRGB0(pPrim, 0, 0, 0);

        RotAverage4(&g_SpriteShadowCorners[0], &g_SpriteShadowCorners[1], &g_SpriteShadowCorners[2], &g_SpriteShadowCorners[3], (long*)&pPrim->x0, (long*)&pPrim->x1,
            (long*)&pPrim->x3, (long*)&pPrim->x2, &depth, &flag);

        pPrim->y0 = pPrim->y1 = (s16)(pPrim->y0 + pPrim->y1) / 2;
        pPrim->y2 = pPrim->y3 = (s16)(pPrim->y2 + pPrim->y3) / 2;
        pPrim->tpage = pFrameData[i].texPage;
        pPrim->clut = pFrameData[i].clutID;
        setUVWH(pPrim, pFrameData[i].texX, pFrameData[i].texY, pFrameData[i].width - 1, pFrameData[i].height - 1);

        addPrim(pOt, pPrim);
    }
}

s32 SpriteAnimPackageTestFlag8000(u8* pFlags) {
    return pFlags[1] >> 7;
}

s32 SpriteAnimPackageGetFrameCount(u16* pFlags) {
    return (*pFlags >> 9) & 0x3F;
}

void SpriteDrawFrameQuadsTop(SpriteData* pSpriteData, u_long* pOt, s32 depth) {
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

    depth <<= pSpriteData->coordShift;
    count = pSpriteData->quadCount;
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
        width <<= pSpriteData->coordShift;
        height <<= pSpriteData->coordShift;
        tileX <<= pSpriteData->coordShift;
        tileY <<= pSpriteData->coordShift;
        if (pSpriteData->flipX) {
            width = -width;
            tileX = -tileX;
        }
        if (pSpriteData->flipY) {
            height = -height;
            tileY = -tileY;
        }

        if (!pFrameData[i].swapX) {
            g_SpriteQuadCorners[0].vx = tileX;
            g_SpriteQuadCorners[1].vx = tileX + width;
            g_SpriteQuadCorners[2].vx = tileX + width;
            g_SpriteQuadCorners[3].vx = tileX;
        } else {
            g_SpriteQuadCorners[0].vx = tileX + width;
            g_SpriteQuadCorners[1].vx = tileX;
            g_SpriteQuadCorners[2].vx = tileX;
            g_SpriteQuadCorners[3].vx = tileX + width;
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

        if (!pFrameData[i].swapY) {
            g_SpriteQuadCorners[0].vy = tileY;
            g_SpriteQuadCorners[1].vy = tileY;
            g_SpriteQuadCorners[2].vy = tileY + height;
            g_SpriteQuadCorners[3].vy = tileY + height;
        } else {
            g_SpriteQuadCorners[0].vy = tileY + height;
            g_SpriteQuadCorners[1].vy = tileY + height;
            g_SpriteQuadCorners[2].vy = tileY;
            g_SpriteQuadCorners[3].vy = tileY;
        }

        RotAverage4(&g_SpriteQuadCorners[0], &g_SpriteQuadCorners[1], &g_SpriteQuadCorners[2],
            &g_SpriteQuadCorners[3], (long*)&pPrim->x0, (long*)&pPrim->x1, (long*)&pPrim->x3,
            (long*)&pPrim->x2, &zDepth, &flag);

        clip >>= pSpriteData->coordShift;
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
    } while (++i != pSpriteData->quadCount);
}

void SpriteDrawFrameQuadsBottom(SpriteData* pSpriteData, u_long* pOt, s32 depth) {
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

    depth <<= pSpriteData->coordShift;
    count = pSpriteData->quadCount;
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
        width <<= pSpriteData->coordShift;
        height <<= pSpriteData->coordShift;
        tileX <<= pSpriteData->coordShift;
        tileY <<= pSpriteData->coordShift;
        if (pSpriteData->flipX) {
            width = -width;
            tileX = -tileX;
        }
        if (pSpriteData->flipY) {
            height = -height;
            tileY = -tileY;
        }

        if (!pFrameData[i].swapX) {
            g_SpriteQuadCorners[0].vx = tileX;
            g_SpriteQuadCorners[1].vx = tileX + width;
            g_SpriteQuadCorners[2].vx = tileX + width;
            g_SpriteQuadCorners[3].vx = tileX;
        } else {
            g_SpriteQuadCorners[0].vx = tileX + width;
            g_SpriteQuadCorners[1].vx = tileX;
            g_SpriteQuadCorners[2].vx = tileX;
            g_SpriteQuadCorners[3].vx = tileX + width;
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

        if (!pFrameData[i].swapY) {
            g_SpriteQuadCorners[0].vy = tileY;
            g_SpriteQuadCorners[1].vy = tileY;
            g_SpriteQuadCorners[2].vy = tileY + height;
            g_SpriteQuadCorners[3].vy = tileY + height;
        } else {
            g_SpriteQuadCorners[0].vy = tileY + height;
            g_SpriteQuadCorners[1].vy = tileY + height;
            g_SpriteQuadCorners[2].vy = tileY;
            g_SpriteQuadCorners[3].vy = tileY;
        }

        RotAverage4(&g_SpriteQuadCorners[0], &g_SpriteQuadCorners[1], &g_SpriteQuadCorners[2],
            &g_SpriteQuadCorners[3], (long*)&pPrim->x0, (long*)&pPrim->x1, (long*)&pPrim->x3,
            (long*)&pPrim->x2, &zDepth, &flag);

        clip >>= pSpriteData->coordShift;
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
    } while (++i != pSpriteData->quadCount);
}

// .sdata
s16 g_SpriteVramSlotRow;
s16 g_SpriteVramSlotXOffset;

SVEC2* SpriteNextVramSlot(SVEC2* pDest, s32 amount) {
    SVEC2 pos;
    u16 offset;

    if (g_SpriteVramSlotXOffset + amount >= SPRITE_VRAM_SLOT_ROW_WIDTH + 1) {
        g_SpriteVramSlotXOffset = 0;
        g_SpriteVramSlotRow++;
        if (g_SpriteVramSlotRow >= SPRITE_VRAM_SLOT_ROW_COUNT) {
            g_SpriteVramSlotRow = 0;
        }
    }
    offset = g_SpriteVramSlotXOffset;
    pos.x = offset + SPRITE_VRAM_SLOT_X;
    pos.y = g_SpriteVramSlotRow * SPRITE_VRAM_SLOT_ROW_HEIGHT + SPRITE_VRAM_SLOT_Y;
    *pDest = pos;
    g_SpriteVramSlotXOffset = offset + amount;
    return pDest;
}

// Frame and animation tables are a u16 header followed by u16 byte offsets from the
// table's start.
static inline u16* SpriteOffsetTableEntry(u16* pTable, s32 index) {
    return (u16*)(pTable[index + 1] + (mem_addr)pTable);
}

void SpriteGetFirstFrameExtents(SpriteData* pSpriteData, s32 unusedIndex, s32* pOutX, s32* pOutY, s32* pOutZ) {
    SpriteAnimPackage* pPackage;
    u16* pFrames;
    u16* pTable;
    u8* pFrame;
    s32 index;

    pPackage = pSpriteData->pVramData;
    pFrames = pPackage->pFrames;
    pTable = SpriteOffsetTableEntry((u16*)pPackage->pAnimations, 0);
    pFrame = (u8*)SpriteOffsetTableEntry(pTable, 1);

    index = pFrame[4];
    if (index != 0) {
        index--;
    }
    if (pFrames[index] < index) {
        index = 0;
    }
    pFrames = SpriteOffsetTableEntry(pFrames, index);

    *pOutY = ((u8*)pFrames)[3] * pSpriteData->scale / 0x1000;
    *pOutZ = ((u8*)pFrames)[1] * pSpriteData->scale / 0x1000;
    *pOutX = ((u8*)pFrames)[2] * pSpriteData->scale / 0x1000;
}

void SpriteRefreshFrameColors(SpriteData* pSpriteData) {
    SpriteFrameData* pFrameData;
    u32 color;
    s32 texPageBits;
    s32 i;
    SVEC2 tex;

    if (pSpriteData->type != SPRITE_TYPE_FRAMES) {
        return;
    }

    texPageBits = pSpriteData->blendMode;
    if (texPageBits != 0) {
        texPageBits--;
    }
    tex = ((SpriteAnimPackage*)pSpriteData->pVramData)->tex;
    pFrameData = pSpriteData->pBase->pCurRenderFramesData;
    color = *(u32*)&pSpriteData->red;
    for (i = 0; i != pSpriteData->quadCount; i++) {
        pFrameData[i].colorAndCode = color;
        pFrameData[i].texPage = ((u16)pFrameData[i].texPage & ~GFX_TPAGE_ABR_MASK) | (texPageBits << 5);
    }
}

void SpriteApplyDirTransforms(SpriteData* pSpriteData, s32 frameIndex, SpriteAnimPackage* pAnimPackage) {
    u16* pFrameOffsets;
    u8* pBlock;
    u8* pEntry;
    u8 flags;
    u8 hasWideOffsets;
    u32 count;
    u8 entryFlags;
    s16 rotZ;
    s32 dir;
    s32 i;

    pFrameOffsets = pAnimPackage->pFrames;
    // mem_addr arithmetic: the plain pointer form reassigns the base register (99.85%)
    pBlock = (u8*)(pFrameOffsets[frameIndex] + (mem_addr)pFrameOffsets);
    flags = *pBlock;
    i = 0;
    hasWideOffsets = flags & SPRITE_BLOCK_WIDE_OFFSETS;
    count = flags & SPRITE_BLOCK_QUAD_COUNT_MASK;
    pEntry = pBlock + (count * 2 + 4);
    if (count != 0) {
        for (;;) {
            entryFlags = *pEntry;
            if (entryFlags & SPRITE_ENTRY_CONTROL) {
                pEntry++;
                if (entryFlags & SPRITE_ENTRY_TRANSFORM) {
                    dir = entryFlags & SPRITE_ENTRY_DIRECTION_MASK;
                    if (pSpriteData->pBase->pDirTransforms == 0) {
                        pSpriteData->pBase->pDirTransforms = HeapAlloc(sizeof(SpriteDirectionTransforms), 0);
                        SpriteClearDirTransforms(pSpriteData);
                    }
                    // (dir + arr) keeps retail's offset-first addu; dirTransforms[dir] reverses it
                    if (entryFlags & SPRITE_ENTRY_TRANSLATE) {
                        (dir + pSpriteData->pBase->pDirTransforms->dirTransforms)->translationX = *pEntry++;
                        (dir + pSpriteData->pBase->pDirTransforms->dirTransforms)->translationY = *pEntry++;
                    }
                    if (entryFlags & SPRITE_ENTRY_ROTATE) {
                        rotZ = *pEntry++ << 4;
                        (dir + pSpriteData->pBase->pDirTransforms->dirTransforms)->rotationZ = rotZ;
                    } else {
                        (dir + pSpriteData->pBase->pDirTransforms->dirTransforms)->rotationZ = 0;
                    }
                } else {
                    if (entryFlags & SPRITE_ENTRY_DELTA_WIDTH) {
                        pEntry++;
                    }
                    if (entryFlags & SPRITE_ENTRY_DELTA_HEIGHT) {
                        pEntry++;
                    }
                }
            } else {
                if (hasWideOffsets != 0) {
                    pEntry += 2;
                }
                i++;
                if (i == count) {
                    break;
                }
                pEntry += 3;
            }
        }
    }
}

// Animation frame and tile data stuff
void SpriteApplyFrameDirTransforms(SpriteData* pSpriteData, s32 frameIndex, SpriteAnimPackage* pAnimPackage) {
    u8* pFrames;
    u8* pBlock;
    u8* pEntry;
    u16 header;
    u8 flags;
    u8 hasWideOffsets;
    u32 count;
    u8 entryFlags;
    s32 dir;
    s32 i;
    s16 rotZ;
    VECTOR vec; /* unused: retail keeps these 0x10 stack bytes */

    pFrames = pAnimPackage->pFrames;
    header = *(u16*)pFrames;
    if (frameIndex < (header & SPRITE_FRAMES_COUNT_MASK) + 1) {
        if (header & SPRITE_FRAMES_RESIDENT) {
            SpriteApplyDirTransforms(pSpriteData, frameIndex, pAnimPackage);
            return;
        }
        pBlock = (u8*)((mem_addr)((u16*)pFrames)[frameIndex] + (mem_addr)pFrames);
        flags = *pBlock;
        i = 0;
        hasWideOffsets = flags & SPRITE_BLOCK_WIDE_OFFSETS;
        count = flags & SPRITE_BLOCK_QUAD_COUNT_MASK;
        pEntry = pBlock + (count * 4 + 6);
        if (count != 0) {
            for (;;) {
                entryFlags = *pEntry;
                if (entryFlags & SPRITE_ENTRY_CONTROL) {
                    pEntry++;
                    if (entryFlags & SPRITE_ENTRY_TRANSFORM) {
                        if (pSpriteData->pBase->pDirTransforms == 0) {
                            pSpriteData->pBase->pDirTransforms = HeapAlloc(sizeof(SpriteDirectionTransforms), 0);
                            SpriteClearDirTransforms(pSpriteData);
                        }
                        dir = entryFlags & SPRITE_ENTRY_DIRECTION_MASK;
                        if (entryFlags & SPRITE_ENTRY_TRANSLATE) {
                            (dir + pSpriteData->pBase->pDirTransforms->dirTransforms)->translationX = *pEntry++;
                            (dir + pSpriteData->pBase->pDirTransforms->dirTransforms)->translationY = *pEntry++;
                        }
                        if (entryFlags & SPRITE_ENTRY_ROTATE) {
                            rotZ = *pEntry++ << 4;
                            (dir + pSpriteData->pBase->pDirTransforms->dirTransforms)->rotationZ = rotZ;
                        } else {
                            (dir + pSpriteData->pBase->pDirTransforms->dirTransforms)->rotationZ = 0;
                        }
                    } else {
                        if (entryFlags & SPRITE_ENTRY_DELTA_WIDTH) {
                            pEntry++;
                        }
                        if (entryFlags & SPRITE_ENTRY_DELTA_HEIGHT) {
                            pEntry++;
                        }
                    }
                } else {
                    if (hasWideOffsets != 0) {
                        pEntry += 2;
                    }
                    i++;
                    if (i == count) {
                        break;
                    }
                    pEntry += 3;
                }
            }
        }
    }
}
