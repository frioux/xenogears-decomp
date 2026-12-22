#include "common.h"
#include "field/actor.h"
#include "system/memory.h"
#include "psyq/libgpu.h"
#include "system/archive.h"
#include "system/temp_stack.h"

/*
 * This unit's retail object materialises absolute symbol addresses into allocated
 * registers (lui $v0 / $v1 / $s0 ...) for every access, and it was assembled with
 * li left unexpanded (the XenoBattleTail preset's --dont-expand-li). At -G8 our
 * assembler expands a one-shot absolute store's address through $at; at -G0 gcc
 * splits it itself, which is what retail does: BattleClearFlagD2FDC, BattleSetSpriteTemplate and
 * BattleFreeActorArchiveAndSoundSeds are 100.00% under gcc 2.7.2-cdk -G0 and 45/45/81.63% at -G8.
 */

// The battle's display region; the second of the two frame buffers starts one height down.
#define BATTLE_DISP_WIDTH 320
#define BATTLE_DISP_HEIGHT 224

// The per-battle actor table is 11 slots; the first three are not part of the
// group BattleInitFrameRenderState counts.
#define BATTLE_ACTOR_SLOT_COUNT 11
#define BATTLE_FIRST_ACTOR_SLOT 3

// Offset of the render/pad state inside the work block g_BattleStateWork starts.
#define BATTLE_RENDER_STATE_OFFSET 0x8000

// The fade this function starts is 40 frames long, and it then waits that many.
#define BATTLE_FADE_FRAME_COUNT 40

// Ordering-table tags per frame buffer: the 0x1000-lentry tag list at frame + 0x70.
#define BATTLE_OT_TAG_COUNT 0x1000

extern int ArchiveDataSync(void);
extern u8 D_800D2FDC;
extern u16 g_BattleStageFileIndex; // stage file index the next stage load uses; BattleLoadStageActor clears it
extern u8 g_BattleStageLoadQueued;  // set once the stage's archive reads are queued; BattleRequestStageLoad clears it
extern SpriteData *D_800C3E1C;
extern s32 g_NumFlaggedTimerWorkListEntries;
extern DISPENV D_800C4A7C;
extern void *g_BattleActorArchiveBuffer;
extern void func_800BE790(void);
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

// One spawned effect sprite of the block func_800B7424 fills: the two textures it
// draws (POLY_FT3s of the same tile), the 16.16 position the matrix pass measures,
// and the matrix-transformed offset ApplyMatrixLV leaves at 0x68.
typedef struct {
    /* 0x00 */ s16 x;
    /* 0x02 */ s16 y;
    /* 0x04 */ s16 z;
    /* 0x06 */ s16 unk6;
    /* 0x08 */ s16 unk8; // the random tint offsets added to the flat colour
    /* 0x0A */ s16 unkA;
    /* 0x0C */ s16 unkC;
    /* 0x0E */ s16 unkE;
    /* 0x10 */ s32 unk10; // 16.16 position Square0 measures and ratan2 aims from
    /* 0x14 */ s32 unk14;
    /* 0x18 */ s32 unk18;
    /* 0x1C */ s32 unk1C;
    /* 0x20 */ s32 unk20;
    /* 0x24 */ POLY_FT3 polys[2];
    /* 0x64 */ s32 unk64;
    /* 0x68 */ s32 unk68[4];
    /* 0x78 */ s32 unk78;
} BattleEffectSprite; // Size: 0x7C

// The effect sprites tile a 320x224 picture with 16x16 squares, two triangles each.
#define BATTLE_EFFECT_TILE_SIZE 16
#define BATTLE_EFFECT_ROWS 14
#define BATTLE_EFFECT_COLS 20

/* The work buffer carved out at battle init: the timer and work list entries the
   task lists hang the block on (misc28's BattleCreateWorkTask removes both again),
   then the frame counter and effect records of misc28's BattleEffectTable. */
typedef struct {
    /* 0x00000 */ BattleTimerEntry timerEntry; // the entry TimerWorkListRemoveTask takes
    /* 0x0001C */ BattleTimerEntry workEntry;  // the entry WorkListRemoveTask takes
    /* 0x00038 */ s32 frameCount;              // zeroed by func_800B7424, raised once per update pass
    // misc28's BattleEffect records: one per triangle, [upper left or lower right][row][column]
    /* 0x0003C */ BattleEffectSprite effects[2][BATTLE_EFFECT_ROWS][BATTLE_EFFECT_COLS];
} BattleWorkBuffer; // Size: 0x10F7C

