#include "common.h"
#include "field/actor.h"
#include "battle/actor.h"
#include "psyq/libgte.h"
#include "psyq/libgpu.h"

extern void TimerWorkListSetTaskCallback();
extern void WorkListSetTaskCallback();
extern void func_8001E148();
extern void AnimScriptTick(void* pSprite);
extern s32 SpriteScaleValue(void* pSprite, s32 value);
extern void BattleEmitTrailSegments();
extern void func_800B3CD4();
extern void func_800B50D4();
extern void BattleUpdateDirectionTransformTask();
extern u8 D_800C356C[];
extern u8* D_800D2FD8;
extern s16 D_800C3E9C[];
extern s16 D_800C3D4C[];
extern s16 D_800D3334[];
extern u8* g_GfxCurWorkBuffer;
extern u8* g_GfxCurWorkBufferEnd;
extern u_long* g_GfxCurOT;
extern void BattleIntegrateSpriteVelocityTask();
extern void BattleDrawActorLinePrim();
extern void BattleDrawLinkedActorLinePrim();
extern void BattleGetActorJointOffset();
extern void BattleUpdateDistanceWaitTask();
extern u8* TimerWorkListAllocateTask();

typedef struct {
    /* 0x0 */ u8 unk0;
    /* 0x1 */ s8 unk1;
    /* 0x2 */ s8 unk2;
    /* 0x3 */ u8 unk3;
    /* 0x4 */ u8 unk4;
    /* 0x5 */ u8 unk5;
} BattleScriptOp;

// WorkListEntry of include/system/animation.h; an overlay unit cannot include that header
// (it holds tentative definitions of main-exe globals), so the layout is repeated. Both
// entries WorkListsAddTasks fills in point unk4 back at the block they were allocated in.
typedef struct BattleDirectionTask BattleDirectionTask;

typedef struct WorkListEntry {
    /* 0x00 */ void* unk0;
    /* 0x04 */ BattleDirectionTask* pTask;
    /* 0x08 */ void* onTriggerCallback;
    /* 0x0C */ void (*onFreeCallback)(void*);
    /* 0x10 */ u32 unk10;
    /* 0x14 */ u32 unk14;
    /* 0x18 */ struct WorkListEntry* pNext;
} WorkListEntry; // Size: 0x1C

// The 0xB8-byte block WorkListsAddTasks allocates for the direction-transform task: the
// timer and work entries, then the task's own fields.
struct BattleDirectionTask {
    /* 0x00 */ WorkListEntry timerTask;
    /* 0x1C */ WorkListEntry workTask;
    /* 0x38 */ SpriteData* pSpriteData;
    /* 0x3C */ u32 curSpriteFrame;
    /* 0x40 */ s32 animId;
    /* 0x44 */ u32 semiTrans;
    /* 0x48 */ s32 radius;
    /* 0x4C */ u8* pArgs;
    /* 0x50 */ SVECTOR targetPos[5];
    /* 0x78 */ SVECTOR curPos[5];
    /* 0xA0 */ u8 unkA0[0x18];
}; // Size: 0xB8

// One entry of the direction-transform table SpriteData.pBase points at
// (SpriteDirectionTransforms in include/field/actor.h): retail loads the translation as
// s8 and the rotations as u16, so this unit views the table with that signedness instead
// of changing the shared header, which other units depend on.
typedef struct {
    /* 0x0 */ s8 translationX;
    /* 0x1 */ s8 translationY;
    /* 0x2 */ u16 rotationX;
    /* 0x4 */ u16 rotationY;
    /* 0x6 */ u16 rotationZ;
} BattleDirectionTransform; // Size: 0x8

extern BattleDirectionTask* WorkListsAddTasks(s32 allocSize, void* pData, void* pTimerCallback,
                                              void* pWorkCallback, void* pOnFreeCallback);

// One 0x1C-byte slot of the battle actor table at g_BattleStateWork, and the
// animation frame the battle anim script keeps.
typedef struct {
    /* 0x00 */ u8 unk0[0x6];
    /* 0x06 */ u8 unk6;
    /* 0x07 */ u8 flags;
    /* 0x08 */ u8 inUse;
    /* 0x09 */ u8 unk9[0x5];
    /* 0x0E */ u16 x;
    /* 0x10 */ u16 z;
    /* 0x12 */ u8 unk12[0xA];
} BattleScriptActorSlot; // Size: 0x1C

typedef struct {
    /* 0x00 */ u8 unk0[0x4];
    /* 0x04 */ s16 x;
    /* 0x06 */ s16 y;
    /* 0x08 */ s16 z;
    /* 0x0A */ u8 unkA[0x2];
    /* 0x0C */ s16 xB;
    /* 0x0E */ s16 yB;
    /* 0x10 */ s16 zB;
    /* 0x12 */ u8 unk12[0xE];
} BattleAnimFramePos;

// A battle sound-effect bank: the id the script's sound opcodes play from is the
// 0x14 halfword, which the effect id packs into the high half of the argument.
typedef struct {
    /* 0x00 */ u8 unk0[0x14];
    /* 0x14 */ u16 bankId;
} BattleSoundBank;

// The battle actor slot a sprite occupies: flags_0xA8 holds the high bits of the
// index, flags_0xAC the low two.
#define BATTLE_SCRIPT_SLOT_INDEX(pSpriteData)                                                    \
    ((((u32)(pSpriteData)->flags_0xAC.flags & 3) * 4) | ((u32)(pSpriteData)->flags_0xA8 >> 30))

// One SVECTOR per trail corner: the direction-transform table, the corner array and the
// segment count BattleEmitTrailSegments draws are all this long.
#define BATTLE_TRAIL_SEGMENTS 5

// The radius BattleCreateDirectionTransformTask gives the task when the script passes 0,
// the argument's "use the default" value.
#define BATTLE_TRAIL_RADIUS_DEFAULT 4

// The largest g_GfxCurOT index BattleDrawTrailSegment adds a quad at: a segment whose
// depth falls outside 1..BATTLE_TRAIL_OT_DEPTH_MAX is dropped.
#define BATTLE_TRAIL_OT_DEPTH_MAX 0xFFF

// The VRAM slot the current animation frame's texture and CLUT occupy:
// BattleScriptUploadSpriteFrame uploads the frame's 8x8 tile to (X,Y) and its CLUT to
// (X,CLUT_Y), and BattleDrawTrailSegment samples that pair back with GetTPage/GetClut.
#define BATTLE_FRAME_VRAM_X 0x3F0
#define BATTLE_FRAME_TEXPAGE_VRAM_Y 0x1F0
#define BATTLE_FRAME_CLUT_VRAM_Y 0x1EE

// The 0x3C flag word is read and written whole here, which the shared header's
// bitfield spelling cannot express (src/battle/main/misc27_b.c does the same).
#define BATTLE_SCRIPT_FLAGS(pSpriteData) (((BattleSpriteState*)(pSpriteData))->flags)

extern u8 D_800C3564;
// The sprite the battle script is currently animating; only its slot index is read.
extern SpriteData* D_800C3E1C;
extern u8 D_800C3664;
extern u8 D_800C3688;
extern u8 D_800C3CAC;
extern u8 D_800C3CB0[3];
extern u16 D_800C3626;
extern u16 D_80059454;
extern s32 g_DebugTable;
extern u8 g_BattleFrameDrawSuppressed;
extern u8 g_BattleAudioFadeStarted;
extern u8 g_BattleScreenFadeBlocked;
extern u8 g_BattleSlotDrawSuppressed;
extern u8 g_BattleActorArchiveLoadPending;
extern u8 g_BattleActorArchiveReady;
extern s32* g_BattleAudioManager;
extern u8 g_BattleStateWork[];
extern BattleSoundBank* g_BattleSoundBankMain;
extern SVECTOR g_BattleSlotVectors;
extern SVECTOR g_BattleSlotVectorsB;
extern BattleAnimFramePos g_BattleAnimFrame;
extern s16 g_BattleActorDelayCounter;
extern s16 g_BattleDelayCounter;
extern u16 g_BattleActorSlotMask;
extern s32 g_AnimScriptExtraTicks;
extern void* D_800C3568;

extern void func_800B3E04();
extern void SoundSetAudioManagerVolumeWithFade(s32* pAudioManager, s32 volume, s32 frames);
extern void SpriteSetAnimFile(void* pSpriteData, void* pAnimFile);
extern void BattleAttachCommandRowEffect(s32 slot);
extern void BattleActorUpdateFallMotion(SpriteData* pSpriteData);
extern void BattleSetBattleStateBit(u8 bit);
extern void SoundPlaySoundEffectOnFreePair(u32 sound);
extern void func_801FC898();
extern void SoundPlaySoundEffectOnLastPair(u32 sound);
extern void SoundPlaySoundEffectOnPair(u32 sound, u32 arg1);
extern void SoundStopElementsById(u32 sound);
extern void func_800B61F8(SpriteData* pSpriteData, u8* pArgs);
extern void func_800B626C(SpriteData* pSpriteData, u8* pArgs);
extern void func_800B62C8(SpriteData* pSpriteData, u8* pArgs);
extern void BattleRemapActorModelId(SpriteData* pSpriteData);
extern void BattleScriptApplyRectParams(SpriteData* pSpriteData, u8* pArgs);
extern void BattleScriptLoadDataAtWordOffset(SpriteData* pSpriteData, u8* pArgs);
extern void SpritePlayAnimation(SpriteData* pSpriteData, u32 animId);
extern void BattleSetPendingCommand(SpriteData* pSpriteData);
extern void BattleSetTaskCallback(SpriteData* pSpriteData, u8* pArgs);
extern void BattleScriptOffsetFrameCluts(SpriteData* pSpriteData, u8* pArgs);
extern void BattleScriptPlaySpriteAnimation(SpriteData* pSpriteData, u8* pArgs);
extern void BattleActorUpdateGroundHeightAndTriangle(SpriteData* pSpriteData);
extern void BattleActorFaceTarget(SpriteData* pSpriteData, u8* pArgs);
extern void func_800B65B0(SpriteData* pSpriteData, u8* pArgs);
extern void BattleActorSetDirectionTowardPosition(SpriteData* pSpriteData, u8* pArgs);
extern void BattleActorCopyVectorFromSource(SpriteData* pSpriteData, u8* pArgs);
extern void WorkListsRemoveEntriesForData(void* pData);
extern void BattleScriptLoadFixed3(SpriteData* pSpriteData, u8* pArgs);
extern void BattleReadScriptHalfwords3(s16* pOut, u8* pArgs);
extern void BattleScriptAddHalfwords3(s16* pOut, u8* pArgs);
extern void BattleScriptCall8001FC4C4WithActorState(SpriteData* pSpriteData, u8* pArgs);
extern void BattleScriptCall8001FC53CWithScaledBytes(SpriteData* pSpriteData, u8* pArgs);
extern void BattleMoveScreenImageToVram(SpriteData* pSpriteData, u8* pArgs);
extern void SpriteSetDirection(SpriteData* pSpriteData, s32 direction);
extern void BattleActorRotateVectorZ(SpriteData* pSpriteData, u8* pArgs);
extern void BattleSetRotationZFromVelocity(SpriteData* pSpriteData, u8* pArgs);
extern void BattleSetRotationXFromVelocity(SpriteData* pSpriteData, u8* pArgs);
extern void BattleSetRotationFromVelocity(SpriteData* pSpriteData, u8* pArgs);
extern void SpriteEnsureDirTransforms(SpriteData* pSpriteData);
extern void* AnimScriptResolveVariablePointer(SpriteData* pSpriteData, u8* pArgs);
extern void func_801FC7B0(SpriteData* pSpriteData, u8* pArgs);
extern void func_801FC6FC(SpriteData* pSpriteData, u8* pArgs);
extern WorkListEntry* TimerWorkListFindEntryForDataAndCallback(void* pData, void* pCallback);
extern WorkListEntry* TimerWorkListFindEntryByCallback(void* pCallback);
extern void BattleCreateSpriteFollowTask(SpriteData* pSpriteData, u8* pArgs);
extern void BattleUpdateSpriteFollowTask();
extern void BattleSetLinkedSpriteDrawWorkCallback(SpriteData* pSpriteData, u8* pArgs);
extern void BattleStartSpriteMotionTask(SpriteData* pSpriteData);
extern void BattleSetSpriteDrawWorkCallback(SpriteData* pSpriteData, u8* pArgs);
extern void BattleBeginAnimTask();
extern void BattleClearRecordTable8(SpriteData* pSpriteData, u8* pArgs);

