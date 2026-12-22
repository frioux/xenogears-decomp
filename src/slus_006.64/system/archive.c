#include "common.h"
#include "system/archive.h"
#include "psyq/pc.h"
#include "psyq/libcd.h"
#include "psyq/libgpu.h"

// sector read errors tolerated before the drive is halted
#define ARCHIVE_READ_RETRY_MAX 3

// command word heading a block of an image stream; each type is placed by its own mode and origin
#define ARCHIVE_IMAGE_BLOCK_TYPE0 0x1200
#define ARCHIVE_IMAGE_BLOCK_TYPE1 0x1201

extern s8* g_ArchiveStreamWritePointer;
extern StreamDataQueueEntry* g_ArchiveStreamQueue;
extern s32 g_ArchiveStreamQueueCount;
extern s32 g_ArchiveStreamQueueIndex;

extern s16 g_ArchiveStreamReadSectionId;
extern u16 g_ArchiveStreamNextSectionId;
extern u16 g_ArchiveStreamCurSectionId;
extern void* g_ArchiveCurStreamFile; // Current stream file struct
extern s32 g_ArchiveSectorHeaderLastWord;
extern u32 g_ArchiveCurEntryIndex;
extern s16 g_ArchiveDebugStreamSectionCount;
extern s32 g_ArchiveReadRetryCount;
extern void ArchiveCdReadyReadFile(u_char status);
extern void ArchiveCdReadyReadStreamFile(u_char status);
extern void ArchiveCdReadyReadImageStream(u_char status);
extern void ArchiveStreamLoadSection(s32 unused, s32 nQueueIndex);
extern void ArchiveImageStreamSectorCallback();
extern void ArchiveImageStreamProcessSector();
extern void ArchiveStreamFileDataCallback();
extern void ArchiveRestorePendingCount();
void ArchiveCdReadyReadQueuedFile(u_char status);
extern void ArchiveCdDataSync(int);
extern int ArchiveDecodeSizeAligned(int);
extern int ArchiveDecodeSectorAligned(int);
extern s32 g_ArchiveCurFileSector;
extern void FontPrintfThunk(char*, ...);
extern s32 g_ArchiveImageBlocksLeft;
extern int g_ArchiveStreamFileHandle;
extern CdlLOC g_ArchiveSectorLocation;
extern u8 g_ArchiveSectorScratch[];
extern s32 g_ArchiveFilePositionErrorCount;
extern s32 g_ArchiveStreamSectionPositionErrors;
extern s32 g_ArchiveStreamResumedFile;
extern s32 g_ArchiveStreamSeekWindow;
extern s32 g_ArchiveStreamPositionErrors;
extern s16 g_ArchiveImageRectX;
extern s16 g_ArchiveImageRectY;
extern s16 g_ArchiveImageRectW;
extern u16* g_ArchiveImageChunkHeights;
extern s32 g_ArchiveImageChunksLeft;
extern s16 g_ArchiveImageType0PlaceMode;
extern u16 g_ArchiveImageType0X;
extern u16 g_ArchiveImageType0Y;
extern s16 g_ArchiveImageType1PlaceMode;
extern u16 g_ArchiveImageType1X;
extern u16 g_ArchiveImageType1Y;

int ArchiveReadFile(u32 dbgEntryIndex, u8* pDestBuffer, s32 channel, s32 flags) {
    void* pReadyCallback;
    ArchiveStreamFileHeader* pStreamFile;
    int nStreamSectors;
    s32 hFile;
    int i;
    char* pFilePath;
    char* pFilePath2;
    u8* pCdMode;
    u32* pData;
    CdlLOC* pLoc;

    g_ArchiveCurEntryIndex = dbgEntryIndex;
    for (i = 2, pData = &g_ArchiveSectorHeaderLastWord; i >= 0; i--)
        *pData-- = 0;
    
    g_ArchivePendingReadCount = 1;
    g_ArchiveStreamWritePointer = pDestBuffer;
    g_ArchiveCdChannel = channel & 0xFFFF;
    g_ArchiveStreamQueueIndex = 0;
    g_ArchiveStreamQueue = NULL;
    g_ArchiveStreamStopFlag = 0;
    g_ArchiveReadRetryCount = 0;
    pLoc = &g_ArchiveCdCurLocation;
    CdIntToPos(g_ArchiveCurFileSector, pLoc);
    
    if (flags & CdlModeStream) {
        ArchiveChangeStreamingFile(pDestBuffer);
        pStreamFile = g_ArchiveCurStreamFile;
        nStreamSectors = pStreamFile->sectionCount;
        if (nStreamSectors) {
            g_ArchiveStreamWritePointer = (u_char*)pStreamFile + nStreamSectors * sizeof(ArchiveStreamFileSectionHeader) + STREAM_FILE_HEADER_SIZE;
            g_ArchiveStreamSections = g_ArchiveCurStreamFile + 4;
            g_ArchiveStreamSectionCount = nStreamSectors;
            g_ArchiveStreamNextSectionId = 0;
            g_ArchiveStreamCurSectionId = 0;
            g_ArchiveStreamReadSectionId = 0;
            ArchiveClearStreamFileSections();
            
            if (g_ArchiveDebugTable) {
                pFilePath2 = ArchiveGetFilePath(dbgEntryIndex);
                
                for (i = 0; i < RETRY_COUNT; i++) {
                    g_ArchiveDebugFileHandle = PCopen(pFilePath2, 0, 0);
                    if (g_ArchiveDebugFileHandle == -1)
                        GfxDrawArchiveReadRetry(i, 0xFF, 0, 0);
                    else
                        break;
                }

                return -(~g_ArchiveDebugFileHandle == 0) & -3;
            }

            g_ArchiveCdDriveState = ARCHIVE_CD_DRIVE_READ_SECTOR;
            CdDataCallback(&ArchiveStreamFileDataCallback);
            CdSyncCallback(&ArchiveCdDriveCommandHandler);
            pReadyCallback = &ArchiveCdReadyReadStreamFile;
            CdReadyCallback(pReadyCallback);
            g_ArchiveCdReadStartCount += 1;
            CdControlF(CdlSetloc, (void*)pLoc);
            return 0;
        }
        return -4;
    }
    
    if (flags & 0x200) {
        ArchiveChangeStreamingFile(pDestBuffer);
        pStreamFile = g_ArchiveCurStreamFile;
        nStreamSectors = pStreamFile->sectionCount;
        if (nStreamSectors) {
            g_ArchiveStreamWritePointer = (u_char*)pStreamFile + nStreamSectors * sizeof(ArchiveStreamFileSectionHeader) + STREAM_FILE_HEADER_SIZE;
            g_ArchiveStreamSections = g_ArchiveCurStreamFile + 4;
            g_ArchiveStreamSectionCount = nStreamSectors;
            g_ArchiveDebugStreamSectionCount = 0;
            g_ArchiveStreamNextSectionId = 0;
            g_ArchiveStreamCurSectionId = 0;
            g_ArchiveStreamReadSectionId = 0;
            ArchiveClearStreamFileSections();
            
            pCdMode = &g_ArchiveCdModeLastByte;
            for (i = 3; i >= 0; i--)
                *pCdMode-- = 0;

            // CD Mode - double speed, 2340 byte size
            g_ArchiveCdMode[0] = flags | CdlModeSpeed | CdlModeSize1;
            
            if (g_ArchiveDebugTable) {
                pFilePath2 = ArchiveGetFilePath(dbgEntryIndex);

                for (i = 0; i < RETRY_COUNT; i++) {
                    g_ArchiveDebugFileHandle = PCopen(pFilePath2, 0, 0);
                    if (g_ArchiveDebugFileHandle == -1)
                        GfxDrawArchiveReadRetry(i, 0xFF, 0, 0);
                    else
                        break;
                }
                
                return -(~g_ArchiveDebugFileHandle == 0) & -3;
            }
            return 0;
        }
        return -4;
    }
    
    if (g_ArchiveDebugTable) {
        pFilePath = ArchiveGetFilePath(dbgEntryIndex);

        for (i = 0; i < RETRY_COUNT; i++) {
            hFile = PCopen(pFilePath, 0, 0);
            if (hFile == -1)
                GfxDrawArchiveReadRetry(i, 0xFF, 0, 0);
            else
                break;
        }

        if (hFile == -1) {
            return -4;
        }

        if (pDestBuffer != NULL) {
            for (i = 0; i < RETRY_COUNT; i++) {
                if (PCread(hFile, pDestBuffer, g_ArchiveCurFileSize) == 0)
                    GfxDrawArchiveReadRetry(i, 0, 0xFF, 0);
                else
                    break;
            }
        }
        
        for (i = 0; i < RETRY_COUNT; i++) {
            if (PCclose(hFile) != 0) {
                GfxDrawArchiveReadRetry(i, 0, 0, 0xFF);
            } else {
                g_ArchiveCurFileSize = 0;
                g_ArchivePendingReadCount = 0;
                return 0;
            }
        }

        return -6;
    }
    
    g_ArchiveCdDriveState = ARCHIVE_CD_DRIVE_READ_SECTOR;
    CdDataCallback(NULL);
    CdSyncCallback(&ArchiveCdDriveCommandHandler);
    pReadyCallback = &ArchiveCdReadyReadFile;
    CdReadyCallback(pReadyCallback);
    g_ArchiveCdReadStartCount += 1;
    CdControlF(CdlSetloc, (void*)pLoc);
    return 0;
}

