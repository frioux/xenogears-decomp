/*
 * MATRIX* RotMatrixYXZ(SVECTOR* r, MATRIX* m)
 *
 * Sets the 3x3 part of m to the rotation Ry * Rx * Rz, built from the three
 * angles in r, and returns m. The translation vector of m is not touched.
 *
 * Sine and cosine come from g_SinCosTable: 4096 entries for one turn (an angle
 * of 4096 is 360 degrees), sine in the low halfword and cosine in the high
 * halfword, both scaled so that 4096 is 1.0. A negative angle looks up its
 * magnitude and negates the sine. Each product is scaled back by shifting
 * right by 12.
 *
 * With sx, cx the sine and cosine of r->vx, and likewise for y and z:
 *
 *     m[0] = { cy*cz + sx*sy*sz,  sx*sy*cz - cy*sz,  cx*sy }
 *     m[1] = { cx*sz,             cx*cz,             -sx   }
 *     m[2] = { cy*sx*sz - sy*cz,  cy*sx*cz + sy*sz,  cx*cy }
 *
 * Clobbers $t0-$t9, HI and LO.
 *
 * Assembly in the original: Psy-Q libgte; it multiplies signed values with
 * multu and reads only LO, where the compiler emits mult for signed operands.
 */
glabel RotMatrixYXZ
    /* x angle: t3 = sin, t0 = cos, t6 = -sin */
    lh      $t7, 0x0($a0)                       # r->vx
    addu    $v0, $a1, $zero                     # return m
    bgez    $t7, .LRotMatrixYXZ_xPositive
     andi   $t9, $t7, 0xFFF                     # table index if the angle is positive
    negu    $t7, $t7
    bgez    $t7, .LRotMatrixYXZ_xLookupNeg      # taken for any halfword; both ways reach the next line
     andi   $t7, $t7, 0xFFF
.LRotMatrixYXZ_xLookupNeg:
    sll     $t8, $t7, 2
    lui     $t9, %hi(g_SinCosTable)
    addu    $t9, $t9, $t8
    lw      $t9, %lo(g_SinCosTable)($t9)        # cos | sin of |vx|
    nop
    sll     $t6, $t9, 16
    sra     $t6, $t6, 16
    negu    $t3, $t6                            # t3 = sx, t6 = -sx
    j       .LRotMatrixYXZ_xDone
     sra    $t0, $t9, 16                        # t0 = cx
.LRotMatrixYXZ_xPositive:
    sll     $t8, $t9, 2
    lui     $t9, %hi(g_SinCosTable)
    addu    $t9, $t9, $t8
    lw      $t9, %lo(g_SinCosTable)($t9)
    nop
    sll     $t8, $t9, 16
    sra     $t3, $t8, 16                        # t3 = sx
    negu    $t6, $t3                            # t6 = -sx
    sra     $t0, $t9, 16                        # t0 = cx

    /* y angle: t4 = sin, t1 = cos */
.LRotMatrixYXZ_xDone:
    lh      $t7, 0x2($a0)                       # r->vy
    nop
    bgez    $t7, .LRotMatrixYXZ_yPositive
     andi   $t9, $t7, 0xFFF
    negu    $t7, $t7
    bgez    $t7, .LRotMatrixYXZ_yLookupNeg
     andi   $t7, $t7, 0xFFF
.LRotMatrixYXZ_yLookupNeg:
    sll     $t8, $t7, 2
    lui     $t9, %hi(g_SinCosTable)
    addu    $t9, $t9, $t8
    lw      $t9, %lo(g_SinCosTable)($t9)
    nop
    sll     $t8, $t9, 16
    sra     $t8, $t8, 16
    negu    $t4, $t8                            # t4 = sy
    j       .LRotMatrixYXZ_yDone
     sra    $t1, $t9, 16                        # t1 = cy
.LRotMatrixYXZ_yPositive:
    sll     $t8, $t9, 2
    lui     $t9, %hi(g_SinCosTable)
    addu    $t9, $t9, $t8
    lw      $t9, %lo(g_SinCosTable)($t9)
    nop
    sll     $t8, $t9, 16
    sra     $t4, $t8, 16                        # t4 = sy
    sra     $t1, $t9, 16                        # t1 = cy

    /* The elements that need only x and y; the z lookup is interleaved
     * with the multiplies: t5 = sin z, t2 = cos z */
