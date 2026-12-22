#include "common.h"
#include "system/memory.h"
#include "psyq/libgpu.h"
#include "system/controller.h"
#include "battling/option.h"

// the battle tile grid is 128 rows by 128 columns of 4-byte cells
#define BATTLE_GRID_CELL_COUNT 16384

extern u16 g_BattleTextList0Row;
extern u16 g_BattleTextList2Row;
extern u8 g_BattleScreenRestoreCount;
extern u8 g_BattleScreenRestorePending;
extern u16 g_BattleTextList7Row;
extern u8 g_BattleTextWindowVisible;
extern u_long *g_BattleScreenImageBuffer;
extern u8 g_BattleDrawBufferIndex;
extern s32 g_BattleTextPrimCount;
extern s32 g_BattleCursorIndex0;
extern s32 g_BattleCursorIndex1;
extern u8 g_BattleTextSpriteEntry0;
extern u8 g_BattleTextSpriteEntry1;
extern u16 g_BattleScreenHeight;
extern void *g_BattleMessageStringTable;
extern u8 g_BattleTextPadIndex;
extern s32 g_BattleMode;
extern s32 g_BattleSpriteArchiveBuffer;
extern s32 g_BattleStateAdvanceRequested;
extern s32 g_BattleSpriteArchiveFreed;
extern s32 g_BattleSlotConfirmFlags;
extern s32 g_BattleEntryCount;
extern s32 g_BattleSlotConfirmLatched;
extern u16 g_BattleOptionTextList0NextListIndex;
extern u16 g_BattleOptionTextList1NextListIndex;

extern void BattleClearTextSpriteEntries(void);
extern void BattleInitTutorialMessage(void);
extern void BattleLoadSlotEntry(s32 slot, s32 entryId);
extern void SoundStopAllElements(void);
extern void BattleBlurImage(u16 *pPixels, u16 *pEnd);
extern void BattlePlaySoundEffectById(s32 arg);
extern void BattleSetScreenMode(s32 mode);
extern void BattleResetTextListState(void);
extern void BattleSetTextCursor(s16 a, s16 b);
extern void BattleSetRowTextColor(void *p, s32 arg);
extern void BattleDrawTextLeft(u8 *p);
extern void BattleDrawTextRightOffset(u8 *p, s32 dy);
extern void ControllerMergeStates(void);
typedef struct {
    /* 0x0  */ u8 flags;
    /* 0x1  */ u8 messageId;
    /* 0x2  */ u8 pad2[2];
    /* 0x4  */ u8 *pData;
    /* 0x8  */ void (*pCallback)(void *p);
    /* 0xC  */ void *pCallbackArg;
    /* 0x10 */ u8 pad10[2];
    /* 0x12 */ s16 xOffset;
} BattleTextEntry; // Size: 0x14

typedef struct {
    /* 0x0 */ u8 tagAddr[3];
    /* 0x3 */ u8 len;
    /* 0x4 */ u32 colorCode;
    /* 0x8 */ u16 x;
    /* 0xA */ u16 y;
    /* 0xC */ u16 w;
    /* 0xE */ u16 h;
} BattleTextFrame; // Size: 0x10

typedef struct {
    /* 0x00 */ u8 extraWidth;
    /* 0x01 */ u8 pad1[3];
    /* 0x04 */ BattleTextEntry *pEntries;
    /* 0x08 */ s16 count;
    /* 0x0A */ s16 nextListIndex;
    /* 0x0C */ void (*pCallback)(void *p);
    /* 0x10 */ u8 pad10[2];
    /* 0x12 */ s16 row;
    /* 0x14 */ u16 y;
    /* 0x16 */ u16 x;
    /* 0x18 */ u8 pad18[4];
    /* 0x1C */ BattleTextFrame frames[2]; /* current, saved */
} BattleTextList; // Size: 0x3C

extern BattleTextList g_BattleTextLists[8];
extern BattleTextList g_BattleDefaultTextList[];
extern BattleTextList g_BattleOptionTextList[];
extern BattleTextList *g_BattleCurrentTextList;
extern BattleTextList *g_BattlePrevTextList;
extern s32 g_BattleCurrentTextPadIndex;
extern s32 g_BattleTextEntryCursor;
extern s32 g_BattleButtonState;
extern s32 g_BattleButtonStatePressRepeat;
extern s32 g_BattleButtonStateNewlyPressed;
extern u8 g_BattleStickPushSoundPlayed;
extern int ControllerGetType(int controllerIndex);

