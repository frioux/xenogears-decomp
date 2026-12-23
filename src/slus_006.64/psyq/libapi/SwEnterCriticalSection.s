/*
 * void SwEnterCriticalSection(void)
 *
 * Disables interrupts by editing the COP0 status register directly, without a
 * system call: clears bit 0 (IEc, current interrupt enable) and bit 10 (the
 * interrupt mask for the hardware interrupt line). Clobbers $a0 and $at.
 *
 * Assembly in the original: C has no way to read or write COP0 registers.
 */
glabel SwEnterCriticalSection
    mfc0    $a0, $12                        # $a0 = COP0 status register (SR)
    nop                                     # mfc0 delay
    addiu   $at, $zero, -0x402              # $at = ~0x401
    and     $a0, $a0, $at                   # clear IEc and the hardware interrupt mask
    mtc0    $a0, $12                        # write SR back
    nop
    jr      $ra
     nop
.size SwEnterCriticalSection, . - SwEnterCriticalSection
