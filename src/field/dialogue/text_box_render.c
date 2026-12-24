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
#include "psyq/libgte.h"
#include "field/script_vm.h"
#include "system/graphics.h"

// Frame counter shared by every text box: it cycles 0..4 and picks the frame
// rect the cursor and the continue arrow are drawn with.
extern s32 g_FieldTextBoxFrameIndex;

// The frame rects of the text box, four shorts each: the eight border pieces, then the five
// cursor and the five continue arrow animation frames.
extern s16 g_FieldTextBoxFrameRects[];
#define TEXT_BOX_CURSOR_RECT 8
#define TEXT_BOX_ARROW_RECT 13
// Animation frames of the cursor and of the continue arrow
#define TEXT_BOX_ANIMATION_FRAMES 5
// No box is drawn on top
#define FIELD_TEXT_BOX_INDEX_NONE 0xFF

// g_FieldTextBoxAllocationStates of a slot
#define FIELD_TEXT_BOX_SLOT_FREE (-1)
#define FIELD_TEXT_BOX_SLOT_TAKEN 0
#define FIELD_DRAW_MODE_COUNT 16
// The window's border pieces, and the smallest a growing window is drawn
#define FIELD_TEXT_BOX_BORDER_PIECES 8
#define FIELD_TEXT_BOX_MIN_GROW_SIZE 16
// Frames a waiting window holds back its continue arrow
#define FIELD_TEXT_BOX_ARROW_DELAY 2
// How far inside the window the portrait sits, the cursor's inset from its left edge,
// and the extra left inset the text and cursor take when a portrait is on that side
#define FIELD_PORTRAIT_INSET 4
#define FIELD_TEXT_BOX_CURSOR_X 22
#define FIELD_TEXT_BOX_PORTRAIT_INDENT 0x44
// VRAM of the window, cursor, arrow and portrait textures, their CLUTs, and the
// texel the sprites start at
#define FIELD_TEXT_BOX_WINDOW_PAGE_X 0x280
#define FIELD_TEXT_BOX_WINDOW_PAGE_Y 0x1F0
#define FIELD_TEXT_BOX_CURSOR_PAGE_X 0x288
#define FIELD_TEXT_BOX_ARROW_PAGE_X 0x298
#define FIELD_TEXT_BOX_CURSOR_PAGE_Y 0x1C0
#define FIELD_TEXT_BOX_CLUT_X 0x100
#define FIELD_TEXT_BOX_BORDER_CLUT_Y 0xF4
#define FIELD_TEXT_BOX_CURSOR_CLUT_Y 0xF6
#define FIELD_TEXT_BOX_SPRITE_U 0x80
#define FIELD_TEXT_BOX_SPRITE_V 0xC0
#define FIELD_PORTRAIT_PAGE_X 0x2C0
#define FIELD_PORTRAIT_PAGE_Y 0x100
#define FIELD_PORTRAIT_CLUT_Y 0xE0
#define FIELD_TEXT_BOX_ARROW_WIDTH 12
#define FIELD_TEXT_BOX_ARROW_HEIGHT 8
#define FIELD_TEXT_BOX_CURSOR_WIDTH 8
#define FIELD_TEXT_BOX_CURSOR_HEIGHT 12
// FieldTextBox::portraitID of a box without a portrait
#define FIELD_PORTRAIT_ID_NONE 0x80

// The clip rects of the sixteen draw modes below.
extern RECT g_FieldDrawModeRects[];
extern int g_FieldTextBoxAllocationStates[FIELD_TEXTBOX_COUNT];

// Cursor up/down input for the text box holding the top message; moves the
// cursor within maxPosition and forwards the line offset to the string.
void FieldTextBoxUpdateCursorInput(int index, u_long* pOt, int ctx) {
    if (g_FieldTextBoxes[index].cursor.visibility == FIELD_TEXT_BOX_VISIBLE) {
        if (g_FieldTextBoxes[index].windowOpenTimer == 0) {
            if (g_FieldTextBoxes[index].order == FIELD_TEXT_BOX_ORDER_TOP) {
                if (g_FieldP1ButtonsPressRepeat & CTRL_BTN_DOWN) {
                    g_FieldTextBoxes[index].cursor.curPosition++;
                    if (g_FieldTextBoxes[index].cursor.curPosition > g_FieldTextBoxes[index].cursor.maxPosition - 1) {
                        g_FieldTextBoxes[index].cursor.curPosition = 0;
                    }
                }
                if (g_FieldP1ButtonsPressRepeat & CTRL_BTN_UP) {
                    g_FieldTextBoxes[index].cursor.curPosition--;
                    if (g_FieldTextBoxes[index].cursor.curPosition < 0) {
                        g_FieldTextBoxes[index].cursor.curPosition = g_FieldTextBoxes[index].cursor.maxPosition - 1;
                    }
                }
                SystemStringSetHighlightRow(&g_FieldTextBoxes[index].string,
                    g_FieldTextBoxes[index].cursor.curPosition + g_FieldTextBoxes[index].cursor.startPosition);
            } else {
                SystemStringClearHighlightRow(&g_FieldTextBoxes[index].string);
            }
        }
    }
}

