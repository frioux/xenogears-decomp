#include "common.h"
#include "psyq/libcd.h"
#include "psyq/libgte.h"
#include "psyq/libgpu.h"
#include "system/archive.h"
#include "system/controller.h"
#include "movie/movie.h"

// The marker every movie stream file's header starts with (MovieFileHeader.magic).
#define MOVIE_FILE_HEADER_MAGIC 0x160

// The SPU's maximum volume, which SoundPlayAudioManager takes as its volume.
#define SPU_VOL_MAX 0x7F

extern void SoundPlayAudioManager(void* pManager, s32 volume, s32 frames);
extern s32 SoundGetPendingSpuCommandType(u32 flags);
extern void* SoundCreateAudioManagerOnHeap(void* pFile);
extern char* ArchiveReadHddFile(char* pFilePath, int* pFileSize);
extern void SoundLoadWdsFile(void* pWdsFile, void* pUnk);
extern void HeapFree(void* pMem);
extern s32 ArchiveDecodeSizeAbsolute(int entryIndex);
extern char* ArchiveGetFilePath(int entryIndex);
extern u32 ArchiveGetDebugTable(void);
extern s32 ArchiveDecodeAlignedSize(u32 entryIndex);
extern s32 ArchiveReadFileFromCdSector(s32 sector, void* pDestBuffer, s32 fileSize, s32 arg3, u32 flags);
extern void ArchiveCdDataSync(int mode);
extern int PCopen(char* name, int flags, int perms);
extern int PClseek(int fd, int offset, int mode);
extern int PCread(int fd, char* buff, int len);
extern int PCclose(int fd);

// .rodata
extern char g_StrMovieBattle2Smd[];

extern void* g_MovieAudioManager;
extern s32 g_MovieStreamFileIndex;

typedef struct {
    /* 0x0 */ u16 magic;
    /* 0x2 */ u16 unk2;
    /* 0x4 */ u16 chunkIndex;
    /* 0x6 */ u16 chunkCount;
    /* 0x8 */ u32 frameIndex;
} MovieFileHeader; // Size: 0xC

extern s32 g_MovieStreamArchiveSection;

void MovieClearFrameBuffer(void) {
    RECT rect;

    rect.w = 0x280;
    rect.x = 0;
    rect.y = 0;
    rect.h = 0x1E0;
    ClearImage(&rect, 0, 0, 0);
    DrawSync(0);
}

