/*
 * void BattleYieldTask(void)
 *
 * Called from a cooperative task: saves the task's registers into
 * g_BattleCurrentTask and switches back to the main context, so that the
 * BattleResumeTask call which started this run of the task returns. The next
 * BattleResumeTask of the same task returns here to the task's caller with all
 * registers as they were, except $at. hi, lo and the GTE registers are not saved.
 *
 * pTask->regs holds word n for register $n (0x08 $v0 up to 0x7C $ra; words 0x00
 * and 0x04 are not written). The main context comes back from below
 * g_BattleMainStackPointer: $s0-$s7 at -0x04..-0x24 (nothing at -0x0C), $k0 -0x28,
 * $k1 -0x2C, $gp -0x30, $fp -0x38, $ra -0x3C. $sp is the global's value itself.
 *
 * Assembly in the original: it replaces $sp, $fp, $ra and $gp.
 */
glabel BattleYieldTask
    lui     $at, %hi(g_BattleCurrentTask)   # $at = current BattleTask
    lw      $at, %lo(g_BattleCurrentTask)($at)
    nop
    /* Save the task's registers. */
    sw      $v0, 0x8($at)
    sw      $v1, 0xC($at)
    sw      $a0, 0x10($at)
    sw      $a1, 0x14($at)
    sw      $a2, 0x18($at)
    sw      $a3, 0x1C($at)
    sw      $t0, 0x20($at)
    sw      $t1, 0x24($at)
    sw      $t2, 0x28($at)
    sw      $t3, 0x2C($at)
    sw      $t4, 0x30($at)
    sw      $t5, 0x34($at)
    sw      $t6, 0x38($at)
    sw      $t7, 0x3C($at)
    sw      $s0, 0x40($at)
    sw      $s1, 0x44($at)
    sw      $s2, 0x48($at)
    sw      $s3, 0x4C($at)
    sw      $s4, 0x50($at)
    sw      $s5, 0x54($at)
    sw      $s6, 0x58($at)
    sw      $s7, 0x5C($at)
    sw      $t8, 0x60($at)
    sw      $t9, 0x64($at)
    sw      $k0, 0x68($at)
    sw      $k1, 0x6C($at)
    sw      $gp, 0x70($at)
    sw      $sp, 0x74($at)                  # the task's $sp, before $sp is replaced
    sw      $fp, 0x78($at)
    /* Back on the main stack. */
    lui     $sp, %hi(g_BattleMainStackPointer)
    lw      $sp, %lo(g_BattleMainStackPointer)($sp)
    sw      $ra, 0x7C($at)                  # $ra: where this task resumes
    /* Restore the main context that BattleResumeTask saved. */
    lw      $s0, -0x4($sp)
    lw      $s1, -0x8($sp)
    lw      $s2, -0x10($sp)
    lw      $s3, -0x14($sp)
    lw      $s4, -0x18($sp)
    lw      $s5, -0x1C($sp)
    lw      $s6, -0x20($sp)
    lw      $s7, -0x24($sp)
    lw      $ra, -0x3C($sp)
    lw      $k0, -0x28($sp)
    lw      $k1, -0x2C($sp)
    lw      $gp, -0x30($sp)
    jr      $ra                             # return from BattleResumeTask
     lw     $fp, -0x38($sp)
.size BattleYieldTask, . - BattleYieldTask
