#include "common.h"

#include "main/game.h"
#include "psyq/libapi.h"
#include "system/memory.h"
#include "system/menu.h"

// One page of the inventory window: 8 row panels of MENU_INVENTORY_ROW_ITEM_COUNT items each.
#define MENU_INVENTORY_ROW_ITEM_COUNT 2
#define MENU_INVENTORY_PAGE_ITEM_COUNT 16
// String IDs per row panel of the character list.
#define MENU_CHARACTER_ROW_STRING_COUNT 6
// An item name is three strings: GetStringEntry(pStrings, itemId * 3 + i).
#define MENU_ITEM_NAME_LINE_COUNT 3
// Weapon and accessory slots copied in and out of the equipment panel.
#define MENU_CHARACTER_WEAPON_SLOT_COUNT 5
#define MENU_GEAR_WEAPON_SLOT_COUNT 4
// Entries of MenuDressingRoom.statValues.
#define MENU_STAT_VALUE_COUNT 9
// Scratch buffer one rendered item name image is built in before LoadImage.
#define MENU_COLUMN_IMAGE_SIZE 0x618
// Sprite records at the end of the ability panel: 0x1C holds a copy of the selected
// column's string, 0x1D..0x1F the three strings MenuBuildEquipmentColumn renders.
#define MENU_PANEL_COLUMN_STRING 0x1C
#define MENU_PANEL_HEADING_STRING 0x1E
// Row sprite records at the start of the ability panel; 0xE..0x1B is the shaded copy
// of the same rows that MenuSetAbilityPanelShading walks alongside them.
#define MENU_PANEL_ROW_STRING_COUNT 0xC
// The one character with two weapon slots: its equipment panel carries a second
// weapon slot group, which the left/right input and the weapon move below both
// switch between.
#define MENU_TWO_WEAPON_SLOT_CHARACTER_ID 4
// Slot groups of the equipment panel: one byte per weapon slot, then one per
// extra weapon slot, then one per accessory slot.
#define MENU_PANEL_WEAPON_ID 0x29C
#define MENU_PANEL_EXTRA_WEAPON_IDS 0x2A1
#define MENU_PANEL_ACCESSORY_IDS 0x2A6

extern u8 g_MenuItemRowStringIds[][8]; // 8 u8 string IDs per panel
extern u8 g_MenuCharacterRowStringIds[][6]; // 6 u8 string IDs per panel
extern u16 g_MenuInventoryWindowHeight;
extern u8 g_DressingRoomItemIds[];
extern u8 g_DressingRoomItemQuantities[]; // one quantity per g_DressingRoomItemIds entry
extern s32 g_MenuInventoryRowCount;
extern u16 g_MenuInventoryScrollStep;
extern u8 g_MenuPanelRowXOffsets[];
extern u8 g_MenuColumnRowStringIds[];
extern u8 g_MenuCharactersAllocated;
extern u8 g_MenuRowDigitTextureIds[]; // u8 [13][5] texture ids; the per-character column masks follow it
// One 16-bit column mask per character: column i of a character is drawn in the
// ink colour unless its bit is clear.
extern u16 g_MenuColumnShadeMasks[];
extern u16 g_MenuAbilityListWindowWidth[][2];
extern u16 g_MenuAbilityTotalWindowX[][2];
extern u16 g_MenuAbilityTotalWindowWidth[][2];
extern u8 g_ShopIndex;
extern u16 g_MenuEquipmentSlotRowY[][2];
// The value rows of the two quad groups of the ability panel, one 0x38-byte array per
// group (14 columns each), right after g_MenuEquipmentSlotRowY's own 8 rows.
extern u16 g_MenuPanelValueQuadX[][2];
extern u16 g_MenuPanelValueQuadY[][2];

// One 0x28-byte equipment slot record of pDressingRoom->pCharacterSlots[] (and of
// pGearBlocks[], which uses the same layout), as far as this unit reaches it: the
// flag word a panel reads back and the mp/hp the equipped part costs.
typedef struct {
    /* 0x00 */ u16 flags;
    /* 0x02 */ u8 unk2[0x11];
    /* 0x13 */ u8 mpCost; // subtracted from the wearer's mp once the part is equipped
    /* 0x14 */ u8 unk14[0x10];
    /* 0x24 */ u16 fuelCost; // subtracted from the gear's fuel once the part is equipped
    /* 0x26 */ u8 unk26[0x2];
} MenuEquipmentSlotRecord; // Size: 0x28

