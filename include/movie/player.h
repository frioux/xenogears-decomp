#ifndef _XENO_MOVIE_PLAYER_H
#define _XENO_MOVIE_PLAYER_H

#include "common.h"
#include "psyq/libcd.h"

// The stream player at 0x801D3538 and up, which the movie overlay and the field both call

typedef void (*MovieFrameCallback)(u16 frame, s32 unused, u16 page);

// MoviePlayerStart mode bits
#define MOVIE_PLAYER_MODE_CHANNEL_FILTER 1 // play only `channel` of the file's XA audio
#define MOVIE_PLAYER_MODE_NO_XA 2

// A raw XA sector on the development PC's copy of a file
#define MOVIE_PLAYER_PC_SECTOR_SIZE 0x920

extern int MoviePlayerInit(u16 width, u16 height, u16 vlcScale, u16 sliceWidth, u16 ringSectors, u16 vlcSize, u16 flags);
extern void MoviePlayerStart(int fileIndex, int startSector, u16 startFrame, u16 endFrame, u16 channel, int mode, u16 loop, u16 x0, u16 y0,
                             u16 x1, u16 y1, s16 drawHeight, MovieFrameCallback callback);
extern void MoviePlayerUpdate(void);
extern void MoviePlayerStop(void);
extern void MoviePlayerShutdown(void);

// PsyQ libcd streaming (movie_player/psyq/libcd/stream.c)
extern void StCdInterrupt(void);
extern u_long StFreeRing(u_long* base);
extern int StGetBackloc(CdlLOC* loc);
extern u_long StGetNext(u_long** addr, u_long** header);
extern void StSetRing(u_long* ringAddr, u_long ringSize);
extern void StSetStream(u_long mode, u_long start_frame, u_long end_frame, void (*func1)(), void (*func2)());
extern void StUnSetRing(void);

extern s32 g_StCdIntrFlag;

// Shared by several units.
extern s32 g_MovieCursorIndex;
extern s32 g_MovieDebugBufferParity;
extern s32 g_MovieHeapDebugEnabled;
extern s32 g_MovieLoopPlayback;
extern s32 g_MoviePadButtons;
extern s32 g_MoviePrevPadButtons;
extern s32 g_MovieStreamArchiveSection;
extern s32 g_MovieStreamFileIndex;
extern s32 g_MovieStreamRgb24;
extern s32 g_MovieTotalFrames;

#endif
