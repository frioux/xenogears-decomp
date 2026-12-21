#include "common.h"
#include "psyq/libgpu.h"
#include "battle/actor.h"
#include "battle/battle_work.h"

typedef struct {
    /* 0x0 */ u8 unk0;
    /* 0x1 */ u8 unk1[3];
} BattleStatusEntry; // Size: 0x4

// One 0x170-byte row of the per-slot tables (BattleTableEntry in
// include/battle/actor.h); only the words src/battle/main/misc1 reads are named.
typedef struct {
    /* 0x000 */ u16 flags; // 0xC000 = the slot's action is nullified, 0x8000 selects which half
    /* 0x002 */ u16 unk02;
    /* 0x004 */ u16 unk04; // 0x1000: the slot has a pending slot-action
    /* 0x006 */ u8 unk06[2];
    /* 0x008 */ u16 unk08; // the 0x8000 bit of this pair with unk0A doubles the countdown step
    /* 0x00A */ u16 unk0A;
    /* 0x00C */ u8 unk0C[0x7C];
    /* 0x088 */ u32 effectFlags4Pair; // activeEffectFlags4 and accessoryEffectFlags4 as one word
    /* 0x08C */ u8 unk8C[0x18];
    /* 0x0A4 */ u16 stateFlags; // the first word of the row's BattleSlotState, 0xC000 as above
    /* 0x0A6 */ u8 unkA6[0x12];
    // The hp pair in 1/256ths that the display value ratios are taken of, as in
    // misc8.c's BattleSlotEntry.
    /* 0x0B8 */ s32 scaledHp;
    /* 0x0BC */ s32 scaledMaxHp;
    /* 0x0C0 */ u8 unkC0[0x20];
    /* 0x0E0 */ u8 unkE0; // counted down while flags has 0x2000; the flag clears when it reaches 0
    /* 0x0E1 */ u8 unkE1[0x8F];
} BattleSlotRow; // Size: 0x170

// Digit sprite ids are indices into the glyph set that starts at this id.
#define BATTLE_DIGIT_SPRITE_BASE 0x67

// Width of one battle text slot's string buffer (0x39 in misc3.c and misc17.c too).
#define BATTLE_TEXT_SLOT_BUFFER_SIZE 0x39

// Frames BattleShowWaitSkipText keeps drawing after it puts the skip text up.
#define BATTLE_SKIP_WAIT_FRAMES 3

// The command queue block g_BattleCommandQueue points at (the 0x2F8 bytes
// BattleRunScene allocates for it), as in misc4.c's view of the same block.
typedef struct {
    /* 0x000 */ u8 unk000[0x2D3];
    /* 0x2D3 */ u8 actorIndex; // the slot the queued command is being built for
    /* 0x2D4 */ u8 unk2D4[6];
    /* 0x2DA */ u8 count; // queued commands
    /* 0x2DB */ u8 commandFinished; // 0 while a queued command runs
    /* 0x2DC */ u8 unk2DC[0xE];
    /* 0x2EA */ u8 unk2EA; // while set, func_80071B94 counts the battle clock up when it starts the slot's actor
    /* 0x2EB */ u8 charRedrawFlags[3]; // per party slot: copied into BattleWork.slotMarks
} BattleCommandQueueState; // Size: 0x2F8

// One 0x48-byte row of the command record table at g_BattleCommandRecords
// (0x800C4000), as in misc13.c's view of it.
typedef struct {
    /* 0x00 */ u8 unk00[0x31];
    /* 0x31 */ u8 command; // BATTLE_COMMAND_NONE when the row holds no command
    /* 0x32 */ u8 unk32[0x16];
} BattleCommandRecord; // Size: 0x48

extern u8 g_BattleOverlayEnabled;
extern u8 g_BattleExitState;
// The same byte again as an array: its decay is a real address value, so cc1 keeps
// one `la` for the mode test and the write-back instead of a symbol access each.
extern u8 g_BattleExitState_bytes[] __asm__("g_BattleExitState");
extern s32 *g_BattleAudioManager;
extern BattleCommandQueueState *g_BattleCommandQueue;
extern BattleWork *g_BattleDisplayState;
extern u8 g_BattleTextSlotVisible[];
extern BattleCommandRecord g_BattleCommandRecords[];
extern s32 g_BattleOverlayHeapBlock1;
extern s32 g_BattleOverlayHeapBlock2;
extern s32 *g_DebuggerState;
extern u8 *g_BattleCurOT[];
extern u8 *g_BattleGraphicsWork;

extern void BattleSetArchive20Entry0(void);
extern s32 BattleAllocHeapBlock(s32, s32);
extern void BattleWaitForArchiveSync(void);
extern void func_801E5160(void);
extern s32 func_801E563C(void);
extern void func_801E879C(s32);
extern void func_8028022C(void);
extern void func_800BE790(void);
extern void SoundSetAudioManagerVolumeWithFade(s32 *, s32, s32);
extern void ArchiveReadFileToBuffer(s32, void *, u32, u32);
extern u8 g_BattleWaitSkipFlag;
extern u16 g_BattleActionSlotMask;
extern u16 g_BattleSlotFlag8000Mask;
extern u8 *g_BattleSkipStringBank;
// D_800D39C0 and D_800D39C6 are row 7 of the screen slot table at
// g_BattleTextSlotRects (0x800D39B8 - 0x800D3718 = 7 * 0x60): its pBuf at +0x8,
// with the VRAM rect 8 bytes ahead of it, and its textWidth at +0xE. Spelled
// through the row's fields because g_BattleTextSlotRects[7] puts the same
// instructions on a folded g_BattleTextSlotRects+0x2A0 relocation.
extern u_long *D_800D39C0[];
extern u8 D_800D39C6;
extern u8 *GetStringEntry(u8 *, s32);
extern u8 g_BattleMenuEvent;
extern u8 g_BattleActorCountdownState[];
extern u8 g_BattlePendingCharIndex;
extern u8 g_BattleTargetScan[];
extern u8 D_800D2DD8[];
extern u8 D_800D2DE3[];
extern u16 D_800D2E04[];
extern u16 g_BattleSlotDisplayValues[];
extern u16 g_BattleSlotCountdownTimers[];
extern u16 g_BattleCommandCellFlags;
extern u16 BattleMaskHasSlotBit(u16, u8);
extern u16 BattleSlotBitMask(u8);
extern u16 BattleSlotBitMaskInverted(u8);
extern u8 D_800C3EB7[][BATTLE_ACTOR_SLOT_STRIDE];
extern u8 g_BattleSlotReleasedFlags[][BATTLE_ACTOR_SLOT_STRIDE];
extern BattleStatusEntry D_800C3D1B[];
extern u16 g_BattleActorSlotDoneMask;
extern u16 g_BattlePendingSlotMask;
extern u8 g_BattleCommandSlotIds[];
extern u8 g_BattleCommandArgs;
extern u8 g_BattleCommandTiles;
extern void BattleResetActorStatDisplay(u8);
extern void func_80071B94(u8);
extern u16 BattleSelectActionRow(s32, s32);
extern void BattleSetSlotFlagB4(s32);
extern void BattleClearSlotFlagB4(s32);
extern s32 SystemRenderStringEntry(u8 *, void *, s32, s32);
extern void BattleLoadImageAndSync(RECT *, u_long *);
extern void BattleClearSlotCurveState(void);
extern void BattleDecrementSlotConditionTimers(u8);
extern void BattleScriptResetActorState(u8, u16);
extern void BattleApplySlotMaskToEffects(u16);
extern void BattleRunActiveSlotScripts(void);
extern void BattleResetActorCountdown(void);
extern void func_80079778(void);
extern void BattleShowWaitSkipText(void);
extern void BattleApplyCommandCellFlags(void);
extern void func_80080160(u8);
extern void func_80080C94(u8);
extern void func_800BFE48(void);
extern u8 BattleBuildTargetCandidateListByRow(u8);
extern s32 BattleActorPosXGreaterThan(u8, u8);
extern s32 BattleFindMinValueOtherSlot(u8);
extern void BattleLoadActorSlotAnimation(s32);
extern void BattleBeginActorStatAnimation(u8);
extern u8 g_BattleTextSlotCount;
extern u8 g_BattleSpriteColorTaskSlot;
extern u8 g_BattleTextSlotFlags; // row 0's text width, +0xE of g_BattleTextSlotRects
// The screen slot table at g_BattleTextSlotRects as misc3.c sees it: the
// buffer at +0x8 (its rect is the 0x18 bytes ahead of the pointer) and the
// width that came out of the render at +0xE.
extern u8 g_BattleTextSlotBuffers[];
extern u8 *g_BattleTextStringBank;
extern BattleTableEntry D_800CCD1C[];
extern u8 D_800C3E3D[];
extern u8 D_800C3D1A[];
extern u8 D_800C3EBA[];
extern u8 D_800D2CA4[];
extern u16 g_BattleClock;
extern u8 D_800D36C0;
extern s32 g_BattlePrimStartIndex;
extern u8 g_BattleStatDigitSpriteIds[];
extern u8 g_BattleSlotDigitSpriteIds[];
// The scene resource block pointer's word is followed by the scene's three
// optional digit sprite ids (0xFF when unused).
extern u8 g_BattleSceneResources[];
extern u16 g_BattleSlotDigitXOffsets[];
extern u8 g_BattleSlotPageIndex;
extern u16 g_BattleStatDigitXOffsets[];
extern u16 g_BattleSlotScreenOrigins[];
extern s32 BattleDrawSpritePackage(s32, s32, s16, s16);
extern s32 BattleDrawSpritePackageHalfScale(s32, s32, s16, s16);
extern void BattleSetPrimGrey40BlendSub(POLY_FT4 *);
extern void *g_BattleSpriteArchive;
extern u8 g_BattleSlotFlags[];
extern u8 g_BattleSlotActorIds[];
extern s32 func_80025FA8(void *pDir, s32 id, u8 *pPrim, s32 context, u16 x, u16 y, u16 u, u16 v, u16 w);
extern void BattleInitPanelMove(s32);
extern void func_80076710(s32);
extern void func_80072938(POLY_FT4 *, s32, s32, s32);
extern u8 g_BattleCountdownsEnabled;
extern u8 g_BattleSlotEnabledFlags[];
extern BattleSlotRow g_BattleSlotEntries[];
extern BattleSlotRow g_BattleSlotEntriesBase[];
extern BattleSlotRow D_800CCE08[];
extern u16 D_800D2D38; // hp display value, split into digits by func_80072F38
extern u16 D_800D2E58; // the same hp, kept for the gauge
extern u16 D_800D2FE0; // max hp display value, split into digits by func_80072F38
extern u16 D_800D3330; // the same max hp
extern s32 D_800D3018; // scaled hp display value, split into digits by func_80072F38
extern s32 D_800D333C; // the same scaled hp
extern s32 D_800D3668; // scaled max hp, only stored
extern u16 D_800CCD6C[];
extern u16 D_800CCD6E[];
extern u8 D_800CCE44[];
extern u16 D_800CCD68[];
extern u16 g_BattleSlotCountdownToggles[];
extern u8 g_BattleValueDigitSpriteIds[];
extern u8 g_BattleSlotDisplayValue[];
extern BattleTableEntry D_800CCDC4[]; // per-slot table family, stride 0x170
extern void BattleParseNumberToDigits(s32);

// The battle teardown reads the sub-system globals below; none of them has a
// header of its own.
extern s32 *g_SoundAudioManager;
extern s32 *g_SoundSedsBank;
extern s32 *g_SoundStreamReserveStart;
extern s32 *g_SoundStreamReserveBlock;
extern s32 *g_SystemStreamedFileData;
extern u8 *g_BattlePrimPool;
extern u8 g_SoundBankLoadBuffer[];
extern u8 g_GameResumeScene;
extern u8 g_GameSelectedSkinIndex;
extern u8 g_GameSelectedSkinLoadPending;
extern u8 g_GameDiscChangeRequest;
extern u8 g_SoundEffectBankIndex;
extern u8 g_BattleActorCharIds[];
extern volatile u16 g_BattleStateFlags;
extern u8 g_BattleLastMenuEvent;
extern u8 g_BattleSoundEnabled;
extern u8 g_BattleDisplayMode;
extern s32 *g_BattleSlotParamTable;
extern s32 *g_BattleStateWork;
extern u8 g_BattleResumeAudioFadePending;
extern u8 g_DebugPageIndex;
extern u8 D_800C3D44;
extern u8 g_BattleDiscChangePending;
extern s32 g_BattleStageDisplayId;
extern u8 g_BattleMenuEventHistory;
extern u8 g_BattleSceneRunning;
extern s32 g_BattleNextModeHeapBlock1;
extern u8 D_800D2D50;
extern s32 g_BattleNextModeHeapBlock2;
extern u8 D_800D2FC4;
extern u8 g_BattleSelectedSkinRecord[];
extern u8 D_8006F9DD;
extern u8 g_GameSkinRecords[];

// What the battle reset copies a character's two limit words into: one 4-byte
// pair per party slot.
typedef struct {
    /* 0x0 */ u16 unk0;
    /* 0x2 */ u16 unk2;
} BattleSlotLimits; // Size: 0x4

extern BattleSlotLimits g_BattlePartyConditionMasks[3];

extern void *bzero(u8 *, s32);
extern void *memmove(u8 *, u8 *, s32);
extern void ArchiveSetIndex(s32, s32);
extern void ArchiveCdDataSync(s32);
extern void HeapFree(void *);
extern void func_801E0A34(void);
extern void BattleLoadStage(s32);
extern void BattleInitStageDisplay(s32);
extern void BattleStartScreenFade(s32, u8, u8, u8, u8);
extern s32 *SoundCreateAndPlayAudioManager(u8 *, s32, s32);
extern void func_80077990(void);
extern void BattleBeginAnimTask(u16);
extern void BattleInitTextSlotGraphics(void);
extern void SoundStopElementsForSoundFile(s32 *);
extern void SoundRemoveSedsEntry(s32 *);
extern void BattleResetSlotConditionCounters(void);
extern void BattleFreeWdsEntry(void);
extern void BattleUnloadActorArchive(void);
extern void BattleStopSpritesAndReleaseActors(s32);
extern void func_801E252C(void);
extern void func_800723E0(void);
extern void func_8007252C(void);

void BattleLoadOverlay(void) {
    s32 first;
    s32 second;

    if (g_BattleOverlayEnabled != 0) {
        BattleSetArchive20Entry0();
        first = BattleAllocHeapBlock(4, 1);
        g_BattleOverlayHeapBlock1 = first;
        second = BattleAllocHeapBlock(first + 0x7FE1B000, 1);
        g_BattleOverlayHeapBlock2 = second;
        ArchiveReadFileToBuffer(1, (void *)0x801E5000, 0, 0x80);
        BattleWaitForArchiveSync();
        func_801E5160();
    }
}

void BattleSetOverlayArg(u8 arg0) {
    if (g_BattleOverlayEnabled != 0) {
        func_801E879C(arg0);
    }
}

