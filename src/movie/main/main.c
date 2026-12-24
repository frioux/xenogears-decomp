#include "common.h"
#include "psyq/pc.h"
#include "psyq/libcd.h"
#include "psyq/libgpu.h"
#include "movie/movie.h"
#include "system/archive.h"
#include "system/font.h"
#include "main/game.h"
#include "main/main.h"
#include "psyq/libetc.h"
#include "system/controller.h"
#include "system/memory.h"
#include "system/sound.h"
#include "movie/player.h"
#include "system/memory_map.h"

extern s32 g_MovieRandomSeedA;
extern s32 g_MovieRandomSeedB;

extern MovieDrawBuffer g_MovieDebugDrawBuffers[];
extern MovieDrawBuffer* g_MovieDebugDrawBuffer;
extern s32 g_MovieDebugBufferParity;
extern s32 g_MoviePadButtons;
extern s32 g_MoviePrevPadButtons;
extern s32 g_MovieCursorIndex;
extern s32 g_MovieHeapDebugEnabled;
extern u16 g_MovieRequestTotalFrames;
extern s32 g_MovieStreamSkipCount;
extern s32 g_MovieStreamFileIndex;
extern s32 g_MovieTotalFrames;
extern s32 g_MovieLoopPlayback;
extern s32 g_MovieStreamArchiveSection;
extern s32 g_MovieStreamRgb24;
extern s32 g_MoviePadToggleFlag;
extern s32 MovieStartStreamWithMode(u8 mode);
extern void MovieResetPlaybackAndClearScreen(void);
extern void MovieDebugSectorViewer(void);
extern s32 MovieCheckStreamFileHeader(void);

#define MOVIE_FRAME_MAX 0x1FFF
#define MOVIE_FILE_COUNT 0x40
#define MOVIE_CHANNEL_COUNT 8
#define MOVIE_SECTION_COUNT 3
// The file MovieMain loads into the block it reserves for the stream player
#define MOVIE_PLAYER_OVERLAY_FILE 1
// Frames played when the request does not give a count, and the debug menu's first end frame
#define MOVIE_REQUEST_DEFAULT_FRAME_COUNT 233
#define MOVIE_MENU_DEFAULT_END_FRAME 3200
// Frames a START FRAME / END FRAME step takes while triangle is held
#define MOVIE_MENU_FAST_STEP 32
// Frames the pad is held before the menu cursor starts repeating
#define MOVIE_PAD_REPEAT_DELAY_FRAMES 16

// The items of the movie player's debug menu, in the order they are listed.
#define MOVIE_MENU_TYPE 0
#define MOVIE_MENU_NUMBER 1
#define MOVIE_MENU_START_FRAME 2
#define MOVIE_MENU_END_FRAME 3
#define MOVIE_MENU_CHANNEL 4
#define MOVIE_MENU_SCREEN_MODE 5
#define MOVIE_MENU_SCREEN_DRAW 6
#define MOVIE_MENU_REWIND 7
#define MOVIE_MENU_START 8
#define MOVIE_MENU_MONITOR 9
#define MOVIE_MENU_CD_CHECK 10
#define MOVIE_MENU_FAT_CHECK 11
#define MOVIE_MENU_DISC_CHANGE 12
#define MOVIE_MENU_EXIT 13
#define MOVIE_MENU_ITEM_COUNT 14

extern s32 g_MoviePadRepeatCount;
extern s32 g_MoviePadRepeatDelay;

