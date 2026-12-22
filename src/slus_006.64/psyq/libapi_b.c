#include "common.h"

extern void (*g_PadSendHook)();
extern long D_80062640;
extern long D_80062644;

extern int DMACallback(int id, void (*pCallbackFn)());
extern void _SendPAD();

/* Best 97.80% (40 bytes = retail 40, 10 insns both; both residuals are hand-asm
   facts, re-measured this round: unit flags 97.80, gcc-2.7.2-cdk 97.80,
   gcc-2.6.0 97.80, same two rows every time):
   - the call target sits in $t1 where cc1 puts $v0; the only differing rows are
     the %hi/%lo pair on g_PadSendHook and the `jalr`.  Retail's `lui $t1` then
     `lw $t1,%lo($t1)` is maspsx's at-free expansion, which ties the %hi base to
     the load's destination, so retail's source register really was $t1 - and
     $t1 is the outlier here: 75 of the 88 indirect calls already matched in
     slus_006.64 use $v0.  cc1_probe on eight spellings this round (direct call,
     returned call, hook local, u_long cast, struct member, local-array argument,
     plus the 13 of earlier rounds incl. -O1, -O2, gcc 2.6.0, 2.7.2-cdk) all emit
     `lw $2,g_PadSendHook`; permuter 4872 iterations base=20 best=20.
   - `sw $ra,0x14($sp)` in a 0x18 frame, where cc1 puts it at 0x10.  cc1's own
     .frame line for the bare body reads `vars= 0, regs= 1/0, args= 16, extra= 0`
     and the save block sits directly above args+vars, so retail's 0x14 needs
     args+vars=20.  Re-measured this round: a 4-byte stack object quantises vars
     to 8, not 4 (`u_char b[4]; b[0]=0;` gives `vars= 8, args= 16`, i.e. a 0x20
     frame with ra at 0x18; passing b to the call gives the same 0x20), and
     args=20 is unreachable because outgoing args round to 8 (a 5-argument
     prototyped call reports args=24), so there is no vars=4 and no args=20
     spelling; gcc 2.6.0 and 2.7.2-cdk emit the same 0x18 frame with ra at 0x10,
     so it is not a compiler-version residual either.  The 4 bytes at 0x10 are
     also unreachable in principle: a var slot exists only if something reads or
     writes it, and retail's 0x10-0x13 has no access at all, which is a
     hand-written frame rather than an allocator choice.
   Both neighbours (func_80040BA4, _remove_ChgclrPAD) are hand-patched asm, and
   the two residuals are the same hand-asm idiom seen from two sides: retail's
   `lui $t1` + `lw $t1,%lo($t1)` is maspsx's at-free expansion of a written
   `lw $t1,g_PadSendHook` macro (the destination register is the base), and the
   0x14 ra save is that hand-written 0x18 frame.  So this stub is asm-origin
   (levers.md 'a-bare-j-tail-call-thunk' is the same class - retail hand asm that
   no cc1 in tools/ reproduces).  levers.md 'j-indirect-call-through-a-global'
   IS this function's own entry and closes both residuals, so do not un-park
   this stub again.  Round 741 un-parked and re-measured: 97.80% / 40 bytes / 10
   insns, the same two rows, nothing new; twin_for.py returns only three LOOSE
   direct-call thunks in psyq/libcd (0/10 same words), so no twin here. */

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
