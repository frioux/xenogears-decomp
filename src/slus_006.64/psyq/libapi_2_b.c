#include "common.h"

// The tail of the unit after CLIPEvbf's two pad words at 0x3C6C8 (an `asm`
// subsegment in config/slus_006.64.yaml), so this file covers 0x3C6D0-0x3C720.
// See psyq/libapi_2.

// Two data words, not code.
ASM_SOURCE("src/slus_006.64/psyq/libapi_2_b", g_LibapiVersionStamp);

ASM_SOURCE("src/slus_006.64/psyq/libapi_2_b", _96_remove);

ASM_SOURCE("src/slus_006.64/psyq/libapi_2_b", ReturnFromException);

ASM_SOURCE("src/slus_006.64/psyq/libapi_2_b", ResetEntryInt);

ASM_SOURCE("src/slus_006.64/psyq/libapi_2_b", HookEntryInt);
