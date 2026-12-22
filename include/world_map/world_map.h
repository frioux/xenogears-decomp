#ifndef _XENO_WORLD_MAP_H
#define _XENO_WORLD_MAP_H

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

#endif
