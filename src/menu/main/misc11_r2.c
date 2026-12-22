#include "common.h"

#include "menu/save_slot.h"
#include "system/menu.h"


// Quantity MenuFillInventoryTables gives every filled slot.
#define MENU_INVENTORY_FILL_QUANTITY 10

// Extent of the texture window MenuInitializeWindowGraphics gives the window's
// draw modes: one whole 256x256 VRAM page, in VRAM words.
#define MENU_TEXTURE_WINDOW_SIZE 256

void MenuSaveSlotWriteGameState(MenuSaveSlot* pSlot) {
    MenuSaveCharacter* pSaveCharacter;
    GameGear* pGear;
    MenuSaveGear* pSaveGear;
    u8 i;
    u32 size;

    for (i = 0; i < MAX_GAME_CHARACTERS; i++) {
        pSaveCharacter = &pSlot->characters[i];
        *pSaveCharacter = *(MenuSaveCharacter*)&g_GameState.characters[i];
    }
    for (i = 0; i < MAX_GAME_GEARS; i++) {
        pSaveGear = &pSlot->gears[i];
        pGear = &g_GameState.gears[i];
        pSaveGear->head = *(MenuSaveGearHead20*)pGear;
        pSaveGear->headTail = *(MenuSaveGearHead08*)&pGear->weaponData[2];
        pSaveGear->unk28 = *(u32*)pGear->unk5C;
        pSaveGear->fuel = pGear->fuel;
        pSaveGear->hp = pGear->hp;
        pSaveGear->unk38 = pGear->unk99;
        pSaveGear->attackPower = pGear->attackPower;
        pSaveGear->baseWeightClass = pGear->baseWeightClass;
    }
    pSlot->namesA = *(MenuSaveNamesA*)g_GameState.strings;
    pSlot->namesB =
        *(MenuSaveNamesB*)&g_GameState.strings[sizeof(MenuSaveNamesA) / sizeof(StringEntry)];
    pSlot->unk1648 = *(MenuSaveBlob0x78*)g_GameState.unk1648;
    pSlot->unk16C0 = *(MenuSaveBlob0x160*)&g_GameState.conditionRows[0].commandMask;
    pSlot->unk1820 = *(MenuSaveBlob0x100*)&g_GameState.worldMapPosX;
    size = sizeof(pSlot->unk1920);
    memcpy(&pSlot->unk1920, (u8*)&g_GameState + 0x1920, size);
}

void MenuApplyGearFrame(MenuDressingRoom*, u8);
void MenuApplyGearArmor(MenuDressingRoom*, u8);
void MenuApplyGearEngine(MenuDressingRoom*, u8);
void MenuApplyGearAccessories(MenuDressingRoom*, u8);

void MenuSaveSlotReadGameState(MenuSaveSlot* pSlot, MenuDressingRoom* pDressingRoom) {
    MenuSaveCharacter* pSaveCharacter;
    GameGear* pGear;
    MenuSaveGear* pSaveGear;
    u8 i;
    u32 size;

    for (i = 0; i < MAX_GAME_CHARACTERS; i++) {
        pSaveCharacter = &pSlot->characters[i];
        *(MenuSaveCharacter*)&g_GameState.characters[i] = *pSaveCharacter;
    }
    *(MenuSaveBlob0x160*)&g_GameState.conditionRows[0].commandMask = pSlot->unk16C0;
    for (i = 0; i < MAX_GAME_GEARS; i++) {
        pGear = &g_GameState.gears[i];
        pSaveGear = &pSlot->gears[i];
        *(MenuSaveGearHead20*)pGear = pSaveGear->head;
        *(MenuSaveGearHead08*)&pGear->weaponData[2] = pSaveGear->headTail;
        *(u32*)pGear->unk5C = pSaveGear->unk28;
        MenuApplyGearFrame(pDressingRoom, i);
        MenuApplyGearArmor(pDressingRoom, i);
        MenuApplyGearEngine(pDressingRoom, i);
        MenuApplyGearAccessories(pDressingRoom, i);
        pGear->fuel = pSaveGear->fuel;
        pGear->hp = pSaveGear->hp;
        pGear->unk99 = pSaveGear->unk38;
        pGear->attackPower = pSaveGear->attackPower;
        pGear->baseWeightClass = pSaveGear->baseWeightClass;
    }
    *(MenuSaveNamesA*)g_GameState.strings = pSlot->namesA;
    *(MenuSaveNamesB*)&g_GameState.strings[sizeof(MenuSaveNamesA) / sizeof(StringEntry)] =
        pSlot->namesB;
    *(MenuSaveBlob0x78*)g_GameState.unk1648 = pSlot->unk1648;
    *(MenuSaveBlob0x100*)&g_GameState.worldMapPosX = pSlot->unk1820;
    size = sizeof(pSlot->unk1920);
    memcpy((u8*)&g_GameState + 0x1920, &pSlot->unk1920, size);
}

