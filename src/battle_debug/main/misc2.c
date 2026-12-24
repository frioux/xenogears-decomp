#include "common.h"
#include "psyq/libgpu.h"
#include "psyq/libgte.h"
#include "battle/model.h"
#include "battle/scene.h"
#include "battle/state.h"
#include "battle_debug/debug.h"
#include "system/animation.h"
#include "system/controller.h"
#include "system/font.h"
#include "system/memory.h"
#include "system/sound.h"
#include "system/temp_stack.h"

// The debug controller is the second one.
#define BATTLE_DEBUG_PAD_CURRENT g_BattleStateWork.padCurrent[1]
#define BATTLE_DEBUG_PAD_PRESSED g_BattleStateWork.padPressed[1]
// A line of the times page that is compiled out; its format string is still in the binary.
#define BATTLE_DEBUG_PRINT_BITMAP 0

// Moves the camera in the plane it is turned to; L2 and L1 move it down and up, R2 slows and R1 speeds it.
void BattleDebugMoveCameraEye(u16 pad) {
    VECTOR offset;
    SVECTOR move;
    MATRIX mtx;
    s32 speed;

    speed = 0x20;
    if (pad & CTRL_BTN_R2) {
        speed = 8;
    }
    if (pad & CTRL_BTN_R1) {
        speed <<= 2;
    }
    move.vx = 0;
    move.vy = 0;
    move.vz = 0;
    if (pad & CTRL_BTN_UP) {
        move.vx = speed;
    }
    if (pad & CTRL_BTN_DOWN) {
        move.vx = -speed;
    }
    if (pad & CTRL_BTN_LEFT) {
        move.vz = speed;
    }
    if (pad & CTRL_BTN_RIGHT) {
        move.vz = -speed;
    }
    RotMatrix(&g_BattleCamera.rotation, &mtx);
    ApplyMatrix(&mtx, &move, &offset);
    g_BattleCameraEye.vx += offset.vx;
    g_BattleCameraEye.vy += offset.vy;
    g_BattleCameraEye.vz += offset.vz;
    if (pad & CTRL_BTN_L2) {
        g_BattleCameraEye.vy += speed;
    }
    if (pad & CTRL_BTN_L1) {
        g_BattleCameraEye.vy -= speed;
    }
}

// The same for the point the camera looks at, which ignores the camera's pitch.
void BattleDebugMoveCameraLookAt(u16 pad) {
    VECTOR offset;
    SVECTOR move;
    SVECTOR rotation;
    MATRIX mtx;
    s32 speed;

    speed = 0x20;
    if (pad & CTRL_BTN_R2) {
        speed = 8;
    }
    if (pad & CTRL_BTN_R1) {
        speed <<= 2;
    }
    move.vx = 0;
    move.vy = 0;
    move.vz = 0;
    if (pad & CTRL_BTN_UP) {
        move.vx = speed;
    }
    if (pad & CTRL_BTN_DOWN) {
        move.vx = -speed;
    }
    if (pad & CTRL_BTN_LEFT) {
        move.vz = speed;
    }
    if (pad & CTRL_BTN_RIGHT) {
        move.vz = -speed;
    }
    BattleCopyVector(&rotation, &g_BattleCamera.rotation);
    rotation.vx = 0;
    RotMatrix(&rotation, &mtx);
    ApplyMatrix(&mtx, &move, &offset);
    g_BattleCameraLookAt.vx += offset.vx;
    g_BattleCameraLookAt.vy += offset.vy;
    g_BattleCameraLookAt.vz += offset.vz;
    if (pad & CTRL_BTN_L2) {
        g_BattleCameraLookAt.vy += speed;
    }
    if (pad & CTRL_BTN_L1) {
        g_BattleCameraLookAt.vy -= speed;
    }
}

