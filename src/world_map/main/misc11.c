#include "common.h"
#include "main/game.h"
#include "psyq/libgte.h"
#include "world_map/world_map.h"

s32 WorldMapInitPartyActorSlot(WorldMapSlot *pActor, s32 index) {
    s32 kind = g_GameState.partyMembers[index] != CHARACTER_ID_NONE;
    s32 result = WORLD_MAP_SLOT_STATE_UPDATE;

    if ((g_GameState.fieldScriptMemory[WORLD_MAP_VAR_PARTY_MAP(index)] & WORLD_MAP_MAP_NUM_MASK) >= WORLD_MAP_FIRST_MAP_NUM) {
        kind |= 2;
    }
    if (g_GameState.gearRide[index] == 1) {
        kind |= 4;
    }
    switch (kind) {
    case 0:
    case 2:
    case 4:
    case 6:
    setResultThree:
        result = WORLD_MAP_SLOT_STATE_IDLE;
        goto setZero;
    case 1:
        if (g_GameState.characters[g_GameState.partyMembers[index]].gearId == GEAR_ID_NONE) {
            goto setResultThree;
        }
        WorldMapInitActorSpriteBySlot(pActor, index);
    setZero:
        pActor->hidden = 1;
        pActor->pos.vy = 0;
        pActor->pos.vz = 0;
        pActor->pos.vx = 0;
        break;
    case 3:
        WorldMapInitActorSpriteBySlot(pActor, index);
        pActor->hidden = 0;
        pActor->pos.vx = g_GameState.fieldScriptMemory[WORLD_MAP_VAR_PARTY_X(index)] << 12;
        pActor->pos.vz = g_GameState.fieldScriptMemory[WORLD_MAP_VAR_PARTY_Z(index)] << 12;
        pActor->pos.vy = WorldMapGetTilePlaneHeight(pActor->pos.vx, pActor->pos.vz);
        break;
    case 5:
    case 7:
        WorldMapInitActorSpriteBySlot(pActor, index);
        pActor->hidden = 0;
        pActor->pos.vx = g_WorldMapPlayerPosition.vx;
        pActor->pos.vz = g_WorldMapPlayerPosition.vz;
        pActor->pos.vy = WorldMapGetTilePlaneHeight(pActor->pos.vx, pActor->pos.vz);
        g_GameState.fieldScriptMemory[WORLD_MAP_VAR_PARTY_MAP(index)] = WORLD_MAP_FIRST_MAP_NUM;
        break;
    }
    return result;
}

s32 WorldMapInitPartyActor0(int index) {
    WorldMapSlot *pActor = &g_WorldMapSlots[index];
    s32 result = WorldMapInitPartyActorSlot(pActor, 0);
    WorldMapTrail *pTrail;
    s32 mode;
    s32 i;

    pActor->dir.vx = pActor->dir.vy = pActor->dir.vz = 0;
    pActor->angle = ((WorldMapPartyAngles *)g_GameState.partyActorAngles)->angle[0];
    pActor->moveSpeed = WORLD_MAP_PARTY_GEAR_MOVE_SPEED;
    pActor->work.party.drawAngle = pActor->angle;
    mode = g_WorldMapMode;
    if (mode > 0) {
        if (mode < WORLD_MAP_MODE_FIRST_VEHICLE) {
            goto gear;
        }
        if (mode >= WORLD_MAP_MODE_COUNT) {
            goto done;
        }
        goto setState;
    gear:
        if (g_GameState.gearRide[0] == 1) {
            pActor->state = 1;
            pActor->pos.vx = g_WorldMapPlayerPosition.vx;
            pActor->pos.vz = g_WorldMapPlayerPosition.vz;
            pActor->pos.vy = WorldMapGetTilePlaneHeight(pActor->pos.vx, pActor->pos.vz);
            pActor->angle = g_WorldMapPlayerRotation;
            g_WorldMapScrollTarget = pActor->pos;
            g_WorldMapPlayerAngle = pActor->angle;
            g_WorldMapTrailCursor = 0;
            for (i = 0, pTrail = g_WorldMapTrail; i < WORLD_MAP_TRAIL_COUNT; i++, pTrail++) {
                pTrail->pos = pActor->pos;
                pTrail->angle = pActor->angle;
            }
        }
    }
    goto done;
setState:
    pActor->state = 2;
    pActor->hidden = 1;
done:
    g_GameState.fieldScriptMemory[WORLD_MAP_VAR_PARTY_X(0)] = pActor->pos.vx >> 12;
    g_GameState.fieldScriptMemory[WORLD_MAP_VAR_PARTY_Z(0)] = pActor->pos.vz >> 12;
    *(u16 *)&g_GameState.partyActorAngles[0] = pActor->angle;
    return result;
}

