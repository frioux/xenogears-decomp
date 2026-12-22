#include "common.h"
#include "field/actor.h"
#include "battle/actor.h"
#include "psyq/libgte.h"
#include "system/sound.h"
#include "system/archive.h"
#include "battle/sprite.h"
#include "battle/state.h"

// x and y of the path position that ends the battle state's walk. The same value
// misc33's BATTLE_TARGET_POSITION_NONE spells; that define is file-local there.
#define BATTLE_TARGET_POSITION_NONE 0xFFFF

extern s32 g_NumFlaggedTimerWorkListEntries;
extern s16 g_BattleActorListCount;
extern s32 g_BattleActorList[];
extern s32 g_BattleActorModelIds[];
extern u16 g_BattleDelayCounter;
extern u16 g_BattleActorDelayCounter;
extern void *g_BattleState;
extern s32 g_BattleStageActorAnimPending;
extern s32 g_BattleWaitFrameCounter;
extern s32 g_BattleNumberSpriteTaskPtr;
extern u8 g_FlagTimerWorkListAdds;
extern SpriteAnimPackage g_SpriteAnimPackageDirs5;

extern void BattleFreeActor(s32);
s32 BattleIsNumberSpriteTaskActive(void);
extern void BattleUpdateCommandRows(void);
extern void *BattleFindAnimationTask(SpriteData *pSprite, s32 arg1, s32 mode);
extern void *g_TimerWorkList;
extern s32 BattleSpriteDistanceToTarget(SpriteData *pSpriteData);
extern void BattleSetActorTargetFromPathPosition(BattleSpriteState *pActor);
extern void BattleActorSnapToTargetAndFace(SpriteData *pSprite, SpriteData *pTarget);
extern void BattleFaceTargetAndMeasureDistance(BattleSpriteState *pActor, s32 arg1);
extern void BattleSetStateStep(s32 arg0);
extern u8 *TimerWorkListAllocateTask(void *pList, s32 size);
extern SpriteData *func_80023B84(SpriteData *pActor, u8 *pEntry, SpriteAnimPackage *pPackage);
extern void TimerWorkListSetTaskCallback(void *pTask, void *pCallback);
extern u16 g_BattleSlotBitMask;
extern u16 g_BattleActorSlotDoneMask;
extern u16 g_BattleConditionAnimIds[];
extern s32 BattleGetActorConditionCode(); // called without a prototype
extern void BattleWaitForActorAnimations(void);
extern s32 BattlePlayNewDeathAnimations(void);
extern void BattleActorSetFacingFromSideFlag(s32 index);
extern u16 BattleGetActorStatusEffectBits(); // called without a prototype

// An absolute difference, spelled with the subtraction duplicated so gcc folds the
// negate into a reversed subu rather than emitting negu on a named difference.
#define BATTLE_ABS_DIFF(x) ((x) < 0 ? -(x) : (x))

// A sprite further than this from its slot's spawn point, on either axis, walks back to it.
#define BATTLE_SLOT_SNAP_RANGE 9

static inline s32 BattleAbsDiff(s32 a, s32 b) {
    return BATTLE_ABS_DIFF(a - b);
}

extern SpriteData *g_BattleActingSprite;
extern u8 g_BattleActorSlotMode;
extern s32 g_BattlePendingActorTaskCount;
extern void *g_BattleWdsEntry;
extern u8 g_BattleSoundArchiveLoaded;
extern u8 g_BattleActorArchiveReady;
extern u16 g_BattleActorSlotMask;
extern void BattleFreeActorArchiveAndSoundSeds(void);
extern void BattleQueueActorSlotTask(s32 index);
extern void BattleFreeWdsEntry(void);
extern void *SoundLoadWdsFile(void *pBuffer, s32 arg1);
extern s16 SoundGetPendingSpuCommandType(s32 arg0);

