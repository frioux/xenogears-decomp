#ifndef _XENO_GRAPHICS_H
#define _XENO_GRAPHICS_H

#include "psyq/libgte.h"
#include "psyq/libgpu.h"
#include "system/menu_resources.h"

// Where SetGeomOffset puts the centre of the 320x224 screen
#define GFX_SCREEN_WIDTH 320
#define GFX_SCREEN_HEIGHT 224
#define GFX_SCREEN_CENTER_X (GFX_SCREEN_WIDTH / 2)
#define GFX_SCREEN_CENTER_Y (GFX_SCREEN_HEIGHT / 2)

// The heap block an accelerated upload's stack runs in, and the stack's top within it
#define GFX_UPLOAD_STACK_SIZE 0x2000
#define GFX_UPLOAD_STACK_TOP 0x1F00

// The semi-transparency rate bits of a texture page word
#define GFX_TPAGE_ABR_MASK 0x60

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

extern void GfxFlushImageList(void);
extern void GfxFreeWorkBuffers(void);
extern void GfxLineScrollFree(LineScroll* pLineScroll);
extern LineScroll* GfxLineScrollInitialize(LineScroll* pLineScroll, s16 x, s16 y, s16 modulus, s16 width, s16 numLines, s16 destX, s16 destY, s8* pSpeeds );
extern void GfxLineScrollUpdate(LineScroll* pLineScroll);
extern void GfxLoadClutsAccelerated(u8* pData, int x, u16 y);
extern GfxQuadBanks* GfxPanoramaCreate(s32 vramX, s32 vramY, s32 imageWidth, s32 imageHeight, s32 clutX, s32 clutY, s32 colorMode, s32 repeatsPerTurn, VECTOR* pPlacement, u8* pColors, s16 floorScale, s16 shrinkDistance, s16 shrinkStart);
extern void GfxQueueImageTransfer(u_long* addr, int x, int y, int width, s16 height);
extern void GfxQueueSpriteTileData(void* pData);
extern void GfxResetWorkLists(void);
extern void GfxSetBaseMatrix(MATRIX* matrix);
extern void GfxSetCurrentOT(u_long* ot);
extern void GfxSetRenderContext(int context);
extern void GfxShadeColorsTowards(s32 count, u16* pSrc, u16* pSrc2, u16* pDst, s32 redBias, s32 greenBias, s32 blueBias, s32 mode, s32 depth);

extern s32 g_GfxOTDepthShift;
extern u8 g_GfxSpritesUseBaseMatrix;
extern u8 g_SystemBackdropColor[3];
extern s32 g_SystemSemiTransMode;

// Each returns the number of records of the dirent; the quads are built from it.
extern s32 MenuResourceBuildRotatedPolys(MenuResourceDirectory* dir, u32 index, POLY_FT4* pPrims, s32 context, u16 x, u16 y, u16 scaleX, u16 scaleY, u16 angle);
extern s32 MenuResourceBuildMirroredPolys(MenuResourceDirectory* dir, u32 index, POLY_FT4* pPrims, s32 context, s32 posX, s32 posY, s32 size, s32 flipHorizontal, s32 flipVertical);

extern void GraphicsDrawPauseLetters(int x, int y);

#endif
