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

int PCread(int fd, char *buff, int len) {
    int nTotal;
    int nChunk;
    int n;

    nTotal = 0;
    while (len != 0) {
        nChunk = len;
        if ((u_int)len > 0x8000) {
            nChunk = 0x8000;
        }
        n = _SN_read(0, fd, nChunk, buff);
        if (n == -1) {
            return -1;
        }
        nTotal += n;
        buff += n;
        len -= n;
        if (n < nChunk) {
            return nTotal;
        }
    }
    return nTotal;
}

// Hand-written Psy-Q assembly.
INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libsn", _SN_read);

int PCwrite(int fd, char *buff, int len) {
    int nTotal;
    int nChunk;
    int n;

    nTotal = 0;
    while (len != 0) {
        nChunk = len;
        if ((u_int)len > 0x8000) {
            nChunk = 0x8000;
        }
        n = func_8004C530(0, fd, nChunk, buff);
        if (n == -1) {
            return -1;
        }
        nTotal += n;
        buff += n;
        len -= n;
        if (n < nChunk) {
            return nTotal;
        }
    }
    return nTotal;
}
