#ifndef _XENO_BATTLING_PARTICLE_H
#define _XENO_BATTLING_PARTICLE_H

#include "common.h"
#include "psyq/libgpu.h"

// A speck of the burst BattleSpawnSpriteEntries throws up from the floor, drawn as a TILE_1.
typedef struct {
    /* 0x0 */ u16 x;
    /* 0x2 */ u16 y;
    /* 0x4 */ u16 z;
    /* 0x6 */ s8 life; // 0 marks a free entry; set to the entry's frame countdown
    /* 0x7 */ s8 vy; // added to y every frame and itself gains 2: gravity
    /* 0x8 */ s16 groundY; // the y the entry falls back to: it dies once y >= groundY
} BattleSpriteEntry; // Size: 0xA

// A piece of debris BattleSpawnParticleSlots throws, drawn as a TILE.
typedef struct {
    /* 0x0 */ u16 x;
    /* 0x2 */ s16 y;
    /* 0x4 */ s16 z;
    /* 0x6 */ s16 life; // 0 marks a free entry; counts down every frame
    /* 0x8 */ s8 vx; // per-frame step added to x
    /* 0x9 */ s8 vz; // per-frame step added to z
    /* 0xA */ s16 vy; // added to y every frame and itself gains 2: gravity
} BattleParticle; // Size: 0xC

// The particles BattleInitSpriteBuffers allocates, one TILE each.
#define BATTLE_SPRITE_SLOT_MAX 540

extern BattleSpriteEntry* g_BattleSpriteEntries;
extern BattleParticle* g_BattleParticleSlots;
extern TILE* g_BattleSpritePrimBuffers[]; // the debris prims, one array per draw buffer

// Entries in the 0xA-byte sprite-entry table and in each 0xC-byte primitive template buffer.
#define BATTLE_SPRITE_ENTRY_MAX 255

// How far into the debris table the loops go, short of BATTLE_SPRITE_SLOT_MAX.
#define BATTLE_PARTICLE_SPAWN_LIMIT 536

#endif