// WorkListEntry of include/system/animation.h; an overlay unit cannot include that
// header (it holds tentative definitions of main-exe globals), so the layout is
// repeated. The distance task's block starts with one of these.
typedef struct WorkListEntry {
    /* 0x00 */ void *unk0;
    /* 0x04 */ void *unk4;
    /* 0x08 */ void *onTriggerCallback;
    /* 0x0C */ void (*onFreeCallback)(void *);
    /* 0x10 */ u32 unk10: 29; // address of the task this entry belongs to, without its tag bits
    /* 0x10 */ u32 unk10_1: 1;
    /* 0x10 */ u32 unk10_2: 1;
    /* 0x10 */ u32 unk10_3: 1;
    /* 0x14 */ u32 unk14: 29;
    /* 0x14 */ u32 unk14_1: 1;
    /* 0x14 */ u32 unk14_2: 1;
    /* 0x14 */ u32 unk14_3: 1;
    /* 0x18 */ struct WorkListEntry *pNext;
} WorkListEntry; // Size: 0x1C

// The block BattleCreateActorDistanceTask adds after its timer entry: the actor to
// watch, the animation it plays while waiting, the distance measured last frame,
// the range that ends the wait and the callback run when the range is left.
typedef struct {
    /* 0x00 */ WorkListEntry entry;
    /* 0x1C */ SpriteData *pSpriteData;
    /* 0x20 */ s32 animId;
    /* 0x24 */ s32 distance;
    /* 0x28 */ s32 minDistance;
    /* 0x2C */ void (*pOnDistanceOutOfRange)(SpriteData *);
} BattleDistanceTask; // Size: 0x30
STATIC_ASSERT_SIZEOF(BattleDistanceTask, 0x30);

// The battle state g_BattleState points at; only the field this unit reads.
typedef struct {
    /* 0x00 */ u8 unk00[0x2C];
    /* 0x2C */ s32 pathIndex;
} BattleStatePathCursor; // Size: 0x30

// Walks the actor one frame along the battle state's target-position path: while the
// path still has a point at the cursor the path step owns the actor, and once it ends
// the actor is put on its target position and turned toward the target.
void BattleStepActorAlongPath(BattleSpriteState *pActor, BattleSpriteState *pTarget) {
    BattleStatePathCursor *pState;
    s32 targetX;
    s32 targetZ;

    pState = (BattleStatePathCursor *)g_BattleState;
    if (g_BattleStateWork.path[pState->pathIndex].x == BATTLE_TARGET_POSITION_NONE &&
        g_BattleStateWork.path[pState->pathIndex].z == BATTLE_TARGET_POSITION_NONE) {
        *(s32 *)&pActor->position = pActor->targetPosition.x << 16;
        *(s32 *)&pActor->position.zFrac = pActor->targetPosition.z << 16;
        targetX = pTarget->position.xWhole;
        if (pActor->position.xWhole < targetX) {
            pActor->targetPosition.x = targetX - 80;
        } else {
            pActor->targetPosition.x = targetX + 80;
        }
        targetZ = pTarget->position.zWhole;
        pActor->targetPosition.z = targetZ;
        pActor->targetPosition.y = 0;
        if (pActor->targetPosition.x == pActor->position.xWhole) {
            if (pActor->targetPosition.z == pActor->position.zWhole) {
                BattleActorSnapToTargetAndFace((SpriteData *)pActor, (SpriteData *)pTarget);
                return;
            }
        }
        BattleFaceTargetAndMeasureDistance(pActor, 3);
        BattleSetStateStep(2);
    } else {
        BattleSetActorTargetFromPathPosition(pActor);
    }
}

void BattleIncFrameCounter(void) {
    g_BattleWaitFrameCounter++;
}

extern void BattleLoadStageActorArchive(s32);
extern void SpriteSetCallback(SpriteData *pSpriteData, void *pCallback);
extern void SpritePlayAnimation(SpriteData *pSpriteData, s32 animId);
extern void BattleRunFrame(void);

// The animation the actor is playing is byte 3 of its 0xAC flag word.
void BattleActorLoadStageFileDuringAnim(s32 stageIndex, SpriteData *pSpriteData) {
    if (pSpriteData->pDefaultAnimFile == NULL) {
        BattleLoadStageActorArchive(stageIndex);
        return;
    }
    g_BattleWaitFrameCounter = 0;
    if ((s8)pSpriteData->flags_0xAC.bytes[3] != 0) {
        SpriteSetCallback(pSpriteData, BattleIncFrameCounter);
        SpritePlayAnimation(pSpriteData, (s8)pSpriteData->flags_0xAC.bytes[3]);
    }
    BattleLoadStageActorArchive(stageIndex);
    if ((s8)pSpriteData->flags_0xAC.bytes[3] != 0) {
        while (g_BattleWaitFrameCounter == 0) {
            BattleRunFrame();
        }
        SpriteSetCallback(pSpriteData, 0);
    }
}

