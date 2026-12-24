#include "common.h"
#include "psyq/kernel.h"
#include "psyq/libetc.h"
#include "system/archive.h"
#include "system/kernel.h"

#include "psyq/libapi.h"
#include "psyq/libgte.h"
#include "psyq/libgpu.h"
#include "system/controller.h"
#include "system/menu.h"
#include "psyq/libsn.h"
#include "menu/main.h"

// MENU_SCREEN_VRAM_X/Y (where the rect's image sits in VRAM) are in system/menu.h
// MENU_CURSOR_SHADE_WIDTH (the shaded rectangle behind the cursor) is in system/menu.h
// Frames a card operation is given to settle, counted in frames or in vsyncs.
#define MENU_CARD_OPERATION_WAIT_FRAMES 59
// Frames MenuWaitForDiscChange renders once the disc change prompt is under way
#define MENU_DISC_CHANGE_WAIT_FRAMES 29
// Menu sound effect ids; MENU_SOUND_CONFIRM and MENU_SOUND_ERROR are in system/menu.h
// Mapped inputs; the rest of the MENU_INPUT_* group is in system/menu.h

extern u16 g_MenuBitMasksLsbFirst[]; // Bit masks, LSB first
extern u16 g_MenuBitMasksMsbFirst[]; // Bit masks, MSB first
extern u32 g_MenuBitMasksLsbFirst32[];
extern s32 g_MenuCardEventErrorCodes[]; // Card result to error code

s32 MenuWaitForCardEvent(void);

s32 MenuCheckCardSlot(u8 index);
extern void MenuPollInput(void);
extern void MenuUpdateCardStatus(void);

