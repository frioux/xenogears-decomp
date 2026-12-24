#include "common.h"
#include "main/game.h"
#include "psyq/libgpu.h"
#include "psyq/libgte.h"
#include "system/controller.h"
#include "world_map/world_map.h"
#include "system/sound.h"
#include "system/kernel.h"

// an angle is a 4096-step turn counter. Owned by misc9.c (identical value); this unit does
// not include it. WorldMapFindStepDirection walks the whole turn in these steps looking for a
// facing the slot can step in.
#define WORLD_MAP_ANGLE_SEARCH_STEP 0x100

// the two ramp counters (rateA, rateB) (rateA, rateB) by this much per frame and stop at
// WORLD_MAP_ROT_RAMP_MAX; they are the per-frame steps added to the YXZ group rotation
#define WORLD_MAP_ROT_RAMP_STEP 4
#define WORLD_MAP_ROT_RAMP_MAX 0x80
// the slot command that starts the climb and the one that starts the fall, and the states
// the ramp runs through: rest -> rise (both counters climb) -> raised, rest <- fall <- raised
#define WORLD_MAP_ROT_RAMP_COMMAND_RAISE 9
#define WORLD_MAP_ROT_RAMP_COMMAND_LOWER 10
#define WORLD_MAP_ROT_RAMP_STATE_REST 0
#define WORLD_MAP_ROT_RAMP_STATE_RISE 1
#define WORLD_MAP_ROT_RAMP_STATE_FALL 2
#define WORLD_MAP_ROT_RAMP_STATE_RAISED 3

// how far a vehicle's angle may stray from the view's: steered by hand, and along a
// scripted route
#define WORLD_MAP_VEHICLE_TURN_MAX 0x80
#define WORLD_MAP_ROUTE_TURN_MAX 0x10
// a vehicle on the ground or the water rides this far past the surface height (+y is down)
#define WORLD_MAP_VEHICLE_SURFACE_OFFSET 0x18000
// how far ahead a vehicle looks for somewhere to let its riders off
#define WORLD_MAP_DISEMBARK_PROBE_STEP 0x68000

void WorldMapGetGameStatePosition(VECTOR *pOut) {
    pOut->vx = g_GameState.scriptPosX << 12;
    pOut->vy = g_GameState.scriptPosY << 12;
    pOut->vz = g_GameState.scriptPosZ << 12;
}

void WorldMapSetGameStatePosition(VECTOR *pIn) {
    g_GameState.scriptPosX = pIn->vx >> 12;
    g_GameState.scriptPosY = pIn->vy >> 12;
    g_GameState.scriptPosZ = pIn->vz >> 12;
}

void WorldMapSelectAreaRectByZone(void) {
    u16 nEntry;
    void *pRect;

    if (g_WorldMapZoneProximity == 0) {
        return;
    }
    switch (g_WorldMapZoneId) {
    case 0xF:
        nEntry = g_WorldMapZone15AreaId;
        pRect = g_WorldMapZoneAreaRects;
        break;
    case 0x10:
        nEntry = g_WorldMapZone16AreaId;
        pRect = g_WorldMapZone16AreaRect;
        break;
    default:
        return;
    }
    g_WorldMapAreaRect = pRect;
    g_WorldMapAreaId = nEntry;
}
s32 WorldMapFindStepDirection(VECTOR *pPos, VECTOR *pDir, s32 nSpeed) {
    s32 nAngle;
    VECTOR out;
    VECTOR rot;

    for (nAngle = 0; nAngle < WORLD_MAP_ANGLE_FULL_TURN; nAngle += WORLD_MAP_ANGLE_SEARCH_STEP) {
        rot.vx = rcos(nAngle);
        rot.vz = -rsin(nAngle);
        if (WorldMapResolveStep(pPos, &rot, &out, nSpeed, 2) == 1) {
            return nAngle;
        }
    }
    return -1;
}

// Places the party slot at the saved position when the map is entered and picks its first state.
s32 WorldMapInitVehicle(s32 idx) {
    WorldMapSlot *pPlayer;
    u16 *pScratchPos;
    s32 nRet;
    u16 nAngle;
    s32 nY;
    s32 nQueued;
    s32 nRotation;
    pPlayer = g_WorldMapSlots + idx;
    pPlayer->hidden = 0;
    WorldMapGetGameStatePosition(&pPlayer->pos);
    nRet = WORLD_MAP_SLOT_STATE_UPDATE;
    pPlayer->angle = g_GameState.scriptAngle;
    pPlayer->dir.vz = 0;
    pPlayer->dir.vy = 0;
    pPlayer->dir.vx = 0;
    pPlayer->work.vehicle.turnState = 0;
    pPlayer->work.vehicle.speed = 0;
    pPlayer->work.vehicle.boardCount = 0;
    pPlayer->work.vehicle.targetY = 0xFFD80000;
    pPlayer->work.vehicle.pitch = 0;
    pPlayer->work.vehicle.pitchState = 0;
    pScratchPos = (u16 *)0x1F800000;
    switch (g_GameState.worldMapState & WORLD_MAP_STATE_VEHICLE_MASK) {
    case 0:
        nRet = WORLD_MAP_SLOT_STATE_IDLE;
        break;
    case 1:
    case 2:
        pPlayer->moveSpeed = 0xC;
        break;
    case 3:
    case 4:
        pPlayer->moveSpeed = 0x20;
        break;
    }
    switch (g_WorldMapMode) {
    case 1:
        pPlayer->pos.vy = WorldMapGetTilePlaneHeight(pPlayer->pos.vx, pPlayer->pos.vz);
        break;
    case 2:
    case 3:
        pPlayer->state = 1;
        pPlayer->pos.vy = WorldMapGetTilePlaneHeight(pPlayer->pos.vx, pPlayer->pos.vz);
        break;
    case 4:
    case 5:
        pPlayer->state = 3;
        pPlayer->pos.vx = g_WorldMapPlayerPosition.vx;
        pPlayer->pos.vz = g_WorldMapPlayerPosition.vz;
        pPlayer->pos.vy = WorldMapGetTilePlaneHeight(pPlayer->pos.vx, pPlayer->pos.vz) + 0xFFFC0000;
        pPlayer->angle = g_WorldMapPlayerRotation;
        pPlayer->work.vehicle.boardCount = g_WorldMapQueuedCharacterCount;
        g_WorldMapScrollTarget = pPlayer->pos;
        nAngle = pPlayer->angle;
        g_WorldMapGroups[3].hidden = 1;
        g_WorldMapGroups[2].hidden = 1;
        g_WorldMapGroups[1].hidden = 1;
        g_WorldMapPlayerAngle = nAngle;
        break;
    case 7:
        pPlayer->state = 2;
        pPlayer->pos.vx = g_WorldMapPlayerPosition.vx;
        nRotation = g_WorldMapPlayerRotation;
        pPlayer->pos.vz = g_WorldMapPlayerPosition.vz;
        nY = g_WorldMapPlayerPosition.vy;
        nQueued = g_WorldMapQueuedCharacterCount;
        pPlayer->angle = nRotation;
        pPlayer->work.vehicle.boardCount = nQueued;
        pPlayer->pos.vy = nY;
        g_WorldMapScrollTarget = pPlayer->pos;
        g_WorldMapPlayerAngle = pPlayer->angle;
        break;
    }
    g_WorldMapGroups[0].pos = pPlayer->pos;
    g_WorldMapGroups[0].hidden = pPlayer->hidden;
    pScratchPos[0x50] = -(pPlayer->work.vehicle.pitch >> 12);
    pScratchPos[0x51] = pPlayer->angle;
    pScratchPos[0x52] = g_WorldMapCameraRot.vz;
    RotMatrixYXZ((SVECTOR *)&pScratchPos[0x50], &g_WorldMapGroups[0].mat);
    RotMatrixYXZ((SVECTOR *)&pScratchPos[0x50], &g_WorldMapGroups[1].mat);
    WorldMapSetGameStatePosition(&pPlayer->pos);
    g_GameState.scriptAngle = pPlayer->angle;
    switch (g_WorldMapSceneId) {
    case 2:
        pPlayer->state = 0x24;
        break;
    case 3:
        pPlayer->state = 0x28;
        pPlayer->last.routePoint = 0;
        break;
    case 4:
        pPlayer->state = 0x30;
        pPlayer->last.routePoint = 0;
        break;
    case 5:
        pPlayer->state = 0x34;
        pPlayer->last.routePoint = 0;
        break;
    }
    return nRet;
}

