#include "common.h"
#include "psyq/libcd.h"
#include "psyq/libgte.h"
#include "psyq/libgpu.h"
#include "psyq/libpress.h"
#include "psyq/pc.h"
#include "system/archive.h"
#include "system/memory.h"
#include "system/sound.h"
#include "movie/player.h"

// g_MoviePlayerState; MoviePlayerUpdate only runs while it is positive
#define MOVIE_PLAYER_STATE_STOPPED -1
#define MOVIE_PLAYER_STATE_UNINITIALIZED 0
#define MOVIE_PLAYER_STATE_PLAY_ONCE 1
#define MOVIE_PLAYER_STATE_LOOP 2

// MoviePlayerStart mode bits
#define MOVIE_PLAYER_MODE_CHANNEL_FILTER 1 // play only `channel` of the file's XA audio
#define MOVIE_PLAYER_MODE_NO_XA 2

// g_MoviePlayerFlags: 24-bit pictures, which are 3/2 as wide in VRAM pixels
#define MOVIE_PLAYER_FLAG_RGB24 1

// ArchiveReadFileToBuffer flag the player sets when it reads from the development PC
#define MOVIE_PLAYER_PC_READ_STREAM 0x200

#define MOVIE_PLAYER_SLICE_WIDTH_16BIT 16
#define MOVIE_PLAYER_SLICE_WIDTH_24BIT 24

// A raw XA sector on the PC's copy of the file
#define MOVIE_PLAYER_PC_SECTOR_SIZE 0x920

// Frames before the end at which the volume is faded out, and the fade's length
#define MOVIE_PLAYER_FADE_OUT_LEAD_FRAMES 3
#define MOVIE_PLAYER_FADE_FRAMES 40
#define MOVIE_PLAYER_VOLUME_MAX 0x7FFF

// Updates StGetNext may fail in a row before the read is restarted
#define MOVIE_PLAYER_STALL_LIMIT 2160

typedef struct {
    /* 0x00 */ s32 vlcId;
    /* 0x04 */ u_long* pVlcBuffers[2];
    /* 0x0C */ s32 imageId;
    /* 0x10 */ u16* pImageBuffers[2];
    /* 0x18 */ s32 rectId;
    /* 0x1C */ RECT rect[2];
    /* 0x2C */ s32 sliceId;
    /* 0x30 */ RECT slice[2];
} MoviePlayerDecodeEnv; // Size: 0x40

extern MoviePlayerDecodeEnv g_MoviePlayerDecodeEnv;
extern u_long* g_MoviePlayerSectorHeader;
extern u_long* g_MoviePlayerBitstream;
extern u8 g_MoviePlayerFrameDone;
extern u8 g_MoviePlayerBitstreamMissing;
extern u8 D_801E8960;
extern s8 g_MoviePlayerState;
extern u8 g_MoviePlayerReadFromPc;
extern s32 g_MoviePlayerStartSector;
extern s32 g_MoviePlayerReadMode;
extern u16 g_MoviePlayerFileIndex;
extern u16 g_MoviePlayerChannel;
extern s16 g_MoviePlayerDrawHeight;
extern s32 g_MoviePlayerDecodingFrame;
extern s32 g_MoviePlayerStartFrame;
extern s32 g_MoviePlayerDecodedFrame;
extern u_long* g_MoviePlayerStreamBuffer;
extern MovieFrameCallback g_MoviePlayerFrameCallback;
extern s32 g_MoviePlayerReadFrame;
extern s32 g_MoviePlayerUploadEnabled;
extern s32 g_MoviePlayerDirectoryIndex;
extern s32 g_MoviePlayerEntryIndex;
extern s32 g_MoviePlayerFadeInPending;
extern s32 g_MoviePlayerFadeOutPending;
extern u16 g_MoviePlayerSliceWidth;
extern s32 g_StCdIntrFlag;
extern s32 g_MoviePlayerSkippedFrameCount;
extern s32 g_MoviePlayerNextUploadEnabled;
extern s32 g_MoviePlayerPrevReadFrame;
extern s32 g_MoviePlayerStallCount;

