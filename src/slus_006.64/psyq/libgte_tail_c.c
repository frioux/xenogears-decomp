#include "common.h"
#include "psyq/libgte.h"
#include "psyq/gtemac.h"
#include "psyq/inline_c.h"

// The last of the pad slices of Psy-Q's libgte tail: SetMulMatrix and
// ApplyRotMatrixLV. It is its own translation unit only because ScaleMatrixL
// (the function before SetMulMatrix) carries three pad words in retail -- the
// shipped .OBJ pads every function's tail to a 16-byte multiple -- and the twelve
// bytes at 0x3A070 are the `asm` subsegment in config/slus_006.64.yaml;
// 0x3A2C4 is ApplyRotMatrixLV's own pad, which starts psyq/libgte_mulmatrix.

// Hand-written Psy-Q assembly.
INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libgte_tail_c", SetMulMatrix);

// Hand-written Psy-Q assembly.
INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libgte_tail_c", ApplyRotMatrixLV);
