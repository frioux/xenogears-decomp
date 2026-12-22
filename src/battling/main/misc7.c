#include "common.h"
#include "system/memory.h"
#include "system/archive.h"
#include "psyq/libgpu.h"
#include "system/controller.h"
#include "battle/actor.h"
#include "battling/actor.h"

/* The battle text-list record drawn by this unit. main/misc8.c carries the full
   definition (BattleTextEntry/BattleTextFrame/BattleTextList); this is the view
   of the fields the option screen touches, with the frame coordinates s16
   because retail reads them with `lh`. Owed a shared header. */
typedef struct {
    /* 0x0 */ u8 flags;
    /* 0x1 */ u8 unk1[0x13];
} BattleTextEntry; // Size: 0x14

typedef struct {
    /* 0x0 */ u8 unk0[8];
    /* 0x8 */ s16 x;
    /* 0xA */ s16 y;
    /* 0xC */ s16 w;
    /* 0xE */ u16 h;
} BattleTextFrame; // Size: 0x10

typedef struct {
    /* 0x00 */ u8 extraWidth;
    /* 0x01 */ u8 unk1[3];
    /* 0x04 */ BattleTextEntry* pEntries;
    /* 0x08 */ s16 count;
    /* 0x0A */ s16 nextListIndex;
    /* 0x0C */ u8 unkC[6];
    /* 0x12 */ s16 row;
    /* 0x14 */ s16 y;
    /* 0x16 */ u8 unk16[6];
    /* 0x1C */ BattleTextFrame frames[2]; /* current, saved */
} BattleTextList; // Size: 0x3C

/* One row of the option screen's text list: a text pointer and the handler
   that reacts to the row, plus the text sprite id shown beside it. Two rows
   per page; the pages themselves are data, at g_BattleOptionPages. */
typedef struct {
    /* 0x00 */ u8 flags;
    /* 0x01 */ u8 messageId;
    /* 0x02 */ s16 pad2;
    /* 0x04 */ u8* pText;
    /* 0x08 */ void (*pHandler)(void);
    /* 0x0C */ u32 pCallbackArg;
    /* 0x10 */ u32 unk10;
} BattleOptionRow; // Size: 0x14

typedef struct {
    /* 0x00 */ BattleOptionRow rows[2];
} BattleOptionPage; // Size: 0x28

extern BattleOptionPage g_BattleOptionPages[];

/* The nine flag bytes below are declared as open arrays on purpose: -G8
   classifies a 1-byte extern as small data, which makes its address one
   gp-relative insn, so gcc rematerialises it at each use instead of holding
   it in a saved register across the call the way the original does. */
extern u8 g_BattleDifficultyLevel[];
extern u8 g_BattleFrameRateLevel[];
extern u8 g_BattleMotionSpeedLevel[];
extern u8 g_BattlePlayer1Vibration[];
extern u8 g_BattlePlayer2Vibration[];
extern u8 g_BattlePlayer1ComControlled[];
extern u8 g_BattlePlayer2ComControlled[];
extern u8 g_BattleMatchCount[];
extern u8 g_BattleAiBehaviorLevel[];
extern u32 g_BattleDifficultyNames[];
extern s32* g_BattleCurrentTextList;
extern u8 g_BattleRubberBandEnabled;
extern s32 g_BattleScreenCopyRequest;
/* The actor, down to the one field this unit writes. */
typedef struct {
    /* 0x00 */ u8 pad0[0xD4];
    /* 0xD4 */ ActorStateBits stateFlags;
} Misc7Actor;