// The battle animation script interpreter: `mode` selects the opcode, which mostly
// moves one value in or out of the sprite and its anim script state. 0 is not an
// opcode; 1..0x6B are. A 107-case switch, almost every case two to six instructions.
// 96.63% at RETAIL'S EXACT SIZE: 4056 bytes / 1014 insns (round 621). Both of the two
// instructions this body was short are now written, and the arm that owns each one is
// instruction-identical to retail:
//   (1) case 106 was a source-ORDER question, not a scheduler wall. Retail's
//       `sb g_BattleAudioFadeStarted` sits in the JAL delay slot, and sched2 cannot move a
//       store across a call, so the source must set the flag BEFORE the call. Written that
//       way (`FrameDrawSuppressed = 1; FadeStarted = 0; SoundSetAudioManagerVolumeWithFade(...)`)
//       the arm becomes retail's 12 instructions exactly, +1 insn.
//   (2) case 52 needed the multiplicand stored in a separate statement: `value <<= 5;
//       gravity = value; gravity = value * ((ticks + 1) * (ticks + 1));`. cse does NOT
//       delete the dead first store here, so retail's `mult / sw mulcand / mflo / sw product`
//       pair comes out verbatim, +1 insn. The single-expression spelling cannot emit it.
// Both arms stay as written below; nothing else in the file moved with them.
// REMAINING RESIDUAL IS ALLOCATOR + the two documented ties, 65 left-only against 65
// right-only instruction rows out of 1014 (net zero: no arm is missing or has a spare
// instruction). The one shape the note below had not named: at the three sites where the
// slot index also forms a base address (`g_BattleStateWork + idx * 0x1C`), retail hoists
// `lui %hi(g_BattleStateWork)` into the `bgez` division-fixup delay slot and the `addiu %lo`
// immediately after it, so the base lands in a0 and the bgez slot is not a nop; this body
// forms the pair at the `addu` and gets v0 for it. That is not a source-order effect:
// hoisting case 97's pSlot statement above its `value` computation measures 4044 bytes /
// 1011 insns at 95.69% (worse, and 12 bytes short). The mirrored slot-index order was
// re-measured at this size for the record: 95.08% at the same 4056 / 1014, so the order
// this park holds (0xA8 half first) stays.
// THE FRAME IS SOLVED (round 506): retail's 0x68 frame with vecA at 0x38 is a DEAD 0x28-byte
// array local declared before vecA - `u_long scratch[10];`, never referenced, still gets a slot
// at expand time (levers.md [j-an-unused-local-array-is]). The frame becomes 0x68, vecA/vecB land
// on retail's 0x38/0x48, the prologue/epilogue and all 12 case-103 vector accesses become
// instruction-identical, and 965 differing lines drop to 921. Only the size of the dead array
// matters (0x28 = 40 bytes, rounded to 8 like every addressable local); its position must be
// before vecA. This is the largest frame that lever has closed (previous rounds closed 8/16/24).
// WHERE THE 28 SURPLUS BYTES WENT, and it is CLOSED (round 583): case 6 (mode 6) did NOT cross-jump
// into case 7's shared tail the way retail does. Retail is 'lui v0,%hi(D_800C3E1C); lw v1,%lo(...);
// j .L800B4E08' with the slot-index tail emitted ONCE at case 7 (.L800B4E04: lw v1,0x74(s1) falls
// into it), so retail spends 4 instructions there and the old body spent 13 (+9). Duplicating the
// tail in both arms (either spelling, through a pAnimSprite local or D_800C3E1C inline) never made
// cc1 merge the two copies. Writing the tail ONCE at a label inside case 7's arm, with case 6
// assigning pAnimSprite and `goto animTask`, reproduces retail's block for block - it is the
// [c-a-switch-shared-tail-sits-at-a-label] lever - and costs exactly the 9 instructions: 4084
// bytes / 1021 insns at 95.28% -> 4048 / 1012 at 96.17%, against retail's 4056 / 1014.
// WHAT IS LEFT is 8 bytes (2 instructions) SHORT plus register-level rows: case 52 owns one of the
// two stores retail emits for one assignment (sw v0,0x1C(s1) of the multiplicand before mflo, then
// sw t1,0x1C(s1) of the product - a gcc expand_mult artifact, 4 spellings tried) and the second
// was located by an objdiff instruction alignment - it is case 106's epilogue delay slot; both are
// named in the note directly above the parked body. Nothing here can link at 4048, so park.
// THE SLOT-INDEX MACRO IS A TWO-WAY SCHEDULER TIE, MEASURED. BATTLE_SCRIPT_SLOT_INDEX as (flags_0xA8 >> 30) | ((flags_0xAC.flags & 3) << 2) is what this park holds. Every number in this paragraph was measured on the PRE-goto body (95.26% / 4084 bytes / 1021 insns); the shared-tail goto above now costs 4048 / 1012, so the mirrored order is owed a re-measure. The mirrored order ((flags_0xAC.flags & 3) << 2) | (flags_0xA8 >> 30) scores 94.61% / 4048 bytes / 1012 insns (8 bytes SHORT of retail, fewest differing lines). Retail loads 0xA8 (0x168) FIRST and yet has the 0xAC half as the FIRST operand of the or (or a0,a0,v0); each spelling matches one and misses the other at all six sites, so the load order is post-reload scheduling (this preset has -fschedule-insns and -insns2), not the expression. A statement-expression accumulator - open brace, u32 i = AC << 2, i |= A8 >> 30, i, close brace - matches retail's or operand order at every site but scores 93.18% / 4060 bytes / 1015 insns; applied to case 98 ALONE it reproduces retail's or a0,a0,v0 exactly while the two loads then order opposite.
// CASE 97 FIXED THIS ROUND: the s16 position halves must be read through an s32 local (targetX = xWhole + value, then field_0xA0 = targetX, likewise targetZ for field_0xA4). Stored straight into the 16-bit field, gcc narrows the loads to lhu; retail has lh 2(a2) and lh 0xA(a2). Took the arm from 6 differing instructions to 3, and the 3 left are allocator: retail stores through a0 after move a0,s1 where this body uses s1, and retail has a nop between lh and addu.
// CASE 52 owns retail's missing store: retail has BOTH sw v0,0x1C(s1) (the multiplicand, before mflo) and sw t1,0x1C(s1) (the product) for one assignment - a gcc expand_mult artifact no source spelling reaches (4 spellings tried).
// CASE 96: retail reads flags_0xAC with lw where every spelling here gets lbu (only the low two bits reach the use, so gcc narrows). Same value, different instruction.
// REGISTER-LEVEL ONLY (same instructions, different registers): case 23 keeps one extra move a1,a0; cases 40, 68, 69, 77, 78, 79, 82, 86 and 98 hold the same values in different registers.
// Established earlier and still true: vecA/vecB are VECTOR, case 100 sets flags_0xB0 bit 0x200, case 97 divides by 0x1000 with div, case 48 re-forms the direction-transform address per access, g_BattleActorSlotMask is u16, the sound calls pack id | (bank << 16).
// 96.17 pct / 4048 bytes / 1012 insns against retail's 4056 / 1014: 8 bytes SHORT, and
// BOTH missing instructions are now LOCATED by objdiff's instruction alignment (16 left-only
// rows vs 14 right-only, net 2; every other insert/delete pair is a pure register rename):
//   (1) case 106's epilogue tail. Retail emits sb FrameDraw / lui fade / li a2,120 / jal /
//       sb fade (jal slot) / j / nop; this body emits li a2,120 / jal / sb FrameDraw (jal
//       slot) / lui fade / j / sb fade (j slot). Same three statements, same registers, one
//       instruction fewer: sched2 has a free move for the epilogue j's delay slot here and
//       retail does not (its fade store is already pinned in the jal slot). XenoBattleTailCdk0
//       runs -fschedule-insns/-insns2, so statement order is not the lever.
//   (2) case 52: between mult v0,t1 and mflo t1 retail stores the MULTIPLICAND sw v0,0x1C(s1),
//       then the product sw t1,0x1C(s1) in the j delay slot. Two stores to the same word with
//       no intervening load, which one C statement cannot produce (4 spellings tried earlier).
//       Note the first store's value is exactly the pre-multiply (v1/4096)<<5, i.e. retail's
//       source plausibly wrote that value to the field before multiplying it - cse does not
//       delete the dead first store, so a two-statement spelling is the untried direction.
// Both sites are 4 bytes each, so the body cannot link until both close. Other measured
// residuals are register-level only (case 97 stores through a0 after move a0,s1 and has a nop
// between lh and addu; case 96 reads flags_0xAC with lw where every spelling gets lbu; the
// slot-index or operand order at six sites and addu destination at two; case 23 keeps one
// extra move a1,a0).
// best 98.14 pct / 4056 bytes / 1014 insns (retail's exact size) under XenoBattleTailCdk0; see the round-630 note above.
// ROUND 630 RE-MEASURED THE PARK AND CLOSED TWO GROUPS. The note above measured STALE at
// 96.17 / 4048 / 1012; the body it holds is really 96.63% / 4056 bytes / 1014 insns, i.e.
// retail's exact size. The load-order family (the six `step.x/z/y = ((s8)pArgs[0] * 0x10 *
// field_0x82) / 0x1000 << N` arms and case 52) was TWO mirrors, not one: retail loads
// `lb v0,0(s0)` (the argument) BEFORE `lh v1,0x82(s1)` and then scales IN PLACE (`sll v0,v0,4`).
// Inline, sched1 hoists the field load above the scale and local-alloc hands the argument the
// second register; naming the scaled argument in its own local (`stepSpeed = (s8)pArgs[0] * 0x10;`
// then `stepSpeed * field_0x82`) reproduces retail's load order AND the in-place sll at all six
// sites - 97.87%. The local must be SEPARATE from `scale` (case 12's variable): one C variable
// used on two disjoint arms is one global allocno, so sharing `scale` costs `sll a0,v0,4` there;
// a dedicated `stepSpeed` scores 97.90 and closes the group completely. Splitting the argument
// from its scale (`scale = (s8)pArgs[0]; scale * 0x10 * field`) is 96.68 - the shift then gets
// a register of its own. Case 52 takes the same treatment with a local of its own
// (`gravityStep`, and `stepSpeed = (s8)pArgs[0] * 2`): 98.14% / 4056 / 1014, 857 differing lines.
// WHAT IS LEFT is register or scheduling: case 97 (~20 rows: retail puts `lui a0,%hi(
// g_BattleStateWork)` in the bgez delay slot and forms the address in a0 before the index chain)
// and case 86 (~8 rows, the same address shape against v1); cases 65/7/101/8 (~20 rows, the
// D_800C3E1C slot-index chain); case 10/11's in-place `lui v1 / lw v1` g_DebugTable load (4 rows);
// case 96/98's `or` operand order (2 rows, the measured two-way tie); case 48 (2 rows); case 12
// (4 rows, it wants scale in a1); and the jtbl operand (2 rows, benign - the linker resolves it).
// MEASURED THIS ROUND AND DEAD: hoisting the base into a pointer local before the value
// computation (`pWorkData = g_BattleStateWork;` then `pWorkData + index * 0x1C`, in cases 97 and
// 86) puts the `lui` above the mflo instead of in the branch delay slot and loses 4 bytes -
// 96.83% / 4048, worse than the body here. The preset for this function is confirmed cdk -G0:
// try_flags gives 84.18 under 2.7.2 and 83.34 under 2.6.0.
// ROUND 631: 98.60 pct / retail's exact 4056 bytes / 1014 insns under XenoBattleTailCdk0, 845 differing lines.
// THREE CLOSED THIS ROUND, all one spelling each.
// (1) THE SLOT-INDEX MACRO'S SCALE IS A MULTIPLY, NOT A SHIFT: '((flags_0xAC.flags & 3) * 4)' where the
// old macro had '<< 2'. cc1's combine narrows a word load whose masked value is stored back to a byte
// (levers.md [e-a-shift-and-let-combine]), so '<< 2' emitted 'lbu 0xAC(s1)' at case 96 where retail has
// 'lw' - the multiply goes through expand_mult and keeps the word load (98.14 -> 98.34, same 4056 bytes).
// This is exactly the round-475 TIM lever, one load width up.
// (2) case 23's scale local is 's16', NOT 's32' (permuter, then confirmed by hand): with s32 the factor
// takes a0, the arm's second 'mflo' also wants a0 for its product, and cc1 pays a 'move a1,a0' in the
// bgez delay slot; s16 makes the factor a1 from the start, which is retail's 'sll a1,v0,0x2' plus a
// plain 'nop' slot, and the three mults then read a1 as retail does (98.34 -> 98.42, 5 rows).
// (3) case 65's two '1 << BATTLE_SCRIPT_SLOT_INDEX(...)' operands are SWAPPED (D_800C3E1C first):
// retail loads D_800C3E1C into v0 with the base still live in a2, and the swap is what makes cc1 emit
// that in-place 'lw v0,0(a2)' instead of 'lui v0' + 'lw v0,0(v0)' (98.42 -> 98.60). Same instruction
// count; a commutative-or reorder, so no semantic change.
// ALSO CLOSED, case 48: the second assignment is written through 'pSpriteData->pBase' on BOTH sides
// ('pSpriteData->pBase->offsetX = ((BattleDirectionTransform*)pSpriteData->pBase->pDirTransforms)[...]')
// instead of the pBase local on the left - retail reloads 0x20(s1) into a0 and uses that one register for
// the load and the store; with the local on the left cc1 kept the old value in a0 and reloaded into v1.
// MEASURED AND DEAD THIS ROUND: a 'slotOffset' local for case 97's scaled index (byte-identical - copy
// propagation merges it back), turning case 23's local into a DEDICATED 'turnScale' (byte-identical to
// 'scale', so the arm's variable was never shared), sharing 'stepSpeed' with case 23 (887 rows / 98.30,
// worse - the round-630 rule that the six load-order sites need their own local), and the MIRRORED
// slot-index operand order (96.79 pct on this body: retail wants A8 first even though its 'or' destination
// is the AC half).
// WHAT IS LEFT is allocator/scheduler only, at retail's exact size: case 97 (~14 rows - retail hoists
// 'lui a0,%hi(g_BattleStateWork)' into the bgez delay slot and splits the pair, 'addiu a0,a0,%lo' after
// the label; every spelling tried puts the pair together, late (inline) or above the mflo (pointer local,
// 96.83/4048)), case 86 (~6 rows, the same address shape), case 96 (~8 rows, a register mirror), case 85
// (~8 rows, the or/address registers), case 65 + the animTask tail (~15 rows), case 10/11's in-place
// 'lui v1 / lw v1' g_DebugTable load (4 rows), and the jtbl operand (2 rows, benign - the linker
// resolves it). The permuter ran three times on this body (base 1953 -> 1738 -> 1558 -> NONE, ~940
// iterations each); it found (2) and nothing else.
// ROUND 631 ADDENDUM: the two g_BattleStateWork slot addresses are now spelled the realistic way,
// '&((BattleScriptActorSlot*)g_BattleStateWork)[BATTLE_SCRIPT_SLOT_INDEX(pSpriteData)]' (cases 97 and 86)
// instead of the byte-offset cast 'g_BattleStateWork + index * sizeof(BattleScriptActorSlot)'. Measured
// BYTE-IDENTICAL (845 rows / 98.60 pct / 4056 bytes both ways), so a later round inherits the typed form
// with no matching work owed; nothing else about the address shape moves.
// The remaining case-97 residual is unchanged and is the address PAIR's schedule, not its spelling:
// retail splits it (lui in the bgez delay slot, addiu %lo after the label), and every spelling here emits
// the pair adjacent - late inline, above the mflo as a pointer local (96.83/4048), or identical as a
// scaled-index local. Do not retry the local family on it.
// ROUND 655 (redo lane): the parked body still measures 98.91 pct / retail's exact 4056 bytes / 1014 insns.
// NEW EVIDENCE: with this body LIVE (INCLUDE_ASM removed, so matching mode assembles the C) 'tools/scripts/check_bin.sh
// battle' prints MISMATCH for build/out/battle.bin. The residual is therefore real instruction bytes, not only the
// jtbl operand and the local-label rows objdiff folds - the note above is right that those two rows are benign, but
// the body cannot link until the register rows in cases 97/96/86/65 close.
// MEASURED AND DEAD: case 96 with the 0xA8 half read into a local FIRST and the 0xAC half as the or's first operand
// ('u32 highBits = (u32)pSpriteData->flags_0xA8 >> 30; D_800C3564 = ((pSpriteData->flags_0xAC.flags & 3) * 4 | highBits) + 2;').
// That spelling gives the two loads in retail's order ('lw v1,0x168' then 'lw v0,0x172') AND retail's or operand order
// (0xAC chain first), but the chains then swap registers - retail has the 0xAC chain in v0 and 0xA8 in v1, that body the
// reverse - for an equal 98.91 pct / 4056 bytes / 843 differing lines. So both of retail's properties are reachable in
// the RTL at once and what is left at that site is the hand-out of a block-local caller-saved pair; reverted to the macro.
// ROUND 640 (redo lane): 98.91 pct / retail's exact 4056 bytes / 1014 insns, 841 differing lines (was 98.60 / 4056 / 1014). CASE 97 IS NOW INSTRUCTION-IDENTICAL TO RETAIL apart from registers. Three spellings, all in case 97, each measured on its own: (1) the g_BattleStateWork base is its own statement - 'pSlot = (BattleScriptActorSlot*)g_BattleStateWork;' with the index left inline at the use - and sched1 then puts the 'lui' in the division's bgez DELAY SLOT and the 'addiu %lo' after the label, which is exactly retail's split; the old single '&((BattleScriptActorSlot*)g_BattleStateWork)[INDEX]' form emitted the pair adjacent, late, after the x28 chain. (2) the slot's x is read ONCE into a new 's32 slotX' local and both comparisons use it (retail loads 'lhu v0,0xE' once and reuses it in the slt); inline, the else-if reloaded it and cost an instruction (4060 bytes). Do not go back to 'pSlot->x' once pSlot holds the base: that reads element 0 and is WRONG CODE even where it scores. (3) 'pSpriteData->field_0xA2 = 0' is written AFTER the field_0xA4 store in source; retail's 'sh zero,0xA2(a0)' sits after 'addu a0,s1' and before the jal, and with the old order sched1 pulled it up into retail's nop after 'lh 0x2(a2)' (4052). CASE 97's residual is 7 register rows only: the %hi pair lands in v0 where retail uses a0 ('addiu a0,v0' vs 'addiu a0,a0'), the slot-index chain is v1/v0-mirrored, 'value' is a1 where retail has v1 (so the negu/slt/addu operands mirror), and the two position loads order lhu-then-lh against retail's lh-then-lhu. CASE 86 was re-measured this round and its 'base in its own statement' form is WORSE: it pulls the lui into the 'beqz g_BattleActorArchiveReady' delay slot where retail has a bare nop, 4052 bytes / 1013 insns, so retail builds that pair adjacent after the 'or' and it stays open. Everything below is the round-630/631 record and still applies.
// ROUND 676 (redo lane): 98.92 pct / retail's exact 4056 bytes / 1014 insns, 839 differing lines.
// 56 real instruction rows in 5 sites: case 97 (~14), case 96 (~10), the case 7/6/65/85 animTask tail (~17),
// case 68/69's g_DebugTable load (4) and one commutative-or row in case 98. Every row is a register hand-out
// or a load/schedule order; sizes, frames and instruction counts are exact.
// NEW FINDING (kept in the body): the slot x that case 97 compares against position.xWhole must NOT have its
// own local - reading it into the unused-in-this-arm 'gravityStep' (one local fewer, so one pseudo fewer)
// makes gcc load position.xWhole BEFORE the slot x, which is retail's order, and drops 2 rows (98.91 -> 98.92,
// 841 -> 839). A dedicated 's32 slotX' (the round-640 form) puts the loads the other way round. This is the
// SHARED PSEUDO lever in its merge direction; retail's programmer plausibly reused a single scratch variable.
// The compare/slt that follows stays mirrored (bne v1,v0 against retail's bne a0,v0) - swapping the equality
// operands in the C changes nothing (measured, 839 rows both ways).
// MEASURED AND DEAD THIS ROUND: a u8 local for case 96's slot index (98.74 / 843 rows, worse), a separate
// numerator local for case 97's division ('scaledStep' - byte-identical, copy propagation merges it back),
// an empty do-while-0 scheduling barrier between case 97's slot-x load and the if (byte-identical: this unit
// runs with -fschedule-insns, and the barrier buys nothing here), and the equality-operand swap above.
// PRESET SCREENED, not the problem: gcc-2.6.0-psx 85.52, -O3 98.91, and the unit's gcc-2.7.2-cdk -O2 -G0
// 98.92 is the best of the four, so the compiler is right.
// WHAT IS LEFT is the same allocator story the round-630/640 notes describe: retail coalesces a symbol's
// high() pseudo into the register that consumes it ('lui a0,%hi(sym)' then 'sb %lo(sym)(a0)', 'lui v1' then
// 'lw v1,%lo(v1)') where this compile materialises the address in a fresh temp and copies ('lui v0' then
// 'addiu a0,v0', 'lui v0' then 'lw v1,0(v0)'). It shows at case 97's g_BattleStateWork pair, case 96's
// D_800C3564 store and case 68/69's g_DebugTable load. No source spelling found for it in five rounds.
// DO NOT re-run the permuter on this body without a new idea: three 4-minute runs in earlier rounds plus one
// this round (base 1558 -> best 1080) found only the pseudo merge above, and the remaining candidates it
// printed are semantic no-ops ('2 * (2 * x)' for '* 4', '+ -2' for '- 2') that measure identically.
// ROUND 696 (redo): un-parked and re-measured 98.92 / 4056 bytes (retail's exact size) / 839 rows, then 99.43 / 4056 / 1014 / 807 rows with the two edits below. Everything here supersedes the round-676 note; its 98.92 was real.
// CLOSED (1) CASE 97: the block-scoped base local the levers entry a-switch-arm-base-needs-a-block-scoped-local asks for - 'case 97: {' with 'BattleScriptActorSlot* pSlotBase;' INSIDE the braces, and pAnimSprite/gravityStep/value also arm-scoped (shadowing the function-scope ones). Base-only: 99.02 / 819. Adding arm-scoped pAnimSprite/gravityStep/value: 99.04 / 813 (arm-scoping pAnimSprite alone or gravityStep alone is byte-identical to base-only, so 'value' is the one that matters).
// CLOSED (2) CASE 86, +0.39 in one edit: the SAME lever, but the base statement must come AFTER the index is computed and the index needs its own arm-scoped local - 'slotIndex = BATTLE_SCRIPT_SLOT_INDEX(pSpriteData); pSlotBase = (BattleScriptActorSlot*)g_BattleStateWork; value = pSlotBase[slotIndex].unk6;' inside a braced arm. That reproduces retail's order 'or a0,v0,v1' / 'lui v1' / 'addiu v1' / sll-subu-sll / addu. Round 640's 'base in its own statement' form failed because it put the base BEFORE the index (the lui then falls into the beqz delay slot, 4052 bytes).
// MEASURED AND DEAD THIS ROUND: reading position.xWhole into an arm-scoped 'targetXWhole' used by both compares and the add (4048 bytes / 1012 insns / 98.92 - it removes the reload retail has); a 'SpriteData* pScriptSprite = D_800C3E1C' local in case 65 (byte-identical); arm-scoped index locals in cases 85 and 65 (98.60 / 813, worse - the animTask tail's hand-out is not an index-scoping question).
// LEFT: 36 rows in 16 blocks, all register hand-outs or the lui coalesce, retail's exact size and instruction count. (a) case 97, 8 rows: the flags_0xA8/flags_0xAC chain is v0/v1-mirrored, and position.xWhole and slot x load in the opposite order (retail lh-then-lhu); (b) case 96, 8 rows: 'lui a0,%hi(D_800C3564)' must coalesce with the 'sb v0,0(a0)' base and it does not; (c) g_DebugTable (cases 68/69), 4 rows: same, retail's 'lui v1' / 'lw v1,0(v1)' vs our 'lui v0' / 'lw v1,0(v0)'; (d) the case 6/7/85/65 animTask tail, 16 rows: one index-chain mirror plus the D_800C3E1C load, where OUR compile coalesces the address ('lui v0' / 'lw v0,0(v0)') and retail splits it into a2 - the opposite direction from (b)/(c), which is why this whole class reads as an honest allocator tie.
// DO NOT re-run the permuter without a new idea (five runs over previous rounds, the last base 1558 -> best 1080). The remaining lever nobody has tried is arm-scoping the REMAINING arms' locals one at a time; (1) and (2) show the mechanism works but only where an arm has a base+index pair.
// ROUND 716 (redo lane): re-measured LIVE first at 99.43 / 4056 bytes (retail's exact size) / 1014 insns / 807 differing lines,
// so the round-696 note is NOT stale; then 99.65 / 4056 / 1014 / 801 with ONE edit.
// CLOSED (3) CASE 97's load/compare group: the compared position needs its OWN arm-scoped local, read BEFORE the slot-x
// statement and used by BOTH compares but NOT by the add - 's32 posX;' plus 'posX = ((BattleSpriteState*)pAnimSprite)->position.xWhole;'
// above 'pSlotBase = (BattleScriptActorSlot*)g_BattleStateWork;', with the add left as 'targetX =
// ((BattleSpriteState*)pAnimSprite)->position.xWhole + value;' so it RELOADS the field as retail does. That reproduces retail's
// 'lh a0,2(a2)' / 'lhu v0,14(v0)' / 'bne a0,v0' / 'slt v0,a0,v0' exactly (4 rows). Round 676's shared-gravityStep form no longer
// gives that order on the 696 body, and 696's arm-scoped local used by the compares AND the add loses retail's reload (4048 bytes).
// This is the SHARED PSEUDO lever in the split direction, with the added rule that the later statement must keep the field
// expression, not the local.
// LEFT: 19 rows in four sites, every one the same allocator tie: case 98 (1 row, 'or a0,a0,v0' vs 'or a0,v0,a0'), case 97's
// flags_0xA8/flags_0xAC chain mirror (6 rows), case 86 (1 row, the same or order), case 96 (11 rows: the 'lui a0,%hi(D_800C3564)'
// coalesce plus that chain mirror).
// MEASURED AND DEAD THIS ROUND, all at retail's 4056:
//   (a) the MIRRORED slot-index macro, '((AC & 3) * 4) | (A8 >> 30)', on this body: 97.80 / 795 rows. It gives retail's or operand
//       order at every site but flips the LOAD order and the accumulator register at the others - the documented two-way tie.
//   (b) an arm-scoped 'u32 slotIndex' local in case 96: 99.48 / 803 (the case-86 lever does not transfer; case 96's residual is the
//       lui/%lo coalesce, not an index order).
// The sixth permuter run on this body (base 570, 3 min, -j 2) returned PERMUTER_NONE.
// ROUND 717 (redo lane). Re-measured LIVE first: the round-716 body was NOT stale - 99.65 pct / 801 differing lines /
// 4056 bytes (retail's exact size) / 1014 insns. It was then driven to 48 real differing rows (from 114) in four measured
// steps; EVERY body below is 4056 bytes / 1014 insns, and the row count is an independent normaliser's diff of the two
// instruction streams with labels, relocations and the epilogue j removed - quoted beside the pct because objdiff's fuzzy
// pct is NOT monotone over these deltas (the parked body reads 98.26 pct with 48 rows while the round-716 body reads
// 99.65 pct with 114).
// (1) CASES 98 AND 86 CLOSED (case 98's and case 86's or-operand rows): hoist the flags_0xA8 half into an ARM-SCOPED local read FIRST and write
//     the or as AC-first - 'u32 highBits = (u32)pSpriteData->flags_0xA8 >> 30;' then '...(((u32)pSpriteData->flags_0xAC.flags
//     & 3) * 4) | highBits;'. Retail's or is AC-first ('or a0,a0,v0') while its A8 LOAD comes first, and one expression can
//     only give one of the two; the two-statement form gives both. 114 -> 80 rows (case 98 then 86: 801 -> 799 -> 797 lines).
// (2) CASE 97's chain registers: spelling the index AC-first makes the or's destination coalesce with the AC half and lands
//     BOTH chain registers in retail's slots (v0=A8 / v1=AC). 80 -> 73 rows. Case 96 wants the same spelling inline
//     ('((AC & 3) * 4) | (A8 >> 30)', giving v0=AC / v1=A8): 73 -> 62 rows.
// (3) THE MACRO ITSELF is now AC-first - the animTask tail (cases 85 / 7 / 6 / 65) wanted it too. 62 -> 48 rows, 98.26 pct.
//     The #define above carries that order; it has no other user, so it is inert while this function is parked.
// WHAT IS LEFT (48 rows, 5 sites, ONE mechanism): retail forms a symbol's %hi pseudo LAST in the block and coalesces it into
// the register that consumes it, and sched1 hoists the flags_0xA8 LOAD above the AC chain; this compile forms the %hi first
// ('lui v0' + 'lw v1,0(v0)' where retail has 'lui v1' + 'lw v1,0(v1)', cases 68/69) and leaves the A8 load after the AC load
// in cases 96/97 ('lw v1,172' first against retail's 'lw v0,168', with the shift left after the sll). Sites: 68/69's
// g_DebugTable load (4 rows), case 96 (3), case 97 (3), the D_800C3E1C load in cases 85/65 (4), the three tail flag chains
// (~30). NO source spelling found for the %hi coalesce in seven rounds.
// MEASURED THIS ROUND AND DEAD: gcc-2.7.2-psx -O2 -G0 on this body is 85.84 pct (the unit's cdk preset is right); the
// hoisted-A8 form at case 96 INSTEAD of the AC-first inline one (80 rows - it fixes the load order and re-opens the chain
// mirror, so the inline spelling is the closer of the two there).
// The AC-first spellings inside cases 96 and 97 below are the #define's own expansion, kept inline because they sit in
// a longer expression; un-parking can replace them with BATTLE_SCRIPT_SLOT_INDEX(pSpriteData) / (pAnimSprite) verbatim.
// NO PERMUTER RUN THIS ROUND: six earlier runs on this body and its predecessors found only the round-676 pseudo merge.
/*
void func_800B3F04(SpriteData* pSpriteData, s32 mode, u8* pArgs) {
    u_long scratch[10];
    BattleScriptActorSlot* pSlot;
    SpriteData* pAnimSprite;
    SpriteDataI1* pBase;
    WorkListEntry* pWork;
    SpriteDirectionTransform* pTransform;
    BattleSoundBank* pBank;
    VECTOR vecA;
    VECTOR vecB;
    s16 scale;
    s32 stepSpeed;
    s32 gravityStep;
    s32 value;
    s32 targetX;
    s32 targetZ;
    s32 i;

    switch (mode) {
    case 107:
        func_800B3E04();
        break;
    case 106:
        g_BattleFrameDrawSuppressed = 1;
        g_BattleAudioFadeStarted = 0;
        SoundSetAudioManagerVolumeWithFade(g_BattleAudioManager, 0, 0x78);
        break;
    case 105:
        if (((u32)pSpriteData->flags_0xB0.flags >> 10) & 1) {
            SpriteSetAnimFile(pSpriteData, pSpriteData->pSpecialAnimFile);
            pSpriteData->flags_0xB0.flags |= 0x400;
        } else {
            SpriteSetAnimFile(pSpriteData, pSpriteData->pDefaultAnimFile);
            pSpriteData->flags_0xB0.flags &= ~0x400;
        }
        break;
    case 104:
        if ((s8)pSpriteData->flags_0xAC.bytes[3] < 0) {
            SpriteSetAnimFile(pSpriteData, pSpriteData->pSpecialAnimFile);
            pSpriteData->flags_0xB0.flags |= 0x400;
        } else {
            SpriteSetAnimFile(pSpriteData, pSpriteData->pDefaultAnimFile);
            pSpriteData->flags_0xB0.flags &= ~0x400;
        }
        break;
    case 102:
        D_800C3688 = 1;
        break;
    case 100:
        pSpriteData->flags_0xB0.flags |= 0x200;
    case 99:
        if ((s16)D_80059454 > 0x200) {
            pSpriteData->field_0x3A = D_80059454;
            pSpriteData->field_0x40 = (pSpriteData->field_0x40 & 0xFFFFE0FF) | 0x300;
            BATTLE_SCRIPT_FLAGS(pSpriteData) |= 0x10000000;
        }
        break;
    case 98: {
        u32 highBits = (u32)pSpriteData->flags_0xA8 >> 30;

        BattleAttachCommandRowEffect((((u32)pSpriteData->flags_0xAC.flags & 3) * 4) | highBits);
        break;
    }
    case 97: {
        BattleScriptActorSlot* pSlotBase;
        SpriteData* pAnimSprite;
        s32 posX;
        s32 gravityStep;
        s32 value;

        pAnimSprite = pSpriteData->pTargetEntitySprite;
        pSpriteData->position.y = (pSpriteData->groundY - 1) << 16;
        value = (s8)pArgs[0] * pSpriteData->scale / 0x1000;
        posX = ((BattleSpriteState*)pAnimSprite)->position.xWhole;
        pSlotBase = (BattleScriptActorSlot*)g_BattleStateWork;
        gravityStep = pSlotBase[(((u32)pAnimSprite->flags_0xAC.flags & 3) * 4) |
                                ((u32)pAnimSprite->flags_0xA8 >> 30)].x;
        if (posX == gravityStep) {
            if (!(((u32)pSpriteData->flags_0xAC.flags >> 2) & 1)) {
                value = -value;
            }
        } else if (posX < gravityStep) {
            value = -value;
        }
        targetX = ((BattleSpriteState*)pAnimSprite)->position.xWhole + value;
        pSpriteData->field_0xA0 = targetX;
        targetZ = ((BattleSpriteState*)pAnimSprite)->position.zWhole;
        pSpriteData->field_0xA4 = targetZ;
        pSpriteData->field_0xA2 = 0;
        BattleActorUpdateFallMotion(pSpriteData);
        break;
    }
    case 95:
        D_800C3564 = 1;
        break;
    case 96:
        D_800C3564 = ((((u32)pSpriteData->flags_0xAC.flags & 3) * 4) |
                      ((u32)pSpriteData->flags_0xA8 >> 30)) + 2;
        break;
    case 89:
        g_BattleScreenFadeBlocked = 0;
        break;
    case 90:
        g_BattleScreenFadeBlocked = 1;
        break;
    case 87:
        BattleSetBattleStateBit(1);
        break;
    case 88:
        BattleSetBattleStateBit(0);
        break;
    case 86: {
        BattleScriptActorSlot* pSlotBase;
        s32 slotIndex;
        u32 highBits;

        if (g_BattleActorArchiveReady != 0) {
            highBits = (u32)pSpriteData->flags_0xA8 >> 30;
            slotIndex = (((u32)pSpriteData->flags_0xAC.flags & 3) * 4) | highBits;
            pSlotBase = (BattleScriptActorSlot*)g_BattleStateWork;
            value = pSlotBase[slotIndex].unk6;
            if (value == 9) {
                value = 2;
            }
            if (value == 0xA) {
                value = 6;
            }
            if (value == 8) {
                value = 0xF;
            }
            if (((D_800C3626 >> BATTLE_SCRIPT_SLOT_INDEX(pSpriteData)) & 1) == 0) {
                D_800C3626 |= 1 << BATTLE_SCRIPT_SLOT_INDEX(pSpriteData);
                SoundPlaySoundEffectOnFreePair((value + 0x52) | (g_BattleSoundBankMain->bankId << 16));
            }
        }
        break;
    }
    case 84:
        func_801FC898();
        break;
    case 79:
        pBank = (BattleSoundBank*)pSpriteData->field_0x50;
        if (pBank != NULL) {
            SoundPlaySoundEffectOnLastPair(pArgs[0] | (pBank->bankId << 16));
        }
        break;
    case 82:
        pBank = (BattleSoundBank*)pSpriteData->field_0x50;
        if (pBank != NULL) {
            SoundPlaySoundEffectOnPair(pArgs[0] | (pBank->bankId << 16), pArgs[1]);
        }
        break;
    case 77:
        pBank = (BattleSoundBank*)pSpriteData->field_0x50;
        if (pBank != NULL) {
            SoundStopElementsById(pArgs[0] | (pBank->bankId << 16));
        }
        break;
    case 78:
        if (g_BattleSoundBankMain != NULL) {
            SoundStopElementsById(pArgs[0] | (g_BattleSoundBankMain->bankId << 16));
        }
        break;
    case 76:
        pSpriteData->field_0x40 |= 0x2;
        break;
    case 72:
        pSpriteData->field_0x40 |= 0x1;
        break;
    case 103:
        pSpriteData->animScriptWaitTimer++;
        vecA.vx = g_BattleAnimFrame.x - g_BattleSlotVectors.vx;
        vecA.vy = g_BattleAnimFrame.y - g_BattleSlotVectors.vy;
        vecA.vz = g_BattleAnimFrame.z - g_BattleSlotVectors.vz;
        Square0(&vecA, &vecA);
        vecB.vx = g_BattleAnimFrame.xB - g_BattleSlotVectorsB.vx;
        vecB.vy = g_BattleAnimFrame.yB - g_BattleSlotVectorsB.vy;
        vecB.vz = g_BattleAnimFrame.zB - g_BattleSlotVectorsB.vz;
        Square0(&vecB, &vecB);
        if (SquareRoot0(vecA.vx + vecA.vy + vecA.vz) < 4) {
            if (SquareRoot0(vecB.vx + vecB.vy + vecB.vz) < 4) {
                break;
            }
        }
        pSpriteData->pSpriteBytecode = (u8*)pSpriteData->pSpriteBytecode - 2;
        break;
    case 80:
        pSpriteData->animScriptWaitTimer++;
        if (g_BattleActorDelayCounter != 0) {
            g_BattleActorDelayCounter--;
            break;
        }
        pSpriteData->pSpriteBytecode = (u8*)pSpriteData->pSpriteBytecode - 2;
        break;
    case 70:
        func_800B61F8(pSpriteData, pArgs);
        g_BattleDelayCounter = 0;
        break;
    case 81:
        func_800B626C(pSpriteData, pArgs);
        break;
    case 71:
        func_800B62C8(pSpriteData, pArgs);
        break;
    case 68:
        if (g_DebugTable != -1) {
            D_800C3568 = pSpriteData;
        }
        break;
    case 69:
        if (g_DebugTable != -1) {
            D_800C3568 = NULL;
        }
        break;
    case 67:
        BATTLE_SCRIPT_FLAGS(pSpriteData) |= 0x80000000;
        break;
    case 62:
        BattleRemapActorModelId(pSpriteData);
        break;
    case 61:
        BattleScriptUploadSpriteFrame(pSpriteData);
        break;
    case 58:
        BattleScriptApplyRectParams(pSpriteData, pArgs);
        break;
    case 66:
        pSpriteData->flags_0xAC.flags &= ~0x20;
        break;
    case 56:
        BattleScriptLoadDataAtWordOffset(pSpriteData, pArgs);
        break;
    case 55:
        g_BattleActorArchiveLoadPending = 1;
        break;
    case 52:
        stepSpeed = (s8)pArgs[0] * 2;
        gravityStep = stepSpeed * pSpriteData->field_0x82 / 0x1000;
        gravityStep <<= 5;
        pSpriteData->gravity = gravityStep;
        pSpriteData->gravity = gravityStep * ((g_AnimScriptExtraTicks + 1) * (g_AnimScriptExtraTicks + 1));
        break;
    case 51:
        if (pSpriteData->pDefaultAnimFile != NULL) {
            SpritePlayAnimation(pSpriteData, pArgs[0]);
        }
        break;
    case 49:
        SetGeomOffset(0xA0, 0x70);
        break;
    case 50:
        SetGeomOffset(0xA0, 0xA4);
        break;
    case 48:
        pBase = pSpriteData->pBase;
        if (pBase != NULL) {
            if ((pSpriteData->field_0x3C_0 & 3) == 1) {
                if (pBase->pDirTransforms != NULL) {
                    pBase->offsetY =
                        ((BattleDirectionTransform*)pSpriteData->pBase->pDirTransforms)[pArgs[0]].translationY;
                    pSpriteData->pBase->offsetX =
                        ((BattleDirectionTransform*)pSpriteData->pBase->pDirTransforms)[pArgs[0]].translationX;
                }
            }
        }
        break;
    case 47:
        BattleSetPendingCommand(pSpriteData);
        break;
    case 44:
        BattleSetTaskCallback(pSpriteData, pArgs);
        break;
    case 39:
        BattleScriptOffsetFrameCluts(pSpriteData, pArgs);
        break;
    case 38:
        BattleScriptPlaySpriteAnimation(pSpriteData, pArgs);
        break;
    case 40:
        stepSpeed = (s8)pArgs[0] * 0x10;
        pSpriteData->step.x = stepSpeed * pSpriteData->field_0x82 / 0x1000 << 8;
        break;
    case 41:
        stepSpeed = (s8)pArgs[0] * 0x10;
        pSpriteData->step.x += stepSpeed * pSpriteData->field_0x82 / 0x1000 << 8;
        break;
    case 33:
        stepSpeed = (s8)pArgs[0] * 0x10;
        pSpriteData->step.z = stepSpeed * pSpriteData->field_0x82 / 0x1000 << 12;
        break;
    case 34:
        stepSpeed = (s8)pArgs[0] * 0x10;
        pSpriteData->step.z += stepSpeed * pSpriteData->field_0x82 / 0x1000 << 8;
        break;
    case 42:
        stepSpeed = (s8)pArgs[0] * 0x10;
        pSpriteData->step.y = stepSpeed * pSpriteData->field_0x82 / 0x1000 << 12;
        break;
    case 43:
        stepSpeed = (s8)pArgs[0] * 0x10;
        pSpriteData->step.y += stepSpeed * pSpriteData->field_0x82 / 0x1000 << 8;
        break;
    case 31:
        BATTLE_SCRIPT_FLAGS(pSpriteData) &= ~0x4000000;
        BattleActorUpdateGroundHeightAndTriangle(pSpriteData);
        break;
    case 63:
        BATTLE_SCRIPT_FLAGS(pSpriteData) |= 0x4000000;
        break;
    case 59:
        BATTLE_SCRIPT_FLAGS(pSpriteData) |= 0x20000000;
        break;
    case 60:
        BATTLE_SCRIPT_FLAGS(pSpriteData) &= ~0x20000000;
        break;
    case 53:
        BATTLE_SCRIPT_FLAGS(pSpriteData) |= 0x8000000;
        break;
    case 54:
        BATTLE_SCRIPT_FLAGS(pSpriteData) &= ~0x8000000;
        break;
    case 35:
        BattleActorFaceTarget(pSpriteData, pArgs);
        break;
    case 64:
        func_800B65B0(pSpriteData, pArgs);
        break;
    case 28:
        BattleActorSetDirectionTowardPosition(pSpriteData, pArgs);
        break;
    case 27:
        BattleActorCopyVectorFromSource(pSpriteData, pArgs);
        break;
    case 26:
        WorkListsRemoveEntriesForData(pSpriteData->field_0x6C);
        break;
    case 45:
        BattleScriptLoadFixed3(pSpriteData, pArgs);
        break;
    case 46:
        BattleReadScriptHalfwords3(&pSpriteData->field_0xA0, pArgs);
        break;
    case 91:
        BattleReadScriptHalfwords3((s16*)((u8*)pSpriteData->pBase + 0x44), pArgs);
        break;
    case 92:
        BattleReadScriptHalfwords3((s16*)((u8*)pSpriteData->pBase + 0x4C), pArgs);
        break;
    case 93:
        BattleScriptAddHalfwords3((s16*)((u8*)pSpriteData->pBase + 0x44), pArgs);
        break;
    case 94:
        BattleScriptAddHalfwords3((s16*)((u8*)pSpriteData->pBase + 0x4C), pArgs);
        break;
    case 29:
        BattleScriptCall8001FC4C4WithActorState(pSpriteData, pArgs);
        break;
    case 25:
        BattleScriptCall8001FC53CWithScaledBytes(pSpriteData, pArgs);
        break;
    case 24:
        BattleMoveScreenImageToVram(pSpriteData, pArgs);
        break;
    case 23:
        scale = (s8)pArgs[0] * 4;
        pSpriteData->step.x = pSpriteData->step.x * scale / 0x100;
        pSpriteData->step.y = pSpriteData->step.y * scale / 0x100;
        pSpriteData->step.z = pSpriteData->step.z * scale / 0x100;
        break;
    case 22:
        BATTLE_SCRIPT_FLAGS(pSpriteData) |= 0x2000000;
        break;
    case 21:
        BATTLE_SCRIPT_FLAGS(pSpriteData) |= 0x1000000;
        break;
    case 17:
        D_800C3664 = 1;
        break;
    case 18:
        g_BattleSlotDrawSuppressed = 1;
        D_800C3CAC = g_BattleStateWork[0xB88];
        D_800C3CB0[0] = g_BattleStateWork[0xB89];
        D_800C3CB0[1] = g_BattleStateWork[0xB8A];
        D_800C3CB0[2] = g_BattleStateWork[0xB8B];
        g_BattleStateWork[0x4BF8] = 1;
        g_BattleStateWork[0xB88] = 1;
        g_BattleStateWork[0xB89] = 0;
        g_BattleStateWork[0x4BF9] = 0;
        g_BattleStateWork[0xB8A] = 0;
        g_BattleStateWork[0x4BFA] = 0;
        g_BattleStateWork[0xB8B] = 0;
        g_BattleStateWork[0x4BFB] = 0;
        break;
    case 19:
        D_800C3664 = 0;
        break;
    case 20:
        g_BattleSlotDrawSuppressed = 0;
        g_BattleStateWork[0x4BF8] = D_800C3CAC;
        g_BattleStateWork[0xB88] = D_800C3CAC;
        g_BattleStateWork[0xB89] = D_800C3CB0[0];
        g_BattleStateWork[0x4BF9] = D_800C3CB0[0];
        g_BattleStateWork[0xB8A] = D_800C3CB0[1];
        g_BattleStateWork[0x4BFA] = D_800C3CB0[1];
        g_BattleStateWork[0xB8B] = D_800C3CB0[2];
        g_BattleStateWork[0x4BFB] = D_800C3CB0[2];
        break;
    case 16:
        pSpriteData->position.x = g_BattleSlotVectorsB.vx << 16;
        pSpriteData->position.y = g_BattleSlotVectorsB.vy << 16;
        pSpriteData->position.z = g_BattleSlotVectorsB.vz << 16;
        break;
    case 83:
        pSpriteData->flags_0xAC.flags &= ~0x8;
        pSpriteData->flags_0xAC.flags &= ~0x4;
        BATTLE_SCRIPT_FLAGS(pSpriteData) &= ~0x8;
        BATTLE_SCRIPT_FLAGS(pSpriteData) &= ~0x10;
        break;
    case 15:
        pSpriteData->flags_0xAC.flags &= ~0x8;
        pSpriteData->flags_0xAC.flags &= ~0x4;
        BATTLE_SCRIPT_FLAGS(pSpriteData) &= ~0x8;
        BATTLE_SCRIPT_FLAGS(pSpriteData) &= ~0x10;
        SpriteSetDirection(pSpriteData, 0);
        break;
    case 14:
        SpriteSetDirection(pSpriteData, (s8)pArgs[0] << 4);
        break;
    case 13:
        BattleActorRotateVectorZ(pSpriteData, pArgs);
        break;
    case 10:
        BattleSetRotationZFromVelocity(pSpriteData, pArgs);
        break;
    case 11:
        BattleSetRotationXFromVelocity(pSpriteData, pArgs);
        break;
    case 73:
        pBase = pSpriteData->pBase;
        if (pBase != NULL) {
            pBase->rotation.x = pBase->rotation.x + (s8)pArgs[0];
            BATTLE_SCRIPT_FLAGS(pSpriteData) |= 0x10000000;
        }
        break;
    case 74:
        pBase = pSpriteData->pBase;
        if (pBase != NULL) {
            pBase->rotation.y = pBase->rotation.y + (s8)pArgs[0];
            BATTLE_SCRIPT_FLAGS(pSpriteData) |= 0x10000000;
        }
        break;
    case 75:
        pBase = pSpriteData->pBase;
        if (pBase != NULL) {
            pBase->rotation.z = pBase->rotation.z + (s8)pArgs[0];
            BATTLE_SCRIPT_FLAGS(pSpriteData) |= 0x10000000;
        }
        break;
    case 12:
        BattleSetRotationFromVelocity(pSpriteData, pArgs);
        break;
    case 9:
        pSpriteData->direction += 0x800;
        pSpriteData->step.x = -pSpriteData->step.x;
        pSpriteData->step.y = -pSpriteData->step.y;
        pSpriteData->step.z = -pSpriteData->step.z;
        break;
    case 1:
        SpriteEnsureDirTransforms(pSpriteData);
        BattleCreateDirectionTransformTask(pSpriteData, AnimScriptResolveVariablePointer(pSpriteData, pArgs));
        break;
    case 36:
        func_801FC7B0(pSpriteData, pArgs);
        break;
    case 37:
        func_801FC6FC(pSpriteData, pArgs);
        break;
    case 2:
        pWork = TimerWorkListFindEntryForDataAndCallback(pSpriteData->field_0x6C, BattleUpdateDirectionTransformTask);
        if (pWork != NULL) {
            pWork->onFreeCallback(pWork);
        }
        break;
    case 3:
        BattleCreateSpriteFollowTask(pSpriteData, pArgs);
        break;
    case 4:
        while ((pWork = TimerWorkListFindEntryByCallback(BattleUpdateSpriteFollowTask)) != NULL) {
            pWork->onFreeCallback(pWork);
        }
        break;
    case 30:
        BattleSetLinkedSpriteDrawWorkCallback(pSpriteData, pArgs);
        break;
    case 32:
        BattleStartSpriteMotionTask(pSpriteData);
        break;
    case 5:
        BattleSetSpriteDrawWorkCallback(pSpriteData, pArgs);
        break;
    case 6:
        pAnimSprite = D_800C3E1C;
        goto animTask;
    case 85:
        BattleBeginAnimTask((1 << BATTLE_SCRIPT_SLOT_INDEX(D_800C3E1C)) | g_BattleActorSlotMask);
        break;
    case 7:
        pAnimSprite = pSpriteData->pTargetEntitySprite;
    animTask:
        BattleBeginAnimTask(1 << BATTLE_SCRIPT_SLOT_INDEX(pAnimSprite));
        break;
    case 101:
        BattleBeginAnimTask(g_BattleActorSlotMask);
        break;
    case 65:
        BattleBeginAnimTask((1 << BATTLE_SCRIPT_SLOT_INDEX(D_800C3E1C)) |
                            (1 << BATTLE_SCRIPT_SLOT_INDEX((SpriteData*)pSpriteData->pTargetEntitySprite)));
        break;
    case 8:
        pSpriteData->field_0x40 |= 0x80000;
        BattleClearRecordTable8(pSpriteData, pArgs);
        break;
    case 57:
        break;
    }
}*/
INCLUDE_ASM("asm/battle/nonmatchings/main/misc27", func_800B3F04);














