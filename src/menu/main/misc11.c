#include "common.h"
#include "system/menu.h"
#include "menu/save_slot.h"
#include "menu/prim_buffer.h"
#include "menu/main.h"

extern u8 g_GearPilotIds[];
extern u8 MenuGetGearWeightClassExcess(u8 gearId);

void MenuApplyGearAccessories(MenuDressingRoom* pDressingRoom, u8 gearId) {
    GameGear* pGear;
    GearAccessory* pAccessory;
    u8 accessoryInd;
    u8 i;
    u8 characterId;
    u16* pFlags1;
    u16* pFlags2;

    pGear = &g_GameState.gears[gearId];
    characterId = g_GearPilotIds[gearId];

    pFlags1 = &g_GameState.skillRows[characterId].gearCommandMask;
    pFlags2 = &g_GameState.skillRows[characterId].statusFlags;

    pGear->defenseFromEquipment = 0;
    pGear->etherDefenseFromEquipment = 0;
    pGear->weightFromEquipment = 0;
    pGear->accessoryEffectFlags9 = 0;
    pGear->guardReductionFromEquipment = 0;
    pGear->responsivenessFromEquipment = 0;
    pGear->agilityFromEquipment = 0;
    pGear->accessoryHealTenths = 0;
    pGear->accessoryEffectFlags4 = 0;
    pGear->etherAmplificationFromEquipment = 0;

    for (i = 0; i < 16; i++) {
        pGear->accessoryResistances[i] = 0;
    }

    for (i = 0; i < 4; i++) {
        pGear->agilityPenaltyOffsets[i] = 0;
    }

    for (i = 0; i < GEAR_ACCESSORY_BONUS_COUNT; i++) {
        pGear->accessoryBonuses[i] = 0;
    }

    pGear->accessoryEffectFlags1 = 0;
    pGear->accessoryEffectFlags2 = 0;
    pGear->accessoryEffectFlags3 &= 0xF000;
    *pFlags1 &= 0xFB6F;

    for (accessoryInd = 0; accessoryInd < 3; accessoryInd++) {
        pAccessory = pDressingRoom->pGearAccessories;
        pAccessory += pGear->accessorySlots[accessoryInd];

        pGear->defenseFromEquipment += pAccessory->defense;
        pGear->etherDefenseFromEquipment += pAccessory->etherDefense;
        pGear->weightFromEquipment += pAccessory->weight;
        pGear->guardReductionFromEquipment += pAccessory->unk18;
        pGear->responsivenessFromEquipment += pAccessory->responsiveness;
        pGear->etherAmplificationFromEquipment += pAccessory->etherAmplification;

        for (i = 0; i < 4; i++) {
            pGear->agilityPenaltyOffsets[i] += pAccessory->unk10[i];
        }

        switch (pAccessory->effectType) {
            case 1:
                pGear->accessoryEffectFlags1 |= pAccessory->effectFlags;
                break;
            case 2:
                pGear->accessoryEffectFlags2 |= pAccessory->effectFlags;
                break;
            case 3:
                pGear->accessoryEffectFlags3 |= pAccessory->effectFlags;
                break;
            case 4:
                pGear->accessoryEffectFlags4 |= pAccessory->effectFlags;
                for (i = 0; i < 16; i++) {
                    if (pAccessory->effectFlags & (0x8000 >> i)) {
                        pGear->accessoryResistances[i] += pAccessory->effectAmount;
                    }
                }
                break;
            case 5:
                pGear->accessoryHealTenths += pAccessory->effectFlags;
                break;
            case 6:
                if ((*pFlags1 & 0x1000) && (*pFlags1 & 0x800)) {
                    *pFlags1 |= 0x400;
                }
                break;
            case 7:
                if ((*pFlags1 & 0x200) && (*pFlags1 & 0x100)) {
                    *pFlags1 |= 0x80;
                }
                break;
            case 8:
                if ((*pFlags1 & 0x40) && (*pFlags1 & 0x20)) {
                    *pFlags1 |= 0x10;
                }
                break;
            case 9:
                pGear->accessoryEffectFlags9 |= pAccessory->effectFlags;
            case 10:
                pGear->accessoryBonuses[GEAR_ACCESSORY_BONUS_ATTACK] += (u8)pAccessory->effectFlags;
                break;
            case 11:
                pGear->accessoryBonuses[GEAR_ACCESSORY_BONUS_CHARGE] += (u8)pAccessory->effectFlags;
                break;
        }
    }

    pGear->weightPenalty = MenuGetGearWeightClassExcess(gearId);
    if (pGear->accessoryHealTenths) {
        *pFlags2 |= 0x8000;
    } else if (gearId == g_GameState.characters[g_GearPilotIds[gearId]].gearId) {
        *pFlags2 &= 0x7FFF;
    }
}
void MenuApplyGearWeapons(MenuDressingRoom* pDressingRoom, u8 gearId) {
    GameGear* pGear = &g_GameState.gears[gearId];
    GearWeapon* pWeapon;

    pWeapon = pDressingRoom->pGearWeapons;
    pWeapon += pGear->weaponId[0];
    pGear->weaponData[0].attack = pWeapon->attack;
    pGear->weaponData[0].flags = pWeapon->flags;
    pGear->weaponData[0].chance = pWeapon->chance;
    pGear->weaponData[0].conditionKind = pWeapon->conditionKind;

    pGear->weaponFileIndex = pWeapon->weaponFileIndex;
    pGear->weaponAnimIndexBase[0] = pWeapon->weaponAnimIndexBase[0];
    pGear->weaponAnimIndexBase[1] = pWeapon->weaponAnimIndexBase[1];
    pGear->weaponAnimIndexBase[2] = pWeapon->weaponAnimIndexBase[2];

    if (pGear->weaponData[0].conditionKind == 100) {
        pGear->accessoryEffectFlags3 = pGear->accessoryEffectFlags3 & 0xFFF;
        pGear->accessoryEffectFlags3 |= pGear->weaponData[0].flags;
    }
    if ((gearId == 5) || (gearId == 0xD)) {
        pWeapon = pDressingRoom->pGearWeapons;
        pWeapon += pGear->extraWeaponIds[0];

        pGear->weaponData[0].attack = pWeapon->attack;
        pGear->weaponData[0].flags = pWeapon->flags;
        pGear->weaponData[0].chance = pWeapon->chance;
        pGear->weaponData[0].conditionKind = pWeapon->conditionKind;
        pGear->weaponAnimIndexBase[0] = pWeapon->weaponAnimIndexBase[0];

        pWeapon = pDressingRoom->pGearWeapons;
        pWeapon += pGear->extraWeaponIds[1];
        pGear->weaponData[1].attack = pWeapon->attack;
        pGear->weaponData[1].flags = pWeapon->flags;
        pGear->weaponData[1].chance = pWeapon->chance;
        pGear->weaponData[1].conditionKind = pWeapon->conditionKind;
        pGear->weaponAnimIndexBase[1] = pWeapon->weaponAnimIndexBase[1];

        pWeapon = pDressingRoom->pGearWeapons;
        pWeapon += pGear->extraWeaponIds[3];
        pGear->weaponData[2].attack = pWeapon->attack;
        pGear->weaponData[2].flags = pWeapon->flags;
        pGear->weaponData[2].chance = pWeapon->chance;
        pGear->weaponData[2].conditionKind = pWeapon->conditionKind;
        pGear->weaponAnimIndexBase[2] = pWeapon->weaponAnimIndexBase[2];
    }
}

