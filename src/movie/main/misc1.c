#include "common.h"
#include "psyq/pc.h"
#include "psyq/libcd.h"
#include "psyq/libgpu.h"
#include "movie/movie.h"
#include "system/archive.h"
#include "system/font.h"
#include "system/controller.h"
#include "psyq/libetc.h"
#include "system/memory.h"

// .data
extern s32 g_MovieStreamReadErrors;
extern s32 g_MovieVsyncCount;
extern void* g_MovieReadBuffer;
extern s32 g_MovieStreamCommandBefore;
extern s32 g_MovieStreamCommandNow;
extern s32 g_MoviePlayTimeSeconds;
extern s32 g_MoviePlayTimeFrames;
extern s32 g_MovieStreamReadCount[];

extern u_char g_MovieCdControlResult[];
extern s32 g_MovieDarkFadeSteps[];
extern s32 g_MovieDarkFadeDurations[];

typedef struct {
    /* 0x0 */ u_char r;
    /* 0x1 */ u_char g;
    /* 0x2 */ u_char b;
    /* 0x3 */ u_char pad3;
} MovieColour; // Size: 0x4

extern MovieColour g_MovieDarkColours[];
extern MovieColour g_MovieDarkTargetColours[];
extern MovieColour g_MovieGlowColours[];
extern MovieColour g_MovieGlowTargetColours[];
extern s32 g_MovieGlowFadeSteps[];
extern s32 g_MovieGlowFadeDurations[];

extern s32 g_MovieStreamBufferSize;

#define MOVIE_VERIFY_SECTOR 0x40
#define MOVIE_VERIFY_SECTOR_SIZE 0x2000
#define MOVIE_STREAM_STATE_IDLE 0
#define MOVIE_STREAM_STATE_READING 1
#define MOVIE_STREAM_STATE_VERIFYING 2
// The files of the battle directory the stream commands read
#define MOVIE_VERIFY_STREAM_FILE 6
#define MOVIE_VERIFY_FILE 7

// g_MovieStreamMode: how MovieUpdateStream drains the streamed data
#define MOVIE_STREAM_MODE_PAUSE 0 // "Stream Pause"
#define MOVIE_STREAM_MODE_SECTORS 1
#define MOVIE_STREAM_MODE_SECTIONS 2

// g_MovieStreamCommand, by the archive call behind it. Command 4 repeats command 1,
// and the _FLAGGED ones pass 1 where the others pass 0. The commands from
// MOVIE_STREAM_CMD_STREAM_FILE up stream their data.
#define MOVIE_STREAM_CMD_NONE 0
#define MOVIE_STREAM_CMD_READ_SECTOR 1
#define MOVIE_STREAM_CMD_READ_FILE 2
#define MOVIE_STREAM_CMD_READ_QUEUE 3
#define MOVIE_STREAM_CMD_READ_FILE_FLAGGED 5
#define MOVIE_STREAM_CMD_READ_QUEUE_FLAGGED 6
#define MOVIE_STREAM_CMD_IMAGE_STREAM 7
#define MOVIE_STREAM_CMD_IMAGE_STREAM_FLAGGED 8
#define MOVIE_STREAM_CMD_STREAM_FILE 11
#define MOVIE_STREAM_CMD_STREAM_QUEUE 12
#define MOVIE_STREAM_CMD_STREAM_MOVIE 13
// Command counters on the debug screen (0 counts MovieStartStreamRead), and the
// size of g_MovieStreamReadCount
#define MOVIE_STREAM_COUNTERS_SHOWN 13
#define MOVIE_STREAM_COUNTER_SLOTS 16

#define MOVIE_VSYNCS_PER_SECOND 60

// Retail copies this three-byte record to the stack once per iteration and never
// reads it back; the copy is part of the original source.
typedef struct {
    /* 0x0 */ s8 unk0;
    /* 0x1 */ s8 unk1;
    /* 0x2 */ s8 unk2;
} MovieDebugMode; // Size: 0x3

extern MovieDrawBuffer g_MovieDebugDrawBuffers[];
extern MovieDrawBuffer* g_MovieDebugDrawBuffer;
extern s32 g_MovieDebugBufferParity;

static const MovieDebugMode debugMode = { 0, 2, 2 };

extern s32 g_MovieStreamState;
extern s32 g_MovieStreamErrorAddress;
extern s32 g_MovieStreamErrorSize;
extern s32 g_MovieStreamErrorFilePositionCount;
extern s32 g_MovieStreamErrorStreamPositionCount;
extern s32 g_MovieStreamErrorSectionPositionCount;
extern StreamDataQueueEntry* g_MovieStreamQueueData;
extern u32* g_MovieStreamReferenceBuffer;
extern u32* g_MovieStreamVerifyBuffer;
extern u32* g_MovieDebugCounters;
extern s32 g_MovieDebugCounterTotal;
extern void MovieClearFrameBuffer(void);

extern s32 g_MovieStreamCommand;
extern StreamDataQueueEntry* g_MovieStreamSections;
extern u32* g_MovieStreamWritePtr;
extern s32 g_MovieStreamBytesLeft;
extern u32* g_MovieStreamBlock;
extern s32 g_MovieStreamCancelCount;
extern s32 g_MovieStreamMode;
extern s32 g_MovieRandomMode;
extern s32 g_MoviePadButtons;
extern s32 g_MoviePrevPadButtons;
extern s32 g_MovieCursorIndex;
extern s32 g_MovieHeapDebugEnabled;
extern s32 g_MovieStreamSectionIndex;
extern u8 g_MovieStreamReleaseData[];
extern s32 g_MovieStreamReleaseSection;

#define MOVIE_DISC_CHANGE_STEPS 9
#define MOVIE_DISC_CHANGE_NOT_PLAYSTATION 1
#define MOVIE_DISC_CHANGE_NOT_XENOGEARS 2
#define MOVIE_DISC_CHANGE_SAME_DISC 3
#define MOVIE_DISC_CHANGE_RETRY 4

// The record at the head of a movie disc: the letters "DSn", the disc's number
// as a digit, then "_XEN".
typedef struct {
    /* 0x0 */ char signature[3];
    /* 0x3 */ u_char discDigit;
    /* 0x4 */ u32 magic;
    /* 0x8 */ u32 pad8[2];
} MovieDiscHeader; // Size: 0x10

#define MOVIE_DISC_MAGIC 0x4E45585F // "_XEN"
#define MOVIE_DISC_HEADER_SECTOR 0x17
#define MOVIE_DISC_TABLE_SECTOR 0x18
#define MOVIE_DISC_TABLE_SIZE 0x8000
#define MOVIE_DISC_FILE_ID_SECTOR 0x28
#define MOVIE_DISC_FILE_ID_SIZE 0x7A
#define MOVIE_DEBUG_TABLE_SIZE 0x40000
#define MOVIE_DISC_CHANGE_DONE 9

