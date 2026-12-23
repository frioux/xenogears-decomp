#include "common.h"
#include "psyq/libgte.h"
#include "psyq/libgpu.h"
#include "psyq/abs.h"
#include "system/animation.h"
#include "system/graphics.h"
#include "battle/state.h"

// The picture's top left 128x128, cut into 8x8 squares of two triangles each and drawn as a disc.
#define EFFECT_DISC_TILE_SIZE 8
#define EFFECT_DISC_ROWS 16
#define EFFECT_DISC_COLS 16
#define EFFECT_DISC_RADIUS 0x40
// Where a column is in its texture page, 64 pixels wide.
#define EFFECT_DISC_U(col) (((col) * EFFECT_DISC_TILE_SIZE) & 0x3F)
// The second frame buffer is this far below the first in VRAM.
#define EFFECT_FRAME_HEIGHT 224
// The second controller's button that ends the effect.
#define EFFECT_EXIT_BUTTON 0x100

// One triangle.
typedef struct {
    /* 0x00 */ u8 unk0[0x4];
    /* 0x04 */ POLY_FT3 polys[2]; // one per frame buffer
    /* 0x44 */ SVECTOR squarePoints[3]; // where the triangle is in the square, from its centre
    /* 0x5C */ SVECTOR discPoints[3];   // where it is drawn
} EffectDiscPiece; // Size: 0x74

typedef struct {
    /* 0x00000 */ WorkListEntry timerEntry;
    /* 0x0001C */ WorkListEntry workEntry;
    /* 0x00038 */ s32 frameCount;
    /* 0x0003C */ u8 unk3C[0x4];
    /* 0x00040 */ EffectDiscPiece pieces[2][EFFECT_DISC_ROWS][EFFECT_DISC_COLS]; // [upper left or lower right]
} EffectDisc; // Size: 0xE840

void BattleEffectDrawDisc(WorkListEntry *pTask);
void BattleEffectDestroyDisc(EffectDisc *pDisc);

void BattleEffectUpdateDisc(WorkListEntry *pTask) {
    EffectDisc *pDisc = pTask->pData;

    pDisc->frameCount++;
    if (g_BattleStateWork.padPressed[1] & EFFECT_EXIT_BUTTON) {
        pTask->onFreeCallback(pTask);
    }
}

void BattleEffectDrawDisc(WorkListEntry *pTask) {
    long geomOffset[2];
    DVECTOR centre;
    MATRIX mtx;
    SVECTOR angles;
    long depth;
    long flag;
    EffectDisc *pDisc;
    EffectDiscPiece *pPiece;
    POLY_FT3 *pPoly;
    s32 screen;
    s32 i;
    s32 j;
    s32 k;

    pDisc = pTask->pData;
    ReadGeomOffset(geomOffset, geomOffset + 1);
    screen = ReadGeomScreen();
    SetGeomOffset(EFFECT_DISC_RADIUS, EFFECT_DISC_RADIUS);
    SetGeomScreen(512);
    centre.vx = EFFECT_DISC_RADIUS;
    centre.vy = EFFECT_DISC_RADIUS;
    for (i = 0; i != 2; i++) {
        for (j = 0; j < EFFECT_DISC_ROWS; j++) {
            for (k = 0; k < EFFECT_DISC_COLS; k++) {
                pPiece = &pDisc->pieces[i][j][k];
                pPoly = &pPiece->polys[g_BattleStateWork.bufferIndex];
                setXY3(pPoly, pPiece->squarePoints[0].vx + centre.vx, pPiece->squarePoints[0].vy + centre.vy,
                       pPiece->squarePoints[1].vx + centre.vx, pPiece->squarePoints[1].vy + centre.vy,
                       pPiece->squarePoints[2].vx + centre.vx, pPiece->squarePoints[2].vy + centre.vy);
                setXY3(pPoly, pPiece->discPoints[0].vx + centre.vx, pPiece->discPoints[0].vy + centre.vy,
                       pPiece->discPoints[1].vx + centre.vx, pPiece->discPoints[1].vy + centre.vy,
                       pPiece->discPoints[2].vx + centre.vx, pPiece->discPoints[2].vy + centre.vy);
                AddPrim(g_GfxCurOT, pPoly);
            }
        }
    }
    SetGeomOffset(geomOffset[0], geomOffset[1]);
    SetGeomScreen(screen);
}

void BattleEffectDestroyDisc(EffectDisc *pDisc) {
    WorkListRemoveTask(&pDisc->workEntry);
    TimerWorkListRemoveTask(&pDisc->timerEntry);
    GfxQueueSpriteTileData(pDisc);
    g_GfxOTDepthShift = 4;
}

