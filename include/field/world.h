#ifndef _XENO_FIELD_WORLD_H
#define _XENO_FIELD_WORLD_H

#include "field/main.h"
#include "field/actor.h"
#include "field/camera.h"

// One directional light, as func_80030A30 takes it
typedef struct {
    /* 0x0  */ s32 vx;
    /* 0x4  */ s32 vy;
    /* 0x8  */ s32 vz;
    /* 0xC  */ s16 r;
    /* 0xE  */ s16 g;
    /* 0x10 */ s16 b;
    /* 0x12 */ s16 pad12;
} FieldLight; // Size: 0x14

// Walkmesh triangle record of the walkmesh file
typedef struct {
    /* 0x0 */ s16 v0;
    /* 0x2 */ s16 v1;
    /* 0x4 */ s16 v2;
    /* 0x6 */ s16 n0; // Neighbour across the v0-v1 edge
    /* 0x8 */ s16 n1; // ... across v1-v2
    /* 0xA */ s16 n2; // ... across v2-v0
    /* 0xC */ u8 material;
    /* 0xD */ s8 stepHeight;
} FieldWalkmeshTriangle; // Size: 0xE

// The walkmesh file the loader decompresses and the pointers into it
typedef struct {
    /* 0x00 */ void* pFile;
    /* 0x04 */ void* pSpriteData;
    /* 0x08 */ u32* pMaterialFlags;
    /* 0x0C */ FieldWalkmeshTriangle* pTriangles[4];
    /* 0x1C */ SVECTOR* pVertices[4];
    /* 0x2C */ s32 numTriangles[4]; // Triangles in each walkmesh
    /* 0x3C */ s16 triCount; // Walkmeshes in the file plus one
} FieldWalkmesh; // Size: 0x40

// The sprite blob g_FieldSpriteData points at: one s32 offset per sprite, measured from the
// blob's own start, so the first sprite sits at offsets[0] (0x4).
typedef struct {
    /* 0x0 */ s32 unk0;
    /* 0x4 */ s32 offsets[1];
} FieldSpriteDataBlob;

// ActorData's words at 0x130/0x134 as the bitfields the sprite setup reads
typedef struct {
    u8 unk0[0x130];
    u32 clutSource0 : 9;
    u32 clutRow1 : 10;
    u32 clutSource1 : 9;
    u32 modelKind : 2;
    u32 unk130_30 : 2;
    u32 clutIndex : 4;
    u32 unk134_4 : 1;
} ActorSpriteBitsView;

#define ACTOR_BITS(p) ((ActorSpriteBitsView*)(p))

// The field's camera, scene, lights, actors and walkmesh are ONE object in the original.
// Retail derives the address of one member from another's across the whole range (eye vectors
// from the scene's view matrix, the actor list from the scene's matrices, camera state from
// &interpolation), which cc1 only does inside one symbol; and a member read is reloaded after
// a store through a pointer, as every use of `actors` and `walkmesh.triCount` is.
typedef struct {
    /* 0x000 */ VECTOR eye; // Camera vectors are 16.16
    /* 0x010 */ VECTOR at;
    /* 0x020 */ VECTOR up;
    /* 0x030 */ VECTOR eye2; // Where eye is moving to
    /* 0x040 */ VECTOR at2; // Where at is moving to
    /* 0x050 */ VECTOR up2;
    /* 0x060 */ VECTOR shakeOffset; // Added to eye and at when the view matrix is built
    /* 0x070 */ VECTOR atMovementFrom;
    /* 0x080 */ VECTOR atMovementTo;
    /* 0x090 */ VECTOR eyeMovementFrom;
    /* 0x0A0 */ VECTOR eyeMovementTo;
    /* 0x0B0 */ FieldCameraState scriptedCamera;
    /* 0x0BC */ u16 camMovementFlags; // FIELD_CAMERA_*_MOVEMENT_ACTIVE
    /* 0x0BE */ s16 atMovementDuration;
    /* 0x0C0 */ VECTOR atMovementCurrent;
    /* 0x0D0 */ VECTOR atMovementDelta;
    /* 0x0E0 */ s16 eyeMovementDuration;
    /* 0x0E2 */ undefined16 padE2;
    /* 0x0E4 */ VECTOR eyeMovementCurrent;
    /* 0x0F4 */ VECTOR eyeMovementDelta;
    /* 0x104 */ CameraInterpolation camInterpolation;
    /* 0x110 */ FieldScene scene;
    /* 0x244 */ s32 worldScale;
    /* 0x248 */ FieldLight lights[3];
    /* 0x284 */ s16 ambientR;
    /* 0x286 */ s16 ambientG;
    /* 0x288 */ s16 ambientB;
    /* 0x28A */ undefined16 pad28A;
    /* 0x28C */ s32 numActors;
    /* 0x290 */ FieldActor* actors;
    /* 0x294 */ void* pModelFile;
    /* 0x298 */ FieldWalkmesh walkmesh;
} FieldWorld; // Size: 0x2D8 up to the last member any code touches

