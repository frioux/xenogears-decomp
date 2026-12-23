#include "common.h"
#include "psyq/libapi.h"
#include "psyq/libcd.h"
#include "psyq/stdio.h"

// Words of a StHEADER
#define ST_HEADER_WORDS 8
// Words of stream data in one Form 1 sector
#define ST_SECTOR_WORDS 504
// Words of one sector in the emulation buffer: header and data
#define ST_EMU_SECTOR_WORDS 512
// Bytes of the CD-ROM sector header (CdlLOC and mode) and subheader that precede the data
#define ST_LOC_BYTES 4
#define ST_SUBHEADER_BYTES 8

// StHEADER id of a video sector
#define ST_VIDEO_SECTOR_ID 0x160
#define ST_TYPE_CHANNEL(type) (((type) >> 10) & 0x1F)

// g_StLastStatus: how the last data interrupt ended
#define ST_STATUS_NOT_DMA_READY 1
#define ST_STATUS_SEEK_ERROR 3
#define ST_STATUS_RING_FULL 4
#define ST_STATUS_NOT_VIDEO 5
#define ST_STATUS_LOST_SECTOR 6
#define ST_STATUS_END_FRAME 7
#define ST_STATUS_NO_ROOM 8
#define ST_STATUS_REWIND_BUSY 9
#define ST_STATUS_OK 10

// The registers of DMA channel 0; the other channels follow
#define DMA_CHANNELS ((volatile StDmaChannel*)0x1F801080)
#define DMA_CHCR_BUSY 0x1000000
#define DMA_CHANNEL_CDROM 3
#define DMA_CHCR_CDROM 0x11000000
#define DMA_CHCR_CDROM_CHOPPING 0x11400100
#define DMA_TIMEOUT 0x10000
// Byte 2 of DICR: one interrupt enable bit per DMA channel
#define DICR_ENABLE_BYTE (((u_char*)g_pStDicr)[2])

// CD-ROM delay/size and common delay register settings
#define ST_CDROM_DELAY_DMA 0x20943
#define ST_CDROM_DELAY 0x20843
#define ST_CDROM_DELAY_CHOPPING 0x21020843
#define ST_COM_DELAY_DMA 0x1323
#define ST_COM_DELAY 0x1325

// CD-ROM index/status register: the data FIFO is not empty
#define CD_STATUS_DATA_REQUEST 0x40
// CD-ROM request register: want data
#define CD_REQUEST_DATA 0x80
// CD status byte returned by CdReady
#define CD_STAT_SEEK_ERROR 0x04

extern volatile u_char* g_pCdIndexReg;
extern volatile u_char* g_pCdRequestReg;
extern volatile u_char* g_pStCdIndexReg;
extern volatile u_char* g_pStCdDataReg;
extern volatile u_char* g_pStCdRequestReg;
extern volatile u_long* g_pStCdromDelayReg;
extern volatile u_long* g_pStComDelayReg;
extern volatile u_long* g_pStDpcr;
extern volatile u_long* g_pStDicr;
extern volatile u_long* g_pStDma1Chcr;
extern volatile u_long* g_pStDma3Chcr;

extern void* DsDataCallback(void (*func)());
extern CdlCB DsReadyCallback(CdlCB func);

extern long g_StUsesDsCallbacks;
extern long g_StNoSectorHeader; // the sectors read do not start with their header

extern StHEADER* g_StRingAddr;
extern u_long g_StRingSize;
extern u_long g_StRingReadIndex;       // next frame StGetNext hands out
extern u_long g_StRingWriteIndex;      // where the next sector goes
extern u_long g_StRingFrameStartIndex; // first sector of the frame being read
extern long g_StFrameEndPending;
extern short g_StSectorCount;
extern u_long g_StFrameCount;
extern StHEADER* g_StSectorHeader;
extern u_long* g_StFrameData;
extern CdlLOC g_StBackLoc;
extern u_long g_StBackFrame;
extern long g_StRgb24;
extern u_long g_StChannel;
extern u_long g_StNextChannel;
extern void (*g_StFrameCallback)();
extern void (*g_StEndCallback)();
extern u_long g_StStartFrame;
extern u_long g_StEndFrame;
extern u_long g_StStartPending;
extern u_long* g_StEmuAddr;
extern u_long g_StEmuIndex;
extern long g_StLastStatus;
extern long g_StCdIntrFlag;

