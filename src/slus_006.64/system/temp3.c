#include "common.h"
#include "main/game.h"
#include "system/menu.h"
#include "system/archive.h"
#include "system/memory.h"
#include "system/sound.h"
#include "psyq/libgpu.h"
#include "psyq/libcd.h"
#include "system/kernel.h"
#include "psyq/rand.h"

// .data
s32 D_8004F2F4 = 0;
s32 g_FieldScreenSetupDone = 0;
AudioManager* g_SoundPendingAudioManager = NULL;
s32 g_FieldTextRenderEnabled = 0;
s32 g_WorldMapAudioManagerLoaded = 0;
s32 g_GameWdsBankLoadState = -1;
s32 g_GamePartySkinsInitialized = 0;
s32 g_GameStagedFileSyncCount = 0;
s32 D_8004F314 = 0;
s32 g_FieldScriptTimerFrameCounter = 0;
s32 g_GamePartyQueuedSkinKind = 0;
s32 g_GamePartyUsesGearSkins = 0;
s32 g_GameRequestedWdsBankIndex = 255;
s32 g_FieldScriptTimerFlags = 255;

// g_GamePartyQueuedSkinKind values
#define PARTY_SKIN_KIND_CHARACTERS 1
#define PARTY_SKIN_KIND_GEARS 2
// Party skin ids: the characters' are their character ids, the gears' follow from here
#define PARTY_SKIN_GEAR_FIRST 0x10
// Archive indices: a skin's file is its id past the first
#define PARTY_SKIN_ARCHIVE_FIRST 5
#define GAME_ARCHIVE_UI_TEXTURE 0xA7
#define GAME_ARCHIVE_SOUND_SEDS 0xA8
s32 g_SoundSedsFileStaged = -1;
s32 g_GameStagedFileIndex = -1;
s32 g_GameStagedFileTag = -1;
s32 g_GameLoadedWdsBankIndex = -1;
s32 g_GameLoadedWdsStreamId = -1;
s32 g_GameAudioFadeInPending = -1;
s32 g_GameUITextureFileStaged = 0;
s32 g_GameReusePendingAudioManager = 0;
s32 g_GameSceneMapNum = -1;
s32 g_FieldPendingRequestCount = 0;
s32 g_GameWdsStreamInProgress = 0;
s32 g_GameWdsBankHeaderReadPending = 0;
s32 g_GameAudioManagerRunning = 0;
s32 g_GameHasLoadedWDS = 0;
s32 g_GameWdsFileLoadState = 1;
s32 g_GameWdsEntryFreed = 0;
s32 g_GameAudioAndWdsLoaded = 0;
s32 g_FieldSuppressStateChange = 0;
s32 g_PartyIsWaitingForStreamData = 0;
s32 g_FieldDisableCompassRender = 0;
s32 g_FieldP2RenderToggle = 0;
s32 g_FieldDisableGearRender = 0;
s16 g_GameWdsEntryReleased = 0;

extern StreamDataQueueEntry g_PartyStreamDataQueue[4];

// Conway's Game of Life, drawn as 8x8 tiles. One byte per cell, 28 rows of 40.
#define SYSTEM_CELL_ROWS 28
#define SYSTEM_CELL_COLUMNS 40
#define SYSTEM_CELL_COUNT (SYSTEM_CELL_ROWS * SYSTEM_CELL_COLUMNS)
// Below this many live cells the grid is re-seeded at random.
#define SYSTEM_CELL_MIN_LIVE_CELLS 20

extern u8* g_SystemCellGrid;
extern u8* g_SystemCellNeighborCounts;
extern void* g_SystemCellPrimBuffers[2];

void SystemInitializeCellGridBuffers(void) {
    int i;
    int j;

    g_SystemCellPrimBuffers[0] = HeapAlloc(0x3480, 1);
    g_SystemCellPrimBuffers[1] = HeapAlloc(0x3480, 1);
    g_SystemCellGrid = HeapAlloc(SYSTEM_CELL_COUNT, 1);
    g_SystemCellNeighborCounts = HeapAlloc(SYSTEM_CELL_COUNT, 1);

    for (i = 0; i < SYSTEM_CELL_ROWS; i++) {
        for (j = 0; j < SYSTEM_CELL_COLUMNS; j++) {
            g_SystemCellGrid[i * SYSTEM_CELL_COLUMNS + j] = 0;
            g_SystemCellNeighborCounts[i * SYSTEM_CELL_COLUMNS + j] = 0;
        }
    }
}

