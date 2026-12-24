#ifndef MENU_MAIN_H
#define MENU_MAIN_H

// Functions and data of the menu overlay shared across src/menu/main.

#include "common.h"
#include "system/menu.h"
#include "menu/prim_buffer.h"
#include "menu/save_slot.h"

extern u8 g_MenuSoftResetEnabled;
extern u8 g_GearPilotIds[];
extern s32 g_MenuCardSlotTotals[];
extern s32 g_MenuCardSlotOrder[];
extern u8 g_MenuCardCheckInterval;
extern u8 g_MenuCardSaveListStale;
extern u8 g_MenuCardChangeDetectionEnabled;
extern u8 g_MenuWindowTextBackPressed;
extern u8 g_MenuSaveSlotForceDiscOne;
extern u8 g_MenuCharactersAllocated; // Set once the three MenuCharacter records have been allocated
extern s32 g_MenuMainSelectionResourceIds[];
// String ids of a screen's rows, one byte each
extern u8 g_MenuMainRowStringIds[];
extern u8 g_MenuItemRowStringIds[][MENU_ITEM_ROW_STRING_COUNT]; // per panel
extern u8 g_MenuColumnRowStringIds[];
extern u8 g_MenuRowDigitTextureIds[]; // [13][5] texture ids
// X offset of each row's text from its cursor, as MenuSetRowQuadVertices reads them
extern u32 g_MenuPanelRowXOffsets[];
// Cursor positions of the main menu rows, then from MENU_CURSOR_SUBMENU_FIRST of the submenu choices
#define MENU_CURSOR_SUBMENU_FIRST 7
extern s32 g_MenuCursorXPositions[];
extern s32 g_MenuCursorYPositions[];

extern s32 g_MenuAbilityListWindowWidth[];
extern s32 g_MenuAbilityTotalWindowX[];
extern s32 g_MenuAbilityTotalWindowWidth[];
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
extern s32 g_MenuSlotHighlightX[];
extern s32 g_MenuSlotHighlightY[];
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
extern s32 g_MenuEquipmentRowY[]; // Y offset of each equipment row of the equipment panel
// The memory card directory prefix a slot's filename is appended to: g_MenuCardPathPrefix0
// reads "bu00:", g_MenuCardPathPrefix1 "bu10:".
typedef struct {
    /* 0x0 */ u32 deviceName;
    /* 0x4 */ s16 separator;
} MenuCardPrefix; // Size: 0x6 of data, 0x8 with alignment

extern MenuCardPrefix g_MenuCardPathPrefix0;
extern MenuCardPrefix g_MenuCardPathPrefix1;

extern s32 g_MenuSubMenuChoiceLabelX[];
extern s32 g_MenuSubMenuChoiceLabelY[];
extern s32 g_MenuSubMenuChoiceLabelXOffsets[];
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
extern u8 g_MenuSaveChoiceStringIds[]; // String IDs of the menu strings
extern u8 g_MenuLoadChoiceStringIds[]; // String IDs of the menu strings
extern u8 g_MenuCardEventsOpen;
// The glyph-upload scratch block at 0x801EA8C0, whose base byte misc11 names: the
// 0x20-byte CLUT a save chunk's icon is copied into at +0x4, and the two RECTs that
// CLUT and the chunk's texture blocks are uploaded from at +0x24 and +0x2C. Declared
// as incomplete arrays so each address stays a real value cc1 must materialise into a
// register instead of folding the stores through lui $at.
extern u8 g_MenuSlotIconClut[];
extern RECT g_MenuSlotIconRect[];
extern RECT g_MenuSlotIconClutRect[];

// The main executable's; it takes x, y and scale as u16, but no caller here masks them.
s32 MenuResourceBuildScaledPolys(MenuResourceDirectory* pDir, u32 index, POLY_FT4* pPrims, s32 context, s32 x, s32 y, s32 scale);

// MenuLoadResourceSet's sets; set + MENU_PANEL_FREE_OFFSET frees what the set loaded
#define MENU_RESOURCE_SET_ITEMS 0
#define MENU_RESOURCE_SET_GEAR_PARTS 1
#define MENU_RESOURCE_SET_ABILITY 2
#define MENU_RESOURCE_SET_EQUIPMENT 3
#define MENU_RESOURCE_SET_COMMAND 4
#define MENU_RESOURCE_SET_GEAR_ABILITY 5
#define MENU_RESOURCE_SET_GEAR_ABILITY_2 6
#define MENU_RESOURCE_SET_EQUIP_DESCRIPTIONS 7