extern Misc7Actor g_BattleActor0;
extern Misc7Actor g_BattleActor1;
extern s32 g_BattleRoundNumber;
extern u8* g_BattleAiBehaviorNames[];
extern u8 g_BattleFrameRateTable[];
extern u8 g_StrEmpty[];
extern char g_StrFpsFormat[];
extern s32 g_BattleButtonStatePressedOnce;
extern s32 g_BattleButtonStateReleased;
extern u8* g_BattleSpriteRects;
extern s32 g_BattleCursorIndex0;
extern s32 g_BattleCursorIndex1;
extern s32 g_BattleSlotConfirmFlags;
extern s32 g_BattlePrevCursorIndex0;
extern s32 g_BattlePrevCursorIndex1;
extern s32 g_BattleCurrentTextPadIndex;
extern s32 g_BattleEntryCount;
extern s32 g_BattleMode;
extern s32 g_BattleButtonState;
extern s32** g_BattleEntries;
extern u8 g_StrIntFormat[];
extern u8 g_StrNumberPlaceholder[];
extern u8 g_StrOn[];
extern u8 g_StrOff[];
extern u8 g_StrCom[];
extern u8 g_StrUser1[];
extern u8 g_StrUser2[];
extern s32 g_BattleMotionSpeedTable[];
extern s32 g_BattleMotionSpeedScale;
extern u16 g_BattleMotionSpeedScaleOption[];
extern u8* g_BattleSpriteArchiveBuffer;
extern s32 g_BattleSpriteArchiveFreed;
extern s32 g_BattleCursor0Step;
extern s32 g_BattleCursor0Offset;
extern s32 g_BattleCursor1Step;
extern s32 g_BattleCursor1Offset;
extern BattleTextList g_BattleOptionTextList[];
/* Three fields of the option pages keep their own symbol because retail forms
   each address with a fresh lui/%lo: naming them off the pList base makes gcc
   use the base register instead and BattleDrawVibrationOptions comes out 16
   bytes short (588 against retail's 604). g_BattleOptionTextList0Entries/g_BattleOptionTextList1Entries are
   g_BattleOptionTextList[0]/[1].pEntries, g_BattleOptionTextList0NextListIndex is page 0's
   nextListIndex (its `[0]` spelling emits an extra `la`). */
extern s16 g_BattleOptionTextList0NextListIndex;
extern BattleTextEntry* g_BattleOptionTextList0Entries;
extern BattleTextEntry* g_BattleOptionTextList1Entries;
extern s32 g_BattleSlot0TextColor;
extern s32 g_BattleSlot1TextColor;
extern s32 g_BattleSlotConfirmLatched;
extern s32 g_BattleRootOrderingTable;
extern u8 g_StrVibrationOn[];
extern u8 g_StrVibrationOff[];

void BattleSetTextColor(s32 arg);
void BattleClearTextSpriteEntries(void);
void BattleStartTextScreen(s32 arg);
void BattleSetScreenMode(s32 mode);
void BattleSetTextCursor(s32 a, s32 b);
void BattleDrawTextRight(u8* pText);
void BattleSetTextSpriteEntry(s32 entry, s32 mode);
void BattlePlaySoundEffectById(s32 arg);
void ArchiveCdDataSync(int mode);
void BattleLoadSlotEntry(s32 index, s32 value);
void BattleFreeSlotEntry(s32 index);
s32 ArchiveReadFileFromCdSector(s32 sector, void* pDestBuffer, s32 fileSize, s32 arg3, u32 flags);
s32 BattleStepOptionValue(s32 value, s32 max, s32 flags);
void BattleSetCurrentTextList(s32 arg);
void BattleDrawTextCentered(u8* pText);
void BattleDrawFighterSelection(void* pOt, s32 arg);
extern int ControllerGetType(int controllerIndex);

// Sets both combatants' previous mode to 3, so the next frame restarts the current mode's
// effects and sound.
void BattleResumeFromTextWindow(void) {
    s32 tmp[2]; // reproduces the original's unused 8-byte stack slot

    g_BattleScreenCopyRequest = 1;
    BattleSetScreenMode(1);
    g_BattleCurrentTextList = 0;
    BattleClearTextSpriteEntries();
    g_BattleActor1.stateFlags.prevMode = 3;
    g_BattleActor0.stateFlags.prevMode = 3;
}

void BattleResetTextListState(void) {
    s32 tmp[2]; // reproduces the original's unused 8-byte stack slot

    BattleSetScreenMode(1);
    g_BattleCurrentTextList = 0;
    BattleClearTextSpriteEntries();
}

