#include "common.h"
#include "system/menu.h"
#include "psyq/inline_c.h"

// Not part of temp2: that file defines these two (%gp_rel), this one reaches them with %hi/%lo.
extern void* g_GfxCurWorkBuffer;
extern void* g_GfxCurWorkBufferEnd;

// Queues one semi-transparent textured quad per record of the dirent.
void GfxDrawResourceSprites(MenuResourceDirectory* dir, u32 index, s32 x, s32 y, u_long* ot) {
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
    s32 texPageX;
    s32 texPageY;
    s32 texPageId;
    s32 u;

    pDirent = (MenuResourceDirentTextureMetadata*)(dir->offsets[index] + (u32)dir);
    count = pDirent->count;
    if ((POLY_FT4*)g_GfxCurWorkBuffer + count >= (POLY_FT4*)g_GfxCurWorkBufferEnd) {
        return;
    }

    for (i = 0; i != count; i++) {
        pData = &pDirent->data[i];
        pPrim = g_GfxCurWorkBuffer;
        g_GfxCurWorkBuffer = pPrim + 1;

        setlen(pPrim, 9);
        setcode(pPrim, 0x2D);

        u = (s16)pData->u;
        u = pData->texPageId ? u >> 2 : u >> 4;
        texPageX = (s16)(pData->texPageX & 0xFFC0) + u;
        texPageY = (s16)(pData->texPageY & 0xFF00) + pData->v;
        v = pData->v;
        texPageId = pData->texPageId;
        w = (s16)pData->width;
        h = (s16)pData->height;
        x0 = (s16)pData->x;
        y0 = pData->y;
        u = (s16)pData->u;
        pPrim->clut = GetClut(pData->clutX, pData->clutY);
        pPrim->tpage = GetTPage(texPageId, 0, texPageX, texPageY);
        setXYWH(pPrim, x0 + x, y0 + y, w, h);
        setUVWH(pPrim, u, v, w, h);

        AddPrim(ot, pPrim);
    }
}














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
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/temp2_b", GfxFadePalette);

// Hand-written GTE palette blend (`add`, `addi`).
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/temp2_b", GfxBlendPalette);
