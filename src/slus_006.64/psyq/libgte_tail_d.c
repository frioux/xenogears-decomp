#include "common.h"
#include "psyq/libgte.h"
#include "psyq/gtemac.h"
#include "psyq/inline_c.h"

// TransMatrix and ScaleMatrix. It is its own translation unit only because both
// carry tail pad words in retail -- the shipped .OBJ pads every function's tail
// to a 16-byte multiple and the linker kept them -- and the twelve bytes at
// 0x3A6F0 are the `asm` subsegment in config/slus_006.64.yaml; 0x3A5C0, inside
// TransMatrix's stub, is TransMatrix's own. This file covers 0x3A59C-0x3A6F0.

// Hand-written Psy-Q assembly.
INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libgte_tail_d", TransMatrix);

// Hand-written Psy-Q assembly.
INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libgte_tail_d", ScaleMatrix);
