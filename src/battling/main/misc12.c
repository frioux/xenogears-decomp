#include "common.h"
#include "system/memory.h"
#include "system/archive.h"
#include "psyq/libgpu.h"
#include "psyq/libgte.h"
#include "system/controller.h"
#include "battling/vblank.h"

// The screen size BattleSetScaleMatrix scales a requested size from.
#define BATTLE_SCREEN_BASE_WIDTH 320
#define BATTLE_SCREEN_BASE_HEIGHT 240

// Node of a singly linked list hung off a 0x98+ byte owner.
typedef struct BattleListNode {
    /* 0x00 */ u8 unk0[0x8C];
    /* 0x8C */ struct BattleListNode* pParent;
    /* 0x90 */ struct BattleListNode* pNextSibling;
    /* 0x94 */ struct BattleListNode* pFirstChild;
} BattleListNode;

// Record pData in BattleMisc12Owner points at: the matrix BattleBuildScaledMatrixFromVectors fills.
typedef struct {
    /* 0x00 */ u8 unk0[0xC];
    /* 0x0C */ MATRIX matrix;
} BattleMisc12Data; // Size: 0x2C (only +0xC is reached)

// Owner struct whose field 4 holds the pointer to that record.
typedef struct {
    /* 0x0 */ u32 unk0;
    /* 0x4 */ BattleMisc12Data* pCameraNode;
} BattleMisc12Owner; // Size: 0x8

// 0x10-byte GPU tile packet: tag word (with its length byte), the primitive
// code word, then the position and size halfwords.
typedef struct {
    /* 0x0 */ u8 tag[3];
    /* 0x3 */ u8 len;
    /* 0x4 */ u32 code;
    /* 0x8 */ u16 x;
    /* 0xA */ u16 y;
    /* 0xC */ u16 w;
    /* 0xE */ u16 h;
} BattleTilePacket; // Size: 0x10

// Slot table entry, 0xF8 bytes, indexed by slot number: the draw environment
// BattleInitDrawEnvs fills with SetDefDrawEnv, the display environment
// BattleConfigureScreenDisplays fills with SetDefDispEnv (a copy of it goes to PutDispEnv), and
// the one-word root ordering table g_BattleRootOrderingTable points at. At +0x74
// it carries the semi-transparent 16x16 sprite prim BattleInitSlotDrawEntry
// initialises: tag with length 3 and code 0x7D (what setSprt16 does, plus the
// semi-transparency bit), x0/y0, then the u0/v0 halfword and the clut. The same
// prim is BattleTexBlock g_BattleTexturePrim in src/battling/main/misc1.c, which names
// the colour bytes r0/g0/b0.
typedef struct {
    /* 0x00 */ DRAWENV drawEnv;
    /* 0x5C */ DISPENV dispEnv;
    /* 0x70 */ u_long ot;
    /* 0x74 */ u8 tagAddr[3];
    /* 0x77 */ u8 len;
    /* 0x78 */ u8 r0;
    /* 0x79 */ u8 g0;
    /* 0x7A */ u8 b0;
    /* 0x7B */ u8 code;
    /* 0x7C */ u16 x0;
    /* 0x7E */ u16 y0;
    /* 0x80 */ u16 uv;
    /* 0x82 */ u16 clut;
    /* 0x84 */ u8 unk84[0x4C];
    /* 0xD0 */ DR_AREA drawArea;         // draw area, from drawEnv.clip
    /* 0xDC */ DR_OFFSET drawOffset;     // draw offset, from drawEnv.ofs
    /* 0xE8 */ BattleTilePacket tile;  // the tile BattleConfigureScreenDisplays sets to the screen size
} BattleEntry; // Size: 0xF8

