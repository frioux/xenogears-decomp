#include "common.h"
#include "psyq/libgte.h"
#include "psyq/libgpu.h"
#include "main/game.h"
#include "battle/actor.h"
#include "battle/menu.h"
#include "battle/scene.h"
#include "battle/state.h"
#include "battle/tasks.h"
#include "battle/model.h"
#include "system/memory.h"
#include "battle_event/vm.h"

// The main exe's movie request bytes, from g_MovieRequestSection on.
typedef struct {
    /* 0x0 */ u8 section;         // g_MovieRequestSection
    /* 0x1 */ u8 file;            // g_MovieRequestFile
    /* 0x2 */ u8 returnGameState; // g_MovieReturnGameState
    /* 0x3 */ u8 streamMode;      // g_MovieRequestStreamMode
} BattleEventMovieRequest; // Size: 0x4

extern u8 g_BattleDiscChangePending;
extern u8 g_BattleTurnLoopDisabled;
extern u8 g_BattleExitPlaysMovie;
extern u16 g_MovieRequestTotalFrames;

extern void SystemStringInit(SystemString* pString, s32 vramX, s32 vramY, s32 x, s32 y, s32 maxWidth, s32 maxRows);
extern void BattleEventDrawTextCursor(s32 x, s32 y);
extern void BattleStartSlotHyperMode(u8 slot);
extern void BattleQueueTrackedActorCommand(u16 actorSlot, u16 actorMask, s32 animId);
extern void BattleSetArchive20Entry2(void);
extern void GamePartySignalReinitialize(void);
extern void* memmove(u8*, u8*, s32);
extern void* func_801E9978(void* pData, SVECTOR* pPosition);
extern void func_801E9958(void* pSprite, u16 animation);
extern void func_801E9AD4(void* pSprite);
extern void func_801E9B2C(void);

void BattleEventDrawPortrait(u8 portrait, s32 flags, s32 x, s32 y, s32 width) {
    TIM_IMAGE tim;
    s32 mirrored;
    s32 file;
    u8* pFile;

    mirrored = flags & BATTLE_EVENT_TEXT_MIRRORED;
    file = g_BattleEventPortraitFiles[portrait * 2 + mirrored] + BATTLE_EVENT_PORTRAIT_FIRST_FILE;
    ArchiveSetIndex(4, 0);
    pFile = BattleAllocHeapBlock(ArchiveDecodeAlignedSize(file), 1);
    ArchiveReadFileToBuffer(file, pFile, 0, 0x80);
    BattleWaitForArchiveSync();
    OpenTIM((u_long*)pFile);
    ReadTIM(&tim);
    tim.crect->x = 0;
    tim.crect->y = 0x1D0;
    tim.prect->x = 0x3C0;
    tim.prect->y = 0x100;
    LoadImage(tim.crect, tim.caddr);
    LoadImage(tim.prect, tim.paddr);
    DrawSync(0);
    HeapFree(pFile);
    if (mirrored) {
        setXY4(&g_BattlePrimPool->prims[g_BattleStateWork.bufferIndex], x + width - 4, y + 4, x + width - (BATTLE_EVENT_PORTRAIT_SIZE + 4), y + 4,
               x + width - 4, y + (BATTLE_EVENT_PORTRAIT_SIZE + 4), x + width - (BATTLE_EVENT_PORTRAIT_SIZE + 4),
               y + (BATTLE_EVENT_PORTRAIT_SIZE + 4));
        setUV4(&g_BattlePrimPool->prims[g_BattleStateWork.bufferIndex], 0, 0, BATTLE_EVENT_PORTRAIT_SIZE - 1, 0, 0, BATTLE_EVENT_PORTRAIT_SIZE,
               BATTLE_EVENT_PORTRAIT_SIZE - 1, BATTLE_EVENT_PORTRAIT_SIZE);
    } else {
        setXY4(&g_BattlePrimPool->prims[g_BattleStateWork.bufferIndex], x + 4, y + 4, x + (BATTLE_EVENT_PORTRAIT_SIZE + 4), y + 4, x + 4,
               y + (BATTLE_EVENT_PORTRAIT_SIZE + 4), x + (BATTLE_EVENT_PORTRAIT_SIZE + 4),
               y + (BATTLE_EVENT_PORTRAIT_SIZE + 4));
        setUV4(&g_BattlePrimPool->prims[g_BattleStateWork.bufferIndex], 0, 0, BATTLE_EVENT_PORTRAIT_SIZE, 0, 0, BATTLE_EVENT_PORTRAIT_SIZE,
               BATTLE_EVENT_PORTRAIT_SIZE, BATTLE_EVENT_PORTRAIT_SIZE);
    }
    g_BattlePrimPool->primIndex = g_BattleStateWork.bufferIndex;
}

