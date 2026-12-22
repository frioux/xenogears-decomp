#include "common.h"

// The tail of the unit after CLIPEvbf's two pad words at 0x3C6C8 (an `asm`
// subsegment in config/slus_006.64.yaml), so this file covers 0x3C6D0-0x3C720.
// See psyq/libapi_2.

// Two data words, not code.
INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libapi_2_b", g_LibapiVersionStamp);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libapi_2_b", _96_remove);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libapi_2_b", ReturnFromException);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libapi_2_b", ResetEntryInt);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libapi_2_b", HookEntryInt);
