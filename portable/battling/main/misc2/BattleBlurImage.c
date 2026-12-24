// Portable BattleBlurImage: box blurs a 15-bit image of 320-pixel rows in place. Each
// pixel from pPixels up to pEnd - 2 becomes, per 5-bit channel, the average (rounded
// down) of itself, its right neighbour and the two below those; bit 15 is cleared. The row
// at and after pEnd is read, and pEnd must be at least pPixels + 2. The assembly used the
// GTE's colour registers for the unpacking; this version leaves the GTE alone.
//
// Verified by portable/test/run.py against the retail routine: 1 to 700 pixels of random
// colours.
#include "common.h"

#define BLUR_ROW_PIXELS 320

typedef struct {
    int r, g, b;
} BlurColumn;

// The sum of a pixel and the one below it.
static BlurColumn BlurReadColumn(const u16* pPixel) {
    u16 top = pPixel[0];
    u16 bottom = pPixel[BLUR_ROW_PIXELS];
    BlurColumn column;

    column.r = (top & 0x1F) + (bottom & 0x1F);
    column.g = ((top >> 5) & 0x1F) + ((bottom >> 5) & 0x1F);
    column.b = ((top >> 10) & 0x1F) + ((bottom >> 10) & 0x1F);
    return column;
}

void BattleBlurImage(u16* pPixels, u16* pEnd) {
    BlurColumn left = BlurReadColumn(pPixels);
    BlurColumn right;
    u16* pPixel;

    for (pPixel = pPixels; pPixel + 1 != pEnd; pPixel++) {
        right = BlurReadColumn(pPixel + 1);
        *pPixel = (left.r + right.r) >> 2 | ((left.g + right.g) >> 2) << 5 | ((left.b + right.b) >> 2) << 10;
        left = right;
    }
}
