#ifndef _XENO_MOVIE_PLAYER_H
#define _XENO_MOVIE_PLAYER_H

#include "common.h"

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

#endif
