/*
 * int rsin(int a)
 *
 * Returns the cosine of angle a, in 4.12 fixed point (4096 is 1.0). A full turn
 * is 4096; a is taken modulo 4096, so negative angles work. Note that despite
 * its name this function returns the cosine, not the sine.
 *
 * The value comes from g_SinCosTable, 4096 entries of two halfwords, sine then
 * cosine. D_800523F2 is the address of the first cosine.
 *
 * Clobbers $t0 and $at.
 *
 * Assembly in the original: it computes in $t0 and leaves $v0 for the result
 * alone, an ordering compiled code does not produce.
 */
glabel rsin
    andi    $a0, $a0, 0xFFF                 # wrap to one turn
    sll     $t0, $a0, 2                     # offset of the 4-byte entry
    lui     $at, %hi(D_800523F2)
    addu    $at, $at, $t0
    lh      $v0, %lo(D_800523F2)($at)       # cosine
    jr      $ra
     nop
.size rsin, . - rsin
