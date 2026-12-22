#include "common.h"
#include "system/memory.h"
#include "system/model.h"
#include "system/debug.h"
#include "main/main.h"
#include "psyq/inline_c.h"

extern u8 g_NearColor;
extern u8 D_80059599;
extern u8 D_8005959A;
extern u32 D_800500F8;
extern u32 D_800500FC;
extern u8 D_8006FAF0;
extern s32 g_ModelTextureMode;
extern s32 g_ModelClutMode;
extern u16 g_ModelTexPage;
extern u16 g_ModelClut;
extern s32 g_ModelBaseTexPage;
extern s32 g_ModelBaseClut;

extern void* g_pCurModelLightData;
extern void* g_pCurModelPacket;
extern SVECTOR* g_pCurModelNormals;
extern SVECTOR* g_pCurModelVertices;

extern u8* D_80059538;
extern s32 g_ModelRenderTestFlags;
extern s32 g_BattleFramePolyCount;
extern s32 g_BattleEmittedPacketCount;
extern s32 g_GfxOTDepthShift;
extern u32* g_BattleCurOrderingTableCursor;
extern UnknownObject* g_BattlePacketNodeCursor;

typedef int (*ModelPrimInitFn_t)(void* pPrim, short* pIndices, int flags);

extern int func_8003101C(ModelPart* pModelPart, s32 testFlags);

// The vertex indices of one quad, packed two to a word.
typedef struct {
    /* 0x0 */ u32 indices01;
    /* 0x4 */ u32 indices23;
} ModelQuadIndices; // Size: 0x8

extern MATRIX D_80059F64;
extern MATRIX D_80059F84;

// A directional light: the vector it travels along and its colour.
typedef struct {
    /* 0x0  */ s32 x;
    /* 0x4  */ s32 y;
    /* 0x8  */ s32 z;
    /* 0xC  */ s16 r;
    /* 0xE  */ s16 g;
    /* 0x10 */ s16 b;
} ModelLight; // Size: 0x14

