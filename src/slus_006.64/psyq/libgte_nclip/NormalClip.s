/*
 * long NormalClip(long sxy0, long sxy1, long sxy2)
 *
 * Takes three screen points packed as (y << 16 | x) and returns
 *   (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0)
 * computed by the GTE's NCLIP. The sign gives the winding of the triangle and
 * is used for back-face culling.
 *
 * The three points are left in the GTE's screen XY FIFO.
 *
 * Part of Sony's hand-written geometry library.
 */
glabel NormalClip
    mtc2    $a0, $12                        # SXY0
    mtc2    $a2, $14                        # SXY2
    mtc2    $a1, $13                        # SXY1
    nop
    nop
    NCLIP
    mfc2    $v0, $24                        # MAC0
    jr      $ra
     nop
.size NormalClip, . - NormalClip
