#include "common.h"

#include "menu/prim_buffer.h"
#include "menu/save_slot.h"
#include "psyq/libcd.h"
#include "psyq/pc.h"
#include "system/archive.h"
#include "system/menu.h"

// The 0x10-byte header of a file sector on the archive CD.
typedef struct {
    /* 0x0 */ u8 unk0[3];
    /* 0x3 */ u8 disc;
    /* 0x4 */ u32 tag;
    /* 0x8 */ u8 unk8[8];
} MenuSectorHeader; // Size: 0x10

// Height of the 8x13 font glyphs a menu row's string texture holds
#define MENU_FONT_LETTER_HEIGHT 13

// Height of the highlight quad drawn behind a menu row
#define MENU_ROW_QUAD_HEIGHT 13

// Screen position every selection-menu and submenu choice prim is built at
#define MENU_CHOICE_PRIM_X 0xA0
#define MENU_CHOICE_PRIM_Y 0x96

// Resource id offset to the selected (filled) variant of a menu row's cursor
#define MENU_SELECTED_RESOURCE_OFFSET 0xD
// Scratch buffer one rendered character name image is built in before LoadImage

// Destination coordinate of one name/slot texture upload, one 4-byte entry per
// menu row; only the low half is read, see MenuLoadSlotCharacterNameTexture.
typedef struct {
    /* 0x0 */ u16 pos;
    /* 0x2 */ u16 unk2;
} MenuTexturePos; // Size: 0x4

// Digits func_801E6CFC draws of each of the two slot stats it formats:
// MenuParseNumberToDigits leaves the value in the tail of g_Menu->digits, any
// leading digit marked MENU_DIGIT_NONE.
#define MENU_SLOT_STAT_DIGIT_COUNT 3
// Where those digits start in g_Menu->digits.
#define MENU_SLOT_STAT_DIGIT_START (MENU_MAX_DIGITS - MENU_SLOT_STAT_DIGIT_COUNT)

// The glyph-upload scratch block at 0x801EA8C0, whose base byte misc11 names: the
// 0x20-byte CLUT a save chunk's icon is copied into at +0x4, and the two RECTs that
// CLUT and the chunk's texture blocks are uploaded from at +0x24 and +0x2C. Declared
// as incomplete arrays so each address stays a real value cc1 must materialise into a
// register instead of folding the stores through lui $at.
extern u8 D_801EA8C4[];
extern RECT D_801EA8E4[];
extern RECT D_801EA8EC[];
extern s32 g_MenuCardSlotTotals[];
extern u8 D_801EA8F5;
extern MenuSectorHeader D_801C5294;
extern char D_801C52A4[];
extern char D_801C52B8[];
extern char D_801C52CC[];
extern char D_801C52E0[];
extern char D_801C52F4[];
extern char D_801C5308[];

extern u_char g_MenuCdStatus;
/* The CD status byte read through a pointer stays a real value this way; as a
   scalar its address is a rematerialisable constant and never a saved register. */
extern u_char g_MenuCdStatusTable[] __asm__("g_MenuCdStatus");
extern int Vsync(int mode);
extern void ArchiveCdDataSync(int mode);
extern u_char ArchiveCdSetMode(u_char mode);
extern u32 ArchiveGetDebugTable(void);
extern void ArchiveStopTransfer(int mode);
extern s32 ArchiveReadFileFromCdSector(s32 sector, void* pDestBuffer, s32 fileSize, s32 arg3, u32 flags);

void MenuClearGlyphTexture(void);
void MenuBuildGlyphTexture(s32 arg0);
void MenuDrawCharacterSlots(s32 arg0);
void MenuSetStringPrimitives(MenuString* pStringList, s32 index, s32 yOffset, s32 flags);
extern void* GetStringEntry(void* pStringData, u32 index);
extern u16 g_SystemPalette1;
extern u16 g_SystemPalette2;
void MenuUploadStringTextures(MenuString* pStringList, u_char* pStringIdList, s32 yOffset, s32 count);
void func_801E61B0(void);
void MenuBuildPlayTimePrims(MenuSaveSlot* pSave);
void MenuDrawSlotSprite(u8 index, MenuSaveSlot* pSave);
void MenuDrawSlotResourceSprites(u8 index, MenuSaveSlot* pSave);
void func_801E6CFC(u8 index, MenuSaveSlot* pSave);
void func_801E6F5C(u8 index, MenuSaveSlot* pSave);
void MenuLoadSlotCharacterNameTexture(s32 index, MenuSaveSlot* pSave, s32 arg2);
void MenuInitializeIconQuads(void);

extern s32 g_MenuSubMenuChoiceIds[];
extern s32 g_MenuSubMenuChoiceTextIds[];
extern MenuTexturePos g_MenuNameTextureX[];
extern MenuTexturePos g_MenuNameTextureY[];
extern s32 SystemRenderStringEntry(u8* pSrc, void* pDst, s32 len, s32 mode);
extern MenuTexturePos g_MenuSlotNameTextureX[];
extern MenuTexturePos g_MenuSlotNameTextureY[];
extern void SystemDecodeGlyphCodesN(u16* pInput, u8* pOutput, int count);
extern s32 func_8002675C(MenuResourceDirectory* pDir, u32 index, POLY_FT4* pPrims, s32 context, s32 x, s32 y, s32 scale);
extern void MenuMovePointerCursor(s32 arg0, s32 arg1);

