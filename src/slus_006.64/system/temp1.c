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

// SpriteData's flag words (0x3C, 0x40, 0xA8, 0xAC, 0xB0) as the bitfields this
// unit copies between a sprite and the sprite it spawns.
typedef struct {
    u8 unk0[0x3C];
    u32 type : 2;
    u32 hidden : 1;
    u32 flipX : 1;
    u32 flipY : 1;
    u32 unk3C_5 : 3;
    u32 unk3C_8 : 8;
    u32 unk3C_16 : 10;
    u32 unk3C_26 : 1;
    u32 unk3C_27 : 5;
    u32 unk40_0 : 8;
    u32 unk40_8 : 5;
    u32 animType : 4;
    u32 unk40_17 : 1;
    u32 unk40_18 : 1;
    u32 unk40_19 : 13;
    u8 unk44[0x64];
    u32 unkA8_0 : 1;
    u32 unkA8_1 : 29;
    u32 unkA8_30 : 2;
    u32 unkAC_0 : 2;
    u32 unkAC_2 : 1;
    u32 unkAC_3 : 3;
    u32 unkAC_6 : 1;
    u32 unkAC_7 : 12;
    u32 unkAC_19 : 13;
    u32 unkB0_0 : 8;
    u32 unkB0_8 : 1;
    u32 unkB0_9 : 1;
    u32 unkB0_10 : 1;
    u32 unkB0_11 : 1;
    u32 unkB0_12 : 20;
} SpriteBitsView;

// The 4-bit blend value is split across 0xA8 and 0xAC.
static inline s32 GetSpriteBlend(SpriteBitsView* pBits) {
    s32 low = pBits->unkA8_30;

    return (pBits->unkAC_0 << 2) | low;
}

static inline void SetSpriteBlend(SpriteBitsView* pBits, s32 blend) {
    pBits->unkA8_30 = blend;
    pBits->unkAC_0 = blend >> 2;
}

