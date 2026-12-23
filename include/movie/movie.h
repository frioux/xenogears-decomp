#ifndef _XENO_MOVIE_H
#define _XENO_MOVIE_H

#include "common.h"
#include "psyq/libgpu.h"

// The debug screen's two double-buffered draw environments. Each one starts 0x18
// bytes before the matching MovieSlot entry (g_MovieStreamSlots); the polygon
// primitives are linked into the first words of the ordering table.
typedef struct {
    /* 0x0 */ DRAWENV drawEnv;
    /* 0x5C */ DISPENV dispEnv;
    /* 0x70 */ u_long ot[0x20];
    /* 0xF0 */ POLY_G4 polyG4[2];
} MovieDrawBuffer; // Size: 0x138

// Debug menu settings for the movie to play.
extern s32 g_MovieStreamChannel;
extern s32 g_MovieStartFrame;
extern s32 g_MovieStartSector;      // sector of g_MovieStartFrame in the file, negative past its end
extern s32 g_MovieStartFrameState;  // 1: frame changed, 2: g_MovieStartSector looked up
extern s32 g_MovieEndFrameState;    // 0: unconfirmed, 1: read from the file, 2: lookup failed
extern s32 g_MovieDrawHeight;       // negative: the whole picture
extern s32 g_MovieIsDebugMenu;
extern s32 g_MovieArchiveDebugTable;

// VSync counts before and after each decode step, interleaved.
extern s32 g_MovieFrameStamps[];
extern s32 g_MovieFrameStampEnds[];

// Last string of main/monitor
extern char g_StrMovieFileSizeDec[];

void MovieMain(void);
void MovieUpdateStreamVerify(void);
void MovieStartStreamCommand(s32 command);
void MovieDiscChangeTest(void);
s32 MovieStepDiscChange(s32 discNumber, s32 step, s32* pResult, s32* pCdResult);
void MovieUpdateDarkPoly(POLY_G4* pPoly0, POLY_G4* pPoly1, s32 x, s32 y, s32 w, s32 h);
void MovieStartStreamRead(void);
void MoviePauseCdDrive(void);
void MovieUpdateGlowPoly(POLY_G4* pPoly0, POLY_G4* pPoly1, s32 x, s32 y, s32 w, s32 h);
s32 MovieUpdatePadCursor(s32 minIndex, s32 maxIndex, s32* pAction);
void MovieFadeAudioOnPadPress(void);
void MovieInitGteState(void);
void MovieBuildViewMatrix(void);
s32 MovieFindFrameSector(s32 nFrame);
void MovieFatCheck(void);
s32 MoviePlayStream(void);

#endif
