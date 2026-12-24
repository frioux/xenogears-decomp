#ifndef _XENO_BATTLING_MODE_H
#define _XENO_BATTLING_MODE_H

// g_BattleMode: who plays. The first four are the main menu's rows.
#define BATTLE_MODE_NONE 0 // at the menu
#define BATTLE_MODE_VS_COM 1
#define BATTLE_MODE_VS_PLAYER 2
#define BATTLE_MODE_COM_VS_COM 3
#define BATTLE_MODE_PRACTICE 4
#define BATTLE_MODE_TUTORIAL 5
#define BATTLE_MODE_DEMO 6 // the two COM sides that play once the menu has been idle

// g_BattleRequestedMode, which the field script sets before it starts the battle.
#define BATTLE_REQUEST_VS_COM 0
#define BATTLE_REQUEST_PRACTICE 1
#define BATTLE_REQUEST_TUTORIAL 2

// g_BattleScreenMode (BattleSetScreenMode): what BattleMain runs for the frame.
#define BATTLE_SCREEN_MODE_NONE (-1)
#define BATTLE_SCREEN_MODE_TEXT_WINDOW 0
#define BATTLE_SCREEN_MODE_FIGHT 1
#define BATTLE_SCREEN_MODE_ROUND_END 2 // another round, the winner screen or out
#define BATTLE_SCREEN_MODE_TILE_BLACK 3 // leaves the battle or returns to the menu
#define BATTLE_SCREEN_MODE_START_REPLAY 4
#define BATTLE_SCREEN_MODE_DEMO 5
#define BATTLE_SCREEN_MODE_INIT_SCENE 6 // the winner's statistics
#define BATTLE_SCREEN_MODE_TUTORIAL 7
#define BATTLE_SCREEN_MODE_RESTORE_POSITIONS 8 // the result screen

// g_BattleResultSide: how the round ended.
#define BATTLE_RESULT_PLAYER1_WIN 0
#define BATTLE_RESULT_PLAYER2_WIN 1
#define BATTLE_RESULT_DRAW 2

#endif
