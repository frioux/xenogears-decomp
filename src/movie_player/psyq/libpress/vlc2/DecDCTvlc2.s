/*
 * int DecDCTvlc2(u_long* bs, u_long* buf, DECDCTTAB table)
 *
 * Psy-Q libpress: decodes the Huffman-coded (VLC) MDEC bitstream bs into the
 * 16-bit MDEC codes that DecDCTin takes, written to buf. It is DecDCTvlc with
 * the lookup tables in a caller's buffer (see DecDCTvlcBuild) instead of fixed
 * data. table holds, from offset 0: the luma DC table (0x400 bytes), the chroma
 * DC table (0x400), the primary AC table (0x10000) and the secondary AC table
 * (0x800). table is not part of the saved state, so a continuing call passes it
 * again.
 *
 * bs begins with four halfwords: the MDEC code count, 0x3800, the quantisation
 * scale and the version; the coded bits follow, read as halfwords, most
 * significant bit first. The code count and 0x3800 are copied to buf, then the
 * MDEC codes follow. A block is one DC code (quantisation scale in bits 10-15,
 * DC in bits 0-9) and AC codes up to the 0xFE00 end-of-block code.
 *
 * Version below 3: the DC is 10 raw bits, and 0x1FF there ends the stream.
 * Version 3 and up: the DC is a variable-length difference from the previous
 * block of the same component (blocks come in the order Cr, Cb, Y, Y, Y, Y),
 * scaled by 4, and ten 1 bits there end the stream.
 *
 * At the end of the stream 65 further 0xFE00 halfwords are written, bit 17 of
 * the COP0 status register is set (why is unknown) and the result is 0.
 *
 * The output limit set by DecDCTvlcSize2 is tested only after a DC code is written,
 * so a call can write past it by the rest of that block. When it is reached the
 * registers are saved in g_DecDCTvlc2Context and the result is 1; a call with
 * bs == NULL continues from there. A continuing call takes the output pointer
 * from the saved state too, so its buf argument is ignored.
 *
 * Clobbers $a2, $a3, $t0-$t9 and $at.
 *
 * Sony's hand-written code: trapping add/addi/sub, $at used as an ordinary
 * register, COP0 access.
 */
glabel DecDCTvlc2
    lui     $t0, %hi(g_DecDCTvlc2MaxSize)
    addiu   $t0, $t0, %lo(g_DecDCTvlc2MaxSize)
    addi    $a2, $a2, 0x800                 # a2 = primary AC table, past the DC tables
    lui     $at, (0x10000 >> 16)
    add     $a3, $a2, $at                   # a3 = secondary AC table
    bnez    $a0, .LDecDCTvlc2_start                  # bs != NULL: a new stream
     lw     $t1, 0($t0)                     # t1 = output limit in halfwords (both paths)

    /* bs == NULL: reload the state saved when the limit was reached. */
    lui     $t0, %hi(g_DecDCTvlc2Context)
    addiu   $t0, $t0, %lo(g_DecDCTvlc2Context)
    lw      $a0, 0x0($t0)                   # input pointer
    lw      $a1, 0x4($t0)                   # output pointer
    lw      $v0, 0x8($t0)                   # bit buffer, next bit in bit 31
    lw      $v1, 0xC($t0)                   # bits used since the last refill (0..15)
    lw      $t4, 0x10($t0)                  # quantisation scale << 10
    lw      $t5, 0x14($t0)                  # block number 1..6 (version 3), else 0
    lw      $t7, 0x18($t0)                  # Cr DC predictor
    lw      $t8, 0x1C($t0)                  # Cb DC predictor
    lw      $t9, 0x20($t0)                  # Y DC predictor
    add     $t1, $t1, $t1                   # limit in bytes
    bgez    $zero, .LDecDCTvlc2_ac                   # the limit is hit after a DC: resume in the AC codes
     add    $t6, $a1, $t1                   # t6 = output end for this call

