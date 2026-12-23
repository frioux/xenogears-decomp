/*
 * int PClseek(int fd, int offset, int mode)
 *
 * Moves the position of a file on the development PC: mode 0 counts from the
 * start, 1 from the current position, 2 from the end. Returns the new position,
 * or -1 on failure.
 *
 * Assembly in the original: the request is a `break` instruction (code 0x107)
 * trapped by the dev kit's debug stub, which answers in both v0 and v1.
 */
glabel PClseek
    addu    $a3, $a2, $zero                     # a3 = mode
    addu    $a2, $a1, $zero                     # a2 = offset
    addu    $a1, $a0, $zero                     # a1 = fd
    break   0, 263                              # PClseek request
    beqz    $v0, .LPClseek_done             # v0 = status, 0 on success
     addu   $v0, $v1, $zero                     # return the result in v1
    addiu   $v0, $zero, -0x1                    # failed
.LPClseek_done:
    jr      $ra
     nop
.size PClseek, . - PClseek