s32 WorldMapModeInitVehicle(s32 idx) {
    WorldMapSlot *pPlayer;
    u16 *pScratchPos;
    s32 nRet;

    pPlayer = g_WorldMapSlots + idx;
    g_WorldMapGroups[0].pos = pPlayer->pos;
    g_WorldMapGroups[0].hidden = pPlayer->hidden;
    nRet = WORLD_MAP_SLOT_STATE_UPDATE;
    pScratchPos = (u16 *)0x1F800000;
    if ((g_GameState.worldMapState & WORLD_MAP_STATE_VEHICLE_MASK) == 0) {
        nRet = WORLD_MAP_SLOT_STATE_IDLE;
    }
    switch (g_WorldMapMode) {
    case 1:
        pPlayer->pos.vy = WorldMapGetTilePlaneHeight(pPlayer->pos.vx, pPlayer->pos.vz);
        break;
    case 2:
    case 3:
        pPlayer->state = 1;
        pPlayer->pos.vy = WorldMapGetTilePlaneHeight(pPlayer->pos.vx, pPlayer->pos.vz);
        break;
    case 4:
    case 5:
        g_WorldMapGroups[3].hidden = 1;
        g_WorldMapGroups[2].hidden = 1;
        g_WorldMapGroups[1].hidden = 1;
        break;
    case 6:
    case 7:
        g_WorldMapGroups[3].hidden = 0;
        g_WorldMapGroups[2].hidden = 0;
        g_WorldMapGroups[1].hidden = 0;
        break;
    }
    pScratchPos[0x50] = -(pPlayer->work.vehicle.pitch >> 12);
    pScratchPos[0x51] = pPlayer->angle;
    pScratchPos[0x52] = g_WorldMapCameraRot.vz;
    RotMatrixYXZ((SVECTOR *)&pScratchPos[0x50], &g_WorldMapGroups[0].mat);
    RotMatrixYXZ((SVECTOR *)&pScratchPos[0x50], &g_WorldMapGroups[1].mat);
    return nRet;
}

s32 WorldMapInitActorAtGameStatePosition(s32 idx) {
    WorldMapSlot *pPlayer;
    u16 nAngle;

    pPlayer = g_WorldMapSlots + idx;
    WorldMapGetGameStatePosition(&pPlayer->pos);
    pPlayer->pos.vy = 0x80000;
    nAngle = g_GameState.scriptAngle;
    pPlayer->moveSpeed = 0x20;
    pPlayer->work.vehicle.boardCount = 3;
    pPlayer->work.vehicle.targetY = 0xFFD80000;
    pPlayer->dir.vz = 0;
    pPlayer->dir.vy = 0;
    pPlayer->dir.vx = 0;
    pPlayer->hidden = 0;
    pPlayer->work.vehicle.speed = 0;
    pPlayer->work.vehicle.turnState = 0;
    pPlayer->work.vehicle.pitchState = 0;
    pPlayer->state = 8;
    pPlayer->angle = nAngle;
    g_WorldMapScrollTarget = pPlayer->pos;
    g_WorldMapPlayerAngle = pPlayer->angle;
    g_WorldMapGroups[0].pos = pPlayer->pos;
    return WORLD_MAP_SLOT_STATE_UPDATE;
}
extern s16 g_WorldMapVehicleRoute1X[];
extern s16 g_WorldMapVehicleRoute1Z[];
extern s16 g_WorldMapVehicleRoute2X[];
extern s16 g_WorldMapVehicleRoute2Z[];

typedef struct {
    /* 0x00 */ VECTOR pos;
    /* 0x10 */ u8 pad10[0x80];
    /* 0x90 */ VECTOR next;
    /* 0xA0 */ SVECTOR rot;
    /* 0xA8 */ SVECTOR sprite;
} WorldMapModeScratch;

#define WORLD_MAP_CAMERA_ROLL (*(s16 *)&g_WorldMapCameraRot.vz)