u8 BattleEventShowMessage(u16 stringId, u8 speaker, u16 flags) {
    u16 x;
    u16 y;
    u16 width;
    u16 height;
    u8 hasPortrait;
    u8 closed;
    s32 i;

    hasPortrait = 0;
    closed = 0;
    x = g_BattlePrimPool->textWindow[BATTLE_EVENT_TEXT_X];
    y = g_BattlePrimPool->textWindow[BATTLE_EVENT_TEXT_Y];
    width = g_BattlePrimPool->textWindow[BATTLE_EVENT_TEXT_COLUMNS] * 12 + 0x18;
    if (flags == 0) {
        flags = g_BattlePrimPool->textWindow[BATTLE_EVENT_TEXT_FLAGS];
    }
    if (!g_BattlePrimPool->textOpen) {
        g_BattleEventTextCursorFrame = 4;
        if (g_BattlePrimPool->textWindow[BATTLE_EVENT_TEXT_Y] == BATTLE_EVENT_TEXT_POSITION_DEFAULT) {
            y = 0x10;
            if (flags & BATTLE_EVENT_TEXT_BOTTOM) {
                y = 0x8C;
            }
        }
        if (g_BattlePrimPool->textWindow[BATTLE_EVENT_TEXT_ROWS] >= 5) {
            height = 4;
        } else {
            height = g_BattlePrimPool->textWindow[BATTLE_EVENT_TEXT_ROWS];
        }
        height = height * 13 + 0x14;
        if (g_BattlePrimPool->textWindow[BATTLE_EVENT_TEXT_X] == BATTLE_EVENT_TEXT_POSITION_DEFAULT) {
            x = 0xA0 - (width >> 1);
        }
        if (!(flags & BATTLE_EVENT_TEXT_NO_WINDOW)) {
            if (!(flags & BATTLE_EVENT_TEXT_NO_PORTRAIT) && speaker != 0xFF) {
                width += BATTLE_EVENT_PORTRAIT_SIZE;
                hasPortrait = 1;
            }
            if (g_BattlePrimPool->textWindow[BATTLE_EVENT_TEXT_X] == BATTLE_EVENT_TEXT_POSITION_DEFAULT) {
                x = 0xA0 - (width >> 1);
            }
            if (!hasPortrait) {
                BattleInitSlotGraphics(0, x, y, width, height, !(flags & BATTLE_EVENT_TEXT_NO_EXPAND), 1);
                if (!g_BattleDisplayState->rectExpandDone[0]) {
                    do {
                        BattleUpdateFrame();
                    } while (!g_BattleDisplayState->rectExpandDone[0]);
                }
            } else {
                BattleEventDrawPortrait(speaker, flags, x, y, width);
                BattleInitSlotGraphics(0, x, y, width, height, !(flags & BATTLE_EVENT_TEXT_NO_EXPAND), 1);
                while (!g_BattleDisplayState->rectExpandDone[0]) {
                    BattleUpdateFrame();
                }
                g_BattleDisplayState->packagePending = 1;
                if (!(flags & BATTLE_EVENT_TEXT_MIRRORED)) {
                    x += BATTLE_EVENT_PORTRAIT_SIZE;
                }
            }
        }
        g_BattleEventTextPixelY = y + 8;
        g_BattleEventTextPixelX = x + 0xC;
        SystemStringInit(g_BattleRenderString, 0x380, 0x100, x + 0xC, y + 8, g_BattlePrimPool->textWindow[BATTLE_EVENT_TEXT_COLUMNS] * 3,
                         g_BattlePrimPool->textWindow[BATTLE_EVENT_TEXT_ROWS]);
        *(u8*)&g_BattleRenderString->backdropTile[1].tag = 4;
        g_BattleRenderString->flags |= SYSTEM_STRING_FLAG_NO_BACKDROP;
        SystemStringResetIfIdle(g_BattleRenderString);
        SystemStringPushBuffer(g_BattleRenderString, GetStringEntry(g_BattleEventStrings, stringId));
        g_BattleDisplayState->stringPending = 1;
        g_BattlePrimPool->textOpen = 1;
        BattleUpdateFrame();
    }
    if (g_BattleRenderString->flags & SYSTEM_STRING_FLAG_STOPPED) {
        if (!(flags & BATTLE_EVENT_TEXT_NO_WINDOW)) {
            BattleEventDrawTextCursor(g_BattleRenderString->lineWidth * 4 + g_BattleEventTextPixelX + 2,
                                      g_BattleRenderString->curRow * 14 + g_BattleEventTextPixelY + 5);
        }
        g_BattleDisplayState->battleMenuOpen = 1;
        if (g_BattleMenuEvent == BATTLE_MENU_EVENT_CIRCLE) {
            SystemStringClearStateFlags(g_BattleRenderString);
            g_BattleDisplayState->battleMenuOpen = 0;
            g_BattleDisplayState->cursorPending = 0;
        }
    }
    if (!(g_BattleRenderString->flags & SYSTEM_STRING_FLAG_ACTIVE)) {
        g_BattleDisplayState->stringPending = 0;
        SystemStringFree(g_BattleRenderString);
        BattleUpdateFrame();
        g_BattleDisplayState->packagePending = 0;
        if (!(flags & BATTLE_EVENT_TEXT_NO_WINDOW)) {
            BattleFreeSlotBuffers(0);
        }
        closed = 1;
        g_BattlePrimPool->textOpen = 0;
        for (i = 0; i < BATTLE_EVENT_TEXT_FIELD_COUNT; i++) {
            g_BattlePrimPool->textWindow[i] = g_BattleEventTextDefaults[i];
        }
    }
    return closed;
}

