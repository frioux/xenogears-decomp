#include "common.h"
#include "main/game.h"
#include "psyq/libgpu.h"
#include "system/memory.h"
#include "system/math.h"
#include "field/main.h"
#include "field/actor.h"
#include "field/effects.h"
#include "field/graphics.h"
#include "field/particles.h"

// Sprite slots in the g_FieldSpriteSlots list (the dimensions of SpriteList)
#define FIELD_SPRITE_SLOT_COUNT 33
// Screen overlay polygons and screen strip columns built by the init functions below
#define FIELD_OVERLAY_POLY_COUNT 3
#define FIELD_SCREEN_STRIP_COUNT 5
// One font glyph is a 9x16 cell; the glyph atlas holds 7 cells per row
#define FIELD_GLYPH_WIDTH 9
#define FIELD_GLYPH_HEIGHT 16
#define FIELD_GLYPH_ATLAS_COLUMNS 7
// First code of the font's own glyph range, and the number of codes in it
#define FIELD_FONT_GLYPH_CODE_BASE 0x8540
#define FIELD_FONT_GLYPH_COUNT 0x340
// Characters one text row holds
#define FIELD_TEXT_ROW_CHAR_COUNT 28


s32 FieldActorModelComputeCenterAndSize(FieldActorModelData* pModel) {
    s32 minX;
    s32 minY;
    s32 minZ;
    FieldActorModelBounds* pBounds;
    s32 deltaX;
    s32 deltaY;
    s32 deltaZ;
    s32 maxDelta;

    pBounds = pModel->pBounds;
    maxDelta = pBounds->max.vx - (minX = pBounds->min.vx);
    deltaX = maxDelta;
    deltaY = pBounds->max.vy - (minY = pBounds->min.vy);
    deltaZ = pBounds->max.vz - (minZ = pBounds->min.vz);
    if (deltaY > maxDelta) {
        maxDelta = deltaY;
    }
    if (deltaZ > maxDelta) {
        maxDelta = deltaZ;
    }

    pModel->centerX = deltaX / 2 + minX;
    pModel->centerY = deltaY / 2 + minY;
    pModel->centerZ = deltaZ / 2 + minZ;
    pModel->size = maxDelta * 2 + 1;
    return maxDelta * 2 + 1;
}

extern MATRIX g_FieldModelScreenMatrix;
extern s32 g_FieldScreenScrollX;
extern s32 g_FieldScreenScrollY;

// Project the two silhouette points of a model and check they are on screen
s32 FieldActorModelIsOnScreen(FieldActorModelData* pModel) {
    VECTOR vec;
    SVECTOR point;
    long flag;
    long sxy;
    long p;
    s32 size;
    int y1;
    int x1;
    int y2;
    int x2;

    RotTrans((SVECTOR*)&pModel->centerX, &vec, &flag);
    g_FieldModelScreenMatrix.t[0] = vec.vx;
    g_FieldModelScreenMatrix.t[1] = vec.vy;
    g_FieldModelScreenMatrix.t[2] = vec.vz;
    SetRotMatrix(&g_FieldModelScreenMatrix);
    SetTransMatrix(&g_FieldModelScreenMatrix);

    size = pModel->size;
    point.vx = -size;
    point.vy = -size;
    point.vz = 0;
    RotTransPers(&point, &sxy, &p, &flag);
    y1 = sxy >> 16;
    x1 = (s16)sxy;

    point.vx = size;
    point.vy = size;
    point.vz = 0;
    RotTransPers(&point, &sxy, &p, &flag);
    y2 = sxy >> 16;
    x2 = (s16)sxy;

    if (y1 < g_FieldScreenScrollY + 224 && -g_FieldScreenScrollY < y2 && x1 < g_FieldScreenScrollX + 320 && -g_FieldScreenScrollX < x2) {
        return 0;
    }
    return -1;
}

extern SpriteList* g_FieldSpriteSlots;

void FieldFreeSpriteList(void) {
    HeapFree(g_FieldSpriteSlots);
    DrawSync(0);
}

void FieldInitSpriteList(void) {
    RECT rect;
    SPRT* pSprite;
    SPRT* pSprite2;
    int i;

    g_FieldSpriteSlots = HeapAlloc(0x840, 0x0);
    
    rect.x = 0;
    rect.y = 0;
    rect.w = 0xFF;
    rect.h = 0xFF;
    
    for (i = 0; i < FIELD_SPRITE_SLOT_COUNT; i++) {
        SetDrawMode(&g_FieldSpriteSlots->drModes[i][0], 0, 0, GetTPage(0, 0, 0x3C0, 0x100) & 0xFFFF, &rect);
        SetDrawMode(&g_FieldSpriteSlots->drModes[i][1], 0, 0, GetTPage(0, 0, 0x3C0, 0x140) & 0xFFFF, &rect);
        pSprite = &g_FieldSpriteSlots->sprites[i][0];
        pSprite2 = &g_FieldSpriteSlots->sprites[i][1];
        
        SetSprt(pSprite);
        setRGB0(pSprite, 0x80, 0x80, 0x80);
        if (i == 0) {
            setUV0(pSprite, 0xE0, 0x70);
            setWH(pSprite, 0x10, 0x10);
        } else {
            setUV0(pSprite, 0xE0, 0x60);
            setWH(pSprite, 8, 8);
        }
        setXY0(pSprite, 0xA0, 0x70);
        pSprite->clut = GetClut(0x100, 0xF7);
        *pSprite2 = *pSprite;
    };
}

