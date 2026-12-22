#include "common.h"
#include "system/menu.h"
#include "system/animation.h"

// SpriteData's 0x3C flag word. The shared header only splits bits 20-31 into
// fields (bits 3-7 sit inside its 20-bit field_0x3C_0), so the bits this unit
// sets get names here; the word member is for the places that change two bits
// with one read-modify-write.
typedef union {
    /* 0x0 */ u32 flags;
    /* 0x0 */ u8 bytes[4];
    struct {
        /* 0x0 */ u32 unk0: 3;
        /* 0x3 */ u32 flipX: 1;
        /* 0x4 */ u32 flipY: 1;
        /* 0x5 */ u32 direction: 3;
        /* 0x8 */ u32 unk8: 24;
    } fields;
} SpriteFlagsWord;

typedef struct {
    /* 0x00 */ u8 unk0[0x3C];
    /* 0x3C */ SpriteFlagsWord flags_0x3C;
} SpriteDataFlagsView;

#define g_SpriteFlags0x3C(pSpriteData) \
    (((SpriteDataFlagsView*)(pSpriteData))->flags_0x3C)

// Sprite / Animation functions

// .sbss
s32 g_SpritePendingClut;
s32 g_AnimTimerTickCount;

extern s32 SpriteScaleValue(SpriteData* pSpriteData, s32 value);
extern void func_800BA8F4(SpriteData* pSpriteData);

