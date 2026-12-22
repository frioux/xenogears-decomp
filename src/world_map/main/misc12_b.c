#include "common.h"
#include "main/game.h"
#include "psyq/libgpu.h"
#include "psyq/libgte.h"

#define WORLD_MAP_ANGLE_QUARTER_TURN 0x400
#define WORLD_MAP_ANGLE_HALF_TURN 0x800
// The camera-height ramp of the path modes clamps its per-frame step to these and snaps to
// the target once the step falls below the arrive value (WorldMapModeUpdateCameraPath state 1).
#define WORLD_MAP_CAMERA_RAMP_MAX 0x40000
#define WORLD_MAP_CAMERA_RAMP_ARRIVE 0x40

// The area record g_WorldMapAreaRect points at: the layout src/world_map/main/misc14 walks.
typedef struct {
    /* 0x0 */ s16 left;
    /* 0x2 */ s16 top;
    /* 0x4 */ s16 width;
    /* 0x6 */ s16 height;
    /* 0x8 */ s16 kind;
    /* 0xA */ s16 unkA;
    /* 0xC */ u16 value;
    /* 0xE */ s16 mode;
} WorldMapRect; // Size: 0x10


extern s32 func_80095414(s32 *pPos, s32 *pRot, s32 *pOut, s32 nSpeed, s32 nMode);
extern void WorldMapSetSpriteSetParent(int, int);
extern s16 g_WorldMapPathFrame;
extern s16 D_8009BD44;
extern s32 g_WorldMapCameraTarget;
extern s32 g_WorldMapCameraTargetZ;
extern s32 g_WorldMapScrollTargetY;
extern s32 g_WorldMapProjectionDistance;
extern s32 g_WorldMapPathPointHeights[];
extern u16 D_1F8000A8;
extern void WorldMapBuildPathFrame(s16 *pOut, s32 *pSrc, s32 nHeight, u16 *pAngles);
extern void WorldMapWrapPosition(void *p);
extern u16 g_WorldMapPad1Released;
extern s16 g_WorldMapMode4AreaId;
extern s32 g_WorldMapMode4EntryTriggered;
extern u8 *WorldMapGetTileEntry(s32 x, s32 z);
extern u8 g_WorldMapZoneId;
extern s16 g_WorldMapAreaId;
extern u16 g_WorldMapViewRotationY[];
extern u8 g_WorldMapZoneProximity;
extern WorldMapRect *g_WorldMapAreaRect;
extern u32 g_WorldMapZoneAreaRects[3];
extern u16 D_8009B6D0;
extern u32 D_8009B6D4[3];
extern u16 D_8009B6E0;
extern u16 g_WorldMapPad1Held;
extern s32 g_WorldMapL2R2Pressed;
extern s32 g_WorldMapL2R2PressedLast;
extern s32 g_WorldMapL2R2PressEdge;
extern s32 g_WorldMapFadeLevel;
extern s32 g_WorldMapMode;
extern s32 D_8009C5A8;
extern s32 g_WorldMapPlayerPosition;
extern s32 g_WorldMapPlayerPositionY;
extern s32 g_WorldMapPlayerPositionZ;
extern s32 g_WorldMapPlayerRotation;
extern s32 g_WorldMapQueuedCharacterCount;
extern s32 WorldMapGetTilePlaneHeight(s32 x, s32 z);
extern s32 g_WorldMapCameraHeight;
extern s16 g_WorldMapCameraRot;
// Array-decay alias: a pRot local off the scalar symbol folds to a bare mem operand,
// while the array form keeps the address in a register as retail's a3.
extern s16 g_WorldMapCameraRotArr[] __asm__("g_WorldMapCameraRot");
extern s16 g_WorldMapViewRotationZ[];
extern s16 g_WorldMapPlayerAngle;
extern u32 g_WorldMapScrollTargetX[];
extern s16 g_WorldMapCameraPathAnglesModes1To5[];
extern s16 g_WorldMapCameraPathAnglesMode7[];
extern s16 g_WorldMapCameraPathHeightsModes1To5[];
extern s16 g_WorldMapCameraPathHeightsMode7[];
extern s32 g_WorldMapCameraTargetY;
extern SVECTOR g_WorldMapPathFrameCopy;
extern s32 g_WorldMapRotationMatrixValid;
extern s32 func_80091FF8(s32 nLimit, u16 *pIn, s16 *pOfs);

typedef struct {
    /* 0x00 */ u8 unk0[0x4];
    /* 0x04 */ s16 command;
    /* 0x06 */ s16 targetSlot; // the slot index WorldMapStartSlot is called for
    /* 0x08 */ u8 pad8[0x10];
    /* 0x18 */ s32 (*pEnterHandler)(s32); // run once when the slot machine enters it; returns the next state
    /* 0x1C */ s32 (*pUpdateHandler)(s32); // run every frame; NULL while the slot is free
    /* 0x20 */ s16 state;
    /* 0x22 */ s16 stateTimer;
    /* 0x24 */ u16 hidden; // nonzero: the slot contributes no trail point
    /* 0x26 */ u8 unk26[0x2];
    /* 0x28 */ s32 x;
    /* 0x2C */ s32 y;
    /* 0x30 */ s32 z;
    /* 0x34 */ s32 w; // fourth word of the x/y/z vector, copied whole with it
    /* 0x38 */ u32 dirX;
    /* 0x3C */ u32 dirY;
    /* 0x40 */ u32 dirZ;
    /* 0x44 */ u32 unk44;
    /* 0x48 */ s16 angle;
    /* 0x4A */ s16 moveSpeed;
    /* 0x4C */ void *pSprite;
    /* 0x50 */ s32 unk50;
    /* 0x54 */ s32 unk54;
    /* 0x58 */ s32 unk58;
    /* 0x5C */ s32 unk5C;
    /* 0x60 */ s32 unk60;
    // 0x64 is reused per slot mode: the mode 1 update (WorldMapMode1UpdateSlot) keeps the
    // phase of its yaw ramp here and the camera-path modes store their angle track pointer
    // in it, so no single type fits; the pointer spelling is cast at those two sites.
    /* 0x64 */ s32 unk64;
    /* 0x68 */ s16 *pCameraPathHeights;
    /* 0x6C */ s32 unk6C;
    /* 0x70 */ s32 unk70;
    /* 0x74 */ u32 unk74;
    /* 0x78 */ s32 targetAngle;
    /* 0x7C */ s32 pathIndex;
} WorldMapPlayer; // Size: 0x80

typedef struct {
    /* 0x00 */ u16 hidden; // nonzero hides the entry: modes 4/5 set entries 1-3, modes 6/7 clear them
    /* 0x02 */ u8 unk2[0x6];
    /* 0x08 */ s32 pos[4];
    /* 0x18 */ u16 rotX;
    /* 0x1A */ u16 rotY;
    /* 0x1C */ u16 rotZ;
    /* 0x1E */ u8 pad1E[0x2];
    /* 0x20 */ MATRIX matrix;
    /* 0x40 */ u8 unk40[0x14];
} WorldMapRot; // Size: 0x54

typedef struct {
    /* 0x000 */ WorldMapRot entry[4];
} WorldMapSource; // Size: 0x150, the entry table at g_WorldMapGroups has stride 0x54

extern WorldMapPlayer *g_WorldMapSlots;
extern WorldMapSource *g_WorldMapGroups;

typedef struct {
    /* 0x0 */ u32 w[4];
} Quad; // Size: 0x10

extern void WorldMapUpdateL2R2PressEdge(void);

s32 WorldMapUpdateSlotTurnAndAreaEntry(WorldMapPlayer *pPlayer) {
    switch (g_WorldMapPad1Held >> 12) {
    case 1:
        pPlayer->angle = g_WorldMapViewRotationY[0];
        break;
    case 2:
        pPlayer->angle = (g_WorldMapViewRotationY[0] + WORLD_MAP_ANGLE_QUARTER_TURN) & WORLD_MAP_ANGLE_MASK;
        break;
    case 3:
        pPlayer->angle = (g_WorldMapViewRotationY[0] + 0x200) & WORLD_MAP_ANGLE_MASK;
        break;
    case 4:
        pPlayer->angle = (g_WorldMapViewRotationY[0] + WORLD_MAP_ANGLE_HALF_TURN) & WORLD_MAP_ANGLE_MASK;
        break;
    case 6:
        pPlayer->angle = (g_WorldMapViewRotationY[0] + 0x600) & WORLD_MAP_ANGLE_MASK;
        break;
    case 8:
        pPlayer->angle = (g_WorldMapViewRotationY[0] - WORLD_MAP_ANGLE_QUARTER_TURN) & WORLD_MAP_ANGLE_MASK;
        break;
    case 9:
        pPlayer->angle = (g_WorldMapViewRotationY[0] - 0x200) & WORLD_MAP_ANGLE_MASK;
        break;
    case 12:
        pPlayer->angle = (g_WorldMapViewRotationY[0] - 0x600) & WORLD_MAP_ANGLE_MASK;
        break;
    }
    if (g_WorldMapPad1Held & 0xF000) {
        pPlayer->dirX = rcos(pPlayer->angle);
        pPlayer->dirZ = -rsin(pPlayer->angle);
    }
    if (g_WorldMapPad1Released & 0x20) {
        if (g_WorldMapZoneProximity != 0) {
            return 3;
        }
        if (g_WorldMapAreaId != WORLD_MAP_AREA_NONE) {
            return 1;
        }
    } else if (g_WorldMapAreaId != WORLD_MAP_AREA_NONE) {
        if (g_WorldMapAreaRect->mode == 1) {
            return 1;
        }
    }
    if (g_WorldMapPad1Released & 0x10) {
        if ((g_WorldMapMode4AreaId == WORLD_MAP_AREA_NONE) && (g_WorldMapAreaId == g_WorldMapMode4AreaId)) {
            g_WorldMapMode4EntryTriggered = 1;
        }
    }
    WorldMapUpdateL2R2PressEdge();
    return 0;
}

