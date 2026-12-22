#include "common.h"
#include "psyq/libgte.h"
#include "psyq/gtemac.h"
#include "psyq/inline_c.h"

// This file covers 0x393C4-0x39778 only: MatrixNormal's tail pad word at 0x39778
// is an `asm` subsegment in config/slus_006.64.yaml and psyq/libgte_loadaverage
// continues from 0x3977C.
//
// The stubs are Sony's hand-written vector.s. VectorNormal, VectorNormalS and
// VectorNormalSS share VectorNormalCore and a private calling convention (operands
// and results in $t0-$t2, $ra parked in $a3); VectorNormalS branches into the
// middle of VectorNormalSS.

INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libgte", InitGeom);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libgte", SquareRoot0);

// Psy-Q hand-written assembly (LZCS/LZCR, `addi`, `sub`).
INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libgte", InvSquareRoot);
INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libgte", VectorNormalS);

// Hand-written Psy-Q assembly.
INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libgte", VectorNormal);

// Hand-written Psy-Q assembly.
INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libgte", VectorNormalSS);

// Hand-written Psy-Q assembly.
INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libgte", VectorNormalCore);

// Hand-written Psy-Q assembly.
INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libgte", MatrixNormal);
