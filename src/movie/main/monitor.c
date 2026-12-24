#include "common.h"
#include "psyq/libcd.h"
#include "psyq/libgte.h"
#include "psyq/libgpu.h"
#include "system/archive.h"
#include "system/controller.h"
#include "movie/movie.h"
#include "system/font.h"
#include "psyq/libetc.h"
#include "system/memory.h"

// The ABSPOS/POS monitor dumps one CD sector as rows of MOVIE_MONITOR_ROW_BYTES bytes, a
// screenful of MOVIE_MONITOR_ROW_COUNT at a time, and scrolls to the last first-row that
// still fills the window.
#define MOVIE_MONITOR_ROW_BYTES 0x10
#define MOVIE_MONITOR_ROW_COUNT 12
#define MOVIE_MONITOR_LAST_FIRST_ROW (CD_SECTOR_SIZE / MOVIE_MONITOR_ROW_BYTES - MOVIE_MONITOR_ROW_COUNT)

// A dumped byte prints as a character while it is printable ASCII.
#define MOVIE_MONITOR_FIRST_PRINTABLE 0x20
#define MOVIE_MONITOR_PRINTABLE_COUNT 94

// The disc delivers 75 sectors a second: the steps the monitor's L1/R1 and L2/R2 take.
#define MOVIE_CD_SECTORS_PER_SECOND 75
#define MOVIE_CD_SECTORS_PER_MINUTE 4500

// Entries the FAT check lists at a time, and the entries the archive table holds
#define MOVIE_FAT_ROW_COUNT 20
#define MOVIE_ARCHIVE_ENTRY_COUNT 4681

extern s32 g_MoviePadButtons;
extern s32 g_MoviePrevPadButtons;

// .bss: the CD sector the viewer below reads, and the row it is scrolled to
extern s32 g_MovieDebugSector;
extern s32 g_MovieDebugSectorRow;
extern s32 g_MovieCursorIndex;

extern MovieDrawBuffer g_MovieDebugDrawBuffers[];
extern MovieDrawBuffer* g_MovieDebugDrawBuffer;
extern s32 g_MovieDebugBufferParity;
extern s32 g_MovieHeapDebugEnabled;

// One entry of the archive directory the file-size lookup below reads: a 3-byte
// sector index and a 4-byte size, little-endian. The same 0x7-byte record as
// ArchiveEntry in slus_006.64/system/libarchive.c, which owns the type.
typedef struct {
    /* 0x0 */ u8 sector[3];
    /* 0x3 */ u8 size[4];
} ArchiveEntry; // Size: 0x7

