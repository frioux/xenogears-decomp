#include "common.h"
#include "main/game.h"
#include "system/math.h"
#include "field/main.h"
#include "field/camera.h"
#include "field/actor.h"
#include "field/script_vm.h"

extern s16 g_CamEyeMovementDuration[];
extern s16 g_CamAtMovementDuration[];
extern FieldCameraState D_800AF930;
extern s16 g_FieldCameraMode;
extern s32 g_FieldCameraSnapFrames[];
extern VECTOR g_CamAtMovementFrom;
extern VECTOR g_CamAtMovementTo;
extern VECTOR g_CamEyeMovementFrom;
extern VECTOR g_CamEyeMovementTo;
extern u16 g_CamMovementFlags;
extern VECTOR g_CamAtMovementCurrent;
extern VECTOR g_CamAtMovementDelta;
extern VECTOR g_CamEyeMovementCurrent;
extern VECTOR g_CamEyeMovementDelta;
extern VECTOR g_CameraEye;
extern VECTOR g_CameraEye2;
extern VECTOR g_CameraAt;
extern VECTOR g_CameraAt2;


void FieldScriptWaitForCameraMovement(void) {
    int targetFlags;
    int camMovementFlags;
    
    targetFlags = FieldScriptVMGetArgument(1);
    camMovementFlags = FIELD_CAMERA_AT_MOVEMENT_ACTIVE | FIELD_CAMERA_EYE_MOVEMENT_ACTIVE;
    
    // Is camera target movement done?
    if (g_CamAtMovementDuration[0] == 0) {
        camMovementFlags &= ~FIELD_CAMERA_AT_MOVEMENT_ACTIVE;
    }
    
    // Is camera position movement done?
    if (g_CamEyeMovementDuration[0] == 0) {
        camMovementFlags &= FIELD_CAMERA_AT_MOVEMENT_ACTIVE;
    }
    
    g_FieldScriptVMStopFlag = 1;

    // Advance instruction pointer only when certain camera movements are done
    if (!(camMovementFlags & targetFlags)) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
    }
}


void FieldScriptSetSceneAngleY(void) {
    s16 angleY;

    angleY = FieldScriptArgument1(1, SCRIPT_READ_U8_REL(3));
    g_Scene.sceneAngle.vy = angleY;
    g_Scene.sceneAngleYTarget = angleY;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 4;
}

void func_8008FB28(void) {
    D_800AF930.circleScale = 0x1000;
    D_800AF930.angleY = g_Scene.sceneAngle.vy;
    D_800AF930.dip = g_Scene.sceneDIP;
    D_800AF930.distance = ((s32)g_Scene.sceneScrZ * g_Scene.sceneScale) >> 12;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 1;
}

void FieldScriptSetCameraInterpolationMode(void) {
    g_FieldCameraMode = 1;
    g_FieldScriptMaxInstructionCount += 4;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 1;
    D_800AF930.circleScale = 0x1000;
    g_CamInterpolation.atStepDistance = 0xC;
    g_CamInterpolation.eyeStepDistance = 0xC;
    D_800AF930.distance = ((s32)g_Scene.sceneScrZ * g_Scene.sceneScale) >> 12;
    g_Scene.flags |= 0x8000;
    D_800AF930.angleY = g_Scene.sceneAngle.vy;
    D_800AF930.dip = g_Scene.sceneDIP;
}

// A volatile view of g_CamMovementFlags. Retail emits the flag read-modify-write
// between the Current and the Delta store groups; a plain u16 lets sched2 sink it
// past both, and a block barrier (which does pin it) splits the quotients' live
// ranges and costs a caller-saved register. A volatile store is not moved.
typedef struct {
    /* 0x0 */ volatile u16 flags;
} FieldCamMovementFlagsView;
extern FieldCamMovementFlagsView g_CamMovementFlagsView __asm__("g_CamMovementFlags");

// An unbounded-array view of g_FieldCameraMode: only this spelling keeps the mode
// address in a callee-saved register across the FieldScriptVMGetArgument call.
extern s16 g_FieldCameraModeTable[] __asm__("g_FieldCameraMode");

// The scene flag word, declared volatile so retail's read-modify-write keeps the
// address in the instruction instead of cse-ing it into a base register.
typedef struct {
    /* 0x0  */ u8 unk0[0x48];
    /* 0x48 */ volatile s32 flags;
} FieldSceneFlagsView;
extern FieldSceneFlagsView g_SceneFlags __asm__("g_Scene");

// A second declaration of the movement destination vectors, so cse does not
// promote their address into a callee-saved register across the VectorNormal
// call: retail re-forms lui/lw at each use instead.
extern VECTOR g_MovementToView __asm__("g_CamAtMovementTo");
extern VECTOR g_EyeMovementToView __asm__("g_CamEyeMovementTo");

