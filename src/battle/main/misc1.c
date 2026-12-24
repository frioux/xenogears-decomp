#include "common.h"
#include "system/archive.h"
#include "psyq/libgpu.h"
#include "battle/actor.h"
#include "battle/command_queue.h"
#include "battle/battle_work.h"
#include "battle/results.h"
#include "battle/state.h"
#include "battle/combat.h"
#include "battle/menu.h"
#include "battle/scene.h"
#include "battle/script.h"
#include "system/string.h"
#include "system/kernel.h"
#include "system/memory.h"
#include "system/memory_map.h"

// Digit sprite ids are indices into the glyph set that starts at this id.
#define BATTLE_DIGIT_SPRITE_BASE 0x67

// Frames BattleRenderActionMessage keeps drawing after it puts the skip text up.
#define BATTLE_SKIP_WAIT_FRAMES 3

// The text slot the action's message is rendered into and shown from, and the frames it stays up.
#define BATTLE_MESSAGE_TEXT_SLOT 7
#define BATTLE_MESSAGE_FRAMES 59

// The digit renderers' shade modes, by how little hp is left.
#define BATTLE_HP_SHADE_NORMAL 0
#define BATTLE_HP_SHADE_LOW 1      // a quarter of the maximum or less
#define BATTLE_HP_SHADE_CRITICAL 2 // an eighth or less

extern u8 g_BattleOverlayEnabled;
// The same byte again as an array: its decay is a real address value, so cc1 keeps
// one `la` for the mode test and the write-back instead of a symbol access each.
extern u8 g_BattleExitState_bytes[] __asm__("g_BattleExitState");
extern s32 g_BattleOverlayHeapBlock1;
extern s32 g_BattleOverlayHeapBlock2;

extern void BattleEventInit(void);
extern s32 BattleEventShutdown(void);
extern void BattleEventRunScripts(s32);
extern void BattleDebugDrawPage(void);
extern u8 *g_BattleActionMessageBank;
extern void BattleRunSlotTurn(u8);
extern s32 BattleComputeTurnCountdown(); // called without a prototype, so as returning int
extern void BattleScriptRunActorTurn(u8 actorSlot, s32 effectFlag);
extern void BattleResetActorCountdown(void);
extern void BattleRenderActionMessage(void);
extern void BattleRestartRevivedSlotCountdowns(void);
extern u8 g_BattleLastMenuActorSlot;
extern u8 g_BattleStatDigitSpriteIds[];
extern u8 g_BattleSlotDigitSpriteIds[];
// The scene resource block pointer's word is followed by the scene's three
// optional digit sprite ids (0xFF when unused).
extern u8 g_BattleSceneResources[];
extern u16 g_BattleSlotDigitXOffsets[];
extern u16 g_BattleStatDigitXOffsets[];
extern s32 BattleDrawSpritePackage(s32 id, POLY_FT4 *pPrims, s16 x, s16 y);
extern void BattleTintDigitPrims(POLY_FT4 *, s32, s32, s32);
extern u8 g_BattleCountdownsEnabled;
extern u16 g_BattleSlotHpDigitRemainder; // hp display value, split into digits by BattleBuildSlotHpDigits
extern u16 g_BattleSlotHpCopy; // the same hp, kept for the gauge
extern u16 g_BattleSlotMaxHpDigitRemainder; // max hp display value, split into digits by BattleBuildSlotHpDigits
extern u16 g_BattleSlotMaxHpCopy; // the same max hp
extern s32 g_BattleSlotGearHpDigitRemainder; // scaled hp display value, split into digits by BattleBuildSlotHpDigits
extern s32 g_BattleSlotGearHpCopy; // the same scaled hp
extern s32 g_BattleSlotGearMaxHpCopy; // scaled max hp, only stored

extern u8 g_BattleResumeAudioFadePending;
extern u8 g_BattleDiscChangePending;
extern s32 g_BattleStageDisplayId;
extern s32 g_BattleNextModeHeapBlock1;
extern s32 g_BattleNextModeHeapBlock2;
extern u8 g_BattleTurnLoopDisabled;

extern void *bzero(u8 *, s32);
extern void *memmove(u8 *, u8 *, s32);
extern void BattleSelectMain(void);
extern void BattleEndMain(void);
extern void BattleRunNextReadyTurn(void);
extern void BattleUpdateLivingSlotMask(void);

void BattleLoadOverlay(void) {
    s32 first;
    s32 second;

    if (g_BattleOverlayEnabled != 0) {
        BattleSetArchive20Entry0();
        first = BattleAllocHeapBlock(4, 1);
        g_BattleOverlayHeapBlock1 = first;
        second = BattleAllocHeapBlock(first - BATTLE_EVENT_LOAD_ADDR, 1);
        g_BattleOverlayHeapBlock2 = second;
        ArchiveReadFileToBuffer(1, (void *)BATTLE_EVENT_LOAD_ADDR, 0, CdlModeSpeed);
        BattleWaitForArchiveSync();
        BattleEventInit();
    }
}

void BattleSetOverlayArg(u8 overlayArg) {
    if (g_BattleOverlayEnabled != 0) {
        BattleEventRunScripts(overlayArg);
    }
}

void BattleFadeOutAudioIfOverlayIdle(void) {
    u8 result;

    result = 0;
    if (g_BattleOverlayEnabled != 0) {
        result = BattleEventShutdown();
    }
    if (result == 0 && g_BattleExitState == BATTLE_EXIT_LOST) {
        SoundSetAudioManagerVolumeWithFade(g_BattleAudioManager, 0, 240);
    }
}

