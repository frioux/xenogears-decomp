// Portable ModelDrawLitPolyF3: flat triangles lit at draw time. g_pCurModelLightData holds
// a colour and code word and a face normal per triangle. There is no depth 0 test.
//
// Verified by portable/test/run.py against the retail routine: random vertices, light data, light matrices,
// transforms, screen sizes, OT depth shifts and runs of 0 to 12 primitives; packets,
// ordering table, cursors and counters compared byte for byte.
#include "model_draw.h"

typedef struct {
    /* 0x0 */ u32 color;  // unlit colour and GPU code
    /* 0x4 */ SVECTOR normal;
} ModelFaceLight;  // Size: 0xC
STATIC_ASSERT_SIZEOF(ModelFaceLight, 0xC);

void ModelDrawLitPolyF3(ModelPacketNode* pPolys, short count) {
    ModelPacketLayout layout = MODEL_LAYOUT_F3;
    ModelRun run = ModelRunBegin(pPolys);
    const ModelFaceLight* pLight = (const ModelFaceLight*)g_pCurModelLightData;
    u32 sxy[3];
    int frontFacing;
    int i;

    for (i = count; i != 0; i--, pLight++, ModelRunNext(&run, layout.size)) {
        frontFacing = ModelProjectTriangle(&run, sxy);
        if (!ModelOnScreen(&run, sxy, 3)) {
            continue;
        }
        GteCommand(GTE_CMD_AVSZ3);
        ModelStoreXy(&run, layout, 0, sxy[0]);
        ModelStoreXy(&run, layout, 1, sxy[1]);
        ModelStoreXy(&run, layout, 2, sxy[2]);
        if (!frontFacing) {
            continue;
        }
        run.numEmitted++;
        GteWriteData(GTE_RGBC, pLight->color);
        GteLoadVertex(0, &pLight->normal);
        GteCommand(GTE_CMD_NCCS);
        ModelStoreWord(&run, offsetof(POLY_F3, r0),
                       (pLight->color & MODEL_CODE_MASK) | (GteReadData(GTE_RGB2) & MODEL_COLOR_MASK));
        ModelLink(&run, layout, GteReadData(GTE_OTZ));
    }
    g_pCurModelLightData = (void*)pLight;
    ModelRunEnd(&run);
}
