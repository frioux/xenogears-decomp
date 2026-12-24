#include "common.h"
#include "psyq/libgpu.h"
#include "psyq/libgte.h"
#include "psyq/memory.h"
#include "psyq/rand.h"
#include "system/model.h"
#include "system/sound.h"
#include "world_map/world_map.h"
#include "system/archive.h"
#include "system/kernel.h"
#include "system/memory.h"

// system/memory.h has it return a u_int, which changes the register use of the shutdown code here
extern void* HeapAlloc(u_int allocSize, u_int allocFlags);

// The scanline amplitude table is 0xC0 halfword entries, filled by WorldMapUpdateScanlineAmplitudes; the slot's
// fade level walks between these two bounds.
#define WORLD_MAP_SCANLINE_COUNT 0xC0
#define WORLD_MAP_SCANLINE_AMPLITUDE_MAX 0x40
#define WORLD_MAP_SCANLINE_AMPLITUDE_MIN 2

// The strip of the frame buffer the scanline quads redraw line by line: its left edge
// and width, and the VRAM position it is copied to and textured from.
#define WORLD_MAP_SCANLINE_LEFT 0x40
#define WORLD_MAP_SCANLINE_WIDTH 0xC0
#define WORLD_MAP_SCANLINE_VRAM_X 0x280
#define WORLD_MAP_SCANLINE_VRAM_Y 0x100

// The shade the fade quads are built with and reset to when a fade ends, and the shade
// their RGB channels ramp up to (the fast fade steps by 4, so it stops one step short).
#define WORLD_MAP_SHADE_MAX 0xFF
#define WORLD_MAP_SHADE_MAX_STEP4 0xFC

// the short vector the sprite-group init calls take their position from (12-bit fixed,
// scaled down by the callers), in the scratchpad
#define WORLD_MAP_TILE_POS ((SVECTOR *)0x1F8000A0)

// the three sprite groups kept on the current slot's position
#define WORLD_MAP_SPRITE_GROUP40 40
#define WORLD_MAP_SPRITE_GROUP41 41
#define WORLD_MAP_SPRITE_GROUP42 42

extern DR_MOVE g_WorldMapDrawMovePrims[];
extern s16 g_WorldMapScriptModeScript[];
extern u16 g_WorldMapFadeModeStateIds[];
extern u16 g_WorldMapFadeModeStateFrames[];
extern POLY_FT4 *g_WorldMapScanlineQuads[];
extern POLY_FT4 *g_WorldMapScanlineQuadsSecond;
extern u16 *g_WorldMapScanlineAmplitudes;

extern s32 WorldMapStartFadeModeSequence(s32 index);
extern s32 WorldMapUpdateFadeModeSequence(s32 index);
extern s32 WorldMapInitCameraTargetSlotAtPlayerPosition(s32 index);
extern s32 WorldMapUpdateFadeModeCamera(s32 index);
extern s32 WorldMapInitGroupSlotAtPlayerPosition(s32 index);
extern s32 WorldMapUpdateSlotColorFade(s32 index);
extern s32 WorldMapInitScaledGroupSlot(s32 index);
extern s32 WorldMapUpdateSlotColorFadeFast(s32 index);
extern s32 WorldMapInitScanlineNoise(s32 index);
extern s32 WorldMapDrawScanlineNoise(s32 index);
extern s32 WorldMapInitScanlineAmplitude(s32 index);
extern s32 WorldMapUpdateScanlineAmplitudes(s32 index);
extern s32 WorldMapSetSlotScriptTable(s32 index);
extern s32 WorldMapInitScriptCamera(s32 index);
extern s32 WorldMapUpdateScriptCamera(s32 index);

s32 WorldMapInitSlotAtScrollPosition(s32 index) {
    WorldMapSlot *pSlot = &g_WorldMapSlots[index];

    pSlot->pos.vx = g_WorldMapPlayerPosition.vx;
    pSlot->pos.vy = g_WorldMapPlayerPosition.vy;
    pSlot->pos.vz = g_WorldMapPlayerPosition.vz;
    return WORLD_MAP_SLOT_STATE_UPDATE;
}
s32 WorldMapStartSpriteGroupsAtSlotPosition(s32 index) {
    WorldMapSlot *pSlot = &g_WorldMapSlots[index];

    if (pSlot->command != 1) {
        return WORLD_MAP_SLOT_STATE_UPDATE;
    }
    pSlot->command = 0;
    WORLD_MAP_TILE_POS->vx = pSlot->pos.vx >> 12;
    WORLD_MAP_TILE_POS->vy = pSlot->pos.vy >> 12;
    WORLD_MAP_TILE_POS->vz = pSlot->pos.vz >> 12;
    WorldMapInitSpriteGroupSprites(WORLD_MAP_SPRITE_GROUP40, WORLD_MAP_TILE_POS, 0);
    WorldMapInitSpriteGroupSprites(WORLD_MAP_SPRITE_GROUP41, WORLD_MAP_TILE_POS, 0);
    WorldMapInitSpriteGroupSprites(WORLD_MAP_SPRITE_GROUP42, WORLD_MAP_TILE_POS, 0);
    return WORLD_MAP_SLOT_STATE_UPDATE;
}

void WorldMapSetPrimColors(POLY_FT4 *pPrim, s32 count, s32 a, s32 b, s32 c) {
    s32 i;

    for (i = 0; i < count; i++, pPrim++) {
        pPrim->r0 = a;
        pPrim->g0 = b;
        pPrim->b0 = c;
    }
}

s32 WorldMapInitFadeGroups(s32 index) {
    WorldMapGroup *pGroup = g_WorldMapGroups;
    WorldMapSlot *pSlot = &g_WorldMapSlots[index];

    pSlot->pos.vx = g_WorldMapPlayerPosition.vx;
    pSlot->pos.vy = 0xFFF80000;
    pSlot->pos.vz = g_WorldMapPlayerPosition.vz;
    pSlot->work.burst.scale = 0;
    pSlot->work.burst.spread = -0x800;
    pSlot->work.burst.shade = WORLD_MAP_SHADE_NEUTRAL;
    WorldMapSetupPrimTemplates(pGroup, pGroup->pPackets[0], pGroup->pModel->polyCount);
    pGroup = pGroup + 1;
    WorldMapSetupPrimTemplates(pGroup, pGroup->pPackets[0], pGroup->pModel->polyCount);
    return WORLD_MAP_SLOT_STATE_IDLE;
}

