// Portable ModelDrawLitPolyFT4: flat textured quads lit at draw time.
// g_pCurModelLightData holds one face normal per quad; the light colour replaces the
// packet's colour and keeps its code.
//
// Verified by portable/test/run.py against the retail routine: random vertices, normals, light matrices,
// transforms, screen sizes, OT depth shifts and runs of 0 to 12 primitives; packets,
// ordering table, cursors and counters compared byte for byte.
#include "model_draw.h"

void ModelDrawLitPolyFT4(ModelPacketNode* pPolys, short count) {
    ModelPacketLayout layout = MODEL_LAYOUT_FT4;
    ModelRun run = ModelRunBegin(pPolys);
    const SVECTOR* pNormal = (const SVECTOR*)g_pCurModelLightData;
    u32 sxy[4];
    u32 depth;
    int vertex;
    int i;

    for (i = count; i != 0; i--, pNormal++, ModelRunNext(&run, layout.size)) {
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
        GteLoadVertex(0, pNormal);
        GteCommand(GTE_CMD_NCS);
        ModelStoreWord(&run, offsetof(POLY_FT4, r0),
                       ModelPacketCode(&run) | (GteReadData(GTE_RGB2) & MODEL_COLOR_MASK));
        for (vertex = 0; vertex < 4; vertex++) {
            ModelStoreXy(&run, layout, vertex, sxy[vertex]);
        }
        ModelLink(&run, layout, depth);
    }
    g_pCurModelLightData = (void*)pNormal;
    ModelRunEnd(&run);
}
