#include "common.h"
#include "main/game.h"
#include "system/controller.h"
#include "psyq/libgpu.h"
#include "psyq/libgte.h"
#include "world_map/world_map.h"

// The camera-height ramp of the path modes clamps its per-frame step to these and snaps to
// the target once the step falls below the arrive value (WorldMapModeUpdateCameraPath state 1).
#define WORLD_MAP_CAMERA_RAMP_MAX 0x40000
#define WORLD_MAP_CAMERA_RAMP_ARRIVE 0x40

// the most the follow camera's yaw turns toward its target in one frame, before the ramp's
// own division
#define WORLD_MAP_CAMERA_YAW_STEP_MAX 0x180

// how far above the highest tile sampled a camera path point has to be
#define WORLD_MAP_CAMERA_CLEARANCE 0x50

s32 WorldMapUpdateSlotTurnAndAreaEntry(WorldMapSlot *pPlayer) {
    switch (g_WorldMapPad1Held >> 12) {
    case CTRL_BTN_UP >> 12:
        pPlayer->angle = g_WorldMapCameraRot.vy;
        break;
    case CTRL_BTN_RIGHT >> 12:
        pPlayer->angle = (g_WorldMapCameraRot.vy + WORLD_MAP_ANGLE_QUARTER_TURN) & WORLD_MAP_ANGLE_MASK;
        break;
    case (CTRL_BTN_UP | CTRL_BTN_RIGHT) >> 12:
        pPlayer->angle = (g_WorldMapCameraRot.vy + WORLD_MAP_ANGLE_EIGHTH_TURN) & WORLD_MAP_ANGLE_MASK;
        break;
    case CTRL_BTN_DOWN >> 12:
        pPlayer->angle = (g_WorldMapCameraRot.vy + WORLD_MAP_ANGLE_HALF_TURN) & WORLD_MAP_ANGLE_MASK;
        break;
    case (CTRL_BTN_RIGHT | CTRL_BTN_DOWN) >> 12:
        pPlayer->angle = (g_WorldMapCameraRot.vy + WORLD_MAP_ANGLE_THREE_EIGHTHS_TURN) & WORLD_MAP_ANGLE_MASK;
        break;
    case CTRL_BTN_LEFT >> 12:
        pPlayer->angle = (g_WorldMapCameraRot.vy - WORLD_MAP_ANGLE_QUARTER_TURN) & WORLD_MAP_ANGLE_MASK;
        break;
    case (CTRL_BTN_UP | CTRL_BTN_LEFT) >> 12:
        pPlayer->angle = (g_WorldMapCameraRot.vy - WORLD_MAP_ANGLE_EIGHTH_TURN) & WORLD_MAP_ANGLE_MASK;
        break;
    case (CTRL_BTN_DOWN | CTRL_BTN_LEFT) >> 12:
        pPlayer->angle = (g_WorldMapCameraRot.vy - WORLD_MAP_ANGLE_THREE_EIGHTHS_TURN) & WORLD_MAP_ANGLE_MASK;
        break;
    }
    if (g_WorldMapPad1Held & (CTRL_BTN_UP | CTRL_BTN_RIGHT | CTRL_BTN_DOWN | CTRL_BTN_LEFT)) {
        pPlayer->dir.vx = rcos(pPlayer->angle);
        pPlayer->dir.vz = -rsin(pPlayer->angle);
    }
    if (g_WorldMapPad1NewlyPressed & CTRL_BTN_CIRCLE) {
        if (g_WorldMapZoneProximity != 0) {
            return WORLD_MAP_INPUT_ENTER_ZONE;
        }
        if (g_WorldMapAreaId != WORLD_MAP_AREA_NONE) {
            return WORLD_MAP_INPUT_ENTER_AREA;
        }
    } else if (g_WorldMapAreaId != WORLD_MAP_AREA_NONE) {
        if (g_WorldMapAreaRect->mode == WORLD_MAP_AREA_RECT_MODE_AUTO_ENTER) {
            return WORLD_MAP_INPUT_ENTER_AREA;
        }
    }
    if (g_WorldMapPad1NewlyPressed & CTRL_BTN_TRIANGLE) {
        if ((g_WorldMapMode4AreaId == WORLD_MAP_AREA_NONE) && (g_WorldMapAreaId == g_WorldMapMode4AreaId)) {
            g_WorldMapMode4EntryTriggered = 1;
        }
    }
    WorldMapUpdateL2R2PressEdge();
    return 0;
}

