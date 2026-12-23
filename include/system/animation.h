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
extern void AnimTaskFree();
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

#endif
