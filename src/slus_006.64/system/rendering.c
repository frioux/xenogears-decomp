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


// SpriteFrameData's flag word at 0x14, as the bitfields the original assigns.
typedef struct {
    u8 unk0[0x14];
    u32 direction : 3;
    u32 unk3 : 1;
    u32 unk4 : 1;
    u32 unk5 : 1;
} SpriteFrameFlagsView;

// Finer splits of SpriteData's 0x3C and 0x40 flag words than SpriteBitsView has.
typedef struct {
    u8 unk0[0x3C];
    u32 unk3C_0 : 30;
    u32 paletteDirty : 1;
    u32 unk3C_31 : 1;
    u32 unk40_0 : 17;
    u32 unk40_17 : 1;
    u32 unk40_18 : 1;
    u32 unk40_19 : 1;
} SpriteDrawStateView;

// Allocate directions array
void SpriteEnsureDirTransforms(SpriteData* pSpriteData) {
    if (pSpriteData->pBase->pDirTransforms == 0) {
        pSpriteData->pBase->pDirTransforms = HeapAlloc(sizeof(SpriteDirectionTransforms), 0);
        SpriteClearDirTransforms(pSpriteData);
    }
}

// 99.09% under gcc-2.7.2-cdk-psx -O2 -G8 (1452 bytes, 363 insns = retail's size and count).
// The unit is a cdk unit (see the other parks here); under 2.7.2-psx scores are meaningless.
// Residual, all register names: pFrameData and the entry/sprite flag byte are swapped
// (retail s0 / s1), and the g_SpriteVramSlotPair base is in $t0 (retail $v1). Retail also
// forms `texX + pSprite[1]` in $v0; here `texX +=` is what ranks texX above pSpriteData.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/rendering", func_8001D53C);
#else
void func_8001D53C(SpriteData* pSpriteData, s32 index, SpriteAnimPackage* pAnimPackage) {
    SpriteFrameData* pFrameData;
    u8* pFrames;
    u16* pOffsets;
    u16 texY;
    u16 defaultMode;
    u32 color;
    u32 count;
    u8 unkFlag;
    SpriteData* pOwner;
    u8* pBlock;
    u8* pEntry;
    u8* pSprite;
    u16* pClutPair;
    SVEC2* pTexEntry;
    SVEC2* pSlotPairs;
    u8 entryFlags;
    s32 spriteFlags;
    s32 scaled36;
    s32 dir;
    s32 clutBase;
    s32 texX;
    s16 tpageMode;
    s32 i;
    s16 rotZ;
    u16* pOverride;

    pFrames = pAnimPackage->pFrames;
    pBlock = (u8*)((mem_addr)((u16*)pFrames)[index] + (mem_addr)pFrames);
    scaled36 = pBlock[3] * pSpriteData->scale;
    unkFlag = *pBlock & 0x80;
    count = *pBlock & 0x3F;
    pOffsets = (u16*)(pBlock + 4);
    pEntry = pBlock + (count * 2 + 4);
    pFrameData = pSpriteData->pBase->pCurRenderFramesData;
    pOwner = pSpriteData;
    pSpriteData->field_0x36 = scaled36 / 0x1000;
    pSpriteData->field_0x38 = pBlock[1] * pSpriteData->scale / 0x1000;
    texY = (u8)pAnimPackage->tex.y;
    defaultMode = ((SpriteBitsView*)pSpriteData)->unk3C_5;
    color = *(u32*)&pSpriteData->red;
    dir = 4;

    for (i = 0; i != count; i++, pEntry += 3) {
        pFrameData[i].deltaHeight = 0;
        pFrameData[i].deltaWidth = 0;
        ((SpriteFrameFlagsView*)&pFrameData[i])->unk5 = 0;
        while (1) {
            entryFlags = *pEntry;
            if (!(entryFlags & 0x80)) {
                break;
            }
            pEntry++;
            if (entryFlags & 0x40) {
                dir = entryFlags & 7;
                if (pSpriteData->pBase->pDirTransforms == 0) {
                    pSpriteData->pBase->pDirTransforms = HeapAlloc(sizeof(SpriteDirectionTransforms), 0);
                    SpriteClearDirTransforms(pSpriteData);
                }
                if (entryFlags & 0x20) {
                    (dir + pSpriteData->pBase->pDirTransforms->dirTransforms)->translationX = *pEntry++;
                    (dir + pSpriteData->pBase->pDirTransforms->dirTransforms)->translationY = *pEntry++;
                }
                if (entryFlags & 0x10) {
                    rotZ = *pEntry++ << 4;
                    (dir + pSpriteData->pBase->pDirTransforms->dirTransforms)->rotationZ = rotZ;
                } else {
                    (dir + pSpriteData->pBase->pDirTransforms->dirTransforms)->rotationZ = 0;
                }
            } else {
                if (entryFlags & 4) {
                    ((SpriteFrameFlagsView*)&pFrameData[i])->unk5 = 1;
                }
                if (entryFlags & 1) {
                    pFrameData[i].deltaWidth = *pEntry++;
                }
                if (entryFlags & 2) {
                    pFrameData[i].deltaHeight = *pEntry++;
                }
            }
        }

        pSprite = (u8*)(*pOffsets++ + (mem_addr)pFrames);
        spriteFlags = *pSprite;
        if (spriteFlags & 1) {
            ((SpriteFrameFlagsView*)&pFrameData[i])->unk3 = 1;
            texX = (pAnimPackage->tex.x & 0x3F) >> 1;
        } else {
            ((SpriteFrameFlagsView*)&pFrameData[i])->unk3 = 0;
            texX = (pAnimPackage->tex.x & 0x3F) >> 2;
        }

        tpageMode = (*pEntry >> 4) & 3;
        clutBase = *pEntry & 0xF;
        pFrameData[i].colorAndCode = color;
        if (tpageMode == 0) {
            tpageMode = defaultMode;
        }
        if (tpageMode != 0) {
            ((u8*)&pFrameData[i])[0x13] |= 2;
            tpageMode--;
        }

        if ((spriteFlags >> 4) & 1) {
            pSlotPairs = g_SpriteVramSlotPair;
            pSprite++;
            spriteFlags |= *pSprite << 8;
            pTexEntry = (SVEC2*)((mem_addr)pSlotPairs + ((spriteFlags << 1) & 0x1C));
            pFrameData[i].texPage = GetTPage(spriteFlags & 1, tpageMode, pTexEntry->x, pTexEntry->y);
            pFrameData[i].clutID = GetClut((spriteFlags >> 1) & 0xF0, ((spriteFlags >> 9) & 0xF) + 0x1CC);
        } else {
            if (((SpriteBitsView*)pOwner)->unkA8_0 == 1 &&
                (pOverride = *(u16**)((u8*)pOwner->field_0x7C + 0x18)) != 0) {
                pClutPair = (u16*)(((spriteFlags << 1) & 0x1C) + (mem_addr)pOverride);
                texY = pClutPair[1] & 0xFF;
                texX = (pClutPair[0] & 0x3F) >> 2;
                pFrameData[i].texPage = getTPage(spriteFlags & 1, tpageMode, pClutPair[0], (s16)pClutPair[1]);
            } else {
                pFrameData[i].texPage = getTPage(spriteFlags & 1, tpageMode,
                    pAnimPackage->tex.x + ((spriteFlags << 5) & 0x1C0), pAnimPackage->tex.y);
            }
            pFrameData[i].clutID = getClut(pAnimPackage->clut.x + clutBase * 16, pAnimPackage->clut.y);
        }

        ((SpriteFrameFlagsView*)&pFrameData[i])->direction = dir;
        texX += pSprite[1];
        pFrameData[i].texX = texX;
        pFrameData[i].texY = texY + pSprite[2];
        pFrameData[i].width = pSprite[3];
        pFrameData[i].height = pSprite[4];
        ((SpriteFrameFlagsView*)&pFrameData[i])->unk4 = *pEntry >> 6;

        if (unkFlag != 0) {
            pFrameData[i].tileX = pEntry[1] | ((s8)pEntry[2] << 8);
            pFrameData[i].tileY = pEntry[3] | ((s8)pEntry[4] << 8);
            pEntry += 2;
        } else {
            pFrameData[i].tileX = (s8)pEntry[1];
            pFrameData[i].tileY = (s8)pEntry[2];
        }
    }
    ((SpriteBitsView*)pSpriteData)->unk40_2 = i;
}
#endif

