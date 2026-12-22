#include "common.h"
#include "psyq/pc.h"
#include "psyq/libcd.h"
#include "psyq/libgpu.h"

extern int Vsync(int mode);
extern void ArchiveCdDataSync(int mode);
extern u_char ArchiveCdSetMode(u_char mode);
extern u32 ArchiveGetDebugTable(void);
extern void ArchiveStopTransfer(int mode);
extern void* HeapAlloc(u_int allocSize, u_int allocFlags);
extern s32 ArchiveReadFileFromCdSector(s32 sector, void* pDestBuffer, s32 fileSize, s32 arg3, u32 flags);

// .data
extern s32 g_MovieStreamReadErrors;
extern s32 g_MovieVsyncCount;
extern void* g_MovieReadBuffer;
extern s32 g_MovieStreamCommandBefore;
extern s32 g_MovieStreamCommandNow;
extern s32 g_MoviePlayTimeSeconds;
extern s32 g_MoviePlayTimeFrames;
extern s32 g_MovieRandomSeedA;
extern s32 g_MovieRandomSeedB;
extern s32 g_MovieStreamReadCount[];
// .bss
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

// The debug screen's two double-buffered draw environments. Each one starts 0x18
// bytes before the matching MovieSlot entry (g_MovieStreamSlots); the polygon
// primitives are linked into the first words of the ordering table.
typedef struct {
    /* 0x0 */ DRAWENV drawEnv;
    /* 0x5C */ DISPENV dispEnv;
    /* 0x70 */ u_long ot[0x20];
    /* 0xF0 */ POLY_G4 polyG4[2];
} MovieDrawBuffer; // Size: 0x138

typedef struct {
    /* 0x0 */ u16 unk0;
    /* 0x2 */ u16 unk2;
    /* 0x4 */ u32 unk4;
} MovieStreamEntry; // Size: 0x8

extern s32 g_MovieStreamBufferSize;
extern void ArchiveReadFileToBuffer(s32 index, void* pBuffer, u32 arg2, u32 flags);
extern MovieStreamEntry* ArchiveStreamAllocQueueData(s32 archiveIndex, MovieStreamEntry* pEntries);
extern void ArchiveStartStreamQueue(MovieStreamEntry* pQueue, s32 channel, s32 arg2);
extern void ArchiveStreamFreeQueueData(MovieStreamEntry* pEntries);

#define MOVIE_VERIFY_SECTOR 0x40
#define MOVIE_VERIFY_SECTOR_SIZE 0x2000
#define MOVIE_STREAM_STATE_IDLE 0
#define MOVIE_STREAM_STATE_READING 1
#define MOVIE_STREAM_STATE_VERIFYING 2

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
extern MovieDebugMode D_8006FAF4;
extern s32 g_MovieStreamState;
extern s32 g_MovieStreamErrorAddress;
extern s32 g_MovieStreamErrorSize;
extern s32 g_MovieStreamErrorFilePositionCount;
extern s32 g_MovieStreamErrorStreamPositionCount;
extern s32 g_MovieStreamErrorSectionPositionCount;
extern MovieStreamEntry* g_MovieStreamQueueData;
extern u32* g_MovieStreamReferenceBuffer;
extern u32* g_MovieStreamVerifyBuffer;
extern u32* g_MovieDebugCounters;
extern s32 g_MovieDebugCounterTotal;
extern s32 D_8005A49C;
extern s32 g_ArchiveStreamSectionPositionErrors;
extern u_int g_ArchiveReadRetryCount;
extern u_int g_ArchiveCdDriveState;
extern s32 g_ArchiveFilePositionErrorCount;
extern s32 g_ArchiveStreamPositionErrors;
extern u32 g_ArchiveCdReadStartCount;
extern u32 g_ArchiveCdReadCompleteCount;
extern u32 g_ArchiveCdReadStatusErrorCount;
extern u32 g_ArchiveCdDataSectorCompleteCount;
extern u32 g_ArchiveCdDataSectorErrorCount;
extern s32 g_ArchiveCdReadRetryExhaustedCount;
extern u32 g_ArchiveCdHaltCompleteCount;
extern u32 g_ArchiveCdHaltErrorCount;
extern u16 g_ArchiveStreamNextSectionId;
extern u16 g_ArchiveStreamCurSectionId;
extern void ArchiveChangeStreamingFile(void* pStreamFile);
extern void ArchiveCdDataSync(s32 mode);
extern s32 ArchiveSetIndex(s32 directoryIndex, s32 entryIndex);
extern s32 ArchiveDataSync(void);
extern s32 ArchiveGetCurFileSize(void);
extern void HeapFree(void* pMem);
extern void FontPrintf(char* pFormat, ...);
extern void FontDrawLetters(void* pOt);
extern void HeapDebugDump(u_int mode, u_int startBlockIdx, int endBlockIdx, u_int flags);
extern void MovieClearFrameBuffer(void);

// .rodata
extern char g_StrMovieRandomMode[];
extern char g_StrMovieStreamPause[];
extern char g_StrMovieReadStatus[];
extern char g_StrMovieWaiting[];
extern char g_StrMovieReading[];
extern char g_StrMovieVerifying[];
extern char g_StrMovieCdReadCounters[];
extern char g_StrMovieRestFileStatus[];
extern char g_StrMovieErrorStatus[];
extern char g_StrMovieStreamPointers[];
extern char g_StrMovieStreamWriteStatus[];
extern char D_8006FC64[];
extern char D_8006FC6C[];
extern char g_StrMovieSectionPointers[];
extern char D_8006FC8C[];
extern char g_StrMovieCommandCounter[];
extern char g_StrMovieNow[];
extern char g_StrMovieBefore[];
extern char D_8006FCB4[];
extern char g_StrMoviePushStartToMenu[];

