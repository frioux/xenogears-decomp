#ifndef __SYSTEM_ANIMATION_H
#define __SYSTEM_ANIMATION_H

#include "field/actor.h"
#include "psyq/libgpu.h"

#define NUM_RENDER_CONTEXTS 2

typedef void (*WorkListCallback_t)(void*);

typedef struct {
    RECT rect;
    u_long* addr;
    struct Image* pNext;
} Image;



typedef struct {
    struct WorkListEntry* unk0; //
    void* unk4; // pSpriteData, at least in some cases. Could be a more general pointer to data
    WorkListCallback_t onTriggerCallback;
    WorkListCallback_t onFreeCallback;

    // Flags, shrug
    u32 unk10: 29;
    u32 unk10_1: 1;
    u32 unk10_2: 1;
    u32 unk10_3 : 1;

    u32 unk14: 29;
    u32 unk14_1: 1;
    u32 keptOnOwnerRemoval: 1; // WorkListsRemoveEntriesForData skips the entry
    u32 unk14_3 : 1;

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


int g_GfxWorkBufferSize;
s32 g_GfxSpriteTileListHeads; // LinkedLists of SpriteTileData pointers
s32 D_80059304;
void* g_GfxWorkBuffers;
int g_GfxCurContext;
void* g_GfxCurWorkBufferEnd;
void* g_GfxCurWorkBuffer;


#endif