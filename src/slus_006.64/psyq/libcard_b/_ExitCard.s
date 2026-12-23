/*
 * void _ExitCard(void)
 *
 * Writes three nops over the BIOS exception handler in kernel RAM, at +0x70,
 * +0x74 and +0x78, where _patch_card read the address of the card routine. The
 * three words are copied from ExitCardPatch up to D_8004EA94: ExitCardPatch, its
 * padding word, and the zero word that starts the data section. Then flushes the
 * instruction cache. Interrupts are disabled around the patch. StopCARD calls it.
 *
 * Assembly in the original: $ra is kept in the global D_800593F4 instead of a
 * stack frame, and the BIOS is entered through a constant vector.
 */
glabel _ExitCard
    lui     $at, %hi(D_800593F4)
    sw      $ra, %lo(D_800593F4)($at)
    jal     EnterCriticalSection
     nop
    addiu   $t2, $zero, 0xB0
    jalr    $t2                                 # B(56h) GetC0Table
     addiu  $t1, $zero, 0x56
    lui     $t2, %hi(ExitCardPatch)
    lui     $t1, %hi(D_8004EA94)
    lw      $v0, 0x18($v0)                      # entry 6: the exception handler
    addiu   $t2, $t2, %lo(ExitCardPatch)        # t2 = next word to copy
    addiu   $t1, $t1, %lo(D_8004EA94)           # t1 = end of the three words
.L_ExitCard_copy:
    lw      $v1, 0x0($t2)
    addiu   $t2, $t2, 0x4
    addiu   $v0, $v0, 0x4
    bne     $t2, $t1, .L_ExitCard_copy
     sw     $v1, 0x6C($v0)                      # handler + 0x70 onwards
    jal     FlushCache
     nop
    jal     ExitCriticalSection
     nop
    lui     $ra, %hi(D_800593F4)
    lw      $ra, %lo(D_800593F4)($ra)
    nop
    jr      $ra
     nop
.size _ExitCard, . - _ExitCard
