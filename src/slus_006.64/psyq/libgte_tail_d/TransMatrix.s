/*
 * MATRIX* TransMatrix(MATRIX* m, VECTOR* v)
 *
 * Sets the translation vector of m to v (m->t[0..2] = v->vx, vy, vz) and
 * returns m. The 3x3 part is not touched.
 *
 * Assembly in the original: Psy-Q libgte; scratch registers start at $t0, which
 * is not the compiler's order.
 */
glabel TransMatrix
    lw      $t0, 0x0($a1)
    lw      $t1, 0x4($a1)
    lw      $t2, 0x8($a1)
    sw      $t0, 0x14($a0)
    sw      $t1, 0x18($a0)
    sw      $t2, 0x1C($a0)
    addu    $v0, $a0, $zero                     # return m
    jr      $ra
     nop
.size TransMatrix, . - TransMatrix
    /* padding to the next 16-byte boundary */
    nop
    nop
    nop
