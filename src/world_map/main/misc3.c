#include "common.h"
#include "psyq/abs.h"
#include "psyq/libetc.h"
#include "psyq/libgpu.h"
#include "system/controller.h"
#include "system/sound.h"
#include "world_map/world_map.h"
#include "system/archive.h"
#include "system/kernel.h"
#include "system/memory.h"

// system/memory.h has it return a u_int, which changes the register use of the shutdown code here

// A scroll step under this snaps the player straight onto the target instead of moving.
#define WORLD_MAP_STEP_SNAP_MAX 512

// A view rotation or camera height step under this snaps straight onto the target instead of
// moving; its steps are the /8 ones, so this is not the scroll path's limit above.
#define WORLD_MAP_VIEW_STEP_SNAP_MAX 64

// the slot target at 0x28, which the pad nudges and the 0x38 view rotation interpolates
// toward, is clamped into this range
#define WORLD_MAP_SLOT_TARGET_MIN (-0x180000)
#define WORLD_MAP_SLOT_TARGET_MAX 0x18000

// how far one frame of a held pad nudge moves that target along 0x28 (x) and 0x2C (y)
#define WORLD_MAP_SLOT_TARGET_STEP 0x8000
#define WORLD_MAP_SLOT_TARGET_STEP_Y 0x10000

// the sprite group both mode initialisers build once the map is loaded (WorldMapInitSpriteGroupSprites'
// first argument is a group index, as in misc4.c's WORLD_MAP_SPRITE_GROUP names)
#define WORLD_MAP_SPRITE_GROUP14 14

// WorldMapRunSlotScript advances the slot's s16* cursor by whatever an op handler returns, so a
// handler's return value is the length of its command in halfwords: one word, or two.
#define WORLD_MAP_SCRIPT_CMD_STEP 2
#define WORLD_MAP_SCRIPT_CMD_STEP_LONG 4

typedef s32 (*WorldMapScriptHandler)(WorldMapSlot* pSlot, s32 arg1, s16 arg2, s16 arg3);

s32 WorldMapScriptOp00End(void);
s32 WorldMapScriptOp01WaitFrames(WorldMapSlot* pSlot, s32 frames);
s32 WorldMapScriptOp02StartSlot(s32 pSlot, s32 slotIndex, s32 command);
s32 WorldMapScriptOp03SetPosition(s32 pSlot, s32 x, s32 y, s32 z);
s32 WorldMapScriptOp04SetScratchPosition(s32 pSlot, s32 x, s32 y, s32 z);
s32 WorldMapScriptOp05ActivateSpriteGroup(s32 pSlot, s32 groupIndex);
s32 WorldMapScriptOp06DeactivateSpriteGroup(s32 pSlot, s32 groupIndex);
s32 WorldMapScriptOp07ClearGroupEntries(s32 pSlot, s32 groupIndex);
s32 WorldMapScriptOp08FadeMasterVolume(s32 pSlot, s32 volume, s32 frames);
s32 WorldMapScriptOp09PlaySound(s32 pSlot, s32 soundId);
s32 WorldMapScriptOp10FadeSound(s32 pSlot, s32 soundId, s32 volume, s32 frames);
s32 WorldMapScriptOp11SetScreenFade(s32 pSlot, s32 abr, s32 fadeStep);

WorldMapScriptHandler g_WorldMapScriptOpHandlers[12] = {
    (WorldMapScriptHandler)WorldMapScriptOp00End,
    (WorldMapScriptHandler)WorldMapScriptOp01WaitFrames,
    (WorldMapScriptHandler)WorldMapScriptOp02StartSlot,
    (WorldMapScriptHandler)WorldMapScriptOp03SetPosition,
    (WorldMapScriptHandler)WorldMapScriptOp04SetScratchPosition,
    (WorldMapScriptHandler)WorldMapScriptOp05ActivateSpriteGroup,
    (WorldMapScriptHandler)WorldMapScriptOp06DeactivateSpriteGroup,
    (WorldMapScriptHandler)WorldMapScriptOp07ClearGroupEntries,
    (WorldMapScriptHandler)WorldMapScriptOp08FadeMasterVolume,
    (WorldMapScriptHandler)WorldMapScriptOp09PlaySound,
    (WorldMapScriptHandler)WorldMapScriptOp10FadeSound,
    (WorldMapScriptHandler)WorldMapScriptOp11SetScreenFade,
};

