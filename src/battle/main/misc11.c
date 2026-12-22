#include "common.h"
#include "battle/battle_work.h"
#include "main/game.h"
#include "psyq/libgpu.h"

// One slot's command row (g_BattleCommandQueue + slot * 0x40): the 16 status
// words a slot's commands fill in, and the slot it is linked to.
typedef struct {
    /* 0x00 */ u8 unk0[0x1C];
    /* 0x1C */ u16 statusWords[0x10]; // the slot's status rows: the 16 masks the setup loop ANDs the slot's conditionFlags with, individual entries overwritten per command
    /* 0x3C */ u8 targetSlotId; // slot id whose bitmask is applied with this slot's; 0xFF = none
    /* 0x3D */ u8 unk3D[0x3];
} BattleCommandRow; // Size: 0x40

// Candidate scan order for target selection.
typedef struct {
    /* 0x0 */ u8 cursor;     // next entry of order[] to consider
    /* 0x1 */ u8 order[0xB]; // slot ids, in candidate order
} BattleTargetOrder; // Size: 0xC

extern u8 *g_BattleCommandQueue;

extern u8 *g_BattleEntry3StringTable;
extern u8 *g_BattleDisplayState;
extern u8 *g_BattleSpriteColumnWork;
extern void *g_BattleSlotStringTable;
extern u8 *g_BattlePrimPool;
extern u8 g_BattleCommandCodes[];
extern u8 g_BattleCommandSlotIds[];
extern u8 g_BattleSoundEnabled;
extern u8 g_BattleSlotFlags[];
extern BattleTargetOrder g_BattleTargetScan;
extern u8 D_800C204C;
extern u8 D_800C3202[];
extern u8 *g_BattleGraphicsWork;
extern volatile s32 g_BattlePrimStartIndex;

extern s32 BattleAllocHeapBlock(s32, s32);
extern void BattleSetArchive20Entry3(void);
extern void BattleReleaseEffectSlotIfChar4(u8);
extern void BattleWaitForArchiveSync(void);
extern int ArchiveDecodeAlignedSize(unsigned int entryIndex);
extern void ArchiveReadFileToBuffer(s32 index, void *pBuffer, u32 arg2, u32 flags);
extern void HeapFree(void *pMem);
extern void bzero(void *p, s32 n);
extern u8 *g_BattlePulseTrianglePrims;
extern u8 g_BattleCommandCharIndex;
extern u8 BattleFindTargetSlotInDirection(u8 arg0, u8 arg1);
extern void func_80093B08(u8 arg0);
extern u16 BattleSlotBitMask(u8 arg0);
extern void BattleBeginAnimTask(u16 arg0);
extern void BattleApplySlotMaskToEffects(u16 arg0);
extern void BattleAllocCharSlot(u8 arg0);
extern void BattleResetSlotEffectWords(u8 arg0);
extern void BattleFinishActorAnimationAndReleaseSlot(u8 arg0);
extern void BattleReleaseCharSlot(u8 arg0);
extern u8 g_BattleSlotConditions[];
extern u8 g_BattleSlotReleasedFlags[];
extern u8 g_BattleActorCharIds[];
extern u8 g_FieldPlayerWalkmeshMaterial;
extern u8 g_BattleCommandSlotMasks[];
extern u8 g_BattleCommandRecords[];
extern void BattleClearFlagC6(void);
extern void BattleClearSlotFlagsIfChar4(u8 arg0, u8 arg1);
extern u8 D_800D2C0C[];
extern void func_8009A2D4(u8 arg0);
extern void BattleBuildSpritePrimLists(u8 arg0);
extern void BattleDrawSlotValueDigitColumns(u8 arg0);
extern void BattleUpdateFrame(void);
extern u8 BattlePairTargetable(u8 arg0, u8 arg1);
extern void BattleClearSlotFlag15A1(u8 arg0);
extern void BattleRollActorActionCondition(u8 arg0, u8 *pInfo, u8 *pField);
extern u8 GameRandomByteRange(s32 arg0, u8 arg1);
extern void BattleInitSlotRowsForActor(s32 arg0, s32 arg1);
extern s32 func_800877E0(s32 arg0, s32 arg1);
extern void BattleInitActorSlotAnimation(s32 arg0, s32 arg1, s32 arg2, s32 arg3);
extern s32 BattleAdvanceCommandStep(u8 arg0, u8 arg1);
extern void BattlePlaySoundWithBaseId(u8 arg0);
extern void BattleActorInitSpriteFromSlot(void);
extern void BattleDrawCommandRowSprites(void);
extern void BattleDrawCommandSlotRows(u8 arg0, u8 arg1);
extern s32 BattleCheckCommandKeyStatusBit(u8 arg0, u8 arg1);
extern u16 g_BattleSlotCountdownTimers[];
extern u8 g_BattleGaugeCountdownTable[][8];
extern void BattleQueueOneActorCommand(u8 arg0);
extern void BattleSetSlotFlag15A1(u8 arg0);
extern u8 g_BattleSlotDisplayInitialized;
extern u8 g_BattleTargetSlot;
// array view of the same byte: the outer target loop must re-read it, which the
// scalar spelling's store-to-load fold deletes
extern u8 g_BattleTargetSlotRead[] __asm__("g_BattleTargetSlot");
extern u8 g_BattleExitState;
extern u8 D_800CCD38[];
extern u8 g_BattleCharacterRowValues[];
extern u8 g_BattleMenuEvent;
extern u8 g_BattleLastMenuEvent;
extern u8 BattleRunFourSlotCommandMenu(u8 arg0);
extern void BattlePlaySoundIfEnabled(u8 arg0);
extern void BattleSetupActorSlotDisplay(u8 arg0);
extern void BattleEnsureTargetSlotInCandidateList(u8 arg0);
extern void BattleInitPulseTrianglePrims(void);
extern void BattleMarkSlotReleased(u8 arg0); 
extern u8 BattleRunTwoSlotCommandMenu(u8 arg0);
extern u8 BattleRunQueuedSlotCommands(u8 arg0);
extern void BattleActivateSelectedCommand(u8 arg0);
extern u8 g_BattleTaskListBusy;
extern u8 g_BattleMenuEventHistory;
extern u8 g_BattleSlotDisplayValue[];
// Second name for the same bytes: the tail block's test re-reads the value it just
// stored, which cse forwards unless the load names a different object.
extern u8 g_BattleSlotDisplayValueRead[] __asm__("g_BattleSlotDisplayValue");
extern u8 g_BattleSlotStatusRows[];
extern u16 g_BattleSlotEntries[];
extern u16 g_BattleSlotDisplayValues[];
extern u16 D_800C3234[];
extern u8 D_800D32A4[];
extern u8 D_800C4928;
extern void BattleClearCommandSlots(void);
extern void BattleNoOpCallback(s32 arg0, s32 arg1);
extern s32 func_8008D598(u8 arg0, u8 arg1, u8 arg2);
extern s32 BattleAdvanceSlotMenuStateEventCommand(u8 arg0);
extern u32 func_80083948(u8 arg0);
extern void BattleAdvanceSlotMenuStateEventDisplay(u8 arg0);
extern void BattleAdvanceSlotMenuStateEventActivate(u8 arg0);
extern void BattleAdvanceSlotMenuStateEventExit(u8 arg0);
extern void BattleAdvanceSlotMenuStateEventFourSlot(u8 arg0);
extern void BattleAdvanceSlotMenuStateEventQueue(u8 arg0);
extern void BattleAdvanceSlotMenuStateEventSubMode(u8 arg0);
extern void BattleAdvanceSlotMenuStateEventRandom(u8 arg0);
extern void BattleAdvanceSlotMenuState(u8 arg0);
extern void BattleSetActorSlotDisplayMode(u8 arg0);
extern void BattleSetActorSlotMenuMode(u8 arg0);
extern void BattleAdvanceSlotMenuStateCounter(u8 arg0);
extern void BattleAdvanceSlotMenuStateAE(u8 arg0);
extern void BattleAdvanceSlotMenuStateSlotFlags(u8 arg0);
extern void BattleAdvanceSlotMenuStateSubMode(u8 arg0);
extern void BattleAdvanceSlotMenuStateRandom(u8 arg0);
extern void BattleAdvanceSlotMenuStateText(u8 arg0);

typedef struct {
    /* 0x00 */ u8 unk0[0x10];
    /* 0x10 */ u8 statDigits[3][4];
    // One word per command: the character's command bit for it, so nonzero means
    // the slot may use it. The menu handlers test one word per menu event.
    /* 0x1C */ u16 commandFlags[16];
    /* 0x3C */ u8 targetSlot; // the slot this one targets, 0xFF for none
    /* 0x3D */ u8 unk3D[0x3];
} BattleActorSlot; // Size: 0x40

// 0x2F8-byte block of actor slots plus the slot menu state that follows them.
typedef struct {
    /* 0x000 */ BattleActorSlot slot[0xB];
    /* 0x2C0 */ u8 unk2C0[0x4];
    /* 0x2C4 */ u8 queuedActionIds[0x7]; // 0xFF for no entry; BattleRunQueuedSlotCommands passes each to BattleBeginActorAction
    /* 0x2CB */ u8 unk2CB;
    /* 0x2CC */ u8 commandKey[7];
    /* 0x2D3 */ u8 actorIndex; // the slot the queued command is being built for
    /* 0x2D4 */ u8 gaugeValue; // the reading the menu spends, the second index of the g_BattleGaugeCountdownTable[max * 8 + value] pair
    /* 0x2D5 */ u8 gaugeMax; // its value at menu entry, the first index of that pair and the row func_8007FBE0 draws
    /* 0x2D6 */ u8 commandKeyLength; // commandKey bytes filled, 0 for no command
    /* 0x2D7 */ u8 unk2D7[0x3];
    /* 0x2DA */ u8 count; // queued commands, the row the command tables are indexed by
    /* 0x2DB */ u8 commandFinished; // 0 while a queued command runs, 1 once it has; BattleWaitWhileStateIs8 and func_80079778 spin on it
    /* 0x2DC */ u8 unk2DC;
    /* 0x2DD */ u8 menuState; // the state each menu event handler switches to
    /* 0x2DE */ u8 eventHandled; // handlers set it to release the update wait loop
    /* 0x2DF */ u8 gaugeCost; // gauge points the confirmed command spends; BattleAdvanceCommandStep also uses it as the step index into the action-id table
    /* 0x2E0 */ u8 colorShift; // subtracted from each colour byte of the slot's prims after << 4
    /* 0x2E1 */ u8 commandQueued; // set when a handler queued its command, so its next call returns at once
    /* 0x2E2 */ u8 lastMenuState; // the menuState the current frame was built for
    /* 0x2E3 */ u8 gaugeSpent; // set when a confirmed command spent gauge; func_80080160 then folds the leftover reading into the slot display value
    /* 0x2E4 */ u8 unk2E4;
    /* 0x2E5 */ u8 unk2E5;
    /* 0x2E6 */ u8 commandId; // the picked command, indexes the 0x10-byte command entry rows
    /* 0x2E7 */ u8 unk2E7;
    /* 0x2E8 */ u8 targetSlot; // the slot being selected, the menu's copy of slot[].targetSlot
    /* 0x2E9 */ u8 commandAppended; // set once BattleAppendCommandRecord has run; both append paths return at once
    /* 0x2EA */ u8 menuRunning; // 1 while a slot menu run is in progress; cleared together with eventHandled
    /* 0x2EB */ u8 charRedrawFlags[0xB];
    /* 0x2F6 */ u8 repeatPending; // the last event was this one, so take it as a repeat
    /* 0x2F7 */ u8 unk2F7;
} BattleActorSlots; // Size: 0x2F8

