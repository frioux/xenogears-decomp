/*
 * long VectorNormalSS(SVECTOR *v0, SVECTOR *v1)
 *
 * Writes to v1 the unit vector (length 4096) in the direction of v0 and returns
 * the squared length of v0, which must fit in 31 bits. v1 may be v0. The pad
 * field is not touched.
 *
 * The second half, from .LVectorNormalSS_normalize, is also the second half of
 * VectorNormalS. The work is done by VectorNormalCore. Clobbers $v1, $a3,
 * $t0-$t6, $at and the GTE's IR and MAC registers.
 *
 * Assembly in the original: it keeps $ra in $a3 across the call.
 */
glabel VectorNormalSS
    lh      $t0, 0($a0)                     # t0..t2 = x, y, z
    lh      $t1, 2($a0)
    lh      $t2, 4($a0)
    nop
    move    $a3, $ra                        # VectorNormalCore leaves $a3 alone
/* Entry from VectorNormalS: t0..t2 loaded, $a3 = its caller's return address. */
.LVectorNormalSS_normalize:
    jal     VectorNormalCore
     nop
    move    $ra, $a3
    sh      $t0, 0($a1)
    sh      $t1, 2($a1)
    jr      $ra
     sh     $t2, 4($a1)
.size VectorNormalSS, . - VectorNormalSS