s32 WorldMapUpdateFadeGroups(s32 index) {
    WorldMapGroup *pGroup = g_WorldMapGroups;
    WorldMapGroup *pNextGroup;
    WorldMapSlot *pSlot = &g_WorldMapSlots[index];
    s32 spread;
    s32 pos;

    if (pSlot->command == 1) {
        pSlot->command = 0;
    }
    pos = pSlot->pos.vx >> 12;
    pGroup[1].pos.vx = pos;
    pGroup->pos.vx = pos;
    pos = pSlot->pos.vy >> 12;
    pGroup[1].pos.vy = pos;
    pGroup->pos.vy = pos;
    pos = pSlot->pos.vz >> 12;
    pGroup[1].pos.vz = pos;
    pGroup->pos.vz = pos;
    pGroup[1].mat = g_WorldMapIdentityMatrix;
    pGroup->mat = pGroup[1].mat;
    WORLD_MAP_SCALE_VECTORS->first.vx = WORLD_MAP_SCALE_VECTORS->first.vz = pSlot->work.burst.scale;
    spread = pSlot->work.burst.spread;
    WORLD_MAP_SCALE_VECTORS->first.vy = WORLD_MAP_SCALE_VECTORS->second.vy = 0x1000;
    WORLD_MAP_SCALE_VECTORS->second.vx = WORLD_MAP_SCALE_VECTORS->second.vz = spread;
    ScaleMatrix(&pGroup->mat, &WORLD_MAP_SCALE_VECTORS->first);
    ScaleMatrix(&pGroup[1].mat, &WORLD_MAP_SCALE_VECTORS->second);
    pNextGroup = pGroup + 1;
    pSlot->work.burst.scale += WORLD_MAP_SLOT_SCALE_STEP;
    if (pSlot->work.burst.scale > WORLD_MAP_SLOT_SCALE_MAX) {
        pSlot->work.burst.scale = WORLD_MAP_SLOT_SCALE_MAX;
    }
    pSlot->work.burst.spread += WORLD_MAP_SLOT_SCALE_STEP;
    if (pSlot->work.burst.spread > WORLD_MAP_SLOT_SCALE_MAX) {
        pSlot->work.burst.spread = WORLD_MAP_SLOT_SCALE_MAX;
    }
    WorldMapSetPrimColors(pGroup->pPackets[g_WorldMapPrimPacketIndex], pGroup->pModel->polyCount,
                          pSlot->work.burst.shade, pSlot->work.burst.shade, pSlot->work.burst.shade);
    pGroup = pNextGroup;
    WorldMapSetPrimColors(pGroup->pPackets[g_WorldMapPrimPacketIndex], pGroup->pModel->polyCount,
                          pSlot->work.burst.shade, pSlot->work.burst.shade, pSlot->work.burst.shade);
    pSlot->work.burst.shade -= 4;
    if (pSlot->work.burst.shade < 0) {
        pSlot->work.burst.shade = 0;
        return WORLD_MAP_SLOT_STATE_IDLE;
    }
    return WORLD_MAP_SLOT_STATE_UPDATE;
}
// The world map mode whose slots fade the screen in through the fade table
// (WorldMapUpdateScanlineAmplitudes, WorldMapUpdateSlotColorFade), initialised the same way as
// the other modes: load the map, its textures and its sound bank, then register each
// slot's init/update pair. Proposed name: WorldMapInitializeFadeMode.
void WorldMapInitializeFadeMode(void) {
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
    SoundFreeLoadedWdsAndAudioManager();
    g_WorldMapPlayerPosition.vx = 0x4000000;
    g_WorldMapPlayerPosition.vy = 0xFFF40000;
    g_WorldMapPlayerPosition.vz = 0x4000000;
    WorldMapInitSpriteSets();
    WorldMapLoadTextureClut();
    WorldMapLoadClutAndTpageIds();
    WorldMapQueueFileLoads();
    WorldMapInitBackdropPrims();
    WorldMapAllocCloudBuffers();
    WorldMapInitTileAnimEntries();
    WorldMapInitFrameAnimEntries();
    WorldMapSetupSkyPrims();
    WorldMapInitSpriteGroupTables();
    ArchiveCdDataSync(0);
    g_GameCurLoadedWDS = SoundLoadWdsFile(g_WorldMapWdsFileBuffer, 0);
    ArchiveSetIndex(ARCHIVE_DIR_WORLD_MAP, 0);
    WorldMapSetGridPosition(&g_WorldMapPlayerPosition);
    do {
        WorldMapUpdateLoadQueue();
        VSync(0);
    } while (WorldMapGetQueuedLoadCount() > 0);
    while (g_SoundControlFlags & SOUND_CTL_FLAG_TRANSFER_BUSY) {
    }
    HeapFree(g_WorldMapWdsFileBuffer);
    SoundAddSedsEntry(g_MenuSedsFile);
    memcpy(g_SoundBankLoadBuffer, g_WorldMapSoundBankBuffer,
           ArchiveDecodeAlignedSize(g_WorldMapSoundBankFileIndex));
    g_SoundAudioManager = SoundCreateAudioManagerOnHeap(g_SoundBankLoadBuffer);
    SoundPlayAudioManager(g_SoundAudioManager, SPU_VOL_MAX, 0);
    WorldMapAddSlot(WorldMapModeInitFadeRect, WorldMapUpdateScreenFade);
    WorldMapAddSlot(WorldMapStartFadeModeSequence, WorldMapUpdateFadeModeSequence);
    WorldMapAddSlot(WorldMapInitCameraTargetSlotAtPlayerPosition, WorldMapUpdateFadeModeCamera);
    WorldMapAddSlot(WorldMapInitGroupSlotAtPlayerPosition, WorldMapUpdateSlotColorFade);
    WorldMapAddSlot(WorldMapInitScaledGroupSlot, WorldMapUpdateSlotColorFadeFast);
    WorldMapAddSlot(WorldMapInitScanlineNoise, WorldMapDrawScanlineNoise);
    WorldMapAddSlot(WorldMapInitScanlineAmplitude, WorldMapUpdateScanlineAmplitudes);
    WorldMapAddSlot(WorldMapEnterNop, WorldMapUpdateFrameWithoutGridSprites);
    WorldMapInitTilePrimBuffers();
    WorldMapInitPrimTemplateBuffers();
    WorldMapAllocCloudPrimBuffers();
    WorldMapInitEncounterTimers();
}

