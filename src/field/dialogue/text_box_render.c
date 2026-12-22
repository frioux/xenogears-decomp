#include "common.h"
#include "field/actor.h"
#include "field/main.h"
#include "field/text_box.h"
#include "field/effects.h"
#include "system/memory.h"
#include "system/archive.h"
#include "system/sound.h"
#include "psyq/libetc.h"
#include "psyq/libcd.h"
#include "system/controller.h"
#include "field/world.h"
#include "field/state.h"

// Frame counter shared by every text box: it cycles 0..4 and picks the frame
// rect the cursor and the continue arrow are drawn with.
extern s32 g_FieldTextBoxFrameIndex;

// The frame rects of the text box, four shorts each: the eight border pieces, then the five
// cursor and the five continue arrow animation frames.
extern s16 g_FieldTextBoxFrameRects[];
#define TEXT_BOX_CURSOR_RECT 8
#define TEXT_BOX_ARROW_RECT 13

extern int SystemStringGetColumnOffset(void* pString);
extern int SystemStringGetRowOffset(void* pString);

// Same SystemString helpers as the group further down; the text box passes
// its string member.
extern void SystemStringSetLineOffset(void* pString, int value);
extern void SystemStringClearLineOffset(void* pString);

// Field's own pad button state, filled by FieldPollControllers.
extern u_short g_FieldButtonsPressedOnce;

// The clip rects of the sixteen draw modes below.
extern RECT g_FieldTextBoxDrawModeRects[];
// Two render contexts of sixteen draw modes each.
extern DR_MODE g_FieldTextBoxDrawModes[2][0x10];
extern int g_FieldTextBoxAllocationStates[4];

// Cursor up/down input for the text box holding the top message; moves the
// cursor within maxPosition and forwards the line offset to the string.
void FieldTextBoxUpdateCursorInput(int index, u_long* pOt, int ctx) {
    if (g_FieldTextBoxes[index].cursor.visibility == 0) {
        if (g_FieldTextBoxes[index].windowOpenTimer == 0) {
            if (g_FieldTextBoxes[index].order == 0) {
                if (g_FieldButtonsPressedOnce & CTRL_BTN_DOWN) {
                    g_FieldTextBoxes[index].cursor.curPosition++;
                    if (g_FieldTextBoxes[index].cursor.curPosition > g_FieldTextBoxes[index].cursor.maxPosition - 1) {
                        g_FieldTextBoxes[index].cursor.curPosition = 0;
                    }
                }
                if (g_FieldButtonsPressedOnce & CTRL_BTN_UP) {
                    g_FieldTextBoxes[index].cursor.curPosition--;
                    if (g_FieldTextBoxes[index].cursor.curPosition < 0) {
                        g_FieldTextBoxes[index].cursor.curPosition = g_FieldTextBoxes[index].cursor.maxPosition - 1;
                    }
                }
                SystemStringSetLineOffset(&g_FieldTextBoxes[index].string,
                    g_FieldTextBoxes[index].cursor.curPosition + g_FieldTextBoxes[index].cursor.startPosition);
            } else {
                SystemStringClearLineOffset(&g_FieldTextBoxes[index].string);
            }
        }
    }
}

void FieldTextBoxInitialize(void) {
    int i;
    RECT rect;

    rect.x = rect.y = 0;
    rect.w = rect.h = 0xFF;

    for (i = 0; i < 16; i++) {
        // The original sets each rect twice.
        g_FieldTextBoxDrawModeRects[i].x = g_FieldTextBoxDrawModeRects[i].y = 0;
        g_FieldTextBoxDrawModeRects[i].w = g_FieldTextBoxDrawModeRects[i].h = 0xFF;
        g_FieldTextBoxDrawModeRects[i].x = g_FieldTextBoxDrawModeRects[i].y = 0;
        g_FieldTextBoxDrawModeRects[i].w = g_FieldTextBoxDrawModeRects[i].h = 0xFF;
        SetDrawMode(&g_FieldTextBoxDrawModes[0][i], NULL, 0, GetTPage(0, 0, 0x380, 0x100), &g_FieldTextBoxDrawModeRects[i]);
        SetDrawMode(&g_FieldTextBoxDrawModes[1][i], NULL, 0, GetTPage(0, 0, 0x380, 0x100), &g_FieldTextBoxDrawModeRects[i]);
    }

    for (i = 0; i < 4; i++) {
        g_FieldTextBoxes[i].ownerActorID = 0xFF;
        g_FieldTextBoxes[i].talkingActorID = 0xFF;
        g_FieldTextBoxes[i].cursor.visibility = -1;
        g_FieldTextBoxes[i].continueArrow.visibility = -1;
        g_FieldTextBoxes[i].visibility = -1;
        g_FieldTextBoxes[i].status = -1;
        g_FieldTextBoxes[i].order = TEXT_BOX_UNINITIALIZED;
        g_FieldTextBoxes[i].ownerActorID = 0xFF;
        g_FieldTextBoxes[i].drawOnTop = 0;

        FieldTextBoxInitializePrimitives(i);
        g_FieldTextBoxAllocationStates[i] = -1;
        SetDrawMode(&g_FieldTextBoxes[i].drawModes[0], NULL, 0, GetTPage(0, 0, 0x300, 0x100), &rect);
        SetDrawMode(&g_FieldTextBoxes[i].drawModes[1], NULL, 0, GetTPage(0, 0, 0x300, 0x100), &rect);
    }
}

void FieldTextBoxSetRect(int index, int x, int y, int width, s32 height) {
    g_FieldTextBoxes[index].window.rect.x = x;
    g_FieldTextBoxes[index].window.rect.y = y;
    g_FieldTextBoxes[index].window.rect.w = width;
    g_FieldTextBoxes[index].window.rect.h = height;
}

