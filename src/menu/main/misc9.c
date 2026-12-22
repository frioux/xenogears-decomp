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
// Sprite records at the end of the 0x430 panel: 0x1C holds a copy of the selected
// column's string, 0x1D..0x1F the three strings MenuBuildEquipmentColumn renders.
#define MENU_PANEL_COLUMN_STRING 0x1C
#define MENU_PANEL_HEADING_STRING 0x1E
// Row sprite records at the start of the 0x430 panel; 0xE..0x1B is the shaded copy
// of the same rows that MenuSetUnk430PanelShading walks alongside them.
#define MENU_PANEL_ROW_STRING_COUNT 0xC
#define MENU_PANEL_SHADED_ROW_STRING 0xE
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
extern u16 D_801E9788[][2];
extern u16 D_801E9794[][2];
extern u16 D_801E97A0[][2];
extern u8 g_ShopIndex;
extern u16 g_MenuEquipmentSlotRowY[][2];
// The value rows of the two quad groups of the 0x430 panel, one 0x38-byte array per
// group (14 columns each), right after g_MenuEquipmentSlotRowY's own 8 rows.
extern u16 g_MenuPanelValueQuadX[][2];
extern u16 g_MenuPanelValueQuadY[][2];

// 0x1094-byte item panel buffer built by MenuCreateUnk430Panel: one MenuString
// sprite record per column, then the column heading string list and one flag per
// column (read as a u8 array by MenuAddUnk430Prims in misc5).
typedef struct {
    /* 0x0000 */ MenuString strings[0x21];
    /* 0x1080 */ void* pStringData; // String list the column headings are fetched from
    /* 0x1084 */ u8 columnFlags[0xE]; // 0x80 = the column holds an item, see func_801DDF24
    /* 0x1092 */ u8 shouldRenderColumnHeadings;
    /* 0x1093 */ u8 pad1093;
} MenuUnk430Panel; // Size: 0x1094

// The same panel's sprite records from MENU_PANEL_SHADED_ROW_STRING on, seen as their
// own arrays: the shaded copy of the rows and the two heading strings, with the
// column string records between them.
typedef struct {
    /* 0x0000 */ u8 unk0[0x700];
    /* 0x0700 */ MenuString shadedRowStrings[MENU_PANEL_SHADED_ROW_STRING];
    /* 0x0E00 */ MenuString columnStrings[2];
    /* 0x0F00 */ MenuString headingStrings[2];
} MenuUnk430RowStrings; // Size: 0x1000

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

void MenuBuildUnk430PanelColumns(u_char arg0, u_char arg1);
void MenuBuildEquipmentColumn(u_char arg0, s32 arg1, u_char arg2);
void func_801DD790(u_char arg0, s32 arg1, u_char arg2);
void MenuInitializeUnk42CPanel(void);
void MenuCreateScrollHandle(s32 a0, s32 a1, s32 a2);
void MenuBuildArrowCursorPrim(s32 arg0, s32 arg1, u_char arg2, u_char arg3);
void MenuFreeArrowCursor(u_char index);
void MenuStartOpenAnimation(void);
void MenuTweenCharacterWindows(s32 arg0, s32 arg1);
void MenuSwapInventoryItems(s32 index0, s32 index1);
u_char func_801DB920(s32 arg0, s32 arg1);
void MenuRenderFrame(void);
void MenuHidePointerCursors(void);
void MenuFreeWindow(s32 arg0);
void MenuLoadResourceSet(s32 arg0);
void MenuFreeScrollHandle(void);
void MenuClearBytes(s32 arg0, void* pArg1);
void MenuLoadStringsFromIds(s32 arg0, void* pArg1, void* pArg2, void* pArg3);
void MenuSetupPointerCursors(s32 arg0);
void MenuInitializeArrowCursor(s32 arg0);
void MenuCreateShoulderButtonUi(s32 arg0, s32 arg1);
void MenuCopyGearEquipmentSlots(MenuDressingRoom* pDressingRoom, s32 gearId);
void MenuCreateWindow(u_char a0, u_short a1, u_short a2, u_short a3, u_short a4, u_char a5, u_char a6, s32 a7, u_char a8);
void MenuSetRowQuadVertices(s32 arg0, void* pArg1, void* pArg2, void* pArg3, void* pArg4, u8 arg5, u8 arg6, u8 arg7);
void MenuFillDressingRoomGearStats(MenuDressingRoom* pDressingRoom, s32 gearId);
void MenuSetPrimShadingMode(POLY_FT4* pPoly, u_char mode);
void func_801E8F60(s32 mode, u_char index);
u16 MenuAndBitMaskLsbFirst(u32 mask, u8 index);
void MenuPlaySoundEffect(u_char soundEffectId);
s32 MenuStepPartySlot(s32 slot, u_char direction, u_char arg2);
void func_801DA5BC(s32 arg0);
void MenuBuildItemPrims(s32 arg0, s32 arg1);
void MenuSetAllPrimsShadingMode(s32 arg0);
void MenuBuildPartyCharacterPrims(s32 arg0);
s32 func_801E31C0(MenuDressingRoom* pDressingRoom, u8 characterId, u8 itemId);
void MenuSetStringPrimitives(MenuString* pStringList, s32 index, s32 yOffset, s32 flags);
extern void* GetStringEntry(void* pStringData, u32 index);
extern s32 SystemRenderStringEntry(u8* pSrc, void* pDst, s32 len, s32 mode);
extern u8* GetStringEntryFromBank14(s32 index);
extern u8* GetStringEntryFromBank30(s32 index);
extern u8* GetStringEntryFromBank34(s32 index);
void SystemDecodeGlyphCodesN(u16* pInput, u8* pOutput, int count);
u16 MenuAndBitMaskMsbFirst(u32 mask, u8 index);
void MenuSetStringTexturePrims(MenuString* pString, u_char index, u_char isGlyph, u_char row);
void MenuSetQuadVertices(SVECTOR* pVertices, u16 x, u16 y, u16 width, u16 height);
void MenuSetFt4QuadVertices(POLY_FT4* pPoly, u_short x, u_short y, u_char u, u_char v, s32 width, s32 height);
void func_801D8EA4(u8 arg0, u8 arg1, u8 arg2, u8 arg3);
int func_801DE5CC(u_char arg0, s32 arg1, s32 arg2, u_char arg3, u_char arg4);
extern u8* GetWeaponName(s32 itemId);
extern u8* GetAccessoryName(s32 itemId);
extern u8* GetGearWeaponName(s32 itemId);
extern u8* GetGearAccessoryName(s32 itemId);
extern u32 MenuAndBitMaskLsbFirst32(u32 mask, u8 index);
u_char MenuEquipItemFromPanel(u_char arg0, u_char arg1, u_char arg2, u_char arg3);
void MenuDrawStatTable(u8 arg0, u8 arg1, u8 arg2, u8 arg3);
void MenuApplyEquippedItemBonuses(MenuDressingRoom* pDressingRoom, u8 characterId);
void MenuComputeCharacterStats(MenuDressingRoom* pDressingRoom, u8 characterId);