void FieldScriptUpdateCameraMode(void) {
    s32 value;
    s16* pMode;

    pMode = g_FieldCameraModeTable;
    switch (*pMode) {
    case 0:
        g_SceneFlags.flags &= 0x7FFF;
        g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
        return;
    case 1:
        value = FieldScriptVMGetArgument(1);
        if (value == 0) {
            *pMode = 0;
            g_SceneFlags.flags &= 0x7FFF;
            g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
            g_FieldCameraSnapFrames[0] = 2;
        } else {
            *pMode = 2;
            g_CamInterpolation.atStepDistance = value;
            g_CamInterpolation.eyeStepDistance = value;
        }
        break;
    case 2:
        return;
    default:
        return;
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}



void FieldScriptSetCameraInterpolationStep(void) {
    g_CamInterpolation.atStepDistance = FieldScriptVMGetArgument(1);
    g_CamInterpolation.eyeStepDistance = FieldScriptVMGetArgument(3);
    
    if (g_CamInterpolation.atStepDistance == 0) {
        g_CamInterpolation.atStepDistance = 1;
    }
    if (g_CamInterpolation.eyeStepDistance == 0) {
        g_CamInterpolation.eyeStepDistance = 1;
    }
    g_FieldScriptMaxInstructionCount += 1;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
}

// Reset initial camera target movement to current camera target
void FieldScriptResetCameraTargetMovement(void) {
    g_CamAtMovementFrom.vx = g_CameraAt2.vx;
    g_CamAtMovementFrom.vy = g_CameraAt2.vy;
    g_CamAtMovementFrom.vz = g_CameraAt2.vz;
    g_FieldScriptMaxInstructionCount++;
    g_FieldScriptVMCurActor->scriptInstructionPointer++;
}

void FieldScriptSetCameraTargetMovementFrom(void) {
    g_CamAtMovementFrom.vx = CONV_FROM_GTE(FieldScriptArgument1(ARG(1), SCRIPT_READ_U8_REL(7)));
    g_CamAtMovementFrom.vz = CONV_FROM_GTE(FieldScriptArgument2(ARG(2), SCRIPT_READ_U8_REL(7))); 
    g_CamAtMovementFrom.vy = CONV_FROM_GTE(FieldScriptArgument3(ARG(3), SCRIPT_READ_U8_REL(7)));
    g_FieldScriptMaxInstructionCount += 1;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 8;
}

// Set initial camera target movement to position of an actor
void FieldScriptSetCameraTargetMovementDestToActor(void) {
    ActorData* pActor = g_FieldActors[FieldScriptVMGetActorIndexOrDefault(1)].pActorData;
    g_CamAtMovementTo.vx = pActor->position.vx;
    g_CamAtMovementTo.vy = pActor->position.vy;
    g_CamAtMovementTo.vz = pActor->position.vz;  
    g_FieldScriptMaxInstructionCount += 1;    
    g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
}

void FieldScriptSetCameraTargetMovementDest(void) {
    g_CamAtMovementTo.vx = CONV_FROM_GTE(FieldScriptArgument1(ARG(1), SCRIPT_READ_U8_REL(7)));
    g_CamAtMovementTo.vz = CONV_FROM_GTE(FieldScriptArgument2(ARG(2), SCRIPT_READ_U8_REL(7)));
    g_CamAtMovementTo.vy = CONV_FROM_GTE(FieldScriptArgument3(ARG(3), SCRIPT_READ_U8_REL(7)));
    g_FieldScriptMaxInstructionCount += 1;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 8;
}

// Reset initial camera position movement to current camera position
void FieldScriptResetCameraPosMovement(void) {
    g_CamEyeMovementFrom.vx = g_CameraEye2.vx;
    g_CamEyeMovementFrom.vy = g_CameraEye2.vy;
    g_CamEyeMovementFrom.vz = g_CameraEye2.vz;
    g_FieldScriptMaxInstructionCount += 1;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 1;
}

void FieldScriptSetCameraPosMovementFrom(void) {
    g_CamEyeMovementFrom.vx = CONV_FROM_GTE(FieldScriptArgument1(ARG(1), SCRIPT_READ_U8_REL(7)));
    g_CamEyeMovementFrom.vz = CONV_FROM_GTE(FieldScriptArgument2(ARG(2), SCRIPT_READ_U8_REL(7))); 
    g_CamEyeMovementFrom.vy = CONV_FROM_GTE(FieldScriptArgument3(ARG(3), SCRIPT_READ_U8_REL(7)));
    g_FieldScriptMaxInstructionCount += 1;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 8;
}

void FieldScriptSetCameraPosMovementDestToActor(void) {
    ActorData* pActor = g_FieldActors[FieldScriptVMGetActorIndexOrDefault(1)].pActorData;
    g_CamEyeMovementTo.vx = pActor->position.vx;
    g_CamEyeMovementTo.vy = pActor->position.vy;
    g_CamEyeMovementTo.vz = pActor->position.vz;  
    g_FieldScriptMaxInstructionCount += 1;    
    g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
}

void FieldScriptSetCameraPosMovementDest(void) {
    g_CamEyeMovementTo.vx = CONV_FROM_GTE(FieldScriptArgument1(ARG(1), SCRIPT_READ_U8_REL(7)));
    g_CamEyeMovementTo.vz = CONV_FROM_GTE(FieldScriptArgument2(ARG(2), SCRIPT_READ_U8_REL(7)));
    g_CamEyeMovementTo.vy = CONV_FROM_GTE(FieldScriptArgument3(ARG(3), SCRIPT_READ_U8_REL(7)));
    g_FieldScriptMaxInstructionCount += 1;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 8;
}

void FieldScriptResetCameraMovements(void) {
    g_CamAtMovementFrom.vx = g_CameraAt2.vx;
    g_CamAtMovementFrom.vy = g_CameraAt2.vy;
    g_CamAtMovementFrom.vz = g_CameraAt2.vz;
    
    g_CamAtMovementTo.vx = g_CameraAt2.vx;
    g_CamAtMovementTo.vy = g_CameraAt2.vy;
    g_CamAtMovementTo.vz = g_CameraAt2.vz;

    g_CamEyeMovementFrom.vx = g_CameraEye2.vx;
    g_CamEyeMovementFrom.vy = g_CameraEye2.vy;
    g_CamEyeMovementFrom.vz = g_CameraEye2.vz;
    
    g_CamEyeMovementTo.vx = g_CameraEye2.vx;
    g_CamEyeMovementTo.vy = g_CameraEye2.vy;
    g_CamEyeMovementTo.vz = g_CameraEye2.vz;
    
    g_FieldScriptMaxInstructionCount += 1;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 1;
}

// Start a camera movement. The low nibble of the first argument byte selects
// which of the four movement vectors is started, the high bit snaps the current
// camera to the movement's starting point.
// Best: 82.87% (1604 bytes against retail 1620; 401 vs 405 insns). Re-measured
// this round; the body below is the measured one.
// - LEFT: EVERY ARM IS EXACTLY ONE INSTRUCTION SHORT (measured from the branch
//   targets: case 0 starts at +0x74 in both, case 2 at +0x198 retail / +0x194
//   ours, case 3 +0x350 / +0x348, case 1 +0x504 / +0x4f8, tail +0x620 / +0x610).
//   The missing insn is the load-delay nop behind the g_FieldScriptVMCurScriptData
//   load in the trailing if: retail puts the g_CamMovementFlags read-modify-write
//   between the Current and the Delta store groups, so its lw is followed by
//   nop / addu, while ours sinks the ori/sh past both store groups, the store
//   fills the delay slot and the nop is unnecessary. 4 arms x 4 bytes = the whole
//   16-byte deficit.
// - STATEMENT ORDER IS NOT A LEVER (measured this round): moving
//   "g_CamMovementFlagsView.flags = g_CamMovementFlags | FIELD_CAMERA_AT_MOVEMENT_ACTIVE;" from before the
//   Current stores to after the Delta stores compiles to a byte-identical object
//   (same 82.87% / 1604 bytes). gcc places that store itself, so no reordering of
//   the C can move it.
// - The old note blamed the speed arms duration store for the 16 bytes: WRONG.
//   Cases 2 and 3 already emit retail form lui at,%hi / sh %lo(Duration)(at).
// - Confirmed again: the durations must be declared as arrays and read as
//   g_...Duration[0]; retail reaches all three divides of case 0/1 through one
//   address register (la a0,Duration; lh v0,0(a0) reused) which the scalar and the
//   s16* local both lose.
// - The speed arms hoist la $s1,g_CamAtMovementTo where retail re-forms the
//   address per use (lui/lw, twice). Instruction count is equal, so it is not the
//   deficit, but it is one more allocator divergence.
// - Every arm is a full permutation of retail register assignment (case 0: retail
//   X/Y/Z = a1/a0/v1 and the From words = t1/t0/a3, ours s1/a0/v1 and a3/a2/a1).
//   The prologue and the switch dispatch are instruction-identical up to the first
//   lw of case 0, so the residual is a global-alloc/sched lottery, not a source
//   shape. Needs a permuter job, not a hand job.
// - Measured this round: gcc-2.6.0 77.19 (worse), gcc-2.7.2-cdk compile-failed.
// - Earlier rounds on this body: two permuter runs PERMUTER_NONE base=304,
//   per-arm += 3 copies 94.10 (no cross-jumping in 2.7.2).
// - The switch needs the source case order 0, 2, 3, 1 to reproduce retail block
//   layout; do not sort it.
// ROUND 533 re-measure of the same body: 82.87% / 1604 bytes / 401 insns (retail
// 1620 / 405), so the note is current and the 16 bytes are the four scriptdata
// load-delay nops, one per arm (retail `lw v1,%lo(g_FieldScriptVMCurScriptData)`
// then `nop` then `addu`; ours puts the flag `sh` in that slot).
// - cc1 SCHEDULES THE FLAG READ-MODIFY-WRITE, so its source position is not a
//   lever in ANY arm, and this is why the two source orders measured identical:
//   case 2/3 already write `g_CamMovementFlags |= ...` BETWEEN the Current and
//   the Delta stores and cc1 still emits lhu before the Current stores and
//   ori/sh after the Delta stores; case 0/1 write it BEFORE the Current stores
//   and get the same emitted shape. Nothing in the C moves it.
// - Preset screened again this round with try_flags.sh on this body: -G0 82.87
//   (identical), -O3 82.87, gcc-2.6.0 77.19, gcc-2.7.2-cdk 62.80. Not a preset
//   question; retail's split lhu ... ori is the scheduler's placement under its
//   own register pressure, plus a full four-arm register permutation (retail
//   case 0 X/Y/Z = a1/a0/v1 with the From words in t1/t0/a3).
// ROUND 634: THE 16-BYTE DEFICIT IS CLOSED. Retail's 1620 bytes / 405 insns are
// reached by one empty `do { } while (0);` after EACH arm's Current-store group
// (before the `g_CamMovementFlags |= ...` statement in cases 2/3, after it in 0/1):
// the block boundary pins the flags read-modify-write between the Current and the
// Delta store groups as retail has it, so the trailing `SCRIPT_READ_U8_REL(1)` load
// no longer has a flag store to fill its load-delay slot and the nop comes back -
// one instruction per arm, exactly the whole deficit (measured: 1604 -> 1620 bytes,
// 401 -> 405 insns).
// Best LINKABLE body: 77.15% / 1620 bytes / 405 insns (below), every hunk a REGISTER
// permutation of retail's exact instruction stream, plus the case 2/3 mult/mflo
// order. What the barrier costs: the divide results now cross a block boundary, so
// offsetX lands in $s1 (retail $a1) and the case 0 From words move a3/a1/a0 (retail
// t1/t0/a3); retail's own block has no boundary, so its sched2 put the flag store
// between the two store groups by itself and kept everything caller-saved.
// Higher-scoring but UNLINKABLE intermediate: 84.50% / 1608 bytes / 402 insns, the
// same body with the barrier in case 0/1 only - do not chase that number, it is
// 12 bytes short and can never match.
// Also measured this round on the all-barrier body: moving the case 2/3 flags
// statement ABOVE the Current stores (so its `lhu` stays in the first block, which
// is retail's order there) is 78.01% / 1636 bytes / 407 insns - two instructions
// over, so the `lhu` must stay with its store in the second block.
// Earlier rounds (still valid): two permuter runs PERMUTER_NONE base=304; presets
// flat (2.6.0 77.19, cdk 62.80, -G0 and -O3 identical); statement order alone is
// not a lever. NEXT HANDLE: the register permutation on the 1620-byte body - a
// 3-minute permuter run from THIS body (it now has retail's exact size, so a 0
// is reachable); the barrier positions are load-bearing and must not be deleted.
// ROUND 643 harness: re-measured 77.21% / 1620 bytes / 405 insns (retail 1620/405), the exact-size barrier body plus two permuter edits. Four permuter runs total (2 this round: PERMUTER_BETTER base=7170 best=6590, then base=6590 best=6305) moved 77.15 -> 77.20 -> 77.21%; the winning edits only recycle dead locals (offsetY = normalized.vz before the case 2 vz delta; newVar = pFrom->vz before the case 3 Current store), i.e. pure allocator nudges, 286 differing lines remain and every one is a register name.
//   MEASURED THIS ROUND: the flag store's position is not a source-order lever in ANY spelling (flag statement before the divides, between Current and Delta, or after the Delta stores all compile byte-identically), and the barrier is the only thing that moves it: with the barriers removed from cases 0/1 alone the body is 403 insns / 1612 bytes (77.31% - DEAD END, 2 insns short of retail, unlinkable) even though the flag statement sits exactly where retail emits it. So case 0 and case 1 each need a block boundary between Current and Delta, and that boundary is what pushes offsetX out of caller-saved registers (mflo s1 where retail has mflo a1) because the divide results then span a block; retail has NO boundary there (its sched2 put the flag store between the two store groups by itself) and keeps every value caller-saved. That is the whole residual: retail's exact instruction stream at retail's exact size, permuted.
//   NEXT HANDLE: nothing left in the source. A 405-insn switch arm sequence with 286 permuted register names needs either a compiler whose sched2 places a dependent-free store earlier in the same block, or an allocator that will home a block-crossing value in a caller-saved register; presets screened flat (2.6.0 77.19, cdk 62.80, -G0 and -O3 identical to Default).
// ROUND 662: THE FLAG-STORE PLACEMENT IS SOLVED. Park is now 90.12% / 1620 bytes /
// 405 insns (retail 1620 / 405); every remaining line is a register name plus two
// displaced loads.
// - WHAT DID IT: the flags read-modify-write goes through the volatile view
//   FieldCamMovementFlagsView declared above. A volatile store is not sunk, so
//   retail's `lhu` ... `ori` / `sh` lands between the Current and the Delta store
//   groups WITHOUT a block boundary. That makes the four `do { } while (0);`
//   barriers of the previous park unnecessary - and the barriers were the entire
//   problem: they split the three quotient live ranges across two blocks, which is
//   what pushed the first quotient into a callee-saved register (mflo s1).
//   The view is load-bearing; do not delete it when un-parking.
// - MEASURED on this body, all at 1620 bytes / 405 insns: 90.12 with
//   `flags = g_CamMovementFlags | AT_ACTIVE` (plain read, volatile write) and
//   90.12 with `flags |= AT_ACTIVE` - byte-identical. The statement's source
//   position (before the Current stores, after them, before the divides) is inert;
//   the scheduler places the load itself. Confirmed again this round.
// - RESIDUAL, NAMED: `mflo s1` for the first quotient (retail `mflo a1`), and the
//   `lhu g_CamMovementFlags` + `lw g_FieldScriptVMCurActor` pair is emitted after
//   the Current stores where retail has it before them. Instruction stream is
//   otherwise retail's exactly.
// - TRIED this round on this body: one 2-minute permuter run (its RESULT line was
//   lost to a tail cut; the candidate shown was an inline_fn rewrite of the
//   subtractions, not ported); statement positions (inert); volatile |= against
//   plain-read/volatile-write (identical). No permuter run has yet seen a body at
//   retail's size with the flag store already in place - a fresh run is the next
//   handle, not a dead end.
// - STILL VALID from earlier rounds, measured on the old 77% barrier body: presets
//   flat (2.6.0 77.19, cdk 62.80, -G0 and -O3 byte-identical), two earlier
//   permuter runs PERMUTER_NONE base=304, the switch's source case order must stay
//   0, 2, 3, 1 to reproduce retail's block layout, and the durations must stay
//   arrays read as g_...Duration[0] (retail reaches all three case-0 divides
//   through one address register).
// ROUND 671: 96.63% / 1620 bytes / 405 insns (retail 1620/405) - MEASURED, up from the old 90.12 park. Residual is SIX lines in two arms: cc1 cse promotes the address of the To VECTOR into $s1 at the top of case 2 and case 3 (lui s1,%hi(g_CamAtMovementTo) / addiu s1,s1,%lo, then 'lw v0,0(s1)' in the magnitude block) where retail re-forms 'lui v1,%hi / lw v1,%lo' at both offset-0 uses; every other instruction in those arms is identical. WHAT CLOSED 90.12 -> 96.63 (all at retail's exact size, each step measured): (1) 90.12 -> 93.00: case 0's three quotients get BLOCK-SCOPED locals (offsetVx/offsetVy/offsetVz declared inside case 0). They were function-scope locals shared with cases 1/2/3, so one pseudo served all four arms and global_alloc homed the first quotient in $s1 (retail $a1); per-arm locals give retail's mflo a1 / a0 / v1 verbatim and case 0 became instruction-identical. (2) 93.00 -> 94.95: case 2's 'offsetY = normalized.vz;' copy deleted (a permuter leftover) - Delta.vz reads normalized.vz directly as retail does. (3) 94.95 -> 96.62: case 1 gets its own block-scoped eyeOffsetVx/Vy/Vz, same lever as (1); case 1 became instruction-identical. (4) 96.62 -> 96.63: case 3's 'newVar = pFrom->vz; Current.vz = newVar;' permuter leftover deleted, which closed case 3's t0/t1 hand-out swap (From.vy vs From.vz) and moved 'mflo a3' / 'lw v1,0x28(sp)' into retail's slots. So THE WHOLE FUNCTION IS NOW INSTRUCTION-IDENTICAL TO RETAIL EXCEPT the two cse address promotions. TRIED ON THE RESIDUAL (each measured, all dead): an arm-scoped 'VECTOR* pTo = &g_CamAtMovementTo;' in case 2 compiles BYTE-IDENTICALLY to the symbol form (96.63, the promotion survives); 'do { } while (0);' around each of case 2's three direction stores is 90.76 / 1624 bytes / 406 insns (one instruction over, worse); the two offset-0 uses are the trigger (cases 0 and 1 have one use each of To.vx and do NOT promote), so the lever to hunt is a spelling that makes the magnitude call's To.vx a different cse expression without costing an instruction - every pointer spelling that does so needs its own lui/addiu and is therefore 4 bytes over. NEXT HANDLE: a permuter run from THIS body (retail's exact size, 6 differing lines), which no run has yet seen; the old 'presets are flat' measurements still stand.
void FieldScriptStartCameraMovement(void) {
    VECTOR direction;
    VECTOR normalized;
    s16 duration;
    s32 speed;
    s32 offsetX;
    s32 offsetY;
    s32 offsetZ;
    s32 newVar;
    u8 movementType;

    movementType = SCRIPT_READ_U8_REL(1) & 0xF;
    switch (movementType) {
    case 0: {
        s32 offsetVx;
        s32 offsetVy;
        s32 offsetVz;

        duration = FieldScriptVMGetArgument(2);
        g_CamAtMovementDuration[0] = duration;
        if (duration == 0) {
            g_CamAtMovementDuration[0] = duration + 1;
            g_CamInterpolation.atStepDistance = 1;
        }
        offsetVx = (g_CamAtMovementTo.vx - g_CamAtMovementFrom.vx) / g_CamAtMovementDuration[0];
        offsetVy = (g_CamAtMovementTo.vy - g_CamAtMovementFrom.vy) / g_CamAtMovementDuration[0];
        offsetVz = (g_CamAtMovementTo.vz - g_CamAtMovementFrom.vz) / g_CamAtMovementDuration[0];
        g_CamAtMovementCurrent.vx = g_CamAtMovementFrom.vx;
        g_CamAtMovementCurrent.vy = g_CamAtMovementFrom.vy;
        g_CamAtMovementCurrent.vz = g_CamAtMovementFrom.vz;
        g_CamMovementFlagsView.flags = g_CamMovementFlags | FIELD_CAMERA_AT_MOVEMENT_ACTIVE;
        g_CamAtMovementDelta.vx = offsetVx;
        g_CamAtMovementDelta.vy = offsetVy;
        g_CamAtMovementDelta.vz = offsetVz;
        if (SCRIPT_READ_U8_REL(1) & 0x80) {
            g_CameraAt.vx = g_CamAtMovementFrom.vx;
            g_CameraAt.vy = g_CamAtMovementFrom.vy;
            g_CameraAt.vz = g_CamAtMovementFrom.vz;
        }
        break;
    }
    case 2: {
        VECTOR* pFrom = &g_CamAtMovementFrom;
        s32 deltaVz;

        direction.vx = CONV_TO_GTE(pFrom->vx - g_CamAtMovementTo.vx);
        direction.vy = CONV_TO_GTE(pFrom->vy - g_CamAtMovementTo.vy);
        direction.vz = CONV_TO_GTE(pFrom->vz - g_CamAtMovementTo.vz);
        VectorNormal(&direction, &normalized);
        offsetX = FieldGetVec3Magnitude(
            CONV_TO_GTE(pFrom->vx - g_MovementToView.vx),
            CONV_TO_GTE(pFrom->vy - g_MovementToView.vy),
            CONV_TO_GTE(pFrom->vz - g_MovementToView.vz));
        speed = FieldScriptVMGetArgument(2);
        deltaVz = normalized.vz;
        g_CamAtMovementCurrent.vx = pFrom->vx;
        g_CamAtMovementCurrent.vy = pFrom->vy;
        g_CamAtMovementCurrent.vz = pFrom->vz;
        g_CamMovementFlagsView.flags = g_CamMovementFlags | FIELD_CAMERA_AT_MOVEMENT_ACTIVE;
        g_CamAtMovementDelta.vx = -(normalized.vx * speed) << 4;
        g_CamAtMovementDelta.vy = -(normalized.vy * speed) << 4;
        g_CamAtMovementDelta.vz = -(deltaVz * speed) << 4;
        g_CamAtMovementDuration[0] = offsetX / speed;
        if (SCRIPT_READ_U8_REL(1) & 0x80) {
            g_CameraAt.vx = pFrom->vx;
            g_CameraAt.vy = pFrom->vy;
            g_CameraAt.vz = pFrom->vz;
        }
        break;
    }
    case 3: {
        VECTOR* pFrom = &g_CamEyeMovementFrom;
        s32 deltaVz;

        direction.vx = CONV_TO_GTE(pFrom->vx - g_CamEyeMovementTo.vx);
        direction.vy = CONV_TO_GTE(pFrom->vy - g_CamEyeMovementTo.vy);
        direction.vz = CONV_TO_GTE(pFrom->vz - g_CamEyeMovementTo.vz);
        VectorNormal(&direction, &normalized);
        offsetX = FieldGetVec3Magnitude(
            CONV_TO_GTE(pFrom->vx - g_EyeMovementToView.vx),
            CONV_TO_GTE(pFrom->vy - g_EyeMovementToView.vy),
            CONV_TO_GTE(pFrom->vz - g_EyeMovementToView.vz));
        speed = FieldScriptVMGetArgument(2);
        deltaVz = normalized.vz;
        g_CamEyeMovementCurrent.vx = pFrom->vx;
        g_CamEyeMovementCurrent.vy = pFrom->vy;
        g_CamEyeMovementCurrent.vz = pFrom->vz;
        g_CamMovementFlagsView.flags = g_CamMovementFlags | FIELD_CAMERA_EYE_MOVEMENT_ACTIVE;
        g_CamEyeMovementDelta.vx = -(normalized.vx * speed) << 4;
        g_CamEyeMovementDelta.vy = -(normalized.vy * speed) << 4;
        g_CamEyeMovementDelta.vz = -(deltaVz * speed) << 4;
        g_CamEyeMovementDuration[0] = offsetX / speed;
        if (SCRIPT_READ_U8_REL(1) & 0x80) {
            g_CameraEye.vx = pFrom->vx;
            g_CameraEye.vy = pFrom->vy;
            g_CameraEye.vz = pFrom->vz;
        }
        break;
    }
    case 1: {
        s32 eyeOffsetVx;
        s32 eyeOffsetVy;
        s32 eyeOffsetVz;

        duration = FieldScriptVMGetArgument(2);
        g_CamEyeMovementDuration[0] = duration;
        if (duration == 0) {
            g_CamEyeMovementDuration[0] = duration + 1;
            g_CamInterpolation.eyeStepDistance = 1;
        }
        eyeOffsetVx = (g_CamEyeMovementTo.vx - g_CamEyeMovementFrom.vx) / g_CamEyeMovementDuration[0];
        eyeOffsetVy = (g_CamEyeMovementTo.vy - g_CamEyeMovementFrom.vy) / g_CamEyeMovementDuration[0];
        eyeOffsetVz = (g_CamEyeMovementTo.vz - g_CamEyeMovementFrom.vz) / g_CamEyeMovementDuration[0];
        g_CamMovementFlagsView.flags = g_CamMovementFlags | FIELD_CAMERA_EYE_MOVEMENT_ACTIVE;
        g_CamEyeMovementCurrent.vx = g_CamEyeMovementFrom.vx;
        g_CamEyeMovementCurrent.vy = g_CamEyeMovementFrom.vy;
        g_CamEyeMovementCurrent.vz = g_CamEyeMovementFrom.vz;
        g_CamEyeMovementDelta.vx = eyeOffsetVx;
        g_CamEyeMovementDelta.vy = eyeOffsetVy;
        g_CamEyeMovementDelta.vz = eyeOffsetVz;
        if (SCRIPT_READ_U8_REL(1) & 0x80) {
            g_CameraEye.vx = g_CamEyeMovementFrom.vx;
            g_CameraEye.vy = g_CamEyeMovementFrom.vy;
            g_CameraEye.vz = g_CamEyeMovementFrom.vz;
        }
        break;
    }
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 4;
}













// Write the current interpolated value
void FieldScriptWriteCurCameraTarget(void) {
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(1), CONV_TO_GTE(g_CameraAt.vx));
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(2), CONV_TO_GTE(g_CameraAt.vz));
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(3), CONV_TO_GTE(g_CameraAt.vy));
    g_FieldScriptMaxInstructionCount++;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 7;
}

