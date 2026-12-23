/*
 * void ClearMemory(u32* pStart, u32* pEnd)
 *
 * Zeroes the words after pStart up to and including pEnd; the word at pStart is
 * not written. Nothing is written if the two are equal. Both must be word
 * aligned, with pStart <= pEnd.
 *
 * Hand-written: the loop's branch target is the delay slot of the entry branch.
 */
glabel ClearMemory
    beq     $a0, $a1, .LClearMemory_return
.LClearMemory_loop:
     addiu  $a0, $a0, 4                     # also the entry branch's delay slot
    bne     $a0, $a1, .LClearMemory_loop
     sw     $zero, 0($a0)
.LClearMemory_return:
    jr      $ra
     nop
.size ClearMemory, . - ClearMemory
