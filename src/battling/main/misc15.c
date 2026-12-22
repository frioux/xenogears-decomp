#include "common.h"
#include "psyq/libgte.h"
#include "psyq/libgpu.h"
#include "psyq/inline_c.h"
#include "system/memory.h"
#include "battling/model.h"
#include "battling/effect.h"

// One 8-byte vertex run of a packet node: four vertex indices into the model's
// vertex array (BattleAddShadowTriangles/620 scale each by 8). The triangle path reads
// v0..v2, the quad path all four.
typedef struct {
    /* 0x0 */ u16 v0;
    /* 0x2 */ u16 v1;
    /* 0x4 */ u16 v2;
    /* 0x6 */ u16 v3;
} VertexIndexSet; // Size: 0x8

// One entry of the packet list at g_pCurModelPacketNode: a flag byte and a count, then
// count 8-byte vertex runs immediately after this 4-byte header.
typedef struct {
    /* 0x0 */ u8 flags;
    /* 0x1 */ u8 pad1; // alignment before the count halfword; no reader touches it
    /* 0x2 */ s16 count;
    /* 0x4 */ VertexIndexSet verts[0];
} PacketNode; // Size: 0x4

extern s32 g_BattleShadowNodeCount;
extern BattleModelNode* g_BattleShadowSourceRoot;
extern BattleModelNode* BattleCreateShadowTree(BattleModelNode* pSourceNode, BattleModelNode* pParent);
extern BattleModelNode* BattleCreateObject(void);
extern void BattleAppendListEntry(BattleModelNode* pList, BattleModelNode* pNode);
extern void BattleInitShadowBuffers(BattleShadowBuffers* pBlock, ModelPart* pData);
extern s32 rand(void);
extern u8 g_BattleDrawBufferIndex;
extern u_long* g_BattleCurrentOrderingTable;
extern void* g_pCurModelPacket;
extern void* g_pCurModelVertices;
extern void* g_pCurModelOt;
extern s32 g_ModelPolyCount;
extern void* g_pCurModelPacketNode;
extern void BattleSubmitShadowPackets(ModelPart* pData, void* pPacket, void* pUnk, void* pVertices);
extern void BattleAddShadowQuads(VertexIndexSet* pVerts, s16 n);
extern void BattleCopyWords(void* pDst, void* pSrc, s32 n);
extern void BattleAddShadowTriangles(VertexIndexSet* pVerts, s16 n);
extern void AddPrimLineF2(void* pOT, void* pPrim);
extern void AddPrimLineF4(void* pOT, void* pPrim);
extern VECTOR g_BattleShadowPlaneNormal;
extern s32 g_BattleShadowPlaneNormalY;
extern s32 g_BattleShadowPlaneNormalZ;
extern void BattleProjectVertsToGround(SVECTOR* pSrc, SVECTOR* pDst, s32 n);
extern void AddPrimTile(void* pOT, void* pPrim);
extern void AddPrimLineF3(void* pOT, void* pPrim);

INCLUDE_ASM("asm/battling/nonmatchings/main/misc15", BattleYieldTask);
void BattleProjectShadowVerts(ModelPart* pModelPart, SVECTOR* pShadowVerts) {
    VECTOR vec;
    VECTOR vecUnused;

    vec.vx = -8;
    vec.vy = -8;
    vec.vz = -16;
    VectorNormal(&vec, &g_BattleShadowPlaneNormal);
    g_BattleShadowPlaneNormal.vx <<= 4;
    g_BattleShadowPlaneNormal.vy <<= 4;
    g_BattleShadowPlaneNormal.vz <<= 4;
    BattleProjectVertsToGround(pModelPart->pVertices, pShadowVerts, pModelPart->vertexCount);
}

// Submits every packet run of a model block, leaving the cursor after the last one.
void BattleSubmitShadowPackets(ModelPart* pModelPart, void* pPacket, void* pOt, void* pVertices) {
    s32 i;
    PacketNode* pNode;

    i = pModelPart->nodeCount;
    g_pCurModelPacketNode = (void*)pModelPart->pNodes;
    g_ModelPolyCount += pModelPart->polyCount;
    g_pCurModelPacket = pPacket;
    g_pCurModelOt = pOt;
    g_pCurModelVertices = pVertices;
    while (--i != -1) {
        pNode = g_pCurModelPacketNode;
        g_pCurModelPacketNode = pNode->verts;
        if (pNode->flags & 8) {
            BattleAddShadowQuads(pNode->verts, pNode->count);
        } else {
            BattleAddShadowTriangles(pNode->verts, pNode->count);
        }
        g_pCurModelPacketNode = (VertexIndexSet*)g_pCurModelPacketNode + pNode->count;
    }
}


