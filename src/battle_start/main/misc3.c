#include "common.h"
#include "psyq/libgte.h"
#include "psyq/libgpu.h"
#include "system/archive.h"
#include "system/memory.h"
#include "system/graphics.h"
#include "system/temp_stack.h"
#include "libgear/main.h"
#include "battle/model.h"

// The load-image commands of a stage's texture archive start with this.
#define BATTLE_START_LOAD_IMAGE 0x1101

extern s16 g_BattleStageImageX;
extern s16 g_BattleStageImageY;
extern s16 g_BattleStageImageWidth;
extern s16 g_BattleStageImageHeight;
extern u8 g_BattleTriangleVisitStamp;


typedef struct {
    /* 0x00 */ u32 count;
    /* 0x04 */ u8* pImage;
    /* 0x08 */ u8* pFile;
    /* 0x0C */ u8* pFileEnd;
    /* 0x10 */ void** ppBlocks;
    /* 0x14 */ u8* pPlacements; // a BattleStartPartPlacement per part after the root
} BattleStartStageModel;

extern BattleActor* g_BattleStageActor;
extern void* g_BattleStageMesh;
extern s32 g_BattleStageSkeleton;
extern u16* g_BattleCircles;
extern s16 g_BattleCircleCount;
extern LineScroll g_BattleLineScrolls[];
extern LibGearTextureAnimation g_BattleImage;
extern void* memcpy(u_char* pDst, u_char* pSrc, int size);
extern void BattleCreateActor(s32 slot, u16 flags, void* pPartBuffer, void* pModelBuffer, s16 textureX,
                              s16 textureY, s16 clutX, s16 clutY, s16* pSpawnPos);

s32 BattleStartMeasureStageImages(ResolvedArchive* pImages);
void BattleStartSetGroundMesh(SVECTOR* pVertices, BattleTriangle* pTriangles, s32 count);
BattleBackdrop* BattleStartCreateBackdrop(s16 imageX, s16 imageY, s16 scrollStepX, s16 scrollStepY, s16 texPeriod,
                              s16 gridStep, s16 heightOffset, s16 clutX, s16 clutY, s16 geomScreen,
                              s16 pitchScale, VECTOR* pShape, CVECTOR* pColors, s16 farScale,
                              s16 nearScale);

// Finds the VRAM rectangle the archive's images cover and returns its area.
s32 BattleStartMeasureStageImages(ResolvedArchive* pImages) {
    u16* pData;
    s32 count;
    s32 i;
    s32 x;
    s32 y;
    s32 minX;
    s32 minY;
    s32 maxX;
    s32 maxY;

    ResolveArchiveEntryPointers((SystemOffsetTable*)pImages);
    minX = 0x800;
    minY = 0x800;
    maxX = -0x800;
    maxY = -0x800;
    count = pImages->count;
    for (i = 0; i < count; i++) {
        pData = pImages->entries[i];
        if (*pData == BATTLE_START_LOAD_IMAGE) {
            // The command and a spare halfword, then where the image goes, its offset and its size.
            pData += 2;
            x = *pData++;
            y = *pData++;
            x += *pData++;
            y += *pData++;
            if (x < minX) {
                minX = x;
            }
            if (y < minY) {
                minY = y;
            }
            x += pData[0];
            y += pData[1];
            if (maxX < x) {
                maxX = x;
            }
            if (maxY < y) {
                maxY = y;
            }
        }
    }
    g_BattleStageImageX = minX;
    g_BattleStageImageY = minY;
    g_BattleStageImageWidth = maxX - minX;
    g_BattleStageImageHeight = maxY - minY;
    return (s16)(maxX - minX) * (s16)(maxY - minY);
}


#define BATTLE_START_STAGE_LAYER_COUNT 6
// The g_BattleActors slot the stage's model takes.
#define BATTLE_START_STAGE_ACTOR_SLOT 31

