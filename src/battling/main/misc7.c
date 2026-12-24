#include "common.h"
#include "system/memory.h"
#include "system/archive.h"
#include "psyq/libgpu.h"
#include "system/controller.h"
#include "battling/actor.h"
#include "battling/option.h"
#include "battling/text.h"
#include "battling/hud.h"
#include "battling/mode.h"
#include "psyq/stdio.h"

// The rows of the two option text lists.
extern BattleTextEntry g_BattleOptionPages[][2];

extern u32 g_BattleDifficultyNames[];
extern u8 g_BattleRubberBandEnabled;
extern s32 g_BattleScreenCopyRequest;

extern s32 g_BattleRoundNumber;
extern u8* g_BattleAiBehaviorNames[];
extern u8 g_BattleFrameRateTable[];
extern s32 g_BattleButtonStatePressRepeat;
extern s32 g_BattleButtonStateNewlyPressed;
extern s32 g_BattleCursorIndex0;
extern s32 g_BattleCursorIndex1;
extern s32 g_BattleSlotConfirmFlags;
extern s32 g_BattlePrevCursorIndex0;
extern s32 g_BattlePrevCursorIndex1;
extern s32 g_BattleCurrentTextPadIndex;
extern s32 g_BattleEntryCount;
extern s32 g_BattleMode;
extern s32 g_BattleButtonState;
extern s32 g_BattleMotionSpeedTable[];
extern s32 g_BattleMotionSpeedScale;
extern s32 g_BattleSpriteArchiveFreed;
extern s32 g_BattleCursor0Step;
extern s32 g_BattleCursor0Offset;
extern s32 g_BattleCursor1Step;
extern s32 g_BattleCursor1Offset;
// Not literals: the option text table in .data shares g_StrEmpty with this unit.
extern u8 g_StrIntFormat[];
extern char g_StrFpsFormat[];
extern u8 g_StrCom[];
extern u8 g_StrUser1[];
extern u8 g_StrUser2[];
extern u8 g_StrEmpty[];
extern u8 g_StrVibrationOn[];
extern u8 g_StrVibrationOff[];
extern u8 g_StrNumberPlaceholder[];
extern u8 g_StrOn[];
extern u8 g_StrOff[];
extern s32 g_BattleSlot0TextColor;
extern s32 g_BattleSlot1TextColor;
extern s32 g_BattleSlotConfirmLatched;

void BattleSetTextColor(s32 arg);
void BattleStartTextScreen(s32 arg);
void BattleSetScreenMode(s32 mode);
void BattleSetTextCursor(s32 a, s32 b);
void BattleDrawTextRight(u8* pText);
void BattleSetTextSpriteEntry(s32 entry, s32 mode);
void BattlePlaySoundEffectById(s32 arg);
void BattleLoadSlotEntry(s32 index, s32 value);
void BattleFreeSlotEntry(s32 index);
s32 BattleStepOptionValue(s32 value, s32 max, s32 flags);
void BattleSetCurrentTextList(s32 arg);
void BattleDrawFighterSelection(void* pOt, s32 arg);

// Sets both combatants' previous mode to 3, so the next frame restarts the current mode's
// effects and sound.
void BattleResumeFromTextWindow(void) {
    s32 tmp[2]; // reproduces the original's unused 8-byte stack slot

    g_BattleScreenCopyRequest = 1;
    BattleSetScreenMode(BATTLE_SCREEN_MODE_FIGHT);
    g_BattleCurrentTextList = 0;
    BattleClearTextSpriteEntries();
    ((ActorStateBits*)&g_BattleActor1.stateFlags)->prevMode = BATTLE_ACTOR_MODE_ACTION;
    ((ActorStateBits*)&g_BattleActor0.stateFlags)->prevMode = BATTLE_ACTOR_MODE_ACTION;
}

void BattleResetTextListState(void) {
    s32 tmp[2]; // reproduces the original's unused 8-byte stack slot

    BattleSetScreenMode(BATTLE_SCREEN_MODE_FIGHT);
    g_BattleCurrentTextList = 0;
    BattleClearTextSpriteEntries();
}