void StDataReadyCallback(void);
void StDataCallback(void);
void StInitRingStatus(u_long start, u_long count);
void StMemCopy(u_long* dst, u_long* src, u_long words, long interrupt);
void StDmaExecute(long channel, u_long* address, u_long blocks, u_long blockSize, u_long control,
                  u_char interrupt, long unused);

void StSetRing(u_long* ringAddr, u_long ringSize) {
    g_StRingAddr = (StHEADER*)ringAddr;
    g_StRingSize = ringSize;
    StClearRing();
}

int CdRead2(long mode) {
    u_char param;

    param = mode;
    CdControl(CdlSetmode, &param, 0);
    if (mode & CdlModeStream) {
        if (mode & CdlModeSize1) {
            g_StNoSectorHeader = 0;
        } else {
            g_StNoSectorHeader = 1;
        }
        CdDataCallback(StDataCallback);
        CdReadyCallback((CdlCB)StDataReadyCallback);
    }
    return CdControl(CdlReadS, 0, 0);
}

void StDataReadyCallback(void) { StCdInterrupt(); }

void StClearRing(void) {
    g_StRingReadIndex = 0;
    g_StRingFrameStartIndex = 0;
    g_StRingWriteIndex = 0;
    g_StFrameEndPending = 0;
    StInitRingStatus(0, g_StRingSize);
    g_StCdIntrFlag = 0;
    g_StSectorCount = 0;
    g_StFrameCount = 0;
}

void StUnSetRing(void) {
    EnterCriticalSection();
    if (g_StUsesDsCallbacks == 1) {
        DsDataCallback(0);
        DsReadyCallback(0);
    } else {
        CdDataCallback(0);
        CdReadyCallback(0);
    }
    *g_pCdIndexReg = 0;
    *g_pCdRequestReg = 0;
    ExitCriticalSection();
}

void StDataCallback(void) {
    StHEADER* pHeader;

    pHeader = &g_StRingAddr[g_StRingFrameStartIndex];
    StRingId(pHeader) = StCOMPLETE;
    g_StBackLoc = pHeader->loc;
    g_StBackFrame = pHeader->frameCount;
    g_StRingFrameStartIndex = g_StRingWriteIndex;
    if (g_StFrameCallback != 0) {
        g_StFrameCallback();
    }
    g_StFrameEndPending = 0;
}

int StGetBackloc(CdlLOC* loc) {
    if (g_StNoSectorHeader != 0) {
        return -1;
    }
    CdIntToPos(CdPosToInt(&g_StBackLoc) + 1, loc);
    return g_StBackFrame;
}

void StSetStream(u_long mode, u_long start_frame, u_long end_frame, void (*func1)(), void (*func2)()) {
    StSetMask(1, start_frame, end_frame);
    g_StEmuAddr = 0;
    g_StFrameCallback = func1;
    g_StRgb24 = mode & 1;
    g_StChannel = 0;
    g_StNextChannel = 0;
    g_StSectorCount = 0;
    g_StFrameCount = 0;
    g_StEndCallback = func2;
}

u_long StFreeRing(u_long* base) {
    long index;
    long i;
    short id;
    short count;
    StHEADER* pHeader;
    StHEADER* pEntry;

    index = (base - (u_long*)(g_StRingAddr + g_StRingSize)) / ST_SECTOR_WORDS;
    pHeader = &g_StRingAddr[index];
    id = *(short*)pHeader;
    count = pHeader->nSectors;
    if (id != StLOCK) {
        return 1;
    }
    for (i = 0; i < count; i++) {
        pEntry = &g_StRingAddr[i + index];
        *(u_short*)pEntry = StFREE;
    }
    g_StRingReadIndex = i + index;
    return 0;
}

void StInitRingStatus(u_long start, u_long count) {
    u_long i;
    StHEADER* pHeader;

    for (i = 0; i < count; i++) {
        pHeader = &g_StRingAddr[i + start];
        *(u_long*)pHeader = StFREE;
    }
}