// What a layer of the stage is drawn as.
typedef enum {
    BATTLE_START_LAYER_NONE,
    BATTLE_START_LAYER_PANORAMA,
    BATTLE_START_LAYER_COLORED_PANORAMA,
    BATTLE_START_LAYER_BACKDROP,
    BATTLE_START_LAYER_CLEAR = 5,
    BATTLE_START_LAYER_LINE_SCROLL = 7
} BattleStartLayerType;

// Loads a stage: its model, ground mesh, lights and the layers drawn behind it.
// Returns whether the screen has to be cleared each frame.
// Parked at 90.45% (1760 bytes vs retail's 1808, 440 insns vs 449). Retail selects the ground mesh
// pointers without branches (sltu/negu/and) and keeps the stage model argument on the stack; ours
// branches and keeps the argument in s8. Ruled out: a ternary, an explicit -(offset != 0) mask,
// assigning NULL under a test, and gcc 2.7.2, 2.7.2-cdk for the unit (both score worse).
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle_start/nonmatchings/main/misc3", func_801E7210);
#else
// One layer behind the stage: where it sits in VRAM and how it is drawn.
typedef struct {
    /* 0x00 */ VECTOR placement;
    /* 0x10 */ u16 x;
    /* 0x12 */ u16 y;
    /* 0x14 */ u16 width;
    /* 0x16 */ u16 height;
    /* 0x18 */ u16 type;
    /* 0x1A */ u16 clutX;
    /* 0x1C */ u16 clutY;
    /* 0x1E */ u16 colorMode;
    /* 0x20 */ u16 repeats;
    /* 0x22 */ s16 floorScale;
    /* 0x24 */ s16 shrinkDistance;
    /* 0x26 */ s16 shrinkStart;
} BattleStartStageLayer; // Size: 0x28

// The stage data's settings, from 0x340.
typedef struct {
    /* 0x000 */ u8 statPenalties[4];
    /* 0x004 */ u8 unk4[0x1A];
    /* 0x01E */ u8 clearsScreen;
    /* 0x01F */ u8 unk1F;
    /* 0x020 */ BattleStartStageLayer layers[BATTLE_START_STAGE_LAYER_COUNT];
    /* 0x110 */ s16 geomScreen;
    /* 0x112 */ s16 pitchScale;
    /* 0x114 */ s16 scrollStepX;
    /* 0x116 */ s16 scrollStepY;
    /* 0x118 */ CVECTOR colors[3];
} BattleStartStageSettings; // Size: 0x124

// The stage data as far as loading it reads.
typedef struct {
    /* 0x000 */ u8 unk0[0x340];
    /* 0x340 */ BattleStartStageSettings settings;
    /* 0x464 */ s16 lightDirection[3];
    /* 0x46A */ u8 unk46A[2];
    /* 0x46C */ s16 lightColor[3];
    /* 0x472 */ u8 unk472[2];
    /* 0x474 */ u8 backColor[3];
} BattleStartStageData;

// Where the stage data's ground mesh and tables start, as offsets from its base.
typedef struct {
    /* 0x50C */ u32 vertices;
    /* 0x510 */ u32 triangles; // a count, then the triangles
    /* 0x514 */ u32 tables;
} BattleStartStageOffsets;

// Where a part of the stage model stands.
typedef struct {
    /* 0x0 */ s16 x;
    /* 0x2 */ s16 y;
    /* 0x4 */ s16 z;
    /* 0x6 */ u16 drawMode;
} BattleStartPartPlacement; // Size: 0x8

extern u8 g_BattleStageStatPenalties[4];