u8 MenuGetGearWeightClassExcess(u8 gearId) {
    GameGear* pGear;
    u_short weightClass;
    s16 value;

    pGear = &g_GameState.gears[gearId];
    weightClass = pGear->weightFromEquipment / MENU_WEIGHT_POINTS_PER_CLASS;
    value = (weightClass - pGear->baseWeightClass) / 2;
    if (value < 0) {
        value = 0;
    }
    return value;
}

// One 0x28-byte action record of pDressingRoom->pGearBlocks[], as far as this unit
// reaches (misc9 walks the same records; battle has them as BattleRow).
typedef struct {
    /* 0x00 */ u16 flags;
    /* 0x02 */ u8 unk2[0xF];
    /* 0x11 */ u8 hpPerEther;
    /* 0x12 */ u8 unk12;
    /* 0x13 */ u8 mpCost;
    /* 0x14 */ u8 unk14[0x10];
    /* 0x24 */ u16 fuelCost;
    /* 0x26 */ u8 unk26[0x2];
} MenuEquipmentSlotRecord; // Size: 0x28

// Sets record 37's fuel cost to 1/45 of the gear's maxHp, rounded down to a multiple of ten.
void MenuSetGearRepairFuelCost(MenuDressingRoom* pDressingRoom, u8 gearId) {
    MenuEquipmentSlotRecord* pRecord;

    pRecord = (MenuEquipmentSlotRecord*)pDressingRoom->pGearBlocks[gearId];
    pRecord += 37;
    pRecord->fuelCost = g_GameState.gears[gearId].maxHp / 10 * 2 / 9;
    pRecord->fuelCost = pRecord->fuelCost / 10 * 10;
}

// Quantity MenuFillInventoryTables gives every filled slot.
#define MENU_INVENTORY_FILL_QUANTITY 10

// Extent of the texture window MenuInitializeWindowGraphics gives the window's
// draw modes: one whole 256x256 VRAM page, in VRAM words.
#define MENU_TEXTURE_WINDOW_SIZE 256

void MenuSaveSlotWriteGameState(MenuSaveSlot* pSlot) {
    GameCharacter* pSaveCharacter;
    GameGear* pGear;
    MenuSaveGear* pSaveGear;
    u8 i;
    u32 size;

    for (i = 0; i < MAX_GAME_CHARACTERS; i++) {
        pSaveCharacter = &pSlot->characters[i];
        *pSaveCharacter = g_GameState.characters[i];
    }
    for (i = 0; i < MAX_GAME_GEARS; i++) {
        pSaveGear = &pSlot->gears[i];
        pGear = &g_GameState.gears[i];
        *(MenuSaveBlob0x20*)pSaveGear = *(MenuSaveBlob0x20*)pGear;
        *(MenuSaveBlob0x08*)&pSaveGear->weaponData[2] = *(MenuSaveBlob0x08*)&pGear->weaponData[2];
        pSaveGear->weaponFileWord = *(u32*)&pGear->weaponFileIndex;
        pSaveGear->fuel = pGear->fuel;
        pSaveGear->hp = pGear->hp;
        pSaveGear->defensePenaltyPercent = pGear->defensePenaltyPercent;
        pSaveGear->attackPower = pGear->attackPower;
        pSaveGear->baseWeightClass = pGear->baseWeightClass;
    }
    pSlot->characterNames = *(MenuSaveCharacterNames*)g_GameState.strings;
    pSlot->gearNames =
        *(MenuSaveGearNames*)&g_GameState.strings[MAX_GAME_CHARACTERS];
    pSlot->unk1648 = *(MenuSaveBlob0x78*)g_GameState.unk1648;
    *(MenuSaveBlob0x160*)pSlot->skillRows = *(MenuSaveBlob0x160*)g_GameState.skillRows;
    pSlot->worldMapBlock = *(MenuSaveBlob0x100*)&g_GameState.worldMapPosX;
    size = sizeof(pSlot->partyInventoryBlock);
    memcpy(pSlot->partyInventoryBlock, g_GameState.unk1920, size);
}

