#ifndef BATTLING_HEAP_H
#define BATTLING_HEAP_H

// The overlay's heap block content types. Each is the index of its name in
// g_BattleHeapContentTypes, the table BattleInitGraphics gives the heap.
#define BATTLE_HEAP_OBJECT 0x1
#define BATTLE_HEAP_CAMEPOS 0x2
#define BATTLE_HEAP_TASK 0x3
#define BATTLE_HEAP_ROOT 0x4
#define BATTLE_HEAP_SHPRIM 0x5
#define BATTLE_HEAP_SHROOT 0x6
#define BATTLE_HEAP_SHADOW 0x7
#define BATTLE_HEAP_ELEM 0x8
#define BATTLE_HEAP_SCENE 0x9
#define BATTLE_HEAP_HRC 0xA
#define BATTLE_HEAP_LIGHT 0xB
#define BATTLE_HEAP_OTAG 0xC
#define BATTLE_HEAP_ANM_DAT_HED 0xD
#define BATTLE_HEAP_ANM_DAT 0xE
#define BATTLE_HEAP_ELHED 0xF
#define BATTLE_HEAP_ANM 0x10
#define BATTLE_HEAP_MOTION 0x11
#define BATTLE_HEAP_ELIST 0x12
#define BATTLE_HEAP_SHVTEX 0x13
#define BATTLE_HEAP_PARTICLE 0x14
#define BATTLE_HEAP_PT_SRC 0x15
#define BATTLE_HEAP_PT_PART 0x16
#define BATTLE_HEAP_CONTENT_COUNT 0x17

extern char* g_BattleHeapContentTypes[BATTLE_HEAP_CONTENT_COUNT];

#endif
