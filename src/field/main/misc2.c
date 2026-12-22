#include "common.h"
#include "field/main.h"
#include "field/actor.h"
#include "field/camera.h"
#include "system/math.h"
#include "system/controller.h"
#include "system/memory.h"
#include "psyq/libgpu.h"
#include "psyq/libgte.h"
#include "psyq/inline_c.h"
#include "system/temp_stack.h"

// FieldScene.flags: the two interpolations FieldCameraUpdateFromTarget steps, beside
// FIELD_SCENE_INTERPOLATING_SCREEN_Z in include/field/main.h
#define FIELD_SCENE_INTERPOLATING_SCALE 0x1
#define FIELD_SCENE_INTERPOLATING_DIP 0x8

// One of the eight movement directions in 4096-step angle units (4096 / 8)
#define FIELD_ANGLE_DIRECTION_STEP 0x200
// Frames a scene angle interpolation runs for
#define FIELD_SCENE_ANGLE_FRAME_COUNT 8

// g_FieldCameraMode: the dolly camera
#define FIELD_CAMERA_MODE_DOLLY 2
// The at/eye step distances decay down to this and stop there
#define FIELD_CAMERA_STEP_DISTANCE_MIN 8

extern s16 g_FieldFogEnabled;
extern u_char g_FieldDirectionMasks[]; // Bit mask of each of the eight movement directions
extern u16 g_FieldP1ButtonsPressed; // Buttons pressed this frame (player 1)

void FieldMatrixResetTranslation(MATRIX *matrix) {
    matrix->t[2] = 0;
    matrix->t[1] = 0;
    matrix->t[0] = 0;
}

void FieldComputeSceneMatrices(void) {
    VECTOR scale;
    MATRIX _unused;
    MATRIX sp40;
    long flag;

    RotMatrix(&g_Scene.camRotation, &g_Scene.camRotationMatrix);
    FieldMatrixResetTranslation(&g_Scene.camRotationMatrix);
    CompMatrix(&g_Scene.camRotationMatrix, &g_Scene.viewMatrix, &sp40);
    FieldMatrixCopy(&g_Scene.viewMatrix, &sp40);
    RotMatrix(&g_Scene.worldRotation, &g_Scene.worldRotationMatrix);
    FieldMatrixResetTranslation(&g_Scene.worldRotationMatrix);
    RotMatrix(&g_Scene.worldRotation, &g_Scene.worldToScreenMatrix);
    MulMatrix2(&g_Scene.viewMatrix, &g_Scene.worldToScreenMatrix);
    SetRotMatrix(&g_Scene.viewMatrix);
    SetTransMatrix(&g_Scene.viewMatrix);
    RotTrans(&g_Scene.worldTranslation, &g_Scene.worldToScreenMatrix.t, &flag);
    scale.vx = g_WorldScale;
    scale.vy = g_WorldScale;
    scale.vz = g_WorldScale;
    ScaleMatrix(&g_Scene.worldToScreenMatrix, &scale);
    SetRotMatrix(&g_Scene.worldToScreenMatrix);
    SetTransMatrix(&g_Scene.worldToScreenMatrix);
}

// 85.50%: everything matches but one register. The original keeps the *address*
// &g_FieldActors in $s1 across the RotMatrix call and loads the pointer through it
// for the 2nd and 3rd actor base (`lw a1,0($s1)`, `lw a0,0($s1)`), which costs one
// callee-saved slot (frame 0x30; ours 0x28 and 156 bytes vs 164). gcc 2.7.2
// rematerialises the symbol address instead in every form tried: three block-scoped
// pointer locals off `&g_FieldActors[i]` (84.62%), the same with the first block
// written offset-first `(FieldActor*)(i * 0x5C + (int)g_FieldActors)` to get the
// original's `addu v1,s0,v1` operand order (84.38%), and a function-scope
// `FieldActor** ppActors = &g_FieldActors` read as `(*ppActors)[i]` (85.50%, the
// best, below): the pseudo is a constant symbol address, so it is rematerialised
// rather than saved. `long scale[3]` (not VECTOR) is required - the original
// stores the three scales with 32-bit `sw` at sp+0x10/0x14/0x18. The scale reads
// are signed (`lh`), so the u_short ActorData::scaleX/Y/Z are read through (s16).
// Also tried, all 85.50%: `FieldActor* volatile* ppActors`, offset-first
// `(FieldActor*)(actorIndex * 0x5C + (int)*ppActors)` in all three blocks, and
// `ppActors` assigned before the scale block. gcc folds the symbol address into a
// fresh %hi/%lo pair at each dereference in every form; retail's own `lui/addiu
// s1` says the base is a constant there, so this is not the runtime-base case.
// Not a preset question either (try_flags on the 85.50% form): -O3 85.25, -G4
// 85.25, gcc-2.6.0 84.62, gcc-2.7.2-cdk 85.25 - so the unit cannot be switched to
// cdk on this function's account. Same wall as func_8007254C and FieldRenderGearFrame
// below: every one of this unit's convertible stubs is parked on it.
// screened: Default 85.50 (best), cdk 85.50, 2.6.0 84.62 - not the preset; still the $s1 rematerialisation wall.

void FieldActorApplyRotationAndScale(int actorIndex) {
    long scale[3];
    FieldActor** ppActors;

    {
        FieldActor* pActor = (FieldActor*)(actorIndex * 0x5C + (int)g_FieldActors);
        scale[0] = (s16)pActor->pActorData->scaleX;
        scale[1] = (s16)pActor->pActorData->scaleY;
        scale[2] = (s16)pActor->pActorData->scaleZ;
    }
    ppActors = &g_FieldActors;
    {
        FieldActor* pActor = &(*ppActors)[actorIndex];
        RotMatrix(&pActor->rotation, &pActor->transformMatrix);
    }
    {
        FieldActor* pActor = &(*ppActors)[actorIndex];
        ScaleMatrix(&pActor->transformMatrix, (VECTOR*)scale);
    }
}
// 85.25%: two findings. (1) The three pointer loads the original does into
// $v1/$a1/$a0 come out of *block-scoped* pointer locals - one declaration
// assigned once in each of the three statements. A single function-scope local
// makes gcc reuse one base pseudo (71%). (2) The scale reads are signed: `lh`,
// not `lhu`, so the u_short ActorData::scaleX is read through a (s16) cast
// here; FieldParticleUpdateAndRender's `lhu` shows the field itself stays
// unsigned.
// What is missing is the original's $s1: it holds &g_FieldActors (lui/addiu
// then `lw 0($s1)`) for the second and third loads, costing one callee-saved
// slot (frame 0x30, ours 0x28); gcc rematerialises the constant address for
// each load instead; the only other difference is the operand order of the
// first block's `addu` (original `s0 + v1`, ours `v1 + s0`).
// A third form, `(FieldActor*)(actorIndex * 0x5C + (int)g_FieldActors)` in all three
// blocks, does fix the `addu` operand order but merges the 2nd and 3rd pointer loads
// (84.62%): two loads instead of the original's three.
// A fourth form - offset-first cast in block 1, `&g_FieldActors[actorIndex]` in blocks
// 2 and 3 (with the two `addu`s then coming out base-first, as the original has them) -
// is 84.38% and differs in nothing but $s1: `lui/lw g_FieldActors` twice where the
// original keeps &g_FieldActors in one callee-saved register across the RotMatrix call
// (frame 0x30 vs our 0x28). gcc rematerialises the symbol address instead of saving it,
// so the whole function hinges on defeating that rematerialisation.
/*
void FieldActorApplyRotationAndScale(int actorIndex) {
    VECTOR scale;

    {
        FieldActor* pActor = &g_FieldActors[actorIndex];
        scale.vx = (s16)pActor->pActorData->scaleX;
        scale.vy = (s16)pActor->pActorData->scaleY;
        scale.vz = (s16)pActor->pActorData->scaleZ;
    }
    {
        FieldActor* pActor = &g_FieldActors[actorIndex];
        RotMatrix(&pActor->rotation, &pActor->transformMatrix);
    }
    {
        FieldActor* pActor = &g_FieldActors[actorIndex];
        ScaleMatrix(&pActor->transformMatrix, &scale);
    }
}
*/

void FieldMatrixCreateWorldToScreen(void) {
    FieldComputeSceneMatrices();
    SetRotMatrix(&g_Scene.worldToScreenMatrix);
    SetTransMatrix(&g_Scene.worldToScreenMatrix);

    if (g_FieldSystemMode == SYSTEM_MODE_PC_HDD) {
        func_802815B0();
    }
}

int FieldFindClearDirectionForward(u_int mask, int dir) {
    int i;
    int offset;

    for (i = 0, offset = 0; i < NUM_8DIR_MOVEMENT_DIRECTIONS; i++, offset++) {
        if (!(mask & g_FieldDirectionMasks[dir++ & MASK_8DIR_MOVEMENT_NUM_DIRECTIONS])) {
            return offset;
        }
    }
    return 0;
}

int FieldFindClearDirectionBackward(u_int mask, int dir) {
    int i;
    int offset;

    for (i = 0, offset = 0; i < NUM_8DIR_MOVEMENT_DIRECTIONS; i++, offset++) {
        if (!(mask & g_FieldDirectionMasks[dir-- & MASK_8DIR_MOVEMENT_NUM_DIRECTIONS])) {
            return offset;
        }
    }
    return 0;
}

void FieldMathIntersectLines(SVec4* pA, SVec4* pB, SVec4* pOut) {
    VECTOR nA;
    VECTOR nB;
    VECTOR v;
    int denom;
    int t;

    v.vx = pA->z - pA->x;
    v.vy = 0;
    v.vz = pA->w - pA->y;
    VectorNormal(&v, &nA);

    v.vx = pB->z - pB->x;
    v.vy = 0;
    v.vz = pB->w - pB->y;
    VectorNormal(&v, &nB);

    denom = (nB.vx * nA.vz - nB.vz * nA.vx) >> 12;
    if (denom == 0) {
        t = 0;
    } else {
        t = ((pB->y - pA->y) * nA.vx - (pB->x - pA->x) * nA.vz) / denom;
    }
    pOut->x = pB->x + ((t * nB.vx) >> 12);
    pOut->y = pB->y + ((t * nB.vz) >> 12);
}

// PARKED 91.81% / 408 bytes - retail's exact size, so the shape is right and only one
// allocator decision is missing (see ROUND 146 at the end of this note). Two findings
// from the first round on this function:
// (1) THE PLAIN POINTER IS WORTHLESS: `u_char* pCam = (u_char*)&g_CamInterpolation`
//     scores 62.01% because gcc folds every post-call use back into a fresh
//     %hi/%lo pair (`sw $zero,%lo(g_CamInterpolation-0x104)($at)`), so the `$s0`
//     base retail keeps across the FieldMatrixSetIdentity call never forms.
// (2) TAKING THE POINTER'S ADDRESS (`pCamRef = &pCam`, then `*pCamRef`) defeats
//     that fold: 62.01 -> 91.81%, and the permuter's temp/type soup below reaches
//     95.08% (420 vs 408 bytes). What is left is structural, not an allocator tie:
//     the address-taken pointer costs retail's frame its spare slot (0x20 vs 0x18,
//     one `sw`/`lw` of pCam) and our base ends up in $v1 picked up from that slot
//     instead of retail's $s0 held across the call. Retail has NO spill slot, so
//     retail's source laundered nothing - it kept a plain constant address in a
//     callee-saved register, which 2.7.2 will not do for any plain-pointer shape
//     tried here. Next idea worth a shot: find a source form where the base is a
//     genuinely loaded value without a local's address being taken (a global
//     pointer datum would need new data, which this unit cannot add).
// Screened already: Default 62.01, cdk 65.16, 2.6.0 62.01 on the plain form.
// permuter runs: 62.01 -> 91.81 -> 94.64 -> 95.08, still falling slowly.
// ROUND 146: the body below is the clean spelling of that 91.81% shape and it now
// measures 91.81% / 408 bytes, i.e. EXACTLY retail's size - the older 95.08% note
// above came from an earlier tree (a permuter soup of the same shape compiles to
// byte-identical output today, so the difference was the headers, not the C). The
// address-taken-pointer launder is what makes the whole camera block address as
// `disp(base)` instead of `%lo(sym+K)($at)`; it costs one stack slot and one reload.
// Everything else is now instruction-for-instruction retail's: same 4 base insns
// (lui/addiu + sw/lw of the pointer), same offsets, same store order, same CSE of
// the 8 / 0x800 / 0x10000000 / 0x1000 constants, same $at-form for the three
// CameraInterpolation members at +0x4/+0x8/+0xA. What is left is ONE allocator
// decision: retail holds the base in a callee-saved $s0 (frame 0x18, saved in the
// prologue, restored in the epilogue) so that the pre-call `sw v0,0($s0)` and the
// post-call block share it; ours re-loads the spilled pointer into $v0 just after
// the jal (frame 0x20), which also swaps v0/v1 through the whole post-call block.
// cse cannot hoist that load above the FieldMatrixSetIdentity call (a call clobbers
// memory, and pCam's address escapes), and 2.7.2 will not put a *constant* symbol
// address in a callee-saved register - it rematerialises or spills instead. Every
// other launder (a second pointer fed from the first, an s32 holding the address, a
// one-field struct) costs a `lw` plus a save/restore, i.e. +8 bytes, so the size
// gate fails even when the shape is right.
// Preset: --sweep over gcc 2.6.0 / 2.7.2 / 2.7.2-cdk x -O1/-O2/-O3 x -G4/-G8 x
// -mcpu 3000/r8000 tops out at 66.27 (cdk -O1) on the plain form, so this is not a
// flag question. Permuter (round 146, 5 min, this body, base = the parked body)
// found nothing better: RESULT PERMUTER_NONE, best candidate 465 against our 408-byte
// base.
extern VECTOR g_CameraEye;

