#ifndef _XENO_RETURN_ADDRESS_H
#define _XENO_RETURN_ADDRESS_H

// Store the current function's $ra at pDst, to report who called it. Written
// like the DMPSX GTE macros: the original emits this from a source macro, always
// through $t7, and no C construct reads $ra. gcc 2.7.2's __builtin_return_address(0)
// loads the caller's stack word at 4($sp) instead, and never uses $t7.
#define STORE_RETURN_ADDRESS(pDst) __asm__ volatile ( \
    "move $t7, %0\n\t"                               \
    "sw $ra, 0($t7)\n\t"                             \
    :                                                \
    : "r"(pDst))

#endif