// When a model file has been loaded somewhere in memory, the relative pointers
// in the file needs to be resolved to their concrete address.
int ModelResolvePointers(ModelFileHeader* pModelFile) {
    int numParts;
    int i;
    int j;
    ModelPart* pCurPart;
    ModelPacketInfo* pPacketInfo;

    i = pModelFile->flags;
    numParts = pModelFile->numModelParts;
    if ((i & 1) == 0) {
        pModelFile->flags = i | 1;
    
        pCurPart = pModelFile->modelParts;
        for (i = 0; i < numParts; i++) {
            pCurPart->pVertices = (mem_addr)pCurPart->pVertices + (mem_addr)pModelFile;
            pCurPart->pNormals = (mem_addr)pCurPart->pNormals + (mem_addr)pModelFile;
            pCurPart->pNodes = (mem_addr)pCurPart->pNodes + (mem_addr)pModelFile;
            pCurPart->pColors = (mem_addr)pCurPart->pColors + (mem_addr)pModelFile;
            
            if (pCurPart->pLodData != NULL) {
                pCurPart->pLodData = (mem_addr)pCurPart->pLodData + (mem_addr)pModelFile;
                pPacketInfo = pCurPart->pLodData + 1;
                for (j = *pCurPart->pLodData; j != -1; j--) {
                    pPacketInfo[j].lightDataSize += (mem_addr)pModelFile;
                    pPacketInfo[j].modelPacketSize += (mem_addr)pModelFile;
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
    ModelPacketInfo* pPacketInfo;

    i = pModelFile->flags;
    numParts = pModelFile->numModelParts;
    if ((i & 1) == 0) {
        return numParts;
    }

    pModelFile->flags = i & ~1;
    pCurPart = pModelFile->modelParts;
    for (i = 0; i < numParts; i++) {
        pCurPart->pVertices = (mem_addr)pCurPart->pVertices - (mem_addr)pModelFile;
        pCurPart->pNormals = (mem_addr)pCurPart->pNormals - (mem_addr)pModelFile;
        pCurPart->pNodes = (mem_addr)pCurPart->pNodes - (mem_addr)pModelFile;
        pCurPart->pColors = (mem_addr)pCurPart->pColors - (mem_addr)pModelFile;

        if (pCurPart->pLodData != NULL) {
            pPacketInfo = pCurPart->pLodData + 1;
            for (j = *pCurPart->pLodData; j != -1; j--) {
                pPacketInfo[j].lightDataSize -= (mem_addr)pModelFile;
                pPacketInfo[j].modelPacketSize -= (mem_addr)pModelFile;
            }
            pCurPart->pLodData = (mem_addr)pCurPart->pLodData - (mem_addr)pModelFile;
        }

        pCurPart++;
    }

    return numParts;
}

void ModelPartResolvePointers(ModelPart* pModelPart) {
    u_short flags;
    ModelPacketInfo* pPacketInfo;
    int j;

    flags = pModelPart->flags;
    if (flags & 0x20) {
        return;
    }
    pModelPart->flags = flags | 0x20;
    pModelPart->pVertices = (mem_addr)pModelPart->pVertices + (mem_addr)pModelPart;
    pModelPart->pNormals = (mem_addr)pModelPart->pNormals + (mem_addr)pModelPart;
    pModelPart->pNodes = (mem_addr)pModelPart->pNodes + (mem_addr)pModelPart;
    pModelPart->pColors = (mem_addr)pModelPart->pColors + (mem_addr)pModelPart;
    if (pModelPart->pLodData != NULL) {
        pModelPart->pLodData = (mem_addr)pModelPart->pLodData + (mem_addr)pModelPart;
        pPacketInfo = pModelPart->pLodData + 1;
        for (j = *pModelPart->pLodData; j != -1; j--) {
            pPacketInfo[j].lightDataSize += (mem_addr)pModelPart;
            pPacketInfo[j].modelPacketSize += (mem_addr)pModelPart;
        }
    }
}

int ModelFileTrimHeapBlock(ModelFileHeader* pModelFile) {
    u_int flags;

    flags = pModelFile->flags;
    if (flags & 0x2) {
        return 1;
    }
    pModelFile->flags = flags | 0x2;
    HeapInsertAlloc((HeapBlock*)pModelFile, (mem_addr)pModelFile->modelParts[0].pColors - (mem_addr)pModelFile);
    return 0;
}

int ModelPartTrimHeapBlock(ModelPart* pModelPart) {
    u_short flags;

    flags = pModelPart->flags;
    if (flags & 0x40) {
        return 1;
    }
    pModelPart->flags = flags | 0x40;
    HeapInsertAlloc((HeapBlock*)pModelPart, (mem_addr)pModelPart->pColors - (mem_addr)pModelPart);
    pModelPart->pColors = NULL;
    return 0;
}

void SetNearColor(u_char r, u_char g, u_char b) {
    g_NearColor = r;
    D_80059599 = g;
    D_8005959A = b;
}

// Render a model part's packet.
// This usually calls into a handler for the chosen render path, where
// vertices are converted from local to screen space, clipping is performed,
// and the primitives in the packet is added to the OT provided.
int ModelRenderPacket(ModelPart* pModelPart, void* pPacket, u32* pOt, u32 renderMode) {
    UnknownObject* pNode;
    UnknownHandlerBlock* pBlock;
    UnknownHandler_t pFnRender;
    int i;

    if (g_ModelRenderTestFlags != 0 && func_8003101C(pModelPart, g_ModelRenderTestFlags) != 0) {
        return 0;
    }

    i = pModelPart->nodeCount;
    g_pCurModelPacket = pPacket;
    g_BattleCurOrderingTableCursor = pOt;
    g_BattlePacketNodeCursor = (UnknownObject*)pModelPart->pNodes;
    g_pCurModelLightData = pModelPart->pLightData;
    g_pCurModelNormals = (SVECTOR*)pModelPart->pNormals;
    g_pCurModelVertices = pModelPart->pVertices;
    g_BattleFramePolyCount += pModelPart->polyCount;

    while (--i != -1) {
        pNode = g_BattlePacketNodeCursor;
        pBlock = &g_UnknownHandlerBlocks[pNode->flags];
        switch (renderMode) {
            case 0:
                pFnRender = pBlock->handlers[0];
                break;
            case 1:
                pFnRender = pBlock->handlers[1];
                break;
            case 2:
                pFnRender = pBlock->handlers[2];
                break;
            case 3:
                pFnRender = pBlock->handlers[3];
                break;
            case 4:
                pFnRender = pBlock->handlers[4];
                break;
            case 5:
                pFnRender = pBlock->handlers[5];
                break;
        }
        g_BattlePacketNodeCursor++;
        pFnRender(g_BattlePacketNodeCursor, pNode->count);
        g_BattlePacketNodeCursor = (UnknownObject*)((u8*)g_BattlePacketNodeCursor + pNode->count * pBlock->nodeStride);
    }

    return 1;
}

// Initialize a model part's packet.
// This involves setting primitive code and len, color (which can include light computation),
// and UVs, texture page and clut for textured primitives.
void ModelInitializePacket(ModelPart* pModelPart, void* pPacket, int mode) {
    UnknownObject* pNode;
    UnknownHandlerBlock* pBlock;
    ModelPrimInitFn_t pFnInit;
    int numNodes;
    int count;
    int initFlags;
    u_short partFlags;

    g_pCurModelPacket = pPacket;
    if (!(pModelPart->flags & MODEL_FLAG_HAS_LIGHT_DATA) && pModelPart->unk20[1].lightDataSize != 0 && mode != 0) {
        HeapSetCurrentContentType(HEAP_CONTENT_MODEL_LIGHT);
        pModelPart->pLightData = HeapAlloc(pModelPart->unk20[1].lightDataSize, 0);
        pModelPart->flags |= MODEL_FLAG_HAS_LIGHT_DATA;
    }

    g_BattlePacketNodeCursor = (UnknownObject*)pModelPart->pNodes;
    D_80059538 = (u8*)pModelPart->pColors;
    g_pCurModelNormals = (SVECTOR*)pModelPart->pNormals;
    g_pCurModelVertices = pModelPart->pVertices;
    g_pCurModelLightData = pModelPart->pLightData;
    partFlags = pModelPart->flags;

    switch (mode) {
        case 0:
            initFlags = 0;
            break;
        case 2:
            if (partFlags & 0x2) {
                if (partFlags & MODEL_FLAG_HAS_LIGHT_DATA) {
                    initFlags = 4;
                } else {
                    initFlags = 1;
                }
            } else {
                if (partFlags & MODEL_FLAG_HAS_LIGHT_DATA) {
                    initFlags = 3;
                    pModelPart->flags = partFlags | 0x2;
                } else {
                    initFlags = 1;
                }
            }
            break;
        case 1:
            initFlags = 1;
            break;
        case 3:
            if (partFlags & MODEL_FLAG_HAS_LIGHT_DATA) {
                initFlags = 3;
                pModelPart->flags = partFlags | 0x2;
            }
            break;
    }

    numNodes = pModelPart->nodeCount;
    g_BattleFramePolyCount += pModelPart->polyCount;

    while (--numNodes != -1) {
        pNode = g_BattlePacketNodeCursor;
        count = pNode->count;
        g_BattlePacketNodeCursor++;
        pBlock = &g_UnknownHandlerBlocks[pNode->flags];
        pFnInit = (ModelPrimInitFn_t)pBlock->pFnInitPrims;
        while (--count != -1) {
            if (pFnInit(D_80059538, (short*)g_BattlePacketNodeCursor, (s16)initFlags)) {
                g_BattlePacketNodeCursor = (UnknownObject*)((u8*)g_BattlePacketNodeCursor + pBlock->nodeStride);
                g_pCurModelPacket += pBlock->packetStride;
                D_80059538 += pBlock->primStride;
            } else {
                D_80059538 += 4;
                count++;
            }
        }
    }

    ModelPacketClearTextureOverrides();
}

void ModelAllocatePackets(ModelPart* pModelPart, void** pPacket1, void** pPacket2) {
    void* pPacketBuffer;

    HeapSetCurrentContentType(HEAP_CONTENT_MODEL_PACKET);
    pPacketBuffer = HeapAlloc(pModelPart->unk20[1].modelPacketSize * 2, 0x0);
    *pPacket1 = pPacketBuffer;
    *pPacket2 = pPacketBuffer + pModelPart->unk20[1].modelPacketSize;
}

void ModelPartFreeLightData(ModelPart* pModelPart) {
    if (pModelPart->flags & MODEL_FLAG_HAS_LIGHT_DATA) {
        HeapFree(pModelPart->pLightData);
        pModelPart->flags &= ~MODEL_FLAG_HAS_LIGHT_DATA;
    }
}

void ModelPacketSetBaseTexPage(u_short x, u_short y) {
    g_ModelBaseTexPage = GetTPage(0, 0, x, y) & 0x1F;
    g_ModelTextureMode = 1;
}

void ModelPacketSetTexPageOverride(u_short arg0) {
    g_ModelBaseTexPage = arg0;
    g_ModelTextureMode = 2;
}

void ModelPacketSetBaseClut(u_short x, u_short y) {
    g_ModelBaseClut = GetClut(x, y) & 0xFFF0;
    g_ModelClutMode = 0;
}

void ModelPacketClearTextureOverrides(void) {
    g_ModelTextureMode = 0;
    g_ModelClutMode = 1;
}

void ModelPacketSetTexPage(PrimitiveHeader* pPrim) {
    g_ModelTexPage = pPrim->texpageAndClut;
    if (g_ModelTextureMode == 1) {
        g_ModelTexPage = g_ModelTexPage & 0xFFE0;
        g_ModelTexPage = g_ModelTexPage | g_ModelBaseTexPage;
    } else if (g_ModelTextureMode == 2) {
        g_ModelTexPage = g_ModelBaseTexPage;
    }
}

void ModelPacketSetClut(PrimitiveHeader* pPrim) {
    g_ModelClut = pPrim->texpageAndClut;
    if (g_ModelClutMode == 0) {
        g_ModelClut = g_ModelClut & 0xF;
        g_ModelClut = g_ModelClut | g_ModelBaseClut;
    }
}

u_int ModelPacketSetTextureData(PrimitiveHeader* pPrim) {
    if ((pPrim->code & 0xF0) == 0xC0) {
        switch (pPrim->code) {
            case 0xC4: // Tex page
                ModelPacketSetTexPage(pPrim);
                return PRIM_HAS_TEX_DATA;
            case 0xC8: // CLUT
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
    if (flags & 1) {
        // Store prim code and normal in light data
        if (flags & 2) {
            *(u32*)g_pCurModelLightData = *(u32*)pPrim;

            MathTriangleNormal(
                &g_pCurModelVertices[pIndices[0]], 
                &g_pCurModelVertices[pIndices[1]], 
                &g_pCurModelVertices[pIndices[2]], 
                (SVECTOR*)(g_pCurModelLightData += sizeof(P_CODE))
            );
            NormalLightCol((SVECTOR*)g_pCurModelLightData, 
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
            NormalLightCol(&vecNormal, (CVECTOR*)pPrim, (CVECTOR*)&pPoly->r0);
            pPoly->code = pPrim->code;
        }
    } else if ((flags & 4)) {
        // Here, the P_CODE is expected to be set beforehand?
        g_pCurModelLightData += sizeof(P_CODE);
        NormalLightCol((SVECTOR*)g_pCurModelLightData, (CVECTOR*)pPrim, (CVECTOR*)&pPoly->r0);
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
    
    if (flags & 1) {
        if (flags & 2) {
            *(u32*)g_pCurModelLightData = *(u32*)pPrim;
            MathTriangleNormal(
                &g_pCurModelVertices[pIndices[0]], 
                &g_pCurModelVertices[pIndices[1]], 
                &g_pCurModelVertices[pIndices[2]], 
                (SVECTOR*)(g_pCurModelLightData += 4)
            );
            NormalLightCol(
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
            NormalLightCol(&vecNormal, (CVECTOR*)pPrim, (CVECTOR*)&pPoly->r0);
            pPoly->code = pPrim->code;
        }
    } else if (flags & 4) {
        g_pCurModelLightData += sizeof(P_CODE);
        NormalLightCol(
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
    NormalLightCol(
        &g_pCurModelNormals[pIndices[3]], 
        (CVECTOR*)&pPrim->r,
        &pPoly->r3
    );

    setcode(pPoly, pPrim->code);
    
    POSSIBLE_DEBUG_CODE;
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
    NormalLightCol(
        &g_pCurModelNormals[pIndices[3]], 
        (CVECTOR*)&pPrim->r,
        &pPoly->r3
    );

    setcode(pPoly, pPrim->code);
    
    POSSIBLE_DEBUG_CODE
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
    
    if (flags & 1) {
        if (flags & 2) {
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
    } else if (flags & 4) {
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
    
    if (flags & 2) {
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
    
    if (flags & 1) {
        if (flags & 2) {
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
    } else if (flags & 4) {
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

u_int ModelPacketInitPolyFT3_2(TexturedTrianglePrimitive* pPrim, short* pIndices, u_int flags) {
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

// A block of TIM images: the image count followed by the byte offset of each
// image from the start of the block. The low two bits of an offset are reserved.
typedef struct {
    /* 0x0 */ s32 count;
    /* 0x4 */ u32 offsets[1]; // count entries
} ModelTextureBlock;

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
// Retail's size. Only residual: our scheduler moves the loop's `i++` into the multiply latency
// (between `mult` and `mflo`); retail leaves it after. Probe that matches:
// `do { p += rect.w * rect.h * 2; } while (0);`. Lead: the advance ends a block of its own, e.g. a
// macro or inline "skip the image". Ruled out: static inline helper, size local, u16 pointer
// arithmetic, while loop, i++ moved in the body.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/model", func_8002DDE4);
#else
int func_8002DDE4(u32* pData, s16 mode, s16 x, s16 y, s16 clutMode, s16 clutX, s16 clutY) {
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
        if (tag == 0x1100) {
            switch (mode) {
                case 1:
                    rect.x = x + ((u16*)p)[2];
                    rect.y = y + ((u16*)p)[3];
                    break;
                case 2:
                    rect.x = x + ((u16*)p)[0] + ((u16*)p)[2];
                    rect.y = y + ((u16*)p)[1] + ((u16*)p)[3];
                    break;
                default:
                    rect.x = ((u16*)p)[0] + ((u16*)p)[2];
                    rect.y = ((u16*)p)[1] + ((u16*)p)[3];
                    break;
            }
        } else {
            if (tag != 0x1101) {
                return 1;
            }
            switch (clutMode) {
                case 1:
                    rect.x = clutX + ((u16*)p)[2];
                    rect.y = clutY + ((u16*)p)[3];
                    break;
                case 2:
                    rect.x = clutX + ((u16*)p)[0] + ((u16*)p)[2];
                    rect.y = clutY + ((u16*)p)[1] + ((u16*)p)[3];
                    break;
                default:
                    rect.x = ((u16*)p)[0] + ((u16*)p)[2];
                    rect.y = ((u16*)p)[1] + ((u16*)p)[3];
                    break;
            }
        }
        p += 8;
        rect.w = *(u16*)p;
        p += 2;
        rect.h = *(u16*)p;
        p += 2;
        LoadImage(&rect, (u_long*)p);
        p += rect.w * rect.h * 2;
    }
    return 0;
}
#endif

void* ModelGetHeapStart(void) {
    return &D_8006FAF0;
}

void ModelSetScreenSize(u32 arg0, u32 arg1) {
    D_800500FC = (arg1 - 1) << 0x10;
    D_800500F8 = arg0;
}

INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/model", func_8002E010);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/model", func_8002E448);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/model", func_8002E64C);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/model", func_8002E8B4);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/model", func_8002EAB8);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/model", func_8002ED20);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/model", func_8002EEF8);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/model", func_8002F0E4);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/model", func_8002F2E0);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/model", func_8002F4B4);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/model", func_8002F6B4);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/model", func_8002F8D0);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/model", func_8002FAE8);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/model", func_8002FCFC);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/model", func_8002FF0C);

// A value that eases toward unk4 by unkC per call, clamped so that it never
// overshoots it.
typedef struct {
    /* 0x0 */ u32 unk0;
    /* 0x4 */ s32 unk4;
    /* 0x8 */ s32 unk8;
    /* 0xC */ s32 unkC;
} ModelRampValue; // Size: 0x10

s32 ModelStepRampValue(ModelRampValue* pRamp) {
    if (pRamp->unk8 > pRamp->unk4) {
        pRamp->unk8 -= pRamp->unkC;
        if (pRamp->unk8 < pRamp->unk4) {
            pRamp->unk8 = pRamp->unk4;
        }
    }
    if (pRamp->unk8 < pRamp->unk4) {
        pRamp->unk8 += pRamp->unkC;
        if (pRamp->unk4 < pRamp->unk8) {
            pRamp->unk8 = pRamp->unk4;
        }
    }
    return pRamp->unk8;
}

// Vertex data as the packet renderer touches it: three unsigned 16-bit
// components followed by padding.
typedef struct {
    /* 0x0 */ u16 x;
    /* 0x2 */ u16 y;
    /* 0x4 */ u16 z;
    /* 0x6 */ u16 pad6;
} ModelVertex; // Size: 0x8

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

// A per-vertex offset: the fourth component names the destination vertex the
// first three are added to.
typedef struct {
    /* 0x0 */ s16 x;
    /* 0x2 */ s16 y;
    /* 0x4 */ s16 z;
    /* 0x6 */ s16 index;
} ModelVertexDelta; // Size: 0x8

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

// Per-LOD vertex sources for a model part: the vertex count, then the delta
// arrays applied to the part's vertices at each level of detail.
typedef struct {
    /* 0x0 */ s32 count;
    /* 0x4 */ ModelVertexDelta* pDeltas;
    /* 0x8 */ ModelVertexDelta* pDeltasHigh;
} ModelLodDeltas; // Size: 0xC

// One level of detail: a callback yielding this frame's blend weight, followed
// by whatever state that callback keeps.
typedef struct ModelLodWeight {
    /* 0x0  */ s32 (*pGetWeight)(struct ModelLodWeight* pWeight);
    /* 0x4  */ u32 unk4[7];
} ModelLodWeight; // Size: 0x20

// A model part to re-pose this frame, its base vertex source, and the weights
// blending the per-LOD deltas into it.
typedef struct {
    /* 0x0  */ ModelPart* pModelPart;
    /* 0x4  */ ModelVertex* pBaseVertices;
    /* 0x8  */ ModelVertex* pBaseNormals;
    /* 0xC  */ s32 numLods;
    /* 0x10 */ ModelLodWeight* pLodWeights;
} ModelPoseState; // Size: 0x14

// Takes private copies of a morphing part's vertex arrays and builds the state
// ModelUpdatePartPose animates it with.
ModelPoseState* func_800303C8(ModelPart* pModelPart, int allocFlags) {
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

    if (pModelPart->flags & 0x10) {
        HeapSetCurrentContentType(HEAP_CONTENT_MIME_NORMAL);
        pModelPart->pNormals = (u32)HeapAlloc(pModelPart->vertexCount * sizeof(SVECTOR), allocFlags);
        i = pModelPart->vertexCount;
        while (--i != -1) {
            ((ModelVertex*)pModelPart->pNormals)[i].x = pPose->pBaseNormals[i].x;
            ((ModelVertex*)pModelPart->pNormals)[i].y = pPose->pBaseNormals[i].y;
            ((ModelVertex*)pModelPart->pNormals)[i].z = pPose->pBaseNormals[i].z;
        }
    }

    for (i = 0; i < pPose->numLods; i++) {
        pWeights->pGetWeight = (s32 (*)(ModelLodWeight*))ModelStepRampValue;
        pWeights->unk4[0] = 0;
        pWeights->unk4[1] = 0;
        pWeights->unk4[2] = 0;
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
        if (pModelPart->flags & 0x10) {
            ModelApplyVertexDeltasNormalized((ModelVertex*)pModelPart->pNormals, pDeltas[i].pDeltasHigh,
                          pDeltas[i].count, scale);
        }
        pWeight++;
    }
}

// Saved state of a model part's vertex data, so that a part can have its
// vertices replaced and later restored.
typedef struct {
    /* 0x0 */ ModelPart* pModelPart;
    /* 0x4 */ SVECTOR* pVertices;
    /* 0x8 */ u32 unkC;
} ModelPartVertexBackup;

void ModelRestorePartVertices(ModelPartVertexBackup* pBackup) {
    ModelPart* pModelPart;

    if (pBackup != NULL) {
        pModelPart = pBackup->pModelPart;
        HeapFree(pModelPart->pVertices);
        if (pModelPart->flags & 0x10) {
            HeapFree(pModelPart->pNormals);
        }
        pModelPart->pVertices = pBackup->pVertices;
        pModelPart->pNormals = pBackup->unkC;
        HeapFree(pBackup);
    }
}

INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/model", func_80030750);

// Handwritten assembly like the rest of 0x80030988..0x80030C98. The original
// masks a 16-bit field at D_800308D0 + {0x30,0x5C,0x7C} (a0) and + {0x3C,0x68,0x88}
// (a1) with `lh` + `andi 0xF83F` and writes a2/a3 to +{0x34,0x60,0x80}/+{0x40,0x6C,0x8C}.
// Best C match, 0.00%: every such expression compiles to `lhu` + `and` with the
// mask in a register, and gcc never keeps the block address in one base register
// the way the original does with $t0, so the instruction sequence cannot be produced.
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/model", func_80030988);

void func_80030A30(u16 index, ModelLight* pLight) {
    VECTOR direction;

    direction.vx = -pLight->x;
    direction.vy = -pLight->y;
    direction.vz = -pLight->z;
    VectorNormalS(&direction, (SVECTOR*)D_80059F64.m[index]);
    D_80059F84.m[0][index] = pLight->r;
    D_80059F84.m[1][index] = pLight->g;
    D_80059F84.m[2][index] = pLight->b;
    gte_SetColorMatrixRows_gpr(&D_80059F84);
}

void func_80030B14(MATRIX* pMatrix) {
    MATRIX light;

    gte_SetRotMatrixRows_gpr(&D_80059F64);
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

void func_80030C40(u16 r, u16 g, u16 b) {
    gte_SetBackColor(r >> 4, g >> 4, b >> 4);
}

void func_80030C78(int r, int g, int b) {
    gte_SetBackColor(r, g, b);
}

// Transforms, lights and adds to the ordering table a run of flat-shaded quads.
void func_80030C98(ModelQuadIndices* pQuads, int count) {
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
                addPrim(g_BattleCurOrderingTableCursor + otz, pPoly);
                g_BattleEmittedPacketCount++;
            }
        }
        g_pCurModelPacket += sizeof(POLY_F4);
        g_pCurModelLightData += sizeof(P_CODE) + sizeof(SVECTOR);
        pQuads++;
    }
}

// Projects the three loaded vertices and reports whether any of them lands on
// screen with a usable depth.
int func_80030EE8(void) {
    s32 sz0;
    s32 sz1;
    s32 sz2;
    u32 sxy;

    gte_rtpt();
    gte_stsz3(&sz0, &sz1, &sz2);
    gte_stsxy0(&sxy);
    if ((u16)(sz0 + 1) >= 2 && sxy < D_800500FC && (sxy & 0xFFFF) < D_800500F8) {
        return 1;
    }
    gte_stsxy1(&sxy);
    if ((u16)(sz1 + 1) >= 2 && sxy < D_800500FC && (sxy & 0xFFFF) < D_800500F8) {
        return 1;
    }
    gte_stsxy2(&sxy);
    if ((u16)(sz2 + 1) >= 2 && sxy < D_800500FC && (sxy & 0xFFFF) < D_800500F8) {
        return 1;
    }
    return 0;
}

// A part's bounding box, minimum then maximum corner, occupies the words
// ModelPart calls unk20.
#define MODEL_PART_BOUNDS(pPart) ((SVECTOR*)(pPart)->unk20)

// Frustum-culls a model part by projecting points of its bounding box: the
// centre and corners (testFlags & 1), then the edge midpoints (testFlags & 2).
// Returns 1 if none of them is visible.
int func_8003101C(ModelPart* pModelPart, s32 testFlags) {
    SVECTOR point;
    u16 flags = testFlags;

    if (flags & 1) {
        gte_ldv0(&MODEL_PART_BOUNDS(pModelPart)[0]);
        gte_ldv1(&MODEL_PART_BOUNDS(pModelPart)[1]);
        point.vx = MODEL_PART_BOUNDS(pModelPart)[0].vx + (MODEL_PART_BOUNDS(pModelPart)[1].vx - MODEL_PART_BOUNDS(pModelPart)[0].vx) / 2;
        point.vy = MODEL_PART_BOUNDS(pModelPart)[0].vy + (MODEL_PART_BOUNDS(pModelPart)[1].vy - MODEL_PART_BOUNDS(pModelPart)[0].vy) / 2;
        point.vz = MODEL_PART_BOUNDS(pModelPart)[0].vz + (MODEL_PART_BOUNDS(pModelPart)[1].vz - MODEL_PART_BOUNDS(pModelPart)[0].vz) / 2;
        gte_ldv2(&point);
        if (func_80030EE8()) {
            return 0;
        }
        point.vx = MODEL_PART_BOUNDS(pModelPart)[1].vx;
        point.vy = MODEL_PART_BOUNDS(pModelPart)[0].vy;
        point.vz = MODEL_PART_BOUNDS(pModelPart)[0].vz;
        gte_ldv0(&point);
        point.vx = MODEL_PART_BOUNDS(pModelPart)[0].vx;
        point.vy = MODEL_PART_BOUNDS(pModelPart)[1].vy;
        point.vz = MODEL_PART_BOUNDS(pModelPart)[0].vz;
        gte_ldv1(&point);
        point.vx = MODEL_PART_BOUNDS(pModelPart)[1].vx;
        point.vy = MODEL_PART_BOUNDS(pModelPart)[1].vy;
        point.vz = MODEL_PART_BOUNDS(pModelPart)[0].vz;
        gte_ldv2(&point);
        if (func_80030EE8()) {
            return 0;
        }
        point.vx = MODEL_PART_BOUNDS(pModelPart)[0].vx;
        point.vy = MODEL_PART_BOUNDS(pModelPart)[0].vy;
        point.vz = MODEL_PART_BOUNDS(pModelPart)[1].vz;
        gte_ldv0(&point);
        point.vx = MODEL_PART_BOUNDS(pModelPart)[1].vx;
        point.vy = MODEL_PART_BOUNDS(pModelPart)[0].vy;
        point.vz = MODEL_PART_BOUNDS(pModelPart)[1].vz;
        gte_ldv1(&point);
        point.vx = MODEL_PART_BOUNDS(pModelPart)[0].vx;
        point.vy = MODEL_PART_BOUNDS(pModelPart)[1].vy;
        point.vz = MODEL_PART_BOUNDS(pModelPart)[1].vz;
        gte_ldv2(&point);
        if (func_80030EE8()) {
            return 0;
        }
    }
    if (flags & 2) {
        point.vx = MODEL_PART_BOUNDS(pModelPart)[0].vx + (MODEL_PART_BOUNDS(pModelPart)[1].vx - MODEL_PART_BOUNDS(pModelPart)[0].vx) / 2;
        point.vy = MODEL_PART_BOUNDS(pModelPart)[0].vy;
        point.vz = MODEL_PART_BOUNDS(pModelPart)[0].vz;
        gte_ldv0(&point);
        point.vx = MODEL_PART_BOUNDS(pModelPart)[0].vx;
        point.vy = MODEL_PART_BOUNDS(pModelPart)[0].vy;
        point.vz = MODEL_PART_BOUNDS(pModelPart)[0].vz + (MODEL_PART_BOUNDS(pModelPart)[1].vz - MODEL_PART_BOUNDS(pModelPart)[0].vz) / 2;
        gte_ldv1(&point);
        point.vx = MODEL_PART_BOUNDS(pModelPart)[0].vx;
        point.vy = MODEL_PART_BOUNDS(pModelPart)[0].vy + (MODEL_PART_BOUNDS(pModelPart)[1].vy - MODEL_PART_BOUNDS(pModelPart)[0].vy) / 2;
        point.vz = MODEL_PART_BOUNDS(pModelPart)[0].vz;
        gte_ldv2(&point);
        if (func_80030EE8()) {
            return 0;
        }
        point.vx = MODEL_PART_BOUNDS(pModelPart)[1].vx;
        point.vy = MODEL_PART_BOUNDS(pModelPart)[1].vy + (MODEL_PART_BOUNDS(pModelPart)[0].vy - MODEL_PART_BOUNDS(pModelPart)[1].vy) / 2;
        point.vz = MODEL_PART_BOUNDS(pModelPart)[0].vz;
        gte_ldv0(&point);
        point.vx = MODEL_PART_BOUNDS(pModelPart)[1].vx + (MODEL_PART_BOUNDS(pModelPart)[0].vx - MODEL_PART_BOUNDS(pModelPart)[1].vx) / 2;
        point.vy = MODEL_PART_BOUNDS(pModelPart)[1].vy;
        point.vz = MODEL_PART_BOUNDS(pModelPart)[0].vz;
        gte_ldv1(&point);
        point.vx = MODEL_PART_BOUNDS(pModelPart)[1].vx;
        point.vy = MODEL_PART_BOUNDS(pModelPart)[1].vy;
        point.vz = MODEL_PART_BOUNDS(pModelPart)[0].vz + (MODEL_PART_BOUNDS(pModelPart)[1].vz - MODEL_PART_BOUNDS(pModelPart)[0].vz) / 2;
        gte_ldv2(&point);
        if (func_80030EE8()) {
            return 0;
        }
        point.vx = MODEL_PART_BOUNDS(pModelPart)[0].vx;
        point.vy = MODEL_PART_BOUNDS(pModelPart)[1].vy;
        point.vz = MODEL_PART_BOUNDS(pModelPart)[1].vz + (MODEL_PART_BOUNDS(pModelPart)[0].vz - MODEL_PART_BOUNDS(pModelPart)[1].vz) / 2;
        gte_ldv0(&point);
        point.vx = MODEL_PART_BOUNDS(pModelPart)[0].vx;
        point.vy = MODEL_PART_BOUNDS(pModelPart)[1].vy + (MODEL_PART_BOUNDS(pModelPart)[0].vy - MODEL_PART_BOUNDS(pModelPart)[1].vy) / 2;
        point.vz = MODEL_PART_BOUNDS(pModelPart)[1].vz;
        gte_ldv1(&point);
        point.vx = MODEL_PART_BOUNDS(pModelPart)[0].vx + (MODEL_PART_BOUNDS(pModelPart)[1].vx - MODEL_PART_BOUNDS(pModelPart)[0].vx) / 2;
        point.vy = MODEL_PART_BOUNDS(pModelPart)[1].vy;
        point.vz = MODEL_PART_BOUNDS(pModelPart)[1].vz;
        gte_ldv2(&point);
        if (func_80030EE8()) {
            return 0;
        }
        point.vx = MODEL_PART_BOUNDS(pModelPart)[1].vx;
        point.vy = MODEL_PART_BOUNDS(pModelPart)[0].vy;
        point.vz = MODEL_PART_BOUNDS(pModelPart)[1].vz + (MODEL_PART_BOUNDS(pModelPart)[0].vz - MODEL_PART_BOUNDS(pModelPart)[1].vz) / 2;
        gte_ldv0(&point);
        point.vx = MODEL_PART_BOUNDS(pModelPart)[1].vx + (MODEL_PART_BOUNDS(pModelPart)[0].vx - MODEL_PART_BOUNDS(pModelPart)[1].vx) / 2;
        point.vy = MODEL_PART_BOUNDS(pModelPart)[0].vy;
        point.vz = MODEL_PART_BOUNDS(pModelPart)[1].vz;
        gte_ldv1(&point);
        point.vx = MODEL_PART_BOUNDS(pModelPart)[1].vx;
        point.vy = MODEL_PART_BOUNDS(pModelPart)[0].vy + (MODEL_PART_BOUNDS(pModelPart)[1].vy - MODEL_PART_BOUNDS(pModelPart)[0].vy) / 2;
        point.vz = MODEL_PART_BOUNDS(pModelPart)[1].vz;
        gte_ldv2(&point);
        if (func_80030EE8()) {
            return 0;
        }
    }
    return 1;
}

// The 21 functions from here to func_80031870 are the same handwritten packet
// builder with a different command code: both constants are materialised with
// `li $at`, and gcc never allocates $at for a value temp, so no C reproduces it.
/* Best C match, 72.78%: differs only in $at/$t0 vs $v0/$v1. */
#ifndef NON_MATCHING
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/model", func_800315A0);
#else
void func_800315A0(u32* pLink, u32 addr) {
    u32 link = *pLink;
    *pLink = addr & 0xFFFFFF;
    *(u32*)(addr & 0xFFFFFF) = link | 0x4000000;
}
#endif

INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/model", func_800315C4);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/model", func_800315E8);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/model", func_8003160C);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/model", func_80031630);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/model", func_80031654);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/model", func_80031678);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/model", func_8003169C);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/model", func_800316C0);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/model", func_800316E4);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/model", func_80031708);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/model", func_8003172C);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/model", func_80031750);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/model", func_80031774);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/model", func_80031798);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/model", func_800317BC);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/model", func_800317E0);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/model", func_80031804);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/model", func_80031828);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/model", func_8003184C);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/model", func_80031870);
