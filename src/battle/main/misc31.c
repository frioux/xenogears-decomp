#include "common.h"
#include "field/actor.h"
#include "battle/actor.h"
#include "psyq/libgpu.h"
#include "psyq/libgte.h"
#include "psyq/inline_c.h"
#include "system/animation.h"

// The screen radius the slot projection keeps the group inside: under it the frame uses
// the projection's own distance, over it the distance is scaled by radius / this.
#define BATTLE_ANIM_RADIUS_MAX 120

// Where the render/pad state block starts inside g_BattleStateWork.
#define BATTLE_RENDER_STATE_OFFSET 0x8000

// The 0x20-byte timer work-list task BattleQueueActorSlotTask and BattleAnimTaskAllocArchiveEntry
// queue (TimerWorkListAllocateTask payload 4): a work-list entry followed by the
// 4-byte payload they carry - a pointer for one, an archive index for the other.
typedef struct {
    /* 0x00 */ WorkListEntry entry;
    /* 0x1C */ u32 payload;
} BattleAnimWorkTask; // Size: 0x20

// The sprite colour pulse task (g_BattleSpriteColorTask): the work-list entry, the
// sprite it tints, and the angle it steps each frame.
typedef struct {
    /* 0x00 */ WorkListEntry entry;
    /* 0x1C */ SpriteData *pSpriteData;
    /* 0x20 */ s32 angle;
    /* 0x24 */ u8 unk24[0x4];
} BattleSpriteColorTask; // Size: 0x28

extern s32 g_BattlePendingAnimState;
extern s16 D_800C3740;
extern u8 g_BattleAnimCommandsSuppressed;
extern u8 D_800C3688;

extern void BattleSetAnimState(s32);
extern void HeapFree(void *pMem);
extern void WorkListRemoveTask(void *pEntry);
extern void TimerWorkListRemoveTask(void *pEntry);
extern void func_8001F6B0(u8 *pEntry);
extern s32 rcos(s32 a);
extern s32 rsin(s32 a);
extern void SpriteSetIVec3(IVEC3 *pVector, s32 x, s32 y, s32 z);
extern s32 BattleGetActorHeight(s32 arg0);
extern s32 g_GfxOTDepthShift;
extern MATRIX g_BattleViewMatrix;
extern void TimerWorkListSetTaskCallback(void *pEntry, void *pCallback);
extern void func_800A9540(s32 arg0);
extern void func_800BB620(BattleAnimWorkTask *pTask);
extern void func_800BB6E0(BattleAnimWorkTask *pTask);
extern s32 ArchiveDataSync(void);
extern u8 *TimerWorkListAllocateTask(void *pData, s32 dataSize);
extern u8 g_FlagTimerWorkListAdds;
extern u8 g_TaskHeapAllocFlags;
extern s32 g_BattlePendingActorTaskCount;
extern u8 g_BattleAnimTaskAllocCount;
extern u32 g_BattleGteDepthCueValue;
extern s32 g_BattleAnimStateId;
extern u8 g_BattleActiveAnimTaskCount;
extern s32 g_BattleAnimStateFlags;
extern BattleSpriteColorTask *g_BattleSpriteColorTask;
// The anim tasks the two owner groups run; AnimTask (system/animation.h) is the
// record: entry, the entry the owner list links, then the sprite it animates.
extern AnimTask *g_BattleAnimOwnerTaskGroupA;
extern AnimTask *g_BattleAnimOwnerTaskGroupB;
extern u16 g_BattleAnimSavedGroupStates[];
extern u16 g_BattleAnimSavedGroupStatesB[];
extern s16 g_BattleAnimGroupStates[];
extern u16 g_BattleAnimGroupStatesB[];
extern void WorkListsRemoveEntriesForData(void *pTask);
extern void AnimScriptTick(SpriteData *pSprite);
extern void SpriteApplyMovementStep(SpriteData *pSprite);
extern void WorkListTaskSetOnFreeCallback(void *pEntry, void *pCallback);
extern u16 D_800C3CDC;
extern u16 D_80059454;
extern IVEC3 g_BattleAnimPositionGroupA;
extern IVEC3 g_BattleAnimPositionGroupB;
extern void func_800BC460(u32 actorMask);
extern s32 g_BattleAnimState;
extern void func_800BB350(u32 slot);
extern void BattleActorSyncPositionFromModel(AnimTask *pTask);
extern AnimTask *WorkListsAddTasks(u32 allocSize, void *pData, void *pTimerCallback,
                                  void *pWorkCallback, void *pOnFreeCallback);
extern void func_80023804(SpriteData *pSprite);
extern void SpriteInitBaseWithInternalStorage(SpriteData *pSprite);
extern void SpriteSetScale(SpriteData *pSprite, s16 scale);
extern u16 g_GfxWorkListCapacity;
extern SpriteAnimPackage g_SpriteAnimPackageDirs5;
extern void func_800A979C(s32 arg0, s16 arg1, s16 arg2, s16 arg3, s16 arg4);
extern void func_800A4654(MATRIX *pMatrix, SVECTOR *pA, SVECTOR *pB, s32 depth,
                          s32 primIndex, SVECTOR *pC, SVECTOR *pD, s32 scale);
extern SVECTOR g_BattleSlotVectors;
extern SVECTOR g_BattleSlotVectorsB;
extern SVECTOR D_800C3730;
extern SVECTOR g_BattleDrawScaleX;
extern u8 g_BattleSlotDrawSuppressed;
extern u8 g_BattleStateWork[];

extern IVEC3 *g_BattleAnimSweepPos;
extern s32 g_BattleAnimSweepRadius;
extern s16 g_BattleAnimSweepAngle;

// The battle animation frame: the two group reference vectors the slot vectors are
// cued towards (g_BattleAnimGroupStates is that pair), the rotation built from their
// difference and the distance between them.
typedef struct {
    /* 0x00 */ s32 unk0;
    /* 0x04 */ SVECTOR groupA;
    /* 0x0C */ SVECTOR groupB;
    /* 0x14 */ SVEC rotation;
    /* 0x1A */ u16 unk1A;
    /* 0x1C */ s32 distance;
} BattleAnimFrame; // Size: 0x20

extern BattleAnimFrame g_BattleAnimFrame;

// The battle work block g_BattleStateWork + 0x8000 starts (misc29's BattleRenderState);
// only the two words this function feeds the draw call are carried here.
typedef struct {
    /* 0x000 */ u8 unk0[0xC54];
    /* 0xC54 */ s32 unkC54;
    /* 0xC58 */ u8 unkC58[0x2C];
    /* 0xC84 */ s32 unkC84;
} BattleDrawState; // Size: 0xC88

// The three actor-slot spawn positions the slot allocator hands out, one pair each.
typedef struct {
    /* 0x0 */ s16 x;
    /* 0x2 */ s16 y;
} BattleActorSlotPos; // Size: 0x4

extern BattleActorSlotPos g_BattleActorSlotSpawnPos[3];
extern u16 g_BattleActorSlotUsedMask;
extern u8 g_BattleAllActorTasksDone;


// Battle-side view of a battle actor's SpriteData (include/field/actor.h); the same
// record src/battle/main/misc30.c views. Its 0x2E/0x30/0x36/0x38 fields are unnamed
// spans in BattleSpriteState, which other battle units' matches depend on.
typedef struct {
    /* 0x00 */ BattleFixed16Vector position;
    /* 0x0C */ u8 unkC[0x22];
    /* 0x2E */ s16 otDepth; // projected depth + field_0x30, 0 when the projection clips
    /* 0x30 */ s16 field_0x30;
    /* 0x32 */ u8 unk32[0x4];
    /* 0x36 */ volatile u16 height; // volatile: the original reloads it after the store
    /* 0x38 */ u16 halfHeight;
    /* 0x3A */ u8 unk3A[0x6E];
    /* 0xA8 */ u32 flags_0xA8;
    /* 0xAC */ u32 flags_0xAC;
} BattleActorSprite; // Size: 0xB0
// The 0x1C-byte per-slot records at the head of g_BattleStateWork, as this unit
// reads them: the slot's spawn point in whole screen units.
typedef struct {
    /* 0x00 */ u8 unk0[0x7];
    /* 0x07 */ u8 unk7; // nonzero: the slot is skipped by the frame fit
    /* 0x08 */ u8 unk8; // nonzero: the slot's height is projected as well
    /* 0x09 */ u8 unk9[0x5];
    /* 0x0E */ u16 x;
    /* 0x10 */ u16 z;
    /* 0x12 */ u8 unk12[0xA];
} BattleSlotWorkRow; // Size: 0x1C

// The three position halves go through TWO temporaries: the first load lands in $v1
// because $v0 still holds the height, and a single temp shared by all three costs the
// register split (99.61%).
void BattleUpdateActorSpriteDepth(u8 *pTask) {
    BattleActorSprite *pSprite;
    SVECTOR vec;
    long sxy;
    long flag;
    s32 nOTOffset;
    s32 mode;
    s32 whole;
    s32 whole2;

    pSprite = *(BattleActorSprite **)(pTask + 4);
    mode = pSprite->flags_0xA8 >> 30;
    pSprite->height = BattleGetActorHeight(((pSprite->flags_0xAC & 3) << 2) | mode);
    pSprite->halfHeight = pSprite->height >> 1;
    whole = pSprite->position.xWhole;
    vec.vx = whole;
    whole2 = pSprite->position.yWhole;
    vec.vy = whole2;
    whole2 = pSprite->position.zWhole;
    vec.vz = whole2;
    SetRotMatrix(&g_BattleViewMatrix);
    SetTransMatrix(&g_BattleViewMatrix);
    nOTOffset = (RotTransPers(&vec, &sxy, &sxy, &flag) >> g_GfxOTDepthShift) +
                pSprite->field_0x30;
    if (flag & 0x8000) {
        nOTOffset = 0;
    }
    pSprite->otDepth = nOTOffset;
}

