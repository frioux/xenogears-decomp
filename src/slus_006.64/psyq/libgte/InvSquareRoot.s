/*
 * long InvSquareRoot(long a, long *b, long *c)
 *
 * Computes 1 / sqrt(a) as a mantissa and a shift: the value is
 * (*b / 4096) >> *c. *b is the 4.12 fixed-point inverse root of a normalised
 * into 64..255, and *c is the remaining power of two.
 *
 * Returns 1 on success. Returns -1, leaving *b and *c untouched, when the GTE
 * counts 32 leading sign bits (a is 0 or -1). Other negative values are not
 * rejected; a is expected to be positive.
 *
 * The table D_80056B94 holds 192 halfwords, 1 / sqrt((64 + i) / 64) in 4.12
 * fixed point.
 *
 * Clobbers $at and $t0-$t5.
 *
 * Assembly in the original: it uses the trapping addi and sub, and one branch
 * target sits in another branch's delay slot.
 */
glabel InvSquareRoot
    mtc2    $a0, $30                        # LZCS
    nop
    nop
    mfc2    $v0, $31                        # LZCR: count of leading sign bits, 1..32
    addiu   $at, $zero, 32
    beq     $v0, $at, .LInvSquareRoot_fail
     nop
    beqz    $v0, .LInvSquareRoot_fail       # never taken: LZCR is at least 1
     nop
    andi    $t0, $v0, 1                     # not used
    addiu   $t2, $zero, -2
    and     $t2, $v0, $t2                   # t2 = leading-bit count rounded down to even
    addiu   $t1, $zero, 31
    sub     $t1, $t1, $t2
    sra     $t1, $t1, 1                     # t1 = the shift returned in *c
    /* t4 = a normalised into 64..255: shift left by t2 - 24, or right by 24 - t2. */
    addi    $t3, $t2, -24
    bltz    $t3, .LInvSquareRoot_shiftRight
     nop
    sllv    $t4, $a0, $t3
    b       .LInvSquareRoot_lookup
.LInvSquareRoot_shiftRight:
     addiu  $t3, $zero, 24                  # also runs as the delay slot of the b above
    sub     $t3, $t3, $t2
    srav    $t4, $a0, $t3
.LInvSquareRoot_lookup:
    addi    $t4, $t4, -64
    sll     $t4, $t4, 1                     # halfword index
    lui     $t5, %hi(D_80056B94)
    addu    $t5, $t5, $t4
    lh      $t5, %lo(D_80056B94)($t5)       # inverse root of the mantissa, 4.12
    sw      $t1, 0($a2)                     # *c = shift
    sw      $t5, 0($a1)                     # *b = mantissa
    addiu   $v0, $zero, 1
    jr      $ra
     nop
.LInvSquareRoot_fail:
    jr      $ra
     addiu  $v0, $zero, -1
.size InvSquareRoot, . - InvSquareRoot
