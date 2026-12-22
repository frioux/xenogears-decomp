#include "common.h"

INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libcard_b", CardAckWaitHook);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libcard_b", _patch_card);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libcard_b", CardDelayHook);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libcard_b", _patch_card2);

// Hand-written delay loop.
INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libcard_b", CardLongDelayLoop);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libcard_b", _ExitCard);

/*
Hand-written card-BIOS patch layer (the tail of libcard that got split off, see
the note at the end of libcard.c). Psy-Q shipped it as assembly: _ExitCard is
all 26 code words of LIBCARD/END.OBJ's _ExitCard and CardLongDelayLoop is words 27-32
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

- CardAckWaitHook (0x3F080) opens with a trampoline -- lui, addiu of D_8004E894,
  `jr $v0` to the very next instruction, two nops -- and D_8004E894 is the hook
  body: it takes the I/O base in $v1, returns unless bit 0x80 of +0x1074 (I_MASK)
  is set, spins while bit 0x80 of +0x1044 (JOY_STAT, the /ACK line) is set, then
  jumps back into the BIOS through the RAM pointer jtbl_800593E8.
- _patch_card finds the BIOS routine whose address the exception handler (entry 6
  of the table B0-0x56 returns) builds at +0x70/+0x74, copies the 5 trampoline
  words over that routine at +0x28 and stores the address after them in
  jtbl_800593E8.
- CardDelayHook (0x3F160) is 5 words that call CardDelayHook itself, followed by a
  200-iteration delay loop whose bnez delay slot is a bare nop (gcc always fills it).
- _patch_card2 swaps those 5 words with the 5 at +0x9C8 from entry 0x5B of the table
  B0-0x57 returns and calls FlushCache(): the BIOS then calls CardDelayHook, which
  runs the displaced words and the delay. StopCARD's second call swaps them back.
- _ExitCard writes the zero words from D_8004EA88 on over the exception handler at
  +0x70..+0x78, which removes the call _patch_card reads there.
- CardLongDelayLoop is a delay loop of 0x31FFFF iterations that nothing calls. It
  is the one stub here that does not touch $ra, and it looks like C: `i = 0x320000;
  do {} while (--i);` under gcc 2.8.0 -O1 gives retail's six instructions with the
  counter in $v0. Retail counts in $t6 with every lower register free, which no
  local cc1 (gcc 2.6.0 to 2.8.0, -O0 to -O3) does.

On top of that, tools/scripts/convertible.py marks CardLongDelayLoop (instructions
after .size) and _ExitCard (owns D_8004EA88) BLOCKED. Each of those two owns
what follows its .size too, so neither can be carved: three pad nops after
CardLongDelayLoop, and after _ExitCard the two zero words of D_8004EA88 itself --
data its own body copies, not padding.

Names: EnterCriticalSection/ExitCriticalSection/FlushCache (libapi), BIOS B0
function numbers 0x56/0x57, and the patch pointer jtbl_800593E8.
*/
