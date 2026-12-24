#include "common.h"

#include "system/menu.h"
#include "main/game.h"
#include "menu/main.h"
#include "system/string.h"
#include "system/memory.h"
#include "menu/gear_window.h"
#include "menu/stat_prims.h"
#include "psyq/memory.h"
#include "system/menu_resource_polys.h"

// Where using an item stops raising a character's numbers
#define MENU_ITEM_EFFECT_HP 0x8000 // MenuShopItem.effectFlags: restores HP
#define MENU_ITEM_EFFECT_MP 0x4000
#define MENU_CHARACTER_BASE_MAX 200 // attack, defense, ether, etherDefense, weightBonus
#define MENU_CHARACTER_HP_MAX 999
#define MENU_CHARACTER_MP_MAX 99

// Percentage at or above which a dressing-room row gets its stat-value bar drawn.
#define MENU_STAT_PERCENT_BAR_MIN 50

// Limits MenuComputeCharacterStats puts on the dressing room's stat values.
#define MENU_STAT_MAX 250
#define MENU_STAT_AGILITY_MAX 20
#define MENU_STAT_AGILITY_CAPPED 16 // what agility above the maximum is set to

// Digit slots in one row's g_MenuRowDigitTextureIds entry; MENU_DIGIT_NONE means
// the slot is empty.
#define MENU_DRESSING_ROOM_DIGIT_COUNT 5

// MenuShopItem.effectFlags beside the HP and MP ones
#define MENU_ITEM_EFFECT_STATS 0x4    // raises the stats its statFlags name
#define MENU_ITEM_EFFECT_WEIGHT 0x2   // changes weightBonus
#define MENU_ITEM_EFFECT_SPECIAL 0x1  // amount picks a MENU_ITEM_SPECIAL_*
#define MENU_ITEM_SPECIAL_FILL_INVENTORY 1
#define MENU_ITEM_SPECIAL_RESET_SKILLS 2
// MenuShopItem.statFlags
#define MENU_ITEM_STAT_ATTACK 0x8000
#define MENU_ITEM_STAT_DEFENSE 0x4000
#define MENU_ITEM_STAT_ETHER 0x2000
#define MENU_ITEM_STAT_ETHER_DEFENSE 0x1000
#define MENU_ITEM_STAT_MAX_HP 0x800
#define MENU_ITEM_STAT_MAX_MP 0x400
#define MENU_ITEM_STAT_WEIGHT_GAIN 0x8000 // of a weight item: add, not subtract

// MenuBuildDressingRoomRowPrims' mode: what a command panel row shows
#define MENU_COMMAND_ROW_HIDDEN 0
#define MENU_COMMAND_ROW_LEARNED 1  // its digits
#define MENU_COMMAND_ROW_LEARNING 2 // a progress bar and percentage
// Commands from this index on are learned only with GAME_PROGRESS_HYPER_MODE
#define MENU_COMMAND_HYPER_FIRST 7

// The sub-menu choices of the gear screen and of the character dressing room
#define MENU_GEAR_CHOICE_EQUIP 0
#define MENU_GEAR_CHOICE_ABILITY 1
#define MENU_GEAR_CHOICE_FUEL_ABILITY 2
#define MENU_GEAR_CHOICE_RIDE 3
#define MENU_CHARACTER_CHOICE_EQUIP 0
#define MENU_CHARACTER_CHOICE_ABILITY 1
#define MENU_CHARACTER_CHOICE_COMMAND 2
// Strings in each set of g_MenuGearChoiceStringIdSets
#define MENU_GEAR_CHOICE_STRING_COUNT 6
// The gear Chu-Chu rides, its stats derived from the character's
#define MENU_GEAR_ID_CHUCHU 7

// MenuShopAccessory.statFlags bits, tested through the halfword at 0xC so that the
// effectAmount byte sits in the same load: one bit per stat the accessory's
// effectAmount is added to. The 0x4000 bit adds to defenseFromEquipment, the 0x100
// bit to defenseFromAccessories.
#define MENU_ACCESSORY_STAT_ATTACK 0x8000
#define MENU_ACCESSORY_STAT_DEFENSE 0x4000
#define MENU_ACCESSORY_STAT_AGILITY 0x2000
#define MENU_ACCESSORY_STAT_ETHER 0x1000
#define MENU_ACCESSORY_STAT_ETHER_DEFENSE 0x800
#define MENU_ACCESSORY_STAT_HIT_PERCENT 0x400
#define MENU_ACCESSORY_STAT_EVADE_PERCENT 0x200
#define MENU_ACCESSORY_STAT_DEFENSE_FLAT 0x100

void MenuBuildDressingRoomRowPrims(u8, u8, u8*, u32);
void MenuBuildDressingRoomRows(u8);

int MenuRunEquipMenu(u8 partySlot, u8 playOpenAnimation) {
    g_Menu->pStatPrims = HeapAlloc(sizeof(MenuStatPrims), 0);
    bzero(g_Menu->pStatPrims, sizeof(MenuStatPrims));
    g_Menu->pEquipmentPanel = HeapAlloc(sizeof(MenuEquipmentPanel), 0);
    bzero(g_Menu->pEquipmentPanel, sizeof(MenuEquipmentPanel));
    MenuLoadResourceSet(MENU_RESOURCE_SET_EQUIPMENT);
    MenuRunEquipScreen(partySlot, playOpenAnimation, 0);
    MenuLoadResourceSet(MENU_RESOURCE_SET_EQUIPMENT | MENU_PANEL_FREE_OFFSET);
    return 1;
}

