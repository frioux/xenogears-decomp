#include "common.h"
#include "psyq/libcd.h"
#include "psyq/libgte.h"
#include "psyq/libgpu.h"
#include "system/archive.h"
#include "system/controller.h"
#include "movie/movie.h"
#include "main/game.h"
#include "main/main.h"
#include "psyq/libetc.h"
#include "system/sound.h"
#include "movie/player.h"

// Frames the pad is held before it starts repeating every frame; the pause buttons then stop
// the movie after MOVIE_PAUSE_STOP_DELAY_FRAMES, fading the CD out over MOVIE_PAUSE_CD_FADE_FRAMES.
#define MOVIE_PAD_HOLD_LIMIT_FRAMES 90
#define MOVIE_PAUSE_STOP_DELAY_FRAMES 5
#define MOVIE_PAUSE_CD_FADE_FRAMES 10

// g_MoviePlayMode while cross and start stop the movie
#define MOVIE_PLAY_MODE_SKIPPABLE 0
// A movie file of this size is not played
#define MOVIE_STUB_FILE_SIZE 24
// MoviePlayerUpdate calls per displayed frame, in tenths
#define MOVIE_UPDATES_PER_FRAME_TENTHS 30
// Entries of g_MovieFrameStamps and g_MovieFrameStampEnds, interleaved
#define MOVIE_FRAME_STAMP_COUNT 32

extern MATRIX g_MovieViewMatrix;
extern u32 g_MovieCurrentFrame;
extern s32 g_MovieStopCountdown;
extern s32 g_MovieDrawBufferIndex;
extern s32 g_MoviePrevDrawBufferIndex;
extern s32 g_MovieVerticalOffset;
extern u32 g_MoviePlayMode;
extern s32 g_MoviePadHoldFrames;
extern s32 g_MoviePadHoldLimit;
extern s32 g_MovieViewRoll;
extern SVECTOR g_MovieViewAngle;

// The camera and GTE globals are VECTORs and MATRIXes; retail's object still names the interior
// words of a member access (D_80077044, D_800770D0, ...), so objdiff reads under 100% for
// MovieInitGteState and MovieBuildViewMatrix while the linked bytes are identical - check_bin.sh.
extern MATRIX g_MovieColorMatrix;
extern MATRIX g_MovieLightMatrix;
extern MATRIX g_MovieTranslationMatrix;
extern MATRIX g_MovieRotationMatrix;
extern MATRIX g_MovieRotationBaseMatrix;
extern VECTOR g_MoviePrevViewPosition;
extern VECTOR g_MovieViewPosition;
extern VECTOR g_MovieViewTarget;
extern s32 g_MovieStreamFileIndex;

// The stream slot is the 0x138-byte record that starts 0x18 bytes into each of the
// two draw buffers (g_MovieStreamSlots[0] is g_MovieDebugDrawBuffers[0] + 0x18), so
// its two used fields are that buffer's draw-env auto-clear flag and its disp-env
// RGB24 flag.
typedef struct {
    /* 0x0 */ u8 isbg;
    /* 0x1 */ u8 pad1[0x54];
    /* 0x55 */ u8 isrgb24;
    /* 0x56 */ u8 pad56[0xE2];
} MovieSlot; // Size: 0x138

extern MovieSlot g_MovieStreamSlots[2];
extern s32 g_MovieTotalFrames;
extern s32 g_MoviePadButtons;
extern s32 g_MoviePrevPadButtons;
extern s32 g_MovieLoopPlayback;
extern s32 g_MovieStreamRgb24;

void MovieRequestFrame(u16 frameIndex, s32 unused, u16 y);

static const RECT clearRect = { 0, 0, 0x280, 0x200 };

extern s32 g_MovieStreamArchiveSection;
extern s32 g_MovieFieldStepMode;

extern MovieDrawBuffer g_MovieDebugDrawBuffers[];

extern s32 g_MovieStreamStepPaused;

typedef struct {
    /* 0x0   */ u8 pad0[0x90];
    /* 0x90  */ RECT clearRect;
    /* 0x98  */ u8 pad98[0x200];
    /* 0x298 */ RECT moveRect;
    /* 0x2A0 */ u8 pad2A0[0x8];
} MovieRenderLocals; // Size: 0x2A8

