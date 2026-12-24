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
#include "system/memory.h"

// system/memory.h has it return a u_int, which changes the register use of the shutdown code here

typedef struct {
    /* 0x00 */ VECTOR scale;
    /* 0x10 */ u8 pad10[0x90];
    /* 0xA0 */ SVECTOR rot;
    /* 0xA8 */ u8 padA8[0x48];
    /* 0xF0 */ MATRIX mat;
} WorldMapModel; // Size: 0x110

// The sprite set slots: the scene's slots from this index on, each driving the group
// this many into g_WorldMapGroups plus its offset from the first of them.
#define WORLD_MAP_SPRITE_SET_SLOT_FIRST 3
#define WORLD_MAP_SPRITE_SET_GROUP_BASE 81

void WorldMapBuildActorModelMatrix(WorldMapSlot *pActor, WorldMapGroup *pOut, WorldMapModel *pModel) {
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
        pActor->work.model.scaleAngle = (pActor->work.model.scaleAngle + 8) & WORLD_MAP_ANGLE_MASK;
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
    WorldMapGroup *pEntry = &g_WorldMapGroups[slotIndex + (WORLD_MAP_SPRITE_SET_GROUP_BASE - WORLD_MAP_SPRITE_SET_SLOT_FIRST)];

    WorldMapBuildSpritePrims(pEntry, pEntry->pPackets[0], pEntry->pModel->polyCount, WORLD_MAP_TPAGE_ABR_SUBTRACTIVE);
    return WORLD_MAP_SLOT_STATE_UPDATE;
}
s32 WorldMapUpdateSpriteSetPrims(s32 slotIndex) {
    s32 row = slotIndex - WORLD_MAP_SPRITE_SET_SLOT_FIRST;
    WorldMapSlot *pActor = &g_WorldMapSlots[slotIndex];
    WorldMapGroup *pEntry = &g_WorldMapGroups[row + WORLD_MAP_SPRITE_SET_GROUP_BASE];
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
    return WORLD_MAP_SLOT_STATE_UPDATE;
}

s32 WorldMapInitGridReload(s32 index) {
    return WORLD_MAP_SLOT_STATE_UPDATE;
}

s32 WorldMapUpdateGridReload(s32 slotIndex) {
    WorldMapSlot *pActor = &g_WorldMapSlots[slotIndex];

    if (pActor->command == 1) {
        pActor->command = 0;
        DrawSync(0);
        VSync(0);
        WorldMapFreeTileCells();
        WorldMapSetGridPosition(&g_WorldMapPlayerPosition);
        do {
            WorldMapUpdateLoadQueue();
            VSync(0);
        } while (WorldMapGetQueuedLoadCount() > 0);
    }
    return WORLD_MAP_SLOT_STATE_UPDATE;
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
    WorldMapDrawFadeFrames(WORLD_MAP_INIT_FADE_FRAMES, 0, WORLD_MAP_INIT_FADE_COLOR_STEP, WORLD_MAP_TPAGE_ABR_HALF_FRONT);
    while (ArchiveDataSync() >= WORLD_MAP_ARCHIVE_PENDING_BUSY) {
    }
    WorldMapDecompressMapData();
    WorldMapAllocSlotPool();
    g_WorldMapModeMatrix = g_WorldMapIdentityMatrix;
    g_WorldMapTpageAbr = WORLD_MAP_TPAGE_ABR_HALF_FRONT;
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
    ArchiveSetIndex(ARCHIVE_DIR_WORLD_MAP, 0);
    WorldMapSetGridPosition(&g_WorldMapPlayerPosition);
    do {
        WorldMapUpdateLoadQueue();
        VSync(0);
    } while (WorldMapGetQueuedLoadCount() > 0);
    WorldMapAddSlot(WorldMapModeInitFadeRect, WorldMapUpdateScreenFade);
    WorldMapAddSlot(WorldMapSetSlotSceneScript, WorldMapRunSlotScript);
    WorldMapAddSlot(WorldMapInitSceneScriptCamera, WorldMapUpdateSceneScriptCamera);
    WorldMapAddSlot(WorldMapInitSlotSpriteGroups, WorldMapUpdateSlotSpriteGroups);
    WorldMapAddSlot(WorldMapEnterNop, WorldMapUpdateFrameWithoutGridSprites);
    WorldMapInitTilePrimBuffers();
    WorldMapInitPrimTemplateBuffers();
    WorldMapAllocCloudPrimBuffers();
    WorldMapInitEncounterTimers();
}
s32 WorldMapShutdownScene(void) {
    u16 v;

    SoundStopAllElements();
    SoundRemoveSedsEntry(g_MenuSedsFile);
    ((void (*)(void*))HeapFree)(g_MenuSedsFile);
    WorldMapFreeSpriteSets();
    WorldMapFreeCloudBuffers();
    WorldMapFreeCloudPrimBuffers();
    WorldMapFreeTileAnimEntries();
    WorldMapFreeFrameAnimEntries();
    WorldMapFreeSpriteGroupTable();
    WorldMapFreePrimTemplateBuffers();
    WorldMapFreeTileCells();
    ((void (*)(void*))HeapFree)(g_WorldMapGfxEnvs[0].pOt);
    ((void (*)(void*))HeapFree)(g_WorldMapGfxEnvs[1].pOt);
    ((void (*)(void*))HeapFree)(g_WorldMapGfxEnvs[0].pTilePrims);
    ((void (*)(void*))HeapFree)(g_WorldMapGfxEnvs[1].pTilePrims);
    ((void (*)(void*))HeapFree)(g_WorldMapDecompressedMapData);
    WorldMapFreeSlotPool();
    v = g_WorldMapCameraRot.vy;
    g_GameState.mapNum = 0x269;
    g_GameState.nextMapFlags = 4;
    g_WorldMapExitFlag = 1;
    g_GameState.entryAngle = v;
    return 1;
}

s32 WorldMapSetSlotSceneScript(s32 slotIndex) {
    g_WorldMapSlots[slotIndex].work.script.pc = g_WorldMapSceneScript;
    return WORLD_MAP_SLOT_STATE_UPDATE;
}
