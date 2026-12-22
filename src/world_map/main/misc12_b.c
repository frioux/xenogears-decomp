#include "common.h"
#include "main/game.h"
#include "psyq/libgpu.h"
#include "psyq/libgte.h"
#include "world_map/world_map.h"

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
    /* 0xA */ s16 padA;
    /* 0xC */ u16 value;
    /* 0xE */ s16 mode;
} WorldMapRect; // Size: 0x10


extern s32 WorldMapResolveStep(s32 *pPos, s32 *pRot, s32 *pOut, s32 nSpeed, s32 nMode);
extern void WorldMapSetSpriteSetParent(int, int);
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
extern u8 g_WorldMapZoneProximity;
extern WorldMapRect *g_WorldMapAreaRect;
extern u32 g_WorldMapZoneAreaRects[3];
extern u16 g_WorldMapPad1Held;
extern s32 g_WorldMapL2R2Pressed;
extern s32 g_WorldMapL2R2PressedLast;
extern s32 g_WorldMapL2R2PressEdge;
extern s32 g_WorldMapScreenCenterY;
extern s32 g_WorldMapMode;
extern s32 g_WorldMapPlayerRotation;
extern s32 g_WorldMapQueuedCharacterCount;
extern s32 WorldMapGetTilePlaneHeight(s32 x, s32 z);
extern s32 g_WorldMapCameraHeight;
extern s16 g_WorldMapPlayerAngle;
extern s16 g_WorldMapCameraPathAnglesModes1To5[];
extern s16 g_WorldMapCameraPathAnglesMode7[];
extern s16 g_WorldMapCameraPathHeightsModes1To5[];
extern s16 g_WorldMapCameraPathHeightsMode7[];
extern s32 g_WorldMapRotationMatrixValid;

typedef struct {
    /* 0x00 */ u8 pad0[0x4];
    /* 0x04 */ s16 command;
    /* 0x06 */ s16 targetSlot; // the slot index WorldMapStartSlot is called for
    /* 0x08 */ u8 pad8[0x10];
    /* 0x18 */ s32 (*pEnterHandler)(s32); // run once when the slot machine enters it; returns the next state
    /* 0x1C */ s32 (*pUpdateHandler)(s32); // run every frame; NULL while the slot is free
    /* 0x20 */ s16 state;
    /* 0x22 */ s16 stateTimer;
    /* 0x24 */ u16 hidden; // nonzero: the slot contributes no trail point
    /* 0x26 */ u8 pad26[0x2];
    /* 0x28 */ s32 x;
    /* 0x2C */ s32 y;
    /* 0x30 */ s32 z;
    /* 0x34 */ s32 w; // fourth word of the x/y/z vector, copied whole with it
    /* 0x38 */ u32 dirX;
    /* 0x3C */ u32 dirY;
    /* 0x40 */ u32 dirZ;
    /* 0x44 */ u32 pad44;
    /* 0x48 */ s16 angle;
    /* 0x4A */ s16 moveSpeed;
    /* 0x4C */ void *pSprite;
    /* 0x50 */ WorldMapSlotWork work;
    /* 0x78 */ s32 targetAngle;
    /* 0x7C */ s32 pathIndex;
} WorldMapPlayer; // Size: 0x80

typedef struct {
    /* 0x00 */ u16 hidden; // nonzero hides the entry: modes 4/5 set entries 1-3, modes 6/7 clear them
    /* 0x02 */ u8 pad2[0x6];
    /* 0x08 */ s32 pos[4];
    /* 0x18 */ u16 rotX;
    /* 0x1A */ u16 rotY;
    /* 0x1C */ u16 rotZ;
    /* 0x1E */ u8 pad1E[0x2];
    /* 0x20 */ MATRIX matrix;
    /* 0x40 */ u8 pad40[0x14];
} WorldMapRot; // Size: 0x54

typedef struct {
    /* 0x000 */ WorldMapRot entry[4];
} WorldMapSource; // Size: 0x150, the entry table at g_WorldMapGroups has stride 0x54

extern WorldMapPlayer *g_WorldMapSlots;
extern WorldMapSource *g_WorldMapGroups;

