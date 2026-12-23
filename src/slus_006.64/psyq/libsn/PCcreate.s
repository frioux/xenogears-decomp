/*
 * int PCcreate(char* pathname, int mode)
 *
 * Creates a file on the development PC and opens it. Returns the file handle, or
 * -1 on failure. mode is not passed on: the stub always receives 0. (libsn.h
 * calls this function PCcreat.)
 *
 * Assembly in the original: the request is a `break` instruction (code 0x102)
 * trapped by the dev kit's debug stub, which answers in both v0 and v1.
 */
glabel PCcreate
    addu    $a1, $a0, $zero                     # a1 = pathname
    addu    $a2, $zero, $zero                   # a2 = file attribute, always 0
    break   0, 258                              # PCcreat request
    beqz    $v0, .LPCcreate_done             # v0 = status, 0 on success
     addu   $v0, $v1, $zero                     # return the result in v1
    addiu   $v0, $zero, -0x1                    # failed
.LPCcreate_done:
    jr      $ra
     nop
.size PCcreate, . - PCcreate
