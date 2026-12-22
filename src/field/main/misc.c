#include "common.h"
#include "main/game.h"
#include "system/math.h"
#include "system/archive.h"
#include "system/sound.h"
#include "field/main.h"
#include "field/camera.h"
#include "field/actor.h"
#include "field/script_vm.h"
#include "field/text_box.h"
#include "field/particles.h"
#include "field/effects.h"
#include "field/stream.h"
#include "field/world.h"
#include "field/state.h"
#include "field/panorama.h"

// The field's display window: 10 lines in from the top of the 320x224
// framebuffer, and narrower than it.
#define FIELD_SCREEN_DISPLAY_Y 10
#define FIELD_SCREEN_DISPLAY_WIDTH 256
#define FIELD_SCREEN_DISPLAY_HEIGHT 216

// What every slot of g_FieldState.encounterSlots is reset to before the distinct
// step counts are drawn, so a slot still holding it was never filled.
#define FIELD_ENCOUNTER_SLOT_EMPTY 0xFFFF

// g_GameSceneMapNum's top two bits: the map runs with the party in its gears, so a
// party member's gear skin is loaded instead of its character skin.
#define FIELD_MAP_GEAR_SKINS_MASK 0xC000

// Field archive entry a party member's skin file sits at, above its skin id.
#define FIELD_PARTY_SKIN_ARCHIVE_OFFSET 5

// Field archive entry an actor's special animation file sits at, above its animation id.
#define FIELD_SPECIAL_ANIM_ARCHIVE_OFFSET 0x77A

// The archive directories a script's WDS sound bank is read from: the field's own, and
// the second one a bank argument's high bit selects (battle reads its sound archive
// through that same directory).

// That high bit of a WDS bank argument; the bits below it are the bank index.
#define FIELD_WDS_BANK_ALT_ARCHIVE_MASK 0x80
#define FIELD_WDS_BANK_INDEX_MASK 0x7F

// Gear skins sit this far above the character skin ids in the skin id space
// g_GamePartyMemberSkins holds.
#define FIELD_GEAR_SKIN_ID_OFFSET 0x10

// Written to the slot a script asked for when the actor is in no party slot.
#define FIELD_PARTY_SLOT_NONE 0xFF

// One party member's saved 320x128 8bpp framebuffer, the block a slot change copies.
#define FIELD_PARTY_FRAMEBUFFER_SIZE 0x14000

// FieldActorsBeyondDistance reports false once its two actors' 2D distance reaches this.
#define FIELD_ACTOR_DISTANCE_THRESHOLD 0x10

// The particle bank's range mode, in ParticleBank::flags bits 6-7 (see
// PARTICLE_FLAG_RANGE_MODE): a script argument of 1 sprays in a circle, 2 along a line.
#define FIELD_PARTICLE_BANK_RANGE_MODE_CIRCLE 0x80
#define FIELD_PARTICLE_BANK_RANGE_MODE_LINE 0x40

// The bits of the script byte that pick which of an actor's two color triples a
// color handler writes: bit 1 red/green/blue, bit 2 red2/green2/blue2.
#define FIELD_ACTOR_COLOR_SET_PRIMARY 0x1
#define FIELD_ACTOR_COLOR_SET_SECONDARY 0x2

// scriptFlags bits a script handler sets by hand: the actor the player drives, and
// the facing latched into ActorData::lockedRotationY.

// Field archive entry a WDS bank sits at, above its bank index: the field WDS
// directory's own, and the battle sound directory's.
#define FIELD_WDS_BANK_ARCHIVE_OFFSET 2
#define FIELD_WDS_BATTLE_BANK_ARCHIVE_OFFSET 0x1F

void FieldScriptMemoryWriteU16(int, int);

extern int rcos(int);
extern int rsin(int);

extern s32 g_FieldCurActorIndex;
extern s32 g_FieldPartyActorSlots[MAX_PARTY_MEMBERS];

void FieldSetScreenDimensions(void) {
    g_FieldRenderContexts[0].dispEnv.screen.x = 0;
    g_FieldRenderContexts[0].dispEnv.screen.y = FIELD_SCREEN_DISPLAY_Y;
    g_FieldRenderContexts[0].dispEnv.screen.w = FIELD_SCREEN_DISPLAY_WIDTH;
    g_FieldRenderContexts[0].dispEnv.screen.h = FIELD_SCREEN_DISPLAY_HEIGHT;
    g_FieldRenderContexts[1].dispEnv.screen.x = 0;
    g_FieldRenderContexts[1].dispEnv.screen.y = FIELD_SCREEN_DISPLAY_Y;
    g_FieldRenderContexts[1].dispEnv.screen.w = FIELD_SCREEN_DISPLAY_WIDTH;
    g_FieldRenderContexts[1].dispEnv.screen.h = FIELD_SCREEN_DISPLAY_HEIGHT;
}


void FieldScriptSetPauseDisabled(void) {
    g_FieldPauseDisabled = SCRIPT_READ_U8_REL(1);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
}

extern s16 g_FieldScreenStripSpritesEnabled;

void FieldScriptSetScreenMode(void) {
    RECT rect;
    switch (FieldScriptVMGetArgument(1)) {
        case 0:
            rect.w = 0x500;
            rect.x = 0;
            rect.y = 0;
            rect.h = 0x200;
            ClearImage(&rect, 0, 0, 0);
            DrawSync(0);
            Vsync(0);
            SetDefDrawEnv(g_FieldRenderContexts[0].drawEnvs, 0, 0, 0x280, SCREEN_HEIGHT);
            SetDefDrawEnv(g_FieldRenderContexts[1].drawEnvs, 0, 0x100, 0x280, SCREEN_HEIGHT);
            SetDefDispEnv(&g_FieldRenderContexts[0].dispEnv, 0, 0x100, 0x280, SCREEN_HEIGHT);
            SetDefDispEnv(&g_FieldRenderContexts[1].dispEnv, 0, 0, 0x280, SCREEN_HEIGHT);
            FieldSetScreenDimensions();
            break;
        case 1:
            g_FieldScreenStripSpritesEnabled = 1;
            break;
        case 2:
            g_FieldScreenStripSpritesEnabled = 0;
            break;
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

// Set model animation for actor
void FieldScriptAttachActorToGearJoint(void) {
    g_FieldScriptVMCurActor->attachedGearJoint = (FieldScriptVMGetArgument(1) << 0xC) | FieldScriptVMGetArgument(3);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
}

void FieldScriptHandleSpriteOperations(void) {
    switch (SCRIPT_READ_U8_REL(1)) {
        case 0:
            // Initialize Sprite List
            FieldInitSpriteList();
            g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
            return;
        case 2:
            // Free Sprite List
            FieldFreeSpriteList();
            g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
            return;
        case 1:
            // Set X, Y of Sprite and add it to OT for drawing
            FieldDrawSprite(
                FieldScriptVMGetArgument(2), // Sprite Index
                FieldScriptVMGetArgument(4), // X
                FieldScriptVMGetArgument(6), // Y
                FieldScriptVMGetArgument(8)  // Sprite type
            );
            g_FieldScriptVMCurActor->scriptInstructionPointer += 0xA;
            return;
        case 3:
            // Set Sprite Color
            FieldSetSpriteColor(
                FieldScriptVMGetArgument(2), // Sprite Index
                FieldScriptVMGetArgument(4), // Red
                FieldScriptVMGetArgument(6), // Green
                FieldScriptVMGetArgument(8)  // Blue
            );
            g_FieldScriptVMCurActor->scriptInstructionPointer += 0xA;
            return;
    }
}

void FieldScriptSetCharacterStatusFlags(void) {
    int index = FieldScriptVMGetArgument(1);
    int value = FieldScriptVMGetArgument(3);

    g_pGameState->conditionRows[index].statusFlags |= value;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
}

extern s32 g_FieldSourcePaletteBuffer;
extern s32 g_FieldFadedPaletteBuffer;
extern RECT g_FieldFadedPaletteRect;
extern s32 g_FieldScreenRestorePending;
extern void func_80026F44(s32 count, s32 level, u16* pDst, u16* pSrc);

void FieldScriptRunPaletteFade(void) {
    u8 command = SCRIPT_READ_U8_REL(1);
    s32 h;
    s32 offset;

    switch (command) {
    case 0: {
        s32 y;

        g_FieldScriptMaxInstructionCount += 0x20;
        y = FieldScriptVMGetArgument(2);
        h = FieldScriptVMGetArgument(4);
        g_FieldSourcePaletteBuffer = HeapAlloc(h << 9, 0);
        g_FieldFadedPaletteBuffer = HeapAlloc(h << 9, 0);
        g_FieldFadedPaletteRect.x = 0;
        g_FieldFadedPaletteRect.y = y;
        g_FieldFadedPaletteRect.w = 0x100;
        g_FieldFadedPaletteRect.h = h;
        StoreImage(&g_FieldFadedPaletteRect, (void*)g_FieldSourcePaletteBuffer);
        g_FieldScriptVMCurActor->scriptInstructionPointer += 6;
        g_FieldScriptVMStopFlag = 1;
        break;
    }
    case 1: {
        g_FieldScriptMaxInstructionCount += 0x20;
        offset = FieldScriptVMGetArgument(2);
        h = FieldScriptVMGetArgument(4);
        func_80026F44(0x100, h, (u16*)(g_FieldFadedPaletteBuffer + (offset << 9)),
                      (u16*)(g_FieldSourcePaletteBuffer + (offset << 9)));
        g_FieldScreenRestorePending = 1;
        g_FieldScriptVMCurActor->scriptInstructionPointer += 6;
        break;
    }
    case 2:
        HeapFree((void*)g_FieldSourcePaletteBuffer);
        HeapFree((void*)g_FieldFadedPaletteBuffer);
        g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
        g_FieldScriptVMStopFlag = 1;
        break;
    case 3:
        g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
        g_FieldScriptVMStopFlag = 1;
        break;
    }
}


void FieldScriptSetActorModelSpriteRow(void) {
    int characterId = FieldScriptVMGetArgument(1);
    g_FieldActorModelSpriteRow[characterId] = FieldScriptVMGetArgument(3);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
}

void FieldScriptWriteScaledU16Pair(void) {
    int scaleX, scaleZ, divisorX, divisorZ, x, z;
    int value1, value2;

    scaleX = FieldScriptVMGetArgument(ARG(1));
    scaleZ = FieldScriptVMGetArgument(ARG(2));
    divisorX = FieldScriptVMGetArgument(ARG(3));
    divisorZ = FieldScriptVMGetArgument(ARG(4));
    x = FieldScriptVMGetArgument(ARG(5));
    z = FieldScriptVMGetArgument(ARG(6));

    value1 = CONV_TO_GTE(
        CONV_FROM_GTE(x) / divisorX * scaleX
    );
    value2 = CONV_TO_GTE(
        CONV_FROM_GTE(z) / divisorZ * scaleZ
    );
    
    FieldScriptMemoryWriteU16(
        SCRIPT_IMM_ARG(7), 
        value1
    );
    FieldScriptMemoryWriteU16(
        SCRIPT_IMM_ARG(8), 
        value2
    );
    
    g_FieldScriptVMCurActor->scriptInstructionPointer += 0x11;
}

void FieldScriptNoOp3(void) {
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptSetGameStateFlag4000(void) {
    g_pGameState->unk22B6 |= 0x4000;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 1;
}

void FieldScriptCopyGear(void) {
    int sourceGearIndex = FieldScriptVMGetArgument(1);
    g_pGameState->gears[FieldScriptVMGetArgument(3)] = g_pGameState->gears[sourceGearIndex];
    g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
}

void FieldScriptCopyCharacter(void) {
    GameState* pGameState;
    int sourceIndex = FieldScriptVMGetArgument(1);
    int destIndex = FieldScriptVMGetArgument(3);

    g_pGameState->characters[destIndex] = g_pGameState->characters[sourceIndex];
    *(UnkGearState*)&g_pGameState->conditionRows[destIndex].commandMask =
        *(UnkGearState*)&g_pGameState->conditionRows[sourceIndex].commandMask;
    pGameState = g_pGameState; // reused for the first flag write only; the second reloads it
    if (destIndex == 9) {
        pGameState->unk22B6 |= 0x2000;
    }
    if (destIndex == 10) {
        g_pGameState->unk22B6 |= 0x1000;
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
}

extern u8 g_BattleResultCode;

void FieldScriptWriteBattleResultCode(void) {
    FieldScriptMemoryWriteU16(
        SCRIPT_IMM_ARG(1), 
        g_BattleResultCode
    );
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

extern s32 g_FieldBattleGate;
extern int g_FieldArchiveStreamActive;
extern s32 g_GameWdsBankLoadState;
extern s32 g_FieldTransitionBusyFlag;
extern s32 g_FieldBattlingGate;
extern u8 g_BattleTransitionFlag;
extern u8 g_BattleRequestedMode;
extern u8 D_8005061E;
extern u8 D_8005061F;
extern u8 g_BattleRequestedMatchCount;
extern u8 g_BattleRequestedDifficultyLevel;
extern void func_800379B4(int);

void FieldScriptStartBattling(void) {
    if (g_FieldBattleGate == 0 || g_FieldWorldMapGate == 0 || g_FieldArchiveStreamActive != 0 || g_GameWdsBankLoadState == -1) {
        g_FieldScriptVMCurActor->scriptInstructionPointer -= 1;
        g_FieldScriptVMStopFlag = 1;
    } else {
        func_800379B4(0);
        g_BattleTransitionFlag = FieldScriptVMGetArgument(1);
        g_BattleRequestedMode = FieldScriptVMGetArgument(3);
        D_8005061E = FieldScriptVMGetArgument(5);
        D_8005061F = FieldScriptVMGetArgument(7);
        g_BattleRequestedMatchCount = FieldScriptVMGetArgument(9);
        g_BattleRequestedDifficultyLevel = FieldScriptVMGetArgument(0xB);
        g_FieldTransitionBusyFlag = 1;
        g_FieldBattlingGate = 0;
        g_FieldScriptVMCurActor->scriptInstructionPointer += 0xD;
    }
}

void FieldScriptWriteWorldMapPlayerPosition(void) {
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(1), g_pGameState->playerMapPosX);
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(2), g_pGameState->playerMapPosZ);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
}

void FieldScriptWriteWorldMapPosition(void) {
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(1), g_pGameState->mapPosX);
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(2), g_pGameState->mapPosZ);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
}


void FieldScriptSetFogDisabled(void) {
    g_FieldFogDisabled = SCRIPT_READ_U8_REL(1);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
}


void FieldScriptSetAlternatePadAngles(void) {
    g_FieldAlternatePadAngles = SCRIPT_READ_U8_REL(1);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
}

void FieldScriptSetWorldMapPosition(void) {
    g_pGameState->mapPosX = FieldScriptArgument1(1, SCRIPT_READ_U8_REL(9));
    g_pGameState->mapPosZ = FieldScriptArgument2(3, SCRIPT_READ_U8_REL(9));
    g_pGameState->playerPlaced = 0;
    g_pGameState->mapPosZFraction = 0;
    g_pGameState->unk1856 = 1;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 6;
}

void FieldScriptWriteWorldMapScriptPosition(void) {
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(1), *(u_short*)&g_pGameState->scriptPosX);
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(2), *(u_short*)&g_pGameState->scriptPosY);
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(3), *(u_short*)&g_pGameState->scriptPosZ);
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(4), g_pGameState->scriptAngle);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 9;
}

extern s32 g_FieldTextRenderEnabled;

void FieldScriptEnableTextRender(void) {
    g_FieldScriptVMCurActor->scriptInstructionPointer += 1;
    g_FieldTextRenderEnabled = 1;
}

void FieldScriptSetWorldMapScriptPosition(void) {
    ActorData* pActor;
    s16 value;

    value = FieldScriptArgument1(1, SCRIPT_READ_U8_REL(9));
    pActor = g_FieldScriptVMCurActor;
    g_pGameState->scriptPosX = value;
    value = FieldScriptArgument2(3, SCRIPT_READ_U8(pActor->scriptInstructionPointer + 9));
    pActor = g_FieldScriptVMCurActor;
    g_pGameState->scriptPosY = value;
    value = FieldScriptArgument3(5, SCRIPT_READ_U8(pActor->scriptInstructionPointer + 9));
    pActor = g_FieldScriptVMCurActor;
    g_pGameState->scriptPosZ = value;
    value = FieldScriptArgument4(7, SCRIPT_READ_U8(pActor->scriptInstructionPointer + 9));
    pActor = g_FieldScriptVMCurActor;
    g_pGameState->scriptAngle = value;
    pActor->scriptInstructionPointer += 0xA;
}

