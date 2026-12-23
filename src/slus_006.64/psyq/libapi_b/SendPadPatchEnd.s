/*
 * End of the SendPadPatch words: _send_pad stops copying at this address. The
 * nops here are alignment padding and are not copied.
 */
glabel SendPadPatchEnd
    nop
.size SendPadPatchEnd, . - SendPadPatchEnd
    nop
    nop
