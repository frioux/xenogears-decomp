#include "common.h"
#include "psyq/libgte.h"
#include "psyq/libgpu.h"
#include "psyq/inline_c.h"
#include "system/memory.h"

// The block BattleCreateWorkNode hangs off a heap node; BattleFreeWorkBlock releases it.
typedef struct WorkBlock WorkBlock;
struct WorkBlock {
    /* 0x0 */ s16 count;
    /* 0x2 */ u16 polyCount;
    /* 0x4 */ u32 pVertices;
    /* 0x8 */ void* pMem;
    /* 0xC */ void* pData;
    /* 0x10 */ void* pDelayedMem;
    /* 0x14 */ void* pDelayedMemEnd;
}; // Size: 0x18

// A 16-byte heap node allocated by BattleCreateWorkNode.
typedef struct HeapNode {
    /* 0x0 */ s32 type;
    /* 0x4 */ void* pOwner;
    /* 0x8 */ void* pWork;
    /* 0xC */ WorkBlock* pBlock;
} HeapNode; // Size: 0x10

// One 8-byte vertex run of a packet node: four vertex indices into the model's
// vertex array (func_8008C4B0/620 scale each by 8). The triangle path reads
// v0..v2, the quad path all four.
typedef struct {
    /* 0x0 */ u16 v0;
    /* 0x2 */ u16 v1;
    /* 0x4 */ u16 v2;
    /* 0x6 */ u16 v3;
} VertexIndexSet; // Size: 0x8

// One entry of the packet list at g_BattlePacketNodeCursor: a flag byte and a count, then
// count 8-byte vertex runs immediately after this 4-byte header.
typedef struct {
    /* 0x0 */ u8 flags;
    /* 0x1 */ u8 pad1; // alignment before the count halfword; no reader touches it
    /* 0x2 */ s16 count;
    /* 0x4 */ VertexIndexSet verts[0];
} PacketNode; // Size: 0x4

// The work data a model block holds at +0x14: the counts BattleInitWorkBlock
// turns into delayed prims, and the head of the packet list.
typedef struct {
    /* 0x00 */ u8 unk0[0x2];
    /* 0x02 */ u16 count;
    /* 0x04 */ u16 polyCount;
    /* 0x06 */ u16 nodeCount;
    /* 0x08 */ u32 pVertices;
    /* 0x0C */ u8 unkC[0x4];
    /* 0x10 */ PacketNode* pNodes;
} WorkData; // Size: 0x14

// A model's render record (model block +0xC): the vertex count and pointer,
// the transform data and one packet pointer per on-screen copy, which
// g_BattleDrawBufferIndex indexes.
typedef struct {
    /* 0x00 */ u8 unk0[0x2];
    /* 0x02 */ u16 count;
    /* 0x04 */ u8 unk4[0x4];
    /* 0x08 */ void* pVerts;
    /* 0x0C */ WorkData* pData;
    /* 0x10 */ void* pPackets[1];
} RenderRecord; // Size: 0x14

// A model's sub-part (model block +0x4); its +4 slot is the address of the
// part's flags word.
typedef struct {
    /* 0x0 */ u8 unk0[0x4];
    /* 0x4 */ s32* pFlags;
} ModelPart; // Size: 0x8

// The model data block a tree node points at (node +0x4): its type word, the
// sub-part, the render record and the work data.
typedef struct {
    /* 0x00 */ s32 type;
    /* 0x04 */ ModelPart* pPart;
    /* 0x08 */ u8 unk8[0x4];
    /* 0x0C */ RenderRecord* pRender;
    /* 0x10 */ u8 unk10[0x4];
    /* 0x14 */ WorkData* pWorkData;
} ModelBlock; // Size: 0x18

// A node of the object tree BattleInitObjectTree builds: its model block and
// the two children the tree is walked through.
typedef struct ObjectNode ObjectNode;
struct ObjectNode {
    /* 0x00 */ s32 type;
    /* 0x04 */ ModelBlock* pModel;
    /* 0x08 */ u8 unk8[0x88];
    /* 0x90 */ ObjectNode* pChild90;
    /* 0x94 */ ObjectNode* pChild94;
}; // Size: 0x98

