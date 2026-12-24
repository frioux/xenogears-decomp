// Portable ModelDrawDepthCuedPolyFT3FarZ: depth cued textured triangles (see
// ModelDrawDepthCuedTrianglesAverageZ for the colour), depth sorted by their farthest
// vertex.
//
// Verified by portable/test/run.py against the retail routine: random vertices, near and far colours, depth cue coefficients,
// transforms, screen sizes, OT depth shifts and runs of 0 to 12 primitives; packets,
// ordering table, cursors and counters compared byte for byte.
#include "model_draw.h"

void ModelDrawDepthCuedPolyFT3FarZ(ModelPacketNode* pPolys, short count) {
    ModelPacketLayout layout = MODEL_LAYOUT_FT3;
    ModelRun run = ModelRunBegin(pPolys);
    u32 sxy[3];
    u32 depth;
    int frontFacing;
    int i;

    run.depthShift += 2;
    ModelLoadNearColor();
    for (i = count; i != 0; i--, ModelRunNext(&run, layout.size)) {
        frontFacing = ModelProjectTriangle(&run, sxy);
        if (!ModelOnScreen(&run, sxy, 3) || !frontFacing) {
            continue;
        }
        ModelStoreXy(&run, layout, 0, sxy[0]);
        ModelStoreXy(&run, layout, 1, sxy[1]);
        ModelStoreXy(&run, layout, 2, sxy[2]);
        depth = ModelExtremeZ(1, 1);
        run.numEmitted++;
        if (depth == 0) {
            continue;
        }
        GteCommand(GTE_CMD_DPCS);
        ModelStoreWord(&run, offsetof(POLY_FT3, r0),
                       (ModelPacketCode(&run) & ~MODEL_RAW_TEXTURE_BIT) | (GteReadData(GTE_RGB2) & MODEL_COLOR_MASK));
        ModelLink(&run, layout, depth);
    }
    ModelRunEnd(&run);
}
