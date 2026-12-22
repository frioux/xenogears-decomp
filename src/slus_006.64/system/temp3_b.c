#include "common.h"
#include "main/game.h"
#include "system/archive.h"
#include "system/memory.h"
#include "system/sound.h"

extern void SystemDecodeGlyphCodesN(u16* pInput, u8* pOutput, int count);

// .bss
u8 D_8005946C;
u32 g_SoundStreamReserveStart;
u32 g_SoundStreamReserveBlock;
u8 g_SystemBackdropColor[3];
u8 g_GameEncounterLoadPending;
u8 g_SoundEffectBankIndex;
s32 g_SystemSemiTransMode;
void* g_SoundStreamBuffer;
SoundFile* g_SoundSedsBank;

u8 g_GameResumeScene;
u8 g_MenuSavedMainMenuChoice;

// The names at the head of the game state, 20 bytes each, as the bytes this converts in place.
#define GAME_NAME(i) (((u8 (*)[20])&g_GameState)[i])

// PARKED: loop-pass decisions only; the body of every loop is retail's. gcc 2.7.2 hoists
// &g_GameState + 1 out of the row loop (one saved register too many), retail reloads it per row,
// and retail turns the row address into a second induction variable (s1, += 20) where this adds
// it up twice per row. The 31-row index gives retail's 620 bound and the copy of the row offset.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/temp3_b", GameLoadDefaultState);
#else
void GameLoadDefaultState(void) {
    u8 inBuf[0x14];
    u8 outBuf[0x14];
    int i;
    int j;
    void* pBuffer;
    u8* pRow;
    int k;
    u8 c;

    ArchiveSetIndex(ARCHIVE_DIR_MENUS, 0);
    HeapChangeCurrentUser(HEAP_USER_HIG, 0);
    pBuffer = HeapAlloc(ArchiveDecodeAlignedSize(3), 1);
    ArchiveReadFileToBuffer(3, pBuffer, 0, 0x80);
    ArchiveCdDataSync(0);
    memmove(&g_GameState, pBuffer, 0x2358);
    HeapFree(pBuffer);

    for (i = 0; i < 31; i++) {
        pRow = GAME_NAME(i);
        k = 0;
        for (j = 0; j < 20; j += 2) {
            inBuf[j] = pRow[k];
            inBuf[j + 1] = GAME_NAME(i)[j + 1];
            c = pRow[k];
            k += 2;
            if (c == 0xF && GAME_NAME(i)[j + 1] == 0) {
                break;
            }
        }
        SystemDecodeGlyphCodesN((u16*)inBuf, outBuf, j / 2);
        pRow = GAME_NAME(i);
        for (j = 0; j < 20; j++) {
            pRow[j] = outBuf[j];
        }
    }
    for (j = 0; j < 20; j++) {
        ((s16*)&g_SoundVolumeController)[j - 16] = 0;
    }
    g_MenuSavedMainMenuChoice = 6;
    g_GameResumeScene = 0;
}
#endif

extern u8 g_SystemStreamedFileIndex;
extern s32 g_SystemStreamedFileBuffer;
extern s32 g_SystemStreamedSecondFileBuffer;
extern s32 g_SystemStreamedFileData;

extern s32 ArchiveStartStreamedFilePair(s32, s32, s32*, s32*, s32*);

void ArchiveLoadStreamedFilePair(void) {
    ArchiveStartStreamedFilePair(g_SystemStreamedFileIndex, 0, &g_SystemStreamedFileBuffer, &g_SystemStreamedSecondFileBuffer, &g_SystemStreamedFileData);
}

void GameStartEncounterLoad(void) {
    g_GameEncounterLoadPending = 1;
    D_8005946C = 0;
    GameLoadDefaultState();
    ArchiveCdDataSync(0);
    g_SystemBackdropColor[0] = 0x88;
    g_SystemBackdropColor[1] = 0x76;
    g_SystemBackdropColor[2] = 0x54;
    g_SystemSemiTransMode = 2;
}

extern StreamDataQueueEntry g_SoundSedsStreamQueue[];
extern u8 g_SoundEffectIds[];
extern void SoundAddSedsEntry(SoundFile* pSoundFile);
extern void SoundPlaySoundEffectOnLastPair(s32 arg0);

void SoundLoadAndPlaySedsBank(void) {
    int i;
    u8 soundEffectId;
    void* pEndAddress;

    HeapChangeCurrentUser(HEAP_USER_HIG, 0);
    ArchiveSetIndex(0xC, 0);

    g_SoundStreamReserveStart = HeapAlloc(4, 1);
    g_SoundStreamReserveBlock = HeapAlloc(g_SoundStreamReserveStart + 0x7FE1C000, 1);
    pEndAddress = (void*)0x801E4000;
    g_SoundSedsBank = HeapAlloc(ArchiveDecodeAlignedSize(2), 1);
    g_SoundStreamBuffer = HeapAlloc(ArchiveDecodeAlignedSize(3), 1);

    g_SoundSedsStreamQueue[0].archiveIndex = 2;
    g_SoundSedsStreamQueue[1].archiveIndex = 3;
    g_SoundSedsStreamQueue[1].pData = g_SoundStreamBuffer;
    g_SoundSedsStreamQueue[2].archiveIndex = 4;
    g_SoundSedsStreamQueue[2].pData = pEndAddress;
    g_SoundSedsStreamQueue[3].archiveIndex = 0;
    g_SoundSedsStreamQueue[3].pData = NULL;
    g_SoundSedsStreamQueue[0].pData = g_SoundSedsBank;
    ArchiveStartStreamQueue(g_SoundSedsStreamQueue, 0, 0x80);

    while (ArchiveDataSync() == 3) {}

    SoundAddSedsEntry(g_SoundSedsBank);

    if (g_SoundEffectBankIndex != 4) {
        for (i = 0; i < 3;) {
            soundEffectId = g_SoundEffectIds[g_SoundEffectBankIndex * 3 + i];
            i++;
            if (soundEffectId != 0xFF) {
                SoundPlaySoundEffectOnLastPair((g_SoundSedsBank->sedId << 16) | soundEffectId);
            }
        }
    }
}

extern int rand(void);

s32 GameRandomByteRange(u32 min, u32 max) {
    u32 minByte;
    u32 maxByte;
    s32 range;
    s32 result;

    minByte = min & 0xFF;
    if (minByte == 0xFF) {
        return 0xFF;
    }
    maxByte = max & 0xFF;
    if (maxByte == 0) {
        return 0;
    }
    if (minByte == maxByte) {
        return minByte;
    }
    range = maxByte - minByte;
    if (range < 0xFF) {
        result = (min + (rand() & 0xFF) % (range + 1)) & 0xFF;
    } else {
        result = rand() & 0xFF;
    }
    return result;
}
