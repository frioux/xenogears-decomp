// Portable ModelDrawLitPolyGT3: Gouraud textured triangles lit from the vertex normals.
// The packet keeps its code; the pad bytes after the second and third colours get the code
// byte of whatever the GTE's RGBC register holds, since this routine does not load it. The
// assembly also parks the three normal addresses in the first 12 bytes of the scratchpad;
// this version does not.
//
// Verified by portable/test/run.py against the retail routine: random vertices, normals, light matrices, leftover RGBC,
// transforms, screen sizes, OT depth shifts and runs of 0 to 12 primitives; packets,
// ordering table, cursors and counters compared byte for byte.
#include "model_draw.h"

void ModelDrawLitPolyGT3(ModelPacketNode* pPolys, short count) {
    ModelPacketLayout layout = MODEL_LAYOUT_GT3;
    ModelRun run = ModelRunBegin(pPolys);
    u32 sxy[3];
    u32 depth;
    int frontFacing;
    int i;

    for (i = count; i != 0; i--, ModelRunNext(&run, layout.size)) {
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
        GteCommand(GTE_CMD_NCT);
        ModelStoreWord(&run, offsetof(POLY_GT3, r0),
                       ModelPacketCode(&run) | (GteReadData(GTE_RGB0) & MODEL_COLOR_MASK));
        ModelStoreWord(&run, offsetof(POLY_GT3, r1), GteReadData(GTE_RGB1));
        ModelStoreWord(&run, offsetof(POLY_GT3, r2), GteReadData(GTE_RGB2));
        ModelLink(&run, layout, depth);
    }
    ModelRunEnd(&run);
}
