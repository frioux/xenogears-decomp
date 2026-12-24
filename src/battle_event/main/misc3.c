#include "common.h"
#include "battle/actor.h"
#include "battle/battle_work.h"
#include "battle/command_queue.h"
#include "battle/menu.h"
#include "battle/scene.h"
#include "battle/state.h"
#include "battle/tasks.h"
#include "battle_event/event.h"
#include "main/game.h"
#include "system/animation.h"
#include "system/archive.h"
#include "system/sound.h"
#include "system/sprite.h"

// The event script opcodes, named after their BattleEventOp* handlers.
#define BATTLE_EVENT_OP_RETURN 0x00
#define BATTLE_EVENT_OP_JUMP 0x01
#define BATTLE_EVENT_OP_JUMP_UNLESS 0x02
#define BATTLE_EVENT_OP_REQUEST 0x03
#define BATTLE_EVENT_OP_REQUEST_WAIT_START 0x04
#define BATTLE_EVENT_OP_REQUEST_WAIT_END 0x05
#define BATTLE_EVENT_OP_SET 0x06
#define BATTLE_EVENT_OP_SET_TRUE 0x07
#define BATTLE_EVENT_OP_CLEAR 0x08
#define BATTLE_EVENT_OP_ADD 0x09
#define BATTLE_EVENT_OP_SUB 0x0A
#define BATTLE_EVENT_OP_BIT_SET 0x0B
#define BATTLE_EVENT_OP_BIT_CLEAR 0x0C
#define BATTLE_EVENT_OP_INCREMENT 0x0D
#define BATTLE_EVENT_OP_DECREMENT 0x0E
#define BATTLE_EVENT_OP_AND 0x0F
#define BATTLE_EVENT_OP_OR 0x10
#define BATTLE_EVENT_OP_XOR 0x11
#define BATTLE_EVENT_OP_SHIFT_LEFT 0x12
#define BATTLE_EVENT_OP_SHIFT_RIGHT 0x13
#define BATTLE_EVENT_OP_RANDOM 0x14
#define BATTLE_EVENT_OP_RANDOM_BELOW 0x15
#define BATTLE_EVENT_OP_MUL 0x16
#define BATTLE_EVENT_OP_DIV 0x17
#define BATTLE_EVENT_OP_SHOW_MESSAGE 0x18
#define BATTLE_EVENT_OP_SHOW_MESSAGE_AS 0x19
#define BATTLE_EVENT_OP_SET_TEXT_WINDOW 0x1A
#define BATTLE_EVENT_OP_SET_SPEAKER 0x1B
#define BATTLE_EVENT_OP_HIDE_PANELS 0x1C
#define BATTLE_EVENT_OP_SHOW_PANELS 0x1D
#define BATTLE_EVENT_OP_FADE_OUT 0x1E
#define BATTLE_EVENT_OP_FADE_IN 0x1F
#define BATTLE_EVENT_OP_FORCE_EXIT_CALL 0x20
#define BATTLE_EVENT_OP_SKIP_EXIT_ANIMATION 0x21
#define BATTLE_EVENT_OP_STOP_SCRIPTS 0x22
#define BATTLE_EVENT_OP_RUN_TRACKED_ACTOR_COMMAND 0x23
#define BATTLE_EVENT_OP_SET_NEXT_ENCOUNTER 0x24
#define BATTLE_EVENT_OP_REQUEST_DISC_CHANGE 0x25
#define BATTLE_EVENT_OP_SET_NEXT_MAP 0x26
#define BATTLE_EVENT_OP_REQUEST_MOVIE 0x27
#define BATTLE_EVENT_OP_FADE 0x28
#define BATTLE_EVENT_OP_SHAKE 0x29
#define BATTLE_EVENT_OP_PLAY_SPRITE_ANIMATION 0x2A
#define BATTLE_EVENT_OP_WAIT 0x2B
#define BATTLE_EVENT_OP_SET_RUN_ORDER 0x2C
#define BATTLE_EVENT_OP_PLAY_MUSIC 0x2D
#define BATTLE_EVENT_OP_LOAD_MUSIC_MUTED 0x2E
#define BATTLE_EVENT_OP_FADE_MUSIC_VOLUME 0x2F
#define BATTLE_EVENT_OP_MUTE_MUSIC 0x30
#define BATTLE_EVENT_OP_PLAY_SOUND_EFFECT 0x31
#define BATTLE_EVENT_OP_NOP 0x32
#define BATTLE_EVENT_OP_STOP_MUSIC 0x33
#define BATTLE_EVENT_OP_NOP2 0x34
#define BATTLE_EVENT_OP_LOAD_SPRITE 0x35
#define BATTLE_EVENT_OP_FREE_SPRITE 0x36
#define BATTLE_EVENT_OP_END_BATTLE 0x37
#define BATTLE_EVENT_OP_SET_ACTOR_ANIMATION 0x38
#define BATTLE_EVENT_OP_PUT_LEADER_IN_GEAR 0x39
#define BATTLE_EVENT_OP_PLAY_ACTOR_ANIMATION 0x3A
#define BATTLE_EVENT_OP_REPLAY_ACTOR_ANIMATION 0x3B
#define BATTLE_EVENT_OP_STOP_ACTOR 0x3C
#define BATTLE_EVENT_OP_CLEAR_ACTOR_SCRIPT_WAIT 0x3D
#define BATTLE_EVENT_OP_RUN_ACTOR_TO_POINT 0x3E
#define BATTLE_EVENT_OP_MOVE_ACTOR_TO_POINT 0x3F
#define BATTLE_EVENT_OP_FREE_SPRITE_AND_HOLD_CAMERA 0x40
#define BATTLE_EVENT_OP_SET_SOUND_VOLUME 0x41
#define BATTLE_EVENT_OP_SETUP_GEAR_PANEL 0x42
#define BATTLE_EVENT_OP_RELEASE_SPRITE_COLUMN 0x43
#define BATTLE_EVENT_OP_CLEAR_ACTOR_COUNTDOWNS 0x44
#define BATTLE_EVENT_OP_ATTACK_ANIMATION 0x45
#define BATTLE_EVENT_OP_RUN_ACTOR_STAGE_ANIMATION 0x46
#define BATTLE_EVENT_OP_UNLOAD_ACTOR_ARCHIVE 0x47
#define BATTLE_EVENT_OP_PLAY_SOUND_EFFECT_FILES 0x48
#define BATTLE_EVENT_OP_SET_DISC_CHANGE_FADE 0x49
#define BATTLE_EVENT_OP_START_HYPER_MODE 0x4A
#define BATTLE_EVENT_OP_SET_AFFINITY_FLAG1 0x4B

