/*
 * long SquareRoot0(long a)
 *
 * Returns the integer square root of a, approximated with the GTE's
 * leading-zero counter and a table. a is expected to be non-negative; 0 returns
 * 0.
 *
 * a is shifted by an even amount so that it falls in 64..255, giving m, and the
 * result is table[m - 64] scaled back by half that shift. The table D_80056A00
 * holds 192 halfwords, sqrt((64 + i) / 64) in 4.12 fixed point.
 *
 * Clobbers $at and $t0-$t5.
 *
 * Assembly in the original: it uses the trapping addi and sub, and one branch
 * target sits in another branch's delay slot.
 */
glabel SquareRoot0
    mtc2    $a0, $30                        # LZCS
    nop
    nop
    mfc2    $v0, $31                        # LZCR: count of leading sign bits, 1..32
    addiu   $at, $zero, 32
    beq     $v0, $at, .LSquareRoot0_zero    # a is 0 (or -1)
     nop
    andi    $t0, $v0, 1                     # not used
    addiu   $t2, $zero, -2
    and     $t2, $v0, $t2                   # t2 = leading-bit count rounded down to even
    addiu   $t1, $zero, 31
    sub     $t1, $t1, $t2
    sra     $t1, $t1, 1                     # t1 = shift that restores the result's scale
    /* t4 = a normalised into 64..255: shift left by t2 - 24, or right by 24 - t2. */
    addi    $t3, $t2, -24
    bltz    $t3, .LSquareRoot0_shiftRight
     nop
    sllv    $t4, $a0, $t3
    b       .LSquareRoot0_lookup
.LSquareRoot0_shiftRight:
     addiu  $t3, $zero, 24                  # also runs as the delay slot of the b above
    sub     $t3, $t3, $t2
    srav    $t4, $a0, $t3
.LSquareRoot0_lookup:
    addi    $t4, $t4, -64
    sll     $t4, $t4, 1                     # halfword index
    lui     $t5, %hi(D_80056A00)
    addu    $t5, $t5, $t4
    lh      $t5, %lo(D_80056A00)($t5)       # sqrt of the mantissa, 4.12
    nop
    sllv    $t5, $t5, $t1
    srl     $v0, $t5, 12                    # drop the fraction bits
    jr      $ra
     nop
.LSquareRoot0_zero:
    jr      $ra
     addiu  $v0, $zero, 0
.size SquareRoot0, . - SquareRoot0
    /* Padding up to the next function. */
    nop
    nop
    nop