s32 MovieFindFrameSector(s32 nFrame) {
    u8 buffer[0x1000];
    MovieFileHeader* pHeader;
    s32 state;
    s32 nFileIndex;
    s32 nBest;
    s32 nSectorSize;
    s32 nHeaderSize;
    s32 nHeaderSkip;
    char* pPath;
    s32 nHandle;
    s32 nCount;
    s32 nFrameSize;
    s32 nSize;
    s32 nScan;
    s32 nRead;

    state = g_MovieStreamArchiveSection;
    nBest = 0;
    if (state == 0) {
        ArchiveSetIndex(ARCHIVE_DIR_MOVIES, 0);
        if (g_MovieStreamFileIndex >= (s16)ArchiveDecodeSizeAbsolute(2)) {
            return;
        }
        nFileIndex = g_MovieStreamFileIndex + 3;
        pPath = ArchiveGetFilePath(nFileIndex);
        nSectorSize = 0x800;
        nHeaderSize = 0x20;
        nHeaderSkip = 0;
    } else if (state == 1) {
        ArchiveSetIndex(ARCHIVE_DIR_MOVIES, 1);
        if (g_MovieStreamFileIndex >= (s16)ArchiveDecodeSizeAbsolute(1)) {
            return;
        }
        nFileIndex = g_MovieStreamFileIndex + 2;
        pPath = ArchiveGetFilePath(nFileIndex);
        nSectorSize = 0x920;
        nHeaderSize = 0x28;
        nHeaderSkip = 8;
    } else if (state == 2) {
        return -1;
    }
    if (nFrame < 2) {
        return 0;
    }
    if (ArchiveGetDebugTable() != 0) {
        nHandle = PCopen(pPath, 0, 0);
        PClseek(nHandle, 0, 2);
        PClseek(nHandle, 0, 0);
        PCread(nHandle, buffer, nHeaderSize);
        pHeader = (MovieFileHeader*)(buffer + nHeaderSkip);
        nFrameSize = pHeader->chunkCount;
        nSize = (nFrame - 1) * nFrameSize - (nFrame - 1) / 4;
        PClseek(nHandle, nSize * nSectorSize, 0);
        nRead = PCread(nHandle, buffer, nHeaderSize);
        if (pHeader->frameIndex == nFrame && nRead != 0) {
            if (pHeader->chunkIndex == 0) {
                goto hdd_done;
            }
            nSize -= pHeader->chunkIndex;
            nScan = nSize - 2;
        } else {
            if (pHeader->frameIndex < nFrame && nBest < nSize && nRead != 0) {
                nBest = nSize;
            }
            nSize = (nFrame - 1) * nFrameSize - (nFrame - 1) / 4;
            nSize += nSize / 7;
            PClseek(nHandle, nSize * nSectorSize, 0);
            nRead = PCread(nHandle, buffer, nHeaderSize);
            pHeader = (MovieFileHeader*)(buffer + nHeaderSkip);
            if (pHeader->frameIndex == nFrame && nRead != 0) {
                if (pHeader->chunkIndex == 0) {
                    goto hdd_done;
                }
                nSize -= pHeader->chunkIndex;
                nScan = nSize - 2;
            } else {
                if (pHeader->frameIndex < nFrame && nBest < nSize && nRead != 0) {
                    nBest = nSize;
                }
                nScan = (nFrameSize - 1) * (nFrame - 1);
                if (nBest > 0) {
                    nScan = nBest;
                }
            }
        }
        for (;;) {
            nSize = nScan;
            PClseek(nHandle, nSize * nSectorSize, 0);
            nRead = PCread(nHandle, buffer, nHeaderSize);
            pHeader = (MovieFileHeader*)(buffer + nHeaderSkip);
            if (pHeader->magic == MOVIE_FILE_HEADER_MAGIC) {
                nScan = nSize + (pHeader->chunkCount - pHeader->chunkIndex);
            } else {
                nScan = nSize + 1;
            }
            if (pHeader->frameIndex == nFrame) {
                break;
            }
            if (nRead <= 0) {
                break;
            }
        }
        if (nRead == 0) {
            nSize = -1;
        }
    hdd_done:
        PCclose(nHandle);
        return nSize;
    } else {
        ArchiveReadFileFromCdSector(ArchiveDecodeSector(nFileIndex), buffer, 0x800, 0, 0);
        ArchiveCdDataSync(0);
        pHeader = (MovieFileHeader*)buffer;
        nFrameSize = pHeader->chunkCount;
        nCount = (ArchiveDecodeAlignedSize(nFileIndex) + nSectorSize - 1) / nSectorSize;
        nSize = (nFrame - 1) * nFrameSize - (nFrame - 1) / 4;
        ArchiveReadFileFromCdSector(ArchiveDecodeSector(nFileIndex) + nSize, buffer, 0x800, 0, 0);
        ArchiveCdDataSync(0);
        if (pHeader->frameIndex == nFrame && nSize < nCount) {
            if (pHeader->chunkIndex == 0) {
                goto cd_done;
            }
            nSize -= pHeader->chunkIndex;
            nScan = nSize - 2;
        } else {
            if (pHeader->frameIndex < nFrame && nBest < nSize && nSize < nCount) {
                nBest = nSize;
            }
            nSize = (nFrame - 1) * nFrameSize - (nFrame - 1) / 4;
            nSize += nSize / 7;
            ArchiveReadFileFromCdSector(ArchiveDecodeSector(nFileIndex) + nSize, buffer, 0x800, 0, 0);
            ArchiveCdDataSync(0);
            if (pHeader->frameIndex == nFrame && nSize < nCount) {
                if (pHeader->chunkIndex == 0) {
                    goto cd_done;
                }
                nSize -= pHeader->chunkIndex;
                nScan = nSize - 2;
            } else {
                if (pHeader->frameIndex < nFrame && nBest < nSize && nSize < nCount) {
                    nBest = nSize;
                }
                nScan = (nFrameSize - 1) * (nFrame - 1);
                if (nBest > 0) {
                    nScan = nBest;
                }
            }
        }
        do {
            nSize = nScan;
            ArchiveReadFileFromCdSector(ArchiveDecodeSector(nFileIndex) + nSize, buffer, 0x800, 0, 0);
            ArchiveCdDataSync(0);
            pHeader = (MovieFileHeader*)buffer;
            if (pHeader->magic == MOVIE_FILE_HEADER_MAGIC) {
                nScan = nSize + (pHeader->chunkCount - pHeader->chunkIndex);
            } else {
                nScan = nSize + 1;
            }
        } while (pHeader->frameIndex != nFrame && nScan < nCount);

    cd_done:
        if (nScan >= nCount) {
            nSize = -1;
        }
        return nSize;
    }
}

