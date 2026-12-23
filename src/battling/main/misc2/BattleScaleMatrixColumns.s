/*
 * void BattleScaleMatrixColumns(MATRIX* pMatrix, SVECTOR* pScale)
 *
 * Multiplies the three columns of pMatrix's 3x3 part by pScale->vx, vy and vz, in
 * place, in 4.12 fixed point (0x1000 is 1); the results saturate to s16. The
 * translation is untouched.
 *
 * Leaves the GTE rotation matrix holding the unscaled pMatrix, and IR1-IR3 and
 * MAC1-MAC3 changed.
 *
 * Each column is scaled by one MVMVA (sf=1, matrix = rotation, vector = IR1-IR3,
 * no translation) with only that column's scale in IR, which makes the result
 * that column of the matrix times the scale.
 *
 * Assembly in the original: the temporaries are $t1-$t6 with $v0/$v1 free, and
 * the GTE moves are interleaved with the stores by hand.
 */
glabel BattleScaleMatrixColumns
    /* Load the matrix into the GTE rotation registers (control 0-4). */
    lw      $t1, 0x0($a0)
    lw      $t2, 0x4($a0)
    ctc2    $t1, $0
    ctc2    $t2, $1
    lw      $t3, 0x8($a0)
    lw      $t4, 0xC($a0)
    lw      $t5, 0x10($a0)
    ctc2    $t3, $2
    ctc2    $t4, $3
    /* IR1-IR3 = (vx, 0, 0). */
    lhu     $t4, 0x0($a1)
    ctc2    $t5, $4
    mtc2    $t4, $9                         # IR1
    mtc2    $zero, $10
    mtc2    $zero, $11
    lhu     $t5, 0x2($a1)
    lhu     $t6, 0x4($a1)
    /* Column 0. */
    MVMVA   1, 0, 3, 3, 0
    mfc2    $t1, $9                         # IR1-IR3 = the scaled column
    mfc2    $t2, $10
    mfc2    $t3, $11
    /* Set up (0, vy, 0) and store column 0 around the next command. */
    mtc2    $zero, $9
    mtc2    $t5, $10
    mtc2    $zero, $11
    sh      $t1, 0x0($a0)
    nop
    /* Column 1. */
    MVMVA   1, 0, 3, 3, 0
    sh      $t2, 0x6($a0)
    sh      $t3, 0xC($a0)
    mfc2    $t1, $9
    mfc2    $t2, $10
    mfc2    $t3, $11
    /* Set up (0, 0, vz). */
    mtc2    $zero, $9
    mtc2    $zero, $10
    mtc2    $t6, $11
    sh      $t1, 0x2($a0)
    sh      $t2, 0x8($a0)
    /* Column 2. */
    MVMVA   1, 0, 3, 3, 0
    sh      $t3, 0xE($a0)
    mfc2    $t1, $9
    mfc2    $t2, $10
    mfc2    $t3, $11
    sh      $t1, 0x4($a0)
    sh      $t2, 0xA($a0)
    jr      $ra
     sh     $t3, 0x10($a0)                  # delay slot: m[2][2]
.size BattleScaleMatrixColumns, . - BattleScaleMatrixColumns
