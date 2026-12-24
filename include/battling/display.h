#ifndef _XENO_BATTLING_DISPLAY_H
#define _XENO_BATTLING_DISPLAY_H

#include "common.h"
#include "psyq/libgte.h"
#include "psyq/libgpu.h"

#define BATTLE_SCREEN_WIDTH 320
#define BATTLE_SCREEN_HEIGHT 218
// The radius BattleMovePointInsideRadius keeps the script, spin and aimed cameras inside.
#define BATTLE_CAMERA_ARENA_RADIUS 15616
// BattleOrderingTablePair.flags
#define BATTLE_OT_PAIR_DRAW_AREA_SET 0x4
#define BATTLE_OT_PAIR_DRAW_OFFSET_SET 0x8
#define BATTLE_OT_PAIR_QUEUE_TILE 0x10
// SetGeomScreen distances: the fight's, and the closer views of the replay and result screens.
#define BATTLE_PROJECTION_DISTANCE_FIGHT 192
#define BATTLE_PROJECTION_DISTANCE_CLOSEUP 512

// Packet word stores, as include/system/font.h's setXY0Fast / setUV0Fast family: gcc 2.7.2 does not
// merge adjacent byte and halfword stores, so these fields are written a word at a time.
#define BattleSetXY0Fast(p, _x0, _y0) *(s32*)&(p)->x0 = (_x0) | ((_y0) << 0x10)
#define BattleSetXY1Fast(p, _x1, _y1) *(s32*)&(p)->x1 = (_x1) | ((_y1) << 0x10)
#define BattleSetXY2Fast(p, _x2, _y2) *(s32*)&(p)->x2 = (_x2) | ((_y2) << 0x10)
#define BattleSetXY3Fast(p, _x3, _y3) *(s32*)&(p)->x3 = (_x3) | ((_y3) << 0x10)
#define BattleSetWHFast(p, _w, _h) *(s32*)&(p)->w = (_w) | ((_h) << 0x10)
#define BattleSetUV0Fast(p, _u0, _v0) *(u16*)&(p)->u0 = (_u0) | ((_v0) << 0x8)
#define BattleSetUV1Fast(p, _u1, _v1) *(u16*)&(p)->u1 = (_u1) | ((_v1) << 0x8)
#define BattleSetUV2Fast(p, _u2, _v2) *(u16*)&(p)->u2 = (_u2) | ((_v2) << 0x8)
#define BattleSetUV3Fast(p, _u3, _v3) *(u16*)&(p)->u3 = (_u3) | ((_v3) << 0x8)
#define BattleSetRGBCFast(p, _r0, _g0, _b0, _code) \
    *(s32*)&(p)->r0 = (_r0) | ((_g0) << 0x8) | ((_b0) << 0x10) | ((_code) << 0x18)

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
extern u_long* g_BattleRootOrderingTable;
extern s16 g_BattleScreenHeight;

#endif
