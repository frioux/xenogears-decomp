#include "common.h"
#include "psyq/libetc.h"
#include "psyq/libgpu.h"
#include "psyq/memory.h"
#include "psyq/libgte.h"
#include "psyq/inline_c.h"
#include "system/model.h"
#include "world_map/world_map.h"

extern WorldMapGroup *g_WorldMapGroups;
extern WorldMapSlot *g_WorldMapSlots;

// the map display buffer copied into VRAM when the scene initialises, and the
// VRAM position it is copied to
#define WORLD_MAP_SCREEN_WIDTH 320
#define WORLD_MAP_SCREEN_HEIGHT 216
#define WORLD_MAP_SCREEN_VRAM_X 0x2C0
#define WORLD_MAP_SCREEN_VRAM_Y 0x100

// the archive directory this overlay's files are read through
#define WORLD_MAP_ARCHIVE_DIRECTORY_INDEX 0x24

// one row of the sprite set parameter tables: x, y, z then the 11 actor slots
// WorldMapUpdateSpriteSetPrims copies into the slot
#define WORLD_MAP_SPRITE_SET_PARAM_COUNT 14

// the sprite set slot's tint channels lerp by a step and bounce inside these
// limits
#define WORLD_MAP_TINT_RED_MIN 0x40
#define WORLD_MAP_TINT_GREEN_MIN 0x80
#define WORLD_MAP_TINT_CHANNEL_MAX 0xFF



// An actor's sprite keeps its world position as 16.16 fixed point: the wrap
// loop writes whole words, the GTE pass reads the integer half of each.
typedef struct {
    /* 0x0 */ s32 x;
    /* 0x4 */ s32 y;
    /* 0x8 */ s32 z;
} WorldMapSpritePos; // Size: 0xC, 16.16 fixed point

typedef struct {
    /* 0x0 */ s16 xFrac;
    /* 0x2 */ s16 x;
    /* 0x4 */ s16 yFrac;
    /* 0x6 */ s16 y;
    /* 0x8 */ s16 zFrac;
    /* 0xA */ s16 z;
} WorldMapSpritePosWhole; // Size: 0xC




typedef struct {
    /* 0x00 */ VECTOR scale;
    /* 0x10 */ u8 pad10[0x90];
    /* 0xA0 */ SVECTOR rot;
    /* 0xA8 */ u8 padA8[0x48];
    /* 0xF0 */ MATRIX mat;
} WorldMapModel; // Size: 0x110

typedef struct {
    /* 0x00 */ u8 pad0[0x20];
    /* 0x20 */ MATRIX mat;
} WorldMapModelOut; // Size: 0x40

// Partial view of the GTE work area in the scratchpad at 0x1F800000.

typedef struct {
    /* 0x00 */ VECTOR vert0; // first RotTrans output
    /* 0x10 */ VECTOR scale; // ScaleMatrix output, later the second RotTrans output
    /* 0x20 */ VECTOR vert2; // third RotTrans output
    /* 0x30 */ u8 pad30[0xC0];
    /* 0xF0 */ MATRIX mat;
} WorldMapScratch; // Size: 0x110

// The part of the scratchpad GTE work area a visibility pass uses: the three
// MVMVA outputs, the three packed clip words NormalClip consumes, and the
// sprite set's x/z distance.
typedef struct {
    /* 0x00 */ VECTOR vert0; // first MVMVA output
    /* 0x10 */ VECTOR vert1; // second
    /* 0x20 */ VECTOR vert2; // third
    /* 0x30 */ s32 clip[3]; // (z << 16) | x per vertex; [2] is the view position
    /* 0x3C */ s32 pad3C;
    /* 0x40 */ VECTOR delta; // vx and vz only
} WorldMapClipWork; // Size: 0x4C