void BattleFreeActorSpriteTask(u8 *pEntry) {
    u32 unused[2];
    WorkListRemoveTask(pEntry + 0x1C);
    TimerWorkListRemoveTask(pEntry);
    HeapFree(pEntry);
}
// 98.10% at the original's exact 496 bytes: all 124 instructions are present and in
// retail's order, and only the closing group differs - the flags_0xA8 word ends in $v0
// where retail keeps it in $a0, and its store lands after the 0xAC block's `andi`
// instead of between that `andi` and its `and`. Measured: this body (98.10), the shift
// operand first `(slot << 30) | (flags & 0x3FFFFFFF)` (97.78, which does get the store
// position right but rotates all four registers), the two-statement
// `&= 0x3FFFFFFF; |= slot << 30` split (98.10), the word in a u32 local read before the
// two NULL file stores (98.10), the shift in its own local just above the store (96.49,
// the 0x3FFFFFFF mask leaves $v1), the two flag statements swapped (88.44), the pair in a
// do/while(0) block (91.40, which also pulls the masks into $s2/$s3 and moves a save) and
// a VOLATILE lvalue on the flags_0xA8 store (98.10, and it is the wrong direction: the
// store then lands straight after the `or`, before the 0xAC load, with the word still in
// $v0 - retail's store sinks past the 0xAC load and its `andi`, so it has to stay a
// movable plain store). A 3-minute permuter run from this body (1518 iterations) found
// nothing, so the residual is where sched2 puts the store, not the C.
// R396 re-measured 98.10 at 496 bytes: the whole difference is one register - retail
// holds the flags_0xA8 word in $a0 and the slot<<30 temp in $v0, this body the other
// way round, and the sunk store follows from it ($v0 is needed again by the 0xAC
// block's srl). Also measured: the shift in a local computed above the pVramData
// store (96.49, and the mask's ori moves).
// R419 re-measured 98.10 at 496 bytes and measured three more spellings, all no better:
// a `u32 slotBits = slot << 30;` statement above the flags store (96.49) and the same
// with the flags word also in a local (96.49) - the shift's pseudo is created before the
// load's in both, yet the load still takes $v0 and the shift $a0, so creation order is
// not what local-alloc is sorting on here; `(slot << 30) | (flags & 0x3FFFFFFF)` 97.78.
// The mirror is what the fourth spelling below cannot reach: retail's order is
// shift->$v0, mask->$v1, load->$a0, ours load->$v0, mask->$v1, shift->$a0.
// R434 re-measured 98.10 at 496 bytes: the whole residual is the mirror this note names.
// One new spelling: the flipped operand order (slot << 30) | (flags & 0x3FFFFFFF) is
// 97.78, and it shows why the register splits rotate - the 0x3FFFFFFF mask's pseudo
// moves too (lui a0 instead of lui v1), so the very source order that gives the shift
// $v0 hands the mask $a0. Per levers a-flag-word-rmw-mask-can-never-take-v0,
// a-bitfield-store-is-the-same-rtl and a-single-use-constant-local-is-folded this is
// the flag-word RMW allocator family: the masked word and the shift result tie at
// priority 1.0 and the earlier-created pseudo (the load, here) takes $v0, so retail's
// mirror needs the shift's pseudo created before the load's, which no spelling that
// keeps the load first reaches.
// R447 re-measured 98.10 at 496 bytes and added two more: the in-place chain on a NAMED
// local (flags = pSprite->flags_0xA8; flags &= 0x3FFFFFFF; flags |= slot << 30; store) is
// BYTE-IDENTICAL to the one-expression body, so a-in-place-chain-on-a-named-local does
// not reach this one either; a do { } while (0) around only the flags_0xA8 store splits
// the block and costs an instruction (87.65, 500 bytes). Retail's `sll v0,s5,0x1e` sits
// in the $v0 whose address temp (s7+0x8CB8) dies two instructions earlier, so both bodies
// hand that one dying register to one of the two pseudos and the RTL creation order
// (load, then mask, then shift) decides which - retail's needs shift, mask, word, i.e.
// the mask forced into a register BEFORE the word load, which expand_binop's andsi3 can
// never do (its operand is the memory ref), so park here.
// R460 re-measured 98.10 at 496 bytes and added three results. (1) The in-place-chain
// lever's precondition (the load as its OWN statement, placed where retail's `lw a0,0xA8`
// sits, right after the 0x8CB8 store) is byte-identical to the one-expression body, so
// pinning the word's register first does not help here. (2) Creating the shift before the
// load (`slotBits = slot << 30;` above the two NULL stores, then `flags = slotBits |
// (flags_0xA8 & 0x3FFFFFFF)`) reaches 97.78 with a THREE-way rotation: mask $a0, word $v0,
// shift $v1 - the mask follows whatever the other two pick, so only the word-versus-shift
// pair decides and the mask can never be pinned independently. (3) Cross-check:
// system/temp1 func_80023B84 is a MATCHED function with the same one-expression statement
// and the same cdk compiler, and retail there holds the mask in $v0, the word in $a1 and
// the shift in $a0 - i.e. the mask keeps the low register only when its live range is long
// (created well above the load). So the residual is which of word/shift local-alloc sees
// first after sched1, not the source order, and every spelling that gets the pair right
// moves the mask. Park.
// R473 re-measured 98.10% at 496 bytes / 124 insns (un-parked, whole first output read) and
// named the MECHANISM behind the second diff row: the sunk `sw a0,0xA8(s0)` is NOT a separate
// residual. Ours reuses $v0 for `srl v0,s5,0x2`, which is the register the OR just wrote, so
// the WAW forces the store before that `srl`; retail's `srl` overwrites the shift's own dying
// $v0 and nothing pins the store, so sched2 sinks it past the 0xAC block's `lw`/`andi`. Fix the
// word/shift pair and the store position follows for free - do not spend a run trying to move
// the store alone (which is what the earlier `volatile` spelling did, in the wrong direction).
// With the priorities tied (word 3 refs / 3 insns, shift 2 refs / 2 insns, quotient 1.0 both)
// only a strictly greater shift priority or a strictly smaller word priority reorders them, and
// the one lever for the latter - lengthening the word's live range past the two NULL stores and
// the sb - is what every measured spelling already contains. Park again; closed.
// R553 re-measured 98.10% at 496 bytes / 124 insns (un-parked, whole first output read): the
// residual is exactly the word/shift mirror of R473, no drift. One new probe: the whole-function
// preset screen under -O3 scores the same 98.10 (gcc-2.7.2-cdk -O3 -G0), so this is not an
// optimisation-level question - and the 114 instructions that already match pin the compiler.
// No new spelling and no permuter run (a 3-minute run from this body is already recorded, and
// 98.10 is under the 99% permuter gate). Closed.
// R601 re-measured 98.10% at 496 bytes / 124 insns (un-parked, whole first output read): no drift,
// the residual is the word/shift mirror named above and no new spelling was measured. One
// correction to the record: the R460 cross-check is WRONG - system/temp1's func_80023B84 is not a
// matched function but an 85.47% park, and both occurrences of this one-expression statement in
// temp1.c (lines 819 and 954) sit inside its comment block, so it is not evidence about retail's
// register order. The priority arithmetic in R473 (word 3 refs / 3 insns against shift 2 refs /
// 2 insns, quotient 1.0 both, so creation order decides and the load is expanded first) stands on
// its own. Closed.