// Record set up by BattleSetOrderingTableViewport: a drawing-area and a drawing-offset draw
// mode per draw buffer (0/1), plus a tile per buffer. The head is the record
// src/battling/main/misc14.c declares as Misc14DisplayWork (and misc13.c as
// Misc13Buffer): the double-buffered ordering table, prim area and their length.
typedef struct {
    /* 0x00 */ s32 unk0;
    /* 0x04 */ u_long* pOt[2];     // ordering table, one per draw buffer
    /* 0x0C */ u_long* pOtLast[2];   // prim area, one per draw buffer
    /* 0x14 */ s16 count;          // ordering table length in words
    /* 0x16 */ u8 flags;
    /* 0x17 */ u8 depthShift;
    /* 0x18 */ DR_AREA drawArea0;
    /* 0x24 */ DR_AREA drawArea1;
    /* 0x30 */ DR_OFFSET drawOffset0;
    /* 0x3C */ DR_OFFSET drawOffset1;
    /* 0x48 */ BattleTilePacket tile0;
    /* 0x58 */ BattleTilePacket tile1;
} BattleOrderingTablePair; // Size: 0x68

// The 0x9C-byte object BattleCreateObject allocates and BattleResetObject clears;
// src/battling/main/misc14.c declares the same record, and the
// links at 0x8C are the ones BattleAppendListEntry walks.
typedef struct {
    /* 0x00 */ u32 state;
    /* 0x04 */ void* pData;
    /* 0x08 */ void (*pUpdate)(void);
    /* 0x0C */ MATRIX localMatrix;
    /* 0x2C */ SVECTOR sourcePos;
    /* 0x34 */ VECTOR position;
    /* 0x44 */ SVECTOR rotation;
    /* 0x4C */ MATRIX rotMatrix;
    /* 0x6C */ MATRIX matrix;
    /* 0x8C */ BattleListNode* pParent;
    /* 0x90 */ BattleListNode* pNextSibling;
    /* 0x94 */ BattleListNode* pFirstChild;
    /* 0x98 */ u32 unk98;
} BattleModelNode; // Size: 0x9C

extern MATRIX g_BattleBaseMatrix;
extern MATRIX g_BattleScaleMatrix;
extern MATRIX g_BattleBaseMatrixCopy;

extern VECTOR g_BattleViewOrigin;
extern s16 g_BattleScreenWidth;
extern s16 g_BattleScreenHeight;
extern s32 g_BattleHeapDumpScroll;
extern s32 g_BattleGpuTime;
extern s32 Vsync(s32 mode);
extern BattleEntry g_BattleDrawBuffers[];

extern void ArchiveReadFileToBuffer(s32 index, void* pBuffer, u32 arg2, u32 flags);

extern void BattleConfigureScreenDisplays(s32, s32);
extern void BattleInitDrawEnvs(s32, s32);
extern BattleModelNode* BattleResetObject(BattleModelNode* p);
extern void ModelSetScreenSize(s32, s32);
extern void BattleSetScaleMatrix(s32, s32);
extern void BattleBuildScaledMatrixFromVectors(MATRIX*, SVECTOR*, SVECTOR*, SVECTOR*);

// GTE scratch vectors BattleBuildScaledMatrixFromVectors builds the matrix from: the edge (result of
// every VectorNormal), the up vector taken from the caller's scale, and two
// working axes the OuterProduct12 calls fill.
extern VECTOR g_BattleMatrixWorkVector;
extern VECTOR g_BattleMatrixAxisY;
extern VECTOR g_BattleMatrixAxisZ;
extern VECTOR g_BattleMatrixAxisX;

// DrawSync callback: the time the GPU finished drawing, in horizontal blanks since the last vblank.
void BattleRecordGpuTime(void) {
    g_BattleGpuTime = Vsync(1);
}

void BattleDebugScrollHeapDump(void) {
    u16 buttons;

    buttons = g_C1ButtonState;
    if (buttons & CTRL_BTN_L1) {
        g_BattleHeapDumpScroll++;
    }
    if (buttons & CTRL_BTN_L2) {
        g_BattleHeapDumpScroll--;
    }
    if (g_BattleHeapDumpScroll < 0) {
        g_BattleHeapDumpScroll = 0;
    }
    HeapDebugDump(1, g_BattleHeapDumpScroll, 10,
                  HEAP_DEBUG_PRINT_NO | HEAP_DEBUG_PRINT_ADDRESS | HEAP_DEBUG_PRINT_SIZE |
                      HEAP_DEBUG_PRINT_GETADD | HEAP_DEBUG_PRINT_CONTENTS |
                      HEAP_DEBUG_PRINT_TOTAL_FREE_SIZE);
}