void BattleExitOptionsScreen(void) {
    s32 mode;
    s32 current;

    BattleStartTextScreen(BATTLE_TEXT_SCREEN_NONE);
    if (g_BattleOptionBytes.matchCount != 0) {
        mode = BATTLE_SCREEN_MODE_TILE_BLACK;
    } else {
        current = g_BattleRoundNumber;
        if (current == 1) {
            mode = BATTLE_SCREEN_MODE_TILE_BLACK;
        } else {
            g_BattleRoundNumber = current - 1;
            mode = BATTLE_SCREEN_MODE_INIT_SCENE;
        }
    }
    BattleSetScreenMode(mode);
}

void BattleSetRowTextColor(BattleTextList* pList, s32 row) {
    if (pList->row == row) {
        BattleSetTextColor(1);
    } else {
        BattleSetTextColor(0);
    }
}

u32 BattleGetDifficultyText(void) {
    return g_BattleDifficultyNames[g_BattleOptionBytes.difficultyLevel];
}

void BattleDrawOptionRows0To4(BattleTextList* pList) {
    u8 buf[0x8];
    u8* pText;
    s32 value;

    BattleSetTextCursor(pList->frames[0].x0 + pList->frames[0].w - 0xA, pList->y);
    BattleSetTextColor(0);
    BattleSetRowTextColor(pList, 0);
    BattleDrawTextRight((u8*)BattleGetDifficultyText());
    BattleSetRowTextColor(pList, 1);
    sprintf(buf, g_StrIntFormat, g_BattleOptionBytes.motionSpeedLevel + 1);
    value = g_BattleMotionSpeedTable[g_BattleOptionBytes.motionSpeedLevel];
    g_BattleMotionSpeedScale = value;
    g_BattleOptionBytes.motionSpeedScale = value;
    BattleDrawTextRight(buf);
    BattleSetRowTextColor(pList, 2);
    sprintf(buf, g_StrFpsFormat, g_BattleFrameRateTable[g_BattleOptionBytes.frameRateLevel]);
    BattleDrawTextRight(buf);
    BattleSetRowTextColor(pList, 3);
    pText = g_StrUser1;
    if (g_BattleOptionBytes.player1ComControlled != 0) {
        pText = g_StrCom;
    }
    BattleDrawTextRight(pText);
    BattleSetRowTextColor(pList, 4);
    pText = g_StrUser2;
    if (g_BattleOptionBytes.player2ComControlled != 0) {
        pText = g_StrCom;
    }
    BattleDrawTextRight(pText);
    BattleSetTextColor(0);
}

void BattleDrawOptionRows0To2(BattleTextList* pList) {
    u8 buf[0x8];

    BattleSetTextCursor(pList->frames[0].x0 + pList->frames[0].w - 0xA, pList->y);
    BattleSetTextColor(0);
    BattleDrawTextRight(g_StrEmpty);
    BattleSetRowTextColor(pList, 1);
    BattleDrawTextRight(g_BattleAiBehaviorNames[g_BattleOptionBytes.aiBehaviorLevel]);
    BattleSetTextSpriteEntry(g_BattleOptionBytes.aiBehaviorLevel + BATTLE_AI_BEHAVIOR_SPRITE_ENTRY_BASE, 1);
    BattleSetRowTextColor(pList, 2);
    sprintf(buf, g_StrFpsFormat, g_BattleFrameRateTable[g_BattleOptionBytes.frameRateLevel]);
    BattleDrawTextRight(buf);
    BattleSetTextColor(0);
}