// Eight bytes moved unaligned (lwl/lwr): WorldMapInitLookAroundCamera and WorldMapUpdateLookAroundCamera
// swap the path frame's eye and at through the scratchpad with it.
typedef struct {
    /* 0x0 */ u8 bytes[8];
} WorldMapBytes8; // Size: 0x8

s32 WorldMapUpdateFrame(s32 index) {
    VECTOR *pState;

    if (g_WorldMapRotationMatrixValid == 0) {
        WorldMapBuildViewMatrixFromRotation(&g_WorldMapPathFrame);
    } else {
        WorldMapBuildViewMatrix(&g_WorldMapPathFrame);
    }
    WorldMapEmitSpriteTrailEntries();
    WorldMapDrawTrailEntries();
    WorldMapDrawGridSprites();
    WorldMapDrawSpriteSets();
    WorldMapUpdateGridOrigin(&g_WorldMapScroll);
    if (g_WorldMapGridWrapFlags != 0) {
        WorldMapBuildTileIdGrid(&g_WorldMapCameraTarget);
        WorldMapWaitForLoadSlotFree();
        WorldMapUpdateGridCells();
    }
    pState = &g_WorldMapCameraTarget;
    WorldMapClipGridCells(pState);
    WorldMapDrawTerrain(g_WorldMapRenderContext->pOt, g_WorldMapRenderContext->pTilePrims, pState);
    g_WorldMapWaveAngle = g_WorldMapWaveAngle + WORLD_MAP_GRID_ANGLE_STEP;
    WorldMapDrawSky();
    WorldMapDrawBackdrop();
    WorldMapDrawClouds();
    return WORLD_MAP_SLOT_STATE_UPDATE;
}

s32 WorldMapRunSlotScript(s32 index) {
    WorldMapSlot* pSlot = &g_WorldMapSlots[index];
    s16* pCmd;
    s32 cmd;
    s32 n = 0;
    s32 pad[2]; // unused: reproduces retail's 0x28 frame

    do {
        pCmd = pSlot->work.script.pc += n;
        cmd = *(s32*)pCmd;
        n = g_WorldMapScriptOpHandlers[cmd & 0xFFFF](pSlot, cmd >> 16, pCmd[2], pCmd[3]);
    } while (n != 0);
    return WORLD_MAP_SLOT_STATE_UPDATE;
}

s32 WorldMapScriptOp00End(void) {
    g_WorldMapLoopActive = 0;
    g_WorldMapAreaMode = WORLD_MAP_AREA_MODE_EXIT_TO_FIELD;
    return 0;
}

s32 WorldMapScriptOp01WaitFrames(WorldMapSlot* pSlot, s32 frames) {
    s16 timer = pSlot->stateTimer;

    if (timer == 0) {
        pSlot->stateTimer = frames;
        return 0;
    }
    timer--;
    pSlot->stateTimer = timer;
    return (timer < 1) << 1;
}

s32 WorldMapScriptOp02StartSlot(s32 pSlot, s32 slotIndex, s32 command) {
    WorldMapStartSlot(slotIndex, command);
    return WORLD_MAP_SCRIPT_CMD_STEP_LONG;
}

s32 WorldMapScriptOp03SetPosition(s32 pSlot, s32 x, s32 y, s32 z) {
    g_WorldMapPlayerPosition.vx = x << 12;
    g_WorldMapPlayerPosition.vy = y << 12;
    g_WorldMapPlayerPosition.vz = z << 12;
    return WORLD_MAP_SCRIPT_CMD_STEP_LONG;
}