s32 WorldMapUpdateSlotTurnAndZoneEntry(WorldMapSlot *pPlayer) {
    switch (g_WorldMapPad1Held >> 12) {
    case CTRL_BTN_UP >> 12:
        pPlayer->angle = g_WorldMapCameraRot.vy;
        break;
    case CTRL_BTN_RIGHT >> 12:
        pPlayer->angle = (g_WorldMapCameraRot.vy + WORLD_MAP_ANGLE_QUARTER_TURN) & WORLD_MAP_ANGLE_MASK;
        break;
    case (CTRL_BTN_UP | CTRL_BTN_RIGHT) >> 12:
        pPlayer->angle = (g_WorldMapCameraRot.vy + WORLD_MAP_ANGLE_EIGHTH_TURN) & WORLD_MAP_ANGLE_MASK;
        break;
    case CTRL_BTN_DOWN >> 12:
        pPlayer->angle = (g_WorldMapCameraRot.vy + WORLD_MAP_ANGLE_HALF_TURN) & WORLD_MAP_ANGLE_MASK;
        break;
    case (CTRL_BTN_RIGHT | CTRL_BTN_DOWN) >> 12:
        pPlayer->angle = (g_WorldMapCameraRot.vy + WORLD_MAP_ANGLE_THREE_EIGHTHS_TURN) & WORLD_MAP_ANGLE_MASK;
        break;
    case CTRL_BTN_LEFT >> 12:
        pPlayer->angle = (g_WorldMapCameraRot.vy - WORLD_MAP_ANGLE_QUARTER_TURN) & WORLD_MAP_ANGLE_MASK;
        break;
    case (CTRL_BTN_UP | CTRL_BTN_LEFT) >> 12:
        pPlayer->angle = (g_WorldMapCameraRot.vy - WORLD_MAP_ANGLE_EIGHTH_TURN) & WORLD_MAP_ANGLE_MASK;
        break;
    case (CTRL_BTN_DOWN | CTRL_BTN_LEFT) >> 12:
        pPlayer->angle = (g_WorldMapCameraRot.vy - WORLD_MAP_ANGLE_THREE_EIGHTHS_TURN) & WORLD_MAP_ANGLE_MASK;
        break;
    }
    if (g_WorldMapPad1Held & (CTRL_BTN_UP | CTRL_BTN_RIGHT | CTRL_BTN_DOWN | CTRL_BTN_LEFT)) {
        pPlayer->dir.vx = rcos(pPlayer->angle);
        pPlayer->dir.vz = -rsin(pPlayer->angle);
    }
    if (g_WorldMapPad1NewlyPressed & CTRL_BTN_CIRCLE) {
        if (g_WorldMapZoneProximity != 0) {
            return WORLD_MAP_INPUT_ENTER_ZONE;
        }
        if (g_WorldMapAreaId != WORLD_MAP_AREA_NONE) {
            return WORLD_MAP_INPUT_ENTER_AREA;
        }
    }
    if (g_WorldMapPad1NewlyPressed & CTRL_BTN_TRIANGLE) {
        if ((g_WorldMapMode4AreaId == WORLD_MAP_AREA_NONE) && (g_WorldMapAreaId == g_WorldMapMode4AreaId)) {
            g_WorldMapMode4EntryTriggered = 1;
        }
    }
    WorldMapUpdateL2R2PressEdge();
    return 0;
}

s32 WorldMapUpdateSlotTurnAndPressEntry(WorldMapSlot *pPlayer) {
    switch (g_WorldMapPad1Held >> 12) {
    case CTRL_BTN_UP >> 12:
        pPlayer->angle = g_WorldMapCameraRot.vy;
        break;
    case CTRL_BTN_RIGHT >> 12:
        pPlayer->angle = (g_WorldMapCameraRot.vy + WORLD_MAP_ANGLE_QUARTER_TURN) & WORLD_MAP_ANGLE_MASK;
        break;
    case (CTRL_BTN_UP | CTRL_BTN_RIGHT) >> 12:
        pPlayer->angle = (g_WorldMapCameraRot.vy + WORLD_MAP_ANGLE_EIGHTH_TURN) & WORLD_MAP_ANGLE_MASK;
        break;
    case CTRL_BTN_DOWN >> 12:
        pPlayer->angle = (g_WorldMapCameraRot.vy + WORLD_MAP_ANGLE_HALF_TURN) & WORLD_MAP_ANGLE_MASK;
        break;
    case (CTRL_BTN_RIGHT | CTRL_BTN_DOWN) >> 12:
        pPlayer->angle = (g_WorldMapCameraRot.vy + WORLD_MAP_ANGLE_THREE_EIGHTHS_TURN) & WORLD_MAP_ANGLE_MASK;
        break;
    case CTRL_BTN_LEFT >> 12:
        pPlayer->angle = (g_WorldMapCameraRot.vy - WORLD_MAP_ANGLE_QUARTER_TURN) & WORLD_MAP_ANGLE_MASK;
        break;
    case (CTRL_BTN_UP | CTRL_BTN_LEFT) >> 12:
        pPlayer->angle = (g_WorldMapCameraRot.vy - WORLD_MAP_ANGLE_EIGHTH_TURN) & WORLD_MAP_ANGLE_MASK;
        break;
    case (CTRL_BTN_DOWN | CTRL_BTN_LEFT) >> 12:
        pPlayer->angle = (g_WorldMapCameraRot.vy - WORLD_MAP_ANGLE_THREE_EIGHTHS_TURN) & WORLD_MAP_ANGLE_MASK;
        break;
    }
    if (g_WorldMapPad1Held & (CTRL_BTN_UP | CTRL_BTN_RIGHT | CTRL_BTN_DOWN | CTRL_BTN_LEFT)) {
        pPlayer->dir.vx = rcos(pPlayer->angle);
        pPlayer->dir.vz = -rsin(pPlayer->angle);
    }
    if (g_WorldMapPad1NewlyPressed & CTRL_BTN_CIRCLE) {
        if (g_WorldMapAreaId != WORLD_MAP_AREA_NONE) {
            return WORLD_MAP_INPUT_ENTER_AREA;
        }
    }
    if (g_WorldMapPad1NewlyPressed & CTRL_BTN_CROSS) {
        return WORLD_MAP_INPUT_CROSS;
    }
    if (g_WorldMapPad1NewlyPressed & CTRL_BTN_TRIANGLE) {
        if ((g_WorldMapMode4AreaId == WORLD_MAP_AREA_NONE) && (g_WorldMapAreaId == g_WorldMapMode4AreaId)) {
            g_WorldMapMode4EntryTriggered = 1;
        }
    }
    return 0;
}

