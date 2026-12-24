#include "common.h"
#include "psyq/libetc.h"
#include "system/archive.h"
#include "system/string.h"

#include "system/menu.h"
#include "psyq/libapi.h"
#include "menu/main.h"
#include "system/controller.h"
#include "system/memory.h"
#include "psyq/sys/fcntl.h"
#include "psyq/memory.h"
#include "system/menu_resource_polys.h"

// MenuFindFreeChunkIndex's index argument when the caller has none and wants a free one.
#define MENU_CHUNK_INDEX_NONE 0xFF
// The frame budget MenuWaitWindowInputOrCardChange spends waiting for a memory card status byte to change.
#define MENU_CARD_CHANGE_WAIT_FRAMES 180
// What MenuCopyCardSaveFile moves at a time: the header block, then one block per turn.
#define MENU_CARD_COPY_BLOCK_SIZE 0x200
// The save data MenuBuildSaveData fills; its last byte is the sum of the others
#define MENU_CARD_SAVE_DATA_SIZE 0x1F00

extern u8 g_MenuCardChunkInUse[][0x10];
extern u8* g_MenuCardChunkData;
extern u_char MenuWaitWindowInputOrCardChange(u_char);
extern int MenuEnumerateCardSaveFiles(u_char);

/* Enumerate one memory card's save directory into records[]: the per-card index
   range is cleared to MENU_SLOT_NONE, the card's "buXX:" prefix is listed with
   firstfile/nextfile, and the record names are copied in.
   The retry loop always leaves on its first pass, but it has to be a loop: with a plain
   `if` gcc swaps $s1 and $s2.
   The only remaining diff is a relocation: retail names D_801C50AC for prefix's
   s16, this reaches g_MenuCardPathPrefix0 + 4, the same address. */
int MenuEnumerateCardSaveFiles(u_char card) {
    struct DIRENTRY dir;
    MenuCardPrefix prefix;
    u_char count;
    s32 retry;
    s32 i;

    g_MenuCardSlotTotals[card] = 0;
    retry = 5;
    for (i = 0; i < MENU_CARD_RECORD_COUNT; i++) {
        g_Menu->pCardData->slotRecordIndexes[card * MENU_CARD_RECORD_COUNT + i] = MENU_SLOT_NONE;
        g_MenuCardChunkInUse[card][i] = 0;
    }
    if (card == 0) {
        memcpy(&prefix, &g_MenuCardPathPrefix0, MENU_CARD_PATH_PREFIX_LENGTH);
    } else {
        memcpy(&prefix, &g_MenuCardPathPrefix1, MENU_CARD_PATH_PREFIX_LENGTH);
    }
    while (--retry != 0) {
        count = 0;
        if (firstfile((char*)&prefix, &dir) == &dir) {
            do {
                strcpy(g_Menu->pCardData->records[card * MENU_CARD_RECORD_COUNT + count].ids, dir.name);
                count++;
            } while (nextfile(&dir) == &dir);
        }
        g_Menu->pCardData->cardSlotCounts[card] = count;
        break;
    }
    return count;
}

void MenuRunCardSlotOperations(void) {
    switch (g_Menu->pCardData->cardPollMode) {
    case MENU_CARD_POLL_DETECT:
        if (g_Menu->pCardData->cardEnumerated[0] == 0) {
            if ((u_char)MenuEnumerateCardSaveFiles(0) != 0) {
                g_Menu->cardOperation = MENU_CARD_OPERATION_IDLE;
            }
            g_Menu->pCardData->cardEnumerated[0] = 1;
        }
        if (g_Menu->pCardData->cardEnumerated[1] == 0) {
            if ((u_char)MenuEnumerateCardSaveFiles(1) != 0) {
                g_Menu->cardOperation = MENU_CARD_OPERATION_IDLE;
            }
            g_Menu->pCardData->cardEnumerated[1] = 1;
        }
        break;
    case MENU_CARD_POLL_ENUMERATE:
        if (g_Menu->pCardData->cardEnumerated[0] == 0) {
            MenuEnumerateCardSaveFiles(0);
            g_Menu->pCardData->cardEnumerated[0] = 1;
        }
        if (g_Menu->pCardData->cardEnumerated[1] == 0) {
            MenuEnumerateCardSaveFiles(1);
            g_Menu->pCardData->cardEnumerated[1] = 1;
        }
        break;
    }
}

int MenuReadFileChunk(u8* pPath, u8* pBuffer) {
    int fd;

    fd = open(pPath, FREAD | FWRITE);
    if (fd == -1) {
        return -1;
    }
    if (read(fd, pBuffer, MENU_IMAGE_CHUNK_SIZE) != MENU_IMAGE_CHUNK_SIZE) {
        close(fd);
        return -1;
    }
    close(fd);
    return 0;
}

extern u32 g_MenuSaveTitleTemplate[];

/* The prefix is a 6-byte block move out of an 8-byte {u32; s16} aggregate (a
   6-byte 4-aligned type cannot be declared in C), so it is a memcpy of 6; a
   field-wise copy cross-jumps the two arms. A struct assignment reads the 6-byte
   prefix as two `lw` and stores `sw` where retail has `sh`. */
void MenuLoadCardChunk(u_char card, u_char file) {
    MenuCardPrefix prefix;
    char path[0x40];
    s32 retry = 1;
    s32 i;

    if (card == 0) {
        memcpy(&prefix, &g_MenuCardPathPrefix0, MENU_CARD_PATH_PREFIX_LENGTH);
    } else {
        memcpy(&prefix, &g_MenuCardPathPrefix1, MENU_CARD_PATH_PREFIX_LENGTH);
    }
    strcpy(path, (char*)&prefix);
    strcat(path, g_Menu->pCardData->records[card * MENU_CARD_RECORD_COUNT + file].ids);
    while (1) {
        if (MenuReadFileChunk((u8*)path, g_Menu->pCardData->chunks[card * MENU_CARD_RECORD_COUNT + file].magic) != -1) {
            break;
        }
        if (--retry == 0) {
            break;
        }
        MenuWaitCardOperationFrames(card);
    }
    for (i = 0; i < g_Menu->pCardData->chunks[card * MENU_CARD_RECORD_COUNT + file].blockCount; i++) {
        g_Menu->pCardData->slotRecordIndexes[card * MENU_CARD_RECORD_COUNT + g_Menu->pCardData->slotWriteCursor] = card * MENU_CARD_RECORD_COUNT + file;
        g_Menu->pCardData->slotWriteCursor++;
    }
}
void MenuMarkSlotsWithGameSave(int card) {
    MenuCardSaveChunk* pChunk;
    int i;
    int j;
    int idx;
    int matched;

    for (i = 0; i < MENU_CARD_RECORD_COUNT; i++) {
        g_Menu->pCardData->slotHasGameSave[card * MENU_CARD_RECORD_COUNT + i] = 0;
    }
    for (j = 0; j < MENU_CARD_SLOT_COUNT; j++) {
        /* matched=1 in the for-init is what puts retail's li t1,1 after the
           hoisted record base; as a separate statement it lands above it. */
        for (i = 0, matched = 1; i < 0xC; i++) {
            if (g_Menu->pCardData->records[g_Menu->pCardData->slotRecordIndexes[card * MENU_CARD_RECORD_COUNT + j]].ids[i] != g_Menu->pCardData->gameSerialCode[i]) {
                matched = 0;
                break;
            }
        }
        if (matched) {
            g_Menu->pCardData->slotHasGameSave[card * MENU_CARD_RECORD_COUNT + j] = 1;
            idx = g_Menu->pCardData->slotRecordIndexes[card * MENU_CARD_RECORD_COUNT + j];
            pChunk = &g_Menu->pCardData->chunks[idx];
            g_MenuCardChunkData = pChunk->body.save.data;
            g_MenuCardChunkInUse[card][pChunk->body.save.index] = 1;
        }
    }
}


