#include "common.h"
#include "system/memory.h"
#include "system/model.h"
#include "system/debug.h"
#include "main/main.h"
#include "psyq/inline_c.h"
#include "system/graphics.h"
#include "system/math.h"

// ModelInitializePacket's flags to the ModelPacketInit* handlers
#define MODEL_INIT_LIT 0x1 // colour the primitive from a normal
#define MODEL_INIT_STORE_LIGHT_DATA 0x2
#define MODEL_INIT_FROM_LIGHT_DATA 0x4 // relight what an earlier call stored
// What ModelPacketSetTexPage and ModelPacketSetClut do with a model's own words
#define MODEL_TEXPAGE_OWN 0
#define MODEL_TEXPAGE_REBASED 1 // its page, moved to g_ModelBaseTexPage
#define MODEL_TEXPAGE_REPLACED 2 // g_ModelBaseTexPage
#define MODEL_CLUT_REBASED 0 // moved to g_ModelBaseClut
#define MODEL_CLUT_OWN 1
// Codes of the primitive list's texture page and CLUT records
#define MODEL_PRIM_CODE_TEXTURE 0xC0 // their high nibble
#define MODEL_PRIM_CODE_TEXPAGE 0xC4
#define MODEL_PRIM_CODE_CLUT 0xC8
// ModelLoadImageList: an entry's tag, and what the mode arguments do with the two
// positions the entry carries (by default their sum is used)
#define MODEL_IMAGE_TAG_PIXELS 0x1100
#define MODEL_IMAGE_TAG_CLUT 0x1101
#define MODEL_IMAGE_REPLACE_ORIGIN 1 // the argument plus the second position
#define MODEL_IMAGE_ADD_TO_ORIGIN 2

extern u32 g_ModelClipRight;
extern u32 g_ModelClipBottom;
extern u8 g_HeapStart;
extern s32 g_ModelTextureMode;
extern s32 g_ModelClutMode;
extern u16 g_ModelTexPage;
extern u16 g_ModelClut;
extern s32 g_ModelBaseTexPage;
extern s32 g_ModelBaseClut;

extern void* g_pCurModelLightData;
extern SVECTOR* g_pCurModelNormals;

extern u8* g_pCurModelPrimData;

typedef int (*ModelPrimInitFn_t)(void* pPrim, short* pIndices, int flags);

extern int ModelPartIsCulled(ModelPart* pModelPart, s32 testFlags);

// The vertex indices of one quad, packed two to a word.
typedef struct {
    /* 0x0 */ u32 indices01;
    /* 0x4 */ u32 indices23;
} ModelQuadIndices; // Size: 0x8

extern MATRIX g_ModelLightDirections;
extern MATRIX g_ModelLightColors;

// .data
// Indexed by ModelPacketNode.flags. handlers is indexed by ModelRenderPacket's render
// mode; where a type has no handler of its own for a mode, it draws unlit.
ModelPacketType g_ModelPacketTypes[17] = {
    {{ModelDrawPolysAverageZ_F3, ModelDrawLitPolyF3, ModelDrawTrianglesFarZ_F3, ModelDrawTrianglesNearZ_F3, ModelDrawPolysAverageZ_F3, ModelDrawPolysAverageZ_F3},
     ModelPacketInitPolyF3, 8, sizeof(UntexturedPrimitive), sizeof(POLY_F3)},
    {{ModelDrawPolysAverageZ_FT3, ModelDrawLitPolyFT3, ModelDrawTrianglesFarZ_FT3, ModelDrawTrianglesNearZ_FT3, ModelDrawDepthCuedTrianglesAverageZ_FT3, ModelDrawDepthCuedPolyFT3FarZ},
     ModelPacketInitPolyFT3, 8, sizeof(TexturedTrianglePrimitive), sizeof(POLY_FT3)},
    {{ModelDrawPolysAverageZ_G3, ModelDrawLitPolyG3, ModelDrawTrianglesFarZ_G3, ModelDrawTrianglesNearZ_G3, ModelDrawPolysAverageZ_G3, ModelDrawPolysAverageZ_G3},
     ModelPacketInitPolyG3, 8, sizeof(UntexturedPrimitive), sizeof(POLY_G3)},
    {{ModelDrawPolysAverageZ, ModelDrawLitPolyGT3, ModelDrawTrianglesFarZ, ModelDrawTrianglesNearZ, ModelDrawPolysAverageZ, ModelDrawPolysAverageZ},
     ModelPacketInitPolyGT3, 8, sizeof(TexturedTrianglePrimitive), sizeof(POLY_GT3)},
    {{ModelDrawPolysAverageZ_F3, ModelDrawPolysAverageZ_F3, ModelDrawTrianglesFarZ_F3, ModelDrawTrianglesNearZ_F3, ModelDrawPolysAverageZ_F3, ModelDrawPolysAverageZ_F3},
     ModelPacketInitUnlitPolyF3, 8, sizeof(UntexturedPrimitive), sizeof(POLY_F3)},
    {{ModelDrawPolysAverageZ_FT3, ModelDrawPolysAverageZ_FT3, ModelDrawTrianglesFarZ_FT3, ModelDrawTrianglesNearZ_FT3, ModelDrawDepthCuedTrianglesAverageZ_FT3, ModelDrawDepthCuedPolyFT3FarZ},
     ModelPacketInitUnlitPolyFT3, 8, sizeof(TexturedTrianglePrimitive), sizeof(POLY_FT3)},
    {{ModelDrawPolysAverageZ_G3, ModelDrawPolysAverageZ_G3, ModelDrawTrianglesFarZ_G3, ModelDrawTrianglesNearZ_G3, ModelDrawPolysAverageZ_G3, ModelDrawPolysAverageZ_G3},
     ModelPacketInitPolyG3_2, 8, sizeof(UntexturedPrimitive), sizeof(POLY_G3)},
    {{ModelDrawPolysAverageZ, ModelDrawPolysAverageZ, ModelDrawTrianglesFarZ, ModelDrawTrianglesNearZ, ModelDrawPolysAverageZ, ModelDrawPolysAverageZ},
     ModelPacketInitPolyGT3, 8, sizeof(TexturedTrianglePrimitive), sizeof(POLY_GT3)},
    {{ModelDrawPolysAverageZ_F4, ModelDrawLitPolyF4, ModelDrawQuadsFarZ_F4, ModelDrawQuadsNearZ_F4, ModelDrawPolysAverageZ_F4, ModelDrawPolysAverageZ_F4},
     ModelPacketInitPolyF4, 8, sizeof(UntexturedPrimitive), sizeof(POLY_F4)},
    {{ModelDrawPolysAverageZ_FT4, ModelDrawLitPolyFT4, ModelDrawQuadsFarZ_FT4, ModelDrawQuadsNearZ_FT4, ModelDrawDepthCuedPolyFT4AverageZ, ModelDrawDepthCuedPolyFT4FarZ},
     ModelPacketInitPolyFT4, 8, sizeof(TexturedQuadPrimitive), sizeof(POLY_FT4)},
    {{ModelDrawPolysAverageZ_G4, ModelDrawPolysAverageZ_G4, ModelDrawQuadsFarZ_G4, ModelDrawQuadsNearZ_G4, ModelDrawPolysAverageZ_G4, ModelDrawPolysAverageZ_G4},
     ModelPacketInitPolyG4, 8, sizeof(UntexturedPrimitive), sizeof(POLY_G4)},
    {{ModelDrawPolysAverageZ_GT4, ModelDrawPolysAverageZ_GT4, ModelDrawQuadsFarZ, ModelDrawQuadsNearZ, ModelDrawPolysAverageZ_GT4, ModelDrawPolysAverageZ_GT4},
     ModelPacketInitPolyGT4, 8, sizeof(TexturedQuadPrimitive), sizeof(POLY_GT4)},
    {{ModelDrawPolysAverageZ_F4, ModelDrawPolysAverageZ_F4, ModelDrawQuadsFarZ_F4, ModelDrawQuadsNearZ_F4, ModelDrawPolysAverageZ_F4, ModelDrawPolysAverageZ_F4},
     ModelPacketInitUnlitPolyF4, 8, sizeof(UntexturedPrimitive), sizeof(POLY_F4)},
    {{ModelDrawPolysAverageZ_FT4, ModelDrawPolysAverageZ_FT4, ModelDrawQuadsFarZ_FT4, ModelDrawQuadsNearZ_FT4, ModelDrawDepthCuedPolyFT4AverageZ, ModelDrawDepthCuedPolyFT4FarZ},
     ModelPacketInitUnlitPolyFT4, 8, sizeof(TexturedQuadPrimitive), sizeof(POLY_FT4)},
    {{ModelDrawPolysAverageZ_G4, ModelDrawPolysAverageZ_G4, ModelDrawQuadsFarZ_G4, ModelDrawQuadsNearZ_G4, ModelDrawPolysAverageZ_G4, ModelDrawPolysAverageZ_G4},
     ModelPacketInitPolyG4, 8, sizeof(UntexturedPrimitive), sizeof(POLY_G4)},
    {{ModelDrawPolysAverageZ_GT4, ModelDrawPolysAverageZ_GT4, ModelDrawQuadsFarZ, ModelDrawQuadsNearZ, ModelDrawPolysAverageZ_GT4, ModelDrawPolysAverageZ_GT4},
     ModelPacketInitPolyGT4, 8, sizeof(TexturedQuadPrimitive), sizeof(POLY_GT4)},
    {{ModelDrawEnvMapPolyFT3, ModelDrawEnvMapPolyFT3, ModelDrawEnvMapPolyFT3, ModelDrawEnvMapPolyFT3, ModelDrawEnvMapPolyFT3, ModelDrawEnvMapPolyFT3},
     ModelPacketInitEnvMapPolyFT3, 8, sizeof(UntexturedPrimitive), sizeof(POLY_FT3)},
};

