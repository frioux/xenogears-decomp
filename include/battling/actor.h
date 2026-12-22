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
// flags bits 20-22: the direction of the actor's hit reaction. BattleActorUpdateHitReaction
// sets DOWN or UP as it picks the reaction model for the height of hitPosition, and clears the
// field instead when that direction is already set, so repeated hits alternate two models.
#define BATTLE_ACTOR_HIT_DIR_MASK 0x700000
#define BATTLE_ACTOR_HIT_DIR_DOWN 0x100000
#define BATTLE_ACTOR_HIT_DIR_UP 0x200000
// Both direction bits at once: what BattleUpdateActorStatus leaves in the field once
// hitReactionTimer has run out.
#define BATTLE_ACTOR_HIT_DIR_STOP 0x300000
// flags bit 24: BattleUpdateActorMoveInput keeps it set while the input direction points into
// the half-turn window behind the actor's facing; BattleActorTryBackstep refuses
// while it is set.
#define BATTLE_ACTOR_FLAG_FACING_AWAY 0x1000000
// flags bit 27: the actor is on the second player's side, so it drives gauge record 1,
// Player 2's vibration flag and the right-hand HUD column.
#define BATTLE_ACTOR_FLAG_PLAYER2 0x8000000
// The same bit as an index into the per-side tables.
#define BATTLE_ACTOR_SIDE(p) (((p)->flags >> 27) & 1)
// flags bits 29-30: the grid cell type BattleGetGridCellAtPosition reports for the actor's
// position, shifted in every frame by BattleActorUpdateGroundMovement.
#define BATTLE_ACTOR_FLAGS_GRID_CELL_MASK 0x60000000

typedef struct {
    u32 actionStarted : 1;
    u32 guardInput : 1;
    u32 guarding : 1;
    u32 guardFrames : 3;
    u32 comControlled : 1;
    u32 : 3;
    u32 releaseAnim : 1;
    u32 animFinished : 1;
    u32 modelChange : 1;
    u32 : 2;
    u32 dashing : 1;
    u32 prevDashing : 1; // dashing as of the previous frame
    u32 spinDir : 1;
    u32 grounded : 1;
    u32 spawningVertexEffects : 1;
    u32 hitDir : 3;
    u32 knockedOut : 1;
    u32 facingAway : 1;
    u32 snapNextAnim : 1;
    u32 attackActive : 1;
    u32 side : 1;
    u32 : 1;
    u32 gridCell : 2;
} ActorFlagBits;

typedef struct {
    u32 mode : 2;
    u32 prevMode : 2; // mode as of the previous frame; a change restarts the mode's effects and sound
    u32 knockbackLanded : 1;
    u32 litByAttacker : 1;
    u32 dashExhausted : 1;
} ActorStateBits;

#endif
