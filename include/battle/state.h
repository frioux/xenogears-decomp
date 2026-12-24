#ifndef _XENO_BATTLE_STATE_H
#define _XENO_BATTLE_STATE_H

#include "psyq/libgpu.h"
#include "battle/actor.h"
#include "system/memory_map.h"
#include "system/string.h"
#include "system/animation.h"

// The battle state block at g_BattleStateWork (0x800C3EB0). Many of its members also have
// symbols of their own, named in the comments; the original reaches them through this one
// object. Spans nothing has been identified in are padding.

// g_DebugTable, the first word of the main executable, is -1 when the game runs without its
// debug table. The original reads it through the literal address: a symbol gets its address
// and its value in two registers where retail has both in one.
#define BATTLE_DEBUG_TABLE (*(s32 *)EXE_LOAD_ADDR)

// Ordering-table tags per frame buffer.
// g_BattleExitState: zero while the battle runs.
#define BATTLE_EXIT_WON 1          // no enemy is left
#define BATTLE_EXIT_ESCAPED 0x40   // a bit: the party ran, and there are no results
#define BATTLE_EXIT_LOST 0x81      // no party member is left
#define BATTLE_EXIT_LOST_BIT 0x80  // the bit of it that BATTLE_EXIT_WON does not share

#define BATTLE_OT_TAG_COUNT 0x1000
// The queued command records, and the points of the movement path.
#define BATTLE_COMMAND_RECORD_COUNT 32
#define BATTLE_PATH_POINT_COUNT 9

// One 0x1C-byte per-slot record.
typedef struct {
    /* 0x00 */ u8 area;     // the slot's area: indexes the slot layout's spots and paths
    /* 0x01 */ u8 spot;
    /* 0x02 */ u8 actorId;  // which actor the slot holds; also indexes per-mode animation tables
    /* 0x03 */ u8 flags;    // bit 7 is tested by BattleActorSlotHasFlag80; 0 means idle
    // Non-zero while the slot's actor fights in its gear: damage and healing go to the gear's
    // hp and fuel instead of the character's hp and mp, and the gear's archive is loaded.
    // Calling the gear in sets it together with GameState.gearRide.
    /* 0x04 */ u8 isGear;
    /* 0x05 */ u8 unk5;
    /* 0x06 */ u8 sideFlag; // non-zero faces the slot's sprite 0x800 (half a turn)
    /* 0x07 */ u8 unk7[3];
    /* 0x0A */ u16 x;       // where the slot stands
    /* 0x0C */ u16 z;
    /* 0x0E */ u16 y;
    /* 0x10 */ u8 unk10[0xC];
} BattleSlotPlace; // Size: 0x1C

// One queued command: what it does to each slot and how it plays.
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

typedef struct {
    /* 0x0 */ void *pBuffer; // the slot's animation file; freed when a party member's slot is released
    /* 0x4 */ s16 texX;      // where battle_start places the sprite's texture
    /* 0x6 */ s16 texY;
    /* 0x8 */ s32 clut;      // handed to BattleCreateAnimTask
} BattlePartyBuffer; // Size: 0xC

typedef struct {
    /* 0x0 */ u16 current;
    /* 0x2 */ u16 pressed;
    /* 0x4 */ u16 released;
    /* 0x6 */ u16 vsyncCount; // g_BattleCamera.startVsync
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
    /* 0x8C54 */ u_long *pOt;                // its ordering table
    // The pad state of the two controllers (battle/main/misc33 BattleUpdatePadState).
    /* 0x8C58 */ u16 padCurrent[2];
    /* 0x8C5C */ u16 padPressed[2];
    /* 0x8C60 */ u16 padReleased[2];
    /* 0x8C64 */ BattlePadFrame padHistory[4]; // controller 0, newest first
    /* 0x8C84 */ s32 bufferIndex;            // which buffer is being built, and so which half of every double-buffered prim list
    /* 0x8C88 */ u8 unk8C88[4];
    /* 0x8C8C */ SpriteData *slotSprites[BATTLE_ACTOR_SLOT_COUNT];
    /* 0x8CB8 */ void *slotTasks[BATTLE_ACTOR_SLOT_COUNT]; // the work-list entry of each slot's sprite task
    /* 0x8CE4 */ u8 unk8CE4[0x40];
    /* 0x8D24 */ BattlePartyBuffer partyBuffers[BATTLE_ACTOR_SLOT_COUNT]; // one per slot
    /* 0x8DA8 */ u8 unk8DA8;
    /* 0x8DA9 */ u8 unk8DA9[3];
    /* 0x8DAC */ s32 waitFrames; // the frame wait BattleRunFrame keeps
    /* 0x8DB0 */ u8 unk8DB0[0x88];
    /* 0x8E38 */ BattleWorkBlock work; // g_BattleWorkBlock
} BattleStateWork;

