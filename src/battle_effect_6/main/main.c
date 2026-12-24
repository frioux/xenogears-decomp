#include "common.h"
#include "psyq/libgte.h"
#include "psyq/libgpu.h"
#include "psyq/libetc.h"
#include "system/animation.h"
#include "system/memory.h"
#include "system/graphics.h"
#include "system/sprite.h"
#include "system/temp_stack.h"
#include "battle/state.h"
#include "battle/tasks.h"
#include "battle/scene.h"
// The ripple battle transition of battle_start, built again as an effect overlay.
#include "battle_start/transition.h"

extern u8 g_BattleEffectRippleUseCosine;
extern SVECTOR g_BattleEffectRippleUpperVertices[3];
extern SVECTOR g_BattleEffectRippleLowerVertices[3];
extern u_long *g_BattleEffectRippleOT;

void BattleEffectDrawRipple(WorkListEntry *pTask);
BattleStartRipple *BattleEffectInitRipple(BattleStartRipple *pRipple);
void BattleEffectRunRippleTransition(void);

void BattleEffectUpdateRipple(WorkListEntry *pTask) {
    BattleStartRipple *pRipple;
    SVECTOR vel;
    s32 i;
    s32 j;
    s32 k;

    pRipple = pTask->pData;
    if (g_BattleEffectRippleUseCosine != 0) {
        pRipple->speed++;
        pRipple->angle += 0x80;
        pRipple->angle += pRipple->speed >> 2;
        pRipple->amplitude += 0x40;
        pRipple->frameCount++;
        pRipple->position.vz -= 30;
        if (pRipple->frameCount >= 101) {
            pRipple->brightness -= 4;
        }
    } else {
        pRipple->speed += 10;
        pRipple->amplitude += 0x600;
        pRipple->frameCount++;
        pRipple->rotation.vz += 10;
        pRipple->position.vz -= pRipple->speed;
        if (pRipple->frameCount >= 25) {
            pRipple->brightness -= 20;
        }
    }
    // the loops over the grid have nothing left in them
    for (i = 0; i != 2; i++) {
        for (j = 0; j != BATTLE_SHATTER_ROWS; j++) {
            for (k = 0; k != BATTLE_SHATTER_COLS; k++) {
            }
        }
    }
}

void BattleEffectDrawRipple(WorkListEntry *pTask) {
    long geomOffset[2];
    MATRIX mtx;
    long depth;
    long flag;
    BattleStartRipple *pRipple;
    BattleStartRipplePiece *pPiece;
    POLY_GT3 *pPoly;
    s32 screen;
    s32 otIndex;
    s32 wave;
    s32 shade;
    s32 j;
    s32 i;
    s32 k;
    s32 n;
    s32 amplitude;
    SVECTOR *pVertex;

    pRipple = pTask->pData;
    ReadGeomOffset(geomOffset, geomOffset + 1);
    screen = ReadGeomScreen();
    SetGeomOffset(BATTLE_DISP_WIDTH / 2, BATTLE_DISP_HEIGHT / 2);
    SetGeomScreen(512);
    RotMatrix(&pRipple->rotation, &mtx);
    TransMatrix(&mtx, &pRipple->position);
    SetRotMatrix(&mtx);
    SetTransMatrix(&mtx);
    for (i = 0; i != 2; i++) {
        for (j = 0; j != BATTLE_SHATTER_ROWS; j++) {
            for (k = 0; k != BATTLE_SHATTER_COLS; k++) {
                pPiece = &pRipple->pieces[i][j][k];
                pPoly = &pPiece->polys[g_BattleStateWork.bufferIndex];
                pVertex = pPiece->vertices;
                for (n = 0; n != 3; n++) {
                    if (g_BattleEffectRippleUseCosine != 0) {
                        amplitude = pRipple->amplitude;
                        wave = rcos(pRipple->angle + pPiece->phases[n]);
                    } else {
                        amplitude = pRipple->amplitude;
                        wave = rsin(pPiece->phases[n]);
                    }
                    wave = wave * amplitude / ONE;
                    pVertex[n].vz = wave >> 2;
                    shade = wave >> 7;
                    shade += pRipple->brightness;
                    if (shade < 0) {
                        shade = 0;
                    }
                    if (shade >= 0x100) {
                        shade = 0xFF;
                    }
                    switch (n) {
                    case 0:
                        pPoly->r0 = pPoly->g0 = pPoly->b0 = shade;
                        break;
                    case 1:
                        pPoly->r1 = pPoly->g1 = pPoly->b1 = shade;
                        break;
                    case 2:
                        pPoly->r2 = pPoly->g2 = pPoly->b2 = shade;
                        break;
                    }
                }
                otIndex = RotTransPers3(pVertex, pVertex + 1, pVertex + 2,
                                        (long *)&pPoly->x0, (long *)&pPoly->x1, (long *)&pPoly->x2, &depth, &flag);
                otIndex >>= 6;
                if (!(flag & 0x8000)) {
                    AddPrim(g_BattleEffectRippleOT + otIndex, pPoly);
                }
            }
        }
    }
    SetGeomOffset(geomOffset[0], geomOffset[1]);
    SetGeomScreen(screen);
}

