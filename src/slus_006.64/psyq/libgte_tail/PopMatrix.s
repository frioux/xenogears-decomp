/*
 * void PopMatrix(void)
 *
 * Restores the GTE rotation matrix and translation vector from the entry
 * PushMatrix saved last. If the stack is empty, prints an error with printf and
 * leaves the GTE unchanged.
 *
 * D_80056D30 is the stack, D_80056D2C the number of bytes in use and
 * D_80056D20 the saved return address on the error path.
 *
 * Clobbers $t0-$t2, $t6, $t7 and $at, and on the error path whatever printf
 * does.
 *
 * Assembly in the original: Psy-Q libgte; it writes GTE control registers, uses
 * the trapping addi and calls printf without a stack frame.
 */
glabel PopMatrix
    /* t6 = bytes of the stack in use */
    lui     $t6, %hi(D_80056D2C)
    lw      $t6, %lo(D_80056D2C)($t6)
    nop
    bgtz    $t6, .LPopMatrix_restore
     lui    $at, %hi(D_80056D20)

    /* Empty: report it and return. There is no stack frame, so ra is kept in a
     * global across the call */
    sw      $ra, %lo(D_80056D20)($at)
    lui     $a0, %hi(D_80056FE1)
    jal     printf
     addiu  $a0, $a0, %lo(D_80056FE1)           # "Error: Can't pop matrix,stack is empty!"
    lui     $ra, %hi(D_80056D20)
    lw      $ra, %lo(D_80056D20)($ra)
    nop
    jr      $ra
     nop

    /* Drop the top entry; t7 = its address */
.LPopMatrix_restore:
    addi    $t6, $t6, -0x20
    lui     $at, %hi(D_80056D2C)
    sw      $t6, %lo(D_80056D2C)($at)
    lui     $t7, %hi(D_80056D30)
    addu    $t7, $t7, $t6
    addiu   $t7, $t7, %lo(D_80056D30)

    /* Rotation matrix (control 0..4) */
    lw      $t0, 0x0($t7)
    lw      $t1, 0x4($t7)
    ctc2    $t0, $0
    ctc2    $t1, $1
    lw      $t0, 0x8($t7)
    lw      $t1, 0xC($t7)
    ctc2    $t0, $2
    ctc2    $t1, $3
    lw      $t0, 0x10($t7)
    nop
    ctc2    $t0, $4
    nop

    /* Translation TRX, TRY, TRZ (control 5..7) */
    lw      $t0, 0x14($t7)
    lw      $t1, 0x18($t7)
    lw      $t2, 0x1C($t7)
    ctc2    $t0, $5
    ctc2    $t1, $6
    ctc2    $t2, $7
    jr      $ra
     nop
.size PopMatrix, . - PopMatrix
