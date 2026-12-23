/*
 * void _send_pad(void)
 *
 * Patches the BIOS controller code in kernel RAM and records the entry point that
 * _SendPAD calls. It finds that code relative to the address of the kernel's
 * ChangeClearPad routine, B(5Bh):
 *   - g_PadSendHook is set to ChangeClearPad + 0x7A0;
 *   - the four instruction words from SendPadPatch up to SendPadPatchEnd are
 *     copied to both ChangeClearPad + 0x3D8 and ChangeClearPad + 0x4E0.
 * The instruction cache is flushed, with interrupts disabled around the whole
 * patch. $v0 holds g_PadSendHook on return.
 *
 * Assembly in the original: $ra is kept in the global D_800593B4 instead of a
 * stack frame (so the function is not reentrant), and the BIOS is entered through
 * a constant vector.
 */
glabel _send_pad
    lui     $at, %hi(D_800593B4)
    sw      $ra, %lo(D_800593B4)($at)
    jal     EnterCriticalSection
     nop
    addiu   $t2, $zero, 0xB0
    jalr    $t2                                 # B(57h) GetB0Table
     addiu  $t1, $zero, 0x57
    lw      $v0, 0x16C($v0)                     # entry 0x5B: ChangeClearPad
    lui     $t2, %hi(SendPadPatch)
    lui     $t1, %hi(SendPadPatchEnd)
    lui     $at, %hi(g_PadSendHook)
    addi    $v1, $v0, 0x7A0
    addiu   $t2, $t2, %lo(SendPadPatch)         # t2 = next word to copy
    addiu   $t1, $t1, %lo(SendPadPatchEnd)      # t1 = end of the patch
    sw      $v1, %lo(g_PadSendHook)($at)
.L_send_pad_copy:
    lw      $v1, 0x0($t2)
    addiu   $t2, $t2, 0x4
    sw      $v1, 0x3D8($v0)                     # first copy
    addiu   $v0, $v0, 0x4
    bne     $t2, $t1, .L_send_pad_copy
     sw     $v1, 0x4DC($v0)                     # second copy, at +0x4E0 from the old v0
    jal     FlushCache
     nop
    jal     ExitCriticalSection
     nop
    lui     $ra, %hi(D_800593B4)
    lw      $ra, %lo(D_800593B4)($ra)
    lui     $v0, %hi(g_PadSendHook)
    lw      $v0, %lo(g_PadSendHook)($v0)
    jr      $ra
     nop
.size _send_pad, . - _send_pad