// When a model file has been loaded somewhere in memory, the relative pointers
// in the file needs to be resolved to their concrete address.
int ModelResolvePointers(ModelFileHeader* pModelFile) {
    int numParts;
    int i;
    int j;
    ModelPart* pCurPart;
    ModelLodDeltas* pLods;

    i = pModelFile->flags;
    numParts = pModelFile->numModelParts;
    if ((i & 1) == 0) {
        pModelFile->flags = i | 1;
    
        pCurPart = pModelFile->modelParts;
        for (i = 0; i < numParts; i++) {
            pCurPart->pVertices = (SVECTOR *)((mem_addr)pCurPart->pVertices + (mem_addr)pModelFile);
            pCurPart->pNormals = (SVECTOR *)((mem_addr)pCurPart->pNormals + (mem_addr)pModelFile);
            pCurPart->pNodes = (ModelPacketNode *)((mem_addr)pCurPart->pNodes + (mem_addr)pModelFile);
            pCurPart->pColors = (CVECTOR *)((mem_addr)pCurPart->pColors + (mem_addr)pModelFile);
            
            if (pCurPart->pLodData != NULL) {
                pCurPart->pLodData = (u32 *)((mem_addr)pCurPart->pLodData + (mem_addr)pModelFile);
                pLods = (ModelLodDeltas*)(pCurPart->pLodData + 1);
                for (j = *pCurPart->pLodData; j != -1; j--) {
                    pLods[j].pDeltas = (ModelVertexDelta*)((mem_addr)pLods[j].pDeltas + (mem_addr)pModelFile);
                    pLods[j].pDeltasHigh = (ModelVertexDelta*)((mem_addr)pLods[j].pDeltasHigh + (mem_addr)pModelFile);
                }
            }
            
            pCurPart++;
        }
    }

    return numParts;
}

int ModelUnresolvePointers(ModelFileHeader* pModelFile) {
    int numParts;
    int i;
    int j;
    ModelPart* pCurPart;
    ModelLodDeltas* pLods;

    i = pModelFile->flags;
    numParts = pModelFile->numModelParts;
    if ((i & 1) == 0) {
        return numParts;
    }

    pModelFile->flags = i & ~1;
    pCurPart = pModelFile->modelParts;
    for (i = 0; i < numParts; i++) {
        pCurPart->pVertices = (SVECTOR *)((mem_addr)pCurPart->pVertices - (mem_addr)pModelFile);
        pCurPart->pNormals = (SVECTOR *)((mem_addr)pCurPart->pNormals - (mem_addr)pModelFile);
        pCurPart->pNodes = (ModelPacketNode *)((mem_addr)pCurPart->pNodes - (mem_addr)pModelFile);
        pCurPart->pColors = (CVECTOR *)((mem_addr)pCurPart->pColors - (mem_addr)pModelFile);

        if (pCurPart->pLodData != NULL) {
            pLods = (ModelLodDeltas*)(pCurPart->pLodData + 1);
            for (j = *pCurPart->pLodData; j != -1; j--) {
                pLods[j].pDeltas = (ModelVertexDelta*)((mem_addr)pLods[j].pDeltas - (mem_addr)pModelFile);
                pLods[j].pDeltasHigh = (ModelVertexDelta*)((mem_addr)pLods[j].pDeltasHigh - (mem_addr)pModelFile);
            }
            pCurPart->pLodData = (u32 *)((mem_addr)pCurPart->pLodData - (mem_addr)pModelFile);
        }

        pCurPart++;
    }

    return numParts;
}

void ModelPartResolvePointers(ModelPart* pModelPart) {
    u_short flags;
    ModelLodDeltas* pLods;
    int j;

    flags = pModelPart->flags;
    if (flags & MODEL_FLAG_POINTERS_RESOLVED) {
        return;
    }
    pModelPart->flags = flags | MODEL_FLAG_POINTERS_RESOLVED;
    pModelPart->pVertices = (SVECTOR *)((mem_addr)pModelPart->pVertices + (mem_addr)pModelPart);
    pModelPart->pNormals = (SVECTOR *)((mem_addr)pModelPart->pNormals + (mem_addr)pModelPart);
    pModelPart->pNodes = (ModelPacketNode *)((mem_addr)pModelPart->pNodes + (mem_addr)pModelPart);
    pModelPart->pColors = (CVECTOR *)((mem_addr)pModelPart->pColors + (mem_addr)pModelPart);
    if (pModelPart->pLodData != NULL) {
        pModelPart->pLodData = (u32 *)((mem_addr)pModelPart->pLodData + (mem_addr)pModelPart);
        pLods = (ModelLodDeltas*)(pModelPart->pLodData + 1);
        for (j = *pModelPart->pLodData; j != -1; j--) {
            pLods[j].pDeltas = (ModelVertexDelta*)((mem_addr)pLods[j].pDeltas + (mem_addr)pModelPart);
            pLods[j].pDeltasHigh = (ModelVertexDelta*)((mem_addr)pLods[j].pDeltasHigh + (mem_addr)pModelPart);
        }
    }
}

int ModelFileTrimHeapBlock(ModelFileHeader* pModelFile) {
    u_int flags;

    flags = pModelFile->flags;
    if (flags & MODEL_FILE_FLAG_TRIMMED) {
        return 1;
    }
    pModelFile->flags = flags | MODEL_FILE_FLAG_TRIMMED;
    HeapInsertAlloc((HeapBlock*)pModelFile, (mem_addr)pModelFile->modelParts[0].pColors - (mem_addr)pModelFile);
    return 0;
}

int ModelPartTrimHeapBlock(ModelPart* pModelPart) {
    u_short flags;

    flags = pModelPart->flags;
    if (flags & MODEL_FLAG_TRIMMED) {
        return 1;
    }
    pModelPart->flags = flags | MODEL_FLAG_TRIMMED;
    HeapInsertAlloc((HeapBlock*)pModelPart, (mem_addr)pModelPart->pColors - (mem_addr)pModelPart);
    pModelPart->pColors = NULL;
    return 0;
}

void SetNearColor(u_char r, u_char g, u_char b) {
    ((CVECTOR*)&g_NearColor)->r = r;
    ((CVECTOR*)&g_NearColor)->g = g;
    ((CVECTOR*)&g_NearColor)->b = b;
}

// Render a model part's packet.
// This usually calls into a handler for the chosen render path, where
// vertices are converted from local to screen space, clipping is performed,
// and the primitives in the packet is added to the OT provided.
int ModelRenderPacket(ModelPart* pModelPart, void* pPacket, u32* pOt, u32 renderMode) {
    ModelPacketNode* pNode;
    ModelPacketType* pType;
    ModelPacketRenderFn pFnRender;
    int i;

    if (g_ModelRenderTestFlags != 0 && ModelPartIsCulled(pModelPart, g_ModelRenderTestFlags) != 0) {
        return 0;
    }

    i = pModelPart->nodeCount;
    g_pCurModelPacket = pPacket;
    g_pCurModelOt = pOt;
    g_pCurModelPacketNode = pModelPart->pNodes;
    g_pCurModelLightData = pModelPart->pLightData;
    g_pCurModelNormals = pModelPart->pNormals;
    g_pCurModelVertices = pModelPart->pVertices;
    g_ModelPolyCount += pModelPart->polyCount;

    while (--i != -1) {
        pNode = g_pCurModelPacketNode;
        pType = &g_ModelPacketTypes[pNode->flags];
        switch (renderMode) {
            case 0:
                pFnRender = pType->handlers[0];
                break;
            case 1:
                pFnRender = pType->handlers[1];
                break;
            case 2:
                pFnRender = pType->handlers[2];
                break;
            case 3:
                pFnRender = pType->handlers[3];
                break;
            case 4:
                pFnRender = pType->handlers[4];
                break;
            case 5:
                pFnRender = pType->handlers[5];
                break;
        }
        g_pCurModelPacketNode++;
        pFnRender(g_pCurModelPacketNode, pNode->count);
        g_pCurModelPacketNode = (ModelPacketNode*)((u8*)g_pCurModelPacketNode + pNode->count * pType->nodeStride);
    }

    return 1;
}

