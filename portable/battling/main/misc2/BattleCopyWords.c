// Portable BattleCopyWords: copies byteCount bytes a word at a time. byteCount must be a
// non-zero multiple of 4 and both pointers word aligned: it copies before it tests.
//
// Verified by portable/test/run.py against the retail routine: 1 to 64 words.
#include "common.h"

void BattleCopyWords(void* pDst, void* pSrc, s32 byteCount) {
    u32* pOut = (u32*)pDst;
    const u32* pIn = (const u32*)pSrc;
    const u32* pEnd = (const u32*)((const u8*)pSrc + byteCount);

    do {
        *pOut++ = *pIn++;
    } while (pIn != pEnd);
}
