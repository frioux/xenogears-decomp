/*
 * void WorldMapEmitGridSprites(u8* pSrc, s32 count, u_long* pOt, POLY_FT4* pPrim)
 *
 * Draws one map tile's upright sprites (billboards). pSrc is count records of 8
 * bytes: s16 x, y, z and an unused halfword. x and z are taken relative to
 * g_WorldMapCameraTarget (>> 12) and wrapped by the map size (tiles * 0x800) into
 * +-0x4000. The point (dx, y, -dz) goes through the view matrix to give the
 * sprite's camera-space position, then the four quad corners are projected around
 * it with the camera-roll matrix.
 *
 * A sprite is kept if the GTE raises no error for corners 0-2, one of them has x
 * in 0..319 and one has y in 0..215, and SZ3 is below 0xE00. It is linked into
 * pOt at SZ3 >> 4, with its clut chosen by the depth cue value IR0 >> 8.
 *
 * The caller (WorldMapDrawGridSprites) sets up the scratchpad:
 *   0x00, 0x08, 0x10, 0x18  quad corner SVECTORs
 *   0x28                    view MATRIX
 *   0x48                    billboard MATRIX (identity rolled against the camera)
 *   0x68                    16 clut ids
 * pPrim points at prebuilt POLY_FT4 packets (0x28 bytes); only the tag, the four
 * screen positions and the clut are written. count must be at least 1. Stops when
 * g_WorldMapSpritePrimWriteIndex, the packets used this frame, reaches 0x200; the
 * index is loaded and stored as a word. Overwrites the GTE rotation and
 * translation.
 *
 * Assembly in the original: it saves $s0/$s1 at 4($sp)/8($sp) of an 8-byte frame,
 * the second of which is in the caller's frame, and a branch targets a delay slot.
 */
glabel WorldMapEmitGridSprites
    addiu   $sp, $sp, -0x8
    sw      $s0, 0x4($sp)
    sw      $s1, 0x8($sp)
    lui     $s1, (0x1F800068 >> 16)         # $s1 = scratchpad base
    lui     $s0, %hi(g_WorldMapSpritePrimWriteIndex) # $s0 = packets used
    lw      $s0, %lo(g_WorldMapSpritePrimWriteIndex)($s0)
    /* $v0, $v1 = camera target x, z; $t0, $t1 = map width and depth. */
    lui     $v0, %hi(g_WorldMapCameraTarget)
    lw      $v0, %lo(g_WorldMapCameraTarget)($v0)
    lui     $v1, %hi(g_WorldMapCameraTarget + 0x8)
    lw      $v1, %lo(g_WorldMapCameraTarget + 0x8)($v1)
    lui     $t0, %hi(g_WorldMapTileColumns)
    lw      $t0, %lo(g_WorldMapTileColumns)($t0)
    lui     $t1, %hi(g_WorldMapTileRows)
    lw      $t1, %lo(g_WorldMapTileRows)($t1)
    sra     $v0, $v0, 12
    sra     $v1, $v1, 12
    sll     $t0, $t0, 11
    sll     $t1, $t1, 11
.LWorldMapEmitGridSprites_loop:
    slti    $t9, $s0, 0x200                 # packet buffer full
    beqz    $t9, .LWorldMapEmitGridSprites_done
     nop
    /* Read the record: $t8 = dx, $t7 = y, $t9 = dz. */
    lw      $t8, 0x0($a0)
    lh      $t9, 0x4($a0)
    sra     $t7, $t8, 16
    sll     $t8, $t8, 16
    sra     $t8, $t8, 16
    subu    $t8, $t8, $v0
    subu    $t9, $t9, $v1
    /* Wrap dx, then dz, to the copy of the map nearest the camera. */
    slti    $t6, $t8, -0x4000
    beqz    $t6, .LWorldMapEmitGridSprites_wrapXHigh
     nop
    addu    $t8, $t8, $t0
