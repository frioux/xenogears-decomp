/*
 * long VectorNormal(VECTOR *v0, VECTOR *v1)
 *
 * Writes to v1 the unit vector (length 4096) in the direction of v0, and
 * returns the squared length of v0. The components of v0 must fit in 16 bits
 * and their sum of squares in 31 bits. v1 may be v0. The pad fields are not
 * touched.
 *
 * The work is done by VectorNormalCore. Clobbers $v1, $a3, $t0-$t6, $at and
 * the GTE's IR and MAC registers.
 *
 * Assembly in the original: it keeps $ra in $a3 across the call.
 */
glabel VectorNormal
    lw      $t0, 0($a0)                     # t0..t2 = x, y, z
    lw      $t1, 4($a0)
    lw      $t2, 8($a0)
    move    $a3, $ra                        # VectorNormalCore leaves $a3 alone
    jal     VectorNormalCore
     nop
    move    $ra, $a3
    sw      $t0, 0($a1)
    sw      $t1, 4($a1)
    jr      $ra
     sw     $t2, 8($a1)
.size VectorNormal, . - VectorNormal