void BattleEffectCreateDisc(void) {
    EffectDisc *pDisc;
    EffectDiscPiece *pPiece;
    POLY_FT3 *pPoly;
    s32 row;
    s32 half;
    s32 col;
    s32 i;
    s32 angle;
    s32 radius;

    g_GfxOTDepthShift = 0;
    pDisc = (EffectDisc *)WorkListsAddTasks(sizeof(EffectDisc), 0, (WorkListCallback_t)BattleEffectUpdateDisc,
                                            (WorkListCallback_t)BattleEffectDrawDisc, (WorkListCallback_t)BattleEffectDestroyDisc);
    pDisc->frameCount = 0;
    for (half = 0; half != 2; half++) {
        for (row = 0; row < EFFECT_DISC_ROWS; row++) {
            for (col = 0; col < EFFECT_DISC_COLS; col++) {
                pPiece = &pDisc->pieces[half][row][col];
                if (half == 0) {
                    setVector(&pPiece->squarePoints[0], col * EFFECT_DISC_TILE_SIZE - EFFECT_DISC_RADIUS,
                              row * EFFECT_DISC_TILE_SIZE - EFFECT_DISC_RADIUS, 0x200);
                    setVector(&pPiece->squarePoints[1], (col + 1) * EFFECT_DISC_TILE_SIZE - EFFECT_DISC_RADIUS,
                              row * EFFECT_DISC_TILE_SIZE - EFFECT_DISC_RADIUS, 0x200);
                    setVector(&pPiece->squarePoints[2], col * EFFECT_DISC_TILE_SIZE - EFFECT_DISC_RADIUS,
                              (row + 1) * EFFECT_DISC_TILE_SIZE - EFFECT_DISC_RADIUS, 0x200);
                } else {
                    setVector(&pPiece->squarePoints[0], (col + 1) * EFFECT_DISC_TILE_SIZE - EFFECT_DISC_RADIUS,
                              row * EFFECT_DISC_TILE_SIZE - EFFECT_DISC_RADIUS, 0x200);
                    setVector(&pPiece->squarePoints[2], col * EFFECT_DISC_TILE_SIZE - EFFECT_DISC_RADIUS,
                              (row + 1) * EFFECT_DISC_TILE_SIZE - EFFECT_DISC_RADIUS, 0x200);
                    setVector(&pPiece->squarePoints[1], (col + 1) * EFFECT_DISC_TILE_SIZE - EFFECT_DISC_RADIUS,
                              (row + 1) * EFFECT_DISC_TILE_SIZE - EFFECT_DISC_RADIUS, 0x200);
                }
                for (i = 0; i != 3; i++) {
                    radius = ABS(ABS(pPiece->squarePoints[i].vx) > ABS(pPiece->squarePoints[i].vy)
                                     ? pPiece->squarePoints[i].vx
                                     : pPiece->squarePoints[i].vy);
                    angle = ratan2(pPiece->squarePoints[i].vy, pPiece->squarePoints[i].vx);
                    pPiece->discPoints[i].vx = rsin(angle) * radius / ONE;
                    pPiece->discPoints[i].vy = rcos(angle) * radius / ONE;
                }
                for (i = 0; i != 2; i++) {
                    pPoly = &pPiece->polys[i];
                    SetPolyFT3(pPoly);
                    if (i != 0) {
                        pPoly->tpage = GetTPage(2, 0, col * EFFECT_DISC_TILE_SIZE, 0);
                    } else {
                        pPoly->tpage = GetTPage(2, 0, col * EFFECT_DISC_TILE_SIZE, EFFECT_FRAME_HEIGHT);
                    }
                    setRGB0(pPoly, 0x80, 0xA0, 0x80);
                    pPoly->tpage = GetTPage(2, 0, col * EFFECT_DISC_TILE_SIZE,
                                            (1 - g_BattleStateWork.bufferIndex) * EFFECT_FRAME_HEIGHT);
                    if (half == 0) {
                        setUV3(pPoly, EFFECT_DISC_U(col), row * EFFECT_DISC_TILE_SIZE,
                               EFFECT_DISC_U(col) + EFFECT_DISC_TILE_SIZE, row * EFFECT_DISC_TILE_SIZE,
                               EFFECT_DISC_U(col), row * EFFECT_DISC_TILE_SIZE + EFFECT_DISC_TILE_SIZE);
                    } else {
                        setUV3(pPoly, EFFECT_DISC_U(col) + EFFECT_DISC_TILE_SIZE, row * EFFECT_DISC_TILE_SIZE,
                               EFFECT_DISC_U(col) + EFFECT_DISC_TILE_SIZE, row * EFFECT_DISC_TILE_SIZE + EFFECT_DISC_TILE_SIZE,
                               EFFECT_DISC_U(col), row * EFFECT_DISC_TILE_SIZE + EFFECT_DISC_TILE_SIZE);
                    }
                }
            }
        }
    }
}