// Per-draw-buffer slot record, 0xF8 bytes: the screen area the slot's text
// window covers at +0, and the tile primitive BattleSetScreenTileGrey fills at
// +0xE8.
typedef struct {
    /* 0x00 */ RECT rect;
    /* 0x08 */ u8 unk8[0xE0];
    /* 0xE8 */ TILE tile;
} Misc8SlotEntry; // Size: 0xF8

extern Misc8SlotEntry g_BattleDrawBuffers[];

extern void BattleDrawTextSprites(u8 *p);
extern void BattleLayoutTextWindowList(BattleTextList *pList);
extern void BattleDrawTextList(BattleTextList *p);
extern s32 BattleUpdateTextPadInput(BattleTextList *pList, s32 padIndex);
extern void BattleUpdateOptionTextInput(void);
extern void BattleDrawVibrationOptions(void);
extern s32 BattleGetTextWidth(u32 pText);
extern void BattleSetTextColor(s32 color);
extern void BattleInitCenteredTextSprites(void);
extern void *GetStringEntry(void *pStringData, u32 entry);
extern s32 SystemRenderStringEntry(void *pCur, void *pCharBuffer, s32 mode, s32 flag);
extern s32 BattleLoadArchiveEntry(s32 entry);
extern void ArchiveCdDataSync(s32 mode);

void BattleRequestStateAdvance(void) {
    g_BattleStateAdvanceRequested = 1;
    BattleClearTextSpriteEntries();
}

void BattleStartTutorial(void) {
    g_BattleStateAdvanceRequested = 1;
    BattleInitTutorialMessage();
    BattleLoadSlotEntry(0, 0);
    BattleLoadSlotEntry(1, 1);
}

void BattleSetCurrentTextList(s32 listIndex) {
    if (listIndex == 0xFF) {
        g_BattleCurrentTextList = g_BattlePrevTextList;
    } else {
        g_BattlePrevTextList = g_BattleCurrentTextList;
        g_BattleCurrentTextList = &g_BattleTextLists[listIndex];
    }
}

s32 BattleIsDefaultTextList(void) {
    return g_BattleCurrentTextList == g_BattleDefaultTextList;
}

void BattleInitTextWindow(void) {
    SoundStopAllElements();
    g_BattleCurrentTextList = 0;
    BattleSetCurrentTextList(3);
    g_BattleTextLists[3].row = 0;
    g_BattleTextLists[4].row = 0;
    g_BattleMode = 0;
    g_BattleTextWindowVisible = 0;
    BattleClearTextSpriteEntries();
    g_BattleStateAdvanceRequested = 0;
    BattleFreeScreenBuffer(0);
    g_BattleSpriteArchiveFreed = 0;
    g_BattleSpriteArchiveBuffer = BattleLoadArchiveEntry(6);
}

void BattleFreeSpriteArchive(void) {
    if (g_BattleSpriteArchiveFreed == 0) {
        ArchiveCdDataSync(0);
        HeapFree(g_BattleSpriteArchiveBuffer);
        g_BattleSpriteArchiveFreed = 1;
    }
}

void BattleFreeScreenBuffer(s32 forgetOnly) {
    if (forgetOnly != 0) {
        g_BattleScreenImageBuffer = 0;
    }
    if (g_BattleScreenImageBuffer != 0) {
        HeapFree(g_BattleScreenImageBuffer);
        g_BattleScreenImageBuffer = 0;
    }
}

void BattleRestoreScreenImage(void) {
    RECT rect;
    u16 *pPixels;

    if (g_BattleScreenImageBuffer != 0) {
        DrawSync(0);
        rect.x = 0x140;
        rect.y = 0x100;
        rect.w = 0x140;
        rect.h = 0xDA;
        // The filter reads one 320-pixel row below each pixel, so it stops at
        // the last of the 218 rows.
        pPixels = (u16 *)g_BattleScreenImageBuffer;
        BattleBlurImage(pPixels, pPixels + 217 * 320);
        LoadImage(&rect, g_BattleScreenImageBuffer);
    }
}

