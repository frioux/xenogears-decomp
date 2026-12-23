#include "common.h"
#include "psyq/libgte.h"
#include "psyq/gtemac.h"
#include "psyq/inline_c.h"

// RotMatrixX on: RotMatrixZYX (the function before it) carries one tail pad word
// in retail, so the four bytes at 0x3B648 are an `asm` subsegment in
// config/slus_006.64.yaml and this file covers 0x3B64C-0x3B7E4. See
// psyq/libgte_average_b.

// Hand-written Psy-Q assembly.
ASM_SOURCE("src/slus_006.64/psyq/libgte_average_b_3", RotMatrixX);