void BattleRunScene(void) {
    s32 skinBlock1;
    s32 skinBlock2;
    s32 block1;
    s32 block2;
    s32 nextMode;
    s32 *pAudioManager;
    s32 display;
    u16 animFlags;
    s32 value;
    u8 *pFlags;
    u8 *pMenuEvent;
    BattlePrimPool *pPrimPool;
    u8 overlayFlags;
    u8 mode;
    u8 savedFlags;
    s32 offset;
    s32 i;

    nextMode = 1;
    g_BattleGraphicsWork = (BattleGraphicsWork *)BattleAllocHeapBlock(sizeof(BattleGraphicsWork), 0);
    g_BattleDisplayState = (BattleWork *)BattleAllocHeapBlock(sizeof(BattleWork), 0);
    g_BattleCommandQueue = (BattleCommandQueue *)BattleAllocHeapBlock(sizeof(BattleCommandQueue), 0);
    bzero((u8 *)g_BattleGraphicsWork, sizeof(BattleGraphicsWork));
    bzero((u8 *)g_BattleDisplayState, sizeof(BattleWork));
    bzero((u8 *)g_BattleCommandQueue, sizeof(BattleCommandQueue));

    pAudioManager = g_SoundAudioManager;
    g_DebugPageIndex = 0;
    g_BattleLastMenuEvent = BATTLE_MENU_EVENT_EXIT;
    g_BattleMenuEventHistory.previous = BATTLE_MENU_EVENT_EXIT;
    g_BattleSoundEnabled = 0;
    g_BattleAudioManager = pAudioManager;

    if (g_GameResumeScene != 0) {
        g_GameEncounterIndex = g_GameResumeScene - 1;
        if (g_BattleResumeAudioFadePending != 0) {
            g_BattleResumeAudioFadePending = 0;
            SoundSetAudioManagerVolumeWithFade(pAudioManager, 0x7F, 60);
        }
        if (g_GameEncounterLoadPending == 0) {
            g_GameResumeScene = 0;
        }
    }
    if (g_GameEncounterLoadPending != 0) {
        ArchiveSetIndex(ARCHIVE_DIR_MENUS, 2);
        skinBlock1 = BattleAllocHeapBlock(4, 1);
        skinBlock2 = BattleAllocHeapBlock(skinBlock1 - BATTLE_SELECT_LOAD_ADDR, 1);
        ArchiveReadFileToBuffer(1, (void *)BATTLE_SELECT_LOAD_ADDR, 0, CdlModeSpeed);
        ArchiveCdDataSync(0);
        HeapFree((void *)skinBlock1);
        HeapFree((void *)skinBlock2);
        if (g_GameResumeScene == 0) {
            BattleSelectMain();
        } else {
            g_GameEncounterIndex = g_GameResumeScene - 1;
            g_GameResumeScene = 0;
        }
    }

    if (g_DebuggerState[0] != -1) {
        ArchiveSetIndex(ARCHIVE_DIR_MENUS, 2);
        ArchiveReadFileToBuffer(6, (void *)DEBUG_OVERLAY_LOAD_ADDR, 0, CdlModeSpeed);
        ArchiveCdDataSync(0);
    }
    memmove((u8 *)&g_BattleEncounterRecord, g_GameEncounterRecords + g_GameEncounterIndex * sizeof(BattleEncounterRecord), sizeof(BattleEncounterRecord));
    BattleLoadStage(g_SoundEffectBankIndex);
    BattleUpdateLivingSlotMask();
    display = g_BattleStageDisplayId;
    g_BattleDisplayMode = BATTLE_DISPLAY_MODE_EVENT;
    BattleInitStageDisplay(display);
    BattleStartScreenFade(0, 2, 0xFF, 0xFF, 0xFF);
    if (g_BattleOverlayEnabled == 0) {
        BattleStartScreenFade(20, 2, 0, 0, 0);
    }
    if (g_GameEncounterLoadPending != 0) {
        g_BattleAudioManager = SoundCreateAndPlayAudioManager(g_SoundBankLoadBuffer, 0x7F, 0);
    }
    g_BattleSlotLayout = g_SystemStreamedFileData;
    g_BattleStateWork.pStreamedData = g_SystemStreamedFileData;
    BattleInitTileTextures();
    animFlags = g_BattleLivingSlotMask;
    g_BattleCountdownsEnabled = 1;
    BattleFocusCameraOnSlots(animFlags);
    BattleUpdateFrame();
    BattleInitTextSlotGraphics();
    while (g_BattleSceneRunning == 0) {
        BattleUpdateFrame();
    }

    HeapFree(g_SoundSedsBank);
    if (g_SoundEffectBankIndex != 4) {
        SoundStopElementsForSoundFile(g_SoundSedsBank);
    }
    SoundRemoveSedsEntry(g_SoundSedsBank);
    HeapFree(g_SoundStreamReserveStart);
    HeapFree(g_SoundStreamReserveBlock);
    BattleLoadOverlay();
    BattleSetOverlayArg(1);
    if (g_BattleTurnLoopDisabled == 0) {
        g_BattleDisplayMode = BATTLE_DISPLAY_MODE_HUD;
    }
    BattlePatchInitialPartyStats();

    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (g_BattleWorkBlock.characterIds[i] != BATTLE_SLOT_CHARACTER_NONE) {
            g_BattlePartyLearnedSkills[i].commandMask = g_GameState.skillRows[g_BattleWorkBlock.characterIds[i]].commandMask;
            g_BattlePartyLearnedSkills[i].characterEtherMask = g_GameState.skillRows[g_BattleWorkBlock.characterIds[i]].characterEtherMask;
        }
    }

    while (g_BattleExitState == 0 && g_BattleTurnLoopDisabled == 0) {
        if (g_BattleSceneRunning != 0) {
            BattleRunNextReadyTurn();
        }
        BattleUpdateFrame();
    }

    pFlags = g_BattleExitState_bytes;
    if ((*pFlags & (BATTLE_EXIT_ESCAPED | BATTLE_EXIT_LOST_BIT)) == 0) {
        mode = 0;
    } else if ((*pFlags & BATTLE_EXIT_ESCAPED) != 0) {
        mode = 1;
    } else if (g_BattleOverlayEnabled == 0) {
        mode = 2;
    } else if (g_BattleDiscChangePending != 0) {
        mode = GAME_DISC_CHANGE_BATTLE_EVENT;
        g_GameDiscChangeRequest = mode;
        *pFlags = 1;
    }

    switch (mode) {
    case 0:
        g_GameDiscChangeRequest = GAME_DISC_CHANGE_NONE;
        nextMode = 0;
        // fall through
    case GAME_DISC_CHANGE_BATTLE_EVENT:
        if (g_BattleOverlayEnabled != 0) {
            pPrimPool = g_BattlePrimPool;
            overlayFlags = g_BattleForceOverlayExitCall;
            pPrimPool->workWords[0] = 0xFF;
            if (overlayFlags != 0 || g_BattleTurnLoopDisabled == 0) {
                i = 0;
                pPrimPool->scriptsDisabled = 0;
                pMenuEvent = g_BattleExitState_bytes;
                savedFlags = *pMenuEvent;
                offset = 0;
                *pMenuEvent = 0;
                do {
                    value = *(u16 *)((u8 *)&g_BattleWorkBlock.slots[0].activeEffectFlags1 + offset);
                    value &= 0x8000;
                    g_BattlePrimPool->workWords[0x10 + i] = value;
                    value |= *(u16 *)((u8 *)&g_BattleWorkBlock.slots[0].state.activeEffectFlags1 + offset) & 0x8000;
                    g_BattlePrimPool->workWords[0x10 + i] = value;
                    offset += sizeof(BattleTableEntry);
                    i++;
                } while (i < 3);
                BattleFreeWdsEntry();
                BattleSetOverlayArg(1);
                g_BattleExitState = savedFlags;
            }
        }
        break;
    case 1:
        g_GameDiscChangeRequest = 2;
        nextMode = 2;
        break;
    case 2:
        g_GameDiscChangeRequest = 1;
        nextMode = 1;
        break;
    }

    BattleUnloadActorArchive();
    if (g_BattleSkipExitAnimation != 0) {
        nextMode = 1;
    }
    ArchiveSetIndex(ARCHIVE_DIR_MENUS, 0);
    block1 = BattleAllocHeapBlock(4, 1);
    g_BattleNextModeHeapBlock1 = block1;
    block2 = BattleAllocHeapBlock(block1 - BATTLE_END_LOAD_ADDR, 1);
    g_BattleNextModeHeapBlock2 = block2;
    ArchiveReadFileToBuffer(4, (void *)BATTLE_END_LOAD_ADDR, 0, CdlModeSpeed);
    BattleRunExitSequence(nextMode);
    while (g_BattleSceneRunning != 0) {
        BattleUpdateFrame();
    }
    if (g_BattleOverlayEnabled == 0) {
        if ((g_BattleExitState & BATTLE_EXIT_ESCAPED) == 0 && (g_BattleEncounterRecord.flags & BATTLE_ENCOUNTER_NO_RESULTS) == 0) {
            BattleStartScreenFade(64, 2, 0x40, 0x40, 0x40);
        }
    }
    BattleFadeOutAudioIfOverlayIdle();
    BattleEndMain();
    HeapFree((void *)g_BattleNextModeHeapBlock1);
    HeapFree((void *)g_BattleNextModeHeapBlock2);
}