extern s32 g_MovieFieldStepMode;
extern u16 g_MoviePlayerFrameWidth;
extern u16 g_MoviePlayerFrameHeight;
extern u16 g_MoviePlayerMaxWidth;
extern u16 g_MoviePlayerMaxHeight;
extern s32 g_MoviePlayerVlcPending;
extern s32 g_MoviePlayerVlcSliceSize;
extern s32 g_MoviePlayerFlags;
extern s32 g_MoviePlayerEndFrame;
extern u16 g_MovieRequestTotalFrames;

void MoviePlayerDecodeNextFrame(void);
void MoviePlayerStartRead(int fileIndex, int startSector, int channel, int mode, CdlLOC* pLoc);
void MoviePlayerStop(void);

void MoviePlayerOnSliceDecoded(void) {
    RECT rect;
    s16 sliceHeight;
    int i;

    if (!g_MoviePlayerReadFromPc && (g_MoviePlayerFlags & MOVIE_PLAYER_FLAG_RGB24) && g_StCdIntrFlag) {
        StCdInterrupt();
        g_StCdIntrFlag = 0;
    }
    sliceHeight = g_MoviePlayerDecodeEnv.slice[g_MoviePlayerDecodeEnv.sliceId].h;
    if (g_MoviePlayerDrawHeight >= 0 && g_MoviePlayerDrawHeight < sliceHeight) {
        g_MoviePlayerDecodeEnv.slice[g_MoviePlayerDecodeEnv.sliceId].h = g_MoviePlayerDrawHeight;
    }
    if (g_MovieFieldStepMode != 0) {
        rect.y = g_MoviePlayerDecodeEnv.slice[g_MoviePlayerDecodeEnv.sliceId].y;
        rect.w = g_MoviePlayerSliceWidth;
        rect.h = g_MoviePlayerDecodeEnv.slice[g_MoviePlayerDecodeEnv.sliceId].h;
        for (i = 0; i < g_MoviePlayerDecodeEnv.slice[g_MoviePlayerDecodeEnv.sliceId].w / (s16)g_MoviePlayerSliceWidth; i++) {
            rect.x = g_MoviePlayerDecodeEnv.slice[g_MoviePlayerDecodeEnv.sliceId].x;
            g_MoviePlayerDecodeEnv.slice[g_MoviePlayerDecodeEnv.sliceId].x += g_MoviePlayerSliceWidth;
            if (g_MoviePlayerUploadEnabled) {
                LoadImage(&rect, (u_long*)(g_MoviePlayerDecodeEnv.pImageBuffers[g_MoviePlayerDecodeEnv.imageId] +
                                           i * sliceHeight * (s16)g_MoviePlayerSliceWidth));
            }
        }
    } else {
        if (g_MoviePlayerUploadEnabled) {
            LoadImage(&g_MoviePlayerDecodeEnv.slice[g_MoviePlayerDecodeEnv.sliceId],
                (u_long*)g_MoviePlayerDecodeEnv.pImageBuffers[g_MoviePlayerDecodeEnv.imageId]);
        }
        g_MoviePlayerDecodeEnv.slice[g_MoviePlayerDecodeEnv.sliceId].x +=
            g_MoviePlayerDecodeEnv.slice[g_MoviePlayerDecodeEnv.sliceId].w;
    }
    g_MoviePlayerDecodeEnv.slice[g_MoviePlayerDecodeEnv.sliceId].h = sliceHeight;
    g_MoviePlayerDecodeEnv.imageId = 1 - g_MoviePlayerDecodeEnv.imageId;
    if (g_MoviePlayerDecodeEnv.slice[g_MoviePlayerDecodeEnv.sliceId].x >=
        g_MoviePlayerDecodeEnv.rect[g_MoviePlayerDecodeEnv.sliceId].w) {
        if (g_MoviePlayerFrameCallback != NULL) {
            if (g_MoviePlayerFlags & MOVIE_PLAYER_FLAG_RGB24) {
                g_MoviePlayerFrameCallback(g_MoviePlayerDecodingFrame,
                    (u16)(g_MoviePlayerDecodeEnv.rect[g_MoviePlayerDecodeEnv.sliceId].x * 2 / 3),
                    g_MoviePlayerDecodeEnv.rect[g_MoviePlayerDecodeEnv.sliceId].y);
            } else {
                g_MoviePlayerFrameCallback(g_MoviePlayerDecodingFrame,
                    (u16)g_MoviePlayerDecodeEnv.rect[g_MoviePlayerDecodeEnv.sliceId].x,
                    g_MoviePlayerDecodeEnv.rect[g_MoviePlayerDecodeEnv.sliceId].y);
            }
        }
        g_MoviePlayerFrameDone = 1;
        g_MoviePlayerUploadEnabled = g_MoviePlayerNextUploadEnabled;
        g_MoviePlayerDecodedFrame = g_MoviePlayerDecodingFrame;
        g_MoviePlayerDecodeEnv.sliceId = 1 - g_MoviePlayerDecodeEnv.sliceId;
    } else {
        DecDCTout((u_long*)g_MoviePlayerDecodeEnv.pImageBuffers[g_MoviePlayerDecodeEnv.imageId],
            g_MoviePlayerDecodeEnv.slice[g_MoviePlayerDecodeEnv.sliceId].w *
                g_MoviePlayerDecodeEnv.slice[g_MoviePlayerDecodeEnv.sliceId].h / 2);
    }
}

