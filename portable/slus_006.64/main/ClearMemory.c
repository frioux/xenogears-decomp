// Portable ClearMemory: zeroes the words after pStart up to and including pEnd. pStart
// must not be above pEnd, both word aligned.
//
// Verified by portable/test/run.py against the retail routine: ranges of 0 to 64 words.
#include "common.h"

void ClearMemory(u32* pStart, u32* pEnd) {
    while (pStart != pEnd) {
        pStart++;
        *pStart = 0;
    }
}