void MenuInitializeCommandPanel(void) {
    MenuManager* pManager;
    int i;
    /* One variable for both the count and the inner POLY_G4 index below: it has
       to stay live across MenuCreateShoulderButtonUi so that it lands in a call-saved
       register, which is where retail keeps it. */
    int count;

    g_Menu->pCommandPanel = HeapAlloc(sizeof(MenuDressingRoomRowBlock), 0);
    bzero(g_Menu->pCommandPanel, sizeof(MenuDressingRoomRowBlock));
    MenuLoadResourceSet(MENU_RESOURCE_SET_COMMAND);
    MenuLoadStringsFromIds(2, g_Menu->commandHeadingStrings, g_MenuCommandHeadingStringIds, g_Menu->pManager->shouldRenderCommandHeadingStrings);
    MenuSetRowQuadVertices(2, g_Menu->commandHeadingStrings, g_MenuCommandHeadingStringIds, g_MenuPanelRowXOffsets, g_Menu->pManager->shouldRenderCommandHeadingStrings, 0, 0, 4);
    MenuInitializeWindow(2, 0x44, 0xA, 0xE4, 0xC4, 0, 1, MENU_OT_CONTENT, 0);
    g_Menu->pManager->playTimeDigitsActive = 0;
    g_Menu->pManager->shouldRenderWindow[1] = 0;
    pManager = g_Menu->pManager;
    i = 0;
    count = 0;
    for (; i < MAX_PARTY_MEMBERS; i++) {
        if (pManager->currentCharacterIDs[i] != CHARACTER_ID_NONE && (u8)(pManager->currentCharacterIDs[i] - CHARACTER_ID_CHUCHU) >= 2) {
            count++;
        }
    }
    if (count >= 2) {
        MenuCreateShoulderButtonUi(3, 0);
    } else {
        g_Menu->pManager->shoulderButtonUiActive = 0;
    }
    for (i = 0; i < MENU_DRESSING_ROOM_ROW_COUNT; i++) {
        for (count = 0; count < 2; count++) {
            SetPolyG4(&g_Menu->pCommandPanel->bars[i][count]);
            setRGB0(&g_Menu->pCommandPanel->bars[i][count], 0, 0xFF, 0);
            setRGB1(&g_Menu->pCommandPanel->bars[i][count], 0, 0xFF, 0);
            setRGB2(&g_Menu->pCommandPanel->bars[i][count], 0, 0, 0);
            setRGB3(&g_Menu->pCommandPanel->bars[i][count], 0, 0, 0);
        }
    }
}
void MenuFreeCommandPanel(void) {
    MenuFreeShoulderButtonUi();
    g_Menu->pManager->shouldRenderPanel[MENU_PANEL_COMMAND] = 0;
    MenuFreeWindow(2);
    MenuRenderFrame();
    MenuClearBytes(2, &g_Menu->pManager->shouldRenderPanel[4]);
    MenuLoadResourceSet(MENU_RESOURCE_SET_COMMAND | MENU_PANEL_FREE_OFFSET);
    HeapFree(g_Menu->pCommandPanel);
}
// Averages, over the seven use counts, how far the character in party slot `slot` is
// towards learning command `index` of its MenuCommandLearnTable.
u32 MenuGetCommandLearnPercent(u8 slot, u8 index) {
    int i;
    u32 total;
    u32 count;
    u32 pct;
    u32 weight;
    u32 value;
    MenuCommandLearnTable* pTables;
    MenuCommandLearnTable* pTable;

    total = 0;
    if (index >= MENU_COMMAND_HYPER_FIRST && (g_GameState.progressFlags & GAME_PROGRESS_HYPER_MODE) == 0) {
        return 0;
    }
    i = 0;
    count = 0;
    for (; i < 7; i++) {
        weight = g_GameState.characters[g_Menu->pManager->currentCharacterIDs[slot]].rowUseCounts[i];
        pTables = g_Menu->pCommandPanel->pStatTable;
        pTable = &pTables[g_Menu->pManager->currentCharacterIDs[slot]];
        value = pTable->values[index][i];
        if (weight != 0) {
            if (value != 0) {
                if (value != 0xFFFF) {
                    pct = weight * 100 / value;
                    if (pct >= 100) {
                        total += 100;
                    } else {
                        total += pct;
                    }
                }
                count++;
            }
        } else if (value != 0) {
            count++;
        }
    }
    if (count == 0) {
        return 0;
    }
    return total / count;
}

void MenuBuildDressingRoomRowPrims(u8 slot, u8 mode, u8* pWorkspace, u32 value) {
    u8 digitCodes[8];
    u8 text[8];
    RECT rect;
    u8 texId;
    s32 i;
    u32 tens;

    digitCodes[5] = 0;
    digitCodes[3] = 0;
    digitCodes[1] = 0;
    switch (mode) {
    case MENU_COMMAND_ROW_LEARNED:
        for (i = 0; i < MENU_DRESSING_ROOM_DIGIT_COUNT; i++) {
            texId = g_MenuRowDigitTextureIds[slot * MENU_DRESSING_ROOM_DIGIT_COUNT + i];
            if (texId != MENU_DIGIT_NONE) {
                g_Menu->pCommandPanel->digitPrimCount[slot] +=
                    MenuResourceBuildScaledPolys(g_Menu->resources, texId,
                        &g_Menu->pCommandPanel
                             ->digitPrims[slot][g_Menu->pCommandPanel->digitPrimCount[slot]][0],
                        g_Menu->renderContext, 0xD4 + i * 0x10, slot * FONT_LETTER_HEIGHT + 0x1F, 0x1000);
            }
        }
        g_Menu->pCommandPanel->rowRenderContext[slot] = g_Menu->renderContext;
        break;
    case MENU_COMMAND_ROW_LEARNING:
        if (value / 100 != 0) {
            digitCodes[0] = MENU_GLYPH_DIGIT_0 + 1;
            value -= 100;
        } else {
            digitCodes[0] = MENU_GLYPH_BLANK;
        }
        tens = value / 10;
        if (tens != 0 || digitCodes[0] != 0) {
            digitCodes[2] = tens + MENU_GLYPH_DIGIT_0;
            digitCodes[4] = value % 10 + MENU_GLYPH_DIGIT_0;
        } else {
            digitCodes[2] = MENU_GLYPH_BLANK;
            digitCodes[4] = MENU_GLYPH_BLANK;
        }
        SystemDecodeGlyphCodesN((u16*)digitCodes, text, 3);
        g_Menu->pCommandPanel->numberStrings[slot].width =
            SystemRenderStringEntry(text, pWorkspace, 0x24, 1);
        rect.x = 0x180 + (slot & 1) * 0x18;
        rect.y = 0x80 + (slot / 2) * FONT_LETTER_HEIGHT;
        rect.w = 0x28;
        rect.h = FONT_LETTER_HEIGHT;
        LoadImage(&rect, (u_long*)pWorkspace);
        DrawSync(0);
        (g_Menu->pCommandPanel->numberStrings[slot].polys + g_Menu->renderContext)->x0 = 0x10A;
        (g_Menu->pCommandPanel->numberStrings[slot].polys + g_Menu->renderContext)->y0 = slot * FONT_LETTER_HEIGHT + 0x1F;
        (g_Menu->pCommandPanel->numberStrings[slot].polys + g_Menu->renderContext)->x1 =
            0x10A + g_Menu->pCommandPanel->numberStrings[slot].width;
        (g_Menu->pCommandPanel->numberStrings[slot].polys + g_Menu->renderContext)->y1 = slot * FONT_LETTER_HEIGHT + 0x1F;
        (g_Menu->pCommandPanel->numberStrings[slot].polys + g_Menu->renderContext)->x2 = 0x10A;
        (g_Menu->pCommandPanel->numberStrings[slot].polys + g_Menu->renderContext)->y2 = slot * FONT_LETTER_HEIGHT + 0x2C;
        (g_Menu->pCommandPanel->numberStrings[slot].polys + g_Menu->renderContext)->x3 =
            0x10A + g_Menu->pCommandPanel->numberStrings[slot].width;
        (g_Menu->pCommandPanel->numberStrings[slot].polys + g_Menu->renderContext)->y3 = slot * FONT_LETTER_HEIGHT + 0x2C;
        /* The value becomes the bar's width in pixels (54 at 100). */
        value = (5400 * value) / 10000;
        MenuSetStringPrimitives(&g_Menu->pCommandPanel->numberStrings[slot], slot, 0x80, 0x82);
        (g_Menu->pCommandPanel->bars[slot] + g_Menu->renderContext)->x0 = 0xD4;
        (g_Menu->pCommandPanel->bars[slot] + g_Menu->renderContext)->y0 = slot * FONT_LETTER_HEIGHT + 0x23;
        (g_Menu->pCommandPanel->bars[slot] + g_Menu->renderContext)->x1 = 0xD4 + value;
        (g_Menu->pCommandPanel->bars[slot] + g_Menu->renderContext)->y1 = slot * FONT_LETTER_HEIGHT + 0x23;
        (g_Menu->pCommandPanel->bars[slot] + g_Menu->renderContext)->x2 = 0xD4;
        (g_Menu->pCommandPanel->bars[slot] + g_Menu->renderContext)->y2 = slot * FONT_LETTER_HEIGHT + 0x2B;
        (g_Menu->pCommandPanel->bars[slot] + g_Menu->renderContext)->x3 = 0xD4 + value;
        (g_Menu->pCommandPanel->bars[slot] + g_Menu->renderContext)->y3 = slot * FONT_LETTER_HEIGHT + 0x2B;
        g_Menu->pCommandPanel->barPrimIndex[slot] = g_Menu->renderContext;
        g_Menu->pCommandPanel->hasBar[slot] = 1;
        break;
    }
}

