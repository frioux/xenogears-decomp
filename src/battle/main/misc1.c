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

typedef struct {
    /* 0x00 */ u8 unk00[0x3C];
    /* 0x3C */ u8 targetRow; // head of the slot's target candidate list
    /* 0x3D */ u8 unk3D[3];
} BattleTargetRow; // Size: 0x40

// The command queue block g_BattleCommandQueue points at (the 0x2F8 bytes
// BattleRunScene allocates for it), as in misc4.c's view of the same block.
typedef struct {
    /* 0x000 */ BattleTargetRow rows[0xB]; // one per actor slot
    /* 0x2C0 */ u8 unk2C0[0x13];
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
extern void func_80079778(u8);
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
extern BattleStatusEntry D_800C3D1A[]; // one per actor slot 3..10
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
extern u16 g_BattleStateFlags;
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

// g_BattleWaitSkipFlag as an array: the turn also clears the five bytes at
// g_BattleWaitSkipFlag - 0xB through a pointer walked down from it.
extern u8 g_BattleWaitSkipFlag_bytes[] __asm__("g_BattleWaitSkipFlag");

// The battle draw work block's action row backdrop: one quad per render context.
typedef struct {
    u8 unk0000[0x63C8]; // 0x0000
    POLY_F4 polys[2];   // 0x63C8
    u8 unk63F8[0x1C];   // 0x63F8
    u8 context;         // 0x6414
    u8 visible;         // 0x6415
} BattleDrawWorkBlock;  // Size: 0x6418
// g_BattlePrimStartIndex as an array view: cc1 then re-reads it after every store
// through the quad pointer, as the original does.
extern s32 g_BattlePrimStartIndex_words[] __asm__("g_BattlePrimStartIndex");

// Sets up the turn of the queued slot: its stat quad or script state, its action
// scripts, then the target lists and slot state for the next command.
void func_80071B94(u8 arg0) {
    u8 *pClear;
    u8 *pFlags;
    s32 i;
    s32 offset;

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
            func_80079778(g_BattleCommandQueue->actorIndex);
            BattleClearAllSlotFlagB4();
            BattleShowWaitSkipText();
            BattleWaitWhileStateIs8();
        }
        BattleClearAllSlotFlagB4();
        BattleSetOverlayArg(0);
    } else {
        for (i = 7; i >= 0; i--) {
            D_800C3D1A[i].unk0 = 0;
        }
        setXYWH(&((BattleDrawWorkBlock *)g_BattleGraphicsWork)->polys[g_BattlePrimStartIndex_words[0]],
            g_BattleCommandQueue->actorIndex * 0x60 + (g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + g_BattleCommandQueue->actorIndex] + 0x10), 8, 0x18, 0x18);
        ((BattleDrawWorkBlock *)g_BattleGraphicsWork)->context = g_BattlePrimStartIndex_words[0];
        ((BattleDrawWorkBlock *)g_BattleGraphicsWork)->visible = 1;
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
        for (i = 0; i < 8; i++) {
            if (BattleMaskHasSlotBit(g_BattleActionSlotMask, (u8)(i + 3)) != 0) {
                D_800C3D1A[i].unk0 = 1;
            }
        }
        BattleRunActiveSlotScripts();
    }
    BattleApplyCharRedrawFlags();
    BattleApplyCommandCellFlags();
    ((BattleDrawWorkBlock *)g_BattleGraphicsWork)->visible = 0;
    for (i = 0, offset = 0; i < 0xB; i++, offset += 0x1C) {
        g_BattleCommandQueue->rows[i].targetRow = BattleBuildTargetCandidateListByRow(i);
        D_800C3EBA[offset] =
            BattleActorPosXGreaterThan(i, g_BattleCommandQueue->rows[i].targetRow);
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
}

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