// The load-game screen's narrower shade behind the cursor (MENU_CURSOR_SHADE_WIDTH elsewhere)
#define MENU_CURSOR_SHADE_WIDTH_LOAD 0x4C

// Which slots MenuIsSlotUsable and the slot cursor accept
#define MENU_SLOT_FILTER_OCCUPIED 0  // a slot holding a file
#define MENU_SLOT_FILTER_GAME_SAVE 1 // a slot holding a save of this game
#define MENU_SLOT_FILTER_CARD 2      // any slot of a present card
// MenuHandleCardSlotInput's result when a button ended the selection
#define MENU_SLOT_INPUT_CONFIRM 1
#define MENU_SLOT_INPUT_BACK 2
// MenuCardData.cardPollMode, what MenuRunCardSlotOperations does with a card not listed yet
#define MENU_CARD_POLL_OFF 0
#define MENU_CARD_POLL_DETECT 1    // list it, and a file found ends MENU_CARD_OPERATION_NO_CARD
#define MENU_CARD_POLL_ENUMERATE 2 // list it
// MenuCardData.cardErrorCodes, from g_MenuCardEventErrorCodes
#define MENU_CARD_ERROR_NO_CARD (-1)
#define MENU_CARD_ERROR_UNFORMATTED (-2) // the game offers to format the card
// The card submenu's choices (g_Menu->subMenuChoice)
#define MENU_CARD_CHOICE_ERASE 0
#define MENU_CARD_CHOICE_COPY 1
#define MENU_CARD_CHOICE_SAVE_LOAD 2
// The "bu00:"/"bu10:" prefix of a card path with its NUL
#define MENU_CARD_PATH_PREFIX_LENGTH 6
// What a save or load moves per read or write; the file's first one is the card header
#define MENU_CARD_SAVE_BLOCK_SIZE 0x100

// The ability screen's lists: a character's abilities, the gear's (both paid in MP) and the
// gear's that are paid in fuel
#define MENU_ABILITY_LIST_CHARACTER 0
#define MENU_ABILITY_LIST_GEAR 1
#define MENU_ABILITY_LIST_GEAR_FUEL 2
// First record of each list in its character's or gear's ActionRow block
#define MENU_GEAR_ABILITY_FIRST_ACTION 21
#define MENU_CHARACTER_ABILITY_FIRST_ACTION 22
#define MENU_GEAR_FUEL_ABILITY_FIRST_ACTION 37
// The ability panel's sprite records: the columns' value images, a copy of the selected
// column's string and the two description lines
#define MENU_PANEL_COLUMN_COUNT 0xE
#define MENU_PANEL_VALUE_STRING 0xE
#define MENU_PANEL_COLUMN_STRING 0x1C
#define MENU_PANEL_DESCRIPTION_STRING 0x1E
// An item name is three strings: GetStringEntry(pStrings, itemId * 3 + i).
#define MENU_ITEM_NAME_LINE_COUNT 3
// MenuStepPartySlot's direction
#define MENU_STEP_NEXT 0
#define MENU_STEP_PREV 1
// MenuLoadCharacterNameTexture id of a gear's name: its gearId plus this
#define MENU_GEAR_NAME_TEXTURE_OFFSET 0xB
// GameCharacter/GameGear weapon conditionKind: the weapon's flags act as equipment flags
#define MENU_WEAPON_CONDITION_EQUIP_FLAGS 100
// Pixel size of a card save's icon, and the VRAM row the slot icons' CLUTs start at
#define MENU_CARD_ICON_SIZE 16
#define MENU_CARD_ICON_CLUT_Y 0x1C1
// Choices of the card submenu (MENU_CARD_CHOICE_*)
#define MENU_SUBMENU_CHOICE_COUNT 3

// misc1.c
void MenuInitializeCardState(void);
void MenuBuildAvailableCharacters(void);
void MenuResetRenderContext(void);
void MenuResetAnimationCounters(void);
void MenuInitializeMenuStrings(void);
void MenuInitializeWindowBorders(void);
void MenuInitializeCursorPrims(void);
void MenuLoadResourceSet(u8 index);