void BattleUpdateCommandRowsIfStateExists(void) {
    if (g_BattleState != 0) {
        BattleUpdateCommandRows();
    }
}

s32 BattleGetPendingTaskCount(void) {
    return g_NumFlaggedTimerWorkListEntries - BattleIsNumberSpriteTaskActive();
}

s32 BattleIsNumberSpriteTaskActive(void) {
    return g_BattleNumberSpriteTaskPtr != 0;
}

void BattleRequestStageActorAnim(SpriteData *pSprite) {
    g_BattleStageActorAnimPending = (s32)pSprite;
}

void BattleUpdateDistanceTask(BattleDistanceTask *pTask) {
    BattleDistanceTask *pSelf;
    s32 prev;
    s32 dist;

    // Retail keeps this second name of the same block in its own register; using
    // pTask in the branch below as well drops the match to 91%.
    pSelf = pTask;
    prev = pTask->distance;
    dist = BattleSpriteDistanceToTarget(pTask->pSpriteData);
    pTask->distance = dist;
    if (prev < dist || dist < pTask->minDistance) {
        pSelf->pOnDistanceOutOfRange(pSelf->pSpriteData);
        pSelf->entry.onFreeCallback(pSelf);
    }
}

void BattleCreateActorDistanceTask(SpriteData *pSpriteData, s32 minDistance,
                                  void (*pOnDistanceOutOfRange)(SpriteData *)) {
    BattleDistanceTask *pTask;

    pTask = (BattleDistanceTask *)TimerWorkListAllocateTask(
        pSpriteData->field_0x6C, sizeof(BattleDistanceTask) - sizeof(WorkListEntry));
    TimerWorkListSetTaskCallback(pTask, BattleUpdateDistanceTask);
    pTask->pOnDistanceOutOfRange = pOnDistanceOutOfRange;
    pTask->pSpriteData = pSpriteData;
    pTask->animId = (s8)pSpriteData->flags_0xAC.bytes[3];
    pTask->distance = BattleSpriteDistanceToTarget(pSpriteData);
    pTask->minDistance = minDistance;
    pSpriteData->flags_0xAC.flags |= 0x20;
}
// Makes the actor of one slot the current battle sprite and makes the actor of the
// target slot its target, which is also the only entry the model id table keeps.
void BattleSetCurrentSpriteAndTarget(s32 slot, s32 targetSlot) {
    BattleStateWork *pWork;
    SpriteData *pSprite;

    pWork = &g_BattleStateWork;
    pSprite = pWork->slotSprites[slot];
    if (pSprite == NULL) {
        return;
    }
    g_BattleActingSprite = pSprite;
    pSprite->pTargetEntitySprite = pWork->slotSprites[targetSlot];
    g_BattleActorSlotMask = 1 << targetSlot;
    g_BattleActorList[0] = (s32)pWork->slotSprites[targetSlot];
    g_BattleActorList[1] = 0;
}
void BattleAdvanceToNextTarget(SpriteData *pActor) {
    s32 i = 0;
    s32 *pEntry;

    if (g_BattleActorListCount != 0) {
        pEntry = g_BattleActorList;
        for (i = 0; i != g_BattleActorListCount; i++) {
            if (pEntry[i] == (s32)pActor->pTargetEntitySprite) {
                break;
            }
        }
    }
    if (i >= g_BattleActorListCount) {
        pActor->pTargetEntitySprite = (void *)g_BattleActorList[0];
    } else {
        pActor->pTargetEntitySprite = (void *)g_BattleActorModelIds[i];
    }
}
s32 BattleFindTargetIndex(s32 actor) {
    s16 count = g_BattleActorListCount;
    s32 i = 0;

    if (count != 0) {
        s32 *pEntry = g_BattleActorList;

        for (i = 0; i != count; i++) {
            if (pEntry[i] == actor) {
                break;
            }
        }
    }
    return i;
}
void BattleTickCountersAndFreeUnitSlot(void) {
    s16 delay = g_BattleDelayCounter + 1;
    s16 actorDelay = g_BattleActorDelayCounter + 1;

    g_BattleDelayCounter = delay;
    g_BattleActorDelayCounter = actorDelay;
    if (delay == 2) {
        BattleFreeActor(0xB);
    }
}
extern u8 g_BattleActorArchiveLoadPending;
extern void BattleWaitArchiveSync(void);
extern int ArchiveDecodeAlignedSize(u32 entryIndex);
extern s32 ArchiveReadFileToBuffer(s32 index, u8* pBuffer, u32 arg2, u32 flags);
extern int func_8002DDE4(u32* pData, s16 mode, s16 x, s16 y, s16 clutMode, s16 clutX, s16 clutY);

