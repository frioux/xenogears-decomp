#include "common.h"
#include "psyq/libgpu.h"
#include "psyq/inline_c.h"

#define BATTLE_SPU_ADDR_BASE 0x60000
#define BATTLE_SOUND_ID_NONE 0xFF
// The battle sound slots g_BattleSoundSlots holds, one element pair apiece.
#define BATTLE_SOUND_SLOT_COUNT 4
// What a slot's frame timer saturates at: BattleIncrementSoundSlotTimers stops it here.
#define BATTLE_SOUND_SLOT_TIMER_MAX 0xFFFF
// A slot's volume falls linearly from full at distance 0 to silence at this GTE
// depth, and a floor keeps it audible once the depth has gone past it.
#define BATTLE_SOUND_DEPTH_MAX 0x3000
#define BATTLE_SOUND_VOLUME_MIN 40
// An element's volume and pan are 7-bit levels: SoundSetElementVolumeByIndex and
// SoundSetElementPanByIndex shift them left 8, and pan is centred mid-range.
#define SPU_VOL_MAX 0x7F
#define SPU_PAN_MAX 0x7F
#define SPU_PAN_CENTER 0x40
// Half turn of the 12-bit angle space the actor's facing offset starts at.
#define BATTLE_ANGLE_HALF_TURN 0x800 // same define as battle/misc3.c and battle/misc4.c; battle actor.h is not includable here
// Denominator of a 0..255 gauge fraction (src/battling/main/misc2.c's BATTLE_GAUGE_FRACTION_SCALE).
#define BATTLE_GAUGE_FRACTION_SCALE 255 // same define as battle/misc2.c; battle actor.h is not includable here
// The framebuffer the effect image and the projected sound sprites are measured against.
#define BATTLE_SCREEN_WIDTH 320
// Where the effect image sits in VRAM: LoadImage uploads the rect there and the
// prim's tpage names the same page.
#define BATTLE_EFFECT_IMAGE_VRAM_X 0x140
#define BATTLE_EFFECT_IMAGE_VRAM_Y 0x100
// The battle effect image quad spans the whole screen (0x140 x 0xDA) and its
// texture points run up to (0x6F, 0x2A).
#define BATTLE_EFFECT_QUAD_WIDTH 0x140
#define BATTLE_EFFECT_QUAD_HEIGHT 0xDA
#define BATTLE_EFFECT_TEX_U_MAX 0x6F
#define BATTLE_EFFECT_TEX_V_MAX 0x2A
// The shade the effect is drawn at when it is not tinted: the quad is then drawn
// as a raw texture (bit 0 of the primitive code) instead of a coloured one.
#define BATTLE_EFFECT_SHADE_NEUTRAL 0x80

// pWork->delay counts down one per frame before the AI state handler runs again, so
// a handler's pause is this many frames: the message handlers wait a second, the
// random facing ones half of it, and their rolls add BATTLE_ACTION_DELAY_MIN on top.
#define BATTLE_ACTION_DELAY_LONG 60
#define BATTLE_ACTION_DELAY_SHORT 30
#define BATTLE_ACTION_DELAY_MIN 10

// gcc 2.7.2 does not merge adjacent byte/halfword stores, so the effect prim
// fields are written as the word stores its object has (the helpers
// src/battling/main/misc10.c uses for its own prims).
#define BattleSetXY0Fast(p, _x0, _y0) *(s32*)&(p)->x0 = (_x0) | ((_y0) << 0x10)
#define BattleSetXY1Fast(p, _x1, _y1) *(s32*)&(p)->x1 = (_x1) | ((_y1) << 0x10)
#define BattleSetXY2Fast(p, _x2, _y2) *(s32*)&(p)->x2 = (_x2) | ((_y2) << 0x10)
#define BattleSetXY3Fast(p, _x3, _y3) *(s32*)&(p)->x3 = (_x3) | ((_y3) << 0x10)
#define BattleSetWHFast(p, _w, _h) *(s32*)&(p)->w = (_w) | ((_h) << 0x10)
#define BattleSetUV0Fast(p, _u0, _v0) *(u16*)&(p)->u0 = (_u0) | ((_v0) << 0x8)
#define BattleSetUV1Fast(p, _u1, _v1) *(u16*)&(p)->u1 = (_u1) | ((_v1) << 0x8)
#define BattleSetUV2Fast(p, _u2, _v2) *(u16*)&(p)->u2 = (_u2) | ((_v2) << 0x8)
#define BattleSetUV3Fast(p, _u3, _v3) *(u16*)&(p)->u3 = (_u3) | ((_v3) << 0x8)
#define BattleSetRGBCFast(p, _r0, _g0, _b0, _code) \
    *(s32*)&(p)->r0 = (_r0) | ((_g0) << 0x8) | ((_b0) << 0x10) | ((_code) << 0x18)

// volatile: retail schedules this load after the argument setup, not before it.
extern volatile s32 g_SpuChannelMask;
extern s32 g_BattleEffectGrid;
extern s32 g_BattleEffectGridNext;
extern u_long* g_BattleEffectImage;
extern s32 g_BattleActorDistance2D;
extern u8 g_BattleAiAppliedBehaviorLevel;
extern u8 g_BattleDrawBufferIndex;
extern POLY_FT4 g_BattleEffectPolys[2];
extern TILE g_BattleEffectTiles[2];
extern DR_MODE g_BattleEffectDrawModes[2];
extern u8 g_BattleAiBehaviorLevel;
extern u8 g_BattlePlayer2ComControlled;

// The four-word sound data block a slot owns (a position, per
// BattleUpdateSoundSlotPositions) and that BattleAcquireSoundSlot copies in.
typedef struct {
    /* 0x0 */ u32 w[4];
} BattleSoundData; // Size: 0x10

typedef struct {
    /* 0x00 */ u8 soundId;
    /* 0x01 */ u8 active;
    /* 0x02 */ u8 elementIndex;
    /* 0x03 */ u8 flags;
    /* 0x04 */ u16 timer;
    /* 0x06 */ u16 pad6;
    /* 0x08 */ u32 spuAddr;
    /* 0x0C */ u32 elementMask;
    /* 0x10 */ BattleSoundData data;
    /* 0x20 */ u32* pData;
} BattleSlot; // Size: 0x24

struct BattleActor;

// The flags word at +0x2C of a BattleWork (see src/battling/main/misc18.c).
typedef union {
    /* 0x0 */ u32 flags;
    /* 0x0 */ struct {
        /* 0x0 */ u32 random : 8;
        /* 0x0 */ u32 unk2C_8 : 1;
        /* 0x0 */ u32 unk2C_9 : 1;
        /* 0x0 */ u32 unk2C_10 : 1;
        /* 0x0 */ u32 unk2C_11 : 1;
        /* 0x0 */ u32 unk2C_12 : 1;
        /* 0x0 */ u32 unk2C_13 : 1;
        /* 0x0 */ u32 pad2C : 18;
    } bits;
    /* 0x0 */ struct {
        /* 0x0 */ u16 pad2C;
        /* 0x2 */ u8 unk2E;
        /* 0x3 */ u8 pad2F;
    } bytes;
} BattleWorkFlags; // Size: 0x4

