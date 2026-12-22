#include "common.h"

#include "system/menu.h"
#include "psyq/libapi.h"

// The arrays pCardData indexes as card * MENU_CARD_RECORD_COUNT + record hold 16 records
// per card, so a flat record index divides by it to get the card it is on.
// MenuLoadWindow2Text's second text id when there is no second text to load.
// MenuFindFreeChunkIndex's index argument when the caller has none and wants a free one.
#define MENU_CHUNK_INDEX_NONE 0xFF
// The frame budget MenuWaitWindowInputOrCardChange spends waiting for a memory card status byte to change.
#define MENU_CARD_CHANGE_WAIT_FRAMES 180

extern u8 g_MenuCardChunkInUse[][0x10];
extern u8* g_MenuCardChunkData;
extern s32 g_MenuCardSlotLeftNeighbors[];
extern s32 g_MenuCardSlotUpperNeighbors[];
extern s32 g_MenuCardSlotLowerNeighbors[];
extern s32 g_MenuCardSlotRightNeighbors[];
extern u16 g_BattleWordTable[0x10];
extern u16 g_MenuBattleWordTableShadow[0x10];
extern int g_SpuChannelMask;
extern int MenuSaveSlotReadGameState(u32*, void*);
extern int MenuCreateWindow2Strings(u_char);
extern u_char MenuWaitWindowInputOrCardChange(u_char);
extern int MenuFreeWindow2Strings(void);
extern void MenuDecodeGameStateStrings(void);
extern int MenuEnumerateCardSaveFiles(u_char);
extern void MenuRenderFrame(void);
extern u_char MenuLoadWindow2Text(u_char, u_char, u_char);
extern void SystemDecodeGlyphCodesN(u16* pInput, u8* pOutput, int count);
extern s32 g_MenuCardSlotTotals[];
extern void MenuMoveSlotCursorRight(s32 filter, s32 slot);
extern void MenuMoveSlotCursorLeft(s32 filter, s32 slot);
extern void MenuMoveSlotCursorDown(s32 filter, s32 slot);
extern void MenuMoveSlotCursorUp(s32 filter, s32 slot);
extern void MenuUpdateCharacterWindow(s32 chunkIndex, u_char drawSlots);

// The memory card directory prefix a slot's filename is appended to: g_MenuCardPathPrefix0
// reads "bu00:", g_MenuCardPathPrefix1 "bu10:".
typedef struct {
    /* 0x0 */ u32 unk0;
    /* 0x4 */ s16 unk4;
} MenuCardPrefix; // Size: 0x6

extern MenuCardPrefix g_MenuCardPathPrefix0;
extern MenuCardPrefix g_MenuCardPathPrefix1;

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
        memcpy(&prefix, &g_MenuCardPathPrefix0, 6);
    } else {
        memcpy(&prefix, &g_MenuCardPathPrefix1, 6);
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
    case 1:
        if (g_Menu->pCardData->cardEnumerated[0] == 0) {
            if ((u_char)MenuEnumerateCardSaveFiles(0) != 0) {
                g_Menu->unk334 = 1;
            }
            g_Menu->pCardData->cardEnumerated[0] = 1;
        }
        if (g_Menu->pCardData->cardEnumerated[1] == 0) {
            if ((u_char)MenuEnumerateCardSaveFiles(1) != 0) {
                g_Menu->unk334 = 1;
            }
            g_Menu->pCardData->cardEnumerated[1] = 1;
        }
        break;
    case 2:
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

    fd = open(pPath, 3);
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

extern void MenuWaitCardOperationFrames(u_char index);
extern u32 g_MenuSaveTitleTemplate[];
extern u8 g_MenuCardSaveListStale;
extern u8 g_MenuCardChangeDetectionEnabled;
extern u8 g_MenuWindowTextBackPressed;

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
        memcpy(&prefix, &g_MenuCardPathPrefix0, 6);
    } else {
        memcpy(&prefix, &g_MenuCardPathPrefix1, 6);
    }
    strcpy(path, (char*)&prefix);
    strcat(path, g_Menu->pCardData->records[card * MENU_CARD_RECORD_COUNT + file].ids);
    while (1) {
        if (MenuReadFileChunk((u8*)path, g_Menu->pCardData->chunks[card * MENU_CARD_RECORD_COUNT + file].pad0) != -1) {
            break;
        }
        if (--retry == 0) {
            break;
        }
        MenuWaitCardOperationFrames(card);
    }
    for (i = 0; i < g_Menu->pCardData->chunks[card * MENU_CARD_RECORD_COUNT + file].pad0[3]; i++) {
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
            g_MenuCardChunkData = pChunk->data;
            g_MenuCardChunkInUse[card][pChunk->index] = 1;
        }
    }
}

extern void MenuOpenCardEvents(void);
extern void MenuLoadSlotIcon(s32 index);
extern void Vsync(s32 count);
extern u8 g_MenuCardTempFileName[];
extern u8 g_MenuCardEventsOpen;
extern u8 g_MenuCardCheckInterval;
extern u16 g_MenuCellPrimXs[];
extern u16 g_MenuCellPrimYs[];
extern s32 g_MenuCardSlotOrder[];