int ArchiveStartStreamQueue(StreamDataQueueEntry* pQueue, s32 channel) {
    StreamDataQueueEntry* pEntry;
    StreamDataQueueEntry* pCurEntry;
    s32* pWord;
    char* pFilePath;
    void* pTempData;
    void* pData;
    CdlLOC* pLoc;
    s32 hFile;
    s32 nCount;
    s32 i;
    s32 j;
    s32 nMinIndex;
    u32 nIndex;
    u16 nEntryIndex;

    if (pQueue == NULL) {
        return -3;
    }

    nCount = 0;
    if (pQueue->archiveIndex != 0) {
        pEntry = pQueue;
        do {
            pEntry++;
            nCount++;
        } while (pEntry->archiveIndex != 0);
    }

    if (nCount == 0) {
        return -3;
    }

    for (i = 0; i < nCount - 1; i++) {
        nMinIndex = i;
        nEntryIndex = pQueue[i].archiveIndex;
        for (j = i + 1; j < nCount; j++) {
            if (pQueue[j].archiveIndex < nEntryIndex) {
                nMinIndex = j;
                nEntryIndex = pQueue[nMinIndex].archiveIndex;
            }
        }
        nEntryIndex = pQueue[i].archiveIndex;
        pTempData = pQueue[i].pData;
        pQueue[i].archiveIndex = pQueue[nMinIndex].archiveIndex;
        pQueue[i].pData = pQueue[nMinIndex].pData;
        pQueue[nMinIndex].archiveIndex = nEntryIndex;
        pQueue[nMinIndex].pData = pTempData;
    }

    ArchiveCdDataSync(0);
    g_ArchiveHeaderOffsetBase = g_CurArchiveOffset;
    for (i = 2, pWord = &g_ArchiveSectorHeaderLastWord; i >= 0; i--) {
        *pWord-- = 0;
    }

    pData = pQueue->pData;
    nIndex = pQueue->archiveIndex;
    g_ArchiveStreamQueueIndex = 0;
    g_ArchiveStreamQueue = pQueue;
    g_ArchivePendingReadCount = nCount;
    g_ArchiveStreamQueueCount = nCount;
    g_ArchiveStreamWritePointer = pData;

    if (nIndex == 0 || pData == NULL) {
        ArchiveCdSeekToFile(channel);
        g_ArchiveCurFileSize = 0;
        g_ArchivePendingReadCount = 0;
        return 0;
    }

    g_ArchiveCurEntryIndex = nIndex;
    g_ArchiveCurFileSector = ArchiveDecodeSector(nIndex);
    g_ArchiveCurFileSize = ArchiveDecodeSizeAligned(nIndex);
    g_ArchiveCdChannel = channel & 0xFFFF;
    g_ArchiveStreamResumedFile = 0;
    g_ArchiveStreamStopFlag = 0;
    g_ArchiveReadRetryCount = 0;
    pLoc = &g_ArchiveCdCurLocation;
    CdIntToPos(g_ArchiveCurFileSector, pLoc);

    if (g_ArchiveDebugTable != 0) {
        for (i = 0; i < nCount; i++) {
            nEntryIndex = pQueue[i].archiveIndex;
            g_ArchiveCurEntryIndex = nEntryIndex;
            pFilePath = ArchiveGetFilePath(nEntryIndex);

            /* the gotos keep the PCread block out of line and the exhaustion edge on CdClose */
            for (j = 0; j < RETRY_COUNT; j++) {
                hFile = PCopen(pFilePath, 0, 0);
                if (hFile != -1)
                    goto opened;
                GfxDrawArchiveReadRetry(j, 0xFF, 0, 0);
            }
            goto close;

        opened:
            if (pQueue[i].pData != NULL) {
                pCurEntry = &pQueue[i];
                for (j = 0; j < RETRY_COUNT; j++) {
                    if (PCread(hFile, pCurEntry->pData, ArchiveDecodeSizeAligned(nEntryIndex)) != 0)
                        break;
                    GfxDrawArchiveReadRetry(j, 0, 0xFF, 0);
                }
            }

        close:
            for (j = 0; j < RETRY_COUNT; j++) {
                if (PCclose(hFile) == 0)
                    break;
                GfxDrawArchiveReadRetry(j, 0, 0, 0xFF);
            }
        }

        g_ArchiveCurFileSize = 0;
        g_ArchivePendingReadCount = 0;
        return 0;
    }

    g_ArchiveCdDriveState = ARCHIVE_CD_DRIVE_READ_SECTOR;
    CdDataCallback(&ArchiveRestorePendingCount);
    CdSyncCallback(&ArchiveCdDriveCommandHandler);
    CdReadyCallback(&ArchiveCdReadyReadQueuedFile);
    g_ArchiveCdReadStartCount += 1;
    CdControlF(CdlSetloc, (void*)pLoc);
    return 0;
}


