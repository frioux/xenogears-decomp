#include "common.h"

extern long g_DsSyncCallback;
extern long g_DsReadyCallback;

extern int DMACallback(int id, void (*pCallbackFn)());
extern void _SendPAD();

// Hand-written Psy-Q assembly.
INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libapi_b", _SendPAD);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libapi_b", _send_pad);

// The four words _send_pad copies into the BIOS pad handler, not a function, and the label
// its loop stops at.
INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libapi_b", SendPadPatch);
INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libapi_b", SendPadPatchEnd);

void SendPAD(void) {
    _SendPAD();
}

INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libapi_b", _remove_ChgclrPAD);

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

/*
The rest of this unit is the hand-patched PAD/BiOS-call region and cannot be
converted:
- _send_pad / _remove_ChgclrPAD save $ra to a global (D_800593B4 / D_800593C4),
  enter the BIOS through a constant vector (`li t2,0xB0; jalr t2; li t1,0x57`)
  and patch two tables from a here-doc blob starting at SendPadPatch. No C
  definition emits `sw $ra,<global>`, the $t1 BIOS selector, or the 0x0x20-style
  `addi` maspsx flags as handwritten (same blocker as psyq/libcard.c).
- _remove_ChgclrPAD additionally has a pad `nop` after `.size`, so
  tools/scripts/convertible.py marks it BLOCKED.
- SendPadPatch is not a function at all: its symbol is one word (`and
  $v0,$v0,$s5`, the first word of the patch blob), then the blob's three zero
  words. The shortest C definition is two words, so no C body can size this
  region; it stays asm.
*/