extern s32 D_801EA02C;
extern s32 D_801EA030;
extern s32 D_801EA034;
extern s32 D_801EA038;
extern s32 D_801EA03C;
extern s32 D_801EA040;
extern s32 D_801EA044;
extern s32 D_801EA048;

// Draws a party slot's two three-digit stats.
void func_801E6CFC(u8 index, MenuSaveSlot* pSave) {
    s32 i = 0;
    s32 n;

    MenuParseNumberToDigits(pSave->hp[index]);
    g_Menu->pPrimBuffer->slots[index].statCount2 = 0;
    for (; i < MENU_SLOT_STAT_DIGIT_COUNT; i++) {
        u8 digit = g_Menu->digits[MENU_SLOT_STAT_DIGIT_START + i];

        if (digit != MENU_DIGIT_NONE) {
            g_Menu->pPrimBuffer->slots[index].statCount2 += func_8002675C(
                g_Menu->resources, digit,
                g_Menu->pPrimBuffer->slots[index].statGlyphs2[g_Menu->pPrimBuffer->slots[index].statCount2],
                g_Menu->renderContext, D_801EA02C + index * 0x50 + i * 8, D_801EA030, 0x1000);
        }
    }
    n = 0;
    i = 0;
    MenuParseNumberToDigits(pSave->maxHp[index]);
    g_Menu->pPrimBuffer->slots[index].statCount3 = 0;
    for (; i < MENU_SLOT_STAT_DIGIT_COUNT; ) {
        u8 digit = g_Menu->digits[MENU_SLOT_STAT_DIGIT_START + i++];

        if (digit != MENU_DIGIT_NONE) {
            g_Menu->pPrimBuffer->slots[index].statCount3 += func_8002675C(
                g_Menu->resources, digit,
                g_Menu->pPrimBuffer->slots[index].statGlyphs3[g_Menu->pPrimBuffer->slots[index].statCount3],
                g_Menu->renderContext, D_801EA034 + index * 0x50 + n * 8, D_801EA038, 0x1000);
            n++;
        }
    }
}

// The same for the slot's two MP_DIGIT_COUNT-digit stats.
void func_801E6F5C(u8 index, MenuSaveSlot* pSave) {
    s32 i = 0;
    s32 n;

    MenuParseNumberToDigits(pSave->mp[index]);
    g_Menu->pPrimBuffer->slots[index].statCount4 = 0;
    for (; i < MENU_MP_DIGIT_COUNT; i++) {
        u8 digit = g_Menu->digits[MENU_MAX_DIGITS - MENU_MP_DIGIT_COUNT + i];

        if (digit != MENU_DIGIT_NONE) {
            g_Menu->pPrimBuffer->slots[index].statCount4 += func_8002675C(
                g_Menu->resources, digit,
                g_Menu->pPrimBuffer->slots[index].statGlyphs4[g_Menu->pPrimBuffer->slots[index].statCount4],
                g_Menu->renderContext, D_801EA03C + index * 0x50 + i * 8, D_801EA040, 0x1000);
        }
    }
    n = 0;
    i = 0;
    MenuParseNumberToDigits(pSave->maxMp[index]);
    g_Menu->pPrimBuffer->slots[index].statCount5 = 0;
    for (; i < MENU_MP_DIGIT_COUNT; ) {
        u8 digit = g_Menu->digits[MENU_MAX_DIGITS - MENU_MP_DIGIT_COUNT + i++];

        if (digit != MENU_DIGIT_NONE) {
            g_Menu->pPrimBuffer->slots[index].statCount5 += func_8002675C(
                g_Menu->resources, digit,
                g_Menu->pPrimBuffer->slots[index].statGlyphs5[g_Menu->pPrimBuffer->slots[index].statCount5],
                g_Menu->renderContext, D_801EA044 + index * 0x50 + n * 8, D_801EA048, 0x1000);
            n++;
        }
    }
}

void MenuLoadSlotCharacterNameTexture(s32 index, MenuSaveSlot* pSave, s32 arg2) {
    RECT rect;
    u8 pairs[0x14];
    u8 text[0x18];
    u8* pKey;
    u8* pValue;
    u8* pTable;
    u8* pRow;
    u8* pBuf;
    s32 i;

    i = 0;
    // From here characterIds[0] is this slot's character.
    pSave = (MenuSaveSlot*)((u8*)pSave + (u_char)index);
    pTable = g_Menu->menuUnk2->chunks[arg2].data;
    pValue = pairs + 1;
    pKey = pairs;
    for (; i < 0x14; i += 2) {
        pRow = pTable + pSave->characterIds[0] * 0x14 + i;
        *pKey = pRow[0x24];
        pRow = pTable + pSave->characterIds[0] * 0x14 + i;
        *pValue = pRow[0x25];
        if (!*pKey && !*pValue) {
            break;
        }
        pValue += 2;
        pKey += 2;
    }
    SystemDecodeGlyphCodesN((u16*)pairs, text, i / 2);
    pBuf = HeapAlloc(MENU_STRING_IMAGE_BUFFER_SIZE, 0);
    bzero(pBuf, MENU_STRING_IMAGE_BUFFER_SIZE);
    SystemRenderStringEntry(text, pBuf, 0x24, 0);
    rect.x = g_MenuSlotNameTextureX[(u_char)index].pos + 0x180;
    rect.y = g_MenuSlotNameTextureY[(u_char)index].pos;
    rect.w = 0x28;
    rect.h = FONT_LETTER_HEIGHT;
    LoadImage(&rect, (u_long*)pBuf);
    DrawSync(0);
    HeapFree(pBuf);
}
// Initializes the 16 icon quads of the shared prim buffer (12x16 each, one prim per
// render context) and their texture page/clut entries; drawn by MenuRenderString's
// MENU_ICON_COUNT-prim call in misc4.
extern u16 g_MenuIconQuadX;
extern u16 g_MenuIconQuadY;
void MenuInitializeIconQuads(void) {
    s32 i;

    for (i = 0; i < MENU_ICON_COUNT; i++) {
        MenuInitializePolyFt4(&g_Menu->pPrimBuffer->iconQuads[i * 2 + g_Menu->renderContext]);
        setXYWH(&g_Menu->pPrimBuffer->iconQuads[i * 2 + g_Menu->renderContext],
                g_MenuIconQuadX + i * 0xC, g_MenuIconQuadY, 0xC, 0x10);
        setUVWH(&g_Menu->pPrimBuffer->iconQuads[i * 2 + g_Menu->renderContext], i * 0x10, 0xF0, 0xC, 0xF);
        g_Menu->pPrimBuffer->iconQuads[i * 2 + g_Menu->renderContext].tpage = GetTPage(0, 0, 0x140, 0x80);
        g_Menu->pPrimBuffer->iconQuads[i * 2 + g_Menu->renderContext].clut = GetClut(0, 0x1C0);
    }
}