void BattleLoadArchiveEntryFile(void) {
    void *pBuffer;

    if (g_BattleActorArchiveLoadPending != 0) {
        BattleWaitArchiveSync();
        ArchiveSetIndex(ARCHIVE_DIR_BATTLE_SOUND, 0);
        pBuffer = HeapAlloc(ArchiveDecodeAlignedSize(1), 0);
        ArchiveReadFileToBuffer(1, pBuffer, 0, 0x80);
        BattleWaitArchiveSync();
        func_8002DDE4(pBuffer, 0, 0, 0, 0, 0, 0);
        BattleRunFrame();
        HeapFree(pBuffer);
        g_BattleActorArchiveLoadPending = 0;
    }
}
// Hands every live actor slot whose actorId is below 0x11 to the per-actor animation
// task, except the slot the current battle state owns (state mode 2). The 4-bit slot
// mode packs bits 30-31 of flags_0xA8 with bits 0-1 of flags_0xAC, so it is assembled
// from two pieces.
void BattleReloadGearActorSlots(void) {
    s32 i;
    s32 slot;
    SpriteData *pSprite;

    if (g_BattleActorSlotMode == 0) {
        return;
    }
    BattleFreeActorArchiveAndSoundSeds();
    BattleRunFrame();
    BattleRunFrame();
    pSprite = g_BattleActingSprite;
    slot = SPRITE_SLOT(pSprite);
    for (i = 0; i != MAX_PARTY_MEMBERS; i++) {
        if (g_BattleStateWork.slots[i].isGear != 0) {
            if (g_BattleActorSlotMode != 2 || i != slot) {
                if (g_BattleStateWork.slots[i].actorId < 0x11) {
                    BattleQueueActorSlotTask(i);
                }
            }
        }
    }
    while (g_BattlePendingActorTaskCount != 0) {
        BattleRunFrame();
    }
    g_BattleActorSlotMode = 0;
}

// Loads the battle's sound archive file (directory 0x2C, entry 5) and hands it to
// the WDS player, unless the WDS table already has its id.
void BattleLoadSoundWdsFile(void) {
    SoundWDSEntry *pWds;

    if (g_BattleSoundArchiveLoaded != 0) {
        return;
    }
    BattleWaitArchiveSync();
    ArchiveSetIndex(ARCHIVE_DIR_BATTLE_SOUND, 0);
    pWds = HeapAlloc(ArchiveDecodeAlignedSize(5), 0);
    ArchiveReadFileToBuffer(5, pWds, 0, 0x80);
    BattleWaitArchiveSync();
    if (SoundFindWdsEntry(pWds->id) == NULL) {
        BattleFreeWdsEntry();
        g_BattleWdsEntry = SoundLoadWdsFile(pWds, 0);
        while (SoundGetPendingSpuCommandType(0) != 0) {
            BattleRunFrame();
        }
        g_BattleSoundArchiveLoaded = 1;
        g_BattleActorArchiveReady = 0;
    }
    HeapFree(pWds);
}

