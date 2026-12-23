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

s32 BattleEventOpPlayMusic(u8 thread, u8 *pInstruction) {
    func_801E57F8(pInstruction, 1, 0, 1);
    func_801E7CD0(g_BattlePrimPool->operands[0], 0x7F);
    return 3;
}

s32 BattleEventOpLoadMusicMuted(u8 thread, u8 *pInstruction) {
    func_801E57F8(pInstruction, 1, 0, 1);
    func_801E7CD0(g_BattlePrimPool->operands[0], 0);
    return 3;
}

s32 BattleEventOpFadeMusicVolume(u8 thread, u8 *pInstruction) {
    func_801E57F8(pInstruction, 2, 0, 1);
    g_BattlePrimPool->eventMusicVolume = g_BattlePrimPool->operands[0];
    func_801E7DE4(g_BattlePrimPool->operands[0], g_BattlePrimPool->operands[1]);
    return 5;
}

s32 BattleEventOpMuteMusic(u8 thread, u8 *pInstruction) {
    s32 volume;

    volume = 0;
    func_801E57F8(pInstruction, 1, 0, 1);
    if (g_BattlePrimPool->operands[0] == 0) {
        volume = g_BattlePrimPool->eventMusicVolume;
    }
    func_801E7DE4(volume, 0);
    return 3;
}

s32 BattleEventOpPlaySoundEffect(u8 thread, u8 *pInstruction) {
    SoundFile *pSoundBank;

    func_801E57F8(pInstruction, 4, 0, 1);
    if (g_BattlePrimPool->operands[3] == 0) {
        pSoundBank = g_BattlePrimPool->pEventSoundBank;
    } else {
        pSoundBank = g_BattleSoundBankMain;
    }
    SoundPlaySoundEffectOnFreePairWithLevels((pSoundBank->sedId << 16) | g_BattlePrimPool->operands[0], (s16)g_BattlePrimPool->operands[1], (s16)g_BattlePrimPool->operands[2]);
    return 9;
}

s32 BattleEventOpSetSoundVolume(u8 thread, u8 *pInstruction) {
    SoundFile *pSoundBank;

    func_801E57F8(pInstruction, 3, 0, 1);
    if (g_BattlePrimPool->operands[2] == 0) {
        pSoundBank = g_BattlePrimPool->pEventSoundBank;
    } else {
        pSoundBank = g_BattleSoundBankMain;
    }
    SoundSetElementVolumeById((pSoundBank->sedId << 16) | g_BattlePrimPool->operands[0], g_BattlePrimPool->operands[1]);
    return 7;
}

s32 BattleEventOpNop(u8 thread, u8 *pInstruction) {
    return 1;
}

s32 BattleEventOpStopMusic(u8 thread, u8 *pInstruction) {
    if (g_BattlePrimPool->eventMusicLoaded != 0) {
        SoundStopAudioManager(g_BattleAudioManager);
        BattleUpdateFrame();
        SoundDestroyAudioManager(g_BattleAudioManager);
        g_BattlePrimPool->eventMusicLoaded = 0;
    }
    return 1;
}

s32 BattleEventOpNop2(u8 thread, u8 *pInstruction) {
    return 1;
}

s32 BattleEventOpPutLeaderInGear(u8 thread, u8 *pInstruction) {
    g_BattleSlotGearIds[0] = 0;
    g_GameState.characters[0].gearId = 0;
    BattleClaimPartyGearArea(0);
    BattleReloadActorSlot(0);
    g_BattleCommandQueue->statRedrawFlags[0] = 1;
    g_BattleLeaderStateFlags |= 0x80;
    BattleLeaveSlotArea(0);
    g_BattleSlotInGear[0] = 2;
    g_BattleGraphicsWork->digitPanels[0].status = 2;
    g_BattleStateWork.slots[0].isGear = 1;
    return 1;
}

