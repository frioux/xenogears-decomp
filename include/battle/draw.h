#ifndef _XENO_BATTLE_DRAW_H
#define _XENO_BATTLE_DRAW_H

#include "common.h"
#include "psyq/libgpu.h"

// Views the battle draw units take of two objects.

// g_BattleCurOT and g_BattlePrimStartIndex are members of the battle state block
// (include/battle/state.h: BattleStateWork.pOt and .bufferIndex), so the "prim start index"
// is which of the two frame buffers is being built. The units below reach them through the
// symbol g_BattleCurOT.
typedef struct {
    /* 0x00 */ u8 *pOT;
    /* 0x04 */ u8 unk4[0x2C];
    /* 0x30 */ s32 primStart;
} BattleDrawState; // Size: 0x34

// The same word read as a struct member, so that cc1 re-reads it after a store through a
// prim pointer.
typedef struct {
    s32 index;
} BattlePrimCursor;

// The 0x670-byte pool g_BattleGraphicsWork->pPacketPrims points at, as its users index it.

// The head of the pool as the text drawers index it.
typedef struct {
    POLY_FT4 quads[16];
} BattleQuads;

// As BattleDrawActionRowIcons draws into it, one quad per frame buffer.
typedef struct {
    /* 0x000 */ u8 unk0[0x140];
    /* 0x140 */ POLY_FT4 titleQuads[2];
    /* 0x190 */ u8 unk190[0x190];
    /* 0x320 */ POLY_FT4 rowIconQuads[2];
    /* 0x370 */ POLY_FT4 targetIconQuads[2];
} BattleActionIconPrims;

// The two Gouraud quads of the frame border and the two flat quads of its blanking rects.
typedef struct {
    /* 0x000 */ u8 unk0[0x5F0];
    /* 0x5F0 */ POLY_G4 gouraudQuads[2];
    /* 0x638 */ POLY_F4 flatQuads[2];
    /* 0x668 */ u8 unk668[0x8];
} BattlePacketPool; // Size: 0x670

#endif