s32 BattleEventOpShowMessage(s32 actor, u8* pCommand) {
    return BattleEventShowMessage(BATTLE_EVENT_WORD(&pCommand[1]), g_BattlePrimPool->slots[actor].speaker, pCommand[3]) ? 4 : 0;
}

s32 BattleEventOpShowMessageAs(s32 actor, u8* pCommand) {
    return BattleEventShowMessage(BATTLE_EVENT_WORD(&pCommand[2]), pCommand[1], pCommand[4]) ? 5 : 0;
}

s32 BattleEventOpSetTextWindow(s32 actor, u8* pCommand) {
    s32 i;

    BattleEventReadArgs(pCommand, 5, 0, 1);
    for (i = 0; i < BATTLE_EVENT_TEXT_FLAGS; i++) {
        if (g_BattlePrimPool->args[i] != 0) {
            g_BattlePrimPool->textWindow[i] = g_BattlePrimPool->args[i];
        } else {
            g_BattlePrimPool->textWindow[i] = g_BattleEventTextDefaults[i];
        }
    }
    g_BattlePrimPool->textWindow[BATTLE_EVENT_TEXT_FLAGS] = g_BattlePrimPool->args[BATTLE_EVENT_TEXT_FLAGS];
    return 0xB;
}

s32 BattleEventOpSetSpeaker(s32 actor, u8* pCommand) {
    u8 speaker = pCommand[1];

    if (speaker >= BATTLE_EVENT_ACTOR_PARTY_SLOT) {
        speaker = g_BattleWorkBlock.characterIds[speaker - BATTLE_EVENT_ACTOR_PARTY_SLOT];
    }
    g_BattlePrimPool->slots[actor].speaker = speaker;
    return 2;
}

