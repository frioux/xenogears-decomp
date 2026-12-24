// Portable ModelDrawTrianglesNearZ (src/slus_006.64/system/model/ModelDrawTrianglesNearZ.s): unlit
// triangles, depth sorted by their nearest vertex. One function per entry point of the assembly.
//
// Verified by portable/test/run.py against the retail routine, all four entry points, over
// the same kind of inputs as ModelDrawPolysAverageZ.
#include "model_draw.h"

void ModelDrawTrianglesNearZGT3(ModelPacketNode* pPolys, short count) {
    ModelDrawTrianglesByVertexZ(pPolys, count, MODEL_LAYOUT_GT3, 0);
}

void ModelDrawTrianglesNearZG3(ModelPacketNode* pPolys, short count) {
    ModelDrawTrianglesByVertexZ(pPolys, count, MODEL_LAYOUT_G3, 0);
}

void ModelDrawTrianglesNearZF3(ModelPacketNode* pPolys, short count) {
    ModelDrawTrianglesByVertexZ(pPolys, count, MODEL_LAYOUT_F3, 0);
}

void ModelDrawTrianglesNearZFT3(ModelPacketNode* pPolys, short count) {
    ModelDrawTrianglesByVertexZ(pPolys, count, MODEL_LAYOUT_FT3, 0);
}