void MenuDrawCharacterSlots(s32 arg0) {
    s32 i = 0;
    MenuSaveSlot* pSave;

    pSave = (MenuSaveSlot*)g_Menu->menuUnk2->chunks[arg0].data;
    func_801E61B0();
    for (; i < MAX_PARTY_MEMBERS; i++) {
        if (pSave->characterIds[i] != CHARACTER_ID_NONE) {
            g_Menu->pPrimBuffer->slots[i].enabled = 1;
            MenuDrawSlotSprite(i, pSave);
            MenuDrawSlotResourceSprites(i, pSave);
            func_801E6CFC(i, pSave);
            func_801E6F5C(i, pSave);
            MenuLoadSlotCharacterNameTexture((u_char)i, pSave, arg0);
        } else {
            g_Menu->pPrimBuffer->slots[i].enabled = 0;
        }
        g_Menu->pPrimBuffer->slots[i].renderContext = g_Menu->renderContext;
    }
    MenuBuildPlayTimePrims(pSave);
    MenuInitializeIconQuads();
}

void MenuUpdateCharacterWindow(s32 arg0, u_char arg1) {
    MenuClearGlyphTexture();
    if (arg0 != MENU_SLOT_NONE) {
        if (arg1 != 0) {
            MenuDrawCharacterSlots(arg0);
            MenuBuildGlyphTexture(arg0);
            g_Menu->pPrimBuffer->slotPrimsBuilt = 1;
        } else {
            MenuBuildGlyphTexture(arg0);
            g_Menu->pPrimBuffer->slotPrimsBuilt = 0;
        }
        g_Menu->pManager->characterWindowBuilt = 1;
    }
}

// A save slot's icon has three 0x20-high frames, at this V offset in the slot's
// row of the texture page.
#define SLOT_ICON_V(frame) ((index / 0x10) * 0x10 + 0x80 + (frame) * 0x20)

// The head of one MenuUnk2 record as the icon animation reads it: the V offset
// of each of its six frames.
typedef struct {
    s32 v[0x16];
    s32 unk58;
} MenuSlotIconV;

typedef struct {
    MenuSlotIconV records[0x20];
} MenuSlotIconVTable;

#define SLOT_ICON_RECORD (((MenuSlotIconVTable*)g_Menu->menuUnk2)->records[index])

// Uploads save slot `index`'s icon CLUT and frames, and lays out its animation
// from the frame count in the chunk (0x11, 0x12 or 0x13 for 1, 2 or 3 frames).
void func_801E78C8(s32 index) {
    s32 i;
    s32 rowV;
    u_char shouldClear;

    shouldClear = 1;
    D_801EA8E4[0].x = index * 4 + 0x140 - (index / 0x10) * 0x40;
    D_801EA8E4[0].w = 4;
    D_801EA8E4[0].h = 0x10;
    D_801EA8EC[0].x = index * 0x10;
    D_801EA8EC[0].y = index / 0x10 + 0x1C1;
    D_801EA8EC[0].w = 0x10;
    D_801EA8EC[0].h = 1;
    memmove(D_801EA8C4, &g_Menu->menuUnk2->chunks[index].pad0[0x60], 0x20);
    LoadImage(D_801EA8EC, (u_long*)D_801EA8C4);
    DrawSync(0);
    for (i = 0; i < 3; i++) {
        D_801EA8E4[0].y = i * 0x20 + (rowV = SLOT_ICON_V(0));
        LoadImage(D_801EA8E4, (u_long*)&g_Menu->menuUnk2->chunks[index].pad0[0x80 + i * 0x80]);
        DrawSync(0);
    }
    switch (g_Menu->menuUnk2->chunks[index].pad0[2]) {
        case 0x11:
            SLOT_ICON_RECORD.v[0] = SLOT_ICON_V(0);
            SLOT_ICON_RECORD.v[1] = SLOT_ICON_V(0);
            SLOT_ICON_RECORD.v[2] = SLOT_ICON_V(0);
            SLOT_ICON_RECORD.v[3] = SLOT_ICON_V(0);
            SLOT_ICON_RECORD.v[4] = SLOT_ICON_V(0);
            shouldClear = 0;
            SLOT_ICON_RECORD.v[5] = SLOT_ICON_V(0);
            break;
        case 0x12:
            SLOT_ICON_RECORD.v[0] = SLOT_ICON_V(0);
            SLOT_ICON_RECORD.v[1] = SLOT_ICON_V(1);
            SLOT_ICON_RECORD.v[2] = SLOT_ICON_V(0);
            SLOT_ICON_RECORD.v[3] = SLOT_ICON_V(1);
            SLOT_ICON_RECORD.v[4] = SLOT_ICON_V(0);
            shouldClear = 0;
            SLOT_ICON_RECORD.v[5] = SLOT_ICON_V(1);
            break;
        case 0x13:
            SLOT_ICON_RECORD.v[0] = SLOT_ICON_V(0);
            SLOT_ICON_RECORD.v[1] = SLOT_ICON_V(1);
            SLOT_ICON_RECORD.v[2] = SLOT_ICON_V(2);
            SLOT_ICON_RECORD.v[3] = SLOT_ICON_V(0);
            SLOT_ICON_RECORD.v[4] = SLOT_ICON_V(1);
            shouldClear = 0;
            SLOT_ICON_RECORD.v[5] = SLOT_ICON_V(2);
            break;
    }
    g_MenuCardSlotTotals[index / 0x10] += g_Menu->menuUnk2->chunks[index].pad0[3];
    if (shouldClear) {
        g_Menu->menuUnk2->records[index].unk58 = 0;
    }
}