void MenuFillInventoryTables(void) {
    u8 i;

    for (i = 1; i < MENU_WEAPON_ID_COUNT; i++) {
        g_GameState.weaponIDs[i] = i;
        g_GameState.weaponQuantities[i] = MENU_INVENTORY_FILL_QUANTITY;
    }
    for (i = 1; i < MENU_ACCESSORY_ID_COUNT; i++) {
        g_GameState.accessoryIDs[i] = i;
        g_GameState.accessoryQuantities[i] = MENU_INVENTORY_FILL_QUANTITY;
    }
    for (i = 1; i < MENU_ITEM_ID_COUNT; i++) {
        g_GameState.itemIDs[i + 2] = i;
        g_GameState.itemQuantities[i + 2] = MENU_INVENTORY_FILL_QUANTITY;
    }
    for (i = 1; i < MENU_GEAR_WEAPON_ID_COUNT; i++) {
        g_GameState.gearWeaponsIds[i] = i;
        g_GameState.gearWeaponsQty[i] = MENU_INVENTORY_FILL_QUANTITY;
    }
    for (i = 1; i < MENU_GEAR_PART_ID_COUNT; i++) {
        g_GameState.gearPartsIds[i] = i;
        g_GameState.gearPartsQty[i] = MENU_INVENTORY_FILL_QUANTITY;
    }
}

