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

// Mode 1's per-frame slot update: ramps the slot's yaw (unk58, 12.12 fixed point, with unk5C as
// its angular velocity) toward the pad direction, tilts the pitch accumulator unk70, and rebuilds
// the slot's forward vector from both. unk64 is the phase: 0 seeds the ramp, 1 runs it.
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
            nStep = __builtin_abs(g_WorldMapViewRotationZ[0] - nTurn) >> 4;
            nTol = 0x1000;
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







s32 WorldMapModeInitSlotPositionAngle(s32 idx) {
    WorldMapPlayer *pPlayer;
    s32 nMode;

    pPlayer = g_WorldMapSlots + idx;
    *(Quad *)&pPlayer->x = *(Quad *)g_WorldMapScrollTargetX;
    g_WorldMapViewRotationZ[0] = 0;
    g_WorldMapViewRotationY[0] = g_WorldMapPlayerAngle;
    pPlayer->unk50 = g_WorldMapPlayerAngle;
    pPlayer->unk58 = (s16)g_WorldMapViewRotationY[0] << 12;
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

// Camera follow for the map view: the command picks a yaw ramp state (10, 11, 15-17) and the
// switches ramp the view yaw toward unk50, then walk the slot toward the scroll target.
// PARKED at 96.71% (objdiff), 1656 bytes vs retail 1668, XenoWorldMap. Best plausible body.
// Residual: (1) the two walk arms load g_WorldMapScrollTargetZ early, retail 'sw x / lui / lw / nop
// / sw z'; (2) both state-2 and state-0x10 yaw ramps fold differently and retail shifts with sra
// where this emits srl. Lead (probes, not used): an empty do{}while(0) between the x and z stores
// in both walk arms and one before each 'nYaw = pPlayer->unk58' gives 99.66% / 1668 bytes, leaving
// only the srl; a one-statement do-while macro around the unk58 ramp turns the srl into sra (at a
// different size). So retail's source has a block or loop boundary there, e.g. a multi-statement
// macro not yet found. A VECTOR view of the scroll target does not supply (1).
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
            pPlayer->unk60 = g_WorldMapCameraRotArr[0] << 12;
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






// Picks the camera path point: for each of the three points it builds the path frame, samples a
// 6x6 patch of tile heights around the camera position, and stops at the first point that clears
// them; the previous point nLimit is kept when its height is within 0x40.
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
        *(u16 *)(pScratch + 0xA8) = *pIn;
        WorldMapBuildPathFrame(&g_WorldMapPathFrame, &g_WorldMapCameraTarget, *pTrack - (g_WorldMapProjectionDistance / 2 << 12), (u16 *)(pScratch + 0xA8));
        nX = g_WorldMapCameraTarget + ((g_WorldMapPathFrame - 0x180) << 12);
        nY = g_WorldMapCameraTargetZ - ((D_8009BD44 + 0x180) << 12);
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
    setPolyG4(pG4);
    setRGB0(pG4, pPlayer->unk50, pPlayer->unk50, pPlayer->unk50);
    setRGB1(pG4, pPlayer->unk50, pPlayer->unk50, pPlayer->unk50);
    setRGB2(pG4, pPlayer->unk50, pPlayer->unk50, pPlayer->unk50);
    setRGB3(pG4, pPlayer->unk50, pPlayer->unk50, pPlayer->unk50);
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
s32 func_800925A0(s32 idx) {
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
        setRGB0(&g_WorldMapFadePrims[g_WorldMapPrimPacketIndex], pPlayer->unk50, pPlayer->unk50, pPlayer->unk50);
        setRGB1(&g_WorldMapFadePrims[g_WorldMapPrimPacketIndex], pPlayer->unk50, pPlayer->unk50, pPlayer->unk50);
        setRGB2(&g_WorldMapFadePrims[g_WorldMapPrimPacketIndex], pPlayer->unk50, pPlayer->unk50, pPlayer->unk50);
        setRGB3(&g_WorldMapFadePrims[g_WorldMapPrimPacketIndex], pPlayer->unk50, pPlayer->unk50, pPlayer->unk50);
        addPrim(g_WorldMapRenderContext->pOt[0], &g_WorldMapFadePrims[g_WorldMapPrimPacketIndex]);
        addPrim(g_WorldMapRenderContext->pOt[0], g_WorldMapFadeTpageArr);
        pPlayer->unk50 -= g_WorldMapDrawMode;
        if (pPlayer->unk50 < 0) {
            nRet = 3;
            pPlayer->unk50 = 0;
            g_WorldMapFadeActive = 0;
        }
        pPlayer->stateTimer++;
        break;
    case 1:
        setRGB0(&g_WorldMapFadePrims[g_WorldMapPrimPacketIndex], pPlayer->unk50, pPlayer->unk50, pPlayer->unk50);
        setRGB1(&g_WorldMapFadePrims[g_WorldMapPrimPacketIndex], pPlayer->unk50, pPlayer->unk50, pPlayer->unk50);
        setRGB2(&g_WorldMapFadePrims[g_WorldMapPrimPacketIndex], pPlayer->unk50, pPlayer->unk50, pPlayer->unk50);
        setRGB3(&g_WorldMapFadePrims[g_WorldMapPrimPacketIndex], pPlayer->unk50, pPlayer->unk50, pPlayer->unk50);
        addPrim(g_WorldMapRenderContext->pOt[0], &g_WorldMapFadePrims[g_WorldMapPrimPacketIndex]);
        addPrim(g_WorldMapRenderContext->pOt[0], g_WorldMapFadeTpageArr);
        pPlayer->unk50 += g_WorldMapDrawMode;
        if (pPlayer->unk50 >= WORLD_MAP_FADE_LEVEL_MAX) {
            pPlayer->unk50 = WORLD_MAP_FADE_LEVEL_MAX;
            g_WorldMapFadeActive = 0;
        }
        pPlayer->stateTimer++;
        break;
    }
    return nRet;
}















