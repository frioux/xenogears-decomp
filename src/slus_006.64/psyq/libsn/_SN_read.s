/*
 * int _SN_read(int reserved, int fd, int len, char* buff)
 *
 * Reads up to len bytes from a file on the development PC into buff in a single
 * request. Returns the number of bytes read, or -1 on failure. reserved is not
 * used (PCread passes 0); PCread splits large reads into 0x8000-byte calls.
 *
 * Assembly in the original: the request is a `break` instruction (code 0x105)
 * trapped by the dev kit's debug stub, which takes fd, len and buff where they
 * already are (a1-a3) and answers in both v0 and v1.
 */
glabel _SN_read
    break   0, 261                              # PCread request
    beqz    $v0, .L_SN_read_done             # v0 = status, 0 on success
     addu   $v0, $v1, $zero                     # return the result in v1
    addiu   $v0, $zero, -0x1                    # failed
.L_SN_read_done:
    jr      $ra
     nop
.size _SN_read, . - _SN_read