void MenuBuildDressingRoomRows(u8 slot) {
    RECT rect;
    u8 code[2];
    u8 text[8];
    u8* pWorkspace;
    u8 found;
    u8 mode;
    u8 draw;
    u16 hit;
    s32 top;
    u32 percent;
    s32 bottom;
    s32 i;
    u8 row;

    code[1] = 0;
    pWorkspace = HeapAlloc(MENU_STRING_IMAGE_BUFFER_SIZE, 0);
    i = 0;
    bottom = 0x2C;
    top = 0x1F;
    for (; i < MENU_DRESSING_ROOM_ROW_COUNT; i++) {
        g_Menu->pCommandPanel->hasBar[i] = 0;
        row = i;
        hit = MenuAndBitMaskMsbFirst(
            g_GameState.skillRows[g_Menu->pManager->currentCharacterIDs[slot]].commandMask, row);
        if (hit != 0) {
            draw = 1;
            mode = MENU_COMMAND_ROW_LEARNED;
            found = 1;
        } else {
            percent = MenuGetCommandLearnPercent(slot, row);
            if (percent >= MENU_STAT_PERCENT_BAR_MIN) {
                draw = 1;
                mode = MENU_COMMAND_ROW_LEARNING;
            } else {
                draw = 0;
                mode = MENU_COMMAND_ROW_HIDDEN;
            }
            /* After the inner if/else so that `found` only becomes live once `row`
               is dead: retail reuses $s0 for both. */
            found = 0;
        }
        if (draw != 0) {
            g_Menu->pCommandPanel->slotStrings[i].width =
                SystemRenderStringEntry(GetStringEntryFromBank(g_Menu->pManager->currentCharacterIDs[slot], i),
                    pWorkspace, 0x24, 0);
            if (i < MENU_COMMAND_HYPER_FIRST && found != 0) {
                code[0] = g_Menu->pDressingRoom->pCharacterSlots[g_Menu->pManager->currentCharacterIDs[slot]][i + 7].comboCost + MENU_GLYPH_DIGIT_0;
            } else {
                code[0] = 0xF;
            }
            SystemDecodeGlyphCodesN((u16*)code, text, 1);
            g_Menu->pCommandPanel->numberStrings[i].width =
                SystemRenderStringEntry(text, pWorkspace, 0x24, 1);
            rect.x = 0x180 + (i & 1) * 0x18;
            rect.y = 0x80 + (i / 2) * FONT_LETTER_HEIGHT;
            rect.w = 0x28;
            rect.h = FONT_LETTER_HEIGHT;
            LoadImage(&rect, (u_long*)pWorkspace);
            DrawSync(0);
            MenuSetStringPrimitives(&g_Menu->pCommandPanel->slotStrings[i], i, 0x80, 0x81);
            MenuSetStringPrimitives(&g_Menu->pCommandPanel->numberStrings[i], i, 0x80, 0x82);
            setXY4(&g_Menu->pCommandPanel->slotStrings[i].polys[g_Menu->renderContext],
                   0x5C, top, 0x5C + g_Menu->pCommandPanel->slotStrings[i].width, top,
                   0x5C, bottom, 0x5C + g_Menu->pCommandPanel->slotStrings[i].width, bottom);
            setXY4(&g_Menu->pCommandPanel->numberStrings[i].polys[g_Menu->renderContext],
                   0xC8, top, 0xC8 + g_Menu->pCommandPanel->numberStrings[i].width, top,
                   0xC8, bottom, 0xC8 + g_Menu->pCommandPanel->numberStrings[i].width, bottom);
            g_Menu->pCommandPanel->slotStrings[i].renderContext = g_Menu->renderContext;
            g_Menu->pCommandPanel->shouldRender[i] = 1;
        } else {
            g_Menu->pCommandPanel->shouldRender[i] = 0;
        }
        g_Menu->pCommandPanel->digitPrimCount[i] = 0;
        MenuBuildDressingRoomRowPrims(i, mode, pWorkspace, percent);
        bottom += FONT_LETTER_HEIGHT;
        top += FONT_LETTER_HEIGHT;
    }
    HeapFree(pWorkspace);
    MenuSetStringTexturePrims(&g_Menu->pCommandPanel->nameString, slot, 0, 2);
    g_Menu->pManager->shouldRenderPanel[MENU_PANEL_COMMAND] = 1;
}

u8 MenuRunCommandPanelLoop(u8 slot) {
    u8 active;
    u8 lastSlot;

    active = 1;
    lastSlot = 0xFF;
    if ((u8)(g_Menu->pManager->currentCharacterIDs[slot] - CHARACTER_ID_CHUCHU) < 2) {
        MenuPlaySoundEffect(MENU_SOUND_ERROR);
        return 1;
    }
    MenuInitializeCommandPanel();
    do {
        MenuRenderFrame();
        if (slot != lastSlot) {
            MenuBuildDressingRoomRows(slot);
            lastSlot = slot;
        }
        switch (g_Menu->input) {
        case MENU_INPUT_BACK:
            active = 0;
            break;
        case MENU_INPUT_NEXT:
            do {
                slot = MenuStepPartySlot(slot, MENU_STEP_NEXT, 0);
            } while ((u8)(g_Menu->pManager->currentCharacterIDs[slot] - CHARACTER_ID_CHUCHU) < 2);
            break;
        case MENU_INPUT_PREV:
            do {
                slot = MenuStepPartySlot(slot, MENU_STEP_PREV, 0);
            } while ((u8)(g_Menu->pManager->currentCharacterIDs[slot] - CHARACTER_ID_CHUCHU) < 2);
            break;
        }
    } while (active != 0);
    MenuFreeCommandPanel();
    return 1;
}