int MoviePlayerInit(u16 width, u16 height, u16 vlcScale, u16 sliceWidth, u16 ringSectors, u16 vlcSize, u16 flags) {
    if (ArchiveGetDebugTable()) {
        g_MoviePlayerReadFromPc = 1;
    } else {
        g_MoviePlayerReadFromPc = 0;
    }
    g_MoviePlayerState = MOVIE_PLAYER_STATE_UNINITIALIZED;
    if (g_MovieFieldStepMode != 0) {
        sliceWidth = width;
    }
    DecDCTReset(0);
    g_MoviePlayerFlags = flags & 3;
    g_MoviePlayerVlcSliceSize = vlcSize;
    g_MoviePlayerDecodeEnv.pVlcBuffers[0] = HeapAlloc(width * height * (vlcScale << 1) / 256, 0);
    g_MoviePlayerDecodeEnv.pVlcBuffers[1] = HeapAlloc(width * height * (vlcScale << 1) / 256, 0);
    if (g_MoviePlayerFlags & MOVIE_PLAYER_FLAG_RGB24) {
        sliceWidth = sliceWidth * 3 / 2;
        width = width * 3 / 2;
    }
    g_MoviePlayerMaxWidth = width;
    g_MoviePlayerMaxHeight = height;
    g_MoviePlayerDecodeEnv.pImageBuffers[0] = HeapAlloc(sliceWidth * height * 2, 0);
    g_MoviePlayerDecodeEnv.pImageBuffers[1] = HeapAlloc(sliceWidth * height * 2, 0);
    setRECT(&g_MoviePlayerDecodeEnv.rect[0], 0, 0, width, height);
    setRECT(&g_MoviePlayerDecodeEnv.rect[1], 0, 0, width, height);
    setRECT(&g_MoviePlayerDecodeEnv.slice[0], 0, 0, sliceWidth, height);
    setRECT(&g_MoviePlayerDecodeEnv.slice[1], 0, 0, sliceWidth, height);
    if (g_MoviePlayerReadFromPc) {
        g_MoviePlayerStreamBuffer = (u_long*)ArchiveAllocStreamFile(ringSectors, 0);
    } else {
        g_MoviePlayerStreamBuffer = HeapAlloc(ringSectors << 11, 0);
        StSetRing(g_MoviePlayerStreamBuffer, ringSectors);
    }
    if (g_MoviePlayerStreamBuffer == NULL) {
        return -1;
    }
    g_MoviePlayerState = MOVIE_PLAYER_STATE_PLAY_ONCE;
    return 0;
}