// Write the current interpolated value
void FieldScriptWriteCurCameraPosition(void) {
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(1), CONV_TO_GTE(g_CameraEye.vx));
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(2), CONV_TO_GTE(g_CameraEye.vz));
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(3), CONV_TO_GTE(g_CameraEye.vy));
    g_FieldScriptMaxInstructionCount++;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 7;
}

// Write the target / desired value
void FieldScriptWriteCameraTweenTarget(void) {
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(1), CONV_TO_GTE(g_CameraAt2.vx));
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(2), CONV_TO_GTE(g_CameraAt2.vz));
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(3), CONV_TO_GTE(g_CameraAt2.vy));
    g_FieldScriptMaxInstructionCount++;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 7;
}

// Write the target / desired value
void FieldScriptWriteCameraTweenPosition(void) {
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(1), CONV_TO_GTE(g_CameraEye2.vx));
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(2), CONV_TO_GTE(g_CameraEye2.vz));
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(3), CONV_TO_GTE(g_CameraEye2.vy));
    g_FieldScriptMaxInstructionCount++;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 7;
}

void FieldScriptWriteOrSetCameraAngleY(void) {
    if (SCRIPT_READ_U8_REL(3) == 0) {
        FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(1), D_800AF930.angleY);
    } else {
        D_800AF930.angleY = FieldScriptVMGetInstructionArgument(1);
    }
    g_FieldScriptMaxInstructionCount += 1;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 4;
}