void MovieResetPlaybackAndClearScreen(void) {
    long pad[6];
    RECT rect;

    rect = clearRect;
    g_MoviePlayMode = MOVIE_PLAY_MODE_SKIPPABLE;
    g_MoviePadButtons = -1;
    if (g_MovieStreamArchiveSection == MOVIE_SECTION_PICTURE) {
        ArchiveSetIndex(ARCHIVE_DIR_MOVIES, 0);
        if (g_MovieStreamFileIndex >= (s16)ArchiveDecodeSizeAbsolute(2)) {
            return;
        }
        SetDispMask(0);
    } else if (g_MovieStreamArchiveSection == MOVIE_SECTION_PICTURE_ADPCM) {
        ArchiveSetIndex(ARCHIVE_DIR_MOVIES, 1);
        if (g_MovieStreamFileIndex >= (s16)ArchiveDecodeSizeAbsolute(1)) {
            return;
        }
        SetDispMask(0);
    } else if (g_MovieStreamArchiveSection == MOVIE_SECTION_ADPCM) {
        return;
    }
    g_MovieStreamSlots[0].isbg = 0;
    g_MovieStreamSlots[1].isbg = 0;
    if (g_MovieStreamRgb24 != 0) {
        g_MovieDebugDrawBuffers[0].dispEnv.isrgb24 = 1;
        g_MovieDebugDrawBuffers[1].dispEnv.isrgb24 = 1;
    }
    MoviePlayStream();
    VSync(0);
    ClearImage(&rect, 0, 0, 0);
    DrawSync(0);
    VSync(0);
    g_MovieStreamSlots[0].isbg = 1;
    g_MovieStreamSlots[1].isbg = 1;
    if (g_MovieStreamRgb24 != 0) {
        g_MovieDebugDrawBuffers[0].dispEnv.isrgb24 = 0;
        g_MovieDebugDrawBuffers[1].dispEnv.isrgb24 = 0;
    }
}

// non-void: gcc reorg moves the delay-slot fill (li v0,1) differently when the
// function returns void; retail keeps the nop after each branch and the 0x30 frame.
s32 MovieStartStreamWithMode(u8 mode) {
    long pad[6];
    s32 state;

    state = g_MovieStreamArchiveSection;
    g_MoviePlayMode = mode;
    g_MoviePadButtons = -1;
    if (state == MOVIE_SECTION_PICTURE) {
        ArchiveSetIndex(ARCHIVE_DIR_MOVIES, 0);
        if (g_MovieStreamFileIndex >= (s16)ArchiveDecodeSizeAbsolute(2)) {
            return;
        }
    } else if (state == MOVIE_SECTION_PICTURE_ADPCM) {
        ArchiveSetIndex(ARCHIVE_DIR_MOVIES, 1);
        if (g_MovieStreamFileIndex >= (s16)ArchiveDecodeSizeAbsolute(1)) {
            return;
        }
    } else if (state == MOVIE_SECTION_ADPCM) {
        return;
    }
    g_MovieDebugDrawBuffers[0].drawEnv.isbg = 0;
    g_MovieDebugDrawBuffers[1].drawEnv.isbg = 0;
    g_MovieDebugDrawBuffers[0].dispEnv.isrgb24 = 1;
    g_MovieDebugDrawBuffers[1].dispEnv.isrgb24 = 1;
    MoviePlayStream();
}