s32 WorldMapScriptOp04SetScratchPosition(s32 pSlot, s32 x, s32 y, s32 z) {
    *(u16*)0x1F8000A0 = x;
    *(u16*)0x1F8000A2 = y;
    *(u16*)0x1F8000A4 = z;
    return WORLD_MAP_SCRIPT_CMD_STEP_LONG;
}

s32 WorldMapScriptOp05ActivateSpriteGroup(s32 pSlot, s32 groupIndex) {
    WorldMapInitSpriteGroupSprites(groupIndex, (void*)0x1F8000A0, 0);
    return WORLD_MAP_SCRIPT_CMD_STEP;
}

s32 WorldMapScriptOp06DeactivateSpriteGroup(s32 pSlot, s32 groupIndex) {
    WorldMapDeactivateSpriteGroup(groupIndex);
    return WORLD_MAP_SCRIPT_CMD_STEP;
}

s32 WorldMapScriptOp07ClearGroupEntries(s32 pSlot, s32 groupIndex) {
    WorldMapExpireGroupTrailEntries(groupIndex);
    return WORLD_MAP_SCRIPT_CMD_STEP;
}

s32 WorldMapScriptOp08FadeMasterVolume(s32 pSlot, s32 volume, s32 frames) {
    SoundSetAudioManagerVolumeWithFade(g_SoundAudioManager, volume, frames);
    return WORLD_MAP_SCRIPT_CMD_STEP_LONG;
}

s32 WorldMapScriptOp09PlaySound(s32 pSlot, s32 soundId) {
    SoundPlaySoundEffectOnFreePair((g_MenuSedsFile->sedId << 16) | soundId);
    return WORLD_MAP_SCRIPT_CMD_STEP;
}

s32 WorldMapScriptOp10FadeSound(s32 pSlot, s32 soundId, s32 volume, s32 frames) {
    SoundFadeElementVolumeById((g_MenuSedsFile->sedId << 16) | soundId, volume, frames);
    return WORLD_MAP_SCRIPT_CMD_STEP_LONG;
}

s32 WorldMapScriptOp11SetScreenFade(s32 pSlot, s32 abr, s32 fadeStep) {
    g_WorldMapTpageAbr = abr;
    g_WorldMapFadeStep = fadeStep;
    return WORLD_MAP_SCRIPT_CMD_STEP_LONG;
}

void WorldMapApproachViewRotation(WorldMapSlot* pPlayer, VECTOR* pDelta) {
    s16 rotX;
    s16 rotY;
    s16 rotZ;

    if ((pPlayer->dir.vx != pPlayer->work.scriptCamera.targetRotX) | (pPlayer->dir.vy != pPlayer->work.scriptCamera.targetRotY) |
        (pPlayer->dir.vz != pPlayer->work.scriptCamera.targetRotZ)) {
        pDelta[0].vx = pPlayer->work.scriptCamera.targetRotX - pPlayer->dir.vx;
        pDelta[0].vy = pPlayer->work.scriptCamera.targetRotY - pPlayer->dir.vy;
        pDelta[0].vz = pPlayer->work.scriptCamera.targetRotZ - pPlayer->dir.vz;
        WorldMapWrapDelta(pDelta);
        pDelta[1].vx = pDelta[0].vx >> 3;
        pDelta[1].vy = pDelta[0].vy >> 3;
        pDelta[1].vz = pDelta[0].vz >> 3;
        if (abs(pDelta[1].vx) < WORLD_MAP_VIEW_STEP_SNAP_MAX) {
            pPlayer->dir.vx = pPlayer->work.scriptCamera.targetRotX;
        } else {
            pPlayer->dir.vx += pDelta[1].vx;
        }
        if (abs(pDelta[1].vy) < WORLD_MAP_VIEW_STEP_SNAP_MAX) {
            pPlayer->dir.vy = pPlayer->work.scriptCamera.targetRotY;
        } else {
            pPlayer->dir.vy += pDelta[1].vy;
        }
        if (abs(pDelta[1].vz) < WORLD_MAP_VIEW_STEP_SNAP_MAX) {
            pPlayer->dir.vz = pPlayer->work.scriptCamera.targetRotZ;
        } else {
            pPlayer->dir.vz += pDelta[1].vz;
        }
    }
    g_WorldMapCameraRot.vx = pPlayer->dir.vx >> 12;
    g_WorldMapCameraRot.vy = pPlayer->dir.vy >> 12;
    g_WorldMapCameraRot.vz = pPlayer->dir.vz >> 12;

}

