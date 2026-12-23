/*
 * long VectorNormalS(VECTOR *v0, SVECTOR *v1)
 *
 * VectorNormal with a 16-bit output: writes to v1 the unit vector (length
 * 4096) in the direction of v0 and returns the squared length of v0. The
 * components of v0 must fit in 16 bits and their sum of squares in 31 bits.
 *
 * Loads the input and then branches into VectorNormalSS, which normalises,
 * stores and returns to this function's caller. Clobbers the same registers as
 * VectorNormal.
 *
 * Assembly in the original: it jumps into the middle of another function.
 */
glabel VectorNormalS
    lw      $t0, 0($a0)                     # t0..t2 = x, y, z
    lw      $t1, 4($a0)
    lw      $t2, 8($a0)
    b       .LVectorNormalSS_normalize
     move   $a3, $ra                        # as VectorNormalSS does before this point
.size VectorNormalS, . - VectorNormalS