void BattleEffectFreeRipple(BattleStartRipple *pRipple) {
    DrawSync(0);
    HeapFree(pRipple);
}

void BattleEffectDestroyRippleTask(BattleStartRipple *pRipple) {
    WorkListRemoveTask(&pRipple->workEntry);
    TimerWorkListRemoveTask(&pRipple->timerEntry);
    GfxQueueSpriteTileData(pRipple);
}

BattleStartRipple *BattleEffectAllocRipple(void) {
    BattleStartRipple *pRipple = HeapAlloc(sizeof(BattleStartRipple), 1);

    pRipple->timerEntry.pData = pRipple;
    pRipple->workEntry.pData = pRipple;
    return BattleEffectInitRipple(pRipple);
}

BattleStartRipple *BattleEffectInitRipple(BattleStartRipple *pRipple) {
    VECTOR corner;
    POLY_GT3 *pPoly;
    SVECTOR *pVertices;
    s32 row;
    s32 half;
    BattleStartRipplePiece *pPiece;
    s32 col;
    s32 i;
    s32 u;
    s32 v;

    if (g_BattleEffectRippleUseCosine != 0) {
        pRipple->frameCount = 0;
        pRipple->brightness = 0x80;
        pRipple->amplitude = 0;
        pRipple->speed = 0x40;
    } else {
        pRipple->brightness = 0x80;
        pRipple->frameCount = 0;
        pRipple->amplitude = 0;
        pRipple->speed = 0x40;
    }
    pRipple->angle = 0;
    SquareRoot0(0x9500);
    pRipple->position.vx = 0;
    pRipple->position.vy = 0;
    pRipple->position.vz = 0x2000;
    pRipple->rotation.vx = 0;
    pRipple->rotation.vy = 0;
    pRipple->rotation.vz = 0;
    for (half = 0; half != 2; half++) {
        for (row = 0; row != BATTLE_SHATTER_ROWS; row++) {
            for (col = 0; col != BATTLE_SHATTER_COLS; col++) {
                pPiece = &pRipple->pieces[half][row][col];
                if (half == 0) {
                    pVertices = g_BattleEffectRippleUpperVertices;
                } else {
                    pVertices = g_BattleEffectRippleLowerVertices;
                }
                for (i = 0; i != 3; i++) {
                    copyVector(&pPiece->vertices[i], &pVertices[i]);
                    if (half == 0) {
                        pPiece->vertices[i].vx += (col * BATTLE_SHATTER_TILE_SIZE - BATTLE_START_CENTRE_X +
                                                    BATTLE_START_RIPPLE_UPPER_CENTRE) * 16;
                        pPiece->vertices[i].vy += (row * BATTLE_SHATTER_TILE_SIZE - BATTLE_START_CENTRE_Y +
                                                    BATTLE_START_RIPPLE_UPPER_CENTRE) * 16;
                    } else {
                        pPiece->vertices[i].vx += (col * BATTLE_SHATTER_TILE_SIZE - BATTLE_START_CENTRE_X +
                                                    BATTLE_START_RIPPLE_LOWER_CENTRE) * 16;
                        pPiece->vertices[i].vy += (row * BATTLE_SHATTER_TILE_SIZE - BATTLE_START_CENTRE_Y +
                                                    BATTLE_START_RIPPLE_LOWER_CENTRE) * 16;
                    }
                    copyVector(&corner, &pPiece->vertices[i]);
                    Square0(&corner, &corner);
                    if (g_BattleEffectRippleUseCosine != 0) {
                        pPiece->phases[i] = SquareRoot0(corner.vx + corner.vy) * 2;
                    } else {
                        pPiece->phases[i] = SquareRoot0(corner.vx + corner.vy) * 3 / 5;
                    }
                }
                for (i = 0; i != 2; i++) {
                    s32 texX = col * BATTLE_SHATTER_TILE_SIZE;
                    s32 texY = row * BATTLE_SHATTER_TILE_SIZE;

                    u = texX & 0x3F;
                    v = texY;
                    pPoly = &pPiece->polys[i];
                    SetPolyGT3(pPoly);
                    SetShadeTex(pPoly, 0);
                    setRGB0(pPoly, 0x80, 0x80, 0x80);
                    setRGB1(pPoly, 0x80, 0x80, 0x80);
                    setRGB2(pPoly, 0x80, 0x80, 0x80);
                    setSemiTrans(pPoly, 1);
                    pPoly->tpage = GetTPage(2, 0, texX + BATTLE_TRANSITION_VRAM_X, BATTLE_TRANSITION_VRAM_Y);
                    if (half == 0) {
                        setUV3(pPoly, u, v, u + BATTLE_SHATTER_TILE_SIZE, v, u, v + BATTLE_SHATTER_TILE_SIZE);
                    } else {
                        setUV3(pPoly, u + BATTLE_SHATTER_TILE_SIZE, v, u + BATTLE_SHATTER_TILE_SIZE,
                               v + BATTLE_SHATTER_TILE_SIZE, u, v + BATTLE_SHATTER_TILE_SIZE);
                    }
                }
            }
        }
    }
    return pRipple;
}

