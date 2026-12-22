#include "common.h"
#include "psyq/libgte.h"
#include "psyq/gtemac.h"
#include "psyq/inline_c.h"

// RotTransPers4, between NormalClip's three tail pad words at 0x3AF30 and its own
// two at 0x3AFB4 (both `asm` subsegments in config/slus_006.64.yaml), so this
// file covers 0x3AF3C-0x3AFB4. See psyq/libgte_nclip.

// Hand-written Psy-Q assembly.
INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libgte_nclip_b", RotTransPers4);