void WorldMapExitToMap1FA(void) {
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
    v = (u16)g_WorldMapCameraRot.vy;
    g_GameState.mapNum = 0x1FA;
    g_GameState.nextMapFlags = 0;
    g_WorldMapExitFlag = 1;
    g_GameState.entryAngle = v;
}
s32 WorldMapStartFadeModeSequence(s32 index) {
    WorldMapSlot *pSlot = &g_WorldMapSlots[index];
    pSlot->work.sequence.index = 0;
    pSlot->state = g_WorldMapFadeModeStateIds[pSlot->work.sequence.index];
    pSlot->stateTimer = g_WorldMapFadeModeStateFrames[pSlot->work.sequence.index];
    pSlot->work.sequence.index = pSlot->work.sequence.index + 1;
    return WORLD_MAP_SLOT_STATE_UPDATE;
}
s32 WorldMapUpdateFadeModeSequence(s32 index) {
    WorldMapSlot *pSlot = &g_WorldMapSlots[index];

    switch (pSlot->state) {
    case 1:
        pSlot->stateTimer = pSlot->stateTimer - 1;
        if (pSlot->stateTimer < 0) {
            pSlot->state = g_WorldMapFadeModeStateIds[pSlot->work.sequence.index];
            pSlot->stateTimer = g_WorldMapFadeModeStateFrames[pSlot->work.sequence.index];
            pSlot->work.sequence.index = pSlot->work.sequence.index + 1;
        }
        break;
    case 2:
        WorldMapStartSlot(6, 1);
        pSlot->state = 1;
        break;
    case 3:
        WorldMapStartSlot(6, 0);
        pSlot->state = 1;
        break;
    case 4:
        WorldMapStartSlot(6, 2);
        pSlot->state = 1;
        break;
    case 5:
        WorldMapStartSlot(6, 3);
        pSlot->state = 1;
        break;
    case 6:
        WorldMapStartSlot(6, 4);
        pSlot->state = 1;
        break;
    case 7:
        WorldMapStartSlot(6, 5);
        pSlot->state = 1;
        break;
    case 8:
        SoundPlaySoundEffectOnFreePair((g_MenuSedsFile->sedId << 16) | 0x2E);
        SoundPlaySoundEffectOnFreePair((g_MenuSedsFile->sedId << 16) | 0x2F);
        SoundPlaySoundEffectOnFreePair((g_MenuSedsFile->sedId << 16) | 0x30);
        pSlot->state = 1;
        break;
    case 0x10:
        WorldMapStartSlot(3, 1);
        WorldMapStartSlot(4, 1);
        pSlot->state = 1;
        break;
    case 0x11:
        WorldMapStartSlot(3, 2);
        pSlot->state = 1;
        break;
    case 0x3F:
        SoundSetAudioManagerVolumeWithFade(g_SoundAudioManager, 0,
                                           WORLD_MAP_SOUND_FADE_OUT_FRAMES);
        WorldMapStartSlot(0, WORLD_MAP_FADE_COMMAND_OUT);
        g_WorldMapTpageAbr = WORLD_MAP_TPAGE_ABR_HALF_FRONT;
        g_WorldMapFadeStep = 4;
        pSlot->state = 1;
        break;
    case 0x40:
        g_WorldMapLoopActive = 0;
        g_WorldMapAreaMode = WORLD_MAP_AREA_MODE_EXIT_TO_FIELD;
        pSlot->state = 0;
        break;
    case 0:
    default:
        break;
    }
    return WORLD_MAP_SLOT_STATE_UPDATE;
}
s32 WorldMapInitCameraTargetSlotAtPlayerPosition(s32 index) {
    WorldMapSlot *pSlot = &g_WorldMapSlots[index];

    g_WorldMapRotationMatrixValid = 0;
    pSlot->last.shakeAmount = 0x1000;
    g_WorldMapScreenCenterY = WORLD_MAP_SCREEN_CENTER_Y;
    g_WorldMapScrollTarget.vx = g_WorldMapCameraTarget.vx = g_WorldMapPlayerPosition.vx;
    g_WorldMapScrollTarget.vy = g_WorldMapCameraTarget.vy = g_WorldMapPlayerPosition.vy;
    g_WorldMapScrollTarget.vz = g_WorldMapCameraTarget.vz = g_WorldMapPlayerPosition.vz;
    pSlot->command = 1;
    pSlot->state = 0;
    return WORLD_MAP_SLOT_STATE_UPDATE;
}

s32 WorldMapUpdateFadeModeCamera(s32 index) {
    u8 *pScratch = (u8 *)0x1F800000;
    WorldMapSlot *pSlot = &g_WorldMapSlots[index];
    s32 diff;
    s32 shake;

    switch (pSlot->command) {
    case 1:
        pSlot->state = 1;
        pSlot->command = 0;
        g_WorldMapCameraRot.vx = -0x80;
        g_WorldMapCameraRot.vy = -0x200;
        g_WorldMapCameraRot.vz = 0;
        pSlot->work.cameraEase.height = 0x980000;
        pSlot->work.cameraEase.targetPitch = pSlot->work.cameraEase.pitch = g_WorldMapCameraRot.vx << 12;
        g_WorldMapCameraHeight = 0x980000;
        pSlot->work.cameraEase.targetYaw = pSlot->work.cameraEase.yaw = g_WorldMapCameraRot.vy << 12;
        break;
    case 2:
        break;
    case 3:
        break;
    }
    if (g_WorldMapRotationMatrixValid == 0) {
        WorldMapBuildPathFrame(&g_WorldMapPathFrame, &g_WorldMapCameraTarget, g_WorldMapCameraHeight,
                      &g_WorldMapCameraRot);
    }
    if (pSlot->state == 1) {
        pSlot->work.cameraEase.height -= 0x10000;
        if (pSlot->work.cameraEase.height < 0x630000) {
            pSlot->work.cameraEase.height = 0x630000;
        }
        diff = pSlot->work.cameraEase.height - g_WorldMapCameraHeight;
        if (diff != 0) {
            g_WorldMapCameraHeight += diff >> 5;
        }
        pSlot->work.cameraEase.targetPitch += 0x1000;
        if (pSlot->work.cameraEase.targetPitch > 0x10000) {
            pSlot->work.cameraEase.targetPitch = 0x10000;
        }
        diff = pSlot->work.cameraEase.targetPitch - pSlot->work.cameraEase.pitch;
        if (diff != 0) {
            pSlot->work.cameraEase.pitch += diff >> 4;
            g_WorldMapCameraRot.vx = pSlot->work.cameraEase.pitch >> 12;
        }
        pSlot->work.cameraEase.targetYaw += 0x10000;
        if (pSlot->work.cameraEase.targetYaw > 0x4B0000) {
            pSlot->work.cameraEase.targetYaw = 0x4B0000;
        }
        diff = pSlot->work.cameraEase.targetYaw - pSlot->work.cameraEase.yaw;
        if (diff != 0) {
            pSlot->work.cameraEase.yaw += diff >> 5;
            g_WorldMapCameraRot.vy = pSlot->work.cameraEase.yaw >> 12;
        }
    }
    shake = rand() % (pSlot->last.shakeAmount >> 12) - (pSlot->last.shakeAmount >> 13);
    *(u16 *)(pScratch + 0xA2) = shake;
    g_WorldMapPathFrame.eye.vy = g_WorldMapPathFrame.eye.vy + shake;
    g_WorldMapPathFrame.at.vy = g_WorldMapPathFrame.at.vy + *(u16 *)(pScratch + 0xA2);
    return WORLD_MAP_SLOT_STATE_UPDATE;
}