// Finds the timer task of the animation the sprite at pSprite->field_0x6C plays from
// the fifth animation package. mode 0 only reports it (returns the sprite the task
// draws, or NULL), mode 1 also runs the task's callback when the animation id matches
// and mode 2 runs it whatever the animation id is.
void *BattleFindAnimationTask(SpriteData *pSprite, s32 animId, s32 mode) {
    WorkListEntry *pEntry;
    WorkListEntry *pOwner;
    WorkListEntry *pTask;
    SpriteData *pTaskSprite;

    pOwner = (WorkListEntry *)pSprite->field_0x6C;
    for (pEntry = g_TimerWorkList; pEntry != NULL; pEntry = pEntry->pNext) {
        if (pEntry->unk0 != pOwner) {
            continue;
        }
        if (pEntry->unk14 != pOwner->unk10 || (pEntry->unk14_1 & 1) == 0) {
            continue;
        }
        pTaskSprite = (SpriteData *)pEntry->unk4;
        if (pTaskSprite->pVramData != &g_SpriteAnimPackageDirs5) {
            continue;
        }
        if (mode != 2) {
            if ((s8)pTaskSprite->flags_0xAC.bytes[3] != animId) {
                continue;
            }
            if (mode == 0) {
                return pTaskSprite;
            }
        }
        pTask = (WorkListEntry *)pTaskSprite->field_0x6C;
        pTask->onFreeCallback(pTask);
    }
    return NULL;
}

void BattleInvokeSpriteCallbackForActor(void *pSprite, s32 animId) {
    BattleFindAnimationTask(pSprite, animId, 1);
}

// Builds the task of animation animId from the fifth battle animation package and
// makes the new sprite the actor's target for it.
void BattleCreateSlotAnimationTask(SpriteData *pActor, s32 animId) {
    SpriteAnimPackage *pPackage;
    u16 *pAnims;
    s32 offset;
    u8 *pEntry;
    SpriteData *pNew;
    u8 saved;
    u32 flags;

    if (pActor->pDefaultAnimFile == NULL) {
        return;
    }
    if (BattleFindAnimationTask(pActor, animId, 0) != 0) {
        return;
    }
    pPackage = &g_SpriteAnimPackageDirs5;
    pAnims = pPackage->pAnimations;
    // The sum has to be spelled offset-first as integers: the pointer form
    // ((u8 *)pAnims + offset) makes gcc add the base first, which is 99.75%.
    offset = pAnims[animId + 1];
    pEntry = (u8 *)(offset + (s32)pAnims);
    saved = g_FlagTimerWorkListAdds;
    g_FlagTimerWorkListAdds = 0;
    pNew = func_80023B84(pActor, pEntry, pPackage);
    flags = pNew->flags_0xB0.flags;
    pNew->flags_0xAC.bytes[3] = animId;
    pNew->pTargetEntitySprite = pActor;
    g_FlagTimerWorkListAdds = saved;
    pNew->flags_0xB0.flags = flags | 0x100;
}