void WorldMapApproachHeight(WorldMapSlot* pPlayer, VECTOR* pDelta) {
    s32 cur = pPlayer->work.scriptCamera.cameraHeight;
    s32 idx;

    if (cur != g_WorldMapCameraHeight) {
        idx = (cur - g_WorldMapCameraHeight) >> 3;
        if (abs(idx) < WORLD_MAP_VIEW_STEP_SNAP_MAX) {
            g_WorldMapCameraHeight = cur;
        } else {
            g_WorldMapCameraHeight = g_WorldMapCameraHeight + idx;
        }
    }
}
void WorldMapApproachScrollTarget(WorldMapSlot* pPlayer, VECTOR* pDelta) {
    if ((pPlayer->pos.vx != g_WorldMapScrollTarget.vx) | (pPlayer->pos.vy != g_WorldMapScrollTarget.vy) |
        (pPlayer->pos.vz != g_WorldMapScrollTarget.vz)) {
        pDelta[0].vx = g_WorldMapScrollTarget.vx - pPlayer->pos.vx;
        pDelta[0].vy = g_WorldMapScrollTarget.vy - pPlayer->pos.vy;
        pDelta[0].vz = g_WorldMapScrollTarget.vz - pPlayer->pos.vz;
        WorldMapWrapDelta(pDelta);
        pDelta[1].vx = pDelta[0].vx >> 3;
        pDelta[1].vy = pDelta[0].vy >> 3;
        pDelta[1].vz = pDelta[0].vz >> 3;
        if (abs(pDelta[1].vx) < WORLD_MAP_STEP_SNAP_MAX) {
            g_WorldMapScroll.vx += pDelta[0].vx;
            pPlayer->pos.vx = g_WorldMapScrollTarget.vx;
        } else {
            g_WorldMapScroll.vx += pDelta[1].vx;
            pPlayer->pos.vx += pDelta[1].vx;
        }
        if (abs(pDelta[1].vy) < WORLD_MAP_STEP_SNAP_MAX) {
            pPlayer->pos.vy = g_WorldMapScrollTarget.vy;
        } else {
            pPlayer->pos.vy += pDelta[1].vy;
        }
        if (abs(pDelta[1].vz) < WORLD_MAP_STEP_SNAP_MAX) {
            g_WorldMapScroll.vz += pDelta[0].vz;
            pPlayer->pos.vz = g_WorldMapScrollTarget.vz;
        } else {
            g_WorldMapScroll.vz += pDelta[1].vz;
            pPlayer->pos.vz += pDelta[1].vz;
        }
    }
    g_WorldMapCameraTarget = pPlayer->pos;
}
s32 WorldMapApproachValue(s32 current, s32 target, s32 step) {
    if (current == target) {
        return current;
    }
    if (abs(target - current) < abs(step)) {
        current = target;
    } else {
        current += step;
    }
    return current;
}
extern s32 WorldMapInitLookAroundCamera(s32 arg0);
extern s32 WorldMapUpdateLookAroundCamera(s32 arg0);