// round 396 re-measure: 91.81% / 408 bytes (retail's size, 102 vs retail's 103 insns). Nothing
// new: the address-taken launder is the reason the base never reaches $s0 - an address-taken
// local is a MEMORY variable to gcc, so it stays in the frame by construction (that is the
// extra frame slot and the lw after the jal), while the plain pointer (62.01%) is a constant
// pseudo gcc rematerialises per use. NEW this round: screened the LAUNDER body under other
// presets (the note above only screened the plain form) - gcc-2.6.0 -O2 -G0 gives 93.88, cdk
// compile-fails, 2.6.0 -O1 62.95, -O3 compile-fails. Not switchable: under 2.6.0 the unit's
// already-matched functions drop (FieldActorApplyRotationAndScale 99.12, FieldMathIntersectLines
// 98.11, FieldCameraUpdateFromTarget 99.81, FieldMatrixLookAt 95.50, FieldUpdateActorRenderModes
// 99.86), so there is no clean 93.88 -> 100 to chase here.
// ROUND 439, the diagnosis made mechanical (both forms re-measured on this tree):
// the parked body's residual is "MEM pseudo vs REG pseudo", visible as the prologue
// alone. Ours: frame 0x20, `lui a0/addiu a0` then `sw a0,16(sp)`, and after the jal
// `lw v0,16(sp)` - i.e. the base is the address-taken LOCAL, a stack slot, reloaded
// into a caller-saved register. Retail: frame 0x18, `sw s0,16(sp)` then `lui
// s0/addiu s0`, and every post-call store is `disp(s0)` - a REG pseudo global-alloc
// put in a callee-saved register. The plain pointer (62.01%) has retail's FRAME
// (0x18, no s0 slot) but re-forms `lui $at / sw %lo(g_CamInterpolation+K)($at)` for
// all 47 post-call stores (130 insns vs retail's 103), so 2.7.2's cse substitutes
// the constant address instead of keeping it in a register. Every launder tried so
// far moves the base from one bad place to the other; the untried class is a base
// whose VALUE the compiler cannot know (a pointer loaded from memory), which this
// unit cannot supply without new data - do not re-spend a lane on local pointer
// shapes, and note that gcc-2.6.0 -O2 -G0 gives 93.88 but breaks six matched
// neighbours (see above).
// ROUND 452 re-measured on this tree: 91.81% / 408 bytes (retail's exact size, 102 vs
// retail's 103 insns) - the note above is current, nothing to add on the pointer shapes.
// TWO NEW SPELLINGS MEASURED DEAD (the 'dead parameter carries the constant address'
// lever from world_map/misc5 does NOT transfer to a SYMBOL base): (1) declaring this
// function as 'void f(u_char* pCam)' and assigning 'pCam = (u_char*)&g_CamInterpolation;'
// and (2) the same with 'mem_addr' + a u_char* local - both fold the parameter back to a
// constant pseudo exactly like the plain local and score 62.01% / 520 bytes / 130 insns,
// i.e. the parameter pseudo is constant-propagated when the assigned value is a
// symbol_ref (that lever's win there was a literal const_int address, 0x1F8000A0).
// func_8007254C is called with no argument from field/main/misc3 func_..., so a
// one-parameter definition would also make this unit's signature disagree with misc3's
// extern; not worth it for nothing.
// round 465 re-measure: 91.81 percent / 408 bytes / 102 vs retail 103 insns - unchanged.
// ROUND 465 (redo lane) - five more spellings, all measured on this tree:
// (1) the array-alias lever from rounds 397/463 (extern u_char g_CamInterpolationTable[]
//     __asm__("g_CamInterpolation") then pCam = that) scores 62.01 / 520 bytes, i.e.
//     identical to the plain pointer: it does NOT fire here, the same context as the
//     round-411 negative - the address has to be live again after the call.
// (2) a bare literal address also folds: pCam = (u_char*)0x800AF984 gives lui $at,0x800b
//     plus disp($at) stores and no register base at all, so the residual is not
//     symbol-vs-const_int - 2.7.2 will not hold ANY constant address in a register for
//     a store.
// (3) preset screens on the parked body: -O1 -G0 58.09, -O3 -G0 91.81, -mcpu=r8000
//     -O2 -G0 91.81; the full sweep (G4/G8 x O1/O2/O3 x 2.6.0 / cdk / 2.7.2) tops out
//     at 64.72. Not a flags question.
// (4) THE PRECEDENT THAT DOES PRODUCE THE SHAPE, in this unit and already matched:
//     FieldCameraUpdateFromTarget holds pSceneDIP = &g_Scene.sceneDIP in $s0 across
//     THREE calls (rsin, rcos, FieldRotateEyeAboutAt) with the same negative disp
//     stores (-0x14C, -0x13C) off it. What makes it stick there is that the pointer's
//     VALUE is used, twice, for the derived pEye/pAt addius that are then passed as
//     arguments; a pointer whose only uses are memory operands is constant-propagated
//     into disp($at) per store. func_8007254C has exactly one value use of its base
//     (the pre-call jal argument addiu a0,s0,0x2C) and gcc materialises that in a
//     caller-saved register, so no callee-saved base ever forms. Retail's bytes contain
//     no second addiu off $s0, so the extra value use cannot be source-visible: this
//     reads as a frontend constant-folding blocker, not a spelling to find.
// ROUND 587 re-measure: 91.81% / 408 bytes / 102 vs retail 103 insns - unchanged.
// NEW SPELLING MEASURED DEAD: a third local `u_char* pCam2 = *pCamRef;` read back
// through the address-taken launder, so that the base used by every store would be a
// pseudo whose VALUE gcc cannot know - the one class round 439 left untried - scores
// 60.95% / 524 bytes / 131 insns. 2.7.2's cse tracks the memory equivalence of the
// launder's slot, sees the constant in it, and folds pCam2 back into disp($at) per
// store exactly like the plain pointer. That closes the loaded-value class for a local
// (the only remaining source form is a real global pointer datum, which this unit
// cannot add), so do not spend another lane on pointer shapes here.
// ROUND 630 re-measure on this tree: 91.81% / 408 bytes / 102 insns vs retail 103 - unchanged.
// lever a-address-taken-pointer-can-never lists every route on this body as measured
// dead (plain local, register local, dead parameter, mem_addr parameter, second launder
// read-back, literal 0x800AF984 address, preset sweep) - retail's callee-saved constant
// base needs a base loaded from a global pointer datum, which this unit cannot add.
// ROUND 647 (redo lane) re-measured: 91.81% / 408 bytes / 102 insns. The earlier notes'
// "retail's exact size, 408 bytes" is WRONG: retail is 412 bytes / 103 insns
// (0x8007254C..0x800726E8), so THIS BODY IS ONE INSTRUCTION SHORT and cannot reach 100.00
// however the base is allocated: it pays for the base with `sw a0,16(sp)` + `lw v0,16(sp)`
// around the jal (frame 0x20) where retail pays one `sw s0`/`lw s0` pair (frame 0x18).
// Four more spellings measured on this tree, all dead:
// (1) array-alias (extern u_char g_CamInterpolationState[] __asm__("g_CamInterpolation");
//     then pCam = g_CamInterpolationState) 62.01 / 520 bytes - reconfirmed, it does not fire.
// (2) plain pointer re-confirmed 62.01 / 520 / 130 insns.
// (3) cse tuning is not the lever: the plain-pointer body compiled with -fno-function-cse
//     is byte-identical to -ffunction-cse (62.01 both), so "make cse keep the constant
//     base in a register" has no flag behind it either.
// (4) lever shared-pseudo-split: a second local assigned the same constant and used only
//     AFTER the jal is 62.01 too - gcc folds it exactly like the first.
// ROUND 667 (redo lane): re-measured 91.81% / 408 bytes / 102 insns vs retail 103 (the
// note above is current, nothing stale). Two new results, both closing classes:
// (1) a mem_addr LOCAL (the note's mem_addr test was a parameter, which is a different
//     pseudo class) is 62.01% / 520 bytes / 130 insns - byte-identical to the u_char*
//     local, so an integer-typed base folds exactly like a pointer one. Every
//     non-address-taken local form now measures 62.01 or 60.95.
// (2) THE STRUCTURAL FACT the earlier notes missed, and it explains the whole function:
//     retail's negative displacements are exactly the neighbouring camera globals -
//     -0x104 = g_CameraEye.vx, -0xF4 = g_CameraAt, -0xE0 = g_CameraUp.vy,
//     -0xD4 = g_CameraEye2, -0xC4 = g_CameraAt2, -0xA4 = g_FieldCameraShakeOffset,
//     -0x50 = g_FieldCameraMode - so 0x800AF880..0x800AFA44 is ONE source object and
//     retail's base 0x800AF984 is that object + 0x104. gcc cannot derive a disp of
//     -260 from two distinct symbol_refs, so the base has to be a single pointer value
//     (u_char* or member address) whose pseudo the frontend keeps; only that explains
//     `sw zero,-260(s0)` next to `sw zero,%lo(g_CameraEye+4)($at)` in the same body.
//     That is why no spelling with the named globals can produce these bytes, and why
//     the residual is exactly one register plus one instruction: 2.7.2's cse folds
//     every constant-valued local pseudo into the store address, and the only pseudo
//     it cannot fold is an address-taken (MEM) one, which lives in the frame and costs
//     `sw a0,16(sp)`/`lw v0,16(sp)` around the jal (frame 0x20 vs retail's 0x18).
//     Closes the "typed struct spelling might form the base" idea: any typed spelling
//     emits absolute %lo accesses for the same reason.
// ROUND 687 (redo lane) re-measured on this tree: 91.81 percent / 408 bytes / 102 insns vs retail 412 / 103.
// The diff is exactly the round-439/647 picture: lui a0/addiu a0 plus sw a0,16(sp) before the jal, lw v0,16(sp)
// after it, the whole post-call block re-based on $v0 with $v1 as the constant register, and the frame teardown
// filling the jr delay slot where retail has a nop (so the missing instruction is the same allocator decision).
// lever.py a-address-taken-pointer-can-never already lists every local spelling as measured dead on this body
// (plain, register, mem_addr, dead parameter, array alias, second launder read-back, literal address, -fno-function-cse,
// cdk/2.6.0/G4/G8/O1/O3 sweeps), and no global pointer datum exists in 0x800AF858..0x800AFAC4 to load the base from.
// ROUND 718 re-measured on this tree: 91.81 percent / 408 bytes / 102 insns vs retail 412 / 103 - unchanged.
// Three more spellings measured dead today, each closing a class the notes above left open:
// (1) a VOLATILE base (`volatile u_char* pCam = (volatile u_char*)&g_CamInterpolation;`, every store volatile) is
//     62.01 / 520 bytes / 130 insns: cc1 folds a known-constant address into disp($at) for volatile stores too, so
//     volatility is not the knob that stops the substitution.
// (2) the PLAIN body under gcc-2.6.0 -O2 -G0 is 62.01 / 520, i.e. 2.6.0 folds exactly like 2.7.2 - the 93.88 the
//     notes quote is the LAUNDER body, so 2.6.0 does not rescue the plain spelling.
// (3) the LAUNDER body under gcc-2.6.0 -O2 -G0 is 93.88 / 412 bytes / 103 insns. That is retail's SIZE but not its
//     shape: the frame is still 0x20 with `sw a0,16(sp)` / `lw v0,16(sp)` and the post-call base in $v0, and the
//     extra instruction versus 2.7.2 is the nop 2.6.0 leaves in the jr delay slot (2.7.2 puts addiu sp,sp,32
//     there). So the size matches by coincidence and 2.6.0 is not a split candidate for this function.
// ROUND 739 (redo lane) re-measured on this tree: 91.81 percent / 408 bytes / 102 insns vs retail 412 / 103 - unchanged.
// ONE NEW SPELLING MEASURED DEAD, the class round 439 left open (a base whose ADDRESS EXPRESSION is symbol+const rather
// than a bare symbol, i.e. rtx_cost 2, which was the last reason cse might have declined to substitute):
// `u_char* pCam = (u_char*)&g_CameraEye + 0x104;` - a PLAIN pointer (no address-taken launder) - is 61.91 / 520 bytes /
// 130 insns, i.e. byte-for-byte the plain-symbol body: cse substitutes the whole `(symbol_ref g_CameraEye + 260)` into
// every post-call store as `lui $at,%hi(g_CameraEye+K) / sw %lo(...)($at)`, exactly as it does for a bare symbol, so the
// cost-2 hypothesis is dead too. Note it DOES keep the base in $a0 for the pre-call group and gets retail's frame 0x18
// (a caller-saved register, because a constant pseudo needs no saving across the jal) - so the frame size alone was
// never the missing piece; retail's $s0 is the same register-count story as rounds 439/647.
// SECOND NEW SPELLING MEASURED DEAD (the aggregate-type mechanism the unit's own FieldCameraInterpolateAndShake note
// documents for VECTOR globals - 'the VECTOR spelling makes cse keep the address in a register'): the base typed as a
// POINTER TO A STRUCT (`typedef struct { u_char unk[0x100]; } CamWork; CamWork* pCam = (CamWork*)&g_CamInterpolation;`,
// every store reached through it or a u_char* cast of it) does NOT hold a base register either - cc1 emits
// `lui $at,%hi(g_CamInterpolation+K) / sw %lo(...)($at)` per store, now with an ADDEND on the symbol (it even renders the
// backward accesses as g_CamInterpolation-260 rather than folding to g_CameraEye), so the aggregate probe reproduces the
// plain body's 130-insn shape and not retail's 47 `disp($s0)` stores. The address is in $a0 for the pre-call group only.
// ROUND 769 (redo lane) re-measured on this tree: 91.81 percent / 408 bytes / 102 insns vs retail 412 / 103 - unchanged.
// Both lever entries covering this body (a-address-taken-pointer-can-never, a-symbol-base-holds-only-with-a-value-use)
// were re-read: every route they name is already measured dead here, and the one class they leave open (a base whose value
// comes from memory) needs a global pointer datum this unit cannot add. New detail from the precedent itself
// (FieldCameraUpdateFromTarget, matched, same unit): its $s0 base survives three calls because it has TWO value uses
// (addiu a0,s0,-0x14C and addiu a1,s0,-0x13C) on top of its memory reads, while func_8007254C has exactly ONE value use
// (addiu a0,s0,0x2C) and retail's bytes hold no second addiu off $s0 - so the extra value use that promotes a pseudo to a
// callee-saved REG here cannot be source-visible. Frontend constant propagation, not a spelling; do not re-spend a lane.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/field/nonmatchings/main/misc2", func_8007254C);
#else
void func_8007254C(void) {
    u_char* pCam = (u_char*)&g_CamInterpolation;
    u_char** pCamRef = &pCam;

    (void)pCamRef;

    *(s32*)(pCam + 0x0) = 8;
    g_CamInterpolation.eyeStepDistance = 8;
    g_Scene.sceneAngleStep = 0x400000;
    g_Scene.sceneAngleCurrent = 0x8000000;
    g_Scene.sceneAngle.vy = 0x800;
    g_Scene.shakeAmplitudeZ = 0;
    g_Scene.shakeAmplitudeY = 0;
    g_Scene.shakeAmplitudeX = 0;
    g_Scene.shakeStepZ = 0;
    g_Scene.shakeStepY = 0;
    g_Scene.shakeStepX = 0;
    g_Scene.shakeActive = 0;
    g_Scene.shakeStopWhenFinished = 0;
    g_Scene.flags = 0;
    g_CamInterpolation.curAngleY = 0;
    g_CamInterpolation.targetAngleY = 0;
    g_Scene.dollySet = 0;
    g_Scene.dollyStop = 0;
    g_Scene.sceneAngleFrames = 0;
    g_Scene.sceneAngle.vx = 0;
    g_Scene.sceneAngle.vz = 0;
    g_Scene.sceneAngleYTarget = 0x800;
    g_Scene.camRotation.vx = 0;
    g_Scene.camRotation.vy = 0;
    g_Scene.camRotation.vz = 0;
    FieldMatrixSetIdentity((MATRIX*)(pCam + 0x2C));

    *(s32*)(pCam - 0x104) = 0;
    g_CameraEye.vy = 0;
    g_CameraEye.vz = 0;
    *(s32*)(pCam - 0xE0) = 0x10000000;
    *(s32*)(pCam - 0xB0) = 0x10000000;
    *(s16*)(pCam + 0x78) = 0x1E;
    *(s32*)(pCam + 0x74) = 0x200;
    *(s32*)(pCam - 0xF4) = 0;
    *(s32*)(pCam - 0xF0) = 0;
    *(s32*)(pCam - 0xEC) = 0;
    *(s32*)(pCam - 0xE4) = 0;
    *(s32*)(pCam - 0xDC) = 0;
    *(s32*)(pCam - 0xA4) = 0;
    *(s32*)(pCam - 0xA0) = 0;
    *(s32*)(pCam - 0x9C) = 0;
    *(s32*)(pCam - 0xD4) = 0;
    *(s32*)(pCam - 0xD0) = 0;
    *(s32*)(pCam - 0xCC) = 0;
    *(s32*)(pCam - 0xC4) = 0;
    *(s32*)(pCam - 0xC0) = 0;
    *(s32*)(pCam - 0xBC) = 0;
    *(s32*)(pCam - 0xB4) = 0;
    *(s32*)(pCam - 0xAC) = 0;
    *(s16*)(pCam + 0x7C) = 0;
    *(s16*)(pCam + 0x8C) = 0;
    *(s16*)(pCam + 0x98) = 0;
    *(s16*)(pCam + 0x7A) = 0x1000;
    *(s16*)(pCam - 0x50) = 0;
    *(s16*)(pCam - 0x48) = 0;
    *(s16*)(pCam - 0x46) = 0;
    *(s16*)(pCam - 0x24) = 0;
}
#endif














// The masks test the dolly byte as the LEFT operand and the two button blocks live
// inside the dolly if: that is what puts the shared `frames == 0` tail last and
// fills the `lh sceneAngle.vy` load delay with the dolly load (99.93 -> 100.00).
void FieldUpdateSceneDollyAngle(void) {
    int offset;

    if (g_Scene.dollySet != 0xFF && g_Scene.dollyStop != 0xFF) {
        if (g_Scene.sceneAngleFrames == 0) {
            if (g_Scene.dollySet & g_FieldDirectionMasks[((u_int)g_Scene.sceneAngle.vy & FIELD_ANGLE_MASK) >> 9]) {
                if (g_Scene.sceneAngleStep != -0x400000 && g_Scene.sceneAngleStep != 0x400000) {
                    g_Scene.sceneAngleStep = 0x400000;
                    g_Scene.sceneAngleYTarget += FIELD_ANGLE_DIRECTION_STEP;
                }
                g_Scene.sceneAngleFrames = FIELD_SCENE_ANGLE_FRAME_COUNT;
            }
            if (g_Scene.dollyStop & g_FieldDirectionMasks[((u_int)g_Scene.sceneAngle.vy & FIELD_ANGLE_MASK) >> 9]) {
                offset = FieldFindClearDirectionForward(g_Scene.dollyStop,
                    ((u_int)g_Scene.sceneAngle.vy & FIELD_ANGLE_MASK) >> 9);
                if (FieldFindClearDirectionBackward(g_Scene.dollyStop,
                        ((u_int)g_Scene.sceneAngle.vy & FIELD_ANGLE_MASK) >> 9) < offset) {
                    g_Scene.sceneAngleStep = -0x400000;
                    g_Scene.sceneAngleYTarget -= FIELD_ANGLE_DIRECTION_STEP;
                } else {
                    g_Scene.sceneAngleStep = 0x400000;
                    g_Scene.sceneAngleYTarget += FIELD_ANGLE_DIRECTION_STEP;
                }
                g_Scene.sceneAngleFrames = FIELD_SCENE_ANGLE_FRAME_COUNT;
            }
        }

        if (g_FieldP1ButtonsPressed & CTRL_BTN_L1) {
            if (!(g_Scene.flags & FIELD_SCENE_ENCOUNTER_FLAG) && g_Scene.sceneAngleFrames == 0) {
                if (!(g_Scene.dollyStop & g_FieldDirectionMasks[((g_Scene.sceneAngle.vy - FIELD_ANGLE_DIRECTION_STEP) & FIELD_ANGLE_MASK) >> 9])) {
                    g_Scene.sceneAngleStep = -0x400000;
                    g_Scene.sceneAngleFrames = FIELD_SCENE_ANGLE_FRAME_COUNT;
                    g_Scene.sceneAngleYTarget -= FIELD_ANGLE_DIRECTION_STEP;
                }
            }
        }

        if (g_FieldP1ButtonsPressed & CTRL_BTN_R1) {
            if (!(g_Scene.flags & FIELD_SCENE_ENCOUNTER_FLAG) && g_Scene.sceneAngleFrames == 0) {
                if (!(g_Scene.dollyStop & g_FieldDirectionMasks[((g_Scene.sceneAngle.vy + FIELD_ANGLE_DIRECTION_STEP) & FIELD_ANGLE_MASK) >> 9])) {
                    g_Scene.sceneAngleStep = 0x400000;
                    g_Scene.sceneAngleFrames = FIELD_SCENE_ANGLE_FRAME_COUNT;
                    g_Scene.sceneAngleYTarget += FIELD_ANGLE_DIRECTION_STEP;
                }
            }
        }
    }

    if (g_Scene.sceneAngleFrames != 0) {
        g_Scene.sceneAngleCurrent += g_Scene.sceneAngleStep;
        g_Scene.sceneAngle.vy = g_Scene.sceneAngleCurrent >> 16;
        g_Scene.sceneAngleFrames--;
    }
    if (g_Scene.sceneAngleFrames == 0) {
        g_Scene.sceneAngle.vy = g_Scene.sceneAngleYTarget;
    }

    if (g_FieldSystemMode == SYSTEM_MODE_PC_HDD) {
        func_80284EA4();
    }
}
extern int func_8007CD80(VECTOR* pPos, SVECTOR* pPoints, SVec4* pOut);
extern void FieldRotateEyeAboutAt(VECTOR* pEye, VECTOR* pAt);
extern VECTOR g_CameraEye2;
extern VECTOR g_CameraAt2;
extern int g_FieldCameraAtYLatched;
extern u_char g_FieldCameraAtFollowTargetY;

// The non-void return type is load-bearing: with `void` gcc reorg steals the flag clear's
// `andi` into the final `bnez` delay slot (99.52%).
int FieldCameraUpdateFromTarget(VECTOR* pPos, int param) {
    SVECTOR points[2];
    SVec4 line;
    SVec4 cross;
    SVec4 result;
    VECTOR pos;
    // The original allocates 0x20 of stack the code never references (frame 0x80).
    MATRIX unusedMatrix;

    pos.vx = pPos->vx;
    pos.vy = 0;
    pos.vz = pPos->vz;

    if (func_8007CD80(&pos, points, &cross) == -1) {
        line.x = points[0].vx;
        line.y = points[0].vz;
        line.z = points[1].vx;
        line.w = points[1].vz;
        FieldMathIntersectLines(&line, &cross, &result);

        g_CameraAt2.vx = result.x << 16;
        g_CameraAt2.vz = result.y << 16;
        if (g_FieldCameraAtFollowTargetY == 0) {
            if (g_FieldCameraAtYLatched == 0) {
                g_CameraAt2.vy = param << 16;
                g_FieldCameraAtYLatched = 1;
            }
        } else {
            g_CameraAt2.vy = pPos->vy - 0x200000;
        }
    } else {
        g_CameraAt2.vx = pPos->vx;
        g_FieldCameraAtYLatched = 0;
        g_CameraAt2.vy = pPos->vy;
        g_CameraAt2.vz = pPos->vz;
        g_CameraAt2.vy = g_CameraAt2.vy - 0x200000;
    }

    {
        s16* pSceneDIP;
        VECTOR* pEye;
        VECTOR* pAt;
        s32 offset;

        pSceneDIP = &g_Scene.sceneDIP;
        pEye = (VECTOR*)((u_char*)pSceneDIP - 0x14C);
        pAt = (VECTOR*)((u_char*)pSceneDIP - 0x13C);
        offset = (-((rsin(((*pSceneDIP * 91) >> 3) + 0xC00) * (s32)g_Scene.sceneScrZ) << 5) >> 0x10) * g_Scene.sceneScale * 0x10;
        g_CameraEye2.vy = offset + g_CameraAt2.vy;
        offset = (((rcos(((*pSceneDIP * 91) >> 3) + 0xC00) * (s32)g_Scene.sceneScrZ) << 5) >> 0x10) * g_Scene.sceneScale * 0x10;
        g_CameraEye2.vz = offset + g_CameraAt2.vz;
        pEye->vx = pAt->vx;
        FieldRotateEyeAboutAt(pEye, pAt);
    }

    if (g_Scene.flags & FIELD_SCENE_INTERPOLATING_SCALE) {
        if (g_Scene.sceneScaleFrames != 0) {
            g_Scene.sceneScaleCurrent += g_Scene.sceneScaleStep;
            g_Scene.sceneScale = g_Scene.sceneScaleCurrent >> 16;
        }
        if (--g_Scene.sceneScaleFrames == 0) {
            g_Scene.flags &= 0xFFFE;
        }
    }

    if (g_Scene.flags & FIELD_SCENE_INTERPOLATING_DIP) {
        s32 flags = g_Scene.flags;
        g_Scene.sceneDIPCurrent += g_Scene.sceneDIPStep;
        g_Scene.sceneDIP = g_Scene.sceneDIPCurrent >> 16;
        if (--g_Scene.sceneDIPFrames == 0) {
            g_Scene.flags = flags & 0xFFF7;
        }
    }
}


extern VECTOR g_CameraEye;
extern VECTOR g_CameraEye2;
extern VECTOR g_CameraAt;
extern VECTOR g_CameraAt2;
extern s32 g_FieldCameraShakeOffset;
extern s32 g_FieldCameraShakeOffsetY;
extern s32 g_FieldCameraShakeOffsetZ;
extern s32 g_FieldCameraSnapFrames;
extern int rand(void);
// Retail reads and writes the first word of g_CameraEye with a bare symbolic
// `lui`/`lw` plus `lui $at`/`sw` pair, which cc1 emits only for a SCALAR symbol; the
// VECTOR spelling makes cse keep the address in a register and costs the match. Same
// reason as the g_CamAtMovementCurrent scalars further down.
extern long g_CameraEyeVx __asm__("g_CameraEye");

// A camera coordinate only takes a step when the step cannot overshoot it.
// The difference is spelled out instead of held in a local: retail computes the
// `subu` after the `beq` that compares the two high halves, i.e. in its delay slot.
#define FIELD_CAMERA_STEP(cur, tgt, step, stepSq)                       \
    {                                                                   \
        s32 value = (cur);                                              \
        s32 target = (tgt);                                             \
        if ((value >> 16) != (target >> 16) &&                          \
            (((target - value) >> 16) * ((target - value) >> 16)) >=     \
                (stepSq)) {                                             \
            (cur) = value + (target - value) / (step);                   \
        }                                                               \
    }

void FieldCameraInterpolateAndShake(void) {
    s32 atStepSq;
    s32 eyeStepSq;
    s32* pSnapFrames;
    s32* pShakeOffset;
    s16* pShake;

    if (g_Scene.flags & FIELD_SCENE_INTERPOLATING_SCREEN_Z) {
        if (g_Scene.sceneScrZFrames != 0) {
            g_Scene.sceneScrZCurrent += g_Scene.sceneScrZStep;
            g_Scene.sceneScrZ = g_Scene.sceneScrZCurrent >> 16;
        }
        if (--g_Scene.sceneScrZFrames < 0) {
            g_Scene.flags &= 0xFFEF;
            g_Scene.sceneScrZFrames = 0;
        }
    }

    pSnapFrames = &g_FieldCameraSnapFrames;
    if (*pSnapFrames != 0) {
        g_CamInterpolation.atStepDistance = 1;
        g_CamInterpolation.eyeStepDistance = 1;
        (*pSnapFrames)--;
    }

    pShake = &g_Scene.shakeActive;
    atStepSq = g_CamInterpolation.atStepDistance * g_CamInterpolation.atStepDistance;
    eyeStepSq = g_CamInterpolation.eyeStepDistance * g_CamInterpolation.eyeStepDistance;

    FIELD_CAMERA_STEP(g_CameraEyeVx, g_CameraEye2.vx, g_CamInterpolation.eyeStepDistance, eyeStepSq);
    FIELD_CAMERA_STEP(g_CameraEye.vz, g_CameraEye2.vz, g_CamInterpolation.eyeStepDistance, eyeStepSq);
    FIELD_CAMERA_STEP(g_CameraEye.vy, g_CameraEye2.vy, g_CamInterpolation.eyeStepDistance, eyeStepSq);
    FIELD_CAMERA_STEP(g_CameraAt.vx, g_CameraAt2.vx, g_CamInterpolation.atStepDistance, atStepSq);
    FIELD_CAMERA_STEP(g_CameraAt.vz, g_CameraAt2.vz, g_CamInterpolation.atStepDistance, atStepSq);
    FIELD_CAMERA_STEP(g_CameraAt.vy, g_CameraAt2.vy, g_CamInterpolation.atStepDistance, atStepSq);

    g_FieldCameraShakeOffset = 0;
    g_FieldCameraShakeOffsetY = 0;
    g_FieldCameraShakeOffsetZ = 0;
    if (*pShake != 0) {
        s32 shakeZ;

        if (g_Scene.shakeFrames != 0) {
            g_Scene.shakeAmplitudeX += g_Scene.shakeStepX;
            g_Scene.shakeAmplitudeY += g_Scene.shakeStepY;
            g_Scene.shakeAmplitudeZ += g_Scene.shakeStepZ;
        } else if (g_Scene.shakeStopWhenFinished != 0) {
            g_Scene.shakeAmplitudeZ = 0;
            g_Scene.shakeAmplitudeY = 0;
            g_Scene.shakeAmplitudeX = 0;
            g_Scene.shakeActive = 0;
            g_Scene.shakeStopWhenFinished = 0;
        }
        pShakeOffset = &g_FieldCameraShakeOffset;
        // retail reads the integer part with a halfword load, not a shift
        *pShakeOffset = rand() * ((s16*)&g_Scene.shakeAmplitudeX)[1];
        g_FieldCameraShakeOffsetY = rand() * ((s16*)&g_Scene.shakeAmplitudeY)[1];
        shakeZ = rand() * ((s16*)&g_Scene.shakeAmplitudeZ)[1];
        g_FieldCameraShakeOffsetZ = shakeZ;
        if (*pShakeOffset < 0) {
            *pShakeOffset = 0;
            g_Scene.shakeAmplitudeX = 0;
        }
        if (g_FieldCameraShakeOffsetY < 0) {
            g_FieldCameraShakeOffsetY = 0;
            g_Scene.shakeAmplitudeY = 0;
        }
        if (shakeZ < 0) {
            g_FieldCameraShakeOffsetZ = 0;
            g_Scene.shakeAmplitudeZ = 0;
        }
        if (g_Scene.shakeFrames > 0) {
            g_Scene.shakeFrames--;
        }
    }
}