void FieldTextBoxInitialize(void) {
    int i;
    RECT rect;

    rect.x = rect.y = 0;
    rect.w = rect.h = 0xFF;

    for (i = 0; i < FIELD_DRAW_MODE_COUNT; i++) {
        // The original sets each rect twice.
        g_FieldDrawModeRects[i].x = g_FieldDrawModeRects[i].y = 0;
        g_FieldDrawModeRects[i].w = g_FieldDrawModeRects[i].h = 0xFF;
        g_FieldDrawModeRects[i].x = g_FieldDrawModeRects[i].y = 0;
        g_FieldDrawModeRects[i].w = g_FieldDrawModeRects[i].h = 0xFF;
        SetDrawMode(&g_FieldDrawModes[0][i], NULL, 0, GetTPage(0, 0, 0x380, 0x100), &g_FieldDrawModeRects[i]);
        SetDrawMode(&g_FieldDrawModes[1][i], NULL, 0, GetTPage(0, 0, 0x380, 0x100), &g_FieldDrawModeRects[i]);
    }

    for (i = 0; i < FIELD_TEXTBOX_COUNT; i++) {
        g_FieldTextBoxes[i].ownerActorID = ACTOR_ID_INVALID;
        g_FieldTextBoxes[i].talkingActorID = ACTOR_ID_INVALID;
        g_FieldTextBoxes[i].cursor.visibility = FIELD_TEXT_BOX_HIDDEN;
        g_FieldTextBoxes[i].continueArrow.visibility = FIELD_TEXT_BOX_HIDDEN;
        g_FieldTextBoxes[i].visibility = FIELD_TEXT_BOX_HIDDEN;
        g_FieldTextBoxes[i].status = FIELD_TEXT_BOX_STATUS_OPEN;
        g_FieldTextBoxes[i].order = TEXT_BOX_UNINITIALIZED;
        g_FieldTextBoxes[i].ownerActorID = ACTOR_ID_INVALID;
        g_FieldTextBoxes[i].drawOnTop = FALSE;

        FieldTextBoxInitializePrimitives(i);
        g_FieldTextBoxAllocationStates[i] = FIELD_TEXT_BOX_SLOT_FREE;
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

    if (g_FieldTextBoxes[index].visibility != FIELD_TEXT_BOX_VISIBLE) {
        return;
    }

    x = g_FieldTextBoxes[index].window.rect.x;
    y = g_FieldTextBoxes[index].window.rect.y;
    w = g_FieldTextBoxes[index].window.rect.w;
    h = g_FieldTextBoxes[index].window.rect.h;

    // While the window opens it grows out of the middle of its rect and the two
    // position offsets slide it the rest of the way.
    if (g_FieldTextBoxes[index].windowOpenTimer != 0) {
        scale = g_FieldTextBoxOpenFrames;
        shrink = (((s16)w << 16) / (scale * 2)) * (scale - g_FieldTextBoxes[index].windowOpenTimer);
        shrinkH = (((s16)h << 16) / (scale * 2)) * (scale - g_FieldTextBoxes[index].windowOpenTimer);
        x = x + w / 2 - (shrink >> 16);
        y = y + h / 2 - (shrinkH >> 16);
        w = (shrink * 2) >> 16;
        h = (shrinkH * 2) >> 16;
        if (w < FIELD_TEXT_BOX_MIN_GROW_SIZE) {
            x -= (FIELD_TEXT_BOX_MIN_GROW_SIZE - w) / 2;
            w = FIELD_TEXT_BOX_MIN_GROW_SIZE;
        }
        if (h < FIELD_TEXT_BOX_MIN_GROW_SIZE) {
            y -= (FIELD_TEXT_BOX_MIN_GROW_SIZE - h) / 2;
            h = FIELD_TEXT_BOX_MIN_GROW_SIZE;
        }
        g_FieldTextBoxes[index].positionOffsetX += g_FieldTextBoxes[index].positionOffsetDeltaX;
        g_FieldTextBoxes[index].positionOffsetY += g_FieldTextBoxes[index].positionOffsetDeltaY;
        x += g_FieldTextBoxes[index].positionOffsetX >> 16;
        y += g_FieldTextBoxes[index].positionOffsetY >> 16;
    }

    // The continue arrow is drawn only in a fully open top window that is not
    // waiting on the cursor; the timer is the frame delay before it appears.
    if (g_FieldTextBoxes[index].continueArrow.visibility == FIELD_TEXT_BOX_VISIBLE &&
        g_FieldTextBoxes[index].order == FIELD_TEXT_BOX_ORDER_TOP &&
        g_FieldTextBoxes[index].windowOpenTimer == 0 &&
        !(g_FieldTextBoxes[index].flags & FIELD_TEXT_BOX_FLAG_NO_BORDER) &&
        g_FieldTextBoxes[index].cursor.visibility != FIELD_TEXT_BOX_VISIBLE) {
        if (g_FieldTextBoxes[index].continueArrowTimer == 0) {
            colOffset = SystemStringGetColumnOffset(&g_FieldTextBoxes[index].string);
            rowOffset = SystemStringGetRowOffset(&g_FieldTextBoxes[index].string);
            rect.x = g_FieldTextBoxFrameRects[(TEXT_BOX_ARROW_RECT + g_FieldTextBoxFrameIndex) * 4];
            rect.y = g_FieldTextBoxFrameRects[(TEXT_BOX_ARROW_RECT + g_FieldTextBoxFrameIndex) * 4 + 1];
            rect.w = g_FieldTextBoxFrameRects[(TEXT_BOX_ARROW_RECT + g_FieldTextBoxFrameIndex) * 4 + 2];
            rect.h = g_FieldTextBoxFrameRects[(TEXT_BOX_ARROW_RECT + g_FieldTextBoxFrameIndex) * 4 + 3];
            SetDrawMode(&g_FieldTextBoxes[index].continueArrow.drawModes[ctx], NULL, 0,
                        GetTPage(0, 0, FIELD_TEXT_BOX_ARROW_PAGE_X, FIELD_TEXT_BOX_CURSOR_PAGE_Y), &rect);
            g_FieldTextBoxes[index].continueArrow.sprites[ctx].x0 = colOffset;
            g_FieldTextBoxes[index].continueArrow.sprites[ctx].y0 = rowOffset + 4;
            addPrim(pOt, (u_long*)&g_FieldTextBoxes[index].continueArrow.sprites[ctx]);
            addPrim(pOt, (u_long*)&g_FieldTextBoxes[index].continueArrow.drawModes[ctx]);
        } else {
            g_FieldTextBoxes[index].continueArrowTimer--;
        }
    } else {
        g_FieldTextBoxes[index].continueArrowTimer = FIELD_TEXT_BOX_ARROW_DELAY;
    }

    // The window frame is eight sprites: four corners and the four edges
    // stretched between them.
    pieceHeight = h - 0x12;

    g_FieldTextBoxes[index].window.borders[ctx][0].x0 = x - FIELD_TEXT_BOX_BORDER_WIDTH;
    g_FieldTextBoxes[index].window.borders[ctx][0].y0 = y - 7;
    g_FieldTextBoxes[index].window.borders[ctx][2].x0 = x + w - FIELD_TEXT_BOX_BORDER_WIDTH;
    g_FieldTextBoxes[index].window.borders[ctx][2].y0 = y - 7;
    g_FieldTextBoxes[index].window.borders[ctx][4].x0 = x - FIELD_TEXT_BOX_BORDER_WIDTH;
    g_FieldTextBoxes[index].window.borders[ctx][4].y0 = y + h - 9;
    g_FieldTextBoxes[index].window.borders[ctx][6].x0 = x + w - FIELD_TEXT_BOX_BORDER_WIDTH;
    g_FieldTextBoxes[index].window.borders[ctx][6].y0 = y + h - 9;
    g_FieldTextBoxes[index].window.borders[ctx][3].x0 = x - FIELD_TEXT_BOX_BORDER_WIDTH;
    g_FieldTextBoxes[index].window.borders[ctx][3].y0 = y + 9;
    g_FieldTextBoxes[index].window.borders[ctx][1].x0 = x + w - FIELD_TEXT_BOX_BORDER_WIDTH;
    g_FieldTextBoxes[index].window.borders[ctx][1].y0 = y + 9;
    if (pieceHeight < 0) {
        pieceHeight = 0;
    }
    g_FieldTextBoxes[index].window.borders[ctx][3].h = pieceHeight;
    g_FieldTextBoxes[index].window.borders[ctx][1].h = pieceHeight;
    g_FieldTextBoxes[index].window.borders[ctx][5].x0 = x + FIELD_TEXT_BOX_BORDER_WIDTH;
    g_FieldTextBoxes[index].window.borders[ctx][5].y0 = y - 7;
    g_FieldTextBoxes[index].window.borders[ctx][5].w = w - FIELD_TEXT_BOX_BORDER_WIDTH * 2;
    g_FieldTextBoxes[index].window.borders[ctx][7].x0 = x + FIELD_TEXT_BOX_BORDER_WIDTH;
    g_FieldTextBoxes[index].window.borders[ctx][7].y0 = y + h - 9;
    g_FieldTextBoxes[index].window.borders[ctx][7].w = w - FIELD_TEXT_BOX_BORDER_WIDTH * 2;
    if (!(g_FieldTextBoxes[index].flags & FIELD_TEXT_BOX_FLAG_NO_BORDER)) {
        for (i = 0; i < FIELD_TEXT_BOX_BORDER_PIECES; i++) {
            addPrim(pOt, (u_long*)&g_FieldTextBoxes[index].window.borders[ctx][i]);
            addPrim(pOt, (u_long*)&g_FieldTextBoxes[index].window.borderDrawModes[ctx][i]);
        }
    }

    portraitWidth = FIELD_PORTRAIT_SIZE;
    if (w - FIELD_PORTRAIT_INSET < FIELD_PORTRAIT_SIZE) {
        portraitWidth = w - FIELD_PORTRAIT_INSET * 2;
    }
    portraitHeight = FIELD_PORTRAIT_SIZE;
    if (h - FIELD_PORTRAIT_INSET < FIELD_PORTRAIT_SIZE) {
        portraitHeight = h - FIELD_PORTRAIT_INSET * 2;
    }
    portraitX = x + FIELD_PORTRAIT_INSET;
    portraitY = y + FIELD_PORTRAIT_INSET;
    if (g_FieldTextBoxes[index].flags & FIELD_TEXT_BOX_FLAG_FLIP_FACE) {
        portraitX = x + w - portraitWidth - FIELD_PORTRAIT_INSET;
    }
    FieldTextBoxSetPortraitQuad(&g_FieldTextBoxes[index].portraitPolys[ctx], portraitX, portraitY,
                               portraitWidth, portraitHeight,
                               g_FieldTextBoxes[index].flags & FIELD_TEXT_BOX_FLAG_FLIP_FACE);
    if (g_FieldTextBoxes[index].shouldRenderPortrait == TRUE) {
        addPrim(pOt, (u_long*)&g_FieldTextBoxes[index].portraitPolys[ctx]);
        addPrim(pOt, (u_long*)&g_FieldTextBoxes[index].portraitDrawModes[ctx]);
    }

    // The cursor sits inset from the window's left edge, or further in when a
    // portrait takes that side, and follows the current line down the box.
    if (g_FieldTextBoxes[index].cursor.visibility == FIELD_TEXT_BOX_VISIBLE &&
        g_FieldTextBoxes[index].order == FIELD_TEXT_BOX_ORDER_TOP &&
        g_FieldTextBoxes[index].windowOpenTimer == 0) {
        if (g_FieldTextBoxes[index].shouldRenderPortrait == TRUE &&
            !(g_FieldTextBoxes[index].flags & FIELD_TEXT_BOX_FLAG_FLIP_FACE)) {
            g_FieldTextBoxes[index].cursor.sprites[ctx].x0 = x + (FIELD_TEXT_BOX_CURSOR_X + FIELD_TEXT_BOX_PORTRAIT_INDENT);
        } else {
            g_FieldTextBoxes[index].cursor.sprites[ctx].x0 = x + FIELD_TEXT_BOX_CURSOR_X;
        }
        g_FieldTextBoxes[index].cursor.sprites[ctx].y0 =
            (g_FieldTextBoxes[index].cursor.curPosition +
             g_FieldTextBoxes[index].cursor.startPosition) * FIELD_TEXT_BOX_LINE_HEIGHT + y + FIELD_TEXT_BOX_BORDER_WIDTH;
        rect.x = g_FieldTextBoxFrameRects[(TEXT_BOX_CURSOR_RECT + g_FieldTextBoxFrameIndex) * 4];
        rect.y = g_FieldTextBoxFrameRects[(TEXT_BOX_CURSOR_RECT + g_FieldTextBoxFrameIndex) * 4 + 1];
        rect.w = g_FieldTextBoxFrameRects[(TEXT_BOX_CURSOR_RECT + g_FieldTextBoxFrameIndex) * 4 + 2];
        rect.h = g_FieldTextBoxFrameRects[(TEXT_BOX_CURSOR_RECT + g_FieldTextBoxFrameIndex) * 4 + 3];
        SetDrawMode(&g_FieldTextBoxes[index].cursor.drawModes[ctx], NULL, 0,
                    GetTPage(0, 0, FIELD_TEXT_BOX_CURSOR_PAGE_X, FIELD_TEXT_BOX_CURSOR_PAGE_Y), &rect);
        addPrim(pOt, (u_long*)&g_FieldTextBoxes[index].cursor.sprites[ctx]);
        addPrim(pOt, (u_long*)&g_FieldTextBoxes[index].cursor.drawModes[ctx]);
    }

    g_FieldTextBoxes[index].window.tiles[ctx].x0 = x;
    g_FieldTextBoxes[index].window.tiles[ctx].y0 = y + 1;
    g_FieldTextBoxes[index].window.tiles[ctx].w = w;
    g_FieldTextBoxes[index].window.tiles[ctx].h = h - 2;
    if (!(g_FieldTextBoxes[index].flags & FIELD_TEXT_BOX_FLAG_NO_BORDER)) {
        addPrim(pOt, (u_long*)&g_FieldTextBoxes[index].window.tiles[ctx]);
        addPrim(pOt, (u_long*)&g_FieldTextBoxes[index].window.drawModes[ctx]);
    }
}

void FieldTextBoxInitializePrimitives(int index) {
    RECT rect;
    int i;

    // Background
    SetDrawMode(&g_FieldTextBoxes[index].window.drawModes[0], NULL, 0, GetTPage(0, 2, FIELD_TEXT_BOX_WINDOW_PAGE_X, FIELD_TEXT_BOX_WINDOW_PAGE_Y), NULL);
    SetDrawMode(&g_FieldTextBoxes[index].window.drawModes[1], NULL, 0, GetTPage(0, 2, FIELD_TEXT_BOX_WINDOW_PAGE_X, FIELD_TEXT_BOX_WINDOW_PAGE_Y), NULL);
    SetTile(&g_FieldTextBoxes[index].window.tiles[0]);
    setRGB0(&g_FieldTextBoxes[index].window.tiles[0], g_SystemBackdropColor[0], g_SystemBackdropColor[1], g_SystemBackdropColor[2]);
    SetSemiTrans(&g_FieldTextBoxes[index].window.tiles[0], 1);
    g_FieldTextBoxes[index].window.tiles[1] = g_FieldTextBoxes[index].window.tiles[0];

    // Continue arrow
    rect.x = g_FieldTextBoxFrameRects[TEXT_BOX_ARROW_RECT * 4];
    rect.y = g_FieldTextBoxFrameRects[TEXT_BOX_ARROW_RECT * 4 + 1];
    rect.w = g_FieldTextBoxFrameRects[TEXT_BOX_ARROW_RECT * 4 + 2];
    rect.h = g_FieldTextBoxFrameRects[TEXT_BOX_ARROW_RECT * 4 + 3];
    SetDrawMode(&g_FieldTextBoxes[index].continueArrow.drawModes[0], NULL, 0, GetTPage(0, 0, FIELD_TEXT_BOX_ARROW_PAGE_X, FIELD_TEXT_BOX_CURSOR_PAGE_Y), &rect);
    SetDrawMode(&g_FieldTextBoxes[index].continueArrow.drawModes[1], NULL, 0, GetTPage(0, 0, FIELD_TEXT_BOX_ARROW_PAGE_X, FIELD_TEXT_BOX_CURSOR_PAGE_Y), &rect);
    SetSprt(&g_FieldTextBoxes[index].continueArrow.sprites[0]);
    setRGB0(&g_FieldTextBoxes[index].continueArrow.sprites[0], FIELD_COLOR_NEUTRAL, FIELD_COLOR_NEUTRAL, FIELD_COLOR_NEUTRAL);
    g_FieldTextBoxes[index].continueArrow.sprites[0].clut = GetClut(FIELD_TEXT_BOX_CLUT_X, FIELD_TEXT_BOX_CURSOR_CLUT_Y);
    g_FieldTextBoxes[index].continueArrow.sprites[0].u0 = FIELD_TEXT_BOX_SPRITE_U;
    g_FieldTextBoxes[index].continueArrow.sprites[0].v0 = FIELD_TEXT_BOX_SPRITE_V;
    g_FieldTextBoxes[index].continueArrow.sprites[0].w = FIELD_TEXT_BOX_ARROW_WIDTH;
    g_FieldTextBoxes[index].continueArrow.sprites[0].h = FIELD_TEXT_BOX_ARROW_HEIGHT;
    g_FieldTextBoxes[index].continueArrow.sprites[0].x0 = 0;
    g_FieldTextBoxes[index].continueArrow.sprites[0].y0 = 0;
    g_FieldTextBoxes[index].continueArrow.sprites[1] = g_FieldTextBoxes[index].continueArrow.sprites[0];

    // Cursor
    rect.x = g_FieldTextBoxFrameRects[TEXT_BOX_CURSOR_RECT * 4];
    rect.y = g_FieldTextBoxFrameRects[TEXT_BOX_CURSOR_RECT * 4 + 1];
    rect.w = g_FieldTextBoxFrameRects[TEXT_BOX_CURSOR_RECT * 4 + 2];
    rect.h = g_FieldTextBoxFrameRects[TEXT_BOX_CURSOR_RECT * 4 + 3];
    SetDrawMode(&g_FieldTextBoxes[index].cursor.drawModes[0], NULL, 0, GetTPage(0, 0, FIELD_TEXT_BOX_CURSOR_PAGE_X, FIELD_TEXT_BOX_CURSOR_PAGE_Y), &rect);
    SetDrawMode(&g_FieldTextBoxes[index].cursor.drawModes[1], NULL, 0, GetTPage(0, 0, FIELD_TEXT_BOX_CURSOR_PAGE_X, FIELD_TEXT_BOX_CURSOR_PAGE_Y), &rect);
    SetSprt(&g_FieldTextBoxes[index].cursor.sprites[0]);
    setRGB0(&g_FieldTextBoxes[index].cursor.sprites[0], FIELD_COLOR_NEUTRAL, FIELD_COLOR_NEUTRAL, FIELD_COLOR_NEUTRAL);
    g_FieldTextBoxes[index].cursor.sprites[0].clut = GetClut(FIELD_TEXT_BOX_CLUT_X, FIELD_TEXT_BOX_CURSOR_CLUT_Y);
    g_FieldTextBoxes[index].cursor.sprites[0].u0 = FIELD_TEXT_BOX_SPRITE_U;
    g_FieldTextBoxes[index].cursor.sprites[0].v0 = FIELD_TEXT_BOX_SPRITE_V;
    g_FieldTextBoxes[index].cursor.sprites[0].w = FIELD_TEXT_BOX_CURSOR_WIDTH;
    g_FieldTextBoxes[index].cursor.sprites[0].h = FIELD_TEXT_BOX_CURSOR_HEIGHT;
    g_FieldTextBoxes[index].cursor.sprites[0].x0 = 0;
    g_FieldTextBoxes[index].cursor.sprites[0].y0 = 0;
    g_FieldTextBoxes[index].cursor.sprites[1] = g_FieldTextBoxes[index].cursor.sprites[0];
    g_FieldTextBoxes[index].continueArrowTimer = FIELD_TEXT_BOX_ARROW_DELAY;

    // Borders
    for (i = 0; i < FIELD_TEXT_BOX_BORDER_PIECES; i++) {
        rect.x = g_FieldTextBoxFrameRects[i * 4];
        rect.y = g_FieldTextBoxFrameRects[i * 4 + 1];
        rect.w = g_FieldTextBoxFrameRects[i * 4 + 2];
        rect.h = g_FieldTextBoxFrameRects[i * 4 + 3];
        SetDrawMode(&g_FieldTextBoxes[index].window.borderDrawModes[0][i], NULL, 0, GetTPage(0, 2, FIELD_TEXT_BOX_WINDOW_PAGE_X, FIELD_TEXT_BOX_WINDOW_PAGE_Y), &rect);
        SetDrawMode(&g_FieldTextBoxes[index].window.borderDrawModes[1][i], NULL, 0, GetTPage(0, 2, FIELD_TEXT_BOX_WINDOW_PAGE_X, FIELD_TEXT_BOX_WINDOW_PAGE_Y), &rect);
        SetSprt(&g_FieldTextBoxes[index].window.borders[0][i]);
        setRGB0(&g_FieldTextBoxes[index].window.borders[0][i], FIELD_COLOR_NEUTRAL, FIELD_COLOR_NEUTRAL, FIELD_COLOR_NEUTRAL);
        g_FieldTextBoxes[index].window.borders[0][i].clut = GetClut(FIELD_TEXT_BOX_CLUT_X, FIELD_TEXT_BOX_BORDER_CLUT_Y);
        SetSemiTrans(&g_FieldTextBoxes[index].window.borders[0][i], 1);
        g_FieldTextBoxes[index].window.borders[0][i].u0 = FIELD_TEXT_BOX_SPRITE_U;
        g_FieldTextBoxes[index].window.borders[0][i].v0 = FIELD_TEXT_BOX_SPRITE_V;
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
    SetDrawMode(&g_FieldTextBoxes[index].portraitDrawModes[0], NULL, 0, GetTPage(1, 0, FIELD_PORTRAIT_PAGE_X, FIELD_PORTRAIT_PAGE_Y), &rect);
    SetDrawMode(&g_FieldTextBoxes[index].portraitDrawModes[1], NULL, 0, GetTPage(1, 0, FIELD_PORTRAIT_PAGE_X, FIELD_PORTRAIT_PAGE_Y), &rect);
    SetPolyFT4(&g_FieldTextBoxes[index].portraitPolys[0]);
    setRGB0(&g_FieldTextBoxes[index].portraitPolys[0], FIELD_COLOR_NEUTRAL, FIELD_COLOR_NEUTRAL, FIELD_COLOR_NEUTRAL);
    g_FieldTextBoxes[index].portraitPolys[0].clut = GetClut(0, FIELD_PORTRAIT_CLUT_Y);
    g_FieldTextBoxes[index].portraitPolys[0].tpage = GetTPage(1, 0, FIELD_PORTRAIT_PAGE_X, FIELD_PORTRAIT_PAGE_Y);
    g_FieldTextBoxes[index].portraitPolys[1] = g_FieldTextBoxes[index].portraitPolys[0];
}

// Each portrait is a 0x40 x 0x40 tile of the portrait texture; g_FieldTextBoxPortraitUVs holds
// the top left U and V of each of the four portraits.
extern u_char g_FieldTextBoxPortraitUVs[];

// The V half of the table needs its own base local: with a single base gcc
// attaches the +2 to the scaled index instead of the base and the addiu lands on
// the wrong register.
void FieldTextBoxSetPortraitUV(int index, int portraitImage) {
    FieldTextBox* pBox = &g_FieldTextBoxes[index];
    u_char* pUVTable = g_FieldTextBoxPortraitUVs;
    u_char* pU = &pUVTable[portraitImage * 4];
    u_char* pVTable = pUVTable + 2;
    u_char* pV = &pVTable[portraitImage * 4];
    u_short clut;

    g_FieldTextBoxes[index].portraitPolys[1].u0 = pBox->portraitPolys[0].u0 = *pU;
    g_FieldTextBoxes[index].portraitPolys[1].v0 = pBox->portraitPolys[0].v0 = *pV;
    g_FieldTextBoxes[index].portraitPolys[1].u1 = pBox->portraitPolys[0].u1 = *pU + FIELD_PORTRAIT_SIZE;
    g_FieldTextBoxes[index].portraitPolys[1].v1 = pBox->portraitPolys[0].v1 = *pV;
    g_FieldTextBoxes[index].portraitPolys[1].u2 = pBox->portraitPolys[0].u2 = *pU;
    g_FieldTextBoxes[index].portraitPolys[1].v2 = pBox->portraitPolys[0].v2 = *pV + FIELD_PORTRAIT_SIZE;
    g_FieldTextBoxes[index].portraitPolys[1].u3 = pBox->portraitPolys[0].u3 = *pU + FIELD_PORTRAIT_SIZE;
    g_FieldTextBoxes[index].portraitPolys[1].v3 = pBox->portraitPolys[0].v3 = *pV + FIELD_PORTRAIT_SIZE;

    clut = GetClut(0, portraitImage + FIELD_PORTRAIT_CLUT_Y);
    pBox->portraitPolys[0].clut = clut;
    g_FieldTextBoxes[index].portraitPolys[1].clut = clut;
}

// Bit per text box index, set while the box is in use.
int FieldTextBoxFree(short index) {
    if (g_FieldTextBoxes[index].visibility == FIELD_TEXT_BOX_VISIBLE) {
        SystemStringResetIfIdle(&g_FieldTextBoxes[index].string);
        SystemStringClearStateFlags(&g_FieldTextBoxes[index].string);
        SystemStringFree(&g_FieldTextBoxes[index].string);

        g_FieldTextBoxes[index].cursor.visibility = FIELD_TEXT_BOX_HIDDEN;
        g_FieldTextBoxes[index].visibility = FIELD_TEXT_BOX_HIDDEN;
        g_FieldTextBoxes[index].status = FIELD_TEXT_BOX_STATUS_OPEN;
        g_FieldTextBoxes[index].order = TEXT_BOX_UNINITIALIZED;
        g_FieldTextBoxAllocationStates[index] = FIELD_TEXT_BOX_SLOT_FREE;
        g_FieldTextBoxInUseMask &= (1 << index) ^ 0xFF;
        g_FieldTextBoxes[index].ownerActorID = ACTOR_ID_INVALID;
        g_FieldTextBoxes[index].drawOnTop = FALSE;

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

// The VRAM strip each text box uploads its glyph row to: x, y per box
extern u_short g_FieldTextBoxStringVramPositions[];
extern s32 g_FieldTextBoxAllocationCursor;
// The string init takes the values unsigned: the VRAM strip and the two extents
// are passed without a sign extension.
extern void SystemStringInit(SystemString* pString, s32 vramX, s32 vramY, s32 x, s32 y, s32 maxWidth,
                             s32 maxRows);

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

    for (i = 0; i < FIELD_TEXTBOX_COUNT; i++) {
        slot = g_FieldTextBoxAllocationCursor & (FIELD_TEXTBOX_COUNT - 1);
        g_FieldTextBoxAllocationCursor++;
        if (g_FieldTextBoxAllocationStates[slot] == FIELD_TEXT_BOX_SLOT_FREE) {
            g_FieldTextBoxAllocationStates[slot] = FIELD_TEXT_BOX_SLOT_TAKEN;
            break;
        }
    }
    slot = textBoxIndex;

    g_FieldTextBoxes[textBoxIndex].string.args[0] = FieldScriptVMGetVariableValue(SCRIPT_VAR_STRING_ARG_0);
    g_FieldTextBoxes[textBoxIndex].string.args[1] = FieldScriptVMGetVariableValue(SCRIPT_VAR_STRING_ARG_1);
    g_FieldTextBoxes[textBoxIndex].string.args[2] = FieldScriptVMGetVariableValue(SCRIPT_VAR_STRING_ARG_2);
    value = FieldScriptVMGetVariableValue(SCRIPT_VAR_STRING_ARG_3);
    g_FieldTextBoxes[textBoxIndex].string.args[3] = value;
    g_FieldTextBoxes[textBoxIndex].string.stringRef = value;

    switch (mode) {
    case FIELD_TEXT_BOX_MODE_CENTERED:
        anchorX = FIELD_TEXT_BOX_CENTER_X;
        anchorY = y + 0x20;
        break;
    case FIELD_TEXT_BOX_MODE_FIXED:
        anchorX = x + FIELD_TEXT_BOX_BORDER_WIDTH;
        anchorX += width * (FIELD_TEXT_BOX_CHAR_WIDTH / 2);
        anchorY = y + FIELD_TEXT_BOX_BORDER_WIDTH;
        anchorY += height * (FIELD_TEXT_BOX_LINE_HEIGHT / 2);
        break;
    default:
        FieldProjectActorPointToScreen(actorIndex, &anchorX, &anchorY, FIELD_TEXT_BOX_ACTOR_HEIGHT);
        break;
    }

    pActorData = g_FieldActors[curActorIndex].pActorData;
    if (pActorData->faceId != FIELD_FACE_ID_NONE && !(boxFlags & FIELD_DIALOG_FLAG_NO_PORTRAIT)) {
        if (!(boxFlags & (FIELD_DIALOG_FLAG_PORTRAIT_RIGHT | FIELD_DIALOG_FLAG_NO_PORTRAIT))) {
            FieldTextBoxSetPortraitUV(textBoxIndex,
                ((pActorData->flags12C.flags >> 1) & 0xE) | 1);
        } else {
            FieldTextBoxSetPortraitUV(textBoxIndex,
                (pActorData->flags12C.flags >> 1) & 0xE);
        }
        g_FieldTextBoxes[textBoxIndex].portraitID =
            g_FieldActors[curActorIndex].pActorData->faceId;
        g_FieldTextBoxes[textBoxIndex].shouldRenderPortrait = TRUE;
    } else {
        g_FieldTextBoxes[textBoxIndex].portraitID = FIELD_PORTRAIT_ID_NONE;
        g_FieldTextBoxes[textBoxIndex].shouldRenderPortrait = FALSE;
    }

    g_FieldTextBoxes[textBoxIndex].cursor.visibility = FIELD_TEXT_BOX_HIDDEN;
    FieldTextBoxSetRect(textBoxIndex, x, y, width * FIELD_TEXT_BOX_CHAR_WIDTH + FIELD_TEXT_BOX_BORDER_WIDTH * 2,
                        height * FIELD_TEXT_BOX_LINE_HEIGHT + FIELD_TEXT_BOX_BORDER_WIDTH * 2);

    inset = 0;
    if (g_FieldActors[curActorIndex].pActorData->faceId != FIELD_FACE_ID_NONE) {
        inset = (boxFlags & (FIELD_DIALOG_FLAG_PORTRAIT_RIGHT | FIELD_DIALOG_FLAG_NO_PORTRAIT)) == 0 ? FIELD_TEXT_BOX_PORTRAIT_INDENT : 0;
    }
    SystemStringInit(TEXT_BOX_STRING(textBoxIndex), g_FieldTextBoxStringVramPositions[slot * 2],
                     g_FieldTextBoxStringVramPositions[slot * 2 + 1], x + FIELD_TEXT_BOX_BORDER_WIDTH + inset,
                     y + FIELD_TEXT_BOX_BORDER_WIDTH, width, height);

    if (boxFlags & FIELD_DIALOG_FLAG_PORTRAIT_RIGHT) {
        g_FieldTextBoxes[textBoxIndex].flags |= FIELD_TEXT_BOX_FLAG_FLIP_FACE;
    }
    if (g_FieldTextBoxOpenFrames == FIELD_TEXT_BOX_OPEN_FRAMES_DELAY_0) {
        g_FieldTextBoxes[textBoxIndex].string.glyphsPerStep = 1;
    } else {
        g_FieldTextBoxes[textBoxIndex].string.glyphsPerStep = 2;
    }
    g_FieldTextBoxes[textBoxIndex].pDialogText = GetStringEntry(g_FieldDialogs, dialogIndex);
    g_FieldTextBoxes[textBoxIndex].visibility = FIELD_TEXT_BOX_VISIBLE;
    g_FieldTextBoxes[textBoxIndex].string.flags |= SYSTEM_STRING_FLAG_NO_BACKDROP;
    g_FieldTextBoxes[textBoxIndex].windowOpenTimer = g_FieldTextBoxOpenFrames;
    g_FieldTextBoxes[textBoxIndex].ownerActorID = curActorIndex;
    g_FieldTextBoxes[textBoxIndex].talkingActorID = actorIndex;
    if (!(faceFlags & FIELD_DIALOG_FLAG_ON_TOP)) {
        g_FieldTextBoxes[textBoxIndex].drawOnTop = FALSE;
    } else {
        g_FieldTextBoxes[textBoxIndex].drawOnTop = TRUE;
    }

    width = width * (FIELD_TEXT_BOX_CHAR_WIDTH / 2) + FIELD_TEXT_BOX_BORDER_WIDTH;
    height = height * (FIELD_TEXT_BOX_LINE_HEIGHT / 2) + FIELD_TEXT_BOX_BORDER_WIDTH;
    g_FieldTextBoxes[textBoxIndex].positionOffsetX = (anchorX - width - x) << 16;
    g_FieldTextBoxes[textBoxIndex].positionOffsetY = (anchorY - height - y) << 16;

    if (!(boxFlags & FIELD_DIALOG_FLAG_NO_GROW)) {
        g_FieldTextBoxes[textBoxIndex].positionOffsetDeltaX =
            -(g_FieldTextBoxes[textBoxIndex].positionOffsetX / g_FieldTextBoxOpenFrames);
        g_FieldTextBoxes[textBoxIndex].positionOffsetDeltaY =
            -(g_FieldTextBoxes[textBoxIndex].positionOffsetY / g_FieldTextBoxOpenFrames);
    } else {
        g_FieldTextBoxes[textBoxIndex].windowOpenTimer = 1;
        g_FieldTextBoxes[textBoxIndex].positionOffsetDeltaX =
            -g_FieldTextBoxes[textBoxIndex].positionOffsetX;
        g_FieldTextBoxes[textBoxIndex].positionOffsetDeltaY =
            -g_FieldTextBoxes[textBoxIndex].positionOffsetY;
    }

    if ((g_FieldActors[actorIndex].pActorData->flags & ACTOR_FLAG_OFFSCREEN) && !(boxFlags & FIELD_DIALOG_FLAG_KEEP_OFFSCREEN)) {
        g_FieldTextBoxes[textBoxIndex].status = FIELD_TEXT_BOX_STATUS_CLOSE;
        return -1;
    }
    return 0;
}

void FieldTextBoxFreeAll(void) {
    int i;

    for (i = 0; i < FIELD_TEXTBOX_COUNT; i++) {
        if (!g_FieldTextBoxes[i].visibility) {
            FieldTextBoxFree((s16) i); // TODO: Clean up cast w/ function sig
        }
    }
}

// Frames counted by this function; the low two bits clock g_FieldTextBoxFrameIndex.
extern s32 g_FieldTextBoxAnimationTicks;
void FieldTextBoxRender(u_long* pOt, int ctx) {
    s32 order[FIELD_TEXTBOX_COUNT];
    s32 count;
    s32 onTopIndex;
    int i;
    int n;
    SystemString* pString;

    g_FieldTextBoxAnimationTicks++;
    if ((g_FieldTextBoxAnimationTicks & 3) == 0) {
        g_FieldTextBoxFrameIndex++;
    }
    if (g_FieldTextBoxFrameIndex >= TEXT_BOX_ANIMATION_FRAMES) {
        g_FieldTextBoxFrameIndex = 0;
    }

    onTopIndex = FIELD_TEXT_BOX_INDEX_NONE;
    for (i = 0; i < FIELD_TEXTBOX_COUNT; i++) {
        if (g_FieldTextBoxes[i].drawOnTop != FALSE) {
            onTopIndex = i;
        }
    }

    count = 0;
    for (i = 0; i < FIELD_TEXTBOX_COUNT; i++) {
        order[i] = TEXT_BOX_UNINITIALIZED;
    }

    for (i = 0; i < FIELD_TEXTBOX_COUNT; i++) {
        if (g_FieldTextBoxes[i].visibility == FIELD_TEXT_BOX_VISIBLE && g_FieldTextBoxes[i].drawOnTop != FALSE) {
            pString = &g_FieldTextBoxes[i].string;
            g_FieldTextBoxes[i].continueArrow.visibility = FIELD_TEXT_BOX_HIDDEN;
            if (g_FieldTextBoxes[i].windowOpenTimer == 0) {
                if (SystemStringGetStopCode(pString) != 0) {
                    if (g_FieldTextBoxes[i].cursor.visibility != FIELD_TEXT_BOX_VISIBLE) {
                        g_FieldTextBoxes[i].continueArrow.visibility = FIELD_TEXT_BOX_VISIBLE;
                    }
                }
                if (g_FieldP1ButtonsNewlyPressed & CTRL_BTN_CIRCLE) {
                    g_FieldTextBoxes[i].cursor.visibility = FIELD_TEXT_BOX_HIDDEN;
                    g_FieldActors[g_FieldTextBoxes[i].ownerActorID].pActorData->dialogCursorPosition =
                        (u_char)g_FieldTextBoxes[i].cursor.curPosition +
                        (u_char)g_FieldTextBoxes[i].cursor.startPosition;
                    SystemStringClearStateFlags(pString);
                }
                if (pString->bufferCount == 0) {
                    SystemStringPushBuffer(pString, g_FieldTextBoxes[i].pDialogText);
                }
                SystemStringUpdateAndDraw(pString, pOt, ctx);
            }
            addPrim(pOt, (u_long*)&g_FieldTextBoxes[i].drawModes[ctx]);
            FieldTextBoxDrawWindow(pOt, ctx, i);
            FieldTextBoxUpdateCursorInput(i, pOt, ctx);
        }
    }

    for (n = 0; n < FIELD_TEXTBOX_COUNT; n++) {
        for (i = 0; i < FIELD_TEXTBOX_COUNT; i++) {
            if (g_FieldTextBoxes[i].order == n) {
                order[i] = count++;
                if (g_FieldTextBoxes[i].visibility == FIELD_TEXT_BOX_VISIBLE && i != onTopIndex) {
                    pString = &g_FieldTextBoxes[i].string;
                    g_FieldTextBoxes[i].continueArrow.visibility = FIELD_TEXT_BOX_HIDDEN;
                    if (g_FieldTextBoxes[i].windowOpenTimer == 0) {
                        if ((g_FieldP1ButtonsNewlyPressed & CTRL_BTN_CIRCLE) && g_FieldTextBoxes[i].order == FIELD_TEXT_BOX_ORDER_TOP) {
                            g_FieldTextBoxes[i].cursor.visibility = FIELD_TEXT_BOX_HIDDEN;
                            g_FieldActors[g_FieldTextBoxes[i].ownerActorID].pActorData->dialogCursorPosition =
                                (u_char)g_FieldTextBoxes[i].cursor.curPosition +
                                (u_char)g_FieldTextBoxes[i].cursor.startPosition;
                            SystemStringClearStateFlags(pString);
                        }
                        if (pString->bufferCount == 0) {
                            SystemStringPushBuffer(pString, g_FieldTextBoxes[i].pDialogText);
                        }
                        SystemStringUpdateAndDraw(pString, pOt, ctx);
                        if (SystemStringGetStopCode(pString) != 0) {
                            if (g_FieldTextBoxes[i].cursor.visibility != FIELD_TEXT_BOX_VISIBLE) {
                                g_FieldTextBoxes[i].continueArrow.visibility = FIELD_TEXT_BOX_VISIBLE;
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

    for (n = 0; n < FIELD_TEXTBOX_COUNT; n++) {
        g_FieldTextBoxes[n].order = order[n];
    }

    addPrim(pOt, (u_long*)&g_FieldDrawModes[g_FieldCurRenderContextIndex][0]);
}

void FieldTextBoxUpdate(void) {
    int i;

    for (i = 0; i < FIELD_TEXTBOX_COUNT; i++) {
        if (!g_FieldTextBoxes[i].visibility) {
            if (g_FieldTextBoxes[i].windowOpenTimer == 0 && !(g_FieldTextBoxes[i].string.flags & SYSTEM_STRING_FLAG_ACTIVE)) {
                FieldTextBoxFree( (i*0x10000) >> 0x10);
            }
            if (g_FieldTextBoxes[i].status == FIELD_TEXT_BOX_STATUS_CLOSE) {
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
    
    for (i = 0; i < FIELD_TEXTBOX_COUNT; i++) {
        if (g_FieldTextBoxes[i].order == FIELD_TEXT_BOX_ORDER_TOP) {
            return i;
        }
    }
    return TEXT_BOX_UNINITIALIZED;
}

// Is textbox free to use?
int FieldTextBoxHasFreeSlot(void) {
    int i;

    for (i = 0; i < FIELD_TEXTBOX_COUNT; i++) {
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
    
    lowestOrder = FIELD_TEXT_BOX_ORDER_TOP;
    nResult = TEXT_BOX_UNINITIALIZED;
    
    for (i = 0; i < FIELD_TEXTBOX_COUNT; i++) {
        if (g_FieldTextBoxes[i].order != TEXT_BOX_UNINITIALIZED && g_FieldTextBoxes[i].order >= lowestOrder) {
            lowestOrder = g_FieldTextBoxes[i].order;
            nResult = i;
        }
    }
    return nResult;
}

// Update textbox order
int FieldTextBoxAllocateTop(void) {
    int i;

    for (i = 0; i < FIELD_TEXTBOX_COUNT; i++) {
        if (g_FieldTextBoxes[i].order != TEXT_BOX_UNINITIALIZED) {
            g_FieldTextBoxes[i].order++;
        }
    }

    for (i = 0; i < FIELD_TEXTBOX_COUNT; i++) {
        if (g_FieldTextBoxes[i].order == TEXT_BOX_UNINITIALIZED) {
            g_FieldTextBoxes[i].order = FIELD_TEXT_BOX_ORDER_TOP;
            return i;
        }
    }

    return TEXT_BOX_UNINITIALIZED;
}