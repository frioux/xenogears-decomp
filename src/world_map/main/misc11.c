#include "common.h"
#include "main/game.h"
#include "psyq/libgte.h"
#include "world_map/world_map.h"

extern WorldMapSlot *g_WorldMapSlots;

typedef struct {
    /* 0x000 */ undefined32 pad000[40]; // 0x000..0x09F
    /* 0x0A0 */ s16 x;
    /* 0x0A2 */ s16 y;
    /* 0x0A4 */ s16 z;
    /* 0x0A6 */ undefined16 pad0A6;
    /* 0x0A8 */ s16 rotX;
    /* 0x0AA */ s16 rotY;
    /* 0x0AC */ s16 rotZ;
    /* 0x0AE */ undefined16 pad0AE;
} WorldMapScreenPos; // Size: 0xB0

typedef struct {
    /* 0x00 */ s16 id;
    /* 0x02 */ undefined16 pad02;
    /* 0x04 */ s32 x;
    /* 0x08 */ s32 y;
    /* 0x0C */ s32 z;
    /* 0x10 */ s32 height;
    /* 0x14 */ s16 radius;
    /* 0x16 */ undefined16 pad16;
} WorldMapZoneEntry; // Size: 0x18

typedef struct {
    /* 0x00 */ WorldMapVec vec;
    /* 0x10 */ u16 angle;
    /* 0x12 */ u16 pad12;
} WorldMapTrail; // Size: 0x14

extern WorldMapZoneEntry g_WorldMapZoneEntries[];
extern void WorldMapWrapDeltaScaled(WorldMapPos *);
extern s32 WorldMapInitPartyActorSlot(WorldMapSlot *, s32);
extern void WorldMapInitSpriteGroupSprites(s32, void *, void *);
extern void WorldMapGetGameStatePosition(void *);
extern void WorldMapDeactivateSpriteGroup(s32);
extern s16 WorldMapGetTileHalfIndex(void *);
extern s32 WorldMapGetTilePlaneHeight(s32, s32);
extern WorldMapActorSprite *SpriteAllocFromAnimFile(void *, s16, s16, s16, s16, s16);
extern void SpritePlayAnimation(void *, s32);
extern void SpriteSetScale(void *, s16);
extern void WorldMapWrapPosition(void *);
extern s32 rcos(s32);
extern s32 rsin(s32);
extern void WorldMapBuildDirectionFromPositions(WorldMapPos *, WorldMapPos *, s32 *, s16 *);
extern s32 WorldMapStartSlot(s32, s32);
extern WorldMapTrail g_WorldMapTrail[];
extern u16 g_WorldMapPlayerAngle;
extern s16 g_WorldMapTrailCursor;
extern s32 WorldMapUpdateSlotTurnAndAreaEntry(WorldMapSlot *);
extern s32 WorldMapUpdateSlotTurnAndZoneEntry(WorldMapSlot *);
extern s16 WorldMapGetTileKindValue(s16, s16);
extern s32 WorldMapResolveStep(s32 *, s32 *, s32 *, s32, s32);
extern s32 WorldMapSelectAreaAtPosition(WorldMapPos *, s32);
extern void WorldMapFindZoneAtPosition(WorldMapPos *, s32, s32, u8 *, u8 *);
extern void WorldMapUpdateSpriteGroupFromActor(s32, WorldMapSlot *, WorldMapScreenPos *);
extern int WorldMapMoveActorTowardTarget(WorldMapSlot *);