// Matching this body leans on a handful of measured spellings:
// - `SVECTOR sv` and `u32 spare2[6]` are dead locals: `sv` (declared first) moves
//   `mode` to 0x30 and `spare2` moves `action` to 0x50, which is retail's frame.
// - The loop head uses its own variable (pNext); reusing pWork there makes gcc CSE
//   it with the preheader base and clobber s1.
// - The three loop-invariant statements below (isbg, pCounters, pBase) are written
//   INSIDE the loop, in that order: loop.c hoists them into retail's preheader as
//   `li s3,1 / la s4 / move s2`, and the hoisted `1` is what the switch's case 1
//   test compares against. Written before the loop, the `li` keeps its source slot
//   and the switch materialises its own constant instead.
// - `i = 0;` belongs inside the MovieStreamCommand block, after the status
//   FontPrintf: with it before the test, cc1 emits that call's format `la a0`
//   after the argument loads instead of before them.
// - The teardown's RECT stores go through absolute g_MovieDebugDrawBuffers[n]
//   indices (a pointer local makes them base-relative), its SetDef*Env calls go
//   through pBase, and it passes `i = 0xF0` / `i` so gcc does not hoist a sixth
//   loop-invariant 0xF0 into a callee-saved register. The value is dead: the
//   teardown breaks out of the loop.
void MovieRunDebugScreen(void) {
    SVECTOR sv;
    MovieDebugMode mode;
    u32 spare2[6];
    MovieDrawBuffer* pWork;
    MovieDrawBuffer* pBase;
    MovieDrawBuffer* pNext;
    u32* pCounters;
    u32* pCounter;
    s32 i;
    s32 action;
    s32 fileSize;
    s32 playTime;
    s32 hours;
    s32 minutes;
    s32 seconds;
    s32 cursor;
    s32 isbg;

    mode = debugMode;
    ArchiveChangeStreamingFile(0);
    MovieClearFrameBuffer();
    g_MovieReadBuffer = NULL;
    g_MovieStreamMode = MOVIE_STREAM_MODE_SECTORS;
    for (i = MOVIE_STREAM_COUNTER_SLOTS - 1; i >= 0; i--) {
        g_MovieStreamReadCount[i] = 0;
    }

    pWork = &g_MovieDebugDrawBuffers[0];
    SetDefDrawEnv(&pWork->drawEnv, 0, 0, 0x280, 0xF0);
    SetDefDispEnv(&pWork->dispEnv, 0, 0xF0, 0x280, 0xF0);
    SetDefDrawEnv(&pWork[1].drawEnv, 0, 0xF0, 0x280, 0xF0);
    SetDefDispEnv(&pWork[1].dispEnv, 0, 0, 0x280, 0xF0);
    pWork->drawEnv.isbg = 1;
    pWork[1].drawEnv.isbg = 1;
    ArchiveSetIndex(ARCHIVE_DIR_BATTLE, 3);

    while (1) {
        isbg = 1;
        pCounters = g_MovieStreamReadCount;
        pBase = pWork;
        pNext = &g_MovieDebugDrawBuffers[0];
        if (g_MovieDebugDrawBuffer == pNext) {
            pNext = &g_MovieDebugDrawBuffers[1];
        }
        g_MovieDebugDrawBuffer = pNext;
        g_MovieDebugBufferParity = isbg - g_MovieDebugBufferParity;
        ClearOTagR(pNext->ot, ARRAY_COUNT(pNext->ot));
        MovieUpdateStreamVerify();
        MovieUpdatePadCursor(0, 0, &action);
        MovieUpdateStream();

        if (g_MovieRandomMode != 0) {
            FontPrintf("Random Mode\n");
        }
        if (g_MovieStreamMode == MOVIE_STREAM_MODE_PAUSE) {
            FontPrintf("Stream Pause\n");
        }
        FontPrintf("Read %3d Error %3d VSync %8d EC %2d ST %2d ", g_MovieStreamCommand, g_MovieStreamReadErrors, g_MovieVsyncCount,
                   g_ArchiveReadRetryCount, g_ArchiveCdDriveState);
        switch (g_MovieStreamState) {
        case MOVIE_STREAM_STATE_IDLE:
            FontPrintf("Waiting\n");
            break;
        case MOVIE_STREAM_STATE_READING:
            FontPrintf("Reading\n");
            break;
        case MOVIE_STREAM_STATE_VERIFYING:
            FontPrintf("Verifing\n");
            break;
        }
        FontPrintf("C1 %3d C2 %3d C3 %3d C4 %3d C5 %3d C6 %3d C7 %3d C8 %3d C9 %3d\n", g_ArchiveCdReadStartCount, g_ArchiveCdReadCompleteCount,
                   g_ArchiveCdReadStatusErrorCount, g_ArchiveCdDataSectorCompleteCount,
                   g_ArchiveCdDataSectorErrorCount, g_ArchiveCdLessMemoryCount, g_ArchiveCdReadRetryExhaustedCount,
                   g_ArchiveCdHaltCompleteCount, g_ArchiveCdHaltErrorCount);
        fileSize = ArchiveDataSync();
        FontPrintf("RestFile %7d RestSize %7d N1 %4d N2 %4d N3 %4d R%3d D%3d\n", fileSize, ArchiveGetCurFileSize(), g_ArchiveFilePositionErrorCount,
                   g_ArchiveStreamPositionErrors, g_ArchiveStreamSectionPositionErrors, g_ArchiveStreamNextSectionId,
                   g_ArchiveStreamCurSectionId);
        FontPrintf("ErrorAddress %8x ErrorSize %8x N%3d N%3d N%3d\n", g_MovieStreamErrorAddress, g_MovieStreamErrorSize, g_MovieStreamErrorFilePositionCount, g_MovieStreamErrorStreamPositionCount, g_MovieStreamErrorSectionPositionCount);
        FontPrintf("FrdPtr1 %8x FrdPtr2 %8x Buf1 %8x Buf2 %8x\n", g_MovieStreamSections, g_MovieStreamQueueData, g_MovieStreamReferenceBuffer, g_MovieStreamVerifyBuffer);

        if (g_MovieStreamCommand >= MOVIE_STREAM_CMD_STREAM_FILE || g_MovieStreamBytesLeft > 0) {
            FontPrintf("S %8x Adrs %8x Write %8x Rest %8x\n", g_MovieDebugCounters, g_MovieStreamBlock, g_MovieStreamWritePtr,
                       g_MovieStreamBytesLeft);
            i = 0;
            for (; i < 7; i++) {
                FontPrintf("%08x ", g_MovieDebugCounters[i]);
            }
            FontPrintf("\n");
            for (i = 0; i < 7; i++) {
                FontPrintf("%08x ", g_MovieDebugCounters[i + 7]);
            }
            FontPrintf("\n");
            for (i = 0; i < 7; i++) {
                FontPrintf("%08x ", g_MovieDebugCounters[i + 14]);
            }
            FontPrintf("\n");
            for (i = 0; i < 7; i++) {
                FontPrintf("%08x ", g_MovieDebugCounters[i + 21]);
            }
            FontPrintf("\n");
            if (g_MovieStreamSections != NULL) {
                FontPrintf("%08x %08x %08x %08x %08x\n", g_MovieStreamSections[0].pData, g_MovieStreamSections[1].pData,
                           g_MovieStreamSections[2].pData, g_MovieStreamSections[3].pData);
            }
        }

        g_MovieDebugCounterTotal = 0;
        FontPrintf("Cancel%8d\n", g_MovieStreamCancelCount);
        for (i = 0, pCounter = pCounters; i < MOVIE_STREAM_COUNTERS_SHOWN; i++) {
            FontPrintf("CT%1x   %8d", i, *pCounter);
            g_MovieDebugCounterTotal += *pCounter;
            if (g_MovieStreamCommandNow == i) {
                FontPrintf(" NOW");
            }
            if (g_MovieStreamCommandBefore == i) {
                FontPrintf(" BEFORE");
            }
            FontPrintf("\n");
            pCounter++;
        }

        playTime = g_MoviePlayTimeSeconds;
        hours = playTime / 3600;
        minutes = playTime / 60 - hours * 60;
        seconds = playTime % 60;
        FontPrintf("\nTOTAL %8d : Time %3d:%02d:%02d\n", g_MovieDebugCounterTotal, hours, minutes, seconds);
        FontPrintf("\nPUSH START BUTTON TO MENU.");
        if (g_MovieHeapDebugEnabled > 0) {
            HeapDebugDump(1, 0, 6, HEAP_DEBUG_PRINT_TOTAL_FREE_SIZE | HEAP_DEBUG_PRINT_CONTENTS |
                                    HEAP_DEBUG_PRINT_SIZE | HEAP_DEBUG_PRINT_ADDRESS | HEAP_DEBUG_PRINT_NO);
        }

        FontDrawLetters(g_MovieDebugDrawBuffer->ot);
        MovieUpdateDarkPoly((POLY_G4*)g_MovieDebugDrawBuffer->ot, &g_MovieDebugDrawBuffer->polyG4[0], 8, 0xC, 0x270, 0xD8);
        MovieUpdateGlowPoly((POLY_G4*)g_MovieDebugDrawBuffer->ot, &g_MovieDebugDrawBuffer->polyG4[1], 7, 0xB, 0x272, 0xDA);
        DrawSync(0);
        VSync(0);
        PutDrawEnv(&g_MovieDebugDrawBuffer->drawEnv);
        PutDispEnv(&g_MovieDebugDrawBuffer->dispEnv);
        DrawOTag(&g_MovieDebugDrawBuffer->ot[0x1F]);
        cursor = g_MovieCursorIndex;
        if ((g_MoviePrevPadButtons & CTRL_BTN_START) == 0 && (g_MoviePadButtons & CTRL_BTN_START) != 0 &&
            g_MovieStreamCommand == MOVIE_STREAM_CMD_NONE) {
            g_MovieHeapDebugEnabled = 0;
            ArchiveStopTransfer(0);
            ArchiveCdDataSync(0);
            if (g_MovieReadBuffer != NULL) {
                HeapFree(g_MovieReadBuffer);
            }
            g_MovieReadBuffer = NULL;
            if (g_MovieDebugCounters != NULL) {
                HeapFree(g_MovieDebugCounters);
            }
            g_MovieDebugCounters = NULL;
            MovieClearFrameBuffer();
            SetDefDrawEnv(&pBase->drawEnv, 0, 0, 0x140, 0xF0);
            SetDefDispEnv(&pBase->dispEnv, 0, 0xF0, 0x140, 0xF0);
            SetDefDrawEnv(&pBase[1].drawEnv, 0, 0xF0, 0x140, i = 0xF0);
            SetDefDispEnv(&pBase[1].dispEnv, 0, 0, 0x140, i);
            g_MovieDebugDrawBuffers[0].dispEnv.screen.x = 0;
            g_MovieDebugDrawBuffers[0].dispEnv.screen.y = 0xA;
            g_MovieDebugDrawBuffers[0].dispEnv.screen.w = 0x100;
            g_MovieDebugDrawBuffers[0].dispEnv.screen.h = 0xD8;
            g_MovieDebugDrawBuffers[1].dispEnv.screen.x = 0;
            g_MovieDebugDrawBuffers[1].dispEnv.screen.y = 0xA;
            g_MovieDebugDrawBuffers[1].dispEnv.screen.w = 0x100;
            g_MovieDebugDrawBuffers[1].dispEnv.screen.h = 0xD8;
            g_MovieDebugDrawBuffers[0].drawEnv.isbg = isbg;
            g_MovieDebugDrawBuffers[1].drawEnv.isbg = isbg;
            break;
        }
        g_MovieCursorIndex = cursor;
    }
}

