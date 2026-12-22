#include "common.h"

#include "menu/prim_buffer.h"
#include "menu/save_slot.h"
#include "system/menu.h"

// Byte sizes of the two menu scratch buffers this unit allocates: one prim block
// per character cell (g_Menu->pCellPrimBlocks) and g_Menu->pPrimBuffer.
#define MENU_CELL_PRIM_BLOCK_SIZE 344
#define MENU_PRIM_BUFFER_SIZE 11712

// Pixel size of one character cell: the quad extent and the vertex offsets
// MenuInitializeCellLinePrims writes.
#define MENU_CELL_SIZE 16

// VRAM rect of the glyph texture MenuClearGlyphTexture clears: 64x32 VRAM words,
// the 0x1000-byte 4bpp bitmap the glyphs are rasterised into.
#define MENU_GLYPH_TEXTURE_X 0x140
#define MENU_GLYPH_TEXTURE_Y 0xE0
#define MENU_GLYPH_TEXTURE_WIDTH 64
#define MENU_GLYPH_TEXTURE_HEIGHT 32

// One glyph's bitmap, the shape MenuCompressGlyphRows walks: 16 rows of 16
// one-byte pixels, each row compressed in place into its first 12 bytes.
#define MENU_GLYPH_ROW_COUNT 16
#define MENU_GLYPH_ROW_BYTES 16

// Length of a row after MenuCompressGlyphRows, and the most glyphs one chunk's
// glyph-code table holds.
#define MENU_GLYPH_COMPRESSED_ROW_BYTES 12
#define MENU_GLYPH_MAX_COUNT 64

// Bytes in the 4bpp glyph texture that is rasterised a glyph at a time and
// uploaded to the rect above.
#define MENU_GLYPH_TEXTURE_SIZE 0x1000

// Cells one row of the menu glyph atlas holds, the length of D_801E9994.
#define MENU_GLYPH_ATLAS_COLUMN_COUNT 21

// Glyphs one row of the glyph texture MenuBuildGlyphTexture renders into holds: a
// glyph's column in it is its index modulo this, its row the quotient.
#define MENU_GLYPH_TEXTURE_COLUMN_COUNT 16

// Shift-JIS code range MenuGetGlyphKromAddress sorts a glyph's first byte by: below
// the single-byte minimum there is no glyph, and the two-byte lead bytes start at
// the double-byte minimum.
#define MENU_GLYPH_SJIS_SINGLE_BYTE_MIN 0x20
#define MENU_GLYPH_SJIS_DOUBLE_BYTE_MIN 0x80

// Cell position in the menu glyph atlas: 21 cells per row, the row's y in
// D_801E99E8.
typedef struct {
    /* 0x0 */ u16 coord;
    /* 0x2 */ u16 pad2;
} MenuGlyphCellPos; // Size: 0x4

void MenuInitializePolyFt4(POLY_FT4* pPoly);
void MenuSetQuadVertices(SVECTOR* pVertices, u16 x, u16 y, u16 width, u16 height);

extern u16 g_MenuCellPrimXs[];
extern u16 g_MenuCellPrimYs[];

void MenuInitializeCellQuadPrims(s32 index) {
    MenuCellPrimBlock* pBlock;
    u16* pX;
    u16* pY;
    RECT rect;
    s32 i = 0;

    pBlock = (MenuCellPrimBlock*)g_Menu->pCellPrimBlocks[index];
    pX = &g_MenuCellPrimXs[index * 2];
    pY = &g_MenuCellPrimYs[index * 2];
    for (; i < MENU_RENDER_CONTEXT_COUNT; i++) {
        MenuInitializePolyFt4(&pBlock->quads[i]);
        setXY4(&pBlock->quads[i], pX[0], pY[0], pX[0] + MENU_CELL_SIZE, pY[0],
                   pX[0], pY[0] + MENU_CELL_SIZE, pX[0] + MENU_CELL_SIZE, pY[0] + MENU_CELL_SIZE);
        pBlock->quads[i].tpage = GetTPage(0, 0, 0x140, 0x80);
        SetPolyF4(&pBlock->shades[i]);
        setRGB0(&pBlock->shades[i], 0x80, 0x80, 0x80);
        SetSemiTrans(&pBlock->shades[i], 1);
        setXY4(&pBlock->shades[i], pX[0], pY[0], pX[0] + MENU_CELL_SIZE, pY[0],
                   pX[0], pY[0] + MENU_CELL_SIZE, pX[0] + MENU_CELL_SIZE, pY[0] + MENU_CELL_SIZE);
        MenuSetQuadVertices(pBlock->quadVerts, pX[0], pY[0], MENU_CELL_SIZE, MENU_CELL_SIZE);
    }
    rect.y = 0;
    rect.x = 0;
    rect.h = 0x100;
    rect.w = 0x100;
    SetDrawMode(&pBlock->drawModes[0], 0, 0, GetTPage(0, 2, 0x140, 0x80), &rect);
    SetDrawMode(&pBlock->drawModes[1], 0, 0, GetTPage(0, 2, 0x140, 0x80), &rect);
}

