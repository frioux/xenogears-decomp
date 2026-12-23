/*
 * void _patch_gte(void)
 *
 * Overwrites the start of the BIOS exception handler in kernel RAM with the words
 * from ExceptionHandlerPatch up to Vsync (the next symbol; 14 words, the last
 * one padding), then flushes the instruction cache. Interrupts are disabled
 * around the patch. InitGeom calls it when the GTE is set up.
 *
 * Assembly in the original: $ra is kept in the global D_800593D4 instead of a
 * stack frame, and the BIOS is entered through a constant vector.
 */
glabel _patch_gte
    lui     $at, %hi(D_800593D4)
    sw      $ra, %lo(D_800593D4)($at)
    jal     EnterCriticalSection
     nop
    addiu   $t2, $zero, 0xB0
    jalr    $t2                                 # B(56h) GetC0Table
     addiu  $t1, $zero, 0x56
    lui     $t2, %hi(ExceptionHandlerPatch)
    lui     $t1, %hi(Vsync)
    lw      $v0, 0x18($v0)                      # entry 6: the exception handler
    addiu   $t2, $t2, %lo(ExceptionHandlerPatch)    # t2 = next word to copy
    addiu   $t1, $t1, %lo(Vsync)                # t1 = end of the patch
.L_patch_gte_copy:
    lw      $v1, 0x0($t2)
    addiu   $t2, $t2, 0x4
    addiu   $v0, $v0, 0x4
    bne     $t2, $t1, .L_patch_gte_copy
     sw     $v1, -0x4($v0)
    jal     FlushCache
     nop
    jal     ExitCriticalSection
     nop
    lui     $ra, %hi(D_800593D4)
    lw      $ra, %lo(D_800593D4)($ra)
    nop
    jr      $ra
     nop
.size _patch_gte, . - _patch_gte