void MovieUpdateStream(void) {
    s32 size;
    u32 value;

    if ((g_MoviePrevPadButtons & CTRL_BTN_CIRCLE) == 0 && (g_MoviePadButtons & CTRL_BTN_CIRCLE) != 0) {
        MovieStartStreamCommand(MOVIE_STREAM_CMD_READ_SECTOR);
    }
    if ((g_MoviePrevPadButtons & CTRL_BTN_TRIANGLE) == 0 && (g_MoviePadButtons & CTRL_BTN_TRIANGLE) != 0) {
        MovieStartStreamCommand(MOVIE_STREAM_CMD_READ_FILE);
    }
    if ((g_MoviePrevPadButtons & CTRL_BTN_SQUARE) == 0 && (g_MoviePadButtons & CTRL_BTN_SQUARE) != 0) {
        MovieStartStreamCommand(MOVIE_STREAM_CMD_READ_QUEUE);
    }
    if ((g_MoviePrevPadButtons & CTRL_BTN_CROSS) == 0 && (g_MoviePadButtons & CTRL_BTN_CROSS) != 0) {
        g_MovieStreamCancelCount++;
        ArchiveStopTransfer(0);
    }
    if ((g_MoviePrevPadButtons & CTRL_BTN_UP) == 0 && (g_MoviePadButtons & CTRL_BTN_UP) != 0) {
        MovieStartStreamCommand(MOVIE_STREAM_CMD_IMAGE_STREAM);
    }
    if ((g_MoviePrevPadButtons & CTRL_BTN_DOWN) == 0 && (g_MoviePadButtons & CTRL_BTN_DOWN) != 0) {
        MovieStartStreamCommand(9);
    }
    if ((g_MoviePrevPadButtons & CTRL_BTN_R1) == 0 && (g_MoviePadButtons & CTRL_BTN_R1) != 0) {
        g_MovieStreamMode = 1 - g_MovieStreamMode;
    }
    if ((g_MoviePrevPadButtons & CTRL_BTN_L1) == 0 && (g_MoviePadButtons & CTRL_BTN_L1) != 0 && g_MovieStreamCommand < MOVIE_STREAM_CMD_STREAM_FILE) {
        MovieStartStreamRead();
    }

    if (g_MovieStreamMode == MOVIE_STREAM_MODE_SECTORS) {
        g_MovieStreamBlock = ArchiveReadStreamSector();
        if (g_MovieStreamBlock != 0) {
            if (g_MovieStreamBytesLeft >= CD_SECTOR_SIZE + 1) {
                for (size = 0; size < CD_SECTOR_SIZE / 4; size++) {
                    *g_MovieStreamWritePtr++ = g_MovieStreamBlock[size];
                }
            } else {
                for (size = 0; size < g_MovieStreamBytesLeft / 4; size++) {
                    *g_MovieStreamWritePtr++ = g_MovieStreamBlock[size];
                }
            }
            g_MovieStreamBytesLeft -= CD_SECTOR_SIZE;
            if (g_MovieStreamBytesLeft <= 0) {
                if (g_MovieStreamCommand == MOVIE_STREAM_CMD_STREAM_QUEUE) {
                    g_MovieStreamSectionIndex++;
                    size = g_MovieStreamSections[g_MovieStreamSectionIndex].archiveIndex;
                    if (size != 0) {
                        g_MovieStreamBytesLeft = ArchiveDecodeAlignedSize(size);
                    }
                    g_MovieStreamWritePtr = (u32*)g_MovieStreamSections[g_MovieStreamSectionIndex].pData;
                }
            }
            ArchiveReleaseStreamBlock(g_MovieStreamBlock);
        }
    }
    if (g_MovieStreamMode == MOVIE_STREAM_MODE_SECTIONS) {
        if (ArchiveGetStreamBlock(g_MovieStreamReleaseData, &g_MovieStreamReleaseSection) == 0) {
            ArchiveReleaseStreamSection((ArchiveStreamFileSectionHeader *)g_MovieStreamReleaseSection);
        }
    }

    if ((g_MoviePrevPadButtons & CTRL_BTN_RIGHT) == 0 && (g_MoviePadButtons & CTRL_BTN_RIGHT) != 0) {
        MovieStartStreamCommand(MOVIE_STREAM_CMD_STREAM_FILE);
    }
    if ((g_MoviePrevPadButtons & CTRL_BTN_LEFT) == 0 && (g_MoviePadButtons & CTRL_BTN_LEFT) != 0) {
        MovieStartStreamCommand(MOVIE_STREAM_CMD_STREAM_MOVIE);
    }
    if (g_MovieRandomMode != 0) {
        value = MovieGetRandomNumber() & 0xFF;
        if (value == 0) {
            if (g_MovieStreamCommand < MOVIE_STREAM_CMD_STREAM_FILE) {
                MovieStartStreamRead();
            }
        }
        if (value - 1 < MOVIE_STREAM_CMD_STREAM_QUEUE) {
            MovieStartStreamCommand(value);
        }
    }
    if ((g_MoviePrevPadButtons & CTRL_BTN_SELECT) == 0 && (g_MoviePadButtons & CTRL_BTN_SELECT) != 0) {
        g_MovieRandomMode = 1 - g_MovieRandomMode;
    }
}