// START, CIRCLE and SELECT toggle the heap, timing and camera pages; the sprite page always runs.
void BattleDebugUpdate(void) {
    POLY_FT4* pLeft;
    POLY_FT4* pRight;
    TILE_8* pTile;
    SVECTOR angles;
    SVECTOR target;
    long p;

    BattleDebugEditSprite();
    if (BATTLE_DEBUG_PAD_PRESSED & CTRL_BTN_START) {
        g_BattleDebugShowHeap = 1 - g_BattleDebugShowHeap;
    }
    if (g_BattleDebugShowHeap) {
        BattleDebugDrawHeapPage();
    }
    if (BATTLE_DEBUG_PAD_PRESSED & CTRL_BTN_CIRCLE) {
        g_BattleDebugShowTimes = 1 - g_BattleDebugShowTimes;
    }
    if (g_BattleDebugShowTimes) {
        FontPrintf("CPU       %d\n", g_BattleCamera.updateEnd);
        FontPrintf("GPU       %d\n", g_BattleCamera.drawEnd);
        FontPrintf("tasks     %d\n", g_NumTimerWorkListEntries);
        FontPrintf("polys     %d%%\n", ((u8*)g_GfxCurWorkBufferEnd - (u8*)g_GfxCurWorkBuffer) * 100 / BATTLE_GFX_WORK_BUFFER_SIZE);
        FontPrintf("frameRate %d\n", g_BattleStateWork.waitFrames + 1);
        if (BATTLE_DEBUG_PRINT_BITMAP) {
            FontPrintf("bitmap: %x\n", 0);
        }
    }
    if (BATTLE_DEBUG_PAD_PRESSED & CTRL_BTN_SELECT) {
        g_BattleDebugShowCamera = 1 - g_BattleDebugShowCamera;
        if (!g_BattleDebugShowCamera) {
            BattleSetCameraMode(BATTLE_CAMERA_MODE_FRAME_SLOTS);
        } else {
            BattleSetCameraMode(BATTLE_CAMERA_MODE_HOLD);
        }
    }
    if (g_BattleDebugShowCamera) {
        pLeft = g_GfxCurWorkBuffer;
        g_GfxCurWorkBuffer = pLeft + 1;
        SetPolyFT4(pLeft);
        SetShadeTex(pLeft, 1);
        setXY4(pLeft, 0, -0x40, 0x40, -0x40, 0, 0xBF, 0x40, 0xBF);
        setUV4(pLeft, 0, 0, 0x7F, 0, 0, 0xFF, 0x7F, 0xFF);
        pLeft->tpage = GetTPage(1, 0, 0x3C0, 0);
        pLeft->clut = GetClut(0, 0x1CC);
        AddPrim(g_GfxCurOT, pLeft);

        pRight = g_GfxCurWorkBuffer;
        g_GfxCurWorkBuffer = pRight + 1;
        SetPolyFT4(pRight);
        SetShadeTex(pRight, 1);
        setXY4(pRight, 0x40, -0x40, 0x80, -0x40, 0x40, 0xBF, 0x80, 0xBF);
        setUV4(pRight, 0, 0, 0x7F, 0, 0, 0xFF, 0x7F, 0xFF);
        pRight->tpage = GetTPage(1, 0, 0x340, 0x100);
        pRight->clut = GetClut(0, 0x1CC);
        AddPrim(g_GfxCurOT, pRight);

        FontPrintf("lenge:  %d\n", g_BattleCamera.distance);
        FontPrintf("camera: %d,%d,%d\n", g_BattleCameraEye.vx, g_BattleCameraEye.vy, g_BattleCameraEye.vz);
        FontPrintf("watch:  %d,%d,%d\n", g_BattleCameraLookAt.vx, g_BattleCameraLookAt.vy, g_BattleCameraLookAt.vz);
        angles.vx = (g_BattleCamera.rotation.vx & 0xFFF) * 360 / 4096;
        angles.vy = (g_BattleCamera.rotation.vy & 0xFFF) * 360 / 4096;
        FontPrintf("angle:  %d,%d(%d)\n", angles.vx, angles.vy, (angles.vy + 90) % 360);

        g_BattleDebugFrameCount++;
        SetRotMatrix(&g_BattleCamera.viewMatrix);
        SetTransMatrix(&g_BattleCamera.viewMatrix);
        BattleCopyVector(&target, &g_BattleCameraLookAt);
        pTile = g_GfxCurWorkBuffer;
        g_GfxCurWorkBuffer = pTile + 1;
        setTile8(pTile);
        setRGB0(pTile, 0xFF, 0xFF, 0);
        RotTransPers(&target, (long*)&pTile->x0, &p, &p);
        pTile->x0 -= 4;
        pTile->y0 -= 4;
        AddPrim(g_GfxCurOT, pTile);
        if (!(g_BattleDebugFrameCount & 7)) {
            AnimTaskSpawnAt(2, g_SpriteAnimPackageDirs5, (ActorRotation*)&target, 0);
        }
        if (BATTLE_DEBUG_PAD_PRESSED & CTRL_BTN_SQUARE) {
            if (++g_BattleDebugSwapGeomCount & 1) {
                SetGeomOffset(BATTLE_DISP_WIDTH / 2, BATTLE_DISP_HEIGHT / 2);
            } else {
                SetGeomOffset(BATTLE_DISP_WIDTH / 2, 0xA5);
            }
        }
        if (BATTLE_DEBUG_PAD_CURRENT & CTRL_BTN_CROSS) {
            BattleDebugMoveCameraLookAt(BATTLE_DEBUG_PAD_CURRENT);
            BattleDebugMoveCameraEye(BATTLE_DEBUG_PAD_CURRENT);
        } else if (BATTLE_DEBUG_PAD_CURRENT & CTRL_BTN_CIRCLE) {
            BattleDebugMoveCameraLookAt(BATTLE_DEBUG_PAD_CURRENT);
        } else {
            BattleDebugMoveCameraEye(BATTLE_DEBUG_PAD_CURRENT);
        }
    }
    BattleDebugReloadFont();
}