void WorldMapInitPolyFt4Prims(WorldMapGroup *pEntry, POLY_FT4 *pPrim, s32 count, s32 abr) {
    s32 i;

    for (i = 0; i < count; i++, pPrim++) {
        setPolyFT4(pPrim);
        pPrim->tpage = GetTPage(0, abr, 0x180, 0);
        setSemiTrans(pPrim, 1);
    }
    memcpy(pEntry->pPackets[1], pEntry->pPackets[0], count * sizeof(POLY_FT4));
}

s32 WorldMapInitGroupSlotAtPlayerPosition(s32 index) {
    WorldMapSlot *pSlot = &g_WorldMapSlots[index];
    WorldMapGroup *pEntry = &g_WorldMapGroups[2];

    pSlot->state = 0;
    pSlot->pos.vx = g_WorldMapPlayerPosition.vx;
    pSlot->pos.vy = g_WorldMapPlayerPosition.vy - 0x100000;
    pSlot->pos.vz = g_WorldMapPlayerPosition.vz;
    pSlot->work.color.red = 0;
    pSlot->work.color.green = 0;
    pSlot->work.color.blue = 0;
    WorldMapInitPolyFt4Prims(pEntry, pEntry->pPackets[0], pEntry->pModel->polyCount, WORLD_MAP_TPAGE_ABR_FULL);
    pEntry->pos.vx = pSlot->pos.vx >> 12;
    pEntry->pos.vy = pSlot->pos.vy >> 12;
    pEntry->pos.vz = pSlot->pos.vz >> 12;
    return WORLD_MAP_SLOT_STATE_UPDATE;
}
s32 WorldMapUpdateSlotColorFade(s32 index) {
    WorldMapSlot *pSlot = &g_WorldMapSlots[index];
    WorldMapGroup *pEntry = &g_WorldMapGroups[2];
    POLY_FT4 *pPrim;
    s32 i;

    switch (pSlot->command) {
    case 1:
        pSlot->command = 0;
        pSlot->state = 1;
        break;
    case 2:
        pSlot->command = 0;
        pSlot->state = 0;
        pPrim = pEntry->pPackets[g_WorldMapPrimPacketIndex];
        for (i = 0; i < pEntry->pModel->polyCount; i++, pPrim++) {
            pPrim->code &= ~WORLD_MAP_PRIM_CODE_SEMI_TRANS;
            pPrim->r0 = WORLD_MAP_SHADE_NEUTRAL;
            pPrim->g0 = WORLD_MAP_SHADE_NEUTRAL;
            pPrim->b0 = WORLD_MAP_SHADE_NEUTRAL;
        }
        break;
    }
    if (pSlot->state != 0) {
        if (pSlot->state == 1) {
            pSlot->work.color.red += 1;
            pSlot->work.color.green += 1;
            pSlot->work.color.blue += 1;
            if (pSlot->work.color.red >= WORLD_MAP_SHADE_MAX) {
                pSlot->work.color.blue = WORLD_MAP_SHADE_MAX;
                pSlot->work.color.green = WORLD_MAP_SHADE_MAX;
                pSlot->work.color.red = WORLD_MAP_SHADE_MAX;
                pSlot->state = 0;
            }
        }
    }
    WorldMapSetPrimColors(pEntry->pPackets[g_WorldMapPrimPacketIndex],
                  pEntry->pModel->polyCount,
                  pSlot->work.color.red, pSlot->work.color.green, pSlot->work.color.blue);
    return WORLD_MAP_SLOT_STATE_UPDATE;
}
s32 WorldMapInitScaledGroupSlot(s32 index) {
    WorldMapGroup *pEntry = g_WorldMapGroups;
    WorldMapSlot *pSlot = &g_WorldMapSlots[index];

    pSlot->state = 0;
    pSlot->pos.vx = g_WorldMapPlayerPosition.vx;
    pSlot->pos.vy = g_WorldMapPlayerPosition.vy;
    pSlot->pos.vz = g_WorldMapPlayerPosition.vz;
    pSlot->work.color.red = 0;
    pSlot->work.color.green = 0;
    pSlot->work.color.blue = 0;
    pEntry->mat = g_WorldMapIdentityMatrix;
    *(s32 *)0x1F800008 = 0x1000;
    *(s32 *)0x1F800000 = 0x1000;
    *(s32 *)0x1F800004 = 0x7000;
    ScaleMatrix(&pEntry->mat, (VECTOR *)0x1F800000);
    pEntry[1].mat = pEntry->mat;
    WorldMapInitPolyFt4Prims(pEntry, pEntry->pPackets[0], pEntry->pModel->polyCount, WORLD_MAP_TPAGE_ABR_SUBTRACTIVE);
    pEntry++;
    WorldMapInitPolyFt4Prims(pEntry, pEntry->pPackets[0], pEntry->pModel->polyCount, WORLD_MAP_TPAGE_ABR_SUBTRACTIVE);
    return WORLD_MAP_SLOT_STATE_UPDATE;
}

