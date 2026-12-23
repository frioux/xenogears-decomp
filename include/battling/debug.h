#ifndef BATTLING_DEBUG_H
#define BATTLING_DEBUG_H

// g_BattleDebugFlags bits: what BattleRunMainLoop prints or calls each frame.
#define BATTLE_DEBUG_POLYGON_COUNT 0x1 // "POLYGON:%4d/%4d"
#define BATTLE_DEBUG_CPU_GPU_TIME 0x2  // "CPU/GPU:%4d/%3d"
#define BATTLE_DEBUG_FRAME_RATE 0x4
#define BATTLE_DEBUG_HEAP_DUMP 0x8
#define BATTLE_DEBUG_DRAW_CALLBACK 0x10 // call g_BattleDebugDrawCallback

// g_BattleControlFlags bit 0: set while the player, not the COM, drives both sides.
#define BATTLE_CONTROL_FLAG_USER 0x1

#endif
