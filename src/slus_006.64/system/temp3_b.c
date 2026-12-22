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

// The names at the head of the game state (GameState.strings), as the bytes this converts in place:
// up to ten glyph codes on disc, a 0x000F code ending the name early.
typedef struct {
    u8 codes[20];
} GameNameBytes;

#define GAME_NAMES ((GameNameBytes*)&g_GameState)

// PARKED: one instruction moved. Retail steps the even-byte pointer (a0 += 2) before the 0xF test,
// in its delay slot, with the other pointers stepped after the test; one index steps them all after
// it. A second index for the even byte (c = codes[k]; k += 2; then test c) gives retail's code
// except that the pointer set-up reads a2, a1, a0 for retail's a0, a2, a1: loop.c emits the index
// found last first, so the even byte's index would have to be found after j yet step before it.
// Ruled out: every loop form, index type and init order, pointer walks (a pointer set per row is no
// induction variable of the row loop: one saved register more), byte-pair and 2D views, inline
// accessors, a do-while (0) macro, ten minutes of permuter.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/temp3_b", GameLoadDefaultState);
#else
void GameLoadDefaultState(void) {
    u8 inBuf[0x14];
    u8 outBuf[0x14];
    int i;
    int j;
    void* pBuffer;

    ArchiveSetIndex(ARCHIVE_DIR_MENUS, 0);
    HeapChangeCurrentUser(HEAP_USER_HIG, 0);
    pBuffer = HeapAlloc(ArchiveDecodeAlignedSize(3), 1);
    ArchiveReadFileToBuffer(3, pBuffer, 0, 0x80);
    ArchiveCdDataSync(0);
    memmove(&g_GameState, pBuffer, 0x2358);
    HeapFree(pBuffer);

    for (i = 0; i < 31; i++) {
        for (j = 0; j < 20; j += 2) {
            inBuf[j] = GAME_NAMES[i].codes[j];
            inBuf[j + 1] = ((u8*)&g_GameState)[i * 20 + j + 1];
            if (GAME_NAMES[i].codes[j] == 0xF && ((u8*)&g_GameState)[i * 20 + j + 1] == 0) {
                break;
            }
        }
        SystemDecodeGlyphCodesN((u16*)inBuf, outBuf, j / 2);
        for (j = 0; j < 20; j++) {
            GAME_NAMES[i].codes[j] = outBuf[j];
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