// Tail of world_map/main/misc11, split at file 0x1C874 (config/world_map.yaml) so that
// this run owns the .rodata range [0xCBC, 0xDE0) and its jump tables keep retail's
// offsets.
//
// The two gotos pin retail's block order [dispatch][result = 3][case 1][shared 4-store
// tail]; writing 'result = 3' inside case 1 instead lets cc1 cross-jump the tail and
// keep the survivor there (95.87%). Case 7 shares case 5's body: retail's table sends 7
// to the case-5 block, not to case 3's.
s32 WorldMapInitPartyActorSlot(WorldMapSlot *pActor, s32 index) {
    s32 kind = g_GameState.partyMembers[index] != CHARACTER_ID_NONE;
    s32 result = 1;

    if ((g_GameState.fieldScriptMemory[0x15 + index * 3] & 0x3FFF) >= 0x400) {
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
        result = 3;
        goto setZero;
    case 1:
        if (g_GameState.characters[g_GameState.partyMembers[index]].gearId == GEAR_ID_NONE) {
            goto setResultThree;
        }
        WorldMapInitActorSpriteBySlot(pActor, index);
    setZero:
        pActor->hidden = 1;
        pActor->y = 0;
        pActor->z = 0;
        pActor->x = 0;
        break;
    case 3:
        WorldMapInitActorSpriteBySlot(pActor, index);
        pActor->hidden = 0;
        pActor->x = g_GameState.fieldScriptMemory[0x16 + index * 3] << 12;
        pActor->z = g_GameState.fieldScriptMemory[0x17 + index * 3] << 12;
        pActor->y = WorldMapGetTilePlaneHeight(pActor->x, pActor->z);
        break;
    case 5:
    case 7:
        WorldMapInitActorSpriteBySlot(pActor, index);
        pActor->hidden = 0;
        pActor->x = g_WorldMapPlayerPosition.vx;
        pActor->z = g_WorldMapPlayerPosition.vz;
        pActor->y = WorldMapGetTilePlaneHeight(pActor->x, pActor->z);
        g_GameState.fieldScriptMemory[0x15 + index * 3] = 0x400;
        break;
    }
    return result;
}

// The gear arm sits AFTER the mode<8 test in retail, reached by a forward branch, and the
// state arm after that, reached by a 'j' - so both arms are labelled and jumped to rather
// than written as an else-if chain, which cc1 lays out arm-first (89.86%, 436 bytes).
// The party angles are read through WorldMapPartyAngles: as a member access the load stays
// after the three direction clears, as retail has it.
s32 WorldMapInitPartyActor0(int index) {
    WorldMapSlot *pActor = &g_WorldMapSlots[index];
    s32 result = WorldMapInitPartyActorSlot(pActor, 0);
    WorldMapTrail *pTrail;
    s32 mode;
    s32 i;

    pActor->dirX = pActor->dirY = pActor->dirZ = 0;
    pActor->angle = ((WorldMapPartyAngles *)g_GameState.partyActorAngles)->angle[0];
    pActor->moveSpeed = 0xC;
    pActor->work.party.drawAngle = pActor->angle;
    mode = g_WorldMapMode;
    if (mode > 0) {
        if (mode < 4) {
            goto gear;
        }
        if (mode >= 8) {
            goto done;
        }
        goto setState;
    gear:
        if (g_GameState.gearRide[0] == 1) {
            pActor->state = 1;
            pActor->x = g_WorldMapPlayerPosition.vx;
            pActor->z = g_WorldMapPlayerPosition.vz;
            pActor->y = WorldMapGetTilePlaneHeight(pActor->x, pActor->z);
            pActor->angle = g_WorldMapPlayerRotation;
            g_WorldMapScrollTarget = *(VECTOR *)&pActor->x;
            g_WorldMapPlayerAngle = pActor->angle;
            g_WorldMapTrailCursor = 0;
            for (i = 0, pTrail = g_WorldMapTrail; i < WORLD_MAP_TRAIL_COUNT; i++, pTrail++) {
                pTrail->vec = *(WorldMapVec *)&pActor->x;
                pTrail->angle = pActor->angle;
            }
        }
    }
    goto done;
setState:
    pActor->state = 2;
    pActor->hidden = 1;
done:
    g_GameState.fieldScriptMemory[0x16] = pActor->x >> 12;
    g_GameState.fieldScriptMemory[0x17] = pActor->z >> 12;
    *(u16 *)&g_GameState.partyActorAngles[0] = pActor->angle;
    return result;
}