void BattleDrawVibrationOptions(void) {
    s32 tmp[2]; // reproduces the original's unused 8-byte stack slot
    BattleTextList* pList;
    s32 isChoosing;

    BattleSetTextCursor(0xA0, 0x8C);
    pList = &g_BattleOptionTextList[0];
    isChoosing = !(g_BattleSlotConfirmFlags & BATTLE_SLOT_CONFIRM_PLAYER1);
    if (isChoosing && pList->row == 0) {
        g_BattleSlot0TextColor = 1;
    } else {
        g_BattleSlot0TextColor = 0;
    }
    BattleSetTextCursor(0x50, 0x8C);
    if (ControllerGetType(0) == CONTROLLER_TYPE_ANALOG_STICK && g_BattleOptionBytes.player1ComControlled == 0) {
        if (isChoosing) {
            BattleSetRowTextColor(pList, 1);
        }
        BattleDrawTextCentered((g_BattleOptionBytes.player1Vibration & 1) ? g_StrVibrationOn : g_StrVibrationOff);
        g_BattleOptionTextList[0].pEntries[1].flags &= ~BATTLE_TEXT_ENTRY_DISABLED;
    } else {
        g_BattleOptionTextList[0].pEntries[1].flags |= BATTLE_TEXT_ENTRY_DISABLED;
    }
    BattleSetTextColor(0);
    isChoosing = !(g_BattleSlotConfirmFlags & BATTLE_SLOT_CONFIRM_PLAYER2);
    if (isChoosing && g_BattleSlotConfirmLatched == 0) {
        isChoosing = 0;
    }
    pList = &g_BattleOptionTextList[1];
    if (isChoosing && pList->row == 0) {
        g_BattleSlot1TextColor = 1;
    } else {
        g_BattleSlot1TextColor = 0;
    }
    BattleSetTextCursor(0xF0, 0x8C);
    if (ControllerGetType(1) == CONTROLLER_TYPE_ANALOG_STICK && g_BattleOptionBytes.player2ComControlled == 0) {
        if (isChoosing) {
            BattleSetRowTextColor(pList, 1);
        }
        BattleDrawTextCentered((g_BattleOptionBytes.player2Vibration & 1) ? g_StrVibrationOn : g_StrVibrationOff);
        g_BattleOptionTextList[1].pEntries[1].flags &= ~BATTLE_TEXT_ENTRY_DISABLED;
    } else {
        g_BattleOptionTextList[1].pEntries[1].flags |= BATTLE_TEXT_ENTRY_DISABLED;
    }
    BattleSetTextColor(0);
    BattleDrawFighterSelection(g_BattleRootOrderingTable, 1);
}

void BattleDrawOptionRows4To6(BattleTextList* pList) {
    u8 buf[0x10];
    u8* pText;
    u8 flag;

    BattleSetTextColor(0);
    BattleSetTextCursor(pList->frames[0].x0 + pList->frames[0].w - 0xA, pList->y);
    BattleDrawTextRight(g_StrEmpty);
    BattleDrawTextRight(g_StrEmpty);
    BattleDrawTextRight(g_StrEmpty);
    BattleDrawTextRight(g_StrEmpty);
    BattleSetRowTextColor(pList, 4);
    flag = g_BattleOptionBytes.matchCount;
    if (flag != 0) {
        sprintf(buf, g_StrIntFormat, flag);
        pText = buf;
    } else {
        pText = g_StrNumberPlaceholder;
    }
    BattleDrawTextRight(pText);
    BattleSetRowTextColor(pList, 5);
    BattleDrawTextRight((u8*)g_BattleDifficultyNames[g_BattleOptionBytes.difficultyLevel]);
    BattleSetRowTextColor(pList, 6);
    pText = g_StrOff;
    if (g_BattleRubberBandEnabled != 0) {
        pText = g_StrOn;
    }
    BattleDrawTextRight(pText);
    BattleSetTextColor(0);
}

// BattleStepOptionValue's flags.
#define BATTLE_STEP_WRAP 0x1    // past an end, go round to the other
#define BATTLE_STEP_REPEAT 0x2  // step while the button is held
#define BATTLE_STEP_REVERSE 0x4 // right decreases the value