int WorldMapModeInitPartyActor0(int index) {
    WorldMapSlot *pActor = &g_WorldMapSlots[index];
    s32 result = WorldMapInitPartyActorSlot(pActor, 0);
    s32 mode = g_WorldMapMode;

    if (mode > 0) {
        if (mode < WORLD_MAP_MODE_FIRST_VEHICLE) {
            return result;
        }
        if (mode < WORLD_MAP_MODE_COUNT) {
            pActor->hidden = 1;
        }
    }
    return result;
}

int WorldMapInitPartyActorSprite0(int index) {
    WorldMapSlot *pActor = &g_WorldMapSlots[index];

    pActor->pSprite = SpriteAllocFromAnimFile(g_WorldMapActorAnimFiles[0], 0x100, 0x1FD, 0x140, 0x140, 0x40);
    SpritePlayAnimation(pActor->pSprite, WORLD_MAP_ANIM_STAND);
    SpriteSetScale(pActor->pSprite, WORLD_MAP_ACTOR_SPRITE_SCALE);
    pActor->pSprite->hasShadow = 0;
    pActor->pos.vx = g_GameState.fieldScriptMemory[WORLD_MAP_VAR_PARTY_X(0)] << 12;
    pActor->pos.vz = g_GameState.fieldScriptMemory[WORLD_MAP_VAR_PARTY_Z(0)] << 12;
    pActor->pos.vy = WorldMapGetTilePlaneHeight(pActor->pos.vx, pActor->pos.vz);
    pActor->hidden = 1;
    pActor->dir.vx = pActor->dir.vy = pActor->dir.vz = 0;
    pActor->moveSpeed = WORLD_MAP_PARTY_GEAR_MOVE_SPEED;
    pActor->angle = *(u16 *)&g_GameState.partyActorAngles[0];
    return WORLD_MAP_SLOT_STATE_UPDATE;
}