int WorldMapModeInitPartyActor0(int index) {
    WorldMapSlot *pActor = &g_WorldMapSlots[index];
    s32 result = WorldMapInitPartyActorSlot(pActor, 0);
    s32 mode = g_WorldMapMode;

    if (mode > 0) {
        if (mode < 4) {
            return result;
        }
        if (mode < 8) {
            pActor->hidden = 1;
        }
    }
    return result;
}

int WorldMapInitPartyActorSprite0(int index) {
    WorldMapSlot *pActor = &g_WorldMapSlots[index];

    pActor->pSprite = SpriteAllocFromAnimFile(g_WorldMapActorAnimFiles[0], 0x100, 0x1FD, 0x140, 0x140, 0x40);
    SpritePlayAnimation(pActor->pSprite, 0);
    SpriteSetScale(pActor->pSprite, 0x2000);
    pActor->pSprite->flags &= ~4;
    pActor->x = g_GameState.fieldScriptMemory[0x16] << 12;
    pActor->z = g_GameState.fieldScriptMemory[0x17] << 12;
    pActor->y = WorldMapGetTilePlaneHeight(pActor->x, pActor->z);
    pActor->hidden = 1;
    pActor->dirX = pActor->dirY = pActor->dirZ = 0;
    pActor->moveSpeed = 0xC;
    pActor->angle = *(u16 *)&g_GameState.partyActorAngles[0];
    return 1;
}