// 99.70%, 2084 bytes = retail's size, 3 lines. Retail copies rebuildWindow = waited (move s6,s4)
// in the delay slot of the FIRST cardStatus test, right after waited = 0, and never sets s6
// again: rebuildWindow is always 0 in retail and the characterWindowBuilt store at the end is
// dead code. This body keeps the copy below that if block, which is not what retail does.
// Written where retail has it, cse1 folds the copy to 'move s6,zero' and combine then drops the
// final test (its nonzero bits are 0): 9 insns short. So cse must not know waited == 0 at the
// copy, i.e. a label or a barrier sat between them and left no code. Ruled out: chained/separate
// assignments in every integer type, assignment in the condition, the copy in an else arm of ==,
// !=, &&, ||, nested ifs, switch or goto (all fold, or load the two status bytes separately), an
// enclosing while (1) with break or return, a one-pass for, a do-while on the flag.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/menu/nonmatchings/main/misc3", func_801C93A8);
#else
u_char func_801C93A8(void) {
    char path[0x40];
    u8 savedCardStatus[MENU_CARD_COUNT];
    u_char waited = 0;
    u_char rebuildWindow;
    u_char status;
    MenuCardData* pMenu;
    s32 card;
    s32 i;
    s32 frames;
    s32 recordIndex;

    g_MenuCardEventsOpen = 0;
    g_Menu->pCardData->cardPollMode = 2;
    MenuRenderFrame();
    if (*(u16*)g_Menu->pCardData->cardStatus == 0) {
        MenuFreeWindow2Strings();
        g_Menu->pManager->window2StringsActive = 0;
        g_Menu->pManager->characterWindowBuilt = 0;
        MenuRenderFrame();
        MenuCreateWindow2Strings(0x23);
        g_Menu->cardSlotState = 1;
        g_Menu->pManager->shouldRenderCursors = 0;
        g_Menu->pCardData->previousSelectedSlot = MENU_SLOT_NONE;
        g_Menu->pCardData->selectedSlot = 0;
        pMenu = g_Menu->pCardData;
        if (*(u16*)pMenu->cardStatus == 0) {
            pMenu->previousCardSlotCounts[1] = MENU_SLOT_NONE;
            pMenu->previousCardSlotCounts[0] = MENU_SLOT_NONE;
            MenuRenderFrame();
            for (frames = 0x3B; frames != 0; frames--) {
                Vsync(0);
            }
            waited = 1;
        }
        if (waited == 0) {
            MenuOpenCardEvents();
            pMenu = g_Menu->pCardData;
            pMenu->previousCardStatus[1] = MENU_SLOT_NONE;
            pMenu->previousCardStatus[0] = MENU_SLOT_NONE;
            g_Menu->pCardData->cardEnumerated[0] = 0;
            g_Menu->pCardData->cardEnumerated[1] = 0;
            g_Menu->cardCheckTimer = 0x3C;
            MenuRenderFrame();
            g_MenuCardEventsOpen = 1;
        }
        MenuFreeWindow2Strings();
    }
    rebuildWindow = waited;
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
                    memcpy(path, &g_MenuCardPathPrefix0, 6);
                } else {
                    memcpy(path, &g_MenuCardPathPrefix1, 6);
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
            g_Menu->pManager->characterWindowBuilt = 1;
        }
        if (g_Menu->pManager->shouldRenderCursors != 0 && g_Menu->pCursors->shouldUpdatePosition[0] != 0) {
            (&g_Menu->pCursors->polysCursor[g_Menu->pCursors->renderContexts[0]])->x0 =
                g_MenuCellPrimXs[g_MenuCardSlotOrder[g_Menu->pCardData->selectedSlot] * 2] + 8;
            (&g_Menu->pCursors->polysCursor[g_Menu->pCursors->renderContexts[0]])->y0 =
                (s16)g_MenuCellPrimYs[g_MenuCardSlotOrder[g_Menu->pCardData->selectedSlot] * 2] - 6;
            (&g_Menu->pCursors->polysCursor[g_Menu->pCursors->renderContexts[0]])->x1 =
                g_MenuCellPrimXs[g_MenuCardSlotOrder[g_Menu->pCardData->selectedSlot] * 2] + 0x18;
            (&g_Menu->pCursors->polysCursor[g_Menu->pCursors->renderContexts[0]])->y1 =
                (s16)g_MenuCellPrimYs[g_MenuCardSlotOrder[g_Menu->pCardData->selectedSlot] * 2] - 6;
            (&g_Menu->pCursors->polysCursor[g_Menu->pCursors->renderContexts[0]])->x2 =
                g_MenuCellPrimXs[g_MenuCardSlotOrder[g_Menu->pCardData->selectedSlot] * 2] + 8;
            (&g_Menu->pCursors->polysCursor[g_Menu->pCursors->renderContexts[0]])->y2 =
                g_MenuCellPrimYs[g_MenuCardSlotOrder[g_Menu->pCardData->selectedSlot] * 2] + 0xA;
            (&g_Menu->pCursors->polysCursor[g_Menu->pCursors->renderContexts[0]])->x3 =
                g_MenuCellPrimXs[g_MenuCardSlotOrder[g_Menu->pCardData->selectedSlot] * 2] + 0x18;
            (&g_Menu->pCursors->polysCursor[g_Menu->pCursors->renderContexts[0]])->y3 =
                g_MenuCellPrimYs[g_MenuCardSlotOrder[g_Menu->pCardData->selectedSlot] * 2] + 0xA;
        }
    }
    g_Menu->soundEffectsEnabled = 1;
    g_MenuCardCheckInterval = 0x1E;
    return waited;
}
#endif




