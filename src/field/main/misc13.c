#include "common.h"
#include "field/actor.h"
#include "field/world.h"
#include "field/state.h"
#include "main/game.h"
#include "field/main.h"
#include "field/particles.h"
#include "field/script_vm.h"

extern void FieldSetActorAnimation(SpriteData* pSprite, int animationId, FieldActor* pActor);
extern void FieldPartyMemberLeaveGear(s32);
extern void FieldPartyUpdateGearRides(s32);

void FieldPartyApplyGearRideChanges(void) {
    s32 i;

    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (g_FieldPartyGearRideSnapshot[i] == g_pGameState->gearRide[i]) {
            g_FieldPartyGearRideSnapshot[i] = 0;
        } else {
            g_FieldPartyGearRideSnapshot[i] = 1;
        }
    }
    FieldPartyUpdateGearRides(FALSE);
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
    FieldPartyUpdateGearRides(TRUE);
}

void FieldPartyMemberLeaveGear(s32 partyIndex) {
    void* pPartySpriteData;
    void* pSlotSpriteData;

    g_pGameState->gearRide[partyIndex] = 0;
    pPartySpriteData = g_FieldActors[g_FieldPartyGearActorIndices[partyIndex]].pSpriteData;
    pSlotSpriteData = g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pSpriteData;
    g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pSpriteData = pPartySpriteData;
    g_FieldActors[g_FieldPartyGearActorIndices[partyIndex]].pSpriteData = pSlotSpriteData;
    g_FieldActors[g_FieldPartyGearActorIndices[partyIndex]].status =
        (g_FieldActors[g_FieldPartyGearActorIndices[partyIndex]].status & 0xF07F) | 0x200;
    g_FieldActors[g_FieldPartyGearActorIndices[partyIndex]].status &= ~ACTOR_STATUS_INVISIBLE;
    g_FieldActors[g_FieldPartyGearActorIndices[partyIndex]].pActorData->scriptFlags.flags &= ~FIELD_SCRIPT_FLAG_DISABLED;
    FieldActorCopyTransform(g_FieldPartyGearActorIndices[partyIndex], g_FieldPartyActorSlots[partyIndex]);
    g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pSpriteData->position.x =
        g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pActorData->position.vx;
    g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pSpriteData->position.y =
        g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pActorData->position.vy;
    g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pSpriteData->position.z =
        g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pActorData->position.vz;
    g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pActorData->scriptFlags.flags |= FIELD_SCRIPT_FLAG_TYPE_PLAYER;
    g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pActorData->scriptFlags.flags &= ~(FIELD_SCRIPT_FLAG_TYPE_PEOPLE | FIELD_SCRIPT_FLAG_TYPE_ROBOT);
    g_FieldActors[g_FieldPartyGearActorIndices[partyIndex]].pActorData->scriptFlags.flags &= ~(FIELD_SCRIPT_FLAG_JUMPING | 0x1000);
    g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pActorData->scriptFlags.flags &= ~(FIELD_SCRIPT_FLAG_JUMPING | 0x1000);
    g_FieldActors[g_FieldPartyGearActorIndices[partyIndex]].pActorData->rotation.vz =
        g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pActorData->rotation.vz;
    g_FieldActors[g_FieldPartyGearActorIndices[partyIndex]].pActorData->rotation.vy =
        g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pActorData->rotation.vy;
    g_FieldActors[g_FieldPartyGearActorIndices[partyIndex]].pActorData->curAnimationId =
        g_FieldActors[g_FieldPartyGearActorIndices[partyIndex]].pActorData->defaultAnimationId;
    g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pActorData->curAnimationId =
        g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pActorData->defaultAnimationId;
    FieldSetActorAnimation(g_FieldActors[g_FieldPartyGearActorIndices[partyIndex]].pSpriteData, 6,
                                       &g_FieldActors[g_FieldPartyGearActorIndices[partyIndex]]);
    FieldSetActorAnimation(
        g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pSpriteData,
        g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pActorData->defaultAnimationId,
        &g_FieldActors[g_FieldPartyActorSlots[partyIndex]]);
    FieldScriptWritePartyMemberPosition(partyIndex);
    FieldParticleActorStop(g_FieldPartyGearActorIndices[partyIndex], PARTICLE_STOP_EMITTING);
}