s32 BattleUpdateFrame(void) {
    if (g_DebuggerState[0] != -1) {
        BattleDebugDrawPage();
    }
    BattleRunFrame();
    return 0;
}

void BattleTickSlotCountdowns(void) {
    u16 toggle;
    s32 step;
    s32 i;

    if (g_BattleCountdownsEnabled == 0) {
        return;
    }
    for (i = 0; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
        if (g_BattleTurnState.slotEnabled[i] == 0) {
            continue;
        }
        if (g_BattleTurnState.countdownStates[i] != BATTLE_COUNTDOWN_RUNNING) {
            continue;
        }
        step = 1;
        if ((g_BattleWorkBlock.slots[i].activeEffectFlags3 | g_BattleWorkBlock.slots[i].accessoryEffectFlags3) & 0x8000) {
            step = 2;
        }
        if (g_BattleWorkBlock.slots[i].activeEffectFlags1 & 0x1000) {
            toggle = g_BattleTurnState.countdownToggles[i] ^ 1;
            g_BattleTurnState.countdownToggles[i] = toggle;
            if (toggle != 0) {
                continue;
            }
        }
        if (g_BattleWorkBlock.slots[i].activeEffectFlags1 & 0x2000) {
            if ((g_BattleWorkBlock.slots[i].state.conditionTimers[1] -= step) != 0) {
                continue;
            }
            g_BattleWorkBlock.slots[i].state.conditionTimers[1] = 0;
            g_BattleWorkBlock.slots[i].activeEffectFlags1 &= 0xDFFF;
            continue;
        }
        if (g_BattleWorkBlock.slots[i].activeEffectFlags1 & 0x80) {
            continue;
        }
        if (g_BattleWorkBlock.slots[i].activeEffectFlags2 & 0x1000) {
            continue;
        }
        g_BattleTurnState.countdowns[i] -= step;
        if ((s16)g_BattleTurnState.countdowns[i] > 0) {
            continue;
        }
        g_BattleTurnState.countdownStates[i] = BATTLE_COUNTDOWN_READY;
        g_BattleTurnState.countdowns[i] = 0;
    }
}

void BattleResetActorCountdown(void) {
    u8 index;

    index = g_BattleCommandQueue->actorIndex;
    if (g_BattleTurnState.countdownStates[index] != BATTLE_COUNTDOWN_STOPPED) {
        g_BattleTurnState.countdownStates[index] = BATTLE_COUNTDOWN_RUNNING;
    }
    g_BattleTurnState.countdowns[g_BattleCommandQueue->actorIndex] = BattleComputeTurnCountdown(g_BattleCommandQueue->actorIndex, 0);
    g_BattleTurnState.countdownStarts[g_BattleCommandQueue->actorIndex] = g_BattleTurnState.countdowns[g_BattleCommandQueue->actorIndex];
}

void BattleRenderActionMessage(void) {
    u8 *pString;
    s32 i;

    if (g_BattleWorkBlock.messageStringId != 0 && (g_BattleWorkBlock.activeSlotMask & g_BattleDeadSlotMask) == 0) {
        pString = GetStringEntry(g_BattleActionMessageBank, g_BattleWorkBlock.messageStringId);
        g_BattleTextSlots[BATTLE_MESSAGE_TEXT_SLOT].textWidth = SystemRenderStringEntry(pString, g_BattleTextSlots[BATTLE_MESSAGE_TEXT_SLOT].pBuf, BATTLE_TEXT_SLOT_BUFFER_SIZE, 1);
        LoadImage(&g_BattleTextSlots[BATTLE_MESSAGE_TEXT_SLOT].rect, g_BattleTextSlots[BATTLE_MESSAGE_TEXT_SLOT].pBuf);
        for (i = BATTLE_SKIP_WAIT_FRAMES; i != 0; i--) {
            BattleUpdateFrame();
        }
    }
}

void BattleClearCharRedrawFlags(void) {
    s32 i;

    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        g_BattleCommandQueue->statRedrawFlags[i] = 0;
    }
}