.LDecDCTvlc2_start:
    add     $t5, $zero, $zero
    add     $t7, $zero, $zero
    add     $t8, $zero, $zero
    add     $t9, $zero, $zero
    add     $t1, $t1, $t1                   # limit in bytes
    add     $t6, $a1, $t1                   # t6 = output end for this call
    lhu     $t0, 0x0($a0)                   # MDEC code count
    lhu     $t1, 0x2($a0)                   # 0x3800
    lhu     $t4, 0x4($a0)                   # quantisation scale
    lhu     $t2, 0x6($a0)                   # version
    lhu     $v0, 0x8($a0)                   # first 32 bits of the coded data
    lhu     $v1, 0xA($a0)
    addi    $t2, $t2, -3
    bltz    $t2, .LDecDCTvlc2_version_done
     sll    $t4, $t4, 10                    # scale into the DC code's bits 10-15
    addi    $t5, $zero, 1                   # version 3: start at the Cr block
.LDecDCTvlc2_version_done:
    addi    $a0, $a0, 0xC
    sll     $v0, $v0, 16
    or      $v0, $v0, $v1
    or      $v1, $zero, $zero               # no bits used yet
    sh      $t0, 0x0($a1)
    sh      $t1, 0x2($a1)
    addi    $a1, $a1, 0x2                   # the other 2 is added by the DC code below

    /*
     * DC code of the next block. On entry a1 is one halfword behind: every path
     * in here adds 2 before storing.
     *
     * Refill, used throughout: after shifting n bits out of v0, add n to v1; when
     * v1 reaches 16, subtract 16 and OR the next halfword in, shifted left by v1.
     */
.LDecDCTvlc2_dc:
    beqz    $t5, .LDecDCTvlc2_dc_raw                 # version below 3
     srl    $t0, $v0, 22                    # t0 = next 10 bits
    xori    $at, $t0, 0x3FF
    beqz    $at, .LDecDCTvlc2_end                    # ten 1 bits: end of stream
     addi   $a1, $a1, 0x2
    addi    $at, $t5, -3
    bltz    $at, .LDecDCTvlc2_dc_table               # blocks 1 and 2: chroma table at a2 - 0x400
     addi   $at, $a2, -0x400
    addi    $at, $at, -0x400                # blocks 3 to 6: luma table at a2 - 0x800
.LDecDCTvlc2_dc_table:
    srl     $t0, $v0, 24                    # next 8 bits index the table
    sll     $t0, $t0, 2
    add     $t0, $t0, $at
    lhu     $t1, 0x0($t0)                   # t1 = length of the size code
    lhu     $t2, 0x2($t0)                   # t2 = number of difference bits that follow
    and     $t0, $zero, $zero               # difference = 0
    beqz    $t2, .LDecDCTvlc2_dc_length
     sllv   $v0, $v0, $t1                   # drop the size code (both paths)
    addi    $at, $zero, 32
    sub     $at, $at, $t2
    srlv    $t0, $v0, $at                   # t0 = the t2 difference bits
    bltz    $v0, .LDecDCTvlc2_dc_positive            # leading 1: the value is positive
     sllv   $v0, $v0, $t2                   # drop them (both paths)
    addi    $t3, $zero, -1
    srlv    $t3, $t3, $at
    sub     $t0, $t0, $t3                   # leading 0: difference = bits - (2^t2 - 1)
.LDecDCTvlc2_dc_positive:
    add     $v1, $v1, $t2
.LDecDCTvlc2_dc_length:
    add     $v1, $v1, $t1
    andi    $at, $v1, 0x10
    beqz    $at, .LDecDCTvlc2_dc_predict
     andi   $v1, $v1, 0xF
    lhu     $t1, 0x0($a0)                   # refill
    addi    $a0, $a0, 0x2
    sllv    $t1, $t1, $v1
    or      $v0, $v0, $t1
.LDecDCTvlc2_dc_predict:
    /* Add the difference to the predictor of this block's component. */
    addi    $at, $t5, -2
    bgtz    $at, .LDecDCTvlc2_dc_y
     add    $t1, $t9, $t0                   # overwritten unless the branch is taken
    beqz    $at, .LDecDCTvlc2_dc_cb
     add    $t1, $t8, $t0                   # overwritten unless the branch is taken
    add     $t1, $t7, $t0                   # block 1, Cr
    bgez    $zero, .LDecDCTvlc2_dc_emit
     add    $t7, $t7, $t0