// Hex/ASCII dump of one CD sector, the "ABSPOS/POS" monitor screen: the pad scrolls a
// line cursor through the 0x800-byte sector buffer (rows of 0x10 bytes, 0xC rows shown)
// and steps the sector by one, by a screenful (0xC rows), by a second (0x4B sectors on a
// 75-sector-per-second disc) or by a minute (0x1194 = 4500 sectors), re-reading the
// sector only when it changed. Leaves with Circle.
void MovieDebugSectorViewer(void) {
    MovieDrawBuffer* pBuffer;
    MovieDrawBuffer* pBase;
    u8* pSectorData;
    u8* pHex;
    u8* pAscii;
    CdlLOC pos;
    s32 action;
    s32 cursor;
    s32 prevSector;
    s32 line;
    s32 i;
    u8 c;

    MovieClearFrameBuffer();
    pSectorData = HeapAlloc(CD_SECTOR_SIZE, 0);
    if (pSectorData == NULL) {
        return;
    }

    pBase = &g_MovieDebugDrawBuffers[0];
    SetDefDrawEnv(&pBase[0].drawEnv, 0, 0, 0x280, 0xF0);
    SetDefDispEnv(&pBase[0].dispEnv, 0, 0xF0, 0x280, 0xF0);
    SetDefDrawEnv(&pBase[1].drawEnv, 0, 0xF0, 0x280, 0xF0);
    SetDefDispEnv(&pBase[1].dispEnv, 0, 0, 0x280, 0xF0);
    // the two draw buffers' auto-clear flags and screen rects. Spelled through the
    // array, not through pBase: retail resolves every one of these ten addresses
    // itself (lui $at / sb|sh 0($at)) instead of using the base it already holds in
    // s1, which only the absolute spelling makes gcc do.
    g_MovieDebugDrawBuffers[0].drawEnv.isbg = 1;
    g_MovieDebugDrawBuffers[1].drawEnv.isbg = 1;
    g_MovieDebugDrawBuffers[0].dispEnv.screen.x = 0;
    g_MovieDebugDrawBuffers[0].dispEnv.screen.y = 0xA;
    g_MovieDebugDrawBuffers[0].dispEnv.screen.w = 0x100;
    g_MovieDebugDrawBuffers[0].dispEnv.screen.h = 0xD8;
    g_MovieDebugDrawBuffers[1].dispEnv.screen.x = 0;
    g_MovieDebugDrawBuffers[1].dispEnv.screen.y = 0xA;
    g_MovieDebugDrawBuffers[1].dispEnv.screen.w = 0x100;
    g_MovieDebugDrawBuffers[1].dispEnv.screen.h = 0xD8;
    ArchiveReadFileFromCdSector(g_MovieDebugSector, pSectorData, CD_SECTOR_SIZE, 0, 0);
    ArchiveCdDataSync(0);

    for (;;) {
        pBuffer = &g_MovieDebugDrawBuffers[0];
        if (g_MovieDebugDrawBuffer == pBuffer) {
            pBuffer = &g_MovieDebugDrawBuffers[1];
        }
        g_MovieDebugDrawBuffer = pBuffer;
        g_MovieDebugBufferParity = 1 - g_MovieDebugBufferParity;
        ClearOTagR(pBuffer->ot, ARRAY_COUNT(pBuffer->ot));
        FontPrintf("\n[ MONITOR ]\n");
        MovieUpdatePadCursor(0, 0, &action);

        prevSector = g_MovieDebugSector;
        if ((g_MoviePrevPadButtons & CTRL_BTN_UP) == 0 && (g_MoviePadButtons & CTRL_BTN_UP) != 0) {
            if (g_MovieDebugSectorRow > 0) {
                g_MovieDebugSectorRow--;
            }
        }
        if ((g_MoviePrevPadButtons & CTRL_BTN_TRIANGLE) == 0 && (g_MoviePadButtons & CTRL_BTN_TRIANGLE) != 0) {
            g_MovieDebugSectorRow -= MOVIE_MONITOR_ROW_COUNT;
            if (g_MovieDebugSectorRow < 0) {
                g_MovieDebugSectorRow = 0;
            }
        }
        if ((g_MoviePrevPadButtons & CTRL_BTN_DOWN) == 0 && (g_MoviePadButtons & CTRL_BTN_DOWN) != 0) {
            if (g_MovieDebugSectorRow < MOVIE_MONITOR_LAST_FIRST_ROW) {
                g_MovieDebugSectorRow++;
            }
        }
        if ((g_MoviePrevPadButtons & CTRL_BTN_CROSS) == 0 && (g_MoviePadButtons & CTRL_BTN_CROSS) != 0) {
            g_MovieDebugSectorRow += MOVIE_MONITOR_ROW_COUNT;
            if (g_MovieDebugSectorRow >= MOVIE_MONITOR_LAST_FIRST_ROW) {
                g_MovieDebugSectorRow = MOVIE_MONITOR_LAST_FIRST_ROW;
            }
        }
        if ((g_MoviePrevPadButtons & CTRL_BTN_LEFT) == 0 && (g_MoviePadButtons & CTRL_BTN_LEFT) != 0) {
            if (g_MovieDebugSector > 0) {
                g_MovieDebugSector--;
            }
        }
        if ((g_MoviePrevPadButtons & CTRL_BTN_RIGHT) == 0 && (g_MoviePadButtons & CTRL_BTN_RIGHT) != 0) {
            g_MovieDebugSector++;
        }
        if ((g_MoviePrevPadButtons & CTRL_BTN_L1) == 0 && (g_MoviePadButtons & CTRL_BTN_L1) != 0) {
            g_MovieDebugSector -= MOVIE_CD_SECTORS_PER_SECOND;
            if (g_MovieDebugSector < 0) {
                g_MovieDebugSector = 0;
            }
        }
        if ((g_MoviePrevPadButtons & CTRL_BTN_R1) == 0 && (g_MoviePadButtons & CTRL_BTN_R1) != 0) {
            g_MovieDebugSector += MOVIE_CD_SECTORS_PER_SECOND;
        }
        if ((g_MoviePrevPadButtons & CTRL_BTN_L2) == 0 && (g_MoviePadButtons & CTRL_BTN_L2) != 0) {
            g_MovieDebugSector -= MOVIE_CD_SECTORS_PER_MINUTE;
            if (g_MovieDebugSector < 0) {
                g_MovieDebugSector = 0;
            }
        }
        if ((g_MoviePrevPadButtons & CTRL_BTN_R2) == 0 && (g_MoviePadButtons & CTRL_BTN_R2) != 0) {
            g_MovieDebugSector += MOVIE_CD_SECTORS_PER_MINUTE;
        }
        if (prevSector != g_MovieDebugSector) {
            ArchiveReadFileFromCdSector(g_MovieDebugSector, pSectorData, CD_SECTOR_SIZE, 0, 0);
            ArchiveCdDataSync(0);
        }

        CdIntToPos(g_MovieDebugSector, &pos);
        FontPrintf("ABSPOS %8d POS %04x\nMINUTE %02x SECOND %02x SECTOR %02x\n\n", g_MovieDebugSector, g_MovieDebugSectorRow * MOVIE_MONITOR_ROW_BYTES, pos.minute, pos.second, pos.sector);
        // the row start is walked by the text column, the hex column has its own cursor
        pAscii = pSectorData + g_MovieDebugSectorRow * MOVIE_MONITOR_ROW_BYTES;
        pHex = pAscii;
        for (line = 0; line < MOVIE_MONITOR_ROW_COUNT; line++) {
            FontPrintf("%03x:", (line + g_MovieDebugSectorRow) * MOVIE_MONITOR_ROW_BYTES);
            for (i = 0; i < MOVIE_MONITOR_ROW_BYTES - 1; i++) {
                FontPrintf("%02x ", *pHex);
                pHex++;
            }
            FontPrintf("%02x", *pHex);
            pHex++;
            FontPrintf(":");
            for (i = 0; i < MOVIE_MONITOR_ROW_BYTES; i++) {
                c = *pAscii;
                if ((u32)(c - MOVIE_MONITOR_FIRST_PRINTABLE) < MOVIE_MONITOR_PRINTABLE_COUNT) {
                    FontPrintf("%c", c);
                } else {
                    FontPrintf(" ");
                }
                pAscii++;
            }
            FontPrintf("\n");
        }
        FontPrintf("\nPUSH CIRCLE BUTTON TO MENU.");
        if (g_MovieHeapDebugEnabled > 0) {
            HeapDebugDump(1, 0, 6, HEAP_DEBUG_PRINT_TOTAL_FREE_SIZE | HEAP_DEBUG_PRINT_CONTENTS |
                                    HEAP_DEBUG_PRINT_SIZE | HEAP_DEBUG_PRINT_ADDRESS | HEAP_DEBUG_PRINT_NO);
        }
        FontDrawLetters(g_MovieDebugDrawBuffer->ot);
        MovieUpdateDarkPoly((POLY_G4*)g_MovieDebugDrawBuffer->ot, &g_MovieDebugDrawBuffer->polyG4[0], 8, 0x14,
                      0x270, 0xA0);
        MovieUpdateGlowPoly((POLY_G4*)g_MovieDebugDrawBuffer->ot, &g_MovieDebugDrawBuffer->polyG4[1], 7,
                            0x13, 0x272, 0xA2);
        DrawSync(0);
        VSync(0);
        PutDrawEnv(&g_MovieDebugDrawBuffer->drawEnv);
        PutDispEnv(&g_MovieDebugDrawBuffer->dispEnv);
        DrawOTag(&g_MovieDebugDrawBuffer->ot[0x1F]);
        cursor = g_MovieCursorIndex;
        if (action == MOVIE_PAD_ACTION_CIRCLE) {
            break;
        }
        g_MovieCursorIndex = cursor;
    }

    HeapFree(pSectorData);
    MovieClearFrameBuffer();
    pBase = &g_MovieDebugDrawBuffers[0];
    SetDefDrawEnv(&pBase[0].drawEnv, 0, 0, 0x140, 0xF0);
    SetDefDispEnv(&pBase[0].dispEnv, 0, 0xF0, 0x140, 0xF0);
    SetDefDrawEnv(&pBase[1].drawEnv, 0, 0xF0, 0x140, 0xF0);
    SetDefDispEnv(&pBase[1].dispEnv, 0, 0, 0x140, 0xF0);
    g_MovieDebugDrawBuffers[0].drawEnv.isbg = 1;
    g_MovieDebugDrawBuffers[1].drawEnv.isbg = 1;
    g_MovieDebugDrawBuffers[0].dispEnv.screen.x = 0;
    g_MovieDebugDrawBuffers[0].dispEnv.screen.y = 0xA;
    g_MovieDebugDrawBuffers[0].dispEnv.screen.w = 0x100;
    g_MovieDebugDrawBuffers[0].dispEnv.screen.h = 0xD8;
    g_MovieDebugDrawBuffers[1].dispEnv.screen.x = 0;
    g_MovieDebugDrawBuffers[1].dispEnv.screen.y = 0xA;
    g_MovieDebugDrawBuffers[1].dispEnv.screen.w = 0x100;
    g_MovieDebugDrawBuffers[1].dispEnv.screen.h = 0xD8;
}

