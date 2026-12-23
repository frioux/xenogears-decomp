#include "common.h"
#include "system/menu.h"
#include "system/controller.h"
#include "system/archive.h"
#include "system/graphics.h"
#include "system/debug.h"
#include "system/sound.h"
#include "libgear/main.h"
#include "system/memory.h"
#include "psyq/libetc.h"
#include "system/kernel.h"

#include "gear_shop/gear_shop.h"
#include "psyq/libsn.h"
#include "psyq/rand.h"
#include "system/string.h"

// Defined with u16 x, y, scale and u8 mirror flags; no caller here masks them
extern s32 MenuResourceBuildMirroredPolys(MenuResourceDirectory* pDir, u32 index, POLY_FT4* pPrims, s32 context, s32 x, s32 y, s32 scale, s32 mirrorX, s32 mirrorY);

// Options of the Tune up / Buy / Sell / Exit menu, i.e. the range mainMenuChoice runs over
#define MENU_GEAR_SHOP_MAIN_MENU_COUNT 4
// mainMenuPrevChoice while no option has been selected yet
// Pixels a window grows by per frame while its opening tween runs
#define MENU_WINDOW_OPEN_STEP 0x20
// Frames a modal dialog that is not a yes/no prompt waits for a keypress (1 second)
#define MENU_MODAL_TIMEOUT_FRAMES 60
// Available characters needed before the shoulder button UI is shown
#define MENU_SHOULDER_BUTTON_MIN_CHARACTERS 2
// Cursor shade width while a submenu option is being chosen, MENU_CURSOR_SHADE_WIDTH otherwise
#define MENU_SUBMENU_CURSOR_SHADE_WIDTH 0x4C
// Character flag bits the gear shop lists characters from; one bit per character id
#define MENU_GEAR_SHOP_CHARACTER_FLAG_MASK 0x77F
// One character's portrait TIM block in the decompressed portrait archive
#define MENU_CHARACTER_TIM_SIZE 0xB20
// Entries of g_GearShopSubmenuTextureIds / g_GearShopSubmenuTextTextureIds one main-menu option owns
#define MENU_SUBMENU_TEXTURE_STRIDE 8
// g_Menu->windows[] slot of the modal confirmation dialog
#define MENU_CONFIRMATION_WINDOW_INDEX 4
// Menu screen size, and the offset GearShopMenuSetQuadVertices subtracts to make a vertex
// relative to the centre of the screen
#define MENU_SCREEN_WIDTH 320
#define MENU_SCREEN_HEIGHT 224
#define MENU_SCREEN_CENTER_X (MENU_SCREEN_WIDTH / 2)
#define MENU_SCREEN_CENTER_Y (MENU_SCREEN_HEIGHT / 2)
// MenuManager.finalPriceRenderState values
#define MENU_FINAL_PRICE_OFF 0
#define MENU_FINAL_PRICE_DRAWN 1
#define MENU_FINAL_PRICE_BUILT 2
// MenuManager.mainMenuChoice value of the option that opens the buy submenu
#define MENU_MAIN_CHOICE_BUY 2


/*
 * this function doesn't seem to get called by anything, possibly dead code?
 */
u16 GearShopMenuRandomRange(u16 min, u16 max) {
    s32 delta;
    s32 result;

    if(min != 0xffff) {
        result = 0;
        if(max != 0) {
            if(min == max) {
                return min;
            }
            delta = max - min;
            if (delta <= 0xFFFE) {
                return min + ((u16)rand() % (delta+1));
            }
            result = (u16)rand();
            return result;
        }
    } else {
        result = 0xffff;
    }

    return result;
}

void GearShopMenuSetPolyFT4Rect(POLY_FT4* pPoly, short x, short y, u_char u, u_char v, short width, short height) {
    setXY4(
        pPoly,
        x,         y,
        x + width, y,
        x,         y + height,
        x + width, y + height
    );

    setUV4(
        pPoly,
        u,         v,
        u + width, v,
        u,         v + height,
        u + width, v + height
    );
}

u_short GearShopMenuIsCharacterFlagSet(u_short value, u_char maskIndex) {
    return g_GearShopCharacterBitMasks[maskIndex] & value;
}

u_short GearShopMenuGetCharacterBitMask(int index) {
    return g_GearShopCharacterBitMasks[index & 0xFF];
}

s32 GearShopMenuGetGearEquipFlags(u8 count) {
    return g_gearShopGearEquipFlags[count];
}

s32 GearShopMenuGearCanEquip(s32 equipFlags, u8 gearId) {
    return equipFlags & g_gearShopGearEquipFlags[gearId];
}

void GearShopMenuParseNumberToDigits(u_int amount) {
    int i;
    u_int place = 100000000;

    for(i = 0; i < MENU_MAX_DIGITS; i++) {
        g_Menu->digits[i] = amount / place;
        amount = amount % place;
        place /= 10;
    }

    for(i = 1; i < MENU_MAX_DIGITS; i++) {
        if(g_Menu->digits[i] == 0) {
            g_Menu->digits[i-1] = MENU_DIGIT_NONE;
        } else {
            if(g_Menu->digits[i-1] == 0) {
                g_Menu->digits[i-1] = MENU_DIGIT_NONE;
            }
            break;
        }
    }
}

/**
 * Manages the memory allocation for MenuCardData in the system menu (g_Menu).
 *
 * @param isInitialization determines action taken; valid values are either MENU_DATA_INITIALIZE or MENU_DATA_FREE
 */
void GearShopMenuCardDataManager(u_char isInitialization) {
    if (isInitialization) {
        g_Menu->pCardData = HeapAlloc(sizeof(MenuCardData), 0);
        bzero(g_Menu->pCardData, sizeof(MenuCardData));
        return;
    }
    HeapFree(g_Menu->pCardData);
}

void GearShopMenuManagerManager(u_char isInitialization) {
    if (isInitialization) {
        g_Menu->pManager = HeapAlloc(sizeof(MenuManager), 0);
        bzero(g_Menu->pManager, sizeof(MenuManager));
        return;
    }
    HeapFree(g_Menu->pManager);
}

void GearShopMenuSelectionMenuManager(u_char isInitialization) {
    if (isInitialization) {
        g_Menu->pSelectionMenu = HeapAlloc(sizeof(MenuSelectionMenu), 0);
        bzero(g_Menu->pSelectionMenu, sizeof(MenuSelectionMenu));
        return;
    }
    HeapFree(g_Menu->pSelectionMenu);
}

void GearShopMenuSubMenuPrimsManager(u_char isInitialization) {
    if (isInitialization) {
        g_Menu->pSubmenuPrims = HeapAlloc(sizeof(MenuSubMenuPrims), 0);
        bzero(g_Menu->pSubmenuPrims, sizeof(MenuSubMenuPrims));
        return;
    }
    HeapFree(g_Menu->pSubmenuPrims);
}

void GearShopMenuDressingRoomManager(u_char isInitialization) {
    if (isInitialization) {
        g_Menu->pDressingRoom = HeapAlloc(sizeof(MenuDressingRoom), 0);
        bzero(g_Menu->pDressingRoom, sizeof(MenuDressingRoom));
        return;
    }
    HeapFree(g_Menu->pDressingRoom);
}

void GearShopMenuCursorPrimsManager(u_char isInitialization) {
    if (isInitialization) {
        g_Menu->pCursorPrims = HeapAlloc(sizeof(MenuSelectionCursorPrims), 0);
        bzero(g_Menu->pCursorPrims, sizeof(MenuSelectionCursorPrims));
        return;
    }
    HeapFree(g_Menu->pCursorPrims);
}

void GearShopMenuUnusedBufferManager(u_char isInitialization) {
    if (isInitialization) {
        g_Menu->pUnusedBuffer = HeapAlloc(sizeof(MenuUnusedBuffer), 0);
        bzero(g_Menu->pUnusedBuffer, sizeof(MenuUnusedBuffer));
        return;
    }
    HeapFree(g_Menu->pUnusedBuffer);
}

void GearShopMenuShopManager(u_char isInitialization) {
    if (isInitialization) {
        g_Menu->pShop = HeapAlloc(sizeof(MenuShop), 0);
        bzero(g_Menu->pShop, sizeof(MenuShop));
        return;
    }
    HeapFree(g_Menu->pShop);
}

void GearShopMenuGearStatusPanelManager(u_char isInitialization) {
    if (isInitialization) {
        g_Menu->pGearStatusPanel = HeapAlloc(sizeof(MenuGearStatusPanel), 0);
        bzero(g_Menu->pGearStatusPanel, sizeof(MenuGearStatusPanel));
        return;
    }
    HeapFree(g_Menu->pGearStatusPanel);
}

#define FIELD_TEX_COUNT(_i) (((_i) * 6) + 0)
#define FIELD_TEX_PAGE(_i)  (((_i) * 6) + 1)
#define FIELD_CLUT_X(_i)    (((_i) * 6) + 2)
#define FIELD_CLUT_Y(_i)    (((_i) * 6) + 3)
#define FIELD_TPAGE_X(_i)   (((_i) * 6) + 4)
#define FIELD_TPAGE_Y(_i)   (((_i) * 6) + 5)

void GearShopMenuLoadResources(void) {
    TIM_IMAGE tim;
    int metadata[18];
    SoundFile* pSoundFile;

    u32* pFileHandle;
    int i;
    u8 *pData;

    pFileHandle = g_MenuResourcesFile;
    ResolveArchiveEntryPointers(pFileHandle);
    pData = LZSSHeapDecompress((void *)pFileHandle[1], 1);
    OpenTIM((void *)pData);
    ReadTIM(&g_Menu->pCardData->tim);
    memcpy(&g_Menu->pCardData->gameSerialCode, "BISLPS-00800", sizeof("BISLPS-00800"));
    g_Menu->pCardData->saveFileMagic[0] = 0x53;
    g_Menu->pCardData->saveFileMagic[1] = 0x43;
    g_Menu->pCardData->saveIconDisplayFlag = 0x11;
    g_Menu->pCardData->saveBlockCount = 1;
    bzero(g_Menu->pCardData->saveTitle, sizeof(g_Menu->pCardData->saveTitle));

    memmove(g_Menu->pCardData->saveIconPalette, (u8* ) g_Menu->pCardData->tim.caddr, sizeof(g_Menu->pCardData->saveIconPalette));
    memmove(g_Menu->pCardData->saveIconImage, (u8* ) g_Menu->pCardData->tim.paddr, sizeof(g_Menu->pCardData->saveIconImage));
    HeapFree(pData);
    pData = LZSSHeapDecompress((void *)pFileHandle[2], 1);
    ModelLoadTextureBlock(pData);
    HeapFree(pData);
    g_Menu->resources = LZSSHeapDecompress((void *)pFileHandle[3], 0);
    g_Menu->pStringBank = LZSSHeapDecompress((void *)pFileHandle[4], 0);

    ResourceHelperGetTexCoords(g_Menu->resources, MENU_TEX_PORTRAIT_PARTY_MEMBER_1,
                               &metadata[FIELD_TEX_COUNT(0)],
                               &metadata[FIELD_TEX_PAGE(0)],
                               &metadata[FIELD_CLUT_X(0)],
                               &metadata[FIELD_CLUT_Y(0)],
                               &metadata[FIELD_TPAGE_X(0)],
                               &metadata[FIELD_TPAGE_Y(0)]);
    ResourceHelperGetTexCoords(g_Menu->resources, MENU_TEX_PORTRAIT_PARTY_MEMBER_2,
                               &metadata[FIELD_TEX_COUNT(1)],
                               &metadata[FIELD_TEX_PAGE(1)],
                               &metadata[FIELD_CLUT_X(1)],
                               &metadata[FIELD_CLUT_Y(1)],
                               &metadata[FIELD_TPAGE_X(1)],
                               &metadata[FIELD_TPAGE_Y(1)]);
    ResourceHelperGetTexCoords(g_Menu->resources, MENU_TEX_PORTRAIT_PARTY_MEMBER_3,
                               &metadata[FIELD_TEX_COUNT(2)],
                               &metadata[FIELD_TEX_PAGE(2)],
                               &metadata[FIELD_CLUT_X(2)],
                               &metadata[FIELD_CLUT_Y(2)],
                               &metadata[FIELD_TPAGE_X(2)],
                               &metadata[FIELD_TPAGE_Y(2)]);

    metadata[FIELD_TPAGE_X(1)] += 0xC;
    pData = LZSSHeapDecompress((void *)pFileHandle[5], 1);

    for(i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if(g_Menu->pManager->currentCharacterIDs[i] != CHARACTER_ID_NONE) {
            OpenTIM((void *)&pData[(g_Menu->pManager->currentCharacterIDs[i] * MENU_CHARACTER_TIM_SIZE)]);
            ReadTIM(&tim);
            tim.crect->x = metadata[FIELD_CLUT_X(i)];
            tim.crect->y = metadata[FIELD_CLUT_Y(i)];
            tim.prect->x = metadata[FIELD_TPAGE_X(i)];
            tim.prect->y = metadata[FIELD_TPAGE_Y(i)];
            LoadImage(tim.crect, tim.caddr);
            LoadImage(tim.prect, tim.paddr);
        }
    }

    DrawSync(0);
    HeapFree(pData);
    if (g_MenuDebugEnabled) {
        ArchiveSetIndex(ARCHIVE_DIR_MENUS, 2);
        pSoundFile = HeapAlloc(ArchiveDecodeAlignedSize(5U), 0U);
        g_MenuSedsFile = pSoundFile;
        ArchiveReadFileToBuffer(5, (s32) pSoundFile, 0U, 0x80U);
        ArchiveCdDataSync(0);
        ArchiveSetIndex(ARCHIVE_DIR_MENUS, 0);
        SoundAddSedsEntry(g_MenuSedsFile);
    }
    g_Menu->pSoundFile = g_MenuSedsFile;
    g_Menu->pGearShopEntries = LZSSHeapDecompress((void *)pFileHandle[8], 1);
    HeapFree(pFileHandle);
}


void GearShopMenuInitialize(void) {
    int i;
    int flags;

    g_Menu->mainMenuChoice = 4;
    g_Menu->mainMenuPrevChoice = MENU_CHOICE_NONE;
    g_Menu->cardCheckTimer = MENU_CARD_CHECK_INTERVAL_FRAMES;
    g_Menu->cardOperation = MENU_CARD_OPERATION_NO_CARD;
    g_Menu->unk335 = 0;

    flags = g_GameState.characterFlags & g_GameState.FrMask & MENU_GEAR_SHOP_CHARACTER_FLAG_MASK;

    // Filter availableCharacters by if gearId != 0xff
    for(i = 0; i < 16; i++) {
        if( GearShopMenuIsCharacterFlagSet(flags, i) > 0 && g_GameState.characters[i].gearId != GEAR_ID_NONE ) {
            g_Menu->availableCharacters[i] = TRUE;
        } else {
            g_Menu->availableCharacters[i] = FALSE;
        }
    }

    // Filter by current party
    for(i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if( g_GameState.partyMembers[i] != CHARACTER_ID_NONE && g_Menu->availableCharacters[g_GameState.partyMembers[i]]) {
            g_Menu->pManager->currentCharacterIDs[i] = g_GameState.partyMembers[i];
        } else {
            g_Menu->pManager->currentCharacterIDs[i] = CHARACTER_ID_NONE;
        }
    }

    GearShopMenuLoadResources();
}


void GearShopMenuResetRenderContext(void) {
    g_Menu->renderContext = 0;
}

void GearShopMenuSetStringPrimitives(MenuString* pMenuString, s32 index, s32 texVOffset, u8 attributes) {
    s32 tpage_offset;
    int i;
    POLY_FT4* quad;

    for (i = 0; i < MENU_RENDER_CONTEXT_COUNT; i++) {
        quad = &pMenuString->polys[i];
        tpage_offset = 0;

        SetPolyFT4(quad);
        SetSemiTrans(quad, 0);
        SetShadeTex(quad, 0);
        setRGB0(quad, 0x80, 0x80, 0x80);

        if (!attributes) {
            pMenuString->palette = (index & 1);
            setTPage(quad, 0, 0, 0x140, 0);

#define texCoordV  (((index + texVOffset) / 4) * FONT_LETTER_HEIGHT)
#define texCoordU  (((index / 2) & 1) << 7)

            setUV4(
                quad,
                texCoordU,               texCoordV,
                texCoordU + pMenuString->width, texCoordV,
                texCoordU,               texCoordV + FONT_LETTER_HEIGHT,
                texCoordU + pMenuString->width, texCoordV + FONT_LETTER_HEIGHT
            );
#undef texCoordV
#undef texCoordU
        } else {
            if (!(attributes & 0x80)) {
                tpage_offset = 0x20;
                SetSemiTrans(quad, 1);
                setRGB0(quad, tpage_offset, tpage_offset, tpage_offset);
            }

            pMenuString->palette = (attributes & 0x7F) + 0xFF;
            setTPage(quad, 0, 0, 0x180, 0x80);
            quad->tpage = tpage_offset | quad->tpage;

#define texCoordU ((index & 1) * 0x60)
#define texCoordV (((index / 2) * FONT_LETTER_HEIGHT) + texVOffset)

            setUV4(
                quad,
                texCoordU,               texCoordV,
                texCoordU + pMenuString->width, texCoordV,
                texCoordU,               texCoordV + FONT_LETTER_HEIGHT,
                texCoordU + pMenuString->width, texCoordV + FONT_LETTER_HEIGHT
            );
#undef texCoordV
#undef texCoordU
        }
        pMenuString->polys[i].clut = pMenuString->palette ? g_SystemPalette2 : g_SystemPalette1;
    }

    pMenuString->hasVertices = 0;
}

