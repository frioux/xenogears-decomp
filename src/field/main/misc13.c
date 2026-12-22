#include "common.h"
#include "field/actor.h"
#include "field/world.h"
#include "field/state.h"
#include "main/game.h"

// Unsized on purpose: a sized (small data) declaration changes how its address
// is formed.
extern s16 g_FieldPartyGearRideSnapshot[];
extern s32 g_FieldPartyActorIndices[MAX_PARTY_MEMBERS];
extern s32 g_FieldCurActorIndex;
extern int GameCharacterGetGearID(int characterId);
extern void FieldSetGearModelAnimationForActor(int pSpriteData, int animationId, FieldActor* pActor);
extern void FieldParticleActorStop(int actorIndex, int mode);
extern void FieldScriptWritePartyMemberPosition(int partyIndex);
extern void FieldActorCopyTransform(int dstActorIndex, int srcActorIndex);
extern void FieldPartyMemberLeaveGear(s32);
extern void FieldPartyMemberBoardGear(s32);
extern void FieldPartyUpdateGearRides(s32);
extern s32 g_FieldPartyActorSlots[MAX_PARTY_MEMBERS];

void FieldPartyApplyGearRideChanges(void) {
    s32 i;

    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (g_FieldPartyGearRideSnapshot[i] == g_pGameState->gearRide[i]) {
            g_FieldPartyGearRideSnapshot[i] = 0;
        } else {
            g_FieldPartyGearRideSnapshot[i] = 1;
        }
    }
    FieldPartyUpdateGearRides(0);
}

void FieldPartyToggleGears(void) {
    s32 i;

    g_FieldPartyGearRideSnapshot[0] = g_FieldPartyGearRideSnapshot[1] = g_FieldPartyGearRideSnapshot[2] = 0;
    if (g_pGameState->gearRide[0] == 0) {
        for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
            if (g_pGameState->gearRide[i] == 0 && GameCharacterGetGearID(g_GamePartyMembers[i]) != CHARACTER_ID_NONE) {
                g_FieldPartyGearRideSnapshot[i] = 1;
            }
        }
    } else {
        for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
            if (g_pGameState->gearRide[i] == 1 && GameCharacterGetGearID(g_GamePartyMembers[i]) != CHARACTER_ID_NONE) {
                g_FieldPartyGearRideSnapshot[i] = 1;
            }
        }
    }
    FieldPartyUpdateGearRides(1);
}


void FieldPartyMemberLeaveGear(s32 partyIndex) {
    void* pPartySpriteData;
    void* pSlotSpriteData;

    g_pGameState->gearRide[partyIndex] = 0;
    pPartySpriteData = g_FieldActors[g_FieldPartyActorIndices[partyIndex]].pSpriteData;
    pSlotSpriteData = g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pSpriteData;
    g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pSpriteData = pPartySpriteData;
    g_FieldActors[g_FieldPartyActorIndices[partyIndex]].pSpriteData = pSlotSpriteData;
    g_FieldActors[g_FieldPartyActorIndices[partyIndex]].status =
        (g_FieldActors[g_FieldPartyActorIndices[partyIndex]].status & 0xF07F) | 0x200;
    g_FieldActors[g_FieldPartyActorIndices[partyIndex]].status &= ~0x20;
    g_FieldActors[g_FieldPartyActorIndices[partyIndex]].pActorData->scriptFlags.flags &= ~1;
    FieldActorCopyTransform(g_FieldPartyActorIndices[partyIndex], g_FieldPartyActorSlots[partyIndex]);
    ((SpriteData*)g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pSpriteData)->position.x =
        g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pActorData->position.vx;
    ((SpriteData*)g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pSpriteData)->position.y =
        g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pActorData->position.vy;
    ((SpriteData*)g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pSpriteData)->position.z =
        g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pActorData->position.vz;
    g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pActorData->scriptFlags.flags |= 0x400;
    g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pActorData->scriptFlags.flags &= ~0x300;
    g_FieldActors[g_FieldPartyActorIndices[partyIndex]].pActorData->scriptFlags.flags &= ~0x1800;
    g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pActorData->scriptFlags.flags &= ~0x1800;
    g_FieldActors[g_FieldPartyActorIndices[partyIndex]].pActorData->rotation.vz =
        g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pActorData->rotation.vz;
    g_FieldActors[g_FieldPartyActorIndices[partyIndex]].pActorData->rotation.vy =
        g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pActorData->rotation.vy;
    g_FieldActors[g_FieldPartyActorIndices[partyIndex]].pActorData->curAnimationId =
        g_FieldActors[g_FieldPartyActorIndices[partyIndex]].pActorData->defaultAnimationId;
    g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pActorData->curAnimationId =
        g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pActorData->defaultAnimationId;
    FieldSetGearModelAnimationForActor((int)g_FieldActors[g_FieldPartyActorIndices[partyIndex]].pSpriteData, 6,
                                       &g_FieldActors[g_FieldPartyActorIndices[partyIndex]]);
    FieldSetGearModelAnimationForActor(
        (int)g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pSpriteData,
        g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pActorData->defaultAnimationId,
        &g_FieldActors[g_FieldPartyActorSlots[partyIndex]]);
    FieldScriptWritePartyMemberPosition(partyIndex);
    FieldParticleActorStop(g_FieldPartyActorIndices[partyIndex], 0);
}

