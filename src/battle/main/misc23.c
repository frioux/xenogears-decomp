#include "common.h"
#include "psyq/libgte.h"
#include "psyq/libgpu.h"
#include "psyq/inline_c.h"
#include "battle/actor.h"
#include "libgear/main.h"
#include "system/memory.h"

extern u8 *g_BattleColorSourceA;
extern u8 *g_BattleColorSourceB;
extern u8 *g_BattleSpriteRenderData;
extern u8 *g_BattlePartPrimBuffers; /* [2] in misc22; only element 0 is used here */
/* Array view of the same symbol: BattleCopyColorTintToRenderData's guard has to be a pointer test, and
   over the scalar extern 'g_BattlePartPrimBuffers[0] != NULL' tests a BYTE
   (2 instructions and 8 bytes too many). */
extern u8 *g_BattlePartPrimBuffersArray[2] __asm__("g_BattlePartPrimBuffers");
/* Volatile alias of the same symbol: retail reloads the pointer for loop 1's first
   prim store instead of reusing the guard's load, and a volatile read cannot be cse'd. */
extern u8 * volatile g_BattlePartPrimBuffersVolatile __asm__("g_BattlePartPrimBuffers");
extern u8 g_BattleSpritePool[];
extern u8 g_BattleBlockPool[];
extern u16 g_BattleCurrentActorSlot;
extern u16 g_BattleCommandActorMask;
extern u8 g_BattleColorTintPending;
extern BattleActor *g_BattleActors[];

extern void BattleFreeBlockPool(u8 *);
extern void BattleFreeSpritePool(u8 *);
extern void func_800A9FF0(s32);
extern void BattleAppendActorCommandBytes(void *, void *, void *, void *);
extern s32 BattleFindFirstActorInMask(void);
extern void BattleFreeImageEntry(void *);
extern void BattleCopyColorTintToRenderData(void);
extern void BattleSetCurrentSpriteAndTarget(s32, s32);
extern void func_800A3640(void *, s32, s32, s16, s32, s16, s16, s32, s32, s32, s32, s16, s16, s16, s16, s32, s32, s32, s32);

extern u8 *g_BattleImageList;
extern u16 g_BattleImageLoaded;
extern u_long *g_BattleImageData;
extern RECT g_BattleImageRect;
extern u8 *g_BattleColorTintBase;
extern void *g_BattleColorTintWork;
extern u8 g_BattleActorSwitchFlag;
extern u8 g_FlagTimerWorkListAdds;
extern s32 g_NumFlaggedTimerWorkListEntries;
extern s32 g_BattleCommandRowIndex;
extern u8 g_BattleActorCommandIds[];

// Per-unit 6-byte state records, unit id 0..3; the original spells each byte
// as its own symbol (a struct folds the six loads into one base, which retail
// does not do: it rebuilds the address of every byte from its own %hi).
extern u8 g_BattleColorTintParams[];
extern u8 g_BattleColorBlendMode[];
extern u8 g_BattleColorBlendWeight[];
extern s8 g_BattleColorTintRed[];
extern s8 g_BattleColorTintGreen[];
extern s8 g_BattleColorTintBlue[];

// One 8-byte colour record of the sprite palette stream BattleCopyColorTintToRenderData copies the
// tint bytes into: the three bytes it writes, then five the stream leaves unused.
typedef struct {
    /* 0x0 */ u8 red;
    /* 0x1 */ u8 green;
    /* 0x2 */ u8 blue;
    /* 0x3 */ u8 pad3[5];
} BattleColorRecord; // Size: 0x8

// Four colour records per actor slot (stride 0x24).
typedef struct {
    /* 0x00 */ BattleColorRecord colours[4];
    /* 0x20 */ u8 pad20[4];
} BattleColorBlock; // Size: 0x24

// One colour record per actor slot (stride 0x18).
typedef struct {
    /* 0x0  */ u8 red;
    /* 0x1  */ u8 green;
    /* 0x2  */ u8 blue;
    /* 0x3  */ u8 pad3[0x15];
} BattleColorSlot; // Size: 0x18

// BattleCopyColorTintToRenderData's view of g_BattleSpriteRenderData: the two per-slot colour
// arrays it writes, at the two strides the renderer walks them with.
typedef struct {
    /* 0x0000 */ u8 unk0[0x16E0];
    /* 0x16E0 */ BattleColorSlot unk16E0[4];
    /* 0x1740 */ BattleColorBlock unk1740[4];
} BattleSpriteColorView; // Size: 0x17D0

// The same function's view of g_BattlePartPrimBuffers[0].
typedef struct {
    /* 0x284 */ u8 unk0[0x284];
    /* 0x284 */ BattleColorSlot unk284[4];
    /* 0x2E4 */ BattleColorBlock unk2E4[2];
} BattlePartColorView; // Size: 0x32C

// One 0x10-byte record of Misc23Block::pSections: a sphere the trail points are
// pushed out of.
typedef struct {
    /* 0x0 */ u16 unk0;
    /* 0x2 */ u16 unk2;
    /* 0x4 */ u16 unk4;
    /* 0x6 */ u16 unk6;
    /* 0x8 */ s16 x;
    /* 0xA */ s16 y;
    /* 0xC */ s16 z;
    /* 0xE */ s16 radius; // 4096 = its own size
} Misc23PartEntry; // Size: 0x10

// One 0x18-byte point of a model-list entry's trail (stride 0x18): the scaled
// part-stream value, the row it sits on, then the position the vertex takes and
// the sum of the face normals around it.
typedef struct {
    /* 0x0  */ s16 unk0;
    /* 0x2  */ s16 unk2;
    /* 0x4  */ s16 x;
    /* 0x6  */ s16 y;
    /* 0x8  */ s16 z;
    /* 0xA  */ s16 numNormals;
    /* 0xC  */ s32 nx;
    /* 0x10 */ s32 ny;
    /* 0x14 */ s32 nz;
} Misc23TrailPoint; // Size: 0x18

// One 0x58-byte textured trail segment func_800A7064 builds: the point indices
// the segment spans, then the two Gouraud triangles that cover them.
typedef struct {
    /* 0x0 */ s16 unk0;
    /* 0x2 */ s16 unk2;
    /* 0x4 */ s16 unk4;
    /* 0x6 */ s16 unk6;
    /* 0x8 */ POLY_GT3 polys[2];
} Misc23TrailSegment; // Size: 0x58

// Allocation block owned by the structure passed to BattleFreeModelListEntryBuffers:
// one 0x24-byte record of BattleActor.pModelListEntries, the same record misc21.c
// declares as BattleModelListEntry.
typedef struct {
    /* 0x0  */ u16 unk0; // the first halfword of the record's part stream
    /* 0x2  */ u16 pad2;
    /* 0x4  */ s16 numVectors; // SVECTOR count for pVectors
    /* 0x6  */ s16 numSegments; // trail segment count for pSegments
    /* 0x8  */ s16 numPoints; // point count of the block pPoints[0] starts
    /* 0xA  */ s16 numSections; // section count for pSections
    /* 0xC  */ u8 red0; // the two colours of the trail's top and bottom row
    /* 0xD  */ u8 green0;
    /* 0xE  */ u8 blue0;
    /* 0xF  */ u8 red1;
    /* 0x10 */ u8 green1;
    /* 0x11 */ u8 blue1;
    /* 0x12 */ u16 pad12;
    /* 0x14 */ SVECTOR *pVectors;
    /* 0x18 */ Misc23PartEntry *pSections;
    /* 0x1C */ Misc23TrailPoint **pPoints; // one run of points per vector
    /* 0x20 */ Misc23TrailSegment *pSegments;
} Misc23Block; // Size: 0x24

// 0xE-byte node of the tree rooted at g_BattleTriangles, indexed by g_BattleTriangleCount.
typedef struct {
    /* 0x0 */ s16 vertexIndex0; // the triangle's three vertices, indexes into g_BattleTriangleVertices
    /* 0x2 */ s16 vertexIndex1;
    /* 0x4 */ s16 vertexIndex2;
    /* 0x6 */ s16 childIndex0; // the three child nodes, searched in this order
    /* 0x8 */ s16 childIndex1;
    /* 0xA */ s16 childIndex2;
    /* 0xC */ u8 unkC;
    /* 0xD */ u8 visitStamp; // set to g_BattleTriangleVisitStamp once the node was tested
} Misc23TreeEntry; // Size: 0xE

// The streamed stage record g_BattleStageData points at. misc29.c declares the
// same record as BattleStageData and owns the two SVEC origins at 0x47C/0x482.
typedef struct {
    /* 0x000 */ u8 unk0[0x344];
    /* 0x344 */ s16 modelScale; // scaled into an actor's scale when its caller passes no skeleton entries
    /* 0x346 */ u8 unk346[0x2];
    /* 0x348 */ s16 blockPoolSize;  // size passed to BattleCreateBlockPool
    /* 0x34A */ s16 spritePoolSize; // size passed to BattleCreateSpritePool
    /* 0x34C */ u8 unk34C[0x128];
    /* 0x474 */ u8 backColorRed; // the colour SetBackColor is given
    /* 0x475 */ u8 backColorGreen;
    /* 0x476 */ u8 backColorBlue;
    /* 0x477 */ u8 unk477[0x1];
    /* 0x478 */ u8 spriteColorRed; // the colour the actor's screen quads are drawn in
    /* 0x479 */ u8 spriteColorGreen;
    /* 0x47A */ u8 spriteColorBlue;
    /* 0x47B */ u8 unk47B[0xD];
} BattleStageData; // Size: 0x488

// One slot of the model part list table BattleInitializeMesh fills in: the parts
// and their count, or a NULL pParts while the slot is free. BattleInitializeStage
// clears all BATTLE_MODEL_SLOT_COUNT of them.
typedef struct {
    /* 0x0 */ void **pParts;
    /* 0x4 */ u32 count;
} BattleModelPartList; // Size: 0x8

extern BattleModelPartList D_800C3ACC[];

extern s32 g_GfxOTDepthShift;
extern s32 g_BattleActorStepTimer;
extern u16 g_BattleTweenVectorAngle;
extern u8 g_BattleExtraMatrixFlag;
extern u16 g_BattleShadeAngle;
extern u8 g_BattleStateBit;
extern u8 D_800D330A[];
extern BattleStageData *g_BattleStageData;
extern void BattleCreateBlockPool(u8 *, s32);
extern void BattleCreateSpritePool(u8 *, s32);
extern void BattleClearBlockSlots(void);
extern void BattleFreeModelMesh(void *, s32);
extern void SoundRemoveSedsEntry(void *);
extern void BattleFreeAllSpriteBlocks(u8 *);
extern void BattleFreeSpriteBlocksByTag(u8 *, void *, s32);
extern void BattleFreeModelSkeleton(void *);
extern void BattleFreeActorBuffer(void *);

extern s32 g_BattleTriangleVertices;
extern s32 g_BattleTriangleCount;
extern s32 g_BattleTriangles;
extern u8 g_BattleTriangleVisitStamp;
extern s32 BattleSearchTriangleTree(s32, s32, s32);

s32 BattleFindGroundTriangle(s32 arg0, s32 arg1, s32 arg2) {
    s32 result;
    s32 i;

    if (g_BattleTriangleVertices == 0) {
        return -1;
    }
    if (g_BattleTriangles == 0) {
        return -1;
    }
    if (arg1 >= g_BattleTriangleCount) {
        return -1;
    }
    for (i = 0; i < arg2; i++) {
        result = BattleSearchTriangleTree(arg0, arg1, arg2);
        if (result >= 0) {
            break;
        }
    }
    g_BattleTriangleVisitStamp++;
    if (g_BattleTriangleVisitStamp != 0) {
        return result;
    }
    g_BattleTriangleVisitStamp = 1;
    for (i = 0; i < g_BattleTriangleCount; i++) {
        ((Misc23TreeEntry *)(i * 14 + g_BattleTriangles))->visitStamp = 0;
    }
    return result;
}
s32 BattleTestPointInTriangle(SVECTOR *pBase, SVECTOR *pA, SVECTOR *pB, SVECTOR *pC) {
    VECTOR d1;
    VECTOR d2;
    VECTOR n;

    d1.vx = pA->vx - pBase->vx;
    d1.vy = 0;
    d1.vz = pA->vz - pBase->vz;
    d2.vx = pC->vx - pBase->vx;
    d2.vy = 0;
    d2.vz = pC->vz - pBase->vz;
    OuterProduct0(&d1, &d2, &n);
    if (n.vy < 0) {
        return 0;
    }
    d1.vx = pB->vx - pA->vx;
    d1.vy = 0;
    d1.vz = pB->vz - pA->vz;
    d2.vx = pC->vx - pA->vx;
    d2.vy = 0;
    d2.vz = pC->vz - pA->vz;
    OuterProduct0(&d1, &d2, &n);
    if (n.vy < 0) {
        return 0;
    }
    d1.vx = pBase->vx - pB->vx;
    d1.vy = 0;
    d1.vz = pBase->vz - pB->vz;
    d2.vx = pC->vx - pB->vx;
    d2.vy = 0;
    d2.vz = pC->vz - pB->vz;
    OuterProduct0(&d1, &d2, &n);
    return -(n.vy >= 0);
}
void BattleProjectPointOntoTriangle(SVECTOR *pBase, SVECTOR *pA, SVECTOR *pB, SVECTOR *pOut, VECTOR *pNormal) {
    VECTOR nA;
    VECTOR nB;
    long d[3];

    d[0] = pA->vx - pBase->vx;
    d[1] = pA->vy - pBase->vy;
    d[2] = pA->vz - pBase->vz;
    VectorNormal((VECTOR *)d, &nA);
    d[0] = pB->vx - pBase->vx;
    d[1] = pB->vy - pBase->vy;
    d[2] = pB->vz - pBase->vz;
    VectorNormal((VECTOR *)d, &nB);
    OuterProduct12(&nA, &nB, pNormal);
    if (pNormal->vy == 0) {
        pOut->vy = 0;
    } else {
        pOut->vy = pBase->vy + (-((pOut->vx - pBase->vx) * pNormal->vx) - (pOut->vz - pBase->vz) * pNormal->vz) / pNormal->vy;
    }
}
s32 BattleSearchTriangleTree(s32 arg0, s32 index, s32 depth) {
    s32 result;
    s32 res2;
    s32 res3;

    if (index < 0) {
        return -1;
    }
    if (((Misc23TreeEntry *)(index * 14 + g_BattleTriangles))->visitStamp != g_BattleTriangleVisitStamp) {
        ((Misc23TreeEntry *)(index * 14 + g_BattleTriangles))->visitStamp = g_BattleTriangleVisitStamp;
        result = BattleTestPointInTriangle((void *)(((Misc23TreeEntry *)(index * 14 + g_BattleTriangles))->vertexIndex0 * 8 + g_BattleTriangleVertices),
                               (void *)(((Misc23TreeEntry *)(index * 14 + g_BattleTriangles))->vertexIndex1 * 8 + g_BattleTriangleVertices),
                               (void *)(((Misc23TreeEntry *)(index * 14 + g_BattleTriangles))->vertexIndex2 * 8 + g_BattleTriangleVertices), arg0);
        if (result == -1) {
            return index;
        }
    }
    if (depth <= 0) {
        return -1;
    }
    result = BattleSearchTriangleTree(arg0, ((Misc23TreeEntry *)(index * 14 + g_BattleTriangles))->childIndex0, depth - 1);
    if (result >= 0) {
        return result;
    }
    res2 = BattleSearchTriangleTree(arg0, ((Misc23TreeEntry *)(index * 14 + g_BattleTriangles))->childIndex1, depth - 1);
    if (res2 >= 0) {
        return res2;
    }
    res3 = BattleSearchTriangleTree(arg0, ((Misc23TreeEntry *)(index * 14 + g_BattleTriangles))->childIndex2, depth - 1);
    if (res3 < 0) {
        res3 = -1;
    }
    return res3;
}

void BattleSetColorSources(s32 arg0, s32 arg1) {
    g_BattleColorSourceA = (u8 *)arg0;
    g_BattleColorSourceB = (u8 *)arg1;
}

extern u8 g_BattleImage[];
extern s32 D_800D360C;
extern s16 D_800D2D2C;
extern s16 D_800D2D30;
extern s16 D_800D2D34;
extern s16 D_800C3EA8;

void BattleInitColorTintTable(void) {
    Temp8 *pTexture;
    u8 *pDst;
    s32 offset;
    s32 i;

    for (offset = 0x12; offset >= 0; offset -= 6) {
        g_BattleColorTintParams[offset] = 0;
    }
    pTexture = ((BattleActor *)g_BattleImageList)->pTextures;
    for (i = 0; i < ((BattleActor *)g_BattleImageList)->numTextures; i++) {
        if (pTexture->isLoaded != 0) {
            // Through void** so gcc reloads the image-list pointer and its count every iteration, as
            // retail does; a typed store through pSource lets it hoist both (3 instructions short).
            *(void **)pTexture = g_BattleImage;
        }
        pTexture++;
    }
    func_800A3640(g_BattleImage, 0, 1, 0x601, 0, D_800D2D30, D_800D2D34, 0, 0, 0, 0, D_800D2D30, D_800D2D34, D_800D2D2C, D_800C3EA8, 0, 0, 0, 0);
    D_800D360C = 0;
    g_BattleColorTintBase = HeapAlloc(0x88, 1);
    g_BattleColorTintWork = HeapAlloc(0x88, 1);
    pDst = g_BattleColorTintBase;
    for (i = 0; i < 4; i++) {
        if (g_BattleSpriteRenderData != NULL) {
            pDst[0] = ((BattleSpriteColorView *)g_BattleSpriteRenderData)->unk1740[i].colours[0].red;
            pDst[1] = ((BattleSpriteColorView *)g_BattleSpriteRenderData)->unk1740[i].colours[0].green;
            pDst[2] = ((BattleSpriteColorView *)g_BattleSpriteRenderData)->unk1740[i].colours[0].blue;
            pDst += 4;
            pDst[0] = ((BattleSpriteColorView *)g_BattleSpriteRenderData)->unk1740[i].colours[1].red;
            pDst[1] = ((BattleSpriteColorView *)g_BattleSpriteRenderData)->unk1740[i].colours[1].green;
            pDst[2] = ((BattleSpriteColorView *)g_BattleSpriteRenderData)->unk1740[i].colours[1].blue;
            pDst += 4;
            pDst[0] = ((BattleSpriteColorView *)g_BattleSpriteRenderData)->unk1740[i].colours[2].red;
            pDst[1] = ((BattleSpriteColorView *)g_BattleSpriteRenderData)->unk1740[i].colours[2].green;
            pDst[2] = ((BattleSpriteColorView *)g_BattleSpriteRenderData)->unk1740[i].colours[2].blue;
            pDst += 4;
            pDst[0] = ((BattleSpriteColorView *)g_BattleSpriteRenderData)->unk1740[i].colours[3].red;
            pDst[1] = ((BattleSpriteColorView *)g_BattleSpriteRenderData)->unk1740[i].colours[3].green;
            pDst[2] = ((BattleSpriteColorView *)g_BattleSpriteRenderData)->unk1740[i].colours[3].blue;
            pDst += 4;
            pDst[0] = ((BattleSpriteColorView *)g_BattleSpriteRenderData)->unk16E0[i].red;
            pDst[1] = ((BattleSpriteColorView *)g_BattleSpriteRenderData)->unk16E0[i].green;
            pDst[2] = ((BattleSpriteColorView *)g_BattleSpriteRenderData)->unk16E0[i].blue;
            pDst += 4;
        } else {
            pDst += 0x14;
        }
        if (g_BattlePartPrimBuffers != NULL) {
            pDst[0] = ((BattlePartColorView *)g_BattlePartPrimBuffersVolatile)->unk284[i].red;
            pDst[1] = ((BattlePartColorView *)g_BattlePartPrimBuffers)->unk284[i].green;
            pDst[2] = ((BattlePartColorView *)g_BattlePartPrimBuffers)->unk284[i].blue;
        }
        pDst += 4;
    }
    for (i = 0; i < 2; i++) {
        if (g_BattlePartPrimBuffers != NULL) {
            pDst[0] = ((BattlePartColorView *)g_BattlePartPrimBuffers)->unk2E4[i].colours[0].red;
            pDst[1] = ((BattlePartColorView *)g_BattlePartPrimBuffers)->unk2E4[i].colours[0].green;
            pDst[2] = ((BattlePartColorView *)g_BattlePartPrimBuffers)->unk2E4[i].colours[0].blue;
            pDst += 4;
            pDst[0] = ((BattlePartColorView *)g_BattlePartPrimBuffers)->unk2E4[i].colours[1].red;
            pDst[1] = ((BattlePartColorView *)g_BattlePartPrimBuffers)->unk2E4[i].colours[1].green;
            pDst[2] = ((BattlePartColorView *)g_BattlePartPrimBuffers)->unk2E4[i].colours[1].blue;
            pDst += 4;
            pDst[0] = ((BattlePartColorView *)g_BattlePartPrimBuffers)->unk2E4[i].colours[2].red;
            pDst[1] = ((BattlePartColorView *)g_BattlePartPrimBuffers)->unk2E4[i].colours[2].green;
            pDst[2] = ((BattlePartColorView *)g_BattlePartPrimBuffers)->unk2E4[i].colours[2].blue;
            pDst += 4;
            pDst[0] = ((BattlePartColorView *)g_BattlePartPrimBuffers)->unk2E4[i].colours[3].red;
            pDst[1] = ((BattlePartColorView *)g_BattlePartPrimBuffers)->unk2E4[i].colours[3].green;
            pDst[2] = ((BattlePartColorView *)g_BattlePartPrimBuffers)->unk2E4[i].colours[3].blue;
            pDst += 4;
        } else {

            pDst += 0x10;
        }
    }
    pDst[0] = g_BattleColorSourceA[0];
    pDst[1] = g_BattleColorSourceA[1];
    pDst[2] = g_BattleColorSourceA[2];
    pDst += 4;
    pDst[0] = g_BattleColorSourceB[0];
    pDst[1] = g_BattleColorSourceB[1];
    pDst[2] = g_BattleColorSourceB[2];
}
void BattleSetActorRectParams(s32 arg0, s32 arg1, s32 arg2, s32 arg3, s32 arg4, s32 arg5) {
    if (arg0 < 4) {
        if (arg1 >= 0) {
            g_BattleColorTintPending = 1;
            g_BattleColorTintParams[arg0 * 6] = 1;
            g_BattleColorBlendMode[arg0 * 6] = arg1;
            g_BattleColorBlendWeight[arg0 * 6] = arg2;
            g_BattleColorTintRed[arg0 * 6] = arg3;
            g_BattleColorTintGreen[arg0 * 6] = arg4;
            g_BattleColorTintBlue[arg0 * 6] = arg5;
        } else {
            g_BattleColorTintParams[arg0 * 6] = 0;
        }
    }
}