// Uploads the current frame's texture and CLUT into the sprite's own slots: the
// 8x8 tile at the frame descriptor's texture-page rectangle goes to (0x3F0,0x1F0)
// and its CLUT to (0x3F0,0x1EE).
void BattleScriptUploadSpriteFrame(SpriteData* pSpriteData) {
    RECT rect;
    SpriteFrameData* pFrame;
    s16 texPage;
    s16 clut;

    pFrame = pSpriteData->pBase->pCurRenderFramesData;
    texPage = pFrame->texPage;
    rect.x = (pFrame->texX >> 2) + ((texPage & 0xF) << 6);
    rect.y = pFrame->texY + ((texPage << 4) & 0x100);
    rect.w = 8;
    rect.h = 8;
    MoveImage(&rect, BATTLE_FRAME_VRAM_X, BATTLE_FRAME_TEXPAGE_VRAM_Y);
    clut = pFrame->clutID;
    rect.w = 0x10;
    rect.h = 1;
    rect.x = clut & 0x3F;
    rect.y = (clut >> 6) & 0x1FF;
    MoveImage(&rect, BATTLE_FRAME_VRAM_X, BATTLE_FRAME_CLUT_VRAM_Y);
}

void BattleSetActorDirectionMatrix(SpriteData* pSpriteData, s32 index, MATRIX* pMatrix) {
    BattleDirectionTransform* pTransform;
    SVECTOR rot;
    s32 x;
    s32 y;
    s16 scale;

    if (pSpriteData->pBase == NULL) {
        return;
    }
    pTransform = (BattleDirectionTransform*)(index * sizeof(BattleDirectionTransform) +
                                             (mem_addr)pSpriteData->pBase->pDirTransforms);
    y = pTransform->translationY;
    x = pTransform->translationX;
    if (((u32)pSpriteData->flags_0xAC.flags >> 2) & 1) {
        x = -x;
    }
    scale = pSpriteData->scale;
    y = (y * scale) / 0x1000;
    x = (x * scale) / 0x1000;
    rot.vx = pTransform->rotationX;
    rot.vy = ((BattleDirectionTransform*)pSpriteData->pBase->pDirTransforms)[index].rotationY;
    rot.vz = ((BattleDirectionTransform*)pSpriteData->pBase->pDirTransforms)[index].rotationZ;
    RotMatrix(&rot, pMatrix);
    pMatrix->t[0] = pSpriteData->pBase->transformMatrix.t[0] + x;
    pMatrix->t[1] = pSpriteData->pBase->transformMatrix.t[1] + y;
    pMatrix->t[2] = pSpriteData->pBase->transformMatrix.t[2];
    SetMulMatrix(pMatrix, &pSpriteData->pBase->transformMatrix);
}
// PARKED 94.64% at retail's exact 220 bytes / 55 insns (XenoBattleTailCdk0). The
// single residual is the two induction pointers' REGISTER HAND-OUT: retail is
// 'addu t0,a1,zero' (x base = a copy of pOut) hoisted into the FIRST guard's delay
// slot plus 'addiu a1,a1,4' in the preheader (y/z base = pOut + 4, in the
// parameter's own register), and every spelling gets the MIRROR (x base coalesced
// onto $a1, y/z base 'addiu t0,a1,4') because coalescing the bare copy is one
// instruction cheaper.
// Measured on the honest body, all at 220 B / 55 insns / 94.64: the pX/pYz pair in
// BOTH assignment orders (swapping the two statements changes nothing), and a third
// pointer 'SVECTOR* pDst = pOut;' that both bases are cast from (pDst merges back
// into $a1, same mirror).
// Earlier, per levers.md [e-a-derived-base-beats-a-copy-of-the-parameter]: seven
// spellings dead, including pX = pYz - 2, pYz = pX + 2, an SVECTOR* walker beside
// s16* pYz, and the pOut[i].vx/vy/vz struct form (84.84 / 216 B). Assigning one
// pointer before the guards and the other after reads 96.45 but 216 B - the +4
// folds into a guard's delay slot and $a1 is never copied, so it cannot link. An
// older park (pYz = pOut; pX = pYz - 2) read 95.27 but was WRONG CODE: it stores
// before the array.
// The y/z base at +4 with the y access at -2 is gcc's own base choice for that pair
// (it anchors on &vz); the only difference left is which pseudo keeps $a1. Below
// 99%, so no permuter run.
// Round 627 addendum (all measured live this round, XenoBattleTailCdk0): the residual is NOT reachable by adding a pseudo or by a block boundary. (a) the park's own body re-measured 94.64 / 220 B / 55 insns; (b) the x store written as the subscript 'pOut[i].vx = x' instead of the pX pointer (i++) is 91.00 / 220 (same mirror, stores also sink below the i++), the y/z pair as subscripts 'pOut[i].vy/vz' with pX as the walker is 90.29 / 220 (gcc emits the copy for the +4 base - 'move a3,a1' - and still keeps the identity on $a1); (c) an empty 'do {} while (0);' between the two pointer inits is deleted before local-alloc (byte-identical 94.64); (d) pYz assigned before the guards with pX after is the known 96.45 / 216 B shape (+4 folds into the first guard's delay slot, $a1 never copied); (e) preset confirmed: gcc-2.6.0 73.07, plain gcc-2.7.2 with --gp -G0 compile-fails. The mechanism is named now: with -fschedule-insns the '+4' addiu reaches local-alloc BEFORE the identity copy, so combine_regs coalesces the identity onto $a1 (its source dies at the addiu) and the +4 base gets the fresh register; retail needs the copy first, which no source order survives because sched1 runs before local-alloc. Below 99%, so no permuter run.
// Round 661 addendum (four more dead spellings, re-measured live on this body): the
// two DECLARATIONS in the opposite order (byte-identical 94.64, so pseudo uid is not
// the axis), the pair moved into the for-init clause - 'for (i = 0, pX = (s16*)pOut,
// pYz = (s16*)pOut + 2; i != 5;)' - is 94.18 / 220 B / 20 differing lines, and the
// bare copy 'pX = (s16*)pOut;' placed BEFORE the first guard, BETWEEN the first and
// second guard, and (as parked) after all three all compile BYTE-IDENTICALLY to the
// parked mirror. So the copy's block position is not the axis either: gcc merges the
// identity copy into $a1's qty in every one of those blocks, which is why retail's
// surviving 'move t0,a1' cannot be spelled - the merge, not the schedule, is what
// deletes it. Left a stub.
// Round 670 addendum (re-measured live): the parked body is still 94.64 / 220 B / 55 insns with 14 differing lines. Two more spellings tried and dead, both byte-identical to the park: BOTH pointer inits before the three guards with pYz first (96.45 / 216 B - the +4 folds into a guard delay slot and $a1 is never copied, 4 bytes short so it cannot link), and the yz base derived FROM the x walker, 'pYz = (s16*)pX + 2' (94.64 / 220 B). The conclusion is now precise: a copy is only materialised when the +4 pseudo takes $a1 FIRST and pOut dies at that addiu, so the copy must precede the addiu in the RTL stream; every source order tried in rounds 627, 661 and 670 lets combine_regs merge the identity into $a1 instead. Below 99%, so no permuter run.
/*
void func_800B50D4(SpriteData* pSpriteData, SVECTOR* pOut) {
    s16* pX;
    s16* pYz;
    s32 i;
    s32 x;
    s32 y;
    s16 scale;
    BattleDirectionTransform* pTransform;

    if ((pSpriteData->field_0x3C_0 & 3) != 1) {
        return;
    }
    if (pSpriteData->pBase == NULL) {
        return;
    }
    if (pSpriteData->pBase->pDirTransforms == NULL) {
        return;
    }
    pX = (s16*)pOut;
    pYz = (s16*)pOut + 2;
    for (i = 0; i != BATTLE_TRAIL_SEGMENTS;) {
        pTransform = (BattleDirectionTransform*)(D_800C356C[i] * sizeof(BattleDirectionTransform) + (mem_addr)pSpriteData->pBase->pDirTransforms);
        x = pTransform->translationX;
        y = pTransform->translationY;
        if (((u32)pSpriteData->flags_0xAC.flags >> 2) & 1) {
            x = -x;
        }
        scale = pSpriteData->scale;
        x = (x * scale) / 0x2000;
        y = (y * scale) / 0x2000;
        i++;
        pX[0] = x;
        pYz[-1] = y;
        pYz[0] = 0;
        pYz += 4;
        pX += 4;
    }
}*/
INCLUDE_ASM("asm/battle/nonmatchings/main/misc27", func_800B50D4);