void WorldMapInitializeModeWithLookAround(void) {
    RECT rect;

    WorldMapInitGfxEnv();
    rect.x = 0;
    rect.y = 0;
    rect.w = WORLD_MAP_SCREEN_WIDTH;
    rect.h = WORLD_MAP_SCREEN_HEIGHT;
    MoveImage(&rect, WORLD_MAP_SCREEN_VRAM_X, WORLD_MAP_SCREEN_VRAM_Y);
    DrawSync(0);
    WorldMapDrawFadeFrames(WORLD_MAP_INIT_FADE_FRAMES, 0, WORLD_MAP_INIT_FADE_COLOR_STEP,
                           WORLD_MAP_TPAGE_ABR_HALF_FRONT);
    while (ArchiveDataSync() >= WORLD_MAP_ARCHIVE_PENDING_BUSY) {
    }
    WorldMapDecompressMapTables();
    WorldMapAllocSlotPool();
    g_WorldMapModeMatrix = g_WorldMapIdentityMatrix;
    g_WorldMapTpageAbr = WORLD_MAP_TPAGE_ABR_HALF_FRONT;
    g_WorldMapFadeStep = 4;
    g_WorldMapMode4EntryTriggered = 0;
    g_WorldMapRotationMatrixValid = 0;
    g_WorldMapMoveCloudsCallback = WorldMapMoveClouds;
    WorldMapComputeClipPlaneVectors();
    ArchiveCdDataSync(0);
    g_WorldMapPlayerPosition.vx = 0x7702000;
    g_WorldMapPlayerPosition.vy = 0xFFD00000;
    g_WorldMapPlayerPosition.vz = 0x27C0000;
    WorldMapInitSpriteSets();
    WorldMapLoadTextureClut();
    WorldMapLoadClutAndTpageIds();
    WorldMapInitBackdropPrims();
    WorldMapRelocateMapEntryOffsets();
    WorldMapAllocCloudBuffers();
    WorldMapInitTileAnimEntries();
    WorldMapInitFrameAnimEntries();
    WorldMapSetupSkyPrims();
    WorldMapInitSpriteGroupTables();
    ArchiveSetIndex(ARCHIVE_DIR_WORLD_MAP, 0);
    WorldMapSetGridPosition(&g_WorldMapPlayerPosition);
    do {
        WorldMapUpdateLoadQueue();
        VSync(0);
    } while (WorldMapGetQueuedLoadCount() > 0);
    WorldMapAddSlot(WorldMapModeInitFadeRect, WorldMapUpdateScreenFade);
    WorldMapAddSlot(WorldMapInitLookAroundCamera, WorldMapUpdateLookAroundCamera);
    WorldMapAddSlot(WorldMapInitSlotAngleStep8, WorldMapUpdateSlotRotationMatrices);
    WorldMapAddSlot(WorldMapModeInitNop, WorldMapUpdateRoamingFrame);
    WorldMapInitTilePrimBuffers();
    WorldMapInitPrimTemplateBuffers();
    WorldMapAllocCloudPrimBuffers();
    WorldMapAllocSpritePrimBuffers();
    WorldMapInitEncounterTimers();
    WorldMapInitSpriteGroupSprites(WORLD_MAP_SPRITE_GROUP14, NULL, 0);
}

