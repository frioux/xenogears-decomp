// Portable GfxFadePalette: scales count 15-bit colours by level / 32, keeping the
// semi-transparency bit. A non-zero colour never becomes 0, which the GPU would draw as
// transparent: it gets red 1. level above 32 is 32. Negative levels are not checked, and
// this version matches the retail routine (which did the scaling on the GTE) down to -32.
// The source and destination may be the same. The GTE's registers are not changed, which
// the assembly did; nothing reads them.
//
// Verified by portable/test/run.py against the retail routine: levels -32 to 200, counts
// 0 to 64, colours biased towards black and the channel limits, in place and not.
#include "common.h"
#include "system/graphics.h"

#define PALETTE_LEVEL_MAX 32
#define COLOR_RED 0x001F
#define COLOR_GREEN 0x03E0
#define COLOR_BLUE 0x7C00
#define COLOR_SEMI_TRANSPARENT 0x8000

// One channel, scaled where it lies in the colour.
static int ScaleChannel(int color, int mask, int level) {
    return (((color & mask) * level) >> 5) & mask;
}

void GfxFadePalette(s32 count, s32 level, u16* pDst, u16* pSrc) {
    int color;
    int faded;

    if (level > PALETTE_LEVEL_MAX) {
        level = PALETTE_LEVEL_MAX;
    }
    while (count-- != 0) {
        color = *pSrc++;
        faded = ScaleChannel(color, COLOR_RED, level) | ScaleChannel(color, COLOR_GREEN, level) |
                ScaleChannel(color, COLOR_BLUE, level);
        if (color != 0 && faded == 0) {
            faded = 1;
        }
        *pDst++ = (color & COLOR_SEMI_TRANSPARENT) | faded;
    }
}