void BattleSaveScreenImage(void) {
    RECT rect;

    if (g_BattleScreenImageBuffer == 0) {
        HeapToggleErrorHandler(1);
        g_BattleScreenImageBuffer = HeapAlloc(0x22100, 0);
        HeapToggleErrorHandler(0);
    }
    DrawSync(0);
    rect = g_BattleDrawBuffers[((g_BattleDrawBufferIndex + 1) & 1)].rect;
    MoveImage(&rect, 0x140, 0x100);
    if (g_BattleScreenImageBuffer != 0) {
        StoreImage(&rect, g_BattleScreenImageBuffer);
    }
    DrawSync(0);
}

// Clears the screen mode, shows the text window and keeps the screen image to restore.
#define OPEN_TEXT_WINDOW() \
    do { \
        BattleSetScreenMode(0); \
        g_BattleTextWindowVisible = 1; \
        g_BattleScreenRestoreCount = 0; \
        g_BattleScreenRestorePending = 1; \
        BattleSaveScreenImage(); \
    } while (0)

void BattleStartTextScreen(s32 screenKind) {
    SoundStopAllElements();
    BattlePlaySoundEffectById(0x1F);
    if (screenKind == 1) {
        g_BattleCurrentTextList = 0;
        BattleSetCurrentTextList(0);
        g_BattleTextList0Row = 0;
        g_BattleTextList2Row = 1;
        OPEN_TEXT_WINDOW();
    } else if (screenKind == 2) {
        g_BattleCurrentTextList = 0;
        BattleSetCurrentTextList(7);
        g_BattleTextList7Row = 1;
        OPEN_TEXT_WINDOW();
    }
    else {
        BattleResetTextListState();
    }
}


void BattleResetTextPrimQueue(void) {
    g_BattleTextPrimCount = 0;
}

extern u8 *g_BattleTextPrimBuffers[];
extern s32 g_BattleScreenCopyRequest;
extern DR_MOVE g_BattleScreenMovePrims[];
extern DR_TPAGE g_BattleTextWindowTpagePrims[];

void BattleDrawTextPrims(u8 *pOt) {
    s32 i;
    u8 *pPrim;
    RECT rect;

    pPrim = g_BattleTextPrimBuffers[g_BattleDrawBufferIndex];
    for (i = 0; i < g_BattleTextPrimCount; i++, pPrim += 0x28) {
        AddPrim(pOt, pPrim);
    }
    g_BattleTextPrimCount = 0;
    BattleDrawTextSprites(pOt);
    if (((g_BattleCurrentTextList != 0) && (g_BattleTextWindowVisible != 0)) || (g_BattleScreenCopyRequest != 0)) {
        if (g_BattleCurrentTextList != 0) {
            AddPrim(pOt, &g_BattleCurrentTextList->frames[g_BattleDrawBufferIndex]);
            SetDrawTPage(&g_BattleTextWindowTpagePrims[g_BattleDrawBufferIndex], 0, 0, GetTPage(0, 2, 0, 0));
            AddPrim(pOt, &g_BattleTextWindowTpagePrims[g_BattleDrawBufferIndex]);
        }
        rect.x = 0x140;
        rect.y = 0x100;
        rect.w = 0x140;
        rect.h = 0xDA;
        SetDrawMove(&g_BattleScreenMovePrims[g_BattleDrawBufferIndex], &rect,
                    g_BattleDrawBuffers[g_BattleDrawBufferIndex].rect.x,
                    g_BattleDrawBuffers[g_BattleDrawBufferIndex].rect.y);
        AddPrim(pOt, &g_BattleScreenMovePrims[g_BattleDrawBufferIndex]);
    }
    g_BattleScreenCopyRequest = 0;
}

extern u16 g_SystemPalette1;
extern u16 g_SystemPalette2;

typedef struct {
    /* 0x00 */ u_long *pData;
    /* 0x04 */ SPRT sprt[2];
    /* 0x2C */ u16 width;
    /* 0x2E */ u16 x;
} Misc8Text; // Size: 0x30

