// Portable ModelDrawDepthCuedPolyFT4FarZ: depth cued textured quads (see
// ModelDrawDepthCuedTrianglesAverageZ for the colour; the factor is vertex 3's),
// depth sorted by their farthest vertex.
//
// Verified by portable/test/run.py against the retail routine: random vertices, near and far colours, depth cue coefficients,
// transforms, screen sizes, OT depth shifts and runs of 0 to 12 primitives; packets,
// ordering table, cursors and counters compared byte for byte.
#include "model_draw.h"

void ModelDrawDepthCuedPolyFT4FarZ(ModelPacketNode* pPolys, short count) {
    ModelPacketLayout layout = MODEL_LAYOUT_FT4;
    ModelRun run = ModelRunBegin(pPolys);
    u32 sxy[4];
    u32 depth;
    int vertex;
    int i;

    run.depthShift += 2;
    ModelLoadNearColor();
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
        for (vertex = 1; vertex < 4; vertex++) {
            ModelStoreXy(&run, layout, vertex, sxy[vertex]);
        }
        depth = ModelExtremeZ(0, 1);
        run.numEmitted++;
        if (depth == 0) {
            continue;
        }
        GteCommand(GTE_CMD_DPCS);
        ModelStoreWord(&run, offsetof(POLY_FT4, r0),
                       (ModelPacketCode(&run) & ~MODEL_RAW_TEXTURE_BIT) | (GteReadData(GTE_RGB2) & MODEL_COLOR_MASK));
        ModelLink(&run, layout, depth);
    }
    ModelRunEnd(&run);
}
