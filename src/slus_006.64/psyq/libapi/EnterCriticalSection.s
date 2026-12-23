/*
 * int EnterCriticalSection(void)
 *
 * Disables interrupts through the kernel system call with $a0 = 1. Returns 1
 * if interrupts were enabled before the call and 0 otherwise.
 *
 * Assembly in the original: it is a bare syscall instruction with the service
 * number in $a0.
 */
glabel EnterCriticalSection
    addiu   $a0, $zero, 1                   # system call 1: EnterCriticalSection
    syscall 0
    jr      $ra
     nop
.size EnterCriticalSection, . - EnterCriticalSection