static inline void MenuSetSystemPalette(void* pPrim, u8 flag) {
    POLY_FT4* pPoly = pPrim;
    pPoly->clut = flag ? g_SystemPalette2 : g_SystemPalette1;
}

void MenuSetStringPrimitives(MenuString* pStringList, s32 index, s32 yOffset, s32 flags) {
    u8 color;
    s32 i;
    POLY_FT4* pPoly;
    // Load-bearing copy: reading `flags` directly costs this function its callee-saved
    // assignment (the loop counter and the attribute word trade registers).
    u32 attr = flags;

    for (i = 0; i < MENU_RENDER_CONTEXT_COUNT; i++) {
        pPoly = &pStringList->polys[i];
        color = 0;

        MenuInitializePolyFt4(pPoly);

        if (!(attr & 0xFF)) {
            pStringList->palette = (index & 1);
            setTPage(pPoly, 0, 0, 0x140, 0);

            #define texCoordV  (((index + yOffset) / 4) * MENU_FONT_LETTER_HEIGHT)
            #define texCoordU  (((index / 2) & 1) << 7)
            setUV4(
                pPoly,
                texCoordU,                      texCoordV,
                texCoordU + pStringList->width, texCoordV,
                texCoordU,                      texCoordV + MENU_FONT_LETTER_HEIGHT,
                texCoordU + pStringList->width, texCoordV + MENU_FONT_LETTER_HEIGHT
            );
            #undef texCoordV
            #undef texCoordU
        } else {
            if (!(attr & 0x80)) {
                color = 0x20;
                SetSemiTrans(pPoly, 1);
                setRGB0(pPoly, color, color, color);
            }

            pStringList->palette = (attr & 0x7F) + 0xFF;
            setTPage(pPoly, 0, 0, 0x180, 0x80);
            pPoly->tpage = color | pPoly->tpage;

            #define texCoordU ((index & 1) * 0x60)
            #define texCoordV (((index / 2) * MENU_FONT_LETTER_HEIGHT) + yOffset)
            setUV4(
                pPoly,
                texCoordU,                      texCoordV,
                texCoordU + pStringList->width, texCoordV,
                texCoordU,                      texCoordV + MENU_FONT_LETTER_HEIGHT,
                texCoordU + pStringList->width, texCoordV + MENU_FONT_LETTER_HEIGHT
            );
            #undef texCoordV
            #undef texCoordU
        }

        MenuSetSystemPalette(pPoly, pStringList->palette);
    }
    pStringList->hasVertices = 0;
}
void MenuUploadStringTextures(MenuString* pStringList, u_char* pStringIdList, s32 yOffset, s32 count) {
    RECT* pRect;
    s32 i;
    s32 index;

    for (i = 0; i < count; i += 2) {
        index = i;
        pStringList[index].width = SystemRenderStringEntry(GetStringEntry(g_Menu->pStringBank, pStringIdList[index]),
            g_Menu->titleStrings[0].pVramBuffer, 0x18, 0);
        pRect = &pStringList[index].vramDest;
        pStringList[index + 1].width = SystemRenderStringEntry(GetStringEntry(g_Menu->pStringBank, pStringIdList[index + 1]),
            g_Menu->titleStrings[0].pVramBuffer, 0x18, 1);
        pStringList[index].vramDest.x = ((index / 2) & 1) * 0x20 + 0x140;
        pStringList[index].vramDest.y = ((index + yOffset) / 4) * FONT_LETTER_HEIGHT;
        pStringList[index].vramDest.w = 0x1C;
        pStringList[index].vramDest.h = FONT_LETTER_HEIGHT;
        pStringList[index + 1].vramDest = pStringList[index].vramDest;
        MenuSetStringPrimitives(&pStringList[index], index, yOffset, 0);
        MenuSetStringPrimitives(&pStringList[index + 1], index + 1, yOffset, 0);
        LoadImage(pRect, g_Menu->titleStrings[0].pVramBuffer);
        DrawSync(0);
    }
}
void MenuLoadStringsFromIds(u_char count, MenuString* pStringList, u_char* pStringIdList, void* pUnused) {
    MenuUploadStringTextures(pStringList, pStringIdList, 4, count);
}

