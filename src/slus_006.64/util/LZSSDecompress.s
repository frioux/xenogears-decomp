/*
 * void* LZSSDecompress(void* pCompressed, void* pDecompressed)
 *
 * Expands LZSS data into pDecompressed and returns pDecompressed (include/
 * declares the result void). pCompressed must be word aligned.
 *
 * Format:
 *   word 0       size of the expanded data in bytes, little-endian
 *   then groups  one flag byte followed by eight items, the flag's bit 0
 *                describing the first item
 *   flag bit 0   literal: one byte, copied to the output
 *   flag bit 1   back-reference: two bytes b0, b1
 *                  offset = b0 | (b1 & 0x0F) << 8    (bytes back from the
 *                                                     current output position)
 *                  length = (b1 >> 4) + 3            (3 to 18)
 *                The bytes are copied one at a time, so a length greater than
 *                the offset repeats the last offset bytes.
 *
 * The output size is tested only before a flag byte: all eight items of a group
 * are always processed, and the groups must end exactly at the stated size.
 *
 * Hand-written: it is entered both as a function and by falling in from
 * LZSSHeapDecompress, which also branches to its return with the result (NULL)
 * already in $t6, and it uses registers in an order the compiler does not.
 */
glabel LZSSDecompress
    lw      $t7, 0($a0)                     # expanded size
    addiu   $a0, $a0, 4
    addu    $t7, $a1, $t7                   # t7 = end of output
    addu    $t6, $a1, $zero                 # t6 = start of output, the result
    lbu     $t8, 0($a0)                     # t8 = flag byte
.LLZSSDecompress_group:
    beq     $a1, $t7, .LLZSSDecompress_return
     addiu  $a0, $a0, 1                     # step past the flag byte
    andi    $t1, $t8, 0x1                   # t1 = flag of the next item
    ori     $t9, $zero, 8                   # t9 = items left in the group
.LLZSSDecompress_item:
    lbu     $t0, 0($a0)                     # literal byte, or b0
    srl     $t8, $t8, 1
    addiu   $t9, $t9, -1
    bnez    $t1, .LLZSSDecompress_match
     addiu  $a0, $a0, 1
    sb      $t0, 0($a1)                     # literal
    addiu   $a1, $a1, 1
    bnez    $t9, .LLZSSDecompress_item
     andi   $t1, $t8, 0x1
    j       .LLZSSDecompress_group
     lbu    $t8, 0($a0)                     # next flag byte
.LLZSSDecompress_match:
    lbu     $t4, 0($a0)                     # b1
    addiu   $a0, $a0, 1
    andi    $t1, $t4, 0xF
    sll     $t1, $t1, 8
    or      $t0, $t0, $t1                   # t0 = offset
    subu    $t1, $a1, $t0                   # t1 = copy source
    srl     $t3, $t4, 4
    addiu   $t3, $t3, 3                     # length
    addu    $t3, $t3, $t1                   # t3 = end of the copy source
.LLZSSDecompress_copy:
    lb      $t0, 0($t1)
    addiu   $t1, $t1, 1
    sb      $t0, 0($a1)
    bne     $t1, $t3, .LLZSSDecompress_copy
     addiu  $a1, $a1, 1
    bnez    $t9, .LLZSSDecompress_item
     andi   $t1, $t8, 0x1
    j       .LLZSSDecompress_group
     lbu    $t8, 0($a0)                     # next flag byte
.LLZSSDecompress_return:
    jr      $ra
     addu   $v0, $t6, $zero
.size LZSSDecompress, . - LZSSDecompress
