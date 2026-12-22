#ifndef _XENO_BATTLE_MODEL_H
#define _XENO_BATTLE_MODEL_H

#include "common.h"
#include "psyq/libgte.h"
#include "psyq/libgpu.h"
#include "battle/actor.h"

// The 3D actors: skeletons, meshes, textures, trails, camera tweens (misc21-25).
// Declarations two or more units agree on; a unit whose own declaration differs keeps it.
// The battle overlay carries its own build of lib_gear, so the records only the renderer keeps
// (trail quads, cloths, lights, meshes, texture animations) are that library's types.

// A place the stage's camera can stand at, or an actor can be sent to.
typedef struct {
    /* 0x0 */ SVEC target; // what a camera at this place looks at
    /* 0x6 */ SVEC eye;
} BattleStageCamera; // Size: 0xC

typedef struct {
    /* 0x0 */ u16 x0;
    /* 0x2 */ u16 z0;
    /* 0x4 */ u16 x1;
    /* 0x6 */ u16 z1;
} BattleStageArea; // Size: 0x8

// The stage's streamed data (g_BattleStageData).
typedef struct {
    /* 0x000 */ u8 unk0[0x100];
    /* 0x100 */ BattleStageArea areas[1]; // indexed with a slot's area
    /* 0x108 */ u8 unk108[0x23C];
    /* 0x344 */ s16 modelScale; // scales the actors created on the stage and the distances their scripts give
    /* 0x346 */ u8 unk346[0x2];
    /* 0x348 */ s16 blockPoolSize; // size passed to BattleInitializeJointObjectPool
    /* 0x34A */ s16 trailPoolSize; // size passed to BattleInitializeTrailPool
    /* 0x34C */ s16 maxX; // the bounds actors and the camera are kept in
    /* 0x34E */ s16 minX;
    /* 0x350 */ s16 minZ;
    /* 0x352 */ s16 maxZ;
    /* 0x354 */ u8 unk354[0xB];
    /* 0x35F */ u8 soundMode;
    /* 0x360 */ u8 unk360[0x114];
    /* 0x474 */ u8 backColorRed; // the colour SetBackColor is given
    /* 0x475 */ u8 backColorGreen;
    /* 0x476 */ u8 backColorBlue;
    /* 0x477 */ u8 unk477[0x1];
    /* 0x478 */ u8 spriteColorRed; // the colour the actor's screen quads are drawn in
    /* 0x479 */ u8 spriteColorGreen;
    /* 0x47A */ u8 spriteColorBlue;
    /* 0x47B */ u8 unk47B[0x1];
    /* 0x47C */ BattleStageCamera cameras[9]; // the first is where the battle camera starts
} BattleStageData; // Size: 0x4E8

extern BattleStageData *g_BattleStageData;

// One triangle of the stage's ground mesh.
typedef struct {
    /* 0x0 */ s16 vertexIndex0; // the triangle's three vertices, indexes into g_BattleTriangleVertices
    /* 0x2 */ s16 vertexIndex1;
    /* 0x4 */ s16 vertexIndex2;
    /* 0x6 */ s16 neighborIndex0; // the triangles across its three edges, searched in this order; negative = none
    /* 0x8 */ s16 neighborIndex1;
    /* 0xA */ s16 neighborIndex2;
    /* 0xC */ u8 unkC;
    /* 0xD */ u8 visitStamp; // set to g_BattleTriangleVisitStamp once the triangle was tested
} BattleTriangle; // Size: 0xE

extern BattleTriangle *g_BattleTriangles;
extern SVECTOR *g_BattleTriangleVertices;

// One light of the battle scene. A light that follows an actor's joint is placed at offset in that
// joint's space, any other at offset itself.
typedef struct {
    /* 0x00 */ u16 x;
    /* 0x02 */ u16 y;
    /* 0x04 */ u16 z;
    /* 0x06 */ s16 strength; // zero = the light is off
    /* 0x08 */ SVECTOR offset;
    /* 0x10 */ s16 actorSlot; // negative = the light stands on its own
    /* 0x12 */ s16 jointIndex;
} BattleLight; // Size: 0x14

extern BattleLight g_BattleLights[];
extern ModelMesh g_BattleMeshSlots[]; // a slot is free while its pParts is NULL

// An archive ResolveArchiveEntryPointers has turned into pointers: a count, then the entries.
typedef struct {
    /* 0x0 */ u32 count;
    /* 0x4 */ void *entries[6];
} BattleActorFile; // Size: 0x1C

// Opcode 1 of a step script: start one of the actor's sprite animations at a point of its model.
typedef struct {
    /* 0x00 */ s16 frame;
    /* 0x02 */ u8 opcode;
    /* 0x03 */ u8 animIndex;
    /* 0x04 */ u8 targetFlags; // the BattleIsActorResultAllowed bits; 0x80 places it on the first actor in the mask
    /* 0x05 */ u8 partIndex;
    /* 0x06 */ u16 offsetX;
    /* 0x08 */ u16 offsetY;
    /* 0x0A */ u16 offsetZ;
    /* 0x0C */ u8 groundMode; // low 7 bits: 1 = the actor's ground height, 2 = the stage's point
    /* 0x0D */ u8 isDirectionAbsolute;
    /* 0x0E */ s16 direction;
    /* 0x10 */ s16 scale;
    /* 0x12 */ u8 useSecondPackage;
    /* 0x13 */ u8 followPart; // non-zero: the sprite keeps following that part
} BattleStepAnimCommand; // Size: 0x14