// Starts the archive read that the current stream command asks for once the
// drive is idle, then, when that read finishes, compares it with the reference.
void MovieUpdateStreamVerify(void) {
    u32* pBuffer;
    s32 size;
    u32* pRead;
    u32* pExpected;
    s32 i;
    s32 j;

    if (g_MovieStreamState != MOVIE_STREAM_STATE_IDLE) {
        if (ArchiveDataSync() == 0 && g_MovieStreamState == MOVIE_STREAM_STATE_READING) {
            g_MovieStreamState = MOVIE_STREAM_STATE_VERIFYING;
            switch (g_MovieStreamCommand) {
            case MOVIE_STREAM_CMD_READ_SECTOR:
                g_MovieStreamBufferSize = MOVIE_VERIFY_SECTOR_SIZE;
                pBuffer = HeapAlloc(MOVIE_VERIFY_SECTOR_SIZE, 0);
                g_MovieStreamVerifyBuffer = pBuffer;
                for (i = 0; i < g_MovieStreamBufferSize / 4; i++) {
                    pBuffer[i] = -1;
                }
                ArchiveReadFileFromCdSector(MOVIE_VERIFY_SECTOR, g_MovieStreamVerifyBuffer, g_MovieStreamBufferSize,
                                            0, 0);
                break;
            case MOVIE_STREAM_CMD_READ_FILE:
                g_MovieStreamBufferSize = ArchiveDecodeAlignedSize(MOVIE_VERIFY_FILE);
                pBuffer = HeapAlloc(g_MovieStreamBufferSize, 0);
                g_MovieStreamVerifyBuffer = pBuffer;
                for (i = 0; i < g_MovieStreamBufferSize / 4; i++) {
                    pBuffer[i] = -1;
                }
                ArchiveReadFileToBuffer(MOVIE_VERIFY_FILE, g_MovieStreamVerifyBuffer, 0, 0);
                break;
            case MOVIE_STREAM_CMD_READ_QUEUE:
            case MOVIE_STREAM_CMD_STREAM_QUEUE:
                g_MovieStreamQueueData = ArchiveStreamAllocQueueData(2, 0);
                if (g_MovieStreamQueueData != 0) {
                    for (j = 0; (size = g_MovieStreamQueueData[j].archiveIndex) > 0; j++) {
                        pRead = (u32*)g_MovieStreamQueueData[j].pData;
                        g_MovieStreamBufferSize = ArchiveDecodeAlignedSize(size);
                        for (i = 0; i < g_MovieStreamBufferSize / 4; i++) {
                            pRead[i] = -1;
                        }
                    }
                    ArchiveStartStreamQueue(g_MovieStreamQueueData, 0, 0);
                } else {
                    g_MovieStreamState = MOVIE_STREAM_STATE_IDLE;
                    g_MovieStreamCommand = MOVIE_STREAM_CMD_NONE;
                }
                break;
            case 4:
                g_MovieStreamBufferSize = MOVIE_VERIFY_SECTOR_SIZE;
                pBuffer = HeapAlloc(MOVIE_VERIFY_SECTOR_SIZE, 0);
                g_MovieStreamVerifyBuffer = pBuffer;
                for (i = 0; i < g_MovieStreamBufferSize / 4; i++) {
                    pBuffer[i] = -1;
                }
                ArchiveReadFileFromCdSector(MOVIE_VERIFY_SECTOR, g_MovieStreamVerifyBuffer, g_MovieStreamBufferSize,
                                            0, 0);
                break;
            case MOVIE_STREAM_CMD_READ_FILE_FLAGGED:
                g_MovieStreamBufferSize = ArchiveDecodeAlignedSize(MOVIE_VERIFY_FILE);
                pBuffer = HeapAlloc(g_MovieStreamBufferSize, 0);
                g_MovieStreamVerifyBuffer = pBuffer;
                for (i = 0; i < g_MovieStreamBufferSize / 4; i++) {
                    pBuffer[i] = -1;
                }
                ArchiveReadFileToBuffer(MOVIE_VERIFY_FILE, g_MovieStreamVerifyBuffer, 1, 0);
                break;
            case MOVIE_STREAM_CMD_READ_QUEUE_FLAGGED:
                g_MovieStreamQueueData = ArchiveStreamAllocQueueData(2, 0);
                if (g_MovieStreamQueueData != 0) {
                    for (j = 0; (size = g_MovieStreamQueueData[j].archiveIndex) > 0; j++) {
                        pRead = (u32*)g_MovieStreamQueueData[j].pData;
                        g_MovieStreamBufferSize = ArchiveDecodeAlignedSize(size);
                        for (i = 0; i < g_MovieStreamBufferSize / 4; i++) {
                            pRead[i] = -1;
                        }
                    }
                    ArchiveStartStreamQueue(g_MovieStreamQueueData, 1, 0);
                } else {
                    g_MovieStreamState = MOVIE_STREAM_STATE_IDLE;
                    g_MovieStreamCommand = MOVIE_STREAM_CMD_NONE;
                }
                break;
            case MOVIE_STREAM_CMD_IMAGE_STREAM:
            case MOVIE_STREAM_CMD_IMAGE_STREAM_FLAGGED:
                g_MovieStreamState = MOVIE_STREAM_STATE_IDLE;
                g_MovieStreamCommand = MOVIE_STREAM_CMD_NONE;
                break;
            case MOVIE_STREAM_CMD_STREAM_FILE:
                g_MovieStreamBufferSize = ArchiveDecodeAlignedSize(MOVIE_VERIFY_STREAM_FILE);
                pBuffer = HeapAlloc(g_MovieStreamBufferSize, 0);
                g_MovieStreamVerifyBuffer = pBuffer;
                for (i = 0; i < g_MovieStreamBufferSize / 4; i++) {
                    pBuffer[i] = -1;
                }
                ArchiveReadFileToBuffer(MOVIE_VERIFY_STREAM_FILE, g_MovieStreamVerifyBuffer, 0, 0);
                break;
            }
        }
        if (ArchiveDataSync() == 0 && g_MovieStreamState == MOVIE_STREAM_STATE_VERIFYING) {
            g_MovieStreamState = MOVIE_STREAM_STATE_IDLE;
            switch (g_MovieStreamCommand) {
            case MOVIE_STREAM_CMD_READ_SECTOR:
            case 4:
                for (i = 0; i < MOVIE_VERIFY_SECTOR_SIZE / 4; i++) {
                    if (g_MovieStreamReferenceBuffer[i] != g_MovieStreamVerifyBuffer[i]) {
                        if (g_MovieStreamReadErrors == 0) {
                            g_MovieStreamErrorAddress = i * 4;
                            g_MovieStreamErrorSize = MOVIE_VERIFY_SECTOR_SIZE;
                            g_MovieStreamErrorFilePositionCount = g_ArchiveFilePositionErrorCount;
                            g_MovieStreamErrorStreamPositionCount = g_ArchiveStreamPositionErrors;
                            g_MovieStreamErrorSectionPositionCount = g_ArchiveStreamSectionPositionErrors;
                        }
                        g_MovieStreamReadErrors++;
                        break;
                    }
                }
                HeapFree(g_MovieStreamReferenceBuffer);
                HeapFree(g_MovieStreamVerifyBuffer);
                g_MovieStreamState = MOVIE_STREAM_STATE_IDLE;
                break;
            case MOVIE_STREAM_CMD_READ_FILE:
            case MOVIE_STREAM_CMD_READ_FILE_FLAGGED:
                g_MovieStreamBufferSize = ArchiveDecodeAlignedSize(MOVIE_VERIFY_FILE);
                for (i = 0; i < g_MovieStreamBufferSize / 4; i++) {
                    if (g_MovieStreamReferenceBuffer[i] != g_MovieStreamVerifyBuffer[i]) {
                        if (g_MovieStreamReadErrors == 0) {
                            g_MovieStreamErrorAddress = i * 4;
                            g_MovieStreamErrorSize = ArchiveDecodeAlignedSize(MOVIE_VERIFY_FILE);
                            g_MovieStreamErrorFilePositionCount = g_ArchiveFilePositionErrorCount;
                            g_MovieStreamErrorStreamPositionCount = g_ArchiveStreamPositionErrors;
                            g_MovieStreamErrorSectionPositionCount = g_ArchiveStreamSectionPositionErrors;
                        }
                        g_MovieStreamReadErrors++;
                        break;
                    }
                }
                HeapFree(g_MovieStreamReferenceBuffer);
                HeapFree(g_MovieStreamVerifyBuffer);
                g_MovieStreamState = MOVIE_STREAM_STATE_IDLE;
                break;
            case MOVIE_STREAM_CMD_READ_QUEUE:
            case MOVIE_STREAM_CMD_READ_QUEUE_FLAGGED:
            case MOVIE_STREAM_CMD_STREAM_QUEUE:
                for (j = 0, size = g_MovieStreamSections[0].archiveIndex; size > 0;
                     j++, size = g_MovieStreamSections[j].archiveIndex) {
                    pRead = (u32*)g_MovieStreamQueueData[j].pData;
                    pExpected = (u32*)g_MovieStreamSections[j].pData;
                    g_MovieStreamBufferSize = ArchiveDecodeAlignedSize(size);
                    for (i = 0; i < g_MovieStreamBufferSize / 4; i++) {
                        if (pExpected[i] != pRead[i]) {
                            if (g_MovieStreamReadErrors == 0) {
                                g_MovieStreamErrorAddress = i * 4;
                                g_MovieStreamErrorSize = ArchiveDecodeAlignedSize(size);
                                g_MovieStreamErrorFilePositionCount = g_ArchiveFilePositionErrorCount;
                                g_MovieStreamErrorStreamPositionCount = g_ArchiveStreamPositionErrors;
                                g_MovieStreamErrorSectionPositionCount = g_ArchiveStreamSectionPositionErrors;
                            }
                            g_MovieStreamReadErrors++;
                            break;
                        }
                    }
                }
                ArchiveStreamFreeQueueData(g_MovieStreamSections);
                ArchiveStreamFreeQueueData(g_MovieStreamQueueData);
                HeapFree(g_MovieStreamSections);
                HeapFree(g_MovieStreamQueueData);
                g_MovieStreamState = MOVIE_STREAM_STATE_IDLE;
                break;
            case MOVIE_STREAM_CMD_STREAM_FILE:
                if (g_MovieStreamBytesLeft > 0) {
                    g_MovieStreamState = MOVIE_STREAM_STATE_VERIFYING;
                } else {
                    g_MovieStreamBufferSize = ArchiveDecodeAlignedSize(MOVIE_VERIFY_STREAM_FILE);
                    for (i = 0; i < g_MovieStreamBufferSize / 4; i++) {
                        if (g_MovieStreamReferenceBuffer[i] != g_MovieStreamVerifyBuffer[i]) {
                            if (g_MovieStreamReadErrors == 0) {
                                g_MovieStreamErrorAddress = i * 4;
                                g_MovieStreamErrorSize = ArchiveDecodeAlignedSize(MOVIE_VERIFY_STREAM_FILE);
                                g_MovieStreamErrorFilePositionCount = g_ArchiveFilePositionErrorCount;
                                g_MovieStreamErrorStreamPositionCount = g_ArchiveStreamPositionErrors;
                                g_MovieStreamErrorSectionPositionCount = g_ArchiveStreamSectionPositionErrors;
                            }
                            g_MovieStreamReadErrors++;
                            break;
                        }
                    }
                    HeapFree(g_MovieStreamReferenceBuffer);
                    HeapFree(g_MovieStreamVerifyBuffer);
                }
            case MOVIE_STREAM_CMD_IMAGE_STREAM:
            case MOVIE_STREAM_CMD_IMAGE_STREAM_FLAGGED:
            case 9:
            case 10:
                g_MovieStreamState = MOVIE_STREAM_STATE_IDLE;
                break;
            }
            g_MovieStreamCommand = MOVIE_STREAM_CMD_NONE;
        }
    }
}