/* 99.39% (264 bytes, 66 insns - retail's exact size): the residual is ONE
   register pair swapped. Retail count=$t0, limit=$t1, color=$t2 with the
   in-loop 0x12 in the caller-saved $v1; this body gives color=$t0 (0xC and
   0x12 both through it), limit=$t1, count=$t2. cc1 -dg shows color is the FIRST
   allocno global_alloc processes and count the LAST (processing order
   "78 79 76"), i.e. colour is weighted as live inside the loop while count is
   referenced only in the entry block and after the loop - no C spelling moves
   count's live range. Measured dead: color as s16 (99.39, same swap), as
   u32/s32/u8 (97.88, +4 bytes), colour declared or assigned first (99.39 /
   96.44), *pSrc with pSrc++ (99.09, also moves the pSrc base into $a1), 0xC
   written inside the loop (96.82, li stays in-loop in $v1 and limit takes
   $t0), 0x12 as a literal or as 0xC+6 (94.39, GCSE hoists both constants into
   $t0), dropping new_var for a plain "if (arg0 > 1)" guard (different
   allocation, both colour values in $t0), and "u8 count = arg1;" as an
   initialised declaration instead of an assignment (99.39, identical bytes).
   Two 4-minute permuter runs (base 245 -> 50 -> 40) plus two 3-minute runs
   (PERMUTER_NONE, base 60 best 60 / 1368 iterations; and base 40 best 40 /
   1495 iterations, round 405) found nothing. Retail's 0xC in $t2 and 0x12 in
   $v1 are two different registers, so the original was not one variable; a
   plain 0x12 literal is hoisted by GCSE, so that spelling is out too. The two
   requirements - one hard register for the 0xC and a re-materialised 0x12 -
   are not reachable from one variable.
   The -dl dump of this body proves the swap is unreachable rather than
   untested: global_alloc processes allocnos by
   floor_log2(refs) * refs / live_length * mode_size, and this body gives
   count 4 refs / 49 insns / 1 byte = 0.16, limit 4 refs / 36 insns / 4 bytes =
   0.89, color 7 refs / 28 insns / 2 bytes = 1.00, so the order is color,
   limit, count and the three loop-live temporaries take $t0/$t1/$t2 in that
   order. Count's terms are pinned by the machine code: 4 RTL refs are exactly
   the move, the masked compare, the branch-set and the final store, its
   49-insn live range is entry to the last store, and it must be QI because
   retail's copy from arg1 is a bare "move" with no zero-extend (an s32 count
   would need an andi there, i.e. 67 insns). No C spelling moves it above
   limit's 4-byte 0.89. A third 3-minute permuter run (round 418, base 40 best
   40, 1474 iterations) found nothing, and tools/rounds/levers.md's margin rule
   settles it: a 6x quotient gap is a different function, not a missing
   spelling. One reading note kept for the next attempt: retail's 0xC is
   materialised in the PREHEADER and 0x12 re-materialised inside the loop, so
   0x910 gets 0xC on every iteration; "(color = 0x12)" is the only spelling
   whose shape (invariant held, 0x12 in-loop) matches, and it is the
   first-iteration/next-iteration reading of the same bytes - "color + 6" for
   the 0x914 store instead lets GCSE hoist both constants (94.39, still 66
   insns / 264 bytes, 26 differing lines). try_flags: gcc-2.6.0-psx 99.39,
   gcc-2.7.2-cdk-psx 85.14, so the preset is not the way out.
   Round 547 re-measured from the stored body (99.39, same 16-line count/colour
   swap) and added the one spelling the list above was missing, TWO variables
   ("u16 color = 0xC; u16 colorNext = 0x12;" beside each other): 91.44, still
   retail's 66 insns / 264 bytes, but cc1 hoists BOTH constants to the
   preheader ($t3 = 0xC, $t2 = 0x12) - so retail's in-loop "li v1,0x12" is not
   a second hoisted variable either. A fourth permuter run (3 min, base 40
   best 40, 1377 iterations) found nothing. */
// PARKED 99.39% (264 bytes, 66 insns - retail's exact size): count/color swapped.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc11", func_8007FBE0);
#else
void func_8007FBE0(u8 arg0, u8 arg1) {
    u8 count;
    s32 new_var;
    u16 color;
    s32 limit;
    u8 *pBase;
    u8 *pSrc;
    s32 i;

    count = arg1;
    if (arg0 == arg1) {
        count = arg1 - 1;
    }
    new_var = 0;
    i = 0;
    if (arg0 - 1 > new_var) {
        pBase = g_BattleGraphicsWork;
        color = 0xC;
        do { limit = arg0 - 1; pSrc = D_800C3202; } while (0);
        pSrc += arg0 * 6;
        do {
            *(u16 *)(pBase + (i * 2 + g_BattlePrimStartIndex) * 0x10 + 0x910) = color;
            *(u16 *)(pBase + (i * 2 + g_BattlePrimStartIndex) * 0x10 + 0x912) = pSrc[i] + 0x5E;
            *(u16 *)(pBase + (i * 2 + g_BattlePrimStartIndex) * 0x10 + 0x914) = (color = 0x12);
            *(u16 *)(pBase + (i * 2 + g_BattlePrimStartIndex) * 0x10 + 0x916) = pSrc[i] + 0x5E;
            i++;
        } while (i < limit);
    }
    g_BattleDisplayState[0x97] = count;
    g_BattleDisplayState[0x98] = *(u8 *)&g_BattlePrimStartIndex;
}
#endif

void BattleFreeStringTableAE(void) {
    if (g_BattleDisplayState[0xAE] != 0) {
        HeapFree(g_BattleSlotStringTable);
        g_BattleDisplayState[0xAE] = 0;
    }
}

void BattleLoadStringTableAE(u8 arg0) {
    s32 type;

    if (g_BattleDisplayState[0xAE] != 0) {
        return;
    }
    BattleWaitForArchiveSync();
    if (g_BattleSlotFlags[arg0 * 8] == 0) {
        type = 1;
    } else {
        type = 2;
    }
    BattleSetArchive20Entry3();
    g_BattleSlotStringTable = (void *)BattleAllocHeapBlock(ArchiveDecodeAlignedSize(type), 0);
    ArchiveReadFileToBuffer(type, g_BattleSlotStringTable, 0, 0x80);
    BattleWaitForArchiveSync();
    g_BattleDisplayState[0xAE] = 1;
}

void BattleFreeStringTable96(void) {
    if (g_BattleDisplayState[0x96] != 0) {
        HeapFree(g_BattleEntry3StringTable);
        g_BattleDisplayState[0x96] = 0;
    }
}

void BattleLoadStringTable96(void) {
    s32 pBuffer;

    if (g_BattleDisplayState[0x96] == 0) {
        BattleWaitForArchiveSync();
        BattleSetArchive20Entry3();
        pBuffer = BattleAllocHeapBlock(ArchiveDecodeAlignedSize(3), 0);
        g_BattleEntry3StringTable = (u8 *)pBuffer;
        ArchiveReadFileToBuffer(3, (void *)pBuffer, 0, 0x80);
        BattleWaitForArchiveSync();
        g_BattleDisplayState[0x96] = 1;
    }
}

void BattleAllocDrawBuffer(void) {
    u8 *pBuffer;

    pBuffer = (u8 *)BattleAllocHeapBlock(0x5DA4, 0);
    g_BattleSpriteColumnWork = pBuffer;
    bzero(pBuffer, 0x5DA4);
    *(volatile u16 *)(g_BattleSpriteColumnWork + 0x5D9C) = 0xA0;
    *(volatile u16 *)(g_BattleSpriteColumnWork + 0x5D9E) = 0x64;
}


/* 91.24% (468 bytes / 117 insns - retail's own instruction count, and every
   loop register retail's): the quotient is a u8, which is what the "andi
   v1,a3,0xff before the branch but the raw quotient in the addiu" pair was
   saying. With `s32 n` the body is 118 insns / 472 bytes and rotates the whole
   caller-saved set by one (v=a2, offset=a3, n=v0, digits=a1, mfhi=t3); with
   `u8 n` v=a1, offset=a2, digits=a0, n=a3, both masked copies in v1, the 0xFF in
   t2, i in t1, D_800D2C0C in t0 - retail exactly - because a QI pseudo may keep
   the unmasked srl result in its register (the store's addiu reuses it) and is
   masked at each SI use, which gcc cse's into retail's single andi.
   SOURCE ORDER IS IRRELEVANT HERE: writing `n = v / 100; digits = 0;` before the
   three 0xFF stores instead of after them measures the identical 91.24 / 468 /
   117 (sched1 puts the division back where retail has it either way).
   What is LEFT is one allocator artifact, the mfhi scratch: retail
   `mfhi v0 / srl a3,v0,5` at both divisions, ours `mfhi t3 / srl a3,t3,5`, so
   the third 0xFF store's address stays live across it in v0 (retail has
   `sb t2,10(v0)` BEFORE the mfhi and `move a0,zero` in the beqz delay slot, ours
   has them the other way round). Everything still differing downstream is the
   consequence: retail's three tail address temps take v1 and the
   g_BattleCommandQueue base loads v0, ours mirror those two.
   cc1 -da/-dl on this body: the 15 global allocnos are processed
   115 138 136 77 75 179 166 84 134 86 89 180 74 96 72 and land 115/138 in v1,
   77 in a0, 75 in a1, 179 in a2, 84/134 in a3, 166 in s0, 72 in s1, 74 in t1,
   96 in t2 - retail's hand-out - while NO allocno holds t3: the mfhi
   destination is not in the disposition list and global_alloc prints
   "Spilling reg 11" twice, i.e. t3 is a spill slot for the mfhi qty, not a
   priority contest a spelling can re-rank. Treat the residual as parked.
   Measured dead on this body or the s32-n one: an explicit running byte offset
   (`offset = 8; offset += 4; pSrc += 2`) 85.22, `s32 v` 89.62 at 476 bytes,
   declaration order, and two 4-minute permuter runs (base 245 -> 50 -> 40). cdk
   gives 93.74, so it is not a preset question. Round 306's address-spike note
   still holds: the per-store address is base-first `(queue + arg0*0x40) + off`,
   and `(g_BattleCommandQueue + arg0 * 0x40)[off + 8]` commutes the addu (87.12).
   objdiff's percentage is not monotone for this pair - the 118-insn body scores
   91.69, the 117-insn one 91.24 - judge by the instruction count. */