int WorldMapUpdateLeaderGearActorSlot(int index) {
    s32 result = WORLD_MAP_SLOT_STATE_UPDATE;
    s32 *pScratch = (s32 *)0x1F800000;
    WorldMapSlot *pActor = &g_WorldMapSlots[index];
    WorldMapTrail *pTrail;
    s16 i;
    // one work variable: the hit result, the zone index and the trail-fill counter share it (three
    // locals rotate the caller-saved hand-out); unusedFrame only widens the frame to retail's
    s32 j;
    s16 angle;
    u_long unusedFrame[8];
    s32 gear;
    s32 ret;

    switch (pActor->command) {
    case 4:
        pActor->state = 0x10;
        pActor->command = 0;
        pActor->work.party.trailDelay = 1;
        g_GameState.gearRide[0] = 1;
        break;
    case 3:
        pActor->command = 0;
        pActor->state = 0x30;
        break;
    case 7:
        pActor->command = 0;
        pActor->work.party.trailDelay++;
        if (g_WorldMapQueuedCharacterCount == pActor->work.party.trailDelay) {
            pActor->state = 1;
            g_WorldMapMode = WORLD_MAP_MODE_GEARS;
            g_WorldMapZoneEntryCount = 0;
        }
        break;
    case 8:
        pActor->command = 0;
        pActor->state = 0x18;
        break;
    }

    switch (pActor->state) {
    case 0:
    case 1:
        gear = g_GameState.gearRide[0];
        if (gear == 1) {
            ret = WorldMapUpdateSlotTurnAndZoneEntry(pActor);
            switch (ret) {
            case WORLD_MAP_INPUT_ENTER_AREA:
                g_WorldMapLoopActive = 0;
                g_WorldMapAreaMode = WORLD_MAP_AREA_MODE_EXIT_TO_FIELD;
                break;
            case WORLD_MAP_INPUT_ENTER_ZONE:
                pActor->state = 8;
                break;
            case 4:
                if ((WorldMapGetTileKindValue(1, WorldMapGetTileHalfIndex(&pActor->pos)) << 16) != 0) {
                    pActor->state = 0x20;
                }
                break;
            default:
                if ((pActor->dir.vx == 0) & (pActor->dir.vy == 0) & (pActor->dir.vz == 0)) {
                    if ((s8)pActor->pSprite->flags_0xAC.bytes[3] != WORLD_MAP_ANIM_STAND) {
                        SpritePlayAnimation(pActor->pSprite, WORLD_MAP_ANIM_STAND);
                        WorldMapDeactivateSpriteGroup(WORLD_MAP_GEAR_SPRITE_GROUP_BASE + WORLD_MAP_SLOT_GEAR_FIRST);
                    }
                } else {
                    if ((s8)pActor->pSprite->flags_0xAC.bytes[3] != WORLD_MAP_ANIM_WALK) {
                        SpritePlayAnimation(pActor->pSprite, WORLD_MAP_ANIM_WALK);
                    }
                    WorldMapUpdateSpriteGroupFromActor(WORLD_MAP_GEAR_SPRITE_GROUP_BASE + WORLD_MAP_SLOT_GEAR_FIRST, pActor, (WorldMapScreenPos *)pScratch);
                }
                j = WorldMapResolveStep(&pActor->pos, &pActor->dir, (VECTOR *)&pScratch[0x24], pActor->moveSpeed << 12,
                                  g_WorldMapMode);
                if (j == 0) {
                    pActor->dir = *(VECTOR *)&pScratch[0x24];
                    j = WorldMapResolveStep(&pActor->pos, &pActor->dir, (VECTOR *)&pScratch[0x24], pActor->moveSpeed << 12,
                                      g_WorldMapMode);
                    if (j == 0) {
                        pActor->dir.vz = 0;
                        pActor->dir.vx = 0;
                    }
                }
                if (j == 1) {
                    WorldMapFindZoneAtPosition((VECTOR *)&pScratch[0x24], WORLD_MAP_GEAR_ZONE_RADIUS, WORLD_MAP_GEAR_ZONE_HEIGHT,
                                               &g_WorldMapZoneProximity, &g_WorldMapZoneId);
                    j = g_WorldMapZoneProximity;
                    if (g_WorldMapZoneId == WORLD_MAP_SLOT_VEHICLE) {
                        j += WORLD_MAP_ZONE_PROXIMITY_LEVEL_COUNT;
                    }
                    if (g_WorldMapZoneTrailFlags[j] != 0) {
                        pActor->pos = *(VECTOR *)&pScratch[0x24];
                        if ((pActor->dir.vx | pActor->dir.vz) != 0) {
                            i = (g_WorldMapTrailCursor + 1) & (WORLD_MAP_TRAIL_COUNT - 1);
                            pTrail = &g_WorldMapTrail[i];
                            g_WorldMapTrailCursor = i;
                            pTrail->pos = pActor->pos;
                            pTrail->angle = pActor->angle;
                            WorldMapUpdateEncounterTimers();
                        }
                    }
                } else {
                    WorldMapFindZoneAtPosition(&pActor->pos, WORLD_MAP_GEAR_ZONE_RADIUS, WORLD_MAP_GEAR_ZONE_HEIGHT, &g_WorldMapZoneProximity,
                                               &g_WorldMapZoneId);
                }
                WorldMapSelectAreaAtPosition(&pActor->pos, 1);
                pActor->dir.vx = pActor->dir.vy = pActor->dir.vz = 0;
                g_WorldMapScrollTarget = pActor->pos;
                g_WorldMapPlayerAngle = pActor->angle;
                break;
            }
            g_WorldMapZoneEntryCount = 0;
        } else {
            if ((s8)pActor->pSprite->flags_0xAC.bytes[3] != WORLD_MAP_GEAR_ANIM_UNRIDDEN) {
                SpritePlayAnimation(pActor->pSprite, WORLD_MAP_GEAR_ANIM_UNRIDDEN);
                WorldMapDeactivateSpriteGroup(WORLD_MAP_GEAR_SPRITE_GROUP_BASE + WORLD_MAP_SLOT_GEAR_FIRST);
            }
        }
        break;
    case 2:
        pActor->pos.vx = g_WorldMapSlots[WORLD_MAP_SLOT_VEHICLE].pos.vx;
        pActor->pos.vz = g_WorldMapSlots[WORLD_MAP_SLOT_VEHICLE].pos.vz;
        pActor->angle = g_WorldMapSlots[WORLD_MAP_SLOT_VEHICLE].angle;
        break;
    case 8:
        if (g_GameState.partyMembers[1] != CHARACTER_ID_NONE) {
            if (g_GameState.gearRide[1] == 1) {
                if (WorldMapStartSlot(WORLD_MAP_SLOT_GEAR_FIRST + 1, 1) != 0) {
                    pActor[1].targetSlot = g_WorldMapZoneId;
                    pActor->state++;
                }
            } else {
                WorldMapStartSlot(WORLD_MAP_SLOT_PARTY_FIRST + 1, 1);
                g_WorldMapSlots[WORLD_MAP_SLOT_PARTY_FIRST + 1].targetSlot = g_WorldMapZoneId;
                WorldMapStartSlot(WORLD_MAP_SLOT_GEAR_FIRST + 1, 8);
                pActor->state++;
            }
        } else {
            pActor->state++;
        }
        break;
    case 9:
        if (g_GameState.partyMembers[2] != CHARACTER_ID_NONE) {
            if (g_GameState.gearRide[2] == 1) {
                if (WorldMapStartSlot(WORLD_MAP_SLOT_GEAR_FIRST + 2, 1) != 0) {
                    pActor[2].targetSlot = g_WorldMapZoneId;
                    pActor->state++;
                }
            } else {
                WorldMapStartSlot(WORLD_MAP_SLOT_PARTY_FIRST + 2, 1);
                g_WorldMapSlots[WORLD_MAP_SLOT_PARTY_FIRST + 2].targetSlot = g_WorldMapZoneId;
                WorldMapStartSlot(WORLD_MAP_SLOT_GEAR_FIRST + 2, 8);
                pActor->state++;
            }
        } else {
            pActor->state++;
        }
        break;
    case 10:
        WorldMapBuildDirectionFromPositions(&pActor->pos, &g_WorldMapSlots[g_WorldMapZoneId].pos, &pActor->dir,
                                            &pActor->angle);
        pActor->work.party.targetX = g_WorldMapSlots[g_WorldMapZoneId].pos.vx >> 12;
        pActor->work.party.targetZ = g_WorldMapSlots[g_WorldMapZoneId].pos.vz >> 12;
        SpritePlayAnimation(pActor->pSprite, WORLD_MAP_ANIM_WALK);
        pActor->state++;
        // falls through
    case 11:
        if (WorldMapMoveActorTowardTarget(pActor) == WORLD_MAP_ARRIVED) {
            pActor->state++;
        }
        g_WorldMapScrollTarget = pActor->pos;
        g_WorldMapPlayerAngle = pActor->angle;
        WorldMapUpdateSpriteGroupFromActor(WORLD_MAP_GEAR_SPRITE_GROUP_BASE + WORLD_MAP_SLOT_GEAR_FIRST, pActor, (WorldMapScreenPos *)pScratch);
        break;
    case 12:
        if (WorldMapStartSlot(g_WorldMapZoneId, 4) != 0) {
            pActor->hidden = 1;
            pActor->state = 2;
            WorldMapDeactivateSpriteGroup(WORLD_MAP_GEAR_SPRITE_GROUP_BASE + WORLD_MAP_SLOT_GEAR_FIRST);
        }
        break;
    case 16:
        switch (g_WorldMapQueuedCharacterCount) {
        case 1:
            pActor->state = 1;
            break;
        case 2:
            if (g_GameState.gearRide[1] != 0) {
                pActor->state++;
            }
            break;
        case 3:
            if (g_GameState.gearRide[1] & g_GameState.gearRide[2]) {
                pActor->state++;
            }
            break;
        }
        break;
    case 17:
        if (g_GameState.partyMembers[1] == CHARACTER_ID_NONE) {
            pActor->state++;
        } else if (WorldMapStartSlot(WORLD_MAP_SLOT_GEAR_FIRST + 1, 5) != 0) {
            pActor->state++;
        }
        break;
    case 18:
        if ((g_GameState.partyMembers[2] == CHARACTER_ID_NONE) || (WorldMapStartSlot(WORLD_MAP_SLOT_GEAR_FIRST + 2, 5) != 0)) {
            pActor->state = 0x40;
        }
        break;
    case 24:
        if (((u8 *)&g_GameState.characterFlags)[index] == 7) {
            pActor->stateTimer = 1;
            pActor->state = 0x1A;
        } else {
            ((s16 *)pScratch)[0x50] = pActor->pos.vx >> 12;
            ((s16 *)pScratch)[0x51] = pActor->pos.vy >> 12;
            ((s16 *)pScratch)[0x52] = pActor->pos.vz >> 12;
            WorldMapInitSpriteGroupSprites(5, (SVECTOR *)&((s16 *)pScratch)[0x50], NULL);
            pActor->stateTimer = 8;
            pActor->state++;
        }
        break;
    case 25:
        pActor->stateTimer--;
        if (pActor->stateTimer <= 0) {
            pActor->hidden = 1;
            pActor->stateTimer = 0x10;
            pActor->state++;
        }
        break;
    case 26:
        pActor->stateTimer--;
        if (pActor->stateTimer <= 0) {
            SpritePlayAnimation(pActor->pSprite, WORLD_MAP_GEAR_ANIM_UNRIDDEN);
            pActor->hidden = 1;
            pActor->state = 2;
        }
        break;
    case 32:
        SpritePlayAnimation(pActor->pSprite, WORLD_MAP_ANIM_STAND);
        if (g_GameState.partyMembers[1] != CHARACTER_ID_NONE) {
            WorldMapStartSlot(WORLD_MAP_SLOT_GEAR_FIRST + 1, 2);
        }
        if (g_GameState.partyMembers[2] != CHARACTER_ID_NONE) {
            WorldMapStartSlot(WORLD_MAP_SLOT_GEAR_FIRST + 2, 2);
        }
        pActor->dir.vx = pActor->dir.vy = pActor->dir.vz = 0;
        pActor->state++;
        // falls through
    case 33:
        if (WorldMapStartSlot(WORLD_MAP_SLOT_PARTY_FIRST, 2) != 0) {
            g_WorldMapSlots[WORLD_MAP_SLOT_PARTY_FIRST].targetSlot = index;
            pActor->state++;
        }
        break;
    case 34:
        pActor->state = 0;
        break;
    case 48:
        WorldMapGetGameStatePosition(&pActor->pos);
        pActor->hidden = 0;
        angle = g_WorldMapSlots[WORLD_MAP_SLOT_VEHICLE].targetAngle;
        pActor->angle = angle;
        pScratch[0] = pActor->pos.vx + rcos(angle) * 0x60;
        pScratch[2] = pActor->pos.vz + (-rsin(pActor->angle)) * 0x60;
        WorldMapBuildDirectionFromPositions(&pActor->pos, (VECTOR *)pScratch, &pActor->dir, &pActor->angle);
        pActor->work.party.targetX = pScratch[0] >> 12;
        pActor->work.party.targetZ = pScratch[2] >> 12;
        SpritePlayAnimation(pActor->pSprite, WORLD_MAP_ANIM_WALK);
        pActor->state++;
        // falls through
    case 49:
        if (WorldMapMoveActorTowardTarget(pActor) == WORLD_MAP_ARRIVED) {
            SpritePlayAnimation(pActor->pSprite, WORLD_MAP_ANIM_STAND);
            pActor->dir.vx = pActor->dir.vy = pActor->dir.vz = 0;
            pActor->state++;
        }
        g_WorldMapScrollTarget = pActor->pos;
        g_WorldMapPlayerAngle = pActor->angle;
        break;
    case 64:
        break;
    case 50:
        pTrail = g_WorldMapTrail;
        g_WorldMapTrailCursor = 0;
        *(VECTOR *)&pScratch[0xC] = pActor->pos;
        *(u16 *)&pScratch[0x28] = pActor->angle;
        for (j = WORLD_MAP_TRAIL_COUNT - 1; j != -1; j--) {
            pTrail->pos = *(VECTOR *)&pScratch[0xC];
            pTrail->angle = *(u16 *)&pScratch[0x28];
            pTrail++;
        }
        pActor->state = 1;
        g_WorldMapMode = WORLD_MAP_MODE_GEARS;
        break;
    }

    if ((pActor->state != 2) && ((g_WorldMapMode == WORLD_MAP_MODE_GEARS) || (g_GameState.partyMembers[0] != CHARACTER_ID_CHUCHU))) {
        WorldMapAddShadow(WORLD_MAP_SHADOW_ENLARGED, &pActor->pos);
    }
    g_GameState.fieldScriptMemory[WORLD_MAP_VAR_PARTY_X(0)] = pActor->pos.vx >> 12;
    g_GameState.fieldScriptMemory[WORLD_MAP_VAR_PARTY_Z(0)] = pActor->pos.vz >> 12;
    *(u16 *)&g_GameState.partyActorAngles[0] = pActor->angle;
    return result;
}

