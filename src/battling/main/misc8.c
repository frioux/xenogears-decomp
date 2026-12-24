#include "common.h"
#include "system/memory.h"
#include "psyq/libgpu.h"
#include "system/controller.h"
#include "battling/option.h"
#include "battling/display.h"
#include "battling/model.h"
#include "battling/text.h"
#include "battling/actor.h"
#include "battling/mode.h"
#include "battling/hud.h"
#include "system/archive.h"
#include "system/graphics.h"
#include "system/sound.h"

// the battle tile grid is 128 rows by 128 columns of 4-byte cells
// The analog stick deflection the menus take as no input.
#define BATTLE_TEXT_STICK_DEAD_ZONE 64
#define BATTLE_GRID_CELL_COUNT 16384

extern u8 g_BattleScreenRestoreCount;
extern u8 g_BattleScreenRestorePending;
extern u8 g_BattleTextWindowVisible;
extern u_long *g_BattleScreenImageBuffer;
extern u8 g_BattleDrawBufferIndex;
extern s32 g_BattleTextPrimCount;
extern s32 g_BattleCursorIndex0;
extern s32 g_BattleCursorIndex1;
extern u8 g_BattleTextSpriteEntry0;
extern u8 g_BattleTextSpriteEntry1;
extern u8 g_BattleTextPadIndex;
extern s32 g_BattleMode;
extern s32 g_BattleStateAdvanceRequested;
extern s32 g_BattleSpriteArchiveFreed;
extern s32 g_BattleSlotConfirmFlags;
extern s32 g_BattleEntryCount;
extern s32 g_BattleSlotConfirmLatched;

extern void BattleInitTutorialMessage(void);
extern void BattleLoadSlotEntry(s32 slot, s32 entryId);
extern void BattleBlurImage(u16 *pPixels, u16 *pEnd);
extern void BattlePlaySoundEffectById(s32 arg);
extern void BattleSetScreenMode(s32 mode);
extern void BattleResetTextListState(void);
extern void BattleSetTextCursor(s16 a, s16 b);
extern void BattleDrawTextRightOffset(u8 *p, s32 dy);

extern s32 g_BattleCurrentTextPadIndex;
extern s32 g_BattleTextEntryCursor;
extern s32 g_BattleButtonState;
extern s32 g_BattleButtonStatePressRepeat;
extern s32 g_BattleButtonStateNewlyPressed;
extern u8 g_BattleStickPushSoundPlayed;


extern void BattleDrawTextSprites(u8 *p);
extern void BattleLayoutTextWindowList(BattleTextList *pList);
extern void BattleDrawTextList(BattleTextList *p);
extern s32 BattleUpdateTextPadInput(BattleTextList *pList, s32 padIndex);
extern void BattleUpdateOptionTextInput(void);
extern void BattleDrawVibrationOptions(void);
extern void BattleSetTextColor(s32 color);
extern void BattleInitCenteredTextSprites(void);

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
    if (listIndex == BATTLE_TEXT_LIST_PREVIOUS) {
        g_BattleCurrentTextList = g_BattlePrevTextList;
    } else {
        g_BattlePrevTextList = g_BattleCurrentTextList;
        g_BattleCurrentTextList = &g_BattleTextLists[listIndex];
    }
}

s32 BattleIsDefaultTextList(void) {
    return g_BattleCurrentTextList == &g_BattleTextLists[BATTLE_TEXT_LIST_MAIN];
}

void BattleInitTextWindow(void) {
    SoundStopAllElements();
    g_BattleCurrentTextList = 0;
    BattleSetCurrentTextList(BATTLE_TEXT_LIST_MAIN);
    g_BattleTextLists[BATTLE_TEXT_LIST_MAIN].row = 0;
    g_BattleTextLists[BATTLE_TEXT_LIST_MATCH_OPTIONS].row = 0;
    g_BattleMode = BATTLE_MODE_NONE;
    g_BattleTextWindowVisible = 0;
    BattleClearTextSpriteEntries();
    g_BattleStateAdvanceRequested = 0;
    BattleFreeScreenBuffer(0);
    g_BattleSpriteArchiveFreed = 0;
    g_BattleSpriteArchiveBuffer = BattleLoadArchiveEntry(BATTLE_ENTRY_FILE_SPRITES);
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
    rect = g_BattleDrawBuffers[((g_BattleDrawBufferIndex + 1) & 1)].drawEnv.clip;
    MoveImage(&rect, 0x140, 0x100);
    if (g_BattleScreenImageBuffer != 0) {
        StoreImage(&rect, g_BattleScreenImageBuffer);
    }
    DrawSync(0);
}