// Initialize a model part's packet.
// This involves setting primitive code and len, color (which can include light computation),
// and UVs, texture page and clut for textured primitives.
void ModelInitializePacket(ModelPart* pModelPart, void* pPacket, int mode) {
    ModelPacketNode* pNode;
    ModelPacketType* pType;
    ModelPrimInitFn_t pFnInit;
    int numNodes;
    int count;
    int initFlags;
    u_short partFlags;

    g_pCurModelPacket = pPacket;
    if (!(pModelPart->flags & MODEL_FLAG_HAS_LIGHT_DATA) && pModelPart->lightDataSize != 0 && mode != 0) {
        HeapSetCurrentContentType(HEAP_CONTENT_MODEL_LIGHT);
        pModelPart->pLightData = HeapAlloc(pModelPart->lightDataSize, 0);
        pModelPart->flags |= MODEL_FLAG_HAS_LIGHT_DATA;
    }

    g_pCurModelPacketNode = pModelPart->pNodes;
    g_pCurModelPrimData = (u8*)pModelPart->pColors;
    g_pCurModelNormals = pModelPart->pNormals;
    g_pCurModelVertices = pModelPart->pVertices;
    g_pCurModelLightData = pModelPart->pLightData;
    partFlags = pModelPart->flags;

    switch (mode) {
        case 0:
            initFlags = 0;
            break;
        case 2:
            if (partFlags & MODEL_FLAG_LIGHT_DATA_BUILT) {
                if (partFlags & MODEL_FLAG_HAS_LIGHT_DATA) {
                    initFlags = MODEL_INIT_FROM_LIGHT_DATA;
                } else {
                    initFlags = MODEL_INIT_LIT;
                }
            } else {
                if (partFlags & MODEL_FLAG_HAS_LIGHT_DATA) {
                    initFlags = MODEL_INIT_LIT | MODEL_INIT_STORE_LIGHT_DATA;
                    pModelPart->flags = partFlags | MODEL_FLAG_LIGHT_DATA_BUILT;
                } else {
                    initFlags = MODEL_INIT_LIT;
                }
            }
            break;
        case 1:
            initFlags = MODEL_INIT_LIT;
            break;
        case 3:
            if (partFlags & MODEL_FLAG_HAS_LIGHT_DATA) {
                initFlags = MODEL_INIT_LIT | MODEL_INIT_STORE_LIGHT_DATA;
                pModelPart->flags = partFlags | MODEL_FLAG_LIGHT_DATA_BUILT;
            }
            break;
    }

    numNodes = pModelPart->nodeCount;
    g_ModelPolyCount += pModelPart->polyCount;

    while (--numNodes != -1) {
        pNode = g_pCurModelPacketNode;
        count = pNode->count;
        g_pCurModelPacketNode++;
        pType = &g_ModelPacketTypes[pNode->flags];
        pFnInit = (ModelPrimInitFn_t)pType->pFnInitPrims;
        while (--count != -1) {
            if (pFnInit(g_pCurModelPrimData, (short*)g_pCurModelPacketNode, (s16)initFlags)) {
                g_pCurModelPacketNode = (ModelPacketNode*)((u8*)g_pCurModelPacketNode + pType->nodeStride);
                g_pCurModelPacket += pType->packetStride;
                g_pCurModelPrimData += pType->primStride;
            } else {
                g_pCurModelPrimData += 4;
                count++;
            }
        }
    }

    ModelPacketClearTextureOverrides();
}

void ModelAllocatePackets(ModelPart* pModelPart, void** pPacket1, void** pPacket2) {
    void* pPacketBuffer;

    HeapSetCurrentContentType(HEAP_CONTENT_MODEL_PACKET);
    pPacketBuffer = HeapAlloc(pModelPart->modelPacketSize * 2, 0x0);
    *pPacket1 = pPacketBuffer;
    *pPacket2 = pPacketBuffer + pModelPart->modelPacketSize;
}

void ModelPartFreeLightData(ModelPart* pModelPart) {
    if (pModelPart->flags & MODEL_FLAG_HAS_LIGHT_DATA) {
        HeapFree(pModelPart->pLightData);
        pModelPart->flags &= ~MODEL_FLAG_HAS_LIGHT_DATA;
    }
}

void ModelPacketSetBaseTexPage(int x, int y) {
    g_ModelBaseTexPage = GetTPage(0, 0, (u_short)x, (u_short)y) & 0x1F;
    g_ModelTextureMode = MODEL_TEXPAGE_REBASED;
}

void ModelPacketSetTexPageOverride(u_short tpage) {
    g_ModelBaseTexPage = tpage;
    g_ModelTextureMode = MODEL_TEXPAGE_REPLACED;
}

void ModelPacketSetBaseClut(int x, int y) {
    g_ModelBaseClut = GetClut((u_short)x, (u_short)y) & 0xFFF0;
    g_ModelClutMode = MODEL_CLUT_REBASED;
}

void ModelPacketClearTextureOverrides(void) {
    g_ModelTextureMode = MODEL_TEXPAGE_OWN;
    g_ModelClutMode = MODEL_CLUT_OWN;
}

void ModelPacketSetTexPage(PrimitiveHeader* pPrim) {
    g_ModelTexPage = pPrim->texpageAndClut;
    if (g_ModelTextureMode == MODEL_TEXPAGE_REBASED) {
        g_ModelTexPage = g_ModelTexPage & 0xFFE0;
        g_ModelTexPage = g_ModelTexPage | g_ModelBaseTexPage;
    } else if (g_ModelTextureMode == MODEL_TEXPAGE_REPLACED) {
        g_ModelTexPage = g_ModelBaseTexPage;
    }
}

void ModelPacketSetClut(PrimitiveHeader* pPrim) {
    g_ModelClut = pPrim->texpageAndClut;
    if (g_ModelClutMode == MODEL_CLUT_REBASED) {
        g_ModelClut = g_ModelClut & 0xF;
        g_ModelClut = g_ModelClut | g_ModelBaseClut;
    }
}

u_int ModelPacketSetTextureData(PrimitiveHeader* pPrim) {
    if ((pPrim->code & 0xF0) == MODEL_PRIM_CODE_TEXTURE) {
        switch (pPrim->code) {
            case MODEL_PRIM_CODE_TEXPAGE:
                ModelPacketSetTexPage(pPrim);
                return PRIM_HAS_TEX_DATA;
            case MODEL_PRIM_CODE_CLUT:
                ModelPacketSetClut(pPrim);
                return PRIM_HAS_TEX_DATA;
            default:
                return PRIM_NO_TEX_DATA;
        }
    }
    return PRIM_NO_TEX_DATA;
}

// ---------------------------------------------
// This block of functions are initializer handlers which initializes
// primitives in model packets for rendering. The naming of the functions are
// quite vague for now, and should be renamed to something better if it turns out
// any of these handlers are used in specific ways.
//
// Initializing a primitive for the model packet typically involves setting the length,
// primitive code, color (which can entail lighting computation) and UVs, tpage
// and clut if the primitive is a textured one.
// ---------------------------------------------
u_int ModelPacketInitPolyF3(UntexturedPrimitive* pPrim, short* pIndices, u_int flags) {
    SVECTOR vecNormal;
    POLY_F3* pPoly;

    pPoly = g_pCurModelPacket;
    setlen(pPoly, 4);

    // Compute color from triangle normal and color in pPrim
    if (flags & MODEL_INIT_LIT) {
        // Store prim code and normal in light data
        if (flags & MODEL_INIT_STORE_LIGHT_DATA) {
            *(u32*)g_pCurModelLightData = *(u32*)pPrim;

            MathTriangleNormal(
                &g_pCurModelVertices[pIndices[0]], 
                &g_pCurModelVertices[pIndices[1]], 
                &g_pCurModelVertices[pIndices[2]], 
                (SVECTOR*)(g_pCurModelLightData += sizeof(P_CODE))
            );
            NormalColorCol((SVECTOR*)g_pCurModelLightData, 
                           (CVECTOR*)pPrim, 
                           (CVECTOR*)&pPoly->r0);
            g_pCurModelLightData += sizeof(SVECTOR);
            pPoly->code = pPrim->code;
        } else {
            // Don't store stuff in light data
            MathTriangleNormal(
                &g_pCurModelVertices[pIndices[0]],
                &g_pCurModelVertices[pIndices[1]],
                &g_pCurModelVertices[pIndices[2]],
                &vecNormal
            );
            NormalColorCol(&vecNormal, (CVECTOR*)pPrim, (CVECTOR*)&pPoly->r0);
            pPoly->code = pPrim->code;
        }
    } else if ((flags & MODEL_INIT_FROM_LIGHT_DATA)) {
        // Here, the P_CODE is expected to be set beforehand?
        g_pCurModelLightData += sizeof(P_CODE);
        NormalColorCol((SVECTOR*)g_pCurModelLightData, (CVECTOR*)pPrim, (CVECTOR*)&pPoly->r0);
        g_pCurModelLightData += sizeof(SVECTOR);
        pPoly->code = pPrim->code;
    } else {
        // Use color of pPrim instead of computing it from normal
        *(u32*)&pPoly->r0 = *(u32*)pPrim;
    }
    return 1;
}

