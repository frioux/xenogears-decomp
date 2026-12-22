#include "common.h"

/* The file-server entry points are `break` calls into the dev-kit debug stub:
   the stub takes its arguments in a1..a3 (a0 unused) and answers with a status
   in v0 and the result in v1. */

// Hand-written Psy-Q assembly.
INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libsn", PCopen);

// Hand-written Psy-Q assembly.
INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libsn", PCclose);

// Hand-written Psy-Q assembly.
INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libsn", PClseek);

// Hand-written Psy-Q assembly.
INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libsn", PCcreate);

// Hand-written Psy-Q assembly.
INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libsn", PCinit);

// 98.92%, exact size: retail keeps the buffer pointer in s3 and the total in s2, this body has them
// swapped. Declaration order does not change it. Lead: the buffer pointer needs a lower allocation
// priority than the total.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libsn", PCread);
#else
int PCread(int fd, char *buff, int len) {
    char *pBuff;
    int nLeft;
    int nTotal;
    int nChunk;
    int nWritten;

    pBuff = buff;
    nLeft = len;
    nTotal = 0;
    if (nLeft != 0) {
        do {
            nChunk = nLeft;
            if ((u_int)nLeft > 0x8000)
                nChunk = 0x8000;
            nWritten = _SN_read(0, fd, nChunk, pBuff);
            nTotal += nWritten;
            if (nWritten == -1)
                return -1;
            pBuff += nWritten;
            nLeft -= nWritten;
            if (nWritten < nChunk)
                break;
        } while (nLeft != 0);
    }
    return nTotal;
}
#endif

// Hand-written Psy-Q assembly.
INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libsn", _SN_read);

// 98.92%, exact size: as PCread, the buffer pointer and the total are in each other's saved
// register (retail: s3 and s2).
#ifndef NON_MATCHING
INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libsn", PCwrite);
#else
int PCwrite(int fd, char *buff, int len) {
    char *pBuff;
    int nLeft;
    int nTotal;
    int nChunk;
    int nWritten;

    pBuff = buff;
    nLeft = len;
    nTotal = 0;
    if (nLeft != 0) {
        do {
            nChunk = nLeft;
            if ((u_int)nLeft > 0x8000)
                nChunk = 0x8000;
            nWritten = func_8004C530(0, fd, nChunk, pBuff);
            nTotal += nWritten;
            if (nWritten == -1)
                return -1;
            pBuff += nWritten;
            nLeft -= nWritten;
            if (nWritten < nChunk)
                break;
        } while (nLeft != 0);
    }
    return nTotal;
}
#endif