// R640 re-measured 98.10% at 496 bytes / 124 insns (un-parked, whole first output read): no drift, the
// residual is the word/shift mirror above (lw v0 / sll a0 here against retail's lw a0 / sll v0), the sunk
// 0xA8 store follows from it, and the mask stays $v1 in both. No new spelling was measured: levers.md's
// a-global-allocno-priority-is entry already carries the arithmetic proof for this body (andsi3 forces the
// mask's pseudo after expand_binop created the loaded word's, so the mask can never take $v0 and the word
// can never lose it), and a permuter run from this exact body is on record. Below the 99% gate, so no
// second run. Closed.
// R660 re-measured 98.10% at 496 bytes / 124 insns (un-parked, whole first output read): no drift, the same
// lw v0 / sll a0 mirror against retail's lw a0 / sll v0 and the same sunk 0xA8 store. One new spelling measured:
// rerouting the OR through the shift (`slotBits = slot << 30; slotBits |= pSprite->flags_0xA8 & 0x3FFFFFFF;
// store slotBits`) is 97.78% at the same 496 bytes, and it is informative rather than closer - the `|=` makes the
// or in-place on the SHIFT's allocno, and sched1 then hoists that `sll` ~10 instructions up into the gap after
// SpriteSetScale, so the shift's live range grows (2 refs over ~10 insns = 0.2 against the word's 1.0) and it can
// never win $v0; the or follows the C expression's FIRST operand (`or a0,a0,v0` with $a0 = shift here, in-place on
// the word in both retail and the base body), so operand order is confirmed as not a lever. That also explains why
// every "create the shift first" spelling (this one, `slotBits` above the store, above the two NULL stores) lands
// in a rotation: creating it first only makes sched1 move it, which lengthens exactly the live range that decides.
// levers.md lookups this round: a-global-allocno-priority-is (and its successor an-allocno-sorts-on-refs-times-
// log-refs-over-live-with-no-size-term, whose no-size-term rule kills a u8/u32 retype of `slot`) and
// a-block-local-constant-beats-the-global-in-place-or-because-local-alloc-runs-first (its precondition is a
// parameter-register preference; `slot` is in $s5 here, so it does not apply). The reachable threshold is a
// strictly greater shift priority, i.e. 3 refs at a 2-insn live range - one instruction retail does not have - so
// this stays parked. Below the 99% gate: no permuter run.
// R682 re-measured 98.10% at 496 bytes / 124 insns (un-parked, whole first output read): no drift.
// The -dl/-dg read (recipe: this unit's cc1 -O2 -G0 -da -dl -dg on build/src/battle/main/misc31.c.i) CORRECTS the
// older framing of this park: the tie is not word-vs-shift. The flag region's block-local pseudos are
// 155 = the flags_0xA8 load, 2 refs / 12 insns = 0.166; 156 = its and, 2/4 = 0.5; 158 = the slot<<30 sll, 2/3 = 0.667;
// 159 = the OR result, 2/2 = 1.0; 160 = the flags_0xAC load, 2/8 = 0.25; 163 = the slot>>2 srl, 2/2 = 1.0.
// Dispositions print 157 in 3, 158 in 4, 159 in 2, 160 in 3, 161 in 3, 163 in 2, so the OR RESULT (159) is processed
// first at the top priority, takes $v0, and the load (155) and its and (156) are TIED onto 159's register - the word
// sits in $v0 only because the or-result does. The shift (158) is processed second, finds $v0 taken and takes $a0.
// Retail's map (or in-place on $a0 with the word, shift in $v0) therefore needs 158 processed BEFORE 159: either
// 158's live range at 2 insns (it is 3 - the sll, the sched1-hoisted lw v1,172 and the or) or 159's at 4 (it is 2 -
// the or and its store). Both counts are pinned by retail's own 124 instructions: the RTL-two-pseudos case of
// a-three-way-rotation-is-closed-when-the-loser-needs-a-floor-log2-step (see the R682 paragraph, which reaches the
// 2-insn adjacency and shows what it costs).
// One spelling measured this round: reading pSprite->flags_0xAC.flags into a u32 local above the pair is
// BYTE-IDENTICAL to the body below (creating the 0xAC load's def earlier does not move the RTL - sched1 puts it back
// between the sll and the or). Levers read: the one above, the-dg-processing-order-is-not-the-hand-out-order-for-
// caller-saved-allocnos (read the dispositions against what is free, do not argue from the quotients), and
// a-pair-flip-needs-two-more-refs-on-the-losing-side. At 98.10, under the permuter gate (a 3-minute run from this
// body is on record, R460), and closed on the arithmetic. Park.
// R682 also measured the flip from the other side, and it says exactly where the residual lives: computing the whole
// flags_0xA8 word into a u32 local, then the flags_0xAC statement, then storing the local, is 88.44% at the same
// 496 bytes / 124 insns - and the register pair DOES flip there (`and v1,v1,a1` / `sll v0,s5,0x1e` / `or v1,v1,v0`
// adjacent, i.e. the shift in $v0 and the word in $v1). Two things follow. (1) The tie at 1.0 is real: when the sll
// ends up ADJACENT to its or (live 2), the shift wins $v0 on uid order against the or-result and the rest of retail's
// map follows - so what the base body needs is not a different operand or a different local but the sched1 slot
// between the sll and the or closed, and the 0xAC load (pseudo 160, `lw v1,172`) is what sched1 parks in it. (2) No
// source order buys that slot alone: any body that gets the adjacency ends up putting the 0xAC store before the
// 0xA8 one, which costs 22 differing lines (retail stores 168 before 172), because the interposing chain in retail's
// own stream (`srl`, `lw v1,172`, `andi`) is scheduled, not stored. Park on that coupling rather than on the tie.
// R703 re-measured 98.10% at 496 bytes / 124 insns (un-parked, whole first output read): no drift, the
// word/shift mirror and the store position are the residual named above. One unmeasured spelling tried: BOTH
// flag words in their own u32 locals (wordA8 = ...; wordAC = ...; store wordA8; store wordAC;), which is the
// only ordering that keeps retail's 168-before-172 store order AND lengthens the word's live range across the
// 0xAC chain - BYTE-IDENTICAL to the body below (cc1 folds both locals back, 98.10 / 496 / 124), so the store
// position is sched1/sched2's and not reachable from the two-statement spelling. Below the 99% permuter gate;
// closed. Re-parked.
// R724 re-measured 98.10% at 496 bytes / 124 insns (un-parked, whole first output read): no drift, the
// word/shift mirror plus the store it drags with it, exactly as R682 left it. Two spellings measured this round,
// both from locals created above the pair (the only region no earlier round touched): creating the 0xAC statement's
// HALFWORD (`hi = (slot >> 2) & 3;` above the pair, then `... | hi`) is 97.62% at the same 496 / 124 and rotates the
// whole tail one register (v1 for the srl/andi/and/or chain against retail's v0), i.e. the srl's live range is what
// moves, not the word/shift pair. Creating the 0xAC statement's MASKED WORD (`hi = pSprite->flags_0xAC.flags & ~3;`
// above the pair, then `hi | ((slot >> 2) & 3)`) is BYTE-IDENTICAL to the body below - the `and` rides along with
// the load, so R682's load-only result extends to the masked value. Also measured: the whole-function preset screen
// `tools/scripts/try_flags.sh battle/main/misc31 func_800BB350 --gcc gcc-2.6.0-psx --gp -G0` is 79.19%, so this is
// not a compiler question (cdk -O3 was already 98.10). Lever read: creating-the-rival-first-only-lets-sched1-
// lengthen-its-live-range (this function, round 660) plus its R703 addendum - the closure stands, the reachable
// threshold is still a strictly greater shift priority (3 refs at a 2-insn range) or an or-result live range of 4,
// and retail's own 124 instructions pin both. Below the 99% permuter gate (a 3-minute run from this body, R460).
// Closed.
// R745 re-measured 98.10% at 496 bytes / 124 insns after un-parking (whole first output read): no
// drift, the word/shift mirror and the store position it drags with it are the residual, exactly as
// R473/R682 named them. One new spelling measured from this body: the merge as '+' instead of '|'
// (`pSprite->flags_0xA8 = (flags & 0x3FFFFFFF) + (slot << 30)`) is 97.74% at the same 496 / 124 with
// `addu v0,v0,a0` where retail has `or` - the instruction itself changes, so the arithmetic spelling
// is ruled out and '|' is retail's. Re-verified the note's own 88.44% for the swapped-statement body
// (22 differing lines). Still below the 99% permuter gate; closed.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc31", func_800BB350);
#else
void func_800BB350(u32 slot) {
    u8 *pBase;
    AnimTask *pTask;
    SpriteData *pSprite;
    u8 saved;
    s32 scale;
    s32 dx;
    s32 dy;
    pBase = g_BattleStateWork;
    if (*(SpriteData **)(pBase + slot * 4 + 0x8C8C) != NULL) {
        return;
    }
    saved = g_FlagTimerWorkListAdds;
    g_FlagTimerWorkListAdds = 0;
    pTask = WorkListsAddTasks(sizeof(AnimTask), NULL, BattleActorSyncPositionFromModel,
                              BattleUpdateActorSpriteDepth, BattleFreeActorSpriteTask);
    pSprite = &pTask->spriteData;
    pSprite->field_0x6C = pTask;
    pTask->task1.unk4 = pSprite;
    pTask->task2.unk4 = pSprite;
    func_80023804(pSprite);
    SpriteInitBaseWithInternalStorage(pSprite);
    pSprite->field_0x40 = (pSprite->field_0x40 & 0xFFFE1FFF) | 0x8000;
    *(u32 *)((u8 *)pSprite + 0x3C) &= ~3;
    pSprite->field_0x6C = pTask;
    pSprite->flags_0xA8 &= ~1;
    ((SpriteDataI3 *)pSprite->field_0x7C)->field_0x8 = 0;
    ((SpriteDataI3 *)pSprite->field_0x7C)->field_0xC = 0;
    // the original stores the work-list capacity here and overwrites it with the
    // sprite's own scale below; the first store is dead but is in the object
    scale = 0x2000;
    pSprite->field_0x82 = g_GfxWorkListCapacity;
    pSprite->position.x = ((BattleSlotWorkRow *)(pBase + slot * 0x1C))->x << 16;
    pSprite->position.z = ((BattleSlotWorkRow *)(pBase + slot * 0x1C))->z << 16;
    pSprite->position.y = 0;
    // volatile on both halves: the original stores the height and then reloads it
    *(volatile u16 *)&pSprite->field_0x36 = BattleGetActorHeight(slot);
    pSprite->field_0x38 = *(volatile u16 *)&pSprite->field_0x36 >> 1;
    pSprite->field_0x82 = scale;
    SpriteSetScale(pSprite, scale);
    pSprite->pVramData = &g_SpriteAnimPackageDirs5;
    *(SpriteData **)(pBase + slot * 4 + 0x8C8C) = pSprite;
    *(AnimTask **)(pBase + slot * 4 + 0x8CB8) = pTask;
    pSprite->pSpecialAnimFile = NULL;
    pSprite->pDefaultAnimFile = NULL;
    g_FlagTimerWorkListAdds = saved;
    // the slot index is carried across both flag words: its low two bits in the top
    // of flags_0xA8, its high two in the low bits of flags_0xAC
    pSprite->flags_0xA8 = (pSprite->flags_0xA8 & 0x3FFFFFFF) | (slot << 30);
    pSprite->flags_0xAC.flags = (pSprite->flags_0xAC.flags & ~3) | ((slot >> 2) & 3);
}
#endif










void BattleSpawnActorSlot(BattleAnimWorkTask *pTask) {
    s32 i;
    u16 slotBit;
    u32 payload;
    BattleActorSlotPos *pSlotPosTable;
    BattleActorSlotPos *pSlotPos;

    for (i = 0, slotBit = 1; i != 3; i++, slotBit <<= 1) {
        if ((g_BattleActorSlotUsedMask & slotBit) == 0) {
            g_BattleActorSlotUsedMask |= slotBit;
            break;
        }
    }
    // the base and the sum live in two variables: retail forms the table address
    // before it scales the index
    pSlotPosTable = g_BattleActorSlotSpawnPos;
    pSlotPos = pSlotPosTable + i;
    // the payload is a word for the slot's owner and a halfword for its target angle
    func_800A979C(pTask->payload, pSlotPos->x, pSlotPos->y, 0,
                  (s16)(*(u16 *)&pTask->payload + 0x1C0));
    // read before the decrement so the count store fills the call's delay slot
    payload = pTask->payload;
    g_BattleAnimTaskAllocCount--;
    func_800BB350(payload);
    pTask->entry.onFreeCallback(pTask);
    g_BattlePendingActorTaskCount--;
    if (g_BattlePendingActorTaskCount == 0) {
        g_BattleAllActorTasksDone = 1;
    }
}
// PARK STACK_SWITCH - 64.32% / 76 bytes / 19 instructions against retail's 112 bytes / 28.
// Every instruction retail has is reproduced except the heap stack switch, and the register pair and
// frame it forces: retail saves the entry pointer in $s0/$s1 and runs the callee on the heap block
// (addiu v0,s0,0xF00 / move t0,v0 / sw $sp,0(t0) / addiu t0,t0,-4 / move $sp,t0 ... addiu $sp,$sp,4 /
// lw $sp,0($sp)). Without the switch gcc keeps the argument setup before the call and reuses one saved
// register for pTask and pBlock, so the frame is 0x18 not 0x20 and $s1 is unused (2 instructions).
// No C construct emits that group: __builtin_alloca(0x1000) gives addu $sp,$sp,-4096 plus a $fp frame
// pointer and a char[0x1000] VLA a 4120-byte frame; neither touches a HeapAlloc'd block. All 9 stubs
// in this repo with the same lw $sp,0($sp) are still INCLUDE_ASM.
// measured with the typed pTask prototype and an ArchiveDataSync declaration in scope (2026 re-measure,
// same body, same 64.32%): the park could not compile before, the externs above were void f(u8 *) and
// ArchiveDataSync was never declared in this unit.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc31", func_800BB620);
#else
void func_800BB620(BattleAnimWorkTask *pTask) {
    u8 *pBlock;

    if (ArchiveDataSync() == 0) {
        pBlock = HeapAlloc(0x1000, 1);
        BattleSpawnActorSlot(pTask);
        HeapFree(pBlock);
    }
}
#endif