s32 WorldMapUpdateSlotColorFadeFast(s32 index) {
    WorldMapSlot *pSlot = &g_WorldMapSlots[index];
    WorldMapGroup *pEntry = &g_WorldMapGroups[0];

    if (pSlot->command == 1) {
        pSlot->command = 0;
        pSlot->state = 1;
    }
    if (pSlot->state != 0) {
        if (pSlot->state == 1) {
            pSlot->work.color.red += 4;
            pSlot->work.color.green += 2;
            pSlot->work.color.blue += 1;
            if (pSlot->work.color.red >= WORLD_MAP_SHADE_MAX_STEP4) {
                pSlot->work.color.red = WORLD_MAP_SHADE_MAX_STEP4;
                pSlot->state = 0;
            }
        }
    }
    WorldMapSetPrimColors(pEntry->pPackets[g_WorldMapPrimPacketIndex],
                  pEntry->pModel->polyCount,
                  pSlot->work.color.red, pSlot->work.color.green, pSlot->work.color.blue);
    pEntry++;
    WorldMapSetPrimColors(pEntry->pPackets[g_WorldMapPrimPacketIndex],
                  pEntry->pModel->polyCount,
                  pSlot->work.color.red, pSlot->work.color.green, pSlot->work.color.blue);
    return WORLD_MAP_SLOT_STATE_UPDATE;
}
s32 WorldMapInitScanlineNoise(s32 index) {
    POLY_FT4 **ppQuadBuffers = g_WorldMapScanlineQuads;
    WorldMapBlock16 *pSrc;
    WorldMapBlock16 *pDst;
    WorldMapBlock16 *pEnd;
    u16 *pFill;
    u16 value;
    u8 level;
    u8 code;
    u8 shade;
    POLY_FT4 *pQuad;
    s32 i;

    ppQuadBuffers[0] = HeapAlloc(WORLD_MAP_SCANLINE_COUNT * sizeof(POLY_FT4), 0);
    g_WorldMapScanlineQuadsSecond = HeapAlloc(WORLD_MAP_SCANLINE_COUNT * sizeof(POLY_FT4), 0);
    g_WorldMapScanlineAmplitudes = HeapAlloc(WORLD_MAP_SCANLINE_COUNT * sizeof(u16), 0);
    i = 0;
    level = WORLD_MAP_PRIM_TAG_LEN;
    code = WORLD_MAP_PRIM_CODE_POLY_FT4;
    pQuad = ppQuadBuffers[0];
    shade = WORLD_MAP_SHADE_NEUTRAL;
    for (; i < WORLD_MAP_SCANLINE_COUNT; i++) {
        setcode(pQuad, code);
        setlen(pQuad, level);
        pQuad->r0 = shade;
        pQuad->g0 = shade;
        pQuad->b0 = shade;
        pQuad->code |= WORLD_MAP_PRIM_CODE_RAW_TEXTURE;
        pQuad->tpage = GetTPage(2, 0, WORLD_MAP_SCANLINE_VRAM_X, WORLD_MAP_SCANLINE_VRAM_Y);
        pQuad++;
    }
    pSrc = (WorldMapBlock16 *)g_WorldMapScanlineQuads[0];
    pDst = (WorldMapBlock16 *)g_WorldMapScanlineQuadsSecond;
    pEnd = pSrc + WORLD_MAP_SCANLINE_COUNT * sizeof(POLY_FT4) / sizeof(WorldMapBlock16);
    do {
        *pDst++ = *pSrc++;
    } while (pSrc != pEnd);
    pFill = g_WorldMapScanlineAmplitudes;
    // u16 local, not a literal: retail materialises the 1 once before the loop
    value = 1;
    for (i = WORLD_MAP_SCANLINE_COUNT - 1; i >= 0; i--) {
        *pFill++ = value;
    }
    return WORLD_MAP_SLOT_STATE_UPDATE;
}
s32 WorldMapDrawScanlineNoise(s32 index) {
    POLY_FT4 *pQuad = g_WorldMapScanlineQuads[g_WorldMapPrimPacketIndex];
    u16 *pFade = g_WorldMapScanlineAmplitudes;
    DR_MOVE *pMove;
    s32 delta;
    s32 i;
    RECT rect;

    for (i = 0; i < WORLD_MAP_SCANLINE_COUNT; i++) {
        delta = rand() % *pFade - *pFade / 2;
        pFade++;
        pQuad->y0 = i;
        pQuad->y1 = i;
        pQuad->v0 = i;
        pQuad->v1 = i;
        pQuad->u0 = 0;
        pQuad->u1 = WORLD_MAP_SCANLINE_WIDTH;
        pQuad->u2 = 0;
        pQuad->u3 = WORLD_MAP_SCANLINE_WIDTH;
        pQuad->x0 = delta + WORLD_MAP_SCANLINE_LEFT;
        pQuad->x1 = delta + (WORLD_MAP_SCANLINE_LEFT + WORLD_MAP_SCANLINE_WIDTH);
        pQuad->x2 = delta + WORLD_MAP_SCANLINE_LEFT;
        pQuad->x3 = delta + (WORLD_MAP_SCANLINE_LEFT + WORLD_MAP_SCANLINE_WIDTH);
        pQuad->y2 = i + 1;
        pQuad->y3 = i + 1;
        pQuad->v2 = i + 1;
        pQuad->v3 = i + 1;
        addPrim(g_WorldMapRenderContext->pOt, pQuad);
        pQuad++;
    }
    rect.x = WORLD_MAP_SCANLINE_LEFT;
    rect.w = WORLD_MAP_SCANLINE_WIDTH;
    rect.h = WORLD_MAP_SCREEN_HEIGHT;
    rect.y = g_WorldMapPrimPacketIndex * WORLD_MAP_SCREEN_HEIGHT;
    SetDrawMove(&g_WorldMapDrawMovePrims[g_WorldMapPrimPacketIndex], &rect, WORLD_MAP_SCANLINE_VRAM_X, WORLD_MAP_SCANLINE_VRAM_Y);
    pMove = &g_WorldMapDrawMovePrims[g_WorldMapPrimPacketIndex];
    addPrim(g_WorldMapRenderContext->pOt, pMove);
    return WORLD_MAP_SLOT_STATE_UPDATE;
}
s32 WorldMapInitScanlineAmplitude(s32 index) {
    WorldMapSlot *pSlot = &g_WorldMapSlots[index];

    pSlot->state = 0;
    pSlot->work.scanline.amplitude = 1;
    return WORLD_MAP_SLOT_STATE_UPDATE;
}