// 99.14%, 1068 bytes (retail's size). Not matched with plausible source. Matches with two priority probes: 'refresh |= 1' in two nested do-while(0) and 'active = 0' (case 5) in one, so refresh and active each need more references or a deeper loop; the itemIDs clear then also needs '*(u8*)(idx + (s32)(pQuantities + idOffset)) = 0' for retail's addu order. Tried: no pItemId local, a macro block around case 4 or the apply loop, wider flag types, do-while outer loop.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/menu/nonmatchings/main/misc9", func_801DB920);
#else
u8 func_801DB920(s32 arg0, s32 arg1) {
    MenuShopItem* pItem;
    MenuPointerCursors* pCursors;
    s32 idx;
    s32 i;
    u16 result;
    u32 paged;
    u16 mask;
    u8* pQuantity;
    u8* pQuantities;
    u8 refresh;
    u8 flags;
    s32 slot;
    u8 active;
    u8 quantity;
    s32 idOffset;
    u8* pItemId;

    slot = g_Menu->characterSlot;
    g_MenuCharactersAllocated = 0;
    pItem = &g_Menu->pDressingRoom->pItemsData[g_GameState.itemIDs[arg0 * 2 + arg1]];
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
        pQuantities = g_GameState.itemQuantities;
        idx = arg0 * 2 + arg1;
        pQuantity = &pQuantities[idx];
        MenuRenderFrame();
        if (refresh) {
            refresh = 0;
            func_801DA5BC(arg0);
            MenuBuildItemPrims(arg1, arg0);
            MenuSetAllPrimsShadingMode(1);
            MenuBuildPartyCharacterPrims(0);
        }
        pCursors = g_Menu->pCursors;
        pCursors->shouldRender[2] = 0;
        pCursors->shouldRender[1] = 0;
        pCursors->shouldRender[0] = 0;
        idOffset = MAX_INVENTORY_ITEMS;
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
        if (*pQuantity == 0) {
            active = 0;
        }
        if (active == 0) {
            break;
        }
        switch (g_Menu->input) {
        case 4:
            refresh = 0;
            i = 0;
            pItemId = &g_GameState.itemIDs[idx];
            for (; i < 3; i++) {
                mask = MenuAndBitMaskLsbFirst(result, i);
                if (mask != 0) {
                    if (func_801E31C0(g_Menu->pDressingRoom, g_Menu->pManager->currentCharacterIDs[i],
                                      *pItemId) == 0) {
                        refresh |= 1;
                    }
                }
            }
            if (refresh) {
                MenuPlaySoundEffect(0x37);
                quantity = *pQuantity - 1;
                *pQuantity = quantity;
                if (quantity == 0) {
                    (pQuantities + idOffset)[idx] = 0;
                }
            } else {
                MenuPlaySoundEffect(4);
            }
            refresh = 1;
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
#endif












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
    s32 count;
    s32 index;
    s32 last;

    index = 0;
    count = 0;
    while (count < MAX_INVENTORY_ITEMS) {
        if (g_GameState.itemIDs[index] != 0) {
            last = index;
        }
        count++;
        index++;
        do {
        } while (0);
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

// 98.06%, 888 bytes vs retail 896. Not matched with plausible source. Matches with 'needsOpen = 0' in two nested do-while(0) (needsOpen needs more references than active) plus an empty do-while(0) after the case 5 if/else (keeps retail's extra j). Tried: macro blocks around the window setup or case 5, while/for on needsOpen, early-break shapes of case 5, wider flag types.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/menu/nonmatchings/main/misc9", func_801DBE54);
#else
s32 func_801DBE54(void) {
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
    MenuInitializeUnk42CPanel();
    MenuFitInventoryWindowToItems();
    MenuInitializeArrowCursor(0);
    MenuInitializeArrowCursor(1);
    do {
        MenuRenderFrame();
        if (row != prevRow) {
            func_801DA5BC(row);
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
            } else if (row * 2 + col == selectedSlot) {
                if (func_801DB920(row, col) != 0) {
                    prevRow = 0xFF;
                    prevCol = 0xFF;
                }
                selectedSlot = 0xFF;
            } else {
                MenuSwapInventoryItems(row * 2 + col, selectedSlot);
                prevRow = 0xFF;
                prevCol = 0xFF;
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
    } while (active);
    MenuHidePointerCursors();
    MenuFreeArrowCursor(0);
    MenuFreeArrowCursor(1);
    MenuClearBytes(8, g_Menu->pManager->shouldRenderStrings10E0);
    return 1;
}
#endif











void MenuCreateUnk430Panel(u_char arg0) {
    s32 kind;
    s32 index = 0;

    g_Menu->unk430 = HeapAlloc(sizeof(MenuUnk430Panel), 0);
    bzero(g_Menu->unk430, sizeof(MenuUnk430Panel));
    switch (arg0) {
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
    MenuLoadStringsFromIds(MENU_ITEM_ROW_STRING_COUNT, g_Menu->itemRowStrings, g_MenuItemRowStringIds[index], g_Menu->pManager->shouldRenderStrings10E0);
    MenuLoadResourceSet((u8)kind);
    MenuSetupPointerCursors(2);
    MenuCreateShoulderButtonUi(2, arg0);
}

void MenuFreeUnk430Panel(u_char arg0) {
    s32 kind;

    MenuFreeWindow(3);
    MenuFreeWindow(4);
    MenuFreeWindow(5);
    MenuFreeWindow(6);
    MenuHidePointerCursors();
    g_Menu->pManager->shouldRenderPanel[0] = 0;
    MenuRenderFrame();
    switch (arg0 & 0xFF) {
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
    HeapFree(g_Menu->unk430);
    g_Menu->pManager->playTimeDigitsActive = 1;
    g_Menu->pManager->shouldRenderWindow[1] = 1;
}
// One column of the 0x430 panel is a heading string plus the value image the two
// decimal digits are rendered into; the last two columns carry the mp/fuel totals.
#define MENU_PANEL_COLUMN_COUNT 0xE
#define MENU_PANEL_MASKED_COLUMN_COUNT 0xC
// The second sprite-record set of MenuUnk430Panel holds one value image per column.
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
} MenuUnk430ValueStrings; // Size: 0x1080

void MenuBuildUnk430PanelColumns(u_char arg0, u_char arg1) {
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
    available = g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg0]].mp;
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
        switch (arg1) {
        case 0:
            if (MenuAndBitMaskMsbFirst(
                    g_GameState.conditionRows[g_Menu->pManager->currentCharacterIDs[arg0]].characterConditionMask,
                    i) != 0 ||
                i >= MENU_PANEL_MASKED_COLUMN_COUNT) {
                visible = 1;
            }
            break;
        case 1:
            if (MenuAndBitMaskMsbFirst(
                    g_GameState.conditionRows[g_Menu->pManager->currentCharacterIDs[arg0]].gearConditionMask, i) != 0 ||
                i >= MENU_PANEL_MASKED_COLUMN_COUNT) {
                visible = 1;
            }
            break;
        case 2:
            if ((i & 1) == 0) {
                if (MenuAndBitMaskMsbFirst(
                        g_GameState.conditionRows[g_Menu->pManager->currentCharacterIDs[arg0]].statusFlags, i / 2) != 0 ||
                    i >= MENU_PANEL_MASKED_COLUMN_COUNT) {
                    visible = 1;
                }
            }
            break;
        }
        if (visible) {
            count = MENU_PANEL_MP_DIGIT_COUNT;
            if (i < MENU_PANEL_MASKED_COLUMN_COUNT) {
                switch (arg1) {
                case 0:
                    ((MenuUnk430Panel*)g_Menu->unk430)->strings[i].width = SystemRenderStringEntry(
                        GetStringEntryFromBank14(g_Menu->pManager->currentCharacterIDs[arg0] * 16 + i), pImage, 0x24, 0);
                    value = ((MenuEquipmentSlotRecord*)
                                 g_Menu->pDressingRoom->pCharacterSlots[g_Menu->pManager->currentCharacterIDs[arg0]])[i + 22]
                                .mpCost;
                    break;
                case 1:
                    ((MenuUnk430Panel*)g_Menu->unk430)->strings[i].width = SystemRenderStringEntry(
                        GetStringEntryFromBank30(
                            g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg0]].gearId * 16 + i),
                        pImage, 0x24, 0);
                    value = ((MenuEquipmentSlotRecord*)
                                 g_Menu->pDressingRoom->pGearBlocks
                                     [g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg0]].gearId])[i + 21]
                                .mpCost;
                    break;
                case 2:
                    ((MenuUnk430Panel*)g_Menu->unk430)->strings[i].width = SystemRenderStringEntry(
                        GetStringEntryFromBank34(
                            g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg0]].gearId * 4 + i / 2),
                        pImage, 0x24, 0);
                    available = g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg0]].gearId].fuel;
                    value = ((MenuEquipmentSlotRecord*)
                                 g_Menu->pDressingRoom->pGearBlocks
                                     [g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg0]].gearId])[i / 2 + 37]
                                .fuelCost;
                    count = 4;
                    break;
                }
            } else if (i == MENU_PANEL_MASKED_COLUMN_COUNT) {
                if (arg1 != 2) {
                    value = g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg0]].mp;
                } else {
                    row = 3;
                    value = g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg0]].gearId].fuel;
                    count = MENU_PANEL_FUEL_DIGIT_COUNT;
                }
            } else {
                value = g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg0]].maxMp;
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
            ((MenuUnk430ValueStrings*)g_Menu->unk430)->valueStrings[i].width =
                SystemRenderStringEntry(stringBuffer, pImage, 0x24, 1);
            rect.x = (i & 1) * MENU_VALUE_IMAGE_COLUMN_PITCH + 0x180;
            rect.y = (i / 2) * MENU_VALUE_IMAGE_HEIGHT + 0x80;
            rect.w = MENU_VALUE_IMAGE_WIDTH;
            rect.h = MENU_VALUE_IMAGE_HEIGHT;
            LoadImage(&rect, pImage);
            DrawSync(0);
            shade = 0x80;
            if (i < MENU_PANEL_MASKED_COLUMN_COUNT) {
                switch (arg1) {
                case 0:
                    if (MenuAndBitMaskLsbFirst(g_MenuColumnShadeMasks[g_Menu->pManager->currentCharacterIDs[arg0]], i) != 0) {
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
                MenuSetStringPrimitives(&((MenuUnk430Panel*)g_Menu->unk430)->strings[i], i, 0x80, shade | 1);
                MenuSetQuadVertices(((MenuUnk430Panel*)g_Menu->unk430)->strings[i].vertices, (i % 2) * 0x88 + 0x24,
                                    (i / 2) * 0x10 + 0x12, ((MenuUnk430Panel*)g_Menu->unk430)->strings[i].width,
                                    MENU_VALUE_IMAGE_HEIGHT);
            }
            MenuSetStringPrimitives(&((MenuUnk430Panel*)g_Menu->unk430)->strings[MENU_PANEL_VALUE_STRING + i], i, 0x80, shade | 2);
            MenuSetQuadVertices(
                ((MenuUnk430Panel*)g_Menu->unk430)->strings[MENU_PANEL_VALUE_STRING + i].vertices, g_MenuPanelValueQuadX[i][0],
                g_MenuPanelValueQuadY[i][0],
                ((MenuUnk430ValueStrings*)g_Menu->unk430)->valueStrings[i].width, MENU_VALUE_IMAGE_HEIGHT);
            ((MenuUnk430Panel*)g_Menu->unk430)->strings[i].renderContext = g_Menu->renderContext;
            ((MenuUnk430ValueStrings*)g_Menu->unk430)->valueStrings[i].renderContext = g_Menu->renderContext;
            ((MenuUnk430Panel*)g_Menu->unk430)->columnFlags[i] = shade | 1;
        } else {
            ((MenuUnk430Panel*)g_Menu->unk430)->columnFlags[i] = 0;
        }
    }
    HeapFree(pImage);
    MenuSetRowQuadVertices(MENU_ITEM_ROW_STRING_COUNT, g_Menu->itemRowStrings, g_MenuColumnRowStringIds,
                           g_MenuPanelRowXOffsets, g_Menu->pManager->shouldRenderStrings10E0, 6, 1, row + 2);
    MenuSetRowQuadVertices(MENU_ITEM_ROW_STRING_COUNT, g_Menu->itemRowStrings, g_MenuColumnRowStringIds,
                           g_MenuPanelRowXOffsets, g_Menu->pManager->shouldRenderStrings10E0, 7, 1, row + 2);
    MenuSetStringTexturePrims(&((MenuUnk430Panel*)g_Menu->unk430)->strings[0x20], arg0, arg1, 1);
    g_Menu->pManager->shouldRenderPanel[0] = 1;
}
// Fills one column of the 0x430 panel: renders the column's two heading strings into a
// scratch buffer, uploads them, points the four tail sprite records at them, then copies
// the selected column's record into MENU_PANEL_COLUMN_STRING and sets the row flags the
// prim adder in misc5 renders. arg2 selects the panel kind (item / gear list / gear two
// columns) and with it the string id base and the dressing room record block.
// arg1 is s32, not u_char: the body masks it itself, and a u_char parameter makes cc1
// zero-extend it once more before the first use (483 insns against retail's 482). The
// file-scope prototype follows this definition; func_801DD790's park wants u_char back
// at its call site (retail masks $a1 there, 94.46 vs 94.14), so it must re-declare it
// locally if that body is un-parked.
void MenuBuildEquipmentColumn(u_char arg0, s32 arg1, u_char arg2) {
    u8* pImage;
    MenuEquipmentSlotRecord* pRecord;
    RECT rect;
    u_int flags;
    u16 stringId;
    u16 row;
    s32 i;

    switch (arg2) {
    case 0:
        stringId = (g_Menu->pManager->currentCharacterIDs[arg0] << 5) + (arg1 & 0xFF) * 2;
        break;
    case 1:
        stringId = (g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg0]].gearId << 5) + (arg1 & 0xFF) * 2;
        break;
    case 2:
        stringId = g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg0]].gearId * 8 + (arg1 & 0xFE);
        break;
    }
    if (((MenuUnk430Panel*)g_Menu->unk430)->columnFlags[arg1 & 0xFF] != 0) {
        pImage = HeapAlloc(MENU_COLUMN_IMAGE_SIZE, 0);
        bzero(pImage, MENU_COLUMN_IMAGE_SIZE);
        ((MenuUnk430Panel*)g_Menu->unk430)->strings[MENU_PANEL_HEADING_STRING].width =
            SystemRenderStringEntry(GetStringEntry(((MenuUnk430Panel*)g_Menu->unk430)->pStringData, stringId), pImage, 0x39, 0);
        ((MenuUnk430Panel*)g_Menu->unk430)->strings[MENU_PANEL_HEADING_STRING + 1].width =
            SystemRenderStringEntry(GetStringEntry(((MenuUnk430Panel*)g_Menu->unk430)->pStringData, stringId + 1), pImage, 0x39, 1);
        rect.x = 0x140;
        rect.y = 0x4E;
        rect.w = 0x3C;
        rect.h = 0xD;
        LoadImage(&rect, pImage);
        DrawSync(0);
        MenuSetStringPrimitives(&((MenuUnk430Panel*)g_Menu->unk430)->strings[MENU_PANEL_HEADING_STRING], 0, 0, 0);
        MenuSetFt4QuadVertices(&((MenuUnk430Panel*)g_Menu->unk430)->strings[MENU_PANEL_HEADING_STRING].polys[g_Menu->renderContext],
                               0x1C, 0x9E, 0, 0x4E,
                               ((MenuUnk430Panel*)g_Menu->unk430)->strings[MENU_PANEL_HEADING_STRING].width, 0xD);
        MenuSetQuadVertices(((MenuUnk430Panel*)g_Menu->unk430)->strings[MENU_PANEL_HEADING_STRING].vertices, 0x1C, 0x9E,
                            ((MenuUnk430Panel*)g_Menu->unk430)->strings[MENU_PANEL_HEADING_STRING].width, 0xD);
        MenuSetStringPrimitives(&((MenuUnk430Panel*)g_Menu->unk430)->strings[MENU_PANEL_HEADING_STRING + 1], 1, 0, 0);
        MenuSetFt4QuadVertices(&((MenuUnk430Panel*)g_Menu->unk430)->strings[MENU_PANEL_HEADING_STRING + 1].polys[g_Menu->renderContext],
                               0x1C, 0xAE, 0, 0x4E,
                               ((MenuUnk430Panel*)g_Menu->unk430)->strings[MENU_PANEL_HEADING_STRING + 1].width, 0xD);
        MenuSetQuadVertices(((MenuUnk430Panel*)g_Menu->unk430)->strings[MENU_PANEL_HEADING_STRING + 1].vertices, 0x1C, 0xAE,
                            ((MenuUnk430Panel*)g_Menu->unk430)->strings[MENU_PANEL_HEADING_STRING + 1].width, 0xD);
        HeapFree(pImage);
        memmove(&((MenuUnk430Panel*)g_Menu->unk430)->strings[MENU_PANEL_COLUMN_STRING],
                &((MenuUnk430Panel*)g_Menu->unk430)->strings[arg1 & 0xFF], sizeof(MenuString));
        MenuSetQuadVertices(((MenuUnk430Panel*)g_Menu->unk430)->strings[MENU_PANEL_COLUMN_STRING].vertices, 0x12, 0x8E,
                            ((MenuUnk430Panel*)g_Menu->unk430)->strings[arg1 & 0xFF].width, 0xD);
        ((P_TAG*)&((MenuUnk430Panel*)g_Menu->unk430)->strings[MENU_PANEL_COLUMN_STRING].polys[g_Menu->renderContext])->r0 = 0x80;
        ((P_TAG*)&((MenuUnk430Panel*)g_Menu->unk430)->strings[MENU_PANEL_COLUMN_STRING].polys[g_Menu->renderContext])->g0 = 0x80;
        ((P_TAG*)&((MenuUnk430Panel*)g_Menu->unk430)->strings[MENU_PANEL_COLUMN_STRING].polys[g_Menu->renderContext])->b0 = 0x80;
        SetSemiTrans(&((MenuUnk430Panel*)g_Menu->unk430)->strings[MENU_PANEL_COLUMN_STRING].polys[g_Menu->renderContext], 0);
        MenuClearBytes(MENU_ITEM_ROW_STRING_COUNT, g_Menu->pManager->shouldRenderStrings10E0);
        switch (arg2) {
        case 0:
            pRecord = (MenuEquipmentSlotRecord*)g_Menu->pDressingRoom->pCharacterSlots[g_Menu->pManager->currentCharacterIDs[arg0]]
                      + (arg1 & 0xFF) + 22;
            break;
        case 1:
            pRecord = (MenuEquipmentSlotRecord*)
                          g_Menu->pDressingRoom->pGearBlocks
                              [g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg0]].gearId]
                      + (arg1 & 0xFF) + 21;
            break;
        case 2:
            pRecord = (MenuEquipmentSlotRecord*)
                          g_Menu->pDressingRoom->pGearBlocks
                              [g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg0]].gearId]
                      + ((u32)(arg1 & 0xFF) >> 1) + 37;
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
                               g_Menu->pManager->shouldRenderStrings10E0, row, 0, 2);
        row = (*(u8*)pRecord & 3) + 3;
        MenuSetRowQuadVertices(MENU_ITEM_ROW_STRING_COUNT, g_Menu->itemRowStrings, g_MenuColumnRowStringIds, g_MenuPanelRowXOffsets,
                               g_Menu->pManager->shouldRenderStrings10E0, row, 0, 2);
        ((MenuUnk430Panel*)g_Menu->unk430)->strings[MENU_PANEL_COLUMN_STRING].renderContext = g_Menu->renderContext;
        ((MenuUnk430Panel*)g_Menu->unk430)->strings[MENU_PANEL_COLUMN_STRING + 1].renderContext = g_Menu->renderContext;
        ((MenuUnk430Panel*)g_Menu->unk430)->strings[MENU_PANEL_COLUMN_STRING + 2].renderContext = g_Menu->renderContext;
        ((MenuUnk430Panel*)g_Menu->unk430)->strings[MENU_PANEL_COLUMN_STRING + 3].renderContext = g_Menu->renderContext;
        ((MenuUnk430Panel*)g_Menu->unk430)->shouldRenderColumnHeadings = 1;
        g_Menu->pManager->shouldRenderStrings10E0[6] = 1;
        g_Menu->pManager->shouldRenderStrings10E0[7] = 1;
    } else {
        ((MenuUnk430Panel*)g_Menu->unk430)->shouldRenderColumnHeadings = 0;
        for (i = 0; i < 6; i++) {
            g_Menu->pManager->shouldRenderStrings10E0[i] = 0;
        }
    }
}