void BattleInitSlotDrawEntry(s32 slot) {
    BattleEntry* pEntry;

    pEntry = &g_BattleDrawBuffers[slot];
    pEntry->len = 3;
    pEntry->code = 0x7D;
    pEntry->uv = 0x3000;
    pEntry->clut = GetClut(0x3F0, 0xC0);
}

// The entry points BattleRunMainLoop can start its task at, indexed by D_80050618. The only one,
// BattleMain, is a word in .text right before this file (config/battling.yaml).
extern void* g_BattleTaskEntries[];
extern u8 g_BattleHeapContentTypes[];
extern s32 g_DebugTable;
extern BattleEntry* g_BattleDrawSlot;
extern BattleEntry* g_BattleDisplaySlot;
extern s32 g_BattleDebugDrawMode;
extern s16 g_BattleFrameWaitCount;
extern s32 g_BattleMultiplyNodeMatrices;
extern u16 g_BattleDebugFlags;
extern s32 g_BattleFrameCounter;
extern void (*g_BattleDebugDrawCallback)(void*);
extern u8 g_BattleDrawBufferIndex;
extern u8 g_BattleControlFlags;
extern void* FontLoadFont(s32, s32, s32, s32, s32, u32, s32, s32, s32, s32, void*);
extern void BattleSetTpage(s32, s32);
extern void BattleSetClut(s32, s32);
extern void BattleInitSoundSlots(void);

void BattleInitGraphics(void) {
    RECT rect;

    DrawSyncCallback(BattleRecordGpuTime);
    InitGeom();
    HeapChangeCurrentUser(HEAP_USER_SUGI, (char**)g_BattleHeapContentTypes);
    ArchiveSetIndex(ARCHIVE_DIR_BATTLE_ENTRIES, 0);
    FontLoadFont(4, 2, 0x138, 0xDA, 0x14, 1, 0x3C0, 0x1F0, 0x3C0, 0x1EF, 0);
    BattleInitSlotDrawEntry(0);
    BattleInitSlotDrawEntry(1);
    switch (g_DebugTable) {
    case -1:
        g_BattleDebugDrawMode = 2;
        break;
    case 0:
        g_BattleDebugDrawMode = 1;
        break;
    default:
        g_BattleDebugDrawMode = 0;
        break;
    }
    g_BattleDrawSlot = g_BattleDrawBuffers;
    g_BattleDisplaySlot = &g_BattleDrawBuffers[1];
    BattleSetTpage(-1, -1);
    BattleSetClut(-1, -1);
    g_BattleFrameWaitCount = 2;
    g_BattleMultiplyNodeMatrices = 1;
    g_BattleDebugDrawCallback = 0;
    g_BattleFrameCounter = 0;
    g_BattleDrawBufferIndex = 0;
    g_BattleControlFlags = 0;
    g_BattleDebugDrawCallback = 0;
    g_BattleDebugFlags = 7;
    BattleInitSoundSlots();
}

extern u_long* g_BattleRootOrderingTable;
extern s32 D_80050618;
extern s32 g_BattleFramePolyCount;
extern s32 g_BattleEmittedPacketCount;
extern char g_BattlePolygonCountFormat[];
extern char g_BattleCpuGpuTimeFormat[];
extern char g_BattleFrameRateFormat[];
extern void* BattleCreateTask(void* pEntry, u32 arg1, u32 stackTop, s32 size);
extern void func_8008BB3C(void* pWork);
extern void GameCheckAndHandleSoftReset(void);
extern void FontDrawLetters(void* pOt);
extern void FontSetColor(s32 red, s32 green, s32 blue);
extern void BattleReleaseFinishedSoundSlots(void);
extern void BattleCompactOrderingTable(s32 limit);
extern void BattleCaptureTimerCount(void);