void BattleDebugReloadFont(void) {
    char unused[0x30]; // retail's frame holds 0x30 bytes nothing touches

    if (BATTLE_DEBUG_PAD_PRESSED) {
        FontFree();
        FontLoadFont(0x10, 0x10, 0x140, 0x100, 1000, 0, 0x340, 0, 0x340, 0x20, NULL);
        FontLoadClut(0x7FFF, 0x8000);
    }
}

// The face and shoulder buttons pick what HeapDebugDump prints; up and down scroll its blocks.
void BattleDebugDrawHeapPage(void) {
    s32 scroll;

    scroll = 0;
    BattleDebugPrintSoundBanks();
    if (BATTLE_DEBUG_PAD_PRESSED & CTRL_BTN_R2) {
        g_BattleDebugHeapFlags ^= HEAP_DEBUG_PRINT_USER;
    }
    if (BATTLE_DEBUG_PAD_PRESSED & CTRL_BTN_R1) {
        g_BattleDebugHeapFlags ^= HEAP_DEBUG_PRINT_GETADD;
    }
    if (BATTLE_DEBUG_PAD_PRESSED & CTRL_BTN_TRIANGLE) {
        g_BattleDebugHeapFlags ^= HEAP_DEBUG_PRINT_FUNCTION;
    }
    if (BATTLE_DEBUG_PAD_PRESSED & CTRL_BTN_CIRCLE) {
        g_BattleDebugHeapFlags ^= HEAP_DEBUG_PRINT_CONTENTS;
    }
    if (BATTLE_DEBUG_PAD_PRESSED & CTRL_BTN_SQUARE) {
        g_BattleDebugHeapFlags ^= HEAP_DEBUG_PRINT_MCB;
    }
    if (BATTLE_DEBUG_PAD_PRESSED & CTRL_BTN_CROSS) {
        g_BattleDebugHeapFlags ^= HEAP_DEBUG_PRINT_TOTAL_FREE_SIZE;
    }
    if (BATTLE_DEBUG_PAD_PRESSED & CTRL_BTN_L1) {
        g_BattleDebugHeapEndBlock++;
    }
    if (BATTLE_DEBUG_PAD_PRESSED & CTRL_BTN_L2) {
        if (--g_BattleDebugHeapEndBlock < 0) {
            g_BattleDebugHeapEndBlock = 0;
        }
    }
    FontPrintf("\t\t\tdebug heap\n");
    if (BATTLE_DEBUG_PAD_CURRENT & (CTRL_BTN_UP | CTRL_BTN_DOWN)) {
        if (++g_BattleDebugHeapRepeatFrames > BATTLE_DEBUG_REPEAT_DELAY_FRAMES) {
            g_BattleDebugHeapRepeatFrames = BATTLE_DEBUG_REPEAT_DELAY_FRAMES;
        }
    } else {
        g_BattleDebugHeapRepeatFrames = 0;
    }
    if ((BATTLE_DEBUG_PAD_CURRENT & CTRL_BTN_UP) && g_BattleDebugHeapRepeatFrames >= BATTLE_DEBUG_REPEAT_DELAY_FRAMES) {
        scroll--;
    }
    if ((BATTLE_DEBUG_PAD_CURRENT & CTRL_BTN_DOWN) && g_BattleDebugHeapRepeatFrames >= BATTLE_DEBUG_REPEAT_DELAY_FRAMES) {
        scroll++;
    }
    if (BATTLE_DEBUG_PAD_PRESSED & CTRL_BTN_UP) {
        scroll--;
    }
    if (BATTLE_DEBUG_PAD_PRESSED & CTRL_BTN_DOWN) {
        scroll++;
    }
    g_BattleDebugHeapFirstBlock += scroll;
    if (g_BattleDebugHeapFirstBlock < 0) {
        g_BattleDebugHeapFirstBlock = 0;
    }
    HeapDebugDump(3, g_BattleDebugHeapFirstBlock, g_BattleDebugHeapEndBlock, g_BattleDebugHeapFlags);
}

