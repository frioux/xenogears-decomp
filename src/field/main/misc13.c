#include "common.h"
#include "main/game.h"
#include "field/actor.h"

// Unsized on purpose: a sized (small data) declaration changes how its address is formed.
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
            if (g_pGameState->gearRide[i] == 0 &&
                GameCharacterGetGearID(g_GamePartyMembers[i]) != CHARACTER_ID_NONE) {
                D_8006BE2C[i] = 1;
            }
        }
    } else {
        for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
            if (g_pGameState->gearRide[i] == 1 &&
                GameCharacterGetGearID(g_GamePartyMembers[i]) != CHARACTER_ID_NONE) {
                D_8006BE2C[i] = 1;
            }
        }
    }
    func_800AD978(1);
}

// Array view of g_FieldActors: keeps its address in a register across a pair of calls.
extern FieldActor* g_FieldActorsTable[] __asm__("g_FieldActors");

// 98.34%, retail's size (321 insns). Only residual: $s1/$s2 swap (the &g_FieldPartyActorIndices[i]
// base). Probes that match: a do {} while (0) around flags &= ~1 .. the rotation.vz copy, an empty one
// before `leader =` in the rotation.vy copy, one around the last FieldSetGearModelAnimationForActor, and
// reading the actor table through a `FieldActor* volatile*`. Lead: the source behind them ends blocks
// there (inline per-step helpers or macros). Ruled out: direct member expressions for the rotation
// copies, an inline position copy, &g_FieldActors[i] for the leader pointers.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/field/nonmatchings/main/misc13", func_800ACFD0);
#else
void func_800ACFD0(s32 partyIndex) {
    FieldActor* pCurrent;
    ActorData* pActorData;
    void* pSpriteData;
    FieldActor** ppActors = g_FieldActorsTable;
    s32 follower;
    s32 leader;
    FieldActor* pActors;

    g_pGameState->gearRide[partyIndex] = 0;
    pActors = g_FieldActors;
    pCurrent = (FieldActor*)(g_FieldPartyActorIndices[partyIndex] * sizeof(FieldActor) + (s32)pActors);
    pSpriteData = pActors[g_FieldPartyActorSlots[partyIndex]].pSpriteData;
    pActors[g_FieldPartyActorSlots[partyIndex]].pSpriteData = pCurrent->pSpriteData;
    g_FieldActors[g_FieldPartyActorIndices[partyIndex]].pSpriteData = pSpriteData;
    {
        FieldActor* pFollower = (FieldActor*)(g_FieldPartyActorIndices[partyIndex] * sizeof(FieldActor) + (s32)g_FieldActors);
        pFollower->status = (pFollower->status & 0xF07F) | 0x200;
    }
    g_FieldActors[g_FieldPartyActorIndices[partyIndex]].status &= ~0x20;
    g_FieldActors[g_FieldPartyActorIndices[partyIndex]].pActorData->scriptFlags.flags &= ~1;
    func_800A0524(g_FieldPartyActorIndices[partyIndex], g_FieldPartyActorSlots[partyIndex]);
    {
        FieldActor* pLeader = (FieldActor*)(g_FieldPartyActorSlots[partyIndex] * sizeof(FieldActor) + (s32)g_FieldActors);
        ((SpriteData*)pLeader->pSpriteData)->position.x = pLeader->pActorData->position.vx;
    }
    {
        FieldActor* pLeader = (FieldActor*)(g_FieldPartyActorSlots[partyIndex] * sizeof(FieldActor) + (s32)g_FieldActors);
        ((SpriteData*)pLeader->pSpriteData)->position.y = pLeader->pActorData->position.vy;
    }
    {
        FieldActor* pLeader = (FieldActor*)(g_FieldPartyActorSlots[partyIndex] * sizeof(FieldActor) + (s32)g_FieldActors);
        ((SpriteData*)pLeader->pSpriteData)->position.z = pLeader->pActorData->position.vz;
    }
    g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pActorData->scriptFlags.flags |= 0x400;
    g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pActorData->scriptFlags.flags &= ~0x300;
    g_FieldActors[g_FieldPartyActorIndices[partyIndex]].pActorData->scriptFlags.flags &= ~0x1800;
    g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pActorData->scriptFlags.flags &= ~0x1800;
    follower = g_FieldPartyActorIndices[partyIndex];
    pActors = g_FieldActors;
    leader = g_FieldPartyActorSlots[partyIndex];
    pActors[follower].pActorData->rotation.vz = pActors[leader].pActorData->rotation.vz;
    follower = g_FieldPartyActorIndices[partyIndex];
    pActors = g_FieldActors;
    leader = g_FieldPartyActorSlots[partyIndex];
    pActors[follower].pActorData->rotation.vy = pActors[leader].pActorData->rotation.vy;
    pActorData = g_FieldActors[g_FieldPartyActorIndices[partyIndex]].pActorData;
    pActorData->curAnimationId = pActorData->defaultAnimationId;
    pActorData = g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pActorData;
    pActorData->curAnimationId = pActorData->defaultAnimationId;
    {
        FieldActor* pArg;
        FieldActor* pFollower;
        pArg = &(*ppActors)[g_FieldPartyActorIndices[partyIndex]];
        pFollower = (FieldActor*)(g_FieldPartyActorIndices[partyIndex] * sizeof(FieldActor) + (s32)g_FieldActors);
        FieldSetGearModelAnimationForActor((int)pFollower->pSpriteData, 6, pArg);
    }
    {
        FieldActor* pLeader = (FieldActor*)(g_FieldPartyActorSlots[partyIndex] * sizeof(FieldActor) + (s32)g_FieldActors);
        FieldSetGearModelAnimationForActor((int)pLeader->pSpriteData, pLeader->pActorData->defaultAnimationId,
                                           &(*ppActors)[g_FieldPartyActorSlots[partyIndex]]);
    }
    FieldScriptWritePartyMemberPosition(partyIndex);
    FieldParticleActorStop(g_FieldPartyActorIndices[partyIndex], 0);
}
#endif