int WorldMapInitPartyActor1(int index) {
    WorldMapSlot *pActor = &g_WorldMapSlots[index];
    s32 result = WorldMapInitPartyActorSlot(pActor, 1);
    s32 mode;

    pActor->dir.vx = pActor->dir.vy = pActor->dir.vz = 0;
    pActor->angle = ((WorldMapPartyAngles *)g_GameState.partyActorAngles)->angle[1];
    pActor->moveSpeed = WORLD_MAP_PARTY_GEAR_MOVE_SPEED;
    pActor->work.party.trailDelay = WORLD_MAP_GEAR1_TRAIL_DELAY;
    mode = g_WorldMapMode;
    pActor->work.party.drawAngle = pActor->angle;
    if (mode > 0) {
        if (mode < WORLD_MAP_MODE_FIRST_VEHICLE) {
            if (g_GameState.gearRide[1] == 1) {
                pActor->state = 1;
                pActor->pos.vx = g_WorldMapPlayerPosition.vx;
                pActor->pos.vz = g_WorldMapPlayerPosition.vz;
                pActor->pos.vy = WorldMapGetTilePlaneHeight(pActor->pos.vx, pActor->pos.vz);
                pActor->angle = g_WorldMapPlayerRotation;
            }
        } else if (mode < WORLD_MAP_MODE_COUNT) {
            pActor->state = 2;
            pActor->hidden = 1;
        }
    }
    g_GameState.fieldScriptMemory[WORLD_MAP_VAR_PARTY_X(1)] = pActor->pos.vx >> 12;
    g_GameState.fieldScriptMemory[WORLD_MAP_VAR_PARTY_Z(1)] = pActor->pos.vz >> 12;
    *(u16 *)&g_GameState.partyActorAngles[2] = pActor->angle;
    return result;
}

