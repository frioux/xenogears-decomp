#include "common.h"
#include "psyq/libetc.h"
#include "psyq/libgpu.h"
#include "system/controller.h"
#include "system/sound.h"
#include "world_map/world_map.h"

// the map display buffer copied into VRAM when a mode initialises, and the VRAM
// position it is copied to (same defines as misc4.c)
#define WORLD_MAP_SCREEN_WIDTH 320
#define WORLD_MAP_SCREEN_HEIGHT 216
#define WORLD_MAP_SCREEN_VRAM_X 0x2C0
#define WORLD_MAP_SCREEN_VRAM_Y 0x100

// the fade the mode initialisers play before the map is drawn: this many frames of
// WorldMapDrawFadeFrames, lifting the shade by WORLD_MAP_INIT_FADE_COLOR_STEP each frame
// (same defines as misc6.c)
#define WORLD_MAP_INIT_FADE_FRAMES 64
#define WORLD_MAP_INIT_FADE_COLOR_STEP 4

// the archive directory this overlay's files are read through (same define as misc4.c)
#define WORLD_MAP_ARCHIVE_DIRECTORY_INDEX 0x24

// ArchiveDataSync reports the reads still queued (libarchive.c); both mode initialisers spin
// while at least this many are pending.
#define WORLD_MAP_ARCHIVE_PENDING_BUSY 3

// the grid angle advances by this step every rendered frame (same define as misc1.c)
#define WORLD_MAP_GRID_ANGLE_STEP 64

// an angle is a 4096-step turn counter, wrapped back into it (same define as misc13.c)
#define WORLD_MAP_ANGLE_MASK 0xFFF

// half of the 4096-step turn, added to a view rotation to flip its facing
#define WORLD_MAP_ANGLE_HALF_TURN 0x800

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

// The ambient rate the map is drawn with, from libgpu.h's abr table: WorldMapInitializeMode's
// fade halves the front colour and WorldMapInitializeModeWithSound's draws it whole. It reaches
// the tpage twice, as the fade's own abr and as the value left in g_WorldMapTpageAbr.
#define WORLD_MAP_TPAGE_ABR_HALF_FRONT 2
#define WORLD_MAP_TPAGE_ABR_FULL 1

// the sprite group both mode initialisers build once the map is loaded (WorldMapInitSpriteGroupSprites'
// first argument is a group index, as in misc4.c's WORLD_MAP_SPRITE_GROUP names)
#define WORLD_MAP_SPRITE_GROUP14 14

// WorldMapRunSlotScript advances the slot's s16* cursor by whatever an op handler returns, so a
// handler's return value is the length of its command in halfwords: one word, or two.
#define WORLD_MAP_SCRIPT_CMD_STEP 2
#define WORLD_MAP_SCRIPT_CMD_STEP_LONG 4

// One slot of the pool g_WorldMapSlots (stride 0x80), partial view: only the script
// cursor and the wait countdown are used here. The cursor is halfword
// addressed; 0x50 of a slot is a pointer to the current command word.
typedef struct {
    /* 0x00 */ u8 pad0[0x22];
    /* 0x22 */ s16 waitFrames;
    /* 0x24 */ u8 pad24[0x2C];
    /* 0x50 */ s16* pc;
    /* 0x54 */ u8 pad54[0x2C];
} WorldMapScriptSlot; // Size: 0x80

// The world map frame render context g_WorldMapRenderContext points at: the two ordering
// table heads it fills each frame.
typedef struct {
    /* 0x00 */ u8 pad0[0x70];
    /* 0x70 */ u_long* pOt[2];
} WorldMapRenderContext; // partial view

extern s32 g_WorldMapLoopActive;
extern s32 g_WorldMapAreaMode;
extern s32 g_WorldMapTpageAbr;
extern s32 g_WorldMapFadeStep;

extern void WorldMapDeactivateSpriteGroup(s32 arg0);
extern void WorldMapExpireGroupTrailEntries(s32 arg0);
extern void WorldMapStartSlot(s32 arg0, s32 arg1);
extern s32* g_SoundAudioManager;