void BattleCopyColorTintToRenderData(void) {
    u8 *pSrc;
    s32 i;

    pSrc = g_BattleColorTintBase;
    for (i = 0; i < 4; i++) {
        if (g_BattleSpriteRenderData != NULL) {
            ((BattleSpriteColorView *)g_BattleSpriteRenderData)->unk1740[i].colours[0].red = pSrc[0];
            ((BattleSpriteColorView *)g_BattleSpriteRenderData)->unk1740[i].colours[0].green = pSrc[1];
            ((BattleSpriteColorView *)g_BattleSpriteRenderData)->unk1740[i].colours[0].blue = pSrc[2];
            pSrc += 4;
            ((BattleSpriteColorView *)g_BattleSpriteRenderData)->unk1740[i].colours[1].red = pSrc[0];
            ((BattleSpriteColorView *)g_BattleSpriteRenderData)->unk1740[i].colours[1].green = pSrc[1];
            ((BattleSpriteColorView *)g_BattleSpriteRenderData)->unk1740[i].colours[1].blue = pSrc[2];
            pSrc += 4;
            ((BattleSpriteColorView *)g_BattleSpriteRenderData)->unk1740[i].colours[2].red = pSrc[0];
            ((BattleSpriteColorView *)g_BattleSpriteRenderData)->unk1740[i].colours[2].green = pSrc[1];
            ((BattleSpriteColorView *)g_BattleSpriteRenderData)->unk1740[i].colours[2].blue = pSrc[2];
            pSrc += 4;
            ((BattleSpriteColorView *)g_BattleSpriteRenderData)->unk1740[i].colours[3].red = pSrc[0];
            ((BattleSpriteColorView *)g_BattleSpriteRenderData)->unk1740[i].colours[3].green = pSrc[1];
            ((BattleSpriteColorView *)g_BattleSpriteRenderData)->unk1740[i].colours[3].blue = pSrc[2];
            pSrc += 4;
            ((BattleSpriteColorView *)g_BattleSpriteRenderData)->unk16E0[i].red = pSrc[0];
            ((BattleSpriteColorView *)g_BattleSpriteRenderData)->unk16E0[i].green = pSrc[1];
            ((BattleSpriteColorView *)g_BattleSpriteRenderData)->unk16E0[i].blue = pSrc[2];
            pSrc += 4;
        } else {
            pSrc += 0x14;
        }
        if (g_BattlePartPrimBuffersArray[0] != NULL) {
            ((BattlePartColorView *)g_BattlePartPrimBuffersArray[0])->unk284[i].red = pSrc[0];
            ((BattlePartColorView *)g_BattlePartPrimBuffersArray[0])->unk284[i].green = pSrc[1];
            ((BattlePartColorView *)g_BattlePartPrimBuffersArray[0])->unk284[i].blue = pSrc[2];
        }
        pSrc += 4;
    }
    for (i = 0; i < 2; i++) {
        if (g_BattlePartPrimBuffersArray[0] != NULL) {
            ((BattlePartColorView *)g_BattlePartPrimBuffersArray[0])->unk2E4[i].colours[0].red = pSrc[0];
            ((BattlePartColorView *)g_BattlePartPrimBuffersArray[0])->unk2E4[i].colours[0].green = pSrc[1];
            ((BattlePartColorView *)g_BattlePartPrimBuffersArray[0])->unk2E4[i].colours[0].blue = pSrc[2];
            pSrc += 4;
            ((BattlePartColorView *)g_BattlePartPrimBuffersArray[0])->unk2E4[i].colours[1].red = pSrc[0];
            ((BattlePartColorView *)g_BattlePartPrimBuffersArray[0])->unk2E4[i].colours[1].green = pSrc[1];
            ((BattlePartColorView *)g_BattlePartPrimBuffersArray[0])->unk2E4[i].colours[1].blue = pSrc[2];
            pSrc += 4;
            ((BattlePartColorView *)g_BattlePartPrimBuffersArray[0])->unk2E4[i].colours[2].red = pSrc[0];
            ((BattlePartColorView *)g_BattlePartPrimBuffersArray[0])->unk2E4[i].colours[2].green = pSrc[1];
            ((BattlePartColorView *)g_BattlePartPrimBuffersArray[0])->unk2E4[i].colours[2].blue = pSrc[2];
            pSrc += 4;
            ((BattlePartColorView *)g_BattlePartPrimBuffersArray[0])->unk2E4[i].colours[3].red = pSrc[0];
            ((BattlePartColorView *)g_BattlePartPrimBuffersArray[0])->unk2E4[i].colours[3].green = pSrc[1];
            ((BattlePartColorView *)g_BattlePartPrimBuffersArray[0])->unk2E4[i].colours[3].blue = pSrc[2];
            pSrc += 4;
        } else {
            pSrc += 0x10;
        }
    }
    g_BattleColorSourceA[0] = pSrc[0];
    g_BattleColorSourceA[1] = pSrc[1];
    g_BattleColorSourceA[2] = pSrc[2];
    pSrc += 4;
    g_BattleColorSourceB[0] = pSrc[0];
    g_BattleColorSourceB[1] = pSrc[1];
    g_BattleColorSourceB[2] = pSrc[2];
}

void BattleApplyColorTint(u8 *pDst, s32 index, u8 *pSrc) {
    s32 r;
    s32 g;
    s32 b;
    s32 t;
    s32 k;

    r = g_BattleColorTintRed[index * 6] * 8;
    g = g_BattleColorTintGreen[index * 6] * 8;
    b = g_BattleColorTintBlue[index * 6] * 8;
    if (g_BattleColorTintParams[index * 6] != 0) {
        switch (g_BattleColorBlendMode[index * 6]) {
        case 0:
            r += pSrc[0];
            g += pSrc[1];
            b += pSrc[2];
            break;
        case 1:
            r += pSrc[0] >> 1;
            g += pSrc[1] >> 1;
            b += pSrc[2] >> 1;
            break;
        case 2:
            r += pSrc[0] >> 2;
            g += pSrc[1] >> 2;
            b += pSrc[2] >> 2;
            break;
        case 3:
            t = (pSrc[0] + pSrc[1] + pSrc[2]) / 3;
            r += t;
            g += t;
            b += t;
            break;
        case 4:
            r = 0;
            g = 0;
            b = 0;
            break;
        }
    }
    k = g_BattleColorBlendWeight[index * 6];
    r += (pSrc[0] - r) * k / 32;
    g += (pSrc[1] - g) * k / 32;
    b += (pSrc[2] - b) * k / 32;
    if (r >= 0x100) {
        pSrc[0] = 0xFF;
    } else if (r < 0) {
        pSrc[0] = 0;
    } else {
        pSrc[0] = r;
    }
    if (g >= 0x100) {
        pSrc[1] = 0xFF;
    } else if (g < 0) {
        pSrc[1] = 0;
    } else {
        pSrc[1] = g;
    }
    if (b >= 0x100) {
        pSrc[2] = 0xFF;
    } else if (b < 0) {
        pSrc[2] = 0;
    } else {
        pSrc[2] = b;
    }
    pDst[0] = pSrc[0];
    pDst[1] = pSrc[1];
    pDst[2] = pSrc[2];
}

extern void *D_800D3608;
extern void func_80025D4C(s32, void *, void *, void *, s32, s32, s32, s32, s32);
extern void func_80026F44(s32, s32, void *, void *);

// Earlier rounds carried this as an 81.43% park whose note blamed the combine_givs
// induction-variable count; that was wrong, the body had two semantic bugs (see below).
// The three externs above the stub are needed by the body and make an unpark compile as-is.
// 96.00% (gcc 2.6.0 -G0 --expand-div), 1196 bytes / 299 insns against retail's 1200 /
// 300. Round 535 fixed two SEMANTIC bugs in the old 81.43% park and it jumped to 96.00:
// (1) the old body passed 'pData += 4' as BattleApplyColorTint's third argument, so every
// call read a word later than retail; retail passes the value and advances AFTER ('move
// a2,s0' then 'addiu s0,s0,4'), i.e. 'pData++' in the argument list.
// (2) the old body tested 'g_BattlePartPrimBuffers[0] != NULL', which dereferences the
// pointer extern as a byte ('lbu' instead of 'lw'); the source tests the pointer itself.
// pData must be a u32* cursor: 'pData++' is retail's 'addiu s0,s0,4' (a u8* gives +1) and
// the two else arms are '+1'/'+4' words ('addiu s0,s0,4'/'16'); the (u8 *) casts at the
// call sites are the price of the word cursor. pMode = pRec - 1 (a fourth local) is what
// buys retail's 'addiu s8,s7,-1' plus its own self-increment; without it gcc folds
// 'pRec[-1]' into the load and the body is 3 instructions short.
// REMAINING 1 instruction / 4 bytes: a load-delay nop in func_80025D4C's argument setup.
// Retail orders it D_800D2D2C, D_800C3EA8, mult, Red, Green, Blue with a 'nop' after the
// Green and the Blue 'lb'; this compile hoists the Red 'lb' to the top of the block and
// fills one of those two delay slots, so the sequence is identical but one nop short.
// Everything else agrees: frame 0x50, the ten saved registers (ra,s8..s0), s6 = i*6,
// s7 = pRec, s8 = pMode, s1/s4/s5 = 0x173C/0x16DC/0x280 with retail's increments, the
// 0x88-byte struct copy, the AAD switch and all 11 call sites.
// Dead ends measured: index form 'pRec = &g_BattleColorBlendWeight[i * 6]' (gcc combines
// the pointer GIV with i*6 and re-forms it per block: 81.43), 'pData; pData += 4' as two
// statements (gcc fuses the last dead increment into 'addiu a2,s0,4': 295 insns / 85.33),
// 'pData += 4' as the argument (the semantic bug above: 87.33 and wrong code).
// Round 628 (redo) added, all measured on the live body and all worse:
// - the three tint bytes hoisted into s32 locals assigned before the call (the
//   'c-two-subtraction-args-as-statements' lever: named locals let reorg place the
//   loads): 95.78% / 1192 / 298 - the Red 'lb' still leads the block AND one more
//   instruction goes missing.
// - permute.sh 4 min -j 2: PERMUTER_BETTER base=915 best=620, but its two edits are
//   not shippable - 'new_var2 = (pMode += 6);' before the loop advances the mode
//   pointer a whole record (wrong code: the first iteration would read pRec+5) and the
//   other is a base-address temp at the third BattleApplyColorTint. Rejected unsampled.
// ROUND 628 redo: re-measured LIVE at 96.00% / 1196 bytes / 299 insns against retail's 1200 / 300 (the note below is current, not stale). The lone residual is the ONE missing load-delay nop in func_80025D4C's argument gather: retail has 'nop' after the Green 'lb' AND after the Blue 'lb' because its 'mult' sits right after the RED 'lb' (Red's load is issued after both 'lh D_800D2D2C / D_800C3EA8'); this compile's sched1 hoists the Red 'lb' to the top of the block, so 'mult' takes the Green slot and only Blue keeps its nop. Everything else (frame 0x50, saved set, s1/s4/s5 constants, all 11 call sites) is retail's.\n
// ROUND 631 re-measured LIVE at 96.00% / 1196 bytes / 299 insns against retail's 1200 / 300, same two residuals: the s2 'i = 0' copy one slot later than retail's, and the lone missing load-delay nop in func_80025D4C's argument gather.
// NEW evidence this round, every spelling measured and byte-identical to the 96.00% body, so the gather order is NOT reachable from source:
// - 's32 count; count = D_800D2D2C * D_800C3EA8;' as a statement before the call: cse folds the single-use local back into the call, the .s is unchanged.
// - 'u8 *pImage = D_800D3608;' passed for the three image arguments: folds to the bare global, .s unchanged.
// - cc1_probe of the gather in isolation with -fno-schedule-insns still prints the STACK arguments (Red, Green, Blue, mode, weight) BEFORE the register-argument materialisation, so retail's 'lw a1 / lh / lh / lb Red' order is expand_call's, not sched1's: no flag and no local reaches it.
// - permute.sh 3 min -j 2: PERMUTER_BETTER base=915 best=240, but the winner is a dead statement ('new_var = *pMode;' placed before the first case label, which no switch path executes) that also grows the saved set: 98.21% with 83 differing lines and a different frame. Rejected as wrong code.
// ROUND 643 (park lane, live body, this tree): 96.68% / 1196 bytes / 299 insns against retail's 1200 / 300 (was 96.00 / 1196 before this round's one edit). The edit: the loop init is now a SEPARATE statement 'i = 0;' placed ABOVE 'pRec = g_BattleColorBlendWeight;' with the for-init left empty ('for (; i < 4; pRec += 6, pMode += 6, i++)'), which moves retail's 'move s2,zero' above the 'lui s7' group and leaves the i*6 GIV's own 'move s6,zero' after 'addiu s8,s7,-1' - exactly retail's split. 96.00 -> 96.68, 59 -> 57 differing lines, same size. The ONLY residual left is the func_80025D4C stack-argument gather: retail is 'lw a1,D_800D3608 / lh a0,D_800D2D2C / lh v0,D_800C3EA8 / lb Red / mult / sw Red,16(sp) / lb Green / nop / sw / lb Blue / nop / sw', this compile is 'lb Red / lh a0 / lw a1 / sw Red / lh v0 / lb Green / mult / sw / lb Blue / nop / sw', i.e. the 3-insn Red address+lb group is EMITTED FIRST (2.6.0 pushes stack args before the register args) and sched1 only lifts a0/a1 above Green, so Red's store cannot take the mult's slot and Green keeps no nop: one instruction short, unlinkable. PRESET SCREENED this round, and it shows the gather is a compiler-version property of this body, not a source one: gcc-2.7.2-psx -O2 -G0 = 98.02 (and -O3 = 98.02), gcc-2.7.2-cdk = 73.08 (-G8: 88.45), gcc-2.6.0 -O3 = 96.68 (= this body), gcc-2.8.1 = compile-failed. Under 2.7.2 the same body emits the Red lb FIRST and the mult right after the two lh's - retail's two nops and its 300 instructions appear - and only the load order differs (2.7.2: lb Red / lh / lh / lw a1), so no compiler in tools/ prints retail's exact gather from this source. The unit CANNOT be switched or split to 2.7.2: try_flags --all --gcc gcc-2.7.2-psx breaks eight already-matched functions (BattleFindGroundTriangle 96.62, BattleProjectPointOntoTriangle 99.23, BattleSearchTriangleTree 97.24, BattleInitColorTintTable 98.25, BattleCopyColorTintToRenderData 96.89, BattleApplyColorTint 98.24, BattleUploadAndFreeImageResources 97.25, BattleUpdateAndDrawActors 98.23), and 98.02 is not a match anyway.
// ROUND 659 (park lane, this tree): un-parked and re-measured LIVE at 96.68% / 1196 bytes / 299 insns against retail's 1200 / 300 - the note above is current and the body is unchanged (it is the best measured). The single residual is confirmed to be the ONE load-delay nop in func_80025D4C's 9-argument gather, and lever.py's 'A CALL WITH MORE THAN FOUR ARGUMENTS EMITS THE STACK ARGUMENTS BEFORE THE REGISTER ARGUMENTS' entry names this park explicitly: retail leads the gather with a REGISTER argument ('lw a1,D_800D3608 / lh a0 / lh v0 / lb Red / mult'), 2.6.0's expand_call cannot, so no source spelling reaches it. Nothing new tried; no permuter run (below the 99% gate).
// ROUND 691 (park lane, this tree): un-parked and re-measured LIVE at 96.68 percent / 1196 bytes / 299 insns against retail's 1200 / 300 - identical to the round 643 body, so the note above is current and the parked body is still the best measured. The lone residual is unchanged (the one load-delay nop in func_80025D4C's 9-argument gather) and lever.py's entry 'stack-arguments-are-expanded-before-the-register-argument-materialisation' already carries the proof: a cc1_probe of an isolated copy of the gather under this unit's own flags prints arg5's Red lb first, and with '-O2 -fno-schedule-insns' it still prints the stack args before the mult and before the lw of the pointer argument, so the ordering is expand_call's and not the source's. NEW dead end measured this round: declaring the callee without a prototype ('extern void func_80025D4C();', which takes expand_call's K&R path) is byte-identical - 96.68 / 1196 / 299, same 57 differing lines - so the declaration form is not the handle either. Already measured in earlier rounds and not retried: the -fno-schedule-insns probe and the count/image-locals spellings (round 631), the preset axis (round 643: 2.7.2 = 98.02 with retail's 300 insns but eight already-matched functions in the unit drop below 100, 2.7.2-cdk 73.08, 2.8.1 compile-failed), and two permuter runs that only won by wrong code. No permuter run (below the 99 percent gate).
// ROUND 733 (park lane, this tree): un-parked and re-measured LIVE at 96.68% / 1196 bytes / 299 insns against retail's 1200 / 300 - identical to the round 643/659/691 body, so it is still the best measured and the notes above are current. The diff is unchanged and is exactly ONE row group: the first four instructions of the func_80025D4C gather. Retail is 'lw a1,D_800D3608 / lh a0,D_800D2D2C / lh v0,D_800C3EA8 / lb Red / mult / sw Red,16(sp) / lb Green / nop / sw / lb Blue / nop / sw' (register-argument loads first, then the stack arguments); this compile emits arg5's Red address+lb group FIRST (2.6.0's expand_call pushes stack arguments before it materialises the register ones) and sched1 then lifts a0/a1 into Red's load-delay slot, so Red's store sits before Green's lb, Green's delay slot is filled by mult, and the body is one hazard nop short. Every other row is retail's. Nothing new tried this round and nothing right to try: the gather is a single call statement, so the do-while barrier axis cannot reach it; the operand order of the multiply is pinned by retail (lh a0 gets D_800D2D2C, i.e. first operand); and hoisting the count into a local shared with the case-4 arm would move the mult out of the gather entirely, which is not retail's shape (retail recomputes it in each arm). Already measured and not retried: tint locals (95.78 / 1192 / 298), unprototyped callee (byte-identical), -fno-schedule-insns probe (stack args still first), two permuter runs (won only by wrong code), and the preset axis (2.7.2 -O2 -G0 = 98.02 with retail's 300 insns but a different load order, 2.7.2-cdk 73.08, 2.6.0 -O3 = this body, 2.8.1 compile-failed; the unit cannot switch to 2.7.2 because eight already-matched functions drop below 100 under it).
// ROUND 763 (park lane, this tree): un-parked and re-measured LIVE at 96.68% / 1196 bytes / 299 insns against retail's 1200 / 300, identical to the round 643/659/691/733 body, so it is still the best measured. The whole diff is ONE row group, the first four instructions of the func_80025D4C gather (retail: lw a1,D_800D3608 / lh a0,D_800D2D2C / lh v0,D_800C3EA8 / lb Red / mult / sw Red,16(sp) / lb Green / nop / sw ...; ours: lb Red / lh a0 / lw a1 / sw Red / lh v0 / lb Green / mult / sw ...); every other row is retail's and every remaining differing line is a branch offset that follows from the missing instruction. Read this round and confirmed UNRELATED: the unit's two closed walls are a narrowing trade (func_800A7064, sll/sra vs move) and a loop.c biv trade (func_800A8BF0, derived slot) - this park has neither, its residual is a call gather. Not source-reachable: expand_call's ordering (lever 'stack-arguments-are-expanded-before-the-register-argument-materialisation' carries the cc1_probe proof and this park's name), the unprototyped callee, the count/image locals, the tint locals (95.78), two permuter runs (won only by wrong code), and the preset axis (2.7.2 = 98.02 with retail's 300 insns but a different load order, cdk 73.08, 2.8.1 fails; the unit cannot move to 2.7.2 because eight matched functions drop below 100). Only a nop could be added and it has to sit where retail's does. CLOSED as unlinkable; no permuter run (below the 99% gate).
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc23", func_800A6AE8);
#else
void func_800A6AE8(void) {
    u8 *pFlag;
    u32 *pData;
    u8 *pRec;
    u8 *pMode;
    s32 i;
    s32 j;

    pFlag = &g_BattleColorTintPending;
    if (*pFlag == 0) {
        return;
    }
    if (g_BattleImageLoaded == 0) {
        return;
    }
    *pFlag = 0;
    memcpy(D_800D3608, g_BattleImageData, D_800D2D2C * D_800C3EA8 * 2);
    memcpy(g_BattleColorTintWork, g_BattleColorTintBase, 0x88);
    i = 0;
    pRec = g_BattleColorBlendWeight;
    pMode = pRec - 1;
    for (; i < 4; pRec += 6, pMode += 6, i++) {
        if (g_BattleColorTintParams[i * 6] == 0) {
            continue;
        }
        switch (*pMode) {
        case 0:
        case 1:
        case 2:
        case 3:
            func_80025D4C(D_800D2D2C * D_800C3EA8, D_800D3608, D_800D3608, D_800D3608,
                          g_BattleColorTintRed[i * 6], g_BattleColorTintGreen[i * 6], g_BattleColorTintBlue[i * 6],
                          *pMode, pRec[0]);
            break;
        case 4:
            func_80026F44(D_800D2D2C * D_800C3EA8, pRec[0], D_800D3608, g_BattleImageData);
            break;
        }
        pData = g_BattleColorTintWork;
        for (j = 0; j < 4; j++) {
            if (g_BattleSpriteRenderData != NULL) {
                BattleApplyColorTint((mem_addr)g_BattleSpriteRenderData + 0x173C + j * 0x24 + 4, i, (u8 *)pData++);
                BattleApplyColorTint((mem_addr)g_BattleSpriteRenderData + 0x173C + j * 0x24 + 0xC, i, (u8 *)pData++);
                BattleApplyColorTint((mem_addr)g_BattleSpriteRenderData + 0x173C + j * 0x24 + 0x14, i, (u8 *)pData++);
                BattleApplyColorTint((mem_addr)g_BattleSpriteRenderData + 0x173C + j * 0x24 + 0x1C, i, (u8 *)pData++);
                BattleApplyColorTint((mem_addr)g_BattleSpriteRenderData + 0x16DC + j * 0x18 + 4, i, (u8 *)pData++);
            } else {
                pData += 5;
            }
            if (g_BattlePartPrimBuffers != NULL) {
                BattleApplyColorTint((mem_addr)g_BattlePartPrimBuffers + 0x280 + j * 0x18 + 4, i, (u8 *)pData++);
            } else {
                pData += 1;
            }
        }
        for (j = 0; j < 2; j++) {
            if (g_BattlePartPrimBuffers != NULL) {
                BattleApplyColorTint((mem_addr)g_BattlePartPrimBuffers + 0x2E0 + j * 0x24 + 4, i, (u8 *)pData++);
                BattleApplyColorTint((mem_addr)g_BattlePartPrimBuffers + 0x2E0 + j * 0x24 + 0xC, i, (u8 *)pData++);
                BattleApplyColorTint((mem_addr)g_BattlePartPrimBuffers + 0x2E0 + j * 0x24 + 0x14, i, (u8 *)pData++);
                BattleApplyColorTint((mem_addr)g_BattlePartPrimBuffers + 0x2E0 + j * 0x24 + 0x1C, i, (u8 *)pData++);
            } else {
                pData += 4;
            }
        }
        BattleApplyColorTint(g_BattleColorSourceA, i, (u8 *)pData++);
        BattleApplyColorTint(g_BattleColorSourceB, i, (u8 *)pData);
    }
    LoadImage(&g_BattleImageRect, D_800D3608);
}
#endif












