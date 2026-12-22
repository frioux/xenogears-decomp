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
extern s32 BattleStepActorAnimation(BattleActor *pActor, u8 *pPool, s32 frames, u8 *quadIndex,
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
extern u8 g_BattleBlockPool[];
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