// misc2.c
void MenuSetupScreen(void);
void MenuRenderFrame(void);
void MenuSetPlayTimeDigits(u32 value);
void MenuParseNumberToDigits(u32 number);
void MenuSetPolyG4Gradient(POLY_G4* pPoly, u_char r, u_char g, u_char b);
void MenuStartWindowTween(s32 startX, s32 startY, s32 endX, s32 endY, u_char stepCount, u_char index);
void MenuUpdateWindowTween(u_char index);
void MenuSetQuadVertices(SVECTOR* pVertices, u16 x, u16 y, u16 width, u16 height);
void MenuPlaySoundEffect(u_char soundEffectId);
u16 MenuAndBitMaskMsbFirst(u16 mask, u8 index);
u16 MenuAndBitMaskLsbFirst(u16 mask, u8 index);
u32 MenuAndBitMaskLsbFirst32(u32 mask, u8 index);
void MenuWaitForDiscChange(u8 index);
void MenuCloseCardEvents(void);
void MenuWaitCardOperationFrames(u8 index);

// misc3.c
void MenuRunCardSlotOperations(void);
u_char MenuReadCardSaves(void);
s32 MenuIsSlotUsable(s32 filter);
s32 MenuFindFirstValidSlot(s32 filter);
void MenuMoveSlotCursorRight(s32 filter, s32 slot);
void MenuMoveSlotCursorLeft(s32 filter, s32 slot);
void MenuMoveSlotCursorDown(s32 filter, s32 slot);
void MenuMoveSlotCursorUp(s32 filter, s32 slot);
s32 MenuHandleCardSlotInput(s32 filter);
void MenuResetSlotSelection(void);
void MenuDecodeGameStateStrings(void);
u_char MenuLoadGameFromCard(void);
u_char MenuSaveGameToCard(u_char saveOnceArg);
u_char MenuCopyCardSaveFile(void);

// misc4.c
s32 MenuUpdateSubMenuChoice(u_char saveOnce);
void MenuBuildCharacterPrims(MenuCharacter* pCharacter, u_char characterId, u_char partySlot, s32 positionsX,
    s32 positionsY, u_char isGear);
void MenuRenderTransformedQuads(s32 count, SVECTOR* pVertices, POLY_FT4* pPolys, s32 renderContext);
void MenuRenderString(int length, POLY_FT4* pPolys, int renderContext);
void MenuAddPointerCursorPrims(void);
void MenuRenderPointerCursors(void);
void MenuAddGoldAndPlayTimePrims(void);
void MenuAddCharacterWindowPrims(void);
void MenuAddGearWindowPrims(void);
void MenuAddStatTablePrims(void);
void MenuAddEquipmentPanelPrims(void);
void MenuAddSelectionMenuPrims(void);
void MenuAddSubMenuPrims(void);
void MenuAddCardScreenPrims(void);
void MenuAddSavePreviewPrims(void);
void MenuRenderQuad(SVECTOR* pVertices, POLY_FT4* pPolys, s32 polyIndex, s32 otIndex);

// misc5.c
void MenuAddTitleStringPrims(void);
void MenuAddItemRowStringPrims(void);
void MenuAddCharacterRowStringPrims(void);
void MenuAddCommandHeadingPrim(void);
void MenuAddModalStringPrims(void);
void MenuAddGearChoicePrims(void);
void MenuAddSoundModePrims(void);
void MenuAddDimEffectPrims(void);
void MenuAddItemPanelPrims(void);
void MenuAddAbilityPanelPrims(void);
void MenuAddEquipListPrims(void);
void MenuAddCommandPanelPrims(void);
void MenuAddScreen0Prims(void);
void MenuAddScreen2Prims(void);
void MenuAddScreen6Prims(void);