// The far screen edge of the last trail quad, which is the near edge of the next one:
// two screen pairs, one per corner of that edge.
extern u16 g_BattleTrailEdgeX0;
extern u16 g_BattleTrailEdgeY0;
extern u16 g_BattleTrailEdgeX1;
extern u16 g_BattleTrailEdgeY1;

// The trail's segment counter: the depth stagger and the texture column the quad
// samples are both taken from it, the column from its low byte.
typedef union {
    /* 0x0 */ s32 count;
    /* 0x0 */ u8 bytes[4];
} BattleTrailSegmentCount;

extern BattleTrailSegmentCount D_800D2FCC;

// The trail's per-segment renderer: one LINE_F2 for the segment and one textured POLY_FT4
// for the ribbon quad, whose far corners it leaves in g_BattleTrailEdge* for the next call.
// Three spellings below are load-bearing, not style - each one is the only shape whose
// register allocation matches (the unit is -G0 cdk with instruction scheduling on):
// - `count` is read into a local before the clut store, which is what puts the count in v1
//   and the clut value in the bnez delay slot;
// - `clut` and the two edges are named locals stored after the rgb group, not inline calls;
// - xEdge and yEdge are computed in two statements (sin/cos, then the 8192 scale).
void BattleDrawTrailSegment(VECTOR* pFrom, VECTOR* pTo) {
    LINE_F2* pLine;
    POLY_FT4* pQuad;
    SVECTOR from;
    SVECTOR to;
    long sxy2;  // RotTransPers3's third screen pair, which this quad does not use;
    long flags; // it is also the depth output, so the same slot is passed twice
    s32 abr;
    s32 depth;
    s32 angle;
    s32 dy;
    s32 dx;
    s32 yEdge;
    s32 xEdge;
    s32 radius;
    u16 clut;
    s32 count;
    u8* pLineBuf;
    u8* pQuadBuf;

    if (pFrom->vx == pTo->vx && pFrom->vy == pTo->vy && pFrom->vz == pTo->vz) {
        return;
    }
    from.vx = (u16)pFrom->vx;
    from.vy = (u16)pFrom->vy;
    from.vz = (u16)pFrom->vz;
    to.vx = (u16)pTo->vx;
    to.vy = (u16)pTo->vy;
    to.vz = (u16)pTo->vz;
    pLineBuf = g_GfxCurWorkBuffer;
    if (pLineBuf + sizeof(LINE_F2) >= g_GfxCurWorkBufferEnd) {
        return;
    }
    pLine = (LINE_F2*)pLineBuf;
    g_GfxCurWorkBuffer = pLineBuf + sizeof(LINE_F2);
    SetLineF2(pLine);
    abr = D_800C3D4C[0];
    if (abr != 0) {
        abr--;
        SetSemiTrans(pLine, 1);
    } else {
        SetSemiTrans(pLine, 0);
    }
    pLine->r0 = 0xF0;
    pLine->g0 = 0xF0;
    pLine->b0 = 0xF0;
    if (D_800D2FD8[D_800D2FCC.count / 8] != 0) {
        depth = 2;
    } else {
        depth = -2;
    }
    depth += D_800D3334[0];
    RotTransPers3(&from, &to, &from, (long*)&pLine->x0, (long*)&pLine->x1, &sxy2, &sxy2, &flags);
    if ((u32)(depth - 1) >= BATTLE_TRAIL_OT_DEPTH_MAX) {
        return;
    }
    radius = D_800C3E9C[0];
    dx = pLine->x1 - pLine->x0;
    dy = pLine->y1 - pLine->y0;
    angle = ratan2(dy, dx) + 0x400;
    xEdge = rsin(angle);
    xEdge = (xEdge * radius) / 0x2000;
    yEdge = rcos(angle);
    yEdge = (yEdge * radius) / 0x2000;
    pQuadBuf = g_GfxCurWorkBuffer;
    if (pQuadBuf + sizeof(POLY_FT4) >= g_GfxCurWorkBufferEnd) {
        return;
    }
    pQuad = (POLY_FT4*)pQuadBuf;
    g_GfxCurWorkBuffer = pQuadBuf + sizeof(POLY_FT4);
    SetPolyFT4(pQuad);
    SetShadeTex(pQuad, 1);
    pQuad->u0 = (D_800D2FCC.bytes[0] & 7) - 0x40;
    pQuad->v0 = 0xF0;
    pQuad->u1 = (D_800D2FCC.bytes[0] & 7) - 0x3F;
    pQuad->v1 = 0xF0;
    pQuad->u2 = (D_800D2FCC.bytes[0] & 7) - 0x40;
    pQuad->v2 = 0xF7;
    pQuad->u3 = (D_800D2FCC.bytes[0] & 7) - 0x3F;
    pQuad->v3 = 0xF7;
    pQuad->tpage = GetTPage(0, abr, BATTLE_FRAME_VRAM_X, BATTLE_FRAME_TEXPAGE_VRAM_Y);
    clut = GetClut(BATTLE_FRAME_VRAM_X, BATTLE_FRAME_CLUT_VRAM_Y);
    pQuad->r0 = 0xF0;
    pQuad->g0 = 0xF0;
    pQuad->b0 = 0xF0;
    count = D_800D2FCC.count;
    pQuad->clut = clut;
    if (count == 0) {
        pQuad->x0 = (u16)pLine->x0 - xEdge;
        pQuad->y0 = (u16)pLine->y0 - yEdge;
        pQuad->x1 = (u16)pLine->x0 + xEdge;
        pQuad->y1 = (u16)pLine->y0 + yEdge;
    } else {
        pQuad->x0 = g_BattleTrailEdgeX0;
        pQuad->y0 = g_BattleTrailEdgeY0;
        pQuad->x1 = g_BattleTrailEdgeX1;
        pQuad->y1 = g_BattleTrailEdgeY1;
    }
    pQuad->x2 = (u16)pLine->x1 - xEdge;
    g_BattleTrailEdgeX0 = pQuad->x2;
    pQuad->y2 = (u16)pLine->y1 - yEdge;
    g_BattleTrailEdgeY0 = pQuad->y2;
    pQuad->x3 = (u16)pLine->x1 + xEdge;
    g_BattleTrailEdgeX1 = pQuad->x3;
    pQuad->y3 = (u16)pLine->y1 + yEdge;
    g_BattleTrailEdgeY1 = pQuad->y3;
    AddPrim(&g_GfxCurOT[depth], pQuad);
    D_800D2FCC.count++;
}