void BattleAnimTaskAllocArchiveEntry(BattleAnimWorkTask *pTask) {
    func_800A9540(pTask->payload);
    g_BattleAnimTaskAllocCount++;
    TimerWorkListSetTaskCallback(pTask, func_800BB620);
}
// PARK STACK_SWITCH - 68.62% / 92 bytes / 23 instructions against retail's 128 bytes / 32.
// The same residual as func_800BB620: the heap stack switch (7 instructions) plus the callee-saved
// copy of the entry pointer it forces (2). Everything else is retail's, including the second guard
// (lui/lbu on g_BattleAnimTaskAllocCount with its load-delay nop) and the two guards branching to one
// shared exit label, which this && body reproduces.
// measured with the typed pTask prototype and an ArchiveDataSync declaration in scope (2026 re-measure
// of the same body, same 68.62%): the park could not compile before, the externs above were
// void f(u8 *) and ArchiveDataSync was never declared in this unit.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc31", func_800BB6E0);
#else
void func_800BB6E0(BattleAnimWorkTask *pTask) {
    u8 *pBlock;

    if (ArchiveDataSync() == 0 && g_BattleAnimTaskAllocCount == 0) {
        pBlock = HeapAlloc(0x1000, 1);
        BattleAnimTaskAllocArchiveEntry(pTask);
        HeapFree(pBlock);
    }
}
#endif

void BattleQueueActorSlotTask(u8 *pEntry) {
    u8 saved;
    BattleAnimWorkTask *pTask;
    s32 pendingCount;

    saved = g_FlagTimerWorkListAdds;
    g_FlagTimerWorkListAdds = 0;
    g_TaskHeapAllocFlags = 1;
    pTask = (BattleAnimWorkTask *)TimerWorkListAllocateTask(NULL, 4);
    TimerWorkListSetTaskCallback(pTask, func_800BB6E0);
    // the counter is read into a local first: retail puts the payload store in the
    // load-delay slot of that read, which a plain ++ cannot
    pendingCount = g_BattlePendingActorTaskCount;
    pTask->payload = (u32)pEntry;
    g_TaskHeapAllocFlags = 0;
    g_BattlePendingActorTaskCount = pendingCount + 1;
    g_FlagTimerWorkListAdds = saved;
}
void BattleResetAnimState(void) {
    g_BattleGteDepthCueValue = 0x200;
    g_BattleAnimStateId = -1;
    g_BattleActiveAnimTaskCount = 0;
    g_BattleAnimStateFlags = 1;
    BattleSetAnimState(0);
}
void BattleBuildMatrixFromThreeVectors(MATRIX *pMatrix, SVECTOR *pA, SVECTOR *pB, SVECTOR *pC) {
    VECTOR vTmp;
    VECTOR vB;
    VECTOR vC;
    VECTOR vD;

    SpriteSetIVec3((IVEC3 *)&vTmp, pB->vx - pA->vx, pB->vy - pA->vy, pB->vz - pA->vz);
    vD.vx = pC->vx;
    vD.vy = pC->vy;
    vD.vz = pC->vz;
    VectorNormal(&vTmp, &vB);
    OuterProduct12(&vD, &vB, &vTmp);
    VectorNormal(&vTmp, &vC);
    OuterProduct12(&vB, &vC, &vTmp);
    VectorNormal(&vTmp, &vD);
    pMatrix->m[0][0] = vC.vx;
    pMatrix->m[0][1] = vC.vy;
    pMatrix->m[0][2] = vC.vz;
    pMatrix->m[1][0] = vD.vx;
    pMatrix->m[1][1] = vD.vy;
    pMatrix->m[1][2] = vD.vz;
    pMatrix->m[2][0] = vB.vx;
    pMatrix->m[2][1] = vB.vy;
    pMatrix->m[2][2] = vB.vz;
    PushMatrix();
    ApplyMatrix(pMatrix, pA, &vTmp);
    pMatrix->t[0] = -vTmp.vx;
    pMatrix->t[1] = -vTmp.vy;
    pMatrix->t[2] = -vTmp.vz;
    PopMatrix();
}
// Rebuilds the battle view matrix from the three slot vectors, nudges its translation by the
// draw scale, then hands it to the slot draw with the render state's depth and prim index.
//
// Two spellings here are load-bearing. The render state is reached in two steps
// (u8 base, then base + BATTLE_RENDER_STATE_OFFSET) because one expression folds 0x8000 into
// the symbol's la addend (220 bytes, 55 insns), and the two state words are read inline in the
// call rather than through locals: with locals, the work base and the 0x8000 constant swap
// registers against retail (89.98), while the call's own argument expansion gives retail's
// base->$v1 / constant->$v0 and its load placement.
void BattleDrawSlotVectors(void) {
    s32 *pViewTrans;
    u8 *pStateBase;
    BattleDrawState *pState;

    BattleBuildMatrixFromThreeVectors(&g_BattleViewMatrix, &g_BattleSlotVectors, &g_BattleSlotVectorsB,
                                      &D_800C3730);
    // retail reaches the matrix translation from a base 0x20 below the matrix (that addend is
    // retail's own; the plain g_BattleViewMatrix.t[i] spelling is 224 bytes, one insn short)
    pViewTrans = (s32 *)((u8 *)&g_BattleViewMatrix - 0x20);
    pViewTrans[0xD] += g_BattleDrawScaleX.vx;
    pViewTrans[0xE] += g_BattleDrawScaleX.vy;
    pViewTrans[0xF] += g_BattleDrawScaleX.vz;
    if (g_BattleSlotDrawSuppressed == 0) {
        pStateBase = g_BattleStateWork;
        pState = (BattleDrawState *)(pStateBase + BATTLE_RENDER_STATE_OFFSET);
        func_800A4654(&g_BattleViewMatrix, NULL, NULL, pState->unkC54, pState->unkC84,
                      &g_BattleSlotVectors, &g_BattleSlotVectorsB, 0x1000);
    }
}




// The animation-task tick's state half: the switch fills the two group positions for
// the current state, the depth-cued block nudges the slot vectors along the gap, and the
// tail derives the frame's rotation and distance from that gap. Three things here are
// load-bearing rather than stylistic: `case 0: break;` because that case count is what
// makes cc1 emit retail's beq/slti chain instead of a pivot-2 tree, the IVEC3 word reads
// because gcc's store-high-part peephole turns `sh (sra (lw p) 16)` into retail's
// `lh 2/6/A`, and `gap[0] | gap[2] | gap[1]` because retail's OR tree tests
// the horizontal pair before y.
//
// Stack layout: retail's frame puts the case-3 SVECTOR pair AND the depth-cue vector in
// the same slot at 0x10, which is what block scoping both of them here does - this cc1
// shares a slot only between sibling blocks, and function-scope locals take the low
// slots first. The tail's VECTORs therefore sit in their own block behind two dead ones:
// retail's frame has 16-byte holes at 0x20, 0x30 and 0x50, and a declared-but-unused
// local of that size is the only thing that reproduces them.
void BattleUpdateAnimFrame(void) {
    IVEC3 *pSource;
    s16 *pStates;
    s32 horizLen;

    switch (g_BattleAnimState) {
    case 0:
        break;
    case 1:
        func_800BC460(g_BattleAnimStateId);
        break;
    case 2:
        g_BattleAnimGroupStates[0] = g_BattleAnimPositionGroupA.x >> 16;
        g_BattleAnimGroupStates[1] = g_BattleAnimPositionGroupA.y >> 16;
        g_BattleAnimGroupStates[2] = g_BattleAnimPositionGroupA.z >> 16;
        g_BattleAnimGroupStates[4] = g_BattleAnimPositionGroupB.x >> 16;
        pStates = g_BattleAnimGroupStates + 4;
        pStates[1] = g_BattleAnimPositionGroupB.y >> 16;
        pStates[2] = g_BattleAnimPositionGroupB.z >> 16;
        break;
    case 3:
        {
            SVECTOR vecA;
            SVECTOR vecB;

            pSource = g_BattleAnimSweepPos;
            vecA.vx = pSource->x >> 16;
            vecB.vx = vecA.vx;
            vecA.vy = pSource->y >> 16;
            vecA.vz = pSource->z >> 16;
            // the angle sweeps the second vector off the first along the y/z plane
            vecB.vz = vecA.vz - rsin(g_BattleAnimSweepAngle) * g_BattleAnimSweepRadius / 4096;
            vecB.vy = vecA.vy - rcos(g_BattleAnimSweepAngle) * g_BattleAnimSweepRadius / 4096;
            g_BattleAnimFrame.groupA = vecB;
            g_BattleAnimFrame.groupB = vecA;
        }
        break;
    }

    if (g_BattleAnimStateFlags == 1) {
        s32 gap[3];

        // the depth cue value scales the gap, so a small gap does not move the slot
        gte_lddp(g_BattleGteDepthCueValue);
        gap[0] = g_BattleAnimFrame.groupA.vx - g_BattleSlotVectors.vx;
        gap[1] = g_BattleAnimFrame.groupA.vy - g_BattleSlotVectors.vy;
        gap[2] = g_BattleAnimFrame.groupA.vz - g_BattleSlotVectors.vz;
        gte_ldlvl(gap);
        gte_gpf12();
        gte_stlvl(gap);
        if ((gap[0] | gap[2] | gap[1]) != 0) {
            g_BattleSlotVectors.vx += gap[0];
            g_BattleSlotVectors.vy += gap[1];
            g_BattleSlotVectors.vz += gap[2];
        } else {
            // the group pointer is what keeps retail's second and third field reads on
            // the subobject address rather than on the frame's base register
            SVECTOR *pGroupA;

            pGroupA = &g_BattleAnimFrame.groupA;
            g_BattleSlotVectors.vx = pGroupA->vx;
            g_BattleSlotVectors.vy = pGroupA->vy;
            g_BattleSlotVectors.vz = pGroupA->vz;
        }
        gap[0] = g_BattleAnimFrame.groupB.vx - g_BattleSlotVectorsB.vx;
        gap[1] = g_BattleAnimFrame.groupB.vy - g_BattleSlotVectorsB.vy;
        gap[2] = g_BattleAnimFrame.groupB.vz - g_BattleSlotVectorsB.vz;
        gte_ldlvl(gap);
        gte_gpf12();
        gte_stlvl(gap);
        if ((gap[0] | gap[2] | gap[1]) != 0) {
            g_BattleSlotVectorsB.vx += gap[0];
            g_BattleSlotVectorsB.vy += gap[1];
            g_BattleSlotVectorsB.vz += gap[2];
        } else {
            SVECTOR *pGroupB;

            pGroupB = &g_BattleAnimFrame.groupB;
            g_BattleSlotVectorsB.vx = pGroupB->vx;
            g_BattleSlotVectorsB.vy = pGroupB->vy;
            g_BattleSlotVectorsB.vz = pGroupB->vz;
        }
    }

    {
        // the three dead VECTORs are retail's frame holes (see above)
        VECTOR spareA;
        VECTOR spareB;
        VECTOR delta;
        VECTOR spareC;
        VECTOR square;

        // the frame's rotation and distance are built from the slot vectors' gap
        delta.vx = g_BattleSlotVectorsB.vx - g_BattleSlotVectors.vx;
        delta.vy = g_BattleSlotVectorsB.vy - g_BattleSlotVectors.vy;
        delta.vz = g_BattleSlotVectorsB.vz - g_BattleSlotVectors.vz;
        Square0(&delta, &square);
        horizLen = SquareRoot0(square.vx + square.vz);
        g_BattleAnimFrame.distance = SquareRoot0(square.vx + square.vy + square.vz);
        g_BattleAnimFrame.rotation.y = -ratan2(delta.vz, delta.vx);
        g_BattleAnimFrame.rotation.x = -ratan2(delta.vy, horizLen);
        g_BattleAnimFrame.rotation.z = 0;
    }
}