void MenuSetUnk430PanelShading(u_char arg0) {
    MenuString* pString;
    POLY_FT4* pPoly;
    void* pPanel;
    s32 i;
    s32 rc;

    func_801E8F60(5, arg0);
    func_801E8F60(6, arg0);
    for (i = 0; i < MENU_PANEL_ROW_STRING_COUNT; i++) {
        pPanel = g_Menu->unk430;
        pString = &((MenuString*)pPanel)[i];
        rc = pString->renderContext;
        if (*(u8*)((u8*)g_Menu->unk430 + (i * 0x80 + rc * 0x28) + 4) != 0x20) {
            MenuSetPrimShadingMode(&((MenuString*)g_Menu->unk430)[i].polys[rc], arg0);
            pPoly = &((MenuString*)g_Menu->unk430)[MENU_PANEL_SHADED_ROW_STRING + i].polys[((MenuUnk430RowStrings*)g_Menu->unk430)->shadedRowStrings[i].renderContext];
            MenuSetPrimShadingMode(pPoly, arg0);
        }
    }
    MenuSetPrimShadingMode(&g_Menu->arrowCursors[0]->polys[g_Menu->arrowCursors[0]->renderContext], arg0);
    MenuSetPrimShadingMode(&((MenuString*)g_Menu->unk430)[MENU_PANEL_COLUMN_STRING].polys[((MenuString*)g_Menu->unk430)[MENU_PANEL_COLUMN_STRING].renderContext], arg0);
    for (i = 0; i < 2; i++) {
        do {
            MenuSetPrimShadingMode(&((MenuString*)g_Menu->unk430)[MENU_PANEL_HEADING_STRING + i].polys[((MenuUnk430RowStrings*)g_Menu->unk430)->headingStrings[i].renderContext], arg0);
        } while (0);
    }
}