void MenuClearBytes(u_char count, u_char* pBuffer) {
    s32 end;

    if (count != 0) {
        end = count + (s32)pBuffer;
        do {
            *pBuffer++ = 0;
        } while ((s32)pBuffer < end);
    }
}
extern u32 g_MenuCursorXPositions[]; // Cursor x positions
extern s32 g_MenuCursorYPositions[]; // Cursor y positions
extern u32 g_MenuRowQuadMode1Xs[];
extern u32 g_MenuRowQuadMode1Y[];
extern u32 g_MenuRowQuadMode2Xs[];
extern u32 g_MenuRowQuadMode2Ys[];
extern u32 g_MenuRowQuadMode3Ys[];
extern u32 g_MenuRowQuadMode6Xs[];
extern u32 g_MenuRowQuadMode6Ys[];
void MenuSetQuadVertices(SVECTOR* pVertices, u16 x, u16 y, u16 width, u16 height);

void MenuSetRowQuadVertices(s32 count, MenuString* pRows, u8* pStringIds, u32* pXOffsets, u8* pFlags, u_char row,
    u_char col, u_char mode) {
    s32 offset = 0;

    switch (mode) {
    case 0:
        MenuClearBytes(count, pFlags);
        (pRows[row].polys + g_Menu->renderContext)->x0 = g_MenuCursorXPositions[col + row] + (pXOffsets[row] + 0x16);
        (pRows[row].polys + g_Menu->renderContext)->y0 = g_MenuCursorYPositions[col + row] - 0x22;
        (pRows[row].polys + g_Menu->renderContext)->x1 = (u16)(g_MenuCursorXPositions[col + row] + 0x16) + pXOffsets[row] + pRows[row].width;
        (pRows[row].polys + g_Menu->renderContext)->y1 = g_MenuCursorYPositions[col + row] - 0x22;
        (pRows[row].polys + g_Menu->renderContext)->x2 = g_MenuCursorXPositions[col + row] + (pXOffsets[row] + 0x16);
        (pRows[row].polys + g_Menu->renderContext)->y2 = g_MenuCursorYPositions[col + row] - 0x15;
        (pRows[row].polys + g_Menu->renderContext)->x3 = (u16)(g_MenuCursorXPositions[col + row] + 0x16) + pXOffsets[row] + pRows[row].width;
        (pRows[row].polys + g_Menu->renderContext)->y3 = g_MenuCursorYPositions[col + row] - 0x15;
        break;
    case 1:
        MenuSetQuadVertices(pRows[row].vertices, g_MenuRowQuadMode1Xs[row], g_MenuRowQuadMode1Y[0], pRows[row].width, MENU_ROW_QUAD_HEIGHT);
        break;
    case 5:
        offset = 8;
        // fallthrough
    case 2:
        MenuSetQuadVertices(pRows[row].vertices, g_MenuRowQuadMode2Xs[offset + row], g_MenuRowQuadMode2Ys[col], pRows[row].width, MENU_ROW_QUAD_HEIGHT);
        break;
    case 3:
        MenuSetQuadVertices(pRows[row].vertices, 0x18, g_MenuRowQuadMode3Ys[col], pRows[row].width, MENU_ROW_QUAD_HEIGHT);
        break;
    case 4:
        (pRows[row].polys + g_Menu->renderContext)->x0 = 0x4C;
        (pRows[row].polys + g_Menu->renderContext)->y0 = 0x12;
        (pRows[row].polys + g_Menu->renderContext)->x1 = pRows->width + 0x4C;
        (pRows[row].polys + g_Menu->renderContext)->y1 = 0x12;
        (pRows[row].polys + g_Menu->renderContext)->x2 = 0x4C;
        (pRows[row].polys + g_Menu->renderContext)->y2 = 0x1F;
        (pRows[row].polys + g_Menu->renderContext)->x3 = pRows->width + 0x4C;
        (pRows[row].polys + g_Menu->renderContext)->y3 = 0x1F;
        break;
    case 6:
        MenuSetQuadVertices(pRows[row].vertices, g_MenuRowQuadMode6Xs[row], g_MenuRowQuadMode6Ys[row], pRows[row].width, MENU_ROW_QUAD_HEIGHT);
        break;
    }
    pRows[row].renderContext = g_Menu->renderContext;
    pFlags[row] = 1;
}
void MenuRenderFrame(void);

