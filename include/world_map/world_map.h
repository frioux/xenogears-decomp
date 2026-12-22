#ifndef _XENO_WORLD_MAP_H
#define _XENO_WORLD_MAP_H

#include "common.h"
#include "psyq/libgte.h"
#include "psyq/libgpu.h"

// The view WorldMapBuildPathFrame fills and WorldMapBuildViewMatrix turns into the view
// matrix: the eye, the point looked at, and the up vector.
typedef struct {
    /* 0x00 */ SVECTOR eye;
    /* 0x08 */ SVECTOR at;
    /* 0x10 */ VECTOR up;
} WorldMapPathFrame; // Size: 0x20

// g_GameState.partyActorAngles (declared as bytes) as the three facing angles it holds.
typedef struct {
    u16 angle[3];
} WorldMapPartyAngles; // Size: 0x6

// The words from 0x50 of a slot, as each enter/update handler pair uses them.
typedef union {
    // State sequences: the next entry of a state-id/frame-count table.
    struct {
        /* 0x50 */ s32 index;
        /* 0x54 */ u16 *pStateIds;
        /* 0x58 */ u16 *pStateFrames;
    } sequence;
    // The party vehicle and its flight controls.
    struct {
        /* 0x50 */ s32 targetX;
        /* 0x54 */ s32 targetZ;
        /* 0x58 */ s32 heading;
        /* 0x5C */ s32 turnRate;
        /* 0x60 */ s32 speed;
        /* 0x64 */ s32 turnState;
        /* 0x68 */ s32 targetY;
        /* 0x6C */ s32 pitchState;
        /* 0x70 */ s32 pitch;
        /* 0x74 */ u32 boardCount;
    } vehicle;
    // The camera that follows the player.
    struct {
        /* 0x50 */ s32 targetYaw;
        /* 0x54 */ s32 orbitStep;
        /* 0x58 */ s32 yaw;
        /* 0x5C */ s32 orbitEndYaw;
        /* 0x60 */ s32 isScrolling;
    } follow;
    // The camera path between height levels.
    struct {
        /* 0x50 */ s32 level;
        /* 0x54 */ s32 targetHeight;
        /* 0x58 */ s32 targetPitch;
        u8 pad5C[0x4];
        /* 0x60 */ s32 pitch;
        /* 0x64 */ s16 *pAngles;
        /* 0x68 */ s16 *pHeights;
    } cameraPath;
    // Cameras easing their height, pitch and yaw toward targets.
    struct {
        /* 0x50 */ s32 height;
        /* 0x54 */ s32 targetPitch;
        /* 0x58 */ s32 pitch;
        /* 0x5C */ s32 targetYaw;
        /* 0x60 */ s32 yaw;
    } cameraEase;
    // Script-driven cameras; read by the WorldMapApproach* helpers.
    struct {
        /* 0x50 */ s32 targetRotX;
        /* 0x54 */ s32 targetRotY;
        /* 0x58 */ s32 targetRotZ;
        /* 0x5C */ s32 cameraHeight;
    } scriptCamera;
    // The scripted scroll camera. The two unused words are only written.
    struct {
        /* 0x50 */ s32 unused50;
        u8 pad54[0x4];
        /* 0x58 */ s32 unused58;
        /* 0x5C */ s32 rate;
        /* 0x60 */ s32 settleRate;
    } scrollCamera;
    // The screen-centre ramp.
    struct {
        /* 0x50 */ s32 centerY;
    } screen;
    // The screen fade.
    struct {
        /* 0x50 */ s32 level;
    } fade;
    // The scanline noise.
    struct {
        /* 0x50 */ s32 amplitude;
    } scanline;
    // Two angles whose rates ramp up and back down.
    struct {
        /* 0x50 */ s32 angleA;
        /* 0x54 */ s32 angleB;
        /* 0x58 */ s32 rateA;
        /* 0x5C */ s32 rateB;
    } ramp;
    // One to three spinning parts: an angle and its step for each.
    struct {
        /* 0x50 */ s32 angle0;
        /* 0x54 */ s32 step0;
        /* 0x58 */ s32 angle1;
        /* 0x5C */ s32 step1;
        /* 0x60 */ s32 angle2;
        /* 0x64 */ s32 step2;
    } spin;
    // The waypoint-following model and the ring of headings its followers read.
    struct {
        /* 0x50 */ s32 index;
        /* 0x54 */ s32 headingWriteIndex;
        /* 0x58 */ s32 headingReadIndex;
    } waypoint;
    // A flight along a point path, 12 fraction bits per point.
    struct {
        /* 0x50 */ s32 position;
        /* 0x54 */ s32 point;
        /* 0x58 */ s32 speed;
    } pathFlight;
    // The cutscene timeline clears these and never reads them.
    struct {
        /* 0x50 */ s32 unused50;
        /* 0x54 */ s32 unused54;
        /* 0x58 */ s32 unused58;
    } cutscene;
    // The shaking camera.
    struct {
        /* 0x50 */ s32 amplitude;
        u8 pad54[0x4];
        /* 0x58 */ s32 baseX;
        /* 0x5C */ s32 baseZ;
    } shake;
    // Sprite groups scaling up.
    struct {
        /* 0x50 */ s32 scale;
        /* 0x54 */ s32 secondScale;
    } groupScale;
    // The group 0 model on its point path.
    struct {
        /* 0x50 */ s32 position;
        /* 0x54 */ s32 roll;
        /* 0x58 */ s32 speed;
    } pathActor;
    // The camera walking a path.
    struct {
        /* 0x50 */ s32 position;
        u8 pad54[0x4];
        /* 0x58 */ s32 speed;
        /* 0x5C */ s32 end;
        /* 0x60 */ s32 decel;
    } pathCamera;
    // Where the group 1 model stops.
    struct {
        /* 0x50 */ s32 x;
        /* 0x54 */ s32 z;
    } stopPoint;
    // A group spreading out while its shade fades.
    struct {
        /* 0x50 */ s32 scale;
        /* 0x54 */ s32 spread;
        /* 0x58 */ s32 shade;
    } burst;
    // A colour fading in.
    struct {
        /* 0x50 */ s32 red;
        /* 0x54 */ s32 green;
        /* 0x58 */ s32 blue;
    } color;
    // Scene script slots.
    struct {
        /* 0x50 */ s32 pc;
        u8 pad54[0x8];
        /* 0x5C */ s32 facing;
    } script;
    // Sprite-set and scaled models.
    struct {
        /* 0x50 */ s32 red;
        /* 0x54 */ s32 green;
        /* 0x58 */ s32 blue;
        /* 0x5C */ s32 redStep;
        /* 0x60 */ s32 greenStep;
        u8 pad64[0x4];
        /* 0x68 */ s32 rotY;
        /* 0x6C */ s32 scaleAngle;
        /* 0x70 */ s32 scale;
        /* 0x74 */ s32 scaleStep;
    } model;
    // A model shrinking away.
    struct {
        u8 pad50[0xC];
        /* 0x5C */ s32 scale;
    } slotScale;
} WorldMapSlotWork; // Size: 0x28