void MenuInitializeCellLinePrims(s32 index) {
    MenuCellPrimBlock* pBlock;
    u16* pX;
    u16* pY;
    s32 i;

    pBlock = (MenuCellPrimBlock*)g_Menu->pCellPrimBlocks[index];
    pX = &g_MenuCellPrimXs[index * 2];
    pY = &g_MenuCellPrimYs[index * 2];
    for (i = 0; i < MENU_RENDER_CONTEXT_COUNT; i++) {
        SetLineF3(&pBlock->lines[0][i]);
        setRGB0(&pBlock->lines[0][i], 0, 0xFF, 0);
        setXY3(&pBlock->lines[0][i], pX[0], pY[0], pX[0] + MENU_CELL_SIZE, pY[0], pX[0] + MENU_CELL_SIZE, pY[0] + MENU_CELL_SIZE);
        MenuSetQuadVertices(pBlock->lineVerts[0], pX[0], pY[0], MENU_CELL_SIZE, MENU_CELL_SIZE);
        SetLineF3(&pBlock->lines[1][i]);
        setRGB0(&pBlock->lines[1][i], 0, 0xFF, 0);
        setXY3(&pBlock->lines[1][i], pX[0], pY[0], pX[0], pY[0] + MENU_CELL_SIZE, pX[0] + MENU_CELL_SIZE, pY[0] + MENU_CELL_SIZE);
        MenuSetQuadVertices(pBlock->lineVerts[1], pX[0], pY[0], MENU_CELL_SIZE, MENU_CELL_SIZE);
    }
}
void MenuCreateCellPrimBlocks(void) {
    void* pMem;
    int i;

    for (i = 0; i < (s32)ARRAY_COUNT(g_Menu->pCellPrimBlocks); i++) {
        pMem = HeapAlloc(MENU_CELL_PRIM_BLOCK_SIZE, 0);
        g_Menu->pCellPrimBlocks[i] = pMem;
        bzero(pMem, MENU_CELL_PRIM_BLOCK_SIZE);
        MenuInitializeCellQuadPrims(i);
        MenuInitializeCellLinePrims(i);
    }
}
extern u16 g_MenuGlyphSjisTable[];
extern u8 g_MenuGlyphIsDoubleByte;

void MenuFreeCellPrimBlocks(void) {
    int i;

    for (i = 0; i < (s32)ARRAY_COUNT(g_Menu->pCellPrimBlocks); i++) {
        HeapFree(g_Menu->pCellPrimBlocks[i]);
    }
}
extern MenuGlyphCellPos D_801E9994[0x15];
extern MenuGlyphCellPos D_801E99E8[2];

