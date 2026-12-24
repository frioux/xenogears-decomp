#include "common.h"

#include "main/game.h"
#include "psyq/libapi.h"
#include "system/memory.h"
#include "system/menu.h"
#include "menu/main.h"
#include "system/string.h"
#include "psyq/memory.h"

// One page of the inventory window: 8 row panels of MENU_INVENTORY_ROW_ITEM_COUNT items each.
#define MENU_INVENTORY_ROW_ITEM_COUNT 2
#define MENU_INVENTORY_PAGE_ITEM_COUNT 16
// String IDs per row panel of the character list.
#define MENU_CHARACTER_ROW_STRING_COUNT 6
// An ability column whose flags carry this can be used
#define MENU_ABILITY_COLUMN_USABLE 0x80
// MenuBuildEquipCandidateRows' page: 0 the weapons, 1..4 the ammo of that weapon slot,
// 5 the accessories
#define MENU_EQUIP_PAGE_WEAPON 0
#define MENU_EQUIP_PAGE_ACCESSORY 5
// Item rows of the equip list, and the equipment slots (weapon and accessories) it fills
#define MENU_EQUIP_LIST_ROW_COUNT 8
#define MENU_EQUIP_SLOT_COUNT 4
// prevRow/prevCol to force a redraw, and selectedSlot with no item picked up
#define MENU_INVENTORY_NONE 0xFF
// Weapon and accessory slots copied in and out of the equipment panel.
#define MENU_CHARACTER_WEAPON_SLOT_COUNT 5
#define MENU_GEAR_WEAPON_SLOT_COUNT 4
// Scratch buffer one rendered item name image is built in before LoadImage.
#define MENU_COLUMN_IMAGE_SIZE 0x618
// Row sprite records at the start of the ability panel; 0xE..0x1B is the shaded copy
// of the same rows that MenuSetAbilityPanelShading walks alongside them.
#define MENU_PANEL_ROW_STRING_COUNT 0xC
extern u8 g_MenuCharacterRowStringIds[][6]; // 6 u8 string IDs per panel
extern u16 g_MenuInventoryWindowHeight;
extern u8 g_DressingRoomItemIds[];
extern u8 g_DressingRoomItemQuantities[]; // one quantity per g_DressingRoomItemIds entry
extern s32 g_MenuInventoryRowCount;
extern u16 g_MenuInventoryScrollStep;
// One 16-bit column mask per character: column i of a character is drawn in the
// ink colour unless its bit is clear.
extern u16 g_MenuColumnShadeMasks[];
extern s32 g_MenuEquipmentSlotRowY[];
// The value rows of the two quad groups of the ability panel, one 0x38-byte array per
// group (14 columns each), right after g_MenuEquipmentSlotRowY's own 8 rows.
extern s32 g_MenuPanelValueQuadX[];
extern s32 g_MenuPanelValueQuadY[];

void MenuSwapInventoryItems(s32 index0, s32 index1);
u_char MenuEquipItemFromPanel(u_char partySlot, u_char equipSlot, u_char isExtraGroup, u_char isGear);
// misc10 defines slotIndex as u8; the call here passes the whole word.
void MenuApplyAbilityHeal(MenuDressingRoom* pDressingRoom, u8 charIndex, u8 targetIndex, s32 slotIndex, u8 isGear);

u8 MenuRunItemUseLoop(s32 topRow, s32 column) {
    MenuShopItem* pItem;
    MenuPointerCursors* pCursors;
    s32 i;
    u16 result;
    u32 paged;
    u8 refresh;
    u8 flags;
    s32 slot;
    u8 active;

    slot = g_Menu->characterSlot;
    g_MenuCharactersAllocated = 0;
    pItem = &g_Menu->pDressingRoom->pItemsData[g_GameState.itemIDs[topRow * MENU_INVENTORY_ROW_ITEM_COUNT + column]];
    result = 0;
    active = 1;
    refresh = 1;
    flags = pItem->displayFlags;
    if (flags & MENU_ITEM_DISPLAY_SHADED) {
        result = 1;
        if (flags & MENU_ITEM_DISPLAY_UNSHADED_IN_SHOP) {
            result = g_ShopIndex != 0;
        }
    }
    paged = pItem->flags & MENU_ITEM_FLAG_WHOLE_PARTY;
    if (result == 0) {
        return result;
    }
    MenuInitializeWindow(2, 0x10, 0xE, 0x90, 0xB0, 0, 0, MENU_OT_CONTENT, 0);
    while (active) {
        MenuRenderFrame();
        if (refresh) {
            refresh = 0;
            MenuBuildItemRows(topRow);
            MenuBuildItemPrims(column, topRow);
            MenuSetAllPrimsShadingMode(1);
            MenuBuildPartyCharacterPrims(0);
        }
        pCursors = g_Menu->pCursors;
        pCursors->shouldRender[2] = 0;
        pCursors->shouldRender[1] = 0;
        pCursors->shouldRender[0] = 0;
        result = 0;
        if (paged) {
            i = 0;
            while (1) {
                if (g_Menu->pManager->currentCharacterIDs[i] != CHARACTER_ID_NONE) {
                    result |= 1 << i;
                    g_Menu->pCursors->shouldRender[i] = 1;
                }
                i++;
                if (i >= MAX_PARTY_MEMBERS) {
                    break;
                }
            }
        } else {
            result = 1 << slot;
            g_Menu->pCursors->shouldRender[slot] = 1;
        }
        g_Menu->pManager->shouldRenderCursors = 1;
        if (g_GameState.itemQuantities[topRow * MENU_INVENTORY_ROW_ITEM_COUNT + column] == 0) {
            active = 0;
        }
        if (!active) {
            break;
        }
        switch (g_Menu->input) {
        case MENU_INPUT_CONFIRM:
            refresh = 0;
            for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
                if (MenuAndBitMaskLsbFirst(result, i) != 0) {
                    if (MenuUseItemOnCharacter(g_Menu->pDressingRoom, g_Menu->pManager->currentCharacterIDs[i],
                                      g_GameState.itemIDs[topRow * MENU_INVENTORY_ROW_ITEM_COUNT + column]) == 0) {
                        refresh |= 1;
                    }
                }
            }
            if (refresh) {
                MenuPlaySoundEffect(MENU_SOUND_ITEM_USED);
                if (--g_GameState.itemQuantities[topRow * MENU_INVENTORY_ROW_ITEM_COUNT + column] == 0) {
                    g_GameState.itemIDs[topRow * MENU_INVENTORY_ROW_ITEM_COUNT + column] = 0;
                }
                refresh = 1;
            } else {
                MenuPlaySoundEffect(MENU_SOUND_ERROR);
                refresh = 1;
            }
            break;
        case MENU_INPUT_BACK:
            active = 0;
            result = 0;
            break;
        case MENU_INPUT_DOWN:
            slot = MenuStepPartySlot(slot, MENU_STEP_NEXT, 0);
            break;
        case MENU_INPUT_UP:
            slot = MenuStepPartySlot(slot, MENU_STEP_PREV, 0);
            break;
        }
    }
    pCursors = g_Menu->pCursors;
    pCursors->shouldRender[2] = 0;
    pCursors->shouldRender[1] = 0;
    pCursors->shouldRender[0] = 0;
    MenuSetAllPrimsShadingMode(0);
    g_Menu->pManager->shouldRenderCharacters = 0;
    MenuRenderFrame();
    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        HeapFree(g_Menu->currentCharacters[i]);
    }
    g_MenuCharactersAllocated = 0;
    MenuFreeWindow(2);
    return result;
}

void MenuSwapInventoryItems(s32 index0, s32 index1) {
    u_char tmp;

    tmp = g_GameState.itemIDs[index0];
    g_GameState.itemIDs[index0] = g_GameState.itemIDs[index1];
    g_GameState.itemIDs[index1] = tmp;
    tmp = g_GameState.itemQuantities[index0];
    g_GameState.itemQuantities[index0] = g_GameState.itemQuantities[index1];
    g_GameState.itemQuantities[index1] = tmp;
}

void MenuFitInventoryWindowToItems(void) {
    s32 index;
    s32 last;

    for (index = 0; index < MAX_INVENTORY_ITEMS; index++) {
        if (g_GameState.itemIDs[index] != 0) {
            last = index;
        }
    }

    if (last < MENU_INVENTORY_PAGE_ITEM_COUNT) {
        g_MenuInventoryWindowHeight = 0x74;
        g_MenuInventoryRowCount = 0;
        g_MenuInventoryScrollStep = 0;
    } else {
        s32 n = (last - MENU_INVENTORY_PAGE_ITEM_COUNT) / MENU_INVENTORY_ROW_ITEM_COUNT + 1;
        s32 q = 0x1068 / n;

        g_MenuInventoryWindowHeight = 0x4A;
        g_MenuInventoryRowCount = n;
        g_MenuInventoryScrollStep = q;
    }
}

