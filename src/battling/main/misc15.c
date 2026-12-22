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
// PARKED 93.67% (228 bytes vs retail's 220, 57 vs 55 insns, frame 40 with vars=8 against retail's 32/0).
// The residual is the loop ENTRY shape only. Retail computes i = count - 1 in the
// preheader and js straight to the single bottom test, sharing one
// sw g_BattlePacketNodeCursor between the preheader and the latch; cc1 duplicates the
// loop exit test instead, so the preheader gets its own test plus its own cursor store. That is
// the g-rotated-entry-j-to-bottom-test lever (round 398: unreachable from while, for,
// do-while, guarded do-while and goto-check shapes under 2.6.0, 2.7.2 and 2.7.2-cdk), so
// park on this shape and report ROTATED_ENTRY.
// Measured equal to this body (93.67): i-- inside both arms, one i-- after the if/else,
// for (; i != -1; i--) - reorg copies a single decrement into BOTH jal delay slots, so the
// two-arm spelling is not load-bearing. Lower: plain do-while 89.73 (224 bytes, no entry
// test), i-- before the if/else 90.40, cdk 93.82, -O3 93.67.
// Round 485 re-measures, all with retail's 55-insn body shape and this prototype:
//  - g-unrotated-top-tested-loop's `while (1) { if (--i == -1) break; }` (i = nodeCount)
//    DOES stop the duplicate: frame is retail's 32/0 and the size is retail's exact 232,
//    but the source-order test at the body top costs 3 insns -> 81.64% / 58 insns.
//  - `i = nodeCount; while (--i != -1)` also reaches frame 32/0 and the neighbour
//    BattleInitWorkBlock's shape, but adds `li -1 / beq / nop` at the entry: 87.64% / 236.
//  - moving the `g_BattlePacketNodeCursor = pData->pNodes` store to the last preheader
//    statement (retail stores it inside the shared block) costs the frameless prologue
//    back: 91.13% / 228 / frame 40. Original statement order is the best of the three.
// So retail's single bottom test is reached by refusal of the entry duplication, which no
// source shape reaches while keeping the fold of `count - 1 == -1` into `beqz count`
// (the fold is what keeps this body down to one extra test instead of three insns).
// Round 583: the whole preheader can be brought to retail's order - `i = *(u16*)(pData + 6);`
// first, then a `pNode = *(u8**)(pData + 0x10);` local, the other stores, and `i--` as the
// last statement before the loop - and that DOES give retail's frame 32/0 (the 8 dead local
// bytes go away), but the entry then becomes copy_loop_headers' full `li -1 / sw cursor / beq`
// copy of the header: 88.55% / 236 / 59 insns. Dropping the `pNode` local from that shape
// re-measures the note's 91.13 case exactly. So retail's frame and its folded two-insn entry
// are mutually exclusive from C, which is the same threading pass as the bottom test: the
// frame is a consequence of the duplication, not a separate residual. (4 runs, no new best.)
// Round 634: base re-measured 93.67% / 228 / 57 / frame 40 (two runs). A 16-bit counter
// (`u16 i = *(u16*)(pData + 6) - 1; while (i != 0xFFFF)`) does reach retail's frame 32/0 -
// so the frame is NOT purely a consequence of the entry duplication - but the compare then
// cannot fold: `andi s1,0xffff / li v0,0xffff / bne` at both tests: 83.00% / 244 / 61 insns.
// The first parameter is u8* on purpose: written as WorkData* pData with
// pData->nodeCount / pNodes / polyCount the same body measures 90.49 at the same 228
// bytes, because the typed load changes the preheader DAG. BattleQueueNodePrims (the
// caller) still reads 100.00% with this prototype.
// Round 663: base re-measured 93.67% / 228 bytes / 57 insns / frame 40 (retail is
// 220 bytes / 55 insns / frame 32, ra,s1,s0 at 0x18/0x14/0x10).
// NEW, best structural lead: a GOTO-TEST loop that keeps BOTH source cursor stores
// (preheader `g_BattlePacketNodeCursor = pNodes;` plus the latch store, with
// `goto test;` / `test: if (i != -1) goto body;`) reaches retail's EXACT frame 32/0,
// retail's entry (`j` with `addiu s1,s1,-1` in the slot) AND keeps the body's
// `lui/lw/nop/addiu` reload of the cursor: 91.36% / 228 / 57, only 2 insns over.
// Those 2 insns are the preheader store: retail shares ONE store between the entry
// edge and the latch (a jump-level dedup of two identical `sw $v1,global`), and its
// preheader load is `lw v1,16(a0)` while every spelling measured here puts pNodes in
// `$v0` and the latch value in `$v1`, so the two stores are never the same
// instruction. Moving that store to the last preheader statement re-schedules the
// load instead: 88.64 / 228 / 57.
// A phi spelling (loop-carried `u8* pNext`, one store in the shared block) also gives
// frame 32/0 and retail's entry, but cse forwards pNext into the body's reload and
// drops retail's 4 reload instructions: 81.80 / 204 / 51.
// Four runs, no new best; the residual is the shared store, i.e. ROTATED_ENTRY.
// Round 682 CLOSED the structural residual: combining the goto-test shape above with the
// loop-carried pNext store (one variable assigned in the preheader AND at the latch, so
// jump.c cross-jumps the two `sw` into retail's single shared store) reaches retail's
// 55 insns / 220 bytes / frame 32 exactly, with retail's entry, its shared store and its
// body reload. 95.82%. What is left is register choice only: pNext is allocated $t0 where
// retail uses $v1, so the latch is `addu t0,v1,v0` + `sw t0` + `li v0,-1` after the store
// instead of retail's `addu v1,v1,v0` + `li v0,-1` + `sw v1`, and the preheader load is
// `lw t0,16(a0)` / `lhu v1,4(a0)` where retail has `lw v1,16(a0)` / `lhu a0,4(a0)`.
// (Swapping the two locals' declaration order measures identically.) One `v1` assignment
// would fix both halves at once; nothing written so far moves it off $t0.
// Typed with WorkData* the same body measures 95.82 too (no change), so the park below is
// in the realistic form; the caller BattleQueueNodePrims stays 100.00 either way.
// Round 702 re-measured 95.82 / 220 bytes / 55 insns twice and put `-dl -dg` on the body,
// which names the residual: local-alloc assigns the `lhu` polyCount value $v1 in the
// preheader and holds it, so the cross-jumped cursor allocno cannot take $v1 and
// global-alloc walks on to $t0 (its recorded preference is $a0, which the body's
// `pNode + 4` store owns). Retail's polyCount is $a0 - `lhu a0,4(a0)`, the dying base - and
// its cursor $v1. No source spelling selects that pair: the qty order and the
// REG_ALLOC_ORDER walk do, and $a0 only reaches the `zero_extend` when $v1 is already taken.
// Measured this round, all at 12 differing lines: giving the preheader its own cursor
// variable (both values block-local qty) DOES hand it the dying $a0, but the two `sw` then
// stop cross-jumping - 88.82 / 228 / 57. Moving the polyCount add, the pNodes assignment and
// its store to any other preheader position is byte-identical at 95.82, so post-reload
// scheduling owns that order. Five runs, no new best; report REGALLOC_TIE_VCURSOR.
// PARKED 95.82% (220 bytes = retail's exact size, 55 insns, frame 32, ra/s1/s0 at
// 0x18/0x14/0x10). The residual is ONE register plus the sw/li order it implies:
// retail's cursor pseudo is $v1 (`lw v1,16(a0)` in the preheader, `addu v1,v1,v0` +
// `li v0,-1` + `sw v1` in the shared test block) and its polyCount lhu takes the dying
// base, `lhu a0,4(a0)` + `addu v0,v0,a0`; our compile puts the cursor in $t0 and the
// lhu in $v1 (`lw t0,16(a0)` / `lhu v1,4(a0)` / `addu t0,v1,v0` / `sw t0` / `li v0,-1`).
// Round 722 read the cc1 -dl/-dg dumps for this body: the preheader is block 0 and its
// only block-local quantities are reg81 = the polyCount lhu (allocated $v1) and reg82/83
// = the g_BattleFramePolyCount load + its sum, coalesced onto $v0; reg78 (the loop-carried
// cursor, live from block 0 into the test block) is a global allocno, so local_alloc has
// already taken $v1 by the time global_alloc walks, and its recorded preference $a0 is
// held by the body's `addiu a0,s0,4` / `sw a0`. So the polyCount lhu must leave $v1.
// That register comes from local_alloc's FREE-REGISTER WALK, which the dying-base reuse
// only replaces as a later tier: dropping the loop-carried pNext for a direct
// `g_BattlePacketNodeCursor = ...` store at the latch (below) puts the pNodes load in $a0
// (`lw a0,16(a0)`, the reused dying base) and the lhu in $v1 - but then the two source
// cursor stores no longer cross-jump, 88.82% / 228 / 57. Reaching retail's pair needs the
// walk to exhaust $v0 AND $v1 before the lhu, i.e. a third preheader temp retail's 55
// instructions do not contain.
// Round 722 also re-measured, all at 12 differing lines / 220 / 55 unless noted:
//   - in-place latch (`pNext = (u8*)g_BattlePacketNodeCursor; pNext = (u8*)pNext + (count<<3);`)
//     gives retail's `addu v1,v1,v0` shape in $t0: 95.45 / 220 / 55 / 16 lines.
//   - an explicit `s32 polyCount;` local for the lhu: byte-identical at 95.82.
//   - `&pNode->verts[pNode->count]` instead of re-reading the global: 88.82 / 220 / 55 /
//     22 lines - cse forwards the body's own `pNodes` store into the latch, so retail
//     really does reload g_BattlePacketNodeCursor (keep the reload).
// This body is the typed form (`PacketNode*` / `VertexIndexSet*`, no casts, no `<< 3`) and
// measures the same 95.82 as the old u8* park. Caller BattleQueueNodePrims stays 100.00.
// Report REGALLOC_TIE_VCURSOR.
// Round 733 (un-parked and re-measured): base 95.82% / 220 bytes / 55 insns / frame 32,
// the same 12 rows. Presets closed on this body: cdk 95.82, 2.6.0 95.36, -G0 95.82, so it
// is not a compiler question. The one unmeasured axis was local-alloc's qty order, and it
// does not reach retail either: naming the global load ahead of the polyCount read
// (`framePolys = g_BattleFramePolyCount; g_BattleFramePolyCount = framePolys +
// pData->polyCount;`) does move the `lhu` AFTER the `lui/lw` - so the qty order really is
// source-schedulable - but the `lhu` still takes $v1 and the cursor still $t0 (92.27% / 220 /
// 55, the moved `lhu` itself costing the rest). That is the mechanism: local_alloc skips a
// register that is live AT the insn, and $a0 is the `lhu`'s own base, so retail's
// dying-base `lhu a0,4(a0)` sits below the free-register walk from either qty order; the
// walk goes $v0 (global sum) -> $v1 (lhu) -> $t0 (cursor) unless the lhu leaves $v1, and
// nothing in C takes it out. Parked; report REGALLOC_TIE_VCURSOR.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battling/nonmatchings/main/misc15", func_8008BD70);
#else
void func_8008BD70(WorkData* pData, void* pPacket, void* pUnk, void* pVertices) {
    s32 i;
    PacketNode* pNode;
    VertexIndexSet* pNext;

    i = pData->nodeCount;
    pNext = (VertexIndexSet*)pData->pNodes;
    g_BattleFramePolyCount += pData->polyCount;
    g_pCurModelPacket = pPacket;
    g_BattleCurOrderingTableCursor = pUnk;
    g_pCurModelVertices = pVertices;
    g_BattlePacketNodeCursor = pNext;
    i--;
    goto test;
body:
    pNode = g_BattlePacketNodeCursor;
    g_BattlePacketNodeCursor = pNode->verts;
    if (pNode->flags & 8)
        func_8008C620(pNode->verts, pNode->count);
    else
        func_8008C4B0(pNode->verts, pNode->count);
    i--;
    pNext = (VertexIndexSet*)g_BattlePacketNodeCursor + pNode->count;
    g_BattlePacketNodeCursor = pNext;
test:
    if (i != -1)
        goto body;
}
#endif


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