// Place a portrait quad: x - 1 and x + width when facing right, mirrored when
// flipped.
void FieldTextBoxSetPortraitQuad(POLY_FT4* pPoly, int x, int y, int width, int height, int flip) {
    if (!flip) {
        x--;
        pPoly->x0 = x;
        pPoly->x1 = x + width;
        pPoly->x2 = x;
        pPoly->x3 = x + width;
    } else {
        pPoly->x1 = x;
        pPoly->x0 = x + width;
        pPoly->x3 = x;
        pPoly->x2 = x + width;
    }
    pPoly->y0 = y;
    pPoly->y1 = y;
    pPoly->y2 = y + height;
    pPoly->y3 = y + height;
}

void FieldTextBoxDrawWindow(u_long* pOt, int ctx, int index) {
    s32 x;
    s32 y;
    s32 w;
    s32 h;
    s32 scale;
    s32 shrink;
    s32 shrinkH;
    s32 pieceHeight;
    s32 portraitX;
    s32 portraitY;
    s32 portraitWidth;
    s32 portraitHeight;
    s32 colOffset;
    s32 rowOffset;
    RECT rect;
    int i;

    if (g_FieldTextBoxes[index].visibility != 0) {
        return;
    }

    x = g_FieldTextBoxes[index].window.rect.x;
    y = g_FieldTextBoxes[index].window.rect.y;
    w = g_FieldTextBoxes[index].window.rect.w;
    h = g_FieldTextBoxes[index].window.rect.h;

    // While the window opens it grows out of the middle of its rect and the two
    // position offsets slide it the rest of the way.
    if (g_FieldTextBoxes[index].windowOpenTimer != 0) {
        scale = g_FieldTextScaleDivisor;
        shrink = (((s16)w << 16) / (scale * 2)) * (scale - g_FieldTextBoxes[index].windowOpenTimer);
        shrinkH = (((s16)h << 16) / (scale * 2)) * (scale - g_FieldTextBoxes[index].windowOpenTimer);
        x = x + w / 2 - (shrink >> 16);
        y = y + h / 2 - (shrinkH >> 16);
        w = (shrink * 2) >> 16;
        h = (shrinkH * 2) >> 16;
        if (w < 16) {
            x -= (16 - w) / 2;
            w = 16;
        }
        if (h < 16) {
            y -= (16 - h) / 2;
            h = 16;
        }
        g_FieldTextBoxes[index].positionOffsetX += g_FieldTextBoxes[index].positionOffsetDeltaX;
        g_FieldTextBoxes[index].positionOffsetY += g_FieldTextBoxes[index].positionOffsetDeltaY;
        x += g_FieldTextBoxes[index].positionOffsetX >> 16;
        y += g_FieldTextBoxes[index].positionOffsetY >> 16;
    }

    // The continue arrow is drawn only in a fully open top window that is not
    // waiting on the cursor; the timer is the frame delay before it appears.
    if (g_FieldTextBoxes[index].continueArrow.visibility == 0 &&
        g_FieldTextBoxes[index].order == 0 &&
        g_FieldTextBoxes[index].windowOpenTimer == 0 &&
        !(g_FieldTextBoxes[index].flags & 0x40) &&
        g_FieldTextBoxes[index].cursor.visibility != 0) {
        if (g_FieldTextBoxes[index].continueArrowTimer == 0) {
            colOffset = SystemStringGetColumnOffset(&g_FieldTextBoxes[index].string);
            rowOffset = SystemStringGetRowOffset(&g_FieldTextBoxes[index].string);
            rect.x = g_FieldTextBoxFrameRects[(TEXT_BOX_ARROW_RECT + g_FieldTextBoxFrameIndex) * 4];
            rect.y = g_FieldTextBoxFrameRects[(TEXT_BOX_ARROW_RECT + g_FieldTextBoxFrameIndex) * 4 + 1];
            rect.w = g_FieldTextBoxFrameRects[(TEXT_BOX_ARROW_RECT + g_FieldTextBoxFrameIndex) * 4 + 2];
            rect.h = g_FieldTextBoxFrameRects[(TEXT_BOX_ARROW_RECT + g_FieldTextBoxFrameIndex) * 4 + 3];
            SetDrawMode(&g_FieldTextBoxes[index].continueArrow.drawModes[ctx], NULL, 0,
                        GetTPage(0, 0, 0x298, 0x1C0), &rect);
            g_FieldTextBoxes[index].continueArrow.sprites[ctx].x0 = colOffset;
            g_FieldTextBoxes[index].continueArrow.sprites[ctx].y0 = rowOffset + 4;
            addPrim(pOt, (u_long*)&g_FieldTextBoxes[index].continueArrow.sprites[ctx]);
            addPrim(pOt, (u_long*)&g_FieldTextBoxes[index].continueArrow.drawModes[ctx]);
        } else {
            g_FieldTextBoxes[index].continueArrowTimer--;
        }
    } else {
        g_FieldTextBoxes[index].continueArrowTimer = 2;
    }

    // The window frame is eight sprites: four corners and the four edges
    // stretched between them.
    pieceHeight = h - 0x12;

    g_FieldTextBoxes[index].window.borders[ctx][0].x0 = x - 8;
    g_FieldTextBoxes[index].window.borders[ctx][0].y0 = y - 7;
    g_FieldTextBoxes[index].window.borders[ctx][2].x0 = x + w - 8;
    g_FieldTextBoxes[index].window.borders[ctx][2].y0 = y - 7;
    g_FieldTextBoxes[index].window.borders[ctx][4].x0 = x - 8;
    g_FieldTextBoxes[index].window.borders[ctx][4].y0 = y + h - 9;
    g_FieldTextBoxes[index].window.borders[ctx][6].x0 = x + w - 8;
    g_FieldTextBoxes[index].window.borders[ctx][6].y0 = y + h - 9;
    g_FieldTextBoxes[index].window.borders[ctx][3].x0 = x - 8;
    g_FieldTextBoxes[index].window.borders[ctx][3].y0 = y + 9;
    g_FieldTextBoxes[index].window.borders[ctx][1].x0 = x + w - 8;
    g_FieldTextBoxes[index].window.borders[ctx][1].y0 = y + 9;
    if (pieceHeight < 0) {
        pieceHeight = 0;
    }
    g_FieldTextBoxes[index].window.borders[ctx][3].h = pieceHeight;
    g_FieldTextBoxes[index].window.borders[ctx][1].h = pieceHeight;
    g_FieldTextBoxes[index].window.borders[ctx][5].x0 = x + 8;
    g_FieldTextBoxes[index].window.borders[ctx][5].y0 = y - 7;
    g_FieldTextBoxes[index].window.borders[ctx][5].w = w - 0x10;
    g_FieldTextBoxes[index].window.borders[ctx][7].x0 = x + 8;
    g_FieldTextBoxes[index].window.borders[ctx][7].y0 = y + h - 9;
    g_FieldTextBoxes[index].window.borders[ctx][7].w = w - 0x10;
    if (!(g_FieldTextBoxes[index].flags & 0x40)) {
        for (i = 0; i < 8; i++) {
            addPrim(pOt, (u_long*)&g_FieldTextBoxes[index].window.borders[ctx][i]);
            addPrim(pOt, (u_long*)&g_FieldTextBoxes[index].window.borderDrawModes[ctx][i]);
        }
    }

    portraitWidth = 0x40;
    if (w - 4 < 0x40) {
        portraitWidth = w - 8;
    }
    portraitHeight = 0x40;
    if (h - 4 < 0x40) {
        portraitHeight = h - 8;
    }
    portraitX = x + 4;
    portraitY = y + 4;
    if (g_FieldTextBoxes[index].flags & 0x20) {
        portraitX = x + w - portraitWidth - 4;
    }
    FieldTextBoxSetPortraitQuad(&g_FieldTextBoxes[index].portraitPolys[ctx], portraitX, portraitY,
                               portraitWidth, portraitHeight,
                               g_FieldTextBoxes[index].flags & 0x20);
    if (g_FieldTextBoxes[index].shouldRenderPortrait == 1) {
        addPrim(pOt, (u_long*)&g_FieldTextBoxes[index].portraitPolys[ctx]);
        addPrim(pOt, (u_long*)&g_FieldTextBoxes[index].portraitDrawModes[ctx]);
    }

    // The cursor sits inset from the window's left edge, or further in when a
    // portrait takes that side, and follows the current line down the box.
    if (g_FieldTextBoxes[index].cursor.visibility == 0 &&
        g_FieldTextBoxes[index].order == 0 &&
        g_FieldTextBoxes[index].windowOpenTimer == 0) {
        if (g_FieldTextBoxes[index].shouldRenderPortrait == 1 &&
            !(g_FieldTextBoxes[index].flags & 0x20)) {
            g_FieldTextBoxes[index].cursor.sprites[ctx].x0 = x + 0x5A;
        } else {
            g_FieldTextBoxes[index].cursor.sprites[ctx].x0 = x + 0x16;
        }
        g_FieldTextBoxes[index].cursor.sprites[ctx].y0 =
            (g_FieldTextBoxes[index].cursor.curPosition +
             g_FieldTextBoxes[index].cursor.startPosition) * 14 + y + 8;
        rect.x = g_FieldTextBoxFrameRects[(TEXT_BOX_CURSOR_RECT + g_FieldTextBoxFrameIndex) * 4];
        rect.y = g_FieldTextBoxFrameRects[(TEXT_BOX_CURSOR_RECT + g_FieldTextBoxFrameIndex) * 4 + 1];
        rect.w = g_FieldTextBoxFrameRects[(TEXT_BOX_CURSOR_RECT + g_FieldTextBoxFrameIndex) * 4 + 2];
        rect.h = g_FieldTextBoxFrameRects[(TEXT_BOX_CURSOR_RECT + g_FieldTextBoxFrameIndex) * 4 + 3];
        SetDrawMode(&g_FieldTextBoxes[index].cursor.drawModes[ctx], NULL, 0,
                    GetTPage(0, 0, 0x288, 0x1C0), &rect);
        addPrim(pOt, (u_long*)&g_FieldTextBoxes[index].cursor.sprites[ctx]);
        addPrim(pOt, (u_long*)&g_FieldTextBoxes[index].cursor.drawModes[ctx]);
    }

    g_FieldTextBoxes[index].window.tiles[ctx].x0 = x;
    g_FieldTextBoxes[index].window.tiles[ctx].y0 = y + 1;
    g_FieldTextBoxes[index].window.tiles[ctx].w = w;
    g_FieldTextBoxes[index].window.tiles[ctx].h = h - 2;
    if (!(g_FieldTextBoxes[index].flags & 0x40)) {
        addPrim(pOt, (u_long*)&g_FieldTextBoxes[index].window.tiles[ctx]);
        addPrim(pOt, (u_long*)&g_FieldTextBoxes[index].window.drawModes[ctx]);
    }
}

