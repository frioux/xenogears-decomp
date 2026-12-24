#include "common.h"
#include "system/menu.h"
#include "system/animation.h"
#include "system/graphics.h"
#include "battle/script.h"
#include "psyq/abs.h"
#include "system/memory.h"

// Sprite / Animation functions

// A frame list entry: the frame, and whether it is drawn flipped
#define SPRITE_FRAME_LIST_FRAME_MASK 0x1FF
#define SPRITE_FRAME_LIST_FLIP 0x200
// SpriteBitsView.usesSpecialAnimFile as a bit of flags_0xB0
#define SPRITE_FLAGS_B0_SPECIAL_ANIM_FILE 0x400
// The GPU primitive codes SpriteData.prim starts from
#define SPRITE_PRIM_CODE_FT4_RAW 0x2D
#define SPRITE_PRIM_CODE_TILE 0x60
#define SPRITE_PRIM_CODE_TILE_1 0x68
// An AnimTask up to its sprite's inner1, and the data a model sprite keeps past that
#define ANIM_TASK_BASE_SIZE 0xEC
#define ANIM_TASK_MODEL_DATA_SIZE 0x54

// .sbss
s32 g_SpritePendingClut;
s32 g_AnimTimerTickCount;

void SpriteApplyVerticalStep(SpriteData* pSpriteData) {
    if (!pSpriteData->ignoresGround) {
        BattleActorUpdateGroundHeightAndTriangle((BattleActorSprite*)pSpriteData);
        if (pSpriteData->step.y > 0 && (s32)pSpriteData->gravity > 0) {
            if (((s16*)&pSpriteData->position)[3] != pSpriteData->groundY) {
                pSpriteData->position.y += SpriteScaleValue(pSpriteData, pSpriteData->step.y >> 4) << 4;
                if ((pSpriteData->position.y >> 16) < pSpriteData->groundY) {
                    pSpriteData->step.y += pSpriteData->gravity;
                    return;
                }
                pSpriteData->position.y = pSpriteData->groundY << 16;
                pSpriteData->step.y = -pSpriteData->step.y * SPRITE_BITS(pSpriteData)->bounceFactor / 256;
                if (abs(pSpriteData->step.y) < abs(pSpriteData->gravity)) {
                    pSpriteData->step.y = 0;
                }
            }
            return;
        }
        pSpriteData->position.y += SpriteScaleValue(pSpriteData, pSpriteData->step.y >> 4) << 4;
        if ((pSpriteData->position.y >> 16) >= pSpriteData->groundY) {
            pSpriteData->position.y = pSpriteData->groundY << 16;
        }
        pSpriteData->step.y += pSpriteData->gravity;
    } else {
        pSpriteData->position.y += SpriteScaleValue(pSpriteData, pSpriteData->step.y >> 4) << 4;
        pSpriteData->step.y += pSpriteData->gravity;
    }
}



s32 SpriteScaleValue(SpriteData* pSpriteData, s32 value) {
    s32 scale = pSpriteData->extraScale;
    s32 result = value;

    if (scale) {
        // split so gcc keeps the sign-correction temp of the signed / 1024
        result = result * scale;
        result = result / 1024;
    }
    return result;
}

void SpriteApplyMovementStep(SpriteData* pSpriteData) {
    pSpriteData->position.x += SpriteScaleValue(pSpriteData, pSpriteData->step.x >> 4) << 4;
    pSpriteData->position.z += SpriteScaleValue(pSpriteData, pSpriteData->step.z >> 4) << 4;
    SpriteApplyVerticalStep(pSpriteData);
}

void SpriteSetFrameFromAnimIndex(SpriteData* pSpriteData) {
    u16* pAnimFlags;
    s32 animIndex;
    u16 animFlags;
    s32 frameIndex;

    // split so gcc keeps the shift result in the register of the masked index
    animIndex = (u32)pSpriteData->flags_0xA8 >> 11;
    animIndex &= 0x3F;
    if (animIndex < 0) {
        animIndex = 0;
    }
    pAnimFlags = pSpriteData->pFrameList;
    animFlags = pAnimFlags[animIndex];
    frameIndex = animFlags & SPRITE_FRAME_LIST_FRAME_MASK;
    if (animFlags & SPRITE_FRAME_LIST_FLIP) {
        pSpriteData->flags_0xAC.flags |= ANIM_SCRIPT_FLIP_BIT;
    } else {
        pSpriteData->flags_0xAC.flags &= ~ANIM_SCRIPT_FLIP_BIT;
    }
    // the direction bit is set from the pair of animation flags, so this stays a
    // single read-modify-write of the word's flip field
    pSpriteData->flipX = (((u32)pSpriteData->flags_0xAC.flags >> 3) & 1) ^
                                                 (((u32)pSpriteData->flags_0xAC.flags >> 2) & 1);
    SpriteAnimFrameListSetFrame(pSpriteData, frameIndex);
}


// K&R definition: AnimTaskCountedTimerTick below calls it with no arguments, as the original does.
void AnimTaskTimerTick(pEntry) WorkListEntry* pEntry;
{
    SpriteData* pSpriteData = pEntry->pData;

    AnimScriptTick(pSpriteData);
    SpriteApplyMovementStep(pSpriteData);
    if (pSpriteData->pSpriteBytecode == NULL) {
        pEntry->onFreeCallback(pEntry);
    } else if (((u32)pSpriteData->flags_0xAC.flags >> 6) & 1) {
        AnimScriptTick(pSpriteData);
        SpriteApplyMovementStep(pSpriteData);
        if (pSpriteData->pSpriteBytecode == NULL) {
            pEntry->onFreeCallback(pEntry);
        }
    }
}