// Set RGB of sprites
void FieldSetSpriteColor(int index, int red, int green, int blue) {
    setRGB0(&g_FieldSpriteSlots->sprites[index][0], red, green, blue);
    setRGB0(&g_FieldSpriteSlots->sprites[index][1], red, green, blue);
}

void FieldDrawSprite(int index, int x, int y, int type) {
    switch (type) {
        case 0:
            y -= 0xC;
            x -= 4;
            break;
        case 1:
            y -= 4;
            x -= 4;
            break;
    }

    g_FieldSpriteSlots->sprites[index][g_FieldCurRenderContextIndex].x0 = x;
    g_FieldSpriteSlots->sprites[index][g_FieldCurRenderContextIndex].y0 = y;
    addPrim(g_FieldCurRenderContext->ot3, &g_FieldSpriteSlots->sprites[index][g_FieldCurRenderContextIndex]);
    addPrim(g_FieldCurRenderContext->ot3, &g_FieldSpriteSlots->drModes[index][g_FieldCurRenderContextIndex]);
}

extern SpriteList2* g_FieldScreenOverlaySprites;
extern PolyList2* g_FieldScreenOverlayPolys;

void FieldInitScreenOverlayPrims(void) {
    RECT rect;
    POLY_FT4* pPoly;
    POLY_FT4* pPoly2;
    SPRT* pSprite;
    SPRT* pSprite2;
    int i;

    g_FieldScreenOverlayPolys = HeapAlloc(0x2F8, 0x0);
    g_FieldScreenOverlaySprites = HeapAlloc(0x400, 0x0);
    
    rect.x = 0;
    rect.y = 0;
    rect.w = 0xFF;
    rect.h = 0xFF;
    
    for (i = 0; i < 4; i++) {
        SetDrawMode(&g_FieldScreenOverlaySprites->drModes[i][0], 0, 0, GetTPage(0, 0, 0x3C0, 0x140), &rect);
        SetDrawMode(&g_FieldScreenOverlaySprites->drModes[i][1], 0, 0, GetTPage(0, 0, 0x3C0, 0x140), &rect);
        pSprite = &g_FieldScreenOverlaySprites->sprites[i][0];
        pSprite2 = pSprite + 1;
        SetSprt(pSprite);
        setRGB0(pSprite, 0x80, 0x80, 0x80);
        setXY0(pSprite, 0xA0, 0x70);
        if (i == 0) {
            setUV0(pSprite, 0xE0, 0x70);
            setWH(pSprite, 0x10, 0x10);
        } else {
            setUV0(pSprite, 0xE0, 0x60);
            setWH(pSprite, 0x8, 0x8);
        }
        pSprite->clut = GetClut(0x100, 0xF7);
        *pSprite2 = *pSprite;
    }

    for (i = 0; i < FIELD_OVERLAY_POLY_COUNT; i++) {
        pPoly = &g_FieldScreenOverlayPolys->polys[i][0];
        pPoly2 = pPoly + 1;
        SetPolyFT4(pPoly);
        setXY4(pPoly, 
           i * 0x80, 0x0, 
           i * 0x80 + 0x80, 0x0, 
           i * 0x80, 0xDF, 
           i * 0x80 + 0x80, 0xDF
        );
        setRECT(&g_FieldScreenOverlayPolys->rects[i][0], 0x0, 0x0, 0xFF, 0xFF);
        setRECT(&g_FieldScreenOverlayPolys->rects[i][1], 0x0, 0x0, 0xFF, 0xFF);
        SetDrawMode(&g_FieldScreenOverlayPolys->drModes[i][0], 0, 0, GetTPage(1, 0, 0x300 + (i * 0x40), 0x100), &g_FieldScreenOverlayPolys->rects[i][0]);
        SetDrawMode(&g_FieldScreenOverlayPolys->drModes[i][1], 0, 0, GetTPage(1, 0, 0x300 + (i * 0x40), 0x100), &g_FieldScreenOverlayPolys->rects[i][1]);
        setRGB0(pPoly, 0x80, 0x80, 0x80);
        SetSemiTrans(pPoly, 0x1);
        setUV4(pPoly, 0x0, 0x0, 0x80, 0x0, 0x0, 0xDF, 0x80, 0xDF);
        pPoly->tpage = GetTPage(1, 0, 0x300 + (i * 0x40), 0x100);
        pPoly->clut = GetClut(0, 0xF6);
        *pPoly2 = *pPoly;
    }
}

