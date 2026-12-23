/*
 * void MatrixNormal(MATRIX *m, MATRIX *n)
 *
 * Re-orthonormalises the 3x3 part of m into n (Gram-Schmidt on its first two
 * rows, a and b):
 *   n row 2 = normalise(a x b)
 *   n row 1 = normalise(b)
 *   n row 0 = normalise(b x (a x b)), the part of a perpendicular to b
 * m's third row is not read, and the translation vector is not copied. n may be
 * m.
 *
 * The cross products use the GTE's OP instruction, which takes one operand from
 * the diagonal of the rotation matrix. Those three control registers are saved
 * and restored, so the rotation matrix is unchanged on return. Clobbers $v0,
 * $v1, $a2, $a3, $t0-$t9, $at and the GTE's V0, V1, IR and MAC registers.
 *
 * Assembly in the original: it keeps $ra in $a3 and calls VectorNormalCore
 * with its private register convention.
 */
glabel MatrixNormal
    lh      $t0, 0($a0)                     # t0..t2 = row a
    lh      $t1, 2($a0)
    lh      $t2, 4($a0)
    lh      $t3, 6($a0)                     # t3..t5 = row b
    lh      $t4, 8($a0)
    lh      $t5, 0xA($a0)
    cfc2    $v0, $0                         # save the diagonal: R11R12, R22R23, R33
    cfc2    $v1, $2
    cfc2    $a2, $4
    /* t7..t9 = c = a x b. OP computes (diagonal) x (IR1, IR2, IR3) >> 12. */
    ctc2    $t0, $0                         # diagonal = a
    ctc2    $t1, $2
    ctc2    $t2, $4
    mtc2    $t5, $11                        # IR = b
    mtc2    $t3, $9
    mtc2    $t4, $10
    nop
    OP      1
    mfc2    $t7, $25                        # MAC1..MAC3
    mfc2    $t8, $26
    mfc2    $t9, $27
    /* t0..t2 = b x c. IR still holds c from the first OP. */
    ctc2    $t3, $0                         # diagonal = b
    ctc2    $t4, $2
    ctc2    $t5, $4
    nop
    OP      1
    mtc2    $t3, $0                         # park b in VXY0, VZ0, VXY1
    mtc2    $t4, $1
    mtc2    $t5, $2
    mfc2    $t0, $25
    mfc2    $t1, $26
    mfc2    $t2, $27
    ctc2    $v0, $0                         # restore the rotation matrix
    ctc2    $v1, $2
    ctc2    $a2, $4
    move    $a3, $ra
    /* Normalise the three rows. */
    jal     VectorNormalCore
     nop
    sh      $t0, 0($a1)                     # n row 0
    sh      $t1, 2($a1)
    sh      $t2, 4($a1)
    mfc2    $t0, $0                         # b back from the vertex registers
    mfc2    $t1, $1
    mfc2    $t2, $2
    jal     VectorNormalCore
     nop
    sh      $t0, 6($a1)                     # n row 1
    sh      $t1, 8($a1)
    sh      $t2, 0xA($a1)
    move    $t0, $t7                        # c
    move    $t1, $t8
    jal     VectorNormalCore
     move   $t2, $t9
    move    $ra, $a3
    sh      $t0, 0xC($a1)                   # n row 2
    sh      $t1, 0xE($a1)
    jr      $ra
     sh     $t2, 0x10($a1)
.size MatrixNormal, . - MatrixNormal
