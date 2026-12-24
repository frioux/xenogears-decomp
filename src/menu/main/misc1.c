#include "common.h"
#include "system/menu.h"
#include "main/game.h"
#include "system/archive.h"
#include "system/memory.h"
#include "menu/main.h"
#include "system/string.h"
#include "system/model.h"
#include "system/kernel.h"

// Frames the load-game screen waits with no input before it asks for the second disc.
#define MENU_DISC_CHANGE_IDLE_FRAMES 601

// What MenuRunSelectedChoice runs: mainMenuChoice on the main menu, and on the load game
// screen mainMenuChoice + MENU_LOAD_GAME_ACTION_BASE
#define MENU_ACTION_CLOSE 0
#define MENU_ACTION_SAVE 1
#define MENU_ACTION_GEAR 2
#define MENU_ACTION_ABILITY 3
#define MENU_ACTION_ITEM 4
#define MENU_ACTION_EQUIP 5
#define MENU_ACTION_DRESSING_ROOM 6
#define MENU_ACTION_SOUND_MODE 7
#define MENU_ACTION_LOAD 8
#define MENU_ACTION_NEW_GAME 9

#define MENU_MAIN_CHOICE_COUNT 7
#define MENU_LOAD_GAME_ACTION_BASE MENU_MAIN_CHOICE_COUNT
#define MENU_LOAD_GAME_CHOICE_COUNT 3

extern u_char g_MenuMainTitleStringIds[]; // String IDs of the menu strings

u_char MenuRunSelectedChoice(u_char choiceBase);
// misc3 defines it returning u_char; the caller here tests the whole word.
s32 MenuConfirmationWindow(u_char textId, u_char secondTextId, u_char waitForChoice);

extern u32 g_MenuMainRowXOffsets[];
extern s32 g_MenuLoadGameSelectionResourceIds[];
extern u8 g_MenuLoadGameRowStringIds[];
extern u32 g_MenuLoadGameRowXOffsets[];


u_char MenuRunSelectedChoice(u_char choiceBase) {
    u_char result;
    u_char shouldContinue;

    g_MenuCardChangeDetectionEnabled = 1;
    shouldContinue = 1;
    result = 1;
    switch (g_Menu->mainMenuChoice + choiceBase) {
        case MENU_ACTION_SOUND_MODE:
            result = MenuRunSoundModeMenu();
            break;
        case MENU_ACTION_LOAD:
            if ((u_char)MenuRunSubMenuChoiceLoop(1, 0) != 0) {
                g_GameDiscChangeRequest = 2;
                shouldContinue = 0;
            }
            break;
        case MENU_ACTION_SAVE:
            result = MenuRunSubMenuChoiceLoop(0, g_MenuSaveOnce);
            break;
        case MENU_ACTION_GEAR:
            result = MenuRunGearScreen();
            break;
        case MENU_ACTION_ABILITY:
            result = MenuRunAbilityMenu(g_Menu->characterSlot, 1);
            break;
        case MENU_ACTION_ITEM:
            result = MenuRunItemMenu();
            break;
        case MENU_ACTION_EQUIP:
            result = MenuRunEquipMenu(g_Menu->characterSlot, 1);
            break;
        case MENU_ACTION_DRESSING_ROOM:
            result = MenuRunCharacterDressingRoomLoop();
            break;
        case MENU_ACTION_NEW_GAME:
            GameLoadDefaultState();
            // fall through
        case MENU_ACTION_CLOSE:
            result = 0;
            shouldContinue = 0;
            break;
    }
    g_Menu->pCardData->cardPollMode = 0;
    if (result != 0) {
        MenuStartCloseAnimation();
        if (g_MenuOverlayIndex == MENU_OVERLAY_MAIN) {
            MenuTweenCharacterWindows(1, 0);
        } else if (g_MenuOverlayIndex == MENU_OVERLAY_LOAD_GAME) {
            MenuLoadStringsFromIds(MENU_OPTION_STRING_COUNT, g_Menu->optionStrings, g_MenuLoadGameRowStringIds,
                g_Menu->pManager->shouldRenderStrings);
            g_Menu->pCursorPrims->shadeWidth = MENU_CURSOR_SHADE_WIDTH_LOAD;
        }
    }
    MenuFreeSubMenuPanels(choiceBase);
    MenuFreeShoulderButtonUi();
    g_Menu->pSelectionMenu->isDisabled = 0;
    g_Menu->pSelectionMenu->isDisabledRendered = 1;
    g_Menu->pManager->shouldRenderPointerCursor = 1;
    g_Menu->pManager->unk3 = 1;
    g_Menu->mainMenuPrevChoice = MENU_CHOICE_NONE;
    g_Menu->pManager->shouldRenderSubmenuStrings = 0;
    g_MenuSoftResetEnabled = 1;
    return shouldContinue;
}