s32 BattleEventOpHidePanels(s32 actor, u8* pCommand) {
    g_BattleDisplayMode = 2;
    return 1;
}

s32 BattleEventOpShowPanels(s32 actor, u8* pCommand) {
    g_BattleDisplayMode = 1;
    return 1;
}

s32 BattleEventOpFadeOut(s32 actor, u8* pCommand) {
    BattleEventReadArgs(pCommand, 1, 0, 1);
    BattleStartScreenFade(g_BattlePrimPool->args[0], 2, 0xFF, 0xFF, 0xFF);
    return 3;
}

s32 BattleEventOpFadeIn(s32 actor, u8* pCommand) {
    BattleEventReadArgs(pCommand, 1, 0, 1);
    BattleStartScreenFade(g_BattlePrimPool->args[0], 2, 0, 0, 0);
    return 3;
}

s32 BattleEventOpSetDiscChangeFade(s32 actor, u8* pCommand) {
    BattleEventReadArgs(pCommand, 1, 0, 1);
    g_FieldDiscChangeFade = g_BattlePrimPool->args[0];
    return 3;
}

s32 BattleEventOpForceExitCall(s32 actor, u8* pCommand) {
    g_BattleForceOverlayExitCall = 1;
    g_BattlePrimPool->unk800 = 1;
    return 1;
}

s32 BattleEventOpSkipExitAnimation(s32 actor, u8* pCommand) {
    g_BattleSkipExitAnimation = 1;
    return 1;
}

s32 func_801E74A0(s32 actor, u8* pCommand) {
    g_BattlePrimPool->unk801 = 2;
    return 1;
}

s32 BattleEventOpEndBattle(s32 actor, u8* pCommand) {
    g_BattleTurnLoopDisabled = 1;
    g_BattlePrimPool->unk800 = 1;
    g_BattleExitState = 1;
    return 1;
}

s32 BattleEventOpPlayActorAnimation(s32 actor, u8* pCommand) {
    s32 result;

    BattleEventReadArgs(pCommand, 3, 0, 1);
    result = 0;
    switch (g_BattlePrimPool->slots[g_BattlePrimPool->args[0] - BATTLE_EVENT_ACTOR_PARTY_SLOT].unk34) {
    case 0:
        g_BattlePrimPool->slots[g_BattlePrimPool->args[0] - BATTLE_EVENT_ACTOR_PARTY_SLOT].unk34 = 2;
        BattleQueueTrackedActorCommand(g_BattlePrimPool->args[0] - BATTLE_EVENT_ACTOR_PARTY_SLOT,
                                       BattleSlotBitMask(g_BattlePrimPool->args[1] + BATTLE_EVENT_PARTY_ACTOR_BASE), g_BattlePrimPool->args[2]);
        break;
    case 1:
        BattleFreeActorArchiveAndSoundSeds();
        BattleLoadSoundWdsFile();
        g_BattlePrimPool->slots[g_BattlePrimPool->args[0] - BATTLE_EVENT_ACTOR_PARTY_SLOT].unk34 = 0;
        result = 7;
        break;
    }
    return result;
}

s32 BattleEventOpSetActorAnimation(s32 actor, u8* pCommand) {
    BattleEventReadArgs(pCommand, 3, 0, 1);
    BattleSetActorAnimation(g_BattlePrimPool->args[0] - BATTLE_EVENT_ACTOR_PARTY_SLOT,
                            BattleSlotBitMask(g_BattlePrimPool->args[1] + BATTLE_EVENT_PARTY_ACTOR_BASE), g_BattlePrimPool->args[2]);
    return 7;
}