void BattleDebugUpdateTimeGauges(WorkListEntry* pTask) {
    BattleDebugTimeGauges* pGauges;

    pGauges = pTask->pData;
    pGauges->updateSum += ((g_BattleCamera.updateEnd << 4) - pGauges->updateSum) >> 3;
    pGauges->drawSum += ((g_BattleCamera.drawEnd << 4) - pGauges->drawSum) >> 3;
    pGauges->updateTime = pGauges->updateSum;
    pGauges->drawTime = pGauges->drawSum;
    if (--pGauges->updatePeakFrames == 0) {
        pGauges->updatePeak = 0;
    }
    if (pGauges->updateTime > pGauges->updatePeak) {
        pGauges->updatePeak = pGauges->updateTime;
        pGauges->updatePeakFrames = BATTLE_DEBUG_PEAK_HOLD_FRAMES;
    }
    if (--pGauges->drawPeakFrames == 0) {
        pGauges->drawPeak = 0;
    }
    if (pGauges->drawTime > pGauges->drawPeak) {
        pGauges->drawPeak = pGauges->drawTime;
        pGauges->drawPeakFrames = BATTLE_DEBUG_PEAK_HOLD_FRAMES;
    }
}

void BattleDebugDrawNeedle(SVECTOR* pVerts, u8 r, u8 g, u8 b) {
    SVECTOR screen[3];
    long flag;
    POLY_F3* pPoly;

    pPoly = g_GfxCurWorkBuffer;
    g_GfxCurWorkBuffer = pPoly + 1;
    SetPolyF3(pPoly);
    setRGB0(pPoly, r, g, b);
    RotTransSV(&pVerts[0], &screen[0], &flag);
    RotTransSV(&pVerts[1], &screen[1], &flag);
    RotTransSV(&pVerts[2], &screen[2], &flag);
    setXY3(pPoly, screen[0].vx, screen[0].vy, screen[1].vx, screen[1].vy, screen[2].vx, screen[2].vy);
    AddPrim(g_GfxCurOT, pPoly);
}

