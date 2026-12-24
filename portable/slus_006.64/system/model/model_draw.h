// Shared parts of the portable versions of the model drawing routines, the
// ModelPacketRenderFn family of g_ModelPacketTypes (include/system/model.h).
//
// Every routine does the same thing per primitive: transform its vertices, test the
// triangle of vertices 0-2 for facing the camera (NCLIP) and the primitive for being
// on screen, and link its packet, built earlier by ModelInitializePacket, into the
// ordering table at a depth. They differ in what they write into the packet and in how
// the depth is taken. The order of the tests and writes follows the assembly exactly,
// because it decides what is left in a rejected primitive's packet.
//
// pPolys points at `count` records of 8 bytes holding u16 vertex indices (three used by
// a triangle, four by a quad). The assembly keeps only 13 bits of the second index, and
// of the first one in two lit quad routines, so indices must be below 0x2000. `count`
// must not be negative.
//
// Not reproduced, because nothing reads them: the registers of the GTE after a run (the
// assembly has transformed one record past its end) and the "transform overflowed"
// tests, which read LZCR instead of FLAG and so never reject anything.
#ifndef PORTABLE_MODEL_DRAW_H
#define PORTABLE_MODEL_DRAW_H

#include "portable/gte.h"
#include "portable/model_globals.h"
#include "portable/port.h"

#define MODEL_RECORD_INDICES 4  // u16 per record
#define MODEL_TAG_LENGTH(words) ((u32)(words) << 24)
#define MODEL_COLOR_MASK 0x00FFFFFF
#define MODEL_CODE_MASK 0xFF000000
#define MODEL_RAW_TEXTURE_BIT 0x01000000  // bit 0 of the code byte

// How a packet type is laid out: every one starts tag, colour and code, XY0.
typedef struct {
    u32 size;       // bytes
    u32 xyStride;   // bytes from one vertex's XY word to the next
    u32 tagLength;  // the tag's top byte
} ModelPacketLayout;

#define MODEL_LAYOUT_F3 ((ModelPacketLayout){sizeof(POLY_F3), 4, MODEL_TAG_LENGTH(4)})
#define MODEL_LAYOUT_FT3 ((ModelPacketLayout){sizeof(POLY_FT3), 8, MODEL_TAG_LENGTH(7)})
#define MODEL_LAYOUT_G3 ((ModelPacketLayout){sizeof(POLY_G3), 8, MODEL_TAG_LENGTH(6)})
#define MODEL_LAYOUT_GT3 ((ModelPacketLayout){sizeof(POLY_GT3), 12, MODEL_TAG_LENGTH(9)})
#define MODEL_LAYOUT_F4 ((ModelPacketLayout){sizeof(POLY_F4), 4, MODEL_TAG_LENGTH(5)})
#define MODEL_LAYOUT_FT4 ((ModelPacketLayout){sizeof(POLY_FT4), 8, MODEL_TAG_LENGTH(9)})
#define MODEL_LAYOUT_G4 ((ModelPacketLayout){sizeof(POLY_G4), 8, MODEL_TAG_LENGTH(8)})
#define MODEL_LAYOUT_GT4 ((ModelPacketLayout){sizeof(POLY_GT4), 12, MODEL_TAG_LENGTH(12)})

STATIC_ASSERT_SIZEOF(POLY_F3, 0x14);
STATIC_ASSERT_SIZEOF(POLY_FT3, 0x20);
STATIC_ASSERT_SIZEOF(POLY_G3, 0x1C);
STATIC_ASSERT_SIZEOF(POLY_GT3, 0x28);
STATIC_ASSERT_SIZEOF(POLY_F4, 0x18);
STATIC_ASSERT_SIZEOF(POLY_FT4, 0x28);
STATIC_ASSERT_SIZEOF(POLY_G4, 0x24);
STATIC_ASSERT_SIZEOF(POLY_GT4, 0x34);

// The model globals a run works on; ModelRunEnd writes back the two that move.
typedef struct {
    const u16* pIndices;
    const SVECTOR* pVertices;
    u32* pOt;
    u8* pPacket;
    s32 numEmitted;
    s32 depthShift;
    u32 clipBottom;  // (screen height - 1) << 16
    u32 clipRight;   // screen width
} ModelRun;