u_int ModelPacketInitUnlitPolyF3(UntexturedPrimitive* pPrim, short* pIndices, u_int flags) {
    POLY_F3* pPoly;

    pPoly = (POLY_F3*)g_pCurModelPacket;
    setlen(pPoly, 4);
    *(u32*)&pPoly->r0 = *(u32*)pPrim;
    return 1;
}

// TODO: This one is a bit weird because the primitive stride is 0x18,
// and POLY_F4 is the only poly primitive which fits this size. However,
// in this case setlen(pPoly, 4) is wrong and should have been setlen(pPoly, 5)
u_int ModelPacketInitPolyF4(UntexturedPrimitive* pPrim, short* pIndices, u_int flags) {
    SVECTOR vecNormal;
    POLY_F4* pPoly;

    pPoly = g_pCurModelPacket;
    setlen(pPoly, 4);
    
    if (flags & MODEL_INIT_LIT) {
        if (flags & MODEL_INIT_STORE_LIGHT_DATA) {
            *(u32*)g_pCurModelLightData = *(u32*)pPrim;
            MathTriangleNormal(
                &g_pCurModelVertices[pIndices[0]], 
                &g_pCurModelVertices[pIndices[1]], 
                &g_pCurModelVertices[pIndices[2]], 
                (SVECTOR*)(g_pCurModelLightData += 4)
            );
            NormalColorCol(
                (SVECTOR*)g_pCurModelLightData, 
                (CVECTOR*)pPrim, 
                (CVECTOR*)&pPoly->r0
            );
            g_pCurModelLightData += sizeof(SVECTOR);
            pPoly->code = pPrim->code;
        } else {
            MathTriangleNormal(
                &g_pCurModelVertices[pIndices[0]], 
                &g_pCurModelVertices[pIndices[1]], 
                &g_pCurModelVertices[pIndices[2]], 
                &vecNormal
            );
            NormalColorCol(&vecNormal, (CVECTOR*)pPrim, (CVECTOR*)&pPoly->r0);
            pPoly->code = pPrim->code;
        }
    } else if (flags & MODEL_INIT_FROM_LIGHT_DATA) {
        g_pCurModelLightData += sizeof(P_CODE);
        NormalColorCol(
            (SVECTOR*)g_pCurModelLightData, 
            (CVECTOR*)pPrim, 
            (CVECTOR*)&pPoly->r0
        );
        g_pCurModelLightData += sizeof(SVECTOR);
        pPoly->code = pPrim->code;
    } else {
        *(u32*)&pPoly->r0 = *(u32*)pPrim;
    }
    return 1;
}

u_int ModelPacketInitUnlitPolyF4(UntexturedPrimitive* pPrim, short* pIndices, u_int flags) {
    POLY_F4* pPoly;

    pPoly = g_pCurModelPacket;
    setlen(pPoly, 5);
    *(u32*)&pPoly->r0 = *(u32*)pPrim;
    return 1;
}

u_int ModelPacketInitUnlitPolyFT4(TexturedQuadPrimitive* pPrim, short* pIndices, u_int flags) {
    POLY_FT4* pPoly;
    
    if (ModelPacketSetTextureData(pPrim) == PRIM_HAS_TEX_DATA) {
        return 0;
    }

    pPoly = (POLY_FT4*)g_pCurModelPacket;
    setlen(pPoly, 9);
    *(u32*)&pPoly->r0 = *(u32*)&pPrim->r;
    *(u32*)&pPoly->u0 = *(u16*)&pPrim->u0 | (g_ModelClut << 0x10);
    *(u32*)&pPoly->u1 = *(u16*)&pPrim->u1 | (g_ModelTexPage << 0x10);
    *(u16*)&pPoly->u2 = *(u16*)&pPrim->u2;
    *(u16*)&pPoly->u3 = *(u16*)&pPrim->u3;
    return 1;
}

u_int ModelPacketInitPolyG4(UntexturedPrimitive* pPrim, short* pIndices, u_int flags) {
    POLY_G4* pPoly;

    pPoly = g_pCurModelPacket;
    setlen(pPoly, 8);
    NormalColorCol3(
        &g_pCurModelNormals[pIndices[0]], 
        &g_pCurModelNormals[pIndices[1]],
        &g_pCurModelNormals[pIndices[2]],
        (CVECTOR*)&pPrim->r,
        &pPoly->r0,
        &pPoly->r1,
        &pPoly->r2
    );
    NormalColorCol(
        &g_pCurModelNormals[pIndices[3]], 
        (CVECTOR*)&pPrim->r,
        &pPoly->r3
    );

    setcode(pPoly, pPrim->code);
    
    return 1;
}

u_int ModelPacketInitPolyGT4(TexturedQuadPrimitive* pPrim, short* pIndices, u_int flags) {
    POLY_GT4* pPoly;

    if (ModelPacketSetTextureData(pPrim) == PRIM_HAS_TEX_DATA) {
        return 0;
    }
    
    pPoly = g_pCurModelPacket;
    setlen(pPoly, 12);
    
    NormalColor3(
        &g_pCurModelNormals[pIndices[0]], 
        &g_pCurModelNormals[pIndices[1]],
        &g_pCurModelNormals[pIndices[2]],
        &pPoly->r0,
        &pPoly->r1,
        &pPoly->r2
    );
    NormalColor(&g_pCurModelNormals[pIndices[3]], &pPoly->r3);
    
    *(u32*)&pPoly->u0 = *(u16*)&pPrim->u0 | (g_ModelClut << 0x10);
    *(u32*)&pPoly->u1 = *(u16*)&pPrim->u1 | (g_ModelTexPage << 0x10);
    *(u16*)&pPoly->u2 = *(u16*)&pPrim->u2;
    *(u16*)&pPoly->u3 = *(u16*)&pPrim->u3;

    setcode(pPoly, pPrim->code);
    return 1;
}

u_int ModelPacketInitPolyG4_2(UntexturedPrimitive* pPrim, short* pIndices, u_int flags) {
    POLY_G4* pPoly;

    pPoly = g_pCurModelPacket;
    setlen(pPoly, 8);

    *(u32*)&pPoly->r0 = *(u32*)&pPrim->r;
    
    NormalColorCol3(
        &g_pCurModelNormals[pIndices[0]], 
        &g_pCurModelNormals[pIndices[1]],
        &g_pCurModelNormals[pIndices[2]],
        (CVECTOR*)&pPrim->r,
        &pPoly->r0,
        &pPoly->r1,
        &pPoly->r2
    );
    NormalColorCol(
        &g_pCurModelNormals[pIndices[3]], 
        (CVECTOR*)&pPrim->r,
        &pPoly->r3
    );

    setcode(pPoly, pPrim->code);
    
    return 1;
}

u_int ModelPacketInitPolyGT4_2(TexturedQuadPrimitive* pPrim, short* pIndices, u_int flags) {
    POLY_GT4* pPoly;

    if (ModelPacketSetTextureData(pPrim) == PRIM_HAS_TEX_DATA) {
        return 0;
    }
    
    pPoly = g_pCurModelPacket;
    setlen(pPoly, 12);
    
    NormalColor3(
        &g_pCurModelNormals[pIndices[0]], 
        &g_pCurModelNormals[pIndices[1]],
        &g_pCurModelNormals[pIndices[2]],
        &pPoly->r0,
        &pPoly->r1,
        &pPoly->r2
    );
    NormalColor(&g_pCurModelNormals[pIndices[3]], &pPoly->r3);
    
    *(u32*)&pPoly->u0 = *(u16*)&pPrim->u0 | (g_ModelClut << 0x10);
    *(u32*)&pPoly->u1 = *(u16*)&pPrim->u1 | (g_ModelTexPage << 0x10);
    *(u16*)&pPoly->u2 = *(u16*)&pPrim->u2;
    *(u16*)&pPoly->u3 = *(u16*)&pPrim->u3;

    setcode(pPoly, pPrim->code);
    return 1;
}

