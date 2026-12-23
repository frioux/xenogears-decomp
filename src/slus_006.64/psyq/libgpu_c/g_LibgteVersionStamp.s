/*
 * Library version stamp of libgte: eight bytes of data in .text, never executed.
 * It starts with the ASCII letters "Ps"; the meaning of the other six bytes is
 * unknown.
 */
glabel g_LibgteVersionStamp
    .ascii  "Ps"
    .byte   0x09, 0x15
    .byte   0x9C, 0x9F, 0x40, 0x00
.size g_LibgteVersionStamp, . - g_LibgteVersionStamp
