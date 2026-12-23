/*
 * int rcos(int a)
 *
 * Returns the sine of angle a, in 4.12 fixed point (4096 is 1.0). A full turn
 * is 4096; a is taken modulo 4096, so negative angles work. Note that despite
 * its name this function returns the sine, not the cosine.
 *
 * The value comes from g_SinCosTable, 4096 entries of two halfwords, sine then
 * cosine. This function reads the first of each pair.
 *
 * Clobbers $t0 and $at.
 *
 * Assembly in the original: it computes in $t0 and leaves $v0 for the result
 * alone, an ordering compiled code does not produce.
 */
glabel rcos
    andi    $a0, $a0, 0xFFF                 # wrap to one turn
    sll     $t0, $a0, 2                     # offset of the 4-byte entry
    lui     $at, %hi(g_SinCosTable)
    addu    $at, $at, $t0
    lh      $v0, %lo(g_SinCosTable)($at)    # sine
    jr      $ra
     nop
.size rcos, . - rcos