// An effect vertex as the trail code reads it: three u16 coordinates (the
// original loads them with lhu even where a SVECTOR would fit).
typedef struct {
    /* 0x0 */ u16 vx;
    /* 0x2 */ u16 vy;
    /* 0x4 */ u16 vz;
    /* 0x6 */ u16 pad6;
} EffectVert; // Size: 0x8

// A quad trail effect: v0 is the vertex the caller writes each frame, v1..v3
// the trail, and then one LINE_F4 packet per on-screen copy.
typedef struct {
    /* 0x00 */ EffectVert v0;
    /* 0x08 */ u8 unk8[0x8];
    /* 0x10 */ EffectVert v1;
    /* 0x18 */ EffectVert v2;
    /* 0x20 */ EffectVert v3;
    /* 0x28 */ LINE_F4 prim[2];
} QuadTrail; // Size: 0x60

// A triangle trail effect: the same layout one packet shorter.
typedef struct {
    /* 0x00 */ EffectVert v0;
    /* 0x08 */ u8 unk8[0x8];
    /* 0x10 */ EffectVert v1;
    /* 0x18 */ EffectVert v2;
    /* 0x20 */ LINE_F3 prim[2];
} TriTrail; // Size: 0x50

// A two-vertex line trail effect.
typedef struct {
    /* 0x00 */ EffectVert v0;
    /* 0x08 */ u8 unk8[0x8];
    /* 0x10 */ EffectVert v1;
    /* 0x18 */ LINE_F2 prim[2];
} LineTrail; // Size: 0x38

// A 0x10-byte tile packet with an explicit width and height (the SDK's
// TILE_16 leaves those out, this one is written by BattleInitSpritePrim).
typedef struct {
    /* 0x0 */ u_long tag;
    /* 0x4 */ u_char r0, g0, b0, code;
    /* 0x8 */ short x0, y0;
    /* 0xC */ short w, h;
} TilePrim; // Size: 0x10

// A sprite effect: one tile packet per on-screen copy.
typedef struct {
    /* 0x00 */ EffectVert v0;
    /* 0x08 */ u8 unk8[0x8];
    /* 0x10 */ TilePrim prim[2];
} SpriteTrail; // Size: 0x30

// The record a prim copies its colour from; only the three colour bytes at
// +0x74 are read by this unit, the real structure is longer.
typedef struct {
    /* 0x00 */ u8 unk0[0x74];
    /* 0x74 */ u8 r0;
    /* 0x75 */ u8 g0;
    /* 0x76 */ u8 b0;
} EffectSource; // Size: 0x77+

extern s32 g_BattleObjectTreeNodeCount;
extern void* g_BattleObjectTreeRoot;
extern void* BattleCreateObjectTree(ObjectNode* pNode, void* pArg);
extern s32 BattleCreateObject(void);
extern void BattleAppendListEntry(s32 handle, void* pNode);
extern void BattleInitWorkBlock(WorkBlock* pBlock, WorkData* pData);
extern s32 rand(void);
extern u8 g_BattleDrawBufferIndex;
extern u_long* g_BattleCurrentOrderingTable;
extern void* g_pCurModelPacket;
extern void* g_pCurModelVertices;
extern void* g_BattleCurOrderingTableCursor;
extern s32 g_BattleFramePolyCount;
extern void* g_BattlePacketNodeCursor;
extern void func_8008BD70(WorkData* pData, void* pPacket, void* pUnk, void* pVertices);
extern void func_8008C620(VertexIndexSet* pVerts, s16 n);
extern void func_800732AC(void* pDst, void* pSrc, s32 n);
extern void func_8008C4B0(VertexIndexSet* pVerts, s16 n);
extern void func_800316C0(void* pOT, void* pPrim);
extern void func_80031750(void* pOT, void* pPrim);
extern VECTOR g_BattleShadowPlaneNormal;
extern s32 D_8009A2CC;
extern s32 D_8009A2D0;
extern void func_8008C3A8(SVECTOR* pSrc, SVECTOR* pDst, s32 n);
extern void func_80031804(void* pOT, void* pPrim);
extern EffectVert* g_BattleScratchViewOrigin;
extern SVECTOR* g_BattleTrailVertScratch;
extern void func_80031708(void* pOT, void* pPrim);
// An 8-byte, byte-aligned chunk: assigning one copies 8 bytes with lwl/lwr.
typedef struct {
    u8 unk[8];
} Bytes8;

// A word-aligned 16-byte chunk: assigning one copies it with four lw/four sw.
typedef struct {
    s32 unk[4];
} Words4; // Size: 0x10

