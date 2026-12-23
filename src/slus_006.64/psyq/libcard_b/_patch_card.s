/*
 * void _patch_card(void)
 *
 * Hooks CardAckWaitHook into the BIOS memory card code in kernel RAM. It takes
 * the exception handler's address from the C0 table, reads the address that the
 * handler's instructions at +0x70 and +0x74 build, and copies the five words from
 * CardAckWaitHook up to D_8004E894 to that routine + 0x28. The address following
 * them (routine + 0x3C), where the hook resumes, is stored in jtbl_800593E8.
 * The instruction cache is flushed.
 *
 * Disables interrupts and does not enable them again: InitCARD, its caller, does.
 *
 * Assembly in the original: $ra is kept in the global D_800593E4 instead of a
 * stack frame, and the BIOS is entered through a constant vector.
 */
glabel _patch_card
    lui     $at, %hi(D_800593E4)
    sw      $ra, %lo(D_800593E4)($at)
    jal     EnterCriticalSection
     nop
    addiu   $t2, $zero, 0xB0
    jalr    $t2                                 # B(56h) GetC0Table
     addiu  $t1, $zero, 0x56
    lw      $v0, 0x18($v0)                      # entry 6: the exception handler
    nop
    /* Join the immediates of the two instructions that build an address. */
    lw      $v1, 0x70($v0)
    nop
    andi    $t1, $v1, 0xFFFF                    # upper half
    lw      $v1, 0x74($v0)
    sll     $t1, $t1, 16
    andi    $t2, $v1, 0xFFFF                    # lower half
    addu    $v1, $t1, $t2                       # v1 = the kernel routine
    lui     $t2, %hi(CardAckWaitHook)
    lui     $t1, %hi(D_8004E894)
    addiu   $v0, $v1, 0x28                      # v0 = where the hook goes
    addiu   $t2, $t2, %lo(CardAckWaitHook)      # t2 = next word to copy
    addiu   $t1, $t1, %lo(D_8004E894)           # t1 = end of the five words
.L_patch_card_copy:
    lw      $v1, 0x0($t2)
    addiu   $t2, $t2, 0x4
    addiu   $v0, $v0, 0x4
    bne     $t2, $t1, .L_patch_card_copy
     sw     $v1, -0x4($v0)
    lui     $at, %hi(jtbl_800593E8)
    jal     FlushCache
     sw     $v0, %lo(jtbl_800593E8)($at)        # resume address, just past the hook
    lui     $ra, %hi(D_800593E4)
    lw      $ra, %lo(D_800593E4)($ra)
    nop
    jr      $ra
     nop
.size _patch_card, . - _patch_card