s32 MenuRunItemMenu(void) {
    u8 active;
    u8 needsOpen;
    s32 row;
    s32 prevRow;
    s32 col;
    s32 prevCol;
    s32 selectedSlot;

    active = 1;
    needsOpen = 1;
    row = 0;
    prevRow = MENU_INVENTORY_NONE;
    col = 0;
    prevCol = MENU_INVENTORY_NONE;
    selectedSlot = MENU_INVENTORY_NONE;
    MenuInitializeItemPanel();
    MenuFitInventoryWindowToItems();
    MenuInitializeArrowCursor(0);
    MenuInitializeArrowCursor(1);
    while (active) {
        MenuRenderFrame();
        if (row != prevRow) {
            MenuBuildItemRows(row);
            MenuCreateScrollHandle(0xC, g_MenuInventoryScrollStep * row / 100 + 0x12, g_MenuInventoryWindowHeight);
            prevRow = row;
        }
        MenuBuildArrowCursorPrim(col, row, 0, 0);
        if (col != prevCol) {
            MenuBuildItemPrims(col, row);
            prevCol = col;
        }
        if (needsOpen) {
            MenuInitializeWindow(3, 0xC, 0xA, 0x124, 0x84, 0, 1, MENU_OT_CONTENT, 1);
            MenuInitializeWindow(4, 8, 0x8F, 0x130, 0x22, 0, 1, MENU_OT_CONTENT, 0);
            MenuStartOpenAnimation();
            needsOpen = 0;
            MenuTweenCharacterWindows(0, 0);
        }
        MenuBuildArrowCursorPrim(selectedSlot, row, 1, 1);
        switch (g_Menu->input) {
        case MENU_INPUT_CONFIRM:
            if (selectedSlot == MENU_INVENTORY_NONE) {
                selectedSlot = row * MENU_INVENTORY_ROW_ITEM_COUNT + col;
            } else {
                if (row * MENU_INVENTORY_ROW_ITEM_COUNT + col == selectedSlot) {
                    if (MenuRunItemUseLoop(row, col) != 0) {
                        prevRow = MENU_INVENTORY_NONE;
                        prevCol = MENU_INVENTORY_NONE;
                    }
                } else {
                    MenuSwapInventoryItems(row * MENU_INVENTORY_ROW_ITEM_COUNT + col, selectedSlot);
                    prevRow = MENU_INVENTORY_NONE;
                    prevCol = MENU_INVENTORY_NONE;
                }
                selectedSlot = MENU_INVENTORY_NONE;
            }
            break;
        case MENU_INPUT_BACK:
            if (selectedSlot == MENU_INVENTORY_NONE) {
                active = 0;
            } else {
                selectedSlot = MENU_INVENTORY_NONE;
            }
            break;
        case MENU_INPUT_DOWN:
            if (col + 2 >= MENU_INVENTORY_PAGE_ITEM_COUNT) {
                row++;
                if (row > g_MenuInventoryRowCount) {
                    row--;
                }
            } else {
                col = col + 2;
            }
            prevCol = MENU_INVENTORY_NONE;
            break;
        case MENU_INPUT_UP:
            if (col - 2 < 0) {
                row--;
                if (row < 0) {
                    row++;
                }
            } else {
                col = col - 2;
            }
            prevCol = MENU_INVENTORY_NONE;
            break;
        case MENU_INPUT_RIGHT:
            if (col + 1 >= MENU_INVENTORY_PAGE_ITEM_COUNT) {
                row++;
                if (row > g_MenuInventoryRowCount) {
                    row--;
                } else {
                    col = MENU_INVENTORY_PAGE_ITEM_COUNT - 2;
                }
            } else {
                col = col + 1;
            }
            prevCol = MENU_INVENTORY_NONE;
            break;
        case MENU_INPUT_LEFT:
            if (col - 1 < 0) {
                row--;
                if (row < 0) {
                    row++;
                } else {
                    col = 1;
                }
            } else {
                col = col - 1;
            }
            prevCol = MENU_INVENTORY_NONE;
            break;
        case MENU_INPUT_NEXT:
            row += MENU_INVENTORY_PAGE_ITEM_COUNT / MENU_INVENTORY_ROW_ITEM_COUNT;
            if (row > g_MenuInventoryRowCount) {
                row = g_MenuInventoryRowCount;
            }
            prevCol = MENU_INVENTORY_NONE;
            break;
        case MENU_INPUT_PREV:
            row -= MENU_INVENTORY_PAGE_ITEM_COUNT / MENU_INVENTORY_ROW_ITEM_COUNT;
            if (row < 0) {
                row = 0;
            }
            prevCol = MENU_INVENTORY_NONE;
            break;
        }
    }
    MenuHidePointerCursors();
    MenuFreeArrowCursor(0);
    MenuFreeArrowCursor(1);
    MenuClearBytes(8, g_Menu->pManager->shouldRenderItemRowStrings);
    return 1;
}

void MenuCreateAbilityPanel(u_char panelKind) {
    s32 kind;
    s32 index = 0;

    g_Menu->pAbilityPanel = HeapAlloc(sizeof(MenuAbilityPanel), 0);
    bzero(g_Menu->pAbilityPanel, sizeof(MenuAbilityPanel));
    switch (panelKind) {
    case MENU_ABILITY_LIST_CHARACTER:
        kind = 2;
        break;
    case MENU_ABILITY_LIST_GEAR:
        kind = 5;
        break;
    case MENU_ABILITY_LIST_GEAR_FUEL:
        kind = 6;
        index = 1;
        break;
    }
    MenuLoadStringsFromIds(MENU_ITEM_ROW_STRING_COUNT, g_Menu->itemRowStrings, g_MenuItemRowStringIds[index], g_Menu->pManager->shouldRenderItemRowStrings);
    MenuLoadResourceSet((u8)kind);
    MenuSetupPointerCursors(MENU_CURSORS_HIDDEN);
    MenuCreateShoulderButtonUi(2, panelKind);
}

void MenuFreeAbilityPanel(u_char panelKind) {
    s32 kind;

    MenuFreeWindow(3);
    MenuFreeWindow(4);
    MenuFreeWindow(5);
    MenuFreeWindow(6);
    MenuHidePointerCursors();
    g_Menu->pManager->shouldRenderPanel[MENU_PANEL_ABILITY] = 0;
    MenuRenderFrame();
    switch (panelKind & 0xFF) {
    case MENU_ABILITY_LIST_CHARACTER:
        kind = 2;
        break;
    case MENU_ABILITY_LIST_GEAR:
        kind = 5;
        break;
    case MENU_ABILITY_LIST_GEAR_FUEL:
        kind = 6;
        break;
    }
    MenuLoadResourceSet((kind | MENU_PANEL_FREE_OFFSET) & 0xFF);
    HeapFree(g_Menu->pAbilityPanel);
    g_Menu->pManager->playTimeDigitsActive = 1;
    g_Menu->pManager->shouldRenderWindow[1] = 1;
}
// One column of the ability panel is a heading string plus the value image the two
// decimal digits are rendered into; the last two columns carry the mp/fuel totals.
#define MENU_PANEL_MASKED_COLUMN_COUNT 0xC
// g_MenuEquipmentSlotRowY rows the two value quad groups are drawn at.
#define MENU_PANEL_VALUE_ROW_Y 8
// Rows of ActionRow a column's mp/fuel cost is read from.
#define MENU_PANEL_MP_DIGIT_COUNT 2
#define MENU_PANEL_FUEL_DIGIT_COUNT 5
// The panel's second sprite-record set: one value image per column, the tail of the
// same MenuString array as the column records.
#define MENU_PANEL_VALUE_STRING_COUNT 0x13
// One column's value image: a 0x28x0xD tile uploaded on a 0x18-pixel column pitch,
// one row of tiles per two columns.
#define MENU_VALUE_IMAGE_WIDTH 0x28
#define MENU_VALUE_IMAGE_HEIGHT 0xD
#define MENU_VALUE_IMAGE_COLUMN_PITCH 0x18
// Glyph codes SystemDecodeGlyphCodesN turns into texture tiles: '0'..'9' start at
// 0x10 and a suppressed (leading) digit is drawn as the blank glyph.

