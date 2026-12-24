// Portable BattleAddShadowTriangles: the flat triangles of a drop shadow (POLY_F3, colour and code already
// set), all linked into the single ordering table entry g_pCurModelOt[0]. Vertices are the
// projected shadow vertices in g_pCurModelVertices. A polygon is drawn if some vertex is
// above the bottom clip, its first three vertices face the camera and some vertex is left
// of the right clip; a rejected one leaves its packet slot unused.
// g_ModelEmittedPacketCount counts the triangles that pass the vertical test.
// Indices must be below 0x2000 and n must not be negative.
//
// Verified by portable/test/run.py against the retail routine: random vertices and
// transforms, 0 to 12 polygons.
#include "portable/gte.h"
#include "portable/model_globals.h"
#include "portable/port.h"
#include "portable/battling.h"

#define SHADOW_TAG_LENGTH (4u << 24)

void BattleAddShadowTriangles(VertexIndexSet* pVerts, s16 n) {
    const SVECTOR* pVertices = g_pCurModelVertices;
    u32 clipBottom = g_ModelClipBottom;
    u32 clipRight = g_ModelClipRight;
    u8* pPacket = (u8*)g_pCurModelPacket;
    u32* pEntry = g_pCurModelOt;
    u32 sxy[3];
    u32 next;
    int frontFacing;
    int onScreen;
    int i;
    int j;

    for (i = n; i != 0; i--, pVerts++, pPacket += sizeof(POLY_F3)) {
        GteLoadVertex(0, &pVertices[pVerts->v0]);
        GteLoadVertex(1, &pVertices[pVerts->v1]);
        GteLoadVertex(2, &pVertices[pVerts->v2]);
        GteCommand(GTE_CMD_RTPT);
        sxy[0] = GteReadData(GTE_SXY0);
        sxy[1] = GteReadData(GTE_SXY1);
        sxy[2] = GteReadData(GTE_SXY2);
        GteCommand(GTE_CMD_NCLIP);
        frontFacing = (s32)GteReadData(GTE_MAC0) > 0;
        onScreen = sxy[0] < clipBottom || sxy[1] < clipBottom || sxy[2] < clipBottom;
        if (!onScreen) {
            continue;
        }
        g_ModelEmittedPacketCount++;
        if (!frontFacing) {
            continue;
        }
        onScreen = 0;
        for (j = 0; j < 3; j++) {
            onScreen |= (sxy[j] & 0xFFFF) < clipRight;
        }
        if (!onScreen) {
            continue;
        }
        for (j = 0; j < 3; j++) {
            *(u32*)(pPacket + offsetof(POLY_F3, x0) + j * sizeof(u32)) = sxy[j];
        }
        next = *pEntry;
        *pEntry = PortLinkAddress(pPacket);
        *(u32*)pPacket = next | SHADOW_TAG_LENGTH;
    }
    g_pCurModelPacket = pPacket;
}
