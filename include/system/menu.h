#ifndef _XENO_MENU_H
#define _XENO_MENU_H

// A SystemMenu.digits[] entry holding no digit (nothing is drawn for it).
#define MENU_DIGIT_NONE 0xFF
// How many of g_Menu->digits[] each character window stat is formatted to; the
// polys<Stat> prim arrays in MenuCharacterWindow hold two prims per digit.
#define MENU_HP_DIGIT_COUNT 3
#define MENU_MP_DIGIT_COUNT 2
#define MENU_LEVEL_DIGIT_COUNT 3
#define MENU_EXPERIENCE_TO_NEXT_LEVEL_DIGIT_COUNT 7
// String IDs per row panel of the item list (g_Menu->itemRowStrings).
#define MENU_ITEM_ROW_STRING_COUNT 8
// MenuLoadResourceSet's resource table: entry kind + MENU_PANEL_FREE_OFFSET unloads what that kind loaded.
#define MENU_PANEL_FREE_OFFSET 0x10
// Arrow cursor animation: the frame index counts down from the last frame every
// MENU_ARROW_CURSOR_ANIM_FRAME_TICKS updates, the frame's texture being MENU_TEX_ARROW_CURSOR + index.
#define MENU_ARROW_CURSOR_LAST_ANIM_FRAME 4
#define MENU_ARROW_CURSOR_ANIM_FRAME_TICKS 6
// Entries in the character window icon tables; polysIcons holds two prims per icon.
#define MENU_CHARACTER_ICON_COUNT 20
// Border corner prims, two per corner (one per render context).
#define MENU_WINDOW_BORDER_CORNER_COUNT 4
#define MENU_SLOT_NONE 0xFF
// g_Menu->subMenuPrevChoice while no submenu option has been selected yet: the setup
// and the frame after a CONFIRM write it, so the next frame redraws the submenu.
#define MENU_CHOICE_NONE 0xFF
// Card slot bookkeeping, see MenuCardData: a memory card holds 15 slots, so the second card's
// slots start at index MENU_CARD_SLOT_COUNT, and a slot with no record reads MENU_SLOT_NONE.
#define MENU_CARD_SLOT_COUNT 15
#define MENU_CARD_COUNT 2 // memory card slots, the dimension of cardStatus[]/cardEnumerated[]
#define MENU_CARD_RECORD_COUNT 16 // save records per card; index / this is the card
// Frames between two polls of the memory card slots (g_Menu->cardCheckTimer's reload).
#define MENU_CARD_CHECK_INTERVAL_FRAMES 60
#define MENU_WINDOW_TEXT_NONE 0xFF // MenuConfirmationWindow's no-second-text argument
#define MENU_CARD_SLOT_STATE_READY 2 // g_Menu->cardSlotState once the slot list is built
// One card slot's save chunk, the size of MenuCardSaveChunk
#define MENU_IMAGE_CHUNK_SIZE 0x200
// Scratch buffer one rendered string image is built in before LoadImage
#define MENU_STRING_IMAGE_BUFFER_SIZE 0x3F6
// Bytes one item description (and a gear shop's sell price) is rendered into as an image
#define MENU_ITEM_DESC_IMAGE_BUFFER_SIZE 0x618
// Bytes one party slot's prim context occupies in g_Menu->pPrimBuffer
#define MENU_SLOT_PRIM_STRIDE 0x87C
// Render contexts every menu prim block holds a copy of each prim for; the copy
// drawn is the one g_Menu->renderContext selects.
#define MENU_RENDER_CONTEXT_COUNT 2
// g_PlayTimeVBlanks units
#define MENU_VBLANKS_PER_SECOND 60
#define MENU_VBLANKS_PER_MINUTE (MENU_VBLANKS_PER_SECOND * 60)
#define MENU_VBLANKS_PER_HOUR (MENU_VBLANKS_PER_MINUTE * 60)
// Ordering table entries: windows choose their own, everything on the screen is added at
// MENU_OT_CONTENT and the dimming polygon behind the content at MENU_OT_DIM
#define MENU_OT_CONTENT 4
#define MENU_OT_DIM 8

#include "psyq/libgpu.h"
#include "system/menu_resources.h"
#include "system/sound.h"
#include "main/game.h"
#include "menu/gear_window.h"
#include "menu/prim_buffer.h"
#include "menu/stat_prims.h"
#include "main/action_row.h"


// Shop resources archive indices: words of the loaded archive, whose word 0 is the
// entry count (entry n is at n + 1)
#define SHOP_RES_ITEM_DATA 1
#define SHOP_RES_WEAPON_DATA 2
#define SHOP_RES_ACCESSORY_DATA 3
#define SHOP_RES_GEAR_FRAME_DATA 17
#define SHOP_RES_GEAR_ARMOR_DATA 18
#define SHOP_RES_GEAR_ENGINE_DATA 19
#define SHOP_RES_GEAR_ACCESORY_DATA 20
#define SHOP_RES_WEAPON_DESC 40
#define SHOP_RES_ACCESORY_DESC 41
#define SHOP_RES_ITEM_DESC 42
#define SHOP_RES_GEAR_WEAPON_DATA 43
#define SHOP_RES_GEAR_ARMOR_NAMES 45
#define SHOP_RES_GEAR_FRAME_NAMES 46
#define SHOP_RES_GEAR_ENGINE_NAMES 47
#define SHOP_RES_GEAR_FRAME_DESC 48
#define SHOP_RES_GEAR_ENGINE_DESC 49
#define SHOP_RES_AMMO_DESC 50
#define SHOP_RES_GEAR_ACCESSORY_DESC 51
#define SHOP_RES_GEAR_WEAPON_DESC 52

// Mapped inputs
#define MENU_INPUT_RIGHT 0x0
#define MENU_INPUT_DOWN 0x1
#define MENU_INPUT_LEFT 0x2
#define MENU_INPUT_UP 0x3
#define MENU_INPUT_CONFIRM 0x4
#define MENU_INPUT_BACK 0x5
#define MENU_INPUT_IDLE 0x8
#define MENU_INPUT_NEXT 0x9
#define MENU_INPUT_PREV 0xA
#define MENU_INPUT_SQUARE 6 // a direction press stores the input id; the group above is the mapped menu input
#define MENU_INPUT_TRIANGLE 7
#define MENU_INPUT_SELECT 0xC

// Transition animation states
#define MENU_ANIMATION_DONE 0x0
#define MENU_OPEN_ANIMATION 0x1
#define MENU_CLOSE_ANIMATION 0x2
#define MENU_OPEN_ANIMATION_START 0x3
#define MENU_CLOSE_ANIMATION_START 0x4

#define MENU_MAX_NUM_WINDOWS 0x7
#define MENU_SCREEN_VRAM_X 0x2C0 // VRAM position of the selection menu framebuffer rect
#define MENU_SCREEN_VRAM_Y 0x100
#define MENU_CURSOR_SHADE_WIDTH 0x40 // shaded rectangle behind the cursor
#define MENU_CHARACTER_WINDOW_COUNT 3 // one window per party character
#define MENU_OPTION_STRING_COUNT 8 // the rows of g_Menu->optionStrings
#define MENU_CHOICE_STRING_COUNT 6 // the rows of g_Menu->choiceStrings and subMenuChoiceStrings
#define MENU_MAX_NUM_CURSORS 0x4
#define MENU_MAX_NUM_ARROW_CURSORS 0x2
#define MENU_WINDOW_BORDER_SIZE 0x8
#define MENU_MAX_DIGITS 0x9
// Pixels between one digit's quad and the next, in a menu digit row.
#define MENU_DIGIT_SPACING 8
// Entries of g_Menu->availableCharacters, one per character flag bit
#define MENU_AVAILABLE_CHARACTER_COUNT 16

// Max items to display in the shop at a time
#define SHOP_MAX_ITEMS_IN_VIEW 8

// Modes for memory management functions
#define MENU_DATA_INITIALIZE 0x1
#define MENU_DATA_FREE 0x0
// The window count g_Menu already holds ready-made; every *InitializeWindow only allocates the
// windows at this index and above (member_change_menu, shop_menu, gear_shop_menu).
#define MENU_PREALLOCATED_WINDOW_COUNT 2

#define SHOP_DATA_INITIALIZE 0x0
#define SHOP_DATA_FREE 0x10

// TODO: Move to more fitting file
#define FONT_LETTER_HEIGHT 0xD

#define MAX_SHOP_ITEMS 0x30
#define MAX_GEAR_SHOP_ITEMS 0x14

#define ITEM_TYPE_WEAPON 0x0
#define ITEM_TYPE_ACCESSORY 0x1
#define ITEM_TYPE_ITEM 0x2

#define ITEM_TYPE_GEAR_ARMOR     0x0
#define ITEM_TYPE_GEAR_FRAME     0x1
#define ITEM_TYPE_GEAR_ENGINE    0x2
#define ITEM_TYPE_GEAR_ACCESSORY 0x3
#define ITEM_TYPE_GEAR_WEAPON    0x4

// So far these _seem_ to be consistent across overlays?
#define MENU_SOUND_ERROR    4
#define MENU_SOUND_CONFIRM  2
#define MENU_SOUND_CURSOR   1
#define MENU_SOUND_CANCEL   3
#define MENU_SOUND_TRANSACTION_COMPLETE 0xD1 // purchase/sale applied (shop_menu, gear_shop_menu)
#define MENU_SOUND_CARD_DONE 0x34 // a memory card erase, copy or save went through
#define MENU_SOUND_ITEM_USED 0x37 // an item was used on a character
#define MENU_SOUND_SCREEN_OPEN 0x5B // the menu, name entry and shop opening
#define MENU_SOUND_SCREEN_CLOSE 0x5C

/*
 * end menu resources
 */

