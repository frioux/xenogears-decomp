/*
 * int DecDCTvlcSize(int size)
 *
 * Psy-Q libpress: sets how much each DecDCTvlc call may decode, size being in
 * 32-bit words of output; size <= 1 removes the limit. g_DecDCTvlcMaxSize
 * stores it in halfwords (size * 2, or 0x00FFFFFF for no limit), and the result
 * is the previous stored value.
 *
 * Sony's hand-written code: trapping addi, $at used as an ordinary register.
 */
glabel DecDCTvlcSize
    lui     $t0, %hi(g_DecDCTvlcMaxSize)
    addiu   $t0, $t0, %lo(g_DecDCTvlcMaxSize)
    addi    $at, $a0, -1
    blez    $at, .LDecDCTvlcSize_unlimited
     lw     $v0, 0($t0)                     # v0 = previous value (both paths)
    sll     $at, $a0, 1                     # words to halfwords
    jr      $ra
     sw     $at, 0($t0)
.LDecDCTvlcSize_unlimited:
    lui     $at, (0xFFFFFF >> 16)
    ori     $at, $at, (0xFFFFFF & 0xFFFF)
    jr      $ra
     sw     $at, 0($t0)
.size DecDCTvlcSize, . - DecDCTvlcSize