void MenuBuildAbilityList(u_char partySlot, u_char panelKind) {
    u8 digitCodes[0x10];
    u8 stringBuffer[0x10];
    RECT rect;
    s32 placeValues[5];
    s32 available;
    u8* pImage;
    u8 visible;
    u8 shade;
    u8 didRound;
    s32 count;
    s32 i;
    s32 j;
    s32 k;
    s32 digit;
    s32 value;
    s32 number;
    u8 row;

    row = 0;
    available = g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].mp;
    pImage = HeapAlloc(MENU_STRING_IMAGE_BUFFER_SIZE, 0);
    placeValues[0] = 1;
    placeValues[1] = 10;
    placeValues[2] = 100;
    placeValues[3] = 1000;
    placeValues[4] = 10000;
    for (i = 4; i >= 0; i--) {
        digitCodes[i * 2 + 1] = 0;
    }
    for (i = 0; i < MENU_PANEL_COLUMN_COUNT; i++) {
        bzero(digitCodes, 8);
        visible = 0;
        switch (panelKind) {
        case MENU_ABILITY_LIST_CHARACTER:
            if (MenuAndBitMaskMsbFirst(
                    g_GameState.skillRows[g_Menu->pManager->currentCharacterIDs[partySlot]].characterEtherMask,
                    i) != 0 ||
                i >= MENU_PANEL_MASKED_COLUMN_COUNT) {
                visible = 1;
            }
            break;
        case MENU_ABILITY_LIST_GEAR:
            if (MenuAndBitMaskMsbFirst(
                    g_GameState.skillRows[g_Menu->pManager->currentCharacterIDs[partySlot]].gearEtherMask, i) != 0 ||
                i >= MENU_PANEL_MASKED_COLUMN_COUNT) {
                visible = 1;
            }
            break;
        case MENU_ABILITY_LIST_GEAR_FUEL:
            if ((i & 1) == 0) {
                if (MenuAndBitMaskMsbFirst(
                        g_GameState.skillRows[g_Menu->pManager->currentCharacterIDs[partySlot]].statusFlags, i / 2) != 0 ||
                    i >= MENU_PANEL_MASKED_COLUMN_COUNT) {
                    visible = 1;
                }
            }
            break;
        }
        if (visible) {
            count = MENU_PANEL_MP_DIGIT_COUNT;
            if (i < MENU_PANEL_MASKED_COLUMN_COUNT) {
                switch (panelKind) {
                case MENU_ABILITY_LIST_CHARACTER:
                    g_Menu->pAbilityPanel->strings[i].width = SystemRenderStringEntry(
                        GetStringEntryFromBank14(g_Menu->pManager->currentCharacterIDs[partySlot] * 16 + i), pImage, 0x24, 0);
                    value = g_Menu->pDressingRoom->pCharacterSlots[g_Menu->pManager->currentCharacterIDs[partySlot]][i + MENU_CHARACTER_ABILITY_FIRST_ACTION].mpCost;
                    break;
                case MENU_ABILITY_LIST_GEAR:
                    g_Menu->pAbilityPanel->strings[i].width = SystemRenderStringEntry(
                        GetStringEntryFromBank30(
                            g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].gearId * 16 + i),
                        pImage, 0x24, 0);
                    value = g_Menu->pDressingRoom->pGearBlocks[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].gearId][i + MENU_GEAR_ABILITY_FIRST_ACTION].mpCost;
                    break;
                case MENU_ABILITY_LIST_GEAR_FUEL:
                    g_Menu->pAbilityPanel->strings[i].width = SystemRenderStringEntry(
                        GetStringEntryFromBank34(
                            g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].gearId * 4 + i / 2),
                        pImage, 0x24, 0);
                    available = g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].gearId].fuel;
                    value = g_Menu->pDressingRoom->pGearBlocks[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].gearId][i / 2 + MENU_GEAR_FUEL_ABILITY_FIRST_ACTION].fuelCost;
                    count = 4;
                    break;
                }
            } else if (i == MENU_PANEL_MASKED_COLUMN_COUNT) {
                if (panelKind != MENU_ABILITY_LIST_GEAR_FUEL) {
                    value = g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].mp;
                } else {
                    row = 3;
                    value = g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].gearId].fuel;
                    count = MENU_PANEL_FUEL_DIGIT_COUNT;
                }
            } else {
                value = g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].maxMp;
            }
            number = value;
            didRound = 0;
            for (j = count - 1, k = 0; j > 0; k++, j--) {
                digit = number / placeValues[j];
                if (digit != 0 || didRound) {
                    digitCodes[k * 2] = digit + MENU_GLYPH_DIGIT_0;
                    didRound = 1;
                    number -= digit * placeValues[j];
                } else {
                    digitCodes[k * 2] = MENU_GLYPH_BLANK;
                }
            }
            digitCodes[k * 2] = (number % 10) + MENU_GLYPH_DIGIT_0;
            SystemDecodeGlyphCodesN((u16*)digitCodes, stringBuffer, count);
            ((MenuAbilityPanelRowStrings*)g_Menu->pAbilityPanel)->shadedRowStrings[i].width =
                SystemRenderStringEntry(stringBuffer, pImage, 0x24, 1);
            rect.x = (i & 1) * MENU_VALUE_IMAGE_COLUMN_PITCH + 0x180;
            rect.y = (i / 2) * MENU_VALUE_IMAGE_HEIGHT + 0x80;
            rect.w = MENU_VALUE_IMAGE_WIDTH;
            rect.h = MENU_VALUE_IMAGE_HEIGHT;
            LoadImage(&rect, pImage);
            DrawSync(0);
            shade = MENU_ABILITY_COLUMN_USABLE;
            if (i < MENU_PANEL_MASKED_COLUMN_COUNT) {
                switch (panelKind) {
                case MENU_ABILITY_LIST_CHARACTER:
                    if (MenuAndBitMaskLsbFirst(g_MenuColumnShadeMasks[g_Menu->pManager->currentCharacterIDs[partySlot]], i) != 0) {
                        if (available < value) {
                            shade = 0;
                        }
                    } else {
                        shade = 0;
                    }
                    break;
                case MENU_ABILITY_LIST_GEAR:
                    shade = 0;
                    break;
                case MENU_ABILITY_LIST_GEAR_FUEL:
                    if (i != 0 || available < value) {
                        shade = 0;
                    }
                    break;
                }
            }
            if (i < MENU_PANEL_MASKED_COLUMN_COUNT) {
                MenuSetStringPrimitives(&g_Menu->pAbilityPanel->strings[i], i, 0x80, shade | 1);
                MenuSetQuadVertices(g_Menu->pAbilityPanel->strings[i].vertices, (i % 2) * 0x88 + 0x24,
                                    (i / 2) * 0x10 + 0x12, g_Menu->pAbilityPanel->strings[i].width,
                                    MENU_VALUE_IMAGE_HEIGHT);
            }
            MenuSetStringPrimitives(&g_Menu->pAbilityPanel->strings[MENU_PANEL_VALUE_STRING + i], i, 0x80, shade | 2);
            MenuSetQuadVertices(
                g_Menu->pAbilityPanel->strings[MENU_PANEL_VALUE_STRING + i].vertices, g_MenuPanelValueQuadX[i],
                g_MenuPanelValueQuadY[i],
                ((MenuAbilityPanelRowStrings*)g_Menu->pAbilityPanel)->shadedRowStrings[i].width, MENU_VALUE_IMAGE_HEIGHT);
            g_Menu->pAbilityPanel->strings[i].renderContext = g_Menu->renderContext;
            ((MenuAbilityPanelRowStrings*)g_Menu->pAbilityPanel)->shadedRowStrings[i].renderContext = g_Menu->renderContext;
            g_Menu->pAbilityPanel->columnFlags[i] = shade | 1;
        } else {
            g_Menu->pAbilityPanel->columnFlags[i] = 0;
        }
    }
    HeapFree(pImage);
    MenuSetRowQuadVertices(MENU_ITEM_ROW_STRING_COUNT, g_Menu->itemRowStrings, g_MenuColumnRowStringIds,
                           g_MenuPanelRowXOffsets, g_Menu->pManager->shouldRenderItemRowStrings, 6, 1, row + 2);
    MenuSetRowQuadVertices(MENU_ITEM_ROW_STRING_COUNT, g_Menu->itemRowStrings, g_MenuColumnRowStringIds,
                           g_MenuPanelRowXOffsets, g_Menu->pManager->shouldRenderItemRowStrings, 7, 1, row + 2);
    MenuSetStringTexturePrims(&g_Menu->pAbilityPanel->strings[0x20], partySlot, panelKind, 1);
    g_Menu->pManager->shouldRenderPanel[MENU_PANEL_ABILITY] = 1;
}
// Shows the selected ability: renders its two description lines into a scratch buffer,
// uploads them, copies the selected column's name into MENU_PANEL_COLUMN_STRING and sets
// the row flags the prim adder in misc5 renders. panelKind (character / gear / gear fuel,
// two columns per ability) selects the string id base and the dressing room record block.
// column is s32, not u_char: the body masks it itself, and a u_char parameter makes cc1
// zero-extend it once more before the first use (483 insns against retail's 482).
void MenuBuildAbilityDescription(u_char partySlot, s32 column, u_char panelKind) {
    u8* pImage;
    ActionRow* pRecord;
    RECT rect;
    u_int flags;
    u16 stringId;
    u16 row;
    s32 i;

    switch (panelKind) {
    case MENU_ABILITY_LIST_CHARACTER:
        stringId = (g_Menu->pManager->currentCharacterIDs[partySlot] << 5) + (column & 0xFF) * 2;
        break;
    case MENU_ABILITY_LIST_GEAR:
        stringId = (g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].gearId << 5) + (column & 0xFF) * 2;
        break;
    case MENU_ABILITY_LIST_GEAR_FUEL:
        stringId = g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].gearId * 8 + (column & 0xFE);
        break;
    }
    if (g_Menu->pAbilityPanel->columnFlags[column & 0xFF] != 0) {
        pImage = HeapAlloc(MENU_COLUMN_IMAGE_SIZE, 0);
        bzero(pImage, MENU_COLUMN_IMAGE_SIZE);
        g_Menu->pAbilityPanel->strings[MENU_PANEL_DESCRIPTION_STRING].width =
            SystemRenderStringEntry(GetStringEntry(g_Menu->pAbilityPanel->pStringData, stringId), pImage, 0x39, 0);
        g_Menu->pAbilityPanel->strings[MENU_PANEL_DESCRIPTION_STRING + 1].width =
            SystemRenderStringEntry(GetStringEntry(g_Menu->pAbilityPanel->pStringData, stringId + 1), pImage, 0x39, 1);
        rect.x = 0x140;
        rect.y = 0x4E;
        rect.w = 0x3C;
        rect.h = 0xD;
        LoadImage(&rect, pImage);
        DrawSync(0);
        MenuSetStringPrimitives(&g_Menu->pAbilityPanel->strings[MENU_PANEL_DESCRIPTION_STRING], 0, 0, 0);
        MenuSetPolyFT4Rect(&g_Menu->pAbilityPanel->strings[MENU_PANEL_DESCRIPTION_STRING].polys[g_Menu->renderContext],
                               0x1C, 0x9E, 0, 0x4E,
                               g_Menu->pAbilityPanel->strings[MENU_PANEL_DESCRIPTION_STRING].width, 0xD);
        MenuSetQuadVertices(g_Menu->pAbilityPanel->strings[MENU_PANEL_DESCRIPTION_STRING].vertices, 0x1C, 0x9E,
                            g_Menu->pAbilityPanel->strings[MENU_PANEL_DESCRIPTION_STRING].width, 0xD);
        MenuSetStringPrimitives(&g_Menu->pAbilityPanel->strings[MENU_PANEL_DESCRIPTION_STRING + 1], 1, 0, 0);
        MenuSetPolyFT4Rect(&g_Menu->pAbilityPanel->strings[MENU_PANEL_DESCRIPTION_STRING + 1].polys[g_Menu->renderContext],
                               0x1C, 0xAE, 0, 0x4E,
                               g_Menu->pAbilityPanel->strings[MENU_PANEL_DESCRIPTION_STRING + 1].width, 0xD);
        MenuSetQuadVertices(g_Menu->pAbilityPanel->strings[MENU_PANEL_DESCRIPTION_STRING + 1].vertices, 0x1C, 0xAE,
                            g_Menu->pAbilityPanel->strings[MENU_PANEL_DESCRIPTION_STRING + 1].width, 0xD);
        HeapFree(pImage);
        memmove(&g_Menu->pAbilityPanel->strings[MENU_PANEL_COLUMN_STRING],
                &g_Menu->pAbilityPanel->strings[column & 0xFF], sizeof(MenuString));
        MenuSetQuadVertices(g_Menu->pAbilityPanel->strings[MENU_PANEL_COLUMN_STRING].vertices, 0x12, 0x8E,
                            g_Menu->pAbilityPanel->strings[column & 0xFF].width, 0xD);
        ((P_TAG*)&g_Menu->pAbilityPanel->strings[MENU_PANEL_COLUMN_STRING].polys[g_Menu->renderContext])->r0 = MENU_SELECTION_TINT_NORMAL;
        ((P_TAG*)&g_Menu->pAbilityPanel->strings[MENU_PANEL_COLUMN_STRING].polys[g_Menu->renderContext])->g0 = MENU_SELECTION_TINT_NORMAL;
        ((P_TAG*)&g_Menu->pAbilityPanel->strings[MENU_PANEL_COLUMN_STRING].polys[g_Menu->renderContext])->b0 = MENU_SELECTION_TINT_NORMAL;
        SetSemiTrans(&g_Menu->pAbilityPanel->strings[MENU_PANEL_COLUMN_STRING].polys[g_Menu->renderContext], 0);
        MenuClearBytes(MENU_ITEM_ROW_STRING_COUNT, g_Menu->pManager->shouldRenderItemRowStrings);
        switch (panelKind) {
        case MENU_ABILITY_LIST_CHARACTER:
            pRecord = g_Menu->pDressingRoom->pCharacterSlots[g_Menu->pManager->currentCharacterIDs[partySlot]]
                      + (column & 0xFF) + MENU_CHARACTER_ABILITY_FIRST_ACTION;
            break;
        case MENU_ABILITY_LIST_GEAR:
            pRecord = g_Menu->pDressingRoom->pGearBlocks[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].gearId]
                      + (column & 0xFF) + MENU_GEAR_ABILITY_FIRST_ACTION;
            break;
        case MENU_ABILITY_LIST_GEAR_FUEL:
            pRecord = g_Menu->pDressingRoom->pGearBlocks[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].gearId]
                      + ((u32)(column & 0xFF) >> 1) + MENU_GEAR_FUEL_ABILITY_FIRST_ACTION;
            break;
        }
        flags = pRecord->targetFlags;
        if (flags & 0x4000) {
            row = 2;
        } else {
            // `== 0` here folds into srl/xori; comparing against row keeps retail's sltiu
            row = 1;
            row = (flags & 0x1000) < row;
        }
        MenuSetRowQuadVertices(MENU_ITEM_ROW_STRING_COUNT, g_Menu->itemRowStrings, g_MenuColumnRowStringIds, g_MenuPanelRowXOffsets,
                               g_Menu->pManager->shouldRenderItemRowStrings, row, 0, 2);
        row = (*(u8*)pRecord & 3) + 3;
        MenuSetRowQuadVertices(MENU_ITEM_ROW_STRING_COUNT, g_Menu->itemRowStrings, g_MenuColumnRowStringIds, g_MenuPanelRowXOffsets,
                               g_Menu->pManager->shouldRenderItemRowStrings, row, 0, 2);
        g_Menu->pAbilityPanel->strings[MENU_PANEL_COLUMN_STRING].renderContext = g_Menu->renderContext;
        g_Menu->pAbilityPanel->strings[MENU_PANEL_COLUMN_STRING + 1].renderContext = g_Menu->renderContext;
        g_Menu->pAbilityPanel->strings[MENU_PANEL_COLUMN_STRING + 2].renderContext = g_Menu->renderContext;
        g_Menu->pAbilityPanel->strings[MENU_PANEL_COLUMN_STRING + 3].renderContext = g_Menu->renderContext;
        g_Menu->pAbilityPanel->shouldRenderDescription = 1;
        g_Menu->pManager->shouldRenderItemRowStrings[6] = 1;
        g_Menu->pManager->shouldRenderItemRowStrings[7] = 1;
    } else {
        g_Menu->pAbilityPanel->shouldRenderDescription = 0;
        for (i = 0; i < 6; i++) {
            g_Menu->pManager->shouldRenderItemRowStrings[i] = 0;
        }
    }
}

