#include "common.h"
#include "psyq/libgte.h"
#include "psyq/gtemac.h"
#include "psyq/inline_c.h"

// This file covers 0x393C4-0x39778 only: MatrixNormal's tail pad word at 0x39778
// is an `asm` subsegment in config/slus_006.64.yaml and psyq/libgte_loadaverage
// continues from 0x3977C.
//
// These are Sony's hand-written Psy-Q routines. VectorNormalS branches into the
// middle of VectorNormalSS.

ASM_SOURCE("src/slus_006.64/psyq/libgte", InitGeom);

ASM_SOURCE("src/slus_006.64/psyq/libgte", SquareRoot0);

ASM_SOURCE("src/slus_006.64/psyq/libgte", InvSquareRoot);

ASM_SOURCE("src/slus_006.64/psyq/libgte", VectorNormalS);

ASM_SOURCE("src/slus_006.64/psyq/libgte", VectorNormal);

ASM_SOURCE("src/slus_006.64/psyq/libgte", VectorNormalSS);

ASM_SOURCE("src/slus_006.64/psyq/libgte", VectorNormalCore);

ASM_SOURCE("src/slus_006.64/psyq/libgte", MatrixNormal);