u_char MenuReadCardSaves(void) {
    char path[0x40];
    u8 savedCardStatus[MENU_CARD_COUNT];
    u_char waited = 0;
    u_char rebuildWindow = 0;
    u_char status;
    s32 card;
    s32 i;
    s32 frames;
    s32 recordIndex;

    g_MenuCardEventsOpen = 0;
    g_Menu->pCardData->cardPollMode = MENU_CARD_POLL_ENUMERATE;
    MenuRenderFrame();
    // Always 0: retail copies the flag before the wait below can set it, so the rebuild never runs.
    rebuildWindow = waited;
    if (g_Menu->pCardData->cardStatus[0] == 0 && g_Menu->pCardData->cardStatus[1] == 0) {
        MenuFreeWindow2Strings();
        g_Menu->pManager->window2StringsActive = 0;
        g_Menu->pManager->savePreviewBuilt = 0;
        MenuRenderFrame();
        MenuCreateWindow2Strings(0x23);
        g_Menu->cardSlotState = 1;
        g_Menu->pManager->shouldRenderCursors = 0;
        g_Menu->pCardData->previousSelectedSlot = MENU_SLOT_NONE;
        g_Menu->pCardData->selectedSlot = 0;
        if (g_Menu->pCardData->cardStatus[0] == 0 && g_Menu->pCardData->cardStatus[1] == 0) {
            g_Menu->pCardData->previousCardSlotCounts[0] = g_Menu->pCardData->previousCardSlotCounts[1] = MENU_SLOT_NONE;
            MenuRenderFrame();
            for (frames = 0x3B; frames != 0; frames--) {
                VSync(0);
            }
            waited = 1;
        }
        if (waited == 0) {
            MenuOpenCardEvents();
            g_Menu->pCardData->previousCardStatus[0] = g_Menu->pCardData->previousCardStatus[1] = MENU_SLOT_NONE;
            g_Menu->pCardData->cardEnumerated[0] = 0;
            g_Menu->pCardData->cardEnumerated[1] = 0;
            g_Menu->cardCheckTimer = MENU_CARD_CHECK_INTERVAL_FRAMES;
            MenuRenderFrame();
            g_MenuCardEventsOpen = 1;
        }
        MenuFreeWindow2Strings();
    }
    g_MenuCardCheckInterval = 1;
    savedCardStatus[0] = g_Menu->pCardData->cardStatus[0];
    savedCardStatus[1] = g_Menu->pCardData->cardStatus[1];
    if (waited == 0) {
        g_Menu->soundEffectsEnabled = 0;
        for (card = 0; card < MENU_CARD_COUNT; card++) {
            status = 0;
            if (g_Menu->pCardData->cardSlotCounts[card] != g_Menu->pCardData->previousCardSlotCounts[card] &&
                g_Menu->pCardData->cardSlotCounts[card] != 0) {
                MenuOpenCardEvents();
                for (i = 0; i < MENU_CARD_RECORD_COUNT; i++) {
                    g_Menu->pCardData->slotRecordIndexes[card * MENU_CARD_RECORD_COUNT + i] = MENU_SLOT_NONE;
                }
                if (card == 0) {
                    memcpy(path, &g_MenuCardPathPrefix0, MENU_CARD_PATH_PREFIX_LENGTH);
                } else {
                    memcpy(path, &g_MenuCardPathPrefix1, MENU_CARD_PATH_PREFIX_LENGTH);
                }
                strcat(path, (char*)g_MenuCardTempFileName);
                erase(path);
                g_Menu->pCardData->slotWriteCursor = 0;
                g_MenuCardSlotTotals[card] = 0;
                for (i = 0; i < g_Menu->pCardData->cardSlotCounts[card]; i++) {
                    if (g_Menu->pCardData->cardStatus[card] != 0 &&
                        savedCardStatus[0] == g_Menu->pCardData->cardStatus[0] &&
                        savedCardStatus[1] == g_Menu->pCardData->cardStatus[1]) {
                        MenuLoadCardChunk(card, i);
                        recordIndex = card * MENU_CARD_RECORD_COUNT + i;
                        MenuLoadSlotIcon(recordIndex);
                        g_Menu->pCardData->records[recordIndex].hasIcon = 1;
                        MenuRenderFrame();
                        if (g_Menu->pCardData->cardEnumerated[card] != 0) {
                            continue;
                        }
                        status = card + 1;
                    } else {
                        status = 2;
                    }
                    card = MENU_CARD_COUNT;
                    waited = 0;
                    break;
                }
                if (status == 0) {
                    for (; i < MENU_CARD_RECORD_COUNT; i++) {
                        g_Menu->pCardData->records[card * MENU_CARD_RECORD_COUNT + i].hasIcon = 0;
                    }
                    g_Menu->pCardData->previousCardSlotCounts[card] = g_Menu->pCardData->cardSlotCounts[card];
                }
            }
            if (status == 0 && g_Menu->pCardData->cardSlotCounts[card] == 0) {
                for (i = 0; i < MENU_CARD_RECORD_COUNT; i++) {
                    g_Menu->pCardData->records[card * MENU_CARD_RECORD_COUNT + i].hasIcon = 0;
                }
                g_Menu->pCardData->previousCardSlotCounts[card] = MENU_SLOT_NONE;
            }
        }
        if (status == 0) {
            MenuMarkSlotsWithGameSave(0);
            MenuMarkSlotsWithGameSave(1);
        }
    }
    if (status == 0) {
        if (rebuildWindow != 0) {
            g_Menu->pManager->savePreviewBuilt = 1;
        }
        if (g_Menu->pManager->shouldRenderCursors != 0 && g_Menu->pCursors->shouldUpdatePosition[0] != 0) {
            setXY4(&g_Menu->pCursors->polysCursor[g_Menu->pCursors->renderContexts[0]],
                   g_MenuCellPrimXs[g_MenuCardSlotOrder[g_Menu->pCardData->selectedSlot]] + 8, g_MenuCellPrimYs[g_MenuCardSlotOrder[g_Menu->pCardData->selectedSlot]] - 6,
                   g_MenuCellPrimXs[g_MenuCardSlotOrder[g_Menu->pCardData->selectedSlot]] + 0x18, g_MenuCellPrimYs[g_MenuCardSlotOrder[g_Menu->pCardData->selectedSlot]] - 6,
                   g_MenuCellPrimXs[g_MenuCardSlotOrder[g_Menu->pCardData->selectedSlot]] + 8, g_MenuCellPrimYs[g_MenuCardSlotOrder[g_Menu->pCardData->selectedSlot]] + 0xA,
                   g_MenuCellPrimXs[g_MenuCardSlotOrder[g_Menu->pCardData->selectedSlot]] + 0x18, g_MenuCellPrimYs[g_MenuCardSlotOrder[g_Menu->pCardData->selectedSlot]] + 0xA);
        }
    }
    g_Menu->soundEffectsEnabled = 1;
    g_MenuCardCheckInterval = 0x1E;
    return waited;
}

s32 MenuIsSlotUsable(s32 filter) {
    MenuCardData* pMenu = g_Menu->pCardData;
    s32 result = 1;
    s32 j;
    s32 idx = pMenu->selectedSlot;

    switch (filter) {
    case MENU_SLOT_FILTER_OCCUPIED:
        if (pMenu->cardSlotCounts[0] != 0 || pMenu->cardSlotCounts[1] != 0) {
            j = g_MenuCardSlotOrder[idx];
            if (pMenu->cardStatus[j / MENU_CARD_RECORD_COUNT] == 0) {
                result = 0;
            } else if (pMenu->slotRecordIndexes[j] == MENU_SLOT_NONE) {
                result = 0;
            }
        } else {
            result = 0;
        }
        break;
    case MENU_SLOT_FILTER_GAME_SAVE:
        if (pMenu->cardSlotCounts[0] != 0 || pMenu->cardSlotCounts[1] != 0) {
            j = g_MenuCardSlotOrder[idx];
            if (pMenu->cardStatus[j / MENU_CARD_RECORD_COUNT] == 0) {
                result = 0;
            } else if (pMenu->slotRecordIndexes[j] == MENU_SLOT_NONE) {
                result = 0;
            } else if (pMenu->slotHasGameSave[j] == 0) {
                result = 0;
            }
        } else {
            result = 0;
        }
        break;
    case MENU_SLOT_FILTER_CARD:
        j = g_MenuCardSlotOrder[idx];
        if (pMenu->cardStatus[j / MENU_CARD_RECORD_COUNT] == 0) {
            result = 0;
        }
        break;
    }
    if (result != 0) {
        g_Menu->cardSlotState = MENU_CARD_SLOT_STATE_READY;
    }
    return result;
}

