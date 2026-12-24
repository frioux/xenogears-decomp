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

extern u8 g_BattleRubberBandEnabled;

extern s32 g_BattleRoundNumber;
extern s32 g_BattleButtonStatePressRepeat;
extern s32 g_BattleButtonStateNewlyPressed;
extern s32 g_BattleCursorIndex0;
extern s32 g_BattleCursorIndex1;
extern s32 g_BattleSlotConfirmFlags;
extern s32 g_BattlePrevCursorIndex0;
extern s32 g_BattlePrevCursorIndex1;
extern s32 g_BattleEntryCount;
extern s32 g_BattleMode;
extern s32 g_BattleButtonState;
extern s32 g_BattleMotionSpeedScale;
extern s32 g_BattleSpriteArchiveFreed;
extern s32 g_BattleCursor0Step;
extern s32 g_BattleCursor0Offset;
extern s32 g_BattleCursor1Step;
extern s32 g_BattleCursor1Offset;
extern s32 g_BattleSlot0TextColor;
extern s32 g_BattleSlot1TextColor;
extern s32 g_BattleSlotConfirmLatched;

// .data
s32 g_BattleScreenCopyRequest = 0;

char* g_BattleDifficultyNames[3] = {
    "EASY", "NORMAL", "HARD",
};

// Frames per second of each BattleOptionBytes.frameRateLevel.
u8 g_BattleFrameRateTable[12] = {
    30, 20, 15, 12, 10, 6, 5, 4, 3, 2, 1, 0,
};

// BattleOptionBytes.motionSpeedScale of each motionSpeedLevel.
s32 g_BattleMotionSpeedTable[8] = {
    96, 128, 187, 256, 384, 512, 768, 1024,
};

u8* g_BattleAiBehaviorNames[14] = {
    "BYSTANDER", "ON GUARD", "CONTROLLER2", "UP AND AT'EM",
    "SLOWPOKE", "MAGIC FIRER ", "MAGIC JUMPER", "KANGAROO",
    "GIVE CHASE", "RUN AWAY", "BACK DASH", "EASY BATTLE",
    "NORMAL BATTLE", "HARD BATTLE",
};

s32 g_BattleCurrentTextPadIndex = 0;

void BattleSetTextColor(s32 arg);
void BattleStartTextScreen(s32 arg);
void BattleSetScreenMode(s32 mode);
void BattleDrawTextRight(u8* pText);
void BattleSetTextSpriteEntry(s32 entry, s32 mode);
void BattlePlaySoundEffectById(s32 arg);
void BattleLoadSlotEntry(s32 index, s32 value);
void BattleFreeSlotEntry(s32 index);
s32 BattleStepOptionValue(s32 value, s32 max, s32 flags);
void BattleSetCurrentTextList(s32 arg);
void BattleDrawFighterSelection(void* pOt, s32 arg);
void BattleStartTutorial(void);
void BattleReturnToMainLoop(void);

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
    return (u32)g_BattleDifficultyNames[g_BattleOptionBytes.difficultyLevel];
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
    sprintf(buf, "%d", g_BattleOptionBytes.motionSpeedLevel + 1);
    value = g_BattleMotionSpeedTable[g_BattleOptionBytes.motionSpeedLevel];
    g_BattleMotionSpeedScale = value;
    g_BattleOptionBytes.motionSpeedScale = value;
    BattleDrawTextRight(buf);
    BattleSetRowTextColor(pList, 2);
    sprintf(buf, "%dFPS", g_BattleFrameRateTable[g_BattleOptionBytes.frameRateLevel]);
    BattleDrawTextRight(buf);
    BattleSetRowTextColor(pList, 3);
    pText = g_BattleOptionBytes.player1ComControlled != 0 ? "COM" : "USER1";
    BattleDrawTextRight(pText);
    BattleSetRowTextColor(pList, 4);
    pText = g_BattleOptionBytes.player2ComControlled != 0 ? "COM" : "USER2";
    BattleDrawTextRight(pText);
    BattleSetTextColor(0);
}

void BattleDrawOptionRows0To2(BattleTextList* pList) {
    u8 buf[0x8];

    BattleSetTextCursor(pList->frames[0].x0 + pList->frames[0].w - 0xA, pList->y);
    BattleSetTextColor(0);
    BattleDrawTextRight("");
    BattleSetRowTextColor(pList, 1);
    BattleDrawTextRight(g_BattleAiBehaviorNames[g_BattleOptionBytes.aiBehaviorLevel]);
    BattleSetTextSpriteEntry(g_BattleOptionBytes.aiBehaviorLevel + BATTLE_AI_BEHAVIOR_SPRITE_ENTRY_BASE, 1);
    BattleSetRowTextColor(pList, 2);
    sprintf(buf, "%dFPS", g_BattleFrameRateTable[g_BattleOptionBytes.frameRateLevel]);
    BattleDrawTextRight(buf);
    BattleSetTextColor(0);
}

