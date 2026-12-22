#include "common.h"

extern void (*g_PadSendHook)();
extern long D_80062640;
extern long D_80062644;

extern int DMACallback(int id, void (*pCallbackFn)());
extern void _SendPAD();

// PARKED 97.80% (40 bytes = retail). Hand-written assembly, part of the PAD tail-hook region:
// retail takes g_PadSendHook into $t1 (gcc: $v0) and saves $ra at 0x14 of a 0x18 frame
// (gcc: 0x10, and the 4 bytes below are never touched). Same under gcc 2.6.0, 2.7.2, 2.7.2-cdk.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libapi_b", _SendPAD);
#else
void _SendPAD(void) {
    (*g_PadSendHook)();
}
#endif

INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libapi_b", func_80040BA4);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libapi_b", func_80040C20);

void SendPAD(void) {
    _SendPAD();
}

INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libapi_b", _remove_ChgclrPAD);

long DsSyncCallback(long value) {
    long* pHook = &D_80062640;
    long old = *pHook;

    *pHook = value;
    return old;
}

long DsReadyCallback(long value) {
    long* pHook = &D_80062644;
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
- func_80040BA4 / _remove_ChgclrPAD save $ra to a global (D_800593B4 / D_800593C4),
  enter the BIOS through a constant vector (`li t2,0xB0; jalr t2; li t1,0x57`)
  and patch two tables from a here-doc blob starting at func_80040C20. No C
  definition emits `sw $ra,<global>`, the $t1 BIOS selector, or the 0x0x20-style
  `addi` maspsx flags as handwritten (same blocker as psyq/libcard.c).
- _remove_ChgclrPAD additionally has a pad `nop` after `.size`, and func_80040C20
  owns the 12 data bytes D_80040C30, so tools/scripts/convertible.py marks both
  BLOCKED.
- func_80040C20 is not a function at all: its symbol is one word (`and
  $v0,$v0,$s5`, the first word of the patch blob), then three pad words, then the
  D_80040C30 data it owns. The shortest C definition is two words, so no C body
  can size this region; it stays asm.
*/