s32 MenuFindFirstValidSlot(s32 filter) {
    s32 result = MENU_SLOT_NONE;
    s32 searching = 1;
    s32 start;
    s32 limit;
    s32 i;
    s32 j;

    start = (g_Menu->pCardData->cardStatus[0] == 0) ? MENU_CARD_SLOT_COUNT : 0;
    limit = MENU_CARD_COUNT * MENU_CARD_SLOT_COUNT;
    if (g_Menu->pCardData->cardStatus[1] == 0) {
        limit = MENU_CARD_SLOT_COUNT;
    }
    for (i = start; i < limit; i++) {
        if (!searching) {
            break;
        }
        switch (filter) {
        case MENU_SLOT_FILTER_OCCUPIED:
            if (g_Menu->pCardData->cardSlotCounts[0] != 0 || g_Menu->pCardData->cardSlotCounts[1] != 0) {
                j = g_MenuCardSlotOrder[i];
                if (g_Menu->pCardData->cardStatus[j / MENU_CARD_RECORD_COUNT] != 0 && g_Menu->pCardData->slotRecordIndexes[j] != MENU_SLOT_NONE) {
                    result = i;
                    searching = 0;
                }
            } else {
                searching = 0;
            }
            break;
        case MENU_SLOT_FILTER_GAME_SAVE:
            if (g_Menu->pCardData->cardSlotCounts[0] != 0 || g_Menu->pCardData->cardSlotCounts[1] != 0) {
                j = g_MenuCardSlotOrder[i];
                if (g_Menu->pCardData->cardStatus[j / MENU_CARD_RECORD_COUNT] != 0 && g_Menu->pCardData->slotRecordIndexes[j] != MENU_SLOT_NONE &&
                    g_Menu->pCardData->slotHasGameSave[j] != 0) {
                    result = i;
                    searching = 0;
                }
            } else {
                searching = 0;
            }
            break;
        case MENU_SLOT_FILTER_CARD:
            j = g_MenuCardSlotOrder[i];
            if (g_Menu->pCardData->cardStatus[j / MENU_CARD_RECORD_COUNT] != 0) {
                result = i;
                searching = 0;
            }
            break;
        }
    }
    g_Menu->cardSlotState = MENU_CARD_SLOT_STATE_READY;
    return result;
}
void MenuMoveSlotCursorRight(s32 filter, s32 slot) {
    MenuCardData* pMenu;
    s32 i;
    s32 j;

    switch (filter) {
    case MENU_SLOT_FILTER_OCCUPIED:
        for (i = slot; i + 3 < MENU_CARD_COUNT * MENU_CARD_SLOT_COUNT; i += 3) {
            j = g_MenuCardSlotOrder[i + 3];
            if (g_Menu->pCardData->slotRecordIndexes[j] != MENU_SLOT_NONE) {
                g_Menu->pCardData->selectedSlot = i + 3;
                break;
            }
        }
        if (i + 3 < MENU_CARD_COUNT * MENU_CARD_SLOT_COUNT) {
            break;
        }
        i = g_Menu->pCardData->selectedSlot + 3;
        if (i < MENU_CARD_COUNT * MENU_CARD_SLOT_COUNT) {
            for (; i + 1 < MENU_CARD_COUNT * MENU_CARD_SLOT_COUNT; i++) {
                if (g_Menu->pCardData->slotRecordIndexes[g_MenuCardSlotOrder[i + 1]] != MENU_SLOT_NONE) {
                    g_Menu->pCardData->selectedSlot = i + 1;
                    break;
                }
            }
        }
        break;
    case MENU_SLOT_FILTER_GAME_SAVE:
        i = slot;
        while (i + 3 < MENU_CARD_COUNT * MENU_CARD_SLOT_COUNT) {
            pMenu = g_Menu->pCardData;
            if (pMenu->slotRecordIndexes[g_MenuCardSlotOrder[i + 3]] == MENU_SLOT_NONE || pMenu->slotHasGameSave[g_MenuCardSlotOrder[i + 3]] == 0) {
                i += 3;
                continue;
            }
            pMenu->selectedSlot = i + 3;
            break;
        }
        if (i + 3 < MENU_CARD_COUNT * MENU_CARD_SLOT_COUNT) {
            break;
        }
        i = g_Menu->pCardData->selectedSlot + 3;
        if (i < MENU_CARD_COUNT * MENU_CARD_SLOT_COUNT) {
            while (i + 1 < MENU_CARD_COUNT * MENU_CARD_SLOT_COUNT) {
                if (g_Menu->pCardData->slotRecordIndexes[g_MenuCardSlotOrder[i + 1]] == MENU_SLOT_NONE || g_Menu->pCardData->slotHasGameSave[g_MenuCardSlotOrder[i + 1]] == 0) {
                    i++;
                    continue;
                }
                g_Menu->pCardData->selectedSlot = i + 1;
                break;
            }
        }
        break;
    case MENU_SLOT_FILTER_CARD:
        if (g_Menu->pCardData->cardStatus[(slot + 3) / MENU_CARD_SLOT_COUNT] != 0) {
            // The same scans as cases 0 and 1, taking the first slot without a test.
            for (i = slot; i + 3 < MENU_CARD_COUNT * MENU_CARD_SLOT_COUNT; i += 3) {
                g_Menu->pCardData->selectedSlot = i + 3;
                break;
            }
            if (i + 3 < MENU_CARD_COUNT * MENU_CARD_SLOT_COUNT) {
                break;
            }
            i = g_Menu->pCardData->selectedSlot + 3;
            if (i < MENU_CARD_COUNT * MENU_CARD_SLOT_COUNT) {
                for (; i + 1 < MENU_CARD_COUNT * MENU_CARD_SLOT_COUNT; i++) {
                    g_Menu->pCardData->selectedSlot = i + 1;
                    break;
                }
            }
        }
        break;
    }
}

void MenuMoveSlotCursorLeft(s32 filter, s32 slot) {
    MenuCardData* pMenu;
    s32 i;
    s32 j;

    switch (filter) {
    case MENU_SLOT_FILTER_OCCUPIED:
        for (i = slot; i - 3 >= 0; i -= 3) {
            j = g_MenuCardSlotOrder[i - 3];
            if (g_Menu->pCardData->slotRecordIndexes[j] != MENU_SLOT_NONE) {
                g_Menu->pCardData->selectedSlot = i - 3;
                break;
            }
        }
        if (i - 3 >= 0) {
            break;
        }
        i = g_Menu->pCardData->selectedSlot - 3;
        if (i >= 0) {
            for (; i - 1 >= 0; i--) {
                j = g_MenuCardSlotOrder[i - 1];
                if (g_Menu->pCardData->slotRecordIndexes[j] != MENU_SLOT_NONE) {
                    g_Menu->pCardData->selectedSlot = i - 1;
                    break;
                }
            }
        }
        break;
    case MENU_SLOT_FILTER_GAME_SAVE:
        i = slot;
        while (i - 3 >= 0) {
            if (g_Menu->pCardData->slotRecordIndexes[g_MenuCardSlotOrder[i - 3]] == MENU_SLOT_NONE || g_Menu->pCardData->slotHasGameSave[g_MenuCardSlotOrder[i - 3]] == 0) {
                i -= 3;
                continue;
            }
            g_Menu->pCardData->selectedSlot = i - 3;
            break;
        }
        if (i - 3 >= 0) {
            break;
        }
        pMenu = g_Menu->pCardData;
        i = pMenu->selectedSlot - 3;
        if (i >= 0) {
            while (i - 1 >= 0) {
                if (g_Menu->pCardData->slotRecordIndexes[g_MenuCardSlotOrder[i - 1]] == MENU_SLOT_NONE || g_Menu->pCardData->slotHasGameSave[g_MenuCardSlotOrder[i - 1]] == 0) {
                    i--;
                    continue;
                }
                g_Menu->pCardData->selectedSlot = i - 1;
                break;
            }
        }
        break;
    case MENU_SLOT_FILTER_CARD:
        if (g_Menu->pCardData->cardStatus[(slot - 3) / MENU_CARD_SLOT_COUNT] != 0) {
            // The same scans as cases 0 and 1, taking the first slot without a test.
            for (i = slot; i - 3 >= 0; i -= 3) {
                g_Menu->pCardData->selectedSlot = i - 3;
                break;
            }
            if (i - 3 >= 0) {
                break;
            }
            i = g_Menu->pCardData->selectedSlot - 3;
            if (i >= 0) {
                for (; i - 1 >= 0; i--) {
                    g_Menu->pCardData->selectedSlot = i - 1;
                    break;
                }
            }
        }
        break;
    }
}

// Moves the card-slot cursor down one slot. Cases 0 and 2 index the table and g_Menu->pCardData
// inline: a local there rotates the case 1 registers.
void MenuMoveSlotCursorDown(s32 filter, s32 slot) {
    MenuCardData* pMenu;
    s32 i;
    s32 j;

    switch (filter) {
    case MENU_SLOT_FILTER_OCCUPIED:
        for (i = slot; i + 1 < MENU_CARD_COUNT * MENU_CARD_SLOT_COUNT; i++) {
            if (g_Menu->pCardData->slotRecordIndexes[g_MenuCardSlotOrder[i + 1]] != MENU_SLOT_NONE) {
                g_Menu->pCardData->selectedSlot = i + 1;
                break;
            }
        }
        break;
    case MENU_SLOT_FILTER_GAME_SAVE:
        i = slot;
        while (i + 1 < MENU_CARD_COUNT * MENU_CARD_SLOT_COUNT) {
            pMenu = g_Menu->pCardData;
            j = g_MenuCardSlotOrder[i + 1];
            if (pMenu->slotRecordIndexes[j] == MENU_SLOT_NONE || pMenu->slotHasGameSave[j] == 0) {
                i++;
                continue;
            }
            pMenu->selectedSlot = i + 1;
            break;
        }
        break;
    case MENU_SLOT_FILTER_CARD:
        if (g_Menu->pCardData->cardStatus[(slot + 1) / MENU_CARD_SLOT_COUNT] != 0) {
            i = slot + 1;
            if (i < MENU_CARD_COUNT * MENU_CARD_SLOT_COUNT) {
                g_Menu->pCardData->selectedSlot = i;
            }
        }
        break;
    }
}

// Moves the card-slot cursor up one slot. Case 0 indexes through the table inline:
// a `j` local there rotates the case 1 registers.
void MenuMoveSlotCursorUp(s32 filter, s32 slot) {
    MenuCardData* pMenu;
    MenuCardData* pMenuFirst;
    s32 j;
    s32 i;

    switch (filter) {
    case MENU_SLOT_FILTER_OCCUPIED:
        for (i = slot; i - 1 >= 0; i--) {
            pMenuFirst = g_Menu->pCardData;
            if (pMenuFirst->slotRecordIndexes[g_MenuCardSlotOrder[i - 1]] != MENU_SLOT_NONE) {
                pMenuFirst->selectedSlot = i - 1;
                break;
            }
        }
        break;
    case MENU_SLOT_FILTER_GAME_SAVE:
        i = slot;
        while (i - 1 >= 0) {
            pMenu = g_Menu->pCardData;
            j = g_MenuCardSlotOrder[i - 1];
            if (pMenu->slotRecordIndexes[j] == MENU_SLOT_NONE || pMenu->slotHasGameSave[j] == 0) {
                i--;
                continue;
            }
            pMenu->selectedSlot = i - 1;
            break;
        }
        break;
    case MENU_SLOT_FILTER_CARD:
        if (g_Menu->pCardData->cardStatus[(slot - 1) / MENU_CARD_SLOT_COUNT] != 0) {
            i = slot - 1;
            if (i >= 0) {
                g_Menu->pCardData->selectedSlot = i;
            }
        }
        break;
    }
}