u_int ModelPacketInitPolyFT4(TexturedQuadPrimitive* pPrim, short* pVertexIndices, u_int flags) {
    SVECTOR vecNormal;
    POLY_FT4* pPoly;

    if (ModelPacketSetTextureData(pPrim) == PRIM_HAS_TEX_DATA) {
        return 0;
    }
    
    pPoly = g_pCurModelPacket;
    setlen(pPoly, 9);

    *(u32*)&pPoly->u0 = *(u16*)&pPrim->u0 | (g_ModelClut << 0x10);
    *(u32*)&pPoly->u1 = *(u16*)&pPrim->u1 | (g_ModelTexPage << 0x10);
    *(u16*)&pPoly->u2 = *(u16*)&pPrim->u2;
    *(u16*)&pPoly->u3 = *(u16*)&pPrim->u3;
    
    if (flags & MODEL_INIT_LIT) {
        if (flags & MODEL_INIT_STORE_LIGHT_DATA) {
            MathTriangleNormal(
                &g_pCurModelVertices[pVertexIndices[0]], 
                &g_pCurModelVertices[pVertexIndices[1]], 
                &g_pCurModelVertices[pVertexIndices[2]], 
                (SVECTOR*)g_pCurModelLightData
            );
            NormalColor((SVECTOR*)g_pCurModelLightData, (CVECTOR*)&pPoly->r0);
        } else {
            MathTriangleNormal(
                &g_pCurModelVertices[pVertexIndices[0]], 
                &g_pCurModelVertices[pVertexIndices[1]], 
                &g_pCurModelVertices[pVertexIndices[2]], 
                &vecNormal
            );
            NormalColor(&vecNormal, (CVECTOR*)&pPoly->r0);
        }
    } else if (flags & MODEL_INIT_FROM_LIGHT_DATA) {
        NormalColor((SVECTOR*)g_pCurModelLightData, (CVECTOR*)&pPoly->r0);
    }
    
    g_pCurModelLightData += sizeof(SVECTOR);
    pPoly->code = pPrim->code;
    return 1;
}

u_int ModelPacketInitPolyG3(UntexturedPrimitive* pPrim, short* pIndices, u_int flags) {
    POLY_G3* pPoly;

    pPoly = g_pCurModelPacket;
    setlen(pPoly, 6);
    
    if (flags & MODEL_INIT_STORE_LIGHT_DATA) {
        *(u32*)g_pCurModelLightData = *(u32*)pPrim; // TODO: Clean up
        g_pCurModelLightData += sizeof(P_CODE);
    }

    NormalColorCol3(
        &g_pCurModelNormals[pIndices[0]], 
        &g_pCurModelNormals[pIndices[1]],
        &g_pCurModelNormals[pIndices[2]],
        (CVECTOR*)&pPrim->r,
        &pPoly->r0,
        &pPoly->r1,
        &pPoly->r2
    );
    
    pPoly->code = pPrim->code;
    return 1;
}

u_int ModelPacketInitPolyG3_2(UntexturedPrimitive* pPrim, short* pIndices, u_int flags) {
    POLY_G3* pPoly;

    pPoly = g_pCurModelPacket;
    setlen(pPoly, 6);
    
    NormalColorCol3(
        &g_pCurModelNormals[pIndices[0]], 
        &g_pCurModelNormals[pIndices[1]],
        &g_pCurModelNormals[pIndices[2]],
        (CVECTOR*)&pPrim->r,
        &pPoly->r0,
        &pPoly->r1,
        &pPoly->r2
    );
    
    pPoly->code = pPrim->code;
    return 1;
}

u_int ModelPacketInitPolyFT3(TexturedTrianglePrimitive* pPrim, short* pIndices, u_int flags) {
    SVECTOR vecNormal;
    POLY_FT3* pPoly;

    if (ModelPacketSetTextureData(pPrim) == PRIM_HAS_TEX_DATA) {
        return 0;
    }
    pPoly = g_pCurModelPacket;
    setlen(pPoly, 7);
    
    // Set UVs, clut and tpage
    *(u32*)&pPoly->u0 = *(u16*)&pPrim->u0 | (g_ModelClut << 0x10);
    *(u32*)&pPoly->u1 = *(u16*)&pPrim->u1 | (g_ModelTexPage << 0x10);
    *(u16*)&pPoly->u2 = *(u16*)&pPrim->u2;
    
    if (flags & MODEL_INIT_LIT) {
        if (flags & MODEL_INIT_STORE_LIGHT_DATA) {
            MathTriangleNormal(
                &g_pCurModelVertices[pIndices[0]], 
                &g_pCurModelVertices[pIndices[1]], 
                &g_pCurModelVertices[pIndices[2]], 
                (SVECTOR*)g_pCurModelLightData
            );
            NormalColor((SVECTOR*)g_pCurModelLightData, (CVECTOR*)&pPoly->r0);
        } else {
            MathTriangleNormal(
                &g_pCurModelVertices[pIndices[0]], 
                &g_pCurModelVertices[pIndices[1]], 
                &g_pCurModelVertices[pIndices[2]], 
                &vecNormal
            );
            NormalColor(&vecNormal, (CVECTOR*)&pPoly->r0);
        }
    } else if (flags & MODEL_INIT_FROM_LIGHT_DATA) {
        NormalColor((SVECTOR*)g_pCurModelLightData, (CVECTOR*)&pPoly->r0);
    }
    
    g_pCurModelLightData += sizeof(SVECTOR);
    pPoly->code = pPrim->code;
    return 1;
}

u_int ModelPacketInitUnlitPolyFT3(TexturedTrianglePrimitive* pPrim, short* pIndices, u_int flags) {
    POLY_FT3* pPoly;
    
    if (ModelPacketSetTextureData(pPrim) == PRIM_HAS_TEX_DATA) {
        return 0;
    }
    pPoly = (POLY_FT3*)g_pCurModelPacket;
    setlen(pPoly, 7);
    
    // Set UVs, clut and tpage
    *(u32*)&pPoly->u0 = *(u16*)&pPrim->u0 | (g_ModelClut << 0x10);
    *(u32*)&pPoly->u1 = *(u16*)&pPrim->u1 | (g_ModelTexPage << 0x10);
    *(u16*)&pPoly->u2 = *(u16*)&pPrim->u2;

    setcode(pPoly, pPrim->code);
    return 1;
}

u_int ModelPacketInitPolyGT3(TexturedTrianglePrimitive* pPrim, short* pIndices, u_int flags) {
    POLY_GT3* pPoly;
    
    if (ModelPacketSetTextureData(pPrim) == PRIM_HAS_TEX_DATA) {
        return 0;
    }
    
    pPoly = g_pCurModelPacket;
    setlen(pPoly, 9);
    NormalColor3(
        &g_pCurModelNormals[pIndices[0]], 
        &g_pCurModelNormals[pIndices[1]],
        &g_pCurModelNormals[pIndices[2]],
        (CVECTOR*)&pPoly->r0,
        (CVECTOR*)&pPoly->r1,
        (CVECTOR*)&pPoly->r2
    );

    // Set UVs, clut and tpage
    *(u32*)&pPoly->u0 = *(u16*)&pPrim->u0 | (g_ModelClut << 0x10);
    *(u32*)&pPoly->u1 = *(u16*)&pPrim->u1 | (g_ModelTexPage << 0x10);
    *(u16*)&pPoly->u2 = *(u16*)&pPrim->u2;
    
    pPoly->code = pPrim->code;
    return 1;
}

u_int ModelPacketInitEnvMapPolyFT3(TexturedTrianglePrimitive* pPrim, short* pIndices, u_int flags) {
    POLY_FT3* pPoly;

    pPoly = g_pCurModelPacket;
    SetPolyFT3(pPoly);
    SetShadeTex(pPoly, 1);
    pPoly->tpage = (GetTPage(1, 0, 0x280, 0) & 0xFFE0) | g_ModelBaseTexPage;
    pPoly->clut = (GetClut(0, 0x1E0) & 0xF) | g_ModelBaseClut;
    return 1;
}
// -------------------------------------

