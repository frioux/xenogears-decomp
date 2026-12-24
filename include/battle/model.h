#ifndef _XENO_BATTLE_MODEL_H
#define _XENO_BATTLE_MODEL_H

#include "common.h"
#include "psyq/libgte.h"
#include "psyq/libgpu.h"
#include "system/graphics.h"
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

#define BATTLE_LIGHT_COUNT 2

extern BattleLight g_BattleLights[];
extern ModelMesh g_BattleMeshSlots[]; // a slot is free while its pParts is NULL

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

// A 12-byte primitive the backdrop only ever chains into the ordering table; the
// caller fills its two code words in.
typedef struct {
    /* 0x0 */ u_long tag;
    /* 0x4 */ u_long code[2];
} BattleBackdropOtPrim; // Size: 0xC

// What BattleDrawScrollingBackdrop raises over a part: the scrolling texture grid it projects the
// vertices of, and the primitives that frame it. The quads come in pairs per bank and
// the flat/gradient ones carry their y coordinates from the projected corners, so the
// caller only has to fill in the x's.
typedef struct {
    /* 0x000 */ s16 scrollX; // advanced by scrollStepX every frame; the texture grid slides with it
    /* 0x002 */ s16 scrollY;
    /* 0x004 */ s16 scrollStepX;
    /* 0x006 */ s16 scrollStepY;
    /* 0x008 */ s16 texPeriod; // the texture is one tile of texPeriod square texels, tiled
    /* 0x00A */ s16 heightOffset; // subtracted from the eye's y before the grid is placed
    /* 0x00C */ s16 farScale; // 8-bit scale of the corner that faces away
    /* 0x00E */ s16 nearScale; // 8-bit scale of the corner that faces the camera
    /* 0x010 */ s16 geomScreen;
    /* 0x012 */ s16 pitchScale;
    /* 0x014 */ s16 unk14;
    /* 0x016 */ s16 topY;
    /* 0x018 */ s16 faceScale; // 12-bit scale of the normal offset that gives the corners
    /* 0x01A */ u8 pad1A[0x2];
    /* 0x01C */ CVECTOR colors[2]; // the two the frame quads are built from
    /* 0x024 */ BattleBackdropOtPrim otPrims[4];
    /* 0x054 */ SVECTOR verts[9][9]; // the grid; one row and one column more than the quad count
    /* 0x2DC */ POLY_FT4 quads[2 * 64];
    /* 0x16DC */ POLY_F4 flatQuads[4];
    /* 0x173C */ POLY_G4 gradQuads[4];
} BattleBackdrop; // Size: 0x17CC

extern BattleBackdrop *g_BattleBackdropData;

extern GfxQuadBanks *g_BattleStageQuadBanks[2];

// One frame of a battle model, as BattleGetFrame hands it out: a header of
// self-relative (offset, count) pairs into the same allocation (addresses once
// BattleResolveFramePointers has copied it to g_BattleCurrentModelFrame), then the flags
// word that records whether the part scales are already applied.
typedef struct {
    /* 0x00 */ s32 vertexOffset; // byte offset of the vertex array, from here
    /* 0x04 */ s32 partCount;
    /* 0x08 */ s32 normalsOffset; // byte offset of the part normal table, from here
    /* 0x0C */ u32 unkC;
    /* 0x10 */ s32 primsOffset; // byte offset of the primitive packet array
    /* 0x14 */ s32 primCount;
    /* 0x18 */ u32 flags; // BATTLE_MODEL_FLAG_VERTICES_SCALED once the scales are applied
} BattleModelFrame; // Size: 0x1C

extern BattleModelFrame g_BattleCurrentModelFrame[];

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
extern void BattleSetActorAnimation(u16 actorSlot, u16 actorMask, s32 animId);
extern void BattleQueueActorCommandPreservingSelection(u16 actorSlot, u16 actorMask, s32 animId);

extern u8 BattleClampScaledByte(s16 factor, s16 value, s32 base);
extern s32 BattleGetActorHeight(s32 slot);
extern void BattleAllocateTrails(BattleActor *pActor);
extern void BattleSetActorDefaultAnimation(s32 slot, u16 animation);
extern void BattleStartOrQueueAnimation(BattleActor *pActor, BattleActor *pSource, BattleBlockPool *pPool, s32 animId);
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
// The camera values g_BattleCameraTweens interpolates, one block each: the seven an orbit is
// built from, then the look-at point and the eye. An orbit tween also names one as its start.
#define BATTLE_TWEEN_START_YAW 0
#define BATTLE_TWEEN_START_LOOK_AT_YAW 1
#define BATTLE_TWEEN_START_PITCH 2
#define BATTLE_TWEEN_START_DISTANCE 3
#define BATTLE_TWEEN_START_LOOK_AT_DISTANCE 4
#define BATTLE_TWEEN_START_LOOK_AT_HEIGHT 5
#define BATTLE_TWEEN_START_HEIGHT 6
#define BATTLE_TWEEN_SLOT_LOOK_AT 7
#define BATTLE_TWEEN_SLOT_EYE 8
// g_BattleCameraTweenStatus bits, for the blocks tagged g_BattleCameraTweenTag.
#define BATTLE_CAMERA_TWEEN_STATUS_RUNNING 0x1
#define BATTLE_CAMERA_TWEEN_STATUS_FINISHED 0x2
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

