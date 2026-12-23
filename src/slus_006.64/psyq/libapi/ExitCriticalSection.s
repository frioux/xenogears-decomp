/*
 * void ExitCriticalSection(void)
 *
 * Re-enables interrupts through the kernel system call with $a0 = 2.
 *
 * Assembly in the original: it is a bare syscall instruction with the service
 * number in $a0.
 */
glabel ExitCriticalSection
    addiu   $a0, $zero, 2                   # system call 2: ExitCriticalSection
    syscall 0
    jr      $ra
     nop
.size ExitCriticalSection, . - ExitCriticalSection