void FieldScriptWriteWorldMapState(void) {
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(1), g_pGameState->worldMapState);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptSetWorldMapState(void) {
    int value = FieldScriptArgument1(1, SCRIPT_READ_U8_REL(3));
    ActorData* pActor = g_FieldScriptVMCurActor;

    g_pGameState->worldMapState = value;
    pActor->scriptInstructionPointer += 4;
}


void FieldScriptSetSoundEffectBank(void) {
    int value = FieldScriptVMGetArgument(2);

    if (SCRIPT_READ_U8_REL(1) == 0) {
        g_FieldWdsSoundEffectBankIndex = value;
    } else {
        g_FieldScriptSoundEffectBank = value;
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 4;
}


void FieldScriptSetGearToggleBlockedOverride(void) {
    g_FieldGearToggleBlockedOverride = FieldScriptVMGetArgument(1);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

extern s32 g_FieldActiveActorCount;

// Switch the actor controlled by the player
void FieldScriptSetPlayerActor(void) {
    int actorIndex = FieldScriptVMGetActorIndex(1);

    if (actorIndex != ACTOR_ID_INVALID) {
        int i;

        if (actorIndex == g_FieldPartyActorSlots[0]) {
            g_FieldPlayerActorPartySlot = 0;
        } else {
            g_FieldPlayerActorPartySlot = 1;
        }
        g_PlayerActorIndex = actorIndex;
        g_FieldPlayerActorIndex16 = actorIndex;
        for (i = 0; i < g_FieldActiveActorCount; i++) {
            g_FieldActors[i].pActorData->scriptFlags.flags &= ~0x01004000;
        }
        g_FieldActors[actorIndex].pActorData->scriptFlags.flags |= FIELD_SCRIPT_FLAG_PLAYER_ACTOR;
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
}


void FieldScriptVMHandlerAbortWalk(void) {
    g_FieldWalkAbortCount++;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 1;
}

void FieldScriptInitSpriteSheet(void) {
    FieldInitSpriteSheetPrims();
    g_FieldScriptVMCurActor->scriptInstructionPointer += 1;
}

extern void LibGearGetJointMatrix(MATRIX*, MATRIX*, int, int);
extern void SetRotMatrix(MATRIX*);
extern void SetTransMatrix(MATRIX*);

// Transforms a script point by a gear model's joint matrix and writes it to script variables.
void FieldScriptTransformPointByGearModelMatrix(void) {
    MATRIX matrix;
    MATRIX transformMatrix;
    SVECTOR rotation;
    SVECTOR result;
    long flag;

    matrix.t[2] = 0;
    matrix.t[1] = 0;
    matrix.t[0] = 0;
    LibGearGetJointMatrix(
        &matrix,
        &transformMatrix,
        FieldScriptArgument1(1, SCRIPT_READ_U8_REL(0xB)),
        FieldScriptArgument2(3, SCRIPT_READ_U8_REL(0xB))
    );
    SetRotMatrix(&matrix);
    SetTransMatrix(&matrix);
    rotation.vx = FieldScriptArgument3(5, SCRIPT_READ_U8_REL(0xB));
    rotation.vy = FieldScriptArgument4(7, SCRIPT_READ_U8_REL(0xB));
    rotation.vz = FieldScriptArgument5(9, SCRIPT_READ_U8_REL(0xB));
    RotTransSV(&rotation, &result, &flag);
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG_ALIGNED(6), result.vx);
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG_ALIGNED(7), result.vy);
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG_ALIGNED(8), result.vz);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 0x12;
}

