// Declarations the portable world map routines share that include/ lacks or lays out
// for the PlayStation only.
#ifndef PORTABLE_WORLD_MAP_H
#define PORTABLE_WORLD_MAP_H

#include "common.h"
#include "psyq/libgte.h"

// A MATRIX as it lies in PlayStation memory: MATRIX's long t[3] is 64 bits on an LP64 host.
typedef struct {
    /* 0x00 */ s16 m[3][3];
    /* 0x14 */ s32 t[3];
} WorldMapMatrix;  // Size: 0x20
STATIC_ASSERT_SIZEOF(WorldMapMatrix, 0x20);

extern VECTOR g_WorldMapCameraTarget;
extern s32 g_WorldMapTileColumns;
extern s32 g_WorldMapTileRows;
extern s16 g_WorldMapSpritePrimWriteIndex;
extern s32 g_WorldMapTerrainPrimCount;

#endif