void MoviePlayerStart(int fileIndex, int startSector, u16 startFrame, u16 endFrame, u16 channel, int mode, u16 loop, u16 x0,
    u16 y0, u16 x1, u16 y1, s16 drawHeight, MovieFrameCallback callback) {
    u_char result[8];
    CdlFILTER filter;

    if (g_MoviePlayerState != MOVIE_PLAYER_STATE_UNINITIALIZED) {
        ArchiveGetArchiveOffsetIndices(&g_MoviePlayerDirectoryIndex, &g_MoviePlayerEntryIndex);
        DecDCToutCallback(MoviePlayerOnSliceDecoded);
        g_MoviePlayerState = loop ? MOVIE_PLAYER_STATE_LOOP : MOVIE_PLAYER_STATE_PLAY_ONCE;
        D_801E8960 = 0;
        g_MoviePlayerDrawHeight = drawHeight;
        g_MoviePlayerFileIndex = fileIndex;
        g_MoviePlayerStartSector = startSector;
        if (g_MoviePlayerReadFromPc) {
            if (mode & MOVIE_PLAYER_MODE_CHANNEL_FILTER) {
                g_MoviePlayerChannel = channel;
                g_MoviePlayerReadMode = MOVIE_PLAYER_PC_READ_STREAM | CdlModeRT | CdlModeSF;
            } else {
                g_MoviePlayerChannel = 1;
                g_MoviePlayerReadMode = MOVIE_PLAYER_PC_READ_STREAM;
            }
            ArchiveClearStreamFileSections();
            g_ArchiveDebugStreamFrameNumber = 0;
            g_MovieRequestTotalFrames = 0;
        } else {
            if (mode & MOVIE_PLAYER_MODE_CHANNEL_FILTER) {
                g_MoviePlayerChannel = channel;
                g_MoviePlayerReadMode = CdlModeStream | CdlModeRT | CdlModeSF;
                filter.file = 1;
                filter.chan = g_MoviePlayerChannel;
                while (CdControlB(CdlSetfilter, (u_char*)&filter, 0) == 0) {
                }
            } else {
                g_MoviePlayerReadMode = CdlModeStream;
            }
            StSetStream(g_MoviePlayerFlags & MOVIE_PLAYER_FLAG_RGB24, startFrame, -1, 0, 0);
        }
        if (mode & MOVIE_PLAYER_MODE_NO_XA) {
            g_MoviePlayerReadMode &= ~CdlModeRT;
        }
        g_MoviePlayerFrameCallback = callback;
        if (g_MoviePlayerFlags & MOVIE_PLAYER_FLAG_RGB24) {
            g_MoviePlayerDecodeEnv.rect[0].x = x0 * 3 / 2;
            g_MoviePlayerDecodeEnv.rect[0].y = y0;
            g_MoviePlayerDecodeEnv.rect[1].x = x1 * 3 / 2;
            g_MoviePlayerDecodeEnv.rect[1].y = y1;
            g_MoviePlayerSliceWidth = MOVIE_PLAYER_SLICE_WIDTH_24BIT;
        } else {
            g_MoviePlayerDecodeEnv.rect[0].x = x0;
            g_MoviePlayerDecodeEnv.rect[0].y = y0;
            g_MoviePlayerDecodeEnv.rect[1].x = x1;
            g_MoviePlayerDecodeEnv.rect[1].y = y1;
            g_MoviePlayerSliceWidth = MOVIE_PLAYER_SLICE_WIDTH_16BIT;
        }
        g_MoviePlayerFrameDone = 1;
        g_MoviePlayerBitstreamMissing = 1;
        g_MoviePlayerDecodedFrame = -1;
        g_MoviePlayerNextUploadEnabled = 1;
        g_MoviePlayerUploadEnabled = 1;
        g_MoviePlayerStartFrame = startFrame;
        g_MoviePlayerDecodeEnv.vlcId = 0;
        g_MoviePlayerDecodeEnv.imageId = 0;
        g_MoviePlayerDecodeEnv.rectId = 0;
        g_MoviePlayerDecodeEnv.sliceId = 0;
        g_MoviePlayerFrameWidth = 0;
        g_MoviePlayerFrameHeight = 0;
        g_MoviePlayerStallCount = 0;
        g_MoviePlayerVlcPending = 0;
        g_MoviePlayerSkippedFrameCount = 0;
        g_MoviePlayerEndFrame = endFrame;
        MoviePlayerStartRead(fileIndex, startSector, g_MoviePlayerChannel, g_MoviePlayerReadMode, NULL);
    }
}