// .bss
extern s32 g_MovieStreamCommand;
extern s32 g_MovieStreamCommandBefore;
extern s32 g_MovieStreamCommandNow;
extern MovieStreamEntry* g_MovieStreamSections;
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

    mode = D_8006FAF4;
    ArchiveChangeStreamingFile(0);
    MovieClearFrameBuffer();
    g_MovieReadBuffer = NULL;
    g_MovieStreamMode = 1;
    for (i = 0xF; i >= 0; i--) {
        g_MovieStreamReadCount[i] = 0;
    }

    pWork = &g_MovieDebugDrawBuffers[0];
    SetDefDrawEnv(&pWork->drawEnv, 0, 0, 0x280, 0xF0);
    SetDefDispEnv(&pWork->dispEnv, 0, 0xF0, 0x280, 0xF0);
    SetDefDrawEnv(&pWork[1].drawEnv, 0, 0xF0, 0x280, 0xF0);
    SetDefDispEnv(&pWork[1].dispEnv, 0, 0, 0x280, 0xF0);
    pWork->drawEnv.isbg = 1;
    pWork[1].drawEnv.isbg = 1;
    ArchiveSetIndex(0xC, 3);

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
        ClearOTagR(pNext->ot, 0x20);
        func_800712C4();
        MovieUpdatePadCursor(0, 0, &action);
        MovieUpdateStream();

        if (g_MovieRandomMode != 0) {
            FontPrintf(g_StrMovieRandomMode);
        }
        if (g_MovieStreamMode == 0) {
            FontPrintf(g_StrMovieStreamPause);
        }
        FontPrintf(g_StrMovieReadStatus, g_MovieStreamCommand, g_MovieStreamReadErrors, g_MovieVsyncCount,
                   g_ArchiveReadRetryCount, g_ArchiveCdDriveState);
        switch (g_MovieStreamState) {
        case 0:
            FontPrintf(g_StrMovieWaiting);
            break;
        case 1:
            FontPrintf(g_StrMovieReading);
            break;
        case 2:
            FontPrintf(g_StrMovieVerifying);
            break;
        }
        FontPrintf(g_StrMovieCdReadCounters, g_ArchiveCdReadStartCount, g_ArchiveCdReadCompleteCount,
                   g_ArchiveCdReadStatusErrorCount, g_ArchiveCdDataSectorCompleteCount,
                   g_ArchiveCdDataSectorErrorCount, D_8005A49C, g_ArchiveCdReadRetryExhaustedCount,
                   g_ArchiveCdHaltCompleteCount, g_ArchiveCdHaltErrorCount);
        fileSize = ArchiveDataSync();
        FontPrintf(g_StrMovieRestFileStatus, fileSize, ArchiveGetCurFileSize(), g_ArchiveFilePositionErrorCount,
                   g_ArchiveStreamPositionErrors, g_ArchiveStreamSectionPositionErrors, g_ArchiveStreamNextSectionId,
                   g_ArchiveStreamCurSectionId);
        FontPrintf(g_StrMovieErrorStatus, g_MovieStreamErrorAddress, g_MovieStreamErrorSize, g_MovieStreamErrorFilePositionCount, g_MovieStreamErrorStreamPositionCount, g_MovieStreamErrorSectionPositionCount);
        FontPrintf(g_StrMovieStreamPointers, g_MovieStreamSections, g_MovieStreamQueueData, g_MovieStreamReferenceBuffer, g_MovieStreamVerifyBuffer);

        if (g_MovieStreamCommand >= 0xB || g_MovieStreamBytesLeft > 0) {
            FontPrintf(g_StrMovieStreamWriteStatus, g_MovieDebugCounters, g_MovieStreamBlock, g_MovieStreamWritePtr,
                       g_MovieStreamBytesLeft);
            i = 0;
            for (; i < 7; i++) {
                FontPrintf(D_8006FC64, g_MovieDebugCounters[i]);
            }
            FontPrintf(D_8006FC6C);
            for (i = 0; i < 7; i++) {
                FontPrintf(D_8006FC64, g_MovieDebugCounters[i + 7]);
            }
            FontPrintf(D_8006FC6C);
            for (i = 0; i < 7; i++) {
                FontPrintf(D_8006FC64, g_MovieDebugCounters[i + 14]);
            }
            FontPrintf(D_8006FC6C);
            for (i = 0; i < 7; i++) {
                FontPrintf(D_8006FC64, g_MovieDebugCounters[i + 21]);
            }
            FontPrintf(D_8006FC6C);
            if (g_MovieStreamSections != NULL) {
                FontPrintf(g_StrMovieSectionPointers, g_MovieStreamSections[0].unk4, g_MovieStreamSections[1].unk4,
                           g_MovieStreamSections[2].unk4, g_MovieStreamSections[3].unk4);
            }
        }

        g_MovieDebugCounterTotal = 0;
        FontPrintf(D_8006FC8C, g_MovieStreamCancelCount);
        for (i = 0, pCounter = pCounters; i < 0xD; i++) {
            FontPrintf(g_StrMovieCommandCounter, i, *pCounter);
            g_MovieDebugCounterTotal += *pCounter;
            if (g_MovieStreamCommandNow == i) {
                FontPrintf(g_StrMovieNow);
            }
            if (g_MovieStreamCommandBefore == i) {
                FontPrintf(g_StrMovieBefore);
            }
            FontPrintf(D_8006FC6C);
            pCounter++;
        }

        playTime = g_MoviePlayTimeSeconds;
        hours = playTime / 3600;
        minutes = playTime / 60 - hours * 60;
        seconds = playTime % 60;
        FontPrintf(D_8006FCB4, g_MovieDebugCounterTotal, hours, minutes, seconds);
        FontPrintf(g_StrMoviePushStartToMenu);
        if (g_MovieHeapDebugEnabled > 0) {
            HeapDebugDump(1, 0, 6, 0x808D);
        }

        FontDrawLetters(g_MovieDebugDrawBuffer->ot);
        func_80072F98((POLY_G4*)g_MovieDebugDrawBuffer->ot, &g_MovieDebugDrawBuffer->polyG4[0], 8, 0xC, 0x270, 0xD8);
        MovieUpdateGlowPoly((POLY_G4*)g_MovieDebugDrawBuffer->ot, &g_MovieDebugDrawBuffer->polyG4[1], 7, 0xB, 0x272, 0xDA);
        DrawSync(0);
        Vsync(0);
        PutDrawEnv(&g_MovieDebugDrawBuffer->drawEnv);
        PutDispEnv(&g_MovieDebugDrawBuffer->dispEnv);
        DrawOTag(&g_MovieDebugDrawBuffer->ot[0x1F]);
        cursor = g_MovieCursorIndex;
        if ((g_MoviePrevPadButtons & 0x800) == 0 && (g_MoviePadButtons & 0x800) != 0 &&
            g_MovieStreamCommand == 0) {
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

extern s32 g_MovieStreamCommand;
extern MovieStreamEntry* g_MovieStreamSections;
extern u32* g_MovieStreamWritePtr;
extern s32 g_MovieStreamBytesLeft;
extern u32* g_MovieStreamBlock;
extern s32 g_MovieStreamCancelCount;
extern s32 g_MovieStreamSectionIndex;
extern s32 g_MovieStreamMode;
extern s32 g_MovieRandomMode;
extern s32 g_MoviePadButtons;
extern s32 g_MoviePrevPadButtons;
extern u8 g_MovieStreamReleaseData[];
extern s32 g_MovieStreamReleaseSection;
extern u32* ArchiveReadStreamSector(void);
extern s32 func_80028F30(u8* pArg0, s32* pArg1);
extern void ArchiveReleaseStreamBlock(u32* pStream);
extern void ArchiveReleaseStreamSection(s32 arg0);
extern s32 ArchiveDecodeAlignedSize(u32 entryIndex);
extern void func_80071C34(s32 command);

void MovieUpdateStream(void) {
    s32 size;
    u32 value;

    if ((g_MoviePrevPadButtons & 0x20) == 0 && (g_MoviePadButtons & 0x20) != 0) {
        func_80071C34(1);
    }
    if ((g_MoviePrevPadButtons & 0x10) == 0 && (g_MoviePadButtons & 0x10) != 0) {
        func_80071C34(2);
    }
    if ((g_MoviePrevPadButtons & 0x80) == 0 && (g_MoviePadButtons & 0x80) != 0) {
        func_80071C34(3);
    }
    if ((g_MoviePrevPadButtons & 0x40) == 0 && (g_MoviePadButtons & 0x40) != 0) {
        g_MovieStreamCancelCount++;
        ArchiveStopTransfer(0);
    }
    if ((g_MoviePrevPadButtons & 0x1000) == 0 && (g_MoviePadButtons & 0x1000) != 0) {
        func_80071C34(7);
    }
    if ((g_MoviePrevPadButtons & 0x4000) == 0 && (g_MoviePadButtons & 0x4000) != 0) {
        func_80071C34(9);
    }
    if ((g_MoviePrevPadButtons & 0x8) == 0 && (g_MoviePadButtons & 0x8) != 0) {
        g_MovieStreamMode = 1 - g_MovieStreamMode;
    }
    if ((g_MoviePrevPadButtons & 0x4) == 0 && (g_MoviePadButtons & 0x4) != 0 && g_MovieStreamCommand < 0xB) {
        MovieStartStreamRead();
    }

    if (g_MovieStreamMode == 1) {
        g_MovieStreamBlock = ArchiveReadStreamSector();
        if (g_MovieStreamBlock != 0) {
            if (g_MovieStreamBytesLeft >= 0x801) {
                for (size = 0; size < 0x200; size++) {
                    *g_MovieStreamWritePtr++ = g_MovieStreamBlock[size];
                }
            } else {
                for (size = 0; size < g_MovieStreamBytesLeft / 4; size++) {
                    *g_MovieStreamWritePtr++ = g_MovieStreamBlock[size];
                }
            }
            g_MovieStreamBytesLeft -= 0x800;
            if (g_MovieStreamBytesLeft <= 0) {
                if (g_MovieStreamCommand == 0xC) {
                    g_MovieStreamSectionIndex++;
                    size = g_MovieStreamSections[g_MovieStreamSectionIndex].unk0;
                    if (size != 0) {
                        g_MovieStreamBytesLeft = ArchiveDecodeAlignedSize(size);
                    }
                    g_MovieStreamWritePtr = (u32*)g_MovieStreamSections[g_MovieStreamSectionIndex].unk4;
                }
            }
            ArchiveReleaseStreamBlock(g_MovieStreamBlock);
        }
    }
    if (g_MovieStreamMode == 2) {
        if (func_80028F30(g_MovieStreamReleaseData, &g_MovieStreamReleaseSection) == 0) {
            ArchiveReleaseStreamSection(g_MovieStreamReleaseSection);
        }
    }

    if ((g_MoviePrevPadButtons & 0x2000) == 0 && (g_MoviePadButtons & 0x2000) != 0) {
        func_80071C34(0xB);
    }
    if ((g_MoviePrevPadButtons & 0x8000) == 0 && (g_MoviePadButtons & 0x8000) != 0) {
        func_80071C34(0xD);
    }
    if (g_MovieRandomMode != 0) {
        value = MovieGetRandomNumber() & 0xFF;
        if (value == 0) {
            if (g_MovieStreamCommand < 0xB) {
                MovieStartStreamRead();
            }
        }
        if (value - 1 < 0xC) {
            func_80071C34(value);
        }
    }
    if ((g_MoviePrevPadButtons & 0x100) == 0 && (g_MoviePadButtons & 0x100) != 0) {
        g_MovieRandomMode = 1 - g_MovieRandomMode;
    }
}

// Starts the archive read that the current stream command asks for once the
// drive is idle, then, when that read finishes, compares it with the reference.
void func_800712C4(void) {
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
            case 1:
                g_MovieStreamBufferSize = MOVIE_VERIFY_SECTOR_SIZE;
                pBuffer = HeapAlloc(MOVIE_VERIFY_SECTOR_SIZE, 0);
                g_MovieStreamVerifyBuffer = pBuffer;
                for (i = 0; i < g_MovieStreamBufferSize / 4; i++) {
                    pBuffer[i] = -1;
                }
                ArchiveReadFileFromCdSector(MOVIE_VERIFY_SECTOR, g_MovieStreamVerifyBuffer, g_MovieStreamBufferSize,
                                            0, 0);
                break;
            case 2:
                g_MovieStreamBufferSize = ArchiveDecodeAlignedSize(7);
                pBuffer = HeapAlloc(g_MovieStreamBufferSize, 0);
                g_MovieStreamVerifyBuffer = pBuffer;
                for (i = 0; i < g_MovieStreamBufferSize / 4; i++) {
                    pBuffer[i] = -1;
                }
                ArchiveReadFileToBuffer(7, g_MovieStreamVerifyBuffer, 0, 0);
                break;
            case 3:
            case 12:
                g_MovieStreamQueueData = ArchiveStreamAllocQueueData(2, 0);
                if (g_MovieStreamQueueData != 0) {
                    for (j = 0; (size = g_MovieStreamQueueData[j].unk0) > 0; j++) {
                        pRead = (u32*)g_MovieStreamQueueData[j].unk4;
                        g_MovieStreamBufferSize = ArchiveDecodeAlignedSize(size);
                        for (i = 0; i < g_MovieStreamBufferSize / 4; i++) {
                            pRead[i] = -1;
                        }
                    }
                    ArchiveStartStreamQueue(g_MovieStreamQueueData, 0, 0);
                } else {
                    g_MovieStreamState = MOVIE_STREAM_STATE_IDLE;
                    g_MovieStreamCommand = 0;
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
            case 5:
                g_MovieStreamBufferSize = ArchiveDecodeAlignedSize(7);
                pBuffer = HeapAlloc(g_MovieStreamBufferSize, 0);
                g_MovieStreamVerifyBuffer = pBuffer;
                for (i = 0; i < g_MovieStreamBufferSize / 4; i++) {
                    pBuffer[i] = -1;
                }
                ArchiveReadFileToBuffer(7, g_MovieStreamVerifyBuffer, 1, 0);
                break;
            case 6:
                g_MovieStreamQueueData = ArchiveStreamAllocQueueData(2, 0);
                if (g_MovieStreamQueueData != 0) {
                    for (j = 0; (size = g_MovieStreamQueueData[j].unk0) > 0; j++) {
                        pRead = (u32*)g_MovieStreamQueueData[j].unk4;
                        g_MovieStreamBufferSize = ArchiveDecodeAlignedSize(size);
                        for (i = 0; i < g_MovieStreamBufferSize / 4; i++) {
                            pRead[i] = -1;
                        }
                    }
                    ArchiveStartStreamQueue(g_MovieStreamQueueData, 1, 0);
                } else {
                    g_MovieStreamState = MOVIE_STREAM_STATE_IDLE;
                    g_MovieStreamCommand = 0;
                }
                break;
            case 7:
            case 8:
                g_MovieStreamState = MOVIE_STREAM_STATE_IDLE;
                g_MovieStreamCommand = 0;
                break;
            case 11:
                g_MovieStreamBufferSize = ArchiveDecodeAlignedSize(6);
                pBuffer = HeapAlloc(g_MovieStreamBufferSize, 0);
                g_MovieStreamVerifyBuffer = pBuffer;
                for (i = 0; i < g_MovieStreamBufferSize / 4; i++) {
                    pBuffer[i] = -1;
                }
                ArchiveReadFileToBuffer(6, g_MovieStreamVerifyBuffer, 0, 0);
                break;
            }
        }
        if (ArchiveDataSync() == 0 && g_MovieStreamState == MOVIE_STREAM_STATE_VERIFYING) {
            g_MovieStreamState = MOVIE_STREAM_STATE_IDLE;
            switch (g_MovieStreamCommand) {
            case 1:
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
            case 2:
            case 5:
                g_MovieStreamBufferSize = ArchiveDecodeAlignedSize(7);
                for (i = 0; i < g_MovieStreamBufferSize / 4; i++) {
                    if (g_MovieStreamReferenceBuffer[i] != g_MovieStreamVerifyBuffer[i]) {
                        if (g_MovieStreamReadErrors == 0) {
                            g_MovieStreamErrorAddress = i * 4;
                            g_MovieStreamErrorSize = ArchiveDecodeAlignedSize(7);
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
            case 3:
            case 6:
            case 12:
                for (j = 0, size = g_MovieStreamSections[0].unk0; size > 0;
                     j++, size = g_MovieStreamSections[j].unk0) {
                    pRead = (u32*)g_MovieStreamQueueData[j].unk4;
                    pExpected = (u32*)g_MovieStreamSections[j].unk4;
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
            case 11:
                if (g_MovieStreamBytesLeft > 0) {
                    g_MovieStreamState = MOVIE_STREAM_STATE_VERIFYING;
                } else {
                    g_MovieStreamBufferSize = ArchiveDecodeAlignedSize(6);
                    for (i = 0; i < g_MovieStreamBufferSize / 4; i++) {
                        if (g_MovieStreamReferenceBuffer[i] != g_MovieStreamVerifyBuffer[i]) {
                            if (g_MovieStreamReadErrors == 0) {
                                g_MovieStreamErrorAddress = i * 4;
                                g_MovieStreamErrorSize = ArchiveDecodeAlignedSize(6);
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
            case 7:
            case 8:
            case 9:
            case 10:
                g_MovieStreamState = MOVIE_STREAM_STATE_IDLE;
                break;
            }
            g_MovieStreamCommand = 0;
        }
    }
}

void MovieStartStreamRead(void) {
    if (g_MovieReadBuffer == NULL) {
        g_MovieReadBuffer = HeapAlloc(0x2000, 0);
    }
    if (g_MovieReadBuffer != NULL) {
        ArchiveReadFileFromCdSector(0x40, g_MovieReadBuffer, 0x2000, 0, 0);
    }
    g_MovieStreamReadCount[0]++;
    if (g_MovieStreamReadErrors == 0) {
        g_MovieStreamCommandBefore = g_MovieStreamCommandNow;
        g_MovieStreamCommandNow = 0;
    }
}

extern int* ArchiveAllocStreamFile(int numEntries, int allocMode);
extern void func_80029EB0(int, int*, int, int, short, short, short, short, short, short);

// Runs the archive read behind one of the debug screen's stream commands,
// provided no other command is in flight.
void func_80071C34(s32 command) {
    u32* pBuffer;
    u32* pData;
    s32 size;
    s32 i;
    s32 j;

    if (g_MovieStreamCommand == 0 && g_MovieStreamState == MOVIE_STREAM_STATE_IDLE) {
        ArchiveSetIndex(0xC, 3);
        g_MovieStreamState = MOVIE_STREAM_STATE_READING;
        g_MovieStreamCommand = command;
        switch (command) {
        case 1:
            g_MovieStreamReadCount[1]++;
            g_MovieStreamBufferSize = MOVIE_VERIFY_SECTOR_SIZE;
            pBuffer = g_MovieStreamReferenceBuffer = HeapAlloc(MOVIE_VERIFY_SECTOR_SIZE, 0);
            for (i = 0; i < g_MovieStreamBufferSize / 4; i++) {
                pBuffer[i] = 0;
            }
            ArchiveReadFileFromCdSector(MOVIE_VERIFY_SECTOR, g_MovieStreamReferenceBuffer, g_MovieStreamBufferSize, 0,
                                        0);
            break;
        case 2:
            g_MovieStreamReadCount[2]++;
            g_MovieStreamBufferSize = ArchiveDecodeAlignedSize(7);
            pBuffer = g_MovieStreamReferenceBuffer = HeapAlloc(g_MovieStreamBufferSize, 0);
            for (i = 0; i < g_MovieStreamBufferSize / 4; i++) {
                pBuffer[i] = 0;
            }
            ArchiveReadFileToBuffer(7, g_MovieStreamReferenceBuffer, 0, 0);
            break;
        case 3:
            g_MovieStreamReadCount[3]++;
            g_MovieStreamSections = ArchiveStreamAllocQueueData(2, 0);
            if (g_MovieStreamSections != 0) {
                for (j = 0, size = g_MovieStreamSections[0].unk0; size > 0;
                     j++, size = g_MovieStreamSections[j].unk0) {
                    pData = (u32*)g_MovieStreamSections[j].unk4;
                    g_MovieStreamBufferSize = ArchiveDecodeAlignedSize(size);
                    for (i = 0; i < g_MovieStreamBufferSize / 4; i++) {
                        pData[i] = 0;
                    }
                }
                ArchiveStartStreamQueue(g_MovieStreamSections, 0, 0);
            } else {
                g_MovieStreamState = MOVIE_STREAM_STATE_IDLE;
                g_MovieStreamCommand = 0;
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
        case 5:
            g_MovieStreamReadCount[5]++;
            g_MovieStreamBufferSize = ArchiveDecodeAlignedSize(7);
            pBuffer = g_MovieStreamReferenceBuffer = HeapAlloc(g_MovieStreamBufferSize, 0);
            for (i = 0; i < g_MovieStreamBufferSize / 4; i++) {
                pBuffer[i] = 0;
            }
            ArchiveReadFileToBuffer(7, g_MovieStreamReferenceBuffer, 1, 0);
            break;
        case 6:
            g_MovieStreamReadCount[6]++;
            g_MovieStreamSections = ArchiveStreamAllocQueueData(2, 0);
            if (g_MovieStreamSections != 0) {
                for (j = 0, size = g_MovieStreamSections[0].unk0; size > 0;
                     j++, size = g_MovieStreamSections[j].unk0) {
                    pData = (u32*)g_MovieStreamSections[j].unk4;
                    g_MovieStreamBufferSize = ArchiveDecodeAlignedSize(size);
                    for (i = 0; i < g_MovieStreamBufferSize / 4; i++) {
                        pData[i] = 0;
                    }
                }
                ArchiveStartStreamQueue(g_MovieStreamSections, 1, 0);
            } else {
                g_MovieStreamState = MOVIE_STREAM_STATE_IDLE;
                g_MovieStreamCommand = 0;
            }
            break;
        case 7:
            g_MovieStreamReadCount[7]++;
            if (g_MovieDebugCounters == NULL) {
                g_MovieDebugCounters = (u32*)ArchiveAllocStreamFile(4, 0);
            }
            func_80029EB0(1, (int*)g_MovieDebugCounters, 0, 0, 1, 0, 0, 0, 0, 0);
            break;
        case 8:
            g_MovieStreamReadCount[8]++;
            if (g_MovieDebugCounters == NULL) {
                g_MovieDebugCounters = (u32*)ArchiveAllocStreamFile(4, 0);
            }
            func_80029EB0(1, (int*)g_MovieDebugCounters, 1, 0, 1, 0, 0, 0, 0, 0);
            break;
        case 11:
            if (g_MovieStreamMode == 2) {
                g_MovieStreamMode = 1;
            }
            g_MovieStreamReadCount[11]++;
            if (g_MovieDebugCounters == NULL) {
                g_MovieDebugCounters = (u32*)ArchiveAllocStreamFile(4, 0);
            }
            g_MovieStreamBufferSize = ArchiveDecodeAlignedSize(6);
            g_MovieStreamBytesLeft = g_MovieStreamBufferSize;
            pBuffer = g_MovieStreamReferenceBuffer = HeapAlloc(g_MovieStreamBufferSize, 0);
            g_MovieStreamWritePtr = pBuffer;
            for (i = 0; i < g_MovieStreamBufferSize / 4; i++) {
                pBuffer[i] = 0;
            }
            ArchiveReadFileToBuffer(6, g_MovieDebugCounters, 1, 0x100);
            break;
        case 12:
            if (g_MovieStreamMode == 2) {
                g_MovieStreamMode = 1;
            }
            g_MovieStreamReadCount[12]++;
            if (g_MovieDebugCounters == NULL) {
                g_MovieDebugCounters = (u32*)ArchiveAllocStreamFile(4, 0);
            }
            g_MovieStreamSections = ArchiveStreamAllocQueueData(2, 0);
            if (g_MovieStreamSections == 0) {
                g_MovieStreamState = MOVIE_STREAM_STATE_IDLE;
                g_MovieStreamCommand = 0;
            } else {
                size = g_MovieStreamSections[0].unk0;
                g_MovieStreamBytesLeft = ArchiveDecodeAlignedSize(size);
                g_MovieStreamWritePtr = (u32*)g_MovieStreamSections[0].unk4;
                g_MovieStreamSectionIndex = 0;
                for (j = 0; size > 0; j++, size = g_MovieStreamSections[j].unk0) {
                    pData = (u32*)g_MovieStreamSections[j].unk4;
                    g_MovieStreamBufferSize = ArchiveDecodeAlignedSize(size);
                    for (i = 0; i < g_MovieStreamBufferSize / 4; i++) {
                        pData[i] = 0;
                    }
                }
                ArchiveChangeStreamingFile(g_MovieDebugCounters);
                ArchiveStartStreamQueue(g_MovieStreamSections, 1, 0x100);
            }
            break;
        case 13:
            g_MovieStreamMode = 2;
            g_MovieStreamReadCount[13]++;
            if (g_MovieDebugCounters != NULL) {
                HeapFree(g_MovieDebugCounters);
            }
            g_MovieDebugCounters = (u32*)ArchiveAllocStreamFile(0x40, 0);
            ArchiveSetIndex(0x18, 0);
            ArchiveReadFileToBuffer(3, g_MovieDebugCounters, 0, 0x200);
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
    if (++g_MoviePlayTimeFrames >= 0x3C) {
        g_MoviePlayTimeFrames = 0;
        g_MoviePlayTimeSeconds++;
    }
}

extern s32 ArchiveGetDiscNumber(void);
extern s32 func_80072A08(s32 discNumber, s32 step, s32* pResult, s32* pCdResult);

#define MOVIE_DISC_CHANGE_STEPS 9
#define MOVIE_DISC_CHANGE_NOT_PLAYSTATION 1
#define MOVIE_DISC_CHANGE_NOT_XENOGEARS 2
#define MOVIE_DISC_CHANGE_SAME_DISC 3
#define MOVIE_DISC_CHANGE_RETRY 4
#define MOVIE_PAD_ACTION_LEAVE 2

// The debug screen that walks the drive through a disc swap, one step at a time.
void func_80072480(void) {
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
        ClearOTagR(pNext->ot, 0x20);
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
        FontPrintf(D_8006FC6C);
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
            step = func_80072A08(3 - ArchiveGetDiscNumber(), step, &result, &cdResult);
        }
        if ((g_MoviePadButtons & 0x40) != 0 && (g_MoviePrevPadButtons & 0x40) == 0) {
            if (step >= 1 && step <= 7) {
                step++;
            }
        }
        if ((g_MoviePadButtons & 0x800) != 0 && (g_MoviePrevPadButtons & 0x800) == 0) {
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
        func_80072F98((POLY_G4*)g_MovieDebugDrawBuffer->ot, &g_MovieDebugDrawBuffer->polyG4[0], 8, 0x14, 0x130, 0xC0);
        MovieUpdateGlowPoly((POLY_G4*)g_MovieDebugDrawBuffer->ot, &g_MovieDebugDrawBuffer->polyG4[1], 7, 0x13, 0x132,
                            0xC2);
        DrawSync(0);
        Vsync(0);
        PutDrawEnv(&g_MovieDebugDrawBuffer->drawEnv);
        PutDispEnv(&g_MovieDebugDrawBuffer->dispEnv);
        DrawOTag(&g_MovieDebugDrawBuffer->ot[0x1F]);
        if (action == MOVIE_PAD_ACTION_LEAVE) {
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
        Vsync(3);
        while (CdControlB(8, 0, g_MovieCdControlResult) == 0) {
        }
    }
}

void MovieReadPcFile(char* pName, char* pBuffer, int len) {
    int fd;

    fd = PCopen(pName, 0, 0);
    PCread(fd, pBuffer, len);
    PCclose(fd);
}

// The record at the head of a movie disc: the letters "DSn", the disc's number
// as a digit, then "_XEN".
typedef struct {
    /* 0x0 */ char unk0[3];
    /* 0x3 */ u_char discDigit;
    /* 0x4 */ u32 magic;
    /* 0x8 */ u32 unk8[2];
} MovieDiscHeader; // Size: 0x10

#define MOVIE_DISC_MAGIC 0x4E45585F // "_XEN"
#define MOVIE_DISC_HEADER_SECTOR 0x17
#define MOVIE_DISC_TABLE_SECTOR 0x18
#define MOVIE_DISC_TABLE_SIZE 0x8000
#define MOVIE_DISC_FILE_ID_SECTOR 0x28
#define MOVIE_DISC_FILE_ID_SIZE 0x7A
#define MOVIE_DEBUG_TABLE_SIZE 0x40000
#define MOVIE_DISC_CHANGE_DONE 9
#define MOVIE_CD_STATUS_SIZE 0x10

extern u32 g_ArchiveTable;
extern u32 g_ArchiveHeader;
extern u32 g_ArchiveDebugTable;
extern void MovieReadPcFile(char* pName, char* pBuffer, int len);

// Exact under gcc 2.6.0 -G0: movie.bin checks OK with this body. Blocked only by the unit's -G8: cc1 then writes every string and constant ahead of all code (MIPS file switching), so they land before the stubs' asm rodata instead of between the jump tables. Needs movie/main/misc1 on the XenoMovie260G0 preset (branch round-s1-movie-g0).
s32 func_80072A08(s32 discNumber, s32 step, s32* pResult, s32* pCdResult) {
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
                    *pResult = 1;
                } else if (cdResult != 0) {
                    step++;
                }
                if (cdResult == 0) {
                    step = 5;
                }
                break;
            case 8:
                ArchiveCdSetMode(CdlModeSpeed | 0x20);
                ArchiveCdDataSync(0);
                Vsync(3);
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
                        *pResult = 3;
                    }
                } else {
                    *pResult = 2;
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
// PARKED at 98.67% under the unit's gcc 2.6.0 preset: retail's EXACT size (912
// bytes) and instruction multiset. The only difference is the POSITION of two
// prologue pairs and of one latch increment: retail forms `lui s3 / addiu s3,
// g_MovieDarkFadeSteps` (and `addiu s3,s3,4`) BETWEEN the -1 colour pair and the
// -2 pair, gcc at the end of the preheader / after the last source increment.
// Everything else, including `i = 0` placed first (which retail also has, and
// which is what made its twin MovieUpdateGlowPoly match), is identical.
// Load-bearing, measured: the three `*(volatile u_char*)pColR` reads of the sums
// are what reproduce retail's RE-READ of the current colour after the three
// divisions (three lbu); the plain `*pColR` form lets gcc CSE the byte and lands
// at 84 bytes short. An explicit `s32* pStep` local (to get the steps pointer
// formed earlier) changes the durations access and lands at 880 bytes / 93.25%.
// MEASURED (round 236, un-parked unchanged): 98.67%, 912 bytes, retail's exact
// multiset. Re-measured negatives: `if (i == 0) { pColR = ...; pTargetR = ...; }`
// 98.67% (no change - block notes do not move the insertion point); `s32* pStep =
// g_MovieDarkFadeSteps;` with `pStep[i]` 91.72% / 932 bytes (the pointer takes s5
// and pColB moves to s3, so every prologue row shifts); `s32* pStep` with `*pStep`
// + `pStep++` 93.34% / 880 bytes (both arrays become pointer bivs and `i` moves to
// s1). The biv is not reachable from the source, so retail's order would need
// those two defs to be loop-hoisted movables, i.e. the assignments to live INSIDE
// the loop - which no plausible source does. Preset screen: unit preset 98.67,
// cdk 89.61.
// ROUND 419 (new measurements, no new best): the residual IS source-reachable in
// the TYPED form but not together with the re-reads. Writing all six colour walks
// as `g_MovieDarkColours[i].r/.g/.b` and `g_MovieDarkTargetColours[i].r/.g/.b`
// (no pointer locals) emits retail's EXACT preheader order - colours base at +2,
// target base at +2, then the -1/-1 and -2/-2 derived givs AROUND the steps base,
// and the same order in the latch - but scores 90.47% / 896 bytes / 222 insns
// because gcc CSEs the three sum reads that retail re-reads (the 4 missing
// insns). Making those three reads volatile on the typed form costs the giv
// derivation entirely: 81.67% / 992 bytes / 246 insns. Dropping the two R pointer
// locals and reading `pColB[-2]` / `pTargetB[-2]` instead folds the -2 offsets
// inline as displacements with no derived giv: 95.77% / 904 bytes / 224 insns.
// The hybrid (a source `s32* pStep` walking pointer kept, durations still indexed
// by `i`) hoists the durations base into a register and shrinks the frame to
// 0x48: 93.25% / 880 bytes / 218 insns. So the ordering is only produced by the
// six-derived-giv shape, and that shape cannot also produce the re-reads.
// ROUND 473 (re-measurements, no new best): 98.67% / 912 bytes confirmed, and the
// three negatives above reproduce EXACTLY (typed 90.47 / 896 / 222, typed with
// `*(volatile u_char*)&g_MovieDarkColours[i].r` sums 81.67 / 992 / 246, `pSteps`
// walking pointer with `pSteps++` placed between `pTargetG += 4` and `pColR += 4`
// - i.e. at retail's latch position - 93.34 / 880 / 218). Two facts pinned down:
// (1) the typed form's 4 missing insns are the three sum re-reads PLUS the
// `lw t0,0x18(sp)` reload of the spilled colour.g pointer (the typed form keeps
// colour.g in a register), so no single plain read spelling can close it; (2) a
// source steps pointer makes 2.6.0 hoist the DURATIONS base into a register and
// shift every colour pointer by one, so retail's `lui/addiu` steps group cannot
// be a source statement in this register budget. The park below is the best body.
// ROUND 551 (re-measured 98.67% / 912 bytes, no new best): the whole residual is
// the SLOT of ONE giv: retail emits the `g_MovieDarkFadeSteps` base init and its
// `+4` between the -1 pair (pColG/pTargetG) and the -2 pair (pColR/pTargetR), this
// body emits both after the -2 pair - preheader and latch agree, so it is the giv
// list order, not the code. Moving the two -2 assignments in the SOURCE (after the
// setXY4 call instead of before it) leaves the diff byte-identical, so the insert
// order does not follow preheader statement order; nothing source-level reaches it.
// ROUND 596 (un-parked, re-measured live: 98.67% / 912 bytes / 226 insns, retail's
// exact multiset; 4 scored shapes, no new best): residual unchanged - the
// g_MovieDarkFadeSteps giv init AND its latch +4 sit LAST in mine where retail has
// them between the -1 pair (pColG/pTargetG) and the -2 pair (pColR/pTargetR); the
// remaining head lines (D_80076F8E vs g_MovieDarkColours+2) are the same linked
// bytes, a symbol-naming artifact of the expected object, not a residual. Two NEW
// negatives this round, both byte-identical to the park: a `do { } while (0);`
// barrier between the -1 and the -2 assignments, and deriving the -2 pair from the
// -1 pair (pColR = pColG - 1, which folds back to addiu s7,s5,-2). Below 99%, so
// no permuter run. Only the six-source-biv body reproduces retail's three sum
// re-reads, and that body cannot carry the steps giv; the typed body has retail's
// order but CSEs the re-reads. Both halves are exclusive - closed.
// ROUND 636 (un-parked, re-measured live: 98.67% / 912 bytes / 226 insns, retail's
// exact instruction multiset; 2 real hunks = 4 instruction slots, the rest is the
// D_80076F8E-vs-g_MovieDarkColours+2 symbol display that links to the same bytes).
// Residual, unchanged from rounds 551/596: retail's preheader is s5 colB / s4
// targetB / t0 colG / s8 targetG / s3 STEPS / s7 colR / s6 targetR and its latch
// s5,s4,s8,s3,s7,s6, while this body emits the whole s3 group last (latch too),
// i.e. the s3 group belongs in slot 5 of 7. NEW datum this round, and it is the
// reason the six colour slots DO agree: the hoisted-movable order is the REVERSE of
// the six pointers' first use in the loop body (*pColR = *pTargetR; *pColG =
// *pTargetG; *pColB = *pTargetB; gives targetR,colR,targetG,colG,targetB,colB ->
// colB,targetB,colG,targetG,colR,targetR), so the six are movable hoists, whereas
// the steps base is a loop.c giv INSERTION (see lever a-giv-init-loop-c-inserts-
// lands-after-the-movable-base-hoists-so-a-source-accumulator-init-does-not) and an
// insertion is emitted after every hoisted movable, never in source position - a
// source pStep becomes a movable and goes FIRST in that list instead (91.72 /
// 932, or 93.34 / 880 with pStep++, both measured in round 236/473). So the slot is
// not reachable from the source in this register budget: park, do not re-brief.
// ROUND 656 (un-parked, re-measured live: 98.67% / 912 bytes / 226 insns, retail's
// exact instruction multiset; 1 diff run + 1 permuter run, no new best): residual
// unchanged from rounds 551/596/636 - the g_MovieDarkFadeSteps base group sits after
// the whole -2 pair in the preheader and last in the latch where retail has it in slot
// 5 of 7 / slot 4 of 6, i.e. between the -1 pair and the -2 pair in BOTH places. lever.py
// (a-giv-init-loop-c-inserts-... plus its round-636 corollary, which was measured on
// this very function) records the movable/insertion split as giving head-or-tail only,
// so retail's middle slot is not a source position. NEW negative this round: the
// permuter (3 min, base=165) returned PERMUTER_BETTER 155 = swapping the two latch
// increments pColR += 4 / pTargetR += 4; ported and measured it is 98.71% / 912 bytes
// but 24 differing lines against this body's 22 and it INVERTS retail's latch order
// (s6 before s7), so it is an objdiff-fuzzy artifact, not a find - reverted, this body
// is the best. Below 99%, so no further permuter run.
// ROUND 668 (un-parked, re-measured live: 98.67% / 912 bytes / 226 insns = retail's
// exact multiset; 4 scored runs, no new best). Residual unchanged: the steps group
// (lui/addiu g_MovieDarkFadeSteps in the preheader, addiu s3,s3,4 in the latch) is
// emitted LAST where retail has it in slot 5 of 7 and 4 of 6, i.e. between the -1
// pair (colG/targetG) and the -2 pair (colR/targetR).
// NEW DATUM, and it explains why the slot is not a source position: this function's
// twin is MovieUpdateGlowPoly (matched, same file). Its retail does NOT
// strength-reduce either array - it recomputes both element pointers from i<<2 each
// iteration - while THIS retail has BOTH arrays as loop bivs, steps in a register and
// the durations byte offset in a spilled giv that re-forms symbol+offset at every use
// (lw t0,0x20(sp) / lui at / addu at,at,t0 / lw lo(at)). The 98.67 body reproduces
// the durations form EXACTLY (0x20(sp) spill, s1 scratch, per-use at), so the steps
// base cannot be a preheader statement here: it is giv insert number one, and its slot
// is the giv list's order, not the source's.
// Three new negatives, each one scored run: a source s32* pStep in the -2 pair's slot
// with *pStep and pStep += 4 (its slot IS retail's, but the source pointer makes the
// durations giv register-allocated, so the 0x20 spill and the per-use at all vanish)
// 93.34% / 880 / 218 - re-confirms round 473 and is the measured proof of the sentence
// above; the -2 pair moved into the loop so gcc might hoist it (it cannot: pColB is a
// biv) 90.97% / 920 / 228; pStep for the compare and the zero store with
// g_MovieDarkFadeSteps[i] in the three divisions 92.72% / 908 / 225. Moving the insert
// slot needs the durations giv created after a steps STATEMENT, which is exactly what
// the 880-byte body cannot do. Below 99%, so no permuter run.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/movie/nonmatchings/main/misc1", func_80072F98);
#else
void func_80072F98(POLY_G4* pPoly0, POLY_G4* pPoly1, s32 x, s32 y, s32 w, s32 h) {
    s32 i;
    s32 r;
    s32 g;
    s32 b;
    s32 dr;
    s32 dg;
    s32 db;
    u_char* pColR;
    u_char* pColG;
    u_char* pColB;
    u_char* pTargetR;
    u_char* pTargetG;
    u_char* pTargetB;

    i = 0;
    pColB = &g_MovieDarkColours[0].b;
    pTargetB = &g_MovieDarkTargetColours[0].b;
    pColG = pColB - 1;
    pTargetG = pTargetB - 1;
    pColR = pColB - 2;
    pTargetR = pTargetB - 2;

    setXY4(pPoly1, x, y, x + w, y, x, y + h, x + w, y + h);

    for (; i < 4; i++) {
        if (++g_MovieDarkFadeSteps[i] > g_MovieDarkFadeDurations[i]) {
            g_MovieDarkFadeSteps[i] = 0;
            g_MovieDarkFadeDurations[i] = (MovieGetRandomNumber() & 0xFF) + 0x20;
            *pColR = *pTargetR;
            *pColG = *pTargetG;
            *pColB = *pTargetB;
            *pTargetR = (MovieGetRandomNumber() & 0xFF) / 32 + 8;
            *pTargetG = 8;
            *pTargetB = (MovieGetRandomNumber() & 0xFF) / 3 + 0x10;
        }

        dr = (*pTargetR - *pColR) * g_MovieDarkFadeSteps[i] / g_MovieDarkFadeDurations[i];
        dg = (*pTargetG - *pColG) * g_MovieDarkFadeSteps[i] / g_MovieDarkFadeDurations[i];
        db = (*pTargetB - *pColB) * g_MovieDarkFadeSteps[i] / g_MovieDarkFadeDurations[i];
        r = *(volatile u_char*)pColR + dr;
        g = *(volatile u_char*)pColG + dg;
        b = *(volatile u_char*)pColB + db;

        switch (i) {
        case 0:
            pPoly1->r0 = r;
            pPoly1->g0 = g;
            pPoly1->b0 = b;
            break;
        case 1:
            pPoly1->r1 = r;
            pPoly1->g1 = g;
            pPoly1->b1 = b;
            break;
        case 2:
            pPoly1->r2 = r;
            pPoly1->g2 = g;
            pPoly1->b2 = b;
            break;
        case 3:
            pPoly1->r3 = r;
            pPoly1->g3 = g;
            pPoly1->b3 = b;
            break;
        }

        pColB += 4;
        pTargetB += 4;
        pColG += 4;
        pTargetG += 4;
        pColR += 4;
        pTargetR += 4;
    }

    pPoly1->tag = (pPoly1->tag & 0xFF000000) | (pPoly0->tag & 0xFFFFFF);
    pPoly0->tag = (pPoly0->tag & 0xFF000000) | ((u32)pPoly1 & 0xFFFFFF);
}
#endif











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
    s32 r;
    s32 g;
    s32 b;
    s32 dr;
    s32 dg;
    s32 db;
    u_char* pColR;
    u_char* pColG;
    u_char* pColB;
    u_char* pTargetR;
    u_char* pTargetG;
    u_char* pTargetB;

    i = 0;
    pColB = &g_MovieGlowColours[0].b;
    pTargetB = &g_MovieGlowTargetColours[0].b;
    pColG = pColB - 1;
    pTargetG = pTargetB - 1;
    pColR = pColB - 2;
    pTargetR = pTargetB - 2;

    setXY4(pPoly1, x, y, x + w, y, x, y + h, x + w, y + h);

    for (; i < 4; i++) {
        if (++g_MovieGlowFadeSteps[i] > g_MovieGlowFadeDurations[i]) {
            g_MovieGlowFadeSteps[i] = 0;
            g_MovieGlowFadeDurations[i] = (MovieGetRandomNumber() & 0xFF) + 0x20;
            *pColR = *pTargetR;
            *pColG = *pTargetG;
            *pColB = *pTargetB;
            *pTargetR = 0xFF;
            *pTargetG = 0xFF;
            *pTargetB = (MovieGetRandomNumber() & 0x3F) - 0x42;
        }

        dr = (*pTargetR - *pColR) * g_MovieGlowFadeSteps[i] / g_MovieGlowFadeDurations[i];
        dg = (*pTargetG - *pColG) * g_MovieGlowFadeSteps[i] / g_MovieGlowFadeDurations[i];
        db = (*pTargetB - *pColB) * g_MovieGlowFadeSteps[i] / g_MovieGlowFadeDurations[i];
        r = *(volatile u_char*)pColR + dr;
        g = *(volatile u_char*)pColG + dg;
        b = *(volatile u_char*)pColB + db;

        switch (i) {
        case 0:
            pPoly1->r0 = r;
            pPoly1->g0 = g;
            pPoly1->b0 = b;
            break;
        case 1:
            pPoly1->r1 = r;
            pPoly1->g1 = g;
            pPoly1->b1 = b;
            break;
        case 2:
            pPoly1->r2 = r;
            pPoly1->g2 = g;
            pPoly1->b2 = b;
            break;
        case 3:
            pPoly1->r3 = r;
            pPoly1->g3 = g;
            pPoly1->b3 = b;
            break;
        }

        pColB += 4;
        pTargetB += 4;
        pColG += 4;
        pTargetG += 4;
        pColR += 4;
        pTargetR += 4;
    }

    pPoly1->tag = (pPoly1->tag & 0xFF000000) | (pPoly0->tag & 0xFFFFFF);
    pPoly0->tag = (pPoly0->tag & 0xFF000000) | ((u32)pPoly1 & 0xFFFFFF);
}

extern u_char D_8004FE44[];
extern u_char D_8004FE45;
extern u_char D_8004FE46;
extern u_char D_8004FE47;
extern s16 D_8005A4B8;
extern u16 D_80062514;
extern s32 D_801E89D4;
extern s32 D_80077398;
extern s32 D_800773A0;
extern s32 D_800773A4;
extern s32 D_800773A8;
extern s32 D_8007743C;
extern s32 D_80077440;
extern s32 D_80077444;
extern s32 D_80077450;
extern s32 g_MovieStreamFileIndex;
extern s32 g_MovieTotalFrames;
extern s32 g_MovieLoopPlayback;
extern s32 g_MovieStreamArchiveSection;
extern s32 g_MovieStreamRgb24;
extern s32 g_MoviePadToggleFlag;
extern void ChangeGameState(s32 state);
extern void MainLoop(s32 errorCode);
extern void HeapChangeCurrentUser(u_int userTag, char** pContentTypes);
extern void SoundSetCdVolumeWithFade(s32 targetVolume, s32 fadeFrames);
extern void* FontLoadFont(s32, s32, s32, s32, s32, u32, s32, s32, s32, s32, void*);
extern void SetDispMask(int mask);
extern void GameCheckAndHandleSoftReset(void);
extern void func_801D3538(int, int, int, int, int, int, int);
extern void func_801D43B0(void);
extern s32 MovieStartStreamWithMode(u8 mode);
extern void MovieResetPlaybackAndClearScreen(void);
extern void MovieDebugSectorViewer(void);
extern s32 MovieCheckStreamFileHeader(void);
extern s32 func_80074BA4(s32 nFrame);
extern void func_80075D8C(void);
extern s32 MovieUpdatePadCursor(s32 arg0, s32 arg1, s32* pOut);

#define MOVIE_FRAME_MAX 0x1FFF
#define MOVIE_FILE_COUNT 0x40
#define MOVIE_CHANNEL_COUNT 8
#define MOVIE_SECTION_COUNT 3
#define MOVIE_PAD_ACTION_SELECT 2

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

// The movie overlay's entry point: plays the movie the main executable asked
// for, or runs the movie debug menu.
// 99.17% under gcc 2.6.0 -G0, retail's exact 4032 bytes (1008 insns), same instructions.
// Residual: one scheduling slot. In the initialisation block retail loads the constant
// 1 (li v1,1) after the SetDefDrawEnv arguments (li a3,0x140) and before the
// D_80077450 store; ours loads it just after li s0,0xF0, before lui s1.
// Tried: literal 1s / chained assignment (99.08), the assignment moved between the
// stores (99.17), a user pointer for the draw buffers (99.13), do-while barriers,
// permuter 8 min (no gain). Holding the 1 in frame is what gives 99.17.
// Needs movie/main/misc1 on -G0 for its string literals.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/movie/nonmatchings/main/misc1", func_800737EC);
#else
void func_800737EC(void) {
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

    HeapChangeCurrentUser(4, 0);
    ArchiveSetIndex(0x18, 0);
    SoundSetCdVolumeWithFade(0, 0);
    DrawSync(0);
    Vsync(0);
    SetDispMask(0);
    pTop = HeapAlloc(4, 1);
    pReserved = HeapAlloc(((u32)pTop & 0xFFFFFF) + 0xFFE2CFF8, 1);
    HeapFree(pTop);
    ArchiveReadFileToBuffer(1, pReserved, 0, 0);
    ArchiveCdDataSync(0);
    func_801D3538(0x140, 0x100, 0x80, 0x10, 0x20, 0x800, 3);
    D_80077450 = ArchiveGetDebugTable();
    D_800773A0 = -1;
    g_MovieTotalFrames = 0xC80;
    g_MovieHeapDebugEnabled = 0;
    g_MoviePadToggleFlag = 0;
    frame = 1;
    g_MovieStreamRgb24 = frame;
    g_MovieStreamArchiveSection = frame;
    g_MovieStreamFileIndex = 0;
    D_800773A4 = frame;
    D_80077398 = frame;
    D_80077444 = 2;
    D_8007743C = 0;
    D_800773A8 = 0;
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
    if (D_80077450 != 0) {
        Vsync(2);
        g_MoviePadButtons = ControllerGetButtonState(0);
    } else {
        g_MoviePadButtons = 0;
    }

    if (D_8004FE44[0] != 0xFF && (g_MoviePadButtons & 0x100) == 0) {
        D_80077440 = 0;
        D_80077398 = 1;
        D_800773A4 = 1;
        g_MovieStreamArchiveSection = D_8004FE44[0] & 0x7F;
        g_MovieStreamFileIndex = D_8004FE45;
        if (D_8004FE44[0] & 0x80) {
            g_MovieTotalFrames = D_80062514;
        } else {
            g_MovieTotalFrames = 0xE9;
        }
        MovieStartStreamWithMode(D_8004FE47);
        func_801D43B0();
        HeapFree(pReserved);
        ChangeGameState(D_8004FE46);
        MainLoop(0);
    }

    MovieInitDarkPoly(&g_MovieDebugDrawBuffers[0].polyG4[0], &g_MovieDebugDrawBuffers[1].polyG4[0], 0, 0, 0, 0);
    MovieInitGlowPoly(&g_MovieDebugDrawBuffers[0].polyG4[1], &g_MovieDebugDrawBuffers[1].polyG4[1], 0, 0, 0, 0);
    FontLoadFont(0x10, 0x10, 0x280, 0xF0, 0x400, 0, 0x280, 0, 0x280, 0x100, NULL);
    D_80077440 = 1;
    SetDispMask(1);

    while (1) {
        pNext = &g_MovieDebugDrawBuffers[0];
        if (g_MovieDebugDrawBuffer == pNext) {
            pNext = &g_MovieDebugDrawBuffers[1];
        }
        g_MovieDebugDrawBuffer = pNext;
        g_MovieDebugBufferParity = 1 - g_MovieDebugBufferParity;
        ClearOTagR(pNext->ot, 0x20);
        if (D_80077450 == 0) {
            FontPrintf("  [ MOVIE CD-ROM MODE1 DISK %1d ]  \n\n", ArchiveGetDiscNumber());
        } else if (D_80077450 == -1) {
            FontPrintf("  [ MOVIE CD-ROM MODE2 DISK %1d ]  \n\n", ArchiveGetDiscNumber());
        } else {
            FontPrintf("  [ MOVIE PC HDD MODE  DISK %1d ]  \n\n", ArchiveGetDiscNumber());
        }
        FontPrintf("    ERROR %2d Sect %2d:%2d FM%3d\n", g_ArchiveReadRetryCount, g_ArchiveCdHaltCompleteCount,
                   g_ArchiveCdHaltErrorCount, D_8005A4B8);
        FontPrintf("    LesMem%2d NoMem%2d Skp%3d\n", D_8005A49C, g_ArchiveCdReadRetryExhaustedCount, D_801E89D4,
                   D_80062514);
        step = 1;
        direction = MovieUpdatePadCursor(0, MOVIE_MENU_ITEM_COUNT - 1, &action);
        if (g_MoviePadButtons & 0x10) {
            step = 0x20;
        }
        if (g_MoviePadButtons & 0x80) {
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
            D_800773A4 = 1;
            D_800773A8 = 0;
            D_8007743C = 0;
            D_80077444 = 2;
        }
        if (g_MovieCursorIndex == MOVIE_MENU_NUMBER && direction != 0) {
            g_MovieStreamFileIndex += direction;
            if (g_MovieStreamFileIndex < 0) {
                g_MovieStreamFileIndex = MOVIE_FILE_COUNT - 1;
            }
            if (g_MovieStreamFileIndex >= MOVIE_FILE_COUNT) {
                g_MovieStreamFileIndex = 0;
            }
            D_800773A4 = 1;
            D_800773A8 = 0;
            D_8007743C = 0;
            D_80077444 = 2;
        }
        if (g_MovieCursorIndex == MOVIE_MENU_START_FRAME && direction != 0) {
            D_800773A4 += direction * step;
            if (D_800773A4 <= 0) {
                D_800773A4 = 1;
            }
            if (D_800773A4 > MOVIE_FRAME_MAX) {
                D_800773A4 = MOVIE_FRAME_MAX;
            }
            if (D_800773A4 > g_MovieTotalFrames) {
                D_800773A4 = g_MovieTotalFrames;
            }
            D_80077444 = 1;
        }
        if (g_MovieCursorIndex == MOVIE_MENU_START_FRAME && action == MOVIE_PAD_ACTION_SELECT && D_80077444 == 1) {
            D_800773A8 = func_80074BA4(D_800773A4);
            if (D_800773A4 >= g_MovieTotalFrames) {
                g_MovieTotalFrames = D_800773A4;
                D_8007743C = 0;
            }
            D_80077444 = 2;
        }
        if (g_MovieCursorIndex == MOVIE_MENU_END_FRAME && direction != 0) {
            g_MovieTotalFrames += direction * step;
            if (g_MovieTotalFrames <= 0) {
                g_MovieTotalFrames = 1;
            }
            if (g_MovieTotalFrames > MOVIE_FRAME_MAX) {
                g_MovieTotalFrames = MOVIE_FRAME_MAX;
            }
            if (g_MovieTotalFrames < D_800773A4) {
                g_MovieTotalFrames = D_800773A4;
            }
            D_8007743C = 0;
        }
        if (g_MovieCursorIndex == MOVIE_MENU_END_FRAME && action == MOVIE_PAD_ACTION_SELECT && D_8007743C == 0) {
            frame = MovieCheckStreamFileHeader();
            if (frame >= 0) {
                g_MovieTotalFrames = frame;
                D_8007743C = 1;
                if (D_800773A4 >= frame) {
                    D_800773A4 = frame;
                    D_80077444 = 1;
                }
            } else {
                D_8007743C = 2;
            }
        }
        if (g_MovieCursorIndex == MOVIE_MENU_CHANNEL && direction != 0) {
            D_80077398 += direction;
            if (D_80077398 < 0) {
                D_80077398 = MOVIE_CHANNEL_COUNT - 1;
            }
            if (D_80077398 >= MOVIE_CHANNEL_COUNT) {
                D_80077398 = 0;
            }
        }
        if (g_MovieCursorIndex == MOVIE_MENU_SCREEN_MODE && direction != 0) {
            g_MovieStreamRgb24 = 1 - g_MovieStreamRgb24;
        }
        if (g_MovieCursorIndex == MOVIE_MENU_SCREEN_DRAW) {
            if (direction != 0) {
                D_800773A0 = (direction * step + D_800773A0) & 0xFF;
            }
            if (action == MOVIE_PAD_ACTION_SELECT) {
                D_800773A0 = -1;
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
                if (g_MovieStreamArchiveSection == 0) {
                    FontPrintf("PICTURE ONLY\n");
                } else if (g_MovieStreamArchiveSection == 1) {
                    FontPrintf("PICTURE+ADPCM\n");
                } else if (g_MovieStreamArchiveSection == 2) {
                    FontPrintf("ADPCM ONLY\n");
                }
                break;
            case MOVIE_MENU_NUMBER:
                FontPrintf(" MOVIE NUMBER %4d\n\n", g_MovieStreamFileIndex);
                break;
            case MOVIE_MENU_START_FRAME:
                FontPrintf(" START FRAME  %4d ", D_800773A4);
                if (D_80077444 == 1) {
                    FontPrintf("SET");
                }
                if (D_80077444 == 2) {
                    if (D_800773A8 < 0) {
                        FontPrintf("EOF");
                    } else {
                        FontPrintf("+%4dSECT", D_800773A8);
                    }
                }
                FontPrintf("\n");
                break;
            case MOVIE_MENU_END_FRAME:
                FontPrintf(" END   FRAME  %4d ", g_MovieTotalFrames);
                if (D_8007743C == 0) {
                    FontPrintf("SET");
                }
                if (D_8007743C == 2) {
                    FontPrintf("???");
                }
                FontPrintf("\n");
                break;
            case MOVIE_MENU_CHANNEL:
                FontPrintf(" MOVIE CHANNEL %3d\n", D_80077398);
                break;
            case MOVIE_MENU_SCREEN_MODE:
                FontPrintf(" SCREEN MODE  ");
                FontPrintf(g_MovieStreamRgb24 ? "24 BIT COLOR" : "16 BIT COLOR");
                FontPrintf("\n");
                break;
            case MOVIE_MENU_SCREEN_DRAW:
                FontPrintf(" SCREEN DRAW  ");
                if (D_800773A0 < 0) {
                    FontPrintf("ALL");
                } else {
                    FontPrintf("%3d", D_800773A0);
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
            HeapDebugDump(1, 0, 6, 0x808D);
        }
        FontDrawLetters(g_MovieDebugDrawBuffer->ot);
        func_80072F98((POLY_G4*)g_MovieDebugDrawBuffer->ot, &g_MovieDebugDrawBuffer->polyG4[0], 0x14, 0xC, 0x11C,
                      0xC6);
        MovieUpdateGlowPoly((POLY_G4*)g_MovieDebugDrawBuffer->ot, &g_MovieDebugDrawBuffer->polyG4[1], 0x13, 0xB, 0x11E,
                            0xC8);
        DrawSync(0);
        Vsync(0);
        PutDrawEnv(&g_MovieDebugDrawBuffer->drawEnv);
        PutDispEnv(&g_MovieDebugDrawBuffer->dispEnv);
        DrawOTag(&g_MovieDebugDrawBuffer->ot[0x1F]);
        cursor = g_MovieCursorIndex;
        if ((cursor == MOVIE_MENU_TYPE || cursor == MOVIE_MENU_NUMBER || cursor == MOVIE_MENU_CHANNEL ||
             cursor == MOVIE_MENU_SCREEN_MODE || cursor == MOVIE_MENU_REWIND || cursor == MOVIE_MENU_START) &&
            action == MOVIE_PAD_ACTION_SELECT) {
            D_8005A49C = 0;
            g_ArchiveCdReadRetryExhaustedCount = 0;
            g_ArchiveCdHaltCompleteCount = 0;
            g_ArchiveCdHaltErrorCount = 0;
            MovieResetPlaybackAndClearScreen();
            g_MoviePadButtons = -1;
        }
        if (g_MovieCursorIndex == MOVIE_MENU_MONITOR && action == MOVIE_PAD_ACTION_SELECT) {
            MovieDebugSectorViewer();
        }
        if (g_MovieCursorIndex == MOVIE_MENU_CD_CHECK && action == MOVIE_PAD_ACTION_SELECT) {
            MovieRunDebugScreen();
        }
        if (g_MovieCursorIndex == MOVIE_MENU_FAT_CHECK && action == MOVIE_PAD_ACTION_SELECT) {
            func_80075D8C();
        }
        if (g_MovieCursorIndex == MOVIE_MENU_DISC_CHANGE && action == MOVIE_PAD_ACTION_SELECT) {
            func_80072480();
        }
        if (g_MovieCursorIndex == MOVIE_MENU_EXIT && action == MOVIE_PAD_ACTION_SELECT) {
            HeapFree(pReserved);
            MainLoop(0);
        }
        g_MovieCursorIndex = cursor;
        GameCheckAndHandleSoftReset();
    }
}
#endif

extern int ControllerGetButtonState(int controllerIndex);
extern s32 g_MovieCursorIndex;
extern s32 g_MovieHeapDebugEnabled;
extern s32 g_MoviePadToggleFlag;
extern s32 g_MoviePadRepeatCount;
extern s32 g_MoviePadRepeatDelay;

s32 MovieUpdatePadCursor(s32 arg0, s32 arg1, s32* pOut) {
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
            g_MoviePadRepeatDelay = 0x10;
            g_MoviePadRepeatCount = 0;
        }
    } else {
        g_MoviePadRepeatDelay = 0x10;
        g_MoviePadRepeatCount = 0;
    }
    if ((g_MoviePrevPadButtons & 0x1000) == 0 && (g_MoviePadButtons & 0x1000) != 0) {
        if (--g_MovieCursorIndex < arg0) {
            g_MovieCursorIndex = arg1;
        }
    }
    if ((g_MoviePrevPadButtons & 0x4000) == 0 && (g_MoviePadButtons & 0x4000) != 0) {
        if (++g_MovieCursorIndex > arg1) {
            g_MovieCursorIndex = arg0;
        }
    }
    *pOut = 0;
    if ((g_MoviePrevPadButtons & 0x10) == 0 && (g_MoviePadButtons & 0x10) != 0) {
        *pOut = 1;
    }
    if ((g_MoviePrevPadButtons & 0x20) == 0 && (g_MoviePadButtons & 0x20) != 0) {
        *pOut = 2;
    }
    if ((g_MoviePrevPadButtons & 0x40) == 0 && (g_MoviePadButtons & 0x40) != 0) {
        *pOut = 3;
    }
    if ((g_MoviePrevPadButtons & 0x80) == 0 && (g_MoviePadButtons & 0x80) != 0) {
        *pOut = 4;
    }
    if ((g_MoviePrevPadButtons & 0x100) == 0 && (g_MoviePadButtons & 0x100) != 0) {
        g_MoviePadToggleFlag = 1 - g_MoviePadToggleFlag;
    }
    if ((g_MoviePrevPadButtons & 0x800) == 0 && (g_MoviePadButtons & 0x800) != 0) {
        g_MovieHeapDebugEnabled = 1 - g_MovieHeapDebugEnabled;
    }
    if ((g_MoviePrevPadButtons & 0x2000) == 0 && (g_MoviePadButtons & 0x2000) != 0) {
        return 1;
    }
    if ((g_MoviePrevPadButtons & 0x8000) == 0 && (g_MoviePadButtons & 0x8000) != 0) {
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