void SystemIncrementCellNeighborCount(s32 row, s32 column) {
    if (row < 0) {
        row = SYSTEM_CELL_ROWS;
    }
    if (row > SYSTEM_CELL_ROWS) {
        row = 0;
    }

    if (column < 0) {
        column = SYSTEM_CELL_COLUMNS;
    }
    if (column > SYSTEM_CELL_COLUMNS) {
        column = 0;
    }

    g_SystemCellNeighborCounts[row * SYSTEM_CELL_COLUMNS + column] += 1;
}

typedef struct {
    /* 0x0 */ u8 link[3]; // OT link address, written by AddPrim and preserved with the length byte
    /* 0x3 */ u8 len;     // words that follow the tag
    /* 0x4 */ u_long cmd;
    /* 0x8 */ u_long xy;
} SystemCellPrim; // Size: 0xC

void SystemStepCellGrid(u_long* pOt) {
    s32 j;
    s32 i;
    s32 count;
    // the walk's -1 must stay in its own register; folded into the add it re-allocates the whole body
    int one;
    s32 rowOffset;
    s32 gridOffset;
    SystemCellPrim* pPrim;

    pPrim = (SystemCellPrim*)g_SystemCellPrimBuffers[g_RenderContextIndex];
    count = 0;
    for (i = 0, gridOffset = 0; i < SYSTEM_CELL_ROWS; i++, gridOffset += SYSTEM_CELL_COLUMNS) {
        rowOffset = gridOffset;
        for (j = 0; j < SYSTEM_CELL_COLUMNS; j++) {
            if (g_SystemCellGrid[rowOffset + j] != 0) {
                pPrim->len = 2;
                pPrim->cmd = 0x70280000;
                pPrim->xy = (j << 3) | (i << 19);
                AddPrim(pOt, pPrim);
                pPrim++;
                count++;
                SystemIncrementCellNeighborCount(i - 1, j - 1);
                SystemIncrementCellNeighborCount(i - 1, j);
                SystemIncrementCellNeighborCount(i - 1, j + 1);
                SystemIncrementCellNeighborCount(i, j - 1);
                SystemIncrementCellNeighborCount(i, j + 1);
                SystemIncrementCellNeighborCount(i + 1, j - 1);
                SystemIncrementCellNeighborCount(i + 1, j);
                SystemIncrementCellNeighborCount(i + 1, j + 1);
            }
        }
    }

    for (i = 0; i < SYSTEM_CELL_COUNT; i++) {
        if (g_SystemCellNeighborCounts[i] != 2) {
            g_SystemCellGrid[i] = g_SystemCellNeighborCounts[i] == 3;
        }
        g_SystemCellNeighborCounts[i] = 0;
    }

    if (count < SYSTEM_CELL_MIN_LIVE_CELLS) {
        count = 0;
        i = rand() % SYSTEM_CELL_ROWS;
        j = rand() % SYSTEM_CELL_COLUMNS;
        do {
            i = i - (one = 1) + rand() % 3;
            j = j - (one = 1) + rand() % 3;
            if (i < 0) {
                i = SYSTEM_CELL_ROWS;
            }
            if (i > SYSTEM_CELL_ROWS) {
                i = 0;
            }
            if (j < 0) {
                j = SYSTEM_CELL_COLUMNS;
            }
            if (j > SYSTEM_CELL_COLUMNS) {
                j = 0;
            }
            g_SystemCellGrid[i * SYSTEM_CELL_COLUMNS + j] = 1;
            count++;
        } while (count < SYSTEM_CELL_MIN_LIVE_CELLS);
    }

    i = rand() % SYSTEM_CELL_ROWS;
    j = rand() % SYSTEM_CELL_COLUMNS;
    SystemIncrementCellNeighborCount(i - 1, j - 1);
    SystemIncrementCellNeighborCount(i - 1, j);
    SystemIncrementCellNeighborCount(i - 1, j + 1);
    SystemIncrementCellNeighborCount(i, j - 1);
    SystemIncrementCellNeighborCount(i, j + 1);
    SystemIncrementCellNeighborCount(i + 1, j - 1);
    SystemIncrementCellNeighborCount(i + 1, j);
    SystemIncrementCellNeighborCount(i + 1, j + 1);
}


