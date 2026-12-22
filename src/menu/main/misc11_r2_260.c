#include "common.h"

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

// Byte-identical to retail under gcc 2.6.0 (572 bytes, word for word). gcc 2.7.2's
// loop.c moves the POLY_F4 colour 0x80 out of the loop whatever the C says
// (threshold * savings * lifetime 28*1*3 = 84 >= the loop's 83 instructions), which
// also costs the extra $s8 save and 8 bytes, so this run of the file is 2.6.0.
void MenuInitializeCellQuadPrims(s32 index) {
    u8* pBase;
    u16* pX;
    u16* pY;
    RECT rect;
    s32 i = 0;
    s32 offset;

    pX = &g_MenuCellPrimXs[index * 2];
    pBase = (u8*)g_Menu->pCellPrimBlocks[index];
    pY = &g_MenuCellPrimYs[index * 2];
    offset = 0xB0;
    for (; i < MENU_RENDER_CONTEXT_COUNT; i++) {
        MenuInitializePolyFt4((POLY_FT4*)(pBase + i * 0x28));
        ((POLY_FT4*)(pBase + i * 0x28))->x0 = pX[0];
        ((POLY_FT4*)(pBase + i * 0x28))->y0 = pY[0];
        ((POLY_FT4*)(pBase + i * 0x28))->x1 = pX[0] + MENU_CELL_SIZE;
        ((POLY_FT4*)(pBase + i * 0x28))->y1 = pY[0];
        ((POLY_FT4*)(pBase + i * 0x28))->x2 = pX[0];
        ((POLY_FT4*)(pBase + i * 0x28))->y2 = pY[0] + MENU_CELL_SIZE;
        ((POLY_FT4*)(pBase + i * 0x28))->x3 = pX[0] + MENU_CELL_SIZE;
        ((POLY_FT4*)(pBase + i * 0x28))->y3 = pY[0] + MENU_CELL_SIZE;
        ((POLY_FT4*)(pBase + i * 0x28))->tpage = GetTPage(0, 0, 0x140, 0x80);
        SetPolyF4((POLY_F4*)(pBase + offset));
        ((POLY_F4*)(pBase + i * 0x18 + 0xB0))->r0 = 0x80;
        ((POLY_F4*)(pBase + i * 0x18 + 0xB0))->g0 = 0x80;
        ((POLY_F4*)(pBase + i * 0x18 + 0xB0))->b0 = 0x80;
        SetSemiTrans((POLY_F4*)(pBase + offset), 1);
        ((POLY_F4*)(pBase + i * 0x18 + 0xB0))->x0 = pX[0];
        ((POLY_F4*)(pBase + i * 0x18 + 0xB0))->y0 = pY[0];
        ((POLY_F4*)(pBase + i * 0x18 + 0xB0))->x1 = pX[0] + MENU_CELL_SIZE;
        ((POLY_F4*)(pBase + i * 0x18 + 0xB0))->y1 = pY[0];
        ((POLY_F4*)(pBase + i * 0x18 + 0xB0))->x2 = pX[0];
        ((POLY_F4*)(pBase + i * 0x18 + 0xB0))->y2 = pY[0] + MENU_CELL_SIZE;
        ((POLY_F4*)(pBase + i * 0x18 + 0xB0))->x3 = pX[0] + MENU_CELL_SIZE;
        ((POLY_F4*)(pBase + i * 0x18 + 0xB0))->y3 = pY[0] + MENU_CELL_SIZE;
        offset += 0x18;
        MenuSetQuadVertices((SVECTOR*)(pBase + 0xE0), pX[0], pY[0], MENU_CELL_SIZE, MENU_CELL_SIZE);
    }
    rect.y = 0;
    rect.x = 0;
    rect.h = 0x100;
    rect.w = 0x100;
    SetDrawMode((DR_MODE*)(pBase + 0x140), 0, 0, GetTPage(0, 2, 0x140, 0x80), &rect);
    SetDrawMode((DR_MODE*)(pBase + 0x14C), 0, 0, GetTPage(0, 2, 0x140, 0x80), &rect);
}

