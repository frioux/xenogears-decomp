/*
 * long RotTransPers4(SVECTOR *v0, SVECTOR *v1, SVECTOR *v2, SVECTOR *v3,
 *                    long *sxy0, long *sxy1, long *sxy2, long *sxy3,
 *                    long *p, long *flag)
 *
 * Transforms four vertices by the current rotation matrix and translation and
 * projects them: the first three with RTPT, the fourth with RTPS. Writes the
 * screen points to sxy0..sxy3, the fourth vertex's depth-cueing value to p, and
 * the OR of the two GTE FLAG values to flag. Returns the fourth vertex's screen
 * Z divided by 4.
 *
 * The outputs are all on the stack. Clobbers $v1, $t0-$t2.
 *
 * Part of Sony's hand-written geometry library.
 */
glabel RotTransPers4
    lwc2    $0, 0($a0)                      # VXY0, VZ0 = v0
    lwc2    $1, 0x4($a0)
    lwc2    $2, 0($a1)                      # V1 = v1
    lwc2    $3, 0x4($a1)
    lwc2    $4, 0($a2)                      # V2 = v2
    lwc2    $5, 0x4($a2)
    nop
    RTPT                                    # project v0..v2
    lw      $t0, 0x10($sp)                  # t0..t2 = sxy0..sxy2
    lw      $t1, 0x14($sp)
    lw      $t2, 0x18($sp)
    swc2    $12, 0($t0)                     # SXY0
    swc2    $13, 0($t1)                     # SXY1
    swc2    $14, 0($t2)                     # SXY2
    cfc2    $v1, $31                        # FLAG from RTPT
    lwc2    $0, 0($a3)                      # V0 = v3
    lwc2    $1, 0x4($a3)
    nop
    RTPS                                    # project v3
    lw      $t0, 0x1C($sp)                  # t0..t2 = sxy3, p, flag
    lw      $t1, 0x20($sp)
    lw      $t2, 0x24($sp)
    swc2    $14, 0($t0)                     # SXY2 is now the v3 point
    swc2    $8, 0($t1)                      # IR0, the depth-cue value
    cfc2    $t0, $31                        # FLAG from RTPS
    mfc2    $v0, $19                        # SZ3
    or      $t0, $t0, $v1
    sw      $t0, 0($t2)
    jr      $ra
     sra    $v0, $v0, 2                     # return SZ3 / 4
.size RotTransPers4, . - RotTransPers4
