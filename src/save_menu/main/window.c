#include "common.h"
#include "psyq/libgpu.h"
#include "system/controller.h"
#include "system/debug.h"
#include "system/math.h"
#include "system/menu.h"
#include "main/game.h"
#include "psyq/libsn.h"
#include "system/archive.h"
#include "system/string.h"
#include "system/model.h"
#include "system/graphics.h"
#include "system/memory.h"
#include "psyq/libetc.h"
#include "system/kernel.h"
#include "save_menu/menu.h"

// Menu screen size, and the offset SaveMenuSetQuadVertices subtracts to make a vertex relative
// to the centre of the screen
#define MENU_SCREEN_WIDTH 320
#define MENU_SCREEN_HEIGHT 224
#define MENU_SCREEN_CENTER_X (MENU_SCREEN_WIDTH / 2)
#define MENU_SCREEN_CENTER_Y (MENU_SCREEN_HEIGHT / 2)

// Controller START: the menu input id group in include/system/menu.h stops at SELECT
#define MENU_INPUT_START 0xB

// Longest name name entry accepts for a character and for a gear
#define SAVE_MENU_CHARACTER_NAME_LENGTH 9
#define SAVE_MENU_GEAR_NAME_LENGTH 10
// The gear whose portrait id in the table is overridden once its character has joined
#define SAVE_MENU_LATE_GEAR_INDEX 9
#define SAVE_MENU_LATE_CHARACTER_ID 10

// The name entry cursor: visible for the first half of each blink period
#define SAVE_MENU_CURSOR_BLINK_FRAMES 60
#define SAVE_MENU_CURSOR_VISIBLE_FRAMES 30
#define SAVE_MENU_CURSOR_X 0x50
#define SAVE_MENU_CURSOR_Y 0xC6
#define SAVE_MENU_LETTER_WIDTH 8

// .rodata: `const` matters - a non-const array lands in .data
const u8 g_StrGameSerial[0x10] = {0x42, 0x49, 0x53, 0x4C, 0x50, 0x53, 0x2D, 0x30,
                             0x30, 0x38, 0x30, 0x30, 0x00, 0x00, 0x00, 0x00};

extern u_short g_CharacterBitMasks[];
extern u_char g_SaveMenuStringIds[];
extern int g_PointerCursorBoxSlot[];
extern int g_PointerCursorBoxX[];
extern int g_PointerCursorBoxY[];
extern int g_PointerCursorInitX[];
extern int g_PointerCursorInitY[];

s32 SaveMenuIsCharacterFlagSet(u_short value, s32 maskIndex) {
    return g_CharacterBitMasks[maskIndex & 0xFF] & value;
}

void SaveMenuCardDataManager(u_char isInitialization) {
    if (isInitialization) {
        g_Menu->pCardData = HeapAlloc(sizeof(MenuCardData), 0);
        bzero(g_Menu->pCardData, sizeof(MenuCardData));
        return;
    }
    HeapFree(g_Menu->pCardData);
}

void SaveMenuManagerManager(u_char isInitialization) {
    if (isInitialization) {
        g_Menu->pManager = HeapAlloc(sizeof(MenuManager), 0);
        bzero(g_Menu->pManager, sizeof(MenuManager));
        return;
    }
    HeapFree(g_Menu->pManager);
}

void SaveMenuSelectionMenuManager(u_char isInitialization) {
    if (isInitialization) {
        g_Menu->pSelectionMenu = HeapAlloc(sizeof(MenuSelectionMenu), 0);
        bzero(g_Menu->pSelectionMenu, sizeof(MenuSelectionMenu));
        return;
    }
    HeapFree(g_Menu->pSelectionMenu);
}

void SaveMenuSubMenuPrimsManager(u_char isInitialization) {
    if (isInitialization) {
        g_Menu->pSubmenuPrims = HeapAlloc(sizeof(MenuSubMenuPrims), 0);
        bzero(g_Menu->pSubmenuPrims, sizeof(MenuSubMenuPrims));
        return;
    }
    HeapFree(g_Menu->pSubmenuPrims);
}

void SaveMenuDressingRoomManager(u_char isInitialization) {
    if (isInitialization) {
        g_Menu->pDressingRoom = HeapAlloc(sizeof(MenuDressingRoom), 0);
        bzero(g_Menu->pDressingRoom, sizeof(MenuDressingRoom));
        return;
    }
    HeapFree(g_Menu->pDressingRoom);
}

void SaveMenuCursorPrimsManager(u_char isInitialization) {
    if (isInitialization) {
        g_Menu->pCursorPrims = HeapAlloc(sizeof(MenuSelectionCursorPrims), 0);
        bzero(g_Menu->pCursorPrims, sizeof(MenuSelectionCursorPrims));
        return;
    }
    HeapFree(g_Menu->pCursorPrims);
}

void SaveMenuNameEntryManager(u_char isInitialization) {
    if (isInitialization) {
        g_Menu->pUnusedBuffer = HeapAlloc(sizeof(SaveMenuNameEntry), 0);
        bzero(g_Menu->pUnusedBuffer, sizeof(SaveMenuNameEntry));
        return;
    }
    HeapFree(g_Menu->pUnusedBuffer);
}

#define FIELD_TEX_COUNT(_i) ((_i) * 6) + 0
#define FIELD_TEX_PAGE(_i)  ((_i) * 6) + 1
#define FIELD_CLUT_X(_i)    ((_i) * 6) + 2
#define FIELD_CLUT_Y(_i)    ((_i) * 6) + 3
#define FIELD_TPAGE_X(_i)   ((_i) * 6) + 4
#define FIELD_TPAGE_Y(_i)   ((_i) * 6) + 5

#define SAVE_MENU_NAME_TABLE ((SaveMenuNameEntryTable*)g_Menu->pNameEntryTable)