extern void WorldMapUpdateL2R2PressEdge(void);

s32 WorldMapUpdateSlotTurnAndAreaEntry(WorldMapPlayer *pPlayer) {
    switch (g_WorldMapPad1Held >> 12) {
    case 1:
        pPlayer->angle = g_WorldMapCameraRot->vy;
        break;
    case 2:
        pPlayer->angle = (g_WorldMapCameraRot->vy + WORLD_MAP_ANGLE_QUARTER_TURN) & WORLD_MAP_ANGLE_MASK;
        break;
    case 3:
        pPlayer->angle = (g_WorldMapCameraRot->vy + 0x200) & WORLD_MAP_ANGLE_MASK;
        break;
    case 4:
        pPlayer->angle = (g_WorldMapCameraRot->vy + WORLD_MAP_ANGLE_HALF_TURN) & WORLD_MAP_ANGLE_MASK;
        break;
    case 6:
        pPlayer->angle = (g_WorldMapCameraRot->vy + 0x600) & WORLD_MAP_ANGLE_MASK;
        break;
    case 8:
        pPlayer->angle = (g_WorldMapCameraRot->vy - WORLD_MAP_ANGLE_QUARTER_TURN) & WORLD_MAP_ANGLE_MASK;
        break;
    case 9:
        pPlayer->angle = (g_WorldMapCameraRot->vy - 0x200) & WORLD_MAP_ANGLE_MASK;
        break;
    case 12:
        pPlayer->angle = (g_WorldMapCameraRot->vy - 0x600) & WORLD_MAP_ANGLE_MASK;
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
        pPlayer->angle = g_WorldMapCameraRot->vy;
        break;
    case 2:
        pPlayer->angle = (g_WorldMapCameraRot->vy + WORLD_MAP_ANGLE_QUARTER_TURN) & WORLD_MAP_ANGLE_MASK;
        break;
    case 3:
        pPlayer->angle = (g_WorldMapCameraRot->vy + 0x200) & WORLD_MAP_ANGLE_MASK;
        break;
    case 4:
        pPlayer->angle = (g_WorldMapCameraRot->vy + WORLD_MAP_ANGLE_HALF_TURN) & WORLD_MAP_ANGLE_MASK;
        break;
    case 6:
        pPlayer->angle = (g_WorldMapCameraRot->vy + 0x600) & WORLD_MAP_ANGLE_MASK;
        break;
    case 8:
        pPlayer->angle = (g_WorldMapCameraRot->vy - WORLD_MAP_ANGLE_QUARTER_TURN) & WORLD_MAP_ANGLE_MASK;
        break;
    case 9:
        pPlayer->angle = (g_WorldMapCameraRot->vy - 0x200) & WORLD_MAP_ANGLE_MASK;
        break;
    case 12:
        pPlayer->angle = (g_WorldMapCameraRot->vy - 0x600) & WORLD_MAP_ANGLE_MASK;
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
        pPlayer->angle = g_WorldMapCameraRot->vy;
        break;
    case 2:
        pPlayer->angle = (g_WorldMapCameraRot->vy + WORLD_MAP_ANGLE_QUARTER_TURN) & WORLD_MAP_ANGLE_MASK;
        break;
    case 3:
        pPlayer->angle = (g_WorldMapCameraRot->vy + 0x200) & WORLD_MAP_ANGLE_MASK;
        break;
    case 4:
        pPlayer->angle = (g_WorldMapCameraRot->vy + WORLD_MAP_ANGLE_HALF_TURN) & WORLD_MAP_ANGLE_MASK;
        break;
    case 6:
        pPlayer->angle = (g_WorldMapCameraRot->vy + 0x600) & WORLD_MAP_ANGLE_MASK;
        break;
    case 8:
        pPlayer->angle = (g_WorldMapCameraRot->vy - WORLD_MAP_ANGLE_QUARTER_TURN) & WORLD_MAP_ANGLE_MASK;
        break;
    case 9:
        pPlayer->angle = (g_WorldMapCameraRot->vy - 0x200) & WORLD_MAP_ANGLE_MASK;
        break;
    case 12:
        pPlayer->angle = (g_WorldMapCameraRot->vy - 0x600) & WORLD_MAP_ANGLE_MASK;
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

// Mode 1's per-frame slot update: ramps the slot's yaw (heading, 12 fraction bits, with turnRate as
// its angular velocity) toward the pad direction, tilts the pitch, and rebuilds
// the slot's forward vector from both. turnState is the phase: 0 seeds the ramp, 1 runs it.
s32 WorldMapUpdateFlightControls(WorldMapPlayer *pPlayer) {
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
            nStep = __builtin_abs(g_WorldMapCameraRot->vz - nTurn) >> 4;
            nTol = 0x1000;
        }
        pRotZ = &g_WorldMapCameraRot->vz;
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
    pPlayer->angle = (pPlayer->work.vehicle.heading >> 12) & 0xFFF;
    g_WorldMapCameraRot->vy = pPlayer->angle;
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
        if (g_WorldMapPad1Held & 0x4000) {
            pPlayer->work.vehicle.pitchState = 2;
        }
        if (g_WorldMapPad1Held & 0x1000) {
            pPlayer->work.vehicle.pitchState = 3;
        }
        break;
    case 2:
        if (g_WorldMapPad1Held & 0x4000) {
            pPlayer->work.vehicle.pitch -= 0x4000;
            if (pPlayer->work.vehicle.pitch < -0x80000) {
                pPlayer->work.vehicle.pitch = -0x80000;
            }
        } else {
            pPlayer->work.vehicle.pitchState = 1;
        }
        break;
    case 3:
        if (g_WorldMapPad1Held & 0x1000) {
            pPlayer->work.vehicle.pitch += 0x4000;
            if (pPlayer->work.vehicle.pitch > 0x80000) {
                pPlayer->work.vehicle.pitch = 0x80000;
            }
        } else {
            pPlayer->work.vehicle.pitchState = 1;
        }
        break;
    }
    if (g_WorldMapPad1Held & 0x80) {
        if (g_WorldMapPad1Held & 0x2) {
            pPlayer->work.vehicle.speed -= 0x1000;
        } else {
            pPlayer->work.vehicle.speed += 0x1000;
        }
        if (g_WorldMapPad1Held & 0x80) {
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
    pRotY = &g_WorldMapCameraRot->vy;
    pPlayer->dirX = rcos(pRotY[0]);
    pPlayer->dirY = rcos(pPlayer->work.vehicle.pitch >> 12);
    pPlayer->dirZ = -rsin(pRotY[0]);
    VectorNormal((VECTOR *)&pPlayer->dirX, (VECTOR *)&pPlayer->dirX);
    if (g_WorldMapPad1Released & 0x20) {
        if (g_WorldMapAreaId != -1) {
            return 1;
        }
    }
    if (g_WorldMapPad1Released & 0x40) {
        if ((pPlayer->work.vehicle.speed == 0) & (g_WorldMapCameraRot->vz == 0)) {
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







// vy of g_WorldMapCameraRot seen as its own array: WorldMapModeInitFollowCamera needs
// retail's la of this address, which the member access does not give.
extern s16 g_WorldMapViewRotationY[];
s32 WorldMapModeInitFollowCamera(s32 idx) {
    WorldMapPlayer *pPlayer;
    s32 nMode;

    pPlayer = g_WorldMapSlots + idx;
    *(VECTOR *)&pPlayer->x = g_WorldMapScrollTarget;
    g_WorldMapCameraRot->vz = 0;
    g_WorldMapViewRotationY[0] = g_WorldMapPlayerAngle;
    pPlayer->work.follow.targetYaw = g_WorldMapPlayerAngle;
    pPlayer->work.follow.yaw = (s16)g_WorldMapViewRotationY[0] << 12;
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

extern void WorldMapWrapDelta(WorldMapScrollDelta *pDelta);
extern void WorldMapStartSlot(s32, s32);

#define WORLD_MAP_SCROLL_SNAP_STEP 64

s32 WorldMapUpdateFollowCamera(s32 idx) {
    WorldMapPlayer *pPlayer;
    WorldMapScrollDelta delta;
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
        nRotY = g_WorldMapCameraRot->vy;
        pPlayer->work.follow.yaw = nRotY << 12;
        break;
    case 1:
        pPlayer->command = 0;
        pPlayer->state = 0;
        nRotY = g_WorldMapCameraRot->vy;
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
        pPlayer->work.follow.targetYaw = 0x800;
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
            pPlayer->work.follow.orbitEndYaw = (pPlayer->work.follow.targetYaw - 0x200) & 0xFFF;
            break;
        case 2:
            pPlayer->state = 1;
            pPlayer->work.follow.orbitStep = 0x40;
            pPlayer->work.follow.orbitEndYaw = (pPlayer->work.follow.targetYaw + 0x200) & 0xFFF;
            break;
        }
    // States 0 and 1 both end by ramping the view yaw toward the slot's target yaw; the
    // label is the shared tail (retail has one copy of it, reached by a jump from state 1).
    ramp:
        nRotY = g_WorldMapCameraRot->vy;
        if (nRotY != pPlayer->work.follow.targetYaw) {
            nDelta = pPlayer->work.follow.targetYaw - nRotY;
            nAbs = __builtin_abs(nDelta);
            if (nAbs >= 0xC01) {
                if (nDelta < 0) {
                    nDelta += 0x1000;
                } else {
                    nDelta -= 0x1000;
                }
            }
            pPlayer->work.follow.yaw = (pPlayer->work.follow.yaw + ((nDelta << 12) >> 3)) & 0xFFFFFF;
            g_WorldMapCameraRot->vy = pPlayer->work.follow.yaw >> 12;
        } else {
            pPlayer->work.follow.yaw = nRotY << 12;
        }
        break;
    case 1:
        pPlayer->work.follow.targetYaw = (pPlayer->work.follow.targetYaw + pPlayer->work.follow.orbitStep) & 0xFFF;
        if (pPlayer->work.follow.targetYaw == pPlayer->work.follow.orbitEndYaw) {
            pPlayer->state = 0;
        }
        goto ramp;
    case 2:
        nDelta = g_WorldMapCameraRot->vy;
        nDelta = pPlayer->work.follow.targetYaw - nDelta;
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
        pPlayer->work.follow.yaw = (pPlayer->work.follow.yaw + ((nDelta << 12) >> 3)) & 0xFFFFFF;
        g_WorldMapCameraRot->vy = pPlayer->work.follow.yaw >> 12;
        if ((g_WorldMapCameraRot->vy == pPlayer->work.follow.targetYaw) & (pPlayer->work.follow.isScrolling == 0)) {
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
        nDelta = g_WorldMapCameraRot->vy;
        nDelta = pPlayer->work.follow.targetYaw - nDelta;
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
        pPlayer->work.follow.yaw = (pPlayer->work.follow.yaw + ((nDelta << 12) >> 5)) & 0xFFFFFF;
        g_WorldMapCameraRot->vy = pPlayer->work.follow.yaw >> 12;
        if ((g_WorldMapCameraRot->vy == pPlayer->work.follow.targetYaw) & (pPlayer->work.follow.isScrolling == 0)) {
            pPlayer->state = 3;
        }
        break;
    }
    switch (pPlayer->state) {
    case 0:
    case 1:
    case 2:
    case 0x10:
        if ((pPlayer->x != (s32)g_WorldMapScrollTarget.vx) | (pPlayer->y != g_WorldMapScrollTarget.vy) |
            (pPlayer->z != g_WorldMapScrollTarget.vz)) {
            delta.x = (s32)g_WorldMapScrollTarget.vx - pPlayer->x;
            delta.y = g_WorldMapScrollTarget.vy - pPlayer->y;
            delta.z = g_WorldMapScrollTarget.vz - pPlayer->z;
            WorldMapWrapDelta(&delta);
            delta.stepX = delta.x >> 3;
            delta.stepY = delta.y >> 3;
            delta.stepZ = delta.z >> 3;
            if ((__builtin_abs(delta.stepX) < WORLD_MAP_SCROLL_SNAP_STEP) & (__builtin_abs(delta.stepZ) < WORLD_MAP_SCROLL_SNAP_STEP)) {
                pPlayer->work.follow.isScrolling = 0;
                g_WorldMapScroll.vx += delta.x;
                g_WorldMapScroll.vz += delta.z;
                pPlayer->x = (s32)g_WorldMapScrollTarget.vx;
                pPlayer->z = g_WorldMapScrollTarget.vz;
            } else {
                pPlayer->work.follow.isScrolling = 1;
                pPlayer->x += delta.stepX;
                pPlayer->z += delta.stepZ;
                g_WorldMapScroll.vx += delta.stepX;
                g_WorldMapScroll.vz += delta.stepZ;
            }
            pPlayer->y += delta.stepY;
        }
        break;
    case 3:
        if ((pPlayer->x != (s32)g_WorldMapScrollTarget.vx) | (pPlayer->y != g_WorldMapScrollTarget.vy) |
            (pPlayer->z != g_WorldMapScrollTarget.vz)) {
            delta.x = (s32)g_WorldMapScrollTarget.vx - pPlayer->x;
            delta.y = g_WorldMapScrollTarget.vy - pPlayer->y;
            delta.z = g_WorldMapScrollTarget.vz - pPlayer->z;
            WorldMapWrapDelta(&delta);
            pPlayer->y += delta.y >> 4;
            g_WorldMapScroll.vx += delta.x;
            g_WorldMapScroll.vz += delta.z;
            pPlayer->x = (s32)g_WorldMapScrollTarget.vx;
            pPlayer->z = g_WorldMapScrollTarget.vz;
        }
        break;
    }
    WorldMapWrapPosition(&pPlayer->x);
    g_WorldMapCameraTarget = *(VECTOR *)&pPlayer->x;
    return 1;
}

s32 WorldMapModeInitCameraPath(s32 idx) {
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
        pPlayer->work.cameraPath.level = 3;
        g_WorldMapCameraHeight = 0x460000;
        g_WorldMapCameraRot->vx = -0x260;
        pPlayer->work.cameraPath.pAngles = g_WorldMapCameraPathAnglesModes1To5;
        pPlayer->work.cameraPath.pHeights = g_WorldMapCameraPathHeightsModes1To5;
        break;
    case 6:
        break;
    case 7:
        pPlayer->work.cameraPath.level = 3;
        g_WorldMapCameraHeight = 0x280000;
        g_WorldMapCameraRot->vx = -0x260;
        pPlayer->work.cameraPath.pAngles = g_WorldMapCameraPathAnglesMode7;
        pPlayer->work.cameraPath.pHeights = g_WorldMapCameraPathHeightsMode7;
        break;
    }
    return 1;
}

// The camera-path slot: the command selects the path tracks, the state ramps the camera height
// and yaw toward the current path point and rebuilds the path frame. The two command arms assign
// `command = 0` before the heights pointer so their tails merge, and the result is a u16.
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
            pPlayer->work.cameraPath.pitch = g_WorldMapCameraRot->vx << 12;
        }
        WorldMapBuildPathFrame(&g_WorldMapPathFrame, &g_WorldMapCameraTarget, g_WorldMapCameraHeight, g_WorldMapCameraRot);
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
        if (pPlayer->work.cameraPath.targetPitch != g_WorldMapCameraRot->vx) {
            nDelta = (pPlayer->work.cameraPath.targetPitch - g_WorldMapCameraRot->vx) << 12;
            if (nDelta < 0) {
                pPlayer->work.cameraPath.pitch += nDelta >> 5;
            } else if (pPlayer->work.cameraPath.level == 0) {
                pPlayer->work.cameraPath.pitch += 0xF32;
            } else {
                pPlayer->work.cameraPath.pitch += 0x799;
            }
            g_WorldMapCameraRot->vx = pPlayer->work.cameraPath.pitch >> 12;
        }
        pRot = g_WorldMapCameraRot;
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
        pRot = g_WorldMapCameraRot;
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

    u16 v = *(u16 *)&g_WorldMapCameraRot->vy;
    u16 a = *(u16 *)&g_WorldMapCameraRot->vz;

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










s32 WorldMapInitScreenCenterY(s32 idx) {
    WorldMapPlayer *pPlayer;
    s32 nMode;

    pPlayer = g_WorldMapSlots + idx;
    nMode = g_WorldMapMode;
    if (nMode > 0) {
        if (nMode < 6) {
            g_WorldMapScreenCenterY = 0x8C;
        } else if (nMode < 8) {
            g_WorldMapScreenCenterY = 0x78;
            pPlayer->state = 1;
        }
    }
    pPlayer->work.screen.centerY = g_WorldMapScreenCenterY << 12;
    return 1;
}
s32 WorldMapUpdateScreenCenterY(s32 idx) {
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
        pPlayer->work.screen.centerY -= 0x1000;
        g_WorldMapScreenCenterY = pPlayer->work.screen.centerY >> 12;
        if (g_WorldMapScreenCenterY < 0x78) {
            g_WorldMapScreenCenterY = 0x78;
            pPlayer->work.screen.centerY = 0x78000;
            pPlayer->state = 0;
        }
        break;
    case 2:
        pPlayer->work.screen.centerY += 0x1000;
        g_WorldMapScreenCenterY = pPlayer->work.screen.centerY >> 12;
        if (g_WorldMapScreenCenterY >= 0x8C) {
            g_WorldMapScreenCenterY = 0x8C;
            pPlayer->work.screen.centerY = 0x8C000;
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
    pPlayer->work.fade.level = 0xF8;
    nTpage = GetTPage(0, g_WorldMapTpageAbr, 0x380, 0x100);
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
    /* 0x00 */ u8 pad0[0x70];
    /* 0x70 */ u_long *pOt[2];
} WorldMapRenderContext; // partial view

extern WorldMapRenderContext *g_WorldMapRenderContext;
extern s32 g_WorldMapPrimPacketIndex;
extern s32 g_WorldMapFadeActive;
// Address taken as array decay in the fade-rect update (&symbol folds to the %hi/%lo macro
// form; the decayed array stays in a register).
extern DR_TPAGE g_WorldMapFadeTpageArr[] __asm__("g_WorldMapFadeTpage");

#define WORLD_MAP_FADE_RECT_TPAGE_X 0x380
#define WORLD_MAP_FADE_RECT_TPAGE_Y 0x100
#define WORLD_MAP_FADE_LEVEL_MAX 0xFF

// Fades the two fade-rectangle primitives in or out by one draw-mode step per frame:
// command 0xC fades the level down and 0xD fades it up, and the return value drops to 3
// once the fade has finished.  The primitives are re-linked into the ordering table
// every frame because the level is a Gouraud colour.
s32 WorldMapUpdateScreenFade(s32 idx) {
    WorldMapPlayer *pPlayer;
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
        setRGB0(&g_WorldMapFadePrims[g_WorldMapPrimPacketIndex], pPlayer->work.fade.level, pPlayer->work.fade.level, pPlayer->work.fade.level);
        setRGB1(&g_WorldMapFadePrims[g_WorldMapPrimPacketIndex], pPlayer->work.fade.level, pPlayer->work.fade.level, pPlayer->work.fade.level);
        setRGB2(&g_WorldMapFadePrims[g_WorldMapPrimPacketIndex], pPlayer->work.fade.level, pPlayer->work.fade.level, pPlayer->work.fade.level);
        setRGB3(&g_WorldMapFadePrims[g_WorldMapPrimPacketIndex], pPlayer->work.fade.level, pPlayer->work.fade.level, pPlayer->work.fade.level);
        addPrim(g_WorldMapRenderContext->pOt[0], &g_WorldMapFadePrims[g_WorldMapPrimPacketIndex]);
        addPrim(g_WorldMapRenderContext->pOt[0], g_WorldMapFadeTpageArr);
        pPlayer->work.fade.level -= g_WorldMapFadeStep;
        if (pPlayer->work.fade.level < 0) {
            nRet = 3;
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
        addPrim(g_WorldMapRenderContext->pOt[0], &g_WorldMapFadePrims[g_WorldMapPrimPacketIndex]);
        addPrim(g_WorldMapRenderContext->pOt[0], g_WorldMapFadeTpageArr);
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















