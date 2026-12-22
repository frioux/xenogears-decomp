#ifndef _XENO_BATTLING_ACTOR_H
#define _XENO_BATTLING_ACTOR_H

#include "common.h"

// The two flag words of a combatant (g_BattleActor0/g_BattleActor1): `flags` at +0xD0 and
// `stateFlags` at +0xD4. Each unit declares the actor with the fields it uses; the words are
// described here, as masks and as bitfields. A copy between fields and most constant field
// writes only compile to retail's code when written as bitfield assignments.

// flags bit 12: a new modelIndex was picked.
#define BATTLE_ACTOR_FLAG_MODEL_CHANGE 0x1000
// flags bit 17: the camera spin direction this actor's facing is already turned for,
// compared with g_BattleCameraSpinDirection and set from it (BattleUpdateActorMoveInput).
#define BATTLE_ACTOR_FLAG_SPIN_DIR 0x20000
// flags bit 18: the floor carries the actor this frame. BattleActorUpdateGroundMovement clears it
// and sets it again when the floor stops the fall; the walk velocity and its push damping
// only apply while it is set, and message 5 needs both actors on the ground.
#define BATTLE_ACTOR_FLAG_GROUNDED 0x40000
// flags bits 20-22: the vertical direction of the step the actor is taking. It is
// cleared and re-set to one of the two directions when BattleActorUpdateHitReaction
// picks the step model for the goal it walks to, and cleared on the frame after.
#define BATTLE_ACTOR_MOVE_DIR_MASK 0x700000
#define BATTLE_ACTOR_MOVE_DIR_DOWN 0x100000
#define BATTLE_ACTOR_MOVE_DIR_UP 0x200000
// Both direction bits at once: what BattleUpdateActorStatus leaves in the field when the step's
// move timer runs out, the stop animation.
#define BATTLE_ACTOR_MOVE_DIR_STOP 0x300000
// flags bit 24: BattleUpdateActorMoveInput keeps it set while the input direction points into
// the half-turn window behind the actor's facing; BattleActorTryBackstep refuses
// while it is set.
#define BATTLE_ACTOR_FLAG_FACING_AWAY 0x1000000
// flags bit 27: the actor is on the second player's side, so it drives gauge record 1,
// g_BattlePlayer2Vibration and the right-hand HUD column.
#define BATTLE_ACTOR_FLAG_PLAYER2 0x8000000
// The same bit as an index into the per-side tables.
#define BATTLE_ACTOR_SIDE(p) (((p)->flags >> 27) & 1)
// flags bits 29-30: the grid cell type BattleGetGridCellAtPosition reports for the actor's
// position, shifted in every frame by BattleActorUpdateGroundMovement.
#define BATTLE_ACTOR_FLAGS_GRID_CELL_MASK 0x60000000

typedef struct {
    u32 unk0 : 1;
    u32 unk1 : 1;
    u32 unk2 : 1;
    u32 unk3 : 3;
    u32 comControlled : 1;
    u32 : 3;
    u32 unk10 : 1;
    u32 unk11 : 1;
    u32 modelChange : 1;
    u32 : 2;
    u32 unk15 : 1;
    u32 prevUnk15 : 1; // unk15 as of the previous frame
    u32 spinDir : 1;
    u32 grounded : 1;
    u32 unk19 : 1;
    u32 moveDir : 3;
    u32 unk23 : 1;
    u32 facingAway : 1;
    u32 unk25 : 1;
    u32 unk26 : 1;
    u32 side : 1;
    u32 : 1;
    u32 gridCell : 2;
} ActorFlagBits;

typedef struct {
    u32 mode : 2;
    u32 prevMode : 2; // mode as of the previous frame; a change restarts the mode's effects and sound
    u32 unk4 : 1;
    u32 unk5 : 1;
    u32 unk6 : 1;
} ActorStateBits;

#endif