s32 BattleEventOpPlayActorAnimation(u8 thread, u8 *pInstruction) {
    u8 slot;

    func_801E57F8(pInstruction, 2, 0, 1);
    slot = func_801E5A98(g_BattlePrimPool->operands[0]);
    BattleEventPlayActorAnimation(slot, (s16)g_BattlePrimPool->operands[1]);
    return 5;
}

s32 BattleEventOpReplayActorAnimation(u8 thread, u8 *pInstruction) {
    u8 slot;

    func_801E57F8(pInstruction, 1, 0, 1);
    slot = func_801E5A98(g_BattlePrimPool->operands[0]);
    BattleEventReplayActorAnimation(slot);
    return 3;
}

s32 BattleEventOpStopActor(u8 thread, u8 *pInstruction) {
    u8 slot;

    func_801E57F8(pInstruction, 1, 0, 1);
    slot = func_801E5A98(g_BattlePrimPool->operands[0]);
    BattleEventStopActor(slot);
    return 3;
}

s32 BattleEventOpClearActorScriptWait(u8 thread, u8 *pInstruction) {
    u8 slot;

    func_801E57F8(pInstruction, 1, 0, 1);
    slot = func_801E5A98(g_BattlePrimPool->operands[0]);
    BattleEventClearActorScriptWait(slot);
    return 3;
}

s32 BattleEventOpRunActorToPoint(u8 thread, u8 *pInstruction) {
    s32 slot;
    s32 length;

    func_801E57F8(pInstruction, 4, 0, 1);
    length = 0;
    slot = func_801E5A98(g_BattlePrimPool->operands[0]);
    if (g_BattleEventMoveStarted[slot] == 0) {
        g_BattlePrimPool->actorBusy[slot] = 1;
        g_BattleEventMoveStarted[slot] = 1;
        BattleEventRunActorToPoint(slot, g_BattlePrimPool->operands[1], g_BattlePrimPool->operands[2], g_BattlePrimPool->operands[3]);
    } else if (g_BattlePrimPool->actorBusy[slot] == 0) {
        g_BattleEventMoveStarted[slot] = 0;
        length = 9;
    }
    return length;
}

s32 BattleEventOpMoveActorToPoint(u8 thread, u8 *pInstruction) {
    s32 slot;
    s32 length;

    func_801E57F8(pInstruction, 4, 0, 1);
    length = 0;
    slot = func_801E5A98(g_BattlePrimPool->operands[0]);
    if (g_BattleEventMoveStarted[slot] == 0) {
        g_BattlePrimPool->actorBusy[slot] = 1;
        g_BattleEventMoveStarted[slot] = 1;
        BattleEventMoveActorToPoint(slot, g_BattlePrimPool->operands[1], g_BattlePrimPool->operands[2], g_BattlePrimPool->operands[3]);
    } else if (g_BattlePrimPool->actorBusy[slot] == 0) {
        g_BattleEventMoveStarted[slot] = 0;
        length = 9;
    }
    return length;
}

s32 BattleEventOpAttackAnimation(u8 thread, u8 *pInstruction) {
    u8 slot;
    u8 targetSlot;
    s32 length;

    func_801E57F8(pInstruction, 4, 0, 1);
    length = 0;
    slot = func_801E5A98(g_BattlePrimPool->operands[0]);
    targetSlot = func_801E5A98(g_BattlePrimPool->operands[1]);
    g_BattleCommandQueue->count = 0;
    BattleClearQueuedCommandAmounts();
    g_BattleStateWork.commands[0].kinds[targetSlot] = g_BattlePrimPool->operands[3];
    if (g_BattleEventMoveStarted[slot] == 0) {
        g_BattlePrimPool->actorBusy[slot] = 1;
        g_BattleEventMoveStarted[slot] = 1;
        BattleEventAimActorAt(slot, targetSlot);
        while (ArchiveDataSync() != 0) {
            BattleUpdateFrame();
        }
        BattleEventPlayActorAnimation(slot, (s16)g_BattlePrimPool->operands[2]);
    } else if (g_BattlePrimPool->actorBusy[slot] == 0) {
        g_BattleEventMoveStarted[slot] = 0;
        length = 9;
    }
    return length;
}