void BattleUploadAndFreeImageResources(void) {
    Temp8 *pRecord;
    RECT *pRect;
    s32 i;

    if (g_BattleImageLoaded != 0) {
        pRecord = g_BattleActors[31]->pTextures;
        for (i = 0; i < g_BattleActors[31]->numTextures; i++) {
            if (pRecord->isLoaded != 0) {
                pRecord->pSource = NULL;
            }
            pRecord++;
        }
        pRect = &g_BattleImageRect;
        LoadImage(pRect, g_BattleImageData);
        DrawSync(0);
        // the rect is the +0x28 member of the image record BattleFreeImageEntry takes
        BattleFreeImageEntry((u8 *)pRect - 0x28);
    }
    BattleCopyColorTintToRenderData();
    HeapFree(g_BattleColorTintBase);
    HeapFree(g_BattleColorTintWork);
}
// Parked, re-measured this round: 567 of retail's 569 instructions, 2268 bytes against
// 2276, frame 0x140 against retail's 0x130; objdiff 72.07%, which is an alignment artifact
// on a body this size - judge by instruction count, byte count and frame size.
// THE BODY IS lib_gear/main/main func_801E1A14's (twin_for 1.000: same 569 instructions,
// that unit has the same park).
// NEW THIS ROUND and kept, because it is the closer of the two: numSections declared s16
// instead of s32 (565 to 567 instructions, 2260 to 2268 bytes, frame 0x138 to 0x140,
// objdiff 71.13 to 72.07). The retail evidence for s16 is the tail, where numSections is
// read twice out of its home slot: lhu 0x18(sp) then sh for pEntry->numSections, and
// lw 0x18(sp) then sll/sra 16 for the blez count test - an HImode value in a word slot.
// That home slot is there with either declaration (0x20 here, 0x18 in retail), so the s16
// change does not move WHICH value is spilled, it only lowers the instruction count.
// REMAINING residual is allocation. Retail keeps pCur/pData/pIndex/&pPoints[i]/scale/
// rowBase/pSegments/pPointData in s0-s7+fp across the trail loop and spills only
// numSections; ours spills rowBase as well (home 0x18, nine lw per j iteration plus the
// two extra lw in the vx preheader) and keeps one more value live across SetPolyGT3 (11
// sw/lw pairs around each of the four calls against retail's 8). Both sides save the same
// ten registers (ra,fp,s0-s7), and the two accumulators in this body are exactly the
// nRow-in-memory-plus-a-walker shape retail compiles, so this is not a missing local.
// Dead ends already measured on this body, do not redo: s32 numSections (565/2260, frame
// 0x138); s16 parameter widths for texX/texY/texZ (s32 with the (s16) narrowing inline is
// required; the s16 version is 543 insns and a 0x138 frame); s16 locals texX16/texY16/
// texZ16 assigned once before the vx/vy loop; the ternary min for nSegs; hoisted nV0/nV1
// texture-row locals (collapses six mults per j to two); nRow = uRow + j instead of a
// separate accumulator; reading pEntry->pVectors[i] per j; rowStep = vSpan / (s16)nSegs.
// ROUND 638 (redo): un-parked and re-measured, so the numbers above are current - 72.07% /
// 2268 bytes / 567 insns / frame 0x140 against retail's 2276 / 569 / 0x130. Two facts this
// round that the note above lacked, both read off the two instruction streams:
// (1) THE MISSING CALLEE-SAVED REGISTERS ARE DECIDED AT THE TOP OF THE FUNCTION, and they are
//     texX/texY/texZ, not rowBase. Retail loads all three out of their incoming slots at ENTRY
//     (0x70BC/0x70C0/0x70C4, before the jal HeapChangeCurrentUser) so its vector-loop narrowing
//     at 0x7188 is sll/sra of live $s0/$s2/$s3 held across both calls. Ours hoists texZ only
//     ($16, `lw $16,344(sp)` in the entry block) and reloads texX/texY from the incoming slots in
//     the preheader, and it is on the other side of that trade that rowBase loses $s6 and homes at
//     0x18(sp): `lw $15,24(sp)` inside every point-loop iteration where retail has `addu v0,v0,s6`.
//     So the rowBase spill is the same trade, not an independent leak: the note's 'one more value
//     live' is texX+texY, spent to keep rowBase out of $s6.
// (2) THE LIVE COUNT ACROSS SetPolyGT3 IS 17 IN RETAIL AND 19 IN OURS. Retail keeps 9 saved
//     registers live there (j, $s1 poly, k, texY+rowStep*j in $s3, k*0x28, &unk4, nRow, pSeg,
//     texX+uStart in $fp) and spills 8 (rowStep*j, texY, nSegs, i, pCount, texX, uEnd, clut); ours
//     keeps 8 ($16-$23) and spills 11 ($3,$5,$6,$7,$8,$9,$10,$11,$12,$13,$14). The extra spilled
//     pseudos are precomputed texture coordinates and nRow+1: retail recomputes nRow+1 with a
//     fresh `addiu v1,s6,1` in EACH of the two segment bodies (0x7618 and 0x76E4) where ours keeps
//     it in a spilled register across both k loops (`sh $3,2($19)` twice, $3 saved at both calls),
//     and it forms texX+uEnd inside the k loop from the reloaded texX (addu v1,t2,t3) where ours
//     keeps it live. That is the count the earlier note could only describe qualitatively.
// Not attempted this round: a narrowing-at-the-top spelling (s16 locals assigned before
// HeapChangeCurrentUser) would move the sll/sra out of retail's preheader, so it cannot be retail's
// source even if it relieves the pressure; the leak is that no spelling measured so far makes gcc
// hoist the texX/texY LOADS past the two calls at all.
// ROUND 660 (redo): un-parked and re-measured under the unit preset - 72.07% / 2268 bytes / 567 insns /
// frame 0x140 against retail 2276 / 569 / 0x130, so the body below is the best measured one. Three axes
// closed this round, one compile each:
//   s32 numSections (retail homes it with a word copy, lw 0x14C / sw 0x18): 565 / 2260 / 71.13, WORSE,
//     and byte-identical to the lib_gear/main/main func_801E1A14 park - that twin IS the s32 spelling of
//     this body, so the two parks are one attempt, not two. s16 numSections (567) is the closer of them.
//   u16 nRaw (retail lhu 0x7254, and the only route to the andi 0xFFFF at 0x72B4): NEUTRAL, 567 / 2268 /
//     72.07 unchanged - confirms the lib_gear note that the mask is not reachable through the local type.
//   do { } while (0); between HeapChangeCurrentUser and the first HeapAlloc (block-boundary lever):
//     NEUTRAL, no instruction moved.
// The residual is one allocator decision, not a statement shape: ours keeps pCur, scale and texZ in
// callee-saved registers and homes rowBase (0x18) and numSections (0x20); retail keeps pCur, scale, texX,
// texY, texZ and rowBase in s1/s5/s0/s2/s3/s6 and homes only pEntry (0x10) and numSections (0x18).
// Retail loads texX/texY/texZ in the ENTRY block (0x70BC-0x70C4) but narrows them in the loop preheader
// (0x7188), so those loads are not a loop.c hoist and no spelling tried so far reaches them.
// ROUND 680 (redo): the body below is still the best-measured (72.07% / 2268 / 567 / frame 0x140), but
// the round found the frame and the stack map retail uses, which every earlier round missed. Three
// variants, one compile each, all from the parked body:
// 1. PARKED BODY: 72.07 / 2268 / 567 / frame 0x140.
// 2. numSections as s32 plus an s16 truncation local (`nSections = numSections;` used by the
//    `if (nSections > 0)` and the HeapAlloc size): 72.02 / 2268 / 567 / frame 0x138. The EVIDENCE for
//    s32 is retail's tail, all three uses truncating a WORD home to 16 bits: `lhu 0x18(sp); sh 0xA`
//    for the field store, `lw 0x18(sp); sll16; sra16; blez` for the test, and `sll $a0,$v0,4` reusing
//    that truncated value as the allocation size. That is why s16-in-the-signature reads 2 insns long
//    on the tail: gcc CSEs `numSections > 0` with the just-stored field and drops the truncation.
// 3. (2) + the point loop naming the vector with `pVector = &pEntry->pVectors[i];` per i instead of
//    the live `pVectors` local: 71.45 / 2268 / 567 / FRAME 0x130 AND RETAIL'S PARAM LAYOUT. The
//    evidence is retail's i loop, which loads `lw $a3,0x14(pEntry)` once per i (0x731C) and walks it
//    with two pointers at +0/+4 under the j loop, so pVectors is NOT live past the vx loop; our
//    `pVectors` local is the extra callee-saved pseudo that costs the frame slot and the rowBase
//    spill. With (2)+(3) the frame is retail's 0x130 and every stack slot lands where retail's does
//    except that numSections takes a register instead of retail's 0x18 word home, shifting the 12
//    param homes to 0x18..0x70. The score is 0.6 lower only because the remaining ~820 differing
//    lines are REGISTER RENAMES: retail's entry block is `lw s0,0x140 / lw s2,0x144 / lw s3,0x148`
//    (texX/texY/texZ into saved regs) + `move s6,a2` rowBase + `move s5,a3` scale, while ours assigns
//    s0=texZ, s1=pData, s2=pCur, s3=pPoints, s4=scale, s5=rowBase, s6=pPointData, fp=pCount. Same ten
//    saved registers, different assignment; (2)+(3) is the better base to continue from even though
//    its fuzzy number is 0.6 lower (objdiff's percentage is not monotone in the delta - judge by the
//    stack map). Both variants are 2 instructions short of retail's 569, in the tail.
// Also measured and WORSE: `pEntry->pVectors[i].vx` written inline in the j loop with no per-i local
// (62.47 / 2284 / 571) - loop.c does not hoist the field read, so it becomes three loads per j.
// ROUND 703 (redo, this tree). The parked body below is NEW and is the best base measured, even though
// objdiff reads LOWER than the old 72.07 park: judge by frame, byte count and differing-line count.
// Two changes against the old body (which was 567 insns / 2268 bytes / FRAME 0x140 / vars 256):
// (1) numSections is a 32-BIT parameter (retail homes it with a WORD copy at entry, lw 0x14C(sp) then
//     sw 0x18(sp)) and the tail tests and allocates from the FIELD, not the parameter,
//     "if (pEntry->numSections > 0) ... HeapAlloc(pEntry->numSections * sizeof(Misc23PartEntry), 0)":
//     that is what reproduces retail tail lw 0x18(sp) / sll 16 / sra 16 / blez / sll a0,v0,4.
// (2) the point loop names the vector with a per-i "pVector = &pEntry->pVectors[i]" local instead of the
//     live pVectors local, so pVectors dies at the end of the vector loop as retail pVectors must
//     (retail reloads it once, lw a3,0x14(pEntry), in the point-loop preheader and walks a3/a3+4 per i).
// MEASURED: 567 insns / 2268 bytes / objdiff 71.57 / 802 differing lines / FRAME 0x130 == retail and
// vars=248 == retail (.frame $sp,304,$31 # vars= 248, regs= 10/0, args= 16). The old body was 818
// differing lines at frame 0x140. So this body matches retail frame and stack size exactly.
// REMAINING RESIDUAL, one allocator decision: at entry retail loads texX/texY/texZ into s0/s2/s3 and
// keeps pCur s1, scale s5, rowBase s6; this body keeps texZ only ($16) and re-loads texX (lw 0x140) and
// texY (lw 0x144) from their incoming slots in the vector-loop preheader, with scale s4, rowBase s5,
// pCur s2. Retail then reuses s0/s2/s3 for nRaw/pData/pIndex, which is only possible because the three
// tex parameters die at the end of the vector loop.
// MEASURED THIS ROUND (the one spelling that reaches retail tex hand-out, and why it is not the source):
// splitting the reassigned offsets out of the parameters ("s32 texU, texV; texU = (tileX - pageX) * 4;"
// with the segment loop using texU/texV) ends the parameters live ranges at the vector loop, and the
// compile then loads lw s0,0x140 / lw s1,0x144 / lw s3,0x148 at entry - retail assignment (s1 where
// retail has s2 is the pCur shift). But it costs 8 frame bytes AND one instruction:
// 566 insns / 2264 bytes / FRAME 0x138 / vars 256 / objdiff 70.64. Retail stack map has no slot for
// those two values (every offset it touches is 0x10, 0x18, 0x20-0x78, 0x80, 0x88, 0x90, 0xA0, 0xA8,
// 0xE0, 0xE8-0x104, and vars is 248), so retail source reassigned the two parameters in place.
// So the residual is one sentence: gcc 2.6.0 hands this body ONE of the three tex parameters a
// callee-saved register instead of three, and the two missing instructions live in that prologue (plus
// the tail sll16/sra16 pair), not in the loops - the five HeapAllocs and sizes, the four failure tails,
// both div expansions, the sltu nSegs pick, both k-loop store orders and the eight section clears all
// agree instruction for instruction.
// ROUND 723 (redo): re-measured the parked body un-parked under the unit preset - 71.57 / 2268 bytes /
// 567 of retail's 569 insns / frame 0x130 / 802 differing lines, unchanged from round 703, so it is
// still the best base (same instruction and byte count, retail frame and vars). Three more spellings
// measured, none better. Its mult count is 5 against retail's 8 (retail recomputes rowStep*(j+1) after
// each SetPolyGT3 in the first k loop and both products in the second; loop.c turns ours into two
// strength-reduced givs, the two extra addu rowStep in the j-loop latch).
//   volatile u16 rowStep: 14.47 / 2320 / 580 and 11 mults. It does break the givs, but it re-loads
//     rowStep at every use, so the reloads cost far more than the three mults buy. That is not the route
//     to the missing products.
//   register s32 texX, register s32 texY, register s32 texZ on the parameters: 71.57 / 2268 / 567,
//     byte-identical to the parked body - gcc 2.6.0 ignores REG_USERVAR when it allocates here.
//   copies at entry (s32 texU/texV/texW assigned from texX/texY/texZ before HeapChangeCurrentUser, the
//     vector loop narrowing and using the copies): 71.57 / 2268 / 567, also byte-identical - gcc
//     coalesces the copies straight back into the parameters, so retail's entry loads at
//     0x70BC-0x70C4 remain unreachable from source.
// The twin lib_gear/main/main func_801E1A14 park (the s32-numSections spelling of this body, 565 / 2260
// / frame 0x138) reached the same wall from the other side. Residual unchanged: one allocator decision
// at entry.
// ROUND 762 (redo lane): body re-measured un-parked under XenoBattle260Div0 - 71.57 / 2268 bytes / 567 of
// retail's 569 / frame 0x130 / vars 248 / 802 differing lines, unchanged from rounds 703 and 723, so the
// note above is still accurate. Two measurements added:
//  - The residual is NOT allocation alone, it is the same loop.c mult-giv reduction as the lib_gear twin:
//    retail emits EIGHT mult/mflo pairs (three vector loop, one point loop, and four in the two segment
//    k loops - `mult a1,s0` rowStep*j and `mult a1,v0` rowStep*(j+1) recomputed after every SetPolyGT3),
//    this body emits FOUR. Its j-latch carries the two `addu <acc>,rowStep` givs instead. That accounts
//    for the 2-instruction size hole and for retail's ten-used-up saved registers, and it is why this
//    body's entry allocation cannot reach retail's (texX/texY/texZ in s0/s2/s3): the registers retail
//    frees by recomputing the products are the ones those parameters get.
//  - `s16 numSections` (instead of s32) DOES create retail's 0x18 home and puts tileX..clutY at retail's
//    0x20..0x48 and the six colours at 0x50..0x78 - but the home copy comes out as `lhu/sh` where retail
//    has `lw/sw`, the tail's two reads of the home CSE into one `lhu` where retail loads it twice
//    (lhu for the s16 field store, lw + sll16/sra16 for the test), and the frame goes 304 -> 312
//    (vars 248 -> 256): 70.69, 844 differing lines. Worse, so not the source.
//  - `(s16)` casts on the s32 parameter (field store, test and the HeapAlloc multiply) are collapsed by
//    gcc and measure byte-identical to the body: 71.57 / 2268 / 567. The s32 parameter is never homed, so
//    retail's `lw 0x14C(sp) / sw 0x18(sp)` pair stays unreachable from this spelling.
// UNTESTED LEAD (levers.md spill-a-word-store-read-back-with-lhu-is-one-spilled-si-pseudo, round 489):
// retail's `lw 0x14C(sp) / sw 0x18(sp)` pair is not an arg home and not reachable from the parameter -
// that lever's measured shape is `s32 copy = <the value>;` declared and initialised at the TOP of the
// function, whose spilled slot then reads back `lhu` where the use is a u16 rvalue (the s16 field store)
// and `lw` + `sll16`/`sra16` where the use is a narrowed s16 rvalue (the test and the HeapAlloc size).
// That is exactly retail's trio at 0x7860/0x786C, and declaring `s32 sections = numSections;` at the top
// with the tail reading `sections` is the one spelling this body has never been given. It will cost 8
// frame bytes on this body as it stands (the parked body's vars 248 already ends at 0x104 + tileX at
// 0x18, so the copy shifts tileX..clutY to retail's 0x20..0x48 and the colours to 0x50..0x78 and needs
// retail to be spending 8 bytes less somewhere else), so measure the tail and the frame together.
// Lead for the mult giv: break it with source, not with allocation - retail's four segment
// products are the *un-reduced* form, so any spelling that stops loop.c combining them (without either
// hoisting them out of the k loop or bringing back -fno-strength-reduce, both measured dead in the twin)
// should also hand texX/texY/texZ their registers.
// ROUND 772 (redo lane, this tree): NEW best base, measured LIVE. 71.27% / 2272 bytes / 568 of retail's 569 insns / FRAME 0x130 == retail / 801 differing lines, against the previous best 71.57 / 2268 / 567 / 0x130 / 802. objdiff reads 0.3 lower on register renames only; judge by size and structure. TWO structural facts found this round, both from retail's tail at 0x7860, and both now in the body:
// (1) the 0x18 slot is a SImode COPY OF THE PARAMETER: retail writes it with a WORD copy at entry (lw 0x14C(sp) / sw 0x18(sp)) and reads it back NARROW TWICE (lhu 0x18 for the u16 field store, lw 0x18 + sll16 + sra16 for the signed compare and the HeapAlloc size). That is lever round 489 spill-a-word-store-read-back-with-lhu-is-one-spilled-si-pseudo, the spelling this park note had carried as UNTESTED since round 723. Declaring 's32 sections;' + 'sections = numSections;' as the FIRST statement and using 'sections' for the field store makes the tail's third test and the alloc size land exactly as retail's. Measured derivations of it, all byte-identical or worse: 'u32 sections;' BYTE-IDENTICAL to s32 (71.27 / 2272 / 568), so the store's reload width is not the local's signedness.
// (2) the tail's pSections store belongs OUTSIDE the second test: retail has 'blez v0,.L800A7914' with 'sw a0,0x18(t6)' in the DELAY SLOT, i.e. the source stores pEntry->pSections = pSection right after the NULL check and then tests the field again. Moving the store out of the second if (it was inside) plus a do-while clear loop (retail's clear loop is a bottom-tested do-while: its guard 'lh v0,0xA' appears once at the top and once at the bottom) removed a DUPLICATED top test the old body had (569 -> the old for-loop spelling of the same body measured 569 / 2276 but with two top tests and the frame at 0x138).
// REMAINING RESIDUAL, all of it one item: the store's reload width (ours 'lw t7,152(sp); sh', retail 'lhu t5,24(sp); sh') plus the register assignment it then cascades into. That is the ONLY instruction the body is short. Everything else in the tail now agrees: the bnez/NULL path, 'sh zero,10', the do-while with addiu 0x10, both 'lh v0,10' guards, the .L800A7908 pSections = NULL arm and the whole epilogue.
// The body's slot for the copy is still 0x98, not retail's 0x18 (retail's 0x18 is the assign_parms home of the parameter, first in arg order, so retail's compiler homed numSections while ours homes only the 12 narrow params). The entry block therefore differs by that one slot and by the still-unclosed register wall the older notes describe at length (texX/texY reloaded in the preheader instead of held in s0/s2, pCur spilled around HeapAlloc/GetTPage, and the four missing segment mults). None of those were re-attacked this round. Note 's32 sections' at the top costs 8 frame bytes ONLY in the for-loop spelling; with the do-while tail the frame is retail's 0x130.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc23", func_800A7064);
#else
void func_800A7064(Misc23Block *pEntry, u16 *pCur, s32 rowBase, s32 scale, s32 texX, s32 texY, s32 texZ,
                   s32 numSections, s16 tileX, s16 tileY, s16 uSpan, s16 vSpan, s16 clutX, s16 clutY, u8 red0,
                   u8 green0, u8 blue0, u8 red1, u8 green1, u8 blue1) {
    SVECTOR *pVectors;
    SVECTOR *pVector;
    Misc23TrailPoint **pPoints;
    Misc23TrailPoint *pPointData;
    Misc23TrailPoint *pPoint;
    Misc23TrailSegment *pSegments;
    Misc23TrailSegment *pSeg;
    Misc23PartEntry *pSection;
    POLY_GT3 *pPoly;
    u16 *pCount;
    u16 *pData;
    u8 *pIndex;
    s16 pageX;
    s16 pageY;
    u16 tpage;
    u16 clut;
    u16 rowStep;
    s16 uStep;
    u16 nSegs;
    s32 nRaw;
    s32 uStart;
    s32 uEnd;
    s32 uRow;
    s32 nRow;
    s32 sections;
    s32 i;
    s32 j;
    s32 k;
    sections = numSections;
    pEntry->numVectors = *pCur++;
    pEntry->numSegments = *pCur++ << 1;
    HeapChangeCurrentUser(HEAP_USER_MASA, NULL);
    pVectors = HeapAlloc(pEntry->numVectors * sizeof(SVECTOR), 0);
    if (pVectors == NULL) {
        pEntry->pVectors = NULL;
        return;
    }
    pEntry->pVectors = pVectors;

    for (i = 0; i < pEntry->numVectors; i++) {
        pVectors[i].vx = (*pCur++ + (s16)texX) * scale / 4096;
        pVectors[i].vy = (*pCur++ + (s16)texY) * scale / 4096;
        pVectors[i].vz = (*pCur++ + (s16)texZ) * scale / 4096;
    }

    nRaw = pCur[pEntry->numVectors];
    pEntry->numPoints = nRaw + pEntry->numVectors;

    pPoints = HeapAlloc(pEntry->numVectors * sizeof(Misc23TrailPoint *), 0);
    if (pPoints == NULL) {
        pEntry->pVectors = NULL;
        HeapFree(NULL);
        return;
    }
    pEntry->pPoints = pPoints;

    pData = pCur + pEntry->numVectors + 1;
    pIndex = (u8 *)(pData + nRaw);
    pPointData = HeapAlloc(pEntry->numPoints * sizeof(Misc23TrailPoint), 0);
    if (pPointData == NULL) {
        HeapFree(NULL);
        pEntry->pVectors = NULL;
        HeapFree(pEntry->pPoints);
        return;
    }

    pPoint = pPointData;
    pCount = pCur;
    for (i = 0; i < pEntry->numVectors; i++) {
        pPoints[i] = pPoint;
        pVector = &pEntry->pVectors[i];
        for (j = 0; j < *pCount; j++) {
            pPoint->unk0 = *pData++ * scale / 4096;
            pPoint->unk2 = *pIndex++ + rowBase;
            pPoint->x = pVector->vx;
            pPoint->y = pVector->vy;
            pPoint->z = pVector->vz;
            pPoint++;
        }
        pPoint->unk0 = 0;
        pPoint->unk2 = 0;
        pPoint->x = pVector->vx;
        pPoint->y = pVector->vy;
        pPoint->z = pVector->vz;
        pPoint++;
        pCount++;
    }

    pSegments = HeapAlloc(pEntry->numSegments * sizeof(Misc23TrailSegment), 0);
    if (pSegments == NULL) {
        HeapFree(NULL);
        pEntry->pVectors = NULL;
        HeapFree(pEntry->pPoints);
        HeapFree(pPointData);
        return;
    }
    pEntry->pSegments = pSegments;

    pageX = tileX / 64 * 64;
    pageY = tileY / 256 * 256;
    tpage = GetTPage(0, 1, pageX, pageY);
    clut = GetClut(clutX, clutY);
    texX = (tileX - pageX) * 4;
    texY = tileY - pageY;
    uStep = uSpan / (pEntry->numVectors - 1);
    uStart = 0;
    uEnd = uStep;
    uRow = 0;

    pCount = pCur;
    pSeg = pSegments;
    for (i = 0; i < pEntry->numVectors - 1; i++) {
        nSegs = pCount[1];
        if (pCount[0] < nSegs) {
            nSegs = pCount[0];
        }
        rowStep = vSpan / nSegs;
        nRow = uRow;
        for (j = 0; j < nSegs; j++) {
            pSeg->unk0 = nRow;
            pSeg->unk4 = nRow + 1;
            pSeg->unk2 = nRow + *pCount + 1;
            for (k = 0; k < 2; k++) {
                pPoly = &pSeg->polys[k];
                SetPolyGT3(pPoly);
                pPoly->tpage = tpage;
                pPoly->u0 = texX + uStart;
                pPoly->v0 = texY + rowStep * j;
                pPoly->clut = clut;
                pPoly->v1 = texY + rowStep * j;
                pPoly->u2 = texX + uStart;
                pPoly->u1 = texX + uEnd;
                pPoly->v2 = texY + rowStep * (j + 1);
            }
            pSeg++;
            pSeg->unk0 = nRow + *pCount + 1;
            pSeg->unk4 = nRow + 1;
            pSeg->unk2 = nRow + *pCount + 2;
            for (k = 0; k < 2; k++) {
                pPoly = &pSeg->polys[k];
                SetPolyGT3(pPoly);
                pPoly->tpage = tpage;
                pPoly->u0 = texX + uEnd;
                pPoly->u1 = texX + uEnd;
                pPoly->clut = clut;
                pPoly->u2 = texX + uStart;
                pPoly->v0 = texY + rowStep * j;
                pPoly->v1 = texY + rowStep * (j + 1);
                pPoly->v2 = texY + rowStep * (j + 1);
            }
            pSeg++;
            nRow++;
        }
        uStart += uStep;
        uEnd += uStep;
        uRow += pCount[0] + 1;
        pCount++;
    }

    pEntry->red0 = red0;
    pEntry->green0 = green0;
    pEntry->blue0 = blue0;
    pEntry->red1 = red1;
    pEntry->green1 = green1;
    pEntry->blue1 = blue1;
    pEntry->numSections = sections;
    if (pEntry->numSections > 0) {
        pSection = HeapAlloc(pEntry->numSections * sizeof(Misc23PartEntry), 0);
        if (pSection == NULL) {
            pEntry->numSections = 0;
        }
        pEntry->pSections = pSection;
        if (pEntry->numSections > 0) {
            i = 0;
            do {
                pSection[i].unk0 = 0;
                pSection[i].unk2 = 0;
                pSection[i].unk4 = 0;
                pSection[i].unk6 = 0;
                pSection[i].x = 0;
                pSection[i].y = 0;
                pSection[i].z = 0;
                pSection[i].radius = 0;
                i++;
            } while (i < pEntry->numSections);
        }
    } else {
        pEntry->pSections = NULL;
    }
}
#endif










