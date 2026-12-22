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

#endif