s32 BattleEventOpStartHyperMode(s32 actor, u8* pCommand) {
    BattleStartSlotHyperMode(0);
    return 1;
}

s32 BattleEventOpSetAffinityFlag1(s32 actor, u8* pCommand) {
    BattleEventReadArgs(pCommand, 1, 0, 1);
    g_BattleWorkBlock.slots[BattleEventActorSlot(g_BattlePrimPool->args[0])].affinityFlags |= 1;
    return 3;
}

s32 BattleEventOpSetNextEncounter(s32 actor, u8* pCommand) {
    BattleEventReadArgs(pCommand, 2, 0, 1);
    g_GameResumeScene = g_BattlePrimPool->args[0] + 1;
    g_SoundEffectBankIndex = g_BattlePrimPool->args[1];
    return 5;
}

s32 BattleEventOpRequestDiscChange(s32 actor, u8* pCommand) {
    g_BattleDiscChangePending = 1;
    return 1;
}

s32 BattleEventOpSetNextMap(s32 actor, u8* pCommand) {
    BattleEventReadArgs(pCommand, 4, 0, 1);
    g_GameState.mapNum = g_BattlePrimPool->args[0];
    g_GameState.entryAngle = g_BattlePrimPool->args[1];
    g_GameState.worldMapAreaIndex = g_BattlePrimPool->args[2];
    g_GameState.nextMapFlags = g_BattlePrimPool->args[3];
    GamePartySignalReinitialize();
    return 9;
}

s32 BattleEventOpRequestMovie(s32 actor, u8* pCommand) {
    BattleEventReadArgs(pCommand, 4, 0, 1);
    ((BattleEventMovieRequest*)g_MovieRequestSection)->section = g_BattlePrimPool->args[0] | 0x80;
    ((BattleEventMovieRequest*)g_MovieRequestSection)->file = g_BattlePrimPool->args[1];
    ((BattleEventMovieRequest*)g_MovieRequestSection)->returnGameState = 1;
    ((BattleEventMovieRequest*)g_MovieRequestSection)->streamMode = g_BattlePrimPool->args[2];
    g_BattleExitPlaysMovie = 1;
    g_MovieRequestTotalFrames = g_BattlePrimPool->args[3];
    return 9;
}

s32 BattleEventOpFade(s32 actor, u8* pCommand) {
    BattleStartScreenFade(pCommand[5], pCommand[1], pCommand[2], pCommand[3], pCommand[4]);
    return 6;
}

s32 BattleEventOpShake(s32 actor, u8* pCommand) {
    SVECTOR target;

    BattleEventReadArgs(pCommand, 4, 0, 1);
    target.vx = g_BattlePrimPool->args[0];
    target.vy = g_BattlePrimPool->args[1];
    target.vz = g_BattlePrimPool->args[2];
    BattleEaseShakeTo(&target, g_BattlePrimPool->args[3]);
    return 9;
}

s32 BattleEventOpLoadSprite(s32 actor, u8* pCommand) {
    SVECTOR position;
    u8 target;

    BattleEventReadArgs(pCommand, 2, 0, 1);
    target = g_BattlePrimPool->args[0] + BATTLE_EVENT_PARTY_ACTOR_BASE;
    if (!g_BattlePrimPool->slots[target].spriteLoaded) {
        g_BattlePrimPool->slots[target].pSpriteData = LZSSHeapDecompress((void*)g_BattleEventSpriteArchive->offsets[g_BattlePrimPool->args[1]], 0);
        g_BattlePrimPool->slots[target].pSprite = func_801E9978(g_BattlePrimPool->slots[target].pSpriteData, &position);
        g_BattlePrimPool->slots[target].spriteLoaded = 1;
    }
    return 5;
}