u8 func_801E7210(void** ppData, void* pFileBuffer, BattleStartStageModel* pModel, MATRIX* pLightMatrix,
                 MATRIX* pColorMatrix, u8* pClearColor) {
    u8* tableEntries[4];
    u8* pBase;
    u8* pSource;
    BattleStartStageSettings* pSettings;
    BattleStartStageOffsets* pOffsets;
    BattleStartStageLayer* pLayer;
    BattleStartPartPlacement* pPlacements;
    BattleSprite* pParts;
    ResolvedArchive* pTables;
    u8* pTable;
    SVECTOR* pVertices;
    BattleTriangle* pTriangles;
    s32* pTriangleCount;
    s32 size;
    s32 i;
    s32 j;
    s32 panoramaCount;
    s32 scrollCount;
    u8 clears;
    u16* pCircles;
    u16 circleCount;
    u8* pSection;

    pBase = *ppData;
    if (pModel == NULL || ppData == NULL || pBase == NULL) {
        return 0;
    }
    HeapChangeCurrentUser(4, NULL);
    g_BattleStageSkeleton = 0;
    g_BattleBackdropData = NULL;
    g_BattleTriangleVertices = NULL;
    g_BattleTriangles = NULL;
    g_BattleTriangleCount = 0;
    for (i = 1; i >= 0; i--) {
        g_BattleStageQuadBanks[i] = NULL;
    }
    for (j = 1; j >= 0; j--) {
        g_BattleLineScrolls[j].pPositions = NULL;
    }
    g_BattleImage.isLoaded = 0;
    pSource = pBase;
    if (pModel != NULL) {
        HeapUnpinBlock((HeapBlock*)pModel);
        BattleCreateActor(BATTLE_START_STAGE_ACTOR_SLOT, 0xC4, pModel, pModel, 0, 0, 0, 0, NULL);
        BattleStartMeasureStageImages((ResolvedArchive*)pModel->pImage);
        pPlacements = (BattleStartPartPlacement*)pModel->pPlacements;
        pParts = g_BattleStageActor->pSprites;
        g_BattleStageSkeleton = (s32)pParts;
        g_BattleStageMesh = g_BattleStageActor->pMesh;
        for (i = 1; i < pParts->count; i++, pPlacements++) {
            pParts[i].pos[0] = pPlacements->x;
            pParts[i].pos[1] = pPlacements->y;
            pParts[i].pos[2] = pPlacements->z;
            pParts[i].scale.pad = pPlacements->drawMode;
        }
    }
    size = *(s32*)(pSource - 4);
    pBase = HeapAlloc(size, 0);
    g_BattleStageData = (BattleStageData*)pBase;
    if (pBase == NULL) {
        return 0;
    }
    memcpy(pBase, pSource, size);
    HeapUnpinBlock((HeapBlock*)(pSource - 4));
    HeapFree(pSource - 4);
    panoramaCount = 0;
    scrollCount = 0;
    pOffsets = (BattleStartStageOffsets*)(pBase + 0x50C);
    size = pOffsets->vertices;
    pSection = pBase + size;
    if (size == 0) {
        pSection = NULL;
    }
    pVertices = (SVECTOR*)pSection;
    size = pOffsets->triangles;
    pTriangleCount = (s32*)(pBase + size);
    pSection = (u8*)(pTriangleCount + 1);
    if (size == 0) {
        pSection = NULL;
    }
    pTriangles = (BattleTriangle*)pSection;
    size = pOffsets->tables;
    pSection = pBase + size;
    pTables = (ResolvedArchive*)pSection;
    ResolveArchiveEntryPointers((SystemOffsetTable*)pTables);
    pTable = pTables->entries[0];
    pSettings = &((BattleStartStageData*)pBase)->settings;
    if (pModel != NULL) {
        BattleResetActorScriptState(g_BattleStageActor, &g_BattleBlockPool, (s32)pTables->entries[1], 0);
        BattleStartOrQueueAnimation(g_BattleStageActor, g_BattleStageActor, &g_BattleBlockPool, 0);
        BattleComputeJointMatrices((BattleSprite*)g_BattleStageSkeleton, g_BattleStageActor->scale);
    }
    for (i = 0; i < 4; i++) {
        size = *(s32*)pTable;
        tableEntries[i] = pTable + size;
    }
    pCircles = (u16*)tableEntries[0];
    circleCount = *pCircles++;
    pLightMatrix->m[0][0] = ((BattleStartStageData*)pBase)->lightDirection[0];
    pLightMatrix->m[0][1] = ((BattleStartStageData*)pBase)->lightDirection[1];
    pLightMatrix->m[0][2] = ((BattleStartStageData*)pBase)->lightDirection[2];
    pLightMatrix->m[1][0] = 0;
    pLightMatrix->m[1][1] = 0;
    pLightMatrix->m[1][2] = 0;
    pLightMatrix->m[2][0] = 0;
    pLightMatrix->m[2][1] = 0;
    pLightMatrix->m[2][2] = 0;
    pColorMatrix->m[0][0] = ((BattleStartStageData*)pBase)->lightColor[0];
    pColorMatrix->m[0][1] = 0;
    pColorMatrix->m[0][2] = 0;
    pColorMatrix->m[1][0] = ((BattleStartStageData*)pBase)->lightColor[1];
    pColorMatrix->m[1][1] = 0;
    pColorMatrix->m[1][2] = 0;
    pColorMatrix->m[2][0] = ((BattleStartStageData*)pBase)->lightColor[2];
    g_BattleCircles = pCircles;
    g_BattleCircleCount = circleCount;
    g_BattleColorMatrix = pColorMatrix;
    pColorMatrix->m[2][1] = 0;
    pColorMatrix->m[2][2] = 0;
    SetColorMatrix(pColorMatrix);
    SetBackColor(((BattleStartStageData*)pBase)->backColor[0], ((BattleStartStageData*)pBase)->backColor[1], ((BattleStartStageData*)pBase)->backColor[2]);
    for (i = 0; i < BATTLE_START_STAGE_LAYER_COUNT; i++) {
        pLayer = &pSettings->layers[i];
        switch (pLayer->type) {
        case BATTLE_START_LAYER_NONE:
            break;
        case BATTLE_START_LAYER_PANORAMA:
            if (g_BattleStageQuadBanks[panoramaCount] == NULL && panoramaCount < 2) {
                g_BattleStageQuadBanks[panoramaCount] = GfxPanoramaCreate(
                    pLayer->x, pLayer->y, pLayer->width, pLayer->height, pLayer->clutX, pLayer->clutY,
                    pLayer->colorMode, pLayer->repeats, &pLayer->placement, NULL, 0, pLayer->shrinkDistance,
                    pLayer->shrinkStart);
            }
            panoramaCount++;
            break;
        case BATTLE_START_LAYER_COLORED_PANORAMA:
            if (g_BattleStageQuadBanks[panoramaCount] == NULL && panoramaCount < 2) {
                g_BattleStageQuadBanks[panoramaCount] = GfxPanoramaCreate(
                    pLayer->x, pLayer->y, pLayer->width, pLayer->height, pLayer->clutX, pLayer->clutY,
                    pLayer->colorMode, pLayer->repeats, &pLayer->placement, (u8*)pSettings->colors,
                    pLayer->floorScale, pLayer->shrinkDistance, pLayer->shrinkStart);
            }
            panoramaCount++;
            break;
        case BATTLE_START_LAYER_BACKDROP:
            if (g_BattleBackdropData == NULL) {
                g_BattleBackdropData = BattleStartCreateBackdrop(
                    pLayer->x, pLayer->y, pSettings->scrollStepX, pSettings->scrollStepY, pLayer->width,
                    pLayer->colorMode, pLayer->height, pLayer->clutX, pLayer->clutY, pSettings->geomScreen,
                    pSettings->pitchScale, &pLayer->placement, pSettings->colors, pLayer->repeats,
                    pLayer->floorScale);
            }
            break;
        case BATTLE_START_LAYER_CLEAR:
            pSettings->clearsScreen = 1;
            break;
        case BATTLE_START_LAYER_LINE_SCROLL:
            if (g_BattleLineScrolls[scrollCount].pPositions == NULL && scrollCount < 2 && i + 1 < 4) {
                GfxLineScrollInitialize(&g_BattleLineScrolls[scrollCount], pLayer->x, pLayer->y, pLayer->width,
                                        pLayer->height, pLayer->repeats, pLayer->clutX, pLayer->clutY,
                                        (s8*)tableEntries[i + 1]);
            }
            scrollCount++;
            break;
        }
    }
    clears = pSettings->clearsScreen;
    if (clears != 0 && pClearColor != NULL) {
        pClearColor[0] = pSettings->colors[0].r;
        pClearColor[1] = pSettings->colors[0].g;
        pClearColor[2] = pSettings->colors[0].b;
    }
    if (pVertices != NULL && pTriangles != NULL) {
        BattleStartSetGroundMesh(pVertices, pTriangles, *pTriangleCount);
    }
    for (i = 0; i < 4; i++) {
        g_BattleStageStatPenalties[i] = ((BattleStartStageData*)g_BattleStageData)->settings.statPenalties[i];
    }
    DrawSync(0);
    HeapFree(pModel);
    *ppData = pBase;
    return clears;
}
#endif