int ArchiveStartImageStream(int index, u32* pStreamFile, int channel, int unused, u16 type0PlaceMode, u16 type0X, u16 type0Y, u16 type1PlaceMode, u16 type1X, u16 type1Y) {
    s16 i;
    s16 nClose;
    char* pFilePath;
    u32 nSections;
    CdlLOC* pLoc;

    if (pStreamFile == NULL) {
        return -4;
    }

    nSections = pStreamFile[0];

    if (nSections < 2) {
        return -4;
    }

    if (index <= 0) {
        return -3;
    }

    if (ArchiveDecodeSize(index) <= 0) {
        return -3;
    }

    ArchiveCdDataSync(0);
    g_ArchiveHeaderOffsetBase = g_CurArchiveOffset;
    for (i = 0; i < 3; i++) {
        ((s32*)&g_ArchiveSectorLocation)[i] = 0;
    }

    ArchiveChangeStreamingFile(pStreamFile);
    g_ArchiveCurEntryIndex = index;
    g_ArchiveCurFileSector = ArchiveDecodeSector(index);
    g_ArchiveCurFileSize = ArchiveDecodeAlignedSize(index);
    g_ArchivePendingReadCount = 1;

    g_ArchiveStreamWritePointer = (s8*)((u8*)pStreamFile + (nSections * sizeof(ArchiveStreamFileSectionHeader)) + STREAM_FILE_HEADER_SIZE);
    g_ArchiveStreamSections = (ArchiveStreamFileSectionHeader*)(pStreamFile + 1);
    g_ArchiveCdChannel = channel & 0xFFFF;
    g_ArchiveStreamQueueIndex = 0;
    g_ArchiveStreamSectionCount = nSections;
    g_ArchiveStreamNextSectionId = 0;
    g_ArchiveStreamCurSectionId = 0;
    g_ArchiveStreamQueue = NULL;
    g_ArchiveStreamStopFlag = 0;
    g_ArchiveReadRetryCount = 0;
    g_ArchiveImageType0PlaceMode = type0PlaceMode;
    g_ArchiveImageType0X = type0X;
    g_ArchiveImageType0Y = type0Y;
    g_ArchiveImageType1PlaceMode = type1PlaceMode;
    g_ArchiveImageType1X = type1X;
    g_ArchiveImageBlocksLeft = 0;
    g_ArchiveImageRectX = 0;
    g_ArchiveImageRectY = 0;
    g_ArchiveImageRectW = 0;
    g_ArchiveImageChunkHeights = NULL;
    g_ArchiveImageChunksLeft = 0;
    g_ArchiveImageType1Y = type1Y;
    ArchiveClearStreamFileSections();

    pLoc = &g_ArchiveCdCurLocation;
    CdIntToPos(g_ArchiveCurFileSector, pLoc);

    if (g_ArchiveDebugTable) {
        pFilePath = ArchiveGetFilePath(index);

        for (i = 0; i < RETRY_COUNT; i++) {
            g_ArchiveStreamFileHandle = PCopen(pFilePath, 0, 0);
            if (g_ArchiveStreamFileHandle == -1)
                GfxDrawArchiveReadRetry(i, 0xFF, 0, 0);
            else
                break;
        }

        do {
            ArchiveStreamLoadSection(0, 0);
            ArchiveImageStreamProcessSector(0, 0);
        } while (g_ArchivePendingReadCount > 0);

        do {
            nClose = PCclose(g_ArchiveStreamFileHandle);
            if (nClose == 0)
                break;
            GfxDrawArchiveReadRetry(nClose, 0, 0, 0xFF);
        } while (++nClose < RETRY_COUNT);

        if (nClose != 0) {
            return -6;
        }

        g_ArchivePendingReadCount = 0;
        g_ArchiveCurFileSize = 0;
        return 0;
    }

    g_ArchiveCdDriveState = ARCHIVE_CD_DRIVE_READ_SECTOR;
    CdDataCallback(&ArchiveImageStreamSectorCallback);
    CdSyncCallback(&ArchiveCdDriveCommandHandler);
    CdReadyCallback(&ArchiveCdReadyReadImageStream);
    g_ArchiveCdReadStartCount += 1;
    CdControlF(CdlSetloc, (void*)pLoc);
    return 0;
}







int* ArchiveAllocStreamFile(int numEntries, int allocMode) {
    int* pStreamFile;

    if (numEntries > 0) {
        pStreamFile = HeapAlloc((numEntries * (CD_SECTOR_SIZE + sizeof(ArchiveStreamFileSectionHeader))) + STREAM_FILE_HEADER_SIZE, allocMode);
        if (pStreamFile) {
            *pStreamFile = numEntries;
            ArchiveChangeStreamingFile(pStreamFile);
            ArchiveClearStreamFileSections();
            return pStreamFile;
        }
    }
    return NULL;
}

void ArchiveCdSeekOrPause(int entryIndex) {
    u_char nCommand;
    u_char* nParam;
    int nSector;
    CdlLOC* pCdLocation;

    if ((g_ArchiveDebugTable == 0) && (ArchiveDataSync() == 0)) {
        g_ArchiveHeaderOffsetBase = g_CurArchiveOffset;
        if (entryIndex > 0) {
            pCdLocation = &g_ArchiveCdCurLocation;
            nSector = ArchiveDecodeSector(entryIndex);
            CdIntToPos(nSector, pCdLocation);
            g_ArchiveCdDriveState = ARCHIVE_CD_DRIVE_SEEK;
            CdSyncCallback(&ArchiveCdDriveCommandHandler);
            nCommand = CdlSetloc;
            nParam = (u_char*)pCdLocation;
        } else {
            g_ArchiveCdDriveState = ARCHIVE_CD_DRIVE_DONE;
            CdSyncCallback(&ArchiveCdDriveCommandHandler);
            nCommand = CdlPause;
            nParam = NULL;
        }

        CdControlF(nCommand, nParam);
    }
}

void ArchiveCdSeekToFile(int entryIndex) {
    u_char nCommand;
    u_char* nParam;
    int nSector;
    CdlLOC* pCdLocation;

    if (entryIndex > 0) {
        pCdLocation = &g_ArchiveCdCurLocation;
        nSector = ArchiveDecodeSector(entryIndex);
        CdIntToPos(nSector, pCdLocation);
        g_ArchiveCdDriveState = ARCHIVE_CD_DRIVE_SEEK;
        CdSyncCallback(&ArchiveCdDriveCommandHandler);
        nCommand = CdlSetloc;
        nParam = &g_ArchiveCdCurLocation;
    } else {
        g_ArchiveCdDriveState = ARCHIVE_CD_DRIVE_DONE;
        CdSyncCallback(&ArchiveCdDriveCommandHandler);
        nCommand = CdlPause;
        nParam = NULL;
    }

    CdControlF(nCommand, nParam);
}

void ArchiveCdSetMode(u_char mode) {
    int i;
    u_char* pParam;

    g_ArchiveCdDriveState = ARCHIVE_CD_DRIVE_RESET_MODE;
    CdSyncCallback(&ArchiveCdDriveCommandHandler);
    for (i = 3, pParam = &g_ArchiveCdModeLastByte; i >= 0; i -= 1) {
        *pParam-- = 0;
    }
    
    g_ArchiveCdMode[0] = mode;
    CdControlF(CdlSetmode, &g_ArchiveCdMode);
}

void ArchiveStopTransfer(int channel) {
    int i;

    g_ArchiveStreamStopFlag = 1;
    g_ArchiveCdChannel = channel;
    if (g_ArchiveDebugTable) {
        g_ArchiveCurFileSize = 0;
        g_ArchivePendingReadCount = 0;

        // Close (debug) streaming file handle
        if (g_ArchiveDebugFileHandle != -1) {
            while (i = PCclose(g_ArchiveDebugFileHandle)) {
                if (i != 0) {
                    if (i + 1 < 4)
                        continue;
                }
                break;
            }
            g_ArchiveDebugFileHandle = -1;
        }
    }
}

void ArchiveStreamFreeQueueData(StreamDataQueueEntry* pEntries) {
    StreamDataQueueEntry* pCurrent;
    void* pData;

    if ((unsigned short)pEntries->archiveIndex != 0) {
        pCurrent = pEntries;
        do {
            pData = pCurrent->pData;
            pCurrent++;
            if (pData) {
                HeapFree(pData);
            }
        } while ((unsigned short)pCurrent->archiveIndex != 0);
    }
}