// 95.96%, 1940 bytes (retail's size); differences are saved-register names. Retail keeps arg2 (s2) apart from its loop copy 'group' (s3); ours coalesces them, so refresh/slot/mask rotate. 'do { found = 1; } while (0)' gives 96.07%. Tried: nesting on other flags, wider slot/group/parameter types, a short permuter run.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/menu/nonmatchings/main/misc9", func_801DD790);
#else
void func_801DD790(u_char arg0, s32 arg1, u_char arg2) {
    MenuPointerCursors* pCursors;
    MenuEquipmentSlotRecord* pSlots;
    MenuEquipmentSlotRecord* pRecord;
    u8 refresh;
    u8 mask;
    u8 slot;
    u8 group;
    u8 found;
    u8 column;
    s32 i;
    s32 charSlot;
    s32 flag;
    s32 heightAdd;
    s32 value;
    s32 maxValue;

    mask = 1;
    refresh = 1;
    heightAdd = 0;
    charSlot = g_Menu->characterSlot;
    switch (arg2) {
    case 0:
        pSlots = g_Menu->pDressingRoom->pCharacterSlots[g_Menu->pManager->currentCharacterIDs[arg0]];
        pRecord = &pSlots[arg1] + 22;
        break;
    case 1:
        pSlots = g_Menu->pDressingRoom->pGearBlocks[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg0]].gearId];
        pRecord = &pSlots[arg1] + 21;
        break;
    case 2:
        pSlots = g_Menu->pDressingRoom->pGearBlocks[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg0]].gearId];
        heightAdd = 0x18;
        charSlot = arg0;
        pRecord = &pSlots[arg1] + 37;
        break;
    }
    MenuCreateWindow(2, 0x10, 0xE, 0x90 + heightAdd, 0xB0, 0, 0, 4, 0);
    flag = pRecord->flags & 1;
    while (mask) {
        slot = arg0;
        group = arg2;
        MenuRenderFrame();
        if (refresh) {
            MenuBuildUnk430PanelColumns(slot, group);
            column = arg1;
            MenuBuildEquipmentColumn(slot, column, group);
            MenuSetUnk430PanelShading(1);
            MenuBuildPartyCharacterPrims(group);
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
        if (group != 2) {
            value = g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg0]].mp - pRecord->mpCost;
        } else {
            value = g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg0]].gearId].fuel - pRecord->fuelCost;
        }
        if (value < 0) {
            mask = 0;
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
                if (MenuAndBitMaskLsbFirst(mask, i) != 0) {
                    if (group != 2) {
                        value = g_GameState.characters[g_Menu->pManager->currentCharacterIDs[i]].hp;
                        maxValue = g_GameState.characters[g_Menu->pManager->currentCharacterIDs[i]].maxHp;
                    } else {
                        value = g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[i]].gearId].hp;
                        maxValue = g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg1]].gearId].maxHp;
                    }
                    if (value != maxValue) {
                        found = 1;
                        refresh = 1;
                    }
                    if (refresh) {
                        MenuApplyDressingRoomSlotHpBonus(g_Menu->pDressingRoom, g_Menu->pManager->currentCharacterIDs[arg0], g_Menu->pManager->currentCharacterIDs[i], arg1, group);
                    }
                }
                refresh = 0;
            }
            if (found) {
                if (group != 2) {
                    g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg0]].mp -= pRecord->mpCost;
                } else {
                    g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg0]].gearId].fuel -= pRecord->fuelCost;
                }
                MenuPlaySoundEffect(0x37);
            } else {
                MenuPlaySoundEffect(4);
            }
            refresh = 1;
            break;
        case 1:
            if (group == 0) {
                charSlot = MenuStepPartySlot(charSlot, 0, 0);
            }
            break;
        case 3:
            if (group == 0) {
                charSlot = MenuStepPartySlot(charSlot, 1, 0);
            }
            break;
        }
    }
    pCursors = g_Menu->pCursors;
    pCursors->shouldRender[2] = 0;
    pCursors->shouldRender[1] = 0;
    pCursors->shouldRender[0] = 0;
    MenuSetUnk430PanelShading(0);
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
#endif

