/*
 * long RotAverage4(SVECTOR* v0, SVECTOR* v1, SVECTOR* v2, SVECTOR* v3,
 *                  long* sxy0, long* sxy1, long* sxy2, long* sxy3,
 *                  long* p, long* flag)
 *
 * Perspective-transforms the four corners of a quad with the rotation and
 * translation currently in the GTE. Writes the four screen coordinates to
 * sxy0..sxy3, the depth-cue value of v3 to *p, and the OR of the GTE FLAG
 * registers of the two transforms to *flag. Returns the average of the four
 * screen Z values (OTZ).
 *
 * Arguments five to ten are on the stack at 0x10..0x24($sp).
 *
 * Assembly in the original: Psy-Q libgte, which drives the GTE (COP2)
 * directly.
 */
glabel RotAverage4
    /* v0, v1, v2 into the GTE vertex registers V0, V1, V2 */
    lwc2    $0, 0x0($a0)                        # VXY0
    lwc2    $1, 0x4($a0)                        # VZ0
    lwc2    $2, 0x0($a1)                        # VXY1
    lwc2    $3, 0x4($a1)                        # VZ1
    lwc2    $4, 0x0($a2)                        # VXY2
    lwc2    $5, 0x4($a2)                        # VZ2
    nop                                         # GTE load delay
    RTPT                                        # transform all three

    lw      $t0, 0x10($sp)                      # sxy0
    lw      $t1, 0x14($sp)                      # sxy1
    lw      $t2, 0x18($sp)                      # sxy2
    swc2    $12, 0x0($t0)                       # SXY0
    swc2    $13, 0x0($t1)                       # SXY1
    swc2    $14, 0x0($t2)                       # SXY2
    cfc2    $v1, $31                            # v1 = FLAG of the first three

    /* Fourth vertex on its own */
    lwc2    $0, 0x0($a3)                        # VXY0
    lwc2    $1, 0x4($a3)                        # VZ0
    nop
    RTPS                                        # pushes v3 onto the SXY and SZ FIFOs

    lw      $t0, 0x1C($sp)                      # sxy3
    lw      $t1, 0x20($sp)                      # p
    lw      $t2, 0x24($sp)                      # flag
    swc2    $14, 0x0($t0)                       # SXY2, the newest entry: v3
    cfc2    $t0, $31                            # FLAG of v3
    swc2    $8, 0x0($t1)                        # IR0
    or      $t0, $t0, $v1
    sw      $t0, 0x0($t2)

    AVSZ4                                       # SZ0..SZ3 now hold all four vertices
    mfc2    $v0, $7                             # return OTZ
    jr      $ra
     nop
.size RotAverage4, . - RotAverage4