extern u8 g_SystemBackdropColor;
extern u8 D_800594D5;
extern u8 D_800594D6;
void FieldTextBoxInitializePrimitives(int index) {
    RECT rect;
    int i;

    // Background
    SetDrawMode(&g_FieldTextBoxes[index].window.drawModes[0], NULL, 0, GetTPage(0, 2, 0x280, 0x1F0), NULL);
    SetDrawMode(&g_FieldTextBoxes[index].window.drawModes[1], NULL, 0, GetTPage(0, 2, 0x280, 0x1F0), NULL);
    SetTile(&g_FieldTextBoxes[index].window.tiles[0]);
    setRGB0(&g_FieldTextBoxes[index].window.tiles[0], g_SystemBackdropColor, D_800594D5, D_800594D6);
    SetSemiTrans(&g_FieldTextBoxes[index].window.tiles[0], 1);
    g_FieldTextBoxes[index].window.tiles[1] = g_FieldTextBoxes[index].window.tiles[0];

    // Continue arrow
    rect.x = g_FieldTextBoxFrameRects[TEXT_BOX_ARROW_RECT * 4];
    rect.y = g_FieldTextBoxFrameRects[TEXT_BOX_ARROW_RECT * 4 + 1];
    rect.w = g_FieldTextBoxFrameRects[TEXT_BOX_ARROW_RECT * 4 + 2];
    rect.h = g_FieldTextBoxFrameRects[TEXT_BOX_ARROW_RECT * 4 + 3];
    SetDrawMode(&g_FieldTextBoxes[index].continueArrow.drawModes[0], NULL, 0, GetTPage(0, 0, 0x298, 0x1C0), &rect);
    SetDrawMode(&g_FieldTextBoxes[index].continueArrow.drawModes[1], NULL, 0, GetTPage(0, 0, 0x298, 0x1C0), &rect);
    SetSprt(&g_FieldTextBoxes[index].continueArrow.sprites[0]);
    setRGB0(&g_FieldTextBoxes[index].continueArrow.sprites[0], 0x80, 0x80, 0x80);
    g_FieldTextBoxes[index].continueArrow.sprites[0].clut = GetClut(0x100, 0xF6);
    g_FieldTextBoxes[index].continueArrow.sprites[0].u0 = 0x80;
    g_FieldTextBoxes[index].continueArrow.sprites[0].v0 = 0xC0;
    g_FieldTextBoxes[index].continueArrow.sprites[0].w = 0xC;
    g_FieldTextBoxes[index].continueArrow.sprites[0].h = 0x8;
    g_FieldTextBoxes[index].continueArrow.sprites[0].x0 = 0;
    g_FieldTextBoxes[index].continueArrow.sprites[0].y0 = 0;
    g_FieldTextBoxes[index].continueArrow.sprites[1] = g_FieldTextBoxes[index].continueArrow.sprites[0];

    // Cursor
    rect.x = g_FieldTextBoxFrameRects[TEXT_BOX_CURSOR_RECT * 4];
    rect.y = g_FieldTextBoxFrameRects[TEXT_BOX_CURSOR_RECT * 4 + 1];
    rect.w = g_FieldTextBoxFrameRects[TEXT_BOX_CURSOR_RECT * 4 + 2];
    rect.h = g_FieldTextBoxFrameRects[TEXT_BOX_CURSOR_RECT * 4 + 3];
    SetDrawMode(&g_FieldTextBoxes[index].cursor.drawModes[0], NULL, 0, GetTPage(0, 0, 0x288, 0x1C0), &rect);
    SetDrawMode(&g_FieldTextBoxes[index].cursor.drawModes[1], NULL, 0, GetTPage(0, 0, 0x288, 0x1C0), &rect);
    SetSprt(&g_FieldTextBoxes[index].cursor.sprites[0]);
    setRGB0(&g_FieldTextBoxes[index].cursor.sprites[0], 0x80, 0x80, 0x80);
    g_FieldTextBoxes[index].cursor.sprites[0].clut = GetClut(0x100, 0xF6);
    g_FieldTextBoxes[index].cursor.sprites[0].u0 = 0x80;
    g_FieldTextBoxes[index].cursor.sprites[0].v0 = 0xC0;
    g_FieldTextBoxes[index].cursor.sprites[0].w = 0x8;
    g_FieldTextBoxes[index].cursor.sprites[0].h = 0xC;
    g_FieldTextBoxes[index].cursor.sprites[0].x0 = 0;
    g_FieldTextBoxes[index].cursor.sprites[0].y0 = 0;
    g_FieldTextBoxes[index].cursor.sprites[1] = g_FieldTextBoxes[index].cursor.sprites[0];
    g_FieldTextBoxes[index].continueArrowTimer = 2;

    // Borders
    for (i = 0; i < 8; i++) {
        rect.x = g_FieldTextBoxFrameRects[i * 4];
        rect.y = g_FieldTextBoxFrameRects[i * 4 + 1];
        rect.w = g_FieldTextBoxFrameRects[i * 4 + 2];
        rect.h = g_FieldTextBoxFrameRects[i * 4 + 3];
        SetDrawMode(&g_FieldTextBoxes[index].window.borderDrawModes[0][i], NULL, 0, GetTPage(0, 2, 0x280, 0x1F0), &rect);
        SetDrawMode(&g_FieldTextBoxes[index].window.borderDrawModes[1][i], NULL, 0, GetTPage(0, 2, 0x280, 0x1F0), &rect);
        SetSprt(&g_FieldTextBoxes[index].window.borders[0][i]);
        setRGB0(&g_FieldTextBoxes[index].window.borders[0][i], 0x80, 0x80, 0x80);
        g_FieldTextBoxes[index].window.borders[0][i].clut = GetClut(0x100, 0xF4);
        SetSemiTrans(&g_FieldTextBoxes[index].window.borders[0][i], 1);
        g_FieldTextBoxes[index].window.borders[0][i].u0 = 0x80;
        g_FieldTextBoxes[index].window.borders[0][i].v0 = 0xC0;
        g_FieldTextBoxes[index].window.borders[0][i].w = g_FieldTextBoxFrameRects[i * 4 + 2];
        g_FieldTextBoxes[index].window.borders[0][i].h = g_FieldTextBoxFrameRects[i * 4 + 3];
        g_FieldTextBoxes[index].window.borders[0][i].x0 = 0;
        g_FieldTextBoxes[index].window.borders[0][i].y0 = 0;
        *(g_FieldTextBoxes[index].window.borders[1] + i) = *(g_FieldTextBoxes[index].window.borders[0] + i);
    }

    // Portrait
    rect.y = 0;
    rect.x = 0;
    rect.h = 0xFF;
    rect.w = 0xFF;
    SetDrawMode(&g_FieldTextBoxes[index].portraitDrawModes[0], NULL, 0, GetTPage(1, 0, 0x2C0, 0x100), &rect);
    SetDrawMode(&g_FieldTextBoxes[index].portraitDrawModes[1], NULL, 0, GetTPage(1, 0, 0x2C0, 0x100), &rect);
    SetPolyFT4(&g_FieldTextBoxes[index].portraitPolys[0]);
    setRGB0(&g_FieldTextBoxes[index].portraitPolys[0], 0x80, 0x80, 0x80);
    g_FieldTextBoxes[index].portraitPolys[0].clut = GetClut(0, 0xE0);
    g_FieldTextBoxes[index].portraitPolys[0].tpage = GetTPage(1, 0, 0x2C0, 0x100);
    g_FieldTextBoxes[index].portraitPolys[1] = g_FieldTextBoxes[index].portraitPolys[0];
}