// 94.40%, 884 bytes vs retail 888 (99.95+ with a probe). Not matched with plausible source. Matches with 'needsOpen = 0' in three nested do-while(0): needsOpen needs about 8 weighted references to take s5 from the hoisted constant 1. The literal 4 (not a 'mode' local, which alone measures 94.87) and the u_short arg2 are both needed for that match. Tried: while/for on needsOpen, macro blocks around the window setup, wider flag types.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/menu/nonmatchings/main/misc9", func_801DDF24);
#else
void func_801DDF24(u_char arg0, u_char arg1, u_short arg2) {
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
    slot = arg0;
    prevSlot = 0xFF;
    kind = arg2;
    MenuCreateUnk430Panel(kind);
    MenuInitializeArrowCursor(0);
    do {
        MenuRenderFrame();
        if (slot != prevSlot) {
            MenuBuildUnk430PanelColumns(slot, arg2);
            prevSlot = slot;
            prevCol = 0xFF;
        }
        MenuBuildArrowCursorPrim(col, 0, 2, 0);
        if (col != prevCol) {
            column = col;
            MenuBuildEquipmentColumn(slot, column, arg2);
            prevCol = col;
        }
        if (needsOpen) {
            MenuCreateWindow(6, 0x10, 0xA, D_801E9788[kind][0], 0x70, 0, 1, 4, 0);
            MenuCreateWindow(5, 0xC, 0x86, 0xAC, 0x38, 0, 1, 4, 0);
            MenuCreateWindow(4, D_801E9794[kind][0], 0xA6, D_801E97A0[kind][0], 0x18, 0, 1, 4, 0);
            MenuCreateWindow(3, 0xC8, 0x86, 0x50, 0x18, 0, 1, 4, 0);
            needsOpen = 0;
            if (arg1) {
                MenuStartOpenAnimation();
                MenuTweenCharacterWindows(0, 0);
                MenuRenderFrame();
            }
            g_Menu->pManager->playTimeDigitsActive = 0;
            g_Menu->pManager->shouldRenderWindow[1] = 0;
        }
        switch (g_Menu->input) {
        case 4:
            if (((MenuUnk430Panel*)g_Menu->unk430)->columnFlags[col] & 0x80) {
                func_801DD790(slot, col, arg2);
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
            slot = MenuStepPartySlot(slot, 0, arg2);
            break;
        case 10:
            slot = MenuStepPartySlot(slot, 1, arg2);
            break;
        }
    } while (active);
    MenuClearBytes(8, g_Menu->pManager->shouldRenderStrings10E0);
    MenuFreeArrowCursor(0);
}
#endif
















s32 MenuRunUnk430Panel(u_char arg0, u_char arg1) {
    func_801DDF24(arg0, arg1, 0);
    return 1;
}

void MenuInitializeCharacterSpriteRecords(u32 arg0) {
    MenuManager* pManager;

    g_Menu->pCharacterSpriteRecords = HeapAlloc(sizeof(MenuCharacterSpriteRecords), 0);
    bzero(g_Menu->pCharacterSpriteRecords, sizeof(MenuCharacterSpriteRecords));
    pManager = g_Menu->pManager;
    MenuLoadStringsFromIds(MENU_CHARACTER_ROW_STRING_COUNT, g_Menu->characterRowStrings, g_MenuCharacterRowStringIds[arg0 & 0xFF], pManager->shouldRenderStrings14E0);
    MenuLoadResourceSet(7);
    MenuSetupPointerCursors(3);
    MenuInitializeArrowCursor(0);
    MenuCreateShoulderButtonUi(1, arg0 & 0xFF);
}

void MenuFreeCharacterSpriteRecords(void) {
    g_Menu->pManager->shouldRenderPanel[2] = 0;
    MenuFreeWindow(2);
    MenuFreeWindow(3);
    MenuFreeWindow(4);
    MenuFreeWindow(5);
    MenuRenderFrame();
    MenuClearBytes(MENU_CHARACTER_ROW_STRING_COUNT, &g_Menu->pManager->shouldRenderStrings10E0[8]);
    MenuLoadResourceSet(7 | MENU_PANEL_FREE_OFFSET);
    HeapFree(g_Menu->pCharacterSpriteRecords);
    MenuFreeScrollHandle();
}

void MenuFreeUnk35CPanel(void) {
    g_Menu->pManager->shouldRenderUnk35C = 0;
    g_Menu->pManager->shouldRenderPanel[1] = 0;
    MenuRenderFrame();
    HeapFree(g_Menu->unk35C);
    HeapFree(g_Menu->pEquipmentPanel);
}

void MenuCreateListWindow(u_char arg0, u_char arg1) {
    s32 i;
    s32 start;
    s32 count;
    s32 label;

    for (i = 0; i < MENU_CHARACTER_ROW_STRING_COUNT; i++) {
        g_Menu->pManager->shouldRenderStrings14E0[i] = 0;
    }

    if (arg0 != 0) {
        start = 2;
        count = MENU_CHARACTER_ROW_STRING_COUNT;
        label = 0x72;
    } else {
        start = 0;
        count = 2;
        label = 0x5A;
    }

    for (i = start; i < count; i++) {
        MenuSetRowQuadVertices(MENU_CHARACTER_ROW_STRING_COUNT, g_Menu->characterRowStrings, g_MenuCharacterRowStringIds[arg1 & 0xFF], g_MenuPanelRowXOffsets,
                      g_Menu->pManager->shouldRenderStrings14E0, (u8)i, (u8)i, 3);
    }

    if (g_Menu->pManager->shouldRenderWindow[4] != 0) {
        MenuFreeWindow(4);
    }

    MenuCreateWindow(4, 0x10, 0xC, 0x80, label, 0, 1, 4, 0);
}

// 95.01%, 2768 bytes vs retail 2824 (692 vs 706 insns), frame 8 bytes short. Ours hoists 'page' into a saved register in the render loop where retail reloads it from the stack, and cross-jumps an id-check tail retail keeps twice. Tried: for-loop scan, wider groupMask, quantity local, do-while(0) barriers and nesting; none reduce the size gap usefully.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/menu/nonmatchings/main/misc9", func_801DE5CC);
#else
s32 func_801DE5CC(u_char arg0, s32 arg1, s32 arg2, u_char arg3, u_char arg4) {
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
    MenuDressingRoom* pDressingRoom;
    GearAccessory* pGearAccessory;
    u8* pWorkspace;
    u8* pPanelIds;
    u8* pIds;
    u8* pQuantities;
    u8* pName;
    u8 flag;
    u8 itemId;
    u32 quantity;
    u8 tens;
    s32 i;
    s32 j;

    digitCodes[1] = 0;
    digitCodes[3] = 0;
    count = 0;
    if (arg3 != 0) {
        if (arg4 == 0) {
            page = arg2 + 1;
            limit = MAX_INVENTORY_WEAPONS;
            pSlotWeapon = &g_Menu->pDressingRoom->pWeaponsData[((u8*)g_Menu->pEquipmentPanel + arg2)[MENU_PANEL_WEAPON_ID]];
        } else {
            page = arg2 + 1;
            limit = MAX_INVENTORY_WEAPONS;
            pSlotGearWeapon = &g_Menu->pDressingRoom->pGearWeapons[((u8*)g_Menu->pEquipmentPanel + arg2)[MENU_PANEL_WEAPON_ID]];
        }
    } else if (arg4 == 0) {
        if (arg2 != 0) {
            page = 5;
            limit = MAX_INVENTORY_ACCESSORIES;
            pDressingRoom = g_Menu->pDressingRoom;
            pPanelIds = (u8*)g_Menu->pEquipmentPanel;
            pAccessory = &pDressingRoom->pAccessoriesData[(pPanelIds + arg2)[MENU_PANEL_ACCESSORY_IDS - 1]];
            slotGroup = pAccessory->equipGroup;
            groupMask = 0;
            for (j = 0; j < MENU_ACCESSORY_SLOT_COUNT; j++) {
                pAccessory = &pDressingRoom->pAccessoriesData[(pPanelIds + j)[MENU_PANEL_ACCESSORY_IDS]];
                groupMask |= pAccessory->equipGroup;
            }
        } else {
            page = 0;
            limit = MAX_INVENTORY_WEAPONS;
        }
    } else {
        if (arg2 != 0) {
            page = 5;
            limit = MAX_INVENTORY_ITEMS;
            pDressingRoom = g_Menu->pDressingRoom;
            pPanelIds = (u8*)g_Menu->pEquipmentPanel;
            pGearAccessory = &pDressingRoom->pGearAccessories[(pPanelIds + arg2)[MENU_PANEL_ACCESSORY_IDS - 1]];
            slotGroup = pGearAccessory->equipGroup;
            groupMask = 0;
            for (j = 0; j < MENU_ACCESSORY_SLOT_COUNT; j++) {
                pGearAccessory = &pDressingRoom->pGearAccessories[(pPanelIds + j)[MENU_PANEL_ACCESSORY_IDS]];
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

    i = 0;
    count = page == 5;
    if (limit != 0) {
        pQuantities = &g_DressingRoomItemQuantities[count];
        pIds = &g_DressingRoomItemIds[count];
        i = 0;
        do {
            if (arg4 == 0) {
                pAccessory = &g_Menu->pDressingRoom->pAccessoriesData[g_GameState.accessoryIDs[i]];
                pWeapon = &g_Menu->pDressingRoom->pWeaponsData[g_GameState.weaponIDs[i]];
            } else {
                pGearWeapon = &g_Menu->pDressingRoom->pGearWeapons[g_GameState.gearWeaponsIds[i]];
                pGearAccessory = &g_Menu->pDressingRoom->pGearAccessories[g_GameState.gearPartsIds[i]];
            }
            flag = 0;
            if (arg4 == 0) {
                switch (page) {
                case 0:
                    if (MenuAndBitMaskLsbFirst(pWeapon->equipFlags, g_Menu->pManager->currentCharacterIDs[arg0]) != 0
                        && pWeapon->equipGroup < 5 && g_GameState.weaponIDs[i] < 0x32) {
                        flag = 1;
                    }
                    break;
                case 1:
                case 2:
                case 3:
                case 4:
                    if (MenuAndBitMaskLsbFirst(pWeapon->equipFlags, g_Menu->pManager->currentCharacterIDs[arg0]) != 0
                        && pWeapon->equipGroup == pSlotWeapon->equipGroup && g_GameState.weaponIDs[i] >= 0x32) {
                        flag = 1;
                    }
                    break;
                case 5:
                    if (MenuAndBitMaskLsbFirst(pAccessory->equipFlags, g_Menu->pManager->currentCharacterIDs[arg0]) != 0) {
                        if (pAccessory->equipGroup == 0
                            || (slotGroup & pAccessory->equipGroup) != 0
                            || (groupMask & pAccessory->equipGroup) == 0) {
                            flag = 1;
                        }
                    }
                    break;
                }
            } else {
                switch (page) {
                case 0:
                    if (MenuAndBitMaskLsbFirst32(pGearWeapon->equipFlags, g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg0]].gearId) != 0
                        && pGearWeapon->equipGroup < 5 && g_GameState.gearWeaponsIds[i] < 0x32) {
                        flag = 1;
                    }
                    break;
                case 1:
                case 2:
                case 3:
                case 4:
                    if (MenuAndBitMaskLsbFirst32(pGearWeapon->equipFlags, g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg0]].gearId) != 0
                        && pGearWeapon->equipGroup == pSlotGearWeapon->equipGroup && g_GameState.gearWeaponsIds[i] >= 0x32) {
                        flag = 1;
                    }
                    break;
                case 5:
                    if (MenuAndBitMaskLsbFirst32(pGearAccessory->equipFlags, g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg0]].gearId) != 0) {
                        if (pGearAccessory->equipGroup == 0
                            || (slotGroup & pGearAccessory->equipGroup) != 0
                            || (groupMask & pGearAccessory->equipGroup) == 0) {
                            flag = 1;
                        }
                    }
                    break;
                }
            }

            if (flag != 0) {
                if (arg4 == 0) {
                    if (page != 5) {
                        *pIds = g_GameState.weaponIDs[i];
                        *pQuantities = g_GameState.weaponQuantities[i];
                    } else {
                        *pIds = g_GameState.accessoryIDs[i];
                        *pQuantities = g_GameState.accessoryQuantities[i];
                    }
                } else if (page != 5) {
                    *pIds = g_GameState.gearWeaponsIds[i];
                    *pQuantities = g_GameState.gearWeaponsQty[i];
                } else {
                    *pIds = g_GameState.gearPartsIds[i];
                    *pQuantities = g_GameState.gearPartsQty[i];
                }
                pQuantities++;
                pIds++;
                count++;
            }
            i++;
        } while (i < limit);
    }

    pWorkspace = HeapAlloc(0x3F6, 0);
    for (i = 0, j = arg1; i < 8; i++, j++) {
        itemId = g_DressingRoomItemIds[j];
        if (itemId != 0) {
            if (arg4 == 0) {
                if (page != 5) {
                    pName = GetWeaponName(itemId);
                } else {
                    pName = GetAccessoryName(itemId);
                }
            } else if (page != 5) {
                pName = GetGearWeaponName(itemId);
            } else {
                pName = GetGearAccessoryName(itemId);
            }
            g_Menu->pCharacterSpriteRecords->unk0[i].width = SystemRenderStringEntry(pName, pWorkspace, 0x24, 0);
            tens = g_DressingRoomItemQuantities[j] / 10;
            digitCodes[0] = (tens != 0) ? tens + 0x10 : 0xC3;
            digitCodes[2] = g_DressingRoomItemQuantities[j] % 10 + 0x10;
            SystemDecodeGlyphCodesN((u16*)digitCodes, text, 2);
            g_Menu->pCharacterSpriteRecords->unk400[i].width = SystemRenderStringEntry(text, pWorkspace, 0x24, 1);
            rect.x = 0x180 + (i & 1) * 0x18;
            rect.y = 0x80 + (i / 2) * FONT_LETTER_HEIGHT;
            rect.w = 0x28;
            rect.h = FONT_LETTER_HEIGHT;
            LoadImage(&rect, pWorkspace);
            DrawSync(0);
            MenuSetStringPrimitives(&g_Menu->pCharacterSpriteRecords->unk0[i], i, 0x80, 0x81);
            MenuSetStringPrimitives(&g_Menu->pCharacterSpriteRecords->unk400[i], i, 0x80, 0x82);
            MenuSetQuadVertices(g_Menu->pCharacterSpriteRecords->unk0[i].vertices, 0xA8, 0x12 + i * FONT_LETTER_HEIGHT, g_Menu->pCharacterSpriteRecords->unk0[i].width, FONT_LETTER_HEIGHT);
            MenuSetQuadVertices(g_Menu->pCharacterSpriteRecords->unk400[i].vertices, 0x10C, 0x12 + i * FONT_LETTER_HEIGHT, g_Menu->pCharacterSpriteRecords->unk400[i].width, FONT_LETTER_HEIGHT);
            g_Menu->pCharacterSpriteRecords->unk0[i].renderContext = g_Menu->renderContext;
            g_Menu->pCharacterSpriteRecords->unk400[i].renderContext = g_Menu->renderContext;
            g_Menu->pCharacterSpriteRecords->shouldRenderRows[i] = 1;
        } else {
            g_Menu->pCharacterSpriteRecords->shouldRenderRows[i] = 0;
        }
    }
    HeapFree(pWorkspace);
    MenuSetStringTexturePrims(&g_Menu->pCharacterSpriteRecords->unk800, arg0, arg4, 0);
    count -= 8;
    g_Menu->pManager->shouldRenderPanel[2] = 1;
    if (count < 0) {
        count = 0;
    }
    return count;
}
#endif