static inline ModelRun ModelRunBegin(const ModelPacketNode* pPolys) {
    ModelRun run;

    run.pIndices = (const u16*)pPolys;
    run.pVertices = g_pCurModelVertices;
    run.pOt = g_pCurModelOt;
    run.pPacket = (u8*)g_pCurModelPacket;
    run.numEmitted = g_ModelEmittedPacketCount;
    run.depthShift = g_GfxOTDepthShift;
    run.clipBottom = g_ModelClipBottom;
    run.clipRight = g_ModelClipRight;
    return run;
}

static inline void ModelRunNext(ModelRun* pRun, u32 packetSize) {
    pRun->pIndices += MODEL_RECORD_INDICES;
    pRun->pPacket += packetSize;
}

static inline void ModelRunEnd(const ModelRun* pRun) {
    g_pCurModelPacket = pRun->pPacket;
    g_ModelEmittedPacketCount = pRun->numEmitted;
}

static inline void ModelLoadTriangle(const SVECTOR* pVectors, const u16* pIndices) {
    GteLoadVertex(0, &pVectors[pIndices[0]]);
    GteLoadVertex(1, &pVectors[pIndices[1]]);
    GteLoadVertex(2, &pVectors[pIndices[2]]);
}

static inline void ModelReadSxy(u32 sxy[3]) {
    sxy[0] = GteReadData(GTE_SXY0);
    sxy[1] = GteReadData(GTE_SXY1);
    sxy[2] = GteReadData(GTE_SXY2);
}

// Transforms vertices 0-2 and returns whether they face the camera.
static inline int ModelProjectTriangle(const ModelRun* pRun, u32 sxy[3]) {
    ModelLoadTriangle(pRun->pVertices, pRun->pIndices);
    GteCommand(GTE_CMD_RTPT);
    ModelReadSxy(sxy);
    GteCommand(GTE_CMD_NCLIP);
    return (s32)GteReadData(GTE_MAC0) > 0;
}

// Transforms vertex 3 of a quad, after ModelProjectTriangle: SZ0-3 become the depths of
// vertices 0-3, and IR0 is vertex 3's depth cue factor.
static inline u32 ModelProjectFourth(const ModelRun* pRun) {
    GteLoadVertex(0, &pRun->pVertices[pRun->pIndices[3]]);
    GteCommand(GTE_CMD_RTPS);
    return GteReadData(GTE_SXY2);
}

// An XY word is (y << 16) | x. Some vertex must have 0 <= y < height - 1 (an unsigned
// compare of the whole word, so a negative y fails) and some vertex, not necessarily the
// same one, 0 <= x < width.
static inline int ModelOnScreenY(const ModelRun* pRun, const u32* pSxy, int numVertices) {
    int i;

    for (i = 0; i < numVertices; i++) {
        if (pSxy[i] < pRun->clipBottom) {
            return 1;
        }
    }
    return 0;
}

static inline int ModelOnScreenX(const ModelRun* pRun, const u32* pSxy, int numVertices) {
    int i;

    for (i = 0; i < numVertices; i++) {
        if ((pSxy[i] & 0xFFFF) < pRun->clipRight) {
            return 1;
        }
    }
    return 0;
}

static inline int ModelOnScreen(const ModelRun* pRun, const u32* pSxy, int numVertices) {
    return ModelOnScreenY(pRun, pSxy, numVertices) && ModelOnScreenX(pRun, pSxy, numVertices);
}

static inline void ModelStoreWord(const ModelRun* pRun, u32 offset, u32 value) {
    *(u32*)(pRun->pPacket + offset) = value;
}

static inline void ModelStoreXy(const ModelRun* pRun, ModelPacketLayout layout, int vertex, u32 xy) {
    ModelStoreWord(pRun, offsetof(POLY_F3, x0) + vertex * layout.xyStride, xy);
}

static inline u32 ModelPacketCode(const ModelRun* pRun) {
    return (u32)((const P_TAG*)pRun->pPacket)->code << 24;
}