void BattleResetActorSpritesAfterAction(void) {
    SpriteData *pSprite;
    s32 anim;
    s32 i;
    s32 bit;
    u16 oldBits;
    u16 newBits;
    u16 addedBits;
    u16 clearedBits;

    for (i = 0; i != BATTLE_ACTOR_SLOT_COUNT; i++) {
        if (g_BattleStateWork.slots[i].isGear == 0) {
            pSprite = g_BattleStateWork.slotSprites[i];
            if (pSprite != NULL && BattleGetActorConditionCode(i) != 8) {
                switch ((s8)pSprite->flags_0xAC.bytes[3]) {
                case 5:
                case 7:
                case 14:
                case 15:
                case 21:
                    if ((s8)pSprite->flags_0xAC.bytes[3] != g_BattleConditionAnimIds[BattleGetActorConditionCode(i)]) {
                        SpritePlayAnimation(pSprite, 0x10);
                        g_BattleSlotBitMask &= ~(1 << SPRITE_SLOT(pSprite));
                    }
                    break;
                }
            }
        }
    }
    BattleWaitForActorAnimations();
    for (i = 0; i != BATTLE_ACTOR_SLOT_COUNT; i++) {
        if (g_BattleStateWork.slots[i].isGear == 0) {
            pSprite = g_BattleStateWork.slotSprites[i];
            if (pSprite != NULL && BattleGetActorConditionCode(i) != 8 &&
                (s8)pSprite->flags_0xAC.bytes[3] != 0x15) {
                if (BattleAbsDiff(((BattleSpriteState *)pSprite)->position.xWhole, g_BattleStateWork.slots[i].x) >= BATTLE_SLOT_SNAP_RANGE ||
                    BattleAbsDiff(((BattleSpriteState *)pSprite)->position.zWhole, g_BattleStateWork.slots[i].z) >= BATTLE_SLOT_SNAP_RANGE) {
                    ((SpriteBitsView *)pSprite)->unkAC_6 = 1;
                    ((BattleSpriteState *)pSprite)->targetPosition.x = g_BattleStateWork.slots[i].x;
                    ((BattleSpriteState *)pSprite)->targetPosition.z = g_BattleStateWork.slots[i].z;
                    ((BattleSpriteState *)pSprite)->targetPosition.y = 0;
                    SpritePlayAnimation(pSprite, 3);
                }
            }
        }
    }
    BattleWaitForActorAnimations();
    for (i = 0; i != BATTLE_ACTOR_SLOT_COUNT; i++) {
        if (g_BattleStateWork.slotSprites[i] != NULL) {
            ((SpriteBitsView *)g_BattleStateWork.slotSprites[i])->unkAC_6 = 0;
        }
    }
    for (i = 0; i != BATTLE_ACTOR_SLOT_COUNT; i++) {
        if (g_BattleStateWork.slots[i].isGear == 0) {
            pSprite = g_BattleStateWork.slotSprites[i];
            if (pSprite != NULL) {
                if ((s8)pSprite->flags_0xAC.bytes[3] != 0x15) {
                    BattleActorSetFacingFromSideFlag(i);
                }
                BattlePlayNewDeathAnimations();
                if (BattleGetActorConditionCode(i) != 8) {
                    anim = g_BattleConditionAnimIds[BattleGetActorConditionCode(i)];
                    if (g_BattleStateWork.slots[i].isGear == 0 &&
                        (anim != 0x15 || ((g_BattleActorSlotDoneMask >> SPRITE_SLOT(pSprite)) & 1) != 0)) {
                        if (anim == 1) {
                            anim = (s8)pSprite->flags_0xB0.bytes[0];
                        }
                        if (g_BattleStateWork.slots[i].flags == 0 && (s8)pSprite->flags_0xAC.bytes[3] != anim) {
                            SpritePlayAnimation(pSprite, anim);
                        }
                    }
                }
                newBits = BattleGetActorStatusEffectBits(i);
                oldBits = ((SpriteDataI3 *)pSprite->field_0x7C)->field_0xC;
                ((SpriteDataI3 *)pSprite->field_0x7C)->field_0xC = newBits;
                clearedBits = oldBits & ~newBits;
                addedBits = newBits & ~oldBits;
                for (bit = 0; bit != 16; bit++, addedBits >>= 1) {
                    if (addedBits & 1) {
                        switch (bit) {
                        case 5:
                        case 6:
                        case 7:
                        case 8:
                        case 9:
                        case 10:
                        case 11:
                        case 12:
                            break;
                        case 13:
                            BattleCreateSlotAnimationTask(pSprite, 9);
                            break;
                        case 14:
                            BattleCreateSlotAnimationTask(pSprite, 10);
                            break;
                        case 15:
                            BattleCreateSlotAnimationTask(pSprite, 11);
                            break;
                        }
                    }
                }
                addedBits = clearedBits;
                for (bit = 0; bit != 16; bit++, addedBits >>= 1) {
                    if (addedBits & 1) {
                        switch (bit) {
                        case 5:
                        case 6:
                        case 7:
                        case 8:
                        case 9:
                        case 10:
                        case 11:
                        case 12:
                            break;
                        case 13:
                            BattleInvokeSpriteCallbackForActor(pSprite, 9);
                            break;
                        case 14:
                            BattleInvokeSpriteCallbackForActor(pSprite, 10);
                            break;
                        case 15:
                            BattleInvokeSpriteCallbackForActor(pSprite, 11);
                            break;
                        }
                    }
                }
            }
        }
    }
}

extern BattleActor *g_BattleActors[];
extern void BattleQueueActorCommandOnTempStack(s32 slot, s32 mask, s32 command);
extern void BattleWaitAndFreeActorBuffers(void);