// The overlay's main loop: swap the draw buffers, run the work's update, print the debug counters
// and present. g_SpuChannelMask is the tick that ControllerUpdate counts up on every vblank.
void BattleRunMainLoop(void) {
    DISPENV disp;
    void* pWork;
    s32 frameNumber;
    u32 startTick;
    u32 prevTick;
    u32 frameRate;
    s32 cpuTime;
    u8 drawIndex;

    BattleInitGraphics();
    pWork = BattleCreateTask(g_BattleTaskEntries[D_80050618], 0, 0x801FE000, 0x400);
    startTick = g_SpuChannelMask; // never used: prevTick is uninitialised on the first pass
loop:
    frameNumber = g_BattleFrameCounter;
    g_BattleFramePolyCount = 0;
    g_BattleEmittedPacketCount = 0;
    drawIndex = (frameNumber + 1) & 1;
    g_BattleDrawBufferIndex = drawIndex;
    g_BattleDisplaySlot = &g_BattleDrawBuffers[frameNumber & 1];
    g_BattleFrameCounter = frameNumber + 1;
    g_BattleDrawSlot = &g_BattleDrawBuffers[drawIndex];
    g_BattleRootOrderingTable = &g_BattleDrawSlot->ot;
    disp = g_BattleDrawSlot->dispEnv;
    GameCheckAndHandleSoftReset();
    TermPrim(g_BattleRootOrderingTable);
    if ((g_BattleDebugFlags & 0x10) && (g_BattleDebugDrawCallback != 0)) {
        g_BattleDebugDrawCallback(g_BattleRootOrderingTable);
    }
    FontDrawLetters(g_BattleRootOrderingTable);
    func_8008BB3C(pWork);
    BattleReleaseFinishedSoundSlots();
    HeapTickDelayedFree();
    if (g_BattleControlFlags & 1) {
        AddPrim(g_BattleRootOrderingTable, &g_BattleDrawSlot->tile);
    }
    cpuTime = Vsync(1);
    frameRate = 60 / (g_SpuChannelMask - prevTick);
    prevTick = g_SpuChannelMask;
    if (g_BattleDebugFlags & 8) {
        BattleDebugScrollHeapDump();
    }
    if (g_BattleDebugFlags & 1) {
        FontPrintf(g_BattlePolygonCountFormat, g_BattleEmittedPacketCount, g_BattleFramePolyCount);
    }
    if (g_BattleDebugFlags & 2) {
        FontPrintf(g_BattleCpuGpuTimeFormat, cpuTime, g_BattleGpuTime);
    }
    if (g_BattleDebugFlags & 4) {
        FontPrintf(g_BattleFrameRateFormat, frameRate);
    }
    FontSetColor(0xFF, 0xFF, 0xFF);
    BattleCompactOrderingTable(g_BattleFrameWaitCount);
    Vsync(g_BattleFrameWaitCount);
    BattleCaptureTimerCount();
    DrawSync(0);
    PutDispEnv(&disp);
    DrawOTagEnv(g_BattleRootOrderingTable, &g_BattleDrawSlot->drawEnv);
    goto loop;
}

void* BattleLoadArchiveEntry(s32 entryIndex) {
    void* pBuffer;

    pBuffer = HeapAlloc(ArchiveDecodeSize(entryIndex), 1);
    ArchiveReadFileToBuffer(entryIndex, pBuffer, 0, 0);
    return pBuffer;
}

void BattleSetScaleMatrix(s32 w, s32 h) {
    s32 scaleW;
    s32 scaleH;

    scaleW = (w << 12) / BATTLE_SCREEN_BASE_WIDTH * h / w;
    scaleH = (h << 12) / BATTLE_SCREEN_BASE_HEIGHT * h / w;
    g_BattleBaseMatrixCopy = g_BattleBaseMatrix;
    g_BattleScaleMatrix = g_BattleBaseMatrix;
    g_BattleScaleMatrix.m[0][0] = scaleW;
    g_BattleScaleMatrix.m[1][1] = scaleH;
}