extern BattleStateWork g_BattleStateWork;

// Makes the other frame buffer the one being built and empties its ordering table.
#define BATTLE_FLIP_FRAME_BUFFER()                                                            \
    g_BattleStateWork.pBuffer = g_BattleStateWork.pBuffer == &g_BattleStateWork.buffers[0] \
                                     ? &g_BattleStateWork.buffers[1]                         \
                                     : &g_BattleStateWork.buffers[0];                        \
    g_BattleStateWork.pOt = g_BattleStateWork.pBuffer->ot;                                  \
    ClearOTagR(g_BattleStateWork.pBuffer->ot, BATTLE_OT_TAG_COUNT)

// BattleTurnState.countdownStates.
#define BATTLE_COUNTDOWN_RUNNING 0
#define BATTLE_COUNTDOWN_READY 1 // the slot is due to act
#define BATTLE_COUNTDOWN_STOPPED 0xFF // out of the fight

// Whose turn it is: the slots that take turns, the order ready slots are picked in and the time each
// slot has left.
typedef struct {
    /* 0x00 */ u8 slotEnabled[BATTLE_ACTOR_SLOT_COUNT];
    /* 0x0B */ u8 scanCursor; // next entry of scanOrder to consider
    /* 0x0C */ u8 scanOrder[BATTLE_ACTOR_SLOT_COUNT]; // slot ids
    /* 0x17 */ u8 unk17;
    /* 0x18 */ u8 countdownStates[BATTLE_ACTOR_SLOT_COUNT]; // BATTLE_COUNTDOWN_*
    /* 0x23 */ u8 unk23;
    /* 0x24 */ s16 countdownStarts[BATTLE_ACTOR_SLOT_COUNT]; // what countdowns was last set to
    /* 0x3A */ s16 countdowns[BATTLE_ACTOR_SLOT_COUNT];
    /* 0x50 */ u16 countdownToggles[BATTLE_ACTOR_SLOT_COUNT]; // flips each step while the slot is slowed to half speed
} BattleTurnState; // Size: 0x66

extern BattleTurnState g_BattleTurnState;

typedef struct {
    /* 0x0 */ u16 x;
    /* 0x2 */ u16 z;
} BattlePoint; // Size: 0x4

// One tag's area: its path point, then the places its party and its enemy slots stand on.
typedef struct {
    /* 0x00 */ BattlePoint center;
    /* 0x04 */ BattlePoint party[3];
    /* 0x10 */ BattlePoint enemy[4];
} BattleSpot; // Size: 0x20

// Where a tag's slot stands, on the party side and on the enemy side.
typedef struct {
    /* 0x0 */ u16 x;
    /* 0x2 */ u16 z;
    /* 0x4 */ u16 enemyX;
    /* 0x6 */ u16 enemyZ;
} BattleSlotHome; // Size: 0x8

// The paths that start from one tag: the tags they pass through, 0xFF ends a path.
typedef struct {
    u8 steps[8][8]; // [to tag][step]
} BattlePathSteps; // Size: 0x40

typedef struct {
    /* 0x000 */ BattleSpot spots[8];
    /* 0x100 */ BattleSlotHome home[8]; // indexed by tag
    /* 0x140 */ BattlePathSteps paths[8]; // indexed by the tag a path starts from
} BattleSlotLayout; // Size: 0x340