void MenuInitializeGlyphQuadPrims(void) {
    MenuGlyphCellPos* pCellX;
    MenuGlyphCellPos* pCellY;
    s32 row;
    s32 col;
    s32 i;
    s32 j;

    for (i = 0, pCellX = D_801E9994, pCellY = D_801E99E8; i < (s32)ARRAY_COUNT(g_Menu->pCellPrimBlocks); i++) {
        for (j = 0; j < MENU_RENDER_CONTEXT_COUNT; j++) {
            MenuInitializePolyFt4(&((MenuPrimBuffer*)g_Menu->pPrimBuffer)->glyphQuads[i * 2 + j]);
            row = i / MENU_GLYPH_ATLAS_COLUMN_COUNT;
            col = i % MENU_GLYPH_ATLAS_COLUMN_COUNT;
            setXY4(&((MenuPrimBuffer*)g_Menu->pPrimBuffer)->glyphQuads[i * 2 + j],
                   pCellX[col].coord + row * 8, pCellY[row].coord,
                   pCellX[col].coord + row * 8 + 0xC, pCellY[row].coord,
                   pCellX[col].coord + row * 8, pCellY[row].coord + 0x10,
                   pCellX[col].coord + row * 8 + 0xC, pCellY[row].coord + 0x10);
            setUV4(&((MenuPrimBuffer*)g_Menu->pPrimBuffer)->glyphQuads[i * 2 + j],
                   (i % MENU_GLYPH_TEXTURE_COLUMN_COUNT) * 0x10, (i / MENU_GLYPH_TEXTURE_COLUMN_COUNT) * 0x10 - 0x20,
                   (i % MENU_GLYPH_TEXTURE_COLUMN_COUNT) * 0x10 + 0xC, (i / MENU_GLYPH_TEXTURE_COLUMN_COUNT) * 0x10 - 0x20,
                   (i % MENU_GLYPH_TEXTURE_COLUMN_COUNT) * 0x10, (i / MENU_GLYPH_TEXTURE_COLUMN_COUNT) * 0x10 - 0x11,
                   (i % MENU_GLYPH_TEXTURE_COLUMN_COUNT) * 0x10 + 0xC, (i / MENU_GLYPH_TEXTURE_COLUMN_COUNT) * 0x10 - 0x11);
            ((MenuPrimBuffer*)g_Menu->pPrimBuffer)->glyphQuads[i * 2 + j].tpage = GetTPage(0, 0, 0x140, 0x80);
            ((MenuPrimBuffer*)g_Menu->pPrimBuffer)->glyphQuads[i * 2 + j].clut = GetClut(0, 0x1C0);
        }
    }
}

extern u16 D_801E99F0[];
extern u16 D_801E99F8[];

void MenuInitializeSlotHighlightPrims(void) {
    u16* pX;
    s32 i;

    for (i = 0, pX = D_801E99F0; i < MENU_RENDER_CONTEXT_COUNT; i++) {
        MenuInitializePolyFt4(&((MenuPrimBuffer*)g_Menu->pPrimBuffer)->slotHighlightQuads[i]);
        setXY4(&((MenuPrimBuffer*)g_Menu->pPrimBuffer)->slotHighlightQuads[i],
               pX[0], D_801E99F8[0], pX[0] + 0x20, D_801E99F8[0],
               pX[0], D_801E99F8[0] + 0x20, pX[0] + 0x20, D_801E99F8[0] + 0x20);
        ((MenuPrimBuffer*)g_Menu->pPrimBuffer)->slotHighlightQuads[i].tpage = GetTPage(0, 0, 0x140, 0x80);
        SetPolyG4(&((MenuPrimBuffer*)g_Menu->pPrimBuffer)->slotHighlightShades[i]);
        setRGB0(&((MenuPrimBuffer*)g_Menu->pPrimBuffer)->slotHighlightShades[i], 0x80, 0, 0x80);
        setRGB1(&((MenuPrimBuffer*)g_Menu->pPrimBuffer)->slotHighlightShades[i], 0, 0, 0x80);
        setRGB2(&((MenuPrimBuffer*)g_Menu->pPrimBuffer)->slotHighlightShades[i], 0x10, 0, 0x10);
        setRGB3(&((MenuPrimBuffer*)g_Menu->pPrimBuffer)->slotHighlightShades[i], 0, 0, 0x10);
        setXY4(&((MenuPrimBuffer*)g_Menu->pPrimBuffer)->slotHighlightShades[i],
               0, 0x4A, 0x140, 0x4A,
               0, 0x8A, 0x140, 0x8A);
    }
}