// Each portrait is a 0x40 x 0x40 tile of the portrait texture; g_FieldTextBoxPortraitUVs holds
// the top left U and V of each of the four portraits.
extern u_char g_FieldTextBoxPortraitUVs[];

// The V half of the table needs its own base local: with a single base gcc
// attaches the +2 to the scaled index instead of the base and the addiu lands on
// the wrong register.
void FieldTextBoxSetPortraitUV(int index, int portraitID) {
    FieldTextBox* pBox = &g_FieldTextBoxes[index];
    u_char* pUVTable = g_FieldTextBoxPortraitUVs;
    u_char* pU = &pUVTable[portraitID * 4];
    u_char* pVTable = pUVTable + 2;
    u_char* pV = &pVTable[portraitID * 4];
    u_short clut;

    g_FieldTextBoxes[index].portraitPolys[1].u0 = pBox->portraitPolys[0].u0 = *pU;
    g_FieldTextBoxes[index].portraitPolys[1].v0 = pBox->portraitPolys[0].v0 = *pV;
    g_FieldTextBoxes[index].portraitPolys[1].u1 = pBox->portraitPolys[0].u1 = *pU + 0x40;
    g_FieldTextBoxes[index].portraitPolys[1].v1 = pBox->portraitPolys[0].v1 = *pV;
    g_FieldTextBoxes[index].portraitPolys[1].u2 = pBox->portraitPolys[0].u2 = *pU;
    g_FieldTextBoxes[index].portraitPolys[1].v2 = pBox->portraitPolys[0].v2 = *pV + 0x40;
    g_FieldTextBoxes[index].portraitPolys[1].u3 = pBox->portraitPolys[0].u3 = *pU + 0x40;
    g_FieldTextBoxes[index].portraitPolys[1].v3 = pBox->portraitPolys[0].v3 = *pV + 0x40;

    clut = GetClut(0, portraitID + 0xE0);
    pBox->portraitPolys[0].clut = clut;
    g_FieldTextBoxes[index].portraitPolys[1].clut = clut;
}


