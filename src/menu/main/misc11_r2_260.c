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

/*
   Best: 97.58% under gcc 2.6.0 at retail's EXACT 672 bytes (168 instructions).
   ROUND 426 RE-MEASURED FROM THIS BODY AND CONFIRMED 97.58 / 672 / 168. The whole
   instruction stream is identical except one displaced pair, sw s2,40(sp) /
   move s2,zero: retail emits it LAST in the loop preheader group
     [hoisted g_MenuSlotResourceIds base][giv j*0x50][giv j*4][giv primOffset 0xA98]
     [biv offset 0]
   and we emit it FIRST, ahead of the hoisted base.
   ROUND 439 re-unparked this body and read the whole diff: 97.58 / 672 / 168, the
   single displaced pair and nothing else, so the note is not stale. The giv route
   was also re-measured from this tree to close the fork from both ends: it is
   97.17 / 672 / 168 with its preheader group [hoisted base][giv j*0x50][giv j*4]
   [biv offset][giv primOffset 0xA98], i.e. s2 and s4 swapped AND all seven sums
   index-first, so no spelling of the loop reaches retail's group with retail's
   addu order. Do not spend another lane on this body without a new lever.
   THE MECHANISM (round 397; lever b-strength-reduce-giv-is-always-first). A
   front-end accumulator's initialiser is always emitted before anything loop.c
   inserts, so retail's biv init must itself have come from strength_reduce. The
   giv route that DOES produce retail's preheader order (offset removed, every use
   written j * MENU_SLOT_PRIM_STRIDE, test j < 3) flips all seven base-first sums to
   addu v0,s2,v0 (97.17%), and writing the sum index-first in C, the neg trick
   base - (-(j * STRIDE)) (84.71, 676, subu) and a separate front-end accumulator
   with the test on j < 3 (680, j takes $s7: a front-end biv and the died-j are
   mutually exclusive) all fail. Round 426 sharpens why the two halves are one
   register: retail's s2 is BOTH the value the slti tests AND the addend at all
   seven body sites, so any body whose init comes from loop.c gives up the
   front-end pseudo those base-first addus belong to.
   PRESET RULED OUT (round 426, try_flags.sh on this function): gcc-2.7.2-cdk
   73.08, -G0 97.58 (identical), 2.6.0 -O3 and 2.7.2 fail to compile the unit's
   own .i. XenoMenu260 is right.
   THE TWO FINDS THAT GOT HERE: (1) primOffset must be j * MENU_SLOT_PRIM_STRIDE +
   sizeof(MenuSlotQuads) as the first statement of the loop body, so its init is a
   giv init emitted in retail's group (94.90 -> 97.58 at the same 672 bytes);
   (2) ctxPrimsOffset = 0x820 must be a local assigned just before each call or
   gcc folds 0x820 into the base sum.
   MEASURED DEAD on this body, all at 672 bytes unless noted: for / while /
   guard-plus-do-while / for(;;)+break / do-while / goto-dispatch (692), offset
   initialised as a statement before the loop, offset from the giv, j as its own
   statement before an empty for-init, u32 offset (97.23), offset != 0x1974
   (96.87), offset = j * STRIDE as the first body statement (92.46, 680, needs
   $s7), both accumulators as givs with the test on j * STRIDE (668, loses the
   primOffset accumulator), 12 declaration orders, init comma order swapped, the
   offset increment moved out of the for-latch, an explicit j4 biv for the
   texture-Y index (688). Two permuter runs (2060 and 1706 iterations) found
   nothing. Parked at the best body with retail's exact size.
   ROUND 465 re-measured this body (97.58 / 672 / 168, same pair) and swapped the
   latch comma order (offset += STRIDE, j++) on it: byte-identical, dead. The giv
   route was re-measured alongside it, 97.17 / 672 / 168, and its residual is now
   known exactly: retail's group is [base][j*0x50][j*4][li s4,0xA98][move
   s2,zero] where the route emits [base][j*0x50][j*4][move s2,zero][li
   s4,0xA98] - i.e. only the relative order of the two j-derived givs differs -
   and its seven sums are all index-first (addu v0,s2,v0). The pair order is not
   source-controlled: primOffset is the body's first statement and still emits
   after the plain j*STRIDE giv.
   ROUND 452 re-unparked this body and re-measured 97.58 / 672 / 168 (same single
   displaced pair), then took the one half of the giv route round 439 had not:
   `offset` as a body-assigned giv with the test rewritten as
   `j * MENU_SLOT_PRIM_STRIDE < 0x1974` (loop.c turns it back into the giv test
   `slti s2,6516`, so the shape is retail's). It measures 93.90 / 668 / 167, and
   the missing instruction is not the allocator: with offset a giv, loop.c's
   related-giv use rewrites the func_8002675C argument
   (offset + sizeof(MenuSlotQuads)) + pPrimBuffer onto the primOffset accumulator,
   so retail's `addiu v0,s2,0xA98` plus `addu v0,v0,t1` collapse into one `addu`.
   That is the mechanism behind round 439's verdict from the other end: the addiu
   survives only while `offset + 0xA98` is a biv-plus-constant add, retail's
   preheader order needs offset to be a giv, and the two are exclusive. Moving the
   primOffset assignment below the inner loop (it is only read after it) is
   byte-identical at 93.90 / 668, so the giv emission order is not controlled by
   source position. The 97.58 body below is left as the park.
   ROUND 478 re-measured the park (97.58 / 672 / 168, the same single pair) and
   took the preheader-creation lever found in round 476 (menu/main/misc9, same
   XenoMenu260 preset: a rotated loop makes loop.c create the preheader, so the
   hoisted invariants go before the front-end sums). The same body written as
   `j = 0; offset = 0; do { ... j++; offset += STRIDE; } while (offset < 0x1974);`
   is BYTE-IDENTICAL to the for form (97.58, same pair) - a do-while whose init
   statements sit in the fall-through block still appends the hoist and the giv
   inits after them, so that lever does not reach this preheader. Also re-tested
   both accumulators as front-end for-inits: primOffset AND j together is
   94.90 / 672 with s4/s5 swapped at every j*4 site, and primOffset as the only
   front-end accumulator (j left with no init, so not even valid C) is 96.31 /
   680 with j materialising in a call-clobbered register. Retail's s4 really is a
   giv (li s4,0xA98 then addiu s4,0x87C), so the park body is still the best.
*/
// ROUND 551 (redo lane) un-parked this body, read the whole first diff and re-measured
// 97.58 / 672 bytes / 168 insns, retail's exact size: the note is not stale and the
// residual is still the SINGLE displaced pair sw s2,40(sp) / move s2,zero, which
// retail emits last in its preheader group and we emit first. No new lever: the two
// giv sub-expressions, the front-end biv init, the preheader-creation route
// (do-while), presets (2.7.2, 2.7.2-cdk, -G0) and two permuter runs are all measured
// dead above. Nothing else in the 168 instructions differs.
// ROUND 596 (redo lane) re-measured 97.58 / 672 / 168 from this body - the single
// displaced pair sw s2,40(sp) / move s2,zero, nothing else - and added two negative
// datapoints. (1) The class block-boundary lever: an empty `do { } while (0);`
// between `j = 0;` and `offset = 0;`, with the loop head left as `for (; ...)`, is
// BYTE-IDENTICAL to the for-init comma (97.58, same pair), so the preheader's
// emission order does not follow a source block boundary here. (2) offset as a
// body-top giv with the exit test on it (`for (j = 0; ; j++) { offset = j *
// MENU_SLOT_PRIM_STRIDE; if (offset >= 0x1974) break; ... }`) is 95.02 / 668 / 167:
// loop.c DOES convert the test to retail's `slti s2,6516` and DOES create the
// +0x87C giv, but combine_givs then relates primOffset to it, so retail's separate
// `li s4,0xA98` + `addiu s4,s4,0x87C` accumulator becomes an in-loop
// `addiu s5,s2,2712` and the func_8002675C `addiu v0,s2,0xA98` disappears - the
// same collapse round 452 measured from the for-init side, now from the test side.
// Both halves of retail's preheader therefore remain exclusive: the park body is
// the best reachable body.
// ROUND 636 (redo lane) re-measured this body: 97.58 / 672 / 168, the same single
// displaced pair sw s2,40(sp) / move s2,zero, so the note is not stale. Two new
// datapoints pin WHY retail's s2 init sits last. (1) offset as a FRONT-END biv
// (`offset = 0;` before the loop, `offset += STRIDE;` in the latch, test `j < 3`)
// is 94.00 / 680 / 170: j survives in $s7, the frame grows to 72, the exit test
// becomes `slti v0,s7,3`, and - decisively - the s2 pair is STILL emitted ahead of
// the hoisted g_MenuSlotResourceIds base, so a front-end offset init always lands
// first and retail's `move s2,zero` can only come from strength_reduce. (2) That
// makes the s2-init position a property of the GIV route alone, whose residual is
// the seven addu operands (97.17), i.e. the two halves are still one register, as
// rounds 426/439/452/465/478 concluded. No new lever; the park body stands.
// ROUND 651 (redo lane) re-measured this body: 97.58 / 672 bytes / 168 insns, retail's exact size, single displaced pair sw s2,40(sp) / move s2,zero (retail emits the pair 5th in the init group, we emit it first). Note is not stale. NEW datapoint: cc1's own raw .s shows the pair order is EMISSION order, not scheduling (this preset has no -fschedule-insns: -O2 -G8 with the Default cc_flags), and the prologue save sw $18 tracks its init insn, so the pair can only move if offset's init becomes a loop.c giv - and both routes that do it lose more than they win (round 596 body-top giv 95.02 with the primOffset accumulator collapsing into addiu s5,s2,2712; round 465 all-j-STRIDE route 97.17 with seven index-first sums and the s4/s2 pair still swapped). Park stands at the best body.
// ROUND 671 (redo lane) re-measured this body: 97.58 / 672 / 168, the same single
// displaced pair, so the note is not stale; then re-measured the three non-park routes
// and pinned the residual to the pair's slot inside loop.c's giv-init list.
// (1) all-j-STRIDE inline route: 97.04 / 672 / 168, 18 differing lines - the preheader
//     group plus all SEVEN sums index-first (addu v0,s2,v0).
// (2) offset as a body-top giv with the exit test on it (round 596's shape): 97.45 /
//     672 / 168, only 4 differing lines - the sums stay BASE-first and primOffset keeps
//     its own accumulator, so this body is the park's twin and lever
//     b-strength-reduce-giv-is-always-first is an artefact of the inline-mult spelling in
//     (1), not a rule about giv registers.
// (3) computing the 0x87C value at the BOTTOM of the loop so its giv is recorded last
//     (j = 0; offset = 0; while (offset < 0x1974) { body; j++; offset = j * STRIDE; }):
//     97.45 / 672 / 168 with the SAME 4 lines, so the giv-init emission order is neither
//     body-scan order nor its reverse. In every non-park route the giv inits come out
//     [s2][j*0x50][j*4][primOffset] where retail has [j*0x50][j*4][primOffset][s2]: the
//     single residual is the slot of one init in loop.c's list, not a sum, a size or a
//     register. Park stands at the best body (97.58).
// ROUND 691 (redo lane) re-measured this body: 97.58 / 672 / 168, the same single
// displaced pair sw s2,40(sp) / move s2,zero, so the note is not stale. Two datapoints.
// (1) The round-596 body-top-giv shape re-measured at 97.45 / 672 / 168: its pair comes out
//     AFTER the hoisted g_MenuSlotResourceIds base but FIRST in the giv-init group
//     ([base][s2][j*0x50][j*4][primOffset]), i.e. offset's init has two reachable slots
//     (before the hoist as a front-end biv init, first in the giv group as a test-created
//     giv init) and retail's last-in-group slot is neither of them.
// (2) NEW: `for (j = 0; j < 3; j++) { offset = j * MENU_SLOT_PRIM_STRIDE; ... }` - a local
//     offset giv with the loop test left on j, which would create offset's giv at the first
//     body mult (retail's last-in-group slot) and let loop.c rewrite `j < 3` to
//     `slti s2,6516` - does NOT work: 93.79 / 676 / 169, biv j survives in $s6, the test
//     stays `slti s6,3`, the frame grows to 72 and $s7 is saved. Biv elimination only fires
//     when every use of j is an inline mult (round 439's 97.17 route), so a test on j plus a
//     local `offset` is unreachable, and keeping the test on offset forces offset's init into
//     one of the two slots in (1). Park stands at the best body (97.58).
// ROUND 7xx (redo lane) re-measured 97.58 / 672 bytes / 168 insns = retail's exact size; the
// SINGLE displaced pair is still sw s2,40(sp) / move s2,zero (retail emits it last in the
// preheader group, we emit it first), so the note is not stale. One new datapoint: the same body
// as `j = 0; offset = 0; while (offset < 0x1974) { ...; j++; offset += MENU_SLOT_PRIM_STRIDE; }`
// - the increments as the last two BODY statements rather than the for-clause - is BYTE-IDENTICAL
// to the for form (97.58, same pair), which extends round 478's do-while datapoint to the plain
// while and confirms the preheader order does not follow the loop syntax. Also read cc1's own .s:
// this preset places giv increments mid-body (addu $21,$21,4 right after both texture loads,
// addu $19,$19,80 before the store group, addu $20,$20,2172 in the latch), so retail's scattered
// increments are NOT evidence of source-level accumulators - the front-end-accumulator reading is
// excluded, and retail's s2 init must be a loop.c giv init (rounds 439/452/596). Park stands at
// the best body (97.58).
// PARKED 99.58% / 672 bytes / 168 insns (= retail's exact size).
// 
// ROUND 732 (redo lane): NEW BEST. Un-parked the 97.58 body and re-measured it unchanged, then found the
// body retail actually has: write EVERY offset as the raw mult (no 'offset' and no 'primOffset' local) and
// let the loop test be 'j < 3'. loop.c then eliminates j and creates all FOUR givs from j, and because
// primOffset is also inline the init group comes out in retail's order, [giv j*0x50][giv j*4]
// [giv j*0x87C+0xA98][giv j*0x87C], i.e. the pair 'sw s2,40(sp) / move s2,zero' that the old body had
// displaced is now in retail's slot. Retail's test 'slti s2,0x1974' comes for free.
// Residual, and it is ONE class: all SEVEN 'pPrimBuffer + offset' sums come out 'addu v0,s2,v0' where
// retail has base-first 'addu v0,v0,s2' (14 differing lines, everything else exact).
// Corrects round 439's note below: the giv route's preheader IS retail's group when primOffset is inlined
// too (439 kept a primOffset local, which is what put s2/s4 the wrong way round there, 97.17 / 18 lines).
// 
// WHY THE 7 SUMS ARE NOT ONE EDIT: this preset's legitimiser always puts a strength_reduce giv first
// (lever b-strength-reduce-giv-is-always-first), and every base-first spelling is measured dead on this
// body - index-first cast sum (397), 'base - (-(j * STRIDE))' (84.71, emits subu), a pointer local holding
// the base (a MEM base that is a FIELD of a global pointer hoists the load: lever
// b-inplace-flips-pointer-base-but-hoists-mem-base), and a body-assigned 'offset' local with the test on
// j (691: 93.79, j survives in $s7, 676 bytes). So the two halves are exclusive: base-first sums need a
// FRONT-END accumulator, whose init insn always emits ahead of loop.c's giv inits.
// The front-end body that buys base-first sums is 97.58 / 672 / 168 with 4 differing lines (only the s2
// init pair, retail wants it last): reintroduce 's32 offset; s32 primOffset;' with
// 'for (j = 0, offset = 0; offset < 0x1974; j++, offset += MENU_SLOT_PRIM_STRIDE)' and
// 'primOffset = j * MENU_SLOT_PRIM_STRIDE + sizeof(MenuSlotQuads)' at the top of the body. Both bodies are
// closed; neither is one edit from 100%.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/menu/nonmatchings/main/misc11_r2_260", func_801E61B0);
#else
void func_801E61B0(void) {
    s32 i;
    s32 j;
    s32 textureX;
    u8 count;

    for (j = 0; j < 3; j++) {
        ((u8*)g_Menu->pPrimBuffer + j * MENU_SLOT_PRIM_STRIDE)[0x1312] = 0;
        for (i = 0; i < 9; i++) {
            if (g_MenuSlotResourceIds[i] != 0xFFFF) {
                count = ((u8*)g_Menu->pPrimBuffer + j * MENU_SLOT_PRIM_STRIDE)[0x1312];
                ((u8*)g_Menu->pPrimBuffer + j * MENU_SLOT_PRIM_STRIDE)[0x1312] +=
                    func_8002675C(g_Menu->resources, g_MenuSlotResourceIds[i],
                                  (POLY_FT4*)((u8*)g_Menu->pPrimBuffer +
                                              (j * MENU_SLOT_PRIM_STRIDE + sizeof(MenuSlotQuads)) +
                                              (count * 0x50 + 0x50)),
                                  g_Menu->renderContext, j * 0x50 + g_MenuSlotResourceXs[i],
                                  g_MenuSlotResourceYs[i], 0x1000);
            }
        }
        ((u8*)g_Menu->pPrimBuffer + j * MENU_SLOT_PRIM_STRIDE)[0x130E] = (u_char)g_Menu->renderContext;
        MenuInitializePolyFt4((POLY_FT4*)((u8*)g_Menu->pPrimBuffer +
                                          (j * MENU_SLOT_PRIM_STRIDE + sizeof(MenuSlotQuads)) +
                                          (g_Menu->renderContext * 0x28 + 0x820)));
        *(u16*)((u8*)g_Menu->pPrimBuffer + (g_Menu->renderContext * 0x28 + j * MENU_SLOT_PRIM_STRIDE) +
                0x12CE) = GetTPage(0, 0, 0x180, 0);
        *(u16*)((u8*)g_Menu->pPrimBuffer + (g_Menu->renderContext * 0x28 + j * MENU_SLOT_PRIM_STRIDE) +
                0x12C6) = g_SystemPalette1;
        textureX = g_MenuSlotNameTextureX[j];
        MenuSetFt4QuadVertices((POLY_FT4*)((u8*)g_Menu->pPrimBuffer +
                                          (j * MENU_SLOT_PRIM_STRIDE + sizeof(MenuSlotQuads)) +
                                          (g_Menu->renderContext * 0x28 + 0x820)),
                               *(u16*)g_MenuSlotResourceXs + j * 0x50,
                               *(u16*)g_MenuSlotResourceYs + 7, (textureX << 2) & 0xFC,
                               g_MenuSlotNameTextureY[j * 4], 0x48, 0xD);
        ((u8*)g_Menu->pPrimBuffer + j * MENU_SLOT_PRIM_STRIDE)[0x1311] = (u_char)g_Menu->renderContext;
    }
}
#endif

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