void FieldPartyMemberBoardGear(s32 partyIndex) {
    void* pSpriteData;

    pSpriteData = g_FieldActors[g_FieldCurActorIndex].pSpriteData;
    g_FieldActors[g_FieldCurActorIndex].pSpriteData =
        g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pSpriteData;
    g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pSpriteData = pSpriteData;
    g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pSpriteData->position.x =
        g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pActorData->position.vx;
    g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pSpriteData->position.y =
        g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pActorData->position.vy;
    g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pSpriteData->position.z =
        g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pActorData->position.vz;
    g_FieldActors[g_FieldCurActorIndex].status |= ACTOR_STATUS_INVISIBLE;
    g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pActorData->scriptFlags.flags |= FIELD_SCRIPT_FLAG_TYPE_ROBOT;
    g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pActorData->scriptFlags.flags &= ~(FIELD_SCRIPT_FLAG_TYPE_PEOPLE | FIELD_SCRIPT_FLAG_TYPE_PLAYER);
    g_pGameState->gearRide[partyIndex] = 1;
    g_FieldActors[g_FieldPartyGearActorIndices[partyIndex]].pActorData->scriptFlags.flags &= ~(FIELD_SCRIPT_FLAG_JUMPING | 0x1000);
    g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pActorData->scriptFlags.flags &= ~(FIELD_SCRIPT_FLAG_JUMPING | 0x1000);
    g_FieldActors[g_FieldPartyGearActorIndices[partyIndex]].pActorData->curAnimationId =
        g_FieldActors[g_FieldPartyGearActorIndices[partyIndex]].pActorData->defaultAnimationId;
    g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pActorData->curAnimationId =
        g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pActorData->defaultAnimationId;
    FieldSetActorAnimation(
        g_FieldActors[g_FieldPartyGearActorIndices[partyIndex]].pSpriteData,
        g_FieldActors[g_FieldPartyGearActorIndices[partyIndex]].pActorData->defaultAnimationId,
        &g_FieldActors[g_FieldPartyGearActorIndices[partyIndex]]);
    FieldSetActorAnimation(
        g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pSpriteData,
        g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pActorData->defaultAnimationId,
        &g_FieldActors[g_FieldPartyActorSlots[partyIndex]]);
    FieldParticleActorStop(g_FieldPartyGearActorIndices[partyIndex], PARTICLE_STOP_EMITTING);
    FieldScriptWritePartyMemberPosition(partyIndex);
}

void FieldPartyRestoreGearFlags(void) {
    s32 i;

    if (g_FieldSceneReloadFlags != 0) {
        for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
            if (g_FieldPartyActorSlots[i] != ACTOR_ID_INVALID && g_pGameState->gearRide[i] == 1) {
                g_FieldActors[g_FieldPartyActorSlots[i]].pActorData->scriptFlags.flags |= FIELD_SCRIPT_FLAG_TYPE_ROBOT;
                g_FieldActors[g_FieldPartyActorSlots[i]].pActorData->scriptFlags.flags &= ~(FIELD_SCRIPT_FLAG_TYPE_PEOPLE | FIELD_SCRIPT_FLAG_TYPE_PLAYER);
            }
        }
    }
}

void FieldPartyUpdateGearRides(s32 toggleRide) {
    s32 i;

    if (g_FieldSceneReloadFlags != 0) {
        for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
            if (g_FieldPartyActorSlots[i] != ACTOR_ID_INVALID && g_FieldPartyGearRideSnapshot[i] == 1) {
                g_FieldCurActorIndex = g_FieldPartyGearActorIndices[i];
                if (g_pGameState->gearRide[i] == 0) {
                    if (toggleRide != FALSE) {
                        FieldPartyMemberBoardGear(i);
                    } else {
                        FieldPartyMemberLeaveGear(i);
                    }
                } else {
                    if (toggleRide == FALSE) {
                        FieldPartyMemberBoardGear(i);
                    } else {
                        FieldPartyMemberLeaveGear(i);
                    }
                }
            }
        }
    }
}