void MathTriangleNormal(SVECTOR* pVertex1, SVECTOR* pVertex2, SVECTOR* pVertex3, SVECTOR* pNormal) {
    VECTOR edge1;
    VECTOR edge2;
    VECTOR normal;
    int sqrt;
    int largestComponent;

    // Compute vertices from vertex 1 -> vertex 2, and
    // from vertex 1 -> vertex 3
    edge1.vx = pVertex2->vx - pVertex1->vx;
    edge1.vy = pVertex2->vy - pVertex1->vy;
    edge1.vz = pVertex2->vz - pVertex1->vz;
    
    edge2.vx = pVertex3->vx - pVertex1->vx;
    edge2.vy = pVertex3->vy - pVertex1->vy;
    edge2.vz = pVertex3->vz - pVertex1->vz;

    // Taking the cross product of these two vectors gives us a vector
    // perpendicular to the two edges, effectively pointing in the direction of the normal
    OuterProduct0(&edge2, &edge1, &normal);

    // Find the largest component and scale the vector by it
    largestComponent = MathGetLargestVectorComponent(normal.vx, normal.vy, normal.vz);
    if (largestComponent < 0) {
        largestComponent = -largestComponent;
    }
    sqrt = SquareRoot0(largestComponent);
    normal.vx = normal.vx / sqrt;
    normal.vy = normal.vy / sqrt;
    normal.vz = normal.vz / sqrt;
    
    VectorNormalS(&normal, pNormal);
}

// Get largest absolute value
long MathGetLargestVectorComponent(long x, long y, long z) {
    long absX;
    long absY;
    long absZ;
    long result;

    absX = x;
    absY = y;
    absZ = z;
    
    if (x < 0) absX = -x;
    if (y < 0) absY = -y;
    if (z < 0) absZ = -z;
    
    if (absX >= absY && absX >= absZ) {
        return x;
    }
    
    if (absY >= absX && absY >= absZ) {
        return y;
    }

    result = absZ < absX;
    if (result == 0) {
        result = absZ < absY;
        if (result == 0) {
            return z;
        }
    }
    
    return result;
}

void ModelLoadTextureBlock(ModelTextureBlock* pBlock) {
    TIM_IMAGE tim;
    int i;

    i = pBlock->count;
    while (--i != -1) {
        OpenTIM((u_long*)((u8*)pBlock + ((pBlock->offsets[i] >> 2) << 2)));
        ReadTIM(&tim);
        if (tim.caddr != NULL) {
            DrawSync(0);
            LoadImage(tim.crect, tim.caddr);
        }
        DrawSync(0);
        LoadImage(tim.prect, tim.paddr);
    }
}

// Uploads every image of a model's texture list to VRAM. Images of the two
// relocatable kinds are placed according to their mode.
int ModelLoadImageList(u32* pData, s16 mode, s16 x, s16 y, s16 clutMode, s16 clutX, s16 clutY) {
    RECT rect;
    u8* p;
    int count;
    int i;
    u32 tag;

    count = pData[0];
    p = (u8*)pData + (count * 4 + 4);
    for (i = 0; i < count; i++) {
        tag = *(u32*)p;
        p += 4;
        if (tag == MODEL_IMAGE_TAG_PIXELS) {
            switch (mode) {
                case MODEL_IMAGE_REPLACE_ORIGIN:
                    rect.x = x + ((u16*)p)[2];
                    rect.y = y + ((u16*)p)[3];
                    break;
                case MODEL_IMAGE_ADD_TO_ORIGIN:
                    rect.x = x + ((u16*)p)[0] + ((u16*)p)[2];
                    rect.y = y + ((u16*)p)[1] + ((u16*)p)[3];
                    break;
                default:
                    rect.x = ((u16*)p)[0] + ((u16*)p)[2];
                    rect.y = ((u16*)p)[1] + ((u16*)p)[3];
                    break;
            }
            p += 8;
            rect.w = *(u16*)p;
            p += 2;
            rect.h = *(u16*)p;
            p += 2;
            LoadImage(&rect, (u_long*)p);
            p += rect.w * rect.h * 2;
        } else if (tag == MODEL_IMAGE_TAG_CLUT) {
            switch (clutMode) {
                case MODEL_IMAGE_REPLACE_ORIGIN:
                    rect.x = clutX + ((u16*)p)[2];
                    rect.y = clutY + ((u16*)p)[3];
                    break;
                case MODEL_IMAGE_ADD_TO_ORIGIN:
                    rect.x = clutX + ((u16*)p)[0] + ((u16*)p)[2];
                    rect.y = clutY + ((u16*)p)[1] + ((u16*)p)[3];
                    break;
                default:
                    rect.x = ((u16*)p)[0] + ((u16*)p)[2];
                    rect.y = ((u16*)p)[1] + ((u16*)p)[3];
                    break;
            }
            p += 8;
            rect.w = *(u16*)p;
            p += 2;
            rect.h = *(u16*)p;
            p += 2;
            LoadImage(&rect, (u_long*)p);
            p += rect.w * rect.h * 2;
        } else {
            return 1;
        }
    }
    return 0;
}

void* SystemGetHeapStart(void) {
    return &g_HeapStart;
}

void ModelSetScreenSize(u32 width, u32 height) {
    g_ModelClipBottom = (height - 1) << 0x10;
    g_ModelClipRight = width;
}

ASM_SOURCE("src/slus_006.64/system/model", ModelDrawPolysAverageZ);

ASM_SOURCE("src/slus_006.64/system/model", ModelDrawTrianglesFarZ);

ASM_SOURCE("src/slus_006.64/system/model", ModelDrawQuadsFarZ);

ASM_SOURCE("src/slus_006.64/system/model", ModelDrawTrianglesNearZ);

ASM_SOURCE("src/slus_006.64/system/model", ModelDrawQuadsNearZ);

ASM_SOURCE("src/slus_006.64/system/model", ModelDrawLitPolyF3);

ASM_SOURCE("src/slus_006.64/system/model", ModelDrawDepthCuedTrianglesAverageZ);

ASM_SOURCE("src/slus_006.64/system/model", ModelDrawDepthCuedPolyFT3FarZ);

ASM_SOURCE("src/slus_006.64/system/model", ModelDrawLitPolyFT3);

ASM_SOURCE("src/slus_006.64/system/model", ModelDrawLitPolyGT3);

ASM_SOURCE("src/slus_006.64/system/model", ModelDrawLitPolyG3);

ASM_SOURCE("src/slus_006.64/system/model", ModelDrawLitPolyF4);

ASM_SOURCE("src/slus_006.64/system/model", ModelDrawLitPolyFT4);

ASM_SOURCE("src/slus_006.64/system/model", ModelDrawDepthCuedPolyFT4AverageZ);

ASM_SOURCE("src/slus_006.64/system/model", ModelDrawDepthCuedPolyFT4FarZ);

// A value that eases toward target by step per call, clamped so that it never
// overshoots it. It is the state ModelLodWeight keeps after its callback.
s32 ModelStepRampValue(ModelLodWeight* pRamp) {
    if (pRamp->value > pRamp->target) {
        pRamp->value -= pRamp->step;
        if (pRamp->value < pRamp->target) {
            pRamp->value = pRamp->target;
        }
    }
    if (pRamp->value < pRamp->target) {
        pRamp->value += pRamp->step;
        if (pRamp->target < pRamp->value) {
            pRamp->value = pRamp->target;
        }
    }
    return pRamp->value;
}

void ModelCopyIndexedVertices(ModelVertex* pDest, ModelVertex* pSrc, int count, short* pIndices) {
    int i;
    int index;

    for (i = count - 1; i != -1; i--) {
        index = pIndices[i];
        pDest[index].x = pSrc[index].x;
        pDest[index].y = pSrc[index].y;
        pDest[index].z = pSrc[index].z;
    }
}

void ModelApplyVertexDeltas(ModelVertex* pDest, ModelVertexDelta* pDeltas, int count, int scale) {
    ModelVertex* pVertex;

    if (scale == 0) {
        return;
    }
    while (--count != -1) {
        pVertex = (ModelVertex*)((pDeltas->index << 3) + (mem_addr)pDest);
        pVertex->x += (pDeltas->x * scale) >> 12;
        pVertex->y += (pDeltas->y * scale) >> 12;
        pVertex->z += (pDeltas->z * scale) >> 12;
        pDeltas++;
    }
}

void ModelApplyVertexDeltasNormalized(ModelVertex* pDest, ModelVertexDelta* pDeltas, int count, int scale) {
    ModelVertex* pVertex;

    if (scale == 0) {
        return;
    }
    while (--count != -1) {
        pVertex = (ModelVertex*)((pDeltas->index << 3) + (mem_addr)pDest);
        pVertex->x += (pDeltas->x * scale) >> 12;
        pVertex->y += (pDeltas->y * scale) >> 12;
        pVertex->z += (pDeltas->z * scale) >> 12;
        VectorNormalSS((SVECTOR*)pVertex, (SVECTOR*)pVertex);
        pDeltas++;
    }
}

