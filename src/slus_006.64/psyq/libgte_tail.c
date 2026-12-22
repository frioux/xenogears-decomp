#include "common.h"
#include "psyq/libgte.h"
#include "psyq/gtemac.h"
#include "psyq/inline_c.h"

// The middle of the tail of Psy-Q's libgte: CompMatrix through ScaleMatrixL.
// Every time the shipped .OBJ's 16-byte tail padding (which retail's linker kept)
// puts a nop after a function, that pad becomes its own `asm` subsegment in
// config/slus_006.64.yaml and splits the run of C: 0x39A08 for LoadAverageCol
// starts psyq/libgte_mulmatrix0, 0x39B18 starts this file at CompMatrix, 0x3A070
// (ScaleMatrixL's) starts psyq/libgte_tail_c at SetMulMatrix, 0x3A2C4 starts
// psyq/libgte_mulmatrix at MulMatrix, 0x3A3D8 starts psyq/libgte_mulmatrix2,
// 0x3A4E8 starts psyq/libgte_tail_b and 0x3A598 psyq/libgte_tail_d. Keep the
// seven files one unit's worth of code.

// Hand-written Psy-Q assembly.
INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libgte_tail", CompMatrix);

// Hand-written Psy-Q assembly.
INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libgte_tail", ApplyMatrixLV);

// Hand-written Psy-Q assembly.
INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libgte_tail", ApplyRotMatrix);
// Hand-written Psy-Q assembly.
INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libgte_tail", PushMatrix);

// Hand-written Psy-Q assembly.
INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libgte_tail", PopMatrix);

// Hand-written Psy-Q assembly.
INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libgte_tail", ScaleMatrixL);