// The per-slot action state the battle main loop runs on. +0x04 counts down to
// the next state change and is stored as a byte elsewhere, so it is read
// through a u16 here and compared signed. The names are the ones the same
// struct carries in src/battling/main/misc18.c, which writes it.
typedef struct {
    /* 0x00 */ struct BattleActor* pOwner;
    /* 0x04 */ u16 delay;
    /* 0x06 */ u16 pad6;
    /* 0x08 */ u8 state;
    /* 0x09 */ u8 ticks;
    /* 0x0A */ s16 targetAngle;
    /* 0x0C */ s16 maxDistance;
    /* 0x0E */ u8 setFlag8000;
    /* 0x0F */ u8 difficulty;
    /* 0x10 */ s32 actionChance0;
    /* 0x14 */ s32 actionChance1;
    /* 0x18 */ s32 actionChance2;
    /* 0x1C */ s32 actionChance3;
    /* 0x20 */ s32 phase;
    /* 0x24 */ s32 breakThreshold;
    /* 0x28 */ s32 actionDistance;
    /* 0x2C */ BattleWorkFlags flags;
    /* 0x30 */ u16 savedMoveCount;
    /* 0x32 */ u16 pad32;
} BattleWork; // Size: 0x34

// A battle participant as this unit drives it. Same layout as the BattleActor
// in src/battling/main/misc18.c; the fields this unit does not read stay
// opaque.
typedef struct BattleActor {
    /* 0x000 */ u8 unk0[0x48];
    /* 0x048 */ s32 distance;
    /* 0x04C */ u8 unk4C[0xC];
    /* 0x058 */ s32 angle;
    /* 0x05C */ u8 unk5C[0x3C];
    /* 0x098 */ s32 stepForward;
    /* 0x09C */ s32 stepBack;
    /* 0x0A0 */ u8 unkA0[0x14];
    /* 0x0B4 */ s16 gaugeValue;
    /* 0x0B6 */ s16 gaugePoints;
    /* 0x0B8 */ u8 unkB8[0x4];
    /* 0x0BC */ s16 gaugeMax;
    /* 0x0BE */ s16 unkBE;
    /* 0x0C0 */ u8 unkC0[0xC];
    /* 0x0CC */ u16 sideBaseAngle;
    /* 0x0CE */ s16 facingOffset;
    /* 0x0D0 */ u32 flags;
    /* 0x0D4 */ u8 unkD4[0x835];
    /* 0x909 */ u8 typeId;
    /* 0x90A */ u8 unk90A[0xCF2];
    /* 0x15FC */ BattleWork* pWork;
    /* 0x1600 */ u8 unk1600[0x64];
    /* 0x1664 */ u8* pSoundTable;
    /* 0x1668 */ u16 moveCount;
} BattleActor; // Size: 0x166A

extern BattleSlot g_BattleSoundSlots[];

extern u16 D_80096EA4;
extern u16 D_80096EC8;
extern u16 D_80096EEC;
extern u16 D_80096F10;

extern u8 g_BattleSoundElementIndexTable[];
extern u8 g_BattleSoundTableType1D[];
extern u8 g_BattleSoundTableType24[];
extern u8 g_BattleSoundTableType1B[];
extern u8 g_BattleSoundTableDefault[];
extern u8 g_BattleSoundTableType9[];

extern void BattleQueueMessage(BattleActor*, s32);
extern void BattleTryQueueMessage5(BattleActor*, BattleWork*);
extern void BattleAcquireSoundSlot(u8*, u32, u8*, u32);
extern s32 BattleStepAngleToward(s32, s16, s16);
extern void SoundStopAllElements(void);
extern u32 SoundGetActiveElementMask(u32);
extern void SoundStopElementsByIndex(u8);
extern void BattleQueueRandomMessages(BattleActor*, BattleWork*, s32);
extern void BattleDispatchWorkState(BattleActor*);
extern void SoundPlaySoundEffectOnPairWithLevels(s32, s32, s32, s32);
extern void BattleEffectCopyBuffers(void);
extern void SoundSetElementPanByIndex(s32, s32);
extern void SoundSetElementVolumeByIndex(s32, s32);
extern VECTOR g_BattleViewOrigin;

