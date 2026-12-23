/*
 * int PCopen(char* name, int flags, int perms)
 *
 * Opens a file on the development PC: flags is 0 to read, 1 to write, 2 for both.
 * Returns the file handle, or -1 on failure. perms is ignored.
 *
 * Assembly in the original: the request is a `break` instruction (code 0x103)
 * trapped by the dev kit's debug stub, which answers in both v0 and v1.
 */
glabel PCopen
    addu    $a2, $a1, $zero                     # a2 = flags
    addu    $a1, $a0, $zero                     # a1 = name
    break   0, 259                              # PCopen request
    beqz    $v0, .LPCopen_done             # v0 = status, 0 on success
     addu   $v0, $v1, $zero                     # return the result in v1
    addiu   $v0, $zero, -0x1                    # failed
.LPCopen_done:
    jr      $ra
     nop
.size PCopen, . - PCopen