u_long* MoviePlayerGetNextBitstream(u32 endFrame, u_long** ppHeader) {
    u_long* pData;
    StHEADER* pHeader;

    if (g_MoviePlayerReadFromPc) {
        if (ArchiveGetStreamBlock((s32*)&pData, (s32*)&pHeader) != 0) {
            return NULL;
        }
        g_MoviePlayerReadFrame = pHeader->frameCount;
        if (g_MoviePlayerReadFrame >= endFrame) {
            ArchiveStopTransfer(0);
        }
    } else {
        if (StGetNext(&pData, (u_long**)&pHeader) != 0) {
            g_MoviePlayerStallCount++;
            return NULL;
        }
        g_MoviePlayerStallCount = 0;
        g_MoviePlayerPrevReadFrame = g_MoviePlayerReadFrame;
        g_MoviePlayerReadFrame = pHeader->frameCount;
        if (g_MoviePlayerPrevReadFrame + 1 < g_MoviePlayerReadFrame) {
            g_MoviePlayerSkippedFrameCount++;
        }
    }
    if (g_MoviePlayerFrameWidth != pHeader->width || g_MoviePlayerFrameHeight != pHeader->height) {
        g_MoviePlayerFrameWidth = pHeader->width;
        g_MoviePlayerFrameHeight = pHeader->height;
        if (g_MoviePlayerFlags & MOVIE_PLAYER_FLAG_RGB24) {
            g_MoviePlayerDecodeEnv.rect[0].w = g_MoviePlayerDecodeEnv.rect[0].x + g_MoviePlayerFrameWidth * 3 / 2;
            g_MoviePlayerDecodeEnv.rect[1].w = g_MoviePlayerDecodeEnv.rect[1].x + g_MoviePlayerFrameWidth * 3 / 2;
        } else {
            g_MoviePlayerDecodeEnv.rect[0].w = g_MoviePlayerDecodeEnv.rect[0].x + g_MoviePlayerFrameWidth;
            g_MoviePlayerDecodeEnv.rect[1].w = g_MoviePlayerDecodeEnv.rect[1].x + g_MoviePlayerFrameWidth;
        }
        g_MoviePlayerDecodeEnv.rect[0].h = g_MoviePlayerDecodeEnv.rect[0].y + g_MoviePlayerFrameHeight;
        g_MoviePlayerDecodeEnv.rect[1].h = g_MoviePlayerDecodeEnv.rect[1].y + g_MoviePlayerFrameHeight;
        if (g_MoviePlayerFrameHeight > g_MoviePlayerMaxHeight) {
            g_MoviePlayerDecodeEnv.slice[1].h = g_MoviePlayerDecodeEnv.slice[0].h = g_MoviePlayerMaxHeight;
        } else {
            g_MoviePlayerDecodeEnv.slice[1].h = g_MoviePlayerDecodeEnv.slice[0].h = g_MoviePlayerFrameHeight;
        }
    }
    *ppHeader = (u_long*)pHeader;
    return pData;
}