u8 MenuInitializeGearScreenBuffers(void) {
    u32 i;

    g_Menu->pGearWindowPrims = HeapAlloc(sizeof(MenuGearWindowPrims), 0);
    bzero(g_Menu->pGearWindowPrims, sizeof(MenuGearWindowPrims));
    g_Menu->pStatPrims = HeapAlloc(sizeof(MenuStatPrims), 0);
    bzero(g_Menu->pStatPrims, sizeof(MenuStatPrims));
    g_Menu->pEquipmentPanel = HeapAlloc(sizeof(MenuEquipmentPanel), 0);
    bzero(g_Menu->pEquipmentPanel, sizeof(MenuEquipmentPanel));
    MenuLoadResourceSet(MENU_RESOURCE_SET_EQUIPMENT);
    i = 0;
    while (1) {
        if (g_Menu->pManager->isGearScreenActive[i] != 0) {
            break;
        }
        i++;
    }
    MenuCreateShoulderButtonUi(0, 1);
    return i;
}
void MenuLoadGearChoiceStrings(u8 stringSet) {
    MenuLoadStringsFromIds(MENU_GEAR_CHOICE_STRING_COUNT, g_Menu->gearChoiceStrings, g_MenuGearChoiceStringIdSets + stringSet, g_Menu->pManager->shouldRenderGearChoiceStrings);
}
void MenuFreeGearScreenBuffers(void) {
    HeapFree(g_Menu->pGearWindowPrims);
    HeapFree(g_Menu->pStatPrims);
    HeapFree(g_Menu->pEquipmentPanel);
    MenuLoadResourceSet(MENU_RESOURCE_SET_EQUIPMENT | MENU_PANEL_FREE_OFFSET);
}
// The gear screen's loop: redraws when the selected party slot changes and runs
// the sub-menu choices (gear parts, engine, frame, ride on/off).
u8 MenuRunGearScreen(void) {
    u8 active;
    u8 lastSlot;
    u8 firstDraw;
    u8 stringSet;
    s32 slot;

    active = 1;
    slot = MenuStepPartySlot(slot, MENU_STEP_NEXT, 1);
    lastSlot = 0xF3;
    firstDraw = 1;
    g_Menu->subMenuChoice = 0;
    g_Menu->subMenuPrevChoice = MENU_CHOICE_NONE;
    slot = MenuInitializeGearScreenBuffers();
    while (active != 0) {
        MenuRenderFrame();
        if (slot != lastSlot) {
            MenuUpdateDressingRoomTotals(slot);
            MenuDrawGearScreen(slot, 1);
            lastSlot = slot;
            stringSet = (g_GameState.gearRide[slot] != 0) ? MENU_GEAR_CHOICE_STRING_COUNT : 0;
            MenuLoadGearChoiceStrings(stringSet);
            MenuSetRowQuadVertices(MENU_GEAR_CHOICE_STRING_COUNT, g_Menu->gearChoiceStrings, g_MenuGearChoiceStringIdSets + MENU_GEAR_CHOICE_STRING_COUNT, g_MenuGearChoiceRowXOffsets, g_Menu->pManager->shouldRenderGearChoiceStrings, 4, 7, 6);
            MenuSetRowQuadVertices(MENU_GEAR_CHOICE_STRING_COUNT, g_Menu->gearChoiceStrings, g_MenuGearChoiceStringIdSets + MENU_GEAR_CHOICE_STRING_COUNT, g_MenuGearChoiceRowXOffsets, g_Menu->pManager->shouldRenderGearChoiceStrings, 5, 7, 6);
            g_Menu->gearChoiceStrings[4].hasVertices = 1;
            g_Menu->gearChoiceStrings[5].hasVertices = 1;
            if (firstDraw != 0) {
                MenuStartOpenAnimation();
                firstDraw = 0;
                MenuTweenCharacterWindows(0, 0);
                MenuRevealSubMenuChoicePrims(0);
            }
        }
        if (g_Menu->subMenuChoice != g_Menu->subMenuPrevChoice) {
            MenuSetRowQuadVertices(4, g_Menu->gearChoiceStrings, g_MenuGearChoiceStringIdSets + MENU_GEAR_CHOICE_STRING_COUNT, g_MenuGearChoiceRowXOffsets + stringSet, g_Menu->pManager->shouldRenderGearChoiceStrings, g_Menu->subMenuChoice, 7, 0);
            MenuSetSubMenuChoicePrims(0);
            g_Menu->subMenuPrevChoice = g_Menu->subMenuChoice;
        }
        switch (g_Menu->input) {
        case MENU_INPUT_CONFIRM:
            MenuHidePointerCursor();
            MenuClearBytes(4, g_Menu->pManager->shouldRenderGearChoiceStrings);
            g_Menu->pManager->shouldRenderGearWindow = 0;
            g_Menu->pManager->shouldRenderStatTable = 0;
            g_Menu->pManager->shouldRenderPanel[MENU_PANEL_EQUIPMENT] = 0;
            g_Menu->pManager->shouldRenderGearChoiceStrings[4] = 0;
            g_Menu->pManager->shouldRenderGearChoiceStrings[5] = 0;
            switch (g_Menu->subMenuChoice) {
            case MENU_GEAR_CHOICE_EQUIP:
                if (g_Menu->pManager->currentCharacterIDs[slot] != CHARACTER_ID_CHUCHU) {
                    g_Menu->pManager->shouldRenderSubmenuStrings = 0;
                    MenuRunEquipScreen(slot, 0, 1);
                    MenuFreeEquipList();
                    MenuDrawStatTable(slot, 0, 0, 1);
                    MenuBuildEquipmentRows(slot, 0, 0, 1);
                    g_Menu->pManager->shouldRenderSubmenuStrings = 1;
                } else {
                    MenuPlaySoundEffect(MENU_SOUND_ERROR);
                }
                lastSlot = 0xFF;
                break;
            case MENU_GEAR_CHOICE_ABILITY:
                if (g_Menu->pManager->currentCharacterIDs[slot] != CHARACTER_ID_CHUCHU) {
                    MenuRunAbilityScreen(slot, 0, MENU_ABILITY_LIST_GEAR);
                    MenuFreeAbilityPanel(MENU_ABILITY_LIST_GEAR);
                } else {
                    MenuPlaySoundEffect(MENU_SOUND_ERROR);
                }
                lastSlot = 0xFF;
                break;
            case MENU_GEAR_CHOICE_FUEL_ABILITY:
                if (g_Menu->pManager->currentCharacterIDs[slot] != CHARACTER_ID_CHUCHU) {
                    MenuRunAbilityScreen(slot, 0, MENU_ABILITY_LIST_GEAR_FUEL);
                    MenuFreeAbilityPanel(MENU_ABILITY_LIST_GEAR_FUEL);
                } else {
                    MenuPlaySoundEffect(MENU_SOUND_ERROR);
                }
                lastSlot = 0xFF;
                break;
            case MENU_GEAR_CHOICE_RIDE:
                if (g_FieldGearToggleBlocked == 0) {
                    if (g_GameState.gearRide[slot] != 0) {
                        g_GameState.gearRide[slot] = 0;
                        stringSet = 0;
                    } else if (g_GameState.characters[g_Menu->pManager->currentCharacterIDs[slot]].gearId != GEAR_ID_NONE) {
                        stringSet = MENU_GEAR_CHOICE_STRING_COUNT;
                        g_GameState.gearRide[slot] = 1;
                    }
                    MenuSetGearWindowQuads(slot, 1, g_GameState.gearRide[slot]);
                } else {
                    MenuPlaySoundEffect(MENU_SOUND_ERROR);
                }
                lastSlot = 0xFF;
                break;
            }
            g_Menu->pManager->shouldRenderGearChoiceStrings[4] = 1;
            g_Menu->pManager->shouldRenderGearChoiceStrings[5] = 1;
            MenuLoadStringsFromIds(MENU_GEAR_CHOICE_STRING_COUNT, g_Menu->gearChoiceStrings, g_MenuGearChoiceStringIdSets + stringSet, g_Menu->pManager->shouldRenderGearChoiceStrings);
            g_Menu->pManager->shouldRenderGearWindow = 1;
            g_Menu->pManager->shouldRenderStatTable = 1;
            g_Menu->pManager->shouldRenderPanel[MENU_PANEL_EQUIPMENT] = 1;
            MenuMovePointerCursor(g_Menu->subMenuChoice + MENU_CURSOR_SUBMENU_FIRST, 1);
            g_Menu->pManager->shouldRenderPointerCursor = 1;
            g_Menu->subMenuPrevChoice = MENU_CHOICE_NONE;
            MenuCreateShoulderButtonUi(0, 1);
            break;
        case MENU_INPUT_BACK:
            active = 0;
            break;
        case MENU_INPUT_DOWN:
            if (g_Menu->subMenuChoice != 0) {
                g_Menu->subMenuChoice--;
            } else {
                g_Menu->subMenuChoice = g_Menu->subMenuNumChoices + 0xFF;
            }
            break;
        case MENU_INPUT_UP:
            if (++g_Menu->subMenuChoice >= g_Menu->subMenuNumChoices) {
                g_Menu->subMenuChoice = 0;
            }
            break;
        case MENU_INPUT_NEXT:
            slot = MenuStepPartySlot(slot, MENU_STEP_NEXT, 1);
            g_Menu->subMenuPrevChoice = MENU_CHOICE_NONE;
            break;
        case MENU_INPUT_PREV:
            slot = MenuStepPartySlot(slot, MENU_STEP_PREV, 1);
            g_Menu->subMenuPrevChoice = MENU_CHOICE_NONE;
            break;
        }
    }
    MenuClearBytes(MENU_GEAR_CHOICE_STRING_COUNT, g_Menu->pManager->shouldRenderGearChoiceStrings);
    g_Menu->pManager->shouldRenderPointerCursor = 0;
    g_Menu->pManager->unk3 = 0;
    return 1;
}