void BattleConfigureScreenDisplays(s32 w, s32 h) {
    if (h > 256) {
        SetDefDispEnv(&g_BattleDrawBuffers[0].dispEnv, 0, 0, w, h);
        SetDefDispEnv(&g_BattleDrawBuffers[1].dispEnv, 0, 0, w, h);
        g_BattleDrawBuffers[1].dispEnv.isinter = 1;
        g_BattleDrawBuffers[0].dispEnv.isinter = 1;
        g_BattleDrawBuffers[0].dispEnv.screen.x = 0;
        g_BattleDrawBuffers[0].dispEnv.screen.y = 16;
        g_BattleDrawBuffers[0].dispEnv.screen.w = 256;
        g_BattleDrawBuffers[0].dispEnv.screen.h = 212;
        g_BattleDrawBuffers[1].dispEnv.screen.x = 0;
        g_BattleDrawBuffers[1].dispEnv.screen.y = 16;
        g_BattleDrawBuffers[1].dispEnv.screen.w = 256;
        g_BattleDrawBuffers[1].dispEnv.screen.h = 212;
    } else {
        SetDefDispEnv(&g_BattleDrawBuffers[0].dispEnv, 0, 256, w, h);
        SetDefDispEnv(&g_BattleDrawBuffers[1].dispEnv, 0, 0, w, h);
        g_BattleDrawBuffers[1].dispEnv.isinter = 0;
        g_BattleDrawBuffers[0].dispEnv.isinter = 0;
        g_BattleDrawBuffers[0].dispEnv.screen.x = 0;
        g_BattleDrawBuffers[0].dispEnv.screen.y = 10;
        g_BattleDrawBuffers[0].dispEnv.screen.w = 256;
        g_BattleDrawBuffers[0].dispEnv.screen.h = h;
        g_BattleDrawBuffers[1].dispEnv.screen.x = 0;
        g_BattleDrawBuffers[1].dispEnv.screen.y = 10;
        g_BattleDrawBuffers[1].dispEnv.screen.w = 256;
        g_BattleDrawBuffers[1].dispEnv.screen.h = h;
    }
    g_BattleScreenWidth = w;
    g_BattleScreenHeight = h;
    BattleSetScaleMatrix(g_BattleScreenWidth, g_BattleScreenHeight);
    g_BattleDrawBuffers[0].tile.len = 3;
    g_BattleDrawBuffers[0].tile.code = 0x60000000;
    g_BattleDrawBuffers[0].tile.x = 0;
    g_BattleDrawBuffers[0].tile.y = 0;
    g_BattleDrawBuffers[0].tile.w = w;
    g_BattleDrawBuffers[0].tile.h = h;
    g_BattleDrawBuffers[1].tile = g_BattleDrawBuffers[0].tile;
}

void BattleInitDrawEnvs(s32 w, s32 h) {
    u8* pDtd;
    u16 tpage;

    SetGeomOffset(w / 2, h / 2);
    SetGeomScreen(0x180);
    ModelSetScreenSize(w, h);
    if (h >= 0x101) {
        SetDefDrawEnv(&g_BattleDrawBuffers[0].drawEnv, 0, 0, w, h);
        SetDefDrawEnv(&g_BattleDrawBuffers[1].drawEnv, 0, 0, w, h);
        g_BattleDrawBuffers[1].drawEnv.dfe = 0;
        g_BattleDrawBuffers[0].drawEnv.dfe = 0;
    } else {
        SetDefDrawEnv(&g_BattleDrawBuffers[0].drawEnv, 0, 0, w, h);
        SetDefDrawEnv(&g_BattleDrawBuffers[1].drawEnv, 0, 0x100, w, h);
    }
    pDtd = &g_BattleDrawBuffers[0].drawEnv.dtd;
    g_BattleDrawBuffers[1].drawEnv.dtd = 1;
    *pDtd = 1;
    g_BattleDrawBuffers[1].drawEnv.isbg = 0;
    g_BattleDrawBuffers[0].drawEnv.isbg = 0;
    tpage = GetTPage(0, 2, 0x280, 0);
    g_BattleDrawBuffers[1].drawEnv.tpage = tpage;
    g_BattleDrawBuffers[0].drawEnv.tpage = tpage;
    SetDrawEnv(&g_BattleDrawBuffers[0].drawEnv.dr_env, &g_BattleDrawBuffers[0].drawEnv.clip);
    SetDrawEnv(&g_BattleDrawBuffers[1].drawEnv.dr_env, &g_BattleDrawBuffers[1].drawEnv.clip);
    SetDrawArea(&g_BattleDrawBuffers[0].drawArea, &g_BattleDrawBuffers[0].drawEnv.clip);
    SetDrawArea(&g_BattleDrawBuffers[1].drawArea, &g_BattleDrawBuffers[1].drawEnv.clip);
    SetDrawOffset(&g_BattleDrawBuffers[0].drawOffset, (u_short*)g_BattleDrawBuffers[0].drawEnv.ofs);
    SetDrawOffset(&g_BattleDrawBuffers[1].drawOffset, (u_short*)g_BattleDrawBuffers[1].drawEnv.ofs);
}