void MenuSetAbilityPanelShading(u_char shadingMode) {
    MenuString* pString;
    POLY_FT4* pPoly;
    void* pPanel;
    s32 i;
    s32 rc;

    MenuSetWindowBorderShading(5, shadingMode);
    MenuSetWindowBorderShading(6, shadingMode);
    for (i = 0; i < MENU_PANEL_ROW_STRING_COUNT; i++) {
        pPanel = g_Menu->pAbilityPanel;
        pString = &((MenuString*)pPanel)[i];
        rc = pString->renderContext;
        if (g_Menu->pAbilityPanel->strings[i].polys[rc].r0 != MENU_SELECTION_TINT_DISABLED) {
            MenuSetPrimShadingMode(&g_Menu->pAbilityPanel->strings[i].polys[rc], shadingMode);
            pPoly = &g_Menu->pAbilityPanel->strings[MENU_PANEL_SHADED_ROW_STRING + i].polys[((MenuAbilityPanelRowStrings*)g_Menu->pAbilityPanel)->shadedRowStrings[i].renderContext];
            MenuSetPrimShadingMode(pPoly, shadingMode);
        }
    }
    MenuSetPrimShadingMode(&g_Menu->arrowCursors[0]->polys[g_Menu->arrowCursors[0]->renderContext], shadingMode);
    MenuSetPrimShadingMode(&g_Menu->pAbilityPanel->strings[MENU_PANEL_COLUMN_STRING].polys[g_Menu->pAbilityPanel->strings[MENU_PANEL_COLUMN_STRING].renderContext], shadingMode);
    for (i = 0; i < 2; i++) {
        MenuSetPrimShadingMode(&g_Menu->pAbilityPanel->strings[MENU_PANEL_DESCRIPTION_STRING + i].polys[((MenuAbilityPanelRowStrings*)g_Menu->pAbilityPanel)->descriptionStrings[i].renderContext], shadingMode);
    }
}

void MenuRunAbilityUseLoop(u_char partySlot, s32 column, u_char panelKind) {
    MenuPointerCursors* pCursors;
    ActionRow* pRecord;
    u8 refresh;
    u8 mask;
    u8 found;
    s32 i;
    s32 charSlot;
    s32 flag;
    s32 heightAdd;

    mask = 1;
    refresh = 1;
    heightAdd = 0;
    charSlot = g_Menu->characterSlot;
    switch (panelKind) {
    case MENU_ABILITY_LIST_CHARACTER:
        pRecord = g_Menu->pDressingRoom->pCharacterSlots[g_Menu->pManager->currentCharacterIDs[partySlot]] + column + MENU_CHARACTER_ABILITY_FIRST_ACTION;
        break;
    case MENU_ABILITY_LIST_GEAR:
        pRecord = g_Menu->pDressingRoom->pGearBlocks[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].gearId] + column + MENU_GEAR_ABILITY_FIRST_ACTION;
        break;
    case MENU_ABILITY_LIST_GEAR_FUEL:
        heightAdd = 0x18;
        pRecord = g_Menu->pDressingRoom->pGearBlocks[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].gearId] + column + MENU_GEAR_FUEL_ABILITY_FIRST_ACTION;
        charSlot = partySlot;
        break;
    }
    MenuInitializeWindow(2, 0x10, 0xE, 0x90 + heightAdd, 0xB0, 0, 0, MENU_OT_CONTENT, 0);
    flag = pRecord->targetFlags & 1;
    while (mask) {
        MenuRenderFrame();
        if (refresh) {
            MenuBuildAbilityList(partySlot, panelKind);
            MenuBuildAbilityDescription(partySlot, (u8)column, panelKind);
            MenuSetAbilityPanelShading(1);
            MenuBuildPartyCharacterPrims(panelKind);
            refresh = 0;
        }
        mask = 0;
        pCursors = g_Menu->pCursors;
        pCursors->shouldRender[2] = 0;
        pCursors->shouldRender[1] = 0;
        pCursors->shouldRender[0] = 0;
        if (flag) {
            i = 0;
            while (1) {
                if (g_Menu->pManager->currentCharacterIDs[i] != CHARACTER_ID_NONE) {
                    mask |= 1 << i;
                    g_Menu->pCursors->shouldRender[i] = 1;
                }
                i++;
                if (i >= MAX_PARTY_MEMBERS) {
                    break;
                }
            }
        } else {
            mask = 1 << charSlot;
            g_Menu->pCursors->shouldRender[charSlot] = 1;
        }
        g_Menu->pManager->shouldRenderCursors = 1;
        if (panelKind != MENU_ABILITY_LIST_GEAR_FUEL) {
            if (g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].mp - pRecord->mpCost < 0) {
                mask = 0;
            }
        } else {
            if (g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].gearId].fuel - pRecord->fuelCost < 0) {
                mask = 0;
            }
        }
        if (mask == 0) {
            break;
        }
        switch (g_Menu->input) {
        case MENU_INPUT_BACK:
            mask = 0;
            break;
        case MENU_INPUT_CONFIRM:
            found = 0;
            for (i = 0, refresh = 0; i < MAX_PARTY_MEMBERS; i++) {
                if (MenuAndBitMaskLsbFirst(mask, i) == 0) {
                    refresh = 0;
                    continue;
                }
                if (panelKind != MENU_ABILITY_LIST_GEAR_FUEL) {
                    if (g_GameState.characters[g_Menu->pManager->currentCharacterIDs[i]].hp != g_GameState.characters[g_Menu->pManager->currentCharacterIDs[i]].maxHp) {
                        found = 1;
                        refresh = 1;
                    }
                } else {
                    if (g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[i]].gearId].hp != g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[column]].gearId].maxHp) {
                        found = 1;
                        refresh = 1;
                    }
                }
                if (refresh) {
                    MenuApplyAbilityHeal(g_Menu->pDressingRoom, g_Menu->pManager->currentCharacterIDs[partySlot], g_Menu->pManager->currentCharacterIDs[i], column, panelKind);
                }
                refresh = 0;
            }
            if (found) {
                if (panelKind != MENU_ABILITY_LIST_GEAR_FUEL) {
                    g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].mp -= pRecord->mpCost;
                } else {
                    g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].gearId].fuel -= pRecord->fuelCost;
                }
                MenuPlaySoundEffect(MENU_SOUND_ITEM_USED);
                refresh = 1;
            } else {
                MenuPlaySoundEffect(MENU_SOUND_ERROR);
                refresh = 1;
            }
            break;
        case MENU_INPUT_DOWN:
            if (panelKind == MENU_ABILITY_LIST_CHARACTER) {
                charSlot = MenuStepPartySlot(charSlot, MENU_STEP_NEXT, 0);
            }
            break;
        case MENU_INPUT_UP:
            if (panelKind == MENU_ABILITY_LIST_CHARACTER) {
                charSlot = MenuStepPartySlot(charSlot, MENU_STEP_PREV, 0);
            }
            break;
        }
    }
    pCursors = g_Menu->pCursors;
    pCursors->shouldRender[2] = 0;
    pCursors->shouldRender[1] = 0;
    pCursors->shouldRender[0] = 0;
    MenuSetAbilityPanelShading(0);
    g_Menu->pManager->shouldRenderCharacters = 0;
    MenuRenderFrame();
    if (g_MenuCharactersAllocated) {
        for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
            HeapFree(g_Menu->currentCharacters[i]);
        }
        g_MenuCharactersAllocated = 0;
    }
    MenuFreeWindow(2);
}

void MenuRunAbilityScreen(u_char partySlot, u_char playOpenAnimation, u_short panelKind) {
    u8 active;
    u8 needsOpen;
    s32 col;
    s32 prevCol;
    u8 slot;
    u8 prevSlot;
    u8 kind;
    u_char column;

    active = 1;
    needsOpen = 1;
    col = 0;
    prevCol = MENU_INVENTORY_NONE;
    slot = partySlot;
    prevSlot = 0xFF;
    kind = panelKind;
    MenuCreateAbilityPanel(kind);
    MenuInitializeArrowCursor(0);
    while (active) {
        MenuRenderFrame();
        if (slot != prevSlot) {
            MenuBuildAbilityList(slot, panelKind);
            prevSlot = slot;
            prevCol = MENU_INVENTORY_NONE;
        }
        MenuBuildArrowCursorPrim(col, 0, 2, 0);
        if (col != prevCol) {
            column = col;
            MenuBuildAbilityDescription(slot, column, panelKind);
            prevCol = col;
        }
        if (needsOpen) {
            MenuInitializeWindow(6, 0x10, 0xA, g_MenuAbilityListWindowWidth[kind], 0x70, 0, 1, MENU_OT_CONTENT, 0);
            MenuInitializeWindow(5, 0xC, 0x86, 0xAC, 0x38, 0, 1, MENU_OT_CONTENT, 0);
            MenuInitializeWindow(4, g_MenuAbilityTotalWindowX[kind], 0xA6, g_MenuAbilityTotalWindowWidth[kind], 0x18, 0, 1, MENU_OT_CONTENT, 0);
            MenuInitializeWindow(3, 0xC8, 0x86, 0x50, 0x18, 0, 1, MENU_OT_CONTENT, 0);
            if (playOpenAnimation) {
                MenuStartOpenAnimation();
                MenuTweenCharacterWindows(0, 0);
                MenuRenderFrame();
            }
            g_Menu->pManager->playTimeDigitsActive = 0;
            g_Menu->pManager->shouldRenderWindow[1] = 0;
            needsOpen = 0;
        }
        switch (g_Menu->input) {
        case MENU_INPUT_CONFIRM:
            if (g_Menu->pAbilityPanel->columnFlags[col] & MENU_ABILITY_COLUMN_USABLE) {
                MenuRunAbilityUseLoop(slot, col, panelKind);
                prevSlot = 0xFF;
                prevCol = MENU_INVENTORY_NONE;
            }
            break;
        case MENU_INPUT_BACK:
            active = 0;
            break;
        case MENU_INPUT_RIGHT:
            if (kind != MENU_ABILITY_LIST_GEAR_FUEL) {
                col++;
                if (col >= MENU_PANEL_MASKED_COLUMN_COUNT) {
                    col = MENU_PANEL_MASKED_COLUMN_COUNT - 1;
                }
            }
            break;
        case MENU_INPUT_LEFT:
            if (kind != MENU_ABILITY_LIST_GEAR_FUEL) {
                col--;
                if (col < 0) {
                    col = 0;
                }
            }
            break;
        case MENU_INPUT_DOWN:
            if (col + 2 < MENU_PANEL_MASKED_COLUMN_COUNT) {
                col += 2;
            }
            break;
        case MENU_INPUT_UP:
            if (col - 2 >= 0) {
                col -= 2;
            }
            break;
        case MENU_INPUT_NEXT:
            slot = MenuStepPartySlot(slot, MENU_STEP_NEXT, panelKind);
            break;
        case MENU_INPUT_PREV:
            slot = MenuStepPartySlot(slot, MENU_STEP_PREV, panelKind);
            break;
        }
    }
    MenuClearBytes(8, g_Menu->pManager->shouldRenderItemRowStrings);
    MenuFreeArrowCursor(0);
}