// Clears the screen mode, shows the text window and keeps the screen image to restore.
#define OPEN_TEXT_WINDOW() \
    do { \
        BattleSetScreenMode(BATTLE_SCREEN_MODE_TEXT_WINDOW); \
        g_BattleTextWindowVisible = 1; \
        g_BattleScreenRestoreCount = 0; \
        g_BattleScreenRestorePending = 1; \
        BattleSaveScreenImage(); \
    } while (0)

void BattleStartTextScreen(s32 screenKind) {
    SoundStopAllElements();
    BattlePlaySoundEffectById(BATTLE_SOUND_OPEN_MENU);
    if (screenKind == BATTLE_TEXT_SCREEN_PAUSE) {
        g_BattleCurrentTextList = 0;
        BattleSetCurrentTextList(BATTLE_TEXT_LIST_PAUSE);
        g_BattleTextLists[BATTLE_TEXT_LIST_PAUSE].row = 0;
        g_BattleTextLists[2].row = 1;
        OPEN_TEXT_WINDOW();
    } else if (screenKind == BATTLE_TEXT_SCREEN_PRACTICE_PAUSE) {
        g_BattleCurrentTextList = 0;
        BattleSetCurrentTextList(BATTLE_TEXT_LIST_PRACTICE_PAUSE);
        g_BattleTextLists[BATTLE_TEXT_LIST_PRACTICE_PAUSE].row = 1;
        OPEN_TEXT_WINDOW();
    }
    else {
        BattleResetTextListState();
    }
}


void BattleResetTextPrimQueue(void) {
    g_BattleTextPrimCount = 0;
}

extern s32 g_BattleScreenCopyRequest;
extern DR_MOVE g_BattleScreenMovePrims[];
extern DR_TPAGE g_BattleTextWindowTpagePrims[];

void BattleDrawTextPrims(u8 *pOt) {
    s32 i;
    POLY_FT4 *pPrim;
    RECT rect;

    pPrim = g_BattleTextPrimBuffers[g_BattleDrawBufferIndex];
    for (i = 0; i < g_BattleTextPrimCount; i++, pPrim++) {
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
                    g_BattleDrawBuffers[g_BattleDrawBufferIndex].drawEnv.clip.x,
                    g_BattleDrawBuffers[g_BattleDrawBufferIndex].drawEnv.clip.y);
        AddPrim(pOt, &g_BattleScreenMovePrims[g_BattleDrawBufferIndex]);
    }
    g_BattleScreenCopyRequest = 0;
}

// A line of text rendered into VRAM and drawn centred, with one sprite per draw buffer.
typedef struct {
    /* 0x00 */ u_long *pData;
    /* 0x04 */ SPRT sprt[2];
    /* 0x2C */ u16 width;
    /* 0x2E */ u16 x;
} BattleCenteredText; // Size: 0x30

extern BattleCenteredText g_BattleCenteredTextSprites[2];
extern DR_TPAGE g_BattleTextSpriteTpagePrims[];

