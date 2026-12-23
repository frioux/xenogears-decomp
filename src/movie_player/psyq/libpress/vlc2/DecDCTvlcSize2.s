/*
 * int DecDCTvlcSize2(int size)
 *
 * Psy-Q libpress: sets how much each DecDCTvlc2 call may decode, size being in
 * 32-bit words of output; size <= 1 removes the limit. g_DecDCTvlc2MaxSize
 * stores it in halfwords (size * 2, or 0x00FFFFFF for no limit), and the result
 * is the previous stored value.
 *
 * Sony's hand-written code: trapping addi, $at used as an ordinary register.
 */
glabel DecDCTvlcSize2
    lui     $t0, %hi(g_DecDCTvlc2MaxSize)
    addiu   $t0, $t0, %lo(g_DecDCTvlc2MaxSize)
    addi    $at, $a0, -1
    blez    $at, .LDecDCTvlcSize2_unlimited
     lw     $v0, 0($t0)                     # v0 = previous value (both paths)
    sll     $at, $a0, 1                     # words to halfwords
    jr      $ra
     sw     $at, 0($t0)
.LDecDCTvlcSize2_unlimited:
    lui     $at, (0xFFFFFF >> 16)
    ori     $at, $at, (0xFFFFFF & 0xFFFF)
    jr      $ra
     sw     $at, 0($t0)
.size DecDCTvlcSize2, . - DecDCTvlcSize2
