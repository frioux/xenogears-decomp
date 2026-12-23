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

#define BATTLE_FLIP_FRAME_BUFFER()                                                            \
    g_BattleStateWork.pBuffer = g_BattleStateWork.pBuffer == &g_BattleStateWork.buffers[0] \
                                     ? &g_BattleStateWork.buffers[1]                         \
                                     : &g_BattleStateWork.buffers[0];                        \
    g_BattleStateWork.pOt = g_BattleStateWork.pBuffer->ot;                                  \
    ClearOTagR(g_BattleStateWork.pBuffer->ot, BATTLE_OT_TAG_COUNT)

extern u8 g_BattleStartRippleUseCosine;
extern SVECTOR g_BattleStartRippleUpperVertices[3];
extern SVECTOR g_BattleStartRippleLowerVertices[3];
extern u_long *g_BattleStartRippleOT;

extern void func_801E5840(u8 fileIndex);

void func_801E8A64(WorkListEntry *pTask);
BattleStartRipple *func_801E8DF0(BattleStartRipple *pRipple);

void BattleStartUpdateRipple(WorkListEntry *pTask) {
    BattleStartRipple *pRipple;
    SVECTOR vel;
    s32 i;
    s32 j;
    s32 k;

    pRipple = pTask->pData;
    if (g_BattleStartRippleUseCosine != 0) {
        pRipple->speed++;
        pRipple->angle += 0xA0;
        pRipple->frameCount++;
        pRipple->position.vz -= 0x3C;
        if (pRipple->frameCount >= 0x43) {
            pRipple->brightness -= 0x18;
        } else {
            pRipple->amplitude += 0x80;
        }
    } else {
        pRipple->speed += 0xA;
        pRipple->amplitude += 0x600;
        pRipple->frameCount++;
        pRipple->position.vz -= pRipple->speed;
        if (pRipple->frameCount >= 0x19) {
            pRipple->brightness -= 0x14;
        }
    }
    for (i = 0; i != 2; i++) {
        for (j = 0; j != BATTLE_SHATTER_ROWS; j++) {
            for (k = 0; k != BATTLE_SHATTER_COLS; k++) {
            }
        }
    }
}

// Parked at 96.3% (748 B ours 187 insns vs retail 185). Residual: retail keeps amplitude in s1 and
// pPoly in s0 (ours swapped), and reuses the product register for both the /0x4000 and the >>19
// without an extra mflo. Tried: amplitude local per branch/before the if, shared variables, /32 and
// >>5 spellings.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle_start/nonmatchings/main/misc5", func_801E8A64);
#else
void func_801E8A64(WorkListEntry *pTask) {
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
    s32 i;
    s32 j;
    s32 k;
    s32 n;
    s32 z;
    s32 amplitude;
    SVECTOR *pVertex;

    pRipple = pTask->pData;
    ReadGeomOffset(geomOffset, geomOffset + 1);
    screen = ReadGeomScreen();
    SetGeomOffset(160, 112);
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
                    if (g_BattleStartRippleUseCosine != 0) {
                        amplitude = pRipple->amplitude;
                        wave = rcos(pRipple->angle + pPiece->phases[n]) * amplitude;
                    } else {
                        amplitude = pRipple->amplitude;
                        wave = rsin(pRipple->angle + pPiece->phases[n]) * amplitude;
                    }
                    pVertex[n].vz = wave / 0x4000;
                    shade = pRipple->brightness + (wave / 0x4000 >> 5);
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
                                        (long *)&pPoly->x0, (long *)&pPoly->x1, (long *)&pPoly->x2, &depth, &flag) >> 6;
                if (!(flag & 0x8000)) {
                    AddPrim(g_BattleStartRippleOT + otIndex, pPoly);
                }
            }
        }
    }
    SetGeomOffset(geomOffset[0], geomOffset[1]);
    SetGeomScreen(screen);
}
#endif

void BattleStartFreeRipple(void *p) {
    DrawSync(0);
    HeapFree(p);
}

void BattleStartDestroyRippleTask(BattleStartRipple *pTask) {
    WorkListRemoveTask(&pTask->workEntry);
    TimerWorkListRemoveTask(&pTask->timerEntry);
    GfxQueueSpriteTileData(pTask);
}

BattleStartRipple *BattleStartAllocRipple(void) {
    BattleStartRipple *pRipple = HeapAlloc(sizeof(BattleStartRipple), 1);

    pRipple->timerEntry.pData = pRipple;
    pRipple->workEntry.pData = pRipple;
    return func_801E8DF0(pRipple);
}

