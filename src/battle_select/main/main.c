#include "common.h"
#include "psyq/libgpu.h"
#include "psyq/libetc.h"
#include "main/game.h"
#include "system/archive.h"
#include "system/memory.h"
#include "system/font.h"
#include "system/sound.h"
#include "battle/menu.h"
#include "battle/state.h"
#include "battle/battle_work.h"
#include "battle_select/main.h"
#include "psyq/memory.h"

// The debug encounter picker battle loads while g_GameEncounterLoadPending is set: a table of the
// scene, the three party members, their gears and the event, edited with the pad until START.

// Sets the display up and resets the table to the first three characters on foot.
void BattleSelectInit(void) {
    int i, j;

    PutDrawEnv(&g_BattleStateWork.buffers[0].drawEnv);
    PutDrawEnv(&g_BattleStateWork.buffers[1].drawEnv);
    PutDispEnv(&g_BattleStateWork.buffers[0].dispEnv);
    PutDispEnv(&g_BattleStateWork.buffers[1].dispEnv);
    SetDispMask(1);

    g_GameState.partyMembers[0] = CHARACTER_ID_FEI;
    g_GameState.partyMembers[1] = CHARACTER_ID_ELLY;
    g_GameState.partyMembers[2] = CHARACTER_ID_SHITAN;
    g_BattleSelectValues[BATTLE_SELECT_ROW_SCENE][0] = 3;
    g_BattleSelectValues[BATTLE_SELECT_ROW_PARTY][0] = CHARACTER_ID_FEI;
    g_BattleSelectValues[BATTLE_SELECT_ROW_PARTY][1] = CHARACTER_ID_ELLY;
    g_BattleSelectValues[BATTLE_SELECT_ROW_PARTY][2] = CHARACTER_ID_SHITAN;
    g_BattleSelectValues[BATTLE_SELECT_ROW_GEAR][0] = g_BattleSelectValues[BATTLE_SELECT_ROW_GEAR][1] =
        g_BattleSelectValues[BATTLE_SELECT_ROW_GEAR][2] = 0;
    g_BattleSelectValues[BATTLE_SELECT_ROW_EVENT][0] = 0;

    for (i = 0; i < BATTLE_SELECT_ROW_COUNT; i++) {
        for (j = 0; j < BATTLE_SELECT_COLUMN_COUNT; j++) {
            g_BattleSelectCells[i][j] = 1;
        }
    }
    g_BattleSelectCells[BATTLE_SELECT_ROW_EVENT][1] = g_BattleSelectCells[BATTLE_SELECT_ROW_EVENT][2] = 0;
    g_BattleSelectCells[BATTLE_SELECT_ROW_SCENE][1] = g_BattleSelectCells[BATTLE_SELECT_ROW_SCENE][2] = 0;
}