void MovieStartStreamRead(void) {
    if (g_MovieReadBuffer == NULL) {
        g_MovieReadBuffer = HeapAlloc(MOVIE_VERIFY_SECTOR_SIZE, 0);
    }
    if (g_MovieReadBuffer != NULL) {
        ArchiveReadFileFromCdSector(MOVIE_VERIFY_SECTOR, g_MovieReadBuffer, MOVIE_VERIFY_SECTOR_SIZE, 0, 0);
    }
    g_MovieStreamReadCount[0]++;
    if (g_MovieStreamReadErrors == 0) {
        g_MovieStreamCommandBefore = g_MovieStreamCommandNow;
        g_MovieStreamCommandNow = 0;
    }
}

// Runs the archive read behind one of the debug screen's stream commands,
// provided no other command is in flight.
void MovieStartStreamCommand(s32 command) {
    u32* pBuffer;
    u32* pData;
    s32 size;
    s32 i;
    s32 j;

    if (g_MovieStreamCommand == MOVIE_STREAM_CMD_NONE && g_MovieStreamState == MOVIE_STREAM_STATE_IDLE) {
        ArchiveSetIndex(ARCHIVE_DIR_BATTLE, 3);
        g_MovieStreamState = MOVIE_STREAM_STATE_READING;
        g_MovieStreamCommand = command;
        switch (command) {
        case MOVIE_STREAM_CMD_READ_SECTOR:
            g_MovieStreamReadCount[1]++;
            g_MovieStreamBufferSize = MOVIE_VERIFY_SECTOR_SIZE;
            pBuffer = g_MovieStreamReferenceBuffer = HeapAlloc(MOVIE_VERIFY_SECTOR_SIZE, 0);
            for (i = 0; i < g_MovieStreamBufferSize / 4; i++) {
                pBuffer[i] = 0;
            }
            ArchiveReadFileFromCdSector(MOVIE_VERIFY_SECTOR, g_MovieStreamReferenceBuffer, g_MovieStreamBufferSize, 0,
                                        0);
            break;
        case MOVIE_STREAM_CMD_READ_FILE:
            g_MovieStreamReadCount[2]++;
            g_MovieStreamBufferSize = ArchiveDecodeAlignedSize(MOVIE_VERIFY_FILE);
            pBuffer = g_MovieStreamReferenceBuffer = HeapAlloc(g_MovieStreamBufferSize, 0);
            for (i = 0; i < g_MovieStreamBufferSize / 4; i++) {
                pBuffer[i] = 0;
            }
            ArchiveReadFileToBuffer(MOVIE_VERIFY_FILE, g_MovieStreamReferenceBuffer, 0, 0);
            break;
        case MOVIE_STREAM_CMD_READ_QUEUE:
            g_MovieStreamReadCount[3]++;
            g_MovieStreamSections = ArchiveStreamAllocQueueData(2, 0);
            if (g_MovieStreamSections != 0) {
                for (j = 0, size = g_MovieStreamSections[0].archiveIndex; size > 0;
                     j++, size = g_MovieStreamSections[j].archiveIndex) {
                    pData = (u32*)g_MovieStreamSections[j].pData;
                    g_MovieStreamBufferSize = ArchiveDecodeAlignedSize(size);
                    for (i = 0; i < g_MovieStreamBufferSize / 4; i++) {
                        pData[i] = 0;
                    }
                }
                ArchiveStartStreamQueue(g_MovieStreamSections, 0, 0);
            } else {
                g_MovieStreamState = MOVIE_STREAM_STATE_IDLE;
                g_MovieStreamCommand = MOVIE_STREAM_CMD_NONE;
            }
            break;
        case 4:
            g_MovieStreamReadCount[4]++;
            g_MovieStreamBufferSize = MOVIE_VERIFY_SECTOR_SIZE;
            pBuffer = g_MovieStreamReferenceBuffer = HeapAlloc(MOVIE_VERIFY_SECTOR_SIZE, 0);
            for (i = 0; i < g_MovieStreamBufferSize / 4; i++) {
                pBuffer[i] = 0;
            }
            ArchiveReadFileFromCdSector(MOVIE_VERIFY_SECTOR, g_MovieStreamReferenceBuffer, g_MovieStreamBufferSize, 0,
                                        0);
            break;
        case MOVIE_STREAM_CMD_READ_FILE_FLAGGED:
            g_MovieStreamReadCount[5]++;
            g_MovieStreamBufferSize = ArchiveDecodeAlignedSize(MOVIE_VERIFY_FILE);
            pBuffer = g_MovieStreamReferenceBuffer = HeapAlloc(g_MovieStreamBufferSize, 0);
            for (i = 0; i < g_MovieStreamBufferSize / 4; i++) {
                pBuffer[i] = 0;
            }
            ArchiveReadFileToBuffer(MOVIE_VERIFY_FILE, g_MovieStreamReferenceBuffer, 1, 0);
            break;
        case MOVIE_STREAM_CMD_READ_QUEUE_FLAGGED:
            g_MovieStreamReadCount[6]++;
            g_MovieStreamSections = ArchiveStreamAllocQueueData(2, 0);
            if (g_MovieStreamSections != 0) {
                for (j = 0, size = g_MovieStreamSections[0].archiveIndex; size > 0;
                     j++, size = g_MovieStreamSections[j].archiveIndex) {
                    pData = (u32*)g_MovieStreamSections[j].pData;
                    g_MovieStreamBufferSize = ArchiveDecodeAlignedSize(size);
                    for (i = 0; i < g_MovieStreamBufferSize / 4; i++) {
                        pData[i] = 0;
                    }
                }
                ArchiveStartStreamQueue(g_MovieStreamSections, 1, 0);
            } else {
                g_MovieStreamState = MOVIE_STREAM_STATE_IDLE;
                g_MovieStreamCommand = MOVIE_STREAM_CMD_NONE;
            }
            break;
        case MOVIE_STREAM_CMD_IMAGE_STREAM:
            g_MovieStreamReadCount[7]++;
            if (g_MovieDebugCounters == NULL) {
                g_MovieDebugCounters = (u32*)ArchiveAllocStreamFile(4, 0);
            }
            ArchiveStartImageStream(1, (int*)g_MovieDebugCounters, 0, 0, 1, 0, 0, 0, 0, 0);
            break;
        case MOVIE_STREAM_CMD_IMAGE_STREAM_FLAGGED:
            g_MovieStreamReadCount[8]++;
            if (g_MovieDebugCounters == NULL) {
                g_MovieDebugCounters = (u32*)ArchiveAllocStreamFile(4, 0);
            }
            ArchiveStartImageStream(1, (int*)g_MovieDebugCounters, 1, 0, 1, 0, 0, 0, 0, 0);
            break;
        case MOVIE_STREAM_CMD_STREAM_FILE:
            if (g_MovieStreamMode == MOVIE_STREAM_MODE_SECTIONS) {
                g_MovieStreamMode = MOVIE_STREAM_MODE_SECTORS;
            }
            g_MovieStreamReadCount[11]++;
            if (g_MovieDebugCounters == NULL) {
                g_MovieDebugCounters = (u32*)ArchiveAllocStreamFile(4, 0);
            }
            g_MovieStreamBufferSize = ArchiveDecodeAlignedSize(MOVIE_VERIFY_STREAM_FILE);
            g_MovieStreamBytesLeft = g_MovieStreamBufferSize;
            pBuffer = g_MovieStreamReferenceBuffer = HeapAlloc(g_MovieStreamBufferSize, 0);
            g_MovieStreamWritePtr = pBuffer;
            for (i = 0; i < g_MovieStreamBufferSize / 4; i++) {
                pBuffer[i] = 0;
            }
            ArchiveReadFileToBuffer(MOVIE_VERIFY_STREAM_FILE, g_MovieDebugCounters, 1, 0x100);
            break;
        case MOVIE_STREAM_CMD_STREAM_QUEUE:
            if (g_MovieStreamMode == MOVIE_STREAM_MODE_SECTIONS) {
                g_MovieStreamMode = MOVIE_STREAM_MODE_SECTORS;
            }
            g_MovieStreamReadCount[12]++;
            if (g_MovieDebugCounters == NULL) {
                g_MovieDebugCounters = (u32*)ArchiveAllocStreamFile(4, 0);
            }
            g_MovieStreamSections = ArchiveStreamAllocQueueData(2, 0);
            if (g_MovieStreamSections == 0) {
                g_MovieStreamState = MOVIE_STREAM_STATE_IDLE;
                g_MovieStreamCommand = MOVIE_STREAM_CMD_NONE;
            } else {
                size = g_MovieStreamSections[0].archiveIndex;
                g_MovieStreamBytesLeft = ArchiveDecodeAlignedSize(size);
                g_MovieStreamWritePtr = (u32*)g_MovieStreamSections[0].pData;
                g_MovieStreamSectionIndex = 0;
                for (j = 0; size > 0; j++, size = g_MovieStreamSections[j].archiveIndex) {
                    pData = (u32*)g_MovieStreamSections[j].pData;
                    g_MovieStreamBufferSize = ArchiveDecodeAlignedSize(size);
                    for (i = 0; i < g_MovieStreamBufferSize / 4; i++) {
                        pData[i] = 0;
                    }
                }
                ArchiveChangeStreamingFile(g_MovieDebugCounters);
                ArchiveStartStreamQueue(g_MovieStreamSections, 1, 0x100);
            }
            break;
        case MOVIE_STREAM_CMD_STREAM_MOVIE:
            g_MovieStreamMode = MOVIE_STREAM_MODE_SECTIONS;
            g_MovieStreamReadCount[13]++;
            if (g_MovieDebugCounters != NULL) {
                HeapFree(g_MovieDebugCounters);
            }
            g_MovieDebugCounters = (u32*)ArchiveAllocStreamFile(0x40, 0);
            ArchiveSetIndex(ARCHIVE_DIR_MOVIES, 0);
            ArchiveReadFileToBuffer(MOVIE_PICTURE_FIRST_FILE, g_MovieDebugCounters, 0, 0x200);
            break;
        }
        if (g_MovieStreamReadErrors == 0) {
            g_MovieStreamCommandBefore = g_MovieStreamCommandNow;
            g_MovieStreamCommandNow = g_MovieStreamCommand;
        }
    }
}

