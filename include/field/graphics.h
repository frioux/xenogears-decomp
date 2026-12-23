#ifndef _XENO_FIELD_GRAPHICS_H
#define _XENO_FIELD_GRAPHICS_H

#include "psyq/libgpu.h"
#include "system/graphics.h"

typedef struct {
    DR_MODE drModes[0x21][2];
    SPRT sprites[0x21][2];
} SpriteList;

typedef struct {
    DR_MODE drModes[0x10][2];
    SPRT sprites[0x10][2];
} SpriteList2;

typedef struct {
    DR_MODE drModes[5][2];
    SPRT sprites[5][2];
} SpriteList3;


typedef struct {
    DR_MODE drModes[5][2];
    RECT rects[5][2];
    POLY_FT4 polys[5][2];
} PolyList2;

// FieldScriptScreenImageHandler passes ints and declares it for itself
extern void FieldLoadTIMWithClut(u_long* pTimData, short x, short y, short clutX, short clutY, short clutWidth, short clutHeight);

// Where each sprite id's texture and CLUT sit in VRAM; the first 0x100 bytes of the scene file
typedef struct {
    /* 0x0 */ u16 texX;
    /* 0x2 */ u16 texY;
    /* 0x4 */ u16 clut;
    /* 0x6 */ s16 clutLoaded;
} FieldSpritePlacement; // Size: 0x8

#define FIELD_LINE_SCROLL_MAX 32

typedef struct {
    /* 0x0   */ s16 numLineScrolls;
    /* 0x2   */ s16 unk2;
    /* 0x4   */ LineScroll* pLineScrolls[FIELD_LINE_SCROLL_MAX];
    /* 0x84  */ u8* pDatas[FIELD_LINE_SCROLL_MAX];
    /* 0x104 */ s16 lengths[FIELD_LINE_SCROLL_MAX];
} LineScrollTable; // Size: 0x144

extern FieldSpritePlacement g_FieldSpritePlacements[];
extern LineScrollTable g_FieldLineScrolls;

#endif