void MenuNormalMenuMain(void) {
    u_char shouldContinue;
    u_char isHandled;

    shouldContinue = 1;
    do {
        MenuRenderFrame();
        switch (g_Menu->input) {
            case MENU_INPUT_CONFIRM:
                isHandled = 1;
                if (g_Menu->mainMenuChoice == MENU_ACTION_GEAR && g_Menu->gearCharacterCount == 0) {
                    isHandled = 0;
                    MenuPlaySoundEffect(MENU_SOUND_ERROR);
                }
                if (isHandled) {
                    g_Menu->pSelectionMenu->isDisabled = 1;
                    MenuHidePointerCursor();
                    MenuClearBytes(MENU_OPTION_STRING_COUNT, g_Menu->pManager->shouldRenderStrings);
                    shouldContinue = MenuRunSelectedChoice(0);
                }
                break;
            case MENU_INPUT_BACK:
                shouldContinue = 0;
                break;
            case MENU_INPUT_DOWN:
                if (g_Menu->mainMenuChoice != 0) {
                    g_Menu->mainMenuChoice--;
                } else {
                    g_Menu->mainMenuChoice = MENU_MAIN_CHOICE_COUNT - 1;
                }
                break;
            case MENU_INPUT_UP:
                if (++g_Menu->mainMenuChoice >= MENU_MAIN_CHOICE_COUNT) {
                    g_Menu->mainMenuChoice = 0;
                }
                break;
        }
        if (g_Menu->mainMenuChoice != g_Menu->mainMenuPrevChoice) {
            MenuSetSelectionMenuPrims(MENU_MAIN_CHOICE_COUNT, g_Menu->mainMenuChoice, g_MenuMainSelectionResourceIds);
            MenuSetRowQuadVertices(MENU_OPTION_STRING_COUNT, g_Menu->optionStrings, g_MenuMainRowStringIds, g_MenuMainRowXOffsets,
                g_Menu->pManager->shouldRenderStrings, g_Menu->mainMenuChoice, 0, 0);
            g_Menu->mainMenuPrevChoice = g_Menu->mainMenuChoice;
        }
    } while (shouldContinue);
}
void MenuCdChangeMain(void) {
    u_char shouldReset;

    g_ShopIndex = 1;
    g_MenuCardChangeDetectionEnabled = 0;
    MenuStartOpenAnimation();
    shouldReset = 1;
    while (g_Menu->transitionEffectState != MENU_ANIMATION_DONE) {
        MenuRenderFrame();
    }
    MenuSetupPointerCursors(MENU_CURSORS_FOLLOW);
    if ((u_char)MenuConfirmationWindow(0x7D, MENU_WINDOW_TEXT_NONE, TRUE) != 0 || g_MenuWindowTextBackPressed != 0) {
        if (MenuConfirmationWindow(0x80, MENU_WINDOW_TEXT_NONE, TRUE) != 0) {
            shouldReset = 0;
        }
    }
    MenuHidePointerCursors();
    if (shouldReset) {
        g_MenuSaveSlotForceDiscOne = 1;
        g_MenuSaveOnce = 1;
        MenuRunSelectedChoice(0);
        g_MenuSaveOnce = 0;
        g_MenuSaveSlotForceDiscOne = 0;
    }
    g_Menu->pManager->shouldRenderPointerCursor = 0;
    g_Menu->pManager->unk3 = 0;
    MenuWaitForDiscChange(g_ShopIndex);
}

void MenuLoadGameMain(void) {
    u_char shouldContinue;

    shouldContinue = 1;
    MenuRevealSelectionMenu(4, g_MenuLoadGameSelectionResourceIds);
    MenuLoadStringsFromIds(MENU_OPTION_STRING_COUNT, g_Menu->optionStrings, g_MenuLoadGameRowStringIds, g_Menu->pManager->shouldRenderStrings);
    g_Menu->idleFrameCount = 0;
    do {
        MenuRenderFrame();
        switch (g_Menu->input) {
            case MENU_INPUT_CONFIRM:
                g_Menu->pSelectionMenu->isDisabled = 1;
                MenuHidePointerCursor();
                MenuClearBytes(MENU_OPTION_STRING_COUNT, g_Menu->pManager->shouldRenderStrings);
                g_Menu->pCursorPrims->shadeWidth = MENU_CURSOR_SHADE_WIDTH;
                shouldContinue = MenuRunSelectedChoice(MENU_LOAD_GAME_ACTION_BASE);
                g_MenuSoftResetEnabled = 0;
                g_Menu->idleFrameCount = 0;
                break;
            case MENU_INPUT_DOWN:
                if (g_Menu->mainMenuChoice != 0) {
                    g_Menu->mainMenuChoice--;
                } else {
                    g_Menu->mainMenuChoice = MENU_LOAD_GAME_CHOICE_COUNT - 1;
                }
                g_Menu->idleFrameCount = 0;
                break;
            case MENU_INPUT_UP:
                if (++g_Menu->mainMenuChoice >= MENU_LOAD_GAME_CHOICE_COUNT) {
                    g_Menu->mainMenuChoice = 0;
                }
                g_Menu->idleFrameCount = 0;
                break;
        }
        if (g_Menu->mainMenuChoice != g_Menu->mainMenuPrevChoice) {
            MenuSetSelectionMenuPrims(MENU_LOAD_GAME_CHOICE_COUNT, g_Menu->mainMenuChoice, g_MenuLoadGameSelectionResourceIds);
            MenuSetRowQuadVertices(MENU_OPTION_STRING_COUNT, g_Menu->optionStrings, g_MenuLoadGameRowStringIds, g_MenuLoadGameRowXOffsets,
                g_Menu->pManager->shouldRenderStrings, g_Menu->mainMenuChoice, 0, 0);
            g_Menu->mainMenuPrevChoice = g_Menu->mainMenuChoice;
        }
        if (ArchiveGetDiscNumber() == 1 && g_Menu->idleFrameCount >= MENU_DISC_CHANGE_IDLE_FRAMES) {
            shouldContinue = 0;
            g_GameDiscChangeRequest = 1;
        }
    } while (shouldContinue);
    MenuClearBytes(MENU_OPTION_STRING_COUNT, g_Menu->pManager->shouldRenderStrings);
}

void MenuCardDataManager(u_char isInitialization) {
    if (isInitialization) {
        g_Menu->pCardData = HeapAlloc(sizeof(MenuCardData), 0);
        bzero(g_Menu->pCardData, sizeof(MenuCardData));
        return;
    }
    HeapFree(g_Menu->pCardData);
}