int WorldMapModeInitPartyActor1(int index) {
    WorldMapSlot *pActor = &g_WorldMapSlots[index];
    s32 result = WorldMapInitPartyActorSlot(pActor, 1);
    s32 mode = g_WorldMapMode;

    if (mode > 0) {
        if (mode < WORLD_MAP_MODE_FIRST_VEHICLE) {
            return result;
        }
        if (mode < WORLD_MAP_MODE_COUNT) {
            pActor->hidden = 1;
        }
    }
    return result;
}

int WorldMapInitPartyActorSprite1(int index) {
    WorldMapSlot *pActor = &g_WorldMapSlots[index];

    pActor->pSprite = SpriteAllocFromAnimFile(g_WorldMapActorAnimFiles[1], 0x100, 0x1FC, 0x160, 0x140, 0x40);
    SpritePlayAnimation(pActor->pSprite, WORLD_MAP_ANIM_STAND);
    SpriteSetScale(pActor->pSprite, WORLD_MAP_ACTOR_SPRITE_SCALE);
    pActor->pSprite->hasShadow = 0;
    pActor->pos.vx = g_GameState.fieldScriptMemory[WORLD_MAP_VAR_PARTY_X(1)] << 12;
    pActor->pos.vz = g_GameState.fieldScriptMemory[WORLD_MAP_VAR_PARTY_Z(1)] << 12;
    pActor->pos.vy = WorldMapGetTilePlaneHeight(pActor->pos.vx, pActor->pos.vz);
    pActor->hidden = 1;
    pActor->dir.vx = pActor->dir.vy = pActor->dir.vz = 0;
    pActor->moveSpeed = WORLD_MAP_PARTY_GEAR_MOVE_SPEED;
    pActor->angle = *(u16 *)&g_GameState.partyActorAngles[2];
    return WORLD_MAP_SLOT_STATE_UPDATE;
}