// The string state helpers take a SystemString, which only system.c names.
extern void SystemStringClearStateFlags(void* pString);
extern void SystemStringResetIfIdle(void* pString);
extern void SystemStringFree(void* pString);

// Bit per text box index, set while the box is in use.
int FieldTextBoxFree(short index) {
    if (g_FieldTextBoxes[index].visibility == 0) {
        SystemStringResetIfIdle(&g_FieldTextBoxes[index].string);
        SystemStringClearStateFlags(&g_FieldTextBoxes[index].string);
        SystemStringFree(&g_FieldTextBoxes[index].string);

        g_FieldTextBoxes[index].cursor.visibility = -1;
        g_FieldTextBoxes[index].visibility = -1;
        g_FieldTextBoxes[index].status = -1;
        g_FieldTextBoxes[index].order = TEXT_BOX_UNINITIALIZED;
        g_FieldTextBoxAllocationStates[index] = -1;
        g_FieldTextBoxInUseMask &= (1 << index) ^ 0xFF;
        g_FieldTextBoxes[index].ownerActorID = 0xFF;
        g_FieldTextBoxes[index].drawOnTop = 0;

        return 0;
    }

    return -1;
}

// Project (0, Y, 0) from actor's model/local space to screen
void FieldProjectActorPointToScreen(int actorIndex, int* pScreenX, int* pScreenY, int height) {
    SVECTOR vertex;
    MATRIX transformMatrix;
    long sxy;
    long p;
    long flag;

    CompMatrix(&g_Scene.worldToScreenMatrix, &g_FieldActors[actorIndex].transformMatrix, &transformMatrix);
    SetRotMatrix(&transformMatrix);
    SetTransMatrix(&transformMatrix);
    vertex.vx = 0;
    vertex.vy = height;
    vertex.vz = 0;
    RotTransPers(&vertex, &sxy, &p, &flag);
    *pScreenY = ((short*) &sxy)[1];
    *pScreenX = ((short*) &sxy)[0];
}