extern void SoundSetAudioManagerVolumeWithFade(s32* pManager);
extern void WorldMapInitSpriteGroupSprites(s32 arg0, void* arg1, s32 arg2);
extern void SoundPlaySoundEffectOnFreePair(s32 arg0);
extern void SoundFadeElementVolumeById(s32 arg0, s32 arg1, s32 arg2);

extern s32 g_WorldMapCameraHeight;
extern SoundFile* g_MenuSedsFile;

extern WorldMapScriptSlot* g_WorldMapSlots;
extern s32 g_WorldMapRotationMatrixValid;
extern s16 g_WorldMapGridWrapFlags;
extern WorldMapRenderContext* g_WorldMapRenderContext;
extern s32 g_WorldMapWaveAngle;
extern s32 g_WorldMapWorkBuffer1;
extern s32 g_WorldMapWorkBuffer2;
extern s32 g_WorldMapTilePrimBuffer;
extern s32 g_WorldMapTilePrimBufferCopy;
extern s32 g_WorldMapDecompressedMapData;
extern s16 g_NextMapId;
extern s16 g_NextMapRotationY;
extern s16 g_NextMapFlags;
extern s32 g_WorldMapExitFlag;

extern void WorldMapDrawTerrain(u_long* pOt0, u_long* pOt1, s32* pState);

extern void WorldMapBuildRotationMatrix(s32* p);
extern void WorldMapBuildViewMatrix(s32* p);
extern void WorldMapEmitSpriteTrailEntries(void);
extern void WorldMapDrawTrailEntries(void);
extern void WorldMapDrawGridTiles(void);
extern void WorldMapDrawSpriteSets(void);
extern void WorldMapUpdateGridOrigin(s32* p);
extern void WorldMapBuildTileIdGrid(s32* p);
extern void WorldMapWaitForLoadSlotFree(void);
extern void WorldMapUpdateGridCells(void);
extern void WorldMapClipGridCells(s32* p);
extern void WorldMapDrawSky(void);
extern void WorldMapDrawBackdrop(void);
extern void func_80086798(void);
extern void WorldMapFreeSpriteSets(void);
extern void WorldMapFreeSpritePrimBuffers(void);
extern void WorldMapFreeCloudBuffers(void);
extern void WorldMapFreeCloudPrimBuffers(void);
extern void WorldMapFreeTileAnimEntries(void);
extern void WorldMapFreeFrameAnimEntries(void);
extern void WorldMapFreeSpriteGroupTable(void);
extern void WorldMapFreePrimTemplateBuffers(void);
extern void WorldMapFreeGridImages(void);
extern void WorldMapFreeSlotPool(void);
extern void HeapFree(void* pMem);

typedef s32 (*WorldMapScriptHandler)(WorldMapScriptSlot* pSlot, s32 arg1, s16 arg2, s16 arg3);
extern WorldMapScriptHandler g_WorldMapScriptOpHandlers[];

// World map player (stride 0x80), the scroll and height fields
// WorldMapApproachViewRotation, WorldMapApproachScrollTarget and WorldMapApproachHeight touch. Same layout
// as misc12.c's local WorldMapPlayer.
typedef struct {
    /* 0x00 */ u8 pad0[0x28];
    /* 0x28 */ s32 x; // world scroll position
    /* 0x2C */ s32 y;
    /* 0x30 */ s32 z;
    /* 0x34 */ s32 w; // fourth word of the x/y/z quad, copied whole with it
    /* 0x38 */ s32 rotX; // 12.12 fixed point: >> 12 is the angle in 0..0xFFF
    /* 0x3C */ s32 rotY;
    /* 0x40 */ s32 rotZ;
    /* 0x44 */ u8 pad44[0xC];
    /* 0x50 */ s32 targetRotX; // where rotX/Y/Z interpolate to
    /* 0x54 */ s32 targetRotY;
    /* 0x58 */ s32 targetRotZ;
    /* 0x5C */ s32 cameraHeight; // g_WorldMapCameraHeight interpolates to this
    /* 0x60 */ u8 pad60[0x20];
} WorldMapPlayer; // Size: 0x80, the stride of g_WorldMapSlots

// Four-word position record; misc12.c copies the same bytes through a Quad.
typedef struct {
    /* 0x0 */ s32 x;
    /* 0x4 */ s32 y;
    /* 0x8 */ s32 z;
    /* 0xC */ s32 w;
} WorldMapPos4; // Size: 0x10