// best: 89.31% / 392 bytes / 98 insns against retail's 408 / 102 (a 91.16% / 400 / 100 variant is described below but this body is the structurally closer one: all 40 insns of loop 1 are now identical to retail including the move v0,s2 copy and the s2/s1/s0 roles). Two permuter finds this round got loop 1 there: (a) the double store must be the embedded assignment pRow[0] = (pRow[0x70] = value); and (b) loop 2's quotient needs its OWN local (avg) - sharing one value between the two loops gives it a callee-saved register and rotates loop 1 (that body measures 91.16% / 400 / 100). REMAINING RESIDUAL, loop-2 outer offset: retail keeps y*0x70 in ELEMENT units (li t4,0x1490, addiu t4,t4,-0x70 per iteration) and then addiu s1,t4,1 + sll v0,s1,1 shared by the five tap adds; gcc 2.7.2 folds 2*(y*0x70+1) into one BYTE giv here (li t3,0x2922, addiu t3,t3,-0xE0), which is 2 insns short of retail. Tried and measured on this body, all still 98 insns: off = y*0x70 + 1 (fold, current), off = y*0x70 with a separate s32 row = y*0x70 and off = row + 1 (fold), a hand-maintained s32 row decremented by 0x70 at the loop tail (gcc eliminates it back into the y giv); off = y*0x70 with the +1 per tap (5 separate givs, retail's 102 insns but 79.52%). Second residual: mult's mfhi lands in t9 where retail has s5 (retail's pressure spills the high word to a callee-saved register); the tap-base registers follow from the giv (retail pMidL=s4, pDnR=s2). Preset screens on this body: 2.6.0 85.29, 2.7.2-cdk 88.90, -O3 88.95, so Default is right. A 4-minute permuter run (base 1459 -> best 953) produced both loop-1 finds above; a second run from this body is the next thing to try. ROUND 492: the whole 4-instruction gap is now accounted for exactly, and it is ONE residual, not two. Marginal sums: (a) retail's 2 extra insns in the loop-2 preheader are its ELEMENT-unit giv (li t4,0x1490 / addiu t4,t4,-0x70 at the tail / addiu s1,t4,1 / sll v0,s1,1) where this body folds to the byte giv (li t3,0x2922 / addiu t3,t3,-0xE0); (b) the other 2 are retail's sw s5,0x24(sp) + lw s5,0x24(sp), i.e. frame 0x30 against this body's 0x28 - so the mfhi-into-s5 ('second residual') is NOT independent, it is what retail spends that fourth callee-saved slot on once the element giv holds one more value. Measured this round, both reverted: pOut spelled &pGridB[off - 0x70] off the shared element offset is 90.28% / 388 bytes / 97 insns (it keeps t5 as li 0x2842 and drops the addu v0,s3,t5 + addiu a2,v0,2 pair to one addu), and a cc1 diagnostic run with -fno-strength-reduce (not shippable) wrecks the whole function's shape (li 0x1490 becomes sll,sll), so the folded byte offset IS the gcc 2.7.2 giv pass and no source shape reachable from this unit's preset produces retail's addiu+sll pair. Every register map and instruction count in loop 1 matches retail; park here.
// ROUND 506: re-measured 89.31% / 392 bytes / 98 insns. `try_flags.sh --gp -G0` is also 89.31 (the unit's already-matched functions reach g_BattleEffectImage and g_BattleEffectGrid with lui/lw too, so the G setting is not the question and Default stays right). The fold is now lever `giv-a-pointer-add-scaled-offset-folds-to-a-byte-giv`, which records it as a loop.c decision no source shape reaches. Parked on this 98-insn body because the 90.28% variant is 97 insns and cannot link.
// ROUND 632: re-measured 91.07% / 392 bytes / 98 insns against retail's 408 / 102 (this is the round-587 body: pOut built BEFORE the five tap pointers). lever.py on the loop-2 element-giv residual returns the recorded giv lever plus k-a-constant-grouped-with-the-scaled-index-is-not-hoisted, and that lever's spelling was measured on this body: drop the five pre-offset base pointer locals and write pGridA + off - 0x70, pGridA + off + 1, pGridA + off - 1, pGridA + off + 0x71, pGridA + off + 0x6F - 82.09% / 376 bytes / 94 insns, because cc1 merges the five bases into one addu v0,grid,off and derives the rest with addiu, four instructions worse than the park. So the pre-offset local bases are load-bearing and the element-unit versus byte-unit giv is the only residual left.
// ROUND 587: statement order inside the loop-2 preheader IS a knob after all - computing `pOut` BEFORE the five tap pointers (the order retail's `addu v0,s3,t5 / addiu t2,v0,2` then the 5 addu's has) takes this body from 89.31 to 91.07% at the same 392 bytes / 98 insns, and it is the best score measured on the function. The 4-insn gap and the 0x30 frame are unchanged, so the element-giv residual above still parks it.
// ROUND 647 (redo lane, re-measured 91.07% / 392 bytes / 98 insns): three more spellings measured on this body, all reverted. (a) off = y*0x70 with the +1 per tap pointer (pUpBase + off + 1 x5, not the +1 folded into off) = 85.05% / 404 bytes / 101 insns: gcc turns each tap into its own giv (s0,t7,t6,t4,s1 all decremented by 0xE0) instead of one shared scaled value, i.e. five extra callee-saved-candidate registers and no sll. (b) the pOut-to-taps scheduling barrier (do { } while (0) between them, with the loop-block declarations hoisted so the barrier is a statement) is byte-identical to the park: 91.07% / 392 / 98, 90 differing lines, so statement order there is exhausted (round 587 already took the free part of it). (c) the loop-2 offset written as an element-unit subscript is the same tree as (a). So the element-unit giv plus per-iteration sll (retail li t4,0x1490 / addiu t4,t4,-0x70 / addiu s1,t4,1 / sll v0,s1,1) is not reachable from a s16* pointer-arithmetic spelling in this unit's preset, which is what lever giv-a-pointer-add-scaled-offset-folds-to-a-byte-giv records; the folded byte giv (li t4,0x2922 / addiu t4,t4,-0xE0) is the same value gcc prefers here.
// ROUND 667 (redo lane, re-measured 91.07% / 392 bytes / 98 insns for the park below): the element-giv question was attacked twice more from the address TREE rather than the pointer spelling, both reverted. (a) taps written as (s16*)((u8*)pUpBase + (off << 1)) with the five base locals kept: BYTE-IDENTICAL to the park (91.07 / 392 / 98), so the explicit shift is folded by fold_rtx before loop.c sees it. (b) the retail-shaped TWO-ACCUMULATOR loop - y used only in the loop test, `off = 0x1490` and `pOutRow = pGridB + 0x1420` both decremented at the tail by 0x70, taps from `idx = off + 1` - measures 87.98% / 388 bytes / 97 insns: gcc still reduces 2*idx to a byte giv (li t3,0x2922 / addiu t3,t3,-0xE0) and BOTH accumulators become byte givs (t3 -0xE0, t6 -0xE0), so loop.c's strength_reduce removes the element-unit register retail keeps whether the offset is derived from y or is an independent source biv. That closes the accumulator route as well as the pointer route; the only remaining path to retail's addiu t4,t4,-112 + sll pair is a gcc pass decision outside source control (-fno-strength-reduce wrecks the function, measured round 492).
// ROUND 676: NEW BEST 91.38% / 400 bytes / 100 insns against retail's 408 / 102 (was 91.07 / 392 / 98). The u16 truncation of the shared loop-2 offset is the first thing to keep retail's ELEMENT-unit giv: 's32 rowOff = y * 0x70; u16 off = rowOff + 1;' makes the multiply operand a HImode subreg, so target general_induction_var REFUSES the 2*idx giv - the latch now emits retail's 'li t4,0x1490..0x1491 / addiu t4,t4,-112' accumulator and the scaled value is recomputed per row instead of being folded to the byte giv (li t3,0x2922 / addiu t3,t3,-0xE0). Cost of the subreg: the extension is emitted as 'andi v0,t4,0xffff' where retail has 'addiu s1,t4,1', i.e. the same instruction count and a permanent 1-insn miss. Everything else in loop 2 is retail's now (5 pre-offset tap bases, 5 shared-scaled addus, all 40 insns of loop 1, latch, mfhi/mfhi-sra/subu chain). Remaining residue is exactly the frame: this body is 0x28 with mfhi in t9 against retail's 0x30 with mfhi in s5, i.e. retail's pressure needs one more callee-saved value and this body's does not (retail's base hand-out is up=t9 midR=t8 midL=s4 dnR=s2 dnL=s0 while this body's spills the 5th base into s1). Also measured this round: writing the five taps as 'off + pUpBase' (index-first, to try retail's 'addu t1,v0,s0' operand order) is byte-identical to this body at 91.38 / 400 / 100, so the operand side is not a source knob. The u16 index is a probe, not shippable C; below 99% no permuter run (STOP RULE).
// ROUND 685 (redo lane): re-measured 91.38% / 400 bytes / 100 insns against retail's 408 / 102, note below confirmed. The gap is now accounted for EXACTLY and it is ONE residual, the register hand-out, not two: every instruction of both loops matches retail in count and role. Loop 2 now reads li t4,0x1491 / andi v0,t4,0xffff / sll v0,v0,0x1 where retail reads li t4,0x1490 / addiu s1,t4,1 / sll v0,s1,0x1 - same THREE instructions, same latch (addiu t4,t4,-112), so the element-unit giv the u16 subreg buys costs nothing in count; the only difference is that retail's (off+1) intermediate gets an ALLOCNO in s1 while ours is consumed in place in v0. That single extra loop-2 allocno is what makes retail run out of call-clobbered registers at the mult, so its mfhi lands in s5 and the frame is 0x30 (sw/lw s5 = the 2 missing instructions) while ours lands in t9 and the frame is 0x28. Equivalently: retail's five tap bases are t9,t8,s4,s2,s0 and ours are t8,s4,s2,s1,s0, i.e. the same five values handed out one slot later, leaving t9 free for the mfhi. NEW MEASUREMENT this round, and the parked body below now uses it: the offset as ONE pseudo, 'u16 off = y * 0x70 + 1;' instead of round 676's two ('s32 rowOff = y * 0x70; u16 off = rowOff + 1;') - 91.38% / 400 / 100, byte-identical diff, so the extra rowOff allocno is not what rotates the hand-out and the HImode subreg alone is doing the work; kept because it is the simpler source. With the count already equal, the only remaining prize is moving mfhi from t9 to a callee-saved register, which no cost-free source change reaches (the 5 bases' hand-out is the allocator's priority sort, lever a-lreg-dump-gives-the: quote priorities before spending a lane). Below 99% no permuter run (STOP RULE).
// ROUND 709 (redo lane): re-measured 91.38% / 400 bytes / 100 insns against retail's 408 / 102, unchanged. The whole gap is the round-685 residual: every instruction of both loops matches retail in count and role, and the only difference is that retail's loop-2 (off+1) intermediate gets its own allocno in s1 (addiu s1,t4,1) while ours is consumed in place (andi v0,t4,0xffff from the u16 subreg), so retail runs out of caller-saved registers at the mult and its mfhi lands in s5 with a 0x30 frame while ours lands in t9 with 0x28. The u16 off below is the only spelling that keeps retail's ELEMENT-unit giv (li t4,0x1490 + addiu t4,t4,-112); a full s32 off lets loop.c fold it to the byte giv (li 0x2922 / addiu -0xE0) at 91.07 / 392 / 98, and every accumulator or pointer respelling of that giv is measured dead in the notes above (85.05, 87.98, 90.28, 82.09). Below 99%, so no permuter run.
// ROUND 730 (park lane): re-measured 91.38% / 400 bytes / 100 insns against retail's 408 / 102; the round-685/709 accounting is confirmed and is ONE residual, the missing SImode `off` allocno. Retail's loop-2 preheader hand-out runs s0, s1(off), s2, s4, t8, t9 while this body's runs s0, s1, s2, s4, t8, so retail carries one more caller-saved value through the inner loop, runs out at the mult and its mfhi lands in s5 with a 0x30 frame, where ours lands in t9 and the frame is 0x28 - exactly the 2 missing sw/lw s5. The u16 subreg below is the only spelling measured that keeps retail's ELEMENT-unit giv (a full s32 off lets loop.c fold the x2 into a byte giv, 91.07 / 392 / 98). No new axis measured this round: accumulator and pointer respellings of that giv are dead in the notes above (85.05, 87.98, 90.28, 82.09), the explicit byte-offset form is byte-identical (round 667a), and -fno-strength-reduce wrecks the function (round 492). Below 99%, so no permuter run.
// ROUND 749 (park lane): re-measured 91.38% / 400 bytes / 100 insns against retail's 408 / 102, unchanged; the round-685/709/730 accounting is confirmed. ONE new axis measured and dead: the truncation made SIGNED (s16 off = y * 0x70 + 1 instead of u16) - a signed HImode subreg has to sign-extend, so the free andi v0,t4,0xffff becomes a real extension and the body drops to 86.37% / 404 bytes / 101 insns. The unsigned HImode subreg is therefore the only free way to make general_induction_var refuse the 2*idx giv, and the u16 off below stands as the only spelling that keeps retail's ELEMENT-unit giv. Residual unchanged: the missing SImode (off+1) allocno that would rotate the five tap bases one slot (t9,t8,s4,s2,s0) and push mfhi into s5 with retail's 0x30 frame. Below 99%, so no permuter run.
// ROUND 772 NEW BEST 91.62% / 404 bytes / 101 insns against retail's 408 / 102 (was 91.38 / 400 / 100, round 676-749). The find is the u16 split: 'u16 rowIdx = y * 0x70; s32 off = rowIdx + 1;' instead of the single 'u16 off = y * 0x70 + 1;'. Both spellings keep retail's ELEMENT-unit giv (li t4,0x1490 + the latch's addiu t4,t4,-112, never the folded byte giv li 0x2922 / addiu -0xE0), because a HImode subreg makes loop.c's general_induction_var refuse the 2*idx derivative; the split form additionally reproduces retail's own preheader SEQUENCE: li t4,0x1490 / (extension) / addiu off,idx,1 / sll v0,off,0x1, where round 676's folding of the +1 into the constant gave li t4,0x1491 / andi / sll. The extension of the HImode subreg is emitted as 'andi v0,t4,0xffff' where retail has nothing (retail's off+1 is SImode and needs no extension), so the body is now ONE instruction over retail's at the preheader and TWO under at the frame: retail's 'off+1' gets its own callee-saved register (s1) and pushes the five tap bases one slot (t9,t8,s4,s2,s0), leaving t9 free so its mfhi lands in s5 with a 0x30 frame, while our off+1 is consumed in place in v0, our bases are t8,s4,s2,s1,s0 and our mfhi lands in t9 with a 0x28 frame. Measured this round and reverted: 'u32 off' is BYTE-IDENTICAL at 91.62/404/101 (signedness of off is not a knob), and 's16* pOut = pGridB + off - 0x70;' (round 632's spelling, giving off a second reference in the same block to try to make it a global allocno) is 87.71% / 396 bytes / 99 insns - it deletes the sll and merges pOut's own giv into off, so off stays block-local in v0. Below 99%, so no permuter run (STOP RULE). Parked on the split-body as the new best.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battling/nonmatchings/main/misc17", func_8008E120);
#else
void func_8008E120(void) {
    s16* pGridA;
    s16* pGridB;
    s16* pUpBase;
    s16* pMidRBase;
    s16* pMidLBase;
    s16* pDnRBase;
    s16* pDnLBase;
    s32 value;
    s32 sum;
    s32 avg;
    s32 i;
    s16* pRow;
    s32 x;
    s32 y;

    if (g_BattleEffectImage == 0) {
        return;
    }
    pGridB = (s16*)g_BattleEffectGridNext;
    pRow = pGridB + 0x1490;
    value = 0;
    for (i = 0; i < 0x70; i++) {
        switch (rand() & 3) {
        case 0:
            value = 0x180;
            break;
        case 1:
            value = 0;
            break;
        }
        pRow[0] = (pRow[0x70] = value);
        pRow++;
    }
    pGridA = (s16*)g_BattleEffectGrid;
    pUpBase = pGridA - 0x70;
    pMidRBase = pGridA + 1;
    pMidLBase = pGridA - 1;
    pDnRBase = pGridA + 0x71;
    pDnLBase = pGridA + 0x6F;
    for (y = 0x2F; y >= 2; y--) {
        u16 rowIdx = y * 0x70;
        s32 off = rowIdx + 1;
        s16* pOut = &pGridB[(y - 1) * 0x70] + 1;
        s16* pUp = pUpBase + off;
        s16* pMidR = pMidRBase + off;
        s16* pMidL = pMidLBase + off;
        s16* pDnR = pDnRBase + off;
        s16* pDnL = pDnLBase + off;

        for (x = 1; x < 0x70; x++) {
            sum = *pUp++ + *pMidR++ + *pMidL++ + *pDnR++ + *pDnL++;
            avg = sum / 5;
            if (avg >= 4) {
                avg -= 3;
            }
            *pOut++ = avg;
        }
    }
    BattleEffectCopyBuffers();
}
#endif