void FieldScriptRestoreAllGearHpAndFuel(void) {
    int i;

    for (i = 0; i < MAX_GAME_GEARS; i++) {
        g_pGameState->gears[i].hp = g_pGameState->gears[i].maxHp;
        g_pGameState->gears[i].fuel = g_pGameState->gears[i].maxFuel;
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 1;
}

void FieldScriptStoreOrRestoreScreenImage(void) {
    if (SCRIPT_READ_U8_REL(1) == 0) {
        FieldStoreScreenImage();
    } else {
        FieldRestoreScreenImage();
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
}

extern s32 g_GameWdsBankLoadState;

void FieldScriptWaitForWdsBankLoad(void) {
    if (g_GameWdsBankLoadState == -1) {
        g_FieldScriptVMCurActor->scriptInstructionPointer -= 1;
    } else {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 1;
    }
    g_FieldScriptVMStopFlag = 1;
}

void FieldScriptWriteCharacterGearId(void) {
    int partyId = FieldPartySlotToCharacter(FieldScriptVMGetArgument(1));

    if (partyId != CHARACTER_ID_NONE) {
        FieldScriptMemoryWriteU16(
            FieldScriptVMGetInstructionArgument(3) & 0xFFFF, g_pGameState->characters[partyId].gearId);
    } else {
        FieldScriptMemoryWriteU16(FieldScriptVMGetInstructionArgument(3) & 0xFFFF, GEAR_ID_NONE);
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
}

void FieldScriptSetCharacterGear(void) {
    int characterId = FieldScriptVMGetArgument(1);
    g_pGameState->characters[characterId].gearId = FieldScriptVMGetArgument(3);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
}

void FieldScriptSetPartyMemberFlag(void) {
    int partyId = FieldPartySlotToCharacter(FieldScriptVMGetArgument(2));

    if (partyId != CHARACTER_ID_NONE) {
        if (SCRIPT_READ_U8_REL(1) == 0) {
            g_pGameState->partyMemberFlags |= 1 << partyId;
        } else {
            g_pGameState->partyMemberFlags &= ~(1 << partyId);
        }
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 4;
}

extern s16 g_FieldScriptMainMenuMode;

// Sets the shop index a script step selects to the inverse of its argument's low
// bit (0/1), then steps over the instruction.
void FieldScriptSetMainMenuMode(void) {
    g_FieldScriptMainMenuMode = SCRIPT_READ_U8_REL(1) ^ 1;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
}


void FieldScriptSetSoundMaxDistance(void) {
    g_FieldSoundMaxDistance = FieldScriptVMGetArgument(1);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptWritePartySpriteAnimSignal(void) {
    SpriteData* pSpriteData;
    int partyMemberId;
    int address;

    partyMemberId = g_FieldPartyActorSlots[FieldScriptVMGetArgument(5)];
    g_FieldScriptMaxInstructionCount += 4;
    if (partyMemberId != ACTOR_ID_INVALID) {
        pSpriteData = g_FieldActors[partyMemberId].pSpriteData;
        address = FieldScriptVMGetInstructionArgument(1);
        FieldScriptMemoryWriteU16(address & 0xFFFF, *(u_short*)&((SpriteDataI3*)pSpriteData->field_0x7C)->field_0xC);
        FieldScriptMemoryWriteU16(FieldScriptVMGetInstructionArgument(3) & 0xFFFF, partyMemberId);
        if (*(u_short*)&((SpriteDataI3*)pSpriteData->field_0x7C)->field_0xC != 1) {
            ((SpriteDataI3*)pSpriteData->field_0x7C)->field_0xC = 0;
        }
    } else {
        FieldScriptMemoryWriteU16(FieldScriptVMGetInstructionArgument(1) & 0xFFFF, 0);
        FieldScriptMemoryWriteU16(FieldScriptVMGetInstructionArgument(3) & 0xFFFF, 0);
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 7;
}

// Zeroes the .x and .z of every direction in the script's current bank
void FieldClearParticleBankDirections(void) {
    int i;

    for (i = 0; i < NUM_PARTICLE_BANKS; i++) {
        g_FieldDefaultParticleBanks[g_FieldParticleScript.bankIndex].directions[i].x =
            g_FieldDefaultParticleBanks[g_FieldParticleScript.bankIndex].directions[i].z = 0;
    }
}

extern void FieldInitializeDefaultParticleBanks(int);

void FieldScriptInitializeParticleSystem(void) {
    int actorIndex = FieldScriptVMGetArgument(1);

    if (actorIndex == ACTOR_ID_INVALID) {
        actorIndex = 0;
    }
    g_FieldParticleScript.targetActor = FieldScriptVMGetArgument(1);
    g_FieldParticleScript.modeBits = FieldScriptVMGetArgument(3);
    g_FieldParticleScript.modelIndex = FieldScriptVMGetArgument(5);
    g_FieldParticleScript.jointIndex = FieldScriptVMGetArgument(7);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 9;
    FieldInitializeDefaultParticleBanks(actorIndex);
    switch (g_FieldParticleScript.modeBits) {
        case 0:
            g_FieldParticleScript.modeBits = 0;
            break;
        case 1:
            g_FieldParticleScript.modeBits = 0x10;
            break;
        case 2:
            g_FieldParticleScript.modeBits = 0x20;
            break;
        case 3:
            g_FieldParticleScript.modeBits = 0x30;
            break;
    }
    g_FieldScriptMaxInstructionCount += 4;
}

void FieldScriptInitializeParticleSystemByActorIndex(void) {
    int actorIndex = FieldScriptVMGetActorIndex(1);

    if (actorIndex == ACTOR_ID_INVALID) {
        actorIndex = 0;
    }
    g_FieldParticleScript.targetActor = actorIndex;
    g_FieldParticleScript.modeBits = FieldScriptVMGetArgument(2);
    g_FieldParticleScript.modelIndex = FieldScriptVMGetArgument(4);
    g_FieldParticleScript.jointIndex = FieldScriptVMGetArgument(6);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 8;
    FieldInitializeDefaultParticleBanks(actorIndex);
    switch (g_FieldParticleScript.modeBits) {
        case 0:
            g_FieldParticleScript.modeBits = 0;
            break;
        case 1:
            g_FieldParticleScript.modeBits = 0x10;
            break;
        case 2:
            g_FieldParticleScript.modeBits = 0x20;
            break;
        case 3:
            g_FieldParticleScript.modeBits = 0x30;
            break;
    }
    g_FieldScriptMaxInstructionCount += 4;
}

// ActorData's words at 0x12C/0x130 as the bitfields the original source assigns.
typedef struct {
    u8 unk0[0x12C];
    u32 unk12C_0 : 16;
    u32 clutRectCount : 2;
    u32 clutRow0 : 10;
    u32 unk12C_28 : 4;
    u32 clutSource0 : 9;
    u32 clutRow1 : 10;
    u32 clutSource1 : 9;
    u32 unk130_28 : 4;
} ActorClutBitsView;

void FieldScriptSetActorClut(void) {
    SpriteData* pSpriteData;
    ActorData* pCurActor;
    u16 type;
    int value;

    pSpriteData = g_FieldActors[g_FieldCurActorIndex].pSpriteData;
    type = FieldScriptVMGetArgument(1) & 0xF;
    value = ((FieldScriptVMGetArgument(1) >> 4) << 8) + FieldScriptVMGetArgument(3);
    SpriteAllocClutRect(pSpriteData, 2, 0);
    ((u_short*)((SpriteDataI3*)pSpriteData->field_0x7C)->field_0x18)[2] = type << 6;
    pCurActor = g_FieldScriptVMCurActor;
    ((ActorClutBitsView*)pCurActor)->clutRow0 = type << 6;
    ((u_short*)((SpriteDataI3*)pSpriteData->field_0x7C)->field_0x18)[3] = value;
    ((ActorClutBitsView*)pCurActor)->clutSource0 = value;
    ((ActorClutBitsView*)pCurActor)->clutRectCount = 1;
    pCurActor->scriptInstructionPointer += 5;
}

void FieldScriptSetActorClutPair(void) {
    SpriteData* pSpriteData;
    u16 type;
    int value;
    u16 type2;
    int value2;
    ActorData* pCurActor;

    pSpriteData = g_FieldActors[g_FieldCurActorIndex].pSpriteData;
    type = FieldScriptVMGetArgument(1) & 0xF;
    value = ((FieldScriptVMGetArgument(1) >> 4) << 8) + FieldScriptVMGetArgument(3);
    type2 = FieldScriptVMGetArgument(5) & 0xF;
    value2 = ((FieldScriptVMGetArgument(5) >> 4) << 8) + FieldScriptVMGetArgument(7);
    SpriteAllocClutRect(pSpriteData, 3, 0);
    ((u_short*)((SpriteDataI3*)pSpriteData->field_0x7C)->field_0x18)[2] = type << 6;
    pCurActor = g_FieldScriptVMCurActor;
    ((ActorClutBitsView*)pCurActor)->clutRow0 = type << 6;
    ((u_short*)((SpriteDataI3*)pSpriteData->field_0x7C)->field_0x18)[3] = value;
    ((ActorClutBitsView*)pCurActor)->clutSource0 = value;
    ((u_short*)((SpriteDataI3*)pSpriteData->field_0x7C)->field_0x18)[4] = type2 << 6;
    ((ActorClutBitsView*)pCurActor)->clutRow1 = type2 << 6;
    ((u_short*)((SpriteDataI3*)pSpriteData->field_0x7C)->field_0x18)[5] = value2;
    ((ActorClutBitsView*)pCurActor)->clutSource1 = value2;
    pCurActor->scriptInstructionPointer += 9;
    ((ActorClutBitsView*)pCurActor)->clutRectCount = 2;
}

// Start of particle handlers
extern s32 g_FieldParticleTargetActor;
extern s32 g_FieldScriptRoutineRunning;

extern s32 g_FieldScriptMaxInstructionCount;

void FieldScriptSetParticleBankRangeMode(void) {
    int flags = 0;

    switch (FieldScriptVMGetArgument(1)) {
        case 1:
            flags = FIELD_PARTICLE_BANK_RANGE_MODE_CIRCLE;
            break;
        case 2:
            flags = FIELD_PARTICLE_BANK_RANGE_MODE_LINE;
            break;
    }
    g_FieldDefaultParticleBanks[g_FieldParticleScript.bankIndex].flags |= flags;
    g_FieldScriptMaxInstructionCount += 4;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 7;
}

void FieldScriptSetParticleBankMotion(void) {
    g_FieldDefaultParticleBanks[g_FieldParticleScript.bankIndex].speedMultiplier = FieldScriptVMGetArgument(1);
    g_FieldDefaultParticleBanks[g_FieldParticleScript.bankIndex].flags |= FieldScriptVMGetArgument(3) << 8;
    g_FieldDefaultParticleBanks[g_FieldParticleScript.bankIndex].rotAngle = FieldScriptVMGetArgument(5);
    g_FieldScriptMaxInstructionCount += 4;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 7;
}

void FieldScriptSetParticleBankDirections0() {
    FieldScriptSetParticleBankDirections(0);
}

void FieldScriptSetParticleBankDirections4() {
    FieldScriptSetParticleBankDirections(4);
}

void FieldScriptSetParticleBankDirections(int index) {
    g_FieldDefaultParticleBanks[g_FieldParticleScript.bankIndex].directions[index].x = FieldScriptArgument1(1, SCRIPT_READ_U8_REL(0x11));
    g_FieldDefaultParticleBanks[g_FieldParticleScript.bankIndex].directions[index].z = FieldScriptArgument2(3, SCRIPT_READ_U8_REL(0x11));
    g_FieldDefaultParticleBanks[g_FieldParticleScript.bankIndex].directions[index + 1].x = FieldScriptArgument3(5, SCRIPT_READ_U8_REL(0x11));
    g_FieldDefaultParticleBanks[g_FieldParticleScript.bankIndex].directions[index + 1].z = FieldScriptArgument4(7, SCRIPT_READ_U8_REL(0x11));
    g_FieldDefaultParticleBanks[g_FieldParticleScript.bankIndex].directions[index + 2].x = FieldScriptArgument5(9, SCRIPT_READ_U8_REL(0x11));
    g_FieldDefaultParticleBanks[g_FieldParticleScript.bankIndex].directions[index + 2].z = FieldScriptArgument6(0xB, SCRIPT_READ_U8_REL(0x11));
    g_FieldDefaultParticleBanks[g_FieldParticleScript.bankIndex].directions[index + 3].x = FieldScriptArgument7(0xD, SCRIPT_READ_U8_REL(0x11));
    g_FieldDefaultParticleBanks[g_FieldParticleScript.bankIndex].directions[index + 3].z = FieldScriptArgument8(0xF, SCRIPT_READ_U8_REL(0x11));
    g_FieldScriptMaxInstructionCount += 4;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 0x12;
}

void FieldScriptInitializeParticleBank(void) {
    g_FieldParticleScript.bankIndex = FieldScriptVMGetArgument(1);
    g_FieldDefaultParticleBanks[g_FieldParticleScript.bankIndex].speedMultiplier = 1;
    g_FieldDefaultParticleBanks[g_FieldParticleScript.bankIndex].targetActorID = g_FieldParticleScript.targetActor;
    g_FieldParticleTargetActor = g_FieldDefaultParticleBanks[g_FieldParticleScript.bankIndex].targetActorID;
    g_FieldDefaultParticleBanks[g_FieldParticleScript.bankIndex].unk0 = 0;
    g_FieldDefaultParticleBanks[g_FieldParticleScript.bankIndex].rotAngle = 0;
    g_FieldDefaultParticleBanks[g_FieldParticleScript.bankIndex].max = FieldScriptVMGetArgument(3);
    g_FieldDefaultParticleBanks[g_FieldParticleScript.bankIndex].swait = FieldScriptVMGetArgument(5);
    g_FieldDefaultParticleBanks[g_FieldParticleScript.bankIndex].ewait = FieldScriptVMGetArgument(7);
    FieldClearParticleBankDirections();
    g_FieldScriptMaxInstructionCount += 4;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 9;
}

void FieldScriptSetParticleBankPosition(void) {
    g_FieldDefaultParticleBanks[g_FieldParticleScript.bankIndex].pos.vx = FieldScriptArgument1(1, SCRIPT_READ_U8_REL(0xD));
    g_FieldDefaultParticleBanks[g_FieldParticleScript.bankIndex].pos.vy  = FieldScriptArgument2(3, SCRIPT_READ_U8_REL(0xD));
    g_FieldDefaultParticleBanks[g_FieldParticleScript.bankIndex].pos.vz = FieldScriptArgument3(5, SCRIPT_READ_U8_REL(0xD));
    g_FieldDefaultParticleBanks[g_FieldParticleScript.bankIndex].epos.vx = FieldScriptArgument4(7, SCRIPT_READ_U8_REL(0xD));
    g_FieldDefaultParticleBanks[g_FieldParticleScript.bankIndex].epos.vy = FieldScriptArgument5(9, SCRIPT_READ_U8_REL(0xD));
    g_FieldDefaultParticleBanks[g_FieldParticleScript.bankIndex].epos.vz = FieldScriptArgument6(0xB, SCRIPT_READ_U8_REL(0xD));
    g_FieldScriptMaxInstructionCount += 4;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 0xE;
}

void FieldScriptSetParticleBankPhysics(void) {
    g_FieldDefaultParticleBanks[g_FieldParticleScript.bankIndex].speed = FieldScriptArgument1(1, SCRIPT_READ_U8_REL(0xD));
    g_FieldDefaultParticleBanks[g_FieldParticleScript.bankIndex].gravity.vx = FieldScriptArgument2(3, SCRIPT_READ_U8_REL(0xD));
    g_FieldDefaultParticleBanks[g_FieldParticleScript.bankIndex].gravity.vy = FieldScriptArgument3(5, SCRIPT_READ_U8_REL(0xD));
    g_FieldDefaultParticleBanks[g_FieldParticleScript.bankIndex].gravity.vz = FieldScriptArgument4(7, SCRIPT_READ_U8_REL(0xD));
    g_FieldDefaultParticleBanks[g_FieldParticleScript.bankIndex].srange = FieldScriptArgument5(9, SCRIPT_READ_U8_REL(0xD));
    g_FieldDefaultParticleBanks[g_FieldParticleScript.bankIndex].erange = FieldScriptArgument6(0xB, SCRIPT_READ_U8_REL(0xD));
    g_FieldScriptMaxInstructionCount += 4;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 0xE;
}

void FieldScriptSetParticleBankParameters(void) {
    int flags;
    int flags_2;

    g_FieldDefaultParticleBanks[g_FieldParticleScript.bankIndex].pswait = FieldScriptVMGetArgument(1);
    g_FieldDefaultParticleBanks[g_FieldParticleScript.bankIndex].pewait = FieldScriptVMGetArgument(3);
    g_FieldDefaultParticleBanks[g_FieldParticleScript.bankIndex].shape = FieldScriptVMGetArgument(5);
    flags = FieldScriptVMGetArgument(7);
    flags_2 = (FieldScriptVMGetArgument(9) * 2);
    g_FieldDefaultParticleBanks[g_FieldParticleScript.bankIndex].flags = flags | flags_2 | g_FieldParticleScript.modeBits;
    g_FieldDefaultParticleBanks[g_FieldParticleScript.bankIndex].modelIndex = g_FieldParticleScript.modelIndex;
    g_FieldDefaultParticleBanks[g_FieldParticleScript.bankIndex].jointIndex = g_FieldParticleScript.jointIndex;
    g_FieldScriptMaxInstructionCount += 4;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 0xB;
}

void FieldScriptSetParticleBankScale(void) {
    g_FieldDefaultParticleBanks[g_FieldParticleScript.bankIndex].scale.vx = FieldScriptArgument1(1, SCRIPT_READ_U8_REL(0x9));
    g_FieldDefaultParticleBanks[g_FieldParticleScript.bankIndex].scale.vy = FieldScriptArgument2(3, SCRIPT_READ_U8_REL(0x9));
    g_FieldDefaultParticleBanks[g_FieldParticleScript.bankIndex].scale.vz = 0;
    g_FieldDefaultParticleBanks[g_FieldParticleScript.bankIndex].scaleDelta.vx = FieldScriptArgument3(5, SCRIPT_READ_U8_REL(0x9));
    g_FieldDefaultParticleBanks[g_FieldParticleScript.bankIndex].scaleDelta.vy = FieldScriptArgument4(7, SCRIPT_READ_U8_REL(0x9));
    g_FieldDefaultParticleBanks[g_FieldParticleScript.bankIndex].scaleDelta.vz = 0;
    g_FieldScriptMaxInstructionCount += 4;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 0xA;
}

void FieldScriptSetParticleBankColor(void) {
    g_FieldDefaultParticleBanks[g_FieldParticleScript.bankIndex].color.r  = FieldScriptArgument1(1, SCRIPT_READ_U8_REL(0xD));
    g_FieldDefaultParticleBanks[g_FieldParticleScript.bankIndex].color.g = FieldScriptArgument2(3, SCRIPT_READ_U8_REL(0xD));
    g_FieldDefaultParticleBanks[g_FieldParticleScript.bankIndex].color.b = FieldScriptArgument3(5, SCRIPT_READ_U8_REL(0xD));
    g_FieldDefaultParticleBanks[g_FieldParticleScript.bankIndex].colorDelta.r = FieldScriptArgument4(7, SCRIPT_READ_U8_REL(0xD));
    g_FieldDefaultParticleBanks[g_FieldParticleScript.bankIndex].colorDelta.g = FieldScriptArgument5(9, SCRIPT_READ_U8_REL(0xD));
    g_FieldDefaultParticleBanks[g_FieldParticleScript.bankIndex].colorDelta.b = FieldScriptArgument6(0xB, SCRIPT_READ_U8_REL(0xD));
    g_FieldScriptMaxInstructionCount += 4;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 0xE;
}

void FieldScriptParticlesInitialize(void) {
    g_FieldScriptMaxInstructionCount += 4;
    if (g_FieldScriptRoutineRunning == 0) {
        FieldInitializeParticleBanks(g_FieldCurActorIndex);
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 1;
}

void FieldScriptStopParticleActor(void) {
    g_FieldScriptMaxInstructionCount += 4;
    FieldParticleActorStop(g_FieldCurActorIndex, SCRIPT_READ_U8_REL(0x1));
    g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
}
// End of particle handlers

void FieldScriptWritePartySlotOfActor(void) {
    int i;

    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (g_FieldPartyActorSlots[i] == g_FieldCurActorIndex) {
            FieldScriptMemoryWriteU16(FieldScriptVMGetInstructionArgument(1) & 0xFFFF, i);
            g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
            return;
        }
    }
    FieldScriptMemoryWriteU16(FieldScriptVMGetInstructionArgument(1) & 0xFFFF, FIELD_PARTY_SLOT_NONE);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

// A record per motion slot: three s16 components written one script argument
// at a time (vx, vz, vy), then the pad word the following array starts on.

void FieldScriptSetDistanceLightColor(void) {
    int index = FieldScriptArgument1(1, SCRIPT_READ_U8_REL(0x11));

    g_FieldDistanceLightColorFrom[index].vx = FieldScriptArgument2(3, SCRIPT_READ_U8_REL(0x11));
    g_FieldDistanceLightColorFrom[index].vy = FieldScriptArgument3(5, SCRIPT_READ_U8_REL(0x11));
    g_FieldDistanceLightColorFrom[index].vz = FieldScriptArgument4(7, SCRIPT_READ_U8_REL(0x11));
    g_FieldDistanceLightColorTo[index].vx = FieldScriptArgument5(9, SCRIPT_READ_U8_REL(0x11));
    g_FieldDistanceLightColorTo[index].vy = FieldScriptArgument6(0xB, SCRIPT_READ_U8_REL(0x11));
    g_FieldDistanceLightColorTo[index].vz = FieldScriptArgument7(0xD, SCRIPT_READ_U8_REL(0x11));
    g_FieldDistanceLightRadius[index] = FieldScriptArgument8(0xF, SCRIPT_READ_U8_REL(0x11));
    g_FieldScriptVMCurActor->scriptInstructionPointer += 0x12;
}


void FieldScriptSetDistanceLightPosition(void) {
    int index = FieldScriptArgument1(1, SCRIPT_READ_U8_REL(9));
    int actorIndex;

    g_FieldDistanceLightPositions[index].vx = FieldScriptArgument2(3, SCRIPT_READ_U8_REL(9));
    g_FieldDistanceLightPositions[index].vz = FieldScriptArgument3(5, SCRIPT_READ_U8_REL(9));
    g_FieldDistanceLightPositions[index].vy = FieldScriptArgument4(7, SCRIPT_READ_U8_REL(9));
    actorIndex = FieldScriptVMGetActorIndex(0xA);
    if (actorIndex != ACTOR_ID_INVALID) {
        g_FieldDistanceLightActorIds[index] = actorIndex;
    } else {
        g_FieldDistanceLightActorIds[index] = -1;
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 0xB;
}


void FieldScriptSetSoundProximitySource(void) {
    g_FieldSoundProximitySource = FieldScriptVMGetArgument(1);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}


void FieldScriptSetScreenShakeMode(void) {
    g_FieldScreenShakeMode = FieldScriptVMGetArgument(1) - 0x80;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

extern s32 g_FieldScriptSuppressPanorama;

void FieldScriptSetSuppressPanorama(void) {
    g_FieldScriptSuppressPanorama = SCRIPT_READ_U8_REL(1);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
}

void FieldScriptSetPanoramaImage(void) {
    int value;

    g_FieldPanorama.config.imageX = FieldScriptVMGetInstructionArgument(1);
    g_FieldPanorama.config.imageY = FieldScriptVMGetInstructionArgument(3);
    value = FieldScriptVMGetInstructionArgument(5);
    g_FieldPanorama.config.panoramaWidth = value;
    if ((short)value == 0) {
        g_FieldPanorama.config.panoramaWidth = value + 1;
    }
    g_FieldPanorama.config.panoramaHeight = FieldScriptVMGetInstructionArgument(7);
    g_FieldPanorama.config.clutX = 0;
    g_FieldPanorama.config.clutY = FieldScriptVMGetInstructionArgument(9);
    g_FieldPanorama.config.colorMode = FieldScriptVMGetInstructionArgument(0xB);
    g_FieldPanorama.config.repeatsPerTurn = FieldScriptVMGetInstructionArgument(0xD);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 0xF;
}

void FieldScriptSetPanoramaHorizon(void) {
    g_FieldPanorama.config.horizon.vx = FieldScriptArgument1(1, SCRIPT_READ_U8_REL(7));
    g_FieldPanorama.config.horizon.vz = FieldScriptArgument2(3, SCRIPT_READ_U8_REL(7));
    g_FieldPanorama.config.horizon.vy = FieldScriptArgument3(5, SCRIPT_READ_U8_REL(7));
    g_FieldScriptVMCurActor->scriptInstructionPointer += 8;
}


void FieldScriptSetPanoramaColors(void) {
    g_FieldPanorama.params.skyR = FieldScriptVMGetArgument(1);
    g_FieldPanorama.params.skyG = FieldScriptVMGetArgument(3);
    g_FieldPanorama.params.skyB = FieldScriptVMGetArgument(5);
    g_FieldPanorama.params.horizonR = FieldScriptVMGetArgument(7);
    g_FieldPanorama.params.horizonG = FieldScriptVMGetArgument(9);
    g_FieldPanorama.params.horizonB = FieldScriptVMGetArgument(0xB);
    g_FieldPanorama.params.groundR = FieldScriptVMGetArgument(0xD);
    g_FieldPanorama.params.groundG = FieldScriptVMGetArgument(0xF);
    g_FieldPanorama.params.groundB = FieldScriptVMGetArgument(0x11);
    g_FieldPanorama.params.gradientScale = FieldScriptVMGetArgument(0x13);
    g_FieldPanorama.params.zoomStepDistance = FieldScriptVMGetArgument(0x15);
    g_FieldPanorama.params.zoomStartDistance = FieldScriptVMGetArgument(0x17);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 0x19;
    g_FieldPanorama.isEnabled = 1;
}

extern s32 g_FieldTransitionBusyFlag;

void FieldScriptWaitForTransitionBusyFlag(void) {
    if (g_FieldTransitionBusyFlag == 0) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 1;
    } else {
        g_FieldScriptVMCurActor->scriptInstructionPointer -= 1;
    }
    g_FieldScriptVMStopFlag = 1;
}

extern s32 g_FieldStreamFramePosition;

void FieldScriptWriteStreamFramePosition(void) {
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(1), g_FieldStreamFramePosition);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

extern void* g_FieldScreenImageBuffer;
extern void FieldStoreScreenImage(void);
extern void FieldLoadTIMWithClut(u_long* pTimData, int x, int y, int clutX, int clutY, int clutWidth,
                                 int clutHeight);

void FieldScriptScreenImageHandler(void) {
    s32 clutY;
    s32 x;
    s32 y;
    s32 value;
    s32 archiveIndex;
    s32 imageId;
    u8 command;
    void* pBuffer;

    if (FieldArchiveTryDataSync() == -1) {
        g_FieldScriptVMCurActor->scriptInstructionPointer -= 1;
        g_FieldScriptVMStopFlag = 1;
        return;
    }
    command = SCRIPT_READ_U8_REL(1);
    if (command == 0) {
        imageId = FieldScriptArgument1(5, SCRIPT_READ_U8_REL(0xD));
        ArchiveSetIndex(4, 0);
        archiveIndex = imageId + 0x7FB;
        pBuffer = HeapAlloc(ArchiveDecodeAlignedSize(archiveIndex), 0);
        g_FieldScreenImageBuffer = pBuffer;
        ArchiveReadFileToBuffer(archiveIndex, pBuffer, 0, 0x80);
        g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
    } else if (command == 1) {
        value = FieldScriptArgument4(8, SCRIPT_READ_U8_REL(0xA));
        clutY = value + 0xE8;
        if (value == 0xFF) {
            clutY = -1;
        }
        x = FieldScriptArgument2(4, SCRIPT_READ_U8_REL(0xA));
        y = FieldScriptArgument3(6, SCRIPT_READ_U8_REL(0xA));
        if (y >= 0x100 && x >= 0x2C0) {
            FieldStoreScreenImage();
        }
        FieldLoadTIMWithClut(g_FieldScreenImageBuffer, x, y, 0, clutY, 0, 0);
        g_FieldScriptVMCurActor->scriptInstructionPointer += 0xB;
    } else {
        HeapFree(g_FieldScreenImageBuffer);
        g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
    }
    g_FieldScriptVMStopFlag = 1;
}

void FieldScriptNoOpHandler1(void) {}
void FieldScriptNoOpHandler2(void) {}
void FieldScriptNoOpHandler3(void) {}
void FieldScriptNoOpHandler4(void) {}
void FieldScriptNoOpHandler5(void) {}
void FieldScriptNoOpHandler6(void) {}
void FieldScriptNoOpHandler7(void) {}
void FieldScriptNoOpHandler8(void) {}

void FieldWaitForArchiveSync(void) {
    while (FieldArchiveTryDataSync()) {
        Vsync(0);
    }
}

extern int ArchiveDataSync(void);
extern void ArchiveCdDataSync(int mode);

extern int g_FieldArchiveStreamActive;

int FieldArchiveTryDataSync(void) {
    if (g_FieldArchiveStreamActive != 0) {
        return -1;
    }
    if (ArchiveDataSync() != 0) {
        return -1;
    }
    ArchiveCdDataSync(0);
    return 0;
}

extern void ControllerSetControllerFlag(int);

void FieldScriptClearControllerFlag(void) {
    if (SCRIPT_READ_U8_REL(1) == 0) {
        ControllerSetControllerFlag(0);
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 1;
}


void FieldScriptSetOtIndex(void) {
    g_FieldScriptOtIndex = FieldScriptVMGetArgument(1);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptSetCharacterWeight(void) {
    int partyId = FieldPartySlotToCharacter(FieldScriptVMGetArgument(3));

    if (partyId != CHARACTER_ID_NONE) {
        int value = FieldScriptVMGetArgument(1) - g_pGameState->characters[partyId].statBase;

        if (value < 0) {
            value = 0;
        }
        g_pGameState->characters[partyId].statBonus = value;
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
}

void FieldScriptWriteCharacterWeight(void) {
    int partyId = FieldPartySlotToCharacter(FieldScriptVMGetArgument(3));

    if (partyId != CHARACTER_ID_NONE) {
        int value = g_pGameState->characters[partyId].statBase + g_pGameState->characters[partyId].statBonus;

        FieldScriptMemoryWriteU16(FieldScriptVMGetInstructionArgument(1) & 0xFFFF, value);
    } else {
        FieldScriptMemoryWriteU16(FieldScriptVMGetInstructionArgument(1) & 0xFFFF, 0);
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
}

int FieldPartyAllocSlot(int characterId, int* pPartyIndex) {
    int i;

    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (g_GamePartyMembers[i] == characterId) {
            break;
        }
        if (g_GamePartyMembers[i] == CHARACTER_ID_NONE) {
            *pPartyIndex = i;
            return 0;
        }
    }
    return -1;
}

extern void* HeapAlloc(u_int allocSize, u_int allocFlags);
extern int ArchiveSetIndex(int directoryIndex, int entryIndex);
extern void ArchiveCdDataSync(int mode);
extern int ArchiveDecodeAlignedSize(unsigned int entryIndex);
extern void ArchiveReadFileToBuffer(s32 index, void* pBuffer, u32 arg2, u32 flags);
extern int GameCharacterGetGearID(int characterId);
extern s32 g_GameSceneMapNum;
extern int g_GamePartyMemberSkins[MAX_PARTY_MEMBERS];
extern void* g_FieldPartyModelLoadBuffer;
extern s32 g_FieldPartyModelLoadState;
extern s32 g_FieldPartyModelLoadCharacter;
extern s32 g_FieldPartyModelLoadPartyIndex;

void FieldPartyLoadMemberSkin(int characterId, int partyIndex) {
    int size;
    void* pBuffer;
    int characterIndex;

    g_FieldPartyModelLoadPartyIndex = partyIndex;
    g_FieldPartyModelLoadCharacter = characterId;
    ArchiveSetIndex(ARCHIVE_DIR_FIELD, 0);
    if (g_FieldEntryRoutineFinished == 0) {
        ArchiveCdDataSync(0);
    }
    if ((g_GameSceneMapNum & FIELD_MAP_GEAR_SKINS_MASK) == 0) {
        int archiveIndex = characterId + FIELD_PARTY_SKIN_ARCHIVE_OFFSET;

        size = ArchiveDecodeAlignedSize(archiveIndex);
        g_GamePartyMemberSkins[g_FieldPartyModelLoadPartyIndex] = characterId;
        pBuffer = HeapAlloc(size, 0);
        g_FieldPartyModelLoadBuffer = pBuffer;
        ArchiveReadFileToBuffer(archiveIndex, pBuffer, 0, CdlModeSpeed);
    } else {
        int archiveIndex;

        characterIndex = GameCharacterGetGearID(characterId);
        if (characterIndex == GEAR_ID_NONE) {
            characterIndex = 0;
        }
        characterIndex += FIELD_GEAR_SKIN_ID_OFFSET;
        archiveIndex = characterIndex + FIELD_PARTY_SKIN_ARCHIVE_OFFSET;
        size = ArchiveDecodeAlignedSize(archiveIndex);
        pBuffer = HeapAlloc(size, 0);
        g_FieldPartyModelLoadBuffer = pBuffer;
        g_GamePartyMemberSkins[g_FieldPartyModelLoadPartyIndex] = characterIndex;
        ArchiveReadFileToBuffer(archiveIndex, pBuffer, 0, CdlModeSpeed);
    }
    if (g_FieldEntryRoutineFinished == 0) {
        ArchiveCdDataSync(0);
    }
    g_FieldPartyModelLoadState = 1;
}

void FieldScriptSetInvertedAnimationId(void) {
    g_FieldScriptVMCurActor->animationOverride = ~SCRIPT_READ_U8_REL(1);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
}

void FieldScriptSetInvertedAnimationIdAndClearFlag(void) {
    FieldScriptSetInvertedAnimationId();
    g_FieldScriptVMCurActor->flags &= 0xFFFEFFFF;
}

extern s32 g_FieldSpecialAnimLoadPending;

void FieldScriptLoadSpecialAnimFile(void) {
    if (FieldArchiveTryDataSync() == 0) {
        g_FieldSpecialAnimLoadPending = 0;
        SpriteSetSpecialAnimFile(g_FieldActors[g_FieldCurActorIndex].pSpriteData, g_FieldScriptVMCurActor->pSpecialAnimFile);
        g_FieldScriptVMCurActor->scriptInstructionPointer += 1;
    } else {
        g_FieldScriptVMCurActor->scriptInstructionPointer -= 1;
    }
    g_FieldScriptVMStopFlag = 1;
}

void FieldScriptFreeSpecialAnimFile(void) {
    if (g_FieldScriptVMCurActor->specialAnimArchiveIndex != -1) {
        HeapFree(g_FieldScriptVMCurActor->pSpecialAnimFile);
        g_FieldScriptVMCurActor->specialAnimArchiveIndex = -1;
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 1;
    g_FieldScriptVMStopFlag = 1;
}

extern void* g_FieldWdsLoadBuffer; // WDS file buffer

extern s32 g_FieldWdsLoadEntryIndex;

extern s32 g_FieldWdsLoadSlotIndex;

extern void* g_GameWdsEntries[];

extern s32 g_FieldSavedWdsEntrySlot3;

extern s32 g_GameWdsEntrySlot3;

extern s32 g_FieldSuppressStateChange;

extern void SoundGetPendingSpuCommandType(int);

extern void* HeapAlloc(u_int allocSize, u_int allocFlags);
extern u_int HeapFree(void* pMem);
extern int ArchiveSetIndex(int directoryIndex, int entryIndex);
extern int ArchiveDecodeAlignedSize(unsigned int entryIndex);
extern void ArchiveReadFileToBuffer(s32 index, void* pBuffer, u32 arg2, u32 flags);

void FieldScriptLoadWdsSoundFile(void) {
    int flags;
    int wdsIndex;
    void* pWdsEntry;
    void* pWdsFileBuffer;

    if (FieldArchiveTryDataSync() == 0) {
        if (SCRIPT_READ_U8_REL(1) == 1) {
            g_GameWdsEntries[g_FieldWdsLoadSlotIndex] = SoundLoadWdsFile(g_FieldWdsLoadBuffer, 0);
            SoundGetPendingSpuCommandType(SOUND_CTL_FLAG_TRANSFER_BUSY);
            HeapFree(g_FieldWdsLoadBuffer);
            if (g_FieldWdsLoadSlotIndex == 3) {
                g_GameWdsEntrySlot3 = g_FieldSavedWdsEntrySlot3;
            }
            g_FieldScriptVMStopFlag = 1;
            g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
        } else {
            wdsIndex = FieldScriptVMGetArgument(2);
            pWdsEntry = g_GameWdsEntries[wdsIndex];
            g_FieldWdsLoadSlotIndex = wdsIndex;
            SoundFreeWdsEntry(pWdsEntry);
            flags = FieldScriptVMGetArgument(4);
            g_FieldWdsLoadEntryIndex = flags;
            if (!(flags & FIELD_WDS_BANK_ALT_ARCHIVE_MASK)) {
setIndex1C:
                ArchiveSetIndex(ARCHIVE_DIR_FIELD_WDS, 0);
                g_FieldWdsLoadEntryIndex += FIELD_WDS_BANK_ARCHIVE_OFFSET;
                goto readFile;
            }
            if (g_FieldSuppressStateChange != 1) {
                g_FieldWdsLoadEntryIndex = (flags & FIELD_WDS_BANK_INDEX_MASK) + FIELD_WDS_BATTLE_BANK_ARCHIVE_OFFSET;
                ArchiveSetIndex(ARCHIVE_DIR_BATTLE_SOUND, 1);
                goto readFile;
            }
            g_FieldWdsLoadEntryIndex = 4;
            goto setIndex1C;
readFile:
            pWdsFileBuffer = HeapAlloc(ArchiveDecodeAlignedSize(g_FieldWdsLoadEntryIndex), 0);
            g_FieldWdsLoadBuffer = pWdsFileBuffer;
            ArchiveReadFileToBuffer(g_FieldWdsLoadEntryIndex, pWdsFileBuffer, 0, CdlModeSpeed);
            ArchiveSetIndex(ARCHIVE_DIR_FIELD, 0);
            g_FieldScriptVMCurActor->scriptInstructionPointer += 6;
        }
    } else {
        g_FieldScriptVMStopFlag = 1;
        g_FieldScriptVMCurActor->scriptInstructionPointer -= 1;
    }
}

extern void ArchiveCdDataSync(int mode);

void FieldScriptLoadSpecialAnimArchive(void) {
    int scriptArgument;
    int archiveIndex;
    int bufferSize;
    void* pBuffer;

    if (g_FieldSpecialAnimLoadPending == 0 && g_FieldArchiveStreamActive == 0) {
        if (FieldArchiveTryDataSync() != 0) {
            g_FieldScriptVMStopFlag = 1;
            g_FieldScriptVMCurActor->scriptInstructionPointer -= 1;
            return;
        }
        if (g_FieldScriptVMCurActor->specialAnimArchiveIndex != -1) {
            HeapFree(g_FieldScriptVMCurActor->pSpecialAnimFile);
            g_FieldScriptVMCurActor->specialAnimArchiveIndex = -1;
        }
        scriptArgument = FieldScriptVMGetArgument(1);
        ArchiveSetIndex(ARCHIVE_DIR_FIELD, 0);
        archiveIndex = scriptArgument + FIELD_SPECIAL_ANIM_ARCHIVE_OFFSET;
        bufferSize = ArchiveDecodeAlignedSize(archiveIndex) + 8;
        g_FieldScriptVMCurActor->specialAnimArchiveIndex = archiveIndex;
        pBuffer = HeapAlloc(bufferSize, 0);
        g_FieldScriptVMCurActor->pSpecialAnimFile = pBuffer;
        ArchiveReadFileToBuffer(archiveIndex, pBuffer, 0, CdlModeSpeed);
        if (g_FieldEntryRoutineFinished == 0) {
            ArchiveCdDataSync(0);
        }
        g_FieldSpecialAnimLoadPending = 1;
        g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
    } else {
        g_FieldScriptVMCurActor->scriptInstructionPointer -= 1;
    }
    g_FieldScriptVMStopFlag = 1;
}

void FieldScriptSetActorModelDrivenMotion(void) {
    if (SCRIPT_READ_U8_REL(1) == 0) {
        g_FieldScriptVMCurActor->flags |= 0x20000;
    } else {
        g_FieldScriptVMCurActor->flags &= ~0x20000;
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
}


void FieldScriptSetLightDirection(void) {
    int index = FieldScriptArgument1(1, SCRIPT_READ_U8_REL(9));

    g_FieldState.lightMatrix.m[index][0] = FieldScriptArgument2(3, SCRIPT_READ_U8_REL(9));
    g_FieldState.lightMatrix.m[index][1] = FieldScriptArgument3(5, SCRIPT_READ_U8_REL(9));
    g_FieldState.lightMatrix.m[index][2] = FieldScriptArgument4(7, SCRIPT_READ_U8_REL(9));
    g_FieldScriptVMCurActor->scriptInstructionPointer += 0xA;
}


void FieldScriptSetLightColor(void) {
    int index = FieldScriptArgument1(1, SCRIPT_READ_U8_REL(9));

    g_FieldLightColorMatrix.m[0][index] = FieldScriptArgument2(3, SCRIPT_READ_U8_REL(9));
    g_FieldLightColorMatrix.m[1][index] = FieldScriptArgument3(5, SCRIPT_READ_U8_REL(9));
    g_FieldLightColorMatrix.m[2][index] = FieldScriptArgument4(7, SCRIPT_READ_U8_REL(9));
    g_FieldScriptVMCurActor->scriptInstructionPointer += 0xA;
}


void FieldScriptSetBackgroundColor(void) {
    g_FieldBackgroundR = FieldScriptVMGetArgument(1);
    g_FieldBackgroundG = FieldScriptVMGetArgument(3);
    g_FieldBackgroundB = FieldScriptVMGetArgument(5);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 7;
}


void FieldScriptSetGearUpdateAngle(void) {
    g_FieldGearUpdateAngle = FieldScriptVMGetArgument(1);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

extern s32 g_FieldEntryRoutineFinished;

void FieldScriptSetGearModelAnimation(void) {
    if (g_FieldEntryRoutineFinished != 0) {
        LibGearSetModelAnimation(FieldScriptVMGetArgument(1) & 0xFFFF, 0, FieldScriptVMGetArgument(3));
        g_FieldModelAnimationIds[FieldScriptVMGetArgument(1)] = FieldScriptVMGetArgument(3);
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
}

void FieldScriptSetActorUpdateAngle(void) {
    g_FieldScriptVMCurActor->updateAngle = FieldScriptVMGetArgument(1);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

extern void FieldFadeSetParameters(int, int, int, int, int, int);

void FieldScriptSetFadeParameters(void) {
    FieldFadeSetParameters(
        1,
        FieldScriptVMGetArgument(9),
        FieldScriptVMGetArgument(3),
        FieldScriptVMGetArgument(5),
        FieldScriptVMGetArgument(7),
        FieldScriptVMGetArgument(1)
    );
    g_FieldScriptVMCurActor->scriptInstructionPointer += 0xB;
}

void FieldScriptInitializeDistortion(void) {
    FieldDistortionInitialize(0);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 0xF;
}

extern void FieldDistortionSetTarget(int, int, int, int, int, int, int);
extern void FieldDistortionFree(void);

void FieldScriptHandleDistortion(void) {
    switch (SCRIPT_READ_U8_REL(1)) {
        case 0:
            FieldDistortionSetTarget(0, 0, 0, 0, 0, 0, FieldScriptVMGetArgument(2));
            g_FieldEffects.distortion.isStopping = 1;
            g_FieldScriptVMCurActor->scriptInstructionPointer += 4;
            break;
        case 1:
            if (g_FieldEffects.distortion.isActive == 0) {
                g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
            } else {
                g_FieldScriptVMCurActor->scriptInstructionPointer -= 1;
            }
            break;
        case 2:
            g_FieldEffects.distortion.isActive = 0;
            g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
            break;
        case 3:
            FieldDistortionFree();
            g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
            break;
    }
    g_FieldScriptVMStopFlag = 1;
}

void FieldScriptSetRotationVector(void) {
    g_FieldRotationVector.vx = FieldScriptArgument1(1, SCRIPT_READ_U8_REL(7));
    g_FieldRotationVector.vz = FieldScriptArgument2(3, SCRIPT_READ_U8_REL(7));
    g_FieldRotationVector.vy = FieldScriptArgument3(5, SCRIPT_READ_U8_REL(7));
    g_FieldScriptVMCurActor->scriptInstructionPointer += 8;
}

void FieldScriptSetCameraRotation(void) {
    g_Scene.camRotation.vx = FieldScriptArgument1(1, SCRIPT_READ_U8_REL(7));
    g_Scene.camRotation.vz = FieldScriptArgument2(3, SCRIPT_READ_U8_REL(7));
    g_Scene.camRotation.vy = FieldScriptArgument3(5, SCRIPT_READ_U8_REL(7));
    g_FieldScriptVMCurActor->scriptInstructionPointer += 8;
}

void FieldScriptScrollModelTextureUVs(void) {
    FieldActorModelData* pModel;
    FieldActorModelBounds* pBounds;
    u32* pData;
    u8* pCur;
    u8* pPrev;
    POLY_FT3* pPoly3;
    POLY_FT3* pPrevPoly3;
    POLY_FT4* pPoly4;
    POLY_FT4* pPrevPoly4;
    s32 ctx;
    s32 du;
    s32 dv;
    s32 n;
    s32 i;
    s32 j;
    u32 code;
    u32 w;

    pModel = g_FieldActors[g_FieldCurActorIndex].pModelData;
    pBounds = pModel->pBounds;
    ctx = g_FieldCurRenderContextIndex;
    pCur = pModel->pPrimitiveBuffers[ctx];
    pPrev = pModel->pPrimitiveBuffers[(ctx + 1) & 1];
    pData = pBounds->pCommands;
        du = FieldScriptVMGetInstructionArgumentS16(1);
        dv = FieldScriptVMGetInstructionArgumentS16(3);
    for (i = pBounds->numCommands; i > 0; i--) {
        w = *pData;
        code = w & 0xFF;
        n = w >> 16;
        if (code == 0xC4 || code == 0xC8) {
            pData++;
            continue;
        }
        pData++;
        if (!(w & 8)) {
            pPoly3 = (POLY_FT3*)pCur;
            pPrevPoly3 = (POLY_FT3*)pPrev;
            for (j = 0; j < n; j++) {
                pPoly3->u0 += du;
                pPoly3->u1 += du;
                pPoly3->u2 += du;
                pPoly3->v0 += dv;
                pPoly3->v1 += dv;
                pPoly3->v2 += dv;
                pPrevPoly3->u0 = pPoly3->u0;
                pPrevPoly3->u1 = pPoly3->u1;
                pPrevPoly3->u2 = pPoly3->u2;
                pPrevPoly3->v0 = pPoly3->v0;
                pPrevPoly3->v1 = pPoly3->v1;
                pPrevPoly3->v2 = pPoly3->v2;
                pData++;
                pData++;
                pPoly3++;
                pPrevPoly3++;
            }
            pCur = (u8*)pPoly3;
            pPrev = (u8*)pPrevPoly3;
        } else {
            pPoly4 = (POLY_FT4*)pCur;
            pPrevPoly4 = (POLY_FT4*)pPrev;
            for (j = 0; j < n; j++) {
                pPoly4->u0 += du;
                pPoly4->u1 += du;
                pPoly4->u2 += du;
                pPoly4->u3 += du;
                pPoly4->v0 += dv;
                pPoly4->v1 += dv;
                pPoly4->v2 += dv;
                pPoly4->v3 += dv;
                pPrevPoly4->u0 = pPoly4->u0;
                pPrevPoly4->u1 = pPoly4->u1;
                pPrevPoly4->u2 = pPoly4->u2;
                pPrevPoly4->u3 = pPoly4->u3;
                pPrevPoly4->v0 = pPoly4->v0;
                pPrevPoly4->v1 = pPoly4->v1;
                pPrevPoly4->v2 = pPoly4->v2;
                pPrevPoly4->v3 = pPoly4->v3;
                pData++;
                pData++;
                pPoly4++;
                pPrevPoly4++;
            }
            pCur = (u8*)pPoly4;
            pPrev = (u8*)pPrevPoly4;
        }
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
}

extern void* g_PartyDataBuffers[];
extern void* g_FieldPartyModelLoadBuffer;
extern s32 g_FieldPartyModelLoadState;
extern s32 g_FieldPartyModelLoadCharacter;
extern s32 g_FieldPartyModelLoadPartyIndex;
extern void LZSSDecompress(void*, void*);
extern void FieldScriptRunPartyModelRoutine(int);

void FieldScriptFinishPartyModelLoad(void) {
    if (g_FieldPartyModelLoadState != CHARACTER_ID_NONE && ArchiveDataSync() == 0) {
        ArchiveCdDataSync(0);
        LZSSDecompress(g_FieldPartyModelLoadBuffer, g_PartyDataBuffers[g_FieldPartyModelLoadPartyIndex]);
        HeapFree(g_FieldPartyModelLoadBuffer);
        FieldScriptRunPartyModelRoutine(g_FieldPartyModelLoadCharacter);
        g_FieldPartyModelLoadState = CHARACTER_ID_NONE;
        g_FieldScriptVMStopFlag = 1;
        g_FieldScriptVMCurActor->scriptInstructionPointer += 1;
    } else {
        g_FieldScriptVMStopFlag = 1;
        g_FieldScriptVMCurActor->scriptInstructionPointer -= 1;
    }
}

extern FieldActor* g_FieldScriptVMCurFieldActor;
extern s32 g_FieldPartyActorIndices[MAX_PARTY_MEMBERS];
extern s32 g_FieldScriptVMScriptEndFlag;
extern s32 FieldScriptGetBytecodeOffset(int scriptIndex, int routineIndex);
extern int FieldScriptVMRun(int maxInstructionCount);
extern void FieldSnapPartyToPlayer(void);

// Bytecode opcode a party member's actor runs once its model file has loaded; its
// argument is the character id that was just loaded.
#define FIELD_SCRIPT_OPCODE_PARTY_MODEL 0x16

void FieldScriptRunPartyModelRoutine(int characterId) {
    FieldActor* pPrevFieldActor;
    ActorData* pActor;
    FieldActor* pFieldActor;
    ActorData* pPrevActor;
    s32 prevStopFlag;
    s32 actorCount;
    s32 prevMaxInstructionCount;
    s32 prevActorIndex;
    s32 i;
    s32 prevIP;
    ActorData* pWriteActor;
    s32 offset;
    u8* pScript;

    g_pGameState->characterFlags |= 1 << g_FieldPartyModelLoadCharacter;
    pPrevFieldActor = g_FieldScriptVMCurFieldActor;
    pPrevActor = g_FieldScriptVMCurActor;
    if (g_FieldEntryRoutineFinished != 0) {
        prevIP = pPrevActor->scriptInstructionPointer;
        prevStopFlag = g_FieldScriptVMStopFlag;
        actorCount = g_FieldActiveActorCount;
        prevMaxInstructionCount = g_FieldScriptMaxInstructionCount;
        prevActorIndex = g_FieldCurActorIndex;
        for (i = 0; i < g_FieldActiveActorCount; i++) {
                offset = FieldScriptGetBytecodeOffset(i, 0);
                pScript = (u8*)g_FieldScriptVMCurScriptData + offset;
                if (pScript[0] == FIELD_SCRIPT_OPCODE_PARTY_MODEL && pScript[1] == characterId) {
                    g_FieldScriptVMCurFieldActor = &g_FieldActors[i];
                    pFieldActor = g_FieldScriptVMCurFieldActor;
                    pActor = g_FieldScriptVMCurFieldActor->pActorData;
                    g_FieldScriptVMCurActor = pActor;
                    FieldResetActor(i);
                    pWriteActor = g_FieldActors[i].pActorData;
                    g_FieldCurActorIndex = i;
                    pWriteActor->scriptInstructionPointer = offset;
                    g_FieldScriptVMCurActor->scriptInstructionPointer = FieldScriptGetBytecodeOffset(i, 0);
                    g_FieldScriptVMScriptEndFlag = 0;
                    offset = FieldScriptGetBytecodeOffset(i, 0);
                    FieldActorCopyPlacement(i, g_PlayerActorIndex);
                    FieldScriptVMRun(0xFFFF);
                    FieldSnapPartyToPlayer();
                    g_pGameState->characterFlags |= 1 << g_FieldPartyModelLoadCharacter;
                    if ((g_GameSceneMapNum & FIELD_MAP_GEAR_SKINS_MASK) != 0) {
                        pFieldActor = &g_FieldActors[g_FieldPartyActorIndices[g_FieldPartyModelLoadPartyIndex]];
                        g_FieldScriptVMCurFieldActor = pFieldActor;
                        g_FieldScriptVMCurActor = pFieldActor->pActorData;
                        FieldResetActor(g_FieldPartyActorIndices[g_FieldPartyModelLoadPartyIndex]);
                        g_FieldActors[i].pActorData->scriptInstructionPointer = offset;
                        g_FieldCurActorIndex = g_FieldPartyActorIndices[g_FieldPartyModelLoadPartyIndex];
                        g_FieldScriptVMCurActor->scriptInstructionPointer = FieldScriptGetBytecodeOffset(g_FieldPartyActorIndices[g_FieldPartyModelLoadPartyIndex], 0);
                        g_FieldScriptVMScriptEndFlag = 0;
                        FieldScriptVMRun(0xFFFF);
                    }
                    break;
                }
        }
        g_FieldScriptVMCurFieldActor = pPrevFieldActor;
        g_FieldScriptVMCurActor = pPrevActor;
        g_FieldScriptVMStopFlag = prevStopFlag;
        g_FieldCurActorIndex = prevActorIndex;
        g_FieldScriptMaxInstructionCount = prevMaxInstructionCount;
        pPrevActor->scriptInstructionPointer = prevIP;
    }
}

extern void FieldPartyLoadMemberSkin(int characterId, int partyIndex);

void FieldScriptAddPartyMember(void) {
    int characterId;
    int partyIndex;

    if (g_FieldPartyModelLoadState == CHARACTER_ID_NONE && g_FieldArchiveStreamActive == 0 && FieldArchiveTryDataSync() == 0) {
        ArchiveCdDataSync(0);
        characterId = FieldScriptVMGetArgument(1);
        if (characterId != CHARACTER_ID_NONE) {
            if (FieldPartyAllocSlot(characterId, &partyIndex) == 0) {
                g_pGameState->gearRide[partyIndex] = 0;
                g_GamePartyMembers[partyIndex] = characterId;
                FieldPartyLoadMemberSkin(characterId, partyIndex);
                g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
            } else {
                g_pGameState->characterFlags |= 1 << characterId;
                g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
            }
        } else {
            g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
        }
    } else {
        g_FieldScriptVMStopFlag = 1;
        g_FieldScriptVMCurActor->scriptInstructionPointer -= 1;
    }
}

void FieldScriptAddPartyMemberShort(void) {
    int partyIndex;
    u8 characterId;

    if (g_FieldPartyModelLoadState == CHARACTER_ID_NONE && g_FieldArchiveStreamActive == 0 && FieldArchiveTryDataSync() == 0) {
        ArchiveCdDataSync(0);
        if (FieldPartyAllocSlot(SCRIPT_READ_U8_REL(1), &partyIndex) == 0) {
            g_pGameState->gearRide[partyIndex] = 0;
            characterId = SCRIPT_READ_U8_REL(1);
            g_GamePartyMembers[partyIndex] = characterId;
            FieldPartyLoadMemberSkin(characterId, partyIndex);
            g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
        } else {
            g_pGameState->characterFlags |= 1 << SCRIPT_READ_U8_REL(1);
            g_FieldScriptVMCurActor->scriptInstructionPointer += 4;
        }
    } else {
        g_FieldScriptVMStopFlag = 1;
        g_FieldScriptVMCurActor->scriptInstructionPointer -= 1;
    }
}

extern void* g_FieldSavedFramebuffers[];
extern void* g_FieldSavedFramebuffer1;
extern s32 g_FieldPartyActorSlots[];
extern int g_GamePartyMemberSkins[MAX_PARTY_MEMBERS];
extern void FieldCreateActorSprite(s32, s32, void*, s32, s32, s32, s32);

// One 0x10 byte block of the 0x14000 byte party model buffers (a 320x128 image)
typedef struct {
    u32 w0, w1, w2, w3;
} PartyDataChunk; // Size: 0x10

void FieldPartyShiftSlotDown(int partyIndex) {
    int characterId;
    ActorData* pActor;
    FieldSpriteDataBlob* pSpriteDataBlob;
    PartyDataChunk* pEnd;
    PartyDataChunk* pSrc;
    PartyDataChunk* pDst;
    u8 unused[8]; // original has unused stack slots; reproduces the frame

    characterId = g_FieldPartyActorSlots[partyIndex + 1];
    if (characterId == ACTOR_ID_INVALID) {
        g_GamePartyMemberSkins[partyIndex] = g_GamePartyMemberSkins[partyIndex + 1];
        g_GamePartyMembers[partyIndex] = g_GamePartyMembers[partyIndex + 1];
        g_FieldPartyActorSlots[partyIndex] = g_FieldPartyActorSlots[partyIndex + 1];
        g_GamePartyMembers[partyIndex + 1] = characterId;
        g_GamePartyMemberSkins[partyIndex + 1] = characterId;
        g_FieldPartyActorSlots[partyIndex + 1] = characterId;
        return;
    }

    pSrc = g_FieldSavedFramebuffers[partyIndex];
    pDst = g_PartyDataBuffers[partyIndex];
    pEnd = (PartyDataChunk*)FIELD_PARTY_FRAMEBUFFER_SIZE;
    pEnd = (PartyDataChunk*)((u32)pSrc + (u32)pEnd);
    do {
        *pDst = *pSrc;
        pSrc++;
        pDst++;
    } while (pSrc != pEnd);

    g_GamePartyMemberSkins[partyIndex] = g_GamePartyMemberSkins[partyIndex + 1];
    g_GamePartyMembers[partyIndex] = g_GamePartyMembers[partyIndex + 1];
    g_FieldPartyActorSlots[partyIndex] = g_FieldPartyActorSlots[partyIndex + 1];

    pActor = g_FieldActors[characterId].pActorData;
    if (!(pActor->spriteSource & 0x80)) {
        FieldCreateActorSprite(characterId, partyIndex, g_PartyDataBuffers[partyIndex], 1, 0, partyIndex, 1);
    } else {
        pSpriteDataBlob = g_FieldSpriteData;
        FieldCreateActorSprite(characterId, pActor->spriteId,
                      (void*)(pSpriteDataBlob->offsets[pActor->spriteSource & 0x7F] + (s32)pSpriteDataBlob),
                      ACTOR_BITS(pActor)->modelKind, ACTOR_BITS(pActor)->clutIndex,
                      g_FieldActors[characterId].pActorData->spriteSource,
                      ACTOR_BITS(g_FieldActors[characterId].pActorData)->skipAnimTick);
    }

    g_GamePartyMembers[partyIndex + 1] = ACTOR_ID_INVALID;
    g_GamePartyMemberSkins[partyIndex + 1] = ACTOR_ID_INVALID;
    g_FieldPartyActorSlots[partyIndex + 1] = ACTOR_ID_INVALID;
}

extern FieldActor* g_FieldScriptVMCurFieldActor;
extern void* g_PartyDataBuffers[];
extern void FieldResetActor(int actorIndex);

void FieldPartyRemoveMemberActor(int partyIndex) {
    FieldActor** pFieldActors;
    FieldActor* pFieldActor;
    FieldActor* pPrevFieldActor;
    ActorData* pActor;
    ActorData* pPrevActor;
    int characterId;
    int prevActorIndex;
    u_short prevScriptPointer;

    if (g_FieldPartyActorSlots[partyIndex] == ACTOR_ID_INVALID) {
        g_GamePartyMembers[partyIndex] = ACTOR_ID_INVALID;
        g_GamePartyMemberSkins[partyIndex] = ACTOR_ID_INVALID;
        return;
    }
    pFieldActors = &g_FieldActors;
    pFieldActor = &(*pFieldActors)[g_FieldPartyActorSlots[partyIndex]];
    pPrevFieldActor = g_FieldScriptVMCurFieldActor;
    pPrevActor = g_FieldScriptVMCurActor;
    prevActorIndex = g_FieldCurActorIndex;
    prevScriptPointer = g_FieldScriptVMCurActor->scriptInstructionPointer;
    g_FieldScriptVMCurFieldActor = pFieldActor;
    g_FieldScriptVMCurActor = pFieldActor->pActorData;
    FieldResetActor(g_FieldPartyActorSlots[partyIndex]);

    characterId = g_FieldPartyActorSlots[partyIndex];
    pFieldActor = &(*pFieldActors)[characterId];
    pFieldActor->status = (pFieldActor->status & 0xF07F) | 0x200;
    g_FieldCurActorIndex = characterId;
    FieldCreateActorSprite(characterId, 0, g_PartyDataBuffers[0], 1, 0, 0, 1);

    pActor = g_FieldScriptVMCurActor;
    pActor->scriptFlags.flags |= 1;
    pActor->flags |= 0x100000;
    g_FieldScriptVMStopFlag = 0;
    g_FieldScriptVMCurActor = pPrevActor;
    g_FieldScriptVMCurFieldActor = pPrevFieldActor;
    g_FieldCurActorIndex = prevActorIndex;
    pActor->scriptInstructionPointer = prevScriptPointer;
    pActor->scriptFlags.flags |= 0x20000;
    pActor->flags |= 0x400;
    g_FieldPartyActorSlots[partyIndex] = ACTOR_ID_INVALID;
    g_GamePartyMembers[partyIndex] = ACTOR_ID_INVALID;
    g_GamePartyMemberSkins[partyIndex] = ACTOR_ID_INVALID;
}


extern int FieldCharacterIdToPartySlot(int characterId);
extern void FieldPartyRemoveMemberActor(int partyIndex);
extern void FieldPartyShiftSlotDown(int partyIndex);

// The three party slots held by g_GamePartyMembers / g_GamePartyMemberSkins.
// Spelled through a struct pointer because the array form makes cc1 materialise the
// element address (lui+addiu / lw 0(reg)); retail keeps the slot offset in the
// symbol's %lo half (lui / lw %lo(sym+4)($reg)) for every slot but the first.
typedef struct {
    /* 0x0 */ s32 slot0;
    /* 0x4 */ s32 slot1;
    /* 0x8 */ s32 slot2;
} PartySlots; // Size: 0xC

#define g_PartySlots ((PartySlots*)g_GamePartyMembers)
#define g_PartySkins ((PartySlots*)g_GamePartyMemberSkins)

void FieldScriptRemovePartyMemberSlot(void) {
    s32 loadState;
    s32 partyIndex;
    PartyDataChunk* pSrc;
    PartyDataChunk* pDst;
    PartyDataChunk* pEnd;
    ActorData* pActor;

    loadState = g_FieldPartyModelLoadState;
    if (loadState != CHARACTER_ID_NONE) {
        g_FieldScriptVMStopFlag = 1;
        g_FieldScriptVMCurActor->scriptInstructionPointer -= 1;
        return;
    }
    DrawSync(0);
    partyIndex = FieldCharacterIdToPartySlot(
        FieldPartySlotToCharacter(((u8*)g_FieldScriptVMCurScriptData)[g_FieldScriptVMCurActor->scriptInstructionPointer + 1]));
    if (partyIndex != -1) {
        if (g_FieldEntryRoutineFinished == 0) {
            switch (partyIndex) {
            case 0:
                if (g_PartySlots->slot1 == CHARACTER_ID_NONE) {
                    g_PartySlots->slot0 = CHARACTER_ID_NONE;
                    g_PartySkins->slot0 = CHARACTER_ID_NONE;
                    g_pGameState->gearRide[0] = 0;
                    break;
                }
                pSrc = g_FieldSavedFramebuffers[0];
                pDst = g_PartyDataBuffers[0];
                // The offset is added onto the variable that already holds it, so the
                // constant and the sum share one register. All three copies are spelled
                // this way: writing pSrc + N puts the constant in a fresh $v0.
                pEnd = (PartyDataChunk*)FIELD_PARTY_FRAMEBUFFER_SIZE;
                pEnd = (PartyDataChunk*)((u32)pSrc + (u32)pEnd);
                do {
                    *pDst = *pSrc;
                    pSrc++;
                    pDst++;
                } while (pSrc != pEnd);
                {
                    s32 nextMember = g_PartySlots->slot1;
                    s32 nextSkin = g_PartySkins->slot1;

                    g_PartySlots->slot1 = FIELD_PARTY_SLOT_NONE;
                    g_PartySkins->slot1 = FIELD_PARTY_SLOT_NONE;
                    g_PartySlots->slot0 = nextMember;
                    g_PartySkins->slot0 = nextSkin;
                }
                g_pGameState->gearRide[0] = g_pGameState->gearRide[1];
                if (g_PartySlots->slot2 != FIELD_PARTY_SLOT_NONE) {
                    pSrc = g_FieldSavedFramebuffer1;
                    pDst = g_FieldSavedFramebuffers[0];
                    pEnd = (PartyDataChunk*)FIELD_PARTY_FRAMEBUFFER_SIZE;
                    pEnd = (PartyDataChunk*)((u32)pSrc + (u32)pEnd);
                    do {
                        *pDst = *pSrc;
                        pSrc++;
                        pDst++;
                    } while (pSrc != pEnd);
                    {
                        s32 nextMember = g_PartySlots->slot2;
                        s32 nextSkin = g_PartySkins->slot2;

                        g_PartySlots->slot2 = FIELD_PARTY_SLOT_NONE;
                        g_PartySkins->slot2 = FIELD_PARTY_SLOT_NONE;
                        g_PartySlots->slot1 = nextMember;
                        g_PartySkins->slot1 = nextSkin;
                    }
                    g_pGameState->gearRide[1] = g_pGameState->gearRide[2];
                }
                break;
            case 1:
                if (g_PartySlots->slot2 == CHARACTER_ID_NONE) {
                    g_PartySlots->slot1 = CHARACTER_ID_NONE;
                    g_PartySkins->slot1 = CHARACTER_ID_NONE;
                    g_pGameState->gearRide[1] = 0;
                    break;
                }
                pSrc = g_FieldSavedFramebuffer1;
                pDst = g_FieldSavedFramebuffers[0];
                pEnd = (PartyDataChunk*)FIELD_PARTY_FRAMEBUFFER_SIZE;
                pEnd = (PartyDataChunk*)((u32)pSrc + (u32)pEnd);
                do {
                    *pDst = *pSrc;
                    pSrc++;
                    pDst++;
                } while (pSrc != pEnd);
                {
                    s32 nextMember = g_PartySlots->slot2;
                    s32 nextSkin = g_PartySkins->slot2;

                    g_PartySlots->slot2 = FIELD_PARTY_SLOT_NONE;
                    g_PartySkins->slot2 = FIELD_PARTY_SLOT_NONE;
                    g_PartySlots->slot1 = nextMember;
                    g_PartySkins->slot1 = nextSkin;
                }
                g_pGameState->gearRide[1] = g_pGameState->gearRide[2];
                g_pGameState->gearRide[2] = 0;
                break;
            case 2:
                g_PartySlots->slot2 = CHARACTER_ID_NONE;
                g_PartySkins->slot2 = CHARACTER_ID_NONE;
                g_pGameState->gearRide[2] = 0;
                break;
            }
        } else {
            switch (partyIndex) {
            case 0:
                g_pGameState->gearRide[0] = g_pGameState->gearRide[1];
                g_pGameState->gearRide[1] = g_pGameState->gearRide[2];
                g_pGameState->gearRide[2] = 0;
                FieldPartyRemoveMemberActor(0);
                FieldPartyShiftSlotDown(0);
                FieldPartyShiftSlotDown(1);
                break;
            case 1:
                g_pGameState->gearRide[1] = g_pGameState->gearRide[2];
                g_pGameState->gearRide[2] = 0;
                FieldPartyRemoveMemberActor(1);
                FieldPartyShiftSlotDown(1);
                break;
            case 2:
                g_pGameState->gearRide[2] = 0;
                FieldPartyRemoveMemberActor(2);
                break;
            }
            if (g_PartySlots->slot0 != FIELD_PARTY_SLOT_NONE && g_FieldPartyActorSlots[0] != FIELD_PARTY_SLOT_NONE) {
                g_PlayerActorIndex = g_FieldPartyActorSlots[0];
                pActor = g_FieldActors[g_FieldPartyActorSlots[0]].pActorData;
                pActor->scriptFlags.flags = (pActor->scriptFlags.flags | 0x4400) & ~0x80;
            } else {
                g_PlayerActorIndex = 0;
            }
        }
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
}

void FieldScriptFreeScriptArgs(void) {
    if (g_FieldScriptVMCurActor->hasScriptArgs) {
        HeapFree(g_FieldScriptVMCurActor->pScriptArgs);
        g_FieldScriptVMCurActor->hasScriptArgs = 0;
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 1;
}

extern void SoundSetAudioManagerVolumeWithFade(s32, int, int);
extern s32 g_GameAudioAndWdsLoaded;
extern s32 g_GameRequestedWdsBankIndex;
extern s32 g_SoundAudioManager;

void FieldScriptFadeAudioVolume(void) {
    if (g_GameAudioAndWdsLoaded != 0) {
        SoundSetAudioManagerVolumeWithFade(g_SoundAudioManager, FieldScriptVMGetArgument(1), FieldScriptVMGetArgument(3));
        g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
    } else if (g_GameRequestedWdsBankIndex == CHARACTER_ID_NONE) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
    } else if (g_FieldEntryRoutineFinished == 0) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
    } else {
        g_FieldScriptVMCurActor->scriptInstructionPointer -= 1;
    }
    g_FieldScriptVMStopFlag = 1;
}

extern void SoundFadeAudioManagerInterpolator7c(s32, int, int);

void FieldScriptFadeAudioNote(void) {
    if (g_GameAudioAndWdsLoaded != 0) {
        SoundFadeAudioManagerInterpolator7c(g_SoundAudioManager, FieldScriptArgument1(1, SCRIPT_READ_U8_REL(5)),
                      FieldScriptArgument2(3, SCRIPT_READ_U8_REL(5)));
        g_FieldScriptVMCurActor->scriptInstructionPointer += 6;
    } else if (g_GameRequestedWdsBankIndex == CHARACTER_ID_NONE) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 6;
    } else if (g_FieldEntryRoutineFinished == 0) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 6;
    } else {
        g_FieldScriptVMCurActor->scriptInstructionPointer -= 1;
    }
    g_FieldScriptVMStopFlag = 1;
}

extern void SoundSetAudioManagerMasterVolumeWithFade(int, int, int);

void FieldScriptFadeAudioTempoScale(void) {
    if (g_GameAudioAndWdsLoaded != 0) {
        SoundSetAudioManagerMasterVolumeWithFade(g_SoundAudioManager, FieldScriptVMGetArgument(1), FieldScriptVMGetArgument(3));
        g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
    } else if (g_GameRequestedWdsBankIndex == CHARACTER_ID_NONE) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
    } else if (g_FieldEntryRoutineFinished == 0) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
    } else {
        g_FieldScriptVMCurActor->scriptInstructionPointer -= 1;
    }
    g_FieldScriptVMStopFlag = 1;
}

extern void SoundFadeAudioManagerInterpolator88(int, int, int);

void FieldScriptFadeAudioPan(void) {
    if (g_GameAudioAndWdsLoaded != 0) {
        SoundFadeAudioManagerInterpolator88(g_SoundAudioManager, FieldScriptArgument1(1, SCRIPT_READ_U8_REL(5)),
                      FieldScriptArgument2(3, SCRIPT_READ_U8_REL(5)));
        g_FieldScriptVMCurActor->scriptInstructionPointer += 6;
    } else if (g_GameRequestedWdsBankIndex == CHARACTER_ID_NONE) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 6;
    } else if (g_FieldEntryRoutineFinished == 0) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 6;
    } else {
        g_FieldScriptVMCurActor->scriptInstructionPointer -= 1;
    }
    g_FieldScriptVMStopFlag = 1;
}

extern void SoundMuteElementsByFlags(int, int);

void FieldScriptSetAudioMuteFlags(void) {
    if (g_GameAudioAndWdsLoaded != 0) {
        SoundMuteElementsByFlags(g_SoundAudioManager, FieldScriptVMGetArgument(1));
        g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
    } else if (g_GameRequestedWdsBankIndex == CHARACTER_ID_NONE) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
    } else if (g_FieldEntryRoutineFinished == 0) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
    } else {
        g_FieldScriptVMCurActor->scriptInstructionPointer -= 1;
    }
    g_FieldScriptVMStopFlag = 1;
}

extern void FieldReleaseActorSoundSlot(s32);

void FieldScriptSetActorSoundParams0(void) {
    g_FieldScriptVMCurActor->soundId = FieldScriptVMGetArgument(1);
    g_FieldScriptVMCurActor->soundState = 0;
    g_FieldScriptVMCurActor->soundVolume = FieldScriptVMGetArgument(3);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
    FieldReleaseActorSoundSlot(g_FieldCurActorIndex);
    if (g_FieldScriptVMCurActor->soundId == 0) {
        g_FieldScriptVMCurActor->soundState = FIELD_ACTOR_SOUND_STATE_NONE;
    }
}

void FieldScriptSetActorSoundParams80(void) {
    g_FieldScriptVMCurActor->soundId = FieldScriptVMGetArgument(1);
    g_FieldScriptVMCurActor->soundState = 0x80;
    g_FieldScriptVMCurActor->soundVolume = FieldScriptVMGetArgument(3);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
    FieldReleaseActorSoundSlot(g_FieldCurActorIndex);
    if (g_FieldScriptVMCurActor->soundId == 0) {
        g_FieldScriptVMCurActor->soundState = FIELD_ACTOR_SOUND_STATE_NONE;
    }
}

void FieldScriptClearPartyFrMaskBit(void) {
    int partyId = FieldPartySlotToCharacter(FieldScriptVMGetArgument(1));

    if (partyId != CHARACTER_ID_NONE) {
        g_pGameState->FrMask &= ~(1 << partyId);
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptSetPartyFrMaskBit(void) {
    int partyId = FieldPartySlotToCharacter(FieldScriptVMGetArgument(1));

    if (partyId != CHARACTER_ID_NONE) {
        g_pGameState->FrMask |= 1 << partyId;
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

extern int FieldPartySlotToCharacter(int);

// Maps a party slot id (0xFC-0xFF) to the character in that slot.
int FieldPartySlotToCharacter(int characterId) {
    if (characterId == CHARACTER_ID_NONE) {
        return g_GamePartyMembers[2];
    }
    if (characterId == 0xFE) {
        return g_GamePartyMembers[1];
    }
    if (characterId == 0xFD) {
        return g_GamePartyMembers[0];
    }
    if (characterId == 0xFC) {
        return CHARACTER_ID_NONE;
    }
    return characterId;
}

void FieldScriptSetActorFaceId(void) {
    g_FieldScriptVMCurActor->faceId = FieldPartySlotToCharacter(FieldScriptVMGetArgument(1));
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

// The paired rotation op writes the same three components, in the same
// vx/vz/vy order, to two vectors of 0x6 bytes each (an SVECTOR without its pad
// word); 0x800B21A0..0x800B21AC.
typedef struct {
    /* 0x0 */ s16 vx;
    /* 0x2 */ s16 vy;
    /* 0x4 */ s16 vz;
} FieldRotationVector; // Size: 0x6

void FieldScriptSetRotationVectorPair(void) {
    g_FieldRotationVectorPair[0].x = FieldScriptVMGetInstructionArgument(1);
    g_FieldRotationVectorPair[0].z = FieldScriptVMGetInstructionArgument(3);
    g_FieldRotationVectorPair[0].y = FieldScriptVMGetInstructionArgument(5);
    g_FieldRotationVectorPair[1].x = FieldScriptVMGetInstructionArgument(7);
    g_FieldRotationVectorPair[1].z = FieldScriptVMGetInstructionArgument(9);
    g_FieldRotationVectorPair[1].y = FieldScriptVMGetInstructionArgument(0xB);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 0xD;
}

void FieldScriptSetActorHidden(void) {
    if (FieldScriptVMGetArgument(1) == 0) {
        g_FieldScriptVMCurActor->flags &= ~0x800;
    } else {
        g_FieldScriptVMCurActor->flags |= 0x800;
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

extern void FieldActorApplyRotationAndScale(int);

void FieldScriptSetActorScaleUniform(void) {
    unsigned int scale = FieldScriptVMGetArgument(1);

    ((SpriteData*)g_FieldActors[g_FieldCurActorIndex].pSpriteData)->scale = (scale * 3) >> 2;
    g_FieldScriptVMCurActor->scaleX = scale;
    g_FieldScriptVMCurActor->scaleY = scale;
    g_FieldScriptVMCurActor->scaleZ = scale;
    FieldActorApplyRotationAndScale(g_FieldCurActorIndex);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptSetActorScale(void) {
    int scaleX = FieldScriptVMGetArgument(1);
    int scaleY = FieldScriptVMGetArgument(3);
    int scaleZ = FieldScriptVMGetArgument(5);

    ((SpriteData*)g_FieldActors[g_FieldCurActorIndex].pSpriteData)->scale = 0xC00;
    g_FieldScriptVMCurActor->scaleX = scaleX;
    g_FieldScriptVMCurActor->scaleY = scaleY;
    g_FieldScriptVMCurActor->scaleZ = scaleZ;
    FieldActorApplyRotationAndScale(g_FieldCurActorIndex);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 7;
}


void FieldScriptSetPolarVectorScale(void) {
    g_FieldPolarVectorScale = FieldScriptVMGetArgument(1);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptSetSpriteMotionScale(void) {
    ((SpriteData*)g_FieldActors[g_FieldCurActorIndex].pSpriteData)->field_0x82 = FieldScriptVMGetArgument(1) * 2;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptNoOpHandler(void) {
}

void FieldScriptWriteScriptU16(int value, int offset) {
    ((u8*)g_FieldScriptVMCurScriptData)[offset + 1] = value >> 8;
    ((u8*)g_FieldScriptVMCurScriptData)[offset] = value;
}

long FieldGetVec2Magnitude(long, long);

int FieldActorsBeyondDistance(int dstActorId, int srcActorId) {
    FieldActor* actors = g_FieldActors;
    long distance;

    distance = FieldGetVec2Magnitude(
        actors[dstActorId].transformMatrix.t[0] - actors[srcActorId].transformMatrix.t[0],
        actors[dstActorId].transformMatrix.t[2] - actors[srcActorId].transformMatrix.t[2]
    );
    return -(distance >= FIELD_ACTOR_DISTANCE_THRESHOLD);
}

void FieldActorCopyPlacement(int dstActorId, int srcActorId) {
    ActorData* dstActor;
    ActorData* srcActor;
    int i;

    srcActor = g_FieldActors[srcActorId].pActorData;
    dstActor = g_FieldActors[dstActorId].pActorData;

    for (i = 0; i < 4; i++) {
        dstActor->walkmeshTriIds[i] = srcActor->walkmeshTriIds[i];
    }
    dstActor->walkmeshId = srcActor->walkmeshId;
    dstActor->curTriNormal.vx = srcActor->curTriNormal.vx;
    dstActor->curTriNormal.vy = srcActor->curTriNormal.vy;
    dstActor->curTriNormal.vz = srcActor->curTriNormal.vz;
    dstActor->position.vx = srcActor->position.vx;
    dstActor->position.vy = srcActor->position.vy;
    dstActor->position.vz = srcActor->position.vz;
    dstActor->scriptYPos = srcActor->scriptYPos;
    dstActor->curYPos = srcActor->curYPos;
    dstActor->curWalkmeshTriMaterial = srcActor->curWalkmeshTriMaterial;

    ((SpriteData*)g_FieldActors[dstActorId].pSpriteData)->groundY =
        ((SpriteData*)g_FieldActors[srcActorId].pSpriteData)->groundY;
    ((SpriteData*)g_FieldActors[dstActorId].pSpriteData)->position.x =
        ((SpriteData*)g_FieldActors[srcActorId].pSpriteData)->position.x;
    ((SpriteData*)g_FieldActors[dstActorId].pSpriteData)->position.y =
        ((SpriteData*)g_FieldActors[srcActorId].pSpriteData)->position.y;
    ((SpriteData*)g_FieldActors[dstActorId].pSpriteData)->position.z =
        ((SpriteData*)g_FieldActors[srcActorId].pSpriteData)->position.z;

    g_FieldActors[dstActorId].transformMatrix.t[0] = g_FieldActors[srcActorId].transformMatrix.t[0];
    g_FieldActors[dstActorId].transformMatrix.t[1] = g_FieldActors[srcActorId].transformMatrix.t[1];
    g_FieldActors[dstActorId].transformMatrix.t[2] = g_FieldActors[srcActorId].transformMatrix.t[2];
}


void FieldClearPartyMaskForCurrentActor(void) {
    int i = 0;
    s32 actorIndex = g_FieldCurActorIndex;
    u8* pMask = &g_FieldPartySlotMask;

    for (; i < MAX_PARTY_MEMBERS; i++) {
        if (g_FieldPartyActorSlots[i] == actorIndex) {
            *pMask &= ~(1 << i);
        }
    }
}


void FieldScriptSetCameraAtFollowTargetY(void) {
    g_FieldCameraAtFollowTargetY = SCRIPT_READ_U8_REL(1);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
}

void FieldScriptSetActorUpdateWhenOffscreen(void) {
    switch (SCRIPT_READ_U8_REL(1)) {
        case 0:
            g_FieldScriptVMCurActor->flags &= ~0x400;
            break;
        case 1:
            g_FieldScriptVMCurActor->flags |= 0x400;
            break;
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
}

void FieldScriptSetVariableBit(void) {
    int mask;
    unsigned int slotIndex;

    slotIndex = (unsigned int) (SCRIPT_IMM_ARG(1)) >> 4;
    mask = 1 << (FieldScriptVMGetInstructionArgument(1) & 0xF);
    FieldScriptMemoryWriteU16(slotIndex, FieldScriptVMGetVariableValue(slotIndex) | mask);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptClearVariableBit(void) {
    int mask;
    unsigned int slotIndex;

    slotIndex = (unsigned int) (SCRIPT_IMM_ARG(1)) >> 4;
    mask = 1 << (FieldScriptVMGetInstructionArgument(1) & 0xF);
    FieldScriptMemoryWriteU16(slotIndex, FieldScriptVMGetVariableValue(slotIndex) & ~mask);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptJumpUnlessVariableBitSet(void) {
    short destination;
    int mask;
    unsigned int slotIndex;

    slotIndex = (unsigned int) (SCRIPT_IMM_ARG(1)) >> 4;
    mask = 1 << (FieldScriptVMGetInstructionArgument(1) & 0xF);
    if (FieldScriptVMGetVariableValue(slotIndex) & mask) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
    } else {
        destination = FieldScriptVMGetInstructionArgument(3);
        g_FieldScriptVMCurActor->scriptInstructionPointer = destination;
    }
}

// Writes the 0x12-byte script instruction at the current instruction pointer: a
// verb byte, the three u16 operands it was handed, and a fixed tail.
void FieldScriptWriteScriptInstruction3U16(int value0, int value1, int value2) {
    SCRIPT_READ_U8_REL(0) = 0x57;
    SCRIPT_READ_U8_REL(1) = 0x81;
    FieldScriptWriteScriptU16(value0, g_FieldScriptVMCurActor->scriptInstructionPointer + 2);
    FieldScriptWriteScriptU16(value1, g_FieldScriptVMCurActor->scriptInstructionPointer + 4);
    FieldScriptWriteScriptU16(value2, g_FieldScriptVMCurActor->scriptInstructionPointer + 6);
    FieldScriptWriteScriptU16(0xC, g_FieldScriptVMCurActor->scriptInstructionPointer + 8);
    SCRIPT_READ_U8_REL(0xA) = 0xFF;
    SCRIPT_READ_U8_REL(0xB) = 0x57;
    SCRIPT_READ_U8_REL(0xC) = 0x8F;
    SCRIPT_READ_U8_REL(0xD) = 0x26;
    SCRIPT_READ_U8_REL(0xE) = 0x1;
    SCRIPT_READ_U8_REL(0xF) = 0x80;
    SCRIPT_READ_U8_REL(0x10) = 0x57;
    SCRIPT_READ_U8_REL(0x11) = 0xF;
}

void FieldScriptPatchJumpInstruction(int value1, int value2) {
    SCRIPT_READ_U8_REL(0xC) = 0x4B;
    FieldScriptWriteScriptU16(value1, g_FieldScriptVMCurActor->scriptInstructionPointer + 0xD);
    FieldScriptWriteScriptU16(value2, g_FieldScriptVMCurActor->scriptInstructionPointer + 0xF);
    SCRIPT_READ_U8_REL(0x11) = 0xFF;
    SCRIPT_READ_U8_REL(0x12) = 0xFF;
    SCRIPT_READ_U8_REL(0x13) = 0x80;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 0xC;
}

void FieldScriptClearParentActor(void) {
    g_FieldScriptVMCurActor->parentActorId = ACTOR_ID_INVALID;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 1;
}


void FieldScriptSetPlayerActorIndexMirror(void) {
    g_FieldPlayerActorIndex16 = FieldScriptVMGetActorIndex(1);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
}


int FieldPartyMemberIncreaseGearHp(int partyMemberIndex, unsigned int amount) {
    int gearId;
    unsigned int maxHp;
    unsigned int newHp;

    gearId = GameCharacterGetGearID(g_GamePartyMembers[partyMemberIndex]);
    if (gearId != GEAR_ID_NONE) {
        maxHp = g_pGameState->gears[gearId].maxHp;
        newHp = g_pGameState->gears[gearId].hp + amount;
        g_pGameState->gears[gearId].hp = newHp;
        if (maxHp < newHp) {
            g_pGameState->gears[gearId].hp = maxHp;
        }
    }
}

int FieldPartyMemberDecreaseGearHp(int partyMemberIndex, unsigned int amount) {
    int gearId;
    int newHp;

    gearId = GameCharacterGetGearID(g_GamePartyMembers[partyMemberIndex]);
    if (gearId != GEAR_ID_NONE) {
        newHp = g_pGameState->gears[gearId].hp - amount;
        if (newHp <= 0) {
            newHp = 1;
        }
        g_pGameState->gears[gearId].hp = newHp;
    }
}

extern s16 g_FieldNumPartyMembersMasks[4];

void FieldScriptVMHandlerIncreasePartyGearHp(void) {
    int mask;
    int amount;
    int i;

    amount = FieldScriptArgument1(1, SCRIPT_READ_U8_REL(3));
    mask = g_FieldNumPartyMembersMasks[SCRIPT_READ_U8_REL(3) & 0x3];

    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if ((g_GamePartyMembers[i] != CHARACTER_ID_NONE) && (mask & 1)) {
            FieldPartyMemberIncreaseGearHp(i, amount);
        }
        mask >>= 1;
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 4;
}

void FieldScriptVMHandlerDecreasePartyGearHp(void) {
    int mask;
    int amount;
    int i;

    amount = FieldScriptArgument1(1, SCRIPT_READ_U8_REL(3));
    mask = g_FieldNumPartyMembersMasks[SCRIPT_READ_U8_REL(3) & 0x3];

    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if ((g_GamePartyMembers[i] != CHARACTER_ID_NONE) && (mask & 1)) {
            FieldPartyMemberDecreaseGearHp(i, amount);
        }
        mask >>= 1;
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 4;
}

void FieldScriptSetParentActor(void) {
    int actorIndex = FieldScriptVMGetActorIndex(1);
    if (actorIndex != ACTOR_ID_INVALID) {
        g_FieldScriptVMCurActor->parentActorId = actorIndex;
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
}


void FieldScriptWriteActorScriptFlags1(void) {
    ActorData* pActorData;
    int actorIndex;

    actorIndex = FieldScriptVMGetActorIndex(1);
    if (actorIndex != ACTOR_ID_INVALID) {
        pActorData = g_FieldActors[actorIndex].pActorData;
        FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(1), pActorData->scriptFlags.flags);
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptWriteActorScriptFlags2(void) {
    ActorData* pActorData;
    int actorIndex;

    actorIndex = FieldScriptVMGetActorIndex(1);
    if (actorIndex != ACTOR_ID_INVALID) {
        pActorData = g_FieldActors[actorIndex].pActorData;
        FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(1), ((u_short*)&pActorData->scriptFlags)[1]);
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptWriteActorFlags3(void) {
    ActorData* pActorData;
    int actorIndex;

    actorIndex = FieldScriptVMGetActorIndex(1);
    if (actorIndex != ACTOR_ID_INVALID) {
        pActorData = g_FieldActors[actorIndex].pActorData;
        FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(1), pActorData->flags);
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptWriteActorFlags4(void) {
    ActorData* pActorData;
    int actorIndex;

    actorIndex = FieldScriptVMGetActorIndex(1);
    if (actorIndex != ACTOR_ID_INVALID) {
        pActorData = g_FieldActors[actorIndex].pActorData;
        FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(1), ((u_short*)&pActorData->flags)[1]);
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

// TODO: These two handlers could use more semantic names since they're likely used
// in certain situations.
void FieldScriptVMConditionalJump6(unsigned short flag) {
    unsigned short argument = SCRIPT_IMM_ARG(1);
    if (argument & flag) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 6;
    } else {
        g_FieldScriptVMCurActor->scriptInstructionPointer = FieldScriptVMGetInstructionArgument(4);
    }
}

void FieldScriptVMConditionalJump5(unsigned short flag) {
    unsigned short argument = SCRIPT_IMM_ARG(1);
    if (argument & flag) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
    } else {
        g_FieldScriptVMCurActor->scriptInstructionPointer = SCRIPT_IMM_ARG(2);
    }
}

void FieldScriptWriteActorDistance(void) {
    int actorIndexA;
    int actorIndexB;
    ActorData* pActorA;
    ActorData* pActorB;
    int distance;

    distance = 0;
    actorIndexA = FieldScriptVMGetActorIndex(3);
    actorIndexB = FieldScriptVMGetActorIndex(4);
    if ((actorIndexA != ACTOR_ID_INVALID) && (actorIndexB != ACTOR_ID_INVALID)) {
        FieldActor* pActors = g_FieldActors;

        pActorA = pActors[actorIndexA].pActorData;
        pActorB = pActors[actorIndexB].pActorData;
        distance = FieldGetVec2Magnitude(
            CONV_TO_GTE(pActorA->position.vx) - CONV_TO_GTE(pActorB->position.vx),
            CONV_TO_GTE(pActorA->position.vz) - CONV_TO_GTE(pActorB->position.vz));
    }
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(1), distance);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
}

// The four halves of an actor's scriptFlags and flags words are tested by the script VM.
void FieldScriptJumpIfActorScriptFlags1(void) {
    FieldScriptVMConditionalJump6(((u_short*)g_FieldActors[FieldScriptVMGetActorIndex(3)].pActorData)[0]);
}

void FieldScriptJumpIfActorScriptFlags2(void) {
    FieldScriptVMConditionalJump6(((u_short*)g_FieldActors[FieldScriptVMGetActorIndex(3)].pActorData)[1]);
}

void FieldScriptJumpIfActorFlags1(void) {
    FieldScriptVMConditionalJump6(((u_short*)g_FieldActors[FieldScriptVMGetActorIndex(3)].pActorData)[2]);
}

void FieldScriptJumpIfActorFlags2(void) {
    FieldScriptVMConditionalJump6(((u_short*)g_FieldActors[FieldScriptVMGetActorIndex(3)].pActorData)[3]);
}

void FieldScriptJumpIfCurrentActorScriptFlags1(void) {
    FieldScriptVMConditionalJump5(((u_short*)g_FieldScriptVMCurActor)[0]);
}

void FieldScriptJumpIfCurrentActorScriptFlags2(void) {
    FieldScriptVMConditionalJump5(((u_short*)g_FieldScriptVMCurActor)[1]);
}

void FieldScriptJumpIfCurrentActorFlags1(void) {
    FieldScriptVMConditionalJump5(((u_short*)g_FieldScriptVMCurActor)[2]);
}

void FieldScriptJumpIfCurrentActorFlags2(void) {
    FieldScriptVMConditionalJump5(((u_short*)g_FieldScriptVMCurActor)[3]);
}

void FieldScriptWriteFlagsWord(unsigned int flag) {
    FieldScriptMemoryWriteU16(SCRIPT_IMM_ARG(1), (unsigned short)flag);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptWriteCurrentActorScriptFlags1(void) {
    FieldScriptWriteFlagsWord(((u_short*)g_FieldScriptVMCurActor)[0]);
}

void FieldScriptWriteCurrentActorScriptFlags2(void) {
    FieldScriptWriteFlagsWord(((u_short*)g_FieldScriptVMCurActor)[1]);
}

void FieldScriptWriteCurrentActorFlags1(void) {
    FieldScriptWriteFlagsWord(((u_short*)g_FieldScriptVMCurActor)[2]);
}

void FieldScriptWriteCurrentActorFlags2(void) {
    FieldScriptWriteFlagsWord(((u_short*)g_FieldScriptVMCurActor)[3]);
}

// Sets or clears a 16-bit half of the current actor's flags from a script argument.
void FieldScriptModifyActorFlags(void) {
    int argument = SCRIPT_IMM_ARG_ALIGNED(1);

    switch (SCRIPT_READ_U8_REL(1)) {
        case 0:
            g_FieldScriptVMCurActor->scriptFlags.flags |= argument;
            break;
        case 1:
            g_FieldScriptVMCurActor->scriptFlags.flags |= argument << 16;
            break;
        case 2:
            g_FieldScriptVMCurActor->flags |= argument;
            break;
        case 3:
            g_FieldScriptVMCurActor->flags |= argument << 16;
            break;
        case 4:
            g_FieldScriptVMCurActor->scriptFlags.flags &= ~argument;
            break;
        case 5:
            g_FieldScriptVMCurActor->scriptFlags.flags &= ~(argument << 16);
            break;
        case 6:
            g_FieldScriptVMCurActor->flags &= ~argument;
            break;
        case 7:
            g_FieldScriptVMCurActor->flags &= ~(argument << 16);
            break;
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 4;
}

// Fills encounterSlots[0..encounterSlotCount-1] with distinct random numbers in [0, encounterSlotPeriod] and
// bumps them by one, so the empty mark 0xFFFF becomes 0.
extern int rand(void);

void FieldScheduleRandomEncounters(void) {
    int i;
    int j;
    int value;
    u16 emptyValue;

    g_FieldState.encounterSlotTimer = g_FieldState.encounterSlotPeriod;
    if (g_FieldState.encounterSlotCount == 0) {
        g_FieldState.encounterSlotPeriod = 0;
        return;
    }
    emptyValue = FIELD_ENCOUNTER_SLOT_EMPTY;
    for (i = FIELD_ENCOUNTER_SLOT_COUNT - 1; i >= 0; i--) {
        g_FieldState.encounterSlots[i] = emptyValue;
    }
    for (i = 0; i < g_FieldState.encounterSlotCount; i++) {
retry:
        value = ((rand() * (g_FieldState.encounterSlotPeriod + 1)) >> 15) & 0xFFFF;
        for (j = 0; j < FIELD_ENCOUNTER_SLOT_COUNT; j++) {
            if (g_FieldState.encounterSlots[j] == value) {
                goto retry;
            }
        }
        g_FieldState.encounterSlots[i] = value;
    }
    for (i = 0; i < g_FieldState.encounterSlotCount; i++) {
        g_FieldState.encounterSlots[i]++;
    }
}

void FieldScriptSetRandomEncounterParams(void) {
    int count;

    g_FieldState.encounterSlotPeriod = FieldScriptVMGetArgument(1);
    count = FieldScriptVMGetArgument(3);
    g_FieldState.encounterSlotCount = count;
    if (count > FIELD_ENCOUNTER_SLOT_COUNT) {
        g_FieldState.encounterSlotCount = FIELD_ENCOUNTER_SLOT_COUNT;
    }
    FieldScheduleRandomEncounters();
    g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
}

void FieldScriptSetActorMovementFlag(void) {
    switch (SCRIPT_READ_U8_REL(1)) {
        case 0:
            if (g_FieldScriptVMCurActor->scriptFlags.flags & FIELD_SCRIPT_FLAG_ROTATION_LOCKED) {
                g_FieldScriptVMCurActor->scriptFlags.flags &= ~FIELD_SCRIPT_FLAG_ROTATION_LOCKED;
            }
            if (g_FieldScriptVMCurActor->flags & 0x80000) {
                SpriteData* pSpriteData = g_FieldActors[g_FieldCurActorIndex].pSpriteData;

                pSpriteData->moveSpeed = 0;
                pSpriteData->step.z = 0;
                pSpriteData->step.x = 0;
                g_FieldScriptVMCurActor->flags &= ~0x80000;
            }
            break;
        case 1:
            g_FieldScriptVMCurActor->scriptFlags.flags |= FIELD_SCRIPT_FLAG_ROTATION_LOCKED;
            g_FieldScriptVMCurActor->lockedRotationY = *(u_short*)&g_FieldScriptVMCurActor->rotation.vy;
            break;
        case 2:
            g_FieldScriptVMCurActor->flags |= 0x80000;
            break;
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
}

extern s32 g_FieldStreamReadyFlag;

void FieldScriptWaitForStreamReady(void) {
    if (g_FieldStreamReadyFlag == 0) {
        g_FieldScriptVMCurActor->scriptInstructionPointer -= 1;
    } else {
        g_FieldStreamReadyFlag = 0;
        g_FieldScriptVMCurActor->scriptInstructionPointer += 1;
    }
    g_FieldScriptVMStopFlag = 1;
}

extern s32 g_FieldStreamSceneActive;
extern s32 g_FieldMode;
extern s32 g_FieldStreamFlags;

void FieldScriptStartStreamWithSeds(void) {
    if (g_FieldBattleGate == 0) {
        g_FieldScriptVMStopFlag = 1;
        g_FieldScriptVMCurActor->scriptInstructionPointer -= 1;
    } else {
        g_FieldStream.fileIndex = FieldScriptArgument1(1, SCRIPT_READ_U8_REL(0xB));
        g_FieldStream.startSector = FieldScriptArgument2(3, SCRIPT_READ_U8_REL(0xB));
        g_FieldStream.frameBase = FieldScriptArgument3(5, SCRIPT_READ_U8_REL(0xB));
        g_FieldStream.totalFrames = FieldScriptArgument4(7, SCRIPT_READ_U8_REL(0xB));
        g_FieldStream.id = FieldScriptArgument5(9, SCRIPT_READ_U8_REL(0xB));
        g_FieldStream.unk12 = 0x140;
        g_FieldStream.unk14 = 0x100;
        g_FieldStreamFlags = 0x40;
        g_FieldStream.imageX2 = 0;
        g_FieldStream.imageY1 = 0;
        g_FieldStream.imageX1 = 0;
        g_FieldStream.imageY2 = 0x100;
        g_FieldStream.loopPlayback = 0;
        g_FieldStream.rgb24 = 1;
        g_FieldStream.type &= 0xF;
        g_FieldMode = 0;
        g_FieldStreamSceneActive = 1;
        g_FieldScriptVMStopFlag = 1;
        g_FieldScriptVMCurActor->scriptInstructionPointer += 12;
    }
}

void FieldScriptStartStream(void) {
    int value;

    if (g_FieldBattleGate == 0) {
        g_FieldScriptVMStopFlag = 1;
        g_FieldScriptVMCurActor->scriptInstructionPointer -= 1;
    } else {
        g_FieldStream.fileIndex = FieldScriptVMGetArgument(1);
        g_FieldStream.startSector = FieldScriptVMGetArgument(3);
        g_FieldStream.totalFrames = FieldScriptVMGetArgument(5);
        value = g_FieldStream.type = FieldScriptVMGetArgument(7);
        g_FieldStream.unk12 = 0x140;
        g_FieldStream.unk14 = 0x100;
        g_FieldStream.type &= 0xF;
        g_FieldStreamFlags = value & 0xC0;
        g_FieldStream.frameBase = 1;
        switch (g_FieldStream.type) {
            case 0:
                g_FieldStream.imageX1 = 0x140;
                g_FieldStream.imageY1 = 0;
                g_FieldStream.imageX2 = 0x140;
                g_FieldStream.imageY2 = 0x100;
                g_FieldMode = 1;
                g_FieldStream.rgb24 = 0;
                break;
            case 1:
                g_FieldStream.imageX2 = 0;
                g_FieldStream.imageY1 = 0;
                g_FieldStream.imageX1 = 0;
                g_FieldStream.imageY2 = 0x100;
                g_FieldMode = 0;
                g_FieldStream.rgb24 = 0;
                break;
            case 2:
                g_FieldStream.imageX2 = 0;
                g_FieldStream.imageY1 = 0;
                g_FieldStream.imageX1 = 0;
                g_FieldStream.imageY2 = 0x100;
                g_FieldMode = 0;
                g_FieldStream.rgb24 = 1;
                break;
        }
        g_FieldStream.id = 0xFF;
        g_FieldStream.loopPlayback = 0;
        g_FieldStreamSceneActive = 1;
        g_FieldScriptVMStopFlag = 1;
        g_FieldScriptVMCurActor->scriptInstructionPointer += 9;
    }
}

void FieldScriptStartStepStream(void) {
    u16 value;
    int type;
    s16 pos;
    u16 ip;
    u16 *pIp;

    g_FieldStream.fileIndex = FieldScriptVMGetArgument(1);
    g_FieldStream.startSector = FieldScriptVMGetArgument(3);
    g_FieldStream.frameBase = FieldScriptVMGetArgument(5);
    g_FieldStream.totalFrames = FieldScriptVMGetArgument(7);
    value = FieldScriptVMGetArgument(9);
    g_FieldStream.type = value;
    type = value;
    if (type == 0xFE) {
        g_FieldStream.loopPlayback = 1;
    } else {
        g_FieldStream.loopPlayback = 0;
    }
    pos = FieldScriptVMGetArgument(0xB);
    g_FieldStream.imageX1 = pos;
    g_FieldStream.imageX2 = pos;
    pos = FieldScriptVMGetArgument(0xD);
    g_FieldStream.imageY1 = pos;
    g_FieldStream.imageY2 = pos;
    g_FieldStream.unk12 = FieldScriptVMGetArgument(0xF);
    g_FieldStream.unk14 = FieldScriptVMGetArgument(0x11);
    g_FieldStreamFlags = type & 0x40;
    g_FieldStream.id = 0xFF;
    g_FieldMode = 2;
    g_FieldStream.rgb24 = 0;
    g_FieldStream.type &= 0xF;
    pIp = &g_FieldScriptVMCurActor->scriptInstructionPointer;
    ip = *pIp;
    g_FieldStreamSceneActive = 1;
    *pIp = ip + 0x13;
}


extern s32 g_FieldScriptFadeDuration;
extern s32 g_FieldScriptFadeMode;

void FieldScriptStartFade1(void) {
    g_FieldScriptFadeDuration = FieldScriptVMGetArgument(1);
    g_FieldScriptFadeMode = 1;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptStartFade2(void) {
    g_FieldScriptFadeDuration = FieldScriptVMGetArgument(1);
    g_FieldScriptFadeMode = 2;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptSetClipDimensions(void) {
    FieldSetClipDimensions(
        FieldScriptVMGetArgument(1),
        FieldScriptVMGetArgument(3),
        FieldScriptVMGetArgument(5),
        FieldScriptVMGetArgument(7)
    );
    g_FieldScriptVMCurActor->scriptInstructionPointer += 9;
}

void FieldScriptStartFade3(void) {
    g_FieldScriptFadeDuration = FieldScriptVMGetArgument(1);
    g_FieldScriptFadeMode = 3;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptSetActorColors(void) {
    ActorData* pActorData;
    int actorIndex = FieldScriptVMGetActorIndex(2);

    if (actorIndex != ACTOR_ID_INVALID) {
        pActorData = g_FieldActors[actorIndex].pActorData;
        if (SCRIPT_READ_U8_REL(1) & FIELD_ACTOR_COLOR_SET_PRIMARY) {
            pActorData->red = FieldScriptVMGetArgument(3);
            pActorData->green = FieldScriptVMGetArgument(5);
            pActorData->blue = FieldScriptVMGetArgument(7);
        }
        if (SCRIPT_READ_U8_REL(1) & FIELD_ACTOR_COLOR_SET_SECONDARY) {
            pActorData->red2 = FieldScriptVMGetArgument(3);
            pActorData->green2 = FieldScriptVMGetArgument(5);
            pActorData->blue2 = FieldScriptVMGetArgument(7);
        }
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 9;
}

void FieldScriptSetCurrentActorColors(void) {
    if (SCRIPT_READ_U8_REL(1) & FIELD_ACTOR_COLOR_SET_PRIMARY) {
        g_FieldScriptVMCurActor->red = FieldScriptVMGetArgument(2);
        g_FieldScriptVMCurActor->green = FieldScriptVMGetArgument(4);
        g_FieldScriptVMCurActor->blue = FieldScriptVMGetArgument(6);
    }
    if (SCRIPT_READ_U8_REL(1) & FIELD_ACTOR_COLOR_SET_SECONDARY) {
        g_FieldScriptVMCurActor->red2 = FieldScriptVMGetArgument(2);
        g_FieldScriptVMCurActor->green2 = FieldScriptVMGetArgument(4);
        g_FieldScriptVMCurActor->blue2 = FieldScriptVMGetArgument(6);
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 8;
}

extern void SpriteSetDirectionAndRefreshFrames(void*, int);

void FieldScriptSetSpriteDirection(void) {
    SpriteSetDirectionAndRefreshFrames(g_FieldActors[g_FieldCurActorIndex].pSpriteData, FieldScriptVMGetArgument(1));
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

extern s32 g_FieldScreenScrollX;
extern s32 g_FieldScreenScrollY;

void FieldScriptSetScreenScroll(void) {
    g_FieldScreenScrollX = FieldScriptVMGetArgument(1);
    g_FieldScreenScrollY = FieldScriptVMGetArgument(3);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
}


void FieldScriptSetSoundElementMask(void) {
    g_FieldSoundElementMask = FieldScriptVMGetArgument(1);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

extern void SoundFadeElementVolumeByIndex(int, int, int);

void FieldScriptSetSoundElementVolumeFade(void) {
    SoundFadeElementVolumeByIndex(FieldScriptVMGetArgument(3) * 2, FieldScriptVMGetArgument(1), FieldScriptVMGetArgument(5));
    g_FieldScriptVMCurActor->scriptInstructionPointer += 7;
}

extern void SoundSetElementVolumeByIndex(int, int);

void FieldScriptSetSoundElementVolume(void) {
    SoundSetElementVolumeByIndex(FieldScriptVMGetArgument(3) * 2, FieldScriptVMGetArgument(1));
    g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
}

extern void SoundSetElementPanByIndex(int, int);

void FieldScriptSetSoundElementPan(void) {
    SoundSetElementPanByIndex(FieldScriptVMGetArgument(3) * 2, FieldScriptVMGetArgument(1));
    g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
}

void FieldScriptPlaySoundOnPair(void) {
    FieldPlaySoundOnPair(FieldScriptVMGetArgument(1), FieldScriptVMGetArgument(3));
    g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
}

void FieldScriptPlaySoundOnPairWithLevels(void) {
    FieldPlaySoundElementPair(
        FieldScriptVMGetArgument(1),
        FieldScriptVMGetArgument(5),
        FieldScriptVMGetArgument(3),
        FieldScriptVMGetArgument(7)
    );
    g_FieldScriptVMCurActor->scriptInstructionPointer += 9;
}

extern int SoundGetActiveElementMask(int);

void FieldScriptWaitSoundElementStopped(void) {
    int inputMask = SoundGetActiveElementMask(-1);

    if ((inputMask & (FieldScriptVMGetArgument(1) << 8)) == 0) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
    } else {
        g_FieldScriptVMCurActor->scriptInstructionPointer -= 1;
    }
    g_FieldScriptVMStopFlag = 1;
}

extern void FieldPlaySoundOnPair(int, int);

void FieldScriptPlaySoundOnPair3(void) {
    FieldPlaySoundOnPair(FieldScriptVMGetArgument(1), 3);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

extern void FieldPlaySoundElementPair(int, int, int, int);

void FieldScriptPlaySoundOnPair3WithLevels(void) {
    FieldPlaySoundElementPair(FieldScriptVMGetArgument(1), FieldScriptVMGetArgument(5), FieldScriptVMGetArgument(3), 3);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 7;
}

extern s32 g_FieldBattleGate;
extern s32 g_GameAudioFadeInPending;

void FieldScriptLoadWdsBankMuted(void) {
    if (g_FieldBattleGate == 0) {
        g_FieldScriptVMStopFlag = 1;
    } else {
        g_GameAudioFadeInPending = 0;
        FieldScriptRequestWdsBank();
    }
}

void FieldScriptLoadWdsBank(void) {
    if (g_FieldBattleGate == 0) {
        g_FieldScriptVMStopFlag = 1;
    } else {
        g_GameAudioFadeInPending = -1;
        FieldScriptRequestWdsBank();
    }
}

extern s32 g_GameWdsStreamInProgress;
extern void FieldFreePendingAudioManager(void);
extern void SoundFreeLoadedWdsAndAudioManager(void);
extern void FieldStartWdsBankLoad(int, int);

void FieldScriptRequestWdsBank(void) {
    s32 stopValue;
    int characterId = FieldScriptVMGetArgument(1);

    if (g_FieldEntryRoutineFinished == 0) {
        FieldFreePendingAudioManager();
        if (characterId != g_GameRequestedWdsBankIndex) {
            SoundFreeLoadedWdsAndAudioManager();
            g_GameWdsBankLoadState = -1;
        }
        g_GameRequestedWdsBankIndex = characterId;
        g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
        return;
    }
    if (FieldArchiveTryDataSync() != 0 || g_FieldBattleGate == 0) {
        g_FieldScriptVMStopFlag = 1;
        return;
    }
    stopValue = TRUE;
    if (g_GameWdsStreamInProgress != stopValue && g_GameWdsBankLoadState != -1) {
        if (characterId != g_GameRequestedWdsBankIndex) {
            SoundFreeLoadedWdsAndAudioManager();
            g_GameRequestedWdsBankIndex = characterId;
            g_GameWdsBankLoadState = -1;
            FieldStartWdsBankLoad(characterId, 0);
        }
        g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
    } else {
        g_FieldScriptVMStopFlag = stopValue;
    }
}

void FieldScriptStartCameraShake(void) {
    int x = FieldScriptVMGetArgument(1);
    int y = FieldScriptVMGetArgument(3);
    int z = FieldScriptVMGetArgument(5);
    int frames = FieldScriptVMGetArgument(7);

    if (frames == 0) {
        frames = 1;
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 9;
    g_Scene.shakeStepX = ((x << 16) - g_Scene.shakeAmplitudeX) / frames;
    g_Scene.shakeStepY = ((z << 16) - g_Scene.shakeAmplitudeY) / frames;
    g_Scene.shakeStepZ = ((y << 16) - g_Scene.shakeAmplitudeY) / frames;
    g_Scene.shakeFrames = frames;
    g_Scene.shakeActive = 1;
    if (x == 0 && z == 0 && y == 0) {
        g_Scene.shakeFrames = frames + 2;
        g_Scene.shakeStopWhenFinished = 1;
    } else {
        g_Scene.shakeStopWhenFinished = 0;
    }
}