// Moves the item the equipment panel has selected into (or out of) the
// inventory. arg2 selects a weapon slot group (the extra weapon slots) and arg1
// the slot; with arg2 == 0, arg1 == 0 is the primary weapon and arg1 != 0
// accessory slot arg1 - 1. arg3 picks the character or its gear, which also
// picks the inventory the item is taken from: weapons, accessories or gear
// parts. The result is 1 when the item cannot be moved - the character has two
// weapon slots (id MENU_TWO_WEAPON_SLOT_CHARACTER_ID) and the slot is taken.
//
// pQuantities is assigned in BOTH arms of the arg3 test although both values
// derive from pIds: retail emits two full `la` of g_GameState there, and cse
// folds the second into `addiu t2,t2,-900` when the arms are single statements,
// which leaves the body 4 bytes short. The duplicated addiu is then merged back
// into one after the join by cross-jumping.
u_char MenuEquipItemFromPanel(u_char arg0, u_char arg1, u_char arg2, u_char arg3) {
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
    if (arg3 == 0) {
        pIds = g_GameState.weaponIDs;
        pQuantities = g_GameState.weaponQuantities;
    } else {
        pIds = g_GameState.gearWeaponsIds;
        pQuantities = g_GameState.gearWeaponsQty;
    }
    count = MAX_INVENTORY_WEAPONS;

    if (arg2 != 0) {
        if (arg3 == 0) {
            characterId = g_Menu->pManager->currentCharacterIDs[arg0];
            pPanelItem = (u_char*)g_Menu->pEquipmentPanel + MENU_PANEL_EXTRA_WEAPON_IDS;
            panelItem = pPanelItem[arg1];
            pSlot = &g_GameState.characters[characterId].extraWeaponIds[arg1];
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
            characterId = g_Menu->pManager->currentCharacterIDs[arg0];
            pPanelItem = (u_char*)g_Menu->pEquipmentPanel + MENU_PANEL_EXTRA_WEAPON_IDS;
            panelItem = pPanelItem[arg1];
            gearId = g_GameState.characters[characterId].gearId;
            pSlot = &g_GameState.gears[gearId].extraWeaponIds[arg1];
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
    } else if (arg3 == 0) {
        if (arg1 == 0) {
            characterId = g_Menu->pManager->currentCharacterIDs[arg0];
            slotItem = g_GameState.characters[characterId].weaponId[0];
            newItem = ((u_char*)g_Menu->pEquipmentPanel)[MENU_PANEL_WEAPON_ID];
            if (slotItem == 0) {
                g_GameState.characters[characterId].weaponId[0] = newItem;
                updated = 0;
            } else if (characterId == MENU_TWO_WEAPON_SLOT_CHARACTER_ID) {
                result = 1;
            }
        } else {
            characterId = g_Menu->pManager->currentCharacterIDs[arg0];
            slotItem = g_GameState.characters[characterId].accessorySlots[arg1 - 1];
            newItem = ((u_char*)g_Menu->pEquipmentPanel + arg1)[MENU_PANEL_ACCESSORY_IDS - 1];
            pIds = g_GameState.accessoryIDs;
            pQuantities = g_GameState.accessoryQuantities;
            count = MAX_INVENTORY_ACCESSORIES;
        }
    } else {
        if (arg1 == 0) {
            characterId = g_Menu->pManager->currentCharacterIDs[arg0];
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
            characterId = g_Menu->pManager->currentCharacterIDs[arg0];
            gearId = g_GameState.characters[characterId].gearId;
            slotItem = g_GameState.gears[gearId].accessorySlots[arg1 - 1];
            pPanelItem = (u_char*)g_Menu->pEquipmentPanel + (MENU_PANEL_ACCESSORY_IDS - 1);
            newItem = pPanelItem[arg1];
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
void MenuCopyEquipmentToPanel(u_char arg0, u_char arg1) {
    s32 i;

    for (i = 0; i < MENU_STAT_VALUE_COUNT; i++) {
        ((u16*)((u8*)g_Menu->pEquipmentPanel + 0x280))[i] = g_Menu->pDressingRoom->statValues[i];
    }

    if (arg1 == 0) {
        for (i = 0; i < MENU_CHARACTER_WEAPON_SLOT_COUNT; i++) {
            ((u8*)g_Menu->pEquipmentPanel + i)[MENU_PANEL_WEAPON_ID] =
                g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg0]].weaponId[i];
            ((u8*)g_Menu->pEquipmentPanel + i)[MENU_PANEL_EXTRA_WEAPON_IDS] =
                g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg0]].extraWeaponIds[i];
            ((u8*)g_Menu->pEquipmentPanel + i)[MENU_PANEL_ACCESSORY_IDS] =
                g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg0]].accessorySlots[i];
        }
    } else {
        for (i = 0; i < MENU_GEAR_WEAPON_SLOT_COUNT; i++) {
            ((u8*)g_Menu->pEquipmentPanel + i)[MENU_PANEL_WEAPON_ID] =
                g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg0]].gearId].weaponId[i];
            ((u8*)g_Menu->pEquipmentPanel + i)[MENU_PANEL_EXTRA_WEAPON_IDS] =
                g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg0]].gearId].extraWeaponIds[i];
            ((u8*)g_Menu->pEquipmentPanel + i)[MENU_PANEL_ACCESSORY_IDS] =
                g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg0]].gearId].accessorySlots[i];
        }
    }
}

