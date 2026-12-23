/*
 * int PCclose(int fd)
 *
 * Closes a file on the development PC. Returns the status the debug stub leaves
 * in v0: 0 on success.
 *
 * Assembly in the original: the request is a `break` instruction (code 0x104)
 * trapped by the dev kit's debug stub, which takes the handle in a1.
 */
glabel PCclose
    addu    $a1, $a0, $zero                     # a1 = fd
    break   0, 260                              # PCclose request
    jr      $ra
     nop
.size PCclose, . - PCclose
