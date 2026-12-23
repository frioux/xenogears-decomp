#ifndef _XENO_BATTLE_EVENT_VM_H
#define _XENO_BATTLE_EVENT_VM_H

// The battle_event overlay's script VM, private to the overlay.

#include "common.h"
#include "battle/battle_work.h"
#include "battle/state.h"
#include "system/string.h"
#include "system/archive.h"
#include "system/sound.h"

// The 16-bit operand at p[0], p[1] of a script.
#define BATTLE_EVENT_WORD(p) ((p)[0] + ((p)[1] << 8))
// The script variable whose byte address is that operand.
#define BATTLE_EVENT_VAR(p) (g_BattlePrimPool->workWords[(((p)[1] << 8) | (p)[0]) >> 1])
// priorities[] of a level with no script on it.
#define BATTLE_EVENT_LEVEL_FREE 0xFF
// scripts[] and waitScript with no script.
#define BATTLE_EVENT_SCRIPT_NONE 0xFF

#define BATTLE_EVENT_ACTOR_SCRIPT_COUNT 8

// The scripts of one event actor, as offsets into the code after the last actor.
typedef struct {
    /* 0x0 */ u16 scriptOffsets[BATTLE_EVENT_ACTOR_SCRIPT_COUNT];
} BattleEventActorScripts; // Size: 0x10

// The archive file holding each encounter's event: per event an event file and its string bank,
// both compressed.
typedef struct {
    /* 0x0 */ u32 count;
    /* 0x4 */ struct {
        void* pData;
        void* pStrings;
    } events[1];
} BattleEventPack;

// Where actors[] starts in the event file.
#define BATTLE_EVENT_ACTORS_OFFSET 0x44
// The event file.
typedef struct {
    /* 0x00 */ u8 unk0[0x40];
    /* 0x40 */ u32 actorCount;
    /* 0x44 */ BattleEventActorScripts actors[1];
} BattleEventData;

// The low bits of a comparison opcode's last operand.
#define BATTLE_EVENT_COMPARE_MASK 0xF
enum {
    BATTLE_EVENT_COMPARE_EQUAL,
    BATTLE_EVENT_COMPARE_NOT_EQUAL,
    BATTLE_EVENT_COMPARE_GREATER,
    BATTLE_EVENT_COMPARE_LESS,
    BATTLE_EVENT_COMPARE_GREATER_EQUAL,
    BATTLE_EVENT_COMPARE_LESS_EQUAL,
    BATTLE_EVENT_COMPARE_AND,
    BATTLE_EVENT_COMPARE_DIFFERENT,
    BATTLE_EVENT_COMPARE_OR,
    BATTLE_EVENT_COMPARE_HAS_SLOT,
    BATTLE_EVENT_COMPARE_LACKS_SLOT
};

// The file BattleEventDrawPortrait loads for portrait p (archive 4), and its mirrored form.
#define BATTLE_EVENT_PORTRAIT_FIRST_FILE 0x46
// Portraits are drawn this many pixels square, inside the message window's left edge
// (or, mirrored, its right edge).
#define BATTLE_EVENT_PORTRAIT_SIZE 0x40

// Message window flags.
#define BATTLE_EVENT_TEXT_MIRRORED 0x1    // the portrait is mirrored and on the right
#define BATTLE_EVENT_TEXT_NO_PORTRAIT 0x2
#define BATTLE_EVENT_TEXT_BOTTOM 0x4      // at the default height, use the bottom of the screen
#define BATTLE_EVENT_TEXT_NO_WINDOW 0x8
#define BATTLE_EVENT_TEXT_NO_EXPAND 0x10  // the window appears at full size
// textWindow[] fields.
enum {
    BATTLE_EVENT_TEXT_X,
    BATTLE_EVENT_TEXT_Y,
    BATTLE_EVENT_TEXT_COLUMNS,
    BATTLE_EVENT_TEXT_ROWS,
    BATTLE_EVENT_TEXT_FLAGS,
    BATTLE_EVENT_TEXT_FIELD_COUNT
};
// textWindow x or y that leaves the placement to BattleEventShowMessage.
#define BATTLE_EVENT_TEXT_POSITION_DEFAULT 0x7FFF

// Actor operands from this up name the character in a party slot.
#define BATTLE_EVENT_ACTOR_PARTY_SLOT 0xF3
// Party slot n is battle actor slot n, and event actor n + this.
#define BATTLE_EVENT_PARTY_ACTOR_BASE 0xD

extern BattleEventData* g_BattleEventData;
extern void* g_BattleEventStrings;
extern SystemOffsetTable* g_BattleEventSpriteArchive;
extern SystemString* g_BattleRenderString;
extern u16 g_BattleEventTextDefaults[BATTLE_EVENT_TEXT_FIELD_COUNT];
extern s32 g_BattleEventTextCursorFrame;
extern s32 g_BattleEventTextPixelX;
extern s32 g_BattleEventTextPixelY;
extern u8 g_BattleEventPortraitFiles[]; // per portrait: its file and the mirrored one, less the first
extern u8 D_801E9C20[BATTLE_PRIM_POOL_SLOT_COUNT];
extern s32 g_BattleBufferIndex;

// An opcode handler takes the event actor running it and the opcode's address, and returns how far
// to move the script on.
extern u16 BattleEventFindFreeLevel(BattlePrimPoolSlot* pActor);
extern void BattleEventReadArgs(u8* pCommand, u8 count, u8 literalMask, u8 highBitLiteral);
extern u8 BattleEventCompare(s16 lhs, s16 rhs, u8 comparison);
extern u8 BattleEventActorSlot(u8 actorId);
extern void BattleEventDrawPortrait(u8 portrait, s32 flags, s32 x, s32 y, s32 width);
extern u8 BattleEventShowMessage(u16 stringId, u8 speaker, u16 flags);
extern s32 BattleEventOpRequest(s32 actor, u8* pCommand);
extern void BattleEventFreeSprite(s32 actor, u8* pCommand);

#endif