void BattleInitCenteredTextSprites(void) {
    u_long *pData;
    BattleCenteredText *pText;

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


void BattleRenderCenteredText(BattleCenteredText *pText, s32 entry, s32 slot) {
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
    BattleCenteredText *pText;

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
    TILE *pFrame;

    maxHalfWidth = 0;
    for (i = 0; i < pList->count; i++) {
        pEntry = &pList->pEntries[i];
        halfWidth = BattleGetTextWidth(pEntry->pData) / 2;
        pEntry->xOffset = halfWidth;
        maxHalfWidth = maxHalfWidth < halfWidth ? halfWidth : maxHalfWidth;
    }
    i = 0;
    setlen(&pList->frames[0], 3);
    pList->frames[0].w = maxHalfWidth * 2 + 0x14;
    pList->frames[0].x0 = 0x96 - maxHalfWidth;
    pList->row = 0;
    *(u32 *)&pList->frames[0].r0 = 0x60102020;
    pList->y = 0x6D - pList->count * 10;
    setSemiTrans(&pList->frames[0], 1);
    pList->frames[0].h = pList->count * 20 + 0x14;
    pList->frames[0].y0 = pList->y - 0xA;
    pFrame = &pList->frames[0];
    for (; i < pList->count; i++) {
        pEntry = &pList->pEntries[i];
        if (pEntry->flags & BATTLE_TEXT_ENTRY_ALIGNED) {
            pEntry->xOffset = maxHalfWidth;
        }
    }
    if (pList->extraWidth != 0) {
        pFrame->w += pList->extraWidth;
        pFrame->x0 -= pList->extraWidth / 2;
        pList->x = 0xA0 - pList->extraWidth / 2;
        pList->x -= maxHalfWidth;
    }
    pList->frames[1] = pList->frames[0];
    BattleSetTextColor(0);
}

void BattleInitTextLists(void) {
    u32 i;
    BattleTextList *pList;

    for (i = 0, pList = g_BattleTextLists; i < BATTLE_TEXT_LIST_COUNT; i++, pList++) {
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
    if (pList == &g_BattleTextLists[BATTLE_TEXT_LIST_PLAYER1]) {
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

    if (padIndex == 0 || pList == &g_BattleTextLists[BATTLE_TEXT_LIST_PRACTICE_PAUSE]) {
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
        stickY = g_C2LeftStickYAxis - BATTLE_STICK_AXIS_CENTER;
        stickX = g_C2LeftStickXAxis - BATTLE_STICK_AXIS_CENTER;
    } else if (padIndex == 0) {
        g_BattleButtonState = g_C1ButtonState;
        g_BattleButtonStatePressRepeat = g_C1ButtonStatePressRepeat;
        g_BattleButtonStateNewlyPressed = g_C1ButtonStateNewlyPressed;
        padType = ControllerGetType(0);
        stickY = g_C1LeftStickYAxis - BATTLE_STICK_AXIS_CENTER;
        stickX = g_C1LeftStickXAxis - BATTLE_STICK_AXIS_CENTER;
    }
    if ((padType == CONTROLLER_TYPE_ANALOG_PAD || padType == CONTROLLER_TYPE_ANALOG_STICK) && SquareRoot0(stickY * stickY + stickX * stickX) >= BATTLE_TEXT_STICK_DEAD_ZONE + 1) {
        if (g_BattleStickPushSoundPlayed == 0) {
            BattlePlaySoundEffectById(BATTLE_SOUND_BUZZER);
            g_BattleStickPushSoundPlayed = 1;
        }
    } else {
        g_BattleStickPushSoundPlayed = 0;
    }
    pCallback = pEntry->pCallback;
    if (pCallback != 0 && ((pEntry->flags & BATTLE_TEXT_ENTRY_AUTO_CALL) || (g_BattleButtonStateNewlyPressed & CTRL_BTN_CIRCLE))) {
        if ((pEntry->flags & BATTLE_TEXT_ENTRY_AUTO_CALL) == 0) {
            BattlePlaySoundEffectById(BATTLE_SOUND_CONFIRM);
        }
        pCallback(pEntry->pCallbackArg);
    }
    pCurrentList = g_BattleCurrentTextList;
    if (pCurrentList != 0) {
        if (g_BattleButtonStateNewlyPressed & CTRL_BTN_CROSS) {
            if (padIndex != 1 || pList != &g_BattleTextLists[BATTLE_TEXT_LIST_PLAYER2]) {
                if (pCurrentList == &g_BattleTextLists[pList->nextListIndex] && (pList->nextListIndex < BATTLE_TEXT_LIST_PLAYER1 || pList->nextListIndex > BATTLE_TEXT_LIST_PLAYER2)) {
                    soundId = BATTLE_SOUND_BUZZER;
                } else {
                    BattleSetCurrentTextList(pList->nextListIndex);
                    soundId = BATTLE_SOUND_CANCEL;
                }
                BattlePlaySoundEffectById(soundId);
            }
        }
        if (g_BattleButtonStatePressRepeat & CTRL_BTN_UP) {
            BattlePlaySoundEffectById(BATTLE_SOUND_CURSOR);
            pList->row--;
            if (pList->row < 0) {
                pList->row = pList->count - 1;
            }
            if (pList->pEntries[pList->row].flags & BATTLE_TEXT_ENTRY_DISABLED) {
                pList->row--;
            }
        }
        if (g_BattleButtonStatePressRepeat & CTRL_BTN_DOWN) {
            BattlePlaySoundEffectById(BATTLE_SOUND_CURSOR);
            pList->row++;
            if (pList->pEntries[pList->row].flags & BATTLE_TEXT_ENTRY_DISABLED) {
                pList->row++;
            }
        }
        if (pList->row < 0) {
            pList->row = pList->count - 1;
        }
        if (pList->row >= pList->count) {
            pList->row = 0;
        }
        if (pList->pEntries[pList->row].flags & BATTLE_TEXT_ENTRY_DISABLED) {
            pList->row--;
        }
    }
}

void BattleUpdateOptionTextInput(void) {
    switch (g_BattleMode) {
    case BATTLE_MODE_VS_COM:
        switch (g_BattleSlotConfirmFlags) {
        case 0:
            g_BattleSlotConfirmLatched = 0;
            BattleUpdateTextPadInput(&g_BattleTextLists[BATTLE_TEXT_LIST_PLAYER1], 0);
            break;
        case BATTLE_SLOT_CONFIRM_PLAYER1:
            g_BattleSlotConfirmLatched = 1;
            BattleUpdateTextPadInput(&g_BattleTextLists[BATTLE_TEXT_LIST_PLAYER2], 0);
            break;
        case BATTLE_SLOT_CONFIRM_BOTH:
            g_BattleStateAdvanceRequested = 1;
            break;
        }
        g_BattleOptionBytes.player1ComControlled = 0;
        g_BattleOptionBytes.player2ComControlled = 1;
        break;
    case BATTLE_MODE_VS_PLAYER:
        g_BattleSlotConfirmLatched = 1;
        if (g_BattleSlotConfirmFlags & BATTLE_SLOT_CONFIRM_PLAYER1) {
            g_BattleTextLists[BATTLE_TEXT_LIST_PLAYER1].nextListIndex = BATTLE_TEXT_LIST_PLAYER1;
        } else {
            g_BattleTextLists[BATTLE_TEXT_LIST_PLAYER1].nextListIndex = BATTLE_TEXT_LIST_MATCH_OPTIONS;
        }
        if (g_BattleSlotConfirmFlags & BATTLE_SLOT_CONFIRM_PLAYER2) {
            g_BattleTextLists[BATTLE_TEXT_LIST_PLAYER2].nextListIndex = BATTLE_TEXT_LIST_PLAYER1;
        } else {
            g_BattleTextLists[BATTLE_TEXT_LIST_PLAYER2].nextListIndex = BATTLE_TEXT_LIST_MATCH_OPTIONS;
        }
        BattleUpdateTextPadInput(&g_BattleTextLists[BATTLE_TEXT_LIST_PLAYER1], 0);
        BattleUpdateTextPadInput(g_BattleTextLists + BATTLE_TEXT_LIST_PLAYER2, 1);
        if (g_BattleSlotConfirmFlags == BATTLE_SLOT_CONFIRM_BOTH) {
            g_BattleStateAdvanceRequested = 1;
        }
        g_BattleOptionBytes.player1ComControlled = 0;
        g_BattleOptionBytes.player2ComControlled = 0;
        break;
    case BATTLE_MODE_COM_VS_COM:
        switch (g_BattleSlotConfirmFlags) {
        case 0:
            g_BattleSlotConfirmLatched = 0;
            BattleUpdateTextPadInput(&g_BattleTextLists[BATTLE_TEXT_LIST_PLAYER1], 0);
            break;
        case BATTLE_SLOT_CONFIRM_PLAYER1:
            g_BattleSlotConfirmLatched = 1;
            BattleUpdateTextPadInput(&g_BattleTextLists[BATTLE_TEXT_LIST_PLAYER2], 0);
            break;
        case BATTLE_SLOT_CONFIRM_BOTH:
            g_BattleStateAdvanceRequested = 1;
            break;
        }
        g_BattleOptionBytes.player1ComControlled = 1;
        g_BattleOptionBytes.player2ComControlled = 1;
        break;
    case BATTLE_MODE_PRACTICE:
        switch (g_BattleSlotConfirmFlags) {
        case 0:
            g_BattleSlotConfirmLatched = 0;
            BattleUpdateTextPadInput(&g_BattleTextLists[BATTLE_TEXT_LIST_PLAYER1], 0);
            break;
        case BATTLE_SLOT_CONFIRM_PLAYER1:
            g_BattleSlotConfirmLatched = 1;
            BattleUpdateTextPadInput(&g_BattleTextLists[BATTLE_TEXT_LIST_PLAYER2], 0);
            break;
        case BATTLE_SLOT_CONFIRM_BOTH:
            g_BattleStateAdvanceRequested = 1;
            break;
        }
        g_BattleOptionBytes.player1ComControlled = 0;
        g_BattleOptionBytes.player2ComControlled = 1;
        break;
    case BATTLE_MODE_TUTORIAL:
        switch (g_BattleSlotConfirmFlags) {
        case 0:
            BattleUpdateTextPadInput(&g_BattleTextLists[BATTLE_TEXT_LIST_PLAYER1], 0);
            break;
        case BATTLE_SLOT_CONFIRM_PLAYER1:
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
        case BATTLE_SLOT_CONFIRM_BOTH:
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
    if (pList == &g_BattleTextLists[BATTLE_TEXT_LIST_PLAYER1]) {
        BattleUpdateOptionTextInput();
    } else {
        if (pList != 0) {
            if (g_C1ButtonStateNewlyPressed & CTRL_BTN_L2) {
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

extern POLY_G4 g_BattleBackdropQuads[2];
extern u8 g_BattleFogColors;
extern void BattleInitDrawEnvPair(void);
extern void BattleCopyWords(void *pDst, void *pSrc, s32 n);
extern void BattleInitSpanBuffers(void);

void BattleInitDrawResources(void) {
    POLY_G4 *pQuad;
    SPRT *pDim;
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

    SetDrawTPage(&g_BattleDimTpagePrims[0][0], 0, 0, GetTPage(2, 2, 0, 0x100));
    SetDrawTPage(&g_BattleDimTpagePrims[0][1], 0, 0, GetTPage(2, 2, 0, 0));
    SetDrawTPage(&g_BattleDimTpagePrims[1][0], 0, 0, GetTPage(2, 2, 0x100, 0x100));
    SetDrawTPage(&g_BattleDimTpagePrims[1][1], 0, 0, GetTPage(2, 2, 0x100, 0));

    pDim = &g_BattleDimSprites[0][0];
    *(u32 *)&pDim->r0 = 0x64707070;
    setlen(pDim, 4);
    *(u32 *)&pDim->x0 = 0;
    *(u16 *)&pDim->u0 = 0;
    *(u32 *)&pDim->w = 0xDB0080;
    setShadeTex(pDim, 0);
    setSemiTrans(pDim, 1);

    BattleCopyWords(&pDim[1], pDim, sizeof(g_BattleDimSprites) - sizeof(SPRT));

    pDim[2].u0 = pDim[3].u0 = 0x80;
    pDim[2].x0 = pDim[3].x0 = 0x80;
    pDim[4].x0 = pDim[5].x0 = 0x100;
    pDim[4].w = pDim[5].w = 0x40;

    for (i = 0; i < BATTLE_GRID_CELL_COUNT; i++) {
        g_BattleGridCells[i].fields.height = g_BattleGridCells[i].fields.height * 12;
    }
    BattleInitSpanBuffers();
}