s32 BattleEventOpPlayMusic(s32 actor, u8 *pCommand) {
    BattleEventReadArgs(pCommand, 1, 0, 1);
    BattleEventPlayMusic(g_BattlePrimPool->args[0], BATTLE_EVENT_MUSIC_VOLUME);
    return 3;
}

s32 BattleEventOpLoadMusicMuted(s32 actor, u8 *pCommand) {
    BattleEventReadArgs(pCommand, 1, 0, 1);
    BattleEventPlayMusic(g_BattlePrimPool->args[0], 0);
    return 3;
}

s32 BattleEventOpFadeMusicVolume(s32 actor, u8 *pCommand) {
    BattleEventReadArgs(pCommand, 2, 0, 1);
    g_BattlePrimPool->musicVolume = g_BattlePrimPool->args[0];
    BattleEventFadeMusic(g_BattlePrimPool->args[0], g_BattlePrimPool->args[1]);
    return 5;
}

s32 BattleEventOpMuteMusic(s32 actor, u8 *pCommand) {
    s32 volume;

    volume = 0;
    BattleEventReadArgs(pCommand, 1, 0, 1);
    if (g_BattlePrimPool->args[0] == 0) {
        volume = g_BattlePrimPool->musicVolume;
    }
    BattleEventFadeMusic(volume, 0);
    return 3;
}