// One sprite set definition inside the block g_WorldMapSpriteSetTable points at.
typedef struct {
    /* 0x0 */ u16 partIndex; // index into ModelFileHeader::modelParts
    /* 0x2 */ u16 flags;
    /* 0x4 */ s16 x;
    /* 0x6 */ s16 y;
    /* 0x8 */ s16 z;
    /* 0xA */ u16 rot[3];
} WorldMapSpriteSetDef; // Size: 0x10

typedef struct {
    /* 0x0 */ u16 count;
    /* 0x2 */ WorldMapSpriteSetDef defs[0];
} WorldMapSpriteSetTable; // Size: 0x2

extern ModelFileHeader *g_WorldMapModelData;
extern WorldMapSpriteSetTable *g_WorldMapSpriteSetTable;
extern s32 *g_WorldMapModelRelocs;
extern s32 g_GfxOTDepthShift;

extern void ModelPartFreeLightData(void *pModelPart);
extern int Vsync(int mode);
extern void WorldMapUpdateLoadQueue(void);
extern void WorldMapSetGridPosition(void *p);
extern s32 WorldMapGetQueuedLoadCount(void);
extern s32 WorldMapFindTrianglesAtPosition(WorldMapPos *pPos, s32 setIndex);
extern void WorldMapBuildSpritePrims(WorldMapGroup *pEntry, POLY_FT3 *pPrim, s32 count, s32 abr);
extern s32 g_WorldMapRotationMatrixValid;
extern s32 g_WorldMapScreenCenterY;
extern void HeapFree(void *pMem);
extern void *HeapAlloc(u_int allocSize, u_int allocFlags);
extern void *g_MenuSedsFile;
extern s32 g_WorldMapDecompressedMapData;
extern s16 g_NextMapId;
extern s16 g_NextMapRotationY;
extern s16 g_NextMapFlags;
extern s32 g_WorldMapExitFlag;
extern void SoundStopAllElements(void);
extern void SoundRemoveSedsEntry(void *p);
extern void ModelLoadTextureBlock(void *pBlock);

extern void (*g_WorldMapMoveCloudsCallback)(void);
extern void WorldMapDrawFadeFrames(int, int, int, int);
extern int ArchiveDataSync(void);
extern int ArchiveCdDataSync(int);
extern void SoundAddSedsEntry(void *);
extern int ArchiveSetIndex(int, int);
extern void WorldMapAddSlot(void *, void *);
extern void WorldMapModeInitFadeRect(void);
extern void WorldMapUpdateScreenFade(void);
extern void WorldMapRunSlotScript(void);
extern void WorldMapEnterNop(void);
extern void WorldMapUpdateFrameWithoutGridSprites(void);
extern s32 WorldMapInterpolatePlaneHeight(WorldMapPos *p0, WorldMapPos *p1, WorldMapPos *p2);
extern void WorldMapBuildPathFrame(s16 *pOut, s32 *pSrc, s32 nHeight, u16 *pAngles);
extern void WorldMapApproachViewRotation(WorldMapSlot *pActor, void *pScratch);
extern void WorldMapApproachHeight(WorldMapSlot *pActor, void *pScratch);
extern void WorldMapApproachScrollTarget(WorldMapSlot *pActor, void *pScratch);
extern void WorldMapDeactivateSpriteGroup(s32 arg0);
extern s32 WorldMapApproachValue(s32 arg0, s32 arg1, s32 arg2);
extern void WorldMapInitSpriteGroupSprites(s32 arg0, SVECTOR *pPos, s16 *pRot);
extern void WorldMapWrapDelta(void *pDelta);
extern void WorldMapWrapDeltaScaled(WorldMapPos *pDelta);
extern void ModelRenderPacket(ModelPart *pPart, void *pPacket, u_long *pOt, s32 mode);
extern s32 g_ModelRenderTestFlags;
extern s32 g_BattleFramePolyCount;
extern s32 g_BattleEmittedPacketCount;
extern void func_800223B0(void *p, s32 angle);
extern void SpriteDrawFrame(void *p, u32 *pTbl);
extern void GfxSetBaseMatrix(MATRIX *p);
extern void AnimScriptTick(void *p);

