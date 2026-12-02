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
// Slot bits g_BattleSlotBits holds: BattleSetFlag10000IfAllSlotBitsSet tests every one.
// The screen size BattleSetScaleMatrix scales a requested size from.
#define BATTLE_SCREEN_BASE_WIDTH 320
#define BATTLE_SCREEN_BASE_HEIGHT 240

// Node of a singly linked list hung off a 0x98+ byte owner.
typedef struct BattleListNode {
    /* 0x00 */ u8 unk0[0x8C];
    /* 0x8C */ struct BattleListNode* pList;
    /* 0x90 */ struct BattleListNode* pNext;
    /* 0x94 */ struct BattleListNode* pHead;
} BattleListNode;

// Record pData in BattleMisc12Owner points at: the matrix BattleBuildScaledMatrixFromVectors fills.
typedef struct {
    /* 0x00 */ u8 unk0[0xC];
    /* 0x0C */ MATRIX matrix;
} BattleMisc12Data; // Size: 0x2C (only +0xC is reached)

// Owner struct whose field 4 holds the pointer to that record.
typedef struct {
    /* 0x0 */ u32 unk0;
    /* 0x4 */ BattleMisc12Data* pData;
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
    /* 0xD0 */ DR_AREA drawAreaMode;   // draw area, from drawEnv.clip
    /* 0xDC */ DR_MODE drawOffsetMode; // draw offset, from drawEnv.ofs
    /* 0xE8 */ BattleTilePacket tile;  // the tile BattleConfigureScreenDisplays sets to the screen size
} BattleEntry; // Size: 0xF8

// Sprite set up by BattleInitSpritePrims: a drawing-area and a drawing-offset draw
// mode per draw buffer (0/1), plus a tile per buffer. The head is the record
// src/battling/main/misc14.c declares as Misc14DisplayWork (and misc13.c as
// Misc13Buffer): the double-buffered ordering table, prim area and their length.
typedef struct {
    /* 0x00 */ s32 unk0;
    /* 0x04 */ u_long* pOt[2];     // ordering table, one per draw buffer
    /* 0x0C */ u_long* pPrim[2];   // prim area, one per draw buffer
    /* 0x14 */ s16 count;          // ordering table length in words
    /* 0x16 */ u8 flags;
    /* 0x17 */ u8 depthShift;
    /* 0x18 */ DR_MODE drawAreaMode0;
    /* 0x24 */ DR_MODE drawAreaMode1;
    /* 0x30 */ DR_MODE drawOffsetMode0;
    /* 0x3C */ DR_MODE drawOffsetMode1;
    /* 0x48 */ BattleTilePacket tile0;
    /* 0x58 */ BattleTilePacket tile1;
} BattleSprite; // Size: 0x68

// The 0x9C-byte object BattleCreateObject allocates and BattleResetObject clears;
// src/battling/main/misc14.c declares the same record as Misc14ModelNode, and the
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
    /* 0x8C */ BattleListNode* pList;
    /* 0x90 */ BattleListNode* pNext;
    /* 0x94 */ BattleListNode* pHead;
    /* 0x98 */ u32 unk98;
} BattleMisc12Obj; // Size: 0x9C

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
extern s32 D_800927F0;
extern u8** g_BattleEntries;
extern BattleEntry g_BattleDrawBuffers[];

extern void ArchiveReadFileToBuffer(s32 index, void* pBuffer, u32 arg2, u32 flags);
extern void func_8004546C(void* pDrmode, void* pRect);
extern void func_80045534(void* pDrmode, RECT* pRect);

extern u8 D_8009A134[];
extern u16 D_8009A13C;
extern s16 D_8009A13E;
extern u16 D_8009A140;
extern s16 D_8009A142;
extern u8 D_8009A144;
extern u16 D_8009A234;
extern s16 D_8009A236;
extern u16 D_8009A238;
extern s16 D_8009A23A;
extern u8 D_8009A23C;
extern BattleTilePacket D_8009A1C0;
extern BattleTilePacket D_8009A2B8;

extern void BattleSetSlotBit(void);
extern s32 BattleTestSlotBit(s32 slot);
extern void BattleAppendExtraQueueEntry(void);
extern s32 BattleSetFlag10000IfAllSlotBitsSet(void);
extern void BattleConfigureScreenDisplays(s32, s32);
extern void BattleInitDrawEnvs(s32, s32);
extern BattleMisc12Obj* BattleResetObject(BattleMisc12Obj* p);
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
    func_80045534(&g_BattleDrawBuffers[0].drawEnv.dr_env, &g_BattleDrawBuffers[0].drawEnv.clip);
    func_80045534(&g_BattleDrawBuffers[1].drawEnv.dr_env, &g_BattleDrawBuffers[1].drawEnv.clip);
    SetDrawArea(&g_BattleDrawBuffers[0].drawAreaMode, &g_BattleDrawBuffers[0].drawEnv.clip);
    SetDrawArea(&g_BattleDrawBuffers[1].drawAreaMode, &g_BattleDrawBuffers[1].drawEnv.clip);
    func_8004546C(&g_BattleDrawBuffers[0].drawOffsetMode, (RECT*)&g_BattleDrawBuffers[0].drawEnv.ofs);
    func_8004546C(&g_BattleDrawBuffers[1].drawOffsetMode, (RECT*)&g_BattleDrawBuffers[1].drawEnv.ofs);
}

