// Portable ModelDrawEnvMapPolyFT3 and ModelSetEnvMapUvTransform: textured triangles whose
// texture coordinates come each frame from the rotated vertex normals.
//
// The assembly has no variables for the transform: ModelSetEnvMapUvTransform rewrites the
// shift and immediate fields of instructions inside ModelDrawEnvMapPolyFT3. Here it is
// g_ModelEnvMapUv, initialised to the values of the unpatched instructions.
//
// Verified by portable/test/run.py against the retail routines: random vertices, normals,
// transforms, shifts 0-31 and offsets set through the retail ModelSetEnvMapUvTransform (and
// the unpatched defaults), and runs of 0 to 12 triangles.
#include "model_draw.h"

static struct {
    u8 uShift, vShift;
    u8 uOffset, vOffset;
} g_ModelEnvMapUv = {6, 6, 0x40, 0x40};

// Shifts must be 0-31: the assembly ORs them unmasked into instructions.
void ModelSetEnvMapUvTransform(s16 uShift, s16 vShift, s32 uOffset, s32 vOffset) {
    g_ModelEnvMapUv.uShift = uShift;
    g_ModelEnvMapUv.vShift = vShift;
    g_ModelEnvMapUv.uOffset = uOffset;
    g_ModelEnvMapUv.vOffset = vOffset;
}

// Writes u, v for one vertex: the normal rotated by the GTE's rotation matrix, shifted
// (logically) and offset.
static void StoreUv(const ModelRun* pRun, u32 offset, const SVECTOR* pNormal) {
    GteLoadVertex(0, pNormal);
    GteCommand(GTE_CMD_MVMVA_RT_V0);
    pRun->pPacket[offset] = (GteReadData(GTE_MAC1) >> g_ModelEnvMapUv.uShift) + g_ModelEnvMapUv.uOffset;
    pRun->pPacket[offset + 1] = (GteReadData(GTE_MAC2) >> g_ModelEnvMapUv.vShift) + g_ModelEnvMapUv.vOffset;
}

void ModelDrawEnvMapPolyFT3(ModelPacketNode* pPolys, short count) {
    ModelPacketLayout layout = MODEL_LAYOUT_FT3;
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
        StoreUv(&run, offsetof(POLY_FT3, u0), &g_pCurModelNormals[run.pIndices[0]]);
        StoreUv(&run, offsetof(POLY_FT3, u1), &g_pCurModelNormals[run.pIndices[1]]);
        StoreUv(&run, offsetof(POLY_FT3, u2), &g_pCurModelNormals[run.pIndices[2]]);
        ModelLink(&run, layout, depth);
    }
    ModelRunEnd(&run);
}