// Takes private copies of a morphing part's vertex arrays and builds the state
// ModelUpdatePartPose animates it with.
ModelPoseState* ModelPartCreatePose(ModelPart* pModelPart, int allocFlags) {
    ModelPoseState* pPose;
    ModelLodWeight* pWeights;
    u32* pLodData;
    int i;

    pLodData = pModelPart->pLodData;
    if (pLodData == NULL) {
        return NULL;
    }

    HeapSetCurrentContentType(HEAP_CONTENT_MIME_WORK);
    pPose = HeapAlloc(*pLodData * sizeof(ModelLodWeight) + sizeof(ModelPoseState), allocFlags);
    pPose->pModelPart = pModelPart;
    pPose->pBaseVertices = (ModelVertex*)pModelPart->pVertices;
    pPose->pBaseNormals = (ModelVertex*)pModelPart->pNormals;
    pWeights = (ModelLodWeight*)(pPose + 1);
    pPose->pLodWeights = pWeights;
    pPose->numLods = *pLodData;

    HeapSetCurrentContentType(HEAP_CONTENT_MIME_VERTEX);
    pModelPart->pVertices = HeapAlloc(pModelPart->vertexCount * sizeof(SVECTOR), allocFlags);
    i = pModelPart->vertexCount;
    while (--i != -1) {
        ((ModelVertex*)pModelPart->pVertices)[i].x = pPose->pBaseVertices[i].x;
        ((ModelVertex*)pModelPart->pVertices)[i].y = pPose->pBaseVertices[i].y;
        ((ModelVertex*)pModelPart->pVertices)[i].z = pPose->pBaseVertices[i].z;
    }

    if (pModelPart->flags & MODEL_FLAG_HAS_NORMAL_DELTAS) {
        HeapSetCurrentContentType(HEAP_CONTENT_MIME_NORMAL);
        pModelPart->pNormals = HeapAlloc(pModelPart->vertexCount * sizeof(SVECTOR), allocFlags);
        i = pModelPart->vertexCount;
        while (--i != -1) {
            ((ModelVertex*)pModelPart->pNormals)[i].x = pPose->pBaseNormals[i].x;
            ((ModelVertex*)pModelPart->pNormals)[i].y = pPose->pBaseNormals[i].y;
            ((ModelVertex*)pModelPart->pNormals)[i].z = pPose->pBaseNormals[i].z;
        }
    }

    for (i = 0; i < pPose->numLods; i++) {
        pWeights->pGetWeight = ModelStepRampValue;
        pWeights->target = 0;
        pWeights->value = 0;
        pWeights->step = 0;
        pWeights++;
    }

    return pPose;
}

void ModelUpdatePartPose(ModelPoseState* pPose) {
    ModelPart* pModelPart;
    ModelLodDeltas* pDeltas;
    ModelLodWeight* pWeight;
    int count;
    int i;
    int scale;

    if (pPose == NULL) {
        return;
    }
    pModelPart = pPose->pModelPart;
    count = pPose->numLods;
    pDeltas = (ModelLodDeltas*)(pModelPart->pLodData + 1);
    pWeight = pPose->pLodWeights;
    ModelCopyIndexedVertices((ModelVertex*)pModelPart->pVertices, pPose->pBaseVertices,
                  pDeltas[count].count, (short*)pDeltas[count].pDeltas);
    for (i = 0; i < count; i++) {
        scale = pWeight->pGetWeight(pWeight);
        ModelApplyVertexDeltas((ModelVertex*)pModelPart->pVertices, pDeltas[i].pDeltas,
                      pDeltas[i].count, scale);
        if (pModelPart->flags & MODEL_FLAG_HAS_NORMAL_DELTAS) {
            ModelApplyVertexDeltasNormalized((ModelVertex*)pModelPart->pNormals, pDeltas[i].pDeltasHigh,
                          pDeltas[i].count, scale);
        }
        pWeight++;
    }
}

void ModelRestorePartVertices(ModelPoseState* pPose) {
    ModelPart* pModelPart;

    if (pPose != NULL) {
        pModelPart = pPose->pModelPart;
        HeapFree(pModelPart->pVertices);
        if (pModelPart->flags & MODEL_FLAG_HAS_NORMAL_DELTAS) {
            HeapFree(pModelPart->pNormals);
        }
        pModelPart->pVertices = pPose->pBaseVertices;
        pModelPart->pNormals = pPose->pBaseNormals;
        HeapFree(pPose);
    }
}

ASM_SOURCE("src/slus_006.64/system/model", ModelDrawEnvMapPolyFT3);

// Patches the shift and offset instructions inside ModelDrawEnvMapPolyFT3.
ASM_SOURCE("src/slus_006.64/system/model", ModelSetEnvMapUvTransform);

void ModelSetDirectionalLight(u16 index, ModelLight* pLight) {
    VECTOR direction;

    direction.vx = -pLight->x;
    direction.vy = -pLight->y;
    direction.vz = -pLight->z;
    VectorNormalS(&direction, (SVECTOR*)g_ModelLightDirections.m[index]);
    g_ModelLightColors.m[0][index] = pLight->r;
    g_ModelLightColors.m[1][index] = pLight->g;
    g_ModelLightColors.m[2][index] = pLight->b;
    gte_SetColorMatrixRows_gpr(&g_ModelLightColors);
}

void ModelSetLightMatrix(MATRIX* pMatrix) {
    MATRIX light;

    gte_SetRotMatrixRows_gpr(&g_ModelLightDirections);
    gte_ldclmv(pMatrix);
    gte_mvmva(1, 0, 3, 3, 0);
    gte_stclmv(&light);
    gte_ldclmv((u8*)pMatrix + 2);
    gte_mvmva(1, 0, 3, 3, 0);
    gte_stclmv((u8*)&light + 2);
    gte_ldclmv((u8*)pMatrix + 4);
    gte_mvmva(1, 0, 3, 3, 0);
    gte_stclmv((u8*)&light + 4);
    gte_SetLightMatrixRows_gpr(&light);
}

void ModelSetBackColor12(u16 r, u16 g, u16 b) {
    gte_SetBackColor(r >> 4, g >> 4, b >> 4);
}

void ModelSetBackColor(int r, int g, int b) {
    gte_SetBackColor(r, g, b);
}

// Transforms, lights and adds to the ordering table a run of flat-shaded quads.
void ModelDrawFlatQuads(ModelQuadIndices* pQuads, int count) {
    s32 gteResult;
    s32 sz0;
    s32 sz1;
    s32 sz2;
    s32 sz3;
    s32 otz;
    POLY_F4* pPoly;

    for (count--; count != -1; count--) {
        pPoly = g_pCurModelPacket;
        gte_ldv3(&g_pCurModelVertices[pQuads->indices01 & 0xFFFF], &g_pCurModelVertices[pQuads->indices01 >> 16],
                 &g_pCurModelVertices[(u16)pQuads->indices23]);
        gte_rtpt();
        gte_stflg(&gteResult);
        if (gteResult >= 0) {
            gte_nclip();
            gte_stopz(&gteResult);
            if (gteResult > 0) {
                gte_stsxy3(&pPoly->x0, &pPoly->x1, &pPoly->x2);
                gte_stsz3(&sz0, &sz1, &sz2);
                gte_ldv0(&g_pCurModelVertices[pQuads->indices23 >> 16]);
                gte_rtps();
                gte_stsxy(&pPoly->x3);
                gte_stsz(&sz3);
                gte_ldsz4(sz0, sz1, sz2, sz3);
                gte_nop();
                gte_nop();
                gte_avsz4_b();
                gte_stotz(&otz);
                gte_ldrgb(g_pCurModelLightData);
                gte_ldv0((u8*)g_pCurModelLightData + 4);
                gte_nop();
                gte_nop();
                gte_nccs_b();
                gte_strgb(&pPoly->r0);
                setPolyF4(pPoly);
                otz >>= g_GfxOTDepthShift;
                addPrim(g_pCurModelOt + otz, pPoly);
                g_ModelEmittedPacketCount++;
            }
        }
        g_pCurModelPacket += sizeof(POLY_F4);
        g_pCurModelLightData += sizeof(P_CODE) + sizeof(SVECTOR);
        pQuads++;
    }
}

