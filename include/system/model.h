#ifndef _XENO_3D_MODEL_H
#define _XENO_3D_MODEL_H

#include "psyq/libgpu.h"
#include "psyq/libgte.h"

// Model part flags
#define MODEL_FLAG_HAS_LIGHT_DATA 0x1
#define MODEL_FLAG_LIGHT_DATA_BUILT 0x2 // ModelInitializePacket stored colours and normals in it
#define MODEL_FLAG_HAS_NORMAL_DELTAS 0x10 // the LODs move the normals too
#define MODEL_FLAG_POINTERS_RESOLVED 0x20
#define MODEL_FLAG_TRIMMED 0x40 // the colours were cut from the heap block
// ModelFileHeader.flags
#define MODEL_FILE_FLAG_TRIMMED 0x2

// ModelRenderPacket culls by these points of the bounding box (g_ModelRenderTestFlags)
#define MODEL_CULL_CORNERS 0x1
#define MODEL_CULL_EDGE_MIDPOINTS 0x2

#define PRIM_HAS_TEX_DATA 0x0
#define PRIM_NO_TEX_DATA 0x1

// All primitive data sent to renderer has a code
typedef struct {
    /* 0x0 */ u16 texpageAndClut;
    /* 0x2 */ u8 unk2;
    /* 0x3 */ u8 code;
} PrimitiveHeader;

typedef struct {
    /* 0x0 */ u8 r;
    /* 0x1 */ u8 g;
    /* 0x2 */ u8 b;
    /* 0x3 */ u8 code;
} UntexturedPrimitive;

typedef struct {
    /* 0x0 */ u8 u2;
    /* 0x1 */ u8 v2;
    /* 0x2 */ u8 unk2;
    /* 0x3 */ u8 code;
    /* 0x4 */ u8 u0;
    /* 0x5 */ u8 v0;
    /* 0x6 */ u8 u1;
    /* 0x7 */ u8 v1;
} TexturedTrianglePrimitive;

typedef struct {
    /* 0x0 */ u8 r;
    /* 0x1 */ u8 g;
    /* 0x2 */ u8 b;
    /* 0x3 */ u8 code;
    /* 0x4 */ u8 u0;
    /* 0x5 */ u8 v0;
    /* 0x6 */ u8 u1;
    /* 0x7 */ u8 v1;
    /* 0x8 */ u8 u2;
    /* 0x9 */ u8 v2;
    /* 0xA */ u8 u3;
    /* 0xB */ u8 v3;
} TexturedQuadPrimitive;



// Header of one entry of the packet-node stream at g_pCurModelPacketNode.
typedef struct {
    /* 0x0 */ u_char flags; // indexes g_ModelPacketTypes
    /* 0x1 */ u_char pad1;
    /* 0x2 */ short count; // passed to the handler as its second argument
} ModelPacketNode; // Size: 0x4

typedef void (*ModelPacketRenderFn)(ModelPacketNode *, short);
// ModelPacketInit*: each takes its own type of primitive.
typedef u_int (*ModelPacketInitFn)();

// One packet-node type: ModelRenderPacket picks handlers[renderMode] and calls it per
// node; ModelInitializePacket calls pFnInitPrims per node and then advances the three
// cursors (packet-node stream, model packet, primitive list) by the strides below.
// The packet node's first byte picks the entry (0 = triangles, 8 = quads).
typedef struct {
    /* 0x00 */ ModelPacketRenderFn handlers[6];
    /* 0x18 */ ModelPacketInitFn pFnInitPrims; // ModelPacketInit*: fills the node's primitives in the packet
    /* 0x1C */ int nodeStride; // bytes to advance g_pCurModelPacketNode per node
    /* 0x20 */ int primStride; // bytes to advance the primitive list handed to pFnInitPrims
    /* 0x24 */ int packetStride; // bytes to advance g_pCurModelPacket per primitive
} ModelPacketType; // Size: 0x28

extern ModelPacketType g_ModelPacketTypes[17];