void FieldScriptWriteOrSetCameraDIP(void) {
    if (SCRIPT_READ_U8_REL(3) == 0) {
        FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(1), D_800AF930.dip);
    } else {
        D_800AF930.dip = FieldScriptVMGetInstructionArgument(1);
    }
    g_FieldScriptMaxInstructionCount += 1;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 4;
}

void FieldScriptWriteOrSetCameraDistance(void) {
    if (SCRIPT_READ_U8_REL(3) == 0) {
        FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(1), D_800AF930.distance);
    } else {
        D_800AF930.distance = SCRIPT_IMM_ARG(1);
    }
    g_FieldScriptMaxInstructionCount += 1;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 4;
}

void FieldScriptWriteCameraDistanceDipAndAngle(void) {
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(1), D_800AF930.angleY);
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(2), D_800AF930.dip);
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(3), D_800AF930.distance);
    g_FieldScriptMaxInstructionCount += 1;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 7;
}

void FieldScriptWriteCameraMovementDestAnglesAndDistance(void) {
    VECTOR camAtDest;
    VECTOR camEyeDest;
    s32 yaw;
    s32 pitch;
    s32 halfDistance;
    long distance;
    u16 yawAngle;
    int pitchAngle;

    camAtDest.vx = g_CamAtMovementTo.vx;
    camAtDest.vy = g_CamAtMovementTo.vy;
    camAtDest.vz = g_CamAtMovementTo.vz;
    camEyeDest.vx = g_CamEyeMovementTo.vx;
    camEyeDest.vy = g_CamEyeMovementTo.vy;
    camEyeDest.vz = g_CamEyeMovementTo.vz;
    
    // Compute the half distance between the destination camera position and destination
    // camera target of the camera movement
    distance = FieldGetVec3Magnitude(
        CONV_TO_GTE(g_CamEyeMovementTo.vx - g_CamAtMovementTo.vx), 
        CONV_TO_GTE(g_CamEyeMovementTo.vy - g_CamAtMovementTo.vy), 
        CONV_TO_GTE(g_CamEyeMovementTo.vz - g_CamAtMovementTo.vz)
    );
    halfDistance = distance / 2;
    
    D_800AF930.circleScale = 0x1000;

    // Cursed angle math
    yawAngle = ratan2(camAtDest.vz - camEyeDest.vz, camAtDest.vx - camEyeDest.vx);
    yaw = PSX_ANGLE((-yawAngle & 0xFFFF) - PSX_DEGREES(90));

    pitchAngle = -ratan2(
        FieldGetVec2Magnitude(
            CONV_TO_GTE(camEyeDest.vx - camAtDest.vx), 
            CONV_TO_GTE(camEyeDest.vz - camAtDest.vz)
        ), 
        CONV_TO_GTE(camAtDest.vy - camEyeDest.vy)
    );
    pitch = ((pitchAngle * 360) >> 12) + 91;
    
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(1), yaw);
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(2), pitch);
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(3), halfDistance);
    
    g_FieldScriptMaxInstructionCount += 1;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 7;
}

