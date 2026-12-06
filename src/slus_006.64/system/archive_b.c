#include "common.h"
#include "system/memory.h"
#include "system/archive.h"
#include "psyq/memory.h"

typedef s32 (*ArchiveCompareFn)(u8* pA, u8* pB);

/* PARKED 99.94 (round 563, un-parked and re-measured LIVE, whole first diff
   read): 316 bytes / 79 insns = retail's exact size and an identical
   instruction STREAM. The only differing line is a real 4-byte BRANCH
   DISPLACEMENT: the inner loop's back edge targets the loop-head hazard nop in
   retail (bnez v0,+0x74) and the loop-head mult here (+0x78), so the bytes
   differ and check_bin can never pass - not an objdiff artifact.
   MECHANISM proved at the artifact level this round. cc1's own output
   build/src/slus_006.64/system/archive_b.c.s lines 79-85 is
     mult $20,$18 / mflo $8 / #nop / #nop / addu $17,$8,$22 / $L8: / mult $18,$19
   and in maspsx `_handle_mflo_mfhi`'s next_next-is-mult branch
   (tools/maspsx/maspsx/__init__.py, res.extend([expand_move(inst), "nop ..."]))
   the follower and its nop are appended as one unit, so the collected $L8: line
   falls into the generic `elif not inst.startswith("#")` append on the NEXT
   while-iteration and the nop always precedes the label. maspsx's OTHER handler
   `_handle_nop_before_next_instruction` (same file, the is_label(label) branch)
   does the opposite - label then nop - which is what retail's assembler did
   here. Uniqueness check, so the fix is provably isolated: this is the ONLY
   label-then-nop-then-mult site in the whole retail asm tree, and the ONLY
   label-directly-before-mult-after-mflo site among the repo's 261 cc1 outputs.
   So one maspsx change (collect a following label before appending the nop in
   the mflo branch) closes it and cannot move another unit's bytes; tools/maspsx
   is off limits for a unit, so the fix belongs to a lane allowed to touch it.
   The label has exactly three reachable positions: after the nop (this body,
   99.94), at the addu (back edge wrong the other way), before both nops (the
   next-is-mult branch, TWO nops, +8 bytes).
   SCREENED: Default (2.7.2 -O2 -G8) 99.94, -O3 99.94, -G0 99.94, 2.7.2-cdk
   95.59 (with and without -G0), 2.6.0 93.54 - preset is right, no version
   reaches it.
   Loop shapes measured, each with this same single difference: for(;;)+break,
   for(j=i;j<nCount;j++), an empty do/while at the loop head. Worse: a do/while
   around the three memcpys (95.29/312), if/else+continue (81.78), a pRow
   pointer local (97.15%). Permuter 503 and 841 iterations in earlier rounds,
   base=1 best=1 both - and 1 IS the floor, since the score counts exactly this
   one differing line, so a further run cannot find anything; none run in 563.
   The body IS a selection sort: pCompare picks the extreme element of
   [i,nCount) and three memcpys rotate it into slot i through a HeapAlloc'd temp.
   The typedef must stay LIVE C above the stub, not inside the park: while a park
   swallowed it the body did not compile and every percentage measured for it
   came from a stale object. Do not re-hunt this one as a hand job.
 */