typedef struct {
    s32 unk[3];
} Words3; // Size: 0xC

typedef struct {
    s32 unk[2];
} Words2; // Size: 0x8

INCLUDE_ASM("asm/battling/nonmatchings/main/misc15", func_8008BC04);
void BattleProjectShadowVerts(RenderRecord* pRecord, u8* pDst) {
    VECTOR vec;
    VECTOR vecUnused;

    vec.vx = -8;
    vec.vy = -8;
    vec.vz = -16;
    VectorNormal(&vec, &g_BattleShadowPlaneNormal);
    g_BattleShadowPlaneNormal.vx <<= 4;
    g_BattleShadowPlaneNormal.vy <<= 4;
    g_BattleShadowPlaneNormal.vz <<= 4;
    func_8008C3A8(pRecord->pVerts, pDst, pRecord->count);
}

// Submits every packet run of a model block, leaving the cursor after the last one.
void func_8008BD70(WorkData* pData, void* pPacket, void* pUnk, void* pVertices) {
    s32 i;
    PacketNode* pNode;

    i = pData->nodeCount;
    g_BattlePacketNodeCursor = pData->pNodes;
    g_BattleFramePolyCount += pData->polyCount;
    g_pCurModelPacket = pPacket;
    g_BattleCurOrderingTableCursor = pUnk;
    g_pCurModelVertices = pVertices;
    while (--i != -1) {
        pNode = g_BattlePacketNodeCursor;
        g_BattlePacketNodeCursor = pNode->verts;
        if (pNode->flags & 8) {
            func_8008C620(pNode->verts, pNode->count);
        } else {
            func_8008C4B0(pNode->verts, pNode->count);
        }
        g_BattlePacketNodeCursor = (VertexIndexSet*)g_BattlePacketNodeCursor + pNode->count;
    }
}