StreamDataQueueEntry* ArchiveStreamAllocQueueData(int archiveIndex, StreamDataQueueEntry* pEntries) {
    int entryIndex;
    int numEntries;
    int i;
    s32 bHasAllocatedEntries;
    void* pBuffer;

    bHasAllocatedEntries = 0;
    numEntries = (short)ArchiveDecodeSizeAbsolute(archiveIndex);

    if (numEntries > 0) {
        if (pEntries == NULL) {
            pEntries = HeapAlloc((numEntries + 1) * sizeof(StreamDataQueueEntry), 0);
            bHasAllocatedEntries = 1;
            if (pEntries == NULL) {
                return NULL;
            }
        }

        for (i = 0; i < numEntries; i++) {
            entryIndex = archiveIndex + i + 1;
            pEntries[i].archiveIndex = entryIndex;

            pBuffer = HeapAlloc(ArchiveDecodeAlignedSize(entryIndex), 0);
            pEntries[i].pData = pBuffer;
            if (pBuffer == NULL) {
                ArchiveStreamFreeQueueData(pEntries);
                if (bHasAllocatedEntries > 0) {
                    HeapFree(pEntries);
                }
                pEntries = NULL;
                return 0;
            }
        }

        pEntries[numEntries].archiveIndex = 0;
        pEntries[numEntries].pData = NULL;
    } else {
        pEntries = NULL;
    }

    return pEntries;
}

void ArchiveCdDriveCommandHandler(u_char status, u_char* pResult) {
    char channel;

    switch (g_ArchiveCdDriveState) {
        case ARCHIVE_CD_DRIVE_READ_SECTOR:
            if (status == CdlComplete) {
                g_ArchiveCdReadCompleteCount += 1;
                g_ArchiveCdDriveState += 1;
                CdControlF(CdlReadN, NULL);
            } else {
                g_ArchiveCdReadStatusErrorCount += 1;
                g_ArchiveSavedReadyCallback = CdReadyCallback(NULL);
                g_ArchiveCdDriveError = ARCHIVE_CD_DRIVE_ERR_READ;
                g_ArchiveCdDriveState = ARCHIVE_CD_DRIVE_ERROR;
                CdControlF(CdlNop, NULL);
            }
            break;

        case ARCHIVE_CD_DRIVE_READ_DONE:
            if (status == CdlComplete) {
                g_ArchiveCdReadCompleteCount += 1;
                CdSyncCallback(NULL);
                g_ArchiveCdDriveState = ARCHIVE_CD_DRIVE_IDLE;
                return;
            }
            g_ArchiveCdReadStatusErrorCount += 1;
            g_ArchiveSavedReadyCallback = CdReadyCallback(NULL);
            g_ArchiveCdDriveError = ARCHIVE_CD_DRIVE_ERR_READ;
            g_ArchiveCdDriveState = ARCHIVE_CD_DRIVE_ERROR;
            CdControlF(CdlNop, NULL);
            break;

        case ARCHIVE_CD_DRIVE_SEEK:
            if (status == CdlComplete) {
                g_ArchiveCdDriveState += 1;
                CdControlF(CdlSeekL, NULL);
            } else {
                g_ArchiveCdDriveError = ARCHIVE_CD_DRIVE_ERR_SEEK;
                g_ArchiveCdDriveState = ARCHIVE_CD_DRIVE_ERROR;
                CdControlF(CdlNop, NULL);
            }
            break;
        
        case ARCHIVE_CD_DRIVE_SEEK_DONE:
            if (status == CdlComplete) {
                CdSyncCallback(NULL);
                g_ArchiveCdDriveState = ARCHIVE_CD_DRIVE_IDLE;
                return;
            }
            
            g_ArchiveCdDriveError = ARCHIVE_CD_DRIVE_ERR_SEEK;
            g_ArchiveCdDriveState = ARCHIVE_CD_DRIVE_ERROR;
            CdControlF(CdlNop, NULL);
            break;

        case ARCHIVE_CD_DRIVE_DONE:
            if (status == CdlComplete) {
                CdSyncCallback(NULL);
                g_ArchiveCdDriveState = ARCHIVE_CD_DRIVE_IDLE;
                return;
            }
            
            g_ArchiveCdDriveError = ARCHIVE_CD_DRIVE_ERR_GENERIC;
            g_ArchiveCdDriveState = ARCHIVE_CD_DRIVE_ERROR;
            CdControlF(CdlNop, NULL);
            break;

        case ARCHIVE_CD_DRIVE_READ_DATA_SECTOR:
            if (status == CdlComplete) {
                g_ArchiveCdDriveState = ARCHIVE_CD_DRIVE_READ_SECTOR;
                g_ArchiveCdReadStartCount += 1;
                g_ArchiveCdDataSectorCompleteCount += 1;
                CdReadyCallback(g_ArchiveSavedReadyCallback);
                CdControlF(CdlSetloc, &g_ArchiveCdCurLocation);
            } else {
                g_ArchiveCdDriveError = ARCHIVE_CD_DRIVE_ERR_READ;
                g_ArchiveCdDataSectorErrorCount += 1;
                g_ArchiveCdDriveState = ARCHIVE_CD_DRIVE_ERROR;
                CdControlF(CdlNop, NULL);
            }
            break;
        
        case ARCHIVE_CD_DRIVE_HALT:
            if (status == CdlComplete) {
                g_ArchiveCdDriveState = ARCHIVE_CD_DRIVE_READ_DATA_SECTOR;
                g_ArchiveCdHaltCompleteCount += 1;
                CdControlF(CdlPause, NULL);
            } else {
                g_ArchiveCdDriveError = ARCHIVE_CD_DRIVE_ERR_HALT;
                g_ArchiveCdDriveState = ARCHIVE_CD_DRIVE_ERROR;
                g_ArchiveCdHaltErrorCount += 1;
                CdControlF(CdlNop, NULL);
            }
            break;

        case ARCHIVE_CD_DRIVE_SET_ADPCM_PLAY_CHANNEL:
            if (status == CdlComplete) {
                g_ArchiveCdDriveState = ARCHIVE_CD_DRIVE_READ_ADPCM_SECTOR;
                channel = g_ArchiveCdChannel;
                g_ArchiveCdFilterChannel = channel;
                g_ArchiveCdFilter[0] = 1;
                CdControlF(CdlSetfilter, &g_ArchiveCdFilter);
            } else {
                g_ArchiveCdDriveError = ARCHIVE_CD_DRIVE_ERR_ADPCM;
                g_ArchiveCdDriveState = ARCHIVE_CD_DRIVE_ERROR;
                CdControlF(CdlNop, NULL);
            }
            break;

        case ARCHIVE_CD_DRIVE_READ_ADPCM_SECTOR:
            if (status == CdlComplete) {
                g_ArchiveCdDriveState = ARCHIVE_CD_DRIVE_READ_SECTOR;
                g_ArchiveCdReadStartCount += 1;
                g_ArchiveCdDataSectorCompleteCount += 1;
                CdReadyCallback(g_ArchiveSavedReadyCallback);
                CdControlF(CdlSetloc, &g_ArchiveCdCurLocation);
            } else {
                g_ArchiveCdDriveError = ARCHIVE_CD_DRIVE_ERR_ADPCM;
                g_ArchiveCdDriveState = ARCHIVE_CD_DRIVE_ERROR;
                g_ArchiveCdDataSectorErrorCount += 1;
                CdControlF(CdlNop, NULL);
            }
            break;

        case ARCHIVE_CD_DRIVE_RESET_MODE:
            if (status == CdlComplete) {
                g_ArchiveCdDriveState = ARCHIVE_CD_DRIVE_DONE;
                CdControlF(CdlPause, NULL);
            } else {
                g_ArchiveCdDriveError = ARCHIVE_CD_DRIVE_ERR_RESET_MODE;
                g_ArchiveCdDriveState = ARCHIVE_CD_DRIVE_ERROR;
                g_ArchiveCdHaltErrorCount += 1;
                CdControlF(CdlNop, NULL);
            }
            break;

        case ARCHIVE_CD_DRIVE_ERROR:
            if (status == CdlComplete && !(*pResult & CdlStatShellOpen)) {
                g_ArchiveCdDriveState = ARCHIVE_CD_DRIVE_HANDLE_ERROR;
                CdControlF(CdlGetTN, NULL);
            } else {
                g_ArchiveCdDriveState = ARCHIVE_CD_DRIVE_ERROR;
                CdControlF(CdlNop, NULL);
            }
            break;
        
        case ARCHIVE_CD_DRIVE_HANDLE_ERROR:
            // Error handler
            if (status == CdlComplete) {
                switch (g_ArchiveCdDriveError) {
                    case ARCHIVE_CD_DRIVE_ERR_SEEK:
                        // Set the target location and retry
                        g_ArchiveCdDriveState = ARCHIVE_CD_DRIVE_SEEK;
                        CdControlF(CdlSetloc, &g_ArchiveCdCurLocation);
                        break;
                    case ARCHIVE_CD_DRIVE_ERR_GENERIC:
                        g_ArchiveCdDriveState = ARCHIVE_CD_DRIVE_DONE;
                        CdControlF(CdlPause, NULL);
                        break;
                    case ARCHIVE_CD_DRIVE_ERR_READ:
                        // Pause the read and retry
                        g_ArchiveCdDriveState = ARCHIVE_CD_DRIVE_READ_DATA_SECTOR;
                        CdControlF(CdlPause, NULL);
                        break;
                    case ARCHIVE_CD_DRIVE_ERR_HALT:
                        g_ArchiveCdDriveState = ARCHIVE_CD_DRIVE_HALT;
                        CdControlF(CdlStop, NULL);
                        break;
                    case ARCHIVE_CD_DRIVE_ERR_ADPCM:
                        g_ArchiveCdDriveState = ARCHIVE_CD_DRIVE_SET_ADPCM_PLAY_CHANNEL;
                        CdControlF(CdlSetmode, &g_ArchiveCdMode);
                        break;
                    case ARCHIVE_CD_DRIVE_ERR_RESET_MODE:
                        g_ArchiveCdDriveState = ARCHIVE_CD_DRIVE_RESET_MODE;
                        CdControlF(CdlSetmode, &g_ArchiveCdMode);
                        break;
                    default:
                        return;
                }
            } else {
                g_ArchiveCdDriveState = ARCHIVE_CD_DRIVE_ERROR;
                CdControlF(CdlNop, NULL);
            }
            break;
        
        case ARCHIVE_CD_DRIVE_IDLE:
        default:
            return;
    }
}