// Round 490: re-measured 91.24% / 468 bytes / 117 insns (unchanged). One new datum: `u8 digits` measures 90.09% / 476 / 119, so the digits counter stays s32. The named blocker is unchanged: the mfhi result is spilled to t3 (global_alloc "Spilling reg 11") where retail has v0, because retail completes the third 0xFF store before the mfhi.
// Round 505: re-measured 91.24% / 468 bytes / 117 insns == retail's count. New datum: moving 'n = v / 100' ABOVE the three 0xFF stores gives byte-identical output (cc1 normalises the order), so the split 'retail sb t2,10(v0) before mfhi' cannot be bought with source order - it is sched2/reorg choosing ours: fill the lw delay slot with 'move a0,zero' and put the sb in the beqz slot. Parked.
// Round 629: re-measured 91.24% / 468 bytes / 117 insns (== retail's count). Two new datum, both no help: the source byte written as 'D_800D2C0C[i*2-4]' is byte-identical to '[(i-2)*2]' (91.24), and the three 0xFF stores as a chained 'p[8]=p[9]=p[10]=0xFF' through a pEntry local drops to 79.96% / 432 bytes / 108 insns (it merges/reshapes the stores), so the three separate statements are load-bearing. Named residual unchanged: mfhi lands in t3 (spill slot, global_alloc 'Spilling reg 11') where retail has v0, so ours puts the third sb in the beqz delay slot and retail puts 'move a0,zero' there; every downstream register mirror follows. Not a source-order question (cc1 normalises it, round 505) and not a preset (cdk 93.74).
// Round 647: re-measured 91.24% / 468 bytes / 117 insns (retail's 117), base body unchanged. NEW: a do{}/while(0) barrier between the third 0xFF store and 'n = v / 100' DOES buy retail's block-1 order (sb t2,10(v0) before mfhi v0, and move a0,zero in the beqz delay slot) but costs the multu hoist - the magic constant and multu move into the block, 118 insns / 88.15%. Putting 'n = v / 100' above the stores as well restores 117/91.24 with the barrier having no effect. The second division ('n = v / 10' inside the L17 block) keeps mfhi t3 in every shape tried. Root cause unchanged: 11 live call-clobbered quantities at mfhi (v0,v1,a0-a3,t0-t2 + mfhi), so the allocator spills to t3; retail frees v0 by completing the store first.
// Round 657: re-measured 91.24% / 468 bytes / 117 insns (retail's exact count), base body unchanged - the note above is still exact. ONE NEW DATUM, and it is decisive for the mechanism: the SAME body under gcc-2.6.0 (tools/scripts/try_flags.sh battle/main/misc11 func_8007FF14 --gcc gcc-2.6.0-psx) is 99.49% at retail's size with BOTH mfhi/mfhi-shift sites in retail's v0 - so the whole mfhi t3 residual is gcc 2.7.2's div expansion, not the C, and the only lines 2.6.0 still differs on are the two tail stores of the /10 block and the final store (retail sums addu v1,a2,a0 first and adds the base into it; 2.6.0 sums into v0 and adds into the base register) - a 2-register caller-saved swap. Measured dead on the 2.6.0 body, do not repeat: a do{}/while(0) barrier after 'v -= n * 10' (99.49), one before the final store (99.49). Measured dead on the 2.7.2 body this round: 'digits + i * 4' instead of 'i * 4 + digits' (identical, 91.24) and the two tail stores in array-index form 'g_BattleCommandQueue[(arg0 << 6) + i * 4 + digits + 8]' (88.41). The unit cannot switch to 2.6.0 anyway: BattleSetActorFlag34 drops to 97.00 and BattleFindMinValueOtherSlot to 99.69 under it, so a carve would have to be the single 0x8007FF14..0x800800E8 range (both neighbours are 100.00 under either compiler) AND would still sit at 99.49. Park on the div-expansion wall.
// Round 677: re-measured 91.24% / 468 bytes / 117 insns (retail's count) under the unit's Default preset; body unchanged and the round-657 note still exact. Fresh 2.6.0 unit screen (try_flags --all --gcc gcc-2.6.0-psx): func_8007FF14 99.49, BattleFindMinValueOtherSlot 99.69, BattleSetActorFlag34 97.00, all seven other C functions 100.00 - so the unit cannot switch, and a carve of 0x8007FF14..0x800800E8 would still need this body at 100.00. NEW: the 2.6.0 residual is exactly EIGHT lines, both tail address computations - retail 'addu v1,a2,a0 / lui v0 / lw v0 / addu v0,v0,s0' with ours mirrored into v0 (sum) and v1 (base); the closing 'addu v1,v1,v0' is identical, so it is one caller-saved local-alloc tie repeated in the two blocks. Measured dead on the 2.6.0 body this round: one named sum local feeding BOTH tail stores, 92.33 (its live range spans digits++, which rotates the whole caller-saved map), separate one-use sumA/sumB locals, byte-identical 99.49 (copy-propagated away), and the operand order digits + i * 4, byte-identical 99.49. lever.py lookups (mfhi mult div expansion spill regalloc; regalloc swapped v0 v1 tie mirror) name nothing new: the a-short-temp-merged and a-u8-local-staging entries only restate this park. Parks on the div-expansion wall under 2.7.2 and on a 2-register local-alloc tie under 2.6.0.
// Round 700: re-measured 91.24% / 468 bytes / 117 insns (retail's count) under the unit's Default preset; body unchanged, the round 647/657/677 notes are still exact. Fresh datum this round: gcc-2.6.0 is still 99.49 (try_flags), so the whole mfhi residual is 2.7.2's div expansion - 2.6.0 keeps multu/mfhi far enough apart that sb t2,10(v0) is scheduled BEFORE the mfhi, which frees v0; a carve would not match either, because 2.6.0's own residual is the two tail addu mirrors. NEW spelling measured dead this round: the hundreds-digit branch with BOTH arms assigning digits (if (n != 0) { ...; digits = 1; } else { digits = 0; }) is 90.21% / 476 bytes / 119 insns - two extra instructions, do not retry. Mechanism now on one axis: global_alloc runs before sched2, and at alloc time the third 0xFF store still sits after the mfhi, so its address pseudo holds v0 across the divide and the mfhi qty spills to t3 (global_alloc 'Spilling reg 11'); sched2 then sinks that sb into the beqz delay slot, giving 'beqz / sb' where retail has 'sb / mfhi / beqz / move a0,zero', and the sum->v0 / base->v1 mirror in both tail blocks follows from it. Only sched1 placing an independent store across the divide fixes it and source order cannot reach it (rounds 505/647). 91.24 is below 99, so per the lane rules no permuter run.
// Round 717: re-measured 91.24% / 468 bytes / 117 insns (retail's count) under the unit's Default preset; body unchanged, rounds 647/657/677/700 still exact. Residual is one axis only: mfhi lands in the t3 spill slot, so ours sinks the third 0xFF store into the beqz delay slot where retail has 'sb / mfhi v0 / beqz / move a0,zero' and every later register mirrors (sum<->base in both tail blocks). Still below 99, so no permuter run.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc11", func_8007FF14);
#else
void func_8007FF14(u8 arg0) {
    s32 i;
    u8 v;
    u8 n;
    s32 digits;

    func_8009A2D4(arg0);
    for (i = 2; i < 5; i++) {
        v = D_800D2C0C[(i - 2) * 2];
        *(u8 *)(g_BattleCommandQueue + (arg0 << 6) + i * 4 + 8) = 0xFF;
        *(u8 *)(g_BattleCommandQueue + (arg0 << 6) + i * 4 + 9) = 0xFF;
        *(u8 *)(g_BattleCommandQueue + (arg0 << 6) + i * 4 + 0xA) = 0xFF;
        n = v / 100;
        digits = 0;
        if (n != 0) {
            v -= n * 100;
            *(u8 *)(g_BattleCommandQueue + (arg0 << 6) + i * 4 + 8) = n + 0x83;
            digits = 1;
        }
        n = v / 10;
        if (n != 0 || digits != 0) {
            v -= n * 10;
            *(u8 *)(g_BattleCommandQueue + (arg0 << 6) + (i * 4 + digits) + 8) = n + 0x83;
            digits++;
        }
        *(u8 *)(g_BattleCommandQueue + (arg0 << 6) + (i * 4 + digits) + 8) = v + 0x83;
    }
    BattleAllocDrawBuffer();
    if (g_BattleActorCharIds[arg0] != 7) {
        BattleBuildSpritePrimLists(arg0);
        BattleUpdateFrame();
        BattleDrawSlotValueDigitColumns(arg0);
        BattleUpdateFrame();
        g_BattleDisplayState[0xAD] = 1;
        g_BattleDisplayState[0xC7] = 1;
    }
}
#endif





void BattleResetActorDrawState(u8 arg0) {
    s32 index;

    g_BattleDisplayState[0xAD] = 0;
    g_BattleDisplayState[0xC7] = 0;
    g_BattleDisplayState[0xA8] = 0;
    index = arg0 * 8;
    if (g_BattleSlotFlags[index] == 2) {
        g_BattleSlotFlags[index] = 1;
    }
    HeapFree(g_BattleSpriteColumnWork);
}

