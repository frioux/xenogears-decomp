/*
 * void BattleCopyWords(void* pDst, void* pSrc, s32 byteCount)
 *
 * Copies byteCount bytes from pSrc to pDst one word at a time. Both pointers must
 * be word aligned and byteCount a non-zero multiple of 4: the loop copies before
 * it tests.
 *
 * Assembly in the original: its only scratch register is $t0, and $v0/$v1, which
 * the compiler takes first, are never used.
 */
glabel BattleCopyWords
    addu    $a2, $a2, $a1                   # $a2 = end of pSrc
.LBattleCopyWords_loop:
    lw      $t0, 0x0($a1)
    addiu   $a1, $a1, 0x4
    sw      $t0, 0x0($a0)
    bne     $a1, $a2, .LBattleCopyWords_loop
     addiu  $a0, $a0, 0x4                   # delay slot: advance pDst
    jr      $ra
     nop
.size BattleCopyWords, . - BattleCopyWords