s32 BattleEventOpPlaySoundEffect(s32 actor, u8 *pCommand) {
    SoundFile *pSoundBank;

    BattleEventReadArgs(pCommand, 4, 0, 1);
    if (g_BattlePrimPool->args[3] == 0) {
        pSoundBank = g_BattlePrimPool->pSoundFile;
    } else {
        pSoundBank = g_BattleSoundBankMain;
    }
    SoundPlaySoundEffectOnFreePairWithLevels((pSoundBank->sedId << 16) | g_BattlePrimPool->args[0], (s16)g_BattlePrimPool->args[1], (s16)g_BattlePrimPool->args[2]);
    return 9;
}

s32 BattleEventOpSetSoundVolume(s32 actor, u8 *pCommand) {
    SoundFile *pSoundBank;

    BattleEventReadArgs(pCommand, 3, 0, 1);
    if (g_BattlePrimPool->args[2] == 0) {
        pSoundBank = g_BattlePrimPool->pSoundFile;
    } else {
        pSoundBank = g_BattleSoundBankMain;
    }
    SoundSetElementVolumeById((pSoundBank->sedId << 16) | g_BattlePrimPool->args[0], g_BattlePrimPool->args[1]);
    return 7;
}

s32 BattleEventOpNop(s32 actor, u8 *pCommand) {
    return 1;
}

s32 BattleEventOpStopMusic(s32 actor, u8 *pCommand) {
    if (g_BattlePrimPool->musicLoaded != 0) {
        SoundStopAudioManager(g_BattleAudioManager);
        BattleUpdateFrame();
        SoundDestroyAudioManager(g_BattleAudioManager);
        g_BattlePrimPool->musicLoaded = 0;
    }
    return 1;
}

s32 BattleEventOpNop2(s32 actor, u8 *pCommand) {
    return 1;
}

s32 BattleEventOpPutLeaderInGear(s32 actor, u8 *pCommand) {
    g_BattleSlotGearIds[0] = 0;
    g_GameState.characters[0].gearId = 0;
    BattleClaimPartyGearArea(0);
    BattleReloadActorSlot(0);
    g_BattleCommandQueue->statRedrawFlags[0] = 1;
    g_BattleWorkBlock.slots->state.flags |= BATTLE_SLOT_GEAR_STATUS_FLAG;
    BattleLeaveSlotArea(0);
    g_BattleSlotInGear[0] = 2;
    g_BattleGraphicsWork->digitPanels[0].status = BATTLE_DIGIT_PANEL_FUEL;
    g_BattleStateWork.slots[0].isGear = 1;
    return 1;
}

s32 BattleEventOpPlayActorAnimation(s32 actor, u8 *pCommand) {
    u8 slot;

    BattleEventReadArgs(pCommand, 2, 0, 1);
    slot = BattleEventActorSlot(g_BattlePrimPool->args[0]);
    BattleEventPlayActorAnimation(slot, (s16)g_BattlePrimPool->args[1]);
    return 5;
}

s32 BattleEventOpReplayActorAnimation(s32 actor, u8 *pCommand) {
    u8 slot;

    BattleEventReadArgs(pCommand, 1, 0, 1);
    slot = BattleEventActorSlot(g_BattlePrimPool->args[0]);
    BattleEventReplayActorAnimation(slot);
    return 3;
}

s32 BattleEventOpStopActor(s32 actor, u8 *pCommand) {
    u8 slot;

    BattleEventReadArgs(pCommand, 1, 0, 1);
    slot = BattleEventActorSlot(g_BattlePrimPool->args[0]);
    BattleEventStopActor(slot);
    return 3;
}

s32 BattleEventOpClearActorScriptWait(s32 actor, u8 *pCommand) {
    u8 slot;

    BattleEventReadArgs(pCommand, 1, 0, 1);
    slot = BattleEventActorSlot(g_BattlePrimPool->args[0]);
    BattleEventClearActorScriptWait(slot);
    return 3;
}

