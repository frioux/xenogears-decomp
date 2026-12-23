/*
 * void ModelSetEnvMapUvTransform(s16 uShift, s16 vShift, s32 uOffset, s32 vOffset)
 *
 * Sets how ModelDrawEnvMapPolyFT3 turns a rotated vertex normal into texture
 * coordinates: u = (x >> uShift) + uOffset, v = (y >> vShift) + vOffset.
 *
 * It does this by rewriting that function's code. D_800308D0 is a label inside it, and
 * each of its three vertices has an `srl` (shift amount, bits 6..10) followed by an
 * `addiu` (16-bit immediate) for u and again for v. The shift counts are not masked and
 * must be 0..31. The values in the unpatched code are shift 6 and offset 0x40. The
 * instruction cache is not flushed here. Clobbers $a0, $a1, $t0 and $t1.
 *
 * Assembly in the original: it patches instructions, and it uses $t0 and $t1 while $v0
 * and $v1 stay unused.
 */
glabel ModelSetEnvMapUvTransform
    sll     $a0, $a0, 6                     # move uShift into the shamt field
    sll     $a1, $a1, 6                     # same for vShift
    lui     $t0, %hi(D_800308D0)
    addiu   $t0, $t0, %lo(D_800308D0)       # t0 = patch base inside ModelDrawEnvMapPolyFT3
    /* Replace the shift amount of the three u shifts (srl $t0, $t0, n). */
    lh      $t1, 0x30($t0)                  # low half of the instruction
    nop
    andi    $t1, $t1, 0xF83F                # keep rd and funct, clear shamt
    or      $t1, $t1, $a0
    sh      $t1, 0x30($t0)
    lh      $t1, 0x5C($t0)
    nop
    andi    $t1, $t1, 0xF83F
    or      $t1, $t1, $a0
    sh      $t1, 0x5C($t0)
    lh      $t1, 0x7C($t0)
    nop
    andi    $t1, $t1, 0xF83F
    or      $t1, $t1, $a0
    sh      $t1, 0x7C($t0)
    /* The same for the three v shifts (srl $t1, $t1, n). */
    lh      $t1, 0x3C($t0)
    nop
    andi    $t1, $t1, 0xF83F
    or      $t1, $t1, $a1
    sh      $t1, 0x3C($t0)
    lh      $t1, 0x68($t0)
    nop
    andi    $t1, $t1, 0xF83F
    or      $t1, $t1, $a1
    sh      $t1, 0x68($t0)
    lh      $t1, 0x88($t0)
    nop
    andi    $t1, $t1, 0xF83F
    or      $t1, $t1, $a1
    sh      $t1, 0x88($t0)
    /* The offsets are the immediates of the addiu after each shift: u first, then v. */
    sh      $a2, 0x34($t0)
    sh      $a2, 0x60($t0)
    sh      $a2, 0x80($t0)
    sh      $a3, 0x40($t0)
    sh      $a3, 0x6C($t0)
    sh      $a3, 0x8C($t0)
    jr      $ra
     nop
.size ModelSetEnvMapUvTransform, . - ModelSetEnvMapUvTransform
