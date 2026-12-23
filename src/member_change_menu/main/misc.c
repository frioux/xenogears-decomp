#include "common.h"

#include "psyq/libgpu.h"
#include "system/archive.h"
#include "system/controller.h"
#include "system/menu.h"
#include "main/game.h"
#include "system/string.h"
#include "system/model.h"
#include "system/graphics.h"
#include "system/memory.h"
#include "psyq/libetc.h"
#include "system/kernel.h"

// Defined with u16 x, y, scale and u8 mirror flags; no caller here masks them
extern s32 MenuResourceBuildMirroredPolys(MenuResourceDirectory* pDir, u32 index, POLY_FT4* pPrims, s32 context, s32 x, s32 y, s32 scale, s32 mirrorX, s32 mirrorY);

// Size of the selection menu's framebuffer rect; UpdateAndRender copies it to the other
// display buffer one MENU_SCREEN_HEIGHT further down in VRAM.
#define MENU_SCREEN_WIDTH 320
#define MENU_SCREEN_HEIGHT 224
// mainMenuPrevChoice while no option has been selected yet
// Pixels a window grows by per frame while its opening tween runs
#define MENU_WINDOW_OPEN_STEP 0x20
// START is the one input id the MENU_INPUT_* group in system/menu.h has no name for
#define MENU_INPUT_START 0xB
// g_MenuResourcesFile archive entries, in the order LoadResources decompresses them
#define MENU_RES_ICON_TIM 1
#define MENU_RES_TEXTURES 2
#define MENU_RES_TEXTURE_TABLE 3
#define MENU_RES_STRING_BANK 4
// The menu's SEDS sound bank: its index in the ARCHIVE_DIR_MENUS directory, sized and read
// by LoadResources and handed to SoundAddSedsEntry
#define MENU_ARCHIVE_SEDS_ENTRY 5
// Windows 0 and 1 are allocated by the menu setup, so InitializeWindow allocates only from
// this index up
// Entries in g_MemberChangeMenuStatLabelGlyphIndexes: the "LV", "HP/" and "MP/" glyphs
#define MENU_STAT_LABEL_GLYPH_COUNT 9

// Bit masks
extern u_short g_MemberChangeMenuCharacterBitMasks[];
extern u_short g_MemberChangeMenuLockedCharacterFlags;
extern u_char g_MemberChangeMenuStringIds[];

extern int g_MemberChangeMenuPointerCursorInitX[]; // X positions for cursor?
// = { 0, 0, 180, 276 }
extern int g_MemberChangeMenuPointerCursorInitY[]; // Y positions for cursor?
// = { 0, 0, 200, 200}


// First 3 indices = party members
// Last 6 indices = benched members
extern int g_MemberChangeMenuCursorPositionsX[];
// = { 32, 32, 32, 144, 144, 144, 144, 144, 144 }
extern int g_MemberChangeMenuCursorPositionsY[];
// = { 38, 94, 150, 22,  54, 86, 118, 150, 182}

// Cursor position indices
extern s32 g_MemberChangeMenuPointerCursorBoxSlot[];

// Cursor X positions
extern s32 g_MemberChangeMenuPointerCursorBoxX[];
// = { 0x20, 0x28, 0x30, 0x38, 0x40, 0x48, 0x50, 0x58,
//     0x60, 0x68, 0x70, 0x78, 0x80, 0x88, 0x90, 0x140,
//     0xB0, 0xB8, 0xC0, 0xC8, 0xD0, 0xD8, 0xE0, 0xE8,
//     0xF0, 0xF8, 0x100, 0x108, 0x110, 0x118, 0x120, 0x140 };

// Cursor Y positions
extern s32 g_MemberChangeMenuPointerCursorBoxY[];
// = { 0xE, 0x22, 0x36, 0xE, 0x22, 0x36, 0xE, 0x22,
//     0x36, 0xE, 0x22, 0x36, 0xE, 0x22, 0x36, 0x100,
//     0xE, 0x22, 0x36, 0xE, 0x22, 0x36, 0xE, 0x22,
//     0x36, 0xE, 0x22, 0x36, 0xE, 0x22, 0x36, 0x100 };

extern int g_MemberChangeMenuBenchedCharPositionsX[];
extern int g_MemberChangeMenuCurCharPositionsX[];
extern int g_MemberChangeMenuBenchedCharPositionsY[];
extern int g_MemberChangeMenuCurCharPositionsY[];
extern int g_MemberChangeMenuCharTexcoordsU[];
extern int g_MemberChangeMenuCharTexcoordsV[];

extern s32 g_MemberChangeMenuStatLabelGlyphIndexes[];
// = { 0x15, 0x1F, 0xFFFF, 0x11, 0x19, 0x3E, 0x16, 0x19, 0x3E }
// = { 'L', 'V',   0xFFFF, 'H',  'P',  '/',  'M'   'P'   '/'  }


static inline void MemberChangeMenuSetSystemPalette(void* pPrim, u8 flag) {
    POLY_FT4* pPoly_ = pPrim;
    pPoly_->clut = flag ? g_SystemPalette2 : g_SystemPalette1;
}

u_short MemberChangeMenuIsCharacterFlagSet(u_short flags, u_char characterId) {
    return g_MemberChangeMenuCharacterBitMasks[characterId] & flags;
}

void MemberChangeMenuCardDataManager(u_char isInitialization) {
    if (isInitialization) {
        g_Menu->pCardData = HeapAlloc(sizeof(MenuCardData), 0);
        bzero(g_Menu->pCardData, sizeof(MenuCardData));
        return;
    }
    HeapFree(g_Menu->pCardData);
}

// Initialize or free the manager which handles the menu logic
void MemberChangeMenuManagerManager(u_char isInitialization) {
    if (isInitialization) {
        g_Menu->pManager = HeapAlloc(sizeof(MenuManager), 0);
        bzero(g_Menu->pManager, sizeof(MenuManager));
        return;
    }
    HeapFree(g_Menu->pManager);
}

void MemberChangeMenuSelectionMenuManager(u_char bIsInitialization) {
    if (bIsInitialization) {
        g_Menu->pSelectionMenu = HeapAlloc(sizeof(MenuSelectionMenu), 0);
        bzero(g_Menu->pSelectionMenu, sizeof(MenuSelectionMenu));
        return;
    }
    HeapFree(g_Menu->pSelectionMenu);
}

void MemberChangeMenuSubMenuPrimsManager(u_char isInitialization) {
    if (isInitialization) {
        g_Menu->pSubmenuPrims = HeapAlloc(sizeof(MenuSubMenuPrims), 0);
        bzero(g_Menu->pSubmenuPrims, sizeof(MenuSubMenuPrims));
        return;
    }
    HeapFree(g_Menu->pSubmenuPrims);
}

void MemberChangeMenuDressingRoomManager(u_char isInitialization) {
    if (isInitialization) {
        g_Menu->pDressingRoom = HeapAlloc(sizeof(MenuDressingRoom), 0);
        bzero(g_Menu->pDressingRoom, sizeof(MenuDressingRoom));
        return;
    }
    HeapFree(g_Menu->pDressingRoom);
}

void MemberChangeMenuCursorPrimsManager(u_char isInitialization) {
    if (isInitialization) {
        g_Menu->pCursorPrims = HeapAlloc(sizeof(MenuSelectionCursorPrims), 0);
        bzero(g_Menu->pCursorPrims, sizeof(MenuSelectionCursorPrims));
        return;
    }
    HeapFree(g_Menu->pCursorPrims);
}

// Initialize or free character data used by the menu
void MemberChangeMenuSetCharacters(u_char isInitialization) {
    int i;

    if (isInitialization) {
        for (i = 0; i < MAX_BENCHED_PARTY_MEMBERS; i++) {
            g_Menu->benchedCharacters[i] = HeapAlloc(sizeof(MenuCharacter), 0);
            bzero(g_Menu->benchedCharacters[i], sizeof(MenuCharacter));
        }

        for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
            g_Menu->currentCharacters[i] = HeapAlloc(sizeof(MenuCharacter), 0);
            bzero(g_Menu->currentCharacters[i], sizeof(MenuCharacter));
        }
        return;
    }

    for (i = 0; i < MAX_BENCHED_PARTY_MEMBERS; i++) {
        HeapFree(g_Menu->benchedCharacters[i]);
    }

    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        HeapFree(g_Menu->currentCharacters[i]);
    }
}