// PARKED 95.01% (2424 bytes / 606 insns against retail's 2436 / 609): the whole
// 610-instruction body, three instructions SHORT of retail. Round 475 moved it from
// 92.56 to 95.01 with four measured edits:
//   (a) the per-slot row is now a typed struct access -
//       `((BattleCommandRow *)(g_BattleCommandQueue - -(arg0 * 0x40)))->statusWords[K]`
//       (double negation, lever c-double-negation-on-a-slot-stride-from-a-pointer-global)
//       - which gives retail's base-first `addu v1,v1,v0` at the 0x1C/0x20/0x24/0x2E
//       stores; the plain row subscript is index-first there. It does NOT flip the two
//       0x3C (`targetSlotId`) sites, which stay mirrored (`addu v1,s1,v1` against
//       retail's `addu v1,v1,s1`), and the negation there costs a `negu` + `subu`,
//       so those two keep the raw `((u8 *)(g_BattleCommandQueue + arg0 * 0x40))[0x3C]`.
//   (b) `((BattleWork *)g_BattleDisplayState)->panelMode[arg0]` / ->panelActive[arg0] /
//       ->slotMarks[arg0] instead of `*(u8 *)(state + (arg0 + 0x90))`: the struct
//       displacement gives retail's base-first `addu v0,v0,a1`. Same lever, three sites
//       plus the loop guard.
//   (c) the status-row loop reads `*(u16 *)(g_BattleSlotStatusRows + rowOffset)` with
//       rowOffset (`arg0 * 0x170`) a hoisted local - the typed
//       `g_BattleWorkBlock[arg0].conditionFlags` re-forms the base per iteration the way
//       retail does but leaves the 0x7A in the `lhu` displacement, which is a different
//       instruction word. Keeping the symbol's own address is the only matchable spelling.
//   (d) a `u8 *pQueue = g_BattleCommandQueue` local assigned BEFORE the gauge read makes
//       retail's single load feed both 0x2D5/0x2D4 stores (the two subscripts reload), and
//       `i = 0; rowOffset = ...; for (; i < 0x10; i++)` puts retail's `move a2,zero` in
//       its preheader slot.
// Open residuals, 264 side-by-side lines of which only ~30 are not branch-target
// cascades: (i) the two targetSlotId `addu` mirrors; (ii) retail's single row pointer
// shared by the 0x36/0x24 stores in the char-7 arm (a pointer local there took the body
// to 93.97 and then lost instructions elsewhere); (iii) mine re-truncates arg0
// (`andi v0,s2,0xff` + `sll v0,v0,0x6`) where retail does `sll v0,a1,0x6`, and an
// `andi a1,s2,0xff` sits two instructions late; (iv) g_BattleSlotFlags' base is hoisted
// into $s3 across the tail loop where retail re-forms it through $at. The body is now
// THREE instructions shorter than retail, so the next step is finding which of retail's
// three extra instructions (`andi`s and the row pointer) the spellings dropped.
// Tried and no help: typed BattleWorkBlock tables (disp), plain row subscript, cast-first
// sum, pQueue per statement.
// Round 488 re-parked at the same 95.01 / 2424 / 606 after measuring:
//   (preset leg, closed) try_flags --all: gcc-2.6.0 gives 96.34 for this function but
//       drops two already-matched neighbours (BattleFindMinValueOtherSlot 99.69,
//       BattleSetActorFlag34 97.00), and gcc-2.7.2-cdk gives 85.02 and breaks four
//       (BattleLoadStringTableAE 92.78, BattleResetActorDrawState 88.67,
//       BattleFindMinValueOtherSlot 79.22, BattleQueueCommandFE 73.89). The unit stays
//       Default. -G0 is byte-identical (95.01), -O1 is 82.54, -O3 will not compile it.
//   (targetSlotId typed, NEUTRAL) `((BattleCommandRow *)(g_BattleCommandQueue +
//       arg0 * 0x40))->targetSlotId` at the two 0x3C sites (the struct-member-displacement
//       route of lever c-struct-member-displacement-flips-a-reloaded-global-base) is
//       byte-identical to the raw `[0x3C]` form: the `addu` stays index-first. Kept
//       because it is the readable spelling at the same 95.01 / 2424 / 606.
//   (the tail is the 7-instruction hole) retail's `if (q[0x2E3])` block is 23 insns
//       against this body's 16, and the difference is BOTH a redundant reload and a
//       per-access address form: retail forms `lui $at,%hi` + `addu $at,$at,a0` +
//       `lbu/sb %lo($at)` for each of its four refs to g_BattleSlotDisplayValue (a0 =
//       arg0 * 8) while every plain spelling here hoists ONE `lui/addiu` base + `addu`
//       into a register and reuses it. Probed with cc1_probe on this unit: `+=`,
//       `A[i] = A[i] + x`, four refs and two refs all give the hoisted `la` + `andi
//       0xff`; `extern volatile u8` gives retail's extra reload but STILL hoists the
//       `la`. No probed spelling gives both, so the hole is a named blocker, not an
//       untried spelling. Also evidence against retyping 0x800D32A0 as one 8-byte-row
//       struct: g_BattleSlotDisplayValue/Flags/gauge are bytes 0/1/4 of one 8-byte
//       row, yet retail addresses each through its own symbol with its own $at.
// PARKED 96.45% (2424 bytes / 606 insns against retail 2432 / 608). Round 513 took it
// from 95.01 to 96.45 with one edit: the final countdown store now reads its source
// through the timers symbol own base, `g_BattleSlotCountdownTimers[arg0 - 0xB]`
// (g_BattleSlotDisplayValues is exactly 0x16 before it, the idiom misc1.c already
// uses), so retail one `lui a1/addiu a1` base plus the -0x16 displacement appears
// instead of two $at formations.
// Residual, in address order, all measured on this body:
//   (a) the `andi a1,s2,0xff` that retail puts in the first `bne` delay slot is
//       rematerialised three instructions later here (and the char-4 arm then needs
//       one extra `andi v0,s2,0xff` before its `sll`): 1 insn of the 2-insn gap.
//   (b) the loop re-forms nothing: retail does `lui at %hi(g_BattleSlotFlags)` +
//       `addu at,at,v0` + `lbu %lo(at)` on every iteration, this body hoists the
//       address once into s3 before the loop (the known unsolved "gcc keeps a
//       symbol address in a callee-saved register across calls" lever).
//   (c) the tail `if (g_BattleCommandQueue[0x2E3])` block: retail forms
//       `lui at %hi(g_BattleSlotDisplayValue)` + `addu at,at,a0` FOUR times (23
//       insns), this body hoists one `la` and reuses it (16). The park note of
//       round 488 probed every spelling here and recorded it as a blocker; the one
//       new datum is that gcc-2.6.0 hoists it too, so it is not a 2.6.0 body either.
//   (d) two `addu` operand orders stay mirrored (`addu v1,s1,v1` for retail
//       `addu v1,v1,s1`) at the targetSlotId sites, and `andi v1,s2,0xff` vs
//       `andi a0,s2,0xff` at the panelMode clear.
// Preset legs re-measured this round on this body: unit flags 96.45, gcc-2.6.0
// 97.76 (it closes (a) and (b) but not (c), and it drops two already-matched
// neighbours of this unit), cdk 85.02 per round 488. -G0 was byte-identical.
// PARKED 96.61% (2420 bytes / 605 insns against retail 2432 / 608). Round 526 took it
// from 96.45 with one edit: the targetSlotId local is `s32 v` and not `u8 v` - a u8
// local re-truncates the loaded byte (`andi v1,a0,0xff`) for the 0xFF test, while the
// s32 copy compares the lbu'd value directly, retail's shape (the cross-mode-tie
// lever, same unit: func_80080C94's round-490 note). 2424 -> 2420 bytes, 606 -> 605.
// Residuals, all re-measured on this body this round:
//   (a) tail `if (q[0x2E3])` block (the biggest hole, 23 retail insns vs 16): written
//       this round as `A[i] = A[i] + q[0x2D4]; if (A[i] > 0x1C) A[i] = 0x1C;` which
//       DOES produce retail's reload shape (`lbu` again for the sltiu) - but gcc
//       forwards the store instead, keeps `andi v0,v0,0xff`, and still hoists ONE
//       `lui/addiu` base into $v1 where retail re-forms `lui at` + `addu at,at,a0`
//       four times. Why retail cannot hoist: its index byte is live in $v1 there
//       (`andi v1,s2,0xff` at the panelMode clear) while this body's copy is in $a0
//       and $v1 is free - an upstream allocator hand-out, not a spelling.
//   (b) the tail loop re-forms nothing: retail does `lui at %hi(g_BattleSlotFlags)` +
//       `addu at,at,v0` per iteration, this body hoists the base into $s3. Same cause
//       as (a): retail has no free callee-saved register, this body has one.
//   (c) the two `targetSlotId` `addu`s stay index-first (`addu v1,s1,v1`) where retail
//       is base-first. Closed this round as a spelling question: the offset-term-first
//       form `arg0 * 0x40 + g_BattleCommandQueue` and the `[arg0]` pointer-subscript
//       form are both byte-identical to the base-first sum (the address legitimiser
//       canonicalises index-first, lever a-addu-index-first-is-the-legitimiser), and
//       the `- -(arg0 * 0x40)` negation that works at the 0x1C/0x20/0x24/0x36 stores
//       emits `sll s1` + `negu s1,s1` + `subu` here because the scaled index is shared
//       by both sites (2424 bytes / 96.17). Do not retry (c).
//   (d) retail loads `targetSlotId` TWICE at the 0xFF test (`lbu a0` for the call,
//       `lbu v1` for the compare); every spelling here cse's them into one lbu.
// Naming the mask table by the separate labels the original object uses
// (`D_800C3238`, `D_800C323C`, `D_800C324E` instead of `D_800C3234[4]/[13]`) matches
// those three relocations but rotates the $a0/$a1 hand-out before them and measures
// 95.89; the array form stays.
// PARKED 96.61% (2420 bytes / 605 insns against retail 2432 / 608). Round 526 took it
// from 96.45 with one edit: the targetSlotId local is `s32 v` and not `u8 v` - a u8
// local re-truncates the loaded byte (`andi v1,a0,0xff`) for the 0xFF test, while the
// s32 copy compares the lbu'd value directly, retail's shape (the cross-mode-tie
// lever, same unit: func_80080C94's round-490 note). 2424 -> 2420 bytes, 606 -> 605.
// Residuals, all re-measured on this body this round:
//   (a) tail `if (q[0x2E3])` block (the biggest hole, 23 retail insns vs 16): written
//       this round as `A[i] = A[i] + q[0x2D4]; if (A[i] > 0x1C) A[i] = 0x1C;` which
//       DOES produce retail's reload shape (`lbu` again for the sltiu) - but gcc
//       forwards the store instead, keeps `andi v0,v0,0xff`, and still hoists ONE
//       `lui/addiu` base into $v1 where retail re-forms `lui at` + `addu at,at,a0`
//       four times. Why retail cannot hoist: its index byte is live in $v1 there
//       (`andi v1,s2,0xff` at the panelMode clear) while this body's copy is in $a0
//       and $v1 is free - an upstream allocator hand-out, not a spelling.
//   (b) the tail loop re-forms nothing: retail does `lui at %hi(g_BattleSlotFlags)` +
//       `addu at,at,v0` per iteration, this body hoists the base into $s3. Same cause
//       as (a): retail has no free callee-saved register, this body has one.
//   (c) the two `targetSlotId` `addu`s stay index-first (`addu v1,s1,v1`) where retail
//       is base-first. Closed this round as a spelling question: the offset-term-first
//       form `arg0 * 0x40 + g_BattleCommandQueue` and the `[arg0]` pointer-subscript
//       form are both byte-identical to the base-first sum (the address legitimiser
//       canonicalises index-first, lever a-addu-index-first-is-the-legitimiser), and
//       the `- -(arg0 * 0x40)` negation that works at the 0x1C/0x20/0x24/0x36 stores
//       emits `sll s1` + `negu s1,s1` + `subu` here because the scaled index is shared
//       by both sites (2424 bytes / 96.17). Do not retry (c).
//   (d) retail loads `targetSlotId` TWICE at the 0xFF test (`lbu a0` for the call,
//       `lbu v1` for the compare); every spelling here cse's them into one lbu.
// Naming the mask table by the separate labels the original object uses
// (`D_800C3238`, `D_800C323C`, `D_800C324E` instead of `D_800C3234[4]/[13]`) matches
// those three relocations but rotates the $a0/$a1 hand-out before them and measures
// 95.89; the array form stays.
// PARKED 96.61% (2420 bytes / 605 insns against retail 2432 / 608). Round 535 re-measured the round-526 body unchanged.
// LAYOUT CHECKED AND NOT THE BLOCKER: the table is jtbl_8006FE7C, i.e. +0x0 of
// misc11's .rodata range [0x38C, c] (absolute 0x8006FE7C, parity 4), and cc1's
// .align 3 at internal offset +0 emits no pad, so the C table would land on retail's
// bytes - the parity-4 split case of levers g-parity-4-split-is-the-route-for-a-4-mod-8-tail-table
// (world_map misc11_c, round 452, check_bin OK). The +4 class in this range was the
// seven 8-word tables at +0x194+n*0x20, and those now live in main/misc11_b. So this
// park is body-only: 3 instructions short of retail's 608.
// Residuals, all re-measured:
//   (a) tail if (q[0x2E3]) block (23 retail insns vs 16): needs a redundant RELOAD
//       AND a per-access lui at,%hi + addu at,at,idx address, which no volatile-free
//       spelling gives (levers: a-retail-recompile-instruction-count-hole, round 488).
//   (b) the tail loop re-forms nothing here: retail does lui at + addu at,at,v0 per
//       iteration, this body hoists the base into $s3 - retail has no free
//       callee-saved register there, an upstream allocator hand-out.
//   (c) the two targetSlotId addus stay index-first; closed as a spelling question
//       (levers b-the-double-negation...-shared-index, round 526 + companion).
//   (d) retail loads targetSlotId twice (lbu a0 for the call, lbu v1 for the
//       compare); the s32 v local is the closest reachable shape (round 526).
// Preset leg closed: gcc-2.6.0 scores 96.34 here but drops BattleFindMinValueOtherSlot
// to 99.69 and BattleSetActorFlag34 to 97.00; cdk 85.02 and breaks four. Stays Default.
// PARKED 97.40% (2432 bytes = retail's EXACT size, 608 insns) - round 575.
// NEW: the tail if (q[0x2E3]) block's three g_BattleSlotDisplayValue sites written
// through a NAMED byte offset (i = arg0 * 8; then *(u8 *)(g_BattleSlotDisplayValue + i))
// stop cc1 folding the sum into one hoisted base and emit retail's per-site
// lui at,%hi / addu at,at,i / lbu|sb %lo(at) shape: 96.61 -> 97.40, 2420 -> 2432
// bytes (retail's exact .size), 234 differing lines. That closed old residual (a)'s
// address form; what the block still lacks is retail's FOURTH address form (its
// sltiu reads memory again) - this body forwards the sb and emits andi v0,v0,0xff.
// The same named-offset spelling on the tail LOOP's g_BattleSlotFlags read is
// BYTE-IDENTICAL to the array form, so that loop still hoists &g_BattleSlotFlags[arg0*8]
// into $s3 where retail re-forms it with $at (no free callee-saved register there).
// Still open: the double lbu 0x3C of targetSlotId, the index-first addu v1,s1,v1,
// and andi v0,s2,0xff + sll v0,v0,0x6 where retail reuses the masked $a1.
// PARKED 97.99% (2444 bytes / 611 insns against retail 0x984 = 2436 / 609). Round 615.
// TWO FACTS THE EARLIER NOTES GOT WRONG, both re-measured this round:
//   (1) retail is NOT 0x980: 'mips-linux-gnu-nm -S expected/asm/battle/main/misc11.s.o'
//       prints '00000580 00000984 T func_80080160'. The round-575 body was 0x980,
//       i.e. 4 bytes / one instruction SHORT, so no spelling of it could ever link.
//   (2) the tail 'if (q[0x2E3])' block is no longer a hole: it is now instruction-
//       identical to retail (0x874..0x8c8 here against retail's 0xdf4..0xe40,
//       including the third $at formation and the re-read after the store).
// THE MISSING INSTRUCTION WAS A RELOAD, AND 'volatile' ON THE CLAMP'S LOAD PRODUCES
// IT IN RETAIL'S ORDER: 'if (*(volatile u8 *)(g_BattleSlotDisplayValue + i) > 0x1C)'.
// 97.40 -> 97.99, 2432 -> 2444 bytes. A plain read is forwarded by cse to the stored
// value + 'andi 0xff' (that shape is 4 bytes short); an __asm__-labelled alias array
// read (the g_BattleTargetSlotRead lever) does re-read but lets gcc HOIST the load
// ABOVE the store, because two distinct objects may not alias - 2436 bytes, retail's
// exact size, 96.53% and WRONG semantics (it compares the pre-store value); a pointer
// local for the store plus a symbol read of the compare gives retail's compare block
// but one 'lui/addiu' too many - 2440 bytes / 610 insns / 97.41. Measured and
// rejected: 'A[i] += q[0x2D4]' is byte-identical to 'A[i] = A[i] + q[0x2D4]'.
// STILL OPEN, 2 instructions over: (a) the tail block's masked arg0 is computed TWICE
// ('andi s0,s2,0xff' in the bnez delay slot + again after it) where retail fills the
// EARLIER 'beqz' delay slot with the same andi and reuses $s0 for both calls - a
// reorg slot-filling hand-out (mine fills that slot with 'sll a1,v1,0x3'); (b) the
// g_BattleSlotFlags base is still hoisted into $s3 across the tail loop where retail
// re-forms it through $at, and both bodies have exactly the same callee-saved set
// (s0..s3) live there, so it is not the register-pressure story the older notes tell.
// Unchanged residuals from round 575: the double lbu of targetSlotId, and
// 'andi v0,s2,0xff + sll v0,v0,0x6' where retail reuses the value masked into $a1.
// PARKED 98.10% (2444 bytes / 611 insns against retail 0x984 = 2436 / 609). Round 624.
// NEW BEST, and it names where the surplus lives: the three tail calls take a MASKED
// s32 local ('s32 slot;' assigned 'slot = arg0;' between the panelActive store and the
// 'if (q[0x2E3])' test) instead of arg0. 97.99 -> 98.10 with the same 2444 bytes, and it
// REMOVED the round-615 duplicate 'andi s0,s2,0xff' (levers a-merged-tail-duplicated-
// into-the-previous-unconditional-jumps-slot: reorg copied the merge block's first insn
// into the bnez clamp's delay slot, so that park could never reach 2436). Measured on the
// way: 'u8 slot' (not s32) is 98.05 / 2448, because the u8 local makes gcc copy arg0 into
// a temporary ('addu a0,s2,zero' in the beqz slot) and then MASK TWICE from it; an s32
// local holding the already-masked value is the shape that keeps retail's single extension.
// 'slot = arg0 & 0xFF' and 'slot = arg0;' are byte-identical, so the plain assignment stays.
// A named u16 pointer local for the mask table ('pMask = D_800C3234;' before the loop,
// '& pMask[i]') is BYTE-IDENTICAL to the array form - gcc folds it back, so the loop's
// a1/a2 swap (retail a1 = table, a2 = i; this body the mirror) is not reachable that way.
// Remaining surplus, now exactly TWO instructions, each named:
//   (a) +1: the charId == 4 block still recomputes the extension ('andi v0,s2,0xff' before
//       'sll v0,v0,6') where retail reuses the a1 it masked in the charId == 7 bne delay
//       slot ('sll v0,a1,6'). Buying it needs the masked value live in a caller-saved
//       register across both blocks; 'slot' is callee-saved and is assigned after them, so
//       the only C route is a second local assigned before the charId == 7 test - MEASURED
//       DEAD in round 633: 'u8 slotIndex' used for block 2's charIds+flags is 97.64 /
//       2460 / 615 (gcc re-truncates the u8 local: 'andi $4,$5,0xff'), and an
//       's32 sel = arg0 & 0xFF;' local at the same spot is 97.78 / 2456 / 614 (gcc
//       drops sel and re-masks arg0 twice in block 2). Both keep the +1 anyway.
//   (b) +1 net: the tail loop still hoists '&g_BattleSlotFlags[arg0 * 8]' into $s3
//       ('lui s3 / addiu s3', 2 insns) where retail re-forms it through $at per access
//       (1 insn); the named-byte-offset spelling is byte-identical (round 575), so this is
//       an allocator hand-out: the body has $s3 free there, retail does not.
//   Offset with the opposite sign and unchanged: retail's double 'lbu 0x3c' of targetSlotId
//   (this body hands it to one lbu via the s32 v local).
// Left a stub: 2 instructions over retail's .size, so no spelling of this body can link.
// Round 633 re-measured the round-624 body unchanged: un-parked, diff_func prints
// MATCH: for the labels only and 98.10% / 2444 bytes / 611 insns, i.e. the note is not
// stale. Preset Default confirmed by the earlier 2.6.0 (96.34) and cdk (85.02) screens.
// Round 659 re-measured the round-624 body unchanged (98.10% / 2444 bytes / 611 insns), so the
// note above is live. NEW MEASUREMENT: the tail loop's INDEX SPELLING decides the size.
// 'g_BattleSlotFlags[slot * 8]' in the while body's first test (the s32 masked local 'slot'
// instead of 'arg0') measures 97.61% / 2436 bytes / 609 insns = retail's EXACT .size, because it
// puts 'sll v0,s3,3' in the loop-exit 'bnez' delay slot (retail's own slot) where the 'arg0 * 8'
// form hoists the shift into the preheader - that shift, not the round-624 'slot' local, is where
// the last two surplus instructions live. It loses overall (245 differing lines against 231)
// because the base then takes a callee-saved register ('lui s1 / addiu s1', absorbing retail's
// 'move s1,s3' copy) where retail re-forms 'lui at,%hi + addu at,at,v0' per iteration - i.e. it
// pays for the size with a worse hand-out in the tail loop. The 98.10 body stays the park (higher
// percentage, same two named residuals); what would close this is keeping the delay-slot 'sll'
// AND making gcc re-form the base through $at, which needs a body the tail loop's $s1/$s3 pair
// gives up (measured: named byte-offset form byte-identical, round 575).
// Round 681: re-measured the round-624 body unchanged: 98.10% / 2444 bytes / 611 insns
// against retail's 0x984 = 2436 / 609, so the note above is live. NEW AND EXACT: the surplus
// is accounted per OPCODE, not only per site. Counting instruction lines against the original
// object gives, mine/retail: addiu 9/8, andi 36/35, move 14/12, lbu 45/46, nop 100/101,
// i.e. mine is +1 addiu, +1 andi, +2 move, -1 lbu, -1 nop = exactly the +2. The sites:
//   +1 addiu: the tail loop's base hoist ('lui s3' + 'addiu s3' is the la) where retail
//             re-forms 'lui at,%hi / addu at,at,v0 / lbu %lo(at)' per access; $s3 is free in
//             this body because arg0 lives only in $s2 and $s1 there.
//   +1 andi: the charId == 4 block's third store, 'andi v0,s2,0xff / sll v0,v0,0x6' where
//            retail reuses the $a1 it masked in the charId == 7 bne delay slot.
//   +2 move, +1 andi, -1 nop: the post-loop tail. Mine forms the panelMode/panelActive index
//            in $v1 ('andi v1,s2,0xff'), COPIES it ('move s0,v1'), truncates the s32 'slot'
//            local a second time at the u8 parameter ('andi s0,s0,0xff'), and fills the clamp
//            bnez delay slot with 'move a0,s0'; retail masks arg0 a second time instead
//            ('andi s0,s2,0xff', in the beqz delay slot), leaves a nop in the bnez slot and
//            puts its 'move a0,s0' after it. So the s32 'slot' local that bought round 624's
//            win is what costs a truncation here - a u8 parameter mask retail does per use.
//   -1 lbu: the only place retail has MORE instructions is the targetSlotId pair ('lbu
//           a0,0x3c' + 'lbu v1,0x3c'); the s32 'v' local gives one load.
// Left a stub: 2 instructions over retail's .size, so no spelling of this body can link.
// Not re-run this round, all measured dead earlier: 2.6.0 (96.34) and cdk (85.02) screens,
// and the permuter (four runs, best base 245 -> 40).
// Round 741 re-measured the round-624 body unchanged (98.10% / 2444 bytes / 611 insns), so the
// note is live. NEW MEASUREMENT - the post-loop tail IS barrier-reachable, and a barrier there is
// the only shape measured that gets the body to +1 instruction (retail 2436/609):
//   one EMPTY 'do { } while (0);' between 'panelActive[arg0] = 0;' and 'slot = arg0;' gives
//   97.84% / 2440 bytes / 610 insns / 226 differing lines. It moves the 'move $16,$3' copy OUT of
//   the 0x2E3-beqz delay slot (gcc then fills that slot with retail's own instruction,
//   'sll $5,$16,3', and emits the copy one statement earlier), so the tail's surplus drops from
//   two instructions to one: the surviving one is 'andi $16,$16,0xff' in the
//   BattleFreeStringTableAE jal delay slot where retail has a nop. That andi is the s32 'slot'
//   local's u8 truncation at the call boundary, and retail pays for the same mask EARLIER
//   ('andi s0,s2,0xff' as s0's definition, so nothing is truncated at the calls).
//   'slot = arg0 & 0xFF' is byte-identical to 'slot = arg0' even with the barrier (the front end
//   folds the AND: arg0 is already u8), and 'u8 slot' with the barrier is 98.05 / 2448 / 612 -
//   i.e. the last instruction needs gcc to know s0's range, which the local's type does not give it.
//   Parked at 98.10 because the higher percentage is this body's; the +1-insn body is one edit away
//   (insert the barrier below 'panelActive[arg0] = 0;') if a later round wants the smaller size.
// Round 764 un-parked and re-measured the round-624 body unchanged - MATCH: for the jtbl label plus
// 98.10% / 2444 bytes / 611 insns - so the note is live, and no new body shape was tried (every
// named residual above already has a measured-dead spelling). Preset leg closed again, with the
// numbers this time: gcc-2.6.0 scores 99.08 here but the same screen drops the unit's matched
// BattleFindMinValueOtherSlot to 99.69 and BattleSetActorFlag34 to 97.00, so the file cannot switch
// preset (PRESET_NONE); cdk was measured at 85.02 in an earlier round.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc11", func_80080160);
#else
void func_80080160(u8 arg0) {
    u8 gauge;
    u8 hasWeapon;
    s32 i;
    s32 rowOffset;
    u8 *pQueue;
    s32 slot;
    s32 v;

    g_BattleCommandQueue[0x2EA] = 1;
    g_BattleCommandQueue[0x2E9] = 0;
    g_BattleCommandQueue[0x2DE] = 0;
    g_BattleCommandQueue[0x2E0] = 0;
    g_BattleCommandQueue[0x2E1] = 0;
    g_BattleCommandQueue[0x2E2] = 0xFF;
    g_BattleCommandQueue[0x2E3] = 0;
    g_BattleCommandQueue[0x2E4] = 0;
    g_BattleCommandQueue[0x2DC] = 0;
    pQueue = g_BattleCommandQueue;
    gauge = D_800D32A4[arg0 * 8];
    pQueue[0x2D5] = gauge;
    pQueue[0x2D4] = gauge;
    ((BattleWork *)g_BattleDisplayState)->panelMode[arg0] = 3;
    g_BattleCommandQueue[0x2E7] = 0;
    g_BattleLastMenuEvent = 0xFF;
    g_BattleTaskListBusy = 0;
    while (((BattleWork *)g_BattleDisplayState)->panelMode[arg0] != 1) {
        BattleUpdateFrame();
    }
    g_BattleSoundEnabled = 1;
    BattlePlaySoundIfEnabled(0x5A);
    g_BattleSoundEnabled = 0;
    i = 0;
    rowOffset = arg0 * 0x170;
    for (; i < 0x10; i++) {
        ((BattleCommandRow *)(g_BattleCommandQueue - -(arg0 * 0x40)))->statusWords[i] =
            *(u16 *)(g_BattleSlotStatusRows + rowOffset) & D_800C3234[i];
    }
    if (g_BattleActorCharIds[arg0] == 7 && g_BattleSlotFlags[arg0 * 8] != 0) {
        ((BattleCommandRow *)(g_BattleCommandQueue - -(arg0 * 0x40)))->statusWords[0xD] = D_800C3234[13];
        ((BattleCommandRow *)(g_BattleCommandQueue - -(arg0 * 0x40)))->statusWords[4] = D_800C3234[4];
    }
    if (g_BattleActorCharIds[arg0] == 4) {
        if (g_BattleSlotFlags[arg0 * 8] == 0) {
            if (*(u8 *)((u8 *)&g_GameState + 0x2286 +
                    g_GameState.characters[4].extraWeaponIds[0]) == 0) {
                ((BattleCommandRow *)(g_BattleCommandQueue - -(arg0 * 0x40)))->statusWords[0] = D_800C3234[0];
            }
            hasWeapon = *(u8 *)((u8 *)&g_GameState + 0x2286 +
                g_GameState.characters[4].extraWeaponIds[3]);
        } else {
            if (*(u8 *)((u8 *)&g_GameState + 0x22B6 +
                    g_GameState.gears[g_GameState.characters[4].gearId].extraWeaponIds[0]) == 0) {
                ((BattleCommandRow *)(g_BattleCommandQueue - -(arg0 * 0x40)))->statusWords[0] = D_800C3234[0];
            }
            hasWeapon = *(u8 *)((u8 *)&g_GameState + 0x22B6 +
                g_GameState.gears[g_GameState.characters[g_BattleActorCharIds[arg0]].gearId]
                    .extraWeaponIds[3]);
        }
        if (hasWeapon == 0) {
            ((BattleCommandRow *)(g_BattleCommandQueue - -(arg0 * 0x40)))->statusWords[2] = D_800C3234[2];
        }
    }
    if (g_BattleSlotFlags[arg0 * 8] == 0) {
        if (((BattleCommandRow *)(g_BattleCommandQueue - -(arg0 * 0x40)))->statusWords[9] == 0) {
            g_BattleCommandQueue[0x2DD] = 1;
            g_BattleMenuEventHistory = 0;
        } else {
            g_BattleCommandQueue[0x2DD] = 4;
            g_BattleMenuEventHistory = 3;
        }
        if (g_BattleSlotEntries[arg0 * 0xB8] & 2) {
            g_BattleCommandQueue[0x2DD] = 2;
            g_BattleMenuEventHistory = 1;
        }
        BattleAllocDrawBuffer();
    } else {
        if (((BattleCommandRow *)(g_BattleCommandQueue - -(arg0 * 0x40)))->statusWords[9] == 0) {
            g_BattleCommandQueue[0x2DD] = 0x10;
            g_BattleMenuEventHistory = 0;
        } else {
            g_BattleCommandQueue[0x2DD] = 0x13;
            g_BattleMenuEventHistory = 3;
        }
        func_8007FF14(arg0);
    }
    BattleClearCommandSlots();
    BattleClearSlotFlag15A1(arg0);
    BattleBeginAnimTask(BattleSlotBitMask(arg0) |
        BattleSlotBitMask(((BattleCommandRow *)(g_BattleCommandQueue + arg0 * 0x40))->targetSlotId));
    v = ((BattleCommandRow *)(g_BattleCommandQueue + arg0 * 0x40))->targetSlotId;
    if (((BattleCommandRow *)(g_BattleCommandQueue + arg0 * 0x40))->targetSlotId == 0xFF) {
        v = 0;
    }
    BattleApplySlotMaskToEffects(BattleSlotBitMask(v));
    while (g_BattleCommandQueue[0x2DE] == 0 && g_BattleExitState == 0 &&
           g_BattleCommandQueue[0x2DB] == 0) {
        if (g_BattleSlotFlags[arg0 * 8] == 0) {
            func_8007FBE0(g_BattleCommandQueue[0x2D5], g_BattleCommandQueue[0x2D4]);
        }
        if (g_BattleCommandQueue[0x2E2] != g_BattleCommandQueue[0x2DD]) {
            g_BattleCommandQueue[0x2F6] = 0;
            g_BattleCommandQueue[0x2E2] = g_BattleCommandQueue[0x2DD];
            g_BattleDisplayState[0xCB] = 0;
            g_BattleDisplayState[0xA3] = func_8008D598(arg0,
                g_BattleCommandQueue[0x2DD], g_BattleCommandQueue[0x2E0]);
            g_BattleDisplayState[0xCB] = 1;
        }
        if (g_BattleMenuEvent != 0xFF) {
            BattleUpdateFrame();
            if (g_BattleCommandQueue[0x2DB] == 0) {
                if (g_BattleCommandQueue[0x2E0] == 0) {
                    g_BattleSoundEnabled = 1;
                }
                switch (g_BattleCommandQueue[0x2DD]) {
                case 0x1:
                    BattleAdvanceSlotMenuStateEventDisplay(arg0);
                    break;
                case 0x2:
                    BattleAdvanceSlotMenuStateEventActivate(arg0);
                    break;
                case 0x3:
                    BattleAdvanceSlotMenuStateEventExit(arg0);
                    break;
                case 0x4:
                    BattleAdvanceSlotMenuStateEventFourSlot(arg0);
                    break;
                case 0x64:
                    g_BattleCommandQueue[0x2E2] = 0xFF;
                    // fallthrough
                case 0x5:
                    BattleAdvanceSlotMenuStateEventCommand(arg0);
                    break;
                case 0x7:
                    BattleAdvanceSlotMenuStateEventQueue(arg0);
                    break;
                case 0x8:
                    BattleAdvanceSlotMenuStateEventSubMode(arg0);
                    break;
                case 0x9:
                    BattleAdvanceSlotMenuStateEventRandom(arg0);
                    break;
                case 0xA:
                    BattleAdvanceSlotMenuState(arg0);
                    break;
                case 0x10:
                    BattleSetActorSlotDisplayMode(arg0);
                    break;
                case 0x11:
                    BattleSetActorSlotMenuMode(arg0);
                    break;
                case 0x12:
                    BattleAdvanceSlotMenuStateCounter(arg0);
                    break;
                case 0x13:
                    BattleAdvanceSlotMenuStateAE(arg0);
                    break;
                case 0x15:
                    BattleAdvanceSlotMenuStateSlotFlags(arg0);
                    break;
                case 0x16:
                    BattleAdvanceSlotMenuStateSubMode(arg0);
                    break;
                case 0x17:
                    BattleAdvanceSlotMenuStateRandom(arg0);
                    break;
                case 0x18:
                    BattleAdvanceSlotMenuStateText(arg0);
                    break;
                case 0x65:
                    g_BattleCommandQueue[0x2E2] = 0xFF;
                    // fallthrough
                case 0x19:
                    func_80083948(arg0);
                    break;
                default:
                    break;
                }
            }
        }
    }
    g_BattleDisplayState[0xCB] = 0;
    g_BattleDisplayState[0xAF] = 0;
    ((BattleWork *)g_BattleDisplayState)->panelMode[arg0] = 0;
    ((BattleWork *)g_BattleDisplayState)->panelActive[arg0] = 0;
    slot = arg0;
    if (g_BattleCommandQueue[0x2E3] != 0) {
        i = arg0 * 8;
        g_BattleSlotDisplayValue[i] += g_BattleCommandQueue[0x2D4];
        if (*(volatile u8 *)(g_BattleSlotDisplayValue + i) > 0x1C) {
            g_BattleSlotDisplayValue[i] = 0x1C;
        }
    }
    g_BattleSoundEnabled = 0;
    BattleNoOpCallback(slot, 0x100);
    if (g_BattleCommandQueue[0x2DE] != 0 || g_BattleExitState != 0) {
        BattleFreeStringTableAE();
        BattleFreeStringTable96();
        BattleResetActorDrawState(slot);
        BattleReleaseEffectSlotIfChar4(slot);
    }
    // g_BattleSlotDisplayValues is the 11 u16 before the countdown timers; retail
    // forms one base off the timers symbol (read at -0x16) rather than two.
    g_BattleSlotCountdownTimers[arg0] = g_BattleSlotCountdownTimers[arg0 - 0xB];
    ((BattleWork *)g_BattleDisplayState)->slotMarks[arg0] = 1;
    D_800C4928 = 0;
}
#endif