s32 MenuHandleCardSlotInput(s32 filter) {
    s32 result;

    result = 0;
    switch (g_Menu->input) {
    case MENU_INPUT_CONFIRM:
        result = MENU_SLOT_INPUT_CONFIRM;
        break;
    case MENU_INPUT_BACK:
        result = MENU_SLOT_INPUT_BACK;
        break;
    case MENU_INPUT_RIGHT:
        MenuMoveSlotCursorRight(filter, g_Menu->pCardData->selectedSlot);
        break;
    case MENU_INPUT_LEFT:
        MenuMoveSlotCursorLeft(filter, g_Menu->pCardData->selectedSlot);
        break;
    case MENU_INPUT_DOWN:
        MenuMoveSlotCursorDown(filter, g_Menu->pCardData->selectedSlot);
        break;
    case MENU_INPUT_UP:
        MenuMoveSlotCursorUp(filter, g_Menu->pCardData->selectedSlot);
        break;
    }
    if (g_Menu->pCardData->selectedSlot != g_Menu->pCardData->previousSelectedSlot) {
        MenuUpdateSavePreview(g_Menu->pCardData->slotRecordIndexes[g_MenuCardSlotOrder[g_Menu->pCardData->selectedSlot]],
            g_Menu->pCardData->slotHasGameSave[g_MenuCardSlotOrder[g_Menu->pCardData->selectedSlot]]);
        g_Menu->pCardData->previousSelectedSlot = g_Menu->pCardData->selectedSlot;
    }
    return result;
}

void MenuBuildSaveTitleSlotNumber(u_char saveIndex) {
    s32 n;
    s32 tens;

    n = saveIndex + 1;
    memcpy(g_Menu->pCardData->saveTitle, g_MenuSaveTitleTemplate, 0x1B);
    g_Menu->pCardData->saveTitle[0x1A] = 0x82;
    tens = n / 10;
    g_Menu->pCardData->saveTitle[0x1B] = tens + 0x4F;
    g_Menu->pCardData->saveTitle[0x1C] = 0x82;
    g_Menu->pCardData->saveTitle[0x1D] = n % 10 + 0x4F;
    g_Menu->pCardData->saveTitle[0x1E] = 0x81;
    g_Menu->pCardData->saveTitle[0x1F] = 0x40;
    g_Menu->pCardData->saveTitle[0x20] = 0;
    g_Menu->pCardData->saveTitle[0x21] = 0;
    strcat(g_Menu->pCardData->saveTitle, g_Menu->pCardData->saveTitleSuffix);
}
// Waits up to MENU_CARD_CHANGE_WAIT_FRAMES frames for the two card status bytes to
// change, rendering a frame each pass, and returns the confirm/back result.
u_char MenuWaitWindowInputOrCardChange(u_char waitForChoice) {
    u_char cardStatus[2];
    u_char result;
    u_char looping;
    u8 frames;

    cardStatus[0] = g_Menu->pCardData->cardStatus[0];
    cardStatus[1] = g_Menu->pCardData->cardStatus[1];
    looping = 1;
    if (g_MenuCardChangeDetectionEnabled != 0) {
        g_Menu->pCardData->cardPollMode = MENU_CARD_POLL_ENUMERATE;
    }
    g_MenuWindowTextBackPressed = 0;
    result = 0;
    frames = MENU_CARD_CHANGE_WAIT_FRAMES;
    while (1) {
        if (waitForChoice == 0) {
            g_Menu->pCursors->shouldRender[2] = 0;
            g_Menu->pCursors->shouldRender[3] = 0;
            if (g_Menu->input != MENU_INPUT_IDLE) {
                break;
            }
            frames -= 1;
            if (frames == 0) {
                break;
            }
        }
        MenuRenderFrame();
        if (waitForChoice != 0 && g_MenuCardChangeDetectionEnabled != 0) {
            if (cardStatus[0] != g_Menu->pCardData->cardStatus[0]) {
                g_Menu->pCardData->cardEnumerated[0] = 0;
                g_Menu->input = MENU_INPUT_BACK;
                g_MenuCardSaveListStale = 1;
            }
            if (cardStatus[1] != g_Menu->pCardData->cardStatus[1]) {
                g_Menu->pCardData->cardEnumerated[1] = 0;
                g_Menu->input = MENU_INPUT_BACK;
                g_MenuCardSaveListStale = 1;
            }
        }
        switch (g_Menu->input) {
        case MENU_INPUT_CONFIRM:
            looping = 0;
            break;
        case MENU_INPUT_BACK:
            result = 0;
            // Load-bearing order: with looping assigned last, gcc merges this arm's
            // tail into MENU_INPUT_CONFIRM's and the function comes out 4 bytes short.
            looping = 0;
            g_MenuWindowTextBackPressed = 1;
            break;
        case MENU_INPUT_LEFT:
            g_Menu->pCursors->shouldRender[2] = 1;
            g_Menu->pCursors->shouldRender[3] = 0;
            result = 1;
            break;
        case MENU_INPUT_RIGHT:
            g_Menu->pCursors->shouldRender[2] = 0;
            g_Menu->pCursors->shouldRender[3] = 1;
            result = 0;
            break;
        }
        if (!looping) {
            break;
        }
    }
    g_Menu->pCursors->shouldRender[2] = 0;
    g_Menu->pCursors->shouldRender[3] = 0;
    g_Menu->pCardData->cardPollMode = MENU_CARD_POLL_OFF;
    return result;
}
u_char MenuConfirmationWindow(u_char textId, u_char secondTextId, u_char waitForChoice) {
    u_char result;

    MenuCreateWindow2Strings(textId);
    g_Menu->pCursors->shouldRender[3] = 1;
    result = MenuWaitWindowInputOrCardChange(waitForChoice);
    MenuFreeWindow2Strings();
    if (secondTextId != MENU_WINDOW_TEXT_NONE && result != 0) {
        MenuCreateWindow2Strings(secondTextId);
        g_Menu->pCursors->shouldRender[3] = 1;
        result = MenuWaitWindowInputOrCardChange(waitForChoice);
        MenuFreeWindow2Strings();
    }
    return result;
}

void MenuResetSlotSelection(void) {
    g_Menu->pCardData->previousSelectedSlot = MENU_SLOT_NONE;
    g_Menu->pCardData->selectedSlot = 0;
    if (g_Menu->pCardData->cardStatus[0] == 0 && g_Menu->pCardData->cardStatus[1] != 0) {
        g_Menu->pCardData->selectedSlot = MENU_CARD_SLOT_COUNT;
    }
}


// Case 0 frees the bar, 1 builds it and starts it filling, 2 shows it full.
void MenuSetCardProgressBarState(u_char mode) {
    switch (mode) {
    case MENU_DATA_FREE:
        if (g_Menu->pManager->cardProgressBarState != MENU_CARD_PROGRESS_OFF) {
            g_Menu->pManager->cardProgressBarState = MENU_CARD_PROGRESS_OFF;
            MenuRenderFrame();
            HeapFree(g_Menu->pCardProgressBar);
        }
        break;
    case MENU_DATA_INITIALIZE:
        g_Menu->pCardProgressBar = HeapAlloc(sizeof(MenuCardProgressBar), 0);
        bzero(g_Menu->pCardProgressBar, sizeof(MenuCardProgressBar));
        SetPolyF4(&g_Menu->pCardProgressBar->quads[g_Menu->renderContext]);
        setRGB0(&g_Menu->pCardProgressBar->quads[g_Menu->renderContext], 0xA0, 0xA0, 0);
        MenuResourceBuildScaledPolys(g_Menu->resources, 0x160, g_Menu->pCardProgressBar->captionGlyphs[0],
                      g_Menu->renderContext, 0xA0, 0x64, 0x1000);
        MenuResourceBuildScaledPolys(g_Menu->resources, 0x161, g_Menu->pCardProgressBar->blinkingGlyphs[0],
                      g_Menu->renderContext, 0xA0, 0x64, 0x1000);
        g_Menu->pCardProgressBar->renderContext = *(u_char*)&g_Menu->renderContext;
        g_Menu->pManager->cardProgressBarState = MENU_CARD_PROGRESS_FILLING;
        g_Menu->pCardProgressBar->fillStep = 8;
        SoundPlaySoundEffectOnFreePair((g_Menu->pSoundFile->sedId << 16) | 0xE0);
        SoundPlaySoundEffectOnFreePair((g_Menu->pSoundFile->sedId << 16) | 0xE1);
        SoundPlaySoundEffectOnFreePair((g_Menu->pSoundFile->sedId << 16) | 0x8F);
        break;
    case 2: // panel built, stop its scroll
        if (g_Menu->pManager->cardProgressBarState == MENU_CARD_PROGRESS_OFF) {
            break;
        }
        g_Menu->pCardProgressBar->fillWidth = 0x100;
        (g_Menu->pCardProgressBar->renderContext + g_Menu->pCardProgressBar->quads)->r0 = 0;
        (g_Menu->pCardProgressBar->renderContext + g_Menu->pCardProgressBar->quads)->g0 = 0xA0;
        (g_Menu->pCardProgressBar->renderContext + g_Menu->pCardProgressBar->quads)->b0 = 0;
        g_Menu->pManager->cardProgressBarState = MENU_CARD_PROGRESS_FULL;
        break;
    }
}