s32 WorldMapUpdateSlotTurnAndZoneEntry(WorldMapPlayer *pPlayer) {
    switch (g_WorldMapPad1Held >> 12) {
    case 1:
        pPlayer->angle = g_WorldMapViewRotationY[0];
        break;
    case 2:
        pPlayer->angle = (g_WorldMapViewRotationY[0] + WORLD_MAP_ANGLE_QUARTER_TURN) & WORLD_MAP_ANGLE_MASK;
        break;
    case 3:
        pPlayer->angle = (g_WorldMapViewRotationY[0] + 0x200) & WORLD_MAP_ANGLE_MASK;
        break;
    case 4:
        pPlayer->angle = (g_WorldMapViewRotationY[0] + WORLD_MAP_ANGLE_HALF_TURN) & WORLD_MAP_ANGLE_MASK;
        break;
    case 6:
        pPlayer->angle = (g_WorldMapViewRotationY[0] + 0x600) & WORLD_MAP_ANGLE_MASK;
        break;
    case 8:
        pPlayer->angle = (g_WorldMapViewRotationY[0] - WORLD_MAP_ANGLE_QUARTER_TURN) & WORLD_MAP_ANGLE_MASK;
        break;
    case 9:
        pPlayer->angle = (g_WorldMapViewRotationY[0] - 0x200) & WORLD_MAP_ANGLE_MASK;
        break;
    case 12:
        pPlayer->angle = (g_WorldMapViewRotationY[0] - 0x600) & WORLD_MAP_ANGLE_MASK;
        break;
    }
    if (g_WorldMapPad1Held & 0xF000) {
        pPlayer->dirX = rcos(pPlayer->angle);
        pPlayer->dirZ = -rsin(pPlayer->angle);
    }
    if (g_WorldMapPad1Released & 0x20) {
        if (g_WorldMapZoneProximity != 0) {
            return 3;
        }
        if (g_WorldMapAreaId != WORLD_MAP_AREA_NONE) {
            return 1;
        }
    }
    if (g_WorldMapPad1Released & 0x10) {
        if ((g_WorldMapMode4AreaId == WORLD_MAP_AREA_NONE) && (g_WorldMapAreaId == g_WorldMapMode4AreaId)) {
            g_WorldMapMode4EntryTriggered = 1;
        }
    }
    WorldMapUpdateL2R2PressEdge();
    return 0;
}

s32 WorldMapUpdateSlotTurnAndPressEntry(WorldMapPlayer *pPlayer) {
    switch (g_WorldMapPad1Held >> 12) {
    case 1:
        pPlayer->angle = g_WorldMapViewRotationY[0];
        break;
    case 2:
        pPlayer->angle = (g_WorldMapViewRotationY[0] + WORLD_MAP_ANGLE_QUARTER_TURN) & WORLD_MAP_ANGLE_MASK;
        break;
    case 3:
        pPlayer->angle = (g_WorldMapViewRotationY[0] + 0x200) & WORLD_MAP_ANGLE_MASK;
        break;
    case 4:
        pPlayer->angle = (g_WorldMapViewRotationY[0] + WORLD_MAP_ANGLE_HALF_TURN) & WORLD_MAP_ANGLE_MASK;
        break;
    case 6:
        pPlayer->angle = (g_WorldMapViewRotationY[0] + 0x600) & WORLD_MAP_ANGLE_MASK;
        break;
    case 8:
        pPlayer->angle = (g_WorldMapViewRotationY[0] - WORLD_MAP_ANGLE_QUARTER_TURN) & WORLD_MAP_ANGLE_MASK;
        break;
    case 9:
        pPlayer->angle = (g_WorldMapViewRotationY[0] - 0x200) & WORLD_MAP_ANGLE_MASK;
        break;
    case 12:
        pPlayer->angle = (g_WorldMapViewRotationY[0] - 0x600) & WORLD_MAP_ANGLE_MASK;
        break;
    }
    if (g_WorldMapPad1Held & 0xF000) {
        pPlayer->dirX = rcos(pPlayer->angle);
        pPlayer->dirZ = -rsin(pPlayer->angle);
    }
    if (g_WorldMapPad1Released & 0x20) {
        if (g_WorldMapAreaId != WORLD_MAP_AREA_NONE) {
            return 1;
        }
    }
    if (g_WorldMapPad1Released & 0x40) {
        return 4;
    }
    if (g_WorldMapPad1Released & 0x10) {
        if ((g_WorldMapMode4AreaId == WORLD_MAP_AREA_NONE) && (g_WorldMapAreaId == g_WorldMapMode4AreaId)) {
            g_WorldMapMode4EntryTriggered = 1;
        }
    }
    return 0;
}

// best: 98.71%, 1148 bytes / 287 insns = retail's exact size, every branch offset and every
// relocation right, frame and saved set exact (0x28 with ra/s1/s0, pPlayer in s1,
// &g_WorldMapViewRotationY across the two rcos calls in s0).
// Closed in round 405: the abs in the two ramp blocks. Retail's `bgez / move rd,rs /
// negu rd,rd` pair is what cc1 emits for `__builtin_abs(x)`, not for any hand-written
// ternary or if/else: every copy-variable spelling (`nAbs = (d < 0) ? -d : d;`, an if/else
// either polarity, `nAbs = d; if (...) nAbs = -nAbs;`) is coalesced into ONE pseudo before
// register allocation (a -dc dump shows `(reg 87) = 107 - 82` then `(reg 87) = -(reg 87)`),
// so reorg fills the bgez slot with a duplicate `slt` and the body is one instruction short
// of retail's shape. `__builtin_abs` keeps the copy: 98.03 -> 98.52. That also needs TWO abs
// locals, one per ramp block (`nAbs`, `nAbsVel`): a single shared one gives both blocks the
// same register where retail uses a1 then a0 - two locals, 98.52 -> 98.71, and the whole
// second ramp block (0x5C, the 16.16 velocity ramp) is then instruction-for-instruction
// retail's, `move a0,v0 / negu a0,a0` included.
// What is left is ONE register rotation inside `case 1:` and nothing else: retail keeps
// nTurn in $v1 (and the pad value in $a0), this body keeps nTurn in $a0 (pad in $v1), and
// the rest of the block's caller-saved names follow (nTol t2 vs t1, pRotZ t1 vs t2, nAngle
// a0 + copy a2 vs a1 + copy v1). It is a global-alloc priority contest for $a0 between the
// pad value and nTurn; measured and unchanged by: eight declaration orders, `u32 nPad`
// instead of `u16`, reading g_WorldMapPad1Held inline at all five tests instead of through
// the local (cse merges the loads either way), block-scoped locals inside `case 1:` (98.01),
// the `if (d >= 0)` if/else abs (95.78, 292 insns), gcc-2.7.2-cdk (93.66, and it drops three
// matched neighbours off 100, so the preset is right), and a 4-minute permuter run from the
// 98.03 body - not re-run on this one, so a fresh permute is a fair next attempt.
// Spellings that ARE load-bearing, measured one at a time from 91.2% to here:
// - `extern s16 g_WorldMapViewRotationY[];` and `pRotY[0]` for both rcos arguments. With a
//   scalar extern gcc uses the %hi/%lo macro form twice and the function loses a saved
//   register (1144 bytes, s1 never used).
// - `pRotZ = g_WorldMapViewRotationZ;` (array decay, as a statement, not `&global`): that is
//   what makes retail's lui+addiu into t1 with the lh and the sh both through it.
// - inside case 1 the FIRST initialisation is `nVel = 0`, which is the one reorg puts in
//   the dispatch's branch delay slot, as retail does. nTurn = 0 first puts nTurn there.
// - the tail is `pPlayer->angle = (pPlayer->unk58 >> 12) & 0xFFF;` followed by
//   `g_WorldMapViewRotationY[0] = pPlayer->angle;`. Reading the field back keeps the shift
//   on the sum's register after the 0x58 store; a separate angle local puts `sra` into a
//   fresh register before the store (97.4%).
// - the ramp's add/sub is a conditional expression, `(x < t) ? (x + s) : (x - s)`, which is
//   what emits retail's bnez / addu / subu / shared store.
// - the 0x80 block really does test g_WorldMapPad1Held & 0x80 twice (retail re-reads the
//   global between the step and the clamp).
// - the first ramp block keeps the delta in place (`if (nDelta < 0) nDelta = -nDelta;` then
//   `nStep = nDelta >> 4`), which is retail's bare `negu v0,v0` with no copy - only the two
//   later ramp blocks use __builtin_abs.
// Field evidence for the struct: 0x64 is a phase counter here (0 then 1), not the camera-path
// pointer the camera modes store in it; 0x4A moveSpeed is read with `lh` (so s16); 0x6C is
// compared with slti (s32).
// No jtbl in this stub, so parking it costs no layout work.
// Mode 1's per-frame slot update: ramps the slot's yaw (0x58, a 12.12 fixed-point angle,
// with 0x5C as its angular velocity) toward the direction the pad asks for, tilts the pitch
// accumulator 0x70 up/down, and rebuilds the slot's forward vector from both. The command
// byte 0x64 is the phase: 0 seeds the ramp from the current angle, 1 runs it.
// best: 99.58%, 1148 bytes / 287 insns = retail's exact size, frame and saved set exact.
// Round 476 took this from 98.71 to 99.56 with two edits, both measured:
// - write the yaw ramp's store as 'ptr = cond ? a+b : a-b;' instead of assigning the
//   same value to a local and then storing it (the ternary's result is what retail
//   stores, and the local was one pseudo too many for local-alloc): 92.10-era note's
//   'keep the shift on the sum register' hint was about a different arm.
// - the clamp pair at 0x60 needs TWO locals, nLimit and nRange: retail keeps the
//   negative limit in $v0 and the positive one in $v1, which one shared local cannot do
//   (a single nLimit gave both the same register). That edit alone took 99.46 -> 99.56.
// CLOSED in round 764: the branch-target row. Retail's second 'if (g_WorldMapPad1Held &
// 0x80)' (the clamp guard, a re-read of the global after the 0x60 store) jumps to the ramp
// block when it fails - i.e. retail's source had ONE ramp block reached from both the
// outer test's failure and the inner test's. The spelling that gives it is a LABEL at the
// head of the outer 'else' block that the inner guard's 'else' jumps to ('else { goto
// decay; }' on the clamp guard, '} else { decay: if (unk60 != 0) ... }' on the pad test):
// every branch offset then matches and the score goes 99.56 -> 99.58. Duplicating the ramp
// instead (nested 'else if (unk60 != 0)' inside the pad block, or two top-level pad ifs each
// with its own ramp) is NOT cross-jumped: 295-296 insns / 1180-1184 bytes / 96.4-96.8.
// That residual is the only one left:
// (1) the 'nTol = 0x1000' constant: retail emits 'li t2,4096' in the lh load-delay slot
//     and a nop in the bgez slot, this body the reverse - cc1 emits the li as the bgez
//     delay slot in build/src/world_map/main/misc12_b.c.s, so it is a sched2 placement
//     and not source order: unchanged by writing the assignment before the nDelta
//     computation, after it, wrapped in a 'do { } while (0)' block, or joined to the
//     delta's statement with a comma operator (all four compile byte-identically).
// A 4-minute permuter run from the 98.71 body found the ramp-store edit above; a 3-minute
// run from THIS body (1095 iterations, -j 2) found nothing (base=120 best=120), so the row
// is parked at the last reachable shape. gcc-2.7.2-cdk drops three matched neighbours and
// scores 93.66, so the preset is right.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/world_map/nonmatchings/main/misc12_b", func_80090FB4);
#else
s32 func_80090FB4(WorldMapPlayer *pPlayer) {
    s16 *pRotY;
    s16 *pRotZ;
    s16 nAngle;
    s32 nTurn;
    s32 nVel;
    s32 nStep;
    s32 nTol;
    s32 nDelta;
    s32 nLimit;
    s32 nRange;
    s32 nAbs;
    s32 nAbsVel;
    u32 nPad;

    switch (pPlayer->unk64) {
    case 0:
        pPlayer->unk64 = 1;
        pPlayer->unk5C = 0;
        pPlayer->unk58 = pPlayer->angle << 12;
        break;
    case 1:
        nVel = 0;
        nTurn = 0;
        nStep = 8;
        nTol = 0x1200;
        nPad = g_WorldMapPad1Held;
        if (nPad & 0x8000) {
            nTurn -= 0x60;
            nVel -= 0x10000;
        }
        if (nPad & 0x2000) {
            nTurn += 0x60;
            nVel += 0x10000;
        }
        if (nPad & 0x4) {
            nTurn -= 0x60;
            nVel -= 0x10000;
        }
        if (nPad & 0x8) {
            nTurn += 0x60;
            nVel += 0x10000;
        }
        if (nPad & 0xA00C) {
            nDelta = g_WorldMapViewRotationZ[0] - nTurn;
            nTol = 0x1000;
            if (nDelta < 0) {
                nDelta = -nDelta;
            }
            nStep = nDelta >> 4;
        }
        pRotZ = g_WorldMapViewRotationZ;
        nAngle = *pRotZ;
        if (nAngle != nTurn) {
            nDelta = nAngle - nTurn;
            nAbs = __builtin_abs(nDelta);
            if (nAbs < nStep) {
                nStep = nAbs;
            }
            *pRotZ = (nAngle < nTurn) ? (nAngle + nStep) : (nAngle - nStep);
        }
        if (pPlayer->unk5C != nVel) {
            nDelta = pPlayer->unk5C - nVel;
            nAbsVel = __builtin_abs(nDelta);
            if (nAbsVel < nTol) {
                nTol = nAbsVel;
            }
            if (pPlayer->unk5C < nVel) {
                pPlayer->unk5C += nTol;
            } else {
                pPlayer->unk5C -= nTol;
            }
        }
        break;
    }
    pPlayer->unk58 += pPlayer->unk5C;
    pPlayer->angle = (pPlayer->unk58 >> 12) & 0xFFF;
    g_WorldMapViewRotationY[0] = pPlayer->angle;
    switch (pPlayer->unk6C) {
    case 0:
        pPlayer->unk6C = 1;
        pPlayer->unk70 = 0;
        break;
    case 1:
        if (pPlayer->unk70 != 0) {
            if (pPlayer->unk70 < 0) {
                pPlayer->unk70 += 0x2000;
            } else {
                pPlayer->unk70 -= 0x2000;
            }
        }
        if (g_WorldMapPad1Held & 0x4000) {
            pPlayer->unk6C = 2;
        }
        if (g_WorldMapPad1Held & 0x1000) {
            pPlayer->unk6C = 3;
        }
        break;
    case 2:
        if (g_WorldMapPad1Held & 0x4000) {
            pPlayer->unk70 -= 0x4000;
            if (pPlayer->unk70 < -0x80000) {
                pPlayer->unk70 = -0x80000;
            }
        } else {
            pPlayer->unk6C = 1;
        }
        break;
    case 3:
        if (g_WorldMapPad1Held & 0x1000) {
            pPlayer->unk70 += 0x4000;
            if (pPlayer->unk70 > 0x80000) {
                pPlayer->unk70 = 0x80000;
            }
        } else {
            pPlayer->unk6C = 1;
        }
        break;
    }
    if (g_WorldMapPad1Held & 0x80) {
        if (g_WorldMapPad1Held & 0x2) {
            pPlayer->unk60 -= 0x1000;
        } else {
            pPlayer->unk60 += 0x1000;
        }
        if (g_WorldMapPad1Held & 0x80) {
            nLimit = -pPlayer->moveSpeed << 12;
            if (pPlayer->unk60 < nLimit) {
                pPlayer->unk60 = nLimit;
            }
            nRange = pPlayer->moveSpeed << 12;
            if (nRange < pPlayer->unk60) {
                pPlayer->unk60 = nRange;
            }
        } else {
            goto decay;
        }
    } else {
    decay:
        if (pPlayer->unk60 != 0) {
            if (pPlayer->unk60 < 0) {
                pPlayer->unk60 += 0x1000;
            } else {
                pPlayer->unk60 -= 0x1000;
            }
        }
    }
    pRotY = g_WorldMapViewRotationY;
    pPlayer->dirX = rcos(pRotY[0]);
    pPlayer->dirY = rcos(pPlayer->unk70 >> 12);
    pPlayer->dirZ = -rsin(pRotY[0]);
    VectorNormal((VECTOR *)&pPlayer->dirX, (VECTOR *)&pPlayer->dirX);
    if (g_WorldMapPad1Released & 0x20) {
        if (g_WorldMapAreaId != -1) {
            return 1;
        }
    }
    if (g_WorldMapPad1Released & 0x40) {
        if ((pPlayer->unk60 == 0) & (g_WorldMapViewRotationZ[0] == 0)) {
            return 4;
        }
    }
    if (g_WorldMapPad1Released & 0x10) {
        if ((g_WorldMapMode4AreaId == -1) && (g_WorldMapAreaId == g_WorldMapMode4AreaId)) {
            g_WorldMapMode4EntryTriggered = 1;
        }
    }
    return 0;
}
#endif