void BattleEffectRunRippleOnHeapStack(void) {
    u8 *pStack = HeapAlloc(0x2000, 0);

    SetTempStack(pStack + 0x1F00);
    BattleEffectRunRippleTransition();
    ResetTempStack();
    HeapFree(pStack);
}

void BattleEffectRunRippleTransition(void) {
    CVECTOR color;
    u_long *pTextures[3]; // by actor slot; slot 0 is left alone
    RECT rect;
    BattleStartRipple *pRipple;
    POLY_F4 *pPoly;
    u16 *pImage;
    u16 *pPixel;
    s32 frames;
    u8 isbg;
    s32 i;

    frames = 164;
    pTextures[1] = HeapAlloc(0x8000, 1);
    pTextures[2] = HeapAlloc(0x8000, 1);
    rect.w = 0x40;
    rect.h = 0x100;
    rect.x = g_BattleActorSlotTexturePos[1].x;
    rect.y = g_BattleActorSlotTexturePos[1].y;
    StoreImage(&rect, pTextures[1]);
    rect.w = 0x40;
    rect.h = 0x100;
    rect.x = g_BattleActorSlotTexturePos[2].x;
    rect.y = g_BattleActorSlotTexturePos[2].y;
    StoreImage(&rect, pTextures[2]);
    DrawSync(0);
    pImage = HeapAlloc(0x30000, 1);
    pPixel = pImage;
    rect.x = 0;
    rect.y = 0;
    rect.w = BATTLE_DISP_WIDTH;
    rect.h = BATTLE_DISP_HEIGHT;
    StoreImage(&rect, (u_long *)pImage);
    DrawSync(0);
    for (i = 0; i != 0x14000; i++) {
        *pPixel++ |= 0x8000;
    }
    rect.x = BATTLE_TRANSITION_VRAM_X;
    rect.y = BATTLE_TRANSITION_VRAM_Y;
    rect.w = BATTLE_DISP_WIDTH;
    rect.h = BATTLE_DISP_HEIGHT;
    LoadImage(&rect, (u_long *)pImage);
    DrawSync(0);
    HeapFree(pImage);

    BATTLE_FLIP_FRAME_BUFFER();
    color.r = g_BattleStateWork.buffers[1].drawEnv.r0;
    color.g = g_BattleStateWork.buffers[1].drawEnv.g0;
    color.b = g_BattleStateWork.buffers[1].drawEnv.b0;
    isbg = g_BattleStateWork.buffers[0].drawEnv.isbg;
    g_BattleStateWork.bufferIndex = 0;
    g_BattleStateWork.pBuffer = &g_BattleStateWork.buffers[0];
    g_BattleStateWork.buffers[0].drawEnv.isbg = 0;
    g_BattleStateWork.buffers[1].drawEnv.isbg = 0;
    g_BattleStateWork.buffers[0].drawEnv.r0 = 0;
    g_BattleStateWork.buffers[1].drawEnv.r0 = 0;
    g_BattleStateWork.buffers[0].drawEnv.g0 = 0;
    g_BattleStateWork.buffers[1].drawEnv.g0 = 0;
    g_BattleStateWork.buffers[0].drawEnv.b0 = 0;
    g_BattleStateWork.buffers[1].drawEnv.b0 = 0;
    pRipple = BattleEffectAllocRipple();

    while (frames != 0) {
        if (frames > 0) {
            frames--;
        }
        g_BattleStateWork.buffers[g_BattleStateWork.bufferIndex].drawEnv.r0 = SpriteColorAddClamp(
            g_BattleStateWork.buffers[g_BattleStateWork.bufferIndex].drawEnv.r0, -0xC);
        g_BattleStateWork.buffers[g_BattleStateWork.bufferIndex].drawEnv.g0 = SpriteColorAddClamp(
            g_BattleStateWork.buffers[g_BattleStateWork.bufferIndex].drawEnv.g0, -0xC);
        g_BattleStateWork.buffers[g_BattleStateWork.bufferIndex].drawEnv.b0 = SpriteColorAddClamp(
            g_BattleStateWork.buffers[g_BattleStateWork.bufferIndex].drawEnv.b0, -0xC);
        BATTLE_FLIP_FRAME_BUFFER();
        g_BattleStateWork.bufferIndex = 1 - g_BattleStateWork.bufferIndex;
        g_BattleEffectRippleOT = g_BattleStateWork.pOt;
        DrawSync(0);
        VSync(2);
        BattleEffectUpdateRipple(&pRipple->timerEntry);
        BattleEffectDrawRipple(&pRipple->timerEntry);
        PutDispEnv(&g_BattleStateWork.pBuffer->dispEnv);
        PutDrawEnv(&g_BattleStateWork.pBuffer->drawEnv);
        DrawOTag(&g_BattleStateWork.pBuffer->ot[BATTLE_OT_TAG_COUNT - 1]);
    }
    DrawSync(0);
    VSync(2);
    ClearOTagR(g_BattleStateWork.pOt, BATTLE_OT_TAG_COUNT);
    DrawSync(0);
    VSync(2);
    rect.w = 0x40;
    rect.h = 0x100;
    rect.x = g_BattleActorSlotTexturePos[1].x;
    rect.y = g_BattleActorSlotTexturePos[1].y;
    LoadImage(&rect, pTextures[1]);
    rect.w = 0x40;
    rect.h = 0x100;
    rect.x = g_BattleActorSlotTexturePos[2].x;
    rect.y = g_BattleActorSlotTexturePos[2].y;
    LoadImage(&rect, pTextures[2]);
    HeapFree(pTextures[1]);
    HeapFree(pTextures[2]);
    DrawSync(0);
    rect.x = 0;
    rect.y = 0;
    rect.w = BATTLE_DISP_WIDTH;
    rect.h = BATTLE_DISP_HEIGHT * 2;
    ClearImage(&rect, 0, 0, 0);
    DrawSync(0);
    VSync(2);
    pPoly = (POLY_F4 *)g_GfxCurWorkBuffer;
    g_GfxCurWorkBuffer = (void *)(pPoly + 1);
    SetPolyF4(pPoly);
    setRGB0(pPoly, 0, 0, 0);
    setXY4(pPoly, 0, 0, BATTLE_DISP_WIDTH, 0, 0, 240, BATTLE_DISP_WIDTH, 240);
    AddPrim(&g_BattleStateWork.pOt[BATTLE_OT_TAG_COUNT - 2], pPoly);
    g_BattleStateWork.buffers[0].drawEnv.isbg = g_BattleStateWork.buffers[1].drawEnv.isbg = isbg;
    g_BattleStateWork.buffers[0].drawEnv.r0 = g_BattleStateWork.buffers[1].drawEnv.r0 = color.r;
    g_BattleStateWork.buffers[0].drawEnv.g0 = g_BattleStateWork.buffers[1].drawEnv.g0 = color.g;
    g_BattleStateWork.buffers[0].drawEnv.b0 = g_BattleStateWork.buffers[1].drawEnv.b0 = color.b;
    BattleEffectFreeRipple(pRipple);
}