s32 MoviePlayStream(void) {
    MovieRenderLocals locals;
    s32 state;
    s32 index;
    s32 mode;
    s32 i;
    s32 nCounter;
    s32 stepTenths;
    s32 steps;
    s32 stepCount;
    s32 startTime;
    s32 endTime;
    s32* pStartStamp;
    s32* pEndStamp;
    MovieDrawBuffer* pDrawBuffer;

    state = g_MovieStreamArchiveSection;
    locals.clearRect = clearRect;
    g_MovieStopCountdown = 0;
    g_MovieStreamStepPaused = 0;
    if (state == MOVIE_SECTION_PICTURE) {
        mode = 0;
        index = g_MovieStreamFileIndex + MOVIE_PICTURE_FIRST_FILE;
    } else {
        mode = MOVIE_PLAYER_MODE_CHANNEL_FILTER;
        index = g_MovieStreamFileIndex + MOVIE_PICTURE_ADPCM_FIRST_FILE;
    }
    if (ArchiveDecodeSize(index) == MOVIE_STUB_FILE_SIZE) {
        SetDispMask(1);
        g_MovieRequest.returnGameState = GAME_STATE_KERNEL_MENU;
        return;
    }
    VSync(0);
    ClearImage(&locals.clearRect, 0, 0, 0);
    DrawSync(0);
    VSync(0);
    g_MovieDrawBufferIndex = 0;
    g_MoviePrevDrawBufferIndex = 0;
    MoviePlayerShutdown();
    if (g_MovieDrawHeight > 0) {
        g_MovieVerticalOffset = (MOVIE_SCREEN_HEIGHT - g_MovieDrawHeight) / 2;
    } else {
        g_MovieVerticalOffset = 0;
    }
    MoviePlayerInit(MOVIE_SCREEN_WIDTH, MOVIE_SCREEN_HEIGHT, 0x80, 0x10, 0x20, 0x800, g_MovieStreamRgb24);
    g_MovieFieldStepMode = 0;
    if (g_MovieLoopPlayback != 0) {
        MoviePlayerStart(index, g_MovieStartSector, *(u16*)&g_MovieStartFrame, *(u16*)&g_MovieTotalFrames,
            *(u16*)&g_MovieStreamChannel, mode, 1, 0, *(u16*)&g_MovieVerticalOffset, 0,
            (u16)(*(u16*)&g_MovieVerticalOffset + MOVIE_SCREEN_HEIGHT), *(s16*)&g_MovieDrawHeight, MovieRequestFrame);
    } else {
        MoviePlayerStart(index, g_MovieStartSector, *(u16*)&g_MovieStartFrame, *(u16*)&g_MovieTotalFrames,
            *(u16*)&g_MovieStreamChannel, mode, 0, 0, *(u16*)&g_MovieVerticalOffset, 0,
            (u16)(*(u16*)&g_MovieVerticalOffset + MOVIE_SCREEN_HEIGHT), *(s16*)&g_MovieDrawHeight, MovieRequestFrame);
    }
    stepTenths = MOVIE_UPDATES_PER_FRAME_TENTHS;
    PutDrawEnv(&g_MovieDebugDrawBuffers[g_MovieDrawBufferIndex].drawEnv);
    pDrawBuffer = g_MovieDebugDrawBuffers;
    PutDispEnv(&g_MovieDebugDrawBuffers[g_MovieDrawBufferIndex].dispEnv);
    SetDispMask(1);
    for (;;) {
        if (g_MovieStreamStepPaused == 0) {
            steps = stepTenths / 10;
            i = 0;
            if (steps > 0) {
                stepCount = steps;
                pEndStamp = g_MovieFrameStampEnds;
                pStartStamp = g_MovieFrameStamps;
                nCounter = 1;
                do {
                    startTime = VSync(1);
                    MoviePlayerUpdate();
                    endTime = VSync(1);
                    if (nCounter < MOVIE_FRAME_STAMP_COUNT) {
                        *pStartStamp = startTime;
                        *pEndStamp = endTime;
                    }
                    nCounter += 2;
                    pEndStamp += 2;
                    pStartStamp += 2;
                } while (++i < stepCount);
            }
            stepTenths = stepTenths % 10;
        }
        stepTenths += MOVIE_UPDATES_PER_FRAME_TENTHS;
        MovieFadeAudioOnPadPress();
        GameCheckAndHandleSoftReset();
        VSync(0);
        PutDispEnv(&g_MovieDebugDrawBuffers[g_MoviePrevDrawBufferIndex].dispEnv);
        g_MoviePrevDrawBufferIndex = g_MovieDrawBufferIndex;
        if (g_MovieStopCountdown == 1) {
            break;
        }
        if (g_MovieStopCountdown > 1) {
            g_MovieStopCountdown -= 1;
        }
    }
    MoviePlayerStop();
    if (g_MoviePrevDrawBufferIndex == 0) {
        DrawSync(0);
        VSync(0);
        locals.moveRect.x = 0;
        locals.moveRect.y = MOVIE_SCREEN_HEIGHT;
        locals.moveRect.w = MOVIE_SCREEN_WIDTH * 3 / 2;
        locals.moveRect.h = MOVIE_SCREEN_HEIGHT;
        MoveImage(&locals.moveRect, 0, 0);
        DrawSync(0);
        VSync(0);
        PutDispEnv(&g_MovieDebugDrawBuffers[1].dispEnv);
    }
    return 0;
}