void MenuBuildAbilityColumns(u_char partySlot, u_char panelKind);
void MenuBuildEquipmentColumn(u_char partySlot, s32 column, u_char panelKind);
void MenuRunAbilityUseLoop(u_char partySlot, s32 column, u_char panelKind);
void MenuInitializeItemPanel(void);
void MenuCreateScrollHandle(s32 x, s32 y, s32 height);
void MenuBuildArrowCursorPrim(s32 position, s32 topRow, u_char layout, u_char cursorIndex);
void MenuFreeArrowCursor(u_char index);
void MenuStartOpenAnimation(void);
void MenuTweenCharacterWindows(s32 isCreate, s32 isSubmenuOpening);
void MenuSwapInventoryItems(s32 index0, s32 index1);
u_char MenuRunItemUseLoop(s32 topRow, s32 column);
void MenuRenderFrame(void);
void MenuHidePointerCursors(void);
void MenuFreeWindow(s32 index);
void MenuLoadResourceSet(s32 index);
void MenuFreeScrollHandle(void);
void MenuClearBytes(s32 count, void* pBuffer);
void MenuLoadStringsFromIds(s32 count, void* pStringList, void* pStringIdList, void* pUnused);
void MenuSetupPointerCursors(s32 mode);
void MenuInitializeArrowCursor(s32 index);
void MenuCreateShoulderButtonUi(s32 position, s32 forGears);
void MenuCopyGearEquipmentSlots(MenuDressingRoom* pDressingRoom, s32 gearId);
void MenuCreateWindow(u_char index, u_short x, u_short y, u_short width, u_short height, u_char animateOpen, u_char useDefaultMatrix, s32 zIndex, u_char hasScrollBar);
void MenuSetRowQuadVertices(s32 count, void* pRows, void* pStringIds, void* pXOffsets, void* pFlags, u8 row, u8 col, u8 mode);
void MenuFillDressingRoomGearStats(MenuDressingRoom* pDressingRoom, s32 gearId);
void MenuSetPrimShadingMode(POLY_FT4* pPoly, u_char mode);
void MenuSetWindowBorderShading(s32 mode, u_char index);
u16 MenuAndBitMaskLsbFirst(u32 mask, u8 index);
void MenuPlaySoundEffect(u_char soundEffectId);
s32 MenuStepPartySlot(s32 slot, u_char direction, u_char gearScreen);
void MenuBuildItemRows(s32 topRow);
void MenuBuildItemPrims(s32 column, s32 topRow);
void MenuSetAllPrimsShadingMode(s32 shadingMode);
void MenuBuildPartyCharacterPrims(s32 panelKind);
s32 MenuUseItemOnCharacter(MenuDressingRoom* pDressingRoom, u8 characterId, u8 itemId);
void MenuSetStringPrimitives(MenuString* pStringList, s32 index, s32 yOffset, s32 flags);
extern void* GetStringEntry(void* pStringData, u32 index);
extern s32 SystemRenderStringEntry(u8* pSrc, void* pDst, s32 len, s32 mode);
extern u8* GetStringEntryFromBank14(s32 index);
extern u8* GetStringEntryFromBank30(s32 index);
extern u8* GetStringEntryFromBank34(s32 index);
void SystemDecodeGlyphCodesN(u16* pInput, u8* pOutput, int count);
u16 MenuAndBitMaskMsbFirst(u32 mask, u8 index);
void MenuSetStringTexturePrims(MenuString* pString, u_char index, u_char isGear, u_char row);
void MenuSetQuadVertices(SVECTOR* pVertices, u16 x, u16 y, u16 width, u16 height);
void MenuSetFt4QuadVertices(POLY_FT4* pPoly, u_short x, u_short y, u_char u, u_char v, s32 width, s32 height);
void MenuBuildEquipmentRows(u8 partySlot, u8 layout, u8 fromPanel, u8 isGear);
int MenuBuildEquipCandidateRows(u_char partySlot, s32 topRow, s32 equipSlot, u_char isExtraGroup, u_char isGear);
extern u8* GetWeaponName(s32 itemId);
extern u8* GetAccessoryName(s32 itemId);
extern u8* GetGearWeaponName(s32 itemId);
extern u8* GetGearAccessoryName(s32 itemId);
extern u32 MenuAndBitMaskLsbFirst32(u32 mask, u8 index);
u_char MenuEquipItemFromPanel(u_char partySlot, u_char equipSlot, u_char isExtraGroup, u_char isGear);
void MenuDrawStatTable(u8 partySlot, u8 isEquipScreen, u8 showDelta, u8 statGroup);
void MenuApplyEquippedItemBonuses(MenuDressingRoom* pDressingRoom, u8 characterId);
void MenuComputeCharacterStats(MenuDressingRoom* pDressingRoom, u8 characterId);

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
    pItem = &g_Menu->pDressingRoom->pItemsData[g_GameState.itemIDs[topRow * 2 + column]];
    result = 0;
    active = 1;
    refresh = 1;
    flags = pItem->displayFlags;
    if (flags & 0x80) {
        result = 1;
        if (flags & 0x20) {
            result = g_ShopIndex != 0;
        }
    }
    paged = pItem->flags & 1;
    if (result == 0) {
        return result;
    }
    MenuCreateWindow(2, 0x10, 0xE, 0x90, 0xB0, 0, 0, 4, 0);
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
                if (g_Menu->pManager->currentCharacterIDs[i] != 0xFF) {
                    result |= 1 << i;
                    g_Menu->pCursors->shouldRender[i] = 1;
                }
                i++;
                if (i >= 3) {
                    break;
                }
            }
        } else {
            result = 1 << slot;
            g_Menu->pCursors->shouldRender[slot] = 1;
        }
        g_Menu->pManager->shouldRenderCursors = 1;
        if (g_GameState.itemQuantities[topRow * 2 + column] == 0) {
            active = 0;
        }
        if (!active) {
            break;
        }
        switch (g_Menu->input) {
        case 4:
            refresh = 0;
            for (i = 0; i < 3; i++) {
                if (MenuAndBitMaskLsbFirst(result, i) != 0) {
                    if (MenuUseItemOnCharacter(g_Menu->pDressingRoom, g_Menu->pManager->currentCharacterIDs[i],
                                      g_GameState.itemIDs[topRow * 2 + column]) == 0) {
                        refresh |= 1;
                    }
                }
            }
            if (refresh) {
                MenuPlaySoundEffect(0x37);
                if (--g_GameState.itemQuantities[topRow * 2 + column] == 0) {
                    g_GameState.itemIDs[topRow * 2 + column] = 0;
                }
                refresh = 1;
            } else {
                MenuPlaySoundEffect(4);
                refresh = 1;
            }
            break;
        case 5:
            active = 0;
            result = 0;
            break;
        case 1:
            slot = MenuStepPartySlot(slot, 0, 0);
            break;
        case 3:
            slot = MenuStepPartySlot(slot, 1, 0);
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
    for (i = 0; i < 3; i++) {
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
    prevRow = 0xFF;
    col = 0;
    prevCol = 0xFF;
    selectedSlot = 0xFF;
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
            MenuCreateWindow(3, 0xC, 0xA, 0x124, 0x84, 0, 1, 4, 1);
            MenuCreateWindow(4, 8, 0x8F, 0x130, 0x22, 0, 1, 4, 0);
            MenuStartOpenAnimation();
            needsOpen = 0;
            MenuTweenCharacterWindows(0, 0);
        }
        MenuBuildArrowCursorPrim(selectedSlot, row, 1, 1);
        switch (g_Menu->input) {
        case 4:
            if (selectedSlot == 0xFF) {
                selectedSlot = row * 2 + col;
            } else {
                if (row * 2 + col == selectedSlot) {
                    if (MenuRunItemUseLoop(row, col) != 0) {
                        prevRow = 0xFF;
                        prevCol = 0xFF;
                    }
                } else {
                    MenuSwapInventoryItems(row * 2 + col, selectedSlot);
                    prevRow = 0xFF;
                    prevCol = 0xFF;
                }
                selectedSlot = 0xFF;
            }
            break;
        case 5:
            if (selectedSlot == 0xFF) {
                active = 0;
            } else {
                selectedSlot = 0xFF;
            }
            break;
        case 1:
            if (col + 2 >= 0x10) {
                row++;
                if (row > g_MenuInventoryRowCount) {
                    row--;
                }
            } else {
                col = col + 2;
            }
            prevCol = 0xFF;
            break;
        case 3:
            if (col - 2 < 0) {
                row--;
                if (row < 0) {
                    row++;
                }
            } else {
                col = col - 2;
            }
            prevCol = 0xFF;
            break;
        case 0:
            if (col + 1 >= 0x10) {
                row++;
                if (row > g_MenuInventoryRowCount) {
                    row--;
                } else {
                    col = 0xE;
                }
            } else {
                col = col + 1;
            }
            prevCol = 0xFF;
            break;
        case 2:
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
            prevCol = 0xFF;
            break;
        case 9:
            row += 8;
            if (row > g_MenuInventoryRowCount) {
                row = g_MenuInventoryRowCount;
            }
            prevCol = 0xFF;
            break;
        case 10:
            row -= 8;
            if (row < 0) {
                row = 0;
            }
            prevCol = 0xFF;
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
    case 0:
        kind = 2;
        break;
    case 1:
        kind = 5;
        break;
    case 2:
        kind = 6;
        index = 1;
        break;
    }
    MenuLoadStringsFromIds(MENU_ITEM_ROW_STRING_COUNT, g_Menu->itemRowStrings, g_MenuItemRowStringIds[index], g_Menu->pManager->shouldRenderItemRowStrings);
    MenuLoadResourceSet((u8)kind);
    MenuSetupPointerCursors(2);
    MenuCreateShoulderButtonUi(2, panelKind);
}

