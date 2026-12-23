#ifndef __SYSTEM_ANIMATION_H
#define __SYSTEM_ANIMATION_H

#include "system/sprite.h"
#include "psyq/libgpu.h"

#define NUM_RENDER_CONTEXTS 2

typedef void (*WorkListCallback_t)(void*);

typedef struct {
    RECT rect;
    u_long* addr;
    struct Image* pNext;
} Image;



typedef struct {
    struct WorkListEntry* pOwner; // the entry or block this one was added for
    void* pData; // handed to the callbacks: the task block, or its sprite
    WorkListCallback_t onTriggerCallback;
    WorkListCallback_t onFreeCallback;

    // Flags, shrug
    u32 taskId: 29; // from g_WorkListNextTaskId
    u32 unk10_1: 1;
    u32 unk10_2: 1;
    u32 unk10_3 : 1;

    u32 ownerTaskId: 29; // pOwner's taskId when this entry was added
    u32 clearsParentSprite: 1; // TimerWorkListClearParentSprites
    u32 keptOnOwnerRemoval: 1; // WorkListsRemoveEntriesForData skips the entry
    u32 isCounted : 1; // counted in g_NumFlaggedTimerWorkListEntries

    struct WorkListEntry* pNext;
} WorkListEntry;

typedef struct {
    WorkListEntry task1;
    WorkListEntry task2;
    SpriteData spriteData;
} AnimTask;

extern u8 g_TaskHeapAllocFlags;
extern void AnimTaskTimerTick();
extern void* g_GfxWorkBuffer2;
extern MATRIX g_GfxBaseMatrix;
extern Image* g_GfxImageList[2];
extern u_long* g_GfxCurOT;

// Defined in src/slus_006.64/system/temp2.c.
extern int g_GfxCurContext;
extern int g_GfxWorkBufferSize;
extern void* g_GfxWorkBuffers;
extern void* g_GfxCurWorkBufferEnd;
extern void* g_GfxCurWorkBuffer;
extern s16 g_BattleCatchUpFrames; // set to 0 when g_WorkListCurTimer reaches 0
extern u32 g_GfxWorkListCapacity;

extern void AnimScriptTick(SpriteData* pSpriteData);
extern void AnimTaskFree(AnimTask* pAnimTask);
extern AnimTask* AnimTaskSpawnAt(s32 index, void* pAnimFile, ActorRotation* pOffset, s32 jointTaskSize);
extern void GfxAllocateWorkBuffers(int workBufferSize, unsigned int allocFlag);
extern void SpriteAnimFrameListRemove(SpriteData* pSpriteData);
extern void SpriteApplyFrameDirTransforms(SpriteData* pSpriteData, s32 frameIndex, SpriteAnimPackage* pAnimPackage);
extern void SpriteApplyVerticalStep(SpriteData* pSpriteData);
extern void SpriteBuildFrame(SpriteData* pSpriteData, s32 animFrame, SpriteAnimPackage* pAnimPackage);
extern void SpriteDestroy(SpriteData* pSpriteData);
extern void SpriteDrawFrame(SpriteData* pSpriteData, void* pOt);
extern void SpriteDrawFrameKeepBottom(SpriteData* pSpriteData, void* pOt, void* depth);
extern void SpriteDrawFrameKeepTop(SpriteData* pSpriteData, void* pOt, void* depth);
extern void SpriteDrawModelPartsInBaseMatrix(WorkListEntry* pTask);
extern void SpriteInitFromAnimFileWithClut(SpriteData* pSpriteData, void* pAnimFile, s16 clutX, s16 clutY, s16 texX, s16 texY, s16 unused, s32 pendingClut);
extern void SpriteSetCoordShift(SpriteData* pSpriteData, u32 shift);
extern void SpriteSetupAnimPackage(SpriteAnimPackage* pAnimPackage, SpriteAnimPackageFileHeader* pAnimPackageFile, SVEC2 tex, SVEC2 clut, u32 paletteIndex);
extern void TimerWorkListAddTask(WorkListEntry* pData, void* pEntry);
extern WorkListEntry* TimerWorkListAllocateTask(void* pData, int dataSize);
extern void TimerWorkListRemoveTask(WorkListEntry* pTargetEntry);
extern void TimerWorkListSetTaskCallback(WorkListEntry* pTask, WorkListCallback_t callback);
extern void WorkListRemoveTask(WorkListEntry* pTargetEntry);
extern void WorkListSetTaskCallback(WorkListEntry* pTask, WorkListCallback_t callback);
extern WorkListCallback_t WorkListTaskGetTaskCallback(WorkListEntry* pTask);
extern void WorkListTaskSetOnFreeCallback(WorkListEntry* pTask, WorkListCallback_t callback);
extern WorkListEntry* WorkListsAddTasks(u_int allocSize, void* pData, WorkListCallback_t pTimerCallback, WorkListCallback_t pWorkCallback, WorkListCallback_t pOnFreeCallback);
extern void SpriteSetSpecialAnimFile(SpriteData* pSpriteData, void* pAnimFile);
extern s32 SpriteAnimPackageTestFlag8000(u8* pFlags);
extern void SpriteSetCallback(SpriteData* pSpriteData, void* pCallback);
extern WorkListEntry* TimerWorkListFindEntryForDataAndCallback(WorkListEntry* pTargetEntry, WorkListCallback_t pCallback);
extern void SpriteSetAnimFile(SpriteData* pSprite, SpriteAnimPackageFileHeader* pAnimPackageFile);
extern void WorkListsRemoveEntriesForData(WorkListEntry* pTargetEntry);
extern WorkListEntry* TimerWorkListFindEntryByCallback(WorkListCallback_t pCallback);
extern void SpriteSetFacing(SpriteData* pSpriteData, s16 angle);
extern void SpriteSetSVec(SVEC* pVector, s16 x, s16 y, s16 z);
extern void SpriteSetAnimEntry(SpriteData* pSpriteData, u16* pAnimEntry);
extern void SpriteAnimScriptExecCommand(SpriteData* pSpriteData, u8 code, u8* pArgs);
extern s32 SpriteScaleValue(SpriteData* pSpriteData, s32 value);
extern void SpriteApplyMovementStep(SpriteData* pSpriteData);
extern void SpriteSetBlendMode(SpriteData* pSpriteData, s32 blendMode);
extern SpriteData* SpriteSpawnChild(SpriteData* pSpriteData, u16* pAnimEntry, void* pAnimPackage);
extern void SpriteRefreshFrameColors(SpriteData* pSpriteData);

#endif