// One of the two frames that swap: the draw and display environments, the ordering table and
// the buffer the terrain primitives are built in.
typedef struct {
    /* 0x00 */ DRAWENV drawEnv;
    /* 0x5C */ DISPENV dispEnv;
    /* 0x70 */ u_long *pOt;
    /* 0x74 */ POLY_FT3 *pTilePrims;
} WorldMapGfxEnv; // Size: 0x78

extern WorldMapGfxEnv g_WorldMapGfxEnvs[2];
// The frame being built.
extern WorldMapGfxEnv *g_WorldMapRenderContext;

// Primitive buffers, one per frame; the second starts as a copy of the first.
extern POLY_FT4 *g_WorldMapSpritePrims[2];
extern POLY_FT4 *g_WorldMapCloudPrims[2];
extern POLY_FT4 *g_WorldMapPrimTemplateBuffer[2];
extern POLY_FT4 *g_WorldMapShadowPrims[2];

// Positions are x/y/z with 12 fraction bits.
extern VECTOR g_WorldMapScroll;
// Pitch (vx), yaw (vy) and roll (vz) of the camera.
extern SVECTOR g_WorldMapCameraRot;
extern WorldMapPathFrame g_WorldMapPathFrame;
extern VECTOR g_WorldMapCameraTarget;
extern VECTOR g_WorldMapPlayerPosition;
// The grid tile column (vx) and row (vz) the loaded grid starts at.
extern SVECTOR g_WorldMapGridOrigin;
extern VECTOR g_WorldMapScrollTarget;

// The next chunk of the CD request being read. WorldMapStartCdRead sets it and
// WorldMapCdReadyCallback, which runs in the CD interrupt, advances it.
extern u8* volatile g_WorldMapCdRequestCursor;

