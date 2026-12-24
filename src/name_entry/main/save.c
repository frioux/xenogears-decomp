#include "common.h"
#include "psyq/libgpu.h"
#include "system/menu.h"
#include "menu/main.h"
#include "system/memory.h"
#include "system/string.h"
#include "system/graphics.h"
#include "system/sound.h"
#include "name_entry/name_entry.h"
#include "psyq/memory.h"
#include "system/menu_resource_polys.h"

void NameEntryCreateModalStrings(u_char stringIndex) {
    MenuString* pString;
    int i;
    int xPosition;

    xPosition = 0x48;

    for (i = 0; i < 4; i++) {
        g_Menu->modalStrings[i] = HeapAlloc(sizeof(MenuString), 0);
        bzero(g_Menu->modalStrings[i], sizeof(MenuString));

        if (!(i & 1)) {
            g_Menu->modalStrings[i]->pVramBuffer = HeapAlloc(MENU_MODAL_STRING_IMAGE_BUFFER_SIZE, 0);
            g_Menu->modalStrings[i]->vramDest.x = 320;
            g_Menu->modalStrings[i]->vramDest.y = ((i / 2) * FONT_LETTER_HEIGHT) + 78;
            g_Menu->modalStrings[i]->vramDest.w = 58;
            g_Menu->modalStrings[i]->vramDest.h = FONT_LETTER_HEIGHT;
            continue;
        }

        g_Menu->modalStrings[i]->pVramBuffer = g_Menu->modalStrings[i - 1]->pVramBuffer;
    }

    for (i = 0; i < 3; i++) {
        pString = g_Menu->modalStrings[i];
        pString->width = SystemRenderStringEntry(
            GetStringEntry(g_Menu->pStringBank, stringIndex + i),
            pString->pVramBuffer, 0x36, i % 2
        );
        NameEntrySetStringPrimitives(pString, i, 0, 0);
        NameEntrySetQuadVertices(pString->vertices, xPosition, (i * 16) + 0xA0, pString->width, FONT_LETTER_HEIGHT);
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

    LoadImage(&g_Menu->modalStrings[0]->vramDest, g_Menu->modalStrings[0]->pVramBuffer);
    LoadImage(&g_Menu->modalStrings[2]->vramDest, g_Menu->modalStrings[2]->pVramBuffer);
    DrawSync(0);

    g_Menu->pManager->shouldRenderModalStrings = 1;
    HeapFree(g_Menu->modalStrings[0]->pVramBuffer);
    HeapFree(g_Menu->modalStrings[2]->pVramBuffer);
    NameEntryUpdateAndRender();
    NameEntryUpdateAndRender();
}

void NameEntryFreeModalStrings(void) {
    int i;

    g_Menu->pManager->shouldRenderModalStrings = 0;
    for (i = 0; i < 4; i++) {
        HeapFree(g_Menu->modalStrings[i]);
    }
    NameEntryUpdateAndRender();
}

void NameEntryFree(void) {
    NameEntryUpdateAndRender();
    NameEntryUpdateAndRender();
    g_Menu->shouldDrawMenu = 0;
    NameEntryUpdateAndRender();
    do {
        NameEntryUpdateAndRender();
    } while (g_Menu->renderContext);
    NameEntryCardDataManager(MENU_DATA_FREE);
    NameEntryManagerManager(MENU_DATA_FREE);
    NameEntrySelectionMenuManager(MENU_DATA_FREE);
    NameEntrySubMenuPrimsManager(MENU_DATA_FREE);
    NameEntryDressingRoomManager(MENU_DATA_FREE);
    NameEntryCursorPrimsManager(MENU_DATA_FREE);
    HeapFree(g_Menu->resources);
    HeapFree(g_Menu->pStringBank);
    HeapFree(g_Menu->titleStrings[0].pVramBuffer);
    if (g_MenuDebugEnabled) {
        SoundStopElementsForSoundFile(g_Menu->pSoundFile);
        NameEntryUpdateAndRender();
        SoundRemoveSedsEntry(g_Menu->pSoundFile);
        NameEntryUpdateAndRender();
        HeapFree(g_Menu->pSoundFile);
    }
    NameEntryScreenManager(MENU_DATA_FREE);
    HeapFree(g_Menu);
}

void NameEntryBuildPrims(void) {
    u16 codes[NAME_ENTRY_GROUP_GLYPHS];
    u8 text[16];
    RECT rect;
    void* pVramBuffer;
    int i;
    int j;

    pVramBuffer = HeapAlloc(0x2BE, 0);
    for (i = 0; i < (NAME_ENTRY_LINE_COUNT + 1) * 2; i++) {
        SetPolyFT4(&NAME_ENTRY->text.all[i]);
        setRGB0(&NAME_ENTRY->text.all[i], 0x80, 0x80, 0x80);
        SetSemiTrans(&NAME_ENTRY->text.all[i], 0);
        SetShadeTex(&NAME_ENTRY->text.all[i], 1);
        NAME_ENTRY->text.all[i].clut = g_SystemPalette1;
        NAME_ENTRY->text.all[i].tpage = GetTPage(0, 0, 0x180, 0);
    }

    for (i = 0; i < NAME_ENTRY_LINE_COUNT; i++) {
        for (j = 0; j < NAME_ENTRY_GROUP_GLYPHS; j++) {
            codes[j] = g_NameEntryGlyphGrid[i * NAME_ENTRY_GROUP_COLUMNS + j];
        }
        SystemDecodeGlyphCodesN(codes, text, NAME_ENTRY_GROUP_GLYPHS);
        bzero(pVramBuffer, 0x2BE);
        SystemRenderStringEntry(text, pVramBuffer, 0x18, 0);
        rect.x = (i % 2) * 32 + 0x180;
        rect.y = (i / 2) * FONT_LETTER_HEIGHT;
        rect.w = 0x1C;
        rect.h = FONT_LETTER_HEIGHT;
        LoadImage(&rect, pVramBuffer);
        setUV4(&NAME_ENTRY->text.all[i * 2 + g_Menu->renderContext],
            (i % 2) * 128,        (i / 2) * FONT_LETTER_HEIGHT,
            (i % 2) * 128 + 60,   (i / 2) * FONT_LETTER_HEIGHT,
            (i % 2) * 128,        (i / 2) * FONT_LETTER_HEIGHT + FONT_LETTER_HEIGHT,
            (i % 2) * 128 + 60,   (i / 2) * FONT_LETTER_HEIGHT + FONT_LETTER_HEIGHT);
        setXY4(&NAME_ENTRY->text.all[i * 2 + g_Menu->renderContext],
            (i / NAME_ENTRY_GROUP_ROWS) * 48 + 0x44,  (i % NAME_ENTRY_GROUP_ROWS) * 16 + 0x2E,
            (i / NAME_ENTRY_GROUP_ROWS) * 48 + 0x80,  (i % NAME_ENTRY_GROUP_ROWS) * 16 + 0x2E,
            (i / NAME_ENTRY_GROUP_ROWS) * 48 + 0x44,  (i % NAME_ENTRY_GROUP_ROWS) * 16 + 0x3B,
            (i / NAME_ENTRY_GROUP_ROWS) * 48 + 0x80,  (i % NAME_ENTRY_GROUP_ROWS) * 16 + 0x3B);
        DrawSync(0);
    }
    HeapFree(pVramBuffer);
    NAME_ENTRY->gridRenderContext = g_Menu->renderContext;

    setUV4(&NAME_ENTRY->text.lines[NAME_ENTRY_LINE_COUNT][g_Menu->renderContext],
        0,                          0xEA,
        NAME_ENTRY->maxLength * 8,  0xEA,
        0,                          0xF7,
        NAME_ENTRY->maxLength * 8,  0xF7);
    NameEntrySetQuadVertices(NAME_ENTRY->nameVertices,
        NAME_ENTRY->text.lines[NAME_ENTRY_LINE_COUNT][g_Menu->renderContext].x0 + 0x50,
        NAME_ENTRY->text.lines[NAME_ENTRY_LINE_COUNT][g_Menu->renderContext].y0 + 0xB6,
        NAME_ENTRY->maxLength * 8, FONT_LETTER_HEIGHT);
    NAME_ENTRY->nameRenderContext = g_Menu->renderContext;

    for (i = 0; i < 2; i++) {
        SetLineF3(&NAME_ENTRY->gridCursorTopLines[i]);
        setRGB0(&NAME_ENTRY->gridCursorTopLines[i], 0, 0xFF, 0);
        SetLineF3(&NAME_ENTRY->gridCursorBottomLines[i]);
        setRGB0(&NAME_ENTRY->gridCursorBottomLines[i], 0, 0xFF, 0);
        SetLineF2(&NAME_ENTRY->nameCursorLines[i]);
        setRGB0(&NAME_ENTRY->nameCursorLines[i], 0, 0x80, 0);
    }
}

void NameEntryOpen(void) {
    NameEntryInitializeWindow(3, 0x10, 0x9A, 0xC0, 0x3C, 1, 1, 4, 0);
    NameEntryCreateModalStrings(0x1D);

    MenuResourceBuildScaledPolys(g_Menu->resources, MENU_TEX_PORTRAIT_PARTY_MEMBER_1, NAME_ENTRY->portraitPolys,
        g_Menu->renderContext, 0, 0, 0x1000);
    NameEntrySetQuadVertices(NAME_ENTRY->portraitVertices,
        NAME_ENTRY->portraitPolys[g_Menu->renderContext].x0 + 0x18,
        NAME_ENTRY->portraitPolys[g_Menu->renderContext].y0 + 0x9E,
        NAME_ENTRY->portraitPolys[g_Menu->renderContext].x1 - NAME_ENTRY->portraitPolys[g_Menu->renderContext].x0,
        NAME_ENTRY->portraitPolys[g_Menu->renderContext].y3 - NAME_ENTRY->portraitPolys[g_Menu->renderContext].y0);
    NAME_ENTRY->portraitRenderContext = g_Menu->renderContext;

    MenuResourceBuildScaledPolys(g_Menu->resources, 0xF9, NAME_ENTRY->title0IconPolys,
        g_Menu->renderContext, 0xE8, 0xB6, 0x1000);
    MenuResourceBuildScaledPolys(g_Menu->resources, 0xFC, NAME_ENTRY->title3IconPolys,
        g_Menu->renderContext, 0xE0, 0xC6, 0x1000);
    NAME_ENTRY->finishCellPolyCount = MenuResourceBuildScaledPolys(g_Menu->resources, 0xF0, NAME_ENTRY->finishCellPolys,
        g_Menu->renderContext, 0xF4, 0x6E, 0x1000);
    NAME_ENTRY->iconRenderContext = g_Menu->renderContext;

    setXY4(&g_Menu->titleStrings[0].polys[g_Menu->renderContext],
        0xF8,                                   0xB6,
        g_Menu->titleStrings[0].width + 0xF8,   0xB6,
        0xF8,                                   0xC3,
        g_Menu->titleStrings[0].width + 0xF8,   0xC3);
    setXY4(&g_Menu->titleStrings[3].polys[g_Menu->renderContext],
        0xF0,                                   0xC6,
        g_Menu->titleStrings[3].width + 0xF0,   0xC6,
        0xF0,                                   0xD3,
        g_Menu->titleStrings[3].width + 0xF0,   0xD3);
    g_Menu->titleStrings[3].renderContext = g_Menu->renderContext;

    NameEntryBuildPrims();
    NAME_ENTRY->shouldRenderPortrait = 1;
    g_Menu->pManager->shouldRenderNameEntry = 1;
}

void NameEntryUploadName(u8* pText) {
    RECT rect;
    void* pVramBuffer;

    pVramBuffer = HeapAlloc(MENU_STRING_IMAGE_BUFFER_SIZE, 0);
    bzero(pVramBuffer, MENU_STRING_IMAGE_BUFFER_SIZE);
    SystemRenderStringEntry(pText, pVramBuffer, 0x24, 0);
    rect.x = 0x180;
    rect.y = 0xEA;
    rect.w = 0x28;
    rect.h = FONT_LETTER_HEIGHT;
    LoadImage(&rect, pVramBuffer);
    DrawSync(0);
    HeapFree(pVramBuffer);
}

void NameEntryLoadName(u8* pCodes, u8* pText) {
    int i;

    for (i = 0; i < NAME_ENTRY_NAME_SIZE; i += 2) {
        u8* pName;

        pCodes[i] = NAME_ENTRY_GLYPH_PADDING;
        pCodes[i + 1] = 0;
        pName = (u8*)&g_GameState.strings[g_ShopIndex];
        pText[i] = pName[i];
        pText[i + 1] = ((u8*)&g_GameState.strings[g_ShopIndex])[i + 1];
    }
    pCodes[NAME_ENTRY_CODES_SIZE - 2] = NAME_ENTRY_GLYPH_END;
    pCodes[NAME_ENTRY_CODES_SIZE - 1] = 0;
}

u8 NameEntryGetNameLength(u8* pCodes) {
    int i;

    for (i = 0; i < NAME_ENTRY_CODES_SIZE; i += 2) {
        if (pCodes[i] == NAME_ENTRY_GLYPH_END && pCodes[i + 1] == 0) {
            break;
        }
    }
    return i / 2;
}

// Index in the grid of the cell under the cursor
#define CURSOR_CELL ((row + (column / NAME_ENTRY_GROUP_COLUMNS) * NAME_ENTRY_GROUP_ROWS) * NAME_ENTRY_GROUP_COLUMNS + column % NAME_ENTRY_GROUP_COLUMNS)

void NameEntryRun(void) {
    u8 codes[24];
    u8 text[24];
    int previousColumn;
    int previousRow;
    u8 redrawName;
    u8 running;
    int column;
    int row;
    int i;
    int j;
    int lastGlyph;
    int cell;

    previousColumn = 0xFF;
    previousRow = 0xFF;
    column = NAME_ENTRY_CURSOR_COLUMNS - 1;
    row = NAME_ENTRY_CURSOR_ROWS - 1;
    redrawName = 0;
    NameEntryLoadName(codes, text);
    NameEntryOpen();
    NameEntryUploadName(text);
    NameEntryStartOpenAnimation();
    running = 1;
    while (g_Menu->transitionEffectState != MENU_ANIMATION_DONE) {
        NameEntryUpdateAndRender();
    }

    NameEntryInitializeWindow(2, 0x38, 0x26, 0xD0, 0x60, 1, 0, 4, 0);
    while (!g_Menu->windowParameters[2]->isOpen) {
        NameEntryUpdateAndRender();
    }

    NAME_ENTRY->shouldRenderGrid = 1;
    g_Menu->pManager->shouldRenderTitleStrings[0] = 1;
    g_Menu->pManager->shouldRenderTitleStrings[3] = 1;
    NameEntryInitializePointerCursors(MENU_CURSORS_NONE);
    g_Menu->pManager->shouldRenderCursors = 1;

    while (running) {
        if (column != previousColumn || row != previousRow) {
            MenuResourceBuildScaledPolys(g_Menu->resources, MENU_TEX_POINTER_CURSOR, g_Menu->pCursors->polysCursor,
                g_Menu->renderContext, column * 8 + 0x48, row * 16 + 0x36, 0x800);
            setXY3(&NAME_ENTRY->gridCursorTopLines[g_Menu->renderContext],
                column * 8 + 0x44, row * 16 + 0x2E,
                column * 8 + 0x4C, row * 16 + 0x2E,
                column * 8 + 0x4C, row * 16 + 0x3A);
            setXY3(&NAME_ENTRY->gridCursorBottomLines[g_Menu->renderContext],
                column * 8 + 0x44, row * 16 + 0x2E,
                column * 8 + 0x44, row * 16 + 0x3A,
                column * 8 + 0x4C, row * 16 + 0x3A);
            NAME_ENTRY->gridCursorRenderContext = g_Menu->renderContext;
            g_Menu->pCursors->renderContexts[0] = g_Menu->renderContext;
            g_Menu->pCursors->shouldRender[0] = 1;
            previousColumn = column;
            previousRow = row;
        }
        if (redrawName) {
            NameEntryUploadName(text);
            redrawName = 0;
        }
        NameEntryUpdateAndRender();

        switch (g_Menu->input) {
            case MENU_INPUT_START:
                if (codes[0] != NAME_ENTRY_GLYPH_BLANK) {
                    running = 0;
                }
                break;

            case MENU_INPUT_BACK:
                if (NAME_ENTRY->cursorPosition != 0) {
                    NAME_ENTRY->cursorPosition--;
                }
                codes[NAME_ENTRY->cursorPosition * 2] = NAME_ENTRY_GLYPH_BLANK;
                codes[NAME_ENTRY->cursorPosition * 2 + 1] = 0;
                SystemDecodeGlyphCodesN((u16*)codes, text, NameEntryGetNameLength(codes));
                redrawName = 1;
                break;

            case MENU_INPUT_CONFIRM:
                cell = CURSOR_CELL;
                if (g_NameEntryGlyphGrid[cell] != NAME_ENTRY_GLYPH_END) {
                    if (NAME_ENTRY->cursorPosition < NAME_ENTRY->maxLength) {
                        if (g_NameEntryGlyphGrid[cell] == NAME_ENTRY_GLYPH_GAP || g_NameEntryGlyphGrid[cell] == NAME_ENTRY_GLYPH_BLANK) {
                            g_NameEntryGlyphGrid[cell] = NAME_ENTRY_GLYPH_SPACE;
                        }
                        codes[NAME_ENTRY->cursorPosition * 2] = g_NameEntryGlyphGrid[cell];
                        codes[NAME_ENTRY->cursorPosition * 2 + 1] = 0;
                        SystemDecodeGlyphCodesN((u16*)codes, text, NameEntryGetNameLength(codes));
                        redrawName = 1;
                        NAME_ENTRY->cursorPosition++;
                        NameEntryPlaySoundEffect(MENU_SOUND_CONFIRM);
                    } else {
                        NameEntryPlaySoundEffect(MENU_SOUND_ERROR);
                    }
                } else if (codes[0] != NAME_ENTRY_GLYPH_BLANK) {
                    // The finish cell confirms like START
                    running = 0;
                }
                break;

            case MENU_INPUT_RIGHT:
                column++;
                cell = CURSOR_CELL;
                if (g_NameEntryGlyphGrid[cell] == NAME_ENTRY_GLYPH_ROW_END) {
                    column = 0;
                } else if (g_NameEntryGlyphGrid[cell] == NAME_ENTRY_GLYPH_BLANK || g_NameEntryGlyphGrid[cell] == NAME_ENTRY_GLYPH_GAP) {
                    column++;
                }
                break;

            case MENU_INPUT_LEFT:
                column--;
                if (column < 0) {
                    column = NAME_ENTRY_CURSOR_COLUMNS - 1;
                } else {
                    cell = CURSOR_CELL;
                    if (g_NameEntryGlyphGrid[cell] == NAME_ENTRY_GLYPH_BLANK || g_NameEntryGlyphGrid[cell] == NAME_ENTRY_GLYPH_GAP) {
                        column--;
                    }
                }
                break;

            case MENU_INPUT_DOWN:
                row++;
                if (row >= NAME_ENTRY_CURSOR_ROWS) {
                    row = 0;
                }
                cell = CURSOR_CELL;
                if (g_NameEntryGlyphGrid[cell] == NAME_ENTRY_GLYPH_GAP) {
                    row = 0;
                } else if (g_NameEntryGlyphGrid[cell] == NAME_ENTRY_GLYPH_BLANK) {
                    row++;
                }
                break;

            case MENU_INPUT_UP:
                row--;
                if (row < 0) {
                    row = NAME_ENTRY_CURSOR_ROWS - 1;
                }
                cell = CURSOR_CELL;
                if (g_NameEntryGlyphGrid[cell] == NAME_ENTRY_GLYPH_BLANK || g_NameEntryGlyphGrid[cell] == NAME_ENTRY_GLYPH_GAP) {
                    row--;
                }
                break;

            case MENU_INPUT_NEXT: {
                u8 position = ++NAME_ENTRY->cursorPosition;

                if (NAME_ENTRY->maxLength < position) {
                    NAME_ENTRY->cursorPosition--;
                }
                break;
            }

            case MENU_INPUT_PREV:
                if (NAME_ENTRY->cursorPosition != 0) {
                    NAME_ENTRY->cursorPosition--;
                }
                break;
        }
    }

    for (i = 0, lastGlyph = 0; i < NAME_ENTRY_NAME_COUNT; i++) {
        u8* pName;

        for (j = 0; j < NAME_ENTRY_NAME_SIZE; j++) {
            pName = (u8*)&g_GameState.strings[g_Menu->nameEntryIds[i]];
            pName[j] = 0;
        }
        for (j = 0; j < NAME_ENTRY_NAME_SIZE - 2; j++) {
            pName = (u8*)&g_GameState.strings[g_Menu->nameEntryIds[i]];
            pName[j] = text[j];
            if (text[j] == 0) {
                break;
            }
            if (text[j] != NAME_ENTRY_TEXT_SPACE) {
                lastGlyph = j;
            }
        }
        for (j = lastGlyph + 1; j < NAME_ENTRY_NAME_SIZE; j++) {
            pName = (u8*)&g_GameState.strings[g_Menu->nameEntryIds[i]];
            pName[j] = 0;
        }
    }

    g_Menu->pManager->shouldRenderTitleStrings[0] = 0;
    g_Menu->pManager->shouldRenderTitleStrings[3] = 0;
    NameEntryFreePointerCursors();
    NAME_ENTRY->shouldRenderGrid = 0;
    NameEntryFreeWindow(2);
    NameEntryStartCloseMenuTransition();
    while (g_Menu->translation.vz < 0x600) {
        NameEntryUpdateAndRender();
    }
    g_Menu->pManager->shouldRenderNameEntry = 0;
    NameEntryFreeModalStrings();
    NameEntryFreeWindow(3);
}

#undef CURSOR_CELL

void NameEntryMain(void) {
    NameEntryCardDataManager(MENU_DATA_INITIALIZE);
    NameEntryManagerManager(MENU_DATA_INITIALIZE);
    NameEntrySelectionMenuManager(MENU_DATA_INITIALIZE);
    NameEntrySubMenuPrimsManager(MENU_DATA_INITIALIZE);
    NameEntryDressingRoomManager(MENU_DATA_INITIALIZE);
    NameEntryCursorPrimsManager(MENU_DATA_INITIALIZE);
    NameEntryScreenManager(MENU_DATA_INITIALIZE);
    g_Menu->pSelectionMenu->vramRect.x = MENU_SCREEN_VRAM_X;
    g_Menu->pSelectionMenu->vramRect.y = MENU_SCREEN_VRAM_Y;
    g_Menu->pSelectionMenu->vramRect.w = MENU_SCREEN_WIDTH;
    g_Menu->pSelectionMenu->vramRect.h = MENU_SCREEN_HEIGHT;
    g_Menu->pCursorPrims->shadeWidth = MENU_CURSOR_SHADE_WIDTH;
    NameEntryInitialize();
    NameEntryResetRenderContext();
    NameEntryInitializeMenuStrings();
    NameEntryInitializeCursorPrims();
    NameEntryInitializeWindowBorders();
    g_Menu->shouldDrawMenu = 1;
    g_Menu->soundEffectsEnabled = 1;
    NameEntryRun();
    NameEntryFree();
}