void MoviePlayerDecodeNextFrame(void) {
    if (g_MoviePlayerVlcPending == 0) {
        if (g_MoviePlayerBitstreamMissing == 0) {
            g_MoviePlayerDecodeEnv.slice[g_MoviePlayerDecodeEnv.rectId].x =
                g_MoviePlayerDecodeEnv.rect[g_MoviePlayerDecodeEnv.rectId].x;
            g_MoviePlayerDecodeEnv.slice[g_MoviePlayerDecodeEnv.rectId].y =
                g_MoviePlayerDecodeEnv.rect[g_MoviePlayerDecodeEnv.rectId].y;
            g_MoviePlayerDecodingFrame = g_MoviePlayerReadFrame;
            DecDCTin(g_MoviePlayerDecodeEnv.pVlcBuffers[g_MoviePlayerDecodeEnv.vlcId], g_MoviePlayerFlags);
            DecDCTout((u_long*)g_MoviePlayerDecodeEnv.pImageBuffers[g_MoviePlayerDecodeEnv.imageId],
                g_MoviePlayerDecodeEnv.slice[g_MoviePlayerDecodeEnv.rectId].w *
                    g_MoviePlayerDecodeEnv.slice[g_MoviePlayerDecodeEnv.rectId].h / 2);
            g_MoviePlayerFrameDone = 0;
            g_MoviePlayerDecodeEnv.rectId = 1 - g_MoviePlayerDecodeEnv.rectId;
            g_MoviePlayerDecodeEnv.vlcId = 1 - g_MoviePlayerDecodeEnv.vlcId;
        }
        g_MoviePlayerBitstream = MoviePlayerGetNextBitstream(g_MoviePlayerEndFrame, &g_MoviePlayerSectorHeader);
        if (g_MoviePlayerBitstream == NULL) {
            g_MoviePlayerBitstreamMissing = 1;
            return;
        }
        g_MoviePlayerBitstreamMissing = 0;
        DecDCTvlcSize(g_MoviePlayerVlcSliceSize);
        g_MoviePlayerVlcPending =
            DecDCTvlc(g_MoviePlayerBitstream, g_MoviePlayerDecodeEnv.pVlcBuffers[g_MoviePlayerDecodeEnv.vlcId]);
    } else {
        g_MoviePlayerVlcPending = DecDCTvlc(0, 0);
    }
    if (g_MoviePlayerVlcPending == 0) {
        if (g_MoviePlayerReadFromPc) {
            ArchiveReleaseStreamSection((ArchiveStreamFileSectionHeader*)g_MoviePlayerSectorHeader);
        } else {
            StFreeRing(g_MoviePlayerBitstream);
        }
    }
}

void MoviePlayerUpdate(void) {
    CdlLOC loc;
    CdlLOC* pLoc;
    int frame;

    if (g_MoviePlayerState > MOVIE_PLAYER_STATE_UNINITIALIZED) {
        if (g_MoviePlayerDecodedFrame > g_MoviePlayerStartFrame && g_MoviePlayerFadeInPending) {
            g_MoviePlayerFadeInPending = 0;
            SoundSetCdVolumeWithFade(MOVIE_PLAYER_VOLUME_MAX, MOVIE_PLAYER_FADE_FRAMES);
        }
        if (g_MoviePlayerDecodedFrame >= g_MoviePlayerEndFrame - MOVIE_PLAYER_FADE_OUT_LEAD_FRAMES &&
            g_MoviePlayerFadeOutPending) {
            g_MoviePlayerFadeOutPending = 0;
            SoundSetCdVolumeWithFade(0, MOVIE_PLAYER_FADE_FRAMES);
        }
        if (g_MoviePlayerDecodedFrame >= g_MoviePlayerEndFrame) {
            if (g_MoviePlayerState == MOVIE_PLAYER_STATE_PLAY_ONCE) {
                MoviePlayerStop();
            } else {
                D_801E8960 = 0;
                g_MoviePlayerDecodedFrame = -1;
                MoviePlayerStartRead(
                    g_MoviePlayerFileIndex, g_MoviePlayerStartSector, g_MoviePlayerChannel, g_MoviePlayerReadMode, NULL);
            }
        }
        if (g_MoviePlayerFrameDone || g_MoviePlayerBitstreamMissing || g_MoviePlayerVlcPending) {
            MoviePlayerDecodeNextFrame();
        }
        if (g_MoviePlayerStallCount > MOVIE_PLAYER_STALL_LIMIT) {
            g_MoviePlayerStallCount = 0;
            frame = StGetBackloc(&loc);
            g_ArchiveDebugStreamFrameNumber = frame;
            g_ArchiveReadRetryCount++;
            g_ArchiveCdHaltCompleteCount = CdPosToInt(&loc);
            g_ArchiveCdHaltErrorCount = g_MoviePlayerStartSector;
            if (g_MoviePlayerEndFrame < frame || frame <= 0) {
                pLoc = NULL;
            } else {
                pLoc = &loc;
            }
            g_MoviePlayerDecodedFrame = -1;
            MoviePlayerStartRead(
                g_MoviePlayerFileIndex, g_MoviePlayerStartSector, g_MoviePlayerChannel, g_MoviePlayerReadMode, pLoc);
        }
    }
}