// Turns the 31 names in g_GameState.strings back from u16 glyph codes into text, up to the
// first zero code of each.
void MenuDecodeGameStateStrings(void) {
    u8 inBuf[0x14];
    u8 outBuf[0x14];
    u8* pSrc;
    u8* pDest;
    s32 i;
    s32 j;

    for (i = 0; i < 0x1F; i++) {
        pSrc = (u8*)&g_GameState.strings[i];
        for (j = 0; j < 0x14; j += 2) {
            inBuf[j] = pSrc[j];
            inBuf[j + 1] = ((u8*)&g_GameState.strings[i])[j + 1];
            if (pSrc[j] == 0 && ((u8*)&g_GameState.strings[i])[j + 1] == 0) {
                break;
            }
        }
        SystemDecodeGlyphCodesN((u16*)inBuf, outBuf, j / 2);
        pDest = (u8*)&g_GameState.strings[i];
        for (j = 0; j < 0x14; j++) {
            pDest[j] = outBuf[j];
        }
    }
}

void MenuApplySaveSlot(MenuSaveSlot* pSlot) {
    int i;

    MenuSaveSlotReadGameState(pSlot, g_Menu->pDressingRoom);
    g_PlayTimeVBlanks = pSlot->playTimeVBlanks;
    for (i = 0; i < 0x10; i++) {
        g_BattleWordTable[i] = g_GameState.battleWordTable[i];
    }
    MenuDecodeGameStateStrings();
}

u_char MenuLoadGameFromCard(void) {
    char path[0x40];
    s32 ready;
    u_char result;
    s32 repeat;
    s32 slot;
    s32 fd;
    s32 noFd;
    s32 fileFd;
    u_char retry;
    u_char card;
    u8* pBuffer;
    u8* pData;
    s32 offset;
    u_char sum;
    s32 count;

    result = 1;
    ready = 1;
    repeat = 1;
    MenuResetSlotSelection();
    while (repeat) {
        if (MenuReadCardSaves() & 0xFF) {
            break;
        }
        if (ready) {
            if (g_Menu->pManager->window2StringsActive) {
                MenuFreeWindow2Strings();
            }
            ready = 0;
            g_Menu->pCursors->shouldRender[0] = 1;
        }
        if (!MenuIsSlotUsable(MENU_SLOT_FILTER_GAME_SAVE)) {
            slot = MenuFindFirstValidSlot(MENU_SLOT_FILTER_GAME_SAVE);
            g_Menu->pCardData->selectedSlot = slot;
            if (slot == MENU_SLOT_NONE) {
                g_Menu->pManager->shouldRenderCursors = 0;
                g_Menu->pManager->savePreviewBuilt = 0;
                g_Menu->cardSlotState = 1;
                g_Menu->pManager->savePreviewBuilt = 0;
                MenuConfirmationWindow(0x62, MENU_WINDOW_TEXT_NONE, 0);
                result = 0;
                break;
            }
        }
        g_Menu->pManager->shouldRenderCursors = 1;
        switch (MenuHandleCardSlotInput(MENU_SLOT_FILTER_GAME_SAVE)) {
        case MENU_SLOT_INPUT_CONFIRM:
            g_Menu->pCursors->shouldUpdatePosition[0] = 0;
            g_Menu->pCardData->cardPollMode = MENU_CARD_POLL_OFF;
            card = 0;
            if (g_Menu->pCardData->selectedSlot < MENU_CARD_SLOT_COUNT) {
                memcpy(path, &g_MenuCardPathPrefix0, MENU_CARD_PATH_PREFIX_LENGTH);
            } else {
                memcpy(path, &g_MenuCardPathPrefix1, MENU_CARD_PATH_PREFIX_LENGTH);
                card = 1;
            }
            strcat(path, g_Menu->pCardData->records[g_Menu->pCardData->slotRecordIndexes[g_MenuCardSlotOrder[g_Menu->pCardData->selectedSlot]]].ids);
            if (MenuConfirmationWindow(0x65, MENU_WINDOW_TEXT_NONE, 1) == 0) {
                g_Menu->pCardData->previousSelectedSlot = MENU_SLOT_NONE;
            } else {
                MenuCreateWindow2Strings(0x3B);
                retry = 5;
                g_Menu->soundEffectsEnabled = 0;
                noFd = -1;
                do {
                    fd = open(path, FREAD);
                    if (fd == noFd) {
                        fd = 0;
                        MenuWaitCardOperationFrames(card);
                    }
                } while (fd == 0 && --retry != 0);
                fileFd = fd;
                if (fd != 0) {
                    g_Menu->pManager->shouldRenderCursors = 0;
                    pBuffer = HeapAlloc(0x2100, 1);
                    offset = 0;
                    pData = pBuffer;
                    g_Menu->pManager->savePreviewBuilt = 0;
                    MenuSetCardProgressBarState(1);
                    while (1) {
                        MenuRenderFrame();
                        retry = 5;
                        do {
                            if (read(fd, pData, MENU_CARD_SAVE_BLOCK_SIZE) != MENU_CARD_SAVE_BLOCK_SIZE) {
                                fd = 0;
                                MenuWaitCardOperationFrames(card);
                            }
                        } while (fd == 0 && --retry != 0);
                        if (fd == 0) {
                            close(fileFd);
                            break;
                        }
                        offset += MENU_CARD_SAVE_BLOCK_SIZE;
                        pData += MENU_CARD_SAVE_BLOCK_SIZE;
                        if (offset >= (g_Menu->pCardData->saveBlockCount << 13)) {
                            close(fd);
                            // The file's second 0x100 block starts the save; its last byte is the checksum.
                            pData = pBuffer + MENU_CARD_SAVE_BLOCK_SIZE;
                            sum = 0;
                            for (count = 0; count < MENU_CARD_SAVE_DATA_SIZE - 1; count++) {
                                sum += *pData++;
                            }
                            if (sum == *pData) {
                                pData = pBuffer + MENU_CARD_SAVE_BLOCK_SIZE;
                                MenuLoadResourceSet(MENU_RESOURCE_SET_GEAR_PARTS);
                                MenuApplySaveSlot((MenuSaveSlot*)pData);
                                MenuLoadResourceSet(MENU_RESOURCE_SET_GEAR_PARTS + MENU_PANEL_FREE_OFFSET);
                            } else {
                                fd = 0;
                            }
                            break;
                        }
                    }
                    HeapFree(pBuffer);
                }
                MenuSetCardProgressBarState(2);
                MenuFreeWindow2Strings();
                if (fd != 0) {
                    repeat = 0;
                    g_Menu->soundEffectsEnabled = 1;
                    MenuPlaySoundEffect(MENU_SOUND_CARD_DONE);
                    g_Menu->soundEffectsEnabled = 0;
                    MenuConfirmationWindow(0x5C, MENU_WINDOW_TEXT_NONE, 0);
                } else {
                    MenuConfirmationWindow(0x3E, MENU_WINDOW_TEXT_NONE, 0);
                    g_Menu->pCardData->cardPollMode = MENU_CARD_POLL_ENUMERATE;
                }
                MenuSetCardProgressBarState(0);
                g_Menu->pCardData->cardEnumerated[0] = 0;
                g_Menu->pCardData->cardEnumerated[1] = 0;
                g_Menu->pCardData->previousCardSlotCounts[0] = MENU_SLOT_NONE;
                g_Menu->pCardData->previousCardSlotCounts[1] = MENU_SLOT_NONE;
            }
            g_Menu->pCursors->shouldUpdatePosition[0] = 1;
            break;
        case MENU_SLOT_INPUT_BACK:
            repeat = 0;
            result = 0;
            g_Menu->soundEffectsEnabled = 1;
            break;
        }
    }
    g_Menu->pCardData->cardPollMode = MENU_CARD_POLL_DETECT;
    g_Menu->cardOperation = MENU_CARD_OPERATION_IDLE;
    return result;
}

u_char MenuWaitForCardStatusChange(u_char card) {
    MenuCardData* pMenu;
    u8 prev[2];
    u_char changed;
    u_char result;

    prev[0] = g_Menu->pCardData->cardStatus[0];
    prev[1] = g_Menu->pCardData->cardStatus[1];
    MenuCreateWindow2Strings(card * 3 + 0x29);
    g_Menu->input = MENU_INPUT_IDLE;
    g_Menu->pCardData->cardPollMode = MENU_CARD_POLL_ENUMERATE;
    result = 0;
    changed = 0;
    while (g_Menu->input == MENU_INPUT_IDLE) {
        MenuRenderFrame();
        pMenu = g_Menu->pCardData;
        if (prev[0] != pMenu->cardStatus[0] || prev[1] != pMenu->cardStatus[1]) {
            changed = 1;
            break;
        }
    }
    MenuFreeWindow2Strings();
    if (changed == 0) {
        result = MenuConfirmationWindow(0x2F, MENU_WINDOW_TEXT_NONE, 1);
    }
    return result;
}
u_char MenuFindFreeChunkIndex(u_char card, u_char chunkIndex) {
    u_char found;
    int i;

    found = 0;
    if (chunkIndex == MENU_CHUNK_INDEX_NONE) {
        for (i = 0; i < MENU_CARD_SLOT_COUNT; i++) {
            if (g_MenuCardChunkInUse[card][i] == 0) {
                found = i;
                break;
            }
        }
        return found;
    }
    return chunkIndex;
}