// The mode-7 party slot's per-state update: 0-4 walk and drive, 8-0x14 board and leave,
// 0x20-0x39 the scripted entries and exits.
s32 WorldMapUpdateVehicle(s32 idx) {
    WorldMapSlot *pPlayer;
    WorldMapModeScratch *pScratch;
    s32 ret;
    s32 area;
    s32 result;
    VECTOR unused;

    pScratch = (WorldMapModeScratch *)PSX_SCRATCH;
    ret = WORLD_MAP_SLOT_STATE_UPDATE;
    pPlayer = &g_WorldMapSlots[idx];
    if (pPlayer->command == 4) {
        pPlayer->command = 0;
        pPlayer->work.vehicle.boardCount++;
        if (g_WorldMapQueuedCharacterCount == pPlayer->work.vehicle.boardCount) {
            WorldMapStartSlot(8, 9);
            g_WorldMapScrollTarget = pPlayer->pos;
            g_WorldMapPlayerAngle = pPlayer->angle;
            g_GameState.worldMapState |= WORLD_MAP_STATE_VEHICLE;
            area = g_GameState.worldMapState & WORLD_MAP_STATE_VEHICLE_MASK;
            switch (area) {
            case 1:
                pPlayer->state = 0xC;
                g_WorldMapMode = 4;
                pPlayer->work.vehicle.targetY = WorldMapGetTilePlaneHeight(pPlayer->pos.vx, pPlayer->pos.vz) + WORLD_MAP_VEHICLE_SURFACE_OFFSET;
                pScratch->rot.vx = -(pPlayer->work.vehicle.pitch >> 12);
                pScratch->rot.vy = pPlayer->angle;
                pScratch->rot.vz = WORLD_MAP_CAMERA_ROLL;
                pScratch->sprite.vx = pPlayer->pos.vx >> 12;
                pScratch->sprite.vy = pPlayer->pos.vy >> 12;
                pScratch->sprite.vz = pPlayer->pos.vz >> 12;
                WorldMapInitSpriteGroupSprites(2, &pScratch->sprite, &pScratch->rot);
                g_WorldMapZoneEntryCount = 0;
                break;
            case 2:
                pPlayer->state = 0xC;
                g_WorldMapMode = 5;
                pPlayer->work.vehicle.targetY = WorldMapGetTilePlaneHeight(pPlayer->pos.vx, pPlayer->pos.vz) + WORLD_MAP_VEHICLE_SURFACE_OFFSET;
                pScratch->rot.vx = -(pPlayer->work.vehicle.pitch >> 12);
                pScratch->rot.vy = pPlayer->angle;
                pScratch->rot.vz = WORLD_MAP_CAMERA_ROLL;
                pScratch->sprite.vx = pPlayer->pos.vx >> 12;
                pScratch->sprite.vy = pPlayer->pos.vy >> 12;
                pScratch->sprite.vz = pPlayer->pos.vz >> 12;
                WorldMapInitSpriteGroupSprites(2, &pScratch->sprite, &pScratch->rot);
                g_WorldMapZoneEntryCount = 0;
                break;
            case 3:
                SoundSetAudioManagerVolumeWithFade(g_SoundAudioManager, 0, WORLD_MAP_SOUND_FADE_OUT_FRAMES);
                pScratch->rot.vx = pPlayer->pos.vx >> 12;
                pScratch->rot.vy = pPlayer->pos.vy >> 12;
                pScratch->rot.vz = pPlayer->pos.vz >> 12;
                WorldMapInitSpriteGroupSprites((WorldMapGetTileHalfIndex(&pPlayer->pos) == 3) ? 0x3E : 0x3D, &pScratch->rot, NULL);
                WorldMapStartSlot(9, 9);
                WorldMapStartSlot(0xA, 9);
                WorldMapStartSlot(0xB, 9);
                ret = WORLD_MAP_SLOT_STATE_WAIT;
                pPlayer->state = 8;
                pPlayer->slotStateTimer = 0x3C;
                g_WorldMapMode = 7;
                g_WorldMapZoneEntryCount = 0;
                break;
            }
            g_GameState.gearRide[0] = 1;
            if (g_GameState.partyMembers[1] != CHARACTER_ID_NONE) {
                g_GameState.gearRide[1] = 1;
            }
            if (g_GameState.partyMembers[2] != CHARACTER_ID_NONE) {
                g_GameState.gearRide[2] = 1;
            }
            WorldMapInitEncounterTimers();
            g_WorldMapAreaRect = WORLD_MAP_AREA_RECT_NONE;
            g_WorldMapAreaId = WORLD_MAP_AREA_NONE;
            g_WorldMapMode4AreaId = WORLD_MAP_AREA_NONE;
        }
    }
    switch (pPlayer->state) {
    case 0:
    case 1:
        pPlayer->pos.vy = WorldMapGetTilePlaneHeight(pPlayer->pos.vx, pPlayer->pos.vz) - 0x1000;
        WorldMapQueueZoneEntry(idx, &pPlayer->pos, 0x40, 0x400);
        break;
    case 2:
        result = WorldMapUpdateFlightControls(pPlayer);
        switch (result) {
        case WORLD_MAP_INPUT_ENTER_AREA:
            g_WorldMapLoopActive = 0;
            g_WorldMapAreaMode = WORLD_MAP_AREA_MODE_EXIT_TO_FIELD;
            break;
        case WORLD_MAP_INPUT_CROSS:
            if (WorldMapGetTileKindValue(2, WorldMapGetTileHalfIndex(&pPlayer->pos)) != 0) {
                result = WorldMapFindStepDirection(&pPlayer->pos, &pPlayer->dir, WORLD_MAP_DISEMBARK_PROBE_STEP);
                if (result != -1) {
                    pPlayer->state = 0x10;
                    pPlayer->targetAngle = result;
                    pPlayer->work.vehicle.targetY = WorldMapGetTilePlaneHeight(pPlayer->pos.vx, pPlayer->pos.vz);
                    WorldMapStartSlot(0xB, 0xA);
                    SoundSetAudioManagerVolumeWithFade(g_SoundAudioManager, 0, WORLD_MAP_SOUND_FADE_OUT_FRAMES);
                    pPlayer->last.routePoint = 1;
                    WorldMapDeactivateSpriteGroup(0x3C);
                    WorldMapDeactivateSpriteGroup(0x3F);
                    g_WorldMapAreaRect = WORLD_MAP_AREA_RECT_NONE;
                    g_WorldMapAreaId = WORLD_MAP_AREA_NONE;
                    g_WorldMapMode4AreaId = WORLD_MAP_AREA_NONE;
                    g_WorldMapZoneId = 0;
                    g_WorldMapZoneProximity = 0;
                    g_WorldMapZoneEntryCount = 0;
                }
            }
            break;
        default:
            result = WorldMapResolveFlightStep(&pPlayer->pos, &pPlayer->dir, &pScratch->next, pPlayer->work.vehicle.speed, g_WorldMapMode);
            if (result == 0) {
                pPlayer->work.vehicle.speed = 0;
                pPlayer->dir.vz = 0;
                pPlayer->dir.vx = 0;
            }
            if (result == 1) {
                WorldMapFindZoneAtPosition(&pScratch->next, WORLD_MAP_VEHICLE_ZONE_RADIUS, WORLD_MAP_VEHICLE_ZONE_HEIGHT, &g_WorldMapZoneProximity, &g_WorldMapZoneId);
                if (g_WorldMapZoneProximity != WORLD_MAP_ZONE_PROXIMITY_INSIDE) {
                    pPlayer->pos = pScratch->next;
                } else {
                    pPlayer->work.vehicle.speed = 0;
                }
            }
            g_WorldMapScrollTarget = pPlayer->pos;
            g_WorldMapPlayerAngle = pPlayer->angle;
            WorldMapSelectAreaAtPosition(&pPlayer->pos, 2);
            WorldMapSelectAreaRectByZone();
            pScratch->rot.vx = -(pPlayer->work.vehicle.pitch >> 12);
            pScratch->rot.vy = pPlayer->angle;
            pScratch->rot.vz = WORLD_MAP_CAMERA_ROLL;
            RotMatrixYXZ(&pScratch->rot, &g_WorldMapGroups[0].mat);
            RotMatrixYXZ(&pScratch->rot, &g_WorldMapGroups[1].mat);
            if ((__builtin_abs(WorldMapGetTilePlaneHeight(pPlayer->pos.vx, pPlayer->pos.vz) - pPlayer->pos.vy) < 0x60000) && (pPlayer->work.vehicle.speed != 0)) {
                pScratch->sprite.vx = pPlayer->pos.vx >> 12;
                pScratch->sprite.vy = pPlayer->pos.vy >> 12;
                pScratch->sprite.vz = pPlayer->pos.vz >> 12;
                result = WorldMapGetTileHalfIndex(&pPlayer->pos);
                if (result == 2) {
                    WorldMapInitSpriteGroupSprites(0x3F, &pScratch->sprite, &pScratch->rot);
                    WorldMapDeactivateSpriteGroup(0x3C);
                } else if (result == 3) {
                    WorldMapInitSpriteGroupSprites(0x3C, &pScratch->sprite, &pScratch->rot);
                    WorldMapDeactivateSpriteGroup(0x3F);
                } else {
                    WorldMapDeactivateSpriteGroup(0x3C);
                    WorldMapDeactivateSpriteGroup(0x3F);
                }
            } else {
                WorldMapDeactivateSpriteGroup(0x3C);
                WorldMapDeactivateSpriteGroup(0x3F);
            }
            pPlayer->dir.vz = 0;
            pPlayer->dir.vy = 0;
            pPlayer->dir.vx = 0;
            g_WorldMapZoneEntryCount = 0;
            break;
        }
        break;
    case 3:
        switch (WorldMapUpdateSlotTurnAndPressEntry(pPlayer)) {
        case WORLD_MAP_INPUT_ENTER_AREA:
            if (g_WorldMapAreaRect->mode == 2) {
                pPlayer->state = 0x20;
                pPlayer->work.vehicle.targetY = 0x30000;
                pScratch->sprite.vx = pPlayer->pos.vx >> 12;
                pScratch->sprite.vy = pPlayer->pos.vy >> 12;
                pScratch->sprite.vz = pPlayer->pos.vz >> 12;
                WorldMapInitSpriteGroupSprites(2, &pScratch->sprite, &pScratch->rot);
            } else {
                g_WorldMapLoopActive = 0;
                g_WorldMapAreaMode = WORLD_MAP_AREA_MODE_EXIT_TO_FIELD;
            }
            break;
        case WORLD_MAP_INPUT_CROSS:
            result = WorldMapFindStepDirection(&pPlayer->pos, &pPlayer->dir, WORLD_MAP_DISEMBARK_PROBE_STEP);
            if (result != -1) {
                pPlayer->state = 0x14;
                pPlayer->targetAngle = result;
                pPlayer->work.vehicle.targetY = WorldMapGetTilePlaneHeight(pPlayer->pos.vx, pPlayer->pos.vz);
                pScratch->rot.vx = -(pPlayer->work.vehicle.pitch >> 12);
                pScratch->rot.vy = pPlayer->angle;
                pScratch->rot.vz = g_WorldMapCameraRot.vz;
                pScratch->sprite.vx = pPlayer->pos.vx >> 12;
                pScratch->sprite.vy = pPlayer->pos.vy >> 12;
                pScratch->sprite.vz = pPlayer->pos.vz >> 12;
                WorldMapInitSpriteGroupSprites(2, &pScratch->sprite, &pScratch->rot);
                WorldMapDeactivateSpriteGroup(1);
                g_WorldMapAreaRect = WORLD_MAP_AREA_RECT_NONE;
                g_WorldMapAreaId = WORLD_MAP_AREA_NONE;
                g_WorldMapMode4AreaId = WORLD_MAP_AREA_NONE;
            }
            break;
        default:
            result = pPlayer->angle - g_GameState.scriptAngle;
            if (__builtin_abs(result) > WORLD_MAP_ANGLE_HALF_TURN) {
                if (result < 0) {
                    result += WORLD_MAP_ANGLE_FULL_TURN;
                } else {
                    result -= WORLD_MAP_ANGLE_FULL_TURN;
                }
            }
            if (__builtin_abs(result) > WORLD_MAP_VEHICLE_TURN_MAX) {
                if (result < 0) {
                    pPlayer->angle = g_GameState.scriptAngle - WORLD_MAP_VEHICLE_TURN_MAX;
                } else {
                    pPlayer->angle = g_GameState.scriptAngle + WORLD_MAP_VEHICLE_TURN_MAX;
                }
            }
            pPlayer->angle &= WORLD_MAP_ANGLE_MASK;
            result = WorldMapResolveStep(&pPlayer->pos, &pPlayer->dir, &pScratch->next,
                                   pPlayer->moveSpeed << 12, g_WorldMapMode);
            if (result == 0) {
                pPlayer->dir = pScratch->next;
                result = WorldMapResolveStep(&pPlayer->pos, &pPlayer->dir, &pScratch->next,
                                       pPlayer->moveSpeed << 12, g_WorldMapMode);
                if (result == 0) {
                    pPlayer->dir.vz = 0;
                    pPlayer->dir.vx = 0;
                }
            }
            if (result == 1) {
                pScratch->next.vy = WorldMapGetTilePlaneHeight(pScratch->next.vx, pScratch->next.vz) + WORLD_MAP_VEHICLE_SURFACE_OFFSET;
                WorldMapFindZoneAtPosition(&pScratch->next, WORLD_MAP_VEHICLE_ZONE_RADIUS, WORLD_MAP_VEHICLE_ZONE_HEIGHT, &g_WorldMapZoneProximity, &g_WorldMapZoneId);
                if (g_WorldMapZoneProximity != WORLD_MAP_ZONE_PROXIMITY_INSIDE) {
                    pPlayer->pos = pScratch->next;
                } else {
                    pPlayer->work.vehicle.speed = 0;
                }
            }
            g_WorldMapScrollTarget = pPlayer->pos;
            g_WorldMapPlayerAngle = pPlayer->angle;
            WorldMapSelectAreaAtPosition(&pPlayer->pos, 2);
            pScratch->rot.vx = -(pPlayer->work.vehicle.pitch >> 12);
            pScratch->rot.vy = pPlayer->angle;
            pScratch->rot.vz = WORLD_MAP_CAMERA_ROLL;
            RotMatrixYXZ(&pScratch->rot, &g_WorldMapGroups[0].mat);
            RotMatrixYXZ(&pScratch->rot, &g_WorldMapGroups[1].mat);
            if ((pPlayer->dir.vx | pPlayer->dir.vz) != 0) {
                pScratch->sprite.vx = pPlayer->pos.vx >> 12;
                pScratch->sprite.vy = pPlayer->pos.vy >> 12;
                pScratch->sprite.vz = pPlayer->pos.vz >> 12;
                WorldMapInitSpriteGroupSprites(1, &pScratch->sprite, &pScratch->rot);
            } else {
                WorldMapDeactivateSpriteGroup(1);
            }
            pPlayer->dir.vz = 0;
            pPlayer->dir.vy = 0;
            pPlayer->dir.vx = 0;
            if (WorldMapGetTileHalfIndex(&pPlayer->pos) != 3) {
                WorldMapDeactivateSpriteGroup(1);
                WorldMapInitSpriteGroupSprites(3, &pScratch->sprite, &pScratch->rot);
                pPlayer->state = 4;
                pPlayer->stateTimer = 0x28;
            }
            break;
        }
        break;
    case 4:
        if (WorldMapUpdateSlotTurnAndPressEntry(pPlayer) == WORLD_MAP_INPUT_ENTER_AREA) {
            if (g_WorldMapAreaRect->mode == 2) {
                pPlayer->state = 0x20;
                pPlayer->work.vehicle.targetY = 0x30000;
                pScratch->sprite.vx = pPlayer->pos.vx >> 12;
                pScratch->sprite.vy = pPlayer->pos.vy >> 12;
                pScratch->sprite.vz = pPlayer->pos.vz >> 12;
                WorldMapInitSpriteGroupSprites(2, &pScratch->sprite, &pScratch->rot);
            } else {
                g_WorldMapLoopActive = 0;
                g_WorldMapAreaMode = WORLD_MAP_AREA_MODE_EXIT_TO_FIELD;
            }
            break;
        }
        result = pPlayer->angle - g_GameState.scriptAngle;
        if (__builtin_abs(result) > WORLD_MAP_ANGLE_HALF_TURN) {
            if (result < 0) {
                result += WORLD_MAP_ANGLE_FULL_TURN;
            } else {
                result -= WORLD_MAP_ANGLE_FULL_TURN;
            }
        }
        if (__builtin_abs(result) > WORLD_MAP_VEHICLE_TURN_MAX) {
            if (result < 0) {
                pPlayer->angle = g_GameState.scriptAngle - WORLD_MAP_VEHICLE_TURN_MAX;
            } else {
                pPlayer->angle = g_GameState.scriptAngle + WORLD_MAP_VEHICLE_TURN_MAX;
            }
        }
        pPlayer->angle &= WORLD_MAP_ANGLE_MASK;
        result = WorldMapResolveStep(&pPlayer->pos, &pPlayer->dir, &pScratch->next,
                               pPlayer->moveSpeed << 12, g_WorldMapMode);
        if (result == 0) {
            pPlayer->dir = pScratch->next;
            result = WorldMapResolveStep(&pPlayer->pos, &pPlayer->dir, &pScratch->next,
                                   pPlayer->moveSpeed << 12, g_WorldMapMode);
            if (result == 0) {
                pPlayer->dir.vz = 0;
                pPlayer->dir.vx = 0;
            }
        }
        if (result == 1) {
            pScratch->next.vy = WorldMapGetWaveHeight(pScratch->next.vx, pScratch->next.vz) + WORLD_MAP_VEHICLE_SURFACE_OFFSET;
            WorldMapFindZoneAtPosition(&pScratch->next, WORLD_MAP_VEHICLE_ZONE_RADIUS, WORLD_MAP_VEHICLE_ZONE_HEIGHT, &g_WorldMapZoneProximity, &g_WorldMapZoneId);
            if (g_WorldMapZoneProximity != WORLD_MAP_ZONE_PROXIMITY_INSIDE) {
                pPlayer->pos = pScratch->next;
                if ((pPlayer->dir.vx | pPlayer->dir.vz) != 0) {
                    WorldMapUpdateEncounterTimers();
                }
            } else {
                pPlayer->pos.vy = WorldMapGetWaveHeight(pPlayer->pos.vx, pPlayer->pos.vz) + WORLD_MAP_VEHICLE_SURFACE_OFFSET;
                pPlayer->work.vehicle.speed = 0;
            }
        } else {
            pPlayer->pos.vy = WorldMapGetWaveHeight(pPlayer->pos.vx, pPlayer->pos.vz) + WORLD_MAP_VEHICLE_SURFACE_OFFSET;
        }
        g_WorldMapScrollTarget = pPlayer->pos;
        g_WorldMapPlayerAngle = pPlayer->angle;
        WorldMapSelectAreaAtPosition(&pPlayer->pos, 2);
        WorldMapSelectAreaRectByZone();
        pScratch->rot.vx = -(pPlayer->work.vehicle.pitch >> 12);
        pScratch->rot.vy = pPlayer->angle;
        pScratch->rot.vz = WORLD_MAP_CAMERA_ROLL;
        RotMatrixYXZ(&pScratch->rot, &g_WorldMapGroups[0].mat);
        RotMatrixYXZ(&pScratch->rot, &g_WorldMapGroups[1].mat);
        if (--pPlayer->stateTimer > 0) {
            pScratch->sprite.vx = pPlayer->pos.vx >> 12;
            pScratch->sprite.vy = pPlayer->pos.vy >> 12;
            pScratch->sprite.vz = pPlayer->pos.vz >> 12;
            WorldMapInitSpriteGroupSprites(3, &pScratch->sprite, &pScratch->rot);
        } else {
            pPlayer->stateTimer = 0;
            WorldMapDeactivateSpriteGroup(3);
        }
        if ((pPlayer->dir.vx | pPlayer->dir.vz) != 0) {
            pScratch->sprite.vx = pPlayer->pos.vx >> 12;
            pScratch->sprite.vy = pPlayer->pos.vy >> 12;
            pScratch->sprite.vz = pPlayer->pos.vz >> 12;
            WorldMapInitSpriteGroupSprites(4, &pScratch->sprite, &pScratch->rot);
        } else {
            WorldMapDeactivateSpriteGroup(4);
            pPlayer->stateTimer = 0;
        }
        pPlayer->dir.vz = 0;
        pPlayer->dir.vy = 0;
        pPlayer->dir.vx = 0;
        if (WorldMapGetTileHalfIndex(&pScratch->next) == 3) {
            WorldMapDeactivateSpriteGroup(3);
            WorldMapDeactivateSpriteGroup(4);
            pPlayer->state = 3;
        }
        g_WorldMapZoneEntryCount = 0;
        break;
    case 8:
        pPlayer->pos.vy -= 0x8000;
        if (pPlayer->pos.vy <= -0x1E0000) {
            pPlayer->pos.vy = -0x1E0000;
            if (pPlayer->command == 0xB) {
                pPlayer->work.vehicle.turnState = 0;
                pPlayer->state = 2;
                pPlayer->command = 0;
                WorldMapPlayBgmFromBuffer(g_WorldMapMode7SoundBankBuffer, g_WorldMapMode7SoundBankFileIndex);
            }
        }
        g_WorldMapScrollTarget = pPlayer->pos;
        g_WorldMapPlayerAngle = pPlayer->angle;
        break;
    case 0xC:
        pPlayer->pos.vy += 0x800;
        if (pPlayer->pos.vy >= pPlayer->work.vehicle.targetY) {
            pPlayer->pos.vy = pPlayer->work.vehicle.targetY;
            pPlayer->state = 3;
            g_WorldMapGroups[3].hidden = 1;
            g_WorldMapGroups[2].hidden = 1;
            g_WorldMapGroups[1].hidden = 1;
        }
        g_WorldMapScrollTarget = pPlayer->pos;
        g_WorldMapPlayerAngle = pPlayer->angle;
        break;
    case 0x10:
        pPlayer->pos.vy += 0x8000;
        if (pPlayer->pos.vy >= pPlayer->work.vehicle.targetY) {
            pPlayer->pos.vy = pPlayer->work.vehicle.targetY;
            pPlayer->state = 1;
            WorldMapPlayBgmFromBuffer(g_WorldMapSoundBankBuffer, g_WorldMapSoundBankFileIndex);
            WorldMapStartSlot(8, 0xA);
            WorldMapStartSlot(9, 0xA);
            WorldMapStartSlot(0xA, 0xA);
            WorldMapStartSlot(WORLD_MAP_SLOT_GEAR_FIRST, 3);
            WorldMapStartSlot(WORLD_MAP_SLOT_PARTY_FIRST, 3);
            g_GameState.gearRide[0] = 1;
            if (g_GameState.partyMembers[1] != CHARACTER_ID_NONE) {
                WorldMapStartSlot(WORLD_MAP_SLOT_GEAR_FIRST + 1, 3);
                WorldMapStartSlot(WORLD_MAP_SLOT_PARTY_FIRST + 1, 3);
                g_GameState.gearRide[1] = 1;
            }
            if (g_GameState.partyMembers[2] != CHARACTER_ID_NONE) {
                WorldMapStartSlot(WORLD_MAP_SLOT_GEAR_FIRST + 2, 3);
                WorldMapStartSlot(WORLD_MAP_SLOT_PARTY_FIRST + 2, 3);
                g_GameState.gearRide[2] = 1;
            }
            pPlayer->dir.vz = 0;
            pPlayer->dir.vy = 0;
            pPlayer->dir.vx = 0;
            pPlayer->work.vehicle.boardCount = 0;
            g_GameState.worldMapState &= 0x3FFF;
            WorldMapDeactivateSpriteGroup(0);
            WorldMapDeactivateSpriteGroup(1);
            WorldMapInitEncounterTimers();
        } else if ((pPlayer->pos.vy > -0x200000) && (pPlayer->last.routePoint != 0)) {
            pPlayer->last.routePoint = 0;
            pScratch->rot.vx = pPlayer->pos.vx >> 12;
            pScratch->rot.vy = pPlayer->work.vehicle.targetY >> 12;
            pScratch->rot.vz = pPlayer->pos.vz >> 12;
            WorldMapInitSpriteGroupSprites((WorldMapGetTileHalfIndex(&pPlayer->pos) == 3) ? 0x3E : 0x3D, &pScratch->rot, NULL);
        }
        g_WorldMapScrollTarget.vy = pPlayer->pos.vy;
        break;
    case 0x14:
        pPlayer->pos.vy -= 0x800;
        if (pPlayer->pos.vy <= pPlayer->work.vehicle.targetY) {
            pPlayer->pos.vy = pPlayer->work.vehicle.targetY;
            pPlayer->state = 1;
            WorldMapStartSlot(8, 0xA);
            WorldMapStartSlot(WORLD_MAP_SLOT_PARTY_FIRST, 3);
            WorldMapStartSlot(WORLD_MAP_SLOT_GEAR_FIRST, 3);
            g_GameState.gearRide[0] = 1;
            if (g_GameState.partyMembers[1] != CHARACTER_ID_NONE) {
                WorldMapStartSlot(WORLD_MAP_SLOT_PARTY_FIRST + 1, 3);
                WorldMapStartSlot(WORLD_MAP_SLOT_GEAR_FIRST + 1, 3);
                g_GameState.gearRide[1] = 1;
            }
            if (g_GameState.partyMembers[2] != CHARACTER_ID_NONE) {
                WorldMapStartSlot(WORLD_MAP_SLOT_PARTY_FIRST + 2, 3);
                WorldMapStartSlot(WORLD_MAP_SLOT_GEAR_FIRST + 2, 3);
                g_GameState.gearRide[2] = 1;
            }
            pPlayer->dir.vz = 0;
            pPlayer->dir.vy = 0;
            pPlayer->dir.vx = 0;
            pPlayer->work.vehicle.boardCount = 0;
            g_GameState.worldMapState &= 0x3FFF;
            g_WorldMapGroups[3].hidden = 0;
            g_WorldMapGroups[2].hidden = 0;
            g_WorldMapGroups[1].hidden = 0;
            WorldMapInitEncounterTimers();
        }
        g_WorldMapScrollTarget.vy = pPlayer->pos.vy;
        break;
    case 0x20:
        pPlayer->pos.vy += 0x2000;
        if (pPlayer->pos.vy >= pPlayer->work.vehicle.targetY) {
            pPlayer->pos.vy = pPlayer->work.vehicle.targetY;
            WorldMapDeactivateSpriteGroup(2);
            g_WorldMapGroups[3].hidden = 1;
            g_WorldMapGroups[2].hidden = 1;
            g_WorldMapGroups[1].hidden = 1;
            g_WorldMapGroups[0].hidden = 1;
            pPlayer->state++;
            pScratch->pos.vx = 0x4B40000;
            pScratch->pos.vz = 0x1C00000;
            pScratch->pos.vy = pPlayer->work.vehicle.targetY;
            WorldMapBuildDirectionFromPositions(&pPlayer->pos, &pScratch->pos, &pPlayer->dir, &pPlayer->angle);
            pPlayer->work.vehicle.targetX = pScratch->pos.vx >> 12;
            pPlayer->work.vehicle.targetZ = pScratch->pos.vz >> 12;
        }
        g_WorldMapScrollTarget = pPlayer->pos;
        g_WorldMapPlayerAngle = pPlayer->angle;
        break;
    case 0x21:
        if (WorldMapMoveActorTowardTarget(pPlayer) == WORLD_MAP_ARRIVED) {
            pPlayer->state++;
        }
        pPlayer->pos.vy = pPlayer->work.vehicle.targetY;
        g_WorldMapScrollTarget = pPlayer->pos;
        g_WorldMapPlayerAngle = pPlayer->angle;
        break;
    case 0x22:
        pPlayer->state = 0x40;
        g_WorldMapLoopActive = 0;
        g_WorldMapAreaMode = WORLD_MAP_AREA_MODE_EXIT_TO_FIELD;
        break;
    case 0x24:
        pPlayer->state++;
        pPlayer->pos.vy = 0x30000;
        pScratch->pos.vx = 0x4937000;
        pScratch->pos.vz = 0x21E2000;
        pScratch->pos.vy = 0x30000;
        WorldMapBuildDirectionFromPositions(&pPlayer->pos, &pScratch->pos, &pPlayer->dir, &pPlayer->angle);
        pPlayer->work.vehicle.targetX = pScratch->pos.vx >> 12;
        pPlayer->work.vehicle.targetZ = pScratch->pos.vz >> 12;
        g_WorldMapScrollTarget = pPlayer->pos;
        g_WorldMapPlayerAngle = pPlayer->angle;
        g_WorldMapGroups[3].hidden = 1;
        g_WorldMapGroups[2].hidden = 1;
        g_WorldMapGroups[1].hidden = 1;
        g_WorldMapGroups[0].hidden = 1;
        pScratch->rot.vx = -(pPlayer->work.vehicle.pitch >> 12);
        pScratch->rot.vy = pPlayer->angle;
        pScratch->rot.vz = WORLD_MAP_CAMERA_ROLL;
        RotMatrixYXZ(&pScratch->rot, &g_WorldMapGroups[0].mat);
        RotMatrixYXZ(&pScratch->rot, &g_WorldMapGroups[1].mat);
        break;
    case 0x25:
        if (WorldMapMoveActorTowardTarget(pPlayer) == WORLD_MAP_ARRIVED) {
            pPlayer->state++;
            pPlayer->pos.vy = 0x30000;
            pPlayer->work.vehicle.targetY = WorldMapGetTilePlaneHeight(pPlayer->pos.vx, pPlayer->pos.vz) + WORLD_MAP_VEHICLE_SURFACE_OFFSET;
            pScratch->sprite.vx = pPlayer->pos.vx >> 12;
            pScratch->sprite.vy = pPlayer->work.vehicle.targetY >> 12;
            pScratch->sprite.vz = pPlayer->pos.vz >> 12;
            WorldMapInitSpriteGroupSprites(2, &pScratch->sprite, &pScratch->rot);
            g_WorldMapGroups[0].hidden = 0;
        }
        pPlayer->pos.vy = 0x30000;
        g_WorldMapScrollTarget = pPlayer->pos;
        g_WorldMapPlayerAngle = pPlayer->angle;
        break;
    case 0x26:
        pPlayer->pos.vy -= 0x2000;
        if (pPlayer->pos.vy <= pPlayer->work.vehicle.targetY) {
            pPlayer->pos.vy = pPlayer->work.vehicle.targetY;
            WorldMapDeactivateSpriteGroup(2);
            pPlayer->state = 3;
        }
        g_WorldMapScrollTarget = pPlayer->pos;
        g_WorldMapPlayerAngle = pPlayer->angle;
        break;
    case 0x28:
        pPlayer->state++;
        pPlayer->pos.vy = WorldMapGetTilePlaneHeight(pPlayer->pos.vx, pPlayer->pos.vz) + WORLD_MAP_VEHICLE_SURFACE_OFFSET;
        pScratch->pos.vx = g_WorldMapVehicleRoute1X[pPlayer->last.routePoint * 4] << 12;
        pScratch->pos.vz = g_WorldMapVehicleRoute1Z[pPlayer->last.routePoint * 4] << 12;
        WorldMapBuildDirectionFromPositions(&pPlayer->pos, &pScratch->pos, &pPlayer->dir, &pPlayer->angle);
        pPlayer->work.vehicle.targetX = pScratch->pos.vx >> 12;
        pPlayer->work.vehicle.targetZ = pScratch->pos.vz >> 12;
        pPlayer->targetAngle = pPlayer->angle;
        pPlayer->last.routePoint++;
        if (pPlayer->last.routePoint == 2) {
            WorldMapStartSlot(9, 0xF);
        }
        if (pPlayer->last.routePoint == 4) {
            pPlayer->stateTimer = 0x40;
            pPlayer->state++;
            WorldMapStartSlot(0, WORLD_MAP_FADE_COMMAND_OUT);
            g_WorldMapTpageAbr = WORLD_MAP_TPAGE_ABR_HALF_FRONT;
            g_WorldMapFadeStep = 4;
        }
        // fallthrough
    case 0x29:
        if (WorldMapMoveActorTowardTarget(pPlayer) == WORLD_MAP_ARRIVED) {
            pPlayer->state--;
        }
turn:
        result = pPlayer->targetAngle - g_GameState.scriptAngle;
        if (__builtin_abs(result) > WORLD_MAP_ANGLE_HALF_TURN) {
            if (result < 0) {
                result += WORLD_MAP_ANGLE_FULL_TURN;
            } else {
                result -= WORLD_MAP_ANGLE_FULL_TURN;
            }
        }
        if (__builtin_abs(result) > WORLD_MAP_ROUTE_TURN_MAX) {
            if (result < 0) {
                pPlayer->angle = g_GameState.scriptAngle - WORLD_MAP_ROUTE_TURN_MAX;
            } else {
                pPlayer->angle = g_GameState.scriptAngle + WORLD_MAP_ROUTE_TURN_MAX;
            }
        }
        pPlayer->angle &= WORLD_MAP_ANGLE_MASK;
        pScratch->rot.vx = -(pPlayer->work.vehicle.pitch >> 12);
        pScratch->rot.vy = pPlayer->angle;
        pScratch->rot.vz = WORLD_MAP_CAMERA_ROLL;
        pScratch->sprite.vx = pPlayer->pos.vx >> 12;
        pScratch->sprite.vy = pPlayer->pos.vy >> 12;
        pScratch->sprite.vz = pPlayer->pos.vz >> 12;
        WorldMapInitSpriteGroupSprites(1, &pScratch->sprite, &pScratch->rot);
        pScratch->rot.vx = -(pPlayer->work.vehicle.pitch >> 12);
        pScratch->rot.vy = pPlayer->angle;
        pScratch->rot.vz = WORLD_MAP_CAMERA_ROLL;
        RotMatrixYXZ(&pScratch->rot, &g_WorldMapGroups[0].mat);
        RotMatrixYXZ(&pScratch->rot, &g_WorldMapGroups[1].mat);
        g_WorldMapScrollTarget = pPlayer->pos;
        g_WorldMapPlayerAngle = pPlayer->angle;
        break;
    case 0x2A:
        if (--pPlayer->stateTimer < 0) {
            g_GameState.mapNum = 0x50;
            g_GameState.nextMapFlags = 1;
            g_GameState.entryAngle = g_WorldMapCameraRot.vy;
            g_WorldMapLoopActive = 0;
            g_WorldMapAreaMode = WORLD_MAP_AREA_MODE_EXIT_TO_FIELD;
            g_WorldMapExitFlag = 1;
        }
        goto turn;
    case 0x30:
        pPlayer->state++;
        pPlayer->pos.vy = WorldMapGetWaveHeight(pPlayer->pos.vx, pPlayer->pos.vz) + WORLD_MAP_VEHICLE_SURFACE_OFFSET;
        pScratch->pos.vx = g_WorldMapVehicleRoute2X[pPlayer->last.routePoint * 4] << 12;
        pScratch->pos.vz = g_WorldMapVehicleRoute2Z[pPlayer->last.routePoint * 4] << 12;
        WorldMapBuildDirectionFromPositions(&pPlayer->pos, &pScratch->pos, &pPlayer->dir, &pPlayer->angle);
        pPlayer->work.vehicle.targetX = pScratch->pos.vx >> 12;
        pPlayer->work.vehicle.targetZ = pScratch->pos.vz >> 12;
        pPlayer->targetAngle = pPlayer->angle;
        pPlayer->last.routePoint++;
        if (pPlayer->last.routePoint == 2) {
            WorldMapStartSlot(9, 0x10);
        }
        if (pPlayer->last.routePoint == 7) {
            pPlayer->stateTimer = 0x40;
            pPlayer->state++;
            WorldMapStartSlot(0, WORLD_MAP_FADE_COMMAND_OUT);
            g_WorldMapTpageAbr = WORLD_MAP_TPAGE_ABR_HALF_FRONT;
            g_WorldMapFadeStep = 4;
        }
        // fallthrough
    case 0x31:
walk:
        if (WorldMapMoveActorTowardTarget(pPlayer) == WORLD_MAP_ARRIVED) {
            pPlayer->state--;
        }
        result = pPlayer->targetAngle - g_GameState.scriptAngle;
        if (__builtin_abs(result) > WORLD_MAP_ANGLE_HALF_TURN) {
            if (result < 0) {
                result += WORLD_MAP_ANGLE_FULL_TURN;
            } else {
                result -= WORLD_MAP_ANGLE_FULL_TURN;
            }
        }
        if (__builtin_abs(result) > WORLD_MAP_ROUTE_TURN_MAX) {
            if (result < 0) {
                pPlayer->angle = g_GameState.scriptAngle - WORLD_MAP_ROUTE_TURN_MAX;
            } else {
                pPlayer->angle = g_GameState.scriptAngle + WORLD_MAP_ROUTE_TURN_MAX;
            }
        }
        pPlayer->angle &= WORLD_MAP_ANGLE_MASK;
        pPlayer->pos.vy = WorldMapGetWaveHeight(pPlayer->pos.vx, pPlayer->pos.vz) + WORLD_MAP_VEHICLE_SURFACE_OFFSET;
        pScratch->rot.vx = -(pPlayer->work.vehicle.pitch >> 12);
        pScratch->rot.vy = pPlayer->angle;
        pScratch->rot.vz = WORLD_MAP_CAMERA_ROLL;
        pScratch->sprite.vx = pPlayer->pos.vx >> 12;
        pScratch->sprite.vy = pPlayer->pos.vy >> 12;
        pScratch->sprite.vz = pPlayer->pos.vz >> 12;
        WorldMapInitSpriteGroupSprites(4, &pScratch->sprite, &pScratch->rot);
        pScratch->rot.vx = -(pPlayer->work.vehicle.pitch >> 12);
        pScratch->rot.vy = pPlayer->angle;
        pScratch->rot.vz = WORLD_MAP_CAMERA_ROLL;
        RotMatrixYXZ(&pScratch->rot, &g_WorldMapGroups[0].mat);
        RotMatrixYXZ(&pScratch->rot, &g_WorldMapGroups[1].mat);
        g_WorldMapScrollTarget = pPlayer->pos;
        g_WorldMapPlayerAngle = pPlayer->angle;
        break;
    case 0x32:
        if (--pPlayer->stateTimer < 0) {
            g_GameState.mapNum = 0x120;
            g_GameState.nextMapFlags = 6;
            g_GameState.entryAngle = g_WorldMapCameraRot.vy;
            g_WorldMapLoopActive = 0;
            g_WorldMapAreaMode = WORLD_MAP_AREA_MODE_EXIT_TO_FIELD;
            g_WorldMapExitFlag = 1;
        }
        goto walk;
    case 0x34:
        pPlayer->state++;
        WorldMapStartSlot(0xA, 0x11);
        pPlayer->pos.vy = -0x100000;
        pPlayer->angle = WORLD_MAP_ANGLE_EIGHTH_TURN;
        pPlayer->dir.vx = rcos(pPlayer->angle);
        pPlayer->dir.vz = -rsin(pPlayer->angle);
        pPlayer->stateTimer = 0x5A;
        pPlayer->targetAngle = 0;
        pScratch->rot.vx = -(pPlayer->work.vehicle.pitch >> 12);
        pScratch->rot.vy = pPlayer->angle;
        pScratch->rot.vz = WORLD_MAP_CAMERA_ROLL;
        RotMatrixYXZ(&pScratch->rot, &g_WorldMapGroups[0].mat);
        RotMatrixYXZ(&pScratch->rot, &g_WorldMapGroups[1].mat);
        // fallthrough
    case 0x35:
        if (--pPlayer->stateTimer < 0) {
            pPlayer->state++;
            pPlayer->stateTimer = 0xB4;
            WorldMapStartSlot(9, 0x11);
        }
        goto rise;
    case 0x36:
        if (--pPlayer->stateTimer < 0) {
            pPlayer->state++;
            pPlayer->stateTimer = 0x78;
            SoundPlaySoundEffectOnFreePair((((u16 *)g_MenuSedsFile)[0xA] << 0x10) | 0x38);
        }
rise:
        pPlayer->pos.vx += pPlayer->dir.vx * 12;
        pPlayer->pos.vz += pPlayer->dir.vz * 12;
        WorldMapWrapPosition(&pPlayer->pos);
        pPlayer->pos.vy += 0x1000;
        if ((pPlayer->pos.vy > -0x10000) && (pPlayer->pos.vy < 0x10000)) {
            pScratch->rot.vx = -(pPlayer->work.vehicle.pitch >> 12);
            pScratch->rot.vy = pPlayer->angle;
            pScratch->rot.vz = WORLD_MAP_CAMERA_ROLL;
            pScratch->sprite.vx = pPlayer->pos.vx >> 12;
            pScratch->sprite.vy = pPlayer->pos.vy >> 12;
            pScratch->sprite.vz = pPlayer->pos.vz >> 12;
            WorldMapInitSpriteGroupSprites(0x3F, &pScratch->sprite, &pScratch->rot);
        } else {
            WorldMapDeactivateSpriteGroup(0x3F);
        }
        g_WorldMapScrollTarget = pPlayer->pos;
        g_WorldMapPlayerAngle = pPlayer->angle;
        break;
    case 0x37:
        if (--pPlayer->stateTimer < 0) {
            pPlayer->state++;
            pPlayer->stateTimer = 0x5A;
            WorldMapDeactivateSpriteGroup(0x2B);
        }
        pPlayer->pos.vx += pPlayer->dir.vx * 8;
        pPlayer->pos.vz += pPlayer->dir.vz * 8;
        WorldMapWrapPosition(&pPlayer->pos);
        pPlayer->pos.vy += 0x1000;
        if (pPlayer->state == 0x38) {
            WorldMapDeactivateSpriteGroup(0x2B);
        } else {
            pScratch->rot.vx = -(pPlayer->work.vehicle.pitch >> 12);
            pScratch->rot.vy = pPlayer->angle;
            pScratch->rot.vz = WORLD_MAP_CAMERA_ROLL;
            pScratch->sprite.vx = pPlayer->pos.vx >> 12;
            pScratch->sprite.vy = 0;
            pScratch->sprite.vz = pPlayer->pos.vz >> 12;
            WorldMapInitSpriteGroupSprites(0x2B, &pScratch->sprite, &pScratch->rot);
        }
        g_WorldMapScrollTarget = pPlayer->pos;
        g_WorldMapPlayerAngle = pPlayer->angle;
        break;
    case 0x38:
        if (--pPlayer->stateTimer < 0) {
            pPlayer->state++;
            pPlayer->stateTimer = 0x80;
            WorldMapStartSlot(0, WORLD_MAP_FADE_COMMAND_OUT);
            g_WorldMapTpageAbr = WORLD_MAP_TPAGE_ABR_HALF_FRONT;
            g_WorldMapFadeStep = 4;
        }
        pPlayer->pos.vx += pPlayer->dir.vx * 8;
        pPlayer->pos.vz += pPlayer->dir.vz * 8;
        g_WorldMapScrollTarget = pPlayer->pos;
        g_WorldMapPlayerAngle = pPlayer->angle;
        break;
    case 0x39:
        if (--pPlayer->stateTimer < 0) {
            g_GameState.mapNum = 0x1F0;
            g_GameState.entryAngle = g_WorldMapCameraRot.vy;
            g_WorldMapLoopActive = 0;
            g_WorldMapAreaMode = WORLD_MAP_AREA_MODE_EXIT_TO_FIELD;
            g_GameState.nextMapFlags = 0;
            g_WorldMapExitFlag = 1;
        }
        pPlayer->pos.vx += pPlayer->dir.vx * 8;
        pPlayer->pos.vz += pPlayer->dir.vz * 8;
        g_WorldMapScrollTarget = pPlayer->pos;
        g_WorldMapPlayerAngle = pPlayer->angle;
        break;
    case 0x40:
        break;
    }
    g_WorldMapGroups[0].pos.vx = g_WorldMapGroups[1].pos.vx = pPlayer->pos.vx >> 12;
    g_WorldMapGroups[0].pos.vy = g_WorldMapGroups[1].pos.vy = pPlayer->pos.vy >> 12;
    g_WorldMapGroups[0].pos.vz = g_WorldMapGroups[1].pos.vz = pPlayer->pos.vz >> 12;
    WorldMapSetGameStatePosition(&pPlayer->pos);
    g_GameState.scriptAngle = pPlayer->angle;
    switch (pPlayer->state) {
    case 2:
    case 8:
    case 0x10:
        WorldMapAddShadow(WORLD_MAP_SHADOW_ELONGATED, &pPlayer->pos);
        break;
    }
    return ret;
}