s32 BattleFindMinValueOtherSlot(u8 arg0) {
    s32 best = 0xFF;
    s32 i = g_BattleTargetScan.cursor;
    s32 sel;
    s32 idx;
    // g_BattleSlotCountdownTimers is 0x2F bytes past the ring; retail forms the
    // table off the ring base (addiu t3,v0,0x2F), so naming the symbol costs 4 bytes.
    s16 *pTimers = (s16 *)((u8 *)&g_BattleTargetScan + 0x2F);

    do {
        idx = g_BattleTargetScan.order[i];
        i++;
        if (pTimers[idx] < best && idx != arg0) {
            sel = idx;
            best = *(u8 *)&pTimers[idx];
        }
        if (i == sizeof(g_BattleTargetScan.order)) {
            i = 0;
        }
    } while (i != g_BattleTargetScan.cursor);
    return sel;
}

void BattleQueueCommandFE(u8 color) {
    g_BattleCommandSlotIds[g_BattleCommandQueue[0x2DA] * 0x48] = 0xFE;
    g_BattleCommandCodes[g_BattleCommandQueue[0x2DA] * 0x48] = color;
    g_BattleSoundEnabled = 0;
}

void BattleSetFlag2DBAndReleaseAssets(void) {
    g_BattleCommandQueue[0x2DB] = 1;
    if (g_BattleCommandQueue[0x2D3] < 3 && D_800C204C == 0) {
        BattleFreeStringTableAE();
        BattleFreeStringTable96();
        BattleResetActorDrawState(g_BattleCommandQueue[0x2D3]);
        BattleReleaseEffectSlotIfChar4(g_BattleCommandQueue[0x2D3]);
    }
}