void MovieUpdateFrameCounter(void) {
    g_MovieVsyncCount++;
    if (++g_MoviePlayTimeFrames >= MOVIE_VSYNCS_PER_SECOND) {
        g_MoviePlayTimeFrames = 0;
        g_MoviePlayTimeSeconds++;
    }
}

// The debug screen that walks the drive through a disc swap, one step at a time.
void MovieDiscChangeTest(void) {
    MovieDrawBuffer* pNext;
    s32 action;
    s32 result;
    s32 cdResult;
    s32 frames;
    s32 step;
    s32 i;

    frames = 0;
    step = 0;
    result = 0;
    cdResult = 1;
    for (;; frames++) {
        pNext = &g_MovieDebugDrawBuffers[0];
        if (g_MovieDebugDrawBuffer == pNext) {
            pNext = &g_MovieDebugDrawBuffers[1];
        }
        g_MovieDebugDrawBuffer = pNext;
        g_MovieDebugBufferParity = 1 - g_MovieDebugBufferParity;
        ClearOTagR(pNext->ot, ARRAY_COUNT(pNext->ot));
        FontPrintf("\n[ DISC CHANGE TEST NOW DISC %2d ]\n\n", ArchiveGetDiscNumber());
        MovieUpdatePadCursor(0, 0, &action);
        FontPrintf("  STATUS ");
        if (result == MOVIE_DISC_CHANGE_NOT_PLAYSTATION) {
            FontPrintf("[ IT IS NOT PLAY STATION DISC ]\n");
        } else if (result == MOVIE_DISC_CHANGE_NOT_XENOGEARS) {
            FontPrintf("[ NOT XENOGEARS DISC ]\n");
        } else if (result == MOVIE_DISC_CHANGE_SAME_DISC) {
            FontPrintf("[ NO CHANGE DISC ]\n");
        } else if (result == MOVIE_DISC_CHANGE_RETRY) {
            FontPrintf("[ RETRY SET DISC ]\n");
        } else {
            FontPrintf("[ NOP ]\n");
        }
        FontPrintf("\n");
        for (i = 0; i < MOVIE_DISC_CHANGE_STEPS; i++) {
            if (i < step) {
                switch (i) {
                case 0:
                    FontPrintf("  1 : NORMAL SPEED\n");
                    break;
                case 1:
                    FontPrintf("  2 : CD STOPED\n");
                    break;
                case 2:
                    FontPrintf("  3 : CD OPENED\n");
                    break;
                case 3:
                    FontPrintf("  4 : CD CLOSED\n");
                    break;
                case 4:
                    FontPrintf("  5 : SPINDLE OK\n");
                    break;
                case 5:
                    FontPrintf("  6 : TOC OK\n");
                    break;
                case 6:
                    FontPrintf("  7 : SET LOCATION OK\n");
                    break;
                case 7:
                    FontPrintf("  8 : PLAY STATION DISC OK\n");
                    break;
                case 8:
                    FontPrintf("  9 : XENOGEARS %2d DISC OK\n", ArchiveGetDiscNumber());
                    break;
                }
            } else {
                FontPrintf(" %2d :\n", i + 1);
            }
        }
        if (cdResult != 0) {
            FontPrintf("\n MODE %1d : NO ERROR  COUNT %6d\n", step, frames);
        } else {
            FontPrintf("\n MODE %1d : %2d ERROR COUNT %6d\n", step, 0, frames);
        }
        FontPrintf(" RESULT %02x %02x %02x %02x %02x %02x %02x %02x\n", g_MovieCdControlResult[0],
                   g_MovieCdControlResult[1], g_MovieCdControlResult[2], g_MovieCdControlResult[3],
                   g_MovieCdControlResult[4], g_MovieCdControlResult[5], g_MovieCdControlResult[6],
                   g_MovieCdControlResult[7]);
        FontPrintf("\n\n PUSH START TO TEST.\n");
        FontPrintf(" PUSH CIRCLE BUTTON TO MENU.\n");
        if (step > 0) {
            step = MovieStepDiscChange(3 - ArchiveGetDiscNumber(), step, &result, &cdResult);
        }
        if ((g_MoviePadButtons & CTRL_BTN_CROSS) != 0 && (g_MoviePrevPadButtons & CTRL_BTN_CROSS) == 0) {
            if (step >= 1 && step <= 7) {
                step++;
            }
        }
        if ((g_MoviePadButtons & CTRL_BTN_START) != 0 && (g_MoviePrevPadButtons & CTRL_BTN_START) == 0) {
            if (step == 0 || step == MOVIE_DISC_CHANGE_STEPS || result != 0) {
                result = 0;
                step = 2;
                MoviePauseCdDrive();
            }
        }
        if (g_MovieHeapDebugEnabled > 0) {
            g_MovieHeapDebugEnabled = 0;
        }
        FontDrawLetters(g_MovieDebugDrawBuffer->ot);
        MovieUpdateDarkPoly((POLY_G4*)g_MovieDebugDrawBuffer->ot, &g_MovieDebugDrawBuffer->polyG4[0], 8, 0x14, 0x130, 0xC0);
        MovieUpdateGlowPoly((POLY_G4*)g_MovieDebugDrawBuffer->ot, &g_MovieDebugDrawBuffer->polyG4[1], 7, 0x13, 0x132,
                            0xC2);
        DrawSync(0);
        VSync(0);
        PutDrawEnv(&g_MovieDebugDrawBuffer->drawEnv);
        PutDispEnv(&g_MovieDebugDrawBuffer->dispEnv);
        DrawOTag(&g_MovieDebugDrawBuffer->ot[0x1F]);
        if (action == MOVIE_PAD_ACTION_CIRCLE) {
            break;
        }
    }
}