void BattleApplyCharRedrawFlags(void) {
    s32 i;

    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        g_BattleDisplayState->statRedrawPending[i] = g_BattleCommandQueue->statRedrawFlags[i];
    }
    BattleUpdateFrame();
}

void BattleHideAllTextSlots(void) {
    s32 i;

    for (i = (BATTLE_TEXT_SLOT_COUNT - 1) * sizeof(BattleTextSlot); i >= 0; i -= sizeof(BattleTextSlot)) {
        (&g_BattleTextSlots[0].enabled)[i] = 0;
    }
    g_BattleDisplayState->primFlags[5] = 0;
    g_BattleDisplayState->primFlags[4] = 0;
    BattleUpdateFrame();
}

void BattleShowActionMessage(void) {
    s32 i;

    if (g_BattleWorkBlock.messageStringId != 0 && (g_BattleWorkBlock.activeSlotMask & g_BattleDeadSlotMask) == 0) {
        BattleShowTextSlot(BATTLE_MESSAGE_TEXT_SLOT);
        g_BattleCommandQueue->commandFinished = 0;
        for (i = BATTLE_MESSAGE_FRAMES; i != 0; i--) {
            BattleUpdateFrame();
            if (g_BattleMenuEvent != BATTLE_MENU_EVENT_IDLE) {
                break;
            }
        }
        g_BattleCommandQueue->commandFinished = 1;
        BattleHideTextSlot(BATTLE_MESSAGE_TEXT_SLOT);
        BattleUpdateFrame();
    }
}

// The work block's messageStringId as an array: the turn also clears the five bytes at
// messageStringId - 0xB through a pointer walked down from it.
extern u8 g_BattleWaitSkipFlag_bytes[] __asm__("g_BattleActionMessageId");

// Sets up the turn of the queued slot: its stat quad or script state, its action
// scripts, then the target lists and slot state for the next command.
void BattleRunSlotTurn(u8 commandsPrepared) {
    u8 *pByte;
    u8 *pSkipFlag;
    s32 i;
    s32 offset;

    g_BattleTextSlotCount = 1;
    pSkipFlag = g_BattleWaitSkipFlag_bytes;
    *pSkipFlag = 0;
    if (g_BattleCommandQueue->actorIndex == 0) {
        return;
    }
    BattleClearSlotTotals();
    BattleClearCharRedrawFlags();
    g_BattleCountdownsEnabled = 0;
    g_BattleCommandQueue->actorIndex--;
    g_BattlePulseSlot = g_BattleCommandQueue->actorIndex;
    g_BattleCommandQueue->count = 0;
    g_BattleCommandQueue->commandFinished = 0;
    for (i = 4, pByte = pSkipFlag - 7; i >= 0; i--) {
        *pByte-- = 0;
    }
    g_BattleWorkBlock.activeSlotMask = 0;
    BattleDecrementSlotConditionTimers(g_BattleCommandQueue->actorIndex);
    if (g_BattleCommandQueue->actorIndex >= MAX_PARTY_MEMBERS) {
        if (commandsPrepared == 0) {
            BattleScriptRunActorTurn(g_BattleCommandQueue->actorIndex,
                g_BattleWorkBlock.slots[g_BattleCommandQueue->actorIndex].activeEffectFlags2 & 0x2000);
            if ((g_BattleStateWork.slots[g_BattleCommandQueue->actorIndex].flags & 0x80) == 0 &&
                (g_BattleWorkBlock.slots[g_BattleCommandQueue->actorIndex].blockFlags & 0x400) == 0) {
                g_BattleDisplayState->primFlags[5] = 1;
                g_BattleTextSlots[0].textWidth = SystemRenderStringEntry(
                    GetStringEntry(g_BattleTextStringBank, g_BattleSlotNameStringIds[g_BattleCommandQueue->actorIndex]),
                    g_BattleTextSlots[0].pBuf, 0x39, 0);
                BattleLoadImageAndSync(&g_BattleTextSlots[0].rect, g_BattleTextSlots[0].pBuf);
                g_BattleTextSlots[0].enabled = 1;
            }
        }
        if ((g_BattleWorkBlock.slots[g_BattleCommandQueue->actorIndex].activeEffectFlags1 & 0x2080) == 0 &&
            (g_BattleWorkBlock.slots[g_BattleCommandQueue->actorIndex].activeEffectFlags2 & 0x1000) == 0) {
            BattleRunActorCommands(g_BattleCommandQueue->actorIndex);
            BattleHideAllTextSlots();
            BattleRenderActionMessage();
            BattleShowActionMessage();
        }
        BattleHideAllTextSlots();
        BattleSetOverlayArg(0);
    } else {
        for (i = 7; i >= 0; i--) {
            g_BattleSlotScriptFlags[i].targeted = 0;
        }
        setXYWH(&g_BattleGraphicsWork->turnMarkerPolys[g_BattleStateWork.bufferIndex],
            g_BattleCommandQueue->actorIndex * 0x60 + (g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + g_BattleCommandQueue->actorIndex] + 0x10), 8, 0x18, 0x18);
        g_BattleGraphicsWork->turnMarkerPrimStart = g_BattleStateWork.bufferIndex;
        g_BattleGraphicsWork->turnMarkerVisible = 1;
        if ((g_BattleWorkBlock.slots[g_BattleCommandQueue->actorIndex].activeEffectFlags1 & 0x2080) == 0 &&
            (g_BattleWorkBlock.slots[g_BattleCommandQueue->actorIndex].activeEffectFlags2 & 0x1000) == 0) {
            if ((g_BattleWorkBlock.slots[g_BattleCommandQueue->actorIndex].activeEffectFlags2 & 0x2000) == 0) {
                BattleRunSlotTurnMenu(g_BattleCommandQueue->actorIndex);
            } else {
                BattleRunAutoSlotCommand(g_BattleCommandQueue->actorIndex);
            }
            if (g_BattleCommandQueue->menuRunning != 0) {
                g_BattleClock++;
            }
            g_BattleLastMenuActorSlot = g_BattleCommandQueue->actorIndex;
            g_BattleDisplayState->primRowCount = 0;
            BattleSetHighlightedSlots(0);
        }
        BattleRenderActionMessage();
        BattleShowActionMessage();
        BattleHideAllTextSlots();
        BattleSetOverlayArg(0);
        for (i = 0; i < BATTLE_OTHER_SLOT_COUNT; i++) {
            if (BattleMaskHasSlotBit(g_BattleWorkBlock.activeSlotMask, (u8)(i + MAX_PARTY_MEMBERS)) != 0) {
                g_BattleSlotScriptFlags[i].targeted = 1;
            }
        }
        BattleScriptRunTargetedSlotScripts();
    }
    BattleApplyCharRedrawFlags();
    BattleRestartRevivedSlotCountdowns();
    g_BattleGraphicsWork->turnMarkerVisible = 0;
    for (i = 0, offset = 0; i < BATTLE_ACTOR_SLOT_COUNT; i++, offset += BATTLE_ACTOR_SLOT_STRIDE) {
        g_BattleCommandQueue->slots[i].targetSlot = BattleBuildTargetCandidateListByArea(i);
        g_BattleStateWork.slots[i].sideFlag =
            BattleActorPosXGreaterThan(i, g_BattleCommandQueue->slots[i].targetSlot);
    }
    BattleLoadActorSlotAnimation(BattleFindLowestCountdownOtherSlot(g_BattleCommandQueue->actorIndex));
    BattleClearCharRedrawFlags();
    BattleUpdateLivingSlotMask();
    if (g_BattleExitState == 0) {
        BattleApplyPeriodicLosses(g_BattleCommandQueue->actorIndex);
    }
    BattleUpdateLivingSlotMask();
    BattleApplyCharRedrawFlags();
    BattleResetActorSpritesAfterAction();
    BattleResetActorCountdown();
    g_BattleCountdownsEnabled = 1;
}