// Check whether the inventory holds at least one of the given item
s32 FieldInventoryHasItem(int itemId) {
    int i;

    for (i = 0; i < MAX_INVENTORY_ITEMS; i++) {
        if (g_pGameState->itemIDs[i] == itemId && g_pGameState->itemQuantities[i] != 0) {
            return 0;
        }
    }
    return -1;
}

extern SpriteList2* g_FieldScreenOverlaySprites;
extern PolyList2* g_FieldScreenOverlayPolys;

extern s32 g_FieldScreenOverlayOffsetX;
extern s32 g_FieldScreenOverlayOffsetY;
extern s32 g_PlayerActorIndex;
extern s32 g_FieldScreenOverlayScaleX;
extern s32 g_FieldScreenOverlayScaleY;

void FieldDrawScreenOverlayPrims(int color) {
    ActorData* pActor;
    int i;
    int y;
    int x;
    
    pActor = g_FieldActors[g_PlayerActorIndex].pActorData;
    x = (CONV_TO_GTE(pActor->position.vx) * g_FieldScreenOverlayScaleX) >> 0x10;
    y = -(CONV_TO_GTE(pActor->position.vz) * g_FieldScreenOverlayScaleY) >> 0x10;
    
    for (i = 0; i < 1; i++) {
        if (i == 0) {
            y -= 0xC;
            x -= 4;
        }
        
        g_FieldScreenOverlaySprites->sprites[i][g_FieldCurRenderContextIndex].x0 = x + g_FieldScreenOverlayOffsetX;
        g_FieldScreenOverlaySprites->sprites[i][g_FieldCurRenderContextIndex].y0 = y + g_FieldScreenOverlayOffsetY;
        
        setRGB0(&g_FieldScreenOverlaySprites->sprites[i][g_FieldCurRenderContextIndex & 1], color, color, color);
        addPrim(g_FieldCurRenderContext->ot3, &g_FieldScreenOverlaySprites->sprites[i][g_FieldCurRenderContextIndex]);
        addPrim(g_FieldCurRenderContext->ot3, &g_FieldScreenOverlaySprites->drModes[i][g_FieldCurRenderContextIndex]);
    }

    for (i = 0; i < FIELD_OVERLAY_POLY_COUNT; i++) {
        setRGB0(&g_FieldScreenOverlayPolys->polys[i][g_FieldCurRenderContextIndex & 1], color, color, color);
        addPrim(g_FieldCurRenderContext->ot3, &g_FieldScreenOverlayPolys->polys[i][g_FieldCurRenderContextIndex]);
        addPrim(g_FieldCurRenderContext->ot3, &g_FieldScreenOverlayPolys->drModes[i][g_FieldCurRenderContextIndex]);
    }
}

s32 FieldCheckSpriteSlotFlag(s32 index) {
    switch (index) {
        case 0:
            if (g_pGameState->fieldScriptMemory[0x73] & 0x8) {
                return 0;
            }
            break;
        case 1:
            if (g_pGameState->fieldScriptMemory[0x73] & 0x10) {
                return 0;
            }
            break;
        case 2:
            if (g_pGameState->fieldScriptMemory[0x73] & 0x20) {
                return 0;
            }
            break;
        case 3:
            if (g_pGameState->fieldScriptMemory[0x73] & 0x40) {
                return 0;
            }
            break;
        case 4:
            if (!(g_pGameState->fieldScriptMemory[0x73] & 0x80)) {
                return 0;
            }
            break;
    }
    return -1;
}

extern RECT g_FieldSpriteSlotRects[5];