void MenuManagerManager(u_char isInitialization) {
    if (isInitialization) {
        g_Menu->pManager = HeapAlloc(sizeof(MenuManager), 0);
        bzero(g_Menu->pManager, sizeof(MenuManager));
        return;
    }
    HeapFree(g_Menu->pManager);
}

void MenuSelectionMenuManager(u_char isInitialization) {
    if (isInitialization) {
        g_Menu->pSelectionMenu = HeapAlloc(sizeof(MenuSelectionMenu), 0);
        bzero(g_Menu->pSelectionMenu, sizeof(MenuSelectionMenu));
        return;
    }
    HeapFree(g_Menu->pSelectionMenu);
}

void MenuSubMenuPrimsManager(u_char isInitialization) {
    if (isInitialization) {
        g_Menu->pSubmenuPrims = HeapAlloc(sizeof(MenuSubMenuPrims), 0);
        bzero(g_Menu->pSubmenuPrims, sizeof(MenuSubMenuPrims));
        return;
    }
    HeapFree(g_Menu->pSubmenuPrims);
}

void MenuDressingRoomManager(u_char isInitialization) {
    if (isInitialization) {
        g_Menu->pDressingRoom = HeapAlloc(sizeof(MenuDressingRoom), 0);
        bzero(g_Menu->pDressingRoom, sizeof(MenuDressingRoom));
        return;
    }
    HeapFree(g_Menu->pDressingRoom);
}

void MenuGoldWindowManager(u_char isInitialization) {
    if (isInitialization) {
        g_Menu->pGoldWindow = HeapAlloc(sizeof(MenuGoldWindow), 0);
        bzero(g_Menu->pGoldWindow, sizeof(MenuGoldWindow));
        return;
    }
    HeapFree(g_Menu->pGoldWindow);
}

void MenuPlayTimeDigitsManager(u_char isInitialization) {
    if (isInitialization) {
        g_Menu->pPlayTimeDigits = HeapAlloc(sizeof(MenuPlayTimeDigits), 0);
        bzero(g_Menu->pPlayTimeDigits, sizeof(MenuPlayTimeDigits));
        return;
    }
    HeapFree(g_Menu->pPlayTimeDigits);
}

void MenuCursorPrimsManager(u_char isInitialization) {
    if (isInitialization) {
        g_Menu->pCursorPrims = HeapAlloc(sizeof(MenuSelectionCursorPrims), 0);
        bzero(g_Menu->pCursorPrims, sizeof(MenuSelectionCursorPrims));
        return;
    }
    HeapFree(g_Menu->pCursorPrims);
}

void MenuCharacterWindowsManager(u_char isInitialization) {
    s32 i;

    if (isInitialization) {
        for (i = 0; i < MENU_CHARACTER_WINDOW_COUNT; i++) {
            g_Menu->characterWindows[i] = HeapAlloc(sizeof(MenuCharacterWindow), 0);
            bzero(g_Menu->characterWindows[i], sizeof(MenuCharacterWindow));
        }
        return;
    }
    for (i = 0; i < MENU_CHARACTER_WINDOW_COUNT; i++) {
        HeapFree(g_Menu->characterWindows[i]);
    }
}

