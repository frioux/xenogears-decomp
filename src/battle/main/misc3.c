#include "common.h"
#include "psyq/libgpu.h"
#include "battle/battle_work.h"
#include "battle/actor.h"
#include "battle/state.h"

// Size of the pulse-triangle pool BattleInitPulseTrianglePrims clears: the eight
// POLY_G3 at +0x0 and the fade ramp and flags that follow them at +0xE0.
#define BATTLE_PULSE_TRIANGLE_POOL_SIZE 0xEC

// Bytes of one slot's text buffer: the size BattleAllocTextBuffer is asked for and
// the capacity SystemRenderStringEntry renders the slot's string into.
#define BATTLE_TEXT_SLOT_BUFFER_SIZE 0x39

// The action-row graphics BattleLoadActionRowGraphics builds: one text buffer per
// row, each rendered with room for this many characters.
#define BATTLE_ACTION_ROW_COUNT 11
#define BATTLE_ACTION_ROW_TEXT_CAPACITY 27

// The two banks of row strings BattleLoadActionRowGraphics draws from: row i's
// label is at LABEL_ID_BASE + i and its icon at ICON_ID_BASE + i, the icon bank
// starting right after BATTLE_ACTION_ROW_COUNT labels.
#define BATTLE_ACTION_ROW_LABEL_ID_BASE 0xA
#define BATTLE_ACTION_ROW_ICON_ID_BASE 0x15

// The digit glyphs g_BattleDigitImageBuffers holds, 0 through 9: the one row of
// six-pixel digits BattleLoadActionRowGraphics uploads beside the action rows.
#define BATTLE_DIGIT_IMAGE_COUNT 10

// tpage's semi-transparency rate field, the `abr` arg of GetTPage (bits 5-6): the
// add and subtract modes the BlendAdd and BlendSub setters below turn on in it.
#define BATTLE_PRIM_TPAGE_BLEND_ADD 0x20
#define BATTLE_PRIM_TPAGE_BLEND_SUB 0x40

// What g_BattleSlotDisplayValues holds for a slot whose flag is clear:
// BattleResetSlotDisplayValues writes it to both of the slot's values.
#define BATTLE_SLOT_DISPLAY_VALUE_EMPTY 0xFF

// The pulse-triangle pool g_BattlePulseTrianglePrims points at: the eight POLY_G3
// triangles this unit's BattleInitPulseTrianglePrims builds, then the ramp and the
// flags the pulse reads (src/battle/main/misc2.c carries the same view).
typedef struct {
    /* 0x00 */ POLY_G3 prims[8];
    /* 0xE0 */ s32 fade;     // ramp word: seeded to 0xFF here, stepped by 4 in misc2
    /* 0xE4 */ u8 firstPrim; // index of the first triangle drawn this frame
    /* 0xE5 */ u8 fading;    // 1 while fading down, 0 while fading up
    /* 0xE6 */ u8 unkE6[6];
} BattlePulseWork; // Size: 0xEC

// One 0x60-byte row of the screen slot table at g_BattleTextSlotRects: the VRAM rect
// the slot's text texture is loaded into, the buffer it is rendered into and the width
// that came out of the render (src/battle/main/misc5.c carries the same view).
typedef struct {
    /* 0x00 */ RECT rect;
    /* 0x08 */ u_long *pBuf;
    /* 0x0C */ u8 unkC[2];
    /* 0x0E */ u8 textWidth;
    /* 0x0F */ u8 unkF[0x51];
} BattleScreenSlot; // Size: 0x60

// One 8-byte record of the tile table at g_BattleCommandArgValues, which callers index
// by command: BattleCommitQueuedCommand reads its two bytes as the 16-bit tile it stores in the
// command record's param.
typedef struct {
    /* 0x00 */ u8 tileLo;
    /* 0x01 */ u8 tileHi;
    /* 0x02 */ u8 unk2[6];
} BattleCommandTile; // Size: 0x8

// One row of a battle sub-image: 198 halfwords of texels, uploaded as a 198x1
// RECT because StoreImage takes its size from the rect.
#define BATTLE_SUB_IMAGE_ROW_HALFWORDS 198
#define BATTLE_SUB_IMAGE_ROW_BYTES (BATTLE_SUB_IMAGE_ROW_HALFWORDS * 2)
// Bytes of one sub-image (its four rows), and how many of them
// g_BattleGraphicsWork->subImages holds (0x18C0 bytes).
#define BATTLE_SUB_IMAGE_BYTES (BATTLE_SUB_IMAGE_ROW_BYTES * 4)
#define BATTLE_SUB_IMAGE_COUNT 4

// A texture page is 256 halfwords square, the size the two full-page rects in
// the display state's rect table are set to.
#define BATTLE_TEX_PAGE_SIZE 0x100
// The page coordinate of a tile is in 64-halfword units: the display state's
// texel rects take its low six bits, doubled to a halfword offset.
#define BATTLE_TEX_PAGE_COORD_MASK 0x3F

// The four DR_MODE packets of g_BattleGraphicsWork, each 0xC bytes, sitting in
// the gap between its scroll state and its upload rects.
#define BATTLE_DRAW_MODES_OFFSET 0x8908

// The tile records (BattleTileTexture) as the display state's rect table takes
// them: the page coordinates it copies out are 16-bit values, the low halfword
// of the record's s32 coordinate fields.
typedef struct {
    /* 0x00 */ s32 tp;
    /* 0x04 */ s32 clutX;
    /* 0x08 */ u16 clutY;
    /* 0x0A */ u16 padA;
    /* 0x0C */ u16 texPageX;
    /* 0x0E */ u16 padE;
    /* 0x10 */ u16 texPageY;
    /* 0x12 */ u16 pad12;
    /* 0x14 */ s32 direntCount; // as BattleTileTexture.direntCount
} BattleTilePageCoords; // Size: 0x18

