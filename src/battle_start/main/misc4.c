#include "common.h"
#include "psyq/libgte.h"
#include "psyq/libgpu.h"
#include "psyq/libetc.h"
#include "system/animation.h"
#include "system/memory.h"
#include "system/graphics.h"
#include "system/sprite.h"
#include "system/archive.h"
#include "system/temp_stack.h"
#include "main/game.h"
#include "battle/state.h"
#include "battle/tasks.h"
#include "battle/scene.h"
#include "battle_start/transition.h"

// A piece nearer than this is not drawn.
#define BATTLE_START_MIN_DRAW_DEPTH 64
#define BATTLE_START_FADE_STEP 3
// The centre of the 320x224 picture, and a triangle's centroid within its square.
#define BATTLE_START_CENTRE_X 160
#define BATTLE_START_CENTRE_Y 112
#define BATTLE_START_FADE_UPPER_CENTRE 10
#define BATTLE_START_FADE_LOWER_CENTRE 22

#define BATTLE_FLIP_FRAME_BUFFER()                                                            \
    g_BattleStateWork.pBuffer = g_BattleStateWork.pBuffer == &g_BattleStateWork.buffers[0] \
                                     ? &g_BattleStateWork.buffers[1]                         \
                                     : &g_BattleStateWork.buffers[0];                        \
    g_BattleStateWork.pOt = g_BattleStateWork.pBuffer->ot;                                  \
    ClearOTagR(g_BattleStateWork.pBuffer->ot, BATTLE_OT_TAG_COUNT)

extern u8 g_BattleStartTileFadeHoldDepth;
extern u_long *g_BattleStartTileFadeOT;
extern SVECTOR g_BattleStartTileFadeUpperVertices[3];
extern SVECTOR g_BattleStartTileFadeLowerVertices[3];

extern void func_801E5840(u8 fileIndex);

void BattleStartDrawTileFade(WorkListEntry *pTask);
BattleStartTileFade *BattleStartInitTileFade(BattleStartTileFade *pWork);

void BattleStartUpdateTileFade(WorkListEntry *pTask) {
    BattleStartTileFade *pFade;
    BattleShatterPiece *pEntry;
    POLY_FT3 *pColor;
    BattleStateWork *pState;
    SVECTOR vel;
    s32 i;
    s32 j;
    s32 k;

    pFade = pTask->pData;
    pFade->frameCount++;
    for (i = 0; i != 2; i++) {
        for (j = 0; j != BATTLE_START_FADE_ROWS; j++) {
            for (k = 0; k != BATTLE_START_FADE_COLS; k++) {
                pEntry = &pFade->pieces[i][j][k];
                pState = &g_BattleStateWork;
                pColor = &pEntry->polys[pState->bufferIndex];
                pColor->r0 = SpriteColorAddClamp(pColor->r0, -BATTLE_START_FADE_STEP);
                pColor->g0 = SpriteColorAddClamp(pColor->g0, -BATTLE_START_FADE_STEP);
                pColor->b0 = SpriteColorAddClamp(pColor->b0, -BATTLE_START_FADE_STEP);
                if (g_BattleStartTileFadeHoldDepth == 0) {
                    pEntry->pos.vz -= 0x40;
                }
            }
        }
    }
}

void BattleStartDrawTileFadeTask(WorkListEntry *pTask) {
    g_BattleStartTileFadeOT = g_GfxCurOT;
    BattleStartDrawTileFade(pTask);
}

