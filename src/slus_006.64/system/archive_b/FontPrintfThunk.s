/*
 * void FontPrintfThunk(char* pFormat, ...)
 *
 * Jumps to FontPrintf with the arguments and $ra untouched, so FontPrintf
 * returns to the caller. It is the debug print used across the game and the
 * one installed in g_HeapDebugPrintfFn.
 *
 * Hand-written: a tail jump, which the game's compiler does not emit.
 */
glabel FontPrintfThunk
    j       FontPrintf
     nop
.size FontPrintfThunk, . - FontPrintfThunk