extern Misc8Text g_BattleCenteredTextSprites[2];
extern DR_TPAGE g_BattleTextSpriteTpagePrims[];

void BattleInitCenteredTextSprites(void) {
    u_long *pData;
    Misc8Text *pText;

    pData = HeapAlloc(0x6B4, 0);
    pText = g_BattleCenteredTextSprites;
    pText[1].pData = pData;
    pText[0].pData = pData;
    // the sprite geometry is written packed: x0,y0 as one word and u0,v0 as one
    // halfword, the way setXY0/setUV0 do it
    *(u32 *)&pText[0].sprt[0].x0 = 0xB40000;
    *(u16 *)&pText[0].sprt[0].u0 = 0x3000;
    SetSprt(&pText[0].sprt[0]);
    SetShadeTex(&pText[0].sprt[0], 1);
    pText[0].sprt[0].h = 0xD;
    pText[0].sprt[0].clut = g_SystemPalette1;
    pText[0].sprt[1] = pText[0].sprt[0];
    *(u32 *)&pText[1].sprt[0].x0 = 0xC30000;
    *(u16 *)&pText[1].sprt[0].u0 = 0x3000;
    SetSprt(&pText[1].sprt[0]);
    SetShadeTex(&pText[1].sprt[0], 1);
    pText[1].sprt[0].h = 0xD;
    pText[1].sprt[0].clut = g_SystemPalette2;
    pText[1].sprt[1] = pText[1].sprt[0];
    SetDrawTPage(&g_BattleTextSpriteTpagePrims[0], 0, 0, GetTPage(0, 0, 0x140, 0x30));
    g_BattleTextSpriteTpagePrims[1] = g_BattleTextSpriteTpagePrims[0];
}


void BattleRenderCenteredText(Misc8Text *pText, s32 entry, s32 slot) {
    s32 width;

    width = SystemRenderStringEntry(GetStringEntry(g_BattleMessageStringTable, entry), pText->pData, 0x3F, slot);
    pText->width = width;
    pText->x = (0x140 - width) / 2;
}

void BattleSetTextSpriteEntry(s32 entry, s32 slot) {
    RECT rect;

    if (slot == 0) {
        if (entry == g_BattleTextSpriteEntry0) {
            return;
        }
        g_BattleTextSpriteEntry0 = entry;
        BattleRenderCenteredText(&g_BattleCenteredTextSprites[0], entry, 0);
    } else {
        if (entry == g_BattleTextSpriteEntry1) {
            return;
        }
        g_BattleTextSpriteEntry1 = entry;
        BattleRenderCenteredText(&g_BattleCenteredTextSprites[1], entry, 1);
    }
    rect.x = 0x140;
    rect.y = 0x30;
    rect.w = 0x42;
    rect.h = 0xD;
    LoadImage(&rect, g_BattleCenteredTextSprites[0].pData);
}

void BattleDrawTextSprites(u8 *pOt) {
    Misc8Text *pText;

    // A text object holds one sprite per draw buffer; the indexed sprite is
    // moved to the object's centred x and given its rendered width.
    if (g_BattleTextSpriteEntry0 != 0) {
        pText = &g_BattleCenteredTextSprites[0];
        pText->sprt[g_BattleDrawBufferIndex].w = pText->width;
        pText->sprt[g_BattleDrawBufferIndex].x0 = pText->x;
        AddPrim(pOt, &pText->sprt[g_BattleDrawBufferIndex]);
    }
    if (g_BattleTextSpriteEntry1 != 0) {
        pText = &g_BattleCenteredTextSprites[1];
        pText->sprt[g_BattleDrawBufferIndex].w = pText->width;
        pText->sprt[g_BattleDrawBufferIndex].x0 = pText->x;
        AddPrim(pOt, &pText->sprt[g_BattleDrawBufferIndex]);
    }
    if (g_BattleTextSpriteEntry0 | g_BattleTextSpriteEntry1) {
        AddPrim(pOt, &g_BattleTextSpriteTpagePrims[g_BattleDrawBufferIndex]);
    }
}