void BattleInitShadowBuffers(BattleShadowBuffers* pBuffers, ModelPart* pModelPart) {
    s32 i;
    s32 j;
    s32 n;
    s32 triCount;
    s32 quadCount;
    SVECTOR* pShadowVerts;
    u8* pPacket;
    POLY_F4* pQuad;
    POLY_F3* pTri;
    PacketNode* pNode;

    pBuffers->vertexCount = pModelPart->vertexCount;
    pBuffers->polyCount = pModelPart->polyCount;
    pBuffers->pVertices = pModelPart->pVertices;
    pBuffers->pModelPart = pModelPart;
    g_pCurModelPacketNode = (void*)pModelPart->pNodes;
    HeapSetCurrentContentType(0x13);
    pShadowVerts = HeapAlloc(pBuffers->vertexCount * sizeof(SVECTOR), 2);
    i = pBuffers->vertexCount;
    pBuffers->pShadowVerts = pShadowVerts;
    while (--i != -1) {
        pShadowVerts->vy = 0;
        pShadowVerts++;
    }
    HeapSetCurrentContentType(5);
    triCount = 0;
    quadCount = 0;
    i = pModelPart->nodeCount;
    while (--i != -1) {
        pNode = g_pCurModelPacketNode;
        g_pCurModelPacketNode = pNode->verts;
        if (pNode->flags & 8)
            quadCount += pNode->count;
        else
            triCount += pNode->count;
        g_pCurModelPacketNode = (VertexIndexSet*)g_pCurModelPacketNode + pNode->count;
    }
    i = triCount * sizeof(POLY_F3) + quadCount * sizeof(POLY_F4);
    pPacket = HeapAlloc(i * 2, 2);
    pBuffers->pPackets[0] = pPacket;
    pBuffers->pPackets[1] = pPacket + i;
    j = pModelPart->nodeCount;
    g_pCurModelPacketNode = (void*)pModelPart->pNodes;
    while (--j != -1) {
        pNode = g_pCurModelPacketNode;
        g_pCurModelPacketNode = pNode->verts;
        if (pNode->flags & 8) {
            n = pNode->count;
            while (--n != -1) {
                pQuad = (POLY_F4*)pPacket;
                pPacket[3] = 5;
                *(u32*)&pQuad->r0 = 0x28403030;
                pPacket += sizeof(POLY_F4);
            }
        } else {
            n = pNode->count;
            while (--n != -1) {
                pTri = (POLY_F3*)pPacket;
                pPacket[3] = 4;
                *(u32*)&pTri->r0 = 0x20403030;
                pPacket += sizeof(POLY_F3);
            }
        }
        g_pCurModelPacketNode = (VertexIndexSet*)g_pCurModelPacketNode + pNode->count;
    }
    BattleCopyWords(pBuffers->pPackets[1], pBuffers->pPackets[0], i);
}
void BattleSetNodeShadow(BattleModelNode* pNode, BattleShadowData* pShadow) {
    pNode->state = BATTLE_NODE_SHADOW;
    pNode->payload.pShadow = pShadow;
}
BattleShadowData* BattleCreateShadowData(BattleModelNode* pSourceNode) {
    BattleShadowData* pShadow;
    s32 state;
    BattleModelNode* pRoot;

    HeapSetCurrentContentType(7);
    pShadow = HeapAlloc(sizeof(BattleShadowData), 2);
    state = pSourceNode->state;
    pRoot = g_BattleShadowSourceRoot;
    pShadow->pSourceNode = pSourceNode;
    pShadow->pBuffers = NULL;
    pShadow->sourceState = state;
    pShadow->pSourceRoot = pRoot;
    return pShadow;
}
void BattleFreeShadowBuffers(BattleShadowData* pShadow) {
    BattleShadowBuffers* pBuffers = pShadow->pBuffers;

    if (pBuffers != NULL) {
        if (pBuffers->pShadowVerts != NULL)
            HeapFree(pBuffers->pShadowVerts);
        if (pBuffers->pPackets[0] != NULL)
            HeapDelayedFree(pBuffers->pPackets[0], 2);
        HeapFree(pBuffers);
    }
}
BattleModelNode* BattleCreateShadowTree(BattleModelNode* pSourceNode, BattleModelNode* pParent) {
    BattleModelNode* pShadowNode;
    BattleShadowData* pShadow;
    BattleShadowBuffers* pBuffers;
    ModelPart* pModelPart;
    BattleModelNode* pChild;

    HeapSetCurrentContentType(6);
    pShadowNode = BattleCreateObject();
    pShadow = BattleCreateShadowData(pSourceNode);
    BattleSetNodeShadow(pShadowNode, pShadow);
    if (pShadow->sourceState == BATTLE_NODE_MODEL_PART) {
        pModelPart = pSourceNode->payload.pModelPart->pModelPart;
        HeapSetCurrentContentType(5);
        pBuffers = HeapAlloc(sizeof(BattleShadowBuffers), 2);
        pShadow->pBuffers = pBuffers;
        BattleInitShadowBuffers(pBuffers, pModelPart);
    }
    pChild = pSourceNode->pFirstChild;
    g_BattleShadowNodeCount++;
    if (pChild != NULL)
        BattleAppendListEntry(pShadowNode, BattleCreateShadowTree(pChild, pShadowNode));
    if (pSourceNode->pNextSibling != NULL)
        BattleAppendListEntry(pParent, BattleCreateShadowTree(pSourceNode->pNextSibling, pParent));
    return pShadowNode;
}
void BattleResetShadowCountAndCreateTree(BattleModelNode* pRoot) {
    g_BattleShadowNodeCount = 0;
    BattleCreateShadowTree(pRoot, NULL);
}
void BattleInitShadowTree(BattleModelNode* pRoot) {
    g_BattleShadowSourceRoot = pRoot;
    BattleResetShadowCountAndCreateTree(pRoot);
}
void BattleDrawShadowTree(BattleModelNode* pNode) {
    BattleShadowData* pShadow;
    BattleModelNode* pSourceNode;
    BattleShadowBuffers* pBuffers;

    pShadow = pNode->payload.pShadow;
    if (pShadow->sourceState == BATTLE_NODE_MODEL_PART) {
        pSourceNode = pShadow->pSourceNode;
        if ((pSourceNode->payload.pModelPart->flags & BATTLE_MODEL_PART_HIDDEN) == 0) {
            pBuffers = pShadow->pBuffers;
            BattleSubmitShadowPackets(pBuffers->pModelPart, pBuffers->pPackets[g_BattleDrawBufferIndex],
                          g_BattleCurrentOrderingTable + 1, pBuffers->pShadowVerts);
        }
    }
    if (pNode->pFirstChild != NULL)
        BattleDrawShadowTree(pNode->pFirstChild);
    if (pNode->pNextSibling != NULL)
        BattleDrawShadowTree(pNode->pNextSibling);
}
// Projects n vertices along the shadow normal onto the ground plane.
// Hand-written assembly: a leaf that multiplies and divides in $t0-$t9 with $v0/$v1/$a3 never touched.
INCLUDE_ASM("asm/battling/nonmatchings/main/misc15", BattleProjectVertsToGround);