void MenuInitializeMenuData(void) {
    MenuManagerManager(MENU_DATA_INITIALIZE);
    MenuSelectionMenuManager(MENU_DATA_INITIALIZE);
    MenuSubMenuPrimsManager(MENU_DATA_INITIALIZE);
    MenuDressingRoomManager(MENU_DATA_INITIALIZE);
    MenuCursorPrimsManager(MENU_DATA_INITIALIZE);
    g_Menu->pCursors = HeapAlloc(sizeof(MenuPointerCursors), 0);
    bzero(g_Menu->pCursors, sizeof(MenuPointerCursors));
    switch (g_MenuOverlayIndex) {
        case MENU_OVERLAY_MAIN:
            MenuCardDataManager(MENU_DATA_INITIALIZE);
            MenuGoldWindowManager(MENU_DATA_INITIALIZE);
            MenuPlayTimeDigitsManager(MENU_DATA_INITIALIZE);
            MenuCharacterWindowsManager(MENU_DATA_INITIALIZE);
            break;
        case MENU_OVERLAY_LOAD_GAME:
        case MENU_OVERLAY_DISC_CHANGE:
            MenuCardDataManager(MENU_DATA_INITIALIZE);
            break;
    }
}
void MenuFinalizeMenuData(void) {
    switch (g_MenuOverlayIndex) {
        case MENU_OVERLAY_MAIN:
            MenuHidePointerCursor();
            MenuTweenCharacterWindows(0, 0);
            g_Menu->pManager->playTimeDigitsActive = 0;
            g_Menu->pManager->goldDigitsActive = 0;
            if (g_ShopIndex == 0) {
                g_MenuSavedMainMenuChoice = g_Menu->mainMenuChoice;
            }
            break;
        case MENU_OVERLAY_LOAD_GAME:
        case MENU_OVERLAY_DISC_CHANGE:
            break;
    }
    MenuRenderFrame();
    MenuRenderFrame();
    g_Menu->shouldDrawMenu = FALSE;
    MenuRenderFrame();
    do {
        MenuRenderFrame();
    } while (g_Menu->renderContext != 0);
    MenuManagerManager(MENU_DATA_FREE);
    MenuSelectionMenuManager(MENU_DATA_FREE);
    MenuSubMenuPrimsManager(MENU_DATA_FREE);
    MenuDressingRoomManager(MENU_DATA_FREE);
    MenuCursorPrimsManager(MENU_DATA_FREE);
    HeapFree(g_Menu->pCursors);
    HeapFree(g_Menu->resources);
    HeapFree(g_Menu->pStringBank);
    HeapFree(g_Menu->titleStrings[0].pVramBuffer);
    if (g_MenuDebugEnabled) {
        SoundStopElementsForSoundFile(g_Menu->pSoundFile);
        MenuRenderFrame();
        SoundRemoveSedsEntry(g_Menu->pSoundFile);
        MenuRenderFrame();
        HeapFree(g_Menu->pSoundFile);
    }
    switch (g_MenuOverlayIndex) {
        case MENU_OVERLAY_MAIN:
            MenuCardDataManager(MENU_DATA_FREE);
            MenuGoldWindowManager(MENU_DATA_FREE);
            MenuPlayTimeDigitsManager(MENU_DATA_FREE);
            MenuCharacterWindowsManager(MENU_DATA_FREE);
            HeapFree(g_Menu->windows[0]);
            HeapFree(g_Menu->windowParameters[0]);
            HeapFree(g_Menu->windows[1]);
            HeapFree(g_Menu->windowParameters[1]);
            break;
        case MENU_OVERLAY_LOAD_GAME:
        case MENU_OVERLAY_DISC_CHANGE:
            MenuCardDataManager(MENU_DATA_FREE);
            break;
    }
    HeapFree(g_Menu);
}
void MenuOverlayMain(void) {
    MenuInitializeMenuData();
    MenuSetupScreen();
    g_Menu->shouldDrawMenu = TRUE;
    g_Menu->soundEffectsEnabled = TRUE;
    switch (g_MenuOverlayIndex) {
        case MENU_OVERLAY_MAIN:
            MenuCreateMainMenu();
            MenuNormalMenuMain();
            break;
        case MENU_OVERLAY_LOAD_GAME:
            g_GameDiscChangeRequest = GAME_DISC_CHANGE_NONE;
            MenuLoadGameMain();
            g_Menu->pManager->shouldRenderSelectionMenu = 0;
            g_Menu->pManager->shouldRenderPointerCursor = 0;
            g_Menu->pManager->unk3 = 0;
            switch (g_GameDiscChangeRequest) {
                case GAME_DISC_CHANGE_NONE:
                    MenuWaitForDiscChange(0);
                    break;
                case 2:
                    MenuWaitForDiscChange(g_GameState.fieldScriptMemory[GAME_SCRIPT_VAR_DISC_NUMBER]);
                    break;
            }
            break;
        case MENU_OVERLAY_DISC_CHANGE:
            MenuCdChangeMain();
            break;
    }
    MenuFinalizeMenuData();
}

// Resets the memory card slot state and copies line fieldScriptMemory[0] of the text file into
// the save title suffix.
void MenuInitializeCardState(void) {
    u8* pFile;
    u8* pBuffer;
    s32 i;
    s32 j;
    u16 lineCount;
    MenuCardData* pInfo;

    for (i = 0; i < MENU_CARD_COUNT; i++) {
        g_Menu->pCardData->cardEnumerated[i] = 0;
        g_Menu->pCardData->cardSlotCounts[i] = 0;
        g_Menu->pCardData->previousCardSlotCounts[i] = MENU_SLOT_NONE;
    }
    g_Menu->pCardData->cardPollMode = 0;
    for (i = 0; i < MENU_CARD_COUNT * MENU_CARD_RECORD_COUNT; i++) {
        g_Menu->pCardData->records[i].hasIcon = 0;
        g_Menu->pCardData->slotRecordIndexes[i] = MENU_SLOT_NONE;
    }
    lineCount = g_GameState.fieldScriptMemory[0];
    i = 0;
    ArchiveSetIndex(ARCHIVE_DIR_MENUS, 1);
    pFile = HeapAlloc(ArchiveDecodeAlignedSize(1), 1);
    ArchiveReadFileToBuffer(1, pFile, 0, CdlModeSpeed);
    ArchiveCdDataSync(0);
    pBuffer = pFile;
    for (; lineCount != 0; lineCount--) {
        while (1) {
            if (pBuffer[i] >= 0x80) {
                i += 2; // two-byte character
            } else if (pBuffer[i] != '\n') {
                i++;
            } else {
                i++;
                break;
            }
        }
    }
    for (j = 0; j < (s32)sizeof(g_Menu->pCardData->saveTitleSuffix) - 2; j++, i++) {
        g_Menu->pCardData->saveTitleSuffix[j] = pBuffer[i];
    }
    pInfo = g_Menu->pCardData;
    pInfo->saveTitleSuffix[sizeof(pInfo->saveTitleSuffix) - 1] = 0;
    pInfo->saveTitleSuffix[sizeof(pInfo->saveTitleSuffix) - 2] = 0;
    ArchiveSetIndex(ARCHIVE_DIR_MENUS, 0);
    HeapFree(pBuffer);
}