void FieldPartyMemberBoardGear(s32 partyIndex) {
    void* pSpriteData;

    pSpriteData = g_FieldActors[g_FieldCurActorIndex].pSpriteData;
    g_FieldActors[g_FieldCurActorIndex].pSpriteData =
        g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pSpriteData;
    g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pSpriteData = pSpriteData;
    ((SpriteData*)g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pSpriteData)->position.x =
        g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pActorData->position.vx;
    ((SpriteData*)g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pSpriteData)->position.y =
        g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pActorData->position.vy;
    ((SpriteData*)g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pSpriteData)->position.z =
        g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pActorData->position.vz;
    g_FieldActors[g_FieldCurActorIndex].status |= 0x20;
    g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pActorData->scriptFlags.flags |= 0x200;
    g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pActorData->scriptFlags.flags &= ~0x500;
    g_pGameState->gearRide[partyIndex] = 1;
    g_FieldActors[g_FieldPartyActorIndices[partyIndex]].pActorData->scriptFlags.flags &= ~0x1800;
    g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pActorData->scriptFlags.flags &= ~0x1800;
    g_FieldActors[g_FieldPartyActorIndices[partyIndex]].pActorData->curAnimationId =
        g_FieldActors[g_FieldPartyActorIndices[partyIndex]].pActorData->defaultAnimationId;
    g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pActorData->curAnimationId =
        g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pActorData->defaultAnimationId;
    FieldSetGearModelAnimationForActor(
        (int)g_FieldActors[g_FieldPartyActorIndices[partyIndex]].pSpriteData,
        g_FieldActors[g_FieldPartyActorIndices[partyIndex]].pActorData->defaultAnimationId,
        &g_FieldActors[g_FieldPartyActorIndices[partyIndex]]);
    FieldSetGearModelAnimationForActor(
        (int)g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pSpriteData,
        g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pActorData->defaultAnimationId,
        &g_FieldActors[g_FieldPartyActorSlots[partyIndex]]);
    FieldParticleActorStop(g_FieldPartyActorIndices[partyIndex], 0);
    FieldScriptWritePartyMemberPosition(partyIndex);
}

void FieldPartyRestoreGearFlags(void) {
    s32 i;

    if (g_FieldSceneReloadFlags != 0) {
        for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
            if (g_FieldPartyActorSlots[i] != ACTOR_ID_INVALID && g_pGameState->gearRide[i] == 1) {
                g_FieldActors[g_FieldPartyActorSlots[i]].pActorData->scriptFlags.flags |= 0x200;
                g_FieldActors[g_FieldPartyActorSlots[i]].pActorData->scriptFlags.flags &= ~0x500;
            }
        }
    }
}

void FieldPartyUpdateGearRides(s32 boardUnriddenMembers) {
    s32 i;

    if (g_FieldSceneReloadFlags != 0) {
        for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
            if (g_FieldPartyActorSlots[i] != ACTOR_ID_INVALID && g_FieldPartyGearRideSnapshot[i] == 1) {
                g_FieldCurActorIndex = g_FieldPartyActorIndices[i];
                if (g_pGameState->gearRide[i] == 0) {
                    if (boardUnriddenMembers != 0) {
                        FieldPartyMemberBoardGear(i);
                    } else {
                        FieldPartyMemberLeaveGear(i);
                    }
                } else {
                    if (boardUnriddenMembers == 0) {
                        FieldPartyMemberBoardGear(i);
                    } else {
                        FieldPartyMemberLeaveGear(i);
                    }
                }
            }
        }
    }
}
