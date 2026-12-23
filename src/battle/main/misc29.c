#include "common.h"
#include "field/actor.h"
#include "system/memory.h"
#include "psyq/libgpu.h"
#include "battle/sprite.h"
#include "battle/state.h"
#include "system/archive.h"
#include "system/temp_stack.h"
#include "battle/tasks.h"
#include "battle/scene.h"

// The battle's display region; the second of the two frame buffers starts one height down.
#define BATTLE_DISP_WIDTH 320
#define BATTLE_DISP_HEIGHT 224

// The per-battle actor table is 11 slots; the first three are not part of the
// group BattleInitFrameRenderState counts.
#define BATTLE_FIRST_ACTOR_SLOT 3

// The fade this function starts is 40 frames long, and it then waits that many.
#define BATTLE_FADE_FRAME_COUNT 40

extern int ArchiveDataSync(void);
extern u16 g_BattleStageFileIndex; // stage file index the next stage load uses; BattleLoadStageActor clears it
extern u8 g_BattleStageLoadQueued;  // set once the stage's archive reads are queued; BattleRequestStageLoad clears it
extern SpriteData *g_BattleActingSprite;
extern s32 g_NumFlaggedTimerWorkListEntries;
extern void SpritePlayAnimation(void *, s32);
extern void SpriteSetCallback(void *, void *);
extern void ArchiveStopTransfer(s32);

void BattleAllocScreenShatter(void) {
    BattleScreenShatter *pWork = HeapAlloc(sizeof(BattleScreenShatter), 1);

    pWork->timerEntry.pData = pWork;
    pWork->workEntry.pData = pWork;
    BattleInitScreenShatter(pWork);
}
extern s32 g_BattleShatterLaunchVelocity[3]; // the offset ApplyMatrixLV rotates, its z jittered per sprite

BattleScreenShatter *BattleInitScreenShatter(BattleScreenShatter *pWork) {
    VECTOR squared;
    SVECTOR angles;
    MATRIX matrix;
    BattleShatterPiece *pSprite;
    POLY_FT3 *pPoly;
    s32 radius;
    s32 row;
    s32 half;
    s32 v;
    s32 vNext;
    s32 dist;
    s32 angle;
    s32 col;
    s32 i;
    s32 u;
    s32 uNext;

    pWork->frameCount = 0;
    radius = SquareRoot0(0x9500) << 10;
    for (half = 0; half != 2; half++) {
        for (row = 0; row != BATTLE_SHATTER_ROWS; row++) {
            v = row * BATTLE_SHATTER_TILE_SIZE;
            for (col = 0; col != BATTLE_SHATTER_COLS; col++) {
                pSprite = &pWork->pieces[half][row][col];
                pSprite->rot.vx = 0;
                pSprite->rot.vy = 0;
                pSprite->rot.vz = 0;
                if (half == 0) {
                    pSprite->pos.vx = (col * BATTLE_SHATTER_TILE_SIZE - 0x9B) << 5;
                    pSprite->pos.vy = row * 0x200 - 0xD60;
                    pSprite->pos.vz = 0x4000;
                } else {
                    pSprite->pos.vx = (col * BATTLE_SHATTER_TILE_SIZE - 0x95) << 5;
                    pSprite->pos.vy = row * 0x200 - 0xCA0;
                    pSprite->pos.vz = 0x4000;
                }
                g_BattleShatterLaunchVelocity[2] = -0x1F40000;
                g_BattleShatterLaunchVelocity[2] += -(rand() % 1000) << 16;
                Square0(&pSprite->pos, &squared);
                pSprite->timer = (radius / 32 - (dist = SquareRoot0(squared.vx + squared.vy))) / 0x800;
                pSprite->timer = dist / 0x400;
                angle = ratan2(pSprite->pos.vy, pSprite->pos.vx) + (rand() % 1024 + 0x600);
                dist = (dist << 11) / radius;
                dist += rand() % 64 - 0x20;
                angles.vx = 0;
                angles.vy = dist;
                angles.vz = angle;
                RotMatrixZYX(&angles, &matrix);
                ApplyMatrixLV(&matrix, (VECTOR *)g_BattleShatterLaunchVelocity, &pSprite->velocity);
                pSprite->gravity = 0x70800 - ((rand() % 1600) << 8);
                pSprite->rotStep.vx = (rand() & 0xFF) - 0x7F;
                pSprite->rotStep.vy = (rand() & 0xFF) - 0x7F;
                pSprite->rotStep.vz = (rand() & 0x1FF) - 0xFF;
                for (i = 0; i != 2; i++) {
                    s32 texX = col * BATTLE_SHATTER_TILE_SIZE;

                    u = texX & 0x3F;
                    uNext = u + BATTLE_SHATTER_TILE_SIZE;
                    vNext = v + BATTLE_SHATTER_TILE_SIZE;
                    pPoly = &pSprite->polys[i];
                    SetPolyFT3(pPoly);
                    SetShadeTex(pPoly, 0);
                    setRGB0(pPoly, 0xFF, 0xFF, 0xFF);
                    setSemiTrans(pPoly, 0);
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

#define BATTLE_FLIP_FRAME_BUFFER()                                                            \
    g_BattleStateWork.pBuffer = g_BattleStateWork.pBuffer == &g_BattleStateWork.buffers[0] \
                                     ? &g_BattleStateWork.buffers[1]                         \
                                     : &g_BattleStateWork.buffers[0];                        \
    g_BattleStateWork.pOt = g_BattleStateWork.pBuffer->ot;                                  \
    ClearOTagR(g_BattleStateWork.pBuffer->ot, BATTLE_OT_TAG_COUNT)

extern void func_801E5840(u8 fileIndex);

void BattleRunScreenShatterTransition(void) {
    RECT rect;
    BattleScreenShatter *pWork;
    u16 *pImage;
    u16 *pPixel;
    s32 minFrames;
    s32 loadStep;
    s32 fileIndex;
    s32 i;

    minFrames = 0x56;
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
    g_BattleStateWork.buffers[0].drawEnv.r0 = 0xFF;
    g_BattleStateWork.buffers[1].drawEnv.r0 = 0xFF;
    g_BattleStateWork.buffers[0].drawEnv.g0 = 0xFF;
    g_BattleStateWork.buffers[1].drawEnv.g0 = 0xFF;
    g_BattleStateWork.buffers[0].drawEnv.b0 = 0xFF;
    g_BattleStateWork.buffers[1].drawEnv.b0 = 0xFF;
    pWork = ((BattleScreenShatter *(*)(void))BattleAllocScreenShatter)();

    while (minFrames != 0 || loadStep != 5) {
        if (minFrames > 0) {
            minFrames--;
        }
        BATTLE_FLIP_FRAME_BUFFER();
        g_BattleStateWork.bufferIndex = 1 - g_BattleStateWork.bufferIndex;
        g_BattleSavedGfxOT = g_BattleStateWork.pOt;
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
        BattleUpdateShatter(&pWork->timerEntry);
        BattleDrawShatter(&pWork->timerEntry);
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
    BattleDrawSyncAndFree(pWork);
    SetDispMask(0);
    ArchiveCdDataSync(0);
    func_801E5840(3);
}
