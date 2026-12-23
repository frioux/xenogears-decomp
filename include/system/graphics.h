#ifndef _XENO_GRAPHICS_H
#define _XENO_GRAPHICS_H

#include "psyq/libgte.h"
#include "psyq/libgpu.h"

typedef struct {
    /* 0x0  */ u_short x;
    /* 0x2  */ u_short y;
    /* 0x4  */ u_short modulus;
    /* 0x6  */ u_short width;
    /* 0x8  */ u_short height;
    /* 0xA  */ u_short numLines;
    /* 0xC  */ u_short destX;
    /* 0xE  */ u_short destY;
    /* 0x10 */ s8* pSpeeds;       // per line, added to pPositions each update
    /* 0x14 */ u_short* pPositions; // per line, in 1/16 pixel
} LineScroll;

// The render block GfxPanoramaCreate allocates: sixteen textured quads, the flat and
// Gouraud rows GfxProjectQuadBanks fills (one bank of each per screen context), then
// the draw state the quads are sized from.
typedef struct {
    /* 0x000 */ POLY_FT4 ft4[16];
    /* 0x280 */ POLY_F4 f4[4];
    /* 0x2E0 */ POLY_G4 g4[2];
    /* 0x328 */ s32 imageWidth; // texels; the strips wrap here
    /* 0x32C */ s32 imageHeight;
    /* 0x330 */ s32 repeatsPerTurn; // images per full turn of the view; negated for a negative distance
    /* 0x334 */ s16 vramX;
    /* 0x336 */ s16 vramY;
    /* 0x338 */ s16 colorMode;
    /* 0x33A */ u16 texV;
    /* 0x33C */ u16 offsetX; // stored, never read
    /* 0x33E */ s16 worldY;
    /* 0x340 */ s16 distance;
    /* 0x342 */ u16 unk342;
    /* 0x344 */ s16 hasBackdrop;
    /* 0x346 */ s16 floorScale; // 0x100 = 1.0; scales the second projected point
    /* 0x348 */ s16 shrinkDistance; // view distance per shrink step; 0 keeps full size
    /* 0x34A */ s16 shrinkStart;
} GfxQuadBanks; // Size: 0x34C

extern u16 g_SystemPalette1;
extern u16 g_SystemPalette2;

extern s32 GfxProjectQuadBanks(GfxQuadBanks* pBlock, SVECTOR* pEye, SVECTOR* pAt, MATRIX* pMatrix, u_long* pOT, s32 bank);

extern void GfxFadePalette(s32 count, s32 level, u16 *pDst, u16 *pSrc);
extern void GfxBlendPalette(s32 count, s32 level, u16 *pDst, u16 *pSrc, u16 *pSrc2);

#endif