void BattleInitWorkBlock(WorkBlock* pBlock, WorkData* pData) {
    s32 i;
    s32 j;
    s32 n;
    s32 sumA;
    s32 sumB;
    VertexIndexSet* pMem;
    u8* pBuf;
    POLY_F4* pQuad;
    POLY_F3* pTri;
    PacketNode* pNode;

    pBlock->count = pData->count;
    pBlock->polyCount = pData->polyCount;
    pBlock->pVertices = pData->pVertices;
    pBlock->pData = pData;
    g_BattlePacketNodeCursor = pData->pNodes;
    HeapSetCurrentContentType(0x13);
    pMem = HeapAlloc(pBlock->count * sizeof(VertexIndexSet), 2);
    i = pBlock->count;
    pBlock->pMem = pMem;
    while (--i != -1) {
        pMem->v1 = 0;
        pMem++;
    }
    HeapSetCurrentContentType(5);
    sumA = 0;
    sumB = 0;
    i = pData->nodeCount;
    while (--i != -1) {
        pNode = g_BattlePacketNodeCursor;
        g_BattlePacketNodeCursor = pNode->verts;
        if (pNode->flags & 8)
            sumB += pNode->count;
        else
            sumA += pNode->count;
        g_BattlePacketNodeCursor = (VertexIndexSet*)g_BattlePacketNodeCursor + pNode->count;
    }
    i = sumA * sizeof(POLY_F3) + sumB * sizeof(POLY_F4);
    pBuf = HeapAlloc(i * 2, 2);
    pBlock->pDelayedMem = pBuf;
    pBlock->pDelayedMemEnd = pBuf + i;
    j = pData->nodeCount;
    g_BattlePacketNodeCursor = pData->pNodes;
    while (--j != -1) {
        pNode = g_BattlePacketNodeCursor;
        g_BattlePacketNodeCursor = pNode->verts;
        if (pNode->flags & 8) {
            n = pNode->count;
            while (--n != -1) {
                pQuad = (POLY_F4*)pBuf;
                pBuf[3] = 5;
                *(u32*)&pQuad->r0 = 0x28403030;
                pBuf += sizeof(POLY_F4);
            }
        } else {
            n = pNode->count;
            while (--n != -1) {
                pTri = (POLY_F3*)pBuf;
                pBuf[3] = 4;
                *(u32*)&pTri->r0 = 0x20403030;
                pBuf += sizeof(POLY_F3);
            }
        }
        g_BattlePacketNodeCursor = (VertexIndexSet*)g_BattlePacketNodeCursor + pNode->count;
    }
    func_800732AC(pBlock->pDelayedMemEnd, pBlock->pDelayedMem, i);
}
void BattleAttachWorkNode(HeapNode* pNode, void* pOwner) {
    pNode->type = 5;
    pNode->pOwner = pOwner;
}
HeapNode* BattleCreateWorkNode(ObjectNode* pOwner) {
    HeapNode* pNode;
    s32 type;
    void* pWork;

    HeapSetCurrentContentType(7);
    pNode = HeapAlloc(0x10, 2);
    type = pOwner->type;
    pWork = g_BattleObjectTreeRoot;
    pNode->pOwner = pOwner;
    pNode->pBlock = NULL;
    pNode->type = type;
    pNode->pWork = pWork;
    return pNode;
}
void BattleFreeWorkBlock(HeapNode* pNode) {
    WorkBlock* pBlock = pNode->pBlock;

    if (pBlock != NULL) {
        if (pBlock->pMem != NULL)
            HeapFree(pBlock->pMem);
        if (pBlock->pDelayedMem != NULL)
            HeapDelayedFree(pBlock->pDelayedMem, 2);
        HeapFree(pBlock);
    }
}
void* BattleCreateObjectTree(ObjectNode* pNode, void* pArg) {
    void* pWork;
    HeapNode* pHeapNode;
    WorkBlock* pBlock;
    WorkData* pData;
    ObjectNode* pChild;

    HeapSetCurrentContentType(6);
    pWork = (void*)BattleCreateObject();
    pHeapNode = BattleCreateWorkNode(pNode);
    BattleAttachWorkNode(pWork, pHeapNode);
    if (pHeapNode->type == 1) {
        pData = pNode->pModel->pWorkData;
        HeapSetCurrentContentType(5);
        pBlock = HeapAlloc(0x18, 2);
        pHeapNode->pBlock = pBlock;
        BattleInitWorkBlock(pBlock, pData);
    }
    pChild = pNode->pChild94;
    g_BattleObjectTreeNodeCount++;
    if (pChild != NULL)
        BattleAppendListEntry((s32)pWork, BattleCreateObjectTree(pChild, pWork));
    if (pNode->pChild90 != NULL)
        BattleAppendListEntry((s32)pArg, BattleCreateObjectTree(pNode->pChild90, pArg));
    return pWork;
}
void BattleResetObjectCountAndCreateTree(void* pWork) {
    g_BattleObjectTreeNodeCount = 0;
    BattleCreateObjectTree(pWork, NULL);
}
void BattleInitObjectTree(void* pWork) {
    g_BattleObjectTreeRoot = pWork;
    BattleResetObjectCountAndCreateTree(pWork);
}
void BattleQueueNodePrims(ObjectNode* pNode) {
    ModelBlock* pModel;
    ModelPart* pPart;
    RenderRecord* pRender;

    pModel = pNode->pModel;
    if (pModel->type == 1) {
        pPart = pModel->pPart;
        if ((*pPart->pFlags & 1) == 0) {
            pRender = pModel->pRender;
            func_8008BD70(pRender->pData, pRender->pPackets[g_BattleDrawBufferIndex],
                          g_BattleCurrentOrderingTable + 1, pRender->pVerts);
        }
    }
    if (pNode->pChild94 != NULL)
        BattleQueueNodePrims(pNode->pChild94);
    if (pNode->pChild90 != NULL)
        BattleQueueNodePrims(pNode->pChild90);
}
// Best C match, 82.47% (our 268 bytes against retail 264 = 0x108, 65 vs 66 insns, frame 0 both).
// Settled in this body, each measured, keep them:
//   - the if body is spelled vx FIRST and the MAC3 read AFTER it. With gte_stmac3_val(z) as the first
//     statement the volatile-asm read sits in the beqz delay slot as a nop and the whole loop is 76.55;
//     vx first pulls mult x,ty into that slot exactly as retail has it: 80.03.
//   - the shared tail order is n--; pSrc++; pDst++;  that reproduces retail zero-exit arm byte for byte
//     (addiu a2,-1 / addiu a0,8 / bnez / slot addiu a1,8): 80.52 (pDst++,pSrc++,n-- was 80.03).
//   - the second numerator MUST be the double negation -(-z * ty + tz * y): retail is negu t7,t3 /
//     mult t7,t5 / addu / negu, and the plain (z * ty - tz * y) gives a single subu: 80.52 -> 82.47.
// Measured dead, do not redo: -O3 (puts the MAC3 read after the vx store, same as ours), -fschedule-insns
// and -fschedule-insns2 (byte-identical: the gte asm blocks pin every block), and
// --aspsx-version=2.40, which is byte-identical too, so the extra nops are NOT maspsx nop_mflo_mfhi.
// A body that splits the first numerator (num = x * ty; gte_stmac3_val(z); pDst->vx = (num - tx*y)/den;)
// puts the MAC3 read at retail position and measures 82.18% at retail exact 264 bytes - the closest byte
// match, one nop short of it. Keep either; they differ by 0.29 points.
// Residual, all of it one mechanism: retail DUPLICATED this loop latch into the nonzero arm and reorg
// then filled the arm delay slots with the loop updates (addiu a1,8 after the MAC3 read, addiu a2,-1 and
// addiu a0,8 between the second numerator mults and the div), which is why retail has 66 insns and we
// have 65 and why our nops sit exactly where retail has those increments. No source shape measured here
// splits a join block, so this is the same ROTATED_ENTRY / latch-copy class the neighbour park recorded
// (round 398). Second-order: retail stores at -8/-4(a1) on a pre-incremented pointer, we store at 0/4.
// Round 761 (this lane) attacked the duplicated latch directly; both shapes are worse, so the latch copy
// really is out of C's reach and this park is the ceiling:
//  - per-arm tail with DIFFERENT increment orders (replace the shared tail with pDst++; n--; pSrc++; in
//    the nonzero arm and n--; pSrc++; pDst++; in the zero arm): the incs are independent, so gcc
//    reorders them identically and threads the nonzero arm's tail into the zero arm's loop test
//    (j into that test, one shared exit): 79.44% / 276 bytes / 67 insns.
//  - retail's PRE-INCREMENTED STORE is reachable: `pDst++; pDst[-1].vx = ...; pDst[-1].vz = ...;` gives
//    exactly retail's sh -8(a1) / sh -4(a1) (reorg then leaves the addiu a1,8 after the mflo instead of
//    before the store), but the arm still threads into the zero arm's test: 77.05% / 280 / 68 insns.
//    So the -8/-4 offsets and the latch copy are one mechanism, not two: they both need the nonzero arm
//    to keep its own copy of `n--; pSrc++; pDst++; if (n) goto top;`, which gcc only emits when the two
//    copies cannot be cross-jumped - and any spelling that differs enough to block the merge also differs
//    in instruction count the other way.
// Round 768 attacked the latch copy with the round-570 cross-jump breaker and found the exact half that is
// reachable and the half that is not. Giving the nonzero arm its OWN destination pointer
// (`SVECTOR* pOut = pDst; pOut->vx = ...; gte_stmac3_val(z); pOut->vz = ...; pOut++; n--; pSrc++; pDst = pOut;`)
// or a redundant `continue` after the arm's own `n--; pSrc++; pDst++;` DOES stop find_cross_jump from merging
// the increments - the then arm keeps its own `addiu a2,-1 / addiu a0,8` - but gcc then THREADS the arm's
// test into the surviving copy, so its block ends `j <zero-arm test>` instead of retail's `bnez a2,top` +
// `jr ra`: 68 insns / 276 bytes at 79.44% (pOut form, then-arm `addiu a1,a1,8` last) and 77.64% (pOut form
// with `pOut++` first, and the redundant-continue form). So the missing piece is a distinguishable rtx in the
// TEST+EXIT pair, and both arms test the same `n`, so no source spelling produces one; the increments alone
// are breakable and the test is not. Also measured this round: a `do { } while (0);` barrier before the
// per-arm tail (79.36 / 276 / 67, still one shared test; the barrier's presence also hoists a dead
// `addiu a2,-1 / addiu a2,1` pair into the first beqz slot), and the split-numerator body re-confirmed at
// 82.18% / 264 bytes = retail's exact size / 65 insns (one retail instruction is a nop in it, so it links
// short too - keep it as the byte-exact alternative if a later round wants to build on retail's size).
// Proposed name: BattleProjectVertsToShadowPlane.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battling/nonmatchings/main/misc15", func_8008C3A8);
#else
void func_8008C3A8(SVECTOR* pSrc, SVECTOR* pDst, s32 n) {
    s32 tx;
    s32 ty;
    s32 tz;
    s32 x;
    s32 y;
    s32 z;
    s32 den;

    gte_ld3_gpr(tx, ty, tz, &g_BattleShadowPlaneNormal);
    gte_ldv0(pSrc);
    pSrc++;
    do {
        gte_nop();
        gte_mvmva_b(1, 0, 0, 0, 0);
        gte_nop();
        gte_ldv0(pSrc);
        gte_stmac2_val(y);
        gte_stmac1_val(x);
        den = ty - y;
        if (den != 0) {
            pDst->vx = (x * ty - tx * y) / den;
            gte_stmac3_val(z);
            pDst->vz = -(-z * ty + tz * y) / den;
        }
        n--;
        pSrc++;
        pDst++;
    } while (n != 0);
}
#endif