// Clears the countdown of, and marks, each party slot flagged in revivedSlotMask.
void BattleRestartRevivedSlotCountdowns(void) {
    s32 i;

    if (g_BattleWorkBlock.revivedSlotMask & BATTLE_PARTY_SLOT_MASK) {
        for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
            if (BattleMaskHasSlotBit(g_BattleWorkBlock.revivedSlotMask, i) != 0) {
                g_BattleTurnState.countdownStates[i] = BATTLE_COUNTDOWN_RUNNING;
                g_BattleTurnState.countdowns[i] = g_BattleTurnState.countdownStarts[i];
                g_BattleDisplayState->statRedrawPending[i] = 1;
            }
        }
    }
    g_BattleWorkBlock.revivedSlotMask = 0;
}

// g_BattleCommandArgs[0].value: storing both fields through the table makes gcc hoist its address
// out of the loop, where retail stores to each field's address.
extern u8 g_BattleCommandArgValues;

void BattleRunPendingSlotTurns(void) {
    u8 *pBuf;
    u8 *pByte;
    u8 *pEnd;
    s32 i;
    s32 j;

    for (i = MAX_PARTY_MEMBERS; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
        if (BattleMaskHasSlotBit(g_BattlePendingSlotMask, i) != 0) {
            pByte = pBuf;
            pEnd = pByte + 0x100;
            do {
                *pByte++ = 0;
            } while (pByte < pEnd);
            for (j = 0; j < BATTLE_COMMAND_RECORD_COUNT; j++) {
                g_BattleStateWork.commands[j].command = BATTLE_COMMAND_NONE;
            }
            g_BattleCommandArgs[0].opcode = BATTLE_ARG_OP_QUEUE_COMMAND_FROM_RECORD_BYTE;
            g_BattleCommandArgValues = 0x17;
            BattleRestoreSlotHpAndClearEffects(i);
            BattleRunSlotTurn(1);
        }
    }
}

void BattleRunNextReadyTurn(void) {
    u8 *pScanCursor;
    s32 readySlot;
    s32 i;
    s32 count;
    s32 ready;

    if (g_BattlePendingSlotMask == 0) {
        if (g_BattleForcedTurnSlot != 0) {
            g_BattleCommandQueue->actorIndex = g_BattleForcedTurnSlot;
            g_BattleTurnState.countdownStates[g_BattleForcedTurnSlot - 1] = BATTLE_COUNTDOWN_READY;
            g_BattleTurnState.countdowns[g_BattleForcedTurnSlot - 1] = 0;
            g_BattleForcedTurnSlot = 0;
        } else {
            g_BattleCommandQueue->actorIndex = 0;
            // the first ready slot from where the last scan stopped, going round once
            i = g_BattleTurnState.scanCursor;
            pScanCursor = &g_BattleTurnState.scanCursor;
            ready = BATTLE_COUNTDOWN_READY;
            count = BATTLE_ACTOR_SLOT_COUNT;
            do {
                readySlot = g_BattleTurnState.scanOrder[i];
                if (g_BattleTurnState.countdownStates[readySlot] == ready) {
                    g_BattleCommandQueue->actorIndex = readySlot + 1;
                    if ((*pScanCursor = i + 1) == count) {
                        *pScanCursor = 0;
                        break;
                    }
                }
                i++;
                if (i == count) {
                    i = 0;
                }
            } while (i != *pScanCursor);
        }
        BattleRunSlotTurn(0);
    } else {
        BattleRunPendingSlotTurns();
    }
}

