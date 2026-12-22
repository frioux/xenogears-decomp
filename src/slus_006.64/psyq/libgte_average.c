#include "common.h"
#include "psyq/libgte.h"
#include "psyq/gtemac.h"
#include "psyq/inline_c.h"

// RotAverage4 alone. Both neighbours are padded to a 16-byte multiple in the
// shipped .OBJ and the linker kept the padding: RotTransPers4's two words at
// 0x3AFB4 and RotAverage4's own at 0x3B038 are `asm` subsegments in
// config/slus_006.64.yaml, so this file covers 0x3AFBC-0x3B038.

// Hand-written Psy-Q assembly.
INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libgte_average", RotAverage4);
