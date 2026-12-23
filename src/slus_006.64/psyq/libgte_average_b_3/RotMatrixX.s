/*
 * MATRIX* RotMatrixX(long r, MATRIX* m)
 *
 * Rotates m about the X axis: replaces the 3x3 part of m with Rx * m and
 * returns m. r is in a0, m in a1. The translation vector of m is not touched.
 *
 *     Rx = { { 1, 0, 0 }, { 0, c, -s }, { 0, s, c } }
 *
 * Row 0 of m is unchanged; rows 1 and 2 are recomputed. The two products of
 * each element are combined before the shift.
 *
 * Sine and cosine come from g_SinCosTable: 4096 entries for one turn (an angle
 * of 4096 is 360 degrees), sine in the low halfword and cosine in the high
 * halfword, both scaled so that 4096 is 1.0. A negative angle looks up its
 * magnitude and negates the sine. Each product is scaled back by shifting
 * right by 12.
 *
 * Clobbers $t0-$t9, HI and LO.
 *
 * Assembly in the original: Psy-Q libgte; it multiplies signed values with
 * multu and reads only LO, where the compiler emits mult for signed operands.
 */
glabel RotMatrixX
    /* t0 = cos r, t1 = sin r */
    addu    $t7, $a0, $zero                     # angle
    addu    $v0, $a1, $zero                     # return m
    bgez    $t7, .LRotMatrixX_positive
     andi   $t9, $t7, 0xFFF                     # table index if the angle is positive
    negu    $t7, $t7
    bgez    $t7, .LRotMatrixX_lookupNeg         # both ways reach the next line
     andi   $t7, $t7, 0xFFF
.LRotMatrixX_lookupNeg:
    sll     $t8, $t7, 2
    lui     $t9, %hi(g_SinCosTable)
    addu    $t9, $t9, $t8
    lw      $t9, %lo(g_SinCosTable)($t9)        # cos | sin of |r|
    nop
    sll     $t6, $t9, 16
    sra     $t6, $t6, 16
    negu    $t1, $t6                            # t1 = sin r
    j       .LRotMatrixX_done
     sra    $t0, $t9, 16                        # t0 = cos r
.LRotMatrixX_positive:
    sll     $t8, $t9, 2
    lui     $t9, %hi(g_SinCosTable)
    addu    $t9, $t9, $t8
    lw      $t9, %lo(g_SinCosTable)($t9)
    nop
    sll     $t8, $t9, 16
    sra     $t1, $t8, 16                        # t1 = sin r
    sra     $t0, $t9, 16                        # t0 = cos r

    /* Read both rows before writing: t2-t4 = m[1], t5-t7 = m[2] */
.LRotMatrixX_done:
    lh      $t2, 0x6($a1)
    lh      $t5, 0xC($a1)
    multu   $t0, $t2
    lh      $t3, 0x8($a1)
    lh      $t6, 0xE($a1)
    mflo    $t8
    lh      $t4, 0xA($a1)
    lh      $t7, 0x10($a1)
    multu   $t1, $t5
    nop
    nop

    /* New row 1 = cos*m[1] - sin*m[2] */
    mflo    $t9
    subu    $t9, $t8, $t9
    sra     $t8, $t9, 12
    multu   $t0, $t3
    sh      $t8, 0x6($a1)                       # new m[1][0]
    nop
    mflo    $t8
    nop
    nop
    multu   $t1, $t6
    nop
    nop
    mflo    $t9
    subu    $t9, $t8, $t9
    sra     $t8, $t9, 12
    multu   $t0, $t4
    sh      $t8, 0x8($a1)                       # new m[1][1]
    nop
    mflo    $t8
    nop
    nop
    multu   $t1, $t7
    nop
    nop
    mflo    $t9
    subu    $t9, $t8, $t9
    sra     $t8, $t9, 12
    multu   $t1, $t2
    sh      $t8, 0xA($a1)                       # new m[1][2]

    /* New row 2 = sin*m[1] + cos*m[2] */
    nop
    mflo    $t8
    nop
    nop
    multu   $t0, $t5
    nop
    nop
    mflo    $t9
    addu    $t9, $t8, $t9
    sra     $t8, $t9, 12
    multu   $t1, $t3
    sh      $t8, 0xC($a1)                       # new m[2][0]
    nop
    mflo    $t8
    nop
    nop
    multu   $t0, $t6
    nop
    nop
    mflo    $t9
    addu    $t9, $t8, $t9
    sra     $t8, $t9, 12
    multu   $t1, $t4
    sh      $t8, 0xE($a1)                       # new m[2][1]
    nop
    mflo    $t8
    nop
    nop
    multu   $t0, $t7
    nop
    nop
    mflo    $t9
    addu    $t9, $t8, $t9
    sra     $t8, $t9, 12
    sh      $t8, 0x10($a1)                      # new m[2][2]
    jr      $ra
     nop
.size RotMatrixX, . - RotMatrixX