void MemberChangeMenuLoadResources(void) {
    void* pResourceEntry;
    u32* pResources;
    u8 _unused[0x60];

    pResources = g_MenuResourcesFile;
    ResolveArchiveEntryPointers(pResources);

    // Xenogears Icon TIM
    pResourceEntry = LZSSHeapDecompress(pResources[MENU_RES_ICON_TIM], 1);
    OpenTIM(pResourceEntry);
    ReadTIM(&g_Menu->pCardData->tim);
    g_Menu->pCardData->saveFileMagic[0] = 0x53;
    g_Menu->pCardData->saveFileMagic[1] = 0x43;
    g_Menu->pCardData->saveIconDisplayFlag = 0x11;
    g_Menu->pCardData->saveBlockCount = 1;
    bzero(g_Menu->pCardData->saveTitle, sizeof(g_Menu->pCardData->saveTitle));
    memmove(&g_Menu->pCardData->saveIconPalette, g_Menu->pCardData->tim.caddr, sizeof(g_Menu->pCardData->saveIconPalette));
    memmove(&g_Menu->pCardData->saveIconImage, g_Menu->pCardData->tim.paddr, sizeof(g_Menu->pCardData->saveIconImage));
    HeapFree(pResourceEntry);

    // Menu TIM Textures
    pResourceEntry = LZSSHeapDecompress(pResources[MENU_RES_TEXTURES], 1);
    ModelLoadTextureBlock(pResourceEntry);
    HeapFree(pResourceEntry);

    // Table for where to find textures (UVs, sizes etc.) for the TIMs loaded above
    g_Menu->resources = LZSSHeapDecompress(pResources[MENU_RES_TEXTURE_TABLE], 0);

    g_Menu->pStringBank = LZSSHeapDecompress(pResources[MENU_RES_STRING_BANK], 0);

    if (g_MenuDebugEnabled) {
        ArchiveSetIndex(ARCHIVE_DIR_MENUS, 0x2);
        g_MenuSedsFile = HeapAlloc(ArchiveDecodeAlignedSize(MENU_ARCHIVE_SEDS_ENTRY), 0);
        ArchiveReadFileToBuffer(MENU_ARCHIVE_SEDS_ENTRY, g_MenuSedsFile, 0, 0x80);
        ArchiveCdDataSync(0);
        ArchiveSetIndex(ARCHIVE_DIR_MENUS, 0x0);
        SoundAddSedsEntry(g_MenuSedsFile);
    }
    g_Menu->pSoundFile = g_MenuSedsFile;

    HeapFree(pResources);
}

void MemberChangeMenuInitialize(void) {
    int flags;
    int i;
    int partyMemberID;

    g_Menu->mainMenuChoice = 4;
    g_Menu->mainMenuPrevChoice = MENU_CHOICE_NONE;
    g_Menu->cardCheckTimer = MENU_CARD_CHECK_INTERVAL_FRAMES;
    g_Menu->cardOperation = MENU_CARD_OPERATION_NO_CARD;
    g_Menu->unk335 = 0;

    // Check flags to see which characters are available and not
    flags = (g_GameState.characterFlags & g_GameState.FrMask) & MENU_CHARACTER_FLAG_MASK;
    for (i = 0; i < 0x10; i++) {
        if (MemberChangeMenuIsCharacterFlagSet(flags, i)) {
            g_Menu->availableCharacters[i] = TRUE;
        } else {
            g_Menu->availableCharacters[i] = FALSE;
        }
    }

    // Set our current characters in the menu
    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        partyMemberID = g_GameState.partyMembers[i];
        if (partyMemberID != CHARACTER_ID_NONE && g_Menu->availableCharacters[partyMemberID]) {
            g_Menu->pManager->currentCharacterIDs[i] = partyMemberID;
        } else {
            g_Menu->pManager->currentCharacterIDs[i] = CHARACTER_ID_NONE;
        }
    }

    MemberChangeMenuLoadResources();
}

void MemberChangeMenuResetRenderContext(void) {
    g_Menu->renderContext = 0;
}

void MemberChangeMenuLoadTextPalette(void) {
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

void MemberChangeMenuSetStringPrimitives(MenuString* pString, int index, s32 texVOffset, u32 attributes) {
    s32 semiTransBits;
    int i;
    POLY_FT4* pPoly;
    u32 attr  = attributes;

    for (i = 0; i < MENU_RENDER_CONTEXT_COUNT; i++) {
        pPoly = &pString->polys[i];
        semiTransBits = 0;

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
                texCoordU,                   texCoordV,
                texCoordU + pString->width,  texCoordV,
                texCoordU,                   texCoordV + FONT_LETTER_HEIGHT,
                texCoordU + pString->width,  texCoordV + FONT_LETTER_HEIGHT
            );
            #undef texCoordV
            #undef texCoordU
        } else {
            if (!(attr & 0x80)) {
                semiTransBits = 0x20;
                SetSemiTrans(pPoly, 1);
                setRGB0(pPoly, semiTransBits, semiTransBits, semiTransBits);
            }

            pString->palette = (attr & 0x7F) + 0xFF;
            setTPage(pPoly, 0, 0, 0x180, 0x80);
            pPoly->tpage = semiTransBits | pPoly->tpage;

            #define texCoordU ((index & 1) * 0x60)
            #define texCoordV (((index / 2) * FONT_LETTER_HEIGHT) + texVOffset)
            setUV4(
                pPoly,
                texCoordU,                   texCoordV,
                texCoordU + pString->width,  texCoordV,
                texCoordU,                   texCoordV + FONT_LETTER_HEIGHT,
                texCoordU + pString->width,  texCoordV + FONT_LETTER_HEIGHT
            );
            #undef texCoordV
            #undef texCoordU
        }

        MemberChangeMenuSetSystemPalette(pPoly, pString->palette);
    }

    pString->hasVertices = 0;
}

void MemberChangeMenuRenderStringsToVram(MenuString* pStringList, u_char* pStringIdList, s32 yOffset, s32 count) {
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

        MemberChangeMenuSetStringPrimitives(&pStringList[i], i, yOffset, 0);
        MemberChangeMenuSetStringPrimitives(&pStringList[i + 1], i + 1, yOffset, 0);

        LoadImage(pRect, g_Menu->titleStrings[0].pVramBuffer);
        DrawSync(0);
    }
}

void MemberChangeMenuInitializeMenuStrings(void) {
    SystemTransferPaletteToVRAM(0, 0x1D1);
    g_Menu->titleStrings[0].pVramBuffer = HeapAlloc(0x38E, 0);
    MemberChangeMenuRenderStringsToVram(&g_Menu->titleStrings[0], g_MemberChangeMenuStringIds, 0, 4);
    MemberChangeMenuLoadTextPalette();
}

