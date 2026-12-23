#ifndef _XENO_BATTLING_TEXT_H
#define _XENO_BATTLING_TEXT_H

#include "common.h"
#include "psyq/libgpu.h"
#include "system/string.h"

#define BATTLE_TEXT_ENTRY_DISABLED 0x4 // the cursor steps over the row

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

extern BattleTextList g_BattleTextLists[8];
extern BattleTextList g_BattleDefaultTextList[]; // g_BattleTextLists[3]
extern BattleTextList g_BattleOptionTextList[];  // g_BattleTextLists[5] and [6], one per side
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

#endif