s32 BattlePlayNewDeathAnimations(void) {
    SpriteData *slots[BATTLE_SLOT_COUNT];
    BattleStateWork *pWork;
    SpriteData *pSprite;
    s32 i;
    s32 count;
    u8 flag;
    u8 pending;

    pWork = &g_BattleStateWork;
    count = 0;
    flag = 0;
    i = BattleCollectMaskedSlotActors(pWork->deadSlotMask &
                                          (pWork->deadSlotMask ^ g_BattleSlotBitMask),
                                      (void **)slots, (s32)g_BattleActingSprite);
    if (i != 0) {
        for (i--; i >= 0; i--) {
            pSprite = slots[i];
            if ((g_BattleActorSlotDoneMask >> SPRITE_SLOT(pSprite)) & 1) {
                slots[i] = NULL;
                continue;
            }
            pSprite->animScriptWaitTimer = 0;
            if (g_BattleStateWork.slots[SPRITE_SLOT(pSprite)].isGear != 0) {
                flag = 1;
                g_BattleActors[SPRITE_SLOT(pSprite)]->isBusy = 1;
                BattleQueueActorCommandOnTempStack(SPRITE_SLOT(pSprite), SPRITE_SLOT(pSprite), 0x15);
            } else if ((s8)pSprite->flags_0xAC.bytes[3] != 0x15) {
                SpritePlayAnimation(pSprite, 0x15);
            }
            count++;
            g_BattleSlotBitMask |= 1 << SPRITE_SLOT(pSprite);
        }
    }
    do {
        pending = 0;
        for (i = 0; i != count; i++) {
            if (slots[i] != NULL && slots[i]->pDefaultAnimFile != NULL &&
                slots[i]->animScriptWaitTimer != 0) {
                pending = 1;
            }
        }
        if (pending != 0 && count != 0) {
            BattleLoadArchiveEntryFile();
        }
        if (pending != 0 && count != 0) {
            BattleRunFrame();
        }
    } while (pending != 0);
    if (flag != 0) {
        BattleWaitAndFreeActorBuffers();
    }
    return count;
}

void BattleWaitForActorAnimations(void) {
    SpriteData *pSprite;
    s32 i;
    u8 needsWait;

    do {
        needsWait = 0;
        for (i = 0; i != BATTLE_ACTOR_SLOT_COUNT; i++) {
            pSprite = g_BattleStateWork.slotSprites[i];
            if (pSprite != NULL) {
                if (g_BattleStateWork.slots[i].isGear != 0) {
                    if (pSprite->pSpriteBytecode != NULL) {
                        needsWait = 1;
                    }
                } else if (BattleGetActorConditionCode(i) != 8) {
                    switch ((s8)pSprite->flags_0xAC.bytes[3]) {
                    case 0:
                    case 1:
                    case 5:
                    case 7:
                    case 14:
                    case 15:
                    case 20:
                    case 21:
                    case 22:
                    case 24:
                        break;
                    default:
                        if (g_BattleStateWork.slots[i].flags == 0 &&
                            (s8)pSprite->flags_0xAC.bytes[3] !=
                                g_BattleConditionAnimIds[BattleGetActorConditionCode(i)] &&
                            (s8)pSprite->flags_0xAC.bytes[3] != (s8)pSprite->flags_0xB0.bytes[0]) {
                            needsWait = 1;
                        }
                        break;
                    }
                }
            }
        }
        if (needsWait != 0) {
            BattleRunFrame();
        }
    } while (needsWait != 0);
}

s32 BattleComputeVectorDistance(VECTOR *pVec0, VECTOR *pVec1) {
    VECTOR v;

    v.vx = pVec0->vx - pVec1->vx;
    v.vy = pVec0->vy - pVec1->vy;
    v.vz = pVec0->vz - pVec1->vz;
    Square0(&v, &v);
    return SquareRoot0(v.vy + v.vz + v.vx);
}

s32 BattleComputeShortVectorDistance(SVECTOR *pVec0, SVECTOR *pVec1) {
    VECTOR v;

    v.vx = pVec0->vx - pVec1->vx;
    v.vy = pVec0->vy - pVec1->vy;
    v.vz = pVec0->vz - pVec1->vz;
    Square0(&v, &v);
    return SquareRoot0(v.vy + v.vz + v.vx);
}

s32 BattleComputeVectorDistance2D(DVECTOR vec0, DVECTOR vec1) {
    VECTOR v;

    v.vx = vec0.vx - vec1.vx;
    v.vz = vec0.vy - vec1.vy;
    Square0(&v, &v);
    return SquareRoot0(v.vx + v.vz);
}