// Fills the save-slot header from the party and writes the game state out. The name
// strings are reached through a base pointer indexed per iteration: that makes the
// walker a loop-reduced giv, initialised where retail has it.
void MenuBuildSaveData(MenuSaveSlot* pSlot, s32 unused, u8 index) {
    u8 inBuf[sizeof(StringEntry)];
    u8 outBuf[sizeof(StringEntry)];
    u8* pText;
    StringEntry* pStrings;
    s32 i;
    s32 j;
    s32 n;
    s32 discNumber;

    for (n = 0; n < 0x10; n++) {
        g_GameState.battleWordTable[n] = g_BattleWordTable[n];
    }
    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (g_Menu->pManager->currentCharacterIDs[i] != CHARACTER_ID_NONE) {
            pSlot->characterIds[i] = g_Menu->pManager->currentCharacterIDs[i];
            pSlot->hp[i] = g_GameState.characters[g_Menu->pManager->currentCharacterIDs[i]].hp;
            pSlot->maxHp[i] = g_GameState.characters[g_Menu->pManager->currentCharacterIDs[i]].maxHp;
            pSlot->mp[i] = g_GameState.characters[g_Menu->pManager->currentCharacterIDs[i]].mp;
            pSlot->maxMp[i] = g_GameState.characters[g_Menu->pManager->currentCharacterIDs[i]].maxMp;
            pSlot->level[i] = g_GameState.characters[g_Menu->pManager->currentCharacterIDs[i]].level;
            pSlot->etherLevel[i] = g_GameState.characters[g_Menu->pManager->currentCharacterIDs[i]].etherLevel;
        } else {
            pSlot->characterIds[i] = CHARACTER_ID_NONE;
        }
    }
    pSlot->playTimeVBlanks = g_PlayTimeVBlanks;
    pSlot->unk1F = 0;
    pSlot->index = index;
    pStrings = g_GameState.strings;
    for (i = 0; i < (s32)ARRAY_COUNT(g_GameState.strings); i++) {
        pText = (u8*)&pStrings[i];
        for (j = 0; j < (s32)sizeof(StringEntry); j++) {
            inBuf[j] = pText[j];
            outBuf[j] = 0;
        }
        SystemEncodeGlyphCodes(inBuf, (u16*)outBuf);
        for (j = 0; j < (s32)sizeof(StringEntry); j++) {
            pText[j] = outBuf[j];
        }
    }
    if (g_MenuSaveSlotForceDiscOne == 0) {
        discNumber = ArchiveGetDiscNumber() - 1;
    } else {
        discNumber = 1;
    }
    g_GameState.fieldScriptMemory[GAME_SCRIPT_VAR_DISC_NUMBER] = discNumber;
    MenuSaveSlotWriteGameState(pSlot);
    MenuDecodeGameStateStrings();
}

// The card submenu's save routine: writes the game under a temp name, then renames
// it over the slot's file. The reopen and rename retry loops must not erase inside
// the loop: a second use of &path there gets it hoisted into a register.
u_char MenuSaveGameToCard(u_char saveOnceArg) {
    char newPath[0x40];
    char path[0x40];
    MenuCardPrefix prefix;
    char chunkDigit[0x10];
    u_char saveOnce;
    s32 repeat;
    s32 fileFd;
    u_char ready;
    u_char result;
    u_char chunkIndex;
    u_char freeChunk;
    u_char card;
    u_char ok;
    u_char retry;
    u_char textId;
    s32 slot;
    s32 recordIndex;
    s32 fd;
    u8* pBuffer;
    u8* pData;
    u8* pSum;
    s32 offset;
    u_char sum;
    s32 count;

    saveOnce = saveOnceArg;
    chunkIndex = MENU_CHUNK_INDEX_NONE;
    ready = 1;
    repeat = 1;
    result = 0;
    MenuResetSlotSelection();
    while (repeat) {
        if (MenuReadCardSaves() & 0xFF) {
            result = 1;
            break;
        }
        if (ready) {
            if (g_Menu->pManager->window2StringsActive) {
                MenuFreeWindow2Strings();
            }
            ready = 0;
            g_Menu->pCursors->shouldRender[0] = 1;
        }
        if (!MenuIsSlotUsable(MENU_SLOT_FILTER_CARD)) {
            slot = MenuFindFirstValidSlot(MENU_SLOT_FILTER_CARD);
            g_Menu->pCardData->selectedSlot = slot;
            if (slot == MENU_SLOT_NONE) {
                MenuConfirmationWindow(0xAC, MENU_WINDOW_TEXT_NONE, 0);
                break;
            }
        }
        g_Menu->pManager->shouldRenderCursors = 1;
        switch (MenuHandleCardSlotInput(MENU_SLOT_FILTER_CARD)) {
        case MENU_SLOT_INPUT_CONFIRM:
            g_Menu->pCursors->shouldUpdatePosition[0] = 0;
            g_Menu->pCardData->cardPollMode = MENU_CARD_POLL_OFF;
            ok = 1;
            if (g_Menu->pCardData->selectedSlot < MENU_CARD_SLOT_COUNT) {
                memcpy(&prefix, &g_MenuCardPathPrefix0, MENU_CARD_PATH_PREFIX_LENGTH);
                card = 0;
            } else {
                memcpy(&prefix, &g_MenuCardPathPrefix1, MENU_CARD_PATH_PREFIX_LENGTH);
                card = 1;
            }
            if (g_Menu->pCardData->cardErrorCodes[card] == MENU_CARD_ERROR_UNFORMATTED) {
                if (MenuWaitForCardStatusChange(card) == 0) {
                    g_Menu->pCursors->shouldUpdatePosition[0] = 1;
                    break;
                }
                MenuCreateWindow2Strings(0x26);
                if (format((char*)&prefix) != 0) {
                    MenuFreeWindow2Strings();
                    MenuConfirmationWindow(0x5C, MENU_WINDOW_TEXT_NONE, 0);
                } else {
                    ok = 0;
                    MenuFreeWindow2Strings();
                    repeat = 0;
                }
            }
            if (ok) {
                recordIndex = g_MenuCardSlotOrder[g_Menu->pCardData->selectedSlot];
                if (g_Menu->pCardData->slotRecordIndexes[recordIndex] != MENU_SLOT_NONE) {
                    if (g_Menu->pCardData->slotHasGameSave[recordIndex] != 0) {
                        if (MenuConfirmationWindow(0x38, MENU_WINDOW_TEXT_NONE, 1)) {
                            strcpy(path, (char*)&prefix);
                            strcat(path, (char*)g_Menu->pCardData->records[g_Menu->pCardData->slotRecordIndexes[g_MenuCardSlotOrder[g_Menu->pCardData->selectedSlot]]].ids);
                            erase(path);
                            chunkIndex = (g_Menu->pCardData->chunks + g_Menu->pCardData->slotRecordIndexes[g_MenuCardSlotOrder[g_Menu->pCardData->selectedSlot]])->body.save.index;
                        } else {
                            ok = 0;
                            g_Menu->pCardData->previousSelectedSlot = MENU_SLOT_NONE;
                        }
                    } else {
                        MenuConfirmationWindow(0xC4, MENU_WINDOW_TEXT_NONE, 0);
                        g_Menu->pCursors->shouldUpdatePosition[0] = 1;
                        break;
                    }
                } else if (MenuConfirmationWindow(0x5F, MENU_WINDOW_TEXT_NONE, 1) == 0) {
                    ok = 0;
                    g_Menu->pCardData->previousSelectedSlot = MENU_SLOT_NONE;
                }
            }
            if (ok == 0) {
                goto updateCursor;
            }
            g_Menu->pManager->shouldRenderCursors = 0;
            g_Menu->pManager->savePreviewBuilt = 0;
            g_Menu->pCardData->previousSelectedSlot = MENU_SLOT_NONE;
            g_Menu->pCardData->previousCardSlotCounts[0] = MENU_SLOT_NONE;
            g_Menu->pCardData->previousCardSlotCounts[1] = MENU_SLOT_NONE;
            freeChunk = MenuFindFreeChunkIndex(card, chunkIndex);
            chunkDigit[0] = freeChunk + 0x30;
            chunkDigit[1] = 0;
            strcpy(newPath, (char*)&prefix);
            strcpy(path, (char*)&prefix);
            retry = 3;
            strcat(newPath, (char*)g_Menu->pCardData->gameSerialCode);
            strcat(newPath, chunkDigit);
            strcat(path, (char*)g_MenuCardTempFileName);
            MenuCreateWindow2Strings(0x32);
            g_Menu->soundEffectsEnabled = 0;
            erase(path);
            while (1) {
                fd = open(path, (g_Menu->pCardData->saveBlockCount << 16) | FCREAT);
                if (fd == -1) {
                    fd = 0;
                    MenuWaitCardOperationFrames(card);
                } else {
                    fileFd = fd;
                }
                if (fd != 0) {
                    break;
                }
                retry--;
                if (retry == 0) {
                    break;
                }
            }
            close(fileFd);
            if (fd == 0) {
                goto freeWindow;
            }
            retry = 3;
            while (1) {
                fd = open(path, FWRITE);
                if (fd == -1) {
                    fd = 0;
                    MenuWaitCardOperationFrames(card);
                }
                if (fd != 0) {
                    break;
                }
                retry--;
                if (retry == 0) {
                    break;
                }
            }
            if (fd == 0) {
                erase(path);
            }
            MenuRenderFrame();
            if (fd == 0) {
                goto freeWindow;
            }
            MenuBuildSaveTitleSlotNumber(freeChunk);
            retry = 3;
            while (1) {
                if (write(fd, g_Menu->pCardData->saveFileMagic, MENU_CARD_SAVE_BLOCK_SIZE) == -1) {
                    fd = 0;
                    MenuWaitCardOperationFrames(card);
                }
                if (fd != 0) {
                    break;
                }
                retry--;
                if (retry == 0) {
                    break;
                }
            }
            if (fd == 0) {
                close(fd);
                erase(path);
                goto freeWindow;
            copyFailed:
                close(fileFd);
                strcpy(path, (char*)&prefix);
                strcat(path, (char*)g_MenuCardTempFileName);
                erase(path);
                goto freeBuffer;
            }
            offset = MENU_CARD_SAVE_BLOCK_SIZE;
            pBuffer = HeapAlloc(MENU_CARD_SAVE_DATA_SIZE, 1);
            bzero(pBuffer, MENU_CARD_SAVE_DATA_SIZE);
            pData = pBuffer;
            MenuBuildSaveData((MenuSaveSlot*)pBuffer, card, freeChunk);
            pSum = pBuffer;
            sum = 0;
            count = MENU_CARD_SAVE_DATA_SIZE - 2;
            do {
                sum += *pSum++;
            } while (--count >= 0);
            *pSum = sum;
            MenuSetCardProgressBarState(1);
            do {
                MenuRenderFrame();
                retry = 3;
                while (1) {
                    if (write(fd, pData, MENU_CARD_SAVE_BLOCK_SIZE) != MENU_CARD_SAVE_BLOCK_SIZE) {
                        fd = 0;
                        MenuWaitCardOperationFrames(card);
                    }
                    if (fd != 0) {
                        break;
                    }
                    retry--;
                    if (retry == 0) {
                        goto copyFailed;
                    }
                }
                offset += MENU_CARD_SAVE_BLOCK_SIZE;
                pData += MENU_CARD_SAVE_BLOCK_SIZE;
            } while (offset < (g_Menu->pCardData->saveBlockCount << 13));
            close(fd);
            strcpy(path, (char*)&prefix);
            strcat(path, (char*)g_MenuCardTempFileName);
            retry = 3;
            while (1) {
                if (rename(path, newPath) == 0) {
                    fd = 0;
                    MenuWaitCardOperationFrames(card);
                }
                if (fd != 0) {
                    break;
                }
                retry--;
                if (retry == 0) {
                    break;
                }
            }
            if (fd == 0) {
                erase(path);
            }
        freeBuffer:
            HeapFree(pBuffer);
        freeWindow:
            MenuFreeWindow2Strings();
            MenuSetCardProgressBarState(2);
            if (fd != 0) {
                g_Menu->soundEffectsEnabled = 1;
                MenuPlaySoundEffect(MENU_SOUND_CARD_DONE);
                g_Menu->soundEffectsEnabled = 0;
                MenuConfirmationWindow(0x5C, MENU_WINDOW_TEXT_NONE, 0);
            } else {
                MenuConfirmationWindow(0x35, MENU_WINDOW_TEXT_NONE, 0);
            }
            MenuSetCardProgressBarState(0);
            g_Menu->pCardData->cardPollMode = MENU_CARD_POLL_ENUMERATE;
            while (g_Menu->cardCheckTimer != 1) {
                MenuRenderFrame();
            }
            g_Menu->pCardData->cardEnumerated[0] = 0;
            g_Menu->pCardData->cardEnumerated[1] = 0;
        updateCursor:
            g_Menu->pCursors->shouldUpdatePosition[0] = 1;
            g_Menu->soundEffectsEnabled = 1;
            if (saveOnce != 0) {
                break;
            }
        case MENU_SLOT_INPUT_BACK:
            repeat = 0;
            break;
        }
    }
    g_Menu->pCardData->cardPollMode = MENU_CARD_POLL_DETECT;
    g_Menu->cardOperation = MENU_CARD_OPERATION_IDLE;
    return result;
}

