#include "common.h"
#include "psyq/libgpu.h"
#include "battle/command_queue.h"
#include "battle/script.h"
#include "battle/state.h"
#include "battle_debug/debug.h"
#include "main/game.h"
#include "system/font.h"
#include "system/kernel.h"
#include "system/memory.h"

// The pages g_DebugPageIndex picks; page 0 draws nothing.
#define BATTLE_DEBUG_PAGE_ARGS 1
#define BATTLE_DEBUG_PAGE_COMMANDS 2
#define BATTLE_DEBUG_PAGE_SCRIPT_REGS 3
#define BATTLE_DEBUG_PAGE_USE_COUNTS 4

// The use-count page's line head, defined below the function: it is the last string of its
// original object, and the byte after its padding is not the zero cc1 pads a literal with.
extern const char g_BattleDebugCharLine[0xC];

void BattleDebugDrawPage(void) {
    s32 i;
    s32 j;

    switch (g_DebugPageIndex) {
    case BATTLE_DEBUG_PAGE_ARGS:
        ((void (*)(int, int))FontSetPositionsByOffset)(0, 0);
        for (i = MAX_PARTY_MEMBERS; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
            if (!g_BattleStateWork.slots[i].isGear) {
                FontPrintf("%d,", g_BattleStateWork.work.slots[i].hp);
            } else {
                FontPrintf("%d,", g_BattleStateWork.work.slots[i].state.hp);
            }
        }
        FontPrintf("\n");
        FontPrintf("No  Cd  Cl  An  P1  P2  P3  Tg\n");
        for (i = 0; i < 23; i++) {
            ((void (*)(int, int))FontSetPositionsByOffset)(0, (i + 2) * 8);
            FontPrintf("%X", i);
            ((void (*)(int, int))FontSetPositionsByOffset)(0x24, (i + 2) * 8);
            FontPrintf("%X", g_BattleCommandArgs[i].opcode);
            ((void (*)(int, int))FontSetPositionsByOffset)(0x48, (i + 2) * 8);
            FontPrintf("%X", g_BattleCommandArgs[i].index);
            ((void (*)(int, int))FontSetPositionsByOffset)(0x6C, (i + 2) * 8);
            FontPrintf("%X", g_BattleCommandArgs[i].actionParam);
            ((void (*)(int, int))FontSetPositionsByOffset)(0x90, (i + 2) * 8);
            FontPrintf("%X", g_BattleCommandArgs[i].messageStringId);
            ((void (*)(int, int))FontSetPositionsByOffset)(0xB4, (i + 2) * 8);
            FontPrintf("%X", g_BattleCommandArgs[i].value);
            ((void (*)(int, int))FontSetPositionsByOffset)(0xD8, (i + 2) * 8);
            FontPrintf("%X", g_BattleCommandArgs[i].valueHigh);
            ((void (*)(int, int))FontSetPositionsByOffset)(0xFC, (i + 2) * 8);
            FontPrintf("%X", g_BattleCommandArgs[i].slotMask);
        }
        break;
    case BATTLE_DEBUG_PAGE_COMMANDS:
        ((void (*)(int, int))FontSetPositionsByOffset)(0, 0x20);
        FontPrintf("No  An  Sb  Tg  No  An  Sb  Tg  \n");
        for (i = 0; i < BATTLE_COMMAND_RECORD_COUNT; i++) {
            ((void (*)(int, int))FontSetPositionsByOffset)((i % 2) * 0x90, (i / 2 + 5) * 8);
            FontPrintf("%X", i);
            ((void (*)(int, int))FontSetPositionsByOffset)((i % 2) * 0x90 + 0x24, (i / 2 + 5) * 8);
            FontPrintf("%X", g_BattleStateWork.commands[i].command);
            ((void (*)(int, int))FontSetPositionsByOffset)((i % 2) * 0x90 + 0x48, (i / 2 + 5) * 8);
            FontPrintf("%X", g_BattleStateWork.commands[i].param);
            ((void (*)(int, int))FontSetPositionsByOffset)((i % 2) * 0x90 + 0x6C, (i / 2 + 5) * 8);
            FontPrintf("%X", g_BattleStateWork.commands[i].slotMask);
        }
        break;
    case BATTLE_DEBUG_PAGE_SCRIPT_REGS:
        if (g_BattleCommandQueue->actorIndex >= MAX_PARTY_MEMBERS) {
            ((void (*)(int, int))FontSetPositionsByOffset)(0, 0x50);
            FontPrintf("bFlag\n");
            for (i = 0; i < 8; i++) {
                FontPrintf("%X ", g_BattleSlotRegs[g_BattleCommandQueue->actorIndex - MAX_PARTY_MEMBERS].byteRegs[i]);
            }
            FontPrintf("\n");
            for (i = 0; i < 8; i++) {
                FontPrintf("%X ", g_BattleSlotRegs[g_BattleCommandQueue->actorIndex - MAX_PARTY_MEMBERS].byteRegs[i + 8]);
            }
            FontPrintf("\nhFlag\n");
            for (i = 0; i < 4; i++) {
                FontPrintf("%X ", g_BattleSlotRegs[g_BattleCommandQueue->actorIndex - MAX_PARTY_MEMBERS].wordRegs[i]);
            }
            FontPrintf("\n");
            for (i = 0; i < 4; i++) {
                FontPrintf("%X ", g_BattleSlotRegs[g_BattleCommandQueue->actorIndex - MAX_PARTY_MEMBERS].wordRegs[i + 4]);
            }
            FontPrintf("\nlFlag\n");
            for (i = 0; i < 2; i++) {
                FontPrintf("%X ", g_BattleSlotRegs[g_BattleCommandQueue->actorIndex - MAX_PARTY_MEMBERS].dwordRegs[i]);
            }
            FontPrintf("\n");
            for (i = 0; i < 2; i++) {
                FontPrintf("%X ", g_BattleSlotRegs[g_BattleCommandQueue->actorIndex - MAX_PARTY_MEMBERS].dwordRegs[i + 2]);
            }
        }
        break;
    case BATTLE_DEBUG_PAGE_USE_COUNTS:
        ((void (*)(int, int))FontSetPositionsByOffset)(0, 0x20);
        for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
            FontPrintf("\nWork#%d:", i);
            for (j = 0; j < BATTLE_ROW_USE_COUNT_ROWS; j++) {
                FontPrintf(" %d", g_BattleStateWork.work.slots[i].rowUseCounts[j]);
            }
        }
        FontPrintf("\n");
        for (i = 0; i < MAX_GAME_CHARACTERS; i++) {
            FontPrintf(g_BattleDebugCharLine, i);
            for (j = 0; j < BATTLE_ROW_USE_COUNT_ROWS; j++) {
                FontPrintf(" %d", g_GameState.characters[i].rowUseCounts[j]);
            }
        }
        break;
    }
}

const char g_BattleDebugCharLine[0xC] = { '\n', 'C', 'h', 'a', 'r', '#', '%', 'd', ':', 0, 0, 0x2C };