void FieldRotateVectorAroundPointY(VECTOR* pTarget, VECTOR* pParameter, s32 angle) {
    MATRIX matrix;
    VECTOR difference;
    VECTOR vecResult;
    SVECTOR rot;

    rot.vx = 0;
    rot.vy = angle;
    rot.vz = 0;
    PushMatrix();
    RotMatrix(&rot, &matrix);
    difference.vx = pParameter->vx - pTarget->vx;
    difference.vy = pParameter->vy - pTarget->vy;
    difference.vz = pParameter->vz - pTarget->vz;
    ApplyMatrixLV(&matrix, &difference, &vecResult);
    pTarget->vx = vecResult.vx + pParameter->vx;
    pTarget->vz = vecResult.vz + pParameter->vz;
    PopMatrix();
}

void FieldScriptWriteRotatedCirclePointFromArgs(void) {
    VECTOR parameter;
    VECTOR vecResult;
    s32 angle;
    s32 temp;
    s32 factor;
    s32 yAngle;

    parameter.vx = CONV_FROM_GTE(FieldScriptArgument1(1, SCRIPT_READ_U8_REL(0xD)));
    parameter.vz = CONV_FROM_GTE(FieldScriptArgument2(3, SCRIPT_READ_U8_REL(0xD)));
    parameter.vy = CONV_FROM_GTE(FieldScriptArgument3(5, SCRIPT_READ_U8_REL(0xD)));
    yAngle = FieldScriptArgument4(7, SCRIPT_READ_U8_REL(0xD));
    temp = FieldScriptArgument5(9, SCRIPT_READ_U8_REL(0xD));
    factor = FieldScriptArgument6(0xB, SCRIPT_READ_U8_REL(0xD));

    // 0xC00 = 270 degrees
    angle = ((temp * 0xB60) >> 8) + 0xC00;

    // (number << 5) >> 0x10 is division by 0x800 = 180 degrees
    vecResult.vy = ((-((rsin(angle) * factor) << 5) >> 0x10) * D_800AF930.circleScale * 0x10) + parameter.vy;
    vecResult.vz = ((((rcos(angle) * factor) << 5) >> 0x10) * D_800AF930.circleScale * 0x10) + parameter.vz;
    vecResult.vx = parameter.vx;

    FieldRotateVectorAroundPointY(&vecResult, &parameter, yAngle);

    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG_ALIGNED(7), vecResult.vx >> 0x10);
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG_ALIGNED(8), vecResult.vz >> 0x10);
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG_ALIGNED(9), vecResult.vy >> 0x10);

    g_FieldScriptMaxInstructionCount += 1;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 0x14;
}