int WorldMapUpdateLeaderGearActorSlot(int index) {
    s32 result = 1;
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
            g_WorldMapMode = 2;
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
            case 1:
                g_WorldMapLoopActive = 0;
                g_WorldMapAreaMode = 0;
                break;
            case 3:
                pActor->state = 8;
                break;
            case 4:
                if ((WorldMapGetTileKindValue(1, WorldMapGetTileHalfIndex(&pActor->x)) << 16) != 0) {
                    pActor->state = 0x20;
                }
                break;
            default:
                if ((pActor->dirX == 0) & (pActor->dirY == 0) & (pActor->dirZ == 0)) {
                    if (pActor->pSprite->animId != 0) {
                        SpritePlayAnimation(pActor->pSprite, 0);
                        WorldMapDeactivateSpriteGroup(0x2C);
                    }
                } else {
                    if (pActor->pSprite->animId != 1) {
                        SpritePlayAnimation(pActor->pSprite, 1);
                    }
                    WorldMapUpdateSpriteGroupFromActor(0x2C, pActor, (WorldMapScreenPos *)pScratch);
                }
                j = WorldMapResolveStep(&pActor->x, &pActor->dirX, &pScratch[0x24], pActor->moveSpeed << 12,
                                  g_WorldMapMode);
                if (j == 0) {
                    *(WorldMapVec *)&pActor->dirX = *(WorldMapVec *)&pScratch[0x24];
                    j = WorldMapResolveStep(&pActor->x, &pActor->dirX, &pScratch[0x24], pActor->moveSpeed << 12,
                                      g_WorldMapMode);
                    if (j == 0) {
                        pActor->dirZ = 0;
                        pActor->dirX = 0;
                    }
                }
                if (j == 1) {
                    WorldMapFindZoneAtPosition((WorldMapPos *)&pScratch[0x24], 0x18, 0x30,
                                               &g_WorldMapZoneProximity, &g_WorldMapZoneId);
                    j = g_WorldMapZoneProximity;
                    if (g_WorldMapZoneId == 7) {
                        j += 3;
                    }
                    if (g_WorldMapZoneTrailFlags[j] != 0) {
                        *(WorldMapVec *)&pActor->x = *(WorldMapVec *)&pScratch[0x24];
                        if ((pActor->dirX | pActor->dirZ) != 0) {
                            i = (g_WorldMapTrailCursor + 1) & 0x1F;
                            pTrail = &g_WorldMapTrail[i];
                            g_WorldMapTrailCursor = i;
                            pTrail->vec = *(WorldMapVec *)&pActor->x;
                            pTrail->angle = pActor->angle;
                            WorldMapUpdateEncounterTimers();
                        }
                    }
                } else {
                    WorldMapFindZoneAtPosition((WorldMapPos *)&pActor->x, 0x18, 0x30, &g_WorldMapZoneProximity,
                                               &g_WorldMapZoneId);
                }
                WorldMapSelectAreaAtPosition((WorldMapPos *)&pActor->x, 1);
                pActor->dirX = pActor->dirY = pActor->dirZ = 0;
                g_WorldMapScrollTarget = *(VECTOR *)&pActor->x;
                g_WorldMapPlayerAngle = pActor->angle;
                break;
            }
            g_WorldMapZoneEntryCount = 0;
        } else {
            if (pActor->pSprite->animId != 3) {
                SpritePlayAnimation(pActor->pSprite, 3);
                WorldMapDeactivateSpriteGroup(0x2C);
            }
        }
        break;
    case 2:
        pActor->x = g_WorldMapSlots[7].x;
        pActor->z = g_WorldMapSlots[7].z;
        pActor->angle = g_WorldMapSlots[7].angle;
        break;
    case 8:
        if (g_GameState.partyMembers[1] != CHARACTER_ID_NONE) {
            if (g_GameState.gearRide[1] == 1) {
                if (WorldMapStartSlot(5, 1) != 0) {
                    pActor[1].targetSlot = g_WorldMapZoneId;
                    pActor->state++;
                }
            } else {
                WorldMapStartSlot(2, 1);
                g_WorldMapSlots[2].targetSlot = g_WorldMapZoneId;
                WorldMapStartSlot(5, 8);
                pActor->state++;
            }
        } else {
            pActor->state++;
        }
        break;
    case 9:
        if (g_GameState.partyMembers[2] != CHARACTER_ID_NONE) {
            if (g_GameState.gearRide[2] == 1) {
                if (WorldMapStartSlot(6, 1) != 0) {
                    pActor[2].targetSlot = g_WorldMapZoneId;
                    pActor->state++;
                }
            } else {
                WorldMapStartSlot(3, 1);
                g_WorldMapSlots[3].targetSlot = g_WorldMapZoneId;
                WorldMapStartSlot(6, 8);
                pActor->state++;
            }
        } else {
            pActor->state++;
        }
        break;
    case 10:
        WorldMapBuildDirectionFromPositions(&pActor->x, &g_WorldMapSlots[g_WorldMapZoneId].x, &pActor->dirX,
                                            &pActor->angle);
        pActor->work.party.targetX = g_WorldMapSlots[g_WorldMapZoneId].x >> 12;
        pActor->work.party.targetZ = g_WorldMapSlots[g_WorldMapZoneId].z >> 12;
        SpritePlayAnimation(pActor->pSprite, 1);
        pActor->state++;
        // falls through
    case 11:
        if (WorldMapMoveActorTowardTarget(pActor) == 3) {
            pActor->state++;
        }
        g_WorldMapScrollTarget = *(VECTOR *)&pActor->x;
        g_WorldMapPlayerAngle = pActor->angle;
        WorldMapUpdateSpriteGroupFromActor(0x2C, pActor, (WorldMapScreenPos *)pScratch);
        break;
    case 12:
        if (WorldMapStartSlot(g_WorldMapZoneId, 4) != 0) {
            pActor->hidden = 1;
            pActor->state = 2;
            WorldMapDeactivateSpriteGroup(0x2C);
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
        } else if (WorldMapStartSlot(5, 5) != 0) {
            pActor->state++;
        }
        break;
    case 18:
        if ((g_GameState.partyMembers[2] == CHARACTER_ID_NONE) || (WorldMapStartSlot(6, 5) != 0)) {
            pActor->state = 0x40;
        }
        break;
    case 24:
        if (((u8 *)&g_GameState.characterFlags)[index] == 7) {
            pActor->stateTimer = 1;
            pActor->state = 0x1A;
        } else {
            ((s16 *)pScratch)[0x50] = pActor->x >> 12;
            ((s16 *)pScratch)[0x51] = pActor->y >> 12;
            ((s16 *)pScratch)[0x52] = pActor->z >> 12;
            WorldMapInitSpriteGroupSprites(5, &((s16 *)pScratch)[0x50], NULL);
            pActor->stateTimer = 8;
            pActor->state++;
        }
        break;
    case 25:
        pActor->stateTimer--;
        if ((s16)pActor->stateTimer <= 0) {
            pActor->hidden = 1;
            pActor->stateTimer = 0x10;
            pActor->state++;
        }
        break;
    case 26:
        pActor->stateTimer--;
        if ((s16)pActor->stateTimer <= 0) {
            SpritePlayAnimation(pActor->pSprite, 3);
            pActor->hidden = 1;
            pActor->state = 2;
        }
        break;
    case 32:
        SpritePlayAnimation(pActor->pSprite, 0);
        if (g_GameState.partyMembers[1] != CHARACTER_ID_NONE) {
            WorldMapStartSlot(5, 2);
        }
        if (g_GameState.partyMembers[2] != CHARACTER_ID_NONE) {
            WorldMapStartSlot(6, 2);
        }
        pActor->dirX = pActor->dirY = pActor->dirZ = 0;
        pActor->state++;
        // falls through
    case 33:
        if (WorldMapStartSlot(1, 2) != 0) {
            g_WorldMapSlots[1].targetSlot = index;
            pActor->state++;
        }
        break;
    case 34:
        pActor->state = 0;
        break;
    case 48:
        WorldMapGetGameStatePosition(&pActor->x);
        pActor->hidden = 0;
        angle = g_WorldMapSlots[7].targetAngle;
        pActor->angle = angle;
        pScratch[0] = pActor->x + rcos(angle) * 0x60;
        pScratch[2] = pActor->z + (-rsin(pActor->angle)) * 0x60;
        WorldMapBuildDirectionFromPositions(&pActor->x, (WorldMapPos *)pScratch, &pActor->dirX, &pActor->angle);
        pActor->work.party.targetX = pScratch[0] >> 12;
        pActor->work.party.targetZ = pScratch[2] >> 12;
        SpritePlayAnimation(pActor->pSprite, 1);
        pActor->state++;
        // falls through
    case 49:
        if (WorldMapMoveActorTowardTarget(pActor) == 3) {
            SpritePlayAnimation(pActor->pSprite, 0);
            pActor->dirX = pActor->dirY = pActor->dirZ = 0;
            pActor->state++;
        }
        g_WorldMapScrollTarget = *(VECTOR *)&pActor->x;
        g_WorldMapPlayerAngle = pActor->angle;
        break;
    case 64:
        break;
    case 50:
        pTrail = g_WorldMapTrail;
        g_WorldMapTrailCursor = 0;
        *(WorldMapVec *)&pScratch[0xC] = *(WorldMapVec *)&pActor->x;
        *(u16 *)&pScratch[0x28] = pActor->angle;
        for (j = 0x1F; j != -1; j--) {
            pTrail->vec = *(WorldMapVec *)&pScratch[0xC];
            pTrail->angle = *(u16 *)&pScratch[0x28];
            pTrail++;
        }
        pActor->state = 1;
        g_WorldMapMode = 2;
        break;
    }

    if ((pActor->state != 2) && ((g_WorldMapMode == 2) || (g_GameState.partyMembers[0] != 7))) {
        WorldMapAddShadow(1, &pActor->x);
    }
    g_GameState.fieldScriptMemory[0x16] = pActor->x >> 12;
    g_GameState.fieldScriptMemory[0x17] = pActor->z >> 12;
    *(u16 *)&g_GameState.partyActorAngles[0] = pActor->angle;
    return result;
}