.LWorldMapEmitGridSprites_wrapXHigh:
    slti    $t6, $t8, 0x4000
    bnez    $t6, .LWorldMapEmitGridSprites_wrapZLow
     nop
    subu    $t8, $t8, $t0
.LWorldMapEmitGridSprites_wrapZLow:
    slti    $t6, $t9, -0x4000
    beqz    $t6, .LWorldMapEmitGridSprites_wrapZHigh
     nop
    addu    $t9, $t9, $t1
.LWorldMapEmitGridSprites_wrapZHigh:
    slti    $t6, $t9, 0x4000
    bnez    $t6, .LWorldMapEmitGridSprites_transform
     nop
    subu    $t9, $t9, $t1
.LWorldMapEmitGridSprites_transform:
    /* Pack (dx, y, -dz) as an SVECTOR in $t8/$t9. */
    andi    $t8, $t8, 0xFFFF
    sll     $t7, $t7, 16
    or      $t8, $t8, $t7
    negu    $t9, $t9
    andi    $t9, $t9, 0xFFFF
    /* Rotate the point by the view matrix (GTE control 0-4 = rotation). */
    lw      $t4, (0x1F800028 & 0xFFFF)($s1)
    lw      $t5, (0x1F80002C & 0xFFFF)($s1)
    ctc2    $t4, $0
    ctc2    $t5, $1
    lw      $t4, (0x1F800030 & 0xFFFF)($s1)
    lw      $t5, (0x1F800034 & 0xFFFF)($s1)
    lw      $t6, (0x1F800038 & 0xFFFF)($s1)
    ctc2    $t4, $2
    ctc2    $t5, $3
    ctc2    $t6, $4
    mtc2    $t8, $0                         # VXY0
    mtc2    $t9, $1                         # VZ0
    nop
    nop
    MVMVA   1, 0, 0, 3, 0                   # MAC1-MAC3 = view rotation * point
    mfc2    $t7, $25
    mfc2    $t8, $26
    mfc2    $t9, $27
    /* Add the view translation: $t7-$t9 = camera-space position. */
    lw      $t4, (0x1F80003C & 0xFFFF)($s1)
    lw      $t5, (0x1F800040 & 0xFFFF)($s1)
    lw      $t6, (0x1F800044 & 0xFFFF)($s1)
    addu    $t7, $t7, $t4
    addu    $t8, $t8, $t5
    addu    $t9, $t9, $t6
    /* Load the billboard rotation, with that position as translation (5-7). */
    lw      $t4, (0x1F800048 & 0xFFFF)($s1)
    lw      $t5, (0x1F80004C & 0xFFFF)($s1)
    ctc2    $t4, $0
    ctc2    $t5, $1
    lw      $t4, (0x1F800050 & 0xFFFF)($s1)
    lw      $t5, (0x1F800054 & 0xFFFF)($s1)
    lw      $t6, (0x1F800058 & 0xFFFF)($s1)
    ctc2    $t4, $2
    ctc2    $t5, $3
    ctc2    $t6, $4
    ctc2    $t7, $5
    ctc2    $t8, $6
    ctc2    $t9, $7
    /* Project corners 0-2. */
    lwc2    $0, (0x1F800000 & 0xFFFF)($s1)
    lwc2    $1, (0x1F800004 & 0xFFFF)($s1)
    lwc2    $2, (0x1F800008 & 0xFFFF)($s1)
    lwc2    $3, (0x1F80000C & 0xFFFF)($s1)
    lwc2    $4, (0x1F800010 & 0xFFFF)($s1)
    lwc2    $5, (0x1F800014 & 0xFFFF)($s1)
    nop
    nop
    RTPT                                    # project the three corners
    cfc2    $t9, $31                        # FLAG
    mfc2    $t2, $12
    bltz    $t9, .LWorldMapEmitGridSprites_next # bit 31: GTE error
     andi   $t8, $t2, 0xFFFF                # delay slot: x of SXY0
    mfc2    $t3, $13
    mfc2    $t4, $14
    /* One of the three x must be on screen. */
    sltiu   $t7, $t8, 0x140
    bnez    $t7, .LWorldMapEmitGridSprites_clipY
     andi   $t8, $t3, 0xFFFF
    sltiu   $t7, $t8, 0x140
    bnez    $t7, .LWorldMapEmitGridSprites_clipY
     andi   $t8, $t4, 0xFFFF
    sltiu   $t7, $t8, 0x140
    beqz    $t7, .LWorldMapEmitGridSprites_next
