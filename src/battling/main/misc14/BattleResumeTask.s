/*
 * void BattleResumeTask(BattleTask* pTask)
 *
 * Switches from the main context to the cooperative task pTask. It returns when
 * the task calls BattleYieldTask.
 *
 * pTask->regs (include/battling/model.h) holds the task's registers, word n for
 * register $n: 0x08 $v0, 0x0C $v1, 0x10-0x1C $a0-$a3, 0x20-0x3C $t0-$t7,
 * 0x40-0x5C $s0-$s7, 0x60/0x64 $t8/$t9, 0x68/0x6C $k0/$k1, 0x70 $gp,
 * 0x74 $sp, 0x78 $fp, 0x7C $ra. Words 0x00 and 0x04 ($zero, $at) are not used.
 * hi, lo and the GTE registers are not switched.
 *
 * The main context is saved below its own $sp, which is not moved:
 *   -0x04..-0x24  $s0-$s7 (nothing is stored at -0x0C)
 *   -0x28 $k0   -0x2C $k1   -0x30 $gp
 *   -0x34 $sp   -0x38 $fp   -0x3C $ra
 * The pointer itself goes to g_BattleMainStackPointer, where BattleYieldTask
 * finds it. pTask goes to g_BattleCurrentTask.
 *
 * BattleCreateTask builds a new context with $ra = entry point, $a0 = argument,
 * $sp = $fp = top of the task's stack and $gp = the caller's, then calls this to
 * run it up to its first yield. BattleRunMainLoop calls it once per frame.
 *
 * Assembly in the original: it replaces $sp, $fp, $ra and $gp.
 */
glabel BattleResumeTask
    /* Save the main context's preserved registers below its stack pointer. */
    sw      $s0, -0x4($sp)
    sw      $s1, -0x8($sp)
    sw      $s2, -0x10($sp)
    sw      $s3, -0x14($sp)
    sw      $s4, -0x18($sp)
    sw      $s5, -0x1C($sp)
    sw      $s6, -0x20($sp)
    sw      $s7, -0x24($sp)
    sw      $k0, -0x28($sp)
    sw      $k1, -0x2C($sp)
    sw      $gp, -0x30($sp)
    sw      $sp, -0x34($sp)                 # never read back: the global below holds the same value
    sw      $fp, -0x38($sp)
    sw      $ra, -0x3C($sp)
    /* Record where that context is and which task is about to run. */
    lui     $at, %hi(g_BattleMainStackPointer)
    sw      $sp, %lo(g_BattleMainStackPointer)($at)
    lui     $at, %hi(g_BattleCurrentTask)
    sw      $a0, %lo(g_BattleCurrentTask)($at)
    addu    $at, $a0, $zero                 # $at = pTask while every other register is loaded
    /* Load the task's registers. */
    lw      $v0, 0x8($at)
    lw      $v1, 0xC($at)
    lw      $a0, 0x10($at)
    lw      $a1, 0x14($at)
    lw      $a2, 0x18($at)
    lw      $a3, 0x1C($at)
    lw      $t0, 0x20($at)
    lw      $t1, 0x24($at)
    lw      $t2, 0x28($at)
    lw      $t3, 0x2C($at)
    lw      $t4, 0x30($at)
    lw      $t5, 0x34($at)
    lw      $t6, 0x38($at)
    lw      $t7, 0x3C($at)
    lw      $s0, 0x40($at)
    lw      $s1, 0x44($at)
    lw      $s2, 0x48($at)
    lw      $s3, 0x4C($at)
    lw      $s4, 0x50($at)
    lw      $s5, 0x54($at)
    lw      $s6, 0x58($at)
    lw      $s7, 0x5C($at)
    lw      $t8, 0x60($at)
    lw      $t9, 0x64($at)
    lw      $k0, 0x68($at)
    lw      $k1, 0x6C($at)
    lw      $gp, 0x70($at)
    lw      $ra, 0x7C($at)
    lw      $sp, 0x74($at)                  # switch to the task's stack
    jr      $ra                             # into the task: its entry point, or after its BattleYieldTask call
     lw     $fp, 0x78($at)
.size BattleResumeTask, . - BattleResumeTask
