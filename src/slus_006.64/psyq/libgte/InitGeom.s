/*
 * void InitGeom(void)
 *
 * Initialises the GTE (coprocessor 2). Installs the library's exception handler
 * patch through _patch_gte, sets the CU2 bit of the COP0 status register so
 * that GTE instructions are usable, and loads default values into the
 * projection, depth-average, depth-cue and screen-offset control registers.
 *
 * $ra is kept in the global D_800569F0 across the call, not on the stack. $v0,
 * $v1, $t0 and whatever _patch_gte uses are clobbered.
 *
 * Assembly in the original: it accesses COP0 with mfc0/mtc0.
 */
glabel InitGeom
    lui     $at, %hi(D_800569F0)
    sw      $ra, %lo(D_800569F0)($at)       # save $ra in a global
    jal     _patch_gte
     nop
    lui     $ra, %hi(D_800569F0)
    lw      $ra, %lo(D_800569F0)($ra)
    nop
    /* Enable the GTE. */
    mfc0    $v0, $12                        # COP0 SR
    lui     $v1, (0x40000000 >> 16)         # CU2: coprocessor 2 usable
    or      $v0, $v0, $v1
    mtc0    $v0, $12
    nop
    /* Scale factors used by AVSZ3 and AVSZ4. */
    addiu   $t0, $zero, 0x155
    ctc2    $t0, $29                        # ZSF3 = 341 (about 4096 / 12)
    nop
    addiu   $t0, $zero, 0x100
    ctc2    $t0, $30                        # ZSF4 = 256 (4096 / 16)
    nop
    /* Projection plane distance and depth-cueing coefficients. */
    addiu   $t0, $zero, 0x3E8
    ctc2    $t0, $26                        # H = 1000
    nop
    addiu   $t0, $zero, -0x1062
    ctc2    $t0, $27                        # DQA = -4194
    nop
    lui     $t0, (0x1400000 >> 16)
    ctc2    $t0, $28                        # DQB = 0x01400000
    nop
    /* Screen offset (0, 0). */
    ctc2    $zero, $24                      # OFX
    ctc2    $zero, $25                      # OFY
    nop
    jr      $ra
     nop
.size InitGeom, . - InitGeom
    /* Padding up to the next function. */
    nop
    nop