extern u8 *g_BattlePulseTrianglePrims;
extern s32 g_BattlePrimStartIndex[];
extern u8 g_BattleActorCharIds[];
extern u8 g_BattleAllySpriteOverride;
extern u8 *g_BattleSpriteArchive;
extern BattleGraphicsWork *g_BattleGraphicsWork;
extern u8 *g_BattleCommandQueue;
extern BattleWork *g_BattleDisplayState;
extern BattleCommandTile g_BattleCommandArgValues[];
extern s32 g_SystemSemiTransMode;
extern u8 g_BattleSlotEnabledFlags[];
extern u8 g_BattleActorCountdownState[];
extern u16 g_BattleSlotDisplayValues[];
extern u8 g_BattleTextSlotCount;
extern u8 *g_BattleTextStringBank;
extern u8 g_BattleCommandArgMessageIds[];
extern BattleScreenSlot g_BattleTextSlotRects[];
extern u16 g_SystemPalette1;
extern u16 g_SystemPalette2;

extern void *BattleAllocHeapBlock(s32, s32);
extern s32 GetStringEntryFromBank12(s32);
extern s32 BattleComputeTurnCountdown(); // called without a prototype, so as returning int
extern void BattleInitPacketPrimitives(void);
extern u_int HeapFree(void* pMem);
extern u8 *GetStringEntry(u8 *, s32);
extern s32 SystemRenderStringEntry(u8 *, void *, s32, s32);
extern void BattleLoadImageAndSync(RECT *, u_long *);
extern void ResourceHelperGetTexCoords(void *, u32, s32 *, s32 *, s32 *, s32 *, s32 *, s32 *);
extern void* bzero(u_char* pDst, int size);
extern void BattleInitSlotGraphics(s32 arg0, s32 arg1, s32 arg2, s32 arg3, u16 arg4, u8 arg5, u8 arg6);
extern void *BattleAllocTextBuffer(s32 arg0);
extern u8 D_800D36C0[];
extern u8 g_BattleTextSlotBuffers[];
extern u8 g_BattlePrimBuffer[];
extern BattleSlotGraphics *g_BattleSlotGraphics[];
extern u8 g_SystemBackdropColor[];
extern u8 g_BattleActionRowLabelSprites[];
extern u8 g_BattleActionRowIconSprites[];
extern u8 g_BattleActionRowIconAltPalettes[];
extern u8 *g_BattleDigitImageBuffers[];


void BattleSetPrimSemiTransTexture(POLY_FT4 *p) {
    SetSemiTrans(p, 1);
    SetShadeTex(p, 0);
}
void BattleSetPrimGrey80BlendModeFromGlobal(POLY_FT4 *p) {
    BattleSetPrimSemiTransTexture(p);
    p->r0 = 0x80;
    p->g0 = 0x80;
    p->b0 = 0x80;
    if (g_SystemSemiTransMode != 0) {
        p->tpage |= BATTLE_PRIM_TPAGE_BLEND_SUB;
    } else {
        p->tpage &= ~BATTLE_PRIM_TPAGE_BLEND_SUB;
    }
}
void BattleSetPrimGrey80BlendAdd(POLY_FT4 *p) {
    BattleSetPrimSemiTransTexture(p);
    p->r0 = 0x80;
    p->g0 = 0x80;
    p->b0 = 0x80;
    p->tpage |= BATTLE_PRIM_TPAGE_BLEND_ADD;
}

void BattleSetPrimGrey40BlendAdd(POLY_FT4 *p) {
    BattleSetPrimSemiTransTexture(p);
    p->r0 = 0x40;
    p->g0 = 0x40;
    p->b0 = 0x40;
    p->tpage |= BATTLE_PRIM_TPAGE_BLEND_ADD;
}

void BattleSetPrimGrey80BlendSub(POLY_FT4 *p) {
    BattleSetPrimSemiTransTexture(p);
    p->r0 = 0x80;
    p->g0 = 0x80;
    p->b0 = 0x80;
    p->tpage |= BATTLE_PRIM_TPAGE_BLEND_SUB;
}

void BattleSetPrimGrey40BlendSub(POLY_FT4 *p) {
    BattleSetPrimSemiTransTexture(p);
    p->r0 = 0x40;
    p->g0 = 0x40;
    p->b0 = 0x40;
    p->tpage |= BATTLE_PRIM_TPAGE_BLEND_SUB;
}

void BattleSetPolyFT4RectH13(POLY_FT4 *p, u16 x, u16 y, u8 u, u8 v, u8 w) {
    p->x0 = x;
    p->y0 = y;
    p->y1 = y;
    p->x2 = x;
    p->y2 = y + BATTLE_TEXT_ROW_HEIGHT;
    p->y3 = y + BATTLE_TEXT_ROW_HEIGHT;
    p->u0 = u;
    p->u2 = u;
    p->x1 = x + w;
    p->x3 = x + w;
    p->v0 = v;
    p->u1 = u + w;
    p->v1 = v;
    p->v2 = v + BATTLE_TEXT_ROW_HEIGHT;
    p->u3 = u + w;
    p->v3 = v + BATTLE_TEXT_ROW_HEIGHT;
}
void BattleSetPolyFT4Rect(POLY_FT4 *p, s16 x, s16 y, u8 u, u8 v, s16 w, s16 h) {
    p->x0 = x;
    p->y0 = y;
    p->y1 = y;
    p->x2 = x;
    p->u0 = u;
    p->u2 = u;
    p->x1 = x + w;
    p->y2 = y + h;
    p->x3 = x + w;
    p->y3 = y + h;
    p->v0 = v;
    p->u1 = u + w;
    p->v1 = v;
    p->v2 = v + h;
    p->u3 = u + w;
    p->v3 = v + h;
}
void BattleInitSpritePrimPair(POLY_FT4 *p, u8 useAltPalette, u8 page) {
    s32 i;

    for (i = 0; i < 2; i++) {
        SetPolyFT4(&p[i]);
        setRGB0(&p[i], 0x80, 0x80, 0x80);
        SetSemiTrans(&p[i], 0);
        SetShadeTex(&p[i], 1);
        switch (page) {
        case 0:
            p[i].tpage = GetTPage(0, 0, 0x380, 0);
            break;
        case 1:
            p[i].tpage = GetTPage(0, 0, 0x380, 0x100);
            break;
        case 2:
            p[i].tpage = GetTPage(0, 0, 0x3C0, 0x100);
            break;
        case 3:
            p[i].tpage = GetTPage(0, 0, 0x3C0, 0);
            break;
        }
        p[i].clut = useAltPalette ? g_SystemPalette2 : g_SystemPalette1;
    }
}