SpriteData* func_80023B84(SpriteData* pSpriteData, u16* pAnimEntry, void* pAnimPackage) {
    SpriteBitsView* pSrc = (SpriteBitsView*)pSpriteData;
    AnimTask* pAnimTask;
    SpriteData* pTarget;
    SpriteBitsView* pDst;
    u8 savedWorkListAdds;
    s32 numDirections;
    s32 type;
    u32 flagBit;

    savedWorkListAdds = g_FlagTimerWorkListAdds;
    pSrc->unkB0_11 = 1;
    if (pSrc->unkB0_8) {
        g_FlagTimerWorkListAdds = 0;
    }
    numDirections = AnimEntryGetNumDirections(pAnimEntry);
    if (numDirections == 3) {
        numDirections = pSrc->animType;
    }
    type = func_80023468(numDirections);
    pAnimTask = AnimTaskCreate(numDirections, type, pAnimPackage, 0, pSpriteData->field_0x6C);
    pAnimTask->task1.unk14_1 = 1;
    pTarget = &pAnimTask->spriteData;
    pDst = (SpriteBitsView*)pTarget;
    pDst->animType = numDirections;
    pDst->type = type;
    // The dead load of pVramData through the parameter is what gives retail its
    // eighth saved register.
    pAnimPackage = pTarget->pVramData;
    pTarget->pVramData = pAnimPackage;
    pDst->unk40_8 = pSrc->unk40_8;
    pDst->flipX = pSrc->flipX;
    pDst->flipY = pSrc->flipY;
    pDst->unk3C_8 = pSrc->unk3C_8;
    pDst->unk40_18 = pSrc->unk40_18;
    pDst->unk3C_26 = 1;
    pDst->hidden = 0;
    pTarget->moveSpeed = pSpriteData->moveSpeed;
    pTarget->direction = pSpriteData->direction;
    pTarget->scale = pSpriteData->scale;
    pTarget->curSpriteFrame = pSpriteData->curSpriteFrame;
    pDst->unkB0_9 = flagBit = pSrc->unkB0_9;
    if (flagBit) {
        pTarget->field_0x3A = pSpriteData->field_0x3A;
        pDst->unk40_8 = 3;
    }
    SetSpriteBlend(pDst, GetSpriteBlend(pSrc));
    pDst->unkB0_8 = pSrc->unkB0_8;
    pDst->unkAC_6 = pSrc->unkAC_6;
    pDst->unkAC_7 = pSrc->unkAC_7;
    pDst->unkAC_2 = pSrc->unkAC_2;
    pDst->unkA8_0 = 0;
    if (!pSrc->unkA8_0) {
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

AnimTask* func_80023FD8(s32 index, void* pAnimFile, ActorRotation* pOffset, s32 jointTaskSize) {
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
    type = func_80023468(numDirections);
    pAnimTask = AnimTaskCreate(numDirections, type, pAnimFile, jointTaskSize, NULL);
    pAnimTask->task1.unk14_1 = 1;
    pSpriteData = &pAnimTask->spriteData;
    pAnimFile = pSpriteData->pVramData;
    pSpriteData->field_0x70 = NULL;
    pSpriteData->pTargetEntitySprite = NULL;
    if (g_IsBattle) {
        pTemplate = D_800C3E1C;
        if (pTemplate) {
            pSrc = (SpriteBitsView*)pTemplate;
            pSpriteData->pCurAnimFile = pTemplate->pCurAnimFile;
            pSpriteData->pDefaultAnimFile = pTemplate->pDefaultAnimFile;
            pSpriteData->pTargetEntitySprite = pTemplate->pTargetEntitySprite;
            pSpriteData->moveSpeed = pTemplate->moveSpeed;
            pSpriteData->direction = pTemplate->direction;
            ((SpriteBitsView*)pSpriteData)->unk40_8 = pSrc->unk40_8;
            ((SpriteBitsView*)pSpriteData)->flipX = pSrc->flipX;
            ((SpriteBitsView*)pSpriteData)->flipY = pSrc->flipY;
            ((SpriteBitsView*)pSpriteData)->unk3C_8 = pSrc->unk3C_8;
            pSpriteData->scale = pTemplate->scale;
            ((SpriteBitsView*)pSpriteData)->unk3C_26 = 1;
            ((SpriteBitsView*)pSpriteData)->hidden = 0;
            ((SpriteBitsView*)pSpriteData)->unkAC_2 = pSrc->unkAC_2;
            ((SpriteBitsView*)pSpriteData)->unkAC_7 = pSrc->unkAC_7;
            pSpriteData->field_0x7C = pTemplate->field_0x7C;
            pSpriteData->field_0x7C = pTemplate->field_0x7C;
            SetSpriteBlend((SpriteBitsView*)pSpriteData, GetSpriteBlend(pSrc));
            pSpriteData->field_0x50 = pTemplate->field_0x50;
            *(u8*)((u8*)pSpriteData + 0x8D) = *(u8*)((u8*)pTemplate + 0xAF);
        }
    }
    pSpriteData->pCurAnimFile = NULL;
    pSpriteData->pDefaultAnimFile = NULL;
    pSpriteData->curSpriteFrame = 0;
    pSpriteData->pVramData = pAnimFile;
    ((SpriteBitsView*)pSpriteData)->animType = numDirections;
    ((SpriteBitsView*)pSpriteData)->type = type;
    pSpriteData->field_0x82 = *(u16*)&g_GfxWorkListCapacity;
    pSpriteData->position.x = pOffset->vx << 16;
    pSpriteData->position.y = pOffset->vy << 16;
    pSpriteData->position.z = pOffset->vz << 16;
    func_80023538(pSpriteData, pAnimEntry);
    func_80024730(pAnimTask);
    return pAnimTask;
}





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

extern void func_800BC158(AnimTask* pAnimTask);
extern void SpriteSetTaskHandler(WorkListEntry* pTask, s32 handlerIndex);
extern IVEC3 g_BattleAnimPositionGroupA;
extern IVEC3 g_BattleAnimPositionGroupB;

typedef struct {
    u8 unk0[0x40];
    u32 unk0x40_0 : 13;
    u32 type : 4;
} AnimTypeView;

// PARK 90.19% (400 bytes / 100 insns; retail 420 / 105). The arm type is a bitfield
// (AnimTypeView) stored through `newType`. Residual: retail copies the parameter to a2
// at entry (`addu a2,a0`) and passes it to the four func_800BC158 calls with
// `addu a0,a2`, while the two address computations and the case-7 call keep using a0;
// ours leaves it in a0, so the arms have no copy and the mask/flags registers shift
// (a1/v0 retail, v1 ours). An `AnimTask* pOwner` copy for the four calls gets the
// registers the other way round (copy in a0, parameter in a1; 88.08%), with or without
// the case-7 call using it, and in any declaration order.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/temp1", func_80024730);
#else
void func_80024730(AnimTask* pAnimTask) {
    SpriteData* pSpriteData = &pAnimTask->spriteData;
    WorkListEntry* pTask = &pAnimTask->task2;
    s32 animType;
    s32 newType;

    animType = ((AnimTypeView*)pSpriteData)->type;
    switch (animType) {
    case 12:
        pSpriteData->curSpriteFrame = 1;
        newType = (((AnimTypeView*)pSpriteData)->type - 2) & 0xF;
        ((AnimTypeView*)pSpriteData)->type = newType;
        animType = newType;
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
        newType = (((AnimTypeView*)pSpriteData)->type - 2) & 0xF;
        ((AnimTypeView*)pSpriteData)->type = newType;
        animType = newType;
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