s32 MenuRunAbilityMenu(u_char partySlot, u_char playOpenAnimation) {
    MenuRunAbilityScreen(partySlot, playOpenAnimation, 0);
    return 1;
}

void MenuCreateEquipList(u_char isGear) {
    MenuManager* pManager;

    g_Menu->pEquipList = HeapAlloc(sizeof(MenuEquipList), 0);
    bzero(g_Menu->pEquipList, sizeof(MenuEquipList));
    pManager = g_Menu->pManager;
    MenuLoadStringsFromIds(MENU_CHARACTER_ROW_STRING_COUNT, g_Menu->characterRowStrings, g_MenuCharacterRowStringIds[isGear], pManager->shouldRenderCharacterRowStrings);
    MenuLoadResourceSet(MENU_RESOURCE_SET_EQUIP_DESCRIPTIONS);
    MenuSetupPointerCursors(MENU_CURSORS_SINGLE);
    MenuInitializeArrowCursor(0);
    MenuCreateShoulderButtonUi(1, isGear);
}

void MenuFreeEquipList(void) {
    g_Menu->pManager->shouldRenderPanel[MENU_PANEL_EQUIP_LIST] = 0;
    MenuFreeWindow(2);
    MenuFreeWindow(3);
    MenuFreeWindow(4);
    MenuFreeWindow(5);
    MenuRenderFrame();
    MenuClearBytes(MENU_CHARACTER_ROW_STRING_COUNT, &g_Menu->pManager->shouldRenderItemRowStrings[MENU_ITEM_ROW_STRING_COUNT]);
    MenuLoadResourceSet(MENU_RESOURCE_SET_EQUIP_DESCRIPTIONS | MENU_PANEL_FREE_OFFSET);
    HeapFree(g_Menu->pEquipList);
    MenuFreeScrollBarHandle();
}

void MenuFreeEquipMenu(void) {
    g_Menu->pManager->shouldRenderStatTable = 0;
    g_Menu->pManager->shouldRenderPanel[MENU_PANEL_EQUIPMENT] = 0;
    MenuRenderFrame();
    HeapFree(g_Menu->pStatPrims);
    HeapFree(g_Menu->pEquipmentPanel);
}

void MenuCreateListWindow(u_char isExtraGroup, u_char isGear) {
    s32 i;
    s32 start;
    s32 count;
    s32 label;

    for (i = 0; i < MENU_CHARACTER_ROW_STRING_COUNT; i++) {
        g_Menu->pManager->shouldRenderCharacterRowStrings[i] = 0;
    }

    if (isExtraGroup != 0) {
        start = 2;
        count = MENU_CHARACTER_ROW_STRING_COUNT;
        label = 0x72;
    } else {
        start = 0;
        count = 2;
        label = 0x5A;
    }

    for (i = start; i < count; i++) {
        MenuSetRowQuadVertices(MENU_CHARACTER_ROW_STRING_COUNT, g_Menu->characterRowStrings, g_MenuCharacterRowStringIds[isGear], g_MenuPanelRowXOffsets,
                      g_Menu->pManager->shouldRenderCharacterRowStrings, (u8)i, (u8)i, 3);
    }

    if (g_Menu->pManager->shouldRenderWindow[4] != 0) {
        MenuFreeWindow(4);
    }

    MenuInitializeWindow(4, 0x10, 0xC, 0x80, label, 0, 1, MENU_OT_CONTENT, 0);
}

s32 MenuBuildEquipCandidateRows(u_char partySlot, s32 topRow, s32 equipSlot, u_char isExtraGroup, u_char isGear) {
    RECT rect;
    u8 digitCodes[8];
    u8 text[8];
    s32 count;
    u8 page;
    s32 limit;
    MenuShopWeapon* pWeapon;
    MenuShopAccessory* pAccessory;
    MenuShopWeapon* pSlotWeapon;
    GearWeapon* pGearWeapon;
    GearWeapon* pSlotGearWeapon;
    u16 slotGroup;
    u16 groupMask;
    GearAccessory* pGearAccessory;
    u8* pWorkspace;
    u8 flag;
    s32 i;

    digitCodes[1] = 0;
    digitCodes[3] = 0;
    if (isExtraGroup != 0) {
        if (isGear == 0) {
            page = equipSlot + 1;
            limit = MAX_INVENTORY_WEAPONS;
            pSlotWeapon = &g_Menu->pDressingRoom->pWeaponsData[g_Menu->pEquipmentPanel->weaponIds[equipSlot]];
        } else {
            page = equipSlot + 1;
            limit = MAX_INVENTORY_WEAPONS;
            pSlotGearWeapon = &g_Menu->pDressingRoom->pGearWeapons[g_Menu->pEquipmentPanel->weaponIds[equipSlot]];
        }
    } else if (isGear == 0) {
        if (equipSlot != 0) {
            page = MENU_EQUIP_PAGE_ACCESSORY;
            limit = MAX_INVENTORY_ACCESSORIES;
            i = 0;
            groupMask = 0;
            pAccessory = &g_Menu->pDressingRoom->pAccessoriesData[g_Menu->pEquipmentPanel->accessoryIds[equipSlot - 1]];
            slotGroup = pAccessory->equipGroup;
            for (; i < MENU_ACCESSORY_SLOT_COUNT; i++) {
                pAccessory = &g_Menu->pDressingRoom->pAccessoriesData[g_Menu->pEquipmentPanel->accessoryIds[i]];
                groupMask |= pAccessory->equipGroup;
            }
        } else {
            page = MENU_EQUIP_PAGE_WEAPON;
            limit = MAX_INVENTORY_WEAPONS;
        }
    } else {
        if (equipSlot != 0) {
            page = MENU_EQUIP_PAGE_ACCESSORY;
            limit = MAX_INVENTORY_ITEMS;
            i = 0;
            groupMask = 0;
            pGearAccessory = &g_Menu->pDressingRoom->pGearAccessories[g_Menu->pEquipmentPanel->accessoryIds[equipSlot - 1]];
            slotGroup = pGearAccessory->equipGroup;
            for (; i < MENU_ACCESSORY_SLOT_COUNT; i++) {
                pGearAccessory = &g_Menu->pDressingRoom->pGearAccessories[g_Menu->pEquipmentPanel->accessoryIds[i]];
                groupMask |= pGearAccessory->equipGroup;
            }
        } else {
            page = MENU_EQUIP_PAGE_WEAPON;
            limit = MAX_INVENTORY_WEAPONS;
        }
    }

    for (i = 0; i < MAX_INVENTORY_ACCESSORIES; i++) {
        g_DressingRoomItemIds[i] = 0;
        g_DressingRoomItemQuantities[i] = 0;
    }

    count = page == MENU_EQUIP_PAGE_ACCESSORY;
    for (i = 0; i < limit; i++) {
        if (isGear == 0) {
            pAccessory = &g_Menu->pDressingRoom->pAccessoriesData[g_GameState.accessoryIDs[i]];
            pWeapon = &g_Menu->pDressingRoom->pWeaponsData[g_GameState.weaponIDs[i]];
        } else {
            pGearWeapon = &g_Menu->pDressingRoom->pGearWeapons[g_GameState.gearWeaponsIds[i]];
            pGearAccessory = &g_Menu->pDressingRoom->pGearAccessories[g_GameState.gearPartsIds[i]];
        }
        flag = 0;
        if (isGear == 0) {
            switch (page) {
            case MENU_EQUIP_PAGE_WEAPON:
                if (MenuAndBitMaskLsbFirst(pWeapon->equipFlags, g_Menu->pManager->currentCharacterIDs[partySlot]) != 0
                    && pWeapon->equipGroup < 5 && g_GameState.weaponIDs[i] < AMMO_ITEM_ID_FIRST) {
                    flag = 1;
                }
                break;
            case 1:
            case 2:
            case 3:
            case 4:
                if (MenuAndBitMaskLsbFirst(pWeapon->equipFlags, g_Menu->pManager->currentCharacterIDs[partySlot]) != 0
                    && pWeapon->equipGroup == pSlotWeapon->equipGroup && g_GameState.weaponIDs[i] >= AMMO_ITEM_ID_FIRST) {
                    flag = 1;
                }
                break;
            case MENU_EQUIP_PAGE_ACCESSORY:
                if (MenuAndBitMaskLsbFirst(pAccessory->equipFlags, g_Menu->pManager->currentCharacterIDs[partySlot]) != 0) {
                    if (pAccessory->equipGroup == 0) {
                        flag = 1;
                    } else if (slotGroup & pAccessory->equipGroup) {
                        flag = 1;
                    } else if ((groupMask & pAccessory->equipGroup) == 0) {
                        flag = 1;
                    }
                }
                break;
            }
        } else {
            switch (page) {
            case MENU_EQUIP_PAGE_WEAPON:
                if (MenuAndBitMaskLsbFirst32(pGearWeapon->equipFlags, g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].gearId) != 0
                    && pGearWeapon->equipGroup < 5 && g_GameState.gearWeaponsIds[i] < AMMO_ITEM_ID_FIRST) {
                    flag = 1;
                }
                break;
            case 1:
            case 2:
            case 3:
            case 4:
                if (MenuAndBitMaskLsbFirst32(pGearWeapon->equipFlags, g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].gearId) != 0
                    && pGearWeapon->equipGroup == pSlotGearWeapon->equipGroup && g_GameState.gearWeaponsIds[i] >= AMMO_ITEM_ID_FIRST) {
                    flag = 1;
                }
                break;
            case MENU_EQUIP_PAGE_ACCESSORY:
                if (MenuAndBitMaskLsbFirst32(pGearAccessory->equipFlags, g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].gearId) != 0) {
                    if (pGearAccessory->equipGroup == 0) {
                        flag = 1;
                    } else if (slotGroup & pGearAccessory->equipGroup) {
                        flag = 1;
                    } else if ((groupMask & pGearAccessory->equipGroup) == 0) {
                        flag = 1;
                    }
                }
                break;
            }
        }

        if (flag != 0) {
            if (isGear == 0) {
                if (page != MENU_EQUIP_PAGE_ACCESSORY) {
                    g_DressingRoomItemIds[count] = g_GameState.weaponIDs[i];
                    g_DressingRoomItemQuantities[count] = g_GameState.weaponQuantities[i];
                } else {
                    g_DressingRoomItemIds[count] = g_GameState.accessoryIDs[i];
                    g_DressingRoomItemQuantities[count] = g_GameState.accessoryQuantities[i];
                }
            } else {
                if (page != MENU_EQUIP_PAGE_ACCESSORY) {
                    g_DressingRoomItemIds[count] = g_GameState.gearWeaponsIds[i];
                    g_DressingRoomItemQuantities[count] = g_GameState.gearWeaponsQty[i];
                } else {
                    g_DressingRoomItemIds[count] = g_GameState.gearPartsIds[i];
                    g_DressingRoomItemQuantities[count] = g_GameState.gearPartsQty[i];
                }
            }
            count++;
        }
    }

    pWorkspace = HeapAlloc(MENU_STRING_IMAGE_BUFFER_SIZE, 0);
    for (i = 0; i < MENU_EQUIP_LIST_ROW_COUNT; i++) {
        if (g_DressingRoomItemIds[topRow + i] != 0) {
            if (isGear == 0) {
                if (page != MENU_EQUIP_PAGE_ACCESSORY) {
                    g_Menu->pEquipList->itemNameStrings[i].width = SystemRenderStringEntry(GetWeaponName(g_DressingRoomItemIds[topRow + i]), pWorkspace, 0x24, 0);
                } else {
                    g_Menu->pEquipList->itemNameStrings[i].width = SystemRenderStringEntry(GetAccessoryName(g_DressingRoomItemIds[topRow + i]), pWorkspace, 0x24, 0);
                }
            } else {
                if (page != MENU_EQUIP_PAGE_ACCESSORY) {
                    g_Menu->pEquipList->itemNameStrings[i].width = SystemRenderStringEntry(GetGearWeaponName(g_DressingRoomItemIds[topRow + i]), pWorkspace, 0x24, 0);
                } else {
                    g_Menu->pEquipList->itemNameStrings[i].width = SystemRenderStringEntry(GetGearAccessoryName(g_DressingRoomItemIds[topRow + i]), pWorkspace, 0x24, 0);
                }
            }
            if (g_DressingRoomItemQuantities[topRow + i] / 10 != 0) {
                digitCodes[0] = g_DressingRoomItemQuantities[topRow + i] / 10 + MENU_GLYPH_DIGIT_0;
            } else {
                digitCodes[0] = MENU_GLYPH_BLANK;
            }
            digitCodes[2] = g_DressingRoomItemQuantities[topRow + i] % 10 + MENU_GLYPH_DIGIT_0;
            SystemDecodeGlyphCodesN((u16*)digitCodes, text, 2);
            g_Menu->pEquipList->itemQuantityStrings[i].width = SystemRenderStringEntry(text, pWorkspace, 0x24, 1);
            rect.x = 0x180 + (i & 1) * 0x18;
            rect.y = 0x80 + (i / 2) * FONT_LETTER_HEIGHT;
            rect.w = 0x28;
            rect.h = FONT_LETTER_HEIGHT;
            LoadImage(&rect, pWorkspace);
            DrawSync(0);
            MenuSetStringPrimitives(&g_Menu->pEquipList->itemNameStrings[i], i, 0x80, 0x81);
            MenuSetStringPrimitives(&g_Menu->pEquipList->itemQuantityStrings[i], i, 0x80, 0x82);
            MenuSetQuadVertices(g_Menu->pEquipList->itemNameStrings[i].vertices, 0xA8, 0x12 + i * FONT_LETTER_HEIGHT, g_Menu->pEquipList->itemNameStrings[i].width, FONT_LETTER_HEIGHT);
            MenuSetQuadVertices(g_Menu->pEquipList->itemQuantityStrings[i].vertices, 0x10C, 0x12 + i * FONT_LETTER_HEIGHT, g_Menu->pEquipList->itemQuantityStrings[i].width, FONT_LETTER_HEIGHT);
            g_Menu->pEquipList->itemNameStrings[i].renderContext = g_Menu->renderContext;
            g_Menu->pEquipList->itemQuantityStrings[i].renderContext = g_Menu->renderContext;
            g_Menu->pEquipList->shouldRenderRows[i] = 1;
        } else {
            g_Menu->pEquipList->shouldRenderRows[i] = 0;
        }
    }
    HeapFree(pWorkspace);
    MenuSetStringTexturePrims(&g_Menu->pEquipList->nameString, partySlot, isGear, 0);
    count -= MENU_EQUIP_LIST_ROW_COUNT;
    g_Menu->pManager->shouldRenderPanel[MENU_PANEL_EQUIP_LIST] = 1;
    if (count < 0) {
        count = 0;
    }
    return count;
}

