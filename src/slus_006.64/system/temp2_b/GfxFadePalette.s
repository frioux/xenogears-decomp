/*
 * void GfxFadePalette(s32 count, s32 level, u16* pDst, u16* pSrc)
 *
 * Scales count 15-bit colours from pSrc by level / 32 into pDst. level 32 (and
 * anything larger) keeps the colour; negative values are not checked. count 0
 * writes nothing.
 *
 * Each 5-bit channel c becomes floor(c * level / 32), and bit 15 (the
 * semi-transparency bit) is copied from the source. A source colour of 0 stays
 * 0. Any other source colour whose three channels all scale to 0 gets red 1, so
 * that it does not become 0, which the GPU draws as transparent; this includes
 * 0x8000, which becomes 0x8001.
 *
 * pSrc[count] is read but not used. Uses the GTE (IR0-IR3).
 *
 * Hand-written: trapping addi, bne/beq with $zero first, GTE operations with
 * hand-placed nops.
 */
glabel GfxFadePalette
    slti    $t2, $a1, 32
    bne     $zero, $t2, .LGfxFadePalette_levelOk
     nop
    addi    $a1, $zero, 32
.LGfxFadePalette_levelOk:
    sll     $a1, $a1, 7                     # 32 becomes 0x1000, 1.0 in 4.12
    mtc2    $a1, $8                         # IR0 = scale factor
    addiu   $t2, $zero, -1
.LGfxFadePalette_loop:
    addiu   $a0, $a0, -1
    beq     $a0, $t2, .LGfxFadePalette_return
     lhu    $t6, 0($a3)                     # t6 = source colour
    addiu   $a3, $a3, 2
    andi    $t5, $t6, 0x1F                  # t5, t4, t3 = R, G, B in place
    andi    $t4, $t6, 0x3E0
    andi    $t3, $t6, 0x7C00
    mtc2    $t5, $9                         # IR1-3 = channels
    mtc2    $t4, $10
    mtc2    $t3, $11
    nop
    nop
    GPF     1                               # IR1-3 = (IR0 * IR1-3) >> 12
    mfc2    $t5, $9
    mfc2    $t4, $10
    mfc2    $t3, $11
    andi    $t5, $t5, 0x1F                  # drop the bits that fell below each field
    andi    $t4, $t4, 0x3E0
    andi    $t3, $t3, 0x7C00
    or      $t5, $t5, $t4
    or      $t5, $t3, $t5
    beq     $zero, $t6, .LGfxFadePalette_store  # transparent stays transparent
     nop
    bne     $zero, $t5, .LGfxFadePalette_store
     nop
    ori     $t5, $t5, 0x1                   # faded to black: keep it non-zero
.LGfxFadePalette_store:
    andi    $t6, $t6, 0x8000                # keep the source's bit 15
    or      $t6, $t6, $t5
    sh      $t6, 0($a2)
    addiu   $a2, $a2, 2
    j       .LGfxFadePalette_loop
     nop
.LGfxFadePalette_return:
    jr      $ra
     nop
.size GfxFadePalette, . - GfxFadePalette