void BattleLoadActionRowGraphics(void) {
    u8 *pBuf[BATTLE_ACTION_ROW_COUNT];
    RECT rect;
    u8 **p;
    u8 *pEntry;
    u8 iconWidth;
    s32 i;
    s32 iconOffset;
    s32 bufferOffset;
    s32 vramY;
    s32 iconV;
    u8 **pSlot;

    i = 0;
    vramY = 0x10D;
    iconV = BATTLE_TEXT_ROW_HEIGHT;
    iconOffset = 0x2C;
    for (; i < BATTLE_ACTION_ROW_COUNT; i++) {
        // the assignment inside the store's address expression is what makes gcc
        // form the slot address after the call and base-first, as retail does
        *(pSlot = pBuf + i) = BattleAllocTextBuffer(BATTLE_ACTION_ROW_TEXT_CAPACITY);
        bzero(*pSlot, BATTLE_TEXT_BUFFER_BYTES);
        g_BattleActionRowLabelSprites[iconOffset] = SystemRenderStringEntry(GetStringEntryFromBank12(i + BATTLE_ACTION_ROW_LABEL_ID_BASE), *pSlot, BATTLE_ACTION_ROW_TEXT_CAPACITY, 0);
        iconWidth = SystemRenderStringEntry(GetStringEntryFromBank12(i + BATTLE_ACTION_ROW_ICON_ID_BASE), *pSlot, BATTLE_ACTION_ROW_TEXT_CAPACITY, 1);
        g_BattleActionRowIconSprites[iconOffset] = iconWidth;
        pEntry = (u8 *)(g_BattleActionRowIconSprites + iconOffset);
        g_BattleActionRowLabelSprites[iconOffset + 2] = pEntry[2] = 0x78;
        g_BattleActionRowLabelSprites[iconOffset + 3] = pEntry[3] = iconV;
        g_BattleActionRowLabelSprites[iconOffset + 1] = 0;
        g_BattleActionRowIconAltPalettes[iconOffset] = 1;
        rect.x = 0x3DE;
        rect.y = vramY;
        rect.w = 0x1E;
        rect.h = BATTLE_TEXT_ROW_HEIGHT;
        BattleLoadImageAndSync(&rect, *pSlot);
        vramY += BATTLE_TEXT_ROW_HEIGHT;
        iconV += BATTLE_TEXT_ROW_HEIGHT;
        iconOffset += 4;
    }
    p = pBuf;
    for (i = 0; i < BATTLE_ACTION_ROW_COUNT; i++) {
        HeapFree(*p++);
    }
    for (i = 0; i < BATTLE_DIGIT_IMAGE_COUNT; i++) {
        rect.x = 0x3DE + i * 2;
        rect.y = 0x100;
        rect.w = 6;
        rect.h = BATTLE_TEXT_ROW_HEIGHT;
        bufferOffset = i * sizeof(u8 *);
        BattleLoadImageAndSync(&rect, *(u8 **)((u8 *)g_BattleDigitImageBuffers + bufferOffset));
    }
}

void BattleInitPacketPrimitives(void) {
    g_BattleGraphicsWork->pPacketPrims->textPending = 0;
    g_BattleGraphicsWork->pPacketPrims->cellPending = 0;
    g_BattleGraphicsWork->pPacketPrims->labelDrawn = 0;
    BattleInitSpritePrimPair(g_BattleGraphicsWork->pPacketPrims->textQuads[0], 0, 1);
    BattleInitSpritePrimPair(g_BattleGraphicsWork->pPacketPrims->textQuads[1], 0, 1);
    BattleInitSpritePrimPair(g_BattleGraphicsWork->pPacketPrims->textQuads[2], 0, 2);
    BattleInitSpritePrimPair(g_BattleGraphicsWork->pPacketPrims->textQuads[3], 0, 2);
    BattleInitSpritePrimPair(g_BattleGraphicsWork->pPacketPrims->titleQuads, 0, 1);
    BattleInitSpritePrimPair(g_BattleGraphicsWork->pPacketPrims->digitQuads, 0, 2);
    BattleInitSpritePrimPair(g_BattleGraphicsWork->pPacketPrims->digitQuads + 2, 0, 2);
    BattleInitSpritePrimPair(g_BattleGraphicsWork->pPacketPrims->digitQuads + 4, 0, 2);
    BattleInitSpritePrimPair(g_BattleGraphicsWork->pPacketPrims->lineQuads[0], 0, 3);
    BattleInitSpritePrimPair(g_BattleGraphicsWork->pPacketPrims->lineQuads[1], 1, 3);
    BattleInitSpritePrimPair(g_BattleGraphicsWork->pPacketPrims->rowIconQuads, 0, 2);
    BattleInitSpritePrimPair(g_BattleGraphicsWork->pPacketPrims->targetIconQuads, 1, 2);
    BattleInitSpritePrimPair(g_BattleGraphicsWork->pPacketPrims->cellIconQuads, 0, 2);
    BattleInitSpritePrimPair(g_BattleGraphicsWork->pPacketPrims->cellPanelQuads, 0, 2);
    BattleInitSpritePrimPair(g_BattleGraphicsWork->pPacketPrims->numberQuads[0], 0, 2);
    BattleInitSpritePrimPair(g_BattleGraphicsWork->pPacketPrims->numberQuads[1], 0, 2);
    BattleInitSpritePrimPair(g_BattleGraphicsWork->pPacketPrims->numberQuads[2], 0, 2);
    BattleInitSpritePrimPair(g_BattleGraphicsWork->pPacketPrims->numberQuads[3], 0, 2);
}
void BattleInitTilePrims(POLY_FT4 *p, u8 index) {
    s32 i;

    for (i = 0; i < 4; i++) {
        SetPolyFT4(&p[i]);
        SetShadeTex(&p[i], 1);
        p[i].r0 = 0xFF;
        p[i].g0 = 0xFF;
        p[i].b0 = 0xFF;
        p[i].tpage = GetTPage(g_BattleGraphicsWork->tiles[index].tp, 0,
                              g_BattleGraphicsWork->tiles[index].texPageX,
                              g_BattleGraphicsWork->tiles[index].texPageY);
        p[i].clut = GetClut(g_BattleGraphicsWork->tiles[index].clutX,
                            g_BattleGraphicsWork->tiles[index].clutY);
    }
}
void BattleInitSlotPrims(u8 index) {
    BattleSlotGraphics *pGfx;
    u8 i;

    pGfx = g_BattleSlotGraphics[index];
    // the index-first spelling is what makes gcc emit retail's addu order
    for (i = 0; i < 2; i++) {
        SetPolyG4(&pGfx->prims[i]);
        (i + pGfx->prims)->r0 = g_SystemBackdropColor[0];
        (i + pGfx->prims)->g0 = g_SystemBackdropColor[1];
        (i + pGfx->prims)->b0 = g_SystemBackdropColor[2];
        (i + pGfx->prims)->r1 = g_SystemBackdropColor[0];
        (i + pGfx->prims)->g1 = g_SystemBackdropColor[1];
        (i + pGfx->prims)->b1 = g_SystemBackdropColor[2];
        (i + pGfx->prims)->r2 = g_SystemBackdropColor[0];
        (i + pGfx->prims)->g2 = g_SystemBackdropColor[1];
        (i + pGfx->prims)->b2 = g_SystemBackdropColor[2];
        (i + pGfx->prims)->r3 = g_SystemBackdropColor[0];
        (i + pGfx->prims)->g3 = g_SystemBackdropColor[1];
        (i + pGfx->prims)->b3 = g_SystemBackdropColor[2];
        SetSemiTrans(&pGfx->prims[i], 1);
        SetDrawMode(&pGfx->drawModes[i], 0, 0,
                    GetTPage(0, g_SystemSemiTransMode, g_BattleGraphicsWork->tiles[1].texPageX,
                             g_BattleGraphicsWork->tiles[1].texPageY),
                    (RECT *)g_BattleDisplayState);
    }
    BattleInitTilePrims(pGfx->tilePrims[0], 1);
    BattleInitTilePrims(pGfx->tilePrims[1], 2);
    BattleInitTilePrims(pGfx->tilePrims[2], 3);
    BattleInitTilePrims(pGfx->tilePrims[3], 4);
}

