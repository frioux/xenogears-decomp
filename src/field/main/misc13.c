#include "common.h"
#include "main/game.h"
#include "field/actor.h"

extern s16 D_8006BE2C[];
extern s32 g_FieldPartyActorIndices[MAX_PARTY_MEMBERS];
extern s32 g_FieldCurActorIndex;
extern int GameCharacterGetGearID(int characterId);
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