void MemberChangeMenuInitializeWindowBorders(void) {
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

void MemberChangeMenuHidePointerCursor(void) {
    g_Menu->pManager->shouldRenderPointerCursor = FALSE;
    g_Menu->pManager->unk3 = FALSE;
}

// Initialize POLY_G4
void MemberChangeMenuSetPolyG4Gradient(POLY_G4* pPoly, u_char red, u_char green, u_char blue) {
    SetPolyG4(pPoly);
    setRGB0(pPoly, red, green, blue);
    setRGB1(pPoly, red, green, blue);
    setRGB2(pPoly, 0, 0, 0);
    setRGB3(pPoly, 0, 0, 0);
}

void MemberChangeMenuInitializeCursorPrims(void) {
    RECT rect;
    int i;

    rect.y = 0;
    rect.x = 0;
    rect.h = 256;
    rect.w = 256;

    MemberChangeMenuHidePointerCursor();

    for (i = 0; i < MENU_RENDER_CONTEXT_COUNT; i++) {
        // Unknown effect, seems to be unused
        MemberChangeMenuSetPolyG4Gradient(&g_Menu->pCursorPrims->polyG4s[i], 128, 128, 0);
        SetSemiTrans(&g_Menu->pCursorPrims->polyG4s[i], 1);

        SetLineF3(&g_Menu->pCursorPrims->lines1[i]);
        setRGB0(&g_Menu->pCursorPrims->lines1[i], 0, 64, 0);

        SetLineF3(&g_Menu->pCursorPrims->lines2[i]);
        setRGB0(&g_Menu->pCursorPrims->lines2[i], 0, 64, 0);

        // Background dimming screen
        SetPolyF4(&g_Menu->pCursorPrims->polysDimEffect[i]);
        setXY4(&g_Menu->pCursorPrims->polysDimEffect[i],
            0,                     0,
            MENU_SCREEN_WIDTH,     0,
            0,                     MENU_SCREEN_HEIGHT,
            MENU_SCREEN_WIDTH,     MENU_SCREEN_HEIGHT
        );
        setRGB0(&g_Menu->pCursorPrims->polysDimEffect[i], 128, 128, 128);
        SetSemiTrans(&g_Menu->pCursorPrims->polysDimEffect[i], 1);

        SetDrawMode(&g_Menu->pCursorPrims->drModes1[i], 0, 0, GetTPage(0, 0, 0x140, 128), &rect);
        SetDrawMode(&g_Menu->pCursorPrims->drawModeDimEffect[i], 0, 0, GetTPage(0, 2, 0x180, 0), &rect);
    }
}

// Set vertices relative to center of screen?
void MemberChangeMenuSetQuadVertices(SVECTOR* pVertices, u_short x, u_short y, u_short width, u_short height) {
    pVertices[0].vx = x - (MENU_SCREEN_WIDTH / 2);
    pVertices[0].vy = y - (MENU_SCREEN_HEIGHT / 2);
    pVertices[0].vz = 0;

    pVertices[1].vx = x + width - (MENU_SCREEN_WIDTH / 2);
    pVertices[1].vy = y - (MENU_SCREEN_HEIGHT / 2);
    pVertices[1].vz = 0;

    pVertices[2].vx = x - (MENU_SCREEN_WIDTH / 2);
    pVertices[2].vy = y + height - (MENU_SCREEN_HEIGHT / 2);
    pVertices[2].vz = 0;

    pVertices[3].vx = x + width - (MENU_SCREEN_WIDTH / 2);
    pVertices[3].vy = y + height - (MENU_SCREEN_HEIGHT / 2);
    pVertices[3].vz = 0;
}

void MemberChangeMenuSetPolySemiTransGrey(P_TAG* pPrim) {
    SetSemiTrans(pPrim, 1);
    SetShadeTex(pPrim, 0);
    setRGB0(pPrim, 128, 128, 128);
}

void MemberChangeMenuInitializeWindowGraphics(unsigned char index) {
    RECT rect;
    MenuWindow* pWindow;
    unsigned char i;

    pWindow = g_Menu->windows[index];

    rect.y = 0;
    rect.x = 0;
    rect.h = 0x100;
    rect.w = 0x100;

    g_Menu->pManager->shouldRenderWindow[index] = FALSE;
    g_Menu->pManager->isWindowOpening[index] = 0;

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

void MemberChangeMenuInitializeScrollBar(unsigned char index, u_short x, u_short y, u_short width, u_short height) {
    MenuWindow* pWindow;

    pWindow = g_Menu->windows[index];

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

    MemberChangeMenuSetQuadVertices(pWindow->vertsScrollBarEnds, x, y, 8, 8);
    MemberChangeMenuSetQuadVertices(&pWindow->vertsScrollBarEnds[4], x, y + height, 8, -8);
    MemberChangeMenuSetQuadVertices(pWindow->vertsScrollBarEmpty, x, y + 8, 8, height - 8);
}

void MemberChangeMenuInitializeWindowBorderCorners(unsigned char index, u_short x, u_short y, u_short width, u_short height) {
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

    MemberChangeMenuSetQuadVertices(
        pWindow->vertsWindowBorderCorners,
        x - 8,
        y + 8,
        16, -16
    );
    MemberChangeMenuSetQuadVertices(
        &pWindow->vertsWindowBorderCorners[4],
        x + width + 8,
        y + 8,
        -16, -16
    );
    MemberChangeMenuSetQuadVertices(
        &pWindow->vertsWindowBorderCorners[8],
        x - 8,
        y + height - 8,
        16, 16
    );
    MemberChangeMenuSetQuadVertices(
        &pWindow->vertsWindowBorderCorners[0xC],
        x + width + 8,
        y + height - 8,
        -16, 16
    );

    for (i = 0; i < MENU_WINDOW_BORDER_CORNER_COUNT; i++) {
        MemberChangeMenuSetPolySemiTransGrey(&pWindow->polysWindowBorderCorners[i * MENU_RENDER_CONTEXT_COUNT + g_Menu->renderContext]);
    }
}

void MemberChangeMenuSetWindowBorderTop(unsigned char index, u_short x, u_short y, u_short width) {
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
        &pWindow->polysWindowBorderTop[MENU_RENDER_CONTEXT_COUNT + g_Menu->renderContext],
        0, 132,
        7, 132,
        0, 148,
        7, 148
    );

    innerWidth = width - (MENU_WINDOW_BORDER_SIZE * 2);
    halfInnerWidth = innerWidth / 2;

    MemberChangeMenuSetQuadVertices(
        pWindow->vertsWindowBorderTop1,
        x + MENU_WINDOW_BORDER_SIZE,
        y - MENU_WINDOW_BORDER_SIZE,
        halfInnerWidth,
        MENU_WINDOW_BORDER_SIZE * 2
    );

    MemberChangeMenuSetQuadVertices(
        pWindow->vertsWindowBorderTop2,
        x + MENU_WINDOW_BORDER_SIZE + halfInnerWidth,
        y - MENU_WINDOW_BORDER_SIZE,
        halfInnerWidth,
        MENU_WINDOW_BORDER_SIZE * 2
    );

    for (i = 0; i < 2; i++) {
        MemberChangeMenuSetPolySemiTransGrey(&pWindow->polysWindowBorderTop[i * MENU_RENDER_CONTEXT_COUNT + g_Menu->renderContext]);
    }
}

void MemberChangeMenuSetWindowBorderBottom(u_char index, u_short x, u_short y, u_short width, u_short height) {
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
        &pWindow->polysWindowBorderBottom[MENU_RENDER_CONTEXT_COUNT + g_Menu->renderContext],
        8, 132,
        15, 132,
        8, 148,
        15, 148
    );

    innerWidth = width - (MENU_WINDOW_BORDER_SIZE * 2);
    width = innerWidth / 2;
    height = y + height - MENU_WINDOW_BORDER_SIZE;

    MemberChangeMenuSetQuadVertices(
        pWindow->vertsWindowBorderBottom1,
        x + MENU_WINDOW_BORDER_SIZE,
        height,
        width, MENU_WINDOW_BORDER_SIZE * 2
    );
    MemberChangeMenuSetQuadVertices(
        pWindow->vertsWindowBorderBottom2,
        x + MENU_WINDOW_BORDER_SIZE + width,
        height,
        width, MENU_WINDOW_BORDER_SIZE * 2
    );

    for (i = 0; i < 2; i++) {
        MemberChangeMenuSetPolySemiTransGrey(&pWindow->polysWindowBorderBottom[i * MENU_RENDER_CONTEXT_COUNT + g_Menu->renderContext]);
    }
}

void MemberChangeMenuSetWindowBorderLeft(u_char index, u_short x, u_short y, u_short height) {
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
        &pWindow->polysWindowBorderLeft[MENU_RENDER_CONTEXT_COUNT + g_Menu->renderContext],
        16, 132,
        32, 132,
        16, 139,
        32, 139
    );

    innerHeight = height - (MENU_WINDOW_BORDER_SIZE * 2);
    halfInnerHeight = innerHeight / 2;

    MemberChangeMenuSetQuadVertices(
        pWindow->vertsWindowBorderLeft1,
        x - MENU_WINDOW_BORDER_SIZE, y + MENU_WINDOW_BORDER_SIZE,
        MENU_WINDOW_BORDER_SIZE * 2, halfInnerHeight
    );
    MemberChangeMenuSetQuadVertices(
        pWindow->vertsWindowBorderLeft2,
        x - MENU_WINDOW_BORDER_SIZE, y + MENU_WINDOW_BORDER_SIZE + halfInnerHeight,
        MENU_WINDOW_BORDER_SIZE * 2, halfInnerHeight
    );

    for (i = 0; i < 2; i++) {
        MemberChangeMenuSetPolySemiTransGrey(&pWindow->polysWindowBorderLeft[i * MENU_RENDER_CONTEXT_COUNT + g_Menu->renderContext]);
    }
}

void MemberChangeMenuSetWindowBorderRight(u_char index, u_short x, u_short y, u_short width, u_short height) {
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
        &pWindow->polysWindowBorderRight[MENU_RENDER_CONTEXT_COUNT + g_Menu->renderContext],
        16, 140,
        32, 140,
        16, 147,
        32, 147
    );

    width = x + width - MENU_WINDOW_BORDER_SIZE;
    innerHeight = height - (MENU_WINDOW_BORDER_SIZE * 2);
    halfInnerHeight = innerHeight / 2;

    MemberChangeMenuSetQuadVertices(
        pWindow->vertsWindowBorderRight1,
        width, y + MENU_WINDOW_BORDER_SIZE,
        MENU_WINDOW_BORDER_SIZE * 2, halfInnerHeight
    );
    MemberChangeMenuSetQuadVertices(
        pWindow->vertsWindowBorderRight2,
        width, y + MENU_WINDOW_BORDER_SIZE + halfInnerHeight,
        MENU_WINDOW_BORDER_SIZE * 2, halfInnerHeight
    );

    for (i = 0; i < 2; i++) {
        MemberChangeMenuSetPolySemiTransGrey(&pWindow->polysWindowBorderRight[i * MENU_RENDER_CONTEXT_COUNT + g_Menu->renderContext]);
    }
}

void MemberChangeMenuSetWindow(u_char index, u_short x, u_short y, u_short width, u_short height, u_char useDefaultMatrix, int zIndex, u_char hasScrollBar) {
    MenuWindow* pWindow;

    pWindow = g_Menu->windows[index];
    g_Menu->pManager->shouldRenderWindow[index] = FALSE;
    MemberChangeMenuSetQuadVertices(pWindow->vertsBackground, x, y, width, height);
    MemberChangeMenuInitializeWindowBorderCorners(index, x, y, width, height);
    MemberChangeMenuSetWindowBorderTop(index, x, y, width);
    MemberChangeMenuSetWindowBorderBottom(index, x, y, width, height);
    MemberChangeMenuSetWindowBorderLeft(index, x, y, height);
    MemberChangeMenuSetWindowBorderRight(index, x, y, width, height);
    if (hasScrollBar) {
        MemberChangeMenuInitializeScrollBar(index, x, y, width, height);
    }
    pWindow->hasScrollBar = hasScrollBar;
    pWindow->useDefaultMatrix = useDefaultMatrix;
    pWindow->zIndex = zIndex;
    pWindow->renderContext = g_Menu->renderContext;
    g_Menu->pManager->shouldRenderWindow[index] = TRUE;
}

void MemberChangeMenuFreeWindow(u_char index) {
    g_Menu->pManager->shouldRenderWindow[index] = FALSE;
    g_Menu->pManager->isWindowOpening[index] = 0;
    HeapFree(g_Menu->windows[index]);
    HeapFree(g_Menu->windowParameters[index]);
}