void MenuApplyGearFrame(MenuDressingRoom*, u8);
void MenuApplyGearArmor(MenuDressingRoom*, u8);
void MenuApplyGearEngine(MenuDressingRoom*, u8);
void MenuApplyGearAccessories(MenuDressingRoom*, u8);

void MenuSaveSlotReadGameState(MenuSaveSlot* pSlot, MenuDressingRoom* pDressingRoom) {
    GameCharacter* pSaveCharacter;
    GameGear* pGear;
    MenuSaveGear* pSaveGear;
    u8 i;
    u32 size;

    for (i = 0; i < MAX_GAME_CHARACTERS; i++) {
        pSaveCharacter = &pSlot->characters[i];
        g_GameState.characters[i] = *pSaveCharacter;
    }
    *(MenuSaveBlob0x160*)g_GameState.skillRows = *(MenuSaveBlob0x160*)pSlot->skillRows;
    for (i = 0; i < MAX_GAME_GEARS; i++) {
        pGear = &g_GameState.gears[i];
        pSaveGear = &pSlot->gears[i];
        *(MenuSaveBlob0x20*)pGear = *(MenuSaveBlob0x20*)pSaveGear;
        *(MenuSaveBlob0x08*)&pGear->weaponData[2] = *(MenuSaveBlob0x08*)&pSaveGear->weaponData[2];
        *(u32*)&pGear->weaponFileIndex = pSaveGear->weaponFileWord;
        MenuApplyGearFrame(pDressingRoom, i);
        MenuApplyGearArmor(pDressingRoom, i);
        MenuApplyGearEngine(pDressingRoom, i);
        MenuApplyGearAccessories(pDressingRoom, i);
        pGear->fuel = pSaveGear->fuel;
        pGear->hp = pSaveGear->hp;
        pGear->defensePenaltyPercent = pSaveGear->defensePenaltyPercent;
        pGear->attackPower = pSaveGear->attackPower;
        pGear->baseWeightClass = pSaveGear->baseWeightClass;
    }
    *(MenuSaveCharacterNames*)g_GameState.strings = pSlot->characterNames;
    *(MenuSaveGearNames*)&g_GameState.strings[MAX_GAME_CHARACTERS] =
        pSlot->gearNames;
    *(MenuSaveBlob0x78*)g_GameState.unk1648 = pSlot->unk1648;
    *(MenuSaveBlob0x100*)&g_GameState.worldMapPosX = pSlot->worldMapBlock;
    size = sizeof(pSlot->partyInventoryBlock);
    memcpy(g_GameState.unk1920, pSlot->partyInventoryBlock, size);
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
    g_GameState.skillRows[0x00].commandMask = 0xFFF8;
    g_GameState.skillRows[0x00].characterEtherMask = 0xFF00;
    g_GameState.skillRows[0x00].gearCommandMask = 0xFFF0;
    g_GameState.skillRows[0x00].gearEtherMask = 0xFE00;
    g_GameState.skillRows[0x00].statusFlags = 0xE000;
    g_GameState.skillRows[0x00].unk17 = 7;
    g_GameState.skillRows[0x01].commandMask = 0xFFE0;
    g_GameState.skillRows[0x01].characterEtherMask = 0xFFF0;
    g_GameState.skillRows[0x01].gearCommandMask = 0xFFF0;
    g_GameState.skillRows[0x01].gearEtherMask = 0xFFF0;
    g_GameState.skillRows[0x01].statusFlags = 0xC000;
    g_GameState.skillRows[0x01].unk17 = 7;
    g_GameState.skillRows[0x02].commandMask = 0xFFE0;
    g_GameState.skillRows[0x02].characterEtherMask = 0xFFE0;
    g_GameState.skillRows[0x02].gearCommandMask = 0xFFF0;
    g_GameState.skillRows[0x02].gearEtherMask = 0xFF00;
    g_GameState.skillRows[0x02].statusFlags = 0x8000;
    g_GameState.skillRows[0x02].unk17 = 7;
    g_GameState.skillRows[0x03].commandMask = 0xFFE0;
    g_GameState.skillRows[0x03].characterEtherMask = 0xFFC0;
    g_GameState.skillRows[0x03].gearCommandMask = 0xFFF0;
    g_GameState.skillRows[0x03].gearEtherMask = 0xFF00;
    g_GameState.skillRows[0x03].statusFlags = 0xF000;
    g_GameState.skillRows[0x03].unk17 = 7;
    g_GameState.skillRows[0x04].commandMask = 0xFFC0;
    g_GameState.skillRows[0x04].characterEtherMask = 0xFFC0;
    g_GameState.skillRows[0x04].gearCommandMask = 0xFFF0;
    g_GameState.skillRows[0x04].gearEtherMask = 0xFFC0;
    g_GameState.skillRows[0x04].statusFlags = 0xE000;
    g_GameState.skillRows[0x04].unk17 = 7;
    g_GameState.skillRows[0x05].commandMask = 0xFFC0;
    g_GameState.skillRows[0x05].characterEtherMask = 0xF000;
    g_GameState.skillRows[0x05].gearCommandMask = 0xFFF0;
    g_GameState.skillRows[0x05].gearEtherMask = 0xF000;
    g_GameState.skillRows[0x05].statusFlags = 0x8000;
    g_GameState.skillRows[0x05].unk17 = 7;
    g_GameState.skillRows[0x06].commandMask = 0xFFC0;
    g_GameState.skillRows[0x06].characterEtherMask = 0xFF00;
    g_GameState.skillRows[0x06].gearCommandMask = 0xFFF0;
    g_GameState.skillRows[0x06].gearEtherMask = 0xFF00;
    g_GameState.skillRows[0x06].statusFlags = 0x8000;
    g_GameState.skillRows[0x06].unk17 = 7;
    g_GameState.skillRows[0x07].commandMask = 0x0000;
    g_GameState.skillRows[0x07].characterEtherMask = 0xFF00;
    g_GameState.skillRows[0x07].gearCommandMask = 0x0000;
    g_GameState.skillRows[0x07].gearEtherMask = 0xFF00;
    g_GameState.skillRows[0x07].statusFlags = 0x0000;
    g_GameState.skillRows[0x07].unk17 = 7;
    g_GameState.skillRows[0x08].commandMask = 0x0000;
    g_GameState.skillRows[0x08].characterEtherMask = 0xF800;
    g_GameState.skillRows[0x08].gearCommandMask = 0xFFF0;
    g_GameState.skillRows[0x08].gearEtherMask = 0x0000;
    g_GameState.skillRows[0x08].statusFlags = 0xE000;
    g_GameState.skillRows[0x08].unk17 = 7;
    g_GameState.skillRows[0x09].commandMask = 0xFFE0;
    g_GameState.skillRows[0x09].characterEtherMask = 0xFFE0;
    g_GameState.skillRows[0x09].gearCommandMask = 0xFFF0;
    g_GameState.skillRows[0x09].gearEtherMask = 0xFFE0;
    g_GameState.skillRows[0x09].statusFlags = 0x8000;
    g_GameState.skillRows[0x09].unk17 = 7;
    g_GameState.skillRows[0x0A].commandMask = 0xFFC0;
    g_GameState.skillRows[0x0A].characterEtherMask = 0xFF00;
    g_GameState.skillRows[0x0A].gearCommandMask = 0xFFF0;
    g_GameState.skillRows[0x0A].gearEtherMask = 0xFF00;
    g_GameState.skillRows[0x0A].statusFlags = 0x8000;
    g_GameState.skillRows[0x0A].unk17 = 7;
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

// Byte sizes of the two menu scratch buffers this unit allocates: one prim block
// per character cell (g_Menu->pCellPrimBlocks) and g_Menu->pPrimBuffer.
#define MENU_CELL_PRIM_BLOCK_SIZE 344
#define MENU_PRIM_BUFFER_SIZE 11712

// Pixel size of one character cell: the quad extent and the vertex offsets
// MenuInitializeCellLinePrims writes.
#define MENU_CELL_SIZE 16

// VRAM rect of the glyph texture MenuClearGlyphTexture clears: 64x32 VRAM words,
// the 0x1000-byte 4bpp bitmap the glyphs are rasterised into.
#define MENU_GLYPH_TEXTURE_X 0x140
#define MENU_GLYPH_TEXTURE_Y 0xE0
#define MENU_GLYPH_TEXTURE_WIDTH 64
#define MENU_GLYPH_TEXTURE_HEIGHT 32

// One glyph's bitmap, the shape MenuCompressGlyphRows walks: 16 rows of 16
// one-byte pixels, each row compressed in place into its first 12 bytes.
#define MENU_GLYPH_ROW_COUNT 16
#define MENU_GLYPH_ROW_BYTES 16

// Length of a row after MenuCompressGlyphRows, and the most glyphs one chunk's
// glyph-code table holds.
#define MENU_GLYPH_COMPRESSED_ROW_BYTES 12
#define MENU_GLYPH_MAX_COUNT 64

// Bytes in the 4bpp glyph texture that is rasterised a glyph at a time and
// uploaded to the rect above.
#define MENU_GLYPH_TEXTURE_SIZE 0x1000

// Cells one row of the menu glyph atlas holds, the length of g_MenuGlyphColumnXs.
#define MENU_GLYPH_ATLAS_COLUMN_COUNT 21

// Glyphs one row of the glyph texture MenuBuildGlyphTexture renders into holds: a
// glyph's column in it is its index modulo this, its row the quotient.
#define MENU_GLYPH_TEXTURE_COLUMN_COUNT 16

// Shift-JIS code range MenuGetGlyphKromAddress sorts a glyph's first byte by: below
// the single-byte minimum there is no glyph, and the two-byte lead bytes start at
// the double-byte minimum.
#define MENU_GLYPH_SJIS_SINGLE_BYTE_MIN 0x20
#define MENU_GLYPH_SJIS_DOUBLE_BYTE_MIN 0x80

// Cell position in the menu glyph atlas: 21 cells per row, the row's y in
// g_MenuGlyphRowYs.
typedef struct {
    /* 0x0 */ u16 coord;
    /* 0x2 */ u16 pad2;
} MenuGlyphCellPos; // Size: 0x4

void MenuInitializePolyFt4(POLY_FT4* pPoly);
void MenuSetQuadVertices(SVECTOR* pVertices, u16 x, u16 y, u16 width, u16 height);

void MenuInitializeCellQuadPrims(s32 index) {
    MenuCellPrimBlock* pBlock;
    u16* pX;
    u16* pY;
    RECT rect;
    s32 i = 0;

    pBlock = g_Menu->pCellPrimBlocks[index];
    pX = (u16*)&g_MenuCellPrimXs[index];
    pY = (u16*)&g_MenuCellPrimYs[index];
    for (; i < MENU_RENDER_CONTEXT_COUNT; i++) {
        MenuInitializePolyFt4(&pBlock->quads[i]);
        setXY4(&pBlock->quads[i], pX[0], pY[0], pX[0] + MENU_CELL_SIZE, pY[0],
                   pX[0], pY[0] + MENU_CELL_SIZE, pX[0] + MENU_CELL_SIZE, pY[0] + MENU_CELL_SIZE);
        pBlock->quads[i].tpage = GetTPage(0, 0, 0x140, 0x80);
        SetPolyF4(&pBlock->shades[i]);
        setRGB0(&pBlock->shades[i], 0x80, 0x80, 0x80);
        SetSemiTrans(&pBlock->shades[i], 1);
        setXY4(&pBlock->shades[i], pX[0], pY[0], pX[0] + MENU_CELL_SIZE, pY[0],
                   pX[0], pY[0] + MENU_CELL_SIZE, pX[0] + MENU_CELL_SIZE, pY[0] + MENU_CELL_SIZE);
        MenuSetQuadVertices(pBlock->quadVerts, pX[0], pY[0], MENU_CELL_SIZE, MENU_CELL_SIZE);
    }
    rect.y = 0;
    rect.x = 0;
    rect.h = 0x100;
    rect.w = 0x100;
    SetDrawMode(&pBlock->drawModes[0], 0, 0, GetTPage(0, 2, 0x140, 0x80), &rect);
    SetDrawMode(&pBlock->drawModes[1], 0, 0, GetTPage(0, 2, 0x140, 0x80), &rect);
}

void MenuInitializeCellLinePrims(s32 index) {
    MenuCellPrimBlock* pBlock;
    u16* pX;
    u16* pY;
    s32 i;

    pBlock = g_Menu->pCellPrimBlocks[index];
    pX = (u16*)&g_MenuCellPrimXs[index];
    pY = (u16*)&g_MenuCellPrimYs[index];
    for (i = 0; i < MENU_RENDER_CONTEXT_COUNT; i++) {
        SetLineF3(&pBlock->lines[0][i]);
        setRGB0(&pBlock->lines[0][i], 0, 0xFF, 0);
        setXY3(&pBlock->lines[0][i], pX[0], pY[0], pX[0] + MENU_CELL_SIZE, pY[0], pX[0] + MENU_CELL_SIZE, pY[0] + MENU_CELL_SIZE);
        MenuSetQuadVertices(pBlock->lineVerts[0], pX[0], pY[0], MENU_CELL_SIZE, MENU_CELL_SIZE);
        SetLineF3(&pBlock->lines[1][i]);
        setRGB0(&pBlock->lines[1][i], 0, 0xFF, 0);
        setXY3(&pBlock->lines[1][i], pX[0], pY[0], pX[0], pY[0] + MENU_CELL_SIZE, pX[0] + MENU_CELL_SIZE, pY[0] + MENU_CELL_SIZE);
        MenuSetQuadVertices(pBlock->lineVerts[1], pX[0], pY[0], MENU_CELL_SIZE, MENU_CELL_SIZE);
    }
}
void MenuCreateCellPrimBlocks(void) {
    void* pMem;
    int i;

    for (i = 0; i < (s32)ARRAY_COUNT(g_Menu->pCellPrimBlocks); i++) {
        pMem = HeapAlloc(MENU_CELL_PRIM_BLOCK_SIZE, 0);
        g_Menu->pCellPrimBlocks[i] = pMem;
        bzero(pMem, MENU_CELL_PRIM_BLOCK_SIZE);
        MenuInitializeCellQuadPrims(i);
        MenuInitializeCellLinePrims(i);
    }
}
extern u8 g_MenuGlyphIsDoubleByte;

void MenuFreeCellPrimBlocks(void) {
    int i;

    for (i = 0; i < (s32)ARRAY_COUNT(g_Menu->pCellPrimBlocks); i++) {
        HeapFree(g_Menu->pCellPrimBlocks[i]);
    }
}
extern MenuGlyphCellPos g_MenuGlyphColumnXs[0x15];
extern MenuGlyphCellPos g_MenuGlyphRowYs[2];

void MenuInitializeGlyphQuadPrims(void) {
    MenuGlyphCellPos* pCellX;
    MenuGlyphCellPos* pCellY;
    s32 row;
    s32 col;
    s32 i;
    s32 j;

    for (i = 0, pCellX = g_MenuGlyphColumnXs, pCellY = g_MenuGlyphRowYs; i < (s32)ARRAY_COUNT(g_Menu->pCellPrimBlocks); i++) {
        for (j = 0; j < MENU_RENDER_CONTEXT_COUNT; j++) {
            MenuInitializePolyFt4(&g_Menu->pPrimBuffer->glyphQuads[i * 2 + j]);
            row = i / MENU_GLYPH_ATLAS_COLUMN_COUNT;
            col = i % MENU_GLYPH_ATLAS_COLUMN_COUNT;
            setXY4(&g_Menu->pPrimBuffer->glyphQuads[i * 2 + j],
                   pCellX[col].coord + row * 8, pCellY[row].coord,
                   pCellX[col].coord + row * 8 + 0xC, pCellY[row].coord,
                   pCellX[col].coord + row * 8, pCellY[row].coord + 0x10,
                   pCellX[col].coord + row * 8 + 0xC, pCellY[row].coord + 0x10);
            setUV4(&g_Menu->pPrimBuffer->glyphQuads[i * 2 + j],
                   (i % MENU_GLYPH_TEXTURE_COLUMN_COUNT) * 0x10, (i / MENU_GLYPH_TEXTURE_COLUMN_COUNT) * 0x10 - 0x20,
                   (i % MENU_GLYPH_TEXTURE_COLUMN_COUNT) * 0x10 + 0xC, (i / MENU_GLYPH_TEXTURE_COLUMN_COUNT) * 0x10 - 0x20,
                   (i % MENU_GLYPH_TEXTURE_COLUMN_COUNT) * 0x10, (i / MENU_GLYPH_TEXTURE_COLUMN_COUNT) * 0x10 - 0x11,
                   (i % MENU_GLYPH_TEXTURE_COLUMN_COUNT) * 0x10 + 0xC, (i / MENU_GLYPH_TEXTURE_COLUMN_COUNT) * 0x10 - 0x11);
            g_Menu->pPrimBuffer->glyphQuads[i * 2 + j].tpage = GetTPage(0, 0, 0x140, 0x80);
            g_Menu->pPrimBuffer->glyphQuads[i * 2 + j].clut = GetClut(0, 0x1C0);
        }
    }
}

void MenuInitializeSlotHighlightPrims(void) {
    u16* pX;
    s32 i;

    for (i = 0, pX = g_MenuSlotHighlightX; i < MENU_RENDER_CONTEXT_COUNT; i++) {
        MenuInitializePolyFt4(&g_Menu->pPrimBuffer->slotHighlightQuads[i]);
        setXY4(&g_Menu->pPrimBuffer->slotHighlightQuads[i],
               pX[0], g_MenuSlotHighlightY[0], pX[0] + 0x20, g_MenuSlotHighlightY[0],
               pX[0], g_MenuSlotHighlightY[0] + 0x20, pX[0] + 0x20, g_MenuSlotHighlightY[0] + 0x20);
        g_Menu->pPrimBuffer->slotHighlightQuads[i].tpage = GetTPage(0, 0, 0x140, 0x80);
        SetPolyG4(&g_Menu->pPrimBuffer->slotHighlightShades[i]);
        setRGB0(&g_Menu->pPrimBuffer->slotHighlightShades[i], 0x80, 0, 0x80);
        setRGB1(&g_Menu->pPrimBuffer->slotHighlightShades[i], 0, 0, 0x80);
        setRGB2(&g_Menu->pPrimBuffer->slotHighlightShades[i], 0x10, 0, 0x10);
        setRGB3(&g_Menu->pPrimBuffer->slotHighlightShades[i], 0, 0, 0x10);
        setXY4(&g_Menu->pPrimBuffer->slotHighlightShades[i],
               0, 0x4A, 0x140, 0x4A,
               0, 0x8A, 0x140, 0x8A);
    }
}

extern s32 g_MenuSlotResourceXs[];
extern s32 g_MenuSlotResourceYs[];
extern s32 g_MenuSlotResourceIds[];
extern u16 g_SystemPalette1;
void MenuSetPolyFT4Rect(POLY_FT4* pPoly, u_short x, u_short y, u_char u, u_char v, s32 width, s32 height);

// Lays out the three party slots' label glyphs, highlight quad and name texture.
// The (u16)Xs[0] / Ys[0] reads (word arrays, truncated at the call) keep the
// vertex arguments evaluated after the quad address, as retail does.
#define SLOT (g_Menu->pPrimBuffer->slots[j])
void MenuBuildSlotLabelPrims(void) {
    s32 i;
    s32 j;
    s32 textureX;
    u8 count;
    for (j = 0; j < 3; j++) {
        SLOT.labelGlyphCount = 0;
        for (i = 0; i < 9; i++) {
            if (g_MenuSlotResourceIds[i] != 0xFFFF) {
                count = SLOT.labelGlyphCount;
                SLOT.labelGlyphCount +=
                    MenuResourceBuildScaledPolys(g_Menu->resources, g_MenuSlotResourceIds[i],
                                  &SLOT.labelGlyphs[count][0],
                                  g_Menu->renderContext, j * 0x50 + g_MenuSlotResourceXs[i],
                                  g_MenuSlotResourceYs[i], 0x1000);
            }
        }
        SLOT.labelRenderContext = (u_char)g_Menu->renderContext;
        MenuInitializePolyFt4(&SLOT.highlight[g_Menu->renderContext]);
        SLOT.highlight[g_Menu->renderContext].tpage = GetTPage(0, 0, 0x180, 0);
        SLOT.highlight[g_Menu->renderContext].clut = g_SystemPalette1;
        textureX = g_MenuSlotNameTextureX[j];
        MenuSetPolyFT4Rect(&SLOT.highlight[g_Menu->renderContext],
                               (u16)g_MenuSlotResourceXs[0] + j * 0x50,
                               (u16)g_MenuSlotResourceYs[0] + 7, (textureX << 2) & 0xFC,
                               g_MenuSlotNameTextureY[j], 0x48, 0xD);
        SLOT.highlightRenderContext = (u_char)g_Menu->renderContext;
    }
}
#undef SLOT

void MenuAllocatePrimBuffer(void) {
    void* pMem;
    u32 unk[2]; // unused: the original frame has 8 bytes of locals we cannot express

    pMem = HeapAlloc(MENU_PRIM_BUFFER_SIZE, 0);
    g_Menu->pPrimBuffer = pMem;
    bzero(pMem, MENU_PRIM_BUFFER_SIZE);
    MenuInitializeGlyphQuadPrims();
    MenuInitializeSlotHighlightPrims();
}

void MenuFreePrimBuffer(void) {
    HeapFree(g_Menu->pPrimBuffer);
    g_Menu->pManager->savePreviewBuilt = FALSE;
}
void MenuClearGlyphTexture(void) {
    RECT rect;

    rect.x = MENU_GLYPH_TEXTURE_X;
    rect.y = MENU_GLYPH_TEXTURE_Y;
    rect.w = MENU_GLYPH_TEXTURE_WIDTH;
    rect.h = MENU_GLYPH_TEXTURE_HEIGHT;
    ClearImage(&rect, 0, 0, 0);
    g_Menu->pManager->savePreviewBuilt = FALSE;
}
void MenuCompressGlyphRows(u8* p) {
    int i;

    for (i = 0; i < MENU_GLYPH_ROW_COUNT; i++) {
        p[i * MENU_GLYPH_ROW_BYTES + 0x0] = p[i * MENU_GLYPH_ROW_BYTES + 0x0];
        p[i * MENU_GLYPH_ROW_BYTES + 0x1] = p[i * MENU_GLYPH_ROW_BYTES + 0x1] | p[i * MENU_GLYPH_ROW_BYTES + 0x2];
        p[i * MENU_GLYPH_ROW_BYTES + 0x2] = p[i * MENU_GLYPH_ROW_BYTES + 0x3];
        p[i * MENU_GLYPH_ROW_BYTES + 0x3] = p[i * MENU_GLYPH_ROW_BYTES + 0x4];
        p[i * MENU_GLYPH_ROW_BYTES + 0x4] = p[i * MENU_GLYPH_ROW_BYTES + 0x5] | p[i * MENU_GLYPH_ROW_BYTES + 0x6];
        p[i * MENU_GLYPH_ROW_BYTES + 0x5] = p[i * MENU_GLYPH_ROW_BYTES + 0x7];
        p[i * MENU_GLYPH_ROW_BYTES + 0x6] = p[i * MENU_GLYPH_ROW_BYTES + 0x8];
        p[i * MENU_GLYPH_ROW_BYTES + 0x7] = p[i * MENU_GLYPH_ROW_BYTES + 0x9] | p[i * MENU_GLYPH_ROW_BYTES + 0xA];
        p[i * MENU_GLYPH_ROW_BYTES + 0x8] = p[i * MENU_GLYPH_ROW_BYTES + 0xB];
        p[i * MENU_GLYPH_ROW_BYTES + 0x9] = p[i * MENU_GLYPH_ROW_BYTES + 0xC];
        p[i * MENU_GLYPH_ROW_BYTES + 0xA] = p[i * MENU_GLYPH_ROW_BYTES + 0xD] | p[i * MENU_GLYPH_ROW_BYTES + 0xE];
        p[i * MENU_GLYPH_ROW_BYTES + 0xB] = p[i * MENU_GLYPH_ROW_BYTES + 0xF];
    }
}
s32 MenuGetGlyphKromAddress(u8* p) {
    u8 hi;
    u8 lo;

    hi = p[0];
    lo = p[1];
    g_MenuGlyphIsDoubleByte = TRUE;
    if (hi < MENU_GLYPH_SJIS_DOUBLE_BYTE_MIN) {
        if (hi >= MENU_GLYPH_SJIS_SINGLE_BYTE_MIN) {
            lo = *(u8*)&g_MenuGlyphSjisTable[hi - MENU_GLYPH_SJIS_SINGLE_BYTE_MIN];
            hi = g_MenuGlyphSjisTable[hi - MENU_GLYPH_SJIS_SINGLE_BYTE_MIN] >> 8;
            g_MenuGlyphIsDoubleByte = FALSE;
        } else {
            hi = 0x81;
            lo = 0x40;
            g_MenuGlyphIsDoubleByte = FALSE;
        }
    }
    return Krom2RawAdd((hi << 8) | lo);
}
void MenuBuildGlyphTexture(s32 index) {
    u8* pGlyphBits;
    u8* pBits;
    u16* pTexture;
    u8* pSrc;
    u16* pGlyph;
    s32 kromAddress;
    RECT rect;
    s32 i;
    s32 count;
    s32 row;
    s32 col;

    pBits = HeapAlloc(MENU_GLYPH_ROW_COUNT * MENU_GLYPH_ROW_BYTES, 1);
    pTexture = HeapAlloc(MENU_GLYPH_TEXTURE_SIZE, 1);
    bzero(pTexture, MENU_GLYPH_TEXTURE_SIZE);
    count = 0;
    pSrc = g_Menu->pCardData->chunks[index].title;
    for (i = 0; i < 0x20; i++) {
        if (*pSrc == 0) {
            break;
        }
        pGlyphBits = pBits;
        kromAddress = MenuGetGlyphKromAddress(pSrc);
        if (kromAddress != -1) {
            pGlyph = (u16*)kromAddress;
            for (row = 0; row < MENU_GLYPH_ROW_COUNT; row++) {
                for (col = 7; col >= 0; col--) {
                    *pGlyphBits++ = (*pGlyph >> col) & 1;
                }
                for (col = 0xF; col >= 8; col--) {
                    *pGlyphBits++ = (*pGlyph >> col) & 1;
                }
                pGlyph++;
            }
            MenuCompressGlyphRows(pBits);
            for (row = 0; row < MENU_GLYPH_ROW_COUNT; row++) {
                for (col = 0; col < MENU_GLYPH_COMPRESSED_ROW_BYTES; col++) {
                    pTexture[row * 0x40 + col / 4 + (i % MENU_GLYPH_TEXTURE_COLUMN_COUNT) * 4 +
                             (i / MENU_GLYPH_TEXTURE_COLUMN_COUNT) * 0x400] |=
                        pBits[row * MENU_GLYPH_ROW_BYTES + col] << ((col % 4) * 4);
                }
            }
        }
        pSrc++;
        count++;
        if (g_MenuGlyphIsDoubleByte != 0) {
            pSrc++;
            count++;
        }
        if (count >= MENU_GLYPH_MAX_COUNT) {
            break;
        }
    }
    rect.x = MENU_GLYPH_TEXTURE_X;
    rect.y = MENU_GLYPH_TEXTURE_Y;
    rect.w = MENU_GLYPH_TEXTURE_WIDTH;
    rect.h = MENU_GLYPH_TEXTURE_HEIGHT;
    LoadImage(&rect, (u_long*)pTexture);
    DrawSync(0);
    HeapFree(pBits);
    HeapFree(pTexture);
}
s32 MenuResourceBuildScaledPolys(MenuResourceDirectory* pDir, u32 index, POLY_FT4* pPrims, s32 context, s32 x, s32 y, s32 scale);
void MenuSetPlayTimeDigits(u32 value);

extern s32 g_MenuPlayTimeQuadXs[];

void MenuBuildPlayTimePrims(MenuSaveSlot* pSave) {
    s32 i;

    MenuResourceBuildScaledPolys(g_Menu->resources, 0xEE, g_Menu->pPrimBuffer->playTimeGlyphs[0],
                  g_Menu->renderContext, g_MenuPlayTimeQuadXs[0], 0x7A, 0x1000);
    MenuResourceBuildScaledPolys(g_Menu->resources, 0xEE, g_Menu->pPrimBuffer->playTimeGlyphs[2],
                  g_Menu->renderContext, g_MenuPlayTimeQuadXs[1], 0x7A, 0x1000);
    MenuSetPlayTimeDigits(pSave->playTimeVBlanks);
    for (i = 0; i < (s32)ARRAY_COUNT(g_Menu->playTimeDigitIds); i++) {
        MenuResourceBuildScaledPolys(g_Menu->resources, g_Menu->playTimeDigitIds[i], g_Menu->pPrimBuffer->playTimeGlyphs[i + 4],
                      g_Menu->renderContext, g_MenuPlayTimeQuadXs[i + 2], 0x7A, 0x1000);
    }
    MenuResourceBuildScaledPolys(g_Menu->resources, 0x17, g_Menu->pPrimBuffer->saveNumberPrims[0], g_Menu->renderContext, 0x8,
                  0x66, 0x1000);
    MenuResourceBuildScaledPolys(g_Menu->resources, 0x32, g_Menu->pPrimBuffer->saveNumberPrims[1], g_Menu->renderContext, 0x10,
                  0x66, 0x1000);
    MenuResourceBuildScaledPolys(g_Menu->resources, (pSave->index + 1) / 10, g_Menu->pPrimBuffer->saveNumberPrims[2],
                  g_Menu->renderContext, 0x10, 0x6E, 0x1000);
    MenuResourceBuildScaledPolys(g_Menu->resources, (pSave->index + 1) % 10, g_Menu->pPrimBuffer->saveNumberPrims[3],
                  g_Menu->renderContext, 0x18, 0x6E, 0x1000);
}

extern u32 g_MenuSlotSpriteX[];
extern u32 g_MenuSlotSpriteY[];

void MenuDrawSlotSprite(u8 slot, MenuSaveSlot* pSave) {
    MenuResourceBuildScaledPolys(g_Menu->resources, pSave->characterIds[slot] + MENU_TEX_CHARACTER_PORTRAITS_SMALL,
                  g_Menu->pPrimBuffer->slots[slot].portrait, g_Menu->renderContext,
                  g_MenuSlotSpriteX[slot], g_MenuSlotSpriteY[slot], 0x1000);
}

// Digits MenuDrawSlotResourceSprites draws of each of the two slot stats it
// formats: MenuParseNumberToDigits leaves the value in the tail of
// g_Menu->digits, any leading digit marked MENU_DIGIT_NONE.
#define MENU_SLOT_STAT_DIGIT_COUNT 3
// Where those digits start in g_Menu->digits.
#define MENU_SLOT_STAT_DIGIT_START (MENU_MAX_DIGITS - MENU_SLOT_STAT_DIGIT_COUNT)
void MenuParseNumberToDigits(u32 number);

extern u32 g_MenuSlotDigitX;
extern u32 g_MenuSlotDigitY;

#define SLOT_PRIMS (g_Menu->pPrimBuffer->slots[slot])

// Draws a party slot's level; the second stat (unk19) is parsed but none of its digits are drawn.
void MenuDrawSlotResourceSprites(u8 slot, MenuSaveSlot* pSave) {
    s32 i;

    MenuParseNumberToDigits(pSave->level[slot]);
    SLOT_PRIMS.statCount0 = 0;
    for (i = 0; i < MENU_SLOT_STAT_DIGIT_COUNT; i++) {
        if (g_Menu->digits[MENU_SLOT_STAT_DIGIT_START + i] != MENU_DIGIT_NONE) {
            SLOT_PRIMS.statCount0 += MenuResourceBuildScaledPolys(
                g_Menu->resources, g_Menu->digits[MENU_SLOT_STAT_DIGIT_START + i],
                SLOT_PRIMS.statGlyphs0[SLOT_PRIMS.statCount0],
                g_Menu->renderContext, slot * 0x50 + g_MenuSlotDigitX + i * MENU_DIGIT_SPACING,
                g_MenuSlotDigitY, 0x1000);
        }
    }
    MenuParseNumberToDigits(pSave->unk19[slot]);
    SLOT_PRIMS.statCount1 = 0;
}