.LRotMatrixYXZ_yDone:
    multu   $t4, $t0
    lh      $t7, 0x4($a0)                       # r->vz, loaded while the multiply runs
    sh      $t6, 0xA($a1)                       # m[1][2] = -sx
    mflo    $t8
    sra     $t6, $t8, 12
    nop
    multu   $t1, $t0
    sh      $t6, 0x4($a1)                       # m[0][2] = cx*sy
    bgez    $t7, .LRotMatrixYXZ_zPositive
     andi   $t9, $t7, 0xFFF
    mflo    $t8
    sra     $t6, $t8, 12
    sh      $t6, 0x10($a1)                      # m[2][2] = cx*cy (negative vz)
    negu    $t7, $t7
    bgez    $t7, .LRotMatrixYXZ_zLookupNeg
     andi   $t7, $t7, 0xFFF
.LRotMatrixYXZ_zLookupNeg:
    sll     $t8, $t7, 2
    lui     $t9, %hi(g_SinCosTable)
    addu    $t9, $t9, $t8
    lw      $t9, %lo(g_SinCosTable)($t9)
    nop
    sll     $t8, $t9, 16
    sra     $t8, $t8, 16
    negu    $t5, $t8                            # t5 = sz
    j       .LRotMatrixYXZ_zDone
     sra    $t2, $t9, 16                        # t2 = cz
.LRotMatrixYXZ_zPositive:
    mflo    $t7
    sra     $t6, $t7, 12
    sh      $t6, 0x10($a1)                      # m[2][2] = cx*cy (positive vz)
    sll     $t8, $t9, 2
    lui     $t9, %hi(g_SinCosTable)
    addu    $t9, $t9, $t8
    lw      $t9, %lo(g_SinCosTable)($t9)
    nop
    sll     $t8, $t9, 16
    sra     $t5, $t8, 16                        # t5 = sz
    sra     $t2, $t9, 16                        # t2 = cz

    /* Remaining elements */
.LRotMatrixYXZ_zDone:
    multu   $t5, $t0
    nop
    nop
    mflo    $t7
    sra     $t6, $t7, 12
    sh      $t6, 0x6($a1)                       # m[1][0] = cx*sz
    multu   $t2, $t0
    nop
    nop
    mflo    $t7
    sra     $t6, $t7, 12
    nop
    multu   $t4, $t3
    sh      $t6, 0x8($a1)                       # m[1][1] = cx*cz
    nop
    mflo    $t7
    sra     $t8, $t7, 12                        # t8 = sx*sy
    nop
    multu   $t8, $t5
    nop
    nop
    mflo    $t7
    sra     $t6, $t7, 12
    nop
    multu   $t1, $t2
    nop
    nop
    mflo    $t7
    sra     $t9, $t7, 12
    addu    $t7, $t9, $t6
    multu   $t1, $t5
    sh      $t7, 0x0($a1)                       # m[0][0] = cy*cz + sx*sy*sz
    nop
    mflo    $t6
    sra     $t9, $t6, 12
    negu    $t7, $t9
    multu   $t8, $t2
    nop
    nop
    mflo    $t6
    sra     $t9, $t6, 12
    addu    $t6, $t7, $t9
    multu   $t1, $t3
    sh      $t6, 0x2($a1)                       # m[0][1] = sx*sy*cz - cy*sz
    nop
    mflo    $t7
    sra     $t8, $t7, 12                        # t8 = cy*sx
    nop
    multu   $t8, $t2
    nop
    nop
    mflo    $t7
    sra     $t6, $t7, 12
    nop
    multu   $t4, $t5
    nop
    nop
    mflo    $t7
    sra     $t9, $t7, 12
    addu    $t7, $t9, $t6
    multu   $t4, $t2
    sh      $t7, 0xE($a1)                       # m[2][1] = cy*sx*cz + sy*sz
    nop
    mflo    $t6
    sra     $t9, $t6, 12
    negu    $t7, $t9
    multu   $t8, $t5
    nop
    nop
    mflo    $t6
    sra     $t9, $t6, 12
    addu    $t6, $t7, $t9
    sh      $t6, 0xC($a1)                       # m[2][0] = cy*sx*sz - sy*cz
    jr      $ra
     nop
.size RotMatrixYXZ, . - RotMatrixYXZ