void MovieRequestFrame(u16 frameIndex, s32 unused, u16 y) {
    g_MovieCurrentFrame = frameIndex;
    if (g_MovieFieldStepMode == 1) {
        if (y != g_MovieVerticalOffset) {
            g_MovieDrawBufferIndex = 0;
        } else {
            g_MovieDrawBufferIndex = 1;
        }
    } else if (y != g_MovieVerticalOffset) {
        g_MovieDrawBufferIndex = 0;
        g_MoviePrevDrawBufferIndex = 0;
    } else {
        g_MovieDrawBufferIndex = 1;
        g_MoviePrevDrawBufferIndex = 1;
    }
    if (frameIndex < g_MovieTotalFrames) {
        return;
    }
    if (g_MovieLoopPlayback != 0) {
        return;
    }
    g_MovieStopCountdown = 1;
}

void MovieFadeAudioOnPadPress(void) {
    g_MoviePrevPadButtons = g_MoviePadButtons;
    g_MoviePadButtons = ControllerGetButtonState(0);
    if (g_MoviePrevPadButtons == g_MoviePadButtons) {
        if (g_MoviePrevPadButtons != 0) {
            g_MoviePadHoldFrames++;
            if (g_MoviePadHoldLimit < g_MoviePadHoldFrames) {
                g_MoviePrevPadButtons = 0;
                g_MoviePadHoldLimit = 1;
                g_MoviePadHoldFrames = 0;
            }
        } else {
            g_MoviePadHoldLimit = MOVIE_PAD_HOLD_LIMIT_FRAMES;
            g_MoviePadHoldFrames = 0;
        }
    } else {
        g_MoviePadHoldLimit = MOVIE_PAD_HOLD_LIMIT_FRAMES;
        g_MoviePadHoldFrames = 0;
    }
    if ((g_MoviePrevPadButtons & CTRL_BTN_CROSS) == 0 && (g_MoviePadButtons & CTRL_BTN_CROSS) != 0 && g_MoviePlayMode == MOVIE_PLAY_MODE_SKIPPABLE) {
        SoundSetCdVolumeWithFade(0, MOVIE_PAUSE_CD_FADE_FRAMES);
        g_MovieStopCountdown = MOVIE_PAUSE_STOP_DELAY_FRAMES;
    }
    if ((g_MoviePrevPadButtons & CTRL_BTN_START) == 0 && (g_MoviePadButtons & CTRL_BTN_START) != 0 && g_MoviePlayMode == MOVIE_PLAY_MODE_SKIPPABLE) {
        SoundSetCdVolumeWithFade(0, MOVIE_PAUSE_CD_FADE_FRAMES);
        g_MovieStopCountdown = MOVIE_PAUSE_STOP_DELAY_FRAMES;
    }
}

