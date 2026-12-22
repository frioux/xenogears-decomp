#include "common.h"
#include "system/menu.h"
#include "psyq/inline_c.h"

// Split out of system/temp2 at file 0x173A4 (config/slus_006.64.yaml): the original
// object that owned func_80026BA4 reached g_GfxCurWorkBuffer/g_GfxCurWorkBufferEnd
// with the assembler's ABSOLUTE expansion (lui %hi then lw %lo), i.e. neither symbol
// was in that TU's small data. include/system/animation.h declares both as tentative
// definitions, and maspsx rewrites every reference to a tentative definition to
// %gp_rel, which the matched neighbours (GfxQueueSpriteTileData, GfxSetRenderContext,
// SpriteDrawTile) need. One TU cannot produce both shapes, so this unit declares the
// two symbols extern and nothing else moves.
extern void* g_GfxCurWorkBuffer;
extern void* g_GfxCurWorkBufferEnd;

// Queues one semi-transparent textured quad per record of the dirent. This unit reaches
// g_GfxCurWorkBuffer absolutely (see the top of the file).
// Parked at 96.87% (552 bytes, 138/138 insns = retail). setXYWH/setUVWH and `y0` loaded
// before `x0` are what matched the saved registers. Residual (14 diff lines): retail loads
// texPageX straight into s1 (`lhu s1,22(a2)`; `andi s1,s1,0xffc0`) and shifts the lsb into
// v1; here it goes through u in v1 and the shift lands in v0. Plus `sw zero,20(sp)` /
// `li t1,4` swap around the beqz. Writing texPageX as one inline expression (as
// ResourceHelperGetSpriteList does) spills h instead of u: 83%. Loading u early, other
// casts/types for u/w/h/x0 and declaration order do not fix that.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/temp2_b", func_80026BA4);
#else
void func_80026BA4(MenuResourceDirectory* dir, u32 index, s32 x, s32 y, u_long* ot) {
    MenuResourceDirentTextureMetadata* pDirent;
    MenuResourceTextureMetadata* pData;
    POLY_FT4* pPrim;
    s32 i;
    s32 count;
    s32 x0;
    s32 y0;
    s32 w;
    s32 h;
    s32 v;
    s32 u_shifted;
    s32 texPageX_lsb;
    s32 texPageX;
    s32 texPageY;
    s32 texPageId;
    s32 u;

    pDirent = (MenuResourceDirentTextureMetadata*)(dir->offsets[index] + (unsigned)dir);
    count = pDirent->count;
    if ((u8*)((POLY_FT4*)g_GfxCurWorkBuffer + count) >= (u8*)g_GfxCurWorkBufferEnd) {
        return;
    }
    if (count == 0) {
        return;
    }

    for (i = 0; i != count; i++) {
        pData = &pDirent->data[i];
        pPrim = g_GfxCurWorkBuffer;
        g_GfxCurWorkBuffer = pPrim + 1;

        setlen(pPrim, 9);
        setcode(pPrim, 0x2D);

        u_shifted = pData->u << 0x10;
        if (pData->texPageId != 0) {
            texPageX_lsb = u_shifted >> 0x12;
        } else {
            texPageX_lsb = u_shifted >> 0x14;
        }
        u = pData->texPageX;
        texPageX = (s16)(u & 0xFFC0) + texPageX_lsb;
        texPageY = (s16)(pData->texPageY & 0xFF00) + pData->v;

        v = pData->v;
        texPageId = pData->texPageId;
        w = (s16)pData->width;
        h = (s16)pData->height;
        y0 = pData->y;
        x0 = (s16)pData->x;
        u = (s16)pData->u;

        pPrim->clut = GetClut(pData->clutX, pData->clutY);
        pPrim->tpage = GetTPage(texPageId, 0, texPageX, texPageY);

        setXYWH(pPrim, x0 + x, y0 + y, w, h);
        setUVWH(pPrim, u, v, w, h);

        AddPrim(ot, pPrim);
    }
}
#endif














// One sprite of a menu resource dirent, converted to screen space with its
// tpage/clut resolved. x/y stay unsigned: they are added to a screen offset.
typedef struct {
    /* 0x00 */ u16 x;
    /* 0x02 */ u16 y;
    /* 0x04 */ u8 u;
    /* 0x05 */ u8 v;
    /* 0x06 */ u8 width;
    /* 0x07 */ u8 height;
    /* 0x08 */ u16 unk8;
    /* 0x0A */ u16 tpage;
    /* 0x0C */ u16 clut;
    /* 0x0E */ u8 unkE[0xA];
} MenuResourceSprite; // Size: 0x18

// Converts the sprites of one dirent into out[]; returns the sprite count.
s32 ResourceHelperGetSpriteList(MenuResourceDirectory* dir, u32 index, MenuResourceSprite* out,
                  u16 x, u16 y) {
    MenuResourceDirentTextureMetadata* pDirent;
    MenuResourceTextureMetadata* pData;
    u32 count;
    u32 i;
    s32 u_shifted;
    s32 texPageX_lsb;
    s32 texPageId;
    s32 texPageX;
    s32 texPageY;

    pDirent = (MenuResourceDirentTextureMetadata*)(dir->offsets[index] + (mem_addr)dir);
    pData = pDirent->data;
    count = pDirent->count;
    for (i = 0; i != count; i++, pData++, out++) {
        u_shifted = pData->u << 0x10;
        if (pData->texPageId != 0) {
            texPageX_lsb = u_shifted >> 0x12;
        } else {
            texPageX_lsb = u_shifted >> 0x14;
        }
        texPageX = (s16)(pData->texPageX & 0xFFC0) + texPageX_lsb;
        texPageY = (s16)(pData->texPageY & 0xFF00) + pData->v;
        texPageId = pData->texPageId;
        out->clut = GetClut(pData->clutX, pData->clutY);
        out->tpage = GetTPage(texPageId, 1, texPageX, texPageY);
        out->u = pData->u;
        out->v = pData->v;
        out->width = pData->width;
        out->height = pData->height;
        out->x = pData->x + x;
        out->y = pData->y + y;
    }
    return count;
}

// Hand-written GTE palette fade (`addi`, `bne $zero`, unfilled delay slots).
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/temp2_b", func_80026F44);

// Hand-written GTE palette blend (`add`, `addi`).
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/temp2_b", func_80026FE8);