// Load the sprite slot sheet and copy each slot without its flag set into VRAM.
// Parked at 84.34% (624 bytes / 156 insns, retail 668 / 164; frame and spills differ).
// Retail keeps slot*8 in a register and indexes g_FieldSpriteSlotRects[slot] for x,
// strength-reducing .y/.w/.h; the plain indexed source does that too but allocates
// eight fewer stack words and scores 70.32% (592 bytes), so the hand-walked pY/pW/pH
// body below is kept for its score. No compiler in ~/xw/gcc-extra does better.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/field/nonmatchings/main/misc9", func_800AB808);
#else
void func_800AB808(void) {
    TIM_IMAGE tim;
    u_long* pFile;
    u_long* pImage;
    u_long* pDst;
    RECT* pRect;
    s16* pH;
    s16* pW;
    s16* pY;
    s16* pSlotW;
    s16* pSlotY;
    u_long* pSrc;
    s32 slot;
    s32 j;

    pFile = HeapAlloc(ArchiveDecodeAlignedSize(0x802), 0);
    ArchiveReadFileToBuffer(0x802, pFile, 0, 0x80);
    ArchiveCdDataSync(0);
    pImage = HeapAlloc(0xF20, 0);
    OpenTIM(pFile);
    if (ReadTIM(&tim) != 0) {
        pH = &g_FieldSpriteSlotRects[0].h;
        pW = &g_FieldSpriteSlotRects[0].w;
        pY = &g_FieldSpriteSlotRects[0].y;
        pRect = &g_FieldSpriteSlotRects[0];
        slot = 0;
        do {
            if (FieldCheckSpriteSlotFlag(slot) == -1 && tim.paddr != NULL) {
                pSlotW = pW;
                pSlotY = pY;
                pDst = pImage;
                pSrc = tim.paddr;
                for (j = 0; j < *pH; j++) {
                    memcpy(pDst, pSrc + (j + *pSlotY) * 0x50 + g_FieldSpriteSlotRects[slot].x / 4, *pSlotW);
                    pDst += *pSlotW / 4;
                }
                tim.prect->x = pRect->x / 2 + 0x300;
                tim.prect->y = *pY + 0x100;
                tim.prect->w = *pW / 2;
                tim.prect->h = *pH;
                LoadImage(tim.prect, pImage);
                DrawSync(0);
            }
            pRect++;
            pH += 4;
            pW += 4;
            pY += 4;
            slot++;
        } while (slot < 5);
    }

    HeapFree(pFile);
    HeapFree(pImage);
}
#endif
















typedef struct {
    s32 mapNum;
    s32 unk4;
    s32 unk8;
    s32 archiveIndex;
    s32 itemId;
    s32 unk14;
    s32 unk18;
    s32 unk1C;
} FieldMapSpriteEntry; // Size: 0x20

extern FieldMapSpriteEntry g_FieldMapSpriteTable[];

extern s32 g_GameSceneMapNum;
extern u16 g_FieldButtonsPressedOnce;
extern void func_800AB808();

// Show the current map's full-screen picture until the button is pressed.
// Parked at 93.34% (608 bytes, retail 668). Residual: retail keeps the table base (s2)
// and index * 0x20 (s1) apart and re-adds them before each of seven field reads; cc1
// merges the sum into one register (8 insns and one saved register short).
// Ruled out: the search and body inside the loop, for(;;) with break, an inline
// element getter, the bare global, a volatile element pointer, every compiler in
// tools/ and ~/xw/gcc-extra.
// Lead: passing the five entry fields as arguments to an inline "show the picture" helper gives
// retail's shape of loading all of them before the first store (-1 instruction with a while search),
// but cc1 still folds base + index * 0x20 into one register.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/field/nonmatchings/main/misc9", func_800ABA98);
#else
void func_800ABA98(void) {
    RECT rect;
    FieldMapSpriteEntry* pTable;
    void* pImage;
    void* pFile;
    s32 mapNum;
    s32 archiveIndex;
    s32 index;

    mapNum = g_GameSceneMapNum & 0x3FFF;
    pTable = g_FieldMapSpriteTable;
    for (index = 0;; index++) {
        if (pTable[index].mapNum == 0xFFFF) {
            return;
        }
        if (pTable[index].mapNum == mapNum) {
            break;
        }
    }

    if (FieldInventoryHasItem(pTable[index].itemId) != -1) {
        g_FieldScreenOverlayScaleX = pTable[index].unk4;
        g_FieldScreenOverlayScaleY = pTable[index].unk8;
        archiveIndex = pTable[index].archiveIndex;
        g_FieldScreenOverlayOffsetX = pTable[index].unk14;
        g_FieldScreenOverlayOffsetY = pTable[index].unk18;
        rect.x = 0x300;
        rect.y = 0x100;
        rect.w = 0xA0;
        rect.h = 0x100;

        pImage = HeapAlloc(0x14000, 0);
        StoreImage(&rect, pImage);
        DrawSync(0);

        ArchiveCdDataSync(0);
        ArchiveSetIndex(4, 0);
        archiveIndex += 0x7FB;
        pFile = HeapAlloc(ArchiveDecodeAlignedSize(archiveIndex), 0);
        ArchiveReadFileToBuffer(archiveIndex, pFile, 0, 0x80);
        ArchiveCdDataSync(0);
        FieldLoadTIMWithClut((u_long*)pFile, 0x300, 0x100, 0, 0xF6, 0, 0);
        HeapFree(pFile);

        if (pTable[index].unk1C == 1) {
            func_800AB808();
        }
        FieldInitScreenOverlayPrims();

        for (index = 0; index < 0x10; index++) {
            FieldClearAndSwapOTag();
            FieldDrawScreenOverlayPrims(index << 3);
            FieldDisplay();
        }

        do {
            FieldClearAndSwapOTag();
            FieldDrawScreenOverlayPrims(0x80);
            FieldDisplay();
            FieldPollControllers();
        } while (!(g_FieldButtonsPressedOnce & 0x100));

        for (index = 0x10; index > 0; index--) {
            FieldClearAndSwapOTag();
            FieldDrawScreenOverlayPrims(index << 3);
            FieldDisplay();
        }

        DrawSync(0);
        HeapFree(g_FieldScreenOverlayPolys);
        HeapFree(g_FieldScreenOverlaySprites);
        LoadImage(&rect, pImage);
        DrawSync(0);
        HeapFree(pImage);
    }
}
#endif