s32 BattleStepOptionValue(s32 value, s32 max, s32 flags) {
    s32 step = 1;
    s32 moved;
    s32 buttons;

    if (flags & BATTLE_STEP_REVERSE) {
        step = -1;
    }
    moved = 0;
    if (flags & BATTLE_STEP_REPEAT) {
        buttons = g_BattleButtonStatePressRepeat;
    } else {
        buttons = g_BattleButtonStateNewlyPressed;
    }
    if (buttons & CTRL_BTN_RIGHT) {
        value += step;
    }
    if (buttons & CTRL_BTN_LEFT) {
        value -= step;
    }
    if (buttons & (CTRL_BTN_RIGHT | CTRL_BTN_LEFT)) {
        moved = 1;
    }
    if (flags & BATTLE_STEP_WRAP) {
        if (value == -1) {
            value = max;
        }
        if (value > max) {
            value = 0;
        }
    } else {
        if (value == -1) {
            moved = 0;
            value = 0;
        }
        if (value > max) {
            moved = 0;
            value = max;
        }
    }
    if (moved) {
        BattlePlaySoundEffectById(BATTLE_SOUND_CHANGE_VALUE);
    }
    return value;
}

void BattleMoveDifficultyCursor(void) {
    g_BattleOptionBytes.difficultyLevel = BattleStepOptionValue(g_BattleOptionBytes.difficultyLevel, BATTLE_DIFFICULTY_HARD, 0);
}

void BattleMoveSpeedCursor(void) {
    g_BattleOptionBytes.motionSpeedLevel = BattleStepOptionValue(g_BattleOptionBytes.motionSpeedLevel, BATTLE_MOTION_SPEED_LEVEL_MAX, BATTLE_STEP_REPEAT);
}

void BattleMoveFrameRateCursor(void) {
    g_BattleOptionBytes.frameRateLevel = BattleStepOptionValue(g_BattleOptionBytes.frameRateLevel, BATTLE_FRAME_RATE_LEVEL_MAX, BATTLE_STEP_REPEAT);
}

void BattleMoveVibrationCursorPad0(void) {
    g_BattleOptionBytes.player1Vibration = BattleStepOptionValue(g_BattleOptionBytes.player1Vibration, 1, BATTLE_STEP_WRAP);
}

void BattleMoveVibrationCursorPad1(void) {
    g_BattleOptionBytes.player2Vibration = BattleStepOptionValue(g_BattleOptionBytes.player2Vibration, 1, BATTLE_STEP_WRAP);
}

void BattleMoveComCursorPad0(void) {
    g_BattleOptionBytes.player1ComControlled = BattleStepOptionValue(g_BattleOptionBytes.player1ComControlled, 1, BATTLE_STEP_WRAP);
}

void BattleMoveComCursorPad1(void) {
    g_BattleOptionBytes.player2ComControlled = BattleStepOptionValue(g_BattleOptionBytes.player2ComControlled, 1, BATTLE_STEP_WRAP);
}

void BattleMoveMatchCountCursor(void) {
    g_BattleOptionBytes.matchCount = BattleStepOptionValue(g_BattleOptionBytes.matchCount, BATTLE_MATCH_COUNT_MAX, BATTLE_STEP_REPEAT);
}

s32 BattleMoveOnOffCursor(void) {
    s32 value = BattleStepOptionValue(g_BattleRubberBandEnabled, 1, BATTLE_STEP_WRAP);

    g_BattleRubberBandEnabled = value;
    return value;
}

void BattleMoveComBehaviorCursor(void) {
    g_BattleOptionBytes.aiBehaviorLevel = BattleStepOptionValue(g_BattleOptionBytes.aiBehaviorLevel, BATTLE_AI_BEHAVIOR_HARD_BATTLE, BATTLE_STEP_WRAP | BATTLE_STEP_REPEAT);
}