// Non-void so the size-check early-outs leave v0 = the slt result, which is what
// retail returns on that edge; `return result` needs a li v0,-1 and 4 extra bytes.
s32 MovieCheckStreamFileHeader(void) {
    u8 buffer[0x1000];
    MovieFileHeader* pHeader;
    s32 state;
    s32 nFileIndex;
    s32 nBest;
    s32 nSectorSize;
    s32 nHeaderSize;
    s32 nHeaderSkip;
    char* pPath;
    s32 nHandle;
    s32 nSize;
    s32 result;

    state = g_MovieStreamArchiveSection;
    result = -1;
    if (state == 0) {
        ArchiveSetIndex(ARCHIVE_DIR_MOVIES, 0);
        if (g_MovieStreamFileIndex >= (s16)ArchiveDecodeSizeAbsolute(2)) {
            return;
        }
        nFileIndex = g_MovieStreamFileIndex + 3;
        pPath = ArchiveGetFilePath(nFileIndex);
        nSectorSize = 0x800;
        nHeaderSize = 0x20;
        nHeaderSkip = 0;
    } else if (state == 1) {
        ArchiveSetIndex(ARCHIVE_DIR_MOVIES, 1);
        if (g_MovieStreamFileIndex >= (s16)ArchiveDecodeSizeAbsolute(1)) {
            return;
        }
        nFileIndex = g_MovieStreamFileIndex + 2;
        pPath = ArchiveGetFilePath(nFileIndex);
        nSectorSize = 0x920;
        nHeaderSize = 0x28;
        nHeaderSkip = 8;
    } else if (state == 2) {
        return result;
    }

    if (ArchiveGetDebugTable() != 0) {
        nHandle = PCopen(pPath, 0, 0);
        nSize = PClseek(nHandle, 0, 2);
        PClseek(nHandle, 0, 0);
        PClseek(nHandle, nSize - nSectorSize, 0);
        PCread(nHandle, buffer, nHeaderSize);
        pHeader = (MovieFileHeader*)(buffer + nHeaderSkip);
        if (pHeader->magic == MOVIE_FILE_HEADER_MAGIC) {
            result = pHeader->frameIndex;
        }
        PCclose(nHandle);
    } else {
        nSize = (ArchiveDecodeAlignedSize(nFileIndex) + nSectorSize - 1) / nSectorSize;
        ArchiveReadFileFromCdSector(ArchiveDecodeSector(nFileIndex) + nSize - 1, buffer, 0x800, 0, 0);
        ArchiveCdDataSync(0);
        pHeader = (MovieFileHeader*)buffer;
        if (pHeader->magic == MOVIE_FILE_HEADER_MAGIC) {
            result = pHeader->frameIndex;
        }
    }
    return result;
}

void MovieLoadSoundBanks(void) {
    char* pWdsFile;

    pWdsFile = ArchiveReadHddFile("c:\\work\\cdrom\\sound\\wave\\main_se.wd", 0);
    SoundLoadWdsFile(pWdsFile, 0);
    while ((SoundGetPendingSpuCommandType(0) << 16) != 0) {
    }
    HeapFree(pWdsFile);

    pWdsFile = ArchiveReadHddFile("c:\\work\\cdrom\\sound\\wave\\bat_se.wd", 0);
    SoundLoadWdsFile(pWdsFile, 0);
    while ((SoundGetPendingSpuCommandType(0) << 16) != 0) {
    }
    HeapFree(pWdsFile);

    pWdsFile = ArchiveReadHddFile("c:\\work\\cdrom\\sound\\wave\\gear_se.wd", 0);
    SoundLoadWdsFile(pWdsFile, 0);
    while ((SoundGetPendingSpuCommandType(0) << 16) != 0) {
    }
    HeapFree(pWdsFile);
}

void MovieCreateAudioManager(void) {
    char* pWdsFile;

    pWdsFile = ArchiveReadHddFile("c:\\work\\cdrom\\sound\\wave\\battle2.wd", 0);
    SoundLoadWdsFile(pWdsFile, 0);
    // SoundGetPendingSpuCommandType returns a 16-bit status, tested in the low half
    while ((SoundGetPendingSpuCommandType(0) << 16) != 0) {
    }
    HeapFree(pWdsFile);
    g_MovieAudioManager = SoundCreateAudioManagerOnHeap(ArchiveReadHddFile(g_StrMovieBattle2Smd, 0));
}

void MoviePlayAudioManager(void) {
    SoundPlayAudioManager(g_MovieAudioManager, SPU_VOL_MAX, 0);
}