void GearShopMenuRenderStringsToVram(MenuString* pStringList, u8* pStringIdList, s32 yOffset, s32 count) {
    s32 yPos;
    s32 i;
    u32 offset;
    RECT *pRect;
    MenuString *pString;

    for (i = 0; i < count; i += 2) {
        pStringList[i].width = SystemRenderStringEntry(
            GetStringEntry(g_Menu->pStringBank, pStringIdList[i]),
            (u32*) g_Menu->titleStrings[0].pVramBuffer, 0x18, 0
        );
        pStringList[i + 1].width = SystemRenderStringEntry(
            GetStringEntry(g_Menu->pStringBank, pStringIdList[i + 1]),
            (u32*) g_Menu->titleStrings[0].pVramBuffer, 0x18, 1
        );

        pString = &pStringList[i];
        pRect = &pString->vramDest;
        setRECT(pRect,
                ((u32)(i / 2) % 2 * 32) + 0x140,
                ((i+yOffset) / 4) * FONT_LETTER_HEIGHT,
                28,
                FONT_LETTER_HEIGHT
        );
        memcpy(&pString[1].vramDest, pRect, sizeof(RECT));

        GearShopMenuSetStringPrimitives(&pStringList[i], i, yOffset, 0);
        GearShopMenuSetStringPrimitives(&pStringList[i + 1], i + 1, yOffset, 0);

        LoadImage(pRect, g_Menu->titleStrings[0].pVramBuffer);
        DrawSync(0);
    }
}

void GearShopMenuLoadTextPalette(void) {
    u32* pImg;
    RECT rect;
    u8 _unused[2];

    pImg = HeapAlloc(0x20, 0x0);
    bzero(pImg, 0x20);
    ((u16 *)pImg)[1] = 0x7fff;

    rect.x = 0;
    rect.y = 0x1C0;
    rect.w = 0x10;
    rect.h = 1;

    LoadImage(&rect, pImg);
    DrawSync(0);
    HeapFree(pImg);
}

/* initMenuGeometry() ? */
void GearShopMenuInitializeMenuStrings(void) {
    SystemTransferPaletteToVRAM(0, 0x1D1);
    g_Menu->titleStrings[0].pVramBuffer = HeapAlloc(0x38E, 0);
    GearShopMenuRenderStringsToVram(g_Menu->titleStrings, &g_MenuStringIds, 0, 4);
    GearShopMenuLoadTextPalette();
}

void GearShopMenuInitializeWindowBorders(void) {
    POLY_FT4 _unused;

    ResourceHelperGetTexCoords(
        g_Menu->resources, // resource table
        MENU_TEX_WINDOW_BORDER_TOP, // resource index
        &g_Menu->texCount0, // out parameter: length of list @ table[index]
        &g_Menu->texPage0,
        &g_Menu->clutX0,
        &g_Menu->clutY0,
        &g_Menu->texPageX0,
        &g_Menu->texPageY0);
    ResourceHelperGetTexCoords(g_Menu->resources, MENU_TEX_WINDOW_BORDER_BOTTOM, &g_Menu->texCount1, &g_Menu->texPage1, &g_Menu->clutX1, &g_Menu->clutY1, &g_Menu->texPageX1, &g_Menu->texPageY1);
    ResourceHelperGetTexCoords(g_Menu->resources, MENU_TEX_WINDOW_BORDER_LEFT, &g_Menu->texCount2, &g_Menu->texPage2, &g_Menu->clutX2, &g_Menu->clutY2, &g_Menu->texPageX2, &g_Menu->texPageY2);
    ResourceHelperGetTexCoords(g_Menu->resources, MENU_TEX_WINDOW_BORDER_RIGHT, &g_Menu->texCount3, &g_Menu->texPage3, &g_Menu->clutX3, &g_Menu->clutY3, &g_Menu->texPageX3, &g_Menu->texPageY3);
}

void GearShopMenuMovePointerCursor(s32 cursorIndex, u8 doInit) {
    MenuResourceBuildScaledPolys(g_Menu->resources, MENU_TEX_POINTER_CURSOR, g_Menu->pCursorPrims->polysPointerCursor, g_Menu->renderContext, g_SelectionCursorX[cursorIndex], g_SelectionCursorY[cursorIndex], 0x1000U);
    g_Menu->pCursorPrims->cursorRenderContext = (u8) g_Menu->renderContext;

    if (doInit) {
        setXY4(&g_Menu->pCursorPrims->polyG4s[g_Menu->renderContext],
               g_SelectionCursorX[cursorIndex] + 0x14, g_SelectionCursorY[cursorIndex] - 0x24,
               g_SelectionCursorX[cursorIndex] + (g_Menu->pCursorPrims->shadeWidth + 0x14), g_SelectionCursorY[cursorIndex] - 0x24,
               g_SelectionCursorX[cursorIndex] + 0x14, g_SelectionCursorY[cursorIndex] - 0x14,
               g_SelectionCursorX[cursorIndex] + (g_Menu->pCursorPrims->shadeWidth + 0x14), g_SelectionCursorY[cursorIndex] - 0x14
        );

        setXY3(&g_Menu->pCursorPrims->lines1[g_Menu->renderContext],
               g_SelectionCursorX[cursorIndex] + 0x14, g_SelectionCursorY[cursorIndex] - 0x24,
               g_SelectionCursorX[cursorIndex] + (g_Menu->pCursorPrims->shadeWidth + 0x14), g_SelectionCursorY[cursorIndex] - 0x24,
               g_SelectionCursorX[cursorIndex] + (g_Menu->pCursorPrims->shadeWidth + 0x14), g_SelectionCursorY[cursorIndex] - 0x14
        );

        setXY3(&g_Menu->pCursorPrims->lines2[g_Menu->renderContext],
               g_SelectionCursorX[cursorIndex] + 0x14, g_SelectionCursorY[cursorIndex] - 0x24,
               g_SelectionCursorX[cursorIndex] + 0x14, g_SelectionCursorY[cursorIndex] - 0x14,
               g_SelectionCursorX[cursorIndex] + (g_Menu->pCursorPrims->shadeWidth + 0x14), g_SelectionCursorY[cursorIndex] - 0x14
        );

        g_Menu->pCursorPrims->drawModeRenderContext = (u8) g_Menu->renderContext;
        g_Menu->pManager->unk3 = 1;
    }
}

void GearShopMenuHidePointerCursor(void) {
    g_Menu->pManager->shouldRenderPointerCursor = 0;
    g_Menu->pManager->unk3 = 0;
}

void GearShopMenuSetPolyG4Gradient(POLY_G4* pPoly, u_char red, u_char green, u_char blue) {
    SetPolyG4(pPoly);
    setRGB0(pPoly, red, green, blue);
    setRGB1(pPoly, red, green, blue);
    setRGB2(pPoly, 0, 0, 0);
    setRGB3(pPoly, 0, 0, 0);
}

void GearShopMenuInitializeCursorPrims(void) {
    int i;
    RECT rect;

    rect.y = 0;
    rect.x = 0;
    rect.h = 0x100;
    rect.w = 0x100;
    
    GearShopMenuHidePointerCursor();

    for(i = 0; i < MENU_RENDER_CONTEXT_COUNT; i++) {
        GearShopMenuSetPolyG4Gradient(&g_Menu->pCursorPrims->polyG4s[i], 0x80, 0x80, 0);
        SetSemiTrans(&g_Menu->pCursorPrims->polyG4s[i], 1);
        
        SetLineF3(&g_Menu->pCursorPrims->lines1[i]);
        setRGB0(&g_Menu->pCursorPrims->lines1[i], 0, 64, 0);

        SetLineF3(&g_Menu->pCursorPrims->lines2[i]);
        setRGB0(&g_Menu->pCursorPrims->lines2[i], 0, 64, 0);

        SetPolyF4(&g_Menu->pCursorPrims->polysDimEffect[i]);
        setXY4(&g_Menu->pCursorPrims->polysDimEffect[i],
            0,                0,
            MENU_SCREEN_WIDTH, 0,
            0,                MENU_SCREEN_HEIGHT,
            MENU_SCREEN_WIDTH, MENU_SCREEN_HEIGHT
        );
        setRGB0(&g_Menu->pCursorPrims->polysDimEffect[i], 128, 128, 128);

        SetSemiTrans(&g_Menu->pCursorPrims->polysDimEffect[i], 1);
        
        SetDrawMode(&g_Menu->pCursorPrims->drModes1[i], 0, 0, GetTPage(0, 0, 0x140, 0x80), &rect);
        SetDrawMode(&g_Menu->pCursorPrims->drawModeDimEffect[i], 0, 0, GetTPage(0, 2, 0x180, 0), &rect);
    }
}


void GearShopMenuShopDataManager(u8 mode) {
    u_int* pArchive;

    if (mode < SHOP_DATA_FREE) {
        pArchive = HeapAlloc(ArchiveDecodeAlignedSize(2), 1);
        ArchiveReadFileToBuffer(2, pArchive, 0, 0x80);
        ArchiveCdDataSync(0);
        ResolveArchiveEntryPointers(pArchive);
    }

    switch (mode) {
        case SHOP_DATA_INITIALIZE:
            g_Menu->pDressingRoom->pGearFrames = LZSSHeapDecompress(pArchive[SHOP_RES_GEAR_FRAME_DATA], 0);
            g_Menu->pDressingRoom->pGearEngines = LZSSHeapDecompress(pArchive[SHOP_RES_GEAR_ENGINE_DATA], 0);
            g_Menu->pDressingRoom->pGearArmor = LZSSHeapDecompress(pArchive[SHOP_RES_GEAR_ARMOR_DATA], 0);
            g_Menu->pDressingRoom->pGearAccessories = LZSSHeapDecompress(pArchive[SHOP_RES_GEAR_ACCESORY_DATA], 0);
            g_Menu->pDressingRoom->pGearWeapons = LZSSHeapDecompress(pArchive[SHOP_RES_GEAR_WEAPON_DATA], 0);

            // NOTE: Name of struct field is misleading here!
            // In the non-gear shop menu, this points to weapon descriptions.
            // In the gear shop menu, this points to gear accesory descriptions.
            g_Menu->pShop->pWeaponDescriptions = LZSSHeapDecompress(pArchive[SHOP_RES_GEAR_ACCESSORY_DESC], 0);

            // ^ same situation as above
            g_Menu->pShop->pAccessoryDescriptions = LZSSHeapDecompress(pArchive[SHOP_RES_GEAR_WEAPON_DESC], 0);

            g_Menu->pShop->pGearFrameDescriptions = LZSSHeapDecompress(pArchive[SHOP_RES_GEAR_FRAME_DESC], 0);
            g_Menu->pShop->pGearEngineDescriptions = LZSSHeapDecompress(pArchive[SHOP_RES_GEAR_ENGINE_DESC], 0);
            g_Menu->pShop->pAmmoDescriptions = LZSSHeapDecompress(pArchive[SHOP_RES_AMMO_DESC], 0);
            g_Menu->pShop->pGearArmorNames = LZSSHeapDecompress(pArchive[SHOP_RES_GEAR_ARMOR_NAMES], 0);
            g_Menu->pShop->pGearFrameNames = LZSSHeapDecompress(pArchive[SHOP_RES_GEAR_FRAME_NAMES], 0);
            g_Menu->pShop->pGearEngineNames = LZSSHeapDecompress(pArchive[SHOP_RES_GEAR_ENGINE_NAMES], 0);
            break;
        case SHOP_DATA_FREE:
            HeapFree(g_Menu->pDressingRoom->pGearFrames);
            HeapFree(g_Menu->pDressingRoom->pGearEngines);
            HeapFree(g_Menu->pDressingRoom->pGearArmor);
            HeapFree(g_Menu->pDressingRoom->pGearAccessories);
            HeapFree(g_Menu->pDressingRoom->pGearWeapons);
            HeapFree(g_Menu->pShop->pWeaponDescriptions);
            HeapFree(g_Menu->pShop->pAccessoryDescriptions);
            HeapFree(g_Menu->pShop->pGearFrameDescriptions);
            HeapFree(g_Menu->pShop->pGearEngineDescriptions);
            HeapFree(g_Menu->pShop->pAmmoDescriptions);
            HeapFree(g_Menu->pShop->pGearArmorNames);
            HeapFree(g_Menu->pShop->pGearFrameNames);
            HeapFree(g_Menu->pShop->pGearEngineNames);
            break;   
    }
    
    if (mode < SHOP_DATA_FREE) {
        HeapFree(pArchive);
    }
}

void GearShopMenuLoadGearShopInventory(void) {
    int i, j;
    GearShopDefinition *pShopDef;

    pShopDef = &g_Menu->pGearShopEntries[g_ShopIndex];

    g_GearShopInventoryCounts[ITEM_TYPE_GEAR_ARMOR] = 0;
    for(i = 0; i < MAX_GEAR_SHOP_ITEMS; i++) {
        g_Menu->pShop->gearShopItemTables[ITEM_TYPE_GEAR_ARMOR].itemIds[i] = pShopDef->armorIds[i];
        if(g_Menu->pShop->gearShopItemTables[ITEM_TYPE_GEAR_ARMOR].itemIds[i] != 0) {
            g_GearShopInventoryCounts[ITEM_TYPE_GEAR_ARMOR]++;
        }
    }
    i = 0;
    g_GearShopInventoryCounts[ITEM_TYPE_GEAR_FRAME] = 0;
    for(; i < MAX_GEAR_SHOP_ITEMS; i++) {
        g_Menu->pShop->gearShopItemTables[ITEM_TYPE_GEAR_FRAME].itemIds[i] = pShopDef->frameIds[i];
        if(g_Menu->pShop->gearShopItemTables[ITEM_TYPE_GEAR_FRAME].itemIds[i] != 0) {
            g_GearShopInventoryCounts[ITEM_TYPE_GEAR_FRAME]++;
        }
    }

    i = 0;
    g_GearShopInventoryCounts[ITEM_TYPE_GEAR_ENGINE] = 0;
    for(; i < MAX_GEAR_SHOP_ITEMS; i++) {
        g_Menu->pShop->gearShopItemTables[ITEM_TYPE_GEAR_ENGINE].itemIds[i] = pShopDef->engineIds[i];
        if(g_Menu->pShop->gearShopItemTables[ITEM_TYPE_GEAR_ENGINE].itemIds[i] != 0) {
            g_GearShopInventoryCounts[ITEM_TYPE_GEAR_ENGINE]++;
        }
    }

    i = 0;
    g_GearShopInventoryCounts[ITEM_TYPE_GEAR_ACCESSORY] = 0;
    for(; i < MAX_GEAR_SHOP_ITEMS; i++) {
        g_Menu->pShop->gearShopItemTables[ITEM_TYPE_GEAR_ACCESSORY].itemIds[i] = pShopDef->accessoryIds[i];
        if(g_Menu->pShop->gearShopItemTables[ITEM_TYPE_GEAR_ACCESSORY].itemIds[i] != 0) {
            g_GearShopInventoryCounts[ITEM_TYPE_GEAR_ACCESSORY]++;
        }
    }

    i = 0;
    g_GearShopInventoryCounts[ITEM_TYPE_GEAR_WEAPON] = 0;
    for(; i < MAX_GEAR_SHOP_ITEMS; i++) {
        g_Menu->pShop->gearShopItemTables[ITEM_TYPE_GEAR_WEAPON].itemIds[i] = pShopDef->weaponIds[i];
        if(g_Menu->pShop->gearShopItemTables[ITEM_TYPE_GEAR_WEAPON].itemIds[i] != 0) {
            g_GearShopInventoryCounts[ITEM_TYPE_GEAR_WEAPON]++;
        }
    }

    HeapFree(g_Menu->pGearShopEntries);
    GearShopMenuShopDataManager(SHOP_DATA_INITIALIZE);

    for(j = 0; j < 9; j++) {
        for(i = 0; i < MENU_RENDER_CONTEXT_COUNT; i++) {
            SetLineF3(&g_Menu->pShop->linesPortraitHighlight1[(j*2)+i]);
            setRGB0(&g_Menu->pShop->linesPortraitHighlight1[(j*2)+i], 0xFF, 0, 0);
            SetLineF3(&g_Menu->pShop->linesPortraitHighlight2[(j*2)+i]);
            setRGB0(&g_Menu->pShop->linesPortraitHighlight2[(j*2)+i], 0xFF, 0, 0);
            setXY3(&g_Menu->pShop->linesPortraitHighlight1[(j*2)+i],
                   g_GearShopCharacterPortraitX[j], 0xA6,
                   g_GearShopCharacterPortraitX[j] + 0x18, 0xA6,
                   g_GearShopCharacterPortraitX[j] + 0x18, 0xBC
            );
            setXY3(&g_Menu->pShop->linesPortraitHighlight2[(j*2)+i],
                   g_GearShopCharacterPortraitX[j], 0xA6,
                   g_GearShopCharacterPortraitX[j], 0xBC,
                   g_GearShopCharacterPortraitX[j] + 0x18, 0xBC
            );
        }

        g_Menu->pShop->shouldRenderPortraitHighlight[j] = 0;
    }

    MenuResourceBuildScaledPolys(g_Menu->resources, 0x166, (POLY_FT4* ) g_Menu->pGearStatusPanel->polys80, g_Menu->renderContext, 0x108, 0x18, 0x1000U);

    for(j = 0; j < MENU_RENDER_CONTEXT_COUNT; j++) {
        SetPolyFT4(&g_Menu->pGearStatusPanel->gearName.polys[j]);
        SetSemiTrans(&g_Menu->pGearStatusPanel->gearName.polys[j], 0);
        SetShadeTex(&g_Menu->pGearStatusPanel->gearName.polys[j], 0);

        setRGB0(&g_Menu->pGearStatusPanel->gearName.polys[j], 0x80, 0x80, 0x80);

        g_Menu->pGearStatusPanel->gearName.polys[j].tpage = GetTPage(0, 0, 0x180, 0);
        g_Menu->pGearStatusPanel->gearName.polys[j].clut = g_SystemPalette1;

        setUV4(&g_Menu->pGearStatusPanel->gearName.polys[j],
               0, 0x48,
               0x60, 0x48,
               0, 0x55,
               0x60, 0x55
        );

        setXY4(&g_Menu->pGearStatusPanel->gearName.polys[j],
               0x10, 0x20,
               0x70, 0x20,
               0x10, 0x2D,
               0x70, 0x2D
        );
    }
}

