#ifndef _XENO_BATTLING_TEXT_H
#define _XENO_BATTLING_TEXT_H

#include "common.h"
#include "psyq/libgpu.h"
#include "system/string.h"

// BattleTextEntry.flags
#define BATTLE_TEXT_ENTRY_AUTO_CALL 0x1 // pCallback runs every frame the row is selected, without CIRCLE
#define BATTLE_TEXT_ENTRY_ALIGNED 0x2 // the row is drawn at the offset of the list's widest row
#define BATTLE_TEXT_ENTRY_DISABLED 0x4 // the cursor steps over the row

// Indices into g_BattleTextLists (BattleSetCurrentTextList, BattleTextList.nextListIndex).
#define BATTLE_TEXT_LIST_PAUSE 0
#define BATTLE_TEXT_LIST_GAME_SETTINGS 1
#define BATTLE_TEXT_LIST_GIVE_UP 2
#define BATTLE_TEXT_LIST_MAIN 3
#define BATTLE_TEXT_LIST_MATCH_OPTIONS 4
#define BATTLE_TEXT_LIST_PLAYER1 5
#define BATTLE_TEXT_LIST_PLAYER2 6
#define BATTLE_TEXT_LIST_PRACTICE_PAUSE 7
#define BATTLE_TEXT_LIST_COUNT 8
#define BATTLE_TEXT_LIST_PREVIOUS 0xFF // BattleSetCurrentTextList goes back

// BattleStartTextScreen: which menu opens over the fight; any other value opens none.
#define BATTLE_TEXT_SCREEN_NONE 0
#define BATTLE_TEXT_SCREEN_PAUSE 1
#define BATTLE_TEXT_SCREEN_PRACTICE_PAUSE 2

// g_BattleSlotConfirmFlags: which players have picked their fighter.
#define BATTLE_SLOT_CONFIRM_PLAYER1 0x1
#define BATTLE_SLOT_CONFIRM_PLAYER2 0x2
#define BATTLE_SLOT_CONFIRM_BOTH 0x3
// The file of ARCHIVE_DIR_BATTLE_ENTRIES holding the menus' and the select screen's images.
#define BATTLE_ENTRY_FILE_SPRITES 6

// Sound ids of the menus (BattlePlaySoundEffectById).
#define BATTLE_SOUND_CURSOR 0x1E
#define BATTLE_SOUND_OPEN_MENU 0x1F
#define BATTLE_SOUND_CHANGE_VALUE 0x20
#define BATTLE_SOUND_CONFIRM 0x21
#define BATTLE_SOUND_CANCEL 0x22
#define BATTLE_SOUND_BUZZER 0x24

// One row of a text list.
typedef struct {
    /* 0x00 */ u8 flags;
    /* 0x01 */ u8 messageId; // the text shown at the bottom of the screen while the row is selected
    /* 0x02 */ u8 pad2[2];
    /* 0x04 */ u8* pData;
    /* 0x08 */ void (*pCallback)(void* p);
    /* 0x0C */ void* pCallbackArg;
    /* 0x10 */ u8 pad10[2];
    /* 0x12 */ s16 xOffset;
} BattleTextEntry; // Size: 0x14

// A menu of the battle: its rows, and the box they are drawn in.
typedef struct {
    /* 0x00 */ u8 extraWidth;
    /* 0x01 */ u8 pad1[3];
    /* 0x04 */ BattleTextEntry* pEntries;
    /* 0x08 */ s16 count;
    /* 0x0A */ s16 nextListIndex;
    /* 0x0C */ void (*pCallback)(void* p);
    /* 0x10 */ u8 pad10[2];
    /* 0x12 */ s16 row;
    /* 0x14 */ s16 y;
    /* 0x16 */ u16 x;
    /* 0x18 */ u8 pad18[4];
    /* 0x1C */ TILE frames[2]; // one per draw buffer
} BattleTextList; // Size: 0x3C

extern BattleTextList g_BattleTextLists[BATTLE_TEXT_LIST_COUNT];
extern BattleTextEntry g_BattleOptionPages[2][2]; // the rows of the two player lists
extern BattleTextList* g_BattleCurrentTextList;
extern BattleTextList* g_BattlePrevTextList;

// The windows the tutorial and the battle script write their text into.
extern SystemString g_BattleTutorialWindow;
extern SystemString g_BattleMessageWindow;

extern void BattleSetRowTextColor(BattleTextList* pList, s32 row);

extern u32 BattleGetDifficultyText(void);

extern void BattleDrawTextPrims(u8 *pOt);
extern u8* g_BattleMessageStringTable;
extern u8* g_BattleSpriteArchiveBuffer;

extern void BattleFreeScreenBuffer(s32 forgetOnly);

extern void BattleSetTextCursor(s32 x, s32 y);

#endif
