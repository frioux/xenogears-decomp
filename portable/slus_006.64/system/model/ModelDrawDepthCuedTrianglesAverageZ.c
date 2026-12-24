// Portable ModelDrawDepthCuedTrianglesAverageZ: flat triangles, the colour g_NearColor
// blended toward the far colour by the last vertex's depth cue factor, depth sorted by
// AVSZ3. The raw-texture bit of the code is cleared so that a texture takes the colour.
// Two entry points: F3 (the symbol; g_ModelPacketTypes does not use it) and FT3.
//
// Verified by portable/test/run.py against the retail routine: random vertices, near and far colours, depth cue coefficients,
// transforms, screen sizes, OT depth shifts and runs of 0 to 12 primitives; packets,
// ordering table, cursors and counters compared byte for byte.
#include "model_draw.h"

static void Draw(const ModelPacketNode* pPolys, short count, ModelPacketLayout layout) {
    ModelRun run = ModelRunBegin(pPolys);
    u32 sxy[3];
    u32 depth;
    int frontFacing;
    int i;

    ModelLoadNearColor();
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
        if (depth == 0) {
            continue;
        }
        GteCommand(GTE_CMD_DPCS);
        ModelStoreWord(&run, offsetof(POLY_F3, r0),
                       (ModelPacketCode(&run) & ~MODEL_RAW_TEXTURE_BIT) | (GteReadData(GTE_RGB2) & MODEL_COLOR_MASK));
        ModelLink(&run, layout, depth);
    }
    ModelRunEnd(&run);
}

void ModelDrawDepthCuedTrianglesAverageZF3(ModelPacketNode* pPolys, short count) {
    Draw(pPolys, count, MODEL_LAYOUT_F3);
}

void ModelDrawDepthCuedTrianglesAverageZFT3(ModelPacketNode* pPolys, short count) {
    Draw(pPolys, count, MODEL_LAYOUT_FT3);
}