#define TEXT_BOX_STRING(index) (&g_FieldTextBoxes[index].string)


// The portrait index sits in bits 1-3 of ActorData's script flag word at 0x12C,
// which the header declares only as bitfields (a bitfield read narrows the load).
typedef struct {
    /* 0x000 */ undefined8 unk0[0x12C];
    /* 0x12C */ u_int scriptFlags;
} ActorScriptFlagWord;

// The VRAM strip each text box uploads its glyph row to: x, y per box
extern u_short g_FieldTextBoxStringVramPositions[];
extern s32 g_FieldTextBoxAllocationCursor;
// FieldDialogs is only ever handed straight back to GetStringEntry here.
extern void* g_FieldDialogs;
extern u_char* GetStringEntry(void* pDialogs, s32 dialogIndex);
// The string init takes the values unsigned: the VRAM strip and the two extents
// are passed without a sign extension.
extern void SystemStringInit(void* pString, s32 vramX, s32 vramY, s32 x, s32 y, s32 maxWidth,
                             s32 maxChars);

// A character cell is 4 x 14 pixels and the window keeps an 8 pixel border on
// every side, so the offsets to its centre are 2 * width + 8 and 7 * height + 8.
#define FIELD_TEXT_BOX_CHAR_WIDTH 4
#define FIELD_TEXT_BOX_LINE_HEIGHT 14
#define FIELD_TEXT_BOX_BORDER_WIDTH 8
// A mode 2 window is centred on the screen.
#define FIELD_TEXT_BOX_CENTER_X 0xA0
// Extra left inset the text takes when a portrait is drawn beside it.
#define FIELD_TEXT_BOX_PORTRAIT_INDENT 0x44

s32 FieldTextBoxSetUp(s16 x, s16 y, s32 dialogIndex, s32 textBoxIndex, s32 width, s32 height,
                  s32 curActorIndex, s32 actorIndex, s32 mode, u32 flags, u32 faceFlags) {
    s32 anchorX;
    s32 anchorY;
    u32 dialogFlags;
    u32 upperFlags;
    u32 boxFlags;
    s32 inset;
    s32 value;
    s32 i;
    s32 slot;
    ActorData* pActorData;

    y -= FIELD_TEXT_BOX_BORDER_WIDTH;

    dialogFlags = g_FieldActors[curActorIndex].pActorData->dialogFlags;
    upperFlags = dialogFlags >> 0x10;
    if (upperFlags == 0) {
        boxFlags = dialogFlags & 0xFFFF;
    } else {
        boxFlags = upperFlags & 0xFFFF;
    }
    boxFlags |= flags;

    for (i = 0; i < 4; i++) {
        slot = g_FieldTextBoxAllocationCursor & 3;
        g_FieldTextBoxAllocationCursor++;
        if (g_FieldTextBoxAllocationStates[slot] == -1) {
            g_FieldTextBoxAllocationStates[slot] = 0;
            break;
        }
    }
    slot = textBoxIndex;

    g_FieldTextBoxes[textBoxIndex].string.args[0] = FieldScriptVMGetVariableValue(0x16);
    g_FieldTextBoxes[textBoxIndex].string.args[1] = FieldScriptVMGetVariableValue(0x18);
    g_FieldTextBoxes[textBoxIndex].string.args[2] = FieldScriptVMGetVariableValue(0x1A);
    value = FieldScriptVMGetVariableValue(0x1C);
    g_FieldTextBoxes[textBoxIndex].string.args[3] = value;
    g_FieldTextBoxes[textBoxIndex].string.stringRef = value;

    switch (mode) {
    case 2:
        anchorX = FIELD_TEXT_BOX_CENTER_X;
        anchorY = y + 0x20;
        break;
    case 3:
        anchorX = x + FIELD_TEXT_BOX_BORDER_WIDTH;
        anchorX += width * 2;
        anchorY = y + FIELD_TEXT_BOX_BORDER_WIDTH;
        anchorY += height * 7;
        break;
    default:
        FieldProjectActorPointToScreen(actorIndex, &anchorX, &anchorY, -0x40);
        break;
    }

    pActorData = g_FieldActors[curActorIndex].pActorData;
    if (pActorData->faceId != 0xFF && !(boxFlags & 0x2)) {
        if (!(boxFlags & 0x402)) {
            FieldTextBoxSetPortraitUV(textBoxIndex,
                ((((ActorScriptFlagWord*)pActorData)->scriptFlags >> 1) & 0xE) | 1);
        } else {
            FieldTextBoxSetPortraitUV(textBoxIndex,
                (((ActorScriptFlagWord*)pActorData)->scriptFlags >> 1) & 0xE);
        }
        g_FieldTextBoxes[textBoxIndex].portraitID =
            g_FieldActors[curActorIndex].pActorData->faceId;
        g_FieldTextBoxes[textBoxIndex].shouldRenderPortrait = 1;
    } else {
        g_FieldTextBoxes[textBoxIndex].portraitID = 0x80;
        g_FieldTextBoxes[textBoxIndex].shouldRenderPortrait = 0;
    }

    g_FieldTextBoxes[textBoxIndex].cursor.visibility = -1;
    FieldTextBoxSetRect(textBoxIndex, x, y, width * FIELD_TEXT_BOX_CHAR_WIDTH + FIELD_TEXT_BOX_BORDER_WIDTH * 2,
                        height * FIELD_TEXT_BOX_LINE_HEIGHT + FIELD_TEXT_BOX_BORDER_WIDTH * 2);

    inset = 0;
    if (g_FieldActors[curActorIndex].pActorData->faceId != 0xFF) {
        inset = (boxFlags & 0x402) == 0 ? FIELD_TEXT_BOX_PORTRAIT_INDENT : 0;
    }
    SystemStringInit(TEXT_BOX_STRING(textBoxIndex), g_FieldTextBoxStringVramPositions[slot * 2],
                     g_FieldTextBoxStringVramPositions[slot * 2 + 1], x + FIELD_TEXT_BOX_BORDER_WIDTH + inset,
                     y + FIELD_TEXT_BOX_BORDER_WIDTH, width, height);

    if (boxFlags & 0x400) {
        g_FieldTextBoxes[textBoxIndex].flags |= 0x20;
    }
    if (g_FieldTextScaleDivisor == 8) {
        g_FieldTextBoxes[textBoxIndex].string.unk68 = 1;
    } else {
        g_FieldTextBoxes[textBoxIndex].string.unk68 = 2;
    }
    g_FieldTextBoxes[textBoxIndex].string.pBuffer = GetStringEntry(g_FieldDialogs, dialogIndex);
    g_FieldTextBoxes[textBoxIndex].visibility = 0;
    g_FieldTextBoxes[textBoxIndex].string.flags |= 0x2;
    g_FieldTextBoxes[textBoxIndex].windowOpenTimer = g_FieldTextScaleDivisor;
    g_FieldTextBoxes[textBoxIndex].ownerActorID = curActorIndex;
    g_FieldTextBoxes[textBoxIndex].talkingActorID = actorIndex;
    if (!(faceFlags & 0x800)) {
        g_FieldTextBoxes[textBoxIndex].drawOnTop = 0;
    } else {
        g_FieldTextBoxes[textBoxIndex].drawOnTop = 1;
    }

    width = width * 2 + FIELD_TEXT_BOX_BORDER_WIDTH;
    height = height * 7 + FIELD_TEXT_BOX_BORDER_WIDTH;
    g_FieldTextBoxes[textBoxIndex].positionOffsetX = (anchorX - width - x) << 16;
    g_FieldTextBoxes[textBoxIndex].positionOffsetY = (anchorY - height - y) << 16;

    if (!(boxFlags & 0x100)) {
        g_FieldTextBoxes[textBoxIndex].positionOffsetDeltaX =
            -(g_FieldTextBoxes[textBoxIndex].positionOffsetX / g_FieldTextScaleDivisor);
        g_FieldTextBoxes[textBoxIndex].positionOffsetDeltaY =
            -(g_FieldTextBoxes[textBoxIndex].positionOffsetY / g_FieldTextScaleDivisor);
    } else {
        g_FieldTextBoxes[textBoxIndex].windowOpenTimer = 1;
        g_FieldTextBoxes[textBoxIndex].positionOffsetDeltaX =
            -g_FieldTextBoxes[textBoxIndex].positionOffsetX;
        g_FieldTextBoxes[textBoxIndex].positionOffsetDeltaY =
            -g_FieldTextBoxes[textBoxIndex].positionOffsetY;
    }

    if ((g_FieldActors[actorIndex].pActorData->flags & 0x200) && !(boxFlags & 0x1)) {
        g_FieldTextBoxes[textBoxIndex].status = 0;
        return -1;
    }
    return 0;
}