typedef struct {
    /* 0x0 */ u16 unk0;
    /* 0x2 */ u_short price;
    /* 0x4 */ u16 flags; // Bit 0 = the item opens the character sub-list
    /* 0x6 */ u8 displayFlags; // 0x80 = shaded name prim, 0x20 = unshaded in the shop, 0x10 = hidden from the sell list
    /* 0x7 */ u8 unk7;
    /* 0x8 */ u8 amount; // Stat effect magnitude, the fields below select what it is applied to
    /* 0x9 */ u8 unk9;
    /* 0xA */ s16 effectFlags;
    /* 0xC */ s16 statFlags;
    /* 0xE */ u8 unkE[0x2];
} MenuShopItem; // Size: 0x10

typedef struct {
    /* 0x00 */ u32 equipFlags;
    /* 0x04 */ u16 price;
    /* 0x06 */ u16 unk6;
    /* 0x08 */ u16 baseDefense;
    /* 0x0A */ u16 baseEtherDefense;
    /* 0x0C */ u16 unkC;
    /* 0x0E */ u16 unkE;
    /* 0x10 */ u16 unk10;
    /* 0x12 */ u16 unk12;
} GearArmor; /* size: 0x14 */

typedef struct {
    /* 0x0  */ POLY_FT4 polys[2];
    /* 0x50 */ SVECTOR vertices[4];
    /* 0x70 */ RECT vramDest;
    /* 0x78 */ void* pVramBuffer;
    /* 0x7C */ u8 palette; // System palette index, selects g_SystemPalette1 / g_SystemPalette2
    /* 0x7D */ u8 renderContext;
    /* 0x7E */ u8 width;
    /* 0x7F */ u8 hasVertices; // Set when vertices[] must go through RotTransPers4
} MenuString; // Size: 0x80

typedef struct {
    /* 0x0 */ u_short equipFlags; // Which characters can use this item?
    /* 0x2 */ u16 unk2;
    /* 0x4 */ u_short price;
    /* 0x6 */ u8 equipGroup; // group id
    /* 0x7 */ u8 unk7;
    /* 0x8 */ u16 slotFlags; // Copied into CharacterWeaponData.flags
    /* 0xA */ u8 chance; // Copied into CharacterWeaponData.chance
    /* 0xB */ u8 conditionKind; // Copied into CharacterWeaponData.conditionKind
    /* 0xC */ u8 attack;
    /* 0xD */ u8 unkD[3];
} MenuShopWeapon; // Size: 0x10

typedef struct {
    /* 0x0 */ u_short equipFlags; // Which characters can use this item?
    /* 0x2 */ u_short price;
    /* 0x4 */ u8 unk4[4];
    /* 0x8 */ u8 defense;
    /* 0x9 */ u8 effectType; // switch: which effect the flags below drive
    /* 0xA */ u16 effectFlags;
    /* 0xC */ u8 effectAmount; // Added to every stat selected by statFlags, see MenuApplyEquippedItemBonuses
    /* 0xD */ u8 statFlags; // One bit per stat the effect raises; retail tests both bytes as the halfword at 0xC
    /* 0xE */ u16 equipGroup; // group id
} MenuShopAccessory; // Size: 0x10

#define MENU_OT_SIZE 16

typedef struct {
    /* 0x0  */ DRAWENV drawEnv;
    /* 0x5C */ DISPENV dispEnv;
    /* 0x70 */ unsigned long ot[MENU_OT_SIZE];  // 0x70 = ot[0], 0x74 = ot[1], 0x78 = ot[2], 0x7C = ot[3], 0x80 = ot[4]
    /* 0xB0 */ u_long* otBuffer;
} GfxEnvironment; // Size: 0xB4

typedef struct {
    /* 0x0   */ POLY_FT4 polysPointerCursor[2];
    /* 0x50  */ POLY_G4 polyG4s[2];
    /* 0x98  */ POLY_F4 polysDimEffect[2];
    /* 0xC8  */ LINE_F3 lines1[2];
    /* 0xF8  */ LINE_F3 lines2[2];
    /* 0x128 */ DR_MODE drModes1[2];
    /* 0x140 */ DR_MODE drawModeDimEffect[2];
    /* 0x158 */ u_char cursorRenderContext;
    /* 0x159 */ u8 drawModeRenderContext;
    /* 0x15A */ u8 unk15A;
    /* 0x15B */ u8 shadeWidth; // Width of the shaded rectangle behind the cursor
} MenuSelectionCursorPrims; // Size: 0x15C

typedef struct {
    /* 0x00 */ s32 iconFrameV[6]; // V offset of the icon at each step of its animation, see SystemMenu.characterCellFrame
    /* 0x18 */ u8 ids[0xC];
    /* 0x24 */ u8 unk24[0x34];
    /* 0x58 */ u8 hasIcon;
    /* 0x59 */ u8 unk59[0x3];
} MenuCardRecord; // Size: 0x5C

#define MENU_CARD_ICON_FRAME_SIZE 0x80 // 16x16 at 4 bits per pixel
#define MENU_CARD_ICON_FRAME_COUNT 3

// The first 0x200 bytes of a memory card file: the card's standard header, which the game
// writes from MenuCardData.saveFileMagic, and after its single icon frame the start of the
// save data. Another game's file can have up to three icon frames there.
typedef struct {
    /* 0x000 */ u8 magic[2]; // "SC"
    /* 0x002 */ u8 iconDisplayFlag; // 0x11, 0x12 or 0x13: one, two or three icon frames
    /* 0x003 */ u8 blockCount; // card blocks the file fills
    /* 0x004 */ u8 title[0x5C]; // Shift-JIS
    /* 0x060 */ u8 iconPalette[0x20];
    union {
        /* 0x080 */ u8 iconFrames[MENU_CARD_ICON_FRAME_COUNT][MENU_CARD_ICON_FRAME_SIZE];
        struct {
            /* 0x080 */ u8 iconFrame[MENU_CARD_ICON_FRAME_SIZE];
            /* 0x100 */ u8 data[0x23]; // the head of the MenuSaveSlot
            /* 0x123 */ u8 index; // MenuSaveSlot.index
            /* 0x124 */ u8 names[0xDC]; // MenuSaveSlot.characterNames
        } save;
    } body;
} MenuCardSaveChunk; // Size: 0x200

// Cursor and glyph prim block of one memory card: a cursor prim per render context, then the
// card's slot number's glyph prims, each glyph also a context pair.
typedef struct {
    /* 0x00 */ POLY_FT4 cursors[2]; // Cursor prim, one per render context
    /* 0x50 */ POLY_FT4 glyphs[4]; // Glyph j's prim for context c at 2 * j + c
} MenuCardPrimBlock; // Size: 0xF0

typedef struct {
    /* 0x0   */ MenuCardRecord records[0x20];
    /* 0xB80 */ TIM_IMAGE tim;
    /* 0xB94 */ MenuCardSaveChunk chunks[0x20];
    /* 0x4B94 */ u8 saveFileMagic[0x2];
    /* 0x4B96 */ u8 saveIconDisplayFlag;
    /* 0x4B97 */ u8 saveBlockCount;
    /* 0x4B98 */ u8 saveTitle[0x5C]; // Shift-JIS title; the slot number is spliced in at 0x1A
    /* 0x4BF4 */ u8 saveIconPalette[0x20];
    /* 0x4C14 */ u8 saveIconImage[0x80];
    /* 0x4C94 */ u8 unk4C94[0x100];
    /* 0x4D94 */ MenuCardPrimBlock cardPrims[MENU_CARD_COUNT];
    /* 0x4F74 */ s32 cardErrorCodes[2];
    /* 0x4F7C */ s32 selectedSlot;
    /* 0x4F80 */ s32 previousSelectedSlot; // Slot the character window was last rebuilt for, 0xFF = none
    /* 0x4F84 */ s32 slotWriteCursor; // Next free index into slotRecordIndexes
    /* 0x4F88 */ u8 cardEnumerated[MENU_CARD_COUNT]; // One flag per memory card, set once its directory was listed
    /* 0x4F8A */ u8 cardSlotCounts[2]; // Directory entries found, one count per card
    /* 0x4F8C */ u8 previousCardSlotCounts[2]; // cardSlotCounts[] as read last time, one per card
    /* 0x4F8E */ u8 slotHasGameSave[0x20]; // One flag per card slot, set when its record's game code matched
    /* 0x4FAE */ u8 slotRecordIndexes[0x20]; // Index into records[]/chunks[] per card slot, 0xFF = empty
    /* 0x4FCE */ u8 gameSerialCode[0xD]; // 12-character game code and its terminator, both copied from the record's ids[]
    /* 0x4FDB */ u8 unk4FDB;
    /* 0x4FDC */ u8 unk4FDC[0x8];
    /* 0x4FE4 */ u8 cardStatus[MENU_CARD_COUNT];
    /* 0x4FE6 */ u8 cardPollMode;
    /* 0x4FE7 */ u8 unk4FE7;
    /* 0x4FE8 */ u8 previousCardStatus[2];
    /* 0x4FEA */ u8 pad4FEA[0x2];
    /* 0x4FEC */ s32 cardEvents[4];
    /* 0x4FFC */ u8 saveTitleSuffix[0x20]; // Text strcat'd onto saveTitle by MenuBuildSaveTitleSlotNumber, filled from the archive by MenuInitializeCardState
    /* 0x501C */ u8 discTwoGameSerialCode[0xD]; // "BASLUS-01160"; MenuLoadResourceFiles fills it beside gameSerialCode's "BASLUS-00664"
    /* 0x5029 */ u8 pad5029[0xB];
} MenuCardData; // Size: 0x5034