void WorldMapBuildActorModelMatrix(WorldMapSlot *pActor, WorldMapModelOut *pOut, WorldMapModel *pModel) {
    if (pActor->state == 0) {
        return;
    }
    if (pActor->state != 1) {
        return;
    }
    {
        pModel->rot.vz = 0;
        pModel->rot.vx = 0;
        pModel->rot.vy = pActor->work.model.rotY;
        pModel->scale.vx = pActor->work.model.scale & 0x7FFF;
        pModel->scale.vy = 0x1000;
        pModel->scale.vz = rcos(pActor->work.model.scaleAngle) * 6;
        RotMatrix(&pModel->rot, &pModel->mat);
        ScaleMatrix(&pModel->mat, &pModel->scale);
        pOut->mat = pModel->mat;
        pActor->work.model.red += pActor->work.model.redStep;
        pActor->work.model.green += pActor->work.model.greenStep;
        if (pActor->work.model.red >= 0x100) {
            pActor->work.model.red = WORLD_MAP_TINT_CHANNEL_MAX;
            pActor->work.model.redStep = -pActor->work.model.redStep;
        } else if (pActor->work.model.red < WORLD_MAP_TINT_RED_MIN) {
            pActor->work.model.red = WORLD_MAP_TINT_RED_MIN;
            pActor->work.model.redStep = -pActor->work.model.redStep;
        }
        if (pActor->work.model.green >= 0x100) {
            pActor->work.model.green = WORLD_MAP_TINT_CHANNEL_MAX;
            pActor->work.model.greenStep = -pActor->work.model.greenStep;
        } else if (pActor->work.model.green < WORLD_MAP_TINT_GREEN_MIN) {
            pActor->work.model.green = WORLD_MAP_TINT_GREEN_MIN;
            pActor->work.model.greenStep = -pActor->work.model.greenStep;
        }
        pActor->work.model.scaleAngle = (pActor->work.model.scaleAngle + 8) & 0xFFF;
        pActor->work.model.scale += pActor->work.model.scaleStep;
    }
}

void WorldMapBuildSpritePrims(WorldMapGroup *pEntry, POLY_FT3 *pPrim, s32 count, s32 abr) {
    s32 i;

    for (i = count - 1; i != -1; i--, pPrim++) {
        setPolyFT3(pPrim);
        pPrim->tpage = GetTPage(0, abr, WORLD_MAP_SCREEN_VRAM_X, WORLD_MAP_SCREEN_VRAM_Y);
        setRGB0(pPrim, 0, 0, 0);
        setSemiTrans(pPrim, 1);
    }
    memcpy(pEntry->pPackets[1], pEntry->pPackets[0], count * sizeof(POLY_FT3));
}

void WorldMapSetSpritePrimColor(POLY_FT3 *pPrim, s32 count, s32 r, s32 g, s32 b) {
    s32 i;

    for (i = count - 1; i != -1; i--) {
        setRGB0(pPrim, r, g, b);
        pPrim++;
    }
}