s32 WorldMapModeInitActorRotation(s32 idx) {
    WorldMapSlot *pPlayer;
    s32 nMode;

    WorldMapSetSpriteSetParent(0, 2);
    WorldMapSetSpriteSetParent(0, 3);
    pPlayer = g_WorldMapSlots + idx;
    pPlayer->state = WORLD_MAP_ROT_RAMP_STATE_REST;
    pPlayer->pos = g_WorldMapGroups[2].pos;
    pPlayer->dir = g_WorldMapGroups[3].pos;
    nMode = g_WorldMapMode;
    pPlayer->work.ramp.angleA = 0;
    pPlayer->work.ramp.angleB = 0x40;
    if (nMode < WORLD_MAP_MODE_COUNT) {
        if (nMode >= WORLD_MAP_MODE_FIRST_VEHICLE) {
            pPlayer->state = WORLD_MAP_ROT_RAMP_STATE_RAISED;
            pPlayer->work.ramp.rateB = WORLD_MAP_ROT_RAMP_MAX;
            pPlayer->work.ramp.rateA = WORLD_MAP_ROT_RAMP_MAX;
        }
    }
    return WORLD_MAP_SLOT_STATE_UPDATE;
}

s32 WorldMapModeInitSpriteSets2And3(s32 index) {
    WorldMapSetSpriteSetParent(0, 2);
    WorldMapSetSpriteSetParent(0, 3);
    return WORLD_MAP_SLOT_STATE_UPDATE;
}