s32 BattleEventOpRunActorStageAnimation(u8 thread, u8 *pInstruction) {
    u8 slot;
    u8 targetSlot;

    g_BattleCommandQueue->count = 0;
    BattleClearQueuedCommandAmounts();
    func_801E57F8(pInstruction, 3, 0, 1);
    slot = func_801E5A98(g_BattlePrimPool->operands[0]);
    targetSlot = func_801E5A98(g_BattlePrimPool->operands[1]);
    BattleEventLoadActorStageFile(slot, g_BattlePrimPool->operands[2]);
    BattleEventRunActorStageAnimation(slot, targetSlot);
    return 7;
}

s32 BattleEventOpUnloadActorArchive(u8 thread, u8 *pInstruction) {
    BattleUnloadActorArchive();
    return 1;
}

s32 BattleEventOpSetupGearPanel(u8 thread, u8 *pInstruction) {
    BattleSetupGearCommandPanel(0);
    return 1;
}

s32 BattleEventOpReleaseSpriteColumn(u8 thread, u8 *pInstruction) {
    BattleReleaseSpriteColumnWork(0);
    return 1;
}

s32 BattleEventOpClearActorCountdowns(u8 thread, u8 *pInstruction) {
    s32 i;

    for (i = 0; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
        if (g_BattleActors[i] != NULL) {
            g_BattleActors[i]->isCountdownPending = 0;
        }
    }
    return 1;
}

s32 BattleEventOpPlaySoundEffectFiles(u8 thread, u8 *pInstruction) {
    func_801E57F8(pInstruction, 2, 0, 1);
    BattleLoadSoundEffectFilesAndPlay(g_BattlePrimPool->operands[0], g_BattlePrimPool->operands[1]);
    return 5;
}