// Scroll delta buffer: the wrapped xyz offset at 0x00 and its 1/8 step at 0x10.
typedef struct {
    /* 0x00 */ s32 x;
    /* 0x04 */ s32 y;
    /* 0x08 */ s32 z;
    /* 0x0C */ s32 pad0C;
    /* 0x10 */ s32 stepX;
    /* 0x14 */ s32 stepY;
    /* 0x18 */ s32 stepZ;
} WorldMapScrollDelta; // Size: 0x1C

// Eight bytes moved unaligned (lwl/lwr): WorldMapInitLookAroundCamera and WorldMapUpdateLookAroundCamera
// swap the path frame's eye and at through the scratchpad with it.
typedef struct {
    /* 0x0 */ u8 bytes[8];
} WorldMapBytes8; // Size: 0x8


extern void WorldMapWrapDelta(WorldMapScrollDelta* pDelta);
extern void WorldMapBuildPathFrame(s16* pOut, s32* pSrc, s32 nHeight, u16* pAngles);
extern s32 g_WorldMapScreenCenterY;

s32 WorldMapUpdateFrame(void) {
    s32* pState;

    if (g_WorldMapRotationMatrixValid == 0) {
        WorldMapBuildRotationMatrix(&g_WorldMapPathFrame);
    } else {
        WorldMapBuildViewMatrix(&g_WorldMapPathFrame);
    }
    WorldMapEmitSpriteTrailEntries();
    WorldMapDrawTrailEntries();
    WorldMapDrawGridTiles();
    WorldMapDrawSpriteSets();
    WorldMapUpdateGridOrigin(&g_WorldMapScroll);
    if (g_WorldMapGridWrapFlags != 0) {
        WorldMapBuildTileIdGrid(&g_WorldMapCameraTarget);
        WorldMapWaitForLoadSlotFree();
        WorldMapUpdateGridCells();
    }
    pState = &g_WorldMapCameraTarget;
    WorldMapClipGridCells(pState);
    WorldMapDrawTerrain(g_WorldMapRenderContext->pOt[0], g_WorldMapRenderContext->pOt[1], pState);
    g_WorldMapWaveAngle = g_WorldMapWaveAngle + WORLD_MAP_GRID_ANGLE_STEP;
    WorldMapDrawSky();
    WorldMapDrawBackdrop();
    func_80086798();
    return 1;
}

s32 WorldMapRunSlotScript(s32 index) {
    WorldMapScriptSlot* pSlot = &g_WorldMapSlots[index];
    s16* pCmd;
    s32 cmd;
    s32 n = 0;
    s32 pad[2]; // unused: reproduces retail's 0x28 frame

    do {
        pCmd = pSlot->pc += n;
        cmd = *(s32*)pCmd;
        n = g_WorldMapScriptOpHandlers[cmd & 0xFFFF](pSlot, cmd >> 16, pCmd[2], pCmd[3]);
    } while (n != 0);
    return 1;
}

s32 WorldMapScriptOp00End(void) {
    g_WorldMapLoopActive = 0;
    g_WorldMapAreaMode = 0;
    return 0;
}