#define BATTLE_START_SCREEN_WIDTH 0x140
#define BATTLE_START_SCREEN_HEIGHT 0xF0

// Builds the stage's scrolling backdrop: the texture grid and the flat and gradient
// quads that frame it, in the stage's two colours.
BattleBackdrop* BattleStartCreateBackdrop(s16 imageX, s16 imageY, s16 scrollStepX, s16 scrollStepY, s16 texPeriod,
                              s16 gridStep, s16 heightOffset, s16 clutX, s16 clutY, s16 geomScreen,
                              s16 pitchScale, VECTOR* pShape, CVECTOR* pColors, s16 farScale,
                              s16 nearScale) {
    DRAWENV drawEnv;
    RECT window;
    BattleBackdrop* pBackdrop;
    s32 i;
    s32 j;
    s32 vertex;

    HeapChangeCurrentUser(4, NULL);
    pBackdrop = HeapAlloc(sizeof(BattleBackdrop), 0);
    if (pBackdrop != NULL) {
        GetDrawEnv(&drawEnv);
        pBackdrop->scrollX = 0;
        pBackdrop->scrollY = 0;
        pBackdrop->scrollStepX = scrollStepX;
        pBackdrop->scrollStepY = scrollStepY;
        pBackdrop->texPeriod = texPeriod;
        pBackdrop->heightOffset = heightOffset;
        pBackdrop->farScale = farScale;
        pBackdrop->nearScale = nearScale;
        pBackdrop->geomScreen = geomScreen;
        pBackdrop->pitchScale = pitchScale;
        pBackdrop->unk14 = pShape->vx;
        pBackdrop->topY = pShape->vy;
        pBackdrop->faceScale = pShape->vz;
        for (i = 0; i < 2; i++) {
            pBackdrop->colors[i].r = pColors[i].r;
            pBackdrop->colors[i].g = pColors[i].g;
            pBackdrop->colors[i].b = pColors[i].b;
        }
        vertex = 0;
        for (i = 0; i < 9; i++) {
            for (j = 0; j < 9; j++) {
                setVector(&pBackdrop->verts[0][vertex], j * gridStep - gridStep * 4, 0,
                          i * gridStep - gridStep * 4);
                vertex++;
            }
        }
        for (i = 0; i < 2; i++) {
            SetPolyF4(&pBackdrop->flatQuads[i]);
            setRGB0(&pBackdrop->flatQuads[i], pColors[0].r, pColors[0].g, pColors[0].b);
            pBackdrop->flatQuads[i].x0 = 0;
            pBackdrop->flatQuads[i].y0 = 0;
            pBackdrop->flatQuads[i].x1 = BATTLE_START_SCREEN_WIDTH;
            pBackdrop->flatQuads[i].y1 = 0;
            pBackdrop->flatQuads[i].x2 = 0;
            pBackdrop->flatQuads[i].x3 = BATTLE_START_SCREEN_WIDTH;
        }
        for (i = 0; i < 2; i++) {
            SetPolyG4(&pBackdrop->gradQuads[i]);
            SetSemiTrans(&pBackdrop->gradQuads[i], 1);
            setRGB2(&pBackdrop->gradQuads[i], 0, 0, 0);
            setRGB3(&pBackdrop->gradQuads[i], 0, 0, 0);
            setRGB0(&pBackdrop->gradQuads[i], 0xFF - pColors[0].r, 0xFF - pColors[0].g, 0xFF - pColors[0].b);
            setRGB1(&pBackdrop->gradQuads[i], 0xFF - pColors[0].r, 0xFF - pColors[0].g, 0xFF - pColors[0].b);
            pBackdrop->gradQuads[i].x0 = 0;
            pBackdrop->gradQuads[i].x1 = BATTLE_START_SCREEN_WIDTH;
            pBackdrop->gradQuads[i].x2 = 0;
            pBackdrop->gradQuads[i].x3 = BATTLE_START_SCREEN_WIDTH;
        }
        pColors++;
        for (i = 2; i < 4; i++) {
            SetPolyG4(&pBackdrop->gradQuads[i]);
            setRGB0(&pBackdrop->gradQuads[i], pColors[0].r, pColors[0].g, pColors[0].b);
            setRGB1(&pBackdrop->gradQuads[i], pColors[0].r, pColors[0].g, pColors[0].b);
            pColors++;
            setRGB2(&pBackdrop->gradQuads[i], pColors[0].r, pColors[0].g, pColors[0].b);
            setRGB3(&pBackdrop->gradQuads[i], pColors[0].r, pColors[0].g, pColors[0].b);
            pColors--;
            pBackdrop->gradQuads[i].x0 = 0;
            pBackdrop->gradQuads[i].x1 = BATTLE_START_SCREEN_WIDTH;
            pBackdrop->gradQuads[i].x2 = 0;
            pBackdrop->gradQuads[i].x3 = BATTLE_START_SCREEN_WIDTH;
        }
        pColors++;
        for (i = 2; i < 4; i++) {
            SetPolyF4(&pBackdrop->flatQuads[i]);
            setRGB0(&pBackdrop->flatQuads[i], pColors[0].r, pColors[0].g, pColors[0].b);
            pBackdrop->flatQuads[i].x0 = 0;
            pBackdrop->flatQuads[i].x1 = BATTLE_START_SCREEN_WIDTH;
            pBackdrop->flatQuads[i].x2 = 0;
            pBackdrop->flatQuads[i].y2 = BATTLE_START_SCREEN_HEIGHT;
            pBackdrop->flatQuads[i].x3 = BATTLE_START_SCREEN_WIDTH;
            pBackdrop->flatQuads[i].y3 = BATTLE_START_SCREEN_HEIGHT;
        }
        for (i = 0; i < 2 * 64; i++) {
            SetPolyFT4(&pBackdrop->quads[i]);
            SetShadeTex(&pBackdrop->quads[i], 1);
            pBackdrop->quads[i].clut = GetClut(clutX, clutY);
            pBackdrop->quads[i].tpage = GetTPage(0, 1, imageX / 64 * 64, imageY / 256 * 256);
        }
        for (i = 0; i < 2; i++) {
            window.x = imageX % 64;
            window.y = imageY % 256;
            window.w = texPeriod;
            window.h = texPeriod;
            SetDrawMode((DR_MODE*)&pBackdrop->otPrims[i], drawEnv.dfe, drawEnv.dtd, GetTPage(0, 1, 0, 0), &window);
        }
        for (i = 2; i < 4; i++) {
            SetDrawMode((DR_MODE*)&pBackdrop->otPrims[i], drawEnv.dfe, drawEnv.dtd, GetTPage(0, 1, 0, 0),
                        &drawEnv.tw);
        }
    }
    return pBackdrop;
}

// Takes the stage's ground mesh and clears its triangles' visit stamps.
void BattleStartSetGroundMesh(SVECTOR* pVertices, BattleTriangle* pTriangles, s32 count) {
    s32 i;

    g_BattleTriangleVertices = pVertices;
    g_BattleTriangles = pTriangles;
    g_BattleTriangleCount = count;
    g_BattleTriangleVisitStamp = 1;
    if (pTriangles != NULL) {
        for (i = 0; i < g_BattleTriangleCount; i++) {
            g_BattleTriangles[i].visitStamp = 0;
        }
    }
    if (count == 0) {
        g_BattleTriangleVertices = NULL;
        g_BattleTriangles = NULL;
    }
}