typedef struct {
    /* 0x0  */ u8 shouldRenderCharacterWindows[MENU_CHARACTER_WINDOW_COUNT]; // One flag per g_Menu->characterWindows entry
    /* 0x3  */ u8 unk3;
    /* 0x4  */ u8 shouldRenderPointerCursor; // On the ball selection windows?
    /* 0x5  */ u8 goldDigitsActive; // Set by MenuSetGoldDigits, gates the gold digits in MenuAddGoldAndPlayTimePrims
    /* 0x6  */ u8 playTimeDigitsActive; // Set by MenuCreatePlayTimeWindow, gates the play time digits in MenuAddGoldAndPlayTimePrims
    /* 0x7  */ u8 shouldRenderGearWindow; // Set by MenuSetGearWindowContents, gates the gear window prims in MenuAddGearWindowPrims
    /* 0x8  */ u8 shouldRenderStatTable;
    /* 0x9  */ u8 shouldRenderSelectionMenu;
    /* 0xA  */ u8 shouldRenderSubmenuStrings; // Gates MenuSubMenuPrims (pSubmenuPrims) string prims
    /* 0xB  */ u8 savePreviewBuilt; // Set by MenuUpdateSavePreview once the selected save's preview is up; MenuAddSavePreviewPrims's prims are added only while it is set, MenuClearGlyphTexture clears it
    /* 0xC  */ u8 shouldRenderStrings[MENU_OPTION_STRING_COUNT]; // One flag per g_Menu->optionStrings string
    /* 0x14 */ u8 shouldRenderSubMenuChoiceStrings[MENU_CHOICE_STRING_COUNT]; // One flag per g_Menu->subMenuChoiceStrings
    /* 0x1A */ u8 shouldRenderChoiceStrings[MENU_CHOICE_STRING_COUNT];
    /* 0x20 */ u8 shouldRenderWindow[MENU_MAX_NUM_WINDOWS];
    /* 0x27 */ u8 isWindowOpening[MENU_MAX_NUM_WINDOWS]; // Open tween runs while isOpen == 0
    /* 0x2E */ u8 shouldRenderModalStrings; // after isWindowOpening's MENU_MAX_NUM_WINDOWS flags, not 0x2B
    /* 0x2F */ u_char shouldRenderCursors;
    /* 0x30 */ u8 currentCharacterIDs[0x3];
    /* 0x33 */ u8 window2StringsActive; // Set once MenuBeginCardOperation has window-2 text up, cleared after MenuFreeWindow2Strings
    /* 0x34 */ u8 shouldRenderTitleStrings[0x4];
    /* 0x38 */ u8 shouldRenderItemRowStrings[0x8];
    /* 0x40 */ u8 shouldRenderCharacterRowStrings[0x6];
    /* 0x46 */ u8 shouldRenderCharacters;
    /* 0x47 */ u8 shouldRenderNameEntry; // name_entry: gates NameEntryAddScreenPrims
    /* 0x48 */ u8 shouldRenderItemPanel;
    /* 0x49 */ u_char scrollHandleActive;
    /* 0x4A */ u8 shouldRenderPanel[0x4]; // One flag per panel: ability, equipment, equip list, command
    /* 0x4E */ u8 shouldRenderCommandHeadingStrings[2];
    /* 0x50 */ u8 shouldRenderArrowCursor[MENU_MAX_NUM_ARROW_CURSORS]; // Should render arrow cursor (array, size 3?)
    /* 0x52 */ u8 cardProgressBarState; // 0 off, 1 filling one step per frame, 2 full
    /* 0x53 */ u_char shoulderButtonUiActive;
    /* 0x54 */ u8 shouldRenderGearChoiceStrings[0x6];
    /* 0x5A */ u8 shouldRenderShop; // Gates the shop's primitive batch
    /* 0x5B */ u8 finalPriceRenderState; // 0 off, 1 drawn, 2 built but hidden under a modal
    /* 0x5C */ u8 shouldRenderSoundModeStrings[0x4]; // One flag per g_Menu->soundModeStrings string
    /* 0x60 */ u8 isGearScreenActive[0x3]; // Gear screen buffer slots, MenuInitializeGearScreenBuffers returns the first set one
    /* 0x63 */ u8 isPanelActive[0x9]; // One flag per panel built on demand: gear model, shop prices, gear stats/strings, shoulder button UI, card slots
} MenuManager; // Size: 0x6C

// A menu with N options, each having a cursor and some text/content
typedef struct {
    /* 0x0    */ POLY_FT4 polysCursors[28 * 2]; // Cursor for each menu option
    /* 0x8C0  */ POLY_FT4 polysTexts[28 * 2]; // Texts / content for each menu option
    /* 0x1180 */ RECT vramRect;
    /* 0x1188 */ int numCursors;
    /* 0x118C */ int numTexts;
    /* 0x1190 */ u_char cursorsRenderCtx;
    /* 0x1191 */ u_char textsRenderCtx;
    /* 0x1192 */ u_char isDisabled; // When it differs from isDisabledRendered the prims are re-tinted
    /* 0x1193 */ u_char isDisabledRendered; // Tint state currently baked into the prims
} MenuSelectionMenu; // Size: 0x1194

typedef struct {
    /* 0x0    */ POLY_FT4 polys0[16 * 2]; // Submenu options ball cursor?
    /* 0x500  */ POLY_FT4 polys500[16 * 2]; // Submenu options text?
    /* 0xA00  */ u8 unkA00[0xA00];
    /* 0x1400 */ int polys0PrimCount;
    /* 0x1404 */ int polys500PrimCount;
    /* 0x1408 */ u_char polys0RenderCtx;
    /* 0x1409 */ u_char polys500RenderCtx;
    /* 0x140A */ u8 unk140A;
    /* 0x140B */ u8 unk140B;
} MenuSubMenuPrims; // Size: 0x140C

typedef struct {
    /* 0x00 */ int equipFlags;
    /* 0x04 */ int hp; // 0x9c4 or 2500
    /* 0x08 */ u16 weight; // 0xDAC or 3500
    /* 0x0A */ u16 price; // 0x320 or 800
    /* 0x0C */ int unkC; // 0
    /* 0x10 */ int unk10; // 0
    /* 0x14 */ u8 agility; // 10 -- agility?
    /* 0x15 */ u8 etherAmplification; // 10 -- eth amp?
    /* 0x16 */ u8 unk16; // 0
    /* 0x17 */ u8 responsiveness; // 0, added to the gear's responsiveness total
} GearFrame; /* size: 0x18 */

typedef struct {
    /* 0x00 */ int equipFlags;
    /* 0x04 */ u16 unused4; // matches maxFuel
    /* 0x06 */ u16 maxFuel;
    /* 0x08 */ u16 pad8; // always 00 00
    /* 0x0A */ u16 price;
    /* 0x0C */ u8 powerOutput;
    /* 0x0D */ u8 unkD; // always 0xA
    /* 0x0E */ u8 attack; // always 0xA; copied into GameGear.attack and its unk3E
    /* 0x0F */ u8 unkF; // always 0
} GearEngine; /* size: 0x10 */

typedef struct {
    /* 0x00 */ u32 equipFlags;
    /* 0x04 */ u16 price;
    /* 0x06 */ u16 weight;
    /* 0x08 */ u16 equipGroup;
    /* 0x0A */ u16 unkA;
    /* 0x0C */ u8 unkC;
    /* 0x0D */ u8 defense;
    /* 0x0E */ u8 etherDefense;
    /* 0x0F */ u8 unkF;
    /* 0x10 */ u8 agilityPenaltyOffsets[4]; // added to GameGear.agilityPenaltyOffsets
    /* 0x14 */ u8 responsiveness;
    /* 0x15 */ u8 effectType; // switch: which effect the flags/amount below drive
    /* 0x16 */ u16 effectFlags;
    /* 0x18 */ u8 guardReduction; // added to GameGear.guardReductionFromEquipment
    /* 0x19 */ u8 unk19;
    /* 0x1A */ u8 effectAmount; // Accumulated per effectFlags bit, see GearShopMenuApplyGearAccessories
    /* 0x1B */ u8 etherAmplification; // Added to the gear's etherAmplificationFromEquipment, see MenuApplyGearAccessories
} GearAccessory; /* size: 0x1C */


// TODO: these are placeholders so the struct is the right size
typedef struct {
    /* 0x00 */ u8 weaponFileIndex; // these four are copied into the GameGear fields of the same name
    /* 0x01 */ u8 weaponAnimIndexBase[3];
    /* 0x04 */ u32 equipFlags;
    /* 0x08 */ u16 price;
    /* 0x0A */ u16 unkA;
    /* 0x0C */ u16 unkC;
    /* 0x0E */ u8 attack;
    /* 0x0F */ u8 equipGroup; // A new weapon replaces the equipped one of the same group, see GearShopMenuComputeEquipStatDelta
    /* 0x10 */ u8 chance; // Copied into GearWeaponData.chance
    /* 0x11 */ u8 conditionKind; // Copied into GearWeaponData.conditionKind
    /* 0x12 */ u16 flags; // Copied into GearWeaponData.flags
} GearWeapon; /* size: 0x14 */