void GearShopMenuSetQuadVertices(SVECTOR* pVertices, u_short x, u_short y, u_short width, u_short height) {
    pVertices[0].vx = x - MENU_SCREEN_CENTER_X;
    pVertices[0].vy = y - MENU_SCREEN_CENTER_Y;
    pVertices[0].vz = 0;

    pVertices[1].vx = x + width - MENU_SCREEN_CENTER_X;
    pVertices[1].vy = y - MENU_SCREEN_CENTER_Y;
    pVertices[1].vz = 0;

    pVertices[2].vx = x - MENU_SCREEN_CENTER_X;
    pVertices[2].vy = y + height - MENU_SCREEN_CENTER_Y;
    pVertices[2].vz = 0;

    pVertices[3].vx = x + width - MENU_SCREEN_CENTER_X;
    pVertices[3].vy = y + height - MENU_SCREEN_CENTER_Y;
    pVertices[3].vz = 0;
}

void GearShopMenuSetPolySemiTransGrey(P_TAG* pTag) {
    SetSemiTrans(pTag, 1);
    SetShadeTex(pTag, 0);
    setRGB0(pTag, 128, 128, 128);
}

void GearShopMenuUpdateScrollBarHandle(int x, int y, int scrollHandleHeight, int numItems, int scrollOffset) {
    int yOffset = 0;

    if (!g_Menu->pManager->scrollHandleActive) {
        g_Menu->pScrollHandle = HeapAlloc(sizeof(MenuScrollBarHandle), 0x0);
        bzero((u8 *)g_Menu->pScrollHandle, sizeof(MenuScrollBarHandle));
    }

    // If the total number of items in the window fits within what we can view,
    // there's no need for scrolling so we set the scroll handle height to fill
    // the entire scroll bar.
    if (numItems <= SHOP_MAX_ITEMS_IN_VIEW) {
        scrollHandleHeight = 100;
    }
    // Compute the Y offset based on our current scroll offset
    else {
        yOffset = (scrollOffset * 100) / (numItems - SHOP_MAX_ITEMS_IN_VIEW);
        yOffset = (yOffset * 4000) / 10000;
    }

    MenuResourceBuildScaledPolys(g_Menu->resources, MENU_TEX_SCROLL_BAR_HANDLE,
        g_Menu->pScrollHandle->polys, g_Menu->renderContext,
        x, y, 0x1000
    );

    GearShopMenuSetQuadVertices(
        g_Menu->pScrollHandle->vertices,
        x, y + yOffset,
        8, scrollHandleHeight
    );

    g_Menu->pScrollHandle->renderContext = g_Menu->renderContext;
    g_Menu->pManager->scrollHandleActive = TRUE;
}

void GearShopMenuFreeScrollBarHandle(void) {
    g_Menu->pManager->scrollHandleActive = FALSE;
    HeapFree(g_Menu->pScrollHandle);
}

void GearShopMenuInitializeArrowCursor(u_char index) {
    MenuArrowCursor* pCursor;

    pCursor = HeapAlloc(sizeof(MenuArrowCursor), 0);
    g_Menu->arrowCursors[index] = pCursor;
    bzero((u8* ) pCursor, sizeof(MenuArrowCursor));
    g_Menu->arrowCursors[index]->curAnimFrame = MENU_ARROW_CURSOR_LAST_ANIM_FRAME;
    g_Menu->arrowCursors[index]->animFrameDuration = 0;
}

void GearShopMenuUpdateArrowCursor(s32 rowIndex, s32 _unused, u8 disableCursor, u_char cursorIndex) {
    POLY_FT4* pPoly;
    MenuArrowCursor* pCursor = g_Menu->arrowCursors[cursorIndex];
    int yPos;
    u8 shouldRenderCursor;

    if( ++pCursor->animFrameDuration >= MENU_ARROW_CURSOR_ANIM_FRAME_TICKS) {
        if(--pCursor->curAnimFrame < 0) {
            pCursor->curAnimFrame = MENU_ARROW_CURSOR_LAST_ANIM_FRAME;
        }
        pCursor->animFrameDuration = 0;
    }

    if(disableCursor == FALSE) {
        yPos = (FONT_LETTER_HEIGHT * rowIndex) + 50;
        shouldRenderCursor = TRUE;
    }

    if(shouldRenderCursor) {
        MenuResourceBuildScaledPolys(
            g_Menu->resources,
            pCursor->curAnimFrame + MENU_TEX_ARROW_CURSOR,
            &pCursor->polys[0],
            g_Menu->renderContext,
            0,
            0,
            0x1000
        );
        pPoly = &pCursor->polys[g_Menu->renderContext];
        GearShopMenuSetQuadVertices(
            pCursor->vertices,
            pPoly->x0 + 0x1c,
            pPoly->y0 + yPos,
            pPoly->x1 - pPoly->x0,
            pPoly->y3 - pPoly->y0
        );
        pCursor->renderContext = g_Menu->renderContext;
        g_Menu->pManager->shouldRenderArrowCursor[cursorIndex] = TRUE;
        return;
    }
    g_Menu->pManager->shouldRenderArrowCursor[cursorIndex] = FALSE;
}

void GearShopMenuFreeArrowCursor(u_char cursorIndex) {
    HeapFree(g_Menu->arrowCursors[cursorIndex]);
    g_Menu->pManager->shouldRenderArrowCursor[cursorIndex] = FALSE;
}

