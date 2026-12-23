/*
 * MATRIX* TransposeMatrix(MATRIX* m0, MATRIX* m1)
 *
 * Writes the transpose of the 3x3 part of m0 to m1 and returns m1. The
 * translation vector of m1 is not touched. m0 and m1 may be the same matrix.
 *
 * The elements are moved a word (two halfwords) at a time: a word store puts
 * one element in its final place and leaves a halfword that a later sh
 * overwrites. In the comments, rC is the element in row r, column C of m0.
 *
 * Assembly in the original: Psy-Q libgte; scratch registers start at $t1,
 * which is not the compiler's order.
 */
glabel TransposeMatrix
    addu    $v0, $a1, $zero                     # return m1
    lw      $t1, 0x0($a0)                       # t1 = 00 | 01 << 16
    lw      $t2, 0x4($a0)                       # t2 = 02 | 10 << 16
    sw      $t1, 0x4($a1)                       # places 01 at m1 row 1, column 0
    sw      $t2, 0x0($a1)                       # places 10 at m1 row 0, column 1
    sh      $t1, 0x0($a1)                       # 00
    lw      $t3, 0x8($a0)                       # t3 = 11 | 12 << 16
    lw      $t1, 0xC($a0)                       # t1 = 20 | 21 << 16
    sw      $t3, 0xC($a1)                       # places 12 at m1 row 2, column 1
    sw      $t1, 0x8($a1)                       # places 21 at m1 row 1, column 2
    sh      $t2, 0xC($a1)                       # 02
    sh      $t3, 0x8($a1)                       # 11
    lh      $t2, 0x10($a0)                      # 22
    sh      $t1, 0x4($a1)                       # 20
    jr      $ra
     sh     $t2, 0x10($a1)
.size TransposeMatrix, . - TransposeMatrix
