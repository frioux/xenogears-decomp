#include "common.h"
#include "psyq/libetc.h"
#include "psyq/libgpu.h"
#include "psyq/memory.h"
#include "psyq/libgte.h"
#include "psyq/inline_c.h"
#include "system/model.h"
#include "world_map/world_map.h"
#include "system/archive.h"
#include "system/sound.h"
#include "system/kernel.h"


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


extern int Vsync(int mode);
extern void HeapFree(void *pMem);
extern void SoundStopAllElements(void);

extern int ArchiveDataSync(void);
extern int ArchiveCdDataSync(int);
extern void WorldMapAddSlot(void *, void *);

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
        pEntry->pos.vx = g_WorldMapSpriteSetParams1[row * WORLD_MAP_SPRITE_SET_PARAM_COUNT];
        pEntry->pos.vy = g_WorldMapSpriteSetParams1[row * WORLD_MAP_SPRITE_SET_PARAM_COUNT + 1];
        pEntry->pos.vz = g_WorldMapSpriteSetParams1[row * WORLD_MAP_SPRITE_SET_PARAM_COUNT + 2];
        for (i = 3; i < WORLD_MAP_SPRITE_SET_PARAM_COUNT; i++) {
            *pParams++ = g_WorldMapSpriteSetParams1[row * WORLD_MAP_SPRITE_SET_PARAM_COUNT + i];
        }
        break;
    case 2:
        pParams = &pActor->work.model.red;
        pActor->state = 1;
        pActor->command = 0;
        pEntry->pos.vx = g_WorldMapSpriteSetParams2[row * WORLD_MAP_SPRITE_SET_PARAM_COUNT];
        pEntry->pos.vy = g_WorldMapSpriteSetParams2[row * WORLD_MAP_SPRITE_SET_PARAM_COUNT + 1];
        pEntry->pos.vz = g_WorldMapSpriteSetParams2[row * WORLD_MAP_SPRITE_SET_PARAM_COUNT + 2];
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
        pEntry->pos.vx = g_WorldMapSpriteSetParams4[row * WORLD_MAP_SPRITE_SET_PARAM_COUNT];
        pEntry->pos.vy = g_WorldMapSpriteSetParams4[row * WORLD_MAP_SPRITE_SET_PARAM_COUNT + 1];
        pEntry->pos.vz = g_WorldMapSpriteSetParams4[row * WORLD_MAP_SPRITE_SET_PARAM_COUNT + 2];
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
    g_WorldMapPlayerPosition.vx = 0x1800000;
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
    WorldMapSetGridPosition(&g_WorldMapPlayerPosition);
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
    g_NextMapFlags[0] = 4;
    g_WorldMapExitFlag = 1;
    g_NextMapRotationY = v;
    return 1;
}

s32 WorldMapSetSlotSceneScript(s32 slotIndex) {
    g_WorldMapSlots[slotIndex].work.script.pc = g_WorldMapSceneScript;
    return 1;
}
