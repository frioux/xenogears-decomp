#ifndef _XENO_FIELD_MAIN_H
#define _XENO_FIELD_MAIN_H

#include "psyq/libgpu.h"
#include "psyq/libgte.h"

#define setRGB(obj, _color) obj.r0 = obj.g0 = obj.b0 = _color

#define SCREEN_WIDTH 320U
#define SCREEN_HEIGHT 224U

#define FIELD_OT_MAX_SIZE 4096
#define FIELD_ANGLE_MASK 0xFFF // a field angle is a 4096-step turn
#define FIELD_ANGLE_HALF_TURN 0x800 // opposite facing in the same 4096-step turn

// FieldScene.flags
#define FIELD_SCENE_INTERPOLATING_SCREEN_Z 0x10
// Bits of FieldScene.flags: an encounter is pending / a random encounter is armed
#define FIELD_SCENE_ENCOUNTER_FLAG 0x8000
#define FIELD_SCENE_RANDOM_ENCOUNTER_FLAGS 0xC000

typedef struct {
    // There could potentially be more fields to the struct here

    /* 0x0   */ MATRIX viewMatrix;
    /* 0x20  */ MATRIX camRotationMatrix;
    /* 0x40  */ SVECTOR camRotation;
    /* 0x48  */ s32 flags; // Random encounters, scene reloads and the scene interpolations below
    /* 0x4C  */ s16 scrollLimits[4]; // Scroll limits, set by script and by the field file
    /* 0x54  */ SVECTOR sceneAngle;
    /* 0x5C  */ s32 sceneAngleStep; // 16.16 step added to sceneAngleCurrent per frame
    /* 0x60  */ s32 sceneAngleCurrent; // 16.16 sceneAngle.vy; sceneAngleYTarget is reached when it ends
    /* 0x64  */ u_char dollySet;
    /* 0x65  */ u_char dollyStop;
    /* 0x66  */ s16 sceneAngleFrames; // Scene angle interpolation frames left
    /* 0x68  */ u_int sceneScrZ;
    /* 0x6C  */ s16 sceneDIP;
    /* 0x6E  */ s16 sceneScale;
    /* 0x70  */ s16 sceneDIPFrames; // Scene DIP interpolation duration
    /* 0x72  */ undefined16 pad72;
    /* 0x74  */ s32 sceneDIPCurrent; // 16.16 sceneDIP, stepped by sceneDIPStep
    /* 0x78  */ s32 sceneDIPStep; // Scene DIP interpolation delta per frame
    /* 0x7C  */ u_long sceneAngleYTarget; // sceneAngle.vy the angle interpolation ends on
    /* 0x80  */ s16 sceneScrZFrames; // Scene Z interpolation duration
    /* 0x82  */ undefined16 pad82;
    /* 0x84  */ s32 sceneScrZCurrent; // 16.16 sceneScrZ, stepped by sceneScrZStep
    /* 0x88  */ s32 sceneScrZStep; // Scene Z interpolation delta per frame
    /* 0x8C  */ s16 sceneScaleFrames; // Scene scale interpolation duration
    /* 0x8E  */ undefined16 pad8E;
    /* 0x90  */ s32 sceneScaleCurrent; // 16.16 sceneScale, stepped by sceneScaleStep
    /* 0x94  */ s32 sceneScaleStep; // Scene scale interpolation delta per frame
    /* 0x98  */ s16 shakeActive; // Camera shake is running
    /* 0x9A  */ s16 shakeFrames; // Shake frames left
    /* 0x9C  */ s16 shakeStopWhenFinished; // Shake was started towards 0: snap to 0 and stop when it ends
    /* 0x9E  */ undefined16 pad9E;
    /* 0xA0  */ s32 shakeAmplitudeX; // 16.16; the camera offset is rand() * its integer part
    /* 0xA4  */ s32 shakeAmplitudeY;
    /* 0xA8  */ s32 shakeAmplitudeZ;
    /* 0xAC  */ s32 shakeStepX;
    /* 0xB0  */ s32 shakeStepY;
    /* 0xB4  */ s32 shakeStepZ;
    /* 0xB8  */ s16 savedCameraDirection; // Saved by FieldScriptSaveCameraState
    /* 0xBA  */ undefined16 padBA;
    /* 0xBC  */ s32 savedSceneScrZ;
    /* 0xC0  */ s16 savedSceneDIP;
    /* 0xC2  */ undefined16 padC2;
    /* 0xC4  */ SVECTOR worldRotation;
    /* 0xCC  */ SVECTOR worldTranslation;
    /* 0xD4  */ MATRIX worldToScreenMatrix;
    /* 0xF4  */ MATRIX worldScaleMatrix; // ScaleMatrix of g_WorldScale; actor matrices are composed with it
    /* 0x114 */ MATRIX worldRotationMatrix;
} FieldScene; // Size: 0x134

typedef struct {
    /* 0x0  */ s16 x0;
    /* 0x2  */ s16 y0; // Height?
    /* 0x4  */ s16 z0;
    /* 0x6  */ s16 x1;
    /* 0x8  */ s16 y1; // Unused?
    /* 0xA  */ s16 z1;
    /* 0xC  */ s16 x2;
    /* 0xE  */ s16 y2; // Unused?
    /* 0x10 */ s16 z2;
    /* 0x12 */ s16 x3;
    /* 0x14 */ s16 y3; // Unused?
    /* 0x16 */ s16 z3;
} FieldTriggerZone; // Size: 0x18

extern FieldTriggerZone* g_pFieldTriggerZones;

extern FieldScene g_Scene;
extern int g_WorldScale;


typedef struct {
    DRAWENV drawEnvs[2];
    DISPENV dispEnv;
    u_long ot1[0x1000];
    int unk1;
    u_long ot2[0x1000];
    int unk2;
    u_long ot3[0x8];
} RenderContext;

typedef struct {
    SVECTOR vertices[4];
    POLY_FT4 polys[2];
} Quad;

typedef struct {
    short x;
    short y;
    short z;
    short w;
} SVec4;

typedef struct {
    // 0x800b11ac
    DR_MODE drawModes[10];
    
    // 0x800b1224
    RECT rects[10];

    // 0x800b1274
    POLY_FT4 polygons[10];

    // 0x800b1404
    SVECTOR vectors[20]; // Vectors for RotAverage4
} ZoomFadeEffect;

// Random assortment of control-related things
typedef struct {
    short isRandomEncountersEnabled;
    short angle; // Script control angle, added to a walkmesh material angle
    u_short controllerBtnMask;
} FieldControl;

extern FieldControl g_FieldControl;

extern ZoomFadeEffect g_FieldZoomFadeEffect;

extern int g_AnimScriptExtraTicks; // Has initialized render contexts?

#define SYSTEM_MODE_PC_HDD 0x0
#define SYSTEM_MODE_CD_ROM 0x1

extern int g_FieldSystemMode;

extern int g_FieldCurRenderContextIndex;
extern int g_FieldRenderContextUseOT2;
extern RenderContext* g_FieldCurRenderContext;
#define FIELD_RENDER_CONTEXT_COUNT 2

extern RenderContext g_FieldRenderContexts[FIELD_RENDER_CONTEXT_COUNT];

#endif
