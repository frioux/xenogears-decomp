// Portable ModelDrawQuadsNearZ (src/slus_006.64/system/model/ModelDrawQuadsNearZ.s): unlit
// quads, depth sorted by their nearest vertex. One function per entry point of the assembly.
//
// Verified by portable/test/run.py against the retail routine, all four entry points, over
// the same kind of inputs as ModelDrawPolysAverageZ.
#include "model_draw.h"

void ModelDrawQuadsNearZGT4(ModelPacketNode* pPolys, short count) {
    ModelDrawQuadsByVertexZ(pPolys, count, MODEL_LAYOUT_GT4, 0);
}

void ModelDrawQuadsNearZG4(ModelPacketNode* pPolys, short count) {
    ModelDrawQuadsByVertexZ(pPolys, count, MODEL_LAYOUT_G4, 0);
}

void ModelDrawQuadsNearZF4(ModelPacketNode* pPolys, short count) {
    ModelDrawQuadsByVertexZ(pPolys, count, MODEL_LAYOUT_F4, 0);
}

void ModelDrawQuadsNearZFT4(ModelPacketNode* pPolys, short count) {
    ModelDrawQuadsByVertexZ(pPolys, count, MODEL_LAYOUT_FT4, 0);
}
