// Portable GfxBlendPalette: blends count 15-bit colours from pSrc (level 0) towards pSrc2
// (level 32) into pDst. level above 32 is 32; negative ones are not checked and match the
// retail routine (which used the GTE) down to -32. Each channel is computed where it lies
// in the colour and the sum is not masked, so a channel that decreases carries into the
// bit above its field, as in retail. The GTE's registers are not changed, which the
// assembly did; nothing reads them.
//
// Verified by portable/test/run.py against the retail routine: levels -32 to 200, counts
// 0 to 64, random colours, pDst distinct from or equal to a source.
#include "common.h"
#include "system/graphics.h"

#define PALETTE_LEVEL_MAX 32
#define COLOR_RED 0x001F
#define COLOR_GREEN 0x03E0
#define COLOR_BLUE 0x7C00

static int BlendChannel(int from, int to, int mask, int level) {
    int difference = (to & mask) - (from & mask);

    return (from & mask) + (((difference * level) >> 5) & mask);
}

void GfxBlendPalette(s32 count, s32 level, u16* pDst, u16* pSrc, u16* pSrc2) {
    int from;
    int to;

    if (level > PALETTE_LEVEL_MAX) {
        level = PALETTE_LEVEL_MAX;
    }
    while (count-- != 0) {
        to = *pSrc2++;
        from = *pSrc++;
        *pDst++ = BlendChannel(from, to, COLOR_RED, level) | BlendChannel(from, to, COLOR_GREEN, level) |
                  BlendChannel(from, to, COLOR_BLUE, level);
    }
}