void MenuRevealSelectionMenu(s32 count, s32* pEntries) {
    s32 i;
    s32 j;

    g_Menu->pSelectionMenu->isDisabled = 0;
    g_Menu->pSelectionMenu->isDisabledRendered = 0;
    g_Menu->pManager->shouldRenderSelectionMenu = 1;
    for (i = 1; i <= count; i++) {
        if (i != count) {
            g_Menu->pSelectionMenu->numCursors = 0;
            for (j = 0; j < i; j++) {
                g_Menu->pSelectionMenu->numCursors = func_8002675C(g_Menu->resources, pEntries[j * 2],
                    &g_Menu->pSelectionMenu->polysCursors[g_Menu->pSelectionMenu->numCursors * 2],
                    g_Menu->renderContext, MENU_CHOICE_PRIM_X, MENU_CHOICE_PRIM_Y, 0x1000) + g_Menu->pSelectionMenu->numCursors;
            }
            g_Menu->pSelectionMenu->cursorsRenderCtx = g_Menu->renderContext;
        }
        g_Menu->pSelectionMenu->numTexts = 0;
        if (i != 1) {
            for (j = 0; j < i - 1; j++) {
                g_Menu->pSelectionMenu->numTexts = func_8002675C(g_Menu->resources, pEntries[j * 2 + 1],
                    &g_Menu->pSelectionMenu->polysTexts[g_Menu->pSelectionMenu->numTexts * 2],
                    g_Menu->renderContext, MENU_CHOICE_PRIM_X, MENU_CHOICE_PRIM_Y, 0x1000) + g_Menu->pSelectionMenu->numTexts;
            }
            g_Menu->pSelectionMenu->textsRenderCtx = g_Menu->renderContext;
        }
        for (j = 0; j < 2; j++) {
            MenuRenderFrame();
        }
    }
}

// Parked: 99.79%, 688 bytes = retail's size. Only the address anchor pair: retail loads &g_MenuSubMenuChoiceIds into s4 and derives s5 = s4 + 4; this body loads sym+4 into s5 and derives s4 = s5 - 4. No match: two dependent pointer locals (88%, moves the pair into the prologue), g_MenuSubMenuChoiceTextIds or inline '+ 1' in loop 2 (91-92%, no shared base), [][8] / [][4][2] array types (85-91%).
#ifndef NON_MATCHING
INCLUDE_ASM("asm/menu/nonmatchings/main/misc12", func_801E86C8);
#else
void func_801E86C8(u_char selected) {
    s32 i;
    s32 n;
    s32 allValid;
    s32* pText;

    allValid = 1;
    g_Menu->pSubmenuPrims->polys0PrimCount = 0;
    g_Menu->pSubmenuPrims->polys500PrimCount = 0;
    g_Menu->pManager->shouldRenderSubmenuStrings = 1;
    pText = g_MenuSubMenuChoiceIds + 1;
    for (n = 1; n < 5; n++) {
        g_Menu->pSubmenuPrims->polys0PrimCount = 0;
        g_Menu->subMenuNumChoices = 0;
        for (i = 0; i < n; i++) {
            if (g_MenuSubMenuChoiceIds[(selected + g_Menu->mainMenuChoice) * 8 + i * 2] != 0xFFFF) {
                g_Menu->pSubmenuPrims->polys0PrimCount = func_8002675C(g_Menu->resources,
                    g_MenuSubMenuChoiceIds[(selected + g_Menu->mainMenuChoice) * 8 + i * 2],
                    &g_Menu->pSubmenuPrims->polys0[g_Menu->pSubmenuPrims->polys0PrimCount * 2],
                    g_Menu->renderContext, 0xA0, 0x96, 0x1000) + g_Menu->pSubmenuPrims->polys0PrimCount;
                g_Menu->subMenuNumChoices++;
            } else {
                allValid = 0;
            }
        }
        g_Menu->pSubmenuPrims->polys0RenderCtx = g_Menu->renderContext;
        if (allValid) {
            for (i = 0; i < 2; i++) {
                MenuRenderFrame();
            }
        }
        g_Menu->pSubmenuPrims->polys500PrimCount = 0;
        for (i = 0; i < n; i++) {
            if (g_MenuSubMenuChoiceIds[(selected + g_Menu->mainMenuChoice) * 8 + i * 2] != 0xFFFF) {
                g_Menu->pSubmenuPrims->polys500PrimCount = func_8002675C(g_Menu->resources,
                    pText[(selected + g_Menu->mainMenuChoice) * 8 + i * 2],
                    &g_Menu->pSubmenuPrims->polys500[g_Menu->pSubmenuPrims->polys500PrimCount * 2],
                    g_Menu->renderContext, 0xA0, 0x96, 0x1000) + g_Menu->pSubmenuPrims->polys500PrimCount;
            }
        }
        g_Menu->pSubmenuPrims->polys500RenderCtx = g_Menu->renderContext;
        if (allValid) {
            for (i = 0; i < 2; i++) {
                MenuRenderFrame();
            }
        }
    }
}
#endif