// Moves the item the equipment panel has selected into (or out of) the
// inventory. isExtraGroup selects a weapon slot group (the extra weapon slots) and equipSlot
// the slot; with isExtraGroup == 0, equipSlot == 0 is the primary weapon and equipSlot != 0
// accessory slot equipSlot - 1. isGear picks the character or its gear, which also
// picks the inventory the item is taken from: weapons, accessories or gear
// parts. The result is 1 when the item cannot be moved - the character has two
// weapon slots (CHARACTER_ID_BILLY) and the slot is taken.
//
// pQuantities is assigned in BOTH arms of the isGear test although both values
// derive from pIds: retail emits two full `la` of g_GameState there, and cse
// folds the second into `addiu t2,t2,-900` when the arms are single statements,
// which leaves the body 4 bytes short. The duplicated addiu is then merged back
// into one after the join by cross-jumping.
u_char MenuEquipItemFromPanel(u_char partySlot, u_char equipSlot, u_char isExtraGroup, u_char isGear) {
    u_char* pIds;
    u_char* pQuantities;
    u_char panelItem;
    u_char* pSlot;
    u_char* pPanelItem;
    u_char characterId;
    u_char gearId;
    u_char slotItem;
    u_char newItem;
    u_char added;
    u_char updated;
    u_char result;
    s32 count;
    s32 i;

    added = 1;
    updated = 1;
    result = 0;
    if (isGear == 0) {
        pIds = g_GameState.weaponIDs;
        pQuantities = g_GameState.weaponQuantities;
    } else {
        pIds = g_GameState.gearWeaponsIds;
        pQuantities = g_GameState.gearWeaponsQty;
    }
    count = MAX_INVENTORY_WEAPONS;

    if (isExtraGroup != 0) {
        if (isGear == 0) {
            characterId = g_Menu->pManager->currentCharacterIDs[partySlot];
            pPanelItem = g_Menu->pEquipmentPanel->extraWeaponIds;
            panelItem = pPanelItem[equipSlot];
            pSlot = &g_GameState.characters[characterId].extraWeaponIds[equipSlot];
            slotItem = *pSlot;
            newItem = panelItem;
            if (slotItem != 0) {
                if (g_GameState.weaponAmmo[*pSlot - AMMO_ITEM_ID_FIRST] < MAX_INVENTORY_WEAPONS) {
                    newItem = 0;
                }
                g_GameState.weaponAmmo[*pSlot - AMMO_ITEM_ID_FIRST] = MAX_INVENTORY_WEAPONS;
            } else {
                *pSlot = newItem;
                updated = 0;
            }
        } else {
            characterId = g_Menu->pManager->currentCharacterIDs[partySlot];
            pPanelItem = g_Menu->pEquipmentPanel->extraWeaponIds;
            panelItem = pPanelItem[equipSlot];
            gearId = g_GameState.characters[characterId].gearId;
            pSlot = &g_GameState.gears[gearId].extraWeaponIds[equipSlot];
            slotItem = *pSlot;
            newItem = panelItem;
            // Opposite polarity to the arm above: retail falls through into the
            // shared `*pSlot = newItem` block from this arm, and jumps to it from
            // the character arm.
            if (slotItem == 0) {
                *pSlot = newItem;
                updated = 0;
            } else {
                if (g_GameState.gearWeaponAmmo[*pSlot - AMMO_ITEM_ID_FIRST] < MAX_INVENTORY_WEAPONS) {
                    newItem = 0;
                }
                g_GameState.gearWeaponAmmo[*pSlot - AMMO_ITEM_ID_FIRST] = MAX_INVENTORY_WEAPONS;
            }
        }
    } else if (isGear == 0) {
        if (equipSlot == 0) {
            characterId = g_Menu->pManager->currentCharacterIDs[partySlot];
            slotItem = g_GameState.characters[characterId].weaponId[0];
            newItem = g_Menu->pEquipmentPanel->weaponIds[0];
            if (slotItem == 0) {
                g_GameState.characters[characterId].weaponId[0] = newItem;
                updated = 0;
            } else if (characterId == CHARACTER_ID_BILLY) {
                result = 1;
            }
        } else {
            characterId = g_Menu->pManager->currentCharacterIDs[partySlot];
            slotItem = g_GameState.characters[characterId].accessorySlots[equipSlot - 1];
            newItem = g_Menu->pEquipmentPanel->accessoryIds[equipSlot - 1];
            pIds = g_GameState.accessoryIDs;
            pQuantities = g_GameState.accessoryQuantities;
            count = MAX_INVENTORY_ACCESSORIES;
        }
    } else {
        if (equipSlot == 0) {
            characterId = g_Menu->pManager->currentCharacterIDs[partySlot];
            gearId = g_GameState.characters[characterId].gearId;
            slotItem = g_GameState.gears[gearId].weaponId[0];
            newItem = g_Menu->pEquipmentPanel->weaponIds[0];
            if (slotItem == 0) {
                g_GameState.gears[gearId].weaponId[0] = newItem;
                updated = 0;
            } else if (characterId == CHARACTER_ID_BILLY) {
                result = 1;
            }
        } else {
            characterId = g_Menu->pManager->currentCharacterIDs[partySlot];
            gearId = g_GameState.characters[characterId].gearId;
            slotItem = g_GameState.gears[gearId].accessorySlots[equipSlot - 1];
            pPanelItem = g_Menu->pEquipmentPanel->accessoryIds - 1;
            newItem = pPanelItem[equipSlot];
            pIds = g_GameState.gearPartsIds;
            pQuantities = g_GameState.gearPartsQty;
            count = MAX_INVENTORY_ITEMS;
        }
    }

    if (updated == 0) {
        goto done;
    }
    if (slotItem != 0) {
        for (i = 0; i < count; i++) {
            if (pIds[i] == slotItem) {
                pQuantities[i]--;
                break;
            }
        }
    }
    if (newItem != 0) {
        for (i = 0; i < count; i++) {
            if (pIds[i] == newItem) {
                pQuantities[i]++;
                added = 0;
                break;
            }
        }
        if (added != 0) {
            for (i = 0; i < count; i++) {
                if (pIds[i] == 0) {
                    pIds[i] = newItem;
                    pQuantities[i] = 1;
                    break;
                }
            }
        }
    }
    for (i = 0; i < count; i++) {
        if (pQuantities[i] == 0) {
            pIds[i] = 0;
        } else if (pQuantities[i] >= MAX_INVENTORY_WEAPONS) {
            pQuantities[i] = MAX_ITEM_QUANTITY;
        }
    }
done:
    return result;
}
void MenuCopyEquipmentToPanel(u_char partySlot, u_char isGear) {
    s32 i;

    for (i = 0; i < MENU_STAT_VALUE_COUNT; i++) {
        g_Menu->pEquipmentPanel->statValues[i] = g_Menu->pDressingRoom->statValues[i];
    }

    if (isGear == 0) {
        for (i = 0; i < MENU_CHARACTER_WEAPON_SLOT_COUNT; i++) {
            g_Menu->pEquipmentPanel->weaponIds[i] =
                g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].weaponId[i];
            g_Menu->pEquipmentPanel->extraWeaponIds[i] =
                g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].extraWeaponIds[i];
            g_Menu->pEquipmentPanel->accessoryIds[i] =
                g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].accessorySlots[i];
        }
    } else {
        for (i = 0; i < MENU_GEAR_WEAPON_SLOT_COUNT; i++) {
            g_Menu->pEquipmentPanel->weaponIds[i] =
                g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].gearId].weaponId[i];
            g_Menu->pEquipmentPanel->extraWeaponIds[i] =
                g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].gearId].extraWeaponIds[i];
            g_Menu->pEquipmentPanel->accessoryIds[i] =
                g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].gearId].accessorySlots[i];
        }
    }
}