s32 MenuIsSlotUsable(s32 filter) {
    MenuCardData* pMenu = g_Menu->pCardData;
    s32 result = 1;
    s32 j;
    s32 idx = pMenu->selectedSlot;

    switch (filter) {
    case 0:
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
    case 1:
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
    case 2:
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
        case 0:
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
        case 1:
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
        case 2:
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
    case 0:
        for (i = slot; i + 3 < 0x1E; i += 3) {
            j = g_MenuCardSlotRightNeighbors[i];
            if (g_Menu->pCardData->slotRecordIndexes[j] != 0xFF) {
                g_Menu->pCardData->selectedSlot = i + 3;
                break;
            }
        }
        if (i + 3 < 0x1E) {
            break;
        }
        i = g_Menu->pCardData->selectedSlot + 3;
        if (i < 0x1E) {
            for (; i + 1 < 0x1E; i++) {
                if (g_Menu->pCardData->slotRecordIndexes[g_MenuCardSlotLowerNeighbors[i]] != 0xFF) {
                    g_Menu->pCardData->selectedSlot = i + 1;
                    break;
                }
            }
        }
        break;
    case 1:
        i = slot;
        while (i + 3 < 0x1E) {
            pMenu = g_Menu->pCardData;
            if (pMenu->slotRecordIndexes[g_MenuCardSlotRightNeighbors[i]] == 0xFF || pMenu->slotHasGameSave[g_MenuCardSlotRightNeighbors[i]] == 0) {
                i += 3;
                continue;
            }
            pMenu->selectedSlot = i + 3;
            break;
        }
        if (i + 3 < 0x1E) {
            break;
        }
        i = g_Menu->pCardData->selectedSlot + 3;
        if (i < 0x1E) {
            while (i + 1 < 0x1E) {
                if (g_Menu->pCardData->slotRecordIndexes[g_MenuCardSlotLowerNeighbors[i]] == 0xFF || g_Menu->pCardData->slotHasGameSave[g_MenuCardSlotLowerNeighbors[i]] == 0) {
                    i++;
                    continue;
                }
                g_Menu->pCardData->selectedSlot = i + 1;
                break;
            }
        }
        break;
    case 2:
        if (g_Menu->pCardData->cardStatus[(slot + 3) / 15] != 0) {
            // The same scans as cases 0 and 1, taking the first slot without a test.
            for (i = slot; i + 3 < 0x1E; i += 3) {
                g_Menu->pCardData->selectedSlot = i + 3;
                break;
            }
            if (i + 3 < 0x1E) {
                break;
            }
            i = g_Menu->pCardData->selectedSlot + 3;
            if (i < 0x1E) {
                for (; i + 1 < 0x1E; i++) {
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
    case 0:
        for (i = slot; i - 3 >= 0; i -= 3) {
            j = g_MenuCardSlotLeftNeighbors[i];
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
                j = g_MenuCardSlotUpperNeighbors[i];
                if (g_Menu->pCardData->slotRecordIndexes[j] != MENU_SLOT_NONE) {
                    g_Menu->pCardData->selectedSlot = i - 1;
                    break;
                }
            }
        }
        break;
    case 1:
        i = slot;
        while (i - 3 >= 0) {
            if (g_Menu->pCardData->slotRecordIndexes[g_MenuCardSlotLeftNeighbors[i]] == MENU_SLOT_NONE || g_Menu->pCardData->slotHasGameSave[g_MenuCardSlotLeftNeighbors[i]] == 0) {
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
                if (g_Menu->pCardData->slotRecordIndexes[g_MenuCardSlotUpperNeighbors[i]] == MENU_SLOT_NONE || g_Menu->pCardData->slotHasGameSave[g_MenuCardSlotUpperNeighbors[i]] == 0) {
                    i--;
                    continue;
                }
                g_Menu->pCardData->selectedSlot = i - 1;
                break;
            }
        }
        break;
    case 2:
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
    case 0:
        for (i = slot; i + 1 < 0x1E; i++) {
            if (g_Menu->pCardData->slotRecordIndexes[g_MenuCardSlotLowerNeighbors[i]] != MENU_SLOT_NONE) {
                g_Menu->pCardData->selectedSlot = i + 1;
                break;
            }
        }
        break;
    case 1:
        i = slot;
        while (i + 1 < 0x1E) {
            pMenu = g_Menu->pCardData;
            j = g_MenuCardSlotLowerNeighbors[i];
            if (pMenu->slotRecordIndexes[j] == MENU_SLOT_NONE || pMenu->slotHasGameSave[j] == 0) {
                i++;
                continue;
            }
            pMenu->selectedSlot = i + 1;
            break;
        }
        break;
    case 2:
        if (g_Menu->pCardData->cardStatus[(slot + 1) / MENU_CARD_SLOT_COUNT] != 0) {
            i = slot + 1;
            if (i < 0x1E) {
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
    case 0:
        for (i = slot; i - 1 >= 0; i--) {
            pMenuFirst = g_Menu->pCardData;
            if (pMenuFirst->slotRecordIndexes[g_MenuCardSlotUpperNeighbors[i]] != MENU_SLOT_NONE) {
                pMenuFirst->selectedSlot = i - 1;
                break;
            }
        }
        break;
    case 1:
        i = slot;
        while (i - 1 >= 0) {
            pMenu = g_Menu->pCardData;
            j = g_MenuCardSlotUpperNeighbors[i];
            if (pMenu->slotRecordIndexes[j] == MENU_SLOT_NONE || pMenu->slotHasGameSave[j] == 0) {
                i--;
                continue;
            }
            pMenu->selectedSlot = i - 1;
            break;
        }
        break;
    case 2:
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
        result = 1;
        break;
    case MENU_INPUT_BACK:
        result = 2;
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
        MenuUpdateCharacterWindow(g_Menu->pCardData->slotRecordIndexes[g_MenuCardSlotOrder[g_Menu->pCardData->selectedSlot]],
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
        g_Menu->pCardData->cardPollMode = 2;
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
    g_Menu->pCardData->cardPollMode = 0;
    return result;
}
u_char MenuLoadWindow2Text(u_char textId, u_char secondTextId, u_char waitForChoice) {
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

// The cell grid panel block g_Menu->pCellGrid points at: the row quad and the two
// strings MenuScrollCellGridRow draws, then the scroll that drives the quad's width.
// (misc4.c declares the same block locally; it is the same allocation.)
typedef struct {
    /* 0x000 */ POLY_F4 quads[2];          // The row quad, one per render context
    /* 0x030 */ POLY_FT4 glyphs12[12][2];  // A twelve glyph string, one prim per render context
    /* 0x3F0 */ POLY_FT4 glyphs2[2][2];    // A two glyph string
    /* 0x490 */ u8 unk490[0x320];
    /* 0x7B0 */ s32 scrollX;        // Grows by scrollStep per scroll frame, wraps past 0x100
    /* 0x7B4 */ s32 scrollStep;
    /* 0x7B8 */ u_char renderContext; // Picks this frame's prim out of every pair above
    /* 0x7B9 */ u8 unk7B9[3];
} MenuCellGridPanel; // Size: 0x7BC

extern s32 func_8002675C(MenuResourceDirectory* pDir, u32 index, POLY_FT4* pPrims, s32 context, u16 x, u16 y, u16 scale);
extern void SoundPlaySoundEffectOnFreePair(s32 arg0);

// pCellGrid is a void*, so every access reloads and re-casts it: retail reloads it
// for each of the three colour bytes, so a pointer local must not be used here.
// Case 0 frees the panel, 1 builds it, 2 stops its scroll.
void MenuSetCellGridPanelState(u_char mode) {
    switch (mode) {
    case MENU_DATA_FREE:
        if (g_Menu->pManager->cellGridScrollState != 0) {
            g_Menu->pManager->cellGridScrollState = 0;
            MenuRenderFrame();
            HeapFree(g_Menu->pCellGrid);
        }
        break;
    case MENU_DATA_INITIALIZE:
        g_Menu->pCellGrid = HeapAlloc(sizeof(MenuCellGridPanel), 0);
        bzero(g_Menu->pCellGrid, sizeof(MenuCellGridPanel));
        SetPolyF4(&((MenuCellGridPanel*)g_Menu->pCellGrid)->quads[g_Menu->renderContext]);
        setRGB0(&((MenuCellGridPanel*)g_Menu->pCellGrid)->quads[g_Menu->renderContext], 0xA0, 0xA0, 0);
        func_8002675C(g_Menu->resources, 0x160, ((MenuCellGridPanel*)g_Menu->pCellGrid)->glyphs12[0],
                      g_Menu->renderContext, 0xA0, 0x64, 0x1000);
        func_8002675C(g_Menu->resources, 0x161, ((MenuCellGridPanel*)g_Menu->pCellGrid)->glyphs2[0],
                      g_Menu->renderContext, 0xA0, 0x64, 0x1000);
        ((MenuCellGridPanel*)g_Menu->pCellGrid)->renderContext = *(u_char*)&g_Menu->renderContext;
        g_Menu->pManager->cellGridScrollState = 1;
        ((MenuCellGridPanel*)g_Menu->pCellGrid)->scrollStep = 8;
        SoundPlaySoundEffectOnFreePair((g_Menu->pSoundFile->sedId << 16) | 0xE0);
        SoundPlaySoundEffectOnFreePair((g_Menu->pSoundFile->sedId << 16) | 0xE1);
        SoundPlaySoundEffectOnFreePair((g_Menu->pSoundFile->sedId << 16) | 0x8F);
        break;
    case 2: // panel built, stop its scroll
        if (g_Menu->pManager->cellGridScrollState == 0) {
            break;
        }
        ((MenuCellGridPanel*)g_Menu->pCellGrid)->scrollX = 0x100;
        (((MenuCellGridPanel*)g_Menu->pCellGrid)->renderContext + ((MenuCellGridPanel*)g_Menu->pCellGrid)->quads)->r0 = 0;
        (((MenuCellGridPanel*)g_Menu->pCellGrid)->renderContext + ((MenuCellGridPanel*)g_Menu->pCellGrid)->quads)->g0 = 0xA0;
        (((MenuCellGridPanel*)g_Menu->pCellGrid)->renderContext + ((MenuCellGridPanel*)g_Menu->pCellGrid)->quads)->b0 = 0;
        g_Menu->pManager->cellGridScrollState = 2;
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

void MenuApplySaveSlot(u32* pSrc) {
    int i;

    MenuSaveSlotReadGameState(pSrc, g_Menu->pDressingRoom);
    g_SpuChannelMask = *pSrc;
    for (i = 0; i < 0x10; i++) {
        g_BattleWordTable[i] = g_MenuBattleWordTableShadow[i];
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
        if (func_801C93A8() & 0xFF) {
            break;
        }
        if (ready) {
            if (g_Menu->pManager->window2StringsActive) {
                MenuFreeWindow2Strings();
            }
            ready = 0;
            g_Menu->pCursors->shouldRender[0] = 1;
        }
        if (!MenuIsSlotUsable(1)) {
            slot = MenuFindFirstValidSlot(1);
            g_Menu->pCardData->selectedSlot = slot;
            if (slot == MENU_SLOT_NONE) {
                g_Menu->pManager->shouldRenderCursors = 0;
                g_Menu->pManager->characterWindowBuilt = 0;
                g_Menu->cardSlotState = 1;
                g_Menu->pManager->characterWindowBuilt = 0;
                MenuLoadWindow2Text(0x62, MENU_WINDOW_TEXT_NONE, 0);
                result = 0;
                break;
            }
        }
        g_Menu->pManager->shouldRenderCursors = 1;
        switch (MenuHandleCardSlotInput(1)) {
        case 1:
            g_Menu->pCursors->shouldUpdatePosition[0] = 0;
            g_Menu->pCardData->cardPollMode = 0;
            card = 0;
            if (g_Menu->pCardData->selectedSlot < MENU_CARD_SLOT_COUNT) {
                memcpy(path, &g_MenuCardPathPrefix0, 6);
            } else {
                memcpy(path, &g_MenuCardPathPrefix1, 6);
                card = 1;
            }
            strcat(path, g_Menu->pCardData->records[g_Menu->pCardData->slotRecordIndexes[g_MenuCardSlotOrder[g_Menu->pCardData->selectedSlot]]].ids);
            if (MenuLoadWindow2Text(0x65, MENU_WINDOW_TEXT_NONE, 1) == 0) {
                g_Menu->pCardData->previousSelectedSlot = MENU_SLOT_NONE;
            } else {
                MenuCreateWindow2Strings(0x3B);
                retry = 5;
                g_Menu->soundEffectsEnabled = 0;
                noFd = -1;
                do {
                    fd = open(path, 1);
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
                    g_Menu->pManager->characterWindowBuilt = 0;
                    MenuSetCellGridPanelState(1);
                    do {
                        MenuRenderFrame();
                        retry = 5;
                        do {
                            if (read(fd, pData, 0x100) != 0x100) {
                                fd = 0;
                                MenuWaitCardOperationFrames(card);
                            }
                        } while (fd == 0 && --retry != 0);
                        if (fd == 0) {
                            close(fileFd);
                            goto freeBuffer;
                        }
                        offset += 0x100;
                        pData += 0x100;
                    } while (offset < (g_Menu->pCardData->saveBlockCount << 13));
                    close(fd);
                    // The file's second 0x100 block starts the save; its last byte is the checksum.
                    do {
                        pData = pBuffer + 0x100;
                        sum = 0;
                        for (count = 0; count < 0x1EFF; count++) {
                            sum += *pData++;
                        }
                        if (sum == *pData) {
                            pData = pBuffer + 0x100;
                            MenuLoadResourceSet(1);
                            MenuApplySaveSlot((u32*)pData);
                            MenuLoadResourceSet(0x11);
                            break;
                        }
                        fd = 0;
                    } while (0);
                freeBuffer:
                    HeapFree(pBuffer);
                }
                MenuSetCellGridPanelState(2);
                MenuFreeWindow2Strings();
                if (fd != 0) {
                    repeat = 0;
                    g_Menu->soundEffectsEnabled = 1;
                    MenuPlaySoundEffect(0x34);
                    g_Menu->soundEffectsEnabled = 0;
                    MenuLoadWindow2Text(0x5C, MENU_WINDOW_TEXT_NONE, 0);
                } else {
                    MenuLoadWindow2Text(0x3E, MENU_WINDOW_TEXT_NONE, 0);
                    g_Menu->pCardData->cardPollMode = 2;
                }
                MenuSetCellGridPanelState(0);
                g_Menu->pCardData->cardEnumerated[0] = 0;
                g_Menu->pCardData->cardEnumerated[1] = 0;
                g_Menu->pCardData->previousCardSlotCounts[0] = MENU_SLOT_NONE;
                g_Menu->pCardData->previousCardSlotCounts[1] = MENU_SLOT_NONE;
            }
            g_Menu->pCursors->shouldUpdatePosition[0] = 1;
            break;
        case 2:
            repeat = 0;
            result = 0;
            g_Menu->soundEffectsEnabled = 1;
            break;
        }
    }
    g_Menu->pCardData->cardPollMode = 1;
    g_Menu->unk334 = 1;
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
    g_Menu->pCardData->cardPollMode = 2;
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
        result = MenuLoadWindow2Text(0x2F, MENU_WINDOW_TEXT_NONE, 1);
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

extern int ArchiveGetDiscNumber(void);
extern int SystemEncodeGlyphCodes(u8* pInput, u16* pOutput);
extern u8 g_MenuSaveSlotForceDiscOne;

/* Header of a save slot (the first 0x24 bytes of the record
   MenuSaveSlotWriteGameState fills in): a per-party-slot character summary. */
typedef struct {
    /* 0x00 */ u32 spuChannelMask;
    /* 0x04 */ u16 hp[3];
    /* 0x0A */ u16 maxHp[3];
    /* 0x10 */ u8 mp[3];
    /* 0x13 */ u8 maxMp[3];
    /* 0x16 */ u8 level[3];
    /* 0x19 */ u8 unk19[3];
    /* 0x1C */ u8 characterIds[3];
    /* 0x1F */ u8 unk1F;
    /* 0x20 */ u8 unk20[3];
    /* 0x23 */ u8 index; // The chunk index this save is stored at on the card, as in MenuCardSaveChunk.index
} MenuSaveSlotHeader; // Size: 0x24

extern void MenuSaveSlotWriteGameState(MenuSaveSlotHeader* pSlot);

/* Best attempt: 98.01% (836 bytes = retail's exact size, 209 = 209 instructions;
   everything matches except that retail has the text walker in $s0 and the loop
   index in $s1 and this build mirrors them, which also puts the g_GameState
   address formation one statement earlier in the preheader).
   Re-measured this round: still 96.29% / 836 bytes / 209 insns, and the whole diff
   is the $s0/$s1 mirror plus the 4-instruction preheader order difference that
   follows from it: retail forms the walker's address (lui/addiu g_GameState) in
   the FIFTH preheader slot, this build in the FIRST, so the walker's live_length
   here is 36 where retail's position gives 32 - and 32 is inside the <= 34 window
   that would flip the pair. Measured this round, that window is NOT reachable from
   source order: moving `pText = (u8*)g_GameState.strings;` from after the three
   header stores to before them measures the same 96.29 with a byte-identical
   emission, because sched2 hoists the address (no dependencies) to the head of the
   block in both spellings. So the order is a consequence of the allocation, not a
   lever on it - do not spend a lane re-ordering the preheader.
   The mirror is DECIDED ARITHMETICALLY, not by spelling: gcc-2.6.0's global.c
   allocno_compare processes the callee-saved candidates in descending
   floor_log2(refs) * refs * 10000 / (live_length * size), and this body's two
   are 76 = the shared index (28 refs over 117 insns -> 2393) and 75 = the
   walker (11 refs over 36 insns -> 2291) per -da m.i.greg / m.i.lreg. For the
   walker to take $s0 first it needs live_length <= 34 (two instructions less)
   or 12 refs at live_length <= 37 (tools/rounds/levers.md
   a-a-near-miss-allocno-quotient records the same numbers). Its live range starts at the preheader
   lui/addiu, which loop.c hoists to the head of the block, so source order
   cannot move it: initialising the walker last in the preheader measures the
   same 96.29, and a separate per-loop index (which frees the walker into $s0
   upstream, at 95.93 with 68 differing lines) is the wrong structure -- retail
   reuses $s1 for the character loop and the text loop, so the index is ONE
   variable live across the SystemEncodeGlyphCodes call. Also measured dead:
   an indexed access (&g_GameState.strings[i] inside the loop) at 93.67% /
   852 bytes / 213 insns, and declaring the walker before the index (no change).
   Two earlier residuals are GONE by using the shape below, so do not redo them:
   - mp/maxMp are BYTE loads in retail (0x2BC/0x2BE) while GameCharacter
     declares them u_short; the only spelling that folds to retail's per-site
     lui at / addu at / lbu is a member access on the declared type, i.e.
     unk54[-4] / unk54[-2] (0x54-4 = 0x50). Retyping the header is not an
     option: field/party/stats matches on the u_short form.
   - the copy loop counter must be its OWN variable (n below): sharing one `i`
     with the later loops makes it live across the calls, so it takes a saved
     register where retail uses $a1.
   Structure notes: MenuSaveSlotHeader* (a0), one dead parameter (a1) and a byte
   (a2) dropped into header 0x23; ends by writing the disc number to
   g_GameState+0x19D4 and calling MenuSaveSlotWriteGameState + MenuDecodeGameStateStrings.
   The text loop is over g_GameState.strings (31 entries of 0x14 = StringEntry),
   zero-filling a 0x14-byte out buffer (byte arrays, so the zero fill is sb),
   calling SystemEncodeGlyphCodes and copying the buffer back; the "id == 0xFF"
   arm is out of line at the end of the body (beq to it). Fixed-width copy of
   0x10 halfwords from g_BattleWordTable to g_MenuBattleWordTableShadow at the top. */
// Fills the save-slot header from the party and writes the game state out. The name
// strings are reached through a base pointer indexed per iteration: that makes the
// walker a loop-reduced giv, initialised where retail has it.
void MenuBuildSaveData(MenuSaveSlotHeader* pSlot, s32 unused, u8 index) {
    u8 inBuf[0x14];
    u8 outBuf[0x14];
    u8* pText;
    StringEntry* pStrings;
    s32 i;
    s32 j;
    s32 n;
    s32 discNumber;

    for (n = 0; n < 0x10; n++) {
        g_MenuBattleWordTableShadow[n] = g_BattleWordTable[n];
    }
    for (i = 0; i < 3; i++) {
        if (g_Menu->pManager->currentCharacterIDs[i] != 0xFF) {
            pSlot->characterIds[i] = g_Menu->pManager->currentCharacterIDs[i];
            pSlot->hp[i] = g_GameState.characters[g_Menu->pManager->currentCharacterIDs[i]].hp;
            pSlot->maxHp[i] = g_GameState.characters[g_Menu->pManager->currentCharacterIDs[i]].maxHp;
            pSlot->mp[i] = g_GameState.characters[g_Menu->pManager->currentCharacterIDs[i]].unk54[-4];
            pSlot->maxMp[i] = g_GameState.characters[g_Menu->pManager->currentCharacterIDs[i]].unk54[-2];
            pSlot->level[i] = g_GameState.characters[g_Menu->pManager->currentCharacterIDs[i]].level;
            pSlot->unk19[i] = g_GameState.characters[g_Menu->pManager->currentCharacterIDs[i]].unk63;
        } else {
            pSlot->characterIds[i] = 0xFF;
        }
    }
    pSlot->spuChannelMask = g_SpuChannelMask;
    pSlot->unk1F = 0;
    pSlot->index = index;
    pStrings = g_GameState.strings;
    for (i = 0; i < 0x1F; i++) {
        pText = (u8*)&pStrings[i];
        for (j = 0; j < 0x14; j++) {
            inBuf[j] = pText[j];
            outBuf[j] = 0;
        }
        SystemEncodeGlyphCodes(inBuf, (u16*)outBuf);
        for (j = 0; j < 0x14; j++) {
            pText[j] = outBuf[j];
        }
    }
    if (g_MenuSaveSlotForceDiscOne == 0) {
        discNumber = ArchiveGetDiscNumber() - 1;
    } else {
        discNumber = 1;
    }
    g_GameState.fieldScriptMemory[0x52] = discNumber;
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
        if (func_801C93A8() & 0xFF) {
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
        if (!MenuIsSlotUsable(2)) {
            slot = MenuFindFirstValidSlot(2);
            g_Menu->pCardData->selectedSlot = slot;
            if (slot == MENU_SLOT_NONE) {
                MenuLoadWindow2Text(0xAC, MENU_WINDOW_TEXT_NONE, 0);
                break;
            }
        }
        g_Menu->pManager->shouldRenderCursors = 1;
        switch (MenuHandleCardSlotInput(2)) {
        case 1:
            g_Menu->pCursors->shouldUpdatePosition[0] = 0;
            g_Menu->pCardData->cardPollMode = 0;
            ok = 1;
            if (g_Menu->pCardData->selectedSlot < MENU_CARD_SLOT_COUNT) {
                memcpy(&prefix, &g_MenuCardPathPrefix0, 6);
                card = 0;
            } else {
                memcpy(&prefix, &g_MenuCardPathPrefix1, 6);
                card = 1;
            }
            if (g_Menu->pCardData->cardErrorCodes[card] == -2) {
                if (MenuWaitForCardStatusChange(card) == 0) {
                    g_Menu->pCursors->shouldUpdatePosition[0] = 1;
                    break;
                }
                MenuCreateWindow2Strings(0x26);
                if (format((char*)&prefix) != 0) {
                    MenuFreeWindow2Strings();
                    MenuLoadWindow2Text(0x5C, MENU_WINDOW_TEXT_NONE, 0);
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
                        if (MenuLoadWindow2Text(0x38, MENU_WINDOW_TEXT_NONE, 1)) {
                            strcpy(path, (char*)&prefix);
                            strcat(path, (char*)g_Menu->pCardData->records[g_Menu->pCardData->slotRecordIndexes[g_MenuCardSlotOrder[g_Menu->pCardData->selectedSlot]]].ids);
                            erase(path);
                            chunkIndex = (g_Menu->pCardData->chunks + g_Menu->pCardData->slotRecordIndexes[g_MenuCardSlotOrder[g_Menu->pCardData->selectedSlot]])->index;
                        } else {
                            ok = 0;
                            g_Menu->pCardData->previousSelectedSlot = MENU_SLOT_NONE;
                        }
                    } else {
                        MenuLoadWindow2Text(0xC4, MENU_WINDOW_TEXT_NONE, 0);
                        g_Menu->pCursors->shouldUpdatePosition[0] = 1;
                        break;
                    }
                } else if (MenuLoadWindow2Text(0x5F, MENU_WINDOW_TEXT_NONE, 1) == 0) {
                    ok = 0;
                    g_Menu->pCardData->previousSelectedSlot = MENU_SLOT_NONE;
                }
            }
            if (ok == 0) {
                goto updateCursor;
            }
            g_Menu->pManager->shouldRenderCursors = 0;
            g_Menu->pManager->characterWindowBuilt = 0;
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
                fd = open(path, (g_Menu->pCardData->saveBlockCount << 16) | 0x200);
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
                fd = open(path, 2);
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
                if (write(fd, g_Menu->pCardData->saveFileMagic, 0x100) == -1) {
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
            offset = 0x100;
            pBuffer = HeapAlloc(0x1F00, 1);
            bzero(pBuffer, 0x1F00);
            pData = pBuffer;
            MenuBuildSaveData((MenuSaveSlotHeader*)pBuffer, card, freeChunk);
            pSum = pBuffer;
            sum = 0;
            count = 0x1EFE;
            do {
                sum += *pSum++;
            } while (--count >= 0);
            *pSum = sum;
            MenuSetCellGridPanelState(1);
            do {
                MenuRenderFrame();
                retry = 3;
                while (1) {
                    if (write(fd, pData, 0x100) != 0x100) {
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
                offset += 0x100;
                pData += 0x100;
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
            MenuSetCellGridPanelState(2);
            if (fd != 0) {
                g_Menu->soundEffectsEnabled = 1;
                MenuPlaySoundEffect(0x34);
                g_Menu->soundEffectsEnabled = 0;
                MenuLoadWindow2Text(0x5C, MENU_WINDOW_TEXT_NONE, 0);
            } else {
                MenuLoadWindow2Text(0x35, MENU_WINDOW_TEXT_NONE, 0);
            }
            MenuSetCellGridPanelState(0);
            g_Menu->pCardData->cardPollMode = 2;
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
        case 2:
            repeat = 0;
            break;
        }
    }
    g_Menu->pCardData->cardPollMode = 1;
    g_Menu->unk334 = 1;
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
    u8 block[0x200];
    u8 headerBlock[0x200];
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
        if (func_801C93A8() & 0xFF) {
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
        if (!MenuIsSlotUsable(0)) {
            slot = MenuFindFirstValidSlot(0);
            g_Menu->pCardData->selectedSlot = slot;
            if (slot == MENU_SLOT_NONE) {
                g_Menu->pCursors->shouldRender[0] = 0;
                g_Menu->pManager->characterWindowBuilt = 0;
                MenuLoadWindow2Text(0x62, MENU_WINDOW_TEXT_NONE, 0);
                break;
            }
        }
        g_Menu->pManager->shouldRenderCursors = 1;
        switch (MenuHandleCardSlotInput(0)) {
        case 1:
            g_Menu->pCursors->shouldUpdatePosition[0] = 0;
            g_Menu->pCardData->cardPollMode = 0;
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
            if (MenuLoadWindow2Text(textId, MENU_WINDOW_TEXT_NONE, 1) == 0) {
                ok = 0;
                g_Menu->pCardData->previousSelectedSlot = MENU_SLOT_NONE;
            }
            if (ok) {
                if (g_Menu->pCardData->cardStatus[otherCard] == 0) {
                    MenuCreateWindow2Strings(createTextId);
                    if (g_Menu->pCardData->cardStatus[otherCard] == 0) {
                        for (i = 0xB3; i != 0; i--) {
                            Vsync(0);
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
                        MenuLoadWindow2Text(0xAC, MENU_WINDOW_TEXT_NONE, 0);
                        ok = 0;
                        repeat = 0;
                    }
                }
            }
            if (ok) {
                otherCard = (g_Menu->pCardData->selectedSlot / MENU_CARD_SLOT_COUNT) == 0;
                if (otherCard != 0) {
                    memcpy(&ownPrefix, &g_MenuCardPathPrefix0, 6);
                    memcpy(&otherPrefix, &g_MenuCardPathPrefix1, 6);
                    ownCard[0] = 0;
                } else {
                    memcpy(&ownPrefix, &g_MenuCardPathPrefix1, 6);
                    memcpy(&otherPrefix, &g_MenuCardPathPrefix0, 6);
                    ownCard[0] = 1;
                }
                if (g_Menu->pCardData->cardErrorCodes[otherCard] == -2) {
                    if (MenuWaitForCardStatusChange(otherCard) != 0) {
                        MenuCreateWindow2Strings(0x26);
                        if (format((char*)&otherPrefix) != 0) {
                            MenuFreeWindow2Strings();
                            MenuLoadWindow2Text(0x5C, MENU_WINDOW_TEXT_NONE, 0);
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
                        MenuLoadWindow2Text(dupTextId, MENU_WINDOW_TEXT_NONE, 0);
                        ok = 0;
                    }
                }
                if (ok) {
                    MenuCreateWindow2Strings(0x41);
                    g_Menu->soundEffectsEnabled = 0;
                    g_Menu->pManager->shouldRenderCursors = 0;
                    g_Menu->pManager->characterWindowBuilt = 0;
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
                        fd = open(ownPath, 1);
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
                            if (read(fd, headerBlock, 0x200) == -1) {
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
                            destFd = open(tempPath, (headerBlock[3] << 16) | 0x200);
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
                                destFd = open(tempPath, 2);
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
                                if (write(destFd, headerBlock, 0x200) == -1) {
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
                            offset = 0x200;
                            i = 0;
                            MenuSetCellGridPanelState(1);
                            while (1) {
                                MenuRenderFrame();
                                if (!i) {
                                    retry = 3;
                                    while (1) {
                                        if (read(fd, block, 0x200) != 0x200) {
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
                                        if (write(destFd, block, 0x200) != 0x200) {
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
                                    offset += 0x200;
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
                MenuSetCellGridPanelState(2);
                MenuFreeWindow2Strings();
                if (fd != 0) {
                    g_Menu->soundEffectsEnabled = 1;
                    MenuPlaySoundEffect(0x34);
                    g_Menu->soundEffectsEnabled = 0;
                    MenuLoadWindow2Text(0x5C, MENU_WINDOW_TEXT_NONE, 0);
                } else {
                    textId = 0xAC;
                    if (!chunkMissing) {
                        textId = 0x44;
                    }
                    MenuLoadWindow2Text(textId, MENU_WINDOW_TEXT_NONE, 0);
                }
                MenuSetCellGridPanelState(0);
                g_Menu->pCardData->cardPollMode = 2;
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
        case 2:
            repeat = 0;
            break;
        }
    }
    g_Menu->pCardData->cardPollMode = 1;
    g_Menu->unk334 = 1;
    return result;
}