void FieldTextBoxFreeAll(void) {
    int i;

    for (i = 0; i < 4; i++) {
        if (!g_FieldTextBoxes[i].visibility) {
            FieldTextBoxFree((s16) i); // TODO: Clean up cast w/ function sig
        }
    }
}

extern int SystemStringGetUnk6B(FieldTextBoxString* pString);
extern void SystemStringPushBuffer(FieldTextBoxString* pString, void* pBuffer);
extern void func_80034888(FieldTextBoxString* pString, u_long* pOt, int ctx);
extern void FieldTextBoxDrawWindow(u_long* pOt, int ctx, int index);

// Text animation frame, advanced every fourth frame and wraps after five.
extern s32 g_FieldTextBoxFrameIndex;
// Frames counted by this function; the low two bits clock g_FieldTextBoxFrameIndex.
extern s32 g_FieldTextBoxAnimationTicks;
// Field's own pad button state, filled by FieldPollControllers.
extern u_short g_FieldP1ButtonsReleased;

void FieldTextBoxRender(u_long* pOt, int ctx) {
    s32 order[4];
    s32 count;
    s32 activeIndex;
    int i;
    int n;
    FieldTextBoxString* pString;

    g_FieldTextBoxAnimationTicks++;
    if ((g_FieldTextBoxAnimationTicks & 3) == 0) {
        g_FieldTextBoxFrameIndex++;
    }
    if (g_FieldTextBoxFrameIndex >= 5) {
        g_FieldTextBoxFrameIndex = 0;
    }

    activeIndex = 0xFF;
    for (i = 0; i < 4; i++) {
        if (g_FieldTextBoxes[i].drawOnTop != 0) {
            activeIndex = i;
        }
    }

    count = 0;
    for (i = 0; i < 4; i++) {
        order[i] = TEXT_BOX_UNINITIALIZED;
    }

    for (i = 0; i < 4; i++) {
        if (g_FieldTextBoxes[i].visibility == 0 && g_FieldTextBoxes[i].drawOnTop != 0) {
            pString = &g_FieldTextBoxes[i].string;
            g_FieldTextBoxes[i].continueArrow.visibility = -1;
            if (g_FieldTextBoxes[i].windowOpenTimer == 0) {
                if (SystemStringGetUnk6B(pString) != 0) {
                    if (g_FieldTextBoxes[i].cursor.visibility != 0) {
                        g_FieldTextBoxes[i].continueArrow.visibility = 0;
                    }
                }
                if (g_FieldP1ButtonsReleased & CTRL_BTN_CIRCLE) {
                    g_FieldTextBoxes[i].cursor.visibility = -1;
                    g_FieldActors[g_FieldTextBoxes[i].ownerActorID].pActorData->dialogCursorPosition =
                        (u_char)g_FieldTextBoxes[i].cursor.curPosition +
                        (u_char)g_FieldTextBoxes[i].cursor.startPosition;
                    SystemStringClearStateFlags(pString);
                }
                if (pString->unk82 == 0) {
                    SystemStringPushBuffer(pString, g_FieldTextBoxes[i].string.pBuffer);
                }
                func_80034888(pString, pOt, ctx);
            }
            addPrim(pOt, (u_long*)&g_FieldTextBoxes[i].drawModes[ctx]);
            FieldTextBoxDrawWindow(pOt, ctx, i);
            FieldTextBoxUpdateCursorInput(i, pOt, ctx);
        }
    }

    for (n = 0; n < 4; n++) {
        for (i = 0; i < 4; i++) {
            if (g_FieldTextBoxes[i].order == n) {
                order[i] = count++;
                if (g_FieldTextBoxes[i].visibility == 0 && i != activeIndex) {
                    pString = &g_FieldTextBoxes[i].string;
                    g_FieldTextBoxes[i].continueArrow.visibility = -1;
                    if (g_FieldTextBoxes[i].windowOpenTimer == 0) {
                        if ((g_FieldP1ButtonsReleased & CTRL_BTN_CIRCLE) && g_FieldTextBoxes[i].order == 0) {
                            g_FieldTextBoxes[i].cursor.visibility = -1;
                            g_FieldActors[g_FieldTextBoxes[i].ownerActorID].pActorData->dialogCursorPosition =
                                (u_char)g_FieldTextBoxes[i].cursor.curPosition +
                                (u_char)g_FieldTextBoxes[i].cursor.startPosition;
                            SystemStringClearStateFlags(pString);
                        }
                        if (pString->unk82 == 0) {
                            SystemStringPushBuffer(pString, g_FieldTextBoxes[i].string.pBuffer);
                        }
                        func_80034888(pString, pOt, ctx);
                        if (SystemStringGetUnk6B(pString) != 0) {
                            if (g_FieldTextBoxes[i].cursor.visibility != 0) {
                                g_FieldTextBoxes[i].continueArrow.visibility = 0;
                            }
                        }
                    }
                    addPrim(pOt, (u_long*)&g_FieldTextBoxes[i].drawModes[ctx]);
                    FieldTextBoxDrawWindow(pOt, ctx, i);
                    FieldTextBoxUpdateCursorInput(i, pOt, ctx);
                }
                if (g_FieldTextBoxes[i].order == TEXT_BOX_UNINITIALIZED) {
                    order[i] = TEXT_BOX_UNINITIALIZED;
                }
            }
        }
    }

    for (n = 0; n < 4; n++) {
        g_FieldTextBoxes[n].order = order[n];
    }

    addPrim(pOt, (u_long*)&g_FieldTextBoxDrawModes[g_FieldCurRenderContextIndex][0]);
}

