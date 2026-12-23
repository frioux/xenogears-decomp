#include "common.h"
#include "psyq/libgte.h"
#include "psyq/gtemac.h"
#include "psyq/inline_c.h"

// TransMatrix and ScaleMatrix. It is its own translation unit only because both
// carry tail pad words in retail -- the shipped .OBJ pads every function's tail
// to a 16-byte multiple and the linker kept them -- and the twelve bytes at
// 0x3A6F0 are the `asm` subsegment in config/slus_006.64.yaml; TransMatrix's own
// pad, at 0x3A5C0, is part of TransMatrix.s. This file covers 0x3A59C-0x3A6F0.

// Hand-written Psy-Q assembly.
ASM_SOURCE("src/slus_006.64/psyq/libgte_tail_d", TransMatrix);

// Hand-written Psy-Q assembly.
ASM_SOURCE("src/slus_006.64/psyq/libgte_tail_d", ScaleMatrix);