// Parked at 93.6% (253 insns vs retail 254). Residual: retail strength-reduces the phases pointer,
// hoists (v - 0x65) << 4 into the vertex loop preheader and keeps a copy of the first x giv; ours
// keeps v reduced and indexes phases by i. The sister BattleStartInitTileFade matched with x/y
// centre variables; the same spellings here did not.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle_start/nonmatchings/main/misc5", func_801E8DF0);
#else
BattleStartRipple *func_801E8DF0(BattleStartRipple *pRipple) {
    VECTOR corner;
    BattleStartRipplePiece *pPiece;
    POLY_GT3 *pPoly;
    SVECTOR *pVertices;
    s32 dist;
    s32 row;
    s32 half;
    s32 col;
    s32 i;
    s32 u;
    s32 v;

    if (g_BattleStartRippleUseCosine != 0) {
        pRipple->frameCount = 0;
        pRipple->amplitude = 0x400;
        pRipple->brightness = 0x80;
        pRipple->speed = 0x40;
        pRipple->angle = 0x700;
    } else {
        pRipple->brightness = 0x80;
        pRipple->frameCount = 0;
        pRipple->amplitude = 0;
        pRipple->speed = 0x40;
        pRipple->angle = 0;
    }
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
                v = row * BATTLE_SHATTER_TILE_SIZE;
                pPiece = &pRipple->pieces[half][row][col];
                if (half == 0) {
                    pVertices = g_BattleStartRippleUpperVertices;
                } else {
                    pVertices = g_BattleStartRippleLowerVertices;
                }
                for (i = 0; i != 3; i++) {
                    copyVector(&pPiece->vertices[i], &pVertices[i]);
                    if (half == 0) {
                        pPiece->vertices[i].vx += (col * BATTLE_SHATTER_TILE_SIZE - 0x9B) << 4;
                        pPiece->vertices[i].vy += (v - 0x6B) << 4;
                    } else {
                        pPiece->vertices[i].vx += (col * BATTLE_SHATTER_TILE_SIZE - 0x95) << 4;
                        pPiece->vertices[i].vy += (v - 0x65) << 4;
                    }
                    copyVector(&corner, &pPiece->vertices[i]);
                    Square0(&corner, &corner);
                    if (g_BattleStartRippleUseCosine != 0) {
                        dist = SquareRoot0(corner.vx + corner.vy);
                        dist *= 2;
                    } else {
                        dist = SquareRoot0(corner.vx + corner.vy);
                        dist = dist * 3 / 5;
                    }
                    pPiece->phases[i] = dist;
                }
                for (i = 0; i != 2; i++) {
                    s32 texX = col * BATTLE_SHATTER_TILE_SIZE;

                    u = texX & 0x3F;
                    pPoly = &pPiece->polys[i];
                    SetPolyGT3(pPoly);
                    SetShadeTex(pPoly, 0);
                    setRGB0(pPoly, 0x80, 0x80, 0x80);
                    setRGB1(pPoly, 0x80, 0x80, 0x80);
                    setRGB2(pPoly, 0x80, 0x80, 0x80);
                    setSemiTrans(pPoly, 1);
                    pPoly->tpage = GetTPage(2, 0, texX + 0x2C0, 0x100);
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
#endif

void BattleStartRunRippleTransition(void) {
    RECT rect;
    BattleStartRipple *pRipple;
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
    pRipple = BattleStartAllocRipple();

    while (minFrames != 0 || loadStep != 5) {
        if (minFrames > 0) {
            minFrames--;
        }
        BATTLE_FLIP_FRAME_BUFFER();
        g_BattleStateWork.bufferIndex = 1 - g_BattleStateWork.bufferIndex;
        g_BattleStartRippleOT = g_BattleStateWork.pOt;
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
        g_BattleStateWork.buffers[g_BattleStateWork.bufferIndex].drawEnv.r0 = SpriteColorAddClamp(
            g_BattleStateWork.buffers[g_BattleStateWork.bufferIndex].drawEnv.r0, -0xC);
        g_BattleStateWork.buffers[g_BattleStateWork.bufferIndex].drawEnv.g0 = SpriteColorAddClamp(
            g_BattleStateWork.buffers[g_BattleStateWork.bufferIndex].drawEnv.g0, -0xC);
        g_BattleStateWork.buffers[g_BattleStateWork.bufferIndex].drawEnv.b0 = SpriteColorAddClamp(
            g_BattleStateWork.buffers[g_BattleStateWork.bufferIndex].drawEnv.b0, -0xC);
        SetTempStack(SCRATCH_STACK_TOP);
        BattleStartUpdateRipple(&pRipple->timerEntry);
        func_801E8A64(&pRipple->timerEntry);
        ResetTempStack();
        DrawSync(0);
        Vsync(2);
        PutDispEnv(&g_BattleStateWork.pBuffer->dispEnv);
        PutDrawEnv(&g_BattleStateWork.pBuffer->drawEnv);
        DrawOTag(&g_BattleStateWork.pBuffer->ot[BATTLE_OT_TAG_COUNT - 1]);
    }
    BattleStartFreeRipple(pRipple);
    SetDispMask(0);
    ArchiveCdDataSync(0);
    func_801E5840(3);
}

void BattleStartRunCosineRippleTransition(void) {
    g_BattleStartRippleUseCosine = 1;
    BattleStartRunRippleTransition();
}
