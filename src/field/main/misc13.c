#include "common.h"
#include "field/actor.h"
#include "main/game.h"

// Unsized on purpose: a sized (small data) declaration changes how its address
// is formed.
extern s16 D_8006BE2C[];
extern s32 g_FieldPartyActorIndices[MAX_PARTY_MEMBERS];
extern s32 g_FieldCurActorIndex;
extern int GameCharacterGetGearID(int characterId);
extern void FieldSetGearModelAnimationForActor(int pSpriteData, int animationId, FieldActor* pActor);
extern void FieldParticleActorStop(int actorIndex, int mode);
extern void FieldScriptWritePartyMemberPosition(int partyIndex);
extern void func_800A0524(int dstActorIndex, int srcActorIndex);
extern void func_800ACFD0(s32);
extern void func_800AD4D4(s32);
extern void func_800AD978(s32);
extern s32 g_FieldSceneReloadFlags;
extern s32 g_FieldPartyActorSlots[MAX_PARTY_MEMBERS];

void func_800ACE24(void) {
    s32 i;

    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (D_8006BE2C[i] == g_pGameState->gearRide[i]) {
            D_8006BE2C[i] = 0;
        } else {
            D_8006BE2C[i] = 1;
        }
    }
    func_800AD978(0);
}

void func_800ACE90(void) {
    s32 i;

    D_8006BE2C[0] = D_8006BE2C[1] = D_8006BE2C[2] = 0;
    if (g_pGameState->gearRide[0] == 0) {
        for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
            if (g_pGameState->gearRide[i] == 0 && GameCharacterGetGearID(g_GamePartyMembers[i]) != CHARACTER_ID_NONE) {
                D_8006BE2C[i] = 1;
            }
        }
    } else {
        for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
            if (g_pGameState->gearRide[i] == 1 && GameCharacterGetGearID(g_GamePartyMembers[i]) != CHARACTER_ID_NONE) {
                D_8006BE2C[i] = 1;
            }
        }
    }
    func_800AD978(1);
}

// The actor array pointer as a lone one-member struct. Retail reloads it after
// each store through an actor (it is a member) but does not keep its address in
// a register, as cc1 does with the 16-byte FieldActorTable. The actor pointers
// passed to FieldSetGearModelAnimationForActor do come through the table's
// address.
typedef struct {
    FieldActor* actors;
} FieldActorRef; // Size: 0x4
extern FieldActorRef g_FieldActorRef __asm__("g_FieldActors");

void func_800ACFD0(s32 partyIndex) {
    void* pPartySpriteData;
    void* pSlotSpriteData;

    g_pGameState->gearRide[partyIndex] = 0;
    pPartySpriteData = g_FieldActorRef.actors[g_FieldPartyActorIndices[partyIndex]].pSpriteData;
    pSlotSpriteData = g_FieldActorRef.actors[g_FieldPartyActorSlots[partyIndex]].pSpriteData;
    g_FieldActorRef.actors[g_FieldPartyActorSlots[partyIndex]].pSpriteData = pPartySpriteData;
    g_FieldActorRef.actors[g_FieldPartyActorIndices[partyIndex]].pSpriteData = pSlotSpriteData;
    g_FieldActorRef.actors[g_FieldPartyActorIndices[partyIndex]].status =
        (g_FieldActorRef.actors[g_FieldPartyActorIndices[partyIndex]].status & 0xF07F) | 0x200;
    g_FieldActorRef.actors[g_FieldPartyActorIndices[partyIndex]].status &= ~0x20;
    g_FieldActorRef.actors[g_FieldPartyActorIndices[partyIndex]].pActorData->scriptFlags.flags &= ~1;
    func_800A0524(g_FieldPartyActorIndices[partyIndex], g_FieldPartyActorSlots[partyIndex]);
    ((SpriteData*)g_FieldActorRef.actors[g_FieldPartyActorSlots[partyIndex]].pSpriteData)->position.x =
        g_FieldActorRef.actors[g_FieldPartyActorSlots[partyIndex]].pActorData->position.vx;
    ((SpriteData*)g_FieldActorRef.actors[g_FieldPartyActorSlots[partyIndex]].pSpriteData)->position.y =
        g_FieldActorRef.actors[g_FieldPartyActorSlots[partyIndex]].pActorData->position.vy;
    ((SpriteData*)g_FieldActorRef.actors[g_FieldPartyActorSlots[partyIndex]].pSpriteData)->position.z =
        g_FieldActorRef.actors[g_FieldPartyActorSlots[partyIndex]].pActorData->position.vz;
    g_FieldActorRef.actors[g_FieldPartyActorSlots[partyIndex]].pActorData->scriptFlags.flags |= 0x400;
    g_FieldActorRef.actors[g_FieldPartyActorSlots[partyIndex]].pActorData->scriptFlags.flags &= ~0x300;
    g_FieldActorRef.actors[g_FieldPartyActorIndices[partyIndex]].pActorData->scriptFlags.flags &= ~0x1800;
    g_FieldActorRef.actors[g_FieldPartyActorSlots[partyIndex]].pActorData->scriptFlags.flags &= ~0x1800;
    g_FieldActorRef.actors[g_FieldPartyActorIndices[partyIndex]].pActorData->rotation.vz =
        g_FieldActorRef.actors[g_FieldPartyActorSlots[partyIndex]].pActorData->rotation.vz;
    g_FieldActorRef.actors[g_FieldPartyActorIndices[partyIndex]].pActorData->rotation.vy =
        g_FieldActorRef.actors[g_FieldPartyActorSlots[partyIndex]].pActorData->rotation.vy;
    g_FieldActorRef.actors[g_FieldPartyActorIndices[partyIndex]].pActorData->curAnimationId =
        g_FieldActorRef.actors[g_FieldPartyActorIndices[partyIndex]].pActorData->defaultAnimationId;
    g_FieldActorRef.actors[g_FieldPartyActorSlots[partyIndex]].pActorData->curAnimationId =
        g_FieldActorRef.actors[g_FieldPartyActorSlots[partyIndex]].pActorData->defaultAnimationId;
    FieldSetGearModelAnimationForActor((int)g_FieldActorRef.actors[g_FieldPartyActorIndices[partyIndex]].pSpriteData, 6,
                                       &g_FieldActors[g_FieldPartyActorIndices[partyIndex]]);
    FieldSetGearModelAnimationForActor(
        (int)g_FieldActorRef.actors[g_FieldPartyActorSlots[partyIndex]].pSpriteData,
        g_FieldActorRef.actors[g_FieldPartyActorSlots[partyIndex]].pActorData->defaultAnimationId,
        &g_FieldActors[g_FieldPartyActorSlots[partyIndex]]);
    FieldScriptWritePartyMemberPosition(partyIndex);
    FieldParticleActorStop(g_FieldPartyActorIndices[partyIndex], 0);
}

