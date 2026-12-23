/*
 * void BattlingSetMainTaskIndex(int index)
 *
 * Stores index in g_BattlingMainTaskIndex.
 *
 * Hand-written: the variable's whole address is built in $t0 before the store,
 * where compiled code folds the low half into the sw.
 */
glabel BattlingSetMainTaskIndex
    lui     $t0, %hi(g_BattlingMainTaskIndex)
    addiu   $t0, $t0, %lo(g_BattlingMainTaskIndex)
    sw      $a0, 0($t0)
    jr      $ra
     nop
.size BattlingSetMainTaskIndex, . - BattlingSetMainTaskIndex
