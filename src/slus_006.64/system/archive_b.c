#include "common.h"
#include "system/memory.h"
#include "system/archive.h"
#include "psyq/memory.h"

typedef s32 (*ArchiveCompareFn)(u8* pA, u8* pB);

// PARKED 99.94: maspsx puts the inner loop's label after the mflo hazard nop, retail before it
// (class maspsx-label-order in tools/rounds/next_round.py). No C change reaches it.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/archive_b", SystemSelectionSort);
#else
void SystemSelectionSort(u8* pData, s32 nCount, s32 nSize, ArchiveCompareFn pCompare) {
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

// Hand-written assembly: the address of the stored word is built in $t0. A plain store
// folds the address into `sw`; a store through a volatile pointer gives retail's five
// instructions, but with the address in $v0 under every local cc1 and -O level.
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/archive_b", BattlingSetMainTaskIndex);

// Hand-written: `j FontPrintf` / `nop`, a tail call that no gcc 2.x MIPS port emits.
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/archive_b", FontPrintfThunk);

void ArchiveNoOp(void) {
}

extern StreamDataQueueEntry g_ArchiveFilePairQueue[];
extern void* g_ArchiveFilePairQueueFirstData;
extern u16 g_ArchiveFilePairQueueSecondIndex;
extern u8* g_ArchiveStreamHeader;
extern u16 g_ArchiveFilePairQueueEndIndex;
extern void* g_ArchiveFilePairQueueEndData;
extern void* g_BattleStageData;
/* archive.c declares two parameters; retail's callers pass a third (always 0). */
extern void ArchiveStartStreamQueue(StreamDataQueueEntry* pQueue, s32 channel, s32 mode);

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
        pQueue = g_ArchiveFilePairQueue;
        pQueue->archiveIndex = nSecondSize;
        g_ArchiveFilePairQueueFirstData = pSecond;
        g_ArchiveFilePairQueueSecondIndex = nQueueIndex + 7 + nBaseIndex;
        g_ArchiveStreamHeader = pFirst;
        g_ArchiveFilePairQueueEndIndex = 0;
        g_ArchiveFilePairQueueEndData = NULL;
        ArchiveStartStreamQueue(pQueue, 0, 0);
        *pOut1 = pSecond;
        *pOut2 = NULL;
        *pOut3 = g_ArchiveStreamHeader + 4;
        g_BattleStageData = g_ArchiveStreamHeader + 4;
    }
    ArchiveSetIndex(nSectionIndex, nEntryIndex);
    return nResult;
}