// The trail renderer's per-frame tick: it publishes the direction-transform task's state
// through the four globals the trail quads read back, re-fills the cached corners when the
// sprite's animation frame changed, and lerps the last four corners halfway to the target.
// The head reads the two sprite halfwords BEFORE the first store on purpose - cdk's
// scheduler only keeps them above it when the source reads them there.
void BattleUpdateDirectionTransformTask(WorkListEntry* pWork) {
    BattleDirectionTask* pTask;
    SpriteData* pSpriteData;
    u16 radius;
    u16 field2e;
    u32 frame;
    u32 curFrame;
    s32 mode;
    s32 i;

    pTask = pWork->pTask;
    pSpriteData = pTask->pSpriteData;
    D_800D2FD8 = pTask->pArgs;
    radius = pTask->radius;
    // Both halfwords are read unsigned: the struct declares them s16, retail uses `lhu`.
    field2e = *(u16*)&pSpriteData->field_0x2e;
    frame = *(u16*)&pSpriteData->curSpriteFrame;
    D_800C3E9C[0] = radius;
    D_800C3D4C[0] = pTask->semiTrans;
    curFrame = pTask->curSpriteFrame;
    D_800D3334[0] = field2e;
    if (frame != curFrame) {
        pTask->curSpriteFrame = frame;
        func_800B50D4(pSpriteData, pTask->targetPos);
    }
    for (i = 1; i != BATTLE_TRAIL_SEGMENTS; i++) {
        pTask->curPos[i].vx = pTask->curPos[i].vx + (pTask->targetPos[i].vx - pTask->curPos[i].vx) / 2;
        pTask->curPos[i].vy = pTask->curPos[i].vy + (pTask->targetPos[i].vy - pTask->curPos[i].vy) / 2;
        pTask->curPos[i].vz = pTask->curPos[i].vz + (pTask->targetPos[i].vz - pTask->curPos[i].vz) / 2;
    }
    pTask->curPos[0].vx = pTask->targetPos[0].vx;
    pTask->curPos[0].vy = pTask->targetPos[0].vy;
    pTask->curPos[0].vz = pTask->targetPos[0].vz;
    if (pTask->animId == (s8)pTask->pSpriteData->flags_0xAC.bytes[3]) {
        mode = ((u32)pTask->pSpriteData->flags_0xA8 >> 28) & 3;
        if (mode != 0) {
            if (mode != 1) {
                return;
            }
        }
    }
    pTask->timerTask.onFreeCallback(pTask);
}