// Rebuilds g_BattleLivingSlotMask, the mask of slots still in the fight, ends the
// battle when a side has none left and clears one slot's 0x1000 bit otherwise.
void BattleUpdateLivingSlotMask(void) {
    s32 i;
    s32 mask;

    g_BattleLivingSlotMask = 0;
    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (g_BattleTurnState.slotEnabled[i] == 0) {
            continue;
        }
        if ((g_BattleWorkBlock.slots[i].activeEffectFlags1 & 0xC000) != 0) {
            if ((g_BattleWorkBlock.slots[i].activeEffectFlags1 & 0x8000) != 0) {
                g_BattleWorkBlock.slots[i].hp = 0;
            }
            g_BattleTurnState.countdownStates[i] = BATTLE_COUNTDOWN_STOPPED;
        } else if (g_BattleStateWork.slots[i].flags == 0) {
            g_BattleLivingSlotMask |= BattleSlotBitMask(i);
        }
    }
    for (i = MAX_PARTY_MEMBERS; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
        if (g_BattleTurnState.slotEnabled[i] == 0) {
            continue;
        }
        if (g_BattleStateWork.slots[i].isGear == 0) {
            if ((g_BattleWorkBlock.slots[i].activeEffectFlags1 & 0xC000) != 0) {
                if (BattleMaskHasSlotBit(g_BattleActorSlotDoneMask, i) != 0) {
                    g_BattleLivingSlotMask |= BattleSlotBitMask(i);
                } else {
                    g_BattleWorkBlock.slots[i].hp = 0;
                    g_BattleTurnState.countdownStates[i] = BATTLE_COUNTDOWN_STOPPED;
                }
            } else if (g_BattleStateWork.slots[i].flags == 0 && g_BattleSlotScriptFlags[i - MAX_PARTY_MEMBERS].removed == 0) {
                g_BattleLivingSlotMask |= BattleSlotBitMask(i);
            }
        } else {
            if ((g_BattleWorkBlock.slots[i].state.activeEffectFlags1 & 0xC000) != 0) {
                if (BattleMaskHasSlotBit(g_BattleActorSlotDoneMask, i) != 0) {
                    g_BattleLivingSlotMask |= BattleSlotBitMask(i);
                } else {
                    g_BattleWorkBlock.slots[i].state.hp = 0;
                    g_BattleTurnState.countdownStates[i] = BATTLE_COUNTDOWN_STOPPED;
                }
            } else if (g_BattleStateWork.slots[i].flags == 0 && g_BattleSlotScriptFlags[i - MAX_PARTY_MEMBERS].removed == 0) {
                g_BattleLivingSlotMask |= BattleSlotBitMask(i);
            }
        }
    }
    if ((g_BattleLivingSlotMask & BATTLE_OTHER_SLOT_MASK) == 0) {
        g_BattleExitState_bytes[0] = BATTLE_EXIT_WON;
    }
    if ((g_BattleLivingSlotMask & BATTLE_PARTY_SLOT_MASK) == 0) {
        g_BattleExitState_bytes[0] = BATTLE_EXIT_LOST;
    }
    if (g_BattleExitState != 0) {
        return;
    }
    mask = g_BattleLivingSlotMask;
    for (i = 0; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
        if (BattleMaskHasSlotBit(mask, i) != 0 && (g_BattleWorkBlock.slots[i].activeEffectFlags2 & 0x1000) != 0) {
            mask &= BattleSlotBitMaskInverted(i);
        }
    }
    if (mask == 0) {
        for (i = 0; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
            if (BattleMaskHasSlotBit(g_BattleLivingSlotMask, i) != 0 && (g_BattleWorkBlock.slots[i].activeEffectFlags2 & 0x1000) != 0) {
                g_BattleWorkBlock.slots[i].activeEffectFlags2 &= 0xEFFF;
                break;
            }
        }
    }
}

// Adds every second prim of a run of packages to the current ordering table: each
// package holds one POLY_FT4 per render context, and primStart selects which.
void BattleAddPrimListToOT(POLY_FT4 *pPrim, s32 count, s32 primStart) {
    s32 i;

    for (i = 0; i < count; i++) {
        AddPrim(g_BattleStateWork.pOt + 1, &pPrim[i * 2 + primStart]);
    }
}

// Retints every second prim of the run [first, last) of a digit group: yellow
// when mode is 1, red otherwise.
void BattleTintDigitPrims(POLY_FT4 *pPrim, s32 first, s32 last, s32 shadeMode) {
    s32 i;

    for (i = first; i < last; i++) {
        SetShadeTex(&pPrim[g_BattleStateWork.bufferIndex + i * 2], 0);
        if ((shadeMode & 0xFF) != BATTLE_HP_SHADE_LOW) {
            setRGB0(&pPrim[g_BattleStateWork.bufferIndex + i * 2], 0x80, 0, 0);
        } else {
            setRGB0(&pPrim[g_BattleStateWork.bufferIndex + i * 2], 0x80, 0x80, 0);
        }
    }
}

void BattleRenderSlotHpAndMaxHpDigits(s32 slot, u8 shadeMode) {
    s32 first;
    s32 i;
    s32 xIndex;

    first = g_BattleDisplayState->statSpriteCount[slot];
    for (i = 0; i < 3; i++) {
        if (g_BattleSlotDigitSpriteIds[i] != BATTLE_VALUE_DIGIT_NONE) {
            g_BattleDisplayState->statSpriteCount[slot] += BattleDrawSpritePackage(
                g_BattleSlotDigitSpriteIds[i] + BATTLE_DIGIT_SPRITE_BASE,
                (s32)&g_BattleGraphicsWork->statPrims[slot][g_BattleDisplayState->statSpriteCount[slot] * 2],
                (s16)(g_BattleSlotDigitXOffsets[slot * 24 + i] + g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot]),
                0x10);
        }
    }
    // The glyph after '9' separates the two groups.
    g_BattleDisplayState->statSpriteCount[slot] += BattleDrawSpritePackage(
        BATTLE_DIGIT_SPRITE_BASE + 10,
        (s32)&g_BattleGraphicsWork->statPrims[slot][g_BattleDisplayState->statSpriteCount[slot] * 2],
        (s16)(g_BattleSlotDigitXOffsets[slot * 24 + 3] + g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot]),
        0x10);
    // Unused scene sprite entries do not consume an x offset.
    for (i = 4, xIndex = 4; i < 7; i++) {
        if (g_BattleSceneResources[i] != BATTLE_VALUE_DIGIT_NONE) {
            g_BattleDisplayState->statSpriteCount[slot] += BattleDrawSpritePackage(
                g_BattleSceneResources[i] + BATTLE_DIGIT_SPRITE_BASE,
                (s32)&g_BattleGraphicsWork->statPrims[slot][g_BattleDisplayState->statSpriteCount[slot] * 2],
                (s16)(g_BattleSlotDigitXOffsets[slot * 24 + xIndex] + g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot]),
                0x10);
            xIndex++;
        }
    }
    if (shadeMode != 0) {
        BattleTintDigitPrims(g_BattleGraphicsWork->statPrims[slot], first,
                      g_BattleDisplayState->statSpriteCount[slot], shadeMode);
    }
}
void BattleRenderSlotGearHpDigits(s32 slot, u8 shadeMode) {
    s32 first;
    s32 i;

    first = g_BattleDisplayState->statSpriteCount[slot];
    for (i = 0; i < 5; i++) {
        if (g_BattleStatDigitSpriteIds[i] != BATTLE_VALUE_DIGIT_NONE) {
            g_BattleDisplayState->statSpriteCount[slot] += BattleDrawSpritePackage(
                g_BattleStatDigitSpriteIds[i] + BATTLE_DIGIT_SPRITE_BASE,
                (s32)&g_BattleGraphicsWork->statPrims[slot][g_BattleDisplayState->statSpriteCount[slot] * 2],
                (s16)(g_BattleStatDigitXOffsets[slot * 24 + i] + g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot]),
                0x10);
        }
    }
    if (shadeMode != 0) {
        BattleTintDigitPrims(g_BattleGraphicsWork->statPrims[slot], first,
                      g_BattleDisplayState->statSpriteCount[slot], shadeMode);
    }
}