void BattleSetViewport(s32 w, s32 h) {
    SetGeomOffset(w / 2, h / 2);
    SetGeomScreen((w << 8) / w);
    ModelSetScreenSize(w, h);
    BattleSetScaleMatrix(w, h);
}

void BattleRestoreDrawEnvs(void) {
    BattleInitDrawEnvs(g_BattleScreenWidth, g_BattleScreenHeight);
}

void BattleSetScreenResolution(s32 w, s32 h) {
    BattleConfigureScreenDisplays(w, h);
    BattleInitDrawEnvs(w, h);
}

void BattleSetOrderingTableViewport(BattleOrderingTablePair* p, s32 x, s32 y, s32 w, s32 h, s32 bufferOffsetY) {
    RECT rect;
    u_short ofs[2];

    rect.x = x;
    rect.y = y;
    rect.w = w;
    rect.h = h;
    SetDrawArea(&p->drawArea0, &rect);
    rect.y = y + bufferOffsetY;
    SetDrawArea(&p->drawArea1, &rect);
    ofs[0] = x;
    ofs[1] = y;
    SetDrawOffset(&p->drawOffset0, ofs);
    ofs[1] = y + bufferOffsetY;
    SetDrawOffset(&p->drawOffset1, ofs);
    p->tile0.len = 3;
    p->tile0.code = 0x60000000;
    p->tile0.x = 0;
    p->tile0.y = 0;
    p->tile0.w = w;
    p->tile0.h = h;
    p->tile1 = p->tile0;
    p->flags |= 0xC;
}

void BattleBuildScaledMatrixFromVectors(MATRIX* pMat, SVECTOR* pEye, SVECTOR* pTarget, SVECTOR* pUp) {
    g_BattleMatrixWorkVector.vx = pTarget->vx - pEye->vx;
    g_BattleMatrixWorkVector.vy = pTarget->vy - pEye->vy;
    g_BattleMatrixWorkVector.vz = pTarget->vz - pEye->vz;
    g_BattleMatrixAxisY.vx = pUp->vx;
    g_BattleMatrixAxisY.vy = pUp->vy;
    g_BattleMatrixAxisY.vz = pUp->vz;
    VectorNormal(&g_BattleMatrixWorkVector, &g_BattleMatrixAxisZ);
    OuterProduct12(&g_BattleMatrixAxisY, &g_BattleMatrixAxisZ, &g_BattleMatrixWorkVector);
    VectorNormal(&g_BattleMatrixWorkVector, &g_BattleMatrixAxisX);
    OuterProduct12(&g_BattleMatrixAxisZ, &g_BattleMatrixAxisX, &g_BattleMatrixWorkVector);
    VectorNormal(&g_BattleMatrixWorkVector, &g_BattleMatrixAxisY);
    pMat->m[0][0] = g_BattleMatrixAxisX.vx;
    pMat->m[0][1] = g_BattleMatrixAxisX.vy;
    pMat->m[0][2] = g_BattleMatrixAxisX.vz;
    pMat->m[1][0] = g_BattleMatrixAxisY.vx;
    pMat->m[1][1] = g_BattleMatrixAxisY.vy;
    pMat->m[1][2] = g_BattleMatrixAxisY.vz;
    pMat->m[2][0] = g_BattleMatrixAxisZ.vx;
    pMat->m[2][1] = g_BattleMatrixAxisZ.vy;
    pMat->m[2][2] = g_BattleMatrixAxisZ.vz;
    ApplyMatrix(pMat, pEye, &g_BattleMatrixWorkVector);
    MulMatrix2(&g_BattleScaleMatrix, pMat);
    pMat->t[0] = -g_BattleMatrixWorkVector.vx;
    pMat->t[1] = -g_BattleMatrixWorkVector.vy;
    pMat->t[2] = -g_BattleMatrixWorkVector.vz;
}