void BattleAllocPacketPrimitives(void) {
    BattlePacketPool *p = BattleAllocHeapBlock(sizeof(BattlePacketPool), 0);

    g_BattleGraphicsWork->pPacketPrims = p;
    bzero((u_char *)p, sizeof(BattlePacketPool));
    BattleInitPacketPrimitives();
}

void BattleFreePacketPrimitives(void) {
    BattleUpdateFrame();
    HeapFree(g_BattleGraphicsWork->pPacketPrims);
}

void BattleInitPulseTrianglePrims(void) {
    s32 i;
    s32 j;

    bzero(g_BattlePulseTrianglePrims, BATTLE_PULSE_TRIANGLE_POOL_SIZE);
    for (i = 0; i < 4; i++) {
        for (j = 0; j < 2; j++) {
            SetPolyG3((POLY_G3 *)((i * 2 + j) * sizeof(POLY_G3) + (mem_addr)g_BattlePulseTrianglePrims));
            switch (i) {
            case 0:
                ((POLY_G3 *)(g_BattlePulseTrianglePrims + (i * 2 + j) * sizeof(POLY_G3)))->x0 = 0xC0;
                ((POLY_G3 *)(g_BattlePulseTrianglePrims + (i * 2 + j) * sizeof(POLY_G3)))->y0 = 0x70;
                ((POLY_G3 *)(g_BattlePulseTrianglePrims + (i * 2 + j) * sizeof(POLY_G3)))->x1 = 0xB0;
                ((POLY_G3 *)(g_BattlePulseTrianglePrims + (i * 2 + j) * sizeof(POLY_G3)))->y1 = 0x78;
                ((POLY_G3 *)(g_BattlePulseTrianglePrims + (i * 2 + j) * sizeof(POLY_G3)))->x2 = 0xB0;
                ((POLY_G3 *)(g_BattlePulseTrianglePrims + (i * 2 + j) * sizeof(POLY_G3)))->y2 = 0x68;
                break;
            case 1:
                ((POLY_G3 *)(g_BattlePulseTrianglePrims + (i * 2 + j) * sizeof(POLY_G3)))->x0 = 0xA0;
                ((POLY_G3 *)(g_BattlePulseTrianglePrims + (i * 2 + j) * sizeof(POLY_G3)))->y0 = 0x90;
                ((POLY_G3 *)(g_BattlePulseTrianglePrims + (i * 2 + j) * sizeof(POLY_G3)))->x1 = 0x98;
                ((POLY_G3 *)(g_BattlePulseTrianglePrims + (i * 2 + j) * sizeof(POLY_G3)))->y1 = 0x80;
                ((POLY_G3 *)(g_BattlePulseTrianglePrims + (i * 2 + j) * sizeof(POLY_G3)))->x2 = 0xA8;
                ((POLY_G3 *)(g_BattlePulseTrianglePrims + (i * 2 + j) * sizeof(POLY_G3)))->y2 = 0x80;
                break;
            case 2:
                ((POLY_G3 *)(g_BattlePulseTrianglePrims + (i * 2 + j) * sizeof(POLY_G3)))->x0 = 0x80;
                ((POLY_G3 *)(g_BattlePulseTrianglePrims + (i * 2 + j) * sizeof(POLY_G3)))->y0 = 0x70;
                ((POLY_G3 *)(g_BattlePulseTrianglePrims + (i * 2 + j) * sizeof(POLY_G3)))->x1 = 0x90;
                ((POLY_G3 *)(g_BattlePulseTrianglePrims + (i * 2 + j) * sizeof(POLY_G3)))->y1 = 0x68;
                ((POLY_G3 *)(g_BattlePulseTrianglePrims + (i * 2 + j) * sizeof(POLY_G3)))->x2 = 0x90;
                ((POLY_G3 *)(g_BattlePulseTrianglePrims + (i * 2 + j) * sizeof(POLY_G3)))->y2 = 0x78;
                break;
            case 3:
                ((POLY_G3 *)(g_BattlePulseTrianglePrims + (i * 2 + j) * sizeof(POLY_G3)))->x0 = 0xA0;
                ((POLY_G3 *)(g_BattlePulseTrianglePrims + (i * 2 + j) * sizeof(POLY_G3)))->y0 = 0x50;
                ((POLY_G3 *)(g_BattlePulseTrianglePrims + (i * 2 + j) * sizeof(POLY_G3)))->x1 = 0x98;
                ((POLY_G3 *)(g_BattlePulseTrianglePrims + (i * 2 + j) * sizeof(POLY_G3)))->y1 = 0x60;
                ((POLY_G3 *)(g_BattlePulseTrianglePrims + (i * 2 + j) * sizeof(POLY_G3)))->x2 = 0xA8;
                ((POLY_G3 *)(g_BattlePulseTrianglePrims + (i * 2 + j) * sizeof(POLY_G3)))->y2 = 0x60;
                break;
            }
            ((u8 *)g_BattlePulseTrianglePrims)[(i * 2 + j) * sizeof(POLY_G3) + 4] = 0xFF;
            ((u8 *)g_BattlePulseTrianglePrims)[(i * 2 + j) * sizeof(POLY_G3) + 5] = 0;
            ((u8 *)g_BattlePulseTrianglePrims)[(i * 2 + j) * sizeof(POLY_G3) + 6] = 0;
            ((u8 *)g_BattlePulseTrianglePrims)[(i * 2 + j) * sizeof(POLY_G3) + 0xC] = 0x40;
            ((u8 *)g_BattlePulseTrianglePrims)[(i * 2 + j) * sizeof(POLY_G3) + 0xD] = 0;
            ((u8 *)g_BattlePulseTrianglePrims)[(i * 2 + j) * sizeof(POLY_G3) + 0xE] = 0;
            ((u8 *)g_BattlePulseTrianglePrims)[(i * 2 + j) * sizeof(POLY_G3) + 0x14] = 0x40;
            ((u8 *)g_BattlePulseTrianglePrims)[(i * 2 + j) * sizeof(POLY_G3) + 0x15] = 0;
            ((u8 *)g_BattlePulseTrianglePrims)[(i * 2 + j) * sizeof(POLY_G3) + 0x16] = 0;
        }
    }
    ((BattlePulseWork *)g_BattlePulseTrianglePrims)->fade = 0xFF;
    ((BattlePulseWork *)g_BattlePulseTrianglePrims)->fading = 1;
    ((BattlePulseWork *)g_BattlePulseTrianglePrims)->firstPrim = g_BattlePrimStartIndex[0];
    g_BattleDisplayState->pulseTriangleActive = 1;
}