typedef struct {
    /* 0x0  */ MenuShopWeapon* pWeaponsData;
    /* 0x4  */ MenuShopAccessory* pAccessoriesData;
    /* 0x8  */ GearFrame* pGearFrames;
    /* 0xC  */ GearEngine *pGearEngines;
    /* 0x10 */ GearArmor *pGearArmor;
    /* 0x14 */ GearAccessory *pGearAccessories;
    /* 0x18 */ GearWeapon *pGearWeapons;
    /* 0x1C */ MenuShopItem* pItemsData;
    /* 0x20 */ ActionRow* pCharacterSlots[MAX_GAME_CHARACTERS]; // Per character id: its action rows
    /* 0x4C */ ActionRow* pGearBlocks[MAX_GAME_GEARS]; // Per gear id: its action rows, see MenuSetGearRepairFuelCost
    /* 0x9C */ int hp; // hp
    /* 0xA0 */ int maxHp; // maxHp
    /* 0xA4 */ u16 totalDefense; // totalDefense
    /* 0xA6 */ u16 totalEtherDefense; // totalEtherDefense
    /* 0xA8 */ u16 totalWeight;
    /* 0xAA */ u16 unkAA;
    /* 0xAC */ u16 fuel;
    /* 0xAE */ u16 maxFuel;
    /* 0xB0 */ u16 totalAttack; // maybe ether??
    /* 0xB2 */ u8 totalResponsiveness; // responsiveness
    /* 0xB3 */ u8 totalAgility;
    /* 0xB4 */ u8 totalEtherAmplification;
    /* 0xB5 */ u8 unkB5;
    /* 0xB6 */ u8 guardReduction;
    /* 0xB7 */ u8 unkB7;
    /* 0xB8 */ u16 statValues[9];
    /* 0xCA */ u16 unkCA;
} MenuDressingRoom; // Size: 0xCC

typedef struct {
    /* 0x0 */ u8 unk0[0xDEC];
} MenuUnusedBuffer; // Size: 0xDEC

typedef struct {
    /* 0x0000 */ MenuString gearName;
    /* 0x0080 */ POLY_FT4 polys80[2]; // Menu resource 0x166, drawn at (0x108, 0x18)
    /* 0x00D0 */ POLY_FT4 polysD0[0x6 * 2];
    /* 0x02B0 */ POLY_FT4 polys2B0[11 * 2 * 2];
    /* 0x0990 */ POLY_FT4 polys990[11 * 2];
    /* 0x00D0 */ POLY_FT4 polysD00[18 * 2];
    /* 0x12A0 */ POLY_FT4 polys12A0[14 * 2]; // Gear HP, FUEL, WEIGHT text
    /* 0x1700 */ POLY_FT4 polys1700[5 * 2]; // Gear HP digits
    /* 0x1890 */ POLY_FT4 polys1890[5 * 2]; // Gear Max HP digits
    /* 0x1A20 */ POLY_FT4 polys1A20[5 * 2]; // Gear fuel digits
    /* 0x1BB0 */ POLY_FT4 polys1BB0[5 * 2]; // Gear Max fuel digits
    /* 0x1D40 */ POLY_FT4 polys1D40[5 * 2]; // Gear weight digits
    /* 0x1ED0 */ u8 sparklePrimCount;
    /* 0x1ED1 */ u8 optionMarkerPrimCounts[2];
    /* 0x1ED3 */ u8 optionHighlightPrimCount;
    /* 0x1ED4 */ u8 sparkleRenderContext;
    /* 0x1ED5 */ u8 optionMarkerRenderContexts[2];
    /* 0x1ED7 */ u8 optionHighlightRenderContext;
    /* 0x1ED8 */ u8 sparklesActive;
    /* 0x1ED9 */ u8 optionMarkerStates[2]; // 0 idle, 1 highlighting, 2 looping, 3 returning
    /* 0x1EDB */ u8 optionHighlightState; // 0 idle, 1 highlighting, 2 looping, 3 reversing, 4 returning
    /* 0x1EDC */ u8 sparkleTimer;
    /* 0x1EDD */ u8 optionMarkerTimers[2];
    /* 0x1EDF */ u8 optionHighlightTimer;
    /* 0x1EE0 */ u8 sparkleGlyphIndex;
    /* 0x1EE1 */ u8 polys80RenderContext; // Render context of polys80
    /* 0x1EE2 */ s16 optionHighlightGlyphIndex;
    /* 0x1EE4 */ s16 optionMarkerGlyphIndexes[2];
    /* 0x1EE8 */ u8 gearHpStrLen;
    /* 0x1EE9 */ u8 gearMaxHpStrLen;
    /* 0x1EEA */ u8 gearFuelStrLen;
    /* 0x1EEB */ u8 gearMaxFuelStrLen;
    /* 0x1EEC */ u8 gearWeightStrLen;
    /* 0x1EED */ u8 gearStatStringsRenderContext;
    /* 0x1EEE */ u8 unk1EEE;
    /* 0x1EEF */ u8 unk1EEF;
    /* 0x1EF0 */ u16 sparkleX;
    /* 0x1EF2 */ u16 sparkleY;
    /* 0x1EF4 */ u16 optionMarkerX[2];
    /* 0x1EF8 */ u16 optionMarkerY[2];
    /* 0x1EFC */ u16 optionHighlightX;
    /* 0x1EFE */ u16 optionHighlightY;
} MenuGearStatusPanel; /* size: 1F00 */

// Second selection-menu-like object (0x1198 bytes, freed on menu exit)
typedef struct {
    /* 0x0000 */ MenuString itemNameStrings[0x10]; // Item name of each inventory row, left column
    /* 0x0800 */ MenuString itemQuantityStrings[0x10]; // Two-digit quantity of each inventory row, right column
    /* 0x1000 */ MenuString primGroupStrings[0x3]; // The three strings gated by shouldRenderPrimGroup
    /* 0x1180 */ void* pVramBuffer;
    /* 0x1184 */ u8 shouldRenderRows[0x10];
    /* 0x1194 */ u8 shouldRenderPrimGroup;
    /* 0x1195 */ u8 pad1195[0x3];
} MenuItemRows; // Size: 0x1198

// The equip screen's candidate list: a name and quantity per row, the wearer's name and the
// highlighted item's description (0xA1C bytes, allocated in MenuCreateEquipList)
typedef struct {
    /* 0x0000 */ MenuString itemNameStrings[8];
    /* 0x0400 */ MenuString itemQuantityStrings[8];
    /* 0x0800 */ MenuString nameString;
    /* 0x0880 */ MenuString descriptionStrings[3]; // The highlighted item's description lines
    /* 0x0A00 */ void* pDescriptionLists[4]; // weapon, accessory, gear weapon, gear accessory
    /* 0x0A10 */ u8 shouldRenderRows[8];
    /* 0x0A18 */ u8 shouldRenderDescription[3];
    /* 0x0A1B */ u8 unkA1B;
} MenuEquipList; // Size: 0xA1C

// 0x1094-byte ability panel buffer built by MenuCreateAbilityPanel: one MenuString
// sprite record per column, then the description string list and one flag per
// column (read as a u8 array by MenuAddAbilityPanelPrims).
typedef struct {
    /* 0x0000 */ MenuString strings[0x21];
    /* 0x1080 */ void* pStringData; // String list the two description lines are fetched from
    /* 0x1084 */ u8 columnFlags[0xE]; // 0x80 = the column holds an item, see MenuRunAbilityScreen
    /* 0x1092 */ u8 shouldRenderDescription;
    /* 0x1093 */ u8 pad1093;
} MenuAbilityPanel; // Size: 0x1094

#define MENU_PANEL_SHADED_ROW_STRING 0xE // first of the shaded copies of the ability panel's rows

// The same panel's sprite records from MENU_PANEL_SHADED_ROW_STRING on, seen as their
// own arrays: the shaded copy of the rows and the two description lines, with the
// column string records between them.
typedef struct {
    /* 0x0000 */ u8 unk0[0x700];
    /* 0x0700 */ MenuString shadedRowStrings[MENU_PANEL_SHADED_ROW_STRING];
    /* 0x0E00 */ MenuString columnStrings[2];
    /* 0x0F00 */ MenuString descriptionStrings[2];
} MenuAbilityPanelRowStrings; // Size: 0x1000

// Dressing-room rows: one per stat the room shows, each with its own MenuString and
// stat-value bar.
#define MENU_DRESSING_ROOM_ROW_COUNT 13

// The use counts (GameCharacter.rowUseCounts) one character needs to learn each command:
// seven per command; 0 marks a count the command does not ask for.
typedef struct {
    /* 0x000 */ u16 values[19][7];
    /* 0x10A */ u16 unk10A[3];
} MenuCommandLearnTable; // Size: 0x110

// The 0x25C0-byte block g_Menu->pCommandPanel points at, // one record per dressing-room row (13 of them), each with the MenuString for its
// number and the digit prims the number is built from, then the per-row state
// bytes and the stat-table pointer MenuComputeCharacterStats reads.
typedef struct {
    /* 0x0000 */ MenuString slotStrings[MENU_DRESSING_ROOM_ROW_COUNT]; // polys[]: the row's leading character, one per render context
    /* 0x0680 */ MenuString numberStrings[MENU_DRESSING_ROOM_ROW_COUNT]; // polys[]: the number's quad, one per render context
    /* 0x0D00 */ MenuString nameString;
    /* 0x0D80 */ POLY_FT4 digitPrims[MENU_DRESSING_ROOM_ROW_COUNT][5][2]; // per digit: one prim per render context
    /* 0x21D0 */ POLY_G4 bars[MENU_DRESSING_ROOM_ROW_COUNT][2];
    /* 0x2578 */ MenuCommandLearnTable* pStatTable; // one entry per character, see MenuGetCommandLearnPercent
    /* 0x257C */ u8 digitPrimCount[MENU_DRESSING_ROOM_ROW_COUNT]; // digit prims used so far in digitPrims[]
    /* 0x2589 */ u8 rowRenderContext[MENU_DRESSING_ROOM_ROW_COUNT]; // render context the row's digit prims were built with
    /* 0x2596 */ u8 shouldRender[MENU_DRESSING_ROOM_ROW_COUNT];
    /* 0x25A3 */ u8 hasBar[MENU_DRESSING_ROOM_ROW_COUNT];
    /* 0x25B0 */ u8 barPrimIndex[MENU_DRESSING_ROOM_ROW_COUNT]; // which of the row's bars to add
    /* 0x25BD */ u8 unk25BD[3];
} MenuDressingRoomRowBlock; // Size: 0x25C0