// Mode 1's per-frame slot update: ramps the slot's yaw (heading, 12 fraction bits, with turnRate as
// its angular velocity) toward the pad direction, tilts the pitch, and rebuilds
// the slot's forward vector from both. turnState is the phase: 0 seeds the ramp, 1 runs it.
s32 WorldMapUpdateFlightControls(WorldMapSlot *pPlayer) {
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

    switch (pPlayer->work.vehicle.turnState) {
    case 0:
        pPlayer->work.vehicle.turnState = 1;
        pPlayer->work.vehicle.turnRate = 0;
        pPlayer->work.vehicle.heading = pPlayer->angle << 12;
        break;
    case 1:
        nVel = 0;
        nTurn = 0;
        nStep = 8;
        nTol = 0x1200;
        nPad = g_WorldMapPad1Held;
        if (nPad & CTRL_BTN_LEFT) {
            nTurn -= 0x60;
            nVel -= 0x10000;
        }
        if (nPad & CTRL_BTN_RIGHT) {
            nTurn += 0x60;
            nVel += 0x10000;
        }
        if (nPad & CTRL_BTN_L1) {
            nTurn -= 0x60;
            nVel -= 0x10000;
        }
        if (nPad & CTRL_BTN_R1) {
            nTurn += 0x60;
            nVel += 0x10000;
        }
        if (nPad & (CTRL_BTN_LEFT | CTRL_BTN_RIGHT | CTRL_BTN_L1 | CTRL_BTN_R1)) {
            nStep = __builtin_abs(g_WorldMapCameraRot.vz - nTurn) >> 4;
            nTol = 0x1000;
        }
        pRotZ = &g_WorldMapCameraRot.vz;
        nAngle = *pRotZ;
        if (nAngle != nTurn) {
            nDelta = nAngle - nTurn;
            nAbs = __builtin_abs(nDelta);
            if (nAbs < nStep) {
                nStep = nAbs;
            }
            *pRotZ = (nAngle < nTurn) ? (nAngle + nStep) : (nAngle - nStep);
        }
        if (pPlayer->work.vehicle.turnRate != nVel) {
            nDelta = pPlayer->work.vehicle.turnRate - nVel;
            nAbsVel = __builtin_abs(nDelta);
            if (nAbsVel < nTol) {
                nTol = nAbsVel;
            }
            if (pPlayer->work.vehicle.turnRate < nVel) {
                pPlayer->work.vehicle.turnRate += nTol;
            } else {
                pPlayer->work.vehicle.turnRate -= nTol;
            }
        }
        break;
    }
    pPlayer->work.vehicle.heading += pPlayer->work.vehicle.turnRate;
    pPlayer->angle = (pPlayer->work.vehicle.heading >> 12) & WORLD_MAP_ANGLE_MASK;
    g_WorldMapCameraRot.vy = pPlayer->angle;
    switch (pPlayer->work.vehicle.pitchState) {
    case 0:
        pPlayer->work.vehicle.pitchState = 1;
        pPlayer->work.vehicle.pitch = 0;
        break;
    case 1:
        if (pPlayer->work.vehicle.pitch != 0) {
            if (pPlayer->work.vehicle.pitch < 0) {
                pPlayer->work.vehicle.pitch += 0x2000;
            } else {
                pPlayer->work.vehicle.pitch -= 0x2000;
            }
        }
        if (g_WorldMapPad1Held & CTRL_BTN_DOWN) {
            pPlayer->work.vehicle.pitchState = 2;
        }
        if (g_WorldMapPad1Held & CTRL_BTN_UP) {
            pPlayer->work.vehicle.pitchState = 3;
        }
        break;
    case 2:
        if (g_WorldMapPad1Held & CTRL_BTN_DOWN) {
            pPlayer->work.vehicle.pitch -= 0x4000;
            if (pPlayer->work.vehicle.pitch < -0x80000) {
                pPlayer->work.vehicle.pitch = -0x80000;
            }
        } else {
            pPlayer->work.vehicle.pitchState = 1;
        }
        break;
    case 3:
        if (g_WorldMapPad1Held & CTRL_BTN_UP) {
            pPlayer->work.vehicle.pitch += 0x4000;
            if (pPlayer->work.vehicle.pitch > 0x80000) {
                pPlayer->work.vehicle.pitch = 0x80000;
            }
        } else {
            pPlayer->work.vehicle.pitchState = 1;
        }
        break;
    }
    if (g_WorldMapPad1Held & CTRL_BTN_SQUARE) {
        if (g_WorldMapPad1Held & CTRL_BTN_R2) {
            pPlayer->work.vehicle.speed -= 0x1000;
        } else {
            pPlayer->work.vehicle.speed += 0x1000;
        }
        if (g_WorldMapPad1Held & CTRL_BTN_SQUARE) {
            nLimit = -pPlayer->moveSpeed << 12;
            if (pPlayer->work.vehicle.speed < nLimit) {
                pPlayer->work.vehicle.speed = nLimit;
            }
            nRange = pPlayer->moveSpeed << 12;
            if (nRange < pPlayer->work.vehicle.speed) {
                pPlayer->work.vehicle.speed = nRange;
            }
        } else {
            goto decay;
        }
    } else {
    decay:
        if (pPlayer->work.vehicle.speed != 0) {
            if (pPlayer->work.vehicle.speed < 0) {
                pPlayer->work.vehicle.speed += 0x1000;
            } else {
                pPlayer->work.vehicle.speed -= 0x1000;
            }
        }
    }
    pRotY = &g_WorldMapCameraRot.vy;
    pPlayer->dir.vx = rcos(pRotY[0]);
    pPlayer->dir.vy = rcos(pPlayer->work.vehicle.pitch >> 12);
    pPlayer->dir.vz = -rsin(pRotY[0]);
    VectorNormal(&pPlayer->dir, &pPlayer->dir);
    if (g_WorldMapPad1NewlyPressed & CTRL_BTN_CIRCLE) {
        if (g_WorldMapAreaId != WORLD_MAP_AREA_NONE) {
            return WORLD_MAP_INPUT_ENTER_AREA;
        }
    }
    if (g_WorldMapPad1NewlyPressed & CTRL_BTN_CROSS) {
        if ((pPlayer->work.vehicle.speed == 0) & (g_WorldMapCameraRot.vz == 0)) {
            return WORLD_MAP_INPUT_CROSS;
        }
    }
    if (g_WorldMapPad1NewlyPressed & CTRL_BTN_TRIANGLE) {
        if ((g_WorldMapMode4AreaId == WORLD_MAP_AREA_NONE) && (g_WorldMapAreaId == g_WorldMapMode4AreaId)) {
            g_WorldMapMode4EntryTriggered = 1;
        }
    }
    return 0;
}