extern s16 g_FieldCameraMode;
extern u16 g_CamMovementFlags;
extern s16 g_CamAtMovementDuration;
extern s16 g_CamEyeMovementDuration;
extern VECTOR g_CamAtMovementCurrent;
extern VECTOR g_CamAtMovementDelta;
extern VECTOR g_CamEyeMovementCurrent;
extern VECTOR g_CamEyeMovementDelta;
// Scalar spellings of existing storage: the words of the four movement vectors and the first
// word of g_CamInterpolation, reached by FieldCameraUpdate below. cc1 emits retail's bare
// `lui %hi`/`lw %lo(reg)` + `lui at`/`sw %lo(at)` pair only for a SCALAR symbol; every
// aggregate spelling (`g_V.vx`, `*(s32*)&g_V`, `((s32*)&g_V)[0]`, a pointer local)
// materialises the address instead, and the body then loses the match (90.85%).
extern long g_CamAtMovementCurrentVx __asm__("g_CamAtMovementCurrent");
extern long g_CamAtMovementCurrentVy __asm__("g_CamAtMovementCurrent+4");
extern long g_CamAtMovementCurrentVz __asm__("g_CamAtMovementCurrent+8");
extern long g_CamEyeMovementCurrentVx __asm__("g_CamEyeMovementCurrent");
extern long g_CamEyeMovementCurrentVy __asm__("g_CamEyeMovementCurrent+4");
extern long g_CamEyeMovementCurrentVz __asm__("g_CamEyeMovementCurrent+8");
extern long g_CamInterpolationAtStep __asm__("g_CamInterpolation");
extern u16 g_FieldPlayerActorIndex16;
extern s16 g_FieldWalkmeshTriCount;
extern s32 g_FieldCameraStepDecayCounter;
extern s32 g_FieldCameraDollyFrameCounter;
extern int func_8007B1C4(int x, int z, int walkmeshId, SVECTOR* pOut, VECTOR* pNormal);
extern long FieldGetVec2Magnitude(long x, long z);

// Frames the dolly camera (mode 2) runs for, and the at/eye distance under which it settles.
#define FIELD_CAMERA_DOLLY_FRAME_COUNT 65
#define FIELD_CAMERA_DOLLY_SETTLE_DISTANCE 128

// The case-2 arm re-enters the middle of case 0's arm (retail jumps into the camera update
// from case 2 and falls into it from case 0), so that block is written once under a label.
void FieldCameraUpdate(void) {
    VECTOR pos;
    VECTOR normal;
    SVECTOR point;
    s32 atDistance;
    s32 eyeDistance;
    s16 duration;
    u16 flags;
    FieldActor* pActor;
    s16* pMode;
    s16* pCameraMode;
    u16* pFlags;

    pMode = &g_FieldCameraMode;
    switch (*pMode) {
    case FIELD_CAMERA_MODE_DOLLY:
        g_FieldCameraStepDecayCounter = 0;
        if (++g_FieldCameraDollyFrameCounter >= FIELD_CAMERA_DOLLY_FRAME_COUNT) {
            *pMode = 0;
        }
        goto updateCamera;
    case 0:
        g_FieldCameraDollyFrameCounter = 0;
        if ((g_FieldCameraStepDecayCounter & 3) == 0) {
            if (g_CamInterpolationAtStep < 9) {
                g_CamInterpolationAtStep = FIELD_CAMERA_STEP_DISTANCE_MIN;
            } else {
                g_CamInterpolationAtStep -= 2;
            }
            if (g_CamInterpolation.eyeStepDistance < 9) {
                g_CamInterpolation.eyeStepDistance = FIELD_CAMERA_STEP_DISTANCE_MIN;
            } else {
                g_CamInterpolation.eyeStepDistance -= 2;
            }
        }
        g_FieldCameraStepDecayCounter++;
    updateCamera:
        FieldUpdateSceneDollyAngle();
        pActor = (FieldActor*)(g_FieldPlayerActorIndex16 * sizeof(FieldActor) + (mem_addr)g_FieldActors);
        pos.vx = pActor->pActorData->position.vx;
        pos.vy = pActor->pActorData->position.vy;
        pos.vz = pActor->pActorData->position.vz;
        FieldCameraUpdateFromTarget(&pos, (s16)pActor->pActorData->curYPos);
        if (!(g_Scene.flags & 0x4000)) {
            func_8007B1C4((s16)(g_CameraEye2.vx >> 16), (s16)(g_CameraEye2.vz >> 16),
                g_FieldWalkmeshTriCount - 1, &point, &normal);
            if ((s16)(g_CameraEye2.vy >> 16) > point.vy) {
                g_CameraEye2.vy = point.vy << 16;
            }
        }
        pCameraMode = &g_FieldCameraMode;
        if (*pCameraMode == FIELD_CAMERA_MODE_DOLLY) {
            atDistance = FieldGetVec2Magnitude((s16)(g_CameraAt2.vx >> 16) - (s16)(g_CameraAt.vx >> 16),
                (s16)(g_CameraAt2.vz >> 16) - (s16)(g_CameraAt.vz >> 16));
            eyeDistance = FieldGetVec2Magnitude((s16)(g_CameraEye2.vx >> 16) - (s16)(g_CameraEye.vx >> 16),
                (s16)(g_CameraEye2.vz >> 16) - (s16)(g_CameraEye.vz >> 16));
            if (atDistance < FIELD_CAMERA_DOLLY_SETTLE_DISTANCE &&
                eyeDistance < FIELD_CAMERA_DOLLY_SETTLE_DISTANCE) {
                *pCameraMode = 0;
            }
        }
        break;
    case 1:
        flags = g_CamMovementFlags;
        g_FieldCameraStepDecayCounter = 0;
        g_FieldCameraDollyFrameCounter = 0;
        if (flags & FIELD_CAMERA_AT_MOVEMENT_ACTIVE) {
            duration = g_CamAtMovementDuration;
            if (duration != 0) {
                g_CamAtMovementCurrentVx += g_CamAtMovementDelta.vx;
                g_CamAtMovementCurrentVy += g_CamAtMovementDelta.vy;
                g_CamAtMovementCurrentVz += g_CamAtMovementDelta.vz;
            }
            duration--;
            g_CamAtMovementDuration = duration;
            if (duration == 0) {
                g_CamMovementFlags = flags & ~FIELD_CAMERA_AT_MOVEMENT_ACTIVE;
            }
            g_CameraAt2.vx = g_CamAtMovementCurrent.vx;
            g_CameraAt2.vy = g_CamAtMovementCurrent.vy;
            g_CameraAt2.vz = g_CamAtMovementCurrent.vz;
        }
        pFlags = &g_CamMovementFlags;
        flags = *pFlags;
        if (flags & FIELD_CAMERA_EYE_MOVEMENT_ACTIVE) {
            duration = g_CamEyeMovementDuration;
            if (duration != 0) {
                g_CamEyeMovementCurrentVx += g_CamEyeMovementDelta.vx;
                g_CamEyeMovementCurrentVy += g_CamEyeMovementDelta.vy;
                g_CamEyeMovementCurrentVz += g_CamEyeMovementDelta.vz;
            }
            duration--;
            g_CamEyeMovementDuration = duration;
            if (duration == 0) {
                *pFlags = flags & ~FIELD_CAMERA_EYE_MOVEMENT_ACTIVE;
            }
            g_CameraEye2.vx = g_CamEyeMovementCurrent.vx;
            g_CameraEye2.vy = g_CamEyeMovementCurrent.vy;
            g_CameraEye2.vz = g_CamEyeMovementCurrent.vz;
        }
        break;
    }

    FieldCameraInterpolateAndShake();
    g_Scene.sceneAngle.vy &= FIELD_ANGLE_MASK;
}

void FieldRotateEyeAboutAt(VECTOR* pEye, VECTOR* pAt) {
    MATRIX matSceneRotation;
    VECTOR distance;
    VECTOR transformed;

    PushMatrix();
    RotMatrix(&g_Scene.sceneAngle, &matSceneRotation);
    distance.vx = pAt->vx - pEye->vx;
    distance.vy = pAt->vy - pEye->vy;
    distance.vz = pAt->vz - pEye->vz;
    ApplyMatrixLV(&matSceneRotation, &distance, &transformed);
    pEye->vx = transformed.vx + pAt->vx;
    pEye->vz = transformed.vz + pAt->vz;
    PopMatrix();
}

// Widens the high half of each of the three words into the word itself
void FieldSignExtendHighHalves(long* pValues) {
    int value0 = ((s16*)pValues)[1];
    int value1 = ((s16*)pValues)[3];
    int value2 = ((s16*)pValues)[5];

    pValues[0] = value0;
    pValues[1] = value1;
    pValues[2] = value2;
}

// Computes a LookAt / View Matrix
// Eye: The position of the camera
// At: The point we're looking at
void FieldMatrixLookAt(MATRIX* pMatLookAt, VECTOR* pEye, VECTOR* pAt, VECTOR* pUp) {
    VECTOR vecWork;
    VECTOR zAxis;
    VECTOR xAxis;
    VECTOR yAxis;
    SVECTOR translation;

    // Forward direction (X-Axis) is defined by the line going from the eye and
    // the point we're looking at
    vecWork.vx = CONV_TO_GTE(pAt->vx - pEye->vx);
    vecWork.vy = CONV_TO_GTE(pAt->vy - pEye->vy);
    vecWork.vz = CONV_TO_GTE(pAt->vz - pEye->vz);
    
    yAxis.vx = pUp->vx;
    yAxis.vy = pUp->vy;
    yAxis.vz = pUp->vz;
    yAxis.vx >>= 0x10;
    yAxis.vy >>= 0x10;
    yAxis.vz >>= 0x10;
    
    VectorNormal(&vecWork, &zAxis);

    // Given a vector pointing in the upwards direction, we use the cross product
    // to get our right direction (Z-Axis)
    OuterProduct12(&yAxis, &zAxis, &vecWork);
    VectorNormal(&vecWork, &xAxis);

    // Finally, knowing our two other basis vectors a cross product between them
    // gives the remaining basis vector for the Y-Axis
    OuterProduct12(&zAxis, &xAxis, &vecWork);
    VectorNormal(&vecWork, &yAxis);
    
    pMatLookAt->m[0][0] = xAxis.vx;
    pMatLookAt->m[0][1] = xAxis.vy;
    pMatLookAt->m[0][2] = xAxis.vz;
    pMatLookAt->m[1][0] = yAxis.vx;
    pMatLookAt->m[1][1] = yAxis.vy;
    pMatLookAt->m[1][2] = yAxis.vz;
    pMatLookAt->m[2][0] = zAxis.vx;
    pMatLookAt->m[2][1] = zAxis.vy;
    pMatLookAt->m[2][2] = zAxis.vz;
    
    translation.vx = CONV_TO_GTE(pEye->vx) * 3;
    translation.vy = CONV_TO_GTE(pEye->vy) * 3;
    translation.vz = CONV_TO_GTE(pEye->vz) * 3;

    // We need to translate the eye position back to the origin first,
    // and combine the translation and rotation operation into a single matrix.
    ApplyMatrix(pMatLookAt, &translation, &vecWork);
    pMatLookAt->t[0] = -vecWork.vx;
    pMatLookAt->t[1] = -vecWork.vy;
    pMatLookAt->t[2] = -vecWork.vz;
}

int FieldMathInterpolateAngle(int from, int to, int delta) {
    int difference;
    int nextAngle;

    difference = PSX_ANGLE(from - to);

    // If we have less than 180 degrees difference we subtract the delta
    if (difference < PSX_DEGREES(180)) {
        nextAngle = from - delta;
        difference = PSX_ANGLE(nextAngle - to);
        if (difference >= PSX_DEGREES(180)) {
            nextAngle = to;
        }
        return PSX_ANGLE(nextAngle);
    } 
    
    // If our difference is greater than 180 degrees we add our delta
    nextAngle = from + delta;
    difference = PSX_ANGLE(nextAngle - to);
    if (difference < PSX_DEGREES(180)) {
        nextAngle = to;
    }
    return PSX_ANGLE(nextAngle);
}

// If 0, the angle will be updated in steps rather than directly set to the target
extern s32 g_FieldSkipCounter;

int FieldMathUpdateAngle(int curAngle, int targetAngle, int delta) {
    int result;
    if (g_FieldSkipCounter == 0) {
        result = FieldMathInterpolateAngle(curAngle, targetAngle, delta);
    } else {
        result = PSX_ANGLE(targetAngle);
    }
    return result;
}


// .rodata (must move to C with the function):
// const char D_8006FB04[0xC] = "MATRIX    ";

extern MATRIX D_800AFC30;
extern s32 D_800AFC44;
extern s32 D_800AFC48;
extern s32 D_800AFC4C;
extern MATRIX g_FieldPreviousViewMatrix;
extern s32 g_FieldCameraShakeOffset;
extern s32 g_FieldCameraShakeOffsetY;
extern s32 g_FieldCameraShakeOffsetZ;
extern SVECTOR g_FieldRotationVector;
extern VECTOR g_CameraEye;
extern VECTOR g_CameraAt;
extern VECTOR g_CameraUp;
extern VECTOR g_CameraAt2;
extern VECTOR g_CameraEye2;
extern s32 D_800B00B4;
extern s16 g_FieldActorUpdateAngle;
extern u_char g_FieldDisableActorRender;
extern s32 g_FieldActiveActorCount;

extern void func_8008110C(void);
extern void FieldCameraUpdate(void);
extern void func_80281B00(const char* pName);
extern void func_800223B0(SpriteData* pSpriteData, s16 direction);
extern void SpriteSetDirection(SpriteData* pSpriteData, s16 direction);
extern long FieldGetVec2Magnitude(long x, long z);
extern const char D_8006FB04[];

// best 78.00%, 1136 bytes against retail's 1144 (284 / 286 insns). Both scratchpad stack
// switches (FieldCameraUpdate, FieldMatrixCreateWorldToScreen) come out as retail's words
// through SetTempStack; func_8007554C holds the unit's third.
// Open: retail keeps ONE base ($s0 = &g_CameraAt.vz, 0x800AF898) and reaches g_CameraEye.vx
// at -0x18, g_CameraUp at +8 and g_Scene.viewMatrix at +0xF8 off it (frame 0x48); this body
// materialises a second base for the eye loads and saves s3 (frame 0x50). Retail also reads
// g_CameraEye.vz and g_CameraAt2 absolute, so one struct over the camera block does not
// explain it. Inlining pView/pUp (76.84%), a do/while(0) after pCam (75.24%) do not help.
// The updateAngle/targetAngle block is laid out on the other side, and rotation.vy/unk11E
// load with lhu + sll/sra where retail uses lh.
// Converting it also means defining D_8006FB04 (the unit's first .rodata string) in C.
// Presets screened before the switch was expressible: cdk and 2.6.0 both worse.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/field/nonmatchings/main/misc2", func_800739C0);
#else
void func_800739C0(void) {
    VECTOR eye;
    VECTOR at;
    int i;
    FieldActor* pActor;
    FieldActor* pTailActor;
    ActorData* pActorData;
    MATRIX* pView;
    VECTOR* pUp;
    u_char* pCam;
    s16 targetAngle;
    s16 updateAngle;

    func_8008110C();
    RotMatrix(&g_FieldRotationVector, &D_800AFC30);
    // &g_CameraAt.vz: the original reaches g_CameraEye.vx, g_CameraUp and
    // g_Scene.viewMatrix off this one base register, as displacements.
    pCam = (u_char*)&g_CameraAt + 8;
    pView = (MATRIX*)(pCam + 0xF8);
    pUp = (VECTOR*)(pCam + 8);
    D_800AFC4C = 0;
    D_800AFC48 = 0;
    D_800AFC44 = 0;

    g_CamInterpolation.curAngleY = ratan2(*(s32*)pCam - g_CameraEye.vz,
        g_CameraAt.vx - *(s32*)(pCam - 0x18)) - 0x400;
    g_CamInterpolation.targetAngleY = ratan2(g_CameraAt2.vz - g_CameraEye2.vz,
        g_CameraAt2.vx - g_CameraEye2.vx) - 0x400;
    D_800B00B4 = ratan2(FieldGetVec2Magnitude((g_CameraAt.vx - g_CameraEye.vx) >> 16,
            (g_CameraAt.vz - g_CameraEye.vz) >> 16),
        (g_CameraAt.vy - g_CameraEye.vy) >> 16);

    SetTempStack(SCRATCH_STACK_TOP);
    FieldCameraUpdate();
    ResetTempStack();

    eye.vx = *(s32*)(pCam - 0x18);
    eye.vx += g_FieldCameraShakeOffset;
    eye.vy = g_CameraEye.vy;
    eye.vy += g_FieldCameraShakeOffsetY;
    eye.vz = g_CameraEye.vz;
    eye.vz += g_FieldCameraShakeOffsetZ;
    at.vx = g_CameraAt.vx;
    at.vx += g_FieldCameraShakeOffset;
    at.vy = g_CameraAt.vy;
    at.vy += g_FieldCameraShakeOffsetY;
    at.vz = *(s32*)pCam;
    at.vz += g_FieldCameraShakeOffsetZ;

    if (g_FieldSkipCounter != 0) {
        FieldMatrixLookAt(pView, &eye, &at, pUp);
        g_FieldPreviousViewMatrix = *pView;
    } else {
        *pView = g_FieldPreviousViewMatrix;
        FieldMatrixLookAt(&g_FieldPreviousViewMatrix, &eye, &at, pUp);
    }

    SetTempStack(SCRATCH_STACK_TOP);
    FieldMatrixCreateWorldToScreen();
    ResetTempStack();

    for (i = 0; i < g_FieldActiveActorCount; i++) {
        pActor = (FieldActor*)(i * 0x5C + (int)g_FieldActors);
        pActorData = pActor->pActorData;
        if (!(pActor->status & 0xF40))
            continue;
        if (pActor->status & 0x20)
            continue;
        if (pActorData->flags & 0x100000)
            continue;
        if ((pActorData->flags & 0x600) == 0x200)
            continue;

        if (!(pActorData->scriptFlags.flags & 0x8000)) {
            if (pActorData->curWalkmeshTriMaterial & 0x200000) {
                updateAngle = 0x200;
                if (pActorData->scriptFlags.flags & 0x1800) {
                    updateAngle = (pActorData->flags & 0x2000) ? g_FieldActorUpdateAngle
                                                              : pActorData->updateAngle;
                    targetAngle = pActorData->rotation.vy;
                } else {
                    targetAngle = (((pActorData->curWalkmeshTriMaterial >> 11) - 2) & 7) << 9;
                }
            } else {
                updateAngle = (pActorData->flags & 0x2000) ? g_FieldActorUpdateAngle
                                                           : pActorData->updateAngle;
                targetAngle = pActorData->rotation.vy;
            }
            pActorData->rotation.vz = FieldMathUpdateAngle(pActorData->rotation.vz,
                targetAngle, updateAngle);
        }

        if (g_FieldDisableActorRender == 0) {
            if (!(pActorData->flags & 0x1000000)) {
                func_800223B0((SpriteData*)pActor->pSpriteData,
                    (s16)((u_short)g_CamInterpolation.curAngleY
                        + (u_short)pActorData->rotation.vz));
            } else {
                SpriteSetDirection((SpriteData*)pActor->pSpriteData, pActorData->rotation.vz);
            }
        }
    }

    if (g_FieldSystemMode == SYSTEM_MODE_PC_HDD) {
        func_80281B00(D_8006FB04);
    }
}
#endif

void FieldUpdateActorRenderModes(void) {
    int i;
    FieldActor* pActor;
    FieldActorModelData* pModel;

    for (i = 0; i < g_FieldNumActors; i++) {
        pActor = &g_FieldActors[i];
        if (pActor->status & 0x40) {
            continue;
        }

        pModel = pActor->pModelData;
        FieldActorModelComputeCenterAndSize(pModel);

        if (g_FieldFogEnabled != 0) {
            if (pActor->status & 0x10) {
                pModel->renderMode = 5;
            } else {
                pModel->renderMode = 4;
            }
        } else if (pActor->status & 0xC) {
            pModel->renderMode = 1;
        } else if (pActor->status & 0x4000) {
            pModel->renderMode = 3;
        } else if (pActor->status & 0x10) {
            pModel->renderMode = 2;
        } else {
            pModel->renderMode = 0;
        }
    }
}

void FieldClearAndSwapOTagInternal(void) {
    if (g_FieldSystemMode == SYSTEM_MODE_PC_HDD)
        asm("break 0x400");

    g_FieldCurRenderContextIndex = (g_FieldCurRenderContextIndex + 1) % FIELD_RENDER_CONTEXT_COUNT;
    g_FieldCurRenderContext = &g_FieldRenderContexts[g_FieldCurRenderContextIndex];
    ClearOTagR(g_FieldCurRenderContext->ot3, 0x8);
}

void FieldClearAndSwapOTag(void) {
    FieldClearAndSwapOTagInternal();
    ClearOTagR(g_FieldCurRenderContext->ot1, FIELD_OT_MAX_SIZE);
    if (g_FieldRenderContextUseOT2) {
        ClearOTagR(g_FieldCurRenderContext->ot2, FIELD_OT_MAX_SIZE);
    }
}

void FieldMatrixCopy(MATRIX* dest, MATRIX* source) {
    FieldMatrixCopyTransform(dest, source);
    FieldMatrixCopyTranslation(dest, source);
}

void FieldMatrixCopyTranslation(MATRIX* dest, MATRIX* source) {
    dest->t[0] = source->t[0];
    dest->t[1] = source->t[1];
    dest->t[2] = source->t[2];
}

void FieldMatrixCopyTransform(MATRIX* dest, MATRIX* source) {
    dest->m[0][0] = source->m[0][0];
    dest->m[0][1] = source->m[0][1];
    dest->m[0][2] = source->m[0][2];
    dest->m[1][0] = source->m[1][0];
    dest->m[1][1] = source->m[1][1];
    dest->m[1][2] = source->m[1][2];
    dest->m[2][0] = source->m[2][0];
    dest->m[2][1] = source->m[2][1];
    dest->m[2][2] = source->m[2][2];
}