// Character Info
typedef struct {
    /* 0x0   */ POLY_FT4 polysDescriptionStrings[18];
    /* 0x2D0 */ POLY_FT4 polys2D0[2]; // Unknown if bigger or not
    /* 0x320 */ u8 unk320[0x140];
    /* 0x460 */ POLY_FT4 polysPortraitSmall[2];
    /* 0x4B0 */ POLY_FT4 polysName[2];
    /* 0x500 */ POLY_FT4 polysLevelString[6];
    /* 0x5F0 */ POLY_FT4 polysEtherLevelDigits[6]; // digits of GameCharacter.etherLevel
    /* 0x6E0 */ POLY_FT4 polysHpString[6];
    /* 0x7D0 */ u8 unk7D0[0xA0];
    /* 0x870 */ POLY_FT4 polysMaxHpString[6];
    /* 0x960 */ u8 unk960[0xA0];
    /* 0xA00 */ POLY_FT4 polysMpString[4];
    /* 0xAA0 */ u8 unkAA0[0x50];
    /* 0xAF0 */ POLY_FT4 polysMaxMpString[4];
    /* 0xB90 */ u8 unkB90[0x50];
    /* 0xBE0 */ u_char levelStringLength;
    /* 0xBE1 */ u8 etherLevelDigitsPrimCount;
    /* 0xBE2 */ u_char hpStringLength;
    /* 0xBE3 */ u_char maxHpStringLength;
    /* 0xBE4 */ u_char mpStringLength;
    /* 0xBE5 */ u_char maxMpStringLength;
    /* 0xBE6 */ u_char renderContext;
    /* 0xBE7 */ u8 shouldRender;
    /* 0xBE8 */ u_char descriptionStringsLength;
    /* 0xBE9 */ u8 polys2D0PrimCount;
    /* 0xBEA */ u8 unkBEA[0x2];
} MenuCharacter; // Size: 0xBEC

// Character info window prims, one prim per digit and render context (allocated in misc1).
// Every prim array is indexed [digit * 2 + renderContext].
typedef struct {
    /* 0x0000 */ POLY_FT4 polysPortrait[2]; // Party member portrait, one prim per render context
    /* 0x0050 */ POLY_FT4 polysName[2]; // The portrait's character name strip, one prim per render context
    /* 0x00A0 */ POLY_FT4 polysIcons[0x28];
    /* 0x06E0 */ u8 unk6E0[0x230];
    /* 0x0910 */ POLY_FT4 polysLevel[6];
    /* 0x0A00 */ POLY_FT4 polysEtherLevelDigits[6]; // Digits of GameCharacter.etherLevel, see MenuSetCharacterLevelDigits
    /* 0x0AF0 */ POLY_FT4 polysHp[6];
    /* 0x0BE0 */ POLY_FT4 polysMaxHp[6];
    /* 0x0CD0 */ POLY_FT4 polysMp[4];
    /* 0x0D70 */ POLY_FT4 polysMaxMp[4];
    /* 0x0E10 */ POLY_FT4 polysExperienceToNextLevel[14];
    /* 0x1040 */ POLY_FT4 polysEtherExperienceToNextLevel[14];
    /* 0x1270 */ u_char renderContext;
    /* 0x1271 */ u_char levelPrimCount;
    /* 0x1272 */ u_char etherLevelDigitsPrimCount;
    /* 0x1273 */ u_char hpPrimCount;
    /* 0x1274 */ u_char maxHpPrimCount;
    /* 0x1275 */ u_char mpPrimCount;
    /* 0x1276 */ u_char maxMpPrimCount;
    /* 0x1277 */ u_char experienceToNextLevelPrimCount;
    /* 0x1278 */ u_char etherExperienceToNextLevelPrimCount;
    /* 0x1279 */ u_char iconsPrimCount;
    /* 0x127A */ u8 _pad127A[0x2];
} MenuCharacterWindow; // Size: 0x127C

typedef struct {
    /* 0x0   */ POLY_FT4 polysWindowBorderCorners[8];
    /* 0x140 */ POLY_FT4 polysWindowBorderTop[4]; // First 2 = 1st half, Second 2 = 2nd half
    /* 0x1E0 */ POLY_FT4 polysWindowBorderBottom[4]; // First 2 = 1st half, Second 2 = 2nd half
    /* 0x280 */ POLY_FT4 polysWindowBorderLeft[4]; // First 2 = 1st half, Second 2 = 2nd half
    /* 0x320 */ POLY_FT4 polysWindowBorderRight[4]; // First 2 = 1st half, Second 2 = 2nd half
    /* 0x3C0 */ POLY_FT4 polysScrollBarEmpty[2];
    /* 0x410 */ POLY_FT4 polysScrollBarEnds[4];
    /* 0x4B0 */ POLY_G4 polysBackground[2];
    /* 0x4F8 */ DR_MODE drawModes[2];
    /* 0x510 */ SVECTOR vertsWindowBorderCorners[16];
    /* 0x590 */ SVECTOR vertsWindowBorderTop1[4]; // First half of top border
    /* 0x5B0 */ SVECTOR vertsWindowBorderTop2[4]; // Second half of top border
    /* 0x5D0 */ SVECTOR vertsWindowBorderBottom1[4]; // First half of bottom border
    /* 0x5F0 */ SVECTOR vertsWindowBorderBottom2[4]; // Second half of bottom border
    /* 0x610 */ SVECTOR vertsWindowBorderLeft1[4]; // First half of left border
    /* 0x630 */ SVECTOR vertsWindowBorderLeft2[4]; // Second half of left border
    /* 0x650 */ SVECTOR vertsWindowBorderRight1[4]; // First half of right border
    /* 0x670 */ SVECTOR vertsWindowBorderRight2[4]; // Second half of right border
    /* 0x690 */ SVECTOR vertsBackground[4];
    /* 0x6B0 */ SVECTOR vertsScrollBarEmpty[4];
    /* 0x6D0 */ SVECTOR vertsScrollBarEnds[8];
    /* 0x710 */ s32 borderPrimCount;
    /* 0x714 */ s32 useDefaultMatrix; // If 0, use default transform matrix when rendering
    /* 0x718 */ int zIndex;
    /* 0x71C */ u_char renderContext;
    /* 0x71D */ u_char hasScrollBar;
    /* 0x71E */ u8 _pad71E[0x2];
} MenuWindow; // Size: 0x720

typedef struct {
    /* 0x0  */  POLY_FT4 polysCursor[8];
    /* 0x140 */ u8 shouldRender[0x4]; // Should render / isActive?
    /* 0x144 */ u8 shouldUpdatePosition[0x4];
    /* 0x148 */ u8 renderContexts[0x4];
} MenuPointerCursors; // Size: 0x14C

typedef struct {
    /* 0x0  */ u_short x;
    /* 0x2  */ u_short y;
    /* 0x4  */ u_short width;
    /* 0x6  */ u_short height;
    /* 0x8  */ u_short curWidth; // Grows to width while the open animation runs
    /* 0xA  */ u_short curHeight; // Grows to height while the open animation runs
    /* 0xC  */ int zIndex;
    /* 0x10 */ u_char index;
    /* 0x11 */ u_char isOpen;
    /* 0x12 */ u_char useDefaultMatrix; // Stored for the deferred MenuSetWindow call
    /* 0x13 */ u_char hasScrollBar;
    /* 0x14 */ u8 unk14[0x4];
} MenuWindowParameters; // Size: 0x18

typedef struct {
    u_char itemIds[MAX_GEAR_SHOP_ITEMS];
} GearShopItemTableEntry;

// The shop's stock, one id table per gear part type: GearShopMenuLoadGearShopInventory copies
// them into MenuShop.gearShopItemTables[0..4], and that index is the ITEM_TYPE_GEAR_* the
// purchase code switches on.
typedef struct {
    /* 0x0  */ u_char frameIds[MAX_GEAR_SHOP_ITEMS];
    /* 0x14 */ u_char armorIds[MAX_GEAR_SHOP_ITEMS];
    /* 0x28 */ u_char engineIds[MAX_GEAR_SHOP_ITEMS];
    /* 0x3C */ u_char weaponIds[MAX_GEAR_SHOP_ITEMS];
    /* 0x50 */ u_char accessoryIds[MAX_GEAR_SHOP_ITEMS];
} GearShopDefinition; // Size: 0x64