void MemberChangeMenuInitializeWindow(u_char windowIndex, u_short x, u_short y, u_short width, u_short height, u_char shouldInitializeHandle, u8 useDefaultMatrix, int zIndex, u_char hasScrollBar) {
    MenuWindowParameters* pWindowParams;

    if (windowIndex >= MENU_PREALLOCATED_WINDOW_COUNT) {
        g_Menu->windows[windowIndex] = HeapAlloc(sizeof(MenuWindow), 0);
        bzero(g_Menu->windows[windowIndex], sizeof(MenuWindow));
        g_Menu->windowParameters[windowIndex] = HeapAlloc(sizeof(MenuWindowParameters), 0);
        bzero(g_Menu->windowParameters[windowIndex] , sizeof(MenuWindowParameters));
        MemberChangeMenuInitializeWindowGraphics(windowIndex);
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

    MemberChangeMenuSetWindow(windowIndex, x, y, width, height, useDefaultMatrix, zIndex, hasScrollBar);
}

void MemberChangeMenuUpdateWindowAnimations(void) {
    u_char numDimensionsOpen;
    int i;
    MenuWindowParameters* pWindowInfo;

    for (i = 0; i < MENU_MAX_NUM_WINDOWS; i++) {
        pWindowInfo = g_Menu->windowParameters[i];
        if ((g_Menu->pManager->isWindowOpening[i]) && pWindowInfo->isOpen == 0) {

            numDimensionsOpen = 0;

            if ((pWindowInfo->curWidth + MENU_WINDOW_OPEN_STEP) >= pWindowInfo->width) {
                pWindowInfo->curWidth = pWindowInfo->width;
                numDimensionsOpen += 1;
            } else {
                pWindowInfo->curWidth += MENU_WINDOW_OPEN_STEP;
            }

            if ((pWindowInfo->curHeight + MENU_WINDOW_OPEN_STEP) >= pWindowInfo->height) {
                pWindowInfo->curHeight = pWindowInfo->height;
                numDimensionsOpen += 1;
            } else {
                pWindowInfo->curHeight += MENU_WINDOW_OPEN_STEP;
            }

            if (numDimensionsOpen == 2) {
                pWindowInfo->isOpen = 1;
            }

            MemberChangeMenuSetWindow(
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

void MemberChangeMenuRenderPointerCursors(void) {
    int i;

    if (g_Menu->pManager->shouldRenderCursors) {
        for (i = 0; i < MENU_MAX_NUM_CURSORS; i++) {
            if (g_Menu->pCursors->shouldRender[i]) {
                if (g_Menu->pCursors->shouldUpdatePosition[i]) {
                    setXY4(
                        &g_Menu->pCursors->polysCursor[i * MENU_RENDER_CONTEXT_COUNT + g_Menu->pCursors->renderContexts[i]],
                        g_MemberChangeMenuPointerCursorBoxX[g_MemberChangeMenuPointerCursorBoxSlot[g_Menu->pCardData->selectedSlot]] + 8,
                        g_MemberChangeMenuPointerCursorBoxY[g_MemberChangeMenuPointerCursorBoxSlot[g_Menu->pCardData->selectedSlot]] - 6,
                        g_MemberChangeMenuPointerCursorBoxX[g_MemberChangeMenuPointerCursorBoxSlot[g_Menu->pCardData->selectedSlot]] + 24,
                        g_MemberChangeMenuPointerCursorBoxY[g_MemberChangeMenuPointerCursorBoxSlot[g_Menu->pCardData->selectedSlot]] - 6,
                        g_MemberChangeMenuPointerCursorBoxX[g_MemberChangeMenuPointerCursorBoxSlot[g_Menu->pCardData->selectedSlot]] + 8,
                        g_MemberChangeMenuPointerCursorBoxY[g_MemberChangeMenuPointerCursorBoxSlot[g_Menu->pCardData->selectedSlot]] + 10,
                        g_MemberChangeMenuPointerCursorBoxX[g_MemberChangeMenuPointerCursorBoxSlot[g_Menu->pCardData->selectedSlot]] + 24,
                        g_MemberChangeMenuPointerCursorBoxY[g_MemberChangeMenuPointerCursorBoxSlot[g_Menu->pCardData->selectedSlot]] + 10
                    );
                }

                AddPrim(
                    &g_Menu->pGfxEnv->ot[4],
                    &g_Menu->pCursors->polysCursor[i * MENU_RENDER_CONTEXT_COUNT + g_Menu->pCursors->renderContexts[i]]
                );
            }
        }
    }
}

void MemberChangeMenuAddTitleStringPrims(void) {
    int i;

    for (i = 0; i < 4; i++) {
        if (g_Menu->pManager->shouldRenderTitleStrings[i]) {
            AddPrim(&g_Menu->pGfxEnv->ot[4],  &g_Menu->titleStrings[i].polys[g_Menu->titleStrings[i].renderContext]);
        }
    }
}

void MemberChangeMenuAddOptionStringPrims(void) {
    int i;

    for (i = 0; i < 8; i++) {
        if (g_Menu->pManager->shouldRenderStrings[i]) {
            AddPrim(&g_Menu->pGfxEnv->ot[4], &g_Menu->optionStrings[i].polys[g_Menu->optionStrings[i].renderContext]);
        }
    }
}

void MemberChangeMenuAddSubMenuChoiceStringPrims(void) {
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

// Draw the black dimming effect
void MemberChangeMenuAddDimEffectPrims(void) {
    AddPrim(&g_Menu->pGfxEnv->ot[8], &g_Menu->pCursorPrims->polysDimEffect[g_Menu->renderContext]);
    AddPrim(&g_Menu->pGfxEnv->ot[8], &g_Menu->pCursorPrims->drawModeDimEffect[g_Menu->renderContext]);
}

void MemberChangeMenuRenderCharacter(MenuCharacter* pCharacter, u_char isPartyCharacter) {
    int i;

    if (pCharacter->shouldRender) {
        AddPrim(&g_Menu->pGfxEnv->ot[4], &pCharacter->polysPortraitSmall[pCharacter->renderContext]);
        AddPrim(&g_Menu->pGfxEnv->ot[4], &pCharacter->polysName[pCharacter->renderContext]);

        for (i = 0; i < pCharacter->descriptionStringsLength; i++) {
            AddPrim(
                &g_Menu->pGfxEnv->ot[4],
                &pCharacter->polysDescriptionStrings[i * MENU_RENDER_CONTEXT_COUNT + pCharacter->renderContext]
            );
        }

        for (i = 0; i < pCharacter->levelStringLength; i++) {
            AddPrim(
                &g_Menu->pGfxEnv->ot[4],
                &pCharacter->polysLevelString[i * MENU_RENDER_CONTEXT_COUNT + pCharacter->renderContext]
            );
        }

        for (i = 0; i < pCharacter->hpStringLength; i++) {
            AddPrim(
                &g_Menu->pGfxEnv->ot[4],
                &pCharacter->polysHpString[i * MENU_RENDER_CONTEXT_COUNT + pCharacter->renderContext]
            );
        }

        for (i = 0; i < pCharacter->maxHpStringLength; i++) {
            AddPrim(
                &g_Menu->pGfxEnv->ot[4],
                &pCharacter->polysMaxHpString[i * MENU_RENDER_CONTEXT_COUNT + pCharacter->renderContext]
            );
        }

        for (i = 0; i < pCharacter->mpStringLength; i++) {
            AddPrim(
                &g_Menu->pGfxEnv->ot[4],
                &pCharacter->polysMpString[i * MENU_RENDER_CONTEXT_COUNT + pCharacter->renderContext]
            );
        }

        for (i = 0; i < pCharacter->maxMpStringLength; i++) {
            AddPrim(
                &g_Menu->pGfxEnv->ot[4],
                &pCharacter->polysMaxMpString[i * MENU_RENDER_CONTEXT_COUNT + pCharacter->renderContext]
            );
        }

        if (isPartyCharacter) {
            for (i = 0; i < pCharacter->polys2D0PrimCount; i++) {
                AddPrim(
                    &g_Menu->pGfxEnv->ot[4],
                    &pCharacter->polys2D0[i * MENU_RENDER_CONTEXT_COUNT + pCharacter->renderContext]
                );
            }
        }
    }
}

void MemberChangeMenuRenderCharacters(void) {
    int i;

    if (g_Menu->pManager->shouldRenderCharacters) {
        for (i = 0; i < MAX_BENCHED_PARTY_MEMBERS; i++) {
            MemberChangeMenuRenderCharacter(g_Menu->benchedCharacters[i], FALSE);
        }

        for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
            MemberChangeMenuRenderCharacter(g_Menu->currentCharacters[i], TRUE);
        }
    }
}

void MemberChangeMenuRenderStringLayers(void) {
    MemberChangeMenuAddTitleStringPrims();
    MemberChangeMenuAddOptionStringPrims();
    MemberChangeMenuAddSubMenuChoiceStringPrims();
}

void MemberChangeMenuRenderTopWindowBorder(int index) {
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
        (long*) &pWindow->polysWindowBorderTop[MENU_RENDER_CONTEXT_COUNT + pWindow->renderContext].x0,
        (long*) &pWindow->polysWindowBorderTop[MENU_RENDER_CONTEXT_COUNT + pWindow->renderContext].x1,
        (long*) &pWindow->polysWindowBorderTop[MENU_RENDER_CONTEXT_COUNT + pWindow->renderContext].x2,
        (long*) &pWindow->polysWindowBorderTop[MENU_RENDER_CONTEXT_COUNT + pWindow->renderContext].x3,
        &interpolated,
        &flag
    );
    AddPrim(
        &g_Menu->pGfxEnv->ot[pWindow->zIndex],
        &pWindow->polysWindowBorderTop[MENU_RENDER_CONTEXT_COUNT + pWindow->renderContext]
    );
}

void MemberChangeMenuRenderBottomWindowBorder(int index) {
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
        (long*) &pWindow->polysWindowBorderBottom[MENU_RENDER_CONTEXT_COUNT + pWindow->renderContext].x0,
        (long*) &pWindow->polysWindowBorderBottom[MENU_RENDER_CONTEXT_COUNT + pWindow->renderContext].x1,
        (long*) &pWindow->polysWindowBorderBottom[MENU_RENDER_CONTEXT_COUNT + pWindow->renderContext].x2,
        (long*) &pWindow->polysWindowBorderBottom[MENU_RENDER_CONTEXT_COUNT + pWindow->renderContext].x3,
        &interpolated,
        &flag
    );
    AddPrim(
        &g_Menu->pGfxEnv->ot[pWindow->zIndex],
        &pWindow->polysWindowBorderBottom[MENU_RENDER_CONTEXT_COUNT + pWindow->renderContext]
    );
}

void MemberChangeMenuRenderLeftWindowBorder(int index) {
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
        (long*) &pWindow->polysWindowBorderLeft[MENU_RENDER_CONTEXT_COUNT + pWindow->renderContext].x0,
        (long*) &pWindow->polysWindowBorderLeft[MENU_RENDER_CONTEXT_COUNT + pWindow->renderContext].x1,
        (long*) &pWindow->polysWindowBorderLeft[MENU_RENDER_CONTEXT_COUNT + pWindow->renderContext].x2,
        (long*) &pWindow->polysWindowBorderLeft[MENU_RENDER_CONTEXT_COUNT + pWindow->renderContext].x3,
        &interpolated,
        &flag
    );
    AddPrim(
        &g_Menu->pGfxEnv->ot[pWindow->zIndex],
        &pWindow->polysWindowBorderLeft[MENU_RENDER_CONTEXT_COUNT + pWindow->renderContext]
    );
}

void MemberChangeMenuRenderRightWindowBorder(int index) {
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
        (long*) &pWindow->polysWindowBorderRight[MENU_RENDER_CONTEXT_COUNT + pWindow->renderContext].x0,
        (long*) &pWindow->polysWindowBorderRight[MENU_RENDER_CONTEXT_COUNT + pWindow->renderContext].x1,
        (long*) &pWindow->polysWindowBorderRight[MENU_RENDER_CONTEXT_COUNT + pWindow->renderContext].x2,
        (long*) &pWindow->polysWindowBorderRight[MENU_RENDER_CONTEXT_COUNT + pWindow->renderContext].x3,
        &interpolated,
        &flag
    );
    AddPrim(
        &g_Menu->pGfxEnv->ot[pWindow->zIndex],
        &pWindow->polysWindowBorderRight[MENU_RENDER_CONTEXT_COUNT + pWindow->renderContext]
    );
}

void MemberChangeMenuRenderWindowBackground(int index) {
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

// Project and queue window border corners for drawing
void MemberChangeMenuRenderWindowBorderCorners(int index) {
    long interpolated;
    long flag;
    int i;
    MenuWindow* pWindow;

    pWindow = g_Menu->windows[index];

    for (i = 0; i < MENU_WINDOW_BORDER_CORNER_COUNT; i++) {
        // Project vertices to x0/y0 coordinates of the polygon
        RotTransPers4(
            &pWindow->vertsWindowBorderCorners[i * 4],
            &pWindow->vertsWindowBorderCorners[i * 4 + 1],
            &pWindow->vertsWindowBorderCorners[i * 4 + 2],
            &pWindow->vertsWindowBorderCorners[i * 4 + 3],
            (long*) &pWindow->polysWindowBorderCorners[i * MENU_RENDER_CONTEXT_COUNT + pWindow->renderContext].x0,
            (long*) &pWindow->polysWindowBorderCorners[i * MENU_RENDER_CONTEXT_COUNT + pWindow->renderContext].x1,
            (long*) &pWindow->polysWindowBorderCorners[i * MENU_RENDER_CONTEXT_COUNT + pWindow->renderContext].x2,
            (long*) &pWindow->polysWindowBorderCorners[i * MENU_RENDER_CONTEXT_COUNT + pWindow->renderContext].x3,
            &interpolated,
            &flag
        );

        // Queue polygon for rendering
        AddPrim(
            &g_Menu->pGfxEnv->ot[pWindow->zIndex],
            &pWindow->polysWindowBorderCorners[i * MENU_RENDER_CONTEXT_COUNT + pWindow->renderContext]
        );
    }
}

// Project and queue scroll bar (without the scroll bar handle) for drawing
void MemberChangeMenuRenderScrollBar(int index) {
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
            &pWindow->polysScrollBarEnds[i * MENU_RENDER_CONTEXT_COUNT + pWindow->renderContext].x0,
            &pWindow->polysScrollBarEnds[i * MENU_RENDER_CONTEXT_COUNT + pWindow->renderContext].x1,
            &pWindow->polysScrollBarEnds[i * MENU_RENDER_CONTEXT_COUNT + pWindow->renderContext].x2,
            &pWindow->polysScrollBarEnds[i * MENU_RENDER_CONTEXT_COUNT + pWindow->renderContext].x3,
            &interpolated,
            &flag
        );
        AddPrim(
            &g_Menu->pGfxEnv->ot[pWindow->zIndex],
            &pWindow->polysScrollBarEnds[i * MENU_RENDER_CONTEXT_COUNT + pWindow->renderContext]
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

void MemberChangeMenuRenderWindows(void) {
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

                MemberChangeMenuRenderWindowBorderCorners(i);
                if (pWindow->hasScrollBar) {
                    MemberChangeMenuRenderScrollBar(i);
                }
                MemberChangeMenuRenderTopWindowBorder(i);
                MemberChangeMenuRenderBottomWindowBorder(i);
                MemberChangeMenuRenderLeftWindowBorder(i);
                MemberChangeMenuRenderRightWindowBorder(i);
                MemberChangeMenuRenderWindowBackground(i);

                PopMatrix();
            } else {
                MemberChangeMenuRenderWindowBorderCorners(i);
                if (pWindow->hasScrollBar) {
                    MemberChangeMenuRenderScrollBar(i);
                }
                MemberChangeMenuRenderTopWindowBorder(i);
                MemberChangeMenuRenderBottomWindowBorder(i);
                MemberChangeMenuRenderLeftWindowBorder(i);
                MemberChangeMenuRenderRightWindowBorder(i);
                MemberChangeMenuRenderWindowBackground(i);
            }
        }
    }
}

