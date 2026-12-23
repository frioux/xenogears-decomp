/*
 * MATRIX *RotMatrix(SVECTOR *r, MATRIX *m)
 *
 * Builds in m the rotation matrix for the angles r->vx, vy, vz (4096 per turn)
 * and returns m. The result is Rx * Ry * Rz, in 4.12 fixed point:
 *
 *   |  cy*cz               -cy*sz                sy     |
 *   |  cx*sz + sx*sy*cz     cx*cz - sx*sy*sz    -sx*cy  |
 *   |  sx*sz - cx*sy*cz     sx*cz + cx*sy*sz     cx*cy  |
 *
 * Only the nine rotation elements are written; the translation is left alone. r
 * must be word aligned. Sines and cosines come from g_SinCosTable (4096 entries
 * of two halfwords, sine then cosine). The GTE is not used.
 *
 * Clobbers $at and $t0-$t9.
 *
 * Assembly in the original: it uses the trapping add, sub and neg.
 */
glabel RotMatrix
    /* Unpack the three angles, each modulo 4096. */
    lw      $t1, 0($a0)                     # t1 = vy:vx
    lh      $t3, 0x4($a0)                   # t3 = vz
    srl     $t2, $t1, 16                    # t2 = vy
    andi    $t1, $t1, 0xFFF
    andi    $t2, $t2, 0xFFF
    /* Look up sine and cosine of each angle. A table word is cos << 16 | sin. */
    sll     $t0, $t2, 2
    lui     $at, %hi(g_SinCosTable)
    addu    $at, $at, $t0
    lw      $t5, %lo(g_SinCosTable)($at)    # t5 = table word for y
    andi    $t3, $t3, 0xFFF
    sll     $t8, $t5, 16                    # t8 = sin y << 16
    sll     $t0, $t3, 2
    lui     $at, %hi(g_SinCosTable)
    addu    $at, $at, $t0
    lw      $t6, %lo(g_SinCosTable)($at)    # t6 = table word for z
    sra     $t5, $t5, 16                    # t5 = cos y
    sll     $t9, $t6, 16                    # split the z entry:
    sra     $t9, $t9, 16                    # t9 = sin z
    sra     $t6, $t6, 16                    # t6 = cos z
    /*
     * Build the matrix. cx, sx etc. are the cosine and sine of each angle, and
     * each product is shifted right by 12. The code computing one element is
     * interleaved with the next, to fill the multiply latency.
     */
    mult    $t6, $t5
    sll     $t2, $t1, 2
    lui     $at, %hi(g_SinCosTable)
    addu    $at, $at, $t2
    lw      $t4, %lo(g_SinCosTable)($at)    # t4 = table word for x
    mflo    $t0
    sll     $t7, $t4, 16                    # split the x entry:
    sra     $t4, $t4, 16                    # t4 = cos x
    mult    $t9, $t4
    sra     $t8, $t8, 16                    # t8 = sin y
    neg     $t8, $t8                        # t8 = -sin y
    mflo    $t1
    sra     $t0, $t0, 12
    sh      $t0, 0($a1)                     # m[0][0] = cz*cy
    mult    $t6, $t8
    sra     $t7, $t7, 16                    # t7 = sin x
    mflo    $t0
    sra     $t1, $t1, 12
    sra     $t0, $t0, 12
    mult    $t0, $t7                        # t0 = -cz*sy
    mflo    $t2
    nop
    nop
    mult    $t9, $t7
    sra     $t2, $t2, 12
    mflo    $t3
    sub     $t1, $t1, $t2
    sh      $t1, 0x6($a1)                   # m[1][0] = sz*cx + cz*sy*sx
    mult    $t0, $t4
    mflo    $t2
    sra     $t3, $t3, 12
    nop
    mult    $t9, $t5
    sra     $t2, $t2, 12
    mflo    $t0
    add     $t2, $t2, $t3
    sh      $t2, 0xC($a1)                   # m[2][0] = sz*sx - cz*sy*cx
    mult    $t6, $t4
    neg     $t0, $t0
    mflo    $t2
    sra     $t0, $t0, 12
    sh      $t0, 0x2($a1)                   # m[0][1] = -sz*cy
    mult    $t9, $t8
    mflo    $t0
    sra     $t2, $t2, 12
    sra     $t0, $t0, 12
    mult    $t0, $t7                        # t0 = -sz*sy
    mflo    $t3
    nop
    nop
    mult    $t6, $t7
    sra     $t3, $t3, 12
    mflo    $t1
    add     $t2, $t2, $t3
    sh      $t2, 0x8($a1)                   # m[1][1] = cz*cx - sz*sy*sx
    mult    $t0, $t4
    mflo    $t2
    sra     $t1, $t1, 12
    nop
    mult    $t5, $t7
    sra     $t2, $t2, 12
    sub     $t1, $t1, $t2
    sh      $t1, 0xE($a1)                   # m[2][1] = cz*sx + sz*sy*cx
    mflo    $t0
    neg     $t3, $t8
    sh      $t3, 0x4($a1)                   # m[0][2] = sy
    mult    $t5, $t4
    neg     $t0, $t0
    mflo    $t1
    sra     $t0, $t0, 12
    sh      $t0, 0xA($a1)                   # m[1][2] = -cy*sx
    sra     $t1, $t1, 12
    sh      $t1, 0x10($a1)                  # m[2][2] = cy*cx
    jr      $ra
     move   $v0, $a1
.size RotMatrix, . - RotMatrix