// Shop data
typedef struct {
    /* 0x0    */ POLY_FT4 polysCharacterPortraits[9*2];
    /* 0x2D0  */ POLY_FT4 polys2D0[9*2]; // Letter 'E' (for Equip) on character portraits if item is equipped
    /* 0x5A0  */ POLY_FT4 polysExplanations[4 * 2];
    /* 0x6E0  */ POLY_FT4 unk6E0[0x24];
    /* 0xC80  */ POLY_FT4 polysGoldBefore[9 * 2];
    /* 0xF50  */ POLY_FT4 polysTotalPrice[9 * 2];
    /* 0x1220 */ POLY_FT4 polysFinalPrice[9 * 2];
    /* 0x14F0 */ POLY_FT4 polysSalesTotal[9*2];
    /* 0x17C0 */ POLY_FT4 polysGoldAmount[9*2];
    /* 0x1A90 */ POLY_FT4 unk1A90[2];
    /* 0x1AE0 */ POLY_FT4 polysGoldAfter[9 * 2];
    /* 0x1DB0 */ POLY_FT4 polysShopInventory[SHOP_MAX_ITEMS_IN_VIEW][2];
    /* 0x2030 */ POLY_FT4 unk2030[0x30];
    /* 0x27B0 */ POLY_FT4 polys27B0[9][3*2];
    /* 0x3020 */ POLY_FT4 polys3020[9][3*2];
    /* 0x3890 */ LINE_F3 linesPortraitHighlight1[9 * 2]; // Red highlight line around portraits, 1st half
    /* 0x3A40 */ LINE_F3 linesPortraitHighlight2[9 * 2]; // Red highlight line around portraits, 2nd half
    /* 0x3BF0 */ LINE_F2 lines3BF0[2]; // White line between gold amounts?
    /* 0x3C10 */ u8 unk3C10[0x20];
    /* 0x3C30 */ MenuString strItemNames[8];
    /* 0x4030 */ MenuString strItemQuantities[8];
    /* 0x4430 */ MenuString strItemDesc;
    /* 0x44B0 */ MenuString str44B0;
    /* 0x4530 */ MenuString str4530;
    /* 0x45B0 */ MenuString str45B0;
    /* 0x4630 */ void* pItemDescriptions;
    /* 0x4634 */ void* pWeaponDescriptions;
    /* 0x4638 */ void* pAccessoryDescriptions;
    /* 0x463C */ void* pGearFrameDescriptions;
    /* 0x4640 */ void* pGearEngineDescriptions;
    /* 0x4644 */ void* pAmmoDescriptions;
    /* 0x4648 */ void* pGearArmorNames;
    /* 0x464C */ void* pGearFrameNames;
    /* 0x4650 */ void* pGearEngineNames;
    /* 0x4654 */ u_char curItemQuantities[MAX_SHOP_ITEMS];
    /* 0x4684 */ u8 shouldRenderItemRows[0x8];
    /* 0x468C */ u8 inventoryPrimCounts[0x8];
    /* 0x4694 */ u8 inventoryRenderCtxs[0x8];
    /* 0x469C */ u8 shouldRenderPortraitHighlight[0x9];
    /* 0x46A5 */ u_char numPortraits;
    /* 0x46A6 */ u_char portraitsRenderCtx;
    /* 0x46A7 */ u8 shouldRenderItemDesc;
    /* 0x46A8 */ u8 equipMarkRenderCtx;
    /* 0x46A9 */ u8 equipMarkPrimCount;
    /* 0x46AA */ u_char explanationsRenderCtx;
    /* 0x46AB */ u_char explanationsLen;
    /* 0x46AC */ u_char goldBeforeRenderCtx;
    /* 0x46AD */ u_char goldBeforeStrLen;
    /* 0x46AE */ u_char totalPriceRenderCtx;
    /* 0x46AF */ u_char totalPriceStrLen;
    /* 0x46B0 */ u_char goldAfterRenderCtx;
    /* 0x46B1 */ u_char goldAfterStrLen;
    /* 0x46B2 */ u8 shouldRenderPrices;
    /* 0x46B3 */ u_char finalPriceRenderCtx;
    /* 0x46B4 */ u_char finalPriceStrLen;
    /* 0x46B5 */ u8 shouldRenderStr44B0;
    /* 0x46B6 */ u8 shouldRenderStr4530;
    /* 0x46B7 */ u8 salesTotalRenderCtx;
    /* 0x46B8 */ u8 salesTotalPrimCount;
    /* 0x46B9 */ u8 shouldRenderSalesTotal;
    /* 0x46BA */ u8 goldAmountRenderCtx;
    /* 0x46BB */ u8 goldAmountPrimCount;
    /* 0x46BC */ u8 polys27B0PrimCounts[0x9];
    /* 0x46C5 */ u8 polys3020PrimCounts[0x9];
    /* 0x46CE */ u8 polys27B0RenderCtxs[0x9];
    /* 0x46D7 */ u8 polys3020RenderCtxs[0x9];
    /* 0x46E0 */ u16 previousTotalAttacks[0x10];
    /* 0x4700 */ u16 previousTotalDefenses[0x10];
    // /* 0x4720 */ u_char gearShopItemTables[5 * 20]; // Frames, armor, engines, weapons, parts. Not necessarily in that order.
    /* 0x4720 */ GearShopItemTableEntry gearShopItemTables[5]; // Frames, armor, engines, weapons, parts. Not necessarily in that order.
    /* 0x4784 */ u8 unk4784;
    /* 0x4785 */ u8 shouldRenderStr45B0;
    /* 0x4786 */ u8 unk4786[0x2];
} MenuShop; // Size: 0x4788

typedef struct {
    /* 0x0  */ POLY_FT4 polys[2];
    /* 0x50 */ SVECTOR vertices[4];
    /* 0x70 */ u_char renderContext;
    /* 0x71 */ u8 unk71[0x3];
} MenuScrollBarHandle; // Size: 0x74

typedef struct {
    /* 0x000 */ POLY_FT4 polys[8]; // L1 / R1 Red Arrow polys
    /* 0x140 */ SVECTOR vertices[16]; // Vertices for ^
    /* 0x1C0 */ u_char renderContext;
    /* 0x1C1 */ u8 unk1C1[3];
} MenuShoulderButtonUi; /* size: 0x1C4 */

typedef struct {
    /* 0x0  */ POLY_FT4 polys[2];
    /* 0x50 */ SVECTOR vertices[4];
    /* 0x70 */ int curAnimFrame;
    /* 0x74 */ u_char animFrameDuration;
    /* 0x75 */ u_char renderContext;
    /* 0x76 */ u8 unk76;
    /* 0x77 */ u8 unk77;
} MenuArrowCursor; // Size: 0x78

typedef struct {
    /* 0x00 */ void* pModelSource; // Archive entry loaded next to pModelArchive, handed to LibGearCreateModel as its ModelSource
    /* 0x04 */ void* pModelArchive; // Archive entry loaded next to pModelSource, handed to LibGearCreateModel as its ModelArchive
    /* 0x08 */ SVECTOR position; // Becomes the gear model skeleton's translation when the model is created
    /* 0x10 */ u16 unk10;
    /* 0x12 */ s8 isModelCreated; // Set by GearShopMenuCreateGearModel, cleared before LibGearFreeModel
    /* 0x13 */ u8 unk13;
} SystemMenuArchiveData; /* size: 0x14 */

// Play time display prims, allocated in misc1: 11 slots of one prim per render context.
typedef struct {
    /* 0x000 */ POLY_FT4 polys[11][2];
    /* 0x370 */ u_char renderContext;
    /* 0x371 */ u8 _pad371[0x3];
} MenuPlayTimeDigits; // Size: 0x374

// A character window's open/close tween state.
typedef struct {
    /* 0x00 */ s32 startX; // the window's x at offsetX == 0
    /* 0x04 */ s32 endX; // where the tween stops
    /* 0x08 */ s32 startY;
    /* 0x0C */ s32 endY;
    /* 0x10 */ s32 stepX; // added to offsetX per step, in 8.8 fixed point
    /* 0x14 */ s32 stepY;
    /* 0x18 */ s32 offsetX; // x offset from startX, in 8.8 fixed point
    /* 0x1C */ s32 offsetY; // y offset from startY, in 8.8 fixed point
    /* 0x20 */ u8 isDecreasingX; // set when endX < startX
    /* 0x21 */ u8 isDecreasingY; // set when endY < startY
    /* 0x22 */ u8 stepCount; // steps taken per update
    /* 0x23 */ u8 isComplete; // set once the offset reaches its end
} MenuWindowTween; // Size: 0x24

// The gold window's prims, g_Menu->pGoldWindow: the nine digit quads, the 'G' glyph quad and
// how many digits were built.
typedef struct {
    /* 0x000 */ POLY_FT4 digitPrims[9 * 2]; // Two per digit, one per render context
    /* 0x2D0 */ POLY_FT4 glyphPrims[2]; // One per render context
    /* 0x320 */ s32 digitPrimCount;
    /* 0x324 */ u_char renderContext;
} MenuGoldWindow; // Size: 0x328

// The memory card progress bar, g_Menu->pCardProgressBar: the bar quad and its two captions,
// then the fill that drives the quad's width.
typedef struct {
    /* 0x000 */ POLY_F4 quads[2]; // The bar quad, one per render context
    /* 0x030 */ POLY_FT4 captionGlyphs[12][2]; // A twelve glyph string, one prim per render context
    /* 0x3F0 */ POLY_FT4 blinkingGlyphs[2][2]; // A two glyph string
    /* 0x490 */ u8 unk490[0x320];
    /* 0x7B0 */ s32 fillWidth; // Grows by fillStep per frame while filling, wraps past 0x100
    /* 0x7B4 */ s32 fillStep;
    /* 0x7B8 */ u_char renderContext; // Picks this frame's prim out of every pair above
    /* 0x7B9 */ u8 pad7B9[3];
} MenuCardProgressBar; // Size: 0x7BC

#define MENU_EQUIPMENT_ROW_COUNT 5 // rows of the character panel; the two gear panels draw 4
#define MENU_STAT_VALUE_COUNT 9 // entries of MenuDressingRoom.statValues

// The equipment panel, g_Menu->pEquipmentPanel: one string per equipment row, the stat values
// before the change being tried, and the ids the rows draw the name of.
typedef struct {
    /* 0x000 */ MenuString strings[MENU_EQUIPMENT_ROW_COUNT];
    /* 0x280 */ u16 statValues[MENU_STAT_VALUE_COUNT];
    /* 0x292 */ u8 pad292[0x2];
    /* 0x294 */ u8 shouldRenderRows[MENU_EQUIPMENT_ROW_COUNT]; // Set for each row MenuBuildEquipmentRows drew
    /* 0x299 */ u_char renderContext; // The context the row prims were built for
    /* 0x29A */ u8 pad29A[0x2];
    /* 0x29C */ u8 weaponIds[MENU_EQUIPMENT_ROW_COUNT];
    /* 0x2A1 */ u8 extraWeaponIds[MENU_EQUIPMENT_ROW_COUNT];
    /* 0x2A6 */ u8 accessoryIds[MENU_EQUIPMENT_ROW_COUNT];
    /* 0x2AB */ u8 pad2AB;
} MenuEquipmentPanel; // Size: 0x2AC