// Swings the trail points of one model list entry, keeps them out of its spheres,
// then lights and draws the triangles between them.
void func_800A7948(Misc23Block *pEntry, SVECTOR *pVec, MATRIX *pMatrix, u_long *pOt, s32 bufferIndex, s32 scale,
                   s16 groundY) {
    VECTOR d;
    SVECTOR normal;
    VECTOR a;
    VECTOR b;
    VECTOR c;
    SVECTOR unused; // never read; its 8 bytes are part of the frame
    CVECTOR color;
    s32 flag;
    s32 opz;
    s32 otz;
    Misc23TrailPoint *pPoint;
    Misc23TrailSegment *pSeg;
    Misc23PartEntry *pSection;
    s32 i;
    s32 len;
    s16 radius;

    if (pEntry->pVectors == NULL) {
        return;
    }
    color.cd = pEntry->pSegments->polys[0].code;
    for (i = 0; i < pEntry->numVectors; i++) {
        for (pPoint = pEntry->pPoints[i]; pPoint->unk0 != 0; pPoint++) {
            d.vx = pPoint[1].x - pPoint->x + pVec->vx;
            d.vy = pPoint[1].y - pPoint->y + pVec->vy + pPoint->unk2;
            d.vz = pPoint[1].z - pPoint->z + pVec->vz;
            len = SquareRoot0(d.vx * d.vx + d.vy * d.vy + d.vz * d.vz);
            if (len != 0) {
                d.vx = (d.vx << 8) / len;
                d.vy = (d.vy << 8) / len;
                d.vz = (d.vz << 8) / len;
            } else {
                d.vx = 0;
                d.vy = 0;
                d.vz = 0;
            }
            pPoint[1].x = pPoint->x + pPoint->unk0 * d.vx * scale / 0x100000;
            pPoint[1].y = pPoint->y + pPoint->unk0 * d.vy * scale / 0x100000;
            pPoint[1].z = pPoint->z + pPoint->unk0 * d.vz * scale / 0x100000;
            if (groundY < pPoint[1].y) {
                pPoint[1].y = groundY;
            }
            for (flag = 0, pSection = pEntry->pSections; flag < pEntry->numSections; flag++, pSection++) {
                d.vx = pPoint[1].x - pSection->x;
                d.vy = pPoint[1].y - pSection->y;
                d.vz = pPoint[1].z - pSection->z;
                len = SquareRoot0(d.vx * d.vx + d.vy * d.vy + d.vz * d.vz);
                radius = pSection->radius * scale / 4096;
                if (len < radius) {
                    if (len != 0) {
                        d.vx = pSection->x + radius * d.vx / len;
                        d.vy = pSection->y + radius * d.vy / len;
                        d.vz = pSection->z + radius * d.vz / len;
                    } else {
                        d.vx = pSection->x;
                        d.vy = pSection->y;
                        d.vz = pSection->z;
                    }
                    d.vx -= pPoint->x;
                    d.vy -= pPoint->y;
                    d.vz -= pPoint->z;
                    len = SquareRoot0(d.vx * d.vx + d.vy * d.vy + d.vz * d.vz);
                    if (len != 0) {
                        d.vx = (d.vx << 8) / len;
                        d.vy = (d.vy << 8) / len;
                        d.vz = (d.vz << 8) / len;
                    } else {
                        d.vx = 0;
                        d.vy = 0;
                        d.vz = 0;
                    }
                    pPoint[1].x = pPoint->x + pPoint->unk0 * d.vx * scale / 0x100000;
                    pPoint[1].y = pPoint->y + pPoint->unk0 * d.vy * scale / 0x100000;
                    pPoint[1].z = pPoint->z + pPoint->unk0 * d.vz * scale / 0x100000;
                }
            }
        }
    }

    pPoint = pEntry->pPoints[0];
    for (i = 0; i < pEntry->numPoints; pPoint++, i++) {
        pPoint->numNormals = 0;
        pPoint->nx = 0;
        pPoint->ny = 0;
        pPoint->nz = 0;
    }

    pSeg = pEntry->pSegments;
    pPoint = pEntry->pPoints[0];
    for (i = 0; i < pEntry->numSegments; i++, pSeg++) {
        a.vx = pPoint[pSeg->unk0].x - pPoint[pSeg->unk2].x;
        a.vy = pPoint[pSeg->unk0].y - pPoint[pSeg->unk2].y;
        a.vz = pPoint[pSeg->unk0].z - pPoint[pSeg->unk2].z;
        b.vx = pPoint[pSeg->unk0].x - pPoint[pSeg->unk4].x;
        b.vy = pPoint[pSeg->unk0].y - pPoint[pSeg->unk4].y;
        b.vz = pPoint[pSeg->unk0].z - pPoint[pSeg->unk4].z;
        gte_ldopv1_gpr(&a);
        gte_ldopv2(&b);
        gte_nop();
        gte_nop();
        gte_op0_b();
        gte_stlvnl(&c);
        c.vx /= 8;
        c.vy /= 8;
        c.vz /= 8;
        VectorNormal(&c, &a);
        pPoint[pSeg->unk0].nx += a.vx;
        pPoint[pSeg->unk0].ny += a.vy;
        pPoint[pSeg->unk0].nz += a.vz;
        pPoint[pSeg->unk0].numNormals++;
        pPoint[pSeg->unk2].nx += a.vx;
        pPoint[pSeg->unk2].ny += a.vy;
        pPoint[pSeg->unk2].nz += a.vz;
        pPoint[pSeg->unk2].numNormals++;
        pPoint[pSeg->unk4].nx += a.vx;
        pPoint[pSeg->unk4].ny += a.vy;
        pPoint[pSeg->unk4].nz += a.vz;
        pPoint[pSeg->unk4].numNormals++;
    }

    pPoint = pEntry->pPoints[0];
    for (i = 0; i < pEntry->numPoints; i++, pPoint++) {
        pPoint->nx /= pPoint->numNormals;
        pPoint->ny /= pPoint->numNormals;
        pPoint->nz /= pPoint->numNormals;
    }

    SetRotMatrix(pMatrix);
    SetTransMatrix(pMatrix);
    pSeg = pEntry->pSegments;
    pPoint = pEntry->pPoints[0];
    for (i = 0; i < pEntry->numSegments; i++) {
        gte_ldv3((SVECTOR *)&pPoint[pSeg->unk0].x, (SVECTOR *)&pPoint[pSeg->unk2].x,
                 (SVECTOR *)&pPoint[pSeg->unk4].x);
        gte_rtpt();
        flag = 0;
        gte_stflg(&flag);
        if (!(flag & 0x40000)) {
            gte_nclip();
            gte_stopz(&opz);
            gte_stsxy3(&pSeg->polys[bufferIndex].x0, &pSeg->polys[bufferIndex].x1, &pSeg->polys[bufferIndex].x2);
            gte_nop();
            gte_nop();
            gte_avsz3_b();
            gte_stotz(&otz);
            otz >>= g_GfxOTDepthShift;
            if (opz < 0) {
                color.r = pEntry->red0;
                color.g = pEntry->green0;
                color.b = pEntry->blue0;
                normal.vx = pPoint[pSeg->unk0].nx;
                normal.vy = pPoint[pSeg->unk0].ny;
                normal.vz = pPoint[pSeg->unk0].nz;
            } else {
                color.r = pEntry->red1;
                color.g = pEntry->green1;
                color.b = pEntry->blue1;
                normal.vx = -pPoint[pSeg->unk0].nx;
                normal.vy = -pPoint[pSeg->unk0].ny;
                normal.vz = -pPoint[pSeg->unk0].nz;
            }
            gte_ldv0(&normal);
            gte_ldrgb(&color);
            gte_nop();
            gte_nop();
            gte_nccs_b();
            gte_strgb(&pSeg->polys[bufferIndex].r0);
            if (opz < 0) {
                normal.vx = pPoint[pSeg->unk2].nx;
                normal.vy = pPoint[pSeg->unk2].ny;
                normal.vz = pPoint[pSeg->unk2].nz;
            } else {
                normal.vx = -pPoint[pSeg->unk2].nx;
                normal.vy = -pPoint[pSeg->unk2].ny;
                normal.vz = -pPoint[pSeg->unk2].nz;
            }
            gte_ldv0(&normal);
            gte_nop();
            gte_nop();
            gte_nccs_b();
            gte_strgb(&pSeg->polys[bufferIndex].r1);
            if (opz < 0) {
                normal.vx = pPoint[pSeg->unk4].nx;
                normal.vy = pPoint[pSeg->unk4].ny;
                normal.vz = pPoint[pSeg->unk4].nz;
            } else {
                normal.vx = -pPoint[pSeg->unk4].nx;
                normal.vy = -pPoint[pSeg->unk4].ny;
                normal.vz = -pPoint[pSeg->unk4].nz;
            }
            gte_ldv0(&normal);
            gte_nop();
            gte_nop();
            gte_nccs_b();
            gte_strgb(&pSeg->polys[bufferIndex].r2);
            addPrim(&pOt[otz], &pSeg->polys[bufferIndex]);
            pSeg++;
        }
    }
}