void BattleFreeAnimTask(AnimTask *pTask) {
    SpriteData *pSprite;

    pSprite = pTask->task1.unk4;
    if ((pSprite->field_0x40 >> 13 & 0xF) == 0xA) {
        if (g_BattleAnimOwnerTaskGroupA == pTask) {
            g_BattleAnimOwnerTaskGroupA = NULL;
            if (g_BattleAnimCommandsSuppressed == 0) {
                g_BattleAnimGroupStates[0] = g_BattleAnimSavedGroupStates[0];
                g_BattleAnimGroupStates[1] = g_BattleAnimSavedGroupStates[1];
                g_BattleAnimGroupStates[2] = g_BattleAnimSavedGroupStates[2];
            }
        }
    } else if (g_BattleAnimOwnerTaskGroupB == pTask) {
        g_BattleAnimOwnerTaskGroupB = NULL;
        if (g_BattleAnimCommandsSuppressed == 0) {
            g_BattleAnimGroupStatesB[0] = g_BattleAnimSavedGroupStatesB[0];
            g_BattleAnimGroupStatesB[1] = g_BattleAnimSavedGroupStatesB[1];
            g_BattleAnimGroupStatesB[2] = g_BattleAnimSavedGroupStatesB[2];
        }
    }
    if (((u32)pSprite->flags_0xAC.flags >> 5) & 1) {
        WorkListsRemoveEntriesForData(pTask);
    }
    TimerWorkListRemoveTask(pTask);
    WorkListRemoveTask(&pTask->task2);
    HeapFree(pTask);
    g_BattleActiveAnimTaskCount--;
    if (g_BattleActiveAnimTaskCount == 0) {
        BattleSetAnimState(g_BattlePendingAnimState);
    }
}
void BattleAnimTaskTick(AnimTask *pTask) {
    SpriteData *pSprite;

    pSprite = pTask->task1.unk4;
    AnimScriptTick(pSprite);
    SpriteApplyMovementStep(pSprite);
    if ((pSprite->field_0x40 >> 13 & 0xF) == 0xA) {
        g_BattleAnimPositionGroupA.x = pSprite->position.x;
        g_BattleAnimPositionGroupA.y = pSprite->position.y;
        g_BattleAnimPositionGroupA.z = pSprite->position.z;
    } else {
        g_BattleAnimPositionGroupB.x = pSprite->position.x;
        g_BattleAnimPositionGroupB.y = pSprite->position.y;
        g_BattleAnimPositionGroupB.z = pSprite->position.z;
    }
    if (pSprite->pSpriteBytecode == NULL) {
        pTask->task1.onFreeCallback(pTask);
        return;
    }
    if ((((u32)pSprite->flags_0xAC.flags >> 6) & 1) == 0) {
        return;
    }
    AnimScriptTick(pSprite);
    SpriteApplyMovementStep(pSprite);
    if ((pSprite->field_0x40 >> 13 & 0xF) == 0xA) {
        g_BattleAnimPositionGroupA.x = pSprite->position.x;
        g_BattleAnimPositionGroupA.y = pSprite->position.y;
        g_BattleAnimPositionGroupA.z = pSprite->position.z;
    } else {
        g_BattleAnimPositionGroupB.x = pSprite->position.x;
        g_BattleAnimPositionGroupB.y = pSprite->position.y;
        g_BattleAnimPositionGroupB.z = pSprite->position.z;
    }
    if (pSprite->pSpriteBytecode == NULL) {
        pTask->task1.onFreeCallback(pTask);
    }
}
void BattleInitAnimTask(AnimTask *pTask) {
    SpriteData *pSprite;
    AnimTask *pOwner;

    pSprite = &pTask->spriteData;
    if ((pSprite->field_0x40 >> 13 & 0xF) == 0xA) {
        pOwner = g_BattleAnimOwnerTaskGroupA;
        if (pOwner != NULL) {
            if ((u16)pOwner->spriteData.curSpriteFrame != 1 && (u16)pSprite->curSpriteFrame == 1) {
                pOwner->task1.onFreeCallback(pOwner);
                g_BattleAnimOwnerTaskGroupA = pTask;
            } else {
                pSprite->animScriptWaitTimer = 0;
                pSprite->pSpriteBytecode = NULL;
            }
        } else {
            g_BattleAnimOwnerTaskGroupA = pTask;
            g_BattleAnimSavedGroupStates[0] = g_BattleAnimGroupStates[0];
            g_BattleAnimSavedGroupStates[1] = g_BattleAnimGroupStates[1];
            g_BattleAnimSavedGroupStates[2] = g_BattleAnimGroupStates[2];
        }
    } else {
        pOwner = g_BattleAnimOwnerTaskGroupB;
        if (pOwner != NULL) {
            if ((u16)pOwner->spriteData.curSpriteFrame != 1 && (u16)pSprite->curSpriteFrame == 1) {
                pOwner->task1.onFreeCallback(pOwner);
                g_BattleAnimOwnerTaskGroupB = pTask;
            } else {
                pSprite->animScriptWaitTimer = 0;
                pSprite->pSpriteBytecode = NULL;
            }
        } else {
            g_BattleAnimOwnerTaskGroupB = pTask;
            g_BattleAnimSavedGroupStatesB[0] = g_BattleAnimGroupStatesB[0];
            g_BattleAnimSavedGroupStatesB[1] = g_BattleAnimGroupStatesB[1];
            g_BattleAnimSavedGroupStatesB[2] = g_BattleAnimGroupStatesB[2];
        }
    }
    g_BattleActiveAnimTaskCount++;
    if (((u32)pSprite->flags_0xAC.flags >> 2) & 1) {
        pSprite->direction = 0x800;
    } else {
        pSprite->direction = 0;
    }
    WorkListTaskSetOnFreeCallback(pTask, BattleFreeAnimTask);
    TimerWorkListSetTaskCallback(pTask, BattleAnimTaskTick);
    BattleSetAnimState(2);
}
// case 4 before case 2: this gcc emits switch bodies in source order.

void BattleSetAnimState(s32 state) {
    s16 *pGroupBStates;

    g_BattleAnimState = state;
    g_BattleAnimStateFlags = 1;
    switch (state) {
    case 4:
        g_BattleAnimStateFlags = 5;
        break;
    case 2:
        g_BattleAnimPositionGroupA.x = g_BattleAnimGroupStates[0] << 16;
        g_BattleAnimPositionGroupA.y = g_BattleAnimGroupStates[1] << 16;
        g_BattleAnimPositionGroupA.z = g_BattleAnimGroupStates[2] << 16;
        // the original walks a pointer for the second group: retail adds 8 to the
        // table base and reads the following angles off the new address
        pGroupBStates = g_BattleAnimGroupStates + 4;
        g_BattleAnimPositionGroupB.x = pGroupBStates[0] << 16;
        g_BattleAnimPositionGroupB.y = pGroupBStates[1] << 16;
        g_BattleAnimPositionGroupB.z = pGroupBStates[2] << 16;
        break;
    default:
        if (g_BattleAnimOwnerTaskGroupA != NULL) {
            g_BattleAnimOwnerTaskGroupA->task1.onFreeCallback(g_BattleAnimOwnerTaskGroupA);
            g_BattleAnimOwnerTaskGroupA = NULL;
        }
        if (g_BattleAnimOwnerTaskGroupB != NULL) {
            g_BattleAnimOwnerTaskGroupB->task1.onFreeCallback(g_BattleAnimOwnerTaskGroupB);
            g_BattleAnimOwnerTaskGroupB = NULL;
        }
        break;
    }
}

