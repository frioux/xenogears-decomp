/*
 * int PCinit(void)
 *
 * Initializes the file server on the development PC, closing any open files.
 * Returns the status the debug stub leaves in v0: 0 on success.
 *
 * Assembly in the original: the request is a `break` instruction (code 0x101)
 * trapped by the dev kit's debug stub.
 */
glabel PCinit
    break   0, 257                              # PCinit request
    jr      $ra
     nop
.size PCinit, . - PCinit