s32 BattleEventOpPlaySpriteAnimation(s32 actor, u8* pCommand) {
    u8 target;

    BattleEventReadArgs(pCommand, 2, 0, 1);
    target = g_BattlePrimPool->args[0] + BATTLE_EVENT_PARTY_ACTOR_BASE;
    if (g_BattlePrimPool->slots[target].spriteLoaded) {
        func_801E9958(g_BattlePrimPool->slots[target].pSprite, g_BattlePrimPool->args[1]);
    }
    return 5;
}

void BattleEventFreeSprite(s32 actor, u8* pCommand) {
    u8 target;

    BattleEventReadArgs(pCommand, 1, 0, 1);
    target = g_BattlePrimPool->args[0] + BATTLE_EVENT_PARTY_ACTOR_BASE;
    if (g_BattlePrimPool->slots[target].spriteLoaded) {
        func_801E9AD4(g_BattlePrimPool->slots[target].pSprite);
        HeapFree(g_BattlePrimPool->slots[target].pSpriteData);
        g_BattlePrimPool->slots[target].spriteLoaded = 0;
    }
}

s32 BattleEventOpFreeSprite(s32 actor, u8* pCommand) {
    BattleEventFreeSprite(actor, pCommand);
    return 3;
}

s32 BattleEventOpFreeSpriteAndHoldCamera(s32 actor, u8* pCommand) {
    BattleEventFreeSprite(actor, pCommand);
    func_801E9B2C();
    return 3;
}

s32 BattleEventOpWait(s32 actor, u8* pCommand) {
    s32 result = 0;

    if (!g_BattlePrimPool->slots[actor].timerActive) {
        BattleEventReadArgs(pCommand, 1, 0, 1);
        g_BattlePrimPool->slots[actor].timer = g_BattlePrimPool->args[0] * 2;
        g_BattlePrimPool->slots[actor].timerActive = 1;
    }
    if (g_BattlePrimPool->slots[actor].timer == 0) {
        g_BattlePrimPool->slots[actor].timerActive = 0;
        result = 3;
    }
    return result;
}

s32 BattleEventOpSetRunOrder(s32 actor, u8* pCommand) {
    u8 order[BATTLE_PRIM_POOL_SLOT_COUNT];
    s32 i;
    s32 count;

    g_BattlePrimPool->slots[actor].orderMode = pCommand[1];
    if (pCommand[1] == 0xFE) {
        for (i = 0; i < BATTLE_PRIM_POOL_SLOT_COUNT; i++) {
            order[i] = g_BattlePrimPool->runOrder[i];
        }
        count = 1;
        g_BattlePrimPool->runOrder[0] = actor;
        for (i = 0; i < BATTLE_PRIM_POOL_SLOT_COUNT; i++) {
            if (order[i] != actor) {
                g_BattlePrimPool->runOrder[count++] = order[i];
            }
        }
    }
    return 3;
}

void BattleEventPlayMusic(s16 musicId, u8 volume) {
    s32 file;
    s32 size;

    SoundFreeLoadedWdsAndAudioManager();
    if (g_BattlePrimPool->musicLoaded) {
        SoundDestroyAudioManager((AudioManager*)g_BattleAudioManager);
        BattleUpdateFrame();
    }
    BattleSetArchive20Entry2();
    file = musicId + 4;
    size = ArchiveDecodeAlignedSize(file);
    g_BattlePrimPool->pMusicFile = g_SoundBankLoadBuffer;
    ArchiveReadFileToBuffer(file, g_SoundBankLoadBuffer, 0, 0x80);
    BattleWaitForArchiveSync();
    memmove(g_SoundBankLoadBuffer, g_BattlePrimPool->pMusicFile, size);
    g_BattlePrimPool->musicLoaded = 1;
    g_BattlePrimPool->musicId = musicId;
    g_BattlePrimPool->musicVolume = volume;
    g_BattleAudioManager = (s32*)SoundCreateAndPlayAudioManager(g_SoundBankLoadBuffer, volume, 0);
}

void BattleEventFadeMusic(s32 volume, s32 frames) {
    SoundSetAudioManagerVolumeWithFade((AudioManager*)g_BattleAudioManager, volume, frames);
}