extern s32 g_MenuSlotResourceXs[];
extern s32 g_MenuSlotResourceYs[];
extern s32 g_MenuSlotResourceIds[];
extern u32 g_MenuSlotNameTextureX[];
extern u8 g_MenuSlotNameTextureY[];
extern u16 g_SystemPalette1;
void MenuSetFt4QuadVertices(POLY_FT4* pPoly, u_short x, u_short y, u_char u, u_char v, s32 width, s32 height);

// Lays out the three party slots' label glyphs, highlight quad and name texture.
// The (u16)Xs[0] / Ys[0] reads (word arrays, truncated at the call) keep the
// vertex arguments evaluated after the quad address, as retail does.
#define SLOT (((MenuPrimBuffer*)g_Menu->pPrimBuffer)->slots[j])
void func_801E61B0(void) {
    s32 i;
    s32 j;
    s32 textureX;
    u8 count;
    for (j = 0; j < 3; j++) {
        SLOT.labelGlyphCount = 0;
        for (i = 0; i < 9; i++) {
            if (g_MenuSlotResourceIds[i] != 0xFFFF) {
                count = SLOT.labelGlyphCount;
                SLOT.labelGlyphCount +=
                    func_8002675C(g_Menu->resources, g_MenuSlotResourceIds[i],
                                  &SLOT.labelGlyphs[count][0],
                                  g_Menu->renderContext, j * 0x50 + g_MenuSlotResourceXs[i],
                                  g_MenuSlotResourceYs[i], 0x1000);
            }
        }
        SLOT.labelRenderContext = (u_char)g_Menu->renderContext;
        MenuInitializePolyFt4(&SLOT.highlight[g_Menu->renderContext]);
        SLOT.highlight[g_Menu->renderContext].tpage = GetTPage(0, 0, 0x180, 0);
        SLOT.highlight[g_Menu->renderContext].clut = g_SystemPalette1;
        textureX = g_MenuSlotNameTextureX[j];
        MenuSetFt4QuadVertices(&SLOT.highlight[g_Menu->renderContext],
                               (u16)g_MenuSlotResourceXs[0] + j * 0x50,
                               (u16)g_MenuSlotResourceYs[0] + 7, (textureX << 2) & 0xFC,
                               g_MenuSlotNameTextureY[j * 4], 0x48, 0xD);
        SLOT.highlightRenderContext = (u_char)g_Menu->renderContext;
    }
}
#undef SLOT

void MenuAllocatePrimBuffer(void) {
    void* pMem;
    u32 unk[2]; // unused: the original frame has 8 bytes of locals we cannot express

    pMem = HeapAlloc(MENU_PRIM_BUFFER_SIZE, 0);
    g_Menu->pPrimBuffer = pMem;
    bzero(pMem, MENU_PRIM_BUFFER_SIZE);
    MenuInitializeGlyphQuadPrims();
    MenuInitializeSlotHighlightPrims();
}

