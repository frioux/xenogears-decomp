/*
 * void* LZSSHeapDecompress(void* pCompressedData, int flags)
 *
 * Allocates a heap block of the expanded size (word 0 of the data) with
 * HeapAlloc(size, flags), expands the data into it with LZSSDecompress and
 * returns the block, or NULL if the allocation fails. LZSSDecompress describes
 * the format.
 *
 * Hand-written: it saves $ra and $a0 below $sp before moving $sp, gives
 * HeapAlloc no separate argument area (the two saved words sit where it would
 * be), passes flags through in $a1 untouched and has no return of its own: it
 * continues into LZSSDecompress, which must follow it.
 */
glabel LZSSHeapDecompress
    sw      $ra, -8($sp)
    sw      $a0, -4($sp)
    addiu   $sp, $sp, -8
    jal     HeapAlloc
     lw     $a0, 0($a0)                     # expanded size
    addiu   $sp, $sp, 8
    lw      $ra, -8($sp)
    addu    $t6, $v0, $zero                 # result if the allocation failed
    beqz    $v0, .LLZSSDecompress_return
     lw     $a0, -4($sp)                    # a0 = compressed data again
    addu    $a1, $v0, $zero                 # a1 = destination; run into LZSSDecompress
.size LZSSHeapDecompress, . - LZSSHeapDecompress