// Puts the packet at the head of the ordering table entry for depth, as AddPrim does,
// writing its length into the tag.
static inline void ModelLink(const ModelRun* pRun, ModelPacketLayout layout, u32 depth) {
    u32* pEntry = &pRun->pOt[depth >> (pRun->depthShift & 31)];
    u32 next = *pEntry;

    *pEntry = PortLinkAddress(pRun->pPacket) & MODEL_COLOR_MASK;
    ModelStoreWord(pRun, 0, next | layout.tagLength);
}

// The colour every depth cued routine starts from.
static inline void ModelLoadNearColor(void) {
    GteWriteData(GTE_RGBC, g_NearColor | g_NearColorG << 8 | g_NearColorB << 16);
}

// The nearest or farthest of SZ first..3.
static inline u32 ModelExtremeZ(int first, int farthest) {
    u32 best = GteReadData(GTE_SZ0 + first);
    int i;

    for (i = first + 1; i <= 3; i++) {
        u32 z = GteReadData(GTE_SZ0 + i);

        if (farthest ? z > best : z < best) {
            best = z;
        }
    }
    return best;
}

// Unlit triangles sorted by their nearest or farthest vertex (the body of
// ModelDrawTrianglesNearZ and ModelDrawTrianglesFarZ). A raw SZ is about four times an
// OTZ, hence the two extra bits of shift.
static inline void ModelDrawTrianglesByVertexZ(const ModelPacketNode* pPolys, short count,
                                               ModelPacketLayout layout, int farthest) {
    ModelRun run = ModelRunBegin(pPolys);
    u32 sxy[3];
    u32 depth;
    int frontFacing;
    int i;

    run.depthShift += 2;
    for (i = count; i != 0; i--, ModelRunNext(&run, layout.size)) {
        frontFacing = ModelProjectTriangle(&run, sxy);
        if (!ModelOnScreen(&run, sxy, 3)) {
            continue;
        }
        ModelStoreXy(&run, layout, 0, sxy[0]);
        if (!frontFacing) {
            continue;
        }
        ModelStoreXy(&run, layout, 1, sxy[1]);
        ModelStoreXy(&run, layout, 2, sxy[2]);
        depth = ModelExtremeZ(1, farthest);
        run.numEmitted++;
        if (depth != 0) {
            ModelLink(&run, layout, depth);
        }
    }
    ModelRunEnd(&run);
}

// Unlit quads sorted by their nearest or farthest vertex (the body of ModelDrawQuadsNearZ
// and ModelDrawQuadsFarZ). A quad with any SZ of zero is dropped; XY3 is written only
// when SZ0 is not.
static inline void ModelDrawQuadsByVertexZ(const ModelPacketNode* pPolys, short count,
                                           ModelPacketLayout layout, int farthest) {
    ModelRun run = ModelRunBegin(pPolys);
    u32 sxy[4];
    u32 depth;
    int i;

    run.depthShift += 2;
    for (i = count; i != 0; i--, ModelRunNext(&run, layout.size)) {
        if (!ModelProjectTriangle(&run, sxy)) {
            continue;
        }
        sxy[3] = ModelProjectFourth(&run);
        if (!ModelOnScreenY(&run, sxy, 4)) {
            continue;
        }
        ModelStoreXy(&run, layout, 0, sxy[0]);
        if (!ModelOnScreenX(&run, sxy, 4)) {
            continue;
        }
        ModelStoreXy(&run, layout, 1, sxy[1]);
        ModelStoreXy(&run, layout, 2, sxy[2]);
        if (GteReadData(GTE_SZ0) == 0) {
            continue;
        }
        ModelStoreXy(&run, layout, 3, sxy[3]);
        if (GteReadData(GTE_SZ1) == 0 || GteReadData(GTE_SZ2) == 0 || GteReadData(GTE_SZ3) == 0) {
            continue;
        }
        depth = ModelExtremeZ(0, farthest);
        run.numEmitted++;
        ModelLink(&run, layout, depth);
    }
    ModelRunEnd(&run);
}

#endif