void AnimTaskCountedTimerTick(void) {
    g_AnimTimerTickCount++;
    AnimTaskTimerTick();
}

void AnimTaskFree(AnimTask* pAnimTask) {
    WorkListEntry* pTask = &pAnimTask->task1;
    SpriteData* pSpriteData = pTask->pData;

    if (pSpriteData->pBase) {
        if (pSpriteData->pBase->pFramesData) {
            GfxQueueSpriteTileData(pSpriteData->pBase->pFramesData);
        }
    }
    if (pSpriteData->type == SPRITE_TYPE_FRAMES) {
        if (pSpriteData->pBase->pDirTransforms) {
            HeapFree(pSpriteData->pBase->pDirTransforms);
        }
    }
    if (((u32)pSpriteData->flags_0xAC.flags >> 5) & 1) {
        WorkListsRemoveEntriesForData(pTask);
    }
    if (((u32)pSpriteData->flags_0xB0.flags >> 11) & 1) {
        TimerWorkListClearParentSprites(pTask);
    }
    if (pSpriteData->type == SPRITE_TYPE_FRAMES) {
        SpriteAnimFrameListRemove(pSpriteData);
    }
    TimerWorkListRemoveTask(pTask);
    WorkListRemoveTask(pTask + 1);
    HeapFree(pAnimTask);
}

void SpriteAllocFramesData(SpriteData* pSpriteData, s32 count, u_int allocFlags) {
    SpriteDataI1* pBase;
    SpriteDataI1* pSpriteBase;
    void* pFramesData;

    if (pSpriteData->pBase->pFramesData) {
        HeapFree(pSpriteData->pBase->pFramesData);
    }
    pFramesData = HeapAlloc(count * sizeof(SpriteFrameData), allocFlags);
    pBase = pSpriteData->pBase;
    pBase->pFramesData = pFramesData;
    pBase->pCurRenderFramesData = pFramesData;
}

void SpriteAllocTexPositions(SpriteData* pSpriteData, s32 count, u_int allocFlags) {
    pSpriteData->pAnimState->pTexPositions = HeapAlloc(count * sizeof(SVEC2), allocFlags);
    pSpriteData->pAnimState->pTexPositions[0].y = ((SpriteAnimPackage*)pSpriteData->pVramData)->tex.y;
    pSpriteData->pAnimState->pTexPositions[0].x = ((SpriteAnimPackage*)pSpriteData->pVramData)->tex.x;
}


void SpriteDestroy(SpriteData* pSpriteData) {
    switch (pSpriteData->flags_0xA8 & 1) {
    case 1:
        if (pSpriteData->pAnimState->pTexPositions) {
            HeapFree(pSpriteData->pAnimState->pTexPositions);
        }
        break;
    }
    SpriteAnimFrameListRemove(pSpriteData);
    HeapFree(pSpriteData->pBase->pFramesData);
    HeapFree(pSpriteData);
}

typedef struct {
    /* 0x0 */ s32 x;
    /* 0x4 */ s32 y;
} SDelta;

s16 SpriteComputeAngleFromPoints(DVECTOR from, DVECTOR to) {
    SDelta deltas[2];

    deltas[0].x = from.vx - to.vx;
    deltas[1].x = from.vy - to.vy;
    return -ratan2(deltas[1].x, deltas[0].x) & 0xFFF;
}

void SpriteSetFrameAndFlips(SpriteData* pSpriteData, s32 frame, s32 flipX, s32 flipY) {
    // both flip bits change in one copy of the word: SpriteData's own bitfields come out with
    // the two registers swapped
    u32 flags = ((SpriteFlagWordsView*)pSpriteData)->flags_0x3C.flags;

    flags &= ~0x10;
    flags |= (flipY & 1) << 4;
    flags &= ~8;
    flags |= (flipX & 1) << 3;
    ((SpriteFlagWordsView*)pSpriteData)->flags_0x3C.flags = flags;
    pSpriteData->animScriptWaitTimer = 0;
    pSpriteData->flags_0xA8 &= ~0x300000;
    pSpriteData->flags_0xA8 &= ~0xE0000;
    // frame is passed through in a1, which is what keeps a1 out of the mask allocation above
    SpriteAnimFrameListSetFrame(pSpriteData, frame);
}
// Blocks whose data table sits at a self-relative byte offset stored at 0xC
typedef struct {
    /* 0x0 */ u32 unk0;
    /* 0x4 */ u32 unk4;
    /* 0x8 */ u32 unk8;
    /* 0xC */ u32 dataOffset;
} AnimScriptLoopBlock;

// The pair a block's 0xC offset points at, placed right after the block
typedef struct {
    /* 0x0 */ u32 target;
    /* 0x4 */ u32 count; // stored as count - 1
} AnimScriptLoopBlockData;

u32 AnimScriptGetBlockTarget(AnimScriptLoopBlock* pBlock) {
    AnimScriptLoopBlockData* pData = (AnimScriptLoopBlockData*)(pBlock->dataOffset + (mem_addr)pBlock);

    return pData->target;
}

