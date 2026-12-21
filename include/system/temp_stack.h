#ifndef _XENO_TEMP_STACK_H
#define _XENO_TEMP_STACK_H

// Run the calls between these two on another stack, e.g. a heap block or the
// scratchpad. pTop is the address the caller's $sp is saved at; the callees'
// frames grow down from just below it. Written like the DMPSX GTE macros
// (psyq/inline_o.h): the original emits this from a source macro, always
// through $t0, and no C construct writes $sp.
//
// Always use as a pair, in one block, with nothing but calls (and the loads of
// their arguments) in between: locals of the enclosing function that live on
// its stack are not addressable there.
// The stack top that puts the callees' frames at the end of the scratchpad.
#define SCRATCH_STACK_TOP ((void*)0x1F8003FC)

#define SetTempStack(pTop) __asm__ volatile (  \
    "move $8,%0\n"                             \
    "sw $29,0($8)\n"                           \
    "addiu $8,$8,-4\n"                         \
    "move $29,$8"                              \
    :                                          \
    :"r"(pTop)                                 \
    :"$8","memory")

#define ResetTempStack() __asm__ volatile (    \
    "addiu $29,$29,4\n"                        \
    "lw $29,0($29)"                            \
    :                                          \
    :                                          \
    :"memory")

#endif