int WorldMapUpdateGearActorSlot(int index) {
    s32 *pScratch = (s32 *)PSX_SCRATCH;
    WorldMapSlot *pActor = &g_WorldMapSlots[index];
    WorldMapSlot *pTarget;
    WorldMapTrail *pTrail;
    s16 angle;
    s32 slot;

    switch (pActor->command) {
    case 1:
        pActor->state = 8;
        pTarget = &g_WorldMapSlots[pActor->targetSlot];
        pActor->command = 0;
        break;
    case 4:
        pActor->state = 0x40;
        pActor->command = 0;
        g_GameState.gearRide[index - WORLD_MAP_SLOT_GEAR_FIRST] = 1;
        break;
    case 5:
        pActor->command = 0;
        pActor->state = 0x10;
        break;
    case 2:
        pActor->command = 0;
        pActor->state = 0x20;
        break;
    case 8:
        pActor->command = 0;
        pActor->state = 0x18;
        break;
    case 3:
        pActor->command = 0;
        pActor->state = 0x30;
        break;
    }
    switch (pActor->state) {
    case 0:
    case 1:
        if (g_GameState.gearRide[index - WORLD_MAP_SLOT_GEAR_FIRST] == 1) {
            pTrail = &g_WorldMapTrail[(g_WorldMapTrailCursor - pActor->work.party.trailDelay) & (WORLD_MAP_TRAIL_COUNT - 1)];
            if ((pActor->pos.vx == pTrail->pos.vx) & (pActor->pos.vy == pTrail->pos.vy) &
                (pActor->pos.vz == pTrail->pos.vz)) {
                if ((s8)pActor->pSprite->flags_0xAC.bytes[3] != WORLD_MAP_ANIM_STAND) {
                    SpritePlayAnimation(pActor->pSprite, WORLD_MAP_ANIM_STAND);
                    WorldMapDeactivateSpriteGroup(index + WORLD_MAP_GEAR_SPRITE_GROUP_BASE);
                }
            } else {
                if ((s8)pActor->pSprite->flags_0xAC.bytes[3] != WORLD_MAP_ANIM_WALK) {
                    SpritePlayAnimation(pActor->pSprite, WORLD_MAP_ANIM_WALK);
                }
                WorldMapUpdateSpriteGroupFromActor(index + WORLD_MAP_GEAR_SPRITE_GROUP_BASE, pActor, (WorldMapScreenPos *)pScratch);
            }
            pActor->pos.vx = pTrail->pos.vx;
            pActor->pos.vy = pTrail->pos.vy;
            pActor->pos.vz = pTrail->pos.vz;
            pActor->angle = pTrail->angle;
        } else {
            if ((s8)pActor->pSprite->flags_0xAC.bytes[3] != WORLD_MAP_GEAR_ANIM_UNRIDDEN) {
                SpritePlayAnimation(pActor->pSprite, WORLD_MAP_GEAR_ANIM_UNRIDDEN);
                WorldMapDeactivateSpriteGroup(index + WORLD_MAP_GEAR_SPRITE_GROUP_BASE);
            }
        }
        break;
    case 2:
        pActor->pos.vx = g_WorldMapSlots[WORLD_MAP_SLOT_VEHICLE].pos.vx;
        pActor->pos.vz = g_WorldMapSlots[WORLD_MAP_SLOT_VEHICLE].pos.vz;
        pActor->angle = g_WorldMapSlots[WORLD_MAP_SLOT_VEHICLE].angle;
        break;
    case 8:
        WorldMapBuildDirectionFromPositions(&pActor->pos, &pTarget->pos, &pActor->dir, &pActor->angle);
        pActor->work.party.targetX = pTarget->pos.vx >> 12;
        pActor->work.party.targetZ = pTarget->pos.vz >> 12;
        SpritePlayAnimation(pActor->pSprite, WORLD_MAP_ANIM_WALK);
        pActor->state++;
        // falls through
    case 9:
        if (WorldMapMoveActorTowardTarget(pActor) == WORLD_MAP_ARRIVED) {
            pActor->state++;
        }
        WorldMapUpdateSpriteGroupFromActor(index + WORLD_MAP_GEAR_SPRITE_GROUP_BASE, pActor, (WorldMapScreenPos *)pScratch);
        break;
    case 10:
        if (WorldMapStartSlot(pActor->targetSlot, 4)) {
            pActor->hidden = 1;
            pActor->state = 2;
            WorldMapDeactivateSpriteGroup(index + WORLD_MAP_GEAR_SPRITE_GROUP_BASE);
        }
        break;
    case 16:
        pActor->work.party.targetX = g_WorldMapSlots[WORLD_MAP_SLOT_GEAR_FIRST].pos.vx;
        pActor->work.party.targetZ = g_WorldMapSlots[WORLD_MAP_SLOT_GEAR_FIRST].pos.vz;
        pScratch[0] = pActor->work.party.targetX - pActor->pos.vx;
        pScratch[2] = pActor->work.party.targetZ - pActor->pos.vz;
        pActor->angle = (ratan2(pScratch[2], pScratch[0]) + WORLD_MAP_ANGLE_QUARTER_TURN) & WORLD_MAP_ANGLE_MASK;
        pActor->dir.vx = rcos(pActor->angle);
        pActor->dir.vz = -rsin(pActor->angle);
        pActor->work.party.targetX >>= 12;
        pActor->work.party.targetZ >>= 12;
        SpritePlayAnimation(pActor->pSprite, WORLD_MAP_ANIM_WALK);
        pActor->state++;
        // falls through
    case 17:
        if (WorldMapMoveActorTowardTarget(pActor) == WORLD_MAP_ARRIVED) {
            pActor->state++;
        }
        break;
    case 18:
        if (WorldMapStartSlot(WORLD_MAP_SLOT_GEAR_FIRST, 7)) {
            pActor->state = 1;
        }
        break;
    case 24:
        if (g_GameState.partyMembers[index - WORLD_MAP_SLOT_GEAR_FIRST] == CHARACTER_ID_CHUCHU) {
            pActor->stateTimer = 1;
            pActor->state = 0x1A;
        } else {
            SVECTOR *pSpritePos = (SVECTOR *)&pScratch[0x28];

            pSpritePos->vx = pActor->pos.vx >> 12;
            pSpritePos->vy = pActor->pos.vy >> 12;
            pSpritePos->vz = pActor->pos.vz >> 12;
            WorldMapInitSpriteGroupSprites(index + 1, pSpritePos, 0);
            pActor->stateTimer = 8;
            pActor->state++;
        }
        break;
    case 25:
        if (--pActor->stateTimer <= 0) {
            pActor->hidden = 1;
            pActor->stateTimer = 0x10;
            pActor->state++;
        }
        break;
    case 26:
        if (--pActor->stateTimer <= 0) {
            SpritePlayAnimation(pActor->pSprite, WORLD_MAP_GEAR_ANIM_UNRIDDEN);
            pActor->hidden = 1;
            pActor->state = 2;
        }
        break;
    case 32:
        SpritePlayAnimation(pActor->pSprite, WORLD_MAP_ANIM_STAND);
        pActor->dir.vx = pActor->dir.vy = pActor->dir.vz = 0;
        pActor->state++;
        break;
    case 33:
        if (WorldMapStartSlot(index - (WORLD_MAP_SLOT_GEAR_FIRST - WORLD_MAP_SLOT_PARTY_FIRST), 2)) {
            g_WorldMapSlots[index - (WORLD_MAP_SLOT_GEAR_FIRST - WORLD_MAP_SLOT_PARTY_FIRST)].targetSlot = index;
            pActor->state++;
        }
        break;
    case 34:
        pActor->state = 0;
        break;
    case 48:
        WorldMapGetGameStatePosition(&pActor->pos);
        pActor->hidden = 0;
        angle = g_WorldMapSlots[WORLD_MAP_SLOT_VEHICLE].targetAngle;
        pActor->angle = angle;
        pScratch[0] = pActor->pos.vx + rcos(angle) * 0x60;
        pScratch[2] = pActor->pos.vz + (-rsin(pActor->angle)) * 0x60;
        WorldMapBuildDirectionFromPositions(&pActor->pos, (VECTOR *)pScratch, &pActor->dir, &pActor->angle);
        pActor->work.party.targetX = pScratch[0] >> 12;
        pActor->work.party.targetZ = pScratch[2] >> 12;
        SpritePlayAnimation(pActor->pSprite, WORLD_MAP_ANIM_WALK);
        pActor->state++;
        break;
    case 49:
        if (WorldMapMoveActorTowardTarget(pActor) == WORLD_MAP_ARRIVED) {
            SpritePlayAnimation(pActor->pSprite, WORLD_MAP_ANIM_STAND);
            pActor->dir.vx = pActor->dir.vy = pActor->dir.vz = 0;
            pActor->state++;
        }
        break;
    case 50:
        pActor->state = 1;
        break;
    case 64:
        break;
    }
    if (pActor->state != 2 &&
        (g_WorldMapMode == WORLD_MAP_MODE_GEARS || g_GameState.partyMembers[index - WORLD_MAP_SLOT_GEAR_FIRST] != CHARACTER_ID_CHUCHU)) {
        WorldMapAddShadow(WORLD_MAP_SHADOW_ENLARGED, &pActor->pos);
    }
    slot = index - WORLD_MAP_SLOT_GEAR_FIRST;
    g_GameState.fieldScriptMemory[WORLD_MAP_VAR_PARTY_X(slot)] = pActor->pos.vx >> 12;
    g_GameState.fieldScriptMemory[WORLD_MAP_VAR_PARTY_Z(slot)] = pActor->pos.vz >> 12;
    ((u16 *)&g_GameState.partyActorAngles)[index - WORLD_MAP_SLOT_GEAR_FIRST] = pActor->angle;
    return WORLD_MAP_SLOT_STATE_UPDATE;
}