u32 AnimScriptGetBlockCount(AnimScriptLoopBlock* pBlock) {
    AnimScriptLoopBlockData* pData = (AnimScriptLoopBlockData*)(pBlock->dataOffset + (mem_addr)pBlock);

    return pData->count + 1;
}

void AnimScriptTick(SpriteData* pSpriteData) {
    int i;

    for (i = 0; i != g_AnimScriptExtraTicks + 1; i++) {
        if (pSpriteData->animScriptWaitTimer) {
            pSpriteData->animScriptWaitTimer--;
            if (pSpriteData->animScriptWaitTimer == 0) {
                SpriteAnimScriptRun(pSpriteData);
            }
        }
    }
}

void SpriteSetBlendMode(SpriteData* pSpriteData, s32 blendMode) {
    s32 animType;
    s32 mode;

    pSpriteData->blendMode = blendMode & 7;
    if (blendMode & 7) {
        pSpriteData->prim |= SPRITE_PRIM_SEMI_TRANS;
    } else {
        pSpriteData->prim &= ~SPRITE_PRIM_SEMI_TRANS;
    }
    animType = pSpriteData->animType;
    if (animType == SPRITE_ANIM_TYPE_TILE_1 || animType == SPRITE_ANIM_TYPE_SCALED_TILE) {
        // these two kinds keep the bare rate
        mode = pSpriteData->blendMode;
        if (mode) {
            pSpriteData->blendMode = (mode - 1) & 7;
        }
    } else {
        SpriteRefreshFrameColors(pSpriteData);
    }
}

void SpriteReallocFramesData(SpriteData* pSpriteData, s32 count) {
    SpriteDataI1* pBase;
    SpriteDataI1* pSpriteBase;
    void* pFramesData;

    HeapFree(pSpriteData->pBase->pFramesData);
    pFramesData = HeapAlloc(count * sizeof(SpriteFrameData), 0);
    pBase = pSpriteData->pBase;
    pBase->pCurRenderFramesData = pFramesData;
    pBase->pFramesData = pFramesData;
}

// Allocate struct stuff
AnimTask* AnimTaskAlloc(void* pData, int dataSize) {
    AnimTask* pEntry;
    WorkListEntry* pTask1;
    WorkListEntry* pTask2;

    pEntry = HeapAlloc(dataSize + ANIM_TASK_BASE_SIZE, g_TaskHeapAllocFlags);
    pTask1 = &pEntry->task1;
    pTask2 = &pEntry->task2;
    TimerWorkListAddTask(pData, pTask1);
    WorkListAddTask(pEntry, pTask2);
    SpriteDataInit(&pEntry->spriteData);
    pTask1->pData = &pEntry->spriteData;
    pTask2->pData = &pEntry->spriteData;
    TimerWorkListSetTaskCallback(pEntry, &AnimTaskTimerTick);
    WorkListTaskSetOnFreeCallback(pEntry, (WorkListCallback_t)&AnimTaskFree);
    return pEntry;
}

s32 AnimEntryGetNumDirections(u16* pFlags) {
    u32 flags = *pFlags;
    s32 numDirections = (flags >> 8) & 0x7;

    if ((flags >> 14) & 0x1) {
        numDirections += 8;
    }
    return numDirections;
}

// objdiff stops at 99.41% because its table reference is `jtbl_80018664` and ours is `.rodata`;
// `tools/scripts/check_bin.sh slus_006.64` prints OK, so this definition is byte-identical.
// K&R style so AnimTaskSpawnAt can call it with the single argument retail passes.
s32 SpriteGetTypeForAnimType(animType, fallback) u_int animType;
s32 fallback;
{
    s32 result = fallback;

    switch (animType) {
    case 0:
    case 5:
    case 6:
    case 10:
    case 11:
    case 12:
    case 13:
    case 14:
        result = SPRITE_TYPE_FRAMES;
        break;
    case 1:
    case 4:
    case 8:
    case 9:
        result = SPRITE_TYPE_NONE;
        break;
    case 2:
    case 7:
    case 15:
        result = SPRITE_TYPE_MODEL;
        break;
    }
    return result;
}

void SpriteClearDirTransforms(SpriteData* pSpriteData) {
    s32 i;

    for (i = 0; i != SPRITE_DIR_TRANSFORM_COUNT; i++) {
        (i + pSpriteData->pBase->pDirTransforms->dirTransforms)->translationX = 0;
        (i + pSpriteData->pBase->pDirTransforms->dirTransforms)->translationY = 0;
        (i + pSpriteData->pBase->pDirTransforms->dirTransforms)->rotationX = 0;
        (i + pSpriteData->pBase->pDirTransforms->dirTransforms)->rotationY = 0;
        (i + pSpriteData->pBase->pDirTransforms->dirTransforms)->rotationZ = 0;
    }
}

