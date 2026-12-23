/*
 * void _patch_card2(void)
 *
 * Swaps the five words at CardDelayHook with the five at ChangeClearPad + 0x9C8
 * in kernel RAM (ChangeClearPad is B(5Bh)), then flushes the instruction cache.
 * After the first call the kernel code calls CardDelayHook, which runs the
 * displaced kernel instructions and then a delay; a second call swaps the words
 * back. InitCARD makes the first call and StopCARD the second.
 *
 * Disables interrupts and does not enable them again: InitCARD does that itself,
 * and in StopCARD the following _ExitCard does.
 *
 * Assembly in the original: $ra is kept in the global D_800593E4 instead of a
 * stack frame, and the BIOS is entered through a constant vector.
 */
glabel _patch_card2
    lui     $at, %hi(D_800593E4)
    sw      $ra, %lo(D_800593E4)($at)
    jal     EnterCriticalSection
     nop
    addiu   $t2, $zero, 0xB0
    jalr    $t2                                 # B(57h) GetB0Table
     addiu  $t1, $zero, 0x57
    lw      $v0, 0x16C($v0)                     # entry 0x5B: ChangeClearPad
    lui     $t2, %hi(CardDelayHook)
    lui     $t1, %hi(CardDelayHook + 0x14)
    lw      $v1, 0x9C8($v0)                     # unused: the loop reloads it
    addiu   $t2, $t2, %lo(CardDelayHook)
    addiu   $t1, $t1, %lo(CardDelayHook + 0x14)
.L_patch_card2_swap:
    lw      $v1, 0x9C8($v0)                     # kernel word
    lw      $t0, 0x0($t2)                       # hook word
    addiu   $t2, $t2, 0x4
    sw      $v1, -0x4($t2)
    addiu   $v0, $v0, 0x4
    bne     $t2, $t1, .L_patch_card2_swap
     sw     $t0, 0x9C4($v0)
    jal     FlushCache
     nop
    lui     $ra, %hi(D_800593E4)
    lw      $ra, %lo(D_800593E4)($ra)
    nop
    jr      $ra
     nop
.size _patch_card2, . - _patch_card2