s32 WorldMapExitToMap11(void) {
    u16 v;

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
    v = *(u16*)&g_WorldMapCameraRot.vy;
    g_GameState.mapNum = 0x11;
    g_GameState.nextMapFlags = 7;
    g_WorldMapExitFlag = 1;
    g_GameState.entryAngle = v;
    return 1;
}
s32 WorldMapInitLookAroundCamera(s32 slotIndex) {
    WorldMapSlot *pPlayer = &g_WorldMapSlots[slotIndex];

    g_WorldMapCameraRot.vx = -0x80;
    g_WorldMapCameraRot.vy = 0x200;
    g_WorldMapCameraHeight = 0x400000;
    g_WorldMapCameraRot.vz = 0;
    pPlayer->pos.vx = -0x80000;
    g_WorldMapScreenCenterY = WORLD_MAP_SCREEN_CENTER_Y;
    pPlayer->pos.vy = g_WorldMapCameraRot.vy << 12;
    pPlayer->dir = pPlayer->pos;
    g_WorldMapRotationMatrixValid = 0;
    g_WorldMapCameraTarget.vx = g_WorldMapPlayerPosition.vx;
    g_WorldMapCameraTarget.vy = g_WorldMapPlayerPosition.vy;
    g_WorldMapCameraTarget.vz = g_WorldMapPlayerPosition.vz;
    WorldMapBuildPathFrame(&g_WorldMapPathFrame, &g_WorldMapCameraTarget, g_WorldMapCameraHeight, &g_WorldMapCameraRot);
    *(WorldMapBytes8 *)0x1F8000A0 = *(WorldMapBytes8 *)&g_WorldMapPathFrame.eye;
    *(WorldMapBytes8 *)&g_WorldMapPathFrame.eye = *(WorldMapBytes8 *)&g_WorldMapPathFrame.at;
    *(WorldMapBytes8 *)&g_WorldMapPathFrame.at = *(WorldMapBytes8 *)0x1F8000A0;
    return WORLD_MAP_SLOT_STATE_UPDATE;
}

s32 WorldMapUpdateLookAroundCamera(s32 slotIndex) {
    u8* pScratch = (u8*)0x1F800000;
    WorldMapSlot* pSlot = &g_WorldMapSlots[slotIndex];
    WorldMapBytes8* pName;
    s32* pTarget;
    s32 nPos;

    if (g_WorldMapPad1NewlyPressed & CTRL_BTN_CROSS) {
        g_WorldMapLoopActive = 0;
        g_WorldMapAreaMode = WORLD_MAP_AREA_MODE_EXIT_TO_FIELD;
    }
    if (g_WorldMapPad1Held & CTRL_BTN_UP) {
        pSlot->pos.vx += WORLD_MAP_SLOT_TARGET_STEP;
    }
    if (g_WorldMapPad1Held & CTRL_BTN_DOWN) {
        pSlot->pos.vx += -WORLD_MAP_SLOT_TARGET_STEP;
    }
    nPos = pSlot->pos.vx;
    if (nPos < WORLD_MAP_SLOT_TARGET_MIN) {
        pSlot->pos.vx = WORLD_MAP_SLOT_TARGET_MIN;
    } else if (nPos > WORLD_MAP_SLOT_TARGET_MAX) {
        pSlot->pos.vx = WORLD_MAP_SLOT_TARGET_MAX;
    }
    if (g_WorldMapPad1Held & (CTRL_BTN_LEFT | CTRL_BTN_L1)) {
        pSlot->pos.vy += -WORLD_MAP_SLOT_TARGET_STEP_Y;
    }
    if (g_WorldMapPad1Held & (CTRL_BTN_RIGHT | CTRL_BTN_R1)) {
        pSlot->pos.vy += WORLD_MAP_SLOT_TARGET_STEP_Y;
    }
    if ((pSlot->dir.vx != pSlot->pos.vx) |
        (pSlot->dir.vy != pSlot->pos.vy)) {
        *(s32*)pScratch = pSlot->pos.vx - pSlot->dir.vx;
        *(s32*)(pScratch + 4) = pSlot->pos.vy - pSlot->dir.vy;
        pSlot->dir.vx += *(s32*)pScratch >> 3;
        pSlot->dir.vy += *(s32*)(pScratch + 4) >> 3;
    }
    pName = (WorldMapBytes8*)&g_WorldMapPathFrame;
    pTarget = &g_WorldMapCameraTarget;
    g_WorldMapCameraRot.vx = pSlot->dir.vx >> 12;
    g_WorldMapCameraRot.vy = pSlot->dir.vy >> 12;
    WorldMapBuildPathFrame(pName, pTarget, g_WorldMapCameraHeight, &g_WorldMapCameraRot);
    *(WorldMapBytes8*)(pScratch + 0xA0) = *pName;
    *pName = *(WorldMapBytes8*)&g_WorldMapPathFrame.at;
    *(WorldMapBytes8*)&g_WorldMapPathFrame.at = *(WorldMapBytes8*)(pScratch + 0xA0);
    g_WorldMapCameraRot.vy = (g_WorldMapCameraRot.vy + WORLD_MAP_ANGLE_HALF_TURN) & WORLD_MAP_ANGLE_MASK;
    SetGeomScreen(g_WorldMapProjectionDistance);
    return WORLD_MAP_SLOT_STATE_UPDATE;
}

