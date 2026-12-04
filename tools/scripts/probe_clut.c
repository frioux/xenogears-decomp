/* Census of spellings for one CLUT-arm statement of field/scripts/virtual_machine
 * func_800A28D4. Retail: `addu v0,s0,v0` (sum IN PLACE) then `lw v1,0x4C(v0)` /
 * `lw a0,4(v0)` / `lw v0,0x12C(v1)` / `lw v1,0x7C(a0)` / `sh v0,4(v1)`.
 *   tools/scripts/cc1_probe.sh field/scripts/virtual_machine tools/scripts/probe_clut.c
 */
#include "common.h"
#include "main/game.h"
#include "field/main.h"
#include "field/actor.h"
#include "field/script_vm.h"
#include "field/effects.h"

extern FieldActor* volatile g_FieldActors;

#define CLUT_STORE(pFieldActor, idx, value)                                                     \
    ((u_short*)((SpriteDataI3*)((SpriteData*)(pFieldActor)->pSpriteData)->field_0x7C)->field_0x18)[idx] = (value)

void ProbeCastSum(int i) {
    FieldActor* pFieldActor;
    pFieldActor = (FieldActor*)(i * sizeof(FieldActor) + (u32)g_FieldActors);
    CLUT_STORE(pFieldActor, 2, pFieldActor->pActorData->flags12C_0x12);
}

void ProbeTyped(int i) {
    FieldActor* pFieldActor;
    pFieldActor = &g_FieldActors[i];
    CLUT_STORE(pFieldActor, 2, pFieldActor->pActorData->flags12C_0x12);
}

void ProbeVolatileSum(int i) {
    volatile FieldActor* pFieldActor;
    pFieldActor = (volatile FieldActor*)(i * sizeof(FieldActor) + (u32)g_FieldActors);
    CLUT_STORE(pFieldActor, 2, pFieldActor->pActorData->flags12C_0x12);
}

void ProbeSplitLocals(int i) {
    FieldActor* pFieldActor;
    ActorData* pActorData;
    void* pSpriteData;
    pFieldActor = (FieldActor*)(i * sizeof(FieldActor) + (u32)g_FieldActors);
    pActorData = pFieldActor->pActorData;
    pSpriteData = pFieldActor->pSpriteData;
    ((u_short*)((SpriteDataI3*)((SpriteData*)pSpriteData)->field_0x7C)->field_0x18)[2] =
        pActorData->flags12C_0x12;
}

void ProbeBaseFirst(int i) {
    FieldActor* pFieldActor;
    pFieldActor = (FieldActor*)((u32)g_FieldActors + i * sizeof(FieldActor));
    CLUT_STORE(pFieldActor, 2, pFieldActor->pActorData->flags12C_0x12);
}