void BattleSetActorFlag34(u8 index) {
    u8 *pEntry = g_BattlePrimPool + index * 0x38;

    pEntry[0x34] = 1;
}
/* 88.70% (1220 bytes - retail's EXACT size - 305 insns against the 306 the
   original object dumps): every block, call and branch is in retail's order.
   Round 477 closed the +24 bytes the 88.65 park carried: case 1's command block
   re-read g_BattleCommandQueue once per statement (`g_BattleCommandRecords +
   g_BattleCommandQueue[0x2DA] * 0x48` and the `g_BattleCommandQueue[0x2DA]++`)
   where retail loads the base ONCE after the BattleSlotBitMask call and reuses
   it for the 0x2DA load, the records store and the increment. Assigning a
   pointer local at that point (`pQueue = g_BattleCommandQueue;` immediately
   before the records store) puts the base in a caller-saved register exactly as
   retail does - it is NOT live across the call, because the assignment sits
   after it - and takes the body from 311 insns / 1244 bytes to 305 / 1220.
   What the earlier parks' shape work settled, still true:
   (a) the function is void, not u8 - retail's epilogue has no copy of the ret
       flag into v0 (it is only ever tested).
   (b) the BattlePairTargetable fill loop must READ AND BUMP in one statement:
       `while (i < 0xB) { slot = i++; ... }`, or the loop stores the counter.
   (c) the random-target loop is a do/do whose outer test reads the GLOBAL.
   (d) case 2's cost index must go through a local first (`i = info[1] + 0x16;`)
       or gcc folds 0x16*0x28 into the symbol as g_BattleCharacterRowValues+880, and the
       D_800CCD38 offset must be a local too (`i = arg0 * 0x170;`).
   Open residuals: (i) the remaining 143 differing lines are register rotation -
   arg0 is s2 here, s3 in retail - plus ONE instruction: the random-target
   loop's outer test is short because gcc forwards the stored value, while retail
   re-reads the global (lui/lw/lbu g_BattleTargetSlot, nop, beq); that reload is
   the whole 305-vs-306 gap. (ii) the fill loop's `addiu s0,s0,1` sits before the
   BattlePairTargetable call instead of in its beqz delay slot (reorg).
   Tried and no help: -O3, -G0, cdk (preset is not the issue), li order, s32/u8
   slot, do/while(0) around the queue block, one 4-minute permuter run
   (base 5054 -> 3469). */