void BattleDrawEffectTile(u8* pOt, s32 color, s32 flag) {
    TILE* pTile;

    pTile = &g_BattleEffectTiles[g_BattleDrawBufferIndex];
    BattleSetRGBCFast(pTile, color, color, color, 0x60);
    setlen(pTile, 3);
    BattleSetXY0Fast(pTile, 0, 0);
    BattleSetWHFast(pTile, BATTLE_EFFECT_QUAD_WIDTH, BATTLE_EFFECT_QUAD_HEIGHT);
    setSemiTrans(pTile, 1);
    AddPrim(pOt, pTile);
    if (flag != 0) {
        SetDrawMode(&g_BattleEffectDrawModes[g_BattleDrawBufferIndex], 0, 1, GetTPage(0, 2, 0, 0), NULL);
    } else {
        SetDrawMode(&g_BattleEffectDrawModes[g_BattleDrawBufferIndex], 0, 1, GetTPage(0, 1, 0, 0), NULL);
    }
    AddPrim(pOt, &g_BattleEffectDrawModes[g_BattleDrawBufferIndex]);
}
void BattleDrawEffectImage(u8* pOt, s32 shadeLevel, s32 drawTile) {
    POLY_FT4* pPrim;
    TILE* pTile;
    RECT rect;
    s32 shade;

    shade = shadeLevel * 2 / 3;
    pPrim = &g_BattleEffectPolys[g_BattleDrawBufferIndex];
    setlen(pPrim, 9);
    BattleSetRGBCFast(pPrim, shade, shade, shade, 0x2C);
    setShadeTex(pPrim, shade == BATTLE_EFFECT_SHADE_NEUTRAL);
    BattleSetXY0Fast(pPrim, 0, 0);
    BattleSetXY1Fast(pPrim, BATTLE_EFFECT_QUAD_WIDTH, 0);
    BattleSetXY2Fast(pPrim, 0, BATTLE_EFFECT_QUAD_HEIGHT);
    BattleSetXY3Fast(pPrim, BATTLE_EFFECT_QUAD_WIDTH, BATTLE_EFFECT_QUAD_HEIGHT);
    BattleSetUV0Fast(pPrim, 0, 0);
    BattleSetUV1Fast(pPrim, BATTLE_EFFECT_TEX_U_MAX, 0);
    BattleSetUV2Fast(pPrim, 0, BATTLE_EFFECT_TEX_V_MAX);
    BattleSetUV3Fast(pPrim, BATTLE_EFFECT_TEX_U_MAX, BATTLE_EFFECT_TEX_V_MAX);
    setSemiTrans(pPrim, 1);
    pPrim->tpage = GetTPage(1, 1, BATTLE_EFFECT_IMAGE_VRAM_X, BATTLE_EFFECT_IMAGE_VRAM_Y);
    pPrim->clut = GetClut(0, 0x1FD);
    AddPrim(pOt, pPrim);
    setRECT(&rect, BATTLE_EFFECT_IMAGE_VRAM_X, BATTLE_EFFECT_IMAGE_VRAM_Y, 0x38, 0x2B);
    LoadImage(&rect, g_BattleEffectImage);
    if (drawTile != 0) {
        pTile = &g_BattleEffectTiles[g_BattleDrawBufferIndex];
        if (shadeLevel > BATTLE_EFFECT_SHADE_NEUTRAL) {
            shade = shadeLevel * 2;
            setlen(pTile, 3);
            BattleSetRGBCFast(pTile, shade, shade, shade, 0x60);
            setSemiTrans(pTile, 1);
            BattleSetXY0Fast(pTile, 0, 0);
            BattleSetWHFast(pTile, BATTLE_EFFECT_QUAD_WIDTH, BATTLE_EFFECT_QUAD_HEIGHT);
            AddPrim(pOt, pTile);
        }
    }
    SetDrawMode(&g_BattleEffectDrawModes[g_BattleDrawBufferIndex], 0, 1, GetTPage(0, 2, 0, 0), NULL);
    AddPrim(pOt, &g_BattleEffectDrawModes[g_BattleDrawBufferIndex]);
}
void BattleInitSoundSlots(void) {
    BattleSlot* pSlot;
    s32 timer;
    u32 i;

    timer = 0x300;
    SoundStopAllElements();
    pSlot = g_BattleSoundSlots;
    for (i = 0; i < BATTLE_SOUND_SLOT_COUNT; i++) {
        pSlot[i].elementMask = timer;
        timer <<= 2;
        pSlot[i].active = 0;
        pSlot[i].timer = 0;
        pSlot[i].elementIndex = i * 2;
    }
}
void BattleIncrementSoundSlotTimers(void) {
    if (g_BattleSoundSlots[0].timer != BATTLE_SOUND_SLOT_TIMER_MAX) {
        g_BattleSoundSlots[0].timer++;
    }
    if (D_80096EC8 != BATTLE_SOUND_SLOT_TIMER_MAX) {
        D_80096EC8++;
    }
    if (D_80096EEC != BATTLE_SOUND_SLOT_TIMER_MAX) {
        D_80096EEC++;
    }
    if (D_80096F10 != BATTLE_SOUND_SLOT_TIMER_MAX) {
        D_80096F10++;
    }
}
u8* BattleSetActorSoundTable(BattleActor* pActor) {
    u8* pTable;

    switch (pActor->typeId) {
    case 9:
        pTable = g_BattleSoundTableType9;
        break;
    case 0x1D:
        pTable = g_BattleSoundTableType1D;
        break;
    case 0x1B:
        pTable = g_BattleSoundTableType1B;
        break;
    case 0x24:
        pTable = g_BattleSoundTableType24;
        break;
    default:
        pTable = g_BattleSoundTableDefault;
        break;
    }
    pActor->pSoundTable = pTable;
    return pTable;
}
void BattleAcquireSoundSlot(u8* p0, u32 idx, u8* pData, u32 flags) {
    BattleSlot* pSlot;
    BattleSlot* pSel;
    s32 best;
    s32 i;

    best = 0;
    pSel = &g_BattleSoundSlots[BATTLE_SOUND_SLOT_COUNT - 1];
    pSlot = &g_BattleSoundSlots[0];
    for (i = 0; i < BATTLE_SOUND_SLOT_COUNT; i++) {
        pSlot = &g_BattleSoundSlots[i];
        if (pSlot->active == 0 || (idx == 0 && pSlot->soundId == 0)) {
            do { pSel = pSlot; } while (0); // the block keeps the copy out of the beq delay slot
            break;
        }
        if (best < pSlot->timer) {
            best = pSlot->timer;
            pSel = pSlot;
        }
    }
    BattleIncrementSoundSlotTimers();
    pSlot = pSel;
    pSlot->soundId = idx;
    pSlot->spuAddr = (u32)p0;
    pSlot->active = 1;
    pSlot->flags = flags;
    pSlot->pData = (u32*)pData;
    if (pData != 0) {
        pSlot->data = *(BattleSoundData*)pData;
    }
    pSlot->timer = 0;
    if (idx == 0) {
        SoundPlaySoundEffectOnPairWithLevels(pSlot->spuAddr, pSlot->elementIndex, SPU_VOL_MAX, SPU_PAN_CENTER);
    }
}
void BattleUpdateSoundSlotPositions(void) {
    SVECTOR pos;
    s16 sxy[2];
    BattleSlot* pSlot;
    s32 depth;
    s32 x;
    s32 volume;
    s32 pan;
    s32 i;

    for (i = 0; i < BATTLE_SOUND_SLOT_COUNT; i++) {
        pSlot = &g_BattleSoundSlots[i];
        if (pSlot->active == 0) {
            continue;
        }
        if (pSlot->soundId == 0) {
            continue;
        }
        if (pSlot->soundId == 1) {
            pos.vx = pSlot->data.w[0];
            pos.vy = pSlot->data.w[1];
            pos.vz = pSlot->data.w[2];
        } else {
            pos.vx = pSlot->pData[0];
            pos.vy = pSlot->pData[1];
            pos.vz = pSlot->pData[2];
        }
        pos.vx -= g_BattleViewOrigin.vx;
        pos.vy -= g_BattleViewOrigin.vy;
        pos.vz -= g_BattleViewOrigin.vz;
        gte_ldv0(&pos);
        gte_rtps();
        gte_stsxy(sxy);
        gte_stsz(&depth);
        x = sxy[0];
        if (x < 0) {
            x = 0;
        }
        if (x > BATTLE_SCREEN_WIDTH) {
            x = BATTLE_SCREEN_WIDTH;
        }
        volume = (BATTLE_SOUND_DEPTH_MAX - depth) * SPU_VOL_MAX / BATTLE_SOUND_DEPTH_MAX;
        if (volume < BATTLE_SOUND_VOLUME_MIN) {
            volume = BATTLE_SOUND_VOLUME_MIN;
        }
        if (volume > SPU_VOL_MAX) {
            volume = SPU_VOL_MAX;
        }
        pan = x * SPU_PAN_MAX / BATTLE_SCREEN_WIDTH;
        if (pSlot->timer != 0) {
            SoundSetElementPanByIndex(pSlot->elementIndex, pan);
            SoundSetElementVolumeByIndex(pSlot->elementIndex, volume);
        } else {
            SoundPlaySoundEffectOnPairWithLevels(pSlot->spuAddr, pSlot->elementIndex,
                                                 (s16)volume, (s16)pan);
        }
    }
    BattleIncrementSoundSlotTimers();
}
void BattleReleaseFinishedSoundSlots(void) {
    BattleSlot* pSlot;
    s32 i;

    pSlot = g_BattleSoundSlots;
    for (i = 0; i < BATTLE_SOUND_SLOT_COUNT; i++) {
        if ((SoundGetActiveElementMask(pSlot[i].spuAddr) & pSlot[i].elementMask) == 0) {
            pSlot[i].active = 0;
        }
    }
    BattleIncrementSoundSlotTimers();
}
void BattlePlaySoundEffectById(u8* p) {
    if (p != NULL) {
        BattleAcquireSoundSlot(p + BATTLE_SPU_ADDR_BASE, 0, NULL, g_SpuChannelMask);
    }
}
void BattlePlaySoundEffectByIdx(BattleActor* pActor, s32 idx, u8* pData, s32 flags) {
    if (idx != 0) {
        BattleAcquireSoundSlot((u8*)(idx + BATTLE_SPU_ADDR_BASE), flags, pData,
                      (idx & 0x7F) | ((pActor->flags >> 20) & 0x80));
    }
}
void BattlePlayActorSoundPair(BattleActor* pActor, s32 idx, u8* pData, s32 flags) {
    s32 i;
    s32 pad[2]; // unused: retail's frame is 0x30
    u8* pTable;

    if (idx == 0) {
        idx = rand() % 6 + 1;
    }
    idx = pActor->pSoundTable[idx];
    i = idx << 1;
    if (idx == BATTLE_SOUND_ID_NONE) {
        return;
    }
    // Load-bearing shapes: the duplicated read keeps the base in $s0 with the table
    // index in $s1, `*(pTable + i + 1)` gives retail's base-first `addu`, and the
    // do/while block schedules the tail as one unit. All three are worth 0.1-0.4%.
    do {
        if (idx) {
            idx = g_BattleSoundElementIndexTable[i];
            pTable = g_BattleSoundElementIndexTable;
        } else {
            idx = g_BattleSoundElementIndexTable[i];
            pTable = g_BattleSoundElementIndexTable;
        }
        if (idx != 0) {
            BattleAcquireSoundSlot((u8*)(idx | BATTLE_SPU_ADDR_BASE), flags, pData,
                          (idx & 0x7F) | ((pActor->flags >> 20) & 0x80));
        }
        idx = *(pTable + i + 1);
        if (idx != 0) {
            BattleAcquireSoundSlot((u8*)(idx | BATTLE_SPU_ADDR_BASE), flags, pData,
                          (idx & 0x7F) | ((pActor->flags >> 20) & 0x80));
        }
    } while (0);
}
void BattleStopSoundSlotsByFlags(u8 kind) {
    BattleSlot* pSlot;
    s32 i;

    pSlot = g_BattleSoundSlots;
    for (i = 0; i < BATTLE_SOUND_SLOT_COUNT; i++) {
        if (pSlot[i].active != 0 && pSlot[i].flags == kind) {
            SoundStopElementsByIndex(pSlot[i].elementIndex);
            pSlot[i].active = 0;
        }
    }
}
// best: objdiff 90.34% - 176 bytes = retail's 44 instructions. TWO residuals, both now measured closed. (1) the s1/s2 mirror: -dl/-dg on this body (tools/gcc-2.7.2-psx/cc1 with the unit cc_flags plus -O2 -G8 -da -dl -dg) says 6 regs to allocate: 79 98 83 72 74 75, with 72 = pActor in s0, 74 (the soundId*2 index, used 3 times across 11 insns = 0.27) in s1 and 75 (the g_BattleSoundElementIndexTable base pointer, used 2 times across 18 insns = 0.11) in s2, so retail's base-in-s1 needs that pointer to reach 4 refs (2 extra instructions retail does not have) or the index to span 27 insns, i.e. the pair is quotient-closed; declaration order and init order of the two (index-first vs base-first, either declaration order) are byte-identical at 90.34. (2) block 2's andi: retail keeps a nop in the beqz slot and puts the byte's andi in the lw a0 load-delay slot, our sched2 orders [andi, lw a0, srl, andi] whatever the source order, so reorg keeps stealing it into the slot (block 1 in retail has the andi in the slot, i.e. the same schedule as ours, out of an identical DAG). Retail block 1 must be the symbol-form g_BattleSoundElementIndexTable[i] (a base-pointer spelling there is 85.84/168 bytes). Preset screen: 2.7.2-cdk 71.98, 2.6.0 does not compile, so Default is right. Earlier measurements that stand: base at its use 85.84/168, both reads g_BattleSoundElementIndexTable[i] 90.70/184, non-void return 90.11, 3-minute permuter base 145 best 25 nonsense volatile.
// ROUND 506: re-measured 90.34% / 176 bytes / 44 insns. Three more axes measured dead: pSoundTable assigned ABOVE the soundId load (89.77), a named byte local for block 2 (soundId = pSoundTable[i + 1]; tested instead of the double read, byte-identical 90.34), and an empty do/while(0) between the two blocks as a block barrier (byte-identical, so the tail-block lever does not reach this pair). The -dl arithmetic above is the verdict, matching lever `a-global-allocno-priority-is`: index 1.09 against base 0.44 is a 2.4x gap, so the mirror needs an instruction retail does not have. Parked.
// ROUND 587: re-measured 90.34% / 176 bytes / 44 insns, note confirmed. Three more axes measured dead: `u8 i` (the QI allocno size would flip the priority quotient towards retail's base-in-s1, lever a-qiparam-size-one-pins-the-saved-pair) costs the byte index its `andi 0xff`, 46 insns / 184 bytes / 85.57%; a `u8 kind` mask local per block, and reversing block 2's `|` operand order, are both BYTE-IDENTICAL to this body (coalesced), so neither the mask nor the OR's evaluation order reaches block 2's reorg steal. Parked.
// ROUND 632: two emission states measured, and they are the only two reachable, so the fork is worth recording. This body: 90.34% / 176 bytes / 44 insns, pActor in s0 (retail), index/base mirrored, block 2's schedule 3 rows off. State 2, a do-while barrier around block 2's byte read (do { soundId = pSoundTable[i + 1]; } while (0); with the test and the call using that local, also reached as do {...} while (0); if (soundId == 0) return;): 89.61% / 176 bytes / 44 insns with RETAIL'S EXACT INSTRUCTION STREAM - the barrier stops reorg stealing lw a0,0xD0(s0) into the beqz slot, which is residual (2) above, and gives retail's nop slot plus andi in the load slot - but the same barrier also moves pActor to s1, the index to s0 and the base to s2, so it turns the 2-cycle mirror plus the schedule row into ONE 3-way rotation (retail pActor s0 / base s1 / index s2; barrier body index s0 / pActor s1 / base s2). Measured on the barrier body and BYTE-IDENTICAL: init order (pSoundTable before i and after), the base-first *(pSoundTable + i + 1) spelling, and reusing soundId for the byte instead of a fresh local. An if (pSoundTable[i + 1] == 0) return; tail is byte-identical to this body; that early return PLUS the do-while CSEs back into it. So the schedule fix and retail's register map are mutually exclusive on cc1 2.7.2, and the park keeps the higher score with the closer register map.
// ROUND 649 (redo lane): re-measured this body 90.34% / 176 bytes / 44 insns, unchanged, and measured two more structural axes dead. (1) PORTING THE MATCHED TWIN BattlePlayActorSoundPair's shape (its duplicated if (idx) { idx = g_BattleSoundElementIndexTable[i]; pTable = g_BattleSoundElementIndexTable; } else { ... } read plus the do/while tail) gives 88.66% / 176 bytes / 44 insns: the -dg allocation order becomes base s0, index s1, pActor s2 - the twin lifts the base's n_refs from 2 to 6 and it takes s0, pushing pActor to s2 - i.e. the twin's duplication overshoots and reproduces its OWN retail map (the twin's retail really is pActor s2 / base s0 / index s1, measured in asm/battling/matchings/main/misc17/BattlePlayActorSoundPair.s), not this function's. (2) Duplicating only block 1's read (no do/while) gives 7 allocnos 76 79 96 75 73 72 74, i.e. TWO callee-saved registers go to non-crossing allocnos and there are 4 saved regs; (3) moving pSoundTable = g_BattleSoundElementIndexTable to just before block 2 (the shortest possible base live range) makes gcc CSE the base away entirely into lbu g_BattleSoundElementIndexTable+1(i) - 5 allocnos, 3 saved regs, 46 insns / 184 bytes, the note's other 'both symbol-form reads' state at 90.70%. So the base pointer only survives when it is assigned early, and an early assignment is exactly the long live range that loses the priority sort to the index. -dg on this body: 72 pActor 4 refs/19 insns, 75 index 3/11, 74 base 2/18, allocation order 79 83 98 72 75 74 - the base is LAST and both alternatives measured either put it first or delete it. Residuals unchanged: s1/s2 mirror plus block 2's andi/lw row order. Parked.
// ROUND 669: closed the s1/s2 mirror with two fresh measurements, both consistent with the allocator arithmetic. Priorities are floor_log2(n_refs)*n_refs*freq/(live/2) at freq 2: pActor 4 refs/19 = 1.68 -> s0 (retail too), index 3/11 = 1.09, base 2/18 = 0.44, so the base needs the index beaten, i.e. live_length <= 7 with 2 refs (or <= 10 with 3). (1) MIRROR ARRANGEMENT, block 1 read through the base and block 2 symbol-form: 85.84% / 168 bytes / 42 insns - the single-use base is CSE-folded away entirely (no lui/addiu s1; block 2 becomes lbu D_80091EE1($at)), so a pointer with one surviving address use never survives, whichever block it sits in. (2) BOTH READS THROUGH THE BASE with the index local kept: 76.55% / 164 bytes / 41 insns, base in s1 and index in s0 exactly as retail - but the index is FOLDED INTO THE POINTER (addu s1,v0,v1), retail's $at read disappears and the function drops to 2 saved registers. (3) dropping the index local so cse forms soundId*2 is the same 76.55 / 164 / 41. The base can hold s1 only when the index is folded into it, which deletes 2 instructions, so the mirror is closed at 176 bytes. Residuals unchanged: index/base in s1/s2, and block 2's andi/lw row order.
// ROUND 689: re-measured 90.34% / 176 bytes / 44 insns, unchanged. Residual (2), block 2's schedule, has one mechanism left that the earlier rounds did not name, and it is dead too: our sched2 schedules the byte mask BEFORE the pActor->flags load, so reorg steals andi into the beqz slot and leaves a nop in lw's load-delay slot, while retail leaves the slot nop, loads flags first and puts andi in the load-delay slot. Forcing flags-first source order in block 2 with a separate statement - mask = (pActor->flags >> 20) & 0x80; then BattleStopSoundSlotsByFlags(mask | (pSoundTable[i + 1] & 0x7F)); - is BYTE-IDENTICAL to this body (block 1 has the same andi-first DAG and retail schedules it the same way, so the two retail blocks differ only because block 1 also carries the lui/addiu s1 base materialisation, i.e. sched2 on the shorter block 2 has the andi on the longer path and will not yield retail's order from any source order). Residuals unchanged: index/base in s1/s2 and block 2's andi/lw row order. Parked.
// ROUND 709 (redo lane): re-measured 90.34% / 176 bytes / 44 insns = retail's size and count, unchanged. Retail's block 2 schedule is nop in the lbu delay slot, beqz with an empty slot, then lw a0 with andi in its load-delay slot; ours puts the andi in the beqz slot and leaves the load slot empty. Both residuals (that row order and the index/base pair in s1/s2 against retail's base s1 / index s2) are the quotient arithmetic rounds 669/689 already closed: the base is 2 refs/18 insns = 0.44 against the index's 3/11 = 1.09, so it needs live_length <= 7 or a third reference, and both alternatives measured either delete 2 instructions (76.55 / 164 / 41, index folded into the base) or the pointer entirely (85.84 / 168 / 42).
// ROUND 730 (park lane): re-measured 90.34% / 176 bytes / 44 insns = retail's exact size and count, so this body is still the best of the recorded states. NOTE for the orchestrator: the lane brief quotes 85.84% for this function, but that is round 669's MIRROR-ARRANGEMENT variant (block 1 read through the base), not this body; the park is 90.34%. No new axis measured this round: the two residuals are unchanged (index in s1 / base in s2 against retail's base s1 / index s2, and block 2's andi in the beqz slot against retail's nop slot with andi in the lw delay slot) and rounds 506/587/632/649/669/689 measured every spelling of both - declaration and init order, u8 index, named byte locals, do/while barriers, the matched twin's shape, base-first operands, both-reads variants. The pair is quotient-closed on cc1 2.7.2 (base 2 refs/18 = 0.44 against index 3/11 = 1.09) and block 2's row order is sched2's, so both are unreachable from source.
// ROUND 749 (park lane): re-measured 90.34% / 176 bytes / 44 insns = retail's size and count, unchanged. One axis measured dead that rounds 506/587/632/649/669/689 did not: the ENCLOSING-if shape (both blocks nested inside 'if (soundId != BATTLE_SOUND_ID_NONE) {' instead of the early return) is BYTE-IDENTICAL - 90.34 / 176 / 44, same 12 differing lines - so the basic-block split around the return does not reach block 2's reorg row either. Residuals stand and are the recorded ones: index in s1 / base in s2 against retail's base s1 / index s2 (quotient-closed: base 2 refs/18 = 0.44 vs index 3/11 = 1.09), and block 2's andi in the beqz slot against retail's lw a0 in that slot with andi in the load delay. Parked.
// ROUND 772 (park lane): re-measured 90.34% / 176 bytes / 44 insns = retail's exact size and count; residual unchanged and unchanged in KIND from rounds 669/689/709/730/749. The instruction STREAM is identical to retail's (diff: only 12 rows, and 6 of them are the s1/s2 pair); what differs is (a) the index/base pair (ours index s1 / base s2, retail base s1 / index s2) and (b) block 2's slot fill (ours andi in the beqz slot + nop in the lw a0 load-delay, retail nop in the beqz slot + andi in the load-delay). lever.py on 'regalloc callee-saved swapped tie priority quotient' returns a-global-allocno-priority-is (2x-gap = park) and a-three-way-rotation-is-closed-when-the-loser-needs-a-floor-log2-step: base 2 refs/18 = 0.44 against index 3/11 = 1.09 is a 2.4x gap, so the pair is quotient-closed. Fresh this round: nothing new measured - the two things I checked before parking were whether the tie could be broken on pseudo NUMBER (refs and live lengths are exactly retail's, so a tie-break on allocno order is the only remaining mechanism, and round 506 already measured both declaration orders and both init orders byte-identical) and whether block 2's schedule could be reached by an if/else split (round 749's enclosing-if is byte-identical, round 689's flags-first statement is byte-identical). Below 99%, so no permuter run (STOP RULE). Parked.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battling/nonmatchings/main/misc17", func_8008ED6C);
#else
void func_8008ED6C(BattleActor* pActor, s32 idx) {
    s32 pad[2];
    u8* pSoundTable;
    s32 i;
    u8 soundId;

    soundId = pActor->pSoundTable[idx];
    if (soundId == BATTLE_SOUND_ID_NONE) {
        return;
    }
    pSoundTable = g_BattleSoundElementIndexTable;
    i = soundId << 1;
    if (g_BattleSoundElementIndexTable[i] != 0) {
        BattleStopSoundSlotsByFlags(((pActor->flags >> 20) & 0x80) | (g_BattleSoundElementIndexTable[i] & 0x7F));
    }
    if (pSoundTable[i + 1] != 0) {
        BattleStopSoundSlotsByFlags(((pActor->flags >> 20) & 0x80) | (pSoundTable[i + 1] & 0x7F));
    }
}
#endif