int MovieGetArchiveEntrySize(u32 entryIndex) {
    ArchiveEntry* pEntry;
    u32 nOffset;
    int nFileSize;

    nOffset = entryIndex * sizeof(ArchiveEntry);
    pEntry = (ArchiveEntry*)(nOffset + g_ArchiveTable);
    nFileSize = (pEntry->size[3] << 0x18) + (pEntry->size[2] << 0x10) + (pEntry->size[1] << 0x8) + pEntry->size[0];
    return nFileSize;
}

void MovieFatCheck(void) {
    s32 alignedIndex;
    s32 remainder;
    s32 action;
    s32 entry;
    s32 j;
    s32 count;
    s32 hexMode;
    s32 showName;
    char* pFileName;
    char* pCursor;
    MovieDrawBuffer* pBuffer;

    MovieClearFrameBuffer();
    entry = 0;
    ArchiveGetArchiveOffsetIndices(&alignedIndex, &remainder);
    ArchiveSetIndex(ARCHIVE_DIR_CORE, 0);
    hexMode = 0;
    showName = 0;
    do {
        count = MOVIE_ARCHIVE_ENTRY_COUNT;
        pBuffer = &g_MovieDebugDrawBuffers[0];
        if (g_MovieDebugDrawBuffer == pBuffer) {
            pBuffer = &g_MovieDebugDrawBuffers[1];
        }
        g_MovieDebugDrawBuffer = pBuffer;
        g_MovieDebugBufferParity = 1 - g_MovieDebugBufferParity;
        ClearOTagR(pBuffer->ot, ARRAY_COUNT(pBuffer->ot));
        FontPrintf("\n[ FAT CHECK MODE ");
        FontPrintf(hexMode ? "HEX ]\n" : "DEC ]\n");
        MovieUpdatePadCursor(0, 0, &action);
        if ((g_MoviePrevPadButtons & CTRL_BTN_UP) == 0 && (g_MoviePadButtons & CTRL_BTN_UP) != 0) {
            if (entry > 0) {
                entry--;
            }
        }
        if ((g_MoviePrevPadButtons & CTRL_BTN_TRIANGLE) == 0 && (g_MoviePadButtons & CTRL_BTN_TRIANGLE) != 0) {
            entry -= MOVIE_FAT_ROW_COUNT;
            if (entry < 0) {
                entry = 0;
            }
        }
        if ((g_MoviePrevPadButtons & CTRL_BTN_DOWN) == 0 && (g_MoviePadButtons & CTRL_BTN_DOWN) != 0) {
            if (entry < count - MOVIE_FAT_ROW_COUNT) {
                entry++;
            }
        }
        if ((g_MoviePrevPadButtons & CTRL_BTN_CROSS) == 0 && (g_MoviePadButtons & CTRL_BTN_CROSS) != 0) {
            entry += MOVIE_FAT_ROW_COUNT;
            if (entry > count - MOVIE_FAT_ROW_COUNT) {
                entry = count - MOVIE_FAT_ROW_COUNT;
            }
        }
        if ((g_MoviePrevPadButtons & CTRL_BTN_R1) == 0 && (g_MoviePadButtons & CTRL_BTN_R1) != 0) {
            hexMode = 1 - hexMode;
        }
        if ((g_MoviePrevPadButtons & CTRL_BTN_L1) == 0 && (g_MoviePadButtons & CTRL_BTN_L1) != 0) {
            showName = 1 - showName;
        }
        j = entry;
        do {
            if (MovieGetArchiveEntrySize(j) == 0) {
                if (hexMode) {
                    FontPrintf("No %4x NullFile\n", j);
                    j++;
                } else {
                    FontPrintf("No %4d NullFile\n", j);
                    j++;
                }
            } else {
                if (hexMode) {
                    FontPrintf("No %4x Sect%6x ", j, ArchiveDecodeSector(j + 1));
                } else {
                    FontPrintf("No %4d Sect%6d ", j, ArchiveDecodeSector(j + 1));
                }
                if (showName) {
                    if (MovieGetArchiveEntrySize(j) < 0) {
                        FontPrintf("[P%3d]\n", -MovieGetArchiveEntrySize(j));
                    } else {
                        pFileName = ArchiveGetFilePath(j + 1);
                        if (pFileName != NULL) {
                            pCursor = pFileName;
                            while (*pCursor != '\0') {
                                if (*pCursor == '\\') {
                                    pFileName = pCursor + 1;
                                }
                                pCursor++;
                            }
                            FontPrintf("%s\n", pFileName);
                        } else {
                            FontPrintf("\n");
                        }
                    }
                } else {
                    if (hexMode) {
                        FontPrintf("Size%9x\n", MovieGetArchiveEntrySize(j));
                    } else {
                        FontPrintf(g_StrMovieFileSizeDec, MovieGetArchiveEntrySize(j));
                    }
                }
                j++;
            }
        } while (j < entry + MOVIE_FAT_ROW_COUNT);
        FontPrintf("\nPUSH CIRCLE BUTTON TO MENU.");
        if (g_MovieHeapDebugEnabled > 0) {
            HeapDebugDump(1, 0, 6, HEAP_DEBUG_PRINT_TOTAL_FREE_SIZE | HEAP_DEBUG_PRINT_CONTENTS |
                                    HEAP_DEBUG_PRINT_SIZE | HEAP_DEBUG_PRINT_ADDRESS | HEAP_DEBUG_PRINT_NO);
        }
        FontDrawLetters(g_MovieDebugDrawBuffer->ot);
        MovieUpdateDarkPoly((POLY_G4*)g_MovieDebugDrawBuffer->ot, &g_MovieDebugDrawBuffer->polyG4[0], 8, 0x14, 0x130, 0xC0);
        MovieUpdateGlowPoly((POLY_G4*)g_MovieDebugDrawBuffer->ot, &g_MovieDebugDrawBuffer->polyG4[1], 7, 0x13, 0x132, 0xC2);
        DrawSync(0);
        VSync(0);
        PutDrawEnv(&g_MovieDebugDrawBuffer->drawEnv);
        PutDispEnv(&g_MovieDebugDrawBuffer->dispEnv);
        DrawOTag(&g_MovieDebugDrawBuffer->ot[0x1F]);
    } while (action != MOVIE_PAD_ACTION_CIRCLE);
    ArchiveSetIndex(alignedIndex, remainder);
}