s32 WorldMapSlotEnterNop(s32 index) {
    return 1;
}

s32 WorldMapUpdateFrameWithoutParticles(s32 index) {
    VECTOR *pState;

    if (g_WorldMapRotationMatrixValid == 0) {
        WorldMapBuildViewMatrixFromRotation(&g_WorldMapPathFrame);
    } else {
        WorldMapBuildViewMatrix(&g_WorldMapPathFrame);
    }
    WorldMapDrawGridSprites();
    WorldMapDrawSpriteSets();
    WorldMapUpdateGridOrigin(&g_WorldMapScroll);
    if (g_WorldMapGridWrapFlags != 0) {
        WorldMapBuildTileIdGrid(&g_WorldMapCameraTarget);
        WorldMapWaitForLoadSlotFree();
        WorldMapUpdateGridCells();
    }
    pState = &g_WorldMapCameraTarget;
    WorldMapClipGridCells(pState);
    WorldMapDrawTerrain(g_WorldMapRenderContext->pOt, g_WorldMapRenderContext->pTilePrims, pState);
    g_WorldMapWaveAngle = g_WorldMapWaveAngle + WORLD_MAP_GRID_ANGLE_STEP;
    WorldMapDrawSky();
    WorldMapDrawBackdrop();
    WorldMapDrawClouds();
    return 1;
}
void WorldMapInitializeModeWithCameraFlight(void) {
    RECT rect;

    WorldMapInitGfxEnv();
    rect.x = 0;
    rect.y = 0;
    rect.w = WORLD_MAP_SCREEN_WIDTH;
    rect.h = WORLD_MAP_SCREEN_HEIGHT;
    MoveImage(&rect, WORLD_MAP_SCREEN_VRAM_X, WORLD_MAP_SCREEN_VRAM_Y);
    DrawSync(0);
    WorldMapDrawFadeFrames(WORLD_MAP_INIT_FADE_FRAMES, 0, WORLD_MAP_INIT_FADE_COLOR_STEP,
                           WORLD_MAP_TPAGE_ABR_FULL);
    while (ArchiveDataSync() >= WORLD_MAP_ARCHIVE_PENDING_BUSY) {
    }
    WorldMapDecompressMapData();
    WorldMapAllocSlotPool();
    g_WorldMapModeMatrix = g_WorldMapIdentityMatrix;
    g_WorldMapTpageAbr = WORLD_MAP_TPAGE_ABR_FULL;
    g_WorldMapFadeStep = 4;
    g_WorldMapMode4EntryTriggered = 0;
    g_WorldMapRotationMatrixValid = 0;
    g_WorldMapMoveCloudsCallback = WorldMapMoveClouds;
    WorldMapComputeClipPlaneVectors();
    ArchiveCdDataSync(0);
    WorldMapLoadSedsBank();
    g_WorldMapPlayerPosition.vx = 0x2000000;
    g_WorldMapPlayerPosition.vy = 0xFFE00000;
    g_WorldMapPlayerPosition.vz = 0x2000000;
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
    WorldMapAddSlot(WorldMapInitCameraPathFlight, WorldMapUpdateCameraPathFlight);
    WorldMapAddSlot(WorldMapInitActorAtScrollPosition, WorldMapUpdateActorScrollAndGroupRotations);
    WorldMapAddSlot(WorldMapEnterNop, WorldMapUpdateFrameWithoutGridSprites);
    WorldMapInitTilePrimBuffers();
    WorldMapInitPrimTemplateBuffers();
    WorldMapAllocCloudPrimBuffers();
}