void SpriteSetAnimEntry(SpriteData* pSpriteData, u16* pAnimEntry) {
    SpriteDataI1* pBase;
    SpriteDataI1* pSpriteBase;
    SpriteDataI3* pOpaque;
    s32 offset;
    s32 cycles;
    s32 gravity;
    s32 gravityStep;
    s32 scaled;
    s32 total;
    s32 value;
    s32 factor;
    s32 scale;
    s32 speed;

    pSpriteData->pCurAnimation = pAnimEntry;
    offset = pAnimEntry[1] + 2;
    pSpriteData->pSpriteBytecode = (void*)(offset + (mem_addr)pAnimEntry);
    SPRITE_BITS(pSpriteData)->directionMode = pAnimEntry[0];
    offset = pAnimEntry[2] + 4;
    pSpriteData->pFrameList = (u16*)(offset + (mem_addr)pAnimEntry);
    speed = (pAnimEntry[0] >> 2) & 0x3F;
    if (speed & 0x20) {
        speed |= -0x40;
    }
    cycles = g_AnimScriptExtraTicks + 1;
    total = cycles * cycles * pSpriteData->motionScale;
    gravity = speed << 10;
    pSpriteData->gravity = gravity;
    value = total / 4096;
    scale = ((u32)pSpriteData->flags_0xAC.flags >> 7) & 0xFFF;
    factor = 0x10000 / scale;
    gravityStep = gravity * value;
    pSpriteData->gravity = gravityStep;
    value = factor * factor / 256;
    scaled = gravityStep * value;
    pSpriteData->gravity = scaled;
    value = scaled / 256;
    pSpriteData->gravity = value;
    if (((pAnimEntry[0] >> 11) & 1) == 0) {
        pSpriteData->step.z = 0;
        pSpriteData->step.y = 0;
        pSpriteData->step.x = 0;
        pSpriteData->moveSpeed = 0;
    }
    pBase = pSpriteData->pBase;
    if (pBase != NULL) {
        if (((pAnimEntry[0] >> 12) & 1) == 0) {
            pBase->rotation.z = 0;
            pBase->rotation.x = 0;
            pBase->rotation.y = 0;
            SpriteComputeTransformMatrix(pSpriteData);
        }
        if (((pAnimEntry[0] >> 13) & 1) == 0) {
            if (g_IsBattle) {
                SpriteSetScale(pSpriteData, g_GfxWorkListCapacity);
            }
        }
        if (g_IsBattle) {
            SpriteComputeTransformMatrix(pSpriteData);
        }
        if (pSpriteData->type == SPRITE_TYPE_FRAMES) {
            pSpriteBase = pSpriteData->pBase;
            pSpriteBase->offsetY = 0;
            pSpriteBase->offsetX = 0;
            if (pSpriteData->dirTransformsClearPending == 0) {
                if (pSpriteData->pBase->pDirTransforms) {
                    SpriteClearDirTransforms(pSpriteData);
                }
            }
        }
    }
    pSpriteData->stackIndex = sizeof(pSpriteData->stack);
    SPRITE_BITS(pSpriteData)->bounceFactor = 0;
    pSpriteData->animScriptWaitTimer = 1;
    SPRITE_BITS(pSpriteData)->scriptIndex = 0;
    SPRITE_BITS(pSpriteData)->animScriptState = ANIM_SCRIPT_STATE_RUNNING;
    SPRITE_BITS(pSpriteData)->frameListIndex = SPRITE_FRAME_LIST_BEFORE_FIRST;
    pSpriteData->otDepthOffset = 0;
    if (pSpriteData->pAnimState != NULL) {
        if (SPRITE_BITS(pSpriteData)->hasFieldAnimState == 1) {
            pOpaque = pSpriteData->pAnimState;
            pOpaque->gravityOverride = 0;
            pOpaque->stepYOverride = 0;
            pSpriteData->pAnimState->signal = 0;
        }
    }
}

void SpriteDataInit(SpriteData* pSpriteData) {
    SpriteBitsView* pBits = (SpriteBitsView*)pSpriteData;
    u32* pFlagsA8;
    s32 cycles;

    ((SpriteFlagWordsView*)pSpriteData)->flags_0x3C.flags = 0;
    pSpriteData->prim = SPRITE_PRIM_CODE_FT4_RAW;
    ((SpriteFlagWordsView*)pSpriteData)->flags_0x40.flags = 0;
    pSpriteData->extraScale = 0;
    pSpriteData->otDepthOffset = 0;
    pSpriteData->direction = 0;
    pSpriteData->curSpriteFrame = 0;
    pSpriteData->flags_0xA8 = 0;
    pSpriteData->hasShadow = 0;
    pSpriteData->flipX = 0;
    pSpriteData->flipY = 0;
    pSpriteData->paletteIndex = 0;
    pSpriteData->ignoresBaseMatrix = 0;
    pSpriteData->unk3C_16 = 0;
    pSpriteData->quadCount = 0;
    pSpriteData->coordShift = 0;
    pSpriteData->animType = 0;
    pFlagsA8 = (u32*)&pSpriteData->flags_0xA8;
    pFlagsA8[1] = 0;
    pFlagsA8[2] = 0;
    pBits->nextAnimId = 0;
    pSpriteData->flags_0xAC.bytes[3] = 0;
    pBits->facingIndex = 0;
    pBits->speed = ANIM_SCRIPT_SPEED_SCALE;
    cycles = g_AnimScriptExtraTicks + 1;
    pSpriteData->gravity = (cycles * 0x4000) * cycles * pSpriteData->motionScale / 4096;
    pSpriteData->pSpriteBytecode = NULL;
    pSpriteData->pLinkedSprite = NULL;
    pSpriteData->pCurAnimFile = NULL;
    pSpriteData->pCallback = NULL;
    pSpriteData->facingAngle = 0;
    pSpriteData->stackIndex = sizeof(pSpriteData->stack);
    pSpriteData->groundY = 0;
    pSpriteData->pAnimTask = NULL;
    pSpriteData->pSedsFile = 0;
}




