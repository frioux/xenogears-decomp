/*
 * void SwExitCriticalSection(void)
 *
 * Enables interrupts by editing the COP0 status register directly, without a
 * system call: sets bit 0 (IEc, current interrupt enable) and bit 10 (the
 * interrupt mask for the hardware interrupt line). Clobbers $a0.
 *
 * Assembly in the original: C has no way to read or write COP0 registers.
 */
glabel SwExitCriticalSection
    mfc0    $a0, $12                        # $a0 = COP0 status register (SR)
    nop                                     # mfc0 delay
    ori     $a0, $a0, 0x401                 # set IEc and the hardware interrupt mask
    mtc0    $a0, $12                        # write SR back
    nop
    jr      $ra
     nop
.size SwExitCriticalSection, . - SwExitCriticalSection
    nop                                     # pads the function to 32 bytes