int WorldMapInitPartyActor1(int index) {
    WorldMapSlot *pActor = &g_WorldMapSlots[index];
    s32 result = WorldMapInitPartyActorSlot(pActor, 1);
    s32 mode;

    pActor->dirX = pActor->dirY = pActor->dirZ = 0;
    pActor->angle = ((WorldMapPartyAngles *)g_GameState.partyActorAngles)->angle[1];
    pActor->moveSpeed = 0xC;
    pActor->work.party.trailDelay = 0xF;
    mode = g_WorldMapMode;
    pActor->work.party.drawAngle = pActor->angle;
    if (mode > 0) {
        if (mode < 4) {
            if (g_GameState.gearRide[1] == 1) {
                pActor->state = 1;
                pActor->x = g_WorldMapPlayerPosition.vx;
                pActor->z = g_WorldMapPlayerPosition.vz;
                pActor->y = WorldMapGetTilePlaneHeight(pActor->x, pActor->z);
                pActor->angle = g_WorldMapPlayerRotation;
            }
        } else if (mode < 8) {
            pActor->state = 2;
            pActor->hidden = 1;
        }
    }
    g_GameState.fieldScriptMemory[0x19] = pActor->x >> 12;
    g_GameState.fieldScriptMemory[0x1A] = pActor->z >> 12;
    *(u16 *)&g_GameState.partyActorAngles[2] = pActor->angle;
    return result;
}