s32 WorldMapModeInitSlotPositionAngle(s32 idx) {
    WorldMapPlayer *pPlayer;
    s16 *pRotY;
    s32 nMode;
    u16 nAngle;

    pPlayer = g_WorldMapSlots + idx;
    *(Quad *)&pPlayer->x = *(Quad *)g_WorldMapScrollTargetX;
    nAngle = g_WorldMapPlayerAngle;
    pRotY = g_WorldMapViewRotationY;
    g_WorldMapViewRotationZ[0] = 0;
    *(volatile s16 *)pRotY = nAngle;
    pPlayer->unk50 = (s16)nAngle;
    pPlayer->unk58 = *pRotY << 12;
    nMode = g_WorldMapMode;
    if (nMode < 8) {
        if (nMode >= 6) {
            pPlayer->state = 3;
        }
    }
    return 1;
}


// The scroll delta buffer WorldMapWrapDelta takes: the wrapped xyz offset at 0x00 and
// its 1/8 step at 0x10 (the type src/world_map/main/misc3.c uses for the same callee).
typedef struct {
    /* 0x00 */ s32 x;
    /* 0x04 */ s32 y;
    /* 0x08 */ s32 z;
    /* 0x0C */ s32 pad0C;
    /* 0x10 */ s32 stepX;
    /* 0x14 */ s32 stepY;
    /* 0x18 */ s32 stepZ;
} WorldMapScrollDelta; // Size: 0x1C

// The view yaw is read signed here (lh) and stored with sh.
extern s16 g_WorldMapViewRotationYAngle[] __asm__("g_WorldMapViewRotationY");
extern s32 g_WorldMapScrollX[];
extern s32 g_WorldMapScrollZ;
extern s32 g_WorldMapScrollTargetZ;
extern void WorldMapWrapDelta(WorldMapScrollDelta *pDelta);
extern void WorldMapStartSlot(s32, s32);

#define WORLD_MAP_SCROLL_SNAP_STEP 64

// best: 99.66% (objdiff), 1668 bytes / 417 insns = retail's exact size (nm -S on both
// objects: 0x684). Both switches, both ramp blocks, both walk tails and every position
// store are retail's; the ONE residual is a single opcode in each of the two later ramp
// blocks, the view-yaw shift: retail `sra v0,v0,0xc`, ours `srl v0,v0,0xc`. The value is
// masked to 24 bits, so the two are bit-identical; the two `lw %lo(jtbl)` operands differ
// as usual (this unit owns its tables, so diff_func prints MATCH and only objdiff stays
// under 100).
// Why retail's sra is not reachable from here: the sum's in-place tie and the yaw's
// arithmetic shift come from two different spellings. Storing the masked sum straight
// into the field (`pPlayer->unk58 = (...) & 0xFFFFFF;`) ties the whole chain in place
// (`sll v1,v1,0xc / lw v0,88(s0) / sra v1,v1,0x3 / addu v0,v0,v1 / and v0,v0,a0` - retail),
// but the yaw read back through that store carries the mask's range note, so combine
// folds `(and x 0xffffff) >> 12` into a LOGICAL shift. Naming the masked value in a local
// keeps retail's sra and instead hands the sum's `sll` a fresh v0 (the older 99.76 tie).
// Measured this round, 1668 bytes unless noted: field-direct store with no yaw local at
// all (`g_...[0] = pPlayer->unk58 >> 12;` then `nYaw = pPlayer->unk58 >> 12;`) does give
// retail's exact `sra v0,v0,0xc / sh v0` but reloads the second read as `lb` (1676,
// 99.47); `pPlayer->unk58 = nYaw = (...) & 0xFFFFFF;` -> sra in place with the sum's sll
// fresh (99.76); `nYaw = pPlayer->unk58 >> 12;` -> sra but in a fresh v1 and the xor's
// operands flipped (99.83); permuter 3 + 1 min from the field-direct body ->
// PERMUTER_NONE base=400 best=400 (it only proposed renaming nYaw to nRotY).
// The `do { } while (0);` below is load-bearing: without it sched2 hoists the yaw shift
// above `sw v0,88(s0)` and it takes a second register; with it the shift stays after the
// store, in place.
// The unit split that used to block this body is DONE (this file is misc12_b, its own
// [0x1064, .rodata] range), so check_bin no longer reports the +4 pad.

