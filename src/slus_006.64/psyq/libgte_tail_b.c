#include "common.h"
#include "psyq/libgte.h"
#include "psyq/gtemac.h"
#include "psyq/inline_c.h"

// ApplyMatrix and ApplyMatrixSV. It is its own translation unit only because
// MulMatrix2 (the function before ApplyMatrix) carries a pad word in retail --
// the shipped .OBJ pads every function's tail to a 16-byte multiple -- and the
// four bytes at 0x3A4E8 come from the `asm` subsegment in
// config/slus_006.64.yaml; 0x3A598 is ApplyMatrixSV's pad and starts
// psyq/libgte_tail_d. Keep the six files one unit's worth of code.

// Hand-written Psy-Q assembly.
INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libgte_tail_b", ApplyMatrix);

// Hand-written Psy-Q assembly.
INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libgte_tail_b", ApplyMatrixSV);