void BattleUpdateActorApproach(BattleActor* pActor, s16 arg1, s16 arg2) {
    s32 pad[4];
    s32 step;
    s32 backStep;
    s32 flag;
    s32 i;

    step = pActor->stepForward;
    backStep = pActor->stepBack;
    if (pActor->flags & 0x100) {
        backStep = backStep * 2 / 3;
        flag = 0;
    } else {
        flag = 1;
    }
    for (i = 0; i < 2; i++) {
        if (arg2 != 0 && flag != 0) {
            pActor->distance += step;
            if (pActor->distance > arg2) {
                pActor->distance = arg2;
            }
        } else {
            pActor->distance -= backStep;
            if (pActor->distance < 0) {
                pActor->distance = 0;
            }
        }
    }
    pActor->angle = BattleStepAngleToward(pActor->angle, arg1, 0x40);
    pActor->facingOffset = 0;
}
void BattleCheckStateAndSetDelay60(BattleActor* pActor, BattleWork* pWork) {
    BattleTryQueueMessage5(pActor, pWork);
    pWork->delay = BATTLE_ACTION_DELAY_LONG;
}
void BattleQueueRandomMessagesAndDelay(BattleActor* pActor, BattleWork* pWork, s32 flag) {
    BattleQueueRandomMessages(pActor, pWork, flag);
    pWork->delay = flag ? BATTLE_ACTION_DELAY_SHORT : BATTLE_ACTION_DELAY_MIN;
}
void BattleQueueMessage3AndDelay60(BattleActor* pActor, BattleWork* pWork) {
    BattleQueueMessage(pActor, 3);
    pWork->delay = BATTLE_ACTION_DELAY_LONG;
}
void BattleToggleActionFlag2000(BattleActor* pActor, BattleWork* pWork) {
    u32 flags;

    flags = pWork->flags.flags;
    pWork->flags.flags = (flags & ~0x2000) | ((((flags >> 13) & 1) ^ 1) << 13);
    if (pWork->flags.flags & 0x2000) {
        pActor->flags |= 2;
        pWork->delay = BATTLE_ACTION_DELAY_LONG;
    } else {
        pActor->flags &= ~2;
        pActor->flags &= ~0x38;
        pWork->delay = BATTLE_ACTION_DELAY_SHORT;
    }
}
void BattleQueueMessages4Then3Delay60(BattleActor* pActor, BattleWork* pWork) {
    BattleQueueMessage(pActor, 4);
    BattleQueueMessage(pActor, 3);
    pWork->delay = BATTLE_ACTION_DELAY_LONG;
}
void BattleQueueMessage4AndDelay60(BattleActor* pActor, BattleWork* pWork) {
    BattleQueueMessage(pActor, 4);
    pWork->delay = BATTLE_ACTION_DELAY_LONG;
}
void BattleSetRandomFacingAround800(BattleActor* pActor, BattleWork* pWork) {
    u16 timer;

    if (g_BattleActorDistance2D >= 0x801) {
        pWork->delay = 1;
        pWork->maxDistance = 0;
        return;
    }
    pWork->delay -= 1;
    if ((s16)pWork->delay != -1) {
        return;
    }
    pWork->targetAngle = rand() % 0x600 + 0x500;
    timer = rand() % 50 + BATTLE_ACTION_DELAY_MIN;
    pWork->maxDistance = 0xFF;
    pWork->delay = timer;
}
void BattleSetRandomFacingAround0(BattleActor* pActor, BattleWork* pWork) {
    u16 timer;

    if (g_BattleActorDistance2D < 0x100) {
        pWork->delay = 1;
        pWork->maxDistance = 0;
        return;
    }
    pWork->delay -= 1;
    if ((s16)pWork->delay != -1) {
        return;
    }
    pWork->targetAngle = rand() % 0x600 - 0x300;
    timer = rand() % 120 + BATTLE_ACTION_DELAY_MIN;
    pWork->maxDistance = 0xFF;
    pWork->delay = timer;
}
void BattleSetActionFieldFAndDispatch(BattleActor* pActor, BattleWork* pWork, u8 value) {
    pWork->difficulty = value;
    BattleDispatchWorkState(pActor);
}
void BattleRunActorStateHandler(BattleActor* pActor) {
    BattleWork* pWork;
    BattleWork** ppWork;

    // The extra indirection is load-bearing: gcc sinks a plain `pActor->pWork`
    // load below the flag store, retail loads it right after the prologue.
    ppWork = &pActor->pWork;
    pWork = *ppWork;
    g_BattlePlayer2ComControlled = 1;
    if (g_BattleAiAppliedBehaviorLevel != g_BattleAiBehaviorLevel) {
        pWork->delay = 0;
        pWork->maxDistance = 0;
        pActor->flags &= ~2;
        pActor->distance = 0;
        pActor->flags &= ~0x38;
        pWork->flags.flags &= ~0x2000;
        g_BattleAiAppliedBehaviorLevel = g_BattleAiBehaviorLevel;
        pActor->facingOffset = pActor->sideBaseAngle + BATTLE_ANGLE_HALF_TURN;
    }
    if (pWork->flags.flags & 0x2000) {
        pActor->flags |= 2;
    }
    switch (g_BattleAiBehaviorLevel) {
    case 2:
    case 8:
    case 9:
    case 11:
    case 12:
    case 13:
        break;
    default:
        pWork->delay -= 1;
        if ((s16)pWork->delay != -1) {
            return;
        }
        break;
    }
    switch (g_BattleAiBehaviorLevel) {
    case 3:
        BattleQueueRandomMessagesAndDelay(pActor, pWork, 0);
        break;
    case 4:
        BattleQueueRandomMessagesAndDelay(pActor, pWork, 1);
        break;
    case 5:
        BattleQueueMessage3AndDelay60(pActor, pWork);
        break;
    case 6:
        BattleQueueMessages4Then3Delay60(pActor, pWork);
        break;
    case 7:
        BattleQueueMessage4AndDelay60(pActor, pWork);
        break;
    case 9:
        BattleSetRandomFacingAround800(pActor, pWork);
        break;
    case 8:
        BattleSetRandomFacingAround0(pActor, pWork);
        break;
    case 10:
        BattleCheckStateAndSetDelay60(pActor, pWork);
        break;
    case 11:
        BattleSetActionFieldFAndDispatch(pActor, pWork, 0);
        return;
    case 12:
        BattleSetActionFieldFAndDispatch(pActor, pWork, 1);
        return;
    case 13:
        BattleSetActionFieldFAndDispatch(pActor, pWork, 2);
        return;
    case 2:
        g_BattlePlayer2ComControlled = 0;
        return;
    case 1:
        BattleToggleActionFlag2000(pActor, pWork);
        break;
    case 0:
    default:
        pWork->delay = 1;
        break;
    }
    BattleUpdateActorApproach(pActor, pWork->targetAngle, pWork->maxDistance);
}
s32 BattleCheckValueAboveScaledMax(BattleActor* pActor, s32 arg1) {
    return (pActor->gaugeMax * arg1) / BATTLE_GAUGE_FRACTION_SCALE < pActor->gaugeValue;
}
