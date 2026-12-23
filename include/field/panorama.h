#ifndef _XENO_FIELD_PANORAMA_H
#define _XENO_FIELD_PANORAMA_H

#include "common.h"
#include "psyq/libgte.h"
#include "system/graphics.h"

// The image and layout arguments of GfxPanoramaCreate, which builds the panorama's quad banks
typedef struct {
    /* 0x00 */ s16 imageX; // VRAM position of the panorama image
    /* 0x02 */ s16 imageY;
    /* 0x04 */ s16 panoramaWidth; // The image wraps at this width
    /* 0x06 */ s16 panoramaHeight;
    /* 0x08 */ s16 clutX;
    /* 0x0A */ s16 clutY;
    /* 0x0C */ s16 colorMode; // GetTPage texture color mode
    /* 0x0E */ s16 repeatsPerTurn; // Times the image scrolls past in a full turn of the camera
    /* 0x10 */ VECTOR horizon; // vy: its height, vz: its distance; a negative vz reverses the scroll
} FieldPanoramaConfig; // Size: 0x20

// The flat colors above and below the image, and how it zooms with distance
typedef struct {
    /* 0x00 */ u8 skyR;
    /* 0x01 */ u8 skyG;
    /* 0x02 */ u8 skyB;
    /* 0x03 */ u8 pad3;
    /* 0x04 */ u8 horizonR; // The ground gradient runs from the horizon color to the ground color
    /* 0x05 */ u8 horizonG;
    /* 0x06 */ u8 horizonB;
    /* 0x07 */ u8 pad7;
    /* 0x08 */ u8 groundR;
    /* 0x09 */ u8 groundG;
    /* 0x0A */ u8 groundB;
    /* 0x0B */ u8 padB;
    /* 0x0C */ s16 gradientScale; // 8.8: how far out the lower edge of the ground gradient lies
    /* 0x0E */ s16 zoomStepDistance; // Camera distance per 1/256 of zoom; 0 turns zooming off
    /* 0x10 */ s16 zoomStartDistance;
} FieldPanoramaParams; // Size: 0x12

// The panorama backdrop. FieldSaveStateToSaveBlock saves the whole record for the world map in one copy.
typedef struct {
    /* 0x00 */ GfxQuadBanks* pQuadBanks;
    /* 0x04 */ FieldPanoramaConfig config;
    /* 0x24 */ FieldPanoramaParams params;
    /* 0x36 */ s16 isEnabled;
} FieldPanorama; // Size: 0x38

extern FieldPanorama g_FieldPanorama;

// Shared by several field units
extern s32 g_FieldPanoramaSuppressed;

#endif