void BattleHandleSelectionInputPad0(void) {
    s32 wasSame;

    if (g_BattleCurrentTextPadIndex == 0) {
        if (g_C1ButtonStateNewlyPressed & CTRL_BTN_CROSS) {
            g_BattleSlotConfirmFlags &= ~BATTLE_SLOT_CONFIRM_PLAYER1;
            BattleFreeSlotEntry(0);
            BattlePlaySoundEffectById(BATTLE_SOUND_CANCEL);
        }
    }
    if ((g_BattleSlotConfirmFlags & BATTLE_SLOT_CONFIRM_PLAYER1) == 0) {
        wasSame = (g_BattleCursorIndex0 == g_BattleCursorIndex1);
        do {
            g_BattleCursorIndex0 = BattleStepOptionValue(g_BattleCursorIndex0, g_BattleEntryCount - 1, BATTLE_STEP_WRAP | BATTLE_STEP_REPEAT);
        } while (g_BattleCursorIndex0 == g_BattleCursorIndex1 && (g_BattleButtonState & CTRL_BTN_L2) == 0 && !wasSame);
        if (g_BattleCurrentTextPadIndex == 0) {
            if (g_C1ButtonStateNewlyPressed & CTRL_BTN_CIRCLE) {
                g_BattleSlotConfirmFlags |= BATTLE_SLOT_CONFIRM_PLAYER1;
                BattlePlaySoundEffectById(BATTLE_SOUND_CONFIRM);
                BattleLoadSlotEntry(0, g_BattleEntries[g_BattleCursorIndex0]->typeId);
            }
        }
    }
}

void BattleHandleSelectionInputPad1(void) {
    s32 wasSame;

    if (g_BattleButtonStateNewlyPressed & CTRL_BTN_CROSS) {
        if (g_BattleMode == BATTLE_MODE_VS_PLAYER) {
            g_BattleSlotConfirmFlags &= ~BATTLE_SLOT_CONFIRM_PLAYER2;
        } else {
            g_BattleSlotConfirmFlags = 0;
            BattleFreeSlotEntry(1);
            BattlePlaySoundEffectById(BATTLE_SOUND_CANCEL);
            return;
        }
    }
    if ((g_BattleSlotConfirmFlags & BATTLE_SLOT_CONFIRM_PLAYER2) == 0) {
        wasSame = (g_BattleCursorIndex0 == g_BattleCursorIndex1);
        do {
            g_BattleCursorIndex1 = BattleStepOptionValue(g_BattleCursorIndex1, g_BattleEntryCount - 1, BATTLE_STEP_WRAP | BATTLE_STEP_REPEAT);
        } while (g_BattleCursorIndex0 == g_BattleCursorIndex1 && (g_BattleButtonState & CTRL_BTN_L2) == 0 && !wasSame);
        if (g_BattleButtonStateNewlyPressed & CTRL_BTN_CIRCLE) {
            g_BattleSlotConfirmFlags |= BATTLE_SLOT_CONFIRM_PLAYER2;
            BattlePlaySoundEffectById(BATTLE_SOUND_CONFIRM);
            BattleLoadSlotEntry(1, g_BattleEntries[g_BattleCursorIndex1]->typeId);
        }
    }
}

/* The empty cases spell out sprite ids 4..31: without them cc1 compares the
   special ids one by one instead of emitting the jtbl_ dispatch. */
void BattleReloadSlotEntries(void) {
    u32 entry0;
    u32 entry1;

    entry0 = g_BattleEntries[g_BattleCursorIndex0]->typeId;
    entry1 = g_BattleEntries[g_BattleCursorIndex1]->typeId;
    switch (entry0) {
    case 4:
    case 7:
    case 11:
    case 30:
    case 31:
        entry0 = (entry1 == 0);
        break;
    case 5:
    case 6:
    case 8:
    case 9:
    case 10:
    case 12:
    case 13:
    case 14:
    case 15:
    case 16:
    case 17:
    case 18:
    case 19:
    case 20:
    case 21:
    case 22:
    case 23:
    case 24:
    case 25:
    case 26:
    case 27:
    case 28:
    case 29:
        break;
    }
    BattleLoadSlotEntry(0, entry0);
    switch (entry1) {
    case 4:
    case 7:
    case 11:
    case 30:
    case 31:
        entry1 = entry0 != 1;
        break;
    case 5:
    case 6:
    case 8:
    case 9:
    case 10:
    case 12:
    case 13:
    case 14:
    case 15:
    case 16:
    case 17:
    case 18:
    case 19:
    case 20:
    case 21:
    case 22:
    case 23:
    case 24:
    case 25:
    case 26:
    case 27:
    case 28:
    case 29:
        break;
    }
    BattleLoadSlotEntry(1, entry1);
}