u_long StGetNext(u_long** addr, u_long** header) {
    StHEADER* pHeader;

    pHeader = &g_StRingAddr[g_StRingReadIndex];
    if (StRingId(pHeader) == StREWIND) {
        g_StRingReadIndex = 0;
        if (g_StEndFrame != 0) {
            StRingId(pHeader) = StFREE;
        }
        pHeader = &g_StRingAddr[g_StRingReadIndex];
    }
    if (StRingId(pHeader) == StCOMPLETE) {
        StRingId(pHeader) = StLOCK;
        *addr = (u_long*)(g_StRingAddr + g_StRingSize) + g_StRingReadIndex * ST_SECTOR_WORDS;
        *header = (u_long*)pHeader;
        return 0;
    }
    return 1;
}

void StSetMask(u_long mask, u_long start, u_long end) {
    g_StStartPending = mask;
    g_StStartFrame = start;
    g_StEndFrame = end;
}

// Parked: 99.34%, 602 of 604 instructions. The one difference: retail stores both status halfwords
// and reads status[1] back (`sh 0x22; sh 0x24; lhu 0x22; nop`, all sp-relative), where cc1 forwards
// the stored value.
// Lead: MATCH with `volatile u_short status[4];` (or [3]), and with three scalars, `volatile u_short
// dummy, status, status2;`. Two scalars, or only status volatile, do not match. The same author's
// volatile locals: `dummy` in StDmaExecute below, and in libcd/bios.c getintr's `nReg`, which has
// this very shape (`sb; lbu; nop; beqz` on the stack). Not used here pending the owner's decision.
// Two passes stand in the way of a plain local: cse forwards the store, and when it is made to
// reload, the scheduler, which sees that sp+0x24 and sp+0x22 do not overlap, still moves the second
// `sh` below the `lhu`. Ruled out, all without volatile:
// - static or global storage (retail's stores are on the stack);
// - an inline helper that fills the buffer, returns or tests the status (forwarded); one that
//   takes or returns a struct copies it (longer); a real call is not in retail;
// - u_long storage, union, StHEADER, pointer, index, copy loop, bitfield and short views (forwarded,
//   or the wrong load width or address);
// - `(*(u_long*)status >> 16) & 4` reloads with `lhu`, but in every statement order, through
//   temporaries, a union or an inline helper, the second `sh` lands in the branch delay slot or
//   between the loads. Only a `do { } while (0)` around the stores holds it back (MATCH, a probe).
#ifndef NON_MATCHING
INCLUDE_ASM("asm/movie_player/nonmatchings/psyq/libcd/stream", StCdInterrupt);
#else
void StCdInterrupt(void) {
    u_short status[4];
    CdlLOC loc;
    u_char result[8];
    u_long i;
    u_long control;

    if (g_StFrameEndPending == 1) {
        return;
    }
    if (g_StRgb24 != 0 && (*g_pStDma1Chcr & DMA_CHCR_BUSY)) {
        g_StCdIntrFlag = 1;
        if (g_StEmuAddr != 0) {
            g_StEmuIndex++;
        }
        g_StLastStatus = ST_STATUS_NOT_DMA_READY;
        return;
    }
    if (CdReady(1, result) == CdlDiskError) {
        return;
    }
    status[1] = result[0];
    status[2] = result[1];
    if (status[1] & CD_STAT_SEEK_ERROR) {
        g_StLastStatus = ST_STATUS_SEEK_ERROR;
        return;
    }

    g_StSectorHeader = &g_StRingAddr[g_StRingWriteIndex];
    if (StRingId(g_StSectorHeader) != StFREE) {
        if (g_StEmuAddr != 0) {
            g_StEmuIndex++;
        }
        g_StLastStatus = ST_STATUS_RING_FULL;
        return;
    }

    *g_pStCdIndexReg = 0;
    *g_pStCdRequestReg = 0;
    *g_pStCdIndexReg = 0;
    *g_pStCdRequestReg = CD_REQUEST_DATA;
    *g_pStCdromDelayReg = ST_CDROM_DELAY_DMA;
    *g_pStComDelayReg = ST_COM_DELAY_DMA;
    if (g_StNoSectorHeader == 0) {
        for (i = 0; i < ST_LOC_BYTES; i++) {
            ((u_char*)&loc)[i] = *g_pStCdDataReg;
        }
        for (i = 0; i < ST_SUBHEADER_BYTES; i++) {
            *g_pStCdDataReg;
        }
    }
    control = DMA_CHCR_CDROM;
    if (g_StEmuAddr != 0) {
        StMemCopy((u_long*)g_StSectorHeader, g_StEmuAddr + g_StEmuIndex * ST_EMU_SECTOR_WORDS, ST_HEADER_WORDS, 0);
    } else {
        StDmaExecute(DMA_CHANNEL_CDROM, (u_long*)g_StSectorHeader, 0, ST_HEADER_WORDS, control, 0, 0);
    }
    while (*g_pStDma3Chcr & DMA_CHCR_BUSY) {
    }
    g_StSectorHeader->loc = loc;
    *g_pStCdromDelayReg = ST_CDROM_DELAY;
    *g_pStComDelayReg = ST_COM_DELAY;

    if (g_StStartPending == 1 && g_StStartFrame != 0) {
        if (g_StStartFrame != StRingFrame(g_StSectorHeader)) {
            StRingId(g_StSectorHeader) = StFREE;
            if (g_StEmuAddr != 0) {
                g_StEmuIndex++;
            }
            return;
        }
        g_StStartPending = 0;
    }

    if (StRingId(g_StSectorHeader) != ST_VIDEO_SECTOR_ID ||
        ST_TYPE_CHANNEL(g_StSectorHeader->type) != g_StChannel) {
        if (g_StEmuAddr != 0) {
            g_StEmuIndex = 0;
        } else {
            StRingId(g_StSectorHeader);
        }
        g_StLastStatus = ST_STATUS_NOT_VIDEO;
        StRingId(g_StSectorHeader) = StFREE;
        return;
    }

    if (g_StSectorCount != g_StSectorHeader->secCount ||
        (g_StFrameCount != 0 && g_StFrameCount != StRingFrame(g_StSectorHeader))) {
        g_StFrameCount = 0;
        g_StSectorCount = 0;
        StInitRingStatus(g_StRingFrameStartIndex, g_StRingWriteIndex - g_StRingFrameStartIndex);
        g_StRingWriteIndex = g_StRingFrameStartIndex;
        StRingId(g_StSectorHeader) = StFREE;
        if (g_StEmuAddr != 0) {
            g_StEmuIndex++;
        }
        g_StLastStatus = ST_STATUS_LOST_SECTOR;
        return;
    }

    if (g_StSectorHeader->secCount == 0) {
        g_StFrameCount = StRingFrame(g_StSectorHeader);
        g_StSectorCount = 0;
        if (g_StEndFrame != 0 && g_StFrameCount >= g_StEndFrame) {
            g_StFrameCount = 0;
            g_StSectorCount = 0;
            StInitRingStatus(g_StRingFrameStartIndex, g_StRingWriteIndex - g_StRingFrameStartIndex);
            g_StRingWriteIndex = g_StRingFrameStartIndex;
            StRingId(g_StSectorHeader) = StFREE;
            g_StStartPending = 1;
            if (g_StEndCallback != 0) {
                g_StEndCallback();
            }
            if (g_StEmuAddr != 0) {
                g_StEmuIndex++;
            }
            g_StLastStatus = ST_STATUS_END_FRAME;
            return;
        }
        if (g_StRingSize - g_StRingWriteIndex - 1 < g_StSectorHeader->nSectors) {
            if (g_StEndFrame == 0) {
                StRingId(g_StSectorHeader) = StREWIND;
                g_StStartPending = 1;
                if (g_StEndCallback != 0) {
                    g_StEndCallback();
                }
                if (g_StEmuAddr != 0) {
                    g_StEmuIndex++;
                }
                g_StLastStatus = ST_STATUS_NO_ROOM;
                return;
            }
            if ((short)g_StRingAddr->id != StFREE) {
                StRingId(g_StSectorHeader) = StFREE;
                if (g_StEmuAddr != 0) {
                    g_StEmuIndex++;
                }
                g_StLastStatus = ST_STATUS_REWIND_BUSY;
                return;
            }
            StRingId(g_StSectorHeader) = StREWIND;
            g_StRingWriteIndex = 0;
            for (i = 0; i < ST_HEADER_WORDS; i++) {
                ((u_long*)g_StRingAddr)[i] = ((u_long*)g_StSectorHeader)[i];
            }
            g_StSectorHeader = g_StRingAddr;
        }
        g_StRingFrameStartIndex = g_StRingWriteIndex;
    }

    g_StLastStatus = ST_STATUS_OK;
    g_StSectorCount++;
    g_StFrameData = (u_long*)(g_StRingAddr + g_StRingSize) + g_StRingWriteIndex * ST_SECTOR_WORDS;
    control = DMA_CHCR_CDROM;
    if (g_StRgb24 != 0) {
        *g_pStCdromDelayReg = ST_CDROM_DELAY_DMA;
        *g_pStComDelayReg = ST_COM_DELAY_DMA;
    } else {
        *g_pStCdromDelayReg = ST_CDROM_DELAY_CHOPPING;
        control = DMA_CHCR_CDROM_CHOPPING;
    }

    if (g_StSectorHeader->nSectors - 1 == g_StSectorHeader->secCount) {
        g_StFrameEndPending = 1;
        if (g_StEmuAddr != 0) {
            StMemCopy(g_StFrameData, g_StEmuAddr + g_StEmuIndex * ST_EMU_SECTOR_WORDS + ST_HEADER_WORDS, ST_SECTOR_WORDS, 1);
            g_StEmuIndex++;
        } else {
            StDmaExecute(DMA_CHANNEL_CDROM, g_StFrameData, 0, ST_SECTOR_WORDS, control, 1, 0);
        }
        g_StSectorCount = 0;
        g_StFrameCount = 0;
        g_StChannel = g_StNextChannel;
    } else {
        if (g_StEmuAddr != 0) {
            StMemCopy(g_StFrameData, g_StEmuAddr + g_StEmuIndex * ST_EMU_SECTOR_WORDS + ST_HEADER_WORDS, ST_SECTOR_WORDS, 0);
            g_StEmuIndex++;
        } else {
            StDmaExecute(DMA_CHANNEL_CDROM, g_StFrameData, 0, ST_SECTOR_WORDS, control, 0, 0);
        }
    }
    *g_pStComDelayReg = ST_COM_DELAY;
    StRingId(g_StSectorHeader) = StBUSY;
    g_StRingWriteIndex++;
    if (g_StEmuAddr != 0 && g_StFrameEndPending != 0) {
        StDataCallback();
    }
}
#endif