void BattleStartDrawTileFade(WorkListEntry *pTask) {
    long geomOffset[2];
    MATRIX mtx;
    long depth;
    long flag;
    BattleStartTileFade *pFade;
    BattleShatterPiece *pEntry;
    POLY_FT3 *pColor;
    SVECTOR *pVertices;
    BattleStateWork *pState;
    s32 screen;
    s32 otIndex;
    s32 i;
    s32 j;
    s32 k;

    pFade = pTask->pData;
    ReadGeomOffset(geomOffset, geomOffset + 1);
    screen = ReadGeomScreen();
    SetGeomOffset(160, 112);
    SetGeomScreen(512);
    for (i = 0; i != 2; i++) {
        for (j = 0; j != BATTLE_START_FADE_ROWS; j++) {
            for (k = 0; k != BATTLE_START_FADE_COLS; k++) {
                pEntry = &pFade->pieces[i][j][k];
                pState = &g_BattleStateWork;
                pColor = &pEntry->polys[pState->bufferIndex];
                if (pEntry->pos.vz < BATTLE_START_MIN_DRAW_DEPTH) {
                    continue;
                }
                RotMatrix(&pEntry->rot, &mtx);
                TransMatrix(&mtx, &pEntry->pos);
                SetRotMatrix(&mtx);
                SetTransMatrix(&mtx);
                if (i == 0) {
                    pVertices = g_BattleStartTileFadeUpperVertices;
                } else {
                    pVertices = g_BattleStartTileFadeLowerVertices;
                }
                otIndex = RotTransPers3(pVertices, pVertices + 1, pVertices + 2, (long *)&pColor->x0,
                                        (long *)&pColor->x1, (long *)&pColor->x2, &depth, &flag) >> 6;
                AddPrim(g_BattleStartTileFadeOT + otIndex, pColor);
            }
        }
    }
    SetGeomOffset(geomOffset[0], geomOffset[1]);
    SetGeomScreen(screen);
}

void BattleStartFreeTileFade(void *p) {
    DrawSync(0);
    HeapFree(p);
}

void BattleStartDestroyTileFadeTask(BattleStartTileFade *pTask) {
    WorkListRemoveTask(&pTask->workEntry);
    TimerWorkListRemoveTask(&pTask->timerEntry);
    GfxQueueSpriteTileData(pTask);
}

BattleStartTileFade *BattleStartAllocTileFade(void) {
    BattleStartTileFade *pWork = HeapAlloc(sizeof(BattleStartTileFade), 1);

    pWork->timerEntry.pData = pWork;
    pWork->workEntry.pData = pWork;
    return BattleStartInitTileFade(pWork);
}

BattleStartTileFade *BattleStartInitTileFade(BattleStartTileFade *pWork) {
    VECTOR squared;
    SVECTOR angles;
    MATRIX matrix;
    BattleShatterPiece *pSprite;
    POLY_FT3 *pPoly;
    s32 row;
    s32 half;
    s32 v;
    s32 vNext;
    s32 col;
    s32 i;
    s32 u;
    s32 uNext;
    s32 x;
    s32 y;

    pWork->frameCount = 0;
    SquareRoot0(0x9500);
    for (half = 0; half != 2; half++) {
        for (row = 0; row != BATTLE_START_FADE_ROWS; row++) {
            for (col = 0, v = row * BATTLE_START_FADE_TILE_SIZE; col != BATTLE_START_FADE_COLS; col++) {
                y = (v - BATTLE_START_CENTRE_Y) * 16;
                pSprite = &pWork->pieces[half][row][col];
                pSprite->rot.vx = 0;
                pSprite->rot.vy = 0;
                pSprite->rot.vz = 0;
                x = (col * BATTLE_START_FADE_TILE_SIZE - BATTLE_START_CENTRE_X) * 16;
                if (half == 0) {
                    pSprite->pos.vx = x + BATTLE_START_FADE_UPPER_CENTRE * 16;
                    pSprite->pos.vy = y + BATTLE_START_FADE_UPPER_CENTRE * 16;
                    pSprite->pos.vz = 0x2000;
                } else {
                    pSprite->pos.vx = x + BATTLE_START_FADE_LOWER_CENTRE * 16;
                    pSprite->pos.vy = y + BATTLE_START_FADE_LOWER_CENTRE * 16;
                    pSprite->pos.vz = 0x2000;
                }
                for (i = 0; i != 2; i++) {
                    s32 texX = col * BATTLE_START_FADE_TILE_SIZE;

                    u = texX & 0x3F;
                    uNext = u + BATTLE_START_FADE_TILE_SIZE;
                    vNext = v + BATTLE_START_FADE_TILE_SIZE;
                    pPoly = &pSprite->polys[i];
                    SetPolyFT3(pPoly);
                    SetShadeTex(pPoly, 0);
                    setRGB0(pPoly, 0x80, 0x80, 0x80);
                    setSemiTrans(pPoly, 1);
                    pPoly->tpage = GetTPage(2, 1, texX + 0x2C0, 0x100);
                    if (half == 0) {
                        setUV3(pPoly, u, v, uNext, v, u, vNext);
                    } else {
                        setUV3(pPoly, uNext, v, uNext, vNext, u, vNext);
                    }
                }
            }
        }
    }
    return pWork;
}

