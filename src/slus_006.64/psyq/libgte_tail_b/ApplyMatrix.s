/*
 * VECTOR* ApplyMatrix(MATRIX* m, SVECTOR* v0, VECTOR* v1)
 *
 * Multiplies the vector v0 by the 3x3 part of m and writes the result, shifted
 * right by 12, to v1 as three 32-bit values. Returns v1. The translation of m
 * is not used.
 *
 * Leaves m loaded as the GTE rotation matrix, replacing whatever was there.
 *
 * Assembly in the original: Psy-Q libgte, which drives the GTE (COP2)
 * directly.
 */
glabel ApplyMatrix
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
    lwc2    $0, 0x0($a1)                        # V0 = v0: VXY0
    lwc2    $1, 0x4($a1)                        # VZ0
    nop                                         # GTE load delay
    MVMVA   1, 0, 0, 3, 0                       # MAC = (RT * V0) >> 12, no translation
    swc2    $25, 0x0($a2)                       # MAC1
    swc2    $26, 0x4($a2)                       # MAC2
    swc2    $27, 0x8($a2)                       # MAC3
    addu    $v0, $a2, $zero
    jr      $ra
     nop
.size ApplyMatrix, . - ApplyMatrix