// Runs the picker until START.
void BattleSelectRunMenu(void) {
    u8 running;
    // one pointer per row, for the accesses whose row is fixed
    s32* pScene = g_BattleSelectValues[0];
    s32* pParty = g_BattleSelectValues[1];
    s32* pGear = g_BattleSelectValues[2];
    s32* pEvent = g_BattleSelectValues[3];
    int cursorRow, cursorColumn;
    int row, column;

    running = 1;
    cursorRow = 0;
    cursorColumn = 0;
    do {
        BattlePollMenuEvent(0);
        g_BattleStateWork.pBuffer =
            g_BattleStateWork.pBuffer == g_BattleStateWork.buffers ? &g_BattleStateWork.buffers[1] : g_BattleStateWork.buffers;
        ClearOTagR(g_BattleStateWork.pBuffer->ot, BATTLE_OT_TAG_COUNT);

        switch (g_BattleMenuEvent) {
            case BATTLE_MENU_EVENT_START:
                running = 0;
                break;
            case BATTLE_MENU_EVENT_CURSOR_DOWN:
            case BATTLE_MENU_EVENT_SELECT:
                if (++cursorRow >= BATTLE_SELECT_ROW_COUNT) {
                    cursorRow = 0;
                }
                if (!g_BattleSelectCells[cursorRow][cursorColumn]) {
                    cursorColumn = 0;
                }
                break;
            case BATTLE_MENU_EVENT_CURSOR_UP:
                if (--cursorRow < 0) {
                    cursorRow = BATTLE_SELECT_ROW_COUNT - 1;
                }
                if (!g_BattleSelectCells[cursorRow][cursorColumn]) {
                    cursorColumn = 0;
                }
                break;
            case BATTLE_MENU_EVENT_CURSOR_RIGHT:
                if (++cursorColumn >= BATTLE_SELECT_COLUMN_COUNT) {
                    cursorColumn = 0;
                }
                if (!g_BattleSelectCells[cursorRow][cursorColumn]) {
                    cursorColumn = 0;
                }
                break;
            case BATTLE_MENU_EVENT_CURSOR_LEFT:
                if (--cursorColumn < 0) {
                    cursorColumn = 0;
                }
                if (!g_BattleSelectCells[cursorRow][cursorColumn]) {
                    cursorColumn = 0;
                }
                break;
            case BATTLE_MENU_EVENT_CROSS:
                if (--g_BattleSelectValues[cursorRow][cursorColumn] < 0) {
                    switch (cursorRow) {
                        case BATTLE_SELECT_ROW_SCENE:
                            pScene[cursorColumn] = BATTLE_SELECT_SCENE_COUNT - 1;
                            break;
                        case BATTLE_SELECT_ROW_PARTY:
                        case BATTLE_SELECT_ROW_EVENT:
                            g_BattleSelectValues[cursorRow][cursorColumn] = 0xFF;
                            break;
                        case BATTLE_SELECT_ROW_GEAR:
                            pGear[cursorColumn] = BATTLE_SELECT_GEAR_ALTERNATE;
                            break;
                    }
                }
                break;
            case BATTLE_MENU_EVENT_CIRCLE:
                g_BattleSelectValues[cursorRow][cursorColumn]++;
                switch (cursorRow) {
                    case BATTLE_SELECT_ROW_SCENE:
                        if (pScene[cursorColumn] >= BATTLE_SELECT_SCENE_COUNT) {
                            pScene[cursorColumn] = 0;
                        }
                        break;
                    case BATTLE_SELECT_ROW_PARTY:
                        if (pParty[cursorColumn] >= BATTLE_SELECT_CHARACTER_COUNT) {
                            pParty[cursorColumn] = 0;
                        }
                        break;
                    case BATTLE_SELECT_ROW_GEAR:
                        if (pGear[cursorColumn] > BATTLE_SELECT_GEAR_ALTERNATE) {
                            pGear[cursorColumn] = 0;
                        }
                        break;
                    case BATTLE_SELECT_ROW_EVENT:
                        if (pEvent[cursorColumn] >= BATTLE_SELECT_EVENT_COUNT) {
                            pEvent[cursorColumn] = 0;
                        }
                        break;
                }
                break;
            case BATTLE_MENU_EVENT_TRIANGLE:
                if (cursorRow == BATTLE_SELECT_ROW_EVENT) {
                    pEvent[cursorColumn] += BATTLE_SELECT_EVENT_STEP;
                    if (pEvent[cursorColumn] >= BATTLE_SELECT_EVENT_COUNT) {
                        pEvent[cursorColumn] = 0;
                    }
                }
                break;
        }

        FontPrintf("\n\n");
        for (row = 0; row < BATTLE_SELECT_ROW_COUNT; row++) {
            FontPrintf("\n\n%s", g_BattleSelectRowLabels[row]);
            for (column = 0; column < BATTLE_SELECT_COLUMN_COUNT; column++) {
                if (g_BattleSelectCells[row][column]) {
                    switch (row) {
                        case BATTLE_SELECT_ROW_SCENE:
                            if (cursorRow == BATTLE_SELECT_ROW_SCENE && column == cursorColumn) {
                                FontPrintf("[%d] ", pScene[column]);
                            } else {
                                FontPrintf("%d ", g_BattleSelectValues[row][column]);
                            }
                            break;
                        case BATTLE_SELECT_ROW_GEAR:
                            if (cursorRow == row && column == cursorColumn) {
                                switch (pGear[column]) {
                                    case BATTLE_SELECT_GEAR_OFF:
                                        FontPrintf("[Off] ");
                                        break;
                                    case BATTLE_SELECT_GEAR_NORMAL:
                                        FontPrintf("[Nml] ");
                                        break;
                                    case BATTLE_SELECT_GEAR_ALTERNATE:
                                        FontPrintf("[Bar] ");
                                        break;
                                }
                            } else {
                                switch (g_BattleSelectValues[row][column]) {
                                    case BATTLE_SELECT_GEAR_OFF:
                                        FontPrintf("Off ");
                                        break;
                                    case BATTLE_SELECT_GEAR_NORMAL:
                                        FontPrintf("Nml ");
                                        break;
                                    case BATTLE_SELECT_GEAR_ALTERNATE:
                                        FontPrintf("Bar ");
                                        break;
                                }
                            }
                            break;
                        case BATTLE_SELECT_ROW_EVENT:
                            if (cursorRow == row && column == cursorColumn) {
                                if (pEvent[column] < BATTLE_SELECT_EVENT_SPECIAL) {
                                    FontPrintf("[%d] ", pEvent[column]);
                                } else {
                                    // the labels take no value; these calls pass it all the same
                                    switch (pEvent[column] - BATTLE_SELECT_EVENT_SPECIAL) {
                                        case 0:
                                            FontPrintf("[Event3] ", pEvent[column]);
                                            break;
                                        case 1:
                                            FontPrintf("[Event2] ", pEvent[column]);
                                            break;
                                        case 2:
                                            FontPrintf("[Event1] ", pEvent[column]);
                                            break;
                                    }
                                }
                            } else if (g_BattleSelectValues[row][column] < BATTLE_SELECT_EVENT_SPECIAL) {
                                FontPrintf("%d ", g_BattleSelectValues[row][column]);
                            } else {
                                switch (g_BattleSelectValues[row][column] - BATTLE_SELECT_EVENT_SPECIAL) {
                                    case 0:
                                        FontPrintf("Event3 ", g_BattleSelectValues[row][column]);
                                        break;
                                    case 1:
                                        FontPrintf("Event2 ", g_BattleSelectValues[row][column]);
                                        break;
                                    case 2:
                                        FontPrintf("Event1 ", g_BattleSelectValues[row][column]);
                                        break;
                                }
                            }
                            break;
                        case BATTLE_SELECT_ROW_PARTY:
                            if (cursorRow == row && column == cursorColumn) {
                                if (pParty[column] >= BATTLE_SELECT_CHARACTER_COUNT) {
                                    FontPrintf("[%s] ", g_BattleSelectCharacterNames[BATTLE_SELECT_CHARACTER_NONE]);
                                } else {
                                    FontPrintf("[%s] ", g_BattleSelectCharacterNames[pParty[column]]);
                                }
                            } else {
                                if (g_BattleSelectValues[row][column] >= BATTLE_SELECT_CHARACTER_COUNT) {
                                    FontPrintf("%s ", g_BattleSelectCharacterNames[BATTLE_SELECT_CHARACTER_NONE]);
                                } else {
                                    FontPrintf("%s ", g_BattleSelectCharacterNames[g_BattleSelectValues[row][column]]);
                                }
                            }
                            break;
                    }
                }
            }
        }
        FontPrintf("\n\n     LU       Start  to Battle");
        FontPrintf("\n   LL  LR     Maru   +");
        FontPrintf("\n     LD       Batsu  -");
        FontDrawLetters(g_BattleStateWork.pBuffer->ot);
        DrawSync(0);
        VSync(0);
        PutDrawEnv(&g_BattleStateWork.pBuffer->drawEnv);
        PutDispEnv(&g_BattleStateWork.pBuffer->dispEnv);
        DrawOTag(&g_BattleStateWork.pBuffer->ot[BATTLE_OT_TAG_COUNT - 1]);
    } while (running);
}

