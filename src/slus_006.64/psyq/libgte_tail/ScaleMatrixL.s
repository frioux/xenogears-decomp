/*
 * MATRIX* ScaleMatrixL(MATRIX* m, VECTOR* v)
 *
 * Scales the rows of the 3x3 part of m in place by v (4096 = 1.0):
 * m[i][j] = (m[i][j] * v[i]) >> 12. Returns m. The translation of m is not
 * touched. Results are cut to 16 bits without clamping.
 *
 * Clobbers $t0-$t5, HI and LO.
 *
 * Assembly in the original: Psy-Q libgte; it multiplies signed values with
 * multu and reads only LO, where the compiler emits mult for signed operands.
 */
glabel ScaleMatrixL
    /* Words of m hold two elements: t1 takes the low one, t2 the high one,
     * each is multiplied, shifted right by 12 and repacked. rC below is row r,
     * column C */
    lw      $t0, 0x0($a0)
    lw      $t3, 0x0($a1)                       # v->vx
    andi    $t1, $t0, 0xFFFF
    sll     $t1, $t1, 16
    sra     $t1, $t1, 16
    multu   $t1, $t3                            # 00 * v->vx
    sra     $t2, $t0, 16
    lw      $t4, 0x4($a1)                       # v->vy
    lw      $t5, 0x8($a1)                       # v->vz
    lw      $t0, 0x4($a0)
    addu    $v0, $a0, $zero                     # return m
    mflo    $t1
    sra     $t1, $t1, 12
    andi    $t1, $t1, 0xFFFF
    multu   $t2, $t3                            # 01 * v->vx
    mflo    $t2
    sra     $t2, $t2, 12
    sll     $t2, $t2, 16
    or      $t1, $t1, $t2
    sw      $t1, 0x0($a0)                       # 00 | 01
    andi    $t1, $t0, 0xFFFF
    sll     $t1, $t1, 16
    sra     $t1, $t1, 16
    multu   $t1, $t3                            # 02 * v->vx
    sra     $t2, $t0, 16
    lw      $t0, 0x8($a0)
    mflo    $t1
    sra     $t1, $t1, 12
    andi    $t1, $t1, 0xFFFF
    multu   $t2, $t4                            # 10 * v->vy
    mflo    $t2
    sra     $t2, $t2, 12
    sll     $t2, $t2, 16
    or      $t1, $t1, $t2
    sw      $t1, 0x4($a0)                       # 02 | 10
    andi    $t1, $t0, 0xFFFF
    sll     $t1, $t1, 16
    sra     $t1, $t1, 16
    multu   $t1, $t4                            # 11 * v->vy
    sra     $t2, $t0, 16
    lw      $t0, 0xC($a0)
    mflo    $t1
    sra     $t1, $t1, 12
    andi    $t1, $t1, 0xFFFF
    multu   $t2, $t4                            # 12 * v->vy
    mflo    $t2
    sra     $t2, $t2, 12
    sll     $t2, $t2, 16
    or      $t1, $t1, $t2
    sw      $t1, 0x8($a0)                       # 11 | 12
    andi    $t1, $t0, 0xFFFF
    sll     $t1, $t1, 16
    sra     $t1, $t1, 16
    multu   $t1, $t5                            # 20 * v->vz
    sra     $t2, $t0, 16
    lw      $t0, 0x10($a0)
    mflo    $t1
    sra     $t1, $t1, 12
    andi    $t1, $t1, 0xFFFF
    multu   $t2, $t5                            # 21 * v->vz
    mflo    $t2
    sra     $t2, $t2, 12
    sll     $t2, $t2, 16
    or      $t1, $t1, $t2
    sw      $t1, 0xC($a0)                       # 20 | 21
    andi    $t1, $t0, 0xFFFF
    sll     $t1, $t1, 16
    sra     $t1, $t1, 16
    multu   $t1, $t5                            # 22 * v->vz
    mflo    $t1
    sra     $t1, $t1, 12
    jr      $ra
     sw     $t1, 0x10($a0)                      # 22, written as a whole word
.size ScaleMatrixL, . - ScaleMatrixL
