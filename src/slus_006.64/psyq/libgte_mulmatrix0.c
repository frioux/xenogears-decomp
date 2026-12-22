#include "common.h"
#include "psyq/libgte.h"
#include "psyq/gtemac.h"
#include "psyq/inline_c.h"

// MulMatrix0 (LIBGTE/MTX_000.OBJ) is its own translation unit only because the
// shipped .OBJ pads its tail to a 16-byte multiple: the nop at 0x39B18 is the
// `asm` subsegment in config/slus_006.64.yaml, so psyq/libgte_tail starts at the
// next function. Nothing else separates the two files.

// Hand-written Psy-Q assembly.
INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libgte_mulmatrix0", MulMatrix0);
