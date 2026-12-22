#ifndef _XENO_BATTLE_STATE_H
#define _XENO_BATTLE_STATE_H

#include "psyq/libgpu.h"
#include "battle/actor.h"

// The battle state block at g_BattleStateWork (0x800C3EB0). Many of its members also have
// symbols of their own, named in the comments; the original reaches them through this one
// object. Spans nothing has been identified in are padding.

// g_DebugTable, the first word of the main executable, is -1 when the game runs without its
// debug table. The original reads it through the literal address: a symbol gets its address
// and its value in two registers where retail has both in one.
#define BATTLE_DEBUG_TABLE (*(s32 *)0x80010000)

// Ordering-table tags per frame buffer.
#define BATTLE_OT_TAG_COUNT 0x1000
// The queued command records, and the points of the movement path.
#define BATTLE_COMMAND_RECORD_COUNT 32
#define BATTLE_PATH_POINT_COUNT 9

// One 0x1C-byte per-slot record (g_BattleSlotRecords).
typedef struct {
    /* 0x00 */ u8 area;     // the slot's area: indexes the slot layout's spots and paths
    /* 0x01 */ u8 spot;
    /* 0x02 */ u8 actorId;  // which actor the slot holds (g_BattleSlotActorIds); also indexes per-mode animation tables
    /* 0x03 */ u8 flags;    // bit 7 is tested by BattleActorSlotHasFlag80; 0 means idle
    // Non-zero while the slot's actor fights in its gear: damage and healing go to the gear's
    // hp and fuel instead of the character's hp and mp, and the gear's archive is loaded.
    // Calling the gear in sets it together with GameState.gearRide.
    /* 0x04 */ u8 isGear; // g_BattleSlotIsGear
    /* 0x05 */ u8 unk5;
    /* 0x06 */ u8 sideFlag; // non-zero faces the slot's sprite 0x800 (half a turn)
    /* 0x07 */ u8 unk7[3];
    /* 0x0A */ u16 x;       // where the slot stands (g_BattleSlotPositions)
    /* 0x0C */ u16 z;
    /* 0x0E */ u16 y;
    /* 0x10 */ u8 unk10[0xC];
} BattleSlotPlace; // Size: 0x1C

// One queued command (g_BattleCommandRows): what it does to each slot and how it plays.
typedef struct {
    /* 0x00 */ u16 amounts[BATTLE_ACTOR_SLOT_COUNT]; // applied to each slot; the value an effect sprite draws
    /* 0x16 */ u16 slotMask; // the slots it acts on; the start-anim-task command keeps its task id here
    /* 0x18 */ u8 kinds[BATTLE_ACTOR_SLOT_COUNT]; // per slot: the kind of the amount, or the animation id / code of the command
    /* 0x23 */ u8 actorSlot; // the slot that acts
    /* 0x24 */ u16 numberValues[BATTLE_ACTOR_SLOT_COUNT]; // published as g_BattleHudNumberValue
    /* 0x3A */ u16 param;    // the command's argument word
    /* 0x3C */ u8 colorModes[BATTLE_ACTOR_SLOT_COUNT];    // published as g_BattleNumberColorMode
    /* 0x47 */ u8 command;   // the command code; BATTLE_COMMAND_NONE-style 0xFF when empty
} BattleQueuedCommand; // Size: 0x48

// One point of the movement path an actor walks (D_800C48EC).
typedef struct {
    /* 0x0 */ u16 x;
    /* 0x2 */ u16 z;
    /* 0x4 */ u8 isLast;
    /* 0x5 */ u8 pad5;
} BattlePathPoint; // Size: 0x6

// One of the two frame buffers.
typedef struct {
    /* 0x00 */ DRAWENV drawEnv;
    /* 0x5C */ DISPENV dispEnv;
    /* 0x70 */ u_long ot[BATTLE_OT_TAG_COUNT];
} BattleFrameBuffer; // Size: 0x4070

// The same queued commands seen from their slot masks (g_BattleCommandRecords, +0x16 into
// the first command).
typedef struct {
    /* 0x00 */ u16 slotMask;
    /* 0x02 */ u8 unk2[0xB];
    /* 0x0D */ u8 actorSlot;
    /* 0x0E */ u8 unkE[0x16];
    /* 0x24 */ u16 param;
    /* 0x26 */ u8 unk26[0xB];
    /* 0x31 */ u8 command;
    /* 0x32 */ u8 unk32[0x16];
} BattleCommandRecord; // Size: 0x48