void MenuSetSelectionMenuPrims(u_char count, u_char selected, s32* pEntries) {
    s32 i;
    u32 index;

    g_Menu->pSelectionMenu->numCursors = 0;
    g_Menu->pSelectionMenu->numTexts = 0;
    for (i = 0; i < count; i++) {
        if (i == selected) {
            index = pEntries[i * 2] + MENU_SELECTED_RESOURCE_OFFSET;
        } else {
            index = pEntries[i * 2];
        }
        g_Menu->pSelectionMenu->numCursors = func_8002675C(g_Menu->resources, index,
            &g_Menu->pSelectionMenu->polysCursors[g_Menu->pSelectionMenu->numCursors * 2],
            g_Menu->renderContext, MENU_CHOICE_PRIM_X, MENU_CHOICE_PRIM_Y, 0x1000) + g_Menu->pSelectionMenu->numCursors;
        g_Menu->pSelectionMenu->numTexts = func_8002675C(g_Menu->resources, pEntries[i * 2 + 1],
            &g_Menu->pSelectionMenu->polysTexts[g_Menu->pSelectionMenu->numTexts * 2],
            g_Menu->renderContext, MENU_CHOICE_PRIM_X, MENU_CHOICE_PRIM_Y, 0x1000) + g_Menu->pSelectionMenu->numTexts;
    }
    g_Menu->pSelectionMenu->cursorsRenderCtx = g_Menu->renderContext;
    g_Menu->pSelectionMenu->textsRenderCtx = g_Menu->renderContext;
    MenuMovePointerCursor(selected, 1);
    g_Menu->pManager->shouldRenderPointerCursor = 1;
}
void MenuSetSubMenuChoicePrims(u_char selected) {
    s32 i;
    u32 index;

    g_Menu->pSubmenuPrims->polys0PrimCount = 0;
    g_Menu->pSubmenuPrims->polys500PrimCount = 0;
    for (i = 0; i < g_Menu->subMenuNumChoices; i++) {
        if (i == g_Menu->subMenuChoice) {
            index = g_MenuSubMenuChoiceIds[(selected + g_Menu->mainMenuChoice) * 8 + i * 2] + MENU_SELECTED_RESOURCE_OFFSET;
        } else {
            index = g_MenuSubMenuChoiceIds[(selected + g_Menu->mainMenuChoice) * 8 + i * 2];
        }
        g_Menu->pSubmenuPrims->polys0PrimCount = func_8002675C(g_Menu->resources, index,
            &g_Menu->pSubmenuPrims->polys0[g_Menu->pSubmenuPrims->polys0PrimCount * 2],
            g_Menu->renderContext, MENU_CHOICE_PRIM_X, MENU_CHOICE_PRIM_Y, 0x1000) + g_Menu->pSubmenuPrims->polys0PrimCount;
        g_Menu->pSubmenuPrims->polys500PrimCount = func_8002675C(g_Menu->resources,
            g_MenuSubMenuChoiceTextIds[(selected + g_Menu->mainMenuChoice) * 8 + i * 2],
            &g_Menu->pSubmenuPrims->polys500[g_Menu->pSubmenuPrims->polys500PrimCount * 2],
            g_Menu->renderContext, MENU_CHOICE_PRIM_X, MENU_CHOICE_PRIM_Y, 0x1000) + g_Menu->pSubmenuPrims->polys500PrimCount;
    }
    g_Menu->pSubmenuPrims->polys0RenderCtx = g_Menu->renderContext;
    g_Menu->pSubmenuPrims->polys500RenderCtx = g_Menu->renderContext;
    MenuMovePointerCursor(g_Menu->subMenuChoice + 7, 1);
    g_Menu->pManager->shouldRenderPointerCursor = 1;
}
void MenuLoadCharacterNameTexture(s32 arg0, s32 arg1) {
    RECT rect;
    u8* pBuf;
    s32 nameIndex;

    pBuf = HeapAlloc(MENU_STRING_IMAGE_BUFFER_SIZE, 0);
    bzero(pBuf, MENU_STRING_IMAGE_BUFFER_SIZE);
    if ((u_char)arg0 != CHARACTER_ID_NONE) {
        nameIndex = (u_char)arg0 >> 1;
        SystemRenderStringEntry((u8*)&g_GameState.strings[nameIndex * 2], pBuf, 0x24, 0);
        SystemRenderStringEntry((u8*)&g_GameState.strings[nameIndex * 2 + 1], pBuf, 0x24, 1);
    }
    rect.x = g_MenuNameTextureX[((arg1 * 2) & 0x1FC) / sizeof(MenuTexturePos)].pos + 0x180;
    rect.y = g_MenuNameTextureY[((arg1 * 2) & 0x1FC) / sizeof(MenuTexturePos)].pos;
    rect.w = 0x28;
    rect.h = FONT_LETTER_HEIGHT;
    LoadImage(&rect, (u_long*)pBuf);
    DrawSync(0);
    HeapFree(pBuf);
}

void MenuSetPrimShadingMode(POLY_FT4* pPoly, u_char mode) {
    SetShadeTex(pPoly, 0);
    switch (mode) {
    case 1:
        pPoly->tpage |= 0x20;
        SetSemiTrans(pPoly, 1);
        // fallthrough
    case 3:
        setRGB0(pPoly, 33, 33, 33);
        break;
    case 0:
        SetSemiTrans(pPoly, 0);
        // fallthrough
    case 2:
        setRGB0(pPoly, 128, 128, 128);
        break;
    }
}