// 93.07% / 320 bytes vs retail 332. Residual: cc1 merges the entry read of g_BattleActorCountdownState with the identical read at the loop foot (3 insns: lui/addu/lbu). Lead (a probe, not source): an empty do-while(0) right after 'count = 0xB;' keeps the constant behind the load, the merge stops and the function matches byte for byte. Wanted: natural source that leaves an insn or a loop note between that read and the goto. Do-while(0) around the whole entry group or around the two-statement read does not do it.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc1", func_800723E0);
#else
void func_800723E0(void) {
    u8 *pCurrent;
    s32 targetSlot;
    s32 i;
    u8 state;
    s32 count;
    s32 ready;

    if (g_BattlePendingSlotMask == 0) {
        if (g_BattlePendingCharIndex != 0) {
            g_BattleCommandQueue->actorIndex = g_BattlePendingCharIndex;
            D_800D2DE3[g_BattlePendingCharIndex] = 1;
            D_800D2E04[g_BattlePendingCharIndex] = 0;
            g_BattlePendingCharIndex = 0;
        } else {
            g_BattleCommandQueue->actorIndex = 0;
            i = g_BattleTargetScan[0];
            pCurrent = g_BattleTargetScan;
            ready = 1;
            state = g_BattleActorCountdownState[targetSlot = D_800D2DD8[i]];
            count = 0xB;
            goto test;
            for (;;) {
                i++;
                if (i == count) {
                    i = 0;
                }
                if (i == *pCurrent) {
                    break;
                }
                state = g_BattleActorCountdownState[targetSlot = D_800D2DD8[i]];
            test:
                if (state == ready) {
                    g_BattleCommandQueue->actorIndex = targetSlot + 1;
                    if ((*pCurrent = i + 1) == count) {
                        *pCurrent = 0;
                        break;
                    }
                }
            }
        }
        func_80071B94(0);
    } else {
        BattleResetActorCommandSlots();
    }
}
#endif