// The handlers of g_ModelPacketTypes, assembly in src/slus_006.64/system/model/. A name
// ending in a primitive type is an entry point inside the routine before the suffix.
extern void ModelDrawDepthCuedPolyFT3FarZ(ModelPacketNode* pPolys, short count);
extern void ModelDrawDepthCuedPolyFT4AverageZ(ModelPacketNode* pPolys, short count);
extern void ModelDrawDepthCuedPolyFT4FarZ(ModelPacketNode* pPolys, short count);
extern void ModelDrawDepthCuedTrianglesAverageZ_FT3(ModelPacketNode* pPolys, short count);
extern void ModelDrawEnvMapPolyFT3(ModelPacketNode* pPolys, short count);
extern void ModelDrawLitPolyF3(ModelPacketNode* pPolys, short count);
extern void ModelDrawLitPolyF4(ModelPacketNode* pPolys, short count);
extern void ModelDrawLitPolyFT3(ModelPacketNode* pPolys, short count);
extern void ModelDrawLitPolyFT4(ModelPacketNode* pPolys, short count);
extern void ModelDrawLitPolyG3(ModelPacketNode* pPolys, short count);
extern void ModelDrawLitPolyGT3(ModelPacketNode* pPolys, short count);
extern void ModelDrawPolysAverageZ(ModelPacketNode* pPolys, short count);
extern void ModelDrawPolysAverageZ_F3(ModelPacketNode* pPolys, short count);
extern void ModelDrawPolysAverageZ_F4(ModelPacketNode* pPolys, short count);
extern void ModelDrawPolysAverageZ_FT3(ModelPacketNode* pPolys, short count);
extern void ModelDrawPolysAverageZ_FT4(ModelPacketNode* pPolys, short count);
extern void ModelDrawPolysAverageZ_G3(ModelPacketNode* pPolys, short count);
extern void ModelDrawPolysAverageZ_G4(ModelPacketNode* pPolys, short count);
extern void ModelDrawPolysAverageZ_GT4(ModelPacketNode* pPolys, short count);
extern void ModelDrawQuadsFarZ(ModelPacketNode* pPolys, short count);
extern void ModelDrawQuadsFarZ_F4(ModelPacketNode* pPolys, short count);
extern void ModelDrawQuadsFarZ_FT4(ModelPacketNode* pPolys, short count);
extern void ModelDrawQuadsFarZ_G4(ModelPacketNode* pPolys, short count);
extern void ModelDrawQuadsNearZ(ModelPacketNode* pPolys, short count);
extern void ModelDrawQuadsNearZ_F4(ModelPacketNode* pPolys, short count);
extern void ModelDrawQuadsNearZ_FT4(ModelPacketNode* pPolys, short count);
extern void ModelDrawQuadsNearZ_G4(ModelPacketNode* pPolys, short count);
extern void ModelDrawTrianglesFarZ(ModelPacketNode* pPolys, short count);
extern void ModelDrawTrianglesFarZ_F3(ModelPacketNode* pPolys, short count);
extern void ModelDrawTrianglesFarZ_FT3(ModelPacketNode* pPolys, short count);
extern void ModelDrawTrianglesFarZ_G3(ModelPacketNode* pPolys, short count);
extern void ModelDrawTrianglesNearZ(ModelPacketNode* pPolys, short count);
extern void ModelDrawTrianglesNearZ_F3(ModelPacketNode* pPolys, short count);
extern void ModelDrawTrianglesNearZ_FT3(ModelPacketNode* pPolys, short count);
extern void ModelDrawTrianglesNearZ_G3(ModelPacketNode* pPolys, short count);

extern u_int ModelPacketInitPolyF3();
extern u_int ModelPacketInitUnlitPolyF3();
extern u_int ModelPacketInitPolyF4();
extern u_int ModelPacketInitUnlitPolyF4();
extern u_int ModelPacketInitUnlitPolyFT4();
extern u_int ModelPacketInitPolyG4();
extern u_int ModelPacketInitPolyGT4();
extern u_int ModelPacketInitPolyG4_2();
extern u_int ModelPacketInitPolyGT4_2();
extern u_int ModelPacketInitPolyFT4();
extern u_int ModelPacketInitPolyG3();
extern u_int ModelPacketInitPolyG3_2();
extern u_int ModelPacketInitPolyFT3();
extern u_int ModelPacketInitUnlitPolyFT3();
extern u_int ModelPacketInitPolyGT3();
extern u_int ModelPacketInitEnvMapPolyFT3();

typedef struct {
    /* 0x0  */ u_short flags;
    /* 0x2  */ u_short vertexCount;
    /* 0x4  */ u_short polyCount;
    /* 0x6  */ u16 nodeCount;
    /* 0x8  */ SVECTOR* pVertices;
    /* 0xC  */ SVECTOR* pNormals;
    /* 0x10 */ ModelPacketNode* pNodes; // nodeCount nodes, each followed by its count primitives' vertex indices
    /* 0x14 */ CVECTOR* pColors;
    /* 0x18 */ void* pLightData;
    /* 0x1C */ u32* pLodData; // the number of LODs, then that many ModelLodDeltas and one for the base pose
    /* 0x20 */ SVECTOR boundsMin; // bounding box in model space
    /* 0x28 */ SVECTOR boundsMax;
    /* 0x30 */ u32 lightDataSize; // bytes ModelInitializePacket allocates for pLightData
    /* 0x34 */ u32 modelPacketSize; // bytes of one built packet
} ModelPart; // Size: 0x38