// 97.44% / 1432 bytes (retail is 1428: 0x80074108..0x8007469C, 357 insns). What it is: an
// 8-row sprite sheet fill from D_800AFC08 into D_800AFD24 (a row zeroed when
// g_Scene.dollyStop & D_800ADC24[i]), a RECT at 0x800B004C with w = 0x80 and
// LoadImage(&rect, D_800AFD24), SetGeomScreen(0x80), SetGeomOffset(0x10A, 0xA6), a
// FieldMatrixLookAt whose pEye is (0, g_CameraEye.vy - g_CameraAt.vy,
// -FieldGetVec2Magnitude(...) << 16) with a zero pAt, the identity/CompMatrix/MulMatrix*
// chain over the 0x10/0x30/0x50/0x70/0x90 stack matrices, and two
// g_FieldCompassDisabled / g_FieldSkipCounter / g_FieldDisableCompassRender guarded passes:
// FieldRenderQuad over the compass quad (slot 0x14) with matCoord, then
// FieldRenderQuadScreenRect plus 20 FieldRenderQuad over the D_800B06BC quads and 4 more
// from slot 0x15 with matProj. Tail patches a prim's top byte between
// D_800B1E00[g_FieldCurRenderContextIndex] and the context's ot3[0], then
// SetGeomOffset(0xA0, 0x70) and SetGeomScreen(g_Scene.sceneScrZ). Frame 0xF8.
//
// The structure is right - every call, branch, loop, stack slot, stack-argument store and
// the WHOLE first half (sheet fill, LoadImage, the camera vectors, LookAt, the CompMatrix
// chain) is instruction-identical. Residuals, all measured this round (round 340):
// 1. ONE INSTRUCTION OVER, still the blocker, and it can never link as it stands. The last
//    FieldRenderQuad loop (D_800B0FEC, i = 0x15..0x18) needs the per-iteration copy of the
//    induction pointer at the TOP of the body (`addu a1,s1,zero` preceded only by the loop
//    label, increment `addiu s1,s1,0x70` right after it, empty latch), which is what frees
//    the back-edge delay slot for the 0xFFFFFF `lui`. This build always produces the OTHER
//    loop.c form: a preheader initialiser plus the copy in the latch, so the copy takes the
//    delay slot and the `lui` moves after the loop - one instruction more than retail.
//    Diagnosed as loop.c's move_movables turning the per-iteration copy of a biv into a
//    SECOND biv; every spelling tried keeps the latch copy: `pQuad++` in the argument
//    (95.62, and its preheader order is wrong too), `pQuad` + a separate `pQuad++`
//    (95.13), `pCurrentQuad = pQuad++` (95.62), do-while with the increments in the body
//    (95.18), `goto` loop (95.56), `for (;;)` + if/else + break (94.82, 1436 bytes). The
//    BEST is the strength-reduced index `&D_800B0FEC[i - 0x15]`, which is the only spelling
//    that also reproduces retail's preheader order (`ori s0,0x15`; `ori s2,0x80D4`;
//    `lui/addiu s1`) - 97.44.
//    Round 341 sharpened that and measured four more shapes. The delta is EXACTLY ONE insn,
//    and it is the preheader initialiser of the second biv (`addu a1,s1,zero` before the
//    loop, paid for by the latch copy `addu a1,s1,zero` in the branch delay slot). Retail
//    has ONE `a1 = s1` at the head of the body and no initialiser. The copy itself cannot
//    go away: the pointer biv is bumped before the `jal`, so the argument needs its own
//    register. The three shapes settle the body order, which is the tell: retail is [copy,
//    `addiu a2,sp,0x10`, s1 bump, s0 bump], the index spelling is [a2, s1 bump, s0 bump]
//    plus the latch copy, and every pointer spelling is [s1 bump, a2, s0 bump] plus the
//    latch copy (96.28). Measured this round and no better: `pCurrentQuad = &D_800B0FEC[i -
//    0x15];` passed as the argument (byte-identical to the index form - cse merges it),
//    read-and-bump `&D_800B0FEC[i++ - 0x15]` with an empty for-increment (97.34; it moves
//    both bumps to the very top of the body, ahead of the a2), the round-318
//    guard-plus-bottom-test (`i = 0x15; if (i < 0x19) { do { ...; i++; } while (i < 0x19);`
//    - byte-identical to the for form), and `pQuad++` in the argument plus
//    `pCurrentQuad = pQuad; pQuad++;` in source order (96.28). So unlike round 338 the loop
//    CONSTRUCT is not a lever here: for, while, do-while and guard+bottom-test all
//    normalise to one shape. Not a preset question either - try_flags measured 2.6.0 at
//    97.44 (identical) and 2.7.2-cdk at 78.20. permute.sh cannot run on this function at
//    all: its parser rejects the file (`conversion to non-scalar type requested`, base.c
//    fails to compile), so the register-order search is unavailable - which is why this is
//    parked with the number instead of permuted.
// 2. The tail's three ot3[0] accesses: retail keeps the context in $a2 and the prim word in
//    $a1, with the 0xFFFFFF mask in $a3 (its `lui` filling the three guard delay slots) and
//    the D_800B1E00 base materialised BEFORE the index shifts. This build puts the context
//    in $a3, the mask in $t1 and the D_800B1E00 base after the shifts - same instruction
//    count, one register rotation over. `pRenderContext`/`pOverlayTag` locals are required
//    (inlining the global reloads it after the tag store, 3 extra insns). Same count.
// 3. SOLVED this round - do not re-derive: the camera base. Retail keeps ONE register
//    (`lui/addiu` of g_CameraEye + 0x4) and reaches the up vector as `addiu a3,s0,0x1C`
//    with NO relocation. A partial view struct declared in this file and based at
//    `&g_CameraEye.vy` reproduces it exactly (`FieldCameraVectors` below: eyeY at 0x0 is
//    g_CameraEye.vy, `up` at 0x1C is g_CameraUp). Writing g_CameraEye.vy / g_CameraUp by
//    name instead gives two separate symbol materialisations (the subobject-base wall).
// 4. SOLVED this round: the trigger-zone screen offsets. Retail reaches 0x800ADC34 as
//    g_pFieldTriggerZones + 0x40 (the symbol is at 0x800ADBF4) and reads it with `lh`, so
//    the source took `((s16 *)((u8 *)&g_pFieldTriggerZones + 0x40))[k]`; spelling them as
//    D_800ADC24[8 + k*2] links to the same bytes but objdiff can never agree on the reloc.
//    The masks above them stay D_800ADC24 (retail names that symbol). The counter starts at
//    0x10 because 0x700 / 0x70 = 16, so the trigger quads are D_800B06BC[0x10..0x13], and
//    D_800B0F7C / D_800B0FEC are the quads at D_800B06BC + 20 and + 21 (Quad is 0x70 bytes),
//    which is why their references carry no offset.
// 5. `li s2,0x80D4` and `addiu a2,sp,0x70` land one slot apart from retail inside both quad
//    loop preheaders (harmless reorder; the index spelling above fixes loop 3's).
//
// Host-side tip that made this round cheap: `.venv/bin/elfObjDisasm --functions <Func> -a
// build/src/field/main/misc2.c.o /tmp/out` disassembles the compiled object (relocations
// resolved, labels printed) without docker, so a loop's exact instruction order can be read
// instead of inferred from diff_func's side-by-side.
//
// Round 415 re-measured the parked body: 97.44% / 1432 bytes / 358 insns against retail's
// 357, so it still cannot link. The residual is confirmed as ONE instruction: loop 3's
// back-edge delay slot holds `move a1,s1` (a dead second-biv increment) where retail has
// the tail's `lui a3,0xFF0000`. Re-measured loop 3 spelled `pQuad = D_800B0FEC;` with
// `pQuad++` in the argument: 96.28% / 1432, the SAME +1 latch copy, plus the wrong
// preheader order (`lui/addiu s1` before `li s0,0x15`; retail has it after) - so the index
// spelling stays the best. NEW fact that narrows it: the trip count is NOT the trigger. The
// compass loop (loop 1) is the same construct, and giving it loop 3's bound (0x18, four
// iterations) still produces retail's body-top copy with a `nop` back-edge slot and NO
// latch copy. Our loop 1 and loop 3 compiled bodies are the same sequence ([move a1,s1,
// addiu s1, addiu a2, addiu s0]) yet only loop 3 gains the latch copy, and loop 3 is the
// only one whose fall-through is a duplicate `lui` that reorg could have taken for the slot.
// So the trigger is loop 3's context (the third guard's register state, which is also why
// the tail keeps the mask in $t1 where retail has $a3 - residual 2), not the loop
// construct. Source-side spellings of this loop are exhausted; next lead is the tail's
// register rotation, which shares that state.
extern long FieldGetVec2Magnitude(long x, long z);
extern void FieldRenderQuad(u_long* ot, Quad* pQuad, MATRIX* pMatTransform, int renderContext);
extern void FieldRenderQuadScreenRect(u_long* ot, Quad* pQuad, MATRIX* pMatTransform, int renderContext);
extern int g_FieldCurRenderContextIndex;
extern RenderContext* g_FieldCurRenderContext;
extern u_char g_FieldCompassDisabled;
extern s32 g_FieldDisableCompassRender;
extern s16 D_800ADB48; // Compass angle, interpolated towards D_800ADB4A every frame
extern s16 D_800ADB4A; // Compass angle the player actor's facing asks for
extern u16 D_800ADC24[]; // Eight dollyStop masks, then four x/y screen offsets for the compass
extern u16 D_800AFC08[]; // Sprite sheet whose rows are copied into D_800AFD24
extern u16 D_800AFD24[]; // Sprite sheet uploaded to VRAM once every direction mask is resolved
extern RECT D_800B004C; // LoadImage rect of the sprite sheet
extern Quad D_800B06BC[]; // Trigger zone quads, then the compass and screen overlay quads
extern Quad D_800B0F7C[]; // Compass quad
extern Quad D_800B0FEC[]; // Screen overlay quads
extern u8 D_800B1E00[];

// The camera vector block seen from the eye's y component: retail keeps that address in a
// register and reaches the up vector as +0x1C with no relocation, so the original source
// took both from one symbol.
typedef struct {
    s32 eyeY; // 0x00: g_CameraEye.vy
    s32 eyeZ; // 0x04
    s32 eyePad; // 0x08
    VECTOR at; // 0x0C: g_CameraAt
    VECTOR up; // 0x1C: g_CameraUp
} FieldCameraVectors;

#define FIELD_SPRITE_SHEET_ROW_COUNT 8
#define FIELD_SPRITE_SHEET_ROW_WIDTH 16
#define FIELD_SPRITE_SHEET_WIDTH 0x80
#define FIELD_OVERLAY_PRIM_SIZE 0xC0
#define FIELD_PRIM_WORD_MASK 0xFFFFFF
#define FIELD_PRIM_TOP_BYTE 0xFF000000