int WorldMapModeInitPartyActor1(int index) {
    WorldMapSlot *pActor = &g_WorldMapSlots[index];
    s32 result = WorldMapInitPartyActorSlot(pActor, 1);
    s32 mode = g_WorldMapMode;

    if (mode > 0) {
        if (mode < 4) {
            return result;
        }
        if (mode < 8) {
            pActor->hidden = 1;
        }
    }
    return result;
}

int WorldMapInitPartyActorSprite1(int index) {
    WorldMapSlot *pActor = &g_WorldMapSlots[index];

    pActor->pSprite = SpriteAllocFromAnimFile(g_WorldMapActorAnimFiles[1], 0x100, 0x1FC, 0x160, 0x140, 0x40);
    SpritePlayAnimation(pActor->pSprite, 0);
    SpriteSetScale(pActor->pSprite, 0x2000);
    pActor->pSprite->flags &= ~4;
    pActor->x = g_GameState.fieldScriptMemory[0x19] << 12;
    pActor->z = g_GameState.fieldScriptMemory[0x1A] << 12;
    pActor->y = WorldMapGetTilePlaneHeight(pActor->x, pActor->z);
    pActor->hidden = 1;
    pActor->dirX = pActor->dirY = pActor->dirZ = 0;
    pActor->moveSpeed = 0xC;
    pActor->angle = *(u16 *)&g_GameState.partyActorAngles[2];
    return 1;
}

