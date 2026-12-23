#include "common.h"

extern long g_DsSyncCallback;
extern long g_DsReadyCallback;

extern int DMACallback(int id, void (*pCallbackFn)());
extern void _SendPAD();

// Hand-written Psy-Q assembly.
ASM_SOURCE("src/slus_006.64/psyq/libapi_b", _SendPAD);

ASM_SOURCE("src/slus_006.64/psyq/libapi_b", _send_pad);

// The four words _send_pad copies into the BIOS pad handler, not a function, and the label
// its loop stops at.
ASM_SOURCE("src/slus_006.64/psyq/libapi_b", SendPadPatch);
ASM_SOURCE("src/slus_006.64/psyq/libapi_b", SendPadPatchEnd);

void SendPAD(void) {
    _SendPAD();
}

ASM_SOURCE("src/slus_006.64/psyq/libapi_b", _remove_ChgclrPAD);

long DsSyncCallback(long value) {
    long* pHook = &g_DsSyncCallback;
    long old = *pHook;

    *pHook = value;
    return old;
}

long DsReadyCallback(long value) {
    long* pHook = &g_DsReadyCallback;
    long old = *pHook;

    *pHook = value;
    return old;
}

void* DsDataCallback(void (*pCallbackFn)()) {
    DMACallback(3, pCallbackFn);
}
