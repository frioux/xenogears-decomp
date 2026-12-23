/*
 * MATRIX* CompMatrix(MATRIX* m0, MATRIX* m1, MATRIX* m2)
 *
 * Composes two transforms into m2 and returns m2:
 *
 *     m2 rotation    = (m0 rotation * m1 rotation) >> 12
 *     m2 translation = (m0 rotation * m1 translation) >> 12 + m0 translation
 *
 * Only the low 16 bits of each component of m1's translation take part, so
 * those components must fit in a signed halfword. m2 may be the same matrix as
 * m0 or m1. The translations are added with add, which traps on signed
 * overflow.
 *
 * Leaves m0's rotation loaded as the GTE rotation matrix.
 *
 * Assembly in the original: Psy-Q libgte; it drives the GTE (COP2) directly,
 * adds with trapping add and builds a mask in $at.
 */
glabel CompMatrix
    /* Load the matrix into the GTE rotation matrix (control registers 0..4,
     * two elements per word) */
    lw      $t0, 0x0($a0)
    lw      $t1, 0x4($a0)
    lw      $t2, 0x8($a0)
    lw      $t3, 0xC($a0)
    lw      $t4, 0x10($a0)
    ctc2    $t0, $0                             # R11 | R12
    ctc2    $t1, $1                             # R13 | R21
    ctc2    $t2, $2                             # R22 | R23
    ctc2    $t3, $3                             # R31 | R32
    ctc2    $t4, $4                             # R33

    /* Column 0 of m1 into V0, then IR = (m0 * V0) >> 12 */
    lhu     $t0, 0x0($a1)                       # m1[0][0]
    lw      $t1, 0x4($a1)                       # m1[0][2] | m1[1][0] << 16
    lw      $t2, 0xC($a1)                       # m1[2][0]
    lui     $at, (0xFFFF0000 >> 16)
    and     $t1, $t1, $at                       # keep m1[1][0]
    or      $t0, $t0, $t1
    mtc2    $t0, $0                             # VXY0
    mtc2    $t2, $1                             # VZ0
    nop                                         # GTE load delay
    MVMVA   1, 0, 0, 3, 0                       # sf = 1, RT * V0, no translation

    /* Column 1 of m1; t3..t5 collect column 0 of the product */
    lhu     $t0, 0x2($a1)                       # m1[0][1]
    lw      $t1, 0x8($a1)
    lh      $t2, 0xE($a1)                       # m1[2][1]
    sll     $t1, $t1, 16                        # m1[1][1] << 16
    or      $t0, $t0, $t1
    mfc2    $t3, $9                             # IR1..IR3
    mfc2    $t4, $10
    mfc2    $t5, $11
    mtc2    $t0, $0
    mtc2    $t2, $1
    nop
    MVMVA   1, 0, 0, 3, 0

    /* Column 2 of m1; t6..t8 collect column 1 of the product */
    lhu     $t0, 0x4($a1)                       # m1[0][2]
    lw      $t1, 0x8($a1)
    lw      $t2, 0x10($a1)                      # m1[2][2]
    lui     $at, (0xFFFF0000 >> 16)
    and     $t1, $t1, $at                       # keep m1[1][2]
    or      $t0, $t0, $t1
    mfc2    $t6, $9                             # IR1..IR3
    mfc2    $t7, $10
    mfc2    $t8, $11
    mtc2    $t0, $0
    mtc2    $t2, $1
    nop
    MVMVA   1, 0, 0, 3, 0

    /* Pack the product two elements to a word and store m2 as it becomes
     * available. rC below is row r, column C of the product */
    andi    $t3, $t3, 0xFFFF
    sll     $t6, $t6, 16
    or      $t6, $t6, $t3
    sw      $t6, 0x0($a2)                       # 00 | 01
    andi    $t5, $t5, 0xFFFF
    sll     $t8, $t8, 16
    or      $t8, $t8, $t5
    sw      $t8, 0xC($a2)                       # 20 | 21
    mfc2    $t0, $9                             # 02
    mfc2    $t1, $10                            # 12
    swc2    $11, 0x10($a2)                      # 22 (IR3)

    /* m1's translation, cut to 16 bits per component, into V0 */
    lhu     $t5, 0x14($a1)                      # m1->t[0]
    lw      $t6, 0x18($a1)                      # m1->t[1]
    lw      $t2, 0x1C($a1)                      # m1->t[2]
    sll     $t6, $t6, 16
    or      $t5, $t5, $t6
    mtc2    $t5, $0                             # VXY0
    mtc2    $t2, $1                             # VZ0
    nop
    MVMVA   1, 0, 0, 3, 0                       # MAC = (m0 * V0) >> 12
    sll     $t4, $t4, 16
    andi    $t0, $t0, 0xFFFF
    or      $t0, $t0, $t4
    sw      $t0, 0x4($a2)                       # 02 | 10
    andi    $t7, $t7, 0xFFFF
    sll     $t1, $t1, 16
    or      $t1, $t1, $t7
    sw      $t1, 0x8($a2)                       # 11 | 12

    /* m2->t = rotated m1->t + m0->t */
    mfc2    $t0, $25                            # MAC1..MAC3
    mfc2    $t1, $26
    mfc2    $t2, $27
    lw      $t3, 0x14($a0)
    lw      $t4, 0x18($a0)
    lw      $t5, 0x1C($a0)
    add     $t0, $t0, $t3
    add     $t1, $t1, $t4
    add     $t2, $t2, $t5
    sw      $t0, 0x14($a2)
    sw      $t1, 0x18($a2)
    sw      $t2, 0x1C($a2)
    addu    $v0, $a2, $zero
    jr      $ra
     nop
.size CompMatrix, . - CompMatrix
