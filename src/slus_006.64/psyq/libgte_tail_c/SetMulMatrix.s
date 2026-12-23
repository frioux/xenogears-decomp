/*
 * MATRIX* SetMulMatrix(MATRIX* m0, MATRIX* m1)
 *
 * Loads (m0 * m1) >> 12, the product of the two 3x3 parts, into the GTE
 * rotation matrix. Neither argument is written and translations are not used.
 * Returns m0.
 *
 * Assembly in the original: Psy-Q libgte; it drives the GTE (COP2) directly
 * and builds a mask in $at.
 */
glabel SetMulMatrix
    /* Load the matrix into the GTE rotation matrix (control registers 0..4,
     * two elements per word) */
    lw      $t0, 0x0($a0)
    lw      $t1, 0x4($a0)
    lw      $t2, 0x8($a0)
    lw      $t3, 0xC($a0)
    lw      $t4, 0x10($a0)
    ctc2    $t0, $0                             # R11 | R12
    ctc2    $t1, $1                             # R13 | R21
    ctc2    $t2, $2                             # R22 | R23
    ctc2    $t3, $3                             # R31 | R32
    ctc2    $t4, $4                             # R33

    /* Column 0 of m1 into V0, then IR = (m0 * V0) >> 12 */
    lhu     $t0, 0x0($a1)                       # m1[0][0]
    lw      $t1, 0x4($a1)                       # m1[0][2] | m1[1][0] << 16
    lw      $t2, 0xC($a1)                       # m1[2][0]
    lui     $at, (0xFFFF0000 >> 16)
    and     $t1, $t1, $at                       # keep m1[1][0]
    or      $t0, $t0, $t1
    mtc2    $t0, $0                             # VXY0
    mtc2    $t2, $1                             # VZ0
    nop                                         # GTE load delay
    MVMVA   1, 0, 0, 3, 0                       # sf = 1, RT * V0, no translation

    /* Column 1 of m1; t3..t5 collect column 0 of the product */
    lhu     $t0, 0x2($a1)                       # m1[0][1]
    lw      $t1, 0x8($a1)
    lh      $t2, 0xE($a1)                       # m1[2][1]
    sll     $t1, $t1, 16                        # m1[1][1] << 16
    or      $t0, $t0, $t1
    mfc2    $t3, $9                             # IR1..IR3
    mfc2    $t4, $10
    mfc2    $t5, $11
    mtc2    $t0, $0
    mtc2    $t2, $1
    nop
    MVMVA   1, 0, 0, 3, 0

    /* Column 2 of m1; t6..t8 collect column 1 of the product */
    lhu     $t0, 0x4($a1)                       # m1[0][2]
    lw      $t1, 0x8($a1)
    lw      $t2, 0x10($a1)                      # m1[2][2]
    lui     $at, (0xFFFF0000 >> 16)
    and     $t1, $t1, $at                       # keep m1[1][2]
    or      $t0, $t0, $t1
    mfc2    $t6, $9                             # IR1..IR3
    mfc2    $t7, $10
    mfc2    $t8, $11
    mtc2    $t0, $0
    mtc2    $t2, $1
    nop
    MVMVA   1, 0, 0, 3, 0

    /* Pack the product two elements to a word. rC below is row r, column C */
    andi    $t3, $t3, 0xFFFF
    sll     $t6, $t6, 16
    or      $t6, $t6, $t3                       # 00 | 01
    andi    $t5, $t5, 0xFFFF
    sll     $t8, $t8, 16
    or      $t8, $t8, $t5                       # 20 | 21
    mfc2    $t0, $9                             # IR1..IR3: column 2
    mfc2    $t1, $10
    mfc2    $t2, $11
    andi    $t0, $t0, 0xFFFF
    sll     $t4, $t4, 16
    or      $t0, $t0, $t4                       # 02 | 10
    andi    $t7, $t7, 0xFFFF
    sll     $t1, $t1, 16
    or      $t1, $t1, $t7                       # 11 | 12

    /* The product becomes the GTE rotation matrix */
    ctc2    $t6, $0                             # R11 | R12
    ctc2    $t0, $1                             # R13 | R21
    ctc2    $t1, $2                             # R22 | R23
    ctc2    $t8, $3                             # R31 | R32
    ctc2    $t2, $4                             # R33 (t2 still holds IR3)
    addu    $v0, $a0, $zero                     # return m0
    jr      $ra
     nop
.size SetMulMatrix, . - SetMulMatrix
