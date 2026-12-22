#ifndef _XENO_BATTLING_HUD_H
#define _XENO_BATTLING_HUD_H

#include "common.h"
#include "psyq/libgpu.h"

// The gauge primitives of one draw buffer, as BattleInitGaugeEnv builds them.
typedef struct {
    /* 0x000 */ DR_TPAGE tpage[2];
    /* 0x010 */ LINE_F4 background[4]; // the outlines, two per side
    /* 0x080 */ POLY_F4 barPrim[6]; // the bars, three segments per side
    /* 0x110 */ DR_TPAGE barTpage;
    /* 0x118 */ POLY_F4 barFront[6];
    /* 0x1A8 */ POLY_F4 barBack[6];
    // The round markers: as many as the actor's downCount.
    /* 0x238 */ POLY_F3 gauge[3];
    /* 0x274 */ POLY_F3 gaugeMirror[3];
    /* 0x2B0 */ POLY_F4 meter[4];
} BattleGaugeEnv; // Size: 0x310

extern BattleGaugeEnv g_BattleDrawEnvPair[2];

// The texture archive after LZSSHeapDecompress and ResolveArchiveEntryPointers: a pointer
// count, then one pointer to a TIM per texture.
typedef struct {
    /* 0x00 */ s32 pointerCount;
    /* 0x04 */ u_long* pEffectFrameTims[12]; // the frames of effect action 0
    /* 0x34 */ u_long* pEffectAction1Tim;
    /* 0x38 */ u_long* pShadowTim; // also the subtractive effect texture
    /* 0x3C */ u_long* pFontTim;
    /* 0x40 */ u_long* pEffectAction2Tim;
    /* 0x44 */ u_long* pEffectLineTim;
    /* 0x48 */ u_long* pSpanTims[4]; // the floor
    /* 0x58 */ u_long* pHudTims[2];
    /* 0x60 */ u_long* pWindowTim;
    /* 0x64 */ u_long* pTimedSpriteTim;
    /* 0x68 */ u_long* pEffectAction4Tim;
    /* 0x6C */ u_long* pViewRingTim;
    /* 0x70 */ u_long* pTims[9]; // uploaded and not looked at again
} BattleTextureArchive; // Size: 0x94

#endif