void ArchiveCdReadyReadQueuedFile(u_char status) {
    StreamDataQueueEntry* pEntry;
    void* pData;
    u16 nId;
    u32 nSector;
    s32 entryIndex;
    s32 nWords;
    s32 nHalfSector;
    s32 i;
    s32 j;

    if (status != CdlDataReady)
        goto error;

    if (g_ArchiveStreamStopFlag > 0) {
        CdReadyCallback(NULL);
        CdDataCallback(NULL);
        g_ArchiveCurFileSize = 0;
        ArchiveCdSeekToFile(g_ArchiveCdChannel);
        g_ArchiveStreamQueueCount = 0;
        g_ArchivePendingReadCount = 0;
        return;
    }

    if (g_ArchiveCurFileSize >= CD_SECTOR_SIZE) {
        if (g_ArchiveStreamResumedFile == 0) {
            CdGetSector(&g_ArchiveSectorLocation, 3);
            CdGetSector(g_ArchiveStreamWritePointer, CD_SECTOR_SIZE / 4);
        }
    } else if (g_ArchiveCurFileSize > 0) {
        if (g_ArchiveStreamResumedFile == 0) {
            CdGetSector(&g_ArchiveSectorLocation, 3);
            CdGetSector(g_ArchiveStreamWritePointer, (g_ArchiveCurFileSize + 3) / 4);
            nWords = (g_ArchiveCurFileSize + 3) / 4;
            nHalfSector = CD_SECTOR_SIZE / 4;
            nHalfSector = nHalfSector - nWords;
            CdGetSector(g_ArchiveSectorScratch, nHalfSector);
        }
    }

    if ((CdPosToInt(&g_ArchiveSectorLocation) != g_ArchiveCurFileSector) && (g_ArchiveStreamResumedFile == 0)) {
        g_ArchiveStreamPositionErrors += 1;
        goto error;
    }

    g_ArchiveStreamWritePointer += CD_SECTOR_SIZE;
    g_ArchiveCurFileSize -= CD_SECTOR_SIZE;
    g_ArchiveCurFileSector += 1;
    if (g_ArchiveCurFileSize > 0)
        return;

    entryIndex = g_ArchiveStreamQueueIndex + 1;
    pEntry = (StreamDataQueueEntry*)((entryIndex * sizeof(StreamDataQueueEntry)) + (mem_addr)g_ArchiveStreamQueue);
    nId = pEntry->archiveIndex;
    g_ArchiveStreamQueueIndex = entryIndex;
    pData = pEntry->pData;
    g_ArchiveStreamWritePointer = pData;

    if ((nId == 0) || (pData == NULL))
        goto noEntry;

    nSector = ArchiveDecodeSectorAligned(nId);
    g_ArchiveCurFileSize = ArchiveDecodeSizeAligned(nId);

    if (g_ArchiveCurFileSector < nSector) {
        if (g_ArchiveCurFileSector + g_ArchiveStreamSeekWindow < nSector)
            goto seek;
        g_ArchiveStreamResumedFile = 1;
        g_ArchiveCurFileSize = (g_ArchiveCurFileSector - nSector) * CD_SECTOR_SIZE;
        g_ArchiveStreamQueueIndex -= 1;
        return;
    }

seek:
    if (nSector == g_ArchiveCurFileSector) {
        g_ArchiveStreamResumedFile = 0;
        g_ArchiveStreamQueueCount -= 1;
        return;
    }

    g_ArchiveStreamResumedFile = 0;
    g_ArchiveCurFileSector = nSector;
    g_ArchiveSavedReadyCallback = CdReadyCallback(NULL);
    CdIntToPos(g_ArchiveCurFileSector, &g_ArchiveCdCurLocation);
    g_ArchiveCdDriveState = ARCHIVE_CD_DRIVE_READ_DATA_SECTOR;
    CdSyncCallback(&ArchiveCdDriveCommandHandler);
    CdControlF(CdlPause, NULL);
    g_ArchiveStreamQueueCount -= 1;
    return;

noEntry:
    g_ArchiveCurFileSize = 0;
    CdReadyCallback(NULL);
    ArchiveCdSeekToFile(g_ArchiveCdChannel);
    g_ArchiveStreamQueueCount = 0;
    g_ArchivePendingReadCount = 0;
    return;

error:
    g_ArchiveReadRetryCount += 1;
    g_ArchiveSavedReadyCallback = CdReadyCallback(NULL);
    CdIntToPos(g_ArchiveCurFileSector, &g_ArchiveCdCurLocation);
    if (g_ArchiveReadRetryCount < ARCHIVE_READ_RETRY_MAX) {
        g_ArchiveCdDriveError = ARCHIVE_CD_DRIVE_ERR_READ;
    } else {
        for (i = 9999; i >= 0; i--) {
            for (j = 1999; j >= 0; j--) {
            }
        }
        g_ArchiveReadRetryCount = 0;
        g_ArchiveCdDriveError = ARCHIVE_CD_DRIVE_ERR_HALT;
        g_ArchiveCdReadRetryExhaustedCount += 1;
    }
    g_ArchiveCdDriveState = ARCHIVE_CD_DRIVE_ERROR;
    CdSyncCallback(&ArchiveCdDriveCommandHandler);
    CdControlF(CdlNop, NULL);
}

