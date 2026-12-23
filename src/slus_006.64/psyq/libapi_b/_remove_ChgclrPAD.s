/*
 * void _remove_ChgclrPAD(void)
 *
 * Patches the BIOS controller code in kernel RAM: overwrites nine instructions,
 * starting 0x62C bytes past the address of the kernel's ChangeClearPad routine
 * (B(5Bh)), with nops, then flushes the instruction cache. Interrupts are disabled
 * around the patch. InitPAD and PAD_init call it first; libapi.c declares it with
 * their four arguments, which it does not read.
 *
 * Assembly in the original: $ra is kept in the global D_800593C4 instead of a
 * stack frame, the BIOS is entered through a constant vector, and the pointer
 * arithmetic uses the trapping `addi`.
 */
glabel _remove_ChgclrPAD
    lui     $at, %hi(D_800593C4)
    sw      $ra, %lo(D_800593C4)($at)
    jal     EnterCriticalSection
     nop
    addiu   $t2, $zero, 0xB0
    jalr    $t2                                 # B(57h) GetB0Table
     addiu  $t1, $zero, 0x57
    lw      $v0, 0x16C($v0)                     # entry 0x5B: ChangeClearPad
    addiu   $t2, $zero, 9                       # words to clear
    addi    $v1, $v0, 0x62C
.L_remove_ChgclrPAD_clear:
    addiu   $t2, $t2, -0x1
    sw      $zero, 0x0($v1)                     # nop
    bnez    $t2, .L_remove_ChgclrPAD_clear
     addiu  $v1, $v1, 0x4
    jal     FlushCache
     nop
    jal     ExitCriticalSection
     nop
    lui     $ra, %hi(D_800593C4)
    lw      $ra, %lo(D_800593C4)($ra)
    nop
    jr      $ra
     nop
.size _remove_ChgclrPAD, . - _remove_ChgclrPAD
/* Alignment padding. */
    nop