.LDecDCTvlc2_dc_cb:
    bgez    $zero, .LDecDCTvlc2_dc_emit
     add    $t8, $t8, $t0
.LDecDCTvlc2_dc_y:
    add     $t9, $t9, $t0
.LDecDCTvlc2_dc_emit:
    sll     $t1, $t1, 2                     # DC = predictor * 4,
    andi    $t1, $t1, 0x3FF                 # as a 10-bit field
    or      $t1, $t4, $t1
    addi    $t5, $t5, 1
    addi    $at, $t5, -7
    bnez    $at, .LDecDCTvlc2_dc_limit
     sh     $t1, 0x0($a1)
    bgez    $zero, .LDecDCTvlc2_dc_limit
     addi   $t5, $t5, -6                    # after the fourth Y block comes Cr again

.LDecDCTvlc2_dc_raw:
    xori    $at, $t0, 0x1FF
    beqz    $at, .LDecDCTvlc2_end                    # 0x1FF: end of stream
     addi   $a1, $a1, 0x2
    sll     $v0, $v0, 10
    addi    $v1, $v1, 10
    andi    $at, $v1, 0x10
    beqz    $at, .LDecDCTvlc2_dc_raw_emit
     andi   $v1, $v1, 0xF
    lhu     $t1, 0x0($a0)                   # refill
    addi    $a0, $a0, 0x2
    sllv    $t1, $t1, $v1
    or      $v0, $v0, $t1
.LDecDCTvlc2_dc_raw_emit:
    or      $t0, $t4, $t0
    sh      $t0, 0x0($a1)

.LDecDCTvlc2_dc_limit:
    subu    $at, $a1, $t6
    bgez    $at, .LDecDCTvlc2_suspend                # output limit reached
     addi   $a1, $a1, 0x2                   # a1 = next free halfword

    /*
     * AC codes. The primary table has one 8-byte entry for each value of the next
     * 13 bits: word 0 is the number of bits consumed (low byte) and the first
     * MDEC code (high half); word 1 holds a second and a third code, 0 if absent.
     * A zero word 0 means the code starts with 8 bits that are skipped and the
     * following 9 index the secondary table, whose 4-byte entries have word 0
     * only. 0x7C1F as a code means escape, 0xFE00 ends the block.
     */
.LDecDCTvlc2_ac:
    srl     $t0, $v0, 19                    # next 13 bits
    sll     $t0, $t0, 3
    add     $t0, $t0, $a2
    lw      $t1, 0x0($t0)
    nop
    bnez    $t1, .LDecDCTvlc2_ac_short
     andi   $at, $t1, 0xFF                  # at = bits to consume
    sll     $v0, $v0, 8                     # long code: skip 8 bits
    addi    $v1, $v1, 8
    andi    $at, $v1, 0x10
    beqz    $at, .LDecDCTvlc2_ac_long
     andi   $v1, $v1, 0xF
    lhu     $t0, 0x0($a0)                   # refill
    addi    $a0, $a0, 0x2
    sllv    $t0, $t0, $v1
    or      $v0, $v0, $t0
.LDecDCTvlc2_ac_long:
    srl     $t0, $v0, 23                    # next 9 bits
    sll     $t0, $t0, 2
    add     $t0, $t0, $a3
    lw      $t1, 0x0($t0)
    add     $t3, $zero, $zero               # no second or third code
    bgez    $zero, .LDecDCTvlc2_ac_consume
     andi   $at, $t1, 0xFF
.LDecDCTvlc2_ac_short:
    lw      $t3, 0x4($t0)                   # second and third codes
.LDecDCTvlc2_ac_consume:
    sllv    $v0, $v0, $at
    add     $v1, $v1, $at
    andi    $at, $v1, 0x10
    beqz    $at, .LDecDCTvlc2_ac_emit
     andi   $v1, $v1, 0xF
    lhu     $t0, 0x0($a0)                   # refill
    addi    $a0, $a0, 0x2
    sllv    $t0, $t0, $v1
    or      $v0, $v0, $t0