s32 WorldMapSetupSpriteSetPrims(s32 slotIndex) {
    WorldMapGroup *pEntry = &g_WorldMapGroups[slotIndex + 78];

    WorldMapBuildSpritePrims(pEntry, pEntry->pPackets[0], pEntry->pModel->polyCount, 3);
    return 1;
}
s32 WorldMapUpdateSpriteSetPrims(s32 slotIndex) {
    s32 row = slotIndex - 3;
    WorldMapSlot *pActor = &g_WorldMapSlots[slotIndex];
    WorldMapGroup *pEntry = &g_WorldMapGroups[row + 81];
    s32 *pParams;
    s32 i;

    switch (pActor->command) {
    case 0:
        break;
    case 1:
        pParams = &pActor->work.model.red;
        pActor->state = 1;
        pActor->command = 0;
        pEntry->pos.x = g_WorldMapSpriteSetParams1[row * WORLD_MAP_SPRITE_SET_PARAM_COUNT];
        pEntry->pos.y = g_WorldMapSpriteSetParams1[row * WORLD_MAP_SPRITE_SET_PARAM_COUNT + 1];
        pEntry->pos.z = g_WorldMapSpriteSetParams1[row * WORLD_MAP_SPRITE_SET_PARAM_COUNT + 2];
        for (i = 3; i < WORLD_MAP_SPRITE_SET_PARAM_COUNT; i++) {
            *pParams++ = g_WorldMapSpriteSetParams1[row * WORLD_MAP_SPRITE_SET_PARAM_COUNT + i];
        }
        break;
    case 2:
        pParams = &pActor->work.model.red;
        pActor->state = 1;
        pActor->command = 0;
        pEntry->pos.x = g_WorldMapSpriteSetParams2[row * WORLD_MAP_SPRITE_SET_PARAM_COUNT];
        pEntry->pos.y = g_WorldMapSpriteSetParams2[row * WORLD_MAP_SPRITE_SET_PARAM_COUNT + 1];
        pEntry->pos.z = g_WorldMapSpriteSetParams2[row * WORLD_MAP_SPRITE_SET_PARAM_COUNT + 2];
        for (i = 3; i < WORLD_MAP_SPRITE_SET_PARAM_COUNT; i++) {
            *pParams++ = g_WorldMapSpriteSetParams2[row * WORLD_MAP_SPRITE_SET_PARAM_COUNT + i];
        }
        break;
    case 3:
        pActor->command = 0;
        pActor->state = 0;
        break;
    case 4:
        pParams = &pActor->work.model.red;
        pActor->state = 1;
        pActor->command = 0;
        pEntry->pos.x = g_WorldMapSpriteSetParams4[row * WORLD_MAP_SPRITE_SET_PARAM_COUNT];
        pEntry->pos.y = g_WorldMapSpriteSetParams4[row * WORLD_MAP_SPRITE_SET_PARAM_COUNT + 1];
        pEntry->pos.z = g_WorldMapSpriteSetParams4[row * WORLD_MAP_SPRITE_SET_PARAM_COUNT + 2];
        for (i = 3; i < WORLD_MAP_SPRITE_SET_PARAM_COUNT; i++) {
            *pParams++ = g_WorldMapSpriteSetParams4[row * WORLD_MAP_SPRITE_SET_PARAM_COUNT + i];
        }
        break;
    }
    WorldMapBuildActorModelMatrix(pActor, pEntry, (WorldMapModel *)PSX_SCRATCH);
    WorldMapSetSpritePrimColor(pEntry->pPackets[g_WorldMapPrimPacketIndex],
                               pEntry->pModel->polyCount,
                               pActor->work.model.red, pActor->work.model.green, pActor->work.model.blue);
    return 1;
}

s32 WorldMapInitGridReload(void) {
    return 1;
}

