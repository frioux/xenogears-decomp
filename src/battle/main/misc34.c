#include "common.h"
#include "field/actor.h"
#include "battle/actor.h"
#include "psyq/libgte.h"
#include "system/sound.h"
#include "system/archive.h"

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
extern s32 g_BattlePendingCommand;
extern s32 g_BattleWaitFrameCounter;
extern s32 g_BattleTimerTask;
extern u8 g_FlagTimerWorkListAdds;
extern SpriteAnimPackage g_SpriteAnimPackageDirs5;

extern void func_800A9FF0(s32);
s32 BattleIsTimerTaskActive(void);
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
extern s32 BattleGetActorConditionCode(s32 slot);
extern void func_800C0564(void);
extern s32 func_800C0314(void);
extern void BattleActorSetFacingFromSideFlag(s32 index);
extern u16 FieldScriptClearAnimationOverrideIfFlag16(s32 slot);

// An absolute difference, spelled with the subtraction duplicated so gcc folds the
// negate into a reversed subu rather than emitting negu on a named difference.
#define BATTLE_ABS_DIFF(x) ((x) < 0 ? -(x) : (x))

// A sprite's battle slot number: the top two bits of flags_0xA8 are its low bits and
// the two low bits of flags_0xAC.flags its high bits. Written as two halves because
// retail loads the 0xA8 half first yet gives the `or` the 0xAC half's register as its
// destination, and only a statement of its own for the 0xA8 half reproduces both.
#define BATTLE_SLOT_INDEX_HIGH(pSprite) ((u32)(pSprite)->flags_0xA8 >> 30)
#define BATTLE_SLOT_INDEX_LOW(pSprite) (((pSprite)->flags_0xAC.flags & 3) << 2)
#define BATTLE_SLOT_INDEX(pSprite)                                            \
    (BATTLE_SLOT_INDEX_HIGH(pSprite) | BATTLE_SLOT_INDEX_LOW(pSprite))

/* One 0x1C-byte slot of the battle actor table at g_BattleStateWork. */
typedef struct {
    /* 0x00 */ u8 unk0[0x6];
    /* 0x06 */ u8 actorId; // which actor the slot holds, BATTLE_SLOT_CHARACTER_NONE when empty (g_BattleSlotActorIds)
    /* 0x07 */ u8 flags; // only masked and tested: bit 7 by BattleActorSlotHasFlag80, 0 means idle
    /* 0x08 */ u8 inUse; // set to 1 when the slot is claimed; every reader tests it against 0
    /* 0x09 */ u8 unk9;
    /* 0x0A */ u8 sideFlag; // non-zero faces the slot's sprite 0x800 (half a turn), the angle BattleActorSetFacingFromSideFlag passes to SpriteSetDirection
    /* 0x0B */ u8 unkB[0x3];
    /* 0x0E */ u16 x; // whole x the slot's sprite takes its 16.16 position from (misc29 BattleActorInitSpriteFromSlot)
    /* 0x10 */ u16 z;
    /* 0x12 */ u16 y; // the slot's height, published with x and z as a position triple by func_800AEF68
    /* 0x14 */ u8 unk14[0x8];
} BattleActorSlot; // Size: 0x1C

extern BattleActorSlot g_BattleStateWork[];
extern SpriteData *D_800C3E1C;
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

// One 6-byte point of the target-position path the battle state walks, in whole
// coordinates; 0xFFFF in y ends the path.
typedef struct {
    /* 0x0 */ u16 x;
    /* 0x2 */ u16 y;
    /* 0x4 */ u16 z;
} BattlePathPoint; // Size: 0x6

// The target-position path as it sits in the battle state work block. pathIndex in
// the battle state is the cursor into it.
typedef struct {
    /* 0x0000 */ u8 unk0000[0xA3C];
    /* 0x0A3C */ BattlePathPoint points[1];
} BattlePathTable;

// The battle state g_BattleState points at; only the field this unit reads.
typedef struct {
    /* 0x00 */ u8 unk00[0x2C];
    /* 0x2C */ s32 pathIndex;
} BattleStatePathCursor; // Size: 0x30

