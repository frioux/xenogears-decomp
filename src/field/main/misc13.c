#include "common.h"
#include "main/game.h"
#include "field/actor.h"

extern s16 D_8006BE2C[MAX_PARTY_MEMBERS];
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

INCLUDE_ASM("asm/field/nonmatchings/main/misc13", func_800ACE90);

INCLUDE_ASM("asm/field/nonmatchings/main/misc13", func_800ACFD0);

INCLUDE_ASM("asm/field/nonmatchings/main/misc13", func_800AD4D4);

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

INCLUDE_ASM("asm/field/nonmatchings/main/misc13", func_800AD978);
