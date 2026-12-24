#include "common.h"
#include "main/game.h"
#include "system/archive.h"
#include "system/memory.h"
#include "system/sound.h"
#include "psyq/rand.h"
#include "system/graphics.h"
#include "system/menu.h"
#include "system/string.h"
#include "system/memory_map.h"
#include "psyq/memory.h"

// .bss
u8 D_8005946C;
void* g_SoundStreamReserveStart;
void* g_SoundStreamReserveBlock;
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

void GameLoadDefaultState(void) {
    u8 inBuf[0x14];
    u8 outBuf[0x14];
    int i;
    int j;
    void* pBuffer;

    ArchiveSetIndex(ARCHIVE_DIR_MENUS, 0);
    HeapChangeCurrentUser(HEAP_USER_HIG, 0);
    pBuffer = HeapAlloc(ArchiveDecodeAlignedSize(3), 1);
    ArchiveReadFileToBuffer(3, pBuffer, 0, CdlModeSpeed);
    ArchiveCdDataSync(0);
    memmove(&g_GameState, pBuffer, sizeof(g_GameState));
    HeapFree(pBuffer);

    for (i = 0; i < 31; i++) {
        for (j = 0; j < 20; j += 2) {
            inBuf[j] = GAME_NAMES[i].codes[j];
            inBuf[j + 1] = ((u8*)&g_GameState.strings[i])[j + 1];
            if (GAME_NAMES[i].codes[j] == 0xF && ((u8*)&g_GameState.strings[i])[j + 1] == 0) {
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

extern u8 g_SystemStreamedFileIndex;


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

void SoundLoadAndPlaySedsBank(void) {
    int i;
    u8 soundEffectId;
    void* pEndAddress;

    HeapChangeCurrentUser(HEAP_USER_HIG, 0);
    ArchiveSetIndex(ARCHIVE_DIR_BATTLE, 0);

    g_SoundStreamReserveStart = HeapAlloc(4, 1);
    g_SoundStreamReserveBlock = HeapAlloc((u32)g_SoundStreamReserveStart - BATTLE_START_LOAD_ADDR, 1);
    pEndAddress = (void*)BATTLE_START_LOAD_ADDR;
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
    ArchiveStartStreamQueue(g_SoundSedsStreamQueue, 0, CdlModeSpeed);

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

u8 GameRandomByteRange(s32 min, u8 max) {
    u32 minByte;
    u32 maxByte;
    s32 range;
    s32 result;

    minByte = min & 0xFF;
    if (minByte == 0xFF) {
        return 0xFF;
    }
    maxByte = max;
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