// ROUND 582 re-measured (un-parked, live, whole first diff read): 99.94 / 316 bytes /
//   79 insns = retail exactly, one differing line, bnez v0,+0x74 (retail, the
//   loop-head hazard nop) vs +0x78 (ours, the mult). lever.py names this:
//   c-a-loop-label-lands-after - maspsx emits the mflo follower and its nop as one
//   unit and appends the loop label afterwards, so the label always lands after the
//   nop; no cc1 line order can swap them (re-read in 542). Preset and loop shapes
//   were screened in 563; permuter floor is base=1 (its score counts exactly this
//   one line) so no run was spent this round. The fix is a maspsx lane change
//   (collect a following label before appending the hazard nop in
//   _handle_mflo_mfhi next_next-is-mult branch), proven isolated in 563: one
//   occurrence in the retail tree, one among 261 cc1 outputs. Do not re-brief.
/*
void func_80037878(u8* pData, s32 nCount, s32 nSize, ArchiveCompareFn pCompare) {
    u8* pTemp;
    s32 k;
    s32 i;
    s32 j;

    pTemp = HeapAlloc(nSize, 0);
    for (i = 0; i < nCount; i++) {
        k = i;
        j = i;
        while (j < nCount) {
            if (pCompare(pData + nSize * k, pData + j * nSize) > 0) {
                k = j;
            }
            j++;
        }
        memcpy(pTemp, pData + i * nSize, nSize);
        memcpy(pData + i * nSize, pData + nSize * k, nSize);
        memcpy(pData + nSize * k, pTemp, nSize);
    }
    HeapFree(pTemp);
}*/
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/archive_b", func_80037878);






extern volatile u32 D_80050618[3];

/* PARKED 96.00 (round 635 redo lane: un-parked, re-measured LIVE, whole first diff
   read): 20 bytes / 5 insns = retail's exact size and instruction stream. The ONE
   residual is the base register - retail lui/addiu $t0 then sw $a0,0($t0), ours
   the same three instructions through $v0. NAMED residual construct:
   a-call-free-single-block-temp-in-t0-is-a-compiler-trait - it is the retail
   compiler's local-alloc hand-out, not a spelling. The target is one word:
   g_FontClutData is 0x80050598..0x80050617 so 0x80050618 is the word after it, and
   both callers (MainSystemInit, FieldScriptSetTransitionParams) pass 0.
   NEW IN 635: the literal-address spelling, the one shape with no symbol
   relocation at all, probed through cc1_probe - it still emits
   li $2,-2147155968 / ori $2,$2,0x0618 / sw $4,0($2), i.e. $2 again, and maspsx
   renders that as %hi/%lo of the same address, so splat could not have told the
   two spellings apart. try_flags re-measured this round: 2.6.0 96.00,
   2.7.2-cdk -G0 77.80, -O3 the harness reports compile-failed.
   Earlier rounds, each with this same single differing line: twelve cc1_probe
   spellings (plain deref, value through a local, struct alias, pointer local,
   element through a local, mem_addr cast, non-volatile array, s32 array with an
   int parameter, const pointer, assigned pointer, volatile scalar, struct offset)
   all emit la $2, and forcing $2 busy moves the address to $3 and never to $8;
   -O0/-O1/-O2 and 2.6.0 all give $2; 2.7.2-cdk, 2.8.1 and cdk -G0 fold to the bare
   symbol macro (77.80, 16 bytes); permuter 5643 iterations base=20 best=20, and 20
   is the floor because its score counts exactly this one differing line.
   CONCLUSION: this tail of the module is hand-written assembler. The function
   directly below, func_800379C8, is a bare j-to-FontPrintf thunk and gcc 2.7.2 has
   no sibcall patterns in mips.md at all, so no C in this tree can produce either.
   Compiler/assembler ceiling, not a source question: do not re-brief as a hand job.
   ROUND 636 redo lane: un-parked and re-measured LIVE, 96.00% / 20 bytes / 5 insns
   (retail's exact size), single differing line is the base register t0 vs v0.
   NEW this round: 2.7.2-cdk at the unit's own flags (-O2 -G8) also folds to the bare
   symbol macro (77.8, 16 bytes), so the cdk lead does not apply here either;
   gcc-2.6.0 re-scored 96.0, same v0. PROVEN EXHAUSTED, leave as INCLUDE_ASM.
 */