void SaveMenuLoadResources(void) {
    TIM_IMAGE tim;
    int metadata[18];
    SoundFile* pSoundFile;

    u32* pFileHandle;
    int i;
    u8 *pData;
    u8 useGearTable;

    useGearTable = TRUE;
    pFileHandle = g_MenuResourcesFile;
    ResolveArchiveEntryPointers(pFileHandle);
    pData = LZSSHeapDecompress((void *)pFileHandle[1], 1);
    OpenTIM((void *)pData);
    ReadTIM(&g_Menu->pCardData->tim);
    memcpy(&g_Menu->pCardData->gameSerialCode, g_StrGameSerial, 0xD);
    g_Menu->pCardData->saveFileMagic[0] = 0x53;
    g_Menu->pCardData->saveFileMagic[1] = 0x43;
    g_Menu->pCardData->saveIconDisplayFlag = 0x11;
    g_Menu->pCardData->saveBlockCount = 1;
    bzero(g_Menu->pCardData->saveTitle, 0x5C);

    memmove(g_Menu->pCardData->saveIconPalette, (u8* ) g_Menu->pCardData->tim.caddr, 0x20);
    memmove(g_Menu->pCardData->saveIconImage, (u8* ) g_Menu->pCardData->tim.paddr, 0x80);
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

    g_Menu->pNameEntryTable = LZSSHeapDecompress((void *)pFileHandle[6], 1);
    if (g_ShopIndex < SAVE_MENU_CHARACTER_ARGUMENT_END) {
        SAVE_MENU_NAME_ENTRY->maxNameLength = SAVE_MENU_CHARACTER_NAME_LENGTH;
        g_Menu->pManager->currentCharacterIDs[0] = g_ShopIndex;
    } else {
        SAVE_MENU_NAME_ENTRY->maxNameLength = SAVE_MENU_GEAR_NAME_LENGTH;
        if (g_ShopIndex - SAVE_MENU_CHARACTER_ARGUMENT_END == SAVE_MENU_LATE_GEAR_INDEX &&
            (g_GameState.characterFlags & (1 << SAVE_MENU_LATE_CHARACTER_ID))) {
            g_Menu->pManager->currentCharacterIDs[0] = SAVE_MENU_LATE_CHARACTER_ID;
            useGearTable = FALSE;
        }
        if (useGearTable) {
            g_Menu->pManager->currentCharacterIDs[0] =
                (g_ShopIndex - SAVE_MENU_CHARACTER_ARGUMENT_END + SAVE_MENU_NAME_TABLE->gearPortraitIds)[0];
        }
    }
    g_Menu->nameIds[0] = (g_ShopIndex + SAVE_MENU_NAME_TABLE->nameIds)[0][0];
    g_Menu->nameIds[1] = (g_ShopIndex + SAVE_MENU_NAME_TABLE->nameIds)[0][1];
    g_Menu->nameIds[2] = (g_ShopIndex + SAVE_MENU_NAME_TABLE->nameIds)[0][2];
    HeapFree(g_Menu->pNameEntryTable);
    metadata[FIELD_TPAGE_X(1)] += 0xC;
    pData = LZSSHeapDecompress((void *)pFileHandle[5], 1);

    for(i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if(g_Menu->pManager->currentCharacterIDs[i] != CHARACTER_ID_NONE) {
            OpenTIM((void *)&pData[(g_Menu->pManager->currentCharacterIDs[i] * 0xB20)]);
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
        ArchiveSetIndex(0x10, 2);
        pSoundFile = HeapAlloc(ArchiveDecodeAlignedSize(5U), 0U);
        g_MenuSedsFile = pSoundFile;
        ArchiveReadFileToBuffer(5, (s32) pSoundFile, 0U, 0x80U);
        ArchiveCdDataSync(0);
        ArchiveSetIndex(0x10, 0);
        SoundAddSedsEntry(g_MenuSedsFile);
    }
    g_Menu->pSoundFile = g_MenuSedsFile;
    HeapFree(pFileHandle);
}

void SaveMenuInitialize(void) {
    int flags;
    int characterID;
    int i;

    g_Menu->mainMenuChoice = 4;
    g_Menu->mainMenuPrevChoice = MENU_CHOICE_NONE;
    g_Menu->cardCheckTimer = MENU_CARD_CHECK_INTERVAL_FRAMES;
    g_Menu->cardOperation = MENU_CARD_OPERATION_NO_CARD;
    g_Menu->unk335 = 0;

    flags = (g_GameState.characterFlags & g_GameState.FrMask) & MENU_CHARACTER_FLAG_MASK;
    for (i = 0; i < 0x10; i++) {
        if ((u_short)SaveMenuIsCharacterFlagSet(flags, (u_char)i)) {
            g_Menu->availableCharacters[i] = TRUE;
        } else {
            g_Menu->availableCharacters[i] = FALSE;
        }
    }

    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        characterID = g_GameState.partyMembers[i];
        if (characterID != CHARACTER_ID_NONE && g_Menu->availableCharacters[characterID]) {
            g_Menu->pManager->currentCharacterIDs[i] = characterID;
        } else {
            g_Menu->pManager->currentCharacterIDs[i] = CHARACTER_ID_NONE;
        }
    }

    SaveMenuLoadResources();
}

void SaveMenuResetRenderContext(void) {
    g_Menu->renderContext = 0;
}

void SaveMenuLoadTextPalette(void) {
    RECT rect;
    u_short* pVramData;
    u8 _unused[0x8];

    pVramData = HeapAlloc(0x20, 0);
    bzero(pVramData, 0x20);
    pVramData[1] = 0x7FFF;
    rect.y = 448;
    rect.w = 16;
    rect.x = 0;
    rect.h = 1;
    LoadImage(&rect, pVramData);
    DrawSync(0);
    HeapFree(pVramData);
}

static inline void SaveMenuSetSystemPalette(void* pPrim, u8 flag) {
    POLY_FT4* pPoly = pPrim;
    pPoly->clut = flag ? g_SystemPalette2 : g_SystemPalette1;
}

void SaveMenuSetStringPrimitives(MenuString* pString, int index, s32 texVOffset, u32 attributes) {
    s32 tpageBits;
    int i;
    POLY_FT4* pPoly;
    u32 attr = attributes;

    for (i = 0; i < MENU_RENDER_CONTEXT_COUNT; i++) {
        pPoly = &pString->polys[i];
        tpageBits = 0;

        SetPolyFT4(pPoly);
        SetSemiTrans(pPoly, 0);
        SetShadeTex(pPoly, 0);
        setRGB0(pPoly, 128, 128, 128);

        if (!(attr & 0xFF)) {
            pString->palette = (index & 1);
            setTPage(pPoly, 0, 0, 320, 0);

            #define texCoordV  (((index + texVOffset) / 4) * FONT_LETTER_HEIGHT)
            #define texCoordU  (((index / 2) & 1) << 7)
            setUV4(
                pPoly,
                texCoordU,                          texCoordV,
                texCoordU + pString->width,         texCoordV,
                texCoordU,                          texCoordV + FONT_LETTER_HEIGHT,
                texCoordU + pString->width,         texCoordV + FONT_LETTER_HEIGHT
            );
            #undef texCoordV
            #undef texCoordU
        } else {
            if (!(attr & 0x80)) {
                tpageBits = 0x20;
                SetSemiTrans(pPoly, 1);
                setRGB0(pPoly, tpageBits, tpageBits, tpageBits);
            }

            pString->palette = (attr & 0x7F) + 0xFF;
            setTPage(pPoly, 0, 0, 0x180, 0x80);
            pPoly->tpage = tpageBits | pPoly->tpage;

            #define texCoordU ((index & 1) * 0x60)
            #define texCoordV (((index / 2) * FONT_LETTER_HEIGHT) + texVOffset)
            setUV4(
                pPoly,
                texCoordU,                          texCoordV,
                texCoordU + pString->width,         texCoordV,
                texCoordU,                          texCoordV + FONT_LETTER_HEIGHT,
                texCoordU + pString->width,         texCoordV + FONT_LETTER_HEIGHT
            );
            #undef texCoordV
            #undef texCoordU
        }

        SaveMenuSetSystemPalette(pPoly, pString->palette);
    }

    pString->hasVertices = 0;
}

void SaveMenuRenderStringsToVram(MenuString* pStringList, u8* pStringIdList, s32 yOffset, s32 count) {
    s32 i;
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

        SaveMenuSetStringPrimitives(&pStringList[i], i, yOffset, 0);
        SaveMenuSetStringPrimitives(&pStringList[i + 1], i + 1, yOffset, 0);

        LoadImage(pRect, g_Menu->titleStrings[0].pVramBuffer);
        DrawSync(0);
    }
}

void SaveMenuInitializeMenuStrings(void) {
    SystemTransferPaletteToVRAM(0, 0x1D1);
    g_Menu->titleStrings[0].pVramBuffer = HeapAlloc(0x38E, 0);
    SaveMenuRenderStringsToVram(g_Menu->titleStrings, g_SaveMenuStringIds, 0, 4);
    SaveMenuLoadTextPalette();
}

void SaveMenuInitializeWindowBorders(void) {
    POLY_FT4 _unusued;

    ResourceHelperGetTexCoords(
        g_Menu->resources, MENU_TEX_WINDOW_BORDER_TOP,
        &g_Menu->texCount0,
        &g_Menu->texPage0,
        &g_Menu->clutX0, &g_Menu->clutY0,
        &g_Menu->texPageX0, &g_Menu->texPageY0
    );
    ResourceHelperGetTexCoords(
        g_Menu->resources, MENU_TEX_WINDOW_BORDER_BOTTOM,
        &g_Menu->texCount1,
        &g_Menu->texPage1,
        &g_Menu->clutX1, &g_Menu->clutY1,
        &g_Menu->texPageX1, &g_Menu->texPageY1
    );
    ResourceHelperGetTexCoords(
        g_Menu->resources, MENU_TEX_WINDOW_BORDER_LEFT,
        &g_Menu->texCount2,
        &g_Menu->texPage2,
        &g_Menu->clutX2, &g_Menu->clutY2,
        &g_Menu->texPageX2, &g_Menu->texPageY2
    );
    ResourceHelperGetTexCoords(
        g_Menu->resources, MENU_TEX_WINDOW_BORDER_RIGHT,
        &g_Menu->texCount3,
        &g_Menu->texPage3,
        &g_Menu->clutX3, &g_Menu->clutY3,
        &g_Menu->texPageX3, &g_Menu->texPageY3
    );
}

