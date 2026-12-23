/*
 * void BattleBlurImage(u16* pPixels, u16* pEnd)
 *
 * Box-blurs a 15-bit image, 320 pixels per row, in place: each pixel becomes the
 * per-component average of itself, its right neighbour and the two pixels below
 * those. The last column averages with the start of the following row.
 *
 * Pixels from pPixels up to pEnd - 2 are written (pEnd - 1 is left alone). The
 * row at and after pEnd is read, and pEnd must be at least pPixels + 2. Bit 15 of
 * every written pixel is cleared. Uses GTE IR1-IR3.
 *
 * The GTE does the colour split and pack: writing IRGB (data register 28) spreads
 * a 15-bit pixel into IR1-IR3 ($9-$11) as 5-bit components times 0x80, and reading
 * ORGB (data register 29) packs IR1-IR3 back into 15 bits.
 *
 * Assembly in the original: it uses the trapping add and addi.
 */
glabel BattleBlurImage
    /* Unpack the first column: the top pixel into $a2/$a3/$t6 and the pixel one
       row (0x280 bytes) below into $v0/$v1/$t5. */
    lhu     $t0, 0x0($a0)
    lhu     $t1, 0x280($a0)
    mtc2    $t0, $28                        # IRGB
    mfc2    $a2, $9                         # IR1-IR3
    mfc2    $a3, $10
    mfc2    $t6, $11
    mtc2    $t1, $28
    mfc2    $v0, $9
    mfc2    $v1, $10
    mfc2    $t5, $11
    addi    $a0, $a0, 0x2
    lhu     $t0, 0x0($a0)
    lhu     $t1, 0x280($a0)
.LBattleBlurImage_loop:
    /* Unpack the next column, keeping the previous one. $t9/$t8/$t7 collect the
       sum of the four components of the 2x2 block. */
    mtc2    $t0, $28
    add     $t9, $zero, $a2                 # previous top pixel
    add     $t8, $zero, $a3
    add     $t7, $zero, $t6
    mfc2    $a2, $9
    mfc2    $a3, $10
    mfc2    $t6, $11
    add     $t9, $t9, $a2
    add     $t8, $t8, $a3
    add     $t7, $t7, $t6
    mtc2    $t1, $28                        # IRGB: next bottom pixel
    add     $t9, $t9, $v0                   # previous bottom pixel
    add     $t8, $t8, $v1
    add     $t7, $t7, $t5
    mfc2    $v0, $9
    mfc2    $v1, $10
    mfc2    $t5, $11
    add     $t9, $t9, $v0
    add     $t8, $t8, $v1
    add     $t7, $t7, $t5
    /* Average, and pack through IR1-IR3. */
    sra     $t9, $t9, 2
    sra     $t8, $t8, 2
    sra     $t7, $t7, 2
    mtc2    $t9, $9                         # IR1-IR3
    mtc2    $t8, $10
    mtc2    $t7, $11
    addi    $a0, $a0, 0x2
    lhu     $t0, 0x0($a0)                   # load the column after next
    lhu     $t1, 0x280($a0)
    mfc2    $t2, $29                        # ORGB: the averaged pixel
    bne     $a0, $a1, .LBattleBlurImage_loop
     sh     $t2, -0x4($a0)                  # delay slot: store it over the left column of the block
    jr      $ra
     nop
.size BattleBlurImage, . - BattleBlurImage