void MenuLoadResourceFiles(void) {
    TIM_IMAGE tim;
    s32 metadata[18];
    SoundFile* pSoundFile;
    u32* pFileHandle;
    u8* pData;
    s32 i;

    pFileHandle = g_MenuResourcesFile;
    ResolveArchiveEntryPointers(pFileHandle);
    pData = LZSSHeapDecompress((void*)pFileHandle[MENU_RES_ICON_TIM], 1);
    OpenTIM((u_long*)pData);
    ReadTIM(&g_Menu->pCardData->tim);
    // The game code the save file header is stamped with, for disc one and disc two.
    memcpy(g_Menu->pCardData->gameSerialCode, "BASLUS-00664", sizeof(g_Menu->pCardData->gameSerialCode));
    memcpy(g_Menu->pCardData->discTwoGameSerialCode, "BASLUS-01160", sizeof(g_Menu->pCardData->gameSerialCode));
    g_Menu->pCardData->saveFileMagic[0] = 'S';
    g_Menu->pCardData->saveFileMagic[1] = 'C';
    g_Menu->pCardData->saveIconDisplayFlag = 0x11;
    g_Menu->pCardData->saveBlockCount = 1;
    bzero(g_Menu->pCardData->saveTitle, sizeof(g_Menu->pCardData->saveTitle));
    memmove(g_Menu->pCardData->saveIconPalette, g_Menu->pCardData->tim.caddr,
        sizeof(g_Menu->pCardData->saveIconPalette));
    memmove(g_Menu->pCardData->saveIconImage, g_Menu->pCardData->tim.paddr,
        sizeof(g_Menu->pCardData->saveIconImage));
    HeapFree(pData);
    pData = LZSSHeapDecompress((void*)pFileHandle[MENU_RES_TEXTURES], 1);
    ModelLoadTextureBlock(pData);
    HeapFree(pData);
    g_Menu->resources = LZSSHeapDecompress((void*)pFileHandle[MENU_RES_TEXTURE_TABLE], 0);
    g_Menu->pStringBank = LZSSHeapDecompress((void*)pFileHandle[MENU_RES_STRING_BANK], 0);
    ResourceHelperGetTexCoords(g_Menu->resources, MENU_TEX_STRING_DEFENSE,
        &metadata[FIELD_TEX_COUNT(0)], &metadata[FIELD_TEX_PAGE(0)],
        &metadata[FIELD_CLUT_X(0)], &metadata[FIELD_CLUT_Y(0)],
        &metadata[FIELD_TPAGE_X(0)], &metadata[FIELD_TPAGE_Y(0)]);
    ResourceHelperGetTexCoords(g_Menu->resources, MENU_TEX_PORTRAIT_PARTY_MEMBER_1,
        &metadata[FIELD_TEX_COUNT(0)], &metadata[FIELD_TEX_PAGE(0)],
        &metadata[FIELD_CLUT_X(0)], &metadata[FIELD_CLUT_Y(0)],
        &metadata[FIELD_TPAGE_X(0)], &metadata[FIELD_TPAGE_Y(0)]);
    ResourceHelperGetTexCoords(g_Menu->resources, MENU_TEX_PORTRAIT_PARTY_MEMBER_2,
        &metadata[FIELD_TEX_COUNT(1)], &metadata[FIELD_TEX_PAGE(1)],
        &metadata[FIELD_CLUT_X(1)], &metadata[FIELD_CLUT_Y(1)],
        &metadata[FIELD_TPAGE_X(1)], &metadata[FIELD_TPAGE_Y(1)]);
    ResourceHelperGetTexCoords(g_Menu->resources, MENU_TEX_PORTRAIT_PARTY_MEMBER_3,
        &metadata[FIELD_TEX_COUNT(2)], &metadata[FIELD_TEX_PAGE(2)],
        &metadata[FIELD_CLUT_X(2)], &metadata[FIELD_CLUT_Y(2)],
        &metadata[FIELD_TPAGE_X(2)], &metadata[FIELD_TPAGE_Y(2)]);
    metadata[FIELD_TPAGE_X(1)] += 0xC;
    pData = LZSSHeapDecompress((void*)pFileHandle[5], 1);
    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (g_Menu->pManager->currentCharacterIDs[i] != CHARACTER_ID_NONE) {
            OpenTIM((u_long*)&pData[g_Menu->pManager->currentCharacterIDs[i] * MENU_CHARACTER_TIM_SIZE]);
            ReadTIM(&tim);
            tim.crect->x = metadata[FIELD_CLUT_X(i)];
            tim.crect->y = metadata[FIELD_CLUT_Y(i)];
            tim.prect->x = metadata[FIELD_TPAGE_X(i)];
            tim.prect->y = metadata[FIELD_TPAGE_Y(i)];
            LoadImage(tim.crect, tim.caddr);
            LoadImage(tim.prect, tim.paddr);
        }
    }
    DrawSync(0);
    HeapFree(pData);
    if (g_MenuDebugEnabled) {
        ArchiveSetIndex(ARCHIVE_DIR_MENUS, 2);
        pSoundFile = HeapAlloc(ArchiveDecodeAlignedSize(MENU_ARCHIVE_DEBUG_SEDS), 0);
        g_MenuSedsFile = pSoundFile;
        ArchiveReadFileToBuffer(MENU_ARCHIVE_DEBUG_SEDS, pSoundFile, 0, CdlModeSpeed);
        ArchiveCdDataSync(0);
        ArchiveSetIndex(ARCHIVE_DIR_MENUS, 0);
        SoundAddSedsEntry(g_MenuSedsFile);
    }
    g_Menu->pSoundFile = g_MenuSedsFile;
    HeapFree(pFileHandle);
}

