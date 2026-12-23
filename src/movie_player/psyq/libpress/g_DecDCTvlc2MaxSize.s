/*
 * u32 g_DecDCTvlc2MaxSize
 *
 * Output limit of one DecDCTvlc2 call, in halfwords. DecDCTvlcSize2 sets it;
 * the initial 0x00FFFFFF is in effect no limit. The word lives in .text.
 */
glabel g_DecDCTvlc2MaxSize
    .word   0x00FFFFFF
.size g_DecDCTvlc2MaxSize, . - g_DecDCTvlc2MaxSize
