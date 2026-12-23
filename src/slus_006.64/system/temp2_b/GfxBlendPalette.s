/*
 * void GfxBlendPalette(s32 count, s32 level, u16* pDst, u16* pSrc, u16* pSrc2)
 *
 * Blends count 15-bit colours from pSrc towards pSrc2 into pDst. level runs
 * from 0 (pSrc) to 32 (pSrc2); larger values are clamped to 32, negative ones
 * are not checked. count 0 writes nothing.
 *
 * For each 5-bit channel, with a from pSrc and b from pSrc2:
 *     d = floor((b - a) * level / 32)
 *     field = a + (d & 0x1F)
 * computed with each channel in its place in the colour (R bits 0-4, G 5-9,
 * B 10-14) and the three fields ORed together. The sum is not masked: when d is
 * negative it carries, so a red channel that decreases also sets bit 5, green
 * bit 10 and blue bit 15. Otherwise bit 15 of the result is 0, whatever the
 * sources hold.
 *
 * pSrc2[count] is read but not used. Uses the GTE (IR0-IR3).
 *
 * Hand-written: trapping add/addi, GTE operations with hand-placed nops.
 */
glabel GfxBlendPalette
    lw      $t0, 0x10($sp)                  # t0 = pSrc2
    slti    $v0, $a1, 33
    bnez    $v0, .LGfxBlendPalette_levelOk
     addu   $t2, $a2, $zero                 # result unused
    addiu   $a1, $zero, 32
.LGfxBlendPalette_levelOk:
    sll     $v0, $a1, 7                     # 32 becomes 0x1000, 1.0 in 4.12
    mtc2    $v0, $8                         # IR0 = blend factor
    addiu   $a0, $a0, 1
.LGfxBlendPalette_loop:
    addiu   $a0, $a0, -1
    beqz    $a0, .LGfxBlendPalette_return
     lhu    $t4, 0($t0)                     # t4 = colour from pSrc2
    lhu     $v0, 0($a3)                     # colour from pSrc
    addi    $t0, $t0, 2
    andi    $t5, $v0, 0x1F                  # t5, t6, t7 = pSrc R, G, B in place
    andi    $t6, $v0, 0x3E0
    andi    $t7, $v0, 0x7C00
    andi    $v1, $t4, 0x1F
    subu    $t3, $v1, $t5
    mtc2    $t3, $9                         # IR1 = red difference
    andi    $v1, $t4, 0x3E0
    subu    $t2, $v1, $t6
    mtc2    $t2, $10                        # IR2 = green difference
    andi    $v1, $t4, 0x7C00
    subu    $t1, $v1, $t7
    mtc2    $t1, $11                        # IR3 = blue difference
    nop
    nop
    GPF     1                               # IR1-3 = (IR0 * IR1-3) >> 12
    mfc2    $t3, $9
    mfc2    $t2, $10
    mfc2    $t1, $11
    andi    $t3, $t3, 0x1F                  # keep the channel's bits, add to pSrc's
    add     $t3, $t5, $t3
    andi    $t2, $t2, 0x3E0
    add     $t2, $t6, $t2
    andi    $t1, $t1, 0x7C00
    add     $t1, $t7, $t1
    or      $t3, $t3, $t2
    or      $t3, $t3, $t1
    sh      $t3, 0($a2)
    addi    $a3, $a3, 2
    j       .LGfxBlendPalette_loop
     addi   $a2, $a2, 2
.LGfxBlendPalette_return:
    jr      $ra
     nop
.size GfxBlendPalette, . - GfxBlendPalette