void BattleHidePulseTriangles(void) {
    g_BattleDisplayState->pulseTriangleActive = 0;
}

// Stages the battle's tile atlas: the four sub-images of g_BattleGraphicsWork are
// stored into the four VRAM rows they are drawn from, the sprite archive is asked for
// the texel parameters of the four tile textures, and the display state's six RECTs
// and four draw modes are pointed at them. The four DR_MODE packets sit at gfx +
// 0x8908, 0xC apart, inside what battle_work.h still calls unk6417.
void BattleInitTileTextures(void) {
    BattleGraphicsWork *pGfx;
    RECT *pRects;
    BattleTilePageCoords *pPageCoords;
    u8 *pImage0;
    u8 *pImage1;
    u8 *pImage2;
    u8 *pImage3;

    pGfx = g_BattleGraphicsWork;
    pImage0 = pGfx->subImages;
    pImage1 = pGfx->subImages + BATTLE_SUB_IMAGE_BYTES;
    pImage2 = pGfx->subImages + BATTLE_SUB_IMAGE_BYTES * 2;
    pImage3 = pGfx->subImages + BATTLE_SUB_IMAGE_BYTES * 3;

    // the four VRAM rows the sub-images are stored into: one sub-image row each,
    // the last four rows above the CLUT block
    pGfx->uploadRect[0].x = 1;
    pGfx->uploadRect[0].h = 1;
    pGfx->uploadRect[0].w = BATTLE_SUB_IMAGE_ROW_HALFWORDS;
    pGfx->uploadRect[1].x = 1;
    pGfx->uploadRect[1].h = 1;
    pGfx->uploadRect[1].w = BATTLE_SUB_IMAGE_ROW_HALFWORDS;
    pGfx->uploadRect[2].x = 1;
    pGfx->uploadRect[2].h = 1;
    pGfx->uploadRect[2].w = BATTLE_SUB_IMAGE_ROW_HALFWORDS;
    pGfx->uploadRect[3].x = 1;
    pGfx->uploadRect[3].h = 1;
    pGfx->uploadRect[3].w = BATTLE_SUB_IMAGE_ROW_HALFWORDS;
    pPageCoords = (BattleTilePageCoords *)pGfx->tiles;
    pGfx->uploadRect[0].y = pPageCoords[0].clutY - 1;
    pGfx->uploadRect[1].y = pPageCoords[0].clutY;
    pGfx->uploadRect[2].y = pPageCoords[0].clutY - 2;
    pGfx->uploadRect[3].y = pPageCoords[0].clutY - 3;

    StoreImage(&g_BattleGraphicsWork->uploadRect[0], (u_long *)pImage0);
    StoreImage(&g_BattleGraphicsWork->uploadRect[1], (u_long *)pImage1);
    StoreImage(&g_BattleGraphicsWork->uploadRect[2], (u_long *)pImage2);
    StoreImage(&g_BattleGraphicsWork->uploadRect[3], (u_long *)pImage3);
    StoreImage(&g_BattleGraphicsWork->uploadRect[0], (u_long *)(pImage0 + BATTLE_SUB_IMAGE_ROW_BYTES));
    StoreImage(&g_BattleGraphicsWork->uploadRect[1], (u_long *)(pImage1 + BATTLE_SUB_IMAGE_ROW_BYTES));
    StoreImage(&g_BattleGraphicsWork->uploadRect[2], (u_long *)(pImage2 + BATTLE_SUB_IMAGE_ROW_BYTES));
    StoreImage(&g_BattleGraphicsWork->uploadRect[3], (u_long *)(pImage3 + BATTLE_SUB_IMAGE_ROW_BYTES));
    StoreImage(&g_BattleGraphicsWork->uploadRect[0], (u_long *)(pImage0 + BATTLE_SUB_IMAGE_ROW_BYTES * 2));
    StoreImage(&g_BattleGraphicsWork->uploadRect[1], (u_long *)(pImage1 + BATTLE_SUB_IMAGE_ROW_BYTES * 2));
    StoreImage(&g_BattleGraphicsWork->uploadRect[2], (u_long *)(pImage2 + BATTLE_SUB_IMAGE_ROW_BYTES * 2));
    StoreImage(&g_BattleGraphicsWork->uploadRect[3], (u_long *)(pImage3 + BATTLE_SUB_IMAGE_ROW_BYTES * 2));
    StoreImage(&g_BattleGraphicsWork->uploadRect[0], (u_long *)(pImage0 + BATTLE_SUB_IMAGE_ROW_BYTES * 3));
    StoreImage(&g_BattleGraphicsWork->uploadRect[1], (u_long *)(pImage1 + BATTLE_SUB_IMAGE_ROW_BYTES * 3));
    StoreImage(&g_BattleGraphicsWork->uploadRect[2], (u_long *)(pImage2 + BATTLE_SUB_IMAGE_ROW_BYTES * 3));
    StoreImage(&g_BattleGraphicsWork->uploadRect[3], (u_long *)(pImage3 + BATTLE_SUB_IMAGE_ROW_BYTES * 3));

    // the texel parameters of the four tile textures: the count word that closes
    // tiles[n] and the five texture fields of tiles[n + 1]
    ResourceHelperGetTexCoords(g_BattleSpriteArchive, 0x4B,
                               &g_BattleGraphicsWork->tiles[0].direntCount, &g_BattleGraphicsWork->tiles[1].tp,
                               &g_BattleGraphicsWork->tiles[1].clutX, &g_BattleGraphicsWork->tiles[1].clutY,
                               &g_BattleGraphicsWork->tiles[1].texPageX, &g_BattleGraphicsWork->tiles[1].texPageY);
    ResourceHelperGetTexCoords(g_BattleSpriteArchive, 0x50,
                               &g_BattleGraphicsWork->tiles[1].direntCount, &g_BattleGraphicsWork->tiles[2].tp,
                               &g_BattleGraphicsWork->tiles[2].clutX, &g_BattleGraphicsWork->tiles[2].clutY,
                               &g_BattleGraphicsWork->tiles[2].texPageX, &g_BattleGraphicsWork->tiles[2].texPageY);
    ResourceHelperGetTexCoords(g_BattleSpriteArchive, 0x4D,
                               &g_BattleGraphicsWork->tiles[2].direntCount, &g_BattleGraphicsWork->tiles[3].tp,
                               &g_BattleGraphicsWork->tiles[3].clutX, &g_BattleGraphicsWork->tiles[3].clutY,
                               &g_BattleGraphicsWork->tiles[3].texPageX, &g_BattleGraphicsWork->tiles[3].texPageY);
    ResourceHelperGetTexCoords(g_BattleSpriteArchive, 0x4E,
                               &g_BattleGraphicsWork->tiles[3].direntCount, &g_BattleGraphicsWork->tiles[4].tp,
                               &g_BattleGraphicsWork->tiles[4].clutX, &g_BattleGraphicsWork->tiles[4].clutY,
                               &g_BattleGraphicsWork->tiles[4].texPageX, &g_BattleGraphicsWork->tiles[4].texPageY);

    // the rect table the draw modes below take their texture window from: the
    // whole page, then the five texel rects
    pPageCoords = (BattleTilePageCoords *)g_BattleGraphicsWork->tiles;
    pRects = g_BattleDisplayState->texWindowRects;
    pRects[0].x = pRects[0].y = 0;
    pRects[0].h = BATTLE_TEX_PAGE_SIZE;
    pRects[0].w = BATTLE_TEX_PAGE_SIZE;
    g_BattleGraphicsWork->tiles[1].texPageX = 0x3C0;
    g_BattleGraphicsWork->tiles[2].texPageX = 0x3C8;
    g_BattleGraphicsWork->tiles[1].texPageY = 0x34;
    g_BattleGraphicsWork->tiles[2].texPageY = 0x34;
    pRects[1].x = (pPageCoords[0].texPageX & BATTLE_TEX_PAGE_COORD_MASK) * 2;
    pRects[1].y = pPageCoords[0].texPageY;
    pRects[1].w = BATTLE_TEX_PAGE_SIZE;
    pRects[1].h = BATTLE_TEX_PAGE_SIZE;
    // written in the RECT's field order, not in retail's emitted order: sched2 moves
    // each y store behind the two constant stores itself
    pRects[2].x = (pPageCoords[1].texPageX & BATTLE_TEX_PAGE_COORD_MASK) * 2;
    pRects[2].y = pPageCoords[1].texPageY;
    pRects[2].w = 8;
    pRects[2].h = 0x10;
    pRects[3].x = (pPageCoords[2].texPageX & BATTLE_TEX_PAGE_COORD_MASK) * 2;
    pRects[3].y = pPageCoords[2].texPageY;
    pRects[3].w = 8;
    pRects[3].h = 0x10;
    pRects[4].x = (pPageCoords[3].texPageX & BATTLE_TEX_PAGE_COORD_MASK) * 2 + 0xE;
    pRects[4].y = pPageCoords[3].texPageY;
    pRects[4].w = 0x10;
    pRects[4].h = 8;
    pRects[5].x = (pPageCoords[4].texPageX & BATTLE_TEX_PAGE_COORD_MASK) * 2 + 0xE;
    pRects[5].y = pPageCoords[4].texPageY;
    pRects[5].w = 0x10;
    pRects[5].h = 8;

    SetDrawMode((DR_MODE *)((u8 *)g_BattleGraphicsWork + BATTLE_DRAW_MODES_OFFSET), 0, 0,
                GetTPage(g_BattleGraphicsWork->tiles[0].tp, 0,
                         g_BattleGraphicsWork->tiles[0].texPageX,
                         g_BattleGraphicsWork->tiles[0].texPageY),
                &g_BattleDisplayState->texWindowRects[1]);
    SetDrawMode((DR_MODE *)((u8 *)g_BattleGraphicsWork + BATTLE_DRAW_MODES_OFFSET + sizeof(DR_MODE)), 0, 0,
                GetTPage(g_BattleGraphicsWork->tiles[0].tp, 0,
                         g_BattleGraphicsWork->tiles[0].texPageX,
                         g_BattleGraphicsWork->tiles[0].texPageY),
                &g_BattleDisplayState->texWindowRects[1]);
    SetDrawMode((DR_MODE *)((u8 *)g_BattleGraphicsWork + BATTLE_DRAW_MODES_OFFSET + sizeof(DR_MODE) * 2), 0, 0,
                GetTPage(g_BattleGraphicsWork->tiles[0].tp, 0,
                         g_BattleGraphicsWork->tiles[0].texPageX,
                         g_BattleGraphicsWork->tiles[0].texPageY),
                g_BattleDisplayState->texWindowRects);
    SetDrawMode((DR_MODE *)((u8 *)g_BattleGraphicsWork + BATTLE_DRAW_MODES_OFFSET + sizeof(DR_MODE) * 3), 0, 0,
                GetTPage(g_BattleGraphicsWork->tiles[0].tp, 0,
                         g_BattleGraphicsWork->tiles[0].texPageX,
                         g_BattleGraphicsWork->tiles[0].texPageY),
                g_BattleDisplayState->texWindowRects);
}

