#ifndef _XENO_ARCHIVE_H
#define _XENO_ARCHIVE_H

#include "psyq/libcd.h"

// Directory bases for ArchiveSetIndex(base, sub): the files read after it come
// from header directory base + sub.
#define ARCHIVE_DIR_CORE 0x0
#define ARCHIVE_DIR_FIELD 0x4
// battle code and sounds (0), encounter files (1), stage actor archives and effect overlays (2)
#define ARCHIVE_DIR_BATTLE 0xC
#define ARCHIVE_DIR_MENUS 0x10
#define ARCHIVE_DIR_MOVIES 0x18
#define ARCHIVE_DIR_FIELD_WDS 0x1C
// the scripted battle event overlay and its files (0), its music (2), the battle's
// string tables and the events' encounter records (3)
#define ARCHIVE_DIR_BATTLE_EVENT 0x20
#define ARCHIVE_DIR_WORLD_MAP 0x24
// the files of the actors in a battle: character pairs (0), gears (1), actions (2)
#define ARCHIVE_DIR_BATTLE_ACTORS 0x28
// images, animation package and sound banks shared by a battle (0), and the
// per-actor archives and effect sound banks (1)
#define ARCHIVE_DIR_BATTLE_RESOURCES 0x2C
#define ARCHIVE_DIR_BATTLE_ENTRIES 0x30

#define CD_SECTOR_SIZE 0x800
#define RETRY_COUNT 0x4

#define STREAM_FILE_HEADER_SIZE 0x24

#define ARCHIVE_HEADER_ENTRY_SIZE 0x7
#define ARCHIVE_ENTRY_NAME_BUFFER_SIZE 0x40
#define ARCHIVE_MAX_SECTIONS 0x40

// What a read returns when the debug host's file would not close
#define ARCHIVE_ERR_CLOSE (-6)

#define ARCHIVE_CD_DRIVE_IDLE 0x0
#define ARCHIVE_CD_DRIVE_READ_SECTOR 0x1
#define ARCHIVE_CD_DRIVE_READ_DONE 0x2
#define ARCHIVE_CD_DRIVE_SEEK 0x3
#define ARCHIVE_CD_DRIVE_SEEK_DONE 0x4
#define ARCHIVE_CD_DRIVE_DONE 0x5
#define ARCHIVE_CD_DRIVE_READ_DATA_SECTOR 0x6
#define ARCHIVE_CD_DRIVE_HALT 0x7
#define ARCHIVE_CD_DRIVE_READ_ADPCM_SECTOR 0x8
#define ARCHIVE_CD_DRIVE_RESET_MODE 0x9
#define ARCHIVE_CD_DRIVE_ERROR 0xA
#define ARCHIVE_CD_DRIVE_HANDLE_ERROR 0xB
#define ARCHIVE_CD_DRIVE_SET_ADPCM_PLAY_CHANNEL 0xC

#define ARCHIVE_CD_DRIVE_ERR_SEEK 0x1
#define ARCHIVE_CD_DRIVE_ERR_GENERIC 0x2
#define ARCHIVE_CD_DRIVE_ERR_READ 0x3
#define ARCHIVE_CD_DRIVE_ERR_HALT 0x4
#define ARCHIVE_CD_DRIVE_ERR_ADPCM 0x5
#define ARCHIVE_CD_DRIVE_ERR_RESET_MODE 0x6

// ArchiveStartImageStream's place modes: an image goes where its block says, offset from the
// position given (any other mode: as the file says)
#define ARCHIVE_IMAGE_PLACE_AT_POSITION 1 // the position replaces the block's own
#define ARCHIVE_IMAGE_PLACE_OFFSET 2      // the position is added to the block's own
// Words of the header read off the front of each data sector
#define ARCHIVE_SECTOR_HEADER_WORDS 3
#define ARCHIVE_STREAM_FILE_NOT_LOADED 0x0
#define ARCHIVE_STREAM_FILE_READY 0x3

typedef struct {
    u_short state;
    u_short id;
    u_short size; // In # file sectors
    u_short blockCount; // consecutive headers that releasing this section frees
} ArchiveStreamFileSectionHeader;