void BattleSetCameraLookAt(BattleMisc12Owner* pOwner, VECTOR* pEye, VECTOR* pTarget) {
    SVECTOR up;
    SVECTOR eye;
    SVECTOR target;

    up.vy = 0x1000;
    up.vz = 0;
    up.vx = 0;
    g_BattleViewOrigin = *pTarget;
    eye.vx = pEye->vx - pTarget->vx;
    eye.vy = pEye->vy - pTarget->vy;
    eye.vz = pEye->vz - pTarget->vz;
    target.vz = 0;
    target.vx = 0;
    target.vy = 0;
    BattleBuildScaledMatrixFromVectors(&pOwner->pCameraNode->matrix, &eye, &target, &up);
}

BattleModelNode* BattleResetObject(BattleModelNode* pObj) {
    pObj->state = 0;
    pObj->pParent = 0;
    pObj->pFirstChild = 0;
    pObj->pNextSibling = 0;
    pObj->pUpdate = 0;
    pObj->pData = 0;
    pObj->position.vz = 0;
    pObj->position.vy = 0;
    pObj->position.vx = 0;
    pObj->rotation.vz = 0;
    pObj->rotation.vy = 0;
    pObj->rotation.vx = 0;
    pObj->sourcePos.vz = 0;
    pObj->sourcePos.vy = 0;
    pObj->sourcePos.vx = 0;
    pObj->matrix = g_BattleBaseMatrix;
    pObj->rotMatrix = pObj->matrix;
    pObj->localMatrix = pObj->rotMatrix;
    return pObj;
}

void BattleCreateObject(void) {
    void* pObj;

    HeapSetCurrentContentType(8);
    pObj = HeapAlloc(sizeof(BattleModelNode), 0);
    BattleResetObject(pObj);
}

void BattleAppendListEntry(BattleListNode* pList, BattleListNode* pNode) {
    BattleListNode* pFirst;
    BattleListNode* pCur;

    pNode->pParent = pList;
    pFirst = pList->pFirstChild;
    if (pFirst == 0) {
        pList->pFirstChild = pNode;
        return;
    }
    pCur = pFirst;
    while (pCur->pNextSibling != 0) {
        pCur = pCur->pNextSibling;
    }
    pCur->pNextSibling = pNode;
}

void BattleRemoveListEntry(BattleListNode* pNode) {
    BattleListNode* pList;
    BattleListNode* pPrev;
    BattleListNode* pCur;

    if (pNode == 0) {
        return;
    }
    pList = pNode->pParent;
    if (pList == 0) {
        return;
    }
    pNode->pParent = 0;
    pPrev = pList->pFirstChild;
    if (pPrev == 0) {
        return;
    }
    if (pPrev == pNode) {
        pList->pFirstChild = pNode->pNextSibling;
    } else {
        pCur = pPrev;
        if (pCur->pNextSibling != pNode) {
            do {
                pCur = pCur->pNextSibling;
            } while (pCur->pNextSibling != pNode);
        }
        pCur->pNextSibling = pNode->pNextSibling;
    }
    pNode->pNextSibling = 0;
}