void MoviePlayerStartRead(int fileIndex, int startSector, int channel, int mode, CdlLOC* pLoc) {
    CdlLOC loc;
    int directoryIndex;
    int entryIndex;
    CdlLOC* pSeek;

    SoundSetCdVolumeWithFade(0, 0);
    ArchiveStopTransfer(0);
    ArchiveCdDataSync(0);
    ArchiveGetArchiveOffsetIndices(&directoryIndex, &entryIndex);
    ArchiveSetIndex(g_MoviePlayerDirectoryIndex, g_MoviePlayerEntryIndex);
    g_MoviePlayerFadeInPending = 1;
    g_MoviePlayerFadeOutPending = 1;
    if (g_MoviePlayerReadFromPc) {
        ArchiveReadFileToBuffer(fileIndex, (u8*)g_MoviePlayerStreamBuffer, channel, mode);
        if (mode & CdlModeSF) {
            PClseek(g_ArchiveDebugFileHandle, startSector * MOVIE_PLAYER_PC_SECTOR_SIZE, 0);
        } else {
            PClseek(g_ArchiveDebugFileHandle, startSector << 11, 0);
        }
    } else {
        mode |= CdlModeSpeed;
        CdIntToPos(ArchiveDecodeSector(fileIndex) + startSector, &loc);
        if (pLoc != NULL) {
            pSeek = pLoc;
        } else {
            pSeek = &loc;
        }
        while (CdControlB(CdlSetloc, (u_char*)pSeek, 0) == 0) {
        }
        while (CdRead2(mode) == 0) {
        }
    }
    ArchiveSetIndex(directoryIndex, entryIndex);
}

void MoviePlayerStop(void) {
    SoundSetCdVolumeWithFade(0, 0);
    ArchiveStopTransfer(0);
    DecDCToutCallback(0);
    DecDCTReset(0);
    g_MoviePlayerState = MOVIE_PLAYER_STATE_STOPPED;
    if (g_MoviePlayerReadFromPc) {
        ArchiveClearStreamFileSections();
    } else {
        StUnSetRing();
        while (CdControlB(CdlPause, 0, 0) == 0) {
        }
        ArchiveCdSetMode(CdlModeSpeed | CdlModeSize1);
    }
    ArchiveCdDataSync(0);
}

void MoviePlayerShutdown(void) {
    MoviePlayerStop();
    HeapFree(g_MoviePlayerDecodeEnv.pVlcBuffers[0]);
    HeapFree(g_MoviePlayerDecodeEnv.pVlcBuffers[1]);
    HeapFree(g_MoviePlayerDecodeEnv.pImageBuffers[0]);
    HeapFree(g_MoviePlayerDecodeEnv.pImageBuffers[1]);
    HeapFree(g_MoviePlayerStreamBuffer);
    g_MoviePlayerDecodeEnv.pVlcBuffers[0] = NULL;
    g_MoviePlayerDecodeEnv.pVlcBuffers[1] = NULL;
    g_MoviePlayerDecodeEnv.pImageBuffers[0] = NULL;
    g_MoviePlayerDecodeEnv.pImageBuffers[1] = NULL;
    g_MoviePlayerStreamBuffer = NULL;
}