void BattleDebugDrawGaugeTick(u8 r, u8 g, u8 b) {
    SVECTOR ends[2];
    SVECTOR screen[2];
    long flag;
    LINE_F3* pLine;

    // A LINE_F2 in a LINE_F3's worth of the work buffer.
    pLine = g_GfxCurWorkBuffer;
    g_GfxCurWorkBuffer = pLine + 1;
    SetLineF2((LINE_F2*)pLine);
    setVector(&ends[0], 30, 0, 0);
    setVector(&ends[1], 35, 0, 0);
    setRGB0(pLine, r, g, b);
    RotTransSV(&ends[0], &screen[0], &flag);
    RotTransSV(&ends[1], &screen[1], &flag);
    setXY2((LINE_F2*)pLine, screen[0].vx, screen[0].vy, screen[1].vx, screen[1].vy);
    AddPrim(g_GfxCurOT, pLine);
}

void BattleDebugDrawPeakNeedle(s16 length, u8 r, u8 g, u8 b) {
    SVECTOR end;
    SVECTOR screen;
    long flag;
    LINE_F3* pLine;

    pLine = g_GfxCurWorkBuffer;
    g_GfxCurWorkBuffer = pLine + 1;
    SetLineF2((LINE_F2*)pLine);
    setVector(&end, length, 0, 0);
    setRGB0(pLine, r, g, b);
    RotTransSV(&end, &screen, &flag);
    setXY2((LINE_F2*)pLine, 280, 200, screen.vx, screen.vy);
    AddPrim(g_GfxCurOT, pLine);
}

// A dial at the bottom right: needles for the times and their peaks, a tick per 0x400 counts.
void BattleDebugDrawTimeGauges(WorkListEntry* pTask) {
    MATRIX mtx;
    SVECTOR rotation;
    VECTOR center;
    BattleDebugTimeGauges* pGauges;
    s32 count;
    s32 angle;

    pGauges = pTask->pData;
    center.vx = 280;
    center.vy = 200;
    center.vz = 0;
    TransMatrix(&mtx, &center);
    SetTransMatrix(&mtx);

    setVector(&rotation, 0, 0, pGauges->drawTime - 0x400);
    RotMatrix(&rotation, &mtx);
    SetRotMatrix(&mtx);
    BattleDebugDrawNeedle(g_BattleDebugNeedleVerts[0], 0, 0, 0xFF);
    setVector(&rotation, 0, 0, pGauges->drawPeak - 0x400);
    RotMatrix(&rotation, &mtx);
    SetRotMatrix(&mtx);
    BattleDebugDrawPeakNeedle(20, 0, 0, 0xFF);
    setVector(&rotation, 0, 0, pGauges->updateTime - 0x400);
    RotMatrix(&rotation, &mtx);
    SetRotMatrix(&mtx);
    BattleDebugDrawNeedle(g_BattleDebugNeedleVerts[1], 0xFF, 0, 0);
    setVector(&rotation, 0, 0, pGauges->updatePeak - 0x400);
    RotMatrix(&rotation, &mtx);
    SetRotMatrix(&mtx);
    BattleDebugDrawPeakNeedle(30, 0xFF, 0, 0);

    for (count = pGauges->updateTime / 0x400 + 1, angle = -0x400; count != 0; count--, angle += 0x100) {
        setVector(&rotation, 0, 0, angle);
        RotMatrix(&rotation, &mtx);
        SetRotMatrix(&mtx);
        BattleDebugDrawGaugeTick(0xFF, 0, 0);
    }
    for (count = pGauges->drawTime / 0x400 + 1, angle = 0x400; count != 0; count--, angle += 0x100) {
        setVector(&rotation, 0, 0, angle);
        RotMatrix(&rotation, &mtx);
        SetRotMatrix(&mtx);
        BattleDebugDrawGaugeTick(0, 0, 0xFF);
    }
}

