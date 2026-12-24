// Portable ModelDrawTrianglesFarZ (src/slus_006.64/system/model/ModelDrawTrianglesFarZ.s): unlit
// triangles, depth sorted by their farthest vertex. One function per entry point of the assembly.
//
// Verified by portable/test/run.py against the retail routine, all four entry points, over
// the same kind of inputs as ModelDrawPolysAverageZ.
#include "model_draw.h"

void ModelDrawTrianglesFarZGT3(ModelPacketNode* pPolys, short count) {
    ModelDrawTrianglesByVertexZ(pPolys, count, MODEL_LAYOUT_GT3, 1);
}

void ModelDrawTrianglesFarZG3(ModelPacketNode* pPolys, short count) {
    ModelDrawTrianglesByVertexZ(pPolys, count, MODEL_LAYOUT_G3, 1);
}

void ModelDrawTrianglesFarZF3(ModelPacketNode* pPolys, short count) {
    ModelDrawTrianglesByVertexZ(pPolys, count, MODEL_LAYOUT_F3, 1);
}

void ModelDrawTrianglesFarZFT3(ModelPacketNode* pPolys, short count) {
    ModelDrawTrianglesByVertexZ(pPolys, count, MODEL_LAYOUT_FT3, 1);
}