s32 BattleEventOpRunActorToPoint(s32 actor, u8 *pCommand) {
    s32 slot;
    s32 length;

    BattleEventReadArgs(pCommand, 4, 0, 1);
    length = 0;
    slot = BattleEventActorSlot(g_BattlePrimPool->args[0]);
    if (g_BattleEventMoveStarted[slot] == 0) {
        g_BattlePrimPool->actorBusy[slot] = 1;
        g_BattleEventMoveStarted[slot] = 1;
        BattleEventRunActorToPoint(slot, g_BattlePrimPool->args[1], g_BattlePrimPool->args[2], g_BattlePrimPool->args[3]);
    } else if (g_BattlePrimPool->actorBusy[slot] == 0) {
        g_BattleEventMoveStarted[slot] = 0;
        length = 9;
    }
    return length;
}

s32 BattleEventOpMoveActorToPoint(s32 actor, u8 *pCommand) {
    s32 slot;
    s32 length;

    BattleEventReadArgs(pCommand, 4, 0, 1);
    length = 0;
    slot = BattleEventActorSlot(g_BattlePrimPool->args[0]);
    if (g_BattleEventMoveStarted[slot] == 0) {
        g_BattlePrimPool->actorBusy[slot] = 1;
        g_BattleEventMoveStarted[slot] = 1;
        BattleEventMoveActorToPoint(slot, g_BattlePrimPool->args[1], g_BattlePrimPool->args[2], g_BattlePrimPool->args[3]);
    } else if (g_BattlePrimPool->actorBusy[slot] == 0) {
        g_BattleEventMoveStarted[slot] = 0;
        length = 9;
    }
    return length;
}

s32 BattleEventOpAttackAnimation(s32 actor, u8 *pCommand) {
    u8 slot;
    u8 targetSlot;
    s32 length;

    BattleEventReadArgs(pCommand, 4, 0, 1);
    length = 0;
    slot = BattleEventActorSlot(g_BattlePrimPool->args[0]);
    targetSlot = BattleEventActorSlot(g_BattlePrimPool->args[1]);
    g_BattleCommandQueue->count = 0;
    BattleClearQueuedCommandAmounts();
    g_BattleStateWork.commands[0].kinds[targetSlot] = g_BattlePrimPool->args[3];
    if (g_BattleEventMoveStarted[slot] == 0) {
        g_BattlePrimPool->actorBusy[slot] = 1;
        g_BattleEventMoveStarted[slot] = 1;
        BattleEventAimActorAt(slot, targetSlot);
        while (ArchiveDataSync() != 0) {
            BattleUpdateFrame();
        }
        BattleEventPlayActorAnimation(slot, (s16)g_BattlePrimPool->args[2]);
    } else if (g_BattlePrimPool->actorBusy[slot] == 0) {
        g_BattleEventMoveStarted[slot] = 0;
        length = 9;
    }
    return length;
}

s32 BattleEventOpRunActorStageAnimation(s32 actor, u8 *pCommand) {
    u8 slot;
    u8 targetSlot;

    g_BattleCommandQueue->count = 0;
    BattleClearQueuedCommandAmounts();
    BattleEventReadArgs(pCommand, 3, 0, 1);
    slot = BattleEventActorSlot(g_BattlePrimPool->args[0]);
    targetSlot = BattleEventActorSlot(g_BattlePrimPool->args[1]);
    BattleEventLoadActorStageFile(slot, g_BattlePrimPool->args[2]);
    BattleEventRunActorStageAnimation(slot, targetSlot);
    return 7;
}

s32 BattleEventOpUnloadActorArchive(s32 actor, u8 *pCommand) {
    BattleUnloadActorArchive();
    return 1;
}

s32 BattleEventOpSetupGearPanel(s32 actor, u8 *pCommand) {
    BattleSetupGearCommandPanel(0);
    return 1;
}

s32 BattleEventOpReleaseSpriteColumn(s32 actor, u8 *pCommand) {
    BattleReleaseSpriteColumnWork(0);
    return 1;
}

s32 BattleEventOpClearActorCountdowns(s32 actor, u8 *pCommand) {
    s32 i;

    for (i = 0; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
        if (g_BattleActors[i] != NULL) {
            g_BattleActors[i]->isCountdownPending = 0;
        }
    }
    return 1;
}