s32 WorldMapModeInitFollowCamera(s32 idx) {
    WorldMapSlot *pPlayer;
    s32 nMode;

    pPlayer = g_WorldMapSlots + idx;
    pPlayer->pos = g_WorldMapScrollTarget;
    g_WorldMapCameraRot.vy = g_WorldMapPlayerAngle;
    g_WorldMapCameraRot.vz = 0;
    pPlayer->work.follow.targetYaw = g_WorldMapPlayerAngle;
    pPlayer->work.follow.yaw = g_WorldMapCameraRot.vy << 12;
    nMode = g_WorldMapMode;
    if (nMode < WORLD_MAP_MODE_COUNT) {
        if (nMode >= 6) {
            pPlayer->state = 3;
        }
    }
    return WORLD_MAP_SLOT_STATE_UPDATE;
}

#define WORLD_MAP_SCROLL_SNAP_STEP 64

s32 WorldMapUpdateFollowCamera(s32 idx) {
    WorldMapSlot *pPlayer;
    VECTOR delta[2];
    s16 nCommand;
    s16 nRotY;
    s32 nDelta;
    s32 nAbs;
    u16 nTurn;

    pPlayer = g_WorldMapSlots + idx;
    nCommand = pPlayer->command - 9;
    switch (nCommand) {
    case 0:
        pPlayer->command = 0;
        pPlayer->state = 2;
        pPlayer->work.follow.targetYaw = g_WorldMapPlayerAngle;
        nRotY = g_WorldMapCameraRot.vy;
        pPlayer->work.follow.yaw = nRotY << 12;
        break;
    case 1:
        pPlayer->command = 0;
        pPlayer->state = 0;
        nRotY = g_WorldMapCameraRot.vy;
        pPlayer->work.follow.targetYaw = nRotY;
        break;
    case 2:
    case 3:
    case 4:
    case 5:
        break;
    case 6:
        pPlayer->state = 0x10;
        pPlayer->command = 0;
        pPlayer->work.follow.targetYaw = WORLD_MAP_ANGLE_HALF_TURN;
        break;
    case 7:
        pPlayer->state = 0x10;
        pPlayer->command = 0;
        pPlayer->work.follow.targetYaw = 0xA00;
        break;
    case 8:
        pPlayer->state = 0x10;
        pPlayer->command = 0;
        pPlayer->work.follow.targetYaw = 0xC00;
        break;
    }
    switch (pPlayer->state) {
    case 0:
        nTurn = (g_WorldMapPad1Held >> 2) & 3;
        switch (nTurn) {
        case 1:
        case 3:
            pPlayer->state = 1;
            pPlayer->work.follow.orbitStep = -0x40;
            pPlayer->work.follow.orbitEndYaw = (pPlayer->work.follow.targetYaw - WORLD_MAP_ANGLE_EIGHTH_TURN) & WORLD_MAP_ANGLE_MASK;
            break;
        case 2:
            pPlayer->state = 1;
            pPlayer->work.follow.orbitStep = 0x40;
            pPlayer->work.follow.orbitEndYaw = (pPlayer->work.follow.targetYaw + WORLD_MAP_ANGLE_EIGHTH_TURN) & WORLD_MAP_ANGLE_MASK;
            break;
        }
    // States 0 and 1 both end by ramping the view yaw toward the slot's target yaw; the
    // label is the shared tail (retail has one copy of it, reached by a jump from state 1).
    ramp:
        nRotY = g_WorldMapCameraRot.vy;
        if (nRotY != pPlayer->work.follow.targetYaw) {
            nDelta = pPlayer->work.follow.targetYaw - nRotY;
            nAbs = __builtin_abs(nDelta);
            if (nAbs >= 0xC01) {
                if (nDelta < 0) {
                    nDelta += WORLD_MAP_ANGLE_FULL_TURN;
                } else {
                    nDelta -= WORLD_MAP_ANGLE_FULL_TURN;
                }
            }
            pPlayer->work.follow.yaw = (pPlayer->work.follow.yaw + ((nDelta << 12) >> 3)) & 0xFFFFFF;
            g_WorldMapCameraRot.vy = pPlayer->work.follow.yaw >> 12;
        } else {
            pPlayer->work.follow.yaw = nRotY << 12;
        }
        break;
    case 1:
        pPlayer->work.follow.targetYaw = (pPlayer->work.follow.targetYaw + pPlayer->work.follow.orbitStep) & WORLD_MAP_ANGLE_MASK;
        if (pPlayer->work.follow.targetYaw == pPlayer->work.follow.orbitEndYaw) {
            pPlayer->state = 0;
        }
        goto ramp;
    case 2:
        nDelta = g_WorldMapCameraRot.vy;
        nDelta = pPlayer->work.follow.targetYaw - nDelta;
        nAbs = __builtin_abs(nDelta);
        if (nAbs >= WORLD_MAP_ANGLE_HALF_TURN_BOUND) {
            if (nDelta < 0) {
                nDelta += WORLD_MAP_ANGLE_FULL_TURN;
            } else {
                nDelta -= WORLD_MAP_ANGLE_FULL_TURN;
            }
        }
        nAbs = __builtin_abs(nDelta);
        if (nAbs >= WORLD_MAP_CAMERA_YAW_STEP_MAX + 1) {
            if (nDelta < 0) {
                nDelta = -WORLD_MAP_CAMERA_YAW_STEP_MAX;
            } else {
                nDelta = WORLD_MAP_CAMERA_YAW_STEP_MAX;
            }
        }
        pPlayer->work.follow.yaw = (pPlayer->work.follow.yaw + ((nDelta << 12) >> 3)) & 0xFFFFFF;
        g_WorldMapCameraRot.vy = pPlayer->work.follow.yaw >> 12;
        if ((g_WorldMapCameraRot.vy == pPlayer->work.follow.targetYaw) & (pPlayer->work.follow.isScrolling == 0)) {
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
        nDelta = g_WorldMapCameraRot.vy;
        nDelta = pPlayer->work.follow.targetYaw - nDelta;
        nAbs = __builtin_abs(nDelta);
        if (nAbs >= WORLD_MAP_ANGLE_HALF_TURN_BOUND) {
            if (nDelta < 0) {
                nDelta += WORLD_MAP_ANGLE_FULL_TURN;
            } else {
                nDelta -= WORLD_MAP_ANGLE_FULL_TURN;
            }
        }
        nAbs = __builtin_abs(nDelta);
        if (nAbs >= WORLD_MAP_CAMERA_YAW_STEP_MAX + 1) {
            if (nDelta < 0) {
                nDelta = -WORLD_MAP_CAMERA_YAW_STEP_MAX;
            } else {
                nDelta = WORLD_MAP_CAMERA_YAW_STEP_MAX;
            }
        }
        pPlayer->work.follow.yaw = (pPlayer->work.follow.yaw + ((nDelta << 12) >> 5)) & 0xFFFFFF;
        g_WorldMapCameraRot.vy = pPlayer->work.follow.yaw >> 12;
        if ((g_WorldMapCameraRot.vy == pPlayer->work.follow.targetYaw) & (pPlayer->work.follow.isScrolling == 0)) {
            pPlayer->state = 3;
        }
        break;
    }
    switch (pPlayer->state) {
    case 0:
    case 1:
    case 2:
    case 0x10:
        if ((pPlayer->pos.vx != (s32)g_WorldMapScrollTarget.vx) | (pPlayer->pos.vy != g_WorldMapScrollTarget.vy) |
            (pPlayer->pos.vz != g_WorldMapScrollTarget.vz)) {
            delta[0].vx = (s32)g_WorldMapScrollTarget.vx - pPlayer->pos.vx;
            delta[0].vy = g_WorldMapScrollTarget.vy - pPlayer->pos.vy;
            delta[0].vz = g_WorldMapScrollTarget.vz - pPlayer->pos.vz;
            WorldMapWrapDelta(delta);
            delta[1].vx = delta[0].vx >> 3;
            delta[1].vy = delta[0].vy >> 3;
            delta[1].vz = delta[0].vz >> 3;
            if ((__builtin_abs(delta[1].vx) < WORLD_MAP_SCROLL_SNAP_STEP) & (__builtin_abs(delta[1].vz) < WORLD_MAP_SCROLL_SNAP_STEP)) {
                pPlayer->work.follow.isScrolling = 0;
                g_WorldMapScroll.vx += delta[0].vx;
                g_WorldMapScroll.vz += delta[0].vz;
                pPlayer->pos.vx = (s32)g_WorldMapScrollTarget.vx;
                pPlayer->pos.vz = g_WorldMapScrollTarget.vz;
            } else {
                pPlayer->work.follow.isScrolling = 1;
                pPlayer->pos.vx += delta[1].vx;
                pPlayer->pos.vz += delta[1].vz;
                g_WorldMapScroll.vx += delta[1].vx;
                g_WorldMapScroll.vz += delta[1].vz;
            }
            pPlayer->pos.vy += delta[1].vy;
        }
        break;
    case 3:
        if ((pPlayer->pos.vx != (s32)g_WorldMapScrollTarget.vx) | (pPlayer->pos.vy != g_WorldMapScrollTarget.vy) |
            (pPlayer->pos.vz != g_WorldMapScrollTarget.vz)) {
            delta[0].vx = (s32)g_WorldMapScrollTarget.vx - pPlayer->pos.vx;
            delta[0].vy = g_WorldMapScrollTarget.vy - pPlayer->pos.vy;
            delta[0].vz = g_WorldMapScrollTarget.vz - pPlayer->pos.vz;
            WorldMapWrapDelta(delta);
            pPlayer->pos.vy += delta[0].vy >> 4;
            g_WorldMapScroll.vx += delta[0].vx;
            g_WorldMapScroll.vz += delta[0].vz;
            pPlayer->pos.vx = (s32)g_WorldMapScrollTarget.vx;
            pPlayer->pos.vz = g_WorldMapScrollTarget.vz;
        }
        break;
    }
    WorldMapWrapPosition(&pPlayer->pos);
    g_WorldMapCameraTarget = pPlayer->pos;
    return WORLD_MAP_SLOT_STATE_UPDATE;
}

s32 WorldMapModeInitCameraPath(s32 idx) {
    WorldMapSlot *pPlayer;
    s32 nMode;

    pPlayer = g_WorldMapSlots + idx;
    nMode = g_WorldMapMode;
    switch (nMode) {
    case 1:
    case 2:
    case 3:
    case 4:
    case 5:
        pPlayer->work.cameraPath.level = 3;
        g_WorldMapCameraHeight = 0x460000;
        g_WorldMapCameraRot.vx = -0x260;
        pPlayer->work.cameraPath.pAngles = g_WorldMapCameraPathAnglesModes1To5;
        pPlayer->work.cameraPath.pHeights = g_WorldMapCameraPathHeightsModes1To5;
        break;
    case 6:
        break;
    case 7:
        pPlayer->work.cameraPath.level = 3;
        g_WorldMapCameraHeight = 0x280000;
        g_WorldMapCameraRot.vx = -0x260;
        pPlayer->work.cameraPath.pAngles = g_WorldMapCameraPathAnglesMode7;
        pPlayer->work.cameraPath.pHeights = g_WorldMapCameraPathHeightsMode7;
        break;
    }
    return WORLD_MAP_SLOT_STATE_UPDATE;
}

// The camera-path slot: the command selects the path tracks, the state ramps the camera height
// and yaw toward the current path point and rebuilds the path frame. The two command arms assign
// `command = 0` before the heights pointer so their tails merge, and the result is a u16.
s32 WorldMapModeUpdateCameraPath(s32 idx) {
    WorldMapSlot *pPlayer;
    s16 *pPath;
    s16 *pRot;
    s32 nPoint;
    s32 nDelta;
    s32 nStep;
    s32 nTarget;
    s32 nHeight;
    u16 nRet;

    nRet = WORLD_MAP_SLOT_STATE_UPDATE;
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
        pPlayer->work.cameraPath.targetPitch = -0x100;
        break;
    case 9:
        pPlayer->work.cameraPath.pAngles = g_WorldMapCameraPathAnglesMode7;
        pPlayer->command = 0;
        pPlayer->work.cameraPath.pHeights = g_WorldMapCameraPathHeightsMode7;
        if (pPlayer->work.cameraPath.level == 0) {
            pPlayer->work.cameraPath.level = 1;
        }
        break;
    case 10:
        pPlayer->work.cameraPath.pAngles = g_WorldMapCameraPathAnglesModes1To5;
        pPlayer->command = 0;
        pPlayer->work.cameraPath.pHeights = g_WorldMapCameraPathHeightsModes1To5;
        if (pPlayer->work.cameraPath.level == 0) {
            pPlayer->work.cameraPath.level = 1;
        }
        break;
    }
    pPath = pPlayer->work.cameraPath.pAngles;
    switch (pPlayer->state) {
    case 0:
        nPoint = WorldMapSelectCameraHeightLevel(pPlayer->work.cameraPath.level, pPath, pPlayer->work.cameraPath.pHeights);
        if (pPlayer->work.cameraPath.level != nPoint) {
            pPlayer->state = 1;
            pPlayer->stateTimer = 0;
            pPlayer->work.cameraPath.level = nPoint;
            pPlayer->work.cameraPath.targetHeight = g_WorldMapPathPointHeights[nPoint];
            pPlayer->work.cameraPath.targetPitch = pPath[pPlayer->work.cameraPath.level];
            pPlayer->work.cameraPath.pitch = g_WorldMapCameraRot.vx << 12;
        }
        WorldMapBuildPathFrame(&g_WorldMapPathFrame, &g_WorldMapCameraTarget, g_WorldMapCameraHeight, &g_WorldMapCameraRot);
        break;
    case 1:
        if (pPlayer->stateTimer >= 5) {
            nPoint = WorldMapSelectCameraHeightLevel(pPlayer->work.cameraPath.level, pPath, pPlayer->work.cameraPath.pHeights);
            if (pPlayer->work.cameraPath.level != nPoint) {
                pPlayer->work.cameraPath.level = nPoint;
                pPlayer->work.cameraPath.targetHeight = g_WorldMapPathPointHeights[nPoint];
                pPlayer->work.cameraPath.targetPitch = pPath[pPlayer->work.cameraPath.level];
            }
            pPlayer->stateTimer = 0;
        }
        nTarget = pPlayer->work.cameraPath.targetHeight;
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
        if (pPlayer->work.cameraPath.targetPitch != g_WorldMapCameraRot.vx) {
            nDelta = (pPlayer->work.cameraPath.targetPitch - g_WorldMapCameraRot.vx) << 12;
            if (nDelta < 0) {
                pPlayer->work.cameraPath.pitch += nDelta >> 5;
            } else if (pPlayer->work.cameraPath.level == 0) {
                pPlayer->work.cameraPath.pitch += 0xF32;
            } else {
                pPlayer->work.cameraPath.pitch += 0x799;
            }
            g_WorldMapCameraRot.vx = pPlayer->work.cameraPath.pitch >> 12;
        }
        pRot = &g_WorldMapCameraRot;
        if ((pPlayer->work.cameraPath.targetHeight == g_WorldMapCameraHeight) & (pPlayer->work.cameraPath.targetPitch == *pRot)) {
            pPlayer->state = 0;
        }
        WorldMapBuildPathFrame(&g_WorldMapPathFrame, &g_WorldMapCameraTarget, g_WorldMapCameraHeight, pRot);
        break;
    case 2:
        g_WorldMapPathFrame.at.vx = 0;
        g_WorldMapPathFrame.at.vz = 0;
        g_WorldMapPathFrame.at.vy = g_WorldMapCameraTarget.vy >> 12;
        break;
    case 3:
        pRot = &g_WorldMapCameraRot;
        if (pPlayer->work.cameraPath.targetPitch != *pRot) {
            *pRot += 2;
        }
        WorldMapBuildPathFrame(&g_WorldMapPathFrame, &g_WorldMapCameraTarget, g_WorldMapCameraHeight, pRot);
        break;
    }
    pPlayer->stateTimer++;
    return nRet;
}