void MenuInitializeCellLinePrims(s32 index) {
    u8* pBase;
    u16* pX;
    u16* pY;
    s32 offA;
    s32 offB;
    s32 i;

    pBase = (u8*)g_Menu->pCellPrimBlocks[index];
    pX = &g_MenuCellPrimXs[index * 2];
    pY = &g_MenuCellPrimYs[index * 2];
    for (i = 0; i < MENU_RENDER_CONTEXT_COUNT; i++) {
        offA = i * 0x18 + 0x50;
        offB = i * 0x18 + 0x80;
        SetLineF3((LINE_F3*)(pBase + offA));
        ((LINE_F3*)(pBase + i * 0x18 + 0x50))->r0 = 0;
        ((LINE_F3*)(pBase + i * 0x18 + 0x50))->g0 = 0xFF;
        ((LINE_F3*)(pBase + i * 0x18 + 0x50))->b0 = 0;
        ((LINE_F3*)(pBase + i * 0x18 + 0x50))->x0 = pX[0];
        ((LINE_F3*)(pBase + i * 0x18 + 0x50))->y0 = pY[0];
        ((LINE_F3*)(pBase + i * 0x18 + 0x50))->x1 = pX[0] + MENU_CELL_SIZE;
        ((LINE_F3*)(pBase + i * 0x18 + 0x50))->y1 = pY[0];
        ((LINE_F3*)(pBase + i * 0x18 + 0x50))->x2 = pX[0] + MENU_CELL_SIZE;
        ((LINE_F3*)(pBase + i * 0x18 + 0x50))->y2 = pY[0] + MENU_CELL_SIZE;
        MenuSetQuadVertices((SVECTOR*)(pBase + 0x100), pX[0], pY[0], MENU_CELL_SIZE, MENU_CELL_SIZE);
        SetLineF3((LINE_F3*)(pBase + offB));
        ((LINE_F3*)(pBase + i * 0x18 + 0x80))->r0 = 0;
        ((LINE_F3*)(pBase + i * 0x18 + 0x80))->g0 = 0xFF;
        ((LINE_F3*)(pBase + i * 0x18 + 0x80))->b0 = 0;
        ((LINE_F3*)(pBase + i * 0x18 + 0x80))->x0 = pX[0];
        ((LINE_F3*)(pBase + i * 0x18 + 0x80))->y0 = pY[0];
        ((LINE_F3*)(pBase + i * 0x18 + 0x80))->x1 = pX[0];
        ((LINE_F3*)(pBase + i * 0x18 + 0x80))->y1 = pY[0] + MENU_CELL_SIZE;
        ((LINE_F3*)(pBase + i * 0x18 + 0x80))->x2 = pX[0] + MENU_CELL_SIZE;
        ((LINE_F3*)(pBase + i * 0x18 + 0x80))->y2 = pY[0] + MENU_CELL_SIZE;
        MenuSetQuadVertices((SVECTOR*)(pBase + 0x120), pX[0], pY[0], MENU_CELL_SIZE, MENU_CELL_SIZE);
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

// Byte-identical to retail under gcc 2.6.0 (708 bytes): only 2.6.0's local-alloc
// coalesces the multiply-high temp with the quotient pseudo, so the mfhi lands in
// $a1 as retail has it instead of $t0.
void MenuInitializeGlyphQuadPrims(void) {
    MenuGlyphCellPos* pCellX;
    MenuGlyphCellPos* pCellY;
    s32 offsetTmp;
    s32 offset;
    s32 row;
    s32 col;
    s32 i;
    s32 j;

    for (i = 0, pCellX = D_801E9994, pCellY = D_801E99E8;
         i < (s32)ARRAY_COUNT(g_Menu->pCellPrimBlocks); i++) {
        for (j = 0; j < MENU_RENDER_CONTEXT_COUNT; j++) {
            offsetTmp = (i * 2 + j) * 0x28;
            offset = offsetTmp;
            MenuInitializePolyFt4((POLY_FT4*)(offset + (u32)g_Menu->pPrimBuffer));
            row = i / MENU_GLYPH_ATLAS_COLUMN_COUNT;
            col = i - row * MENU_GLYPH_ATLAS_COLUMN_COUNT;
            ((POLY_FT4*)(offset + (u32)g_Menu->pPrimBuffer))->x0 =
                pCellX[col].coord + row * 8;
            ((POLY_FT4*)(offset + (u32)g_Menu->pPrimBuffer))->y0 = pCellY[row].coord;
            ((POLY_FT4*)(offset + (u32)g_Menu->pPrimBuffer))->x1 =
                pCellX[col].coord + row * 8 + 0xC;
            ((POLY_FT4*)(offset + (u32)g_Menu->pPrimBuffer))->y1 = pCellY[row].coord;
            ((POLY_FT4*)(offset + (u32)g_Menu->pPrimBuffer))->x2 =
                pCellX[col].coord + row * 8;
            ((POLY_FT4*)(offset + (u32)g_Menu->pPrimBuffer))->y2 = pCellY[row].coord + 0x10;
            ((POLY_FT4*)(offset + (u32)g_Menu->pPrimBuffer))->x3 =
                pCellX[col].coord + row * 8 + 0xC;
            ((POLY_FT4*)(offset + (u32)g_Menu->pPrimBuffer))->y3 = pCellY[row].coord + 0x10;
            ((POLY_FT4*)(offset + (u32)g_Menu->pPrimBuffer))->u0 = (i % MENU_GLYPH_TEXTURE_COLUMN_COUNT) * 0x10;
            ((POLY_FT4*)(offset + (u32)g_Menu->pPrimBuffer))->v0 = (i / MENU_GLYPH_TEXTURE_COLUMN_COUNT) * 0x10 - 0x20;
            ((POLY_FT4*)(offset + (u32)g_Menu->pPrimBuffer))->u1 = (i % MENU_GLYPH_TEXTURE_COLUMN_COUNT) * 0x10 + 0xC;
            ((POLY_FT4*)(offset + (u32)g_Menu->pPrimBuffer))->v1 = (i / MENU_GLYPH_TEXTURE_COLUMN_COUNT) * 0x10 - 0x20;
            ((POLY_FT4*)(offset + (u32)g_Menu->pPrimBuffer))->u2 = (i % MENU_GLYPH_TEXTURE_COLUMN_COUNT) * 0x10;
            ((POLY_FT4*)(offset + (u32)g_Menu->pPrimBuffer))->v2 = (i / MENU_GLYPH_TEXTURE_COLUMN_COUNT) * 0x10 - 0x11;
            ((POLY_FT4*)(offset + (u32)g_Menu->pPrimBuffer))->u3 = (i % MENU_GLYPH_TEXTURE_COLUMN_COUNT) * 0x10 + 0xC;
            ((POLY_FT4*)(offset + (u32)g_Menu->pPrimBuffer))->v3 = (i / MENU_GLYPH_TEXTURE_COLUMN_COUNT) * 0x10 - 0x11;
            ((POLY_FT4*)((u8*)g_Menu->pPrimBuffer + offset))->tpage = GetTPage(0, 0, 0x140, 0x80);
            ((POLY_FT4*)((u8*)g_Menu->pPrimBuffer + offset))->clut = GetClut(0, 0x1C0);
        }
    }
}

// The pair of highlight primitives this unit writes at the head of
// g_Menu->pPrimBuffer, one per render context: a flat textured quad and the
// Gouraud quad shaded behind it. The slot portrait prims follow at 0xA98
// (see MenuDrawSlotSprite).
typedef struct {
    /* 0x0 */ u8 unk0[0xA00];
    /* 0xA00 */ POLY_FT4 quads[2];
    /* 0xA50 */ POLY_G4 shades[2];
} MenuSlotQuads; // Size: 0xA98

extern u16 D_801E99F0[];
extern u16 D_801E99F8[];

void MenuInitializeSlotHighlightPrims(void) {
    u16* pX;
    s32 i;

    for (i = 0, pX = D_801E99F0; i < MENU_RENDER_CONTEXT_COUNT; i++) {
        MenuInitializePolyFt4(&((MenuSlotQuads*)g_Menu->pPrimBuffer)->quads[i]);
        ((POLY_FT4*)(i * 0x28 + 0xA00 + (u32)g_Menu->pPrimBuffer))->x0 = pX[0];
        ((POLY_FT4*)(i * 0x28 + 0xA00 + (u32)g_Menu->pPrimBuffer))->y0 = D_801E99F8[0];
        ((POLY_FT4*)(i * 0x28 + 0xA00 + (u32)g_Menu->pPrimBuffer))->x1 = pX[0] + 0x20;
        ((POLY_FT4*)(i * 0x28 + 0xA00 + (u32)g_Menu->pPrimBuffer))->y1 = D_801E99F8[0];
        ((POLY_FT4*)(i * 0x28 + 0xA00 + (u32)g_Menu->pPrimBuffer))->x2 = pX[0];
        ((POLY_FT4*)(i * 0x28 + 0xA00 + (u32)g_Menu->pPrimBuffer))->y2 = D_801E99F8[0] + 0x20;
        ((POLY_FT4*)(i * 0x28 + 0xA00 + (u32)g_Menu->pPrimBuffer))->x3 = pX[0] + 0x20;
        ((POLY_FT4*)(i * 0x28 + 0xA00 + (u32)g_Menu->pPrimBuffer))->y3 = D_801E99F8[0] + 0x20;
        ((MenuSlotQuads*)g_Menu->pPrimBuffer)->quads[i].tpage = GetTPage(0, 0, 0x140, 0x80);
        SetPolyG4(&((MenuSlotQuads*)g_Menu->pPrimBuffer)->shades[i]);
        ((POLY_G4*)(i * 0x24 + 0xA50 + (u32)g_Menu->pPrimBuffer))->r0 = 0x80;
        ((POLY_G4*)(i * 0x24 + 0xA50 + (u32)g_Menu->pPrimBuffer))->g0 = 0;
        ((POLY_G4*)(i * 0x24 + 0xA50 + (u32)g_Menu->pPrimBuffer))->b0 = 0x80;
        ((POLY_G4*)(i * 0x24 + 0xA50 + (u32)g_Menu->pPrimBuffer))->r1 = 0;
        ((POLY_G4*)(i * 0x24 + 0xA50 + (u32)g_Menu->pPrimBuffer))->g1 = 0;
        ((POLY_G4*)(i * 0x24 + 0xA50 + (u32)g_Menu->pPrimBuffer))->b1 = 0x80;
        ((POLY_G4*)(i * 0x24 + 0xA50 + (u32)g_Menu->pPrimBuffer))->r2 = 0x10;
        ((POLY_G4*)(i * 0x24 + 0xA50 + (u32)g_Menu->pPrimBuffer))->g2 = 0;
        ((POLY_G4*)(i * 0x24 + 0xA50 + (u32)g_Menu->pPrimBuffer))->b2 = 0x10;
        ((POLY_G4*)(i * 0x24 + 0xA50 + (u32)g_Menu->pPrimBuffer))->r3 = 0;
        ((POLY_G4*)(i * 0x24 + 0xA50 + (u32)g_Menu->pPrimBuffer))->g3 = 0;
        ((POLY_G4*)(i * 0x24 + 0xA50 + (u32)g_Menu->pPrimBuffer))->b3 = 0x10;
        ((POLY_G4*)(i * 0x24 + 0xA50 + (u32)g_Menu->pPrimBuffer))->x0 = 0;
        ((POLY_G4*)(i * 0x24 + 0xA50 + (u32)g_Menu->pPrimBuffer))->y0 = 0x4A;
        ((POLY_G4*)(i * 0x24 + 0xA50 + (u32)g_Menu->pPrimBuffer))->x1 = 0x140;
        ((POLY_G4*)(i * 0x24 + 0xA50 + (u32)g_Menu->pPrimBuffer))->y1 = 0x4A;
        ((POLY_G4*)(i * 0x24 + 0xA50 + (u32)g_Menu->pPrimBuffer))->x2 = 0;
        ((POLY_G4*)(i * 0x24 + 0xA50 + (u32)g_Menu->pPrimBuffer))->y2 = 0x8A;
        ((POLY_G4*)(i * 0x24 + 0xA50 + (u32)g_Menu->pPrimBuffer))->x3 = 0x140;
        ((POLY_G4*)(i * 0x24 + 0xA50 + (u32)g_Menu->pPrimBuffer))->y3 = 0x8A;
    }
}

extern s32 g_MenuSlotResourceXs[];
extern s32 g_MenuSlotResourceYs[];
extern s32 g_MenuSlotResourceIds[];
extern u32 g_MenuSlotNameTextureX[];
extern u8 g_MenuSlotNameTextureY[];
extern u16 g_SystemPalette1;
void MenuSetFt4QuadVertices(POLY_FT4* pPoly, u_short x, u_short y, u_char u, u_char v, s32 width, s32 height);

// One party slot's prim context in the scratch prim buffer g_Menu->pPrimBuffer
// (allocated in misc11's MenuAllocatePrimBuffer): the portrait quad, the slot label,
// the six three-digit stat strings, the highlight quad, then the counts and render
// contexts those strings were packed with.  The prims of one string hold two per
// glyph, one per render context, which is what the [glyph][context] shapes are.
typedef struct {
    /* 0x000 */ POLY_FT4 portrait[2]; // Portrait quad, one prim per render context
    /* 0x050 */ POLY_FT4 labelGlyphs[9][2];
    /* 0x320 */ POLY_FT4 statGlyphs0[3][2];
    /* 0x410 */ POLY_FT4 statGlyphs1[3][2];
    /* 0x500 */ POLY_FT4 statGlyphs2[3][2];
    /* 0x5F0 */ POLY_FT4 statGlyphs3[3][2];
    /* 0x6E0 */ POLY_FT4 statGlyphs4[2][2];
    /* 0x780 */ POLY_FT4 statGlyphs5[2][2];
    /* 0x820 */ POLY_FT4 highlight[2];
    /* 0x870 */ u8 statCount0;
    /* 0x871 */ u8 statCount1;
    /* 0x872 */ u8 statCount2;
    /* 0x873 */ u8 statCount3;
    /* 0x874 */ u8 statCount4;
    /* 0x875 */ u8 statCount5;
    /* 0x876 */ u_char labelRenderContext;
    /* 0x877 */ u_char renderContext;
    /* 0x878 */ u_char enabled; // Packed by MenuDrawCharacterSlots, 0 = the slot stays blank
    /* 0x879 */ u_char highlightRenderContext;
    /* 0x87A */ u_char labelGlyphCount;
    /* 0x87B */ u8 pad87B;
} MenuSlotPrimBlock; // Size: 0x87C

typedef struct {
    MenuSlotQuads quads;
    MenuSlotPrimBlock slots[3];
} MenuSlotScreenBuffer;

// Lays out the three party slots' label glyphs, highlight quad and name texture.
// The (u16)Xs[0] / Ys[0] reads (word arrays, truncated at the call) keep the
// vertex arguments evaluated after the quad address, as retail does.
#define SLOT (((MenuSlotScreenBuffer*)g_Menu->pPrimBuffer)->slots[j])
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
    void* pMem;
    MenuManager* pManager;

    pMem = g_Menu->pPrimBuffer;
    HeapFree(pMem);
    pManager = g_Menu->pManager;
    *(volatile u8*)&pManager->characterWindowBuilt = FALSE;
}
void MenuClearGlyphTexture(void) {
    RECT rect;

    rect.x = MENU_GLYPH_TEXTURE_X;
    rect.y = MENU_GLYPH_TEXTURE_Y;
    rect.w = MENU_GLYPH_TEXTURE_WIDTH;
    rect.h = MENU_GLYPH_TEXTURE_HEIGHT;
    ClearImage(&rect, 0, 0, 0);
    *(volatile u8*)&g_Menu->pManager->characterWindowBuilt = FALSE;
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

void MenuBuildPlayTimePrims(u8* pArg) {
    s32 i;

    func_8002675C(g_Menu->resources, 0xEE,
                  (POLY_FT4*)((u8*)g_Menu->pPrimBuffer + 0x240C),
                  g_Menu->renderContext, g_MenuPlayTimeQuadXs[0], 0x7A, 0x1000);
    func_8002675C(g_Menu->resources, 0xEE,
                  (POLY_FT4*)((u8*)g_Menu->pPrimBuffer + 0x24AC),
                  g_Menu->renderContext, D_801E9FE4[0], 0x7A, 0x1000);
    MenuSetPlayTimeDigits(*(u32*)pArg);
    for (i = 0; i < (s32)ARRAY_COUNT(g_Menu->playTimeDigitIds); i++) {
        func_8002675C(g_Menu->resources, g_Menu->playTimeDigitIds[i],
                      (POLY_FT4*)((u8*)g_Menu->pPrimBuffer + 0x254C + i * 0x50),
                      g_Menu->renderContext, g_MenuPlayTimeQuadXs[i + 2], 0x7A, 0x1000);
    }
    func_8002675C(g_Menu->resources, 0x17,
                  (POLY_FT4*)((u8*)g_Menu->pPrimBuffer + 0x2C7C),
                  g_Menu->renderContext, 0x8, 0x66, 0x1000);
    func_8002675C(g_Menu->resources, 0x32,
                  (POLY_FT4*)((u8*)g_Menu->pPrimBuffer + 0x2CCC),
                  g_Menu->renderContext, 0x10, 0x66, 0x1000);
    func_8002675C(g_Menu->resources, (pArg[0x23] + 1) / 10,
                  (POLY_FT4*)((u8*)g_Menu->pPrimBuffer + 0x2D1C),
                  g_Menu->renderContext, 0x10, 0x6E, 0x1000);
    func_8002675C(g_Menu->resources, (pArg[0x23] + 1) % 10,
                  (POLY_FT4*)((u8*)g_Menu->pPrimBuffer + 0x2D6C),
                  g_Menu->renderContext, 0x18, 0x6E, 0x1000);
}

extern u32 g_MenuSlotSpriteX[];
extern u32 g_MenuSlotSpriteY[];

void MenuDrawSlotSprite(u8 arg0, u8* pArg1) {
    u8* pPrims;
    u32 offset;

    offset = sizeof(MenuSlotQuads) + arg0 * MENU_SLOT_PRIM_STRIDE;
    pPrims = (u8*)(offset + (u32)g_Menu->pPrimBuffer);
    func_8002675C(g_Menu->resources, (pArg1 + arg0)[0x1C] + MENU_TEX_CHARACTER_PORTRAITS_SMALL, pPrims,
                  g_Menu->renderContext, g_MenuSlotSpriteX[arg0], g_MenuSlotSpriteY[arg0], 0x1000);
}