int WorldMapInitPartyActor2(int index) {
    WorldMapSlot *pActor = &g_WorldMapSlots[index];
    s32 result = WorldMapInitPartyActorSlot(pActor, 2);
    s32 mode;

    pActor->dir.vx = pActor->dir.vy = pActor->dir.vz = 0;
    pActor->angle = ((WorldMapPartyAngles *)g_GameState.partyActorAngles)->angle[2];
    pActor->moveSpeed = WORLD_MAP_PARTY_GEAR_MOVE_SPEED;
    pActor->work.party.trailDelay = WORLD_MAP_GEAR2_TRAIL_DELAY;
    mode = g_WorldMapMode;
    pActor->work.party.drawAngle = pActor->angle;
    if (mode > 0) {
        if (mode < WORLD_MAP_MODE_FIRST_VEHICLE) {
            if (g_GameState.gearRide[2] == 1) {
                pActor->state = 1;
                pActor->pos.vx = g_WorldMapPlayerPosition.vx;
                pActor->pos.vz = g_WorldMapPlayerPosition.vz;
                pActor->pos.vy = WorldMapGetTilePlaneHeight(pActor->pos.vx, pActor->pos.vz);
                pActor->angle = g_WorldMapPlayerRotation;
            }
        } else if (mode < WORLD_MAP_MODE_COUNT) {
            pActor->state = 2;
            pActor->hidden = 1;
        }
    }
    g_GameState.fieldScriptMemory[WORLD_MAP_VAR_PARTY_X(2)] = pActor->pos.vx >> 12;
    g_GameState.fieldScriptMemory[WORLD_MAP_VAR_PARTY_Z(2)] = pActor->pos.vz >> 12;
    *(u16 *)&g_GameState.partyActorAngles[4] = pActor->angle;
    return result;
}

