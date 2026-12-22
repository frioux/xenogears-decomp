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


// .sdata
s16 g_SpriteVramSlotRow;
s16 g_SpriteVramSlotXOffset;

// Tail of system/rendering (from SpriteNextVramSlot at file 0xFD30), on the same preset
// as the head; split so system/rendering keeps its name.
SVEC2* SpriteNextVramSlot(SVEC2* pDest, s32 amount) {
    SVEC2 pos;
    u16 offset;

    if (g_SpriteVramSlotXOffset + amount >= 0x41) {
        g_SpriteVramSlotXOffset = 0;
        g_SpriteVramSlotRow++;
        if (g_SpriteVramSlotRow >= 3) {
            g_SpriteVramSlotRow = 0;
        }
    }
    offset = g_SpriteVramSlotXOffset;
    pos.x = offset + 0x300;
    pos.y = g_SpriteVramSlotRow * 0x40 + 0x140;
    *pDest = pos;
    g_SpriteVramSlotXOffset = offset + amount;
    return pDest;
}

// MATCHES (100%) with this body under gcc-2.7.2-cdk-psx -O2 -G8; needs this unit on
// the cdk compiler in gears.toml (with func_8001F6B0; the unit's other three C
// functions also match under cdk). Under gcc-2.7.2-psx: 96.64%, 240 bytes of 244.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/rendering_b", func_8001F5BC);
#else
// Frame and animation tables are a u16 header followed by u16 byte offsets from the
// table's start.
static inline u16* SpriteOffsetTableEntry(u16* pTable, s32 index) {
    return (u16*)(pTable[index + 1] + (mem_addr)pTable);
}

void func_8001F5BC(SpriteData* pSpriteData, s32 unusedIndex, s32* pOutX, s32* pOutY, s32* pOutZ) {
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
#endif

// The low byte of SpriteData's 0x40 flag word: retail reads the frame count with
// lbu, which a u8 bitfield gives and SpriteBitsView's u32 one does not.
typedef struct {
    u8 unk0[0x40];
    u8 unk40_0 : 2;
    u8 frameCount : 6;
} SpriteFrameCountView;

// MATCHES (100%) with this body under gcc-2.7.2-cdk-psx -O2 -G8; needs this unit on
// the cdk compiler in gears.toml. Under gcc-2.7.2-psx: 95.50%, 164 bytes of 160 (the
// pCurRenderFramesData load coalesces onto its base register, costing a move).
#ifndef NON_MATCHING
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/rendering_b", func_8001F6B0);
#else
void func_8001F6B0(SpriteData* pSpriteData) {
    SpriteFrameData* pFrameData;
    u32 color;
    s32 texPageBits;
    s32 i;
    SVEC2 tex;

    if (((SpriteBitsView*)pSpriteData)->type != 1) {
        return;
    }

    texPageBits = ((SpriteBitsView*)pSpriteData)->unk3C_5;
    if (texPageBits != 0) {
        texPageBits--;
    }
    tex = ((SpriteAnimPackage*)pSpriteData->pVramData)->tex;
    pFrameData = pSpriteData->pBase->pCurRenderFramesData;
    color = *(u32*)&pSpriteData->red;
    for (i = 0; i != ((SpriteFrameCountView*)pSpriteData)->frameCount; i++) {
        pFrameData[i].colorAndCode = color;
        pFrameData[i].texPage = ((u16)pFrameData[i].texPage & 0xFF9F) | (texPageBits << 5);
    }
}
#endif

void SpriteApplyDirTransforms(SpriteData* pSpriteData, s32 index, SpriteAnimPackage* pAnimPackage) {
    u16* pFrameOffsets;
    u8* pBlock;
    u8* pEntry;
    u8 flags;
    u8 unkFlag;
    u32 count;
    u8 entryFlags;
    s16 rotZ;
    s32 dir;
    s32 i;

    pFrameOffsets = pAnimPackage->pFrames;
    // mem_addr arithmetic: the plain pointer form reassigns the base register (99.85%)
    pBlock = (u8*)(pFrameOffsets[index] + (mem_addr)pFrameOffsets);
    flags = *pBlock;
    i = 0;
    unkFlag = flags & 0x80;
    count = flags & 0x3F;
    pEntry = pBlock + (count * 2 + 4);
    if (count != 0) {
        for (;;) {
            entryFlags = *pEntry;
            if (entryFlags & 0x80) {
                pEntry++;
                if (entryFlags & 0x40) {
                    dir = entryFlags & 7;
                    if (pSpriteData->pBase->pDirTransforms == 0) {
                        pSpriteData->pBase->pDirTransforms = HeapAlloc(sizeof(SpriteDirectionTransforms), 0);
                        SpriteClearDirTransforms(pSpriteData);
                    }
                    // (dir + arr) keeps retail's offset-first addu; dirTransforms[dir] reverses it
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
                    if (entryFlags & 1) {
                        pEntry++;
                    }
                    if (entryFlags & 2) {
                        pEntry++;
                    }
                }
            } else {
                if (unkFlag != 0) {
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
void SpriteApplyFrameDirTransforms(SpriteData* pSpriteData, s32 index, SpriteAnimPackage* pAnimPackage) {
    u8* pFrames;
    u8* pBlock;
    u8* pEntry;
    u16 header;
    u8 flags;
    u8 unkFlag;
    u32 count;
    u8 entryFlags;
    s32 dir;
    s32 i;
    s16 rotZ;
    VECTOR vec; /* unused: retail keeps these 0x10 stack bytes */

    pFrames = pAnimPackage->pFrames;
    header = *(u16*)pFrames;
    if (index < (header & 0x1FF) + 1) {
        if (header & 0x8000) {
            SpriteApplyDirTransforms(pSpriteData, index, pAnimPackage);
            return;
        }
        pBlock = (u8*)((mem_addr)((u16*)pFrames)[index] + (mem_addr)pFrames);
        flags = *pBlock;
        i = 0;
        unkFlag = flags & 0x80;
        count = flags & 0x3F;
        pEntry = pBlock + (count * 4 + 6);
        if (count != 0) {
            for (;;) {
                entryFlags = *pEntry;
                if (entryFlags & 0x80) {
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
                        if (entryFlags & 1) {
                            pEntry++;
                        }
                        if (entryFlags & 2) {
                            pEntry++;
                        }
                    }
                } else {
                    if (unkFlag != 0) {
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
