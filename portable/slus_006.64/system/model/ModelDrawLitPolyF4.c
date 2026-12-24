// Portable ModelDrawLitPolyF4: flat quads lit at draw time. g_pCurModelLightData holds a
// colour and code word and a face normal per quad.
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

void ModelDrawLitPolyF4(ModelPacketNode* pPolys, short count) {
    ModelPacketLayout layout = MODEL_LAYOUT_F4;
    ModelRun run = ModelRunBegin(pPolys);
    const ModelFaceLight* pLight = (const ModelFaceLight*)g_pCurModelLightData;
    u32 sxy[4];
    u32 depth;
    int vertex;
    int i;

    for (i = count; i != 0; i--, pLight++, ModelRunNext(&run, layout.size)) {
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
        GteWriteData(GTE_RGBC, pLight->color);
        GteLoadVertex(0, &pLight->normal);
        GteCommand(GTE_CMD_NCCS);
        for (vertex = 0; vertex < 4; vertex++) {
            ModelStoreXy(&run, layout, vertex, sxy[vertex]);
        }
        ModelStoreWord(&run, offsetof(POLY_F4, r0),
                       (pLight->color & MODEL_CODE_MASK) | (GteReadData(GTE_RGB2) & MODEL_COLOR_MASK));
        ModelLink(&run, layout, depth);
    }
    g_pCurModelLightData = (void*)pLight;
    ModelRunEnd(&run);
}