void MenuSetupScreen(void) {
    g_Menu->pSelectionMenu->vramRect.x = MENU_SCREEN_VRAM_X;
    g_Menu->pSelectionMenu->vramRect.y = MENU_SCREEN_VRAM_Y;
    g_Menu->pSelectionMenu->vramRect.w = MENU_SCREEN_WIDTH;
    g_Menu->pSelectionMenu->vramRect.h = MENU_SCREEN_HEIGHT;
    g_Menu->pCursorPrims->shadeWidth = MENU_CURSOR_SHADE_WIDTH;
    MenuBuildAvailableCharacters();
    MenuResetRenderContext();
    MenuInitializeMenuStrings();
    MenuInitializeCursorPrims();
    MenuInitializeWindowBorders();
    switch (g_MenuOverlayIndex) {
    case MENU_OVERLAY_LOAD_GAME:
        g_Menu->pCursorPrims->shadeWidth = MENU_CURSOR_SHADE_WIDTH_LOAD;
        /* fallthrough */
    case MENU_OVERLAY_MAIN:
    case MENU_OVERLAY_DISC_CHANGE:
        MenuInitializeCardState();
        MenuResetAnimationCounters();
        break;
    }
}
void MenuRenderFrame(void) {
    GfxEnvironment* pNextGfxEnv;
    int renderContext;

    // Debugging
    if (*g_DebuggerState != -1) {
        pollhost();
    }

    MenuPollInput();

    if (g_MenuSoftResetEnabled) {
        GameCheckAndHandleSoftReset();
    }

    pNextGfxEnv = &g_Menu->gfxEnvs[0];
    if (g_Menu->pGfxEnv == &g_Menu->gfxEnvs[0]) {
        pNextGfxEnv = &g_Menu->gfxEnvs[1];
    }
    g_Menu->pGfxEnv = pNextGfxEnv;

    g_Menu->renderContext = g_Menu->renderContext == 0;
    ClearOTagR(g_Menu->pGfxEnv->ot, MENU_OT_SIZE);
    GameRandomByteRange(0, 0xFF);
    MenuUpdateTransitionEffect();
    g_Menu->idleFrameCount++;
    MenuSetPlayTimeDigits(g_PlayTimeVBlanks);
    MenuUpdatePlayTimeDigits();
    MenuAddScreenPrims();
    renderContext = g_Menu->renderContext == 0;
    DrawSync(0);
    VSync(0);
    PutDrawEnv(&g_Menu->pGfxEnv->drawEnv);
    PutDispEnv(&g_Menu->pGfxEnv->dispEnv);
    MoveImage(&g_Menu->pSelectionMenu->vramRect, 0, renderContext * MENU_SCREEN_HEIGHT);
    DrawOTag(&g_Menu->pGfxEnv->ot[MENU_OT_SIZE - 1]);
    MenuUpdateCardStatus();
    MenuRunCardSlotOperations();
}
void MenuPollInput(void) {
    u8 wasControllerUnplugged;
    u8 isLooping;
    s32 savedVolume;
    u8 input;

    isLooping = 1;
    wasControllerUnplugged = 0;
    while (isLooping) {
        // Is the main controller not plugged in?
        if (ControllerGetType(0) == CONTROLLER_TYPE_NONE) {
            if (wasControllerUnplugged == 0) {
                wasControllerUnplugged++;
                SoundMuteAllSpuChannels();
                savedVolume = g_PlayTimeVBlanks;
            }
            continue;
        }

        isLooping--;
        if (wasControllerUnplugged) {
            SoundEnableAllSpuChannels();
            g_PlayTimeVBlanks = savedVolume;
        }
    }

    input = MENU_INPUT_IDLE;
    if (ControllerIsStateStackFull()) {
        ControllerResetState();
    } else {
        while (ControllerPopState()) {
            if (g_C1ButtonStatePressRepeat & CTRL_BTN_RIGHT) {
                input = MENU_INPUT_RIGHT;
                MenuPlaySoundEffect(MENU_SOUND_CURSOR);
                break;
            }
            if (g_C1ButtonStatePressRepeat & CTRL_BTN_DOWN) {
                input = MENU_INPUT_DOWN;
                MenuPlaySoundEffect(MENU_SOUND_CURSOR);
                break;
            }
            if (g_C1ButtonStatePressRepeat & CTRL_BTN_LEFT) {
                input = MENU_INPUT_LEFT;
                MenuPlaySoundEffect(MENU_SOUND_CURSOR);
                break;
            }
            if (g_C1ButtonStatePressRepeat & CTRL_BTN_UP) {
                input = MENU_INPUT_UP;
                MenuPlaySoundEffect(MENU_SOUND_CURSOR);
                break;
            }
            if (g_C1ButtonStateNewlyPressed & CTRL_BTN_CIRCLE) {
                input = MENU_INPUT_CONFIRM;
                MenuPlaySoundEffect(MENU_SOUND_CONFIRM);
                break;
            }
            if (g_C1ButtonStateNewlyPressed & CTRL_BTN_CROSS) {
                input = MENU_INPUT_BACK;
                MenuPlaySoundEffect(MENU_SOUND_CANCEL);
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
                MenuPlaySoundEffect(MENU_SOUND_CURSOR);
                break;
            }
            if (g_C1ButtonStatePressRepeat & CTRL_BTN_R1) {
                input = MENU_INPUT_NEXT;
                MenuPlaySoundEffect(MENU_SOUND_CURSOR);
                break;
            }
            if (g_C1ButtonStateNewlyPressed & CTRL_BTN_SELECT) {
                input = MENU_INPUT_SELECT;
                break;
            }
        }
    }
    g_Menu->input = input;
}
void MenuSetPlayTimeDigits(u32 value) {
    ((u32*)g_Menu->playTimeDigitIds)[0] = value / (MENU_VBLANKS_PER_HOUR * 100);
    value %= (MENU_VBLANKS_PER_HOUR * 100);
    ((u32*)g_Menu->playTimeDigitIds)[1] = value / (MENU_VBLANKS_PER_HOUR * 10);
    value %= (MENU_VBLANKS_PER_HOUR * 10);
    ((u32*)g_Menu->playTimeDigitIds)[2] = value / MENU_VBLANKS_PER_HOUR;
    value %= MENU_VBLANKS_PER_HOUR;
    ((u32*)g_Menu->playTimeDigitIds)[3] = value / (MENU_VBLANKS_PER_MINUTE * 10);
    value %= (MENU_VBLANKS_PER_MINUTE * 10);
    ((u32*)g_Menu->playTimeDigitIds)[4] = value / MENU_VBLANKS_PER_MINUTE;
    value %= MENU_VBLANKS_PER_MINUTE;
    ((u32*)g_Menu->playTimeDigitIds)[5] = value / (MENU_VBLANKS_PER_SECOND * 10);
    value %= (MENU_VBLANKS_PER_SECOND * 10);
    ((u32*)g_Menu->playTimeDigitIds)[6] = value / MENU_VBLANKS_PER_SECOND;
}
void MenuParseNumberToDigits(u32 number) {
    s32 i;
    u32 divisor;

    divisor = 100000000; // 10 to the MENU_MAX_DIGITS - 1
    for (i = 0; i < MENU_MAX_DIGITS; i++) {
        g_Menu->digits[i] = number / divisor;
        number %= divisor;
        divisor /= 10;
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
void MenuSetPolyG4Gradient(POLY_G4* pPoly, u_char r, u_char g, u_char b) {
    SetPolyG4(pPoly);
    pPoly->r0 = r;
    pPoly->g0 = g;
    pPoly->b0 = b;
    pPoly->r1 = r;
    pPoly->g1 = g;
    pPoly->b1 = b;
    pPoly->r2 = 0;
    pPoly->g2 = 0;
    pPoly->b2 = 0;
    pPoly->r3 = 0;
    pPoly->g3 = 0;
    pPoly->b3 = 0;
}
// A window's tween record. Every access re-forms the address, which is what retail does:
// a store through it may alias g_Menu, so g_Menu is reloaded per statement.
#define MENU_WINDOW_TWEEN(i) (g_Menu->windowTweens[i])

void MenuStartWindowTween(s32 startX, s32 startY, s32 endX, s32 endY, u_char stepCount, u_char index) {
    s32 deltaX;
    s32 deltaY;
    MenuWindowTween* pTween;

    pTween = g_Menu->windowTweens;
    pTween += index;
    pTween->startX = startX;
    pTween->startY = startY;
    pTween->endX = endX;
    pTween->endY = endY;
    if (endX < startX) {
        deltaX = startX - endX;
        pTween->isDecreasingX = 1;
    } else {
        deltaX = endX - startX;
        pTween->isDecreasingX = 0;
    }
    if (endY < startY) {
        deltaY = startY - endY;
        MENU_WINDOW_TWEEN(index).isDecreasingY = 1;
    } else {
        deltaY = endY - startY;
        MENU_WINDOW_TWEEN(index).isDecreasingY = 0;
    }
    if (deltaX >= deltaY) {
        MENU_WINDOW_TWEEN(index).stepX = 0x100;
        MENU_WINDOW_TWEEN(index).stepY = (deltaY << 8) / deltaX;
    } else {
        MENU_WINDOW_TWEEN(index).stepY = 0x100;
        MENU_WINDOW_TWEEN(index).stepX = (deltaX << 8) / deltaY;
    }
    MENU_WINDOW_TWEEN(index).stepCount = stepCount;
    MENU_WINDOW_TWEEN(index).offsetX = 0;
    MENU_WINDOW_TWEEN(index).offsetY = 0;
    MENU_WINDOW_TWEEN(index).isComplete = 0;
}
void MenuUpdateWindowTween(u_char index) {
    s32 i;

    for (i = 0; i < MENU_WINDOW_TWEEN(index).stepCount; i++) {
        if (MENU_WINDOW_TWEEN(index).isDecreasingX) {
            MENU_WINDOW_TWEEN(index).offsetX -= MENU_WINDOW_TWEEN(index).stepX;
        } else {
            MENU_WINDOW_TWEEN(index).offsetX += MENU_WINDOW_TWEEN(index).stepX;
        }
        if (MENU_WINDOW_TWEEN(index).isDecreasingY) {
            MENU_WINDOW_TWEEN(index).offsetY -= MENU_WINDOW_TWEEN(index).stepY;
        } else {
            MENU_WINDOW_TWEEN(index).offsetY += MENU_WINDOW_TWEEN(index).stepY;
        }
    }
    // stepX is 1.0 in 8.8 fixed point when the x delta is the smaller one, and then the
    // y offset is the one that has to be rounded back to whole pixels.
    if (MENU_WINDOW_TWEEN(index).stepX == 0x100) {
        if (MENU_WINDOW_TWEEN(index).isDecreasingX) {
            if (MENU_WINDOW_TWEEN(index).startX + MENU_WINDOW_TWEEN(index).offsetX / 256 < MENU_WINDOW_TWEEN(index).endX) {
                MENU_WINDOW_TWEEN(index).isComplete = 1;
            }
        } else if (MENU_WINDOW_TWEEN(index).endX < MENU_WINDOW_TWEEN(index).startX + MENU_WINDOW_TWEEN(index).offsetX / 256) {
            MENU_WINDOW_TWEEN(index).isComplete = 1;
        }
    } else {
        if (MENU_WINDOW_TWEEN(index).isDecreasingY) {
            if (MENU_WINDOW_TWEEN(index).startY + MENU_WINDOW_TWEEN(index).offsetY / 256 < MENU_WINDOW_TWEEN(index).endY) {
                MENU_WINDOW_TWEEN(index).isComplete = 1;
            }
        } else if (MENU_WINDOW_TWEEN(index).endY < MENU_WINDOW_TWEEN(index).startY + MENU_WINDOW_TWEEN(index).offsetY / 256) {
            MENU_WINDOW_TWEEN(index).isComplete = 1;
        }
    }
}
void MenuSetQuadVertices(SVECTOR* pVertices, u16 x, u16 y, u16 width, u16 height) {
    pVertices[0].vx = x + (-MENU_SCREEN_CENTER_X);
    pVertices[0].vy = y + (-MENU_SCREEN_CENTER_Y);
    pVertices[0].vz = 0;
    pVertices[1].vx = x + width - MENU_SCREEN_CENTER_X;
    pVertices[1].vy = y + (-MENU_SCREEN_CENTER_Y);
    pVertices[1].vz = 0;
    pVertices[2].vx = x + (-MENU_SCREEN_CENTER_X);
    pVertices[2].vy = y + height - MENU_SCREEN_CENTER_Y;
    pVertices[2].vz = 0;
    pVertices[3].vx = x + width - MENU_SCREEN_CENTER_X;
    pVertices[3].vy = y + height - MENU_SCREEN_CENTER_Y;
    pVertices[3].vz = 0;
}
void MenuPlaySoundEffect(u_char soundEffectId) {
    if (g_Menu->soundEffectsEnabled) {
        SoundPlaySoundEffectOnLastPair((g_Menu->pSoundFile->sedId << 16) | soundEffectId);
    }
}
u16 MenuGetBitMaskMsbFirst(u8 index) {
    return g_MenuBitMasksMsbFirst[index];
}
u16 MenuGetBitMaskLsbFirst(u8 index) {
    return g_MenuBitMasksLsbFirst[index];
}
u16 MenuGetInvertedBitMaskMsbFirst(u8 index) {
    return ~g_MenuBitMasksMsbFirst[index];
}
u16 MenuGetInvertedBitMaskLsbFirst(u8 index) {
    return ~g_MenuBitMasksLsbFirst[index];
}
u16 MenuAndBitMaskMsbFirst(u16 mask, u8 index) {
    return g_MenuBitMasksMsbFirst[index] & mask;
}
u16 MenuAndBitMaskLsbFirst(u16 mask, u8 index) {
    return g_MenuBitMasksLsbFirst[index] & mask;
}
u32 MenuAndBitMaskLsbFirst32(u32 mask, u8 index) {
    return mask & g_MenuBitMasksLsbFirst32[index];
}
void MenuWaitForDiscChange(u8 index) {
    u_char flag;
    u_char counter;

    MenuStartOpenAnimation();
    flag = 1;
    while (g_Menu->transitionEffectState) {
        MenuRenderFrame();
    }
    MenuSetupPointerCursors(MENU_CURSORS_FOLLOW);
    while (flag) {
        if (ArchiveGetDiscNumber() == index + 1) {
            flag = 0;
        } else {
            MenuPauseCdDrive();
            MenuCreateWindow2Strings(index * 3 - 0x7D);
            if (MenuLoadDiscArchive(index + 1)) {
                MenuFreeWindow2Strings();
                MenuCreateWindow2Strings(0x89);
                for (counter = MENU_DISC_CHANGE_WAIT_FRAMES; counter != 0; counter--) {
                    MenuRenderFrame();
                }
                MenuFreeWindow2Strings();
                MenuRenderFrame();
            } else {
                MenuFreeWindow2Strings();
                flag = 0;
            }
        }
    }
    MenuHidePointerCursors();
}
void MenuClearCardEvents(void) {
    UnDeliverEvent(SwCARD, EvSpIOE);
    UnDeliverEvent(SwCARD, EvSpERROR);
    UnDeliverEvent(SwCARD, EvSpTIMOUT);
    UnDeliverEvent(SwCARD, EvSpNEW);
}
s32 MenuWaitForCardEvent(void) {
    while (1) {
        if (TestEvent(g_Menu->pCardData->cardEvents[3]) == 1) {
            MenuClearCardEvents();
            return 3;
        }
        if (TestEvent(g_Menu->pCardData->cardEvents[1]) == 1) {
            MenuClearCardEvents();
            return 1;
        }
        if (TestEvent(g_Menu->pCardData->cardEvents[0]) == 1) {
            MenuClearCardEvents();
            return 0;
        }
        if (TestEvent(g_Menu->pCardData->cardEvents[2]) == 1) {
            MenuClearCardEvents();
            return 2;
        }
    }
}
s32 MenuGetCardErrorCode(long chan) {
    if (_card_info(chan)) {
        return g_MenuCardEventErrorCodes[MenuWaitForCardEvent() & 0xFF];
    }
    return -1;
}
void MenuCloseCardEvents(void) {
    MenuRenderFrame();
    EnterCriticalSection();
    CloseEvent(g_Menu->pCardData->cardEvents[0]);
    CloseEvent(g_Menu->pCardData->cardEvents[1]);
    CloseEvent(g_Menu->pCardData->cardEvents[2]);
    CloseEvent(g_Menu->pCardData->cardEvents[3]);
    ExitCriticalSection();
}
s32 MenuCheckCardSlot(u8 index) {
    s32 cardResult;
    s32 result;
    s32 i;

    result = 1;
    g_Menu->pCardData->cardStatus[index] = result;
    cardResult = MenuGetCardErrorCode((index != 0) << 4);
    if (cardResult == 0 && g_Menu->pCardData->cardErrorCodes[index] == MENU_CARD_ERROR_NO_CARD) {
        cardResult = 1;
        g_Menu->pCardData->cardErrorCodes[index] = 0;
    } else {
        g_Menu->pCardData->cardErrorCodes[index] = cardResult;
    }
    if (cardResult == MENU_CARD_ERROR_NO_CARD) {
        g_Menu->pCardData->cardSlotCounts[index] = 0;
        g_Menu->pCardData->cardStatus[index] = 0;
        g_MenuCardSlotTotals[index] = 0;
        for (i = 0; i < MENU_CARD_RECORD_COUNT; i++) {
            g_Menu->pCardData->slotRecordIndexes[index * MENU_CARD_RECORD_COUNT + i] = MENU_SLOT_NONE;
            g_Menu->pCardData->slotHasGameSave[index * MENU_CARD_RECORD_COUNT + i] = 0;
            g_Menu->pCardData->records[index * MENU_CARD_RECORD_COUNT + i].hasIcon = 0;
        }
    }
    if (cardResult == MENU_CARD_ERROR_UNFORMATTED) {
        result = 0;
    }
    if (g_Menu->pCardData->previousCardStatus[index] != g_Menu->pCardData->cardStatus[index]) {
        g_Menu->pCardData->cardEnumerated[index] = 0;
        g_Menu->pCardData->previousCardStatus[index] = g_Menu->pCardData->cardStatus[index];
    }
    return result;
}
void MenuUpdateCardStatus(void) {
    u_char count;

    if (g_Menu->pCardData->cardPollMode) {
        count = ++g_Menu->cardCheckTimer;
        if (g_MenuCardCheckInterval < count) {
            MenuCheckCardSlot(0);
            MenuCheckCardSlot(1);
            if (g_Menu->pCardData->cardErrorCodes[0] == MENU_CARD_ERROR_NO_CARD && g_Menu->pCardData->cardErrorCodes[1] == MENU_CARD_ERROR_NO_CARD) {
                g_Menu->cardOperation = MENU_CARD_OPERATION_NO_CARD;
            }
            g_Menu->cardCheckTimer = 0;
        }
    }
}
void MenuWaitCardOperationFrames(u8 index) {
    s32 i;

    if (g_Menu->pCardData->cardErrorCodes[index] != MENU_CARD_ERROR_UNFORMATTED) {
        g_Menu->pCardData->cardPollMode = MENU_CARD_POLL_ENUMERATE;
        for (i = MENU_CARD_OPERATION_WAIT_FRAMES; i != 0; i--) {
            MenuRenderFrame();
        }
        g_Menu->pCardData->cardPollMode = MENU_CARD_POLL_OFF;
    }
}
void MenuWaitCardOperationVsyncs(u8 index) {
    s32 i;

    if (g_Menu->pCardData->cardErrorCodes[index] != MENU_CARD_ERROR_UNFORMATTED) {
        for (i = MENU_CARD_OPERATION_WAIT_FRAMES; i != 0; i--) {
            VSync(0);
        }
    }
}