// Facts a later agent should not re-derive:
// - The two walk tails were 2 insns short (1656, 96.66%) because cc1 hoists the final
//   `pPlayer->z = g_WorldMapScrollTargetZ` statement to the top of the arm (its load fills
//   the `lw v1,16(sp)` slot) while retail keeps `lui/lw/nop/sw` at the end. An empty
//   `do { } while (0);` between the `pPlayer->x = ...` store and that z store pins it in
//   both walk arms -> retail's exact 1668 bytes. (Being precise about which of the two is
//   barriered matters: a barrier after the scrollZ store instead batches the loads and
//   measures 95.98%.)
// - The two ramp arms' subtraction wants TWO statements, not one:
//   `nDelta = g_WorldMapViewRotationYAngle[0]; nDelta = pPlayer->unk50 - nDelta;` -> 99.76
//   (found by a 3-minute permuter run, base 140 -> 110). The one-line form is 99.62.
// - Rejected this round: `nDelta = (nDelta << 12) >> 3; nYaw = (pPlayer->unk58 + nDelta) &
//   0xFFFFFF;` to get retail's in-place `sll v1,v1,0xc` — costs an instruction (1672, 97.90).
// - `__builtin_abs` on the STRUCT FIELD (not on a local, not the in-place `if (x<0) x=-x`)
//   is what reproduces retail's `bgez / move / negu` in both ramp blocks, one abs local per
//   block (a shared local mirrors the two blocks' registers).
// - `extern s32 g_WorldMapScrollX[];` + `g_WorldMapScrollX[0] += ...` is retail's
//   base-register form at all three walk sites; a scalar extern gives the `lui at` macro.
//   Z (and the target Y/Z) really are scalars in retail's code.
// - Both switches must list EVERY case or gcc emits a decision tree: `command - 9` cases
//   0..8 (2-5 empty) and `state` cases 0..0x10 (3-0xF empty), with `s16 nCommand;
//   nCommand = pPlayer->command - 9;` giving retail's lhu + sll/sra pair. States 0 and 1
//   share ONE copy of the ramp via the `ramp:` label + `goto ramp;` (gcc 2.7.2 has no
//   cross-jumping). The position walk covers states 0,1,2,0x10; state 3 has its own y-only
//   walk. The view yaw is s16 at 0x48 (rcos/rsin read it with lh) and must be indexed
//   ([0]) through the u16 array extern at the top of the file — the bare name truncates.
// - The WorldMapScrollDelta typedef, the s16 alias for g_WorldMapViewRotationY and the
//   externs above this stub exist so the parked body below still compiles.
// ROUND 542 (this round) moved the tie: the field-direct store below replaced
// `nYaw = (...) & 0xFFFFFF; pPlayer->unk58 = nYaw;`, which is what made the two later ramp
// blocks' `sll/addu/and` chain tie in place; the residual is now the yaw shift's opcode
// alone (see above). Older measurements kept for the record: the in-place form
// `nDelta = (nDelta << 12) >> 3; pPlayer->unk58 = (pPlayer->unk58 + nDelta) & 0xFFFFFF;`
// -> 1672 / 97.81 (nDelta lands in a1, +1 insn); the swapped sum
// `(((nDelta << 12) >> 3) + pPlayer->unk58)` -> 1672 / 99.21; the pre-cdr body scored
// 99.76 with five instructions per ramp block (sll v0 fresh, load in v1).
// The +4 rodata pad that used to block this body is gone: config/world_map.yaml now has
// the [0x1064, .rodata, main/misc12_b] range this file was split into (misc12.c.o's rodata
// tiles to 0x15C, so this range starts at parity 4 and its five tables land at retail's
// 0x1064/0x1094/0x10C4/0x10F4/0x111C with no pad).
// PARKED 99.66%: 1668 bytes = retail's 0x684, 417 insns. Residual: one opcode per later
// ramp block - `srl` where retail has `sra` on the view yaw (bit-identical value).
#ifndef NON_MATCHING
INCLUDE_ASM("asm/world_map/nonmatchings/main/misc12_b", func_800914D0);
#else
s32 func_800914D0(s32 idx) {
    WorldMapPlayer *pPlayer;
    WorldMapScrollDelta delta;
    s16 nCommand;
    s16 nRotY;
    s32 nDelta;
    s32 nAbs;
    s32 nYaw;
    u16 nTurn;

    pPlayer = g_WorldMapSlots + idx;
    nCommand = pPlayer->command - 9;
    switch (nCommand) {
    case 0:
        pPlayer->command = 0;
        pPlayer->state = 2;
        pPlayer->unk50 = g_WorldMapPlayerAngle;
        nRotY = g_WorldMapViewRotationYAngle[0];
        pPlayer->unk58 = nRotY << 12;
        break;
    case 1:
        pPlayer->command = 0;
        pPlayer->state = 0;
        nRotY = g_WorldMapViewRotationYAngle[0];
        pPlayer->unk50 = nRotY;
        break;
    case 2:
    case 3:
    case 4:
    case 5:
        break;
    case 6:
        pPlayer->state = 0x10;
        pPlayer->command = 0;
        pPlayer->unk50 = 0x800;
        break;
    case 7:
        pPlayer->state = 0x10;
        pPlayer->command = 0;
        pPlayer->unk50 = 0xA00;
        break;
    case 8:
        pPlayer->state = 0x10;
        pPlayer->command = 0;
        pPlayer->unk50 = 0xC00;
        break;
    }
    switch (pPlayer->state) {
    case 0:
        nTurn = (g_WorldMapPad1Held >> 2) & 3;
        switch (nTurn) {
        case 1:
        case 3:
            pPlayer->state = 1;
            pPlayer->unk54 = -0x40;
            pPlayer->unk5C = (pPlayer->unk50 - 0x200) & 0xFFF;
            break;
        case 2:
            pPlayer->state = 1;
            pPlayer->unk54 = 0x40;
            pPlayer->unk5C = (pPlayer->unk50 + 0x200) & 0xFFF;
            break;
        }
    // States 0 and 1 both end by ramping the view yaw toward the slot's target yaw; the
    // label is the shared tail (retail has one copy of it, reached by a jump from state 1).
    ramp:
        nRotY = g_WorldMapViewRotationYAngle[0];
        if (nRotY != pPlayer->unk50) {
            nDelta = pPlayer->unk50 - nRotY;
            nAbs = __builtin_abs(nDelta);
            if (nAbs >= 0xC01) {
                if (nDelta < 0) {
                    nDelta += 0x1000;
                } else {
                    nDelta -= 0x1000;
                }
            }
            pPlayer->unk58 = (pPlayer->unk58 + ((nDelta << 12) >> 3)) & 0xFFFFFF;
            g_WorldMapViewRotationYAngle[0] = pPlayer->unk58 >> 12;
        } else {
            pPlayer->unk58 = nRotY << 12;
        }
        break;
    case 1:
        pPlayer->unk50 = (pPlayer->unk50 + pPlayer->unk54) & 0xFFF;
        if (pPlayer->unk50 == pPlayer->unk5C) {
            pPlayer->state = 0;
        }
        goto ramp;
    case 2:
        nDelta = g_WorldMapViewRotationYAngle[0];
        nDelta = pPlayer->unk50 - nDelta;
        nAbs = __builtin_abs(nDelta);
        if (nAbs >= 0x801) {
            if (nDelta < 0) {
                nDelta += 0x1000;
            } else {
                nDelta -= 0x1000;
            }
        }
        nAbs = __builtin_abs(nDelta);
        if (nAbs >= 0x181) {
            if (nDelta < 0) {
                nDelta = -0x180;
            } else {
                nDelta = 0x180;
            }
        }
        pPlayer->unk58 = (pPlayer->unk58 + ((nDelta << 12) >> 3)) & 0xFFFFFF;
        do {
        } while (0);
        nYaw = pPlayer->unk58;
        g_WorldMapViewRotationYAngle[0] = nYaw >> 12;
        if (((nYaw >> 12) == pPlayer->unk50) & (pPlayer->unk60 == 0)) {
            pPlayer->state = 3;
            WorldMapStartSlot(7, 0xB);
        }
        break;
    case 3:
    case 4:
    case 5:
    case 6:
    case 7:
    case 8:
    case 9:
    case 0xA:
    case 0xB:
    case 0xC:
    case 0xD:
    case 0xE:
    case 0xF:
        break;
    case 0x10:
        nDelta = g_WorldMapViewRotationYAngle[0];
        nDelta = pPlayer->unk50 - nDelta;
        nAbs = __builtin_abs(nDelta);
        if (nAbs >= 0x801) {
            if (nDelta < 0) {
                nDelta += 0x1000;
            } else {
                nDelta -= 0x1000;
            }
        }
        nAbs = __builtin_abs(nDelta);
        if (nAbs >= 0x181) {
            if (nDelta < 0) {
                nDelta = -0x180;
            } else {
                nDelta = 0x180;
            }
        }
        pPlayer->unk58 = (pPlayer->unk58 + ((nDelta << 12) >> 5)) & 0xFFFFFF;
        do {
        } while (0);
        nYaw = pPlayer->unk58;
        g_WorldMapViewRotationYAngle[0] = nYaw >> 12;
        if (((nYaw >> 12) == pPlayer->unk50) & (pPlayer->unk60 == 0)) {
            pPlayer->state = 3;
        }
        break;
    }
    switch (pPlayer->state) {
    case 0:
    case 1:
    case 2:
    case 0x10:
        if ((pPlayer->x != (s32)g_WorldMapScrollTargetX[0]) | (pPlayer->y != g_WorldMapScrollTargetY) |
            (pPlayer->z != g_WorldMapScrollTargetZ)) {
            delta.x = (s32)g_WorldMapScrollTargetX[0] - pPlayer->x;
            delta.y = g_WorldMapScrollTargetY - pPlayer->y;
            delta.z = g_WorldMapScrollTargetZ - pPlayer->z;
            WorldMapWrapDelta(&delta);
            delta.stepX = delta.x >> 3;
            delta.stepY = delta.y >> 3;
            delta.stepZ = delta.z >> 3;
            if ((__builtin_abs(delta.stepX) < WORLD_MAP_SCROLL_SNAP_STEP) & (__builtin_abs(delta.stepZ) < WORLD_MAP_SCROLL_SNAP_STEP)) {
                pPlayer->unk60 = 0;
                g_WorldMapScrollX[0] += delta.x;
                g_WorldMapScrollZ += delta.z;
                pPlayer->x = (s32)g_WorldMapScrollTargetX[0];
                do {
                } while (0);
                pPlayer->z = g_WorldMapScrollTargetZ;
            } else {
                pPlayer->unk60 = 1;
                pPlayer->x += delta.stepX;
                pPlayer->z += delta.stepZ;
                g_WorldMapScrollX[0] += delta.stepX;
                g_WorldMapScrollZ += delta.stepZ;
            }
            pPlayer->y += delta.stepY;
        }
        break;
    case 3:
        if ((pPlayer->x != (s32)g_WorldMapScrollTargetX[0]) | (pPlayer->y != g_WorldMapScrollTargetY) |
            (pPlayer->z != g_WorldMapScrollTargetZ)) {
            delta.x = (s32)g_WorldMapScrollTargetX[0] - pPlayer->x;
            delta.y = g_WorldMapScrollTargetY - pPlayer->y;
            delta.z = g_WorldMapScrollTargetZ - pPlayer->z;
            WorldMapWrapDelta(&delta);
            pPlayer->y += delta.y >> 4;
            g_WorldMapScrollX[0] += delta.x;
            g_WorldMapScrollZ += delta.z;
            pPlayer->x = (s32)g_WorldMapScrollTargetX[0];
            do {
            } while (0);
            pPlayer->z = g_WorldMapScrollTargetZ;
        }
        break;
    }
    WorldMapWrapPosition(&pPlayer->x);
    *(Quad *)&g_WorldMapCameraTarget = *(Quad *)&pPlayer->x;
    return 1;
}
#endif