s32 WorldMapScriptOp01WaitFrames(WorldMapScriptSlot* pSlot, s32 frames) {
    s16 timer = pSlot->waitFrames;

    if (timer == 0) {
        pSlot->waitFrames = frames;
        return 0;
    }
    timer--;
    pSlot->waitFrames = timer;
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

s32 WorldMapScriptOp08FadeMasterVolume(void) {
    SoundSetAudioManagerVolumeWithFade(g_SoundAudioManager);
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

s32 WorldMapScriptOp11SetDrawMode(s32 pSlot, s32 abr, s32 fadeStep) {
    g_WorldMapTpageAbr = abr;
    g_WorldMapFadeStep = fadeStep;
    return WORLD_MAP_SCRIPT_CMD_STEP_LONG;
}

void WorldMapApproachViewRotation(WorldMapPlayer* pPlayer, WorldMapScrollDelta* pDelta) {
    s16 rotX;
    s16 rotY;
    s16 rotZ;

    if ((pPlayer->rotX != pPlayer->targetRotX) | (pPlayer->rotY != pPlayer->targetRotY) |
        (pPlayer->rotZ != pPlayer->targetRotZ)) {
        pDelta->x = pPlayer->targetRotX - pPlayer->rotX;
        pDelta->y = pPlayer->targetRotY - pPlayer->rotY;
        pDelta->z = pPlayer->targetRotZ - pPlayer->rotZ;
        WorldMapWrapDelta(pDelta);
        pDelta->stepX = pDelta->x >> 3;
        pDelta->stepY = pDelta->y >> 3;
        pDelta->stepZ = pDelta->z >> 3;
        if ((pDelta->stepX < 0 ? -pDelta->stepX : pDelta->stepX) < WORLD_MAP_VIEW_STEP_SNAP_MAX) {
            pPlayer->rotX = pPlayer->targetRotX;
        } else {
            pPlayer->rotX += pDelta->stepX;
        }
        if ((pDelta->stepY < 0 ? -pDelta->stepY : pDelta->stepY) < WORLD_MAP_VIEW_STEP_SNAP_MAX) {
            pPlayer->rotY = pPlayer->targetRotY;
        } else {
            pPlayer->rotY += pDelta->stepY;
        }
        if ((pDelta->stepZ < 0 ? -pDelta->stepZ : pDelta->stepZ) < WORLD_MAP_VIEW_STEP_SNAP_MAX) {
            pPlayer->rotZ = pPlayer->targetRotZ;
        } else {
            pPlayer->rotZ += pDelta->stepZ;
        }
    }
    g_WorldMapCameraRot->vx = pPlayer->rotX >> 12;
    g_WorldMapCameraRot->vy = pPlayer->rotY >> 12;
    g_WorldMapCameraRot->vz = pPlayer->rotZ >> 12;

}


void WorldMapApproachHeight(WorldMapPlayer* pPlayer) {
    s32 cur = pPlayer->cameraHeight;
    s32 idx;

    if (cur != g_WorldMapCameraHeight) {
        idx = (cur - g_WorldMapCameraHeight) >> 3;
        if ((idx < 0 ? -idx : idx) < WORLD_MAP_VIEW_STEP_SNAP_MAX) {
            g_WorldMapCameraHeight = cur;
        } else {
            g_WorldMapCameraHeight = g_WorldMapCameraHeight + idx;
        }
    }
}
void WorldMapApproachScrollTarget(WorldMapPlayer* pPlayer, WorldMapScrollDelta* pDelta) {
    if ((pPlayer->x != g_WorldMapScrollTarget.vx) | (pPlayer->y != g_WorldMapScrollTarget.vy) |
        (pPlayer->z != g_WorldMapScrollTarget.vz)) {
        pDelta->x = g_WorldMapScrollTarget.vx - pPlayer->x;
        pDelta->y = g_WorldMapScrollTarget.vy - pPlayer->y;
        pDelta->z = g_WorldMapScrollTarget.vz - pPlayer->z;
        WorldMapWrapDelta(pDelta);
        pDelta->stepX = pDelta->x >> 3;
        pDelta->stepY = pDelta->y >> 3;
        pDelta->stepZ = pDelta->z >> 3;
        if ((pDelta->stepX < 0 ? -pDelta->stepX : pDelta->stepX) < WORLD_MAP_STEP_SNAP_MAX) {
            g_WorldMapScroll.vx += pDelta->x;
            pPlayer->x = g_WorldMapScrollTarget.vx;
        } else {
            g_WorldMapScroll.vx += pDelta->stepX;
            pPlayer->x += pDelta->stepX;
        }
        if ((pDelta->stepY < 0 ? -pDelta->stepY : pDelta->stepY) < WORLD_MAP_STEP_SNAP_MAX) {
            pPlayer->y = g_WorldMapScrollTarget.vy;
        } else {
            pPlayer->y += pDelta->stepY;
        }
        if ((pDelta->stepZ < 0 ? -pDelta->stepZ : pDelta->stepZ) < WORLD_MAP_STEP_SNAP_MAX) {
            g_WorldMapScroll.vz += pDelta->z;
            pPlayer->z = g_WorldMapScrollTarget.vz;
        } else {
            g_WorldMapScroll.vz += pDelta->stepZ;
            pPlayer->z += pDelta->stepZ;
        }
    }
    g_WorldMapCameraTarget = *(VECTOR *)&pPlayer->x;
}
s32 WorldMapApproachValue(s32 current, s32 target, s32 step) {
    s32 delta;
    s32 limit;

    if (current == target) {
        return current;
    }
    delta = target - current;
    if (delta < 0) {
        delta = -delta;
    }
    limit = step;
    if (limit < 0) {
        // shortcut: the no-op redefinitions keep cse from negating the parameter
        // (negu v1,a2) instead of the copy; without them this is 99.67%
        step++;
        step--;
        limit = -limit;
    }
    if (delta < limit) {
        current = target;
    } else {
        current += step;
    }
    return current;
}
extern MATRIX g_WorldMapIdentityMatrix;
extern MATRIX g_WorldMapModeMatrix;
extern s32 g_WorldMapMode4EntryTriggered;
extern void (*g_WorldMapWrapPositionsCallback)(void);
extern void WorldMapMoveClouds(void);
extern void WorldMapInitGfxEnv(void);
extern void WorldMapDrawFadeFrames(s32 arg0, s32 arg1, s32 arg2, s32 arg3);
extern s32 ArchiveDataSync(void);
extern void WorldMapDecompressMapData(void);
extern void WorldMapDecompressMapTables(void);
extern void WorldMapAllocSlotPool(void);
extern void WorldMapComputeClipPlaneVectors(void);
extern s32 ArchiveCdDataSync(s32 arg0);
extern void WorldMapLoadSedsBank(void);
extern void WorldMapLoadTextureClut(void);
extern void WorldMapInitSpriteSets(void);
extern void WorldMapLoadClutAndTpageIds(void);
extern void WorldMapInitBackdropPrims(void);
extern void WorldMapRelocateMapEntryOffsets(void);
extern void WorldMapAllocSpritePrimBuffers(void);
extern void WorldMapAllocCloudBuffers(void);
extern void WorldMapInitTileAnimEntries(void);
extern void WorldMapInitFrameAnimEntries(void);
extern void WorldMapSetupSkyPrims(void);
extern void WorldMapInitSpriteGroupTables(void);
extern void SoundAddSedsEntry(void* pSeds);
extern s32 ArchiveSetIndex(s32 arg0, s32 arg1);
extern void WorldMapAddSlot(void* p0, void* p1);
extern void WorldMapInitTilePrimBuffers(void);
extern void WorldMapInitPrimTemplateBuffers(void);
extern void WorldMapAllocCloudPrimBuffers(void);
extern void WorldMapInitEncounterTimers(void);
extern void WorldMapModeInitFadeRect(void);
extern void WorldMapUpdateScreenFade(void);
extern void WorldMapInitSlotAngleStep8(void);
extern void WorldMapUpdateSlotRotationMatrices(void);
extern void WorldMapModeInitNop(void);
extern void WorldMapUpdateFrameWithSlotProjection(void);
extern void WorldMapEnterNop(void);
extern void WorldMapUpdateFrameWithParticles(void);
extern void WorldMapInitActorAtScrollPosition(void);
extern void WorldMapUpdateActorScrollAndGroupRotations(void);
extern void WorldMapResetActorSlotWithSound(void);
extern void WorldMapUpdateCameraPathFlight(void);
extern void WorldMapSetGridPosition(void* p);
extern void WorldMapUpdateLoadQueue(void);
extern s32 WorldMapGetQueuedLoadCount(void);
extern s32 WorldMapInitLookAroundCamera(s32 arg0);
extern s32 WorldMapUpdateLookAroundCamera(s32 arg0);

void WorldMapInitializeMode(void) {
    RECT rect;
    VECTOR* pPos;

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
    g_WorldMapWrapPositionsCallback = WorldMapMoveClouds;
    WorldMapComputeClipPlaneVectors();
    ArchiveCdDataSync(0);
    pPos = &g_WorldMapPlayerPosition;
    pPos->vx = 0x7702000;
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
    ArchiveSetIndex(WORLD_MAP_ARCHIVE_DIRECTORY_INDEX, 0);
    WorldMapSetGridPosition(pPos);
    do {
        WorldMapUpdateLoadQueue();
        Vsync(0);
    } while (WorldMapGetQueuedLoadCount() > 0);
    WorldMapAddSlot((void*)WorldMapModeInitFadeRect, (void*)WorldMapUpdateScreenFade);
    WorldMapAddSlot((void*)WorldMapInitLookAroundCamera, (void*)WorldMapUpdateLookAroundCamera);
    WorldMapAddSlot((void*)WorldMapInitSlotAngleStep8, (void*)WorldMapUpdateSlotRotationMatrices);
    WorldMapAddSlot((void*)WorldMapModeInitNop, (void*)WorldMapUpdateFrameWithSlotProjection);
    WorldMapInitTilePrimBuffers();
    WorldMapInitPrimTemplateBuffers();
    WorldMapAllocCloudPrimBuffers();
    WorldMapAllocSpritePrimBuffers();
    WorldMapInitEncounterTimers();
    WorldMapInitSpriteGroupSprites(WORLD_MAP_SPRITE_GROUP14, NULL, 0);
}

s32 WorldMapExitMode(void) {
    u16 v;

    WorldMapFreeSpriteSets();
    WorldMapFreeSpritePrimBuffers();
    WorldMapFreeCloudBuffers();
    WorldMapFreeCloudPrimBuffers();
    WorldMapFreeTileAnimEntries();
    WorldMapFreeFrameAnimEntries();
    WorldMapFreeSpriteGroupTable();
    WorldMapFreePrimTemplateBuffers();
    WorldMapFreeGridImages();
    HeapFree(g_WorldMapWorkBuffer1);
    HeapFree(g_WorldMapWorkBuffer2);
    HeapFree(g_WorldMapTilePrimBuffer);
    HeapFree(g_WorldMapTilePrimBufferCopy);
    HeapFree(g_WorldMapDecompressedMapData);
    WorldMapFreeSlotPool();
    v = *(u16*)&g_WorldMapCameraRot->vy;
    g_NextMapId = 0x11;
    g_NextMapFlags = 7;
    g_WorldMapExitFlag = 1;
    g_NextMapRotationY = v;
    return 1;
}
s32 WorldMapInitLookAroundCamera(s32 slotIndex) {
    WorldMapPlayer *pPlayer = &((WorldMapPlayer *)g_WorldMapSlots)[slotIndex];

    g_WorldMapCameraRot->vx = -0x80;
    g_WorldMapCameraRot->vy = 0x200;
    g_WorldMapCameraHeight = 0x400000;
    g_WorldMapCameraRot->vz = 0;
    pPlayer->x = -0x80000;
    g_WorldMapScreenCenterY = 0x78;
    pPlayer->y = g_WorldMapCameraRot->vy << 12;
    *(WorldMapPos4 *)&pPlayer->rotX = *(WorldMapPos4 *)&pPlayer->x;
    g_WorldMapRotationMatrixValid = 0;
    g_WorldMapCameraTarget.vx = g_WorldMapPlayerPosition.vx;
    g_WorldMapCameraTarget.vy = g_WorldMapPlayerPosition.vy;
    g_WorldMapCameraTarget.vz = g_WorldMapPlayerPosition.vz;
    WorldMapBuildPathFrame((s16 *)&g_WorldMapPathFrame, (s32 *)&g_WorldMapCameraTarget, g_WorldMapCameraHeight, (u16 *)g_WorldMapCameraRot);
    *(WorldMapBytes8 *)0x1F8000A0 = *(WorldMapBytes8 *)&g_WorldMapPathFrame.eye;
    *(WorldMapBytes8 *)&g_WorldMapPathFrame.eye = *(WorldMapBytes8 *)&g_WorldMapPathFrame.at;
    *(WorldMapBytes8 *)&g_WorldMapPathFrame.at = *(WorldMapBytes8 *)0x1F8000A0;
    return 1;
}
extern u16 g_WorldMapPad1Released;
extern u16 g_WorldMapPad1Held;
extern s32 g_WorldMapProjectionDistance;

// Best attempt: 97.71%, 158 instructions / 632 bytes; retail is 157 / 628. ONE instruction left.
//    What moved it here from the old 94.04% park: the ASM-LABEL ARRAY spellings
//    `pRot = g_WorldMapCameraRotTable;` and `pName = (WorldMapBytes8*)g_WorldMapPathFrameTable;`
//    assigned together mid-block (the scalar `g_WorldMapCameraRot` / `&g_WorldMapPathFrame`
//    forms rematerialise the address at every use). That bought retail's a3 hold of
//    g_WorldMapCameraRot (`sh v0,0(a3)`, not `lui at`), retail's s0 hold of &g_WorldMapPathFrame
//    across the jal (`move a0,s0` in the slot instead of three lui/addiu pairs) and retail's
//    s1 = 0x1F800000 for the scratchpad, i.e. the whole rotation the old note called
//    unreachable, plus the frame (retail's -0x20 with s0/s1/ra).
//    The single residual: retail's `lui a2,%hi(g_WorldMapCameraHeight)` sits in the load-delay
//    slot of `lw v0,56(a1)` with `lw a2` after it; our compile leaves the `nop` there and
//    schedules the pair after `la a1,g_WorldMapCameraTarget` (4 slots later). Tried on this body,
//    all byte-identical to each other: the height in a local read as a statement before the two
//    rotation stores; the same read through `*(volatile s32 *)&g_WorldMapCameraHeight`; the
//    CameraTarget address in an `s32 *pTarget` local. A rotX/rotY pair of locals is worse
//    (97.32: it also renames the clamp registers a0/v1). Presets: gcc-2.6.0-psx 97.39,
//    gcc-2.7.2-cdk-psx and -O3 both compile-fail on this unit.
//    Correct in the body: the four pad tests reload g_WorldMapPad1Held (u16), 0x8000 / -0x8000 /
//    0x8004 / 0x2008 are the literals that give li + addu, the clamp is one shared
//    `sw v1,0x28(a1)` for both bounds, the compare is `(unk38 != unk28) | (unk3C != unk2C)`
//    (xor/sltu/or with the first delta in the branch delay slot), and the 0x1F8000A0 name swap is
//    an 8-byte struct move through the `u8 *` scratch base (lwl/lwr + swl/swr).
s32 WorldMapUpdateLookAroundCamera(s32 slotIndex) {
    u8* pScratch = (u8*)0x1F800000;
    u8* pSlot = (u8*)g_WorldMapSlots + (slotIndex << 7);
    WorldMapBytes8* pName;
    s32* pTarget;
    s32 nPos;

    if (g_WorldMapPad1Released & CTRL_BTN_CROSS) {
        g_WorldMapLoopActive = 0;
        g_WorldMapAreaMode = 0;
    }
    if (g_WorldMapPad1Held & CTRL_BTN_UP) {
        *(s32*)(pSlot + 0x28) += WORLD_MAP_SLOT_TARGET_STEP;
    }
    if (g_WorldMapPad1Held & CTRL_BTN_DOWN) {
        *(s32*)(pSlot + 0x28) += -WORLD_MAP_SLOT_TARGET_STEP;
    }
    nPos = *(s32*)(pSlot + 0x28);
    if (nPos < WORLD_MAP_SLOT_TARGET_MIN) {
        *(s32*)(pSlot + 0x28) = WORLD_MAP_SLOT_TARGET_MIN;
    } else if (nPos > WORLD_MAP_SLOT_TARGET_MAX) {
        *(s32*)(pSlot + 0x28) = WORLD_MAP_SLOT_TARGET_MAX;
    }
    if (g_WorldMapPad1Held & (CTRL_BTN_LEFT | CTRL_BTN_L1)) {
        *(s32*)(pSlot + 0x2C) += -WORLD_MAP_SLOT_TARGET_STEP_Y;
    }
    if (g_WorldMapPad1Held & (CTRL_BTN_RIGHT | CTRL_BTN_R1)) {
        *(s32*)(pSlot + 0x2C) += WORLD_MAP_SLOT_TARGET_STEP_Y;
    }
    if ((*(s32*)(pSlot + 0x38) != *(s32*)(pSlot + 0x28)) |
        (*(s32*)(pSlot + 0x3C) != *(s32*)(pSlot + 0x2C))) {
        *(s32*)pScratch = *(s32*)(pSlot + 0x28) - *(s32*)(pSlot + 0x38);
        *(s32*)(pScratch + 4) = *(s32*)(pSlot + 0x2C) - *(s32*)(pSlot + 0x3C);
        *(s32*)(pSlot + 0x38) += *(s32*)pScratch >> 3;
        *(s32*)(pSlot + 0x3C) += *(s32*)(pScratch + 4) >> 3;
    }
    pName = (WorldMapBytes8*)&g_WorldMapPathFrame;
    pTarget = &g_WorldMapCameraTarget;
    g_WorldMapCameraRot->vx = *(s32*)(pSlot + 0x38) >> 12;
    g_WorldMapCameraRot->vy = *(s32*)(pSlot + 0x3C) >> 12;
    WorldMapBuildPathFrame(pName, pTarget, g_WorldMapCameraHeight, (u16*)g_WorldMapCameraRot);
    *(WorldMapBytes8*)(pScratch + 0xA0) = *pName;
    *pName = *(WorldMapBytes8*)&g_WorldMapPathFrame.at;
    *(WorldMapBytes8*)&g_WorldMapPathFrame.at = *(WorldMapBytes8*)(pScratch + 0xA0);
    g_WorldMapCameraRot->vy = (g_WorldMapCameraRot->vy + WORLD_MAP_ANGLE_HALF_TURN) & WORLD_MAP_ANGLE_MASK;
    SetGeomScreen(g_WorldMapProjectionDistance);
    return 1;
}



s32 WorldMapSlotEnterNop(void) {
    return 1;
}

s32 WorldMapUpdateFrameWithoutEffects(void) {
    s32* pState;

    if (g_WorldMapRotationMatrixValid == 0) {
        WorldMapBuildRotationMatrix(&g_WorldMapPathFrame);
    } else {
        WorldMapBuildViewMatrix(&g_WorldMapPathFrame);
    }
    WorldMapDrawGridTiles();
    WorldMapDrawSpriteSets();
    WorldMapUpdateGridOrigin(&g_WorldMapScroll);
    if (g_WorldMapGridWrapFlags != 0) {
        WorldMapBuildTileIdGrid(&g_WorldMapCameraTarget);
        WorldMapWaitForLoadSlotFree();
        WorldMapUpdateGridCells();
    }
    pState = &g_WorldMapCameraTarget;
    WorldMapClipGridCells(pState);
    WorldMapDrawTerrain(g_WorldMapRenderContext->pOt[0], g_WorldMapRenderContext->pOt[1], pState);
    g_WorldMapWaveAngle = g_WorldMapWaveAngle + WORLD_MAP_GRID_ANGLE_STEP;
    WorldMapDrawSky();
    WorldMapDrawBackdrop();
    func_80086798();
    return 1;
}
void WorldMapInitializeModeWithSound(void) {
    RECT rect;
    VECTOR* pPos;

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
    g_WorldMapWrapPositionsCallback = WorldMapMoveClouds;
    WorldMapComputeClipPlaneVectors();
    ArchiveCdDataSync(0);
    WorldMapLoadSedsBank();
    pPos = &g_WorldMapPlayerPosition;
    pPos->vx = 0x2000000;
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
    ArchiveSetIndex(WORLD_MAP_ARCHIVE_DIRECTORY_INDEX, 0);
    WorldMapSetGridPosition(pPos);
    do {
        WorldMapUpdateLoadQueue();
        Vsync(0);
    } while (WorldMapGetQueuedLoadCount() > 0);
    WorldMapAddSlot((void*)WorldMapModeInitFadeRect, (void*)WorldMapUpdateScreenFade);
    WorldMapAddSlot((void*)WorldMapResetActorSlotWithSound, (void*)WorldMapUpdateCameraPathFlight);
    WorldMapAddSlot((void*)WorldMapInitActorAtScrollPosition, (void*)WorldMapUpdateActorScrollAndGroupRotations);
    WorldMapAddSlot((void*)WorldMapEnterNop, (void*)WorldMapUpdateFrameWithParticles);
    WorldMapInitTilePrimBuffers();
    WorldMapInitPrimTemplateBuffers();
    WorldMapAllocCloudPrimBuffers();
}
