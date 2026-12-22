#include "common.h"
#include "psyq/libgte.h"
#include "psyq/gtemac.h"
#include "psyq/inline_c.h"

// Psy-Q libgte from RotAverageNclip4 through RotMatrixYXZ. RotAverage4 (the
// function before it) is padded to 16 bytes in the shipped .OBJ, so the nop at
// 0x3B038 is an `asm` subsegment in config/slus_006.64.yaml and this file starts
// at 0x3B03C; it ends at 0x3B3B8, where RotMatrixYXZ's own pad word is the next
// `asm` subsegment and psyq/libgte_average_b_2 begins.

// Hand-written Psy-Q assembly.
INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libgte_average_b", RotAverageNclip4);

// Hand-written Psy-Q assembly.
INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libgte_average_b", TransposeMatrix);

// Hand-written Psy-Q assembly.
INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libgte_average_b", RotMatrixYXZ);