void SystemResetGlobalState(void) {
    int i;

    g_GameWdsFileLoadState = 1;
    g_FieldScriptTimerFlags = 0xFF;
    g_GameRequestedWdsBankIndex = 0xFF;
    g_SoundPendingAudioManager = NULL;
    g_GameAudioAndWdsLoaded = 0;
    g_FieldScreenSetupDone = 0;
    g_GamePartyQueuedSkinKind = 0;
    g_GamePartyUsesGearSkins = 0;
    D_8004F314 = 0;
    g_GameStagedFileSyncCount = 0;
    g_GamePartySkinsInitialized = 0;
    g_FieldSuppressStateChange = 0;
    g_GameAudioManagerRunning = 0;
    g_GameHasLoadedWDS = 0;
    g_PartyIsWaitingForStreamData = 0;
    g_GameWdsBankHeaderReadPending = 0;
    g_GameWdsStreamInProgress = 0;
    g_FieldPendingRequestCount = 0;
    D_8004F2F4 = 0;
    g_GameUITextureFileStaged = 0;
    g_GameReusePendingAudioManager = 0;
    g_WorldMapAudioManagerLoaded = 0;
    g_GameWdsEntryFreed = 0;
    g_FieldTextRenderEnabled = 0;
    g_FieldDisableGearRender = 0;
    g_FieldP2RenderToggle = 0;
    g_FieldDisableCompassRender = 0;
    g_FieldDiscChangeFade = 0;
    g_GameDiscChangeRequest = GAME_DISC_CHANGE_NONE;
    g_GameWdsEntryReleased = 0;
    g_FieldScriptTimerFrameCounter = 0;
    g_GameStagedFileTag = -1;
    g_GameSceneMapNum = -1;
    g_GameLoadedWdsStreamId = -1;
    g_GameLoadedWdsBankIndex = -1;
    g_GameStagedFileIndex = -1;
    g_SoundSedsFileStaged = -1;
    g_GameAudioFadeInPending = -1;
    g_GameWdsBankLoadState = -1;

    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        g_GamePartyMemberSkins[i] = 0;
        g_FieldPartyGearActorIndices[i] = 0;
        g_FieldPartyActorSlots[i] = 0;
        g_GamePartyMembers[i] = 0;
    }

    for (i = 3; i >= 0; i--) {
        g_GameWdsEntries[i] = NULL;
    }
}

void GamePartySignalReinitialize(void) {
    g_GamePartySkinsInitialized = 0;
}

void GamePartyReloadSkinsFromFieldArchive(void) {
    g_GameStagedFileTag = -1;
    g_GameStagedFileIndex = -1;
    HeapChangeCurrentUser(HEAP_USER_YOSI, 0);
    ArchiveSetIndex(ARCHIVE_DIR_FIELD, 0);
    GamePartyStreamLoadSkinData(1);
}

int GameCharacterGetGearID(int characterIndex) {
    return g_pGameState->characters[characterIndex].gearId;
}

void GameWaitForCdData(void) {
    while (ArchiveDataSync()) {};
    ArchiveCdDataSync(0);
}

// Set GameState pointer to g_GameState, set party members accordingly 
// to it and stream load character skins for them.
void GamePartyCharactersInitializeSkins(void) {
    int i;
    int curPartyMemberIndex;
    int entryCount;
    void* pBuffer;

    g_pGameState = &g_GameState;
    curPartyMemberIndex = 0;
    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        g_GamePartyMembers[i] = CHARACTER_ID_NONE;
        if (g_pGameState->partyMembers[i] != CHARACTER_ID_NONE) {
            g_GamePartyMembers[curPartyMemberIndex++] = g_pGameState->partyMembers[i];
        }
    }
    
    for (i = 0, entryCount = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (g_GamePartyMembers[i] != CHARACTER_ID_NONE) {
            g_PartyStreamDataQueue[entryCount].archiveIndex = g_GamePartyMembers[i] + PARTY_SKIN_ARCHIVE_FIRST;
            g_GamePartyMemberSkins[i] = g_GamePartyMembers[i];
            pBuffer = HeapAlloc(ArchiveDecodeAlignedSize(g_GamePartyMembers[i] + PARTY_SKIN_ARCHIVE_FIRST), 0x0);
            g_PartyStreamDataPointers[entryCount] = pBuffer;
            g_PartyStreamDataQueue[entryCount].pData = pBuffer;
            HeapPinBlock(g_PartyStreamDataPointers[entryCount]);
            entryCount++;
        }
    }
    g_PartyStreamDataQueue[entryCount].pData = NULL;
    g_PartyStreamDataQueue[entryCount].archiveIndex = 0;
    ArchiveStartStreamQueue(g_PartyStreamDataQueue, 0, 0);
    g_GamePartyQueuedSkinKind = PARTY_SKIN_KIND_CHARACTERS;
}

