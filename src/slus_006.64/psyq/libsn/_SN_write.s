/*
 * int _SN_write(int reserved, int fd, int len, char* buff)
 *
 * Writes len bytes from buff to a file on the development PC in a single request.
 * Returns the number of bytes written, or -1 on failure. reserved is not used
 * (PCwrite passes 0); PCwrite splits large writes into 0x8000-byte calls.
 *
 * Assembly in the original: the request is a `break` instruction (code 0x106)
 * trapped by the dev kit's debug stub, which takes fd, len and buff where they
 * already are (a1-a3) and answers in both v0 and v1.
 */
glabel _SN_write
    break   0, 262                              # PCwrite request
    beqz    $v0, .L_SN_write_done             # v0 = status, 0 on success
     addu   $v0, $v1, $zero                     # return the result in v1
    addiu   $v0, $zero, -0x1                    # failed
.L_SN_write_done:
    jr      $ra
     nop
.size _SN_write, . - _SN_write