extern SpriteList3 g_FieldScreenStripSprites;

void FieldInitScreenStripSprites(void) {
    int i;
    RECT rect;
    
    rect.x = 0;
    rect.y = 0;
    rect.w = 0xFF;
    rect.h = 0xFF;
    
    for (i = 0; i < FIELD_SCREEN_STRIP_COUNT; i++) {
        SetDrawMode(&g_FieldScreenStripSprites.drModes[i][0], 0, 0, GetTPage(1, 0, 0x280 + (i * 0x40), 0), &rect);
        SetDrawMode(&g_FieldScreenStripSprites.drModes[i][1], 0, 0, GetTPage(1, 0, 0x280 + (i * 0x40), 0), &rect);
        SetSprt(&g_FieldScreenStripSprites.sprites[i][0]);
        setRGB0(&g_FieldScreenStripSprites.sprites[i][0], 0x80, 0x80, 0x80);
        setXY0(&g_FieldScreenStripSprites.sprites[i][0], i * 0x80, 0x0);
        setUV0(&g_FieldScreenStripSprites.sprites[i][0], 0x0, 0x0);
        setWH(&g_FieldScreenStripSprites.sprites[i][0], 0x80, SCREEN_HEIGHT);
        SetSemiTrans(&g_FieldScreenStripSprites.sprites[i][0], 0);
        (&g_FieldScreenStripSprites.sprites[i][0])->clut = GetClut(0, 0xE8);
        g_FieldScreenStripSprites.sprites[i][1] = g_FieldScreenStripSprites.sprites[i][0];
    }
}

extern s16 g_FieldScreenStripSpritesEnabled;

void FieldDrawScreenStripSprites(void) {
    int i;

    if (g_FieldScreenStripSpritesEnabled) {
        for (i = 0; i < FIELD_SCREEN_STRIP_COUNT; i++) {
            addPrim(g_FieldCurRenderContext->ot3, &g_FieldScreenStripSprites.sprites[i][g_FieldCurRenderContextIndex]);
            addPrim(g_FieldCurRenderContext->ot3, &g_FieldScreenStripSprites.drModes[i][g_FieldCurRenderContextIndex]);
        }
    }
}

s32 FieldDecodeFontGlyph(u_char* pData, s32* pIsGlyph) {
    u_short code;

    code = (pData[0] << 8) | pData[1];
    if ((u_short)(code - FIELD_FONT_GLYPH_CODE_BASE) < FIELD_FONT_GLYPH_COUNT) {
        *pIsGlyph = 1;
        return code - FIELD_FONT_GLYPH_CODE_BASE;
    }
    *pIsGlyph = 0;
    return Krom2RawAdd(code);
}

// Expand the 15 16-bit rows of a 16x16 glyph bitmap into 18-byte rows of
// 0x00/0xFF mask bytes. A -1 source address means "blank glyph".
void FieldExpandGlyphBitmap(u_char* pDst, u_short* pSrc) {
    int i = 0;
    int bit;

    if (pSrc == (u_short*)-1) {
        u_char c = 0xFF;

        for (i = 0x11F; i >= 0; i--) {
            *pDst++ = c;
        }
        return;
    }

    for (i = 0; i < 0xF; i++) {
        for (bit = 7; bit >= 0; bit--) {
            *pDst++ = (u_char)((*pSrc & (1 << bit)) ? 0xFF : 0);
        }
        for (bit = 0xF; bit >= 8; bit--) {
            *pDst++ = (u_char)((*pSrc & (1 << bit)) ? 0xFF : 0);
        }
        *pDst++ = 0;
        *pDst++ = 0;
        pSrc++;
    }
}

extern s32 g_FieldTextRenderBytesRemaining;

