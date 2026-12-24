#include "common.h"
#include "main/game.h"
#include "psyq/libgpu.h"
#include "system/memory.h"
#include "system/math.h"
#include "field/main.h"
#include "system/controller.h"
#include "field/actor.h"
#include "field/effects.h"
#include "field/graphics.h"
#include "field/particles.h"
#include "field/world.h"
#include "field/state.h"
#include "system/archive.h"
#include "field/script_vm.h"
#include "field/stream.h"
#include "psyq/libgte.h"
#include "psyq/memory.h"
#include "psyq/libapi.h"

// Sprite slots in the g_FieldSpriteSlots list (the dimensions of SpriteList)
// SCRIPT_VAR_AREA_MAP_PIECE_FLAGS: the bit of each area map piece
#define FIELD_AREA_MAP_PIECE_FLAG(index) (0x8 << (index))
// MAP_SPRITE entry of a map without one
#define FIELD_MAP_SPRITE_NONE 0xFFFF
// Byte of the text crawl that ends a row
#define FIELD_TEXT_CRAWL_LINE_END 0xD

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

// The bytes FieldExpandGlyphBitmap writes for one glyph
#define FIELD_GLYPH_BITMAP_SIZE 0x120
// Field archive entries of the scrolling text and its font
#define FIELD_TEXT_CRAWL_TEXT_FILE 0xAB
#define FIELD_TEXT_CRAWL_FONT_FILE 0xAC
// Rows of text on screen at once
#define FIELD_TEXT_CRAWL_ROW_COUNT 16
// Sprites each row is drawn as, their width and the x of the first, and the VRAM x the
// rows are rendered to
#define FIELD_TEXT_ROW_COLUMNS 4
#define FIELD_TEXT_COLUMN_WIDTH 0x80
#define FIELD_TEXT_SCREEN_X 0x40
#define FIELD_TEXT_ROW_VRAM_X 0x300
// Height of the gradient quads at the top and bottom of the crawl
#define FIELD_TEXT_GRADIENT_HEIGHT 24
// VRAM positions of the glyph atlas, its CLUT row and the white block the gradients use
#define FIELD_FONT_ATLAS_X 0x380
#define FIELD_FONT_ATLAS_Y 0x100
#define FIELD_FONT_CLUT_Y 0x1FF
#define FIELD_TEXT_WHITE_X 0x3C0
#define FIELD_TEXT_WHITE_Y 0x100
#define FIELD_TEXT_WHITE_SIZE 0x200
// Rows FieldExpandGlyphBitmap takes from a glyph
#define FIELD_GLYPH_BITMAP_ROWS 15

// The sprite list's two texture pages and its CLUT
#define FIELD_SPRITE_PAGE_X 0x3C0
#define FIELD_SPRITE_PAGE_Y0 0x100
#define FIELD_SPRITE_PAGE_Y1 0x140
#define FIELD_SPRITE_CLUT_X 0x100
#define FIELD_SPRITE_CLUT_Y 0xF7

// The area map picture: its VRAM position and CLUT row, the region saved while it is
// shown (in VRAM words and rows), and the frames it takes to fade in and out
#define FIELD_AREA_MAP_VRAM_X 0x300
#define FIELD_AREA_MAP_VRAM_Y 0x100
#define FIELD_AREA_MAP_CLUT_Y 0xF6
#define FIELD_AREA_MAP_SAVE_WIDTH 0xA0
#define FIELD_AREA_MAP_SAVE_HEIGHT 0x100
#define FIELD_AREA_MAP_FADE_FRAMES 16

// The screen strips: VRAM x of the first column's page, their width and CLUT row
#define FIELD_SCREEN_STRIP_VRAM_X 0x280
#define FIELD_SCREEN_STRIP_WIDTH 0x80
#define FIELD_SCREEN_STRIP_CLUT_Y 0xE8