.LDecDCTvlc2_ac_emit:
    /* Write up to three codes. a1 is left on a 0xFE00, as the DC code expects. */
    srl     $t1, $t1, 16                    # first code
    xori    $at, $t1, 0x7C1F
    beqz    $at, .LDecDCTvlc2_escape
     xori   $at, $t1, 0xFE00
    beqz    $at, .LDecDCTvlc2_dc                     # end of block
     sh     $t1, 0x0($a1)                   # stored whether or not the branch is taken
    beqz    $t3, .LDecDCTvlc2_ac
     addi   $a1, $a1, 0x2
    andi    $t2, $t3, 0xFFFF                # second code
    xori    $at, $t2, 0x7C1F
    beqz    $at, .LDecDCTvlc2_escape
     xori   $at, $t2, 0xFE00
    beqz    $at, .LDecDCTvlc2_dc
     sh     $t2, 0x0($a1)
    srl     $t2, $t3, 16                    # third code
    beqz    $t2, .LDecDCTvlc2_ac
     addi   $a1, $a1, 0x2
    xori    $at, $t2, 0x7C1F
    beqz    $at, .LDecDCTvlc2_escape
     xori   $at, $t2, 0xFE00
    beqz    $at, .LDecDCTvlc2_dc
     sh     $t2, 0x0($a1)
    bgez    $zero, .LDecDCTvlc2_ac
     addi   $a1, $a1, 0x2

.LDecDCTvlc2_escape:
    /* The next 16 bits are the MDEC code itself. */
    srl     $t0, $v0, 16
    sh      $t0, 0x0($a1)
    addi    $a1, $a1, 0x2
    lhu     $t0, 0x0($a0)                   # consume 16 bits: always one refill,
    addi    $a0, $a0, 0x2                   # and v1 does not change
    sll     $v0, $v0, 16
    sllv    $t0, $t0, $v1
    bgez    $zero, .LDecDCTvlc2_ac
     or     $v0, $v0, $t0

.LDecDCTvlc2_end:
    ori     $t0, $zero, 0xFE00
    addi    $v0, $zero, 64
.LDecDCTvlc2_pad:
    sh      $t0, 0x0($a1)                   # 65 halfwords: v0 = 64 down to 0
    addi    $a1, $a1, 0x2
    bnez    $v0, .LDecDCTvlc2_pad
     addi   $v0, $v0, -1
    mfc0    $t1, $12                        # COP0 status register
    nop
    lui     $at, (0x20000 >> 16)            # bit 17 (SwC on the R3000)
    or      $t1, $t1, $at
    mtc0    $t1, $12
    jr      $ra
     add    $v0, $zero, $zero               # return 0: stream finished

.LDecDCTvlc2_suspend:
    lui     $t0, %hi(g_DecDCTvlc2Context)
    addiu   $t0, $t0, %lo(g_DecDCTvlc2Context)
    sw      $a0, 0x0($t0)
    sw      $a1, 0x4($t0)
    sw      $v0, 0x8($t0)
    sw      $v1, 0xC($t0)
    sw      $t4, 0x10($t0)
    sw      $t5, 0x14($t0)
    sw      $t7, 0x18($t0)
    sw      $t8, 0x1C($t0)
    sw      $t9, 0x20($t0)
    jr      $ra
     addi   $v0, $zero, 1                   # return 1: call again with bs == NULL
.size DecDCTvlc2, . - DecDCTvlc2

/*
 * Saved decoder state of DecDCTvlc2: nine words inside .text, written by the code
 * above and read back when bs == NULL.
 */
glabel g_DecDCTvlc2Context
    .word   0       # +0x00 a0: input pointer
    .word   0       # +0x04 a1: output pointer
    .word   0       # +0x08 v0: bit buffer
    .word   0       # +0x0C v1: bits used since the last refill
    .word   0       # +0x10 t4: quantisation scale << 10
    .word   0       # +0x14 t5: block number
    .word   0       # +0x18 t7: Cr DC predictor
    .word   0       # +0x1C t8: Cb DC predictor
    .word   0       # +0x20 t9: Y DC predictor
.size g_DecDCTvlc2Context, . - g_DecDCTvlc2Context