/* Two POLY_FT4 packets plus the head of the next g_BattleTextSlotRects row:
   what BattleInitTextSlotPrims walks. Callers hand it a row's polys at +0x10 (0x50 back
   into the row above), so its palette/enabled land on the NEXT row's +0xC/+0xD
   bytes (misc5.c's BattleScreenSlot view names them). */
typedef struct {
    /* 0x00 */ POLY_FT4 prims[2];
    /* 0x50 */ u8 unk50[0xC];
    /* 0x5C */ u8 palette;
    /* 0x5D */ u8 enabled;
} BattleSlotPrimBlock; // Size: 0x5E

void BattleInitTextSlotPrims(BattleSlotPrimBlock *pInfo, s32 slot) {
    s32 i;

    for (i = 0; i < 2; i++) {
        SetPolyFT4(&pInfo->prims[i]);
        setRGB0(&pInfo->prims[i], 0x80, 0x80, 0x80);
        SetSemiTrans(&pInfo->prims[i], 0);
        SetShadeTex(&pInfo->prims[i], 1);
        pInfo->palette = slot & 1;
        pInfo->prims[i].clut = pInfo->palette ? g_SystemPalette2 : g_SystemPalette1;
        pInfo->prims[i].tpage = GetTPage(0, 0, BATTLE_TEXT_TEX_PAGE_X, (slot / 2) * BATTLE_TEXT_ROW_HEIGHT);
    }
    pInfo->enabled = 0;
}

