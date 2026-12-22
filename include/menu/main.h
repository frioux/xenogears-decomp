#ifndef MENU_MAIN_H
#define MENU_MAIN_H

// Functions and data of the menu overlay shared across src/menu/main.

#include "common.h"
#include "system/menu.h"
#include "menu/prim_buffer.h"
#include "menu/save_slot.h"

extern u16 g_MenuAbilityListWindowWidth[][2];
extern u16 g_MenuAbilityTotalWindowX[][2];
extern u16 g_MenuAbilityTotalWindowWidth[][2];
extern u32 g_MenuGearChoiceRowXOffsets[];
extern u8 g_MenuCommandHeadingStringIds[];
extern u8 g_MenuGearChoiceStringIdSets[];
extern u16 g_MenuGlyphSjisTable[]; // Shift-JIS code of each single-byte character from 0x20 up
extern u8 g_MenuCardTempFileName[];
extern char g_MenuPcDisc1ArchiveTablePath[];
extern s32 g_MenuCellPrimXs[];
extern s32 g_MenuCellPrimYs[];
// VRAM position of each name image, x from 0x180: the party's three character names and three
// gear names (g_MenuGearNameTextureX/Y are entries 3 on), and the three names of a save slot's party.
extern s32 g_MenuNameTextureX[];
extern s32 g_MenuNameTextureY[];
extern s32 g_MenuGearNameTextureX[];
extern s32 g_MenuGearNameTextureY[];
extern s32 g_MenuSlotNameTextureX[];
extern s32 g_MenuSlotNameTextureY[];
extern char g_MenuPcDisc1ArchiveHeaderPath[];
extern char g_MenuPcDisc1ArchiveDebugTablePath[];
extern char g_MenuPcDisc2ArchiveTablePath[];
extern char g_MenuPcDisc2ArchiveHeaderPath[];
extern char g_MenuPcDisc2ArchiveDebugTablePath[];
extern u8 g_MenuSaveOnce;
extern u16 g_MenuSlotHighlightX[];
extern u16 g_MenuSlotHighlightY[];
extern u32 g_MenuPointerCursorX[];
extern u32 g_MenuPointerCursorY[];
extern s32 g_MenuGearWindowMpX;
extern s32 g_MenuGearWindowMpY;
extern s32 g_MenuGearWindowMaxMpX;
extern s32 g_MenuGearWindowMaxMpY;
extern s32 g_MenuGearWindowWeightX;
extern s32 g_MenuGearWindowWeightY;
extern u16 g_MenuGearWindowNameX;
extern u16 g_MenuGearWindowNameY;
extern s32 g_MenuStatBarX; // X offset of the stat bar value quads
extern s32 g_MenuStatBarY; // Y offset of the stat bar value quad rows
extern s32 g_MenuStatDigitsX; // X offset of the stat bar value digits
extern s32 g_MenuStatDigitsY; // Y offset of the stat bar value digits
extern u16 g_MenuEquipmentRowY[][2]; // Y offset of each equipment row of the equipment panel
extern u16 g_MenuSubMenuChoiceLabelX[];
extern u16 g_MenuSubMenuChoiceLabelY[];
extern s16 g_MenuSubMenuChoiceLabelXOffsets[][2];
extern s32 g_MenuSlotHpDigitX;
extern s32 g_MenuSlotHpDigitY;
extern s32 g_MenuSlotMaxHpDigitX;
extern s32 g_MenuSlotMaxHpDigitY;
extern s32 g_MenuSlotMpDigitX;
extern s32 g_MenuSlotMpDigitY;
extern s32 g_MenuSlotMaxMpDigitX;
extern s32 g_MenuSlotMaxMpDigitY;
extern s32 g_MenuPanelNameX[];
extern u_char g_MenuSubMenuChoiceLabelStringIds[]; // String IDs of the menu strings
extern u16 g_MenuSaveChoiceStringIds[]; // String IDs of the menu strings
extern u16 g_MenuLoadChoiceStringIds[]; // String IDs of the menu strings
extern u8 g_MenuCardEventsOpen;
// The glyph-upload scratch block at 0x801EA8C0, whose base byte misc11 names: the
// 0x20-byte CLUT a save chunk's icon is copied into at +0x4, and the two RECTs that
// CLUT and the chunk's texture blocks are uploaded from at +0x24 and +0x2C. Declared
// as incomplete arrays so each address stays a real value cc1 must materialise into a
// register instead of folding the stores through lui $at.
extern u8 g_MenuSlotIconClut[];
extern RECT g_MenuSlotIconRect[];
extern RECT g_MenuSlotIconClutRect[];
// Entries 7 on of g_MenuCursorXPositions/YPositions, read as halfwords; indexing those arrays
// instead grows MenuSetSubMenuChoiceStringVertices' stack frame by 0x30
extern s16 g_MenuSubMenuCursorXPositions[][2];
extern s16 g_MenuSubMenuCursorYPositions[][2];

