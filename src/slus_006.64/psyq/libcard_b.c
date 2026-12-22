#include "common.h"

INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libcard_b", _card_hook_trampoline);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libcard_b", _patch_card);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libcard_b", _card2_hook_trampoline);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libcard_b", _patch_card2);

// Hand-written delay loop.
INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libcard_b", _patch_card2_delay);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libcard_b", _ExitCard);

/*
Hand-written card-BIOS patch layer (the tail of libcard that got split off, see
the note at the end of libcard.c). Psy-Q shipped it as assembly: _ExitCard is
all 26 code words of LIBCARD/END.OBJ's _ExitCard and _patch_card2_delay is words 27-32
of LIBCARD/PATCH.OBJ's _patch_card2 (sig40.txt, deadbeef being the .OBJ's own
relocations). All six stubs are unreachable from C: five keep their return
address in a global instead of a stack frame (D_800593E4 for the BIOS B0-0x57
group, D_800593F4 for the 0x56 group) and end with
`lw ra,<global>; nop; jr ra; nop`. gcc cannot write $ra to a global, and any C
spelling of these calls out through a 0x20 frame that saves ra, s0 and s1
(measured: _patch_card2, the most C-shaped of them, 40.30%). They also reach the
BIOS through the constant vector `li t2,0xB0; jalr t2; li t1,0x56|0x57`; gcc
emits `jal <symbol>`, never a jalr through a register holding a constant.

The unit is one 0x210-byte blob whose first 5 words are runtime-patched
trampolines, which is why two of the stubs look like nonsense as code:

- _card_hook_trampoline (0x3F080) is a trampoline header -- lui, addiu of D_8004E894,
  `jr $v0` to the very next instruction, two nops -- and D_8004E894 is the real
  hook body: it takes its base pointer in $v1, which gcc never uses for an
  argument. It returns unless bit 0x80 of +0x1074 is set, spins while bit 0x80 of
  +0x1044 is set, then jumps through the RAM pointer jtbl_800593E8.
- _patch_card copies those same 5 words the other way: from _card_hook_trampoline into
  the B0-0x56 work struct at +0x28, and stores the end pointer in
  jtbl_800593E8, so the body above is the pre-patch original.
- _card2_hook_trampoline (0x3F160) is the other trampoline header, a `jalr` to itself,
  followed by a 200-iteration delay loop whose bnez delay slot is a bare nop
  (gcc always fills it).
- _patch_card2 copies the 5 words at B0-0x57 work +0x9C8 over _card2_hook_trampoline and
  FlushCache()s.
- _ExitCard copies its own inline data -- D_8004EA88, the two zero words that
  end the unit's range -- into the B0-0x56 struct at +0x6C.
- _patch_card2_delay is the delay loop _patch_card2 installs, 0x31FFFF iterations. It
  is the one stub here that does not touch $ra, and it looks like C: `i = 0x320000;
  do {} while (--i);` under gcc 2.8.0 -O1 gives retail's six instructions with the
  counter in $v0. Retail counts in $t6 with every lower register free, which no
  local cc1 (gcc 2.6.0 to 2.8.0, -O0 to -O3) does.

On top of that, tools/scripts/convertible.py marks _patch_card2_delay (instructions
after .size) and _ExitCard (owns D_8004EA88) BLOCKED. Each of those two owns
what follows its .size too, so neither can be carved: three pad nops after
_patch_card2_delay, and after _ExitCard the two zero words of D_8004EA88 itself --
data its own body copies, not padding.

Names: EnterCriticalSection/ExitCriticalSection/FlushCache (libapi), BIOS B0
function numbers 0x56/0x57, and the patch pointer jtbl_800593E8.
*/