/* Matched at 100.00% (372 bytes / 93 insns) only with the byte-offset spelling
   below: name the two offset givs (tools/rounds/levers.md,
   g-a-named-offset-local-pins-the-giv) - offPrev = i * sizeof(BattleScreenSlot)
   is slot i (0xC0 per pass) and pins the giv cse otherwise re-folds onto its
   sibling as symbol+0x60, off = (i + 1) * sizeof(BattleScreenSlot) is slot i+1,
   used by the buffer stores and by the RECT copy destination. The typed form
   (BattleScreenSlot *pSlot/pNext with ->rect/->pBuf) is structural, not a
   register tie: retail keeps one base register plus an offset giv where the
   typed access folds the destination into a small immediate, 82.41% / 84 insns;
   the pure struct-array index form is 73.85% / 78 insns.
   What the addresses say: the slot table is 0x60-byte rows of
   {RECT, pBuf, palette, enabled, textWidth, pad, POLY_FT4 polys[2]} (misc5.c's
   view), this loop runs over the even slots: it gives even slot i the rect and
   copies it to slot i + 1, puts the new buffer in slot i + 1, and hands
   BattleInitTextSlotPrims slot i's quads at 0x50 before row i and slot i + 1's at row i. */
void BattleInitTextSlotGraphics(void) {
    RECT *pRect;
    u8 *pBuf;
    s32 i;
    s32 off;
    s32 offPrev;

    BattleInitSlotGraphics(5, 8, 0x2A, 0x70, 0x12, 0, 0);
    ((u8 *)g_BattleDisplayState)[0xB5] = 0;
    BattleInitSlotGraphics(4, 0x20, 0xC8, 0xF4, 0x12, 0, 0);
    ((u8 *)g_BattleDisplayState)[0xB4] = 0;
    for (i = 0; i < 8; i += 2) {
        pBuf = BattleAllocTextBuffer(BATTLE_TEXT_SLOT_BUFFER_SIZE);
        offPrev = i * sizeof(BattleScreenSlot);
        off = (i + 1) * sizeof(BattleScreenSlot);
        *(u8 **)(D_800D36C0 + off) = pBuf;
        *(u8 **)(g_BattleTextSlotBuffers + off) = pBuf;
        pRect = (RECT *)((u8 *)g_BattleTextSlotRects + offPrev);
        pRect->x = BATTLE_TEXT_TEX_PAGE_X;
        pRect->y = (i / 2) * BATTLE_TEXT_ROW_HEIGHT;
        pRect->w = 0x3C;
        pRect->h = BATTLE_TEXT_ROW_HEIGHT;
        *(RECT *)((u8 *)g_BattleTextSlotRects + off) = *pRect;
        // slot i's quads sit 0x50 before its row, slot i + 1's at the row's +0x10
        BattleInitTextSlotPrims((BattleSlotPrimBlock *)((u8 *)g_BattleTextSlotRects + offPrev - 0x50), i);
        BattleInitTextSlotPrims((BattleSlotPrimBlock *)((u8 *)g_BattleTextSlotRects + offPrev + 0x10), i + 1);
    }
}
// Where the six ResourceHelperGetTexCoords out-parameters of one texture sit in
// a metadata row: the row is six s32 and each texture uses one whole row.
#define BATTLE_TEX_METADATA_FIELDS 6
#define BATTLE_TEX_COUNT(_i)  ((_i) * BATTLE_TEX_METADATA_FIELDS) + 0
#define BATTLE_TEX_PAGE(_i)   ((_i) * BATTLE_TEX_METADATA_FIELDS) + 1
#define BATTLE_TEX_CLUT_X(_i) ((_i) * BATTLE_TEX_METADATA_FIELDS) + 2
#define BATTLE_TEX_CLUT_Y(_i) ((_i) * BATTLE_TEX_METADATA_FIELDS) + 3
#define BATTLE_TEX_PAGE_X(_i) ((_i) * BATTLE_TEX_METADATA_FIELDS) + 4
#define BATTLE_TEX_PAGE_Y(_i) ((_i) * BATTLE_TEX_METADATA_FIELDS) + 5
// Bytes of one party member's sprite TIM block in the archive pTimData points at.
#define BATTLE_CHAR_TIM_BYTES 0x460
// An empty party slot in g_BattleActorCharIds.
#define BATTLE_CHAR_ID_EMPTY 0x7F
// The character sprite every party member but the first is drawn with while
// g_BattleAllySpriteOverride (the character override) is set.
#define BATTLE_OVERRIDE_CHAR_ID 0xB
// Halfwords a texture page is shifted by per party member to pack the three
// sprites side by side in VRAM.
#define BATTLE_TEX_PAGE_STEP 6