s32 WorldMapUpdateScanlineAmplitudes(s32 index) {
    WorldMapSlot *pSlot = &g_WorldMapSlots[index];
    s32 i;
    u16 *pFill;
    s32 start;
    s16 level;
    s16 request;

    request = pSlot->command - 1;
    switch (request) {
    case 0:
        pSlot->command = 0;
        pSlot->state = 1;
        break;
    case 1:
        pSlot->command = 0;
        pSlot->state = 2;
        break;
    case 2:
        pSlot->command = 0;
        pSlot->state = 3;
        break;
    case 3:
        pSlot->command = 0;
        pSlot->state = 4;
        break;
    case 4:
        pSlot->command = 0;
        pSlot->state = 5;
        break;
    }
    switch (pSlot->state) {
    case 0:
        break;
    case 1:
        pFill = g_WorldMapScanlineAmplitudes;
        for (i = WORLD_MAP_SCANLINE_COUNT - 1; i >= 0; i--) {
            *pFill++ = pSlot->work.scanline.amplitude;
        }
        start = rand() & 0x3F;
        pFill = g_WorldMapScanlineAmplitudes + start;
        i = start;
        while (i < start + (rand() & 0x1F) + 1) {
            if ((rand() & 3) == 0) {
                *pFill = (rand() & 0x3F) + 1;
            }
            i++;
            pFill++;
        }
        start = (rand() & 0x3F) + 0x40;
        pFill = g_WorldMapScanlineAmplitudes + start;
        i = start;
        while (i < start + (rand() & 0x1F) + 1) {
            if ((rand() & 3) == 0) {
                *pFill = (rand() & 0x3F) + 1;
            }
            i++;
            pFill++;
        }
        start = (rand() & 0x1F) + 0x80;
        pFill = g_WorldMapScanlineAmplitudes + start;
        i = start;
        while (i < start + (rand() & 0x1F) + 1) {
            if ((rand() & 3) == 0) {
                *pFill = (rand() & 0x3F) + 1;
            }
            i++;
            pFill++;
        }
        break;
    case 2:
        pFill = g_WorldMapScanlineAmplitudes;
        pSlot->work.scanline.amplitude += 1;
        if (pSlot->work.scanline.amplitude > WORLD_MAP_SCANLINE_AMPLITUDE_MAX) {
            pSlot->work.scanline.amplitude = WORLD_MAP_SCANLINE_AMPLITUDE_MAX;
        }
        for (i = WORLD_MAP_SCANLINE_COUNT - 1; i >= 0; i--) {
            *pFill++ = pSlot->work.scanline.amplitude;
        }
        break;
    case 3:
        pFill = g_WorldMapScanlineAmplitudes;
        pSlot->work.scanline.amplitude -= 1;
        if (pSlot->work.scanline.amplitude < WORLD_MAP_SCANLINE_AMPLITUDE_MIN) {
            pSlot->work.scanline.amplitude = WORLD_MAP_SCANLINE_AMPLITUDE_MIN;
        }
        for (i = WORLD_MAP_SCANLINE_COUNT - 1; i >= 0; i--) {
            *pFill++ = pSlot->work.scanline.amplitude;
        }
        break;
    case 4:
        pFill = g_WorldMapScanlineAmplitudes;
        for (i = 0; i < WORLD_MAP_SCANLINE_COUNT; i++) {
            if ((rand() & 3) == 0) {
                *pFill = (rand() & 0x3F) + 1;
            }
            pFill++;
        }
        break;
    case 5:
        pFill = g_WorldMapScanlineAmplitudes;
        // s16 local, not a literal: retail materialises the 2 once before the loop
        level = WORLD_MAP_SCANLINE_AMPLITUDE_MIN;
        for (i = WORLD_MAP_SCANLINE_COUNT - 1; i >= 0; i--) {
            *pFill++ = level;
        }
        break;
    }
    return WORLD_MAP_SLOT_STATE_UPDATE;
}
// The second fade mode: the same initialisation as WorldMapInitializeFadeMode above, but the slot
// table is driven by a script and five sprite sets of its own.
void WorldMapInitializeScriptMode(void) {
    RECT rect;
    WorldMapSlotHandler pSpriteSetInit;
    WorldMapSlotHandler pSpriteSetUpdate;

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
    SoundFreeLoadedWdsAndAudioManager();
    g_WorldMapPlayerPosition.vx = 0x70A9000;
    g_WorldMapPlayerPosition.vy = 0xFFEB8000;
    g_WorldMapPlayerPosition.vz = 0x42AA000;
    WorldMapInitSpriteSets();
    WorldMapLoadTextureClut();
    WorldMapLoadClutAndTpageIds();
    WorldMapQueueFileLoads();
    WorldMapInitBackdropPrims();
    WorldMapRelocateMapEntryOffsets();
    WorldMapAllocCloudBuffers();
    WorldMapInitTileAnimEntries();
    WorldMapInitFrameAnimEntries();
    WorldMapSetupSkyPrims();
    WorldMapInitSpriteGroupTables();
    ArchiveCdDataSync(0);
    g_GameCurLoadedWDS = SoundLoadWdsFile(g_WorldMapWdsFileBuffer, 0);
    ArchiveSetIndex(ARCHIVE_DIR_WORLD_MAP, 0);
    WorldMapSetGridPosition(&g_WorldMapPlayerPosition);
    do {
        WorldMapUpdateLoadQueue();
        VSync(0);
    } while (WorldMapGetQueuedLoadCount() > 0);
    while (g_SoundControlFlags & SOUND_CTL_FLAG_TRANSFER_BUSY) {
    }
    HeapFree(g_WorldMapWdsFileBuffer);
    SoundAddSedsEntry(g_MenuSedsFile);
    memcpy(g_SoundBankLoadBuffer, g_WorldMapSoundBankBuffer,
           ArchiveDecodeAlignedSize(g_WorldMapSoundBankFileIndex));
    g_SoundAudioManager = SoundCreateAudioManagerOnHeap(g_SoundBankLoadBuffer);
    SoundPlayAudioManager(g_SoundAudioManager, SPU_VOL_MAX, 0);
    WorldMapAddSlot(WorldMapModeInitFadeRect, WorldMapUpdateScreenFade);
    WorldMapAddSlot(WorldMapSetSlotScriptTable, WorldMapRunSlotScript);
    WorldMapAddSlot(WorldMapInitScriptCamera, WorldMapUpdateScriptCamera);
    pSpriteSetInit = WorldMapSetupSpriteSetPrims;
    pSpriteSetUpdate = WorldMapUpdateSpriteSetPrims;
    WorldMapAddSlot(pSpriteSetInit, pSpriteSetUpdate);
    WorldMapAddSlot(pSpriteSetInit, pSpriteSetUpdate);
    WorldMapAddSlot(pSpriteSetInit, pSpriteSetUpdate);
    WorldMapAddSlot(pSpriteSetInit, pSpriteSetUpdate);
    WorldMapAddSlot(pSpriteSetInit, pSpriteSetUpdate);
    WorldMapAddSlot(WorldMapInitGridReload, WorldMapUpdateGridReload);
    WorldMapAddSlot(WorldMapInitNop, WorldMapUpdateFrame);
    WorldMapInitTilePrimBuffers();
    WorldMapInitPrimTemplateBuffers();
    WorldMapAllocCloudPrimBuffers();
    WorldMapAllocSpritePrimBuffers();
    WorldMapInitEncounterTimers();
}

