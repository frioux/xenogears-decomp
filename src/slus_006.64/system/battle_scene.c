#include "common.h"
#include "main/game.h"
#include "system/menu.h"
#include "system/archive.h"
#include "psyq/libgpu.h"
#include "psyq/libcd.h"
#include "system/kernel.h"
#include "main/main.h"
#include "system/font.h"
#include "system/graphics.h"
#include "battle/state.h"
#include "system/memory_map.h"
#include "system/memory.h"

extern void SystemSetDrawEnvBackgroundColor(DRAWENV* pDrawEnv);

extern u8 g_BattleExitPlaysMovie;
extern void BattleRunScene(void); // the battle overlay's
extern void SystemInitializeDisplayEnvironments(void);

void GameSetUpDisplayAndChangeState(void) {
    int gameState;

    g_DebugPageIndex = 1;
    ArchiveCdDataSync(0);
    ArchiveSetIndex(ARCHIVE_DIR_BATTLE, 0);

    if (*g_DebuggerState != -1) {
        FontSetExternalBuffer((void*)DEBUG_FONT_BUFFER_ADDR);
        FontLoadFont(0x10, 0x10, 0x140, 0x100, 0x3E8, 0, 0x340, 0, 0x340, 0x20, 0);
    }

    SystemInitializeDisplayEnvironments();
    BattleRunScene();

    if (g_BattleExitState == BATTLE_EXIT_WON || g_BattleExitState == BATTLE_EXIT_ESCAPED || g_BattleExitState == 0x21) {
        if (g_BattleExitPlaysMovie != 0) {
            gameState = GAME_STATE_MOVIE;
        } else if (g_GameResumeScene == 0) {
            if ((g_GameState.mapNum & 0x7FF) < WORLD_MAP_FIRST_MAP_NUM) {
                gameState = GAME_STATE_FIELD;
            } else {
                gameState = GAME_STATE_WORLD_MAP;
            }
        } else {
            gameState = GAME_STATE_BATTLE;
        }
        ChangeGameState(gameState);
    } else if (g_BattleExitState == BATTLE_EXIT_LOST) {
        GamePartySignalReinitialize();
        g_GameState.mapNum = 0x1EA;
        g_GameState.entryAngle = 0;
        g_GameState.worldMapAreaIndex = 0;
        g_GameState.nextMapFlags = 0;
        ChangeGameState(GAME_STATE_FIELD);
    }

    if (g_GameResumeScene == 0) {
        g_GameEncounterLoadPending = 1;
    }

    MainLoop(0);
}

extern DISPENV g_BattleDispEnv;

void SystemInitializeDisplayEnvironments(void) {
    u8* pEnv;
    DRAWENV* pDrawEnv;

    ResetGraph(1);
    ArchiveNoOp(0x300, 0);
    ArchiveNoOp(ArchiveNoOp(8, 0x10, 0x140, 0xF0, 0, 0x1000));
    InitGeom();
    SetGeomOffset(0xA0, 0xB4);
    SetGeomScreen(0x200);

    pEnv = (u8*)&g_BattleDispEnv;
    SetDefDispEnv((DISPENV*)pEnv, 0, GFX_SCREEN_HEIGHT, GFX_SCREEN_WIDTH, GFX_SCREEN_HEIGHT);
    pDrawEnv = (DRAWENV*)pEnv - 1;
    SetDefDrawEnv(pDrawEnv, 0, 0, GFX_SCREEN_WIDTH, GFX_SCREEN_HEIGHT);
    SetDefDispEnv((DISPENV*)(pEnv + 0x4070), 0, 0, GFX_SCREEN_WIDTH, GFX_SCREEN_HEIGHT);
    pEnv += 0x4014;
    SetDefDrawEnv((DRAWENV*)pEnv, 0, GFX_SCREEN_HEIGHT, GFX_SCREEN_WIDTH, GFX_SCREEN_HEIGHT);
    SystemSetDrawEnvBackgroundColor(pDrawEnv);
    SystemSetDrawEnvBackgroundColor((DRAWENV*)pEnv);
}

void SystemSetDrawEnvBackgroundColor(DRAWENV* pDrawEnv) {
    pDrawEnv->isbg = 1;
    pDrawEnv->dtd = 1;
    pDrawEnv->r0 = 60;
    pDrawEnv->g0 = 120;
    pDrawEnv->b0 = 120;
}


// .bss
u8 g_DebugPageIndex;