void BattleEventRunScripts(s32 arg) {
    u8 running;
    u8 thread;
    u8 budget;
    u32 i;
    u16 pc;
    s32 length;

    BattleLoadSoundWdsFile();
    BattleSetHighlightedSlots(0);
    if (g_BattlePrimPool->unk800 == 0) {
        running = 1;
        do {
            for (i = 0; i < g_BattleEventData->threadCount; i++) {
                thread = g_BattlePrimPool->threadOrder[i];
                BattleUpdateFrame();
                budget = 4;
                do {
                    pc = func_801E5768(&g_BattlePrimPool->slots[thread]);
                    switch (g_BattlePrimPool->pEventCode[pc]) {
                    case 0x00:
                        length = func_801E5C1C(thread);
                        budget = 1;
                        break;
                    case 0x01:
                        length = func_801E5CE4(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x02:
                        length = func_801E5D24(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x03:
                        length = func_801E5DCC(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x04:
                        length = func_801E5EF8(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x05:
                        length = func_801E5F8C(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x06:
                        length = func_801E6084(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x07:
                        length = func_801E60E8(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x08:
                        length = func_801E6118(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x09:
                        length = func_801E6144(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x0A:
                        length = func_801E61B4(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x0B:
                        length = func_801E6224(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x0C:
                        length = func_801E6294(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x0D:
                        length = func_801E6304(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x0E:
                        length = func_801E633C(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x0F:
                        length = func_801E6374(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x10:
                        length = func_801E63E4(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x11:
                        length = func_801E6454(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x12:
                        length = func_801E64C4(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x13:
                        length = func_801E6534(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x14:
                        length = func_801E65A4(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x15:
                        length = func_801E65FC(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x16:
                        length = func_801E6660(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x17:
                        length = func_801E66D8(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x18:
                        length = func_801E71D4(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x19:
                        length = func_801E7230(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x1A:
                        length = func_801E7278(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x1B:
                        length = func_801E7314(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x1C:
                        length = func_801E7358(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x1D:
                        length = func_801E736C(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x1E:
                        length = func_801E7380(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x1F:
                        length = func_801E73D4(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x20:
                        length = func_801E746C(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x21:
                        length = func_801E748C(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x22:
                        length = func_801E74A0(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x23:
                        length = func_801E74E0(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x24:
                        length = func_801E7700(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x25:
                        length = func_801E775C(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x26:
                        length = func_801E7770(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x27:
                        length = func_801E77E4(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x28:
                        length = func_801E786C(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x29:
                        length = func_801E78A8(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x2A:
                        length = func_801E79E0(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x2B:
                        length = func_801E7B58(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x2C:
                        length = func_801E7C0C(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x2D:
                        length = BattleEventOpPlayMusic(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x2E:
                        length = BattleEventOpLoadMusicMuted(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x2F:
                        length = BattleEventOpFadeMusicVolume(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x30:
                        length = BattleEventOpMuteMusic(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x31:
                        length = BattleEventOpPlaySoundEffect(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x32:
                        length = BattleEventOpNop(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x33:
                        length = BattleEventOpStopMusic(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x34:
                        length = BattleEventOpNop2(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x35:
                        length = func_801E7914(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x36:
                        length = func_801E7B08(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x37:
                        length = func_801E74B8(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x38:
                        length = func_801E75F0(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x39:
                        length = BattleEventOpPutLeaderInGear(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x3A:
                        length = BattleEventOpPlayActorAnimation(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x3B:
                        length = BattleEventOpReplayActorAnimation(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x3C:
                        length = BattleEventOpStopActor(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x3D:
                        length = BattleEventOpClearActorScriptWait(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x3E:
                        length = BattleEventOpRunActorToPoint(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x3F:
                        length = BattleEventOpMoveActorToPoint(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x40:
                        length = func_801E7B2C(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x41:
                        length = BattleEventOpSetSoundVolume(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x42:
                        length = BattleEventOpSetupGearPanel(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x43:
                        length = BattleEventOpReleaseSpriteColumn(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x44:
                        length = BattleEventOpClearActorCountdowns(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x45:
                        length = BattleEventOpAttackAnimation(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x46:
                        length = BattleEventOpRunActorStageAnimation(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x47:
                        length = BattleEventOpUnloadActorArchive(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x48:
                        length = BattleEventOpPlaySoundEffectFiles(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x49:
                        length = func_801E7424(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x4A:
                        length = func_801E7660(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    case 0x4B:
                        length = func_801E7684(thread, g_BattlePrimPool->pEventCode + pc);
                        break;
                    }
                    g_BattlePrimPool->slots[thread].pc[g_BattlePrimPool->slots[thread].level] =
                        length + g_BattlePrimPool->slots[thread].pc[g_BattlePrimPool->slots[thread].level];
                } while (--budget != 0);
            }
            if (g_BattlePrimPool->eventExitCountdown != 0) {
                if (--g_BattlePrimPool->eventExitCountdown == 1) {
                    running = 0;
                }
            }
        } while (running != 0);
    }
}

// PARKED: Belongs to the next object: plain body is exact under misc4's preset (gcc 2.7.2-cdk,
// XenoBattleTail) and one instruction off under this unit's 2.6.3 (the lui of g_BattlePrimPool is
// scheduled after the two lw of the sprite's slot words instead of before sw ra). It has no li, so
// the misc3/misc4 cut in config/battle_event.yaml can move from 0x4430 to 0x43E8; then move it to
// misc4.c and unpark.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle_event/nonmatchings/main/misc3", BattleEventActorAnimDone);
#else
void BattleEventActorAnimDone(SpriteData *pSprite) {
    g_BattlePrimPool->actorBusy[SPRITE_SLOT(pSprite)] = 0;
    SpriteSetCallback(pSprite, 0);
}
#endif