// Globals and functions shared by several of the overlay's units.
extern void WorldMapAddShadow(s16, s32 *);
extern void WorldMapAllocCloudBuffers(void);
extern void WorldMapAllocCloudPrimBuffers(void);
extern void WorldMapBuildFadedCluts(u8 *pSrc, u8 *pDst, s32 count, u8 *pFactors);
extern void WorldMapDrawBackdrop(void);
extern void WorldMapDrawSky(void);
extern void WorldMapDrawTrailEntries(void);
extern void WorldMapFreeCloudBuffers(void);
extern void WorldMapFreeCloudPrimBuffers(void);
extern void WorldMapInitBackdropPrims(void);
extern void WorldMapInitEncounterTimers(void);
extern s32 WorldMapInitSceneScriptCamera(s32);
extern void WorldMapMoveClouds(void);
extern s32 WorldMapSelectCameraHeightLevel(s32 nLimit, u16 *pIn, s16 *pOfs);
extern s32 WorldMapSetSlotSceneScript(s32);
extern void WorldMapSetupSkyPrims(void);
extern int WorldMapUpdateGroupModeSequence(int idx);
extern void WorldMapUpdateEncounterTimers(void);
extern void WorldMapUpdateGridCells(void);
extern int WorldMapUpdatePathCamera(int idx);
extern s32 WorldMapUpdateSceneScriptCamera(s32);
extern s16 g_WorldMapCandidateTriangles[];
extern MATRIX g_WorldMapColorMatrix;
extern s32 g_WorldMapExpiredEncounterTimerCount;
extern s32 g_WorldMapFadeStep;
extern s16 g_WorldMapGearSpriteClutX[];
extern s16 g_WorldMapGearSpriteClutY[];
extern s16 g_WorldMapGearSpriteTexX[];
extern s16 g_WorldMapGearSpriteTexY[];
extern s16 g_WorldMapModelRenderModes[];
extern s32 g_WorldMapSceneId;
extern u8 g_WorldMapSceneScript[];
extern s32 g_WorldMapShadowCount;
extern s16 g_WorldMapSpriteSetParams1[];
extern s16 g_WorldMapSpriteSetParams2[];
extern s16 g_WorldMapSpriteSetParams4[];
extern s32 g_WorldMapWaveAngle;
extern s32 g_WorldMapWavePhase;
extern u16 g_WorldMapZone15AreaId;
extern u16 g_WorldMapZone16AreaId;
extern u32 g_WorldMapZone16AreaRect[3];