void BattleExitOptionsScreen(void) {
    s32 mode;
    s32 current;

    BattleStartTextScreen(0);
    if (g_BattleMatchCount[0] != 0) {
        mode = 3;
    } else {
        current = g_BattleRoundNumber;
        if (current == 1) {
            mode = 3;
        } else {
            g_BattleRoundNumber = current - 1;
            mode = 6;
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
    return g_BattleDifficultyNames[g_BattleDifficultyLevel[0]];
}

void BattleDrawOptionRows0To4(BattleTextList* pList) {
    u8 buf[0x8];
    u8* pText;
    s32 value;

    BattleSetTextCursor(pList->frames[0].x + pList->frames[0].w - 0xA, pList->y);
    BattleSetTextColor(0);
    BattleSetRowTextColor(pList, 0);
    BattleDrawTextRight((u8*)BattleGetDifficultyText());
    BattleSetRowTextColor(pList, 1);
    Sprintf(buf, g_StrIntFormat, g_BattleMotionSpeedLevel[0] + 1);
    value = g_BattleMotionSpeedTable[g_BattleMotionSpeedLevel[0]];
    g_BattleMotionSpeedScale = value;
    g_BattleMotionSpeedScaleOption[0] = value;
    BattleDrawTextRight(buf);
    BattleSetRowTextColor(pList, 2);
    Sprintf(buf, g_StrFpsFormat, g_BattleFrameRateTable[g_BattleFrameRateLevel[0]]);
    BattleDrawTextRight(buf);
    BattleSetRowTextColor(pList, 3);
    pText = g_StrUser1;
    if (g_BattlePlayer1ComControlled[0] != 0) {
        pText = g_StrCom;
    }
    BattleDrawTextRight(pText);
    BattleSetRowTextColor(pList, 4);
    pText = g_StrUser2;
    if (g_BattlePlayer2ComControlled[0] != 0) {
        pText = g_StrCom;
    }
    BattleDrawTextRight(pText);
    BattleSetTextColor(0);
}

void BattleDrawOptionRows0To2(BattleTextList* pList) {
    u8 buf[0x8];

    BattleSetTextCursor(pList->frames[0].x + pList->frames[0].w - 0xA, pList->y);
    BattleSetTextColor(0);
    BattleDrawTextRight(g_StrEmpty);
    BattleSetRowTextColor(pList, 1);
    BattleDrawTextRight(g_BattleAiBehaviorNames[g_BattleAiBehaviorLevel[0]]);
    BattleSetTextSpriteEntry(g_BattleAiBehaviorLevel[0] + 0x15, 1);
    BattleSetRowTextColor(pList, 2);
    Sprintf(buf, g_StrFpsFormat, g_BattleFrameRateTable[g_BattleFrameRateLevel[0]]);
    BattleDrawTextRight(buf);
    BattleSetTextColor(0);
}

void BattleDrawVibrationOptions(void) {
    s32 tmp[2]; // reproduces the original's unused 8-byte stack slot
    BattleTextList* pList;
    s32 isChoosing;

    BattleSetTextCursor(0xA0, 0x8C);
    pList = &g_BattleOptionTextList[0];
    isChoosing = !(g_BattleSlotConfirmFlags & 1);
    if (isChoosing && pList->row == 0) {
        g_BattleSlot0TextColor = 1;
    } else {
        g_BattleSlot0TextColor = 0;
    }
    BattleSetTextCursor(0x50, 0x8C);
    if (ControllerGetType(0) == 4 && g_BattlePlayer1ComControlled[0] == 0) {
        if (isChoosing) {
            BattleSetRowTextColor(pList, 1);
        }
        BattleDrawTextCentered((g_BattlePlayer1Vibration[0] & 1) ? g_StrVibrationOn : g_StrVibrationOff);
        g_BattleOptionTextList0Entries[1].flags &= ~4;
    } else {
        g_BattleOptionTextList0Entries[1].flags |= 4;
    }
    BattleSetTextColor(0);
    isChoosing = !(g_BattleSlotConfirmFlags & 2);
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
    if (ControllerGetType(1) == 4 && g_BattlePlayer2ComControlled[0] == 0) {
        if (isChoosing) {
            BattleSetRowTextColor(pList, 1);
        }
        BattleDrawTextCentered((g_BattlePlayer2Vibration[0] & 1) ? g_StrVibrationOn : g_StrVibrationOff);
        g_BattleOptionTextList1Entries[1].flags &= ~4;
    } else {
        g_BattleOptionTextList1Entries[1].flags |= 4;
    }
    BattleSetTextColor(0);
    BattleDrawFighterSelection(g_BattleRootOrderingTable, 1);
}

void BattleDrawOptionRows4To6(BattleTextList* pList) {
    u8 buf[0x10];
    u8* pText;
    u8 flag;

    BattleSetTextColor(0);
    BattleSetTextCursor(pList->frames[0].x + pList->frames[0].w - 0xA, pList->y);
    BattleDrawTextRight(g_StrEmpty);
    BattleDrawTextRight(g_StrEmpty);
    BattleDrawTextRight(g_StrEmpty);
    BattleDrawTextRight(g_StrEmpty);
    BattleSetRowTextColor(pList, 4);
    flag = g_BattleMatchCount[0];
    if (flag != 0) {
        Sprintf(buf, g_StrIntFormat, flag);
        pText = buf;
    } else {
        pText = g_StrNumberPlaceholder;
    }
    BattleDrawTextRight(pText);
    BattleSetRowTextColor(pList, 5);
    BattleDrawTextRight((u8*)g_BattleDifficultyNames[g_BattleDifficultyLevel[0]]);
    BattleSetRowTextColor(pList, 6);
    pText = g_StrOff;
    if (g_BattleRubberBandEnabled != 0) {
        pText = g_StrOn;
    }
    BattleDrawTextRight(pText);
    BattleSetTextColor(0);
}

s32 BattleStepOptionValue(s32 value, s32 max, s32 flags) {
    s32 step = 1;
    s32 moved;
    s32 buttons;

    if (flags & 4) {
        step = -1;
    }
    moved = 0;
    if (flags & 2) {
        buttons = g_BattleButtonStatePressedOnce;
    } else {
        buttons = g_BattleButtonStateReleased;
    }
    if (buttons & 0x2000) {
        value += step;
    }
    if (buttons & 0x8000) {
        value -= step;
    }
    if (buttons & 0xA000) {
        moved = 1;
    }
    if (flags & 1) {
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
        BattlePlaySoundEffectById(0x20);
    }
    return value;
}

void BattleMoveDifficultyCursor(void) {
    g_BattleDifficultyLevel[0] = BattleStepOptionValue(g_BattleDifficultyLevel[0], 2, 0);
}

void BattleMoveSpeedCursor(void) {
    g_BattleMotionSpeedLevel[0] = BattleStepOptionValue(g_BattleMotionSpeedLevel[0], 7, 2);
}

void BattleMoveFrameRateCursor(void) {
    g_BattleFrameRateLevel[0] = BattleStepOptionValue(g_BattleFrameRateLevel[0], 4, 2);
}

void BattleMoveVibrationCursorPad0(void) {
    g_BattlePlayer1Vibration[0] = BattleStepOptionValue(g_BattlePlayer1Vibration[0], 1, 1);
}

void BattleMoveVibrationCursorPad1(void) {
    g_BattlePlayer2Vibration[0] = BattleStepOptionValue(g_BattlePlayer2Vibration[0], 1, 1);
}

void BattleMoveComCursorPad0(void) {
    g_BattlePlayer1ComControlled[0] = BattleStepOptionValue(g_BattlePlayer1ComControlled[0], 1, 1);
}

void BattleMoveComCursorPad1(void) {
    g_BattlePlayer2ComControlled[0] = BattleStepOptionValue(g_BattlePlayer2ComControlled[0], 1, 1);
}

void BattleMoveMatchCountCursor(void) {
    g_BattleMatchCount[0] = BattleStepOptionValue(g_BattleMatchCount[0], 3, 2);
}

s32 BattleMoveOnOffCursor(void) {
    s32 value = BattleStepOptionValue(g_BattleRubberBandEnabled, 1, 1);

    g_BattleRubberBandEnabled = value;
    return value;
}

void BattleMoveComBehaviorCursor(void) {
    g_BattleAiBehaviorLevel[0] = BattleStepOptionValue(g_BattleAiBehaviorLevel[0], 0xD, 3);
}

void BattleHandleSelectionInputPad0(void) {
    s32 wasSame;

    if (g_BattleCurrentTextPadIndex == 0) {
        if (g_C1ButtonStateReleased & 0x40) {
            g_BattleSlotConfirmFlags &= -2;
            BattleFreeSlotEntry(0);
            BattlePlaySoundEffectById(0x22);
        }
    }
    if ((g_BattleSlotConfirmFlags & 1) == 0) {
        wasSame = (g_BattleCursorIndex0 == g_BattleCursorIndex1);
        do {
            g_BattleCursorIndex0 = BattleStepOptionValue(g_BattleCursorIndex0, g_BattleEntryCount - 1, 3);
        } while (g_BattleCursorIndex0 == g_BattleCursorIndex1 && (g_BattleButtonState & 1) == 0 && !wasSame);
        if (g_BattleCurrentTextPadIndex == 0) {
            if (g_C1ButtonStateReleased & 0x20) {
                g_BattleSlotConfirmFlags |= 1;
                BattlePlaySoundEffectById(0x21);
                BattleLoadSlotEntry(0, *g_BattleEntries[g_BattleCursorIndex0]);
            }
        }
    }
}

void BattleHandleSelectionInputPad1(void) {
    s32 wasSame;

    if (g_BattleButtonStateReleased & 0x40) {
        if (g_BattleMode == 2) {
            g_BattleSlotConfirmFlags &= -3;
        } else {
            g_BattleSlotConfirmFlags = 0;
            BattleFreeSlotEntry(1);
            BattlePlaySoundEffectById(0x22);
            return;
        }
    }
    if ((g_BattleSlotConfirmFlags & 2) == 0) {
        wasSame = (g_BattleCursorIndex0 == g_BattleCursorIndex1);
        do {
            g_BattleCursorIndex1 = BattleStepOptionValue(g_BattleCursorIndex1, g_BattleEntryCount - 1, 3);
        } while (g_BattleCursorIndex0 == g_BattleCursorIndex1 && (g_BattleButtonState & 1) == 0 && !wasSame);
        if (g_BattleButtonStateReleased & 0x20) {
            g_BattleSlotConfirmFlags |= 2;
            BattlePlaySoundEffectById(0x21);
            BattleLoadSlotEntry(1, *g_BattleEntries[g_BattleCursorIndex1]);
        }
    }
}

/* The empty cases spell out sprite ids 4..31: without them cc1 compares the
   special ids one by one instead of emitting the jtbl_ dispatch. */
void BattleReloadSlotEntries(void) {
    u32 entry0;
    u32 entry1;

    entry0 = g_BattleEntries[g_BattleCursorIndex0][0];
    entry1 = g_BattleEntries[g_BattleCursorIndex1][0];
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
    u8* pRects;

    pBuf = HeapAlloc(0x2000, 0);
    ArchiveReadFileFromCdSector(ArchiveDecodeSector(6) + entry0 * 2, pBuf, 0x1000, 0, 0);
    ArchiveReadFileFromCdSector(ArchiveDecodeSector(6) + entry1 * 2, pBuf + 0x1000, 0x1000, 0, 0);
    g_BattleCursorIndex0 = entry0;
    g_BattleCursorIndex1 = entry1;
    g_BattlePrevCursorIndex0 = entry0;
    g_BattlePrevCursorIndex1 = entry1;
    g_BattleSlotConfirmFlags = 3;
    ArchiveCdDataSync(0);
    pPixels1 = pBuf + 0x1000;
    pRects = g_BattleSpriteRects + entry0 * 0x14;
    LoadImage((RECT*)pRects, (u_long*)pBuf);
    LoadImage((RECT*)(pRects + 8), (u_long*)(pBuf + 0x100));
    pRects = g_BattleSpriteRects + entry1 * 0x14;
    LoadImage((RECT*)pRects, (u_long*)pPixels1);
    LoadImage((RECT*)(pRects + 8), (u_long*)(pBuf + 0x1100));
    HeapDelayedFree(pBuf, 2);
}

void BattleInitOptionsScreen(s32 mode) {
    u8* pRects;
    s32 i;

    if (g_BattleSpriteArchiveFreed == 0) {
        ArchiveCdDataSync(0);
        pRects = g_BattleSpriteRects;
        for (i = 0; i < BATTLE_SLOT_BIT_COUNT; i++) {
            LoadImage((RECT*)pRects, (u_long*)(g_BattleSpriteArchiveBuffer + i * 0x1000));
            LoadImage((RECT*)(pRects + 8), (u_long*)(g_BattleSpriteArchiveBuffer + i * 0x1000 + 0x100));
            pRects += 0x14;
        }
        HeapFree(g_BattleSpriteArchiveBuffer);
        g_BattleSpriteArchiveFreed = 1;
    }
    g_BattleMode = mode;
    g_BattleOptionTextList0NextListIndex = (mode == 4) ? 3 : 4;
    g_BattleOptionTextList[1].nextListIndex = 5;
    if (mode == 3) {
        g_BattleOptionPages[0].rows[0].messageId = 0x27;
        g_BattleOptionPages[1].rows[0].messageId = 0x28;
    } else {
        g_BattleOptionPages[0].rows[0].messageId = 0x25;
        g_BattleOptionPages[1].rows[0].messageId = 0x26;
    }
    BattleSetScreenMode(1);
    g_BattleSlotConfirmFlags = 0;
    g_BattleCursor1Offset = 0;
    g_BattleCursor1Step = 0;
    g_BattleCursor0Offset = 0;
    g_BattleCursor0Step = 0;
    g_BattlePrevCursorIndex0 = g_BattleCursorIndex0;
    g_BattlePrevCursorIndex1 = g_BattleCursorIndex1;
    BattleSetCurrentTextList(5);
}