void BattleSetAnimTaskDoneState(s32 value) {
    g_BattlePendingAnimState = value;
}
void BattleBeginAnimTask(u8 *pEntry) {
    if (g_BattleAnimCommandsSuppressed == 0) {
        BattleSetAnimState(1);
        func_800BC460((s32)pEntry);
    }
    D_80059454 = D_800C3CDC;
}
void BattleSetAnimTaskShort(s16 value) {
    D_800C3740 = value;
}
// PARK 87.66% - 1604 bytes and 401 instructions, BOTH IDENTICAL TO RETAIL (this round took it from 78.89 / 416 insns). Frame and every slot already matched; what is left is register allocation, a lh-vs-lhu width and store order.
// FIXED THIS ROUND, all measured, do not undo:
// 1. far branch: retail ends with sra (>> 14), NOT / 0x4000 (which emits the bgez/addiu rounding pair), and the scale is built in TWO statements: scale *= 2; then scale = scale * ReadGeomScreen() >> 14. One line both ways moves the sll onto the wrong operand and costs 4 insns.
// 2. the RotTransPers radius: retail's mult operands are already the *4 values, so the source needs s32 dx/dy: dx = sxy.vx * 4; dy = sxy.vy * 4; sxy.vx = dx; sxy.vy = dy; radius = dx * dx + dy * dy. Writing sxy.vx *= 4 and then radius = sxy.vx * sxy.vx makes gcc materialise an extra sll 16 / sra 16 pair per component (14 insns over the two arms).
// 3. the three slot-walk pointer pairs must be SEPARATE variables. gcc gives one register per variable and retail has a0/a1 in loop 1, t0/a3 in loop 2, s3/s4 in loop 3 (loop 3 is the only one with calls, hence the callee-saved pair). With one shared pRow/pSlotWork pair the whole function allocates into s-regs and drops to 84.17. Loop 1 and loop 2 may share (measured identical); loop 3 must not.
// 4. there is NO pWork local: retail re-forms lui/addiu g_BattleStateWork in each loop region, so write (BattleSlotWorkRow *)g_BattleStateWork directly. A pWork copy costs a callee-saved register and spills actorMask (+4 bytes). With fixes 3+4 together: 86.26 -> 87.66.
// 5. the far branch's ApplyMatrix output is nearScreen (0xA0 in retail), and farScreen stays declared but dead - its slot is still allocated, which is why the frame is unchanged.
// RESIDUAL, in size order: (a) global register permutation - retail keeps actorMask in s3 and pSprite in s0 (30 refs), this body uses s1/s2 and 21; (b) the three vertex stores are lh in retail and lhu here: retail promotes through an int, so try s32 locals or a wider assignment; (c) arms: retail sh's the *4 value in the beqz delay slot and interleaves the mults differently - pure scheduling, -fschedule-insns is on in this unit; (d) the tail (g_BattleAnimGroupStates stores) is ordered differently; (e) the 0x8C8C reach is ori t0,0x8C8C + addu in retail versus li 0x8000 + lw 0xC8C here, same insn count, not steerable.
// Preset confirmed right (2.6.0 74.63, -O3 57.54, -G8 does not compile).
// ROUND 633 RE-MEASURE: un-parked and diffed again - 87.66% / 1604 bytes / 401 instructions, so the note's number and both counts are CURRENT (not stale, not from another preset). Three more facts from this round, do not re-derive:
// 6. giving loop 1 its OWN row/work pair (pRowA/pSlotWorkA, so all three loops have distinct pairs) is WORSE: 87.64% / 1604 / 401 with 247 differing lines against 245. Loop 1 and loop 2 sharing one pair is correct, as item 3 says.
// 7. residual (b) is located in the .s: retail's loop-3 body is 'lh v0,0x2(s0)' / 'lh v0,0x6(s0)' / 'lh v0,0xA(s0)' - SIGNED s16 reads of position.xWhole/yWhole/zWhole, stored straight to the vertex - while this body emits lhu. The lever is levers.md 's32-intermediate-forces-lh-where-the-store-narrows-to-lhu' (one s32 staging local per component), but that lever measured -1.0% on its own case because the three values then stay live together, so expect it to move the hand-out and judge by bytes.
// 8. residual (e) confirmed against the .s: retail materialises the slot offset inside the branch delay slot every iteration ('bnez v0,.L800BC8FC' / 'ori v0,zero,0x8C8C'), this body folds it to li 0x8000 + a 0xC8C load offset. Same instruction count; no spelling found for the ori form.
// PARK 87.80% - 1604 bytes and 401 instructions, BOTH IDENTICAL TO RETAIL (up from 87.66 / 245 differing lines on the stored body). R646 improvements, all measured, do not undo:
// 1. THE SPRITE POINTER MUST BE ONE VARIABLE FOR ALL THREE LOOPS. Retail keeps it in s0 in loops 1, 2 AND 3 (loop 1 'lw s0,0(v0)'), which only happens if one pseudo spans the whole function and therefore crosses loop 3's RotTransPers calls. The stored body had two variables (SpriteData *pSprite for loops 1-2, BattleActorSprite *pActorSprite for loop 3); merging them into one 'BattleActorSprite *pSprite' put it in s0 and took 87.66 -> 87.79 (245 -> 229 differing lines) with the byte/insn count unchanged. Because that one variable must serve both views, loops 1-2 read the whole 16.16 word as '*(s32 *)&pSprite->position.xFrac' (retail: 'lw v0,0(s0); sra v0,v0,1') and loop 3 reads 'pSprite->position.xWhole' (retail: 'lh v0,0x2(s0)'). Filed as a lever: a-sprite-pointer-used-by-several-passes-must-be-one-variable.
// 2. THE 0x8C8C REACH NEEDS ITS OWN STATEMENT (levers.md a-pointer-offset-over-16-bits-must-be-its-own-statement-to-stay-whole). One shared 'u8 *pSpriteReach' reassigned in each of the three loops: 'pSpriteReach = pSlotWork + 0x8C8C; pSprite = *(BattleActorSprite **)pSpriteReach;' gives retail's 'ori sN,zero,0x8C8C / addu / lw s0,0(v0)' where the inline form split into 'li 0x8000 / addu / lw s0,3212(v0)'. 87.79 -> 87.80.
// MEASURED AND REJECTED THIS ROUND: s32 staging locals wholeX/wholeY/wholeZ for loop 3's three 'lh' reads (levers.md s32-intermediate-forces-lh-where-the-store-narrows-to-lhu) - 86.80% at 1600 bytes / 400 insns, one instruction LOST, so do not retry it; the lh-vs-lhu residual (retail 'lh v0,0x2(s0)' vs this body's 'lhu') stays open but that lever is not the way and it is the only place a local was needed for it.
// RESIDUAL NOW: a pure four-register permutation of loop 1's preheader, no shape difference left in it. Retail pRow=a0 / pSlotWork=a1 / const 0x8C8C=t0 / const 11=a3; this body pRow=t0 / pSlotWork=t1 / const 0x8C8C=a1 / const 11=a0 (identical instruction sequence otherwise, including 'lw s0,0(v0)'). All five s-registers already agree (s0 sprite, s1 bit, s2 i, s3 actorMask, count=a2), so only the call-clobbered picks differ: global_alloc hands retail's a0/a1 to the two POINTERS and this body's to the two CONSTANTS - i.e. the pointers' priority is too low here, which is a live-length question (whether loops 1 and 2 share pRow/pSlotWork), not a source-order one; item 6 below and note item 3/6 (loop 1 and loop 2 sharing one pair is the best measured) already fix that. Everything else still open from the older note: the lh/lhu trio above, loop 3's preheader building 'addiu s3,s4,8' + 'lbu -1(s3)' where retail has 'addiu s3,v0,lo' + 'move s4,s3' + 'lbu 0x7(s3)', and the tail's g_BattleAnimGroupStates store order.
// Older measured facts still valid: far branch is 'sra >> 14' not '/ 0x4000' and builds the scale in two statements (one line costs 4 insns); the RotTransPers radius keeps dx=sxy.vx*4 / dy=sxy.vy*4 as s32 locals; the three slot-walk pointer pairs are separate variables (loop 3 must not share with loops 1-2, but loops 1 and 2 may); there is NO pWork local - g_BattleStateWork is re-formed per loop; farScreen is declared and dead on purpose (its slot keeps the frame identical); preset confirmed right (2.6.0 74.63, -O3 57.54, -G8 does not compile).
// 
// PARK 87.82% - 1604 bytes / 401 insns, BOTH IDENTICAL TO RETAIL (R671: up from 87.80, 219 -> 217 differing lines, same size). R671 NEW MEASURED FIX - KEEP IT: arm 2's second project is 'vertex.vy -= pSprite->height;' (compound), NOT 'vertex.vy = pSprite->position.yWhole - pSprite->height;'. Retail re-reads the STORED vertex.vy from the stack ('lhu v0,98(sp)') before subtracting the volatile height; the one-expression spelling rematerialises the sprite read ('lhu v0,6(s0)') instead. 87.80 -> 87.82.
// R671 MEASURED AND REJECTED: 'sxy.vx *= 4; sxy.vy *= 4; radius = sxy.vx * sxy.vx + sxy.vy * sxy.vy;' in both arms = 84.68% / 1652 bytes / 413 insns (12 insns over retail), so the dx/dy local spelling (item 2 of the previous note) stands; the masked-vs-unmasked difference it leaves (retail's mult operand is (s16)(x*4) = 'sll 18/sra 16', this body's is sign_extend16(x)*4 = 'sll 16/sra 14', and retail's *4 SH store uses the unmasked value while this body stores the masked one, which is why retail's vy*4 store fits the beqz delay slot and this body leaves a nop) has no source spelling found: an s16 dx/dy would make the store masked too, and the 4-value shape (s32 for the store + (s16) for the mult) is what retail's registers show but gcc 2.7.2-cdk only produces it via the store-then-reload spelling that costs 12 insns.
// REMAINING RESIDUAL is allocation only: every instruction count, byte, frame and call is retail's; loop 1's preheader is a four-register permutation (retail pRow=a0/pSlotWork=a1/const 0x8C8C=t0/const 11=a3, this body t0/t1/a1/a0 - identical sequence), loop 3's preheader builds 'addiu s3,s4,8' where retail keeps s3=row and s4=row copy, and the tail's g_BattleAnimGroupStates stores permute a1/a2.
// PARK 88.69% - 1604 bytes / 401 insns, BOTH IDENTICAL TO RETAIL (R683: up from 87.82, 217 -> 215 differing lines, same size).
// R683 NEW MEASURED FIX - KEEP IT: the THREE loop-init statements must be PLAIN statements before the for, not the for-init list, and in retail's chain order i, spriteCount, bit. Writing 'i = 0; spriteCount = 0; bit = actorMask;' as statements (with 'for (; i != BATTLE_ACTOR_SLOT_COUNT; i++, bit >>= 1)') reproduces retail's preheader copy chain 'move s2,s5' then 'move a2,s2' and puts the three inits BEFORE the g_BattleAnimStateId store, as retail has them: 215 differing lines. Two cheaper variants measured on the way: spriteCount inside the for-init list ('for (i = 0, spriteCount = 0, bit = actorMask; ...)', pointers assigned before it) gives the same copy chain but leaves the inits after the pointer givs, 87.85%; the stored body (spriteCount = 0; as its own statement in the entry block) is 87.82 with the chain mirrored ('move a2,s5' then 'move s2,a2').
// REMAINING RESIDUAL, unchanged: (a) loop 1's preheader hand-out - retail addiu a0 = pRow / move a1 = pSlotWork / li t0,0x8c8c / li a3,11, this body t0 / t1 / a1 / a0, identical sequence; (b) the loop invariant constants 0x8C8C and 11 are emitted before the store in retail and after the pointer givs here (sched1); (c) the lh-vs-lhu trio (retail lh 2/6/A(s0) against lhu, its s32-staging lever measured 86.80 / 400 insns) and the radius mult shape ((s16)(x*4) sll 18/sra 16 against sign_extend16(x)*4 sll 16/sra 14); (d) loop 3's preheader 'addiu s3,s4,8' / 'lbu -1(s3)' against retail's 'addiu s3,v0,lo' / 'move s4,s3' / 'lbu 7(s3)'; (e) the tail writes groupA to the stack and RELOADS it for the g_BattleAnimGroupStates stores (lhu 32/34/36(sp)) where retail keeps the three sums in a1/v1/a0 from the arm into the tail - not yet spelled, one candidate left: the three sums in s16 locals assigned per arm and read by both the groupA fields and the state stores.
// Older measured facts still valid: far branch is 'sra >> 14' not '/ 0x4000' and builds the scale in two statements (one line costs 4 insns); the RotTransPers radius keeps dx=sxy.vx*4 / dy=sxy.vy*4 as s32 locals; the three slot-walk pointer pairs are separate variables (loop 3 must not share with loops 1-2, but loops 1 and 2 may); there is NO pWork local - g_BattleStateWork is re-formed per loop; farScreen is declared and dead on purpose (its slot keeps the frame identical); preset confirmed right (2.6.0 74.63, -O3 57.54, -G8 does not compile); arm 2's second project is 'vertex.vy -= pSprite->height;' (compound) not one expression.
// PARK 90.96% - 1604 bytes / 401 insns, BOTH IDENTICAL TO RETAIL (R692: up from 88.69, 227 differing lines, same size). NEW MEASURED FIX - KEEP IT: the two far/near arm tails now carry the sums in THREE s16 LOCALS (sumX/sumY/sumZ) declared beside minZ, assigned in each arm, and written to BOTH the groupA fields and the g_BattleAnimGroupStates stores from those locals. That let gcc cross-jump the whole arm tail: the near arm now ends 'j' into ONE shared subu/addu/subu block (retail's .L800BCA20) instead of duplicating the arithmetic, and the g[0] store reads a register instead of reloading the struct (88.69 -> 90.96). The dead 'groupA = total' stores retail has ARE reachable but cost the frame: writing groupA/groupB = total as six field stores ABOVE the sums is 91.69% at 1616 bytes / 404 insns (three insns over retail, so it can never link - total is then loaded twice, once for the sums and again for the group stores), so the three-instruction tail block is the one to keep. Rejected this round: s16 dx/dy in the RotTransPers radius (85.52% / 1652 bytes / 413 insns - the s16 product then needs its own sll 16/sra 16 per component, 12 insns, exactly what item 2 of the older note warned about).
// RESIDUAL after R692, in size order: (a) the loop-1/loop-2 preheader and guard register permutation (a0/a1/t0/a3 against t0/t1/a1/a0 - identical instruction sequences, allocation only); (b) the lh-vs-lhu trio (retail lh 2/6/A(s0)' against lhu - the s32-staging lever measured 86.80 and the field is already s16, so a plain (s16) cast changes nothing); (c) the radius mult shape ((s16)(x*4) sll 18/sra 16 against sign_extend16(x)*4 sll 16/sra 14) with the s16 spelling now measured worse; (d) loop 3's preheader (this body bases the row pointer at +8, retail at +0: 'addiu s3,s4,8' / 'lbu -1(s3)' / 'lbu 0(s3)' against retail's 'addiu s3,v0,lo' / 'move s4,s3' / 'lbu 7(s3)' / 'lbu 8(s3)'); (e) the tail still reloads total for the groupB stores where retail reuses the sum loads' registers, and retail's g[0] store is symbol-relative ('sh a1,0(v0)' off a hoisted %hi) where this body forms the address first.
// PARK 91.40% - 1604 bytes / 401 insns, BOTH IDENTICAL TO RETAIL (R702 lane: up from 90.96, 227 -> 221 differing lines, same size).
// R702 NEW MEASURED FIX - KEEP IT: loop 3's three vertex reads are THROUGH THE WORD, not the halfword field: 'vertex.vx = *(s32 *)&pSprite->position.xFrac >> 16;' (likewise yFrac/zFrac). cc1 folds that to retail's 'lh v0,2(s0)' / 'lh v0,6(s0)' / 'lh v0,A(s0)'; the BattleFixed16Vector.xWhole halfword read emits 'lhu' and no cast fixes it. This is levers.md e-narrow-load-vs-shift-then-narrow, filed from battle/misc35 - now confirmed a second time. Residual (b) of the R692 note is CLOSED.
// R702 MEASURED AND REJECTED: (1) s16 dx/dy in the RotTransPers radius = 88.27% / 1652 bytes / 413 insns, confirms the older rejection; (2) 'pRowC = (BattleSlotWorkRow *)pSlotWorkC;' and (3) swapping the pSlotWorkC/pRowC assignment order are BYTE-IDENTICAL to the stored body (91.40 / 1604 / 401 / 221 lines), so loop 3's 'addiu s3,s4,8' + 'lbu -1(s3)' base choice is giv rewriting, not source order.
// RESIDUAL NOW, in size order: (a) the loop-1/loop-2 preheader register permutation (retail pRow=a0 / pSlotWork=a1 / 0x8C8C=t0 / 11=a3 against this body's t0/t1/a1/a0, identical instruction sequence, allocation only - the two constants outrank the two pointers here and outrank nothing in retail); (c) the radius mult shape ((s16)(x*4) via sll 18/sra 16 against sign_extend16(x)*4 via sll 16/sra 14) with the s16 spelling now measured worse for the third time; (d) loop 3's +8 row base in the preheader; (e) the tail: retail's shared block is 20 insns off six loads and carries retail's six DEAD groupA/groupB=total stores plus its g[4..6] stores on the same a2/a3/t0, while this body has no dead stores and reloads total three times for groupB - adding the dead stores costs 3 insns (1616/404, measured last round), so the tail cannot be closed without also removing the reloads, and groupA/groupB's addresses are taken (BattleBuildMatrixFromThreeVectors / ApplyMatrix) so gcc may not disambiguate them from total's stack slot.
// Older measured facts still valid: far branch is 'sra >> 14' not '/ 0x4000' and builds the scale in two statements; dx=sxy.vx*4 / dy=sxy.vy*4 stay s32 locals; the three slot-walk pointer pairs are separate variables; there is NO pWork local; farScreen is declared and dead on purpose; the three sum locals (sumX/sumY/sumZ, s16) are what makes gcc cross-jump the two arm tails into retail's .L800BCA20 block; arm 2's second project is 'vertex.vy -= pSprite->height;' (compound); preset confirmed right (2.6.0 74.63, -O3 57.54, -G8 does not compile).
// PARK 91.40% - 1604 bytes / 401 insns, BOTH IDENTICAL TO RETAIL (R717 re-measured the R702 body: un-parked, whole diff read, no drift - 221 differing lines). R717 NEW MEASURED AND REJECTED: moving the tail's groupA assignment INTO each arm as a real compound assignment ('groupA.vx = (u16)total.vx; ... groupA.vx -= (u16)((VECTOR *)&vertex)->vx;' in both arms, sums read back from the groupA fields) is 88.85% / 1636 bytes / 409 insns - gcc's dead-store elimination DELETES retail's six dead groupA/groupB=total stores when the overwrite sits in the same arm block, the arm tails then stop cross-jumping and the body grows 8 insns. So retail's dead stores cannot be produced by putting the overwrite in the arm: they survive in the first (matched) groupA block only because there the overwrite follows a store to a DIFFERENT struct (groupB) in one block. That closes the R692 '6 dead stores cost 3 insns' lead from the other side - both spellings are over retail's instruction count. Residual unchanged from R702: (a) loop-1/loop-2 preheader register permutation (allocation only, lever a-three-way-rotation-is-closed-when-the-loser-needs-a-floor-log2-step says park on the arithmetic); (c) radius mult shape; (d) loop 3's +8 row base; (e) the tail's shared block and reloads.
// PARK 91.40% - 1604 bytes / 401 insns, BOTH IDENTICAL TO RETAIL (this lane re-measured the R702 body un-parked: no drift, 221 differing lines, whole diff read). PERMUTER run twice on this body, 4 min -j 2 each (1282 and 1162 iterations). Run 1 PERMUTER_BETTER base=3792 best=3255: swapping the radius sum to 'radius = dy*dy + dx*dx' in ONE arm gives 92.07% / 1596 bytes / 399 insns - gcc then loads vy first where retail loads vx, reuses the scaled mult register for the sxy stores and DROPS retail's two sll-2 store derivations, so the body is 2 insns SHORT and can never link; rejected on the byte-count rule. Arm-1-only and arm-2-only swaps are BYTE-IDENTICAL (92.07 / 399 both) because the two project blocks cross-jump into one path. Run 2 from that 399-insn body: PERMUTER_BETTER 3255 to 3050, but the edit (far-arm sumX split into two statements) compiles to the same 399 insns / 243 lines / 92.06% - permuter cost moved, objdiff did not. Also measured and rejected this lane: explicit casts on each square with compound stores is 88.27% / 1652 bytes / 413 insns, the extra sll/sra pair per component that lever div-an-s32-temp-for-the-scaled-value-before-the-squares warns about. NEW FACT for residual (c): the two insns the swap body loses are exactly retail's separate sll-2 raw-store derivations, so closing (c) and keeping 401 insns are one problem: retail needs the mult operand and the stored value to be DISTINCT RTL values (extended vs raw), and every spelling measured so far either merges them (399) or doubles them (413). Residual unchanged: (a) loop-1 and loop-2 preheader register permutation (allocation only), (c) radius mult shape, (d) loop 3 plus-8 row base, (e) tail shared block and reloads.
// R746 RE-MEASURED (un-parked, whole diff read): 91.40% / 1604 bytes / 401 insns, 221 differing lines - no drift from the R717 note, and no permuter run (the brief allows one only at 99%+ and two have already been spent here). R746 NEW MEASURED DEAD: spelling loop 3's second row test as '((u8 *)pRowC)[8] != 0' instead of 'pRowC->unk8 != 0' is BYTE-IDENTICAL to this body (91.40 / 1604 / 401 / 221 lines), so residual (d)'s 'addiu s3,s4,8' + 'lbu -1(s3)' base choice is giv rewriting and not reachable from the field's spelling either - do not retry it as a cast. Reading the retail stream for residual (a): retail emits 'ori t0,zero,0x8C8C' / 'addiu a3,zero,0xB' in loop 1's preheader (line 23-24 of the .s) but REMATERIALISES both in loop 2 ('ori t6'/'addiu t5') and loop 3 ('ori v0' at 0x800BC7B8, 'addiu v0,0xB' at 0x800BC90C), so no spelling that shares the 0x8C8C or the 11 across the three loops is available: sharing either one would DELETE two hoists per constant and put the body under retail's 401. The loop-1 hand-out therefore cannot be moved on the live-range axis (all four values live exactly the loop), and the permutation is allocation-only - park on it.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc31", func_800BC460);
#else
void func_800BC460(u32 actorMask) {
    VECTOR total;
    SVECTOR groupA;
    SVECTOR groupB;
    MATRIX frameMatrix;
    VECTOR projected;
    SVECTOR vertex;
    SVECTOR sxy;
    SVECTOR zeroVec;
    long gteOut[2];
    MATRIX nearMatrix;
    VECTOR nearScreen;
    SVECTOR nearVec;
    MATRIX farMatrix;
    VECTOR farScreen;
    SVECTOR farVec;
    u8 *pSlotWork;
    u8 *pSpriteReach;
    BattleSlotWorkRow *pRow;
    BattleActorSprite *pSprite;
    s16 *pGroupStates;
    s32 i;
    u16 bit;
    s32 spriteCount;
    s32 maxX;
    s32 minX;
    s32 maxY;
    s32 minY;
    s32 maxZ;
    s32 minZ;
    s16 sumX;
    s16 sumY;
    s16 sumZ;
    s32 distance;
    s32 radius;
    s32 scale;
    s32 dx;
    s32 dy;
    BattleSlotWorkRow *pRowC;
    u8 *pSlotWorkC;

    memset(&total, 0, sizeof(total));
    distance = 0;
    i = 0;
    spriteCount = 0;
    bit = actorMask;
    g_BattleAnimStateId = actorMask;
    pRow = (BattleSlotWorkRow *)g_BattleStateWork;
    pSlotWork = g_BattleStateWork;
    for (; i != BATTLE_ACTOR_SLOT_COUNT; i++, bit >>= 1) {
        if ((bit & 1) != 0 && pRow->unk7 == 0) {
            pSpriteReach = pSlotWork + 0x8C8C;
            pSprite = *(BattleActorSprite **)pSpriteReach;
            if (pSprite != NULL) {
                spriteCount++;
                total.vx += *(s32 *)&pSprite->position.xFrac >> 1;
                total.vy += *(s32 *)&pSprite->position.yFrac >> 1;
                total.vz += *(s32 *)&pSprite->position.zFrac >> 1;
            }
        }
        pSlotWork += 4;
        pRow++;
    }
    if (spriteCount == 0) {
        return;
    }
    total.vx = total.vx / spriteCount * 2;
    total.vz = total.vz / spriteCount * 2;
    total.vy = total.vy / spriteCount * 2;
    minX = total.vx;
    maxX = total.vx;
    minZ = total.vz;
    maxZ = total.vz;
    minY = total.vy;
    maxY = total.vy;
    pRow = (BattleSlotWorkRow *)g_BattleStateWork;
    pSlotWork = g_BattleStateWork;
    for (i = 0, bit = actorMask; i != BATTLE_ACTOR_SLOT_COUNT; i++, bit >>= 1) {
        if ((bit & 1) != 0 && pRow->unk7 == 0) {
            pSpriteReach = pSlotWork + 0x8C8C;
            pSprite = *(BattleActorSprite **)pSpriteReach;
            if (pSprite != NULL) {
                if (maxX < *(s32 *)&pSprite->position.xFrac) {
                    maxX = *(s32 *)&pSprite->position.xFrac;
                }
                if (*(s32 *)&pSprite->position.xFrac < minX) {
                    minX = *(s32 *)&pSprite->position.xFrac;
                }
                if (maxZ < *(s32 *)&pSprite->position.zFrac) {
                    maxZ = *(s32 *)&pSprite->position.zFrac;
                }
                if (*(s32 *)&pSprite->position.zFrac < minZ) {
                    minZ = *(s32 *)&pSprite->position.zFrac;
                }
                if (maxY < *(s32 *)&pSprite->position.yFrac) {
                    maxY = *(s32 *)&pSprite->position.yFrac;
                }
                if (*(s32 *)&pSprite->position.yFrac < minY) {
                    minY = *(s32 *)&pSprite->position.yFrac;
                }
            }
        }
        pSlotWork += 4;
        pRow++;
    }
    total.vx = (minX + maxX) / 2;
    total.vy = (minY + maxY) / 2;
    total.vz = (minZ + maxZ) / 2;
    total.vx = (minX + maxX) >> 17;
    total.vy = (minY + maxY) >> 17;
    total.vz = (minZ + maxZ) >> 17;
    RotMatrixZYX((SVECTOR *)&D_800C3740, &frameMatrix);
    zeroVec.vx = 0;
    zeroVec.vy = 0;
    zeroVec.vz = ReadGeomScreen() * 8;
    ApplyMatrix(&frameMatrix, &zeroVec, &projected);
    groupA.vx = (u16)total.vx;
    groupA.vy = (u16)total.vy;
    groupA.vz = (u16)total.vz;
    groupB.vx = (u16)total.vx;
    groupB.vy = (u16)total.vy;
    groupB.vz = (u16)total.vz;
    groupA.vx -= (u16)projected.vx;
    groupA.vy += (u16)projected.vy;
    groupA.vz -= (u16)projected.vz;
    BattleBuildMatrixFromThreeVectors(&frameMatrix, &groupA, &groupB, &D_800C3730);
    SetRotMatrix(&frameMatrix);
    SetTransMatrix(&frameMatrix);
    pRowC = (BattleSlotWorkRow *)g_BattleStateWork;
    pSlotWorkC = g_BattleStateWork;
    for (i = 0, bit = actorMask; i != BATTLE_ACTOR_SLOT_COUNT; i++, bit >>= 1) {
        if ((bit & 1) != 0 && pRowC->unk7 == 0) {
            pSpriteReach = pSlotWorkC + 0x8C8C;
            pSprite = *(BattleActorSprite **)pSpriteReach;
            if (pSprite != NULL) {
                vertex.vx = *(s32 *)&pSprite->position.xFrac >> 16;
                vertex.vy = *(s32 *)&pSprite->position.yFrac >> 16;
                vertex.vz = *(s32 *)&pSprite->position.zFrac >> 16;
                RotTransPers(&vertex, (long *)&sxy, &gteOut[0], &gteOut[1]);
                sxy.vx -= 160;
                sxy.vy -= 164;
                dx = sxy.vx * 4;
                dy = sxy.vy * 4;
                sxy.vx = dx;
                sxy.vy = dy;
                radius = dx * dx + dy * dy;
                if (distance < radius) {
                    distance = radius;
                }
                if (pRowC->unk8 != 0 && D_800C3688 == 0) {
                    vertex.vy -= pSprite->height;
                    RotTransPers(&vertex, (long *)&sxy, &gteOut[0], &gteOut[1]);
                    sxy.vx -= 160;
                    sxy.vy -= 164;
                    dx = sxy.vx * 4;
                    dy = sxy.vy * 4;
                    sxy.vx = dx;
                    sxy.vy = dy;
                    radius = dx * dx + dy * dy;
                    if (distance < radius) {
                        distance = radius;
                    }
                }
            }
        }
        pSlotWorkC += 4;
        pRowC++;
    }
    distance = SquareRoot0(distance);
    if (distance < BATTLE_ANIM_RADIUS_MAX) {
        RotMatrixZYX((SVECTOR *)&D_800C3740, &nearMatrix);
        nearVec.vx = 0;
        nearVec.vy = 0;
        nearVec.vz = ReadGeomScreen() * 2;
        *(s32 *)&D_800C3CDC = ReadGeomScreen() * 2;
        ApplyMatrix(&nearMatrix, &nearVec, (VECTOR *)&vertex);
        sumX = (u16)total.vx - (u16)((VECTOR *)&vertex)->vx;
        sumY = (u16)total.vy + (u16)((VECTOR *)&vertex)->vy;
        sumZ = (u16)total.vz - (u16)((VECTOR *)&vertex)->vz;
    } else {
        scale = distance * 0x4000 / BATTLE_ANIM_RADIUS_MAX;
        scale *= 2;
        scale = scale * ReadGeomScreen() >> 14;
        *(s32 *)&D_800C3CDC = scale;
        RotMatrixZYX((SVECTOR *)&D_800C3740, &farMatrix);
        farVec.vx = 0;
        farVec.vy = 0;
        farVec.vz = scale;
        ApplyMatrix(&farMatrix, &farVec, &nearScreen);
        sumX = (u16)total.vx - (u16)nearScreen.vx;
        sumY = (u16)total.vy + (u16)nearScreen.vy;
        sumZ = (u16)total.vz - (u16)nearScreen.vz;
    }
    groupA.vx = sumX;
    groupA.vy = sumY;
    groupA.vz = sumZ;
    groupB.vx = (u16)total.vx;
    groupB.vy = (u16)total.vy;
    groupB.vz = (u16)total.vz;
    pGroupStates = g_BattleAnimGroupStates;
    pGroupStates[0] = sumX;
    g_BattleAnimGroupStates[1] = sumY;
    g_BattleAnimGroupStates[2] = sumZ;
    pGroupStates = g_BattleAnimGroupStates + 4;
    pGroupStates[0] = groupB.vx;
    pGroupStates[1] = groupB.vy;
    pGroupStates[2] = groupB.vz;
}
#endif




