void StMemCopy(u_long* dst, u_long* src, u_long words, long interrupt) {
    u_long i;

    for (i = 0; i < words; i++) {
        *dst++ = *src++;
    }
}

typedef struct {
    /* 0x0 */ u_long madr;
    /* 0x4 */ u_long bcr;
    /* 0x8 */ u_long chcr;
    /* 0xC */ u_long unkC;
} StDmaChannel; // Size: 0x10

// The only string of its original object: the bytes after its terminator are linker garbage, not
// cc1's zero padding, so they are spelled out.
const char g_StrStDmaError[0x18] = { 'D', 'M', 'A', ' ', 'S', 'T', 'A', 'T', 'U', 'S', ' ',
                                     'E', 'R', 'R', 'O', 'R', ' ', '%', 'x', '\n', 0, 'T', 'O', '_' };

void StDmaExecute(long channel, u_long* address, u_long blocks, u_long blockSize, u_long control,
                  u_char interrupt, long unused) {
    volatile u_long dummy;
    u_long count;
    volatile u_long* pRegister;
    u_long value;
    u_long enable;
    u_char dicrEnable;

    count = 0;
    while (DMA_CHANNELS[channel].chcr & DMA_CHCR_BUSY) {
        if (count == DMA_TIMEOUT) {
            printf(g_StrStDmaError, DMA_CHANNELS[channel].chcr);
            break;
        }
        count++;
    }
    if (interrupt == 1) {
        dicrEnable = DICR_ENABLE_BYTE;
        dicrEnable |= 1 << channel;
        DICR_ENABLE_BYTE = dicrEnable;
        dummy = *g_pStDicr;
    } else {
        dicrEnable = DICR_ENABLE_BYTE;
        dicrEnable &= ~(1 << channel);
        DICR_ENABLE_BYTE = dicrEnable;
        dummy = *g_pStDicr;
    }
    value = channel << 2;
    value += 3;
    enable = 1;
    enable <<= value;
    value = *g_pStDpcr;
    value |= enable;
    *g_pStDpcr = value;
    pRegister = &DMA_CHANNELS[channel].madr;
    *pRegister++ = (u_long)address;
    *pRegister++ = (blocks << 16) | blockSize;
    while ((*g_pStCdIndexReg & CD_STATUS_DATA_REQUEST) == 0) {
    }
    *pRegister = control;
    dummy = *pRegister;
}
