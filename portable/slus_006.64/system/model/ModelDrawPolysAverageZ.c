// Portable ModelDrawPolysAverageZ (src/slus_006.64/system/model/ModelDrawPolysAverageZ.s):
// unlit triangles and quads, depth sorted by AVSZ3/AVSZ4. One function per entry point of
// the assembly; g_ModelPacketTypes names them as render mode 0.
//
// Verified by portable/test/run.py against the retail routine, all eight entry points:
// random vertices (on and off screen, behind the camera, near the GTE's saturation
// limits), transforms, screen sizes, OT depth shifts and runs of 0 to 12 primitives;
// packets, ordering table and globals compared byte for byte.
#include "model_draw.h"

static void DrawTriangles(const ModelPacketNode* pPolys, short count, ModelPacketLayout layout) {
    ModelRun run = ModelRunBegin(pPolys);
    u32 sxy[3];
    u32 depth;
    int frontFacing;
    int i;

    for (i = count; i != 0; i--, ModelRunNext(&run, layout.size)) {
        frontFacing = ModelProjectTriangle(&run, sxy);
        if (!ModelOnScreen(&run, sxy, 3)) {
            continue;
        }
        GteCommand(GTE_CMD_AVSZ3);
        if (!frontFacing) {
            continue;
        }
        ModelStoreXy(&run, layout, 0, sxy[0]);
        ModelStoreXy(&run, layout, 1, sxy[1]);
        ModelStoreXy(&run, layout, 2, sxy[2]);
        depth = GteReadData(GTE_OTZ);
        run.numEmitted++;
        if (depth != 0) {
            ModelLink(&run, layout, depth);
        }
    }
    ModelRunEnd(&run);
}

static void DrawQuads(const ModelPacketNode* pPolys, short count, ModelPacketLayout layout) {
    ModelRun run = ModelRunBegin(pPolys);
    u32 sxy[4];
    u32 depth;
    int i;
    int vertex;

    for (i = count; i != 0; i--, ModelRunNext(&run, layout.size)) {
        if (!ModelProjectTriangle(&run, sxy)) {
            continue;
        }
        sxy[3] = ModelProjectFourth(&run);
        GteCommand(GTE_CMD_AVSZ4);
        if (!ModelOnScreen(&run, sxy, 4)) {
            continue;
        }
        depth = GteReadData(GTE_OTZ);
        run.numEmitted++;
        if (depth == 0) {
            continue;
        }
        ModelLink(&run, layout, depth);
        for (vertex = 0; vertex < 4; vertex++) {
            ModelStoreXy(&run, layout, vertex, sxy[vertex]);
        }
    }
    ModelRunEnd(&run);
}

void ModelDrawPolysAverageZGT3(ModelPacketNode* pPolys, short count) {
    DrawTriangles(pPolys, count, MODEL_LAYOUT_GT3);
}

void ModelDrawPolysAverageZG3(ModelPacketNode* pPolys, short count) {
    DrawTriangles(pPolys, count, MODEL_LAYOUT_G3);
}

void ModelDrawPolysAverageZF3(ModelPacketNode* pPolys, short count) {
    DrawTriangles(pPolys, count, MODEL_LAYOUT_F3);
}

void ModelDrawPolysAverageZFT3(ModelPacketNode* pPolys, short count) {
    DrawTriangles(pPolys, count, MODEL_LAYOUT_FT3);
}

void ModelDrawPolysAverageZGT4(ModelPacketNode* pPolys, short count) {
    DrawQuads(pPolys, count, MODEL_LAYOUT_GT4);
}

void ModelDrawPolysAverageZG4(ModelPacketNode* pPolys, short count) {
    DrawQuads(pPolys, count, MODEL_LAYOUT_G4);
}

void ModelDrawPolysAverageZF4(ModelPacketNode* pPolys, short count) {
    DrawQuads(pPolys, count, MODEL_LAYOUT_F4);
}

void ModelDrawPolysAverageZFT4(ModelPacketNode* pPolys, short count) {
    DrawQuads(pPolys, count, MODEL_LAYOUT_FT4);
}