void BattleSetAnimState4(void) {
    if (g_BattleAnimCommandsSuppressed == 0) {
        BattleSetAnimState(4);
    }
}

void BattleSetAnimState1(void) {
    if (g_BattleAnimCommandsSuppressed == 0) {
        BattleSetAnimState(1);
    }
}

void BattleSetSpriteColorFromAngle(u8 *pEntry, s32 angle) {
    s32 color;

    color = rcos(angle << 6);
    color += 0x1000;
    color >>= 6;
    color += 0x80;
    if (color >= 0x100) {
        color = 0xFF;
    }
    pEntry[0x28] = color;
    pEntry[0x29] = color;
    pEntry[0x2A] = color;
    func_8001F6B0(pEntry);
}
void BattleFreeSpriteColorTask(void) {
    BattleSpriteColorTask *pTask;

    pTask = g_BattleSpriteColorTask;
    if (pTask != NULL) {
        pTask->pSpriteData->prim |= 1;
        TimerWorkListRemoveTask(pTask);
        HeapFree(pTask);
        g_BattleSpriteColorTask = NULL;
    }
}

void BattleSpriteColorTaskTick(BattleSpriteColorTask *pTask) {
    s32 color;
    s32 angle;
    SpriteData *pSpriteData;
    /* the incoming $a0 only survives the angle load; the rest reads a saved copy */
    BattleSpriteColorTask *pSaved = pTask;

    angle = pTask->angle << 6;
    pSpriteData = pSaved->pSpriteData;
    color = rcos(angle);
    color += 0x1000;
    color >>= 6;
    color += 0x80;
    if (color >= 0x100) {
        color = 0xFF;
    }
    pSpriteData->red = color;
    color = rsin(angle);
    color += 0x1000;
    color >>= 6;
    color += 0x80;
    if (color >= 0x100) {
        color = 0xFF;
    }
    pSpriteData->green = color;
    pSpriteData->blue = color;
    func_8001F6B0(pSpriteData);
    pSaved->angle += 1;
}