void SpriteResetBase(SpriteDataI1* pBase) {
    pBase->rotation.x = 0;
    pBase->rotation.y = 0;
    pBase->rotation.z = 0;
    pBase->pFramesData = NULL;
}

void SpriteClearBase(SpriteData* pSpriteData) {
    pSpriteData->pBase = NULL;
}

void SpriteInitBaseAndClearInner3(SpriteData* pSpriteData) {
    pSpriteData->pBase = &pSpriteData->inner1;
    SpriteResetBase(&pSpriteData->inner1);
    pSpriteData->pBase->pDirTransforms = NULL;
    // pBase points at inner1, so inner3 sits right after it
    ((SpriteDataI3*)(pSpriteData->pBase + 1))->stepYOverride = 0;
}

void SpriteInitBaseWithInternalStorage(SpriteData* pSpriteData) {
    pSpriteData->pBase = &pSpriteData->inner1;
    SpriteResetBase(&pSpriteData->inner1);
    pSpriteData->pAnimState = &pSpriteData->inner3;
    pSpriteData->pBase->pDirTransforms = &pSpriteData->directionTransforms;
    pSpriteData->pVramData = &pSpriteData->i2CurPackage;
    pSpriteData->pBase->pNextSpriteData = NULL;
}

void SpriteInitBaseWithRenderFrames(SpriteData* pSpriteData) {
    pSpriteData->pBase = &pSpriteData->inner1;
    SpriteResetBase(&pSpriteData->inner1);
    pSpriteData->pBase->pCurRenderFramesData = &pSpriteData->inner3;
    pSpriteData->pBase->pDirTransforms = NULL;
    pSpriteData->pBase->pNextSpriteData = NULL;
}

AnimTask* AnimTaskCreate(s32 animType, s32 type, void* pAnimPackage, s32 size, void* pOwner) {
    AnimTask* pEntry;
    SpriteData* pSpriteData;
    s32 dataSize;

    switch (type) {
    case SPRITE_TYPE_NONE:
        dataSize = 0;
        pEntry = AnimTaskAlloc(pOwner, dataSize + size);
        SpriteClearBase(&pEntry->spriteData);
        break;
    case SPRITE_TYPE_FRAMES:
        // indexed, not plain &g_SpriteAnimPackageDirs5: the index makes gcc build the address as
        // lui v0,%hi + addiu s2,v0,%lo (a temp for the high half) as the original does
        if (animType == 5) {
            pAnimPackage = &g_SpriteAnimPackageDirs5[0];
        }
        if (animType == 6) {
            pAnimPackage = &g_SpriteAnimPackageDirs6[0];
        }
        dataSize = (SpriteAnimPackageGetFrameCount(((SpriteAnimPackage*)pAnimPackage)->pFrames) - 1) *
                       sizeof(SpriteFrameData) + sizeof(SpriteDataI1) + sizeof(SpriteFrameData);
        pEntry = AnimTaskAlloc(pOwner, dataSize + size);
        SpriteInitBaseWithRenderFrames(&pEntry->spriteData);
        break;
    case SPRITE_TYPE_MODEL:
        dataSize = ANIM_TASK_MODEL_DATA_SIZE;
        pEntry = AnimTaskAlloc(pOwner, dataSize + size);
        SpriteInitBaseAndClearInner3(&pEntry->spriteData);
        break;
    }
    pSpriteData = &pEntry->spriteData;
    pSpriteData->pAnimTask = pEntry;
    pSpriteData->allocatedDataSize = dataSize + ANIM_TASK_BASE_SIZE;
    pSpriteData->pVramData = pAnimPackage;
    return pEntry;
}


extern void AnimTaskSetupForAnimType(AnimTask* pAnimTask);

