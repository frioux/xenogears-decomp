/*
 * void start(void)
 *
 * The program's entry point. It zeroes the uninitialised data, loads $ra with
 * MainSystemInit and runs on into ResetStackPointer, which sets $sp, $fp and
 * $gp and then "returns" to MainSystemInit.
 *
 * The cleared words are those after g_HeapDebugPrintfFn up to and including
 * g_MainBssLastWord; g_HeapDebugPrintfFn itself is not written.
 *
 * Hand-written: it has no return and continues into the next function.
 */
glabel start
    lui     $t0, %hi(g_HeapDebugPrintfFn)
    addiu   $t0, $t0, %lo(g_HeapDebugPrintfFn)
    lui     $t1, %hi(g_MainBssLastWord)     # t1 = last word to clear
    addiu   $t1, $t1, %lo(g_MainBssLastWord)
.Lstart_clearBss:
    addiu   $t0, $t0, 4
    bne     $t0, $t1, .Lstart_clearBss
     sw     $zero, 0($t0)
    lui     $ra, %hi(MainSystemInit)        # where ResetStackPointer's jr goes
    addiu   $ra, $ra, %lo(MainSystemInit)
.size start, . - start