void MenuBuildAvailableCharacters(void) {
    u32 mask;
    s32 i;
    s32 characterId;

    if (g_MenuOverlayIndex == MENU_OVERLAY_MAIN && g_ShopIndex == 0) {
        g_Menu->mainMenuChoice = g_MenuSavedMainMenuChoice;
    } else {
        g_Menu->mainMenuChoice = 1;
    }
    g_Menu->mainMenuPrevChoice = MENU_CHOICE_NONE;
    g_Menu->cardCheckTimer = MENU_CARD_CHECK_INTERVAL_FRAMES;
    g_Menu->cardOperation = MENU_CARD_OPERATION_NO_CARD;
    g_Menu->unk335 = 0;
    g_Menu->availableCharacterCount = 0;
    mask = (g_GameState.characterFlags & g_GameState.FrMask) & MENU_CHARACTER_FLAG_MASK;
    for (i = 0; i < MENU_AVAILABLE_CHARACTER_COUNT; i++) {
        if (MenuAndBitMaskLsbFirst(mask, i) != 0) {
            g_Menu->availableCharacters[i] = 1;
        } else {
            g_Menu->availableCharacters[i] = 0;
        }
    }
    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        g_Menu->pManager->isGearScreenActive[i] = 0;
        characterId = g_GameState.partyMembers[i];
        if (characterId != CHARACTER_ID_NONE && g_Menu->availableCharacters[characterId] != 0) {
            g_Menu->pManager->currentCharacterIDs[i] = characterId;
            g_Menu->availableCharacterCount++;
            if (g_GameState.characters[g_Menu->pManager->currentCharacterIDs[i]].gearId != GEAR_ID_NONE) {
                g_Menu->pManager->isGearScreenActive[i] = 1;
                g_Menu->gearCharacterCount++;
            }
        } else {
            g_Menu->pManager->currentCharacterIDs[i] = CHARACTER_ID_NONE;
        }
    }
    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (g_Menu->pManager->currentCharacterIDs[i] != CHARACTER_ID_NONE) {
            g_Menu->characterSlot = i;
            break;
        }
    }
    MenuLoadResourceFiles();
}

void MenuResetRenderContext(void) {
    g_Menu->renderContext = 0;
}

void MenuResetAnimationCounters(void) {
    g_Menu->characterCellFrame = 0;
    g_Menu->characterCellTimer = 0;
    g_Menu->cardSlotState = 0;
    g_Menu->characterCellShadeReversing = 0;
    g_Menu->characterCellShade = 0;
}

void MenuLoadTextPalette(void) {
    RECT rect;
    u_short* pVramData;
    u8 _unused[0x8];

    pVramData = HeapAlloc(0x20, 0);
    bzero(pVramData, 0x20);
    pVramData[1] = 0x7FFF;
    rect.y = 448;
    rect.w = 16;
    rect.x = 0;
    rect.h = 1;
    LoadImage(&rect, pVramData);
    DrawSync(0);
    HeapFree(pVramData);
}

void MenuInitializeMenuStrings(void) {
    SystemTransferPaletteToVRAM(0, 0x1D1);
    g_Menu->titleStrings[0].pVramBuffer = HeapAlloc(MENU_TITLE_STRING_IMAGE_BUFFER_SIZE, 0);
    MenuRenderStringsToVram(g_Menu->titleStrings, g_MenuMainTitleStringIds, 0, 4);
    MenuLoadTextPalette();
}
void MenuInitializeWindowBorders(void) {
    POLY_FT4 _unusued;

    ResourceHelperGetTexCoords(
        g_Menu->resources, MENU_TEX_WINDOW_BORDER_TOP,
        &g_Menu->texCount0,
        &g_Menu->texPage0,
        &g_Menu->clutX0, &g_Menu->clutY0,
        &g_Menu->texPageX0, &g_Menu->texPageY0
    );
    ResourceHelperGetTexCoords(
        g_Menu->resources, MENU_TEX_WINDOW_BORDER_BOTTOM,
        &g_Menu->texCount1,
        &g_Menu->texPage1,
        &g_Menu->clutX1, &g_Menu->clutY1,
        &g_Menu->texPageX1, &g_Menu->texPageY1
    );
    ResourceHelperGetTexCoords(
        g_Menu->resources, MENU_TEX_WINDOW_BORDER_LEFT,
        &g_Menu->texCount2,
        &g_Menu->texPage2,
        &g_Menu->clutX2, &g_Menu->clutY2,
        &g_Menu->texPageX2, &g_Menu->texPageY2
    );
    ResourceHelperGetTexCoords(
        g_Menu->resources, MENU_TEX_WINDOW_BORDER_RIGHT,
        &g_Menu->texCount3,
        &g_Menu->texPage3,
        &g_Menu->clutX3, &g_Menu->clutY3,
        &g_Menu->texPageX3, &g_Menu->texPageY3
    );
}

void MenuInitializeCursorPrims(void) {
    RECT rect;
    s32 i;

    rect.y = 0;
    rect.x = 0;
    rect.h = 0x100;
    rect.w = 0x100;
    MenuHidePointerCursor();
    for (i = 0; i < 2; i++) {
        MenuSetPolyG4Gradient(&g_Menu->pCursorPrims->polyG4s[i], 0x80, 0x80, 0);
        SetSemiTrans(&g_Menu->pCursorPrims->polyG4s[i], 1);
        SetLineF3(&g_Menu->pCursorPrims->lines1[i]);
        setRGB0(&g_Menu->pCursorPrims->lines1[i], 0, 0x40, 0);
        SetLineF3(&g_Menu->pCursorPrims->lines2[i]);
        setRGB0(&g_Menu->pCursorPrims->lines2[i], 0, 0x40, 0);
        SetPolyF4(&g_Menu->pCursorPrims->polysDimEffect[i]);
        setXY4(&g_Menu->pCursorPrims->polysDimEffect[i],
               0, 0, MENU_SCREEN_WIDTH, 0,
               0, MENU_SCREEN_HEIGHT, MENU_SCREEN_WIDTH, MENU_SCREEN_HEIGHT);
        setRGB0(&g_Menu->pCursorPrims->polysDimEffect[i], 0x80, 0x80, 0x80);
        SetSemiTrans(&g_Menu->pCursorPrims->polysDimEffect[i], 1);
        SetDrawMode(&g_Menu->pCursorPrims->drModes1[i], 0, 0, GetTPage(0, 0, 0x140, 0x80), &rect);
        SetDrawMode(&g_Menu->pCursorPrims->drawModeDimEffect[i], 0, 0, GetTPage(0, 2, 0x180, 0), &rect);
    }
}