// Set GameState pointer to g_GameState, set party members accordingly 
// to it and stream load gear skins for them.
void GamePartyGearsInitializeSkins(void) {
    int i;
    int curPartyMemberIndex;
    int entryCount;
    int gearId;
    void* pBuffer;

    g_pGameState = &g_GameState;
    curPartyMemberIndex = 0;
    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        g_GamePartyMembers[i] = CHARACTER_ID_NONE;
        if (g_pGameState->partyMembers[i] != CHARACTER_ID_NONE) {
            g_GamePartyMembers[curPartyMemberIndex++] = g_pGameState->partyMembers[i];
        }
    }

    for (i = 0, entryCount = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (g_GamePartyMembers[i] != CHARACTER_ID_NONE) {
            gearId = GameCharacterGetGearID(g_GamePartyMembers[i]);
            if (gearId == GEAR_ID_NONE) {
                gearId = 0;
            }
            gearId += PARTY_SKIN_GEAR_FIRST;
            g_PartyStreamDataQueue[entryCount].archiveIndex = gearId + PARTY_SKIN_ARCHIVE_FIRST;
            g_GamePartyMemberSkins[i] = gearId;
            pBuffer = HeapAlloc(ArchiveDecodeAlignedSize(gearId + PARTY_SKIN_ARCHIVE_FIRST), 0);
            g_PartyStreamDataPointers[entryCount] = pBuffer;
            g_PartyStreamDataQueue[entryCount].pData = pBuffer;
            HeapPinBlock(g_PartyStreamDataPointers[entryCount]);
            entryCount++;
        }
    }
    g_PartyStreamDataQueue[entryCount].pData = NULL;
    g_PartyStreamDataQueue[entryCount].archiveIndex = 0;
    ArchiveStartStreamQueue(g_PartyStreamDataQueue, 0, 0);
    g_GamePartyQueuedSkinKind = PARTY_SKIN_KIND_GEARS;
}

void GamePartySyncSkinData(void) {
    GameWaitForCdData();
    if (g_PartyIsWaitingForStreamData == 1) {
        GamePartySyncStreamedData();
        if (g_GamePartySkinsInitialized) return;
    } else if (g_GamePartySkinsInitialized) {
        GamePartyStreamLoadSkinData(0);
        return;
    }

    if (!g_GamePartySkinsInitialized) {
        if (!(g_GameSceneMapNum & 0xC000)) g_GamePartyUsesGearSkins = 0;
        else g_GamePartyUsesGearSkins = 1;
        
        g_PartyIsWaitingForStreamData = 0;
        if (g_GamePartyUsesGearSkins == 0) {
            if (g_GamePartyQueuedSkinKind != PARTY_SKIN_KIND_CHARACTERS) {
                GamePartyCharactersInitializeSkins();
                g_PartyIsWaitingForStreamData = 1;
            }
        } else if (g_GamePartyQueuedSkinKind != PARTY_SKIN_KIND_GEARS) {
            GamePartyGearsInitializeSkins();
            g_PartyIsWaitingForStreamData = 1;
        }
    }
}