void MenuInitializeCharacterScreenBuffers(void) {
    MenuLoadSubMenuChoiceStrings(1);
    g_Menu->pGearWindowPrims = HeapAlloc(sizeof(MenuGearWindowPrims), 0);
    bzero(g_Menu->pGearWindowPrims, sizeof(MenuGearWindowPrims));
    g_Menu->pStatPrims = HeapAlloc(sizeof(MenuStatPrims), 0);
    bzero(g_Menu->pStatPrims, sizeof(MenuStatPrims));
    g_Menu->pEquipmentPanel = HeapAlloc(sizeof(MenuEquipmentPanel), 0);
    bzero(g_Menu->pEquipmentPanel, sizeof(MenuEquipmentPanel));
    MenuLoadResourceSet(MENU_RESOURCE_SET_EQUIPMENT);
    MenuCreateShoulderButtonUi(0, 0);
}
void MenuFreeCharacterScreenBuffers(void) {
    HeapFree(g_Menu->pGearWindowPrims);
    HeapFree(g_Menu->pStatPrims);
    HeapFree(g_Menu->pEquipmentPanel);
    MenuLoadResourceSet(MENU_RESOURCE_SET_EQUIPMENT | MENU_PANEL_FREE_OFFSET);
}
u8 MenuRunCharacterDressingRoomLoop(void) {
    u8 active;
    u8 lastSlot;
    u8 firstDraw;
    u8 drawSlot;
    s32 slot;
    s32 i;

    active = 1;
    lastSlot = 0xF3;
    firstDraw = 1;
    slot = g_Menu->characterSlot;
    g_Menu->subMenuChoice = MENU_CHARACTER_CHOICE_COMMAND;
    g_Menu->subMenuPrevChoice = MENU_CHOICE_NONE;
    MenuInitializeCharacterScreenBuffers();
    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (g_Menu->pManager->currentCharacterIDs[i] != CHARACTER_ID_NONE) {
            slot = i;
            break;
        }
    }
    while (active != 0) {
        MenuRenderFrame();
        if (slot != lastSlot) {
            MenuApplyEquippedItemBonuses(g_Menu->pDressingRoom, g_Menu->pManager->currentCharacterIDs[slot]);
            drawSlot = slot;
            MenuComputeCharacterStats(g_Menu->pDressingRoom, g_Menu->pManager->currentCharacterIDs[slot]);
            lastSlot = drawSlot;
            MenuDrawGearScreen(lastSlot, 0);
            if (firstDraw != 0) {
                MenuStartOpenAnimation();
                firstDraw = 0;
                MenuTweenCharacterWindows(0, 0);
                MenuRevealSubMenuChoicePrims(0);
            }
        }
        if (g_Menu->subMenuChoice != g_Menu->subMenuPrevChoice) {
            MenuSetSubMenuChoiceStringVertices();
            MenuSetSubMenuChoicePrims(0);
            g_Menu->subMenuPrevChoice = g_Menu->subMenuChoice;
        }
        switch (g_Menu->input) {
        case MENU_INPUT_CONFIRM:
            MenuHidePointerCursor();
            MenuClearSubMenuChoiceFlags();
            g_Menu->pManager->shouldRenderGearWindow = 0;
            g_Menu->pManager->shouldRenderStatTable = 0;
            g_Menu->pManager->shouldRenderPanel[MENU_PANEL_EQUIPMENT] = 0;
            switch (g_Menu->subMenuChoice) {
            case MENU_CHARACTER_CHOICE_EQUIP:
                lastSlot = slot;
                g_Menu->pManager->shouldRenderSubmenuStrings = 0;
                MenuRunEquipScreen(lastSlot, 0, 0);
                MenuFreeEquipList();
                MenuDrawStatTable(lastSlot, 0, 0, 0);
                MenuBuildEquipmentRows(lastSlot, 0, 0, 0);
                g_Menu->pManager->shouldRenderSubmenuStrings = 1;
                lastSlot = 0xFF;
                break;
            case MENU_CHARACTER_CHOICE_ABILITY:
                MenuRunAbilityScreen(slot, 0, MENU_ABILITY_LIST_CHARACTER);
                MenuFreeAbilityPanel(MENU_ABILITY_LIST_CHARACTER);
                lastSlot = 0xFF;
                break;
            case MENU_CHARACTER_CHOICE_COMMAND:
                MenuRunCommandPanelLoop(slot);
                break;
            }
            MenuLoadSubMenuChoiceStrings(1);
            g_Menu->pManager->shouldRenderGearWindow = 1;
            g_Menu->pManager->shouldRenderStatTable = 1;
            g_Menu->pManager->shouldRenderPanel[MENU_PANEL_EQUIPMENT] = 1;
            MenuMovePointerCursor(g_Menu->subMenuChoice + MENU_CURSOR_SUBMENU_FIRST, 1);
            g_Menu->pManager->shouldRenderPointerCursor = 1;
            g_Menu->subMenuPrevChoice = MENU_CHOICE_NONE;
            MenuCreateShoulderButtonUi(0, 0);
            break;
        case MENU_INPUT_BACK:
            active = 0;
            break;
        case MENU_INPUT_DOWN:
            if (g_Menu->subMenuChoice != 0) {
                g_Menu->subMenuChoice--;
            } else {
                g_Menu->subMenuChoice = g_Menu->subMenuNumChoices + 0xFF;
            }
            break;
        case MENU_INPUT_UP:
            if (++g_Menu->subMenuChoice >= g_Menu->subMenuNumChoices) {
                g_Menu->subMenuChoice = 0;
            }
            break;
        case MENU_INPUT_NEXT:
            slot = MenuStepPartySlot(slot, MENU_STEP_NEXT, 0);
            break;
        case MENU_INPUT_PREV:
            slot = MenuStepPartySlot(slot, MENU_STEP_PREV, 0);
            break;
        }
    }
    MenuLoadSubMenuChoiceStrings(0);
    g_Menu->pManager->shouldRenderPointerCursor = 0;
    g_Menu->pManager->unk3 = 0;
    return 1;
}