// SystemMenu.cardOperation: what the memory card screen is doing
#define MENU_CARD_OPERATION_NO_CARD 0 // neither slot has a card
#define MENU_CARD_OPERATION_IDLE 1
#define MENU_CARD_OPERATION_LOAD 2
#define MENU_CARD_OPERATION_SAVE 3
#define MENU_CARD_OPERATION_COPY 6
#define MENU_CARD_OPERATION_ERASE 7

typedef struct {
    /* 0x0    */ MenuWindowTween windowTweens[MENU_CHARACTER_WINDOW_COUNT];
    /* 0x6C   */ GfxEnvironment gfxEnvs[2];
    /* 0x1D4  */ GfxEnvironment* pGfxEnv;
    /* 0x1D8  */ SVECTOR rotation;
    /* 0x1E0  */ VECTOR translation;
    /* 0x1F0  */ MATRIX matTransform;
    /* 0x210  */ u8 unk210[0x8];
    /* 0x218  */ SVECTOR modelRotation;
    /* 0x220  */ VECTOR cameraPosition;
    /* 0x230  */ MATRIX modelMatrix;
    /* 0x250  */ u8 unk250[0x48];
    /* 0x298  */ MATRIX viewMatrix; // Gear model view matrix, handed to LibGearRenderFrame beside modelMatrix and used as LibGearRenderModelWithEffects's pViewMatrix
    /* 0x2B8  */ MATRIX colorMatrix; // Gear model colour matrix, handed to SetColorMatrix through g_LibGearColorMatrix
    /* 0x2D8  */ u32 idleFrameCount;
    /* 0x2DC  */ MenuResourceDirectory *resources;
    /* 0x2E0  */ void* pStringBank; // Decompressed string bank, indexes through GetStringEntry
    /* 0x2E4  */ SoundFile* pSoundFile; // Pointer to SEDS file
    /* 0x2E8  */ undefined32 unk2E8;
    /* 0x2EC  */ s32 playTimeDigitIds[7]; // Texture ids of the play time digits
    /* 0x308  */ int renderContext;
    /* 0x30C  */ u_char availableCharacters[MENU_AVAILABLE_CHARACTER_COUNT];
    /* 0x31C  */ u_char digits[0x9]; // Buffer for numbers parsed into a string
    /* 0x325  */ u_char input;
    /* 0x326  */ u8 cardCheckTimer; // Frames until the card slots are polled again
    /* 0x327  */ u_char shouldDrawMenu;
    /* 0x328  */ u8 unk328;
    /* 0x329  */ u_char transitionEffectState;
    /* 0x32A  */ u8 soundEffectsEnabled; // Sound effects enabled?
    /* 0x32B  */ u8 availableCharacterCount; // Party slots holding an available character, built in MenuBuildAvailableCharacters
    /* 0x32C  */ MenuCardData* pCardData;
    /* 0x330  */ MenuDressingRoom* pDressingRoom;
    /* 0x334  */ u8 cardOperation; // MENU_CARD_OPERATION_*; written but never read
    /* 0x335  */ u8 unk335;
    /* 0x336  */ u_char mainMenuChoice;
    /* 0x337  */ u_char mainMenuPrevChoice;
    /* 0x338  */ u_char subMenuChoice;
    /* 0x339  */ u_char subMenuPrevChoice;
    /* 0x33A  */ u_char subMenuNumChoices;
    /* 0x33B  */ u8 gearCharacterCount; // Party slots whose character has a gear, built in MenuBuildAvailableCharacters
    /* 0x33C */ MenuManager* pManager;
    /* 0x340  */ MenuGoldWindow* pGoldWindow;
    /* 0x344  */ MenuPlayTimeDigits* pPlayTimeDigits;
    /* 0x348  */ MenuSelectionCursorPrims* pCursorPrims; // Selection cursor prims and the shading behind them
    /* 0x34C  */ MenuPrimBuffer* pPrimBuffer; // Scratch prim buffer, see MenuAllocatePrimBuffer
    /* 0x350  */ MenuSelectionMenu* pSelectionMenu;
    /* 0x354  */ MenuSubMenuPrims* pSubmenuPrims; // Submenu option cursor and text prims
    /* 0x358  */ MenuGearWindowPrims* pGearWindowPrims;
    /* 0x35C  */ MenuStatPrims* pStatPrims; // Stat table prims
    /* 0x360  */ MenuEquipmentPanel* pEquipmentPanel; // Stat values and the equipped weapon/accessory ids being edited
    /* 0x364  */ MenuWindow* windows[MENU_MAX_NUM_WINDOWS];
    /* 0x380  */ MenuWindowParameters* windowParameters[MENU_MAX_NUM_WINDOWS];
    /* 0x39C  */ MenuCharacterWindow* characterWindows[MENU_CHARACTER_WINDOW_COUNT];
    /* 0x3A8  */ MenuCellPrimBlock* pCellPrimBlocks[32]; // One prim block per character cell, see MenuCreateCellPrimBlocks
    /* 0x428  */ MenuPointerCursors* pCursors;
    /* 0x42C  */ MenuItemRows* pItemRows; // Item name and quantity rows
    /* 0x430  */ MenuAbilityPanel* pAbilityPanel;
    /* 0x434  */ MenuEquipList* pEquipList;
    /* 0x438  */ MenuDressingRoomRowBlock* pCommandPanel;
    /* 0x43C  */ MenuScrollBarHandle* pScrollHandle;
    /* 0x440  */ MenuShoulderButtonUi* pShoulderButtonUi;
    /* 0x444  */ MenuArrowCursor* arrowCursors[MENU_MAX_NUM_ARROW_CURSORS];
    /* 0x44C  */ MenuCardProgressBar* pCardProgressBar; // Allocated in MenuSetCardProgressBarState
    /* 0x450  */ MenuShop* pShop;
    /* 0x454  */ MenuGearStatusPanel* pGearStatusPanel;
    /* 0x458  */ SystemMenuArchiveData *pGearModelArchiveData[2]; // Per gear-model slot: its two archive files, load position and isModelCreated
    /* 0x460  */ u8 unk460[0x8];
    /* 0x468  */ u8 unk468;
    /* 0x469  */ u8 unk469;
    /* 0x46A  */ u8 unk46A;
    /* 0x46B  */ u8 unk46B;

    // Window borders
    /* 0x46C  */ u32 texCount0;
    /* 0x470  */ s32 texPage0;
    /* 0x474  */ s32 clutX0;
    /* 0x478  */ s32 clutY0;
    /* 0x47C  */ s32 texPageX0;
    /* 0x480  */ s32 texPageY0;
    /* 0x484  */ u32 texCount1;
    /* 0x488  */ s32 texPage1;
    /* 0x48C  */ s32 clutX1;
    /* 0x490  */ s32 clutY1;
    /* 0x494  */ s32 texPageX1;
    /* 0x498  */ s32 texPageY1;
    /* 0x49C  */ u32 texCount2;
    /* 0x4A0  */ s32 texPage2;
    /* 0x4A4  */ s32 clutX2;
    /* 0x4A8  */ s32 clutY2;
    /* 0x4AC  */ s32 texPageX2;
    /* 0x4B0  */ s32 texPageY2;
    /* 0x4B4  */ u32 texCount3;
    /* 0x4B8  */ s32 texPage3;
    /* 0x4BC  */ s32 clutX3;
    /* 0x4C0  */ s32 clutY3;
    /* 0x4C4  */ s32 texPageX3;
    /* 0x4C8  */ s32 texPageY3;

    /* 0x4CC  */ s32 characterCellFrame; // Indexes the 6-entry colour table stepped every 15 frames
    /* 0x4D0  */ s32 characterCellTimer; // Frames spent on the current characterCellFrame
    /* 0x4D4  */ s32 characterCellShade; // Written to every colour channel of the character cell prims
    /* 0x4D8  */ u8 cardSlotState; // 0 off, 1 set while the card slots are read, 2 slot list ready
    /* 0x4D9  */ u8 characterCellShadeReversing;
    /* 0x4DA  */ u8 unk4DA[0x2];
    /* 0x4DC  */ u_char characterSlot; // Party slot the dressing room / item cursor sits on
    /* 0x4DD  */ u8 unk4DD[0x3];
    /* 0x4E0  */ MenuString titleStrings[4]; // The current menu screen's titles, uploaded with its title string ids
    /* 0x6E0  */ MenuString optionStrings[8]; // Option strings of the current screen
    /* 0xAE0  */ MenuString subMenuChoiceStrings[6];
    /* 0xDE0  */ MenuString choiceStrings[6];
    // Three arrays of MenuString-shaped sprite records (0x80 each)
    /* 0x10E0 */ MenuString itemRowStrings[8]; // One string per inventory/item-list row, see g_MenuItemRowStringIds
    /* 0x14E0 */ MenuString characterRowStrings[6]; // One string per character panel row, see g_MenuCharacterRowStringIds
    /* 0x17E0 */ MenuString commandHeadingStrings[2];
    /* 0x18E0 */ MenuString gearChoiceStrings[6];
    /* 0x1BE0 */ MenuString soundModeStrings[4];
    /* 0x1DE0 */ MenuString* modalStrings[4];
    /* 0x1DF0 */ MenuCharacter* benchedCharacters[MAX_BENCHED_PARTY_MEMBERS];
    /* 0x1E08 */ MenuCharacter* currentCharacters[MAX_PARTY_MEMBERS];
    /* 0x1E14 */ u8 characterIds[MAX_GAME_CHARACTERS]; // Character id per party slot, 0xFF = empty
    /* 0x1E1F */ u8 unk1E1F;
    /* 0x1E20 */ MenuUnusedBuffer* pUnusedBuffer; // the shops allocate, clear and free it; nothing else touches it
    /* 0x1E24 */ void* pNameEntryTable; // name_entry: NameEntryTable while it is read
    /* 0x1E28 */ u8 nameEntryIds[3]; // g_GameState.strings indices name_entry's name entry screen writes
    /* 0x1E2B */ u8 unk1E2B;
    /* 0x1E2C */ void* pShopEntries;
    /* 0x1E30 */ u_char shopItemIDs[MAX_SHOP_ITEMS];
    /* 0x1E60 */ u_char shopItemTypes[MAX_SHOP_ITEMS];
    /* 0x1E90 */ GearShopDefinition* pGearShopEntries; // Array of GearShopDefinition
    /* 0x1E94 */ u8 debuggerEnabled;
    // Decompiling `MenuProcessControllerInput` worked better if this field is
    // volatile.  If you need to remove `volatile`, you can insert a temporary
    // variable instead as done here: https://decomp.me/scratch/xsigV
    /* 0x1E95 */ volatile u8 debuggerPage;
    /* 0x1E96 */ u8 unk1E96[2];
} SystemMenu; // Size: 0x1E98

