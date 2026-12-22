#ifndef _XENO_BATTLE_MENU_ROW_H
#define _XENO_BATTLE_MENU_ROW_H

#include "common.h"

// The command queue (g_BattleCommandQueue) as the slot menu reads it: one 0x40-byte row
// per actor slot.
typedef struct {
    /* 0x00 */ u8 glyphs[0x10]; // sprite ids the tile pages pick from by index (func_8008D598), 0xFF for nothing
    /* 0x10 */ u8 statDigits[3][4]; // per stat, three font digit codes written left to right
    // One word per command: the character's command bit for it (D_800C3234 holds the 16
    // single-bit masks the slot setup ANDs into these), so nonzero means the slot may use it.
    // The menu handlers test one word per menu event.
    /* 0x1C */ u16 commandFlags[16];
    /* 0x3C */ u8 targetSlot; // the slot this one targets, 0xFF for none
    /* 0x3D */ u8 unk3D[0x3];
} BattleSlotMenuRow; // Size: 0x40

#endif