INCLUDE_ASM("asm/battling/nonmatchings/main/misc15", func_8008C4B0);
INCLUDE_ASM("asm/battling/nonmatchings/main/misc15", func_8008C620);
void BattleShiftQuad4Verts(QuadTrail* pTrail) {
    *(Bytes8*)&pTrail->v3 = *(Bytes8*)&pTrail->v0;
    *(Bytes8*)&pTrail->v2 = *(Bytes8*)&pTrail->v3;
    *(Bytes8*)&pTrail->v1 = *(Bytes8*)&pTrail->v2;
}
void BattleInitQuad4Prim(QuadTrail* pTrail, EffectSource* pSrc) {
    pTrail->prim[0].code = 0x4C;
    setlen(&pTrail->prim[0], 6);
    pTrail->prim[0].pad = 0x55555555;
    pTrail->prim[0].code |= 2;
    pTrail->prim[0].r0 = pSrc->r0;
    pTrail->prim[0].g0 = pSrc->g0;
    pTrail->prim[0].b0 = pSrc->b0;
    *(Words4*)&pTrail->prim[1].tag = *(Words4*)&pTrail->prim[0].tag;
    *(Words3*)&pTrail->prim[1].x2 = *(Words3*)&pTrail->prim[0].x2;
}
void BattleAddQuad4Prim(QuadTrail* pTrail, u8* pOT) {
    long local[2];
    LINE_F4* pPrim;
    s32 otz;

    pPrim = &pTrail->prim[g_BattleDrawBufferIndex];
    otz = RotTransPers4((SVECTOR*)&pTrail->v0, (SVECTOR*)&pTrail->v1, (SVECTOR*)&pTrail->v2,
                        (SVECTOR*)&pTrail->v3, (long*)&pPrim->x0, (long*)&pPrim->x1,
                        (long*)&pPrim->x2, (long*)&pPrim->x3, local, local);
    *(Bytes8*)&pTrail->v3 = *(Bytes8*)&pTrail->v2;
    *(Bytes8*)&pTrail->v2 = *(Bytes8*)&pTrail->v1;
    *(Bytes8*)&pTrail->v1 = *(Bytes8*)&pTrail->v0;
    func_80031750(pOT + ((otz >> 2) << 2), pPrim);
}
void BattleShiftTri3Verts(TriTrail* pTrail) {
    *(Bytes8*)&pTrail->v2 = *(Bytes8*)&pTrail->v0;
    *(Bytes8*)&pTrail->v1 = *(Bytes8*)&pTrail->v2;
}
void BattleInitTri3Prim(TriTrail* pTrail, EffectSource* pSrc) {
    pTrail->prim[0].code = 0x48;
    setlen(&pTrail->prim[0], 5);
    pTrail->prim[0].pad = 0x55555555;
    pTrail->prim[0].code |= 2;
    pTrail->prim[0].r0 = pSrc->r0;
    pTrail->prim[0].g0 = pSrc->g0;
    pTrail->prim[0].b0 = pSrc->b0;
    *(Words4*)&pTrail->prim[1].tag = *(Words4*)&pTrail->prim[0].tag;
    *(Words2*)&pTrail->prim[1].x2 = *(Words2*)&pTrail->prim[0].x2;
}
void BattleAddTri3Prim(TriTrail* pTrail, u8* pOT) {
    EffectVert* pRef;
    LINE_F3* pPrim;
    s32 i;
    long otz;

    pRef = g_BattleScratchViewOrigin;
    g_BattleTrailVertScratch[0].vx = pTrail->v0.vx - pRef->vx;
    g_BattleTrailVertScratch[0].vy = pTrail->v0.vy - pRef->vy;
    g_BattleTrailVertScratch[0].vz = pTrail->v0.vz - pRef->vz;
    g_BattleTrailVertScratch[1].vx = pTrail->v1.vx - pRef->vx;
    g_BattleTrailVertScratch[1].vy = pTrail->v1.vy - pRef->vy;
    g_BattleTrailVertScratch[1].vz = pTrail->v1.vz - pRef->vz;
    g_BattleTrailVertScratch[2].vx = pTrail->v2.vx - pRef->vx;
    g_BattleTrailVertScratch[2].vy = pTrail->v2.vy - pRef->vy;
    g_BattleTrailVertScratch[2].vz = pTrail->v2.vz - pRef->vz;
    gte_ldv3c(g_BattleTrailVertScratch);
    gte_rtpt();
    i = g_BattleDrawBufferIndex;
    *(Bytes8*)&pTrail->v2 = *(Bytes8*)&pTrail->v1;
    *(Bytes8*)&pTrail->v1 = *(Bytes8*)&pTrail->v0;
    pPrim = &pTrail->prim[i];
    gte_stsxy3(&pPrim->x0, &pPrim->x1, &pPrim->x2);
    gte_stszotz(&otz);
    func_80031708(pOT + ((otz >> 2) << 2), pPrim);
}
void BattleShiftLine2Verts(LineTrail* pTrail) {
    *(Bytes8*)&pTrail->v1 = *(Bytes8*)&pTrail->v0;
}
void BattleInitLine2Prim(LineTrail* pTrail, EffectSource* pSrc) {
    setlen(&pTrail->prim[0], 3);
    pTrail->prim[0].code = 0x42;
    pTrail->prim[0].r0 = pSrc->r0;
    pTrail->prim[0].g0 = pSrc->g0;
    pTrail->prim[0].b0 = pSrc->b0;
    *(Words4*)&pTrail->prim[1].tag = *(Words4*)&pTrail->prim[0].tag;
}
void BattleAddLine2Prim(LineTrail* pTrail, u8* pOT) {
    long local[2];
    LINE_F2* pPrim;
    s32 otz;

    pPrim = &pTrail->prim[g_BattleDrawBufferIndex];
    otz = RotTransPers3((SVECTOR*)&pTrail->v0, (SVECTOR*)&pTrail->v1, (SVECTOR*)local,
                        (long*)&pPrim->x0, (long*)&pPrim->x1,
                        local, local, local);
    *(Bytes8*)&pTrail->v1 = *(Bytes8*)&pTrail->v0;
    func_800316C0(pOT + ((otz >> 2) << 2), pPrim);
}
void BattleNoOpVertexShift(void) {
}
void BattleInitSpritePrim(SpriteTrail* pTrail, EffectSource* pSrc) {
    s16 n;

    setlen(&pTrail->prim[0], 3);
    pTrail->prim[0].code = 0x62;
    n = rand() % 2 + 2;
    pTrail->prim[0].h = n;
    pTrail->prim[0].w = n * 2;
    pTrail->prim[0].r0 = pSrc->r0;
    pTrail->prim[0].g0 = pSrc->g0;
    pTrail->prim[0].b0 = pSrc->b0;
    *(Words4*)&pTrail->prim[1].tag = *(Words4*)&pTrail->prim[0].tag;
}
void BattleAddSpritePrim(SpriteTrail* pTrail, u8* pOT) {
    SVECTOR vec;
    EffectVert* pRef;
    TilePrim* pPrim;
    long sxy;
    s32 otz;

    pRef = g_BattleScratchViewOrigin;
    vec.vx = pTrail->v0.vx - pRef->vx;
    vec.vy = pTrail->v0.vy - pRef->vy;
    vec.vz = pTrail->v0.vz - pRef->vz;
    gte_ldv0(&vec);
    gte_rtps();
    pPrim = &pTrail->prim[g_BattleDrawBufferIndex];
    gte_stsxy2(&pPrim->x0);
    gte_stszotz(&sxy);
    otz = sxy;
    func_80031804(pOT + ((otz >> 2) << 2), pPrim);
}
