/*
 * void PushMatrix(void)
 *
 * Saves the GTE rotation matrix and translation vector on a stack in memory
 * with room for 20 entries of 32 bytes. If the stack is full, prints an error
 * with printf and saves nothing.
 *
 * D_80056D30 is the stack, D_80056D2C the number of bytes in use and
 * D_80056D20 the saved return address on the error path.
 *
 * Clobbers $t0-$t2, $t6, $t7 and $at, and on the error path whatever printf
 * does.
 *
 * Assembly in the original: Psy-Q libgte; it reads GTE control registers, uses
 * the trapping addi and calls printf without a stack frame.
 */
glabel PushMatrix
    /* t6 = bytes of the stack in use */
    lui     $t6, %hi(D_80056D2C)
    lw      $t6, %lo(D_80056D2C)($t6)
    nop
    slti    $at, $t6, 0x280                     # room for another 32-byte entry?
    bnez    $at, .LPushMatrix_store
     lui    $at, %hi(D_80056D20)

    /* Full: report it and return. There is no stack frame, so ra is kept in a
     * global across the call */
    sw      $ra, %lo(D_80056D20)($at)
    lui     $a0, %hi(D_80056FB0)
    jal     printf
     addiu  $a0, $a0, %lo(D_80056FB0)           # "Error: Can't push matrix,stack(max 20) is full!"
    lui     $ra, %hi(D_80056D20)
    lw      $ra, %lo(D_80056D20)($ra)
    nop
    jr      $ra
     nop

    /* t7 = &stack[t6] */
.LPushMatrix_store:
    lui     $t7, %hi(D_80056D30)
    addu    $t7, $t7, $t6
    addiu   $t7, $t7, %lo(D_80056D30)

    /* Rotation matrix (control 0..4) */
    cfc2    $t0, $0
    cfc2    $t1, $1
    sw      $t0, 0x0($t7)
    sw      $t1, 0x4($t7)
    cfc2    $t0, $2
    cfc2    $t1, $3
    sw      $t0, 0x8($t7)
    sw      $t1, 0xC($t7)
    cfc2    $t0, $4
    nop
    sw      $t0, 0x10($t7)

    /* Translation TRX, TRY, TRZ (control 5..7) */
    cfc2    $t0, $5
    cfc2    $t1, $6
    cfc2    $t2, $7
    sw      $t0, 0x14($t7)
    sw      $t1, 0x18($t7)
    sw      $t2, 0x1C($t7)

    /* Commit the new depth */
    addi    $t6, $t6, 0x20
    lui     $at, %hi(D_80056D2C)
    sw      $t6, %lo(D_80056D2C)($at)
    jr      $ra
     nop
.size PushMatrix, . - PushMatrix