void BattleFadeOutAudioIfOverlayIdle(void) {
    u8 result;

    result = 0;
    if (g_BattleOverlayEnabled != 0) {
        result = func_801E563C();
    }
    if (result == 0 && g_BattleExitState == 0x81) {
        SoundSetAudioManagerVolumeWithFade(g_BattleAudioManager, 0, 0xF0);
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
    u16 *pPrimPool;
    u8 overlayFlags;
    u16 *pPoolFlags;
    u8 mode;
    u8 savedFlags;
    s32 offset;
    s32 i;

    nextMode = 1;
    g_BattleGraphicsWork = (u8 *)BattleAllocHeapBlock(0xA2B4, 0);
    g_BattleDisplayState = (BattleWork *)BattleAllocHeapBlock(0x10C, 0);
    g_BattleCommandQueue = (BattleCommandQueueState *)BattleAllocHeapBlock(0x2F8, 0);
    bzero(g_BattleGraphicsWork, 0xA2B4);
    bzero((u8 *)g_BattleDisplayState, 0x10C);
    bzero((u8 *)g_BattleCommandQueue, 0x2F8);

    pAudioManager = g_SoundAudioManager;
    g_DebugPageIndex = 0;
    g_BattleLastMenuEvent = 0xFF;
    g_BattleMenuEventHistory = 0xFF;
    g_BattleSoundEnabled = 0;
    g_BattleAudioManager = pAudioManager;

    if (g_GameResumeScene != 0) {
        g_GameSelectedSkinIndex = g_GameResumeScene - 1;
        if (g_BattleResumeAudioFadePending != 0) {
            g_BattleResumeAudioFadePending = 0;
            SoundSetAudioManagerVolumeWithFade(pAudioManager, 0x7F, 0x3C);
        }
        if (g_GameSelectedSkinLoadPending == 0) {
            g_GameResumeScene = 0;
        }
    }
    if (g_GameSelectedSkinLoadPending != 0) {
        ArchiveSetIndex(0x10, 2);
        skinBlock1 = BattleAllocHeapBlock(4, 1);
        skinBlock2 = BattleAllocHeapBlock(skinBlock1 + 0x7FE20000, 1);
        ArchiveReadFileToBuffer(1, (void *)0x801E0000, 0, 0x80);
        ArchiveCdDataSync(0);
        HeapFree((void *)skinBlock1);
        HeapFree((void *)skinBlock2);
        if (g_GameResumeScene == 0) {
            func_801E0A34();
        } else {
            g_GameSelectedSkinIndex = g_GameResumeScene - 1;
            g_GameResumeScene = 0;
        }
    }

    if (g_DebuggerState[0] != -1) {
        ArchiveSetIndex(0x10, 2);
        ArchiveReadFileToBuffer(6, (void *)0x80280000, 0, 0x80);
        ArchiveCdDataSync(0);
    }
    memmove(g_BattleSelectedSkinRecord, g_GameSkinRecords + g_GameSelectedSkinIndex * 0x20, 0x20);
    BattleLoadStage(g_SoundEffectBankIndex);
    func_8007252C();
    display = g_BattleStageDisplayId;
    g_BattleDisplayMode = 2;
    BattleInitStageDisplay(display);
    BattleStartScreenFade(0, 2, 0xFF, 0xFF, 0xFF);
    if (g_BattleOverlayEnabled == 0) {
        BattleStartScreenFade(0x14, 2, 0, 0, 0);
    }
    if (g_GameSelectedSkinLoadPending != 0) {
        g_BattleAudioManager = SoundCreateAndPlayAudioManager(g_SoundBankLoadBuffer, 0x7F, 0);
    }
    g_BattleSlotParamTable = g_SystemStreamedFileData;
    g_BattleStateWork = g_SystemStreamedFileData;
    func_80077990();
    animFlags = g_BattleStateFlags;
    g_BattleCountdownsEnabled = 1;
    BattleBeginAnimTask(animFlags);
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
    if (D_800D2FC4 == 0) {
        g_BattleDisplayMode = 1;
    }
    BattleResetSlotConditionCounters();

    for (i = 0; i < 3; i++) {
        if (g_BattleActorCharIds[i] != 0x7F) {
            g_BattlePartyConditionMasks[i].unk0 = g_GameState.conditionRows[g_BattleActorCharIds[i]].commandMask;
            g_BattlePartyConditionMasks[i].unk2 = g_GameState.conditionRows[g_BattleActorCharIds[i]].characterConditionMask;
        }
    }

    while (g_BattleExitState == 0 && D_800D2FC4 == 0) {
        if (g_BattleSceneRunning != 0) {
            func_800723E0();
        }
        BattleUpdateFrame();
    }

    pFlags = g_BattleExitState_bytes;
    if ((*pFlags & 0xC0) == 0) {
        mode = 0;
    } else if ((*pFlags & 0x40) != 0) {
        mode = 1;
    } else if (g_BattleOverlayEnabled == 0) {
        mode = 2;
    } else if (g_BattleDiscChangePending != 0) {
        mode = 3;
        g_GameDiscChangeRequest = mode;
        *pFlags = 1;
    }

    switch (mode) {
    case 0:
        g_GameDiscChangeRequest = 0;
        nextMode = 0;
        // fall through
    case 3:
        if (g_BattleOverlayEnabled != 0) {
            pPrimPool = (u16 *)g_BattlePrimPool;
            overlayFlags = D_800C3D44;
            *(u16 *)((u8 *)pPrimPool + 0x394) = 0xFF;
            if (overlayFlags != 0 || D_800D2FC4 == 0) {
                i = 0;
                *(u8 *)((u8 *)pPrimPool + 0x800) = 0;
                pPoolFlags = (u16 *)g_BattlePrimPool;
                pMenuEvent = g_BattleExitState_bytes;
                savedFlags = *pMenuEvent;
                offset = 0;
                *pMenuEvent = 0;
                do {
                    value = *(u16 *)((u8 *)g_BattleSlotEntries + offset);
                    value &= 0x8000;
                    // volatile: keeps cc1 from folding the 0x3B4 displacement into a
                    // second induction register, which is one instruction too many.
                    *(volatile u16 *)(pPoolFlags + 0x1DA) = value;
                    value |= *(u16 *)((u8 *)D_800CCE08 + offset) & 0x8000;
                    *(volatile u16 *)(pPoolFlags + 0x1DA) = value;
                    pPoolFlags++;
                    offset += 0x170;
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
    if (D_800D2D50 != 0) {
        nextMode = 1;
    }
    ArchiveSetIndex(0x10, 0);
    block1 = BattleAllocHeapBlock(4, 1);
    g_BattleNextModeHeapBlock1 = block1;
    block2 = BattleAllocHeapBlock(block1 + 0x7FE22000, 1);
    g_BattleNextModeHeapBlock2 = block2;
    ArchiveReadFileToBuffer(4, (void *)0x801DE000, 0, 0x80);
    BattleStopSpritesAndReleaseActors(nextMode);
    while (g_BattleSceneRunning != 0) {
        BattleUpdateFrame();
    }
    if (g_BattleOverlayEnabled == 0) {
        if ((g_BattleExitState & 0x40) == 0 && (D_8006F9DD & 8) == 0) {
            BattleStartScreenFade(0x40, 2, 0x40, 0x40, 0x40);
        }
    }
    BattleFadeOutAudioIfOverlayIdle();
    func_801E252C();
    HeapFree((void *)g_BattleNextModeHeapBlock1);
    HeapFree((void *)g_BattleNextModeHeapBlock2);
}



s32 BattleUpdateFrame(void) {
    if (g_DebuggerState[0] != -1) {
        func_8028022C();
    }
    func_800BE790();
    return 0;
}

void BattleTickSlotCountdowns(void) {
    u16 v;
    s32 dec;
    s32 i;

    if (g_BattleCountdownsEnabled == 0) {
        return;
    }
    for (i = 0; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
        if (g_BattleSlotEnabledFlags[i] == 0) {
            continue;
        }
        if (g_BattleActorCountdownState[i] != 0) {
            continue;
        }
        dec = 1;
        if ((g_BattleSlotEntries[i].unk08 | g_BattleSlotEntries[i].unk0A) & 0x8000) {
            dec = 2;
        }
        if (g_BattleSlotEntries[i].flags & 0x1000) {
            v = g_BattleSlotCountdownToggles[i] ^ 1;
            g_BattleSlotCountdownToggles[i] = v;
            if (v != 0) {
                continue;
            }
        }
        if (g_BattleSlotEntries[i].flags & 0x2000) {
            if ((g_BattleSlotEntries[i].unkE0 -= dec) != 0) {
                continue;
            }
            g_BattleSlotEntries[i].unkE0 = 0;
            g_BattleSlotEntries[i].flags &= 0xDFFF;
            continue;
        }
        if (g_BattleSlotEntries[i].flags & 0x80) {
            continue;
        }
        if (g_BattleSlotEntries[i].unk04 & 0x1000) {
            continue;
        }
        g_BattleSlotCountdownTimers[i] -= dec;
        if ((s16)g_BattleSlotCountdownTimers[i] > 0) {
            continue;
        }
        g_BattleActorCountdownState[i] = 1;
        g_BattleSlotCountdownTimers[i] = 0;
    }
}

void BattleResetActorCountdown(void) {
    u8 index;

    index = g_BattleCommandQueue->actorIndex;
    if (g_BattleActorCountdownState[index] != 0xFF) {
        g_BattleActorCountdownState[index] = 0;
    }
    g_BattleSlotCountdownTimers[g_BattleCommandQueue->actorIndex] = BattleSelectActionRow(g_BattleCommandQueue->actorIndex, 0);
    g_BattleSlotCountdownTimers[g_BattleCommandQueue->actorIndex - 0xB] = g_BattleSlotCountdownTimers[g_BattleCommandQueue->actorIndex];
}

void BattleShowWaitSkipText(void) {
    u8 *pEntry;
    s32 i;

    if (g_BattleWaitSkipFlag != 0 && (g_BattleActionSlotMask & g_BattleSlotFlag8000Mask) == 0) {
        pEntry = GetStringEntry(g_BattleSkipStringBank, g_BattleWaitSkipFlag);
        D_800D39C6 = SystemRenderStringEntry(pEntry, D_800D39C0[0], BATTLE_TEXT_SLOT_BUFFER_SIZE, 1);
        LoadImage((RECT *)&D_800D39C0[-2], D_800D39C0[0]);
        for (i = BATTLE_SKIP_WAIT_FRAMES; i != 0; i--) {
            BattleUpdateFrame();
        }
    }
}

void BattleClearCharRedrawFlags(void) {
    s32 i;

    for (i = 0; i < 3; i++) {
        g_BattleCommandQueue->charRedrawFlags[i] = 0;
    }
}

void BattleApplyCharRedrawFlags(void) {
    s32 i;

    for (i = 0; i < 3; i++) {
        g_BattleDisplayState->slotMarks[i] = g_BattleCommandQueue->charRedrawFlags[i];
    }
    BattleUpdateFrame();
}

void BattleClearAllSlotFlagB4(void) {
    s32 i;

    for (i = 0x2A0; i >= 0; i -= 0x60) {
        g_BattleTextSlotVisible[i] = 0;
    }
    g_BattleDisplayState->textSlotStringDrawn = 0;
    g_BattleDisplayState->textSlotEnabled = 0;
    BattleUpdateFrame();
}

void BattleWaitWhileStateIs8(void) {
    s32 i;

    if (g_BattleWaitSkipFlag != 0 && (g_BattleActionSlotMask & g_BattleSlotFlag8000Mask) == 0) {
        BattleSetSlotFlagB4(7);
        g_BattleCommandQueue->commandFinished = 0;
        for (i = 0x3B; i != 0; i--) {
            BattleUpdateFrame();
            if (g_BattleMenuEvent != 8) {
                break;
            }
        }
        g_BattleCommandQueue->commandFinished = 1;
        BattleClearSlotFlagB4(7);
        BattleUpdateFrame();
    }
}


// Live levers from earlier rounds, still in the body: g_BattleWaitSkipFlag is read
// through the ARRAY VIEW g_BattleWaitSkipFlag_bytes (one la in $s0, retail's), and the
// countdown clear is a decreasing pointer (pClear = pFlags - 7; *pClear-- = 0).

// The same byte as an array: its decay is a real address value, so cc1 keeps one
// `la` in a register instead of folding the constant store into a symbol store.
extern u8 g_BattleWaitSkipFlag_bytes[] __asm__("g_BattleWaitSkipFlag");
// The eight vertex words of the action row's quad at +0x63D0 of the battle draw
// work block, per prim start index (the block's prim rows are 0x18 bytes apart).
typedef struct {
    u16 x0; // 0x00
    u16 y0; // 0x02
    u16 x1; // 0x04
    u16 y1; // 0x06
    u16 x2; // 0x08
    u16 y2; // 0x0A
    u16 x3; // 0x0C
    u16 y3; // 0x0E
    u8 unk10[8]; // 0x10
} BattleScrollRowQuad; // Size: 0x18, the stride of a prim row

// The action row quads of the battle draw work block.
typedef struct {
    u8 unk0000[0x63D0]; // 0x0000
    BattleScrollRowQuad rows[8]; // 0x63D0, one per action row index
} BattleDrawWorkBlock; // Size: 0x6418

// 95.01% under 2.6.0 (1744 bytes / 436 insns against retail 1756 / 439, 123 differing
// lines, round 654). Everything outside the prim quad block matches.
// CLOSED (rounds 653/654):
// 1. The row address is 'primIdx * sizeof(BattleScrollRowQuad) + (u32)pDraw + 0x63D0'
//    spelled with the INDEX-FIRST cast sum: retail's 'addu a0,a0,a3' plus the block
//    offset as the store displacement. pDraw->rows[i] gives base-first, 88.29.
// 2. THE STORES MUST GO THROUGH A VOLATILE QUAD: '((volatile BattleScrollRowQuad *)...)'.
//    With a plain quad pointer cc1 moved each statement's volatile primIdx re-read ABOVE
//    the previous statement's store (legal: it only orders volatile against volatile) and
//    the block came out 6 insns short. Marking the STORE volatile pins store-vs-read order
//    and closed 88.37 -> 94.61 in one edit (218 -> 146 lines) with retail's per-store
//    read/address/value order. (volatile on the primIdx SOURCE alone does not: that was
//    tried as a declaration in round 536, 79.70. Volatile on actorIndex is worse: 91.44.)
// 3. The pClear init belongs in the for-init: 'for (i = 4, pClear = pFlags - 7; ...)'.
//    Assigned as its own statement cc1 hoists 'addiu a0,s0,-7' six insns early and leaves
//    a nop where retail puts the addiu (the g_BattleCommandQueue load-delay slot).
//    94.61 -> 95.01, and with (2) that is the whole non-prim-block residual.
// REMAINING, all of it in the prim block, all 436 vs retail 439:
// A. Retail pays a load-delay nop after TWO of its 'lw primIdx' (23DC, 24B4) and the body
//    fills those slots with the origin's 'lbu actorIndex', so it emits two fewer
//    instructions and starts the row-address sll chain one insn earlier. Same
//    instructions, an intra-statement scheduling tie: 'do {} while (0)' between the x0 and
//    y0 statements is inert (this preset has no -fschedule-insns, so it is cse/reorg).
// B. The y-constants: retail keeps 8 and 0x20 in $a1, the body in $t1 (same two 'li's,
//    same two reuses) - pure register tie.
// C. x1/x3's origin two-term sum is $v1-vs-$v0 (tree, order and size retail's), and the
//    tail flag loop takes $s0 for the constant 1 with $s2 for the byte offset where retail
//    has them swapped. Swapping the declaration order of i/offset changes neither.
// D. addu operand order in the 0xB-row loop ('addu v1,a1,v1' vs retail 'addu v1,v1,a1').
// Also tried and worse: plain g_BattleWaitSkipFlag = 0 with a separate D_800D2CA4 clear
// (81.05), -O1 (77.11), -O3 (compile fails), gcc 2.7.2 (80.54), cdk (73.77), -G0 (compile
// fails) - the preset XenoBattle260 (2.6.0) is right.
// ROUND 655 ROOT CAUSE for A+B+C, measured, one instruction each way and both no better:
// the three missing instructions are exactly three UNFILLED LOAD-DELAY nops (in the x1
// and x3 store groups and before the 0x6414 store) and they are missing because this
// body's actorIndex `lbu` is free to fill the slot, where retail's sits AFTER the row
// address chain in `$v0` - retail's `$a1` is busy there holding the y height (`li a1,8`
// reused by y0/y1, `li a1,0x20` by y2/y3). So residuals A, B and C are ONE cause: the
// height constant gets `$a1` in retail and `$t1` here, and every downstream register
// (value `$v0`-vs-`$v1`, the x1/x3 sum tree, the s0/s2 pair) follows from it. Two
// spellings tried to move that one register and neither did: both heights through one
// reassigned `s32 y` local 94.99% / 436 insns (`li t1,8` unchanged), and `yTop = 8;` as
// the first statement of the else block (live from the block head, so the lbu would
// have to conflict) 94.30% / 1748 B / 437 insns. The constant is a two-use pseudo whose
// range (y0..y1) already contains the x1 `lbu`, so the allocno contest is settled
// inside local-alloc before reorg and no statement order can flip it.
// ROUND 664 (re-measured, still 95.01% / 1744 B / 436 insns / 123 differing lines) took
// the one residual outside the prim block, D (the 0xB target loop's `addu v1,a1,v1` where
// retail has `addu v1,v1,a1`): a typed 0x40-byte row struct indexed as `row[i].field` is
// WORSE - 93.41% / 1752 B / 438 insns, because the typed index needs a third callee-saved
// register ($s3) and an 8-byte frame slot; and the base-pointer form
// `((u8 *)g_BattleCommandQueue + i * 0x40)[0x3C]` is inert (95.01%, the same 123 lines,
// so that operand order is the allocator contest, not the expression shape). Both
// reverted; the body below is the round-654 one.
// ROUND 687 (re-measure lane: 95.01% / 1744 B / 436 insns / 123 lines, the note is not
// stale) measured the last unspelled candidate for residual D, the
// b-pointer-local-holding-base form - a per-statement pointer local
// 'pRow = (u8 *)g_BattleCommandQueue + i * 0x40;' then 'pRow[0x3C]' in both halves of the
// 0xB loop - and it is WORSE: 92.30% / 1740 B / 435 insns / 194 lines, because the local
// hoists the global's reload and takes a callee-saved register, so D stays the
// allocator contest the round-664 note called it. lever.py's own entries
// (a-height-constant-that-holds-aN for A+B+C, c-a-base-first-addu-off-a-pointer-global for
// D) both say park this shape rather than re-spell it. Nothing else was tried.
// 95.01%
// ROUND 727 (redo lane, re-measured live from the round-687 body): 95.01% / 1744 B / 436 insns /
// 123 differing lines against retail's 1756 / 439 - unchanged, the note is not stale, and the
// 3-instruction gap is still the same three. Row-by-row re-read of the prim-store group: the gap
// is ONE register choice, not three. Retail's x1 store is 'lw v0,PrimStart / nop / sll a0,v0,1 ... /
// lbu v0,723(t0) / addu a0,a0,a3' - the actor read's destination is $v0, which the pending primStart
// load also owns, so no instruction can fill that load-delay slot and gas leaves the nop; our body
// reads the actor into $a1 (free, because our height constant took $t1) and that lbu fills the slot.
// Retail's $a1 is the y height ('li a1,0x8' for y0/y1). Measured on this same body: the x4 store's
// 'li a1,0x20' is ALREADY retail's register, so only the FIRST height group's constant loses $a1 -
// the contest is one block-local pair (height constant, 2 refs, against the actor lbu, 2 refs) and
// this function's register pressure hands the load the lower register. No new spelling tried:
// lever.py's a-height-constant-that-holds-aN (round 655, this function) and
// c-a-base-first-addu-off-a-pointer-global (round 664) both say park, and the typed, pointer-local
// and addu-order spellings in the notes above are already measured dead. PARK.
// ROUND 747 (redo lane) re-measured the round-687/727 body: 95.01% / 1744 B / 436 insns / 123 differing lines vs retail 1756 / 439, and measured the one untried spelling of the height constant - two u16 locals (yTop = 8, yBottom = 0x20) declared at the else block head and used by each pair of y stores: WORSE, 94.22% / 1752 B / 438 insns / 133 lines, because the two block-live locals steal a register from the origin index instead of taking $a1 - reverted. So every spelling of A/B/C is now measured dead exactly as round 655 read it: the residual is one local-alloc contest between the 8 constant (2 refs, $a1 in retail) and the actor lbu (2 refs, $v0 in retail), and this body's plot hands the load the lower register, which in turn leaves three load-delay nops unfilled (436 vs 439) and rotates every downstream register. D (the 0xB target loop's addu operand order) is the separate allocator tie rounds 664/687 closed. PARK.
/*
// PARK_LIVE: 95.01% 1744 bytes / 436 insns, retail 1756/439
void func_80071B94(u8 arg0) {
    u8 *pClear;
    u8 *pFlags;
    s32 i;
    s32 offset;
    s32 j;
    BattleDrawWorkBlock *pDraw;

    g_BattleTextSlotCount = 1;
    pFlags = g_BattleWaitSkipFlag_bytes;
    *pFlags = 0;
    if (g_BattleCommandQueue->actorIndex == 0) {
        return;
    }
    BattleClearSlotCurveState();
    BattleClearCharRedrawFlags();
    g_BattleCountdownsEnabled = 0;
    g_BattleCommandQueue->actorIndex--;
    g_BattleSpriteColorTaskSlot = g_BattleCommandQueue->actorIndex;
    g_BattleCommandQueue->count = 0;
    g_BattleCommandQueue->commandFinished = 0;
    for (i = 4, pClear = pFlags - 7; i >= 0; i--) {
        *pClear-- = 0;
    }
    g_BattleActionSlotMask = 0;
    BattleDecrementSlotConditionTimers(g_BattleCommandQueue->actorIndex);
    if (g_BattleCommandQueue->actorIndex >= 3) {
        if (arg0 == 0) {
            BattleScriptResetActorState(g_BattleCommandQueue->actorIndex,
                g_BattleSlotEntries[g_BattleCommandQueue->actorIndex].unk04 & 0x2000);
            if ((D_800C3EB7[g_BattleCommandQueue->actorIndex][0] & 0x80) == 0 &&
                (D_800CCD1C[g_BattleCommandQueue->actorIndex].flags & 0x400) == 0) {
                g_BattleDisplayState->textSlotStringDrawn = 1;
                g_BattleTextSlotFlags = SystemRenderStringEntry(
                    GetStringEntry(g_BattleTextStringBank, D_800C3E3D[g_BattleCommandQueue->actorIndex]),
                    *(u8 **)g_BattleTextSlotBuffers, 0x39, 0);
                BattleLoadImageAndSync((RECT *)(g_BattleTextSlotBuffers - 8), *(u_long **)g_BattleTextSlotBuffers);
                g_BattleTextSlotVisible[0] = 1;
            }
        }
        if ((g_BattleSlotEntries[g_BattleCommandQueue->actorIndex].flags & 0x2080) == 0 &&
            (g_BattleSlotEntries[g_BattleCommandQueue->actorIndex].unk04 & 0x1000) == 0) {
            func_80079778();
            BattleClearAllSlotFlagB4();
            BattleShowWaitSkipText();
            BattleWaitWhileStateIs8();
        }
        BattleClearAllSlotFlagB4();
        BattleSetOverlayArg(0);
    } else {
        for (j = 0x1C; j >= 0; j -= 4) {
            D_800C3D1A[j] = 0;
        }
        pDraw = (BattleDrawWorkBlock *)g_BattleGraphicsWork;
        ((volatile BattleScrollRowQuad *)(*(volatile s32 *)&g_BattlePrimStartIndex * sizeof(BattleScrollRowQuad) +
            (u32)pDraw + 0x63D0))->x0 =
            g_BattleCommandQueue->actorIndex * 0x60 +
            (u16)(g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + g_BattleCommandQueue->actorIndex] + 0x10);
        ((volatile BattleScrollRowQuad *)(*(volatile s32 *)&g_BattlePrimStartIndex * sizeof(BattleScrollRowQuad) +
            (u32)pDraw + 0x63D0))->y0 = 8;
        ((volatile BattleScrollRowQuad *)(*(volatile s32 *)&g_BattlePrimStartIndex * sizeof(BattleScrollRowQuad) +
            (u32)pDraw + 0x63D0))->x1 =
            g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + g_BattleCommandQueue->actorIndex] +
            g_BattleCommandQueue->actorIndex * 0x60 + 0x28;
        ((volatile BattleScrollRowQuad *)(*(volatile s32 *)&g_BattlePrimStartIndex * sizeof(BattleScrollRowQuad) +
            (u32)pDraw + 0x63D0))->y1 = 8;
        ((volatile BattleScrollRowQuad *)(*(volatile s32 *)&g_BattlePrimStartIndex * sizeof(BattleScrollRowQuad) +
            (u32)pDraw + 0x63D0))->x2 =
            g_BattleCommandQueue->actorIndex * 0x60 +
            (u16)(g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + g_BattleCommandQueue->actorIndex] + 0x10);
        ((volatile BattleScrollRowQuad *)(*(volatile s32 *)&g_BattlePrimStartIndex * sizeof(BattleScrollRowQuad) +
            (u32)pDraw + 0x63D0))->y2 = 0x20;
        ((volatile BattleScrollRowQuad *)(*(volatile s32 *)&g_BattlePrimStartIndex * sizeof(BattleScrollRowQuad) +
            (u32)pDraw + 0x63D0))->x3 =
            g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + g_BattleCommandQueue->actorIndex] +
            g_BattleCommandQueue->actorIndex * 0x60 + 0x28;
        ((volatile BattleScrollRowQuad *)(*(volatile s32 *)&g_BattlePrimStartIndex * sizeof(BattleScrollRowQuad) +
            (u32)pDraw + 0x63D0))->y3 = 0x20;
        g_BattleGraphicsWork[0x6414] = g_BattlePrimStartIndex;
        g_BattleGraphicsWork[0x6415] = 1;
        if ((g_BattleSlotEntries[g_BattleCommandQueue->actorIndex].flags & 0x2080) == 0 &&
            (g_BattleSlotEntries[g_BattleCommandQueue->actorIndex].unk04 & 0x1000) == 0) {
            if ((g_BattleSlotEntries[g_BattleCommandQueue->actorIndex].unk04 & 0x2000) == 0) {
                func_80080160(g_BattleCommandQueue->actorIndex);
            } else {
                func_80080C94(g_BattleCommandQueue->actorIndex);
            }
            if (g_BattleCommandQueue->unk2EA != 0) {
                g_BattleClock++;
            }
            D_800D36C0 = g_BattleCommandQueue->actorIndex;
            g_BattleDisplayState->primRowCount = 0;
            BattleApplySlotMaskToEffects(0);
        }
        BattleShowWaitSkipText();
        BattleWaitWhileStateIs8();
        BattleClearAllSlotFlagB4();
        BattleSetOverlayArg(0);
        for (i = 0, offset = 0; i < 8; i++, offset += 4) {
            if (BattleMaskHasSlotBit(g_BattleActionSlotMask, (u8)(i + 3)) != 0) {
                D_800C3D1A[offset] = 1;
            }
        }
        BattleRunActiveSlotScripts();
    }
    BattleApplyCharRedrawFlags();
    BattleApplyCommandCellFlags();
    g_BattleGraphicsWork[0x6415] = 0;
    for (i = 0, offset = 0; i < 0xB; i++, offset += 0x1C) {
        ((u8 *)g_BattleCommandQueue)[i * 0x40 + 0x3C] = BattleBuildTargetCandidateListByRow(i);
        D_800C3EBA[offset] =
            BattleActorPosXGreaterThan(i, ((u8 *)g_BattleCommandQueue)[i * 0x40 + 0x3C]);
    }
    BattleLoadActorSlotAnimation(BattleFindMinValueOtherSlot(g_BattleCommandQueue->actorIndex));
    BattleClearCharRedrawFlags();
    func_8007252C();
    if (g_BattleExitState == 0) {
        BattleBeginActorStatAnimation(g_BattleCommandQueue->actorIndex);
    }
    func_8007252C();
    BattleApplyCharRedrawFlags();
    func_800BFE48();
    BattleResetActorCountdown();
    g_BattleCountdownsEnabled = 1;
}*/
INCLUDE_ASM("asm/battle/nonmatchings/main/misc1", func_80071B94);

















/* 72.24% - body is exact except the flag store: gcc hoists `li s3,1` out of the
   loop (loop.c invariant) and then schedules the g_BattleDisplayState store before the sh,
   costing a callee-saved reg and a 40-byte frame vs the original 32; the original
   re-materialises `li v0,1` inside the block. Tried: plain g_BattleDisplayState[i + 0x7C]
   (index-first addu), g_BattleDisplayState->slotMarks[i] (base-first addu, now
   identical - the cast is needed since g_BattleDisplayState became a typed pointer),
   store order before/after *pDst = *pSrc (no effect), pFlag pointer local.
   The pointer pair pDst = g_BattleSlotCountdownTimers, pSrc = pDst - 0xB reproduces the original
   addiu s2,s1,-0x16 exactly. */
/* 72.36% park note kept below:
   gcc's loop.c hoists `li s3,1` for the flag store into a callee-saved register,
   so the frame is 0x28 instead of 0x20 and the g_BattleDisplayState load lands after
   the sh instead of before the lhu. */
void BattleApplyCommandCellFlags(void) {
    s32 i;

    if (g_BattleCommandCellFlags & 7) {
        for (i = 0; i < 3; i++) {
            if (BattleMaskHasSlotBit(g_BattleCommandCellFlags, i) != 0) {
                g_BattleActorCountdownState[i] = 0;
                g_BattleSlotCountdownTimers[i] = g_BattleSlotCountdownTimers[i - 0xB];
                g_BattleDisplayState->slotMarks[i] = 1;
            }
        }
    }
    g_BattleCommandCellFlags = 0;
}

void BattleResetActorCommandSlots(void) {
    u8 *pBuf;
    u8 *p;
    u8 *pEnd;
    s32 i;
    s32 j;

    for (i = 3; i < 0xB; i++) {
        if (BattleMaskHasSlotBit(g_BattlePendingSlotMask, i) != 0) {
            p = pBuf;
            pEnd = p + 0x100;
            do {
                *p++ = 0;
            } while (p < pEnd);
            for (j = 0x8B8; j >= 0; j -= 0x48) {
                g_BattleCommandSlotIds[j] = 0xFF;
            }
            g_BattleCommandArgs = 4;
            g_BattleCommandTiles = 0x17;
            BattleResetActorStatDisplay(i);
            func_80071B94(1);
        }
    }
}

// 81.43% under 2.6.0 (356 bytes against retail's 332, 89 vs 83 insns; round 425
// re-measured it, round 534 re-measured the same body unchanged). ROTATED_ENTRY and
// CLOSED: see lever g-rotated-entry-j-to-bottom-test (round 398). Retail inverts the
// loop with an entry jump - the preheader evaluates the state byte, then `j
// .L800724CC` with `ori a3,zero,0xB` in the delay slot - so ONE compare (bne v0,t0)
// at the bottom is shared by the entry and the back edge. gcc 2.6.0 duplicates the
// exit test inline instead (`li v0,1` + `beq v0,t0 -> found`), which (a) costs the
// extra constant, (b) makes the found handler a branch target and so costs it a fresh
// `li v0,0xB` and a `nop` in the wrap-branch delay slot where retail reuses a3 and
// the loop's `addiu a1,a1,1`. That is the whole 6-insn gap. cc1_probe.sh measured
// while, for, do-while, guarded-do-while and goto-check shapes under 2.6.0, 2.7.2 and
// 2.7.2-cdk: every one emits [preheader: eval; beq -> exit][body][eval; bne -> body]
// and never retail's [preheader: eval; j bottom-test]. The threading needs a compiler
// pass none of the three installed has (2.8+?); worth re-probing if a 2.8.x preset is
// added. Everything below the entry is retail's: both call sites (func_80071B94(0) on
// the wrapped-out path and after the scan, BattleResetActorCommandSlots on the
// non-zero-mask arm, the if/else chain with the reset arm last), the charIndex arm and
// every load/store shape. Folded since the round-411 park (77.55 -> 81.43): a `u8
// targetSlot` local for the actor id in the condition removes the found handler's
// D_800D2DD8[i] reload, and the embedded assignment `(*pCurrent = i + 1)` removes its
// *pCurrent reload (`andi v1,v1,0xff` reuses the stored value, as retail does). Also
// tried and worse: `i++; if (i == 0xB) i = 0; *pCurrent = i;` for the tail (79.51,
// 352 bytes), the old post-loop fixup form (77.55), -G0 / 2.7.2 / cdk presets.
// ROUND 630: 84.57% / 340 bytes / 85 insns (was 81.43 / 356 / 89 with 'u8 targetSlot').
// ROUND 644 re-measured this body unchanged at 84.57% / 340 bytes / 85 insns (retail 332/83)
// and re-tried the entry rotation under this unit's 2.6.0 preset. Measured:
//   while form (this body)                        84.57% / 340 bytes / 85 insns
//   guarded do-while (preheader if + do-while)     84.57% / 340 / 85 - gcc folds it back to the while form
//   for (i = *pCurrent; cond; i++)                 83.36% / 332 / 83 = retail's EXACT byte and insn count.
//     The for-increment lands in the cursor check's delay slot and needs no -1/+1
//     pair, so its two surplus instructions are exactly retail's compensation pair.
//     Its whole residual is the duplicated entry test plus a register rotation
//     (i -> a0 where retail has a1, targetSlot -> a1 where retail has v1, the
//     constant 1 -> v1 where retail has t0). Prefer it as a base if the entry
//     test is ever closed.
//   goto-test (goto test; scan: ...; test: if (cond) goto scan;)  80.66% / 304 / 76:
//     it DOES emit retail's rotated entry (j test) but gcc then puts the whole
//     condition inside the shared block (lbu D[i]; lbu state[v1]) where retail
//     evaluates it on BOTH edges and the shared block is only nop; bne v0,t0, so
//     the goto form comes out 7 insns short.
// The residual is therefore the cross-jump of the two exit tests: retail evaluates
// state(D[i]) in the preheader and at the body tail and shares the single
// 'bne v0,t0'; 2.6.0 duplicates the test into the preheader instead. Six source
// shapes now reproduce the duplicated form ('i++' in the body, in the for header,
// as a for-init, guarded do-while, goto-test, post-loop fixup), which is why this
// is parked rather than re-tried. Everything else in both bodies is retail's.
// ROUND 6xx: re-measured live at 84.57% / 340 bytes / 85 insns; nothing new (retail hoists the 1 and 0xB test constants to before the else arm and SHARES one test between the entry j and the back edge, which no 2.6.0 body shape reproduces).
// PARK LANE 674: re-measured live at 84.57% / 340 bytes / 85 insns against retail's 332 bytes / 83 insns (two instructions over). NEW this lane, a control-graph reading the older notes did not record: retail's FOUND path does not exit - after the two stores it ends with 'bne v0,a3,.L80072498' plus 'i++' in the delay slot, i.e. it RE-ENTERS the loop body (.L80072498 is the body, not the shared test at .L800724CC), so the source has an outer construct whose back edge lands on the body (a do-while whose body is the scan), and the found path's '-1/+1' pair that no 2.6.0 body emits is the compensation for the 'i++' the delay slot already did. NEW shape tried from that reading: 'for (;;) { if (state[D[i]] == 1) { stores; if (*pCur == 0xB) { *pCur = 0; break; } } i++; clamp; if (i == *pCur) break; }' = 74.27% / 376 bytes / 94 insns - gcc duplicates the two-load exit test instead of sharing it (same wall as the six shapes already listed) AND frees no register for the 0xB constant. Six earlier shapes plus this one reproduce the duplicated entry test.
// PARK LANE 715: re-measured live at 84.57% / 340 bytes / 85 insns (the while body below is still the best). NEW shape tried this lane, from the lever's 'two evaluations cross-jumped onto one branch' reading: the goto-test form with the condition HOISTED into a `u8 state` local assigned at BOTH edges (`state = g_BattleActorCountdownState[targetSlot = D_800D2DD8[i]]; goto test; scan: i++; wrap; cursor check; state = ...; test: if (state != 1) goto scan;`) = 77.29% / 312 bytes / 78 insns, FIVE short: the local still does not produce a second evaluation at the shared test, so cc1 keeps one copy and the goto buys only the `j`. The wall stands.
// PARK LANE 735: re-measured the while body live at 84.57% / 340 bytes / 85 insns (retail 332 / 83), unchanged. ONE new shape measured, the only one the notes' list left: the guarded do-while with the two condition SITES spelled differently so cse cannot fold it back to the while form - `if (g_BattleActorCountdownState[targetSlot = D_800D2DD8[i]] != 1) { do { i++; wrap; cursor check; targetSlot = D_800D2DD8[i]; } while (g_BattleActorCountdownState[targetSlot] != 1); }` = 84.57% / 340 / 85, BYTE-IDENTICAL to the while body: the entry test comes out as its own duplicated `li v0,1 / beq` again, so the difference from retail is not the fold (retail keeps both evaluations too) but that retail's entry compare is THREADED into the bottom one (`j .L800724CC` from the preheader, whose block holds only `nop; bne v0,t0`), i.e. jump.c's cross-jump of two identical compares with different targets. No source spelling reaches it: the goto forms emit the `j` but move the evaluation into the shared block, the two-site forms keep the evaluation split but duplicate the compare. The wall stands; the while body below stays the best.
// ROUND 769 (park lane): re-measured live at 84.57% / 340 bytes / 85 insns against retail's 332 / 83; the residual is exactly what rounds 644/735 recorded (preheader duplicates the exit test as 'li v0,1 / beq v1,v0', the 1 and 0xB constants stay in v0/v1 where retail holds t0/a3, and the loop registers are rotated i -> a0 against retail's a1), and the 674 note's 'the found path re-enters the body' reading is the shared latch, not an outer loop: '*pCurrent = i + 1' is stored immediately before the re-entry, so the body's cursor check matches on the next block and exits. Shape list stays closed; the wall is jump.c cross-jump of the two exit tests.
/*
// PARK_LIVE: 84.57% 340 bytes / 85 insns, retail 332/83
void func_800723E0(void) {
    u8 *pCurrent;
    s32 targetSlot;
    s32 i;

    if (g_BattlePendingSlotMask == 0) {
        if (g_BattlePendingCharIndex != 0) {
            g_BattleCommandQueue->actorIndex = g_BattlePendingCharIndex;
            D_800D2DE3[g_BattlePendingCharIndex] = 1;
            D_800D2E04[g_BattlePendingCharIndex] = 0;
            g_BattlePendingCharIndex = 0;
        } else {
            g_BattleCommandQueue->actorIndex = 0;
            pCurrent = g_BattleTargetScan;
            i = *pCurrent;
            while (g_BattleActorCountdownState[targetSlot = D_800D2DD8[i]] != 1) {
                i++;
                if (i == 0xB) {
                    i = 0;
                }
                if (i == *pCurrent) {
                    func_80071B94(0);
                    return;
                }
            }
            g_BattleCommandQueue->actorIndex = targetSlot + 1;
            if ((*pCurrent = i + 1) == 0xB) {
                *pCurrent = 0;
            }
        }
        func_80071B94(0);
    } else {
        BattleResetActorCommandSlots();
    }
}*/
INCLUDE_ASM("asm/battle/nonmatchings/main/misc1", func_800723E0);









// 93.02% under 2.6.0 (904 bytes against retail's 908, 226 vs 227 insns; round 534
// re-measured this body and reproduced the round-425 number). Control flow, both loops
// and every load/store shape are retail's. The declaration this body needs is the
// `extern volatile u16 g_BattleStateFlags;` at line 208: retail RELOADS the global for
// the 0x7F8 test, again for the 0x7 test and once more as the loop-3 `mask`, and the
// non-volatile global is cse'd into one load (that body is 91.63% / 892 bytes). The
// other user of the global in this unit is BattleRunScene (line ~377, one load); it was
// re-diffed with the volatile declaration in place and stays 99.98% / 1944 bytes, the
// same 6-line residual it has without it, so the change costs nothing there.
// RESIDUAL 1, the whole 4-byte gap - ONE callee-saved register. Retail keeps SEVEN
// (s0-s6, 0x30 frame, saves ra+s0..s6): s1 = i, s2 = i*0x170, s3 = (i-3)*0x1C, s4 = i-3,
// s5 = a walking pointer to D_800C3D1B (+4 per iteration), s6 = 0xFF. We keep six, all
// one register lower, and the prologue/epilogue are 2 instructions short. Retail's
// extra register is the `j = i - 3` biv: it spells the loop-2 enabled test and the
// countdown store through the SHIFTED bases (D_800D2DCF[j] and D_800D2DE7[j], i.e.
// g_BattleSlotEnabledFlags[i] and g_BattleActorCountdownState[i] three bytes along) and
// walks D_800C3D1B with a pointer. Our i-based bases fold the 3 into the address
// (`3(at)`) and need no j biv - same linked bytes (folded by diff_func), one objdiff
// point and one register. Measuring that respelling means writing
// `g_BattleSlotEnabledFlags[j + 3]` with a `j = i - 3` local, which is not the natural
// spelling of these arrays; not tried yet.
// RESIDUAL 2, one instruction: `mask = g_BattleStateFlags` is a volatile read, so cc1
// emits `lhu v0 / andi s2,v0,0xffff` where retail loads straight into the variable's
// register (`lui s2,%hi / lhu s2,%lo`). Spelling it `mask = *(u16 *)&g_BattleStateFlags;`
// to cast the volatile away gives retail's bare load - MEASURED 92.27% / 900 bytes / 225
// insns, i.e. the register hand-out it buys back costs more than the instruction it
// saves, so the volatile read is the better half.
// Tried and worse: `u8 slot = i;` at the top of the loop body (slot lands in a1,
// 90.13%), s32/u16 `mask` (s32/LONG reproduces retail's bare `bnez s2`), a u8 loop
// counter (gcc emits sltu plus an andi per iteration - wrong), three if/else arm
// orderings (retail's order is the best one and is what the body below uses). A 4 minute
// permuter run from an earlier body (base 2434 -> best 1584) only found bodies that hoist
// `BattleSlotBitMask(i)` out of the branches - a call retail does not make on the
// continue paths, so wrong code.
// ROUND 544: 93.84% at retail's EXACT size (908 bytes / 227 insns, s0-s6 + ra, 0x30 frame). Both previous residuals are CLOSED: (a) the 7th callee-saved register is the u8 `slot` local live across the BattleMaskHasSlotBit call - `slot = i;` after the enabled test + both arms and the merged |= call passing `slot`; (b) the volatile mask read is gone (`mask = *(u16 *)&g_BattleStateFlags;`). The only residual left is a TWO-WAY CALLEE-SAVED TIE between slot and i for s0/s1 (retail slot=s0, i=s1; ours the mirror) and its consequence: gcc keeps `slot` as an untruncated SI copy (`move s0,s1`) and re-derives `andi a1/a0,s0,0xff` at each use where retail truncates once (`andi s0,s1,0xff`) and reuses it with `move a0/a1,s0`. Range folding: cc1 knows i is 3..10 so `(u8)i` needs no truncation - that is why the QI pseudo cannot be reached by casting. PROBED: declaring `u8 slot` first/last makes no difference (byte-identical); a 3-minute permuter run (base 1655) returned only a DEAD `if (g_BattleSlotEntries) {A} else {A}` around the loop-3 `mask &= BattleSlotBitMaskInverted(i);`, which flips the tie (s0=slot, s1=i, 94.68% / 908 / 227, 66 differing lines against this body's 126) - an allocator nudge, not shippable source; a realistic spelling with the same effect was not found. Note D_800D2DCF/D_800D2DE7 are spelled through the typed array with a `3(at)` addend (same linked bytes). Residue: 126 differing lines, all register renames except the andi/move placement.
// ROUND 630: re-measured on the live unit: 93.84% / 908 bytes / 227 insns = retail's exact size and count, 126 differing lines, all register names. The s0/s1 tie is between `i` (retail s1, ours s0) and the loop-1 i*0x170 biv (retail s0, ours s1); retail's loop 2 then reuses s0 for the u8 `slot` copy while ours has to use s1. Nothing new swept this round.
// ROUND 652: 94.46% / 908 bytes / 227 insns (retail's exact size), 80 differing lines, from
// a SOURCE change: the LAST loop's counter is its own variable (`j`), not the shared `i`.
// Retail keeps the loop counter in s1 in ALL FOUR loops and the biv/narrow copy in s0; so
// the residual is one global s0/s1 swap. Splitting the tail counter demotes that loop's
// counter allocno and buys 46 differing lines (93.84 -> 94.46). The split is semantically
// identical (the tail loop starts from 0 and runs to 0xB either way), so this is a spelling
// the allocator likes rather than proof about the original text. Splitting the SECOND loop's
// counter as well is WORSE - MEASURED 93.20% / 908 / 227, 168 differing lines - so only the
// tail loop wants its own counter. The 80 remaining lines are register renames, the `3(at)`
// addend spellings noted above, and the move/andi placement round 544 records; instruction
// order, size and the saved set are retail's. Below the 99% permuter exception, and round
// 544's run only produced a dead-code arm.
// PARK LANE: re-measured live at 94.46% / 908 bytes / 227 insns (retail exact) / 80 differing lines. The residual is ONE mirrored callee-saved pair (retail: i/j counter in s1, the QI slot copy and each loop's j*0x170 biv in s0; ours the mirror) plus its consequence in the QI slot: retail truncates once (andi s0,s1,0xff) and moves the value into a0/a1 at each call, ours keeps slot as an untruncated SI copy (move s0,s1) and re-derives andi a1/a0,s0,0xff per use; loop 3's andi a0,s1,0xff therefore lands in the bnez delay slot in retail and in the jal slot here. NEW this lane and byte-identical to the parked body: the loop-3 test as a nested if instead of '&&' (blocks split, same 80 lines), confirming loop 3 is not a block-shape question.
// PARK LANE 674: re-measured live: 94.46% / 908 bytes / 227 insns (retail's exact size and count), 80 differing lines. Remaining residual is ONE mirrored callee-saved pair in the TAIL loop only: retail's shared counter is s1 in all four loops (mask loop and tail included) with the tail biv in s0; our tail counter j is its own allocno and wins s0, pushing its biv to s1. NEW this lane: (a) tail loop back to the shared 'i' = 93.84 / 126 lines (confirms round 652's split is worth 46 lines, measured again); (b) 'slot = i;' moved to the top of the loop body, above the enabled test = byte-identical 94.46. The QI slot residual is separate: retail truncates once (andi s0,s1,0xff) and moves it into a0/a1 at each call, ours keeps an SI copy and re-derives andi at each use (cc1's loop range folding, 3..10, removes the QI pseudo).
// PARK LANE 715: re-measured live at 94.46% / 908 bytes / 227 insns = retail's exact size and count, 80 differing lines, i.e. the round-652 split-tail-counter body is still the best. NEW this lane: the tail loop's biv spelled as a WALKING POINTER (`pRow = g_BattleSlotEntries; ... pRow++; ... pRow->unk04`) instead of `g_BattleSlotEntries[j]` = 90.72% / 892 bytes / 223 insns - gcc then shares the pointer with the index's biv and the loop loses four instructions (same class as the round-530 'a symbol base gets a per-MEM addu' measurement: a pointer local folds). So the register tie cannot be flipped by giving the biv more refs that way. Also counted this lane: of the 80 differing lines, 21 are the SECOND-EXCEPTION addend spellings (g_BattleSlotEnabledFlags+3 vs D_800D2DCF, g_BattleActorCountdownState+3 vs D_800D2DE7, g_BattleSlotEntries+4/+164/+136 vs D_800CCD68 / D_800CCE08 / D_800CCDEC) which diff_func folds and the linker resolves identically, so the real residual is the s0/s1 swap in the tail loop plus the mask loop's QI `slot` truncation (ours `move s0,s1` + per-use `andi a1,s0,0xff`, retail `andi s0,s1,0xff` once + `move a1,s0`). Both need the tail counter's allocno to lose s0 to its biv, which round 652 showed the shared `i` does but at the cost of 46 more lines elsewhere.
// PARK LANE 726: re-measured live at 94.46% / 908 bytes / 227 insns (retail's exact size and count), 80 differing lines = the same body rounds 652/674/715 left. Folded addend spellings account for 21 of the 80 (g_BattleSlotEnabledFlags+3, g_BattleActorCountdownState+3, g_BattleSlotEntries+4/+136/+164), so the real residual is unchanged: (a) loop 2's QI slot, retail 'andi s0,s1,0xff' once per arm + 'move a0/a1,s0' at each call, ours 'move s0,s1' + per-use 'andi a1/a0,s0,0xff' with two delay-slot nops; (b) the tail loop's counter/biv mirror (retail j=s1 biv=s0, ours j=s0 biv=s1).
// NEW THIS LANE, both closing an axis: (1) 'slot = i & 0xFF;' at the def is BYTE-IDENTICAL to 'slot = i;' (908/227, the same 80 lines) - cc1 folds the mask away from the loop's 3..10 range, so a hand-written truncation cannot produce retail's andi either (it is the same axis round 694 closed from the cast side: inline '(u8)i' = 92.27% / 900 / 225); (2) the loop-2 result call spelled 'BattleSlotBitMask(i)' instead of '(slot)' = 92.00% / 900 bytes / 225 insns / 232 lines - retail's own 'andi a0,s1,0xff' in that bnez delay slot does look like 'i', but the body it produces is two instructions short and the whole callee-saved map re-rotates, so keep 'slot'. Both reverted; the parked body below is the 94.46% one.
// PARK LANE 746: re-measured live at 94.46% / 908 bytes / 227 insns (retail's exact size and count), 80 differing lines = the round-652 body, unchanged. Four tests this lane, all negative: (1) dropping the `slot` variable so every loop-2 site passes `i` to the u8 parameter DOES reproduce retail's per-arm `andi s0,s1,0xff` placement, but measures 92.27% / 900 bytes / 225 insns - TWO short, because without the QI pseudo the function needs only six callee-saved registers (s6 disappears), so the move-vs-andi residual cannot be paid for by deleting the variable; (2) round 694's inline cast is the same body, same 92.27; (3) try_flags says gcc 2.7.2 -O2 -G8 measures 92.70 on the parked body, so the QI truncation is not a compiler-version question - 2.6.0 is the better of the two; (4) gcc 2.7.2-cdk not applicable (unit is XenoBattle260 and the matched neighbours break). NEW READING of the tail loop: the shared-i body AND the split-j body BOTH put the tail counter in s0 and its 0x170 biv in s1, so the mirror is not decided by which counter variable the source uses - it is the tail loop's own two allocnos. cc1's refs/live key hands s0 to the counter (4 refs: init, slti, the andi arg, addiu) over the biv (init, two addu at, addiu) where retail's hand-out needs the opposite, and the only spelling that would cut the counter's refs (wrapping its argument in a slot variable) adds an instruction retail does not have.
/*
// PARK_LIVE: 94.46% 908 bytes / 227 insns, retail 908/227
void func_8007252C(void) {
    s32 i;
    s32 j;
    s32 mask;
    u8 slot;

    g_BattleStateFlags = 0;
    for (i = 0; i < 3; i++) {
        if (g_BattleSlotEnabledFlags[i] == 0) {
            continue;
        }
        if ((g_BattleSlotEntries[i].flags & 0xC000) != 0) {
            if ((g_BattleSlotEntries[i].flags & 0x8000) != 0) {
                g_BattleSlotEntriesBase[i].flags = 0;
            }
            g_BattleActorCountdownState[i] = 0xFF;
        } else if (D_800C3EB7[i][0] == 0) {
            g_BattleStateFlags |= BattleSlotBitMask(i);
        }
    }
    for (i = 3; i < 0xB; i++) {
        if (g_BattleSlotEnabledFlags[i] == 0) {
            continue;
        }
        slot = i;
        if (g_BattleSlotReleasedFlags[i][0] == 0) {
            if ((g_BattleSlotEntries[i].flags & 0xC000) != 0) {
                if (BattleMaskHasSlotBit(g_BattleActorSlotDoneMask, slot) == 0) {
                    g_BattleSlotEntriesBase[i].flags = 0;
                    g_BattleActorCountdownState[i] = 0xFF;
                    continue;
                }
            } else if (D_800C3EB7[i][0] != 0 || D_800C3D1B[i - 3].unk0 != 0) {
                continue;
            }
        } else if ((g_BattleSlotEntries[i].stateFlags & 0xC000) != 0) {
            if (BattleMaskHasSlotBit(g_BattleActorSlotDoneMask, slot) == 0) {
                g_BattleSlotEntries[i].effectFlags4Pair = 0;
                g_BattleActorCountdownState[i] = 0xFF;
                continue;
            }
        } else if (D_800C3EB7[i][0] != 0 || D_800C3D1B[i - 3].unk0 != 0) {
            continue;
        }
        g_BattleStateFlags |= BattleSlotBitMask(slot);
    }
    if ((g_BattleStateFlags & 0x7F8) == 0) {
        g_BattleExitState = 1;
    }
    if ((g_BattleStateFlags & 0x7) == 0) {
        g_BattleExitState = 0x81;
    }
    if (g_BattleExitState != 0) {
        return;
    }
    mask = *(u16 *)&g_BattleStateFlags;
    for (i = 0; i < 0xB; i++) {
        if (BattleMaskHasSlotBit(mask, i) != 0 && (g_BattleSlotEntries[i].unk04 & 0x1000) != 0) {
            mask &= BattleSlotBitMaskInverted(i);
        }
    }
    if (mask == 0) {
        for (j = 0; j < 0xB; j++) {
            if (BattleMaskHasSlotBit(g_BattleStateFlags, j) != 0 && (g_BattleSlotEntries[j].unk04 & 0x1000) != 0) {
                g_BattleSlotEntries[j].unk04 &= 0xEFFF;
                break;
            }
        }
    }
}*/
INCLUDE_ASM("asm/battle/nonmatchings/main/misc1", func_8007252C);













// Adds every second prim of a run of packages to the current ordering table: each
// package holds one POLY_FT4 per render context, and primStart selects which.
void BattleAddPrimListToOT(POLY_FT4 *pPrim, s32 count, s32 primStart) {
    s32 i;

    for (i = 0; i < count; i++) {
        AddPrim(g_BattleCurOT[0] + 4, &pPrim[i * 2 + primStart]);
    }
}

/* PARKED 95.62% under 2.6.0, 348 bytes against retail's 352 - ONE instruction
   short, so it can never link. Body is otherwise instruction-for-instruction:
   0x30 frame, six saved regs, the in-loop `sll s0,s2,1`, SetShadeTex first, then
   r0/g0, then b0, and the `!= 1` spelling gives retail's out-of-line 0x80/0x80 arm.
   THE RESIDUAL is the loop latch. Retail: `... sb zero,6(v0) / addiu s2,s2,1 /
   slt / bnez / nop`, with a `nop` also in the load-delay slot after `lw
   g_BattlePrimStartIndex`. Ours emits the b0 address chain AFTER the increment, so
   reorg steals `addiu s2,s2,1` into that `lw`'s load-delay slot and `sb zero,6(v1)`
   into the `bnez` slot - two instructions instead of three, hence 4 bytes short.
   The increment is emitted before the b0 store because in this compile `i` dies at
   the loop body's first statement.
   MEASURED DEAD this round: the plain body without the `prim` local - 85.06 with
   `lbu` and 89.10 once the global is a word - because loop.c then strength-reduces
   `i * 2` into a `s0 += 2` biv (`sll v0,s2,1` in the loop test) and the frame drops
   to 0x28; the `prim = i * 2;` body's FIRST STATEMENT is what stops that reduction
   and buys 89.10 -> 95.62. Also dead: `s32` return type (95.62, unchanged, so the
   c-stolen-delay-slot-retail lever does not apply here), a while-loop with `i++`
   as the body's last statement (identical), index written `i * 2 + g` (equivalent,
   89.10 with the biv reduction), gcc 2.7.2 (89.26), cdk (compile fails). The
   permuter's best (3 min, base 531 -> 161) hoists the else arm's `g0 = 0x80` out of
   its arm - wrong code (it overwrites the other arm's g0 = 0), rejected.
   NOTE the eval order that matters: `g_BattlePrimStartIndex` must be typed s32 in
   this file for retail's `lw` (it is read as a byte only by func_80071B94 and
   func_80073538, both still stubs).
*/
// ROUND 442 re-measure: 95.62% / 348 bytes (retail 352), unchanged from the note
//    below - the park compiled clean and the body is still the best known. One
//    instruction SHORT, so it can never link.
//    NEW ATTEMPTS THIS ROUND (all measured, all kept or worse):
//    - volatile b0 store (`*(volatile u8 *)&pPrim[...].b0 = 0;`): 352 bytes, retail's
//      exact size and retail's bnez delay-slot nop, but the sb lands AFTER the slt and
//      the increment is still hoisted into the lw load-delay slot -> 95.17%. So the
//      volatile blocks reorg from sinking the store into the branch slot but does not
//      stop it hoisting `addiu s2,s2,1`.
//    - b0 store indexed with `i * 2` instead of `prim` (keeps i live to the store):
//      89.10% / 344 - as the lever predicts, cc1 strength-reduces i to a doubled biv.
//    CONCLUSION: the residual is *only* reorg moving the loop increment into the
//    `lw g_BattlePrimStartIndex` load-delay slot (cc1's own .s shows the addiu there,
//    before the assembler). Retail keeps both delay slots as nop and the increment
//    after the b0 store. Needs an idiom that stops that one hoist - not found.
// ROUND 455: re-measured on the freshest cc1 .s: 95.62% / 348 bytes / 87 insns
//    against retail's 352 / 88 - ONE instruction short, so it can never link.
//    cc1's own .s (not maspsx) has the latch hoist:
//      lw $2,g_BattlePrimStartIndex / addu $18,$18,1 / addu $2,$16,$2 / ...
//    i.e. reorg inserts the loop increment into the load-delay slot of the last
//    chain's global load, and sinks the b0 sb into the bnez slot.
//    MEASURED DEAD THIS ROUND (each in cc1_probe.sh on this unit's real compiler,
//    then the promising ones in the unit):
//    - `while (i < last) { ...; volatile b0 store; i++; }`: retail's SIZE (352)
//      and retail's bnez-slot nop, but the increment is still in the load slot and
//      the store lands after the slt - the same body the old note measured at
//      95.17, so the volatile buys the branch slot and nothing else.
//    - reading the last chain's global as *(volatile s32 *)&g_BattlePrimStartIndex
//      with a volatile b0 store: byte-identical to the volatile body above (a
//      volatile load still fills its delay slot).
//    - pPrim[g + (i << 1)] for the last store, and the function-scope (i + i):
//      both let loop.c derive the doubled biv (frame 0x28, 6 saved regs) = 89.10.
//    Conclusion: the load-delay-slot hoist is a wall in every spelling whose
//    increment cannot be emitted after the test, so this stays parked.
// ROUND 567 re-measure: un-parked and scored on the real unit: 95.62% / 348 bytes
//    / 87 insns, retail 352 / 88 - unchanged, the park is honest and current.
//    One new spelling, MEASURED DEAD: the b0 store wrapped in a one-iteration
//    block (`do { pPrim[g + prim].b0 = 0; } while (0);`) compiles BYTE-IDENTICALLY
//    (the barrier is folded away with no scheduler in this preset), so the
//    reorg-hoist reading above stands. The remaining diff is exactly two rows:
//    `addiu s2,s2,1` in the last chain's load-delay slot where retail has `nop`,
//    and the b0 `sb` in the `bnez` slot where retail has `nop` + a `sb` before
//    the `slt`.
// ROUND 610 re-measure: 95.62% / 348 bytes / 87 insns, unchanged. PRESET SCREEN
//    OF THIS BODY (first time for this stub): gcc 2.7.2 89.26, 2.7.2-cdk 88.04,
//    2.6.0 -O1 80.93 (loses the sll strength reduction; -O1 does not just turn
//    reorg off), so 2.6.0 -O2 is the right preset and the residual really is the
//    two reorg steals named above.
// ROUND 643 re-measure, NEW NUMBERS: retail is 356 bytes / 89 insns (0x2E48..0x2FAC), NOT the
//    352 this note said in rounds 442-610 - compare sizes against expected/asm before trusting them.
//    Re-measured best body: 95.62% / 348 bytes / 87 insns, unchanged; retail loads v1 and forms the
//    address in v0 (ours mirrors them), everything else is instruction-for-instruction.
//    THE RESIDUAL IS ONE INSTRUCTION, and the volatile spelling pins down exactly which: with
//    '*(volatile u8 *)&pPrim[g + prim].b0 = 0;' the body is 352 bytes / 88 insns and gets retail's
//    sb-before-bnez slot (retail: sb zero,6(v0) / addiu s2,s2,1 / slt / bnez / nop), so the ONLY
//    remaining delta is that reorg still steals the loop increment into the last chain's
//    'lw vN,g_BattlePrimStartIndex' load-delay slot. Retail's 'nop' there is maspsx's load-hazard
//    nop, i.e. retail's RTL had the load-use (addu v1,s0,v1) immediately after the lw; ours has the
//    free addiu in that slot instead, so no nop is needed and the body is 4 bytes short. A body that
//    keeps the increment out of that slot + the volatile store would MATCH this function (both fixes
//    are independent and each is measured); no spelling of the counter found that does it this round:
//    the increment is a free addiu with i dead after 'prim = i * 2', and moving it after the store
//    needs a use of i there, which strength-reduces the loop (see next).
//    MEASURED THIS ROUND: last store written 'pPrim[g + i * 2].b0' (with 'prim = i * 2' still at the
//    body top for the other stores, so the shape is semantically the same body): 88.36% / 348 /
//    87 - loop.c re-derives the doubled biv (addiu s0,s0,2, slt v0,s0,v0, frame 0x28), so 'prim' is
//    load-bearing at EVERY store and the counter cannot be made live in the latch from source.
//    Earlier rounds already measured dead: while-loop with i++ last (identical), s32 return, i*2+g
//    indexes, gcc 2.7.2 (89.26), cdk, 3-min permuter (its win was wrong code).
// ROUND 663 re-measure, and the last slot lever is now closed by name: un-parked and scored
//    95.62% / 348 bytes / 87 insns against retail's 356 / 89 - the park is honest and current, the
//    increment still in the last chain's 'lw g_BattlePrimStartIndex' load-delay slot and the b0 'sb'
//    in the 'bnez' slot. Levers c-a-volatile-store-blocks-the-branch-slot-only,
//    c-a-volatile-global-read-does-not-stop-the-latch-hoist and g-source-local-holding-the-doubled-index
//    between them already carry every measurement of this body (volatile store 95.17 / 352, volatile
//    load identical, while-loop identical, do{...}while(0) identical, inline i*2 88.36/89.10, s32
//    return identical, 2.7.2 89.26, cdk 88.04, -O1 80.93, 3-min permuter's win was wrong code), so
//    this round added no spelling: reorg fills a load-delay slot from a forward scan of the whole
//    block and only a reorder of the latch could stop it, which no source shape reaches (a use of the
//    counter in the last store's address is what strength-reduces the loop). PARK, do not re-brief.
// ROUND 689 re-measure: 95.62% / 348 bytes / 87 insns against retail's 356 / 89 (expected/asm header) - TWO instructions short, not one: retail keeps a nop in BOTH the last chain's 'lw g_BattlePrimStartIndex' load-delay slot and the 'bnez' slot, and this body fills both (addiu s2,s2,1 / sb zero,6). One mechanism produces both rows, as the reorg.c steal model predicts: reorg may steal a later block insn into a non-jump delay slot only when nothing between the load and it mentions the loaded register, so the loop increment is eligible here and its removal from the block tail is what makes the b0 'sb' the 'bnez' slot candidate. A spelling that blocks the steal must reference the loop counter between the load and the increment, and every such spelling is the strength-reduction family already measured dead (inline i*2 88.36, i*2+g 89.10, prim = i + i for the last store subsumed by those). No new spelling tried this round; note stays honest.
// ROUND 710: the pre-increment loop shape ('i = first; if (i < last) { do { ... } while (++i < last); }')
// is BYTE-IDENTICAL to the for-loop body below (95.62% / 348 bytes / 87 insns), so the loop SPELLING does
// not decide where the increment lands - both reorg steals stand whatever the counter's shape.
// ROUND 730 re-measure: 95.62% / 348 bytes / 87 insns against retail's 356 / 89 (expected/asm header),
//    unchanged from rounds 643-710. NEW DATAPOINT: gcc 2.6.0 -O3 -G8 -mcpu=3000 (try_flags.sh --opt -O3)
//    scores the SAME 95.62, so the optimisation level does not decide the tail either.
//    NEW OBSERVATION, and it narrows the cause: in the compiled body the THIRD chain holds the loaded base
//    in v0 and the shifted temp in v1, while retail holds the base in v1 and the temp in v0 - same for the
//    two arms. reorg runs LAST and is deterministic, so identical pre-reorg RTL cannot produce different
//    register allocation OR different slot filling: the pre-reorg stream itself differs, and the only place
//    it can differ without changing any non-slot instruction is the position of the loop increment, which
//    is what moves it into the third chain's 'lw g_BattlePrimStartIndex' load-delay slot (retail keeps the
//    maspsx load-hazard nop there, and its 'bnez' slot nop follows because the b0 'sb' is then not adjacent
//    to the 'slt'). Blocking the steal needs a use of the counter between that load and the increment, and
//    every such spelling is the strength-reduction family already measured dead (inline i*2 88.36,
//    i*2+g 89.10, while-loop/do-while/pre-increment identical, volatile store 95.17 / 352, volatile load
//    identical, 2.7.2 89.26, cdk 88.04, -O1 80.93, -O3 95.62, 3-min permuter's win was wrong code).
//    The frame matches exactly: .frame $sp,48, vars=0, regs=7, args=16, so the prologue is not the delta.
/*
// PARK_LIVE: 95.62% 348 bytes / 87 insns, retail 356/89
void func_80072938(POLY_FT4 *pPrim, s32 first, s32 last, s32 mode) {
    s32 i;
    s32 prim;

    for (i = first; i < last; i++) {
        prim = i * 2;
        SetShadeTex(&pPrim[g_BattlePrimStartIndex + prim], 0);
        if ((mode & 0xFF) != 1) {
            pPrim[g_BattlePrimStartIndex + prim].r0 = 0x80;
            pPrim[g_BattlePrimStartIndex + prim].g0 = 0;
        } else {
            pPrim[g_BattlePrimStartIndex + prim].r0 = 0x80;
            pPrim[g_BattlePrimStartIndex + prim].g0 = 0x80;
        }
        pPrim[g_BattlePrimStartIndex + prim].b0 = 0;
    }
}*/
INCLUDE_ASM("asm/battle/nonmatchings/main/misc1", func_80072938);










void BattleRenderActorSplitDigitPanel(s32 slot, u8 arg1) {
    s32 first;
    s32 i;
    s32 xIndex;

    first = g_BattleDisplayState->statSpriteCount[slot];
    for (i = 0; i < 3; i++) {
        if (g_BattleSlotDigitSpriteIds[i] != 0xFF) {
            g_BattleDisplayState->statSpriteCount[slot] += BattleDrawSpritePackage(
                g_BattleSlotDigitSpriteIds[i] + BATTLE_DIGIT_SPRITE_BASE,
                (s32)(g_BattleGraphicsWork + (slot * 3200 + 0x3A88)) + g_BattleDisplayState->statSpriteCount[slot] * 80,
                (s16)(g_BattleSlotDigitXOffsets[slot * 24 + i] + g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot]),
                0x10);
        }
    }
    // The glyph after '9' separates the two groups.
    g_BattleDisplayState->statSpriteCount[slot] += BattleDrawSpritePackage(
        BATTLE_DIGIT_SPRITE_BASE + 10,
        (s32)(g_BattleGraphicsWork + (slot * 3200 + 0x3A88)) + g_BattleDisplayState->statSpriteCount[slot] * 80,
        (s16)(g_BattleSlotDigitXOffsets[slot * 24 + 3] + g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot]),
        0x10);
    // Unused scene sprite entries do not consume an x offset.
    for (i = 4, xIndex = 4; i < 7; i++) {
        if (g_BattleSceneResources[i] != 0xFF) {
            g_BattleDisplayState->statSpriteCount[slot] += BattleDrawSpritePackage(
                g_BattleSceneResources[i] + BATTLE_DIGIT_SPRITE_BASE,
                (s32)(g_BattleGraphicsWork + (slot * 3200 + 0x3A88)) + g_BattleDisplayState->statSpriteCount[slot] * 80,
                (s16)(g_BattleSlotDigitXOffsets[slot * 24 + xIndex] + g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot]),
                0x10);
            xIndex++;
        }
    }
    if (arg1 != 0) {
        func_80072938((POLY_FT4 *)(g_BattleGraphicsWork + (slot * 3200 + 0x3A88)), first,
                      g_BattleDisplayState->statSpriteCount[slot], arg1);
    }
}
void BattleRenderActorStatDigits(s32 slot, u8 arg1) {
    s32 first;
    s32 i;

    first = g_BattleDisplayState->statSpriteCount[slot];
    for (i = 0; i < 5; i++) {
        if (g_BattleStatDigitSpriteIds[i] != 0xFF) {
            g_BattleDisplayState->statSpriteCount[slot] += BattleDrawSpritePackage(
                g_BattleStatDigitSpriteIds[i] + 0x67,
                (s32)(g_BattleGraphicsWork + (slot * 3200 + 0x3A88)) + g_BattleDisplayState->statSpriteCount[slot] * 80,
                (s16)(g_BattleStatDigitXOffsets[slot * 24 + i] + g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot]),
                0x10);
        }
    }
    if (arg1 != 0) {
        func_80072938((POLY_FT4 *)(g_BattleGraphicsWork + (slot * 3200 + 0x3A88)), first,
                      g_BattleDisplayState->statSpriteCount[slot], arg1);
    }
}
// 86.50% under 2.6.0 (1036 bytes / 259 insns against retail's 1096 / 274).
//
// ROUND 634: the parked body below is ROW-major (per quantity: hp /100 then
// /10, maxHp /100 then /10, then scaled /10000,/1000,/100,/10), and that is right:
// it reproduces retail's eight mults in retail's order and puts `result` in t9
// like retail. The old COLUMN-major body (matching, maxHp, scaled per column) is
// what retail's *stores* look like, and it is why the note below was stuck at 80:
// column-major emits the mults as hp/100, maxHp/100, scaled/10000, hp/10, ... which
// never matches retail.
//
// THE RESIDUAL IS STORE DELETION, and it is not a spellable difference yet:
// retail keeps EIGHT mid-chain stores (sh D_800D2D38 x2 = hp%100 and hp units,
// sh D_800D2FE0 x2, sw D_800D3018 x4), while 2.6.0's cse deletes every store to a
// global that is followed by another store to the same global with no load between:
// row-major leaves 3 of the 8 (12 bytes), column-major leaves 7 of 8 but breaks the
// mult order. Measurements: row-major 259 insns / 1036 bytes, 86.50%; column-major
// 271 / 1084, 80.04%; all three globals declared volatile keeps the stores (268
// insns) but drops the frame to 0 and every callee-saved register, 70.64%.
//
// Also open: retail holds 0x51EB851F in s0 and 0x66666667 in s1 (formed on both
// edges before the first /100, live to the last division) and 0xFF in s2, a 0x10
// frame saving three registers; row-major gets 0x51EB851F into t7 and 0x66666667
// into s0, a 0x8 frame saving one. The remaining ~10 instructions of the 15-insn
// gap are the sll/sra sign-extension pairs retail re-forms around each digit before
// the sb block.
//
// Preset re-screened this round and confirmed: gcc-2.7.2-cdk gives 50.30 for this
// function and drops already-matched neighbours (BattleRunScene 91.56,
// BattleRenderActorStatDigits 74.90), so the unit stays 2.6.0.
//
// ROUND 667 re-measured 86.50% / 1036 bytes / 259 insns on the row-major body and
// priced the whole 15-insn gap: retail keeps 8 mid-chain digit stores (2 to
// D_800D2D38, 2 to D_800D2FE0, 4 to D_800D3018) where this body keeps 3, and each
// store is 2 insns (lui $at + sh/sw), so 5 x 2 = 10; the other 4 are the s1/s2
// save/restore pair retail holds the two division magics in, plus one. Tried and
// measured DEAD this round: reading the global back for the second digit's
// division and remainder (`hpDigit1 = (s16)D_800D2D38 / 10;`) is BYTE-IDENTICAL
// (259 insns / 1036 bytes), so store-to-load forwarding folds the read and cse
// still removes the earlier store - the residual is not the read-back shape.
//
// OLD NOTE (80.04% column-major body): retail saves THREE callee-saved registers
// (s0 = 0x51EB851F, s1 = 0x66666667, s2 = 0xFF, each formed once and live to the
// end). The 7 stores at the top, the 11 digit-array stores, the five-step scale
// division, both ratio ladders (one shared result = 2 arm) and the three
// zero-suppression loops are exact. Two measured constraints on the digit chains:
// hp/maxHp are s16 (a signed /100 and /10 with sll/sra pairs), the scaled value is
// s32; the remainder must be written as value = value - digit * 10, with % gcc
// keeps the untruncated quotient and drops the sll/sra pair. Tried: pointer-biv
// loops, a do-while over pointers, chains one after another (1028 bytes),
// column-major vs row-major, volatile globals, the mid-chain [2]/[3] stores moved
// into the final sb block.
//
// ROUND 676: 90.49% / 1100 bytes / 275 insns against retail's 1096 / 274 (best ever for this function; the old row-major park was 86.50 / 1036 / 259).
// THE STORE DELETION IS CLOSED: declaring the FIRST store of each digit pair as a VOLATILE CAST lvalue ('*(volatile u16 *)&D_800D2D38 = value;', the LAST store of each group plain, per the round-676 volatile-store lever) keeps ALL EIGHT mid-chain stores (sh 2D38 x2, sh 2FE0 x2, sw 3018 x4 - grep the .s; cse deletes 5 of them without it, which is what the 86.50 body lost). cc1_probe on a stripped chain proved the mechanism: plain pair = 1 store, volatile-cast pair = 2 stores with no reload, read-back pair = 2 stores PLUS 2 reloads (retail has none), pointer store = 1, __asm__ alias = 2.
// Measured this round and DEAD: all EIGHT stores volatile-cast (keeps the stores but 77.24% / 1068 / 267, frame 0, no callee-saved at all - the volatile lvalues wreck the allocator, which is why the 'last store plain' half of the lever matters).
// THE RESIDUAL NOW: +1 instruction / +4 bytes. Retail holds 0x51EB851F in s0, 0x66666667 in s1 and 0xFF in s2 (a 0x10 frame saving three), formed on both edges of the ratio ladder's branches; this body keeps them in caller-saved t-registers and the frame stays smaller. Also open: retail re-forms the sll/sra sign-extension pair around each digit before the sb block.
// Preset re-screened: cdk 50.30, 2.7.2 drops matched neighbours, so the unit stays 2.6.0.
// ROUND 696: 91.62% / 1104 bytes / 276 insns against retail 1096 / 274 (+2 = the two copy moves). Best body.
// The 0xFF of the three zero-suppression loops must be a LITERAL in each loop (no 'u8 blank' local): that alone took it from 90.49 / 1100 / 275 to 91.62, because cse then hoists ONE copy into s2 for the first loop and re-forms 0xFF in a1 for the other two, exactly as retail does.
// Measured dead on the same body: 'u8 blank = 0xFF' assigned before the sb block = 90.49 / 1100 / 275; assigned at the top = 89.55 / 1100 / 275 (materialisation moves to the prologue).
// RESIDUAL: retail keeps 0x51EB851F in s0, 0x66666667 in s1, 0xFF in s2 and the shade mode in t9; this body keeps the mode in s1, so local_alloc only has s0 for the 0x66666667 magic and 0x51EB851F falls to t7 (re-formed twice, plus one 'move'). Read off a -da -dl -dg dump of this cc1 (build/src/battle/main/misc1.c.i.lreg/.greg): the mode is global allocno 89, 6 refs over 209 insns = 0.057, 21st of 22 in the hand-out and the 0xFF allocno 22nd, yet the mode still takes s1; the two magics are block-17 locals (172: 4 refs / 98 insns) that get s0/s1 only when global_alloc leaves them free. Demoting the mode below the 0xFF allocno needs its quotient at ~3 refs (0.014) or a live range it does not have, and both are pinned by retail's own stream. Preset re-screened earlier: cdk 50.30, 2.7.2 drops matched neighbours, so the unit stays 2.6.0.
// ROUND 710: writing the two volatile mid-chain stores as EMBEDDED ASSIGNMENTS
// ('*(volatile u16 *)&D_800D2D38 = value = value - hpDigit0 * 100;', likewise D_800D2FE0) is BYTE-IDENTICAL
// to the body below (91.62% / 1104 / 276) - the two 'move t8' copies that make the body 2 insns long survive
// it, so they are not a statement-shape question.
// ROUND 719 (redo lane): the body below re-measured at 91.62% / 1104 bytes / 276 insns against retail 1096 / 274, so the round-696 number is live, not stale, and the volatile-cast store spelling is still the best one.
// NEW MEASURED FACTS: both compiles emit the EIGHT mid-chain stores in almost retail order - 2D38, 2FE0, then retail has 2D38, 3018, 3018, 3018, 2FE0, 3018 while this body has 3018, 3018, 2D38, 3018, 2FE0, 3018; only the SECOND 2D38 store floated three slots late, so the residual is placement plus the two copies, not a missing store.
// THE TWO EXTRA INSTRUCTIONS: all FOUR s16 remainders (2D38 x2, 2FE0 x2) share ONE register here (t8, and both lhu loads land in t8 too), so each chain needs a copy into it - that is the move t8,a1 and move t8,a2. Retail keeps the chains in two registers (a0 for 2D38, t2 for 2FE0) whose live ranges overlap because retail hoists the second lhu above the first chain's last store. Getting two registers means making the two chains live at once, which the allocator refuses at this density.
// DEAD THIS ROUND: a scheduling barrier (empty do-while) after each of the three chains - byte-identical, 91.62 / 1104 / 276.
// Read off -da -dl -dg in round 696: the mode is global allocno 89 with the lowest density in the function, the two magic constants are block-17 locals that only get s0/s1 when global_alloc leaves them free, and this body's mode takes s1 anyway, which is what pushes 0x51EB851F into t7.
// ROUND 728 (redo lane): re-measured live at 91.62% / 1104 bytes / 276 insns against retail 1096 / 274; the round-696 number is current.
// NEW MECHANISM, proven in isolation with cc1_probe.sh on this unit's own cc1: the +2 instructions are the price of volatile, not an allocator tie. The intermediate store to each s16 display global is DEAD with this compiler and no non-volatile spelling keeps it - a plain pair ('D_A = v; ... D_A = v2;'), the same pair through a pointer local, and the read-back pair all compile to ONE store (probe: 'subu $4,$4,$3 / sh $4,D_A' only). A volatile HImode store DOES keep both, but expand/store forces the value into a fresh HImode pseudo, so each volatile store of a still-live s16 emits an extra 'move' - that is exactly our 'move $24,$5 / sh $24,D_800D2D38' and 'move $24,$6 / sh $24,D_800D2FE0'. Both remaining differences therefore come from the same cause: retail has 8 stores and ZERO copies, i.e. retail's mid-chain stores were not deletable at all, which no source shape reproduces here. The u16 vs s16 cast of the volatile store is BYTE-IDENTICAL (measured this round), so the cast is not a knob.
// MEASURED DEAD THIS ROUND: 'D_... = v; do { } while (0);' (a block barrier in place of volatile) is 87.03% / 1040 bytes / 260 insns - it loses sixteen instructions (the deleted stores plus the two remaining groups), so the barrier is not an alternative to volatile.
// ROUND 749 (redo lane): re-measured live at 91.62% / 1104 bytes / 276 insns against retail 1096 / 274 - the round-696 number is current and the volatile-cast store spelling is still the best one.
// NEW MEASURED THIS ROUND (both worse, both useful): giving each s16 chain its OWN remainder variable ('s16 hpRem; hpRem = value - hpDigit0 * 100; *(volatile s16 *)&D_800D2D38 = hpRem; hpDigit1 = hpRem / 10; hpRem = hpRem - hpDigit1 * 10;') moves the shade mode out of s1 into RETAIL'S t9 and drops the frame from 0x10/3 saved to 0x8/2 saved, so the body comes out at retail's EXACT 274 insns / 1096 bytes - but 87.08% / 318 differing lines, because only two callee-saved registers are handed out and 0x51EB851F stays in t7. Doing it for the hp chain ONLY is 91.16% / 1104 / 276 (the copies survive and the mode stays in s1). So the two +1 copies and the s1/t9 role of the mode are ONE trade: every body that removes the copies loses a saved register, and vice versa.
// THE MODE-VS-MAGIC TIE IS NOW NAMED EXACTLY: retail = {s0 0x51EB851F, s1 0x66666667, s2 0xFF, t9 mode}; the best body = {s0 0x66666667, s1 mode, s2 0xFF, t7 0x51EB851F}; the remainder-variable body = {s0 0x66666667, s1 0xFF, t7 0x51EB851F, t9 mode}. Both constants are li'd at the same two sites as retail's, so the def positions already agree and the difference is pure density ranking - read the -dl/-dg numbers (round 696's dump: mode = global allocno 89, 6 refs / 209 insns = 0.057, 21st of 22) before spelling at it again.
// ROUND 769 (park lane): re-measured live at 91.62% / 1104 bytes / 276 insns (retail 1096 / 274); the volatile body below is still the best. NEW MEASURED, and it closes the store-spelling axis for good: the volatile casts are not the only way to keep all 8 mid-chain stores - routing every write through its own distinct C object at the same address ('extern u16 D_800D2D38A __asm__("D_800D2D38")', B and C likewise, reads left on the scalar) keeps all 8 stores with ZERO copies at retail's exact 274 insns / 1096 bytes, but the allocator re-rotates the whole body and it scores 69.94% / 346 differing lines. So the two volatile copies and retail's callee-saved map are one deal (the 749 note's trade), and no store spelling splits them; do not retry the alias.
/*
// PARK_LIVE: 91.62% 1104 bytes / 276 insns, retail 1096/274
s32 func_80072F38(s32 slot, u8 arg1) {
    s16 hp;
    s16 maxHp;
    s32 scaledHp;
    s32 scaledMaxHp;
    s16 value;
    s16 maxValue;
    s32 scaledValue;
    s16 hpDigit0;
    s16 hpDigit1;
    s16 maxHpDigit0;
    s16 maxHpDigit1;
    s32 scaledDigit0;
    s32 scaledDigit1;
    s32 scaledDigit2;
    s32 scaledDigit3;
    s32 result;
    s32 i;

    maxHp = g_BattleSlotEntriesBase[slot].unk02;
    hp = g_BattleSlotEntriesBase[slot].flags;
    scaledHp = g_BattleSlotEntriesBase[slot].scaledHp;
    scaledMaxHp = g_BattleSlotEntriesBase[slot].scaledMaxHp;
    D_800D3330 = maxHp;
    D_800D2FE0 = maxHp;
    D_800D2E58 = hp;
    D_800D2D38 = hp;
    D_800D333C = scaledHp;
    D_800D3018 = scaledHp;
    D_800D3668 = scaledMaxHp;

    // 2 when the slot's value has run well ahead of its maximum, 1 when it is a
    // quarter of the way there, 0 below that; the digit renderers take it as their
    // shade mode.
    result = 0;
    if (arg1 != 0) {
        if (scaledMaxHp / 8 >= scaledHp) {
            result = 2;
        } else if (scaledMaxHp / 4 >= scaledHp) {
            result = 1;
        }
    } else if (maxHp / 8 >= hp) {
        result = 2;
    } else if (maxHp / 4 >= hp) {
        result = 1;
    }

    value = D_800D2D38;
    hpDigit0 = value / 100;
    value = value - hpDigit0 * 100;
    *(volatile s16 *)&D_800D2D38 = value;
    hpDigit1 = value / 10;
    value = value - hpDigit1 * 10;
    D_800D2D38 = value;

    maxValue = D_800D2FE0;
    maxHpDigit0 = maxValue / 100;
    maxValue = maxValue - maxHpDigit0 * 100;
    *(volatile s16 *)&D_800D2FE0 = maxValue;
    maxHpDigit1 = maxValue / 10;
    maxValue = maxValue - maxHpDigit1 * 10;
    D_800D2FE0 = maxValue;

    scaledValue = D_800D3018;
    scaledDigit0 = scaledValue / 10000;
    scaledValue = scaledValue - scaledDigit0 * 10000;
    *(volatile s32 *)&D_800D3018 = scaledValue;
    scaledDigit1 = scaledValue / 1000;
    scaledValue = scaledValue - scaledDigit1 * 1000;
    *(volatile s32 *)&D_800D3018 = scaledValue;
    scaledDigit2 = scaledValue / 100;
    scaledValue = scaledValue - scaledDigit2 * 100;
    *(volatile s32 *)&D_800D3018 = scaledValue;
    scaledDigit3 = scaledValue / 10;
    scaledValue = scaledValue - scaledDigit3 * 10;
    D_800D3018 = scaledValue;

    g_BattleSlotDigitSpriteIds[0] = hpDigit0;
    g_BattleSlotDigitSpriteIds[1] = hpDigit1;
    g_BattleSceneResources[4] = maxHpDigit0;
    g_BattleSceneResources[5] = maxHpDigit1;
    g_BattleStatDigitSpriteIds[0] = scaledDigit0;
    g_BattleStatDigitSpriteIds[1] = scaledDigit1;
    g_BattleStatDigitSpriteIds[2] = scaledDigit2;
    g_BattleStatDigitSpriteIds[3] = scaledDigit3;
    g_BattleSlotDigitSpriteIds[2] = *(u8 *)&D_800D2D38;
    g_BattleSceneResources[6] = *(u8 *)&D_800D2FE0;
    g_BattleStatDigitSpriteIds[4] = *(u8 *)&D_800D3018;

    // Blank the leading zeros of each group; the units digit is never blanked.
    for (i = 0; i < 2; i++) {
        if (g_BattleSlotDigitSpriteIds[i] != 0) {
            break;
        }
        g_BattleSlotDigitSpriteIds[i] = 0xFF;
    }
    for (i = 0; i < 2; i++) {
        if (g_BattleSceneResources[4 + i] != 0) {
            break;
        }
        g_BattleSceneResources[4 + i] = 0xFF;
    }
    for (i = 0; i < 4; i++) {
        if (g_BattleStatDigitSpriteIds[i] != 0) {
            break;
        }
        g_BattleStatDigitSpriteIds[i] = 0xFF;
    }

    return result;
}*/
INCLUDE_ASM("asm/battle/nonmatchings/main/misc1", func_80072F38);












void BattleRenderActorValueDigits(s32 slot) {
    u8 *pSlotGraphics;
    s16 amount;
    s32 off;
    s32 i;

    off = slot * 484;
    pSlotGraphics = g_BattleGraphicsWork;
    pSlotGraphics = pSlotGraphics + off;
    // 0x853D is the slot's (0x1E4 stride) status byte in the graphics work block.
    if (pSlotGraphics[0x853D] == 1) {
        amount = g_BattleSlotDisplayValue[slot * 8];
    } else {
        amount = D_800CCDC4[slot].flags;
    }
    BattleParseNumberToDigits(amount);

    for (i = 0; i < 4; i++) {
        if (g_BattleValueDigitSpriteIds[i] != 0xFF) {
            g_BattleDisplayState->valueSpriteCount[slot] += BattleDrawSpritePackage(
                g_BattleValueDigitSpriteIds[i] + 0x83,
                (s32)(g_BattleGraphicsWork + (slot * 320 + 0x6008)) + g_BattleDisplayState->valueSpriteCount[slot] * 80,
                (s16)(slot * 96 + (g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot] + 0x4A) + i * 6),
                0x25);
        }
    }
    g_BattleDisplayState->valueSpritePrimStart[slot] = g_BattlePrimStartIndex;
}