// Splits the slot's hp, max hp and scaled hp into digit sprite ids and returns
// the shade mode to draw them in.
s32 BattleBuildSlotHpDigits(s32 slot, u8 inGear) {
    s16 hp;
    s16 maxHp;
    s32 scaledHp;
    s32 scaledMaxHp;
    s16 hpDigit0;
    s16 hpDigit1;
    s16 maxHpDigit0;
    s16 maxHpDigit1;
    s32 scaledDigit0;
    s32 scaledDigit1;
    s32 scaledDigit2;
    s32 scaledDigit3;
    s32 shadeMode;
    s32 i;

    maxHp = g_BattleWorkBlock.slots[slot].maxHp;
    hp = g_BattleWorkBlock.slots[slot].hp;
    scaledHp = g_BattleWorkBlock.slots[slot].state.hp;
    scaledMaxHp = g_BattleWorkBlock.slots[slot].state.maxHp;
    g_BattleSlotMaxHpCopy = maxHp;
    g_BattleSlotMaxHpDigitRemainder = maxHp;
    g_BattleSlotHpCopy = hp;
    g_BattleSlotHpDigitRemainder = hp;
    g_BattleSlotGearHpCopy = scaledHp;
    g_BattleSlotGearHpDigitRemainder = scaledHp;
    g_BattleSlotGearMaxHpCopy = scaledMaxHp;

    // 2 when the slot has an eighth of its maximum left or less, 1 when a quarter or
    // less, 0 above that; the digit renderers take it as their shade mode.
    shadeMode = BATTLE_HP_SHADE_NORMAL;
    if (inGear != 0) {
        if (scaledMaxHp / 8 >= scaledHp) {
            shadeMode = BATTLE_HP_SHADE_CRITICAL;
        } else if (scaledMaxHp / 4 >= scaledHp) {
            shadeMode = BATTLE_HP_SHADE_LOW;
        }
    } else if (maxHp / 8 >= hp) {
        shadeMode = BATTLE_HP_SHADE_CRITICAL;
    } else if (maxHp / 4 >= hp) {
        shadeMode = BATTLE_HP_SHADE_LOW;
    }

    // Split each value into its digits, leaving the remainder in the global.
    // The store of each digit between the writes to a global is what keeps cc1
    // from dropping the earlier ones.
    hpDigit0 = (s16)g_BattleSlotHpDigitRemainder / 100;
    g_BattleSlotHpDigitRemainder = g_BattleSlotHpDigitRemainder - hpDigit0 * 100;
    g_BattleSlotDigitSpriteIds[0] = hpDigit0;
    hpDigit1 = (s16)g_BattleSlotHpDigitRemainder / 10;
    g_BattleSlotHpDigitRemainder = g_BattleSlotHpDigitRemainder - hpDigit1 * 10;
    g_BattleSlotDigitSpriteIds[1] = hpDigit1;
    g_BattleSlotDigitSpriteIds[2] = *(u8 *)&g_BattleSlotHpDigitRemainder;

    maxHpDigit0 = (s16)g_BattleSlotMaxHpDigitRemainder / 100;
    g_BattleSlotMaxHpDigitRemainder = g_BattleSlotMaxHpDigitRemainder - maxHpDigit0 * 100;
    g_BattleSceneResources[4] = maxHpDigit0;
    maxHpDigit1 = (s16)g_BattleSlotMaxHpDigitRemainder / 10;
    g_BattleSlotMaxHpDigitRemainder = g_BattleSlotMaxHpDigitRemainder - maxHpDigit1 * 10;
    g_BattleSceneResources[5] = maxHpDigit1;
    g_BattleSceneResources[6] = *(u8 *)&g_BattleSlotMaxHpDigitRemainder;

    scaledDigit0 = g_BattleSlotGearHpDigitRemainder / 10000;
    g_BattleSlotGearHpDigitRemainder = g_BattleSlotGearHpDigitRemainder - scaledDigit0 * 10000;
    g_BattleStatDigitSpriteIds[0] = scaledDigit0;
    scaledDigit1 = g_BattleSlotGearHpDigitRemainder / 1000;
    g_BattleSlotGearHpDigitRemainder = g_BattleSlotGearHpDigitRemainder - scaledDigit1 * 1000;
    g_BattleStatDigitSpriteIds[1] = scaledDigit1;
    scaledDigit2 = g_BattleSlotGearHpDigitRemainder / 100;
    g_BattleSlotGearHpDigitRemainder = g_BattleSlotGearHpDigitRemainder - scaledDigit2 * 100;
    g_BattleStatDigitSpriteIds[2] = scaledDigit2;
    scaledDigit3 = g_BattleSlotGearHpDigitRemainder / 10;
    g_BattleSlotGearHpDigitRemainder = g_BattleSlotGearHpDigitRemainder - scaledDigit3 * 10;
    g_BattleStatDigitSpriteIds[3] = scaledDigit3;
    g_BattleStatDigitSpriteIds[4] = *(u8 *)&g_BattleSlotGearHpDigitRemainder;

    // Blank the leading zeros of each group; the units digit is never blanked.
    for (i = 0; i < 2; i++) {
        if (g_BattleSlotDigitSpriteIds[i] != 0) {
            break;
        }
        g_BattleSlotDigitSpriteIds[i] = BATTLE_VALUE_DIGIT_NONE;
    }
    for (i = 0; i < 2; i++) {
        if (g_BattleSceneResources[4 + i] != 0) {
            break;
        }
        g_BattleSceneResources[4 + i] = BATTLE_VALUE_DIGIT_NONE;
    }
    for (i = 0; i < 4; i++) {
        if (g_BattleStatDigitSpriteIds[i] != 0) {
            break;
        }
        g_BattleStatDigitSpriteIds[i] = BATTLE_VALUE_DIGIT_NONE;
    }

    return shadeMode;
}