extern s32 BattleComputeJointMatrices(BattleSprite* pSprites, s32 scale);
extern s32 BattleComputeScaledJointMatrices(BattleSprite* pSprites, s32 scale);
extern void BattleDrawActor(BattleActor* pActor, MATRIX* pViewMatrix, MATRIX* pLightMatrix, s32 flags,
                            s32 texParam, u_long* pOt, s32 quadIndex);

extern s32 BattleAllocTrailQuad(LibGearTrailPool *pPool, s16 semiTrans);
extern LibGearTrailPool *BattleInitializeTrailPool(LibGearTrailPool *pPool, s32 count);
extern void BattleFreeTrailPool(LibGearTrailPool *pPool);
extern void BattleRenderTrailQuads(LibGearTrailPool *pPool, MATRIX *pMatrix, s32 step, u_long *pOt, s32 packet);
extern s16 BattleInterpolateSine(s16 angle, s16 divisor, s16 base);
extern s16 BattleInterpolateRise(s16 angle, s16 divisor, s16 base);
extern s16 BattleInterpolateFall(s16 angle, s16 divisor, s16 base);
extern s16 BattleInterpolateFallClamped(s16 angle, s16 divisor, s16 base);
extern void BattleTransformLights(BattleActor **ppActors);
extern void BattleDrawScene(MATRIX *pMatrix, MATRIX *pLight, s32 unused, u_long *pOt, s32 packetIndex,
                            SVECTOR *pEye, SVECTOR *pLookAt, s32 otIndex);
extern void BattleFreeSceneResources(void);
extern s32 BattleFindTriangleContainingPoint(SVECTOR *pPoint);
extern s32 BattleProjectPointOntoIndexedTriangle(s32 pPoint, s32 index, s32 pNormal);

extern s32 BattleTestPointInTriangle(SVECTOR *pBase, SVECTOR *pA, SVECTOR *pB, SVECTOR *pC);
extern void BattleInitColorTintTable(void);
extern void BattleSetColorTint(s32 tintIndex, s32 mode, s32 weight, s32 red, s32 green, s32 blue);
extern void BattleApplyStageColorTints(void);
extern void BattleFreeColorTint(void);
extern void BattleInitActorSystem(void);
extern void BattleLoadActorFiles(s32 slot);
extern void BattleLoadArchiveFilePair(s32 pairIndex);
extern void BattleCreateActorFromArchive(s32 actorSlot, s16 textureX, s16 textureY, s16 clutX, s16 clutY);
extern void BattleFreeAllActors(void);
extern void BattleFreeActor(s32 actorSlot);
extern void BattleSetActorAnimation(u16 actorSlot, u16 actorMask, void *command);

extern u8 BattleClampScaledByte(s16 factor, s16 value, s32 base);
extern s32 BattleGetActorHeight(s32 slot);
extern void BattleAllocateTrails(BattleActor *pActor);
extern void BattleSetActorDefaultAnimation(s32 slot, u16 command);
extern void BattleSetActorDrawEnabled(u32 value);
extern void BattleSwapActorSlots(s32 slotA, s32 slotB);
extern s32 BattleStepActorAnimation(BattleActor *pActor, BattleBlockPool *pPool, s32 frames, u8 *quadIndex,
                                    s32 stepIncrement);
extern void BattleUpdateActorAttachment(BattleActor *pActor);

extern s16 BattleProjectOntoAxis(s32 *pAxis, VECTOR *pV0, VECTOR *pV1, s32 divisor);
extern s32 BattleFindFirstActorInMask(void);
extern void BattleSnapActorToGround(BattleActor *pActor);
extern void BattleClearCameraTweens(void);
extern void BattlePushActorOutOfCircle(s32 index, s32 x, s32 z, s32 dist);
extern s32 BattleIsActorResultAllowed(s32 slot, s32 mask);
extern void BattleWaitAndFreeActorBuffers(void);
extern void BattleRemoveOtherPartyActors(s32 slot);

extern u8 g_BattleCameraScriptSuppressed;
extern u8 g_BattleActorDrawEnabled;
extern u8 g_BattleCameraTweenTag;
extern u8 g_BattleCameraTweenStatus;
extern u8 g_BattleCameraTweenSnap;
extern u16 g_BattleCameraTweenHeight;
extern u16 g_BattleCameraTweenLookAtHeight;
extern s32 g_BattlePrimCount;
extern LibGearTrailPool g_BattleTrailQuadPool;
extern BattleBlockPool g_BattleBlockPool;
extern u8 g_BattleActorShadowsEnabled;
extern u8 g_BattleCameraTweensActive;
extern u16 g_BattleCommandActorMask;
extern s32 g_BattleActorStepIncrement;
extern MATRIX *g_BattleColorMatrix;
extern s32 g_BattleTriangleCount;
extern u8 g_BattleStageIndex;
extern u16 g_BattleQueuedStageFileIndex;
extern s16 g_BattleClothSwayStrength;

#endif
