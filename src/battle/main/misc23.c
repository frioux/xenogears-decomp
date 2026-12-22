#include "common.h"
#include "psyq/libgte.h"
#include "psyq/libgpu.h"
#include "psyq/inline_c.h"
#include "battle/actor.h"
#include "libgear/main.h"
#include "system/memory.h"

extern u8 *g_BattleClearColorA;
extern u8 *g_BattleClearColorB;
extern u8 *g_BattleBackdropData;
extern u8 *g_BattleStageQuadBanks; /* [2] in misc22; only element 0 is used here */
/* Array view of the same symbol, for the two colour-tint functions. Their guards have to be pointer tests, and
   over the scalar extern 'g_BattleStageQuadBanks[0] != NULL' tests a BYTE
   (2 instructions and 8 bytes too many). */
extern u8 *g_BattlePartPrimBuffersArray[2] __asm__("g_BattleStageQuadBanks");
extern u8 g_BattleTrailQuadPool[];
extern u8 g_BattleBlockPool[];
extern u16 g_BattleCurrentActorSlot;
extern u16 g_BattleCommandActorMask;
extern BattleActor *g_BattleActors[];

extern void BattleFreeBlockPool(u8 *);
extern void BattleFreeTrailQuadPool(u8 *);
extern void BattleFreeActor(s32);
extern void BattleStartOrQueueActorAction(void *, void *, void *, void *);
extern s32 BattleFindFirstActorInMask(void);
extern void BattleFreeTextureAnimation(void *);
extern void BattleRestoreUntintedColors(void);
extern void BattleSetCurrentSpriteAndTarget(s32, s32);
extern void BattleInitializeTextureAnimation(void *, s32, u16, u32, s32, s16, s16, s16, s16, s16, s16, s16, s16, u32, u32, s16, s16, s16, s32);

extern u8 *g_BattleStageActor;
// The stage image the tint is applied to. Its unused byte at +0x11 is the "tint changed" flag.
extern Temp8 g_BattleImage;
extern u8 *g_BattleColorTintBase;
extern void *g_BattleColorTintWork;
extern u8 g_BattleActorSwitchFlag;
extern u8 g_FlagTimerWorkListAdds;
extern s32 g_NumFlaggedTimerWorkListEntries;
extern s32 g_BattleCommandRowIndex;
extern u8 g_BattleActorCommandIds[];

// One colour tint: the four of them are applied to the stage image and the prim colours in order.
typedef struct {
    /* 0x0 */ u8 isActive;
    /* 0x1 */ u8 mode; // how the source colour enters: whole, halved, quartered, averaged, or not at all
    /* 0x2 */ u8 weight; // of 32: how much of the source colour is mixed back in
    /* 0x3 */ s8 red; // added, times 8
    /* 0x4 */ s8 green;
    /* 0x5 */ s8 blue;
} BattleColorTint; // Size: 0x6
extern BattleColorTint g_BattleColorTintParams[4];

// One 8-byte colour record of the sprite palette stream BattleRestoreUntintedColors copies the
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

// BattleRestoreUntintedColors's view of g_BattleBackdropData: the two per-slot colour
// arrays it writes, at the two strides the renderer walks them with.
typedef struct {
    /* 0x0000 */ u8 unk0[0x16E0];
    /* 0x16E0 */ BattleColorSlot flatColors[4];
    /* 0x1740 */ BattleColorBlock gradColors[4];
} BattleSpriteColorView; // Size: 0x17D0

// The same function's view of g_BattleStageQuadBanks[0].
typedef struct {
    /* 0x284 */ u8 unk0[0x284];
    /* 0x284 */ BattleColorSlot flatColors[4];
    /* 0x2E4 */ BattleColorBlock gradColors[2];
} BattlePartColorView; // Size: 0x32C

// One 0x10-byte record of BattleCloth::pSpheres: a sphere the cloth is kept
// out of.
typedef struct {
    /* 0x0 */ u16 sourceX; // the sphere centre in its joint's space; x/y/z below are it transformed
    /* 0x2 */ u16 sourceY;
    /* 0x4 */ u16 sourceZ;
    /* 0x6 */ u16 jointIndex;
    /* 0x8 */ s16 x;
    /* 0xA */ s16 y;
    /* 0xC */ s16 z;
    /* 0xE */ s16 radius; // 4096 = its own size
} BattleClothSphere; // Size: 0x10

// One point of a cloth (stride 0x18), hanging from the one before it in its column.
typedef struct {
    /* 0x0  */ s16 linkLength; // distance to the next point of the column; 0 ends the column
    /* 0x2  */ s16 gravity; // added to the direction's y before it is normalised
    /* 0x4  */ s16 x;
    /* 0x6  */ s16 y;
    /* 0x8  */ s16 z;
    /* 0xA  */ s16 numNormals;
    /* 0xC  */ s32 nx;
    /* 0x10 */ s32 ny;
    /* 0x14 */ s32 nz;
} BattleClothPoint; // Size: 0x18

// One textured triangle of a cloth: its three points, then one Gouraud triangle per display buffer.
typedef struct {
    /* 0x0 */ s16 pointIndex0;
    /* 0x2 */ s16 pointIndex1;
    /* 0x4 */ s16 pointIndex2;
    /* 0x6 */ s16 pad6;
    /* 0x8 */ POLY_GT3 polys[2];
} BattleClothTriangle; // Size: 0x58

// Hanging cloth: one record of BattleActor.pCloths.
typedef struct {
    /* 0x0  */ u16 spriteIndex; // the joint it hangs from; negative: the entry is free
    /* 0x2  */ u16 pad2;
    /* 0x4  */ s16 numVectors; // SVECTOR count for pVectors
    /* 0x6  */ s16 numTriangles; // count of pTriangles
    /* 0x8  */ s16 numPoints; // point count of the block pPoints[0] starts
    /* 0xA  */ s16 numSpheres; // count of pSpheres
    /* 0xC  */ u8 red0; // the colours of its front and back
    /* 0xD  */ u8 green0;
    /* 0xE  */ u8 blue0;
    /* 0xF  */ u8 red1;
    /* 0x10 */ u8 green1;
    /* 0x11 */ u8 blue1;
    /* 0x12 */ u16 pad12;
    /* 0x14 */ SVECTOR *pVectors;
    /* 0x18 */ BattleClothSphere *pSpheres;
    /* 0x1C */ BattleClothPoint **pPoints; // one run of points per vector
    /* 0x20 */ BattleClothTriangle *pTriangles;
} BattleCloth; // Size: 0x24

// 0xE-byte node of the tree rooted at g_BattleTriangles, indexed by g_BattleTriangleCount.
typedef struct {
    /* 0x0 */ s16 vertexIndex0; // the triangle's three vertices, indexes into g_BattleTriangleVertices
    /* 0x2 */ s16 vertexIndex1;
    /* 0x4 */ s16 vertexIndex2;
    /* 0x6 */ s16 neighborIndex0; // the triangles across its three edges, searched in this order; negative = none
    /* 0x8 */ s16 neighborIndex1;
    /* 0xA */ s16 neighborIndex2;
    /* 0xC */ u8 unkC;
    /* 0xD */ u8 visitStamp; // set to g_BattleTriangleVisitStamp once the triangle was tested
} BattleTriangle; // Size: 0xE