void FieldScriptWriteRotatedCirclePointFromMovement(void) {
    VECTOR parameter;
    VECTOR vecResult;
    s32 angle;
    s32 temp_s1;
    s32 factor;
    s32 yAngle;
    u8 parameterType;

    parameterType = SCRIPT_READ_U8_REL(1);
    switch (parameterType) {
    case 0:
        parameter.vx = g_CamAtMovementFrom.vx;
        parameter.vy = g_CamAtMovementFrom.vy;
        parameter.vz = g_CamAtMovementFrom.vz;
        break;
    case 1:
        parameter.vx = g_CamAtMovementTo.vx;
        parameter.vy = g_CamAtMovementTo.vy;
        parameter.vz = g_CamAtMovementTo.vz;
        break;
    case 2:
        parameter.vx = g_CamEyeMovementFrom.vx;
        parameter.vy = g_CamEyeMovementFrom.vy;
        parameter.vz = g_CamEyeMovementFrom.vz;
        break;
    case 3:
        parameter.vx = g_CamEyeMovementTo.vx;
        parameter.vy = g_CamEyeMovementTo.vy;
        parameter.vz = g_CamEyeMovementTo.vz;
        break;
    }
    
    yAngle = FieldScriptArgument1(2, SCRIPT_READ_U8_REL(8));
    temp_s1 = FieldScriptArgument2(4, SCRIPT_READ_U8_REL(8));
    factor = FieldScriptArgument3(6, SCRIPT_READ_U8_REL(8));
    
    // 0xC00 = 270 degrees
    angle = ((temp_s1 * 0xB60) >> 8) + 0xC00;

    // (number << 5) >> 0x10 is division by 0x800 = 180 degrees
    vecResult.vy = ((-((rsin(angle) * factor) << 5) >> 0x10) * D_800AF930.circleScale * 0x10) + parameter.vy;
    vecResult.vz = ((((rcos(angle) * factor) << 5) >> 0x10) * D_800AF930.circleScale * 0x10) + parameter.vz;
    vecResult.vx = parameter.vx;

    // Rotate difference between parameter value and the result vector by Y angle,
    // then we add it to parameter and set our result vector to it
    FieldRotateVectorAroundPointY(&vecResult, &parameter, yAngle);
    
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(5), vecResult.vx >> 0x10);
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(6), vecResult.vz >> 0x10);
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(7), vecResult.vy >> 0x10);
    
    g_FieldScriptMaxInstructionCount += 1;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 15;
}

