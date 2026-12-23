/*
 * VECTOR* ApplyMatrixLV(MATRIX* m, VECTOR* v0, VECTOR* v1)
 *
 * Multiplies the 32-bit vector v0 by the 3x3 part of m, shifts the result right
 * by 12 and writes it to v1. Returns v1. The GTE only multiplies 16-bit
 * values, so each component is split into two parts that are multiplied
 * separately; a component's magnitude must be below 2^30 for the upper part to
 * fit. v0 and v1 may be the same vector.
 *
 * Leaves m loaded as the GTE rotation matrix, replacing whatever was there.
 *
 * Assembly in the original: Psy-Q libgte, which drives the GTE (COP2)
 * directly.
 */
glabel ApplyMatrixLV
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

    /* t0..t2 = v0 */
    lw      $t0, 0x0($a1)
    lw      $t1, 0x4($a1)
    lw      $t2, 0x8($a1)

    /* Split each component x into hi = x >> 15 and lo = x & 0x7FFF, both
     * carrying the sign of x (negative values are split by magnitude), so that
     * each part fits a 16-bit IR register. x: hi in t3, lo in t0 */
    bgez    $t0, .LApplyMatrixLV_xPositive
     sra    $t3, $t0, 15
    negu    $t0, $t0
    sra     $t3, $t0, 15
    andi    $t0, $t0, 0x7FFF
    negu    $t3, $t3
    b       .LApplyMatrixLV_xDone
     negu   $t0, $t0
    sra     $t3, $t0, 15                        # never reached
.LApplyMatrixLV_xPositive:
    andi    $t0, $t0, 0x7FFF

    /* y: hi in t4, lo in t1 */
.LApplyMatrixLV_xDone:
    bgez    $t1, .LApplyMatrixLV_yPositive
     sra    $t4, $t1, 15
    negu    $t1, $t1
    sra     $t4, $t1, 15
    andi    $t1, $t1, 0x7FFF
    negu    $t4, $t4
    b       .LApplyMatrixLV_yDone
     negu   $t1, $t1
    sra     $t4, $t1, 15
.LApplyMatrixLV_yPositive:
    andi    $t1, $t1, 0x7FFF

    /* z: hi in t5, lo in t2 */
.LApplyMatrixLV_yDone:
    bgez    $t2, .LApplyMatrixLV_zPositive
     sra    $t5, $t2, 15
    negu    $t2, $t2
    sra     $t5, $t2, 15
    andi    $t2, $t2, 0x7FFF
    negu    $t5, $t5
    b       .LApplyMatrixLV_zDone
     negu   $t2, $t2
    sra     $t5, $t2, 15
.LApplyMatrixLV_zPositive:
    andi    $t2, $t2, 0x7FFF

    /* Upper parts first: MAC = RT * hi, unshifted */
.LApplyMatrixLV_zDone:
    mtc2    $t3, $9                             # IR1
    mtc2    $t4, $10                            # IR2
    mtc2    $t5, $11                            # IR3
    nop                                         # GTE load delay
    MVMVA   0, 0, 3, 3, 0                       # sf = 0, vector = IR, no translation
    mfc2    $t3, $25                            # MAC1..MAC3
    mfc2    $t4, $26
    mfc2    $t5, $27

    /* Then the lower parts: MAC = (RT * lo) >> 12 */
    mtc2    $t0, $9                             # IR1
    mtc2    $t1, $10                            # IR2
    mtc2    $t2, $11                            # IR3
    nop
    MVMVA   1, 0, 3, 3, 0                       # sf = 1

    /* Scale the upper products while the GTE works. hi counts units of 0x8000
     * and the result is shifted by 12, which leaves a factor of 8 */
    bgez    $t3, .LApplyMatrixLV_scaleXPositive
     nop
    negu    $t3, $t3
    sll     $t3, $t3, 3
    b       .LApplyMatrixLV_scaleXDone
     negu   $t3, $t3
.LApplyMatrixLV_scaleXPositive:
    sll     $t3, $t3, 3
.LApplyMatrixLV_scaleXDone:
    bgez    $t4, .LApplyMatrixLV_scaleYPositive
     nop
    negu    $t4, $t4
    sll     $t4, $t4, 3
    b       .LApplyMatrixLV_scaleYDone
     negu   $t4, $t4
.LApplyMatrixLV_scaleYPositive:
    sll     $t4, $t4, 3
.LApplyMatrixLV_scaleYDone:
    bgez    $t5, .LApplyMatrixLV_scaleZPositive
     nop
    negu    $t5, $t5
    sll     $t5, $t5, 3
    b       .LApplyMatrixLV_scaleZDone
     negu   $t5, $t5
.LApplyMatrixLV_scaleZPositive:
    sll     $t5, $t5, 3

    /* Add the two halves and store */
.LApplyMatrixLV_scaleZDone:
    mfc2    $t0, $25                            # MAC1..MAC3 of the lower parts
    mfc2    $t1, $26
    mfc2    $t2, $27
    addu    $t0, $t0, $t3
    addu    $t1, $t1, $t4
    addu    $t2, $t2, $t5
    sw      $t0, 0x0($a2)
    sw      $t1, 0x4($a2)
    sw      $t2, 0x8($a2)
    jr      $ra
     addu   $v0, $a2, $zero
.size ApplyMatrixLV, . - ApplyMatrixLV