void BattleLayoutTextWindowList(BattleTextList *pList) {
    s32 i;
    s16 halfWidth;
    s32 maxHalfWidth;
    BattleTextEntry *pEntry;
    BattleTextFrame *pFrame;

    maxHalfWidth = 0;
    for (i = 0; i < pList->count; i++) {
        pEntry = &pList->pEntries[i];
        halfWidth = BattleGetTextWidth(pEntry->pData) / 2;
        pEntry->xOffset = halfWidth;
        maxHalfWidth = maxHalfWidth < halfWidth ? halfWidth : maxHalfWidth;
    }
    i = 0;
    pList->frames[0].len = 3;
    pList->frames[0].w = maxHalfWidth * 2 + 0x14;
    pList->frames[0].x = 0x96 - maxHalfWidth;
    pList->row = 0;
    pList->frames[0].colorCode = 0x60102020;
    pList->y = 0x6D - pList->count * 10;
    ((u8 *)&pList->frames[0].colorCode)[3] |= 2;
    pList->frames[0].h = pList->count * 20 + 0x14;
    pList->frames[0].y = pList->y - 0xA;
    pFrame = &pList->frames[0];
    for (; i < pList->count; i++) {
        pEntry = &pList->pEntries[i];
        if (pEntry->flags & 2) {
            pEntry->xOffset = maxHalfWidth;
        }
    }
    if (pList->extraWidth != 0) {
        pFrame->w += pList->extraWidth;
        pFrame->x -= pList->extraWidth / 2;
        pList->x = 0xA0 - pList->extraWidth / 2;
        pList->x -= maxHalfWidth;
    }
    pList->frames[1] = pList->frames[0];
    BattleSetTextColor(0);
}

void BattleInitTextLists(void) {
    u32 i;
    BattleTextList *pList;

    for (i = 0, pList = g_BattleTextLists; i < 8; i++, pList++) {
        BattleLayoutTextWindowList(pList);
    }
    g_BattleCurrentTextList = 0;
    g_BattleCursorIndex0 = 0;
    g_BattleCursorIndex1 = 1;
    BattleInitCenteredTextSprites();
}

void BattleDrawTextList(BattleTextList *pList) {
    s32 i;

    if (pList == 0) {
        return;
    }
    g_BattleCurrentTextList = pList;
    if (pList == g_BattleOptionTextList) {
        return;
    }
    if (pList->extraWidth != 0) {
        BattleSetTextCursor(pList->x, pList->y);
    } else {
        BattleSetTextCursor(0xA0, pList->y);
    }
    for (i = 0; i < pList->count; i++) {
        BattleSetRowTextColor(pList, i);
        if (pList->extraWidth != 0) {
            BattleDrawTextLeft(pList->pEntries[i].pData);
        } else {
            BattleDrawTextRightOffset(pList->pEntries[i].pData, pList->pEntries[i].xOffset);
        }
    }
    if (pList->pCallback != 0) {
        pList->pCallback(pList);
    }
}

/* s32 (never used) is load-bearing: a void return lets reorg steal the branch
   target's first instruction into the final `beqz` slot, retail has a nop. */