// Stream file: the section count, then a section table of `sectionCount` entries.
// The payload starts STREAM_FILE_HEADER_SIZE past the count, so the table has room
// for its first entries inside the header.
typedef struct {
    /* 0x0 */ s32 sectionCount;
    /* 0x4 */ ArchiveStreamFileSectionHeader sections[1];
} ArchiveStreamFileHeader;

typedef struct {
    /* 0x0 */ u16 archiveIndex;
    /* 0x2 */ u16 _pad;
    /* 0x4 */ void* pData;
} StreamDataQueueEntry;

// A loaded file/archive header: a count followed by that many offsets, each
// relative to the start of the header.
typedef struct {
    /* 0x0 */ u32 count;
    /* 0x4 */ u32 offsets[1];
} SystemOffsetTable; // Size: 0x8

// An archive block once ResolveArchiveEntryPointers has turned its offsets into pointers.
typedef struct {
    /* 0x0 */ u32 count;
    /* 0x4 */ void* entries[1]; // count of them
} ResolvedArchive; // Size: 0x8

typedef struct {
    // the length of this array is unknown because we've lost the context giving the number of entries
    u8 *entries[1];
} SystemDataEntries;

// indices into SystemDataEntries.entries[]: which string/name table a lookup reads
#define SYSTEM_STRING_BANK_ACCESSORY 0x11
#define SYSTEM_STRING_BANK_ITEM 0x16
#define SYSTEM_STRING_BANK_WEAPON 0x17
#define SYSTEM_STRING_BANK_GLYPH 0x1B
#define SYSTEM_STRING_BANK_GEAR_ACCESSORY 0x32
#define SYSTEM_STRING_BANK_GEAR_WEAPON 51

extern ArchiveStreamFileSectionHeader* g_ArchiveStreamSections;
extern int g_ArchiveStreamSectionCount;

extern u32 g_ArchiveDebugTable;
extern u32 g_ArchiveHeader;
extern u32 g_ArchiveTable;
extern u32 g_CurArchiveOffset;
extern int g_ArchiveHeaderOffsetBase;
extern u_int g_ArchiveCdDriveState;
extern u_int g_ArchiveCdDriveError;
extern void* g_ArchiveCurStreamFile;
extern CdlLOC g_ArchiveCdCurLocation;
extern int g_ArchiveCurFileSize;

extern s32 g_ArchivePendingReadCount;
extern s32 g_ArchiveDebugFileHandle;
extern u_char* g_ArchiveCdResult;
extern s32 g_ArchiveCdLessMemoryCount;
extern s32 g_ArchiveCdReadRetryExhaustedCount;

extern u32 g_ArchiveCdReadStartCount;
extern u32 g_ArchiveCdReadCompleteCount;
extern u32 g_ArchiveCdReadStatusErrorCount;
extern u32 g_ArchiveCdDataSectorCompleteCount;
extern u32 g_ArchiveCdDataSectorErrorCount;
extern u32 g_ArchiveCdHaltCompleteCount;
extern u32 g_ArchiveCdHaltErrorCount;
extern void* g_ArchiveSavedReadyCallback;
extern char g_ArchiveCdFilter[]; // CdlFilter
extern u_char g_ArchiveCdMode[]; // u_char* - mode
extern u8* g_ArchiveCdModeLastByte;
extern int g_ArchiveStreamStopFlag;
extern int g_ArchiveCdChannel;
extern char g_ArchiveCdFilterChannel;

int ArchiveGetArchiveOffsetIndices(int* alignedIndex, int* remainder);
int ArchiveDecodeSize(int entryIndex);
int ArchiveDecodeSector(int entryIndex);
void ArchiveCdSeekToFile(int entryIndex);
void ArchiveCdDriveCommandHandler(u_char status, u_char* pResult);