// Resets the eleven 0x20-byte per-gear stat limit rows the gear screens clamp
// against, plus the party flag word.  BattleInitItemInventoryAndConditionMasks
// (src/battle/main/misc19.c) writes the same rows, with battle's values.
void MenuResetConditionMasks(void) {
    g_GameState.characterFlags = MENU_CHARACTER_FLAG_MASK;
    g_GameState.conditionRows[0x00].commandMask = 0xFFF8;
    g_GameState.conditionRows[0x00].characterConditionMask = 0xFF00;
    g_GameState.conditionRows[0x00].gearCommandMask = 0xFFF0;
    g_GameState.conditionRows[0x00].gearConditionMask = 0xFE00;
    g_GameState.conditionRows[0x00].statusFlags = 0xE000;
    g_GameState.conditionRows[0x00].unk1B = 7;
    g_GameState.conditionRows[0x01].commandMask = 0xFFE0;
    g_GameState.conditionRows[0x01].characterConditionMask = 0xFFF0;
    g_GameState.conditionRows[0x01].gearCommandMask = 0xFFF0;
    g_GameState.conditionRows[0x01].gearConditionMask = 0xFFF0;
    g_GameState.conditionRows[0x01].statusFlags = 0xC000;
    g_GameState.conditionRows[0x01].unk1B = 7;
    g_GameState.conditionRows[0x02].commandMask = 0xFFE0;
    g_GameState.conditionRows[0x02].characterConditionMask = 0xFFE0;
    g_GameState.conditionRows[0x02].gearCommandMask = 0xFFF0;
    g_GameState.conditionRows[0x02].gearConditionMask = 0xFF00;
    g_GameState.conditionRows[0x02].statusFlags = 0x8000;
    g_GameState.conditionRows[0x02].unk1B = 7;
    g_GameState.conditionRows[0x03].commandMask = 0xFFE0;
    g_GameState.conditionRows[0x03].characterConditionMask = 0xFFC0;
    g_GameState.conditionRows[0x03].gearCommandMask = 0xFFF0;
    g_GameState.conditionRows[0x03].gearConditionMask = 0xFF00;
    g_GameState.conditionRows[0x03].statusFlags = 0xF000;
    g_GameState.conditionRows[0x03].unk1B = 7;
    g_GameState.conditionRows[0x04].commandMask = 0xFFC0;
    g_GameState.conditionRows[0x04].characterConditionMask = 0xFFC0;
    g_GameState.conditionRows[0x04].gearCommandMask = 0xFFF0;
    g_GameState.conditionRows[0x04].gearConditionMask = 0xFFC0;
    g_GameState.conditionRows[0x04].statusFlags = 0xE000;
    g_GameState.conditionRows[0x04].unk1B = 7;
    g_GameState.conditionRows[0x05].commandMask = 0xFFC0;
    g_GameState.conditionRows[0x05].characterConditionMask = 0xF000;
    g_GameState.conditionRows[0x05].gearCommandMask = 0xFFF0;
    g_GameState.conditionRows[0x05].gearConditionMask = 0xF000;
    g_GameState.conditionRows[0x05].statusFlags = 0x8000;
    g_GameState.conditionRows[0x05].unk1B = 7;
    g_GameState.conditionRows[0x06].commandMask = 0xFFC0;
    g_GameState.conditionRows[0x06].characterConditionMask = 0xFF00;
    g_GameState.conditionRows[0x06].gearCommandMask = 0xFFF0;
    g_GameState.conditionRows[0x06].gearConditionMask = 0xFF00;
    g_GameState.conditionRows[0x06].statusFlags = 0x8000;
    g_GameState.conditionRows[0x06].unk1B = 7;
    g_GameState.conditionRows[0x07].commandMask = 0x0000;
    g_GameState.conditionRows[0x07].characterConditionMask = 0xFF00;
    g_GameState.conditionRows[0x07].gearCommandMask = 0x0000;
    g_GameState.conditionRows[0x07].gearConditionMask = 0xFF00;
    g_GameState.conditionRows[0x07].statusFlags = 0x0000;
    g_GameState.conditionRows[0x07].unk1B = 7;
    g_GameState.conditionRows[0x08].commandMask = 0x0000;
    g_GameState.conditionRows[0x08].characterConditionMask = 0xF800;
    g_GameState.conditionRows[0x08].gearCommandMask = 0xFFF0;
    g_GameState.conditionRows[0x08].gearConditionMask = 0x0000;
    g_GameState.conditionRows[0x08].statusFlags = 0xE000;
    g_GameState.conditionRows[0x08].unk1B = 7;
    g_GameState.conditionRows[0x09].commandMask = 0xFFE0;
    g_GameState.conditionRows[0x09].characterConditionMask = 0xFFE0;
    g_GameState.conditionRows[0x09].gearCommandMask = 0xFFF0;
    g_GameState.conditionRows[0x09].gearConditionMask = 0xFFE0;
    g_GameState.conditionRows[0x09].statusFlags = 0x8000;
    g_GameState.conditionRows[0x09].unk1B = 7;
    g_GameState.conditionRows[0x0A].commandMask = 0xFFC0;
    g_GameState.conditionRows[0x0A].characterConditionMask = 0xFF00;
    g_GameState.conditionRows[0x0A].gearCommandMask = 0xFFF0;
    g_GameState.conditionRows[0x0A].gearConditionMask = 0xFF00;
    g_GameState.conditionRows[0x0A].statusFlags = 0x8000;
    g_GameState.conditionRows[0x0A].unk1B = 7;
}
// Builds window `windowIndex`'s background quad and its four border strips.  The
// same body ships as MemberChangeMenuInitializeWindowGraphics.
void MenuInitializeWindowGraphics(u_char windowIndex) {
    RECT texWindow;
    MenuWindow* pWindow;
    u_char i;

    pWindow = g_Menu->windows[windowIndex];

    texWindow.y = 0;
    texWindow.x = 0;
    texWindow.h = MENU_TEXTURE_WINDOW_SIZE;
    texWindow.w = MENU_TEXTURE_WINDOW_SIZE;

    g_Menu->pManager->shouldRenderWindow[windowIndex] = FALSE;
    g_Menu->pManager->isWindowOpening[windowIndex] = 0;

    // Window background
    for (i = 0; i < MENU_RENDER_CONTEXT_COUNT; i++) {
        SetPolyG4(&pWindow->polysBackground[i]);
        setRGB0(&pWindow->polysBackground[i], 104, 104, 104);
        setRGB1(&pWindow->polysBackground[i], 104, 104, 104);
        setRGB2(&pWindow->polysBackground[i], 104, 104, 104);
        setRGB3(&pWindow->polysBackground[i], 104, 104, 104);
        SetSemiTrans(&pWindow->polysBackground[i], 1);
        SetDrawMode(
            &pWindow->drawModes[i],
            0, 0,
            GetTPage(0, 0, g_Menu->texPageX0, g_Menu->texPageY0),
            &texWindow
        );
    }

    // Window borders
    for (i = 0; i < 4; i++) {
        SetPolyFT4(&pWindow->polysWindowBorderTop[i]);
        SetShadeTex(&pWindow->polysWindowBorderTop[i], 1);
        setRGB0(&pWindow->polysWindowBorderTop[i], 0xFF, 0xFF, 0xFF);
        pWindow->polysWindowBorderTop[i].tpage = GetTPage(g_Menu->texPage0, 0, g_Menu->texPageX0, g_Menu->texPageY0);
        pWindow->polysWindowBorderTop[i].clut = GetClut(g_Menu->clutX0, g_Menu->clutY0);

        SetPolyFT4(&pWindow->polysWindowBorderBottom[i]);
        SetShadeTex(&pWindow->polysWindowBorderBottom[i], 1);
        setRGB0(&pWindow->polysWindowBorderBottom[i], 0xFF, 0xFF, 0xFF);
        pWindow->polysWindowBorderBottom[i].tpage = GetTPage(g_Menu->texPage1, 0, g_Menu->texPageX1, g_Menu->texPageY1);
        pWindow->polysWindowBorderBottom[i].clut = GetClut(g_Menu->clutX1, g_Menu->clutY1);

        SetPolyFT4(&pWindow->polysWindowBorderLeft[i]);
        SetShadeTex(&pWindow->polysWindowBorderLeft[i], 1);
        setRGB0(&pWindow->polysWindowBorderLeft[i], 0xFF, 0xFF, 0xFF);
        pWindow->polysWindowBorderLeft[i].tpage = GetTPage(g_Menu->texPage2, 0, g_Menu->texPageX2, g_Menu->texPageY2);
        pWindow->polysWindowBorderLeft[i].clut = GetClut(g_Menu->clutX2, g_Menu->clutY2);

        SetPolyFT4(&pWindow->polysWindowBorderRight[i]);
        SetShadeTex(&pWindow->polysWindowBorderRight[i], 1);
        setRGB0(&pWindow->polysWindowBorderRight[i], 0xFF, 0xFF, 0xFF);
        pWindow->polysWindowBorderRight[i].tpage = GetTPage(g_Menu->texPage3, 0, g_Menu->texPageX3, g_Menu->texPageY3);
        pWindow->polysWindowBorderRight[i].clut = GetClut(g_Menu->clutX3, g_Menu->clutY3);
    }
}