void BattleRenderSlotGaugeDigits(s32 slot) {
    s16 amount;
    s32 off;
    s32 i;

    if (g_BattleGraphicsWork->digitPanels[slot].status == BATTLE_DIGIT_PANEL_GAUGE) {
        amount = g_BattleSlotMenuStatus[slot].storedGauge;
    } else {
        amount = g_BattleWorkBlock.slots[slot].state.fuel;
    }
    BattleParseNumberToDigits(amount);

    for (i = 0; i < BATTLE_VALUE_DIGIT_COUNT; i++) {
        if (g_BattleValueDigitSpriteIds[i] != BATTLE_VALUE_DIGIT_NONE) {
            g_BattleDisplayState->valueSpriteCount[slot] += BattleDrawSpritePackage(
                g_BattleValueDigitSpriteIds[i] + 0x83,
                (s32)&g_BattleGraphicsWork->valuePrims[slot][g_BattleDisplayState->valueSpriteCount[slot] * 2],
                (s16)(slot * 96 + (g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot] + 0x4A) + i * 6),
                0x25);
        }
    }
    g_BattleDisplayState->valueSpritePrimStart[slot] = g_BattleStateWork.bufferIndex;
}

void BattleUpdateSlotPanels(void) {
    s32 first;
    s32 i;
    s32 x = 0x10;
    s32 y = 0x98;

    g_BattleDisplayState->scaledPanelPackageCount = 0;
    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (g_BattleStateWork.slots[i].actorId != BATTLE_ACTOR_ID_NONE) {
            switch (g_BattleDisplayState->panelMode[i]) {
            case BATTLE_PANEL_MODE_BUILD:
                g_BattleDisplayState->panelPackageCounts[i] = 0;
                g_BattleDisplayState->panelPackageCounts[i] += BattleDrawSpritePackage(0x8F,
                    (s32)&g_BattleGraphicsWork->panelPrims[i][g_BattleDisplayState->panelPackageCounts[i] * 2],
                    (s16)(i * 96 + (g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + i] + 0x44)), 0x1F);
                g_BattleDisplayState->panelPackageCounts[i] += BattleDrawSpritePackageHalfScale(0x52,
                    (s32)&g_BattleGraphicsWork->panelPrims[i][g_BattleDisplayState->panelPackageCounts[i] * 2],
                    (s16)(i * 96 + (g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + i] + 0x48)), 0x1C);
                first = g_BattleDisplayState->panelPackageCounts[i] * 2;
                g_BattleDisplayState->panelPackageCounts[i] += BattleDrawSpritePackageHalfScale(0x53,
                    (s32)&g_BattleGraphicsWork->panelPrims[i][g_BattleDisplayState->panelPackageCounts[i] * 2],
                    (s16)(i * 96 + (g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + i] + 0x48)), 0x1C);
                // Every package of the panel that is not a digit is blended grey.
                for (; first < g_BattleDisplayState->panelPackageCounts[i] * 2; first += 2) {
                    BattleSetPrimGrey40BlendSub(&g_BattleGraphicsWork->panelPrims[i][g_BattleStateWork.bufferIndex + first]);
                }
                g_BattleDisplayState->panelPrimStart[i] = g_BattleStateWork.bufferIndex;
                g_BattleDisplayState->panelPending[i] = 1;
                break;
            case BATTLE_PANEL_MODE_SCALED:
                g_BattleDisplayState->scaledPanelPackageCount = MenuResourceBuildRotatedPolys(g_BattleSpriteArchive, 0x52,
                    (u8 *)g_BattleGraphicsWork->scaledPanelPrims, g_BattleStateWork.bufferIndex, x, y, 0x1000, 0x1000, 0xC00);
                first = g_BattleDisplayState->scaledPanelPackageCount * 2;
                g_BattleDisplayState->scaledPanelPackageCount += MenuResourceBuildRotatedPolys(g_BattleSpriteArchive, 0x53,
                    (u8 *)&g_BattleGraphicsWork->scaledPanelPrims[g_BattleDisplayState->scaledPanelPackageCount * 2],
                    g_BattleStateWork.bufferIndex, x, y, 0x1000, 0x1000, 0xC00);
                for (; first < g_BattleDisplayState->scaledPanelPackageCount * 2; first += 2) {
                    BattleSetPrimGrey40BlendSub(&g_BattleGraphicsWork->scaledPanelPrims[first + g_BattleStateWork.bufferIndex]);
                }
                g_BattleDisplayState->scaledPanelPrimStart = g_BattleStateWork.bufferIndex;
                break;
            case BATTLE_PANEL_MODE_SHRINK:
                if (g_BattleSlotMenuStatus[i].inGear != 0) {
                    if (g_BattleWorkBlock.characterIds[i] != CHARACTER_ID_CHUCHU) {
                        g_BattleDisplayState->panelPending[i] = 0;
                    } else {
                        g_BattleDisplayState->panelPackageCounts[i] = 0;
                    }
                } else {
                    g_BattleDisplayState->panelPackageCounts[i] = 0;
                }
                BattleInitPanelMove(i);
                // fall through
            case BATTLE_PANEL_MODE_ANIMATE:
                BattleStepPanelMove(i);
                if (g_BattleSlotMenuStatus[i].inGear == 0 || g_BattleWorkBlock.characterIds[i] == CHARACTER_ID_CHUCHU) {
                    g_BattleDisplayState->panelActive[i] = 0;
                }
                break;
            }
        }
    }
}

// Draws the acting slot's turn marker (BattleGraphicsWork.turnMarkerPolys) at its current grey level.
void BattleAddTurnMarkerPrims(void) {
    if (g_BattleGraphicsWork->turnMarkerVisible != 0) {
        setRGB0(&g_BattleGraphicsWork->turnMarkerPolys[g_BattleGraphicsWork->turnMarkerPrimStart],
                g_BattleGraphicsWork->turnMarkerShade, g_BattleGraphicsWork->turnMarkerShade, g_BattleGraphicsWork->turnMarkerShade);
        AddPrim(g_BattleStateWork.pOt + 1, &g_BattleGraphicsWork->turnMarkerPolys[g_BattleGraphicsWork->turnMarkerPrimStart]);
        AddPrim(g_BattleStateWork.pOt + 1, &g_BattleGraphicsWork->turnMarkerModes[g_BattleGraphicsWork->turnMarkerPrimStart]);
    }
}