void BattleStartRunTileFadeTransition(void) {
    RECT rect;
    BattleStartTileFade *pWork;
    u16 *pImage;
    u16 *pPixel;
    s32 minFrames;
    s32 loadStep;
    s32 fileIndex;
    s32 i;

    minFrames = 0x52;
    WorkListsReset();
    loadStep = 1;
    fileIndex = 0;
    pImage = HeapAlloc(0x30000, loadStep);
    pPixel = pImage;
    rect.x = 0;
    rect.y = 0;
    rect.w = 0x140;
    rect.h = 0xE0;
    StoreImage(&rect, (u_long *)pImage);
    DrawSync(fileIndex);
    for (i = fileIndex; i != 0x14000; i++) {
        *pPixel++ |= 0x8000;
    }
    rect.x = 0x2C0;
    rect.y = 0x100;
    rect.w = 0x140;
    rect.h = 0xE0;
    LoadImage(&rect, (u_long *)pImage);
    DrawSync(0);
    HeapFree(pImage);

    BATTLE_FLIP_FRAME_BUFFER();
    g_BattleStateWork.bufferIndex = 0;
    g_BattleStateWork.pBuffer = &g_BattleStateWork.buffers[0];
    g_BattleStateWork.buffers[0].drawEnv.isbg = 1;
    g_BattleStateWork.buffers[1].drawEnv.isbg = 1;
    g_BattleStateWork.buffers[0].drawEnv.r0 = 0;
    g_BattleStateWork.buffers[1].drawEnv.r0 = 0;
    g_BattleStateWork.buffers[0].drawEnv.g0 = 0;
    g_BattleStateWork.buffers[1].drawEnv.g0 = 0;
    g_BattleStateWork.buffers[0].drawEnv.b0 = 0;
    g_BattleStateWork.buffers[1].drawEnv.b0 = 0;
    pWork = BattleStartAllocTileFade();

    while (minFrames != 0 || loadStep != 5) {
        if (minFrames > 0) {
            minFrames--;
        }
        BATTLE_FLIP_FRAME_BUFFER();
        g_BattleStateWork.bufferIndex = 1 - g_BattleStateWork.bufferIndex;
        g_BattleStartTileFadeOT = g_BattleStateWork.pOt;
        if (ArchiveDataSync() == 0) {
            switch (loadStep) {
            case 2:
                loadStep++;
                ArchiveLoadStreamedFilePair();
                break;
            case 1:
            case 3:
            case 4:
                func_801E5840(fileIndex);
                fileIndex++;
                loadStep++;
                break;
            case 0:
                break;
            }
        }
        GameCheckAndHandleSoftReset();
        SetTempStack(SCRATCH_STACK_TOP);
        BattleStartUpdateTileFade(&pWork->timerEntry);
        BattleStartDrawTileFade(&pWork->timerEntry);
        ResetTempStack();
        DrawSync(0);
        Vsync(2);
        g_BattleStateWork.buffers[g_BattleStateWork.bufferIndex].drawEnv.r0 = SpriteColorAddClamp(
            g_BattleStateWork.buffers[g_BattleStateWork.bufferIndex].drawEnv.r0, -0xC);
        g_BattleStateWork.buffers[g_BattleStateWork.bufferIndex].drawEnv.g0 = SpriteColorAddClamp(
            g_BattleStateWork.buffers[g_BattleStateWork.bufferIndex].drawEnv.g0, -0xC);
        g_BattleStateWork.buffers[g_BattleStateWork.bufferIndex].drawEnv.b0 = SpriteColorAddClamp(
            g_BattleStateWork.buffers[g_BattleStateWork.bufferIndex].drawEnv.b0, -0xC);
        PutDispEnv(&g_BattleStateWork.pBuffer->dispEnv);
        PutDrawEnv(&g_BattleStateWork.pBuffer->drawEnv);
        DrawOTag(&g_BattleStateWork.pBuffer->ot[BATTLE_OT_TAG_COUNT - 1]);
    }
    BattleStartFreeTileFade(pWork);
    SetDispMask(0);
    ArchiveCdDataSync(0);
    func_801E5840(3);
}

void BattleStartRunHeldTileFadeTransition(void) {
    g_BattleStartTileFadeHoldDepth = 1;
    BattleStartRunTileFadeTransition();
}