// The menu resource table this function loads from the menus directory's entry 2:
// one pointer per file, a file offset until ResolveArchiveEntryPointers rewrites
// it. Every case of the switch below decompresses the entries of one menu panel
// into the panel buffer that owns them, and the matching "free" case (MENU_PANEL_FREE_OFFSET later)
// hands the same fields back to HeapFree.
typedef struct {
    /* 0x00 */ void* unk0;
    /* 0x04 */ void* pItemData; // → pDressingRoom->pItemsData
    /* 0x08 */ void* pWeaponsData; // → pDressingRoom->pWeaponsData
    /* 0x0C */ void* pAccessoriesData; // → pDressingRoom->pAccessoriesData
    /* 0x10 */ void* pCharacterSlots[MAX_GAME_CHARACTERS]; // [character id] → pDressingRoom->pCharacterSlots[]
    /* 0x3C */ void* pItemRowsVramBuffer; // → pItemRows->pVramBuffer
    /* 0x40 */ void* pColumnPanelStrings; // → the ability panel's pStringData
    /* 0x44 */ void* pGearFrames; // → pDressingRoom->pGearFrames
    /* 0x48 */ void* pGearArmor; // → pDressingRoom->pGearArmor
    /* 0x4C */ void* pGearEngines; // → pDressingRoom->pGearEngines
    /* 0x50 */ void* pGearAccessories; // → pDressingRoom->pGearAccessories
    // The two gear-side column string lists: resource set 5 and 6 do the same work
    // and differ only in which of these two becomes the ability panel's pStringData.
    /* 0x54 */ void* pGearColumnStrings;
    /* 0x58 */ void* pGearColumnStrings2;
    /* 0x5C */ void* pGearBlocks[MAX_GAME_GEARS]; // [gear id] → pDressingRoom->pGearBlocks[]
    /* 0xAC */ void* pGearWeapons; // → pDressingRoom->pGearWeapons
    /* 0xB0 */ void* pStatTable; // → the 0x438 row block's pStatTable
    /* 0xB4 */ void* unkB4[8];
    /* 0xD4 */ void* pItemDescriptionLists[4]; // → pEquipList->pDescriptionLists[]
} MenuResourceTable; // Size: 0xE4

// The menus archive directory's resource table entry: the file of pointers the
// switch below decompresses one panel at a time.
#define MENU_RESOURCE_TABLE_ENTRY 2

// The gear id the character in party slot `slot` rides. Retail re-derives it at
// every use in the gear-block loops below (it is spent across a
// LZSSHeapDecompress call), so it is written as an expression and not a local.
#define MenuGetSlotGearId(slot) g_GameState.characters[g_Menu->pManager->currentCharacterIDs[slot]].gearId