void SaveMenuHidePointerCursor(void) {
    g_Menu->pManager->shouldRenderPointerCursor = 0;
    g_Menu->pManager->unk3 = 0;
}

void SaveMenuSetPolyG4Gradient(POLY_G4* pPoly, u_char red, u_char green, u_char blue) {
    SetPolyG4(pPoly);
    setRGB0(pPoly, red, green, blue);
    setRGB1(pPoly, red, green, blue);
    setRGB2(pPoly, 0, 0, 0);
    setRGB3(pPoly, 0, 0, 0);
}

void SaveMenuInitializeCursorPrims(void) {
    RECT rect;
    int i;

    rect.y = 0;
    rect.x = 0;
    rect.h = 256;
    rect.w = 256;

    SaveMenuHidePointerCursor();

    for (i = 0; i < MENU_RENDER_CONTEXT_COUNT; i++) {
        // Yellow -> Black gradient
        SaveMenuSetPolyG4Gradient(&g_Menu->pCursorPrims->polyG4s[i], 128, 128, 0);
        SetSemiTrans(&g_Menu->pCursorPrims->polyG4s[i], 1);

        // Green lines
        SetLineF3(&g_Menu->pCursorPrims->lines1[i]);
        setRGB0(&g_Menu->pCursorPrims->lines1[i], 0, 64, 0);

        SetLineF3(&g_Menu->pCursorPrims->lines2[i]);
        setRGB0(&g_Menu->pCursorPrims->lines2[i], 0, 64, 0);

        // Backgrounds dimming screen
        SetPolyF4(&g_Menu->pCursorPrims->polysDimEffect[i]);
        setXY4(&g_Menu->pCursorPrims->polysDimEffect[i],
            0,                 0,
            MENU_SCREEN_WIDTH, 0,
            0,                 MENU_SCREEN_HEIGHT,
            MENU_SCREEN_WIDTH, MENU_SCREEN_HEIGHT
        );
        setRGB0(&g_Menu->pCursorPrims->polysDimEffect[i], 128, 128, 128);
        SetSemiTrans(&g_Menu->pCursorPrims->polysDimEffect[i], 1);

        SetDrawMode(&g_Menu->pCursorPrims->drModes1[i], 0, 0, GetTPage(0, 0, 0x140, 128), &rect);
        SetDrawMode(&g_Menu->pCursorPrims->drawModeDimEffect[i], 0, 0, GetTPage(0, 2, 0x180, 0), &rect);
    }
}