void MenuFreeAbilityPanel(u_char panelKind) {
    s32 kind;

    MenuFreeWindow(3);
    MenuFreeWindow(4);
    MenuFreeWindow(5);
    MenuFreeWindow(6);
    MenuHidePointerCursors();
    g_Menu->pManager->shouldRenderPanel[0] = 0;
    MenuRenderFrame();
    switch (panelKind & 0xFF) {
    case 0:
        kind = 2;
        break;
    case 1:
        kind = 5;
        break;
    case 2:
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
#define MENU_PANEL_COLUMN_COUNT 0xE
#define MENU_PANEL_MASKED_COLUMN_COUNT 0xC
// The second sprite-record set of MenuAbilityPanel holds one value image per column.
#define MENU_PANEL_VALUE_STRING 0xE
// g_MenuEquipmentSlotRowY rows the two value quad groups are drawn at.
#define MENU_PANEL_VALUE_ROW_Y 8
// Rows of MenuEquipmentSlotRecord a column's mp/fuel cost is read from.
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
#define MENU_GLYPH_DIGIT_ZERO 0x10
#define MENU_GLYPH_BLANK 0xC3

typedef struct {
    /* 0x0000 */ MenuString columnStrings[MENU_PANEL_VALUE_STRING];
    /* 0x0700 */ MenuString valueStrings[MENU_PANEL_VALUE_STRING_COUNT];
} MenuAbilityPanelValueStrings; // Size: 0x1080

void MenuBuildAbilityColumns(u_char partySlot, u_char panelKind) {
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
        case 0:
            if (MenuAndBitMaskMsbFirst(
                    g_GameState.conditionRows[g_Menu->pManager->currentCharacterIDs[partySlot]].characterConditionMask,
                    i) != 0 ||
                i >= MENU_PANEL_MASKED_COLUMN_COUNT) {
                visible = 1;
            }
            break;
        case 1:
            if (MenuAndBitMaskMsbFirst(
                    g_GameState.conditionRows[g_Menu->pManager->currentCharacterIDs[partySlot]].gearConditionMask, i) != 0 ||
                i >= MENU_PANEL_MASKED_COLUMN_COUNT) {
                visible = 1;
            }
            break;
        case 2:
            if ((i & 1) == 0) {
                if (MenuAndBitMaskMsbFirst(
                        g_GameState.conditionRows[g_Menu->pManager->currentCharacterIDs[partySlot]].statusFlags, i / 2) != 0 ||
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
                case 0:
                    g_Menu->pAbilityPanel->strings[i].width = SystemRenderStringEntry(
                        GetStringEntryFromBank14(g_Menu->pManager->currentCharacterIDs[partySlot] * 16 + i), pImage, 0x24, 0);
                    value = ((MenuEquipmentSlotRecord*)
                                 g_Menu->pDressingRoom->pCharacterSlots[g_Menu->pManager->currentCharacterIDs[partySlot]])[i + 22]
                                .mpCost;
                    break;
                case 1:
                    g_Menu->pAbilityPanel->strings[i].width = SystemRenderStringEntry(
                        GetStringEntryFromBank30(
                            g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].gearId * 16 + i),
                        pImage, 0x24, 0);
                    value = ((MenuEquipmentSlotRecord*)
                                 g_Menu->pDressingRoom->pGearBlocks
                                     [g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].gearId])[i + 21]
                                .mpCost;
                    break;
                case 2:
                    g_Menu->pAbilityPanel->strings[i].width = SystemRenderStringEntry(
                        GetStringEntryFromBank34(
                            g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].gearId * 4 + i / 2),
                        pImage, 0x24, 0);
                    available = g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].gearId].fuel;
                    value = ((MenuEquipmentSlotRecord*)
                                 g_Menu->pDressingRoom->pGearBlocks
                                     [g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].gearId])[i / 2 + 37]
                                .fuelCost;
                    count = 4;
                    break;
                }
            } else if (i == MENU_PANEL_MASKED_COLUMN_COUNT) {
                if (panelKind != 2) {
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
                    digitCodes[k * 2] = digit + MENU_GLYPH_DIGIT_ZERO;
                    didRound = 1;
                    number -= digit * placeValues[j];
                } else {
                    digitCodes[k * 2] = MENU_GLYPH_BLANK;
                }
            }
            digitCodes[k * 2] = (number % 10) + MENU_GLYPH_DIGIT_ZERO;
            SystemDecodeGlyphCodesN((u16*)digitCodes, stringBuffer, count);
            ((MenuAbilityPanelValueStrings*)g_Menu->pAbilityPanel)->valueStrings[i].width =
                SystemRenderStringEntry(stringBuffer, pImage, 0x24, 1);
            rect.x = (i & 1) * MENU_VALUE_IMAGE_COLUMN_PITCH + 0x180;
            rect.y = (i / 2) * MENU_VALUE_IMAGE_HEIGHT + 0x80;
            rect.w = MENU_VALUE_IMAGE_WIDTH;
            rect.h = MENU_VALUE_IMAGE_HEIGHT;
            LoadImage(&rect, pImage);
            DrawSync(0);
            shade = 0x80;
            if (i < MENU_PANEL_MASKED_COLUMN_COUNT) {
                switch (panelKind) {
                case 0:
                    if (MenuAndBitMaskLsbFirst(g_MenuColumnShadeMasks[g_Menu->pManager->currentCharacterIDs[partySlot]], i) != 0) {
                        if (available < value) {
                            shade = 0;
                        }
                    } else {
                        shade = 0;
                    }
                    break;
                case 1:
                    shade = 0;
                    break;
                case 2:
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
                g_Menu->pAbilityPanel->strings[MENU_PANEL_VALUE_STRING + i].vertices, g_MenuPanelValueQuadX[i][0],
                g_MenuPanelValueQuadY[i][0],
                ((MenuAbilityPanelValueStrings*)g_Menu->pAbilityPanel)->valueStrings[i].width, MENU_VALUE_IMAGE_HEIGHT);
            g_Menu->pAbilityPanel->strings[i].renderContext = g_Menu->renderContext;
            ((MenuAbilityPanelValueStrings*)g_Menu->pAbilityPanel)->valueStrings[i].renderContext = g_Menu->renderContext;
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
    g_Menu->pManager->shouldRenderPanel[0] = 1;
}
// Fills one column of the ability panel: renders the column's two heading strings into a
// scratch buffer, uploads them, points the four tail sprite records at them, then copies
// the selected column's record into MENU_PANEL_COLUMN_STRING and sets the row flags the
// prim adder in misc5 renders. panelKind selects the panel kind (item / gear list / gear two
// columns) and with it the string id base and the dressing room record block.
// column is s32, not u_char: the body masks it itself, and a u_char parameter makes cc1
// zero-extend it once more before the first use (483 insns against retail's 482).
void MenuBuildEquipmentColumn(u_char partySlot, s32 column, u_char panelKind) {
    u8* pImage;
    MenuEquipmentSlotRecord* pRecord;
    RECT rect;
    u_int flags;
    u16 stringId;
    u16 row;
    s32 i;

    switch (panelKind) {
    case 0:
        stringId = (g_Menu->pManager->currentCharacterIDs[partySlot] << 5) + (column & 0xFF) * 2;
        break;
    case 1:
        stringId = (g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].gearId << 5) + (column & 0xFF) * 2;
        break;
    case 2:
        stringId = g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].gearId * 8 + (column & 0xFE);
        break;
    }
    if (g_Menu->pAbilityPanel->columnFlags[column & 0xFF] != 0) {
        pImage = HeapAlloc(MENU_COLUMN_IMAGE_SIZE, 0);
        bzero(pImage, MENU_COLUMN_IMAGE_SIZE);
        g_Menu->pAbilityPanel->strings[MENU_PANEL_HEADING_STRING].width =
            SystemRenderStringEntry(GetStringEntry(g_Menu->pAbilityPanel->pStringData, stringId), pImage, 0x39, 0);
        g_Menu->pAbilityPanel->strings[MENU_PANEL_HEADING_STRING + 1].width =
            SystemRenderStringEntry(GetStringEntry(g_Menu->pAbilityPanel->pStringData, stringId + 1), pImage, 0x39, 1);
        rect.x = 0x140;
        rect.y = 0x4E;
        rect.w = 0x3C;
        rect.h = 0xD;
        LoadImage(&rect, pImage);
        DrawSync(0);
        MenuSetStringPrimitives(&g_Menu->pAbilityPanel->strings[MENU_PANEL_HEADING_STRING], 0, 0, 0);
        MenuSetFt4QuadVertices(&g_Menu->pAbilityPanel->strings[MENU_PANEL_HEADING_STRING].polys[g_Menu->renderContext],
                               0x1C, 0x9E, 0, 0x4E,
                               g_Menu->pAbilityPanel->strings[MENU_PANEL_HEADING_STRING].width, 0xD);
        MenuSetQuadVertices(g_Menu->pAbilityPanel->strings[MENU_PANEL_HEADING_STRING].vertices, 0x1C, 0x9E,
                            g_Menu->pAbilityPanel->strings[MENU_PANEL_HEADING_STRING].width, 0xD);
        MenuSetStringPrimitives(&g_Menu->pAbilityPanel->strings[MENU_PANEL_HEADING_STRING + 1], 1, 0, 0);
        MenuSetFt4QuadVertices(&g_Menu->pAbilityPanel->strings[MENU_PANEL_HEADING_STRING + 1].polys[g_Menu->renderContext],
                               0x1C, 0xAE, 0, 0x4E,
                               g_Menu->pAbilityPanel->strings[MENU_PANEL_HEADING_STRING + 1].width, 0xD);
        MenuSetQuadVertices(g_Menu->pAbilityPanel->strings[MENU_PANEL_HEADING_STRING + 1].vertices, 0x1C, 0xAE,
                            g_Menu->pAbilityPanel->strings[MENU_PANEL_HEADING_STRING + 1].width, 0xD);
        HeapFree(pImage);
        memmove(&g_Menu->pAbilityPanel->strings[MENU_PANEL_COLUMN_STRING],
                &g_Menu->pAbilityPanel->strings[column & 0xFF], sizeof(MenuString));
        MenuSetQuadVertices(g_Menu->pAbilityPanel->strings[MENU_PANEL_COLUMN_STRING].vertices, 0x12, 0x8E,
                            g_Menu->pAbilityPanel->strings[column & 0xFF].width, 0xD);
        ((P_TAG*)&g_Menu->pAbilityPanel->strings[MENU_PANEL_COLUMN_STRING].polys[g_Menu->renderContext])->r0 = 0x80;
        ((P_TAG*)&g_Menu->pAbilityPanel->strings[MENU_PANEL_COLUMN_STRING].polys[g_Menu->renderContext])->g0 = 0x80;
        ((P_TAG*)&g_Menu->pAbilityPanel->strings[MENU_PANEL_COLUMN_STRING].polys[g_Menu->renderContext])->b0 = 0x80;
        SetSemiTrans(&g_Menu->pAbilityPanel->strings[MENU_PANEL_COLUMN_STRING].polys[g_Menu->renderContext], 0);
        MenuClearBytes(MENU_ITEM_ROW_STRING_COUNT, g_Menu->pManager->shouldRenderItemRowStrings);
        switch (panelKind) {
        case 0:
            pRecord = (MenuEquipmentSlotRecord*)g_Menu->pDressingRoom->pCharacterSlots[g_Menu->pManager->currentCharacterIDs[partySlot]]
                      + (column & 0xFF) + 22;
            break;
        case 1:
            pRecord = (MenuEquipmentSlotRecord*)
                          g_Menu->pDressingRoom->pGearBlocks
                              [g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].gearId]
                      + (column & 0xFF) + 21;
            break;
        case 2:
            pRecord = (MenuEquipmentSlotRecord*)
                          g_Menu->pDressingRoom->pGearBlocks
                              [g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].gearId]
                      + ((u32)(column & 0xFF) >> 1) + 37;
            break;
        }
        flags = pRecord->flags;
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
        g_Menu->pAbilityPanel->shouldRenderColumnHeadings = 1;
        g_Menu->pManager->shouldRenderItemRowStrings[6] = 1;
        g_Menu->pManager->shouldRenderItemRowStrings[7] = 1;
    } else {
        g_Menu->pAbilityPanel->shouldRenderColumnHeadings = 0;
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
        if (*(u8*)((u8*)g_Menu->pAbilityPanel + (i * 0x80 + rc * 0x28) + 4) != 0x20) {
            MenuSetPrimShadingMode(&((MenuString*)g_Menu->pAbilityPanel)[i].polys[rc], shadingMode);
            pPoly = &((MenuString*)g_Menu->pAbilityPanel)[MENU_PANEL_SHADED_ROW_STRING + i].polys[((MenuAbilityPanelRowStrings*)g_Menu->pAbilityPanel)->shadedRowStrings[i].renderContext];
            MenuSetPrimShadingMode(pPoly, shadingMode);
        }
    }
    MenuSetPrimShadingMode(&g_Menu->arrowCursors[0]->polys[g_Menu->arrowCursors[0]->renderContext], shadingMode);
    MenuSetPrimShadingMode(&((MenuString*)g_Menu->pAbilityPanel)[MENU_PANEL_COLUMN_STRING].polys[((MenuString*)g_Menu->pAbilityPanel)[MENU_PANEL_COLUMN_STRING].renderContext], shadingMode);
    for (i = 0; i < 2; i++) {
        MenuSetPrimShadingMode(&((MenuString*)g_Menu->pAbilityPanel)[MENU_PANEL_HEADING_STRING + i].polys[((MenuAbilityPanelRowStrings*)g_Menu->pAbilityPanel)->headingStrings[i].renderContext], shadingMode);
    }
}