void MovieInitGteState(void) {
    MATRIX* pColorMatrix;

    SetGeomScreen(0x200);
    SetGeomOffset(0xA0, 0x78);
    pColorMatrix = &g_MovieColorMatrix;

    g_MovieTranslationMatrix.m[0][0] = 0x1000;
    g_MovieTranslationMatrix.m[1][1] = 0x1000;
    g_MovieTranslationMatrix.m[2][2] = 0x1000;
    g_MovieRotationBaseMatrix.m[0][0] = 0x1000;
    g_MovieRotationBaseMatrix.m[1][1] = 0x1000;
    g_MovieRotationBaseMatrix.m[2][2] = 0x1000;

    g_MovieLightMatrix.m[0][0] = 0x93D;
    g_MovieLightMatrix.m[0][1] = -0x93D;
    g_MovieLightMatrix.m[0][2] = -0x93D;

    g_MovieTranslationMatrix.m[0][1] = 0;
    g_MovieTranslationMatrix.m[0][2] = 0;
    g_MovieTranslationMatrix.m[1][0] = 0;
    g_MovieTranslationMatrix.m[1][2] = 0;
    g_MovieTranslationMatrix.m[2][0] = 0;
    g_MovieTranslationMatrix.m[2][1] = 0;
    g_MovieRotationBaseMatrix.m[0][1] = 0;
    g_MovieRotationBaseMatrix.m[0][2] = 0;
    g_MovieRotationBaseMatrix.m[1][0] = 0;
    g_MovieRotationBaseMatrix.m[1][2] = 0;
    g_MovieRotationBaseMatrix.m[2][0] = 0;
    g_MovieRotationBaseMatrix.m[2][1] = 0;
    g_MovieLightMatrix.m[1][0] = 0;
    g_MovieLightMatrix.m[1][1] = 0;
    g_MovieLightMatrix.m[1][2] = 0;
    g_MovieLightMatrix.m[2][0] = 0;
    g_MovieLightMatrix.m[2][1] = 0;
    g_MovieLightMatrix.m[2][2] = 0;

    pColorMatrix->m[0][0] = 0x969;
    pColorMatrix->m[0][1] = 0;
    pColorMatrix->m[0][2] = 0;
    pColorMatrix->m[1][0] = 0x969;
    pColorMatrix->m[1][1] = 0;
    pColorMatrix->m[1][2] = 0;
    pColorMatrix->m[2][0] = 0x969;
    pColorMatrix->m[2][1] = 0;
    pColorMatrix->m[2][2] = 0;

    SetColorMatrix(pColorMatrix);
    SetBackColor(0x60, 0x60, 0x60);
}

void MovieApplyViewMatrix(void) {
    long pad[6];
    MATRIX* pMatrix;

    MovieBuildViewMatrix();
    pMatrix = &g_MovieViewMatrix;
    SetRotMatrix(pMatrix);
    SetTransMatrix(pMatrix);
}

void MovieBuildViewMatrix(void) {
    MATRIX* pRotMatrix;
    s32* pTrans;
    VECTOR* pPos;
    SVECTOR* pAngle;
    s32 dz;
    s32 dx;
    s32 dzSq;
    s32 dxSq;
    s32 dy;

    pPos = &g_MovieViewPosition;
    pAngle = &g_MovieViewAngle;
    dz = pPos->vz - g_MoviePrevViewPosition.vz;
    dzSq = dz * dz;
    dx = pPos->vx - g_MoviePrevViewPosition.vx;
    dxSq = dx * dx;
    dy = pPos->vy - g_MoviePrevViewPosition.vy;
    pAngle->vx = ratan2(dy, SquareRoot0(dzSq + dxSq));
    pAngle->vy = -ratan2(dx, dz);
    pRotMatrix = &g_MovieRotationMatrix;
    RotMatrix(pAngle, pRotMatrix);
    RotMatrixZ(g_MovieViewRoll, pRotMatrix);
    MulMatrix2(&g_MovieRotationBaseMatrix, pRotMatrix);
    pRotMatrix->t[0] = 0;
    pRotMatrix->t[1] = 0;
    pRotMatrix->t[2] = SquareRoot0(dxSq + dy * dy + dzSq);
    pTrans = g_MovieTranslationMatrix.t;
    pTrans[0] = g_MovieViewTarget.vx - pPos->vx;
    pTrans[1] = g_MovieViewTarget.vy - pPos->vy;
    pTrans[2] = g_MovieViewTarget.vz - pPos->vz;
    CompMatrix(pRotMatrix, &g_MovieTranslationMatrix, &g_MovieViewMatrix);
}