// The movie overlay's entry point: plays the movie the main executable asked
// for, or runs the movie debug menu.
void MovieMain(void) {
    char name[8] = "trouble";
    MovieDrawBuffer* pNext;
    void* pTop;
    void* pReserved;
    s32 action;
    s32 direction;
    s32 step;
    s32 cursor;
    s32 frame;
    s32 i;

    HeapChangeCurrentUser(HEAP_USER_MASA, 0);
    ArchiveSetIndex(ARCHIVE_DIR_MOVIES, 0);
    SoundSetCdVolumeWithFade(0, 0);
    DrawSync(0);
    VSync(0);
    SetDispMask(0);
    pTop = HeapAlloc(4, 1);
    pReserved = HeapAlloc(((u32)pTop & 0xFFFFFF) - (MOVIE_PLAYER_LOAD_ADDR & 0xFFFFFF) - 8, 1);
    HeapFree(pTop);
    ArchiveReadFileToBuffer(MOVIE_PLAYER_OVERLAY_FILE, pReserved, 0, 0);
    ArchiveCdDataSync(0);
    MoviePlayerInit(0x140, 0x100, 0x80, 0x10, 0x20, 0x800, 3);
    g_MovieArchiveDebugTable = ArchiveGetDebugTable();
    g_MovieHeapDebugEnabled = 0;
    g_MoviePadToggleFlag = 0;
    g_MovieStreamRgb24 = 1;
    g_MovieDrawHeight = -1;
    g_MovieStreamArchiveSection = MOVIE_SECTION_PICTURE_ADPCM;
    g_MovieStreamFileIndex = 0;
    g_MovieStartFrame = 1;
    g_MovieTotalFrames = MOVIE_MENU_DEFAULT_END_FRAME;
    g_MovieStreamChannel = 1;
    g_MovieStartFrameState = MOVIE_START_FRAME_SECTOR_FOUND;
    g_MovieEndFrameState = MOVIE_END_FRAME_UNCONFIRMED;
    g_MovieStartSector = 0;
    g_MovieLoopPlayback = 0;
    SetDefDrawEnv(&g_MovieDebugDrawBuffers[0].drawEnv, 0, 0, 0x140, 0xF0);
    SetDefDispEnv(&g_MovieDebugDrawBuffers[0].dispEnv, 0, 0xF0, 0x140, 0xF0);
    SetDefDrawEnv(&g_MovieDebugDrawBuffers[1].drawEnv, 0, 0xF0, 0x140, 0xF0);
    SetDefDispEnv(&g_MovieDebugDrawBuffers[1].dispEnv, 0, 0, 0x140, 0xF0);
    g_MovieDebugDrawBuffers[0].drawEnv.dtd = 1;
    g_MovieDebugDrawBuffers[0].drawEnv.isbg = 1;
    g_MovieDebugDrawBuffers[1].drawEnv.dtd = 1;
    g_MovieDebugDrawBuffers[1].drawEnv.isbg = 1;
    setRGB0(&g_MovieDebugDrawBuffers[0].drawEnv, 0, 0, 0);
    g_MovieDebugDrawBuffers[0].dispEnv.isinter = 0;
    setRGB0(&g_MovieDebugDrawBuffers[1].drawEnv, 0, 0, 0);
    g_MovieDebugDrawBuffers[1].dispEnv.isinter = 0;
    g_MovieDebugDrawBuffers[0].dispEnv.screen.x = 0;
    g_MovieDebugDrawBuffers[0].dispEnv.screen.y = 0xA;
    g_MovieDebugDrawBuffers[0].dispEnv.screen.w = 0x100;
    g_MovieDebugDrawBuffers[0].dispEnv.screen.h = 0xD8;
    g_MovieDebugDrawBuffers[1].dispEnv.screen.x = 0;
    g_MovieDebugDrawBuffers[1].dispEnv.screen.y = 0xA;
    g_MovieDebugDrawBuffers[1].dispEnv.screen.w = 0x100;
    g_MovieDebugDrawBuffers[1].dispEnv.screen.h = 0xD8;
    g_MovieDebugDrawBuffer = &g_MovieDebugDrawBuffers[0];
    g_MovieDebugBufferParity = 0;
    PutDrawEnv(&g_MovieDebugDrawBuffer->drawEnv);
    PutDispEnv(&g_MovieDebugDrawBuffer->dispEnv);
    if (g_MovieArchiveDebugTable != 0) {
        VSync(2);
        g_MoviePadButtons = ControllerGetButtonState(0);
    } else {
        g_MoviePadButtons = 0;
    }

    if (g_MovieRequest.section != MOVIE_REQUEST_NONE && (g_MoviePadButtons & CTRL_BTN_SELECT) == 0) {
        g_MovieIsDebugMenu = 0;
        g_MovieStreamChannel = 1;
        g_MovieStartFrame = 1;
        g_MovieStreamArchiveSection = g_MovieRequest.section & MOVIE_REQUEST_SECTION_MASK;
        g_MovieStreamFileIndex = g_MovieRequest.file;
        if (g_MovieRequest.section & MOVIE_REQUEST_CUSTOM_LENGTH) {
            g_MovieTotalFrames = g_MovieRequestTotalFrames;
        } else {
            g_MovieTotalFrames = MOVIE_REQUEST_DEFAULT_FRAME_COUNT;
        }
        MovieStartStreamWithMode(g_MovieRequest.streamMode);
        MoviePlayerShutdown();
        HeapFree(pReserved);
        ChangeGameState(g_MovieRequest.returnGameState);
        MainLoop(0);
    }

    MovieInitDarkPoly(&g_MovieDebugDrawBuffers[0].polyG4[0], &g_MovieDebugDrawBuffers[1].polyG4[0], 0, 0, 0, 0);
    MovieInitGlowPoly(&g_MovieDebugDrawBuffers[0].polyG4[1], &g_MovieDebugDrawBuffers[1].polyG4[1], 0, 0, 0, 0);
    FontLoadFont(0x10, 0x10, 0x280, 0xF0, 0x400, 0, 0x280, 0, 0x280, 0x100, NULL);
    g_MovieIsDebugMenu = 1;
    SetDispMask(1);

    while (1) {
        pNext = &g_MovieDebugDrawBuffers[0];
        if (g_MovieDebugDrawBuffer == pNext) {
            pNext = &g_MovieDebugDrawBuffers[1];
        }
        g_MovieDebugDrawBuffer = pNext;
        g_MovieDebugBufferParity = 1 - g_MovieDebugBufferParity;
        ClearOTagR(pNext->ot, ARRAY_COUNT(pNext->ot));
        if (g_MovieArchiveDebugTable == 0) {
            FontPrintf("  [ MOVIE CD-ROM MODE1 DISK %1d ]  \n\n", ArchiveGetDiscNumber());
        } else if (g_MovieArchiveDebugTable == -1) {
            FontPrintf("  [ MOVIE CD-ROM MODE2 DISK %1d ]  \n\n", ArchiveGetDiscNumber());
        } else {
            FontPrintf("  [ MOVIE PC HDD MODE  DISK %1d ]  \n\n", ArchiveGetDiscNumber());
        }
        FontPrintf("    ERROR %2d Sect %2d:%2d FM%3d\n", g_ArchiveReadRetryCount, g_ArchiveCdHaltCompleteCount,
                   g_ArchiveCdHaltErrorCount, g_ArchiveDebugStreamFrameNumber);
        FontPrintf("    LesMem%2d NoMem%2d Skp%3d\n", g_ArchiveCdLessMemoryCount, g_ArchiveCdReadRetryExhaustedCount,
                   g_MovieStreamSkipCount, g_MovieRequestTotalFrames);
        step = 1;
        direction = MovieUpdatePadCursor(0, MOVIE_MENU_ITEM_COUNT - 1, &action);
        if (g_MoviePadButtons & CTRL_BTN_TRIANGLE) {
            step = MOVIE_MENU_FAST_STEP;
        }
        if (g_MoviePadButtons & CTRL_BTN_SQUARE) {
            step <<= 7;
        }
        if (g_MovieCursorIndex == MOVIE_MENU_TYPE && direction != 0) {
            g_MovieStreamArchiveSection += direction;
            if (g_MovieStreamArchiveSection < 0) {
                g_MovieStreamArchiveSection = MOVIE_SECTION_COUNT - 1;
            }
            if (g_MovieStreamArchiveSection >= MOVIE_SECTION_COUNT) {
                g_MovieStreamArchiveSection = 0;
            }
            g_MovieStartFrame = 1;
            g_MovieStartSector = 0;
            g_MovieEndFrameState = MOVIE_END_FRAME_UNCONFIRMED;
            g_MovieStartFrameState = MOVIE_START_FRAME_SECTOR_FOUND;
        }
        if (g_MovieCursorIndex == MOVIE_MENU_NUMBER && direction != 0) {
            g_MovieStreamFileIndex += direction;
            if (g_MovieStreamFileIndex < 0) {
                g_MovieStreamFileIndex = MOVIE_FILE_COUNT - 1;
            }
            if (g_MovieStreamFileIndex >= MOVIE_FILE_COUNT) {
                g_MovieStreamFileIndex = 0;
            }
            g_MovieStartFrame = 1;
            g_MovieStartSector = 0;
            g_MovieEndFrameState = MOVIE_END_FRAME_UNCONFIRMED;
            g_MovieStartFrameState = MOVIE_START_FRAME_SECTOR_FOUND;
        }
        if (g_MovieCursorIndex == MOVIE_MENU_START_FRAME && direction != 0) {
            g_MovieStartFrame += direction * step;
            if (g_MovieStartFrame <= 0) {
                g_MovieStartFrame = 1;
            }
            if (g_MovieStartFrame > MOVIE_FRAME_MAX) {
                g_MovieStartFrame = MOVIE_FRAME_MAX;
            }
            if (g_MovieStartFrame > g_MovieTotalFrames) {
                g_MovieStartFrame = g_MovieTotalFrames;
            }
            g_MovieStartFrameState = MOVIE_START_FRAME_CHANGED;
        }
        if (g_MovieCursorIndex == MOVIE_MENU_START_FRAME && action == MOVIE_PAD_ACTION_CIRCLE && g_MovieStartFrameState == MOVIE_START_FRAME_CHANGED) {
            g_MovieStartSector = MovieFindFrameSector(g_MovieStartFrame);
            if (g_MovieStartFrame >= g_MovieTotalFrames) {
                g_MovieTotalFrames = g_MovieStartFrame;
                g_MovieEndFrameState = MOVIE_END_FRAME_UNCONFIRMED;
            }
            g_MovieStartFrameState = MOVIE_START_FRAME_SECTOR_FOUND;
        }
        if (g_MovieCursorIndex == MOVIE_MENU_END_FRAME && direction != 0) {
            g_MovieTotalFrames += direction * step;
            if (g_MovieTotalFrames <= 0) {
                g_MovieTotalFrames = 1;
            }
            if (g_MovieTotalFrames > MOVIE_FRAME_MAX) {
                g_MovieTotalFrames = MOVIE_FRAME_MAX;
            }
            if (g_MovieTotalFrames < g_MovieStartFrame) {
                g_MovieTotalFrames = g_MovieStartFrame;
            }
            g_MovieEndFrameState = MOVIE_END_FRAME_UNCONFIRMED;
        }
        if (g_MovieCursorIndex == MOVIE_MENU_END_FRAME && action == MOVIE_PAD_ACTION_CIRCLE && g_MovieEndFrameState == MOVIE_END_FRAME_UNCONFIRMED) {
            frame = MovieCheckStreamFileHeader();
            if (frame >= 0) {
                g_MovieTotalFrames = frame;
                g_MovieEndFrameState = MOVIE_END_FRAME_READ;
                if (g_MovieStartFrame >= frame) {
                    g_MovieStartFrame = frame;
                    g_MovieStartFrameState = MOVIE_START_FRAME_CHANGED;
                }
            } else {
                g_MovieEndFrameState = MOVIE_END_FRAME_FAILED;
            }
        }
        if (g_MovieCursorIndex == MOVIE_MENU_CHANNEL && direction != 0) {
            g_MovieStreamChannel += direction;
            if (g_MovieStreamChannel < 0) {
                g_MovieStreamChannel = MOVIE_CHANNEL_COUNT - 1;
            }
            if (g_MovieStreamChannel >= MOVIE_CHANNEL_COUNT) {
                g_MovieStreamChannel = 0;
            }
        }
        if (g_MovieCursorIndex == MOVIE_MENU_SCREEN_MODE && direction != 0) {
            g_MovieStreamRgb24 = 1 - g_MovieStreamRgb24;
        }
        if (g_MovieCursorIndex == MOVIE_MENU_SCREEN_DRAW) {
            if (direction != 0) {
                g_MovieDrawHeight = (direction * step + g_MovieDrawHeight) & 0xFF;
            }
            if (action == MOVIE_PAD_ACTION_CIRCLE) {
                g_MovieDrawHeight = -1;
            }
        }
        if (g_MovieCursorIndex == MOVIE_MENU_REWIND && direction != 0) {
            g_MovieLoopPlayback = 1 - g_MovieLoopPlayback;
        }

        for (i = 0; i < MOVIE_MENU_ITEM_COUNT; i++) {
            if (g_MovieCursorIndex == i) {
                FontPrintf("  >");
            } else {
                FontPrintf("   ");
            }
            switch (i) {
            case MOVIE_MENU_TYPE:
                FontPrintf(" MOVIE TYPE   ");
                if (g_MovieStreamArchiveSection == MOVIE_SECTION_PICTURE) {
                    FontPrintf("PICTURE ONLY\n");
                } else if (g_MovieStreamArchiveSection == MOVIE_SECTION_PICTURE_ADPCM) {
                    FontPrintf("PICTURE+ADPCM\n");
                } else if (g_MovieStreamArchiveSection == MOVIE_SECTION_ADPCM) {
                    FontPrintf("ADPCM ONLY\n");
                }
                break;
            case MOVIE_MENU_NUMBER:
                FontPrintf(" MOVIE NUMBER %4d\n\n", g_MovieStreamFileIndex);
                break;
            case MOVIE_MENU_START_FRAME:
                FontPrintf(" START FRAME  %4d ", g_MovieStartFrame);
                if (g_MovieStartFrameState == MOVIE_START_FRAME_CHANGED) {
                    FontPrintf("SET");
                }
                if (g_MovieStartFrameState == MOVIE_START_FRAME_SECTOR_FOUND) {
                    if (g_MovieStartSector < 0) {
                        FontPrintf("EOF");
                    } else {
                        FontPrintf("+%4dSECT", g_MovieStartSector);
                    }
                }
                FontPrintf("\n");
                break;
            case MOVIE_MENU_END_FRAME:
                FontPrintf(" END   FRAME  %4d ", g_MovieTotalFrames);
                if (g_MovieEndFrameState == MOVIE_END_FRAME_UNCONFIRMED) {
                    FontPrintf("SET");
                }
                if (g_MovieEndFrameState == MOVIE_END_FRAME_FAILED) {
                    FontPrintf("???");
                }
                FontPrintf("\n");
                break;
            case MOVIE_MENU_CHANNEL:
                FontPrintf(" MOVIE CHANNEL %3d\n", g_MovieStreamChannel);
                break;
            case MOVIE_MENU_SCREEN_MODE:
                FontPrintf(" SCREEN MODE  ");
                FontPrintf(g_MovieStreamRgb24 ? "24 BIT COLOR" : "16 BIT COLOR");
                FontPrintf("\n");
                break;
            case MOVIE_MENU_SCREEN_DRAW:
                FontPrintf(" SCREEN DRAW  ");
                if (g_MovieDrawHeight < 0) {
                    FontPrintf("ALL");
                } else {
                    FontPrintf("%3d", g_MovieDrawHeight);
                }
                FontPrintf("\n");
                break;
            case MOVIE_MENU_REWIND:
                FontPrintf(" REWIND       ");
                FontPrintf(g_MovieLoopPlayback ? "ON" : "OFF");
                FontPrintf("\n\n");
                break;
            case MOVIE_MENU_START:
                FontPrintf(" MOVIE START.\n\n");
                break;
            case MOVIE_MENU_MONITOR:
                FontPrintf(" CD-ROM MONITOR.\n\n");
                break;
            case MOVIE_MENU_CD_CHECK:
                FontPrintf(" CD-ROM CHECK.\n");
                break;
            case MOVIE_MENU_FAT_CHECK:
                FontPrintf(" FAT CHECK.\n\n");
                break;
            case MOVIE_MENU_DISC_CHANGE:
                FontPrintf(" [DISC CHANGE.]\n");
                break;
            case MOVIE_MENU_EXIT:
                FontPrintf(" [RETURN TO KERNEL.]\n");
                break;
            }
        }
        if (g_MovieHeapDebugEnabled > 0) {
            HeapDebugDump(1, 0, 6, HEAP_DEBUG_PRINT_TOTAL_FREE_SIZE | HEAP_DEBUG_PRINT_CONTENTS |
                                    HEAP_DEBUG_PRINT_SIZE | HEAP_DEBUG_PRINT_ADDRESS | HEAP_DEBUG_PRINT_NO);
        }
        FontDrawLetters(g_MovieDebugDrawBuffer->ot);
        MovieUpdateDarkPoly((POLY_G4*)g_MovieDebugDrawBuffer->ot, &g_MovieDebugDrawBuffer->polyG4[0], 0x14, 0xC, 0x11C,
                      0xC6);
        MovieUpdateGlowPoly((POLY_G4*)g_MovieDebugDrawBuffer->ot, &g_MovieDebugDrawBuffer->polyG4[1], 0x13, 0xB, 0x11E,
                            0xC8);
        DrawSync(0);
        VSync(0);
        PutDrawEnv(&g_MovieDebugDrawBuffer->drawEnv);
        PutDispEnv(&g_MovieDebugDrawBuffer->dispEnv);
        DrawOTag(&g_MovieDebugDrawBuffer->ot[0x1F]);
        cursor = g_MovieCursorIndex;
        if ((cursor == MOVIE_MENU_TYPE || cursor == MOVIE_MENU_NUMBER || cursor == MOVIE_MENU_CHANNEL ||
             cursor == MOVIE_MENU_SCREEN_MODE || cursor == MOVIE_MENU_REWIND || cursor == MOVIE_MENU_START) &&
            action == MOVIE_PAD_ACTION_CIRCLE) {
            g_ArchiveCdLessMemoryCount = 0;
            g_ArchiveCdReadRetryExhaustedCount = 0;
            g_ArchiveCdHaltCompleteCount = 0;
            g_ArchiveCdHaltErrorCount = 0;
            MovieResetPlaybackAndClearScreen();
            g_MoviePadButtons = -1;
        }
        if (g_MovieCursorIndex == MOVIE_MENU_MONITOR && action == MOVIE_PAD_ACTION_CIRCLE) {
            MovieDebugSectorViewer();
        }
        if (g_MovieCursorIndex == MOVIE_MENU_CD_CHECK && action == MOVIE_PAD_ACTION_CIRCLE) {
            MovieRunDebugScreen();
        }
        if (g_MovieCursorIndex == MOVIE_MENU_FAT_CHECK && action == MOVIE_PAD_ACTION_CIRCLE) {
            MovieFatCheck();
        }
        if (g_MovieCursorIndex == MOVIE_MENU_DISC_CHANGE && action == MOVIE_PAD_ACTION_CIRCLE) {
            MovieDiscChangeTest();
        }
        if (g_MovieCursorIndex == MOVIE_MENU_EXIT && action == MOVIE_PAD_ACTION_CIRCLE) {
            HeapFree(pReserved);
            MainLoop(0);
        }
        g_MovieCursorIndex = cursor;
        GameCheckAndHandleSoftReset();
    }
}