// Round 428 (park lane) re-measured the index spelling: 97.44% / 1432 bytes / 358 insns against
// retail's 357, so it still cannot link. The old note holds. New measurements, do not redo:
// - Retail's loop 2 DOES use the init+latch second biv (preheader 'addu a1,s5,zero', latch
//   'addu a1,s1,zero'), which is exactly what this build emits for loop 3 - so the shape is
//   not wrong by itself. Retail's loops 1 and 3 have the body-top copy instead, and only
//   loop 3 of ours gets the second biv.
// - Loop 3 spelled 'pQuad++' in the argument measures 96.28 and STILL gets the init+latch
//   biv, so it is strictly worse than the index spelling (it also puts 'la s1' before
//   'li s0,0x15' in the preheader). A FRESH pointer local for loop 3 ('pCurrentQuad') is
//   byte-identical to that, so the copy's pseudo identity is not the trigger.
// - The tail's base spelled '&D_800B1E00[i * FIELD_OVERLAY_PRIM_SIZE]' is byte-identical to
//   'D_800B1E00 + i * FIELD_OVERLAY_PRIM_SIZE': it does NOT move 'la D_800B1E00' ahead of the
//   index shifts where retail has it, so that spelling is not residual 2's lever either.
// Named cause of the link blocker: loop 3's argument copy becomes a second biv whose
// preheader initialiser is the +1 insn; the trigger is loop 3's register state (residual 2),
// not the loop construct.
// NOTE to whoever un-parks this body: the declarations below are live on purpose (the parked
// body needs them in scope to compile) EXCEPT g_FieldActors, which must stay undeclared here:
// include/field/actor.h has 'extern FieldActor* volatile g_FieldActors', and re-declaring it
// without the volatile makes the already-matched FieldAnyActorHasFlag8000 100 -> 108 bytes
// (check_bin.sh field catches it; diff_func cannot).
// Round 428: 97.44 / 1432 bytes re-measured with the declarations below live and g_FieldActors
// taken from actor.h (the file's own), so the number is what an un-park sees today.
// Round 441 (park lane): re-measured 97.44 / 1432 bytes / 358 insns against retail's 357, and the
// extra instruction is loop.c's derived biv for the loop-3 call argument in BOTH directions -
// cc1's own output (build/src/field/main/misc2.c.s) has `move $5,$17` before the loop label AND
// in the bne delay slot, while retail's loop 3 has ONE copy inside the body and the tail's
// `lui a3,0xff` in the slot. Three more loop-3 shapes measured, all 358 insns:
// - `i = 0x15; pQuad = D_800B0FEC; do { call(...pQuad...); pQuad++; i++; } while (i < 0x19);`
//   96.31 (also swaps $s0/$s1 roles).
// - `pQuad = D_800B0FEC; for (i = 0x15; i < 0x19; i++) { call(...pQuad...); pQuad++; }` 96.34.
// - `pCurrentQuad = &D_800B0FEC[i - 0x15];` as the loop body's FIRST statement: byte-identical to
//   the index form (copy-propagated away), 97.44.
// The preheader copy and the latch copy come as a pair in every spelling, so the pointer pseudos'
// identity and the loop construct are both ruled out - this is loop.c's decision alone.
// Preset leg closed on this body: gcc-2.7.2-cdk 78.20, gcc-2.6.0 97.44 (same shape), 2.7.2 -O3
// compile-fails, so the derived biv is not a compiler-version fact.
// Open question for the next lane: retail's loops 2 and 3 differ under the SAME compiler (loop 2
// keeps init+latch, loop 3 keeps only a body copy), and the one source difference between them is
// the `i - 0x15` additive offset in loop 3's subscript. That subtract is where the unmeasured
// cause is; nothing about the loop's spelling moves it.
// Round 454 (redo lane): un-parked, re-measured 97.44% / 1432 bytes / 358 insns against retail's
// 357 at index spelling. The residual is ONE instruction: retail's loop 3 copies its argument in
// the BODY (single 'addu a1,s1,zero' right after the loop label), ours has the same copy hoisted
// out - 'move a1,s1' in the preheader plus a re-copy in the bne delay slot after 'addiu s1,s1,0x70'
// - i.e. loop.c replaced the body movable with the init+latch pair. Only loop 3 does this; loops 1
// and 2 in this same body match retail (loop 1 body copy, loop 2 init+latch, exactly as retail).
// New measurements this round, do not redo:
// - TRIP COUNT IS NOT THE TRIGGER. Loop 1 has the SAME body and the SAME 'pQuad++' argument
//   spelling as loop 3 and keeps its body copy when its bound is changed to 0x16 (2 iterations,
//   358 insns) and to 0x18 (4 iterations, the same count as loop 3, 358 insns). So the movable's
//   savings/iteration-count analysis is ruled out; the decision depends on the loop's surrounding
//   RTL, not on the loop body, its bound or its position as a spelled loop.
// - A DIFFERENT COUNTER PSEUDO for loop 3 ('k' instead of the function-wide 'i', same index
//   spelling) still hoists: 96.42% / 1432 bytes (worse tail registers), so the shared counter
//   variable is ruled out too.
// permute.sh CANNOT run on this body: its parser rejects the preprocessed base
// ('/tmp/permuter_xxx.c:2041: conversion to non-scalar type requested'), so this park has had no
// permuter pass; a future lane would have to simplify the body before it can.
// Untried and unmeasured: nothing in the loop-3 spelling; the remaining question is what in the
// surrounding RTL (register pressure and the addresses live across loops 2 and 3) flips loop.c's
// move_movables for an otherwise identical loop.
// Round 467 (park lane): un-parked, re-measured 97.44% / 1432 bytes / 358 insns against retail's
// 357, and the +1 is exactly the round-454 residual: our loop 3 is [move a1,s1 in the preheader]
// [addiu a2,sp,0x10][addiu s1,s1,0x70][addiu s0,s0,1] with the copy repeated in the back-edge
// delay slot, retail is [addu a1,s1,zero at the loop label][addiu a2][bump][bump] with the tail's
// lui a3,0xFF0000 taken for that slot. New measurement, do not redo: the ONE-ARRAY spelling
// &D_800B06BC[i] for the third loop (D_800B0FEC IS D_800B06BC[0x15], i.e. 0x800B0FEC + Quad
// stride arithmetic, so this is the realistic form and its preheader only needs the same folded
// 0x800B0FEC immediate) measures 97.41% / 1432 / 358 - the same latch copy plus one reloc-name
// row, so the index ADDEND is not what flips loop.c either. That closes the last untried item and
// matches tools/rounds/levers.md (g-movable-copy-hoist-is-context-not-spelling and
// g-a-plus-one-in-the-loop-test-is-what-hoists-the-argument-copy): with a bare test, no addend and
// every pointer form hoisting, the decision is loop.c's and no source spelling reaches the
// body-copy form. NOTE for the next lane: residual 2 (the tail's $a3/$t1 mask rotation) CANNOT be
// the cause of residual 1 - loop optimization runs before register allocation, so the two are
// independent, and BOTH would have to be closed to reach 100.
// Round 581 lane: re-measured 97.44% / 1432 bytes / 358 insns against retail's 357 - the note above
// is not stale, and nothing on it was re-tried. lever.py on 'movable copy hoist loop' returns
// g-movable-copy-hoist-is-context-not-spelling, whose measured body IS this function: the movables
// call is loop.c's and runs before regalloc, so residual 2 cannot feed residual 1 and no spelling of
// loop 3 reaches the body-copy form. Below 99%, so no permuter pass is owed (permute.sh cannot parse
// this body in any case). Do not un-park this one without a new idea about loop.c.
// Round 652 lane (redo): un-parked, re-measured 97.44% / 1432 bytes / 358 insns against retail's 357.
// The residual is NOT the strength-reduced index: the loop-3 body is byte-identical to retail
// ([move a1,s1][addiu a2,sp,0x10][addiu s1,s1,0x70][addiu s0,s0,1]) and the ONE extra instruction is a
// copy of that body's first insn sitting in the back-edge delay slot - loop.c's end-of-loop copy, or
// reorg's thread fill - where retail's slot holds the tail's 'lui a3,0xff' (a fall-through fill).
// New measurements this round, do not redo: loop 3 as 'pQuad = D_800B0FEC; for (i = 0x15; i < 0x19;
// i++, pQuad++)' with 'pQuad' as the argument = 96.28% / 358 / 69 differing lines (the latch copy
// stays, so the pointer form is not the trigger); an EMPTY 'do { } while (0);' barrier between the
// 16-iteration quad loop and the loop-3 for is byte-identical to the base (97.44 / 358), so the
// block-boundary lever does not reach a latch copy; and splitting the tail's overlay-tag pointer into
// 'pOverlayTag = (u32*)D_800B1E00;' plus a separate '= (u32*)((u8*)pOverlayTag + index * stride)' (the
// spelling retail's early 'lui a1,%hi(D_800B1E00)' hints at) is 96.93% / 358 / 61 lines - fewer
// differing lines, worse score, still 358 - so residual 2 is not statement order either.
// What is left after those four measurements: 4 ordering swaps (loop-1 preheader 'li s2,0x80D4' vs the
// 'lui/addiu s1' pair; loop-1 body 'addiu a2,sp,0x70' before vs after 'addiu s1,s1,0x70'; the loop-3
// latch copy; the tail's late D_800B1E00 base) - all four are pre-regalloc insert/move decisions or
// reorg slot fills and nothing tried in five rounds moves any of them. permute.sh still cannot parse
// this body ('conversion to non-scalar type requested').
// Round 672 lane (park lane): un-parked, re-measured 97.44% / 1432 bytes / 358 insns against retail's 357 - the note above is not stale and nothing on it was re-tried except item (1) below.
// NEW MEASUREMENT THIS ROUND, and it CONTRADICTS the six-round conclusion that loop 3's copy is
// loop.c's move_movables decision: writing loop 3 with a GOTO BACK EDGE
// ('i = 0x15; pQuad = D_800B0FEC; ScreenOverlayQuad: FieldRenderQuad(ot, pQuad, &matProj, idx);
// pQuad++; i++; if (i < 0x19) goto ScreenOverlayQuad;') is 96.80% / 1432 bytes / 358 insns - i.e.
// the goto proves loop.c did NOT run (its 0x80D4 hoist is gone: 'li $4,0x80d4' and the context
// reload now sit INSIDE the body, which retail also has) yet the 'move $5,$17' argument copy is
// STILL in the preheader with a duplicate in the back-edge delay slot. So the copy's placement is
// not loop.c's movable pass at all, and the goto lever (g-a-goto-back-edge-stops-loop-c-hoisting-
// an-invariant-symbol-address) does NOT reach it. The cost of the goto form is the lost constant
// hoist, so it is strictly worse.
// Where that leaves the residual: the 0x80D4 hoist and the copy placement are TWO different passes.
// Retail's loop 2 keeps the copy in the preheader+latch (as ours does for BOTH loops) and retail's
// loop 3 keeps it in the body, so the pass that differs is the one that runs after loop.c and
// before/inside regalloc - unmeasured candidates: reorg's thread-slot fill (retail's slot holds the
// tail's fresh 'lui a3,0xFF0000', ours the copy) and the allocator's handling of an argument that is
// a plain copy of a biv. A future lane should look at cc1's post-loop dumps (dbr/reorg) rather than
// at any more loop-3 spellings: nine spellings and one preset screen have all been measured.
// 
// Round 692 lane (park lane): un-parked, re-measured 97.44% / 1432 bytes / 358 insns (retail 357). twin_for: no twin; preset leg already closed (cdk 78.20, 2.6.0 97.44), not re-run.
// NEW SYNTHESIS - this re-classifies three of the five remaining hunks and is the lead for the next lane: the 0x00FFFFFF mask pseudo (FIELD_PRIM_WORD_MASK - needed in the guard chain's two branch delay slots, at the loop-3 exit and three times in the tail) is allocated $a3 in retail and $t1 ($9) here, and nearly everything left follows from that ONE register choice. Hunk 2 is the same block with 'lui/ori a3' vs 'lui/ori t1' in the same slots; the whole tail differs only by which pseudo has which register (retail: a1 = hi/lo base of D_800B1E00 loaded FIRST, v1 = index chain, a2 = render context, a3 = mask, 'addu v1,v1,a1', 'lw a1,0(v1)'; ours: base folded into the index chain, context in a3, mask in t1). So the earlier note's '4 ordering swaps, all pre-regalloc' is wrong about these: they are one allocator decision, not statement order.
// The loop-3 back-edge slot follows from it too. Pre-reorg cc1 output has 'bne $2,$0,$L186' followed by 'li $9,0x00ff0000'; reorg duplicated the target's 'move $5,$17' into the slot instead of moving that 'li $9' in, while retail moves the equivalent 'lui a3,0xff' down. So the slot fill is conditional on the mask's register (a3 is fillable there, $9 is not), NOT loop.c's copy decision - which is consistent with the goto-form measurement below that killed the loop.c theory.
// Therefore: the next lane should attack the mask pseudo's register (force its first def into $a3 - e.g. reorder the two tail statements, or move the first use of the mask into a block where $9 is live), not loop-3 spellings; ten of those are measured. Still 358 vs 357 bytes, so nothing here can link.
// Round 734 lane (park lane): un-parked, re-measured, then NEW BEST 97.49% / 61 differing lines / 1432 bytes / 358 insns against retail's 357 (was 97.44 / 63 lines). The mover: loop 1's increment moved into the for clause as 'pQuad++, i++' (pointer first, counter second) with the call passing 'pQuad' - retail's body order 'move a1,s1' / 'addiu a2,sp,0x70' / 'addiu s1,s1,0x70' / 'addiu s0,s0,1' now matches exactly; 'i++, pQuad++' (counter first) gives 'move a1,s1' / 'addiu a2' / 'addiu s0,s0,1' / 'addiu s1,s1,0x70' and 97.43, and 'pQuad++' inside the call gives the original 63-line order. So loop 1's in-block order IS source-sensitive and the for-clause order is the knob.
// NEW STRUCTURAL FACT that kills the round-692 'one allocator decision' synthesis: hunk 1 (loop 1's preheader, the misplaced 'li s2,0x80D4' relative to the 'lui/addiu s1' base init) sits at 0x80074398, BEFORE the mask pseudo's first definition at 0x80074494, so the mask register cannot cause it - there are TWO independent residuals, not one. Loop 1's remaining half is only the preheader order: retail emits the hoisted 0x80D4 const before the biv base init, ours the reverse (loop.c movable-vs-biv-init emission order; no source handle found).
// Also measured this round, all byte-identical to the 61-line body (1432 / 358): swapping the tail's two leading statements ('pOverlayTag = ...' before 'pRenderContext = g_FieldCurRenderContext;'), which retail's own insn order ('lui/addiu a1' base first, then the index chain) suggests - so the base-early-vs-base-late tail difference is not statement order either.
// Blocking residual unchanged: the loop-3 back-edge slot. Retail's slot holds the mask pair's 'lui a3,0xff' MOVED from the fall-through; ours holds a DUPLICATE of the loop head's 'move a1,s1' plus a separate 'lui t1' after it - that duplicate is the 358th instruction and the only thing keeping the body from linking. Both compiles are instruction-identical at that point apart from the mask's register, so the reorg decision is downstream of the mask hand-out (a3 vs t1), and the tail's map follows it (retail a1=base/a2=context/a3=mask, ours v0=base/a3=context/t1=mask). Eleven loop-3 spellings and one preset screen have now been measured; the remaining route is the mask pseudo's register, which no spelling tried has moved.
// Round 745 lane (park lane): un-parked, re-measured 97.49% / 61 differing lines / 1432 bytes / 358 insns against retail's 357 - the round-734 note is NOT stale, and the round-692/734 synthesis (mask pseudo a3 vs t1) is confirmed as the register half of the residual.
// NEW MEASUREMENTS THIS ROUND, do not redo: LOCAL DECLARATION ORDER IS NOT A HANDLE. Two permutations, both byte-identical to the 61-line body (97.49 / 1432 / 358): (1) 'u32 *pOverlayTag; RenderContext *pRenderContext;' moved to the TOP of the scalar block (ahead of pCamera/pActor/pQuad), which is the knob AGENTS.md 3.4 names for register allocation; (2) the whole scalar block moved ABOVE the MATRIX/SVECTOR/VECTOR block with every int/pointer declaration reversed and 'i','k' first. Retail's mask-register hand-out and loop-1's preheader order survive both, so neither is qty-number driven - they come from the RTL's own qty birth order, not from declaration order.
// State of the three residuals (all previously measured, none moved): (a) loop-1 preheader - retail emits the hoisted 0x80D4 const before the biv base init, ours the reverse; (b) the mask pseudo in $a3 (retail) vs $t1 (ours) at three sites; (c) the loop-3 back-edge slot, retail 'lui a3,0xff' moved from the fall-through, ours a DUPLICATE of the loop head's 'move a1,s1' - the 358th instruction and the only thing keeping the body from linking. (a) sits at 0x80074398, before the mask's first def at 0x80074494, so (a) and (b)/(c) are independent: BOTH must close and only (a) has no handle in twelve rounds. 100% is therefore not reachable from any source spelling measured so far; see tools/rounds/levers.md g-movable-copy-hoist-is-context-not-spelling.
// Still open for a future lane: cc1's post-loop dumps (dbr/reorg) on this body, i.e. what makes reorg prefer a target duplicate over the fall-through move. permute.sh cannot parse the body ('conversion to non-scalar type requested'), so the permuter has never run on it.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/field/nonmatchings/main/misc2", func_80074108);
#else
void func_80074108(void) {
    MATRIX matProj; // 0x10: projection matrix, t[2] holds the screen distance
    MATRIX matView; // 0x30
    MATRIX matWork; // 0x50
    MATRIX matCoord; // 0x70
    MATRIX matRot; // 0x90
    SVECTOR vecRot; // 0xB0
    VECTOR vecEye; // 0xB8
    VECTOR vecAt; // 0xC8
    FieldCameraVectors* pCamera;
    FieldActor* pActor;
    RenderContext* pRenderContext;
    Quad* pQuad;
    Quad* pCurrentQuad;
    u32* pOverlayTag;
    s16 nTargetAngle;
    u8 nDollyStop;
    int nMagnitude;
    int nAngle;
    int i;
    int k;

    nDollyStop = g_Scene.dollyStop;
    for (i = 0; i < FIELD_SPRITE_SHEET_ROW_COUNT; i++) {
        if (nDollyStop & D_800ADC24[i]) {
            for (k = 0; k < FIELD_SPRITE_SHEET_ROW_WIDTH; k++) {
                D_800AFD24[i * FIELD_SPRITE_SHEET_ROW_WIDTH + k] = 0;
            }
        } else {
            for (k = 0; k < FIELD_SPRITE_SHEET_ROW_WIDTH; k++) {
                D_800AFD24[i * FIELD_SPRITE_SHEET_ROW_WIDTH + k] = D_800AFC08[k];
            }
        }
    }

    D_800B004C.w = FIELD_SPRITE_SHEET_WIDTH;
    LoadImage(&D_800B004C, D_800AFD24);
    SetGeomScreen(FIELD_SPRITE_SHEET_WIDTH);
    SetGeomOffset(0x10A, 0xA6);

    pCamera = (FieldCameraVectors*)&g_CameraEye.vy;
    vecAt.vx = 0;
    vecAt.vy = 0;
    vecAt.vz = 0;
    vecEye.vx = 0;
    vecEye.vy = pCamera->eyeY - g_CameraAt.vy;
    nMagnitude = FieldGetVec2Magnitude((g_CameraEye.vx - g_CameraAt.vx) >> 16,
        (g_CameraEye.vz - g_CameraAt.vz) >> 16);
    vecEye.vz = -nMagnitude << 16;
    FieldMatrixLookAt(&matView, &vecEye, &vecAt, &pCamera->up);

    FieldMatrixSetIdentity(&matProj);
    matProj.t[2] = FIELD_SPRITE_SHEET_WIDTH;
    SetRotMatrix(&matProj);
    SetTransMatrix(&matProj);

    pActor = (FieldActor*)(g_FieldPlayerActorIndex16 * sizeof(FieldActor) + (mem_addr)g_FieldActors);
    nTargetAngle = (u16)pActor->pActorData->rotation.vy + ((u16)g_CamInterpolation.curAngleY + 0x400);
    D_800ADB4A = nTargetAngle;
    nAngle = FieldMathUpdateAngle(D_800ADB48, nTargetAngle, 0x40);

    D_800ADB48 = nAngle;
    vecRot.vx = 0;
    vecRot.vy = nAngle;
    vecRot.vz = 0;
    FieldMatrixResetTranslation(&matWork);
    RotMatrix(&vecRot, &matWork);
    MulMatrix2(&matView, &matWork);
    matWork.t[2] = 0x1000;
    CompMatrix(&matProj, &matWork, &matCoord);

    if (g_FieldCompassDisabled == 0 && g_FieldSkipCounter == 0 && g_FieldDisableCompassRender == 0) {
        pQuad = D_800B0F7C;
        for (i = 0x14; i < 0x15; pQuad++, i++) {
            FieldRenderQuad(g_FieldCurRenderContext->ot3, pQuad, &matCoord,
                g_FieldCurRenderContextIndex);
        }
    }

    FieldMatrixSetIdentity(&matWork);
    MulMatrix2(&matView, &matWork);
    matWork.t[2] = 0x1000;
    CompMatrix(&matProj, &matWork, &matCoord);
    MulMatrix0(&matProj, &matWork, &g_Scene.worldScaleMatrix);
    SetRotMatrix(&matProj);
    SetTransMatrix(&matProj);
    FieldMatrixSetIdentity(&matWork);
    MulMatrix2(&g_Scene.viewMatrix, &matWork);
    matWork.t[2] = 0x1000;
    CompMatrix(&matProj, &matWork, &matCoord);
    FieldMatrixCopy(&matProj, &matCoord);

    vecRot.vx = 0x400;
    vecRot.vy = 0;
    vecRot.vz = 0;
    RotMatrix(&vecRot, &matRot);

    if (g_FieldCompassDisabled == 0 && g_FieldSkipCounter == 0 && g_FieldDisableCompassRender == 0) {
        for (i = 0x10; i < 0x14; i++) {
            FieldMatrixSetIdentity(&matWork);
            matWork.t[0] = ((s16 *)((u8 *)&g_pFieldTriggerZones + 0x40))[(i - 0x10) * 2];
            matWork.t[2] = ((s16 *)((u8 *)&g_pFieldTriggerZones + 0x40))[(i - 0x10) * 2 + 1];
            CompMatrix(&matProj, &matWork, &matCoord);
            FieldMatrixCopyTransform(&matCoord, &matRot);
            FieldRenderQuadScreenRect(g_FieldCurRenderContext->ot3, &D_800B06BC[i], &matCoord,
                g_FieldCurRenderContextIndex);
        }

        for (i = 0; i < 0x10; i++) {
            FieldRenderQuad(g_FieldCurRenderContext->ot3, &D_800B06BC[i], &matProj,
                g_FieldCurRenderContextIndex);
        }

        for (i = 0x15; i < 0x19; i++) {
            FieldRenderQuad(g_FieldCurRenderContext->ot3, &D_800B0FEC[i - 0x15], &matProj,
                g_FieldCurRenderContextIndex);
        }
    }

    pRenderContext = g_FieldCurRenderContext;
    pOverlayTag = (u32*)(D_800B1E00 + g_FieldCurRenderContextIndex * FIELD_OVERLAY_PRIM_SIZE);
    *pOverlayTag = (*pOverlayTag & FIELD_PRIM_TOP_BYTE) |
        (pRenderContext->ot3[0] & FIELD_PRIM_WORD_MASK);
    pRenderContext->ot3[0] = (pRenderContext->ot3[0] & FIELD_PRIM_TOP_BYTE) |
        ((u32)pOverlayTag & FIELD_PRIM_WORD_MASK);

    SetGeomOffset(0xA0, 0x70);
    SetGeomScreen(g_Scene.sceneScrZ);
}
#endif













// Returns 1 if an actor wants its position reported to the script VM
int FieldAnyActorHasFlag8000(void) {
    int i;
    FieldActor* pActors;

    for (i = 0; i < g_FieldNumActors; i++) {
        // The actor array is read once, not per iteration
        pActors = *(FieldActor**)&g_FieldActors;
        if (!(pActors[i].status & 0x40) && (pActors[i].status & 0x8000)) {
            return 1;
        }
    }
    return 0;
}

extern u16 g_FieldP2ButtonsPressed; // Buttons pressed this frame (player 2)
extern u16 g_FieldP1ButtonsReleased; // Buttons released this frame (player 1)
extern u16 g_FieldP2ButtonsReleased; // Buttons released this frame (player 2)
extern u16 g_FieldButtonsPressedOnce; // Buttons pressed this frame, first press only (player 1)
extern u16 g_FieldP2ButtonsPressedOnce; // Buttons pressed this frame, first press only (player 2)
extern u16 g_FieldButtonPollMask; // Mask of buttons polled by the field
extern s32 g_FieldMapChangeGate;
extern int g_FieldMouseState[];
extern int ControllerPopState(void);
extern void ControllerResetState(void);
extern void FieldGetMouseState(int controllerIndex, int* pOut);

void FieldPollControllers(void) {
    g_FieldP1ButtonsPressed = 0;
    g_FieldP2ButtonsPressed = 0;
    g_FieldP1ButtonsReleased = 0;
    g_FieldP2ButtonsReleased = 0;
    g_FieldButtonsPressedOnce = 0;
    g_FieldP2ButtonsPressedOnce = 0;

    while (ControllerPopState()) {
        g_FieldP1ButtonsPressed |= g_C1ButtonState & g_FieldControl.controllerBtnMask;
        g_FieldP2ButtonsPressed |= g_C2ButtonState;
        g_FieldP1ButtonsReleased |= g_C1ButtonStateReleased & g_FieldControl.controllerBtnMask;
        g_FieldP2ButtonsReleased |= g_C2ButtonStateReleased;
        g_FieldButtonsPressedOnce |= g_C1ButtonStatePressedOnce & g_FieldControl.controllerBtnMask;
        g_FieldP2ButtonsPressedOnce |= g_C2ButtonStatePressedOnce;
    }

    g_FieldP1ButtonsPressed &= g_FieldButtonPollMask;
    g_FieldP1ButtonsReleased &= g_FieldButtonPollMask;
    g_FieldButtonsPressedOnce &= g_FieldButtonPollMask;

    ControllerResetState();
    FieldGetMouseState(1, g_FieldMouseState);

    if (g_FieldSkipCounter != 0) {
        g_FieldP1ButtonsPressed = 0;
        g_FieldP2ButtonsPressed = 0;
        g_FieldP1ButtonsReleased = 0;
        g_FieldP2ButtonsReleased = 0;
        g_FieldButtonsPressedOnce = 0;
        g_FieldP2ButtonsPressedOnce = 0;
    }

    if (g_FieldMapChangeGate == 0) {
        g_FieldP1ButtonsReleased &= ~CTRL_BTN_SQUARE;
    }
}

// 99.08%: 581 instructions / 2340 bytes like retail, 66 differing lines, none a
// missing or extra instruction. Residual: (1) &g_FieldFogEnabled is held in $s1
// where retail has $s2 (10 prologue/epilogue lines); (2) retail forms
// &g_Scene.worldToScreenMatrix for the first CompMatrix as `addiu s1,s0,-96;
// move a0,s1`, we get `lui/addiu a0`; (3) `addiu s5,s1,68` is hoisted before
// `li s8,1` instead of after `addiu s7`; (4) the spilled forceDraw sits at 160($sp),
// retail 152 - retail's 8 extra frame bytes are above it (a reload spill slot), and
// the dead unused[2] that restores the 208-byte frame goes below it. The rest is
// relocation names (g_Scene+0x180 for g_FieldActors). Permuter cannot parse the
// GTE macros. The g_Scene/g_FieldFogEnabled overlays and the two actor-table
// pointers are what make cc1 hoist the addresses retail keeps in $s5/$s7.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/field/nonmatchings/main/misc2", FieldRenderModels);
#else
// Block at g_FieldFogEnabled: the camera shake steps and mode live behind the fog
// settings and are addressed from the same base.
typedef struct {
    /* 0x00 */ s16 fogEnabled;
    /* 0x02 */ u8 pad2[0x1E];
    /* 0x20 */ s16 shakeStepX;
    /* 0x22 */ s16 shakeStepZ;
    /* 0x24 */ s16 shakeStepY;
    /* 0x26 */ u8 pad26[0x1E];
    /* 0x44 */ u8 shakeMode;
} FieldFogShake;

// g_Scene with the globals that follow it, which this function addresses from the
// same base.
typedef struct {
    /* 0x000 */ FieldScene scene;
    /* 0x134 */ s32 worldScale;
    /* 0x138 */ u8 pad138[0x48];
    /* 0x180 */ FieldActor* actors;
} FieldSceneGlobals;

#define FIELD_GLOBALS ((FieldSceneGlobals*)&g_Scene)
#define FIELD_ACTOR(i) ((FieldActor*)((i) * sizeof(FieldActor) + (mem_addr)FIELD_ACTORS))
#define FIELD_ACTOR_RELOAD(i) ((FieldActor*)((i) * sizeof(FieldActor) + (mem_addr)g_FieldActors))
#define FIELD_FOG_SHAKE ((FieldFogShake*)&g_FieldFogEnabled)

extern u_char g_FieldFogNearR, g_FieldFogNearG, g_FieldFogNearB;
extern u_char g_FieldFogFarR, g_FieldFogFarG, g_FieldFogFarB;
extern s16 g_FieldFogNearDistance;
extern s16 g_FieldFogFarDistance;
extern s32 g_BattleEmittedPacketCount;
extern s32 g_BattleFramePolyCount;
extern s32 g_ModelRenderTestFlags;
extern s16 g_FieldScreenShakeStep;
extern s16 D_800B21B0;
extern s16 D_800B21B2;
extern s32 g_FieldScreenShakeOffsetX;
extern s32 g_FieldScreenShakeOffsetY;
extern s32 g_FieldScreenShakeOffsetZ;
extern s32 g_FieldActiveActorCount;
extern MATRIX D_800AFC30;
extern s16 D_800AFB04;
extern s16 D_800AFB06;
extern s16 D_800AFB08;
extern s32 g_FieldModelScriptActorIndex;
extern s32 g_FieldModelScriptWordIndex;
extern void LibGearGetJointMatrix(MATRIX* pMatrix, MATRIX* pOut, int index, int jointIndex);
extern void ModelUpdatePartPose(void* pPose);
extern s32 FieldActorModelIsOnScreen(FieldActorModelData* pModel);
extern void ModelRenderPacket(void* pPart, void* pPacket, u_long* pOT, int flags);
extern void func_80030B14(MATRIX* pMatrix);
extern void func_80030C40(s32 x, s32 y, s32 z);
extern void func_80281B00(const char* pName);

// .rodata: the HDD frame profiler tag of FieldRenderModels.
const char D_8006FB10[0xC] = "MODEL     ";

#define FIELD_ACTORS (FIELD_GLOBALS->actors)