// Picks the camera path point: for each of the three points it builds the path frame, samples a
// 6x6 patch of tile heights around the camera position, and stops at the first point that clears
// them; the previous point nLimit is kept when its height is within 0x40.
s32 WorldMapSelectCameraHeightLevel(s32 nLimit, u16 *pIn, s16 *pOfs) {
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

    u16 v = *(u16 *)&g_WorldMapCameraRot.vy;
    u16 a = *(u16 *)&g_WorldMapCameraRot.vz;

    nBase = g_WorldMapScrollTarget.vy >> 12;
    *(u16 *)0x1F8000AA = v;
    *(u16 *)0x1F8000AC = a;
    pScratch = (u8 *)0x1F800000;
    pTrack = g_WorldMapPathPointHeights;
    i = 0;
    while (i < 3) {
        *(u16 *)(pScratch + 0xA8) = *pIn;
        WorldMapBuildPathFrame(&g_WorldMapPathFrame, &g_WorldMapCameraTarget, *pTrack - (g_WorldMapProjectionDistance / 2 << 12), (u16 *)(pScratch + 0xA8));
        nX = g_WorldMapCameraTarget.vx + ((g_WorldMapPathFrame.eye.vx - 0x180) << 12);
        nY = g_WorldMapCameraTarget.vz - ((g_WorldMapPathFrame.eye.vz + 0x180) << 12);
        nX &= 0xFFF80000;
        nY &= 0xFFF80000;
        *(s32 *)(pScratch + 8) = nY;
        for (nBest = 0, j = 0; j < 6; j++) {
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
        if (*(s16 *)pOfs + nBase + WORLD_MAP_CAMERA_CLEARANCE < (nBest << 3)) {
            break;
        }
        i++;
        pIn++;
        pTrack++;
        pOfs++;
    }
    if (i < nLimit) {
        s32 nDiff;
        s32 nDist = (nBest << 3) - WORLD_MAP_CAMERA_CLEARANCE;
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

s32 WorldMapInitScreenCenterY(s32 idx) {
    WorldMapSlot *pPlayer;
    s32 nMode;

    pPlayer = g_WorldMapSlots + idx;
    nMode = g_WorldMapMode;
    if (nMode > 0) {
        if (nMode < 6) {
            g_WorldMapScreenCenterY = WORLD_MAP_SCREEN_CENTER_Y_LOWERED;
        } else if (nMode < WORLD_MAP_MODE_COUNT) {
            g_WorldMapScreenCenterY = WORLD_MAP_SCREEN_CENTER_Y;
            pPlayer->state = 1;
        }
    }
    pPlayer->work.screen.centerY = g_WorldMapScreenCenterY << 12;
    return WORLD_MAP_SLOT_STATE_UPDATE;
}
s32 WorldMapUpdateScreenCenterY(s32 idx) {
    WorldMapSlot *pPlayer;
    s32 nRet;

    pPlayer = g_WorldMapSlots + idx;
    nRet = WORLD_MAP_SLOT_STATE_UPDATE;
    if (pPlayer->command == 9) {
        pPlayer->command = 0;
        pPlayer->state = 1;
    } else if (pPlayer->command == 0xA) {
        pPlayer->command = 0;
        pPlayer->state = 2;
    }
    switch (pPlayer->state) {
    case 0:
        nRet = WORLD_MAP_SLOT_STATE_IDLE;
        break;
    case 1:
        pPlayer->work.screen.centerY -= 0x1000;
        g_WorldMapScreenCenterY = pPlayer->work.screen.centerY >> 12;
        if (g_WorldMapScreenCenterY < WORLD_MAP_SCREEN_CENTER_Y) {
            g_WorldMapScreenCenterY = WORLD_MAP_SCREEN_CENTER_Y;
            pPlayer->work.screen.centerY = WORLD_MAP_SCREEN_CENTER_Y << 12;
            pPlayer->state = 0;
        }
        break;
    case 2:
        pPlayer->work.screen.centerY += 0x1000;
        g_WorldMapScreenCenterY = pPlayer->work.screen.centerY >> 12;
        if (g_WorldMapScreenCenterY >= WORLD_MAP_SCREEN_CENTER_Y_LOWERED) {
            g_WorldMapScreenCenterY = WORLD_MAP_SCREEN_CENTER_Y_LOWERED;
            pPlayer->work.screen.centerY = WORLD_MAP_SCREEN_CENTER_Y_LOWERED << 12;
            pPlayer->state = 0;
        }
        break;
    }
    return nRet;
}
// The two fade-rectangle quads: prim 0 is the template this init fills in, prim 1 its copy.
extern POLY_G4 g_WorldMapFadePrims[];
extern DR_TPAGE g_WorldMapFadeTpage;

s32 WorldMapModeInitFadeRect(s32 idx) {
    WorldMapSlot *pPlayer;
    POLY_G4 *pG4;
    u_short nTpage;

    pPlayer = g_WorldMapSlots + idx;
    pPlayer->work.fade.level = 0xF8;
    nTpage = GetTPage(0, g_WorldMapTpageAbr, WORLD_MAP_TEXTURE_VRAM_X, WORLD_MAP_TEXTURE_VRAM_Y);
    SetDrawTPage(&g_WorldMapFadeTpage, 1, 0, nTpage);
    pG4 = g_WorldMapFadePrims;
    setPolyG4(pG4);
    setRGB0(pG4, pPlayer->work.fade.level, pPlayer->work.fade.level, pPlayer->work.fade.level);
    setRGB1(pG4, pPlayer->work.fade.level, pPlayer->work.fade.level, pPlayer->work.fade.level);
    setRGB2(pG4, pPlayer->work.fade.level, pPlayer->work.fade.level, pPlayer->work.fade.level);
    setRGB3(pG4, pPlayer->work.fade.level, pPlayer->work.fade.level, pPlayer->work.fade.level);
    SetSemiTrans(pG4, 1);
    pG4[1] = pG4[0];
    g_WorldMapFadePrims[0].x0 = 0;
    g_WorldMapFadePrims[0].y0 = 0;
    g_WorldMapFadePrims[0].x1 = WORLD_MAP_SCREEN_WIDTH;
    g_WorldMapFadePrims[0].y1 = 0;
    g_WorldMapFadePrims[0].x2 = 0;
    g_WorldMapFadePrims[0].y2 = WORLD_MAP_SCREEN_HEIGHT;
    g_WorldMapFadePrims[0].x3 = WORLD_MAP_SCREEN_WIDTH;
    g_WorldMapFadePrims[0].y3 = WORLD_MAP_SCREEN_HEIGHT;
    g_WorldMapFadePrims[1].x0 = 0;
    g_WorldMapFadePrims[1].y0 = 0;
    g_WorldMapFadePrims[1].x1 = WORLD_MAP_SCREEN_WIDTH;
    g_WorldMapFadePrims[1].y1 = 0;
    g_WorldMapFadePrims[1].x2 = 0;
    g_WorldMapFadePrims[1].y2 = WORLD_MAP_SCREEN_HEIGHT;
    g_WorldMapFadePrims[1].x3 = WORLD_MAP_SCREEN_WIDTH;
    g_WorldMapFadePrims[1].y3 = WORLD_MAP_SCREEN_HEIGHT;
    return WORLD_MAP_SLOT_STATE_UPDATE;
}

#define WORLD_MAP_FADE_LEVEL_MAX 0xFF

// Fades the two fade-rectangle primitives in or out by one draw-mode step per frame:
// command 0xC fades the level down and 0xD fades it up, and the return value drops to 3
// once the fade has finished.  The primitives are re-linked into the ordering table
// every frame because the level is a Gouraud colour.
s32 WorldMapUpdateScreenFade(s32 idx) {
    WorldMapSlot *pPlayer;
    u_short nTpage;
    s32 nRet;

    pPlayer = g_WorldMapSlots + idx;
    nRet = WORLD_MAP_SLOT_STATE_UPDATE;
    switch (pPlayer->command) {
    case WORLD_MAP_FADE_COMMAND_OUT:
        pPlayer->command = 0;
        pPlayer->state = 1;
        g_WorldMapFadeActive = 1;
        nTpage = GetTPage(0, g_WorldMapTpageAbr, WORLD_MAP_TEXTURE_VRAM_X, WORLD_MAP_TEXTURE_VRAM_Y);
        SetDrawTPage(&g_WorldMapFadeTpage, 1, 0, nTpage);
        break;
    case WORLD_MAP_FADE_COMMAND_IN:
        pPlayer->command = 0;
        pPlayer->state = 0;
        g_WorldMapFadeActive = 1;
        nTpage = GetTPage(0, g_WorldMapTpageAbr, WORLD_MAP_TEXTURE_VRAM_X, WORLD_MAP_TEXTURE_VRAM_Y);
        SetDrawTPage(&g_WorldMapFadeTpage, 1, 0, nTpage);
        break;
    }
    switch (pPlayer->state) {
    case 0:
        setRGB0(&g_WorldMapFadePrims[g_WorldMapPrimPacketIndex], pPlayer->work.fade.level, pPlayer->work.fade.level, pPlayer->work.fade.level);
        setRGB1(&g_WorldMapFadePrims[g_WorldMapPrimPacketIndex], pPlayer->work.fade.level, pPlayer->work.fade.level, pPlayer->work.fade.level);
        setRGB2(&g_WorldMapFadePrims[g_WorldMapPrimPacketIndex], pPlayer->work.fade.level, pPlayer->work.fade.level, pPlayer->work.fade.level);
        setRGB3(&g_WorldMapFadePrims[g_WorldMapPrimPacketIndex], pPlayer->work.fade.level, pPlayer->work.fade.level, pPlayer->work.fade.level);
        addPrim(g_WorldMapRenderContext->pOt, &g_WorldMapFadePrims[g_WorldMapPrimPacketIndex]);
        addPrim(g_WorldMapRenderContext->pOt, &g_WorldMapFadeTpage);
        pPlayer->work.fade.level -= g_WorldMapFadeStep;
        if (pPlayer->work.fade.level < 0) {
            nRet = WORLD_MAP_SLOT_STATE_IDLE;
            pPlayer->work.fade.level = 0;
            g_WorldMapFadeActive = 0;
        }
        pPlayer->stateTimer++;
        break;
    case 1:
        setRGB0(&g_WorldMapFadePrims[g_WorldMapPrimPacketIndex], pPlayer->work.fade.level, pPlayer->work.fade.level, pPlayer->work.fade.level);
        setRGB1(&g_WorldMapFadePrims[g_WorldMapPrimPacketIndex], pPlayer->work.fade.level, pPlayer->work.fade.level, pPlayer->work.fade.level);
        setRGB2(&g_WorldMapFadePrims[g_WorldMapPrimPacketIndex], pPlayer->work.fade.level, pPlayer->work.fade.level, pPlayer->work.fade.level);
        setRGB3(&g_WorldMapFadePrims[g_WorldMapPrimPacketIndex], pPlayer->work.fade.level, pPlayer->work.fade.level, pPlayer->work.fade.level);
        addPrim(g_WorldMapRenderContext->pOt, &g_WorldMapFadePrims[g_WorldMapPrimPacketIndex]);
        addPrim(g_WorldMapRenderContext->pOt, &g_WorldMapFadeTpage);
        pPlayer->work.fade.level += g_WorldMapFadeStep;
        if (pPlayer->work.fade.level >= WORLD_MAP_FADE_LEVEL_MAX) {
            pPlayer->work.fade.level = WORLD_MAP_FADE_LEVEL_MAX;
            g_WorldMapFadeActive = 0;
        }
        pPlayer->stateTimer++;
        break;
    }
    return nRet;
}