void BattleDrawVibrationOptions(void) {
    s32 tmp[2]; // reproduces the original's unused 8-byte stack slot
    BattleTextList* pList;
    s32 isChoosing;

    BattleSetTextCursor(0xA0, 0x8C);
    pList = &g_BattleTextLists[BATTLE_TEXT_LIST_PLAYER1];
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
        BattleDrawTextCentered((g_BattleOptionBytes.player1Vibration & 1) ? "VIBRATION ON" : "VIBRATION OFF");
        g_BattleTextLists[BATTLE_TEXT_LIST_PLAYER1].pEntries[1].flags &= ~BATTLE_TEXT_ENTRY_DISABLED;
    } else {
        g_BattleTextLists[BATTLE_TEXT_LIST_PLAYER1].pEntries[1].flags |= BATTLE_TEXT_ENTRY_DISABLED;
    }
    BattleSetTextColor(0);
    isChoosing = !(g_BattleSlotConfirmFlags & BATTLE_SLOT_CONFIRM_PLAYER2);
    if (isChoosing && g_BattleSlotConfirmLatched == 0) {
        isChoosing = 0;
    }
    pList = &g_BattleTextLists[BATTLE_TEXT_LIST_PLAYER2];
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
        BattleDrawTextCentered((g_BattleOptionBytes.player2Vibration & 1) ? "VIBRATION ON" : "VIBRATION OFF");
        g_BattleTextLists[BATTLE_TEXT_LIST_PLAYER2].pEntries[1].flags &= ~BATTLE_TEXT_ENTRY_DISABLED;
    } else {
        g_BattleTextLists[BATTLE_TEXT_LIST_PLAYER2].pEntries[1].flags |= BATTLE_TEXT_ENTRY_DISABLED;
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
    BattleDrawTextRight("");
    BattleDrawTextRight("");
    BattleDrawTextRight("");
    BattleDrawTextRight("");
    BattleSetRowTextColor(pList, 4);
    flag = g_BattleOptionBytes.matchCount;
    if (flag != 0) {
        sprintf(buf, "%d", flag);
        pText = buf;
    } else {
        pText = "#";
    }
    BattleDrawTextRight(pText);
    BattleSetRowTextColor(pList, 5);
    BattleDrawTextRight((u8*)g_BattleDifficultyNames[g_BattleOptionBytes.difficultyLevel]);
    BattleSetRowTextColor(pList, 6);
    pText = g_BattleRubberBandEnabled != 0 ? "ON" : "OFF";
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
        g_BattleTextLists[BATTLE_TEXT_LIST_PLAYER1].nextListIndex = BATTLE_TEXT_LIST_MAIN;
    } else {
        g_BattleTextLists[BATTLE_TEXT_LIST_PLAYER1].nextListIndex = BATTLE_TEXT_LIST_MATCH_OPTIONS;
    }
    g_BattleTextLists[BATTLE_TEXT_LIST_PLAYER2].nextListIndex = BATTLE_TEXT_LIST_PLAYER1;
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

// .data

// The rows of the text lists, and the lists (g_BattleTextLists).
BattleTextEntry g_BattleOptionPages[2][2] = {
    {
        {BATTLE_TEXT_ENTRY_AUTO_CALL, 37, {0}, "", (void (*)(void *))BattleHandleSelectionInputPad0, 0},
        {BATTLE_TEXT_ENTRY_AUTO_CALL, 41, {0}, "", (void (*)(void *))BattleMoveVibrationCursorPad0, 0},
    },
    {
        {BATTLE_TEXT_ENTRY_AUTO_CALL, 38, {0}, "", (void (*)(void *))BattleHandleSelectionInputPad1, 0},
        {BATTLE_TEXT_ENTRY_AUTO_CALL, 41, {0}, "", (void (*)(void *))BattleMoveVibrationCursorPad1, 0},
    },
};

BattleTextEntry g_BattleMainRows[5] = {
    {0, 1, {0}, "BONUS BATTLING", (void (*)(void *))BattleSetCurrentTextList, (void*)BATTLE_TEXT_LIST_MATCH_OPTIONS},
    {BATTLE_TEXT_ENTRY_DISABLED, 0, {0}, "", 0, 0},
    {0, 2, {0}, "PRACTICE", (void (*)(void *))BattleInitOptionsScreen, (void*)4},
    {0, 3, {0}, "TUTORIAL", (void (*)(void *))BattleStartTutorial, 0},
    {0, 5, {0}, "EXIT", (void (*)(void *))BattleReturnToMainLoop, 0},
};