// Best attempt 97.50% (384 bytes / 96 insns, retail's exact .size and count). TWO CORRECTIONS to the
//    notes below. (a) The old "94 insns / 376 / original 380" reading was wrong: objdiff's byte figure
//    is OUR symbol size and retail's .size here is 384 (96 insns), so every 380-byte body was one
//    instruction SHORT and could never link - do not chase the 97.97% that the storless shape scores.
//    (b) The old park's call `BattleActorUpdateGroundHeightAndTriangle()` is an undefined symbol in the
//    slus link; the real name at 0x800BA8F4 for this binary is `func_800BA8F4(SpriteData*)`, and just
//    spelling it that way is worth 96.25 -> 97.97 on the (unlinkable) 95-insn shape.
//    NEW LEVER, this round's find: an empty-statement barrier `do { } while (0);` placed immediately
//    after `pSpriteData->step.y = speed;` PINS the store before the `bgez`. Without it dbr steals the
//    store into the branch's delay slot (one instruction fewer, 380 bytes, 97.97% and unlinkable);
//    with it the store stays, the slot keeps retail's nop and the function is retail's exact 384 bytes.
//    Residual after the barrier, 12 differing rows, both allocator/sched2 and not statement order:
//    (1) cc1 shifts into a fresh register (`sra a1,v1,8`) where retail shifts the mult result in place
//    (`sra v1,v1,8`), which also makes the compare `slt v0,a1,v0` against retail's `slt v1,v1,v0`.
//    (2) the gravity load `lw v0,28(s0)` is scheduled after the store; retail has it as the first
//    instruction of the .L80022BE8 block (before `sra`).
//    Measured this round, all with the barrier, none better: a separate `bounce` local for the quotient
//    97.29 / 384 (quotient v0, gravity a0); the embedded form `step.y = speed = <div>` byte-identical
//    to the plain form; moving `gravity = pSpriteData->gravity;` above the store makes the barrier lose
//    its effect entirely (back to the stolen slot, 380 bytes). lever c-a-nosched-probe says sched2 is
//    the mover here; the barrier is the one lever that moved it.
// Round 606 re-measured 97.50% (384 bytes / 96 insns, retail's exact .size and count). Residual is
//    ONE register tie, 12 rows, and it is a two-sided constraint: retail needs the sign-correction
//    `addiu v1,v1,255` IN PLACE (dividend dies) AND the following `sra v1,v1,8` to land in that same
//    v1. Measured this round, all with the do{}while(0) barrier that pins the store before the bgez:
//    - single expression assigned to `speed` (hard-tied to a1 by the earlier `lw a1,16(s0)`):
//      97.50 / 384, correction in place, sra destination a1.
//    - single expression assigned to a FRESH `bounce` local then stored: 97.29 / 384, correction in
//      place but destination v0 (`sra v0,v1,8`), gravity then a0.
//    - two statements `bounce = product; bounce = bounce / 256;`: 96.04 / 388 (97 insns), destination
//      correct (`sra v1,v0,8`) but gcc copies the dividend first (`move v0,v1; addiu v0,v1,255`).
//    - dropping the `speed` local so the compare re-reads step.y: 93.07 / 392 (98 insns).
//    Conclusion: gcc 2.7.2-cdk will not put the division result in the dying dividend register when the
//    source names a variable for it; every spelling that fixes the destination costs the in-place
//    correction (`move`) and every spelling that keeps the correction in place picks a fresh
//    destination. CLOSED the next round - see the 99.90 note below, which shows both halves of that
//    conclusion were wrong (the dividend has to be the local, and a volatile store beats the barrier).
// Best attempt 99.90% (384 bytes / 96 insns = retail's exact .size and count). TWO LEVERS CLOSED IT
//    this round; the older notes above are kept only because their dead ends are recorded there.
//    (1) THE DIVIDEND HAS TO BE THE LOCAL. The old "no spelling fixes the destination" conclusion was
//    wrong: a fresh local holding only the quotient always lands in a free register ($v0), because the
//    `lw v1,16(s0)` is then an anonymous temp. Writing `bounce = pSpriteData->step.y;` and then
//    `bounce = -bounce * mask / 256;` makes the division stay IN PLACE in $v1 as retail has it
//    (`sra v1,v1,8`), which is what the whole 12-row residual was.
//    (2) A VOLATILE STORE CAST REPLACES THE BARRIER AND BUYS THE LOAD HOIST.
//    `*(volatile s32*)&pSpriteData->step.y = bounce;` pins the store out of the `bgez` delay slot
//    exactly as the `do { } while (0);` barrier did, AND (unlike the barrier) lets sched2 hoist the
//    gravity load above the `sra` (`lw v0,28(s0)` / `sra` / `sw` in retail's order). 97.81 -> 99.90.
//    Residual, 2 rows, ONE register tie: retail's compare result lands in the dying FIRST operand
//    (`slt v1,v1,v0` / `beqz v1`), ours in the dying second (`slt v0,v1,v0` / `beqz v0`). Measured
//    dead on this body: the two sign corrections as ternaries (byte-identical), `gravity > bounce`
//    (byte-identical), permuter 4 min -j 2 (base=70 best=70 from the 97.81 body). Also measured dead:
//    loading gravity before the store, with or without a barrier between the two, makes reorg steal
//    the store into the bgez delay slot (95 insns / 380 bytes, unlinkable).
// Redo lane re-measure: still 99.90% (384 bytes / 96 insns = retail's exact .size and count), 4 differing
//    lines = the single `slt` tie (retail `slt v1,v1,v0` / `beqz v1`, ours `slt v0,v1,v0` / `beqz v0`).
//    Measured dead this round on this exact body: `__builtin_abs(bounce)` / `__builtin_abs(gravity)` for the
//    two corrections (BYTE-IDENTICAL - so lever a-one-statement-abs-takes-the-first-operands-register, which
//    buys the first operands's register for a `subu`, does NOT transfer to a compare pseudo); the compare's
//    result stored in an `s32 stop;` local then tested (byte-identical); 3-minute permuter -j 2 (base=10
//    best=10, 1319 iterations). Preset screen says the tie is not a compiler version: 2.6.0 95.47,
//    2.7.2 (non-cdk) 99.90, cdk -G0 99.90, cdk -O3 99.90 - all at 384 bytes.
//    Read this as the local_alloc tie class (levers: a-two-use-sum-does-not-tie, b-swapping-a-compare-...) and
//    park it: the remaining difference is which of two equally-dying inputs the compare result reuses.
void SpriteApplyVerticalStep(SpriteData* pSpriteData) {
    s32 gravity;
    s32 bounce;

    if (((g_SpriteFlags0x3C(pSpriteData).flags >> 26) & 1) == 0) {
        func_800BA8F4(pSpriteData);
        if (pSpriteData->step.y > 0 && (s32)pSpriteData->gravity > 0) {
            if (((s16*)&pSpriteData->position)[3] != pSpriteData->groundY) {
                pSpriteData->position.y += SpriteScaleValue(pSpriteData, pSpriteData->step.y >> 4) << 4;
                if ((pSpriteData->position.y >> 16) < pSpriteData->groundY) {
                    pSpriteData->step.y += pSpriteData->gravity;
                    return;
                }
                pSpriteData->position.y = pSpriteData->groundY << 16;
                bounce = pSpriteData->step.y;
                bounce = -bounce * (s32)(((u32)pSpriteData->flags_0xA8 >> 1) & 0x3FF) / 256;
                *(volatile s32*)&pSpriteData->step.y = bounce;
                gravity = (s32)pSpriteData->gravity;
                if (bounce < 0) {
                    bounce = -bounce;
                }
                if (gravity < 0) {
                    gravity = -gravity;
                }
                bounce = bounce < gravity;
                if (bounce) {
                    pSpriteData->step.y = 0;
                }
                return;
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
    s32 scale = pSpriteData->field_0x3A;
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

// non-prototype on purpose: the second argument is a frame index, not in the header's prototype
extern void SpriteAnimFrameListSetFrame();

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
    // field_0x54 holds a raw address (animation_scripts.c stores one) to u16 frame entries
    pAnimFlags = (u16*)(mem_addr)pSpriteData->field_0x54;
    animFlags = pAnimFlags[animIndex];
    frameIndex = animFlags & 0x1FF;
    if (animFlags & 0x200) {
        pSpriteData->flags_0xAC.flags |= 8;
    } else {
        pSpriteData->flags_0xAC.flags &= ~8;
    }
    // the direction bit is set from the pair of animation flags, so this stays a
    // single read-modify-write of the word's flip field
    g_SpriteFlags0x3C(pSpriteData).fields.flipX = (((u32)pSpriteData->flags_0xAC.flags >> 3) & 1) ^
                                                 (((u32)pSpriteData->flags_0xAC.flags >> 2) & 1);
    SpriteAnimFrameListSetFrame(pSpriteData, frameIndex);
}

extern void AnimScriptTick(SpriteData* pSpriteData);

// K&R definition: AnimTaskCountedTimerTick below calls it with no arguments, as the original does.
void func_80022DF4(pEntry) WorkListEntry* pEntry;
{
    SpriteData* pSpriteData = pEntry->unk4;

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
    func_80022DF4();
}

extern void GfxQueueSpriteTileData(void* pData);
extern void WorkListsRemoveEntriesForData(WorkListEntry* pTask);
extern void TimerWorkListClearDataField70(WorkListEntry* pTask);

void AnimTaskFree(AnimTask* pAnimTask) {
    WorkListEntry* pTask = &pAnimTask->task1;
    SpriteData* pSpriteData = pTask->unk4;

    if (pSpriteData->pBase) {
        if (pSpriteData->pBase->pFramesData) {
            GfxQueueSpriteTileData(pSpriteData->pBase->pFramesData);
        }
    }
    if ((pSpriteData->field_0x3C_0 & 3) == 1) {
        if (pSpriteData->pBase->pDirTransforms) {
            HeapFree(pSpriteData->pBase->pDirTransforms);
        }
    }
    if (((u32)pSpriteData->flags_0xAC.flags >> 5) & 1) {
        WorkListsRemoveEntriesForData(pTask);
    }
    if (((u32)pSpriteData->flags_0xB0.flags >> 11) & 1) {
        TimerWorkListClearDataField70(pTask);
    }
    if ((pSpriteData->field_0x3C_0 & 3) == 1) {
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

void SpriteAllocClutRect(SpriteData* pSpriteData, s32 count, u_int allocFlags) {
    ((SpriteDataI3*)pSpriteData->field_0x7C)->field_0x18 = HeapAlloc(count * 4, allocFlags);
    ((RECT*)((SpriteDataI3*)pSpriteData->field_0x7C)->field_0x18)->y = ((RECT*)pSpriteData->pVramData)->h;
    ((RECT*)((SpriteDataI3*)pSpriteData->field_0x7C)->field_0x18)->x = ((RECT*)pSpriteData->pVramData)->w;
}

extern void SpriteAnimFrameListRemove(SpriteData* pSpriteData);

void SpriteDestroy(SpriteData* pSpriteData) {
    switch (pSpriteData->flags_0xA8 & 1) {
    case 1:
        if (((SpriteDataI3*)pSpriteData->field_0x7C)->field_0x18) {
            HeapFree(((SpriteDataI3*)pSpriteData->field_0x7C)->field_0x18);
        }
        break;
    }
    SpriteAnimFrameListRemove(pSpriteData);
    HeapFree(pSpriteData->pBase->pFramesData);
    HeapFree(pSpriteData);
}

typedef struct {
    /* 0x0 */ s16 xStart;
    /* 0x2 */ s16 yStart;
    /* 0x4 */ s16 xEnd;
    /* 0x6 */ s16 yEnd;
} SLineEnds;

typedef struct {
    /* 0x0 */ s32 x;
    /* 0x4 */ s32 y;
} SDelta;

s32 SpriteComputeAngleFromPoints(SLineEnds line) {
    SDelta deltas[2];

    deltas[0].x = line.xStart - line.xEnd;
    deltas[1].x = line.yStart - line.yEnd;
    return -ratan2(deltas[1].x, deltas[0].x) & 0xFFF;
}

void SpriteSetFrameAndFlips(SpriteData* pSpriteData, s32 arg1, s32 arg2, s32 arg3) {
    // both flip bits change together, so the word is copied out, edited and stored back
    SpriteFlagsWord flags = g_SpriteFlags0x3C(pSpriteData);

    flags.fields.flipY = arg3 & 1;
    flags.fields.flipX = arg2 & 1;
    g_SpriteFlags0x3C(pSpriteData) = flags;
    pSpriteData->animScriptWaitTimer = 0;
    pSpriteData->flags_0xA8 &= ~0x300000;
    pSpriteData->flags_0xA8 &= ~0xE0000;
    // arg1 is passed through in a1, which is what keeps a1 out of the mask allocation above
    SpriteAnimFrameListSetFrame(pSpriteData, arg1);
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

extern int g_AnimScriptExtraTicks;
extern void SpriteAnimScriptRun(SpriteData* pSpriteData);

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

void SpriteSetDirectionAndRefreshFrames(SpriteData* pSpriteData, s32 direction) {
    s32 animType;
    s32 dir;

    g_SpriteFlags0x3C(pSpriteData).fields.direction = direction & 7;
    if (direction & 7) {
        pSpriteData->prim |= 2;
    } else {
        pSpriteData->prim &= ~2;
    }
    animType = (pSpriteData->field_0x40 >> 13) & 0xF;
    if (animType == 8 || animType == 9) {
        dir = g_SpriteFlags0x3C(pSpriteData).fields.direction;
        if (dir) {
            g_SpriteFlags0x3C(pSpriteData).fields.direction = (dir - 1) & 7;
        }
    } else {
        func_8001F6B0(pSpriteData);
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

    pEntry = HeapAlloc(dataSize + 0xEC, g_TaskHeapAllocFlags);
    pTask1 = &pEntry->task1;
    pTask2 = &pEntry->task2;
    TimerWorkListAddTask(pData, pTask1);
    WorkListAddTask(pEntry, pTask2);
    func_80023804(&pEntry->spriteData);
    pTask1->unk4 = &pEntry->spriteData;
    pTask2->unk4 = &pEntry->spriteData;
    TimerWorkListSetTaskCallback(pEntry, &func_80022DF4);
    WorkListTaskSetOnFreeCallback(pEntry, &AnimTaskFree);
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
// K&R style so func_80023FD8 can call it with the single argument retail passes.
s32 func_80023468(index, value) u_int index;
s32 value;
{
    s32 result = value;

    switch (index) {
    case 0:
    case 5:
    case 6:
    case 10:
    case 11:
    case 12:
    case 13:
    case 14:
        result = 1;
        break;
    case 1:
    case 4:
    case 8:
    case 9:
        result = 0;
        break;
    case 2:
    case 7:
    case 15:
        result = 2;
        break;
    }
    return result;
}

void SpriteClearDirTransforms(SpriteData* pSpriteData) {
    s32 i;

    for (i = 0; i != NUM_8DIR_MOVEMENT_DIRECTIONS; i++) {
        (i + pSpriteData->pBase->pDirTransforms->dirTransforms)->translationX = 0;
        (i + pSpriteData->pBase->pDirTransforms->dirTransforms)->translationY = 0;
        (i + pSpriteData->pBase->pDirTransforms->dirTransforms)->rotationX = 0;
        (i + pSpriteData->pBase->pDirTransforms->dirTransforms)->rotationY = 0;
        (i + pSpriteData->pBase->pDirTransforms->dirTransforms)->rotationZ = 0;
    }
}

extern void SpriteComputeTransformMatrix(SpriteData* pSpriteData);
extern void SpriteSetScale(SpriteData* pSpriteData, s32 scale);
extern u32 g_GfxWorkListCapacity;
extern u8 g_IsBattle;
extern SpriteData* D_800C3E1C;

// ROUND 751 re-measure: 99.89% / 716 bytes / 178 insns (retail's exact size and count), six differing lines = the one mirrored andi/li pair at the tail. Fifth permuter run on the identical body (4 min, -j 2, 929 iterations): PERMUTER_NONE base=20 best=20 - the same verdict as rounds 421/534/558. CLOSED BY LEVERS, do not re-brief: see tools/rounds/levers.md 'an andi + li + bne pair whose only residual is the mirrored v0/v1' (round 421: the flags word here is a GLOBAL allocno live across the preceding beqz, so it keeps $2 occupied at the AND and the freed $2 goes to the li; the unit's block 18 test is retail's way only because ITS input is a same-block load) and 'a single-bit test whose retail shape is andi vN,vN,0x1 / li vM,1 / bne is not expressible' (round 534: the cast sweep is done - result-cast 99.89, operand-cast and the 1U mask 98.99 / 712 bytes with the li folded to beqz, s32 cast back to 99.89). Reaching the in-place andi by source would need the AND's input defined in the tail block, i.e. an extra lw of flags_0xA8 after the beqz (720 bytes), so it is not reachable at retail's size.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/temp1", func_80023538);
#else
void func_80023538(SpriteData* pSpriteData, u16* pAnimEntry) {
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
    pSpriteData->flags_0xA8 = (pSpriteData->flags_0xA8 & 0xFFCFFFFF) | ((pAnimEntry[0] & 3) << 20);
    offset = pAnimEntry[2] + 4;
    pSpriteData->field_0x54 = offset + (mem_addr)pAnimEntry;
    speed = (pAnimEntry[0] >> 2) & 0x3F;
    if (speed & 0x20) {
        speed |= -0x40;
    }
    cycles = g_AnimScriptExtraTicks + 1;
    total = cycles * cycles * pSpriteData->field_0x82;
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
        if ((pSpriteData->field_0x3C_0 & 3) == 1) {
            pSpriteBase = pSpriteData->pBase;
            pSpriteBase->offsetY = 0;
            pSpriteBase->offsetX = 0;
            if (((pSpriteData->field_0x40 >> 20) & 1) == 0) {
                if (pSpriteData->pBase->pDirTransforms) {
                    SpriteClearDirTransforms(pSpriteData);
                }
            }
        }
    }
    pSpriteData->stackIndex = 0x10;
    pSpriteData->field_0x30 = 0;
    pSpriteData->flags_0xA8 &= ~0x7FE;
    pSpriteData->animScriptWaitTimer = 1;
    pSpriteData->flags_0xA8 &= 0xF03FFFFF;
    pSpriteData->flags_0xA8 &= 0xCFFFFFFF;
    pSpriteData->flags_0xA8 |= 0x20000000;
    pSpriteData->flags_0xA8 |= 0x1F800;
    if ((pSpriteData->field_0x7C != NULL) && ((u32)(pSpriteData->flags_0xA8 & 1) == 1)) {
        pOpaque = pSpriteData->field_0x7C;
        pOpaque->field_0x4 = 0;
        pOpaque->field_0x0 = 0;
        ((SpriteDataI3*)pSpriteData->field_0x7C)->field_0xC = 0;
    }
}
#endif


// Parked AUDIT round: 99.10% (312 bytes / 78 insns = retail exact size), re-measured from this
// body after un-parking, unchanged. The residual is ONE mirrored caller-saved pair inside the two flag
// read-modify-writes: retail keeps the 0xFFF8007F mask in v0 and the 0xAC word in v1 (and the 0xA8
// word then takes the v0 the mask frees); ours compiles the mirror. Every other instruction, the
// frame, the A8 mask in a0 and the bgez delay slot are exact.
// Mechanism (lever a-flag-word-rmw-mask-can-never-take-v0, from cc1 -dl on the live body under this
// unit cdk -O2 -G8): the loaded word is reg 83 "used 6 times across 6 insns", the mask reg 112
// "2 times across 6", so local-alloc floor_log2(n_refs)*n_refs/live_length is 2.0 for the word
// against 0.33 for the mask, and force_reg creates the mask pseudo AFTER the word one; the mask could
// only win with 4 insns mentioning it, which the retail stream does not contain. Same flip as
// func_8002435C, so one park covers the family.
// Tried and measured (all 99.10% / 312 bytes / same pair unless noted): the 12-bit bitfield view,
// (0x100 & 0xFFF) << 7 and the or with 0x8000, constant-first operand order, the mask in a declared
// local, loaded-word temp (96.67), intermediate word-or-0x8000 (93.78), pFlagsA8[1] and [0] indexing
// (67.63), every access cast through (u8*)pSpriteData (70-67, so keep exactly this mix), statement
// swap (93.37), and the in-place chain on a named local (identical stream).
// Presets: cdk -G0 96.54, gcc-2.6.0-psx 74.94, gcc-2.7.2-psx 77.18, cdk -O3 does not compile, so
// XenoGraphics cdk -O2 -G8 is right. Permuter four runs (1309, 1001, 1342 and this round 4-minute
// 1338 iterations): base 70 best 70 every time. Verdict: GIV_TIE, do not re-brief as a hand job.
// ROUND 558 un-park re-screen: compiles clean alone, re-scores 99.10 / 312 bytes (same mirrored
// v0/v1 mask-word pair). cdk -O2 -G0 96.54, gcc-2.7.2-psx 77.18, gcc-2.6.0 74.94, cdk -O3 does not
// compile; the preset screen above stands and no compiler closes the tie.
// ROUND 766 permuter lane: re-measured 99.10% / 312 bytes / 78 insns (retail exact, 18 differing
// rows = the one mirrored v0/v1 mask-word pair) and ran the 8-minute permuter this body had never
// been given from a lane: 4750 iterations, base=70 best=70, PERMUTER_NONE. The mirrored pair is
// confirmed unreachable from source, so the round-558 verdict (GIV_TIE) stands. No other change.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/temp1", func_80023804);
#else
void func_80023804(SpriteData* pSpriteData) {
    u32* pFlagsA8;
    s32 cycles;

    *(u32*)((u8*)pSpriteData + 0x3C) = 0;
    pSpriteData->prim = 0x2D;
    pSpriteData->field_0x40 = 0;
    pSpriteData->field_0x3A = 0;
    pSpriteData->field_0x30 = 0;
    pSpriteData->direction = 0;
    pSpriteData->curSpriteFrame = 0;
    pSpriteData->flags_0xA8 = 0;
    *(u32*)((u8*)pSpriteData + 0x3C) &= ~4;
    *(u32*)((u8*)pSpriteData + 0x3C) &= ~8;
    *(u32*)((u8*)pSpriteData + 0x3C) &= ~0x10;
    *(u32*)((u8*)pSpriteData + 0x3C) &= 0xFF0FFFFF;
    *(u32*)((u8*)pSpriteData + 0x3C) &= 0xFEFFFFFF;
    *(u32*)((u8*)pSpriteData + 0x3C) &= 0xFFF0FFFF;
    *(u32*)((u8*)pSpriteData + 0x40) &= ~0xFC;
    *(u32*)((u8*)pSpriteData + 0x40) &= ~0x1F00;
    *(u32*)((u8*)pSpriteData + 0x40) &= 0xFFFE1FFF;
    pFlagsA8 = (u32*)&pSpriteData->flags_0xA8;
    pFlagsA8[1] = 0;
    pFlagsA8[2] = 0;
    *(u8*)((u8*)pSpriteData + 0xB0) = 0;
    *(u8*)((u8*)pSpriteData + 0xAF) = 0;
    pSpriteData->flags_0xAC.flags = (pSpriteData->flags_0xAC.flags & 0xFFF8007F) | (0x100 << 7);
    pSpriteData->flags_0xA8 &= 0xFFF1FFFF;
    cycles = g_AnimScriptExtraTicks + 1;
    pSpriteData->gravity = (cycles * 0x4000) * cycles * pSpriteData->field_0x82 / 4096;
    pSpriteData->pSpriteBytecode = NULL;
    pSpriteData->field_0x70 = NULL;
    pSpriteData->pCurAnimFile = NULL;
    pSpriteData->field_0x68 = NULL;
    pSpriteData->field_0x80 = 0;
    pSpriteData->stackIndex = 0x10;
    pSpriteData->groundY = 0;
    pSpriteData->field_0x6C = NULL;
    pSpriteData->field_0x50 = 0;
}
#endif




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
    ((SpriteDataI3*)(pSpriteData->pBase + 1))->field_0x0 = 0;
}

void SpriteInitBaseWithInternalStorage(SpriteData* pSpriteData) {
    pSpriteData->pBase = &pSpriteData->inner1;
    SpriteResetBase(&pSpriteData->inner1);
    pSpriteData->field_0x7C = &pSpriteData->inner3;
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

extern u8 g_SpriteAnimPackageDirs5[];
extern u8 g_SpriteAnimPackageDirs6[];
extern s32 SpriteAnimPackageGetFrameCount(u16* pFlags);

AnimTask* AnimTaskCreate(s32 arg0, s32 type, void* pAnimPackage, s32 size, void* pData) {
    AnimTask* pEntry;
    SpriteData* pSpriteData;
    s32 dataSize;

    switch (type) {
    case 0:
        dataSize = 0;
        pEntry = AnimTaskAlloc(pData, dataSize + size);
        SpriteClearBase(&pEntry->spriteData);
        break;
    case 1:
        // indexed, not plain &g_SpriteAnimPackageDirs5: the index makes gcc build the address as
        // lui v0,%hi + addiu s2,v0,%lo (a temp for the high half) as the original does
        if (arg0 == 5) {
            pAnimPackage = &g_SpriteAnimPackageDirs5[0];
        }
        if (arg0 == 6) {
            pAnimPackage = &g_SpriteAnimPackageDirs6[0];
        }
        dataSize = (SpriteAnimPackageGetFrameCount(((SpriteAnimPackage*)pAnimPackage)->pFrames) - 1) *
                       sizeof(SpriteFrameData) + 0x58;
        pEntry = AnimTaskAlloc(pData, dataSize + size);
        SpriteInitBaseWithRenderFrames(&pEntry->spriteData);
        break;
    case 2:
        dataSize = 0x54;
        pEntry = AnimTaskAlloc(pData, dataSize + size);
        SpriteInitBaseAndClearInner3(&pEntry->spriteData);
        break;
    }
    pSpriteData = &pEntry->spriteData;
    pSpriteData->field_0x6C = pEntry;
    pSpriteData->allocatedDataSize = dataSize + 0xEC;
    pSpriteData->pVramData = pAnimPackage;
    return pEntry;
}


extern u8 g_FlagTimerWorkListAdds;
extern void func_80023538(SpriteData* pSpriteData, u16* pAnimEntry);
extern void func_80024730(AnimTask* pAnimTask);

// ROUND 662 park at 90.45% -- retail 1108 bytes / 277 insns, this body 1108 / 277, instruction
//   multiset IDENTICAL, 118 differing lines (was 214 at round 639's 89.50).
// CLOSED the s1/s2 tie (pSpriteData / numDirections), and the arithmetic that proves why it was
//   reachable: gcc ranks callee-saved allocnos by floor_log2(refs) * refs / live_length (the .greg
//   "N regs to allocate" list is exactly that order). cc1 -dl on the round-639 body read
//   numDirections 6 refs / 28 insns = 2*6/28 = 0.43 against pSpriteData 44 refs / 432 = 5*44/432 =
//   0.51, so pSpriteData won and took s1. Splitting the fixup into TWO statements
//   ("numDirections = pSpriteData->field_0x40 >> 13;" then "numDirections &= 0xF;") makes the value
//   read AND written in place -- retail's "lw v0,0x40(s2) / nop / srl s1,v0,0xd / andi s1,s1,0xf" --
//   which raises it to 8 refs, crosses the floor_log2 step (2 -> 3) and gives 3*8/28 = 0.86: it
//   takes s1 and pSpriteData falls to s2, retail's map, for the same 4 instructions. -O3 measured
//   86.88 on the 89.50 body, so the preset stays.
// NAMED RESIDUAL, all of it caller-saved naming/schedule inside the post-AnimTaskCreate block: (1)
//   retail materialises both 0x40 masks early and complete (lui/ori 0xFFFE1FFF in a1, 0xFFFBFFFF in
//   a2) and REUSES a1 for -0x1F01, while this body puts mask1 in a0, mask2 in a1 and needs a fresh
//   a2 for -0x1F01 (one more live caller-saved value, so -4/-5 land in t2/t1 instead of retail's
//   t1/t0 and the 0x40 load takes t0 instead of retail's a0); (2) the 0xB0 read-modify-write of
//   pTarget is hoisted in this body where retail hoists pSpriteData's (lw a0,176(s1) against
//   retail's lw a0,176(s0) at 0x1450C), and the 0xAC block's three source re-reads schedule in the
//   other order. Every row is a register name, not a different instruction, so no statement edit
//   has moved it; the masks' own materialisation (lui a1,0xfffe / lui a1,0xfffb / li a2,-7937) is a
//   consequence of (1), not a separate knob.
// ROUND 639 note follows.
// ROUND 639 park at 89.50% -- retail 1108 bytes / 277 insns, this body 1108 / 277, and the
//   instruction MULTISET is now IDENTICAL to retail's (only the branch offsets differ, from the
//   base address). The residual is register RENAMING plus the statement schedule inside the
//   0xA8/0xAC read-modify-write block (same instructions, different order).
// THE FIND: retail's eighth callee-saved register comes from the provably DEAD read
//   `lw $s3,0x24($s0)` - nothing stores +0x24 anywhere. Spelled as the self-copy through a local
//   (`pVramData = pTarget->pVramData; pTarget->pVramData = pVramData;`) gcc deletes the store but
//   leaves the load DEAD in a caller-saved register, so no s3 and a 0x38 frame (86.26%). Spelled
//   as a round-trip through the pAnimPackage PARAMETER --
//   `pAnimPackage = pTarget->pVramData; pTarget->pVramData = pAnimPackage;` - cse still deletes
//   the redundant store, but the load's destination is the parameter's allocno, so it lands in s3,
//   regs_ever_live picks up s3, and the frame grows to retail's 0x40: 89.50% / 1108 / 277,
//   multiset exact. That is the cheapest remaining win here, and it is what a later lane must not
//   undo.
// REAL FIX IN THIS BODY: the 0x3C read-modify-write is `(flags & ~3) | (type & 3)`, not
//   `(flags & ~4) | (type & 3)` (the old mask ORs the low two flag bits with type's - different
//   code, and it made gcc materialise -5 where retail shares one -4 between the 0x3C write and the
//   0xAC write, exactly as retail's t1 does). With `~3` the run of 0x40/0x3C stores also takes
//   retail's shape: one load of 0x40, retail's `move v1,a0` forwarding copy, no reload. Keeping
//   the first 0x40 value in a variable (`flags = pTarget->field_0x40;`) is load-bearing: gcc 2.7.2
//   cse does NOT forward a (mem) equivalence past an intervening store (probed with cc1_probe), so
//   the bare re-read form reloads.
// MEASURED, all with the ~3 fix: bare re-read form 86.28 / 1100 / 275 (reload AND no move);
//   local self-copy 86.26 / 1100 / 275 (multiset exact, no s3); parameter round-trip 89.50 / 1108 /
//   277 (this body); `pAnimPackage = pTarget->pVramData;` alone 87.11 / 1096 / 274 (delete_
//   trivially_dead_insns deletes the load); splitting the shared `flags` into two locals 86.28 /
//   1100 / 275 (reload returns, move lost); chained `flags = pTarget->field_0x40 = (...)` 84.99 /
//   1096 / 274; pVramData declared first 86.26 (no change); the pair moved after the `flags`
//   statement 86.26 (no change). Pre-fix measurements kept from earlier rounds: nine declaration
//   permutations 85.47, -G0 84.35, gcc-2.7.2-psx 82.87, gcc-2.6.0 82.87.
// PRESET: the unit is XenoGraphics = gcc-2.7.2-cdk -O2 -G8 (gears.toml); do not screen 2.6.0 again.
// NEXT LANE: only the 0xA8/0xAC block's statement order and the s1/s2 (pSpriteData / savedWorkList
//   Adds) hand-out are left. Everything that must stay is named above.
// ROUND 662 park at 90.45% (was 89.50).
// ROUND 671 re-measure of the ROUND 662 body: 90.45%, 1108 bytes / 277 insns = retail exact, 118
// differing rows, instruction multiset exact; every row is a caller-saved register NAME.
// MECHANISM (refined): the field_0x40 read-modify-write ties its AND result to different dying
// operands - retail `and a0,a0,a1` ties it to the WORD register (a0, from `lw a0,64(s0)`), this
// body `and $4,$8,$4` ties it to the MASK. That one tie is why mask1 (0xFFFE1FFF) lands in a0 here
// and a1 in retail, and every later caller-saved hand-out shifts by one: mask2 in a1 (retail a2),
// -7937 takes a fresh a2 (retail REUSES a1 once mask1 dies at the and), -4/-5 land t2/t1 (retail
// t1/t0) and the 0x40 word takes t0 (retail a0).
// MEASURED DEAD this round, best stayed 90.45: the 0x40 store chained through the local
// (`flags = (...) | (...); pTarget->field_0x40 = flags;`) reads 90.68 percent but has 124 rows -
// rejected, more rows is worse however objdiff scores it; OR operands swapped so the shift is
// computed first 87.23 / 124 rows; the flags computation embedded inside the 0xA8 store
// (pTarget->flags_0xA8 = (... & 0x3FFFFFFF) | ((flags = ...) << 30)) is byte-identical to this body
// and does not change the A8 block load order; `0xFFFE1FFF & flags` byte-identical (gcc
// canonicalises commutative operands), so the AND operand order is not a handle.
// NEXT LANE: the residual is that one tie in local-alloc, and no source text tried here reaches it;
// the untried direction is the 0xA8 block load order (retail loads tgt A8 first, then src A8, src
// AC; every spelling tried here keeps src-first), not more 0x40 spellings.
// ROUND 683 CLOSED BOTH of those untried directions, neither moves the score:
//   - the 0xA8 load order IS reachable - `sharedA8 = pTarget->flags_0xA8 & 0x3FFFFFFF;` on its own
//     statement before the `flags = ...` line makes retail's tgt-A8 load the block's first
//     instruction exactly as retail has it (and the tgt-AC load stays after the `srl`) - but the
//     0x40 tie's register cascade is unaffected: 90.45% / 1108 bytes / 277 insns, 118 rows, i.e.
//     the same score and the same row count as this body. So the A8 order is NOT part of the
//     residual; it shifts rows around inside the block and buys nothing. Keep this simpler body.
//   - the 0x40 AND written in place (`flags &= 0xFFFE1FFF; pTarget->field_0x40 = flags | ...`) is
//     worse: 87.88% / 1108 / 277 with 124 rows, because the mask still takes a0 and -7937 now also
//     needs a fresh a2 hoisted to the block head. Confirms the tie is on the mask pseudo, not on
//     the statement shape.
// ROUND 716 park at 90.64 percent (was 90.45), and the AND tie MOVED, which the ROUND 671/683 notes said no spelling reaches.
// The in-place two-statement form (flags &= 0xFFFE1FFF; flags |= (nd & 0xF) << 13; pTarget->field_0x40 = flags;) is the
// a-in-place-update-of-a-load-temp lever: it turns the first RMW's AND into retail's shape (retail 'and a0,a0,a1' then
// 'move v1,a0'; this body 'and t0,t0,a0' then 'move v1,t0') where the one-expression body had the AND tied to the MASK.
// What it does not buy is the mask's own register: the 0x40 word lands in t0 and mask1 in a0, so the two are still mirrored
// by one, and every later caller-saved hand-out follows (mask2 a1 vs retail a2, -7937 a2 vs retail a1, -4/-5 t2/t1 vs
// retail t1/t0). Retail has the WORD in a0 and both 0x40 masks in a1/a2, i.e. the constant pseudo must LOSE the lowest free
// register; per a-literal-constant-outranks-the-hand-out a 2-ref/2-insn constant owns the maximum floor_log2(refs)*refs/live
// quotient, and that entry's escape (hoist the constant into a named local) is measured DEAD here: 'u32 keepMask =
// 0xFFFE1FFF; flags &= keepMask;' is BYTE-IDENTICAL (cse's qty_const substitutes it back). 1108 bytes / 277 insns =
// retail's exact size; 124 differing rows against the one-expression body's 90.45 / 118 rows - objdiff prefers this body and
// it is the one with retail's AND shape, so keep it.
// MEASURED DEAD this round, all at 1108 / 277: splitting flags into two variables (flags for the 0x40 word, a8Bits for the
// 0xA8 shift result) is 89.02 percent / 122 rows, so one C variable across those two whole-block defs IS retail's source and
// that split must not be re-run; the named keepMask local (above) is byte-identical.
// NEXT: only the constant-vs-word contest for a0 inside this block is left, which both levers above call a wall.
// ROUND 736 park at 90.68% (was 90.64), 118 differing rows (was 124), retail's exact 1108 bytes / 277
// insns. WHAT CLOSED: the 0x7FF80 term of the flags_0xAC RMW broken into a statement of its own
// (u32 tplFlags = pSpriteData->flags_0xAC.flags & 0x7FF80; before the or) - the same edit that closed the
// unit's func_80023FD8 twin in round 721. It creates the 0x7FF80 pseudo first, so the two mask
// constants stop mirroring inside this block.
// NAMED RESIDUAL, ONE construct: the whole remaining diff is the register cascade that starts at the
// field_0x40 read-modify-write. Retail: word in a0, masks 0xFFFE1FFF in a1 and 0xFFFBFFFF in a2, a1
// REUSED for -7937, -4 in t1, -5 in t0. This body: mask1 a0, mask2 a1, -7937 a2, -4 t2, -5 t1, word
// t0 - every caller-saved hand-out shifted one register because the word lost a0.
// MECHANISM (cc1 -dg/-dl on this body, named for the first time here): ";; 12 regs to allocate:
// 88 84 86 80 82 83 87 112 140 107 85 81" - 88 (the 0x40 word, 9 refs / 16 insns) is the FIRST
// global allocno yet takes $8=t0, and its conflict list carries the block-local pseudos 4 5 6, i.e.
// local-alloc already holds a0/a1/a2 with BLOCK-LOCAL quantities (the two mask constants are
// force_reg'd block-local pseudos; local-alloc runs before global-alloc). Retail's word sits in a0,
// so retail's word was itself a block-local quantity allocated ahead of the masks. The shared
// 'flags' variable is why ours is global: it is reused for the later 0xA8/0xAC join.
// MEASURED this round on this body, all at retail's exact 1108 / 277 unless noted: the 0xA8 in-place
// two-statement chain (a8Flags = tgt & 0x3FFFFFFF; a8Flags |= flags << 30; store) that closed the
// 23FD8 twin is BYTE-IDENTICAL here (90.64 / 124 rows on the pre-tplFlags body) - because 'flags' is
// shared across the two blocks, unlike the twin's; splitting the 0x40 word into its own local
// ('word40', leaving 'flags' to the 0xA8 join) does make it a local allocno but lands it in $3=v1,
// losing retail's 'move v1,a0' for a reload: 90.25% / 116 rows (fewer rows, worse shape - extra lw).
// Earlier rounds: 671/683 (0xA8 load order, mask materialisation), 686 (-dg/-dl of the twin),
// 716 (the in-place chain, 90.45 -> 90.64; keepMask local byte-identical).
// NEXT: give the 0x40 word a block-local allocno that is processed BEFORE the two mask constants -
// nothing in the source tried so far reaches that order, and the -dg numbers above say why.
// ROUND 745 re-measure of the R736 body after un-park: 90.68% / 1108 bytes / 277 insns, 118 differing
// rows, no drift. The residual is unchanged and is ONE hand-out: retail's 0x40 word takes $a0, so the
// two masks fall to $a1/$a2, -4/-5 to $t1/$t0 and -7937 is created LATE into
// $a1 after mask1 dies; this body's word takes $t0, so the same constants land $a0/$a1/$a2/$t2/$t1 and
// -7937 has to be materialised a slot early at the block head (that extra live value is the whole
// register cascade). Give the word $a0 and every row below closes.
// MEASURED DEAD this round, all at retail's exact 1108 / 277 unless noted - a block-scoped
// `u32 word40 = pTarget->field_0x40;` placed between the 0x3C store and the 0x1F00 RMW and read back
// from the local: 87.26% / 124 rows (local-alloc does give it a register of its own, $v1, so the
// word's block-locality is NOT the knob); the load fused with the mask
// (`flags = pTarget->field_0x40 & 0xFFFE1FFF;` then `|=`): 89.16% / 120 rows; the second 0x40
// statement reading the LOCAL (`(flags & ~0x1F00) | (src & 0x1F00)`) instead of memory: 90.31% /
// 1104 / 276 = one instruction SHORT and unlinkable - the load-bearing half of that statement is the
// MEMORY read, whose cse forward of the just-stored word is what emits retail's `move v1,a0`.
// Same family as the unit's func_80023804 park (lever a-flag-word-rmw-mask-can-never-take-v0): a
// word-vs-mask register contest on a flag-word read-modify-write, closed by nothing tried in 9 rounds.
// ROUND 772 re-measure after un-park: 90.68 percent, 1108 bytes / 277 insns = retail's exact .size and
// instruction count, 118 differing rows, instruction multiset exact. No drift from the R736/R745 body.
// THE WHOLE DIFF IS ONE HAND-OUT and every row derives from it. Retail: the 0x40 word takes $a0, so the
// two mask constants fall to $a1/$a2 and -7937 is born LATE into $a1 (reusing it after mask1 dies at
// its single use), leaving $t0/$t1 for -4/-5. This body: the word takes $t0, so mask1 holds $a0,
// mask2 $a1 and -7937 is hoisted to the block head into $a2 (it is live from there to the flagBit arm),
// which is the extra simultaneous live value the R686 -dg dump named; -4/-5 consequently land $t2/$t1.
// THREE WAYS TO GIVE THE WORD $a0, ALL MEASURED DEAD HERE (checked this round against levers.md):
// (1) a-mask-result-named-into-a-later-redefined-local is already satisfied by this body: the word IS the
// shared 'flags' local redefined later in the A8/AC join, which is precisely what makes global-alloc
// (not local-alloc) home it, and that is the wrong pool - the masks are local allocnos and take $a0/$a1
// first. R736's 'word40' split (rolling it back to a block-local) lands $v1, 90.25 / 116 rows.
// (2) the round-663 barrier route is a SIZE change: the -7937 constant is shared by the 0x1F00 RMW and
// the flagBit arm, so splitting the block re-materialises the 32-bit constant (+2 insns, 1116 bytes,
// unlinkable), and round 692's lever limit says a barrier cannot help a block whose residual is sched1
// hoisting a constant word to its head.
// (3) splitting -7937 into two C-level uses so the two constants get separate short-range local pseudos
// would free $a0 for the word, but cse merges the two identical constants back into one, and if it did
// not, the arm would materialise a second lui/ori (+2 insns, unlinkable) - the same trade as (2).
// (4) MEASURED this round: the three masks named into u32 locals whose defs sit above a do{}while(0)
// barrier and whose uses sit below it (the round-663 shape, aimed at moving them out of local-alloc's
// pool so the word could claim $a0) reads 88.47 percent / 118 rows at the same 1108 / 277 - the masks
// still take $a0/$a1 and the word still takes $t0, so that route is dead too.
// Below the 99 percent permuter gate; this is the sixth lane on this function. Verdict: GIV_TIE on the
// block-local constant count, not a spelling problem.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/temp1", func_80023B84);
#else
SpriteData* func_80023B84(SpriteData* pSpriteData, u16* pAnimEntry, void* pAnimPackage) {
    AnimTask* pAnimTask;
    SpriteData* pTarget;
    u8 savedWorkListAdds;
    s32 numDirections;
    s32 type;
    u32 flags;
    u32 flagBit;
    u32 tplFlags;

    savedWorkListAdds = g_FlagTimerWorkListAdds;
    pSpriteData->flags_0xB0.flags |= 0x800;
    if (((u32)pSpriteData->flags_0xB0.flags >> 8) & 1) {
        g_FlagTimerWorkListAdds = 0;
    }
    numDirections = AnimEntryGetNumDirections(pAnimEntry);
    if (numDirections == 3) {
        numDirections = pSpriteData->field_0x40 >> 13;
        numDirections &= 0xF;
    }
    type = func_80023468(numDirections);
    pAnimTask = AnimTaskCreate(numDirections, type, pAnimPackage, 0, pSpriteData->field_0x6C);
    pAnimTask->task1.unk14_1 = 1;
    pTarget = &pAnimTask->spriteData;
    flags = pTarget->field_0x40;
    pAnimPackage = pTarget->pVramData;
    pTarget->pVramData = pAnimPackage;
    flags &= 0xFFFE1FFF;
    flags |= (numDirections & 0xF) << 13;
    pTarget->field_0x40 = flags;
    g_SpriteFlags0x3C(pTarget).flags = (g_SpriteFlags0x3C(pTarget).flags & ~3) | (type & 3);
    pTarget->field_0x40 = (pTarget->field_0x40 & ~0x1F00) | (pSpriteData->field_0x40 & 0x1F00);
    g_SpriteFlags0x3C(pTarget).flags =
        (g_SpriteFlags0x3C(pTarget).flags & ~8) | (g_SpriteFlags0x3C(pSpriteData).flags & 8);
    g_SpriteFlags0x3C(pTarget).flags =
        (g_SpriteFlags0x3C(pTarget).flags & ~0x10) | (g_SpriteFlags0x3C(pSpriteData).flags & 0x10);
    g_SpriteFlags0x3C(pTarget).bytes[1] = g_SpriteFlags0x3C(pSpriteData).bytes[1];
    pTarget->field_0x40 = (pTarget->field_0x40 & ~0x40000) | (pSpriteData->field_0x40 & 0x40000);
    g_SpriteFlags0x3C(pTarget).flags = (g_SpriteFlags0x3C(pTarget).flags | 0x4000000) & ~4;
    pTarget->moveSpeed = pSpriteData->moveSpeed;
    pTarget->direction = pSpriteData->direction;
    pTarget->scale = pSpriteData->scale;
    pTarget->curSpriteFrame = pSpriteData->curSpriteFrame;
    flagBit = ((u32)pSpriteData->flags_0xB0.flags >> 9) & 1;
    pTarget->flags_0xB0.flags = (pTarget->flags_0xB0.flags & ~0x200) | (flagBit << 9);
    if (flagBit) {
        pTarget->field_0x3A = pSpriteData->field_0x3A;
        pTarget->field_0x40 = (pTarget->field_0x40 & ~0x1F00) | 0x300;
    }
    flags = ((u32)pSpriteData->flags_0xA8 >> 30) | ((pSpriteData->flags_0xAC.flags & 3) << 2);
    pTarget->flags_0xA8 = (pTarget->flags_0xA8 & 0x3FFFFFFF) | (flags << 30);
    pTarget->flags_0xAC.flags = (pTarget->flags_0xAC.flags & ~3) | (flags >> 2);
    pTarget->flags_0xB0.flags = (pTarget->flags_0xB0.flags & ~0x100) | (pSpriteData->flags_0xB0.flags & 0x100);
    pTarget->flags_0xAC.flags = (pTarget->flags_0xAC.flags & ~0x40) | (pSpriteData->flags_0xAC.flags & 0x40);
    tplFlags = pSpriteData->flags_0xAC.flags & 0x7FF80;
    pTarget->flags_0xAC.flags = (pTarget->flags_0xAC.flags & 0xFFF8007F) | tplFlags;
    pTarget->flags_0xA8 &= ~1;
    pTarget->flags_0xAC.flags = (pTarget->flags_0xAC.flags & ~4) | (pSpriteData->flags_0xAC.flags & 4);
    if (!(pSpriteData->flags_0xA8 & 1)) {
        pTarget->field_0x7C = pSpriteData->field_0x7C;
    } else {
        pTarget->field_0x7C = NULL;
    }
    pTarget->field_0x70 = pSpriteData;
    pTarget->pCurAnimFile = pSpriteData->pCurAnimFile;
    pTarget->pDefaultAnimFile = pSpriteData->pDefaultAnimFile;
    pTarget->pTargetEntitySprite = pSpriteData->pTargetEntitySprite;
    pTarget->field_0x82 = pSpriteData->field_0x82;
    pTarget->field_0x50 = pSpriteData->field_0x50;
    pTarget->field_0x8D = pSpriteData->flags_0xAC.bytes[3];
    pTarget->field_0x78 = pSpriteData->field_0x78;
    pTarget->position.x = pSpriteData->position.x;
    pTarget->position.y = pSpriteData->position.y;
    pTarget->position.z = pSpriteData->position.z;
    pTarget->step.x = pSpriteData->step.x;
    pTarget->step.y = pSpriteData->step.y;
    pTarget->step.z = pSpriteData->step.z;
    if (type != 0) {
        pTarget->pBase->rotation.x = pSpriteData->pBase->rotation.x;
        pTarget->pBase->rotation.y = pSpriteData->pBase->rotation.y;
        pTarget->pBase->rotation.z = pSpriteData->pBase->rotation.z;
        pTarget->pBase->scale.x = pSpriteData->pBase->scale.x;
        pTarget->pBase->scale.y = pSpriteData->pBase->scale.y;
        pTarget->pBase->scale.z = pSpriteData->pBase->scale.z;
    }
    func_80023538(pTarget, pAnimEntry);
    func_80024730(pAnimTask);
    g_FlagTimerWorkListAdds = savedWorkListAdds;
    return pTarget;
}
#endif












// (SUPERSEDED by the ROUND 639 note above the stub: 89.50%, 1108 bytes / 277 insns, instruction
// multiset identical to retail's INCLUDING the s3 pair; only register naming and the 0xA8/0xAC
// statement order still differ.)
// Best attempt as of round 606 was 85.47% (1100 bytes / 275 instructions; retail 1108 / 277). The residual is
// retail's EIGHTH callee-saved register and the two instructions its save/restore pair costs, plus
// the register renaming that follows from it. Retail hands out pSpriteData=s2, pAnimEntry=s7,
// pAnimPackage=s3, numDirections=s1, type=s5, pAnimTask=s4, pTarget=s0, savedWorkListAdds=s6. This
// body hands out seven, because pAnimPackage (last use 0x1441C) and pTarget (born 0x14448) do not
// interfere and gcc gives both s0. Retail's s3 is `lw $s3,0x24($s0)` - a provably DEAD read of
// pTarget->pVramData (the only read of s3 in the function, and nothing stores +0x24 anywhere), so
// the pair exists exactly because that dead load ended up in a call-crossing pseudo's register.
// LOAD-BEARING SOURCE FACTS (each measured): the field_0x7C pair must be written with the NEGATED
// test (`if (!(pSpriteData->flags_0xA8 & 1))` copy, else NULL) - the plain form is 84.31 and lays
// the arms out the other way; inside the flagBit block field_0x3A is stored BEFORE field_0x40; and
// the field_0x40/0x3C stores stay in the interleaved order below. The self-store
// `pTarget->pVramData = pVramData;` is deleted by cse as redundant while the load survives - that is
// the only way to get the load into the body at all.
// MEASURED DEAD, all against the 85.47 / 1100 baseline unless noted: routing the parameter through
// the local (`pVramData = pAnimPackage;` at the top, pVramData passed to AnimTaskCreate) 85.47 /
// 1100 - gcc coalesces the copy and the allocno merge is unchanged; `pAnimPackage =
// pTarget->pVramData;` alone 85.35 / 1096 / 274 (delete_trivially_dead_insns removes the load
// outright); the parameter as scratch WITH the self-store back 85.35 / 1096 / 274 and gcc keeps the
// STORE and drops the load; load kept and the store moved after func_80024730 85.96 / 1104 / 276 -
// the best score any shape has reached, but WRONG CODE (gcc drops the load and emits `sw
// $s2,0x24($s0)`, storing numDirections' register), so it is not a body to ship; loading through
// pAnimTask->spriteData.pVramData before pTarget exists 84.61 / 1104 / 276; the pair at the tail
// before func_80023538 84.40; -G0 84.35; gcc-2.6.0 compile-fails; and all nine declaration
// permutations of the eight locals 85.47, so the hand-out is not allocno-number driven.
// The masks an earlier note blamed are NOT the cause: this body materialises both field_0x40 masks
// (0xFFFE1FFF, 0xFFFBFFFF) at the head of the post-call block exactly as retail does.
// Verdict: GIV_TIE, not a spelling problem - lever a-dead-load-emitted-but's prescription ("find the
// call that consumed it") has no candidate here, and a source use of the loaded value reintroduces
// an instruction retail does not have. The three externs the body needs are already live above it.
// ROUND 558 un-park re-screen: compiles clean alone, re-scores 85.47 / 1100 bytes / 275 insns (the
// missing eighth callee-saved register). cdk -O2 -G0 84.35, gcc-2.7.2-psx 82.87, gcc-2.6.0 82.87;
// no compiler allocates the extra s-register, so the tie is not a preset.


// ROUND 6xx redo lane: the parked low body's residual (1) is CLOSED. Spelling the dead 0x24 read as
// the PARAMETER's round-trip (pAnimFile = pSpriteData->pVramData, then pSpriteData->pVramData =
// pAnimFile) is the same lever that closed func_80023B84 above, and it buys two things at once: the
// prologue's s0/s1 hand-out becomes retail's exactly (pAnimFile=s1, jointTaskSize=s0) and the
// pVramData value inherits the dead parameter's allocno, so the load is lw s1,0x24 - retail's
// register. 704 bytes / 176 insns against retail's 700 / 175, 173 differing rows against the parked
// body's 187. objdiff reads 85.59 where that body read 85.83: its percentage is NOT monotone for the
// same delta, judge this park by the rows.
// Residual is now ONE construct, and everything left in the diff derives from it: retail keeps
// pSpriteData in t0 (addiu t0,s0,0x38) and gcc puts it in a3 here, which leaves a3 free for the
// 0x7FF80 mask (lui a3,0x7 in the second beqz's delay slot, ori a3,a3,0xff80 in a load-delay slot)
// and pushes the template to t1; with a3 taken by the pointer this body's four if-block constants
// land a0/a1/a2/v1 instead and one delay slot becomes the extra (176th) nop. So the target for the
// next lane is the t0 hand-out alone, not the mask materialisation.
// MEASURED DEAD this round on the round-trip body: declaring pTemplate before pSpriteData is
// byte-identical (declaration order does not reach a local-alloc hand-out), and the earlier park's
// readings that this supersedes - a taskSize local, a u32 size copy, cdk -O2 -G0, -O3, gcc-2.6.0,
// gcc-2.7.2-psx, all nine declaration permutations - are unchanged. NOTE the round-trip spelling is
// not source a 1998 programmer would write; it is the only spelling that closes (1), and if a later
// lane finds a realistic sink for that dead read it should replace this one.
// ROUND 666 re-measure: 85.59% (704 bytes / 176 insns; retail .size is 700 / 175), 173
// differing rows, and the whole diff is ONE allocator hand-out.
// Retail: pSpriteData=t0 ($8), pTemplate=t1 ($9), and the if-block masks a1=0x3FFFFFFF,
// a2=0xFFF8007F, a3=0x7FF80, a0 rotating the small constants.
// This body: pSpriteData=a3 ($7), pTemplate=t0 ($8), masks a1/a2 and v1.
// MECHANISM: pSpriteData (~50 refs) is the highest-priority call-clobbered allocno, so
// global-alloc hands it the lowest-numbered call-clobbered register that no LOCAL allocno
// holds anywhere inside its range. Retail's if-block has one more in-block pseudo in $7 (its
// 0x7FF80 mask), which is what pushes the pointer to t0; ours does not, so the pointer takes
// a3 and every constant and scratch below it shifts one register. The rest follows: our
// 0x7FF80 lands in a1 where retail has a3, retail's lui a3,0x7 in the beqz delay slot becomes
// our lui of 0xFFF80000, and one load-delay slot loses its fill (the 176th instruction, the
// only size difference).
// MEASURED this round: tail-block source order with 0x40 stored before 0x3C (retail's order;
// the body below has 0x3C first) - byte-identical stream, 85.59 both ways; -O3 80.18.
// Earlier lanes: cdk -G0 84.35, gcc-2.7.2-psx 82.87, gcc-2.6.0 82.87, and all nine declaration
// permutations unchanged, so the tie is neither a preset nor a declaration-order question.
// The pVramData round-trip (pAnimFile = pSpriteData->pVramData, restored at 0x24) is
// load-bearing: it is what puts retail's s1 on that dead read and gives the prologue retail's
// s0/s1 hand-out. It is not source a 1998 programmer would write - a realistic sink for that
// read is still owed, and it must not consume the loaded value.
// ROUND 686: re-measured after unpark: 85.59%, 704 bytes / 176 insns vs retail 700 / 175, 173
// differing rows, ONE construct (the pSpriteData hand-out). The -dl/-dg dump now names it and
// proves the mechanism exactly: "8 regs to allocate: 87 88 86 81 89 82 90 85" with dispositions
// "87 in 7  88 in 8  86 in 16  81 in 17  89 in 18  82 in 19  90 in 20  85 in 21" and
// "Register 87 used 40 times across 115 insns; ... pointer" (pSpriteData), 88 = pTemplate
// (20 refs / 83 insns), both GR_REGS with no call crossing. 87 conflict list is
// "2 3 4 5 6 29 ..." - i.e. $4/$5/$6 are taken by the if-block locals and $7 IS FREE, so the
// highest-priority allocno takes $7=a3 and everything under it shifts one register.
// Retail needs $7 occupied by one more if-block local (its 0x7FF80 mask is in a3), which is the
// only missing piece: 87 then falls to $8=t0 and 88 to $9=t1 exactly as retail.
// Ours has three simultaneous locals ($4,$5,$6) because 0x7FF80 and 0x3FFFFFFF share one
// register - their live ranges do not overlap in our scheduled stream, and in retail they do
// because dbr hoisted the 0xA8 load (lw a0,168(t0)) and the 0x3FFFFFFF lui into earlier load
// slots. So the knob is the SCHEDULE, not a spelling: this cc1 runs with -fschedule-insns AND
// -fschedule-insns2 enabled (build/.../temp1.c.s "options enabled"), so statement order is not
// decisive and the four prior lanes declaration-order screens could not have moved it.
// Next lane: give the if-block a fourth simultaneous local (a source-level u32 that lives from
// an early read to a late store in that block) - do NOT re-run declaration permutations.
// ROUND 707: 92.54% / 700 bytes / 175 insns, retail's EXACT .size and instruction count, 60 differing
// rows (the earlier bodies' 704 bytes / 176 could never have linked - retail's .size is 700).
// WHAT CLOSED IT: the field_0xAC 0xFFF8007F|0x7FF80 statement is NOT one expression. Written as an
// in-place TWO-statement chain on a local
//     a8Flags = pSpriteData->flags_0xA8 & 0x3FFFFFFF;
//     a8Flags |= flags << 30;
//     pSpriteData->flags_0xA8 = a8Flags;
// cc1 emits retail's `and a0,a0,a1` on the target word, hoists the 0x3FFFFFFF lui to retail's early
// slot and gives pSpriteData/template retail's EXACT $t0/$t1 (the hand-out the whole park was about).
// The 3-statement form (`x = w; x &= M; x |= v;`) instead costs a register ($t1/$t2, 84.73 at the same
// 700/175) and the single expression is 704/176.
// Residual now: the two constant masks are MIRRORED - retail keeps 0x7FF80 in $a3 and 0xFFF8007F in
// $a2, this body $a2/$a3 the other way round; every other register (pSpriteData $t0, template $t1,
// a0 rotating, a1 0x3FFFFFFF) is retail's. MEASURED: writing the 0x7FF80 term FIRST in the or
// ((tpl & 0x7FF80) | (target & 0xFFF8007F)) DOES flip the two masks into retail's registers ($a3/$a2)
// and drops to 56 rows, but it moves the or's in-place tie to the template term (`or v1,v1,v0` vs
// retail's `or v0,v0,v1`), 91.82% - so mask-register order follows which constant's pseudo is created
// first, and the or ties on the first term: the two halves are one knob and one of them is always
// wrong. Also measured this round: the a8Flags load written early in the block (byte-identical 85.59
// on the old body), a do{}while(0) barrier before it (178 insns / 712 bytes, 82.67).
// NEXT: a spelling whose or's FIRST term is the target word while the 0x7FF80 constant is created
// first - i.e. build the template term in a statement of its own before the or.
// ROUND 721: 91.93% / 700 bytes / 175 insns = retail .size exactly (linkable), 52 differing rows. The parked body read 92.54 / 700 / 175 at 60 rows, so judge this one by the rows: objdiff fuzzy is not monotone.
// WHAT MOVED (the note above asked for it): the 0x7FF80 term of the flags_0xAC RMW broken into a statement of its own, u32 tplFlags = pTemplate->flags_0xAC.flags & 0x7FF80; before the or. That creates the 0x7FF80 pseudo first and the mask mirror is GONE - retail a3 = 0x7FF80 (lui in the second beqz delay slot) and a2 = 0xFFF8007F come out exactly, and the whole 0xAC chain including the 0xA8/0xAC 2-bit swap then matches retail instruction for instruction (60 -> 52 rows).
// RESIDUALS left, in size order. (a) the flags join of the 0xA8 block is mirrored but instruction-identical: retail or v0,v0,v1 / sll v1,v0,0x1e / or a0,a0,v1, this body or v1,v1,v0 / sll v0,v1,0x1e / or a0,a0,v0. (b) the tail block emits the 0x3C read-modify-write chain before the 0x40 chain where retail emits 0x40 first, and retail hoists BOTH tail word loads and the g_GfxWorkListCapacity lhu to the block head (lw a0,64 / lw v1,60 / lui+lhu a1) while this body loads the 0x40 word and the lhu late. (c) one schedule slot: retail fills the load-delay after lw v0,116(t1) with lui a2,0xfff8; the body has li a0,-7937 there and the lui two instructions later.
// MEASURED DEAD this round, all at 700 / 175 unless noted: the commuted join for (a), flags = ((tpl & 3) << 2) | (tplA8 >> 30), is 86.47% / 704 bytes / 176 insns / 177 rows - it rotates the whole function, so operand order is not the lever for (a); the two tail words named into u32 locals and stored afterwards (cc1 folds both back, 90.97, same 52 rows); the typed view g_SpriteFlags0x3C(pSpriteData).flags for the 0x3C RMW (90.97, same 52 rows, costs the a1/v0 mask hand-out - raw cast kept).
// The body still carries the pAnimFile = pSpriteData->pVramData round-trip (load-bearing for retail s1) and the raw (*(u32*)((u8*)pSpriteData + 0x3C)) casts, so it is ROUGH.
// ROUND 741 re-measure after un-park: 91.93% / 700 bytes / 175 insns (retail's exact .size and count: linkable), 52 differing rows - no drift from the R721 body. Measured this round, all at 700 / 175 and every one of them 52 rows: the two tail RMW statements swapped in source order (byte-identical, sched decides, as R721 predicted for the twin); both tail words named into u32 locals read before the four zero stores (cc1 folds them back, 90.97); the capacity read hoisted into a u16 local at the block head (90.97, the same fold); the 0xA8/0xAC flags join as an in-place two-statement chain in retail's commuted operand order ((ac&3)<<2 first, then |= a8>>30) - which IS retail's in-place or v0,v0,v1 - but it rotates the block and reads 86.47 / 704 / 176 / 177 rows, so (a) is a genuine tie: retail's in-place or and retail's ((a8>>30)|...) operand order are mutually exclusive from source, exactly as R721 concluded. REMAINING residual unchanged: (a) the flags join mirror (6 rows), (b) the tail block's load/register schema (44 rows: retail hoists BOTH tail words and the capacity lhu to the block head with 0xFFFE1FFF in v0 and -4 created late at its use, this body materialises -4 at the head which is one register too many for the 0x40 load to hoist), (c) one load-delay slot (lui a2,0xfff8 vs li a0,-7937). Below the 99% permuter gate; four earlier lanes plus this one have not moved it.
// ROUND 741: 92.36% / 700 bytes / 175 insns (retail's exact .size and count, linkable), 36 differing rows - a NEW BEST over R721's 52 rows, and residual (a) is CLOSED. WHAT CLOSED IT is lever a-half-of-a-bitfield-index-hoisted-into-an-arm-local-orders-the-or: hoist the 0xA8 HALF into a block local READ FIRST (u32 highBits = (u32)pTemplate->flags_0xA8 >> 30;) and then write the or with the 0xAC half first (flags = ((pTemplate->flags_0xAC.flags & 3) << 2) | highBits;) - the or's destination then coalesces with the 0xAC half, which is retail's exact 'or v0,v0,v1 / sll v1,v0,0x1e / or a0,a0,v1', and the 0xAC 2-bit store's mirror goes with it. The plain commuted ONE-EXPRESSION spelling (86.47 / 704 / 176) fails because it creates the 0xAC term first and so rotates the whole function: the two-statement hoist is the only form that keeps retail's load order AND retail's or. REMAINING residual, ONE block, 34 of the 36 rows, all of it the tail: retail hoists BOTH tail words and the capacity lhu to the block head (lw a0,64 / lw v1,60 / lui+lhu a1) and creates its -4 mask LATE at that mask's own use, while this body materialises 0xFFFE1FFF and -4 at the head, and the -4 is the register that costs the second load its hoist (retail holds 4 values at the head: 0x40, 0x3C, capacity, mask; this body: 0x3C, mask1, -4, (type&3)). The 0x3C chain also stores before the 0x40 chain (retail's order is 0x40 then 0x3C; the two words are disjoint so sched may swap them freely). Plus (c), one load-delay slot: retail fills the slot after lw v0,116(t1) with lui a2,0xfff8, the body has li a0,-7937 there. MEASURED DEAD at 700 / 175 on the pre-R741 body (all 52 rows): tail RMW source order swapped (byte-identical), both tail words named into u32 locals (folded back, 90.97), capacity hoisted into a u16 local at the block head (folded back, 90.97). Below the 99% permuter gate; five earlier lanes plus this one have not moved the tail block.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/temp1", func_80023FD8);
#else
AnimTask* func_80023FD8(s32 index, void* pAnimFile, ActorRotation* pOffset, s32 jointTaskSize) {
    u8* pAnimationOffsets;
    void* pAnimEntry;
    AnimTask* pAnimTask;
    SpriteData* pSpriteData;
    SpriteData* pTemplate;
    s32 numDirections;
    s32 type;
    u32 flags;

    pAnimationOffsets = *(u8**)((u8*)pAnimFile + 0x10);
    pAnimEntry = (void*)(((u16*)pAnimationOffsets)[index + 1] + (mem_addr)pAnimationOffsets);
    numDirections = AnimEntryGetNumDirections((u16*)pAnimEntry);
    type = func_80023468(numDirections);
    pAnimTask = AnimTaskCreate(numDirections, type, pAnimFile, jointTaskSize, NULL);
    *(u32*)((u8*)pAnimTask + 0x14) |= 0x20000000;
    pSpriteData = &pAnimTask->spriteData;
    pAnimFile = pSpriteData->pVramData;
    pSpriteData->field_0x70 = NULL;
    pSpriteData->pTargetEntitySprite = NULL;
    if (g_IsBattle) {
        pTemplate = D_800C3E1C;
        if (pTemplate) {
            u32 a8Flags;
            u32 tplFlags;
            u32 highBits;

            pSpriteData->pCurAnimFile = pTemplate->pCurAnimFile;
            pSpriteData->pDefaultAnimFile = pTemplate->pDefaultAnimFile;
            pSpriteData->pTargetEntitySprite = pTemplate->pTargetEntitySprite;
            pSpriteData->moveSpeed = pTemplate->moveSpeed;
            pSpriteData->direction = pTemplate->direction;
            pSpriteData->field_0x40 = (pSpriteData->field_0x40 & ~0x1F00) | (pTemplate->field_0x40 & 0x1F00);
            (*(u32*)((u8*)pSpriteData + 0x3C)) = ((*(u32*)((u8*)pSpriteData + 0x3C)) & ~8) | ((*(u32*)((u8*)pTemplate + 0x3C)) & 8);
            (*(u32*)((u8*)pSpriteData + 0x3C)) = ((*(u32*)((u8*)pSpriteData + 0x3C)) & ~0x10) | ((*(u32*)((u8*)pTemplate + 0x3C)) & 0x10);
            *(u8*)((u8*)pSpriteData + 0x3D) = *(u8*)((u8*)pTemplate + 0x3D);
            pSpriteData->scale = pTemplate->scale;
            (*(u32*)((u8*)pSpriteData + 0x3C)) = ((*(u32*)((u8*)pSpriteData + 0x3C)) | 0x4000000) & ~4;
            pSpriteData->flags_0xAC.flags = (pSpriteData->flags_0xAC.flags & ~4) | (pTemplate->flags_0xAC.flags & 4);
            tplFlags = pTemplate->flags_0xAC.flags & 0x7FF80;
            pSpriteData->flags_0xAC.flags = (pSpriteData->flags_0xAC.flags & 0xFFF8007F) | tplFlags;
            pSpriteData->field_0x7C = pTemplate->field_0x7C;
            pSpriteData->field_0x7C = pTemplate->field_0x7C;
            highBits = (u32)pTemplate->flags_0xA8 >> 30;
            flags = ((pTemplate->flags_0xAC.flags & 3) << 2) | highBits;
            a8Flags = pSpriteData->flags_0xA8 & 0x3FFFFFFF;
            a8Flags |= flags << 30;
            pSpriteData->flags_0xA8 = a8Flags;
            pSpriteData->flags_0xAC.flags = (pSpriteData->flags_0xAC.flags & ~3) | (flags >> 2);
            pSpriteData->field_0x50 = pTemplate->field_0x50;
            *(u8*)((u8*)pSpriteData + 0x8D) = *(u8*)((u8*)pTemplate + 0xAF);
        }
    }
    pSpriteData->pCurAnimFile = NULL;
    pSpriteData->pDefaultAnimFile = NULL;
    pSpriteData->curSpriteFrame = 0;
    pSpriteData->pVramData = pAnimFile;
    pSpriteData->field_0x40 = (pSpriteData->field_0x40 & 0xFFFE1FFF) | ((numDirections & 0xF) << 13);
    (*(u32*)((u8*)pSpriteData + 0x3C)) = ((*(u32*)((u8*)pSpriteData + 0x3C)) & ~3) | (type & 3);
    pSpriteData->field_0x82 = *(u16*)&g_GfxWorkListCapacity;
    pSpriteData->position.x = pOffset->vx << 16;
    pSpriteData->position.y = pOffset->vy << 16;
    pSpriteData->position.z = pOffset->vz << 16;
    func_80023538(pSpriteData, pAnimEntry);
    func_80024730(pAnimTask);
    return pAnimTask;
}
#endif





extern void SpriteAllocFromAnimFile(void* pAnimFile, s16 arg1, s16 arg2, s16 arg3, s16 arg4, s16 arg5);

void SpriteAllocFromAnimFileWithClut(void* pAnimFile, s16 arg1, s16 arg2, s16 arg3, s16 arg4, s16 arg5, s32 arg6) {
    g_SpritePendingClut = arg6;
    SpriteAllocFromAnimFile(pAnimFile, arg1, arg2, arg3, arg4, arg5);
    g_SpritePendingClut = 0;
}

extern SpriteData* func_8002435C(SpriteData* pSpriteData, void* pAnimFile, s16 arg2, s16 arg3, s16 arg4,
                                 s16 arg5, s16 arg6);

void SpriteInitFromAnimFileWithClut(SpriteData* pSpriteData, void* pAnimFile, s16 arg2, s16 arg3, s16 arg4, s16 arg5,
                   s16 arg6, s32 arg7) {
    g_SpritePendingClut = arg7;
    func_8002435C(pSpriteData, pAnimFile, arg2, arg3, arg4, arg5, arg6);
    g_SpritePendingClut = 0;
}

// ROUND 548: 99.63% / 456 bytes / 114 insns / 8 differing lines (was 99.19 / 20 lines). The permuter (4 min, 1223 iters, base 90 best 40) closed residual (a) - the mask constant in v0 and the 0x3C word in v1, retail pair - with ONE edit: name the AND result into a local that is dead but defined again later, i.e.
//        *(u32*)((u8*)pSpriteData + 0x3C) = (pAnimHeader = (*(u32*)((u8*)pSpriteData + 0x3C)) & ~3) | 1;
//    The longer live range of the AND-defined pseudo is what pushes the constant out of v1. Semantics are unchanged (pAnimHeader is overwritten at the 0x48 header read before any use), but the spelling is not source a 1998 programmer would write: a realistic sink is still owed.
//    Residuals now: (b) the prologue emits "sw s0,16(sp) / move s0,a0" before the s6 pair where retail has the s6 pair first (sched1 is ON for this unit: a -fno-schedule-insns/-insns2 compile of this body is an unscheduled prologue, so retail is scheduled and the swap is sched1 order, not an allocation); (c) NEW - the anim header load lands in v1 with "addu a0,v1,s1" where retail has "lw a0,8(s1)" + "addu a0,a0,s1": the sink above extends a pseudo that costs the header value its coalescing into a0. Measured dead this round at 99.63 or worse, all 456 bytes / 114 insns: sink = flags instead of pAnimHeader (98.45, the whole later 0x3C block rotates), the header pointer built in two statements then passed alone (identical stream, 99.63), and the pre-round body at 99.19. Next lever: choose a sink that dies before the header read, so (a) stays closed and (c) returns.
// Two source facts from the earlier rounds are load-bearing, keep them: (1) pAnimFileData = pAnimFile as the
// FIRST statement of the body - a local assigned where it is used is copy-propagated away, so the function
// saves six callee-saved registers instead of seven; with the copy first gcc keeps pAnimFile in s6 for the
// tail (the 0x48 store and the SpriteSetAnimFile call) and a second copy in s1 for the 0x8 offset load
// (89.07 -> 92.17). (2) isBattle = g_IsBattle into a u8 local before the 0x3C read-modify-write; read
// inline, gcc emits the flag block as straight-line statement order instead of retail's interleave with the
// branch last (92.17 -> 99.19). Dead ends already measured (all 456 bytes / 114 insns): the word in a local
// before the store 98.45, a u32 pointer local to 0x3C 99.19, the bitfield SpriteFlagsWord view 92.17, the
// two statements swapped 91.73, s32 isBattle 99.19, u8* for pAnimFile 99.19, "&= ~3" then "|= 1" 99.19.
// Presets: gcc-2.7.2-psx 94.97, this unit's cdk 99.19 (and 99.63 with the sink), 2.6.0 fails to compile;
// the unit cannot move to 2.7.2 (matched neighbours AnimScriptTick 94.75, AnimTaskAlloc 79.92,
// AnimTaskCreate 88.14, func_80023468 86.41). Three earlier permuter runs: base 90 best 90.
// ROUND 549: re-measured 99.63% / 456 bytes / 114 insns / 8 differing lines (prologue (b) plus header (c)).
// NEW: with the header read written INLINE instead of through pAnimHeader, and no sink at all -
//      SpriteAnimPackageGetFrameCount((u16*)(*(u32*)(pAnimFileData + 8) + (mem_addr)pAnimFileData))
//      - the body is 99.19 / 114 insns / 20 differing lines: it CLOSES (c) exactly (retail's
//      lw a0,8(s1) then addu a0,a0,s1) and re-opens (a). So (a) and (c) are mutually exclusive by
//      construction: the sink needs a variable live across the isBattle block, and the only such use in
//      this body is the header load, whose pseudo then cannot coalesce into a0.
// Measured dead this round (all 456 bytes / 114 insns): the embedded sink into a local that DIES at the
// store (gcc deletes the dead assignment and emits the honest 99.19 stream), and a one-iteration
// do-while around the 0x3C read-modify-write 90.71 (the barrier also hoists the g_IsBattle load above the
// 0x3C read, rotating (a)'s whole block). Fifth permuter run, from the 99.19 honest base this time:
// 3 min / 1041 iterations, base=90 best=90, no find.
// ROUND 558 un-park re-screen: compiles clean alone, re-scores 99.63 / 456 bytes / 114 insns (the
// same prologue (b) + header (c) residuals). cdk -O2 -G0 96.30, gcc-2.7.2-psx 95.41, gcc-2.6.0
// 95.41; no compiler closes either residual, so the preset is confirmed.
// ROUND 766 permuter lane: re-measured 99.63% / 456 bytes / 114 insns (retail exact) and ran a
//    12-minute permuter from THIS body (previous runs had only ever started from the older 99.19
//    base): 8 differing rows, base=10 best=10, PERMUTER_NONE. One extra spelling measured this
//    round - the header read inlined with the sink kept, i.e.
//    HeapAlloc(SpriteAnimPackageGetFrameCount((u16*)(*(u32*)(pAnimFileData + 8) +
//    (mem_addr)pAnimFileData)) * sizeof(SpriteFrameData), 0) - is 99.19% / 20 rows, exactly
//    round 549's mutual exclusion ((c) closes, (a) reopens). So (b) the prologue s0/s6 save order
//    and (c) the header temp landing in v1 are both allocator/sched1: rounds 548/549/558 verdict
//    stands, do not re-brief as a hand job.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/temp1", func_8002435C);
#else
SpriteData* func_8002435C(SpriteData* pSpriteData, void* pAnimFile, s16 arg2, s16 arg3, s16 arg4,
                          s16 arg5, s16 arg6) {
    SpriteDataI1* pBase;
    SpriteDataI1* pSpriteBase;
    void* pFramesData;
    u8* pAnimations;
    u8* pAnimFileData;
    mem_addr pAnimHeader;
    u8 isBattle;
    u32 flags;

    pAnimFileData = pAnimFile;
    func_80023804(pSpriteData);
    SpriteInitBaseWithInternalStorage(pSpriteData);
    SpriteSetScale(pSpriteData, 0x1000);
    isBattle = g_IsBattle;
    *(u32*)((u8*)pSpriteData + 0x3C) = (pAnimHeader = (*(u32*)((u8*)pSpriteData + 0x3C)) & ~3) | 1;
    pSpriteData->field_0x40 &= 0xFFFE1FFF;
    if (isBattle) {
        pSpriteData->flags_0xA8 &= ~1;
        ((SpriteDataI3*)pSpriteData->field_0x7C)->field_0x8 = 0;
        ((SpriteDataI3*)pSpriteData->field_0x7C)->field_0xC = 0;
    } else {
        pSpriteData->flags_0xA8 |= 1;
        ((SpriteDataI3*)pSpriteData->field_0x7C)->field_0x18 = NULL;
    }
    flags = *(u32*)((u8*)pSpriteData + 0x3C);
    pSpriteData->field_0x6C = pSpriteData;
    flags &= 0xFF0FFFFF;
    flags |= (g_SpritePendingClut & 0xF) << 20;
    flags &= 0xFFF0FFFF;
    flags |= (g_SpritePendingClut & 0xF) << 16;
    *(u32*)((u8*)pSpriteData + 0x3C) = flags;
    pAnimHeader = *(u32*)(pAnimFileData + 8);
    pFramesData =
        HeapAlloc(SpriteAnimPackageGetFrameCount((u16*)(pAnimHeader + (mem_addr)pAnimFileData)) * sizeof(SpriteFrameData), 0);
    pBase = pSpriteData->pBase;
    pBase->pFramesData = pFramesData;
    pBase->pCurRenderFramesData = pFramesData;
    ((SpriteAnimPackage*)pSpriteData->pVramData)->tex.x = arg4;
    ((SpriteAnimPackage*)pSpriteData->pVramData)->tex.y = arg5;
    ((SpriteAnimPackage*)pSpriteData->pVramData)->clut.x = arg2;
    ((SpriteAnimPackage*)pSpriteData->pVramData)->clut.y = arg3;
    pSpriteData->pDefaultAnimFile = pAnimFile;
    SpriteSetAnimFile(pSpriteData, pAnimFile);
    pAnimations = ((SpriteAnimPackage*)pSpriteData->pVramData)->pAnimations;
    pSpriteData->field_0x60 = (u32)pAnimations + ((*(u16*)pAnimations & 0x3F) + 1) * 2;
    SpritePlayAnimation(pSpriteData, 0);
    return pSpriteData;
}
#endif


void SpriteAllocFromAnimFile(void* pAnimFile, s16 arg1, s16 arg2, s16 arg3, s16 arg4, s16 arg5) {
    SpriteData* pSpriteData;

    pSpriteData = HeapAlloc(sizeof(SpriteData), 0);
    pSpriteData->allocatedDataSize = sizeof(SpriteData);
    func_8002435C(pSpriteData, pAnimFile, arg1, arg2, arg3, arg4, arg5);
}

extern void SpriteSetAnimFile(SpriteData* pSpriteData, void* pAnimFile);
extern s32 SpriteAnimPackageTestFlag8000(void* pFrames);
extern void func_800223B0(SpriteData* pSpriteData, s16 arg1);
extern void func_80023538(SpriteData* pSpriteData, u16* pAnimEntry);
extern u8 g_IsBattle;

void SpritePlayAnimation(SpriteData* pSpriteData, s32 animId) {
    u8* pAnimations;
    u16 animOffset;

    if (pSpriteData->pDefaultAnimFile == NULL) {
        pSpriteData->pSpriteBytecode = NULL;
        return;
    }
    if (pSpriteData->pCurAnimFile == pSpriteData->pDefaultAnimFile) {
        pSpriteData->flags_0xB0.flags &= ~0x400;
    } else {
        pSpriteData->flags_0xB0.flags |= 0x400;
    }
    if (animId < 0) {
        SpriteSetAnimFile(pSpriteData, pSpriteData->pSpecialAnimFile);
        if (g_IsBattle && SpriteAnimPackageTestFlag8000(((SpriteAnimPackage*)pSpriteData->pVramData)->pFrames) == 0) {
            ((SpriteAnimPackage*)pSpriteData->pVramData)->tex.y = 0x100;
            ((SpriteAnimPackage*)pSpriteData->pVramData)->tex.x = 0x300;
        }
    } else {
        SpriteSetAnimFile(pSpriteData, pSpriteData->pDefaultAnimFile);
        if (g_IsBattle) {
            ((SpriteAnimPackage*)pSpriteData->pVramData)->tex =
                *(SVEC2*)&((SpriteDataI3*)pSpriteData->field_0x7C)->texX;
        }
    }
    pSpriteData->flags_0xAC.bytes[3] = (u8)animId;
    if (animId < 0) {
        animId = ~animId;
    }
    pAnimations = ((SpriteAnimPackage*)pSpriteData->pVramData)->pAnimations;
    animOffset = ((u16*)pAnimations)[animId + 1];
    pSpriteData->field_0x40 |= 0x100000;
    pSpriteData->pCurAnimation = pAnimations + animOffset;
    func_80023538(pSpriteData, pSpriteData->pCurAnimation);
    func_800223B0(pSpriteData, pSpriteData->field_0x80);
}

// Best attempt: 82.67% (400 bytes / 100 insns; retail is 420 / 105).
// Body shape is retail's: switch on (field_0x40 >> 13) & 0xF with the empty 0-6/14 cases
// spelt out (that is what makes retail's `sltiu v0,s1,0xF` bound check), arms in source
// order 12, 10, 13, 11, 7, 8, 9, the groupA position copy share-merged by the cross-jumper,
// and three scalar position assignments per arm (a struct assignment emits load-all then
// store-all through three registers instead of retail's one-register interleave).
// Residual is all allocator, not shape:
// 1) Retail's parameter pseudo lives in $a2 - `move a2,a0` at entry plus `move a0,a2`
//    before each of the four func_800BC158 calls, while the two `addiu s0/s2,a0` address
//    computations still read $a0. That copy is 5 of the 5 missing instructions. A second
//    local alias at the top puts it in $a1 AND routes the addius through it (416 bytes);
//    see lever a-a-surviving-copy-of-a-live-pointer-re-allocates-the-whole-function.
// 2) Retail runs the arm type chain in $v0 (srl v0,v0,13 ... andi v0,v0,0xf) and copies it
//    into $s1 last (`move s1,v0` after the `or`); this body masks straight into $s1 and
//    shifts from $s1. A `newType` local plus `animType = newType` buys the copy back
//    (408 bytes / 102 insns) but the scheduler hoists it above the `or`: 80.86%.
// Header: spelling it as two statements (`animType = field >> 13; animType &= 0xF;`) is
// what produces retail's `srl s1,v0,13 / andi s1,s1,0xf`.
// ROUND 558 un-park re-screen: this body does NOT compile as parked - the four decls below are inside
// the block, so they have to be taken with it (they are what makes the unpark compile at all). With
// them live it scores 82.67 / 400 bytes / 100 insns. cdk -O2 -G0 82.67, gcc-2.7.2-psx 59.52,
// gcc-2.6.0 59.52; no compiler reaches 100.
extern void func_800BC158(AnimTask* pAnimTask);
extern void SpriteSetTaskHandler(WorkListEntry* pTask, s32 handlerIndex);
extern IVEC3 g_BattleAnimPositionGroupA;
extern IVEC3 g_BattleAnimPositionGroupB;

#define ANIM_FIELD_TYPE_SHIFT 13

// 82.67% (400 bytes / 100 insns; retail 420 / 105) - the 5 missing instructions are retail's parameter copy (addu a2,a0 at entry + addu a0,a2 before each of the 4 BattleInitAnimTask calls) and none of the shapes tried reproduces them: a plain pAnimTask arg folds to a0 with no copy, and an extra AnimTask* local initialised from the parameter ('pOwner', tested this round) is CSE'd straight back to a0 inside the arms while taking a1 at entry - 408 bytes / 102 insns, 80.55%, and the arm masks then also land in a1.
// ROUND 752 park at 88.38% (was 82.67): retail 420 bytes / 105 insns, this body 392 / 98, 82 differing lines.
// THE FIND THIS ROUND: the case-10/11 store is written BEFORE the call, not after. Retail case 10 is
//   addu a0,a2,zero / jal func_800BC158 / sh zero,0x34(s0) - the store is the JAL DELAY SLOT, so it
//   precedes the jal in the stream and therefore in the source: curSpriteFrame = 0; then the call.
//   The old park had the call first and got a nop in that slot plus a sunk store (82.67); the swap is
//   worth 5.7 points on its own. Case 12/13 already had curSpriteFrame = 1 before the call; same reading.
// 5 OF THE 7 MISSING INSTRUCTIONS ARE THE PARAMETER ROUND-TRIP: retail has addu a2,a0,zero at entry
//   and addu a0,a2,zero before each of the four func_800BC158 calls, while the two address
//   computations (addiu s0,a0,0x38 before the copy, addiu s2,a0,0x1C in the beqz delay slot, both
//   reading the INCOMING a0) and the case-7 TimerWorkListSetTaskCallback argument all read a0. So the
//   arms' argument is a SECOND source-level pointer that a0 and a2 both carry. Unreachable from C:
//   AnimTask *pAnim = pAnimTask; used in the four arms measures 408 bytes / 102 insns / 80.55% with
//   the local in a1 and BOTH addius routed through it, i.e. cse/global-alloc merge the two pseudos and
//   the arms then need no copy at all because a0 still holds the value. Declared first, declared last,
//   with initialiser, as a statement after the declarations, and chained (animType = newType = ...) are
//   all byte-identical or worse; this is lever a-a-surviving-copy-of-a-live-pointer from the other side,
//   so treat the class as closed unless a spelling puts the value in a register cse cannot see.
// THE OTHER 2 are retail's move s1,v0 at the end of each case-12/13 arm (retail: andi v0,v0,0xF /
//   sll v1,v0,0xD / or a1,a1,v1 / move s1,v0, i.e. the new type is computed in a caller-saved temp and
//   copied into animType last). This body computes it in place (andi s1,v0,0xF) and shifts from s1.
//   animType = newType = ..., newType = ...; animType = newType; and the plain single expression all
//   coalesce to the same 98 instructions.
// NEXT LANE, untested lead for those 2: retail masks flags EARLY (and a1,v0,a1 immediately after the
//   load, before the shift chain, with the 0xFFFE1FFF constant hoisted to the arm head) where this body
//   emits and v1,v1,a1 AFTER the chain and keeps flags alive in v1. A source that masks into its own
//   local first - flags = pSpriteData->field_0x40; masked = flags & 0xFFFE1FFF; then the type chain off
//   flags and pSpriteData->field_0x40 = masked | (animType << 13) - is the shape that forces that order
//   and may be what gives the temp its own register.
// Header: spelling the arm type as two statements (animType = field >> 13; animType &= 0xF) is what
//   produces retail's in-place srl s1,v0,13 / andi s1,s1,0xF.
// Presets on the previous body: -G0 82.67, gcc-2.7.2-psx 59.52, gcc-2.6.0 59.52; the unit is
//   XenoGraphics = gcc-2.7.2-cdk -O2 -G8 and that stays.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/temp1", func_80024730);
#else
void func_80024730(AnimTask* pAnimTask) {
    SpriteData* pSpriteData = &pAnimTask->spriteData;
    WorkListEntry* pTask = &pAnimTask->task2;
    s32 newType;
    s32 animType;

    animType = pSpriteData->field_0x40 >> ANIM_FIELD_TYPE_SHIFT;
    animType &= 0xF;
    switch (animType) {
    case 12:
        pSpriteData->curSpriteFrame = 1;
        animType = newType = (((pSpriteData->field_0x40 >> ANIM_FIELD_TYPE_SHIFT) & 0xF) - 2) & 0xF;
        pSpriteData->field_0x40 = (pSpriteData->field_0x40 & 0xFFFE1FFF) | (newType << ANIM_FIELD_TYPE_SHIFT);
        func_800BC158(pAnimTask);
        pSpriteData->position.x = g_BattleAnimPositionGroupA.x;
        pSpriteData->position.y = g_BattleAnimPositionGroupA.y;
        pSpriteData->position.z = g_BattleAnimPositionGroupA.z;
        break;
    case 10:
        pSpriteData->curSpriteFrame = 0;
        func_800BC158(pAnimTask);
        pSpriteData->position.x = g_BattleAnimPositionGroupA.x;
        pSpriteData->position.y = g_BattleAnimPositionGroupA.y;
        pSpriteData->position.z = g_BattleAnimPositionGroupA.z;
        break;
    case 13:
        pSpriteData->curSpriteFrame = 1;
        animType = newType = (((pSpriteData->field_0x40 >> ANIM_FIELD_TYPE_SHIFT) & 0xF) - 2) & 0xF;
        pSpriteData->field_0x40 = (pSpriteData->field_0x40 & 0xFFFE1FFF) | (newType << ANIM_FIELD_TYPE_SHIFT);
        func_800BC158(pAnimTask);
        pSpriteData->position.x = g_BattleAnimPositionGroupA.x;
        pSpriteData->position.y = g_BattleAnimPositionGroupA.y;
        pSpriteData->position.z = g_BattleAnimPositionGroupA.z;
        break;
    case 11:
        pSpriteData->curSpriteFrame = 0;
        func_800BC158(pAnimTask);
        pSpriteData->position.x = g_BattleAnimPositionGroupB.x;
        pSpriteData->position.y = g_BattleAnimPositionGroupB.y;
        pSpriteData->position.z = g_BattleAnimPositionGroupB.z;
        break;
    case 7:
        TimerWorkListSetTaskCallback(pAnimTask, &AnimTaskCountedTimerTick);
        break;
    case 8:
        pSpriteData->prim = 0x68;
        pSpriteData->curSpriteFrame = 1;
        break;
    case 9:
        pSpriteData->field_0x36 = 3;
        pSpriteData->prim = 0x60;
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
#endif

