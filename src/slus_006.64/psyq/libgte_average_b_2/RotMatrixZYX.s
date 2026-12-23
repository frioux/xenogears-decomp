/*
 * MATRIX* RotMatrixZYX(SVECTOR* r, MATRIX* m)
 *
 * Sets the 3x3 part of m to the rotation Rz * Ry * Rx, built from the three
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
 *     m[0] = { cy*cz,  sx*sy*cz - cx*sz,  cx*sy*cz + sx*sz }
 *     m[1] = { cy*sz,  sx*sy*sz + cx*cz,  cx*sy*sz - sx*cz }
 *     m[2] = { -sy,    sx*cy,             cx*cy            }
 *
 * Clobbers $t0-$t9, HI and LO.
 *
 * Assembly in the original: Psy-Q libgte; it multiplies signed values with
 * multu and reads only LO, where the compiler emits mult for signed operands.
 */
glabel RotMatrixZYX
    /* x angle: t3 = sin, t0 = cos */
    lh      $t7, 0x0($a0)                       # r->vx
    addu    $v0, $a1, $zero                     # return m
    bgez    $t7, .LRotMatrixZYX_xPositive
     andi   $t9, $t7, 0xFFF                     # table index if the angle is positive
    negu    $t7, $t7
    bgez    $t7, .LRotMatrixZYX_xLookupNeg      # taken for any halfword; both ways reach the next line
     andi   $t7, $t7, 0xFFF
.LRotMatrixZYX_xLookupNeg:
    sll     $t8, $t7, 2
    lui     $t9, %hi(g_SinCosTable)
    addu    $t9, $t9, $t8
    lw      $t9, %lo(g_SinCosTable)($t9)        # cos | sin of |vx|
    nop
    sll     $t6, $t9, 16
    sra     $t6, $t6, 16
    negu    $t3, $t6                            # t3 = sx
    j       .LRotMatrixZYX_xDone
     sra    $t0, $t9, 16                        # t0 = cx
.LRotMatrixZYX_xPositive:
    sll     $t8, $t9, 2
    lui     $t9, %hi(g_SinCosTable)
    addu    $t9, $t9, $t8
    lw      $t9, %lo(g_SinCosTable)($t9)
    nop
    sll     $t8, $t9, 16
    sra     $t3, $t8, 16                        # t3 = sx
    sra     $t0, $t9, 16                        # t0 = cx

    /* y angle: t4 = sin, t1 = cos, t6 = -sin */
.LRotMatrixZYX_xDone:
    lh      $t7, 0x2($a0)                       # r->vy
    nop
    bgez    $t7, .LRotMatrixZYX_yPositive
     andi   $t9, $t7, 0xFFF
    negu    $t7, $t7
    bgez    $t7, .LRotMatrixZYX_yLookupNeg
     andi   $t7, $t7, 0xFFF
.LRotMatrixZYX_yLookupNeg:
    sll     $t8, $t7, 2
    lui     $t9, %hi(g_SinCosTable)
    addu    $t9, $t9, $t8
    lw      $t9, %lo(g_SinCosTable)($t9)
    nop
    sll     $t6, $t9, 16
    sra     $t6, $t6, 16
    negu    $t4, $t6                            # t4 = sy, t6 = -sy
    j       .LRotMatrixZYX_yDone
     sra    $t1, $t9, 16                        # t1 = cy
.LRotMatrixZYX_yPositive:
    sll     $t8, $t9, 2
    lui     $t9, %hi(g_SinCosTable)
    addu    $t9, $t9, $t8
    lw      $t9, %lo(g_SinCosTable)($t9)
    nop
    sll     $t6, $t9, 16
    sra     $t4, $t6, 16                        # t4 = sy
    negu    $t6, $t4                            # t6 = -sy
    sra     $t1, $t9, 16                        # t1 = cy

    /* The elements that need only x and y; the z lookup is interleaved
     * with the multiplies: t5 = sin z, t2 = cos z */
.LRotMatrixZYX_yDone:
    multu   $t3, $t1
    lh      $t7, 0x4($a0)                       # r->vz, loaded while the multiply runs
    sh      $t6, 0xC($a1)                       # m[2][0] = -sy
    mflo    $t8
    sra     $t6, $t8, 12
    nop
    multu   $t0, $t1
    sh      $t6, 0xE($a1)                       # m[2][1] = sx*cy
    bgez    $t7, .LRotMatrixZYX_zPositive
     andi   $t9, $t7, 0xFFF
    mflo    $t8
    sra     $t6, $t8, 12
    sh      $t6, 0x10($a1)                      # m[2][2] = cx*cy (negative vz)
    negu    $t7, $t7
    bgez    $t7, .LRotMatrixZYX_zLookupNeg
     andi   $t7, $t7, 0xFFF
.LRotMatrixZYX_zLookupNeg:
    sll     $t8, $t7, 2
    lui     $t9, %hi(g_SinCosTable)
    addu    $t9, $t9, $t8
    lw      $t9, %lo(g_SinCosTable)($t9)
    nop
    sll     $t8, $t9, 16
    sra     $t8, $t8, 16
    negu    $t5, $t8                            # t5 = sz
    j       .LRotMatrixZYX_zDone
     sra    $t2, $t9, 16                        # t2 = cz
.LRotMatrixZYX_zPositive:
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
.LRotMatrixZYX_zDone:
    multu   $t1, $t2
    nop
    nop
    mflo    $t7
    sra     $t6, $t7, 12
    sh      $t6, 0x0($a1)                       # m[0][0] = cy*cz
    multu   $t5, $t1
    nop
    nop
    mflo    $t7
    sra     $t6, $t7, 12
    nop
    multu   $t3, $t4
    sh      $t6, 0x6($a1)                       # m[1][0] = cy*sz
    nop
    mflo    $t7
    sra     $t8, $t7, 12                        # t8 = sx*sy
    nop
    multu   $t8, $t2
    nop
    nop
    mflo    $t7
    sra     $t6, $t7, 12
    nop
    multu   $t5, $t0
    nop
    nop
    mflo    $t7
    sra     $t9, $t7, 12
    subu    $t7, $t6, $t9
    multu   $t0, $t2
    sh      $t7, 0x2($a1)                       # m[0][1] = sx*sy*cz - cx*sz
    nop
    mflo    $t6
    sra     $t7, $t6, 12
    nop
    multu   $t8, $t5
    nop
    nop
    mflo    $t6
    sra     $t9, $t6, 12
    addu    $t6, $t9, $t7
    multu   $t4, $t0
    sh      $t6, 0x8($a1)                       # m[1][1] = sx*sy*sz + cx*cz
    nop
    mflo    $t7
    sra     $t8, $t7, 12                        # t8 = cx*sy
    nop
    multu   $t8, $t2
    nop
    nop
    mflo    $t7
    sra     $t6, $t7, 12
    nop
    multu   $t3, $t5
    nop
    nop
    mflo    $t7
    sra     $t9, $t7, 12
    addu    $t7, $t6, $t9
    multu   $t3, $t2
    sh      $t7, 0x4($a1)                       # m[0][2] = cx*sy*cz + sx*sz
    nop
    mflo    $t6
    sra     $t7, $t6, 12
    nop
    multu   $t8, $t5
    nop
    nop
    mflo    $t6
    sra     $t9, $t6, 12
    subu    $t6, $t9, $t7
    sh      $t6, 0xA($a1)                       # m[1][2] = cx*sy*sz - sx*cz
    jr      $ra
     nop
.size RotMatrixZYX, . - RotMatrixZYX
