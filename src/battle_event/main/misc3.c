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

s32 BattleEventOpPlayMusic(s32 actor, u8 *pCommand) {
    BattleEventReadArgs(pCommand, 1, 0, 1);
    BattleEventPlayMusic(g_BattlePrimPool->args[0], 0x7F);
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
    g_BattleGraphicsWork->digitPanels[0].status = 2;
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
                budget = 4;
                do {
                    offset = BattleEventSelectLevel(&g_BattlePrimPool->slots[actor]);
                    switch (g_BattlePrimPool->pCode[offset]) {
                    case 0x00:
                        length = BattleEventOpReturn(actor);
                        budget = 1;
                        break;
                    case 0x01:
                        length = BattleEventOpJump(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x02:
                        length = BattleEventOpJumpUnless(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x03:
                        length = BattleEventOpRequest(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x04:
                        length = BattleEventOpRequestWaitStart(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x05:
                        length = BattleEventOpRequestWaitEnd(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x06:
                        length = BattleEventOpSet(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x07:
                        length = BattleEventOpSetTrue(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x08:
                        length = BattleEventOpClear(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x09:
                        length = BattleEventOpAdd(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x0A:
                        length = BattleEventOpSub(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x0B:
                        length = BattleEventOpBitSet(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x0C:
                        length = BattleEventOpBitClear(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x0D:
                        length = BattleEventOpIncrement(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x0E:
                        length = BattleEventOpDecrement(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x0F:
                        length = BattleEventOpAnd(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x10:
                        length = BattleEventOpOr(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x11:
                        length = BattleEventOpXor(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x12:
                        length = BattleEventOpShiftLeft(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x13:
                        length = BattleEventOpShiftRight(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x14:
                        length = BattleEventOpRandom(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x15:
                        length = BattleEventOpRandomBelow(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x16:
                        length = BattleEventOpMul(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x17:
                        length = BattleEventOpDiv(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x18:
                        length = BattleEventOpShowMessage(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x19:
                        length = BattleEventOpShowMessageAs(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x1A:
                        length = BattleEventOpSetTextWindow(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x1B:
                        length = BattleEventOpSetSpeaker(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x1C:
                        length = BattleEventOpHidePanels(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x1D:
                        length = BattleEventOpShowPanels(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x1E:
                        length = BattleEventOpFadeOut(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x1F:
                        length = BattleEventOpFadeIn(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x20:
                        length = BattleEventOpForceExitCall(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x21:
                        length = BattleEventOpSkipExitAnimation(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x22:
                        length = BattleEventOpStopScripts(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x23:
                        length = BattleEventOpRunTrackedActorCommand(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x24:
                        length = BattleEventOpSetNextEncounter(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x25:
                        length = BattleEventOpRequestDiscChange(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x26:
                        length = BattleEventOpSetNextMap(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x27:
                        length = BattleEventOpRequestMovie(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x28:
                        length = BattleEventOpFade(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x29:
                        length = BattleEventOpShake(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x2A:
                        length = BattleEventOpPlaySpriteAnimation(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x2B:
                        length = BattleEventOpWait(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x2C:
                        length = BattleEventOpSetRunOrder(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x2D:
                        length = BattleEventOpPlayMusic(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x2E:
                        length = BattleEventOpLoadMusicMuted(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x2F:
                        length = BattleEventOpFadeMusicVolume(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x30:
                        length = BattleEventOpMuteMusic(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x31:
                        length = BattleEventOpPlaySoundEffect(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x32:
                        length = BattleEventOpNop(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x33:
                        length = BattleEventOpStopMusic(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x34:
                        length = BattleEventOpNop2(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x35:
                        length = BattleEventOpLoadSprite(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x36:
                        length = BattleEventOpFreeSprite(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x37:
                        length = BattleEventOpEndBattle(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x38:
                        length = BattleEventOpSetActorAnimation(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x39:
                        length = BattleEventOpPutLeaderInGear(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x3A:
                        length = BattleEventOpPlayActorAnimation(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x3B:
                        length = BattleEventOpReplayActorAnimation(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x3C:
                        length = BattleEventOpStopActor(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x3D:
                        length = BattleEventOpClearActorScriptWait(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x3E:
                        length = BattleEventOpRunActorToPoint(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x3F:
                        length = BattleEventOpMoveActorToPoint(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x40:
                        length = BattleEventOpFreeSpriteAndHoldCamera(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x41:
                        length = BattleEventOpSetSoundVolume(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x42:
                        length = BattleEventOpSetupGearPanel(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x43:
                        length = BattleEventOpReleaseSpriteColumn(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x44:
                        length = BattleEventOpClearActorCountdowns(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x45:
                        length = BattleEventOpAttackAnimation(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x46:
                        length = BattleEventOpRunActorStageAnimation(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x47:
                        length = BattleEventOpUnloadActorArchive(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x48:
                        length = BattleEventOpPlaySoundEffectFiles(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x49:
                        length = BattleEventOpSetDiscChangeFade(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x4A:
                        length = BattleEventOpStartHyperMode(actor, g_BattlePrimPool->pCode + offset);
                        break;
                    case 0x4B:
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
