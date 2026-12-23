/*
 * Library version stamp of libapi: eight bytes of data in .text, never executed.
 * It starts with the ASCII letters "Ps"; the meaning of the other six bytes is
 * unknown.
 */
glabel g_LibapiVersionStamp
    .ascii  "Ps"
    .byte   0x00, 0x15
    .byte   0x9C, 0x80, 0x40, 0x00
.size g_LibapiVersionStamp, . - g_LibapiVersionStamp