void ArchiveCdReadyReadFile(u_char status) {
    s32 nHalfSector;
    s32 nWords;
    s32 i;
    s32 j;

    if (status != CdlDataReady)
        goto error;

    if (g_ArchiveStreamStopFlag > 0)
        goto halt;

    if (g_ArchiveCurFileSize >= CD_SECTOR_SIZE) {
        CdGetSector(&g_ArchiveSectorLocation, 3);
        CdGetSector(g_ArchiveStreamWritePointer, CD_SECTOR_SIZE / 4);
    } else if (g_ArchiveCurFileSize > 0) {
        CdGetSector(&g_ArchiveSectorLocation, 3);
        CdGetSector(g_ArchiveStreamWritePointer, (g_ArchiveCurFileSize + 3) / 4);
        nWords = (g_ArchiveCurFileSize + 3) / 4;
        nHalfSector = CD_SECTOR_SIZE / 4;
        nHalfSector = nHalfSector - nWords;
        CdGetSector(g_ArchiveSectorScratch, nHalfSector);
    }

    if (CdPosToInt(&g_ArchiveSectorLocation) != g_ArchiveCurFileSector) {
        g_ArchiveFilePositionErrorCount += 1;
        goto error;
    }

    g_ArchiveCurFileSector += 1;
    g_ArchiveStreamWritePointer += CD_SECTOR_SIZE;
    g_ArchiveCurFileSize -= CD_SECTOR_SIZE;
    if (g_ArchiveCurFileSize > 0)
        return;

halt:
    CdReadyCallback(NULL);
    g_ArchiveCurFileSize = 0;
    ArchiveCdSeekToFile(g_ArchiveCdChannel);
    g_ArchivePendingReadCount = 0;
    return;

error:
    g_ArchiveReadRetryCount += 1;
    g_ArchiveSavedReadyCallback = CdReadyCallback(NULL);
    CdIntToPos(g_ArchiveCurFileSector, &g_ArchiveCdCurLocation);
    if (g_ArchiveReadRetryCount < ARCHIVE_READ_RETRY_MAX) {
        g_ArchiveCdDriveError = ARCHIVE_CD_DRIVE_ERR_READ;
    } else {
        for (i = 9999; i >= 0; i--) {
            for (j = 1999; j >= 0; j--) {
            }
        }
        g_ArchiveReadRetryCount = 0;
        g_ArchiveCdDriveError = ARCHIVE_CD_DRIVE_ERR_HALT;
        g_ArchiveCdReadRetryExhaustedCount += 1;
    }
    g_ArchiveCdDriveState = ARCHIVE_CD_DRIVE_ERROR;
    CdSyncCallback(&ArchiveCdDriveCommandHandler);
    CdControlF(CdlNop, NULL);
}

void ArchiveCdReadyReadStreamFile(u_char status) {
    int entryIndex;
    u16* pSection; // an ArchiveStreamFileSectionHeader: [0] state, [1] id
    CdlLOC* pLoc;
    int i;
    int j;
    int k;

    if (status != CdlDataReady)
        goto error;

    if (g_ArchiveStreamStopFlag > 0) {
        CdReadyCallback(NULL);
        CdDataCallback(NULL);
        g_ArchiveCurFileSize = 0;
        ArchiveCdSeekToFile(g_ArchiveCdChannel);
        g_ArchivePendingReadCount = 0;
        return;
    }

    if (g_ArchiveCurFileSize > 0) {
        for (i = 0; i < g_ArchiveStreamSectionCount; i++) {
            pSection = (u16*)&g_ArchiveStreamSections[g_ArchiveStreamQueueIndex];
            entryIndex = g_ArchiveStreamQueueIndex;
            g_ArchiveStreamQueueIndex++;
            if (g_ArchiveStreamQueueIndex >= g_ArchiveStreamSectionCount)
                g_ArchiveStreamQueueIndex = 0;
            if (pSection[0] == ARCHIVE_STREAM_FILE_NOT_LOADED)
                break;
        }

        if (pSection[0] != ARCHIVE_STREAM_FILE_NOT_LOADED)
            goto errorNoInc;

        pLoc = &g_ArchiveSectorLocation;
        CdGetSector(pLoc, 3);
        if (CdPosToInt(pLoc) == g_ArchiveCurFileSector) {
            pSection[1] = g_ArchiveStreamNextSectionId;
            pSection[0] = 1;
            g_ArchiveStreamNextSectionId++;
            CdGetSector(g_ArchiveStreamWritePointer + entryIndex * CD_SECTOR_SIZE, CD_SECTOR_SIZE / 4);
            g_ArchiveCurFileSize -= CD_SECTOR_SIZE;
            g_ArchiveCurFileSector += 1;
            if (g_ArchiveCurFileSize > 0)
                return;
        } else {
            g_ArchiveStreamSectionPositionErrors += 1;
            CdGetSector(g_ArchiveSectorScratch, CD_SECTOR_SIZE / 4);
            goto error;
        }
    }

    CdReadyCallback(NULL);
    g_ArchiveCurFileSize = 0;
    return;

error:
    g_ArchiveReadRetryCount += 1;
errorNoInc:
    g_ArchiveSavedReadyCallback = CdReadyCallback(NULL);
    CdIntToPos(g_ArchiveCurFileSector, &g_ArchiveCdCurLocation);
    if (g_ArchiveReadRetryCount < ARCHIVE_READ_RETRY_MAX) {
        g_ArchiveCdDriveError = ARCHIVE_CD_DRIVE_ERR_READ;
    } else {
        for (j = 9999; j >= 0; j--) {
            for (k = 1999; k >= 0; k--) {
            }
        }
        g_ArchiveReadRetryCount = 0;
        g_ArchiveCdDriveError = ARCHIVE_CD_DRIVE_ERR_HALT;
        g_ArchiveCdReadRetryExhaustedCount += 1;
    }
    g_ArchiveCdDriveState = ARCHIVE_CD_DRIVE_ERROR;
    CdSyncCallback(&ArchiveCdDriveCommandHandler);
    CdControlF(CdlNop, NULL);
}