s32 WorldMapExitToMap269(void) {
    u16 v;

    SoundStopAllElements();
    SoundRemoveSedsEntry(g_MenuSedsFile);
    ((void (*)(void*))HeapFree)(g_MenuSedsFile);
    WorldMapFreeSpriteSets();
    WorldMapFreeSpritePrimBuffers();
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
    v = (u16)g_WorldMapCameraRot.vy;
    g_GameState.mapNum = 0x269;
    g_GameState.nextMapFlags = 2;
    g_WorldMapExitFlag = 1;
    g_GameState.entryAngle = v;
    return 1;
}

s32 WorldMapSetSlotScriptTable(s32 index) {
    g_WorldMapSlots[index].work.script.pc = g_WorldMapScriptModeScript;
    return WORLD_MAP_SLOT_STATE_UPDATE;
}

s32 WorldMapInitScriptCamera(s32 index) {
    WorldMapSlot *pSlot = &g_WorldMapSlots[index];

    g_WorldMapScreenCenterY = WORLD_MAP_SCREEN_CENTER_Y;
    pSlot->last.shakeAmount = 0x1000;
    pSlot->pos.vx = g_WorldMapScrollTarget.vx = g_WorldMapCameraTarget.vx = g_WorldMapPlayerPosition.vx;
    pSlot->pos.vy = g_WorldMapScrollTarget.vy = g_WorldMapCameraTarget.vy = g_WorldMapPlayerPosition.vy;
    pSlot->pos.vz = g_WorldMapScrollTarget.vz = g_WorldMapCameraTarget.vz = g_WorldMapPlayerPosition.vz;
    pSlot->state = 0;
    pSlot->command = 0;
    pSlot->work.scriptCamera.cameraHeight = 0x500000;
    g_WorldMapCameraRot.vx = -0x220;
    g_WorldMapCameraRot.vy = 0;
    g_WorldMapCameraRot.vz = 0;
    pSlot->dir.vx = pSlot->work.scriptCamera.targetRotX = -0x220000;
    pSlot->dir.vy = pSlot->work.scriptCamera.targetRotY = g_WorldMapCameraRot.vy << 12;
    g_WorldMapRotationMatrixValid = 0;
    g_WorldMapCameraHeight = 0x500000;
    pSlot->dir.vz = pSlot->work.scriptCamera.targetRotZ = g_WorldMapCameraRot.vz << 12;
    return WORLD_MAP_SLOT_STATE_UPDATE;
}