extern FieldWorld g_FieldWorld __asm__("g_CameraEye");

// The names splat's symbols give the members. A .c file that includes this header must not
// declare any of them itself; one that does not still sees the separate externs.
#undef g_FieldActors
#define g_CameraEye (g_FieldWorld.eye)
#define g_CameraAt (g_FieldWorld.at)
#define g_CameraUp (g_FieldWorld.up)
#define g_CameraEye2 (g_FieldWorld.eye2)
#define g_CameraAt2 (g_FieldWorld.at2)
#define g_FieldCameraShakeOffset (g_FieldWorld.shakeOffset.vx)
#define g_FieldCameraShakeOffsetY (g_FieldWorld.shakeOffset.vy)
#define g_FieldCameraShakeOffsetZ (g_FieldWorld.shakeOffset.vz)
#define g_CamAtMovementFrom (g_FieldWorld.atMovementFrom)
#define g_CamAtMovementTo (g_FieldWorld.atMovementTo)
#define g_CamEyeMovementFrom (g_FieldWorld.eyeMovementFrom)
#define g_CamEyeMovementTo (g_FieldWorld.eyeMovementTo)
#define g_FieldScriptedCamera (g_FieldWorld.scriptedCamera)
#define g_FieldCameraMode (g_FieldWorld.scriptedCamera.mode)
#define g_CamInterpolationRate (g_FieldWorld.scriptedCamera.circleScale)
#define g_CamMovementFlags (g_FieldWorld.camMovementFlags)
#define g_CamAtMovementDuration (g_FieldWorld.atMovementDuration)
#define g_CamAtMovementCurrent (g_FieldWorld.atMovementCurrent)
#define g_CamAtMovementDelta (g_FieldWorld.atMovementDelta)
#define g_CamEyeMovementDuration (g_FieldWorld.eyeMovementDuration)
#define g_CamEyeMovementCurrent (g_FieldWorld.eyeMovementCurrent)
#define g_CamEyeMovementDelta (g_FieldWorld.eyeMovementDelta)
#define g_CamInterpolation (g_FieldWorld.camInterpolation)
#define g_Scene (g_FieldWorld.scene)
#define g_WorldScale (g_FieldWorld.worldScale)
#define g_FieldNumActors (g_FieldWorld.numActors)
#define g_FieldActors (g_FieldWorld.actors)
#define g_FieldModelFile (g_FieldWorld.pModelFile)
#define g_FieldWalkmesh (g_FieldWorld.walkmesh)
#define g_FieldSpriteData (g_FieldWorld.walkmesh.pSpriteData)
#define g_FieldWalkmeshMaterialFlags (g_FieldWorld.walkmesh.pMaterialFlags)
#define g_FieldWalkmeshTriangles (g_FieldWorld.walkmesh.pTriangles)
#define g_FieldWalkmeshVertices (g_FieldWorld.walkmesh.pVertices)
#define g_FieldWalkmeshTriCount (g_FieldWorld.walkmesh.triCount)

#endif
