#include "common.h"
#include "system/memory.h"
#include "system/archive.h"
#include "psyq/memory.h"

typedef s32 (*ArchiveCompareFn)(u8* pA, u8* pB);

// PARKED 99.94 (316 bytes, retail's size and instruction stream). One line differs: the inner
// loop's back edge. Retail: mflo t0 / addu s1,t0,s6 / LABEL / nop / mult. Ours: the label lands
// after the hazard nop (bnez +0x78 vs +0x74), because maspsx emits the mflo follower and its nop as
// one unit and appends the label afterwards. Needs a maspsx change (collect a following label
// before appending the nop in _handle_mflo_mfhi), not a C change.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/archive_b", func_80037878);
#else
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
}
#endif







// Hand-written assembly: the address of the stored word is built in $t0.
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