void MenuRunAbilityUseLoop(u_char partySlot, s32 column, u_char panelKind) {
    MenuPointerCursors* pCursors;
    MenuEquipmentSlotRecord* pRecord;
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
    case 0:
        pRecord = (MenuEquipmentSlotRecord*)g_Menu->pDressingRoom->pCharacterSlots[g_Menu->pManager->currentCharacterIDs[partySlot]] + column + 22;
        break;
    case 1:
        pRecord = (MenuEquipmentSlotRecord*)g_Menu->pDressingRoom->pGearBlocks[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].gearId] + column + 21;
        break;
    case 2:
        heightAdd = 0x18;
        pRecord = (MenuEquipmentSlotRecord*)g_Menu->pDressingRoom->pGearBlocks[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].gearId] + column + 37;
        charSlot = partySlot;
        break;
    }
    MenuCreateWindow(2, 0x10, 0xE, 0x90 + heightAdd, 0xB0, 0, 0, 4, 0);
    flag = pRecord->flags & 1;
    while (mask) {
        MenuRenderFrame();
        if (refresh) {
            MenuBuildAbilityColumns(partySlot, panelKind);
            MenuBuildEquipmentColumn(partySlot, (u8)column, panelKind);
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
                if (i >= 3) {
                    break;
                }
            }
        } else {
            mask = 1 << charSlot;
            g_Menu->pCursors->shouldRender[charSlot] = 1;
        }
        g_Menu->pManager->shouldRenderCursors = 1;
        if (panelKind != 2) {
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
        case 5:
            mask = 0;
            break;
        case 4:
            found = 0;
            for (i = 0, refresh = 0; i < 3; i++) {
                if (MenuAndBitMaskLsbFirst(mask, i) == 0) {
                    refresh = 0;
                    continue;
                }
                if (panelKind != 2) {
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
                    MenuApplyDressingRoomSlotHpBonus(g_Menu->pDressingRoom, g_Menu->pManager->currentCharacterIDs[partySlot], g_Menu->pManager->currentCharacterIDs[i], column, panelKind);
                }
                refresh = 0;
            }
            if (found) {
                if (panelKind != 2) {
                    g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].mp -= pRecord->mpCost;
                } else {
                    g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].gearId].fuel -= pRecord->fuelCost;
                }
                MenuPlaySoundEffect(0x37);
                refresh = 1;
            } else {
                MenuPlaySoundEffect(4);
                refresh = 1;
            }
            break;
        case 1:
            if (panelKind == 0) {
                charSlot = MenuStepPartySlot(charSlot, 0, 0);
            }
            break;
        case 3:
            if (panelKind == 0) {
                charSlot = MenuStepPartySlot(charSlot, 1, 0);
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
        for (i = 0; i < 3; i++) {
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
    prevCol = 0xFF;
    slot = partySlot;
    prevSlot = 0xFF;
    kind = panelKind;
    MenuCreateAbilityPanel(kind);
    MenuInitializeArrowCursor(0);
    while (active) {
        MenuRenderFrame();
        if (slot != prevSlot) {
            MenuBuildAbilityColumns(slot, panelKind);
            prevSlot = slot;
            prevCol = 0xFF;
        }
        MenuBuildArrowCursorPrim(col, 0, 2, 0);
        if (col != prevCol) {
            column = col;
            MenuBuildEquipmentColumn(slot, column, panelKind);
            prevCol = col;
        }
        if (needsOpen) {
            MenuCreateWindow(6, 0x10, 0xA, g_MenuAbilityListWindowWidth[kind][0], 0x70, 0, 1, 4, 0);
            MenuCreateWindow(5, 0xC, 0x86, 0xAC, 0x38, 0, 1, 4, 0);
            MenuCreateWindow(4, g_MenuAbilityTotalWindowX[kind][0], 0xA6, g_MenuAbilityTotalWindowWidth[kind][0], 0x18, 0, 1, 4, 0);
            MenuCreateWindow(3, 0xC8, 0x86, 0x50, 0x18, 0, 1, 4, 0);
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
        case 4:
            if (g_Menu->pAbilityPanel->columnFlags[col] & 0x80) {
                MenuRunAbilityUseLoop(slot, col, panelKind);
                prevSlot = 0xFF;
                prevCol = 0xFF;
            }
            break;
        case 5:
            active = 0;
            break;
        case 0:
            if (kind != 2) {
                col++;
                if (col >= 0xC) {
                    col = 0xB;
                }
            }
            break;
        case 2:
            if (kind != 2) {
                col--;
                if (col < 0) {
                    col = 0;
                }
            }
            break;
        case 1:
            if (col + 2 < 0xC) {
                col += 2;
            }
            break;
        case 3:
            if (col - 2 >= 0) {
                col -= 2;
            }
            break;
        case 9:
            slot = MenuStepPartySlot(slot, 0, panelKind);
            break;
        case 10:
            slot = MenuStepPartySlot(slot, 1, panelKind);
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

void MenuInitializeCharacterSpriteRecords(u32 isGear) {
    MenuManager* pManager;

    g_Menu->pCharacterSpriteRecords = HeapAlloc(sizeof(MenuCharacterSpriteRecords), 0);
    bzero(g_Menu->pCharacterSpriteRecords, sizeof(MenuCharacterSpriteRecords));
    pManager = g_Menu->pManager;
    MenuLoadStringsFromIds(MENU_CHARACTER_ROW_STRING_COUNT, g_Menu->characterRowStrings, g_MenuCharacterRowStringIds[isGear & 0xFF], pManager->shouldRenderCharacterRowStrings);
    MenuLoadResourceSet(7);
    MenuSetupPointerCursors(3);
    MenuInitializeArrowCursor(0);
    MenuCreateShoulderButtonUi(1, isGear & 0xFF);
}

void MenuFreeCharacterSpriteRecords(void) {
    g_Menu->pManager->shouldRenderPanel[2] = 0;
    MenuFreeWindow(2);
    MenuFreeWindow(3);
    MenuFreeWindow(4);
    MenuFreeWindow(5);
    MenuRenderFrame();
    MenuClearBytes(MENU_CHARACTER_ROW_STRING_COUNT, &g_Menu->pManager->shouldRenderItemRowStrings[8]);
    MenuLoadResourceSet(7 | MENU_PANEL_FREE_OFFSET);
    HeapFree(g_Menu->pCharacterSpriteRecords);
    MenuFreeScrollHandle();
}

void MenuFreeEquipMenu(void) {
    g_Menu->pManager->shouldRenderStatTable = 0;
    g_Menu->pManager->shouldRenderPanel[1] = 0;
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
        MenuSetRowQuadVertices(MENU_CHARACTER_ROW_STRING_COUNT, g_Menu->characterRowStrings, g_MenuCharacterRowStringIds[isGear & 0xFF], g_MenuPanelRowXOffsets,
                      g_Menu->pManager->shouldRenderCharacterRowStrings, (u8)i, (u8)i, 3);
    }

    if (g_Menu->pManager->shouldRenderWindow[4] != 0) {
        MenuFreeWindow(4);
    }

    MenuCreateWindow(4, 0x10, 0xC, 0x80, label, 0, 1, 4, 0);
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
            pSlotWeapon = &g_Menu->pDressingRoom->pWeaponsData[((u8*)g_Menu->pEquipmentPanel + equipSlot)[MENU_PANEL_WEAPON_ID]];
        } else {
            page = equipSlot + 1;
            limit = MAX_INVENTORY_WEAPONS;
            pSlotGearWeapon = &g_Menu->pDressingRoom->pGearWeapons[((u8*)g_Menu->pEquipmentPanel + equipSlot)[MENU_PANEL_WEAPON_ID]];
        }
    } else if (isGear == 0) {
        if (equipSlot != 0) {
            page = 5;
            limit = MAX_INVENTORY_ACCESSORIES;
            i = 0;
            groupMask = 0;
            pAccessory = &g_Menu->pDressingRoom->pAccessoriesData[((u8*)g_Menu->pEquipmentPanel + equipSlot)[MENU_PANEL_ACCESSORY_IDS - 1]];
            slotGroup = pAccessory->equipGroup;
            for (; i < MENU_ACCESSORY_SLOT_COUNT; i++) {
                pAccessory = &g_Menu->pDressingRoom->pAccessoriesData[((u8*)g_Menu->pEquipmentPanel + i)[MENU_PANEL_ACCESSORY_IDS]];
                groupMask |= pAccessory->equipGroup;
            }
        } else {
            page = 0;
            limit = MAX_INVENTORY_WEAPONS;
        }
    } else {
        if (equipSlot != 0) {
            page = 5;
            limit = MAX_INVENTORY_ITEMS;
            i = 0;
            groupMask = 0;
            pGearAccessory = &g_Menu->pDressingRoom->pGearAccessories[((u8*)g_Menu->pEquipmentPanel + equipSlot)[MENU_PANEL_ACCESSORY_IDS - 1]];
            slotGroup = pGearAccessory->equipGroup;
            for (; i < MENU_ACCESSORY_SLOT_COUNT; i++) {
                pGearAccessory = &g_Menu->pDressingRoom->pGearAccessories[((u8*)g_Menu->pEquipmentPanel + i)[MENU_PANEL_ACCESSORY_IDS]];
                groupMask |= pGearAccessory->equipGroup;
            }
        } else {
            page = 0;
            limit = MAX_INVENTORY_WEAPONS;
        }
    }

    for (i = 0; i < MAX_INVENTORY_ACCESSORIES; i++) {
        g_DressingRoomItemIds[i] = 0;
        g_DressingRoomItemQuantities[i] = 0;
    }

    count = page == 5;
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
            case 0:
                if (MenuAndBitMaskLsbFirst(pWeapon->equipFlags, g_Menu->pManager->currentCharacterIDs[partySlot]) != 0
                    && pWeapon->equipGroup < 5 && g_GameState.weaponIDs[i] < 0x32) {
                    flag = 1;
                }
                break;
            case 1:
            case 2:
            case 3:
            case 4:
                if (MenuAndBitMaskLsbFirst(pWeapon->equipFlags, g_Menu->pManager->currentCharacterIDs[partySlot]) != 0
                    && pWeapon->equipGroup == pSlotWeapon->equipGroup && g_GameState.weaponIDs[i] >= 0x32) {
                    flag = 1;
                }
                break;
            case 5:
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
            case 0:
                if (MenuAndBitMaskLsbFirst32(pGearWeapon->equipFlags, g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].gearId) != 0
                    && pGearWeapon->equipGroup < 5 && g_GameState.gearWeaponsIds[i] < 0x32) {
                    flag = 1;
                }
                break;
            case 1:
            case 2:
            case 3:
            case 4:
                if (MenuAndBitMaskLsbFirst32(pGearWeapon->equipFlags, g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].gearId) != 0
                    && pGearWeapon->equipGroup == pSlotGearWeapon->equipGroup && g_GameState.gearWeaponsIds[i] >= 0x32) {
                    flag = 1;
                }
                break;
            case 5:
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
                if (page != 5) {
                    g_DressingRoomItemIds[count] = g_GameState.weaponIDs[i];
                    g_DressingRoomItemQuantities[count] = g_GameState.weaponQuantities[i];
                } else {
                    g_DressingRoomItemIds[count] = g_GameState.accessoryIDs[i];
                    g_DressingRoomItemQuantities[count] = g_GameState.accessoryQuantities[i];
                }
            } else {
                if (page != 5) {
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

    pWorkspace = HeapAlloc(0x3F6, 0);
    for (i = 0; i < 8; i++) {
        if (g_DressingRoomItemIds[topRow + i] != 0) {
            if (isGear == 0) {
                if (page != 5) {
                    g_Menu->pCharacterSpriteRecords->itemNameStrings[i].width = SystemRenderStringEntry(GetWeaponName(g_DressingRoomItemIds[topRow + i]), pWorkspace, 0x24, 0);
                } else {
                    g_Menu->pCharacterSpriteRecords->itemNameStrings[i].width = SystemRenderStringEntry(GetAccessoryName(g_DressingRoomItemIds[topRow + i]), pWorkspace, 0x24, 0);
                }
            } else {
                if (page != 5) {
                    g_Menu->pCharacterSpriteRecords->itemNameStrings[i].width = SystemRenderStringEntry(GetGearWeaponName(g_DressingRoomItemIds[topRow + i]), pWorkspace, 0x24, 0);
                } else {
                    g_Menu->pCharacterSpriteRecords->itemNameStrings[i].width = SystemRenderStringEntry(GetGearAccessoryName(g_DressingRoomItemIds[topRow + i]), pWorkspace, 0x24, 0);
                }
            }
            if (g_DressingRoomItemQuantities[topRow + i] / 10 != 0) {
                digitCodes[0] = g_DressingRoomItemQuantities[topRow + i] / 10 + 0x10;
            } else {
                digitCodes[0] = 0xC3;
            }
            digitCodes[2] = g_DressingRoomItemQuantities[topRow + i] % 10 + 0x10;
            SystemDecodeGlyphCodesN((u16*)digitCodes, text, 2);
            g_Menu->pCharacterSpriteRecords->itemQuantityStrings[i].width = SystemRenderStringEntry(text, pWorkspace, 0x24, 1);
            rect.x = 0x180 + (i & 1) * 0x18;
            rect.y = 0x80 + (i / 2) * FONT_LETTER_HEIGHT;
            rect.w = 0x28;
            rect.h = FONT_LETTER_HEIGHT;
            LoadImage(&rect, pWorkspace);
            DrawSync(0);
            MenuSetStringPrimitives(&g_Menu->pCharacterSpriteRecords->itemNameStrings[i], i, 0x80, 0x81);
            MenuSetStringPrimitives(&g_Menu->pCharacterSpriteRecords->itemQuantityStrings[i], i, 0x80, 0x82);
            MenuSetQuadVertices(g_Menu->pCharacterSpriteRecords->itemNameStrings[i].vertices, 0xA8, 0x12 + i * FONT_LETTER_HEIGHT, g_Menu->pCharacterSpriteRecords->itemNameStrings[i].width, FONT_LETTER_HEIGHT);
            MenuSetQuadVertices(g_Menu->pCharacterSpriteRecords->itemQuantityStrings[i].vertices, 0x10C, 0x12 + i * FONT_LETTER_HEIGHT, g_Menu->pCharacterSpriteRecords->itemQuantityStrings[i].width, FONT_LETTER_HEIGHT);
            g_Menu->pCharacterSpriteRecords->itemNameStrings[i].renderContext = g_Menu->renderContext;
            g_Menu->pCharacterSpriteRecords->itemQuantityStrings[i].renderContext = g_Menu->renderContext;
            g_Menu->pCharacterSpriteRecords->shouldRenderRows[i] = 1;
        } else {
            g_Menu->pCharacterSpriteRecords->shouldRenderRows[i] = 0;
        }
    }
    HeapFree(pWorkspace);
    MenuSetStringTexturePrims(&g_Menu->pCharacterSpriteRecords->nameString, partySlot, isGear, 0);
    count -= 8;
    g_Menu->pManager->shouldRenderPanel[2] = 1;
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
// weapon slots (id MENU_TWO_WEAPON_SLOT_CHARACTER_ID) and the slot is taken.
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
            pPanelItem = (u_char*)g_Menu->pEquipmentPanel + MENU_PANEL_EXTRA_WEAPON_IDS;
            panelItem = pPanelItem[equipSlot];
            pSlot = &g_GameState.characters[characterId].extraWeaponIds[equipSlot];
            slotItem = *pSlot;
            newItem = panelItem;
            if (slotItem != 0) {
                // No GameState field covers 0x2286/0x22B6: one byte per weapon id,
                // clamped to the inventory maximum.
                if (((u_char*)&g_GameState)[0x2286 + *pSlot] < MAX_INVENTORY_WEAPONS) {
                    newItem = 0;
                }
                ((u_char*)&g_GameState)[0x2286 + *pSlot] = MAX_INVENTORY_WEAPONS;
            } else {
                *pSlot = newItem;
                updated = 0;
            }
        } else {
            characterId = g_Menu->pManager->currentCharacterIDs[partySlot];
            pPanelItem = (u_char*)g_Menu->pEquipmentPanel + MENU_PANEL_EXTRA_WEAPON_IDS;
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
                if (((u_char*)&g_GameState)[0x22B6 + *pSlot] < MAX_INVENTORY_WEAPONS) {
                    newItem = 0;
                }
                ((u_char*)&g_GameState)[0x22B6 + *pSlot] = MAX_INVENTORY_WEAPONS;
            }
        }
    } else if (isGear == 0) {
        if (equipSlot == 0) {
            characterId = g_Menu->pManager->currentCharacterIDs[partySlot];
            slotItem = g_GameState.characters[characterId].weaponId[0];
            newItem = ((u_char*)g_Menu->pEquipmentPanel)[MENU_PANEL_WEAPON_ID];
            if (slotItem == 0) {
                g_GameState.characters[characterId].weaponId[0] = newItem;
                updated = 0;
            } else if (characterId == MENU_TWO_WEAPON_SLOT_CHARACTER_ID) {
                result = 1;
            }
        } else {
            characterId = g_Menu->pManager->currentCharacterIDs[partySlot];
            slotItem = g_GameState.characters[characterId].accessorySlots[equipSlot - 1];
            newItem = ((u_char*)g_Menu->pEquipmentPanel + equipSlot)[MENU_PANEL_ACCESSORY_IDS - 1];
            pIds = g_GameState.accessoryIDs;
            pQuantities = g_GameState.accessoryQuantities;
            count = MAX_INVENTORY_ACCESSORIES;
        }
    } else {
        if (equipSlot == 0) {
            characterId = g_Menu->pManager->currentCharacterIDs[partySlot];
            gearId = g_GameState.characters[characterId].gearId;
            slotItem = g_GameState.gears[gearId].weaponId[0];
            newItem = ((u_char*)g_Menu->pEquipmentPanel)[MENU_PANEL_WEAPON_ID];
            if (slotItem == 0) {
                g_GameState.gears[gearId].weaponId[0] = newItem;
                updated = 0;
            } else if (characterId == MENU_TWO_WEAPON_SLOT_CHARACTER_ID) {
                result = 1;
            }
        } else {
            characterId = g_Menu->pManager->currentCharacterIDs[partySlot];
            gearId = g_GameState.characters[characterId].gearId;
            slotItem = g_GameState.gears[gearId].accessorySlots[equipSlot - 1];
            pPanelItem = (u_char*)g_Menu->pEquipmentPanel + (MENU_PANEL_ACCESSORY_IDS - 1);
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
        ((u16*)((u8*)g_Menu->pEquipmentPanel + 0x280))[i] = g_Menu->pDressingRoom->statValues[i];
    }

    if (isGear == 0) {
        for (i = 0; i < MENU_CHARACTER_WEAPON_SLOT_COUNT; i++) {
            ((u8*)g_Menu->pEquipmentPanel + i)[MENU_PANEL_WEAPON_ID] =
                g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].weaponId[i];
            ((u8*)g_Menu->pEquipmentPanel + i)[MENU_PANEL_EXTRA_WEAPON_IDS] =
                g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].extraWeaponIds[i];
            ((u8*)g_Menu->pEquipmentPanel + i)[MENU_PANEL_ACCESSORY_IDS] =
                g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].accessorySlots[i];
        }
    } else {
        for (i = 0; i < MENU_GEAR_WEAPON_SLOT_COUNT; i++) {
            ((u8*)g_Menu->pEquipmentPanel + i)[MENU_PANEL_WEAPON_ID] =
                g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].gearId].weaponId[i];
            ((u8*)g_Menu->pEquipmentPanel + i)[MENU_PANEL_EXTRA_WEAPON_IDS] =
                g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].gearId].extraWeaponIds[i];
            ((u8*)g_Menu->pEquipmentPanel + i)[MENU_PANEL_ACCESSORY_IDS] =
                g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].gearId].accessorySlots[i];
        }
    }
}