void* FieldDrawTextRow(void* pData, s32 x, s32 frameIndex) {
    u_char glyph[0x120];
    RECT rect;
    RECT srcRect;
    u_char text[0x40];
    s32 isGlyph;
    s32 glyphCode;
    int i;
    int index;
    int line;

    rect.w = FIELD_GLYPH_WIDTH;
    rect.h = FIELD_GLYPH_HEIGHT;
    rect.y = frameIndex << 4;

    for (i = 0; i < 0x40; i++) {
        text[i] = ((u_char*)pData)[i];
    }
    for (i = 0x11F; i >= 0; i--) {
        glyph[i] = 0;
    }

    index = 0;
    if (g_FieldTextRenderBytesRemaining <= 0) {
        line = 0;
    } else {
        line = 0;
        while (line < FIELD_TEXT_ROW_CHAR_COUNT) {
            if (text[index] == 0xD) {
                index++;
                break;
            }
            glyphCode = FieldDecodeFontGlyph(&text[index], &isGlyph);
            index += 2;
            if (isGlyph == 1) {
                srcRect.w = FIELD_GLYPH_WIDTH;
                srcRect.h = FIELD_GLYPH_HEIGHT;
                srcRect.x = glyphCode % FIELD_GLYPH_ATLAS_COLUMNS * FIELD_GLYPH_WIDTH + 0x380;
                srcRect.y = glyphCode / FIELD_GLYPH_ATLAS_COLUMNS * FIELD_GLYPH_HEIGHT + 0x100;
                MoveImage(&srcRect, x + line * FIELD_GLYPH_WIDTH, frameIndex << 4);
            } else {
                FieldExpandGlyphBitmap(glyph, glyphCode);
                rect.x = x + line * FIELD_GLYPH_WIDTH;
                LoadImage(&rect, glyph);
            }
            DrawSync(0);
            line++;
        }
    }

    for (i = 0x11F; i >= 0; i--) {
        glyph[i] = 0;
    }
    for (; line < FIELD_TEXT_ROW_CHAR_COUNT; line++) {
        rect.x = x + line * FIELD_GLYPH_WIDTH;
        LoadImage(&rect, glyph);
        DrawSync(0);
    }

    g_FieldTextRenderBytesRemaining -= index;
    return (u_char*)pData + index;
}

extern int ArchiveDecodeAlignedSize(unsigned int entryIndex);
extern void ArchiveReadFileToBuffer(s32 index, void* pBuffer, u32 arg2, u32 flags);
extern void ArchiveCdDataSync(int mode);

extern s32 g_FieldTextRenderEnabled;
extern void* g_FieldTextRenderData;
extern void* g_FieldTextRenderCursor;
extern s32 g_FieldTextRenderRow;
extern s32 g_FieldTextRenderFrameCounter;
extern s32 g_FieldFontTimBuffer;

// Load the two archive files this effect needs
void FieldLoadTextRenderFiles(void) {
    ArchiveSetIndex(4, 0);
    g_FieldTextRenderBytesRemaining = ArchiveDecodeSize(0xAB);
    g_FieldTextRenderData = HeapAlloc(ArchiveDecodeAlignedSize(0xAB), 1);
    ArchiveReadFileToBuffer(0xAB, g_FieldTextRenderData, 0, 0x80);
    ArchiveCdDataSync(0);
    g_FieldFontTimBuffer = HeapAlloc(ArchiveDecodeAlignedSize(0xAC), 1);
    ArchiveReadFileToBuffer(0xAC, g_FieldFontTimBuffer, 0, 0x80);
    ArchiveCdDataSync(0);
}

// One 16-pixel text row: a draw mode and a sprite per column, duplicated for
// the two render contexts
typedef struct {
    DR_MODE drModes[2][4]; // 0x0
    SPRT sprites[2][4];    // 0x60
} FieldTextRowPrims; // Size: 0x100

extern POLY_GT4 g_FieldTextGradientTopQuads[2];
extern POLY_GT4 g_FieldTextGradientBottomQuads[2];
extern FieldTextRowPrims* g_FieldTextRenderPrimBlocks;