s32 WorldMapUpdateSlotRotationRamp(s32 idx) {
    WorldMapSlot *pPlayer;
    WorldMapGroup *pRotA;
    WorldMapGroup *pRotB;
    u16 *pScratchPos;

    pScratchPos = (u16 *)0x1F800000;
    pPlayer = g_WorldMapSlots + idx;
    pRotA = &g_WorldMapGroups[2];
    pRotB = &g_WorldMapGroups[3];
    if (pPlayer->command == WORLD_MAP_ROT_RAMP_COMMAND_RAISE) {
        pPlayer->command = 0;
        pPlayer->state = WORLD_MAP_ROT_RAMP_STATE_RISE;
    } else if (pPlayer->command == WORLD_MAP_ROT_RAMP_COMMAND_LOWER) {
        pPlayer->command = 0;
        pPlayer->state = WORLD_MAP_ROT_RAMP_STATE_FALL;
    }
    switch (pPlayer->state) {
    case WORLD_MAP_ROT_RAMP_STATE_REST:
        pPlayer->work.ramp.rateA = 0;
        pPlayer->work.ramp.rateB = 0;
        break;
    case WORLD_MAP_ROT_RAMP_STATE_RISE:
        pPlayer->work.ramp.rateA += WORLD_MAP_ROT_RAMP_STEP;
        if (pPlayer->work.ramp.rateA >= 0x11) {
            pPlayer->work.ramp.rateB += WORLD_MAP_ROT_RAMP_STEP;
        }
        if (pPlayer->work.ramp.rateA >= WORLD_MAP_ROT_RAMP_MAX) {
            pPlayer->work.ramp.rateA = WORLD_MAP_ROT_RAMP_MAX;
        }
        if (pPlayer->work.ramp.rateB >= WORLD_MAP_ROT_RAMP_MAX) {
            pPlayer->work.ramp.rateB = WORLD_MAP_ROT_RAMP_MAX;
        }
        if ((pPlayer->work.ramp.rateA >= WORLD_MAP_ROT_RAMP_MAX) & (pPlayer->work.ramp.rateB >= WORLD_MAP_ROT_RAMP_MAX)) {
            pPlayer->state = WORLD_MAP_ROT_RAMP_STATE_RAISED;
        }
        break;
    case WORLD_MAP_ROT_RAMP_STATE_FALL:
        pPlayer->work.ramp.rateA -= WORLD_MAP_ROT_RAMP_STEP;
        if (pPlayer->work.ramp.rateA < 0x70) {
            pPlayer->work.ramp.rateB -= WORLD_MAP_ROT_RAMP_STEP;
        }
        if (pPlayer->work.ramp.rateA < 0) {
            pPlayer->work.ramp.rateA = 0;
        }
        if (pPlayer->work.ramp.rateB < 0) {
            pPlayer->work.ramp.rateB = 0;
        }
        if ((pPlayer->work.ramp.rateA == 0) & (pPlayer->work.ramp.rateB == 0)) {
            pPlayer->state = WORLD_MAP_ROT_RAMP_STATE_REST;
        }
        break;
    }
    pPlayer->work.ramp.angleA += pPlayer->work.ramp.rateA;
    pPlayer->work.ramp.angleB -= pPlayer->work.ramp.rateB;
    pScratchPos[0x54] = 0;
    pScratchPos[0x50] = 0;
    pScratchPos[0x51] = pPlayer->work.ramp.angleA;
    pScratchPos[0x55] = pPlayer->work.ramp.angleB;
    pScratchPos[0x52] = pRotA->rot.vz;
    pScratchPos[0x56] = pRotB->rot.vz;
    RotMatrixZYX((SVECTOR *)&pScratchPos[0x50], &pRotA->mat);
    RotMatrixZYX((SVECTOR *)&pScratchPos[0x54], &pRotB->mat);
    return WORLD_MAP_SLOT_STATE_UPDATE;
}
void WorldMapUpdateL2R2PressEdge(void) {
    u16 keys;
    s32 state;

    keys = g_WorldMapPad1Held;
    if ((keys & CTRL_BTN_L2) && (keys & CTRL_BTN_R2)) {
        g_WorldMapL2R2Pressed = 1;
    } else {
        g_WorldMapL2R2Pressed = 0;
    }
    state = g_WorldMapL2R2Pressed;
    g_WorldMapL2R2PressEdge = (state ^ g_WorldMapL2R2PressedLast) & state;
    g_WorldMapL2R2PressedLast = state;
}