void FieldScriptWriteCameraMovementParameter(void) {
    int mode;
    VECTOR movementParam;

    mode = SCRIPT_READ_U8_REL(1);
    switch (mode) { 
        case 0:
            movementParam.vx  = g_CamAtMovementFrom.vx;
            movementParam.vy = g_CamAtMovementFrom.vy;
            movementParam.vz = g_CamAtMovementFrom.vz;
            break;
        case 1:
            movementParam.vx  = g_CamAtMovementTo.vx;
            movementParam.vy = g_CamAtMovementTo.vy;
            movementParam.vz = g_CamAtMovementTo.vz;
            break;
        case 2:
            movementParam.vx  = g_CamEyeMovementFrom.vx;
            movementParam.vy = g_CamEyeMovementFrom.vy;
            movementParam.vz = g_CamEyeMovementFrom.vz;
            break;
        case 3:
            movementParam.vx  = g_CamEyeMovementTo.vx;
            movementParam.vy = g_CamEyeMovementTo.vy;
            movementParam.vz = g_CamEyeMovementTo.vz;
            break;
    }
    
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG_ALIGNED(1), CONV_TO_GTE(movementParam.vx));
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG_ALIGNED(2), CONV_TO_GTE(movementParam.vz));
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG_ALIGNED(3), CONV_TO_GTE(movementParam.vy));

    g_FieldScriptMaxInstructionCount += 1;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 8;
}