// misc6.c
void MenuAddScreenPrims(void);
void MenuUpdateTransitionEffect(void);
void MenuStartOpenAnimation(void);
void MenuStartCloseAnimation(void);
void MenuMovePointerCursor(s32 slot, u8 doInit);
void MenuHidePointerCursor(void);
void MenuSetupPointerCursors(u_char mode);
void MenuHidePointerCursors(void);
void MenuLoadSubMenuChoiceStrings(u_char show);
void MenuClearSubMenuChoiceFlags(void);
void MenuSetSubMenuChoiceStringVertices(void);
void MenuUpdatePlayTimeDigits(void);
void MenuTweenCharacterWindows(u_char isCreate, u_char isSubmenuOpening);
void MenuCreateMainMenu(void);
void MenuDrawGearScreen(u_char partySlot, u_char isGear);
void MenuCreateWindow2Strings(u_char stringIndex);
void MenuFreeWindow2Strings(void);
void MenuCreateScrollHandle(s32 x, s32 y, s32 height);
void MenuFreeScrollBarHandle(void);
void MenuCreateShoulderButtonUi(u_char position, u_char forGears);
void MenuFreeShoulderButtonUi(void);
void MenuSetStringTexturePrims(MenuString* pString, u_char index, u_char isGear, u_char row);
void MenuInitializeWindow(u_char index, u_short x, u_short y, u_short width, u_short height, u_char animateOpen,
    u_char useDefaultMatrix, s32 zIndex, u_char hasScrollBar);
void MenuUpdateWindowAnimations(void);

// misc7.c
void MenuSetWindow(u_char index, u_short x, u_short y, u_short width, u_short height, u_char useDefaultMatrix,
    s32 zIndex, u_char hasScrollBar);
void MenuFreeWindow(u_char index);
void MenuSetCharacterWindowContents(u_char index, u_char characterId);
void MenuSetGoldDigits(s32 x, s32 y);
void MenuSetPlayTimeDigitPrims(s32 x, s32 y);
void MenuSetGearWindowWeightDigits(u_char index, u_char isGear);
void MenuSetGearWindowContents(u_char index, u_char isGear);

// misc8.c
void MenuSetGearWindowQuads(s32 partySlot, u_char showShoulderButtons, u_char isRiding);
void MenuDrawStatBars(u_char partySlot, s32 x, s32 y, u_char showDelta, u_char statGroup);
void MenuDrawStatTable(u_char partySlot, u_char isEquipScreen, u_char showDelta, u_char statGroup);
void MenuBuildEquipmentRows(u_char partySlot, u_char layout, u_char fromPanel, u_char isGear);
s32 MenuStepPartySlot(s32 slot, u_char direction, u_char gearScreen);
s32 MenuRunSoundModeMenu(void);
void MenuOpenCardEvents(void);
void MenuShutdown(void);
s32 MenuRunSubMenuChoiceLoop(u8 cancelFails, u8 saveOnce);
void MenuInitializeItemPanel(void);
void MenuFreeItemPanel(void);
void MenuBuildItemRows(s32 topRow);
void MenuBuildItemPrims(s32 column, s32 topRow);
void MenuInitializeArrowCursor(u_char index);
void MenuBuildArrowCursorPrim(s32 position, s32 topRow, u_char layout, u_char cursorIndex);
void MenuFreeArrowCursor(u_char index);
void MenuSetAllPrimsShadingMode(u_char shadingMode);
void MenuBuildPartyCharacterPrims(s32 panelKind);

// misc9.c
u8 MenuRunItemUseLoop(s32 topRow, s32 column);
s32 MenuRunItemMenu(void);
void MenuFreeAbilityPanel(u_char panelKind);
void MenuBuildAbilityList(u_char partySlot, u_char panelKind);
void MenuBuildAbilityDescription(u_char partySlot, s32 column, u_char panelKind);
void MenuRunAbilityUseLoop(u_char partySlot, s32 column, u_char panelKind);
void MenuRunAbilityScreen(u_char partySlot, u_char playOpenAnimation, u_short panelKind);
s32 MenuRunAbilityMenu(u_char partySlot, u_char playOpenAnimation);
void MenuFreeEquipList(void);
void MenuFreeEquipMenu(void);
s32 MenuBuildEquipCandidateRows(u_char partySlot, s32 topRow, s32 equipSlot, u_char isExtraGroup, u_char isGear);
void MenuUpdateDressingRoomTotals(u_char partySlot);
void MenuRunEquipScreen(u_char partySlot, u_char playOpenAnimation, u_char isGear);