void BattleLoadSelectionTextures(s32 entry0, s32 entry1) {
    u8* pBuf;
    u8* pPixels1;
    BattleFighterPictureRects* pRects;

    pBuf = HeapAlloc(0x2000, 0);
    ArchiveReadFileFromCdSector(ArchiveDecodeSector(BATTLE_ENTRY_FILE_SPRITES) + entry0 * 2, pBuf, 0x1000, 0, 0);
    ArchiveReadFileFromCdSector(ArchiveDecodeSector(BATTLE_ENTRY_FILE_SPRITES) + entry1 * 2, pBuf + 0x1000, 0x1000, 0, 0);
    g_BattleCursorIndex0 = entry0;
    g_BattleCursorIndex1 = entry1;
    g_BattlePrevCursorIndex0 = entry0;
    g_BattlePrevCursorIndex1 = entry1;
    g_BattleSlotConfirmFlags = BATTLE_SLOT_CONFIRM_BOTH;
    ArchiveCdDataSync(0);
    pPixels1 = pBuf + 0x1000;
    pRects = &g_BattleSpriteRects[entry0];
    LoadImage(&pRects->clut, (u_long*)pBuf);
    LoadImage(&pRects->image, (u_long*)(pBuf + 0x100));
    pRects = &g_BattleSpriteRects[entry1];
    LoadImage(&pRects->clut, (u_long*)pPixels1);
    LoadImage(&pRects->image, (u_long*)(pBuf + 0x1100));
    HeapDelayedFree(pBuf, 2);
}

void BattleInitOptionsScreen(s32 mode) {
    BattleFighterPictureRects* pRects;
    s32 i;

    if (g_BattleSpriteArchiveFreed == 0) {
        ArchiveCdDataSync(0);
        pRects = g_BattleSpriteRects;
        for (i = 0; i < BATTLE_SLOT_BIT_COUNT; i++) {
            LoadImage(&pRects->clut, (u_long*)(g_BattleSpriteArchiveBuffer + i * 0x1000));
            LoadImage(&pRects->image, (u_long*)(g_BattleSpriteArchiveBuffer + i * 0x1000 + 0x100));
            pRects++;
        }
        HeapFree(g_BattleSpriteArchiveBuffer);
        g_BattleSpriteArchiveFreed = 1;
    }
    g_BattleMode = mode;
    if (mode == BATTLE_MODE_PRACTICE) {
        g_BattleOptionTextList[0].nextListIndex = BATTLE_TEXT_LIST_MAIN;
    } else {
        g_BattleOptionTextList[0].nextListIndex = BATTLE_TEXT_LIST_MATCH_OPTIONS;
    }
    g_BattleOptionTextList[1].nextListIndex = BATTLE_TEXT_LIST_PLAYER1;
    if (mode == BATTLE_MODE_COM_VS_COM) {
        g_BattleOptionPages[0][0].messageId = 0x27;
        g_BattleOptionPages[1][0].messageId = 0x28;
    } else {
        g_BattleOptionPages[0][0].messageId = 0x25;
        g_BattleOptionPages[1][0].messageId = 0x26;
    }
    BattleSetScreenMode(BATTLE_SCREEN_MODE_FIGHT);
    g_BattleSlotConfirmFlags = 0;
    g_BattleCursor1Offset = 0;
    g_BattleCursor1Step = 0;
    g_BattleCursor0Offset = 0;
    g_BattleCursor0Step = 0;
    g_BattlePrevCursorIndex0 = g_BattleCursorIndex0;
    g_BattlePrevCursorIndex1 = g_BattleCursorIndex1;
    BattleSetCurrentTextList(BATTLE_TEXT_LIST_PLAYER1);
}