s32 WorldMapModeInitActorAngleSets(s32 idx) {
    WorldMapPlayer *pPlayer;
    s32 nMode;

    pPlayer = g_WorldMapSlots + idx;
    nMode = g_WorldMapMode;
    switch (nMode) {
    case 1:
    case 2:
    case 3:
    case 4:
    case 5:
        pPlayer->unk50 = 3;
        g_WorldMapCameraHeight = 0x460000;
        g_WorldMapCameraRot = -0x260;
        pPlayer->unk64 = (s32)g_WorldMapCameraPathAnglesModes1To5;
        pPlayer->pCameraPathHeights = g_WorldMapCameraPathHeightsModes1To5;
        break;
    case 6:
        break;
    case 7:
        pPlayer->unk50 = 3;
        g_WorldMapCameraHeight = 0x280000;
        g_WorldMapCameraRot = -0x260;
        pPlayer->unk64 = (s32)g_WorldMapCameraPathAnglesMode7;
        pPlayer->pCameraPathHeights = g_WorldMapCameraPathHeightsMode7;
        break;
    }
    return 1;
}
// MATCHED (round 610): 992 bytes / 248 insns = retail's exact size. objdiff reads 99.92%
// because the g_WorldMapPathFrameCopy fields below are typed (SVECTOR .vy/.vz = the D_8009BD4A/D_8009BD4C
// addresses splat names), an addend-only relocation; diff_func prints MATCH.
// Three levers closed it, each measured from a 93.27 / 976 / 244 body:
// - the command-switch arms assign `command = 0` BEFORE the pCameraPathHeights store, which is
//   what cross-jumps the two arms' `sw v0,0x68(s0)` + `if (unk50 == 0)` tail into one copy
//   (the other order puts `sw v0,104(s0)` in the `j` delay slot and measures 94.64 at best).
// - the empty `do { } while (0);` between the unk58 and unk60 statements in state 0 (see the
//   comment there): retail's two load-delay nops in that tail are 3 of the 4 missing insns.
// - `u16 nRet` (not s32): the fourth missing instruction is retail's fresh `li v0,1` before
//   `sw v0,0x50(s0)` in the shared command tail. With an s32 nRet, gcc 2.7.2 substitutes the
//   register already holding that 1 (`sw s2,0x50(s0)`), which is a 988-byte body that cannot
//   link. Any 16-bit type for the result defeats the substitution; a permuter run found it.
// Field types the body proves: command/state/stateTimer s16, unk54/unk58/unk60 s32, the angle
// track at 0x64 s32 (cast at its two uses) and pCameraPathHeights s16*.
s32 WorldMapModeUpdateCameraPath(s32 idx) {
    WorldMapPlayer *pPlayer;
    s16 *pPath;
    s16 *pRot;
    s32 nPoint;
    s32 nDelta;
    s32 nStep;
    s32 nTarget;
    s32 nHeight;
    u16 nRet;

    nRet = 1;
    pPlayer = g_WorldMapSlots + idx;
    switch (pPlayer->command) {
    case 14:
        pPlayer->command = 0;
        pPlayer->state = 0;
        g_WorldMapRotationMatrixValid = 0;
        break;
    case 17:
        g_WorldMapCameraHeight = 0x400000;
        pPlayer->state = 3;
        pPlayer->command = 0;
        pPlayer->unk58 = -0x100;
        break;
    case 9:
        pPlayer->unk64 = (s32)g_WorldMapCameraPathAnglesMode7;
        pPlayer->command = 0;
        pPlayer->pCameraPathHeights = g_WorldMapCameraPathHeightsMode7;
        if (pPlayer->unk50 == 0) {
            pPlayer->unk50 = 1;
        }
        break;
    case 10:
        pPlayer->unk64 = (s32)g_WorldMapCameraPathAnglesModes1To5;
        pPlayer->command = 0;
        pPlayer->pCameraPathHeights = g_WorldMapCameraPathHeightsModes1To5;
        if (pPlayer->unk50 == 0) {
            pPlayer->unk50 = 1;
        }
        break;
    }
    pPath = (s16 *)pPlayer->unk64;
    switch (pPlayer->state) {
    case 0:
        nPoint = func_80091FF8(pPlayer->unk50, pPath, pPlayer->pCameraPathHeights);
        if (pPlayer->unk50 != nPoint) {
            pPlayer->state = 1;
            pPlayer->stateTimer = 0;
            pPlayer->unk50 = nPoint;
            pPlayer->unk54 = g_WorldMapPathPointHeights[nPoint];
            pPlayer->unk58 = pPath[pPlayer->unk50];
            // scheduling barrier: without it sched2 hoists the camera-angle load above the
            // pPath read and the body loses the two load-delay nops retail has.
            do {
            } while (0);
            pPlayer->unk60 = g_WorldMapCameraRot << 12;
        }
        WorldMapBuildPathFrame(&g_WorldMapPathFrame, &g_WorldMapCameraTarget, g_WorldMapCameraHeight, &g_WorldMapCameraRot);
        break;
    case 1:
        if (pPlayer->stateTimer >= 5) {
            nPoint = func_80091FF8(pPlayer->unk50, pPath, pPlayer->pCameraPathHeights);
            if (pPlayer->unk50 != nPoint) {
                pPlayer->unk50 = nPoint;
                pPlayer->unk54 = g_WorldMapPathPointHeights[nPoint];
                pPlayer->unk58 = pPath[pPlayer->unk50];
            }
            pPlayer->stateTimer = 0;
        }
        nTarget = pPlayer->unk54;
        nHeight = g_WorldMapCameraHeight;
        if (nTarget != nHeight) {
            nDelta = nTarget - nHeight;
            if (nDelta > 0) {
                if (nDelta > WORLD_MAP_CAMERA_RAMP_MAX) {
                    nDelta = WORLD_MAP_CAMERA_RAMP_MAX;
                }
                nStep = nDelta >> 3;
                if (nStep < WORLD_MAP_CAMERA_RAMP_ARRIVE) {
                    g_WorldMapCameraHeight = nTarget;
                } else {
                    g_WorldMapCameraHeight = nHeight + nStep;
                }
            } else {
                g_WorldMapCameraHeight = nHeight - 0x2000;
            }
        }
        if (pPlayer->unk58 != g_WorldMapCameraRot) {
            nDelta = (pPlayer->unk58 - g_WorldMapCameraRot) << 12;
            if (nDelta < 0) {
                pPlayer->unk60 += nDelta >> 5;
            } else if (pPlayer->unk50 == 0) {
                pPlayer->unk60 += 0xF32;
            } else {
                pPlayer->unk60 += 0x799;
            }
            g_WorldMapCameraRot = pPlayer->unk60 >> 12;
        }
        pRot = g_WorldMapCameraRotArr;
        if ((pPlayer->unk54 == g_WorldMapCameraHeight) & (pPlayer->unk58 == *pRot)) {
            pPlayer->state = 0;
        }
        WorldMapBuildPathFrame(&g_WorldMapPathFrame, &g_WorldMapCameraTarget, g_WorldMapCameraHeight, pRot);
        break;
    case 2:
        g_WorldMapPathFrameCopy.vx = 0;
        g_WorldMapPathFrameCopy.vz = 0;
        g_WorldMapPathFrameCopy.vy = g_WorldMapCameraTargetY >> 12;
        break;
    case 3:
        pRot = g_WorldMapCameraRotArr;
        if (pPlayer->unk58 != *pRot) {
            *pRot += 2;
        }
        WorldMapBuildPathFrame(&g_WorldMapPathFrame, &g_WorldMapCameraTarget, g_WorldMapCameraHeight, pRot);
        break;
    }
    pPlayer->stateTimer++;
    return nRet;
}






// best: 98.57%, 572 bytes / 143 insns = retail's exact size, 5 differing lines. ROUND 725
// CLOSED THE THREE-WAY CALLEE-SAVED ROTATION that rounds 476-663 parked as quotient-closed:
// the losing allocno (nX, which needs +3 refs to cross its floor_log2 step) buys them from a
// TWO-STATEMENT MASK SPLIT WITH BOTH MASKS APPLIED AFTER BOTH SUMS -
//   nX = g_WorldMapCameraTarget + ((g_WorldMapPathFrame - 0x180) << 12);
//   nY = g_WorldMapCameraTargetZ - ((D_8009BD44 + 0x180) << 12);
//   nX &= 0xFFF80000;
//   nY &= 0xFFF80000;
// 94.16 -> 98.57%, 63 -> 5 differing lines, same 572/143, retail's nX=s3 / nBest=s4 / i=s5.
// Applying only nX's mask in its own statement is the intermediate step (43 lines).
// The outer loop is a `while (i < 3)` with `i++; pIn++; pTrack++; pOfs++;` at the bottom; a
// `for (i = 0; i < 3; i++)` latch puts the i++ last instead of first and displaces three
// instructions (43 -> 5 lines).
// LEFT: ONE instruction displaced - retail's `move s4,zero` (the loop head's nBest = 0) sits
// after the WorldMapBuildPathFrame address setup and before the `*pIn` load; this body hoists
// it to the block top. Moving `nBest = 0;` below the `*pIn` store is byte-identical (re-measured
// this round). The other 2 differing lines, `addiu a3,s1,168` against retail's `addiu a3,s1,0`
// + R_MIPS_LO16 D_1F8000A8, link to the same bytes.
// History, do not re-try: the -da/-dl quotient arithmetic on the OLD body (nX 5 refs / 31 insns
// vs nBest 12 / 56 and i 10 / 86) is what made this look closed - the pseudo set was the
// problem, not the numbers. The do-while barrier was measured worse in all three placements
// (83.94 / 84.78 / 82.09) and try_flags gave cdk 81.45, -O3 compile-fails, -G0 92.80 on the old
// body, so the preset is right.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/world_map/nonmatchings/main/misc12_b", func_80091FF8);
#else
s32 func_80091FF8(s32 nLimit, u16 *pIn, s16 *pOfs) {
    s32 *pTrack;
    u8 *pScratch;
    s32 nBase;
    s32 nX;
    s32 nY;
    s32 nBest;
    s32 nZ;
    s32 i;
    s32 j;
    s32 k;

    u16 v = *(u16 *)&g_WorldMapViewRotationY;
    u16 a = *(u16 *)&g_WorldMapViewRotationZ;

    nBase = g_WorldMapScrollTargetY >> 12;
    *(u16 *)0x1F8000AA = v;
    *(u16 *)0x1F8000AC = a;
    pScratch = (u8 *)0x1F800000;
    pTrack = g_WorldMapPathPointHeights;
    i = 0;
    while (i < 3) {
        nBest = 0;
        *(u16 *)(pScratch + 0xA8) = *pIn;
        WorldMapBuildPathFrame(&g_WorldMapPathFrame, &g_WorldMapCameraTarget, *pTrack - (g_WorldMapProjectionDistance / 2 << 12), (u16 *)(pScratch + 0xA8));
        nX = g_WorldMapCameraTarget + ((g_WorldMapPathFrame - 0x180) << 12);
        nY = g_WorldMapCameraTargetZ - ((D_8009BD44 + 0x180) << 12);
        nX &= 0xFFF80000;
        nY &= 0xFFF80000;
        *(s32 *)(pScratch + 8) = nY;
        for (j = 0; j < 6; j++) {
            *(s32 *)pScratch = nX;
            for (k = 0; k < 6; k++) {
                WorldMapWrapPosition(pScratch);
                nZ = *(s8 *)WorldMapGetTileEntry(*(s32 *)pScratch, *(s32 *)(pScratch + 8));
                *(s32 *)(pScratch + 4) = nZ;
                if (nZ < nBest) {
                    nBest = nZ;
                }
                *(s32 *)pScratch += 0x80000;
            }
            *(s32 *)(pScratch + 8) += 0x80000;
        }
        if (*(s16 *)pOfs + nBase + 0x50 < (nBest << 3)) {
            break;
        }
        i++;
        pIn++;
        pTrack++;
        pOfs++;
    }
    if (i < nLimit) {
        s32 nDiff;
        s32 nDist = (nBest << 3) - 0x50;
        nDiff = ((s16 *)g_WorldMapCameraPathHeightsModes1To5)[nLimit] + nBase - nDist;
        if (nDiff < 0) {
            nDiff = -nDiff;
        }
        if (nDiff < 0x41) {
            i = nLimit;
        }
    }
    return i;
}
#endif










