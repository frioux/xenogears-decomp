/*
 * VECTOR* ApplyRotMatrix(SVECTOR* v0, VECTOR* v1)
 *
 * Multiplies the vector v0 by the rotation matrix currently in the GTE, shifts
 * the result right by 12 and writes it to v1. The values come from the GTE IR
 * registers, so each is clamped to -0x8000..0x7FFF before being stored as a
 * 32-bit value.
 *
 * The return register is loaded from a2, which is not an argument of this
 * prototype, so the returned pointer is not v1.
 *
 * Assembly in the original: Psy-Q libgte, which drives the GTE (COP2)
 * directly.
 */
glabel ApplyRotMatrix
    lw      $t0, 0x0($a0)
    lw      $t1, 0x4($a0)
    mtc2    $t0, $0                             # VXY0
    mtc2    $t1, $1                             # VZ0
    nop                                         # GTE load delay
    MVMVA   1, 0, 0, 3, 0                       # IR = (RT * V0) >> 12, no translation
    swc2    $9, 0x0($a1)                        # IR1
    swc2    $10, 0x4($a1)                       # IR2
    swc2    $11, 0x8($a1)                       # IR3
    addu    $v0, $a2, $zero                     # a2, not v1: see above
    jr      $ra
     nop
.size ApplyRotMatrix, . - ApplyRotMatrix