void BattleFreeModelListEntryBuffers(Misc23Block *pBlock) {
    if (pBlock->pVectors != NULL) {
        HeapFree(pBlock->pVectors);
        // the point block is reached through the first run pointer into it
        HeapFree(pBlock->pPoints[0]);
        HeapFree(pBlock->pPoints);
        HeapFree(pBlock->pSegments);
        if (pBlock->pSections != NULL) {
            HeapFree(pBlock->pSections);
        }
        pBlock->pVectors = NULL;
    }
}

void BattleInitializeStage(void) {
    u8 *pBuf;
    s32 i;
    s32 j;
    u32 *pWord;
    s32 blockPoolSize;

    pBuf = g_BattleBlockPool;
    g_BattleActorStepTimer = 0;
    g_BattleTweenVectorAngle = 0;
    g_BattleExtraMatrixFlag = 0;
    g_BattleActorSwitchFlag = 0;
    g_BattleShadeAngle = 0;
    blockPoolSize = g_BattleStageData->blockPoolSize;
    g_BattleStateBit = 1;
    BattleCreateBlockPool(pBuf, blockPoolSize);
    BattleCreateSpritePool(g_BattleSpritePool, g_BattleStageData->spritePoolSize);
    BattleClearBlockSlots();
    j = 0x1F;
    // clears the 0x80 bytes of slot parameter words that end at g_BattleImageList
    pWord = (u32 *)&g_BattleImageList;
    for (; j >= 0; j--) {
        *pWord = 0;
        pWord--;
    }
    // 20 entries
    for (i = 19; i >= 0; i--) {
        D_800C3ACC[i].pParts = NULL;
    }
    for (i = 0x14; i >= 0; i -= 0x14) {
        *(u16 *)(D_800D330A + i) = 0;
    }
}
// The two resolved archive buffers func_800A979C hands func_800A8BF0. Both open
// with a count of relocatable words that ResolveArchiveEntryPointers fixes, then
// the blocks those words point at.
typedef struct {
    /* 0x0 */ u32 pointerCount;
    /* 0x4 */ void **ppParts; // [1] is the part block func_800AA898 takes, [2] its address
    /* 0x8 */ Temp8 *pSoundBank; // whose +8 SEDS entry becomes the actor's sound bank 1
} Misc23PartBuffer;

typedef struct {
    /* 0x0  */ u32 pointerCount;
    /* 0x4  */ u8 *pImage; // the model image func_8002DDE4 is given
    /* 0x8  */ u8 *pFile; // the model file the actor keeps its own copy of
    /* 0xC  */ u8 *pFileEnd; // its end, and the entries BattleCreateModelSkeleton walks
    /* 0x10 */ void **ppBlocks; // [1] the model header, [2...] one block per model list entry
} Misc23ModelBuffer;

// The model record a model buffer's ppBlocks[1] points at: the actor's size, the
// command it starts with, how many of each sub-record it carries, and then the
// variable-length part stream the model list entries are unpacked from.
typedef struct {
    /* 0x00 */ u16 unk0;
    /* 0x02 */ u16 height;
    /* 0x04 */ u16 width;
    /* 0x06 */ u16 depth;
    /* 0x08 */ s16 unk8; // scaled by the stage's modelScale to give the actor's scale
    /* 0x0A */ u8 command;
    /* 0x0C */ u16 flags; // copied into the actor's flags4A
    /* 0x0E */ u8 numEntries;
    /* 0x0F */ u8 padF;
    /* 0x10 */ u8 numTextures;
    /* 0x11 */ u8 pad11;
    /* 0x12 */ u8 numModelListEntries;
    /* 0x13 */ u8 pad13;
    /* 0x14 */ u16 data[1]; // the part stream: one variable-length record per model list entry
} Misc23ModelHeader;

#define BATTLE_ACTOR_ARRAY_COUNT 32
#define BATTLE_MODEL_SLOT_COUNT 20
extern s32 D_800C3B6C;
extern u8 *D_800C3B70;
extern u8 D_800C3EB7[];
extern void ResolveArchiveEntryPointers(u32 *);
extern void func_80030988(s16, s16, s32, s32);
extern void func_8002DDE4(void *, s16, s16, s16, s16, s16, s16);
extern void func_800A7064(Misc23Block *, u16 *, s32, s32, s32, s32, s32, s32, s16, s16, s16, s16, s16, s16, u8,
                          u8, u8, u8, u8, u8);
extern void func_800AA898(BattleActor *, u8 *, void *, void *);
extern BattleModelPartList *BattleInitializeMesh(u8 *, BattleModelPartList *);
extern BattleSprite *BattleCreateModelSkeleton(void *, void *, s32, s32, s16, s16, s16, s16);
extern s32 ModelFileTrimHeapBlock(void *);
extern s32 ModelUnresolvePointers(void *);
extern s32 SoundFindSedsEntry(void *, s16);
extern void SoundAddSedsEntry(void *);
extern void BattleAllocActorEntryArray(BattleActor *);
extern void BattleSnapActorToGround(BattleActor *);