s32 BattleUpdateTextPadInput(BattleTextList *pList, s32 padIndex) {
    BattleTextEntry *pEntry = &pList->pEntries[pList->row];
    BattleTextList *pCurrentList;
    void (*pCallback)(void *);
    s32 soundId;
    s32 padType;
    s32 stickY;
    s32 stickX;

    if (padIndex == 0 || pList == &g_BattleTextLists[7]) {
        BattleSetTextSpriteEntry(g_BattleTextEntryCursor, 0);
        g_BattleTextEntryCursor = pList->pEntries[pList->row].messageId;
    }
    g_BattleCurrentTextPadIndex = padIndex;
    padType = 0;
    if (padIndex == 1) {
        g_BattleButtonState = g_C2ButtonState;
        g_BattleButtonStatePressRepeat = g_C2ButtonStatePressRepeat;
        g_BattleButtonStateNewlyPressed = g_C2ButtonStateNewlyPressed;
        padType = ControllerGetType(1);
        stickY = g_C2LeftStickYAxis - 0x80;
        stickX = g_C2LeftStickXAxis - 0x80;
    } else if (padIndex == 0) {
        g_BattleButtonState = g_C1ButtonState;
        g_BattleButtonStatePressRepeat = g_C1ButtonStatePressRepeat;
        g_BattleButtonStateNewlyPressed = g_C1ButtonStateNewlyPressed;
        padType = ControllerGetType(0);
        stickY = g_C1LeftStickYAxis - 0x80;
        stickX = g_C1LeftStickXAxis - 0x80;
    }
    if ((padType == 3 || padType == 4) && SquareRoot0(stickY * stickY + stickX * stickX) >= 0x41) {
        if (g_BattleStickPushSoundPlayed == 0) {
            BattlePlaySoundEffectById(0x24);
            g_BattleStickPushSoundPlayed = 1;
        }
    } else {
        g_BattleStickPushSoundPlayed = 0;
    }
    pCallback = pEntry->pCallback;
    if (pCallback != 0 && ((pEntry->flags & 1) || (g_BattleButtonStateNewlyPressed & CTRL_BTN_CIRCLE))) {
        if ((pEntry->flags & 1) == 0) {
            BattlePlaySoundEffectById(0x21);
        }
        pCallback(pEntry->pCallbackArg);
    }
    pCurrentList = g_BattleCurrentTextList;
    if (pCurrentList != 0) {
        if (g_BattleButtonStateNewlyPressed & CTRL_BTN_CROSS) {
            if (padIndex != 1 || pList != &g_BattleTextLists[6]) {
                if (pCurrentList == &g_BattleTextLists[pList->nextListIndex] && (pList->nextListIndex < 5 || pList->nextListIndex > 6)) {
                    soundId = 0x24;
                } else {
                    BattleSetCurrentTextList(pList->nextListIndex);
                    soundId = 0x22;
                }
                BattlePlaySoundEffectById(soundId);
            }
        }
        if (g_BattleButtonStatePressRepeat & CTRL_BTN_UP) {
            BattlePlaySoundEffectById(0x1E);
            pList->row--;
            if (pList->row < 0) {
                pList->row = pList->count - 1;
            }
            if (pList->pEntries[pList->row].flags & 4) {
                pList->row--;
            }
        }
        if (g_BattleButtonStatePressRepeat & CTRL_BTN_DOWN) {
            BattlePlaySoundEffectById(0x1E);
            pList->row++;
            if (pList->pEntries[pList->row].flags & 4) {
                pList->row++;
            }
        }
        if (pList->row < 0) {
            pList->row = pList->count - 1;
        }
        if (pList->row >= pList->count) {
            pList->row = 0;
        }
        if (pList->pEntries[pList->row].flags & 4) {
            pList->row--;
        }
    }
}

