#ifndef _XENO_MEMORY_MAP_H
#define _XENO_MEMORY_MAP_H

// The addresses the game's code names that do not depend on the link: where files are read
// to at run time, the end of the heap and the debug buffers above retail's 2 MB of RAM.
// Addresses that move with the link (g_HeapStart, the overlays' bss) are linker symbols
// instead, config/memory_map.txt.
//
// The code holds these as integer constants (retail loads them with lui/ori, where a
// linker symbol would be lui/addiu), so moving one means editing it here and in the
// config: tools/scripts/memory_map.py, part of `make check`, requires the _LOAD_ADDR
// values to be the vram of config/<bin>.yaml and HEAP_END_ADDR to be memory_map.txt's.

#define EXE_LOAD_ADDR 0x80010000

// The menu overlays (menu, member_change_menu, name_entry, shop_menu and gear_shop_menu)
// all load at MENU_LOAD_ADDR, and the gear shop loads lib_gear above itself.
#define MENU_LOAD_ADDR 0x801C5000
#define LIB_GEAR_LOAD_ADDR 0x801DC000
#define MOVIE_PLAYER_LOAD_ADDR 0x801D3000

// What battle loads
#define BATTLE_END_LOAD_ADDR 0x801DE000
#define BATTLE_SELECT_LOAD_ADDR 0x801E0000
#define BATTLE_START_LOAD_ADDR 0x801E4000
#define BATTLE_EVENT_LOAD_ADDR 0x801E5000
#define BATTLE_EFFECT_LOAD_ADDR 0x801FC000 // battle_effect_0 and _2 to _6

// HeapInit's end: nothing is allocated from here to the top of RAM
#define HEAP_END_ADDR 0x801FC000

// The debug overlays (field_debug and battle_debug), loaded only on a development kit
#define DEBUG_OVERLAY_LOAD_ADDR 0x80280000

// Development kit memory above retail's 2 MB
#define DEBUG_FONT_BUFFER_ADDR 0x80200000       // FontSetExternalBuffer, the exe and battle
#define FIELD_DEBUG_FONT_BUFFER_ADDR 0x80270000 // FontSetExternalBuffer, the field
#define VRAM_DUMP_BUFFER_ADDR 0x80600000        // the raw pixels of a VRAM dump
#define VRAM_DUMP_OUTPUT_ADDR 0x80700000        // the converted pixels written to the PC

// The stack of the battling overlay's main task, above HEAP_END_ADDR
#define BATTLING_TASK_STACK_ADDR 0x801FE000

#endif
