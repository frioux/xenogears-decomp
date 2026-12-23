#include "common.h"

// setjmp and longjmp save and restore ra, gp, sp, fp and s0-s7 at fixed offsets,
// which no C definition reproduces, so both are assembly.
//
// This file covers 0x3C650-0x3C6C8 only: Psy-Q's shipped .OBJ pads a function's
// tail with nops and the retail linker kept them, so CLIPEvbf's two pad
// words at 0x3C6C8 are an `asm` subsegment in config/slus_006.64.yaml and the
// rest of the unit is psyq/libapi_2_b.

ASM_SOURCE("src/slus_006.64/psyq/libapi_2", setjmp);

ASM_SOURCE("src/slus_006.64/psyq/libapi_2", longjmp);

// longjmp's own `jr $ra` tail -- longjmp's .size stops before it -- which is the
// only definition that reproduces the two instructions. Its 8 bytes of tail
// alignment padding are an `asm` subsegment in config/slus_006.64.yaml.
void CLIPEvbf(void) {
}