typedef struct {
    /* 0x0  */ int numModelParts;
    /* 0x4  */ u_int flags;
    /* 0x8  */ u8 unk8[0x8];
    /* 0x10 */ ModelPart modelParts[0]; // numModelParts sized
} ModelFileHeader; // Size: 0x10

// Vertex data as the packet renderer touches it: three unsigned 16-bit
// components followed by padding.
typedef struct {
    /* 0x0 */ u16 x;
    /* 0x2 */ u16 y;
    /* 0x4 */ u16 z;
    /* 0x6 */ u16 pad6;
} ModelVertex; // Size: 0x8

// A per-vertex offset: the fourth component names the destination vertex the
// first three are added to.
typedef struct {
    /* 0x0 */ s16 x;
    /* 0x2 */ s16 y;
    /* 0x4 */ s16 z;
    /* 0x6 */ s16 index;
} ModelVertexDelta; // Size: 0x8

// Per-LOD vertex sources for a model part: the vertex count, then the delta
// arrays applied to the part's vertices at each level of detail.
typedef struct {
    /* 0x0 */ s32 count;
    /* 0x4 */ ModelVertexDelta* pDeltas;
    /* 0x8 */ ModelVertexDelta* pDeltasHigh;
} ModelLodDeltas; // Size: 0xC

// One level of detail: a callback yielding this frame's blend weight, and the ramp
// ModelStepRampValue (the default callback) steps: value moves toward target by step.
typedef struct ModelLodWeight {
    /* 0x0  */ s32 (*pGetWeight)(struct ModelLodWeight* pWeight);
    /* 0x4  */ s32 target;
    /* 0x8  */ s32 value;
    /* 0xC  */ s32 step;
    /* 0x10 */ u8 unk10[0x10];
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

// A directional light: the vector it travels along and its colour.
typedef struct {
    /* 0x00 */ s32 x;
    /* 0x04 */ s32 y;
    /* 0x08 */ s32 z;
    /* 0x0C */ s16 r;
    /* 0x0E */ s16 g;
    /* 0x10 */ s16 b;
    /* 0x12 */ s16 pad12;
} ModelLight; // Size: 0x14

// A block of TIM images: the image count followed by the byte offset of each
// image from the start of the block. The low two bits of an offset are reserved.
typedef struct {
    /* 0x0 */ s32 count;
    /* 0x4 */ u32 offsets[1]; // count entries
} ModelTextureBlock;

extern int ModelFileTrimHeapBlock(ModelFileHeader* pModelFile);
extern void ModelPartFreeLightData(ModelPart* pModelPart);
extern void ModelSetScreenSize(u32 width, u32 height);
extern int ModelUnresolvePointers(ModelFileHeader* pModelFile);
extern int ModelResolvePointers(ModelFileHeader* pModelFile);
extern void ModelPartResolvePointers(ModelPart* pModelPart);
extern int ModelRenderPacket(ModelPart* pModelPart, void* pPacket, u32* pOt, u32 renderMode);
extern void SetNearColor(u_char r, u_char g, u_char b);

extern void ModelLoadTextureBlock(ModelTextureBlock* pBlock);
extern void ModelSetEnvMapUvTransform(s16 a0, s16 a1, s32 a2, s32 a3);
extern u32* g_pCurModelOt;
extern ModelPacketNode* g_pCurModelPacketNode;
extern SVECTOR* g_pCurModelVertices;

extern void ModelAllocatePackets(ModelPart* pModelPart, void** pPacket1, void** pPacket2);
extern void ModelInitializePacket(ModelPart* pModelPart, void* pPacket, int mode);
extern ModelPoseState* ModelPartCreatePose(ModelPart* pModelPart, int allocFlags);
extern void ModelRestorePartVertices(ModelPoseState* pPose);
extern void ModelSetLightMatrix(MATRIX* pMatrix);
extern void ModelUpdatePartPose(ModelPoseState* pPose);

extern s32 g_ModelEmittedPacketCount;
extern s32 g_ModelPolyCount;
extern s32 g_ModelRenderTestFlags;
extern void* g_pCurModelPacket;

extern int ModelLoadImageList(u32* pData, s16 mode, s16 x, s16 y, s16 clutMode, s16 clutX, s16 clutY);
extern void ModelPacketClearTextureOverrides(void);
extern void ModelPacketSetBaseClut(int x, int y);
extern void ModelPacketSetBaseTexPage(int x, int y);
extern void ModelPacketSetTexPageOverride(u_short tpage);

// The colour the depth-cued primitives fade from.
// A CVECTOR: r, g and b are set one by one, and battling writes the word, the GPU code byte with it.
extern u32 g_NearColor;

extern void ModelSetBackColor12(u16 r, u16 g, u16 b);

extern void ModelSetDirectionalLight(u16 index, ModelLight* pLight);

#endif