int WorldMapModeInitPartyActor2(int index) {
    WorldMapSlot *pActor = &g_WorldMapSlots[index];
    s32 result = WorldMapInitPartyActorSlot(pActor, 2);
    s32 mode = g_WorldMapMode;

    if (mode > 0) {
        if (mode < WORLD_MAP_MODE_FIRST_VEHICLE) {
            return result;
        }
        if (mode < WORLD_MAP_MODE_COUNT) {
            pActor->hidden = 1;
        }
    }
    return result;
}

int WorldMapInitPartyActorSprite2(int index) {
    WorldMapSlot *pActor = &g_WorldMapSlots[index];

    pActor->pSprite = SpriteAllocFromAnimFile(g_WorldMapActorAnimFiles[2], 0x100, 0x1FB, 0x280, 0x100, 0x40);
    SpritePlayAnimation(pActor->pSprite, WORLD_MAP_ANIM_STAND);
    SpriteSetScale(pActor->pSprite, WORLD_MAP_ACTOR_SPRITE_SCALE);
    pActor->pSprite->hasShadow = 0;
    pActor->pos.vx = g_GameState.fieldScriptMemory[WORLD_MAP_VAR_PARTY_X(2)] << 12;
    pActor->pos.vz = g_GameState.fieldScriptMemory[WORLD_MAP_VAR_PARTY_Z(2)] << 12;
    pActor->pos.vy = WorldMapGetTilePlaneHeight(pActor->pos.vx, pActor->pos.vz);
    pActor->hidden = 1;
    pActor->dir.vx = pActor->dir.vy = pActor->dir.vz = 0;
    pActor->moveSpeed = WORLD_MAP_PARTY_GEAR_MOVE_SPEED;
    pActor->angle = *(u16 *)&g_GameState.partyActorAngles[4];
    return WORLD_MAP_SLOT_STATE_UPDATE;
}