// Composes every actor's model matrix (and its sprite's parent matrix), then
// submits the models that are on screen.
void FieldRenderModels(void) {
    SVECTOR rotation;
    VECTOR scale;
    VECTOR halfScale;
    MATRIX viewMatrix;
    MATRIX modelMatrix;
    MATRIX localMatrix;
    s32 forceDraw;
    FieldActor* pActor;
    FieldActor* pRoot;
    FieldActor* pAttach;
    FieldActor* pCur;
    FieldActorModelData* pModel;
    u16 animation;
    int i;
    MATRIX* pWorldToScreen;
    s32 unused[2];
    FieldFogShake* pFog;
    u8* pShakeMode;
    FieldActor** ppActors;
    FieldActor** ppJointActors;
    MATRIX* pView;
    s32* pWorldScale;

    pFog = FIELD_FOG_SHAKE;

    g_BattleEmittedPacketCount = 0;
    g_BattleFramePolyCount = 0;
    if (pFog->fogEnabled != 0) {
        SetNearColor(g_FieldFogNearR, g_FieldFogNearG, g_FieldFogNearB);
        SetFarColor(g_FieldFogFarR, g_FieldFogFarG, g_FieldFogFarB);
        SetFogNearFar(g_FieldFogNearDistance, g_FieldFogFarDistance, g_Scene.sceneScrZ);
    }

    halfScale.vx = 0x800;
    halfScale.vy = 0x800;
    halfScale.vz = 0x800;
    pWorldScale = &FIELD_GLOBALS->worldScale;
    scale.vx = *pWorldScale;
    scale.vy = *pWorldScale;
    scale.vz = *pWorldScale;
    ScaleMatrix(&g_Scene.worldScaleMatrix, &scale);
    pWorldToScreen = &g_Scene.worldToScreenMatrix;
    CompMatrix(pWorldToScreen, &D_800AFC30, &viewMatrix);

    g_ModelRenderTestFlags = 0;
    g_FieldScreenShakeOffsetX += g_FieldScreenShakeStep;
    g_FieldScreenShakeOffsetY += D_800B21B2;
    g_FieldScreenShakeOffsetZ += D_800B21B0;

    i = 0;
    if (g_FieldNumActors > 0) {
        pShakeMode = (u8*)&g_FieldFogEnabled + 0x44;
        do {
        FIELD_ACTOR(i)->childMatrix = FIELD_ACTOR(i)->transformMatrix;
        forceDraw = 0;
        if (FIELD_ACTOR(i)->status & 0x40) {
            goto next;
        }
        pActor = FIELD_ACTOR(i);

        if (i < g_FieldActiveActorCount) {
            switch (pActor->pActorData->flags12C_0) {
            case 1:
                rotation.vx = pActor->pActorData->hideModeParam;
                rotation.vy = 0;
                rotation.vz = 0;
                goto rotate;
            case 2:
                rotation.vx = 0;
                rotation.vy = pActor->pActorData->hideModeParam;
                rotation.vz = 0;
                goto rotate;
            case 3:
                rotation.vx = 0;
                rotation.vy = 0;
                rotation.vz = pActor->pActorData->hideModeParam;
            rotate:
                RotMatrix(&rotation, &localMatrix);
                ppActors = &FIELD_GLOBALS->actors;
                MulMatrix2(&(*ppActors)[i].transformMatrix, &localMatrix);
                pRoot = FIELD_ACTOR_RELOAD(i);
                localMatrix.t[0] = pRoot->transformMatrix.t[0];
                localMatrix.t[1] = pRoot->transformMatrix.t[1];
                localMatrix.t[2] = pRoot->transformMatrix.t[2];
                CompMatrix((MATRIX*)((u8*)ppActors - 0xAC), &localMatrix, &modelMatrix);
                break;
            default:
                animation = pActor->pActorData->modelAnimation;
                if (animation != 0xFFFF) {
                    ppJointActors = &FIELD_GLOBALS->actors;
                    LibGearGetJointMatrix(&(*ppJointActors)[i].childMatrix, &(*ppJointActors)[i].childMatrix,
                                          animation >> 12, animation & 0xFFF);
                    CompMatrix((MATRIX*)((u8*)ppJointActors - 0xAC), &(*ppJointActors)[i].childMatrix, &localMatrix);
                    CompMatrix(&localMatrix, &(*ppJointActors)[i].transformMatrix, &modelMatrix);
                    CompMatrix(&(*ppJointActors)[i].childMatrix, &(*ppJointActors)[i].transformMatrix,
                               &(*ppJointActors)[i].childMatrix);
                } else if (pActor->pActorData->parentActorId != 0xFF) {
                    CompMatrix(pWorldToScreen,
                               &FIELD_ACTORS[FIELD_ACTOR_RELOAD(i)->pActorData->parentActorId].childMatrix,
                               &localMatrix);
                    CompMatrix(&localMatrix, &FIELD_ACTORS[i].transformMatrix, &modelMatrix);
                    pCur = FIELD_ACTOR(i);
                    CompMatrix(&FIELD_ACTORS[pCur->pActorData->parentActorId].childMatrix,
                               &pCur->transformMatrix, &pCur->childMatrix);
                } else {
                    goto rootModel;
                }
                break;
            }
        } else {
            if (!(*pShakeMode & 0x7F)) {
                pActor->transformMatrix.t[0] += *(s16*)(pShakeMode - 0x24);
                pActor->transformMatrix.t[1] += *(s16*)(pShakeMode - 0x20);
                pActor->transformMatrix.t[2] += *(s16*)(pShakeMode - 0x22);
            }
        rootModel:
            if ((*pShakeMode & 0x7F) == 1) {
                pActor->transformMatrix.t[0] += *(s16*)(pShakeMode - 0x24);
                pActor->transformMatrix.t[1] += *(s16*)(pShakeMode - 0x20);
                pActor->transformMatrix.t[2] += *(s16*)(pShakeMode - 0x22);
            }
            if (*pShakeMode & 0x80) {
                forceDraw = 1;
            }
            pView = &viewMatrix;
            gte_SetRotMatrixRows_gpr(pView);
            gte_ldclmv(&pActor->transformMatrix.m[0][0]);
            gte_mvmva(1, 0, 3, 3, 0);
            gte_stclmv(&modelMatrix.m[0][0]);
            gte_ldclmv(&pActor->transformMatrix.m[0][1]);
            gte_mvmva(1, 0, 3, 3, 0);
            gte_stclmv(&modelMatrix.m[0][1]);
            gte_ldclmv(&pActor->transformMatrix.m[0][2]);
            gte_mvmva(1, 0, 3, 3, 0);
            gte_stclmv(&modelMatrix.m[0][2]);
            gte_SetTransMatrix_gpr(pView);
            gte_ldlv0(&pActor->transformMatrix.t[0]);
            gte_mvmva(1, 0, 0, 0, 0);
            gte_stlvnl(&modelMatrix.t[0]);

            pAttach = FIELD_ACTOR_RELOAD(i);
            if (pAttach->status & 3) {
                if ((pAttach->status & 3) == 1) {
                    MulMatrix0(&g_Scene.worldScaleMatrix, &pAttach->transformMatrix, &modelMatrix);
                } else {
                    FieldMatrixCopyTransform(&modelMatrix, &pAttach->transformMatrix);
                    ScaleMatrix(&modelMatrix, &scale);
                }
                MulMatrix2(&g_Scene.camRotationMatrix, &modelMatrix);
            }
        }
        pModel = pActor->pModelData;
        if (pModel->renderMode == 1) {
            localMatrix = modelMatrix;
            ScaleMatrix(&localMatrix, &halfScale);
            func_80030B14(&localMatrix);
            func_80030C40(D_800AFB04, D_800AFB06, D_800AFB08);
        }
        g_ModelRenderTestFlags = 0;
        if (!(FIELD_ACTORS[i].status & 0x20)) {
            if ((pActor->status & 0x2000) && pModel->pScripts != NULL) {
                g_FieldModelScriptActorIndex = i;
                g_FieldModelScriptWordIndex = 0;
                ModelUpdatePartPose(pModel->pScripts);
            }
            gte_SetRotMatrix_gpr(&modelMatrix);
            if (!FieldActorModelIsOnScreen(pModel) || forceDraw == 1) {
                gte_SetRotMatrix_gpr(&modelMatrix);
                if (!((u16)pActor->status & 0x8000)) {
                    ModelRenderPacket(pModel->pBounds, pModel->pPrimitiveBuffers[g_FieldCurRenderContextIndex],
                                      g_FieldCurRenderContext->ot1, pModel->renderMode);
                } else {
                    ModelRenderPacket(pModel->pBounds, pModel->pPrimitiveBuffers[g_FieldCurRenderContextIndex],
                                      g_FieldCurRenderContext->ot2, pModel->renderMode);
                }
            }
        }
        next:
        i++;
        } while (i < g_FieldNumActors);
    }
    if (g_FieldSystemMode == SYSTEM_MODE_PC_HDD) {
        func_80281B00(D_8006FB10);
    }
}
#endif

extern s32 g_FieldDisableGearRender;
extern s32 g_FieldActorModelSlotCount;
extern u8 g_FieldBackgroundR;
extern u8 g_FieldBackgroundG;
extern u8 g_FieldBackgroundB;
// .rodata: this function's stub owns g_StrFieldGearFrameTag, the unit's HDD frame profiler tag.
const char g_StrFieldGearFrameTag[0xC] = "GEAR      ";

// The second argument is the s32* base of the global 0x48 bytes below
// g_FieldActorModelSlotCount, which has no symbol of its own yet.
void FieldRenderGearFrame(void) {
    s32* pGear;

    if (g_FieldDisableGearRender == 0) {
        pGear = &g_FieldActorModelSlotCount;
        if (*pGear != 0) {
            FieldUpdateMotionSlots();
            SetBackColor(g_FieldBackgroundR, g_FieldBackgroundG, g_FieldBackgroundB);
            LibGearRenderFrame(&g_Scene.worldToScreenMatrix, (u8*)(pGear - 18),
                &g_FieldCurRenderContext->ot1, g_FieldCurRenderContextIndex, 1);
        }
        if (g_FieldSystemMode == SYSTEM_MODE_PC_HDD) {
            func_80281B00(g_StrFieldGearFrameTag);
        }
    }
}

extern u_char g_FieldDisableActorRender;
extern s32 g_FieldActiveActorCount;
// .rodata: this stub owns g_StrFieldCharFrameTag, the HDD frame profiler tag (see FieldRenderGearFrame).
const char g_StrFieldCharFrameTag[0xC] = "CHAR      ";

// The per-actor animation tick is wrapped in a `do { } while (0);` on purpose: it
// makes cc1 schedule the call as its own block, which is what keeps pActor in $a1
// and pActor->pActorData in $a2 as the original does. Written as a plain statement
// the body ties at 99.60% on the same 400 bytes (GIV_TIE, $a1/$a2 swapped).
void FieldRenderActors(void) {
    FieldActor* pActor;
    int i;

    if (g_FieldDisableActorRender == 1) {
        return;
    }

    GfxSetRenderContext(g_FieldCurRenderContextIndex);
    GfxSetCurrentOT(g_FieldCurRenderContext->ot1);
    GfxSetBaseMatrix(&g_Scene.worldToScreenMatrix);
    SpriteAnimFrameListFlush();
    WorkListUpdate();
    TimerWorkListUpdate();
    func_80075B44(g_FieldCurRenderContext->ot1, g_FieldCurRenderContextIndex);

    for (i = 0; i < g_FieldActiveActorCount; i++) {
        pActor = (FieldActor*)(i * sizeof(FieldActor) + (mem_addr)g_FieldActors);
        // The original reads status as a 32-bit word
        if ((*(u_int*)&pActor->status & 0x60) == 0x40) {
            if ((pActor->pActorData->flags & 0x600) == 0x200) {
                continue;
            }
            if (pActor->pActorData->flags & 0x1000) {
                continue;
            }
            if (pActor->pActorData->scriptFlags.fields.scriptFlags_0x0) {
                continue;
            }
        } else if (!(pActor->pActorData->flags & 0x1000000)) {
            continue;
        }
        do {
            AnimScriptTick((SpriteData*)pActor->pSpriteData);
        } while (0);
    }

    func_800764B4(g_FieldCurRenderContext->ot1, g_FieldCurRenderContextIndex);

    if (g_FieldSystemMode == SYSTEM_MODE_PC_HDD) {
        func_80281B00(g_StrFieldCharFrameTag);
    }
}


void FieldAddPrimitives(u_long* ot, u_long* pPrimList, int size) {
    AddPrims(ot, pPrimList + size, pPrimList);
}

extern VECTOR g_CameraEye;
extern VECTOR g_CameraAt;
extern s16 g_FieldScreenEffectEnabled;
extern s32 g_FieldScreenEffectSuppressed;
extern s32 g_FieldScreenEffectData;
extern s16 g_FieldScriptRenderContextIndex;

void FieldRenderScreenEffect(void) {
    SVec4 eye;
    SVec4 at;

    if (g_FieldScreenEffectEnabled == 0) {
        return;
    }
    if (g_FieldScreenEffectSuppressed != 0) {
        return;
    }

    eye.x = CONV_TO_GTE(g_CameraEye.vx);
    eye.y = CONV_TO_GTE(g_CameraEye.vy);
    eye.z = CONV_TO_GTE(g_CameraEye.vz);
    at.x = CONV_TO_GTE(g_CameraAt.vx);
    at.y = CONV_TO_GTE(g_CameraAt.vy);
    at.z = CONV_TO_GTE(g_CameraAt.vz);

    GfxProjectQuadBanks(g_FieldScreenEffectData, &eye, &at, (MATRIX*)((u_char*)&g_CameraEye + 0x1E4),
        (int*)(g_FieldScriptRenderContextIndex * 4 + (int)g_FieldCurRenderContext + 0x40CC),
        g_FieldCurRenderContextIndex);
}

// .rodata: the HDD frame profiler tags of func_8007554C.
const char D_8006FB34[0xC] = "SEFFECT   ";
const char D_8006FB40[0xC] = "MESSAGE   ";
const char D_8006FB4C[0xC] = "FntPrint  ";
const char D_8006FB58[0xC] = "ShapeTrans";
const char D_8006FB64[0xC] = "LineScroll";

extern s32 D_800ADB9C;
extern s32 D_800ADBA0;
extern s32 g_FieldScreenRestorePending;
extern s32 g_FieldFadeMode;
extern s32 g_FieldFrameDelay;
extern u_char g_FieldClearColorR;
extern u_char g_FieldClearColorG;
extern u_char g_FieldClearColorB;
extern RECT D_800AFC58;
extern u_long* D_800AF87C;
extern void FieldUpdateProximitySoundSlots(void);
extern void FieldFadeUpdateAndDraw(u_long* ot, s32 contextIndex);
extern void func_80074108(void);
extern void FieldRenderModels(void);
extern void FieldParticlesTickAndRender(void);
extern void func_80281450(void);
extern void FieldDistortionDraw(void);
extern void FieldUpdateSpriteSheetPrims(void);
extern void FieldDrawScreenStripSprites(void);
extern void func_80281400(void);
extern void GfxFlushImageList(void);
extern void FieldUpdateLineScrolls(void);

// Draws one field frame. The model, actor, particle and distortion passes run on
// the scratchpad stack.
void func_8007554C(void) {
    RECT rect;
    s32 vsync;
    s32 now;
    s32 wait;

    D_800ADB9C = Vsync(1);
    vsync = Vsync(-1);
    func_800739C0();
    FieldUpdateProximitySoundSlots();
    if (g_FieldSystemMode == SYSTEM_MODE_PC_HDD) {
        func_80281B00(D_8006FB34);
    }
    FieldFadeUpdateAndDraw(g_FieldCurRenderContext->ot3, g_FieldCurRenderContextIndex);
    if (g_FieldSystemMode == SYSTEM_MODE_PC_HDD) {
        func_80281B00(D_8006FB40);
    }
    func_80074108();
    SetTempStack(SCRATCH_STACK_TOP);
    FieldRenderModels();
    FieldRenderActors();
    FieldParticlesTickAndRender();
    if (g_FieldSystemMode == SYSTEM_MODE_PC_HDD) {
        func_80281450();
    }
    FieldDistortionDraw();
    ResetTempStack();
    FieldUpdateSpriteSheetPrims();
    FieldRenderScreenEffect();
    FieldRenderGearFrame();
    FieldDrawScreenStripSprites();
    if (g_FieldSystemMode == SYSTEM_MODE_PC_HDD) {
        func_80281400();
        func_80281B00(D_8006FB4C);
    }
    D_800ADBA0 = Vsync(1);
    DrawSync(0);
    FieldTextBoxUpdate();
    func_8008004C(g_FieldCurRenderContext->ot3, g_FieldCurRenderContextIndex);
    Vsync(0);
    HeapTickDelayedFree();
    if (g_FieldSkipCounter == 0) {
        ClearImage(&g_FieldCurRenderContext->drawEnvs[1].clip, g_FieldClearColorR, g_FieldClearColorG,
                   g_FieldClearColorB);
    } else if (g_FieldFadeMode == 3) {
        rect.x = 0x2C0;
        rect.y = 0x100;
        rect.w = 0x140;
        rect.h = 0xE0;
        MoveImage(&rect, 0, g_FieldCurRenderContextIndex << 8);
    } else {
        ClearImage(&g_FieldCurRenderContext->drawEnvs[1].clip, 0, 0, 0);
    }
    PutDispEnv(&g_FieldCurRenderContext->dispEnv);
    PutDrawEnv(g_FieldCurRenderContext->drawEnvs);
    if (g_FieldSystemMode == SYSTEM_MODE_PC_HDD) {
        D_800ADB9C = Vsync(1);
    }
    GfxFlushImageList();
    if (g_FieldSystemMode == SYSTEM_MODE_PC_HDD) {
        func_80281B00(D_8006FB58);
    }
    FieldUpdateLineScrolls();
    if (g_FieldScreenRestorePending != 0) {
        LoadImage(&D_800AFC58, D_800AF87C);
        g_FieldScreenRestorePending = 0;
    }
    if (g_FieldSystemMode == SYSTEM_MODE_PC_HDD) {
        func_80281B00(D_8006FB64);
    }
    if (g_FieldSkipCounter == 0) {
        if (g_FieldRenderContextUseOT2 != 0) {
            FieldAddPrimitives(&g_FieldCurRenderContext->ot1[g_FieldScriptRenderContextIndex],
                               g_FieldCurRenderContext->ot2, g_FieldScriptRenderContextIndex);
        }
        FieldAddPrimitives(&g_FieldCurRenderContext->ot3[7], g_FieldCurRenderContext->ot1,
                           g_FieldScriptRenderContextIndex);
    }
    DrawOTag(&g_FieldCurRenderContext->ot3[7]);
    do {
        now = Vsync(-1);
        wait = g_FieldFrameDelay + 2;
    } while (now < vsync + wait);
}

extern s32 g_FieldFrameBufferIndex;

void FieldRenderFrame(void) {
    RECT rect;

    FieldPollControllers();
    FieldScriptRunActorRoutines();
    FieldTextBoxUpdate();
    func_8008004C(g_FieldCurRenderContext->ot3, g_FieldCurRenderContextIndex);
    DrawSync(0);
    Vsync(0);

    rect.x = SCREEN_WIDTH;
    rect.w = SCREEN_WIDTH;
    rect.h = SCREEN_HEIGHT;
    rect.y = ((g_FieldFrameBufferIndex + 1) & 1) << 8;
    MoveImage(&rect, 0, g_FieldCurRenderContextIndex << 8);

    PutDispEnv(&g_FieldCurRenderContext->dispEnv);
    PutDrawEnv(g_FieldCurRenderContext);
    DrawOTag(&g_FieldCurRenderContext->ot3[7]);
}


// This unit owns 0x8006FB04..0x8006FB80 of .rodata (0x7C bytes, per field.yaml):
// nine 0xC-byte strings plus the VECTOR below. Each string is the dlabel at the top of
// the .s of the stub that follows it, and a C const takes that stub's place in the
// layout when it is defined between the same two functions, so the stubs convert
// independently - one at a time is fine, address order is not required.
const VECTOR g_FieldFrameReferenceAxis = { 0, 0, 0x1000, 0 };

// Builds the rotation of pMat as a frame orthonormal to pVec: the normal of the
// cross product of the reference axis with pVec, pVec itself, then their cross
// product.
void FieldMatrixBuildRotationFromVector(MATRIX* pMat, VECTOR* pVec) {
    VECTOR axis;
    VECTOR normal;
    VECTOR cross;

    axis = g_FieldFrameReferenceAxis;
    OuterProduct12(&axis, pVec, &cross);
    VectorNormal(&cross, &normal);
    OuterProduct12(&normal, pVec, &cross);
    VectorNormal(&cross, &axis);

    pMat->m[0][0] = normal.vx;
    pMat->m[0][1] = normal.vy;
    pMat->m[0][2] = normal.vz;
    pMat->m[1][0] = pVec->vx;
    pMat->m[1][1] = pVec->vy;
    pMat->m[1][2] = pVec->vz;
    pMat->m[2][0] = axis.vx;
    pMat->m[2][1] = axis.vy;
    pMat->m[2][2] = axis.vz;
}

void FieldSetSpriteColorRGB(SpriteData* pSpriteData, u_char* pColor) {
    if (g_FieldFogEnabled == 0) {
        SpriteSetColor(pSpriteData, pColor[0], pColor[1], pColor[2]);
    }
}

// The gear model record g_FieldActorModelPointers holds and the placement record
// at +0x4, as far as func_80075B44 writes them.
typedef struct {
    /* 0x00 */ u8 unk0[0x56];
    /* 0x56 */ u16 rotationY;
    /* 0x58 */ u8 unk58[4];
    /* 0x5C */ s32 x;
    /* 0x60 */ u8 unk60[4];
    /* 0x64 */ s32 z;
} FieldGearPlacement;

typedef struct {
    /* 0x00 */ u32 unk0;
    /* 0x04 */ FieldGearPlacement* pPlacement;
    /* 0x08 */ u8 unk8[0x14];
    /* 0x1C */ s16 scale;
    /* 0x1E */ u8 unk1E[0x16];
    /* 0x34 */ u8 visible;
    /* 0x35 */ u8 unk35[0x15];
    /* 0x4A */ u16 flags;
    /* 0x4C */ u8 unk4C[0x14];
    /* 0x60 */ s16 y;
} FieldGearModel;

extern FieldGearModel* g_FieldActorModelPointers[];
extern s32 D_800B220C[];
extern int FieldGetCameraDirection(void);
extern void SpriteSetColor(SpriteData* pSpriteData, u8 red, u8 green, u8 blue);
extern void SpriteDrawFrame(SpriteData* pSpriteData, void* pOt);
extern void SpriteDrawFrameKeepTop(SpriteData* pSpriteData, void* pOt, s32 top);
extern void SpriteDrawFrameKeepBottom(SpriteData* pSpriteData, void* pOt, s32 bottom);
extern CVECTOR g_NearColor;
extern u8 g_FieldFogDisabled;
extern s32 g_FieldSceneReloadFlags;
extern s32 g_FieldP2RenderToggle;
extern s32 g_GfxOTDepthShift;