void func_801E8F60(u8 arg0, u8 arg1) {
    s32 i;

    if (arg1) {
        arg1 = 3;
    } else {
        arg1 = 2;
    }
    for (i = 0; i < 4; i++) {
        MenuSetPrimShadingMode(
            &g_Menu->windows[arg0]->polysWindowBorderCorners[i * 2 + g_Menu->windows[arg0]->renderContext], arg1);
    }
    for (i = 0; i < 4; i++) {
        MenuSetPrimShadingMode(
            &g_Menu->windows[arg0]->polysWindowBorderTop[i * 2 + g_Menu->windows[arg0]->renderContext], arg1);
    }
    for (i = 0; i < 4; i++) {
        MenuSetPrimShadingMode(
            &g_Menu->windows[arg0]->polysWindowBorderBottom[i * 2 + g_Menu->windows[arg0]->renderContext], arg1);
    }
    for (i = 0; i < 4; i++) {
        MenuSetPrimShadingMode(
            &g_Menu->windows[arg0]->polysWindowBorderLeft[i * 2 + g_Menu->windows[arg0]->renderContext], arg1);
    }
    for (i = 0; i < 4; i++) {
        MenuSetPrimShadingMode(
            &g_Menu->windows[arg0]->polysWindowBorderRight[i * 2 + g_Menu->windows[arg0]->renderContext], arg1);
    }
    for (i = 0; i < 2; i++) {
        MenuSetPrimShadingMode(
            &g_Menu->windows[arg0]->polysScrollBarEnds[i * 2 + g_Menu->windows[arg0]->renderContext], arg1);
    }
    MenuSetPrimShadingMode(&g_Menu->windows[arg0]->polysScrollBarEmpty[g_Menu->windows[arg0]->renderContext], arg1);
}
void MenuSetPolySemiTransGrey(P_TAG* pTag) {
    SetSemiTrans(pTag, 1);
    SetShadeTex(pTag, 0);
    setRGB0(pTag, 128, 128, 128);
}
void MenuSetFt4QuadVertices(POLY_FT4* pPoly, short x, short y, u_char u, u_char v, s32 width, s32 height) {
    pPoly->x0 = x;
    pPoly->y0 = y;
    pPoly->y1 = y;
    pPoly->x2 = x;
    pPoly->u0 = u;
    pPoly->u2 = u;
    pPoly->x1 = x + width;
    pPoly->y2 = y + height;
    pPoly->x3 = x + width;
    pPoly->y3 = y + height;
    pPoly->v0 = v;
    pPoly->u1 = u + width;
    pPoly->v1 = v;
    pPoly->v2 = v + height;
    pPoly->u3 = u + width;
    pPoly->v3 = v + height;
}
void MenuInitializePolyFt4(POLY_FT4* pPoly) {
    SetPolyFT4(pPoly);
    SetSemiTrans(pPoly, 0);
    SetShadeTex(pPoly, 0);
    setRGB0(pPoly, 128, 128, 128);
}
void MenuPauseCdDrive(void) {
    if (ArchiveGetDebugTable() == 0) {
        ArchiveStopTransfer(0);
        ArchiveCdDataSync(0);
        ArchiveCdSetMode(0);
        ArchiveCdDataSync(0);
        Vsync(3);
        for (;;) {
            Vsync(3);
            if (CdControlB(CdlStop, 0, &g_MenuCdStatus) != 0) {
                break;
            }
        }
    }
}
void MenuReadPcFile(char* pName, char* pBuffer, int len) {
    int fd;

    fd = PCopen(pName, 0, 0);
    PCread(fd, pBuffer, len);
    PCclose(fd);
}

s32 func_801E93A0(s32 disc) {
    MenuSectorHeader header;
    CdlLOC pos;
    u_char* pStat;
    u_char* pPoll;
    s32 result;
    s32 ret;

    header = D_801C5294;
    ArchiveCdDataSync(0);
    if (ArchiveGetDebugTable() != 0) {
        result = 0;
        if (disc == 1) {
            MenuReadPcFile(D_801C52A4, (char*)g_ArchiveTable, 0x8000);
            MenuReadPcFile(D_801C52B8, (char*)g_ArchiveHeader, 0x7A);
            MenuReadPcFile(D_801C52CC, (char*)g_ArchiveDebugTable, 0x40000);
        } else {
            MenuReadPcFile(D_801C52E0, (char*)g_ArchiveTable, 0x8000);
            MenuReadPcFile(D_801C52F4, (char*)g_ArchiveHeader, 0x7A);
            MenuReadPcFile(D_801C5308, (char*)g_ArchiveDebugTable, 0x40000);
        }
        return result;
    }
    CdIntToPos(0, &pos);
    pStat = g_MenuCdStatusTable;
    pPoll = pStat;
    do {
        Vsync(3);
        CdControlB(1, 0, pPoll);
    } while ((*pPoll & 0x10) == 0);
    do {
        Vsync(3);
        CdControlB(1, 0, pPoll);
    } while ((*pPoll & 0x10) != 0);
    do {
        Vsync(3);
        ret = CdControlB(1, 0, pPoll);
    } while (((*pPoll & 2) == 0) || (ret == 0));
    for (;;) {
        Vsync(3);
        if (CdControlB(0x13, 0, &g_MenuCdStatus) == 0) {
            continue;
        }
        do {
            Vsync(3);
        } while (CdControlB(2, (u_char*)&pos, &g_MenuCdStatus) == 0);
        pStat = g_MenuCdStatusTable;
        ret = CdControlB(0x15, 0, pStat);
        if ((*pStat & 1) && (D_801EA8F5 & 0x40) && (ret == 0)) {
            return 2;
        }
        if (ret != 0) {
            break;
        }
    }
    ArchiveCdSetMode(0xA0);
    ArchiveCdDataSync(0);
    Vsync(3);
    Vsync(3);
    ArchiveReadFileFromCdSector(0x17, &header, 0x10, 0, 0);
    ArchiveCdDataSync(0);
    if (header.tag == 0x4E45585F) {
        if (((u8*)&header)[3] == disc + 0x30) {
            ArchiveReadFileFromCdSector(0x18, (void*)g_ArchiveTable, 0x8000, 0, 0);
            result = 0;
            ArchiveCdDataSync(0);
            ArchiveReadFileFromCdSector(0x28, (void*)g_ArchiveHeader, 0x7A, 0, 0);
            ArchiveCdDataSync(0);
        } else {
            result = 3;
        }
    } else {
        result = 2;
    }
    return result;
}
