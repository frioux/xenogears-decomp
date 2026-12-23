/*
 * void AddPrimPolyGT3(void* pOt, void* pPrim)
 *
 * Links a POLY_GT3 (gouraud-shaded textured triangle) at the head of the ordering table
 * entry pOt, like addPrim, and writes the packet length into its tag, so the caller
 * does not need setlen. The length is 9: the number of words after the tag.
 *
 * The tag of pPrim becomes the old value of *pOt with the length in the top byte; *pOt
 * becomes the low 24 bits of pPrim's address. The top byte of *pOt is expected to be 0:
 * it is ORed into the length and is zero afterwards. Clobbers $at, $t0 and $a1.
 *
 * Assembly in the original: both constants are built in $at, the assembler's reserved
 * register, and the scratch register is $t0 while $v0 and $v1 stay unused.
 */
glabel AddPrimPolyGT3
    lui     $at, (0xFFFFFF >> 16)
    ori     $at, $at, (0xFFFFFF & 0xFFFF)
    and     $a1, $a1, $at                   # a1 = 24-bit link address of pPrim
    lw      $t0, 0($a0)                     # t0 = previous head of the list
    sw      $a1, 0($a0)                     # pPrim is the new head
    lui     $at, (0x9000000 >> 16)          # packet length 9 in the top byte
    or      $t0, $t0, $at
    jr      $ra
     sw     $t0, 0($a1)                     # pPrim's tag, stored through the low RAM mirror
.size AddPrimPolyGT3, . - AddPrimPolyGT3
