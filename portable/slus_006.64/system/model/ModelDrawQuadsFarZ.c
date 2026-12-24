// Portable ModelDrawQuadsFarZ (src/slus_006.64/system/model/ModelDrawQuadsFarZ.s): unlit
// quads, depth sorted by their farthest vertex. One function per entry point of the assembly.
//
// Verified by portable/test/run.py against the retail routine, all four entry points, over
// the same kind of inputs as ModelDrawPolysAverageZ.
#include "model_draw.h"

void ModelDrawQuadsFarZGT4(ModelPacketNode* pPolys, short count) {
    ModelDrawQuadsByVertexZ(pPolys, count, MODEL_LAYOUT_GT4, 1);
}

void ModelDrawQuadsFarZG4(ModelPacketNode* pPolys, short count) {
    ModelDrawQuadsByVertexZ(pPolys, count, MODEL_LAYOUT_G4, 1);
}

void ModelDrawQuadsFarZF4(ModelPacketNode* pPolys, short count) {
    ModelDrawQuadsByVertexZ(pPolys, count, MODEL_LAYOUT_F4, 1);
}

void ModelDrawQuadsFarZFT4(ModelPacketNode* pPolys, short count) {
    ModelDrawQuadsByVertexZ(pPolys, count, MODEL_LAYOUT_FT4, 1);
}
