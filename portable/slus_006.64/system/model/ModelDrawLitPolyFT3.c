// Portable ModelDrawLitPolyFT3: flat textured triangles lit at draw time.
// g_pCurModelLightData holds one face normal per triangle; the light colour replaces the
// packet's colour and keeps its code.
//
// Verified by portable/test/run.py against the retail routine: random vertices, normals, light matrices,
// transforms, screen sizes, OT depth shifts and runs of 0 to 12 primitives; packets,
// ordering table, cursors and counters compared byte for byte.
#include "model_draw.h"

void ModelDrawLitPolyFT3(ModelPacketNode* pPolys, short count) {
    ModelPacketLayout layout = MODEL_LAYOUT_FT3;
    ModelRun run = ModelRunBegin(pPolys);
    const SVECTOR* pNormal = (const SVECTOR*)g_pCurModelLightData;
    u32 sxy[3];
    u32 depth;
    int frontFacing;
    int i;

    for (i = count; i != 0; i--, pNormal++, ModelRunNext(&run, layout.size)) {
        frontFacing = ModelProjectTriangle(&run, sxy);
        if (!ModelOnScreen(&run, sxy, 3)) {
            continue;
        }
        ModelStoreXy(&run, layout, 0, sxy[0]);
        ModelStoreXy(&run, layout, 1, sxy[1]);
        if (!frontFacing) {
            continue;
        }
        GteCommand(GTE_CMD_AVSZ3);
        ModelStoreXy(&run, layout, 2, sxy[2]);
        depth = GteReadData(GTE_OTZ);
        run.numEmitted++;
        if (depth == 0) {
            continue;
        }
        GteLoadVertex(0, pNormal);
        GteCommand(GTE_CMD_NCS);
        ModelStoreWord(&run, offsetof(POLY_FT3, r0),
                       ModelPacketCode(&run) | (GteReadData(GTE_RGB2) & MODEL_COLOR_MASK));
        ModelLink(&run, layout, depth);
    }
    g_pCurModelLightData = (void*)pNormal;
    ModelRunEnd(&run);
}