void BattleProcessDirectionTransformTask(WorkListEntry* pWork) {
    BattleDirectionTask* pTask;

    pTask = pWork->pTask;
    func_8001E148(pTask->pSpriteData);
    BattleEmitTrailSegments(BATTLE_TRAIL_SEGMENTS, pTask->curPos, BattleDrawTrailSegment);
}

void BattleCreateDirectionTransformTask(SpriteData* pSpriteData, u8* pArgs) {
    BattleDirectionTask* pTask;

    pTask = WorkListsAddTasks(sizeof(BattleDirectionTask), pSpriteData->field_0x6C, BattleUpdateDirectionTransformTask,
                              BattleProcessDirectionTransformTask, NULL);
    pTask->pSpriteData = pSpriteData;
    // Read as unsigned: curSpriteFrame is s16 in the struct but -1 is a valid frame
    pTask->curSpriteFrame = *(u16*)&pSpriteData->curSpriteFrame;
    pTask->animId = *(s8*)((u8*)pSpriteData + 0xAF);
    pTask->pArgs = pArgs;
    pTask->semiTrans = *(u8*)((u8*)pSpriteData + 0x3C) >> 5;
    if (pArgs[0] == 0) {
        pTask->radius = BATTLE_TRAIL_RADIUS_DEFAULT;
    } else {
        pTask->radius = pArgs[0];
    }
    func_800B50D4(pSpriteData, pTask->curPos);
    func_800B50D4(pSpriteData, pTask->targetPos);
}
long BattleSpriteDistanceToTarget(BattleSpriteState* pSprite) {
    VECTOR v;
    VECTOR out;

    v.vx = pSprite->targetPosition.x - pSprite->position.xWhole;
    v.vy = pSprite->targetPosition.y - pSprite->position.yWhole;
    v.vz = pSprite->targetPosition.z - pSprite->position.zWhole;
    Square0(&v, &out);
    return SquareRoot0(out.vx + out.vz + out.vy);
}