s32 MovieUpdatePadCursor(s32 minIndex, s32 maxIndex, s32* pAction) {
    g_MoviePrevPadButtons = g_MoviePadButtons;
    g_MoviePadButtons = ControllerGetButtonState(0);
    if (g_MoviePrevPadButtons == g_MoviePadButtons) {
        if (g_MoviePrevPadButtons != 0) {
            g_MoviePadRepeatCount++;
            if (g_MoviePadRepeatDelay < g_MoviePadRepeatCount) {
                g_MoviePrevPadButtons = 0;
                g_MoviePadRepeatDelay = 1;
                g_MoviePadRepeatCount = 0;
            }
        } else {
            g_MoviePadRepeatDelay = MOVIE_PAD_REPEAT_DELAY_FRAMES;
            g_MoviePadRepeatCount = 0;
        }
    } else {
        g_MoviePadRepeatDelay = MOVIE_PAD_REPEAT_DELAY_FRAMES;
        g_MoviePadRepeatCount = 0;
    }
    if ((g_MoviePrevPadButtons & CTRL_BTN_UP) == 0 && (g_MoviePadButtons & CTRL_BTN_UP) != 0) {
        if (--g_MovieCursorIndex < minIndex) {
            g_MovieCursorIndex = maxIndex;
        }
    }
    if ((g_MoviePrevPadButtons & CTRL_BTN_DOWN) == 0 && (g_MoviePadButtons & CTRL_BTN_DOWN) != 0) {
        if (++g_MovieCursorIndex > maxIndex) {
            g_MovieCursorIndex = minIndex;
        }
    }
    *pAction = 0;
    if ((g_MoviePrevPadButtons & CTRL_BTN_TRIANGLE) == 0 && (g_MoviePadButtons & CTRL_BTN_TRIANGLE) != 0) {
        *pAction = MOVIE_PAD_ACTION_TRIANGLE;
    }
    if ((g_MoviePrevPadButtons & CTRL_BTN_CIRCLE) == 0 && (g_MoviePadButtons & CTRL_BTN_CIRCLE) != 0) {
        *pAction = MOVIE_PAD_ACTION_CIRCLE;
    }
    if ((g_MoviePrevPadButtons & CTRL_BTN_CROSS) == 0 && (g_MoviePadButtons & CTRL_BTN_CROSS) != 0) {
        *pAction = MOVIE_PAD_ACTION_CROSS;
    }
    if ((g_MoviePrevPadButtons & CTRL_BTN_SQUARE) == 0 && (g_MoviePadButtons & CTRL_BTN_SQUARE) != 0) {
        *pAction = MOVIE_PAD_ACTION_SQUARE;
    }
    if ((g_MoviePrevPadButtons & CTRL_BTN_SELECT) == 0 && (g_MoviePadButtons & CTRL_BTN_SELECT) != 0) {
        g_MoviePadToggleFlag = 1 - g_MoviePadToggleFlag;
    }
    if ((g_MoviePrevPadButtons & CTRL_BTN_START) == 0 && (g_MoviePadButtons & CTRL_BTN_START) != 0) {
        g_MovieHeapDebugEnabled = 1 - g_MovieHeapDebugEnabled;
    }
    if ((g_MoviePrevPadButtons & CTRL_BTN_RIGHT) == 0 && (g_MoviePadButtons & CTRL_BTN_RIGHT) != 0) {
        return 1;
    }
    if ((g_MoviePrevPadButtons & CTRL_BTN_LEFT) == 0 && (g_MoviePadButtons & CTRL_BTN_LEFT) != 0) {
        return -1;
    }
    return 0;
}

s32 MovieGetRandomNumber(void) {
    s32 a;
    s32 b;
    s32 dr;
    s32 dg;
    s32 db;
    s32 r;

    a = g_MovieRandomSeedA * 5 + 1;
    b = g_MovieRandomSeedB * 7 + 3;
    g_MovieRandomSeedA = a;
    g_MovieRandomSeedB = b;
    r = (a ^ b) + 1;
    g_MovieRandomSeedA = r;
    if (r < 0) {
        g_MovieRandomSeedA = -r;
    }
    return g_MovieRandomSeedA;
}