void MenuCopyEquipmentFromPanel(u_char partySlot, u_char isGear) {
    s32 i;

    if (isGear == 0) {
        for (i = 0; i < MENU_CHARACTER_WEAPON_SLOT_COUNT; i++) {
            g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].weaponId[i] =
                g_Menu->pEquipmentPanel->weaponIds[i];
            g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].extraWeaponIds[i] =
                g_Menu->pEquipmentPanel->extraWeaponIds[i];
        }
        for (i = 0; i < MENU_ACCESSORY_SLOT_COUNT; i++) {
            g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].accessorySlots[i] =
                g_Menu->pEquipmentPanel->accessoryIds[i];
        }
    } else {
        for (i = 0; i < MENU_GEAR_WEAPON_SLOT_COUNT; i++) {
            g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].gearId].weaponId[i] =
                g_Menu->pEquipmentPanel->weaponIds[i];
            g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].gearId].extraWeaponIds[i] =
                g_Menu->pEquipmentPanel->extraWeaponIds[i];
        }
        for (i = 0; i < MENU_ACCESSORY_SLOT_COUNT; i++) {
            g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].gearId].accessorySlots[i] =
                g_Menu->pEquipmentPanel->accessoryIds[i];
        }
    }
}
void MenuSetEquipmentSlotValue(u_char partySlot, s32 equipSlot, s32 listCursor, s32 listTopRow, u_char isExtraGroup, u_char isGear) {
    if (isGear == 0) {
        if (isExtraGroup == 0) {
            if (equipSlot == 0) {
                g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].weaponId[0] =
                    g_DressingRoomItemIds[listTopRow + listCursor];
            } else {
                if (equipSlot < 0) {
                    return;
                }
                if (equipSlot > MENU_ACCESSORY_SLOT_COUNT) {
                    return;
                }
                g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].accessorySlots[equipSlot - 1] =
                    g_DressingRoomItemIds[listTopRow + listCursor];
            }
        } else {
            g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].extraWeaponIds[equipSlot] =
                g_DressingRoomItemIds[listTopRow + listCursor];
        }
    } else {
        if (isExtraGroup == 0) {
            if (equipSlot == 0) {
                g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].gearId]
                    .weaponId[0] = g_DressingRoomItemIds[listTopRow + listCursor];
            } else {
                if (equipSlot < 0) {
                    return;
                }
                if (equipSlot > MENU_ACCESSORY_SLOT_COUNT) {
                    return;
                }
                g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].gearId]
                    .accessorySlots[equipSlot - 1] = g_DressingRoomItemIds[listTopRow + listCursor];
            }
        } else {
            g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].gearId]
                .extraWeaponIds[equipSlot] = g_DressingRoomItemIds[listTopRow + listCursor];
        }
    }
}
void MenuUpdateDressingRoomTotals(u_char partySlot) {
    u8 charId;

    charId = g_Menu->pManager->currentCharacterIDs[partySlot];
    MenuCopyGearEquipmentSlots(g_Menu->pDressingRoom, g_GameState.characters[charId].gearId);
    charId = g_Menu->pManager->currentCharacterIDs[partySlot];
    MenuFillDressingRoomGearStats(g_Menu->pDressingRoom, g_GameState.characters[charId].gearId);
    g_Menu->pDressingRoom->statValues[0] = g_Menu->pDressingRoom->totalAttack;
    g_Menu->pDressingRoom->statValues[1] = g_Menu->pDressingRoom->totalDefense;
    g_Menu->pDressingRoom->statValues[2] = g_Menu->pDressingRoom->totalEtherDefense;
    g_Menu->pDressingRoom->statValues[3] = g_Menu->pDressingRoom->totalResponsiveness;
    g_Menu->pDressingRoom->statValues[4] = g_Menu->pDressingRoom->totalAgility;
    g_Menu->pDressingRoom->statValues[5] = g_Menu->pDressingRoom->totalEtherAmplification;
}
// Draws the three item name strings of one dressing room slot.
void MenuRenderEquipmentSlotStrings(s32 equipSlot, s32 listCursor, s32 listTopRow, u_char isExtraGroup, u_char isGear, u_char showEquipped, u_char partySlot) {
    RECT rect;
    void* pStrings;
    u8* pBuf;
    u16 itemId;
    u_char slot;
    s32 i;

    itemId = g_DressingRoomItemIds[listTopRow + listCursor];
    slot = 0;
    if (showEquipped != 0) {
        itemId = 0xFF;
    }
    if (itemId != 0) {
        if (isExtraGroup == 0 && equipSlot != 0) {
            slot = 1;
        }
        slot += isGear * 2;
        switch (slot) {
        case 0:
            pStrings = g_Menu->pEquipList->pDescriptionLists[0];
            if (showEquipped != 0) {
                if (isExtraGroup == 0) {
                    itemId = g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].weaponId[0];
                } else {
                    itemId = g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].extraWeaponIds[equipSlot];
                }
            }
            break;
        case 1:
            pStrings = g_Menu->pEquipList->pDescriptionLists[1];
            if (showEquipped != 0) {
                itemId = g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].accessorySlots[equipSlot - 1];
            }
            break;
        case 2:
            pStrings = g_Menu->pEquipList->pDescriptionLists[2];
            if (showEquipped != 0) {
                if (isExtraGroup == 0) {
                    itemId = g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].gearId]
                        .weaponId[0];
                } else {
                    itemId = g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].gearId]
                        .extraWeaponIds[equipSlot];
                }
            }
            break;
        case 3:
            pStrings = g_Menu->pEquipList->pDescriptionLists[3];
            if (showEquipped != 0) {
                itemId = g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].gearId]
                    .accessorySlots[equipSlot - 1];
            }
            break;
        }
        if (itemId != 0) {
            pBuf = HeapAlloc(MENU_STRING_IMAGE_BUFFER_SIZE, 0);
            bzero(pBuf, MENU_STRING_IMAGE_BUFFER_SIZE);
            for (i = 0; i < MENU_ITEM_NAME_LINE_COUNT; i++) {
                g_Menu->pEquipList->descriptionStrings[i].width = SystemRenderStringEntry(GetStringEntry(pStrings, itemId * MENU_ITEM_NAME_LINE_COUNT + i),
                    pBuf, 0x24, 0);
                rect.x = 0x180 + ((i + 8) & 1) * 0x18;
                rect.y = 0x80 + ((i + 8) / 2) * FONT_LETTER_HEIGHT;
                rect.w = 0x28;
                rect.h = FONT_LETTER_HEIGHT;
                LoadImage(&rect, (u_long*)pBuf);
                DrawSync(0);
                MenuSetStringPrimitives(&g_Menu->pEquipList->descriptionStrings[i], i + 8, 0x80, 0x81);
                MenuSetQuadVertices(g_Menu->pEquipList->descriptionStrings[i].vertices, 0x10, i * 0x10 + 0x96,
                    g_Menu->pEquipList->descriptionStrings[i].width, FONT_LETTER_HEIGHT);
                g_Menu->pEquipList->descriptionStrings[i].renderContext = g_Menu->renderContext;
            }
            g_Menu->pEquipList->shouldRenderDescription[0] = 1;
            HeapFree(pBuf);
            return;
        }
    }
    g_Menu->pEquipList->shouldRenderDescription[0] = 0;
}
void MenuReturnWeaponToInventory(u_char partySlot, u_char isGear) {
    u_char* pIds;
    u_char* pQuantities;
    u_char characterId;
    u_char gearId;
    u_char weaponId;
    u_char found = 1;
    u_char count;
    s32 i;

    if (isGear == 0) {
        pIds = g_GameState.weaponIDs;
        characterId = g_Menu->pManager->currentCharacterIDs[partySlot];
        weaponId = g_GameState.characters[characterId].extraWeaponIds[0];
        g_GameState.characters[characterId].extraWeaponIds[0] = 0;
        pQuantities = g_GameState.weaponQuantities;
        count = MAX_INVENTORY_WEAPONS;
    } else {
        pIds = g_GameState.gearWeaponsIds;
        characterId = g_Menu->pManager->currentCharacterIDs[partySlot];
        gearId = g_GameState.characters[characterId].gearId;
        weaponId = g_GameState.gears[gearId].extraWeaponIds[0];
        g_GameState.gears[gearId].extraWeaponIds[0] = 0;
        pQuantities = g_GameState.gearWeaponsQty;
        count = MAX_INVENTORY_WEAPONS;
    }

    for (i = 0; i < count; i++) {
        if (pIds[i] == weaponId) {
            u_char quantity = pQuantities[i] + 1;

            pQuantities[i] = quantity;
            if (quantity >= MAX_INVENTORY_WEAPONS) {
                pQuantities[i] = MAX_ITEM_QUANTITY;
            }
            found = 0;
        }
    }

    if (found) {
        for (i = 0; i < count; i++) {
            if (pIds[i] == 0) {
                pIds[i] = weaponId;
                pQuantities[i] = 1;
                break;
            }
        }
    }
}