void BattleSetViewport(s32 a0, s32 a1) {
    SetGeomOffset(a0 / 2, a1 / 2);
    SetGeomScreen((a0 << 8) / a0);
    ModelSetScreenSize(a0, a1);
    BattleSetScaleMatrix(a0, a1);
}

void BattleRestoreDrawEnvs(void) {
    BattleInitDrawEnvs(g_BattleScreenWidth, g_BattleScreenHeight);
}

void BattleSetScreenResolution(s32 a0, s32 a1) {
    BattleConfigureScreenDisplays(a0, a1);
    BattleInitDrawEnvs(a0, a1);
}

void BattleInitSpritePrims(BattleSprite* p, s32 x, s32 y, s32 w, s32 h, s32 v) {
    RECT rect;
    RECT rect2;

    rect.x = x;
    rect.y = y;
    rect.w = w;
    rect.h = h;
    SetDrawArea(&p->drawAreaMode0, &rect);
    rect.y = y + v;
    SetDrawArea(&p->drawAreaMode1, &rect);
    rect2.x = x;
    rect2.y = y;
    func_8004546C(&p->drawOffsetMode0, &rect2);
    rect2.y = y + v;
    func_8004546C(&p->drawOffsetMode1, &rect2);
    p->tile0.len = 3;
    p->tile0.code = 0x60000000;
    p->tile0.x = 0;
    p->tile0.y = 0;
    p->tile0.w = w;
    p->tile0.h = h;
    p->tile1 = p->tile0;
    p->flags |= 0xC;
}

void BattleBuildScaledMatrixFromVectors(MATRIX* pMat, SVECTOR* pA, SVECTOR* pB, SVECTOR* pC) {
    g_BattleMatrixWorkVector.vx = pB->vx - pA->vx;
    g_BattleMatrixWorkVector.vy = pB->vy - pA->vy;
    g_BattleMatrixWorkVector.vz = pB->vz - pA->vz;
    g_BattleMatrixAxisY.vx = pC->vx;
    g_BattleMatrixAxisY.vy = pC->vy;
    g_BattleMatrixAxisY.vz = pC->vz;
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
    ApplyMatrix(pMat, pA, &g_BattleMatrixWorkVector);
    MulMatrix2(&g_BattleScaleMatrix, pMat);
    pMat->t[0] = -g_BattleMatrixWorkVector.vx;
    pMat->t[1] = -g_BattleMatrixWorkVector.vy;
    pMat->t[2] = -g_BattleMatrixWorkVector.vz;
}
/*@BattleSetMatrixFromPoints*/
void BattleSetMatrixFromPoints(BattleMisc12Owner* pOwner, VECTOR* pFrom, VECTOR* pTo) {
    SVECTOR scale;
    SVECTOR offset;
    SVECTOR zero;

    scale.vy = 0x1000;
    scale.vz = 0;
    scale.vx = 0;
    g_BattleViewOrigin = *pTo;
    offset.vx = pFrom->vx - pTo->vx;
    offset.vy = pFrom->vy - pTo->vy;
    offset.vz = pFrom->vz - pTo->vz;
    zero.vz = 0;
    zero.vx = 0;
    zero.vy = 0;
    BattleBuildScaledMatrixFromVectors(&pOwner->pData->matrix, &offset, &zero, &scale);
}
/*@@*/

BattleMisc12Obj* BattleResetObject(BattleMisc12Obj* p) {
    p->state = 0;
    p->pList = 0;
    p->pHead = 0;
    p->pNext = 0;
    p->pUpdate = 0;
    p->pData = 0;
    p->position.vz = 0;
    p->position.vy = 0;
    p->position.vx = 0;
    p->rotation.vz = 0;
    p->rotation.vy = 0;
    p->rotation.vx = 0;
    p->sourcePos.vz = 0;
    p->sourcePos.vy = 0;
    p->sourcePos.vx = 0;
    p->matrix = g_BattleBaseMatrix;
    p->rotMatrix = p->matrix;
    p->localMatrix = p->rotMatrix;
    return p;
}

void BattleCreateObject(void) {
    void* p;

    HeapSetCurrentContentType(8);
    p = HeapAlloc(sizeof(BattleMisc12Obj), 0);
    BattleResetObject(p);
}

void BattleAppendListEntry(BattleListNode* pList, BattleListNode* pNode) {
    BattleListNode* pTail;
    BattleListNode* pCur;

    pNode->pList = pList;
    pTail = pList->pHead;
    if (pTail == 0) {
        pList->pHead = pNode;
        return;
    }
    pCur = pTail;
    while (pCur->pNext != 0) {
        pCur = pCur->pNext;
    }
    pCur->pNext = pNode;
}

void BattleRemoveListEntry(BattleListNode* pNode) {
    BattleListNode* pList;
    BattleListNode* pPrev;
    BattleListNode* pCur;

    if (pNode == 0) {
        return;
    }
    pList = pNode->pList;
    if (pList == 0) {
        return;
    }
    pNode->pList = 0;
    pPrev = pList->pHead;
    if (pPrev == 0) {
        return;
    }
    if (pPrev == pNode) {
        pList->pHead = pNode->pNext;
    } else {
        pCur = pPrev;
        if (pCur->pNext != pNode) {
            do {
                pCur = pCur->pNext;
            } while (pCur->pNext != pNode);
        }
        pCur->pNext = pNode->pNext;
    }
    pNode->pNext = 0;
}
