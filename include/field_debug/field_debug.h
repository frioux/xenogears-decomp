#ifndef _XENO_FIELD_DEBUG_H
#define _XENO_FIELD_DEBUG_H

#include "psyq/libgpu.h"
#include "psyq/libgte.h"

// Actors the debug boxes are drawn around, edges per box
#define FIELD_DEBUG_BOX_EDGE_COUNT 12

// One edge of the box drawn around an actor
typedef struct {
    /* 0x00 */ MATRIX matrix;
    /* 0x20 */ SVECTOR rotation;
    /* 0x28 */ SVECTOR position;
    /* 0x30 */ SVECTOR points[2];
    /* 0x40 */ LINE_G2 lines[2]; // one per g_FieldCurRenderContextIndex
} FieldDebugBoxEdge; // Size: 0x68

// A named CPU time reading of one part of the field frame
typedef struct {
    /* 0x0 */ s32 time; // Vsync(1) ticks since the previous sample
    /* 0x4 */ char* pName;
    /* 0x8 */ s32 unk8;
} FieldDebugProfileSample; // Size: 0xC

#define FIELD_DEBUG_FORMATION_COUNT 16

// Fields of the particle bank page; the last eight rows are the angle offsets
#define FIELD_DEBUG_PARTICLE_OFFSET_FIELD 22
#define FIELD_DEBUG_PARTICLE_FIELD_LAST 29

// Pages of the debug text overlay
#define FIELD_DEBUG_PAGE_COUNT 14

extern s32 D_8028596C;
extern s32 D_80285970;
extern s32 D_80285974;
extern u32 D_80285978;
extern s32 D_8028597C;
extern s32 D_80285980;
extern s32 D_80285984;
extern s32 D_80285988;
extern s32 D_8028598C;
extern s32 D_80285990;
extern s32 D_80285994;
extern s32 D_80285998;
extern s32 D_8028599C;
extern s32 D_802859A0;
extern s16 D_802859A4;
extern FieldDebugProfileSample D_802859AC[];
extern s16 D_80285B28[FIELD_DEBUG_FORMATION_COUNT];
extern FieldDebugBoxEdge D_80285B48[FIELD_DEBUG_BOX_EDGE_COUNT];
extern s32 D_800ADAFC;

#endif