void BattleLoadPartyMemberTextures(u8 *pTimData, u8 firstSpriteId) {
    TIM_IMAGE tim;
    s32 metadata[MAX_PARTY_MEMBERS * BATTLE_TEX_METADATA_FIELDS];
    u8 charId;
    s32 texPageXOffset;
    s32 i;

    texPageXOffset = 0;
    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (g_BattleActorCharIds[i] != BATTLE_CHAR_ID_EMPTY) {
            charId = g_BattleActorCharIds[i];
            if (g_BattleAllySpriteOverride != 0 && i > 0 && i < MAX_PARTY_MEMBERS) {
                charId = BATTLE_OVERRIDE_CHAR_ID;
            }
            OpenTIM((u_long *)(pTimData + charId * BATTLE_CHAR_TIM_BYTES));
            ReadTIM(&tim);
            ResourceHelperGetTexCoords(g_BattleSpriteArchive, firstSpriteId + i,
                                       &metadata[BATTLE_TEX_COUNT(i)], &metadata[BATTLE_TEX_PAGE(i)],
                                       &metadata[BATTLE_TEX_CLUT_X(i)], &metadata[BATTLE_TEX_CLUT_Y(i)],
                                       &metadata[BATTLE_TEX_PAGE_X(i)], &metadata[BATTLE_TEX_PAGE_Y(i)]);
            tim.crect->x = metadata[BATTLE_TEX_CLUT_X(i)];
            tim.crect->y = metadata[BATTLE_TEX_CLUT_Y(i)];
            tim.prect->x = metadata[BATTLE_TEX_PAGE_X(i)] + texPageXOffset;
            tim.prect->y = metadata[BATTLE_TEX_PAGE_Y(i)];
            LoadImage(tim.crect, tim.caddr);
            LoadImage(tim.prect, tim.paddr);
            DrawSync(0);
        }
        texPageXOffset += BATTLE_TEX_PAGE_STEP;
    }
}
void BattleResetSlotDisplayValues(u8 *pOutFlags) {
    s32 i;
    u16 emptyValue;
    u8 *pFlags;
    u16 *pBase;
    u16 *pToggle;
    u16 *pValue;
    u16 *pCountdown;

    i = 0;
    emptyValue = BATTLE_SLOT_DISPLAY_VALUE_EMPTY;
    pFlags = pOutFlags;
    // g_BattleSlotDisplayValues is three banks of one u16 per slot
    pBase = g_BattleSlotDisplayValues;
    pToggle = pBase + BATTLE_ACTOR_SLOT_COUNT * 2;
    pValue = pBase;
    pCountdown = pValue + BATTLE_ACTOR_SLOT_COUNT;
    do {
        if (g_BattleSlotEnabledFlags[i] != 0) {
            u16 value = BattleComputeTurnCountdown(i, 0);

            *pCountdown = value;
            *pValue = value;
        } else {
            *pCountdown = emptyValue;
            *pValue = emptyValue;
        }
        g_BattleActorCountdownState[i] = 0;
        *pToggle = 0;
        *pFlags++ = 0;
        pToggle++;
        pValue++;
        pCountdown++;
        i++;
    } while (i < BATTLE_ACTOR_SLOT_COUNT);
}
void BattleCommitQueuedCommand(u8 actorSlotId, u8 argIndex) {
    u8 *pQueue;
    u16 param;

    param = (g_BattleCommandArgValues[argIndex].tileHi << 8) | g_BattleCommandArgValues[argIndex].tileLo;
    g_BattleCommandRecords[g_BattleCommandQueue[0x2DA]].actorSlot = actorSlotId;
    pQueue = g_BattleCommandQueue;
    g_BattleCommandRecords[pQueue[0x2DA]].param = param;
    pQueue[0x2DA]++;
}
// A slot is only taken while g_BattleTextSlotCount is below this, the number of
// rows the buffer has room for.
#define BATTLE_TEXT_SLOT_MAX 9

void BattleQueueCommandFA(u8 argIndex, u8 actorSlotId) {
    u8 *pQueue;

    if (g_BattleTextSlotCount < BATTLE_TEXT_SLOT_MAX) {
        g_BattleTextSlotRects[g_BattleTextSlotCount].textWidth =
            SystemRenderStringEntry(GetStringEntry(g_BattleTextStringBank, g_BattleCommandArgMessageIds[argIndex * 8]),
                                    g_BattleTextSlotRects[g_BattleTextSlotCount].pBuf,
                                    BATTLE_TEXT_SLOT_BUFFER_SIZE,
                                    g_BattleTextSlotCount & 1);
        BattleLoadImageAndSync(&g_BattleTextSlotRects[g_BattleTextSlotCount].rect,
                               g_BattleTextSlotRects[g_BattleTextSlotCount].pBuf);
        g_BattleCommandRecords[g_BattleCommandQueue[0x2DA]].actorSlot = actorSlotId;
        g_BattleCommandRecords[g_BattleCommandQueue[0x2DA]].command = 0xFA;
        pQueue = g_BattleCommandQueue;
        g_BattleCommandRecords[pQueue[0x2DA]].param = g_BattleTextSlotCount++;
        pQueue[0x2DA]++;
    }
}
void BattleQueueCommandF7(u8 param, u8 actorSlotId) {
    u8 *pQueue;

    g_BattleCommandRecords[g_BattleCommandQueue[0x2DA]].actorSlot = actorSlotId;
    g_BattleCommandRecords[g_BattleCommandQueue[0x2DA]].command = 0xF7;
    pQueue = g_BattleCommandQueue;
    g_BattleCommandRecords[pQueue[0x2DA]].param = param;
    pQueue[0x2DA]++;
}