extern SystemMenu* g_Menu;
extern u8 g_MenuDebugEnabled;

extern void MenuMain(void);

extern u_long* g_MenuGfxEnvOtBuffer0[2];
extern u8 g_MenuOverlayIndex; // Index of the menu overlay the menu was entered with
// Values of g_MenuOverlayIndex: which entry point MenuExecute runs (the field request codes)
#define MENU_OVERLAY_MAIN 0
#define MENU_OVERLAY_MEMBER_CHANGE 1
#define MENU_OVERLAY_LOAD_GAME 2 // the main menu overlay, loading a save
#define MENU_OVERLAY_NAME_ENTRY 3
#define MENU_OVERLAY_SHOP 4
#define MENU_OVERLAY_GEAR_SHOP 5
#define MENU_OVERLAY_DISC_CHANGE 6 // the main menu overlay, asking for the other disc
#define MENU_OVERLAY_COUNT 7
// File of ARCHIVE_DIR_MENUS holding the menus' shared resources
#define MENU_ARCHIVE_RESOURCES 1
// Files of the menus directory the overlays load themselves
#define MENU_ARCHIVE_SHOP_DATA 2
#define MENU_ARCHIVE_DEBUG_SEDS 5 // the sound effects, when the menu runs under the debugger
// Bytes of each character's portrait TIM in the menu resources
#define MENU_CHARACTER_TIM_SIZE 0xB20
// Entries of the resource archive an overlay loads, in the pointer table it decompresses from
#define MENU_RES_ICON_TIM 1
#define MENU_RES_TEXTURES 2
#define MENU_RES_TEXTURE_TABLE 3
#define MENU_RES_STRING_BANK 4
// Bytes of the image buffer of the title strings and of a modal window's strings
#define MENU_TITLE_STRING_IMAGE_BUFFER_SIZE 0x38E
#define MENU_MODAL_STRING_IMAGE_BUFFER_SIZE 0x5CA
// The shops' confirmation window, and the frames a modal message stays up
#define MENU_CONFIRMATION_WINDOW_INDEX 4
#define MENU_MODAL_TIMEOUT_FRAMES 60
// Width of the shade behind the cursor in a shop's submenu
#define MENU_SUBMENU_CURSOR_SHADE_WIDTH 0x4C
// MenuManager.finalPriceRenderState values
#define MENU_FINAL_PRICE_OFF 0
#define MENU_FINAL_PRICE_DRAWN 1
#define MENU_FINAL_PRICE_BUILT 2
// Character portraits a shop can show
#define MENU_SHOP_PORTRAIT_COUNT 9
// Bit of a string's attribute byte: drawn solid, else semi-transparent; the rest is its palette
#define MENU_STRING_ATTR_SOLID 0x80
// Weapon conditionKind that turns the record's low bits into equipment flags
#define MENU_WEAPON_CONDITION_EQUIP_FLAGS 100
// r0/g0/b0 of a disabled and an enabled selection menu prim
#define MENU_SELECTION_TINT_DISABLED 0x20
#define MENU_SELECTION_TINT_NORMAL 0x80
// MenuShopItem.displayFlags
#define MENU_ITEM_DISPLAY_SHADED 0x80
#define MENU_ITEM_DISPLAY_UNSHADED_IN_SHOP 0x20
#define MENU_ITEM_DISPLAY_HIDDEN_FROM_SELL 0x10
// MenuShopItem.flags: using the item picks among, or applies to, the whole party
#define MENU_ITEM_FLAG_WHOLE_PARTY 0x1
// The texture page word's semi-transparency rate bits for an additive blend
#define MENU_TPAGE_ABR_ADD 0x20
// The InitializePointerCursors modes
#define MENU_CURSORS_FOLLOW 0 // every cursor, shown and moving to its position
#define MENU_CURSORS_NONE 1   // allocated only
#define MENU_CURSORS_HIDDEN 2 // every cursor built, not shown
#define MENU_CURSORS_SINGLE 3 // one cursor, shown
extern void* g_MenuResourcesFile;
extern u8 g_MenuSavedMainMenuChoice;

// Confirmation window choices
#define MENU_CHOICE_NO 0
#define MENU_CHOICE_YES 1
// Selection modes
#define MENU_AUTO_ADVANCE 0
#define MENU_MANUAL_CHOICE 0xFF
// Controller START: the MENU_INPUT_* group has no name for it
#define MENU_INPUT_START 0xB

// Menu screen size in pixels
#define MENU_SCREEN_WIDTH 320
#define MENU_SCREEN_HEIGHT 224
#define MENU_SCREEN_CENTER_X (MENU_SCREEN_WIDTH / 2)
#define MENU_SCREEN_CENTER_Y (MENU_SCREEN_HEIGHT / 2)
// Pixels a window grows by per frame while its opening tween runs
#define MENU_WINDOW_OPEN_STEP 0x20

// Font glyph codes SystemDecodeGlyphCodesN turns into texture tiles: '0'..'9' start at
// MENU_GLYPH_DIGIT_0, and a digit cell that holds no digit is drawn as the blank glyph
#define MENU_GLYPH_DIGIT_0 0x10
#define MENU_GLYPH_BLANK 0xC3

// The largest value of a percentage stat (hit and evade)
#define MENU_STAT_PERCENT_MAX 99
// Gear panel numbers: hp/maxHp are 32-bit and drawn in five digit cells, fuel/maxFuel
// are 16-bit and drawn in four
#define MENU_GEAR_HP_DIGIT_COUNT 5
#define MENU_GEAR_FUEL_DIGIT_COUNT 4
// Digits drawn of each of a save slot's two stats: MenuParseNumberToDigits leaves the
// value in the tail of g_Menu->digits, any leading digit marked MENU_DIGIT_NONE
#define MENU_SLOT_STAT_DIGIT_COUNT 3
// Where those digits start in g_Menu->digits
#define MENU_SLOT_STAT_DIGIT_START (MENU_MAX_DIGITS - MENU_SLOT_STAT_DIGIT_COUNT)

// Where each right-aligned number of those widths starts in g_Menu->digits
#define MENU_HP_DIGIT_START (MENU_MAX_DIGITS - MENU_HP_DIGIT_COUNT)
#define MENU_MP_DIGIT_START (MENU_MAX_DIGITS - MENU_MP_DIGIT_COUNT)
#define MENU_LEVEL_DIGIT_START (MENU_MAX_DIGITS - MENU_LEVEL_DIGIT_COUNT)
#define MENU_GEAR_HP_DIGIT_START (MENU_MAX_DIGITS - MENU_GEAR_HP_DIGIT_COUNT)
#define MENU_EXPERIENCE_TO_NEXT_LEVEL_DIGIT_START (MENU_MAX_DIGITS - MENU_EXPERIENCE_TO_NEXT_LEVEL_DIGIT_COUNT)

// MenuManager.shouldRenderPanel[] indices
#define MENU_PANEL_ABILITY 0
#define MENU_PANEL_EQUIPMENT 1
#define MENU_PANEL_EQUIP_LIST 2
#define MENU_PANEL_COMMAND 3
// MenuManager.isPanelActive[] indices of the panels the menu overlay builds on demand
#define MENU_ACTIVE_PANEL_SHOULDER_BUTTONS 4
#define MENU_ACTIVE_PANEL_CARD_SLOTS 5
// MenuManager.cardProgressBarState
#define MENU_CARD_PROGRESS_OFF 0
#define MENU_CARD_PROGRESS_FILLING 1
#define MENU_CARD_PROGRESS_FULL 2
// The icon display flag of a card save header: how many icon frames it has
#define MENU_CARD_ICON_ONE_FRAME 0x11
#define MENU_CARD_ICON_TWO_FRAMES 0x12
#define MENU_CARD_ICON_THREE_FRAMES 0x13

// The six values a texture metadata table holds per texture
#define FIELD_TEX_COUNT(_i) (((_i) * 6) + 0)
#define FIELD_TEX_PAGE(_i)  (((_i) * 6) + 1)
#define FIELD_CLUT_X(_i)    (((_i) * 6) + 2)
#define FIELD_CLUT_Y(_i)    (((_i) * 6) + 3)
#define FIELD_TPAGE_X(_i)   (((_i) * 6) + 4)
#define FIELD_TPAGE_Y(_i)   (((_i) * 6) + 5)

#endif