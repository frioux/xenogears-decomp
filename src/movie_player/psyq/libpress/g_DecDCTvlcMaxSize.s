/*
 * u32 g_DecDCTvlcMaxSize
 *
 * Output limit of one DecDCTvlc call, in halfwords. DecDCTvlcSize sets it;
 * the initial 0x00FFFFFF is in effect no limit. The word lives in .text.
 */
glabel g_DecDCTvlcMaxSize
    .word   0x00FFFFFF
.size g_DecDCTvlcMaxSize, . - g_DecDCTvlcMaxSize