/* PARKED 96.74% under 2.6.0, 1316 bytes against retail's 1312 - ONE instruction
   long, so it can never link. Re-measured this round on the parked body (the
   older 97.12% note came from an equivalent loop shape; both are 96.74 now).
   1. THE SIZE GAP: the 9th argument (0xC00) of both func_80025FA8 calls. Retail
      emits `li s0,0xc00` ONCE inside case 1 (after the argument loads) and stores
      that same register for both calls; this cc1 rematerialises `li t1,0xc00` per
      call, which is exactly the extra instruction. cc1's .greg dump shows loop.c
      hoisting the 3072 pseudo to the function preheader, so its allocno conflicts
      with every other one and reload rematerialises it. Measured dead this round:
      a function-scope `s16 angle` with `angle = 0xC00;` as case 1's FIRST
      STATEMENT (identical - the assignment is still hoisted), the block-scope
      initialiser (identical), case 0/case 1 loops written both as
      `for (j = first; ...)` and as retail's `for (; first < count * 2; first += 2)`
      (identical, the parked body uses the latter), and the case-3 arm written as
      `*pSlotFlags != 0 && charIds != 7` with the pending store first (95.73%,
      1332 bytes - worse). Earlier rounds measured dead: the literal in both calls,
      per-case counter locals (92.24), a `do { } while (0)` around case 1 (93.95).
   2. the prologue's save order: retail emits `sw s7,68 / li s7,0x1000` and
      `sw s6,64 / move s6,zero` in a different position among the s5/s3/s4 IV
      initialisations than this compile.
   3. case 1's 0x10/0x98 stack immediates: retail emits them BEFORE the
      `lui a3,g_BattlePrimStartIndex` load, ours after.
   4. case 3's two stores sit in the opposite arms' order (ours bne, retail beq).
   Preset is right: 2.6.0 (2.7.2 is worse across this unit).
   The parked body casts g_BattlePrimStartIndex to s32 on purpose: retail reads it
   with `lbu` in this function (0x3D24) and with `lw` at every other site.
   Load-bearing shapes found in earlier rounds (each measured): `first` must be
   `<count> * 2` ASSIGNED BEFORE the following package call; the loop-invariant
   bases must be source locals assigned before the loop in the order `i = 0;`,
   `pOrigins = g_BattleSlotScreenOrigins;`, `scale = 0x1000;`, then the for-init;
   case 1 needs `off`/`off2` locals holding `product + 0x3768` so the
   g_BattleGraphicsWork base is added last; the flags need the walking pointer
   (`pSlotFlags += 8`) and g_BattleSlotActorIds needs its own for-clause IV
   (`actorOff += 0x1C`), else gcc derives 28i as 4*(8i-i) and shifts the frame.
*/
// ROUND 442: re-measured 96.74% / 1316 bytes (retail 1312) - still one instruction
//    long, so it can never link. Measured this round and dead: the 9th argument
//    declared `s32 angle` instead of `s16` (identical). The other residuals the note
//    lists (prologue save order, case 1's argument-load order, case 3's arm layout)
//    are orderings, not size. This is the same wall as lever
//    j-a-constant-assigned-inside-the: the constant is inside the guard block and
//    still rematerialises, because both uses are separated by the first call.
// ROUND 455: this body was NOT COMPILING - the declaration said "u16 *pPoolFlags"
//    while the body walked pSlotFlags, so the 96.74% in the notes came from a stale
//    object. With the name fixed the pointer is also a "u8 *", not "u16 *" (retail
//    reads it with lbu and walks it 8 bytes per iteration): that alone fixed 10 of
//    the 85 differing lines. Re-measured, still 96.74% at 1316 bytes / 329 insns
//    against retail's 1312 / 328, i.e. ONE instruction long, so it can never link.
//    THE SIZE RESIDUAL, and it is the only one: retail emits "li s0,0xc00" ONCE
//    inside case 1 and stores that same callee-saved register to both calls' 9th
//    argument slot (sw s0,32(sp) twice); this cc1 rematerialises "li t1,0xc00" per
//    call. NEW THIS ROUND: putting angle = 0xC00 among the source's pre-loop
//    invariants (next to scale = 0x1000) is BYTE-IDENTICAL to the block-scope
//    "s16 angle = 0xC00;" - the direct proof that loop.c has already hoisted the
//    constant into the loop preheader (as the -dg note below says) and that reload
//    rematerialises it from there; "u32 angle" is identical too. So this is lever
//    a-shared-const-argument-outranks-a-three-ref-byte-flag seen from the wanted
//    side (retail keeps the CONST_INT in s0), and a-li-constant-is-a-reload-scratch
//    says that class is BLOCKED: s0-s8 are all held by the seven loop invariants
//    plus the two case-local cursors in BOTH builds, and no spelling moves the
//    constant's allocno.
//    The other 3 residuals are orderings, not size, each measured: (a) the prologue
//    emits the sw s6 / move s6,zero pair before the sw s7 / li s7,0x1000 pair where
//    retail has the reverse; (b) case 1 pushes the 5th/6th argument stores before
//    the three base-register loads where retail interleaves them; (c) case 3's
//    first if emits the TRUE arm first (bne to the else store) where retail emits
//    the else arm first (beq to the shared TRUE store) - same instruction count,
//    opposite arm layout.
// ROUND 567 re-measure: un-parked and scored: 96.74% / 1316 bytes / 329 insns
//    against retail's 1312 / 328 - one instruction long, unchanged, park current.
//    The size residual is still only case 1's 9th argument: retail forms `0xC00`
//    once (`ori s0,zero,0xC00` after the two base loads) and stores that
//    callee-saved register into both calls' 0x20(sp) slots, while this cc1 emits
//    `li t1,0xC00 / sw t1,32(sp)` per call; every other row is one of the three
//    orderings above. Not retried this round: the round-455 note already measured
//    the block-scope, pre-loop-invariant, s32 and u32 spellings byte-identical,
//    so the constant's allocno is the wall (lever a-li-constant-is-a-reload-scratch).
// ROUND 610 re-measure: un-parked and scored: 96.74% / 1316 bytes / 329 insns
//    against retail's 1312 / 328 - one instruction long, unchanged, so the park is
//    current and the size residual is still ONLY case 1's 9th argument. PRESET
//    SCREEN (first time for this stub): 2.6.0 -O2 is the best of gcc 2.7.2 and
//    2.7.2-cdk, which confirms the note's claim that the preset is right. No new
//    spelling tried: levers a-block-scope-constant-is-already-in-the-preheader and
//    a-li-constant-is-a-reload-scratch already prove by compile that every placing
//    of 0xC00 (block scope, pre-loop invariant, literal, s16/s32/u32) is identical,
//    and loop.c hoists the constant's pseudo to the preheader, where it loses the
//    callee-saved register to the seven loop invariants and is rematerialised per
//    call. The other three residuals stay orderings (prologue save pair order,
//    case 1's argument-load order, case 3's two stores in the opposite arms -
//    re-read this round as retail's `beq`/`j` with `sb 204` in the jump slot
//    against this body's `bne`/`j` with `sb 116` there), so none pays the 4 bytes.
// ROUND 643 re-measure: 96.74% / 1316 bytes / 329 insns against retail's 1312 / 328 (measured this round
//    from the diff header, not from the note) - one instruction LONG, so it can never link; park current.
//    NEW THIS ROUND, and it closes the mechanism question the earlier notes left as 'the allocno is the
//    wall': OUR 0xC00 HAS NO ALLOCNO AT ALL. The diff shows our compile emitting 'li t1,0xc00 / sw t1,32(sp)'
//    per call, i.e. cc1 hands reload a 'store const_int' and reload invents a caller-saved scratch every
//    time; retail's 'ori s0,zero,0xC00' + two 'sw s0,32(sp)' is a real GLOBAL ALLOCNO in a callee-saved
//    register held across the first jal (s0 is free in case 1 in BOTH builds - retail reuses it for
//    'sll s0,v0,1' after the second call, ours holds 'first' there only later). So no placement or type of
//    the constant can help: gcc folds a constant through any local, the store operand stays const_int and
//    reload owns the register. That is lever a-li-constant-is-a-reload-scratch's -dg signature, reached
//    here from the store-operand side; the earlier rounds' block-scope / pre-loop / s16 / s32 / u32
//    identicals are all the same fold.
//    MEASURED DEAD THIS ROUND: case 3's arm order, rewritten as the negated 'if (*pSlotFlags != 0 &&
//    g_BattleActorCharIds[i] != 7) { panelPending = 0; } else { panelPackageCounts = 0; }' to make both
//    tests branch to the shared packageCounts store as retail's beq/beq pair does: 95.73% / 1332 bytes /
//    333 insns - five instructions worse, so the current '||' form is right and residual (c) stays an
//    ordering. Preset screen (round 610) and the three orderings (prologue save pair, case 1's arg-load
//    order, case 3's arms) are unchanged and carry no bytes.
// ROUND 663 re-measure: 96.74% / 1316 bytes / 329 insns against retail's 1312 / 328 - unchanged, park
//    current; the only size residual is still case 1's 9th argument (retail 'ori s0,zero,0xC00' once
//    then two 'sw s0,32(sp)', ours 'li t1,0xc00 / sw t1,32(sp)' per call).
//    ONE NEW SPELLING, measured byte-identical: `angle` hoisted to function scope (declared beside
//    `s16 scale;`, assigned `angle = 0xC00;` next to `scale = 0x1000;`, case 1's block-scope
//    declaration removed) scores 96.74 / 1316 / 329 with the same per-call 'li t1,0xc00'. That also
//    gives the mechanism: `scale` DOES own a callee-saved register in this function in BOTH builds
//    ('li s7,0x1000' in the prologue, 'sw s7,24(sp)' / 'sw s7,28(sp)' at each call), so a
//    constant-valued local keeping a global allocno is not impossible here - but scale has FOUR
//    store uses and angle only TWO, so the use count is the remaining difference between the two
//    locals (a rematerialisation-cost guess, not measured). That count is fixed by retail's code
//    shape - one 9th argument per call - so the register cannot be reached from source. PARK.
// ROUND 689 re-measure: 96.74% / 1316 bytes / 329 insns against retail's 1312 / 328 (diff header) - one instruction LONG, unchanged; park current. All five residual rows accounted for, none of them new: (a) case 1's 9th argument 'li t1,0xc00 / sw t1,32(sp)' per call against retail's one 'ori s0,zero,0xC00' + two 'sw s0,32(sp)', i.e. the +1 instruction - closed by a-stack-argument-constant-is-a-store-operand-not-an-allocno (constant store operands have no allocno; the scale/angle use-count difference 4 vs 2 is fixed by retail's shape); (b) the prologue save pair reads 'sw s6,64(sp) / move s6,zero' before 'sw s7,68(sp) / li s7,0x1000' where retail has them the other way round - free, no byte, a local-alloc pair order; (c) case 3's two stores land in the opposite layout from retail's shared-target beq/beq + j-with-sb, 2 rows, no byte; (d) the branch targets, all downstream of (a). Nothing here is measurable against the +4 bytes, so no spelling was tried; do not re-brief.
// ROUND 727 (redo lane, re-measured live from the round-689 body): 96.74% / 1316 B / 329 insns
// against retail's 1312 / 328 - unchanged; the notes above are not stale, and the whole 4-byte gap
// is still case 1's 9th stack argument (`li t1,0xc00 / sw t1,32(sp)` per call where retail has one
// `li s0,0xc00` reused by both `sw s0,32(sp)`). MEASURED THIS ROUND, and it closes the last open
// theory: it is NOT cc1's constant-propagation ref-count rule. A cc1_probe.sh snippet with this
// exact shape (a `short angle = 0xC00;` used as the 9th argument of two calls, same ref counts)
// emits `li $17,0xc00` once and reuses it across both calls - i.e. the 2-use constant KEEPS its own
// register when nothing else competes for one. So the body's rematerialisation is global-alloc's
// spill cost at THIS function's pressure (2 uses = 2 `li`s is cheaper than `li` + the save/restore
// pair of a tenth callee-saved register), and retail's `$s0` holding angle then `first` is a dying
// -register reuse local-alloc made for free. That is not reachable from source: raising angle's ref
// count would need a third `sw` of it, which retail does not have. Both other readings measured dead
// (block-scope declaration, assignment next to `scale = 0x1000`, and the scale/angle use-count
// trade) are in the notes above. PARK.
// ROUND 750 re-measure (lane redo): un-parked and scored live on the real unit:
//    96.74% / 1316 bytes / 329 insns against retail's 1312 / 328 (read off the diff header this
//    round) - the round-689/727 note is CURRENT, not stale, and the whole size gap is still the one
//    instruction: retail materialises 0xC00 ONCE (`ori s0,zero,0xC00` at 0x3D70, stored into the 9th
//    argument slot of both func_80025FA8 calls) while this body emits `li t1,0xc00 / sw t1,32(sp)`
//    per call, i.e. reload scratches. `grep 0xC00` in the stub .s = 1 site, in the body = 2.
//    Lever a-stack-argument-constant-is-a-store-operand-not-an-allocno was recorded ON THIS STUB
//    (round 643) and closes it: the store operand is a const_int with no pseudo, so no placement,
//    type or use count can move it into a callee-saved register, and the round-660 do-while-barrier
//    lever cannot re-rank it because there is no allocno to rank. No new spelling tried this round:
//    rounds 442-730 already measured block scope, function scope beside `scale = 0x1000`, s16/s32/
//    u32, volatile store, while / do-while / pre-increment, gcc 2.7.2 (89.26), cdk (88.04), -O1
//    (80.93), -O3 (95.62) and a 3-min permuter whose only win was wrong code. STOP RULE: parked,
//    do not re-brief this stub - the remaining 4 bytes and the three ordering rows (prologue save
//    pair order, case 1 arg-load order, case 3 arm layout) are all no-byte residuals.
/*
// PARK_LIVE: 96.74% 1316 bytes / 329 insns, retail 1312/328
void func_80073538(void) {
    s32 actorOff;
    s32 first;
    s32 i;
    s32 off;
    s32 off2;
    u8 *pSlotFlags;
    u16 *pOrigins;
    s16 scale;

    i = 0;
    pOrigins = g_BattleSlotScreenOrigins;
    scale = 0x1000;
    g_BattleDisplayState->scaledPanelPackageCount = 0;
    for (actorOff = 0, pSlotFlags = g_BattleSlotFlags; i < 3; i++, actorOff += 0x1C) {
        if (g_BattleSlotActorIds[actorOff] != 0x7F) {
            switch (g_BattleDisplayState->panelMode[i]) {
            case 0:
                g_BattleDisplayState->panelPackageCounts[i] = 0;
                g_BattleDisplayState->panelPackageCounts[i] += BattleDrawSpritePackage(0x8F,
                    (s32)(g_BattleGraphicsWork + (i * 0x320 + 0x2E08)) + g_BattleDisplayState->panelPackageCounts[i] * 80,
                    (s16)(i * 96 + (pOrigins[g_BattleSlotPageIndex * 3 + i] + 0x44)), 0x1F);
                g_BattleDisplayState->panelPackageCounts[i] += BattleDrawSpritePackageHalfScale(0x52,
                    (s32)(g_BattleGraphicsWork + (i * 0x320 + 0x2E08)) + g_BattleDisplayState->panelPackageCounts[i] * 80,
                    (s16)(i * 96 + (pOrigins[g_BattleSlotPageIndex * 3 + i] + 0x48)), 0x1C);
                first = g_BattleDisplayState->panelPackageCounts[i] * 2;
                g_BattleDisplayState->panelPackageCounts[i] += BattleDrawSpritePackageHalfScale(0x53,
                    (s32)(g_BattleGraphicsWork + (i * 0x320 + 0x2E08)) + g_BattleDisplayState->panelPackageCounts[i] * 80,
                    (s16)(i * 96 + (pOrigins[g_BattleSlotPageIndex * 3 + i] + 0x48)), 0x1C);
                // Every package of the panel that is not a digit is blended grey.
                for (; first < g_BattleDisplayState->panelPackageCounts[i] * 2; first += 2) {
                    BattleSetPrimGrey40BlendSub((POLY_FT4 *)((s32)(g_BattleGraphicsWork + (i * 0x320 + 0x2E08)) +
                                                             (*(s32 *)&g_BattlePrimStartIndex + first) * 40));
                }
                g_BattleDisplayState->panelPrimStart[i] = g_BattlePrimStartIndex;
                g_BattleDisplayState->panelPending[i] = 1;
                break;
            case 1: {
                s16 angle = 0xC00;
                g_BattleDisplayState->scaledPanelPackageCount = func_80025FA8(g_BattleSpriteArchive, 0x52,
                    g_BattleGraphicsWork + 0x3768, *(s32 *)&g_BattlePrimStartIndex, 0x10, 0x98, scale, scale, angle);
                first = g_BattleDisplayState->scaledPanelPackageCount * 2;
                off = g_BattleDisplayState->scaledPanelPackageCount * 80 + 0x3768;
                g_BattleDisplayState->scaledPanelPackageCount += func_80025FA8(g_BattleSpriteArchive, 0x53,
                    (u8 *)(off + (s32)g_BattleGraphicsWork),
                    *(s32 *)&g_BattlePrimStartIndex, 0x10, 0x98, scale, scale, angle);
                for (; first < g_BattleDisplayState->scaledPanelPackageCount * 2; first += 2) {
                    off2 = (first + *(s32 *)&g_BattlePrimStartIndex) * 40 + 0x3768;
                    BattleSetPrimGrey40BlendSub((POLY_FT4 *)(off2 + (s32)g_BattleGraphicsWork));
                }
                g_BattleDisplayState->scaledPanelPrimStart = g_BattlePrimStartIndex;
                break;
            }
            case 3:
                if (*pSlotFlags == 0 || g_BattleActorCharIds[i] == 7) {
                    g_BattleDisplayState->panelPackageCounts[i] = 0;
                } else {
                    g_BattleDisplayState->panelPending[i] = 0;
                }
                BattleInitPanelMove(i);
                // fall through
            case 2:
                func_80076710(i);
                if (*pSlotFlags == 0 || g_BattleActorCharIds[i] == 7) {
                    g_BattleDisplayState->panelActive[i] = 0;
                }
                break;
            }
        }
        pSlotFlags += 8;
    }
}*/
INCLUDE_ASM("asm/battle/nonmatchings/main/misc1", func_80073538);