void GearShopMenuInitializeWindowGraphics(u_char windowIndex) {
    RECT rect;
    MenuWindow* pWindow;
    u_char i;

    pWindow = g_Menu->windows[windowIndex];

    rect.y = 0;
    rect.x = 0;
    rect.h = 256;
    rect.w = 256;

    g_Menu->pManager->shouldRenderWindow[windowIndex] = FALSE;
    g_Menu->pManager->isWindowOpening[windowIndex] = FALSE;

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
            &rect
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

void GearShopMenuInitializeScrollBar(u_char windowIndex, u_short x, u_short y, u_short width, u_short height) {
    MenuWindow* pWindow = g_Menu->windows[windowIndex];

    // Top ornament
    MenuResourceBuildScaledPolys(
        g_Menu->resources,
        MENU_TEX_SCROLL_BAR_ORNAMENT,
        pWindow->polysScrollBarEnds,
        g_Menu->renderContext,
        x, y, 0x1000
    );

    // Bottom ornament
    MenuResourceBuildMirroredPolys(
        g_Menu->resources,
        MENU_TEX_SCROLL_BAR_ORNAMENT,
        &pWindow->polysScrollBarEnds[2],
        g_Menu->renderContext,
        x,
        y + height - 8,
        0x1000, 0, 1
    );

    MenuResourceBuildScaledPolys(
        g_Menu->resources,
        MENU_TEX_SCROLL_BAR_EMPTY,
        pWindow->polysScrollBarEmpty,
        g_Menu->renderContext,
        x,
        y + 8,
        0x1000
    );

    GearShopMenuSetQuadVertices(&pWindow->vertsScrollBarEnds[0], x, y, 8, 8);
    GearShopMenuSetQuadVertices(&pWindow->vertsScrollBarEnds[4], x, y + height, 8, -8);
    GearShopMenuSetQuadVertices(&pWindow->vertsScrollBarEmpty[0], x, y + 8, 8, height - 8);
}

void GearShopMenuInitializeWindowBorderCorners(u_char windowIndex, u_short x, u_short y, u_short width, u_short height) {
    MenuWindow* pWindow = g_Menu->windows[windowIndex];
    int i;

    pWindow->borderPrimCount = 0;
    pWindow->borderPrimCount += MenuResourceBuildScaledPolys(
        g_Menu->resources,
        MENU_TEX_WINDOW_BORDER_TOP_LEFT,
        &pWindow->polysWindowBorderCorners[pWindow->borderPrimCount*2],
        g_Menu->renderContext, 0, 0, 0x1000
    );
    pWindow->borderPrimCount += MenuResourceBuildScaledPolys(
        g_Menu->resources,
        MENU_TEX_WINDOW_BORDER_TOP_RIGHT,
        &pWindow->polysWindowBorderCorners[pWindow->borderPrimCount*2],
        g_Menu->renderContext, 0, 0, 0x1000
    );
    pWindow->borderPrimCount += MenuResourceBuildScaledPolys(
        g_Menu->resources,
        MENU_TEX_WINDOW_BORDER_BOTTOM_LEFT,
        &pWindow->polysWindowBorderCorners[pWindow->borderPrimCount*2],
        g_Menu->renderContext, 0, 0, 0x1000
    );
    pWindow->borderPrimCount += MenuResourceBuildScaledPolys(
        g_Menu->resources,
        MENU_TEX_WINDOW_BORDER_BOTTOM_RIGHT,
        &pWindow->polysWindowBorderCorners[pWindow->borderPrimCount*2],
        g_Menu->renderContext, 0, 0, 0x1000
    );

    GearShopMenuSetQuadVertices(
        &pWindow->vertsWindowBorderCorners[0], 
        x - MENU_WINDOW_BORDER_SIZE, y +  MENU_WINDOW_BORDER_SIZE, MENU_WINDOW_BORDER_SIZE * 2, -(MENU_WINDOW_BORDER_SIZE * 2)
    );
    GearShopMenuSetQuadVertices(
        &pWindow->vertsWindowBorderCorners[4], 
        x + width + MENU_WINDOW_BORDER_SIZE, y + MENU_WINDOW_BORDER_SIZE, -(MENU_WINDOW_BORDER_SIZE * 2), -(MENU_WINDOW_BORDER_SIZE * 2)
    );
    GearShopMenuSetQuadVertices(
        &pWindow->vertsWindowBorderCorners[8], 
        x - MENU_WINDOW_BORDER_SIZE, (y + height) - MENU_WINDOW_BORDER_SIZE, MENU_WINDOW_BORDER_SIZE * 2, MENU_WINDOW_BORDER_SIZE * 2
    );
    GearShopMenuSetQuadVertices(
        &pWindow->vertsWindowBorderCorners[0xC], 
        x + width + MENU_WINDOW_BORDER_SIZE, (y + height) - MENU_WINDOW_BORDER_SIZE, -(MENU_WINDOW_BORDER_SIZE * 2), MENU_WINDOW_BORDER_SIZE * 2
    );

    for(i = 0; i < MENU_WINDOW_BORDER_CORNER_COUNT; i++) {
        GearShopMenuSetPolySemiTransGrey(&pWindow->polysWindowBorderCorners[(i*2) + g_Menu->renderContext]);
    }
}

void GearShopMenuSetWindowBorderTop(u_char windowIndex, u_short x, u_short y, u_short width) {
    MenuWindow* pWindow = g_Menu->windows[windowIndex];
    int i;
    int innerWidth;
    u_short halfInnerWidth;

    setUV4(
        &pWindow->polysWindowBorderTop[g_Menu->renderContext],
        0, 132,
        7, 132,
        0, 148,
        7, 148
    );
    setUV4(
        &pWindow->polysWindowBorderTop[2 + g_Menu->renderContext],
        0, 132,
        7, 132,
        0, 148,
        7, 148
    );

    innerWidth = width - (MENU_WINDOW_BORDER_SIZE * 2);
    halfInnerWidth = innerWidth / 2;

    GearShopMenuSetQuadVertices(
        pWindow->vertsWindowBorderTop1,
        x + MENU_WINDOW_BORDER_SIZE,
        y - MENU_WINDOW_BORDER_SIZE,
        halfInnerWidth,
        MENU_WINDOW_BORDER_SIZE * 2
    );
    GearShopMenuSetQuadVertices(
        pWindow->vertsWindowBorderTop2,
        x + MENU_WINDOW_BORDER_SIZE + halfInnerWidth,
        y - MENU_WINDOW_BORDER_SIZE,
        halfInnerWidth,
        MENU_WINDOW_BORDER_SIZE * 2
    );

    for (i = 0; i < 2; i++) {
        GearShopMenuSetPolySemiTransGrey(
            (P_TAG *)&pWindow->polysWindowBorderTop[i * 2 + g_Menu->renderContext]
        );
    }
}

void GearShopMenuSetWindowBorderBottom(u_char windowIndex, u_short x, u_short y, u_short width, u_short height) {
    MenuWindow* pWindow;
    int i;
    int innerWidth;

    pWindow = g_Menu->windows[windowIndex];

    setUV4(
        &pWindow->polysWindowBorderBottom[g_Menu->renderContext],
        8, 132,
        15, 132,
        8, 148,
        15, 148
    );

    setUV4(
        &pWindow->polysWindowBorderBottom[2 + g_Menu->renderContext],
        8, 132,
        15, 132,
        8, 148,
        15, 148
    );

    innerWidth = width - (MENU_WINDOW_BORDER_SIZE * 2);
    width = innerWidth / 2;
    height = y + height - MENU_WINDOW_BORDER_SIZE;

    GearShopMenuSetQuadVertices(
        pWindow->vertsWindowBorderBottom1,
        x + MENU_WINDOW_BORDER_SIZE,
        height,
        width,
        MENU_WINDOW_BORDER_SIZE * 2
    );
    GearShopMenuSetQuadVertices(
        pWindow->vertsWindowBorderBottom2,
        x + MENU_WINDOW_BORDER_SIZE + width,
        height,
        width,
        MENU_WINDOW_BORDER_SIZE * 2
    );

    for (i = 0; i < 2; i++) {
        GearShopMenuSetPolySemiTransGrey((P_TAG *)&pWindow->polysWindowBorderBottom[i * 2 + g_Menu->renderContext]);
    }
}

void GearShopMenuSetWindowBorderLeft(u_char windowIndex, u_short x, u_short y, u_short height) {
    MenuWindow* pWindow;
    int i;
    int innerHeight;
    u_short halfInnerHeight;

    pWindow = g_Menu->windows[windowIndex];

    setUV4(
        &pWindow->polysWindowBorderLeft[g_Menu->renderContext],
        16, 132,
        32, 132,
        16, 139,
        32, 139
    );

    setUV4(
        &pWindow->polysWindowBorderLeft[2 + g_Menu->renderContext],
        16, 132,
        32, 132,
        16, 139,
        32, 139
    );

    innerHeight = height - (MENU_WINDOW_BORDER_SIZE * 2);
    halfInnerHeight = innerHeight / 2;

    GearShopMenuSetQuadVertices(
        pWindow->vertsWindowBorderLeft1,
        x - MENU_WINDOW_BORDER_SIZE,
        y + MENU_WINDOW_BORDER_SIZE,
        MENU_WINDOW_BORDER_SIZE * 2,
        halfInnerHeight
    );
    GearShopMenuSetQuadVertices(
        pWindow->vertsWindowBorderLeft2,
        x - MENU_WINDOW_BORDER_SIZE,
        y + MENU_WINDOW_BORDER_SIZE + halfInnerHeight,
        MENU_WINDOW_BORDER_SIZE * 2,
        halfInnerHeight
    );

    for (i = 0; i < 2; i++) {
        GearShopMenuSetPolySemiTransGrey((P_TAG *)&pWindow->polysWindowBorderLeft[i * 2 + g_Menu->renderContext]);
    }
}

void GearShopMenuSetWindowBorderRight(u_char windowIndex, u_short x, u_short y, u_short width, u_short height) {
    MenuWindow* pWindow;
    int i;
    int innerHeight;
    u_short halfInnerHeight;

    pWindow = g_Menu->windows[windowIndex];

    setUV4(
        &pWindow->polysWindowBorderRight[g_Menu->renderContext],
        16, 140,
        32, 140,
        16, 147,
        32, 147
    );

    setUV4(
        &pWindow->polysWindowBorderRight[2 + g_Menu->renderContext],
        16, 140,
        32, 140,
        16, 147,
        32, 147
    );

    width = x + width - MENU_WINDOW_BORDER_SIZE;
    innerHeight = height - (MENU_WINDOW_BORDER_SIZE * 2);
    halfInnerHeight = innerHeight / 2;

    GearShopMenuSetQuadVertices(
        pWindow->vertsWindowBorderRight1,
        width,
        y + MENU_WINDOW_BORDER_SIZE,
        MENU_WINDOW_BORDER_SIZE * 2,
        halfInnerHeight
    );
    GearShopMenuSetQuadVertices(
        pWindow->vertsWindowBorderRight2,
        width,
        y + MENU_WINDOW_BORDER_SIZE + halfInnerHeight,
        MENU_WINDOW_BORDER_SIZE * 2,
        halfInnerHeight
    );

    for (i = 0; i < 2; i++) {
        GearShopMenuSetPolySemiTransGrey(&pWindow->polysWindowBorderRight[i * 2 + g_Menu->renderContext]);
    }
}

void GearShopMenuSetWindow(u_char windowIndex, u_short x, u_short y, u_short width, u_short height, u8 useDefaultMatrix, int zIndex, u_char hasScrollbar) {
    MenuWindow* pWindow;

    pWindow = g_Menu->windows[windowIndex];
    g_Menu->pManager->shouldRenderWindow[windowIndex] = FALSE;
    GearShopMenuSetQuadVertices(pWindow->vertsBackground, x, y, width, height);
    GearShopMenuInitializeWindowBorderCorners(windowIndex, x, y, width, height);
    GearShopMenuSetWindowBorderTop(windowIndex, x, y, width);
    GearShopMenuSetWindowBorderBottom(windowIndex, x, y, width, height);
    GearShopMenuSetWindowBorderLeft(windowIndex, x, y, height);
    GearShopMenuSetWindowBorderRight(windowIndex, x, y, width, height);
    if (hasScrollbar) {
        GearShopMenuInitializeScrollBar(windowIndex, x, y, width, height);
    }
    pWindow->hasScrollBar = hasScrollbar;
    pWindow->useDefaultMatrix = useDefaultMatrix;
    pWindow->zIndex = zIndex;
    pWindow->renderContext = g_Menu->renderContext;
    g_Menu->pManager->shouldRenderWindow[windowIndex] = TRUE;
}

void GearShopMenuFreeWindow(u_char index) {
    g_Menu->pManager->shouldRenderWindow[index] = FALSE;
    g_Menu->pManager->isWindowOpening[index] = FALSE;
    HeapFree(g_Menu->windows[index]);
    HeapFree(g_Menu->windowParameters[index]);
}

void GearShopMenuInitializeWindow(u_char windowIndex, short x, short y, short width, short height, u_char shouldInitializeHandle, u8 useDefaultMatrix, int zIndex, u_char hasScrollbar) {
    MenuWindowParameters* pWindowParameters;

    if (windowIndex >= MENU_PREALLOCATED_WINDOW_COUNT) {
        g_Menu->windows[windowIndex] = HeapAlloc(sizeof(MenuWindow), 0);
        bzero((u8* ) g_Menu->windows[windowIndex], sizeof(MenuWindow));
        g_Menu->windowParameters[windowIndex] = HeapAlloc(sizeof(MenuWindowParameters), 0);
        bzero((u8* ) g_Menu->windowParameters[windowIndex], sizeof(MenuWindowParameters));
        GearShopMenuInitializeWindowGraphics(windowIndex);
    }

    pWindowParameters = g_Menu->windowParameters[windowIndex];
    if (shouldInitializeHandle) {
        pWindowParameters->index = windowIndex;
        pWindowParameters->isOpen = 0;
        pWindowParameters->x = x;
        pWindowParameters->y = y;
        pWindowParameters->width = width;
        pWindowParameters->height = height;
        pWindowParameters->curWidth = 0;
        pWindowParameters->curHeight = 0;
        g_Menu->pManager->isWindowOpening[windowIndex] = TRUE;
        pWindowParameters->useDefaultMatrix = useDefaultMatrix;
        pWindowParameters->zIndex = zIndex;
        return;
    }

    GearShopMenuSetWindow(windowIndex, x, y, width, height, useDefaultMatrix, zIndex, hasScrollbar);
}

void GearShopMenuUpdateWindowAnimations(void) {
    MenuWindowParameters* windowParams;
    u8 clipCount;
    s32 i;
    u16 widthOffset;
    u16 heightOffset;
    u16 clippedWidth;
    u16 clippedHeight;

    for(i = 0; i < MENU_MAX_NUM_WINDOWS; i++) {
        windowParams = g_Menu->windowParameters[i];
        if ((g_Menu->pManager->isWindowOpening[i]) && (windowParams->isOpen == 0)) {
            clipCount = 0;
            if ((windowParams->curWidth + MENU_WINDOW_OPEN_STEP) >= (s32) windowParams->width) {
                clippedWidth = windowParams->width;
                clipCount = 1;
            } else {
                clippedWidth = windowParams->curWidth + MENU_WINDOW_OPEN_STEP;
            }
            windowParams->curWidth = clippedWidth;
            if ((windowParams->curHeight + MENU_WINDOW_OPEN_STEP) >= (s32) windowParams->height) {
                clippedHeight = windowParams->height;
                clipCount += 1;
            } else {
                clippedHeight = windowParams->curHeight + MENU_WINDOW_OPEN_STEP;
            }
            windowParams->curHeight = clippedHeight;
            if (clipCount == 2) {
                windowParams->isOpen = TRUE;
            }
            heightOffset = windowParams->curHeight;
            widthOffset = windowParams->curWidth;
            GearShopMenuSetWindow(
                windowParams->index,
                ((windowParams->x + ((u16) windowParams->width >> 1)) - (widthOffset >> 1)),
                ((windowParams->y + ((u16) windowParams->height >> 1)) - (heightOffset >> 1)),
                widthOffset,
                (s32) heightOffset,
                (s32) windowParams->useDefaultMatrix,
                windowParams->zIndex,
                (s32) windowParams->hasScrollBar);
        }
    }
}

void GearShopMenuRenderTransformedQuads(int count, SVECTOR* pVertices, POLY_FT4* pPolys, int renderContext) {
    long interpolated;
    long flag;
    int i;

    for (i = 0; i < count; i++) {
        RotTransPers4(
            &pVertices[i*4 + 0],
            &pVertices[i*4 + 1],
            &pVertices[i*4 + 2],
            &pVertices[i*4 + 3],
            (long *)&pPolys[i*2 + renderContext].x0,
            (long *)&pPolys[i*2 + renderContext].x1,
            (long *)&pPolys[i*2 + renderContext].x2,
            (long *)&pPolys[i*2 + renderContext].x3,
            &interpolated,
            &flag
        );

        AddPrim(&g_Menu->pGfxEnv->ot[4], &pPolys[i*2 + renderContext]);
    }
}

void GearShopMenuRenderString(int stringLength, POLY_FT4* pPolys, int renderContext) {
    int i;

    for(i = 0; i < stringLength; i++) {
        AddPrim(&g_Menu->pGfxEnv->ot[4], &pPolys[(2*i) + renderContext]);
    }
}

void GearShopMenuAddScrollBarHandlePrims(void) {
    if (g_Menu->pManager->scrollHandleActive) {
        GearShopMenuRenderTransformedQuads(
            1,
            g_Menu->pScrollHandle->vertices,
            g_Menu->pScrollHandle,
            g_Menu->pScrollHandle->renderContext
        );
    }
}

void GearShopMenuAddPointerCursorPrims(void) {
    AddPrim(
        &g_Menu->pGfxEnv->ot[4], 
        &g_Menu->pCursorPrims->drModes1[g_Menu->pCursorPrims->drawModeRenderContext]
    );
    if (g_Menu->pManager->shouldRenderPointerCursor) {
        AddPrim(
            &g_Menu->pGfxEnv->ot[4], 
            &g_Menu->pCursorPrims->polysPointerCursor[g_Menu->pCursorPrims->cursorRenderContext]
        );
    }
}

void GearShopMenuRenderShoulderButtonUi(void) {
    if (g_Menu->pManager->shoulderButtonUiActive && (g_gearShopAvailableCharacterCount >= MENU_SHOULDER_BUTTON_MIN_CHARACTERS)) {
        GearShopMenuRenderTransformedQuads(
            4, 
            g_Menu->pShoulderButtonUi->vertices, 
            g_Menu->pShoulderButtonUi, 
            g_Menu->pShoulderButtonUi->renderContext
        );
    }
}

void GearShopMenuRenderTopWindowBorder(int windowId) {
    long interpolated;
    long flag;
    MenuWindow* window;

    window = g_Menu->windows[windowId];

    RotTransPers4(
        &window->vertsWindowBorderTop1[0],
        &window->vertsWindowBorderTop1[1],
        &window->vertsWindowBorderTop1[2],
        &window->vertsWindowBorderTop1[3],
        (long*) &window->polysWindowBorderTop[window->renderContext].x0,
        (long*) &window->polysWindowBorderTop[window->renderContext].x1,
        (long*) &window->polysWindowBorderTop[window->renderContext].x2,
        (long*) &window->polysWindowBorderTop[window->renderContext].x3,
        &interpolated,
        &flag
    );
    AddPrim(
        &g_Menu->pGfxEnv->ot[window->zIndex],
        &window->polysWindowBorderTop[window->renderContext]
    );

    RotTransPers4(
        &window->vertsWindowBorderTop2[0],
        &window->vertsWindowBorderTop2[1],
        &window->vertsWindowBorderTop2[2],
        &window->vertsWindowBorderTop2[3],
        (long*) &window->polysWindowBorderTop[2 + window->renderContext].x0,
        (long*) &window->polysWindowBorderTop[2 + window->renderContext].x1,
        (long*) &window->polysWindowBorderTop[2 + window->renderContext].x2,
        (long*) &window->polysWindowBorderTop[2 + window->renderContext].x3,
        &interpolated,
        &flag
    );
    AddPrim(
        &g_Menu->pGfxEnv->ot[window->zIndex],
        &window->polysWindowBorderTop[2 + window->renderContext]
    );
}

void GearShopMenuRenderBottomWindowBorder(int windowId) {
    long interpolated;
    long flag;
    MenuWindow* window;

    window = g_Menu->windows[windowId];

    RotTransPers4(
        &window->vertsWindowBorderBottom1[0],
        &window->vertsWindowBorderBottom1[1],
        &window->vertsWindowBorderBottom1[2],
        &window->vertsWindowBorderBottom1[3],
        (long*) &window->polysWindowBorderBottom[window->renderContext].x0,
        (long*) &window->polysWindowBorderBottom[window->renderContext].x1,
        (long*) &window->polysWindowBorderBottom[window->renderContext].x2,
        (long*) &window->polysWindowBorderBottom[window->renderContext].x3,
        &interpolated,
        &flag
    );
    AddPrim(
        &g_Menu->pGfxEnv->ot[window->zIndex],
        &window->polysWindowBorderBottom[window->renderContext]
    );

    RotTransPers4(
        &window->vertsWindowBorderBottom2[0],
        &window->vertsWindowBorderBottom2[1],
        &window->vertsWindowBorderBottom2[2],
        &window->vertsWindowBorderBottom2[3],
        (long*) &window->polysWindowBorderBottom[2 + window->renderContext].x0,
        (long*) &window->polysWindowBorderBottom[2 + window->renderContext].x1,
        (long*) &window->polysWindowBorderBottom[2 + window->renderContext].x2,
        (long*) &window->polysWindowBorderBottom[2 + window->renderContext].x3,
        &interpolated,
        &flag
    );
    AddPrim(
        &g_Menu->pGfxEnv->ot[window->zIndex],
        &window->polysWindowBorderBottom[2 + window->renderContext]
    );
}

void GearShopMenuRenderLeftWindowBorder(int windowId) {
    long interpolated;
    long flag;
    MenuWindow* window;

    window = g_Menu->windows[windowId];

    RotTransPers4(
        &window->vertsWindowBorderLeft1[0],
        &window->vertsWindowBorderLeft1[1],
        &window->vertsWindowBorderLeft1[2],
        &window->vertsWindowBorderLeft1[3],
        (long*) &window->polysWindowBorderLeft[window->renderContext].x0,
        (long*) &window->polysWindowBorderLeft[window->renderContext].x1,
        (long*) &window->polysWindowBorderLeft[window->renderContext].x2,
        (long*) &window->polysWindowBorderLeft[window->renderContext].x3,
        &interpolated,
        &flag
    );
    AddPrim(
        &g_Menu->pGfxEnv->ot[window->zIndex],
        &window->polysWindowBorderLeft[window->renderContext]
    );

    RotTransPers4(
        &window->vertsWindowBorderLeft2[0],
        &window->vertsWindowBorderLeft2[1],
        &window->vertsWindowBorderLeft2[2],
        &window->vertsWindowBorderLeft2[3],
        (long*) &window->polysWindowBorderLeft[2 + window->renderContext].x0,
        (long*) &window->polysWindowBorderLeft[2 + window->renderContext].x1,
        (long*) &window->polysWindowBorderLeft[2 + window->renderContext].x2,
        (long*) &window->polysWindowBorderLeft[2 + window->renderContext].x3,
        &interpolated,
        &flag
    );
    AddPrim(
        &g_Menu->pGfxEnv->ot[window->zIndex],
        &window->polysWindowBorderLeft[2 + window->renderContext]
    );
}

void GearShopMenuRenderRightWindowBorder(int windowId) {
    long interpolated;
    long flag;
    MenuWindow* window;

    window = g_Menu->windows[windowId];

    RotTransPers4(
        &window->vertsWindowBorderRight1[0],
        &window->vertsWindowBorderRight1[1],
        &window->vertsWindowBorderRight1[2],
        &window->vertsWindowBorderRight1[3],
        (long*) &window->polysWindowBorderRight[window->renderContext].x0,
        (long*) &window->polysWindowBorderRight[window->renderContext].x1,
        (long*) &window->polysWindowBorderRight[window->renderContext].x2,
        (long*) &window->polysWindowBorderRight[window->renderContext].x3,
        &interpolated,
        &flag
    );
    AddPrim(
        &g_Menu->pGfxEnv->ot[window->zIndex],
        &window->polysWindowBorderRight[window->renderContext]
    );

    RotTransPers4(
        &window->vertsWindowBorderRight2[0],
        &window->vertsWindowBorderRight2[1],
        &window->vertsWindowBorderRight2[2],
        &window->vertsWindowBorderRight2[3],
        (long*) &window->polysWindowBorderRight[2 + window->renderContext].x0,
        (long*) &window->polysWindowBorderRight[2 + window->renderContext].x1,
        (long*) &window->polysWindowBorderRight[2 + window->renderContext].x2,
        (long*) &window->polysWindowBorderRight[2 + window->renderContext].x3,
        &interpolated,
        &flag
    );
    AddPrim(
        &g_Menu->pGfxEnv->ot[window->zIndex],
        &window->polysWindowBorderRight[2 + window->renderContext]
    );
}

void GearShopMenuRenderWindowBackground(s32 windowId) {
    long interpolation;
    long flag;
    MenuWindow* window;

    window = g_Menu->windows[windowId];
    RotTransPers4(
        &window->vertsBackground[0],
        &window->vertsBackground[1],
        &window->vertsBackground[2],
        &window->vertsBackground[3],
        (long* ) &window->polysBackground[window->renderContext].x0,
        (long* ) &window->polysBackground[window->renderContext].x1,
        (long* ) &window->polysBackground[window->renderContext].x2,
        (long* ) &window->polysBackground[window->renderContext].x3,
        &interpolation,
        &flag);
    AddPrim(
        &g_Menu->pGfxEnv->ot[window->zIndex],
        &window->polysBackground[window->renderContext]
    );
    AddPrim(
        &g_Menu->pGfxEnv->ot[window->zIndex],
        &window->drawModes[window->renderContext]
    );
}

void GearShopMenuRenderWindowBorderCorners(s32 windowIndex) {
    long interpolation;
    long code;
    MenuWindow *window;
    int i;

    window = g_Menu->windows[windowIndex];

    for(i = 0; i < MENU_WINDOW_BORDER_CORNER_COUNT; i++) {
        RotTransPers4(
            &window->vertsWindowBorderCorners[(i*4)],
            &window->vertsWindowBorderCorners[(i*4)+1],
            &window->vertsWindowBorderCorners[(i*4)+2],
            &window->vertsWindowBorderCorners[(i*4)+3],
            (long* ) &window->polysWindowBorderCorners[i*2 + window->renderContext].x0,
            (long* ) &window->polysWindowBorderCorners[i*2 + window->renderContext].x1,
            (long* ) &window->polysWindowBorderCorners[i*2 + window->renderContext].x2,
            (long* ) &window->polysWindowBorderCorners[i*2 + window->renderContext].x3,
            &interpolation,
            &code);
        AddPrim(&g_Menu->pGfxEnv->ot[window->zIndex], &window->polysWindowBorderCorners[i*2 + window->renderContext]);
    }
}

void GearShopMenuRenderScrollBar(s32 windowId) {
    int i;
    MenuWindow *window = g_Menu->windows[windowId];
    long p, flag;

    for(i = 0; i < 2; i++) {
        RotTransPers4(
            &window->vertsScrollBarEnds[(i*4)],
            &window->vertsScrollBarEnds[(i*4) + 1],
            &window->vertsScrollBarEnds[(i*4) + 2],
            &window->vertsScrollBarEnds[(i*4) + 3],
            (long *)&window->polysScrollBarEnds[(i*2) + window->renderContext].x0,
            (long *)&window->polysScrollBarEnds[(i*2) + window->renderContext].x1,
            (long *)&window->polysScrollBarEnds[(i*2) + window->renderContext].x2,
            (long *)&window->polysScrollBarEnds[(i*2) + window->renderContext].x3,
            &p,
            &flag
        );
        AddPrim(
            &g_Menu->pGfxEnv->ot[window->zIndex],
            &window->polysScrollBarEnds[(i*2) + window->renderContext]
        );
    }

    RotTransPers4(
        &window->vertsScrollBarEmpty[0],
        &window->vertsScrollBarEmpty[1],
        &window->vertsScrollBarEmpty[2],
        &window->vertsScrollBarEmpty[3],
        (long *)&window->polysScrollBarEmpty[window->renderContext].x0,
        (long *)&window->polysScrollBarEmpty[window->renderContext].x1,
        (long *)&window->polysScrollBarEmpty[window->renderContext].x2,
        (long *)&window->polysScrollBarEmpty[window->renderContext].x3,
        &p,
        &flag
    );
    AddPrim(
        &g_Menu->pGfxEnv->ot[window->zIndex],
        &window->polysScrollBarEmpty[window->renderContext]
    );
}

void GearShopMenuRenderWindows(void) {
    SVECTOR rotation;
    VECTOR translation;
    MATRIX matTransform;
    SVECTOR _unused;
    MenuWindow* pWindow;
    int i;

    for(i = 0; i < MENU_MAX_NUM_WINDOWS; i++) {
        if (g_Menu->pManager->shouldRenderWindow[i]) {
            pWindow = g_Menu->windows[i];

            if(pWindow->useDefaultMatrix == 0) {
                PushMatrix();
                rotation.vz = 0;
                rotation.vy = 0;
                rotation.vx = 0;
                translation.vy = 0;
                translation.vx = 0;
                translation.vz = 512;
                RotMatrix(&rotation, &matTransform);
                TransMatrix(&matTransform, &translation);
                SetRotMatrix(&matTransform);
                SetTransMatrix(&matTransform);

                GearShopMenuRenderWindowBorderCorners(i);
                if (pWindow->hasScrollBar) {
                    GearShopMenuRenderScrollBar(i);
                }
                GearShopMenuRenderTopWindowBorder(i);
                GearShopMenuRenderBottomWindowBorder(i);
                GearShopMenuRenderLeftWindowBorder(i);
                GearShopMenuRenderRightWindowBorder(i);
                GearShopMenuRenderWindowBackground(i);

                PopMatrix();
            } else {
                GearShopMenuRenderWindowBorderCorners(i);
                if (pWindow->hasScrollBar) {
                    GearShopMenuRenderScrollBar(i);
                }
                GearShopMenuRenderTopWindowBorder(i);
                GearShopMenuRenderBottomWindowBorder(i);
                GearShopMenuRenderLeftWindowBorder(i);
                GearShopMenuRenderRightWindowBorder(i);
                GearShopMenuRenderWindowBackground(i);
            }
        }
    }
}

void GearShopMenuRenderPointerCursors(void) {
    int i;

    if (g_Menu->pManager->shouldRenderCursors) {
        for (i = 0; i < MENU_MAX_NUM_CURSORS; i++) {
            if (g_Menu->pCursors->shouldRender[i]) {
                if (g_Menu->pCursors->shouldUpdatePosition[i]) {
                    setXY4(
                        &g_Menu->pCursors->polysCursor[i * 2 + g_Menu->pCursors->renderContexts[i]],
                        g_GearShopPointerCursorBoxX[g_GearShopPointerCursorBoxSlot[g_Menu->pCardData->selectedSlot]] + 8,
                        g_GearShopPointerCursorBoxY[g_GearShopPointerCursorBoxSlot[g_Menu->pCardData->selectedSlot]] - 6,
                        g_GearShopPointerCursorBoxX[g_GearShopPointerCursorBoxSlot[g_Menu->pCardData->selectedSlot]] + 24,
                        g_GearShopPointerCursorBoxY[g_GearShopPointerCursorBoxSlot[g_Menu->pCardData->selectedSlot]] - 6,
                        g_GearShopPointerCursorBoxX[g_GearShopPointerCursorBoxSlot[g_Menu->pCardData->selectedSlot]] + 8,
                        g_GearShopPointerCursorBoxY[g_GearShopPointerCursorBoxSlot[g_Menu->pCardData->selectedSlot]] + 10,
                        g_GearShopPointerCursorBoxX[g_GearShopPointerCursorBoxSlot[g_Menu->pCardData->selectedSlot]] + 24,
                        g_GearShopPointerCursorBoxY[g_GearShopPointerCursorBoxSlot[g_Menu->pCardData->selectedSlot]] + 10
                    );
                }

                AddPrim(
                    &g_Menu->pGfxEnv->ot[4],
                    &g_Menu->pCursors->polysCursor[i * 2 + g_Menu->pCursors->renderContexts[i]]
                );
            }
        }
    }
}

void GearShopMenuAddTitleStringPrims(void) {
    int i;
    int renderContext;

    for(i = 0; i < 4; i++) {
        if(g_Menu->pManager->shouldRenderTitleStrings[i]) {
            renderContext = g_Menu->titleStrings[i].renderContext;
            AddPrim(&g_Menu->pGfxEnv->ot[4], &g_Menu->titleStrings[i].polys[renderContext]);
        }
    }
}

void GearShopMenuAddOptionStringPrims(void) {
    int i;

    for(i = 0; i < 8; i++) {
        if (g_Menu->pManager->shouldRenderStrings[i]) {
            AddPrim(
                &g_Menu->pGfxEnv->ot[4],
                &g_Menu->optionStrings[i].polys[g_Menu->optionStrings[i].renderContext]
            );
        }
    }
}
// identical to ShopMenuAddSubMenuChoiceStringPrims() in ShopMenu
void GearShopMenuAddSubMenuChoiceStringPrims(void) {
    long interpolated;
    long flag;
    int i;

    for (i = 0; i < 6; i++) {
        if (g_Menu->pManager->shouldRenderSubMenuChoiceStrings[i]) {
            if (g_Menu->subMenuChoiceStrings[i].hasVertices) {
                RotTransPers4(
                    &g_Menu->subMenuChoiceStrings[i].vertices[0],
                    &g_Menu->subMenuChoiceStrings[i].vertices[1],
                    &g_Menu->subMenuChoiceStrings[i].vertices[2],
                    &g_Menu->subMenuChoiceStrings[i].vertices[3],
                    (long*)&g_Menu->subMenuChoiceStrings[i].polys[g_Menu->subMenuChoiceStrings[i].renderContext].x0,
                    (long*)&g_Menu->subMenuChoiceStrings[i].polys[g_Menu->subMenuChoiceStrings[i].renderContext].x1,
                    (long*)&g_Menu->subMenuChoiceStrings[i].polys[g_Menu->subMenuChoiceStrings[i].renderContext].x2,
                    (long*)&g_Menu->subMenuChoiceStrings[i].polys[g_Menu->subMenuChoiceStrings[i].renderContext].x3,
                    &interpolated,
                    &flag
                );
                AddPrim(
                    &g_Menu->pGfxEnv->ot[4],
                    &g_Menu->subMenuChoiceStrings[i].polys[g_Menu->subMenuChoiceStrings[i].renderContext]
                );
            } else {
                AddPrim(
                    &g_Menu->pGfxEnv->ot[4],
                    &g_Menu->subMenuChoiceStrings[i].polys[g_Menu->subMenuChoiceStrings[i].renderContext]
                );
            }

        }
    }
}

void GearShopMenuAddChoiceStringPrims(void) {
    int i;
    int renderContext;

    for(i = 0; i < 6; i++) {
        if (g_Menu->pManager->shouldRenderChoiceStrings[i]) {
            renderContext = g_Menu->choiceStrings[i].renderContext;
            AddPrim(&g_Menu->pGfxEnv->ot[4], &g_Menu->choiceStrings[i].polys[renderContext]);
        }
    }
}

// identical to ShopMenuAddModalStringPrims in ShopMenu
void GearShopMenuAddModalStringPrims(void) {
    long interpolation;
    long code;
    MenuString* pMenuString;
    int i;

    if(g_Menu->pManager->shouldRenderModalStrings != 0) {
        for(i = 0; i < 3; i++) {
            pMenuString = g_Menu->modalStrings[i];

            if(pMenuString->hasVertices) {
                RotTransPers4(
                    &pMenuString->vertices[0],
                    &pMenuString->vertices[1],
                    &pMenuString->vertices[2],
                    &pMenuString->vertices[3],
                    (long *)&pMenuString->polys[pMenuString->renderContext].x0,
                    (long *)&pMenuString->polys[pMenuString->renderContext].x1,
                    (long *)&pMenuString->polys[pMenuString->renderContext].x2,
                    (long *)&pMenuString->polys[pMenuString->renderContext].x3,
                    &interpolation,
                    &code
                );
                AddPrim(&g_Menu->pGfxEnv->ot[4], &pMenuString->polys[pMenuString->renderContext]);
            } else {
                AddPrim(&g_Menu->pGfxEnv->ot[4], &pMenuString->polys[pMenuString->renderContext]);
            }
        }
    }
}

void GearShopMenuRenderBackgroundDim(void) {
}

void GearShopMenuRenderStringLayers(void) {
    GearShopMenuAddTitleStringPrims();
    GearShopMenuAddOptionStringPrims();
    GearShopMenuAddSubMenuChoiceStringPrims();
    GearShopMenuAddChoiceStringPrims();
    GearShopMenuAddModalStringPrims();
}

void GearShopMenuAddSelectionMenuPrims(void) {
    int i;

    if (g_Menu->pManager->shouldRenderSelectionMenu) {
        if (g_Menu->pSelectionMenu->isDisabled != g_Menu->pSelectionMenu->isDisabledRendered) {

            // Render the selection menu as disabled
            if (g_Menu->pSelectionMenu->isDisabled) {
                for (i = 0; i < g_Menu->pSelectionMenu->numTexts; i++) {
                    SetSemiTrans(&g_Menu->pSelectionMenu->polysTexts[i*2 + g_Menu->pSelectionMenu->textsRenderCtx], 1);
                    SetShadeTex(&g_Menu->pSelectionMenu->polysTexts[i*2 + g_Menu->pSelectionMenu->textsRenderCtx], 0);
                    g_Menu->pSelectionMenu->polysTexts[i*2 + g_Menu->pSelectionMenu->textsRenderCtx].tpage |= 0x20;
                    setRGB0(&g_Menu->pSelectionMenu->polysTexts[i*2 + g_Menu->pSelectionMenu->textsRenderCtx], 32, 32, 32);
                }

                for (i = 0; i < g_Menu->pSelectionMenu->numCursors; i++) {
                    SetSemiTrans(&g_Menu->pSelectionMenu->polysCursors[i*2 + g_Menu->pSelectionMenu->cursorsRenderCtx], 1);
                    SetShadeTex(&g_Menu->pSelectionMenu->polysCursors[i*2 + g_Menu->pSelectionMenu->cursorsRenderCtx], 0);
                    g_Menu->pSelectionMenu->polysCursors[i*2 + g_Menu->pSelectionMenu->cursorsRenderCtx].tpage |= 0x20;
                    setRGB0(&g_Menu->pSelectionMenu->polysCursors[i*2 + g_Menu->pSelectionMenu->cursorsRenderCtx], 32, 32, 32);
                }

            // Render the seleciton menu as active
            } else {
                for (i = 0; i < g_Menu->pSelectionMenu->numTexts; i++) {
                    SetSemiTrans(&g_Menu->pSelectionMenu->polysTexts[i*2 + g_Menu->pSelectionMenu->textsRenderCtx], 0);
                    SetShadeTex(&g_Menu->pSelectionMenu->polysTexts[i*2 + g_Menu->pSelectionMenu->textsRenderCtx], 0);
                    g_Menu->pSelectionMenu->polysTexts[i*2 + g_Menu->pSelectionMenu->textsRenderCtx].tpage |= 0x20;
                    setRGB0(&g_Menu->pSelectionMenu->polysTexts[i*2 + g_Menu->pSelectionMenu->textsRenderCtx], 128, 128, 128);
                }

                for (i = 0; i < g_Menu->pSelectionMenu->numCursors; i++) {
                    SetSemiTrans(&g_Menu->pSelectionMenu->polysCursors[i*2 + g_Menu->pSelectionMenu->cursorsRenderCtx], 0);
                    SetShadeTex(&g_Menu->pSelectionMenu->polysCursors[i*2 + g_Menu->pSelectionMenu->cursorsRenderCtx], 0);
                    g_Menu->pSelectionMenu->polysCursors[i*2 + g_Menu->pSelectionMenu->cursorsRenderCtx].tpage |= 0x20;
                    setRGB0(&g_Menu->pSelectionMenu->polysCursors[i*2 + g_Menu->pSelectionMenu->cursorsRenderCtx], 128, 128, 128);
                }
            }

            g_Menu->pSelectionMenu->isDisabledRendered = g_Menu->pSelectionMenu->isDisabled;
        }

        GearShopMenuRenderString(g_Menu->pSelectionMenu->numTexts, g_Menu->pSelectionMenu->polysTexts, g_Menu->pSelectionMenu->textsRenderCtx);
        GearShopMenuRenderString(g_Menu->pSelectionMenu->numCursors, g_Menu->pSelectionMenu->polysCursors, g_Menu->pSelectionMenu->cursorsRenderCtx);
    }
}

void GearShopMenuAddSubMenuPrims(void) {
    if (g_Menu->pManager->shouldRenderSubmenuStrings) {
        GearShopMenuRenderString(g_Menu->pSubmenuPrims->polys500PrimCount, g_Menu->pSubmenuPrims->polys500, g_Menu->pSubmenuPrims->polys500RenderCtx);
        GearShopMenuRenderString(g_Menu->pSubmenuPrims->polys0PrimCount, g_Menu->pSubmenuPrims->polys0, g_Menu->pSubmenuPrims->polys0RenderCtx);
    }
}

void GearShopMenuAddArrowCursorPrims(void) {
    MenuArrowCursor* pCursor;
    int i;

    for(i = 0; i < MENU_MAX_NUM_ARROW_CURSORS; i++) {
        if (g_Menu->pManager->shouldRenderArrowCursor[i]) {
            pCursor = g_Menu->arrowCursors[i];
            GearShopMenuRenderTransformedQuads(1, pCursor->vertices, pCursor, pCursor->renderContext);
        }
    }
}

void GearShopMenuRender(void) {
    if (g_Menu->shouldDrawMenu) {
        GearShopMenuUpdateWindowAnimations();
        GearShopMenuUpdateGearPanelAnimations();
        GearShopMenuRenderPointerCursors();
        GearShopMenuRenderStringLayers();
        GearShopMenuAddPointerCursorPrims();
        GearShopMenuAddArrowCursorPrims();
        GearShopMenuAddShopPrims();
        GearShopMenuRenderShoulderButtonUi();
        GearShopMenuAddScrollBarHandlePrims();
        GearShopMenuAddSelectionMenuPrims();
        GearShopMenuAddSubMenuPrims();
        GearShopMenuRenderWindows();
        GearShopMenuRenderGearPanelStrings();
        GearShopMenuRenderString(1, &g_Menu->pGearStatusPanel->polys80, g_Menu->pGearStatusPanel->polys80RenderContext);
        GearShopMenuRenderGearModel();
    }
    GearShopMenuRenderBackgroundDim();
}

void GearShopMenuPlaySoundEffect(u_char soundEffectId) {
    if (g_Menu->soundEffectsEnabled) {
        SoundPlaySoundEffectOnLastPair((g_Menu->pSoundFile->sedId << 16) | soundEffectId);
    }
}

void GearShopMenuPollInput(void) {
    u8 wasControllerUnplugged;
    u8 isLooping;
    int savedValue;
    u8 input;

    input = MENU_INPUT_IDLE;
    isLooping = TRUE;
    wasControllerUnplugged = FALSE;
    while (isLooping) {
        // Is the main controller not plugged in?
        if (ControllerGetType(0) == CONTROLLER_TYPE_NONE) {
            if (wasControllerUnplugged == 0) {
                wasControllerUnplugged++;
                SoundMuteAllSpuChannels();
                savedValue = g_PlayTimeVBlanks;
            }
            continue;
        }

        isLooping--;
        if (wasControllerUnplugged) {
            SoundEnableAllSpuChannels();
            g_PlayTimeVBlanks = savedValue;
        }
    }

    if (ControllerIsStateStackFull()) {
        ControllerResetState();
    } else {
        while (ControllerPopState()) {
            if (g_C1ButtonStatePressRepeat & CTRL_BTN_RIGHT) {
                input = MENU_INPUT_RIGHT;
                GearShopMenuPlaySoundEffect(MENU_SOUND_CURSOR);
                break;
            }
            if (g_C1ButtonStatePressRepeat & CTRL_BTN_DOWN) {
                input = MENU_INPUT_DOWN;
                GearShopMenuPlaySoundEffect(MENU_SOUND_CURSOR);
                break;
            }
            if (g_C1ButtonStatePressRepeat & CTRL_BTN_LEFT) {
                input = MENU_INPUT_LEFT;
                GearShopMenuPlaySoundEffect(MENU_SOUND_CURSOR);
                break;
            }
            if (g_C1ButtonStatePressRepeat & CTRL_BTN_UP) {
                input = MENU_INPUT_UP;
                GearShopMenuPlaySoundEffect(MENU_SOUND_CURSOR);
                break;
            }
            if (g_C1ButtonStateNewlyPressed & CTRL_BTN_CIRCLE) {
                input = MENU_INPUT_CONFIRM;
                break;
            }
            if (g_C1ButtonStateNewlyPressed & CTRL_BTN_CROSS) {
                input = MENU_INPUT_BACK;
                GearShopMenuPlaySoundEffect(MENU_SOUND_CANCEL);
                break;
            }
            if (g_C1ButtonStateNewlyPressed & CTRL_BTN_SQUARE) {
                input = MENU_INPUT_SQUARE;
                break;
            }
            if (g_C1ButtonStateNewlyPressed & CTRL_BTN_TRIANGLE) {
                input = MENU_INPUT_TRIANGLE;
                break;
            }
            if (g_C1ButtonStatePressRepeat & CTRL_BTN_L1) {
                input = MENU_INPUT_PREV;
                break;
            }
            if (g_C1ButtonStatePressRepeat & CTRL_BTN_R1) {
                input = MENU_INPUT_NEXT;
                break;
            }
        }
    }
    g_Menu->input = input;
}

void GearShopMenuComputeTransitionSteps(void) {
    u8 xTotal;
    u8 yTotal;
    int i;

    u8 notDone;

    g_gearShopTransitionState.delta.cameraX = g_gearShopTransitionState.delta.cameraY = g_gearShopTransitionState.delta.gearY = xTotal = yTotal = 0;

    if(g_gearShopTransitionState.target.cameraX >= g_gearShopTransitionState.start.cameraX) {
        g_gearShopTransitionState.step.cameraX = g_gearShopTransitionState.target.cameraX - g_gearShopTransitionState.start.cameraX;
        g_gearShopTransitionState.isCameraPanningLeft = FALSE;
    } else {
        g_gearShopTransitionState.step.cameraX = g_gearShopTransitionState.target.cameraX - g_gearShopTransitionState.start.cameraX;
        g_gearShopTransitionState.isCameraPanningLeft = TRUE;
    }

    if(g_gearShopTransitionState.target.cameraY >= g_gearShopTransitionState.start.cameraY) {
        g_gearShopTransitionState.step.cameraY = g_gearShopTransitionState.target.cameraY - g_gearShopTransitionState.start.cameraY;
        g_gearShopTransitionState.isCameraPanningDown = FALSE;
    } else {
        g_gearShopTransitionState.step.cameraY = g_gearShopTransitionState.target.cameraY - g_gearShopTransitionState.start.cameraY;
        g_gearShopTransitionState.isCameraPanningDown = TRUE;
    }

    if(g_gearShopTransitionState.step.cameraX < 0) {
        g_gearShopTransitionState.step.cameraX = (~g_gearShopTransitionState.step.cameraX)+1;
    }

    if (g_gearShopTransitionState.step.cameraY < 0) {
        g_gearShopTransitionState.step.cameraY = ~g_gearShopTransitionState.step.cameraY + 1;
    }

    if(g_gearShopTransitionState.step.cameraX >= g_gearShopTransitionState.step.cameraY) {

        g_gearShopTransitionState.step.cameraY = (g_gearShopTransitionState.step.cameraY << 16) / g_gearShopTransitionState.step.cameraX;
        g_gearShopTransitionState.step.cameraX = 0x10000;
    } else {

        g_gearShopTransitionState.step.cameraX = (g_gearShopTransitionState.step.cameraX << 16) / g_gearShopTransitionState.step.cameraY;
        g_gearShopTransitionState.step.cameraY = 0x10000;
    }

    notDone = TRUE;
    while(notDone) {
        for(i = 0; i < g_gearShopTransitionState.stepFactor; i++) {
            g_gearShopTransitionState.delta.cameraX += g_gearShopTransitionState.step.cameraX;
        }

        if(g_gearShopTransitionState.isCameraPanningLeft == FALSE) {
            if( (g_gearShopTransitionState.delta.cameraX / 0x10000) + g_gearShopTransitionState.start.cameraX >= g_gearShopTransitionState.target.cameraX ) {
                notDone = FALSE;
            } else {
                xTotal++;
            }
        } else {
            if(g_gearShopTransitionState.target.cameraX >= (g_gearShopTransitionState.start.cameraX - (g_gearShopTransitionState.delta.cameraX / 0x10000))) {
                notDone = FALSE;
            } else {
                xTotal += 1;
            }
        }
    }

    notDone = TRUE;
    while(notDone) {
        for(i = 0; i < g_gearShopTransitionState.stepFactor; i++) {
            g_gearShopTransitionState.delta.cameraY += g_gearShopTransitionState.step.cameraY;
        }

        if(g_gearShopTransitionState.isCameraPanningDown == FALSE) {
            if (((g_gearShopTransitionState.delta.cameraY / 0x10000) + g_gearShopTransitionState.start.cameraY) >= g_gearShopTransitionState.target.cameraY) {
                notDone = FALSE;
            } else {
                yTotal++;
            }
        } else {
            if( g_gearShopTransitionState.target.cameraY >= (g_gearShopTransitionState.start.cameraY - (g_gearShopTransitionState.delta.cameraY / 0x10000) )) {
                notDone = FALSE;
            } else {
                yTotal++;
            }
        }
    }

    if(xTotal < yTotal)
        xTotal = yTotal;

    if (g_gearShopTransitionState.target.gearY >= g_gearShopTransitionState.start.gearY) {
        g_gearShopTransitionState.step.gearY = g_gearShopTransitionState.target.gearY - g_gearShopTransitionState.start.gearY;
        g_gearShopTransitionState.isGearMovingDown = FALSE;
    } else {
        g_gearShopTransitionState.step.gearY = g_gearShopTransitionState.target.gearY - g_gearShopTransitionState.start.gearY;
        g_gearShopTransitionState.isGearMovingDown = TRUE;
    }

    if (g_gearShopTransitionState.step.gearY < 0) {
        g_gearShopTransitionState.step.gearY = ~g_gearShopTransitionState.step.gearY + 1;
    }

    g_gearShopTransitionState.delta.gearY = 0;
    g_gearShopTransitionState.delta.cameraY = 0;
    g_gearShopTransitionState.delta.cameraX = 0;

    g_gearShopTransitionState.step.gearY = (g_gearShopTransitionState.step.gearY << 0x10) / xTotal;
}


/*
 * In GearShopMenu, g_Menu->transitionEffectState is a bitmask to track which directional vectors need to be handled.
 * This function checks for each of these flags, clearing them when they are done processing.
 */

void GearShopMenuUpdateCameraTransition(void) {
    int i;

    if (g_Menu->transitionEffectState & EFFECTSTATE_UPDATE_X) {
        for(i = 0; i < g_gearShopTransitionState.stepFactor; i++) {
            g_gearShopTransitionState.delta.cameraX += g_gearShopTransitionState.step.cameraX;
        }

        if (g_gearShopTransitionState.isCameraPanningLeft == 0) {
            if (g_gearShopTransitionState.delta.cameraX / 0x10000 + g_gearShopTransitionState.start.cameraX < g_gearShopTransitionState.target.cameraX) {
            g_Menu->cameraPosition.vz = g_gearShopTransitionState.delta.cameraX / 0x10000 + g_gearShopTransitionState.start.cameraX;
            } else {
                g_Menu->cameraPosition.vz = g_gearShopTransitionState.target.cameraX;
                g_Menu->transitionEffectState &= EFFECTSTATE_UPDATE_Y|EFFECTSTATE_UPDATE_Z;
            }
        } else {

            if (g_gearShopTransitionState.target.cameraX >= g_gearShopTransitionState.start.cameraX - g_gearShopTransitionState.delta.cameraX / 0x10000) {
                g_Menu->cameraPosition.vz = g_gearShopTransitionState.target.cameraX;
                g_Menu->transitionEffectState &= EFFECTSTATE_UPDATE_Y|EFFECTSTATE_UPDATE_Z;
            } else {
                g_Menu->cameraPosition.vz = g_gearShopTransitionState.start.cameraX - g_gearShopTransitionState.delta.cameraX / 0x10000;
            }
        }
    }
    if (g_Menu->transitionEffectState & EFFECTSTATE_UPDATE_Y) {
        for(i = 0; i < g_gearShopTransitionState.stepFactor; i++) {
            g_gearShopTransitionState.delta.cameraY += g_gearShopTransitionState.step.cameraY;
        }

        if (g_gearShopTransitionState.isCameraPanningDown == 0) {

            if (g_gearShopTransitionState.delta.cameraY / 0x10000 + g_gearShopTransitionState.start.cameraY < g_gearShopTransitionState.target.cameraY) {
                g_Menu->cameraPosition.vy = g_gearShopTransitionState.delta.cameraY / 0x10000 + g_gearShopTransitionState.start.cameraY;
            } else {
                g_Menu->cameraPosition.vy = g_gearShopTransitionState.target.cameraY;
                g_Menu->transitionEffectState &= EFFECTSTATE_UPDATE_X|EFFECTSTATE_UPDATE_Z;
            }
        } else {

            if (g_gearShopTransitionState.target.cameraY >= g_gearShopTransitionState.start.cameraY - g_gearShopTransitionState.delta.cameraY / 0x10000) {
                g_Menu->cameraPosition.vy = g_gearShopTransitionState.target.cameraY;
                g_Menu->transitionEffectState &= EFFECTSTATE_UPDATE_X|EFFECTSTATE_UPDATE_Z;
            } else {
                g_Menu->cameraPosition.vy = g_gearShopTransitionState.start.cameraY - g_gearShopTransitionState.delta.cameraY / 0x10000;
            }
        }
    }
    if (g_Menu->transitionEffectState & EFFECTSTATE_UPDATE_Z) {
        g_gearShopTransitionState.delta.gearY += g_gearShopTransitionState.step.gearY;

        if (g_gearShopTransitionState.isGearMovingDown == 0) {
            if (g_gearShopTransitionState.start.gearY + g_gearShopTransitionState.delta.gearY / 0x10000 < g_gearShopTransitionState.target.gearY) {
                g_LibGearModels[1]->pSkeleton->rotation.vy = g_gearShopTransitionState.delta.gearY / 0x10000 + g_gearShopTransitionState.start.gearY;
            } else {
                g_LibGearModels[1]->pSkeleton->rotation.vy = g_gearShopTransitionState.target.gearY;
                g_Menu->transitionEffectState &= EFFECTSTATE_UPDATE_X|EFFECTSTATE_UPDATE_Y;
            }
        } else {
            if (g_gearShopTransitionState.target.gearY >= g_gearShopTransitionState.start.gearY - g_gearShopTransitionState.delta.gearY / 0x10000) {
                g_LibGearModels[1]->pSkeleton->rotation.vy = g_gearShopTransitionState.target.gearY;
                g_Menu->transitionEffectState &= EFFECTSTATE_UPDATE_X|EFFECTSTATE_UPDATE_Y;
            } else {
                g_LibGearModels[1]->pSkeleton->rotation.vy = g_gearShopTransitionState.start.gearY - g_gearShopTransitionState.delta.gearY / 0x10000;
            }
        }
    }
}


void GearShopMenuUpdateCameraMatrices(void) {
    GearShopMenuUpdateCameraTransition();
    RotMatrix(&g_Menu->modelRotation, &g_Menu->modelMatrix);
    TransMatrix(&g_Menu->modelMatrix, &g_Menu->cameraPosition);
    SetRotMatrix(& g_Menu->modelMatrix);
    SetTransMatrix(&g_Menu->modelMatrix);
    RotMatrix(&g_Menu->rotation, &g_Menu->matTransform);
    TransMatrix(&g_Menu->matTransform, &g_Menu->translation);
    SetRotMatrix(&g_Menu->matTransform);
    SetTransMatrix(&g_Menu->matTransform);
}
#define LETTER_WIDTH 0x8
#define LETTER_HEIGHT 0x10


// Debug function drawing X, Y, Z, A, G, S values
void GearShopMenuRenderDebugValues(void) {
    int values[6];
    int i;
    int j;
    int digitsOffset;
    int curValue;

    if ((g_GearShopDebugEnabled != 0) && ((u8) g_Menu->pGearModelArchiveData[1]->isModelCreated != 0)) {
        // X, Y, Z letters
        MenuResourceBuildScaledPolys(g_Menu->resources, 0x21, &g_GearShopDebugDigitPrims[0], g_Menu->renderContext, 0x10, 0x10, 0x1000U);
        MenuResourceBuildScaledPolys(g_Menu->resources, 0x22, &g_GearShopDebugDigitPrims[2], g_Menu->renderContext, 0x10, 0x20, 0x1000U);
        MenuResourceBuildScaledPolys(g_Menu->resources, 0x23, &g_GearShopDebugDigitPrims[4], g_Menu->renderContext, 0x10, 0x30, 0x1000U);
        // A, G, S letters
        MenuResourceBuildScaledPolys(g_Menu->resources, 0xA, &g_GearShopDebugDigitPrims[6], g_Menu->renderContext, 0x10, 0x40, 0x1000U);
        MenuResourceBuildScaledPolys(g_Menu->resources, 0x10, &g_GearShopDebugDigitPrims[8], g_Menu->renderContext, 0x10, 0x50, 0x1000U);
        MenuResourceBuildScaledPolys(g_Menu->resources, 0x1C, &g_GearShopDebugDigitPrims[10], g_Menu->renderContext, 0x10, 0x60, 0x1000U);

        MenuResourceBuildScaledPolys(g_Menu->resources, MENU_TEX_PLUS, &g_GearShopDebugDigitPrims[12], g_Menu->renderContext, 0xA0, 0x64, 0x1000U);
        values[0] = g_Menu->cameraPosition.vx;
        values[1] = g_Menu->cameraPosition.vy;
        values[2] = g_Menu->cameraPosition.vz;
        values[3] = g_LibGearModels[1]->pSkeleton->rotation.vy;
        values[4] = g_LibGearModels[1]->groundY;
        values[5] = g_LibGearModels[1]->scale;

        g_GearShopDebugPrimCount = 7; // poly count

        // There's 6 values to process in total (X, Y, Z, A, G, S)
        for(i = 0; i < 6; i++) {
            curValue = values[i];
            digitsOffset = 0;

            // Negative value, add a minus symbol to it first
            if (curValue < 0) {
                digitsOffset = 1;
                g_GearShopDebugPrimCount += MenuResourceBuildScaledPolys(
                    g_Menu->resources,
                    MENU_TEX_MINUS,
                    &g_GearShopDebugDigitPrims[g_GearShopDebugPrimCount * 2],
                    g_Menu->renderContext,
                    0x30, LETTER_HEIGHT * (i + 1),
                    0x1000
                );
                curValue = ~values[i] + 1;
            }
            // Parse value to string and create primitives for it
            GearShopMenuParseNumberToDigits(curValue);
           //;
            for (j = 0; j < MENU_MAX_DIGITS; j++) {
                if (g_Menu->digits[j] != MENU_DIGIT_NONE) {
                    g_GearShopDebugPrimCount += MenuResourceBuildScaledPolys(
                        g_Menu->resources,
                        g_Menu->digits[j],
                        &g_GearShopDebugDigitPrims[g_GearShopDebugPrimCount * 2],
                        g_Menu->renderContext,
                        (LETTER_WIDTH * digitsOffset++) + 0x30,
                        LETTER_HEIGHT * (i + 1),
                        0x1000
                    );
                }
            }
        }
        // Render the values
        GearShopMenuRenderString(g_GearShopDebugPrimCount, &g_GearShopDebugDigitPrims[0], g_Menu->renderContext);
    }
}

void GearShopMenuUpdateAndRender(void) {
    if (*g_DebuggerState != -1) {
        pollhost();
    }

    GearShopMenuPollInput();
    GameCheckAndHandleSoftReset();

    g_Menu->pGfxEnv = (g_Menu->pGfxEnv == g_Menu->gfxEnvs) ? &g_Menu->gfxEnvs[1] : g_Menu->gfxEnvs;
    g_Menu->renderContext = g_Menu->renderContext == 0;
    ClearOTagR((u32 *)g_Menu->pGfxEnv->ot, ARRAY_COUNT(g_Menu->pGfxEnv->ot));
    ClearOTagR(g_Menu->pGfxEnv->otBuffer, 0x400);
    GearShopMenuUpdateCameraMatrices();
    GearShopMenuRenderDebugValues();
    GearShopMenuRender();
    DrawSync(0);
    Vsync(0);

    PutDrawEnv(&g_Menu->pGfxEnv->drawEnv);
    PutDispEnv(&g_Menu->pGfxEnv->dispEnv);
    ClearImage(&g_Menu->pGfxEnv->drawEnv.clip, 0U, 0U, 0U);
    AddPrims(g_Menu->pGfxEnv->otBuffer, &g_Menu->pGfxEnv->ot[0xF], g_Menu->pGfxEnv->ot);
    DrawOTag(&g_Menu->pGfxEnv->otBuffer[0x3FF]);
}

void GearShopMenuInitializePointerCursors(u8 mode) {
    int i;

    g_Menu->pCursors = HeapAlloc(sizeof(MenuPointerCursors), 0);
    bzero((u8 *)g_Menu->pCursors, sizeof(MenuPointerCursors));

    switch(mode) {
        case 0:
            g_Menu->pManager->shouldRenderCursors = TRUE;
            g_Menu->pCursors->shouldUpdatePosition[0] = TRUE;
            g_Menu->pCursors->shouldUpdatePosition[1] = TRUE;
        case 2:
            for(i = 0; i < MENU_MAX_NUM_CURSORS; i++) {
                MenuResourceBuildScaledPolys(
                    g_Menu->resources,
                    MENU_TEX_POINTER_CURSOR,
                    &g_Menu->pCursors->polysCursor[i*2],
                    g_Menu->renderContext,
                    g_GearShopPointerCursorInitX[i],
                    g_GearShopPointerCursorInitY[i],
                    0x800
                );
                g_Menu->pCursors->renderContexts[i] = g_Menu->renderContext;
            }
            break;
        case 3:
            MenuResourceBuildScaledPolys(
                g_Menu->resources,
                MENU_TEX_POINTER_CURSOR,
                &g_Menu->pCursors->polysCursor[0],
                g_Menu->renderContext, 0, 0, 0x800
            );
            g_Menu->pCursors->renderContexts[0] = g_Menu->renderContext;
            g_Menu->pManager->shouldRenderCursors = TRUE;
        case 1:
            break;
    }
}

void GearShopMenuFreePointerCursors(void) {
    g_Menu->pManager->shouldRenderCursors = 0;
    GearShopMenuUpdateAndRender();
    HeapFree(g_Menu->pCursors);
}

void GearShopMenuNoOp(void) {
}

void GearShopMenuNoOp2(void) {
}

void GearShopMenuConfirmationWindowInitialize(u8 stringIndex) {
    MenuWindowParameters* pWindowParams;
    MenuString* pString;
    int i;
    int xPosition;

    xPosition = 0x50;

    GearShopMenuInitializeWindow(MENU_CONFIRMATION_WINDOW_INDEX, 0x42, 0x46, 0xC0, 0x40, 1, 1, 4, 0);
    pWindowParams = g_Menu->windowParameters[MENU_CONFIRMATION_WINDOW_INDEX];
    while (!pWindowParams->isOpen) {
        GearShopMenuUpdateAndRender();
    }

    for (i = 0; i < 4; i++) {
        g_Menu->modalStrings[i] = HeapAlloc(sizeof(MenuString), 0);
        bzero((u8 *)g_Menu->modalStrings[i], sizeof(MenuString));

        // Even indices
        if (!(i & 1)) {
            // Buffer size = FONT_LETTER_HEIGHT * 57 * 2
            g_Menu->modalStrings[i]->pVramBuffer = HeapAlloc(0x5CA, 0);
            g_Menu->modalStrings[i]->vramDest.x = 320;
            g_Menu->modalStrings[i]->vramDest.y = ((i / 2) * FONT_LETTER_HEIGHT) + 78;
            g_Menu->modalStrings[i]->vramDest.w = 58;
            g_Menu->modalStrings[i]->vramDest.h = FONT_LETTER_HEIGHT;
            continue;
        }

        // Odd indices, share VRAM buffer w/ prev entry
        g_Menu->modalStrings[i]->pVramBuffer = g_Menu->modalStrings[i - 1]->pVramBuffer;
    }

    // Render strings to text areas
    for (i = 0; i < 3; i++) {
        pString = g_Menu->modalStrings[i];
        pString->width = SystemRenderStringEntry(
            GetStringEntry(g_Menu->pStringBank, stringIndex + i),
            pString->pVramBuffer, 0x36, i % 2
        );
        GearShopMenuSetStringPrimitives(pString, i, 0, 0);
        GearShopMenuSetQuadVertices(
            pString->vertices,
            xPosition,
            (i * 16) + 0x50,
            pString->width,
            FONT_LETTER_HEIGHT
        );
        setUV4(
            &pString->polys[g_Menu->renderContext],
            0,                (i / 2) * FONT_LETTER_HEIGHT + 0x4E,
            pString->width,   (i / 2) * FONT_LETTER_HEIGHT + 0x4E,
            0,                (i / 2) * FONT_LETTER_HEIGHT + 0x5B,
            pString->width,   (i / 2) * FONT_LETTER_HEIGHT + 0x5B
        );
        pString->renderContext = g_Menu->renderContext;
        pString->hasVertices = 1;
    }

    // Transfer text areas to VRAM
    LoadImage(&g_Menu->modalStrings[0]->vramDest, g_Menu->modalStrings[0]->pVramBuffer);
    LoadImage(&g_Menu->modalStrings[2]->vramDest, g_Menu->modalStrings[2]->pVramBuffer);
    DrawSync(0);

    g_Menu->pManager->shouldRenderModalStrings = 1;
    HeapFree(g_Menu->modalStrings[0]->pVramBuffer);
    HeapFree(g_Menu->modalStrings[2]->pVramBuffer);
    if (g_Menu->pManager->finalPriceRenderState == MENU_FINAL_PRICE_BUILT) {
        g_Menu->pManager->finalPriceRenderState = MENU_FINAL_PRICE_DRAWN;
    }
    GearShopMenuUpdateAndRender();
    GearShopMenuUpdateAndRender();
}

void GearShopMenuConfirmationWindowFree(void) {
    int i;

    if (g_Menu->pManager->shouldRenderWindow[MENU_CONFIRMATION_WINDOW_INDEX]) {
        GearShopMenuFreeWindow(MENU_CONFIRMATION_WINDOW_INDEX);

        g_Menu->pManager->shouldRenderModalStrings = 0;

        for(i = 0; i < 4; i++) {
            HeapFree(g_Menu->modalStrings[i]);
        }
    }
    g_Menu->pManager->finalPriceRenderState = MENU_FINAL_PRICE_OFF;
    GearShopMenuUpdateAndRender();
}

u_char GearShopMenuConfirmationWindowGetChoice(u_char isConfirmationPrompt, u8 isYesNo) {
    u_char choice;
    u_char isRunning;
    u_char curTimer;

    isRunning = TRUE;
    choice = MENU_CHOICE_NO;
    curTimer = MENU_MODAL_TIMEOUT_FRAMES;

    while (isRunning) {
        if (!isConfirmationPrompt) {
            g_Menu->pCursors->shouldRender[2] = FALSE;
            g_Menu->pCursors->shouldRender[3] = FALSE;

            // Was any button pressed?
            if (g_Menu->input != MENU_INPUT_IDLE)
                break;

            curTimer--;
            if (curTimer == 0)
                break;
        }
        
        GearShopMenuUpdateAndRender();
        switch (g_Menu->input) {
            case MENU_INPUT_CONFIRM:
                GearShopMenuPlaySoundEffect(MENU_SOUND_CONFIRM);
                isRunning = FALSE;
                break;
            case MENU_INPUT_BACK:
                choice = MENU_CHOICE_NO;
                isRunning = FALSE;
                break;
            case MENU_INPUT_LEFT:
                if (isYesNo == 0)
                    break;
                g_Menu->pCursors->shouldRender[2] = TRUE;
                g_Menu->pCursors->shouldRender[3] = FALSE;
                choice = MENU_CHOICE_YES;
                break;
            case MENU_INPUT_RIGHT:
                if (isYesNo == 0)
                    break;
                g_Menu->pCursors->shouldRender[2] = FALSE;
                g_Menu->pCursors->shouldRender[3] = TRUE;
                choice = MENU_CHOICE_NO;
                break;
        }
    }
    g_Menu->pCursors->shouldRender[2] = FALSE;
    g_Menu->pCursors->shouldRender[3] = FALSE;

    
    return choice;
}

#define STRING_ID_NONE 0xFF

/*
 * Display a modal yes/no dialog
 *
 * firstLine: string ID of the contents of the modal (required)
 * secondLine: an optional second line of text, set to STRING_ID_NONE to disable
 * isConfirmationPrompt: if true, presents and handles yes/no prompts. if false, the modal is presented
 * for up to 1 second and dismisses on any keypress.
 *
 * If secondLine is not STRING_ID_NONE, the first line of text will be displayed as a simple "OK" modal, after
 * which the yes/no prompt will be presented with the contents of `secondLine`.
 * returns 1 for yes, 0 for no.
 */

s32 GearShopMenuShowModal(u8 firstLine, s32 secondLine, s32 isConfirmationPrompt) {
    u8 isYesNo = TRUE;
    u8 result;

    GearShopMenuConfirmationWindowInitialize(firstLine);
    if ((u8)secondLine == STRING_ID_NONE) {
        g_Menu->pCursors->shouldRender[3] = TRUE;
    } else {
        g_Menu->pCursors->shouldRender[2] = FALSE;
        isYesNo = FALSE;
        g_Menu->pCursors->shouldRender[3] = FALSE;
    }

    result = GearShopMenuConfirmationWindowGetChoice(isConfirmationPrompt, isYesNo);
    GearShopMenuConfirmationWindowFree();

    if ((u8)secondLine != STRING_ID_NONE) {
        g_Menu->pCursors->shouldRender[3] = TRUE;
        GearShopMenuConfirmationWindowInitialize(secondLine);
        g_Menu->pCursors->shouldRender[3] = TRUE;
        result = GearShopMenuConfirmationWindowGetChoice(isConfirmationPrompt, TRUE);
        GearShopMenuConfirmationWindowFree();
    }
    return result;
}

void GearShopMenuFree(void) {
    GearShopMenuUpdateAndRender();
    GearShopMenuUpdateAndRender();
    g_Menu->shouldDrawMenu = FALSE;
    GearShopMenuUpdateAndRender();
    do {
        GearShopMenuUpdateAndRender();
    } while (g_Menu->renderContext);
    GearShopMenuCardDataManager(MENU_DATA_FREE);
    GearShopMenuManagerManager(MENU_DATA_FREE);
    GearShopMenuSelectionMenuManager(MENU_DATA_FREE);
    GearShopMenuSubMenuPrimsManager(MENU_DATA_FREE);
    GearShopMenuDressingRoomManager(MENU_DATA_FREE);
    GearShopMenuCursorPrimsManager(MENU_DATA_FREE);
    GearShopMenuShopDataManager(SHOP_DATA_FREE);
    GearShopMenuShopManager(MENU_DATA_FREE);
    GearShopMenuGearStatusPanelManager(MENU_DATA_FREE);
    HeapFree(g_Menu->resources);
    HeapFree(g_Menu->pStringBank);
    HeapFree(g_Menu->titleStrings[0].pVramBuffer);
    if (g_MenuDebugEnabled) {
        SoundStopElementsForSoundFile(g_Menu->pSoundFile);
        GearShopMenuUpdateAndRender();
        SoundRemoveSedsEntry(g_Menu->pSoundFile);
        GearShopMenuUpdateAndRender();
        HeapFree(g_Menu->pSoundFile);
    }
    GearShopMenuUnusedBufferManager(MENU_DATA_FREE);
    HeapFree(g_Menu);
}

void GearShopMenuRenderMenuStringsToVram(s32 count, MenuString *menuString, s8 *pStringIds, s8 *unused) {
    GearShopMenuRenderStringsToVram(menuString, pStringIds, 2, (u8)count);
}

void GearShopMenuClearBytes(u8 count, s8* buffer) {
    int i;

    for(i = 0; i < count; i++) {
        buffer[i] = 0;
    }
}

void GearShopMenuSetMenuStringPosition(s32 count, MenuString *pStringList, s32 unused, int* pPaddingOffsets, u8 *pShouldRenderStrings, u8 choice, u8 scrollOffset, u8 useFixedPosition) {
    switch(useFixedPosition) {
        case FALSE:
            GearShopMenuClearBytes(count, pShouldRenderStrings);

            setXY4(&pStringList[choice].polys[g_Menu->renderContext],
                (g_SelectionCursorX[scrollOffset + choice]) + (22 + pPaddingOffsets[choice]), // x0
                g_SelectionCursorY[scrollOffset + choice] - 34, // y0

                pStringList[choice].width + ((g_SelectionCursorX[scrollOffset + choice]) + (22 + pPaddingOffsets[choice])), // x1
                g_SelectionCursorY[scrollOffset + choice] - 34, // y1

                (g_SelectionCursorX[scrollOffset + choice]) + (22 + pPaddingOffsets[choice]), // x2
                g_SelectionCursorY[scrollOffset + choice] - 21, // y2

                pStringList[choice].width + ((g_SelectionCursorX[scrollOffset + choice]) + (22 + pPaddingOffsets[choice])), // x3
                g_SelectionCursorY[scrollOffset + choice] - 21 // y3
            );
            break;
        case TRUE:

            if(choice) {
                setXY4(&pStringList[choice].polys[g_Menu->renderContext],
                       206, 126,
                       pStringList[0].width + 206, 126,
                       206, 139,
                       pStringList[0].width + 206, 139
                );
            } else {
                setXY4(&pStringList[choice].polys[g_Menu->renderContext],
                       236, 126,
                       pStringList[choice].width + 236, 126,
                       236, 139,
                       pStringList[choice].width + 236, 139
                );
            }
            break;

    }
    pStringList[choice].renderContext = g_Menu->renderContext;
    pShouldRenderStrings[choice] = 1;
}

void GearShopMenuRevealSelectionMenu(int count, int* pResourceIDs) {
    int i, j;

    g_Menu->pSelectionMenu->isDisabled = FALSE;
    g_Menu->pSelectionMenu->isDisabledRendered = FALSE;

    g_Menu->pManager->shouldRenderSelectionMenu = TRUE;

    for (i = 1; i <= count; i++) {
        if (i != count) {
            g_Menu->pSelectionMenu->numCursors = 0;
            for(j = 0; j < i; j++) {
                g_Menu->pSelectionMenu->numCursors += MenuResourceBuildScaledPolys(
                    g_Menu->resources,
                    pResourceIDs[j * 2],
                    &g_Menu->pSelectionMenu->polysCursors[g_Menu->pSelectionMenu->numCursors*2],
                    g_Menu->renderContext,
                    0xA0,
                    0x96,
                    0x1000
                );
            }
            g_Menu->pSelectionMenu->cursorsRenderCtx = g_Menu->renderContext;
        }

        g_Menu->pSelectionMenu->numTexts = 0;

        if (i != 1) {
            for (j = 0; j < i - 1; j++) {
                g_Menu->pSelectionMenu->numTexts += MenuResourceBuildScaledPolys(
                    g_Menu->resources,
                    pResourceIDs[j * 2 + 1],
                    &g_Menu->pSelectionMenu->polysTexts[g_Menu->pSelectionMenu->numTexts*2],
                    g_Menu->renderContext,
                    0xA0,
                    0x96,
                    0x1000
                );
            }
            g_Menu->pSelectionMenu->textsRenderCtx = g_Menu->renderContext;
        }

        for(j = 0; j < 2; j++) {
            GearShopMenuUpdateAndRender();
        }
    }
}

void GearShopMenuRevealSubMenuChoicePrims(u_char offset) {
    int i;
    int j;
    int resourceID; 
    int shouldUpdateAndRender;
    
    shouldUpdateAndRender = TRUE;
    
    g_Menu->pSelectionMenu->isDisabled = FALSE;
    g_Menu->pSelectionMenu->isDisabledRendered = FALSE;
    
    g_Menu->pSubmenuPrims->polys0PrimCount = 0;
    g_Menu->pSubmenuPrims->polys500PrimCount = 0;
    
    g_Menu->pManager->shouldRenderSubmenuStrings = TRUE;
    
    for (i = 1; i < MAX_NUM_SUBMENU_OPTIONS + 1; i++) {
        g_Menu->pSubmenuPrims->polys0PrimCount = 0;
        g_Menu->subMenuNumChoices = 0;
        
        for (j = 0; j < i; j++) {
            if (g_GearShopSubmenuTextureIds[((offset + g_Menu->mainMenuChoice) * MENU_SUBMENU_TEXTURE_STRIDE) + (j * 2)] != MENU_RESOURCE_NONE) {
                g_Menu->pSubmenuPrims->polys0PrimCount += MenuResourceBuildScaledPolys(
                    g_Menu->resources, 
                    g_GearShopSubmenuTextureIds[((offset + g_Menu->mainMenuChoice) * MENU_SUBMENU_TEXTURE_STRIDE) + (j * 2)],
                    &g_Menu->pSubmenuPrims->polys0[g_Menu->pSubmenuPrims->polys0PrimCount * 2], 
                    g_Menu->renderContext,
                    0xA0, 0x96,
                    0x1000
                );
                g_Menu->subMenuNumChoices++;
            } else {
                shouldUpdateAndRender = FALSE;
            }
        }
        
        g_Menu->pSubmenuPrims->polys0RenderCtx = g_Menu->renderContext;
        if (shouldUpdateAndRender) {
            for (j = 0; j < 2; j++) {
                GearShopMenuUpdateAndRender();
            }
        }
        
        g_Menu->pSubmenuPrims->polys500PrimCount = 0;
        for (j = 0; j < i; j++) {
            if (g_GearShopSubmenuTextureIds[((offset + g_Menu->mainMenuChoice) * MENU_SUBMENU_TEXTURE_STRIDE) + j * 2] != MENU_RESOURCE_NONE) {
                g_Menu->pSubmenuPrims->polys500PrimCount += MenuResourceBuildScaledPolys(
                    g_Menu->resources, 
                    g_GearShopSubmenuTextureIds[((offset + g_Menu->mainMenuChoice) * MENU_SUBMENU_TEXTURE_STRIDE) + j * 2 + 1],
                    &g_Menu->pSubmenuPrims->polys500[g_Menu->pSubmenuPrims->polys500PrimCount * 2],
                    g_Menu->renderContext,
                    0xA0, 0x96, 
                    0x1000
                );
            }
        }
        
        g_Menu->pSubmenuPrims->polys500RenderCtx = g_Menu->renderContext;
        if (shouldUpdateAndRender) {
            for (j = 0; j < 2; j++) {
                GearShopMenuUpdateAndRender();
            }
        }
    }
}

void GearShopMenuSetSelectionMenuPrims(u8 count, u8 currentChoice, s32* pTextureIds) {
    s32 i;
    s32* pTexturePair;
    int cursorTextureId;

    g_Menu->pSelectionMenu->numCursors = 0;
    g_Menu->pSelectionMenu->numTexts = 0;

    for(i = 0; i < count; i++) {
        pTexturePair = &pTextureIds[i*2];

        if(i == currentChoice) {
            cursorTextureId = FONT_LETTER_HEIGHT + pTexturePair[TEX_PAIR_CURSOR];
        } else {
            cursorTextureId = pTexturePair[TEX_PAIR_CURSOR];
        }

        g_Menu->pSelectionMenu->numCursors += MenuResourceBuildScaledPolys(g_Menu->resources,
                                                            cursorTextureId,
                                                            &g_Menu->pSelectionMenu->polysCursors[g_Menu->pSelectionMenu->numCursors * 2],
                                                            g_Menu->renderContext,
                                                            0xA0,
                                                            0x96,
                                                            0x1000
                                                           );
        g_Menu->pSelectionMenu->numTexts += MenuResourceBuildScaledPolys(g_Menu->resources,
                                                          pTexturePair[TEX_PAIR_TEXT],
                                                          &g_Menu->pSelectionMenu->polysTexts[g_Menu->pSelectionMenu->numTexts * 2],
                                                          g_Menu->renderContext,
                                                          0xA0,
                                                          0x96,
                                                          0x1000
                                                         );
    }
    g_Menu->pSelectionMenu->cursorsRenderCtx = g_Menu->renderContext;
    g_Menu->pSelectionMenu->textsRenderCtx = g_Menu->renderContext;
    GearShopMenuMovePointerCursor(currentChoice, 1);
    g_Menu->pManager->shouldRenderPointerCursor = 1;
}

void GearShopMenuSetSubMenuChoicePrims(u_char offset) {
    int i;
    int index;

    g_Menu->pSubmenuPrims->polys0PrimCount = 0;
    g_Menu->pSubmenuPrims->polys500PrimCount = 0;

    for(i = 0; i < g_Menu->subMenuNumChoices; i++) {
        // The ball cursor for the menu option
        if(i == g_Menu->subMenuChoice) {
            // Active / selected variant
            index = g_GearShopSubmenuTextureIds[((offset + g_Menu->mainMenuChoice) * MENU_SUBMENU_TEXTURE_STRIDE) + (i * 2)] + FONT_LETTER_HEIGHT;
        } else {
            // Inactive / non-selected variant
            index = g_GearShopSubmenuTextureIds[((offset + g_Menu->mainMenuChoice) * MENU_SUBMENU_TEXTURE_STRIDE) + (i * 2)];
        }

        g_Menu->pSubmenuPrims->polys0PrimCount += MenuResourceBuildScaledPolys(
            g_Menu->resources,
            index,
            &g_Menu->pSubmenuPrims->polys0[g_Menu->pSubmenuPrims->polys0PrimCount * 2],
            g_Menu->renderContext,
            0xA0,
            0x96,
            0x1000
        );

        // The string texture for the menu option
        g_Menu->pSubmenuPrims->polys500PrimCount += MenuResourceBuildScaledPolys(
            g_Menu->resources,
            g_GearShopSubmenuTextTextureIds[((offset + g_Menu->mainMenuChoice) * MENU_SUBMENU_TEXTURE_STRIDE) + (i * 2)],
            &g_Menu->pSubmenuPrims->polys500[g_Menu->pSubmenuPrims->polys500PrimCount*2],
            g_Menu->renderContext,
            0xA0,
            0x96,
            0x1000
        );
    }

    g_Menu->pSubmenuPrims->polys0RenderCtx = g_Menu->renderContext;
    g_Menu->pSubmenuPrims->polys500RenderCtx = g_Menu->renderContext;
    GearShopMenuMovePointerCursor(g_Menu->subMenuChoice + MENU_GEAR_SHOP_MAIN_MENU_COUNT, 1);
    g_Menu->pManager->shouldRenderPointerCursor = TRUE;
}

u_char GearShopMenuShopModeMenuHandleSelectedOption(void) {
    u_char isRunning;
    u_char selection;

    isRunning = TRUE;
    if (g_Menu->mainMenuChoice) {
        // Always returns true?
        selection = GearShopMenuShopModeSubmenu();
    } else {
        // "Exit" option was selected
        isRunning = FALSE;
    }

    // intentionally using selection w/o intialization
    if (selection) {
        GearShopMenuNoOp2();
        GearShopMenuRenderMenuStringsToVram(MENU_GEAR_SHOP_MAIN_MENU_COUNT, g_Menu->optionStrings, &g_GearShopMainMenuStringIds[0], g_Menu->pManager->shouldRenderStrings);
    }

    // Render selection menu as active agian
    g_Menu->pSelectionMenu->isDisabled = FALSE;
    g_Menu->pSelectionMenu->isDisabledRendered = TRUE;

    g_Menu->pManager->shouldRenderPointerCursor = TRUE;
    g_Menu->pManager->unk3 = TRUE;
    g_Menu->mainMenuPrevChoice = MENU_CHOICE_NONE;
    g_Menu->pManager->shouldRenderSubmenuStrings = FALSE;
    
    return isRunning;
}

// Tune up / Buy / Sell / Exit menu
void GearShopMenuShopModeMain(void) {
    u_char isRunning;

    isRunning = TRUE;
    GearShopMenuCreateGearModel(1, g_gearShopCurrentGearId);
    g_Menu->pManager->isPanelActive[0] = 1;

    // Options here are "Tune up", "Buy", "Sell", "Exit"
    g_Menu->mainMenuChoice = MENU_MAIN_CHOICE_BUY; // Start cursor at "Buy" option
    GearShopMenuRevealSelectionMenu(5, &g_GearShopMainMenuTextureIds);

    GearShopMenuRenderMenuStringsToVram(MENU_GEAR_SHOP_MAIN_MENU_COUNT, g_Menu->optionStrings, &g_GearShopMainMenuStringIds[0], g_Menu->pManager->shouldRenderStrings);

    if (g_gearShopAvailableCharacterCount >= MENU_SHOULDER_BUTTON_MIN_CHARACTERS) {
        g_Menu->pManager->shoulderButtonUiActive = TRUE;
    }
    
    while (isRunning) {
        GearShopMenuUpdateAndRender();
        switch (g_Menu->input) {
            case MENU_INPUT_CONFIRM:
                GearShopMenuPlaySoundEffect(MENU_SOUND_CONFIRM);
                
                g_Menu->pSelectionMenu->isDisabled = TRUE;
                
                GearShopMenuHidePointerCursor();
                GearShopMenuClearBytes(MENU_GEAR_SHOP_MAIN_MENU_COUNT, g_Menu->pManager->shouldRenderStrings);
                g_Menu->pCursorPrims->shadeWidth = MENU_SUBMENU_CURSOR_SHADE_WIDTH;
                isRunning = GearShopMenuShopModeMenuHandleSelectedOption();
                g_Menu->pCursorPrims->shadeWidth = MENU_CURSOR_SHADE_WIDTH;
                break;
                
            case MENU_INPUT_BACK:
                isRunning = FALSE;
                break;
                
            case MENU_INPUT_DOWN:
                if (g_Menu->mainMenuChoice) {
                    g_Menu->mainMenuChoice--;
                } else {
                    g_Menu->mainMenuChoice = MENU_GEAR_SHOP_MAIN_MENU_COUNT - 1;
                }
                break;
                
            case MENU_INPUT_UP:
                if (++g_Menu->mainMenuChoice >= MENU_GEAR_SHOP_MAIN_MENU_COUNT) {
                    g_Menu->mainMenuChoice = 0;
                }
                break;

            case MENU_INPUT_NEXT:
                GearShopMenuChangeCurrentGear(MENU_CYCLE_TO_NEXT);
                break;
                
            case MENU_INPUT_PREV:
                GearShopMenuChangeCurrentGear(MENU_CYCLE_TO_PREV);
                break;
        }
        
        if (g_Menu->mainMenuChoice != g_Menu->mainMenuPrevChoice) {
            GearShopMenuSetSelectionMenuPrims(MENU_GEAR_SHOP_MAIN_MENU_COUNT, g_Menu->mainMenuChoice, &g_GearShopMainMenuTextureIds);
            GearShopMenuSetMenuStringPosition(MENU_GEAR_SHOP_MAIN_MENU_COUNT, g_Menu->optionStrings, &g_GearShopMainMenuStringIds[0], &g_GearShopMainMenuStringOffsets, g_Menu->pManager->shouldRenderStrings, g_Menu->mainMenuChoice, 0, 0);
            g_Menu->mainMenuPrevChoice = g_Menu->mainMenuChoice;
        }
    }
    
    g_GearShopDebugEnabled = 0;
    GearShopMenuFreeGearView();
    GearShopMenuShoulderButtonUiFree();
}

void GearShopMenuMain(void) {
    GearShopMenuCardDataManager(MENU_DATA_INITIALIZE);
    GearShopMenuManagerManager(MENU_DATA_INITIALIZE);
    GearShopMenuSelectionMenuManager(MENU_DATA_INITIALIZE);
    GearShopMenuSubMenuPrimsManager(MENU_DATA_INITIALIZE);
    GearShopMenuDressingRoomManager(MENU_DATA_INITIALIZE);
    GearShopMenuCursorPrimsManager(MENU_DATA_INITIALIZE);
    GearShopMenuUnusedBufferManager(MENU_DATA_INITIALIZE);
    GearShopMenuShopManager(MENU_DATA_INITIALIZE);
    GearShopMenuGearStatusPanelManager(MENU_DATA_INITIALIZE);
    g_Menu->pSelectionMenu->vramRect.x = MENU_SCREEN_VRAM_X;
    g_Menu->pSelectionMenu->vramRect.y = MENU_SCREEN_VRAM_Y;
    g_Menu->pSelectionMenu->vramRect.w = MENU_SCREEN_WIDTH;
    g_Menu->pSelectionMenu->vramRect.h = MENU_SCREEN_HEIGHT;
    g_Menu->pCursorPrims->shadeWidth = MENU_CURSOR_SHADE_WIDTH;
    g_Menu->translation.vz = 0x200;
    g_Menu->rotation.vz = 0;
    g_Menu->rotation.vx = 0;
    g_Menu->rotation.vy = 0;
    g_Menu->cameraPosition.vz = 0x400;
    g_Menu->modelRotation.vz = 0;
    g_Menu->modelRotation.vx = 0;
    g_Menu->modelRotation.vy = 0x400;
    g_Menu->transitionEffectState = MENU_ANIMATION_DONE;
    g_gearShopTransitionState.start.gearY = -0x400;
    g_gearShopTransitionState.target.gearY = -0x400;
    g_gearShopTransitionState.start.cameraX = 0x400;
    g_gearShopTransitionState.start.cameraY = 0;
    g_gearShopTransitionState.target.cameraX = 0x400;
    g_gearShopTransitionState.target.cameraY = 0;
    g_gearShopTransitionState.stepFactor = 0x10;
    GearShopMenuInitialize();
    GearShopMenuResetRenderContext();
    GearShopMenuInitializeMenuStrings(); // initMenuGeometry()?
    GearShopMenuInitializeCursorPrims();
    GearShopMenuInitializeWindowBorders();
    GearShopMenuLoadGearShopInventory();
    GearShopMenuInitializeGearView();
    g_Menu->pShoulderButtonUi = HeapAlloc(sizeof(MenuShoulderButtonUi), 0);
    bzero(g_Menu->pShoulderButtonUi, sizeof(MenuShoulderButtonUi));
    GearShopMenuShoulderButtonUiInitialize();
    g_Menu->shouldDrawMenu = TRUE;
    g_Menu->soundEffectsEnabled = TRUE;
    GearShopMenuShopModeMain();
    GearShopMenuFree();
}