BattleTextEntry g_BattleMatchOptionRows[7] = {
    {0, 7, {0}, "PLAYER1 VS COM", (void (*)(void *))BattleInitOptionsScreen, (void*)1},
    {0, 8, {0}, "PLAYER1 VS PLAYER2", (void (*)(void *))BattleInitOptionsScreen, (void*)2},
    {0, 9, {0}, "COM VS COM", (void (*)(void *))BattleInitOptionsScreen, (void*)3},
    {BATTLE_TEXT_ENTRY_DISABLED, 0, {0}, "", 0, 0},
    {BATTLE_TEXT_ENTRY_AUTO_CALL | BATTLE_TEXT_ENTRY_ALIGNED, 10, {0}, "NUM OF MATCHES", (void (*)(void *))BattleMoveMatchCountCursor, 0},
    {BATTLE_TEXT_ENTRY_AUTO_CALL | BATTLE_TEXT_ENTRY_ALIGNED, 11, {0}, "COM LEVEL", (void (*)(void *))BattleMoveDifficultyCursor, 0},
    {BATTLE_TEXT_ENTRY_AUTO_CALL | BATTLE_TEXT_ENTRY_ALIGNED, 12, {0}, "RUBBER BAND", (void (*)(void *))BattleMoveOnOffCursor, 0},
};

BattleTextEntry g_BattlePauseRows[2] = {
    {0, 13, {0}, "CONTINUE BOUT", (void (*)(void *))BattleResumeFromTextWindow, 0},
    {0, 14, {0}, "GIVE UP", (void (*)(void *))BattleSetCurrentTextList, (void*)BATTLE_TEXT_LIST_GIVE_UP},
};

BattleTextEntry g_BattleGameSettingRows[5] = {
    {BATTLE_TEXT_ENTRY_AUTO_CALL, 11, {0}, "GAME LEVEL", (void (*)(void *))BattleMoveDifficultyCursor, 0},
    {BATTLE_TEXT_ENTRY_AUTO_CALL, 19, {0}, "MOTION SPEED", (void (*)(void *))BattleMoveSpeedCursor, 0},
    {BATTLE_TEXT_ENTRY_AUTO_CALL, 20, {0}, "FRAME RATE", (void (*)(void *))BattleMoveFrameRateCursor, 0},
    {BATTLE_TEXT_ENTRY_AUTO_CALL, 35, {0}, "GEAR 1", (void (*)(void *))BattleMoveComCursorPad0, 0},
    {BATTLE_TEXT_ENTRY_AUTO_CALL, 36, {0}, "GEAR 2", (void (*)(void *))BattleMoveComCursorPad1, 0},
};

BattleTextEntry g_BattleGiveUpRows[2] = {
    {0, 42, {0}, "YES", (void (*)(void *))BattleExitOptionsScreen, 0},
    {0, 42, {0}, "NO", (void (*)(void *))BattleSetCurrentTextList, (void*)BATTLE_TEXT_LIST_PAUSE},
};

BattleTextEntry g_BattlePracticePauseRows[4] = {
    {0, 16, {0}, "RETURN TO PRACTICE", (void (*)(void *))BattleResumeFromTextWindow, 0},
    {BATTLE_TEXT_ENTRY_AUTO_CALL, 18, {0}, "AI", (void (*)(void *))BattleMoveComBehaviorCursor, 0},
    {BATTLE_TEXT_ENTRY_AUTO_CALL, 20, {0}, "FRAME RATE", (void (*)(void *))BattleMoveFrameRateCursor, 0},
    {0, 17, {0}, "EXIT PRACTICE MODE", (void (*)(void *))BattleExitOptionsScreen, 0},
};

BattleTextList g_BattleTextLists[BATTLE_TEXT_LIST_COUNT] = {
    // BATTLE_TEXT_LIST_PAUSE
    {0, {0}, g_BattlePauseRows, 2, BATTLE_TEXT_LIST_PAUSE, 0},
    // BATTLE_TEXT_LIST_GAME_SETTINGS
    {32, {0}, g_BattleGameSettingRows, 5, BATTLE_TEXT_LIST_PAUSE, (void (*)(void *))BattleDrawOptionRows0To4},
    // BATTLE_TEXT_LIST_GIVE_UP
    {0, {0}, g_BattleGiveUpRows, 2, BATTLE_TEXT_LIST_PAUSE, 0},
    // BATTLE_TEXT_LIST_MAIN
    {0, {0}, g_BattleMainRows, 5, BATTLE_TEXT_LIST_MAIN, 0},
    // BATTLE_TEXT_LIST_MATCH_OPTIONS
    {0, {0}, g_BattleMatchOptionRows, 7, BATTLE_TEXT_LIST_MAIN, (void (*)(void *))BattleDrawOptionRows4To6},
    // BATTLE_TEXT_LIST_PLAYER1
    {0, {0}, g_BattleOptionPages[0], 2, BATTLE_TEXT_LIST_MAIN, 0},
    // BATTLE_TEXT_LIST_PLAYER2
    {0, {0}, g_BattleOptionPages[1], 2, BATTLE_TEXT_LIST_MAIN, 0},
    // BATTLE_TEXT_LIST_PRACTICE_PAUSE
    {1, {0}, g_BattlePracticePauseRows, 4, BATTLE_TEXT_LIST_PRACTICE_PAUSE, (void (*)(void *))BattleDrawOptionRows0To2},
};
