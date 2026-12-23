/*
 * void BattleLoadTaskGlobals(u32* pIn)
 *
 * Restores the two globals of the task switcher from the buffer that
 * BattleSaveTaskGlobals fills: g_BattleMainStackPointer = pIn[0],
 * g_BattleCurrentTask = pIn[1]. No call to either is found in the game.
 *
 * Assembly in the original: each value passes through $t0 while $v0 and $v1,
 * which the compiler takes first, are free.
 */
glabel BattleLoadTaskGlobals
    lw      $t0, 0x0($a0)                   # pIn[0]: main stack pointer
    lui     $at, %hi(g_BattleMainStackPointer)
    sw      $t0, %lo(g_BattleMainStackPointer)($at)
    lw      $t0, 0x4($a0)                   # pIn[1]: current task
    lui     $at, %hi(g_BattleCurrentTask)
    sw      $t0, %lo(g_BattleCurrentTask)($at)
    jr      $ra
     nop
.size BattleLoadTaskGlobals, . - BattleLoadTaskGlobals