// Draws every field actor's sprite, or places its gear model.
void func_80075B44(u_long* pOt, s32 renderContextIndex) {
    SVECTOR offset;
    SVECTOR origin;
    VECTOR scale;
    MATRIX screenMatrix;
    MATRIX unusedMatrix; // never touched; retail's frame has its 0x20 bytes here
    MATRIX cameraMatrix;
    CVECTOR color;
    s32 sxy;
    s32 p;
    s32 flag;
    s32 otz;
    s32 dip;
    s32 cameraDirection;
    s32 dir;
    s32 secondOtz;
    s32 scaleX;
    s32 scaleY;
    s32 scaleZ;
    FieldActor* pActor;
    ActorData* pData;
    SpriteData* pSprite;
    u16 status;
    u32 flags134;
    u32 flags;
    u32 material;
    s32 x;
    s32 y;
    int gearIndex;
    int i;

    dip = (s16)g_Scene.sceneDIP;
    cameraDirection = (u16)FieldGetCameraDirection();
    FieldMatrixCopyTransform(&cameraMatrix, &g_Scene.camRotationMatrix);
    origin.vx = 0;
    origin.vz = 0;
    origin.vy = -((dip / 3) * 2);

    gearIndex = 0;
    for (i = 0; i < g_FieldActiveActorCount; i++) {
        pActor = (FieldActor*)(i * sizeof(FieldActor) + (mem_addr)g_FieldActors);
        status = pActor->status;
        if (!(status & 0x40)) {
            continue;
        }
        pData = pActor->pActorData;
        pSprite = pActor->pSpriteData;
        flags = pData->flags;
        pActor->childMatrix = pActor->transformMatrix;
        if (!(flags & 0x2000)) {
            gte_SetRotMatrixRows_gpr(&g_Scene.worldToScreenMatrix);
            gte_ldclmv(&g_FieldActors[i].transformMatrix.m[0][0]);
            gte_mvmva(1, 0, 3, 3, 0);
            gte_stclmv(&screenMatrix.m[0][0]);
            gte_ldclmv(&g_FieldActors[i].transformMatrix.m[0][1]);
            gte_mvmva(1, 0, 3, 3, 0);
            gte_stclmv(&screenMatrix.m[0][1]);
            gte_ldclmv(&g_FieldActors[i].transformMatrix.m[0][2]);
            gte_mvmva(1, 0, 3, 3, 0);
            gte_stclmv(&screenMatrix.m[0][2]);
            gte_SetTransMatrix_gpr(&g_Scene.worldToScreenMatrix);
            gte_ldlv0(&g_FieldActors[i].transformMatrix.t[0]);
            gte_mvmva(1, 0, 0, 0, 0);
            gte_stlvnl(&screenMatrix.t[0]);
            gte_SetRotMatrixRows_gpr(&screenMatrix);
            gte_SetTransMatrix_gpr(&screenMatrix);
            gte_ldv0(&origin);
            gte_rtps();
            gte_stsxy(&sxy);
            gte_stdp(&p);
            gte_stflg(&flag);
            gte_stszotz(&otz);
            y = sxy >> 16;
            x = (s16)sxy;
            if ((u32)(y + 9) < 0x143 && (u32)(x + 0x27) < 0x18F) {
                pData->flags &= ~0x200;
            } else {
                pData->flags |= 0x200;
            }
            if (g_FieldP2RenderToggle != 0) {
                continue;
            }
            if (status & 0x20) {
                continue;
            }
            if (flag < 0) {
                continue;
            }
            scaleX = ((s16)pData->scaleX * 3) >> 2;
            scale.vx = scaleX;
            scaleY = ((s16)pData->scaleY * 3) >> 2;
            scale.vy = scaleY;
            scaleZ = ((s16)pData->scaleZ * 3) >> 2;
            scale.vz = scaleZ;
            if (pData->characterId == 7 && g_FieldSceneReloadFlags != 0) {
                scale.vx = (scaleX * 5) >> 2;
                scale.vy = (scaleY * 5) >> 2;
                scale.vz = (scaleZ * 5) >> 2;
            }
            pSprite->pBase->transformMatrix = cameraMatrix;
            ScaleMatrix(&pSprite->pBase->transformMatrix, &scale);
            material = g_FieldActors[i].pActorData->curWalkmeshTriMaterial;
            if (material & 0x200000) {
                dir = (cameraDirection - (((material >> 11) - 2) & 7)) & 7;
                if (dir != 0) {
                    if (dir < 4U) {
                        offset.vx = 0;
                        offset.vy = -0x80;
                        offset.vz = 0;
                        otz = RotTransPers(&offset, (long*)&sxy, (long*)&p, (long*)&flag);
                    } else if (dir < 8U) {
                        if (dir >= 5U) {
                            offset.vx = 0;
                            offset.vy = 0x80;
                            offset.vz = 0;
                            otz = RotTransPers(&offset, (long*)&sxy, (long*)&p, (long*)&flag);
                        }
                    }
                }
            }
            if (g_FieldFogDisabled == 0 && g_FieldFogEnabled != 0) {
                gte_ldrgb(&g_NearColor);
                gte_dpcs();
                gte_strgb(&color);
                SpriteSetColor(g_FieldActors[i].pSpriteData, color.r, color.g, color.b);
            }
            otz >>= g_GfxOTDepthShift;
            if (otz >= 2) {
                otz -= 2;
            }
            if ((u16)(pData->curAnimationId + 0x22) < 2) {
                if (pData->flags & 0x2000000) {
                    continue;
                }
                SpriteSetColor(pSprite, pData->red, pData->green, pData->blue);
                ((u8*)pSprite)[0x3D] = 0xEF;
                SpriteDrawFrame(pSprite, &pOt[otz] - 16);
                offset.vx = 0;
                offset.vy = 0x12C;
                offset.vz = 0;
                secondOtz = RotTransPers(&offset, (long*)&sxy, (long*)&p, (long*)&flag) >> g_GfxOTDepthShift;
                SpriteSetColor(pSprite, pData->red2, pData->green2, pData->blue2);
                ((u8*)pSprite)[0x3D] = 0xF7;
                SpriteDrawFrame(pSprite, &pOt[secondOtz]);
                continue;
            }
            ((u8*)pSprite)[0x3D] = 0;
            if (pData->flags & 0x2000000) {
                continue;
            }
            flags134 = pData->flags134;
            if (!(flags134 & 0x60)) {
                FieldSetSpriteColorRGB(pSprite, &pData->red);
                SpriteDrawFrame(pSprite, &pOt[otz]);
                continue;
            }
            if ((flags134 >> 5) & 1) {
                FieldSetSpriteColorRGB(pSprite, &pData->red);
                offset.vx = 0;
                offset.vy = (pData->spriteClipY - dip / 3) * 2;
                offset.vz = 0;
                secondOtz = RotTransPers(&offset, (long*)&sxy, (long*)&p, (long*)&flag) >> g_GfxOTDepthShift;
                if (secondOtz >= 2) {
                    secondOtz -= 2;
                }
                SpriteDrawFrameKeepTop(pSprite, &pOt[secondOtz], pData->spriteClipY);
            }
            if (((u32)pData->flags134 >> 5) & 2) {
                FieldSetSpriteColorRGB(pSprite, &pData->red2);
                SpriteDrawFrameKeepBottom(pSprite, &pOt[otz], pData->spriteClipY);
            }
        } else {
            if (g_FieldDisableGearRender != 0) {
                continue;
            }
            if (!(pData->scriptFlags.flags & 0x10000) && !(pData->curWalkmeshTriMaterial & 0x200002) &&
                !(pData->flags & 0x800)) {
                g_FieldActorModelPointers[gearIndex]->flags &= ~1;
            } else {
                g_FieldActorModelPointers[gearIndex]->flags |= 1;
            }
            if (!(status & 0x20)) {
                g_FieldActorModelPointers[gearIndex]->visible = 1;
            } else {
                g_FieldActorModelPointers[gearIndex]->visible = 0;
            }
            if (!(pData->flags & 0x20000)) {
                g_FieldActorModelPointers[gearIndex]->pPlacement->rotationY = pData->rotation.vz + 0xC00;
            } else {
                pData->rotation.vy = pData->rotation.vz = g_FieldActorModelPointers[gearIndex]->pPlacement->rotationY - 0xC00;
            }
            g_FieldActorModelPointers[gearIndex]->scale = ((s16)pData->scaleX * D_800B220C[gearIndex]) >> 12;
            g_FieldActorModelPointers[gearIndex]->y = pData->position.vy >> 16;
            g_FieldActorModelPointers[gearIndex]->pPlacement->x = pData->position.vx >> 16;
            g_FieldActorModelPointers[gearIndex]->pPlacement->z = pData->position.vz >> 16;
            pData->flags &= ~0x200;
            gearIndex++;
        }
    }
}

// 99.52%: retail exact 1472 bytes / 362 insns, whole stream instruction-identical,
// 64 differing lines and every one of them a callee-saved register NAME. The only
// wrong hand-out is &screenMatrix: retail has screenMatrix=$s3, crossResult=$s4,
// i=$s5, acc=$s6, mask=$s7 where this body gets crossResult=$s3, i=$s4, acc=$s5,
// mask=$s6, screenMatrix=$s7 - everything but screenMatrix in retail order, so one
// allocno (pseudo 143) has to overtake pseudo 116 and nothing else may move.
// MEASURED with -da -dl -dg on this body (gcc-2.7.2-psx -O2 -G0): "16 regs to
// allocate: 80 99 269 98 76 181 172 163 116 81 271 248 143 267 73 72", dispositions
// 116 in 19 (s3), 81 in 20, 271 in 21, 248 in 22, 143 in 23, and -dl gives
// crossResult 9 refs across 196 insns against screenMatrix 7 refs across 195, i.e.
// floor_log2(refs)*refs*10000*4/live = 5510 against 2871. screenMatrix needs 9 refs
// (3*9*40000/195 = 5538, a 0.5% win) or a live range under 101 insns; its live
// range is the whole loop body and its 7 refs are its def plus the offset-0 uses
// only (column 0 three halfword stores, &screenMatrix at ScaleMatrix and at
// SetRotTransMatrix - columns 1/2 fold to sp+0x7A/sp+0x7C and add none), so two
// more references are two more instructions and retail has none to spare. PARK on
// the arithmetic (see the allocno-quotient levers), do not re-permute.
// Measured dead here: permuter 4 min / 1567 iterations base=175 best=175 (the
// parser DOES accept this GTE body - the previous note was wrong about that),
// cdk 87.32 and 2.6.0 91.69 (so not a preset), `otz >>= ...` as one statement,
// a do/while around the scale block, otz/scaleX/scaleY/scaleZ declared elsewhere,
// `long` scale products, `int i` first, the two MATRIX declarations swapped (99.47).
#ifndef NON_MATCHING
INCLUDE_ASM("asm/field/nonmatchings/main/misc2", func_800764B4);
#else
void func_800764B4(u_long* pOtBase, s32 renderContextIndex) {
    VECTOR opVec;
    VECTOR crossX;
    VECTOR crossResult;
    MATRIX actorMatrix;
    MATRIX screenMatrix;
    MATRIX screenMatrixCopy;
    VECTOR scale;
    long perspective;
    long flag;
    FieldActor* pActor;
    s32 scaleX;
    s32 scaleY;
    s32 scaleZ;
    s32 otz;
    int i;

    screenMatrixCopy = g_Scene.worldToScreenMatrix;

    if (g_FieldP2RenderToggle != 0) {
        return;
    }

    for (i = 0; i < g_FieldActiveActorCount; i++) {
        pActor = (FieldActor*)((mem_addr)g_FieldActors + i * sizeof(FieldActor));
        if ((*(u_int*)&pActor->status & 0x60) != 0x40) {
            continue;
        }
        if (pActor->pActorData->flags & 0x102200) {
            continue;
        }
        if (pActor->pActorData->flags & 0x800) {
            continue;
        }
        if (pActor->pActorData->scriptFlags.flags & 0x10000) {
            continue;
        }
        if (pActor->pActorData->curWalkmeshTriMaterial & 0x200002) {
            continue;
        }

        opVec.vx = 0;
        opVec.vy = 0;
        opVec.vz = 0x1000;
        gte_ldopv1_gpr(&opVec);
        gte_ldopv2(&pActor->pActorData->curTriNormal);
        gte_nop();
        gte_nop();
        gte_op12_b();
        gte_stlvnl(&crossResult);
        VectorNormal(&crossResult, &crossX);

        gte_ldopv1_gpr(&crossX);
        gte_ldopv2(&pActor->pActorData->curTriNormal);
        gte_nop();
        gte_nop();
        gte_op12_b();
        gte_stlvnl(&crossResult);
        VectorNormal(&crossResult, &opVec);

        actorMatrix.m[0][0] = crossX.vx;
        actorMatrix.m[0][1] = crossX.vy;
        actorMatrix.m[0][2] = crossX.vz;
        actorMatrix.m[1][0] = pActor->pActorData->curTriNormal.vx;
        actorMatrix.m[1][1] = pActor->pActorData->curTriNormal.vy;
        actorMatrix.m[1][2] = pActor->pActorData->curTriNormal.vz;
        actorMatrix.m[2][0] = opVec.vx;
        actorMatrix.m[2][1] = opVec.vy;
        actorMatrix.m[2][2] = opVec.vz;
        actorMatrix.t[0] = pActor->transformMatrix.t[0];
        actorMatrix.t[1] = ((SpriteData*)pActor->pSpriteData)->groundY;
        actorMatrix.t[2] = pActor->transformMatrix.t[2];

        gte_SetRotMatrixRows_gpr(&g_Scene.worldToScreenMatrix);
        gte_ldclmv(&actorMatrix.m[0][0]);
        gte_mvmva(1, 0, 3, 3, 0);
        gte_stclmv(&screenMatrix.m[0][0]);
        gte_ldclmv(&actorMatrix.m[0][1]);
        gte_mvmva(1, 0, 3, 3, 0);
        gte_stclmv(&screenMatrix.m[0][1]);
        gte_ldclmv(&actorMatrix.m[0][2]);
        gte_mvmva(1, 0, 3, 3, 0);
        gte_stclmv(&screenMatrix.m[0][2]);
        gte_SetTransMatrix_gpr(&g_Scene.worldToScreenMatrix);
        gte_ldlv0(&actorMatrix.t[0]);
        gte_mvmva(1, 0, 0, 0, 0);
        gte_stlvnl(&screenMatrix.t[0]);

        scaleX = (s16)pActor->pActorData->scaleX * 0xC00;
        scale.vx = scaleX >> 12;
        scaleY = (s16)pActor->pActorData->scaleY * 0xC00;
        scale.vy = scaleY >> 12;
        scaleZ = (s16)pActor->pActorData->scaleZ * 0xC00;
        scale.vz = scaleZ >> 12;
        if (g_FieldSceneReloadFlags != 0) {
            if (pActor->pActorData->scriptFlags.flags & 0x400) {
                scale.vx = scaleX >> 14;
                scale.vy = scaleY >> 14;
                scale.vz = scaleZ >> 14;
            }
        }

        ScaleMatrix(&screenMatrix, &scale);
        gte_SetRotTransMatrix_gpr(&screenMatrix);

        otz = RotAverage4(&((Quad*)pActor->pShadow)->vertices[0],
            &((Quad*)pActor->pShadow)->vertices[1],
            &((Quad*)pActor->pShadow)->vertices[2],
            &((Quad*)pActor->pShadow)->vertices[3],
            (long*)&((Quad*)pActor->pShadow)->polys[renderContextIndex].x0,
            (long*)&((Quad*)pActor->pShadow)->polys[renderContextIndex].x1,
            (long*)&((Quad*)pActor->pShadow)->polys[renderContextIndex].x2,
            (long*)&((Quad*)pActor->pShadow)->polys[renderContextIndex].x3, &perspective,
            &flag);
        otz >>= g_GfxOTDepthShift;

        addPrim(&pOtBase[otz], &((Quad*)pActor->pShadow)->polys[renderContextIndex]);
    }
}
#endif

u_int FieldSetActorFlag10000(SpriteData* pSpriteData) {
    ActorData* pActorData;

    pActorData = g_FieldActors[((SpriteDataI3*)pSpriteData->field_0x7C)->entityId].pActorData;
    pActorData->flags |= 0x10000;
    return pActorData->flags;
}

// Per-sprite-id placement table, stride 8; misc3's FieldLoad walks the same array
// to upload the clut of each entry (offset 0x4/0x6).
typedef struct {
    /* 0x0 */ u16 texX;
    /* 0x2 */ u16 texY;
    /* 0x4 */ u16 clut;
    /* 0x6 */ s16 clutLoaded;
} FieldSpritePlacement; // Size: 0x8

extern FieldSpritePlacement g_FieldSpritePlacements[];
extern s32 g_GamePartySkinsInitialized;
extern s32 g_FieldScriptSpritesBuilt;
extern SpriteData* SpriteAllocFromAnimFile(void* pAnimFile, s16 arg1, s16 arg2, s16 arg3, s16 arg4, s16 arg5);
extern SpriteData* SpriteAllocFromAnimFileWithClut(void* pAnimFile, s16 arg1, s16 arg2, s16 arg3, s16 arg4, s16 arg5,
                                                   s32 arg6);
extern void SpriteSetCoordShift(SpriteData* pSpriteData, s32 shift);
extern void SpriteSetCallback(SpriteData* pSpriteData, u_int (*pCallback)(SpriteData*));
extern void SpriteReallocFramesData(SpriteData* pSpriteData, s32 size);
extern void func_8001F5BC(SpriteData* pSpriteData, s32 unusedIndex, s32* pOutX, s32* pOutY, s32* pOutZ);