SpriteData* SpriteSpawnChild(SpriteData* pSpriteData, u16* pAnimEntry, void* pAnimPackage) {
    SpriteBitsView* pSrc = (SpriteBitsView*)pSpriteData;
    AnimTask* pAnimTask;
    SpriteData* pTarget;
    SpriteBitsView* pDst;
    u8 savedWorkListAdds;
    s32 numDirections;
    s32 type;
    u32 flagBit;

    savedWorkListAdds = g_FlagTimerWorkListAdds;
    pSrc->hasSpawnedChildren = 1;
    if (pSrc->hiddenWhileSuspended) {
        g_FlagTimerWorkListAdds = 0;
    }
    numDirections = AnimEntryGetNumDirections(pAnimEntry);
    if (numDirections == SPRITE_ANIM_TYPE_INHERIT) {
        numDirections = pSpriteData->animType;
    }
    type = SpriteGetTypeForAnimType(numDirections);
    pAnimTask = AnimTaskCreate(numDirections, type, pAnimPackage, 0, pSpriteData->pAnimTask);
    pAnimTask->task1.clearsParentSprite = 1;
    pTarget = &pAnimTask->spriteData;
    pDst = (SpriteBitsView*)pTarget;
    pTarget->animType = numDirections;
    pTarget->type = type;
    // Retail loads the new sprite's pVramData into the package parameter and never uses
    // it; only this re-store (which cc1 folds away) produces that load.
    pAnimPackage = pTarget->pVramData;
    pTarget->pVramData = pAnimPackage;
    pTarget->coordShift = pSpriteData->coordShift;
    pTarget->flipX = pSpriteData->flipX;
    pTarget->flipY = pSpriteData->flipY;
    pTarget->hiddenPlanes = pSpriteData->hiddenPlanes;
    pTarget->isFogged = pSpriteData->isFogged;
    pTarget->ignoresGround = 1;
    pTarget->hasShadow = 0;
    pTarget->moveSpeed = pSpriteData->moveSpeed;
    pTarget->direction = pSpriteData->direction;
    pTarget->scale = pSpriteData->scale;
    pTarget->curSpriteFrame = pSpriteData->curSpriteFrame;
    pDst->childrenInheritExtraScale = flagBit = pSrc->childrenInheritExtraScale;
    if (flagBit) {
        pTarget->extraScale = pSpriteData->extraScale;
        pTarget->coordShift = 3;
    }
    pDst->slot = pSrc->slot;
    pDst->hiddenWhileSuspended = pSrc->hiddenWhileSuspended;
    pDst->ticksTwice = pSrc->ticksTwice;
    pDst->speed = pSrc->speed;
    pDst->mirrored = pSrc->mirrored;
    pDst->hasFieldAnimState = 0;
    if (!pSrc->hasFieldAnimState) {
        pTarget->pAnimState = pSpriteData->pAnimState;
    } else {
        pTarget->pAnimState = NULL;
    }
    pTarget->pLinkedSprite = pSpriteData;
    pTarget->pCurAnimFile = pSpriteData->pCurAnimFile;
    pTarget->pDefaultAnimFile = pSpriteData->pDefaultAnimFile;
    pTarget->pTargetEntitySprite = pSpriteData->pTargetEntitySprite;
    pTarget->motionScale = pSpriteData->motionScale;
    pTarget->pSedsFile = pSpriteData->pSedsFile;
    pTarget->linkedAnimId = pSpriteData->flags_0xAC.bytes[3];
    pTarget->groundTriangleIndex = pSpriteData->groundTriangleIndex;
    pTarget->position.x = pSpriteData->position.x;
    pTarget->position.y = pSpriteData->position.y;
    pTarget->position.z = pSpriteData->position.z;
    pTarget->step.x = pSpriteData->step.x;
    pTarget->step.y = pSpriteData->step.y;
    pTarget->step.z = pSpriteData->step.z;
    if (type != SPRITE_TYPE_NONE) {
        pTarget->pBase->rotation.x = pSpriteData->pBase->rotation.x;
        pTarget->pBase->rotation.y = pSpriteData->pBase->rotation.y;
        pTarget->pBase->rotation.z = pSpriteData->pBase->rotation.z;
        pTarget->pBase->scale.x = pSpriteData->pBase->scale.x;
        pTarget->pBase->scale.y = pSpriteData->pBase->scale.y;
        pTarget->pBase->scale.z = pSpriteData->pBase->scale.z;
    }
    SpriteSetAnimEntry(pTarget, pAnimEntry);
    AnimTaskSetupForAnimType(pAnimTask);
    g_FlagTimerWorkListAdds = savedWorkListAdds;
    return pTarget;
}

AnimTask* AnimTaskSpawnAt(s32 index, void* pAnimFile, ActorRotation* pOffset, s32 jointTaskSize) {
    u8* pAnimationOffsets;
    void* pAnimEntry;
    AnimTask* pAnimTask;
    SpriteData* pSpriteData;
    SpriteData* pTemplate;
    SpriteBitsView* pSrc;
    s32 numDirections;
    s32 type;

    pAnimationOffsets = *(u8**)((u8*)pAnimFile + 0x10);
    pAnimEntry = (void*)(((u16*)pAnimationOffsets)[index + 1] + (mem_addr)pAnimationOffsets);
    numDirections = AnimEntryGetNumDirections((u16*)pAnimEntry);
    type = SpriteGetTypeForAnimType(numDirections);
    pAnimTask = AnimTaskCreate(numDirections, type, pAnimFile, jointTaskSize, NULL);
    pAnimTask->task1.clearsParentSprite = 1;
    pSpriteData = &pAnimTask->spriteData;
    pAnimFile = pSpriteData->pVramData;
    pSpriteData->pLinkedSprite = NULL;
    pSpriteData->pTargetEntitySprite = NULL;
    if (g_IsBattle) {
        pTemplate = g_BattleActingSprite;
        if (pTemplate) {
            pSrc = (SpriteBitsView*)pTemplate;
            pSpriteData->pCurAnimFile = pTemplate->pCurAnimFile;
            pSpriteData->pDefaultAnimFile = pTemplate->pDefaultAnimFile;
            pSpriteData->pTargetEntitySprite = pTemplate->pTargetEntitySprite;
            pSpriteData->moveSpeed = pTemplate->moveSpeed;
            pSpriteData->direction = pTemplate->direction;
            pSpriteData->coordShift = pTemplate->coordShift;
            pSpriteData->flipX = pTemplate->flipX;
            pSpriteData->flipY = pTemplate->flipY;
            pSpriteData->hiddenPlanes = pTemplate->hiddenPlanes;
            pSpriteData->scale = pTemplate->scale;
            pSpriteData->ignoresGround = 1;
            pSpriteData->hasShadow = 0;
            SPRITE_BITS(pSpriteData)->mirrored = pSrc->mirrored;
            SPRITE_BITS(pSpriteData)->speed = pSrc->speed;
            pSpriteData->pAnimState = pTemplate->pAnimState;
            pSpriteData->pAnimState = pTemplate->pAnimState;
            SPRITE_BITS(pSpriteData)->slot = pSrc->slot;
            pSpriteData->pSedsFile = pTemplate->pSedsFile;
            pSpriteData->linkedAnimId = pTemplate->flags_0xAC.bytes[3];
        }
    }
    pSpriteData->pCurAnimFile = NULL;
    pSpriteData->pDefaultAnimFile = NULL;
    pSpriteData->curSpriteFrame = 0;
    pSpriteData->pVramData = pAnimFile;
    pSpriteData->animType = numDirections;
    pSpriteData->type = type;
    pSpriteData->motionScale = *(u16*)&g_GfxWorkListCapacity;
    pSpriteData->position.x = pOffset->vx << 16;
    pSpriteData->position.y = pOffset->vy << 16;
    pSpriteData->position.z = pOffset->vz << 16;
    SpriteSetAnimEntry(pSpriteData, pAnimEntry);
    AnimTaskSetupForAnimType(pAnimTask);
    return pAnimTask;
}