// misc10.c
int MenuRunEquipMenu(u8 partySlot, u8 playOpenAnimation);
void MenuInitializeCommandPanel(void);
u8 MenuRunGearScreen(void);
u8 MenuRunCharacterDressingRoomLoop(void);
void MenuFreeSubMenuPanels(u8 choiceBase);
s32 MenuUseItemOnCharacter(MenuDressingRoom* pDressingRoom, u8 charIndex, u8 itemIndex);
void MenuApplyEquippedItemBonuses(MenuDressingRoom* pDressingRoom, u8 charIndex);
void MenuComputeCharacterStats(MenuDressingRoom* pDressingRoom, u8 charIndex);
void MenuFillDressingRoomGearStats(MenuDressingRoom* pDressingRoom, u8 gearIndex);
void MenuCopyGearEquipmentSlots(MenuDressingRoom* pDressingRoom, u8 gearId);
void MenuApplyGearFrame(MenuDressingRoom* pDressingRoom, u8 gearIndex);
void MenuApplyGearArmor(MenuDressingRoom* pDressingRoom, u8 gearIndex);
void MenuApplyGearEngine(MenuDressingRoom* pDressingRoom, u8 gearIndex);

// misc11.c
void MenuApplyGearAccessories(MenuDressingRoom* pDressingRoom, u8 gearId);
void MenuApplyGearWeapons(MenuDressingRoom* pDressingRoom, u8 gearId);
void MenuSetGearRepairFuelCost(MenuDressingRoom* pDressingRoom, u8 gearId);
void MenuSaveSlotWriteGameState(MenuSaveSlot* pSlot);
void MenuSaveSlotReadGameState(MenuSaveSlot* pSlot, MenuDressingRoom* pDressingRoom);
void MenuFillInventoryTables(void);
void MenuResetConditionMasks(void);
void MenuInitializeWindowGraphics(u_char windowIndex);
void MenuCreateCellPrimBlocks(void);
void MenuFreeCellPrimBlocks(void);
void MenuBuildSlotLabelPrims(void);
void MenuAllocatePrimBuffer(void);
void MenuFreePrimBuffer(void);
void MenuClearGlyphTexture(void);
void MenuBuildGlyphTexture(s32 index);
void MenuBuildPlayTimePrims(MenuSaveSlot* pSave);
void MenuDrawSlotSprite(u8 slot, MenuSaveSlot* pSave);
void MenuDrawSlotResourceSprites(u8 slot, MenuSaveSlot* pSave);

// misc12.c
void MenuBuildSlotHpDigits(u8 index, MenuSaveSlot* pSave);
void MenuBuildSlotMpDigits(u8 index, MenuSaveSlot* pSave);
void MenuBuildSavePreview(s32 chunkIndex);
void MenuUpdateSavePreview(s32 chunkIndex, u_char drawSlots);
void MenuLoadSlotIcon(s32 index);
void MenuSetStringPrimitives(MenuString* pStringList, s32 index, s32 yOffset, s32 flags);
void MenuRenderStringsToVram(MenuString* pStringList, u_char* pStringIdList, s32 yOffset, s32 count);
void MenuLoadStringsFromIds(u_char count, MenuString* pStringList, u_char* pStringIdList, void* pUnused);
void MenuClearBytes(u_char count, u_char* pBuffer);
void MenuSetRowQuadVertices(s32 count, MenuString* pRows, u8* pStringIds, u32* pXOffsets, u8* pFlags, u_char row,
    u_char col, u_char mode);
void MenuRevealSelectionMenu(s32 count, s32* pEntries);
void MenuRevealSubMenuChoicePrims(u_char selected);
void MenuSetSelectionMenuPrims(u_char count, u_char selected, s32* pEntries);
void MenuSetSubMenuChoicePrims(u_char selected);
void MenuLoadCharacterNameTexture(u_char nameId, u_char textureSlot);
void MenuSetPrimShadingMode(POLY_FT4* pPoly, u_char mode);
void MenuSetWindowBorderShading(u8 windowIndex, u8 isShaded);
void MenuSetPolySemiTransGrey(P_TAG* pTag);
void MenuSetPolyFT4Rect(POLY_FT4* pPoly, u_short x, u_short y, u_char u, u_char v, s32 width, s32 height);
void MenuInitializePolyFt4(POLY_FT4* pPoly);
void MenuPauseCdDrive(void);
s32 MenuLoadDiscArchive(s32 disc);

#endif