s32 WorldMapUpdateGridReload(s32 slotIndex) {
    WorldMapSlot *pActor = &g_WorldMapSlots[slotIndex];

    if (pActor->command == 1) {
        pActor->command = 0;
        DrawSync(0);
        Vsync(0);
        WorldMapFreeTileCells();
        WorldMapSetGridPosition(&g_WorldMapPlayerPosition);
        do {
            WorldMapUpdateLoadQueue();
            Vsync(0);
        } while (WorldMapGetQueuedLoadCount() > 0);
    }
    return 1;
}
void WorldMapInitializeScene(void) {
    RECT rect;
    VECTOR *pVec;

    WorldMapInitGfxEnv();
    rect.x = 0;
    rect.y = 0;
    rect.w = WORLD_MAP_SCREEN_WIDTH;
    rect.h = WORLD_MAP_SCREEN_HEIGHT;
    MoveImage(&rect, WORLD_MAP_SCREEN_VRAM_X, WORLD_MAP_SCREEN_VRAM_Y);
    DrawSync(0);
    WorldMapDrawFadeFrames(0x40, 0, 4, 2);
    while (ArchiveDataSync() >= 3) {
    }
    WorldMapDecompressMapData();
    WorldMapAllocSlotPool();
    g_WorldMapModeMatrix = g_WorldMapIdentityMatrix;
    g_WorldMapTpageAbr = 2;
    g_WorldMapFadeStep = 0x10;
    g_WorldMapMode4EntryTriggered = 0;
    g_WorldMapRotationMatrixValid = 0;
    g_WorldMapMoveCloudsCallback = WorldMapMoveClouds;
    WorldMapComputeClipPlaneVectors();
    ArchiveCdDataSync(0);
    WorldMapLoadSedsBank();
    pVec = &g_WorldMapPlayerPosition;
    pVec->vx = 0x1800000;
    g_WorldMapPlayerPosition.vy = 0xFFF00000;
    g_WorldMapPlayerPosition.vz = 0x1A00000;
    WorldMapInitSpriteSets();
    WorldMapLoadTextureClut();
    WorldMapLoadClutAndTpageIds();
    WorldMapInitBackdropPrims();
    WorldMapAllocCloudBuffers();
    WorldMapInitTileAnimEntries();
    WorldMapInitFrameAnimEntries();
    WorldMapSetupSkyPrims();
    WorldMapInitSpriteGroupTables();
    ArchiveCdDataSync(0);
    SoundAddSedsEntry(g_MenuSedsFile);
    ArchiveSetIndex(WORLD_MAP_ARCHIVE_DIRECTORY_INDEX, 0);
    WorldMapSetGridPosition(pVec);
    do {
        WorldMapUpdateLoadQueue();
        Vsync(0);
    } while (WorldMapGetQueuedLoadCount() > 0);
    WorldMapAddSlot((void *)WorldMapModeInitFadeRect, (void *)WorldMapUpdateScreenFade);
    WorldMapAddSlot((void *)WorldMapSetSlotSceneScript, (void *)WorldMapRunSlotScript);
    WorldMapAddSlot((void *)WorldMapInitSceneScriptCamera, (void *)WorldMapUpdateSceneScriptCamera);
    WorldMapAddSlot((void *)WorldMapInitSlotSpriteGroups, (void *)WorldMapUpdateSlotSpriteGroups);
    WorldMapAddSlot((void *)WorldMapEnterNop, (void *)WorldMapUpdateFrameWithoutGridSprites);
    WorldMapInitTilePrimBuffers();
    WorldMapInitPrimTemplateBuffers();
    WorldMapAllocCloudPrimBuffers();
    WorldMapInitEncounterTimers();
}
s32 WorldMapShutdownScene(void) {
    u16 v;

    SoundStopAllElements();
    SoundRemoveSedsEntry(g_MenuSedsFile);
    HeapFree(g_MenuSedsFile);
    WorldMapFreeSpriteSets();
    WorldMapFreeCloudBuffers();
    WorldMapFreeCloudPrimBuffers();
    WorldMapFreeTileAnimEntries();
    WorldMapFreeFrameAnimEntries();
    WorldMapFreeSpriteGroupTable();
    WorldMapFreePrimTemplateBuffers();
    WorldMapFreeTileCells();
    HeapFree(g_WorldMapGfxEnvs[0].pOt);
    HeapFree(g_WorldMapGfxEnvs[1].pOt);
    HeapFree(g_WorldMapGfxEnvs[0].pTilePrims);
    HeapFree(g_WorldMapGfxEnvs[1].pTilePrims);
    HeapFree(g_WorldMapDecompressedMapData);
    WorldMapFreeSlotPool();
    v = g_WorldMapCameraRot.vy;
    g_NextMapId = 0x269;
    g_NextMapFlags = 4;
    g_WorldMapExitFlag = 1;
    g_NextMapRotationY = v;
    return 1;
}

s32 WorldMapSetSlotSceneScript(s32 slotIndex) {
    g_WorldMapSlots[slotIndex].work.script.pc = (u32)g_WorldMapSceneScript;
    return 1;
}