// Projects the three loaded vertices and reports whether any of them lands on
// screen with a usable depth.
int ModelIsTriangleOnScreen(void) {
    s32 sz0;
    s32 sz1;
    s32 sz2;
    u32 sxy;

    gte_rtpt();
    gte_stsz3(&sz0, &sz1, &sz2);
    gte_stsxy0(&sxy);
    if ((u16)(sz0 + 1) >= 2 && sxy < g_ModelClipBottom && (sxy & 0xFFFF) < g_ModelClipRight) {
        return 1;
    }
    gte_stsxy1(&sxy);
    if ((u16)(sz1 + 1) >= 2 && sxy < g_ModelClipBottom && (sxy & 0xFFFF) < g_ModelClipRight) {
        return 1;
    }
    gte_stsxy2(&sxy);
    if ((u16)(sz2 + 1) >= 2 && sxy < g_ModelClipBottom && (sxy & 0xFFFF) < g_ModelClipRight) {
        return 1;
    }
    return 0;
}

// Frustum-culls a model part by projecting points of its bounding box: the
// centre and corners (testFlags & 1), then the edge midpoints (testFlags & 2).
// Returns 1 if none of them is visible.
int ModelPartIsCulled(ModelPart* pModelPart, s32 testFlags) {
    SVECTOR point;
    u16 flags = testFlags;

    if (flags & MODEL_CULL_CORNERS) {
        gte_ldv0(&pModelPart->boundsMin);
        gte_ldv1(&pModelPart->boundsMax);
        point.vx = pModelPart->boundsMin.vx + (pModelPart->boundsMax.vx - pModelPart->boundsMin.vx) / 2;
        point.vy = pModelPart->boundsMin.vy + (pModelPart->boundsMax.vy - pModelPart->boundsMin.vy) / 2;
        point.vz = pModelPart->boundsMin.vz + (pModelPart->boundsMax.vz - pModelPart->boundsMin.vz) / 2;
        gte_ldv2(&point);
        if (ModelIsTriangleOnScreen()) {
            return 0;
        }
        point.vx = pModelPart->boundsMax.vx;
        point.vy = pModelPart->boundsMin.vy;
        point.vz = pModelPart->boundsMin.vz;
        gte_ldv0(&point);
        point.vx = pModelPart->boundsMin.vx;
        point.vy = pModelPart->boundsMax.vy;
        point.vz = pModelPart->boundsMin.vz;
        gte_ldv1(&point);
        point.vx = pModelPart->boundsMax.vx;
        point.vy = pModelPart->boundsMax.vy;
        point.vz = pModelPart->boundsMin.vz;
        gte_ldv2(&point);
        if (ModelIsTriangleOnScreen()) {
            return 0;
        }
        point.vx = pModelPart->boundsMin.vx;
        point.vy = pModelPart->boundsMin.vy;
        point.vz = pModelPart->boundsMax.vz;
        gte_ldv0(&point);
        point.vx = pModelPart->boundsMax.vx;
        point.vy = pModelPart->boundsMin.vy;
        point.vz = pModelPart->boundsMax.vz;
        gte_ldv1(&point);
        point.vx = pModelPart->boundsMin.vx;
        point.vy = pModelPart->boundsMax.vy;
        point.vz = pModelPart->boundsMax.vz;
        gte_ldv2(&point);
        if (ModelIsTriangleOnScreen()) {
            return 0;
        }
    }
    if (flags & MODEL_CULL_EDGE_MIDPOINTS) {
        point.vx = pModelPart->boundsMin.vx + (pModelPart->boundsMax.vx - pModelPart->boundsMin.vx) / 2;
        point.vy = pModelPart->boundsMin.vy;
        point.vz = pModelPart->boundsMin.vz;
        gte_ldv0(&point);
        point.vx = pModelPart->boundsMin.vx;
        point.vy = pModelPart->boundsMin.vy;
        point.vz = pModelPart->boundsMin.vz + (pModelPart->boundsMax.vz - pModelPart->boundsMin.vz) / 2;
        gte_ldv1(&point);
        point.vx = pModelPart->boundsMin.vx;
        point.vy = pModelPart->boundsMin.vy + (pModelPart->boundsMax.vy - pModelPart->boundsMin.vy) / 2;
        point.vz = pModelPart->boundsMin.vz;
        gte_ldv2(&point);
        if (ModelIsTriangleOnScreen()) {
            return 0;
        }
        point.vx = pModelPart->boundsMax.vx;
        point.vy = pModelPart->boundsMax.vy + (pModelPart->boundsMin.vy - pModelPart->boundsMax.vy) / 2;
        point.vz = pModelPart->boundsMin.vz;
        gte_ldv0(&point);
        point.vx = pModelPart->boundsMax.vx + (pModelPart->boundsMin.vx - pModelPart->boundsMax.vx) / 2;
        point.vy = pModelPart->boundsMax.vy;
        point.vz = pModelPart->boundsMin.vz;
        gte_ldv1(&point);
        point.vx = pModelPart->boundsMax.vx;
        point.vy = pModelPart->boundsMax.vy;
        point.vz = pModelPart->boundsMin.vz + (pModelPart->boundsMax.vz - pModelPart->boundsMin.vz) / 2;
        gte_ldv2(&point);
        if (ModelIsTriangleOnScreen()) {
            return 0;
        }
        point.vx = pModelPart->boundsMin.vx;
        point.vy = pModelPart->boundsMax.vy;
        point.vz = pModelPart->boundsMax.vz + (pModelPart->boundsMin.vz - pModelPart->boundsMax.vz) / 2;
        gte_ldv0(&point);
        point.vx = pModelPart->boundsMin.vx;
        point.vy = pModelPart->boundsMax.vy + (pModelPart->boundsMin.vy - pModelPart->boundsMax.vy) / 2;
        point.vz = pModelPart->boundsMax.vz;
        gte_ldv1(&point);
        point.vx = pModelPart->boundsMin.vx + (pModelPart->boundsMax.vx - pModelPart->boundsMin.vx) / 2;
        point.vy = pModelPart->boundsMax.vy;
        point.vz = pModelPart->boundsMax.vz;
        gte_ldv2(&point);
        if (ModelIsTriangleOnScreen()) {
            return 0;
        }
        point.vx = pModelPart->boundsMax.vx;
        point.vy = pModelPart->boundsMin.vy;
        point.vz = pModelPart->boundsMax.vz + (pModelPart->boundsMin.vz - pModelPart->boundsMax.vz) / 2;
        gte_ldv0(&point);
        point.vx = pModelPart->boundsMax.vx + (pModelPart->boundsMin.vx - pModelPart->boundsMax.vx) / 2;
        point.vy = pModelPart->boundsMin.vy;
        point.vz = pModelPart->boundsMax.vz;
        gte_ldv1(&point);
        point.vx = pModelPart->boundsMax.vx;
        point.vy = pModelPart->boundsMin.vy + (pModelPart->boundsMax.vy - pModelPart->boundsMin.vy) / 2;
        point.vz = pModelPart->boundsMax.vz;
        gte_ldv2(&point);
        if (ModelIsTriangleOnScreen()) {
            return 0;
        }
    }
    return 1;
}

// addPrim that also writes the packet length: one function per libgpu primitive.
ASM_SOURCE("src/slus_006.64/system/model", AddPrimPolyF3);
ASM_SOURCE("src/slus_006.64/system/model", AddPrimPolyFT3);

ASM_SOURCE("src/slus_006.64/system/model", AddPrimPolyG3);

ASM_SOURCE("src/slus_006.64/system/model", AddPrimPolyGT3);

ASM_SOURCE("src/slus_006.64/system/model", AddPrimPolyF4);

ASM_SOURCE("src/slus_006.64/system/model", AddPrimPolyFT4);

ASM_SOURCE("src/slus_006.64/system/model", AddPrimPolyG4);

ASM_SOURCE("src/slus_006.64/system/model", AddPrimPolyGT4);

ASM_SOURCE("src/slus_006.64/system/model", AddPrimLineF2);

ASM_SOURCE("src/slus_006.64/system/model", AddPrimLineG2);

ASM_SOURCE("src/slus_006.64/system/model", AddPrimLineF3);

ASM_SOURCE("src/slus_006.64/system/model", AddPrimLineG3);

ASM_SOURCE("src/slus_006.64/system/model", AddPrimLineF4);

ASM_SOURCE("src/slus_006.64/system/model", AddPrimLineG4);

ASM_SOURCE("src/slus_006.64/system/model", AddPrimSprt);

ASM_SOURCE("src/slus_006.64/system/model", AddPrimSprt8);

ASM_SOURCE("src/slus_006.64/system/model", AddPrimSprt16);

ASM_SOURCE("src/slus_006.64/system/model", AddPrimTile);

ASM_SOURCE("src/slus_006.64/system/model", AddPrimTile1);

ASM_SOURCE("src/slus_006.64/system/model", AddPrimTile8);

ASM_SOURCE("src/slus_006.64/system/model", AddPrimTile16);