// Rebuilds g_BattleStateFlags, the mask of slots still waiting to act, ends the
// battle when a side has none left and clears one slot's 0x1000 bit otherwise.
void func_8007252C(void) {
    s32 i;
    s32 mask;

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
        if (g_BattleSlotReleasedFlags[i][0] == 0) {
            if ((g_BattleSlotEntries[i].flags & 0xC000) != 0) {
                if (BattleMaskHasSlotBit(g_BattleActorSlotDoneMask, i) != 0) {
                    g_BattleStateFlags |= BattleSlotBitMask(i);
                } else {
                    g_BattleSlotEntriesBase[i].flags = 0;
                    g_BattleActorCountdownState[i] = 0xFF;
                }
            } else if (D_800C3EB7[i][0] == 0 && D_800C3D1B[i - 3].unk0 == 0) {
                g_BattleStateFlags |= BattleSlotBitMask(i);
            }
        } else {
            if ((g_BattleSlotEntries[i].stateFlags & 0xC000) != 0) {
                if (BattleMaskHasSlotBit(g_BattleActorSlotDoneMask, i) != 0) {
                    g_BattleStateFlags |= BattleSlotBitMask(i);
                } else {
                    g_BattleSlotEntries[i].effectFlags4Pair = 0;
                    g_BattleActorCountdownState[i] = 0xFF;
                }
            } else if (D_800C3EB7[i][0] == 0 && D_800C3D1B[i - 3].unk0 == 0) {
                g_BattleStateFlags |= BattleSlotBitMask(i);
            }
        }
    }
    if ((g_BattleStateFlags & 0x7F8) == 0) {
        g_BattleExitState_bytes[0] = 1;
    }
    if ((g_BattleStateFlags & 0x7) == 0) {
        g_BattleExitState_bytes[0] = 0x81;
    }
    if (g_BattleExitState != 0) {
        return;
    }
    mask = g_BattleStateFlags;
    for (i = 0; i < 0xB; i++) {
        if (BattleMaskHasSlotBit(mask, i) != 0 && (g_BattleSlotEntries[i].unk04 & 0x1000) != 0) {
            mask &= BattleSlotBitMaskInverted(i);
        }
    }
    if (mask == 0) {
        for (i = 0; i < 0xB; i++) {
            if (BattleMaskHasSlotBit(g_BattleStateFlags, i) != 0 && (g_BattleSlotEntries[i].unk04 & 0x1000) != 0) {
                g_BattleSlotEntries[i].unk04 &= 0xEFFF;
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
        AddPrim(g_BattleCurOT[0] + 4, &pPrim[i * 2 + primStart]);
    }
}

// Retints every second prim of the run [first, last) of a digit group: yellow
// when mode is 1, red otherwise.
void func_80072938(POLY_FT4 *pPrim, s32 first, s32 last, s32 mode) {
    s32 i;

    for (i = first; i < last; i++) {
        SetShadeTex(&pPrim[g_BattlePrimStartIndex + i * 2], 0);
        if ((mode & 0xFF) != 1) {
            setRGB0(&pPrim[g_BattlePrimStartIndex + i * 2], 0x80, 0, 0);
        } else {
            setRGB0(&pPrim[g_BattlePrimStartIndex + i * 2], 0x80, 0x80, 0);
        }
    }
}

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

// Splits the slot's hp, max hp and scaled hp into digit sprite ids and returns
// the shade mode to draw them in.
s32 func_80072F38(s32 slot, u8 arg1) {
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

    // Split each value into its digits, leaving the remainder in the global.
    // The store of each digit between the writes to a global is what keeps cc1
    // from dropping the earlier ones.
    hpDigit0 = (s16)D_800D2D38 / 100;
    D_800D2D38 = D_800D2D38 - hpDigit0 * 100;
    g_BattleSlotDigitSpriteIds[0] = hpDigit0;
    hpDigit1 = (s16)D_800D2D38 / 10;
    D_800D2D38 = D_800D2D38 - hpDigit1 * 10;
    g_BattleSlotDigitSpriteIds[1] = hpDigit1;
    g_BattleSlotDigitSpriteIds[2] = *(u8 *)&D_800D2D38;

    maxHpDigit0 = (s16)D_800D2FE0 / 100;
    D_800D2FE0 = D_800D2FE0 - maxHpDigit0 * 100;
    g_BattleSceneResources[4] = maxHpDigit0;
    maxHpDigit1 = (s16)D_800D2FE0 / 10;
    D_800D2FE0 = D_800D2FE0 - maxHpDigit1 * 10;
    g_BattleSceneResources[5] = maxHpDigit1;
    g_BattleSceneResources[6] = *(u8 *)&D_800D2FE0;

    scaledDigit0 = D_800D3018 / 10000;
    D_800D3018 = D_800D3018 - scaledDigit0 * 10000;
    g_BattleStatDigitSpriteIds[0] = scaledDigit0;
    scaledDigit1 = D_800D3018 / 1000;
    D_800D3018 = D_800D3018 - scaledDigit1 * 1000;
    g_BattleStatDigitSpriteIds[1] = scaledDigit1;
    scaledDigit2 = D_800D3018 / 100;
    D_800D3018 = D_800D3018 - scaledDigit2 * 100;
    g_BattleStatDigitSpriteIds[2] = scaledDigit2;
    scaledDigit3 = D_800D3018 / 10;
    D_800D3018 = D_800D3018 - scaledDigit3 * 10;
    g_BattleStatDigitSpriteIds[3] = scaledDigit3;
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
}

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

// PARKED 96.52% (1316 bytes / 329 insns, retail 1312 / 328), gcc 2.6.3. Retail loads 0xC00 once into
// s0 inside case 1 for both func_80025FA8 calls; ours hoists the constant out of the loop and
// rebuilds it per call. Lead: with the angle held in 'first' (set again in the same case) the size
// and s0 become retail's, but the second call then gets count*2, so the real source keeps a variable
// that is set twice in the loop yet still 0xC00 at both calls. Also the prologue saves s5 before s7.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc1", func_80073538);
#else
// g_BattleSlotActorIds viewed as its 0x1C-byte rows.
extern u8 g_BattleSlotActorIdRows[][0x1C] __asm__("g_BattleSlotActorIds");

void func_80073538(void) {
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
    for (pSlotFlags = g_BattleSlotFlags; i < 3; i++) {
        if (g_BattleSlotActorIdRows[i][0] != 0x7F) {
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
                                                             (g_BattlePrimStartIndex_words[0] + first) * 40));
                }
                g_BattleDisplayState->panelPrimStart[i] = g_BattlePrimStartIndex_words[0];
                g_BattleDisplayState->panelPending[i] = 1;
                break;
            case 1: {
                s32 angle = 0xC00;
                g_BattleDisplayState->scaledPanelPackageCount = func_80025FA8(g_BattleSpriteArchive, 0x52,
                    g_BattleGraphicsWork + 0x3768, g_BattlePrimStartIndex_words[0], 0x10, 0x98, scale, scale, angle);
                first = g_BattleDisplayState->scaledPanelPackageCount * 2;
                off = g_BattleDisplayState->scaledPanelPackageCount * 80 + 0x3768;
                g_BattleDisplayState->scaledPanelPackageCount += func_80025FA8(g_BattleSpriteArchive, 0x53,
                    (u8 *)(off + (s32)g_BattleGraphicsWork),
                    g_BattlePrimStartIndex_words[0], 0x10, 0x98, scale, scale, angle);
                for (; first < g_BattleDisplayState->scaledPanelPackageCount * 2; first += 2) {
                    off2 = (first + g_BattlePrimStartIndex_words[0]) * 40 + 0x3768;
                    BattleSetPrimGrey40BlendSub((POLY_FT4 *)(off2 + (s32)g_BattleGraphicsWork));
                }
                g_BattleDisplayState->scaledPanelPrimStart = g_BattlePrimStartIndex_words[0];
                break;
            }
            case 3:
                if (*pSlotFlags != 0) {
                    if (g_BattleActorCharIds[i] != 7) {
                        g_BattleDisplayState->panelPending[i] = 0;
                    } else {
                        g_BattleDisplayState->panelPackageCounts[i] = 0;
                    }
                } else {
                    g_BattleDisplayState->panelPackageCounts[i] = 0;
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
}
#endif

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