void BattleUpdateOptionTextInput(void) {
    switch (g_BattleMode) {
    case 1:
        switch (g_BattleSlotConfirmFlags) {
        case 0:
            g_BattleSlotConfirmLatched = 0;
            BattleUpdateTextPadInput(g_BattleOptionTextList, 0);
            break;
        case 1:
            g_BattleSlotConfirmLatched = 1;
            BattleUpdateTextPadInput(&g_BattleTextLists[6], 0);
            break;
        case 3:
            g_BattleStateAdvanceRequested = 1;
            break;
        }
        g_BattleOptionBytes.player1ComControlled = 0;
        g_BattleOptionBytes.player2ComControlled = 1;
        break;
    case 2:
        g_BattleSlotConfirmLatched = 1;
        if (g_BattleSlotConfirmFlags & 1) {
            g_BattleOptionTextList0NextListIndex = 5;
        } else {
            g_BattleOptionTextList0NextListIndex = 4;
        }
        if (g_BattleSlotConfirmFlags & 2) {
            g_BattleOptionTextList1NextListIndex = 5;
        } else {
            g_BattleOptionTextList1NextListIndex = 4;
        }
        BattleUpdateTextPadInput(g_BattleOptionTextList, 0);
        BattleUpdateTextPadInput(g_BattleOptionTextList + 1, 1);
        if (g_BattleSlotConfirmFlags == 3) {
            g_BattleStateAdvanceRequested = 1;
        }
        g_BattleOptionBytes.player1ComControlled = 0;
        g_BattleOptionBytes.player2ComControlled = 0;
        break;
    case 3:
        switch (g_BattleSlotConfirmFlags) {
        case 0:
            g_BattleSlotConfirmLatched = 0;
            BattleUpdateTextPadInput(g_BattleOptionTextList, 0);
            break;
        case 1:
            g_BattleSlotConfirmLatched = 1;
            BattleUpdateTextPadInput(&g_BattleTextLists[6], 0);
            break;
        case 3:
            g_BattleStateAdvanceRequested = 1;
            break;
        }
        g_BattleOptionBytes.player1ComControlled = 1;
        g_BattleOptionBytes.player2ComControlled = 1;
        break;
    case 4:
        switch (g_BattleSlotConfirmFlags) {
        case 0:
            g_BattleSlotConfirmLatched = 0;
            BattleUpdateTextPadInput(g_BattleOptionTextList, 0);
            break;
        case 1:
            g_BattleSlotConfirmLatched = 1;
            BattleUpdateTextPadInput(&g_BattleTextLists[6], 0);
            break;
        case 3:
            g_BattleStateAdvanceRequested = 1;
            break;
        }
        g_BattleOptionBytes.player1ComControlled = 0;
        g_BattleOptionBytes.player2ComControlled = 1;
        break;
    case 5:
        switch (g_BattleSlotConfirmFlags) {
        case 0:
            BattleUpdateTextPadInput(g_BattleOptionTextList, 0);
            break;
        case 1:
            if (g_BattleCursorIndex1 == 3) {
                g_BattleSlotConfirmFlags = g_BattleCursorIndex1;
            } else {
                g_BattleCursorIndex1++;
                if (g_BattleEntryCount < g_BattleCursorIndex1) {
                    g_BattleCursorIndex1 -= g_BattleEntryCount;
                }
                if (g_BattleCursorIndex1 < 0) {
                    g_BattleCursorIndex1 += g_BattleEntryCount;
                }
            }
            break;
        case 3:
            g_BattleStateAdvanceRequested = 1;
            break;
        }
        g_BattleOptionBytes.player1ComControlled = 0;
        g_BattleOptionBytes.player2ComControlled = 1;
        break;
    }
    BattleDrawVibrationOptions();
}


void BattleUpdateTextWindow(void) {
    s32 unused[2]; /* unused: retail's frame keeps 8 bytes of locals here */
    BattleTextList *pList;

    if (g_BattleScreenRestorePending != 0) {
        BattleRestoreScreenImage();
        g_BattleScreenRestorePending = 0;
    }
    ControllerMergeStates();
    pList = g_BattleCurrentTextList;
    if (pList == g_BattleOptionTextList) {
        BattleUpdateOptionTextInput();
    } else {
        if (pList != 0) {
            if (g_C1ButtonStateNewlyPressed & 1) {
                if (g_BattleScreenRestoreCount < 5) {
                    g_BattleScreenRestoreCount++;
                    BattleRestoreScreenImage();
                }
            }
            BattleUpdateTextPadInput(pList, g_BattleTextPadIndex);
        }
        BattleDrawTextList(g_BattleCurrentTextList);
    }
}

void BattleSetScreenTileGrey(void) {
    u16 screenHeight = g_BattleScreenHeight;

    g_BattleDrawBuffers[0].tile.y0 = 0x60;
    g_BattleDrawBuffers[1].tile.y0 = 0x60;
    g_BattleDrawBuffers[0].tile.r0 = 0x7F;
    g_BattleDrawBuffers[0].tile.g0 = 0x7F;
    g_BattleDrawBuffers[0].tile.b0 = 0x7F;
    g_BattleDrawBuffers[1].tile.r0 = 0x7F;
    g_BattleDrawBuffers[1].tile.g0 = 0x7F;
    g_BattleDrawBuffers[1].tile.b0 = 0x7F;
    g_BattleDrawBuffers[0].tile.h = screenHeight - 0x60;
    g_BattleDrawBuffers[1].tile.h = screenHeight - 0x60;
}