// Declarations shared by the world_map units.
extern s32 g_WorldMapMode;
extern void* g_WorldMapLoadedFileData;
extern s32 g_WorldMapReloadFileIndex;
extern s32 g_WorldMapPlayerRotation;
extern void* g_WorldMapCompressedMapData;
extern s32 g_WorldMapQueuedCharacterCount;
extern s32 g_WorldMapPrimPacketIndex;
extern s32 g_WorldMapLoopActive;
extern u16 g_WorldMapPad1Held;
extern u16 g_WorldMapPad1Pressed;
extern u16 g_WorldMapPad1Released;
extern u16 g_WorldMapPad2Pressed;
extern u16 g_WorldMapPad2Released;
extern u16 g_WorldMapPad2Held;
extern s32 g_WorldMapL2R2PressEdge;
extern s32 g_WorldMapFadeActive;
extern s32 g_WorldMapMode4EntryTriggered;
extern s16 g_WorldMapAreaId;
extern s16 g_WorldMapMode4AreaId;
extern s32 g_WorldMapAreaMode;
extern void WorldMapWaitForQueuedLoads(void);
extern s32 g_WorldMapAreaIndex;
// The eight waypoint tiles of the current world map zone, in 1/4096 tile units
extern u16 g_WorldMapWaypointTileX[8];
extern u16 g_WorldMapWaypointTileZ[8];
extern void WorldMapEmitSpriteTrailEntries(void);
extern void WorldMapDrawGridSprites(void);
extern void WorldMapDrawSpriteSets(void);
extern void WorldMapWaitForLoadSlotFree(void);
extern void WorldMapDrawClouds(void);
extern s32 g_WorldMapLevelIndex;
extern s32 g_WorldMapSoundBankFileIndex;
extern s32 g_WorldMapMode7SoundBankFileIndex;
extern s32 g_WorldMapTileCellFileIndex;
extern s32 g_WorldMapTileRows;
extern s32 g_WorldMapTileColumns;
extern s32 g_WorldMapTileCellColumnFileIndex;
extern void* g_WorldMapWdsFileBuffer;
extern MATRIX g_WorldMapIdentityMatrix;
extern MATRIX g_WorldMapModeMatrix;
extern s32 g_WorldMapTpageAbr;
extern s32 g_WorldMapL2R2Pressed;
extern s32 g_WorldMapL2R2PressedLast;
extern void WorldMapDecompressMapTables(void);
extern void WorldMapAllocSlotPool(void);
extern void WorldMapComputeClipPlaneVectors(void);
extern void WorldMapLoadTextureClut(void);
extern void WorldMapLoadClutAndTpageIds(void);
extern void WorldMapRelocateMapEntryOffsets(void);
extern void WorldMapInitTileAnimEntries(void);
extern void WorldMapInitFrameAnimEntries(void);
extern void WorldMapInitSpriteGroupTables(void);
extern void WorldMapInitTilePrimBuffers(void);
extern void WorldMapInitPrimTemplateBuffers(void);
extern void WorldMapAllocSpritePrimBuffers(void);
extern void WorldMapFreeSpriteSets(void);
extern void WorldMapFreeSpritePrimBuffers(void);
extern void WorldMapFreeTileAnimEntries(void);
extern void WorldMapFreeFrameAnimEntries(void);
extern void WorldMapFreeSpriteGroupTable(void);
extern void WorldMapFreePrimTemplateBuffers(void);
extern void WorldMapFreeTileCells(void);
extern void WorldMapFreeSlotPool(void);
extern s32 g_WorldMapProjectionDistance;
extern MATRIX g_WorldMapViewMatrix;
extern s16 g_WorldMapZoneEntryCount;
// The sprite animation files of the three party members, on foot and in their gears.
extern void *g_WorldMapPartyActorAnimFiles[3];
extern void *g_WorldMapActorAnimFiles[3];
extern u16 g_WorldMapZoneTrailFlags[];
extern u8 g_WorldMapZoneId;
extern u8 g_WorldMapZoneProximity;
extern s32 g_WorldMapPathPointHeights[];
extern u8 *WorldMapGetTileEntry(s32 x, s32 z);
extern u32 g_WorldMapZoneAreaRects[3];
extern s32 g_WorldMapCameraHeight;
extern s16 g_WorldMapCameraPathAnglesModes1To5[];
extern s16 g_WorldMapCameraPathAnglesMode7[];
extern s16 g_WorldMapCameraPathHeightsModes1To5[];
extern s16 g_WorldMapCameraPathHeightsMode7[];
extern s32 g_WorldMapLoadQueueHead;
extern void* g_WorldMapFileLoadRequestQueue[16];
extern s32 g_WorldMapStepSpriteSet;
extern s32 g_WorldMapStepTriangleIndex;
extern s32 g_WorldMapCdReadState;
extern s32 g_WorldMapCdRetryCount;
extern s32 g_WorldMapCdReadErrorCount;
extern MATRIX g_WorldMapGridMatrix;
extern u16 g_WorldMapTileClutIds[];
extern u16 g_WorldMapTpageIds[];
extern s32 WorldMapAddCdRequest(s32 x, s32 y, s32 z);
extern s32 WorldMapAddFileLoadRequest(s32 x, s32 y, s32 z, s32 w);
extern s32 WorldMapSubmitCdRequests(void);
extern s32 WorldMapSubmitFileLoads(void);
extern s16 g_WorldMapGridCellClipResult[];
extern void WorldMapInitGfxEnv(void);
extern MATRIX g_WorldMapLightMatrix;
extern void WorldMapDecompressMapData(void);
extern void WorldMapLoadSedsBank(void);
extern void WorldMapInitSpriteSets(void);
extern u16 g_WorldMapSlotStateFrames[];
extern void WorldMapInterpolateQuadraticVector(s32, s16 *, s16 *, s16 *, s32 *);
extern u16 g_WorldMapGroupModeStateIds[];
extern u16 g_WorldMapGroupModeStateFrames[];
extern s16 g_WorldMapSpriteGroup9Rotation[];
extern int WorldMapStartGroupModeSequence(int idx);
extern int WorldMapSnapCameraToPlayer(int idx);
extern int WorldMapInitGroup4Actor(int idx);
extern int WorldMapUpdateGroup4Actor(int idx);
extern int WorldMapInitGroup5Actor(int idx);
extern int WorldMapUpdateGroup5Actor(int idx);
extern int WorldMapInitGroup9Actor(int idx);
extern int WorldMapUpdateGroup9Actor(int idx);
extern int WorldMapInitGroup10Actor(int idx);
extern int WorldMapUpdateGroup10Actor(int idx);
extern u16 g_WorldMapScriptStateIds[];
extern u16 g_WorldMapScriptStateFrames[];
extern void WorldMapQueueFileLoads(void);
extern s16 g_WorldMapSpriteSetCount;
extern s16 g_WorldMapModelPointerCount;
extern u16 g_WorldMapTextureClutIds[];
extern s32 WorldMapInitSlotSpriteGroups(s32);
extern s32 WorldMapUpdateSlotSpriteGroups(s32);

#endif