INCLUDE_ASM("asm/battling/nonmatchings/main/misc15", BattleAddShadowTriangles);
INCLUDE_ASM("asm/battling/nonmatchings/main/misc15", BattleAddShadowQuads);
void BattleResetQuad4Verts(BattleEffectQuadTrail* pTrail) {
    pTrail->v3 = *(SVECTOR*)&pTrail->entry.x;
    pTrail->v2 = pTrail->v3;
    pTrail->v1 = pTrail->v2;
}
void BattleInitQuad4Prim(BattleEffectQuadTrail* pTrail, BattleEffect* pWork) {
    pTrail->prim[0].code = 0x4C;
    setlen(&pTrail->prim[0], 6);
    pTrail->prim[0].pad = 0x55555555;
    pTrail->prim[0].code |= 2;
    pTrail->prim[0].r0 = pWork->r;
    pTrail->prim[0].g0 = pWork->g;
    pTrail->prim[0].b0 = pWork->b;
    pTrail->prim[1] = pTrail->prim[0];
}
void BattleAddQuad4Prim(BattleEffectQuadTrail* pTrail, u8* pOT) {
    long unused[2];
    LINE_F4* pPrim;
    s32 otz;

    pPrim = &pTrail->prim[g_BattleDrawBufferIndex];
    otz = RotTransPers4((SVECTOR*)&pTrail->entry.x, &pTrail->v1, &pTrail->v2,
                        &pTrail->v3, (long*)&pPrim->x0, (long*)&pPrim->x1,
                        (long*)&pPrim->x2, (long*)&pPrim->x3, unused, unused);
    pTrail->v3 = pTrail->v2;
    pTrail->v2 = pTrail->v1;
    pTrail->v1 = *(SVECTOR*)&pTrail->entry.x;
    AddPrimLineF4(pOT + ((otz >> 2) << 2), pPrim);
}
void BattleResetTri3Verts(BattleEffectTriTrail* pTrail) {
    pTrail->v2 = *(SVECTOR*)&pTrail->entry.x;
    pTrail->v1 = pTrail->v2;
}
void BattleInitTri3Prim(BattleEffectTriTrail* pTrail, BattleEffect* pWork) {
    pTrail->prim[0].code = 0x48;
    setlen(&pTrail->prim[0], 5);
    pTrail->prim[0].pad = 0x55555555;
    pTrail->prim[0].code |= 2;
    pTrail->prim[0].r0 = pWork->r;
    pTrail->prim[0].g0 = pWork->g;
    pTrail->prim[0].b0 = pWork->b;
    pTrail->prim[1] = pTrail->prim[0];
}
void BattleAddTri3Prim(BattleEffectTriTrail* pTrail, u8* pOT) {
    SVECTOR* pOrigin;
    LINE_F3* pPrim;
    s32 i;
    long otz;

    pOrigin = g_BattleScratchViewOrigin;
    g_BattleTrailVertScratch[0].vx = pTrail->entry.x - pOrigin->vx;
    g_BattleTrailVertScratch[0].vy = pTrail->entry.y - pOrigin->vy;
    g_BattleTrailVertScratch[0].vz = pTrail->entry.z - pOrigin->vz;
    g_BattleTrailVertScratch[1].vx = pTrail->v1.vx - pOrigin->vx;
    g_BattleTrailVertScratch[1].vy = pTrail->v1.vy - pOrigin->vy;
    g_BattleTrailVertScratch[1].vz = pTrail->v1.vz - pOrigin->vz;
    g_BattleTrailVertScratch[2].vx = pTrail->v2.vx - pOrigin->vx;
    g_BattleTrailVertScratch[2].vy = pTrail->v2.vy - pOrigin->vy;
    g_BattleTrailVertScratch[2].vz = pTrail->v2.vz - pOrigin->vz;
    gte_ldv3c(g_BattleTrailVertScratch);
    gte_rtpt();
    i = g_BattleDrawBufferIndex;
    pTrail->v2 = pTrail->v1;
    pTrail->v1 = *(SVECTOR*)&pTrail->entry.x;
    pPrim = &pTrail->prim[i];
    gte_stsxy3(&pPrim->x0, &pPrim->x1, &pPrim->x2);
    gte_stszotz(&otz);
    AddPrimLineF3(pOT + ((otz >> 2) << 2), pPrim);
}
void BattleResetLine2Verts(BattleEffectLineTrail* pTrail) {
    pTrail->v1 = *(SVECTOR*)&pTrail->entry.x;
}
void BattleInitLine2Prim(BattleEffectLineTrail* pTrail, BattleEffect* pWork) {
    setlen(&pTrail->prim[0], 3);
    pTrail->prim[0].code = 0x42;
    pTrail->prim[0].r0 = pWork->r;
    pTrail->prim[0].g0 = pWork->g;
    pTrail->prim[0].b0 = pWork->b;
    pTrail->prim[1] = pTrail->prim[0];
}
void BattleAddLine2Prim(BattleEffectLineTrail* pTrail, u8* pOT) {
    long unused[2];
    LINE_F2* pPrim;
    s32 otz;

    pPrim = &pTrail->prim[g_BattleDrawBufferIndex];
    otz = RotTransPers3((SVECTOR*)&pTrail->entry.x, &pTrail->v1, (SVECTOR*)unused,
                        (long*)&pPrim->x0, (long*)&pPrim->x1,
                        unused, unused, unused);
    pTrail->v1 = *(SVECTOR*)&pTrail->entry.x;
    AddPrimLineF2(pOT + ((otz >> 2) << 2), pPrim);
}
void BattleNoOpVertexShift(void) {
}
void BattleInitSpritePrim(BattleEffectSprite* pTrail, BattleEffect* pWork) {
    s16 size;

    setlen(&pTrail->prim[0], 3);
    pTrail->prim[0].code = 0x62;
    size = rand() % 2 + 2;
    pTrail->prim[0].h = size;
    pTrail->prim[0].w = size * 2;
    pTrail->prim[0].r0 = pWork->r;
    pTrail->prim[0].g0 = pWork->g;
    pTrail->prim[0].b0 = pWork->b;
    pTrail->prim[1] = pTrail->prim[0];
}
void BattleAddSpritePrim(BattleEffectSprite* pTrail, u8* pOT) {
    SVECTOR vec;
    SVECTOR* pOrigin;
    TILE* pPrim;
    long sz;
    s32 otz;

    pOrigin = g_BattleScratchViewOrigin;
    vec.vx = pTrail->entry.x - pOrigin->vx;
    vec.vy = pTrail->entry.y - pOrigin->vy;
    vec.vz = pTrail->entry.z - pOrigin->vz;
    gte_ldv0(&vec);
    gte_rtps();
    pPrim = &pTrail->prim[g_BattleDrawBufferIndex];
    gte_stsxy2(&pPrim->x0);
    gte_stszotz(&sz);
    otz = sz;
    AddPrimTile(pOT + ((otz >> 2) << 2), pPrim);
}
