#include "common.h"
#include "system/memory.h"
#include "system/archive.h"
#include "psyq/libgpu.h"
#include "psyq/libgte.h"
#include "system/controller.h"

// Bit of g_BattleOptionFlags that enables the extra entry BattleAppendExtraQueueEntry queues.
// owned by include/battle/actor.h; this unit carries its own externs and cannot include it
#define BATTLE_SLOT_BIT_COUNT 49

#define BATTLE_OPTION_EXTRA_ENTRY 0x10000
// Slot bits g_BattleSlotBits holds: BattleEnableExtraEntryIfAllSlotBitsSet tests every one.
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

// g_BattleOptionFlags split the way BattleApplyOptionWord decodes it: a 4-bit mode
// word (which it compares against 1), the two vibration bits, the match count and
// the difficulty level.
typedef struct {
    /* 0x0:0  */ u32 mode : 4;
    /* 0x0:4  */ u32 player1Vibration : 1;
    /* 0x0:5  */ u32 player2Vibration : 1;
    /* 0x0:6  */ u32 matchCount : 7;
    /* 0x0:13 */ u32 difficultyLevel : 3;
    /* 0x0:16 */ u32 unk16 : 16;
} BattleOptionBits; // Size: 0x4

extern MATRIX g_BattleBaseMatrix;
extern MATRIX g_BattleScaleMatrix;
extern MATRIX g_BattleBaseMatrixCopy;

extern u32 g_BattleOptionFlags;
extern VECTOR g_BattleViewOrigin;
extern u8 g_BattleTransitionFlag;
extern u8 g_BattleDifficultyLevel;
extern u8 g_BattlePlayer1Vibration;
extern u8 g_BattlePlayer2Vibration;
extern u8 g_BattleMatchCount;
extern s16 g_BattleScreenWidth;
extern s16 g_BattleScreenHeight;
extern u8 g_BattleExtraEntries[];
extern u8 g_BattleExtraEntryQueued;
extern s32 g_BattleEntryCount;
extern s32 g_BattleHeapDumpScroll;
extern s32 g_BattleGpuTime;
extern u8** g_BattleEntries;
extern BattleEntry g_BattleDrawBuffers[];

extern void ArchiveReadFileToBuffer(s32 index, void* pBuffer, u32 arg2, u32 flags);

extern u8 g_BattleDispEnv0[];
extern u16 g_BattleDispEnv0ScreenX;
extern s16 g_BattleDispEnv0ScreenY;
extern u16 g_BattleDispEnv0ScreenW;
extern s16 g_BattleDispEnv0ScreenH;
extern u8 g_BattleDispEnv0Interlace;
extern u16 g_BattleDispEnv1ScreenX;
extern s16 g_BattleDispEnv1ScreenY;
extern u16 g_BattleDispEnv1ScreenW;
extern s16 g_BattleDispEnv1ScreenH;
extern u8 g_BattleDispEnv1Interlace;
extern BattleTilePacket g_BattleClearTile0;
extern BattleTilePacket g_BattleClearTile1;

extern void BattleSetSlotBit(void);
extern s32 BattleTestSlotBit(s32 slot);
extern void BattleAppendExtraQueueEntry(void);
extern s32 BattleEnableExtraEntryIfAllSlotBitsSet(void);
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
/*@BattleSetCameraLookAt*/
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
/*@@*/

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