extern void ArchiveCdSetMode(u_char mode);
extern void* ArchiveChangeStreamingFile(void* pStreamFile);
extern char* ArchiveGetFilePath(int entryIndex);
extern s32 ArchiveGetStreamBlock(s32* ppData, s32* ppBlock);
extern void ArchiveImageStreamSectorCallback(void);
extern u_char* ArchiveReadStreamSector(void);
extern u_short ArchiveReleaseStreamBlock(ArchiveStreamFileSectionHeader* pSection);
extern u_short ArchiveReleaseStreamSection(ArchiveStreamFileSectionHeader* pSection);
extern void ArchiveRestorePendingCount(void);
extern int ArchiveStartImageStream(int index, u32* pStreamFile, int channel, int unused, u16 type0PlaceMode, u16 type0X, u16 type0Y, u16 type1PlaceMode, u16 type1X, u16 type1Y);
extern int ArchiveStartStreamedFilePair(int nIndex, int nBaseIndex, void** pOut1, void** pOut2, void** pOut3);
extern StreamDataQueueEntry* ArchiveStreamAllocQueueData(int archiveIndex, StreamDataQueueEntry* pEntries);
extern void ArchiveStreamFileDataCallback(void);
extern void ArchiveStreamFreeQueueData(StreamDataQueueEntry* pEntries);

extern int ArchiveSetIndex(int directoryIndex, int entryIndex);

extern s32 ArchiveReadFileToBuffer(s32 index, u8* pBuffer, u32 channel, u32 flags);

extern unsigned int ResolveArchiveEntryPointers(SystemOffsetTable* pTable);
extern void* g_SystemStreamedFileBuffer;
extern void* g_SystemStreamedSecondFileBuffer;
extern void* g_SystemStreamedFileData;
extern s32 g_ArchiveReadRetryCount;

extern int* ArchiveAllocStreamFile(int numEntries, int allocMode);
extern int ArchiveCdDataSync(int mode);
extern void ArchiveCdSeekOrPause(int entryIndex);
extern int ArchiveDataSync(void);
extern int ArchiveDecodeAlignedSize(); // (unsigned int entryIndex); FieldLoadActorAnimationFiles passes a second argument
extern int ArchiveDecodeSectorAligned(int entryIndex);
extern int ArchiveDecodeSizeAbsolute(int entryIndex);
extern int ArchiveDecodeSizeAligned(int entryIndex);
extern int ArchiveGetCurFileSize(void);
extern u32 ArchiveGetDebugTable(void);
extern int ArchiveGetDiscNumber(void);
extern int ArchiveLoadStagedFileIfChanged(int fileIndex, s32 tag);
extern int ArchiveNoOp(); // battle_scene.c passes it arguments
extern s32 ArchiveReadFileFromCdSector(s32 sector, void* pDestBuffer, s32 fileSize, s32 channel, u32 flags);
extern char* ArchiveReadHddFile(char* pFilePath, int* pFileSize);
extern int ArchiveStartStreamQueue(StreamDataQueueEntry* pQueue, s32 channel, s32 mode);
extern void ArchiveStopTransfer(int channel);
extern void LZSSDecompress(void* pCompressed, void* pDecompressed);
extern void* LZSSHeapDecompress(void* pCompressedData, int flags);

extern u32 g_ArchiveCurEntryIndex;
extern s32 g_ArchiveCurFileSector;
extern s16 g_ArchiveDebugStreamFrameNumber;
extern s16 g_ArchiveDebugStreamSectionCount;
extern s32 g_ArchiveFilePositionErrorCount;
extern u8 g_ArchiveSectorScratch[];
extern u16 g_ArchiveStreamCurSectionId;
extern u16 g_ArchiveStreamNextSectionId;
extern s32 g_ArchiveStreamPositionErrors;
extern StreamDataQueueEntry* g_ArchiveStreamQueue;
extern s32 g_ArchiveStreamQueueIndex;
extern u16 g_ArchiveStreamReadSectionId;
extern s32 g_ArchiveStreamSectionPositionErrors;
extern s8* g_ArchiveStreamWritePointer;

extern int ArchiveClearStreamFileSections(void);
extern void ArchiveInit(u32 pArchiveTable, u32 pHeaderTable, u32 pDebugTable);
extern int ArchiveReadFile(u32 dbgEntryIndex, u8* pDestBuffer, s32 channel, s32 flags);
extern void ArchiveReset(void);
extern void GfxDrawArchiveReadRetry(int entryIndex, int r, int g, int b);

#endif