void BattleDebugSpawnTimeGauges(void) {
    BattleDebugTimeGauges* pGauges;

    pGauges = (BattleDebugTimeGauges*)WorkListsAddTasks(sizeof(BattleDebugTimeGauges), NULL, (WorkListCallback_t)BattleDebugUpdateTimeGauges,
                                                        (WorkListCallback_t)BattleDebugDrawTimeGauges, NULL);
    pGauges->drawPeakFrames = 1;
    pGauges->updatePeakFrames = 1;
    pGauges->drawPeak = 0;
    pGauges->updatePeak = 0;
    pGauges->drawTime = 0;
    pGauges->updateTime = 0;
    pGauges->drawSum = 0;
    pGauges->updateSum = 0;
}

void BattleDebugPrintSoundBanks(void) {
    SoundWDSEntry* pWds;
    s32 i;

    pWds = g_SoundWdsLinkedList;
    for (i = 0;; i++) {
        if (!pWds->pNext) {
            return;
        }
        FontPrintfThunk("%d W=%x\n", i, pWds->pNext);
        pWds = pWds->pNext;
    }
}

// Prints g_BattleDebugSprite's state and lets the pad move, turn, scale or relight it.
s32 BattleDebugEditSprite(void) {
    SVECTOR pos;
    VECTOR delta;
    long sxy;
    long p;
    long flag;
    SpriteData* pSprite;
    s32 otz;
    u16 pad;

    pSprite = g_BattleDebugSprite;
    if (pSprite == NULL) {
        return;
    }
    if (BATTLE_DEBUG_PAD_PRESSED & CTRL_BTN_R1) {
        if (++g_BattleDebugShiftMode >= 7) {
            g_BattleDebugShiftMode = 0;
        }
    }
    FontPrintf("shifts mode: %x\n", g_BattleDebugShiftMode);
    if (BATTLE_DEBUG_PAD_PRESSED & CTRL_BTN_R2) {
        if (++g_BattleDebugControlMode >= BATTLE_DEBUG_CONTROL_COUNT) {
            g_BattleDebugControlMode = 0;
        }
    }
    FontPrintf("control mode: %s\n", g_BattleDebugControlNames[g_BattleDebugControlMode]);

    pos.vx = pSprite->position.x >> 16;
    pos.vy = pSprite->position.y >> 16;
    pos.vz = pSprite->position.z >> 16;
    SetRotMatrix(&g_BattleCamera.viewMatrix);
    SetTransMatrix(&g_BattleCamera.viewMatrix);
    otz = RotTransPers(&pos, &sxy, &p, &flag);
    FontPrintf("shapeno %x\n", (u16)pSprite->curSpriteFrame);
    FontPrintf("otz     %x\n", otz);
    FontPrintf("pos xyz %d,%d,%d\n", pSprite->position.x >> 17, pSprite->position.y >> 17,
               pSprite->position.z >> 17);
    FontPrintf("vec xyz %x,%x,%x\n", pSprite->step.x >> 1, pSprite->step.y >> 1, pSprite->step.z >> 1);
    pos.vz = (pSprite->pBase->rotation.z & 0xFFF) * 360 / 4096;
    pos.vx = (pSprite->pBase->rotation.x & 0xFFF) * 360 / 4096;
    pos.vy = (pSprite->pBase->rotation.y & 0xFFF) * 360 / 4096;
    FontPrintf("rot:    %d,%d,%d\n", pos.vx, pos.vy, pos.vz);
    FontPrintf("scale:  %d,%d,%d\n", pSprite->pBase->scale.x >> 1, pSprite->pBase->scale.y >> 1,
               pSprite->pBase->scale.z >> 1);
    if (pSprite->type == 2) {
        FontPrintf("lgtang: %d,%d,%d\n", ((BattleDebugLitBase*)pSprite->pBase)->lightAngle.vx,
                   ((BattleDebugLitBase*)pSprite->pBase)->lightAngle.vy,
                   ((BattleDebugLitBase*)pSprite->pBase)->lightAngle.vz);
        FontPrintf("lgtcol: %d,%d,%d\n", ((BattleDebugLitBase*)pSprite->pBase)->lightColor.vx,
                   ((BattleDebugLitBase*)pSprite->pBase)->lightColor.vy,
                   ((BattleDebugLitBase*)pSprite->pBase)->lightColor.vz);
    }
    FontPrintf("gravity %x\n", pSprite->gravity);
    if (pSprite->animType == 0xF) {
        FontPrintf("polys %d\n", ((BattleModelFrame*)pSprite->pBase->pDirTransforms)->primCount);
    }

    pad = BATTLE_DEBUG_PAD_CURRENT;
    delta.vx = 0;
    delta.vy = 0;
    delta.vz = 0;
    if (pad & CTRL_BTN_L2) {
        delta.vz = -1;
    }
    if (pad & CTRL_BTN_L1) {
        delta.vz++;
    }
    if (pad & CTRL_BTN_UP) {
        delta.vy = -1;
    }
    if (pad & CTRL_BTN_DOWN) {
        delta.vy++;
    }
    if (pad & CTRL_BTN_LEFT) {
        delta.vx = -1;
    }
    if (pad & CTRL_BTN_RIGHT) {
        delta.vx++;
    }
    delta.vx <<= g_BattleDebugShiftMode;
    delta.vy <<= g_BattleDebugShiftMode;
    delta.vz <<= g_BattleDebugShiftMode;

    switch (g_BattleDebugControlMode) {
    case BATTLE_DEBUG_CONTROL_POSITION:
        delta.vx <<= 17;
        delta.vy <<= 17;
        delta.vz <<= 17;
        pSprite->position.x += delta.vx;
        pSprite->position.y += delta.vy;
        pSprite->position.z += delta.vz;
        break;
    case BATTLE_DEBUG_CONTROL_SCALE:
        delta.vx <<= 4;
        delta.vy <<= 4;
        delta.vz <<= 4;
        pSprite->pBase->scale.x += delta.vx;
        pSprite->pBase->scale.y += delta.vy;
        pSprite->pBase->scale.z += delta.vz;
        pSprite->transformDirty = 1;
        break;
    case BATTLE_DEBUG_CONTROL_ROTATION:
        pSprite->pBase->rotation.x += delta.vy;
        pSprite->pBase->rotation.y += delta.vx;
        pSprite->pBase->rotation.z += delta.vz;
        pSprite->transformDirty = 1;
        break;
    case BATTLE_DEBUG_CONTROL_LIGHT_ANGLE:
        if (pSprite->type == 2) {
            ((BattleDebugLitBase*)pSprite->pBase)->lightAngle.vx += delta.vx;
            ((BattleDebugLitBase*)pSprite->pBase)->lightAngle.vy += delta.vy;
            ((BattleDebugLitBase*)pSprite->pBase)->lightAngle.vz += delta.vz;
        }
        break;
    case BATTLE_DEBUG_CONTROL_LIGHT_COLOR:
        if (pSprite->type == 2) {
            ((BattleDebugLitBase*)pSprite->pBase)->lightColor.vx += delta.vx;
            ((BattleDebugLitBase*)pSprite->pBase)->lightColor.vy += delta.vy;
            ((BattleDebugLitBase*)pSprite->pBase)->lightColor.vz += delta.vz;
        }
        break;
    }
}

void BattleDebugDumpHeapToFile(void) {
    g_BattleDebugHeapDumpCount++;
    g_BattleDebugHeapDumpPath[15] = g_BattleDebugHeapDumpCount + '0';
    HeapDumpToFile(g_BattleDebugHeapDumpPath);
}

// HeapDumpToFile needs more stack than the caller has.
#define BATTLE_DEBUG_DUMP_STACK_SIZE 0x4000

void BattleDebugDumpHeapOnTempStack(void) {
    u8* pStack;

    pStack = HeapAlloc(BATTLE_DEBUG_DUMP_STACK_SIZE, 1);
    SetTempStack(pStack + BATTLE_DEBUG_DUMP_STACK_SIZE - 0x40);
    BattleDebugDumpHeapToFile();
    ResetTempStack();
    HeapFree(pStack);
}