// The slot entries (BattleTableEntry, include/battle/actor.h) seen from +0x4C, where the
// symbol g_BattleSlotEntriesBase starts them.
typedef struct {
    /* 0x0 */ u16 active;
    /* 0x2 */ u16 accessory; // the same bits as granted by a worn accessory
} BattleSlotEffectFlags; // Size: 0x4

typedef struct {
    /* 0x000 */ u16 hp;
    /* 0x002 */ u16 maxHp;
    /* 0x004 */ u16 mp;
    /* 0x006 */ u16 maxMp;
    /* 0x008 */ u8 unk8[2];
    /* 0x00A */ u8 tag;              // BattleTableEntry.characterId
    /* 0x00B */ u8 unkB[0x23];
    /* 0x02E */ u16 disabledCommands; // g_BattleSlotDisabledCommands is this word's own base
    /* 0x030 */ BattleSlotEffectFlags activeEffects[5];
    /* 0x044 */ u8 unk44[0x10];
    /* 0x054 */ u8 gearId;          // the gear the slot's character has equipped
    /* 0x055 */ u8 unk55[0x63];
    /* 0x0B8 */ u32 scaledHp;       // the state block's hp
    /* 0x0BC */ u32 scaledMaxHp;
    /* 0x0C0 */ u8 unkC0[0xB0];
} BattleSlotStatEntry; // Size: 0x170

typedef struct {
    /* 0x0 */ void *pBuffer; // freed when the party member's slot is released
    /* 0x4 */ u8 unk4[8];
} BattlePartyBuffer; // Size: 0xC

typedef struct {
    /* 0x0 */ u16 current;
    /* 0x2 */ u16 pressed;
    /* 0x4 */ u16 released;
    /* 0x6 */ u16 vsyncCount; // g_BattleFrameStartVsync
} BattlePadFrame; // Size: 0x8

typedef struct {
    /* 0x0000 */ s32 *pStreamedData; // the streamed battle file (battle/main/misc1)
    /* 0x0004 */ BattleSlotPlace slots[BATTLE_ACTOR_SLOT_COUNT];
    /* 0x0138 */ BattleQueuedCommand commands[BATTLE_COMMAND_RECORD_COUNT];
    /* 0x0A38 */ u16 deadSlotMask; // g_BattleDeadSlotMask
    /* 0x0A3A */ u8 unkA3A[2];
    /* 0x0A3C */ BattlePathPoint path[BATTLE_PATH_POINT_COUNT];
    /* 0x0A72 */ u8 pulseSlot; // the slot whose sprite colour pulses
    /* 0x0A73 */ u8 unkA73;
    /* 0x0A74 */ u8 unkA74[4];
    /* 0x0A78 */ u8 queuedCommandsRunning; // g_BattleQueuedCommandsRunning
    /* 0x0A79 */ u8 unkA79[0xF7];
    /* 0x0B70 */ BattleFrameBuffer buffers[2];
    /* 0x8C50 */ BattleFrameBuffer *pBuffer; // the buffer being built
    /* 0x8C54 */ u_long *pOt;                // its ordering table (g_BattleCurOT)
    // The pad state of the two controllers (battle/main/misc33 BattleUpdatePadState).
    /* 0x8C58 */ u16 padCurrent[2];
    /* 0x8C5C */ u16 padPressed[2];
    /* 0x8C60 */ u16 padReleased[2];
    /* 0x8C64 */ BattlePadFrame padHistory[4]; // controller 0, newest first
    /* 0x8C84 */ s32 bufferIndex;            // which buffer: also g_BattlePrimStartIndex
    /* 0x8C88 */ u8 unk8C88[4];
    /* 0x8C8C */ SpriteData *slotSprites[BATTLE_ACTOR_SLOT_COUNT];
    /* 0x8CB8 */ void *slotEffects[BATTLE_ACTOR_SLOT_COUNT]; // per-slot effect records, each with an on-free callback
    /* 0x8CE4 */ u8 unk8CE4[0x40];
    /* 0x8D24 */ BattlePartyBuffer partyBuffers[3]; // one per party slot
    /* 0x8D48 */ u8 unk8D48[0x60];
    /* 0x8DA8 */ u8 unk8DA8;
    /* 0x8DA9 */ u8 unk8DA9[3];
    /* 0x8DAC */ s32 waitFrames; // the frame wait BattleRunFrame keeps
    /* 0x8DB0 */ u8 unk8DB0[0x88];
    /* 0x8E38 */ BattleTableEntry entries[BATTLE_ACTOR_SLOT_COUNT]; // g_BattleWorkBlock
} BattleStateWork;

extern BattleStateWork g_BattleStateWork;
extern BattleSlotPlace g_BattleSlotRecords[];
extern BattleCommandRecord g_BattleCommandRecords[];

#endif
