// Declarations the portable battling routines share that the headers under include/ lack
// (they are local to src/battling/main units).
#ifndef PORTABLE_BATTLING_H
#define PORTABLE_BATTLING_H

#include "common.h"
#include "battling/model.h"

// An entry of a drop shadow's polygon list: triangles use v0-v2, quads all four
// (src/battling/main/misc15.c).
typedef struct {
    /* 0x0 */ u16 v0;
    /* 0x2 */ u16 v1;
    /* 0x4 */ u16 v2;
    /* 0x6 */ u16 v3;
} VertexIndexSet;  // Size: 0x8

extern VECTOR g_BattleShadowPlaneNormal;  // the shadow light: a distant point
extern u8 g_BattleDrawBufferIndex;
extern u8* g_BattleSpanPrimPools[];

// The task switcher's two words (BattleResumeTask, BattleYieldTask).
extern u32 g_BattleMainStackPointer;
extern u32 g_BattleCurrentTask;

#endif
