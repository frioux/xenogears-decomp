#ifndef _XENO_MOVIE_PLAYER_H
#define _XENO_MOVIE_PLAYER_H

#include "common.h"

// The stream player at 0x801D3538 and up, which the movie overlay and the field both call

typedef void (*MovieFrameCallback)(u16 frame, s32 unused, u16 page);

extern void func_801D3538(int, int, int, int, int, int, u16);
extern void func_801D37CC(int, int, int, int, int, int, u16, int, int, int, int, int, MovieFrameCallback);
extern void func_801D3F7C(void);
extern void func_801D43B0(void);

#endif
