#ifndef _XENO_MOVIE_H
#define _XENO_MOVIE_H

#include "common.h"
#include "psyq/libgpu.h"

// Debug menu settings for the movie to play.
extern s32 g_MovieStreamChannel;
extern s32 g_MovieStartFrame;
extern s32 g_MovieStartSector;      // sector of g_MovieStartFrame in the file, negative past its end
extern s32 g_MovieStartFrameState;  // 1: frame changed, 2: g_MovieStartSector looked up
extern s32 g_MovieEndFrameState;    // 0: unconfirmed, 1: read from the file, 2: lookup failed
extern s32 g_MovieDrawHeight;       // negative: the whole picture
extern s32 g_MovieIsDebugMenu;
extern s32 g_MovieArchiveDebugTable;

// Vsync counts before and after each decode step, interleaved.
extern s32 g_MovieFrameStamps[];
extern s32 g_MovieFrameStampEnds[];

// Stream test screen strings
extern char g_StrMovieCounterHex[];
extern char g_StrMovieDebugNewline[];
extern char g_StrMovieCancelCount[];
extern char g_StrMovieTotalTime[];

// FAT check screen strings
extern char g_StrMovieFatCheckTitle[];
extern char g_StrMovieFatCheckHexLabel[];
extern char g_StrMovieFatCheckDecLabel[];
extern char g_StrMovieNullFileHex[];
extern char g_StrMovieNullFileDec[];
extern char g_StrMovieFileSectorHex[];
extern char g_StrMovieFileSectorDec[];
extern char g_StrMovieDirectoryEntry[];
extern char g_StrMovieFileName[];
extern char g_StrMovieFileSizeHex[];
extern char g_StrMovieFileSizeDec[];

void MovieMain(void);
void MovieUpdateStreamVerify(void);
void MovieStartStreamCommand(s32 command);
void MovieDiscChangeTest(void);
s32 MovieStepDiscChange(s32 discNumber, s32 step, s32* pResult, s32* pCdResult);
void MovieUpdateDarkPoly(POLY_G4* pPoly0, POLY_G4* pPoly1, s32 x, s32 y, s32 w, s32 h);
s32 MovieFindFrameSector(s32 nFrame);
void MovieFatCheck(void);
s32 MoviePlayStream(void);

#endif