.LWorldMapEmitGridSprites_clipY:
    /* And one of the three y (signed, so compared as unsigned). */
     sra    $t8, $t2, 16
    sltiu   $t7, $t8, 0xD8
    bnez    $t7, .LWorldMapEmitGridSprites_onScreen
     sra    $t8, $t3, 16
    sltiu   $t7, $t8, 0xD8
    bnez    $t7, .LWorldMapEmitGridSprites_onScreen
     sra    $t8, $t4, 16
    sltiu   $t7, $t8, 0xD8
    beqz    $t7, .LWorldMapEmitGridSprites_next
     nop
.LWorldMapEmitGridSprites_onScreen:
    mfc2    $t6, $19                        # SZ3
    nop
    sltiu   $t8, $t6, 0xE00
    beqz    $t8, .LWorldMapEmitGridSprites_next
     sra    $t6, $t6, 4                     # delay slot: ordering table index
    /* Project corner 3. */
    lwc2    $0, (0x1F800018 & 0xFFFF)($s1)
    lwc2    $1, (0x1F80001C & 0xFFFF)($s1)
    sll     $t6, $t6, 2
    addu    $t6, $t6, $a2                   # $t6 = ordering table entry
    RTPS                                    # project corner 3
    mfc2    $t5, $14                        # SXY2 = corner 3
    mfc2    $t7, $8                         # IR0, the depth cue value
    lw      $t9, 0x0($t6)                   # old list head
    /* Clamp IR0 to 0xFFF and pick the clut for its level (0-15). */
    sltiu   $t8, $t7, 0x1000
    bnez    $t8, .LWorldMapEmitGridSprites_emit
     nop
    ori     $t7, $zero, 0xFFF
.LWorldMapEmitGridSprites_emit:
    srl     $t7, $t7, 8
    sll     $t7, $t7, 1
    addu    $t7, $t7, $s1
    lhu     $t7, (0x1F800068 & 0xFFFF)($t7)
    /* Fill and link the packet. */
    sw      $t2, 0x8($a3)
    sw      $t3, 0x10($a3)
    sw      $t4, 0x18($a3)
    sw      $t5, 0x20($a3)
    lui     $t8, (0x9000000 >> 16)          # tag length 9 (POLY_FT4)
    or      $t9, $t9, $t8
    lui     $t8, (0xFFFFFF >> 16)
    ori     $t8, $t8, (0xFFFFFF & 0xFFFF)
    and     $t8, $t8, $a3                   # 24-bit packet address
    sw      $t8, 0x0($t6)
    sw      $t9, 0x0($a3)
    sh      $t7, 0xE($a3)                   # clut
    addiu   $a3, $a3, 0x28
    addiu   $s0, $s0, 0x1
.LWorldMapEmitGridSprites_next:
    addiu   $a1, $a1, -0x1
    bnez    $a1, .LWorldMapEmitGridSprites_loop # more records
     addiu  $a0, $a0, 0x8                   # delay slot: next record
.LWorldMapEmitGridSprites_done:
    lui     $at, %hi(g_WorldMapSpritePrimWriteIndex)
    sw      $s0, %lo(g_WorldMapSpritePrimWriteIndex)($at)
    lw      $s1, 0x8($sp)
    lw      $s0, 0x4($sp)
    addiu   $sp, $sp, 0x8
    jr      $ra
     nop
.size WorldMapEmitGridSprites, . - WorldMapEmitGridSprites