void MenuInitializeCardState(void);
u_char MenuReadCardSaves(void);
void MenuMoveSlotCursorRight(s32 filter, s32 slot);
void MenuMoveSlotCursorLeft(s32 filter, s32 slot);
void MenuMoveSlotCursorDown(s32 filter, s32 slot);
void MenuMoveSlotCursorUp(s32 filter, s32 slot);
void MenuDecodeGameStateStrings(void);
u_char MenuLoadGameFromCard(void);
u_char MenuSaveGameToCard(u_char saveOnce);
u_char MenuCopyCardSaveFile(void);
void MenuAddGearWindowPrims(void);
void MenuAddStatTablePrims(void);
void MenuAddEquipmentPanelPrims(void);
void MenuAddSubMenuPrims(void);
void MenuAddCardScreenPrims(void);
void MenuAddSavePreviewPrims(void);
void MenuAddTitleStringPrims(void);
void MenuAddItemRowStringPrims(void);
void MenuAddCharacterRowStringPrims(void);
void MenuAddCommandHeadingPrim(void);
void MenuAddModalStringPrims(void);
void MenuAddGearChoicePrims(void);
void MenuAddSoundModePrims(void);
void MenuAddItemPanelPrims(void);
void MenuAddAbilityPanelPrims(void);
void MenuAddEquipListPrims(void);
void MenuAddCommandPanelPrims(void);
void MenuSetGearWindowWeightDigits(u_char index, u_char isGear);
void MenuDrawStatBars(u_char partySlot, s32 x, s32 y, u_char showDelta, u_char statGroup);
void MenuInitializeItemPanel(void);
void MenuFreeItemPanel(void);
void MenuBuildItemRows(s32 topRow);
u_char MenuRunItemUseLoop(s32 topRow, s32 column);
s32 MenuRunItemMenu(void);
void MenuFreeAbilityPanel(u8);
void MenuBuildAbilityList(u_char partySlot, u_char panelKind);
void MenuBuildAbilityDescription(u_char partySlot, s32 column, u_char panelKind);
void MenuRunAbilityUseLoop(u_char partySlot, s32 column, u_char panelKind);
void MenuRunAbilityScreen(u8, u8, u_short);
s32 MenuRunAbilityMenu(u_char partySlot, u_char playOpenAnimation);
void MenuFreeEquipList(void);
void MenuFreeEquipMenu(void);
int MenuBuildEquipCandidateRows(u_char partySlot, s32 topRow, s32 equipSlot, u_char isExtraGroup, u_char isGear);
void MenuRunEquipScreen(u8, u8, u8);
int MenuRunEquipMenu(u8 partySlot, u8 playOpenAnimation);
void MenuInitializeCommandPanel(void);
u8 MenuRunGearScreen(void);
s32 MenuUseItemOnCharacter(MenuDressingRoom* pDressingRoom, u8 characterId, u8 itemId);
void MenuSetGearRepairFuelCost(MenuDressingRoom* pDressingRoom, u8 gearId);
void MenuBuildSlotLabelPrims(void);
void MenuBuildSlotHpDigits(u8 index, MenuSaveSlot* pSave);
void MenuBuildSlotMpDigits(u8 index, MenuSaveSlot* pSave);
void MenuBuildSavePreview(s32 chunkIndex);
void MenuUpdateSavePreview(s32 chunkIndex, u_char drawSlots);
void MenuLoadSlotIcon(s32 index);
s32 MenuLoadDiscArchive(s32 disc);

#endif
