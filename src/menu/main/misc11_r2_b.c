#include "common.h"

#include "menu/prim_buffer.h"
#include "menu/save_slot.h"
#include "system/menu.h"


// Digits MenuDrawSlotResourceSprites draws of each of the two slot stats it
// formats: MenuParseNumberToDigits leaves the value in the tail of
// g_Menu->digits, any leading digit marked MENU_DIGIT_NONE.
#define MENU_SLOT_STAT_DIGIT_COUNT 3
// Where those digits start in g_Menu->digits.
#define MENU_SLOT_STAT_DIGIT_START (MENU_MAX_DIGITS - MENU_SLOT_STAT_DIGIT_COUNT)

s32 func_8002675C(MenuResourceDirectory* pDir, u32 index, POLY_FT4* pPrims, s32 context, s32 x, s32 y, s32 scale);
void MenuParseNumberToDigits(u32 number);

extern u32 g_MenuSlotDigitX;
extern u32 g_MenuSlotDigitY;

#define SLOT_PRIMS (((MenuPrimBuffer*)g_Menu->pPrimBuffer)->slots[slot])

// Draws a party slot's level; the second stat (unk19) is parsed but none of its digits are drawn.
void MenuDrawSlotResourceSprites(u8 slot, MenuSaveSlot* pSave) {
    s32 i;

    MenuParseNumberToDigits(pSave->level[slot]);
    SLOT_PRIMS.statCount0 = 0;
    for (i = 0; i < MENU_SLOT_STAT_DIGIT_COUNT; i++) {
        if (g_Menu->digits[MENU_SLOT_STAT_DIGIT_START + i] != MENU_DIGIT_NONE) {
            SLOT_PRIMS.statCount0 += func_8002675C(
                g_Menu->resources, g_Menu->digits[MENU_SLOT_STAT_DIGIT_START + i],
                SLOT_PRIMS.statGlyphs0[SLOT_PRIMS.statCount0],
                g_Menu->renderContext, slot * 0x50 + g_MenuSlotDigitX + i * MENU_DIGIT_SPACING,
                g_MenuSlotDigitY, 0x1000);
        }
    }
    MenuParseNumberToDigits(pSave->unk19[slot]);
    SLOT_PRIMS.statCount1 = 0;
}