s32 WorldMapUpdateScriptCamera(s32 index) {
    WorldMapSlot *pSlot = &g_WorldMapSlots[index];
    u8 *pScratch = (u8 *)0x1F800000;
    s16 request;
    s32 shake;

    request = pSlot->command - 1;
    switch (request) {
    case 0:
        pSlot->command = 0;
        pSlot->state = 1;
        pSlot->work.scriptCamera.targetRotX = pSlot->dir.vx;
        pSlot->work.scriptCamera.targetRotY = pSlot->dir.vy;
        pSlot->work.scriptCamera.targetRotZ = pSlot->dir.vz;
        break;
    case 1:
        pSlot->command = 0;
        pSlot->state = 0;
        pSlot->work.scriptCamera.cameraHeight = 0x3E0000;
        g_WorldMapCameraRot.vx = -0x20;
        g_WorldMapCameraRot.vy = 0xD70;
        g_WorldMapCameraRot.vz = 0;
        pSlot->dir.vx = pSlot->work.scriptCamera.targetRotX = 0xFFFE0000;
        pSlot->dir.vy = pSlot->work.scriptCamera.targetRotY = g_WorldMapCameraRot.vy << 12;
        g_WorldMapCameraHeight = 0x3E0000;
        pSlot->dir.vz = pSlot->work.scriptCamera.targetRotZ = g_WorldMapCameraRot.vz << 12;
        break;
    case 2:
        pSlot->command = 0;
        pSlot->state = 2;
        break;
    case 3:
        pSlot->command = 0;
        pSlot->state = 3;
        g_WorldMapScrollTarget.vx = 0x07499000;
        g_WorldMapScrollTarget.vy = 0xFFE74000;
        g_WorldMapScrollTarget.vz = 0x0408A000;
        break;
    case 4:
        pSlot->command = 0;
        pSlot->state = 4;
        break;
    case 5:
        pSlot->state = 5;
        pSlot->last.shakeAmount = 0x1000;
        pSlot->command = 0;
        pSlot->work.scriptCamera.cameraHeight = 0x320000;
        g_WorldMapCameraRot.vx = 0x40;
        g_WorldMapCameraRot.vy = 0xD40;
        g_WorldMapCameraRot.vz = 0;
        pSlot->dir.vx = pSlot->work.scriptCamera.targetRotX = 0x40000;
        pSlot->dir.vy = pSlot->work.scriptCamera.targetRotY = g_WorldMapCameraRot.vy << 12;
        g_WorldMapCameraHeight = 0x320000;
        pSlot->dir.vz = pSlot->work.scriptCamera.targetRotZ = g_WorldMapCameraRot.vz << 12;
        pSlot->pos.vx = g_WorldMapScrollTarget.vx = 0x01379000;
        pSlot->pos.vy = g_WorldMapScrollTarget.vy = 0xFFEE0000;
        pSlot->pos.vz = g_WorldMapScrollTarget.vz = 0x04B2A000;
        break;
    case 6:
        pSlot->command = 0;
        pSlot->state = 6;
        break;
    case 7:
        pSlot->state = 7;
        pSlot->command = 0;
        pSlot->work.scriptCamera.cameraHeight = 0x100000;
        g_WorldMapCameraRot.vx = -0x90;
        g_WorldMapCameraRot.vy = -0x510;
        g_WorldMapCameraRot.vz = 0;
        pSlot->dir.vx = pSlot->work.scriptCamera.targetRotX = 0xFFF70000;
        pSlot->dir.vy = pSlot->work.scriptCamera.targetRotY = g_WorldMapCameraRot.vy << 12;
        g_WorldMapCameraHeight = 0x100000;
        pSlot->dir.vz = pSlot->work.scriptCamera.targetRotZ = g_WorldMapCameraRot.vz << 12;
        pSlot->pos.vx = g_WorldMapScrollTarget.vx = 0x07529000;
        pSlot->pos.vy = g_WorldMapScrollTarget.vy = 0xFFE74000;
        pSlot->pos.vz = g_WorldMapScrollTarget.vz = 0x02A3A000;
        break;
    case 8:
        pSlot->command = 0;
        pSlot->state = 8;
        break;
    case 9:
        pSlot->state = 9;
        pSlot->command = 0;
        pSlot->work.scriptCamera.cameraHeight = 0x320000;
        g_WorldMapCameraRot.vx = -0x160;
        g_WorldMapCameraRot.vy = 0xDE0;
        g_WorldMapCameraRot.vz = 0;
        pSlot->dir.vx = pSlot->work.scriptCamera.targetRotX = 0xFFEA0000;
        pSlot->dir.vy = pSlot->work.scriptCamera.targetRotY = g_WorldMapCameraRot.vy << 12;
        g_WorldMapCameraHeight = 0x320000;
        pSlot->dir.vz = pSlot->work.scriptCamera.targetRotZ = g_WorldMapCameraRot.vz << 12;
        pSlot->pos.vx = g_WorldMapScrollTarget.vx = 0x02659000;
        pSlot->pos.vy = g_WorldMapScrollTarget.vy = 0xFFEF0000;
        pSlot->pos.vz = g_WorldMapScrollTarget.vz = 0x06D8A000;
        break;
    case 10:
        pSlot->state = 10;
        pSlot->command = 0;
        pSlot->work.scriptCamera.cameraHeight = 0x290000;
        g_WorldMapCameraRot.vx = -0x1A0;
        g_WorldMapCameraRot.vy = 0x160;
        g_WorldMapCameraRot.vz = 0;
        pSlot->dir.vx = pSlot->work.scriptCamera.targetRotX = 0xFFE60000;
        pSlot->dir.vy = pSlot->work.scriptCamera.targetRotY = g_WorldMapCameraRot.vy << 12;
        g_WorldMapCameraHeight = 0x290000;
        pSlot->dir.vz = pSlot->work.scriptCamera.targetRotZ = g_WorldMapCameraRot.vz << 12;
        pSlot->pos.vx = g_WorldMapScrollTarget.vx = 0x04BA9000;
        pSlot->pos.vy = g_WorldMapScrollTarget.vy = 0xFFD78000;
        pSlot->pos.vz = g_WorldMapScrollTarget.vz = 0x01DDA000;
        break;
    case 11:
        pSlot->command = 0;
        pSlot->state = 11;
        break;
    }
    if (g_WorldMapRotationMatrixValid == 0) {
        WorldMapBuildPathFrame(&g_WorldMapPathFrame, &g_WorldMapCameraTarget, g_WorldMapCameraHeight,
                      &g_WorldMapCameraRot);
    }
    switch (pSlot->state) {
    case 1:
        pSlot->work.scriptCamera.targetRotX = WorldMapApproachValue(pSlot->work.scriptCamera.targetRotX, 0xFFFE0000, 0x5D17);
        pSlot->work.scriptCamera.targetRotY = WorldMapApproachValue(pSlot->work.scriptCamera.targetRotY, 0x580000, 0x10000);
        break;
    case 2:
        pSlot->work.scriptCamera.targetRotX = WorldMapApproachValue(pSlot->work.scriptCamera.targetRotX, 0xFFE10000, 0xFFFF0000);
        pSlot->work.scriptCamera.targetRotY = WorldMapApproachValue(pSlot->work.scriptCamera.targetRotY, 0x01290000, 0x10000);
        pSlot->work.scriptCamera.cameraHeight = WorldMapApproachValue(pSlot->work.scriptCamera.cameraHeight, 0x490000, 0x10000);
        break;
    case 3:
        pSlot->work.scriptCamera.targetRotX = WorldMapApproachValue(pSlot->work.scriptCamera.targetRotX, 0xFFFF0000, 0x10000);
        pSlot->work.scriptCamera.targetRotY = WorldMapApproachValue(pSlot->work.scriptCamera.targetRotY, 0x01290000, 0x10000);
        pSlot->work.scriptCamera.cameraHeight = WorldMapApproachValue(pSlot->work.scriptCamera.cameraHeight, 0x2B0000, 0xFFFF0000);
        break;
    case 4:
        pSlot->last.shakeAmount = pSlot->last.shakeAmount + 0x200;
        if (pSlot->last.shakeAmount > 0x8000) {
            pSlot->last.shakeAmount = 0x8000;
            pSlot->state = 0;
        }
        break;
    case 6:
        pSlot->work.scriptCamera.targetRotY = WorldMapApproachValue(pSlot->work.scriptCamera.targetRotY, 0xF40000, 0x4000);
        break;
    case 8:
        pSlot->work.scriptCamera.targetRotX = WorldMapApproachValue(pSlot->work.scriptCamera.targetRotX, 0x50000, 0x2000);
        pSlot->work.scriptCamera.targetRotY = WorldMapApproachValue(pSlot->work.scriptCamera.targetRotY, 0x10000, 0x8000);
        break;
    case 11:
        pSlot->work.scriptCamera.targetRotX = WorldMapApproachValue(pSlot->work.scriptCamera.targetRotX, 0xFFF80000, 0x2400);
        pSlot->work.scriptCamera.targetRotY = WorldMapApproachValue(pSlot->work.scriptCamera.targetRotY, 0x2C0000, 0x2C00);
        pSlot->work.scriptCamera.cameraHeight = WorldMapApproachValue(pSlot->work.scriptCamera.cameraHeight, 0x100000, -0x3200);
        g_WorldMapScrollTarget.vx = WorldMapApproachValue(g_WorldMapScrollTarget.vx, 0x04CD9000, 0x2600);
        g_WorldMapScrollTarget.vy = WorldMapApproachValue(g_WorldMapScrollTarget.vy, 0xFFEA4000, 0x2580);
        g_WorldMapScrollTarget.vz = WorldMapApproachValue(g_WorldMapScrollTarget.vz, 0x01C8A000, -0x2A00);
        WorldMapWrapPosition(&g_WorldMapScrollTarget);
        break;
    case 0:
    default:
        break;
    }
    WorldMapApproachViewRotation(pSlot, (VECTOR *)pScratch);
    WorldMapApproachHeight(pSlot, (VECTOR *)pScratch);
    WorldMapApproachScrollTarget(pSlot, (VECTOR *)pScratch);
    shake = rand() % (pSlot->last.shakeAmount >> 12) - (pSlot->last.shakeAmount >> 13);
    *(s16 *)(pScratch + 0xA2) = shake;
    g_WorldMapPathFrame.eye.vy = g_WorldMapPathFrame.eye.vy + shake;
    g_WorldMapPathFrame.at.vy = g_WorldMapPathFrame.at.vy + *(u16 *)(pScratch + 0xA2);
    return WORLD_MAP_SLOT_STATE_UPDATE;
}

