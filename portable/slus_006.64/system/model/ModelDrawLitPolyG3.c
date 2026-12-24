// Portable ModelDrawLitPolyG3: Gouraud triangles lit from the vertex normals
// (g_pCurModelNormals, indexed like the vertices). g_pCurModelLightData holds one colour
// and code word per triangle. The assembly also parks the three normal addresses in the
// first 12 bytes of the scratchpad; this version does not.
//
// Verified by portable/test/run.py against the retail routine: random vertices, normals, colours, light matrices,
// transforms, screen sizes, OT depth shifts and runs of 0 to 12 primitives; packets,
// ordering table, cursors and counters compared byte for byte.
#include "model_draw.h"

void ModelDrawLitPolyG3(ModelPacketNode* pPolys, short count) {
    ModelPacketLayout layout = MODEL_LAYOUT_G3;
    ModelRun run = ModelRunBegin(pPolys);
    const u32* pColor = (const u32*)g_pCurModelLightData;
    u32 sxy[3];
    u32 depth;
    int frontFacing;
    int i;

    for (i = count; i != 0; i--, pColor++, ModelRunNext(&run, layout.size)) {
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
        if (depth == 0) {
            continue;
        }
        run.numEmitted++;
        ModelLoadTriangle(g_pCurModelNormals, run.pIndices);
        GteWriteData(GTE_RGBC, *pColor);
        GteCommand(GTE_CMD_NCCT);
        ModelStoreWord(&run, offsetof(POLY_G3, r0),
                       (*pColor & MODEL_CODE_MASK) | (GteReadData(GTE_RGB0) & MODEL_COLOR_MASK));
        // the pad bytes of these two words get the code byte, as the GTE's FIFO holds it
        ModelStoreWord(&run, offsetof(POLY_G3, r1), GteReadData(GTE_RGB1));
        ModelStoreWord(&run, offsetof(POLY_G3, r2), GteReadData(GTE_RGB2));
        ModelLink(&run, layout, depth);
    }
    g_pCurModelLightData = (void*)pColor;
    ModelRunEnd(&run);
}