// Picks the encounter, then loads what the battle needs: the party, the scene's encounter records
// and sound bank, and full HP and MP for every character.
void BattleSelectMain(void) {
    int i, count; // i also holds the scene's file index
    s32 size;
    void* pBuffer;

    BattleSelectInit();
    BattleSelectRunMenu();

    count = 0;
    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        g_GameState.gearRide[i] = 0;
        g_GameState.partyMembers[i] = CHARACTER_ID_NONE;
        if (g_BattleSelectValues[BATTLE_SELECT_ROW_PARTY][i] < BATTLE_SELECT_CHARACTER_NONE) {
            g_GameState.partyMembers[count] = g_BattleSelectValues[BATTLE_SELECT_ROW_PARTY][i];
            switch (g_BattleSelectValues[BATTLE_SELECT_ROW_GEAR][i]) {
                case BATTLE_SELECT_GEAR_OFF:
                    g_GameState.gearRide[count] = 0;
                    break;
                case BATTLE_SELECT_GEAR_ALTERNATE:
                    g_GameState.characters[g_GameState.partyMembers[count]].gearId =
                        g_BattleSelectAlternateGearIds[g_GameState.partyMembers[count]];
                    g_GameState.gearRide[count] = 1;
                    break;
                case BATTLE_SELECT_GEAR_NORMAL:
                    g_GameState.characters[g_GameState.partyMembers[count]].gearId =
                        g_BattleSelectNormalGearIds[g_GameState.partyMembers[count]];
                    g_GameState.gearRide[count] = 1;
                    break;
            }
            count++;
        }
    }

    ArchiveSetIndex(ARCHIVE_DIR_BATTLE_EVENT, 3);
    if (g_BattleSelectValues[BATTLE_SELECT_ROW_EVENT][0] < BATTLE_SELECT_EVENT_SPECIAL) {
        i = g_BattleSelectValues[BATTLE_SELECT_ROW_EVENT][0] + 7;
    } else {
        i = g_BattleSelectValues[BATTLE_SELECT_ROW_EVENT][0] - (BATTLE_SELECT_EVENT_SPECIAL - 4);
    }
    g_GameEncounterIndex = g_BattleSelectValues[BATTLE_SELECT_ROW_SCENE][0];
    if (g_GameEncounterIndex == 0xF && i == 7) {
        g_GameEncounterIndex = 3;
        g_GameResumeScene = 3;
    }

    size = ArchiveDecodeAlignedSize(i);
    HeapChangeCurrentUser(2, 0);
    pBuffer = BattleAllocHeapBlock(size, 1);
    ArchiveReadFileToBuffer(i, pBuffer, 0, CdlModeSpeed);
    ArchiveCdDataSync(0);
    memmove(g_GameEncounterRecords, pBuffer, 0x200);
    HeapFree(pBuffer);

    SoundFreeLoadedWdsAndAudioManager();
    BattleSetArchive20Entry2();
    size = ArchiveDecodeAlignedSize(4);
    g_BattleSelectSoundBank = BattleAllocHeapBlock(size, 1);
    ArchiveReadFileToBuffer(4, g_BattleSelectSoundBank, 0, CdlModeSpeed);
    ArchiveCdDataSync(0);
    memmove(g_SoundBankLoadBuffer, g_BattleSelectSoundBank, size);
    HeapFree(g_BattleSelectSoundBank);

    BattleInitItemInventoryAndConditionMasks();
    for (i = 0; i < MAX_GAME_CHARACTERS; i++) {
        g_GameState.characters[i].hp = 999;
        g_GameState.characters[i].maxHp = 999;
        g_GameState.characters[i].mp = 99;
        g_GameState.characters[i].maxMp = 99;
    }
    g_GameState.characterFlags = 0xFFFF;
    FontFree();
    g_SoundEffectBankIndex = g_GameEncounterIndex & 3;
}
