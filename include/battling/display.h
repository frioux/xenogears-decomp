#ifndef _XENO_BATTLING_DISPLAY_H
#define _XENO_BATTLING_DISPLAY_H

#include "common.h"
#include "psyq/libgte.h"
#include "psyq/libgpu.h"

#define BATTLE_SCREEN_WIDTH 320

// One of the two draw buffers BattleRunMainLoop swaps: the draw and display environments, the
// root ordering table every other table of the frame is linked into, and the prims whose
// contents only depend on the buffer.
typedef struct {
    /* 0x00 */ DRAWENV drawEnv;
    /* 0x5C */ DISPENV dispEnv;
    /* 0x70 */ u_long ot;
    /* 0x74 */ SPRT_16 sprite;
    /* 0x84 */ u8 unk84[0x4C];
    /* 0xD0 */ DR_AREA drawArea; // from drawEnv.clip
    /* 0xDC */ DR_OFFSET drawOffset; // from drawEnv.ofs
    /* 0xE8 */ TILE tile; // covers the screen; queued behind the frame to clear it
} BattleDrawBuffer; // Size: 0xF8

extern BattleDrawBuffer g_BattleDrawBuffers[];
extern BattleDrawBuffer* g_BattleDrawSlot;

// A double-buffered ordering table with its viewport (BattleCreateOrderingTablePair). Each array
// has one element per draw buffer.
typedef struct {
    /* 0x00 */ s32 unk0;
    /* 0x04 */ u_long* pOt[2];
    /* 0x0C */ u_long* pOtLast[2]; // the last entry of each table, where drawing starts
    /* 0x14 */ s16 count; // entries in one table
    /* 0x16 */ u8 flags; // 0x4 and 0x8: drawAreas and drawOffsets are already set; 0x10: queue the tile
    /* 0x17 */ u8 depthShift;
    /* 0x18 */ DR_AREA drawAreas[2];
    /* 0x30 */ DR_OFFSET drawOffsets[2];
    /* 0x48 */ TILE tiles[2];
} BattleOrderingTablePair; // Size: 0x68

// The sprites BattleRenderLightGroupFrame draws over the frame: they subtract the other draw
// buffer's picture, in three columns of one sprite per draw buffer. The first two columns share a
// texture page.
extern SPRT g_BattleDimSprites[3][2];
extern DR_TPAGE g_BattleDimTpagePrims[2][2];

#endif