void BattleSetScreenTileBlack(void) {
    u16 screenHeight = g_BattleScreenHeight;

    g_BattleDrawBuffers[0].tile.y0 = 0;
    g_BattleDrawBuffers[1].tile.y0 = 0;
    g_BattleDrawBuffers[0].tile.r0 = 0;
    g_BattleDrawBuffers[0].tile.g0 = 0;
    g_BattleDrawBuffers[0].tile.b0 = 0;
    g_BattleDrawBuffers[1].tile.r0 = 0;
    g_BattleDrawBuffers[1].tile.g0 = 0;
    g_BattleDrawBuffers[1].tile.b0 = 0;
    g_BattleDrawBuffers[0].tile.h = screenHeight;
    g_BattleDrawBuffers[1].tile.h = screenHeight;
}

typedef struct {
    /* 0x0 */ s16 height;
    /* 0x2 */ s16 flags;
} Misc8BattleGrid; // Size: 0x4

typedef struct {
    /* 0x00 */ SPRT sprt;
    /* 0x14 */ SPRT copies[5];
} Misc8DimSprites; // Size: 0x78

extern Misc8BattleGrid *g_BattleGridCells;
extern POLY_G4 g_BattleBackdropQuads[2];
extern DR_TPAGE g_BattleDimTpagePrims[4];
extern u8 g_BattleFogColors;
extern Misc8DimSprites g_BattleDimSprites;
extern void BattleInitDrawEnvPair(void);
extern void BattleCopyWords(void *pDst, void *pSrc, s32 n);
extern void BattleInitSpanBuffers(void);

void BattleInitDrawResources(void) {
    POLY_G4 *pQuad;
    Misc8DimSprites *pDim;
    s32 i;

    BattleInitDrawEnvPair();

    pQuad = &g_BattleBackdropQuads[0];
    setPolyG4(pQuad);
    // each corner below is written packed: r,g as one halfword, x,y as one word
    g_BattleFogColors = 0x10;
    pQuad->g0 = 0x60;
    pQuad->b0 = 0x7F;
    *(u16 *)&pQuad->r1 = 0x6010;
    *(u16 *)&pQuad->r2 = 0x7F7F;
    *(u16 *)&pQuad->r3 = 0x7F7F;
    *(u32 *)&pQuad->x1 = 0x140;
    pQuad->b1 = 0x7F;
    pQuad->b2 = 0x7F;
    pQuad->b3 = 0x7F;
    *(u32 *)&pQuad->x0 = 0;
    *(u32 *)&pQuad->x2 = 0x600000;
    *(u32 *)&pQuad->x3 = 0x600140;
    g_BattleBackdropQuads[1] = g_BattleBackdropQuads[0];

    SetDrawTPage(&g_BattleDimTpagePrims[0], 0, 0, GetTPage(2, 2, 0, 0x100));
    SetDrawTPage(&g_BattleDimTpagePrims[1], 0, 0, GetTPage(2, 2, 0, 0));
    SetDrawTPage(&g_BattleDimTpagePrims[2], 0, 0, GetTPage(2, 2, 0x100, 0x100));
    SetDrawTPage(&g_BattleDimTpagePrims[3], 0, 0, GetTPage(2, 2, 0x100, 0));

    pDim = &g_BattleDimSprites;
    *(u32 *)&pDim->sprt.r0 = 0x64707070;
    setlen(&pDim->sprt, 4);
    *(u32 *)&pDim->sprt.x0 = 0;
    *(u16 *)&pDim->sprt.u0 = 0;
    *(u32 *)&pDim->sprt.w = 0xDB0080;
    setShadeTex(&pDim->sprt, 0);
    setSemiTrans(&pDim->sprt, 1);

    BattleCopyWords(&pDim->copies[0], &pDim->sprt, sizeof(pDim->copies));

    pDim->copies[1].u0 = pDim->copies[2].u0 = 0x80;
    pDim->copies[1].x0 = pDim->copies[2].x0 = 0x80;
    pDim->copies[3].x0 = pDim->copies[4].x0 = 0x100;
    pDim->copies[3].w = pDim->copies[4].w = 0x40;

    for (i = 0; i < BATTLE_GRID_CELL_COUNT; i++) {
        g_BattleGridCells[i].height = g_BattleGridCells[i].height * 12;
    }
    BattleInitSpanBuffers();
}