s32 WorldMapModeInitValue50(s32 idx) {
    WorldMapPlayer *pPlayer;
    s32 nMode;

    pPlayer = g_WorldMapSlots + idx;
    nMode = g_WorldMapMode;
    if (nMode > 0) {
        if (nMode < 6) {
            g_WorldMapFadeLevel = 0x8C;
        } else if (nMode < 8) {
            g_WorldMapFadeLevel = 0x78;
            pPlayer->state = 1;
        }
    }
    pPlayer->unk50 = g_WorldMapFadeLevel << 12;
    return 1;
}
s32 WorldMapModeUpdateValue50(s32 idx) {
    WorldMapPlayer *pPlayer;
    s32 nRet;

    pPlayer = g_WorldMapSlots + idx;
    nRet = 1;
    if (pPlayer->command == 9) {
        pPlayer->command = 0;
        pPlayer->state = 1;
    } else if (pPlayer->command == 0xA) {
        pPlayer->command = 0;
        pPlayer->state = 2;
    }
    switch (pPlayer->state) {
    case 0:
        nRet = 3;
        break;
    case 1:
        pPlayer->unk50 -= 0x1000;
        g_WorldMapFadeLevel = pPlayer->unk50 >> 12;
        if (g_WorldMapFadeLevel < 0x78) {
            g_WorldMapFadeLevel = 0x78;
            pPlayer->unk50 = 0x78000;
            pPlayer->state = 0;
        }
        break;
    case 2:
        pPlayer->unk50 += 0x1000;
        g_WorldMapFadeLevel = pPlayer->unk50 >> 12;
        if (g_WorldMapFadeLevel >= 0x8C) {
            g_WorldMapFadeLevel = 0x8C;
            pPlayer->unk50 = 0x8C000;
            pPlayer->state = 0;
        }
        break;
    }
    return nRet;
}
// The two fade-rectangle quads: prim 0 is the template this init fills in, prim 1
// its copy.  Retail reaches every field through its own absolute symbol, so the
// typed spelling below is reloc-only: objdiff reads 97.62% because the %lo addends
// differ, and check_bin world_map is the proof it links identically.
extern POLY_G4 g_WorldMapFadePrims[];
extern DR_TPAGE g_WorldMapFadeTpage;
extern s32 g_WorldMapTpageAbr;

s32 WorldMapModeInitFadeRect(s32 idx) {
    WorldMapPlayer *pPlayer;
    POLY_G4 *pG4;
    u_short nTpage;

    pPlayer = g_WorldMapSlots + idx;
    pPlayer->unk50 = 0xF8;
    nTpage = GetTPage(0, g_WorldMapTpageAbr, 0x380, 0x100);
    SetDrawTPage(&g_WorldMapFadeTpage, 1, 0, nTpage);
    pG4 = g_WorldMapFadePrims;
    setPolyG4(&g_WorldMapFadePrims[0]);
    // the original re-reads unk50 for all twelve colour bytes; volatile stops
    // gcc folding them into one load.
    pG4->r0 = *(volatile s32 *)&pPlayer->unk50;
    pG4->g0 = *(volatile s32 *)&pPlayer->unk50;
    pG4->b0 = *(volatile s32 *)&pPlayer->unk50;
    pG4->r1 = *(volatile s32 *)&pPlayer->unk50;
    pG4->g1 = *(volatile s32 *)&pPlayer->unk50;
    pG4->b1 = *(volatile s32 *)&pPlayer->unk50;
    pG4->r2 = *(volatile s32 *)&pPlayer->unk50;
    pG4->g2 = *(volatile s32 *)&pPlayer->unk50;
    pG4->b2 = *(volatile s32 *)&pPlayer->unk50;
    pG4->r3 = *(volatile s32 *)&pPlayer->unk50;
    pG4->g3 = *(volatile s32 *)&pPlayer->unk50;
    pG4->b3 = *(volatile s32 *)&pPlayer->unk50;
    SetSemiTrans(pG4, 1);
    pG4[1] = pG4[0];
    g_WorldMapFadePrims[0].x0 = 0;
    g_WorldMapFadePrims[0].y0 = 0;
    g_WorldMapFadePrims[0].x1 = 0x140;
    g_WorldMapFadePrims[0].y1 = 0;
    g_WorldMapFadePrims[0].x2 = 0;
    g_WorldMapFadePrims[0].y2 = 0xD8;
    g_WorldMapFadePrims[0].x3 = 0x140;
    g_WorldMapFadePrims[0].y3 = 0xD8;
    g_WorldMapFadePrims[1].x0 = 0;
    g_WorldMapFadePrims[1].y0 = 0;
    g_WorldMapFadePrims[1].x1 = 0x140;
    g_WorldMapFadePrims[1].y1 = 0;
    g_WorldMapFadePrims[1].x2 = 0;
    g_WorldMapFadePrims[1].y2 = 0xD8;
    g_WorldMapFadePrims[1].x3 = 0x140;
    g_WorldMapFadePrims[1].y3 = 0xD8;
    return 1;
}
// The frame render context g_WorldMapRenderContext points at (partial view: the head of
// the ordering table the fade primitives are linked into).
typedef struct {
    /* 0x00 */ u8 unk0[0x70];
    /* 0x70 */ u_long *pOt[2];
} WorldMapRenderContext; // partial view

extern WorldMapRenderContext *g_WorldMapRenderContext;
extern s32 g_WorldMapPrimPacketIndex;
extern s32 g_WorldMapDrawMode;
extern s32 g_WorldMapFadeActive;
// Address taken as array decay in WorldMapModeFadeRect (a pointer local keeps the address
// in a register; &global is folded to the %hi/%lo macro form).
extern DR_TPAGE g_WorldMapFadeTpageArr[] __asm__("g_WorldMapFadeTpage");

#define WORLD_MAP_FADE_RECT_TPAGE_X 0x380
#define WORLD_MAP_FADE_RECT_TPAGE_Y 0x100
#define WORLD_MAP_FADE_LEVEL_MAX 0xFF