// PARKED at 92.05%. History, so none of it is re-derived: the per-statement
// `g_FieldActors[actorIndex]` body was 73.82% (1764 bytes / 441 insns); a source-level
// `s32 actorOffset = actorIndex * sizeof(FieldActor)` used by the whole body is 75.06%
// (1692 / 423) - that is the spelling the park uses, and it is what makes gcc spend the
// 9th callee-saved register ($s2) and $fp for the 7th parameter so the saved set and
// the 0x58 frame come out retail's exactly; the offset used only up to the last call of
// the sprite-setup region was 76.98% (1736 / 434). Dropping `volatile` from
// `g_FieldActors` (include/field/actor.h) is 72.15% / 367 insns - gcc then CSEs the base
// across statements and the reload pattern retail has disappears, so the header's
// volatile is load-bearing. Presets screened dead on this function: gcc-2.7.2-cdk 66.64,
// gcc-2.6.0 73.61, -O3 and -G4 no change.
// WHAT CLOSED THE GAP FROM 77.65 TO 92.05 (round 553): see the note under the stub.
// WHAT IS STILL LEFT (6 instructions, 24 bytes), all of it in two shapes:
//  (a) retail holds `texY` in $s0 and `texX` in $s5 where we get the mirror, and the
//      head's `addu` for the actor base reads the offset first (retail `addu v1,s2,v1`);
//      the cast-sum order is already retail's (`offset + (u32)g_FieldActors`) so this is
//      a pure hand-out tie.
//  (b) retail reads `transformMatrix.t[1]` (a WORD load at 0x24) at the head of the
//      gravity block, BEFORE the four `step` stores, and keeps it in $v1 for the `sh`
//      in the bnez delay slot; we read it after the stores and into $v0. Moving the
//      `groundY` statement above `step.y = 0` in the source is the next thing to try,
//      together with a barrier on the 0x24 read.
// DATA, checked one by one against the assembly: FieldActor+0x20..0x28 and +0x40..0x48
// are transformMatrix.t[0..2] and childMatrix.t[0..2] (MATRIX::t is at 0x14 of a MATRIX
// at 0xC / 0x2C, so NOT a `move` vector); ActorData::position (0x20, VECTOR of longs) is
// read in 16.16 through `((s16*)&position)[1]/[3]/[5]`; g_FieldScriptSpritesBuilt is its
// own global; the double `step.y = 0` store at 0x10 IS in the original (0x10, 0xC, 0x10,
// 0x14), duplicated here on purpose.
// 1. The `pActor->pSpriteData = pSpriteData` store in the modelKind != 0 path comes
//    BEFORE SpriteReallocFramesData: retail's `sw s0,4(v0)` sits in the jal delay slot.
// 2. The tail re-assigns the actor pointer per matrix component (`pActor =
//    &g_FieldActors[actorIndex]`), which is why retail reloads the volatile there, and
//    each component reads pActorData and the s16 half ONCE and stores that register into
//    both matrices - the parked body gets that with the chained assignment.
// 92.05% (1752 bytes against retail's 1776; 438 insns against 444; frame 0x58 and the saved set s0..s7+fp are retail's exactly).
// THE LEVER THAT MOVED IT 77.65 -> 92.05 IS AN EMPTY do { } while (0) BETWEEN THE STATEMENTS THAT RE-READ THE VOLATILE g_FieldActors.
// Retail leaves a nop in every one of those load-delay slots (nothing below depends on the load); our compile was
// filling each slot with the NEXT statement's lui/lw of g_FieldActors, which is legal because a volatile read may move
// across a non-volatile store. A do-while is a block boundary, so the next read cannot be hoisted, the nop comes back
// and the addressed register is the fresh one retail uses. Barriers now sit after the five head statements, between
// the three position stores of the skins block, between the four statements of the 0xFF block and between the three
// tail position stores; they are a scheduling device, NOT source - if this ever reaches 100% they have to be re-shaped
// into whatever statement the original really had there.
// ROUND 617: 92.05 -> 96.04% (1768 bytes / 442 insns against retail's 1776 / 444), 211 -> 164 differing
// lines, from three edits. (1) The 0xFF block's two actor-data statements written as FULL expressions,
// re-reading `g_FieldActors[actorIndex].pActorData` in each one instead of sharing a `pActorData`
// local, is 94.91 -> 96.04 (+5 insns): retail has TWO `lw 76(v0)` there, one per statement, which is
// the same per-statement volatile re-read idiom as the head. (2) The skins block's
// `groundY = t[1]` moved ABOVE the four `step` stores is 92.05 -> 94.88 - exactly what the previous
// note said to try next; retail reads t[1] first and keeps it in $v1 for the `sh` in the bnez delay
// slot. (3) The three tail matrix statements spelled
// `(FieldActor*)(actorIndex * (s32)sizeof(FieldActor) + (u32)g_FieldActors)` instead of
// `&g_FieldActors[actorIndex]` gives retail's offset-first `addu` and 94.88 -> 94.91. Using the
// hoisted `actorOffset` local there instead is 92.69 / 192 lines: fewer lines but the wrong registers,
// because retail RECOMPUTES the offset from $s3 in that block ($a0) rather than reusing $s2.
// Measured dead on this body: an arm-local `s16 clutY = spriteId * 0x40 + 0x100;` (and the `s32` plus
// cast form) before each SpriteAllocFromAnimFile - byte-identical, gcc folds it back to the call site,
// so retail's `sll v0,s1,0x6` in the bne delay slot plus `addiu s0,v0,256` at the top of BOTH
// modelKind arms is a scheduling difference, not a local.
// WHAT IS STILL LEFT (2 instructions, 8 bytes), all register ties, no structure left:
//  (a) the head's three read-modify-write statements compute the actor base into $a2 where retail
//      absorbs the dying base register (`addu v0,s2,v0`); offsets and data pointers already agree;
//  (b) the join block's offset is $a0 in retail and $v1 here, with the mirror in the 0xFF block, and
//      its sum is $v0 in retail and $a2 here (the same dying-base absorption as (a));
//  (c) texX/texY are swapped ($s0/$s5); (d) `field_0xC` is read `lh` where retail has `lhu`
//      (SpriteDataI3.field_0xC is `s16` in include/field/actor.h - a `u16` would be retail's width);
//  (e) retail hoists `spriteId * 0x40 + 0x100` to the TOP of both modelKind arms (`sll v0,s1,0x6` in
//      the bne delay slot plus `addiu s0,v0,256`), ours computes it at the call - scheduling, no local
//      spelling reaches it (measured).
// ROUND 627: 96.04 -> 96.24% (1768 bytes / 442 insns against retail's 1776 / 444, 150 differing lines).
// The three head read-modify-write statements (and the two spriteId/spriteSource stores) written
// INDEXED - g_FieldActors[actorIndex].pActorData->flags134 - instead of through
// (FieldActor*)(actorOffset + (u32)g_FieldActors) is 96.04 -> 96.24: it is also the realistic spelling.
// Reading SpriteDataI3.field_0xC through *(u_short*)&...->field_0xC (the unit's own idiom, misc.c) instead
// of the s16 field gives retail's `lhu` and 96.04 -> 96.17. Measured dead: swapping the texX/texY
// declaration order (162 lines, same score); `pActor = &g_FieldActors[actorIndex]` for the five arm
// pointers (92.99 / 449, gcc rematerialises the base instead of absorbing the dying one).
// WHAT IS LEFT (2 instructions, 8 bytes): retail keeps the modelKind 1/2 arms' `spriteId * 0x40 + 0x100`
// in the arms (`sll v0,s1,6` in the bne delay slot plus `addiu s0,v0,256` at the top of BOTH arms) while
// this body has gcc CSE it into the shared call tail (`sll+addiu` once), which also moves the `move a0,s4`
// out of the arms into the delay slot - one cause, both missing instructions. Measured dead: the
// expression spelled `0x100 + spriteId * 0x40` in the second arm (still merged); `u16 clutY` initialised
// at the top of the else block (440 insns, 96.36 - one MORE short); `s16 clutY` assigned in each arm
// (442, 96.17, merged). Remaining register ties with no structure behind them: texX/texY land in
// $s0/$s5 swapped, the arm pointers use $a2 where retail absorbs the dying base into $v0/$v1, and the
// 0xFF block's base is $v1 here against retail's $a0.
// ROUND 636: 96.24 -> 97.59% (1776 bytes and 444 insns, retail's EXACT size, 144 differing lines). The two missing instructions were the modelKind arms' per-arm computation of the fifth argument: an arm-local STATEMENT assignment to a function-scope s32 local - clutY = spriteId * 0x40 + 0x100; written at the top of EACH arm and passed as (s16)clutY - gives retail's 'sll v0,s1,6' in the bne delay slot plus a duplicated 'addiu s0,v0,256' in each arm; the inline '(s16)(spriteId * 0x40 + 0x100)' argument lets gcc merge the sum into the shared call tail (1768 / 442). WHAT IS LEFT, 144 lines, all register ties, no structure: clutY lands in $v0 here against retail's $s0 (the same 'addiu', so the truncation reads s0 there and v0 here); the actor base of the head RMW statements, the sprite-flag tests and the SpriteReallocFramesData store are $a2 here against retail's $v1; texY/texX are $s5/$s0 here against retail's $s0/$s5 (swapping the declaration order changes nothing - gcc allocates in use order); the tail block's offset is $v1 and the gravity statement carries an extra 'move a0,s1' where retail sums from $s1 directly, while retail has one extra 'sll a0,s3,0x1' in the 0xFF bne delay slot - the two offset each other in the total count. Measured dead this round: clutY declared first instead of last (identical); the texX/texY declaration swap (identical); 'u16 clutY' and arm-local s16/s32 forms (already dead in round 617). Below 99% so no permuter run.
// ROUND 645: 97.59 -> 97.71% (1776 bytes / 444 insns = retail's exact size, 144 -> 122 differing lines), 2 edits. (1) the four ARM sites' 'pActor = (FieldActor*)(actorOffset + (u32)g_FieldActors)' replaced by a BLOCK-SCOPED 'FieldActor* pSlot' declared inside each arm (clutIndex==0 arm, clutIndex!=0 arm, modelKind!=0 head): each is then a short-lived local_alloc pseudo that ties in place, giving retail's 'addu v1,s2,v1' + 'lhu v0,90(v1)' + 'lw a0,4(v1)', where the shared function-scope pActor got $a2 at all five sites: 144 -> 126 lines / 97.69. (2) the three TAIL matrix statements given their own function-scope local 'pTailActor' (retail's tail pointer is plainly not the arms' variable): 126 -> 122 / 97.71. Measured dead this round: the tail cast sum written base-first, '(FieldActor*)((u8*)g_FieldActors + actorIndex * sizeof(FieldActor))' - same 444 insns / 122 lines but 97.68 (objdiff prefers the offset-first form, keep it). WHAT IS LEFT is two ties: the tail's address sum ties into $a0 here against retail's $v0-with-the-base-dying-in-place (the offset chain then needs $v1 vs retail's $a0), and the two join stores 'pActor->pSpriteData = pSpriteData' use $a2 with the 'move s0,v0' hoisted into the arm's j-delay slot where retail copies to $s0 at the merge point and sums in $v1; plus texY/texX mirrored $s5/$s0 and clutY $v0 against retail's $s0.
// ROUND 660: 97.71 -> 99.39% (1776 bytes and 444 insns, retail's EXACT size, 122 -> 28 differing lines), five edits, all measured on this body. (1) THE BIG ONE: the clut arms' join DUPLICATED into both arms (pActor sum + pSpriteData store inside EACH arm) lets jump.c's cross-jump merge the two copies into retail's single shared block at +0x21C, which is what puts retail's 'move s0,v0' in the SHARED block filling the lw's load-delay slot (97.71 -> 98.91; before it the move was arm code, one copy per arm, and the shared block kept an unfilled nop, 445 insns). A function-scope temp holding the call result with 'pSpriteData = temp' at the join is close (98.91) but local_alloc homes the temp in a0 and costs a per-arm copy - the duplication is the real spelling. (2) the three TAIL matrix statements' pTailActor replaced by a BLOCK-SCOPED pair per statement - 's32 tailOffset = actorIndex * (s32)sizeof(FieldActor); FieldActor* pSlot = (FieldActor*)(tailOffset + (u32)g_FieldActors);' - giving retail's offset home a0, dest=base sums 'addu v0,a0,v0' and killing the old a0-dest/fresh-reg sums (98.91 -> 99.32); a plain typed subscript g_FieldActors[actorIndex].childMatrix... is WORSE (456 insns: the three subscripts in one statement do not share one address), and the double-negation '(u32)g_FieldActors - -(actorIndex * (s32)sizeof(FieldActor))' folds into a shared subu (+1 insn, 445). (3) block-scoped 'FieldActor* pStore' for the two clut-arm join stores (99.32 -> 99.35: the sum now dies into the base 'addu v1,s2,v1'). (4) block-scoped 'ActorData* pData' in the two height arms (99.35 -> 99.39: arm2's pActorData load/store now in v1 like retail; the function-scope pActorData home a0 was displacing it). (5) the tail stores UN-CHAINED into two statements each (byte-identical, but the chained 'a = b = c' form breaks decomp-permuter's pycparser round-trip: it regenerates '(s32)sizeof(FieldActor) + (u32)g_FieldActors' as 'sizeof((FieldActor)(...))' and the base compile fails; the '(s32)sizeof(T) + (u32)ptr' cast-of-sum inside a (T*) cast is the construct to avoid - hoisting 's32 tailOffset = actorIndex * (s32)sizeof(FieldActor);' first and adding '(u32)g_FieldActors' to the LOCAL round-trips fine and is byte-identical). The permuter then ran (base=265 best=175 over 1174 iters): its candidate - a 'long* new_var' holding &g_FieldActors[actorIndex].transformMatrix.t[1], read through the pointer - is BYTE-INFERIOR (445 insns / 1780 bytes: the offset copy moves BEFORE the base load and the load-delay nop comes back), rejected. WHAT IS LEFT (28 lines, three independent allocator ties): (a) texX/texY land in s5/s0 against retail's s0/s5 - both declaration orders and both assignment orders measured byte-identical; (b) clutY lands in v0 against retail's s0 (the arms' 'addiu v0,v0,256' + 'sll v0,v0,16' vs retail's addiu s0/sll v0,s0); (c) the skins-block groundY: gcc creates a product COPY pseudo (move a0,s1 filling the lw's load-delay, then 'addu v0,a0,v0') used by the groundY and the frameHeight arm's sums, where retail reads s1 directly with an unfilled nop ('nop / addu v0,s1,v0') - the copy also feeds arm1's sum 'addu v0,a0,v0'; a &-of-field pointer local (permuter's find), a block-scoped one, and 'FieldActor* pSlot = &g_FieldActors[actorIndex]' for the read all measure 445/1780 (the copy jumps before the load and buys the nop back), and inlining pData in arm1 is identical. Below 100 so no JTBL/RELOC; check_bin not applicable (register ties, not relocations). Next lever idea: the copy pseudo spans groundY..arm1 inside one EBB - something makes cse hand the product to a fresh pseudo there while the three position statements right before read s1 directly; the one textual difference left is that groundY reads a FieldActor field DIRECTLY (transformMatrix.t[1], no pActorData deref) - a spelling of that read which keeps the product in the MEM operand (e.g. through a typed pointer whose address is the cse'd product) is the untested direction.
// ROUND 680 (redo lane: un-parked, re-measured, re-parked): 99.39% / 1776 bytes / 444 insns = retail's exact size and count, 28 differing lines - the round-660 body is current, not stale.
// NEW EVIDENCE from cc1's own -da/-dl/-dg dumps of this body (cpp the unit, then tools/gcc-2.7.2-psx/cc1 with build.ninja's cc_flags and -O2 -G0 -da -dl -dg -dumpbase NAME): texY is pseudo 85, texX is 86, and the global-alloc hand-out is
//   ;; 17 regs to allocate: 82 83 163 179 201 79 232 73 84 284 72 74 86 85 76 75 78
//   dispositions: 83 in 16  232 in 17  84 in 18  72 in 19  74 in 20  86 in 16  85 in 21  76 in 22  75 in 23
// so texX (86) is allocated BEFORE texY (85).  They have the same ref count and 85's live range simply starts one insn earlier, which lowers its quotient floor_log2(live)*refs/live; texX therefore always takes the lower free register.  Residual (a) is NOT reachable by statement or declaration order: measured this round, swapping the two assignments (texX loaded first) is 99.39 / 1776 / 444 with 26 differing lines and the SAME hand-out - s0 is the base+0 field and s5 the base+2 field either way, so the register follows the VALUE, not the load order.  The 2 extra lines of the unswapped body are the D_800B1F7A-versus-g_FieldSpritePlacements+2 relocation naming, which links to identical bytes (misc3's round-634 note: retail names the +2 address as its own symbol, so the typed struct can never score it).
// PRESET RE-SCREENED AND REJECTED, both candidates, whole unit: try_flags.sh field/main/misc2 --all --gcc gcc-2.6.0-psx gives func_80076AC0 83.34 and breaks already-matched FieldActorApplyRotationAndScale (99.12), FieldMathIntersectLines (98.11), FieldUpdateSceneDollyAngle (92.95), FieldCameraUpdateFromTarget (99.81); --gcc gcc-2.7.2-cdk-psx gives 86.07 and breaks FieldCameraUpdate (62.90) and FieldSnapPartyToPlayer (83.82).  XenoFieldNoGp is correct; the residual is allocator, not preset.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/field/nonmatchings/main/misc2", func_80076AC0);
#else
void func_80076AC0(s32 actorIndex, s32 spriteId, void* pAnimFile, s32 modelKind, s32 clutIndex, s32 spriteVariant,
                   s32 skipAnimTick) {
    s32 clutY;
    FieldActor* pActor;
    FieldActor* pTailActor;
    ActorData* pActorData;
    SpriteData* pSpriteData;
    s32 actorOffset;
    u16 texY;
    u16 texX;
    s32 frameWidth;
    s32 frameHeight;
    s32 frameDepth;

    HeapChangeCurrentUser(HEAP_USER_YOSI, NULL);

    actorOffset = actorIndex * (s32)sizeof(FieldActor);

    g_FieldActors[actorIndex].pActorData->spriteId = spriteId;
    do { } while (0);

    g_FieldActors[actorIndex].pActorData->spriteSource = spriteVariant;
    do { } while (0);

    pActorData = g_FieldActors[actorIndex].pActorData;
    pActorData->flags134 = (pActorData->flags134 & ~0xF) | (clutIndex & 0xF);
    do { } while (0);

    pActorData = g_FieldActors[actorIndex].pActorData;
    pActorData->flags130 = (pActorData->flags130 & 0xCFFFFFFF) | ((modelKind & 3) << 28);
    do { } while (0);

    pActorData = g_FieldActors[actorIndex].pActorData;
    pActorData->flags134 = (pActorData->flags134 & ~0x10) | ((skipAnimTick & 1) << 4);
    do { } while (0);

    if (modelKind == 0) {
        texY = g_FieldSpritePlacements[spriteId].texY;
        texX = g_FieldSpritePlacements[spriteId].texX;
        if (clutIndex == 0) {
            FieldActor* pSlot = (FieldActor*)(actorOffset + (u32)g_FieldActors);
            if (pSlot->spriteFlags & 1) {
                SpriteDestroy(pSlot->pSpriteData);
            }
            pSpriteData = SpriteAllocFromAnimFile(pAnimFile, 0x100, (s16)(spriteId + 0x1E0), texX, texY, 0x40);
            {
                FieldActor* pStore = (FieldActor*)(actorOffset + (u32)g_FieldActors);
                pStore->pSpriteData = pSpriteData;
            }
        } else {
            FieldActor* pSlot = (FieldActor*)(actorOffset + (u32)g_FieldActors);
            if (pSlot->spriteFlags & 1) {
                SpriteDestroy(pSlot->pSpriteData);
            }
            pSpriteData = SpriteAllocFromAnimFileWithClut(pAnimFile, clutIndex * 0x10 + 0x100, (s16)(spriteId + 0x1E0),
                                                          texX, texY, 0x40, clutIndex);
            {
                FieldActor* pStore = (FieldActor*)(actorOffset + (u32)g_FieldActors);
                pStore->pSpriteData = pSpriteData;
            }
        }
    } else {
        FieldActor* pSlot = (FieldActor*)(actorOffset + (u32)g_FieldActors);
        if (pSlot->spriteFlags & 1) {
            SpriteDestroy(pSlot->pSpriteData);
        }
        if (modelKind == 1) {
            clutY = spriteId * 0x40 + 0x100;
            pSpriteData = SpriteAllocFromAnimFile(pAnimFile, 0x100, (s16)(spriteId + 0xE0), 0x280,
                                                  (s16)clutY, 8);
        } else {
            clutY = spriteId * 0x40 + 0x100;
            pSpriteData = SpriteAllocFromAnimFile(pAnimFile, 0x100, (s16)(spriteId + 0xE3), 0x2A0,
                                                  (s16)clutY, 8);
        }
        pActor = (FieldActor*)(actorOffset + (u32)g_FieldActors);
        pActor->pSpriteData = pSpriteData;
        SpriteReallocFramesData(pSpriteData, 0x20);
    }

    g_FieldActors[actorIndex].spriteFlags |= 1;
    func_8001F5BC(pSpriteData, 0, &frameWidth, &frameHeight, &frameDepth);
    SpriteSetCoordShift(pSpriteData, 3);

    pSpriteData->scale = 0xC00;
    pSpriteData->field_0x82 = 0x2000;

    if (g_GamePartySkinsInitialized == 0) {
        pSpriteData->position.x = g_FieldActors[actorIndex].pActorData->position.vx;
        do { } while (0);
        pSpriteData->position.y = g_FieldActors[actorIndex].pActorData->position.vy;
        do { } while (0);
        pSpriteData->position.z = g_FieldActors[actorIndex].pActorData->position.vz;
        do { } while (0);
        pSpriteData->groundY = g_FieldActors[actorIndex].transformMatrix.t[1];
        pSpriteData->step.y = 0;
        pSpriteData->step.x = 0;
        pSpriteData->step.y = 0;
        pSpriteData->step.z = 0;
        pSpriteData->gravity = 0x10000;
        if (modelKind == 0) {
            g_FieldActors[actorIndex].pActorData->height = frameHeight * 2;
        } else {
            g_FieldActors[actorIndex].pActorData->height = 0x40;
        }
    }

    if (g_FieldFogEnabled != 0) {
        pSpriteData->field_0x40 |= 0x40000;
    }

    SpritePlayAnimation(pSpriteData, 0);
    SpriteSetDirection(pSpriteData, 0);
    HeapChangeCurrentUser(HEAP_USER_YOSI, NULL);

    ((SpriteDataI3*)pSpriteData->field_0x7C)->entityId = actorIndex;
    SpriteSetCallback(pSpriteData, FieldSetActorFlag10000);

    if (skipAnimTick == 0) {
        AnimScriptTick(pSpriteData);
        TimerWorkListUpdate();
        if (*(u_short*)&((SpriteDataI3*)pSpriteData->field_0x7C)->field_0xC == 0xFF) {
            g_FieldActors[actorIndex].pActorData->animationOverride = 0xFF;
            do { } while (0);
            g_FieldActors[actorIndex].pActorData->flags |= 0x1000000;
            do { } while (0);
            pSpriteData->position.x = g_FieldActors[actorIndex].pActorData->position.vx;
            do { } while (0);
            pSpriteData->position.y = g_FieldActors[actorIndex].pActorData->position.vy;
            do { } while (0);
            pSpriteData->position.z = g_FieldActors[actorIndex].pActorData->position.vz;
        }
    }

    {
        s32 tailOffset = actorIndex * (s32)sizeof(FieldActor);
        FieldActor* pSlot = (FieldActor*)(tailOffset + (u32)g_FieldActors);
        pSlot->transformMatrix.t[0] = ((s16*)&pSlot->pActorData->position)[1];
        pSlot->childMatrix.t[0] = pSlot->transformMatrix.t[0];
    }
    do { } while (0);
    {
        s32 tailOffset = actorIndex * (s32)sizeof(FieldActor);
        FieldActor* pSlot = (FieldActor*)(tailOffset + (u32)g_FieldActors);
        pSlot->transformMatrix.t[1] = ((s16*)&pSlot->pActorData->position)[3];
        pSlot->childMatrix.t[1] = pSlot->transformMatrix.t[1];
    }
    do { } while (0);
    {
        s32 tailOffset = actorIndex * (s32)sizeof(FieldActor);
        FieldActor* pSlot = (FieldActor*)(tailOffset + (u32)g_FieldActors);
        pSlot->transformMatrix.t[2] = ((s16*)&pSlot->pActorData->position)[5];
        pSlot->childMatrix.t[2] = pSlot->transformMatrix.t[2];
    }
    do { } while (0);
    pSpriteData->groundY = g_FieldActors[actorIndex].transformMatrix.t[1];
    do { } while (0);
    pSpriteData->position.x = g_FieldActors[actorIndex].pActorData->position.vx;
    do { } while (0);
    pSpriteData->position.y = g_FieldActors[actorIndex].pActorData->position.vy;
    do { } while (0);
    pSpriteData->position.z = g_FieldActors[actorIndex].pActorData->position.vz;

    g_FieldScriptSpritesBuilt++;
}
#endif



















void FieldSetHalfwordFlag8000(u_int* pPrim, int size) {
    int i = size / 2;

    while (i--) {
        *pPrim++ |= 0x80008000;
    }
}

void FieldLoadTIM(u_long* pTimData) {
    TIM_IMAGE timImage;

    OpenTIM(pTimData);
    while (ReadTIM(&timImage) ) {
        if (timImage.caddr != NULL) {
            LoadImage(timImage.crect, timImage.caddr);
        }
        if (timImage.paddr != NULL) {
            LoadImage(timImage.prect, timImage.paddr);
        }
    }
}


extern volatile s32 g_PlayerActorIndex;
extern s32 g_FieldSpriteUpdateIndex;
extern s32 D_800B2364;
extern s32 D_800B2368;
extern void func_80084A40(int actorIndex, int y, FieldActor* pActor, ActorData* pData);
extern int FieldCharacterIdToPartyId(int characterId);
extern void func_80081C54(int actorIndex);

void FieldSnapPartyToPlayer(void) {
    ActorData* pData;
    int i;
    SpriteData* pSpriteData;
    FieldActor* pActor;
    FieldActor* pCurActor;
    int partyId;
    ActorData* pPlayerData;
    FieldActor* pFieldActors;
    int actorIndex;
    int playerIndex;

    actorIndex = g_PlayerActorIndex;
    playerIndex = g_PlayerActorIndex;
    pFieldActors = g_FieldActors;
    pPlayerData = g_FieldActors[playerIndex].pActorData;
    func_80084A40(actorIndex, ((s16*)&pPlayerData->position.vy)[1], &pFieldActors[actorIndex],
        pPlayerData);

    for (i = 0; i < g_FieldActiveActorCount; i++) {
        pActor = &g_FieldActors[i];
        pData = pActor->pActorData;
        if ((pActor->status & 0xF80) != 0x200) {
            continue;
        }
        partyId = FieldCharacterIdToPartyId(pData->characterId);
        if (partyId == -1) {
            continue;
        }
        pCurActor = (FieldActor*)(i * sizeof(FieldActor) + (int)g_FieldActors);
        pSpriteData = pCurActor->pSpriteData;
        if (partyId == 0) {
            continue;
        }
        func_80084A40(i, ((s16*)&pCurActor->pActorData->position.vy)[1], pActor, pData);
        *(volatile int*)&pSpriteData->position.x = ((SpriteData*)g_FieldActors[g_PlayerActorIndex].pSpriteData)->position.x;
        *(volatile int*)&pSpriteData->position.y = ((SpriteData*)g_FieldActors[g_PlayerActorIndex].pSpriteData)->position.y;
        *(volatile int*)&pSpriteData->position.z = ((SpriteData*)g_FieldActors[g_PlayerActorIndex].pSpriteData)->position.z;
        *(volatile int*)&pActor->transformMatrix.t[0] = g_FieldActors[g_PlayerActorIndex].transformMatrix.t[0];
        *(volatile int*)&pActor->transformMatrix.t[1] = g_FieldActors[g_PlayerActorIndex].transformMatrix.t[1];
        *(volatile int*)&pActor->transformMatrix.t[2] = g_FieldActors[g_PlayerActorIndex].transformMatrix.t[2];
    }

    D_800B2368 = 0;
    D_800B2364 = 0;
    g_FieldSpriteUpdateIndex = 0;
    for (i = 0; i < 32; i++) {
        func_80081C54(g_PlayerActorIndex);
    }
}

void FieldLoadFont(void) {
    if (g_FieldSystemMode == SYSTEM_MODE_PC_HDD) {
        FontSetExternalBuffer((void*)0x80270000);
        FontLoadFont(0x10, 0x10, 0x130, 0xE0, 0x400, 4, 0x3C0, 0x100, 0x100, 0x1FF, 0);
    }
    SystemTransferPaletteToVRAM(0x100, 0xF0);
}