// Round 490: 88.70 -> 90.08% / 1224 bytes / 306 insns. NOTE the old note above is wrong on one number: retail is 306 insns / 1224 bytes (0x80080C94..0x8008115C), so the old 305-insn / 1220-byte body was 4 bytes SHORT of retail and could never have linked. Two edits, both kept:
//   (a) THE OUTER RANDOM-TARGET TEST NEEDS A RELOAD, AND AN ARRAY ALIAS WITH AN __asm__ LABEL SUPPLIES IT: `extern u8 g_BattleTargetSlotRead[] __asm__("g_BattleTargetSlot");` and `} while (g_BattleTargetSlotRead[0] == arg0);`. Reading the scalar after storing to it makes cse forward the stored byte, so only 305 insns; a second gcc object with a different name at the same address keeps retail`s `lui %hi / lbu %lo / nop / beq` reload (lever a-label-alias-array-read-beats-volatile, round 444). 88.70 -> 89.97 alone.
//   (b) THE MASK THE INNER TEST COMPARES AGAINST IS AN `s32` LOCAL MASKED ONCE IN THE PREHEADER: `s32 target;` + `target = arg0 & 0xFF;` before the do/do gives retail`s `andi s0,s3,0xff` in the preheader and `beq v0,s0`; a `u8 target` is coalesced to arg0 and re-masks at the use (`andi v0,s2,0xff` inside the loop, 305 insns), and no local at all 305. 89.97 -> 90.08 with the insn count 306 = retail.
// Open residual, 118 differing lines, all allocation/scheduling. Read it as ONE tie, not many: the random-loop preheader has three loop-live values (&buf, the 0xFF digit, the masked target) and retail hands them s1/s2/s0 while ours hands them s0/s1/s2 - a cyclic 3-rotation of pseudos that are each referenced once, so the quotient `floor_log2(refs)*refs/live_length` ties and the hand-out falls to processing order; the s0/s1/s2 sites all follow from it. Second residual is the trailing wait loop, where ours hoists the 0x2DB test into an entry test and jumps back to the body from the g_BattleExitState test while retail keeps one three-test block at the bottom. Smaller leftovers measured: `li v1,0xff` / `li s0,0xa` order in the fill-loop setup, `move s0,zero` out of the beqz delay slot, and the BattleRollActorActionCondition argument chain (retail loads the queue into v0, ours into a2).
// Round 505: re-measured 90.08% / 1224 bytes / 306 insns (== retail's count, unchanged). Three new measurements, all worse - do not repeat: (1) dropping the pQueue local for plain g_BattleCommandQueue[...] gives 312 insns / 90.04% (six extra lui/lw base reloads), so pQueue is load-bearing; (2) the fill loop as for(i=0;i<0xB;i++){slot=i;...} loses retail's move s1,s0 copy and its addiu in the beqz slot - 89.63%; (3) the tail wait loop as for(;;)+three breaks gives 309 / 88.77%, so the && chain is the right spelling. Named residual unchanged: the queue base load is hoisted across the BattleSlotBitMask call (retail reloads after it and uses the pre-call base for the 60(v0) read).
// Round 629: 90.08 -> 90.15% / 1224 bytes / 306 insns (retail's exact size), 118 -> 116 differing lines, with one edit: the fill-loop preheader as 'i = 0; pBuf = buf;' instead of 'pBuf = buf; i = 0;' (retail's 'move s0,zero' precedes 'addiu s2,sp,24'). New datum, do not repeat: an empty 'do { } while (0);' barrier after the random-target do/do is 307 insns / 89.74% / 145 lines (it does not re-rank the trio, it adds a branch). Residual unchanged and read as ONE hand-out: the FILL loop's trio already lands retail's way (i=s0, slot=s1, pBuf=s2) but the random-target loop's trio is rotated (retail buf=s1, 0xFF=s2, target=s0; ours buf=s0, 0xFF=s1, target=s2), i.e. the second group re-uses the first group's vacated registers in the other order - lever a-three-way-rotation-is-closed-when-the-loser-needs-a-floor-log2-step applies, park on the arithmetic. Plus two reorg items: our 'addiu s0,s0,1' (slot = i++) is emitted before the BattlePairTargetable call where retail puts it in the beqz delay slot, and the trailing wait loop still hoists the 0x2DB test into an entry test.
// Round 647: re-measured 90.15% / 1224 bytes / 306 insns (retail's exact size), 116 differing lines. Three new measurements, all dead: (1) the random-loop buf read through a 'u8 *pDigits = buf;' local is 306 / 90.15 (116 lines) - the trio rotation is unchanged, so the buf pseudo is not the one that moves; (2) the permuter's best (add a (short) cast to the case-1 slot-mask index, base=2559 best=2394) measures 91.13% but 303 insns / 1212 bytes, i.e. THREE instructions short of retail - it is not a closer body, it is a leaner one, rejected; (3) the fill-loop preheader and the trio order survive every spelling tried. Rotation confirmed as the whole residual: retail hands the random-loop trio target->s0, buf->s1, 0xFF->s2, ours hands buf->s0, 0xFF->s1, target->s2 - all three quotients are floor_log2(1)*1/live = 0, so it is a pure birth-order tie, and closing it needs one of the three to carry a SECOND reference (floor_log2 step) that retail's own 306-instruction stream does not contain. Cdk/preset already excluded (round 629).
// Round 657: 90.15 -> 92.79% / 1224 bytes / 306 insns (retail's exact size), 116 -> 104 differing lines, with TWO edits that are both SOURCE SHAPE, and the second is a semantic correction - the old body had a condition INVERTED. (a) THE TAIL WAIT LOOP MUST BE AN 'if (cond) { do { body; } while (cond); }', NOT A PLAIN while: retail keeps ONE three-condition test block at the BOTTOM (.L800810F0: lbu 0x2DE / bnez end, lbu g_BattleExitState / bnez end, lbu 0x2DB) that every path JUMPS to, with the body placed before it, so the continue edge is a backward branch. A plain 'while (a && b && c)' makes loop.c ROTATE the loop: ours got an entry test on the LAST condition only plus two tests at the bottom, and interior branches that keep retail's 306 instructions but differ. Writing the entry test as an if around a do-while gives the shared test block (jump-opt merges the two identical tests) and closes the whole tail: 90.15 -> 92.59. (b) THE THIRD CONDITION IS '== 0', NOT '!= 0': retail's tail ends 'lbu v0,0x2DB(v1) / beqz v0,.L800810E8' and .L800810E8 IS the BattleUpdateFrame body, so the loop CONTINUES while 0x2DB is zero - the old body (and the note above) had the sense inverted, and with the do-while shape that surfaced as one differing branch (bnez vs beqz). 92.59 -> 92.79. (c) MEASURED DEAD: case 2's row index in its own local ('row = info[1] + 0x16', the round-641 per-loop-local lever) is 106 lines / 92.00, so the shared 'i' stays. Residual, all allocation/scheduler: the random-target trio rotation is unchanged (retail buf=s1 0xFF=s2 target=s0, ours s0/s1/s2 - see the round-647 note, birth-order tie); case 1's block hoists 'move s4,zero' (ret = 0) to the top and leaves 'move a0,s1' in the func_800877E0 delay slot where retail has ret=0 in the slot and the a0 copy at the block head; case 2's 'info[1] + 0x16' lands in s0 where retail keeps it in v0 ('addiu v0,v0,0x16'), which is the same tie from the other side.
// PARKED 94.85% (1224 bytes = retail's EXACT size 0x984, 306 insns, 84 differing
// lines) - round 667, up from the 92.79 body. Three edits, all SOURCE SHAPE:
//   (a) case 1's call result goes through a u16 local: 'mask = BattleSlotBitMask(...)'
//       then 'pQueue = g_BattleCommandQueue;' and '*(u16 *)(g_BattleCommandRecords +
//       pQueue[0x2DA] * 0x48) = mask; pQueue[0x2DA]++;'. The old body kept the call
//       inside the records-store statement, so pQueue was live ACROSS the call and the
//       base took callee-saved $s0; extracting it makes the post-call base a
//       caller-saved $a1, exactly retail's 'lui a1 / lw a1 / lbu a0,730(a1)' block.
//       92.79 -> 93.82 (but 309 insns, +2 over retail).
//   (b) THE SAME LOCAL MUST ALSO BE LIVE BEFORE THE CALL: 'pQueue = g_BattleCommandQueue'
//       above the mask-table store, that store indexed pQueue[0x2DA], the call's argument
//       '(pQueue + idx)[0x3C]', and a SECOND assignment 'pQueue = g_BattleCommandQueue;'
//       after the call. Retail shares one base ($a0) across the mask store and the call
//       argument and reloads after the call; writing the pre-call statements over the
//       plain global instead gives a second 'lui/lw' pair (that is the 309-insn body).
//       With the double assignment: 93.82 -> 94.81 at retail's exact 1224 bytes.
//   (c) an empty 'do { } while (0);' barrier AROUND the random-target do/do (inside the
//       if arm, never inside a loop body) re-ranks the trio: 94.81 -> 94.85 and 88 -> 84
//       differing lines. Measured worse on the same body and DO NOT REPEAT: the same
//       barrier around the whole if arm (93.48, 186 lines, 1232 bytes, saves $s5) and
//       'target = arg0 & 0xFF;' hoisted above the fill loop (93.59, 148 lines, 1232
//       bytes) - both grow the frame.
// MEASURED, NOT KEPT: 'pQueue += idx;' instead of '(pQueue + idx)[0x3C]' gives retail's
// in-place 'addu a1,a1,s2' and 95.30%, but 305 insns / 1220 bytes - ONE instruction
// short of retail's 0x984, so that body can never link.
// MEASURED, NOT KEPT: 'ret = 0;' moved AFTER the func_800877E0 call (retail's
// 'move s4,zero' is in that jal's delay slot) is 94.42% / 1224 bytes / 306 insns with
// 80 differing lines - fewer rows, lower objdiff; both are 306 insns, so a later round
// may pick whichever rotation it can close.
// STILL OPEN, all allocation/scheduler, in declining size:
//   (i) the random-target trio is rotated (retail buf=s1 0xFF=s2 target=s0, this body
//       s0/s1/s2); the barrier moved 4 rows and not the map, so the round-647 reading
//       (three quotient-0 allocnos = birth-order tie) stands.
//   (ii) the fill loop's 'addiu s0,s0,1' sits before the BattlePairTargetable call where
//       retail has it in the beqz delay slot, and this body fills that slot with
//       'slti v0,s0,11'.
//   (iii) case 1's base is $a1 where retail has $a0, and the call argument is
//       'addu v0,a1,s2' where retail destroys the base in place ('addu a0,a0,s2').
//   (iv) case 2 keeps 'info[1] + 0x16' in callee-saved $s0 where retail keeps it in
//       $v0, and the row/cost products land in the mirrored registers.
//   (v) the fill setup emits 'li s0,0xa' before 'li v1,0xff'; retail is the reverse.
// Preset leg (measured in an earlier round, not re-run): gcc-2.6.0 96.34 but it drops
// BattleFindMinValueOtherSlot to 99.69 and BattleSetActorFlag34 to 97.00; cdk 85.02.
// Round 676: 94.85 -> 95.14% at retail's EXACT size (1224 bytes / 306 insns), 84 -> 82
// differing lines, from two edits to case 1's mask block that fight each other and must be
// taken together: (a) 'pQueue += idx;' before the BattleSlotBitMask call gives retail's
// in-place 'addu a1,a1,s2' (it fills the 'lbu v1,730(a1)' load delay slot, removing both the
// separate addu and a nop) - ALONE that is 95.34% but 1220 bytes / 305 insns, ONE instruction
// short, so it can never link. (b) The func_800877E0 argument re-spelled as the INDEXED
// 'g_BattleCommandQueue[arg0 * 0x40 + 0x3C]' instead of '(pQueue + idx)[0x3C]' re-emits retail's
// REDUNDANT 'sll s2,s1,0x6' at that call (retail recomputes the offset there even though 
// still holds it); gcc will not CSE the indexed form with the 'idx' local, so this is the one
// instruction the (a) body is short of. 95.34 -> 95.14 but 306/1224 = linkable.
// MEASURED DEAD this round, do not repeat: case 2's row index written inline as
// 'g_BattleCharacterRowValues[(info[1] + 0x16) * 0x28 + arg0 * 0x5F0]' (no 'i' local) is
// 93.52% / 306 / 92 lines - the shared 'i' stays.
// Residual is unchanged and still allocation/scheduler: (i) the random-target trio plus the
// fill-loop tail ('move s1,s0' where retail has 'andi a0,s3,0xff' in the bnez delay slot);
// (ii) case 1's base is $a1 where retail has $a0; (iii) case 2 keeps 'info[1] + 0x16' in
// callee-saved $s0 where retail keeps it in $v0, mirroring the row/cost products;
// (iv) the Fill setup emits 'li s0,0xa' before 'li v1,0xff' (retail reverse).
// Round 690: 95.14 -> 95.96% at retail's EXACT 1224 bytes / 306 insns, 82 -> 80 differing
// lines, from TWO source-shape edits, the second of which is the one the brief flagged:
//   (a) the pair scan written as the plain, realistic
//       'for (; i < 0xB; i++) { if (BattlePairTargetable(arg0, i) != 0) *pBuf++ = i; }'
//       instead of the do-while over a 'slot' copy the round-667 body used: 95.14 -> 95.25
//       (the same 84 rows as the do-while, but it also drops the function's second slot copy).
//   (b) 'ret = 0;' AFTER the func_800877E0 call instead of just before it, so retail's
//       'move s4,zero' lands in that jal's delay slot: 95.25 -> 95.96 and 84 -> 80 rows. The
//       round-667 note had this the other way round; the brief's reading is the correct one.
// MEASURED DEAD this round, do not repeat: 'target = arg0; target &= 0xFF;' (the two-statement
// copy lever, meant to buy the target allocno a floor_log2 step) folds to a byte-identical
// 95.25; 'for (; i < 0xB;) { slot = i; i++; if (...) *pBuf++ = slot; }' is 95.14 / 82 rows -
// it DOES produce retail's 'move s1,s0' but emits 'addiu s0,s0,1' before the call where retail
// has it in the beqz delay slot; case 2's statement order swapped to 'ret = 0; call; store;'
// (retail's jal slot holds the 0x2E6 store with move s4,zero just before it) is 94.18% /
// 1220 bytes / 305 insns - ONE instruction short of retail, so it can never link.
// Residual, all allocator and local-alloc ties, no structure left: (i) the fill preheader emits
// 'li s0,0xa' before 'li v1,0xff' (retail reverse) and the scan never forms retail's 'move
// s1,s0' copy, because our store reads i itself; (ii) BattleRollActorActionCondition's third
// argument forms the base in $a2 and the offset in $v0 where retail has base $v0 and offset $a2
// - the index-first addu order; (iii) the random-target trio is buf=$s0 target=$s1 against
// retail's buf=$s1 target=$s0 (the round-647 birth-order tie, refuted again by (b) above);
// (iv) case 1's post-call mask base is $a1 against retail's $a0, and the func_800877E0
// argument takes its base/sll in $v1/$v0 where retail uses $v0/$s2; (v) case 2 keeps
// 'info[1] + 0x16' in $s0 against retail's $v0 with the row/cost products mirrored (a separate
// local was 92.00 and the inline form 93.52, both measured in earlier rounds).
// Round 717: re-measured 95.96% / 1224 bytes / 306 insns (retail's counts), body unchanged
// and the round-690 note still exact. NEW dead spelling: 'slot = i;' as the first statement of
// the pair-scan body, with BOTH the call and the store reading 'slot', is byte-identical (80
// rows, 95.96) - gcc copy-propagates the single-use copy away, so residual (i)'s missing
// 'move s1,s0' cannot be bought that way; the only shape that emits retail's copy is the
// in-body 'slot = i; i++;' form, which puts the addiu before the call (round 690).
// Round 732: 95.96 -> 96.06% / 1224 bytes / 306 insns (retail's exact .size and count), 80 -> 74 differing lines, from TWO source-shape edits:
//   (a) case 2's 'ret = 0;' moved AFTER the BattleQueueOneActorCommand call (retail's 'move s4,zero'
//       sits just before that jal and its 'move a0,s1' after the bnez): 95.96 -> 96.02, 80 -> 76 lines.
//       Case 1's identical edit was round 690's win, so 'ret = 0;' last-in-arm is this function's idiom.
//   (b) THE FILL VALUE IS ITS OWN LOCAL ASSIGNED BEFORE THE for STATEMENT: 'blank = 0xFF;' then
//       'for (i = 0xA; i >= 0; i--) buf[i] = blank;' gives retail's preheader order ('li v1,0xff'
//       BEFORE 'li s0,0xa'), where the inline 'buf[i] = 0xFF;' emits the counter's constant first.
//       96.02 -> 96.06, 76 -> 74 lines, and that hunk is now instruction-identical.
// MEASURED DEAD this round, do not repeat: case 2's D_800CCD38 slot offset in its own local
// ('slot = arg0 * 0x170;', the per-use-local lever) is 92.17% / 74 lines - it hoists the 0x170 product
// and the D_800CCD38 load ABOVE the row-values load, where retail loads the row value first; and the
// same PLUS a separate 'row = info[1] + 0x16;' for the row index is 95.45% / 64 lines, which reorders
// the 0x5F0/0x170 products to retail's registers ($a0/$v1) but still emits them before the 'lbu 17(sp)'.
// A 3-minute permuter run on this body is PERMUTER_BETTER base=1431 best=1246 and the only edit is
// 'new_var = pBuf++; *new_var = i;', i.e. the store split that earlier rounds measured byte-identical - no lead.
// Residual, all allocator hand-outs, unchanged in kind: the pair-scan trio (retail i=s0 slot=s1 pBuf=s2 with
// a 'move s1,s0' copy; this body i=s0 pBuf=s1 and the store reads i), the random-target trio rotation,
// BattleRollActorActionCondition's base/offset in $a2/$v0 (retail $v0/$a2), case 1's post-call mask base
// in $a1 against retail's $a0, and case 2's row index in callee-saved $s0 where retail keeps it in $v0.
// Left a stub: 96.06 with retail's exact 306 instructions, so every remaining row is a register name.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc11", func_80080C94);
#else
void func_80080C94(u8 arg0) {
    u8 info[8];
    u8 buf[0xB];
    u8 *pBuf;
    u8 *pQueue;
    u8 blank;
    u8 cost;
    u8 ret = 1;
    s32 idx;
    s32 r;
    s32 i;
    s32 slot;
    s32 target;
    u16 mask;

    BattleUpdateFrame();
    blank = 0xFF;
    for (i = 0xA; i >= 0; i--) {
        buf[i] = blank;
    }
    g_BattleCommandQueue[0x2EA] = 1;
    g_BattleCommandQueue[0x2DE] = 0;
    BattleClearSlotFlag15A1(arg0);
    BattleRollActorActionCondition(arg0, info, g_BattleCommandQueue + arg0 * 0x40 + 0x2A);
    if (info[0] == 1 || info[0] == 2) {
        i = 0;
        pBuf = buf;
        for (; i < 0xB; i++) {
            if (BattlePairTargetable(arg0, i) != 0) {
                *pBuf++ = i;
            }
        }
        target = arg0 & 0xFF;
        do {
            do {
                do {
                    g_BattleTargetSlot = buf[GameRandomByteRange(0, 0xA)];
                } while (g_BattleTargetSlot == 0xFF);
            } while (g_BattleTargetSlotRead[0] == target);
        } while (0);
    }
    BattleInitSlotRowsForActor(arg0, g_BattleTargetSlot);
    idx = arg0 * 0x40;
    (g_BattleCommandQueue + idx)[0x3C] = g_BattleTargetSlot;
    BattleBeginAnimTask(BattleSlotBitMask(arg0) | BattleSlotBitMask((g_BattleCommandQueue + idx)[0x3C]));
    BattleUpdateFrame();
    D_800C204C = 1;
    switch (info[0]) {
    case 1:
        g_BattleSlotDisplayInitialized = 0;
        if (g_BattleActorCharIds[arg0] != 4) {
            g_BattleCommandCodes[g_BattleCommandQueue[0x2DA] * 0x48] = arg0;
            g_BattleCommandSlotIds[g_BattleCommandQueue[0x2DA] * 0x48] = 0xFD;
            pQueue = g_BattleCommandQueue;
            *(u16 *)(g_BattleCommandSlotMasks + pQueue[0x2DA] * 0x48) = 0;
            pQueue += idx;
            mask = BattleSlotBitMask(pQueue[0x3C]);
            pQueue = g_BattleCommandQueue;
            *(u16 *)(g_BattleCommandRecords + pQueue[0x2DA] * 0x48) = mask;
            pQueue[0x2DA]++;
        }
        if (g_BattleSlotFlags[arg0 * 8] == 0) {
            g_BattleCommandQueue[0x2DC] = 0;
        } else {
            g_BattleCommandQueue[0x2DC] = info[1];
        }
        r = func_800877E0(arg0, g_BattleCommandQueue[arg0 * 0x40 + 0x3C]);
        ret = 0;
        BattleInitActorSlotAnimation(r, arg0, (g_BattleCommandQueue + idx)[0x3C], BattleFindMinValueOtherSlot(arg0));
        BattleAdvanceCommandStep(arg0, info[1] + 1);
        BattleQueueCommandFE(arg0);
        break;
    case 2:
        i = info[1] + 0x16;
        cost = g_BattleCharacterRowValues[i * 0x28 + arg0 * 0x5F0];
        i = arg0 * 0x170;
        if (*(u16 *)(D_800CCD38 + i) >= cost) {
            *(u16 *)(D_800CCD38 + i) -= cost;
            g_BattleCommandQueue[0x2E6] = info[1];
            BattleQueueOneActorCommand(arg0);
            ret = 0;
        }
        break;
    case 4:
        BattleMarkSlotReleased(arg0);
        ret = 0;
        g_BattleCommandQueue[0x2DE] = 1;
        break;
    default:
        break;
    }
    if (ret != 0) {
        BattleSetSlotFlag15A1(arg0);
        g_BattleCommandQueue[0x2EA] = 0;
        g_BattleCommandQueue[0x2DE] = 1;
    }
    if (g_BattleCommandQueue[0x2DE] == 0 && g_BattleExitState == 0 && g_BattleCommandQueue[0x2DB] == 0) {
        do {
            BattleUpdateFrame();
        } while (g_BattleCommandQueue[0x2DE] == 0 && g_BattleExitState == 0 && g_BattleCommandQueue[0x2DB] == 0);
    }
    D_800C204C = 0;
}
#endif