void ArchiveCdReadyReadImageStream(u_char status) {
    int entryIndex;
    u16* pSection; // an ArchiveStreamFileSectionHeader: [0] state, [1] id
    CdlLOC* pLoc;
    int i;
    int j;
    int k;

    if (status != CdlDataReady)
        goto error;

    if (g_ArchiveStreamStopFlag > 0) {
        CdReadyCallback(NULL);
        CdDataCallback(NULL);
        g_ArchiveCurFileSize = 0;
        ArchiveCdSeekToFile(g_ArchiveCdChannel);
        g_ArchivePendingReadCount = 0;
        return;
    }

    if (g_ArchiveCurFileSize > 0) {
        for (i = 0; i < g_ArchiveStreamSectionCount; i++) {
            pSection = (u16*)&g_ArchiveStreamSections[g_ArchiveStreamQueueIndex];
            entryIndex = g_ArchiveStreamQueueIndex;
            g_ArchiveStreamQueueIndex++;
            if (g_ArchiveStreamQueueIndex >= g_ArchiveStreamSectionCount)
                g_ArchiveStreamQueueIndex = 0;
            if (pSection[0] == ARCHIVE_STREAM_FILE_NOT_LOADED)
                break;
        }

        if (pSection[0] != ARCHIVE_STREAM_FILE_NOT_LOADED)
            goto errorNoInc;

        pLoc = &g_ArchiveSectorLocation;
        CdGetSector(pLoc, 3);
        if (CdPosToInt(pLoc) == g_ArchiveCurFileSector) {
            pSection[1] = g_ArchiveStreamNextSectionId;
            pSection[0] = 1;
            g_ArchiveStreamNextSectionId++;
            CdGetSector(g_ArchiveStreamWritePointer + entryIndex * CD_SECTOR_SIZE, CD_SECTOR_SIZE / 4);
            g_ArchiveCurFileSize -= CD_SECTOR_SIZE;
            g_ArchiveCurFileSector += 1;
            if (g_ArchiveCurFileSize > 0)
                return;
        } else {
            g_ArchiveStreamSectionPositionErrors += 1;
            CdGetSector(g_ArchiveSectorScratch, CD_SECTOR_SIZE / 4);
            goto error;
        }
    }

    CdReadyCallback(NULL);
    g_ArchiveCurFileSize = 0;
    return;

error:
    g_ArchiveReadRetryCount += 1;
errorNoInc:
    g_ArchiveSavedReadyCallback = CdReadyCallback(NULL);
    CdIntToPos(g_ArchiveCurFileSector, &g_ArchiveCdCurLocation);
    if (g_ArchiveReadRetryCount < ARCHIVE_READ_RETRY_MAX) {
        g_ArchiveCdDriveError = ARCHIVE_CD_DRIVE_ERR_READ;
    } else {
        for (j = 9999; j >= 0; j--) {
            for (k = 1999; k >= 0; k--) {
            }
        }
        g_ArchiveReadRetryCount = 0;
        g_ArchiveCdDriveError = ARCHIVE_CD_DRIVE_ERR_HALT;
        g_ArchiveCdReadRetryExhaustedCount += 1;
    }
    g_ArchiveCdDriveState = ARCHIVE_CD_DRIVE_ERROR;
    CdSyncCallback(&ArchiveCdDriveCommandHandler);
    CdControlF(CdlNop, NULL);
}

void ArchiveStreamLoadSection(s32 unused0, s32 unused1) {
    s16 i;
    s32 nEntryIndex;
    s32 nSectorOffset;
    u16* pSection; // an ArchiveStreamFileSectionHeader: [0] state, [1] id

    if (g_ArchiveCurFileSize > 0) {
        for (i = 0; i < g_ArchiveStreamSectionCount; i++) {
            pSection = (u16*)&g_ArchiveStreamSections[g_ArchiveStreamQueueIndex];
            nEntryIndex = g_ArchiveStreamQueueIndex;
            g_ArchiveStreamQueueIndex++;
            if (g_ArchiveStreamQueueIndex >= g_ArchiveStreamSectionCount)
                g_ArchiveStreamQueueIndex = 0;
            if (pSection[0] == ARCHIVE_STREAM_FILE_NOT_LOADED)
                break;
        }

        if (pSection[0] == ARCHIVE_STREAM_FILE_NOT_LOADED) {
            i = 0;
            pSection[0] = 1;
            pSection[1] = g_ArchiveStreamNextSectionId;
            g_ArchiveStreamNextSectionId++;
            nSectorOffset = nEntryIndex * CD_SECTOR_SIZE;
            for (; i < RETRY_COUNT; i++) {
                if (PCread(g_ArchiveStreamFileHandle, (u8*)(nSectorOffset + (mem_addr)g_ArchiveStreamWritePointer), CD_SECTOR_SIZE) != 0)
                    break;
                GfxDrawArchiveReadRetry(i, 0, 0xFF, 0);
            }
            g_ArchiveCurFileSize -= CD_SECTOR_SIZE;
            g_ArchiveCurFileSector += 1;
        } else {
            g_ArchiveCurFileSize = 0;
        }
        if (g_ArchiveCurFileSize > 0)
            return;
    }

    g_ArchiveCurFileSize = 0;
}

void ArchiveRestorePendingCount(void) {
    g_ArchivePendingReadCount = g_ArchiveStreamQueueCount;
}

void ArchiveStreamFileDataCallback(void) {
    ArchiveStreamFileSectionHeader* pSection;
    ArchiveStreamFileSectionHeader* pCurrent;
    s16 i;

    pSection = g_ArchiveStreamSections;
    for (i = 0; i < g_ArchiveStreamSectionCount; i++, pSection++) {
        if (pSection->state == 1 && pSection->id == g_ArchiveStreamCurSectionId)
            break;
    }

    if (i == g_ArchiveStreamSectionCount)
        return;

    pSection->state = ARCHIVE_STREAM_FILE_READY;
    g_ArchiveStreamCurSectionId += 1;
    if (g_ArchiveCurFileSize > 0)
        return;

    if (g_ArchivePendingReadCount >= 2)
        return;

    g_ArchiveCurFileSize = 0;
    CdDataCallback(NULL);
    ArchiveCdSeekToFile(g_ArchiveCdChannel);
    g_ArchivePendingReadCount = 0;
}

void ArchiveImageStreamSectorCallback(void) {
    ArchiveStreamFileSectionHeader* pSection;
    ArchiveStreamFileSectionHeader* pIter;
    ArchiveStreamFileSectionHeader* pSections;
    u_long* pBuf;
    RECT rect;
    u16* pData;
    u16* pChunk;
    u32 nCommand;
    u32 nChunks;
    s32 sectorOffset;
    s32 nCoord;
    s16 i;

    // Two variables for one address: gcc's allocator only gives the scan loop retail's registers this way.
    pSections = g_ArchiveStreamSections;
    pSection = pSections;
    for (i = 0; i < g_ArchiveStreamSectionCount; i++, pSection++) {
        if (pSection->state == 1 && pSection->id == g_ArchiveStreamCurSectionId)
            break;
    }

    if (i == g_ArchiveStreamSectionCount)
        return;

    pSection->state = 2;
    sectorOffset = i * CD_SECTOR_SIZE;
    pBuf = (u_long*)(sectorOffset + (mem_addr)g_ArchiveStreamWritePointer);

    if (g_ArchiveImageChunksLeft == 0) {
        nCommand = *pBuf++;
        pData = (u16*)pBuf;
        if (nCommand < ARCHIVE_IMAGE_BLOCK_TYPE0 || nCommand > ARCHIVE_IMAGE_BLOCK_TYPE1) {
            g_ArchiveCurFileSize = 0;
            CdDataCallback(NULL);
            ArchiveCdSeekToFile(g_ArchiveCdChannel);
            g_ArchivePendingReadCount = 0;
            return;
        }

        if (nCommand == ARCHIVE_IMAGE_BLOCK_TYPE0) {
            switch (g_ArchiveImageType0PlaceMode) {
            case 1:
                g_ArchiveImageRectX = g_ArchiveImageType0X + pData[2];
                g_ArchiveImageRectY = g_ArchiveImageType0Y + pData[3];
                break;
            case 2:
                nCoord = g_ArchiveImageType0X + pData[0] + pData[2];
                g_ArchiveImageRectX = nCoord;
                nCoord = g_ArchiveImageType0Y + pData[1] + pData[3];
                g_ArchiveImageRectY = nCoord;
                break;
            default:
                g_ArchiveImageRectX = pData[0] + pData[2];
                g_ArchiveImageRectY = pData[1] + pData[3];
                break;
            }
        }

        if (nCommand == ARCHIVE_IMAGE_BLOCK_TYPE1) {
            switch (g_ArchiveImageType1PlaceMode) {
            case 1:
                g_ArchiveImageRectX = g_ArchiveImageType1X + pData[2];
                g_ArchiveImageRectY = g_ArchiveImageType1Y + pData[3];
                break;
            case 2:
                nCoord = g_ArchiveImageType1X + pData[0] + pData[2];
                g_ArchiveImageRectX = nCoord;
                nCoord = g_ArchiveImageType1Y + pData[1] + pData[3];
                g_ArchiveImageRectY = nCoord;
                break;
            default:
                g_ArchiveImageRectX = pData[0] + pData[2];
                g_ArchiveImageRectY = pData[1] + pData[3];
                break;
            }
        }

        pBuf += 2;
        g_ArchiveImageRectW = *(u16*)pBuf;
        pBuf += 2;
        if (g_ArchiveImageBlocksLeft == 0)
            g_ArchiveImageBlocksLeft = *pBuf;
        pBuf += 1;
        nChunks = *pBuf;
        pBuf += 1;
        g_ArchiveImageChunkHeights = (u16*)pBuf;
        g_ArchiveImageChunksLeft = nChunks;
    } else {
        rect.x = g_ArchiveImageRectX;
        rect.y = g_ArchiveImageRectY;
        rect.w = g_ArchiveImageRectW;
        rect.h = g_ArchiveImageChunkHeights[0];
        LoadImage(&rect, pBuf);

        pChunk = g_ArchiveImageChunkHeights;
        g_ArchiveImageChunkHeights = pChunk + 1;
        g_ArchiveImageRectY += pChunk[0];
        g_ArchiveImageChunksLeft -= 1;

        if (g_ArchiveImageChunksLeft <= 0) {
            g_ArchiveImageChunksLeft = 0;
            g_ArchiveImageBlocksLeft -= 1;
            for (i = 0; i < g_ArchiveStreamSectionCount; i++) {
                pIter = g_ArchiveStreamSections;
                pIter[i].state = ARCHIVE_STREAM_FILE_NOT_LOADED;
                pIter[i].id = 0;
            }

            if (g_ArchiveImageBlocksLeft <= 0) {
                g_ArchiveCurFileSize = 0;
                CdDataCallback(NULL);
                ArchiveCdSeekToFile(g_ArchiveCdChannel);
                g_ArchivePendingReadCount = 0;
                return;
            }
        }

        pSection->state = ARCHIVE_STREAM_FILE_NOT_LOADED;
    }

    g_ArchiveStreamCurSectionId += 1;
}