void MenuCopyEquipmentFromPanel(u_char partySlot, u_char isGear) {
    s32 i;

    if (isGear == 0) {
        for (i = 0; i < MENU_CHARACTER_WEAPON_SLOT_COUNT; i++) {
            g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].weaponId[i] =
                ((u8*)g_Menu->pEquipmentPanel + i)[MENU_PANEL_WEAPON_ID];
            g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].extraWeaponIds[i] =
                ((u8*)g_Menu->pEquipmentPanel + i)[MENU_PANEL_EXTRA_WEAPON_IDS];
        }
        for (i = 0; i < MENU_ACCESSORY_SLOT_COUNT; i++) {
            g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].accessorySlots[i] =
                ((u8*)g_Menu->pEquipmentPanel + i)[MENU_PANEL_ACCESSORY_IDS];
        }
    } else {
        for (i = 0; i < MENU_GEAR_WEAPON_SLOT_COUNT; i++) {
            g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].gearId].weaponId[i] =
                ((u8*)g_Menu->pEquipmentPanel + i)[MENU_PANEL_WEAPON_ID];
            g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].gearId].extraWeaponIds[i] =
                ((u8*)g_Menu->pEquipmentPanel + i)[MENU_PANEL_EXTRA_WEAPON_IDS];
        }
        for (i = 0; i < MENU_ACCESSORY_SLOT_COUNT; i++) {
            g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].gearId].accessorySlots[i] =
                ((u8*)g_Menu->pEquipmentPanel + i)[MENU_PANEL_ACCESSORY_IDS];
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
            pStrings = g_Menu->pCharacterSpriteRecords->pStringLists[0];
            if (showEquipped != 0) {
                if (isExtraGroup == 0) {
                    itemId = g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].weaponId[0];
                } else {
                    itemId = g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].extraWeaponIds[equipSlot];
                }
            }
            break;
        case 1:
            pStrings = g_Menu->pCharacterSpriteRecords->pStringLists[1];
            if (showEquipped != 0) {
                itemId = g_GameState.characters[g_Menu->pManager->currentCharacterIDs[partySlot]].accessorySlots[equipSlot - 1];
            }
            break;
        case 2:
            pStrings = g_Menu->pCharacterSpriteRecords->pStringLists[2];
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
            pStrings = g_Menu->pCharacterSpriteRecords->pStringLists[3];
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
                g_Menu->pCharacterSpriteRecords->slotStrings[i].width = SystemRenderStringEntry(GetStringEntry(pStrings, itemId * MENU_ITEM_NAME_LINE_COUNT + i),
                    pBuf, 0x24, 0);
                rect.x = 0x180 + ((i + 8) & 1) * 0x18;
                rect.y = 0x80 + ((i + 8) / 2) * FONT_LETTER_HEIGHT;
                rect.w = 0x28;
                rect.h = FONT_LETTER_HEIGHT;
                LoadImage(&rect, (u_long*)pBuf);
                DrawSync(0);
                MenuSetStringPrimitives(&g_Menu->pCharacterSpriteRecords->slotStrings[i], i + 8, 0x80, 0x81);
                MenuSetQuadVertices(g_Menu->pCharacterSpriteRecords->slotStrings[i].vertices, 0x10, i * 0x10 + 0x96,
                    g_Menu->pCharacterSpriteRecords->slotStrings[i].width, FONT_LETTER_HEIGHT);
                g_Menu->pCharacterSpriteRecords->slotStrings[i].renderContext = g_Menu->renderContext;
            }
            g_Menu->pCharacterSpriteRecords->shouldRenderStrings880[0] = 1;
            HeapFree(pBuf);
            return;
        }
    }
    g_Menu->pCharacterSpriteRecords->shouldRenderStrings880[0] = 0;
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
    u16* pSlotY;
    s32 slotRow;

    active = 1;
    needsWindow = 1;
    needsOpen = 1;
    group = 0;
    prevChar = 0xFF;
    slot = 0;
    prevSlot = 0xFF;
    col = 0;
    prevCol = 0xFF;
    needsPanel = 0;
    cursorVisible = 0;
    reopenList = 0;
    listOpen = 0;
    prevRow = 0xFF;
    row = 0;
    kind = isGear;

    g_Menu->pManager->shouldRenderGearWindow = 0;
    MenuInitializeCharacterSpriteRecords(isGear);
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
            if (kind == 0) {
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
            slotRow = group * 4 + slot;
            (&g_Menu->pCursors->polysCursor[g_Menu->pCursors->renderContexts[0]])->x0 = 0x8C,
            (&g_Menu->pCursors->polysCursor[g_Menu->pCursors->renderContexts[0]])->y0 = (pSlotY = &g_MenuEquipmentSlotRowY[group * 4 + slot][0])[0],
            (&g_Menu->pCursors->polysCursor[g_Menu->pCursors->renderContexts[0]])->x1 = 0x8C + 0x10,
            (&g_Menu->pCursors->polysCursor[g_Menu->pCursors->renderContexts[0]])->y1 = (pSlotY = &g_MenuEquipmentSlotRowY[slotRow][0])[0],
            (&g_Menu->pCursors->polysCursor[g_Menu->pCursors->renderContexts[0]])->x2 = 0x8C,
            (&g_Menu->pCursors->polysCursor[g_Menu->pCursors->renderContexts[0]])->y2 = (pSlotY = &g_MenuEquipmentSlotRowY[slotRow][0])[0] + 0x10,
            (&g_Menu->pCursors->polysCursor[g_Menu->pCursors->renderContexts[0]])->x3 = 0x8C + 0x10,
            (&g_Menu->pCursors->polysCursor[g_Menu->pCursors->renderContexts[0]])->y3 = (pSlotY = &g_MenuEquipmentSlotRowY[group * 4 + slot][0])[0] + 0x10;
            prevSlot = slot;
            prevChar = partySlot;
        }
        if (needsWindow) {
            MenuCreateWindow(2, 0x94, 0xA, 0x94, 0x74, 0, 1, 4, 1);
            MenuCreateWindow(3, 0x6C, 0x87, 0xC4, 0x48, 0, 1, 4, 0);
            MenuCreateWindow(5, 8, 0x8E, 0x60, 0x40, 0, 1, 4, 0);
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
                prevRow = 0xFF;
                prevCol = 0xFF;
                g_Menu->pCursors->shouldRender[0] = 0;
                needsOpen = 1;
                cursorVisible = 1;
                col = 0;
                g_Menu->pManager->shouldRenderArrowCursor[0] = 1;
                break;
            case MENU_INPUT_RIGHT:
            case MENU_INPUT_LEFT:
                if (g_Menu->pManager->currentCharacterIDs[partySlot] == MENU_TWO_WEAPON_SLOT_CHARACTER_ID) {
                    group ^= 1;
                    prevSlot = 0xFF;
                    needsOpen = 1;
                    slot = 0;
                }
                break;
            case MENU_INPUT_DOWN:
                if (++slot >= 4) {
                    slot = 0;
                }
                if (group != 0 && kind != 0 && (u32)(slot - 1) < 2) {
                    slot = 3;
                }
                break;
            case MENU_INPUT_UP:
                if (--slot < 0) {
                    slot = 3;
                }
                if (0 != group && kind != 0 && (u32)(slot - 1) < 2) {
                    slot = 0;
                }
                break;
            case MENU_INPUT_NEXT:
                if (MenuStepPartySlot(partySlot, 0, kind) != partySlot) {
                    partySlot = MenuStepPartySlot(partySlot, 0, kind);
                    group = 0;
                    needsPanel = 0;
                }
                break;
            case MENU_INPUT_PREV:
                if (MenuStepPartySlot(partySlot, 1, kind) != partySlot) {
                    partySlot = MenuStepPartySlot(partySlot, 1, kind);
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
                if (++col >= 8) {
                    col = 7;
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
                prevCol = 0xFF;
                needsOpen = 1;
                needsPanel = 0;
                g_Menu->pStatPrims->deltaDrawn = 0;
            }
        }
    }
    MenuHidePointerCursors();
    MenuFreeArrowCursor(0);
}