void MenuFreePrimBuffer(void) {
    HeapFree(g_Menu->pPrimBuffer);
    g_Menu->pManager->characterWindowBuilt = FALSE;
}
void MenuClearGlyphTexture(void) {
    RECT rect;

    rect.x = MENU_GLYPH_TEXTURE_X;
    rect.y = MENU_GLYPH_TEXTURE_Y;
    rect.w = MENU_GLYPH_TEXTURE_WIDTH;
    rect.h = MENU_GLYPH_TEXTURE_HEIGHT;
    ClearImage(&rect, 0, 0, 0);
    g_Menu->pManager->characterWindowBuilt = FALSE;
}
void MenuCompressGlyphRows(u8* p) {
    int i;

    for (i = 0; i < MENU_GLYPH_ROW_COUNT; i++) {
        p[i * MENU_GLYPH_ROW_BYTES + 0x0] = p[i * MENU_GLYPH_ROW_BYTES + 0x0];
        p[i * MENU_GLYPH_ROW_BYTES + 0x1] = p[i * MENU_GLYPH_ROW_BYTES + 0x1] | p[i * MENU_GLYPH_ROW_BYTES + 0x2];
        p[i * MENU_GLYPH_ROW_BYTES + 0x2] = p[i * MENU_GLYPH_ROW_BYTES + 0x3];
        p[i * MENU_GLYPH_ROW_BYTES + 0x3] = p[i * MENU_GLYPH_ROW_BYTES + 0x4];
        p[i * MENU_GLYPH_ROW_BYTES + 0x4] = p[i * MENU_GLYPH_ROW_BYTES + 0x5] | p[i * MENU_GLYPH_ROW_BYTES + 0x6];
        p[i * MENU_GLYPH_ROW_BYTES + 0x5] = p[i * MENU_GLYPH_ROW_BYTES + 0x7];
        p[i * MENU_GLYPH_ROW_BYTES + 0x6] = p[i * MENU_GLYPH_ROW_BYTES + 0x8];
        p[i * MENU_GLYPH_ROW_BYTES + 0x7] = p[i * MENU_GLYPH_ROW_BYTES + 0x9] | p[i * MENU_GLYPH_ROW_BYTES + 0xA];
        p[i * MENU_GLYPH_ROW_BYTES + 0x8] = p[i * MENU_GLYPH_ROW_BYTES + 0xB];
        p[i * MENU_GLYPH_ROW_BYTES + 0x9] = p[i * MENU_GLYPH_ROW_BYTES + 0xC];
        p[i * MENU_GLYPH_ROW_BYTES + 0xA] = p[i * MENU_GLYPH_ROW_BYTES + 0xD] | p[i * MENU_GLYPH_ROW_BYTES + 0xE];
        p[i * MENU_GLYPH_ROW_BYTES + 0xB] = p[i * MENU_GLYPH_ROW_BYTES + 0xF];
    }
}
s32 MenuGetGlyphKromAddress(u8* p) {
    u8 hi;
    u8 lo;

    hi = p[0];
    lo = p[1];
    g_MenuGlyphIsDoubleByte = TRUE;
    if (hi < MENU_GLYPH_SJIS_DOUBLE_BYTE_MIN) {
        if (hi >= MENU_GLYPH_SJIS_SINGLE_BYTE_MIN) {
            lo = *(u8*)&g_MenuGlyphSjisTable[hi];
            hi = g_MenuGlyphSjisTable[hi] >> 8;
            g_MenuGlyphIsDoubleByte = FALSE;
        } else {
            hi = 0x81;
            lo = 0x40;
            g_MenuGlyphIsDoubleByte = FALSE;
        }
    }
    return Krom2RawAdd((hi << 8) | lo);
}
void MenuBuildGlyphTexture(s32 index) {
    u8* pGlyphBits;
    u8* pBits;
    u16* pTexture;
    u8* pSrc;
    u16* pGlyph;
    s32 kromAddress;
    RECT rect;
    s32 i;
    s32 count;
    s32 row;
    s32 col;

    pBits = HeapAlloc(MENU_GLYPH_ROW_COUNT * MENU_GLYPH_ROW_BYTES, 1);
    pTexture = HeapAlloc(MENU_GLYPH_TEXTURE_SIZE, 1);
    bzero(pTexture, MENU_GLYPH_TEXTURE_SIZE);
    count = 0;
    pSrc = &g_Menu->menuUnk2->chunks[index].pad0[4];
    for (i = 0; i < 0x20; i++) {
        if (*pSrc == 0) {
            break;
        }
        pGlyphBits = pBits;
        kromAddress = MenuGetGlyphKromAddress(pSrc);
        if (kromAddress != -1) {
            pGlyph = (u16*)kromAddress;
            for (row = 0; row < MENU_GLYPH_ROW_COUNT; row++) {
                for (col = 7; col >= 0; col--) {
                    *pGlyphBits++ = (*pGlyph >> col) & 1;
                }
                for (col = 0xF; col >= 8; col--) {
                    *pGlyphBits++ = (*pGlyph >> col) & 1;
                }
                pGlyph++;
            }
            MenuCompressGlyphRows(pBits);
            for (row = 0; row < MENU_GLYPH_ROW_COUNT; row++) {
                for (col = 0; col < MENU_GLYPH_COMPRESSED_ROW_BYTES; col++) {
                    pTexture[row * 0x40 + col / 4 + (i % MENU_GLYPH_TEXTURE_COLUMN_COUNT) * 4 +
                             (i / MENU_GLYPH_TEXTURE_COLUMN_COUNT) * 0x400] |=
                        pBits[row * MENU_GLYPH_ROW_BYTES + col] << ((col % 4) * 4);
                }
            }
        }
        pSrc++;
        count++;
        if (g_MenuGlyphIsDoubleByte != 0) {
            pSrc++;
            count++;
        }
        if (count >= MENU_GLYPH_MAX_COUNT) {
            break;
        }
    }
    rect.x = MENU_GLYPH_TEXTURE_X;
    rect.y = MENU_GLYPH_TEXTURE_Y;
    rect.w = MENU_GLYPH_TEXTURE_WIDTH;
    rect.h = MENU_GLYPH_TEXTURE_HEIGHT;
    LoadImage(&rect, (u_long*)pTexture);
    DrawSync(0);
    HeapFree(pBits);
    HeapFree(pTexture);
}
s32 func_8002675C(MenuResourceDirectory* pDir, u32 index, POLY_FT4* pPrims, s32 context, s32 x, s32 y, s32 scale);
void MenuSetPlayTimeDigits(u32 value);