// The card submenu's save-copy routine: copies the selected slot's file to the
// other card a 0x200 block at a time under g_MenuCardTempFileName's temp name, then renames it.
// The DESTINATION card is otherCard = (selected card == 0); fd doubles as the
// success flag. ownCard is a two-word array because retail stores it with `sw` and
// reads it with `lbu`. The `copyFailed` block sits after the reopen loop because
// that is where retail lays it out.
u_char MenuCopyCardSaveFile(void) {
    char otherPath[0x40];
    MenuCardPrefix otherPrefix;
    char ownPath[0x40];
    char tempPath[0x40];
    MenuCardPrefix ownPrefix;
    u8 block[MENU_CARD_COPY_BLOCK_SIZE];
    u8 headerBlock[MENU_CARD_COPY_BLOCK_SIZE];
    s32 ownCard[2];
    s32 otherCard;
    u_char ready;
    u_char result;
    u_char chunkMissing;
    u_char ok;
    u_char retry;
    u_char textId;
    u_char createTextId;
    u_char dupTextId;
    s32 repeat;
    s32 recordIndex;
    s32 slot;
    s32 fd;
    s32 fileFd;
    s32 destFd;
    s32 offset;
    s32 i;
    char *pTempName;
    s32 record;

    chunkMissing = 0;
    ready = 1;
    repeat = 1;
    result = 0;
    MenuResetSlotSelection();
    pTempName = tempPath;
    while (repeat) {
        if (MenuReadCardSaves() & 0xFF) {
            result = 1;
            break;
        }
        if (ready) {
            if (g_Menu->pManager->window2StringsActive) {
                MenuFreeWindow2Strings();
            }
            ready = 0;
            g_Menu->pCursors->shouldRender[0] = 1;
        }
        if (!MenuIsSlotUsable(MENU_SLOT_FILTER_OCCUPIED)) {
            slot = MenuFindFirstValidSlot(MENU_SLOT_FILTER_OCCUPIED);
            g_Menu->pCardData->selectedSlot = slot;
            if (slot == MENU_SLOT_NONE) {
                g_Menu->pCursors->shouldRender[0] = 0;
                g_Menu->pManager->savePreviewBuilt = 0;
                MenuConfirmationWindow(0x62, MENU_WINDOW_TEXT_NONE, 0);
                break;
            }
        }
        g_Menu->pManager->shouldRenderCursors = 1;
        switch (MenuHandleCardSlotInput(MENU_SLOT_FILTER_OCCUPIED)) {
        case MENU_SLOT_INPUT_CONFIRM:
            g_Menu->pCursors->shouldUpdatePosition[0] = 0;
            g_Menu->pCardData->cardPollMode = MENU_CARD_POLL_OFF;
            otherCard = (g_Menu->pCardData->selectedSlot / MENU_CARD_SLOT_COUNT) == 0;
            ok = 1;
            if (otherCard == 0) {
                textId = 0x47;
                createTextId = 0x4A;
                dupTextId = 0x4D;
            } else {
                textId = 0xBB;
                createTextId = 0xBE;
                dupTextId = 0xC1;
            }
            if (MenuConfirmationWindow(textId, MENU_WINDOW_TEXT_NONE, 1) == 0) {
                ok = 0;
                g_Menu->pCardData->previousSelectedSlot = MENU_SLOT_NONE;
            }
            if (ok) {
                if (g_Menu->pCardData->cardStatus[otherCard] == 0) {
                    MenuCreateWindow2Strings(createTextId);
                    if (g_Menu->pCardData->cardStatus[otherCard] == 0) {
                        for (i = 0xB3; i != 0; i--) {
                            VSync(0);
                        }
                        ok = 0;
                        repeat = 0;
                    }
                    MenuFreeWindow2Strings();
                }
                if (ok) {
                    if (g_MenuCardSlotTotals[otherCard] >= MENU_CARD_SLOT_COUNT) {
                        g_MenuCardSlotTotals[otherCard] = 0;
                        g_Menu->pManager->shouldRenderCursors = 0;
                        MenuConfirmationWindow(0xAC, MENU_WINDOW_TEXT_NONE, 0);
                        ok = 0;
                        repeat = 0;
                    }
                }
            }
            if (ok) {
                otherCard = (g_Menu->pCardData->selectedSlot / MENU_CARD_SLOT_COUNT) == 0;
                if (otherCard != 0) {
                    memcpy(&ownPrefix, &g_MenuCardPathPrefix0, MENU_CARD_PATH_PREFIX_LENGTH);
                    memcpy(&otherPrefix, &g_MenuCardPathPrefix1, MENU_CARD_PATH_PREFIX_LENGTH);
                    ownCard[0] = 0;
                } else {
                    memcpy(&ownPrefix, &g_MenuCardPathPrefix1, MENU_CARD_PATH_PREFIX_LENGTH);
                    memcpy(&otherPrefix, &g_MenuCardPathPrefix0, MENU_CARD_PATH_PREFIX_LENGTH);
                    ownCard[0] = 1;
                }
                if (g_Menu->pCardData->cardErrorCodes[otherCard] == MENU_CARD_ERROR_UNFORMATTED) {
                    if (MenuWaitForCardStatusChange(otherCard) != 0) {
                        MenuCreateWindow2Strings(0x26);
                        if (format((char*)&otherPrefix) != 0) {
                            MenuFreeWindow2Strings();
                            MenuConfirmationWindow(0x5C, MENU_WINDOW_TEXT_NONE, 0);
                        } else {
                            MenuFreeWindow2Strings();
                            ok = 0;
                        }
                    } else {
                        g_Menu->pCursors->shouldUpdatePosition[0] = 1;
                        break;
                    }
                }
                if (ok) {
                    for (i = 0; i < g_Menu->pCardData->cardSlotCounts[otherCard]; i++) {
                            if (strcmp(g_Menu->pCardData->records[g_Menu->pCardData->slotRecordIndexes[g_MenuCardSlotOrder[g_Menu->pCardData->selectedSlot]]].ids,
                                    g_Menu->pCardData->records[otherCard * MENU_CARD_RECORD_COUNT + i].ids) == 0) {
                                i = MENU_SLOT_NONE;
                                break;
                            }
                    }
                    if (i == MENU_SLOT_NONE) {
                        MenuConfirmationWindow(dupTextId, MENU_WINDOW_TEXT_NONE, 0);
                        ok = 0;
                    }
                }
                if (ok) {
                    MenuCreateWindow2Strings(0x41);
                    g_Menu->soundEffectsEnabled = 0;
                    g_Menu->pManager->shouldRenderCursors = 0;
                    g_Menu->pManager->savePreviewBuilt = 0;
                    g_Menu->pCardData->previousSelectedSlot = MENU_SLOT_NONE;
                    g_Menu->pCardData->previousCardSlotCounts[0] = MENU_SLOT_NONE;
                    g_Menu->pCardData->previousCardSlotCounts[1] = MENU_SLOT_NONE;
                    strcpy(ownPath, (char*)&ownPrefix);
                    strcpy(otherPath, (char*)&otherPrefix);
                    strcpy(pTempName, (char*)&otherPrefix);
                    recordIndex = g_MenuCardSlotOrder[g_Menu->pCardData->selectedSlot];
                    recordIndex = g_Menu->pCardData->slotRecordIndexes[recordIndex];
                    strcat(ownPath, g_Menu->pCardData->records[recordIndex].ids);
                    retry = 3;
                    recordIndex = g_MenuCardSlotOrder[g_Menu->pCardData->selectedSlot];
                    recordIndex = g_Menu->pCardData->slotRecordIndexes[recordIndex];
                    strcat(otherPath, g_Menu->pCardData->records[recordIndex].ids);
                    strcat(pTempName, g_MenuCardTempFileName);
                    while (1) {
                        fd = open(ownPath, FREAD);
                        if (fd == -1) {
                            fd = 0;
                            MenuWaitCardOperationFrames(ownCard[0]);
                        }
                        if (fd != 0) {
                            break;
                        }
                        retry--;
                        if (retry == 0) {
                            break;
                        }
                    }
                    if (fd != 0) {
                        fileFd = fd;
                        retry = 3;
                        while (1) {
                            if (read(fd, headerBlock, MENU_CARD_COPY_BLOCK_SIZE) == -1) {
                                fd = 0;
                                MenuWaitCardOperationFrames(ownCard[0]);
                            }
                            if (fd != 0) {
                                break;
                            }
                            retry--;
                            if (retry == 0) {
                                close(fileFd);
                                goto copyDone;
                            }
                        }
                        erase(tempPath);
                        retry = 1;
                        while (1) {
                            destFd = open(tempPath, (headerBlock[3] << 16) | FCREAT);
                            if (destFd == -1) {
                                fd = 0;
                                chunkMissing = 1;
                            }
                            if (fd != 0) {
                                break;
                            }
                            retry--;
                            if (retry == 0) {
                                close(fileFd);
                                break;
                            }
                        }
                        close(destFd);
                        if (fd != 0) {
                            retry = 3;
                            while (1) {
                                destFd = open(tempPath, FWRITE);
                                if (destFd == -1) {
                                    fd = 0;
                                    MenuWaitCardOperationFrames(otherCard);
                                }
                                if (fd != 0) {
                                    break;
                                }
                                retry--;
                                if (retry == 0) {
                                    break;
                                }
                            }
                            if (fd == 0) {
                                close(fileFd);
                                erase(tempPath);
                                goto copyDone;
                            copyFailed:
                                close(fileFd);
                                close(destFd);
                                strcpy(pTempName, (char*)&otherPrefix);
                                strcat(pTempName, g_MenuCardTempFileName);
                                erase(pTempName);
                                goto copyDone;
                            }
                            retry = 3;
                            while (1) {
                                if (write(destFd, headerBlock, MENU_CARD_COPY_BLOCK_SIZE) == -1) {
                                    fd = 0;
                                    MenuWaitCardOperationFrames(otherCard);
                                }
                                if (fd != 0) {
                                    break;
                                }
                                retry--;
                                if (retry == 0) {
                                    close(fileFd);
                                    close(destFd);
                                    destFd = 0;
                                    erase(tempPath);
                                    break;
                                }
                            }
                            offset = MENU_CARD_COPY_BLOCK_SIZE;
                            i = 0;
                            MenuSetCardProgressBarState(1);
                            while (1) {
                                MenuRenderFrame();
                                if (!i) {
                                    retry = 3;
                                    while (1) {
                                        if (read(fd, block, MENU_CARD_COPY_BLOCK_SIZE) != MENU_CARD_COPY_BLOCK_SIZE) {
                                            fd = 0;
                                            MenuWaitCardOperationFrames(ownCard[0]);
                                        }
                                        if (fd != 0) {
                                            break;
                                        }
                                        retry--;
                                        if (retry == 0) {
                                            break;
                                        }
                                    }
                                    if (fd == 0) {
                                        goto copyFailed;
                                    }
                                    i = 1;
                                } else {
                                    retry = 3;
                                    while (1) {
                                        if (write(destFd, block, MENU_CARD_COPY_BLOCK_SIZE) != MENU_CARD_COPY_BLOCK_SIZE) {
                                            fd = 0;
                                            MenuWaitCardOperationFrames(otherCard);
                                        }
                                        if (fd != 0) {
                                            break;
                                        }
                                        retry--;
                                        if (retry == 0) {
                                            break;
                                        }
                                    }
                                    if (fd == 0) {
                                        goto copyFailed;
                                    }
                                    i = 0;
                                    offset += MENU_CARD_COPY_BLOCK_SIZE;
                                    if (offset >= (headerBlock[3] << 13)) {
                                        break;
                                    }
                                }
                            }
                            close(destFd);
                            close(fd);
                            strcpy(pTempName, (char*)&otherPrefix);
                            strcat(pTempName, g_MenuCardTempFileName);
                            rename(pTempName, otherPath);
                        }
                    }
                }
            }
        copyDone:
            if (ok) {
                MenuSetCardProgressBarState(2);
                MenuFreeWindow2Strings();
                if (fd != 0) {
                    g_Menu->soundEffectsEnabled = 1;
                    MenuPlaySoundEffect(MENU_SOUND_CARD_DONE);
                    g_Menu->soundEffectsEnabled = 0;
                    MenuConfirmationWindow(0x5C, MENU_WINDOW_TEXT_NONE, 0);
                } else {
                    textId = 0xAC;
                    if (!chunkMissing) {
                        textId = 0x44;
                    }
                    MenuConfirmationWindow(textId, MENU_WINDOW_TEXT_NONE, 0);
                }
                MenuSetCardProgressBarState(0);
                g_Menu->pCardData->cardPollMode = MENU_CARD_POLL_ENUMERATE;
                while (g_Menu->cardCheckTimer != 1) {
                    MenuRenderFrame();
                }
                for (record = 0; record < MENU_CARD_RECORD_COUNT * MENU_CARD_COUNT; record++) {
                    g_Menu->pCardData->slotRecordIndexes[record] = MENU_SLOT_NONE;
                    g_Menu->pCardData->slotHasGameSave[record] = 0;
                    g_Menu->pCardData->records[record].hasIcon = 0;
                }
                g_Menu->pCardData->cardEnumerated[0] = 0;
                g_Menu->pCardData->cardEnumerated[1] = 0;
                g_MenuCardSaveListStale = 1;
            }
                    g_Menu->pCursors->shouldUpdatePosition[0] = 1;
            g_Menu->soundEffectsEnabled = 1;
        case MENU_SLOT_INPUT_BACK:
            repeat = 0;
            break;
        }
    }
    g_Menu->pCardData->cardPollMode = MENU_CARD_POLL_DETECT;
    g_Menu->cardOperation = MENU_CARD_OPERATION_IDLE;
    return result;
}