void GamePartyStreamLoadSkinData(int loadCommonFiles) {
    int i;
    int entryIndex;

    HeapToggleErrorHandler(1);

    if (g_PartyIsWaitingForStreamData == 1) {
        GamePartySyncStreamedData();
    }
    GameWaitForCdData();
    
    for (i = 0, entryIndex = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (g_GamePartyMemberSkins[i] == CHARACTER_ID_NONE) {
            continue;
        }

        g_PartyStreamDataQueue[entryIndex].archiveIndex = g_GamePartyMemberSkins[i] + PARTY_SKIN_ARCHIVE_FIRST;
        g_PartyStreamDataPointers[entryIndex] = HeapAlloc(ArchiveDecodeAlignedSize(g_GamePartyMemberSkins[i] + PARTY_SKIN_ARCHIVE_FIRST), 0x1);
        g_PartyStreamDataQueue[entryIndex].pData = g_PartyStreamDataPointers[entryIndex];
        if (g_PartyStreamDataQueue[entryIndex].pData == 0) {
            for (i = 0; i < entryIndex; i++) {
                HeapUnpinBlock(g_PartyStreamDataPointers[i]);
                HeapFree(g_PartyStreamDataPointers[i]);
            }
            
            HeapToggleErrorHandler(0);
            return;
        }

        HeapPinBlock(g_PartyStreamDataPointers[entryIndex]);
        entryIndex++;
    }
        
    if (loadCommonFiles != 0) {
        g_GameUITextureFileBuffer = HeapAlloc(ArchiveDecodeAlignedSize(GAME_ARCHIVE_UI_TEXTURE), 0x1);
        g_PartyStreamDataQueue[entryIndex].pData = g_GameUITextureFileBuffer;
        if (g_PartyStreamDataQueue[entryIndex].pData != 0) {
            HeapPinBlock(g_PartyStreamDataQueue[entryIndex].pData);
            g_PartyStreamDataQueue[entryIndex].archiveIndex = GAME_ARCHIVE_UI_TEXTURE;
            entryIndex++;
            g_GameUITextureFileStaged = 1;
        }

        g_SoundSedsFileBuffer = HeapAlloc(ArchiveDecodeAlignedSize(GAME_ARCHIVE_SOUND_SEDS), 0x1);
        g_PartyStreamDataQueue[entryIndex].pData = g_SoundSedsFileBuffer;
        if (g_PartyStreamDataQueue[entryIndex].pData != 0) {
            HeapPinBlock(g_PartyStreamDataQueue[entryIndex].pData);
            g_PartyStreamDataQueue[entryIndex].archiveIndex = GAME_ARCHIVE_SOUND_SEDS;
            entryIndex++;
            g_SoundSedsFileStaged = 0;
        }
    }

    g_PartyStreamDataQueue[entryIndex].pData = 0;
    g_PartyStreamDataQueue[entryIndex].archiveIndex = 0;
    ArchiveStartStreamQueue(g_PartyStreamDataQueue, 0, 0); // Start streaming the queued requests
    g_PartyIsWaitingForStreamData = 1;
    HeapToggleErrorHandler(0);
}

void GamePartySyncStreamedData(void) {
    int i;
    
    if (g_PartyIsWaitingForStreamData) {
        GameWaitForCdData();
        for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
            HeapUnpinBlock(g_PartyDataBuffers[i]);
            if (g_GamePartyMembers[i] != CHARACTER_ID_NONE) {
                HeapUnpinBlock(g_PartyStreamDataPointers[i]);
                LZSSDecompress(g_PartyStreamDataPointers[i], g_PartyDataBuffers[i]);
                HeapFree(g_PartyStreamDataPointers[i]);
            }
        }
        g_PartyIsWaitingForStreamData = 0;
    }
}



int ArchiveLoadStagedFileIfChanged(int fileIndex, s32 tag) {
    if (g_GameStagedFileTag == tag && g_GameStagedFileIndex == fileIndex) {
        return 0;
    }

    if (ArchiveDataSync() == 0) {
        ArchiveCdDataSync(0);
        if (g_GameStagedFileTag != -1) {
            HeapUnpinBlock(g_GameStagedFileBuffer);
            HeapFree(g_GameStagedFileBuffer);
        }
        ArchiveLoadFileToPinnedBuffer(fileIndex);
        g_GameStagedFileTag = tag;
        g_GameStagedFileIndex = fileIndex;
    }
    
    return -1;
}

void ArchiveLoadFileToPinnedBuffer(int index) {
    g_GameStagedFileSize = ArchiveDecodeAlignedSize(index + 0xB8);
    g_GameStagedFileBuffer = HeapAlloc(g_GameStagedFileSize, 1);
    HeapPinBlock(g_GameStagedFileBuffer);
    ArchiveReadFileToBuffer(index + 0xB8, g_GameStagedFileBuffer, 0, CdlModeSpeed);
}

void GameFreeLoadedWdsEntry(void) {
    if (g_GameHasLoadedWDS == 1) {
        SoundFreeWdsEntry(g_GameCurLoadedWDS);
        g_GameHasLoadedWDS = 0;
    }
}



void SoundStopAndReleaseAudioManager(void) {
    if (g_GameAudioManagerRunning == 1) {
        SoundStopAudioManager(g_SoundAudioManager);
        if (g_GameReusePendingAudioManager == 0) {
            SoundDestroyAudioManager(g_SoundAudioManager);
        } else {
            g_SoundPendingAudioManager = g_SoundAudioManager;
        }
        g_GameAudioManagerRunning = 0;
        g_GameReusePendingAudioManager = 0;
    }
}

void SoundStopAndReleaseAudioManager(void);

void SoundFreeLoadedWdsAndAudioManager(void) {
    if (g_GameAudioAndWdsLoaded != 0) {
        SoundStopAndReleaseAudioManager();
        GameFreeLoadedWdsEntry();
    }
    g_GameLoadedWdsStreamId = -1;
    g_GameLoadedWdsBankIndex = -1;
    g_GameAudioAndWdsLoaded = 0;
}

void SystemNop(void) {}