SpriteData* SpriteAllocFromAnimFileWithClut(void* pAnimFile, s16 clutX, s16 clutY, s16 texX, s16 texY, s16 unused, s32 pendingClut) {
    SpriteData* pSpriteData;

    g_SpritePendingClut = pendingClut;
    pSpriteData = SpriteAllocFromAnimFile(pAnimFile, clutX, clutY, texX, texY, unused);
    g_SpritePendingClut = 0;
    return pSpriteData;
}

extern SpriteData* SpriteInitFromAnimFile(SpriteData* pSpriteData, void* pAnimFile, s16 clutX, s16 clutY, s16 texX,
                                 s16 texY, s16 unused);

void SpriteInitFromAnimFileWithClut(SpriteData* pSpriteData, void* pAnimFile, s16 clutX, s16 clutY, s16 texX, s16 texY,
                   s16 unused, s32 pendingClut) {
    g_SpritePendingClut = pendingClut;
    SpriteInitFromAnimFile(pSpriteData, pAnimFile, clutX, clutY, texX, texY, unused);
    g_SpritePendingClut = 0;
}

SpriteData* SpriteInitFromAnimFile(SpriteData* pSpriteData, void* pAnimFile, s16 clutX, s16 clutY, s16 texX,
                          s16 texY, s16 unused) {
    SpriteDataI1* pBase;
    void* pFramesData;
    u8* pAnimations;
    u8* pAnimFileData;
    u8 isBattle;
    SpriteData* pSprite;

    pAnimFileData = pAnimFile;
    pSprite = pSpriteData;
    SpriteDataInit(pSprite);
    SpriteInitBaseWithInternalStorage(pSprite);
    SpriteSetScale(pSprite, 0x1000);
    isBattle = g_IsBattle;
    pSprite->animType = 0;
    pSprite->type = SPRITE_TYPE_FRAMES;
    if (isBattle) {
        SPRITE_BITS(pSprite)->hasFieldAnimState = 0;
        pSprite->pAnimState->commandKind = 0;
        pSprite->pAnimState->signal = 0;
    } else {
        SPRITE_BITS(pSprite)->hasFieldAnimState = 1;
        pSprite->pAnimState->pTexPositions = NULL;
    }
    pSprite->pAnimTask = pSprite;
    pSprite->paletteIndex = g_SpritePendingClut;
    pSprite->unk3C_16 = g_SpritePendingClut;
    pFramesData =
        HeapAlloc(SpriteAnimPackageGetFrameCount((u16*)(*(u32*)(pAnimFileData + 8) + (mem_addr)pAnimFileData)) * sizeof(SpriteFrameData), 0);
    pBase = pSprite->pBase;
    pBase->pFramesData = pFramesData;
    pBase->pCurRenderFramesData = pFramesData;
    ((SpriteAnimPackage*)pSprite->pVramData)->tex.x = texX;
    ((SpriteAnimPackage*)pSprite->pVramData)->tex.y = texY;
    ((SpriteAnimPackage*)pSprite->pVramData)->clut.x = clutX;
    ((SpriteAnimPackage*)pSprite->pVramData)->clut.y = clutY;
    pSprite->pDefaultAnimFile = pAnimFile;
    SpriteSetAnimFile(pSprite, pAnimFile);
    pAnimations = ((SpriteAnimPackage*)pSprite->pVramData)->pAnimations;
    pSprite->pFrameRemap = pAnimations + ((*(u16*)pAnimations & 0x3F) + 1) * 2;
    SpritePlayAnimation(pSprite, 0);
    return pSprite;
}