void MenuLoadResourceSet(u8 index) {
    MenuResourceTable* pTable;
    s32 i;

    if (index < MENU_PANEL_FREE_OFFSET) {
        ArchiveSetIndex(ARCHIVE_DIR_MENUS, 0);
        pTable = HeapAlloc(ArchiveDecodeAlignedSize(MENU_RESOURCE_TABLE_ENTRY), 1);
        ArchiveReadFileToBuffer(MENU_RESOURCE_TABLE_ENTRY, pTable, 0, CdlModeSpeed);
        ArchiveCdDataSync(0);
        ResolveArchiveEntryPointers((u32*)pTable);
    }
    switch (index) {
        case MENU_RESOURCE_SET_ITEMS:
            g_Menu->pDressingRoom->pItemsData = LZSSHeapDecompress(pTable->pItemData, 0);
            g_Menu->pItemRows->pVramBuffer = LZSSHeapDecompress(pTable->pItemRowsVramBuffer, 0);
            break;
        case MENU_RESOURCE_SET_GEAR_PARTS:
            g_Menu->pDressingRoom->pGearFrames = LZSSHeapDecompress(pTable->pGearFrames, 0);
            g_Menu->pDressingRoom->pGearArmor = LZSSHeapDecompress(pTable->pGearArmor, 0);
            g_Menu->pDressingRoom->pGearEngines = LZSSHeapDecompress(pTable->pGearEngines, 0);
            g_Menu->pDressingRoom->pGearAccessories = LZSSHeapDecompress(pTable->pGearAccessories, 0);
            break;
        case MENU_RESOURCE_SET_ABILITY:
            for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
                if (g_Menu->pManager->currentCharacterIDs[i] != CHARACTER_ID_NONE) {
                    g_Menu->pDressingRoom->pCharacterSlots[g_Menu->pManager->currentCharacterIDs[i]] =
                        LZSSHeapDecompress(pTable->pCharacterSlots[g_Menu->pManager->currentCharacterIDs[i]], 0);
                }
            }
            g_Menu->pAbilityPanel->pStringData =
                LZSSHeapDecompress(pTable->pColumnPanelStrings, 0);
            break;
        case MENU_RESOURCE_SET_EQUIPMENT:
            g_Menu->pDressingRoom->pWeaponsData = LZSSHeapDecompress(pTable->pWeaponsData, 0);
            g_Menu->pDressingRoom->pAccessoriesData = LZSSHeapDecompress(pTable->pAccessoriesData, 0);
            g_Menu->pDressingRoom->pGearWeapons = LZSSHeapDecompress(pTable->pGearWeapons, 0);
            g_Menu->pDressingRoom->pGearAccessories = LZSSHeapDecompress(pTable->pGearAccessories, 0);
            break;
        case MENU_RESOURCE_SET_COMMAND:
            for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
                if (g_Menu->pManager->currentCharacterIDs[i] != CHARACTER_ID_NONE) {
                    g_Menu->pDressingRoom->pCharacterSlots[g_Menu->pManager->currentCharacterIDs[i]] =
                        LZSSHeapDecompress(pTable->pCharacterSlots[g_Menu->pManager->currentCharacterIDs[i]], 0);
                }
            }
            g_Menu->pCommandPanel->pStatTable = LZSSHeapDecompress(pTable->pStatTable, 0);
            break;
        case MENU_RESOURCE_SET_GEAR_ABILITY:
        case MENU_RESOURCE_SET_GEAR_ABILITY_2:
            for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
                if (g_Menu->pManager->currentCharacterIDs[i] != CHARACTER_ID_NONE) {
                    if (MenuGetSlotGearId(i) != GEAR_ID_NONE) {
                        g_Menu->pDressingRoom->pGearBlocks[MenuGetSlotGearId(i)] =
                            LZSSHeapDecompress(pTable->pGearBlocks[MenuGetSlotGearId(i)], 0);
                        MenuSetGearRepairFuelCost(g_Menu->pDressingRoom, MenuGetSlotGearId(i));
                    }
                }
            }
            if (index == MENU_RESOURCE_SET_GEAR_ABILITY) {
                g_Menu->pAbilityPanel->pStringData =
                    LZSSHeapDecompress(pTable->pGearColumnStrings, 0);
            } else {
                g_Menu->pAbilityPanel->pStringData =
                    LZSSHeapDecompress(pTable->pGearColumnStrings2, 0);
            }
            break;
        case MENU_RESOURCE_SET_EQUIP_DESCRIPTIONS:
            g_Menu->pEquipList->pDescriptionLists[0] =
                LZSSHeapDecompress(pTable->pItemDescriptionLists[0], 0);
            g_Menu->pEquipList->pDescriptionLists[1] =
                LZSSHeapDecompress(pTable->pItemDescriptionLists[1], 0);
            g_Menu->pEquipList->pDescriptionLists[2] =
                LZSSHeapDecompress(pTable->pItemDescriptionLists[2], 0);
            g_Menu->pEquipList->pDescriptionLists[3] =
                LZSSHeapDecompress(pTable->pItemDescriptionLists[3], 0);
            break;
        case MENU_RESOURCE_SET_ITEMS + MENU_PANEL_FREE_OFFSET:
            HeapFree(g_Menu->pDressingRoom->pItemsData);
            HeapFree(g_Menu->pItemRows->pVramBuffer);
            break;
        case MENU_RESOURCE_SET_GEAR_PARTS + MENU_PANEL_FREE_OFFSET:
            HeapFree(g_Menu->pDressingRoom->pGearFrames);
            HeapFree(g_Menu->pDressingRoom->pGearArmor);
            HeapFree(g_Menu->pDressingRoom->pGearEngines);
            HeapFree(g_Menu->pDressingRoom->pGearAccessories);
            break;
        case MENU_RESOURCE_SET_ABILITY + MENU_PANEL_FREE_OFFSET:
            for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
                if (g_Menu->pManager->currentCharacterIDs[i] != CHARACTER_ID_NONE) {
                    HeapFree(g_Menu->pDressingRoom->pCharacterSlots[g_Menu->pManager->currentCharacterIDs[i]]);
                }
            }
            HeapFree(g_Menu->pAbilityPanel->pStringData);
            break;
        case MENU_RESOURCE_SET_EQUIPMENT + MENU_PANEL_FREE_OFFSET:
            HeapFree(g_Menu->pDressingRoom->pWeaponsData);
            HeapFree(g_Menu->pDressingRoom->pAccessoriesData);
            HeapFree(g_Menu->pDressingRoom->pGearWeapons);
            HeapFree(g_Menu->pDressingRoom->pGearAccessories);
            break;
        case MENU_RESOURCE_SET_COMMAND + MENU_PANEL_FREE_OFFSET:
            for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
                if (g_Menu->pManager->currentCharacterIDs[i] != CHARACTER_ID_NONE) {
                    HeapFree(g_Menu->pDressingRoom->pCharacterSlots[g_Menu->pManager->currentCharacterIDs[i]]);
                }
            }
            HeapFree(g_Menu->pCommandPanel->pStatTable);
            break;
        case MENU_RESOURCE_SET_GEAR_ABILITY + MENU_PANEL_FREE_OFFSET:
        case MENU_RESOURCE_SET_GEAR_ABILITY_2 + MENU_PANEL_FREE_OFFSET:
            for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
                if (g_Menu->pManager->currentCharacterIDs[i] != CHARACTER_ID_NONE) {
                    if (MenuGetSlotGearId(i) != GEAR_ID_NONE) {
                        HeapFree(g_Menu->pDressingRoom->pGearBlocks[MenuGetSlotGearId(i)]);
                    }
                }
            }
            HeapFree(g_Menu->pAbilityPanel->pStringData);
            break;
        case MENU_RESOURCE_SET_EQUIP_DESCRIPTIONS + MENU_PANEL_FREE_OFFSET:
            HeapFree(g_Menu->pEquipList->pDescriptionLists[0]);
            HeapFree(g_Menu->pEquipList->pDescriptionLists[1]);
            HeapFree(g_Menu->pEquipList->pDescriptionLists[2]);
            HeapFree(g_Menu->pEquipList->pDescriptionLists[3]);
            break;
        default:
            break;
    }
    if (index < MENU_PANEL_FREE_OFFSET) {
        HeapFree(pTable);
    }
}