void MoviePauseCdDrive(void) {
    if (ArchiveGetDebugTable() == 0) {
        ArchiveStopTransfer(0);
        ArchiveCdDataSync(0);
        ArchiveCdSetMode(0);
        ArchiveCdDataSync(0);
        VSync(3);
        while (CdControlB(CdlStop, 0, g_MovieCdControlResult) == 0) {
        }
    }
}

void MovieReadPcFile(char* pName, char* pBuffer, int len) {
    int fd;

    fd = PCopen(pName, 0, 0);
    PCread(fd, pBuffer, len);
    PCclose(fd);
}

s32 MovieStepDiscChange(s32 discNumber, s32 step, s32* pResult, s32* pCdResult) {
    MovieDiscHeader header = { 0 };
    CdlLOC loc;
    s32 cdResult;

    CdIntToPos(0, &loc);
    cdResult = 1;
    if (*pResult == 0) {
        if (ArchiveGetDebugTable() != 0 && step < MOVIE_DISC_CHANGE_DONE) {
            if (discNumber == 1) {
                MovieReadPcFile("c:\\work\\cdrom.mdg", (char*)g_ArchiveTable, MOVIE_DISC_TABLE_SIZE);
                MovieReadPcFile("c:\\work\\cdrom.fid", (char*)g_ArchiveHeader, MOVIE_DISC_FILE_ID_SIZE);
                MovieReadPcFile("c:\\work\\cdrom.fnd", (char*)g_ArchiveDebugTable, MOVIE_DEBUG_TABLE_SIZE);
            } else {
                MovieReadPcFile("c:\\work\\cdrom2.mdg", (char*)g_ArchiveTable, MOVIE_DISC_TABLE_SIZE);
                MovieReadPcFile("c:\\work\\cdrom2.fid", (char*)g_ArchiveHeader, MOVIE_DISC_FILE_ID_SIZE);
                MovieReadPcFile("c:\\work\\cdrom2.fnd", (char*)g_ArchiveDebugTable, MOVIE_DEBUG_TABLE_SIZE);
            }
            step = MOVIE_DISC_CHANGE_DONE;
        } else {
            switch (step) {
            case 1:
                cdResult = CdControlB(CdlStop, 0, g_MovieCdControlResult);
                if (cdResult != 0) {
                    step++;
                }
                break;
            case 2:
                CdControlB(CdlNop, 0, g_MovieCdControlResult);
                if (g_MovieCdControlResult[0] & CdlStatShellOpen) {
                    step++;
                }
                break;
            case 3:
                CdControlB(CdlNop, 0, g_MovieCdControlResult);
                if (!(g_MovieCdControlResult[0] & CdlStatShellOpen)) {
                    step++;
                }
                break;
            case 4:
                cdResult = CdControlB(CdlNop, 0, g_MovieCdControlResult);
                if (g_MovieCdControlResult[0] & CdlStatStandby) {
                    if (cdResult != 0) {
                        step++;
                    }
                }
                break;
            case 5:
                cdResult = CdControlB(CdlGetTN, 0, g_MovieCdControlResult);
                if (cdResult != 0) {
                    step++;
                }
                break;
            case 6:
                cdResult = CdControlB(CdlSetloc, (u_char*)&loc, g_MovieCdControlResult);
                if (cdResult != 0) {
                    step++;
                }
                break;
            case 7:
                cdResult = CdControlB(CdlSeekL, 0, g_MovieCdControlResult);
                if ((g_MovieCdControlResult[0] & CdlStatError) && (g_MovieCdControlResult[1] & 0x40) &&
                    cdResult == 0) {
                    *pResult = MOVIE_DISC_CHANGE_NOT_PLAYSTATION;
                } else if (cdResult != 0) {
                    step++;
                }
                if (cdResult == 0) {
                    step = 5;
                }
                break;
            case 8:
                ArchiveCdSetMode(CdlModeSpeed | CdlModeSize1);
                ArchiveCdDataSync(0);
                VSync(3);
                ArchiveReadFileFromCdSector(MOVIE_DISC_HEADER_SECTOR, &header, sizeof(header), 0, 0);
                ArchiveCdDataSync(0);
                if (header.magic == MOVIE_DISC_MAGIC) {
                    if (header.discDigit == discNumber + '0') {
                        ArchiveReadFileFromCdSector(MOVIE_DISC_TABLE_SECTOR, (void*)g_ArchiveTable,
                                                    MOVIE_DISC_TABLE_SIZE, 0, 0);
                        step++;
                        ArchiveCdDataSync(0);
                        ArchiveReadFileFromCdSector(MOVIE_DISC_FILE_ID_SECTOR, (void*)g_ArchiveHeader,
                                                    MOVIE_DISC_FILE_ID_SIZE, 0, 0);
                        ArchiveCdDataSync(0);
                        *pResult = 0;
                    } else {
                        *pResult = MOVIE_DISC_CHANGE_SAME_DISC;
                    }
                } else {
                    *pResult = MOVIE_DISC_CHANGE_NOT_XENOGEARS;
                }
                break;
            }
        }
        *pCdResult = cdResult;
    }
    return step;
}

