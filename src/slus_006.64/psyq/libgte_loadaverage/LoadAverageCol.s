/*
 * void LoadAverageCol(u_char *v0, u_char *v1, long p0, long p1, u_char *v2)
 *
 * Weighted sum of three bytes: for i = 0..2,
 *   v2[i] = (v0[i] * p0 + v1[i] * p1) >> 12
 * p0 and p1 are 4.12 fixed-point weights and must fit in 16 bits. The result is
 * truncated to a byte, not clamped. v2 is passed on the stack. $v0 ends up
 * holding GTE data register 31, which is not a result.
 *
 * Clobbers $t0, $t1, $t2, $t3, $t5 and the GTE's IR and MAC registers.
 *
 * Assembly in the original: the constant shift count is put in $t3 and applied
 * with srav, where compiled code shifts by an immediate.
 */
glabel LoadAverageCol
    lbu     $t0, 0($a0)
    lbu     $t1, 0x1($a0)
    lbu     $t2, 0x2($a0)
    mtc2    $a2, $8                         # IR0 = p0
    mtc2    $t0, $9                         # IR1, IR2, IR3 = v0's bytes
    mtc2    $t1, $10
    mtc2    $t2, $11
    nop
    GPF     0                               # MAC = IR0 * IR
    lbu     $t0, 0($a1)
    lbu     $t1, 0x1($a1)
    lbu     $t2, 0x2($a1)
    mfc2    $v0, $31                        # data register 31 (LZCR), not the FLAG control register
    mtc2    $a3, $8                         # IR0 = p1
    mtc2    $t0, $9
    mtc2    $t1, $10
    mtc2    $t2, $11
    addiu   $t3, $zero, 0xC                 # fraction bits to drop
    GPL     0                               # MAC += IR0 * IR
    lw      $t5, 0x10($sp)                  # t5 = v2 (fifth argument)
    mfc2    $t0, $25                        # MAC1, MAC2, MAC3
    mfc2    $t1, $26
    mfc2    $t2, $27
    srav    $t0, $t0, $t3
    srav    $t1, $t1, $t3
    srav    $t2, $t2, $t3
    sb      $t0, 0($t5)
    sb      $t1, 0x1($t5)
    sb      $t2, 0x2($t5)
    jr      $ra
     nop
.size LoadAverageCol, . - LoadAverageCol