s32 FieldActorModelComputeCenterAndSize(FieldActorModelData* pModel) {
    s32 minX;
    s32 minY;
    s32 minZ;
    ModelPart* pModelPart;
    s32 deltaX;
    s32 deltaY;
    s32 deltaZ;
    s32 maxDelta;

    pModelPart = pModel->pModelPart;
    maxDelta = pModelPart->boundsMax.vx - (minX = pModelPart->boundsMin.vx);
    deltaX = maxDelta;
    deltaY = pModelPart->boundsMax.vy - (minY = pModelPart->boundsMin.vy);
    deltaZ = pModelPart->boundsMax.vz - (minZ = pModelPart->boundsMin.vz);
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

    // The signed screen size: SCREEN_WIDTH/HEIGHT are unsigned and these values go negative
    if (y1 < g_FieldScreenScrollY + GFX_SCREEN_HEIGHT && -g_FieldScreenScrollY < y2 && x1 < g_FieldScreenScrollX + GFX_SCREEN_WIDTH && -g_FieldScreenScrollX < x2) {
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

    g_FieldSpriteSlots = HeapAlloc(sizeof(SpriteList), 0x0);
    
    rect.x = 0;
    rect.y = 0;
    rect.w = 0xFF;
    rect.h = 0xFF;
    
    for (i = 0; i < FIELD_SPRITE_SLOT_COUNT; i++) {
        SetDrawMode(&g_FieldSpriteSlots->drModes[i][0], 0, 0, GetTPage(0, 0, FIELD_SPRITE_PAGE_X, FIELD_SPRITE_PAGE_Y0) & 0xFFFF, &rect);
        SetDrawMode(&g_FieldSpriteSlots->drModes[i][1], 0, 0, GetTPage(0, 0, FIELD_SPRITE_PAGE_X, FIELD_SPRITE_PAGE_Y1) & 0xFFFF, &rect);
        pSprite = &g_FieldSpriteSlots->sprites[i][0];
        pSprite2 = &g_FieldSpriteSlots->sprites[i][1];
        
        SetSprt(pSprite);
        setRGB0(pSprite, FIELD_COLOR_NEUTRAL, FIELD_COLOR_NEUTRAL, FIELD_COLOR_NEUTRAL);
        if (i == 0) {
            setUV0(pSprite, 0xE0, 0x70);
            setWH(pSprite, 0x10, 0x10);
        } else {
            setUV0(pSprite, 0xE0, 0x60);
            setWH(pSprite, 8, 8);
        }
        setXY0(pSprite, FIELD_SCREEN_CENTER_X, FIELD_SCREEN_CENTER_Y);
        pSprite->clut = GetClut(FIELD_SPRITE_CLUT_X, FIELD_SPRITE_CLUT_Y);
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

extern SpriteList2* g_FieldAreaMapSprites;
extern PolyList2* g_FieldAreaMapPolys;

void FieldInitAreaMapPrims(void) {
    RECT rect;
    POLY_FT4* pPoly;
    POLY_FT4* pPoly2;
    SPRT* pSprite;
    SPRT* pSprite2;
    int i;

    // 0xA0 bytes more than sizeof(PolyList2); nothing here reads or writes past the struct.
    g_FieldAreaMapPolys = HeapAlloc(0x2F8, 0x0);
    g_FieldAreaMapSprites = HeapAlloc(sizeof(SpriteList2), 0x0);
    
    rect.x = 0;
    rect.y = 0;
    rect.w = 0xFF;
    rect.h = 0xFF;
    
    for (i = 0; i < 4; i++) {
        SetDrawMode(&g_FieldAreaMapSprites->drModes[i][0], 0, 0, GetTPage(0, 0, FIELD_SPRITE_PAGE_X, FIELD_SPRITE_PAGE_Y1), &rect);
        SetDrawMode(&g_FieldAreaMapSprites->drModes[i][1], 0, 0, GetTPage(0, 0, FIELD_SPRITE_PAGE_X, FIELD_SPRITE_PAGE_Y1), &rect);
        pSprite = &g_FieldAreaMapSprites->sprites[i][0];
        pSprite2 = pSprite + 1;
        SetSprt(pSprite);
        setRGB0(pSprite, FIELD_COLOR_NEUTRAL, FIELD_COLOR_NEUTRAL, FIELD_COLOR_NEUTRAL);
        setXY0(pSprite, FIELD_SCREEN_CENTER_X, FIELD_SCREEN_CENTER_Y);
        if (i == 0) {
            setUV0(pSprite, 0xE0, 0x70);
            setWH(pSprite, 0x10, 0x10);
        } else {
            setUV0(pSprite, 0xE0, 0x60);
            setWH(pSprite, 0x8, 0x8);
        }
        pSprite->clut = GetClut(FIELD_SPRITE_CLUT_X, FIELD_SPRITE_CLUT_Y);
        *pSprite2 = *pSprite;
    }

    for (i = 0; i < FIELD_OVERLAY_POLY_COUNT; i++) {
        pPoly = &g_FieldAreaMapPolys->polys[i][0];
        pPoly2 = pPoly + 1;
        SetPolyFT4(pPoly);
        setXY4(pPoly, 
           i * 0x80, 0x0, 
           i * 0x80 + 0x80, 0x0, 
           i * 0x80, 0xDF, 
           i * 0x80 + 0x80, 0xDF
        );
        setRECT(&g_FieldAreaMapPolys->rects[i][0], 0x0, 0x0, 0xFF, 0xFF);
        setRECT(&g_FieldAreaMapPolys->rects[i][1], 0x0, 0x0, 0xFF, 0xFF);
        SetDrawMode(&g_FieldAreaMapPolys->drModes[i][0], 0, 0, GetTPage(1, 0, FIELD_AREA_MAP_VRAM_X + (i * 0x40), FIELD_AREA_MAP_VRAM_Y), &g_FieldAreaMapPolys->rects[i][0]);
        SetDrawMode(&g_FieldAreaMapPolys->drModes[i][1], 0, 0, GetTPage(1, 0, FIELD_AREA_MAP_VRAM_X + (i * 0x40), FIELD_AREA_MAP_VRAM_Y), &g_FieldAreaMapPolys->rects[i][1]);
        setRGB0(pPoly, FIELD_COLOR_NEUTRAL, FIELD_COLOR_NEUTRAL, FIELD_COLOR_NEUTRAL);
        SetSemiTrans(pPoly, 0x1);
        setUV4(pPoly, 0x0, 0x0, 0x80, 0x0, 0x0, 0xDF, 0x80, 0xDF);
        pPoly->tpage = GetTPage(1, 0, FIELD_AREA_MAP_VRAM_X + (i * 0x40), FIELD_AREA_MAP_VRAM_Y);
        pPoly->clut = GetClut(0, FIELD_AREA_MAP_CLUT_Y);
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

extern s32 g_FieldAreaMapOffsetX;
extern s32 g_FieldAreaMapOffsetY;
extern s32 g_FieldAreaMapScaleX;
extern s32 g_FieldAreaMapScaleY;

void FieldDrawAreaMapPrims(int color) {
    ActorData* pActor;
    int i;
    int y;
    int x;
    
    pActor = g_FieldActors[g_PlayerActorIndex].pActorData;
    x = (CONV_TO_GTE(pActor->position.vx) * g_FieldAreaMapScaleX) >> 0x10;
    y = -(CONV_TO_GTE(pActor->position.vz) * g_FieldAreaMapScaleY) >> 0x10;
    
    for (i = 0; i < 1; i++) {
        if (i == 0) {
            y -= 0xC;
            x -= 4;
        }
        
        g_FieldAreaMapSprites->sprites[i][g_FieldCurRenderContextIndex].x0 = x + g_FieldAreaMapOffsetX;
        g_FieldAreaMapSprites->sprites[i][g_FieldCurRenderContextIndex].y0 = y + g_FieldAreaMapOffsetY;
        
        setRGB0(&g_FieldAreaMapSprites->sprites[i][g_FieldCurRenderContextIndex & 1], color, color, color);
        addPrim(g_FieldCurRenderContext->ot3, &g_FieldAreaMapSprites->sprites[i][g_FieldCurRenderContextIndex]);
        addPrim(g_FieldCurRenderContext->ot3, &g_FieldAreaMapSprites->drModes[i][g_FieldCurRenderContextIndex]);
    }

    for (i = 0; i < FIELD_OVERLAY_POLY_COUNT; i++) {
        setRGB0(&g_FieldAreaMapPolys->polys[i][g_FieldCurRenderContextIndex & 1], color, color, color);
        addPrim(g_FieldCurRenderContext->ot3, &g_FieldAreaMapPolys->polys[i][g_FieldCurRenderContextIndex]);
        addPrim(g_FieldCurRenderContext->ot3, &g_FieldAreaMapPolys->drModes[i][g_FieldCurRenderContextIndex]);
    }
}

s32 FieldCheckAreaMapPieceFlag(s32 index) {
    switch (index) {
        case 0:
            if (g_pGameState->fieldScriptMemory[SCRIPT_VAR_AREA_MAP_PIECE_FLAGS >> 1] & FIELD_AREA_MAP_PIECE_FLAG(0)) {
                return 0;
            }
            break;
        case 1:
            if (g_pGameState->fieldScriptMemory[SCRIPT_VAR_AREA_MAP_PIECE_FLAGS >> 1] & FIELD_AREA_MAP_PIECE_FLAG(1)) {
                return 0;
            }
            break;
        case 2:
            if (g_pGameState->fieldScriptMemory[SCRIPT_VAR_AREA_MAP_PIECE_FLAGS >> 1] & FIELD_AREA_MAP_PIECE_FLAG(2)) {
                return 0;
            }
            break;
        case 3:
            if (g_pGameState->fieldScriptMemory[SCRIPT_VAR_AREA_MAP_PIECE_FLAGS >> 1] & FIELD_AREA_MAP_PIECE_FLAG(3)) {
                return 0;
            }
            break;
        case 4:
            if (!(g_pGameState->fieldScriptMemory[SCRIPT_VAR_AREA_MAP_PIECE_FLAGS >> 1] & FIELD_AREA_MAP_PIECE_FLAG(4))) {
                return 0;
            }
            break;
    }
    return -1;
}

// Texture page rectangle of each sprite slot, one flat table of x, y, w, h (x and w in 8-bit texels)
extern s16 g_FieldAreaMapPieceRects[];
#define AREA_MAP_PIECE_COUNT 5
#define AREA_MAP_PIECE_X(slot) (g_FieldAreaMapPieceRects[(slot) * 4])
#define AREA_MAP_PIECE_Y(slot) (g_FieldAreaMapPieceRects[(slot) * 4 + 1])
#define AREA_MAP_PIECE_W(slot) (g_FieldAreaMapPieceRects[(slot) * 4 + 2])
#define AREA_MAP_PIECE_H(slot) (g_FieldAreaMapPieceRects[(slot) * 4 + 3])

// The sprite slot sheet, and the 32-bit words in one of its rows
#define AREA_MAP_PIECE_SHEET_FILE 0x802
#define AREA_MAP_PIECE_SHEET_PITCH 80
#define AREA_MAP_PIECE_BUFFER_SIZE 0xF20

// Load the sprite slot sheet and copy each slot without its flag set into VRAM.
void FieldLoadAreaMapPieces(void) {
    TIM_IMAGE tim;
    u_long* pFile;
    u_long* pImage;
    u_long* pDst;
    s32 slot;
    s32 j;

    pFile = HeapAlloc(ArchiveDecodeAlignedSize(AREA_MAP_PIECE_SHEET_FILE), 0);
    ArchiveReadFileToBuffer(AREA_MAP_PIECE_SHEET_FILE, pFile, 0, CdlModeSpeed);
    ArchiveCdDataSync(0);
    pImage = HeapAlloc(AREA_MAP_PIECE_BUFFER_SIZE, 0);
    OpenTIM(pFile);
    if (ReadTIM(&tim) != 0) {
        for (slot = 0; slot < AREA_MAP_PIECE_COUNT; slot++) {
            if (FieldCheckAreaMapPieceFlag(slot) == -1 && tim.paddr != NULL) {
                pDst = pImage;
                for (j = 0; j < AREA_MAP_PIECE_H(slot); j++) {
                    memcpy(pDst, &tim.paddr[AREA_MAP_PIECE_X(slot) / 4 + (AREA_MAP_PIECE_Y(slot) + j) * AREA_MAP_PIECE_SHEET_PITCH],
                           AREA_MAP_PIECE_W(slot));
                    pDst += AREA_MAP_PIECE_W(slot) / 4;
                }
                tim.prect->x = AREA_MAP_PIECE_X(slot) / 2 + FIELD_AREA_MAP_VRAM_X;
                tim.prect->y = AREA_MAP_PIECE_Y(slot) + FIELD_AREA_MAP_VRAM_Y;
                tim.prect->w = AREA_MAP_PIECE_W(slot) / 2;
                tim.prect->h = AREA_MAP_PIECE_H(slot);
                LoadImage(tim.prect, pImage);
                DrawSync(0);
            }
        }
    }

    HeapFree(pFile);
    HeapFree(pImage);
}

// One flat word table, eight words per map; map number 0xFFFF ends it
enum {
    MAP_NUM,
    SCALE_X,
    SCALE_Y,
    ARCHIVE_INDEX,
    ITEM_ID,
    OFFSET_X,
    OFFSET_Y,
    HAS_EXTRA_STEP,
    MAP_SPRITE_WORDS
};
#define MAP_SPRITE(index, word) (g_FieldMapSpriteTable[(index) * MAP_SPRITE_WORDS + (word)])

extern s32 g_FieldMapSpriteTable[];

// Show the current map's full-screen picture until the button is pressed.
void FieldShowAreaMap(void) {
    RECT rect;
    void* pImage;
    void* pFile;
    s32 mapNum;
    s32 archiveIndex;
    s32 index;

    mapNum = g_GameSceneMapNum & FIELD_MAP_NUM_BITS;
    for (index = 0;; index++) {
        if (MAP_SPRITE(index, MAP_NUM) == FIELD_MAP_SPRITE_NONE) {
            return;
        }
        if (mapNum == MAP_SPRITE(index, MAP_NUM)) {
            break;
        }
    }

    if (FieldInventoryHasItem(MAP_SPRITE(index, ITEM_ID)) != -1) {
        g_FieldAreaMapScaleX = MAP_SPRITE(index, SCALE_X);
        g_FieldAreaMapScaleY = MAP_SPRITE(index, SCALE_Y);
        archiveIndex = MAP_SPRITE(index, ARCHIVE_INDEX);
        g_FieldAreaMapOffsetX = MAP_SPRITE(index, OFFSET_X);
        g_FieldAreaMapOffsetY = MAP_SPRITE(index, OFFSET_Y);
        rect.x = FIELD_AREA_MAP_VRAM_X;
        rect.y = FIELD_AREA_MAP_VRAM_Y;
        rect.w = FIELD_AREA_MAP_SAVE_WIDTH;
        rect.h = FIELD_AREA_MAP_SAVE_HEIGHT;

        pImage = HeapAlloc(FIELD_AREA_MAP_SAVE_WIDTH * FIELD_AREA_MAP_SAVE_HEIGHT * 2, 0);
        StoreImage(&rect, pImage);
        DrawSync(0);

        ArchiveCdDataSync(0);
        ArchiveSetIndex(ARCHIVE_DIR_FIELD, 0);
        pFile = HeapAlloc(ArchiveDecodeAlignedSize(archiveIndex + FIELD_MAP_IMAGE_FIRST_FILE), 0);
        ArchiveReadFileToBuffer(archiveIndex + FIELD_MAP_IMAGE_FIRST_FILE, pFile, 0, CdlModeSpeed);
        ArchiveCdDataSync(0);
        FieldLoadTIMWithClut((u_long*)pFile, FIELD_AREA_MAP_VRAM_X, FIELD_AREA_MAP_VRAM_Y, 0, FIELD_AREA_MAP_CLUT_Y, 0, 0);
        HeapFree(pFile);

        if (MAP_SPRITE(index, HAS_EXTRA_STEP) == TRUE) {
            FieldLoadAreaMapPieces();
        }
        FieldInitAreaMapPrims();

        for (index = 0; index < FIELD_AREA_MAP_FADE_FRAMES; index++) {
            FieldClearAndSwapOTag();
            FieldDrawAreaMapPrims(index << 3);
            FieldDisplay();
        }

        do {
            FieldClearAndSwapOTag();
            FieldDrawAreaMapPrims(FIELD_COLOR_NEUTRAL);
            FieldDisplay();
            FieldPollControllers();
        } while (!(g_FieldP1ButtonsPressRepeat & CTRL_BTN_SELECT));

        for (index = FIELD_AREA_MAP_FADE_FRAMES; index > 0; index--) {
            FieldClearAndSwapOTag();
            FieldDrawAreaMapPrims(index << 3);
            FieldDisplay();
        }

        DrawSync(0);
        HeapFree(g_FieldAreaMapPolys);
        HeapFree(g_FieldAreaMapSprites);
        LoadImage(&rect, pImage);
        DrawSync(0);
        HeapFree(pImage);
    }
}

extern SpriteList3 g_FieldScreenStripSprites;

void FieldInitScreenStripSprites(void) {
    int i;
    RECT rect;
    
    rect.x = 0;
    rect.y = 0;
    rect.w = 0xFF;
    rect.h = 0xFF;
    
    for (i = 0; i < FIELD_SCREEN_STRIP_COUNT; i++) {
        SetDrawMode(&g_FieldScreenStripSprites.drModes[i][0], 0, 0, GetTPage(1, 0, FIELD_SCREEN_STRIP_VRAM_X + (i * 0x40), 0), &rect);
        SetDrawMode(&g_FieldScreenStripSprites.drModes[i][1], 0, 0, GetTPage(1, 0, FIELD_SCREEN_STRIP_VRAM_X + (i * 0x40), 0), &rect);
        SetSprt(&g_FieldScreenStripSprites.sprites[i][0]);
        setRGB0(&g_FieldScreenStripSprites.sprites[i][0], FIELD_COLOR_NEUTRAL, FIELD_COLOR_NEUTRAL, FIELD_COLOR_NEUTRAL);
        setXY0(&g_FieldScreenStripSprites.sprites[i][0], i * FIELD_SCREEN_STRIP_WIDTH, 0x0);
        setUV0(&g_FieldScreenStripSprites.sprites[i][0], 0x0, 0x0);
        setWH(&g_FieldScreenStripSprites.sprites[i][0], FIELD_SCREEN_STRIP_WIDTH, SCREEN_HEIGHT);
        SetSemiTrans(&g_FieldScreenStripSprites.sprites[i][0], 0);
        (&g_FieldScreenStripSprites.sprites[i][0])->clut = GetClut(0, FIELD_SCREEN_STRIP_CLUT_Y);
        g_FieldScreenStripSprites.sprites[i][1] = g_FieldScreenStripSprites.sprites[i][0];
    }
}

void FieldDrawScreenStripSprites(void) {
    int i;

    if (g_FieldScreenStripSpritesEnabled) {
        for (i = 0; i < FIELD_SCREEN_STRIP_COUNT; i++) {
            addPrim(g_FieldCurRenderContext->ot3, &g_FieldScreenStripSprites.sprites[i][g_FieldCurRenderContextIndex]);
            addPrim(g_FieldCurRenderContext->ot3, &g_FieldScreenStripSprites.drModes[i][g_FieldCurRenderContextIndex]);
        }
    }
}

s32 FieldDecodeFontGlyph(u_char* pData, s32* pIsAtlasGlyph) {
    u_short code;

    code = (pData[0] << 8) | pData[1];
    if ((u_short)(code - FIELD_FONT_GLYPH_CODE_BASE) < FIELD_FONT_GLYPH_COUNT) {
        *pIsAtlasGlyph = 1;
        return code - FIELD_FONT_GLYPH_CODE_BASE;
    }
    *pIsAtlasGlyph = 0;
    return Krom2RawAdd(code);
}

// Expand the 15 16-bit rows of a 16x16 glyph bitmap into 18-byte rows of
// 0x00/0xFF mask bytes. A -1 source address means "blank glyph".
void FieldExpandGlyphBitmap(u_char* pDst, u_short* pSrc) {
    int i = 0;
    int bit;

    if (pSrc == (u_short*)-1) {
        u_char c = 0xFF;

        for (i = FIELD_GLYPH_BITMAP_SIZE - 1; i >= 0; i--) {
            *pDst++ = c;
        }
        return;
    }

    for (i = 0; i < FIELD_GLYPH_BITMAP_ROWS; i++) {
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
    u_char glyph[FIELD_GLYPH_BITMAP_SIZE];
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
    for (i = FIELD_GLYPH_BITMAP_SIZE - 1; i >= 0; i--) {
        glyph[i] = 0;
    }

    index = 0;
    if (g_FieldTextRenderBytesRemaining <= 0) {
        line = 0;
    } else {
        line = 0;
        while (line < FIELD_TEXT_ROW_CHAR_COUNT) {
            if (text[index] == FIELD_TEXT_CRAWL_LINE_END) {
                index++;
                break;
            }
            glyphCode = FieldDecodeFontGlyph(&text[index], &isGlyph);
            index += 2;
            if (isGlyph == 1) {
                srcRect.w = FIELD_GLYPH_WIDTH;
                srcRect.h = FIELD_GLYPH_HEIGHT;
                srcRect.x = glyphCode % FIELD_GLYPH_ATLAS_COLUMNS * FIELD_GLYPH_WIDTH + FIELD_FONT_ATLAS_X;
                srcRect.y = glyphCode / FIELD_GLYPH_ATLAS_COLUMNS * FIELD_GLYPH_HEIGHT + FIELD_FONT_ATLAS_Y;
                MoveImage(&srcRect, x + line * FIELD_GLYPH_WIDTH, frameIndex << 4);
            } else {
                FieldExpandGlyphBitmap(glyph, (u_short *)glyphCode);
                rect.x = x + line * FIELD_GLYPH_WIDTH;
                LoadImage(&rect, glyph);
            }
            DrawSync(0);
            line++;
        }
    }

    for (i = FIELD_GLYPH_BITMAP_SIZE - 1; i >= 0; i--) {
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

extern void* g_FieldTextRenderData;
extern void* g_FieldTextRenderCursor;
extern s32 g_FieldTextRenderRow;
extern s32 g_FieldTextRenderFrameCounter;
extern u_long* g_FieldFontTimBuffer;

// Load the two archive files this effect needs
void FieldLoadTextRenderFiles(void) {
    ArchiveSetIndex(ARCHIVE_DIR_FIELD, 0);
    g_FieldTextRenderBytesRemaining = ArchiveDecodeSize(FIELD_TEXT_CRAWL_TEXT_FILE);
    g_FieldTextRenderData = HeapAlloc(ArchiveDecodeAlignedSize(FIELD_TEXT_CRAWL_TEXT_FILE), 1);
    ArchiveReadFileToBuffer(FIELD_TEXT_CRAWL_TEXT_FILE, g_FieldTextRenderData, 0, CdlModeSpeed);
    ArchiveCdDataSync(0);
    g_FieldFontTimBuffer = HeapAlloc(ArchiveDecodeAlignedSize(FIELD_TEXT_CRAWL_FONT_FILE), 1);
    ArchiveReadFileToBuffer(FIELD_TEXT_CRAWL_FONT_FILE, g_FieldFontTimBuffer, 0, CdlModeSpeed);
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
void FieldInitTextCrawlPrims(void) {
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
    setXYWH(&g_FieldTextGradientTopQuads[0], 0, 0, FIELD_SCREEN_HIRES_WIDTH, FIELD_TEXT_GRADIENT_HEIGHT);
    setXYWH(&g_FieldTextGradientBottomQuads[0], 0, GFX_SCREEN_HEIGHT - FIELD_TEXT_GRADIENT_HEIGHT, FIELD_SCREEN_HIRES_WIDTH,
            FIELD_TEXT_GRADIENT_HEIGHT);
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

    g_FieldTextGradientTopQuads[0].tpage = GetTPage(1, 2, FIELD_TEXT_WHITE_X, FIELD_TEXT_WHITE_Y);
    g_FieldTextGradientBottomQuads[0].tpage = GetTPage(1, 2, FIELD_TEXT_WHITE_X, FIELD_TEXT_WHITE_Y);
    g_FieldTextGradientTopQuads[0].clut = GetClut(0, FIELD_FONT_CLUT_Y);
    g_FieldTextGradientBottomQuads[0].clut = GetClut(0, FIELD_FONT_CLUT_Y);
    SetSemiTrans(&g_FieldTextGradientTopQuads[0], 1);
    SetSemiTrans(&g_FieldTextGradientBottomQuads[0], 1);

    g_FieldTextGradientTopQuads[1] = g_FieldTextGradientTopQuads[0];
    g_FieldTextGradientBottomQuads[1] = g_FieldTextGradientBottomQuads[0];

    g_FieldTextRenderPrimBlocks = HeapAlloc(FIELD_TEXT_CRAWL_ROW_COUNT * sizeof(FieldTextRowPrims), 1);
    for (i = 0; i < FIELD_TEXT_CRAWL_ROW_COUNT; i++) {
        pRow = &g_FieldTextRenderPrimBlocks[i];
        pSprite = &pRow->sprites[0][0];
        SetSprt(pSprite);
        setRGB0(pSprite, FIELD_COLOR_NEUTRAL, FIELD_COLOR_NEUTRAL, FIELD_COLOR_NEUTRAL);
        SetSemiTrans(pSprite, 0);
        pSprite->clut = GetClut(0, FIELD_FONT_CLUT_Y);
        setUV0(pSprite, 0, i << 4);
        setWH(pSprite, FIELD_TEXT_COLUMN_WIDTH, FIELD_GLYPH_HEIGHT);
        setXY0(pSprite, FIELD_TEXT_SCREEN_X, i << 4);

        pRow->sprites[1][0] = pRow->sprites[0][0];
        pRow->sprites[0][1] = pRow->sprites[0][0];
        pRow->sprites[1][1] = pRow->sprites[0][0];
        pRow->sprites[0][2] = pRow->sprites[0][0];
        pRow->sprites[1][2] = pRow->sprites[0][0];
        pRow->sprites[0][3] = pRow->sprites[0][0];
        pRow->sprites[1][3] = pRow->sprites[0][0];

        for (j = 0; j < FIELD_TEXT_ROW_COLUMNS; j++) {
            g_FieldTextRenderPrimBlocks[i].sprites[0][j].x0 = FIELD_TEXT_SCREEN_X + j * FIELD_TEXT_COLUMN_WIDTH;
            g_FieldTextRenderPrimBlocks[i].sprites[1][j].x0 = FIELD_TEXT_SCREEN_X + j * FIELD_TEXT_COLUMN_WIDTH;
            SetDrawMode(&g_FieldTextRenderPrimBlocks[i].drModes[0][j], 0, 0, GetTPage(1, 0, FIELD_TEXT_ROW_VRAM_X + j * 0x40, 0), 0);
            SetDrawMode(&g_FieldTextRenderPrimBlocks[i].drModes[1][j], 0, 0, GetTPage(1, 0, FIELD_TEXT_ROW_VRAM_X + j * 0x40, 0), 0);
        }
    }
}

// Queue this frame's text crawl: the two gradient quads, then every row's sprites
// and draw modes, carrying each row's y over from the other buffer one line higher.
// The top and bottom quads are one [2][2] array: [0] is the top pair.
void FieldDrawTextCrawl(void) {
    int buffer;
    int i;
    int j;
    int y;

    addPrim(g_FieldCurRenderContext->ot3,
            &((POLY_GT4(*)[2])g_FieldTextGradientTopQuads)[1][g_FieldCurRenderContextIndex]);
    addPrim(g_FieldCurRenderContext->ot3,
            &((POLY_GT4(*)[2])g_FieldTextGradientTopQuads)[0][g_FieldCurRenderContextIndex]);

    buffer = g_FieldCurRenderContextIndex;
    for (i = 0; i < FIELD_TEXT_CRAWL_ROW_COUNT; i++) {
        y = (g_FieldTextRenderPrimBlocks[i].sprites[(buffer + 1) & 1][0].y0 - 1) & 0xFF;
        g_FieldTextRenderPrimBlocks[i].sprites[buffer][0].y0 = y;
        g_FieldTextRenderPrimBlocks[i].sprites[buffer][1].y0 = y;
        g_FieldTextRenderPrimBlocks[i].sprites[buffer][2].y0 = y;
        g_FieldTextRenderPrimBlocks[i].sprites[buffer][3].y0 = y;
        for (j = 0; j < FIELD_TEXT_ROW_COLUMNS; j++) {
            addPrim(g_FieldCurRenderContext->ot3, &g_FieldTextRenderPrimBlocks[i].sprites[buffer][j]);
            addPrim(g_FieldCurRenderContext->ot3, &g_FieldTextRenderPrimBlocks[i].drModes[buffer][j]);
        }
    }
}

void FieldUploadTextCrawlTextures(void) {
    RECT rect;
    s32* pBuffer;
    s32 white;
    int i;

    FieldLoadTIMWithClut(g_FieldFontTimBuffer, FIELD_FONT_ATLAS_X, FIELD_FONT_ATLAS_Y, 0, FIELD_FONT_CLUT_Y, 0, 0);
    DrawSync(0);
    HeapFree(g_FieldFontTimBuffer);

    pBuffer = HeapAlloc(FIELD_TEXT_WHITE_SIZE, 1);
    white = -1;
    for (i = FIELD_TEXT_WHITE_SIZE / sizeof(s32) - 1; i >= 0; i--) {
        pBuffer[i] = white;
    }

    rect.x = FIELD_TEXT_WHITE_X;
    rect.y = FIELD_TEXT_WHITE_Y;
    rect.w = 0x40;
    rect.h = 4;
    LoadImage(&rect, pBuffer);
    DrawSync(0);
    HeapFree(pBuffer);
}

void FieldInitTextRender(void) {
    RECT rect; // unused, but the original frame has this 8-byte slot

    if (g_FieldTextRenderEnabled) {
        FieldLoadTextRenderFiles();
        FieldInitTextCrawlPrims();
        g_FieldTextRenderFrameCounter = 0;
        g_FieldTextRenderRow = FIELD_TEXT_CRAWL_ROW_COUNT - 1;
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
        if ((g_FieldTextRenderFrameCounter & (FIELD_GLYPH_HEIGHT - 1)) == 0) {
            g_FieldTextRenderCursor = FieldDrawTextRow(g_FieldTextRenderCursor, FIELD_TEXT_ROW_VRAM_X, g_FieldTextRenderRow & (FIELD_TEXT_CRAWL_ROW_COUNT - 1));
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
    if (!(nArgument & FIELD_SCRIPT_ARG_IMMEDIATE)) 
        return FieldScriptVMGetVariableValue(nArgument & 0xFFFF);
    return nArgument & 0x7FFF;
}