void MenuFreeSubMenuPanels(u8 choiceBase) {
    switch (g_Menu->mainMenuChoice + choiceBase) {
    case 0:
    case 7:
    case 9:
        break;
    case 1:
    case 8:
        MenuShutdown();
        break;
    case 2:
        g_Menu->pManager->shouldRenderGearWindow = 0;
        g_Menu->pManager->shouldRenderStatTable = 0;
        g_Menu->pManager->shouldRenderPanel[MENU_PANEL_EQUIPMENT] = 0;
        MenuFreeGearScreenBuffers();
        break;
    case 3:
        MenuFreeAbilityPanel(MENU_ABILITY_LIST_CHARACTER);
        break;
    case 4:
        MenuFreeItemPanel();
        break;
    case 5:
        MenuFreeEquipList();
        MenuFreeEquipMenu();
        break;
    case 6:
        g_Menu->pManager->shouldRenderGearWindow = 0;
        g_Menu->pManager->shouldRenderStatTable = 0;
        g_Menu->pManager->shouldRenderPanel[MENU_PANEL_EQUIPMENT] = 0;
        MenuClearSubMenuChoiceFlags();
        MenuFreeCharacterScreenBuffers();
        break;
    }
}
// Uses item `itemIndex` on character `charIndex`: heals hp/mp, adds the permanent stat gains.
// Returns nonzero when the item restores hp and/or mp and everything it restores was already full.
s32 MenuUseItemOnCharacter(MenuDressingRoom* pDressingRoom, u8 charIndex, u8 itemIndex) {
    MenuShopItem* pItem;
    GameCharacter* pChar;
    s32 mpGain;
    u8 hpFull;
    u8 mpFull;
    s32 hpScale;

    hpFull = 0;
    mpFull = 0;
    pChar = &g_GameState.characters[charIndex];
    pItem = pDressingRoom->pItemsData;
    pItem = pItem + itemIndex;
    mpGain = 10;
    if (pItem->effectFlags & MENU_ITEM_EFFECT_HP) {
        if (pChar->hp == pChar->maxHp) {
            hpFull = 1;
        } else {
            hpScale = 50;
            pChar->hp += pItem->amount * hpScale;
        }
    }
    if (pItem->effectFlags & MENU_ITEM_EFFECT_MP) {
        if (pChar->mp == pChar->maxMp) {
            mpFull = 1;
        } else {
            pChar->mp += mpGain * pItem->amount;
        }
    }
    if (pChar->hp > pChar->maxHp) {
        pChar->hp = pChar->maxHp;
    }
    if (pChar->mp > pChar->maxMp) {
        pChar->mp = pChar->maxMp;
    }
    if (pItem->effectFlags & MENU_ITEM_EFFECT_STATS) {
        if (pItem->statFlags & MENU_ITEM_STAT_ATTACK) {
            pChar->attack += pItem->amount;
        }
        if (pItem->statFlags & MENU_ITEM_STAT_DEFENSE) {
            pChar->defense += pItem->amount;
        }
        if (pItem->statFlags & MENU_ITEM_STAT_ETHER) {
            pChar->ether += pItem->amount;
        }
        if (pItem->statFlags & MENU_ITEM_STAT_ETHER_DEFENSE) {
            pChar->etherDefense += pItem->amount;
        }
        if (pItem->statFlags & MENU_ITEM_STAT_MAX_HP) {
            pChar->maxHp += pItem->amount;
        }
        if (pItem->statFlags & MENU_ITEM_STAT_MAX_MP) {
            pChar->maxMp += pItem->amount;
        }
        if (pChar->attack > MENU_CHARACTER_BASE_MAX) {
            pChar->attack = MENU_CHARACTER_BASE_MAX;
        }
        if (pChar->defense > MENU_CHARACTER_BASE_MAX) {
            pChar->defense = MENU_CHARACTER_BASE_MAX;
        }
        if (pChar->ether > MENU_CHARACTER_BASE_MAX) {
            pChar->ether = MENU_CHARACTER_BASE_MAX;
        }
        if (pChar->etherDefense > MENU_CHARACTER_BASE_MAX) {
            pChar->etherDefense = MENU_CHARACTER_BASE_MAX;
        }
        if (pChar->maxHp > MENU_CHARACTER_HP_MAX) {
            pChar->maxHp = MENU_CHARACTER_HP_MAX;
        }
        if (pChar->maxMp > MENU_CHARACTER_MP_MAX) {
            pChar->maxMp = MENU_CHARACTER_MP_MAX;
        }
    }
    if (pItem->effectFlags & MENU_ITEM_EFFECT_WEIGHT) {
        if (pItem->statFlags & MENU_ITEM_STAT_WEIGHT_GAIN) {
            pChar->weightBonus += (u8)pItem->statFlags;
            if (pChar->weightBonus > MENU_CHARACTER_BASE_MAX) {
                pChar->weightBonus = MENU_CHARACTER_BASE_MAX;
            }
        } else if (pChar->weightBonus < (pItem->statFlags & 0xFF)) {
            pChar->weightBonus = 0;
        } else {
            pChar->weightBonus -= (u8)pItem->statFlags;
        }
    }
    if (pItem->effectFlags & MENU_ITEM_EFFECT_SPECIAL) {
        switch (pItem->amount) {
        case MENU_ITEM_SPECIAL_FILL_INVENTORY:
            MenuFillInventoryTables();
            break;
        case MENU_ITEM_SPECIAL_RESET_SKILLS:
            MenuResetConditionMasks();
            break;
        }
    }
    if ((pItem->effectFlags & MENU_ITEM_EFFECT_HP) && (pItem->effectFlags & MENU_ITEM_EFFECT_MP)) {
        if (hpFull && mpFull) {
            return 1;
        }
        return 0;
    }
    if (pItem->effectFlags & MENU_ITEM_EFFECT_HP) {
        return hpFull;
    }
    if (pItem->effectFlags & MENU_ITEM_EFFECT_MP) {
        return mpFull;
    }
    return 0;
}
void MenuApplyAbilityHeal(MenuDressingRoom* pDressingRoom, u8 charIndex, u8 targetIndex, u8 slotIndex, u8 isGear) {
    GameCharacter* pChar;
    GameCharacter* pTarget;
    ActionRow* pSlots;
    GameGear* pGear;
    u32 value;

    pChar = &g_GameState.characters[charIndex];
    pTarget = &g_GameState.characters[targetIndex];
    pGear = &g_GameState.gears[g_GameState.characters[charIndex].gearId];
    if (isGear == 0) {
        pSlots = pDressingRoom->pCharacterSlots[charIndex];
        pSlots = &pSlots[slotIndex];
        value = pChar->ether * pSlots->power;
        pTarget->hp = pTarget->hp + value;
        if (pTarget->hp > pTarget->maxHp) {
            pTarget->hp = pTarget->maxHp;
        }
    } else {
        pGear->hp += pGear->maxHp / 10;
        if (pGear->maxHp < pGear->hp) {
            pGear->hp = pGear->maxHp;
        }
    }
}
void MenuApplyEquippedItemBonuses(MenuDressingRoom* pDressingRoom, u8 charIndex) {
    GameCharacter* pChar;
    MenuShopAccessory* pAccessory;
    MenuShopWeapon* pWeapon;
    u8 value;
    u8 i;

    pChar = &g_GameState.characters[charIndex];
    pChar->defenseFromAccessories = 0;
    pChar->accessoryEffectFlags5 = 0;
    pChar->attackFromEquipment = 0;
    pChar->defenseFromEquipment = 0;
    pChar->agilityFromEquipment = 0;
    pChar->etherFromEquipment = 0;
    pChar->etherDefenseFromEquipment = 0;
    pChar->hitPercentageFromEquipment = 0;
    pChar->evadePercentageFromEquipment = 0;
    pChar->hpBonusTwentieths = 0;
    pChar->mpBonusTwentieths = 0;
    pChar->accessoryEffectFlags1 = 0;
    pChar->accessoryEffectFlags2 = 0;
    pChar->accessoryEffectFlags3 = 0;
    pChar->accessoryEffectFlags4 = 0;
    pChar->accessoryEffectFlags7 = 0;
    pChar->accessoryEffectFlags10 = 0;

    for (i = 0; i < MENU_ACCESSORY_SLOT_COUNT; i++) {
        /* Retail adds the index into the base in place (addu a2,a2,v0), which
           only a separate copy of the base reproduces. */
        pAccessory = pDressingRoom->pAccessoriesData;
        pAccessory += pChar->accessorySlots[i];
        pChar->defenseFromAccessories += pAccessory->defense;
        switch (pAccessory->effectType) {
        case 1:
            pChar->accessoryEffectFlags1 |= pAccessory->effectFlags;
            break;
        case 2:
            pChar->accessoryEffectFlags2 |= pAccessory->effectFlags;
            break;
        case 3:
            pChar->accessoryEffectFlags3 |= pAccessory->effectFlags;
            break;
        case 4:
            pChar->accessoryEffectFlags4 |= pAccessory->effectFlags;
            break;
        case 7:
            pChar->accessoryEffectFlags7 |= pAccessory->effectFlags;
            break;
        case 5:
            pChar->accessoryEffectFlags5 |= pAccessory->effectFlags;
            break;
        case 8:
        case 9:
            pChar->hpBonusTwentieths += pAccessory->effectFlags;
            break;
        case 10:
            pChar->accessoryEffectFlags10 += pAccessory->effectFlags;
            break;
        }
        /* Retail keeps the byte at 0xC in one register across the eight bit
           tests, and adds it as the left operand, so spell it that way. The
           halfword view below is load-bearing: retail tests the flags through
           the lh/lhu at 0xC (the 0x8000 test even through an s16 load), and
           plain `pAccessory->statFlags & 0x80` bit tests are 97.09%. */
        value = pAccessory->effectAmount;
        if (*(s16*)&pAccessory->effectAmount & MENU_ACCESSORY_STAT_ATTACK) {
            pChar->attackFromEquipment = value + pChar->attackFromEquipment;
        }
        if (*(u16*)&pAccessory->effectAmount & MENU_ACCESSORY_STAT_DEFENSE) {
            pChar->defenseFromEquipment = value + pChar->defenseFromEquipment;
        }
        if (*(u16*)&pAccessory->effectAmount & MENU_ACCESSORY_STAT_AGILITY) {
            pChar->agilityFromEquipment = value + pChar->agilityFromEquipment;
        }
        if (*(u16*)&pAccessory->effectAmount & MENU_ACCESSORY_STAT_ETHER) {
            pChar->etherFromEquipment = value + pChar->etherFromEquipment;
        }
        if (*(u16*)&pAccessory->effectAmount & MENU_ACCESSORY_STAT_ETHER_DEFENSE) {
            pChar->etherDefenseFromEquipment = value + pChar->etherDefenseFromEquipment;
        }
        if (*(u16*)&pAccessory->effectAmount & MENU_ACCESSORY_STAT_HIT_PERCENT) {
            pChar->hitPercentageFromEquipment = value + pChar->hitPercentageFromEquipment;
        }
        if (*(u16*)&pAccessory->effectAmount & MENU_ACCESSORY_STAT_EVADE_PERCENT) {
            pChar->evadePercentageFromEquipment = value + pChar->evadePercentageFromEquipment;
        }
        if (*(u16*)&pAccessory->effectAmount & MENU_ACCESSORY_STAT_DEFENSE_FLAT) {
            pChar->defenseFromAccessories = value + pChar->defenseFromAccessories;
        }
    }

    pWeapon = pDressingRoom->pWeaponsData;
    pWeapon += pChar->weaponId[0];
    pChar->weaponData[0].attack = pWeapon->attack;
    pChar->weaponData[0].flags = pWeapon->slotFlags;
    pChar->weaponData[0].chance = pWeapon->chance;
    pChar->weaponData[0].conditionKind = pWeapon->conditionKind;
    if (pChar->characterId == CHARACTER_ID_BILLY) {
        pWeapon = pDressingRoom->pWeaponsData;
        pWeapon += pChar->extraWeaponIds[0];
        pChar->weaponData[0].attack = pWeapon->attack;
        pChar->weaponData[0].flags = pWeapon->slotFlags;
        pChar->weaponData[0].chance = pWeapon->chance;
        pChar->weaponData[0].conditionKind = pWeapon->conditionKind;
        pWeapon = pDressingRoom->pWeaponsData;
        pWeapon += pChar->extraWeaponIds[3];
        pChar->weaponData[3].attack = pWeapon->attack;
        pChar->weaponData[3].flags = pWeapon->slotFlags;
        pChar->weaponData[3].chance = pWeapon->chance;
        pChar->weaponData[3].conditionKind = pWeapon->conditionKind;
    }
    if (pChar->weaponData[0].conditionKind == MENU_WEAPON_CONDITION_EQUIP_FLAGS) {
        pChar->accessoryEffectFlags7 |= pChar->weaponData[0].flags;
    }
}