// ROUND 674 (best): 93.96% / 2380 bytes / 595 instructions against retail's 2384 / 596.
// The ONE remaining size hole is the mode argument, and it is a signed-extension, not a
// comparison: with `u16 mode` and the SELF-REFERENTIAL compare
//     mode = 0; if ((flags & 0x40) == 0) { mode = 1; mode = (pActor->flags4A & 0x4) < mode; }
// cc1 now emits retail's `andi v0,v0,0x4 / sltiu v0,v0,1` (that `u16` destination + the
// self-compare is the lever d-combine-folds-mask-eq-zero, round 424/590) - 93.41 -> 93.96,
// 459 -> 457 differing lines - but it writes `sltiu v0` and passes `move a1,v0`, where
// retail has `sltiu s4,v0,1` then `sll a1,s4,0x10 / sra a1,a1,0x10`: gcc PROVES the joined
// 0/1 value's range, so the sign extension to the call's s16 argument is free, and retail's
// pseudo reached global-alloc with an unproven HImode range. Same wall as lib_gear's
// func_801E742C (levers.md e-a-sign-extend-pair-implied-by-casts, round 590): no declaration
// of the destination reaches it. `s16 mode` gives `slti` (signed) instead of `sltiu`, and a
// `s32 sel` intermediate for the self-compare drops the sltiu back to `slti` (93.65 both).
// Since the body is 4 bytes SHORT it cannot link, so this stays a park.
// What closed 90.05 -> 93.41 (round 654): the scan loop as a goto loop (kills the peel), and
// the pModelSource `&&` form. Earlier rounds kept here for the shapes they measured dead:
// 90.05% (unit preset: gcc 2.6.0 -G0 --expand-div), 2400 bytes / 600 instructions
// against retail's 2384 / 596.
// WHAT CLOSED 89.84 -> 90.05 (round 507), keep it: the first HeapAlloc's result went
// through the `pModelFile` local, which the final block REASSIGNS, so that one pseudo
// needed a callee-saved register for the whole function. Retail keeps nothing there
// (`jal HeapAlloc / move a0,v0 / sw a0,D_800C3B70 / jal memcpy`), i.e. the source stores
// the call's result straight into D_800C3B70 and hands the global to memcpy. Dropping
// the local: 2404 -> 2400 bytes, 601 -> 600 instructions.
// Register map, ours vs retail - this IS the residual, everything else is a register name:
//   retail s0 pFileEnd | s1 pHeader     | s2 pModelBuffer | s3 pActor  | s4 mode
//          s5 pImage   | s6 pFile       | s7 pSpawnPos    | s8 flags
//   ours   s0 pFileEnd | s1 pModelBuffer| s2 pActor      | s3 pImage  | s4 pFile
//          s5 pSpawnPos| s6 mode        | s7 pHeader      | s8 flags
// (the notes' old map was wrong about ours). Retail's pHeader outranks pModelBuffer in
// global-alloc's order and ours ranks it last; retail then reuses $s2 for the poly loop's
// actor copy where we reuse $s1, and so on down the line. Both hold the same COUNT of
// long-lived values (8 plus flags in $s8, with ppBlocks spilled to 0x80(sp) in both).
// Measured in round 507 and NOT the cause: the emission order of the pHeader/pImage/pFile/
// pFileEnd loads (90.04, identical registers - the ranking decides, not the order), and
// the `for (;;) { if (...) break; if (++i >= N) break; }` loop shape (byte-identical).
// ppBlocks written as a re-read of pModelBuffer->ppBlocks at both sites instead of a
// local is 87.38 / 2420: retail's 0x80(sp) slot is a genuinely spilled LOCAL, keep it.
// WHAT CLOSED 84.71 -> 89.73 this round, keep it: the early block holds TWO VALUES IN
// LOCALS ACROSS CALLS - `u8 **ppParts = pPartBuffer->ppParts;` used by both
// ResolveArchiveEntryPointers calls, and `Temp8 *pSoundBank = pPartBuffer->pSoundBank;`
// assigned AFTER them and used by the pStart/pResult test and both SEDS calls. Retail
// keeps ppParts in $s1 and pSoundBank in $s0, and writing them as plain re-reads of the
// struct makes gcc reload pPartBuffer->ppParts twice. The extra long-lived locals also
// flip the allocation the old note called unreachable: pPartBuffer now spills to 0x58
// (retail's `sw a2,88(sp)`, six reloads) and the flags word is copied by `move s8,s0`
// into $s8 with five `andi v0,s8,...` tests, exactly retail. `s16 mode` (was s32) is
// worth 0.11 more.
// Remaining size, by jal-anchored instruction index (orig vs ours): equal at memcpy,
// +4 at BattleInitializeMesh, +5 from SetPolyFT4 on. So:
// (1) +4, the D_800C3B6C scan. Retail tests at the top and falls into the head; cc1
//     forwards the `D_800C3B6C = 0` store and PEELS the first test as
//     `lw v0,D_800C3ACC+0` before the head. Tried and BYTE-IDENTICAL: the
//     `while (cond && ++i < COUNT)` form, so this is not the loop spelling.
// (2) +1, the poly preamble (ours has no `move s4,zero` for mode, so the +1 is elsewhere
//     in that block; retail's 6-instruction preamble is 5 here).
// (3) -1, the mode computation: retail does `andi 0x4` + `sltiu s4,v0,1` into a 16-bit
//     pseudo and then `sll a1,s4,0x10 / sra` to pass it; ours emits
//     `srl 2 / xori 1 / andi a1,v0,1` straight into the argument register.
//     `!(flags4A & 4)` is byte-identical to `(... & 4) == 0`, so the sltiu is not a
//     spelling of the comparison.
// (4) -1, pModelSource: retail has two `bnez` to ONE out-of-line `sw zero,172(s3)`; ours
//     if-converts and leaves a dead `move s3,zero`. `if ((flags & 4) || (flags & 0x80))`
//     is byte-identical to the if/else-if pair.
// What is left is hand-out order, not pressure: see the register map at the top.
// Preset ruled out on this body with try_flags.sh: 2.7.2 -G0 89.08, 2.7.2-cdk -G0
// 77.34, 2.6.0 -O3 89.84 (identical), -O1 60.76.
// ROUND 520 re-measured 90.05% / 2400 bytes / 600 insns and closed two more axes:
// - the loop shape is NOT the +4. Three spellings measure byte-identical on this body: the
//   `while (cond) { if (++i >= N) break; }` above, the retail-CFG `do { if (ptr == NULL)
//   break; } while (++i < N);`, and `for (;;) { if (ptr == NULL) break; if (++i >= N) break; }`.
//   gcc 2.6.0 always peels the entry test into the block after the `D_800C3B6C = 0` store
//   (constant-addressed `lw`) and rotates the null test into the back edge; retail tests at
//   the loop top and falls into the head, so retail's source could not be re-expressed here.
// - the LOCAL DECLARATION ORDER is dead too: reordering the locals into retail's rank order
//   (pHeader, pActor, mode, pImage, pFile, pFileEnd first) is byte-identical at 90.05.
// Permuter (4 min, -j 2, from this body): base 6644 -> best 5970, three edits. Measured
// separately: the `new_var = pHeader;` alias (used for the flags4A store) ALONE is 89.38 /
// 2416 bytes, and the inverted `if (!((flags & 4) || (flags & 0x80)))` is provably identical
// (see (4) above). The third edit is the find: `mode = 0xFE;` before the poly UV stores, with
// `u1`/`v2`/`u3` storing `mode`, measures 90.26% / 2404 bytes / 601 insns / 465 differing
// lines - one instruction MORE and 19 differing lines FEWER. It is not shippable source (it
// reuses `mode` for a UV constant), but it proves `mode`'s LIVE LENGTH is load-bearing: the
// pseudo it makes lives across the mesh/skeleton calls and the whole hand-out moves toward
// retail's map. That is the axis to permute from next, not declaration order.
// ROUND 533 re-unparked and re-measured this body: 90.05% / 2400 bytes / 600 instructions,
// i.e. the note below is not stale and the body still compiles. Two NEW spellings on the
// mode axis, both 603 instructions / 2412 bytes / 89.93% / 490 differing lines, worse:
//   if ((flags & 0x40) == 0) { mode = ...; } else { mode = 0; }   and the one-statement
//   ternary  mode = (flags & 0x40) ? 0 : (pActor->flags4A & 0x4) == 0;
// are byte-identical to each other and both make cc1 emit srl 2 / xori 1 / andi 1 plus a dead
// move v0,zero and a move a1,v0. So the default-before-if form above is the best one, and the
// round-521 "default into the else arm" lever does NOT hold for this body.
// WHY mode IS THE HAND-OUT, read off retail own stream: retail sltiu s4,v0,1 then
// sll a1,s4,0x10 / sra a1,a1,0x10 says mode is a 16-bit variable that SURVIVES A CALL - it is
// given a callee-saved register for a two-reference pseudo whose def and use are in one block -
// and retail then reuses that same $s4 for the poly loop counter (move s4,zero, addiu s4,s4,1).
// Ours folds mode into $a1, so every poly-loop constant sits one register lower (ours 0xB8 /
// 0xFE / 0xC0 in $s4/$s5/$s6 against retail $s5/$s6/$s7) and $s7 falls to pHeader where retail
// has it in $s1. The only source that would make mode call-crossing-live is one that uses it
// after func_8002DDE4, and nothing in the body does: that is the blocker, not a spelling.
// ROUND 544 re-measured 90.05% / 2400 bytes / 600 instructions (the parked body is live and
// correct). Two NEW spellings on the +4 scan hole (1) above, both trying to stop cc1 forwarding
// the `D_800C3B6C = 0` store into the loop's entry test, both WORSE:
//   `extern volatile s32 D_800C3B6C;`           -> 89.44 / 2420 bytes / 605 insns. It does
//   remove the peeled `lw D_800C3ACC` entry test but the volatile increment and the two later
//   reads re-load around every store, +5 net.
//   `D_800C3ACC[*(volatile s32 *)&D_800C3B6C]` (volatile read in the test only) -> 89.77 /
//   2412 / 603. The peel is gone and the loop is entered by `j <head>`, but cc1 then keeps the
//   incremented index in a register the loop test cannot use, +3 net.
// So the scan's +4 is reachable only by a source that blocks the forward AND keeps the other
// three holes; with the register hand-out also unreachable (above) this function is a park.
// ROUND 632 re-measured 90.05% / 2400 bytes / 600 insns (park live, still compiles). One more spelling on
// the mode hole, byte-identical to the parked body:
//   mode = (u_int)(pActor->flags4A & 0x4) < 1;   (the unsigned compare that would give retail's sltiu)
// cc1 still canonicalises it into the retail-absent `srl 2 / xori 1 / andi 0x1`, because the result is
// materialised in HImode (mode is s16) and gcc then PROVES the range. That is also why ours has no sll/sra
// sign-extension pair before the call where retail has one (ours is -2 there, +4 at the scan), so the
// sltiu + sll/sra shape is not reachable from a comparison spelling here: retail's mode pseudo reached
// global-alloc with an unproven HImode range. 90.05% is this function's park.
// ROUND 654 re-ran this park from scratch and closed three holes the notes below called unreachable. Best now 93.41 percent / 2380 bytes / 595 insns (retail 2384 / 596).
// (a) THE SCAN LOOP (the old +4 and the peel): the while form let cc1 forward D_800C3B6C = 0 into the entry test and ROTATE the loop (a peeled lw v0,D_800C3ACC before the store, null test at the bottom). Spelled as a goto loop - scanModelSlot: if (arr[idx].pParts == NULL) goto done; if (++idx < 20) goto scanModelSlot; done: - there is no NOTE_INSN_LOOP_BEG, loop.c hoists nothing, and cc1 emits retail's unrotated top-test loop instruction for instruction (sw zero / lbl: lw / sll / lw+at / beqz / addiu / sw / slti / bnez). Same lever as levers.md loop-hoist, here against a PEEL.
// (b) blockSize = pFileEnd - pFile moved to the TOP of the if ((flags and 1) == 0) block: retail's subu s2,s0,s6 is the fill of the beqz in front of func_80030988, so it is computed before the mode block and lives across the func_8002DDE4 call. Retail's s2 is blockSize, not pModelBuffer.
// (c) pModelSource written as if ((flags and 4) == 0 && (flags and 0x80) == 0) then pPartBuffer else NULL: retail has both bnez going to ONE out-of-line sw zero,0xAC(s3) with the non-null store in the j delay slot; the || form if-converts.
// WHAT IS LEFT:
// (1) -1 insn, mode: retail andi v0,0x4 / sltiu s4,v0,1 then sll a1,s4,16 / sra (an UNPROVEN HImode 0/1, hence the sign extension); ours srl 2 / xori 1 / andi a1,1 with mode folding into a1. !(flags4A and 4) measures BYTE-IDENTICAL to == 0, so the comparison spelling is not the axis (confirms round 632).
// (2) -1 insn, the pModelSource test: retail's second bnez delay slot is a nop, ours fills it with lw 0x58(sp). THIS is why the parked body is 595/2380 and not retail's 596/2384, so it cannot link as it stands; the || spelling is the size-correct 92.44 percent base.
// (3) the rest is the callee-saved hand-out, which follows from (1) and (2) (retail s1=pHeader, s4=mode; ours s7=pHeader, s4=blockSize).
// ROUND 694 re-measured from scratch under XenoBattle260Div0 (2.6.0, -G0, --expand-div):
// best 93.96% / 2380 bytes / 595 insns (retail 2384 / 596). The one instruction this body is
// SHORT is the sign extension of mode: retail sll a1,s4,0x10 / sra a1,a1,0x10 before
// func_8002DDE4, ours move a1,v0 with no widening. Everything else is equal-count placement
// (retail puts 'subu s2,s0,s6' = blockSize in the beqz delay slot of the flags&0x200 test,
// ours puts it before the flags&0x40 bnez), so the body cannot link until mode widens.
// Measured this round on the mode axis, all with u16 mode unless noted:
//   mode = (flags4A & 0x4) < mode  (mode pre-set to 1)  -> andi/sltiu, 93.96, NO sll/sra
//   mode = (flags4A & 0x4) < 1                          -> srl 2/xori 1/andi, 93.41
//   s16 mode + the '< mode' spelling                    -> andi/sltiu, 93.65, still no sll/sra
// cc1 keeps the mode pseudo SImode (range [0,1] proven from the sltiu), so it drops the
// widening; retail's mode pseudo reached global-alloc HImode with an UNPROVEN range. Confirms
// round 632: a comparison spelling cannot produce sltiu + sll/sra together here.
// ROUND 724 re-measured LIVE from scratch under XenoBattle260Div0: 93.96% / 2380 bytes / 595 insns (retail 2384 / 596) - the parked body still compiles and the note is current. The one instruction it is short is retail's sll a1,s4,0x10 / sra a1,a1,0x10 (ours move a1,v0): 12 rounds have now failed on it, and this round CLOSED the last named axis with a cc1_probe (tools/scripts/cc1_probe.sh battle/main/misc23, six spellings of the mode join in one snippet, all coalesced to move with no widening): u16 mode + the self-compare (the park), s16 mode with (s16) casts at the call, u16 with a s32 sel intermediate, u16 with a dedicated u16 held intermediate, s32 mode with (s16) casts, and the arm/else assignment order - every one gives andi / slt(u/s) / move. That is lever e-retails-sltiu-plus-sll-sra-on-a-0-1-flag-test-is-not-reachable-from-any-comparison-spelling, and its only remaining escape (a memory round trip or an opaque read, i.e. an HImode pseudo whose range cc1 cannot bound) costs sw+lw and retail's stream has neither, so no source reproduces this body at its own size. Do not re-open: the residual is the callee-saved hand-out that FOLLOWS from the missing sext (retail s1=pHeader, s4=mode; ours s7=pHeader, s4=blockSize).
// ROUND 745 (park lane): un-parked and re-measured 93.96 percent / 2380 / 595 - the note was
// current. ONE NEW AXIS MEASURED AND CLOSED: the extern's PARAMETER TYPES. misc34.c and
// rendering_pause_text.c both declare func_8002DDE4 with s32/int formals, so the call was
// re-measured with 'extern void func_8002DDE4(void *, s32, s32, s32, s32, s32, s32)' and s16
// mode: 93.65 percent / 2380 / 595, still 'move a1,v0' with no widening (and the join drops to
// 'slti', signed, because s16 mode makes the self-compare signed - retail's 'sltiu' is the
// unsigned join the u16 park already has). A cc1_probe with all three prototypes side by side
// (implicit declaration/default argument promotion, s16 formals, s32 formals) shows the same:
// 'sltu/sltiu $2,$2,1' then 'move $5,$2', a1 = the same register, no sll/sra at any of them.
// gcc substitutes the SImode join value for the HImode variable before the allocator sees it,
// so the prototype is not the axis either. Also re-probed the lib_gear twin's exact spelling
// ('s32 i' + a separate 'u16 flatBits' + 'i = flatBits < (u16)i'): same, and its join is
// 'sltu $5,$2,1' where retail has 'sltiu $s4,$2,1'. Parked at 93.96; the missing sext stays
// the single blocker.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc23", func_800A8BF0);
#else
void func_800A8BF0(s32 slot, u16 flags, Misc23PartBuffer *pPartBuffer, Misc23ModelBuffer *pModelBuffer, s16 arg4,
                   s16 arg5, s16 arg6, s16 arg7, s16 *pSpawnPos) {
    BattleModelPartList *pPartList;
    Misc23ModelHeader *pHeader;
    BattleActor *pActor;
    u16 mode;
    u8 *pImage;
    u8 *pFile;
    u8 *pFileEnd;
    void **ppBlocks;
    void **ppParts;
    Temp8 *pSoundBank;
    Misc23Block *pBlocks;
    u16 *pData;
    u8 *pModelFile;
    s32 blockSize;
    s32 count;
    s32 i;
    s32 k;

    HeapChangeCurrentUser(4, NULL);
    if (slot >= BATTLE_ACTOR_ARRAY_COUNT) {
        return;
    }
    if (g_BattleActors[slot] != NULL) {
        return;
    }
    pActor = HeapAlloc(0x11C, 0);
    if ((flags & 0x1) == 0) {
        ResolveArchiveEntryPointers((u32 *)pModelBuffer);
        ResolveArchiveEntryPointers((u32 *)pModelBuffer->ppBlocks);
    }
    pActor->hasSedsEntry1 = 0;
    pActor->hasSedsEntry2 = 0;
    if ((flags & 0x4) == 0) {
        ResolveArchiveEntryPointers((u32 *)pPartBuffer);
        ResolveArchiveEntryPointers((u32 *)pPartBuffer->pSoundBank);
        ppParts = pPartBuffer->ppParts;
        ResolveArchiveEntryPointers((u32 *)ppParts);
        ResolveArchiveEntryPointers((u32 *)ppParts[1]);
        pSoundBank = pPartBuffer->pSoundBank;
        if (pSoundBank->pStartPixels != pSoundBank->pResultPixels) {
            if (SoundFindSedsEntry(pSoundBank->pStartPixels, 0) == 0) {
                SoundAddSedsEntry(pSoundBank->pStartPixels);
                pActor->hasSedsEntry1 = 1;
            }
        }
    }
    ppBlocks = pModelBuffer->ppBlocks;
    pHeader = (Misc23ModelHeader *)ppBlocks[1];
    pImage = pModelBuffer->pImage;
    pFile = pModelBuffer->pFile;
    pFileEnd = pModelBuffer->pFileEnd;
    g_BattleActors[slot] = pActor;
    pActor->height = pHeader->height;
    pActor->width = pHeader->width;
    pActor->depth = pHeader->depth;
    pActor->commands[0] = pHeader->command;
    pActor->flags4A = pHeader->flags;
    if (pActor->flags4A & 0x200) {
        func_80030988(2, 2, 0x40, 0x40);
    }
    if ((flags & 0x1) == 0) {
        blockSize = pFileEnd - pFile;
        mode = 0;
        if ((flags & 0x40) == 0) {
            mode = 1;
            mode = (pActor->flags4A & 0x4) < mode;
        }
        func_8002DDE4(pImage, mode, arg4, arg5, mode, arg6, arg7);
        D_800C3B70 = HeapAlloc(blockSize, 1);
        memcpy(D_800C3B70, pFile, blockSize);
        D_800C3B6C = 0;
    scanModelSlot:
        if (D_800C3ACC[D_800C3B6C].pParts == NULL) {
            goto scanModelSlotDone;
        }
        if (++D_800C3B6C < BATTLE_MODEL_SLOT_COUNT) {
            goto scanModelSlot;
        }
    scanModelSlotDone:
        BattleInitializeMesh(D_800C3B70, &D_800C3ACC[D_800C3B6C]);
    }
    pActor->pMesh = &D_800C3ACC[D_800C3B6C];
    if ((flags & 0x40) == 0) {
        if (pActor->flags4A & 0x4) {
            pActor->pSprites = BattleCreateModelSkeleton(pActor->pMesh, pFileEnd, 2, 0, 0, 0, 0, 0);
        } else {
            pActor->pSprites = BattleCreateModelSkeleton(pActor->pMesh, pFileEnd, 2, 1, arg4, arg5, arg6, arg7);
        }
    } else {
        pActor->pSprites = BattleCreateModelSkeleton(pActor->pMesh, pFileEnd, 0, 0, 0, 0, 0, 0);
    }
    if (pSpawnPos != NULL) {
        pActor->pSprites->pos[0] = pSpawnPos[0];
        pActor->pSprites->pos[1] = pSpawnPos[1];
        pActor->pSprites->pos[2] = pSpawnPos[2];
    }
    if ((flags & 0x1) == 0) {
        pActor->textureOffsetX = arg4;
        pActor->textureOffsetY = arg5;
        pActor->blendOffsetX = arg6;
        pActor->blendOffsetY = arg7;
    } else {
        pActor->textureOffsetX = -1;
    }
    if ((flags & 0x4) == 0 && (flags & 0x80) == 0) {
        pActor->pModelSource = (mem_addr)pPartBuffer;
    } else {
        pActor->pModelSource = NULL;
    }
    for (i = 0; i < 2; i++) {
        SetPolyFT4(&pActor->polys[i]);
        SetSemiTrans(&pActor->polys[i], 1);
        pActor->polys[i].r0 = g_BattleStageData->spriteColorRed;
        pActor->polys[i].g0 = g_BattleStageData->spriteColorGreen;
        pActor->polys[i].b0 = g_BattleStageData->spriteColorBlue;
        pActor->polys[i].clut = GetClut(0x30, 0x1CC);
        pActor->polys[i].tpage = GetTPage(0, 2, 0x380, 0);
        pActor->polys[i].u0 = 0xC0;
        pActor->polys[i].v0 = 0xC0;
        pActor->polys[i].u1 = 0xFE;
        pActor->polys[i].v1 = 0xC0;
        pActor->polys[i].u2 = 0xC0;
        pActor->polys[i].v2 = 0xFE;
        pActor->polys[i].u3 = 0xFE;
        pActor->polys[i].v3 = 0xFE;
    }
    if ((flags & 0x40) == 0) {
        pActor->scale = (pHeader->unk8 * g_BattleStageData->modelScale) >> 12;
    } else {
        pActor->scale = pHeader->unk8;
    }
    pActor->numEntries = pHeader->numEntries;
    BattleAllocActorEntryArray(pActor);
    pActor->numTextures = pHeader->numTextures;
    if (pActor->numTextures != 0) {
        pActor->pTextures = HeapAlloc(pActor->numTextures * sizeof(Temp8), 0);
        for (i = 0; i < pActor->numTextures; i++) {
            pActor->pTextures[i].isLoaded = 0;
            pActor->pTextures[i].pPixels = NULL;
            pActor->pTextures[i].pStartPixels = NULL;
            pActor->pTextures[i].pResultPixels = NULL;
        }
    }
    pActor->numModelListEntries = pHeader->numModelListEntries;
    if (pActor->numModelListEntries != 0) {
        pActor->pModelListEntries = HeapAlloc(pActor->numModelListEntries * sizeof(Misc23Block), 0);
        pBlocks = (Misc23Block *)pActor->pModelListEntries;
        pData = pHeader->data;
        for (i = 0; i < pActor->numModelListEntries; i++) {
            count = (s16)pData[0x11];
            pBlocks[i].unk0 = pData[0];
            pData++;
            func_800A7064(&pBlocks[i], ppBlocks[i + 2], *pData++, *pData++, *pData++, *pData++, *pData++,
                          count, arg4 + *pData++, arg5 + *pData++, *pData++, *pData++, arg6 + *pData++, arg7,
                          *(u8 *)pData++, *(u8 *)pData++, *(u8 *)pData++, *(u8 *)pData++, *(u8 *)pData++,
                          *(u8 *)pData++);
            pData += 2;
            for (k = 0; k < count; k++) {
                pBlocks[i].pSections[k].unk6 = *pData++;
                pBlocks[i].pSections[k].radius = *pData++;
                pBlocks[i].pSections[k].unk0 = *pData++;
                pBlocks[i].pSections[k].unk2 = *pData++;
                pBlocks[i].pSections[k].unk4 = *pData++;
            }
        }
    }
    pActor->unk22 = 0;
    pActor->actorSlot = slot;
    if (D_800C3EB7[slot * BATTLE_ACTOR_SLOT_STRIDE] != 0) {
        if (slot < BATTLE_ACTOR_SLOT_COUNT) {
            pActor->doUpdate = 0;
        } else {
            pActor->doUpdate = 1;
        }
    } else {
        pActor->doUpdate = 1;
    }
    if ((flags & 0x40) == 0) {
        pActor->pSoundBank1 = (u8 *)pPartBuffer->pSoundBank;
        func_800AA898(pActor, g_BattleBlockPool, &pPartBuffer->ppParts[2], pPartBuffer->ppParts[1]);
        BattleAppendActorCommandBytes(pActor, pActor, g_BattleBlockPool, NULL);
        BattleSnapActorToGround(pActor);
    }
    if ((flags & 0x2) == 0) {
        ModelFileTrimHeapBlock(D_800C3B70);
        ModelUnresolvePointers(D_800C3B70);
        blockSize = (s32)HeapGetNextBlockHeader((HeapBlock *)D_800C3B70);
        pModelFile = HeapAlloc(blockSize, 0);
        memcpy(pModelFile, D_800C3B70, blockSize);
        HeapFree(D_800C3B70);
        BattleFreeModelMesh(pActor->pMesh, 0);
        BattleInitializeMesh(pModelFile, pActor->pMesh);
        pActor->pModelFile = (mem_addr)pModelFile;
    } else {
        pActor->pModelFile = 0;
    }
}
#endif











// Archive entry allocated by func_800A9540 / BattleAllocateArchiveFilePair, stored in g_BattleArchiveEntry.
// A list of {archive file index, buffer that file is decoded into} pairs: the
// file index at 0x0/0x8/0x10/0x18 is the argument ArchiveDecodeAlignedSize and
// ArchiveStartStreamQueue take, so the list is terminated by a zero pair. The 0x18-byte
// variant stops after the third pair, the 0x20-byte one adds a fourth.
typedef struct {
    /* 0x0  */ u16 fileIndex1;
    /* 0x2  */ u16 pad2;
    /* 0x4  */ void *pBuffer1;
    /* 0x8  */ u16 fileIndex2;
    /* 0xA  */ u16 padA;
    /* 0xC  */ void *pBuffer2;
    /* 0x10 */ u16 fileIndex3;
    /* 0x12 */ u16 pad12;
    /* 0x14 */ s32 pBuffer3;
    /* 0x18 */ u16 unk18;
    /* 0x1A */ u16 pad1A;
    /* 0x1C */ s32 unk1C;
} Misc23ArchiveEntry; // Size: 0x20

// The current archive position, saved around the index switch in
// func_800A9540. Retail's frame reserves 0x10 bytes for it; only the first two
// words are ever read.
typedef struct {
    /* 0x0 */ s32 alignedIndex;
    /* 0x4 */ s32 remainder;
    /* 0x8 */ s32 unk8;
    /* 0xC */ s32 unkC;
} Misc23ArchivePos; // Size: 0x10

extern Misc23ArchiveEntry *g_BattleArchiveEntry;
extern int ArchiveDecodeAlignedSize(unsigned int);
extern void ArchiveStartStreamQueue(Misc23ArchiveEntry *, s32, s32);
extern u8 g_BattleSlotTextIndex[];
extern u8 g_BattleSlotFileCount[];
extern u8 D_800C3509[];

// 98.98% at retail's exact 372 bytes / 93 instructions (unit preset gcc 2.6.0).
// Every call, the frame (0x38, locals 0x10/0x14 -> Misc23ArchivePos), all six save
// slots, both HeapAlloc flags, the 0x20 HeapAlloc size, the if-arm's store offsets
// AND the beqz delay slot are retail's. Round 462: the delay slot was a source-order
// problem, not reorg. With 'pEntry->pBuffer2 = HeapAlloc(ArchiveDecodeAlignedSize(
// nameLen), 0); pTail = &pEntry->fileIndex3;' the RTL is [call, a1=0, sw v0,12(s2),
// addiu pTail, beqz] and reorg puts the pTail addiu in the slot; storing the call's
// result through a temp and advancing pTail before the store
// ('pBuffer2 = HeapAlloc(...); pTail = &pEntry->fileIndex3; pEntry->pBuffer2 = pBuffer2;')
// gives [call, a1=0, addiu pTail, sw v0,12(s2), beqz] and reorg then puts the sw in
// the slot, which is retail's. 94.73 -> 98.98 with that one edit.
// Only residual left: TWO mirrored callee-saved pairs, retail index $s1 / pTable $s0
// and pEntry $s2 / pTail $s3, ours both reversed (the whole instruction stream is
// otherwise identical). -dg for this body: '6 regs to allocate: 78 73 72 75 76 77'
// = pTable(78) pTail(73) pEntry(72) count(75) index(76) nameLen(77), dispositions
// '71 in 16 (s0) 72 in 19 73 in 18 75 in 20 76 in 16 77 in 17 78 in 17' and -dl
// pTable 8 refs/15 insns (quotient 6.4), pTail 9/25 (4.3), pEntry 7/32 (1.75),
// count 5/34 (1.2), index 3/12 (1.0). pTable is processed FIRST and still cannot take
// $s0: its -dg conflict list names hard reg 16, i.e. the arg0/base chain (pseudo 71)
// still occupies $s0 across pTable's range, so it lands in $s1 and index later takes
// $s0 - that is the $s0/$s1 mirror, and it is a conflict, not a quotient gap. pEntry
// cannot outrank pTail because local-alloc coalesces the 'pTail = pEntry' copy and the
// stores land on pTail's pseudo (3.2x).
// Also measured: 'nameLen = pTable[index - 1] + 1' inline twice instead of a 'base'
// local (no CSE across the first HeapAlloc: 2 lbu, 380 bytes, 94.46); the pBuffer1
// store written through pEntry instead of pTail (byte-identical, 98.98); earlier
// rounds' dead levers: index '<< 1' beats '* 2' (376 bytes otherwise), index s32 vs
// u32 no change, declaration order no change, pTail->fileIndex1 for the if-arm's two
// stores 93.66/376, dropping the early 'move s3,s2' 96.15/364. A permuter run is not
// warranted below 99%.
// 99.14% at retail's exact 372 bytes / 93 instructions (unit preset gcc 2.6.0 -G0).
// Round 475: the table/index pair was flipped in - drop the pBuffer2 temp, reuse pTable
// for the second HeapAlloc result and name the zero in a local (a permuter find,
// 98.98 -> 99.14). pTable is now $s0 and index $s1, exactly retail.
// Only residual: pEntry/pTail mirrored (retail pEntry $s2 / pTail $s3, ours reversed),
// 26 differing lines. Unreachable by spelling: -dl on this body gives pEntry (pseudo 72)
// 7 refs / 32 insns, quotient 2*7*4/32 = 1.75, and pTail (73) 9 refs / 25 insns,
// 3*9*4/25 = 4.32, so pTail is processed first and takes the lowest free callee-saved
// register however the two are declared; pEntry would need 16 refs to overtake it.
// Both conflict with hard reg $s0 (the arg0 copy at entry), so neither can take $s0.
// A third 3-minute permuter run from this body: base=80 best=80 (1467 iterations).
// Also measured this round: swapping the index/pTable source order 98.98; hoisting
// arg0 * 0x170 into a slotOffset local 98.98; assigning pTable after the if instead of
// before it 94.02 / 42 lines; '*(pTable + index - 1)' for 'pTable[index - 1]' leaves
// the addu operands index-first, no change; moving 'pTail = pEntry' before
// 'nameLen = base + 1' is byte-identical and gives retail's instruction order, so it is
// kept.
// Round 548 re-unparked and re-measured (99.14% / 372 bytes / 93 insns, the same 26
// differing lines) and added two dead axes: writing the first pair's two stores through
// pEntry instead of pTail ('pEntry->fileIndex1 = nameLen; pEntry->pBuffer1 = ...') is
// byte-identical, because RTL generation substitutes the cursor's pseudo for those stores
// before the allocator ever counts refs - so no spelling of which name owns a store moves
// the two quotients. A fifth permuter run from this body: base=80 best=80, 1125
// iterations. The pair is quotient-closed (see lever
// relaunching-a-dead-pointer-local-for-a-later-heapalloc-flips-a-mirrored-pair): pTail 9
// refs / 25 insns = 4.32 against pEntry 7 / 32 = 1.75, and pEntry would need 16 refs.
// Round 484 closed the remaining cheap axes on this body. gcc-2.7.2-cdk-psx -G0 scores 85.41 (BattleAllocateArchiveFilePair 85.52, BattleUpdateAndDrawActors 78.14), so the unit's 2.6.0 -G0 preset is right and the mirror is not a compiler-version question. Two 'do { } while (0);' barriers (between 'pTail = pEntry;' and 'nameLen = base + 1;', and after 'pEntry->pBuffer2 = pTable;' before the if) are byte-identical at 99.14 / 26 lines, so the block-structure lever does not reach this pair. A fourth 3-minute permuter run from this body: 1339 iterations, base=80 best=80. NEW residual detail: the mirror is not the only difference - the 'pTable + index' sum is base-first in retail ('addu v0,s0,s1') and index-first in ours ('addu v0,s1,s0') although the source reads 'pTable[index - 1]', and the 0x8 store takes the cursor's register here where retail takes the entry's. Both residuals are register-level, so the body stays parked at 99.14.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc23", func_800A9540);
#else
void func_800A9540(s32 arg0) {
    Misc23ArchiveEntry *pEntry;
    Misc23ArchiveEntry *pTail;
    Misc23ArchivePos pos;
    s32 slotTextIndex;
    s32 count;
    s32 index;
    u8 *pTable;
    s32 nameLen;
    s32 zero;
    u8 base;

    ArchiveGetArchiveOffsetIndices(&pos.alignedIndex, &pos.remainder);
    ArchiveSetIndex(0x28, 1);
    HeapChangeCurrentUser(4, NULL);
    slotTextIndex = g_BattleSlotTextIndex[arg0 * 0x170];
    count = g_BattleSlotFileCount[arg0 * 0x170];
    pTable = D_800C3509;
    index = slotTextIndex << 1;
    if (D_800C3509[index] < count) {
        count = 0;
    }
    pEntry = HeapAlloc(0x20, 1);
    g_BattleArchiveEntry = pEntry;
    base = pTable[index - 1];
    pTail = pEntry;
    nameLen = base + 1;
    pTail->fileIndex1 = nameLen;
    pTail->pBuffer1 = HeapAlloc(ArchiveDecodeAlignedSize(nameLen), 1);
    nameLen = base + 2;
    pEntry->fileIndex2 = nameLen;
    zero = 0;
    pTable = HeapAlloc(ArchiveDecodeAlignedSize(nameLen), zero);
    pTail = (Misc23ArchiveEntry *)&pEntry->fileIndex3;
    pEntry->pBuffer2 = pTable;
    if (count != zero) {
        nameLen += count;
        pEntry->fileIndex3 = nameLen;
        pEntry->pBuffer3 = HeapAlloc(ArchiveDecodeAlignedSize(nameLen), 1);
        pTail = (Misc23ArchiveEntry *)&pEntry->unk18;
    }
    pTail->fileIndex1 = zero;
    pTail->pBuffer1 = NULL;
    ArchiveStartStreamQueue(g_BattleArchiveEntry, zero, zero);
    ArchiveSetIndex(pos.alignedIndex, pos.remainder);
}
#endif