// Vertices are relative to the centre of the screen
void SaveMenuSetQuadVertices(SVECTOR* pVertices, u_short x, u_short y, u_short width, u_short height) {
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

void SaveMenuSetPolySemiTransGrey(P_TAG* pPrim) {
    SetSemiTrans(pPrim, 1);
    SetShadeTex(pPrim, 0);
    setRGB0(pPrim, 128, 128, 128);
}

void SaveMenuInitializeWindowGraphics(u_char index) {
    RECT rect;
    MenuWindow* pWindow;
    u_char i;

    pWindow = g_Menu->windows[index];

    rect.y = 0;
    rect.x = 0;
    rect.h = 256;
    rect.w = 256;

    g_Menu->pManager->shouldRenderWindow[index] = FALSE;
    g_Menu->pManager->isWindowOpening[index] = FALSE;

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

void SaveMenuInitializeScrollBar(u_char index, u_short x, u_short y, u_short width, u_short height) {
    MenuWindow* pWindow = g_Menu->windows[index];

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

    SaveMenuSetQuadVertices(pWindow->vertsScrollBarEnds, x, y, 8, 8);
    SaveMenuSetQuadVertices(&pWindow->vertsScrollBarEnds[4], x, y + height, 8, -8);
    SaveMenuSetQuadVertices(pWindow->vertsScrollBarEmpty, x, y + 8, 8, height - 8);
}

void SaveMenuInitializeWindowBorderCorners(u_char index, u_short x, u_short y, u_short width, u_short height) {
    MenuWindow* pWindow;
    int i;

    pWindow = g_Menu->windows[index];

    pWindow->borderPrimCount = 0;
    pWindow->borderPrimCount += MenuResourceBuildScaledPolys(
        g_Menu->resources,
        MENU_TEX_WINDOW_BORDER_TOP_LEFT,
        &pWindow->polysWindowBorderCorners,
        g_Menu->renderContext,
        0, 0, 0x1000
    );
    pWindow->borderPrimCount += MenuResourceBuildScaledPolys(
        g_Menu->resources,
        MENU_TEX_WINDOW_BORDER_TOP_RIGHT,
        &pWindow->polysWindowBorderCorners[2 * pWindow->borderPrimCount],
        g_Menu->renderContext,
        0, 0, 0x1000
    );
    pWindow->borderPrimCount += MenuResourceBuildScaledPolys(
        g_Menu->resources,
        MENU_TEX_WINDOW_BORDER_BOTTOM_LEFT,
        &pWindow->polysWindowBorderCorners[2 * pWindow->borderPrimCount],
        g_Menu->renderContext,
        0, 0, 0x1000
    );
    pWindow->borderPrimCount += MenuResourceBuildScaledPolys(
        g_Menu->resources,
        MENU_TEX_WINDOW_BORDER_BOTTOM_RIGHT,
        &pWindow->polysWindowBorderCorners[2 * pWindow->borderPrimCount],
        g_Menu->renderContext,
        0, 0, 0x1000
    );

    SaveMenuSetQuadVertices(
        pWindow->vertsWindowBorderCorners,
        x - 8,
        y + 8,
        16, -16
    );
    SaveMenuSetQuadVertices(
        &pWindow->vertsWindowBorderCorners[4],
        x + width + 8,
        y + 8,
        -16, -16
    );
    SaveMenuSetQuadVertices(
        &pWindow->vertsWindowBorderCorners[8],
        x - 8,
        y + height - 8,
        16, 16
    );
    SaveMenuSetQuadVertices(
        &pWindow->vertsWindowBorderCorners[0xC],
        x + width + 8,
        y + height - 8,
        -16, 16
    );

    for (i = 0; i < 4; i++) {
        SaveMenuSetPolySemiTransGrey(&pWindow->polysWindowBorderCorners[i * 2 + g_Menu->renderContext]);
    }
}

void SaveMenuSetWindowBorderTop(u_char index, u_short x, u_short y, u_short width) {
    MenuWindow* pWindow;
    int i;
    int innerWidth;
    u_short halfInnerWidth;

    pWindow = g_Menu->windows[index];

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

    SaveMenuSetQuadVertices(
        pWindow->vertsWindowBorderTop1,
        x + MENU_WINDOW_BORDER_SIZE,
        y - MENU_WINDOW_BORDER_SIZE,
        halfInnerWidth,
        MENU_WINDOW_BORDER_SIZE * 2
    );

    SaveMenuSetQuadVertices(
        pWindow->vertsWindowBorderTop2,
        x + MENU_WINDOW_BORDER_SIZE + halfInnerWidth,
        y - MENU_WINDOW_BORDER_SIZE,
        halfInnerWidth,
        MENU_WINDOW_BORDER_SIZE * 2
    );

    for (i = 0; i < 2; i++) {
        SaveMenuSetPolySemiTransGrey(&pWindow->polysWindowBorderTop[i * 2 + g_Menu->renderContext]);
    }
}

void SaveMenuSetWindowBorderBottom(u_char index, u_short x, u_short y, u_short width, u_short height) {
    MenuWindow* pWindow;
    int i;
    int innerWidth;

    pWindow = g_Menu->windows[index];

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

    innerWidth = width - 16;
    width = innerWidth / 2;
    height = y + height - 8;

    SaveMenuSetQuadVertices(
        pWindow->vertsWindowBorderBottom1,
        x + 8,
        height,
        width, 16
    );
    SaveMenuSetQuadVertices(
        pWindow->vertsWindowBorderBottom2,
        x + 8 + width,
        height,
        width, 16
    );

    for (i = 0; i < 2; i++) {
        SaveMenuSetPolySemiTransGrey(&pWindow->polysWindowBorderBottom[i * 2 + g_Menu->renderContext]);
    }
}

void SaveMenuSetWindowBorderLeft(u_char index, u_short x, u_short y, u_short height) {
    MenuWindow* pWindow;
    int i;
    int innerHeight;
    u_short halfInnerHeight;

    pWindow = g_Menu->windows[index];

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

    innerHeight = height - 16;
    halfInnerHeight = innerHeight / 2;

    SaveMenuSetQuadVertices(
        pWindow->vertsWindowBorderLeft1,
        x - 8, y + 8,
        16, halfInnerHeight
    );
    SaveMenuSetQuadVertices(
        pWindow->vertsWindowBorderLeft2,
        x - 8, y + 8 + halfInnerHeight,
        16, halfInnerHeight
    );

    for (i = 0; i < 2; i++) {
        SaveMenuSetPolySemiTransGrey(&pWindow->polysWindowBorderLeft[i * 2 + g_Menu->renderContext]);
    }
}

void SaveMenuSetWindowBorderRight(u_char index, u_short x, u_short y, u_short width, u_short height) {
    MenuWindow* pWindow;
    int i;
    int innerHeight;
    u_short halfInnerHeight;

    pWindow = g_Menu->windows[index];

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

    width = x + width - 8;
    innerHeight = height - 16;
    halfInnerHeight = innerHeight / 2;

    SaveMenuSetQuadVertices(
        pWindow->vertsWindowBorderRight1,
        width, y + 8,
        16, halfInnerHeight
    );
    SaveMenuSetQuadVertices(
        pWindow->vertsWindowBorderRight2,
        width, y + 8 + halfInnerHeight,
        16, halfInnerHeight
    );

    for (i = 0; i < 2; i++) {
        SaveMenuSetPolySemiTransGrey(&pWindow->polysWindowBorderRight[i * 2 + g_Menu->renderContext]);
    }
}

void SaveMenuSetWindow(u_char index, u_short x, u_short y, u_short width, u_short height, u_char useDefaultMatrix, int zIndex, u_char hasScrollBar) {
    MenuWindow* pWindow;

    pWindow = g_Menu->windows[index];
    g_Menu->pManager->shouldRenderWindow[index] = FALSE;
    SaveMenuSetQuadVertices(pWindow->vertsBackground, x, y, width, height);
    SaveMenuInitializeWindowBorderCorners(index, x, y, width, height);
    SaveMenuSetWindowBorderTop(index, x, y, width);
    SaveMenuSetWindowBorderBottom(index, x, y, width, height);
    SaveMenuSetWindowBorderLeft(index, x, y, height);
    SaveMenuSetWindowBorderRight(index, x, y, width, height);
    if (hasScrollBar) {
        SaveMenuInitializeScrollBar(index, x, y, width, height);
    }
    pWindow->hasScrollBar = hasScrollBar;
    pWindow->useDefaultMatrix = useDefaultMatrix;
    pWindow->zIndex = zIndex;
    pWindow->renderContext = g_Menu->renderContext;
    g_Menu->pManager->shouldRenderWindow[index] = TRUE;
}

void SaveMenuFreeWindow(u_char index) {
    g_Menu->pManager->shouldRenderWindow[index] = FALSE;
    g_Menu->pManager->isWindowOpening[index] = FALSE;
    HeapFree(g_Menu->windows[index]);
    HeapFree(g_Menu->windowParameters[index]);
}

void SaveMenuInitializeWindow(u_char windowIndex, u_short x, u_short y, u_short width, u_short height, u_char shouldInitializeHandle, u8 useDefaultMatrix, int zIndex, u_char hasScrollBar) {
    MenuWindowParameters* pWindowParams;

    if (windowIndex >= MENU_PREALLOCATED_WINDOW_COUNT) {
        g_Menu->windows[windowIndex] = HeapAlloc(sizeof(MenuWindow), 0);
        bzero(g_Menu->windows[windowIndex], sizeof(MenuWindow));
        g_Menu->windowParameters[windowIndex] = HeapAlloc(sizeof(MenuWindowParameters), 0);
        bzero(g_Menu->windowParameters[windowIndex] , sizeof(MenuWindowParameters));
        SaveMenuInitializeWindowGraphics(windowIndex);
    }

    pWindowParams = g_Menu->windowParameters[windowIndex];
    if (shouldInitializeHandle) {
        pWindowParams->index = windowIndex;
        pWindowParams->isOpen = 0;
        pWindowParams->x = x;
        pWindowParams->y = y;
        pWindowParams->width = width;
        pWindowParams->height = height;
        pWindowParams->curWidth = 0;
        pWindowParams->curHeight = 0;
        g_Menu->pManager->isWindowOpening[windowIndex] = 1;
        pWindowParams->useDefaultMatrix = useDefaultMatrix;
        pWindowParams->zIndex = zIndex;
        return;
    }

    SaveMenuSetWindow(windowIndex, x, y, width, height, useDefaultMatrix, zIndex, hasScrollBar);
}

void SaveMenuUpdateWindowAnimations(void) {
    u_char flag;
    int i;
    MenuWindowParameters* pWindowInfo;

    for (i = 0; i < MENU_MAX_NUM_WINDOWS; i++) {
        pWindowInfo = g_Menu->windowParameters[i];
        if ((g_Menu->pManager->isWindowOpening[i]) && pWindowInfo->isOpen == 0) {

            flag = 0;

            if ((pWindowInfo->curWidth + 32) >= pWindowInfo->width) {
                pWindowInfo->curWidth = pWindowInfo->width;
                flag += 1;
            } else {
                pWindowInfo->curWidth += 32;
            }

            if ((pWindowInfo->curHeight + 32) >= pWindowInfo->height) {
                pWindowInfo->curHeight = pWindowInfo->height;
                flag += 1;
            } else {
                pWindowInfo->curHeight += 32;
            }

            if (flag == 2) {
                pWindowInfo->isOpen = 1;
            }

            SaveMenuSetWindow(
                pWindowInfo->index,
                (pWindowInfo->x + (pWindowInfo->width / 2)) - (pWindowInfo->curWidth / 2),
                (pWindowInfo->y + (pWindowInfo->height / 2)) - (pWindowInfo->curHeight / 2),
                pWindowInfo->curWidth,
                pWindowInfo->curHeight,
                pWindowInfo->useDefaultMatrix,
                pWindowInfo->zIndex,
                pWindowInfo->hasScrollBar
            );
        }
    }
}

void SaveMenuRenderTopWindowBorder(int index) {
    long interpolated;
    long flag;
    MenuWindow* pWindow;

    pWindow = g_Menu->windows[index];

    RotTransPers4(
        &pWindow->vertsWindowBorderTop1[0],
        &pWindow->vertsWindowBorderTop1[1],
        &pWindow->vertsWindowBorderTop1[2],
        &pWindow->vertsWindowBorderTop1[3],
        (long*) &pWindow->polysWindowBorderTop[pWindow->renderContext].x0,
        (long*) &pWindow->polysWindowBorderTop[pWindow->renderContext].x1,
        (long*) &pWindow->polysWindowBorderTop[pWindow->renderContext].x2,
        (long*) &pWindow->polysWindowBorderTop[pWindow->renderContext].x3,
        &interpolated,
        &flag
    );
    AddPrim(
        &g_Menu->pGfxEnv->ot[pWindow->zIndex],
        &pWindow->polysWindowBorderTop[pWindow->renderContext]
    );

    RotTransPers4(
        &pWindow->vertsWindowBorderTop2[0],
        &pWindow->vertsWindowBorderTop2[1],
        &pWindow->vertsWindowBorderTop2[2],
        &pWindow->vertsWindowBorderTop2[3],
        (long*) &pWindow->polysWindowBorderTop[2 + pWindow->renderContext].x0,
        (long*) &pWindow->polysWindowBorderTop[2 + pWindow->renderContext].x1,
        (long*) &pWindow->polysWindowBorderTop[2 + pWindow->renderContext].x2,
        (long*) &pWindow->polysWindowBorderTop[2 + pWindow->renderContext].x3,
        &interpolated,
        &flag
    );
    AddPrim(
        &g_Menu->pGfxEnv->ot[pWindow->zIndex],
        &pWindow->polysWindowBorderTop[2 + pWindow->renderContext]
    );
}

void SaveMenuRenderBottomWindowBorder(int index) {
    long interpolated;
    long flag;
    MenuWindow* pWindow;

    pWindow = g_Menu->windows[index];

    RotTransPers4(
        &pWindow->vertsWindowBorderBottom1[0],
        &pWindow->vertsWindowBorderBottom1[1],
        &pWindow->vertsWindowBorderBottom1[2],
        &pWindow->vertsWindowBorderBottom1[3],
        (long*) &pWindow->polysWindowBorderBottom[pWindow->renderContext].x0,
        (long*) &pWindow->polysWindowBorderBottom[pWindow->renderContext].x1,
        (long*) &pWindow->polysWindowBorderBottom[pWindow->renderContext].x2,
        (long*) &pWindow->polysWindowBorderBottom[pWindow->renderContext].x3,
        &interpolated,
        &flag
    );
    AddPrim(
        &g_Menu->pGfxEnv->ot[pWindow->zIndex],
        &pWindow->polysWindowBorderBottom[pWindow->renderContext]
    );

    RotTransPers4(
        &pWindow->vertsWindowBorderBottom2[0],
        &pWindow->vertsWindowBorderBottom2[1],
        &pWindow->vertsWindowBorderBottom2[2],
        &pWindow->vertsWindowBorderBottom2[3],
        (long*) &pWindow->polysWindowBorderBottom[2 + pWindow->renderContext].x0,
        (long*) &pWindow->polysWindowBorderBottom[2 + pWindow->renderContext].x1,
        (long*) &pWindow->polysWindowBorderBottom[2 + pWindow->renderContext].x2,
        (long*) &pWindow->polysWindowBorderBottom[2 + pWindow->renderContext].x3,
        &interpolated,
        &flag
    );
    AddPrim(
        &g_Menu->pGfxEnv->ot[pWindow->zIndex],
        &pWindow->polysWindowBorderBottom[2 + pWindow->renderContext]
    );
}

void SaveMenuRenderLeftWindowBorder(int index) {
    long interpolated;
    long flag;
    MenuWindow* pWindow;

    pWindow = g_Menu->windows[index];

    RotTransPers4(
        &pWindow->vertsWindowBorderLeft1[0],
        &pWindow->vertsWindowBorderLeft1[1],
        &pWindow->vertsWindowBorderLeft1[2],
        &pWindow->vertsWindowBorderLeft1[3],
        (long*) &pWindow->polysWindowBorderLeft[pWindow->renderContext].x0,
        (long*) &pWindow->polysWindowBorderLeft[pWindow->renderContext].x1,
        (long*) &pWindow->polysWindowBorderLeft[pWindow->renderContext].x2,
        (long*) &pWindow->polysWindowBorderLeft[pWindow->renderContext].x3,
        &interpolated,
        &flag
    );
    AddPrim(
        &g_Menu->pGfxEnv->ot[pWindow->zIndex],
        &pWindow->polysWindowBorderLeft[pWindow->renderContext]
    );

    RotTransPers4(
        &pWindow->vertsWindowBorderLeft2[0],
        &pWindow->vertsWindowBorderLeft2[1],
        &pWindow->vertsWindowBorderLeft2[2],
        &pWindow->vertsWindowBorderLeft2[3],
        (long*) &pWindow->polysWindowBorderLeft[2 + pWindow->renderContext].x0,
        (long*) &pWindow->polysWindowBorderLeft[2 + pWindow->renderContext].x1,
        (long*) &pWindow->polysWindowBorderLeft[2 + pWindow->renderContext].x2,
        (long*) &pWindow->polysWindowBorderLeft[2 + pWindow->renderContext].x3,
        &interpolated,
        &flag
    );
    AddPrim(
        &g_Menu->pGfxEnv->ot[pWindow->zIndex],
        &pWindow->polysWindowBorderLeft[2 + pWindow->renderContext]
    );
}

void SaveMenuRenderRightWindowBorder(int index) {
    long interpolated;
    long flag;
    MenuWindow* pWindow;

    pWindow = g_Menu->windows[index];

    RotTransPers4(
        &pWindow->vertsWindowBorderRight1[0],
        &pWindow->vertsWindowBorderRight1[1],
        &pWindow->vertsWindowBorderRight1[2],
        &pWindow->vertsWindowBorderRight1[3],
        (long*) &pWindow->polysWindowBorderRight[pWindow->renderContext].x0,
        (long*) &pWindow->polysWindowBorderRight[pWindow->renderContext].x1,
        (long*) &pWindow->polysWindowBorderRight[pWindow->renderContext].x2,
        (long*) &pWindow->polysWindowBorderRight[pWindow->renderContext].x3,
        &interpolated,
        &flag
    );
    AddPrim(
        &g_Menu->pGfxEnv->ot[pWindow->zIndex],
        &pWindow->polysWindowBorderRight[pWindow->renderContext]
    );

    RotTransPers4(
        &pWindow->vertsWindowBorderRight2[0],
        &pWindow->vertsWindowBorderRight2[1],
        &pWindow->vertsWindowBorderRight2[2],
        &pWindow->vertsWindowBorderRight2[3],
        (long*) &pWindow->polysWindowBorderRight[2 + pWindow->renderContext].x0,
        (long*) &pWindow->polysWindowBorderRight[2 + pWindow->renderContext].x1,
        (long*) &pWindow->polysWindowBorderRight[2 + pWindow->renderContext].x2,
        (long*) &pWindow->polysWindowBorderRight[2 + pWindow->renderContext].x3,
        &interpolated,
        &flag
    );
    AddPrim(
        &g_Menu->pGfxEnv->ot[pWindow->zIndex],
        &pWindow->polysWindowBorderRight[2 + pWindow->renderContext]
    );
}

void SaveMenuRenderWindowBackground(int index) {
    long interpolated;
    long flag;
    MenuWindow* pWindow;

    pWindow = g_Menu->windows[index];

    RotTransPers4(
        &pWindow->vertsBackground[0],
        &pWindow->vertsBackground[1],
        &pWindow->vertsBackground[2],
        &pWindow->vertsBackground[3],
        (long*) &pWindow->polysBackground[pWindow->renderContext].x0,
        (long*) &pWindow->polysBackground[pWindow->renderContext].x1,
        (long*) &pWindow->polysBackground[pWindow->renderContext].x2,
        (long*) &pWindow->polysBackground[pWindow->renderContext].x3,
        &interpolated,
        &flag
    );
    AddPrim(
        &g_Menu->pGfxEnv->ot[pWindow->zIndex],
        &pWindow->polysBackground[pWindow->renderContext]
    );
    AddPrim(
        &g_Menu->pGfxEnv->ot[pWindow->zIndex],
        &pWindow->drawModes[pWindow->renderContext]
    );
}

void SaveMenuRenderWindowBorderCorners(int index) {
    long interpolated;
    long flag;
    int i;
    MenuWindow* pWindow;

    pWindow = g_Menu->windows[index];

    for (i = 0; i < 4; i++) {
        // Project vertices to x0/y0 coordinates of the polygon
        RotTransPers4(
            &pWindow->vertsWindowBorderCorners[i * 4],
            &pWindow->vertsWindowBorderCorners[i * 4 + 1],
            &pWindow->vertsWindowBorderCorners[i * 4 + 2],
            &pWindow->vertsWindowBorderCorners[i * 4 + 3],
            (long*) &pWindow->polysWindowBorderCorners[i * 2 + pWindow->renderContext].x0,
            (long*) &pWindow->polysWindowBorderCorners[i * 2 + pWindow->renderContext].x1,
            (long*) &pWindow->polysWindowBorderCorners[i * 2 + pWindow->renderContext].x2,
            (long*) &pWindow->polysWindowBorderCorners[i * 2 + pWindow->renderContext].x3,
            &interpolated,
            &flag
        );

        // Queue polygon for rendering
        AddPrim(
            &g_Menu->pGfxEnv->ot[pWindow->zIndex],
            &pWindow->polysWindowBorderCorners[i * 2 + pWindow->renderContext]
        );
    }
}

void SaveMenuRenderScrollBar(int index) {
    long interpolated;
    long flag;
    MenuWindow* pWindow;
    int i;

    pWindow = g_Menu->windows[index];

    for (i = 0; i < 2; i++) {
        RotTransPers4(
            &pWindow->vertsScrollBarEnds[i * 4],
            &pWindow->vertsScrollBarEnds[i * 4 + 1],
            &pWindow->vertsScrollBarEnds[i * 4 + 2],
            &pWindow->vertsScrollBarEnds[i * 4 + 3],
            &pWindow->polysScrollBarEnds[i * 2 + pWindow->renderContext].x0,
            &pWindow->polysScrollBarEnds[i * 2 + pWindow->renderContext].x1,
            &pWindow->polysScrollBarEnds[i * 2 + pWindow->renderContext].x2,
            &pWindow->polysScrollBarEnds[i * 2 + pWindow->renderContext].x3,
            &interpolated,
            &flag
        );
        AddPrim(
            &g_Menu->pGfxEnv->ot[pWindow->zIndex],
            &pWindow->polysScrollBarEnds[i * 2 + pWindow->renderContext]
        );
    }

    RotTransPers4(
        &pWindow->vertsScrollBarEmpty[0],
        &pWindow->vertsScrollBarEmpty[1],
        &pWindow->vertsScrollBarEmpty[2],
        &pWindow->vertsScrollBarEmpty[3],
        &pWindow->polysScrollBarEmpty[pWindow->renderContext].x0,
        &pWindow->polysScrollBarEmpty[pWindow->renderContext].x1,
        &pWindow->polysScrollBarEmpty[pWindow->renderContext].x2,
        &pWindow->polysScrollBarEmpty[pWindow->renderContext].x3,
        &interpolated,
        &flag
    );
    AddPrim(
        &g_Menu->pGfxEnv->ot[pWindow->zIndex],
        &pWindow->polysScrollBarEmpty[pWindow->renderContext]
    );
}

void SaveMenuRenderWindows(void) {
    SVECTOR rotation;
    VECTOR translation;
    MATRIX matTransform;
    SVECTOR _unused;
    MenuWindow* pWindow;
    int i;

    // Project and render all active windows
    for (i = 0; i < MENU_MAX_NUM_WINDOWS; i++) {
        if (g_Menu->pManager->shouldRenderWindow[i]) {
            pWindow = g_Menu->windows[i];
            if (pWindow->useDefaultMatrix == 0) {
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

                SaveMenuRenderWindowBorderCorners(i);
                if (pWindow->hasScrollBar) {
                    SaveMenuRenderScrollBar(i);
                }
                SaveMenuRenderTopWindowBorder(i);
                SaveMenuRenderBottomWindowBorder(i);
                SaveMenuRenderLeftWindowBorder(i);
                SaveMenuRenderRightWindowBorder(i);
                SaveMenuRenderWindowBackground(i);

                PopMatrix();
            } else {
                SaveMenuRenderWindowBorderCorners(i);
                if (pWindow->hasScrollBar) {
                    SaveMenuRenderScrollBar(i);
                }
                SaveMenuRenderTopWindowBorder(i);
                SaveMenuRenderBottomWindowBorder(i);
                SaveMenuRenderLeftWindowBorder(i);
                SaveMenuRenderRightWindowBorder(i);
                SaveMenuRenderWindowBackground(i);
            }
        }
    }
}

void SaveMenuRenderPointerCursors(void) {
    int i;

    if (g_Menu->pManager->shouldRenderCursors) {
        for (i = 0; i < MENU_MAX_NUM_CURSORS; i++) {
            if (g_Menu->pCursors->shouldRender[i]) {
                if (g_Menu->pCursors->shouldUpdatePosition[i]) {
                    setXY4(
                        &g_Menu->pCursors->polysCursor[i * 2 + g_Menu->pCursors->renderContexts[i]],
                        g_PointerCursorBoxX[g_PointerCursorBoxSlot[g_Menu->pCardData->selectedSlot]] + 8,
                        g_PointerCursorBoxY[g_PointerCursorBoxSlot[g_Menu->pCardData->selectedSlot]] - 6,
                        g_PointerCursorBoxX[g_PointerCursorBoxSlot[g_Menu->pCardData->selectedSlot]] + 24,
                        g_PointerCursorBoxY[g_PointerCursorBoxSlot[g_Menu->pCardData->selectedSlot]] - 6,
                        g_PointerCursorBoxX[g_PointerCursorBoxSlot[g_Menu->pCardData->selectedSlot]] + 8,
                        g_PointerCursorBoxY[g_PointerCursorBoxSlot[g_Menu->pCardData->selectedSlot]] + 10,
                        g_PointerCursorBoxX[g_PointerCursorBoxSlot[g_Menu->pCardData->selectedSlot]] + 24,
                        g_PointerCursorBoxY[g_PointerCursorBoxSlot[g_Menu->pCardData->selectedSlot]] + 10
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

void SaveMenuAddTitleStringPrims(void) {
    int i;

    for (i = 0; i < 4; i++) {
        if (g_Menu->pManager->shouldRenderTitleStrings[i]) {
            AddPrim(
                &g_Menu->pGfxEnv->ot[4],
                &g_Menu->titleStrings[i].polys[g_Menu->titleStrings[i].renderContext]
            );
        }
    }
}

void SaveMenuAddOptionStringPrims(void) {
    int i;

    for (i = 0; i < 8; i++) {
        if (g_Menu->pManager->shouldRenderStrings[i]) {
            AddPrim(
                &g_Menu->pGfxEnv->ot[4],
                &g_Menu->optionStrings[i].polys[g_Menu->optionStrings[i].renderContext]
            );
        }
    }
}

void SaveMenuAddSubMenuChoiceStringPrims(void) {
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

void SaveMenuAddChoiceStringPrims(void) {
    int i;

    for (i = 0; i < 6; i++) {
        if (g_Menu->pManager->shouldRenderChoiceStrings[i]) {
            AddPrim(
                &g_Menu->pGfxEnv->ot[4],
                &g_Menu->choiceStrings[i].polys[g_Menu->choiceStrings[i].renderContext]
            );
        }
    }
}

// The confirmation window's strings
void SaveMenuAddModalStringPrims(void) {
    long interpolated;
    long flag;
    MenuString* pString;
    int i;

    if (g_Menu->pManager->shouldRenderModalStrings) {
        for (i = 0 ; i < 3; i++) {
            pString = g_Menu->modalStrings[i];
            if (pString->hasVertices) {
                RotTransPers4(
                    &pString->vertices[0],
                    &pString->vertices[1],
                    &pString->vertices[2],
                    &pString->vertices[3],
                    (long*) &pString->polys[pString->renderContext].x0,
                    (long*) &pString->polys[pString->renderContext].x1,
                    (long*) &pString->polys[pString->renderContext].x2,
                    (long*) &pString->polys[pString->renderContext].x3,
                    &interpolated,
                    &flag
                );
                AddPrim(&g_Menu->pGfxEnv->ot[4], &pString->polys[pString->renderContext]);
            } else {
                AddPrim(&g_Menu->pGfxEnv->ot[4], &pString->polys[pString->renderContext]);
            }

        }
    }
}

// Draw the black dimming effect
void SaveMenuAddDimEffectPrims(void) {
    AddPrim(&g_Menu->pGfxEnv->ot[8], &g_Menu->pCursorPrims->polysDimEffect[g_Menu->renderContext]);
    AddPrim(&g_Menu->pGfxEnv->ot[8], &g_Menu->pCursorPrims->drawModeDimEffect[g_Menu->renderContext]);
}

void SaveMenuAddNameEntryPrims(void) {
    long interpolated;
    long flag;
    int i;

    if (g_Menu->pManager->shouldRenderNameEntry) {
        if (SAVE_MENU_NAME_ENTRY->shouldRenderPortrait) {
            RotTransPers4(
                &SAVE_MENU_NAME_ENTRY->portraitVertices[0],
                &SAVE_MENU_NAME_ENTRY->portraitVertices[1],
                &SAVE_MENU_NAME_ENTRY->portraitVertices[2],
                &SAVE_MENU_NAME_ENTRY->portraitVertices[3],
                (long*)&SAVE_MENU_NAME_ENTRY->portraitPolys[SAVE_MENU_NAME_ENTRY->portraitRenderContext].x0,
                (long*)&SAVE_MENU_NAME_ENTRY->portraitPolys[SAVE_MENU_NAME_ENTRY->portraitRenderContext].x1,
                (long*)&SAVE_MENU_NAME_ENTRY->portraitPolys[SAVE_MENU_NAME_ENTRY->portraitRenderContext].x2,
                (long*)&SAVE_MENU_NAME_ENTRY->portraitPolys[SAVE_MENU_NAME_ENTRY->portraitRenderContext].x3,
                &interpolated,
                &flag
            );
            AddPrim(&g_Menu->pGfxEnv->ot[4],
                    &SAVE_MENU_NAME_ENTRY->portraitPolys[SAVE_MENU_NAME_ENTRY->portraitRenderContext]);
            RotTransPers4(
                &SAVE_MENU_NAME_ENTRY->typedNameVertices[0],
                &SAVE_MENU_NAME_ENTRY->typedNameVertices[1],
                &SAVE_MENU_NAME_ENTRY->typedNameVertices[2],
                &SAVE_MENU_NAME_ENTRY->typedNameVertices[3],
                (long*)&SAVE_MENU_NAME_ENTRY->typedNamePolys[SAVE_MENU_NAME_ENTRY->typedNameRenderContext].x0,
                (long*)&SAVE_MENU_NAME_ENTRY->typedNamePolys[SAVE_MENU_NAME_ENTRY->typedNameRenderContext].x1,
                (long*)&SAVE_MENU_NAME_ENTRY->typedNamePolys[SAVE_MENU_NAME_ENTRY->typedNameRenderContext].x2,
                (long*)&SAVE_MENU_NAME_ENTRY->typedNamePolys[SAVE_MENU_NAME_ENTRY->typedNameRenderContext].x3,
                &interpolated,
                &flag
            );
            AddPrim(&g_Menu->pGfxEnv->ot[4],
                    &SAVE_MENU_NAME_ENTRY->typedNamePolys[SAVE_MENU_NAME_ENTRY->typedNameRenderContext]);
        }

        if (SAVE_MENU_NAME_ENTRY->shouldRender) {
            AddPrim(&g_Menu->pGfxEnv->ot[4],
                    &SAVE_MENU_NAME_ENTRY->captionPolys[SAVE_MENU_NAME_ENTRY->captionRenderContext]);
            AddPrim(&g_Menu->pGfxEnv->ot[4],
                    &SAVE_MENU_NAME_ENTRY->subCaptionPolys[SAVE_MENU_NAME_ENTRY->captionRenderContext]);
            for (i = 0; i < SAVE_MENU_NAME_ENTRY->markCount; i++) {
                AddPrim(&g_Menu->pGfxEnv->ot[4],
                        &SAVE_MENU_NAME_ENTRY->markPolys[i * 2 + SAVE_MENU_NAME_ENTRY->captionRenderContext]);
            }
            AddPrim(&g_Menu->pGfxEnv->ot[4],
                    &SAVE_MENU_NAME_ENTRY->frameTopLines[SAVE_MENU_NAME_ENTRY->frameRenderContext]);
            AddPrim(&g_Menu->pGfxEnv->ot[4],
                    &SAVE_MENU_NAME_ENTRY->frameBottomLines[SAVE_MENU_NAME_ENTRY->frameRenderContext]);

            if (++SAVE_MENU_NAME_ENTRY->cursorBlinkTimer > SAVE_MENU_CURSOR_BLINK_FRAMES) {
                SAVE_MENU_NAME_ENTRY->cursorBlinkTimer = 0;
            }
            if (SAVE_MENU_NAME_ENTRY->cursorBlinkTimer < SAVE_MENU_CURSOR_VISIBLE_FRAMES) {
                setXY2(&SAVE_MENU_NAME_ENTRY->cursorLines[g_Menu->renderContext],
                       SAVE_MENU_NAME_ENTRY->cursorColumn * SAVE_MENU_LETTER_WIDTH + SAVE_MENU_CURSOR_X, SAVE_MENU_CURSOR_Y,
                       SAVE_MENU_NAME_ENTRY->cursorColumn * SAVE_MENU_LETTER_WIDTH + SAVE_MENU_CURSOR_X + SAVE_MENU_LETTER_WIDTH, SAVE_MENU_CURSOR_Y);
                AddPrim(&g_Menu->pGfxEnv->ot[4],
                        &SAVE_MENU_NAME_ENTRY->cursorLines[g_Menu->renderContext]);
            }

            for (i = 0; i < SAVE_MENU_GLYPH_COUNT; i++) {
                AddPrim(&g_Menu->pGfxEnv->ot[4],
                        &SAVE_MENU_NAME_ENTRY->glyphPolys[i * 2 + SAVE_MENU_NAME_ENTRY->glyphRenderContext]);
            }
        }
    }
}

void SaveMenuAddStringGroupPrims(void) {
    SaveMenuAddTitleStringPrims();
    SaveMenuAddOptionStringPrims();
    SaveMenuAddSubMenuChoiceStringPrims();
    SaveMenuAddChoiceStringPrims();
    SaveMenuAddModalStringPrims();
}

void SaveMenuRender(void) {
    if (g_Menu->shouldDrawMenu) {
        SaveMenuUpdateWindowAnimations();
        SaveMenuRenderPointerCursors();
        SaveMenuAddStringGroupPrims();
        SaveMenuAddNameEntryPrims();
        SaveMenuRenderWindows();
    }
    SaveMenuAddDimEffectPrims();
}

void SaveMenuPlaySoundEffect(u_char soundEffectId) {
    if (g_Menu->soundEffectsEnabled) {
        SoundPlaySoundEffectOnLastPair((g_Menu->pSoundFile->sedId << 16) | soundEffectId);
    }
}

void SaveMenuPollInput(void) {
    u_char wasControllerUnplugged;
    u_char isLooping;
    int savedValue;
    u_char input;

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
                SaveMenuPlaySoundEffect(MENU_SOUND_CURSOR);
                break;
            }
            if (g_C1ButtonStatePressRepeat & CTRL_BTN_DOWN) {
                input = MENU_INPUT_DOWN;
                SaveMenuPlaySoundEffect(MENU_SOUND_CURSOR);
                break;
            }
            if (g_C1ButtonStatePressRepeat & CTRL_BTN_LEFT) {
                input = MENU_INPUT_LEFT;
                SaveMenuPlaySoundEffect(MENU_SOUND_CURSOR);
                break;
            }
            if (g_C1ButtonStatePressRepeat & CTRL_BTN_UP) {
                input = MENU_INPUT_UP;
                SaveMenuPlaySoundEffect(MENU_SOUND_CURSOR);
                break;
            }
            if (g_C1ButtonStateNewlyPressed & CTRL_BTN_CIRCLE) {
                input = MENU_INPUT_CONFIRM;
                break;
            }
            if (g_C1ButtonStateNewlyPressed & CTRL_BTN_CROSS) {
                input = MENU_INPUT_BACK;
                SaveMenuPlaySoundEffect(MENU_SOUND_CANCEL);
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
            if (g_C1ButtonStateNewlyPressed & CTRL_BTN_L1) {
                input = MENU_INPUT_PREV;
                break;
            }
            if (g_C1ButtonStateNewlyPressed & CTRL_BTN_R1) {
                input = MENU_INPUT_NEXT;
                break;
            }
            if (g_C1ButtonStateNewlyPressed & CTRL_BTN_START) {
                input = MENU_INPUT_START;
                break;
            }
            if (g_C1ButtonStateNewlyPressed & CTRL_BTN_SELECT) {
                g_Menu->debuggerEnabled = g_Menu->debuggerEnabled == 0;
                input = MENU_INPUT_SELECT;
                break;
            }
            if (g_C1ButtonStateNewlyPressed & CTRL_BTN_L2) {
                g_Menu->debuggerPage += 1;
                break;
            }
        }
    }
    g_Menu->input = input;
}

// Updates the effect where the menu is rotated and zoomed in/out
void SaveMenuUpdateTransitionEffect(void) {
    switch (g_Menu->transitionEffectState) {
        case MENU_CLOSE_ANIMATION_START:
            g_Menu->translation.vz = 512;
            g_Menu->rotation.vz = 0;
            g_Menu->rotation.vy = 0;
            g_Menu->rotation.vx = 0;
            g_Menu->translation.vy = 0;
            g_Menu->translation.vx = 0;
            g_Menu->transitionEffectState = MENU_CLOSE_ANIMATION;
            break;
        case MENU_OPEN_ANIMATION_START:
            // Set window to the far back
            g_Menu->translation.vz = 2048;
            g_Menu->rotation.vz = 0;
            g_Menu->rotation.vy = 0;
            g_Menu->rotation.vx = 0;
            g_Menu->translation.vy = 0;
            g_Menu->translation.vx = 0;
            g_Menu->transitionEffectState = MENU_OPEN_ANIMATION;
            break;
        case MENU_CLOSE_ANIMATION:
            g_Menu->rotation.vy -= 96;
            g_Menu->translation.vz += 64;
            if (g_Menu->translation.vz >= PSX_DEGREES(315)) {
                g_Menu->transitionEffectState = MENU_ANIMATION_DONE;
            }
            break;
        case MENU_OPEN_ANIMATION:
            // Flip the window around the X-axis while
            // bring it closer to the viewer, giving and
            // effect of zooming in.
            g_Menu->rotation.vx += 124;
            g_Menu->translation.vz -= 48;
            if (g_Menu->translation.vz < 512) {
                g_Menu->translation.vz = 512;
                g_Menu->rotation.vz = 0;
                g_Menu->rotation.vx = 0;
                g_Menu->rotation.vy = 0;
                g_Menu->transitionEffectState = MENU_ANIMATION_DONE;
            }
            break;
    }

    RotMatrix(&g_Menu->rotation, &g_Menu->matTransform);
    TransMatrix(&g_Menu->matTransform, &g_Menu->translation);
    SetRotMatrix(&g_Menu->matTransform);
    SetTransMatrix(&g_Menu->matTransform);
}

void SaveMenuUpdateAndRender(void) {
    GfxEnvironment* pNextGfxEnv;
    int renderContext;

    // Debugging
    if (*g_DebuggerState != -1) {
        pollhost();
    }

    SaveMenuPollInput();
    GameCheckAndHandleSoftReset();

    // Rotate graphics environment
    pNextGfxEnv = &g_Menu->gfxEnvs[0];
    if (g_Menu->pGfxEnv == &g_Menu->gfxEnvs[0]) {
        pNextGfxEnv = &g_Menu->gfxEnvs[1];
    }
    g_Menu->pGfxEnv = pNextGfxEnv;

    g_Menu->renderContext = g_Menu->renderContext == 0;
    ClearOTagR(g_Menu->pGfxEnv->ot, 0x10);
    SaveMenuUpdateTransitionEffect();
    SaveMenuRender();
    renderContext = g_Menu->renderContext == 0;
    DrawSync(0);
    Vsync(0);
    PutDrawEnv(&g_Menu->pGfxEnv->drawEnv);
    PutDispEnv(&g_Menu->pGfxEnv->dispEnv);
    MoveImage(&g_Menu->pSelectionMenu->vramRect, 0, renderContext * MENU_SCREEN_HEIGHT);
    DrawOTag(&g_Menu->pGfxEnv->ot[0xF]);
}

void SaveMenuInitializePointerCursors(u_char mode) {
    int i;

    g_Menu->pCursors = HeapAlloc(sizeof(MenuPointerCursors), 0);
    bzero(g_Menu->pCursors, sizeof(MenuPointerCursors));

    switch (mode) {
        case 0:
            g_Menu->pManager->shouldRenderCursors = TRUE;
            g_Menu->pCursors->shouldUpdatePosition[0] = TRUE;
            g_Menu->pCursors->shouldUpdatePosition[1] = TRUE;
            /* fallthrough */
        case 2:
            for (i = 0; i < MENU_MAX_NUM_CURSORS; i++) {
                MenuResourceBuildScaledPolys(
                    g_Menu->resources, MENU_TEX_POINTER_CURSOR,
                    &g_Menu->pCursors->polysCursor[i * 2], g_Menu->renderContext,
                    g_PointerCursorInitX[i], g_PointerCursorInitY[i],
                    0x800
                );
                g_Menu->pCursors->renderContexts[i] = g_Menu->renderContext;
            }
            return;
        case 3:
            MenuResourceBuildScaledPolys(
                g_Menu->resources, MENU_TEX_POINTER_CURSOR,
                &g_Menu->pCursors->polysCursor[0], g_Menu->renderContext,
                0, 0,
                0x800
            );
            g_Menu->pCursors->renderContexts[0] = g_Menu->renderContext;
            g_Menu->pManager->shouldRenderCursors = TRUE;
            return;
        case 1:
            return;
    }
}

void SaveMenuFreePointerCursors(void) {
    g_Menu->pManager->shouldRenderCursors = FALSE;
    SaveMenuUpdateAndRender();
    HeapFree(g_Menu->pCursors);
}

void SaveMenuStartOpenAnimation(void) {
    g_Menu->transitionEffectState = MENU_OPEN_ANIMATION_START;
    SaveMenuPlaySoundEffect(0x5B);
}

void SaveMenuStartCloseMenuTransition(void) {
    g_Menu->transitionEffectState = MENU_CLOSE_ANIMATION_START;
    SaveMenuPlaySoundEffect(0x5C);
}
