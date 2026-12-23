/*
 * void BattleSaveTaskGlobals(u32* pOut)
 *
 * Copies the two globals of the task switcher into an 8-byte buffer:
 * pOut[0] = g_BattleMainStackPointer, pOut[1] = g_BattleCurrentTask.
 * BattleLoadTaskGlobals writes them back. No call to either is found in the game.
 *
 * Assembly in the original: the values pass through $t0 and $t1 while $v0 and
 * $v1, which the compiler takes first, are free.
 */
glabel BattleSaveTaskGlobals
    lui     $t0, %hi(g_BattleMainStackPointer)
    lw      $t0, %lo(g_BattleMainStackPointer)($t0)
    lui     $t1, %hi(g_BattleCurrentTask)
    lw      $t1, %lo(g_BattleCurrentTask)($t1)
    sw      $t0, 0x0($a0)                   # pOut[0]: main stack pointer
    jr      $ra
     sw     $t1, 0x4($a0)                   # pOut[1]: current task
.size BattleSaveTaskGlobals, . - BattleSaveTaskGlobals