void FieldTextBoxUpdate(void) {
    int i;

    for (i = 0; i < 4; i++) {
        if (!g_FieldTextBoxes[i].visibility) {
            if (g_FieldTextBoxes[i].windowOpenTimer == 0 && !(g_FieldTextBoxes[i].string.flags & 4)) {
                FieldTextBoxFree( (i*0x10000) >> 0x10);
            }
            if (g_FieldTextBoxes[i].status == 0) {
                FieldTextBoxFree( (i*0x10000) >> 0x10);
            }
            if (g_FieldTextBoxes[i].windowOpenTimer) {
                g_FieldTextBoxes[i].windowOpenTimer--;
            }
        }
    }
}

// Get index of textbox with order 0
int FieldTextBoxGetTopIndex(void) {
    int i;
    
    for (i = 0; i < 4; i++) {
        if (g_FieldTextBoxes[i].order == 0) {
            return i;
        }
    }
    return TEXT_BOX_UNINITIALIZED;
}


// Is textbox free to use?
int FieldTextBoxHasFreeSlot(void) {
    int i;

    for (i = 0; i < 4; i++) {
        if (g_FieldTextBoxes[i].order == TEXT_BOX_UNINITIALIZED) {
            return 0;
        }
    }
    return -1;
}

// Get index of textbox with lowest order
int FieldTextBoxGetBottomIndex(void) {
    int i;
    int nResult;
    int lowestOrder;
    
    lowestOrder = 0; // 0 = Top
    nResult = 0xFFFF;
    
    for (i = 0; i < 4; i++) {
        if (g_FieldTextBoxes[i].order != 0xFFFF && g_FieldTextBoxes[i].order >= lowestOrder) {
            lowestOrder = g_FieldTextBoxes[i].order;
            nResult = i;
        }
    }
    return nResult;
}

// Update textbox order
int FieldTextBoxAllocateTop(void) {
    int i;

    for (i = 0; i < 4; i++) {
        if (g_FieldTextBoxes[i].order != TEXT_BOX_UNINITIALIZED) {
            g_FieldTextBoxes[i].order++;
        }
    }

    for (i = 0; i < 4; i++) {
        if (g_FieldTextBoxes[i].order == TEXT_BOX_UNINITIALIZED) {
            g_FieldTextBoxes[i].order = 0;
            return i;
        }
    }

    return TEXT_BOX_UNINITIALIZED;
}