// PARKED 96.00 (round 678 redo lane: un-parked, re-measured LIVE, whole first diff
//   read): 20 bytes / 5 insns = retail's exact size and instruction stream; the ONE
//   residual is the symbol-address base register - retail lui/addiu $t0 then
//   sw $a0,0($t0), ours the same three instructions through $v0.
//   NEW IN 678: the whole address-pseudo hand-out was swept in one pass with
//   cc1_probe.sh on `*D_80050618 = value;` (D_80050618 a volatile u32[3]) over
//   gcc-2.7.2-psx, gcc-2.6.0-psx and gcc-2.7.2-cdk-psx x -O1/-O2/-O3 (-Os does not
//   compile) x -G0/-G4/-G8. EVERY combination reports PROBE high=$2 low=$2; cdk
//   splits the address itself into $2 (lui $2,%hi then sw $4,%lo($2)) and -O0 emits
//   the bare symbol macro through $2 as well (sw $2,D_80050618). $8 is not reachable:
//   rounds 448/550 recorded the same walk plus the pressure probe (forcing $v0 busy
//   moves the pseudo to $v1, never to $t0), and a 5-instruction body cannot occupy
//   $2-$7 - see levers.md a-leaf-call-free-one-block-body.
//   The unit's NEXT glabel (func_800379C8) is a hand-written `j FontPrintf` thunk no
//   gcc 2.x emits, so this tail of the module is not our cc1's output.
//   INTERFACE: a plain one-word store. D_80050618 is the word right after
//   g_FontClutData (0x80050598..0x80050617); both callers (MainSystemInit,
//   FieldScriptSetTransitionParams) pass 0, and battling/main/misc12 reads it as an
//   index into a pointer array. Compiler/assembler ceiling, not a source question:
//   do not re-brief as a hand job.
// PARKED 96.00 (round 698 redo lane: un-parked, re-measured LIVE, whole first diff read): 20 bytes / 5 insns = retail's exact size and instruction stream; the ONE residual is the address base register, retail lui/addiu $t0 then sw $a0,0($t0) against the same three instructions through $v0. Body reconfirmed this round by m2c (single store) and twin_for (no twin), so the C is not the question. lever.py a-call-free-single-block-temp-in-t0-is-a-compiler-trait covers it: its round-678 sweep (45 compiler/-O/-G cells) plus 12 spellings and the register-pressure probe are the proof - a call-free one-block body's QTYs get the first free register and every cc1 in tools/ starts at $2, so $8 is unreachable from source. The next glabel, func_800379C8, is a hand-written 8-byte j thunk, so this module tail is not cc1 output. Closed; do not re-brief.
// PARKED 96.00 (round 718 redo lane: un-parked, re-measured LIVE, whole first diff read): 20 bytes / 5 insns = retail's exact stream; single residual is the address base register, retail lui/addiu $t0 then sw $a0,0($t0), ours the same three through $v0. Fresh evidence this round: m2c_draft gives the identical one-store body, twin_for reports no twin, ghidra_info confirms one 4-byte store at g_FontClutData+0x80. The unit screen the a-call-free-single-block-temp-in-t0-is-a-compiler-trait lever asks for: grep -l 'lui $t' over the unit's three stubs hits ONLY this one, and the next glabel (func_800379C8) is a hand-written 'j FontPrintf' thunk, so this module tail is not our cc1's output. 96.0 is under the 99 permuter exception and twelve spellings plus a 45-cell compiler/-O/-G sweep are already recorded; no new best, closed again.
/*
void func_800379B4(u32 value) {
    *D_80050618 = value;
}*/
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/archive_b", func_800379B4);









INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/archive_b", func_800379C8);
/* PARKED 0%. Retail is 8 bytes: `j FontPrintf` + `nop` - the disc word at 0x281C8
   is 0x0800DC03 (opcode 2, target 0x8003700C), no frame and a0 untouched, i.e. a
   SIBLING CALL that forwards the caller's arguments unchanged (callers in
   archive.c, field/scripts/virtual_machine.c and heap_debug.c pass up to five,
   and FontPrintf is variadic).
   RE-MEASURED (round 422, live, not stale): the variadic spelling
   `func_800379C8(char* pFormat, ...) { FontPrintf(pFormat); }` is 48 bytes /
   12 insns (the a1-a3 save area plus subu sp / sw ra / jal / lw ra / addu sp /
   j ra) and the one-argument spelling is 32 bytes / 8 insns. Both 0.00%.
   NOT EXPRESSIBLE ON THIS TOOLCHAIN: gcc 2.7.2 MIPS has no sibcall patterns -
   checked in the compiler source this round, /private/tmp/gcc-2.7.2.3/config/
   mips/mips.md has no sibcall/sib_call define_expand (neither does 2.8.1's), they
   arrive in gcc 3.x. Probed earlier with cc1_probe.sh under the unit's flags: the
   call still frames and `jal`s with -foptimize-sibling-calls and with a
   `__attribute__((noreturn))` callee declaration.
   - gcc-2.6.0 and 2.7.2-cdk 0%, gcc 2.8.1 frames + jal too (round 406).
   No other glabel in the linked binary or in any overlay starts with `j`, so
   retail's 8 bytes are a hand-written thunk or a compiler this project lacks.
   Levers: delay slot / c-a-bare-j-tail-call-thunk. Report SIBLING_CALL; a lone
   `j`-first glabel is not worth further diff runs. Leave as INCLUDE_ASM.
*/

void ArchiveNoOp(void) {
}

extern StreamDataQueueEntry D_8005A1DC[];
extern void* D_8005A1E0;
extern u16 D_8005A1E4;
extern u8* g_ArchiveStreamHeader;
extern u16 D_8005A1EC;
extern void* D_8005A1F0;
extern void* g_BattleStageData;
/* archive.c declares two parameters; retail's callers pass a third (always 0). */
extern void ArchiveStartStreamQueue(StreamDataQueueEntry* pQueue, s32 channel, s32 arg2);

/* The bare block below is load-bearing: written as `do { ... } while (0)` gcc
   swaps $s1/$s2 between nSecondSize and pSecond (99.68%, same instruction stream). */
int ArchiveStartStreamedFilePair(int nIndex, int nBaseIndex, void** pOut1, void** pOut2, void** pOut3) {
    StreamDataQueueEntry* pQueue;
    unsigned int nFirstSize;
    unsigned int nSecondSize;
    int nQueueIndex;
    void* pFirst;
    void* pSecond;
    int nSectionIndex;
    unsigned int nEntryIndex;
    int nResult;
    short nCount;

    nResult = 0;
    ArchiveGetArchiveOffsetIndices(&nSectionIndex, &nEntryIndex);
    ArchiveSetIndex(ARCHIVE_CD_DRIVE_SET_ADPCM_PLAY_CHANNEL, 3);
    HeapChangeCurrentUser(HEAP_USER_MASA, NULL);
    nCount = ArchiveDecodeSizeAbsolute(5);
    if (nIndex >= nCount / 2) {
        nResult = -1;
        *pOut1 = NULL;
        *pOut2 = NULL;
        *pOut3 = NULL;
    } else {
        nQueueIndex = nIndex * 2;
        {
            nFirstSize = nBaseIndex + 7;
            pFirst = HeapAlloc(ArchiveDecodeAlignedSize(nQueueIndex + nFirstSize), 1);
            HeapPinBlock(pFirst);
            nSecondSize = nQueueIndex + 6;
            pSecond = HeapAlloc(ArchiveDecodeAlignedSize(nSecondSize), 1);
        }
        HeapPinBlock(pSecond);
        pQueue = D_8005A1DC;
        pQueue->archiveIndex = nSecondSize;
        D_8005A1E0 = pSecond;
        D_8005A1E4 = nQueueIndex + 7 + nBaseIndex;
        g_ArchiveStreamHeader = pFirst;
        D_8005A1EC = 0;
        D_8005A1F0 = NULL;
        ArchiveStartStreamQueue(pQueue, 0, 0);
        *pOut1 = pSecond;
        *pOut2 = NULL;
        *pOut3 = g_ArchiveStreamHeader + 4;
        g_BattleStageData = g_ArchiveStreamHeader + 4;
    }
    ArchiveSetIndex(nSectionIndex, nEntryIndex);
    return nResult;
}