// Build the two gradient quads the text rows are drawn through, then allocate
// and fill the 16 rows of primitives
// Build the text crawl's primitives: the two gradient quads, fading the top and
// bottom of the screen to black, and one row of sprites and draw modes per line.
void func_800AC3AC(void) {
    FieldTextRowPrims* pRow;
    SPRT* pSprite;
    s32 i;
    s32 j;

    SetPolyGT4(&g_FieldTextGradientTopQuads[0]);
    SetPolyGT4(&g_FieldTextGradientBottomQuads[0]);

    g_FieldTextGradientTopQuads[0].r0 = g_FieldTextGradientTopQuads[0].g0 = g_FieldTextGradientTopQuads[0].b0 = 0xFF;
    g_FieldTextGradientTopQuads[0].r1 = g_FieldTextGradientTopQuads[0].g1 = g_FieldTextGradientTopQuads[0].b1 = 0xFF;
    g_FieldTextGradientTopQuads[0].r2 = g_FieldTextGradientTopQuads[0].g2 = g_FieldTextGradientTopQuads[0].b2 = 0;
    g_FieldTextGradientTopQuads[0].r3 = g_FieldTextGradientTopQuads[0].g3 = g_FieldTextGradientTopQuads[0].b3 = 0;
    g_FieldTextGradientBottomQuads[0].r0 = g_FieldTextGradientBottomQuads[0].g0 = g_FieldTextGradientBottomQuads[0].b0 = 0;
    g_FieldTextGradientBottomQuads[0].r1 = g_FieldTextGradientBottomQuads[0].g1 = g_FieldTextGradientBottomQuads[0].b1 = 0;
    g_FieldTextGradientBottomQuads[0].r2 = g_FieldTextGradientBottomQuads[0].g2 = g_FieldTextGradientBottomQuads[0].b2 = 0xFF;
    g_FieldTextGradientBottomQuads[0].r3 = g_FieldTextGradientBottomQuads[0].g3 = g_FieldTextGradientBottomQuads[0].b3 = 0xFF;
    setXYWH(&g_FieldTextGradientTopQuads[0], 0, 0, 0x280, 0x18);
    setXYWH(&g_FieldTextGradientBottomQuads[0], 0, 0xC8, 0x280, 0x18);
    g_FieldTextGradientTopQuads[0].u0 = 0;
    g_FieldTextGradientTopQuads[0].v0 = 0;
    g_FieldTextGradientTopQuads[0].u1 = 2;
    g_FieldTextGradientTopQuads[0].v1 = 0;
    g_FieldTextGradientTopQuads[0].u2 = 0;
    g_FieldTextGradientTopQuads[0].v2 = 2;
    g_FieldTextGradientTopQuads[0].u3 = 2;
    g_FieldTextGradientTopQuads[0].v3 = 2;
    g_FieldTextGradientBottomQuads[0].u0 = 0;
    g_FieldTextGradientBottomQuads[0].v0 = 0;
    g_FieldTextGradientBottomQuads[0].u1 = 2;
    g_FieldTextGradientBottomQuads[0].v1 = 0;
    g_FieldTextGradientBottomQuads[0].u2 = 0;
    g_FieldTextGradientBottomQuads[0].v2 = 2;
    g_FieldTextGradientBottomQuads[0].u3 = 2;
    g_FieldTextGradientBottomQuads[0].v3 = 2;

    g_FieldTextGradientTopQuads[0].tpage = GetTPage(1, 2, 0x3C0, 0x100);
    g_FieldTextGradientBottomQuads[0].tpage = GetTPage(1, 2, 0x3C0, 0x100);
    g_FieldTextGradientTopQuads[0].clut = GetClut(0, 0x1FF);
    g_FieldTextGradientBottomQuads[0].clut = GetClut(0, 0x1FF);
    SetSemiTrans(&g_FieldTextGradientTopQuads[0], 1);
    SetSemiTrans(&g_FieldTextGradientBottomQuads[0], 1);

    g_FieldTextGradientTopQuads[1] = g_FieldTextGradientTopQuads[0];
    g_FieldTextGradientBottomQuads[1] = g_FieldTextGradientBottomQuads[0];

    g_FieldTextRenderPrimBlocks = HeapAlloc(0x1000, 1);
    for (i = 0; i < 0x10; i++) {
        pRow = &g_FieldTextRenderPrimBlocks[i];
        pSprite = &pRow->sprites[0][0];
        SetSprt(pSprite);
        setRGB0(pSprite, 0x80, 0x80, 0x80);
        SetSemiTrans(pSprite, 0);
        pSprite->clut = GetClut(0, 0x1FF);
        setUV0(pSprite, 0, i << 4);
        setWH(pSprite, 0x80, 0x10);
        setXY0(pSprite, 0x40, i << 4);

        pRow->sprites[1][0] = pRow->sprites[0][0];
        pRow->sprites[0][1] = pRow->sprites[0][0];
        pRow->sprites[1][1] = pRow->sprites[0][0];
        pRow->sprites[0][2] = pRow->sprites[0][0];
        pRow->sprites[1][2] = pRow->sprites[0][0];
        pRow->sprites[0][3] = pRow->sprites[0][0];
        pRow->sprites[1][3] = pRow->sprites[0][0];

        for (j = 0; j < 4; j++) {
            g_FieldTextRenderPrimBlocks[i].sprites[0][j].x0 = 0x40 + j * 0x80;
            g_FieldTextRenderPrimBlocks[i].sprites[1][j].x0 = 0x40 + j * 0x80;
            SetDrawMode(&g_FieldTextRenderPrimBlocks[i].drModes[0][j], 0, 0, GetTPage(1, 0, 0x300 + j * 0x40, 0), 0);
            SetDrawMode(&g_FieldTextRenderPrimBlocks[i].drModes[1][j], 0, 0, GetTPage(1, 0, 0x300 + j * 0x40, 0), 0);
        }
    }
}

