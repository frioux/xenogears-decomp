#include "common.h"
#include "field/actor.h"
#include "system/memory.h"
#include "psyq/libgpu.h"
#include "battle/sprite.h"
#include "battle/state.h"
#include "system/archive.h"
#include "system/temp_stack.h"

// The battle's display region; the second of the two frame buffers starts one height down.
#define BATTLE_DISP_WIDTH 320
#define BATTLE_DISP_HEIGHT 224

// The per-battle actor table is 11 slots; the first three are not part of the
// group BattleInitFrameRenderState counts.
#define BATTLE_FIRST_ACTOR_SLOT 3

// The fade this function starts is 40 frames long, and it then waits that many.
#define BATTLE_FADE_FRAME_COUNT 40


extern int ArchiveDataSync(void);
extern u8 D_800D2FDC;
extern u16 g_BattleStageFileIndex; // stage file index the next stage load uses; BattleLoadStageActor clears it
extern u8 g_BattleStageLoadQueued;  // set once the stage's archive reads are queued; BattleRequestStageLoad clears it
extern SpriteData *g_BattleActingSprite;
extern s32 g_NumFlaggedTimerWorkListEntries;
extern void *g_BattleActorArchiveBuffer;
extern void BattleRunFrame(void);
extern void SpritePlayAnimation(void *, s32);
extern void SpriteSetCallback(void *, void *);
extern void ArchiveStopTransfer(s32);

/* The work-list entry a task block starts with: how WorkListEntry of
   include/system/animation.h lays out, repeated here, that header holding tentative
   definitions of main-exe globals an overlay unit cannot include. */
typedef struct {
    /* 0x00 */ void *pData; // the block the entry is added for (WorkListsAddTasks passes it)
    /* 0x04 */ void *unk4;
    /* 0x08 */ void *onTriggerCallback;
    /* 0x0C */ void *onFreeCallback;
    /* 0x10 */ u32 taskId; // taken from work_list.c's counter on every add
    /* 0x14 */ u32 unk14;
    /* 0x18 */ void *pNext;
} BattleTimerEntry; // Size: 0x1C

// One spawned effect sprite of the block BattleInitScreenShatter fills, the layout of misc28's
// BattleShatterPiece: its rotation and spin, the 16.16 position the matrix pass measures, the
// two textures it draws (POLY_FT3s of the same tile), and the matrix-transformed
// velocity ApplyMatrixLV leaves at 0x68.
typedef struct {
    /* 0x00 */ s16 rotX;
    /* 0x02 */ s16 rotY;
    /* 0x04 */ s16 rotZ;
    /* 0x06 */ s16 pad6;
    /* 0x08 */ s16 rotStepX;
    /* 0x0A */ s16 rotStepY;
    /* 0x0C */ s16 rotStepZ;
    /* 0x0E */ s16 padE;
    /* 0x10 */ s32 posX; // 16.16 position Square0 measures and ratan2 aims from
    /* 0x14 */ s32 posY;
    /* 0x18 */ s32 posZ;
    /* 0x1C */ s32 pad1C; // the 4th word of the VECTOR at posX
    /* 0x20 */ s32 pad20;
    /* 0x24 */ POLY_FT3 polys[2];
    /* 0x64 */ s32 timer; // frames before the record starts to move
    /* 0x68 */ s32 velocity[4];
    /* 0x78 */ s32 gravity;
} BattleShatterPiece; // Size: 0x7C

// The effect sprites tile a 320x224 picture with 16x16 squares, two triangles each.
#define BATTLE_SHATTER_TILE_SIZE 16
#define BATTLE_SHATTER_ROWS 14
#define BATTLE_SHATTER_COLS 20

/* The work buffer carved out at battle init: the timer and work list entries the
   task lists hang the block on (misc28's BattleCreateShatterTask removes both again),
   then the frame counter and pieces of misc28's BattleScreenShatter. */
typedef struct {
    /* 0x00000 */ BattleTimerEntry timerEntry; // the entry TimerWorkListRemoveTask takes
    /* 0x0001C */ BattleTimerEntry workEntry;  // the entry WorkListRemoveTask takes
    /* 0x00038 */ s32 frameCount;              // zeroed by BattleInitScreenShatter, raised once per update pass
    // misc28's BattleShatterPiece records: one per triangle, [upper left or lower right][row][column]
    /* 0x0003C */ BattleShatterPiece pieces[2][BATTLE_SHATTER_ROWS][BATTLE_SHATTER_COLS];
} BattleScreenShatter; // Size: 0x10F7C

void BattleAllocScreenShatter(void) {
    BattleScreenShatter *pWork = HeapAlloc(sizeof(BattleScreenShatter), 1);

    pWork->timerEntry.unk4 = pWork;
    pWork->workEntry.unk4 = pWork;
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
                pSprite->rotX = 0;
                pSprite->rotY = 0;
                pSprite->rotZ = 0;
                if (half == 0) {
                    pSprite->posX = (col * BATTLE_SHATTER_TILE_SIZE - 0x9B) << 5;
                    pSprite->posY = row * 0x200 - 0xD60;
                    pSprite->posZ = 0x4000;
                } else {
                    pSprite->posX = (col * BATTLE_SHATTER_TILE_SIZE - 0x95) << 5;
                    pSprite->posY = row * 0x200 - 0xCA0;
                    pSprite->posZ = 0x4000;
                }
                g_BattleShatterLaunchVelocity[2] = -0x1F40000;
                g_BattleShatterLaunchVelocity[2] += -(rand() % 1000) << 16;
                Square0((VECTOR *)&pSprite->posX, &squared);
                pSprite->timer = (radius / 32 - (dist = SquareRoot0(squared.vx + squared.vy))) / 0x800;
                pSprite->timer = dist / 0x400;
                angle = ratan2(pSprite->posY, pSprite->posX) + (rand() % 1024 + 0x600);
                dist = (dist << 11) / radius;
                dist += rand() % 64 - 0x20;
                angles.vx = 0;
                angles.vy = dist;
                angles.vz = angle;
                RotMatrixZYX(&angles, &matrix);
                ApplyMatrixLV(&matrix, (VECTOR *)g_BattleShatterLaunchVelocity, (VECTOR *)pSprite->velocity);
                pSprite->gravity = 0x70800 - ((rand() % 1600) << 8);
                pSprite->rotStepX = (rand() & 0xFF) - 0x7F;
                pSprite->rotStepY = (rand() & 0xFF) - 0x7F;
                pSprite->rotStepZ = (rand() & 0x1FF) - 0xFF;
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

extern u_long *g_BattleSavedGfxOT;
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
        BattleUpdateShatter(pWork);
        BattleDrawShatter(pWork);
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