extern s32 g_MenuPlayTimeQuadXs[];
extern s32 D_801E9FE4[];

void MenuBuildPlayTimePrims(MenuSaveSlot* pSave) {
    s32 i;

    func_8002675C(g_Menu->resources, 0xEE, ((MenuPrimBuffer*)g_Menu->pPrimBuffer)->playTimeGlyphs[0],
                  g_Menu->renderContext, g_MenuPlayTimeQuadXs[0], 0x7A, 0x1000);
    func_8002675C(g_Menu->resources, 0xEE, ((MenuPrimBuffer*)g_Menu->pPrimBuffer)->playTimeGlyphs[2],
                  g_Menu->renderContext, D_801E9FE4[0], 0x7A, 0x1000);
    MenuSetPlayTimeDigits(*(u32*)pSave);
    for (i = 0; i < (s32)ARRAY_COUNT(g_Menu->playTimeDigitIds); i++) {
        func_8002675C(g_Menu->resources, g_Menu->playTimeDigitIds[i], ((MenuPrimBuffer*)g_Menu->pPrimBuffer)->playTimeGlyphs[i + 4],
                      g_Menu->renderContext, g_MenuPlayTimeQuadXs[i + 2], 0x7A, 0x1000);
    }
    func_8002675C(g_Menu->resources, 0x17, ((MenuPrimBuffer*)g_Menu->pPrimBuffer)->unk2C7C[0], g_Menu->renderContext, 0x8,
                  0x66, 0x1000);
    func_8002675C(g_Menu->resources, 0x32, ((MenuPrimBuffer*)g_Menu->pPrimBuffer)->unk2C7C[1], g_Menu->renderContext, 0x10,
                  0x66, 0x1000);
    func_8002675C(g_Menu->resources, (pSave->index + 1) / 10, ((MenuPrimBuffer*)g_Menu->pPrimBuffer)->unk2C7C[2],
                  g_Menu->renderContext, 0x10, 0x6E, 0x1000);
    func_8002675C(g_Menu->resources, (pSave->index + 1) % 10, ((MenuPrimBuffer*)g_Menu->pPrimBuffer)->unk2C7C[3],
                  g_Menu->renderContext, 0x18, 0x6E, 0x1000);
}

extern u32 g_MenuSlotSpriteX[];
extern u32 g_MenuSlotSpriteY[];

void MenuDrawSlotSprite(u8 slot, MenuSaveSlot* pSave) {
    func_8002675C(g_Menu->resources, pSave->characterIds[slot] + MENU_TEX_CHARACTER_PORTRAITS_SMALL,
                  ((MenuPrimBuffer*)g_Menu->pPrimBuffer)->slots[slot].portrait, g_Menu->renderContext,
                  g_MenuSlotSpriteX[slot], g_MenuSlotSpriteY[slot], 0x1000);
}