void MovieInitDarkPoly(POLY_G4* pPoly0, POLY_G4* pPoly1, s32 x, s32 y, s32 w, s32 h) {
    s32 i;
    s32 j;
    s32 brightness;

    brightness = 8;

    for (i = 0; i < 4; i++) {
        g_MovieDarkColours[i].r = (MovieGetRandomNumber() & 0xFF) / 32 + 8;
        g_MovieDarkColours[i].g = brightness;
        g_MovieDarkColours[i].b = (MovieGetRandomNumber() & 0xFF) / 3 + 0x10;
        g_MovieDarkTargetColours[i].r = (MovieGetRandomNumber() & 0xFF) / 32 + 8;
        g_MovieDarkTargetColours[i].g = brightness;
        g_MovieDarkTargetColours[i].b = (MovieGetRandomNumber() & 0xFF) / 3 + 0x10;
    }

    for (j = 0; j < 4; j++) {
        g_MovieDarkFadeSteps[j] = 0;
        g_MovieDarkFadeDurations[j] = (MovieGetRandomNumber() & 0xFF) + 0x20;
    }

    SetPolyG4(pPoly0);
    SetSemiTrans(pPoly0, 0);
    setXY4(pPoly0, x, y, x + w, y, x, y + h, x + w, y + h);
    SetPolyG4(pPoly1);
    SetSemiTrans(pPoly1, 0);
    setXY4(pPoly1, x, y, x + w, y, x, y + h, x + w, y + h);
}

void MovieUpdateDarkPoly(POLY_G4* pPoly0, POLY_G4* pPoly1, s32 x, s32 y, s32 w, s32 h) {
    s32 i;
    s16 r;
    s16 g;
    s16 b;

    setXY4(pPoly1, x, y, x + w, y, x, y + h, x + w, y + h);

    for (i = 0; i < 4; i++) {
        if (++g_MovieDarkFadeSteps[i] > g_MovieDarkFadeDurations[i]) {
            g_MovieDarkFadeSteps[i] = 0;
            g_MovieDarkFadeDurations[i] = (MovieGetRandomNumber() & 0xFF) + 0x20;
            g_MovieDarkColours[i].r = g_MovieDarkTargetColours[i].r;
            g_MovieDarkColours[i].g = g_MovieDarkTargetColours[i].g;
            g_MovieDarkColours[i].b = g_MovieDarkTargetColours[i].b;
            g_MovieDarkTargetColours[i].r = (MovieGetRandomNumber() & 0xFF) / 32 + 8;
            g_MovieDarkTargetColours[i].g = 8;
            g_MovieDarkTargetColours[i].b = (MovieGetRandomNumber() & 0xFF) / 3 + 0x10;
        }

        r = g_MovieDarkColours[i].r + (g_MovieDarkTargetColours[i].r - g_MovieDarkColours[i].r) * g_MovieDarkFadeSteps[i] / g_MovieDarkFadeDurations[i];
        g = g_MovieDarkColours[i].g + (g_MovieDarkTargetColours[i].g - g_MovieDarkColours[i].g) * g_MovieDarkFadeSteps[i] / g_MovieDarkFadeDurations[i];
        b = g_MovieDarkColours[i].b + (g_MovieDarkTargetColours[i].b - g_MovieDarkColours[i].b) * g_MovieDarkFadeSteps[i] / g_MovieDarkFadeDurations[i];
        switch (i) {
        case 0:
            setRGB0(pPoly1, r, g, b);
            break;
        case 1:
            setRGB1(pPoly1, r, g, b);
            break;
        case 2:
            setRGB2(pPoly1, r, g, b);
            break;
        case 3:
            setRGB3(pPoly1, r, g, b);
            break;
        }
    }

    addPrim(pPoly0, pPoly1);
}

void MovieInitGlowPoly(POLY_G4* pPoly0, POLY_G4* pPoly1, s32 x, s32 y, s32 w, s32 h) {
    s32 i;
    s32 j;
    s32 color;

    color = 0xFF;

    for (i = 0; i < 4; i++) {
        g_MovieGlowColours[i].r = color;
        g_MovieGlowColours[i].g = color;
        g_MovieGlowColours[i].b = (MovieGetRandomNumber() & 0x3F) - 0x42;
        g_MovieGlowTargetColours[i].r = color;
        g_MovieGlowTargetColours[i].g = color;
        g_MovieGlowTargetColours[i].b = (MovieGetRandomNumber() & 0x3F) - 0x42;
    }

    for (j = 0; j < 4; j++) {
        g_MovieGlowFadeSteps[j] = 0;
        g_MovieGlowFadeDurations[j] = (MovieGetRandomNumber() & 0xFF) + 0x20;
    }

    SetPolyG4(pPoly0);
    setXY4(pPoly0, x, y, x + w, y, x, y + h, x + w, y + h);
    SetPolyG4(pPoly1);
    setXY4(pPoly1, x, y, x + w, y, x, y + h, x + w, y + h);
}

void MovieUpdateGlowPoly(POLY_G4* pPoly0, POLY_G4* pPoly1, s32 x, s32 y, s32 w, s32 h) {
    s32 i;
    s16 r;
    s16 g;
    s16 b;

    setXY4(pPoly1, x, y, x + w, y, x, y + h, x + w, y + h);

    for (i = 0; i < 4; i++) {
        if (++g_MovieGlowFadeSteps[i] > g_MovieGlowFadeDurations[i]) {
            g_MovieGlowFadeSteps[i] = 0;
            g_MovieGlowFadeDurations[i] = (MovieGetRandomNumber() & 0xFF) + 0x20;
            g_MovieGlowColours[i].r = g_MovieGlowTargetColours[i].r;
            g_MovieGlowColours[i].g = g_MovieGlowTargetColours[i].g;
            g_MovieGlowColours[i].b = g_MovieGlowTargetColours[i].b;
            g_MovieGlowTargetColours[i].r = 0xFF;
            g_MovieGlowTargetColours[i].g = 0xFF;
            g_MovieGlowTargetColours[i].b = (MovieGetRandomNumber() & 0x3F) - 0x42;
        }

        r = g_MovieGlowColours[i].r + (g_MovieGlowTargetColours[i].r - g_MovieGlowColours[i].r) * g_MovieGlowFadeSteps[i] / g_MovieGlowFadeDurations[i];
        g = g_MovieGlowColours[i].g + (g_MovieGlowTargetColours[i].g - g_MovieGlowColours[i].g) * g_MovieGlowFadeSteps[i] / g_MovieGlowFadeDurations[i];
        b = g_MovieGlowColours[i].b + (g_MovieGlowTargetColours[i].b - g_MovieGlowColours[i].b) * g_MovieGlowFadeSteps[i] / g_MovieGlowFadeDurations[i];
        switch (i) {
        case 0:
            setRGB0(pPoly1, r, g, b);
            break;
        case 1:
            setRGB1(pPoly1, r, g, b);
            break;
        case 2:
            setRGB2(pPoly1, r, g, b);
            break;
        case 3:
            setRGB3(pPoly1, r, g, b);
            break;
        }
    }

    addPrim(pPoly0, pPoly1);
}