void MenuComputeCharacterStats(MenuDressingRoom* pDressingRoom, u8 charIndex) {
    GameCharacter* pChar;

    pChar = &g_GameState.characters[charIndex];
    if (pChar->characterId == CHARACTER_ID_BILLY) {
        pDressingRoom->statValues[0] = (pChar->weaponData[0].attack + pChar->weaponData[3].attack) * 6 / 10;
    } else {
        pDressingRoom->statValues[0] = pChar->attack + pChar->attackFromEquipment + pChar->weaponData[0].attack;
    }
    pDressingRoom->statValues[1] = pChar->hitPercentage + pChar->hitPercentageFromEquipment;
    pDressingRoom->statValues[2] = pChar->defense + pChar->defenseFromEquipment + pChar->defenseFromAccessories;
    pDressingRoom->statValues[3] = pChar->evadePercentage + pChar->evadePercentageFromEquipment;
    pDressingRoom->statValues[4] = pChar->ether + pChar->etherFromEquipment;
    pDressingRoom->statValues[5] = pChar->etherDefense + pChar->etherDefenseFromEquipment;
    pDressingRoom->statValues[6] = pChar->agility + pChar->agilityFromEquipment;
    if (pDressingRoom->statValues[0] > MENU_STAT_MAX) {
        pDressingRoom->statValues[0] = MENU_STAT_MAX;
    }
    if (pDressingRoom->statValues[1] > MENU_STAT_PERCENT_MAX) {
        pDressingRoom->statValues[1] = MENU_STAT_PERCENT_MAX;
    }
    if (pDressingRoom->statValues[2] > MENU_STAT_MAX) {
        pDressingRoom->statValues[2] = MENU_STAT_MAX;
    }
    if (pDressingRoom->statValues[3] > MENU_STAT_PERCENT_MAX) {
        pDressingRoom->statValues[3] = MENU_STAT_PERCENT_MAX;
    }
    if (pDressingRoom->statValues[4] > MENU_STAT_MAX) {
        pDressingRoom->statValues[4] = MENU_STAT_MAX;
    }
    if (pDressingRoom->statValues[5] > MENU_STAT_MAX) {
        pDressingRoom->statValues[5] = MENU_STAT_MAX;
    }
    if (pDressingRoom->statValues[6] > MENU_STAT_AGILITY_MAX) {
        pDressingRoom->statValues[6] = MENU_STAT_AGILITY_CAPPED;
    }
}