SpriteData* SpriteAllocFromAnimFile(void* pAnimFile, s16 clutX, s16 clutY, s16 texX, s16 texY, s16 unused) {
    SpriteData* pSpriteData;

    pSpriteData = HeapAlloc(sizeof(SpriteData), 0);
    pSpriteData->allocatedDataSize = sizeof(SpriteData);
    return SpriteInitFromAnimFile(pSpriteData, pAnimFile, clutX, clutY, texX, texY, unused);
}

void SpritePlayAnimation(SpriteData* pSpriteData, s32 animId) {
    u8* pAnimations;
    u16 animOffset;

    if (pSpriteData->pDefaultAnimFile == NULL) {
        pSpriteData->pSpriteBytecode = NULL;
        return;
    }
    if (pSpriteData->pCurAnimFile == pSpriteData->pDefaultAnimFile) {
        pSpriteData->flags_0xB0.flags &= ~SPRITE_FLAGS_B0_SPECIAL_ANIM_FILE;
    } else {
        pSpriteData->flags_0xB0.flags |= SPRITE_FLAGS_B0_SPECIAL_ANIM_FILE;
    }
    if (animId < 0) {
        SpriteSetAnimFile(pSpriteData, pSpriteData->pSpecialAnimFile);
        if (g_IsBattle && SpriteAnimPackageTestFlag8000(((SpriteAnimPackage*)pSpriteData->pVramData)->pFrames) == 0) {
            ((SpriteAnimPackage*)pSpriteData->pVramData)->tex.y = SPRITE_SHARED_TEX_Y;
            ((SpriteAnimPackage*)pSpriteData->pVramData)->tex.x = SPRITE_SHARED_TEX_X;
        }
    } else {
        SpriteSetAnimFile(pSpriteData, pSpriteData->pDefaultAnimFile);
        if (g_IsBattle) {
            ((SpriteAnimPackage*)pSpriteData->pVramData)->tex =
                *(SVEC2*)&pSpriteData->pAnimState->texX;
        }
    }
    pSpriteData->flags_0xAC.bytes[3] = (u8)animId;
    if (animId < 0) {
        animId = ~animId;
    }
    pAnimations = ((SpriteAnimPackage*)pSpriteData->pVramData)->pAnimations;
    animOffset = ((u16*)pAnimations)[animId + 1];
    pSpriteData->dirTransformsClearPending = 1;
    pSpriteData->pCurAnimation = pAnimations + animOffset;
    SpriteSetAnimEntry(pSpriteData, pSpriteData->pCurAnimation);
    SpriteSetFacing(pSpriteData, pSpriteData->facingAngle);
}

// in the battle overlay
extern void BattleInitCameraTask(AnimTask* pAnimTask);

void AnimTaskSetupForAnimType(AnimTask* pAnimTask) {
    WorkListEntry* pTimerTask = &pAnimTask->task1;
    SpriteData* pSpriteData = &pAnimTask->spriteData;
    WorkListEntry* pTask = &pAnimTask->task2;
    s32 animType;

    animType = pSpriteData->animType;
    switch (animType) {
    case 12:
        pSpriteData->curSpriteFrame = 1;
        animType = pSpriteData->animType = pSpriteData->animType - 2;
        BattleInitCameraTask(pAnimTask);
        pSpriteData->position.x = g_BattleCameraScriptEye.x;
        pSpriteData->position.y = g_BattleCameraScriptEye.y;
        pSpriteData->position.z = g_BattleCameraScriptEye.z;
        break;
    case 10:
        pSpriteData->curSpriteFrame = 0;
        BattleInitCameraTask(pAnimTask);
        pSpriteData->position.x = g_BattleCameraScriptEye.x;
        pSpriteData->position.y = g_BattleCameraScriptEye.y;
        pSpriteData->position.z = g_BattleCameraScriptEye.z;
        break;
    case 13:
        pSpriteData->curSpriteFrame = 1;
        animType = pSpriteData->animType = pSpriteData->animType - 2;
        BattleInitCameraTask(pAnimTask);
        pSpriteData->position.x = g_BattleCameraScriptEye.x;
        pSpriteData->position.y = g_BattleCameraScriptEye.y;
        pSpriteData->position.z = g_BattleCameraScriptEye.z;
        break;
    case 11:
        pSpriteData->curSpriteFrame = 0;
        BattleInitCameraTask(pAnimTask);
        pSpriteData->position.x = g_BattleCameraScriptLookAt.x;
        pSpriteData->position.y = g_BattleCameraScriptLookAt.y;
        pSpriteData->position.z = g_BattleCameraScriptLookAt.z;
        break;
    case SPRITE_ANIM_TYPE_COUNTED:
        TimerWorkListSetTaskCallback(pTimerTask, (WorkListCallback_t)&AnimTaskCountedTimerTick);
        break;
    case SPRITE_ANIM_TYPE_TILE_1:
        pSpriteData->prim = SPRITE_PRIM_CODE_TILE_1;
        pSpriteData->curSpriteFrame = 1;
        break;
    case SPRITE_ANIM_TYPE_SCALED_TILE:
        pSpriteData->height = 3;
        pSpriteData->prim = SPRITE_PRIM_CODE_TILE;
        pSpriteData->curSpriteFrame = 1;
        break;
    case 0:
    case 1:
    case 2:
    case 3:
    case 4:
    case 5:
    case 6:
    case 14:
        break;
    }
    SpriteSetTaskHandler(pTask, animType);
}