extern BattleSlotLayout *g_BattleSlotLayout; // the stage's streamed file, set by BattleRunScene

// The two bytes below are only read here; what sets them is outside the battle overlay's C.
// Non-zero: the battle ends through the overlay's last pass even with the turn loop disabled.
extern u8 g_BattleForceOverlayExitCall;
// Non-zero: BattleRunExitSequence plays no exit animation.
extern u8 g_BattleSkipExitAnimation;

// The enemies of an encounter: the slots from MAX_PARTY_MEMBERS up.
#define BATTLE_ENCOUNTER_ENEMY_COUNT 8

// The record of the encounter being fought (g_BattleEncounterRecord), copied in by BattleRunScene.
typedef struct {
    /* 0x00 */ u8 formation; // picks the encounter's pair of archive files
    /* 0x01 */ u8 flags;     // BATTLE_ENCOUNTER_*
    /* 0x02 */ u8 unk2;
    /* 0x03 */ u8 eventIndex; // which event of the archive the event overlay (battle_event) runs
    /* 0x04 */ u8 partyAreas[4];
    /* 0x08 */ u8 enemyIds[BATTLE_ENCOUNTER_ENEMY_COUNT];   // low 7 bits the actor id, bit 7 in a gear
    /* 0x10 */ u8 enemyFlags[BATTLE_ENCOUNTER_ENEMY_COUNT]; // bit 7 the slot's flags, bit 0 its unk5
    /* 0x18 */ u8 enemyAreas[BATTLE_ENCOUNTER_ENEMY_COUNT]; // low 7 bits the area, bit 7 the side faced
} BattleEncounterRecord; // Size: 0x20

#define BATTLE_ENCOUNTER_NO_RESULTS 0x8    // the battle ends without the results screen
#define BATTLE_ENCOUNTER_ALLY_SPRITES 0x10  // g_BattleAllySpriteOverride
#define BATTLE_ENCOUNTER_EVENT_OVERLAY 0x20 // g_BattleOverlayEnabled
#define BATTLE_ENCOUNTER_NO_GEAR_CALL 0x40  // command 7 of the menu is disabled
#define BATTLE_ENCOUNTER_NO_COMMAND_8 0x80  // and command 8

extern BattleEncounterRecord g_BattleEncounterRecord;

// The actor slot the script opcodes and camera act for.
extern u16 g_BattleCurrentActorSlot;
// The sprite the battle debug overlay prints and lets the pad edit.
extern SpriteData *g_BattleDebugSprite;
// The encounter's actor files, without their header.
extern u8 *g_BattleEnemyData;
// Held while the event overlay is loaded; battle_end frees them.
extern void *g_BattleOverlayHeapBlock1;
extern void *g_BattleOverlayHeapBlock2;
extern SystemString *g_BattleRenderString;

// The scene resource block's pointer and, after it, the sprite ids of the max hp digits.
typedef struct {
    /* 0x0 */ void *pPackage;
    /* 0x4 */ u8 digitSpriteIds[4];
} BattleSceneResources; // Size: 0x8

extern BattleSceneResources g_BattleSceneResources;

// Shared by several units.
extern BattleTableEntry* g_BattleActingSlot;
extern BattleSlotState* g_BattleActingSlotState;
extern s16 g_BattleCircleCount;
extern u16* g_BattleCircles;
extern u8 g_BattleCommandGridAltUses[];
extern BattleSlotState* g_BattleCurSlotState;
extern ActionRow* g_BattleCurrentRow;
extern u8 g_BattleDiscChangePending;
extern u8 g_BattleLightMatrix[];
extern BattleActor* g_BattleStageActor;
extern s32 g_BattleStageDisplayId;
extern s16 g_BattleStageImageHeight;
extern s16 g_BattleStageImageWidth;
extern s16 g_BattleStageImageX;
extern s16 g_BattleStageImageY;
extern void* g_BattleStageMesh; // the stage mesh BattleDrawStageModel draws
extern s32 g_BattleStageSkeleton;
extern BattleTableEntry* g_BattleTargetSlotEntry;
extern u8 g_BattleTriangleVisitStamp;

#endif