// 100% (445 insns / 1780 bytes = retail's exact size; the only differing rows are the two
// jtbl_/.rodata table operands, which is this overlay's owned-table form - check_bin OK).
// Ported from the matched twin WorldMapUpdateActorSlot: same command/state machine family.
// Measured constraints: the state switch is 65 entries only because case 64 (state 0x40) is a
// live case whose body is the exit; the 0x30 arm (case 48) does NOT fall through into 49
// (retail jumps to the shared state store); the countdowns are (s16)--pActor->stateTimer <= 0 (u16
// field read with lhu, so the test is signed); slot = index - 4 must stay an s32 local
// (folding it into the constant costs the addiu and adds an sll/sra pair). The scratchpad is
// the one argument area: +0x0 is the WorldMapPos and WorldMapScreenPos the calls read, +0xA0
// is the SVECTOR WorldMapInitSpriteGroupSprites takes.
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
        g_GameState.gearRide[index - 4] = 1;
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
        if (g_GameState.gearRide[index - 4] == 1) {
            pTrail = &g_WorldMapTrail[(g_WorldMapTrailCursor - pActor->work.party.trailDelay) & 0x1F];
            if ((pActor->x == pTrail->vec.x) & (pActor->y == pTrail->vec.y) &
                (pActor->z == pTrail->vec.z)) {
                if (pActor->pSprite->animId != 0) {
                    SpritePlayAnimation(pActor->pSprite, 0);
                    WorldMapDeactivateSpriteGroup(index + 0x28);
                }
            } else {
                if (pActor->pSprite->animId != 1) {
                    SpritePlayAnimation(pActor->pSprite, 1);
                }
                WorldMapUpdateSpriteGroupFromActor(index + 0x28, pActor, (WorldMapScreenPos *)pScratch);
            }
            pActor->x = pTrail->vec.x;
            pActor->y = pTrail->vec.y;
            pActor->z = pTrail->vec.z;
            pActor->angle = pTrail->angle;
        } else {
            if (pActor->pSprite->animId != 3) {
                SpritePlayAnimation(pActor->pSprite, 3);
                WorldMapDeactivateSpriteGroup(index + 0x28);
            }
        }
        break;
    case 2:
        pActor->x = g_WorldMapSlots[7].x;
        pActor->z = g_WorldMapSlots[7].z;
        pActor->angle = g_WorldMapSlots[7].angle;
        break;
    case 8:
        WorldMapBuildDirectionFromPositions(&pActor->x, &pTarget->x, &pActor->dirX, &pActor->angle);
        pActor->work.party.targetX = pTarget->x >> 12;
        pActor->work.party.targetZ = pTarget->z >> 12;
        SpritePlayAnimation(pActor->pSprite, 1);
        pActor->state++;
        // falls through
    case 9:
        if (WorldMapMoveActorTowardTarget(pActor) == 3) {
            pActor->state++;
        }
        WorldMapUpdateSpriteGroupFromActor(index + 0x28, pActor, (WorldMapScreenPos *)pScratch);
        break;
    case 10:
        if (WorldMapStartSlot(pActor->targetSlot, 4)) {
            pActor->hidden = 1;
            pActor->state = 2;
            WorldMapDeactivateSpriteGroup(index + 0x28);
        }
        break;
    case 16:
        pActor->work.party.targetX = g_WorldMapSlots[4].x;
        pActor->work.party.targetZ = g_WorldMapSlots[4].z;
        pScratch[0] = pActor->work.party.targetX - pActor->x;
        pScratch[2] = pActor->work.party.targetZ - pActor->z;
        pActor->angle = (ratan2(pScratch[2], pScratch[0]) + 0x400) & 0xFFF;
        pActor->dirX = rcos(pActor->angle);
        pActor->dirZ = -rsin(pActor->angle);
        pActor->work.party.targetX >>= 12;
        pActor->work.party.targetZ >>= 12;
        SpritePlayAnimation(pActor->pSprite, 1);
        pActor->state++;
        // falls through
    case 17:
        if (WorldMapMoveActorTowardTarget(pActor) == 3) {
            pActor->state++;
        }
        break;
    case 18:
        if (WorldMapStartSlot(4, 7)) {
            pActor->state = 1;
        }
        break;
    case 24:
        if (g_GameState.partyMembers[index - 4] == 7) {
            pActor->stateTimer = 1;
            pActor->state = 0x1A;
        } else {
            SVECTOR *pSpritePos = (SVECTOR *)&pScratch[0x28];

            pSpritePos->vx = pActor->x >> 12;
            pSpritePos->vy = pActor->y >> 12;
            pSpritePos->vz = pActor->z >> 12;
            WorldMapInitSpriteGroupSprites(index + 1, pSpritePos, 0);
            pActor->stateTimer = 8;
            pActor->state++;
        }
        break;
    case 25:
        if ((s16)--pActor->stateTimer <= 0) {
            pActor->hidden = 1;
            pActor->stateTimer = 0x10;
            pActor->state++;
        }
        break;
    case 26:
        if ((s16)--pActor->stateTimer <= 0) {
            SpritePlayAnimation(pActor->pSprite, 3);
            pActor->hidden = 1;
            pActor->state = 2;
        }
        break;
    case 32:
        SpritePlayAnimation(pActor->pSprite, 0);
        pActor->dirX = pActor->dirY = pActor->dirZ = 0;
        pActor->state++;
        break;
    case 33:
        if (WorldMapStartSlot(index - 3, 2)) {
            g_WorldMapSlots[index - 3].targetSlot = index;
            pActor->state++;
        }
        break;
    case 34:
        pActor->state = 0;
        break;
    case 48:
        WorldMapGetGameStatePosition(&pActor->x);
        pActor->hidden = 0;
        angle = g_WorldMapSlots[7].targetAngle;
        pActor->angle = angle;
        pScratch[0] = pActor->x + rcos(angle) * 0x60;
        pScratch[2] = pActor->z + (-rsin(pActor->angle)) * 0x60;
        WorldMapBuildDirectionFromPositions(&pActor->x, (WorldMapPos *)pScratch, &pActor->dirX, &pActor->angle);
        pActor->work.party.targetX = pScratch[0] >> 12;
        pActor->work.party.targetZ = pScratch[2] >> 12;
        SpritePlayAnimation(pActor->pSprite, 1);
        pActor->state++;
        break;
    case 49:
        if (WorldMapMoveActorTowardTarget(pActor) == 3) {
            SpritePlayAnimation(pActor->pSprite, 0);
            pActor->dirX = pActor->dirY = pActor->dirZ = 0;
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
        (g_WorldMapMode == 2 || g_GameState.partyMembers[index - 4] != 7)) {
        WorldMapAddShadow(1, &pActor->x);
    }
    slot = index - 4;
    g_GameState.fieldScriptMemory[0x16 + slot * 3] = pActor->x >> 12;
    g_GameState.fieldScriptMemory[0x17 + slot * 3] = pActor->z >> 12;
    ((u16 *)&g_GameState.partyActorAngles)[index - 4] = pActor->angle;
    return 1;
}