s32 BattleEventOpPlaySoundEffectFiles(s32 actor, u8 *pCommand) {
    BattleEventReadArgs(pCommand, 2, 0, 1);
    BattleLoadSoundEffectFilesAndPlay(g_BattlePrimPool->args[0], g_BattlePrimPool->args[1]);
    return 5;
}

void BattleEventRunScripts(s32 arg) {
    u8 running;
    u8 actor;
    u8 budget;
    u32 i;
    u16 offset;
    s32 length;

    BattleLoadSoundWdsFile();
    BattleSetHighlightedSlots(0);
    if (g_BattlePrimPool->scriptsDisabled == 0) {
        running = 1;
        do {
            for (i = 0; i < g_BattleEventData->actorCount; i++) {
                actor = g_BattlePrimPool->runOrder[i];
                BattleUpdateFrame();
                budget = BATTLE_EVENT_COMMANDS_PER_TURN;
                do {
                    offset = BattleEventSelectLevel(&g_BattlePrimPool->slots[actor]);
                    switch (g_BattlePrimPool->pCode[offset]) {
                    case BATTLE_EVENT_OP_RETURN:
                        length = BattleEventOpReturn(actor);
                        budget = 1;
                        break;
                    case BATTLE_EVENT_OP_JUMP:
                        length = BattleEventOpJump(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_JUMP_UNLESS:
                        length = BattleEventOpJumpUnless(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_REQUEST:
                        length = BattleEventOpRequest(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_REQUEST_WAIT_START:
                        length = BattleEventOpRequestWaitStart(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_REQUEST_WAIT_END:
                        length = BattleEventOpRequestWaitEnd(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_SET:
                        length = BattleEventOpSet(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_SET_TRUE:
                        length = BattleEventOpSetTrue(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_CLEAR:
                        length = BattleEventOpClear(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_ADD:
                        length = BattleEventOpAdd(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_SUB:
                        length = BattleEventOpSub(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_BIT_SET:
                        length = BattleEventOpBitSet(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_BIT_CLEAR:
                        length = BattleEventOpBitClear(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_INCREMENT:
                        length = BattleEventOpIncrement(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_DECREMENT:
                        length = BattleEventOpDecrement(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_AND:
                        length = BattleEventOpAnd(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_OR:
                        length = BattleEventOpOr(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_XOR:
                        length = BattleEventOpXor(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_SHIFT_LEFT:
                        length = BattleEventOpShiftLeft(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_SHIFT_RIGHT:
                        length = BattleEventOpShiftRight(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_RANDOM:
                        length = BattleEventOpRandom(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_RANDOM_BELOW:
                        length = BattleEventOpRandomBelow(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_MUL:
                        length = BattleEventOpMul(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_DIV:
                        length = BattleEventOpDiv(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_SHOW_MESSAGE:
                        length = BattleEventOpShowMessage(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_SHOW_MESSAGE_AS:
                        length = BattleEventOpShowMessageAs(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_SET_TEXT_WINDOW:
                        length = BattleEventOpSetTextWindow(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_SET_SPEAKER:
                        length = BattleEventOpSetSpeaker(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_HIDE_PANELS:
                        length = BattleEventOpHidePanels(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_SHOW_PANELS:
                        length = BattleEventOpShowPanels(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_FADE_OUT:
                        length = BattleEventOpFadeOut(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_FADE_IN:
                        length = BattleEventOpFadeIn(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_FORCE_EXIT_CALL:
                        length = BattleEventOpForceExitCall(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_SKIP_EXIT_ANIMATION:
                        length = BattleEventOpSkipExitAnimation(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_STOP_SCRIPTS:
                        length = BattleEventOpStopScripts(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_RUN_TRACKED_ACTOR_COMMAND:
                        length = BattleEventOpRunTrackedActorCommand(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_SET_NEXT_ENCOUNTER:
                        length = BattleEventOpSetNextEncounter(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_REQUEST_DISC_CHANGE:
                        length = BattleEventOpRequestDiscChange(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_SET_NEXT_MAP:
                        length = BattleEventOpSetNextMap(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_REQUEST_MOVIE:
                        length = BattleEventOpRequestMovie(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_FADE:
                        length = BattleEventOpFade(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_SHAKE:
                        length = BattleEventOpShake(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_PLAY_SPRITE_ANIMATION:
                        length = BattleEventOpPlaySpriteAnimation(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_WAIT:
                        length = BattleEventOpWait(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_SET_RUN_ORDER:
                        length = BattleEventOpSetRunOrder(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_PLAY_MUSIC:
                        length = BattleEventOpPlayMusic(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_LOAD_MUSIC_MUTED:
                        length = BattleEventOpLoadMusicMuted(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_FADE_MUSIC_VOLUME:
                        length = BattleEventOpFadeMusicVolume(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_MUTE_MUSIC:
                        length = BattleEventOpMuteMusic(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_PLAY_SOUND_EFFECT:
                        length = BattleEventOpPlaySoundEffect(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_NOP:
                        length = BattleEventOpNop(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_STOP_MUSIC:
                        length = BattleEventOpStopMusic(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_NOP2:
                        length = BattleEventOpNop2(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_LOAD_SPRITE:
                        length = BattleEventOpLoadSprite(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_FREE_SPRITE:
                        length = BattleEventOpFreeSprite(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_END_BATTLE:
                        length = BattleEventOpEndBattle(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_SET_ACTOR_ANIMATION:
                        length = BattleEventOpSetActorAnimation(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_PUT_LEADER_IN_GEAR:
                        length = BattleEventOpPutLeaderInGear(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_PLAY_ACTOR_ANIMATION:
                        length = BattleEventOpPlayActorAnimation(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_REPLAY_ACTOR_ANIMATION:
                        length = BattleEventOpReplayActorAnimation(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_STOP_ACTOR:
                        length = BattleEventOpStopActor(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_CLEAR_ACTOR_SCRIPT_WAIT:
                        length = BattleEventOpClearActorScriptWait(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_RUN_ACTOR_TO_POINT:
                        length = BattleEventOpRunActorToPoint(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_MOVE_ACTOR_TO_POINT:
                        length = BattleEventOpMoveActorToPoint(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_FREE_SPRITE_AND_HOLD_CAMERA:
                        length = BattleEventOpFreeSpriteAndHoldCamera(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_SET_SOUND_VOLUME:
                        length = BattleEventOpSetSoundVolume(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_SETUP_GEAR_PANEL:
                        length = BattleEventOpSetupGearPanel(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_RELEASE_SPRITE_COLUMN:
                        length = BattleEventOpReleaseSpriteColumn(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_CLEAR_ACTOR_COUNTDOWNS:
                        length = BattleEventOpClearActorCountdowns(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_ATTACK_ANIMATION:
                        length = BattleEventOpAttackAnimation(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_RUN_ACTOR_STAGE_ANIMATION:
                        length = BattleEventOpRunActorStageAnimation(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_UNLOAD_ACTOR_ARCHIVE:
                        length = BattleEventOpUnloadActorArchive(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_PLAY_SOUND_EFFECT_FILES:
                        length = BattleEventOpPlaySoundEffectFiles(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_SET_DISC_CHANGE_FADE:
                        length = BattleEventOpSetDiscChangeFade(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_START_HYPER_MODE:
                        length = BattleEventOpStartHyperMode(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case BATTLE_EVENT_OP_SET_AFFINITY_FLAG1:
                        length = BattleEventOpSetAffinityFlag1(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    }
                    g_BattlePrimPool->slots[actor].scriptOffsets[g_BattlePrimPool->slots[actor].level] =
                        length + g_BattlePrimPool->slots[actor].scriptOffsets[g_BattlePrimPool->slots[actor].level];
                } while (--budget != 0);
            }
            if (g_BattlePrimPool->exitCountdown != 0) {
                if (--g_BattlePrimPool->exitCountdown == 1) {
                    running = 0;
                }
            }
        } while (running != 0);
    }
}