// Fades the two fade-rectangle primitives in or out by one draw-mode step per frame:
// command 0xC fades the level down and 0xD fades it up, and the return value drops to 3
// once the fade has finished.  The primitives are re-linked into the ordering table
// every frame because the level is a Gouraud colour.
// best: 93.72% (objdiff), 1592 bytes / 398 insns against retail 1604 / 401, XenoWorldMap.
//    The whole structure is decoded and every relocation is right; what is left is gcc
//    allocation and delay-slot filling. (The twelve colour stores name
//    g_WorldMapFadePrims+4/+5/+6/+0xC.. where splat named D_8009CE70..D_8009CE8A; the
//    linked bytes are identical.)
//    Closed by the array-decay alias (round 474, +0.99 from 92.73 to 93.72 and -4 insns):
//    with `pTpage = &g_WorldMapFadeTpage` gcc re-forms the address inline for the first
//    store (`lui at`, then `lui/addiu` again for the second), one instruction over retail;
//    with `extern DR_TPAGE g_WorldMapFadeTpageArr[] __asm__("g_WorldMapFadeTpage");` and
//    `pTpage = g_WorldMapFadeTpageArr;` the address stays in a register as retail has it.
//    LEFT, each an allocator decision and none structural:
//    (1) the two addPrim masks land in $a1/$a2 where retail has $a2/$a3 (0xFF000000 in
//        $a1 against $a2, 0xFFFFFF in $a2 against $a3; retail keeps the render context in
//        $a1, we keep it in $t1). Moved by nothing measured: the misc13 tail shape
//        (pPrims/pPrim plus tag and primAddr locals for both pairs, 92.92), pPrim before
//        pCtx (identical), a pointer local for the constant address (folded), and a
//        POLY_G4-typed ctx->pOt[2] (same registers).
//    (2) the prim base lui/addiu is scheduled after the index math where retail does it
//        before the two global loads.
//    (3) retail leaves a nop in the load-delay slot of the second pOt[0] load of each pair
//        and we fill it with the tpage address: that is where the three missing
//        instructions are, so the size cannot come out at retail's 1604 while the
//        allocation differs.
//    (4) the tail: retail keeps the stateTimer value in $v0 (`lhu v0,34(s0) / nop /
//        addiu v0,v0,1 / sh v0`) and copies nRet into $v0 after it; we use $v1 and reorg
//        puts `move v0,s1` in the load delay slot.
//    ROUND 487: instruction-diffed both objects, and the whole 12-byte deficit is THREE
//    maspsx load-delay hazard `nop`s, one in each arm plus one in the tail. Each exists in
//    retail only because retail's loaded value lands in the register the next instruction
//    writes: the arm nop sits between `lw a0,112(a1)` (the OT node) and `lw v0,0(a0)`, so
//    the tpage address (retail: $a0, ours: $t0, a register the load is not using) can be
//    reorg-stolen into that gap on our side and not on retail's; the tail nop sits between
//    `lhu v0,34(s0)` and `addiu v0,v0,1`, where our load taking $v1 frees $v0 for the
//    `move v0,s1` return copy to take the gap. So (1) and (3) are ONE tie: the missing
//    instructions are a consequence of the register hand-out, not a separate residual, and
//    they cannot be added back by any statement.
//    Measured byte-identical this round on the same 93.72 / 1592 / 398 body: the
//    `pTpage = g_WorldMapFadeTpageArr;` statement moved above `pPrim = ...` in both arms,
//    the pTpage/pPrim declaration order swapped, and `pPlayer->stateTimer =
//    pPlayer->stateTimer + 1;` for `stateTimer++`. Preset screen: -O3 93.72 (identical),
//    gcc-2.7.2-cdk 82.71, gcc-2.6.0 compile-fails, so XenoWorldMap is right.
//    Trap: dropping the `pTpage = g_WorldMapFadeTpageArr;` assignment leaves pTpage
//    uninitialised (UB) and measures 93.90% at the same 1592 bytes - 0.18 higher than the
//    honest body. Re-measure after any edit that moves statements in this block.
//    FRAME: retail saves ra/s0/s1 in a 0xE0 frame and touches none of the 0xC0 below; the
//    unusedFrame local reproduces it (worth 0.02% and required for check_bin).
//    Reproduced exactly and load-bearing: the command switch lists 0xD before 0xC (an
//    if/else chain or the ascending order swaps the two arms), each of the twelve Gouraud
//    colour stores re-reads pPlayer->unk50 through a volatile s32 (a plain read folds to
//    one load), and the fade-done store g_WorldMapFadeActive = 0 is shared through a goto
//    (duplicating it in both arms emits it twice).
// best: 93.72% (objdiff), 1592 bytes / 398 insns against retail 1604 / 401, XenoWorldMap.
//   ROUND 496 RE-CONFIRMED the note below from a clean unpark: the parked body re-measures
//   93.72 / 1592 / 398 exactly. The 93.90% the round-474 note warns about is the UB body
//   (missing pTpage assignment), so 93.72 is the honest number and this is a park, not a
//   0.1% job.
//   Sharpened residual (round 496, instruction-diff of both objects): every one of the three
//   missing instructions is a tired load-delay nop, and all three come from ONE cause - the
//   addPrim block keeps 8 live values where retail keeps 6. Retail's pair uses only
//   v0,v1,a0,a1,a2,a3: pCtx in $a1, pPrim in the scratch $v1, the tpage address in $a0
//   (the very register that holds the loaded pOt), and the masks in $a2/$a3. Ours needs
//   a3 = pPrim, t0 = tpage address and t1 = pCtx on top of a1/a2 = masks, so
//   (a) in each arm the 'lui/addiu' of the tpage address fills the load-delay slot after
//   'lw a0,112(pCtx)' that retail must leave as a nop (retail's address register IS the
//   loaded one, so filling it would clobber the load), and
//   (b) in the tail the stateTimer temp lands in $v1, which frees $v0 for the 'move v0,s1'
//   return copy to take the 'lhu' delay slot where retail leaves its third nop.
//   So the size is a consequence of the register hand-out and cannot be added back by a
//   statement: any body that emits these 398 instructions ranks the two mask constants above
//   pCtx on refs x live_length (the masks span the 12 colour stores, pCtx spans only the two
//   addPrim pairs) and any body that ranks them the other way emits different instructions.
//   ROUND 496 permuter run (4 min, 1663 iterations): PERMUTER_BETTER base=4568 best=3093, and
//   its single edit - an empty 'do { } while (0);' before the state switch - compiles
//   BYTE-IDENTICALLY to this body in the real build (gcc deletes the label), so the
//   improvement is an artefact of its own text metric; nothing to port. Do not re-run it.
// best: 93.82% (objdiff, round 584), 1592 bytes / 398 insns / 297 differing lines
//   against retail 1604 / 401, XenoWorldMap.  Previous park (the explicit
//   setaddr pair) was 93.72 / 1592 / 309 - see the block above for the whole history.
//   ROUND 584 gained the 0.10 by spelling the two links with the SDK macro instead of
//   the hand-written masks: 'addPrim(pCtx->pOt[0], pPrim);' and
//   'addPrim(pCtx->pOt[0], pTpage);' (P_TAG's 24-bit bitfield addr emits retail's
//   lw/and/and/or/sw group).  Residual is unchanged and is the documented allocator tie:
//   retail keeps pCtx in $a1 and the masks in $a2/$a3 with pPrim in $v1, we keep the
//   0xFFFFFF mask in $a0, pPrim in $a3, pCtx in $t1 - and since pCtx in $t1 frees
//   the register retail's load-delay nop waits on, reorg fills that slot with the tpage
//   address: the 3 missing instructions are those 3 nops.
//   Also measured this round: the prim base pointer in a local
//   ('pPrims = g_WorldMapFadePrims; pPrim = &pPrims[idx];') scores 94.03% at 1584
//   bytes / 396 insns - a HIGHER percentage and a WORSE body, because the hoisted base
//   then survives the twelve colour stores and retail's per-store 'lui at,%hi' is lost
//   for the last one; 'g_WorldMapFadePrims + idx' instead of '&g_WorldMapFadePrims[idx]'
//   is byte-identical to this body.
// ROUND 629: best 95.64% / 1600 bytes / 400 insns against retail 1604 / 401, XenoWorldMap.
//   One instruction short, so it cannot link; this body is +1.82 over the round-584 park
//   (93.82 / 1592 / 398) on the same source structure.
//   WHAT CLOSED THE GAP: the second link takes the array decay straight into the macro -
//   'addPrim(pCtx->pOt[0], g_WorldMapFadeTpageArr);' - instead of keeping
//   'pTpage = g_WorldMapFadeTpageArr;' and passing the local. The address then has no
//   pseudo of its own, which gives back the group-2 load-delay nop and one more
//   instruction (1592 -> 1600). The pTpage local is now gone from the body.
//   THE ONE MISSING INSTRUCTION is in the shared tail, not in the addPrim block: retail is
//   'lhu v0,0x22(s0) / nop / addiu v0,v0,1 / sh v0,0x22(s0) / move v0,s1' (five), this body
//   gets $v1 for the stateTimer temp, so sched2 puts the 'move v0,s1' return copy into the
//   lhu load-delay slot (four). Retail's nop exists only because its temp IS $v0.
//   THE REST is one permuted hand-out, instruction for instruction identical (18 insns for
//   the prim base + index math + group 1 in both): retail keeps pCtx in $a1, the two P_TAG
//   masks in $a2/$a3 and pPrim in $v1, this body has the masks in $a1/$a2, pPrim in $a3 and
//   pCtx in $t0, so its prim-base 'lui/addiu' is scheduled after the index math instead of
//   in the twelfth store's slack.
//   Measured byte-identical to this body: pCtx and pPrim statement order both ways, pCtx/pPrim
//   declaration order both ways, 'stateTimer = stateTimer + 1'. Measured worse: both pointers
//   inlined (1592 / 398, 96.00 - a higher percentage at a size that cannot link), '&g_WorldMapFadeTpage'
//   as the macro argument (1600 / 92.85, lui-at form), pPrim inlined with the pTpage local kept
//   (1584 / 396), u16 nRet (1604 / 401 but it splits the 'li a3,0x100' the two command arms
//   share, so the size is right for the wrong reason), and dropping the unusedFrame local
//   (95.62, changes only the frame). Preset is right: gcc-2.7.2-cdk scores 82.76 here.
// ROUND 645: re-measured 95.64% / 1600 bytes / 400 insns (retail 1604 / 401, XenoWorldMap)
//   and tried the one barrier lever this residual could still answer to. Wrapping the
//   pCtx/pPrim + two addPrim statements of each arm in 'do { ... } while (0);' splits the
//   block and REMATERIALISES both P_TAG mask constants per arm: 94.73% / 1620 bytes / 405
//   insns, 290 differing lines. So the masks and the pCtx/prim-base hand-out are decided in
//   ONE block, as [a-mask-constant-and-a-load-register-mirror-inside-a-rotated-block-are-the-same-hand-out]
//   says for this unit's func_80091FF8 - do not barrier this body again. The residual is
//   retail's block order (prims base formed BEFORE the index load, so its la is in $v0, the
//   index in $a0, the math accumulates in $v1 = the prim pointer, and $a1 is free for pCtx)
//   against ours (index in $v1, ctx in $t0, math in $v0, prim pointer in a fresh $a3), which
//   is allocation, not statement order.
// ROUND 661 re-measured the documented body from a clean unpark: 95.64% / 1600 bytes / 400 insns against retail 1604 / 401 - the note is exact, so this stays a park. New measurements this round (both add knowledge, neither matches):
// - u16 nRet reaches retail's 1604 bytes / 401 insns but 95.35% and 290 differing lines: the tail is STILL 'lhu v1 / addu v0,s1 / addiu v1 / sh v1' (so u16 nRet does not touch the timer temp), and the 4th instruction comes from the addPrim block instead, which is why the size is right for the wrong reason. Reverted.
// - WHICH PASS DECIDES THE TAIL (cc1 -da -dl -dg dump of this unit, recipe in the park above): at .rtl the insn order is exactly retail's - lhu(807), SI add(809), HI trunc(811), sh(813), THEN the return copy(816), use(817), jump(818) - so the source's RTL is retail's and the 'copy before the addiu' order is made AFTER register allocation by the post-regalloc jump2 pass (it merges the block with the return label, moves the copy up and deletes the jump). The .lreg dump proves local-alloc allocated NOTHING in that tail block: pseudos 377/378/379 survive to global-alloc, which hands them $v1. So the residual is local-alloc declining this block, not the statement order - and no source spelling of the increment changes that, which is why every spelling above measured byte-identical.
// ROUND 689 re-measured the documented body from a clean unpark: 95.64% / 1600 bytes / 400 insns
//   against retail 1604 / 401, XenoWorldMap (the note below is exact), and CORRECTED its pass
//   attribution from a fresh -da -dl -dg dump of this unit (recipe below). The mover is sched1,
//   NOT the post-regalloc jump2:
//   - .rtl / .flow hold retail's order: 807 lhu -> 811 SI add -> 813 sh -> 816 the return copy
//     (813's next is 816; the copy is already in the same block as the store, no separate
//     return block for the timer path), then jump1 deletes the trailing jump and moves label 826 up;
//   - .sched (post-sched1) has the copy at position 2: 807 next=816, 816 next=811 - sched1 hoisted
//     the independent copy above the add. Everything downstream follows from there:
//   - .lreg (post-local-alloc, BEFORE global-alloc) therefore hands 377/379 $v1, because the copy
//     (set (reg/i:SI 2 v0) (reg/v:SI 77)) sits inside 377's live range 807..811, so $v0 is
//     unavailable; .greg dispositions read '371 in 2 373 in 3 377 in 3 379 in 3' and local-alloc
//     DID allocate this block (the round-661 note's 'local-alloc allocated nothing' is wrong);
//   - so the residual is sched1's priority for one independent insn, and no spelling of the
//     increment or of the return can reach it (every one tried measured byte-identical).
//   The remaining candidate axis is the RTL the scheduler is handed: if retail's tail block still
//   had the (use (reg/i:SI 2 v0)) inside it at sched1 time (ours is pushed out by jump1), the
//   copy would carry a successor priority. Measured this round, both 95.64 / 1600 / 400 /
//   271 differing lines (identical bytes, so reverted): 'pPlayer->stateTimer = (s32)pPlayer->stateTimer + 1;'
//   (95.64) and a three-statement s32 local read/inc/store (95.50, one extra SI pseudo).
// best: 95.64% (objdiff, round 689), 1600 bytes / 400 insns / 271 differing lines against
//   retail 1604 / 401. One instruction short, so it cannot link; park it.
// ROUND 733: THE TAIL RESIDUAL IS CLOSED - an empty 'do { } while (0);' between the stateTimer increment and 'return nRet;' splits the block, so sched1 can no longer hoist the independent return copy above the add, the lhu keeps $v0 and reorg is forced to leave retail's load-delay nop: the tail is now exactly retail's 'lhu v0,0x22(s0) / nop / addu v0,v0,1 / sh v0 / move v0,s1'. That is worth one instruction, so the body now measures retail's own 1604 bytes / 401 insns (the old park was 95.64 / 1600 / 400, one insn short and therefore unlinkable).
//   New best 96.25% / 1604 bytes / 401 insns / 244 differing lines: pCtx inlined straight into the two addPrim calls ('addPrim(g_WorldMapRenderContext->pOt[0], pPrim);') with pPrim kept as a local - the inlined spelling is what makes gcc load g_WorldMapRenderContext ONCE into a register, as retail does, while the pPrim local keeps the size at retail's 1604. Re-measured this round on the same new tail: the documented both-locals body is 96.08 / 1604 / 401 / 262, pCtx local with pPrim inlined is 96.45 / 1596 / 399 and both inlined is 96.56 / 1596 / 399 - the two 1596 shapes cannot link.
//   Residual is the documented addPrim live-count tie and nothing else: retail keeps pCtx in $a1, the 0xFF000000 mask in $a2, 0x00FF0000 in $a3 and the prim pointer in the scratch $v1 (its prim base is formed into $v0 BEFORE the index load, so the index math accumulates in $v1); ours keeps the 0xFF000000 mask in $a1, pCtx in $a2 and the prim pointer in $t0 because the la of g_WorldMapFadePrims lands in $v1. The 0x00FF0000 mask already matches in $a3.
//   Still load-bearing: the 0xE0 frame comes from the unusedFrame local, the twelve Gouraud stores re-read pPlayer->unk50 through a volatile s32, the command switch lists 0xD before 0xC, and the fade-done store is shared through the goto.
// ROUND 730 (re-park lane): re-measured the documented best from a clean unpark: 96.25% /
//   1604 bytes / 401 insns / 244 differing lines against retail 1604 / 401, XenoWorldMap, i.e.
//   retail's own size and one instruction count - the only unlinkable thing left is the bytes
//   inside the two addPrim groups, not a missing statement.
//   One new spelling tried and rejected this round: pPrim assigned ABOVE the twelve Gouraud
//   stores in each arm (retail sinks the prim base la to store 11 of 12, so la-vs-index-reload
//   order looked like a schedule tie) -> 93.37% / 1564 bytes / 391 insns: gcc CSEs the index
//   load with the first store's, so the group loses two instructions and the frame stays 0xE0.
//   The residual is unchanged and is the four-value caller-saved hand-out the rounds above
//   document: retail pCtx $a1 / mask 0xFF000000 $a2 / mask 0x00FFFFFF $a3 / pPrim $v1, ours
//   maskHi $a1 / pCtx $a2 / maskLo $a3 / pPrim $t0. No permuter run: 96.25 is below the 99%
//   gate, and rounds 487/500/584/629/645/661/689/733 already measured the barrier, the two
//   inline shapes, the base-pointer local and both statement and declaration orders.
// ROUND 741 (park lane) re-measured the documented body from a clean unpark: 96.25% / 1604 bytes /
//   401 insns / 244 differing lines - the note is exact, so this stays a park.
//   THE RESIDUAL IS A LOAD-CSE DIFFERENCE, which is why no statement shape moves it: retail's
//   prim block loads g_WorldMapPrimPacketIndex FRESH (`lui a0,%hi / lw a0` right after its
//   `lui v0,%hi(g_WorldMapFadePrims) / addiu`, index into $a0, math accumulating in $v1 = the prim
//   pointer), so its 13 index loads are all separate. Ours always merges the prim block's load
//   with the twelfth store's (`sll v0,v1,0x3 ...` off the store's $v1), which is what hands pPrim a
//   fresh $t0 instead of retail's $v1 and cascades into the $a1/$a2 mask hand-out. Two new
//   measurements this round, both worse and both on the same axis:
//   (a) pPrim above the twelve stores with an empty `do { } while (0);` between it and the store
//     group (the barrier does not stop the merge) -> 92.08% / 1572 / 393;
//   (b) the index read into an `s32` local at the arm head and used only for pPrim
//     (`nPacket = g_WorldMapPrimPacketIndex;` ... `pPrim = &g_WorldMapFadePrims[nPacket];`) ->
//     93.37% / 1564 / 391 (cc1 then CSEs five of the store loads with that local).
//   So the prim block's index reload is not reachable from any spelling that also keeps 1604
//   bytes: adding a local that survives the twelve volatile stores costs more loads than it buys.
//   UNTRIED LEAD for the next lane (needs report mode; could not be measured here because the
//   mandatory check_bin left the tree in matching mode): src/world_map/main/misc1.c round 628
//   solved the SAME missing-reload residual in the same unit with a volatile index read -
//   `nIdx = *(volatile s32 *)&g_WorldMapPrimPacketIndex;` gives retail one fresh load per use.
//   Here only the prim block's load needs to be fresh, so try
//   `pPrim = &g_WorldMapFadePrims[*(volatile s32 *)&g_WorldMapPrimPacketIndex];` in both arms and
//   check whether it lands the prim pointer in $v1 and pCtx back in $a1 at 1604 / 401. If it does
//   and it costs nothing, then find the shippable spelling; if it overshoots, that is the answer.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/world_map/nonmatchings/main/misc12_b", func_800925A0);
#else
s32 func_800925A0(s32 idx) {
    // retail's frame is 0xE0 with only ra/s0/s1 saved: it reserves 0xC0 of stack that no
    // instruction touches, which only an unused local reproduces.
    u8 unusedFrame[0xC0];
    WorldMapPlayer *pPlayer;
    WorldMapRenderContext *pCtx;
    POLY_G4 *pPrim;
    u_short nTpage;
    s32 nRet;

    pPlayer = g_WorldMapSlots + idx;
    nRet = 1;
    switch (pPlayer->command) {
    case 0xD:
        pPlayer->command = 0;
        pPlayer->state = 1;
        g_WorldMapFadeActive = 1;
        nTpage = GetTPage(0, g_WorldMapTpageAbr, WORLD_MAP_FADE_RECT_TPAGE_X, WORLD_MAP_FADE_RECT_TPAGE_Y);
        SetDrawTPage(&g_WorldMapFadeTpage, 1, 0, nTpage);
        break;
    case 0xC:
        pPlayer->command = 0;
        pPlayer->state = 0;
        g_WorldMapFadeActive = 1;
        nTpage = GetTPage(0, g_WorldMapTpageAbr, WORLD_MAP_FADE_RECT_TPAGE_X, WORLD_MAP_FADE_RECT_TPAGE_Y);
        SetDrawTPage(&g_WorldMapFadeTpage, 1, 0, nTpage);
        break;
    }
    switch (pPlayer->state) {
    case 0:
        g_WorldMapFadePrims[g_WorldMapPrimPacketIndex].r0 = *(volatile s32 *)&pPlayer->unk50;
        g_WorldMapFadePrims[g_WorldMapPrimPacketIndex].g0 = *(volatile s32 *)&pPlayer->unk50;
        g_WorldMapFadePrims[g_WorldMapPrimPacketIndex].b0 = *(volatile s32 *)&pPlayer->unk50;
        g_WorldMapFadePrims[g_WorldMapPrimPacketIndex].r1 = *(volatile s32 *)&pPlayer->unk50;
        g_WorldMapFadePrims[g_WorldMapPrimPacketIndex].g1 = *(volatile s32 *)&pPlayer->unk50;
        g_WorldMapFadePrims[g_WorldMapPrimPacketIndex].b1 = *(volatile s32 *)&pPlayer->unk50;
        g_WorldMapFadePrims[g_WorldMapPrimPacketIndex].r2 = *(volatile s32 *)&pPlayer->unk50;
        g_WorldMapFadePrims[g_WorldMapPrimPacketIndex].g2 = *(volatile s32 *)&pPlayer->unk50;
        g_WorldMapFadePrims[g_WorldMapPrimPacketIndex].b2 = *(volatile s32 *)&pPlayer->unk50;
        g_WorldMapFadePrims[g_WorldMapPrimPacketIndex].r3 = *(volatile s32 *)&pPlayer->unk50;
        g_WorldMapFadePrims[g_WorldMapPrimPacketIndex].g3 = *(volatile s32 *)&pPlayer->unk50;
        g_WorldMapFadePrims[g_WorldMapPrimPacketIndex].b3 = *(volatile s32 *)&pPlayer->unk50;
        pPrim = &g_WorldMapFadePrims[g_WorldMapPrimPacketIndex];
        addPrim(g_WorldMapRenderContext->pOt[0], pPrim);
        addPrim(g_WorldMapRenderContext->pOt[0], g_WorldMapFadeTpageArr);
        pPlayer->unk50 -= g_WorldMapDrawMode;
        if (pPlayer->unk50 < 0) {
            nRet = 3;
            pPlayer->unk50 = 0;
            goto fadeDone;
        }
        break;
    case 1:
        g_WorldMapFadePrims[g_WorldMapPrimPacketIndex].r0 = *(volatile s32 *)&pPlayer->unk50;
        g_WorldMapFadePrims[g_WorldMapPrimPacketIndex].g0 = *(volatile s32 *)&pPlayer->unk50;
        g_WorldMapFadePrims[g_WorldMapPrimPacketIndex].b0 = *(volatile s32 *)&pPlayer->unk50;
        g_WorldMapFadePrims[g_WorldMapPrimPacketIndex].r1 = *(volatile s32 *)&pPlayer->unk50;
        g_WorldMapFadePrims[g_WorldMapPrimPacketIndex].g1 = *(volatile s32 *)&pPlayer->unk50;
        g_WorldMapFadePrims[g_WorldMapPrimPacketIndex].b1 = *(volatile s32 *)&pPlayer->unk50;
        g_WorldMapFadePrims[g_WorldMapPrimPacketIndex].r2 = *(volatile s32 *)&pPlayer->unk50;
        g_WorldMapFadePrims[g_WorldMapPrimPacketIndex].g2 = *(volatile s32 *)&pPlayer->unk50;
        g_WorldMapFadePrims[g_WorldMapPrimPacketIndex].b2 = *(volatile s32 *)&pPlayer->unk50;
        g_WorldMapFadePrims[g_WorldMapPrimPacketIndex].r3 = *(volatile s32 *)&pPlayer->unk50;
        g_WorldMapFadePrims[g_WorldMapPrimPacketIndex].g3 = *(volatile s32 *)&pPlayer->unk50;
        g_WorldMapFadePrims[g_WorldMapPrimPacketIndex].b3 = *(volatile s32 *)&pPlayer->unk50;
        pPrim = &g_WorldMapFadePrims[g_WorldMapPrimPacketIndex];
        addPrim(g_WorldMapRenderContext->pOt[0], pPrim);
        addPrim(g_WorldMapRenderContext->pOt[0], g_WorldMapFadeTpageArr);
        pPlayer->unk50 += g_WorldMapDrawMode;
        if (pPlayer->unk50 >= WORLD_MAP_FADE_LEVEL_MAX) {
            pPlayer->unk50 = WORLD_MAP_FADE_LEVEL_MAX;
            goto fadeDone;
        }
        break;
    default:
        return nRet;
    }
    goto updateTimer;
fadeDone:
    g_WorldMapFadeActive = 0;
updateTimer:
    pPlayer->stateTimer++;
    do { } while (0);
    return nRet;
}
#endif















