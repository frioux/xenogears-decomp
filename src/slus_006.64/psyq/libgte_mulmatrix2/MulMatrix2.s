/*
 * MATRIX *MulMatrix2(MATRIX *m0, MATRIX *m1)
 *
 * m1 = m0 * m1, for the 3x3 parts (4.12 fixed point), and returns m1. The
 * translation vectors are neither read nor written. MulMatrix stores to
 * m0 and MulMatrix0 to a third matrix.
 *
 * m0 is loaded as the GTE rotation matrix and left there. Each column of m1
 * goes through V0 and is multiplied with MVMVA; the results come back from
 * IR1..IR3, so each element saturates to 16 bits. All input is read before the
 * first store, so the matrices may overlap. The last store is a word, which
 * also sets the two pad bytes after m[2][2].
 *
 * Clobbers $at, $t0-$t8, the rotation matrix, V0, IR and MAC.
 *
 * Assembly in the original: it builds a mask in $at, which compiled code leaves
 * to the assembler.
 */
glabel MulMatrix2
    /* Load m0 into the rotation matrix. */
    lw      $t0, 0($a0)
    lw      $t1, 0x4($a0)
    lw      $t2, 0x8($a0)
    lw      $t3, 0xC($a0)
    lw      $t4, 0x10($a0)
    ctc2    $t0, $0                         # rotation matrix (R11..R33) = m0
    ctc2    $t1, $1
    ctc2    $t2, $2
    ctc2    $t3, $3
    ctc2    $t4, $4
    /* Column 0 of m1: m[0][0], m[1][0], m[2][0]. */
    lhu     $t0, 0($a1)
    lw      $t1, 0x4($a1)
    lw      $t2, 0xC($a1)
    lui     $at, (0xFFFF0000 >> 16)
    and     $t1, $t1, $at
    or      $t0, $t0, $t1
    mtc2    $t0, $0                         # VXY0: elements from rows 0 and 1
    mtc2    $t2, $1                         # VZ0: element from row 2
    nop
    MVMVA   1, 0, 0, 3, 0                   # IR = (R * V0) >> 12
    /* Column 1: m[0][1], m[1][1], m[2][1]. */
    lhu     $t0, 0x2($a1)
    lw      $t1, 0x8($a1)
    lh      $t2, 0xE($a1)
    sll     $t1, $t1, 16
    or      $t0, $t0, $t1
    mfc2    $t3, $9                         # t3..t5 = result column 0 (IR1..IR3)
    mfc2    $t4, $10
    mfc2    $t5, $11
    mtc2    $t0, $0
    mtc2    $t2, $1
    nop
    MVMVA   1, 0, 0, 3, 0
    /* Column 2: m[0][2], m[1][2], m[2][2]. */
    lhu     $t0, 0x4($a1)
    lw      $t1, 0x8($a1)
    lw      $t2, 0x10($a1)
    lui     $at, (0xFFFF0000 >> 16)
    and     $t1, $t1, $at
    or      $t0, $t0, $t1
    mfc2    $t6, $9                         # t6..t8 = result column 1
    mfc2    $t7, $10
    mfc2    $t8, $11
    mtc2    $t0, $0
    mtc2    $t2, $1
    nop
    MVMVA   1, 0, 0, 3, 0
    /* Repack the three columns into rows of halfwords and store. */
    andi    $t3, $t3, 0xFFFF
    sll     $t6, $t6, 16
    or      $t6, $t6, $t3
    sw      $t6, 0($a1)                     # m[0][0], m[0][1]
    andi    $t5, $t5, 0xFFFF
    sll     $t8, $t8, 16
    or      $t8, $t8, $t5
    sw      $t8, 0xC($a1)                   # m[2][0], m[2][1]
    mfc2    $t0, $9                         # column 2 rows 0 and 1, still in IR
    mfc2    $t1, $10
    andi    $t0, $t0, 0xFFFF
    sll     $t4, $t4, 16
    or      $t0, $t0, $t4
    sw      $t0, 0x4($a1)                   # m[0][2], m[1][0]
    andi    $t7, $t7, 0xFFFF
    sll     $t1, $t1, 16
    or      $t1, $t1, $t7
    sw      $t1, 0x8($a1)                   # m[1][1], m[1][2]
    swc2    $11, 0x10($a1)                  # m[2][2] = IR3
    move    $v0, $a1
    jr      $ra
     nop
.size MulMatrix2, . - MulMatrix2
