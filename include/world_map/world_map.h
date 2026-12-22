#ifndef _XENO_WORLD_MAP_H
#define _XENO_WORLD_MAP_H

#include "common.h"
#include "psyq/libgte.h"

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

// Positions are x/y/z with 12 fraction bits.
extern VECTOR g_WorldMapScroll;
// Pitch (vx), yaw (vy) and roll (vz) of the camera.
extern SVECTOR g_WorldMapCameraRot[];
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

#endif