// The streamed stage record g_BattleStageData points at. misc29.c declares the
// same record as BattleStageData and owns the two SVEC origins at 0x47C/0x482.
typedef struct {
    /* 0x000 */ u8 unk0[0x344];
    /* 0x344 */ s16 modelScale; // scaled into an actor's scale when its caller passes no skeleton entries
    /* 0x346 */ u8 unk346[0x2];
    /* 0x348 */ s16 blockPoolSize;  // size passed to BattleCreateBlockPool
    /* 0x34A */ s16 spritePoolSize; // size passed to BattleCreateTrailQuadPool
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
// and their count, or a NULL pParts while the slot is free. BattleInitActorSystem
// clears all BATTLE_MODEL_SLOT_COUNT of them.
typedef struct {
    /* 0x0 */ void **pParts;
    /* 0x4 */ u32 count;
} BattleModelPartList; // Size: 0x8

extern BattleModelPartList g_BattleMeshSlots[];

extern s32 g_GfxOTDepthShift;
extern s32 g_BattleActorStepTimer;
extern u16 g_BattleClothSwayPhase;
extern u8 g_BattleActorShadowsEnabled;
extern u16 g_BattleShadeAngle;
extern u8 g_BattleActorDrawEnabled;
extern u8 g_BattleLightStrengths[];
extern BattleStageData *g_BattleStageData;
extern void BattleCreateBlockPool(u8 *, s32);
extern void BattleCreateTrailQuadPool(u8 *, s32);
extern void BattleClearCameraTweens(void);
extern void BattleFreeModelMesh(void *, s32);
extern void SoundRemoveSedsEntry(void *);
extern void BattleFreeAllSpriteBlocks(u8 *, void *);
extern void BattleFreeSpriteBlocksByTag(u8 *, void *, u8);
extern void BattleFreeModelSkeleton(void *);
extern void BattleFreeActorBuffer(void *);

extern s32 g_BattleTriangleVertices;
extern s32 g_BattleTriangleCount;
extern s32 g_BattleTriangles;
extern u8 g_BattleTriangleVisitStamp;
extern s32 BattleSearchTriangleNeighbors(s32, s32, s32);

s32 BattleFindGroundTriangle(s32 pPoint, s32 startIndex, s32 depth) {
    s32 result;
    s32 i;

    if (g_BattleTriangleVertices == 0) {
        return -1;
    }
    if (g_BattleTriangles == 0) {
        return -1;
    }
    if (startIndex >= g_BattleTriangleCount) {
        return -1;
    }
    for (i = 0; i < depth; i++) {
        result = BattleSearchTriangleNeighbors(pPoint, startIndex, depth);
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
        ((BattleTriangle *)(i * 14 + g_BattleTriangles))->visitStamp = 0;
    }
    return result;
}
s32 BattleTestPointInTriangle(SVECTOR *pBase, SVECTOR *pA, SVECTOR *pB, SVECTOR *pC) {
    VECTOR edge;
    VECTOR toPoint;
    VECTOR n;

    edge.vx = pA->vx - pBase->vx;
    edge.vy = 0;
    edge.vz = pA->vz - pBase->vz;
    toPoint.vx = pC->vx - pBase->vx;
    toPoint.vy = 0;
    toPoint.vz = pC->vz - pBase->vz;
    OuterProduct0(&edge, &toPoint, &n);
    if (n.vy < 0) {
        return 0;
    }
    edge.vx = pB->vx - pA->vx;
    edge.vy = 0;
    edge.vz = pB->vz - pA->vz;
    toPoint.vx = pC->vx - pA->vx;
    toPoint.vy = 0;
    toPoint.vz = pC->vz - pA->vz;
    OuterProduct0(&edge, &toPoint, &n);
    if (n.vy < 0) {
        return 0;
    }
    edge.vx = pBase->vx - pB->vx;
    edge.vy = 0;
    edge.vz = pBase->vz - pB->vz;
    toPoint.vx = pC->vx - pB->vx;
    toPoint.vy = 0;
    toPoint.vz = pC->vz - pB->vz;
    OuterProduct0(&edge, &toPoint, &n);
    return -(n.vy >= 0);
}
void BattleProjectPointOntoTriangle(SVECTOR *pBase, SVECTOR *pA, SVECTOR *pB, SVECTOR *pOut, VECTOR *pNormal) {
    VECTOR nA;
    VECTOR nB;
    long delta[3];

    delta[0] = pA->vx - pBase->vx;
    delta[1] = pA->vy - pBase->vy;
    delta[2] = pA->vz - pBase->vz;
    VectorNormal((VECTOR *)delta, &nA);
    delta[0] = pB->vx - pBase->vx;
    delta[1] = pB->vy - pBase->vy;
    delta[2] = pB->vz - pBase->vz;
    VectorNormal((VECTOR *)delta, &nB);
    OuterProduct12(&nA, &nB, pNormal);
    if (pNormal->vy == 0) {
        pOut->vy = 0;
    } else {
        pOut->vy = pBase->vy + (-((pOut->vx - pBase->vx) * pNormal->vx) - (pOut->vz - pBase->vz) * pNormal->vz) / pNormal->vy;
    }
}
s32 BattleSearchTriangleNeighbors(s32 pPoint, s32 index, s32 depth) {
    s32 result;
    s32 secondResult;
    s32 thirdResult;

    if (index < 0) {
        return -1;
    }
    if (((BattleTriangle *)(index * 14 + g_BattleTriangles))->visitStamp != g_BattleTriangleVisitStamp) {
        ((BattleTriangle *)(index * 14 + g_BattleTriangles))->visitStamp = g_BattleTriangleVisitStamp;
        result = BattleTestPointInTriangle((void *)(((BattleTriangle *)(index * 14 + g_BattleTriangles))->vertexIndex0 * 8 + g_BattleTriangleVertices),
                               (void *)(((BattleTriangle *)(index * 14 + g_BattleTriangles))->vertexIndex1 * 8 + g_BattleTriangleVertices),
                               (void *)(((BattleTriangle *)(index * 14 + g_BattleTriangles))->vertexIndex2 * 8 + g_BattleTriangleVertices), pPoint);
        if (result == -1) {
            return index;
        }
    }
    if (depth <= 0) {
        return -1;
    }
    result = BattleSearchTriangleNeighbors(pPoint, ((BattleTriangle *)(index * 14 + g_BattleTriangles))->neighborIndex0, depth - 1);
    if (result >= 0) {
        return result;
    }
    secondResult = BattleSearchTriangleNeighbors(pPoint, ((BattleTriangle *)(index * 14 + g_BattleTriangles))->neighborIndex1, depth - 1);
    if (secondResult >= 0) {
        return secondResult;
    }
    thirdResult = BattleSearchTriangleNeighbors(pPoint, ((BattleTriangle *)(index * 14 + g_BattleTriangles))->neighborIndex2, depth - 1);
    if (thirdResult < 0) {
        thirdResult = -1;
    }
    return thirdResult;
}

void BattleSetClearColorPointers(s32 sourceA, s32 sourceB) {
    g_BattleClearColorA = (u8 *)sourceA;
    g_BattleClearColorB = (u8 *)sourceB;
}

extern s16 g_BattleStageImageWidth;
extern s16 g_BattleStageImageX;
extern s16 g_BattleStageImageY;
extern s16 g_BattleStageImageHeight;

void BattleInitColorTintTable(void) {
    Temp8 *pTexture;
    u8 *pDst;
    s32 i;

    for (i = 0; i < 4; i++) {
        g_BattleColorTintParams[i].isActive = 0;
    }
    pTexture = ((BattleActor *)g_BattleStageActor)->pTextures;
    for (i = 0; i < ((BattleActor *)g_BattleStageActor)->numTextures; i++) {
        if (pTexture->isLoaded != 0) {
            // Through void** so gcc reloads the image-list pointer and its count every iteration, as
            // retail does; a typed store through pSource lets it hoist both (3 instructions short).
            *(void **)pTexture = &g_BattleImage;
        }
        pTexture++;
    }
    BattleInitializeTextureAnimation(&g_BattleImage, 0, 1, 0x601, 0, g_BattleStageImageX, g_BattleStageImageY, 0, 0, 0, 0, g_BattleStageImageX, g_BattleStageImageY, g_BattleStageImageWidth, g_BattleStageImageHeight, 0, 0, 0, 0);
    g_BattleImage.pResultPixels = NULL;
    g_BattleColorTintBase = HeapAlloc(0x88, 1);
    g_BattleColorTintWork = HeapAlloc(0x88, 1);
    pDst = g_BattleColorTintBase;
    for (i = 0; i < 4; i++) {
        if (g_BattleBackdropData != NULL) {
            pDst[0] = ((BattleSpriteColorView *)g_BattleBackdropData)->gradColors[i].colours[0].red;
            pDst[1] = ((BattleSpriteColorView *)g_BattleBackdropData)->gradColors[i].colours[0].green;
            pDst[2] = ((BattleSpriteColorView *)g_BattleBackdropData)->gradColors[i].colours[0].blue;
            pDst += 4;
            pDst[0] = ((BattleSpriteColorView *)g_BattleBackdropData)->gradColors[i].colours[1].red;
            pDst[1] = ((BattleSpriteColorView *)g_BattleBackdropData)->gradColors[i].colours[1].green;
            pDst[2] = ((BattleSpriteColorView *)g_BattleBackdropData)->gradColors[i].colours[1].blue;
            pDst += 4;
            pDst[0] = ((BattleSpriteColorView *)g_BattleBackdropData)->gradColors[i].colours[2].red;
            pDst[1] = ((BattleSpriteColorView *)g_BattleBackdropData)->gradColors[i].colours[2].green;
            pDst[2] = ((BattleSpriteColorView *)g_BattleBackdropData)->gradColors[i].colours[2].blue;
            pDst += 4;
            pDst[0] = ((BattleSpriteColorView *)g_BattleBackdropData)->gradColors[i].colours[3].red;
            pDst[1] = ((BattleSpriteColorView *)g_BattleBackdropData)->gradColors[i].colours[3].green;
            pDst[2] = ((BattleSpriteColorView *)g_BattleBackdropData)->gradColors[i].colours[3].blue;
            pDst += 4;
            pDst[0] = ((BattleSpriteColorView *)g_BattleBackdropData)->flatColors[i].red;
            pDst[1] = ((BattleSpriteColorView *)g_BattleBackdropData)->flatColors[i].green;
            pDst[2] = ((BattleSpriteColorView *)g_BattleBackdropData)->flatColors[i].blue;
            pDst += 4;
        } else {
            pDst += 0x14;
        }
        if (g_BattlePartPrimBuffersArray[0] != NULL) {
            pDst[0] = ((BattlePartColorView *)g_BattlePartPrimBuffersArray[0])->flatColors[i].red;
            pDst[1] = ((BattlePartColorView *)g_BattlePartPrimBuffersArray[0])->flatColors[i].green;
            pDst[2] = ((BattlePartColorView *)g_BattlePartPrimBuffersArray[0])->flatColors[i].blue;
        }
        pDst += 4;
    }
    for (i = 0; i < 2; i++) {
        if (g_BattlePartPrimBuffersArray[0] != NULL) {
            pDst[0] = ((BattlePartColorView *)g_BattlePartPrimBuffersArray[0])->gradColors[i].colours[0].red;
            pDst[1] = ((BattlePartColorView *)g_BattlePartPrimBuffersArray[0])->gradColors[i].colours[0].green;
            pDst[2] = ((BattlePartColorView *)g_BattlePartPrimBuffersArray[0])->gradColors[i].colours[0].blue;
            pDst += 4;
            pDst[0] = ((BattlePartColorView *)g_BattlePartPrimBuffersArray[0])->gradColors[i].colours[1].red;
            pDst[1] = ((BattlePartColorView *)g_BattlePartPrimBuffersArray[0])->gradColors[i].colours[1].green;
            pDst[2] = ((BattlePartColorView *)g_BattlePartPrimBuffersArray[0])->gradColors[i].colours[1].blue;
            pDst += 4;
            pDst[0] = ((BattlePartColorView *)g_BattlePartPrimBuffersArray[0])->gradColors[i].colours[2].red;
            pDst[1] = ((BattlePartColorView *)g_BattlePartPrimBuffersArray[0])->gradColors[i].colours[2].green;
            pDst[2] = ((BattlePartColorView *)g_BattlePartPrimBuffersArray[0])->gradColors[i].colours[2].blue;
            pDst += 4;
            pDst[0] = ((BattlePartColorView *)g_BattlePartPrimBuffersArray[0])->gradColors[i].colours[3].red;
            pDst[1] = ((BattlePartColorView *)g_BattlePartPrimBuffersArray[0])->gradColors[i].colours[3].green;
            pDst[2] = ((BattlePartColorView *)g_BattlePartPrimBuffersArray[0])->gradColors[i].colours[3].blue;
            pDst += 4;
        } else {

            pDst += 0x10;
        }
    }
    pDst[0] = g_BattleClearColorA[0];
    pDst[1] = g_BattleClearColorA[1];
    pDst[2] = g_BattleClearColorA[2];
    pDst += 4;
    pDst[0] = g_BattleClearColorB[0];
    pDst[1] = g_BattleClearColorB[1];
    pDst[2] = g_BattleClearColorB[2];
}
void BattleSetColorTint(s32 tintIndex, s32 mode, s32 weight, s32 red, s32 green, s32 blue) {
    if (tintIndex < 4) {
        if (mode >= 0) {
            g_BattleImage.unk11 = 1;
            g_BattleColorTintParams[tintIndex].isActive = 1;
            g_BattleColorTintParams[tintIndex].mode = mode;
            g_BattleColorTintParams[tintIndex].weight = weight;
            g_BattleColorTintParams[tintIndex].red = red;
            g_BattleColorTintParams[tintIndex].green = green;
            g_BattleColorTintParams[tintIndex].blue = blue;
        } else {
            g_BattleColorTintParams[tintIndex].isActive = 0;
        }
    }
}

void BattleRestoreUntintedColors(void) {
    u8 *pSrc;
    s32 i;

    pSrc = g_BattleColorTintBase;
    for (i = 0; i < 4; i++) {
        if (g_BattleBackdropData != NULL) {
            ((BattleSpriteColorView *)g_BattleBackdropData)->gradColors[i].colours[0].red = pSrc[0];
            ((BattleSpriteColorView *)g_BattleBackdropData)->gradColors[i].colours[0].green = pSrc[1];
            ((BattleSpriteColorView *)g_BattleBackdropData)->gradColors[i].colours[0].blue = pSrc[2];
            pSrc += 4;
            ((BattleSpriteColorView *)g_BattleBackdropData)->gradColors[i].colours[1].red = pSrc[0];
            ((BattleSpriteColorView *)g_BattleBackdropData)->gradColors[i].colours[1].green = pSrc[1];
            ((BattleSpriteColorView *)g_BattleBackdropData)->gradColors[i].colours[1].blue = pSrc[2];
            pSrc += 4;
            ((BattleSpriteColorView *)g_BattleBackdropData)->gradColors[i].colours[2].red = pSrc[0];
            ((BattleSpriteColorView *)g_BattleBackdropData)->gradColors[i].colours[2].green = pSrc[1];
            ((BattleSpriteColorView *)g_BattleBackdropData)->gradColors[i].colours[2].blue = pSrc[2];
            pSrc += 4;
            ((BattleSpriteColorView *)g_BattleBackdropData)->gradColors[i].colours[3].red = pSrc[0];
            ((BattleSpriteColorView *)g_BattleBackdropData)->gradColors[i].colours[3].green = pSrc[1];
            ((BattleSpriteColorView *)g_BattleBackdropData)->gradColors[i].colours[3].blue = pSrc[2];
            pSrc += 4;
            ((BattleSpriteColorView *)g_BattleBackdropData)->flatColors[i].red = pSrc[0];
            ((BattleSpriteColorView *)g_BattleBackdropData)->flatColors[i].green = pSrc[1];
            ((BattleSpriteColorView *)g_BattleBackdropData)->flatColors[i].blue = pSrc[2];
            pSrc += 4;
        } else {
            pSrc += 0x14;
        }
        if (g_BattlePartPrimBuffersArray[0] != NULL) {
            ((BattlePartColorView *)g_BattlePartPrimBuffersArray[0])->flatColors[i].red = pSrc[0];
            ((BattlePartColorView *)g_BattlePartPrimBuffersArray[0])->flatColors[i].green = pSrc[1];
            ((BattlePartColorView *)g_BattlePartPrimBuffersArray[0])->flatColors[i].blue = pSrc[2];
        }
        pSrc += 4;
    }
    for (i = 0; i < 2; i++) {
        if (g_BattlePartPrimBuffersArray[0] != NULL) {
            ((BattlePartColorView *)g_BattlePartPrimBuffersArray[0])->gradColors[i].colours[0].red = pSrc[0];
            ((BattlePartColorView *)g_BattlePartPrimBuffersArray[0])->gradColors[i].colours[0].green = pSrc[1];
            ((BattlePartColorView *)g_BattlePartPrimBuffersArray[0])->gradColors[i].colours[0].blue = pSrc[2];
            pSrc += 4;
            ((BattlePartColorView *)g_BattlePartPrimBuffersArray[0])->gradColors[i].colours[1].red = pSrc[0];
            ((BattlePartColorView *)g_BattlePartPrimBuffersArray[0])->gradColors[i].colours[1].green = pSrc[1];
            ((BattlePartColorView *)g_BattlePartPrimBuffersArray[0])->gradColors[i].colours[1].blue = pSrc[2];
            pSrc += 4;
            ((BattlePartColorView *)g_BattlePartPrimBuffersArray[0])->gradColors[i].colours[2].red = pSrc[0];
            ((BattlePartColorView *)g_BattlePartPrimBuffersArray[0])->gradColors[i].colours[2].green = pSrc[1];
            ((BattlePartColorView *)g_BattlePartPrimBuffersArray[0])->gradColors[i].colours[2].blue = pSrc[2];
            pSrc += 4;
            ((BattlePartColorView *)g_BattlePartPrimBuffersArray[0])->gradColors[i].colours[3].red = pSrc[0];
            ((BattlePartColorView *)g_BattlePartPrimBuffersArray[0])->gradColors[i].colours[3].green = pSrc[1];
            ((BattlePartColorView *)g_BattlePartPrimBuffersArray[0])->gradColors[i].colours[3].blue = pSrc[2];
            pSrc += 4;
        } else {
            pSrc += 0x10;
        }
    }
    g_BattleClearColorA[0] = pSrc[0];
    g_BattleClearColorA[1] = pSrc[1];
    g_BattleClearColorA[2] = pSrc[2];
    pSrc += 4;
    g_BattleClearColorB[0] = pSrc[0];
    g_BattleClearColorB[1] = pSrc[1];
    g_BattleClearColorB[2] = pSrc[2];
}

void BattleApplyColorTint(u8 *pDst, s32 index, u8 *pSrc) {
    s32 r;
    s32 g;
    s32 b;
    s32 average;
    s32 weight;

    r = g_BattleColorTintParams[index].red * 8;
    g = g_BattleColorTintParams[index].green * 8;
    b = g_BattleColorTintParams[index].blue * 8;
    if (g_BattleColorTintParams[index].isActive != 0) {
        switch (g_BattleColorTintParams[index].mode) {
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
            average = (pSrc[0] + pSrc[1] + pSrc[2]) / 3;
            r += average;
            g += average;
            b += average;
            break;
        case 4:
            r = 0;
            g = 0;
            b = 0;
            break;
        }
    }
    weight = g_BattleColorTintParams[index].weight;
    r += (pSrc[0] - r) * weight / 32;
    g += (pSrc[1] - g) * weight / 32;
    b += (pSrc[2] - b) * weight / 32;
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

extern void func_80025D4C(s32, u16 *, u16 *, u16 *, s32, s32, s32, s32, s32);
extern void func_80026F44(s32, s32, void *, void *);

void BattleApplyStageColorTints(void) {
    u32 *pData;
    s32 i;
    s32 j;

    if (g_BattleImage.unk11 == 0) {
        return;
    }
    if (g_BattleImage.isLoaded == 0) {
        return;
    }
    g_BattleImage.unk11 = 0;
    memcpy(g_BattleImage.pStartPixels, g_BattleImage.pPixels, g_BattleStageImageWidth * g_BattleStageImageHeight * 2);
    memcpy(g_BattleColorTintWork, g_BattleColorTintBase, 0x88);
    for (i = 0; i < 4; i++) {
        if (g_BattleColorTintParams[i].isActive == 0) {
            continue;
        }
        switch (g_BattleColorTintParams[i].mode) {
        case 0:
        case 1:
        case 2:
        case 3:
            func_80025D4C(g_BattleStageImageWidth * g_BattleStageImageHeight, g_BattleImage.pStartPixels, g_BattleImage.pStartPixels,
                          g_BattleImage.pStartPixels, g_BattleColorTintParams[i].red, g_BattleColorTintParams[i].green,
                          g_BattleColorTintParams[i].blue, g_BattleColorTintParams[i].mode, g_BattleColorTintParams[i].weight);
            break;
        case 4:
            func_80026F44(g_BattleStageImageWidth * g_BattleStageImageHeight, g_BattleColorTintParams[i].weight, g_BattleImage.pStartPixels,
                          g_BattleImage.pPixels);
            break;
        }
        pData = g_BattleColorTintWork;
        for (j = 0; j < 4; j++) {
            if (g_BattleBackdropData != NULL) {
                BattleApplyColorTint((mem_addr)g_BattleBackdropData + 0x173C + j * 0x24 + 4, i, (u8 *)pData++);
                BattleApplyColorTint((mem_addr)g_BattleBackdropData + 0x173C + j * 0x24 + 0xC, i, (u8 *)pData++);
                BattleApplyColorTint((mem_addr)g_BattleBackdropData + 0x173C + j * 0x24 + 0x14, i, (u8 *)pData++);
                BattleApplyColorTint((mem_addr)g_BattleBackdropData + 0x173C + j * 0x24 + 0x1C, i, (u8 *)pData++);
                BattleApplyColorTint((mem_addr)g_BattleBackdropData + 0x16DC + j * 0x18 + 4, i, (u8 *)pData++);
            } else {
                pData += 5;
            }
            if (g_BattleStageQuadBanks != NULL) {
                BattleApplyColorTint((mem_addr)g_BattleStageQuadBanks + 0x280 + j * 0x18 + 4, i, (u8 *)pData++);
            } else {
                pData += 1;
            }
        }
        for (j = 0; j < 2; j++) {
            if (g_BattleStageQuadBanks != NULL) {
                BattleApplyColorTint((mem_addr)g_BattleStageQuadBanks + 0x2E0 + j * 0x24 + 4, i, (u8 *)pData++);
                BattleApplyColorTint((mem_addr)g_BattleStageQuadBanks + 0x2E0 + j * 0x24 + 0xC, i, (u8 *)pData++);
                BattleApplyColorTint((mem_addr)g_BattleStageQuadBanks + 0x2E0 + j * 0x24 + 0x14, i, (u8 *)pData++);
                BattleApplyColorTint((mem_addr)g_BattleStageQuadBanks + 0x2E0 + j * 0x24 + 0x1C, i, (u8 *)pData++);
            } else {
                pData += 4;
            }
        }
        BattleApplyColorTint(g_BattleClearColorA, i, (u8 *)pData++);
        BattleApplyColorTint(g_BattleClearColorB, i, (u8 *)pData);
    }
    LoadImage(&g_BattleImage.rect, g_BattleImage.pStartPixels);
}












void BattleFreeColorTint(void) {
    Temp8 *pRecord;
    s32 i;

    if (g_BattleImage.isLoaded != 0) {
        pRecord = g_BattleActors[31]->pTextures;
        for (i = 0; i < g_BattleActors[31]->numTextures; i++) {
            if (pRecord->isLoaded != 0) {
                pRecord->pSource = NULL;
            }
            pRecord++;
        }
        LoadImage(&g_BattleImage.rect, (u_long *)g_BattleImage.pPixels);
        DrawSync(0);
        BattleFreeTextureAnimation(&g_BattleImage);
    }
    BattleRestoreUntintedColors();
    HeapFree(g_BattleColorTintBase);
    HeapFree(g_BattleColorTintWork);
}
// Builds one hanging strip: its points from the resource, two textured triangles per cell between
// neighbouring point columns, and the spheres it is kept out of. Twin of lib_gear func_801E1A14.
void BattleInitializeCloth(BattleCloth *pEntry, u16 *pCur, s32 rowBase, s32 scale, s16 texX, s16 texY, s16 texZ,
                   s32 numSpheres, s16 tileX, s16 tileY, s16 uSpan, s16 vSpan, s16 clutX, s16 clutY, u8 red0,
                   u8 green0, u8 blue0, u8 red1, u8 green1, u8 blue1) {
    SVECTOR *pVector;
    BattleClothPoint** pPoints;
    BattleClothPoint *pPointData;
    BattleClothPoint *pPoint;
    BattleClothTriangle *pTriangle;
    BattleClothSphere *pSphere;
    u16 *pCount;
    u16 *pData;
    u8 *pIndex;
    s16 pageX;
    s16 pageY;
    s16 texU;
    s16 texV;
    s32 row;
    u16 tpage;
    u16 clut;
    s16 rowStep;
    s16 uStep;
    u16 numExtra;
    s32 numRows;
    s32 i;
    s32 j;
    s32 k;

    pEntry->numVectors = *pCur++;
    pEntry->numTriangles = *pCur++ << 1;
    HeapChangeCurrentUser(HEAP_USER_MASA, NULL);

    pVector = HeapAlloc(pEntry->numVectors * sizeof(SVECTOR), 0);
    if (pVector == NULL) {
        pEntry->pVectors = NULL;
        return;
    }
    pEntry->pVectors = pVector;
    for (i = 0; i < pEntry->numVectors; i++) {
        pVector->vx = (*pCur++ + texX) * scale / 4096;
        pVector->vy = (*pCur++ + texY) * scale / 4096;
        pVector->vz = (*pCur++ + texZ) * scale / 4096;
        pVector++;
    }

    numExtra = pCur[pEntry->numVectors];
    pEntry->numPoints = numExtra + pEntry->numVectors;
    pPoints = HeapAlloc(pEntry->numVectors * sizeof(BattleClothPoint *), 0);
    if (pPoints == NULL) {
        pEntry->pVectors = NULL;
        HeapFree(NULL);
        return;
    }
    pEntry->pPoints = pPoints;

    pCount = pCur;
    pData = pCount + pEntry->numVectors + 1;
    pIndex = (u8 *)(pData + numExtra);
    pPoint = HeapAlloc((numExtra + pEntry->numVectors) * sizeof(BattleClothPoint), 0);
    if (pPoint == NULL) {
        pEntry->pVectors = NULL;
        HeapFree(NULL);
        HeapFree(pEntry->pPoints);
        return;
    }
    pPointData = pPoint;

    pVector = pEntry->pVectors;
    for (i = 0; i < pEntry->numVectors; i++) {
        *pPoints = pPoint;
        for (j = 0; j < *pCount; j++) {
            pPoint->linkLength = *pData++ * scale / 4096;
            pPoint->gravity = *pIndex++ + rowBase;
            pPoint->x = pVector->vx;
            pPoint->y = pVector->vy;
            pPoint->z = pVector->vz;
            pPoint++;
        }
        pPoint->linkLength = 0;
        pPoint->gravity = 0;
        pPoint->x = pVector->vx;
        pPoint->y = pVector->vy;
        pPoint->z = pVector->vz;
        pPoint++;
        pPoints++;
        pCount++;
        pVector++;
    }

    pCount = pCur;
    pTriangle = HeapAlloc(pEntry->numTriangles * sizeof(BattleClothTriangle), 0);
    if (pTriangle == NULL) {
        pEntry->pVectors = NULL;
        HeapFree(NULL);
        HeapFree(pEntry->pPoints);
        HeapFree(pPointData);
        return;
    }
    pEntry->pTriangles = pTriangle;

    pageX = tileX / 64 * 64;
    pageY = tileY / 256 * 256;
    tpage = GetTPage(0, 1, pageX, pageY);
    clut = GetClut(clutX, clutY);
    texU = (tileX - pageX) * 4;
    texV = tileY - pageY;
    uStep = uSpan / (pEntry->numVectors - 1);
    row = 0;
    for (i = 0; i < pEntry->numVectors - 1; i++) {
        numRows = pCount[0] < pCount[1] ? pCount[0] : pCount[1];
        rowStep = vSpan / numRows;
        for (j = 0; j < numRows; j++) {
            pTriangle->pointIndex0 = row + j;
            pTriangle->pointIndex1 = row + j + *pCount + 1;
            pTriangle->pointIndex2 = row + j + 1;
            for (k = 0; k < 2; k++) {
                SetPolyGT3(&pTriangle->polys[k]);
                pTriangle->polys[k].tpage = tpage;
                pTriangle->polys[k].clut = clut;
                setUV3(&pTriangle->polys[k], texU + uStep * i, texV + rowStep * j, texU + uStep * (i + 1), texV + rowStep * j, texU + uStep * i,
                       texV + rowStep * (j + 1));
            }
            pTriangle++;
            pTriangle->pointIndex0 = row + j + *pCount + 1;
            pTriangle->pointIndex1 = row + j + *pCount + 2;
            pTriangle->pointIndex2 = row + j + 1;
            for (k = 0; k < 2; k++) {
                SetPolyGT3(&pTriangle->polys[k]);
                pTriangle->polys[k].tpage = tpage;
                pTriangle->polys[k].clut = clut;
                setUV3(&pTriangle->polys[k], texU + uStep * (i + 1), texV + rowStep * j, texU + uStep * (i + 1), texV + rowStep * (j + 1), texU + uStep * i,
                       texV + rowStep * (j + 1));
            }
            pTriangle++;
        }
        row += *pCount + 1;
        pCount++;
    }

    pEntry->red0 = red0;
    pEntry->green0 = green0;
    pEntry->blue0 = blue0;
    pEntry->red1 = red1;
    pEntry->green1 = green1;
    pEntry->blue1 = blue1;
    pEntry->numSpheres = numSpheres;
    if ((s16)numSpheres > 0) {
        pSphere = HeapAlloc((s16)numSpheres * sizeof(BattleClothSphere), 0);
        if (pSphere == NULL) {
            pEntry->numSpheres = 0;
        }
        pEntry->pSpheres = pSphere;
        for (i = 0; i < pEntry->numSpheres; i++) {
            pSphere->sourceX = 0;
            pSphere->sourceY = 0;
            pSphere->sourceZ = 0;
            pSphere->jointIndex = 0;
            pSphere->x = 0;
            pSphere->y = 0;
            pSphere->z = 0;
            pSphere->radius = 0;
            pSphere++;
        }
    } else {
        pEntry->pSpheres = NULL;
    }
}










// Swings the trail points of one model list entry, keeps them out of its spheres,
// then lights and draws the triangles between them.
void BattleUpdateAndDrawCloth(BattleCloth *pEntry, SVECTOR *pVec, MATRIX *pMatrix, u_long *pOt, s32 bufferIndex, s32 scale,
                   s16 groundY) {
    VECTOR delta;
    SVECTOR normal;
    VECTOR edgeOrNormal;
    VECTOR edge;
    VECTOR cross;
    SVECTOR unused; // never read; its 8 bytes are part of the frame
    CVECTOR color;
    s32 flag;
    s32 opz;
    s32 otz;
    BattleClothPoint *pPoint;
    BattleClothTriangle *pTriangle;
    BattleClothSphere *pSphere;
    s32 i;
    s32 len;
    s16 radius;

    if (pEntry->pVectors == NULL) {
        return;
    }
    color.cd = pEntry->pTriangles->polys[0].code;
    for (i = 0; i < pEntry->numVectors; i++) {
        for (pPoint = pEntry->pPoints[i]; pPoint->linkLength != 0; pPoint++) {
            delta.vx = pPoint[1].x - pPoint->x + pVec->vx;
            delta.vy = pPoint[1].y - pPoint->y + pVec->vy + pPoint->gravity;
            delta.vz = pPoint[1].z - pPoint->z + pVec->vz;
            len = SquareRoot0(delta.vx * delta.vx + delta.vy * delta.vy + delta.vz * delta.vz);
            if (len != 0) {
                delta.vx = (delta.vx << 8) / len;
                delta.vy = (delta.vy << 8) / len;
                delta.vz = (delta.vz << 8) / len;
            } else {
                delta.vx = 0;
                delta.vy = 0;
                delta.vz = 0;
            }
            pPoint[1].x = pPoint->x + pPoint->linkLength * delta.vx * scale / 0x100000;
            pPoint[1].y = pPoint->y + pPoint->linkLength * delta.vy * scale / 0x100000;
            pPoint[1].z = pPoint->z + pPoint->linkLength * delta.vz * scale / 0x100000;
            if (groundY < pPoint[1].y) {
                pPoint[1].y = groundY;
            }
            for (flag = 0, pSphere = pEntry->pSpheres; flag < pEntry->numSpheres; flag++, pSphere++) {
                delta.vx = pPoint[1].x - pSphere->x;
                delta.vy = pPoint[1].y - pSphere->y;
                delta.vz = pPoint[1].z - pSphere->z;
                len = SquareRoot0(delta.vx * delta.vx + delta.vy * delta.vy + delta.vz * delta.vz);
                radius = pSphere->radius * scale / 4096;
                if (len < radius) {
                    if (len != 0) {
                        delta.vx = pSphere->x + radius * delta.vx / len;
                        delta.vy = pSphere->y + radius * delta.vy / len;
                        delta.vz = pSphere->z + radius * delta.vz / len;
                    } else {
                        delta.vx = pSphere->x;
                        delta.vy = pSphere->y;
                        delta.vz = pSphere->z;
                    }
                    delta.vx -= pPoint->x;
                    delta.vy -= pPoint->y;
                    delta.vz -= pPoint->z;
                    len = SquareRoot0(delta.vx * delta.vx + delta.vy * delta.vy + delta.vz * delta.vz);
                    if (len != 0) {
                        delta.vx = (delta.vx << 8) / len;
                        delta.vy = (delta.vy << 8) / len;
                        delta.vz = (delta.vz << 8) / len;
                    } else {
                        delta.vx = 0;
                        delta.vy = 0;
                        delta.vz = 0;
                    }
                    pPoint[1].x = pPoint->x + pPoint->linkLength * delta.vx * scale / 0x100000;
                    pPoint[1].y = pPoint->y + pPoint->linkLength * delta.vy * scale / 0x100000;
                    pPoint[1].z = pPoint->z + pPoint->linkLength * delta.vz * scale / 0x100000;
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

    pTriangle = pEntry->pTriangles;
    pPoint = pEntry->pPoints[0];
    for (i = 0; i < pEntry->numTriangles; i++, pTriangle++) {
        edgeOrNormal.vx = pPoint[pTriangle->pointIndex0].x - pPoint[pTriangle->pointIndex1].x;
        edgeOrNormal.vy = pPoint[pTriangle->pointIndex0].y - pPoint[pTriangle->pointIndex1].y;
        edgeOrNormal.vz = pPoint[pTriangle->pointIndex0].z - pPoint[pTriangle->pointIndex1].z;
        edge.vx = pPoint[pTriangle->pointIndex0].x - pPoint[pTriangle->pointIndex2].x;
        edge.vy = pPoint[pTriangle->pointIndex0].y - pPoint[pTriangle->pointIndex2].y;
        edge.vz = pPoint[pTriangle->pointIndex0].z - pPoint[pTriangle->pointIndex2].z;
        gte_ldopv1_gpr(&edgeOrNormal);
        gte_ldopv2(&edge);
        gte_nop();
        gte_nop();
        gte_op0_b();
        gte_stlvnl(&cross);
        cross.vx /= 8;
        cross.vy /= 8;
        cross.vz /= 8;
        VectorNormal(&cross, &edgeOrNormal);
        pPoint[pTriangle->pointIndex0].nx += edgeOrNormal.vx;
        pPoint[pTriangle->pointIndex0].ny += edgeOrNormal.vy;
        pPoint[pTriangle->pointIndex0].nz += edgeOrNormal.vz;
        pPoint[pTriangle->pointIndex0].numNormals++;
        pPoint[pTriangle->pointIndex1].nx += edgeOrNormal.vx;
        pPoint[pTriangle->pointIndex1].ny += edgeOrNormal.vy;
        pPoint[pTriangle->pointIndex1].nz += edgeOrNormal.vz;
        pPoint[pTriangle->pointIndex1].numNormals++;
        pPoint[pTriangle->pointIndex2].nx += edgeOrNormal.vx;
        pPoint[pTriangle->pointIndex2].ny += edgeOrNormal.vy;
        pPoint[pTriangle->pointIndex2].nz += edgeOrNormal.vz;
        pPoint[pTriangle->pointIndex2].numNormals++;
    }

    pPoint = pEntry->pPoints[0];
    for (i = 0; i < pEntry->numPoints; i++, pPoint++) {
        pPoint->nx /= pPoint->numNormals;
        pPoint->ny /= pPoint->numNormals;
        pPoint->nz /= pPoint->numNormals;
    }

    SetRotMatrix(pMatrix);
    SetTransMatrix(pMatrix);
    pTriangle = pEntry->pTriangles;
    pPoint = pEntry->pPoints[0];
    for (i = 0; i < pEntry->numTriangles; i++) {
        gte_ldv3((SVECTOR *)&pPoint[pTriangle->pointIndex0].x, (SVECTOR *)&pPoint[pTriangle->pointIndex1].x,
                 (SVECTOR *)&pPoint[pTriangle->pointIndex2].x);
        gte_rtpt();
        flag = 0;
        gte_stflg(&flag);
        if (!(flag & 0x40000)) {
            gte_nclip();
            gte_stopz(&opz);
            gte_stsxy3(&pTriangle->polys[bufferIndex].x0, &pTriangle->polys[bufferIndex].x1, &pTriangle->polys[bufferIndex].x2);
            gte_nop();
            gte_nop();
            gte_avsz3_b();
            gte_stotz(&otz);
            otz >>= g_GfxOTDepthShift;
            if (opz < 0) {
                color.r = pEntry->red0;
                color.g = pEntry->green0;
                color.b = pEntry->blue0;
                normal.vx = pPoint[pTriangle->pointIndex0].nx;
                normal.vy = pPoint[pTriangle->pointIndex0].ny;
                normal.vz = pPoint[pTriangle->pointIndex0].nz;
            } else {
                color.r = pEntry->red1;
                color.g = pEntry->green1;
                color.b = pEntry->blue1;
                normal.vx = -pPoint[pTriangle->pointIndex0].nx;
                normal.vy = -pPoint[pTriangle->pointIndex0].ny;
                normal.vz = -pPoint[pTriangle->pointIndex0].nz;
            }
            gte_ldv0(&normal);
            gte_ldrgb(&color);
            gte_nop();
            gte_nop();
            gte_nccs_b();
            gte_strgb(&pTriangle->polys[bufferIndex].r0);
            if (opz < 0) {
                normal.vx = pPoint[pTriangle->pointIndex1].nx;
                normal.vy = pPoint[pTriangle->pointIndex1].ny;
                normal.vz = pPoint[pTriangle->pointIndex1].nz;
            } else {
                normal.vx = -pPoint[pTriangle->pointIndex1].nx;
                normal.vy = -pPoint[pTriangle->pointIndex1].ny;
                normal.vz = -pPoint[pTriangle->pointIndex1].nz;
            }
            gte_ldv0(&normal);
            gte_nop();
            gte_nop();
            gte_nccs_b();
            gte_strgb(&pTriangle->polys[bufferIndex].r1);
            if (opz < 0) {
                normal.vx = pPoint[pTriangle->pointIndex2].nx;
                normal.vy = pPoint[pTriangle->pointIndex2].ny;
                normal.vz = pPoint[pTriangle->pointIndex2].nz;
            } else {
                normal.vx = -pPoint[pTriangle->pointIndex2].nx;
                normal.vy = -pPoint[pTriangle->pointIndex2].ny;
                normal.vz = -pPoint[pTriangle->pointIndex2].nz;
            }
            gte_ldv0(&normal);
            gte_nop();
            gte_nop();
            gte_nccs_b();
            gte_strgb(&pTriangle->polys[bufferIndex].r2);
            addPrim(&pOt[otz], &pTriangle->polys[bufferIndex]);
            pTriangle++;
        }
    }
}

void BattleFreeCloth(BattleCloth *pBlock) {
    if (pBlock->pVectors != NULL) {
        HeapFree(pBlock->pVectors);
        // the point block is reached through the first run pointer into it
        HeapFree(pBlock->pPoints[0]);
        HeapFree(pBlock->pPoints);
        HeapFree(pBlock->pTriangles);
        if (pBlock->pSpheres != NULL) {
            HeapFree(pBlock->pSpheres);
        }
        pBlock->pVectors = NULL;
    }
}

void BattleInitActorSystem(void) {
    u8 *pBuf;
    s32 i;
    s32 j;
    u32 *pWord;
    s32 blockPoolSize;

    pBuf = g_BattleBlockPool;
    g_BattleActorStepTimer = 0;
    g_BattleClothSwayPhase = 0;
    g_BattleActorShadowsEnabled = 0;
    g_BattleActorSwitchFlag = 0;
    g_BattleShadeAngle = 0;
    blockPoolSize = g_BattleStageData->blockPoolSize;
    g_BattleActorDrawEnabled = 1;
    BattleCreateBlockPool(pBuf, blockPoolSize);
    BattleCreateTrailQuadPool(g_BattleTrailQuadPool, g_BattleStageData->spritePoolSize);
    BattleClearCameraTweens();
    j = 0x1F;
    // clears the 32 g_BattleActors words, from g_BattleStageActor (the last of them) down
    pWord = (u32 *)&g_BattleStageActor;
    for (; j >= 0; j--) {
        *pWord = 0;
        pWord--;
    }
    // 20 entries
    for (i = 19; i >= 0; i--) {
        g_BattleMeshSlots[i].pParts = NULL;
    }
    for (i = 0x14; i >= 0; i -= 0x14) {
        *(u16 *)(g_BattleLightStrengths + i) = 0;
    }
}
// The two resolved archive buffers BattleCreateActorFromArchive hands BattleCreateActor. Both open
// with a count of relocatable words that ResolveArchiveEntryPointers fixes, then
// the blocks those words point at.
typedef struct {
    /* 0x0 */ u32 pointerCount;
    /* 0x4 */ void **ppParts; // [1] is the part block BattleInitActorScript takes, [2] its address
    /* 0x8 */ Temp8 *pSoundBank; // whose +8 SEDS entry becomes the actor's sound bank 1
} BattleActorScriptFile;

typedef struct {
    /* 0x0  */ u32 pointerCount;
    /* 0x4  */ u8 *pImage; // the model image func_8002DDE4 is given
    /* 0x8  */ u8 *pFile; // the model file the actor keeps its own copy of
    /* 0xC  */ u8 *pFileEnd; // its end, and the entries BattleCreateModelSkeleton walks
    /* 0x10 */ void **ppBlocks; // [1] the model header, [2...] one block per cloth
} BattleModelFiles;

// The model record a model buffer's ppBlocks[1] points at: the actor's size, the
// command it starts with, how many of each sub-record it carries, and then the
// variable-length stream the cloths are unpacked from.
typedef struct {
    /* 0x00 */ u16 unk0;
    /* 0x02 */ u16 height;
    /* 0x04 */ u16 width;
    /* 0x06 */ u16 depth;
    /* 0x08 */ s16 scale; // scaled by the stage's modelScale to give the actor's scale
    /* 0x0A */ u8 command;
    /* 0x0C */ u16 flags; // copied into the actor's flags4A
    /* 0x0E */ u8 numTrails;
    /* 0x0F */ u8 padF;
    /* 0x10 */ u8 numTextures;
    /* 0x11 */ u8 pad11;
    /* 0x12 */ u8 numCloths;
    /* 0x13 */ u8 pad13;
    /* 0x14 */ u16 data[1]; // the part stream: one variable-length record per cloth
} BattleModelHeader;

#define BATTLE_ACTOR_ARRAY_COUNT 32
#define BATTLE_MODEL_SLOT_COUNT 20
extern s32 g_BattleMeshSlotIndex;
extern u8 *g_BattleModelFileBuffer;
extern u8 g_BattleSlotRecordFlags[];
extern void ResolveArchiveEntryPointers(u32 *);
extern void func_80030988(s16, s16, s32, s32);
extern int func_8002DDE4(u32* pData, s16 mode, s16 x, s16 y, s16 clutMode, s16 clutX, s16 clutY);
extern void BattleInitializeCloth(BattleCloth *, u16 *, s32, s32, s16, s16, s16, s32, s16, s16, s16, s16, s16, s16, u8,
                          u8, u8, u8, u8, u8);
extern void BattleInitActorScript(BattleActor *, u8 *, void *, void *);
extern BattleModelPartList *BattleInitializeMesh(u8 *, BattleModelPartList *);
extern BattleSprite *BattleCreateModelSkeleton(void *, void *, s32, s32, s16, s16, s16, s16);
extern s32 ModelFileTrimHeapBlock(void *);
extern s32 ModelUnresolvePointers(void *);
extern s32 SoundFindSedsEntry(void *, s16);
extern void SoundAddSedsEntry(void *);
extern void BattleAllocActorTrails(BattleActor *);
extern void BattleSnapActorToGround(BattleActor *);

void BattleCreateActor(s32 slot, u16 flags, BattleActorScriptFile *pPartBuffer, BattleModelFiles *pModelBuffer, s16 textureX,
                   s16 textureY, s16 clutX, s16 clutY, s16 *pSpawnPos) {
    BattleModelPartList *pPartList;
    BattleActor *pActor;
    u8 *pImage;
    u8 *pFile;
    u8 *pFileEnd;
    void **ppBlocks;
    void **ppParts;
    Temp8 *pSoundBank;
    BattleCloth *pBlocks;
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
        if (pSoundBank->pResultPixels != pSoundBank->pStartPixels) {
            if (SoundFindSedsEntry(pSoundBank->pStartPixels, 0) == 0) {
                SoundAddSedsEntry(pSoundBank->pStartPixels);
                pActor->hasSedsEntry1 = 1;
            }
        }
    }
    ppBlocks = pModelBuffer->ppBlocks;
    pData = (u16 *)ppBlocks[1];
    pImage = pModelBuffer->pImage;
    pFile = pModelBuffer->pFile;
    pFileEnd = pModelBuffer->pFileEnd;
    g_BattleActors[slot] = pActor;
    blockSize = pFileEnd - pFile;
    pActor->height = ((BattleModelHeader *)pData)->height;
    pActor->width = ((BattleModelHeader *)pData)->width;
    pActor->depth = ((BattleModelHeader *)pData)->depth;
    pActor->commands[0] = ((BattleModelHeader *)pData)->command;
    pActor->flags4A = ((BattleModelHeader *)pData)->flags;
    if (pActor->flags4A & 0x200) {
        func_80030988(2, 2, 0x40, 0x40);
    }
    if ((flags & 0x1) == 0) {
        i = 0;
        if ((flags & 0x40) == 0) {
            i = 1;
            if (pActor->flags4A & 0x4) {
                i = 0;
            }
        }
        func_8002DDE4(pImage, (s16)i, textureX, textureY, (s16)i, clutX, clutY);
        g_BattleModelFileBuffer = HeapAlloc(blockSize, 1);
        memcpy(g_BattleModelFileBuffer, pFile, blockSize);
        for (g_BattleMeshSlotIndex = 0; g_BattleMeshSlotIndex < BATTLE_MODEL_SLOT_COUNT; g_BattleMeshSlotIndex++) {
            if (g_BattleMeshSlots[g_BattleMeshSlotIndex].pParts == NULL) {
                break;
            }
        }
        BattleInitializeMesh(g_BattleModelFileBuffer, &g_BattleMeshSlots[g_BattleMeshSlotIndex]);
    }
    pActor->pMesh = &g_BattleMeshSlots[g_BattleMeshSlotIndex];
    if ((flags & 0x40) == 0) {
        if (pActor->flags4A & 0x4) {
            pActor->pSprites = BattleCreateModelSkeleton(pActor->pMesh, pFileEnd, 2, 0, 0, 0, 0, 0);
        } else {
            pActor->pSprites = BattleCreateModelSkeleton(pActor->pMesh, pFileEnd, 2, 1, textureX, textureY, clutX, clutY);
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
        pActor->textureOffsetX = textureX;
        pActor->textureOffsetY = textureY;
        pActor->blendOffsetX = clutX;
        pActor->blendOffsetY = clutY;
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
        pActor->scale = (((BattleModelHeader *)pData)->scale * g_BattleStageData->modelScale) >> 12;
    } else {
        pActor->scale = ((BattleModelHeader *)pData)->scale;
    }
    pActor->numTrails = ((BattleModelHeader *)pData)->numTrails;
    BattleAllocActorTrails(pActor);
    pActor->numTextures = ((BattleModelHeader *)pData)->numTextures;
    if (pActor->numTextures != 0) {
        pActor->pTextures = HeapAlloc(pActor->numTextures * sizeof(Temp8), 0);
        for (i = 0; i < pActor->numTextures; i++) {
            pActor->pTextures[i].isLoaded = 0;
            pActor->pTextures[i].pPixels = NULL;
            pActor->pTextures[i].pStartPixels = NULL;
            pActor->pTextures[i].pResultPixels = NULL;
        }
    }
    pActor->numCloths = ((BattleModelHeader *)pData)->numCloths;
    if (pActor->numCloths != 0) {
        pData = ((BattleModelHeader *)pData)->data;
        pBlocks = HeapAlloc(pActor->numCloths * sizeof(BattleCloth), 0);
        pActor->pCloths = (void *)pBlocks;
        for (i = 0; i < pActor->numCloths; i++, pBlocks++) {
            count = (s16)pData[0x11];
            pBlocks->spriteIndex = pData[0];
            pData++;
            BattleInitializeCloth(pBlocks, ppBlocks[i + 2], *(s16 *)pData++, *(s16 *)pData++, *(s16 *)pData++, *(s16 *)pData++,
                          *(s16 *)pData++,
                          count, textureX + *pData++, textureY + *pData++, *pData++, *pData++, clutX + *pData++, clutY,
                          *(u8 *)pData++, *(u8 *)pData++, *(u8 *)pData++, *(u8 *)pData++, *(u8 *)pData++,
                          *(u8 *)pData);
            pData += 2;
            for (k = 0; k < count; k++) {
                pBlocks->pSpheres[k].jointIndex = *pData++;
                pBlocks->pSpheres[k].radius = *pData++;
                pBlocks->pSpheres[k].sourceX = *pData++;
                pBlocks->pSpheres[k].sourceY = *pData++;
                pBlocks->pSpheres[k].sourceZ = *pData++;
            }
        }
    }
    pActor->actorSlot = slot;
    pActor->isFromArchive = 0;
    if (g_BattleSlotRecordFlags[slot * BATTLE_ACTOR_SLOT_STRIDE] != 0) {
        if (slot < BATTLE_ACTOR_SLOT_COUNT) {
            pActor->doUpdate = 0;
        } else {
            pActor->doUpdate = 1;
        }
    } else {
        pActor->doUpdate = 1;
    }
    if ((flags & 0x40) == 0) {
        ppParts = pPartBuffer->ppParts;
        pActor->pSoundBank1 = (u8 *)pPartBuffer->pSoundBank;
        BattleInitActorScript(pActor, g_BattleBlockPool, &ppParts[2], ppParts[1]);
        BattleStartOrQueueActorAction(pActor, pActor, g_BattleBlockPool, NULL);
        BattleSnapActorToGround(pActor);
    }
    if ((flags & 0x2) == 0) {
        ModelFileTrimHeapBlock(g_BattleModelFileBuffer);
        ModelUnresolvePointers(g_BattleModelFileBuffer);
        pData = (u16 *)HeapGetNextBlockHeader((HeapBlock *)g_BattleModelFileBuffer);
        pModelFile = HeapAlloc((s32)pData, 0);
        memcpy(pModelFile, g_BattleModelFileBuffer, (s32)pData);
        HeapFree(g_BattleModelFileBuffer);
        BattleFreeModelMesh(pActor->pMesh, 0);
        BattleInitializeMesh(pModelFile, pActor->pMesh);
        pActor->pModelFile = (mem_addr)pModelFile;
    } else {
        pActor->pModelFile = 0;
    }
}











// Archive entry allocated by BattleLoadActorFiles / BattleLoadArchiveFilePair, stored in g_BattleArchiveEntry.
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
    /* 0x18 */ u16 fileIndex4;
    /* 0x1A */ u16 pad1A;
    /* 0x1C */ s32 pBuffer4;
} BattleArchiveFileQueue; // Size: 0x20

// The current archive position, saved around the index switch in
// BattleLoadActorFiles. Retail's frame reserves 0x10 bytes for it; only the first two
// words are ever read.
typedef struct {
    /* 0x0 */ s32 alignedIndex;
    /* 0x4 */ s32 remainder;
    /* 0x8 */ s32 unk8;
    /* 0xC */ s32 unkC;
} BattleArchivePos; // Size: 0x10

extern BattleArchiveFileQueue *g_BattleArchiveEntry;
extern int ArchiveDecodeAlignedSize(unsigned int);
extern void ArchiveStartStreamQueue(BattleArchiveFileQueue *, s32, s32);
extern u8 g_BattleSlotGearIds[];
extern u8 g_BattleSlotFileCount[];
extern u8 g_BattleGearFileCounts[];

// BattleArchiveFileQueue seen as the zero-terminated file list it is filled as.
typedef struct {
    /* 0x0 */ u16 fileIndex;
    /* 0x2 */ u16 pad2;
    /* 0x4 */ void *pBuffer;
} BattleArchiveFile; // Size: 0x8

void BattleLoadActorFiles(s32 slot) {
    BattleArchiveFile *pFile;
    BattleArchivePos pos;
    s32 count;
    s32 textIndex;
    s32 fileIndex;
    u8 *pTable;

    ArchiveGetArchiveOffsetIndices(&pos.alignedIndex, &pos.remainder);
    ArchiveSetIndex(0x28, 1);
    HeapChangeCurrentUser(4, NULL);
    textIndex = g_BattleSlotGearIds[slot * 0x170];
    count = g_BattleSlotFileCount[slot * 0x170];
    pTable = g_BattleGearFileCounts;
    fileIndex = textIndex << 1;
    if (g_BattleGearFileCounts[fileIndex] < count) {
        count = 0;
    }
    g_BattleArchiveEntry = HeapAlloc(0x20, 1);
    pFile = (BattleArchiveFile *)g_BattleArchiveEntry;
    pTable--; // from the count byte of a two-byte row back to its first file index
    fileIndex = pTable[fileIndex] + 1;
    pFile->fileIndex = fileIndex;
    pFile->pBuffer = HeapAlloc(ArchiveDecodeAlignedSize(fileIndex), 1);
    pFile++;
    fileIndex++;
    pFile->fileIndex = fileIndex;
    pFile->pBuffer = HeapAlloc(ArchiveDecodeAlignedSize(fileIndex), 0);
    pFile++;
    if (count != 0) {
        fileIndex += count;
        pFile->fileIndex = fileIndex;
        pFile->pBuffer = HeapAlloc(ArchiveDecodeAlignedSize(fileIndex), 1);
        pFile++;
    }
    pFile->fileIndex = 0;
    pFile->pBuffer = NULL;
    ArchiveStartStreamQueue(g_BattleArchiveEntry, 0, 0);
    ArchiveSetIndex(pos.alignedIndex, pos.remainder);
}



void BattleLoadArchiveFilePair(s32 pairIndex) {
    BattleArchiveFileQueue *pEntry;
    s32 alignedIndex;
    s32 remainder;
    s32 entryIndex;

    ArchiveGetArchiveOffsetIndices(&alignedIndex, &remainder);
    ArchiveSetIndex(0x28, 0);
    HeapChangeCurrentUser(4, NULL);
    pEntry = HeapAlloc(0x18, 1);
    g_BattleArchiveEntry = pEntry;
    pairIndex *= 2;
    entryIndex = pairIndex + 1;
    ArchiveGetFilePath(entryIndex);
    pEntry->fileIndex1 = entryIndex;
    pEntry->pBuffer1 = HeapAlloc(ArchiveDecodeAlignedSize(entryIndex), 1);
    entryIndex = pairIndex + 2;
    pEntry->fileIndex2 = entryIndex;
    pEntry->pBuffer2 = HeapAlloc(ArchiveDecodeAlignedSize(entryIndex), 1);
    pEntry->fileIndex3 = 0;
    pEntry->pBuffer3 = 0;
    ArchiveStartStreamQueue(g_BattleArchiveEntry, 0, 0);
    ArchiveSetIndex(alignedIndex, remainder);
}

// Payload reached through BattleArchiveFileQueue::pBuffer3: a count-prefixed list of
// 16-bit entries plus the block bounded by pBlockStart..pBlockEnd.
typedef struct {
    /* 0x0 */ s32 pointerCount; // relative pointers ResolveArchiveEntryPointers fixes up
    /* 0x4 */ u8 *pEntries; // s16 count, two unused bytes, then count 8-byte entries
    /* 0x8 */ u8 *pBlockStart;
    /* 0xC */ u8 *pBlockEnd; // pBlockEnd - pBlockStart is the block's size
} BattleActorImageFile;

extern void ResolveArchiveEntryPointers(u32 *);
extern int func_8002DDE4(u32* pData, s16 mode, s16 x, s16 y, s16 clutMode, s16 clutX, s16 clutY);
extern void BattleCreateActor(s32, u16, BattleActorScriptFile *, BattleModelFiles *, s16, s16, s16, s16, s16 *);

void BattleCreateActorFromArchive(s32 actorSlot, s16 textureX, s16 textureY, s16 clutX, s16 clutY) {
    s16 *pSrc;
    s32 i;
    BattleActorImageFile *pData;
    s16 count;
    u8 *pBuf;
    s32 size;
    s32 flags;
    s32 slot;
    s32 part;

    BattleCreateActor(actorSlot, 0, g_BattleArchiveEntry->pBuffer2, g_BattleArchiveEntry->pBuffer1, textureX, textureY, clutX, clutY, 0);
    g_BattleActors[actorSlot]->isBusy = 1;
    g_BattleActors[actorSlot]->isFromArchive = 1;
    pData = (BattleActorImageFile *)g_BattleArchiveEntry->pBuffer3;
    if (pData != NULL) {
        ResolveArchiveEntryPointers((u32 *)pData);
        pSrc = (s16 *)pData->pEntries;
        count = *pSrc;
        if (count != 0) {
            pSrc += 2;
            size = pData->pBlockEnd - pData->pBlockStart;
            pBuf = HeapAlloc(size, 0);
            memcpy(pBuf, pData->pBlockStart, size);
            for (i = 0; i < count; i++) {
                flags = (i == 0) ? 2 : 7;
                if (i == count - 1) {
                    flags -= 2;
                }
                part = i + 0xD; // two part slots per actor, from slot 13 up
                slot = actorSlot * 2 + part;
                BattleCreateActor(slot, flags, pBuf, pData->pBlockEnd, textureX, textureY, clutX, clutY, 0);
                g_BattleActors[slot]->parentJointIndex = *pSrc++;
                g_BattleActors[slot]->parentActorSlot = actorSlot;
                g_BattleActors[slot]->isAttached = 2;
                g_BattleActors[slot]->skipGroundSnap = 1;
                g_BattleActors[slot]->attachOffsetX = *pSrc++;
                g_BattleActors[slot]->attachOffsetY = *pSrc++;
                g_BattleActors[slot]->attachOffsetZ = *pSrc++;
            }
        } else {
            func_8002DDE4(pData->pBlockStart, 1, textureX, textureY, 1, clutX, clutY);
        }
        HeapFree(pData);
    }
    HeapFree(g_BattleArchiveEntry);
    DrawSync(0);
    HeapFree(g_BattleArchiveEntry->pBuffer1);
}













extern s32 g_BattleActorStepIncrement;
extern u16 g_BattleHighlightedSlotMask;
extern s16 g_BattleClothSwayStrength;
extern s32 g_ModelRenderTestFlags;
extern MATRIX *g_BattleColorMatrix;
extern u8 g_BattleCameraTweensActive;
extern u8 BattleClampScaledByte(s16, s16, s32);
extern s32 BattleGetActorHeight(s32);
extern s32 BattleGetActorRadius(s32);
extern void BattlePushActorOutOfCircle(s32, s32, s32, s32);
extern void BattlePushActorOutOfCircles(s32);
extern void BattleUpdateActorAttachment(BattleActor *);
extern void BattleUpdateLightPositions(BattleActor **);
extern s32 BattleStepActorAnimation(BattleActor *pActor, u8 *arg1, s32 arg2, u8 *arg3, s32 arg4);
extern void BattleDrawActor(BattleActor *, MATRIX *, MATRIX *, s32, s32, u_long *, s32);
extern void BattleRenderTrailQuads(u8 *, MATRIX *, s32, u_long *, s32);
extern void BattleStepCameraTweens(void *, s32, s32, s32);
extern u16 g_BattleShadeScale;

/* Three statements below are split where the original programmer would have
   written one expression, and each split is load-bearing: it decides which
   register cc1 gives a value and which instruction reorg steals into a branch
   delay slot. Folded back (timer + 1 + incr, for (step = 0; ...), for (j = 0;
   ...)) the body comes out 2 instructions short and four callee-saved registers
   rotate. */
void BattleUpdateAndDrawActors(MATRIX *pViewMatrix, MATRIX *pLightMatrix, u_long *pOt, s32 quadIndex) {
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
    g_BattleClothSwayPhase += step * 0x38;
    g_BattleClothSwayStrength = (rsin((s16)g_BattleClothSwayPhase) + 0x1000) / 800 + 4;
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
            BattlePushActorOutOfCircles(g_BattleCurrentActorSlot);
        }
    }
    for (i = 0; i < 32; i++) {
        if (g_BattleActors[i] != 0) {
            BattleStepActorAnimation(g_BattleActors[i], g_BattleBlockPool, step, quadIndex, g_BattleActorStepIncrement);
        }
    }
    if (g_BattleCameraTweensActive != 0) {
        BattleStepCameraTweens(g_BattleBlockPool, step, 0, quadIndex);
    }
    for (i = 0; i < 32; i++) {
        if (g_BattleActors[i] != 0) {
            if (g_BattleActors[i]->parentActorSlot < 0xFF) {
                BattleUpdateActorAttachment(g_BattleActors[i]);
            }
        }
    }
    BattleUpdateLightPositions(g_BattleActors);
    SetColorMatrix(g_BattleColorMatrix);
    if (g_BattleActorDrawEnabled != 0) {
        for (i = 0; i < 0x1F; i++) {
            if (g_BattleActors[i] != 0) {
                if ((g_BattleHighlightedSlotMask >> i) & 1) {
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
                BattleDrawActor(g_BattleActors[i], pViewMatrix, pLightMatrix, 1, g_BattleActorStepIncrement, pOt, quadIndex);
                g_ModelRenderTestFlags = 0;
            }
        }
    }
    BattleRenderTrailQuads(g_BattleTrailQuadPool, pViewMatrix, step, pOt, quadIndex);
}

void BattleFreeAllActors(void) {
    s32 i;

    for (i = 0; i < 0x1F; i++) {
        BattleFreeActor(i);
    }
    BattleFreeBlockPool(g_BattleBlockPool);
    BattleFreeTrailQuadPool(g_BattleTrailQuadPool);
}

void BattleFreeActor(s32 actorSlot) {
    BattleActor **ppActors;
    BattleActor **ppSlot;
    s32 i;

    ppActors = g_BattleActors;
    ppSlot = &ppActors[actorSlot];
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
        if ((u32)(actorSlot - 0x13) >= 0xC) {
            if ((*ppSlot)->pSprites != NULL) {
                BattleFreeAllSpriteBlocks(g_BattleBlockPool, (*ppSlot)->pSprites);
                BattleFreeSpriteBlocksByTag(g_BattleBlockPool, (*ppSlot)->pSprites, 0xFF);
                BattleFreeModelSkeleton((*ppSlot)->pSprites);
                (*ppSlot)->pMesh = NULL;
                (*ppSlot)->pSprites = NULL;
            }
            BattleFreeActorBuffer(*ppSlot);
        } else if ((*ppSlot)->pSprites != NULL) {
            BattleFreeAllSpriteBlocks(g_BattleBlockPool, (*ppSlot)->pSprites);
            BattleFreeSpriteBlocksByTag(g_BattleBlockPool, (*ppSlot)->pSprites, 0xFF);
            HeapFree((*ppSlot)->pSprites);
        }
        if (g_BattleActors[actorSlot]->numTrails != 0) {
            HeapFree((void *)g_BattleActors[actorSlot]->pTrails);
        }
        if (g_BattleActors[actorSlot]->numTextures != 0) {
            for (i = 0; i < g_BattleActors[actorSlot]->numTextures; i++) {
                BattleFreeTextureAnimation(g_BattleActors[actorSlot]->pTextures + i);
            }
            HeapFree(g_BattleActors[actorSlot]->pTextures);
        }
        if (g_BattleActors[actorSlot]->numCloths != 0) {
            for (i = 0; i < g_BattleActors[actorSlot]->numCloths; i++) {
                BattleFreeCloth((BattleCloth *)g_BattleActors[actorSlot]->pCloths + i);
            }
            HeapFree((void *)g_BattleActors[actorSlot]->pCloths);
        }
        HeapFree(g_BattleActors[actorSlot]);
        g_BattleActors[actorSlot] = NULL;
    }
    if (actorSlot < 3) {
        BattleFreeActor(actorSlot * 2 + 0xD);
        BattleFreeActor(actorSlot * 2 + 0xE);
    }
}

void BattleQueueActorCommand(u16 actorSlot, u16 actorMask, void *command) {
    g_BattleCurrentActorSlot = actorSlot;
    g_BattleCommandActorMask = actorMask;
    ((u8 *)g_BattleActors[actorSlot])[0x35] = 0;
    if (g_BattleActors[actorSlot] != NULL) {
        BattleStartOrQueueActorAction(g_BattleActors[actorSlot], g_BattleActors[actorSlot], g_BattleBlockPool, command);
    }
}

void BattleQueueTrackedActorCommand(u16 actorSlot, u16 actorMask, void *command) {
    g_BattleCurrentActorSlot = actorSlot;
    g_BattleCommandActorMask = actorMask;
    g_BattleActorSwitchFlag = 1;
    ((u8 *)g_BattleActors[actorSlot])[0x35] = 1;
    g_NumFlaggedTimerWorkListEntries = 0;
    g_FlagTimerWorkListAdds = 1;
    BattleSetCurrentSpriteAndTarget(actorSlot, BattleFindFirstActorInMask());
    g_BattleCommandRowIndex = 1;
    g_BattleActorCommandIds[BattleFindFirstActorInMask()] = 0;
    if (g_BattleActors[actorSlot] != NULL) {
        BattleStartOrQueueActorAction(g_BattleActors[actorSlot], g_BattleActors[actorSlot], g_BattleBlockPool, command);
    }
}
void BattleQueueActorCommandPreservingSelection(u16 actorSlot, u16 actorMask, void *command) {
    u16 savedSlot;
    u16 savedMask;

    savedSlot = g_BattleCurrentActorSlot;
    savedMask = g_BattleCommandActorMask;
    g_BattleCurrentActorSlot = actorSlot;
    g_BattleCommandActorMask = actorMask;
    ((u8 *)g_BattleActors[actorSlot])[0x35] = 0;
    if (g_BattleActors[actorSlot] != NULL) {
        if ((s32)actorSlot != BattleFindFirstActorInMask()) {
            BattleStartOrQueueActorAction(g_BattleActors[actorSlot], g_BattleActors[actorSlot], g_BattleBlockPool, command);
        }
    }
    g_BattleCurrentActorSlot = savedSlot;
    g_BattleCommandActorMask = savedMask;
}
