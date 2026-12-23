/*
 * VectorNormalCore: the normalisation shared by VectorNormal, VectorNormalS,
 * VectorNormalSS and MatrixNormal. It does not follow the o32 convention and
 * has no C prototype.
 *
 * In:  $t0, $t1, $t2 = x, y, z, each fitting in a signed 16 bits.
 * Out: $t0, $t1, $t2 = the unit vector in the same direction, length 4096.
 *      $v0 = x*x + y*y + z*z, which must fit in 31 bits (the adds trap).
 *
 * The length is inverted with the GTE's leading-zero counter and the table
 * D_80056B94 (1 / sqrt((64 + i) / 64), 192 halfwords, 4.12 fixed point). A
 * zero vector comes out as zero.
 *
 * Clobbers $v1, $t3-$t6, $at, IR0-IR3 and MAC1-MAC3. $a0-$a3 and $t7-$t9 are
 * preserved, which callers rely on.
 *
 * Assembly in the original: private register convention, and the trapping add,
 * addi and sub.
 */
glabel VectorNormalCore
    /* s = squared length. */
    mtc2    $t0, $9                         # IR1..IR3 = x, y, z
    mtc2    $t1, $10
    mtc2    $t2, $11
    nop
    SQR     0                               # MAC1..MAC3 = squares
    mfc2    $t3, $25                        # MAC1
    mfc2    $t4, $26                        # MAC2
    mfc2    $t5, $27                        # MAC3
    add     $t3, $t3, $t4
    add     $v0, $t3, $t5                   # v0 = s, also the return value
    mtc2    $v0, $30                        # LZCS
    nop
    nop
    mfc2    $v1, $31                        # LZCR: leading zeros of s
    addiu   $at, $zero, -2
    and     $v1, $v1, $at                   # rounded down to even
    addiu   $t6, $zero, 31
    sub     $t6, $t6, $v1                   # t6 = (31 - v1) >> 1, final right shift
    /* t4 = s normalised into 64..255: shift left by v1 - 24, or right by 24 - v1. */
    addi    $t3, $v1, -24
    bltz    $t3, .LVectorNormalCore_shiftRight
     sra    $t6, $t6, 1
    b       .LVectorNormalCore_lookup
     sllv   $t4, $v0, $t3
.LVectorNormalCore_shiftRight:
    addiu   $t3, $zero, 24
    sub     $t3, $t3, $v1
    srav    $t4, $v0, $t3
.LVectorNormalCore_lookup:
    addi    $t4, $t4, -64
    sll     $t4, $t4, 1                     # halfword index
    lui     $t5, %hi(D_80056B94)
    addu    $t5, $t5, $t4
    lh      $t5, %lo(D_80056B94)($t5)       # inverse root of the mantissa, 4.12
    nop
    /* Scale the vector: (component * t5) >> t6. */
    mtc2    $t5, $8                         # IR0
    mtc2    $t0, $9                         # IR1..IR3 = x, y, z again (SQR overwrote them)
    mtc2    $t1, $10
    mtc2    $t2, $11
    nop
    nop
    GPF     0                               # MAC1..MAC3 = IR0 * IR1..IR3
    mfc2    $t0, $25
    mfc2    $t1, $26
    mfc2    $t2, $27
    srav    $t0, $t0, $t6
    srav    $t1, $t1, $t6
    srav    $t2, $t2, $t6
    jr      $ra
     nop
.size VectorNormalCore, . - VectorNormalCore