// While the sub-image scroll is running (BattleGraphicsWork.scrollActive), the row the
// scroll index selects gets its three colour bytes written and the two prims it holds
// are added to the ordering table. Read through the block as a byte array: retail
// loads 0x6410 with lbu, so that is not the s32 BattleGraphicsWork names here.
void BattleAddScrollRowPrims(void) {
    if (((u8 *)g_BattleGraphicsWork)[0x6415] != 0) {
        ((u8 *)g_BattleGraphicsWork)[0x63CC + ((u8 *)g_BattleGraphicsWork)[0x6414] * 24] = ((u8 *)g_BattleGraphicsWork)[0x6410];
        ((u8 *)g_BattleGraphicsWork)[0x63CD + ((u8 *)g_BattleGraphicsWork)[0x6414] * 24] = ((u8 *)g_BattleGraphicsWork)[0x6410];
        ((u8 *)g_BattleGraphicsWork)[0x63CE + ((u8 *)g_BattleGraphicsWork)[0x6414] * 24] = ((u8 *)g_BattleGraphicsWork)[0x6410];
        AddPrim(g_BattleCurOT[0] + 4, (0x63C8 + ((u8 *)g_BattleGraphicsWork)[0x6414] * 24) + (u8 *)g_BattleGraphicsWork);
        AddPrim(g_BattleCurOT[0] + 4, (0x63F8 + ((u8 *)g_BattleGraphicsWork)[0x6414] * 12) + (u8 *)g_BattleGraphicsWork);
    }
}