int WorldMapInitPartyActor2(int index) {
    WorldMapSlot *pActor = &g_WorldMapSlots[index];
    s32 result = WorldMapInitPartyActorSlot(pActor, 2);
    s32 mode;

    pActor->dirX = pActor->dirY = pActor->dirZ = 0;
    pActor->angle = ((WorldMapPartyAngles *)g_GameState.partyActorAngles)->angle[2];
    pActor->moveSpeed = 0xC;
    pActor->work.party.trailDelay = 0x1F;
    mode = g_WorldMapMode;
    pActor->work.party.drawAngle = pActor->angle;
    if (mode > 0) {
        if (mode < 4) {
            if (g_GameState.gearRide[2] == 1) {
                pActor->state = 1;
                pActor->x = g_WorldMapPlayerPosition.vx;
                pActor->z = g_WorldMapPlayerPosition.vz;
                pActor->y = WorldMapGetTilePlaneHeight(pActor->x, pActor->z);
                pActor->angle = g_WorldMapPlayerRotation;
            }
        } else if (mode < 8) {
            pActor->state = 2;
            pActor->hidden = 1;
        }
    }
    g_GameState.fieldScriptMemory[0x1C] = pActor->x >> 12;
    g_GameState.fieldScriptMemory[0x1D] = pActor->z >> 12;
    *(u16 *)&g_GameState.partyActorAngles[4] = pActor->angle;
    return result;
}

int WorldMapModeInitPartyActor2(int index) {
    WorldMapSlot *pActor = &g_WorldMapSlots[index];
    s32 result = WorldMapInitPartyActorSlot(pActor, 2);
    s32 mode = g_WorldMapMode;

    if (mode > 0) {
        if (mode < 4) {
            return result;
        }
        if (mode < 8) {
            pActor->hidden = 1;
        }
    }
    return result;
}

int WorldMapInitPartyActorSprite2(int index) {
    WorldMapSlot *pActor = &g_WorldMapSlots[index];

    pActor->pSprite = SpriteAllocFromAnimFile(g_WorldMapActorAnimFiles[2], 0x100, 0x1FB, 0x280, 0x100, 0x40);
    SpritePlayAnimation(pActor->pSprite, 0);
    SpriteSetScale(pActor->pSprite, 0x2000);
    pActor->pSprite->flags &= ~4;
    pActor->x = g_GameState.fieldScriptMemory[0x1C] << 12;
    pActor->z = g_GameState.fieldScriptMemory[0x1D] << 12;
    pActor->y = WorldMapGetTilePlaneHeight(pActor->x, pActor->z);
    pActor->hidden = 1;
    pActor->dirX = pActor->dirY = pActor->dirZ = 0;
    pActor->moveSpeed = 0xC;
    pActor->angle = *(u16 *)&g_GameState.partyActorAngles[4];
    return 1;
}