void BattleAllocateArchiveFilePair(s32 arg0) {
    Misc23ArchiveEntry *pEntry;
    s32 alignedIndex;
    s32 remainder;
    s32 entryIndex;

    ArchiveGetArchiveOffsetIndices(&alignedIndex, &remainder);
    ArchiveSetIndex(0x28, 0);
    HeapChangeCurrentUser(4, NULL);
    pEntry = HeapAlloc(0x18, 1);
    g_BattleArchiveEntry = pEntry;
    arg0 *= 2;
    entryIndex = arg0 + 1;
    ArchiveGetFilePath(entryIndex);
    pEntry->fileIndex1 = entryIndex;
    pEntry->pBuffer1 = HeapAlloc(ArchiveDecodeAlignedSize(entryIndex), 1);
    entryIndex = arg0 + 2;
    pEntry->fileIndex2 = entryIndex;
    pEntry->pBuffer2 = HeapAlloc(ArchiveDecodeAlignedSize(entryIndex), 1);
    pEntry->fileIndex3 = 0;
    pEntry->pBuffer3 = 0;
    ArchiveStartStreamQueue(g_BattleArchiveEntry, 0, 0);
    ArchiveSetIndex(alignedIndex, remainder);
}

// Payload reached through Misc23ArchiveEntry::pBuffer3: a count-prefixed list of
// 16-bit entries plus the block bounded by pBlockStart..pBlockEnd.
typedef struct {
    /* 0x0 */ s32 pointerCount; // relative pointers ResolveArchiveEntryPointers fixes up
    /* 0x4 */ u8 *pEntries; // s16 count, two unused bytes, then count 8-byte entries
    /* 0x8 */ u8 *pBlockStart;
    /* 0xC */ u8 *pBlockEnd; // pBlockEnd - pBlockStart is the block's size
} Misc23ArchiveData;

extern void ResolveArchiveEntryPointers(u32 *);
extern void func_8002DDE4(void *, s16, s16, s16, s16, s16, s16);
extern void func_800A8BF0(s32, u16, Misc23PartBuffer *, Misc23ModelBuffer *, s16, s16, s16, s16, s16 *);

// ROUND 628 (redo): re-measured LIVE at 93.58% / 688 / 172 - the note is current and
// the body compiles. Two more blockers measured dead this round, both aimed at the biv:
// - the goto-loop form (the loop.c lever: 'i = 0; if (i < count) { scan: ...; i++; if (i
//   < count) goto scan; }' so no NOTE_INSN_LOOP_BEG exists and loop.c cannot hoist or
//   strength-reduce) loses the loop ROTATION as well: 85.91% / 712 / 178, test at both
//   ends, arg2/arg3 halfword spills and the whole register map reshuffled.
// - 'do { slotIndex = (arg0 << 1) + (i + 0xD); slot = slotIndex; } while (0);' (the
//   per-statement barrier) compiles BYTE-IDENTICALLY to the un-barriered body.
// The size gap is the biv on 'slot' ('addiu s0,s0,1' per iteration where retail re-forms
// it), which needs the recompute AND this body's register hand-out at once.
// 93.58% at 688 bytes / 172 insns against retail's 692 / 173 (unit preset gcc 2.6.0).
// 4 BYTES SHORT - not shippable as it stands, but the body below is one instruction
// from retail and its register map is retail's except pData/count, which are swapped
// (ours pData s3 / count s4, retail pData s4 / count s3): pSrc s1, i s2, arg1 s5,
// pBuf s6, arg0 s7, arg4-raw $30, slot s0, frame 0x68 with retail's two halfword
// spills (arg2 0x28, arg3 0x30) and no third one.
// WHAT CLOSED 82.05 -> 92.48 this round (round 534), both are keepers:
// 1. 'HeapFree(pData)'. Retail frees the pointer it already holds ('jal HeapFree /
//    move a0,s4'); spelling it 'HeapFree((void *)g_BattleArchiveEntry->pBuffer3)'
//    makes cc1 re-read the global and its field: +5 instructions / +20 bytes.
// 2. a 's32 slot' local used at BOTH the func_800A8BF0 call and the seven stores, so
//    the index is one pseudo. The old inline expression is 82.05%.
// 3. the permuter (4 min, -j 2) then found the last 1.1%: a SECOND local
//    'slotIndex = (arg0 << 1) + (i + 0xD); slot = slotIndex;', which is what hands
//    pData/count their retail registers. That is why the body below is 93.58%.
// THE CATCH: with that copy in place loop.c turns 'slot' into a self-incrementing biv
// ('addiu s0,s0,1' per iteration) where retail recomputes it from i every time
// ('sll s0,s7,1' in the bne delay slot, 'addiu v0,s2,13', 'addu s0,s0,v0'), so the
// function comes out exactly one instruction short. THE BLOCKER IS THE BIV, not the
// allocator: a spelling that keeps this register map AND recomputes slot from i
// matches. Measured, all worse:
// - without the copy local (correct size, 692 bytes): 92.48%, pData spills to 0x38,
//   frame 0x70, and the register it frees goes to a biv '(arg0<<1)+13' in $30.
// - call arg = slotIndex, stores = slot: byte-identical 93.58 / 688 (the copy coalesces).
// - stores re-spelled as the inline '(arg0 << 1) + (i + 0xD)': 86.27 / 688.
// - '(arg0 << 1) + i + 0xD' without the inner parens: 90.09 / 692.
// The old register complaints are gone; the 0x5E-scaled-by-sizeof(BattleActor) bug the
// previous note describes was already fixed by the BattleActor fields
// parentJointIndex / parentActorSlot / isAttached / skipGroundSnap / attachOffsetX/Y/Z.
// 93.58% at 688 bytes / 172 insns against retail's 692 / 173 (unit preset gcc 2.6.0).
// 4 BYTES SHORT - not shippable, but it holds retail's register map exactly.
// 93.58% at 688 bytes / 172 insns against retail's 692 / 173 (unit preset gcc 2.6.0).
// ROUND 543 re-unparked and re-measured: 93.58 / 688 / 172, the note is not stale and
// the body still compiles. ONE new measurement on the biv blocker, with a throwaway
// 'optimization_flag = -O2 -fno-strength-reduce' on the misc23 cc edge in build.ninja:
// the same text then emits retail's exact recompute (sll s0,s7,0x1 in the bne slot,
// addiu v0,s2,0xD, addu s0,s0,v0) at retail's exact 173 insns / 692 bytes, but scores
// 92.48% with 120 differing lines - the frame grows to 0x70 with a THIRD halfword
// spill (arg3 to 0x38, reloaded in the loop) and pData/count swap to s3/s4. Identical
// 92.48 with and without the slotIndex copy, so the flag is not a preset answer and the
// loop shape is only half the residual: retail wants the recompute AND this body's
// hand-out, and no source measured here gives both. Preset screen on the live body:
// 2.6.0 93.58, 2.7.2 87.73, 2.7.2-cdk 75.62 - the unit's compiler is right.
// ROUND 644: the loop.c biv CAN be avoided from the source - the goto-loop lever
// (a label plus `if (cond) goto label`, so cc1 emits no LOOP_BEG note and loop.c
// does nothing) puts retail's exact recompute back:
//   sll s0,s7,1 / addiu v0,s2,13 / addu s0,s0,v0 / move a0,s0
// at 91.83 / 712 bytes / 178 insns, frame 0x70. Retail's loop head comes out
// instruction-for-instruction after the flags statements are moved BEFORE the slot
// expression in the source (86.75 -> 91.83 on that reorder alone). What the goto
// form costs - and why it is not shippable either - is ONE rematerialised argument:
// retail refreshes two halfword spills per iteration (0x28/0x30 = arg2/arg3, the
// (s16)arg1 stays in $s5 for the whole function), while the goto body refreshes
// three (0x28/0x30/0x38 = arg1/arg2/arg3) and its (s16)arg1 is reloaded, which is
// +4 instructions in the loop plus an 8-byte frame. Both bodies hold 8 long-lived values across the loop and have a free
// callee-saved register, so this is reload's remat-vs-register choice for the
// (s16)parameter, not pressure: a spelling that keeps the for-loop hand-out AND
// recomputes the slot has not been found (26 shapes measured over rounds 507-644).
// ROUND 664: unparked and re-measured 93.58% / 688 / 172 - the old note was current.
// NEW BEST 94.73% / 692 bytes / 173 insns = retail's exact size, from two changes:
// (a) THE FLAGS STATEMENTS MOVED BEFORE THE SLOT EXPRESSION in the loop body. That reorder
//     alone is the whole gain and it also fixes the size (688 -> 692 = retail's).
// (b) with that reorder the `slotIndex` copy local the round-534 permuter found is no longer
//     needed: `slot = (arg0 << 1) + (i + 0xD)` at both the func_800A8BF0 argument and the seven
//     stores is BYTE-IDENTICAL to keeping the copy (94.73 / 692), so the park keeps one local.
// WHAT IS LEFT:
// (1) THE BIV. Ours: preheader `sll v0,s7,1` / `addiu s8,v0,13`, then `addu s0,s8,s2` per
//     iteration. Retail RECOMPUTES inside the loop: `sll s0,s7,1` in the `bne i,count-1` delay
//     slot, `addiu v0,s2,13`, `addu s0,s0,v0`. Because ours needs $30 for the biv base it spills
//     raw arg4 to 0x38 and the frame is 0x70 against retail's 0x68; retail keeps raw arg4 in
//     $30 ($fp) from the entry block.
// (2) pData/count SWAPPED: ours pData s3 / count s4, retail pData s4 / count s3; everything
//     else identical (pSrc s1, i s2, arg1 s5, pBuf s6, arg0 s7, slot s0, arg4-raw $30). Both
//     pseudos have the same ref counts in both bodies (pData 10, one of them in the loop; count
//     4, two in the loop), so this is global-alloc's refs/live-length priority, not a spelling.
// Measured this round, none better: `(arg0 << 1) + i + 0xD` without the inner parens 92.70 /
// 688; `arg0 * 2 + (i + 0xD)` byte-identical to the park; `s16 count` 89.86 / 708 (re-loads and
// sign-extends count every iteration). Round 543's -fno-strength-reduce probe is still the only
// thing that produces retail's recompute (92.48, third halfword spill), so the biv is not the
// whole residual either: retail wants the recompute AND this body's register hand-out.
// ROUND 673: unparked, re-measured 94.73 / 692 / 173 (the round-664 note was current), then a
// source-shape finding took it to 95.12: the flags ternary must be written with the OTHER
// polarity, 'flags = (i == 0) ? 2 : 7;' (94.73 -> 95.12, 100 -> 98 differing lines). That is
// retail's own layout - 'bnez s2,L / li a1,7 in the delay slot / li a1,2 fall-through' - and
// with it the whole flags block is instruction-identical. 'flags = (i != 0) ? 7 : 2;' emits
// 'beqz' with 'li a1,2' in the slot and is 0.39 worse, so the polarity is not cosmetic.
// Also measured, both no better: an explicit pre-loop 'slotBase = arg0 << 1;' local with
// 'slot = slotBase + (i + 0xD)' in the loop = 87.25 / 692 (the local pins a register, frame
// 0x78, and rotates s5/s7); swapping the 'count' / 'pData' declaration order = BYTE-IDENTICAL
// to the park, so the (2) swap is not a declaration-order tie.
// ROUND 675: unparked and re-measured 95.12 / 692 / 173, so the round-673 note is current.
// Re-tried the goto back edge (the only source shape that stops loop.c deriving the biv)
// WITH the round-673 flags polarity: 92.19 / 712 / 178, slightly better than round 644's
// 91.83 for the same shape but the same trade - the recompute frees $30, raw arg4 lands in
// it exactly as retail's, and the spill moves to the (s16)arg1 home at 0x38, reloaded and
// re-narrowed every iteration (+3 insns there), while (s16)arg2 sits in $s7. The goto body
// holds 10 values across the loop where retail holds 9, so recompute and hand-out are still
// ONE trade and neither spelling gives both. Second goto-only datum: its sum associates as
// ((arg0 << 1) + 13) + i where retail has (arg0 << 1) + (i + 13), i.e. the reassociation is
// the goto form's, not the park's.
// PARKED 95.12 percent / 692 bytes / 173 insns (retail 692 / 173). Residual: loop biv vs retail recompute and pData/count swapped in s3/s4 - see the notes above; the goto back edge buys the recompute but spills (s16)arg1 (92.19).
// ROUND 702 (redo lane, this tree): un-parked and re-measured LIVE at 95.12 percent / 692 / 173 against retail's 692 / 173, so the round-675 note is current and the body below is still the best measured. The residual is exactly the two halves above and they are ONE trade: the derived biv (preheader `sll v0,s7,1` + `addiu s8,v0,13`, loop `addu s0,s8,s2`) where retail recomputes (`sll s0,s7,1` in the bne slot, `addiu v0,s2,13`, `addu`), and because ours spends $30 on the biv base raw arg4 spills to 0x38 (retail keeps it in $30) so the frame is 0x70 against 0x68; plus pData/count swapped in $s3/$s4. TWO NEW SHAPES measured this round, neither better: block-scoping the slot local at the top of the loop body (92.49 / 692 / 173, 118 differing lines - the flags statements have to follow it and the whole hand-out rotates), and a `BattleActor *pActorSlot = &g_BattleActors[slot];` pointer for the seven stores with `slot` left for the call argument (79.29 / 664 / 166: the pointer local replaces retail's per-store `lw v0,0(s0)` address CSE and drops 7 instructions). levers.md entry c-a-derived-giv-biv-that-decline-does-not-buy-the-match names this park, and its round-675 addendum is the goto-back-edge trade (92.19 / 712 / 178), so this is NOT one edit from matching. TWO PERMUTER RUNS on this body (4 min base=978 best=808, 3 min best=803) found only WRONG CODE: both 'improve' by merging the entry cursor pSrc with the pBuf scratch pointer, so the loop reads its offsets out of the copied block instead of the entry list (the second also adds a dead pData reload after the HeapFree block) - the score gain is the two pointers sharing one register, which is exactly the live-range half of the residual, so no candidate is portable.
// ROUND 722 (redo lane, this tree): un-parked and re-measured LIVE at 95.12 percent / 692 bytes / 173 insns against retail's 692 / 173, i.e. retail's exact SIZE, 98 differing lines - the round-675 note is current and the body below is still the best measured. Everything in the diff follows from ONE loop.c decision: ours derives 'slot' as a biv (preheader 'sll v0,s7,1' in the blez delay slot + 'addu fp,v0,13', loop 'addu s0,fp,i'), so $fp is spent on the biv base and raw arg4 spills to 0x38 (frame 0x70); retail recomputes ('sll s0,s7,1' in the bne delay slot, 'addiu v0,i,0xD', 'addu s0,s0,v0') and keeps raw arg4 in $fp (frame 0x68), which also rotates pData/count into s4/s3 - the entire 98 lines are that one trade. Three new shapes measured this round, all from this body: a 'do { } while (0);' barrier BETWEEN the 'flags -= 2' block and the slot statement is BYTE-IDENTICAL (95.12 / 692 / 173, block-boundary lever: loop.c's biv is not a block-structure question); reversing the addu spelling to 'slot = (i + 0xD) + (arg0 << 1);' is BYTE-IDENTICAL (the giv machinery canonicalises the operand order, and it does NOT stop the biv); flat left-assoc 'slot = i + ((arg0 << 1) + 0xD);' is WORSE (92.29 / 688 / 172, diffs 125). Combined with rounds 507-702 (26 shapes, 5 permuter runs that only won by wrong code, the goto back edge at 92.19 / 712 / 178 that buys retail's recompute but spills (s16)arg1, presets screened: 2.7.2 87.73, 2.7.2-cdk 75.62, and 2.7.2 breaks eight matched functions in this unit), no source spelling measured reaches retail's recompute together with this body's register hand-out. levers.md entry c-a-derived-giv-biv-that-decline-does-not-buy-the-match names this park.
// ROUND 743 (redo lane, this tree): un-parked and re-measured LIVE at 95.12 percent / 692 bytes / 173 insns against retail's 692 / 173 (the round-722 note is current, 98 differing lines). Two NEW shapes measured this round, neither better: 'u32 slot' is BYTE-IDENTICAL (95.12 / 692 / 173 - an unsigned index does not change loop.c's combine_givs decision), and inlining the index expression '(arg0 << 1) + (i + 0xD)' at all eight sites with the 'slot' local removed is WORSE (86.65 / 688 / 172: cse re-forms one pseudo anyway, the preheader hoist moves and the whole hand-out rotates). So rounds 507-743 = 28 shapes plus 5 permuter runs, and the derived biv and the pData/count hand-out stay ONE trade: PARK.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc23", func_800A979C);
#else
void func_800A979C(s32 arg0, s16 arg1, s16 arg2, s16 arg3, s16 arg4) {
    u8 *pSrc;
    s32 i;
    Misc23ArchiveData *pData;
    s32 count;
    u8 *pBuf;
    s32 size;
    s32 flags;
    s32 slot;

    func_800A8BF0(arg0, 0, g_BattleArchiveEntry->pBuffer2, g_BattleArchiveEntry->pBuffer1, arg1, arg2, arg3, arg4, 0);
    g_BattleActors[arg0]->isBusy = 1;
    g_BattleActors[arg0]->unk22 = 1;
    if (g_BattleArchiveEntry->pBuffer3 != 0) {
        pData = (Misc23ArchiveData *)g_BattleArchiveEntry->pBuffer3;
        ResolveArchiveEntryPointers((u32 *)pData);
        pSrc = pData->pEntries;
        count = *(s16 *)pSrc;
        if (count != 0) {
            pSrc += 4;
            size = pData->pBlockEnd - pData->pBlockStart;
            pBuf = HeapAlloc(size, 0);
            memcpy(pBuf, pData->pBlockStart, size);
            for (i = 0; i < count; i++) {
                flags = (i == 0) ? 2 : 7;
                if (i == count - 1) {
                    flags -= 2;
                }
                slot = (arg0 << 1) + (i + 0xD);
                func_800A8BF0(slot, flags, pBuf, pData->pBlockEnd, arg1, arg2, arg3, arg4, 0);
                g_BattleActors[slot]->parentJointIndex = *(u16 *)pSrc;
                g_BattleActors[slot]->parentActorSlot = arg0;
                g_BattleActors[slot]->isAttached = 2;
                g_BattleActors[slot]->skipGroundSnap = 1;
                pSrc += 2;
                g_BattleActors[slot]->attachOffsetX = *(u16 *)pSrc;
                pSrc += 2;
                g_BattleActors[slot]->attachOffsetY = *(u16 *)pSrc;
                pSrc += 2;
                g_BattleActors[slot]->attachOffsetZ = *(u16 *)pSrc;
                pSrc += 2;
            }
        } else {
            func_8002DDE4(pData->pBlockStart, 1, arg1, arg2, 1, arg3, arg4);
        }
        HeapFree(pData);
    }
    HeapFree(g_BattleArchiveEntry);
    DrawSync(0);
    HeapFree(g_BattleArchiveEntry->pBuffer1);
}
#endif