void FieldScriptSetCameraMovementParameter(void) {
    VECTOR parameter;
    u8 srcParameter;
    u8 destParameter;

    srcParameter = SCRIPT_READ_U8_REL(1);
    switch (srcParameter) {
    case 0:
        parameter.vx = g_CamAtMovementFrom.vx;
        parameter.vy = g_CamAtMovementFrom.vy;
        parameter.vz = g_CamAtMovementFrom.vz;
        break;
    case 1:
        parameter.vx = g_CamAtMovementTo.vx;
        parameter.vy = g_CamAtMovementTo.vy;
        parameter.vz = g_CamAtMovementTo.vz;
        break;
    case 2:
        parameter.vx = g_CamEyeMovementFrom.vx;
        parameter.vy = g_CamEyeMovementFrom.vy;
        parameter.vz = g_CamEyeMovementFrom.vz;
        break;
    case 3:
        parameter.vx = g_CamEyeMovementTo.vx;
        parameter.vy = g_CamEyeMovementTo.vy;
        parameter.vz = g_CamEyeMovementTo.vz;
        break;
    }
    
    destParameter = SCRIPT_READ_U8_REL(2);
    switch (destParameter) {
    case 0:
        g_CamAtMovementFrom.vx = parameter.vx;
        g_CamAtMovementFrom.vy = parameter.vy;
        g_CamAtMovementFrom.vz = parameter.vz;
        break;
    case 1:
        g_CamAtMovementTo.vx = parameter.vx;
        g_CamAtMovementTo.vy = parameter.vy;
        g_CamAtMovementTo.vz = parameter.vz;
        break;
    case 2:
        g_CamEyeMovementFrom.vx = parameter.vx;
        g_CamEyeMovementFrom.vy = parameter.vy;
        g_CamEyeMovementFrom.vz = parameter.vz;
        break;
    case 3:
        g_CamEyeMovementTo.vx = parameter.vx;
        g_CamEyeMovementTo.vy = parameter.vy;
        g_CamEyeMovementTo.vz = parameter.vz;
        break;
    }
    
    g_FieldScriptMaxInstructionCount += 1;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}