// 99.13% under gcc-2.7.2-cdk-psx -O2 -G8 (1632 bytes, 408 insns = retail's size and count).
// The unit is a cdk unit; under 2.7.2-psx scores are meaningless. The frame (0x78) is right.
// Residual is two register swaps and nothing else: pFrameData / pEntry (retail s1 / s2)
// and dir / vramWidth (retail s5 / s4).
#ifndef NON_MATCHING
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/rendering", func_8001DAE8);
#else
void func_8001DAE8(SpriteData* pSpriteData, s32 animFrame, SpriteAnimPackage* pAnimPackage) {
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
    u8 unkFlag;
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

    ((SpriteDrawStateView*)pSpriteData)->unk40_17 = 0;
    ((SpriteDrawStateView*)pSpriteData)->unk40_19 = 0;
    pFrames = pAnimPackage->pFrames;
    pFrameData = pSpriteData->pBase->pCurRenderFramesData;
    if (animFrame < (*(u16*)pFrames & 0x1FF) + 1) {
        if (((SpriteDrawStateView*)pSpriteData)->paletteDirty) {
            ((SpriteDrawStateView*)pSpriteData)->paletteDirty = 0;
            pPalette = pAnimPackage->pPalette;
            if (*pPalette != 0) {
                rect.x = pAnimPackage->clut.x;
                rect.y = pAnimPackage->clut.y;
                rect.w = *pPalette << 4;
                rect.h = 1;
                GfxQueueImageTransfer(
                    (u_long*)&pPalette[*pPalette * (((SpriteBitsView*)pSpriteData)->unk3C_20 << 4) + 2],
                    pAnimPackage->clut.x, pAnimPackage->clut.y, (s16)(*pPalette << 4), 1);
            }
        }
        if (*(u16*)pFrames & 0x8000) {
            func_8001D53C(pSpriteData, animFrame, pAnimPackage);
            return;
        }
        pBlock = (u8*)((mem_addr)((u16*)pFrames)[animFrame] + (mem_addr)pFrames);
        tex = ((SpriteAnimPackage*)pSpriteData->pVramData)->tex;
        if (((SpriteBitsView*)pSpriteData)->animType == 0xE) {
            SpriteNextVramSlot(&tex, pBlock[4]);
        }
        scaled36 = pBlock[3] * pSpriteData->scale;
        unkFlag = *pBlock & 0x80;
        count = *pBlock & 0x3F;
        pDescriptor = (u16*)(pBlock + 6);
        pEntry = pBlock + (count * 4 + 6);
        pSpriteData->field_0x36 = scaled36 / 0x1000;
        pSpriteData->field_0x38 = pBlock[1] * pSpriteData->scale / 0x1000;
        defaultMode = ((SpriteBitsView*)pSpriteData)->unk3C_5;
        texX4 = (tex.x & 0x3F) << 2;
        texX8 = (tex.x & 0x3F) << 1;
        texY = (u8)tex.y;
        color = *(u32*)&pSpriteData->red;
        dir = 4;

        for (i = 0; i != count; i++, pEntry += 3) {
            pFrameData[i].deltaHeight = 0;
            pFrameData[i].deltaWidth = 0;
            ((SpriteFrameFlagsView*)&pFrameData[i])->unk5 = 0;
            while (1) {
                entryFlags = *pEntry;
                if (!(entryFlags & 0x80)) {
                    break;
                }
                pEntry++;
                if (entryFlags & 0x40) {
                    if (pSpriteData->pBase->pDirTransforms == 0) {
                        pSpriteData->pBase->pDirTransforms = HeapAlloc(sizeof(SpriteDirectionTransforms), 0);
                        SpriteClearDirTransforms(pSpriteData);
                    }
                    dir = entryFlags & 7;
                    if (entryFlags & 0x20) {
                        (dir + pSpriteData->pBase->pDirTransforms->dirTransforms)->translationX = *pEntry++;
                        (dir + pSpriteData->pBase->pDirTransforms->dirTransforms)->translationY = *pEntry++;
                    }
                    if (entryFlags & 0x10) {
                        rotZ = *pEntry++ << 4;
                        (dir + pSpriteData->pBase->pDirTransforms->dirTransforms)->rotationZ = rotZ;
                    } else {
                        (dir + pSpriteData->pBase->pDirTransforms->dirTransforms)->rotationZ = 0;
                    }
                } else {
                    if (entryFlags & 4) {
                        ((SpriteFrameFlagsView*)&pFrameData[i])->unk5 = 1;
                    }
                    if (entryFlags & 1) {
                        pFrameData[i].deltaWidth = *pEntry++;
                    }
                    if (entryFlags & 2) {
                        pFrameData[i].deltaHeight = *pEntry++;
                    }
                }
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
                ((SpriteFrameFlagsView*)&pFrameData[i])->unk3 = 1;
            } else {
                vramWidth = pSprite[0] >> 2;
                texX = texX4 + frameX * 4;
                ((SpriteFrameFlagsView*)&pFrameData[i])->unk3 = 0;
            }
            pFrameData[i].texX = texX;
            ((SpriteFrameFlagsView*)&pFrameData[i])->direction = dir;
            pFrameData[i].texY = rect.y + texY;
            pFrameData[i].width = pSprite[0];
            pFrameData[i].height = pSprite[1];
            ((SpriteFrameFlagsView*)&pFrameData[i])->unk4 = *pEntry >> 6;

            tpageMode = (*pEntry >> 4) & 3;
            clutBase = *pEntry & 0xF;
            pFrameData[i].colorAndCode = color;
            if (tpageMode == 0) {
                tpageMode = defaultMode;
            }
            if (tpageMode != 0) {
                ((u8*)&pFrameData[i])[0x13] |= 2;
                tpageMode--;
            }
            pFrameData[i].texPage = getTPage(spriteFlags & 1, tpageMode, tex.x, tex.y);
            pFrameData[i].clutID = GetClut(pAnimPackage->clut.x + clutBase * 16, pAnimPackage->clut.y);
            GfxQueueImageTransfer((u_long*)(pSprite + 4), (s16)(tex.x + rect.x), (s16)(tex.y + rect.y), vramWidth, pSprite[1]);

            if (unkFlag != 0) {
                pFrameData[i].tileX = pEntry[1] | ((s8)pEntry[2] << 8);
                pFrameData[i].tileY = pEntry[3] | ((s8)pEntry[4] << 8);
                pEntry += 2;
            } else {
                pFrameData[i].tileX = (s8)pEntry[1];
                pFrameData[i].tileY = (s8)pEntry[2];
            }
        }
        ((SpriteBitsView*)pSpriteData)->unk40_2 = i;
        GfxQueueImageTransfer(0, tex.x, tex.y, pBlock[4], pBlock[5]);
    }
}
#endif