void MenuCopyEquipmentFromPanel(u_char arg0, u_char arg1) {
    s32 i;

    if (arg1 == 0) {
        for (i = 0; i < MENU_CHARACTER_WEAPON_SLOT_COUNT; i++) {
            g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg0]].weaponId[i] =
                ((u8*)g_Menu->pEquipmentPanel + i)[MENU_PANEL_WEAPON_ID];
            g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg0]].extraWeaponIds[i] =
                ((u8*)g_Menu->pEquipmentPanel + i)[MENU_PANEL_EXTRA_WEAPON_IDS];
        }
        for (i = 0; i < MENU_ACCESSORY_SLOT_COUNT; i++) {
            g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg0]].accessorySlots[i] =
                ((u8*)g_Menu->pEquipmentPanel + i)[MENU_PANEL_ACCESSORY_IDS];
        }
    } else {
        for (i = 0; i < MENU_GEAR_WEAPON_SLOT_COUNT; i++) {
            g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg0]].gearId].weaponId[i] =
                ((u8*)g_Menu->pEquipmentPanel + i)[MENU_PANEL_WEAPON_ID];
            g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg0]].gearId].extraWeaponIds[i] =
                ((u8*)g_Menu->pEquipmentPanel + i)[MENU_PANEL_EXTRA_WEAPON_IDS];
        }
        for (i = 0; i < MENU_ACCESSORY_SLOT_COUNT; i++) {
            g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg0]].gearId].accessorySlots[i] =
                ((u8*)g_Menu->pEquipmentPanel + i)[MENU_PANEL_ACCESSORY_IDS];
        }
    }
}
void MenuSetEquipmentSlotValue(u_char arg0, s32 arg1, s32 arg2, s32 arg3, u_char arg4, u_char arg5) {
    if (arg5 == 0) {
        if (arg4 == 0) {
            if (arg1 == 0) {
                g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg0]].weaponId[0] =
                    g_DressingRoomItemIds[arg3 + arg2];
            } else {
                if (arg1 < 0) {
                    return;
                }
                if (arg1 > MENU_ACCESSORY_SLOT_COUNT) {
                    return;
                }
                g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg0]].accessorySlots[arg1 - 1] =
                    g_DressingRoomItemIds[arg3 + arg2];
            }
        } else {
            g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg0]].extraWeaponIds[arg1] =
                g_DressingRoomItemIds[arg3 + arg2];
        }
    } else {
        if (arg4 == 0) {
            if (arg1 == 0) {
                g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg0]].gearId]
                    .weaponId[0] = g_DressingRoomItemIds[arg3 + arg2];
            } else {
                if (arg1 < 0) {
                    return;
                }
                if (arg1 > MENU_ACCESSORY_SLOT_COUNT) {
                    return;
                }
                g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg0]].gearId]
                    .accessorySlots[arg1 - 1] = g_DressingRoomItemIds[arg3 + arg2];
            }
        } else {
            g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg0]].gearId]
                .extraWeaponIds[arg1] = g_DressingRoomItemIds[arg3 + arg2];
        }
    }
}
void MenuUpdateDressingRoomTotals(u_char arg0) {
    u8 charId;

    charId = g_Menu->pManager->currentCharacterIDs[arg0];
    MenuCopyGearEquipmentSlots(g_Menu->pDressingRoom, g_GameState.characters[charId].gearId);
    charId = g_Menu->pManager->currentCharacterIDs[arg0];
    MenuFillDressingRoomGearStats(g_Menu->pDressingRoom, g_GameState.characters[charId].gearId);
    g_Menu->pDressingRoom->statValues[0] = g_Menu->pDressingRoom->totalAttack;
    g_Menu->pDressingRoom->statValues[1] = g_Menu->pDressingRoom->totalDefense;
    g_Menu->pDressingRoom->statValues[2] = g_Menu->pDressingRoom->totalEtherDefense;
    g_Menu->pDressingRoom->statValues[3] = g_Menu->pDressingRoom->totalResponsiveness;
    g_Menu->pDressingRoom->statValues[4] = g_Menu->pDressingRoom->totalAgility;
    g_Menu->pDressingRoom->statValues[5] = g_Menu->pDressingRoom->totalEtherAmplification;
}
// Draws the three item name strings of one dressing room slot.
void MenuRenderEquipmentSlotStrings(s32 arg0, s32 arg1, s32 arg2, u_char arg3, u_char arg4, u_char arg5, u_char arg6) {
    RECT rect;
    void* pStrings;
    u8* pBuf;
    u16 itemId;
    u_char slot;
    s32 i;

    itemId = g_DressingRoomItemIds[arg2 + arg1];
    slot = 0;
    if (arg5 != 0) {
        itemId = 0xFF;
    }
    if (itemId != 0) {
        if (arg3 == 0 && arg0 != 0) {
            slot = 1;
        }
        slot += arg4 * 2;
        switch (slot) {
        case 0:
            pStrings = g_Menu->pCharacterSpriteRecords->pStringLists[0];
            if (arg5 != 0) {
                if (arg3 == 0) {
                    itemId = g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg6]].weaponId[0];
                } else {
                    itemId = g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg6]].extraWeaponIds[arg0];
                }
            }
            break;
        case 1:
            pStrings = g_Menu->pCharacterSpriteRecords->pStringLists[1];
            if (arg5 != 0) {
                itemId = g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg6]].accessorySlots[arg0 - 1];
            }
            break;
        case 2:
            pStrings = g_Menu->pCharacterSpriteRecords->pStringLists[2];
            if (arg5 != 0) {
                if (arg3 == 0) {
                    itemId = g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg6]].gearId]
                        .weaponId[0];
                } else {
                    itemId = g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg6]].gearId]
                        .extraWeaponIds[arg0];
                }
            }
            break;
        case 3:
            pStrings = g_Menu->pCharacterSpriteRecords->pStringLists[3];
            if (arg5 != 0) {
                itemId = g_GameState.gears[g_GameState.characters[g_Menu->pManager->currentCharacterIDs[arg6]].gearId]
                    .accessorySlots[arg0 - 1];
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
void MenuReturnWeaponToInventory(u_char arg0, u_char arg1) {
    u_char* pIds;
    u_char* pQuantities;
    u_char characterId;
    u_char gearId;
    u_char weaponId;
    u_char found = 1;
    u_char count;
    s32 i;

    if (arg1 == 0) {
        pIds = g_GameState.weaponIDs;
        characterId = g_Menu->pManager->currentCharacterIDs[arg0];
        weaponId = g_GameState.characters[characterId].extraWeaponIds[0];
        g_GameState.characters[characterId].extraWeaponIds[0] = 0;
        pQuantities = g_GameState.weaponQuantities;
        count = MAX_INVENTORY_WEAPONS;
    } else {
        pIds = g_GameState.gearWeaponsIds;
        characterId = g_Menu->pManager->currentCharacterIDs[arg0];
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

// 99.08%, 2468 bytes vs retail 2472. Two residuals: in the two list-closing arms retail loads 'closeList = 1' before the lui/lw of g_Menu and leaves a nop in the load hole, ours puts the li in the hole; and two prologue 'sb' spills of the 1-initialised flags are ordered differently. Tried: do-while(0) barriers and nesting on closeList, six statement orders in each arm, s32 closeList. Also: a C jump table here would leave main/misc9's rodata range 4 bytes short, so a match needs a rodata carve in the yaml.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/menu/nonmatchings/main/misc9", func_801E05D0);
#else
void func_801E05D0(u_char arg0, u_char arg1, u_char arg2) {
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
    needsOpen = 1;
    group = 0;
    prevChar = 0xFF;
    slot = 0;
    needsWindow = 1;
    col = 0;
    prevSlot = 0xFF;
    prevCol = 0xFF;
    needsPanel = 0;
    cursorVisible = 0;
    reopenList = 0;
    listOpen = 0;
    prevRow = 0xFF;
    row = 0;
    kind = arg2;

    g_Menu->pManager->shouldRenderUnk358Prims = 0;
    MenuInitializeCharacterSpriteRecords(arg2);
    MenuCopyEquipmentToPanel(arg0, kind);

    while (active) {
        MenuRenderFrame();
        if (needsOpen || arg0 != prevChar) {
            func_801D8EA4(arg0, group + 1, listOpen, kind);
            MenuCreateListWindow(group, kind);
            needsOpen = 0;
        }
        if (row != prevRow || arg0 != prevChar) {
            count = func_801DE5CC(arg0, row, slot, group, kind);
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
        if (col != prevCol || arg0 != prevChar || row != prevRow) {
            if (needsPanel) {
                MenuSetEquipmentSlotValue(arg0, slot, col, row, group, kind);
            }
            needsPanel = 1;
            if (kind == 0) {
                MenuApplyEquippedItemBonuses(g_Menu->pDressingRoom, g_Menu->pManager->currentCharacterIDs[arg0]);
                MenuComputeCharacterStats(g_Menu->pDressingRoom, g_Menu->pManager->currentCharacterIDs[arg0]);
            } else {
                MenuUpdateDressingRoomTotals(arg0);
            }
            MenuRenderEquipmentSlotStrings(slot, col, row, group, kind, 0, arg0);
            MenuDrawStatTable(arg0, 1, listOpen, kind);
            prevCol = col;
            prevRow = row;
        }
        if (slot != prevSlot || arg0 != prevChar) {
            MenuRenderEquipmentSlotStrings(slot, col, row, group, kind, 1, arg0);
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
            prevChar = arg0;
        }
        if (needsWindow) {
            MenuCreateWindow(2, 0x94, 0xA, 0x94, 0x74, 0, 1, 4, 1);
            MenuCreateWindow(3, 0x6C, 0x87, 0xC4, 0x48, 0, 1, 4, 0);
            MenuCreateWindow(5, 8, 0x8E, 0x60, 0x40, 0, 1, 4, 0);
            if (arg1) {
                MenuStartOpenAnimation();
                MenuTweenCharacterWindows(0, 0);
                while (g_Menu->transitionEffectState) {
                    MenuRenderFrame();
                }
            }
            do {
                g_Menu->pCursors->shouldRender[0] = 1;
                g_Menu->pManager->playTimeDigitsActive = 0;
            } while (0);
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
                MenuCopyEquipmentToPanel(arg0, arg2);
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
                if (g_Menu->pManager->currentCharacterIDs[arg0] == MENU_TWO_WEAPON_SLOT_CHARACTER_ID) {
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
                if (MenuStepPartySlot(arg0, 0, kind) != arg0) {
                    arg0 = MenuStepPartySlot(arg0, 0, kind);
                    group = 0;
                    needsPanel = 0;
                }
                break;
            case MENU_INPUT_PREV:
                if (MenuStepPartySlot(arg0, 1, kind) != arg0) {
                    arg0 = MenuStepPartySlot(arg0, 1, kind);
                    group = 0;
                    needsPanel = 0;
                }
                break;
            }
        } else {
            closeList = 0;
            switch (g_Menu->input) {
            case MENU_INPUT_BACK:
                MenuCopyEquipmentFromPanel(arg0, arg2);
                cursorVisible = 0;
                g_Menu->pCursors->shouldRender[0] = 1;
                closeList = 1;
                MenuBuildArrowCursorPrim(0, row, 3, 0);
                col = 0;
                prevChar = 0xFF;
                g_Menu->pManager->shouldRenderArrowCursor[0] = 0;
                break;
            case MENU_INPUT_CONFIRM:
                equipResult = MenuEquipItemFromPanel(arg0, slot, group, kind);
                prevChar = 0xFF;
                if (equipResult != 0) {
                    group ^= 1;
                    needsOpen = 1;
                    reopenList = 1;
                    MenuReturnWeaponToInventory(arg0, kind);
                }
                MenuCopyEquipmentToPanel(arg0, kind);
                cursorVisible = 0;
                g_Menu->pCursors->shouldRender[0] = 1;
                closeList = 1;
                MenuBuildArrowCursorPrim(0, row, 3, 0);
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
                ((u8*)g_Menu->unk35C)[0x32F2] = 0;
            }
        }
    }
    MenuHidePointerCursors();
    MenuFreeArrowCursor(0);
}
#endif


/* Best: 98.88%, 2468 bytes (retail 2472), 617 vs 618 insns - 4 bytes short, so
   PARKED. Everything in the body below is retail's: the prologue save order, all
   three redraw guards, both switches with retail's case-body order (outer: 5, 4,
   0/2, 1, 3, 9, 10; inner: 5, 4, 1, 3), the eight setXYWH stores with their
   reloaded `g_Menu->pCursors`, and every call argument.
   ROUND 594: re-measured, 98.88 / 2468 / 617 under gcc-2.6.0 is current. The
   residual is sched2, not gas: cc1's own output (build/src/menu/main/misc9.c.s:5018)
   already has `li $16,1` between `lw $2,g_Menu` and `lw $2,828($2)`, so the
   `li` is scheduled into the load-use hole inside cc1 and maspsx then has nothing
   to pad. NEW SPELLING measured dead this round: wrapping the assignment itself in
   its own loop block (`do { closeList = 1; } while (0);`, as opposed to the
   barrier BETWEEN the two statements the earlier rounds tried) is BYTE-IDENTICAL
   to the plain body - 98.88 / 2468 / 617 - so the loop note does not pin the `li`
   either. With no dependency to hang it on, no source order reaches retail's
   position for that constant.
   THE ONE MISSING INSTRUCTION IS A GAS LOAD-DELAY `nop`, and it is a scheduler
   tie, not a structure error: in the inner switch's shared tail retail keeps
   `lui v0,g_Menu / lw v0,0(v0) / nop / lw v0,0x33C(v0)` (a load-use hole gas
   pads) and has its `li s0,0x1` for `closeList` ten insns EARLIER, right after
   the `MenuCopyEquipmentFrom/ToPanel` call; our compile sinks that `li` into the
   hole, so gas has nothing to pad and the function is one insn short.
   MEASURED SPELLINGS of the closeList/shouldRender pair: `closeList = 1;` then a
   separate `g_Menu->pCursors->shouldRender[0] = 1;` (either statement order)
   cse's the two constants into one, so the store becomes `sb s0,0x140` and the
   body is 615 insns (2464 bytes, 98.39%); the order `shouldRender[0] = 1;` then
   `closeList = 1;` (what the body below uses) keeps retail's TWO `li 1` - `li
   t0` for the store, `li s0` for closeList - but still sinks the `li s0`
   (617/2468); the embedded form `closeList = g_Menu->pCursors->shouldRender[0]
   = 1;` gives the same shape as that, and `store = closeList = 1` or a
   `do { } while (0);` around the pair are worse (615/2464). Putting
   `closeList = 1;` BEFORE the `MenuCopyEquipmentToPanel(arg0, kind)` call in the
   same arm breaks the arm: 620 insns, 2480 bytes, 93.26%. An 8-minute permute.sh
   run on the 98.42% body (2205 iterations) found only the slotRow change below,
   so this tie is not reachable by random statement reordering. Round 419 measured
   two more orders, both 616 insns / 2464 bytes / 98.71: `closeList = 1;` between
   the MenuCopyEquipmentToPanel call and `cursorVisible = 0;`, and between
   `cursorVisible = 0;` and the shouldRender store - in both, cse merges the two QI
   1s (lever c-moved-constant-merges-then-sinks).
   ROUND 432: un-parked and re-measured, the note's number is current (98.88%,
   2468 bytes, 617 insns under gcc-2.6.0). One new spelling measured: closeList
   = 1 FIRST, then MenuBuildArrowCursorPrim, then the shouldRender store (i.e.
   the store moved below the call so cse cannot merge the two QI 1s) - 617
   insns / 2468 bytes / 98.00, so no merge and both `li 1`s survive, but cc1 then
   sinks the store below the call (`jal / lw g_Menu / #nop / lw 0x33C / li s0 /
   sb s0,0x140`) and the arm loses retail's shape without gaining the nop. Worth
   knowing for the next attempt: the BACK arm of this same function ALREADY has
   retail's shape - on the current body cc1 hoists its `li s0,1` above the
   cursor-prim argument setup AND keeps both `li 1`s (emission: `jal
   MenuCopyEquipmentFromPanel / li s0,1 / move a0,0 / move a1,row / lw g_Menu /
   li a2,3 / sb $0,col / lw pCursors / move a3,0 / li t0,1 / jal`) - so the
   hoist is reachable in this unit and the residual is only why cse merges the
   pair in the CONFIRM arm; every order that puts closeList first merges it.
   PROLOGUE: the init block must assign prevRow = 0xFF and row = 0 AFTER
   listOpen = 0, not before needsPanel - that is worth 98.56 to 98.88. The two
   prologue rows still differing are the `sb t0,0x38` (active) and `sb t0,0x40`
   (needsWindow) stores, emitted about two insns later than retail's among the
   callee-save spills; the statement order already equals retail's, so those are
   the same scheduler floating stores and not a source shape to hunt.
   PRESET RULED OUT (round 396, this body): 98.56 on the unit's gcc-2.6.0, 98.3
   on plain 2.7.2, 95.0 on 2.7.2-cdk, 71.7 on 2.6.0 -O3, and 2.6.0 -G0 does not
   compile the unit at all.
   Also needed and already in: prevChar is u_char and group is u_char (retail
   masks both sides of every `!= prevChar` and does `andi ...s6,0xff` at the
   calls); `scrollY = 100 * row / count; scrollY = scrollY / 2;` as two
   statements (one expression puts the div result in v0, retail uses a1); the
   y-row table read via `(pSlotY = &g_MenuEquipmentSlotRowY[...][0])[0]` inside the setXYWH
   argument (a separate statement hoists the index math into the two load-delay
   slots and costs two more nops; 4 lhu of it, so the address - not the value -
   is what retail CSEs into $s0), and that row index in its own `s32 slotRow`
   local at the 2nd and 3rd y store, which is what closed the old v0/v1-vs-v1/v0
   swap of the table and prim addresses (98.42 -> 98.56; found by permute.sh).
   JUMP TABLE (round 419, MEASURED - this replaces the old "C .rodata lands before
   asm .rodata" reading, which is the REPORT-mode artifact lever
   i-jtbl-offset-follows-file-position describes): this stub owns jtbl_801C515C at
   +0x60 of the unit's .rodata range (0xFC..0x18C, three 0x30-byte tables:
   func_801DBE54's at +0x00, func_801DDF24's at +0x30, this one last; 11 cases =
   44 bytes plus 4 of pad each). Unparking this body and building in MATCHING mode
   (check_bin.sh menu) gives an object .rodata of 0x8C with the two asm tables at
   +0x00 and +0x30 and this function's C table at +0x60 - retail's EXACT address -
   because cc1 emits function_rodata after its own function's body
   (build/src/menu/main/misc9.c.s ends with the .align 3 table, i.e. after the two
   earlier stubs' .include'd .rodata). The only thing missing is the trailing
   4-byte zero word, so the unit's .rodata is 4 short of its range and
   `culprit.sh menu` then lists every function of the overlay as shifted - exactly
   the misc10 case config/menu.yaml already fixes with a 4-byte carve
   (`[0x248, rodata]` there). So this function ships iff (a) the C reaches retail's
   2472 bytes and (b) `[0x188, rodata]` is added before main/misc10's range.
   Semantics: the character/gear equipment panel - arg2 != 0 is the gear panel,
   arg1 asks for the open animation, and group (toggled by LEFT/RIGHT on
   character id 4 and by a successful equip) selects the weapon vs accessory page
   whose four row y's are g_MenuEquipmentSlotRowY[group][slot]. Slot 0 is the weapon, 1..3 the
   accessories; for gears (arg2 != 0) with group != 0 slots 1 and 2 are skipped.
   ROUND 551: un-parked and re-measured - 98.88% / 2468 / 617 is current under
   gcc-2.6.0 (this function IS lever c-moved-constant-merges-then-sinks; the
   class is c-two-loads-hoist-the). TWO NEW spellings measured dead on the
   CONFIRM arm, both at 617 insns / 2468 bytes: a `do { } while (0);` between
   `closeList = 1;` and the shouldRender store DOES stop the cse merge (both
   `li 1`s survive - the store keeps `li t0`) but the loop note then floats the
   `cursorVisible = 0` store BELOW the cursor-prim call, so the emission becomes
   `jal / sb t0,0x140 / lw g_Menu / li s0 / sb $0,0x50 / lw 0x33C` = 98.56%
   (128 differing lines); the same barrier with the natural store-then-closeList
   order is byte-identical to the body below (98.88%, 126 lines - the barrier is
   folded away). So the arm's early `li s0` is not reachable from a barrier
   either, and the residual is exactly the sourced/sinked `li` in the
   `lw g_Menu` load hole.
   SHIP CONDITION, re-checked this round against config/menu.yaml: this stub is
   convertible (tools/scripts/convertible.py prints OK, 630 insns) but its
   jtbl_801C515C has to land at +0x60 of the unit's [0xFC,0x18C) = 0x90-byte
   rodata range, and a C table is 0x2C with no trailing zero word, so the unit's
   .rodata comes out 4 short: it needs a `[0x188, rodata]` carve before
   main/misc10's [0x18C, .rodata] (the misc10 case at [0x248, rodata] is the
   same fix) AND the 2472-byte body. Do not hunt the last instruction without
   that carve.
   ROUND 634: LAYOUT QUESTION SETTLED BY MEASUREMENT, and the round-525 reading is
   the WRONG one. Un-parked this body and built in MATCHING mode: the unit object's
   .rodata is 0x8C and `objdump -s -j .rodata` shows the two asm tables at +0x00 and
   +0x30 (12 words each, retail's trailing zero word included) and THIS function's
   C table THIRD, at +0x60 = retail's jtbl_801C515C address, with 11 words / 0x2C.
   So an owner's C table lands where its function sits in the file and converting
   this stub alone does NOT permute the range (round 419 was right); the range is 4
   bytes short only because the C table lacks retail's twelfth (zero) word, and
   `culprit.sh menu` starts at the first byte of .text (0x801CC6EA), not inside the
   blob, i.e. no table moved. Ship condition, both halves still open: the 2472-byte
   body AND a 4-byte anonymous carve `[0x188, rodata]` (misc9 range shortened to
   [0xFC, .rodata, main/misc9] ..0x188), exactly the misc10 precedent at 0x248.
   THE ONE MISSING INSTRUCTION, reconfirmed from the object: the entire body differs
   from retail only in the prologue's two floated stores (0x38/0x40) and this arm's
   sunk `li s0,1`; retail's `li s0,1` sits right after the MenuCopyEquipmentToPanel
   delay slot and gas then pads the `lw g_Menu / lw 0x33C` load hole with the nop,
   ours sinks the `li` into the hole. NEW DEAD END measured: declaring closeList
   `u32` with `if ((u8)closeList)` (a QI/SI mode mismatch, which DOES stop the cse
   merge that kills the closeList-first order) is 97.98 / 2468 / 617 with 140
   differing lines - sched2 sinks the `li` anyway, so the mode of the flag is not the
   handle.
   ROUND 658, three more barrier placements measured dead (the residual is a scheduler
   rank tie: a set of a constant read only outside this block has rank 1, so sched2
   always parks it in the load hole; retail's early position needs a block boundary
   that the empty-statement barrier cannot supply here): `do { } while (0);` at the
   HEAD of the arm with the closeList-first order is 98.71 / 2464 / 616 (the label
   does not stop the QI-constant cse merge, so the second `li 1` is lost); the same
   barrier between the shouldRender store and the cursor-prim call, retail's store
   order kept, is byte-identical to the body below (98.88, the barrier folds away);
   and `closeList = 1;` moved to the END of the arm, after the shouldRenderArrowCursor
   store, is 98.45 / 2468 / 617 with 200 differing lines (the store then loses its
   jal delay slot). Do not re-spell this arm without a new idea about the block
   boundary. */