void BattleAllocWorkBuffer(void) {
    BattleWorkBuffer *pWork = HeapAlloc(sizeof(BattleWorkBuffer), 1);

    pWork->timerEntry.unk4 = pWork;
    pWork->workEntry.unk4 = pWork;
    func_800B7424(pWork);
}
extern s32 g_BattleEffectSparkOffset[3]; // the offset ApplyMatrixLV rotates, its z jittered per sprite

BattleWorkBuffer *func_800B7424(BattleWorkBuffer *pWork) {
    VECTOR vec;
    SVECTOR angles;
    MATRIX matrix;
    BattleEffectSprite *pSprite;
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
        for (row = 0; row != BATTLE_EFFECT_ROWS; row++) {
            v = row * BATTLE_EFFECT_TILE_SIZE;
            for (col = 0; col != BATTLE_EFFECT_COLS; col++) {
                pSprite = &pWork->effects[half][row][col];
                pSprite->x = 0;
                pSprite->y = 0;
                pSprite->z = 0;
                if (half == 0) {
                    pSprite->unk10 = (col * BATTLE_EFFECT_TILE_SIZE - 0x9B) << 5;
                    pSprite->unk14 = row * 0x200 - 0xD60;
                    pSprite->unk18 = 0x4000;
                } else {
                    pSprite->unk10 = (col * BATTLE_EFFECT_TILE_SIZE - 0x95) << 5;
                    pSprite->unk14 = row * 0x200 - 0xCA0;
                    pSprite->unk18 = 0x4000;
                }
                g_BattleEffectSparkOffset[2] = -0x1F40000;
                g_BattleEffectSparkOffset[2] += -(rand() % 1000) << 16;
                Square0((VECTOR *)&pSprite->unk10, &vec);
                pSprite->unk64 = (radius / 32 - (dist = SquareRoot0(vec.vx + vec.vy))) / 0x800;
                pSprite->unk64 = dist / 0x400;
                angle = ratan2(pSprite->unk14, pSprite->unk10) + (rand() % 1024 + 0x600);
                dist = (dist << 11) / radius;
                dist += rand() % 64 - 0x20;
                angles.vx = 0;
                angles.vy = dist;
                angles.vz = angle;
                RotMatrixZYX(&angles, &matrix);
                ApplyMatrixLV(&matrix, (VECTOR *)g_BattleEffectSparkOffset, (VECTOR *)pSprite->unk68);
                pSprite->unk78 = 0x70800 - ((rand() % 1600) << 8);
                pSprite->unk8 = (rand() & 0xFF) - 0x7F;
                pSprite->unkA = (rand() & 0xFF) - 0x7F;
                pSprite->unkC = (rand() & 0x1FF) - 0xFF;
                for (i = 0; i != 2; i++) {
                    s32 texX = col * BATTLE_EFFECT_TILE_SIZE;

                    u = texX & 0x3F;
                    uNext = u + BATTLE_EFFECT_TILE_SIZE;
                    vNext = v + BATTLE_EFFECT_TILE_SIZE;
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

typedef struct {
    /* 0x00 */ DRAWENV drawEnv;
    /* 0x5C */ DISPENV dispEnv;
    /* 0x70 */ u_long ot[BATTLE_OT_TAG_COUNT];
} BattleFrameBuffer; // Size: 0x4070

/* One 0x1C-byte slot of the battle actor table at g_BattleStateWork. */
typedef struct {
    /* 0x00 */ u8 unk0[0x6];
    /* 0x06 */ u8 unk6;
    /* 0x07 */ u8 flags; // only masked and tested: bit 7 by BattleActorSlotHasFlag80, 0 means idle
    /* 0x08 */ u8 inUse; // set to 1 when the slot is claimed; every reader tests it against 0
    /* 0x09 */ u8 unk9[0x5];
    /* 0x0E */ u16 x;
    /* 0x10 */ u16 z;
    /* 0x12 */ u8 unk12[0xA];
} BattleActorSlot; // Size: 0x1C

// The battle state block that starts at g_BattleStateWork: the two frame buffers and the state
// that flips between them (battle/main/misc13 and misc30 have views of its other members).
typedef struct {
    /* 0x0000 */ BattleActorSlot slots[BATTLE_ACTOR_SLOT_COUNT];
    /* 0x0134 */ u8 unk134[0xA3C];
    /* 0x0B70 */ BattleFrameBuffer buffers[2];
    /* 0x8C50 */ BattleFrameBuffer *pBuffer; // the buffer being built
    /* 0x8C54 */ u_long *pOt;                // its ordering table
    /* 0x8C58 */ u8 unk8C58[0x2C];
    /* 0x8C84 */ s32 bufferIndex;
} BattleStateBlock;

extern BattleStateBlock g_BattleStateBlock __asm__("g_BattleStateWork");

#define BATTLE_FLIP_FRAME_BUFFER()                                                            \
    g_BattleStateBlock.pBuffer = g_BattleStateBlock.pBuffer == &g_BattleStateBlock.buffers[0] \
                                     ? &g_BattleStateBlock.buffers[1]                         \
                                     : &g_BattleStateBlock.buffers[0];                        \
    g_BattleStateBlock.pOt = g_BattleStateBlock.pBuffer->ot;                                  \
    ClearOTagR(g_BattleStateBlock.pBuffer->ot, BATTLE_OT_TAG_COUNT)

extern u_long *g_BattleSavedGfxOT;
extern void func_801E5840(u8 fileIndex);

void func_800B7870(void) {
    RECT rect;
    BattleWorkBuffer *pWork;
    u16 *pImage;
    u16 *pPixel;
    s32 frames;
    s32 step;
    s32 file;
    s32 i;

    frames = 0x56;
    WorkListsReset();
    step = 1;
    file = 0;
    pImage = HeapAlloc(0x30000, step);
    pPixel = pImage;
    rect.x = 0;
    rect.y = 0;
    rect.w = 0x140;
    rect.h = 0xE0;
    StoreImage(&rect, (u_long *)pImage);
    DrawSync(file);
    for (i = file; i != 0x14000; i++) {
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
    g_BattleStateBlock.bufferIndex = 0;
    g_BattleStateBlock.pBuffer = &g_BattleStateBlock.buffers[0];
    g_BattleStateBlock.buffers[0].drawEnv.isbg = 1;
    g_BattleStateBlock.buffers[1].drawEnv.isbg = 1;
    g_BattleStateBlock.buffers[0].drawEnv.r0 = 0xFF;
    g_BattleStateBlock.buffers[1].drawEnv.r0 = 0xFF;
    g_BattleStateBlock.buffers[0].drawEnv.g0 = 0xFF;
    g_BattleStateBlock.buffers[1].drawEnv.g0 = 0xFF;
    g_BattleStateBlock.buffers[0].drawEnv.b0 = 0xFF;
    g_BattleStateBlock.buffers[1].drawEnv.b0 = 0xFF;
    pWork = ((BattleWorkBuffer *(*)(void))BattleAllocWorkBuffer)();

    while (frames != 0 || step != 5) {
        if (frames > 0) {
            frames--;
        }
        BATTLE_FLIP_FRAME_BUFFER();
        g_BattleStateBlock.bufferIndex = 1 - g_BattleStateBlock.bufferIndex;
        g_BattleSavedGfxOT = g_BattleStateBlock.pOt;
        if (ArchiveDataSync() == 0) {
            switch (step) {
            case 2:
                step++;
                ArchiveLoadStreamedFilePair();
                break;
            case 1:
            case 3:
            case 4:
                func_801E5840(file);
                file++;
                step++;
                break;
            case 0:
                break;
            }
        }
        GameCheckAndHandleSoftReset();
        SetTempStack(SCRATCH_STACK_TOP);
        BattleUpdateEffectTable(pWork);
        BattleDrawEffectTable(pWork);
        ResetTempStack();
        DrawSync(0);
        Vsync(2);
        g_BattleStateBlock.buffers[g_BattleStateBlock.bufferIndex].drawEnv.r0 = SpriteColorAddClamp(
            g_BattleStateBlock.buffers[g_BattleStateBlock.bufferIndex].drawEnv.r0, -0xC);
        g_BattleStateBlock.buffers[g_BattleStateBlock.bufferIndex].drawEnv.g0 = SpriteColorAddClamp(
            g_BattleStateBlock.buffers[g_BattleStateBlock.bufferIndex].drawEnv.g0, -0xC);
        g_BattleStateBlock.buffers[g_BattleStateBlock.bufferIndex].drawEnv.b0 = SpriteColorAddClamp(
            g_BattleStateBlock.buffers[g_BattleStateBlock.bufferIndex].drawEnv.b0, -0xC);
        PutDispEnv(&g_BattleStateBlock.pBuffer->dispEnv);
        PutDrawEnv(&g_BattleStateBlock.pBuffer->drawEnv);
        DrawOTag(&g_BattleStateBlock.pBuffer->ot[BATTLE_OT_TAG_COUNT - 1]);
    }
    BattleDrawSyncAndFree(pWork);
    SetDispMask(0);
    ArchiveCdDataSync(0);
    func_801E5840(3);
}