extern MATRIX g_GfxBaseMatrix;
extern u8 g_IsBattle;
extern u8 g_GfxSpritesUseBaseMatrix;

// MATCHES (100%) with this body under gcc-2.7.2-cdk-psx -O2 -G8; needs this unit on the
// cdk compiler in gears.toml. Under 2.7.2-psx it cannot: the old 91% residual was the compiler.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/rendering", func_8001E148);
#else
void func_8001E148(SpriteData* pSpriteData) {
    SVECTOR position;
    VECTOR vec;
    MATRIX* pMatrix;
    s32 xOffset;
    s32 yOffset;

    if ((g_IsBattle != 0) || (g_GfxSpritesUseBaseMatrix != 0)) {
        SpriteUpdateTransformMatrix(pSpriteData);
    }

    yOffset = (s8)pSpriteData->pBase->offsetY;
    yOffset <<= ((SpriteBitsView*)pSpriteData)->unk40_8;
    xOffset = (s8)pSpriteData->pBase->offsetX;
    xOffset <<= ((SpriteBitsView*)pSpriteData)->unk40_8;

    if (((SpriteBitsView*)pSpriteData)->unkAC_2) {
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
#endif

void SpriteDrawFrame(SpriteData* pSpriteData, void* pArg) {
    func_8001E148(pSpriteData);
    func_8001E3D8(pSpriteData, pArg);

    if ((pSpriteData->field_0x3C_0 >> 2) & 1) {
        func_8001E9BC(pSpriteData, pArg);
    }
}

void SpriteDrawFrameKeepTop(SpriteData* pSpriteData, void* pArg1, void* pArg2) {
    func_8001E148(pSpriteData);
    func_8001EE88(pSpriteData, pArg1, pArg2);

    if ((pSpriteData->field_0x3C_0 >> 2) & 1) {
        func_8001E9BC(pSpriteData, pArg1);
    }
}

void SpriteDrawFrameKeepBottom(SpriteData* pSpriteData, void* pArg1, void* pArg2) {
    func_8001E148(pSpriteData);
    func_8001F1D4(pSpriteData, pArg1, pArg2);

    if ((pSpriteData->field_0x3C_0 >> 2) & 1) {
        func_8001E9BC(pSpriteData, pArg1);
    }
}


// GraphicsDrawPauseLetters and func_8001FB30 were built by a cdk-compiler TU;
// they live in system/rendering_pause_text.c, which carries that preset.
