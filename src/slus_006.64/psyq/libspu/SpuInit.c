#include "common.h"

#include "libspu_internal.h"

extern void _SpuInit(s32 bHot);

void SpuInit(void) {
    _SpuInit(0);
}