extern s32 g_BattleActorStepIncrement;
extern u16 g_BattleActorMask;
extern s16 g_BattleTweenVectorScale;
extern s32 g_ModelRenderTestFlags;
extern MATRIX *g_BattleColorMatrix;
extern u8 g_BattleBlockPoolStepPending;
extern u8 BattleClampScaledByte(s16, s16, s32);
extern s32 BattleGetActorHeight(s32);
extern s32 BattleGetActorRadius(s32);
extern void BattlePushActorOutOfCircle(s32, s32, s32, s32);
extern void BattleSteerActorTowardCircles(s32);
extern void BattleSpriteUpdateWorldPosition(BattleActor *);
extern void BattleTransformPartPositions(BattleActor **);
extern void BattleStepActorAnimation(BattleActor *, u8 *, s32, s32, s32);
extern void BattleDrawActor(BattleActor *, MATRIX *, MATRIX *, s32, s32, u_long *, s32);
extern void BattleRenderSpriteSlots(u8 *, MATRIX *, s32, u_long *, s32);
extern void func_800B026C(void *, s32, s32, s32);
extern u16 g_BattleShadeScale;

/* Three statements below are split where the original programmer would have
   written one expression, and each split is load-bearing: it decides which
   register cc1 gives a value and which instruction reorg steals into a branch
   delay slot. Folded back (timer + 1 + incr, for (step = 0; ...), for (j = 0;
   ...)) the body comes out 2 instructions short and four callee-saved registers
   rotate. */
void BattleUpdateAndDrawActors(MATRIX *pLightMatrix, MATRIX *pViewMatrix, u_long *pOt, s32 quadIndex) {
    BattleActor **ppActors;
    BattleActor **ppSlot;
    BattleSprite *pSprites;
    BattleSprite *pOtherSprites;
    s32 height;
    s32 step;
    s32 i;
    s32 j;
    s32 timer;
    u8 colors[3];

    // split: also fixes the order of the two gp-relative loads at the top
    timer = g_BattleActorStepTimer + 1;
    g_BattleActorStepTimer = timer + g_BattleActorStepIncrement;
    // split: keeps the step = 0 copy at the end of the entry block, which is
    // what leaves the loop-skip branch's delay slot free for the duplicated
    // "step * 0x38" instruction
    step = 0;
    if (g_BattleActorStepTimer >= 7) {
        g_BattleActorStepTimer = 6;
    }
    while (g_BattleActorStepTimer >= 2) {
        g_BattleActorStepTimer -= 2;
        step++;
    }
    g_BattleTweenVectorAngle += step * 0x38;
    g_BattleTweenVectorScale = (rsin((s16)g_BattleTweenVectorAngle) + 0x1000) / 800 + 4;
    g_BattleShadeAngle += 0x80;
    g_BattleShadeScale = (rsin((s16)g_BattleShadeAngle) + 0x1000) / 32;
    colors[0] = BattleClampScaledByte(g_BattleShadeScale, 0x20, g_BattleStageData->backColorRed);
    colors[1] = BattleClampScaledByte(g_BattleShadeScale, 0x20, g_BattleStageData->backColorGreen);
    colors[2] = BattleClampScaledByte(g_BattleShadeScale, 0x20, g_BattleStageData->backColorBlue);
    if (g_BattleActors[g_BattleCurrentActorSlot] != 0) {
        if (!(g_BattleActors[g_BattleCurrentActorSlot]->flags4A & 0x20)) {
            // split: j = 0 must be the first of the three preheader copies
            j = 0;
            ppActors = g_BattleActors;
            ppSlot = ppActors;
            for (; j < BATTLE_ACTOR_SLOT_COUNT; j++, ppSlot++) {
                if (*ppSlot == 0) {
                    continue;
                }
                if (g_BattleCurrentActorSlot == j) {
                    continue;
                }
                if ((*ppSlot)->parentActorSlot != 0xFF) {
                    continue;
                }
                if ((g_BattleCommandActorMask >> j) & 1) {
                    continue;
                }
                if ((*ppSlot)->doUpdate == 0) {
                    continue;
                }
                pSprites = ppActors[g_BattleCurrentActorSlot]->pSprites;
                height = BattleGetActorHeight(j);
                pOtherSprites = (*ppSlot)->pSprites;
                if (pOtherSprites->pos[1] - height < pSprites->pos[1]) {
                    if (ppActors[g_BattleCurrentActorSlot]->pSprites->pos[1] -
                            BattleGetActorHeight(g_BattleCurrentActorSlot) <
                        pOtherSprites->pos[1]) {
                        BattlePushActorOutOfCircle(g_BattleCurrentActorSlot, (*ppSlot)->pSprites->pos[0],
                                                   (*ppSlot)->pSprites->pos[2],
                                                   BattleGetActorRadius(j) + BattleGetActorRadius(g_BattleCurrentActorSlot));
                    }
                }
            }
            BattleSteerActorTowardCircles(g_BattleCurrentActorSlot);
        }
    }
    for (i = 0; i < 32; i++) {
        if (g_BattleActors[i] != 0) {
            BattleStepActorAnimation(g_BattleActors[i], g_BattleBlockPool, step, quadIndex, g_BattleActorStepIncrement);
        }
    }
    if (g_BattleBlockPoolStepPending != 0) {
        func_800B026C(g_BattleBlockPool, step, 0, quadIndex);
    }
    for (i = 0; i < 32; i++) {
        if (g_BattleActors[i] != 0) {
            if (g_BattleActors[i]->parentActorSlot < 0xFF) {
                BattleSpriteUpdateWorldPosition(g_BattleActors[i]);
            }
        }
    }
    BattleTransformPartPositions(g_BattleActors);
    SetColorMatrix(g_BattleColorMatrix);
    if (g_BattleStateBit != 0) {
        for (i = 0; i < 0x1F; i++) {
            if (g_BattleActors[i] != 0) {
                if ((g_BattleActorMask >> i) & 1) {
                    SetBackColor(colors[0], colors[1], colors[2]);
                } else {
                    SetBackColor(g_BattleStageData->backColorRed, g_BattleStageData->backColorGreen,
                                 g_BattleStageData->backColorBlue);
                }
                if (g_BattleActors[i]->flags4A & 0x40) {
                    g_ModelRenderTestFlags = 0;
                } else {
                    g_ModelRenderTestFlags = 1;
                }
                BattleDrawActor(g_BattleActors[i], pLightMatrix, pViewMatrix, 1, g_BattleActorStepIncrement, pOt, quadIndex);
                g_ModelRenderTestFlags = 0;
            }
        }
    }
    BattleRenderSpriteSlots(g_BattleSpritePool, pLightMatrix, step, pOt, quadIndex);
}

void BattleFreeAllModelSlots(void) {
    s32 i;

    for (i = 0; i < 0x1F; i++) {
        func_800A9FF0(i);
    }
    BattleFreeBlockPool(g_BattleBlockPool);
    BattleFreeSpritePool(g_BattleSpritePool);
}

/* 99.90% (816 bytes = retail's exact size, 204 of 204 instructions, unit preset
   gcc 2.6.0 --expand-div -G0): whole body recovered, retail's frame (0x48) and
   saved set ($s0-$s5) exact, every call/load/store and both loop rotations equal.
   The sound-bank read is typed through Temp8 (byte-identical to the raw
   (void**) cast form, 99.90).
   91.39 -> 99.90 came from the FIRST HALF's address shape: retail keeps
   &g_BattleActors[arg0] in $s1 and reloads *($s1) at every use, so the slot
   pointer is a local, built in TWO statements -
   "ppActors = g_BattleActors; ppSlot = &ppActors[arg0];" - which is what emits
   "lui/addiu %hi(g_BattleActors)" BEFORE the "sll s4,2". The one-statement form
   "ppSlot = &g_BattleActors[arg0];" emits sll first (98.80), and indexing the
   global inline everywhere is 91.39. The second half (0x10C up) reaches
   g_BattleActors[arg0] inline instead: that split is retail's own.
   The only difference left is a dead-load register tie at the two pSprites
   null tests: retail loads the compare operand into $a1 ("lw v0,0(s1);
   lw a1,4(v0); beqz a1") where cc1 reuses the dying base register
   ("lw v0,4(v0); beqz v0") - same size, same instruction count, and the value
   only feeds the branch. The tie IS reachable from C: lib_gear's
   LibGearFreeModel (this function's twin, matched 100.00% under XenoLibrary)
   has the identical "lw a1,4(v0); beqz a1" at both sites, so it is a
   whole-function local-alloc tie set by the function's pseudo numbering, not
   by the spelling at the site. Measured, none of it moves the tie: embedded
   assignment in each test (99.90); a pSprites local declared inside each arm
   before the test (99.90, byte-identical output - cc1 cse-replaces the local
   with the field); a pSprites local assigned before the range test (95.68, 792
   bytes - gcc hoists the load); u8 *pPool =
   g_BattleBlockPool declared in each arm, the twin's pool-local shape (99.90,
   byte-identical); all six declaration orders of ppActors/ppSlot/i (99.90,
   byte-identical); the twin's whole body ported verbatim, i.e. inline
   g_BattleActors[arg0] everywhere (98.90, 12 differing lines: the $a1 pair
   twice PLUS "sw zero,0(s0)" relocated into the recursion tail's delay slot,
   so the tail's inline/pointer split is genuinely retail's); that twin body
   under -G8 (98.90); this split body under -G8 (99.90); -O3 (82.98); gcc
   2.7.2 (99.63); gcc 2.7.2-cdk (92.67); a 1745-iteration permuter run
   (base=20 best=20, PERMUTER_NONE).
   Re-measured in round 417: 99.90 again, 204/204 insns, 816 bytes (so this note
   is not stale); the bare truthiness test - if ((*ppSlot)->pSprites) - with no
   != NULL is byte-identical at 99.90. New evidence on the tie itself: retail
   DOES reuse a dying $v0 for a dead load elsewhere in this same function
   (0x800AA1BC: lw v0,0(s0); lbu v0,0x10E(v0); beqz v0), so the two pSprites
   sites are not a general allocator rule but a function-wide preference that
   handed those two qtys $a1; and no local can hold that value because retail
   saves exactly $s0-$s5 (a pseudo live across the two calls would add one).
   Round 540 (re-measured, not stale): 99.90 again, 204/204 insns, 816 bytes. A
   second permuter run (1619 iterations, base=20 best=20) found nothing, so both
   runs now agree with the 20 measured spellings. New negatives: spelling
   ppSlot as "BattleActor * volatile *ppSlot" to force the *ppSlot reloads is
   94.55 / 856 bytes / 214 insns, and it splits the pModelFile chain too, so it
   is wrong on every site rather than just these two. The twin's ORIGINAL asm
   does carry "lw a1,4(v0) / beqz a1" at both sites under this same cc1
   (asm/lib_gear/matchings/main/main/LibGearFreeModel.s, 0x801E8104/0x801E816C),
   so the pattern is reachable in that function's pseudo numbering, not in this
   one's.
   Round 563 (re-un-parked and re-measured, not stale): 99.90 again, 204/204 insns,
   816 bytes = retail's exact size. A third permuter run (2303 iterations,
   base=20 best=20, PERMUTER_NONE) agrees with the other two. New evidence that
   the residual is the function's pseudo numbering and not the construct: an
   isolated cc1_probe snippet with just the two-arm shape (range test, pSprites
   test, FreeAll/ByTag/HeapFree, calls kept) emits the dying-base reuse at BOTH
   sites - "lw $2,0($16) / lw $2,4($3) / beq $2,$0" - under this same cc1, so no
   amount of respelling the site can hand that compare qty $a1; it was decided
   earlier in the function. Park on this shape.
   Round 649 (re-un-parked and re-measured; body compiles, not a stale object):
   99.90 again, 816 bytes = retail exact, 204/204 insns, and the only residual is the
   two dead-load compare registers (lw a1,4(v0)/beqz a1 vs lw v0,4(v0)/beqz v0). Twin
   reachability re-confirmed at LibGearFreeModel 0x801E8104/0x801E816C. levers.md entry
   l-a-volatile-pointer-to-pointer-forces-a-reload-of-every-element-read classes this as
   park-after-one-run; 20 spellings and 3 permuter runs already agree. Re-parked.
*/
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc23", func_800A9FF0);
#else
void func_800A9FF0(s32 arg0) {
    BattleActor **ppActors;
    BattleActor **ppSlot;
    s32 i;

    ppActors = g_BattleActors;
    ppSlot = &ppActors[arg0];
    if (*ppSlot != NULL) {
        if ((*ppSlot)->pModelFile != NULL) {
            HeapFree((void *)(*ppSlot)->pModelFile);
            BattleFreeModelMesh((*ppSlot)->pMesh, 1);
        }
        if ((*ppSlot)->hasSedsEntry1 != 0) {
            SoundRemoveSedsEntry(((Temp8 *)(*ppSlot)->pSoundBank1)->pStartPixels);
        }
        if ((*ppSlot)->pModelSource != NULL) {
            HeapFree((void *)(*ppSlot)->pModelSource);
        }
        if ((u32)(arg0 - 0x13) >= 0xC) {
            if ((*ppSlot)->pSprites != NULL) {
                BattleFreeAllSpriteBlocks(g_BattleBlockPool);
                BattleFreeSpriteBlocksByTag(g_BattleBlockPool, (*ppSlot)->pSprites, 0xFF);
                BattleFreeModelSkeleton((*ppSlot)->pSprites);
                (*ppSlot)->pMesh = NULL;
                (*ppSlot)->pSprites = NULL;
            }
            BattleFreeActorBuffer(*ppSlot);
        } else if ((*ppSlot)->pSprites != NULL) {
            BattleFreeAllSpriteBlocks(g_BattleBlockPool);
            BattleFreeSpriteBlocksByTag(g_BattleBlockPool, (*ppSlot)->pSprites, 0xFF);
            HeapFree((*ppSlot)->pSprites);
        }
        if (g_BattleActors[arg0]->numEntries != 0) {
            HeapFree((void *)g_BattleActors[arg0]->pEntries);
        }
        if (g_BattleActors[arg0]->numTextures != 0) {
            for (i = 0; i < g_BattleActors[arg0]->numTextures; i++) {
                BattleFreeImageEntry(g_BattleActors[arg0]->pTextures + i);
            }
            HeapFree(g_BattleActors[arg0]->pTextures);
        }
        if (g_BattleActors[arg0]->numModelListEntries != 0) {
            for (i = 0; i < g_BattleActors[arg0]->numModelListEntries; i++) {
                BattleFreeModelListEntryBuffers((Misc23Block *)g_BattleActors[arg0]->pModelListEntries + i);
            }
            HeapFree((void *)g_BattleActors[arg0]->pModelListEntries);
        }
        HeapFree(g_BattleActors[arg0]);
        g_BattleActors[arg0] = NULL;
    }
    if (arg0 < 3) {
        func_800A9FF0(arg0 * 2 + 0xD);
        func_800A9FF0(arg0 * 2 + 0xE);
    }
}
#endif

void BattleQueueActorCommand(u16 arg0, u16 arg1, void *arg2) {
    g_BattleCurrentActorSlot = arg0;
    g_BattleCommandActorMask = arg1;
    ((u8 *)g_BattleActors[arg0])[0x35] = 0;
    if (g_BattleActors[arg0] != NULL) {
        BattleAppendActorCommandBytes(g_BattleActors[arg0], g_BattleActors[arg0], g_BattleBlockPool, arg2);
    }
}

void BattleSwitchActorAndQueueCommand(u16 arg0, u16 arg1, void *arg2) {
    g_BattleCurrentActorSlot = arg0;
    g_BattleCommandActorMask = arg1;
    g_BattleActorSwitchFlag = 1;
    ((u8 *)g_BattleActors[arg0])[0x35] = 1;
    g_NumFlaggedTimerWorkListEntries = 0;
    g_FlagTimerWorkListAdds = 1;
    BattleSetCurrentSpriteAndTarget(arg0, BattleFindFirstActorInMask());
    g_BattleCommandRowIndex = 1;
    g_BattleActorCommandIds[BattleFindFirstActorInMask()] = 0;
    if (g_BattleActors[arg0] != NULL) {
        BattleAppendActorCommandBytes(g_BattleActors[arg0], g_BattleActors[arg0], g_BattleBlockPool, arg2);
    }
}
void BattleQueueActorCommandPreservingSelection(u16 arg0, u16 arg1, void *arg2) {
    u16 savedIdx;
    u16 savedUnk;

    savedIdx = g_BattleCurrentActorSlot;
    savedUnk = g_BattleCommandActorMask;
    g_BattleCurrentActorSlot = arg0;
    g_BattleCommandActorMask = arg1;
    ((u8 *)g_BattleActors[arg0])[0x35] = 0;
    if (g_BattleActors[arg0] != NULL) {
        if ((s32)arg0 != BattleFindFirstActorInMask()) {
            BattleAppendActorCommandBytes(g_BattleActors[arg0], g_BattleActors[arg0], g_BattleBlockPool, arg2);
        }
    }
    g_BattleCurrentActorSlot = savedIdx;
    g_BattleCommandActorMask = savedUnk;
}