// Queue this frame's text crawl: the two gradient quads, then every row's sprites
// and draw modes, carrying each row's y over from the other buffer one line higher.
// The top and bottom quads are one [2][2] array: [0] is the top pair.
void func_800AC99C(void) {
    int buffer;
    int i;
    int j;
    int y;

    addPrim(g_FieldCurRenderContext->ot3,
            &((POLY_GT4(*)[2])g_FieldTextGradientTopQuads)[1][g_FieldCurRenderContextIndex]);
    addPrim(g_FieldCurRenderContext->ot3,
            &((POLY_GT4(*)[2])g_FieldTextGradientTopQuads)[0][g_FieldCurRenderContextIndex]);

    buffer = g_FieldCurRenderContextIndex;
    for (i = 0; i < 0x10; i++) {
        y = (g_FieldTextRenderPrimBlocks[i].sprites[(buffer + 1) & 1][0].y0 - 1) & 0xFF;
        g_FieldTextRenderPrimBlocks[i].sprites[buffer][0].y0 = y;
        g_FieldTextRenderPrimBlocks[i].sprites[buffer][1].y0 = y;
        g_FieldTextRenderPrimBlocks[i].sprites[buffer][2].y0 = y;
        g_FieldTextRenderPrimBlocks[i].sprites[buffer][3].y0 = y;
        for (j = 0; j < 4; j++) {
            addPrim(g_FieldCurRenderContext->ot3, &g_FieldTextRenderPrimBlocks[i].sprites[buffer][j]);
            addPrim(g_FieldCurRenderContext->ot3, &g_FieldTextRenderPrimBlocks[i].drModes[buffer][j]);
        }
    }
}















void FieldLoadFontTIMAndClearRect(void) {
    RECT rect;
    s32* pBuffer;
    s32 empty;
    int i;

    FieldLoadTIMWithClut((u_long*)g_FieldFontTimBuffer, 0x380, 0x100, 0, 0x1FF, 0, 0);
    DrawSync(0);
    HeapFree(g_FieldFontTimBuffer);

    pBuffer = HeapAlloc(0x200, 1);
    empty = -1;
    for (i = 0x7F; i >= 0; i--) {
        pBuffer[i] = empty;
    }

    rect.x = 0x3C0;
    rect.y = 0x100;
    rect.w = 0x40;
    rect.h = 4;
    LoadImage(&rect, pBuffer);
    DrawSync(0);
    HeapFree(pBuffer);
}

extern void FieldLoadTextRenderFiles();
extern void func_800AC3AC();

void FieldInitTextRender(void) {
    RECT rect; // unused, but the original frame has this 8-byte slot

    if (g_FieldTextRenderEnabled) {
        FieldLoadTextRenderFiles();
        func_800AC3AC();
        g_FieldTextRenderFrameCounter = 0;
        g_FieldTextRenderRow = 0xF;
        g_FieldTextRenderCursor = g_FieldTextRenderData;
    }
}


void FieldFreeTextRender(void) {
    if (g_FieldTextRenderEnabled) {
        HeapFree(g_FieldTextRenderData);
        HeapFree(g_FieldTextRenderPrimBlocks);
    }
}

void* FieldDrawTextRow(void* pData, s32 offset, s32 frame);

void FieldUpdateTextRender(void) {
    if (g_FieldTextRenderEnabled) {
        if ((g_FieldTextRenderFrameCounter & 0xF) == 0) {
            g_FieldTextRenderCursor = FieldDrawTextRow(g_FieldTextRenderCursor, 0x300, g_FieldTextRenderRow & 0xF);
            g_FieldTextRenderRow++;
        }
        g_FieldTextRenderFrameCounter++;
    }
}

short FieldScriptVMGetInstructionArgumentS16(int offset) {
    u_char* pData;

    pData = g_FieldScriptVMCurScriptData + (g_FieldScriptVMCurActor->scriptInstructionPointer + offset);
    return (pData[0] + (pData[1] << 8));
}

int FieldScriptVMGetInstructionArgument(int argumentIndex) {
    u_char* pData;

    pData = g_FieldScriptVMCurScriptData + (g_FieldScriptVMCurActor->scriptInstructionPointer + argumentIndex);
    return *pData | *(pData + 1) <<  8;
}

int FieldScriptVMGetArgument(int index) {
    int nArgument;

    nArgument = FieldScriptVMGetInstructionArgument(index);
    if (!(nArgument & 0x8000)) 
        return FieldScriptVMGetVariableValue(nArgument & 0xFFFF);
    return nArgument & 0x7FFF;
}
