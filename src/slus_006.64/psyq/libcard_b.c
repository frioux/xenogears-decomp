#include "common.h"

// The card BIOS patch layer, the tail of libcard: Psy-Q assembly that rewrites
// kernel code in RAM.

ASM_SOURCE("src/slus_006.64/psyq/libcard_b", CardAckWaitHook);

ASM_SOURCE("src/slus_006.64/psyq/libcard_b", _patch_card);

ASM_SOURCE("src/slus_006.64/psyq/libcard_b", CardDelayHook);

ASM_SOURCE("src/slus_006.64/psyq/libcard_b", _patch_card2);

// Hand-written delay loop.
ASM_SOURCE("src/slus_006.64/psyq/libcard_b", CardLongDelayLoop);

ASM_SOURCE("src/slus_006.64/psyq/libcard_b", _ExitCard);

// The zero words _ExitCard copies.
ASM_SOURCE("src/slus_006.64/psyq/libcard_b", ExitCardPatch);
