#include "common.h"

extern void (*g_PadSendHook)();
extern long D_80062640;
extern long D_80062644;

extern int DMACallback(int id, void (*pCallbackFn)());
extern void _SendPAD();

/* Best 97.80% (40 bytes = retail 40, 10 insns both; two residuals, both
   hand-asm facts, re-measured and re-probed this round):
   - the call target sits in $t1 where cc1 puts $v0; the only differing rows are
     the %hi/%lo pair on g_PadSendHook and the `jalr`.  Retail's `lui $t1` then
     `lw $t1,%lo($t1)` is maspsx's at-free expansion, which ties the %hi base to
     the load's destination, so retail's source register really was $t1 - and
     $t1 is the outlier here: 75 of the 88 indirect calls already matched in
     slus_006.64 use $v0.  13 spellings measured (direct call, hook local, cast
     from u_long, array element, struct member, pointer-to-pointer, volatile,
     `int (*hook)()`, `int _SendPAD` returning the call, -O1, -O2, gcc 2.6.0,
     2.7.2-cdk) all give $v0; permuter 4872 iterations base=20 best=20.
   - `sw $ra,0x14($sp)` in a 0x18 frame, where cc1 puts it at 0x10.  cc1 anchors
     the register save block directly above the outgoing-args area, so ra's slot
     is args+vars and retail's 20 needs args+vars=20.  args=20 is unreachable
     because outgoing args round to 8 (cc1_probe: a 5-argument prototyped call
     reports args=24), and vars is quantised to 0 or 8 - on this unit's own flags
     `u_long t[1]` and a 4-byte struct optimise to vars 0, while `u_char t[4]`,
     `u_char t[5]`, `u_short t[2]` and `u_long t[2]` all report vars 8, so there
     is no vars=4 spelling.  gcc 2.6.0 and 2.7.2-cdk emit the same 0x18 frame
     with ra at 0x10, so it is not a compiler-version residual either.
   Both neighbours (func_80040BA4, _remove_ChgclrPAD) are hand-patched asm, an
   explicit `lui $t1` base is that style, and 0x10-0x13 of retail's frame hold no
   access at all: treat this stub as asm-origin. */

INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libapi_b", _SendPAD);
/*
void _SendPAD(void) {
    (*g_PadSendHook)();
}*/


INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libapi_b", func_80040BA4);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libapi_b", func_80040C20);

void SendPAD(void) {
    _SendPAD();
}

INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libapi_b", _remove_ChgclrPAD);

long func_80040CBC(long value) {
    long* pHook = &D_80062640;
    long old = *pHook;

    *pHook = value;
    return old;
}

long func_80040CD0(long value) {
    long* pHook = &D_80062644;
    long old = *pHook;

    *pHook = value;
    return old;
}

void* func_80040CE4(void (*pCallbackFn)()) {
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