extern s32 BattleApplyKeyframeFrame(BattleSprite* pSprites, s16* pFrame);
extern void BattleDrawModelPrims(BattleModelFrame *pFrame, u8 *pDst, u_long *pOT, s32 flags, s32 depthBias, s32 blendMode);
extern void BattleDrawScrollingBackdrop(BattleBackdrop *pArg, SVECTOR *pEye, SVECTOR *pLookAt, MATRIX *pMatrix, u_long *pOt, s32 index);
extern void BattleDrawStageModel(ModelMesh *pMesh, BattleSprite *pSkeleton, MATRIX *pMatrix, s32 unusedLight, s32 unused, u_long *pOt, s32 packetIndex, s32 otIndex);
extern void BattleExpandModelPrims(BattleModelFrame *pFrame, u8 *pDst, s32 mode, u8 shadeTex);
extern s32 BattleFindGroundTriangle(s32 pPoint, s32 startIndex, s32 depth);
extern void BattleFreeActorBuffer(BattleActor *pActor);
extern void BattleFreeModelMesh(ModelMesh* pList, s32 freeLight);
extern void BattleFreeModelSkeleton(BattleSprite* pSprites);
extern void BattleFreeTextureAnimation(LibGearTextureAnimation *pImage);
extern s32 BattleGetActorActionEntry(BattleActor *pActor, u32 id, s32 *pOut);
extern s32 BattleGetActorRadius(s32 slot);
extern s32 BattleGetPrimitiveBufferSize(BattleModelFrame *pFrame);
extern BattleBlockPool*BattleInitializeJointObjectPool(BattleBlockPool* pPool, s32 count);
extern BattleSprite*BattleInitializeSkeleton(ModelMesh* pMesh, ModelJointEntry* pEntries, s32 packetIndex, s32 hasTexture, s16 texX, s16 texY, s16 clutX, s16 clutY);
extern void BattleModelScaleVertices(BattleModelFrame *pFrame, s32 shift);
extern void BattleProjectPointOntoTriangle(SVECTOR *pBase, SVECTOR *pA, SVECTOR *pB, SVECTOR *pOut, VECTOR *pNormal);
extern void BattlePushActorOutOfCircles(void *actor);
extern void BattleReleaseCameraTweens(s32 pPool);
extern void BattleResetActorScriptState(BattleActor *pActor, BattleBlockPool *pPool, s32 actionTable, s32 actionTableLow);
extern s32 BattleResolveTargetSlot(BattleActor *pActor, u32 id, u16 *pOut);
extern void BattleSetClearColorPointers(s32 sourceA, s32 sourceB);
extern s32 BattleSetupKeyframeObjects(BattleBlockPool* pPool, BattleSprite* pSprites, u16* pFrame, u32 flags, s32 tagArg);
extern s32 BattleSetupKeyframeObjectsKeepPose(BattleBlockPool* pPool, BattleSprite* pSprites, u16* pFrame, u32 flags, s32 tagArg);
extern s32 BattleSetupPoseTween(BattleBlockPool* pPool, BattleSprite* pSprites, s16* pFrame, u32 frames, u32 absolute, u32 blockFlags, s32 tagArg);
extern void BattleUpdateAndDrawActors(MATRIX *pViewMatrix, MATRIX *pLightMatrix, u_long *pOt, s32 quadIndex);
extern s32 BattleUpdateJointObjects(BattleBlockPool* pPool, ModelJoint* pSkeleton, u32 objectType, s32 scale);
extern s32 BattleUpdateTextureAnimation(LibGearTextureAnimation *pImage, s32 frameStep);
extern s16 g_BattleCameraTweenDistance;
extern s16 g_BattleCameraTweenLookAtDistance;
extern s16 g_BattleCameraTweenLookAtYaw;
extern s16 g_BattleCameraTweenPitch;
extern s16 g_BattleCameraTweenYaw;
extern u16 g_BattleHighlightedSlotMask;
extern u8 *g_BattlePrimCursor;

// BattleCreateActor flags.
#define BATTLE_CREATE_SHARED_MODEL 0x1     // the model and its textures are already loaded
#define BATTLE_CREATE_KEEP_MODEL_BUFFER 0x2 // no trimmed copy of the model file is made
#define BATTLE_CREATE_RESOLVED_PARTS 0x4   // the part file's offsets are already pointers
#define BATTLE_CREATE_SCENERY 0x40         // the stage: no actor script or skeleton textures
#define BATTLE_CREATE_NO_MODEL_SOURCE 0x80

// What a saved primitive's code byte and colour flag select: bit 2 asks for a
// texture coordinate per vertex, bit 3 for four vertices instead of three, bit 4
// for a colour per vertex, and 0x100 marks a record that carries no colours and
// takes the flat 0x80 instead. Each combination is one of the eight POLY_*
// packets.
#define BATTLE_PRIM_KIND_MASK 0x1C
#define BATTLE_PRIM_TEXTURED 0x004
#define BATTLE_PRIM_QUAD 0x008
#define BATTLE_PRIM_GOURAUD 0x010
#define BATTLE_PRIM_NO_COLORS 0x100

extern BattleBlock* BattleAllocJointObject(BattleBlockPool* pPool);
extern void BattleBlendColorMatrix(LibGearTextureAnimation *pImage, s16 scale);
extern void BattleFadeColorMatrix(LibGearTextureAnimation *pImage, s16 scale);
extern s32 BattlePushCameraOutOfActors(u16 *pTarget, u16 *pPoint);
extern void BattleReleaseSkeletonObjects(BattleBlockPool* pPool, BattleSprite* pSprites);

extern void BattleShadeModelPrims(BattleModelFrame *pFrame, u8 *pDst, u8 *pDstCopy, s32 addR, s32 addG, s32 addB);

#endif