// The character/gear equipment panel. isGear != 0 is the gear panel, playOpenAnimation asks for the open
// animation, and group (toggled by LEFT/RIGHT on character id 4 and by a successful equip)
// selects the weapon or accessory page whose four row y's are g_MenuEquipmentSlotRowY[group][slot].
// Slot 0 is the weapon, 1..3 the accessories; for gears with group != 0 slots 1 and 2 are skipped.
void MenuRunEquipScreen(u_char partySlot, u_char playOpenAnimation, u_char isGear) {
    u8 active;
    u8 needsOpen;
    u8 needsWindow;
    u8 needsPanel;
    u8 cursorVisible;
    u8 reopenList;
    u8 listOpen;
    u8 closeList;
    u8 kind;
    u8 equipResult;
    s32 slot;
    s32 col;
    s32 row;
    u_char group;
    u_char prevChar;
    s32 prevSlot;
    s32 prevCol;
    s32 prevRow;
    s32 count;
    s32 scrollY;
    s32 scrollHeight;
    s32 slotRow;

    active = 1;
    needsWindow = 1;
    needsOpen = 1;
    group = 0;
    prevChar = 0xFF;
    slot = 0;
    prevSlot = 0xFF;
    col = 0;
    prevCol = MENU_INVENTORY_NONE;
    needsPanel = 0;
    cursorVisible = 0;
    reopenList = 0;
    listOpen = 0;
    prevRow = MENU_INVENTORY_NONE;
    row = 0;
    kind = isGear;

    g_Menu->pManager->shouldRenderGearWindow = 0;
    MenuCreateEquipList(isGear);
    MenuCopyEquipmentToPanel(partySlot, kind);

    while (active) {
        MenuRenderFrame();
        if (needsOpen || partySlot != prevChar) {
            MenuBuildEquipmentRows(partySlot, group + 1, listOpen, kind);
            MenuCreateListWindow(group, kind);
            needsOpen = 0;
        }
        if (row != prevRow || partySlot != prevChar) {
            count = MenuBuildEquipCandidateRows(partySlot, row, slot, group, kind);
            if (count != 0) {
                scrollY = 100 * row / count;
                scrollY = scrollY / 2;
                scrollHeight = 0x32;
            } else {
                scrollY = 0;
                scrollHeight = 0x64;
            }
            MenuCreateScrollHandle(0x94, scrollY + 0x12, scrollHeight);
        }
        if (cursorVisible) {
            MenuBuildArrowCursorPrim(col, row, 3, 0);
        } else {
            g_Menu->pManager->shouldRenderArrowCursor[0] = 0;
        }
        if (col != prevCol || partySlot != prevChar || row != prevRow) {
            if (needsPanel) {
                MenuSetEquipmentSlotValue(partySlot, slot, col, row, group, kind);
            }
            needsPanel = 1;
            if (kind == MENU_ABILITY_LIST_CHARACTER) {
                MenuApplyEquippedItemBonuses(g_Menu->pDressingRoom, g_Menu->pManager->currentCharacterIDs[partySlot]);
                MenuComputeCharacterStats(g_Menu->pDressingRoom, g_Menu->pManager->currentCharacterIDs[partySlot]);
            } else {
                MenuUpdateDressingRoomTotals(partySlot);
            }
            MenuRenderEquipmentSlotStrings(slot, col, row, group, kind, 0, partySlot);
            MenuDrawStatTable(partySlot, 1, listOpen, kind);
            prevCol = col;
            prevRow = row;
        }
        if (slot != prevSlot || partySlot != prevChar) {
            MenuRenderEquipmentSlotStrings(slot, col, row, group, kind, 1, partySlot);
            slotRow = group * MENU_EQUIP_SLOT_COUNT + slot;
            (&g_Menu->pCursors->polysCursor[g_Menu->pCursors->renderContexts[0]])->x0 = 0x8C,
            (&g_Menu->pCursors->polysCursor[g_Menu->pCursors->renderContexts[0]])->y0 = g_MenuEquipmentSlotRowY[group * MENU_EQUIP_SLOT_COUNT + slot],
            (&g_Menu->pCursors->polysCursor[g_Menu->pCursors->renderContexts[0]])->x1 = 0x8C + 0x10,
            (&g_Menu->pCursors->polysCursor[g_Menu->pCursors->renderContexts[0]])->y1 = g_MenuEquipmentSlotRowY[slotRow],
            (&g_Menu->pCursors->polysCursor[g_Menu->pCursors->renderContexts[0]])->x2 = 0x8C,
            (&g_Menu->pCursors->polysCursor[g_Menu->pCursors->renderContexts[0]])->y2 = g_MenuEquipmentSlotRowY[slotRow] + 0x10,
            (&g_Menu->pCursors->polysCursor[g_Menu->pCursors->renderContexts[0]])->x3 = 0x8C + 0x10,
            (&g_Menu->pCursors->polysCursor[g_Menu->pCursors->renderContexts[0]])->y3 = g_MenuEquipmentSlotRowY[group * MENU_EQUIP_SLOT_COUNT + slot] + 0x10;
            prevSlot = slot;
            prevChar = partySlot;
        }
        if (needsWindow) {
            MenuInitializeWindow(2, 0x94, 0xA, 0x94, 0x74, 0, 1, MENU_OT_CONTENT, 1);
            MenuInitializeWindow(3, 0x6C, 0x87, 0xC4, 0x48, 0, 1, MENU_OT_CONTENT, 0);
            MenuInitializeWindow(5, 8, 0x8E, 0x60, 0x40, 0, 1, MENU_OT_CONTENT, 0);
            if (playOpenAnimation) {
                MenuStartOpenAnimation();
                MenuTweenCharacterWindows(0, 0);
                while (g_Menu->transitionEffectState) {
                    MenuRenderFrame();
                }
            }
            g_Menu->pCursors->shouldRender[0] = 1;
            g_Menu->pManager->playTimeDigitsActive = 0;
            needsWindow = 0;
            g_Menu->pManager->shouldRenderWindow[1] = 0;
        }
        g_Menu->pManager->shouldRenderCursors = 1;
        if (reopenList) {
            reopenList = 0;
            g_Menu->input = MENU_INPUT_CONFIRM;
        }
        if (listOpen == 0) {
            switch (g_Menu->input) {
            case MENU_INPUT_BACK:
                active = 0;
                break;
            case MENU_INPUT_CONFIRM:
                MenuCopyEquipmentToPanel(partySlot, isGear);
                listOpen = 1;
                row = 0;
                prevRow = MENU_INVENTORY_NONE;
                prevCol = MENU_INVENTORY_NONE;
                g_Menu->pCursors->shouldRender[0] = 0;
                needsOpen = 1;
                cursorVisible = 1;
                col = 0;
                g_Menu->pManager->shouldRenderArrowCursor[0] = 1;
                break;
            case MENU_INPUT_RIGHT:
            case MENU_INPUT_LEFT:
                if (g_Menu->pManager->currentCharacterIDs[partySlot] == CHARACTER_ID_BILLY) {
                    group ^= 1;
                    prevSlot = 0xFF;
                    needsOpen = 1;
                    slot = 0;
                }
                break;
            case MENU_INPUT_DOWN:
                if (++slot >= MENU_EQUIP_SLOT_COUNT) {
                    slot = 0;
                }
                if (group != 0 && kind != 0 && (u32)(slot - 1) < 2) {
                    slot = MENU_EQUIP_SLOT_COUNT - 1;
                }
                break;
            case MENU_INPUT_UP:
                if (--slot < 0) {
                    slot = MENU_EQUIP_SLOT_COUNT - 1;
                }
                if (0 != group && kind != 0 && (u32)(slot - 1) < 2) {
                    slot = 0;
                }
                break;
            case MENU_INPUT_NEXT:
                if (MenuStepPartySlot(partySlot, MENU_STEP_NEXT, kind) != partySlot) {
                    partySlot = MenuStepPartySlot(partySlot, MENU_STEP_NEXT, kind);
                    group = 0;
                    needsPanel = 0;
                }
                break;
            case MENU_INPUT_PREV:
                if (MenuStepPartySlot(partySlot, MENU_STEP_PREV, kind) != partySlot) {
                    partySlot = MenuStepPartySlot(partySlot, MENU_STEP_PREV, kind);
                    group = 0;
                    needsPanel = 0;
                }
                break;
            }
        } else {
            closeList = 0;
            switch (g_Menu->input) {
            case MENU_INPUT_BACK:
                MenuCopyEquipmentFromPanel(partySlot, isGear);
                cursorVisible = 0;
                g_Menu->pCursors->shouldRender[0] = 1;
                closeList = 1;
                MenuBuildArrowCursorPrim(0, row, 3, 0);
                col = 0;
                prevChar = 0xFF;
                g_Menu->pManager->shouldRenderArrowCursor[0] = 0;
                break;
            case MENU_INPUT_CONFIRM:
                equipResult = MenuEquipItemFromPanel(partySlot, slot, group, kind);
                if (equipResult != 0) {
                    group ^= 1;
                    needsOpen = 1;
                    reopenList = 1;
                    MenuReturnWeaponToInventory(partySlot, kind);
                }
                MenuCopyEquipmentToPanel(partySlot, kind);
                cursorVisible = 0;
                g_Menu->pCursors->shouldRender[0] = 1;
                closeList = 1;
                MenuBuildArrowCursorPrim(0, row, 3, 0);
                prevChar = 0xFF;
                col = 0;
                g_Menu->pManager->shouldRenderArrowCursor[0] = 0;
                break;
            case MENU_INPUT_DOWN:
                if (++col >= MENU_EQUIP_LIST_ROW_COUNT) {
                    col = MENU_EQUIP_LIST_ROW_COUNT - 1;
                    row++;
                    if (row > count) {
                        row = count;
                    }
                }
                break;
            case MENU_INPUT_UP:
                if (--col < 0) {
                    col = 0;
                    if (--row < 0) {
                        row = 0;
                    }
                }
                break;
            }
            if (closeList) {
                col = 0;
                row = 0;
                listOpen = 0;
                prevCol = MENU_INVENTORY_NONE;
                needsOpen = 1;
                needsPanel = 0;
                g_Menu->pStatPrims->deltaDrawn = 0;
            }
        }
    }
    MenuHidePointerCursors();
    MenuFreeArrowCursor(0);
}
