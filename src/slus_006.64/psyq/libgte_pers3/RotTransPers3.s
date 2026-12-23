/*
 * long RotTransPers3(SVECTOR *v0, SVECTOR *v1, SVECTOR *v2,
 *                    long *sxy0, long *sxy1, long *sxy2, long *p, long *flag)
 *
 * Transforms three vertices by the current rotation matrix and translation and
 * projects them (RTPT). Writes the three screen points to sxy0..sxy2, the
 * depth-cueing value of the third vertex to p and the GTE FLAG register to
 * flag. Returns the third vertex's screen Z divided by 4.
 *
 * sxy0 is in $a3; the other outputs are on the stack. Clobbers $v1, $t0-$t3.
 *
 * Part of Sony's hand-written geometry library.
 */
glabel RotTransPers3
    lwc2    $0, 0($a0)                      # VXY0, VZ0 = v0
    lwc2    $1, 0x4($a0)
    lwc2    $2, 0($a1)                      # V1 = v1
    lwc2    $3, 0x4($a1)
    lwc2    $4, 0($a2)                      # V2 = v2
    lwc2    $5, 0x4($a2)
    nop
    RTPT                                    # rotate, translate, project V0..V2
    lw      $t0, 0x10($sp)                  # t0..t3 = sxy1, sxy2, p, flag
    lw      $t1, 0x14($sp)
    lw      $t2, 0x18($sp)
    lw      $t3, 0x1C($sp)
    swc2    $12, 0($a3)                     # SXY0
    swc2    $13, 0($t0)                     # SXY1
    swc2    $14, 0($t1)                     # SXY2
    swc2    $8, 0($t2)                      # IR0, the depth-cue value
    cfc2    $v1, $31                        # FLAG
    mfc2    $v0, $19                        # SZ3
    sw      $v1, 0($t3)
    jr      $ra
     sra    $v0, $v0, 2                     # return SZ3 / 4
.size RotTransPers3, . - RotTransPers3