void MemberChangeMenuRender(void) {
    if (g_Menu->shouldDrawMenu) {
        MemberChangeMenuUpdateWindowAnimations();
        MemberChangeMenuRenderPointerCursors();
        MemberChangeMenuRenderStringLayers();
        MemberChangeMenuRenderCharacters();
        MemberChangeMenuRenderWindows();
    }
    MemberChangeMenuAddDimEffectPrims();
}

void MemberChangeMenuPlaySoundEffect(u_char soundEffectId) {
    SoundPlaySoundEffectOnLastPair((g_Menu->pSoundFile->sedId << 16) | soundEffectId);
}

void MemberChangeMenuPollInput(void) {
    u8 wasControllerUnplugged;
    u8 isLooping;
    s32 savedSpuChannelMask;
    u8 input;

    input = MENU_INPUT_IDLE;
    isLooping = 1;
    wasControllerUnplugged = 0;
    while (isLooping) {
        // Is the main controller not plugged in?
        if (ControllerGetType(0) == CONTROLLER_TYPE_NONE) {
            if (wasControllerUnplugged == 0) {
                wasControllerUnplugged++;
                SoundMuteAllSpuChannels();
                savedSpuChannelMask = g_PlayTimeVBlanks;
            }
            continue;
        }

        isLooping--;
        if (wasControllerUnplugged) {
            SoundEnableAllSpuChannels();
            g_PlayTimeVBlanks = savedSpuChannelMask;
        }
    }

    if (ControllerIsStateStackFull()) {
        ControllerResetState();
    } else {
        while (ControllerPopState()) {
            if (g_C1ButtonStatePressRepeat & CTRL_BTN_RIGHT) {
                input = MENU_INPUT_RIGHT;
                break;
            }
            if (g_C1ButtonStatePressRepeat & CTRL_BTN_DOWN) {
                input = MENU_INPUT_DOWN;
                break;
            }
            if (g_C1ButtonStatePressRepeat & CTRL_BTN_LEFT) {
                input = MENU_INPUT_LEFT;
                break;
            }
            if (g_C1ButtonStatePressRepeat & CTRL_BTN_UP) {
                input = MENU_INPUT_UP;
                break;
            }
            if (g_C1ButtonStateNewlyPressed & CTRL_BTN_CIRCLE) {
                input = MENU_INPUT_CONFIRM;
                break;
            }
            if (g_C1ButtonStateNewlyPressed & CTRL_BTN_CROSS) {
                input = MENU_INPUT_BACK;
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

void MemberChangeMenuUpdateAndRender(void) {
    GfxEnvironment* pNextGfxEnv;
    int renderContext;

    MemberChangeMenuPollInput();
    GameCheckAndHandleSoftReset();

    // Change current graphics buffer
    pNextGfxEnv = &g_Menu->gfxEnvs[0];
    if (g_Menu->pGfxEnv == &g_Menu->gfxEnvs[0]) {
        pNextGfxEnv = &g_Menu->gfxEnvs[1];
    }
    g_Menu->pGfxEnv = pNextGfxEnv;
    g_Menu->renderContext = g_Menu->renderContext == 0;

    ClearOTagR(g_Menu->pGfxEnv->ot, ARRAY_COUNT(g_Menu->pGfxEnv->ot));
    MemberChangeMenuRender();
    renderContext = g_Menu->renderContext == 0;
    DrawSync(0);
    Vsync(0);
    PutDrawEnv(&g_Menu->pGfxEnv->drawEnv);
    PutDispEnv(&g_Menu->pGfxEnv->dispEnv);
    MoveImage(&g_Menu->pSelectionMenu->vramRect, 0, renderContext * MENU_SCREEN_HEIGHT);
    DrawOTag(&g_Menu->pGfxEnv->ot[0xF]);
}

void MemberChangeMenuLoadCharacterNameTexture(u_char characterIndex, u_char texIndex) {
    RECT rect;
    u_char* pBuffer;
    u_char uvIndex;

    pBuffer = HeapAlloc(MENU_STRING_IMAGE_BUFFER_SIZE, 0);
    bzero(pBuffer, MENU_STRING_IMAGE_BUFFER_SIZE);
    uvIndex = characterIndex / 2;
    SystemRenderStringEntry(&g_GameState.strings[uvIndex * 2], pBuffer, 0x24, 0);
    SystemRenderStringEntry(&g_GameState.strings[uvIndex * 2 + 1], pBuffer, 0x24, 1);

    // The texcoord tables are 16-bit and hold one entry per character pair
    rect.x = ((u_short*)g_MemberChangeMenuCharTexcoordsU)[texIndex >> 1 << 1] + 0x180;
    rect.y = ((u_short*)g_MemberChangeMenuCharTexcoordsV)[texIndex >> 1 << 1];
    rect.w = 0x28;
    rect.h = FONT_LETTER_HEIGHT;
    LoadImage(&rect, pBuffer);
    DrawSync(0);
    HeapFree(pBuffer);
}

void MemberChangeMenuParseNumberToDigits(unsigned int number) {
    int i;
    unsigned int curValue;

    // 10 ** 8
    curValue = 100000000;

    for (i = 0; i < MENU_MAX_DIGITS; i++) {
        g_Menu->digits[i] = number / curValue;
        number %= curValue;
        curValue /= 10;
    }

    for (i = 1; i < MENU_MAX_DIGITS; i++) {
        if (g_Menu->digits[i]) {
            if (g_Menu->digits[i - 1] == 0) {
                g_Menu->digits[i - 1] = MENU_DIGIT_NONE;
            }
            break;
        }
        g_Menu->digits[i - 1] = MENU_DIGIT_NONE;
    }
}

void MemberChangeMenuFree(void) {
    int i;
    int numCharactersInParty;

    // Set party in the global game state to the ones we have selected
    for (i = 0, numCharactersInParty = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (g_Menu->pManager->currentCharacterIDs[i] != CHARACTER_ID_NONE) {
            g_GameState.partyMembers[numCharactersInParty] = g_Menu->pManager->currentCharacterIDs[i];
            numCharactersInParty++;
        }
    }

    for (; numCharactersInParty < MAX_PARTY_MEMBERS; numCharactersInParty++) {
        g_GameState.partyMembers[numCharactersInParty] = CHARACTER_ID_NONE;
    }

    MemberChangeMenuUpdateAndRender();
    MemberChangeMenuUpdateAndRender();
    g_Menu->shouldDrawMenu = FALSE;

    MemberChangeMenuUpdateAndRender();
    do {
        MemberChangeMenuUpdateAndRender();
    } while (g_Menu->renderContext != 0);

    MemberChangeMenuCardDataManager(MENU_DATA_FREE);
    MemberChangeMenuManagerManager(MENU_DATA_FREE);
    MemberChangeMenuSelectionMenuManager(MENU_DATA_FREE);
    MemberChangeMenuSubMenuPrimsManager(MENU_DATA_FREE);
    MemberChangeMenuDressingRoomManager(MENU_DATA_FREE);
    MemberChangeMenuCursorPrimsManager(MENU_DATA_FREE);

    HeapFree(g_Menu->resources);
    HeapFree(g_Menu->pStringBank);
    HeapFree(g_Menu->titleStrings[0].pVramBuffer);
    if (g_MenuDebugEnabled != 0) {
        SoundStopElementsForSoundFile(g_Menu->pSoundFile);
        SoundRemoveSedsEntry(g_Menu->pSoundFile);
        HeapFree(g_Menu->pSoundFile);
    }
    MemberChangeMenuSetCharacters(MENU_DATA_FREE);
    HeapFree(g_Menu);
}

void MemberChangeMenuBuildBenchedCharacterList(void) {
    int numAvailableCharacters;
    unsigned char characterNotInParty;
    int i, j;

    for (i = 0, numAvailableCharacters = 0; i < MAX_GAME_CHARACTERS; i++) {
        characterNotInParty = TRUE;

        // Is this character available?
        if (g_Menu->availableCharacters[i]) {
            for (j = 0; j < MAX_PARTY_MEMBERS; j++) {
                if (g_Menu->pManager->currentCharacterIDs[j] == i) {
                    characterNotInParty = FALSE;
                    break;
                }
            }

            if (characterNotInParty) {
                g_Menu->characterIds[numAvailableCharacters] = i;
                numAvailableCharacters++;
            }
        }
    }

    for (; numAvailableCharacters < MAX_GAME_CHARACTERS; numAvailableCharacters++) {
        g_Menu->characterIds[numAvailableCharacters] = CHARACTER_ID_NONE;
    }

    for (i = 0; i < MAX_GAME_CHARACTERS; i += 2) {
        numAvailableCharacters = i & 0xFF;
        MemberChangeMenuLoadCharacterNameTexture(numAvailableCharacters, numAvailableCharacters);
    }
}

void MemberChangeMenuBuildCharacterLabelsAndPortrait(MenuCharacter* pCharacter, u_char characterIndex, u_char localIndex, int* pPositionsX, int* pPositionsY, int verticalSpacing) {
    int i;
    u_char uvIndex;
    int height;

    // LV, HP/, MP/ strings
    pCharacter->descriptionStringsLength = 0;
    for (i = 0; i < MENU_STAT_LABEL_GLYPH_COUNT; i++) {
        if (g_MemberChangeMenuStatLabelGlyphIndexes[i] != MENU_RESOURCE_NONE) {
            pCharacter->descriptionStringsLength += MenuResourceBuildScaledPolys(
                g_Menu->resources, g_MemberChangeMenuStatLabelGlyphIndexes[i],
                &pCharacter->polysDescriptionStrings[pCharacter->descriptionStringsLength * 2],
                g_Menu->renderContext,
                pPositionsX[i],
                (verticalSpacing * localIndex) + pPositionsY[i],
                0x1000
            );
        }
    }

    // Small character portraits
    MenuResourceBuildScaledPolys(
        g_Menu->resources, characterIndex + MENU_TEX_CHARACTER_PORTRAITS_SMALL,
        &pCharacter->polysPortraitSmall, g_Menu->renderContext,
        pPositionsX[9],
        (verticalSpacing * localIndex) + pPositionsY[9],
        0x1000
    );

    SetPolyFT4(&pCharacter->polysName[g_Menu->renderContext]);
    setRGB0(&pCharacter->polysName[g_Menu->renderContext], 128, 128, 128);
    SetSemiTrans(&pCharacter->polysName[g_Menu->renderContext], 0);
    pCharacter->polysName[g_Menu->renderContext].tpage = GetTPage(0, 0, 384, 0);
    pCharacter->polysName[g_Menu->renderContext].clut = characterIndex % 2 ? g_SystemPalette2 : g_SystemPalette1;

    height = verticalSpacing * localIndex;
    setXY4(
        &pCharacter->polysName[g_Menu->renderContext],
        pPositionsX[16],        pPositionsY[16] + height,
        pPositionsX[16] + 72,   pPositionsY[16] + height,
        pPositionsX[16],        pPositionsY[16] + height + 13,
        pPositionsX[16] + 72,   pPositionsY[16] + height + 13
    );

    uvIndex = characterIndex / 2;
    setUV4(
        &pCharacter->polysName[g_Menu->renderContext],
        g_MemberChangeMenuCharTexcoordsU[uvIndex] * 4,
        g_MemberChangeMenuCharTexcoordsV[uvIndex],
        (g_MemberChangeMenuCharTexcoordsU[uvIndex] * 4) + 72,
        g_MemberChangeMenuCharTexcoordsV[uvIndex],
        g_MemberChangeMenuCharTexcoordsU[uvIndex] * 4,
        g_MemberChangeMenuCharTexcoordsV[uvIndex] + 13,
        (g_MemberChangeMenuCharTexcoordsU[uvIndex] * 4) + 72,
        g_MemberChangeMenuCharTexcoordsV[uvIndex] + 13
    );
}

void MemberChangeMenuSetCharacterLevelStrings(MenuCharacter* pCharacter, u_char characterIndex, u_char localIndex, int* pPositionsX, int* pPositionsY, int verticalSpacing) {
    int i;
    int j;
    u_char digit;

    MemberChangeMenuParseNumberToDigits(g_GameState.characters[characterIndex].level);
    pCharacter->levelStringLength = 0;
    for (i = 0; i < MENU_LEVEL_DIGIT_COUNT; i++) {
        digit = g_Menu->digits[i + 6];
        if (digit != MENU_DIGIT_NONE) {
            pCharacter->levelStringLength += MenuResourceBuildScaledPolys(
                g_Menu->resources, digit,
                &pCharacter->polysLevelString[pCharacter->levelStringLength * 2], g_Menu->renderContext,
                pPositionsX[10] + i * MENU_DIGIT_SPACING,
                pPositionsY[10] + verticalSpacing * localIndex,
                0x1000
            );
        }
    }

    MemberChangeMenuParseNumberToDigits(g_GameState.characters[characterIndex].unk63);
    pCharacter->unk63DigitsPrimCount = 0;
    for (i = 0, j = 0; i < MENU_LEVEL_DIGIT_COUNT; i++) {
        digit = g_Menu->digits[i + 6];
        if (digit != MENU_DIGIT_NONE) {
            pCharacter->unk63DigitsPrimCount += MenuResourceBuildScaledPolys(
                g_Menu->resources, digit,
                &pCharacter->polysUnk63Digits[pCharacter->unk63DigitsPrimCount * 2], g_Menu->renderContext,
                pPositionsX[11] + j * MENU_DIGIT_SPACING,
                pPositionsY[11] + verticalSpacing * localIndex,
                0x1000
            );
            j++;
        }
    }

    for (i = 0; i < pCharacter->unk63DigitsPrimCount; i++) {
        SetShadeTex(&pCharacter->polysUnk63Digits[i * MENU_RENDER_CONTEXT_COUNT + g_Menu->renderContext], 0);
        setRGB0(&pCharacter->polysUnk63Digits[i * MENU_RENDER_CONTEXT_COUNT + g_Menu->renderContext], 0, 128, 0);
    }
}

void MemberChangeMenuSetCharacterHpAndMpStrings(MenuCharacter* pCharacter, u_char characterIndex, u_char localIndex, int* pPositionsX, int* pPositionsY, int verticalSpacing) {
    int i;
    int j;
    u_char digit;

    MemberChangeMenuParseNumberToDigits(g_GameState.characters[characterIndex].hp);
    pCharacter->hpStringLength = 0;
    for (i = 0; i < MENU_HP_DIGIT_COUNT; i++) {
        digit = g_Menu->digits[i + 6];
        if (digit != MENU_DIGIT_NONE) {
            pCharacter->hpStringLength += MenuResourceBuildScaledPolys(
                g_Menu->resources, digit,
                &pCharacter->polysHpString[pCharacter->hpStringLength * 2],
                g_Menu->renderContext,
                (i * MENU_DIGIT_SPACING) + pPositionsX[12],
                (verticalSpacing * localIndex) + pPositionsY[12],
                0x1000
            );
        }
    }

    MemberChangeMenuParseNumberToDigits(g_GameState.characters[characterIndex].maxHp);
    pCharacter->maxHpStringLength = 0;
    for (i = 0, j = 0; i < MENU_HP_DIGIT_COUNT; i++) {
        digit = g_Menu->digits[i + 6];
        if (digit != MENU_DIGIT_NONE) {
            pCharacter->maxHpStringLength += MenuResourceBuildScaledPolys(
                g_Menu->resources, digit,
                &pCharacter->polysMaxHpString[pCharacter->maxHpStringLength * 2],
                g_Menu->renderContext,
                (j * MENU_DIGIT_SPACING) + pPositionsX[13],
                (verticalSpacing * localIndex) + pPositionsY[13],
                0x1000
            );
            j++;
        }
    }

    MemberChangeMenuParseNumberToDigits(g_GameState.characters[characterIndex].mp);
    pCharacter->mpStringLength = 0;
    for (i = 0; i < MENU_MP_DIGIT_COUNT; i++) {
        digit = g_Menu->digits[i + 7];
        if (digit != MENU_DIGIT_NONE) {
            pCharacter->mpStringLength += MenuResourceBuildScaledPolys(
                g_Menu->resources, digit,
                &pCharacter->polysMpString[pCharacter->mpStringLength * 2],
                g_Menu->renderContext,
                (i * MENU_DIGIT_SPACING) + pPositionsX[14],
                (verticalSpacing * localIndex) + pPositionsY[14],
                0x1000
            );
        }
    }

    MemberChangeMenuParseNumberToDigits(g_GameState.characters[characterIndex].maxMp);
    pCharacter->maxMpStringLength = 0;
    for (i = 0, j = 0; i < MENU_MP_DIGIT_COUNT; i++) {
        digit = g_Menu->digits[i + 7];
        if (digit != MENU_DIGIT_NONE) {
            pCharacter->maxMpStringLength += MenuResourceBuildScaledPolys(
                g_Menu->resources, digit,
                &pCharacter->polysMaxMpString[pCharacter->maxMpStringLength * 2],
                g_Menu->renderContext,
                (j * MENU_DIGIT_SPACING) + pPositionsX[15],
                (verticalSpacing * localIndex) + pPositionsY[15],
                0x1000
            );
            j++;
        }
    }
}

// localIndex here refers to the order / position of the character
// in either the current party or the benched members list
void MemberChangeMenuUpdateCharacter(MenuCharacter* pCharacter, u_char characterIndex, u_char localIndex, int* pPositionsX, int* pPositionsY, int verticalSpacing, u_char isPartyCharacter) {
    MemberChangeMenuBuildCharacterLabelsAndPortrait(pCharacter, characterIndex, localIndex, pPositionsX, pPositionsY, verticalSpacing);
    MemberChangeMenuSetCharacterLevelStrings(pCharacter, characterIndex, localIndex, pPositionsX, pPositionsY, verticalSpacing);
    MemberChangeMenuSetCharacterHpAndMpStrings(pCharacter, characterIndex, localIndex, pPositionsX, pPositionsY, verticalSpacing);
    pCharacter->polys2D0PrimCount = 0;
    pCharacter->shouldRender = 1;
    pCharacter->renderContext = g_Menu->renderContext;
}

void MemberChangeMenuUpdateCharacters(u_char scrollOffset) {
    MenuCharacter* pCharacter;
    s32 characterIndex;
    int i;
    s32* pPositionsX;
    s32* pPositionsY;

    // Active Characters
    pPositionsX = g_MemberChangeMenuCurCharPositionsX;
    pPositionsY = g_MemberChangeMenuCurCharPositionsY;
    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        pCharacter = g_Menu->currentCharacters[i];
        if (g_Menu->pManager->currentCharacterIDs[i] != CHARACTER_ID_NONE) {
            MemberChangeMenuUpdateCharacter(
                pCharacter,
                g_Menu->pManager->currentCharacterIDs[i], i,
                pPositionsX, pPositionsY,
                56,
                1
            );
        } else {
            pCharacter->shouldRender = 0;
        }
    }

    g_Menu->pManager->shouldRenderCharacters = 1;

    // Benched Characters
    pPositionsX = g_MemberChangeMenuBenchedCharPositionsX;
    pPositionsY = g_MemberChangeMenuBenchedCharPositionsY;
    for (i = 0; i < MAX_BENCHED_PARTY_MEMBERS; i++) {
        characterIndex = scrollOffset + i;
        if (characterIndex >= MAX_GAME_CHARACTERS) {
            return;
        }

        pCharacter = g_Menu->benchedCharacters[i];
        if (g_Menu->characterIds[characterIndex] != CHARACTER_ID_NONE) {
            MemberChangeMenuUpdateAndRender();
            MemberChangeMenuUpdateCharacter(
                pCharacter,
                g_Menu->characterIds[characterIndex], i,
                pPositionsX, pPositionsY,
                32,
                0
            );
        } else {
            pCharacter->shouldRender = 0;
        }
    }
}

void MemberChangeMenuSetCursorToCharacter(u_char isBenchedCharWindowActive, int characterIndex, u_char cursorIndex) {
    int offset;

    // If the benched character window is active, we add and offset of 3
    offset = -(isBenchedCharWindowActive != 0) & MAX_PARTY_MEMBERS;

    if (cursorIndex == 0) {
        MenuResourceBuildScaledPolys(
            g_Menu->resources, MENU_TEX_POINTER_CURSOR,
            &g_Menu->pCursors->polysCursor[0], g_Menu->renderContext,
            g_MemberChangeMenuCursorPositionsX[offset + characterIndex],
            g_MemberChangeMenuCursorPositionsY[offset + characterIndex],
            0x800
        );
    } else {
        MenuResourceBuildScaledPolys(
            g_Menu->resources, MENU_TEX_POINTER_CURSOR,
            &g_Menu->pCursors->polysCursor[2], g_Menu->renderContext,
            g_MemberChangeMenuCursorPositionsX[offset + characterIndex],
            g_MemberChangeMenuCursorPositionsY[offset + characterIndex],
            0x800
        );
    }

    g_Menu->pCursors->shouldRender[cursorIndex] = TRUE;
    g_Menu->pCursors->renderContexts[cursorIndex] = g_Menu->renderContext;
    g_Menu->pManager->shouldRenderCursors = TRUE;
}

void MemberChangeMenuInitializePointerCursors(unsigned char mode) {
    int i;

    g_Menu->pCursors = HeapAlloc(sizeof(MenuPointerCursors), 0);
    bzero(g_Menu->pCursors, sizeof(MenuPointerCursors));

    switch (mode) {
        case 0:
            g_Menu->pManager->shouldRenderCursors = TRUE;
            g_Menu->pCursors->shouldUpdatePosition[0] = 1;
            g_Menu->pCursors->shouldUpdatePosition[1] = 1;
            /* fallthrough */
        case 2:
            for (i = 0; i < MENU_MAX_NUM_CURSORS; i++) {
                MenuResourceBuildScaledPolys(
                    g_Menu->resources, MENU_TEX_POINTER_CURSOR,
                    &g_Menu->pCursors->polysCursor[i * 2], g_Menu->renderContext,
                    g_MemberChangeMenuPointerCursorInitX[i], g_MemberChangeMenuPointerCursorInitY[i],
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

void MemberChangeMenuFreePointerCursors(void) {
    g_Menu->pManager->shouldRenderCursors = FALSE;
    MemberChangeMenuUpdateAndRender();
    HeapFree(g_Menu->pCursors);
}


u_char MemberChangeMenuSwapCharacters(u_char isBenchedWindowActive, s32 curCharIndex, s32 curCharOffset, u_char isSelectedCharOnBenchedWindow, s32 selectedCharIndex, s32 selectedCharOffset) {
    u_char canSwapSrc;
    u_char canSwapDst;
    int result;
    u_char srcIndex;
    u_char dstIndex;
    u_char numPartyCharacters;
    u_char tmp;
    s32 i;

    result = FALSE;
    canSwapSrc = TRUE;
    canSwapDst = TRUE;

    if (!isBenchedWindowActive) {
        srcIndex = curCharIndex;
        dstIndex = selectedCharIndex + selectedCharOffset;
    } else {
        srcIndex = selectedCharIndex;
        dstIndex = curCharIndex + curCharOffset;
    }

    if (g_Menu->pManager->currentCharacterIDs[srcIndex] == CHARACTER_ID_NONE) {
        canSwapSrc = FALSE;
    } else if (MemberChangeMenuIsCharacterFlagSet(g_MemberChangeMenuLockedCharacterFlags, g_Menu->pManager->currentCharacterIDs[srcIndex])) {
        canSwapSrc = FALSE;
    }

    if (g_Menu->characterIds[dstIndex] == CHARACTER_ID_NONE) {
        canSwapDst = FALSE;
    } else if (MemberChangeMenuIsCharacterFlagSet(g_MemberChangeMenuLockedCharacterFlags, g_Menu->characterIds[dstIndex])) {
        canSwapDst = FALSE;
    }

    if (canSwapSrc && canSwapDst) {
        tmp = g_Menu->pManager->currentCharacterIDs[srcIndex];
        g_Menu->pManager->currentCharacterIDs[srcIndex] = g_Menu->characterIds[dstIndex];
        g_Menu->characterIds[dstIndex] = tmp;

        for (i = 0, numPartyCharacters = 0; i < MAX_PARTY_MEMBERS; i++) {
            if (g_Menu->pManager->currentCharacterIDs[i] != CHARACTER_ID_NONE) {
                numPartyCharacters++;
            }
        }

        result = TRUE;
        if (numPartyCharacters == 0) {
            tmp = g_Menu->pManager->currentCharacterIDs[srcIndex];
            g_Menu->pManager->currentCharacterIDs[srcIndex] = g_Menu->characterIds[dstIndex];
            g_Menu->characterIds[dstIndex] = tmp;
            result = FALSE;
        }
    }

    return result;
}

void MemberChangeMenuMainLoop(void) {
    int i;
    int curCharIndex;
    int selectedCharIndex;
    int selectedCharOffset;
    int wasBenchedCharWindowActive;
    int curCharOffset;
    int updateCharactersSignal;
    u_char benchedCharWindowActive;
    u_char isRunning;
    u_char isCharSelected;
    u_char isSelectedCharOnBenchedWindow;


    isRunning = TRUE;
    curCharIndex = 0;
    curCharOffset = 0;

    MemberChangeMenuBuildBenchedCharacterList();
    MemberChangeMenuInitializeWindow(2, 0x78, 6, 0xB8, 0xC8, 1, 0, 4, 0);
    MemberChangeMenuInitializePointerCursors(1);

    updateCharactersSignal = 0xFF;
    benchedCharWindowActive = FALSE;
    isCharSelected = FALSE;

    if (g_Menu->windowParameters[2]->isOpen == 0) {
        do {
            MemberChangeMenuUpdateAndRender();
        } while (g_Menu->windowParameters[2]->isOpen == 0);
    }

    while (isRunning) {
        MemberChangeMenuUpdateAndRender();

        if (curCharOffset != updateCharactersSignal) {
            MemberChangeMenuUpdateCharacters(curCharOffset);
            updateCharactersSignal = curCharOffset;
        }

        MemberChangeMenuSetCursorToCharacter(benchedCharWindowActive, curCharIndex, 0);

        switch (g_Menu->input) {
            case MENU_INPUT_BACK:
            MemberChangeMenuPlaySoundEffect(MENU_SOUND_CANCEL);

                // If there's an already selected character,
                // disable the cursor which was placed on that character
                if (isCharSelected) {
                    isCharSelected = FALSE;
                    g_Menu->pCursors->shouldRender[isRunning] = FALSE;
                    break;
                }

                isRunning = FALSE;
                break;

            case MENU_INPUT_CONFIRM:
                // We haven't selected our first character yet, so place
                // a cursor on this character
                if (!isCharSelected) {
                    isCharSelected = TRUE;

                    MemberChangeMenuSetCursorToCharacter(benchedCharWindowActive, curCharIndex, 1);

                    selectedCharIndex = curCharIndex;
                    curCharIndex = 0;

                    wasBenchedCharWindowActive = benchedCharWindowActive;
                    isSelectedCharOnBenchedWindow = benchedCharWindowActive;
                    benchedCharWindowActive = !wasBenchedCharWindowActive;

                    selectedCharOffset = curCharOffset;

                    MemberChangeMenuPlaySoundEffect(MENU_SOUND_CONFIRM);
                    break;
                }

                if (MemberChangeMenuSwapCharacters(
                    benchedCharWindowActive, curCharIndex, curCharOffset,
                    isSelectedCharOnBenchedWindow, selectedCharIndex, selectedCharOffset
                )) {
                    isCharSelected = FALSE;
                    updateCharactersSignal = 0xFF;
                    g_Menu->pCursors->shouldRender[isRunning] = FALSE;
                    MemberChangeMenuPlaySoundEffect(MENU_SOUND_CONFIRM);
                    break;
                }

                MemberChangeMenuPlaySoundEffect(MENU_SOUND_ERROR);
                break;

            case MENU_INPUT_DOWN:
                if (!benchedCharWindowActive) {
                    MemberChangeMenuPlaySoundEffect(MENU_SOUND_CURSOR);
                    curCharIndex++;
                    if (curCharIndex < MAX_PARTY_MEMBERS) {
                        break;
                    }
                    curCharIndex = 0;
                    break;
                }

                curCharIndex++;
                if (curCharIndex < MAX_BENCHED_PARTY_MEMBERS) {
                    MemberChangeMenuPlaySoundEffect(MENU_SOUND_CURSOR);
                    break;
                }
                curCharIndex = MAX_BENCHED_PARTY_MEMBERS - 1;
                MemberChangeMenuPlaySoundEffect(MENU_SOUND_CURSOR);
                break;

            case MENU_INPUT_UP:
                // Are we on the party member window?
                if (!benchedCharWindowActive) {
                    MemberChangeMenuPlaySoundEffect(MENU_SOUND_CURSOR);
                    curCharIndex--;
                    if (curCharIndex >= 0) {
                        break;
                    }
                    curCharIndex = MAX_PARTY_MEMBERS - 1;
                    break;
                }

                // We are on the benched member window
                curCharIndex--;
                if (curCharIndex >= 0) {
                    MemberChangeMenuPlaySoundEffect(MENU_SOUND_CURSOR);
                    break;
                }
                curCharIndex = 0;

                curCharOffset--;
                if (curCharOffset < 0) {
                    curCharOffset = 0;
                    break;
                }
                MemberChangeMenuPlaySoundEffect(MENU_SOUND_CURSOR);
                break;

            case MENU_INPUT_LEFT:
                if (isCharSelected) break;

                // Current party window is to the left, so if we're already
                // there we can't move further left
                if (!benchedCharWindowActive) break;

                MemberChangeMenuPlaySoundEffect(MENU_SOUND_CURSOR);
                benchedCharWindowActive = FALSE;
                curCharIndex = 0;
                break;

            case MENU_INPUT_RIGHT:
                if (isCharSelected) break;

                // Benched character window is to the right, so if we're already
                // there we can't move further right
                if (benchedCharWindowActive) break;

                MemberChangeMenuPlaySoundEffect(MENU_SOUND_CURSOR);
                benchedCharWindowActive = TRUE;
                curCharIndex = 0;
                break;
        }
    }

    MemberChangeMenuFreePointerCursors();
    MemberChangeMenuFreeWindow(2);

    // Update current characters to reflect the ones selected in the menu
    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        g_GameState.partyMembers[i] = g_Menu->pManager->currentCharacterIDs[i];
    }
}

void MemberChangeMenuMain(void) {
    MemberChangeMenuCardDataManager(MENU_DATA_INITIALIZE);
    MemberChangeMenuManagerManager(MENU_DATA_INITIALIZE);
    MemberChangeMenuSelectionMenuManager(MENU_DATA_INITIALIZE);
    MemberChangeMenuSubMenuPrimsManager(MENU_DATA_INITIALIZE);
    MemberChangeMenuDressingRoomManager(MENU_DATA_INITIALIZE);
    MemberChangeMenuCursorPrimsManager(MENU_DATA_INITIALIZE);
    MemberChangeMenuSetCharacters(MENU_DATA_INITIALIZE);
    g_Menu->pSelectionMenu->vramRect.x = MENU_SCREEN_VRAM_X;
    g_Menu->pSelectionMenu->vramRect.y = MENU_SCREEN_VRAM_Y;
    g_Menu->pSelectionMenu->vramRect.w = MENU_SCREEN_WIDTH;
    g_Menu->pSelectionMenu->vramRect.h = MENU_SCREEN_HEIGHT;
    g_Menu->pCursorPrims->shadeWidth = MENU_CURSOR_SHADE_WIDTH;
    MemberChangeMenuInitialize();
    MemberChangeMenuResetRenderContext();
    MemberChangeMenuInitializeMenuStrings();
    MemberChangeMenuInitializeCursorPrims();
    MemberChangeMenuInitializeWindowBorders();
    g_Menu->shouldDrawMenu = TRUE;
    MemberChangeMenuMainLoop();
    MemberChangeMenuFree();
}