void ArchiveImageStreamProcessSector(void) {
    ArchiveStreamFileSectionHeader* pSection;
    ArchiveStreamFileSectionHeader* pIter;
    ArchiveStreamFileSectionHeader* pSections;
    u_long* pBuf;
    RECT rect;
    u16* pData;
    u16* pChunk;
    u32 nCommand;
    u32 nChunks;
    s32 sectorOffset;
    s32 nCoord;
    s16 i;

    // Two variables for one address: gcc's allocator only gives the scan loop retail's registers this way.
    pSections = g_ArchiveStreamSections;
    pSection = pSections;
    for (i = 0; i < g_ArchiveStreamSectionCount; i++, pSection++) {
        if (pSection->state == 1 && pSection->id == g_ArchiveStreamCurSectionId)
            break;
    }

    if (i == g_ArchiveStreamSectionCount)
        return;

    pSection->state = 2;
    sectorOffset = i * CD_SECTOR_SIZE;
    pBuf = (u_long*)(sectorOffset + (mem_addr)g_ArchiveStreamWritePointer);

    if (g_ArchiveImageChunksLeft == 0) {
        nCommand = *pBuf++;
        pData = (u16*)pBuf;
        if (nCommand < ARCHIVE_IMAGE_BLOCK_TYPE0 || nCommand > ARCHIVE_IMAGE_BLOCK_TYPE1)
            return;

        if (nCommand == ARCHIVE_IMAGE_BLOCK_TYPE0) {
            switch (g_ArchiveImageType0PlaceMode) {
            case 1:
                g_ArchiveImageRectX = g_ArchiveImageType0X + pData[2];
                g_ArchiveImageRectY = g_ArchiveImageType0Y + pData[3];
                break;
            case 2:
                nCoord = g_ArchiveImageType0X + pData[0] + pData[2];
                g_ArchiveImageRectX = nCoord;
                nCoord = g_ArchiveImageType0Y + pData[1] + pData[3];
                g_ArchiveImageRectY = nCoord;
                break;
            default:
                g_ArchiveImageRectX = pData[0] + pData[2];
                g_ArchiveImageRectY = pData[1] + pData[3];
                break;
            }
        }

        if (nCommand == ARCHIVE_IMAGE_BLOCK_TYPE1) {
            switch (g_ArchiveImageType1PlaceMode) {
            case 1:
                g_ArchiveImageRectX = g_ArchiveImageType1X + pData[2];
                g_ArchiveImageRectY = g_ArchiveImageType1Y + pData[3];
                break;
            case 2:
                nCoord = g_ArchiveImageType1X + pData[0] + pData[2];
                g_ArchiveImageRectX = nCoord;
                nCoord = g_ArchiveImageType1Y + pData[1] + pData[3];
                g_ArchiveImageRectY = nCoord;
                break;
            default:
                g_ArchiveImageRectX = pData[0] + pData[2];
                g_ArchiveImageRectY = pData[1] + pData[3];
                break;
            }
        }

        pBuf += 2;
        g_ArchiveImageRectW = *(u16*)pBuf;
        pBuf += 2;
        if (g_ArchiveImageBlocksLeft == 0)
            g_ArchiveImageBlocksLeft = *pBuf;
        pBuf += 1;
        nChunks = *pBuf;
        pBuf += 1;
        g_ArchiveImageChunkHeights = (u16*)pBuf;
        g_ArchiveImageChunksLeft = nChunks;
    } else {
        rect.x = g_ArchiveImageRectX;
        rect.y = g_ArchiveImageRectY;
        rect.w = g_ArchiveImageRectW;
        rect.h = g_ArchiveImageChunkHeights[0];
        LoadImage(&rect, pBuf);
        DrawSync(0);

        pChunk = g_ArchiveImageChunkHeights;
        g_ArchiveImageChunkHeights = pChunk + 1;
        g_ArchiveImageRectY += pChunk[0];
        g_ArchiveImageChunksLeft -= 1;

        if (g_ArchiveImageChunksLeft <= 0) {
            g_ArchiveImageChunksLeft = 0;
            g_ArchiveImageBlocksLeft -= 1;
            for (i = 0; i < g_ArchiveStreamSectionCount; i++) {
                pIter = g_ArchiveStreamSections;
                pIter[i].state = ARCHIVE_STREAM_FILE_NOT_LOADED;
                pIter[i].id = 0;
            }

            if (g_ArchiveImageBlocksLeft <= 0) {
                g_ArchiveCurFileSize = 0;
                g_ArchivePendingReadCount = 0;
                return;
            }
        }

        pSection->state = ARCHIVE_STREAM_FILE_NOT_LOADED;
    }

    g_ArchiveStreamCurSectionId += 1;
}

void ArchivePrintDebugState(void) {
    FontPrintfThunk("F%8x A%8x S%8x\n", g_ArchiveTable, g_ArchiveStreamWritePointer, g_ArchiveStreamSections);
    FontPrintfThunk("%d %d %d %d\n", g_ArchiveStreamSectionCount, g_ArchiveStreamQueueIndex, g_ArchiveImageBlocksLeft, g_ArchiveImageChunksLeft);
    FontPrintfThunk("%d %d %d %8x\n", g_ArchiveImageRectX, g_ArchiveImageRectY, g_ArchiveImageRectW, g_ArchiveImageChunkHeights);
    FontPrintfThunk("%d %d %d\n", g_ArchiveImageChunkHeights[0], g_ArchiveImageChunkHeights[1], g_ArchiveImageChunkHeights[2]);
}

u32 ArchiveGetDebugTable(void) {
    return g_ArchiveDebugTable;
}