// Walks the actor one frame along the battle state's target-position path: while the
// path still has a point at the cursor the path step owns the actor, and once it ends
// the actor is put on its target position and turned toward the target.
void BattleStepActorAlongPath(BattleSpriteState *pActor, BattleSpriteState *pTarget) {
    BattlePathTable *pPath;
    BattleStatePathCursor *pState;
    s32 targetX;
    s32 targetZ;

    pState = (BattleStatePathCursor *)g_BattleState;
    pPath = (BattlePathTable *)g_BattleStateWork;
    if (pPath->points[pState->pathIndex].x == BATTLE_TARGET_POSITION_NONE &&
        pPath->points[pState->pathIndex].y == BATTLE_TARGET_POSITION_NONE) {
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
extern void func_800BE790(void);

// The animation the actor is playing is byte 3 of its 0xAC flag word.
void BattleActorWaitFramesWithCallback(s32 arg0, SpriteData *pSpriteData) {
    if (pSpriteData->pDefaultAnimFile == NULL) {
        BattleLoadStageActorArchive(arg0);
        return;
    }
    g_BattleWaitFrameCounter = 0;
    if ((s8)pSpriteData->flags_0xAC.bytes[3] != 0) {
        SpriteSetCallback(pSpriteData, BattleIncFrameCounter);
        SpritePlayAnimation(pSpriteData, (s8)pSpriteData->flags_0xAC.bytes[3]);
    }
    BattleLoadStageActorArchive(arg0);
    if ((s8)pSpriteData->flags_0xAC.bytes[3] != 0) {
        while (g_BattleWaitFrameCounter == 0) {
            func_800BE790();
        }
        SpriteSetCallback(pSpriteData, 0);
    }
}

void BattleUpdateActorSlotsIfStateExists(void) {
    if (g_BattleState != 0) {
        BattleUpdateCommandRows();
    }
}

s32 BattleGetAdjustedWaitCountdown(void) {
    return g_NumFlaggedTimerWorkListEntries - BattleIsTimerTaskActive();
}

s32 BattleIsTimerTaskActive(void) {
    return g_BattleTimerTask != 0;
}

void BattleSetPendingCommand(s32 arg0) {
    g_BattlePendingCommand = arg0;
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
// A view of g_BattleStateWork that reaches the per-slot sprite pointer table at
// 0x8C8C: each entry is the sprite the spawner made for that slot.
typedef struct {
    /* 0x0000 */ u8 unk0000[0x8C8C];
    /* 0x8C8C */ SpriteData *sprites[BATTLE_ACTOR_SLOT_COUNT];
} BattleSpriteSlots;

// Makes the actor of slot arg0 the current battle sprite and makes the actor of slot
// arg1 its target, which is also the only entry the model id table keeps.
void BattleSetCurrentSpriteAndTarget(s32 arg0, s32 arg1) {
    BattleSpriteSlots *pSlots;
    SpriteData **pTargetSlot;
    SpriteData *pSprite;

    pSlots = (BattleSpriteSlots *)g_BattleStateWork;
    pSprite = pSlots->sprites[arg0];
    if (pSprite == NULL) {
        return;
    }
    // The byte arithmetic (rather than &pSlots->sprites[arg1]) is what makes gcc add
    // the base before 0x8C8C, as retail does; the struct form comes out 99.64%.
    pTargetSlot = (SpriteData **)((u8 *)pSlots + (arg1 * 4) + 0x8C8C);
    D_800C3E1C = pSprite;
    pSprite->pTargetEntitySprite = *pTargetSlot;
    g_BattleActorSlotMask = 1 << arg1;
    g_BattleActorList[0] = (s32)*pTargetSlot;
    g_BattleActorList[1] = 0;
}
void BattleRemapActorModelId(SpriteData *pActor) {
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
s32 BattleFindTableEntryIndex(s32 arg0) {
    s16 count = g_BattleActorListCount;
    s32 i = 0;

    if (count != 0) {
        s32 *pEntry = g_BattleActorList;

        for (i = 0; i != count; i++) {
            if (pEntry[i] == arg0) {
                break;
            }
        }
    }
    return i;
}
void BattleTickCountersAndFreeUnitSlot(void) {
    s16 first = g_BattleDelayCounter + 1;
    s16 second = g_BattleActorDelayCounter + 1;

    g_BattleDelayCounter = first;
    g_BattleActorDelayCounter = second;
    if (first == 2) {
        func_800A9FF0(0xB);
    }
}
extern u8 g_BattleActorArchiveLoadPending;
extern void BattleWaitArchiveSync(void);
extern int ArchiveDecodeAlignedSize(u32 entryIndex);
extern void ArchiveReadFileToBuffer(s32 index, void *pBuffer, u32 arg2, u32 flags);
extern void func_8002DDE4(void *p0, s32 a1, s32 a2, s32 a3, s32 a4, s32 a5, s32 a6);

void BattleLoadArchiveEntryFile(void) {
    void *pBuffer;

    if (g_BattleActorArchiveLoadPending != 0) {
        BattleWaitArchiveSync();
        ArchiveSetIndex(ARCHIVE_DIR_BATTLE_SOUND, 0);
        pBuffer = HeapAlloc(ArchiveDecodeAlignedSize(1), 0);
        ArchiveReadFileToBuffer(1, pBuffer, 0, 0x80);
        BattleWaitArchiveSync();
        func_8002DDE4(pBuffer, 0, 0, 0, 0, 0, 0);
        func_800BE790();
        HeapFree(pBuffer);
        g_BattleActorArchiveLoadPending = 0;
    }
}
// Hands every live actor slot whose actorId is below 0x11 to the per-actor animation
// task, except the slot the current battle state owns (state mode 2). The 4-bit slot
// mode packs bits 30-31 of flags_0xA8 with bits 0-1 of flags_0xAC, so it is assembled
// from two pieces.
void BattleReleaseAllActorSlots(void) {
    s32 i;
    s32 mode;
    s32 high;
    s32 low;
    SpriteData *pSprite;

    if (g_BattleActorSlotMode == 0) {
        return;
    }
    BattleFreeActorArchiveAndSoundSeds();
    func_800BE790();
    func_800BE790();
    pSprite = D_800C3E1C;
    high = (u32)pSprite->flags_0xA8 >> 30;
    low = (pSprite->flags_0xAC.flags & 3) << 2;
    mode = low | high;
    for (i = 0; i != MAX_PARTY_MEMBERS; i++) {
        if (g_BattleStateWork[i].inUse != 0) {
            if (g_BattleActorSlotMode != 2 || i != mode) {
                if (g_BattleStateWork[i].actorId < 0x11) {
                    BattleQueueActorSlotTask(i);
                }
            }
        }
    }
    while (g_BattlePendingActorTaskCount != 0) {
        func_800BE790();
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
            func_800BE790();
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
void *BattleFindAnimationTask(SpriteData *pSprite, s32 arg1, s32 mode) {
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
            if ((s8)pTaskSprite->flags_0xAC.bytes[3] != arg1) {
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

void BattleInvokeSpriteCallbackForActor(void *arg0, s32 arg1) {
    BattleFindAnimationTask(arg0, arg1, 1);
}

// Builds the animation task of slot arg1 from the fifth battle animation package and
// makes the new sprite the actor's target for it.
void BattleCreateSlotAnimationTask(SpriteData *pActor, s32 arg1) {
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
    if (BattleFindAnimationTask(pActor, arg1, 0) != 0) {
        return;
    }
    pPackage = &g_SpriteAnimPackageDirs5;
    pAnims = pPackage->pAnimations;
    // The sum has to be spelled offset-first as integers: the pointer form
    // ((u8 *)pAnims + offset) makes gcc add the base first, which is 99.75%.
    offset = pAnims[arg1 + 1];
    pEntry = (u8 *)(offset + (s32)pAnims);
    saved = g_FlagTimerWorkListAdds;
    g_FlagTimerWorkListAdds = 0;
    pNew = func_80023B84(pActor, pEntry, pPackage);
    flags = pNew->flags_0xB0.flags;
    pNew->flags_0xAC.bytes[3] = arg1;
    pNew->pTargetEntitySprite = pActor;
    g_FlagTimerWorkListAdds = saved;
    pNew->flags_0xB0.flags = flags | 0x100;
}
// Clears the slot bit mask of every idle actor whose animation is one of the
// condition animations, re-seats the ones standing away from their slot, and then
// per live slot plays the condition's animation and starts/stops the extra
// animations the animation-override word's bits 13-15 select.
// Older rounds, kept because they are still true: a 4-minute permuter run on the 74.18% body found
// nothing (not re-run on this one); phase 2 was also tried with the sprite pointer initialised from
// the slot pointer and from the symbol (same result both ways), and the 0x8C8C reach was tried with
// the base as a u8* local, as (u8 *)g_BattleStateWork and as an s32 offset local (the last worse).
// 86.17% (1248 bytes vs retail 1228; 312 insns vs 307) under the unit preset XenoBattleTailCdk0.
// Structure is right: four slot loops, retail's three jump tables (17/11/11 words with the 4-byte
// alignment word after each) and retail's call order. This round replaced the phase-2
// BattleFixed16Vector pointer local with the header's BattleSpriteState view (position.xWhole /
// position.zWhole / targetPosition.xyz, the spelling misc27 matched with) and the phase-4
// byte-arithmetic sprite reach with the file's own BattleSpriteSlots view: 85.96 -> 86.17 and the
// local that only held a cast is gone. LOAD-BEARING spellings kept: the phase-1 switch index must
// be (s8) (a bare u8 index drops retail's sll 24/sra 24 pair); BATTLE_ABS_DIFF (duplicated
// subtraction) gives retail's reversed subu; the done-mask test must be ORed into the anim != 0x15
// test; the bit-13/14/15 switches need the empty case labels 5..12 or gcc emits a beq tree instead
// of retail's 11-word tables.
// RESIDUALS, all four measured again this round:
// (a) 0x8C8C: retail materialises the whole constant (li 0x8c8c; addu; lw 0(v0)), gcc splits it
//     (li 0x8000; addu; lw 3212(v0)) in phases 1-3 and (lui 0x1; addiu -29556; addu) in phase 4.
//     Same instruction count in phases 1-3, so only the register differs; phase 4 pays 2.
// (b) phase 4 keeps no invariant copy of g_BattleStateWork: retail holds it in s8/fp (`addiu
//     s8,v0,%lo; move s5,s8`), this body re-forms lui+addiu inside the loop and derives the slot
//     pointer as base+7 (`addiu s6,a2,7`, reads lbu 1(s6)/lbu 0(s6)) where retail anchors at +0
//     (lbu 8(s5)). A source local for the base is not enough: with the sprite reach indexed by i
//     the base is a rematerialisable symbol address, so gcc drops the register. Also the phase-4
//     added-bits table base is hoisted to s8 here where retail re-forms it in t0 per iteration.
// (c) phase 2 anchors the slot pointer at +0x10 (s1 = s2+16, reads -8/-2/0) and puts pSprite in s0
//     where retail has s1 = pSprite, s0 = pSlot anchored at +0; and the second half of the ||
//     takes the inverted branch shape (bltz + beqz + j, 3 instructions more than retail's
//     bgez/slti/subu/slti), which is gcc choosing a different false-target layout for the second
//     term only. Store order in the targetPosition triple also differs (y = 0 first here, retail
//     x, y, z) - the scheduler is on in this preset so statement order does not drive it.
// (d) prologue: pSlot and the sprite walker take s3/s2 swapped against retail's s2/s3.
// Tried and rejected this round: BATTLE_SLOT_INDEX with the operands swapped, i.e. ((flags & 3) <<
// 2) | (flags_0xA8 >> 30) so the `or` matches retail's operand order, 84.84 (registers cascade);
// phase 4 with the sprite base hoisted as (u8 *)g_BattleStateWork + 0x8C8C, 86.03 / 310 insns
// (2 instructions smaller but the score falls); -O3 46.64, -O1 73.53, gcc-2.6.0 does not compile -
// the preset is right. Not permuter-eligible (below 99%).
// ROUND 507 re-measured this park from scratch: the stored body is 86.17% / 1248 bytes / 312 insns
// against retail's 1228 / 307, so the 86.17 above is the real number (a later brief carried
// "99.00%", which this body has never scored). Three shapes measured, none better:
//  (a) `!(ABS_DIFF(dx) < 9 && ABS_DIFF(dz) < 9)` compiles BYTE-IDENTICALLY to the `>= 9 ||` form -
//      gcc canonicalises the two - so phase 2's inverted second diamond is not a polarity question.
//  (b) distinct walker locals per loop (pSlot1/2/4, pSpriteSlots1/2/3), which retail's own register
//      map argues for (phase 1 keeps its two walkers in s2/s3, phase 2 in s0/s2, and phase 3's base
//      in CALLER-saved a0 - one shared variable cannot produce a caller-saved home): 85.90% / 1244
//      / 311, 330 differing lines. Phase 3's base does move to v1 (caller-saved) as it must, but the
//      phase-1 s2/s3 pair still comes out swapped and the score falls.
//  (c) phase 4 with an adjusted table pointer ((SpriteData **)((u8 *)g_BattleStateWork + 0x8C8C),
//      indexed by i): 86.03% / 1240 / 310, 337 differing lines - the same numbers already recorded
//      above, so the phase-4 base remat is confirmed as the only cheap size win and it costs ratio.
// Residual is the (a)-(d) allocator contest above, not a spelling; parked at 86.17%.
// ROUND 628 low-band redo: un-parked and re-measured LIVE at 86.17% / 1248 bytes / 312 insns, so the stored number
// is real (retail: 1228 / 307). twin_for: no twin. m2c_draft agrees with this body's four phases, both walkers per
// phase and the three switches, so the STRUCTURE was never what is missing.
// ONE CHANGE THIS ROUND WAS WORTH THE WHOLE PARK: the phase-2 distance test written with its two absolute differences
// named as locals (`dx = BATTLE_ABS_DIFF(...); dz = BATTLE_ABS_DIFF(...); if (dx >= 9 || dz >= 9)`) instead of inline in
// the `||`. Inline, gcc DISTRIBUTES the second comparison (`bltz` / `slti`+`beqz` / `j`+`addiu s1,s1,28`) and the body
// pays 5 instructions: 1248 / 312 and an extra block in the loop latch. Named, both diamonds take retail's join shape
// (`bgez` + `slti` / `subu` / `slti` then ONE `bnez`) and the body is retail's EXACT 1228 bytes / 307 insns for
// 85.50% - 0.67 points lower on objdiff but the first body of this function that can ever link, and the diff is now a
// pure callee-saved permutation rather than a permutation plus 5 stray instructions. That is the body parked here; the
// 86.17 / 1248 / 312 variant is one line away (inline the two differences back into the `||`).
// Residual map now: retail pSlot=s2 walker=s3 pSprite=s1 anim-temp=s0, this body pSlot=s3 walker=s2 anim-temp=s1
// pSprite=s0 - the two pairs s0/s1 and s2/s3 are mirrored, s4=i, s5=bitmask-hi, s6=animIds, s7=jtbl1, fp=base all
// already retail's. Plus three cse/anchor artifacts: phase 2 bases the slot off pSlot+16 (`addiu s1,s2,16`, then
// lbu -8 / lhu -2 / lhu 0) where retail anchors at +0 in s0; phase 4 does the same at pSlot+7 (`addiu s6,a2,7`) and
// re-forms the base `lui a2 / addiu a2 / addu v0,v0,a2` per iteration where retail keeps fp; and phase 4 hoists
// jtbl_80070B50 into s8 where retail re-forms it in t0 per iteration.
// Measured dead this round on the 85.50 body: the two walker inits swapped (`pSpriteSlots` first) is BYTE-IDENTICAL
// (85.50 / 1228 / 307), and `do { } while (0);` between them is 83.36%. Earlier rounds already measured the index form,
// distinct walker locals per loop (85.90 on the 1248 body), the (u8*)g_BattleStateWork+0x8C8C table pointer (86.03),
// both polarity forms of the && test (byte-identical), -O3 46.64 / -O1 73.53 / 2.6.0 does not compile, and a 4-minute
// permuter run on the older body. Not permuter-eligible below 99%.
// ROUND 646 re-measured LIVE (un-parked; the stored note is real): 85.50% / 1228 bytes / 307 insns = retail's exact
// size, 335 differing lines. Four measurements, one kept:
//  (1) KEPT: the round-629 lever from func_800C0564 (levers.md "A POINTER PLUS A CONSTANT LARGER THAN 16 BITS") applied
//      to the three inline `*(SpriteData **)(pSpriteSlots + 0x8C8C)` sites, through a `pSpriteReach = pSpriteSlots + 0x8C8C;`
//      statement: phases 1-3 now materialise the constant WHOLE (`li v0,0x8c8c / addu v0,s2,v0 / lw s0,0(v0)`, retail's
//      three instructions) instead of splitting it (`li v0,0x8000 / lw s0,3212(v0)`): 85.50 -> 85.52, same 1228 / 307.
//  (2) The inline short-circuit `A >= 9 || B >= 9` IS retail's own phase-2 shape and reproduces retail's FIRST diamond
//      exactly, but gcc distributes the SECOND (`bltz` / `slti` / `beqz` / `nop` / `j` / `addiu s1,s1,28`): 86.19% /
//      1248 / 312, five instructions over retail, so it can never link. Swapping the two terms is the same (86.18 / 1248 /
//      312) - the penalty is on whichever term is second, so the exact-size body keeps the named dx/dz spelling.
//  (3) Distinct walker locals per phase (retail's own register map argues for it: phase 3's base lives in caller-saved a0,
//      which one pseudo live across both func_800C0564 calls cannot produce), with the reach statements kept: 85.24% /
//      1224 / 306 - one instruction SHORT, unlinkable, and the mirror stays.
//  (4) `pSpriteSlots = (u8 *)pSlot;` for the phase-1/2 walker inits: byte-identical to (1) (cse folds it). The bottom
//      increments swapped (`pSpriteSlots += 4;` first) is worse: 85.42 / 1228 / 307.
// Residual is unchanged and still the (a)-(d) allocator contest above: the s0/s1 and s2/s3 mirrors plus the +0x10 / +7
// pointer anchors. Not permuter-eligible below 99%.
// ROUND 667 re-measured LIVE (un-parked, this exact body): 85.52% / 1228 bytes / 307 insns = retail's exact size and count, 331 differing lines. No new best found this round, so the body is unchanged and the residual stands where round 628/646 left it: the two same-valued pointer pairs (pSlot/walker, pSprite/anim-temp) are mirrored against retail's s2/s3 and s1/s0, plus the phase-2 +0x10 and phase-4 +7 pointer anchors. The -da/-dl/-dg dump for THIS body reads '31 regs to allocate: 84 88 131 156 170 87 81 153 167 86 90 276 93 289 279 89 83 80 ...', i.e. nine callee-saved slots and twenty call-clobbered ones in the contest, and the four mirrored values sit at processing positions 1 (84) and 2 (88) - anim-temp and pSprite, which retail also puts in s0/s1 - so the mirror is confined to the pSlot/walker pair below them and the earlier declaration-order/init-order/live-range readings apply unchanged. Not permuter-eligible below 99%.
// ROUND 687: 86.50% / 1228 bytes / 307 insns = retail's exact size and count, 265 differing lines (was 85.52 / 331 lines).
// ONE CHANGE THIS ROUND WAS WORTH 1.0 POINT AND 66 DIFFERING LINES: the phase-4 condition anim id was written back into the
// variable the phase-1 switch arm loads, so ONE allocno spanned the whole function; giving the tail its own local (condAnim)
// splits that live range and lets the short phase-1 temp take its own register (round-587 lever 'a tail pointer written back
// into an earlier variable defeats the whole hand-out'). Retail's phase-4 anim id lives in caller-saved a1 with no call
// between its uses, which is the evidence the original had two variables there.
// ALSO KEPT from this round: phase 3's sprite-table walker split into its own pSpriteSlots3 (85.52 -> 85.46 alone, i.e. it
// costs 0.06 but moves phase 3's base into caller-saved v1 the way retail has it in a0; the two edits together are 86.50).
// MEASURED DEAD THIS ROUND on the 86.50 body: phase 2's slot walker split into its own pSlot2 -> 86.21% / 1224 bytes / 306
// insns, one instruction SHORT and unlinkable (the split loses the loop's own copy), so the shared pSlot stays.
// Residual: the s0/s1 (pSprite vs anim-temp) and s2/s3 (pSlot vs sprite walker) mirrors are exact ties - equal refs and live
// length in phase 1 - plus the phase-2 +0x10 and phase-4 +7 pointer anchors and phase 4's per-iteration base remat.

// ROUND 728 re-measured LIVE (86.50 / 1228 / 307, 265 lines) then IMPROVED: 86.73% / 1228 bytes / 307 insns = retail's exact
// size, differing lines 265 -> 251. THE OR-LEVER FROM THIS FILE'S func_800C0314 PARK (levers.md f-a-half-hoisted-operand-
// in-its-own-local-gives-retail-or-destination) APPLIES HERE TOO and is now in the body at both BATTLE_SLOT_INDEX sites:
// - PHASE 1's bitmask-clear site takes the C0314 shape exactly - block-scoped u32 slotHigh, the A8 half in a statement of
//   its own, the | written AC-half-LEFT (BATTLE_SLOT_INDEX_LOW | slotHigh) - and the whole nor/and/sh block is now SHARED
//   CONTEXT with retail. That site is closed.
// - PHASE 4's done-mask site cannot take a separate statement (the A8 load must stay inside the condAnim == 0x15 arm of
//   the ||), so the high half is an EMBEDDED assignment inside the shift and the | TREE ORDER decides the or destination:
//   HIGH-left, ((slotHigh = BATTLE_SLOT_INDEX_HIGH(pSprite)) | BATTLE_SLOT_INDEX_LOW(pSprite)), gives retail's LOAD ORDER
//   (lw a0,168 before lw v0,172, srl before andi/sll) = 86.73 / 251 lines, the kept body; LOW-left, (LOW | (slotHigh =
//   HIGH)), gives retail's or DESTINATION (or v1,v1,a0, AC side) but hoists the andi/sll above the srl and swaps the two
//   loads: 85.15 / 251 lines. Load order and or-destination are exclusive from the tree order at this embedded site.
// - PHASE 4 residual left: ours or a0,a0,v1 + srav v0,v0,a0 (index in a0 = the high half's own register, done mask in v0)
//   against retail or v0,v0,a0 + srav v1,v1,v0 - the same dest/register mirror. NEXT STEP, untried: un-nest the || so the
//   assignment can be a real statement inside the arm (if (pSlot->inUse == 0) { if (condAnim == 0x15) slotHigh = ...; if
//   (condAnim != 0x15 || (mask >> (LOW | slotHigh)) ...) } ) - attempted this round and reverted when the extra brace
//   broke the build mid-edit; measure it before assuming the branch shape survives.
// Also re-measured dead this round: the chain spelling pSpriteSlots = (u8 *)pSlot in phase 2 is BYTE-IDENTICAL to the
// direct init (same as func_800C0564's note). Everything else unchanged from round 687: the phase-2 +0x10 and phase-4 +7
// pointer anchors are the load-pair bias family (see this round's func_800C0564 lever addendum: the bias is created
// whenever the walker's value is expressible off a live base register, and only a surviving move copy pins it at +0),
// plus the s2/s3 increment-order ties. Below 99%: no permuter run.
// ROUND 771 re-measured LIVE (un-parked, this exact body): 86.75% / 1228 bytes / 307 insns = retail's exact size and
// count, 249 differing lines - the stored numbers are real and the body is LINKABLE-sized. READ THE TWO PARKS IN THIS
// UNIT TOGETHER: this function's phase-4 residual (ours s6 = pSlot+7 biased walker, clearedBits pushed to s5, jtbl
// hoisted into the freed register) is the SAME cse1 artifact that holds func_800C0564 at 92.67 - two source pointer
// walkers of equal value get ONE register and the second one is re-expressed as a +offsetof(first field read) alias.
// Both bodies are instruction-exact and neither is reachable by pointer spelling (see that park's rounds 683/708/728/738
// and levers.md 'a-two-walkers-initialised-from-one-value-are-cse-ed-into-one-plus-a-biased-alias'). Closing one closes
// the other; the untried direction is denying cse the equivalence, which no source shape in either park reached.
// ROUND 749 re-measured LIVE at 86.73 / 1228 / 307, then IMPROVED to 86.75% / 1228 bytes / 307 insns (retail's exact
// size and count), differing lines 251 -> 249: phase 3's sprite read now goes through its own pSprite3. That split does NOT
// change the score by itself (+0.02) but it moves phase 3's sprite value out of callee-saved s1 into CALLER-saved a0, where
// retail has caller-saved v1 - i.e. s1 no longer has a phase-3 live range to keep alive across the loop. Residual there is now
// a pure a0/v1 mirror: retail base walker a0 + sprite v1, ours base walker v1 + sprite a0, with a1=11, a2=-65, a3=0x8c8c and
// the preheader constant order already retail's except that the base lui/addiu still comes FIRST (retail emits it last).
// Measured dead this round on the 86.75 body: (a) the phase-3 walker bump moved into the for-increment list
// (for (i = 0; i != 11; i++, pSpriteSlots3 += 4)) is BYTE-IDENTICAL - same 86.75 / 249 rows; (b) phase 3 reusing the shared
// pSpriteSlots walker instead of pSpriteSlots3 is 85.45 / 1224 / 306, one instruction SHORT and unlinkable.
// NEW RESIDUAL MAP (worth more than the phase-4 or-destination note below): the phase-4 callee-saved hand-out is
// {retail: s5=pSlot walker, s6=clearedBits, s8=&g_BattleStateWork, NO table register} against {ours: s5=clearedBits,
// s6=pSlot+7, s8=.rodata+72, base re-formed from the symbol per iteration}. The two are CAUSALLY LINKED: retail's s6 still
// holds clearedBits when the first phase-4 bit loop starts, so loop.c has no free callee-saved register and retail re-forms
// jtbl_80070B50 in t0 INSIDE the loop; ours frees s6 (clearedBits took s5) and hoists the table into it, then pays a
// lui/addiu of g_BattleStateWork per iteration for the sprite address instead. Closing the s5/s6 pSlot-vs-clearedBits tie
// is therefore worth more than it looks: it should close the phase-4 table row AND the per-iteration base remat together.
// Its evidence in retail is the same cse alias this file's func_800C0564 park already documented (round 683): pSlot/pSprites
// are two source walkers from one value, so cse re-expresses one as a biased alias - here addiu s6,a3,7 with lbu 1(s6) and
// lbu 0(s6), the +0x10 bias in phase 2 and the plain move in retail being the same family.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc34", func_800BFE48);
#else
void func_800BFE48(void) {
    BattleActorSlot *pSlot;
    SpriteData *pSprite;
    SpriteDataI3 *pAnimState;
    u8 *pSpriteSlots;
    u8 *pSpriteSlots3;
    SpriteData *pSprite3;
    u8 *pSpriteReach;
    BattleSpriteSlots *pSprites;
    s32 anim;
    s32 condAnim;
    s32 dx;
    s32 dz;
    s32 i;
    s32 bit;
    u16 oldBits;
    u16 newBits;
    u16 addedBits;
    u16 clearedBits;

    pSlot = g_BattleStateWork;
    pSpriteSlots = (u8 *)g_BattleStateWork;
    for (i = 0; i != BATTLE_ACTOR_SLOT_COUNT; i++) {
        if (pSlot->inUse == 0) {
            u32 slotHigh;

            pSpriteReach = pSpriteSlots + 0x8C8C;
            pSprite = *(SpriteData **)pSpriteReach;
            if (pSprite != NULL && BattleGetActorConditionCode(i) != 8) {
                switch ((s8)pSprite->flags_0xAC.bytes[3]) {
                case 5:
                case 7:
                case 14:
                case 15:
                case 21:
                    anim = (s8)pSprite->flags_0xAC.bytes[3];
                    if (anim != g_BattleConditionAnimIds[BattleGetActorConditionCode(i)]) {
                        SpritePlayAnimation(pSprite, 0x10);
                        slotHigh = BATTLE_SLOT_INDEX_HIGH(pSprite);
                        g_BattleSlotBitMask &= ~(1 << (BATTLE_SLOT_INDEX_LOW(pSprite) | slotHigh));
                    }
                    break;
                }
            }
        }
        pSlot++;
        pSpriteSlots += 4;
    }
    func_800C0564();
    pSlot = g_BattleStateWork;
    pSpriteSlots = (u8 *)g_BattleStateWork;
    for (i = 0; i != BATTLE_ACTOR_SLOT_COUNT; i++) {
        if (pSlot->inUse == 0) {
            pSpriteReach = pSpriteSlots + 0x8C8C;
            pSprite = *(SpriteData **)pSpriteReach;
            if (pSprite != NULL && BattleGetActorConditionCode(i) != 8 &&
                (s8)pSprite->flags_0xAC.bytes[3] != 0x15) {
                dx = BATTLE_ABS_DIFF(((BattleSpriteState *)pSprite)->position.xWhole - pSlot->x);
                dz = BATTLE_ABS_DIFF(((BattleSpriteState *)pSprite)->position.zWhole - pSlot->z);
                if (dx >= 9 || dz >= 9) {
                    pSprite->flags_0xAC.flags |= 0x40;
                    ((BattleSpriteState *)pSprite)->targetPosition.x = pSlot->x;
                    ((BattleSpriteState *)pSprite)->targetPosition.y = 0;
                    ((BattleSpriteState *)pSprite)->targetPosition.z = pSlot->z;
                    SpritePlayAnimation(pSprite, 3);
                }
            }
        }
        pSlot++;
        pSpriteSlots += 4;
    }
    func_800C0564();
    pSpriteSlots3 = (u8 *)g_BattleStateWork;
    for (i = 0; i != BATTLE_ACTOR_SLOT_COUNT; i++) {
        pSpriteReach = pSpriteSlots3 + 0x8C8C;
        pSprite3 = *(SpriteData **)pSpriteReach;
        if (pSprite3 != NULL) {
            pSprite3->flags_0xAC.flags &= ~0x40;
        }
        pSpriteSlots3 += 4;
    }
    pSprites = (BattleSpriteSlots *)g_BattleStateWork;
    pSlot = g_BattleStateWork;
    for (i = 0; i != BATTLE_ACTOR_SLOT_COUNT; i++) {
        if (pSlot->inUse == 0) {
            u32 slotHigh;

            pSprite = pSprites->sprites[i];
            if (pSprite != NULL) {
                if ((s8)pSprite->flags_0xAC.bytes[3] != 0x15) {
                    BattleActorSetFacingFromSideFlag(i);
                }
                func_800C0314();
                if (BattleGetActorConditionCode(i) != 8) {
                    condAnim = g_BattleConditionAnimIds[BattleGetActorConditionCode(i)];
                    if (pSlot->inUse == 0 &&
                        (condAnim != 0x15 ||
                         ((g_BattleActorSlotDoneMask >>
                           ((slotHigh = BATTLE_SLOT_INDEX_HIGH(pSprite)) |
                            BATTLE_SLOT_INDEX_LOW(pSprite))) &
                          1) != 0)) {
                        if (condAnim == 1) {
                            condAnim = (s8)pSprite->flags_0xB0.bytes[0];
                        }
                        if (pSlot->flags == 0 && (s8)pSprite->flags_0xAC.bytes[3] != condAnim) {
                            SpritePlayAnimation(pSprite, condAnim);
                        }
                    }
                }
                newBits = FieldScriptClearAnimationOverrideIfFlag16(i);
                pAnimState = (SpriteDataI3 *)pSprite->field_0x7C;
                oldBits = pAnimState->field_0xC;
                pAnimState->field_0xC = newBits;
                clearedBits = oldBits & ~newBits;
                addedBits = newBits & ~oldBits;
                for (bit = 0; bit != 16; bit++) {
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
                    addedBits >>= 1;
                }
                for (bit = 0; bit != 16; bit++) {
                    if (clearedBits & 1) {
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
                    clearedBits >>= 1;
                }
            }
        }
        pSlot++;
    }
}
#endif











// The battle state work block as the slot pass reads it: the actor slot rows at the
// start and the 0x8000 flag word the pass clears its bit from.
typedef struct {
    /* 0x0000 */ BattleActorSlot slots[BATTLE_ACTOR_SLOT_COUNT];
    /* 0x0134 */ u8 unk0134[0x904];
    /* 0x0A38 */ u16 slotFlag8000Mask;
} BattleSlotWorkView;

extern BattleActor *g_BattleActors[];
extern void func_800BEE2C(s32 slot, s32 mask, s32 command);
extern void BattleWaitAndFreeActorBuffers(void);

// 98.55% under the unit preset XenoBattleTailCdk0 (gcc-2.7.2-cdk-psx, -G0 -O2) at 592 bytes / 148 insns =
// retail's exact size, 48 differing lines (the old park was 97.66 / 90 lines), and the whole callee-saved map is
// now retail's: s3 = flag, s4 = g_BattleSlotBitMask %hi, s0 = pWork then the slots base, s1 = i, s2 = count,
// s5 = g_BattleActors, s6 = the loop-invariant copy of pWork.
// LOAD-BEARING spellings: the collect mask is `m & (m ^ bitMask)` (xor+and, NOT `& ~mask`, which gives nor+and);
// the loop guard is `if (i != 0) { for (i--; i >= 0; i--) }` (retail's redundant beqz/bltz pair); the slot index
// must stay an inline MACRO at all four sites (a local collapses three recomputations and costs 18 instructions);
// func_800BEE2C takes the index TWICE (retail sets a1 = a0 in the jal's delay slot); `pending` must be a u8 (both
// of its tests are andi 0xFF); and the WANT-WAIT LOOP NEEDS ITS OWN SPRITE LOCAL (`pWaitSprite`, not the first
// loop's pSprite) - one shared variable makes that pseudo live across loop 1's calls, gcc gives it a callee-saved
// register and the whole hand-out rotates (97.66 / 90 lines). Retail's stream says the same: loop 1's sprite is
// s0, the wait loop's is v1 (caller-saved, no call in that loop).
// SECOND GUARD: it must not be `count == 0`. Retail guards BOTH calls, but a second `count == 0` is deleted by
// the jump optimizer (146 insns / 584 bytes = 97.23, two instructions short, so it could never link). `i == 0`
// - i is the wait-loop counter, and it equals count after the loop - survives and gives retail's size. Its only
// delta is the register: retail's branch reads s2 (count), this body s1 (i).
// RESIDUALS, all that is left:
// (a) The `|` operand order of BATTLE_SLOT_INDEX at all four sites. Retail's or is `or dst, <flags_0xAC part>,
//     <flags_0xA8 part>` while this body's is the reverse, which also swaps two temporaries per site (retail's
//     done-mask value in v1 against v0, and so on). Swapping the macro's operands to the AC-first order DOES
//     flip the or but also makes gcc load 0xAC before 0xA8 where retail loads 0xA8 first: 91.74% / 60 lines, so
//     the current order is the better of the two and the pair is not reachable from the source order alone (this
//     preset runs with -fschedule-insns, so retail's load order is a scheduler artifact).
// (b) The hand-out below s3: this is where the old park's "s3/s4 wall" came from and it is settled. The -da/-dl/
//     -dg dump (cc1 -G0 -O2 on build/src/battle/main/misc34.c.i) of the 97.66 body read "14 regs to allocate:
//     81 191 122 82 85 100 83 186 84 80 88 160 136 115" with 84 = the flag at "6 times across 109 insns" and 186
//     = the address of the `slots` array, formed after loop 1, at "3 times across 22 insns"; 186 came one place
//     earlier and took 19. The old note blamed the QI size term of the priority quotient, and that is WRONG:
//     `s32 flag` with a (u8) test does make the pseudo SI (the dump drops its "1 bytes") and the emitted code is
//     BYTE-IDENTICAL with the same processing order, i.e. this cc1's allocno weight is word-based and the mode
//     width cannot move a hand-out. What moved it was the pWaitSprite split above.
// (c) Below 99%: no permuter run. Preset screened earlier and confirmed right: -O3 75.47, -O1 67.68, 2.6.0 56.72.
// ROUND 629 re-measured the stored body LIVE: 98.55% / 592 bytes / 148 insns = retail's exact size, 48
// differing lines (the earlier '91.74' in the brief is the AC-first spelling, re-confirmed below).
// NEW measurement this round, the comma-sequenced scratch local: `#define BATTLE_SLOT_INDEX(p)\
// (slotHigh = (u32)(p)->flags_0xA8 >> 30, (((p)->flags_0xAC.flags & 3) << 2) | slotHigh)` gives retail's
// `or` DESTINATION (the AC-side register, `or v0,v0,a1`) at all four sites - the one shape out of three
// that does - but it costs one instruction (149 vs retail 148: an extra load-delay nop after
// `lw s0,0(a0)`) and the score drops to 94.78%, so the destination and the size are exclusive from source
// and the A8-first inline macro (98.55) stays the best body. Confirmed again: the AC-first swap is 91.74 /
// 60 lines. Remaining residual is therefore still (a) the or-destination/register permutation at the four
// sites and (b) the second wait-loop guard's branch register (retail `beqz s2` = count, this body
// `beqz s1` = i; `count == 0` is deleted by the jump optimizer and was already measured at 146 insns).
// ROUND 649 re-measured LIVE: 98.55% / 592 bytes / 148 insns = retail's exact size. Two NEW attempts, neither better. (1) A block-scoped s32 local for the A8 half at site A only (`slotHi = (s32)(pSprite->flags_0xA8 >> 30);` then `slotHi | (ACpart)`) does force the A8 load first and the ACLAST or, but local-alloc folds the local straight back: the shift degrades srl to sra and the score drops to 98.14% / 50 lines, i.e. the OR DESTINATION still follows the tree order, not the statement order. (2) PERMUTER, first run ever on this body: 4 min / 2 jobs / 1747 iterations, RESULT PERMUTER_NONE base=215 best=215 - it cannot reach the or-operand tie either. Residuals (a) and (b) below stand as the only two, and (a) is one root cause producing all four or-sites plus their v0/v1 swaps.
// 99.39% / 592 bytes / 148 insns = retail's exact size under XenoBattleTailCdk0, 20 differing lines
// (was 98.55 / 48 lines). THE ROUND-629/649 RESIDUAL (a) IS CLOSED, by levers.md
// "f-a-half-hoisted-operand-in-its-own-local-gives-retail-or-destination" (battle/misc30, same
// preset): every site's `or` now has retail's AC-half register as its destination AND retail's
// load/op order, because the flags_0xA8 half gets a STATEMENT OF ITS OWN and the `|` is written
// AC-half-LEFT. Round 649 missed this by keeping the `|` A8-left after the local (98.14).
// The call-argument site needs its OWN variable for that half (`callHigh`, block-scoped): with the
// shared `slotHigh` the reload lands in v1 where retail reuses the loaded word's v0 (99.32 vs
// 99.39). A shadowing block-scoped `slotHigh` is NOT the same body: 151 insns, 95.91.
// Sites now exact: the inUse test and the g_BattleActors store (both share one index computation, as
// retail does), func_800BEE2C's two arguments (one computation plus move a1,a0) and the bitmask OR.
// TWO RESIDUALS LEFT, both leave the body at retail's 148 insns so it links only if they close:
// (a) the done-mask site (loop 1 head): retail `lui v1 / lhu v1 / lw v0,172 / andi v0 / sll v0 /
//     or v0,v0,a0 / srav v1 / andi v1 / beqz v1`, this body its mirror (AC half in v1, done mask in
//     v0, `or a0,a0,v1`). The local spelling that closed the other three sites gives this site
//     retail's `or` but costs one instruction: the A8 load then follows `lw s0,0(a1)` directly and
//     its load-delay slot becomes a nop, because sched1 stops filling that slot with the done mask
//     `lhu` (149 insns / 596 bytes / 94.78). A `doneMask` local placed before the statement is
//     BYTE-IDENTICAL (copy propagation folds it back), so the mask read cannot be pinned earlier.
// (b) the second wait-loop guard reads `beqz s1` (i) where retail reads `beqz s2` (count):
//     `count == 0` there is deleted by the jump optimizer (146 insns), `i == 0` survives and is the
//     same test because i == count after the loop.
// Permuter: 3 min / 2 jobs / 1077 iterations on this body, PERMUTER_NONE base=90 best=90.
// Preset confirmed earlier: -O3 75.47, -O1 67.68, gcc-2.6.0 56.72.
// ROUND 668 (redo lane): 99.97% / 592 bytes / 148 insns = retail's exact size, TWO differing lines. Residual (a)
// IS CLOSED, and it is the same lever a THIRD time, at the one site the lever's note said was unreachable: the
// done-mask site takes a BLOCK-SCOPED local of its OWN (`u32 checkHigh;` as the first declaration of the loop-1
// body, then `mask >> (BATTLE_SLOT_INDEX_LOW(pSprite) | checkHigh)`) and NOT the shared `slotHigh`. The 149-insn /
// 94.78 cost the lever note recorded is the SHARED-local spelling, whose multi-def allocno pins the A8 load one
// statement later; a per-site local keeps the load where it is and sched1 still puts the done-mask `lhu` in
// `lw s0,0(a1)`'s delay slot. All four `or` sites now carry retail's registers, the whole 19-line hunk is gone.
// THE ONE RESIDUAL LEFT is (b): retail's second wait-loop guard is `beqz s2` (count), this body `beqz s1` (i).
// The two are the same test because i == count after the scan loop, so the quantity is a spelling question, and
// the deletion is WHAT KILLS EVERY `count` SPELLING: the guard is dominated by the first guard, gcc's jump pass
// deletes a second condition whose RTL tree it has already seen, and that costs the branch AND the `pending = 0`
// that fills its delay slot (146 insns / 584 bytes, so it can never link). Measured this round, all 146 unless
// noted: plain `count == 0` after the call (146), nested `if (count != 0) { load; if (count != 0) call; }` (146),
// `if (count != 0) call;` without the guard (146), `if ((u32)count < 1) continue;` (146 - unsigned `< 1` folds to
// the same tree). TWO SHAPES SURVIVE the deletion because their tree is not the first guard's, and both read s2:
// `if (count < 1) continue;` gives retail's size and `beqz s2`'s register but a `blez` opcode (148 / 592 /
// 99.59), and `if (i == 0)` gives 148 / 592 / 99.97 with `beqz s1`. So the branch OPCODE and the branch REGISTER
// are exclusive from source on this body; the 99.97 body (i == 0) is the one kept. `goto rescan;` for both guards
// is 146 too, so the label spelling does not change the deletion.
// NEXT, if anyone retries: the surviving `count < 1` proves a NON-eq tree to zero is what gets past the jump
// pass, so the missing shape is an eq-shaped tree gcc does not recognise as the same comparison - not a
// register/spelling question, and not a permuter one (the permuter mutates expressions, not the CFG guard).
// ROUND 677 re-measured LIVE: 99.97% / 592 bytes / 148 insns = retail's exact size, ONE differing line
// (`beqz s1` = i here against retail's `beqz s2` = count). Three spellings measured this round, all 146 / 584 /
// 98.65 with the second guard deleted together with its delay-slot `move a1,zero` exactly as before: plain
// `if (count == 0) continue;` (the deletion reproduces), the inverted flat form
// `if (count != 0) { func_800BE790(); }`, and - the one that settles the mechanism - a REAL BASIC-BLOCK
// BOUNDARY in front of the guard (`while (count != 0) { func_800BE790(); break; }`, whose loop head is a
// CODE_LABEL reached by fall-through): the branch still goes. So the redundancy proof is NOT block-local and no
// label between the call and the test can keep it; only a DIFFERENT PSEUDO could, and retail's s0-s6 are all
// occupied (s0 slots base, s1 i, s2 count, s3 flag, s4 bitmask hi, s5 g_BattleActors, s6 pWork), so a second
// copy of count costs a save and the frame. The park closes on that argument, not on spellings. No permuter run:
// three are already recorded on this exact body (base=90 best=90).
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc34", func_800C0314);
#else
s32 func_800C0314(void) {
    SpriteData *slots[BATTLE_SLOT_COUNT];
    BattleSlotWorkView *pWork;
    SpriteData *pSprite;
    SpriteData *pWaitSprite;
    u32 slotHigh;
    s32 i;
    s32 count;
    u8 flag;
    u8 pending;

    pWork = (BattleSlotWorkView *)g_BattleStateWork;
    count = 0;
    flag = 0;
    i = BattleCollectMaskedSlotActors(pWork->slotFlag8000Mask &
                                          (pWork->slotFlag8000Mask ^ g_BattleSlotBitMask),
                                      (void **)slots, (s32)D_800C3E1C);
    if (i != 0) {
        for (i--; i >= 0; i--) {
            u32 checkHigh;

            pSprite = slots[i];
            checkHigh = BATTLE_SLOT_INDEX_HIGH(pSprite);
            if ((g_BattleActorSlotDoneMask >> (BATTLE_SLOT_INDEX_LOW(pSprite) | checkHigh)) & 1) {
                slots[i] = NULL;
                continue;
            }
            pSprite->animScriptWaitTimer = 0;
            slotHigh = BATTLE_SLOT_INDEX_HIGH(pSprite);
            if (g_BattleStateWork[BATTLE_SLOT_INDEX_LOW(pSprite) | slotHigh].inUse != 0) {
                u32 callHigh; // its own variable: the store above leaves the flags reload

                flag = 1;
                g_BattleActors[BATTLE_SLOT_INDEX_LOW(pSprite) | slotHigh]->isBusy = 1;
                callHigh = BATTLE_SLOT_INDEX_HIGH(pSprite);
                func_800BEE2C(BATTLE_SLOT_INDEX_LOW(pSprite) | callHigh,
                              BATTLE_SLOT_INDEX_LOW(pSprite) | callHigh, 0x15);
            } else if ((s8)pSprite->flags_0xAC.bytes[3] != 0x15) {
                SpritePlayAnimation(pSprite, 0x15);
            }
            count++;
            slotHigh = BATTLE_SLOT_INDEX_HIGH(pSprite);
            g_BattleSlotBitMask |= 1 << (BATTLE_SLOT_INDEX_LOW(pSprite) | slotHigh);
        }
    }
    for (;;) {
        pending = 0;
        for (i = 0; i != count; i++) {
            pWaitSprite = slots[i];
            if (pWaitSprite != NULL && pWaitSprite->pDefaultAnimFile != NULL &&
                pWaitSprite->animScriptWaitTimer != 0) {
                pending = 1;
            }
        }
        if (pending == 0) {
            break;
        }
        if (count == 0) {
            continue;
        }
        BattleLoadArchiveEntryFile();
        if (i == 0) {
            continue;
        }
        func_800BE790();
    }
    if (flag != 0) {
        BattleWaitAndFreeActorBuffers();
    }
    return count;
}
#endif













// 92.65% at retail's EXACT 384 bytes / 96 insns under the unit preset XenoBattleTailCdk0
// (gcc-2.7.2-cdk-psx, -G0). Every instruction is present and in retail's order; what is left is
// allocation and where two loop invariants were formed. Retail: fp(s8) = g_BattleStateWork, s2 =
// pSlot anchored at +0 (lbu 8(s2) / lbu 7(s2)), s3 = i, s4 = pSlot + i*4, the sprite reached as
// li 0x8C8C / addu / lw 0(s4), the jump-table base s7 in the PROLOGUE, the anim-id table s6 at the
// rescan label. This body: s8 same, s2 = i, s3 = pSlot anchored at +7 (addiu s3,s4,7, so
// lbu 1(s3) / lbu 0(s3)), both table bases formed at the rescan label, and the sprite reach split
// li 0x8000 / lw 3212(s4) - the documented-not-steerable split from misc31's park (it is
// *(SpriteData **)(pSpriteSlot + 0x8C8C) either way and costs the same 3 insns).
// MECHANISM of the +7 anchor: pSlot and pSpriteSlot hold the same value, so cse folds pSlot's field
// addresses onto the pSpriteSlot pseudo and bases both loads on the biased address pSlot+7. Retail
// kept the two source copies (fp -> s2 -> s4) and based the loads on pSlot itself. The anchor is what
// swaps s2/s3 (i/pSlot) and costs retail's second move, so it is the whole residual.
// Measured this round (redo lane), on the body below except where noted:
//  - `pSpriteSlot = pBase;` instead of `(u8 *)pSlot`: identical 92.65 / 384.
//  - sprite table indexed inline, `*(SpriteData **)(pBase + i * 4 + 0x8C8C)`: 89.75 / 392.
//  - increments in the order i++, pSpriteSlot += 4, pSlot++: 93.55 / 388, one insn LONG (the sprite
//    pointer init becomes move v0,s8 / move s4,v0) and it still anchors at +7, so the earlier note's
//    claim that this order gives retail's +0 anchor is wrong.
//  - both pointer inits formed from the global (`pSlot = g_BattleStateWork; pSpriteSlot = (u8 *)
//    g_BattleStateWork;`, dropping pBase): 86.51 / 372, three insns short.
// Earlier rounds also tried the index form, a for-loop instead of this goto, both init orders,
// declaration orders, a typed SpriteData ** walker, and a 4-minute permuter run (base=1405 best=800,
// whose best edits read a pointer that never advances - wrong code, rejected). Presets screened:
// 2.7.2 83.33, cdk -O3 86.15 - the preset is right. Below 99% no permuter run. Do not retry the above.
// ROUND 629: 92.67% / 384 bytes / 96 insns = retail's exact size (was 92.65). NEW THIS ROUND: the
// 0x8C8C sprite reach through an intermediate address statement (`pSpriteEntry = pSpriteSlot + 0x8C8C;
// pSprite = *(SpriteData **)pSpriteEntry;`) makes cc1 materialise the constant WHOLE - `li v0,0x8c8c /
// addu v0,s4,v0 / lw s1,0(v0)`, retail's three instructions - where every inline spelling splits it into
// `li v0,0x8000 / lw s1,3212(v0)`. Same instruction count, +0.02 points, so the old note's 'documented-
// not-steerable split' is steerable after all: any >16-bit pointer offset needs its own statement.
// REMAINING residual (unchanged, and it is the whole rest of the diff): pSlot and pSpriteSlot hold the same
// value at the rescan label, so cse gives them ONE register and materialises pSlot as a BIASED pointer
// (`addiu s3,s4,7`, then lbu 1(s3)/lbu 0(s3)) where retail emits `move s2,fp / move s4,s2` and reads
// 8(s2)/7(s2). That tie also mirrors s2/s3 (i/pSlot) and moves the jtbl base s7 out of the prologue.
// Re-measured dead this round: `pSpriteSlot = pBase;` (byte-identical to `(u8 *)pSlot`).
// ROUND 659 re-measured LIVE (un-parked, this exact body): 92.67% / 384 bytes / 100 insns compiled
// against retail's 96, 71 differing lines. THE EARLIER NOTES' "retail's EXACT 384 bytes / 96 insns"
// IS STALE: this body is FOUR instructions long, so it can never link, and no note above was measured
// on it. Where the four go, from the full diff: ours keeps `addiu s3,s4,7` (the +7 anchor that the
// note blames, ONE instruction where retail spends the two moves `move s2,s8` / `move s4,s2`), and
// pays for it by duplicating the scan-exit block - retail sends every `needsWait == 0` exit to the
// single shared .L800C0680 (`beqz s1` / `beqz v0` / `j` all name it), this body grows its own copy at
// +0x11c plus an extra `lbu v0,0(s3)` and a trailing `move s2,zero` (the `i = 0` before the rescan).
// So the anchor is not cosmetic: it splits the exit target and that is where the size goes. Below 99%,
// so no permuter run this round (the earlier 4-minute run predates the reach statement: base=1405
// best=800, its best edits read a pointer that never advances - wrong code, rejected).
// Below-99 levers were not re-tried; the residual map in the notes above (s2/s3 mirror, +7 anchor,
// jtbl base out of the prologue) is what the diff still shows.
// ROUND 683 re-measured LIVE and re-parked at 92.67% / 384 bytes / 96 insns - retail's exact size and
// instruction count, so every instruction of this body is retail's and the ONLY residual is one register alias.
// THE CAUSE IS NOW NAMED. pSlot and pSpriteSlot are both initialised from pBase, so cse unifies the pair and
// re-expresses pSlot as pSpriteSlot + 7 (offsetof(flags)): retail's `move s2,s8 / move s4,s2` plus
// `lbu v0,8(s2)` / `lbu v0,7(s2)` become `move s4,s8 / addu s3,s4,7` plus `lbu v0,1(s3)` / `lbu v0,0(s3)`.
// That single fold mirrors the s2/s3 pair (i in s2 here, pSlot in s2 in retail) and parks the jtbl base s7 in the
// rescan block where retail hoists it into the prologue. Every other register, the frame (10 saved, 0x38) and all
// 18 nops match. (The ROUND 659 count of "100 insns" was a stale-object reading; this body is 96.)
// ROUND 683 ALSO MEASURED, all dead, on this exact body:
//  (1) both addresses indexed off the symbol - `*(SpriteData **)((u8 *)g_BattleStateWork + i * 4 + 0x8C8C)` with
//      `pSlot = &g_BattleStateWork[i]`: 79.47% / 392 / 98. loop.c strength-reduces NEITHER giv when the loop holds
//      two calls and only one is indexed, so both addresses are rebuilt with `sll/subu/sll/addu` every iteration
//      and fp is not even needed (9 saved regs) - and the 0x8C8C folds into the symbol as
//      `g_BattleStateWork+35980`, an extra lui/addiu pair.
//  (2) `pSpriteSlot = pBase;` instead of `(u8 *)pSlot`: BYTE-IDENTICAL to this body, so the old note is right.
//  (3) typed `SpriteData **pSpriteSlot` walker (+ `pSpriteSlot++`) with `pSlot = g_BattleStateWork`: 86.51% / 372 /
//      93 - the cse merges the pair into ONE walker, drops fp and 3 instructions, which is the fold (1)-style
//      loss in its extreme form.
//  (4) explicit pSlot walker + sprite indexed off pBase: 89.75% / 392 / 98 - again no strength reduction for the
//      sprite giv, two instructions over.
// So the residual is not reachable by pointer spelling: no source form found keeps retail's two independent
// 4- and 0x1C-stride walkers, because cc1 unifies any two walkers initialised from the same value and folds the
// first field offset into the survivor. Below 99%, so no permuter run. Do not re-try (1)-(4).
// ROUND 728 re-measured LIVE: 92.67% / 384 bytes / 96 insns = retail's exact size, 71 differing lines.
// TWO NEW SHAPES MEASURED, both dead and both still biased at +7, both ONE instruction long (97 insns / 388 bytes, unlinkable):
// (1) SPLIT INITS: pSpriteSlot = pBase in the prologue plus pSpriteSlot = pBase again in the needsWait arm (so the
// rescan block holds only pSlot = pBase and cse never sees the pair together): 87.29% / 388 / 97 - pSlot STILL comes
// out addiu s3,s6,7 (reads 0/1), and pBase going live from the prologue rotates the whole callee-saved map
// (base s8->s6, jtbl s7->s8). The tail re-init lands between jal and j, NOT in the beqz delay slot (a set of a live
// register is not delay-slot-fillable from inside the arm), so it costs its own instruction.
// (2) VALUE-BREAK at the label: pSpriteSlot = (u8 *)pSlot + needsWait (needsWait is provably 0 at rescan on both
// entries, so it is exact): 93.08% / 388 / 97 - pSlot is an operand of the addu and STILL does not materialize: its
// value goes to a scratch (move v0,s8 / addu s5,s4,v0) and the walker is again addiu s3,v0,7 with reads 0(s3)/1(s3).
// So the +7 walker init is a derived giv the loop pass creates for the two loads at 7/8 off pSlot whenever pSlot's
// value is expressible off a live base register; the only thing that pins pSlot at +0 in its own register is a
// SURVIVING move s4,s2, and cse2 rewrites any pseudo-to-pseudo copy back to the hard-reg source (s8), so no chain
// spelling reaches retail's pair. The 92.67 / 96 body stays the best linkable one. Below 99%: no permuter run.
// ROUND 738 re-measured LIVE (un-parked, this exact body): 92.67% / 384 bytes / 96 insns, 71 differing lines - the
// stored numbers are real. TWO MORE SHAPES MEASURED, both BYTE-IDENTICAL to this body (92.67 / 384 / 96 / 71 lines):
//  (1) the two walker inits swapped (`pSpriteSlot = pBase;` first, `pSlot = (BattleActorSlot *)pBase;` second);
//  (2) an empty `do { } while (0);` barrier between the two init statements (the sched/cse barrier that closed
//      battle/misc33 func_800BF3E8 and world_map/misc6_b func_80080578). Neither moves the cse survivor, so the fold is
//      not order-sensitive. ROUND 771 re-measured LIVE one more time: 92.67% / 384 bytes / 96 insns = retail's exact
// size and count, 71 differing lines. Counted instruction by instruction, the whole diff is TWELVE instructions in three
// groups, all downstream of the one cse choice: (a) prologue `move s4,s8` + `addiu s3,s4,7` for retail's `move s2,s8` +
// `move s4,s2`; (b) the two field loads 1(s3)/0(s3) for 8(s2)/7(s2); (c) the jtbl base formed at the rescan label instead
// of the prologue. Everything else is the s2/s3 role swap that (a) forces. Do not re-spell; the cause is named above.
//      Pipeline sanity-checked in the same lane: `while (i != 10)` scores 92.66 / 73 lines, so the
//      two identical readings above came from a live compile, not a stale object.
// The prologue is also worth not re-litigating: retail spends `move s2,s8` + `move s4,s2` and this body `move s4,s8` +
// `addiu s3,s4,7`, i.e. BOTH bodies are exactly 21 instructions before the loop body, and every exit branch here names
// the same offset retail's .L800C0680 does (+0x11C). So there is no duplicated exit block on this body (round 659's
// count belongs to a different one) and no size delta to recover: the whole residual is the s2/s3 + bias permutation.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc34", func_800C0564);
#else
void func_800C0564(void) {
    u8 *pBase;
    BattleActorSlot *pSlot;
    u8 *pSpriteSlot;
    u8 *pSpriteEntry;
    SpriteData *pSprite;
    s32 i;
    u8 needsWait;

    pBase = (u8 *)g_BattleStateWork;
    needsWait = 0;
    i = 0;
rescan:
    pSlot = (BattleActorSlot *)pBase;
    pSpriteSlot = pBase;
    do {
            pSpriteEntry = pSpriteSlot + 0x8C8C;
            pSprite = *(SpriteData **)pSpriteEntry;
            if (pSprite != NULL) {
                if (pSlot->inUse != 0) {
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
                        if (pSlot->flags == 0 &&
                            (s8)pSprite->flags_0xAC.bytes[3] !=
                                g_BattleConditionAnimIds[BattleGetActorConditionCode(i)] &&
                            (s8)pSprite->flags_0xAC.bytes[3] != (s8)pSprite->flags_0xB0.bytes[0]) {
                            needsWait = 1;
                        }
                    }
                }
            }
            pSlot++;
            i++;
            pSpriteSlot += 4;
    } while (i != 11);
    if (needsWait != 0) {
        needsWait = 0;
        func_800BE790();
        i = 0;
        goto rescan;
    }
}
#endif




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
