#include "common.h"
#include "psyq/libsn.h"

/* The file-server entry points are `break` calls into the dev-kit debug stub:
   the stub takes its arguments in a1..a3 (a0 unused) and answers with a status
   in v0 and the result in v1. These entry points are Psy-Q assembly. */

ASM_SOURCE("src/slus_006.64/psyq/libsn", PCopen);

ASM_SOURCE("src/slus_006.64/psyq/libsn", PCclose);

ASM_SOURCE("src/slus_006.64/psyq/libsn", PClseek);

ASM_SOURCE("src/slus_006.64/psyq/libsn", PCcreate);

ASM_SOURCE("src/slus_006.64/psyq/libsn", PCinit);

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

ASM_SOURCE("src/slus_006.64/psyq/libsn", _SN_read);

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
        n = _SN_write(0, fd, nChunk, buff);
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

ASM_SOURCE("src/slus_006.64/psyq/libsn", _SN_write);
