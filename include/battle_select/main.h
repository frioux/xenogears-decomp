#ifndef BATTLE_SELECT_MAIN_H
#define BATTLE_SELECT_MAIN_H

#include "common.h"
#include "battle/state.h"

// The picker's table of values: the scene, three party members, their gear modes and the event.
#define BATTLE_SELECT_ROW_SCENE 0
#define BATTLE_SELECT_ROW_PARTY 1
#define BATTLE_SELECT_ROW_GEAR 2
#define BATTLE_SELECT_ROW_EVENT 3
#define BATTLE_SELECT_ROW_COUNT 4
#define BATTLE_SELECT_COLUMN_COUNT 3

// Gear modes: on foot, the character's usual gear, or the alternate one.
#define BATTLE_SELECT_GEAR_OFF 0
#define BATTLE_SELECT_GEAR_NORMAL 1
#define BATTLE_SELECT_GEAR_ALTERNATE 2

#define BATTLE_SELECT_SCENE_COUNT 16
// Party rows step through eleven characters and the empty slot after them.
#define BATTLE_SELECT_CHARACTER_NONE 11
#define BATTLE_SELECT_CHARACTER_COUNT (BATTLE_SELECT_CHARACTER_NONE + 1)
#define BATTLE_SELECT_EVENT_COUNT 0x100
#define BATTLE_SELECT_EVENT_STEP 10
// Event values from here up pick one of the three event files ahead of the numbered ones.
#define BATTLE_SELECT_EVENT_SPECIAL 0xFD

extern char* g_BattleSelectRowLabels[BATTLE_SELECT_ROW_COUNT];
extern char* g_BattleSelectCharacterNames[BATTLE_SELECT_CHARACTER_COUNT];
extern u8 g_BattleSelectNormalGearIds[]; // by character id
extern u8 g_BattleSelectAlternateGearIds[];
extern s32 g_BattleSelectValues[BATTLE_SELECT_ROW_COUNT][BATTLE_SELECT_COLUMN_COUNT];
extern u8 g_BattleSelectCells[BATTLE_SELECT_ROW_COUNT][BATTLE_SELECT_COLUMN_COUNT]; // 0: the cursor skips it
extern void* g_BattleSelectSoundBank;

// g_BattleMenuEvent ids for the two keys without a BATTLE_MENU_EVENT_* in battle's headers
// (battle/main/misc14 posts them).
#define BATTLE_MENU_EVENT_SELECT 0xD
#define BATTLE_MENU_EVENT_START 0xE

// g_BattleStateWork.buffers and .pBuffer (battle/state.h). This overlay is linked against the
// members' own addresses, the only ones its code refers to.
extern BattleFrameBuffer g_BattleFrameBuffers[2];
extern BattleFrameBuffer* g_BattleDrawBuffer;

// The battle program's, which stays loaded under this overlay.
extern void BattlePollMenuEvent(s32 unused);
extern void BattleSetArchive20Entry2(void);
extern void BattleInitItemInventoryAndConditionMasks(void);

#endif