void func_800AD4D4(s32 partyIndex) {
    void* pSpriteData;

    pSpriteData = g_FieldActorRef.actors[g_FieldCurActorIndex].pSpriteData;
    g_FieldActorRef.actors[g_FieldCurActorIndex].pSpriteData =
        g_FieldActorRef.actors[g_FieldPartyActorSlots[partyIndex]].pSpriteData;
    g_FieldActorRef.actors[g_FieldPartyActorSlots[partyIndex]].pSpriteData = pSpriteData;
    ((SpriteData*)g_FieldActorRef.actors[g_FieldPartyActorSlots[partyIndex]].pSpriteData)->position.x =
        g_FieldActorRef.actors[g_FieldPartyActorSlots[partyIndex]].pActorData->position.vx;
    ((SpriteData*)g_FieldActorRef.actors[g_FieldPartyActorSlots[partyIndex]].pSpriteData)->position.y =
        g_FieldActorRef.actors[g_FieldPartyActorSlots[partyIndex]].pActorData->position.vy;
    ((SpriteData*)g_FieldActorRef.actors[g_FieldPartyActorSlots[partyIndex]].pSpriteData)->position.z =
        g_FieldActorRef.actors[g_FieldPartyActorSlots[partyIndex]].pActorData->position.vz;
    g_FieldActorRef.actors[g_FieldCurActorIndex].status |= 0x20;
    g_FieldActorRef.actors[g_FieldPartyActorSlots[partyIndex]].pActorData->scriptFlags.flags |= 0x200;
    g_FieldActorRef.actors[g_FieldPartyActorSlots[partyIndex]].pActorData->scriptFlags.flags &= ~0x500;
    g_pGameState->gearRide[partyIndex] = 1;
    g_FieldActorRef.actors[g_FieldPartyActorIndices[partyIndex]].pActorData->scriptFlags.flags &= ~0x1800;
    g_FieldActorRef.actors[g_FieldPartyActorSlots[partyIndex]].pActorData->scriptFlags.flags &= ~0x1800;
    g_FieldActorRef.actors[g_FieldPartyActorIndices[partyIndex]].pActorData->curAnimationId =
        g_FieldActorRef.actors[g_FieldPartyActorIndices[partyIndex]].pActorData->defaultAnimationId;
    g_FieldActorRef.actors[g_FieldPartyActorSlots[partyIndex]].pActorData->curAnimationId =
        g_FieldActorRef.actors[g_FieldPartyActorSlots[partyIndex]].pActorData->defaultAnimationId;
    FieldSetGearModelAnimationForActor(
        (int)g_FieldActorRef.actors[g_FieldPartyActorIndices[partyIndex]].pSpriteData,
        g_FieldActorRef.actors[g_FieldPartyActorIndices[partyIndex]].pActorData->defaultAnimationId,
        &g_FieldActors[g_FieldPartyActorIndices[partyIndex]]);
    FieldSetGearModelAnimationForActor(
        (int)g_FieldActorRef.actors[g_FieldPartyActorSlots[partyIndex]].pSpriteData,
        g_FieldActorRef.actors[g_FieldPartyActorSlots[partyIndex]].pActorData->defaultAnimationId,
        &g_FieldActors[g_FieldPartyActorSlots[partyIndex]]);
    FieldParticleActorStop(g_FieldPartyActorIndices[partyIndex], 0);
    FieldScriptWritePartyMemberPosition(partyIndex);
}

void func_800AD898(void) {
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

void func_800AD978(s32 arg0) {
    s32 i;

    if (g_FieldSceneReloadFlags != 0) {
        for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
            if (g_FieldPartyActorSlots[i] != ACTOR_ID_INVALID && D_8006BE2C[i] == 1) {
                g_FieldCurActorIndex = g_FieldPartyActorIndices[i];
                if (g_pGameState->gearRide[i] == 0) {
                    if (arg0 != 0) {
                        func_800AD4D4(i);
                    } else {
                        func_800ACFD0(i);
                    }
                } else {
                    if (arg0 == 0) {
                        func_800AD4D4(i);
                    } else {
                        func_800ACFD0(i);
                    }
                }
            }
        }
    }
}