// 98.67%, one instruction short of retail's 241: retail stores position.z (with a nop before it)
// ahead of the next g_FieldActors load, ours moves the store past it. Probes that match: an empty
// do {} while (0) after the three position copies, plus reading the actor table through a
// `FieldActor* volatile*`. Lead: the three copies are probably one inline or macro that ends a block.
// Ruled out: an inline position copy, &g_FieldActors[i] for the leader pointers.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/field/nonmatchings/main/misc13", func_800AD4D4);
#else
void func_800AD4D4(s32 partyIndex) {
    FieldActor* pCurrent;
    ActorData* pActorData;
    void* pSpriteData;
    FieldActor** ppActors = g_FieldActorsTable;
    FieldActor* pActors;

    pActors = g_FieldActors;
    pCurrent = (FieldActor*)(g_FieldCurActorIndex * sizeof(FieldActor) + (s32)pActors);
    pSpriteData = pCurrent->pSpriteData;
    pCurrent->pSpriteData = pActors[g_FieldPartyActorSlots[partyIndex]].pSpriteData;
    g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pSpriteData = pSpriteData;
    {
        FieldActor* pLeader = (FieldActor*)(g_FieldPartyActorSlots[partyIndex] * sizeof(FieldActor) + (s32)g_FieldActors);
        ((SpriteData*)pLeader->pSpriteData)->position.x = pLeader->pActorData->position.vx;
    }
    {
        FieldActor* pLeader = (FieldActor*)(g_FieldPartyActorSlots[partyIndex] * sizeof(FieldActor) + (s32)g_FieldActors);
        ((SpriteData*)pLeader->pSpriteData)->position.y = pLeader->pActorData->position.vy;
    }
    {
        FieldActor* pLeader = (FieldActor*)(g_FieldPartyActorSlots[partyIndex] * sizeof(FieldActor) + (s32)g_FieldActors);
        ((SpriteData*)pLeader->pSpriteData)->position.z = pLeader->pActorData->position.vz;
    }
    g_FieldActors[g_FieldCurActorIndex].status |= 0x20;
    g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pActorData->scriptFlags.flags |= 0x200;
    g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pActorData->scriptFlags.flags &= ~0x500;
    g_pGameState->gearRide[partyIndex] = 1;
    g_FieldActors[g_FieldPartyActorIndices[partyIndex]].pActorData->scriptFlags.flags &= ~0x1800;
    g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pActorData->scriptFlags.flags &= ~0x1800;
    pActorData = g_FieldActors[g_FieldPartyActorIndices[partyIndex]].pActorData;
    pActorData->curAnimationId = pActorData->defaultAnimationId;
    pActorData = g_FieldActors[g_FieldPartyActorSlots[partyIndex]].pActorData;
    pActorData->curAnimationId = pActorData->defaultAnimationId;
    {
        FieldActor* pFollower = (FieldActor*)(g_FieldPartyActorIndices[partyIndex] * sizeof(FieldActor) + (s32)g_FieldActors);
        FieldSetGearModelAnimationForActor((int)pFollower->pSpriteData, pFollower->pActorData->defaultAnimationId,
                                           &(*ppActors)[g_FieldPartyActorIndices[partyIndex]]);
    }
    {
        FieldActor* pLeader = (FieldActor*)(g_FieldPartyActorSlots[partyIndex] * sizeof(FieldActor) + (s32)g_FieldActors);
        FieldSetGearModelAnimationForActor((int)pLeader->pSpriteData, pLeader->pActorData->defaultAnimationId,
                                           &(*ppActors)[g_FieldPartyActorSlots[partyIndex]]);
    }
    FieldParticleActorStop(g_FieldPartyActorIndices[partyIndex], 0);
    FieldScriptWritePartyMemberPosition(partyIndex);
}
#endif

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