void MenuFillDressingRoomGearStats(MenuDressingRoom* pDressingRoom, u8 gearIndex) {
    GameCharacter* pChar;
    GameGear* pGear;
    s32 value;
    u32 pilotId;

    if (g_GameState.progressFlags & GAME_PROGRESS_EMERADA2_COPIED) {
        g_GearPilotIds[9] = CHARACTER_ID_EMERADA2;
    }
    if (gearIndex == MENU_GEAR_ID_CHUCHU) {
        g_GameState.gears[MENU_GEAR_ID_CHUCHU].hp = g_GameState.characters[CHARACTER_ID_CHUCHU].hp * 50;
        g_GameState.gears[MENU_GEAR_ID_CHUCHU].maxHp = g_GameState.characters[CHARACTER_ID_CHUCHU].maxHp * 50;
        g_GameState.gears[MENU_GEAR_ID_CHUCHU].engineOutput = g_GameState.characters[CHARACTER_ID_CHUCHU].attack + g_GameState.characters[CHARACTER_ID_CHUCHU].attackFromEquipment;
        g_GameState.gears[MENU_GEAR_ID_CHUCHU].baseDefense = (g_GameState.characters[CHARACTER_ID_CHUCHU].defense + g_GameState.characters[CHARACTER_ID_CHUCHU].defenseFromEquipment) * 12;
        g_GameState.gears[MENU_GEAR_ID_CHUCHU].baseEtherDefense = (g_GameState.characters[CHARACTER_ID_CHUCHU].etherDefense + g_GameState.characters[CHARACTER_ID_CHUCHU].etherDefenseFromEquipment) * 6;
        g_GameState.gears[MENU_GEAR_ID_CHUCHU].agility = g_GameState.characters[CHARACTER_ID_CHUCHU].agility + g_GameState.characters[CHARACTER_ID_CHUCHU].agilityFromEquipment;
    }
    pGear = &g_GameState.gears[gearIndex];
    pilotId = g_GearPilotIds[gearIndex];
    pDressingRoom->hp = pGear->hp;
    pDressingRoom->maxHp = pGear->maxHp;
    pDressingRoom->totalDefense = pGear->baseDefense + pGear->defenseFromEquipment;
    pChar = &g_GameState.characters[pilotId];
    pDressingRoom->totalEtherDefense = pChar->etherDefense + pChar->etherDefenseFromEquipment + pGear->etherDefenseFromEquipment + pGear->baseEtherDefense;
    pDressingRoom->totalWeight = pGear->weight + pGear->weightFromEquipment;
    pDressingRoom->unkAA = pGear->unk6A;
    pDressingRoom->fuel = pGear->fuel;
    pDressingRoom->maxFuel = pGear->maxFuel;
    value = pGear->engineOutput * (pGear->attackPower + pGear->accessoryBonuses[GEAR_ACCESSORY_BONUS_ATTACK]);
    if (gearIndex == 5 || gearIndex == 13) {
        pDressingRoom->totalAttack = (pGear->weaponData[0].attack + pGear->weaponData[2].attack) * 6 / 10 + value;
    } else {
        pDressingRoom->totalAttack = pGear->weaponData[0].attack + value;
    }
    pDressingRoom->totalResponsiveness = pGear->responsivenessFromFrame + pGear->responsivenessFromEquipment;
    pDressingRoom->totalAgility = pGear->agility - pGear->weightPenalty;
    pDressingRoom->totalEtherAmplification = pGear->etherAmplification + pGear->etherAmplificationFromEquipment;
    pDressingRoom->unkB5 = pGear->unk9D;
    pDressingRoom->guardReduction = pGear->guardReduction;
}
void MenuCopyGearEquipmentSlots(MenuDressingRoom* pDressingRoom, u8 gearId) {
    u8 i;

    MenuApplyGearAccessories(pDressingRoom, gearId);
    MenuApplyGearWeapons(pDressingRoom, gearId);
    switch (gearId) {
    case 0:
        for (i = 0; i < MENU_ACCESSORY_SLOT_COUNT; i++) {
            g_GameState.gears[1].accessorySlots[i] = g_GameState.gears[0].accessorySlots[i];
        }
        MenuApplyGearAccessories(pDressingRoom, 1);
        break;
    case 1:
        for (i = 0; i < MENU_ACCESSORY_SLOT_COUNT; i++) {
            g_GameState.gears[15].accessorySlots[i] = g_GameState.gears[1].accessorySlots[i];
        }
        MenuApplyGearAccessories(pDressingRoom, 15);
        break;
    case 2:
        for (i = 0; i < MENU_ACCESSORY_SLOT_COUNT; i++) {
            g_GameState.gears[10].accessorySlots[i] = g_GameState.gears[2].accessorySlots[i];
        }
        MenuApplyGearAccessories(pDressingRoom, 10);
        break;
    case 3:
        for (i = 0; i < MENU_ACCESSORY_SLOT_COUNT; i++) {
            g_GameState.gears[11].accessorySlots[i] = g_GameState.gears[3].accessorySlots[i];
        }
        MenuApplyGearAccessories(pDressingRoom, 11);
        break;
    case 4:
        for (i = 0; i < MENU_ACCESSORY_SLOT_COUNT; i++) {
            g_GameState.gears[12].accessorySlots[i] = g_GameState.gears[4].accessorySlots[i];
        }
        MenuApplyGearAccessories(pDressingRoom, 12);
        g_GameState.gears[12].weaponId[0] = g_GameState.gears[4].weaponId[0];
        MenuApplyGearWeapons(pDressingRoom, 12);
        break;
    case 5:
        for (i = 0; i < MENU_ACCESSORY_SLOT_COUNT; i++) {
            g_GameState.gears[13].accessorySlots[i] = g_GameState.gears[5].accessorySlots[i];
        }
        MenuApplyGearAccessories(pDressingRoom, 13);
        g_GameState.gears[13].weaponId[0] = g_GameState.gears[5].weaponId[0];
        g_GameState.gears[13].weaponId[3] = g_GameState.gears[5].weaponId[3];
        g_GameState.gears[13].extraWeaponIds[0] = g_GameState.gears[5].extraWeaponIds[0];
        g_GameState.gears[13].extraWeaponIds[3] = g_GameState.gears[5].extraWeaponIds[3];
        MenuApplyGearWeapons(pDressingRoom, 13);
        break;
    case 6:
        for (i = 0; i < MENU_ACCESSORY_SLOT_COUNT; i++) {
            g_GameState.gears[14].accessorySlots[i] = g_GameState.gears[6].accessorySlots[i];
        }
        MenuApplyGearAccessories(pDressingRoom, 14);
        break;
    }
}
void MenuRecalculateGearStats(MenuDressingRoom* pDressingRoom, u8 gearIndex) {
    MenuApplyGearFrame(pDressingRoom, gearIndex);
    MenuApplyGearEngine(pDressingRoom, gearIndex);
    MenuApplyGearArmor(pDressingRoom, gearIndex);
}

void MenuApplyGearFrame(MenuDressingRoom* pDressingRoom, u8 gearIndex) {
    GameGear* pGear;
    GearFrame* pFrame;
    u8 frameId;

    pGear = &g_GameState.gears[gearIndex];
    pFrame = pDressingRoom->pGearFrames;
    frameId = pGear->frameId;
    pFrame = &pFrame[frameId];

    pGear->hp = pFrame->hp;
    pGear->maxHp = pFrame->hp;
    pGear->agility = pFrame->agility;
    pGear->etherAmplification = pFrame->etherAmplification;
    pGear->unk9D = pFrame->unk16;
    pGear->responsivenessFromFrame = pFrame->responsiveness;
    if (pGear->maxHp < pGear->hp) {
        pGear->hp = pGear->maxHp;
    }
}

void MenuApplyGearArmor(MenuDressingRoom* pDressingRoom, u8 gearIndex) {
    GameGear* pGear;
    GearArmor* pArmorList;
    GearArmor* pArmor;

    pGear = &g_GameState.gears[gearIndex];
    pArmorList = pDressingRoom->pGearArmor;
    pArmor = &pArmorList[pGear->armorId];

    pGear->baseDefense = pArmor->baseDefense;
    pGear->baseEtherDefense = pArmor->baseEtherDefense;
}

void MenuApplyGearEngine(MenuDressingRoom* pDressingRoom, u8 gearIndex) {
    GameGear* pGear;
    GearEngine* pEngine;
    u16 fuel;
    u8 engineId;

    pGear = &g_GameState.gears[gearIndex];
    engineId = pGear->engineId;
    pEngine = pDressingRoom->pGearEngines;
    fuel = pGear->fuel;
    pEngine = &pEngine[engineId];

    pGear->maxFuel = pEngine->maxFuel;
    pGear->engineOutput = pEngine->powerOutput;
    pGear->unk3D = pEngine->unkD;
    pGear->unk3E = pEngine->attack;
    pGear->attack = pEngine->attack;

    if (pGear->maxFuel < fuel) {
        pGear->fuel = pGear->maxFuel;
    }
}
