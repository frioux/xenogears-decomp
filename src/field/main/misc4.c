#include "common.h"
#include "main/game.h"
#include "field/actor.h"
#include "field/main.h"
#include "field/text_box.h"
#include "field/effects.h"
#include "system/memory.h"
#include "system/archive.h"
#include "system/sound.h"
#include "psyq/libetc.h"
#include "psyq/libcd.h"
#include "psyq/inline_c.h"

// The field fades between black and FIELD_FADE_COLOR_MAX, a 16.16 fixed point
// polygon colour (so >> 16 is the 0..0xFF channel value), FIELD_FADE_COLOR_STEP
// at a time
#define FIELD_FADE_COLOR_MAX 0x800000
#define FIELD_FADE_COLOR_STEP 0x40000

// Frames the field keeps rendering while it fades out, and while it waits for a
// requested disc change
#define FIELD_FADE_FRAME_COUNT 0x20
#define FIELD_DISC_CHANGE_FRAME_COUNT 8

// g_FieldZoomFadeScale is ramped by FIELD_ZOOM_FADE_SCALE_STEP per frame, up to
// FIELD_ZOOM_FADE_SCALE_MAX (0x1000 is 1:1)
#define FIELD_ZOOM_FADE_SCALE_MAX 0x22C0
#define FIELD_ZOOM_FADE_SCALE_STEP 0x20

// WDS bank the field asks for when the game is changing discs
#define FIELD_DISC_CHANGE_WDS_BANK 0xE

// FieldOrVramStripPixels converts one strip of 16-bit VRAM pixels, read two at a
// time through a u_int word
#define FIELD_SCREEN_STRIP_WIDTH 0x100
#define FIELD_SCREEN_STRIP_HEIGHT 0x20
#define FIELD_SCREEN_STRIP_WORD_COUNT (FIELD_SCREEN_STRIP_WIDTH * FIELD_SCREEN_STRIP_HEIGHT / 2)
#define FIELD_SCREEN_STRIP_SIZE (FIELD_SCREEN_STRIP_WORD_COUNT * 4)

// Number of switchable draw/display environments in g_FieldRenderContexts

// Texture UVs are byte-sized: FieldClampPolyFT4UVs pins each of them below
// FIELD_TEXTURE_UV_COUNT
#define FIELD_TEXTURE_UV_MAX 0xFF
#define FIELD_TEXTURE_UV_COUNT 0x100

// Angles are a 4096-step turn counter; every sum of angles is wrapped back into it

// Byte 1 of a controller buffer holds the device type
#define FIELD_PAD_TYPE_MOUSE 0x12

// The scratchpad is 1 KB at the top of RAM. FieldAllocScratchpad addresses it in words
#define FIELD_SCRATCHPAD_BASE 0x1F800000

// g_FieldPlayerWalkmeshMaterialOverride value that leaves the computed material alone
#define FIELD_WALKMESH_MATERIAL_OVERRIDE_NONE 0xFF

// FieldInitShadowQuad spreads its four vertices this far from the actor's origin
#define FIELD_SHADOW_QUAD_HALF_SIZE 24

// FieldInitTableQuad reads textures from six parallel short tables: the four
// GetTPage parameters then the two GetClut ones
#define FIELD_TABLE_QUAD_TEX_PARAM_COUNT 6

extern int FieldUpdateWdsAndAudioLoad(s32 arg0);
extern s32 g_GameWdsBankLoadState;
extern s32 g_GameRequestedWdsBankIndex;
extern s32 g_FieldSkipCounter;

// Ticks down the countdown timer, returning the value it held after the tick
int FieldTickSkipCounter(void) {
    int nCount;

    rand();
    if (g_GameWdsBankLoadState == -1) {
        g_GameWdsBankLoadState = FieldUpdateWdsAndAudioLoad(g_GameRequestedWdsBankIndex);
    }
    nCount = g_FieldSkipCounter;
    if (nCount != 0) {
        nCount--;
        g_FieldSkipCounter = nCount;
    }
    return nCount;
}

extern int ArchiveDataSync(void);
extern s32 g_FieldArchiveStreamActive;
extern s32 g_FieldScreenImageStored;
extern s32 g_FieldSpecialAnimLoadPending;
extern s32 g_FieldPartyModelLoadState;


/* Best: 87.57% / 148 bytes / 37 insns - retail's exact size and insn count, and
   the byte diff is a pure TWO-PSEUDO MIRROR. Retail holds the shared -1 in $v0
   and copies the ArchiveDataSync result to $v1 ('addu v1,v0,zero'); ours
   coalesces the call-return pseudo into $v0, so nResult takes $v1 and pays
   'move v0,v1' in guards 3-5's delay slots plus 'negu v1,v0; move v0,v1' at the
   end. Frame, block order, which guard gets the -1 in its slot and the final
   xori/sltu/negu are all exact.
   The body below is the only C-expressible shape that reaches 148 bytes:
   'nSyncStatus = ArchiveDataSync(); nResult = -1;' then four 'if (guard) goto
   done;' and 'done: return nResult;' - the -1 store has to be unconditional and
   before the first test.
   ROUND 676 (redo lane) re-measured 87.57 un-parked and then READ THE cc1 RTL
   instead of guessing, which closes both halves:
   `tools/gcc-2.7.2-psx/cc1` with this unit's cc_flags + -O2 -G8 -dl on the body
   shows the post-call copy IS NOT IN THE RTL AT ALL: expand_call sets
   '(reg:SI 2 v0) (call ArchiveDataSync)' and the single use was folded, so the
   test is literally '(ne:SI (reg:SI 2 v0) (const_int 0))'. Retail's
   'addu v1,v0,zero' is the hard-reg-to-pseudo copy local-alloc emits when a
   call-result pseudo survives, so any body that tests the sync result ONCE
   compiles without it and is 36 insns at best - no spelling can buy the byte.
   A SECOND USE cannot exist either: jumpopt has already proved the value 0 on
   the fall-through of that test, so a repeated test is deleted (measured: a
   duplicated 'if (nSyncStatus != 0) goto done;' is byte-identical to one).
   The other half is the -dl hand-out: pseudo 73 (nResult, "used 3 times across
   10 insns", live at the start of blocks 3,4,5,7) LOSES $v0 to the four
   single-block 2-ref guard-load pseudos ("used 2 times across 4 insns in block
   N", each printed ';; Register 75 in 2' etc.), so it takes $v1 and every
   epilogue jump pays a move. Flipping that order is the mirror of the same
   fact: it needs nSyncStatus to hold $v1, which needs the copy that is folded.
   Probed in a standalone snippet (same cc1, same flags) and all NEGATIVE, none
   produces a 'move $3,$2' after the jal: 5 separate 'return -1' (a
   re-materialised li $2,-1 in three slots, guard 1 and guard 5 flipped), the
   '||' chain (identical to that), a do/while(0)+break chain (5 li's),
   'switch (nSyncStatus)' with case 0/default, 'while (nSyncStatus != 0) goto
   done', 'if (ArchiveDataSync() != 0)' with no variable, and moving the -1
   store after guard 2's test (that one spills nResult to $s0 and grows the
   frame to 'sw ra,20(sp); sw s0,16(sp)').
   Measured earlier on this body: 90.68% / 144 for the if-else-if chain whose -1
   is re-materialised in three slots (36 insns, one short, cannot link), 77.70
   with the tail 'return -(...)' computed straight into $v0 (that DOES give
   retail's tail and -1-in-$v0, and loses the three guard moves' worth of
   bytes), 77.27 / 160 for 's32 nResult = -1;' at declaration, 78.38 for five
   separate returns, 87.57 under -O3, 84.49 from a 4-minute permuter run.
   Presets: 2.6.0 90.68, 2.7.2-cdk 80.81, -G0 90.68. Do not re-derive.
   ROUND 685 (redo lane) re-measured this body at 87.57 (37/37 insns) with the
   diff in front of it and re-screened the presets on THIS body: 2.6.0 87.57,
   2.7.2-cdk 80.81 (the note's 90.68/80.81 were the if-else variant, so the
   preset wall holds on the goto body too). One shape the note did not list,
   also NEGATIVE: the -1 store moved to before the call (unconditional, above
   ArchiveDataSync) makes nResult live across the jal, so global-alloc keeps it
   in $s0 - 74.46% / 156 bytes / 39 insns, frame 'sw ra,20(sp); sw s0,16(sp)'
   and 'li s0,-1' after the call. Local-alloc gives the three single-block guard
   loads $v0 before the cross-block nResult gets anything, which is the whole
   mirror; nothing in C changes that order.
   ROUND 705 (redo lane) re-measured the goto body un-parked at 87.57% (37/37,
   148 bytes) and scored four shapes the note above did not list - all WORSE, so
   nothing here contradicts the -dl finding: the '&&' chain with one trailing
   'return -1' is 79.73% / 144 / 36 insns (still one short), the hybrid
   'if (ArchiveDataSync() != 0) return -1;' followed by a shared nResult is
   77.57% / 148 / 37, m2c's draft ('nResult = -1;' before the '&&' chain, so the
   -1 is live across the jal) is 74.46% / 156 / 39, and the same draft with the
   tail written as a single 'return -(partyModel != 0xFF);' is 79.73% / 144.
   The copy 'addu v1,v0,zero' needs the call-result pseudo to survive, which no
   single-use body allows, so this is final until a different compiler shows up.
   ROUND 725 (redo lane) re-measured 87.57 on the hand-unparked body. park.py
   cannot read this park's shape (the braces are indented, so DEF_STAR ends the
   body at the first `}` line): unpark and repark by hand. New screens, all
   NEGATIVE: gcc-2.6.0 87.57, gcc-2.7.2-cdk 80.81, -O1 69.73, -G0 87.57, so the
   compiler-version hypothesis is closed. twin_for.py: no twin. -1 assigned
   BEFORE the call (live across the jal) is 74.46% / 156 / 39 - the spill the note
   predicted. A `do { } while (0);` barrier between the call and `nResult = -1;`
   is byte-identical at 87.57 / 37 insns, so this is not a scheduling barrier.
   ROUND 769 (redo lane) re-measured this body un-parked at 87.57% / 148 /
   37 insns (identical mirror) and scored two shapes the notes above do not
   list, both NEGATIVE and both BYTE-IDENTICAL to the body above at 87.57:
   (a) a single nBusy variable assigned from each guard and from the sync
   result, so every guard read is one cross-block pseudo (that makes the
   guard reads global-alloc's job, which is the only way they could lose $v0
   to nResult - they do not: nBusy takes $v0 and nResult keeps $v1, so the
   guard loads are not the tie, the -1 pseudo's own hand-out is);
   (b) 'if (nSyncStatus != 0 || nSyncStatus < 0)' as a forced second use of the
   call result - jumpopt folds it back to the single test, so the copy
   'addu v1,v0,zero' still cannot be written. twin_for.py: no twin.
   m2c's draft is the already-measured 74.46% shape ('nResult = -1;' before the
   '&&' chain).
*/
/* Parked body (87.57%):  ROUND 779 re-measured 87.57 / 148 / 37 insns.
Retail's register picture, read off the diff: $v0 holds the RETURN value (live
across guards 2-4, which is why their loads take $v1 and their exits need no
instruction) and the sync test is on a COPY in $v1 ('move v1,v0; bnez v1'), with
-1 materialised in exactly TWO slots. Round 779 scored four new shapes:
'return nSyncStatus' on guards 2-4 80.54 / 144 / 36 (folded to 'move v0,zero');
'nResult=call; nSyncStatus=nResult;' 80.54 (coalesced, same fold);
'nResult=-1' inside the sync-fail branch + goto 83.51 / 160 / 40 - the ONLY
shape so far that emits retail's 'move v1,v0' (two locals for the call result),
but it puts nResult in $v1 and copies v1->v0 at every exit. No body gets $v0
live AND a $v1 test copy: gcc 2.7.2 folds the known-zero call result through the
branch, so the guard exits always materialise a value. All earlier screens
(2.6.0, cdk, -O1, -O3, -G0, permuter 84.49) still stand. */
// Lane s3-f4: 90.68% / 144 bytes (retail 148), was 87.57. The tail after the stream test as a static inline helper returning -1
// gives retail's exits and the -1 in the first delay slot. Residual: retail copies the sync result ('move v1,v0'), sets v0 = -1
// once, and loads the three guards through v1; this body keeps them in v0 and rematerialises 'li v0,-1' in each delay slot.
// The same body with the guards inline in the caller is 78.38, the old goto-done body inside the helper 87.57.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/field/nonmatchings/main/misc4", func_80078BC8);
#else
static inline s32 FieldIsLoadBusy(void) {
    if (ArchiveDataSync() != 0 || g_GameWdsBankLoadState != 0 || g_FieldSpecialAnimLoadPending != 0 ||
        g_FieldScreenImageStored != 0) {
        return -1;
    }
    return -(g_FieldPartyModelLoadState != 0xFF);
}

s32 func_80078BC8(void) {
    if (g_FieldArchiveStreamActive != 0) {
        return -1;
    }
    return FieldIsLoadBusy();
}
#endif


extern s16 g_Unknown_800B2344;
void FieldOrVramStripPixels(void) {
    RECT rect;
    int i;
    u_int* pImage;

    if (g_Unknown_800B2344 != 0) {
        g_FieldRenderContexts[0].drawEnvs[0].dtd = 0;
        g_FieldRenderContexts[1].drawEnvs[0].dtd = 0;
        pImage = HeapAlloc(FIELD_SCREEN_STRIP_SIZE, 0x0);
        rect.y = 0x1E0;
        rect.w = FIELD_SCREEN_STRIP_WIDTH;
        rect.x = 0;
        rect.h = FIELD_SCREEN_STRIP_HEIGHT;
        StoreImage(&rect, pImage);
        DrawSync(0);

        // Process image before storing it back in VRAM
        for (i = 0; i < FIELD_SCREEN_STRIP_WORD_COUNT; i++) {
            if (pImage[i] & 0xFFFF) {
                pImage[i] |= 0xC63;
            }
            if (pImage[i] & 0xFFFF0000) {
                pImage[i] |= 0x0C630000;
            }
        }
        
        LoadImage(&rect, pImage);
        DrawSync(0);
        HeapFree(pImage);
    }
}

extern u_char g_GameDiscChangeRequest;
extern u_char g_FieldDiscChangeFade;
extern s32 g_GameStagedFileSyncCount;
extern s32 g_GamePartySkinsInitialized;
extern SoundWDSEntry* g_GameCurLoadedWDS;

extern s32 g_FieldScreenSetupDone;
extern s32 g_WorldMapAudioManagerLoaded;
extern s32 g_GameLoadedWdsBankIndex;
extern s32 g_GameReusePendingAudioManager;
extern s32 g_SoundPendingAudioManager;
extern s32 g_FieldActive;
extern s32 g_FieldScriptDataStreamActive;
extern int* g_FieldScriptDataStream; // buffer the field script data stream is read into
extern s32 g_FieldZoomFadeScale;
extern s32 g_FieldActorModelSlotCount;
extern AudioManager* g_SoundAudioManager;

extern void FieldLoadFont(void);
extern void FieldStoreScreenImage(void);
extern void FieldWaitForSceneMapFileLoad(void);
extern void FieldRenderSync(void);
extern void FieldImageConvert24BitTo15Bit(int nIndex);
extern void FieldInitializeRenderContexts(void);
extern void FieldCopyScreenToFadeTexture(void);
extern void FieldCopyScreenToVram(int x, int y);
extern void FieldClearAndSwapOTag(void);
extern void FieldZoomFadeEffectLoadTextures(int nSemiTrans, int nABR);
extern void FieldLoad(void);
extern void FieldStartScriptDataStream(void);
extern void LibGearSetDirectKeyframes(u32 shouldRender);
extern void FieldZoomFadeEffectSetPolygonColor(int color);
extern void FieldZoomFadeEffectUpdate(void);
extern void FieldDisplay(void);
extern void FieldFadeToBlack(int duration);
extern void FieldUpdateFrame(void);
extern void func_8007554C(void);
extern void FieldFreePendingAudioManager(void);
extern void FieldStartWdsBankLoad(int arg0, int arg1);
extern void FieldScriptUpdateMemoryEachFrame(void);
extern void FieldRestoreScreenImage(void);
extern void ControllerResetState(void);
extern void SoundStopAudioManager(AudioManager* manager);
extern void SoundDestroyAudioManager(AudioManager* pManager);
extern void SoundFreeWdsEntry(SoundWDSEntry* pTargetEntry);
extern void SoundFreeLoadedWdsAndAudioManager(void);
extern void func_800A24C4(void);
extern void FontFree(void);

// Loads the scene map, fades the field in, runs it until the state machine
// leaves state 1 and then tears the field down
void FieldLoadSceneAndRun(void) {
    RECT rect;
    int i;
    int nZoomScaleStep;
    int nFadeColor;

    FieldLoadFont();
    FieldStoreScreenImage();
    ArchiveSetIndex(4, 0);
    FieldWaitForSceneMapFileLoad();
    FieldRenderSync();
    if (g_FieldScreenSetupDone == 0) {
        FieldImageConvert24BitTo15Bit(0);
    }
    FieldInitializeRenderContexts();
    if (g_FieldScreenSetupDone == 0) {
        rect.x = 0;
        rect.y = 0x100;
        rect.w = SCREEN_WIDTH;
        rect.h = SCREEN_HEIGHT;
        MoveImage(&rect, 0, 0);
    }
    g_FieldCurRenderContextIndex = 1;
    FieldCopyScreenToFadeTexture();
    FieldCopyScreenToVram(0, 0x100);
    DrawSync(0);
    FieldClearAndSwapOTag();
    FieldRenderSync();
    if (g_GameDiscChangeRequest == 1 || g_FieldDiscChangeFade == 1) {
        FieldZoomFadeEffectLoadTextures(0, 0);
    } else {
        FieldZoomFadeEffectLoadTextures(1, 1);
    }
    g_FieldScreenSetupDone = 1;
    ArchiveCdDataSync(0);
    ArchiveSetIndex(4, 0);
    FieldLoad();
    FieldStartScriptDataStream();
    g_FieldActive = 1;
    if (g_FieldActorModelSlotCount != 0) {
        LibGearSetDirectKeyframes(1);
    }
    if (g_GameDiscChangeRequest == 1 || g_FieldDiscChangeFade == 1) {
        nZoomScaleStep = 0;
    } else {
        nZoomScaleStep = FIELD_ZOOM_FADE_SCALE_STEP;
    }
    nFadeColor = FIELD_FADE_COLOR_MAX;
    if (g_FieldScriptDataStreamActive == 1) {
        // A goto loop, not do-while: the do-while form makes cc1 hoist the fade
        // step and the state comparison out of the loop's preheader
    fieldLoop:
        FieldClearAndSwapOTag();
        FieldZoomFadeEffectUpdate();
        FieldDisplay();
        if (g_FieldDiscChangeFade != 1) {
            if (g_FieldZoomFadeScale < FIELD_ZOOM_FADE_SCALE_MAX) {
                g_FieldZoomFadeScale += nZoomScaleStep;
            }
        } else {
            FieldZoomFadeEffectSetPolygonColor(nFadeColor >> 16);
            nFadeColor -= FIELD_FADE_COLOR_STEP;
            if (nFadeColor < 0) {
                nFadeColor = 0;
            }
        }
        if (ArchiveDataSync() != 0) {
            goto fieldLoop;
        }
        DrawSync(0);
        HeapFree(g_FieldScriptDataStream);
        g_FieldScriptDataStreamActive = 0;
        FieldOrVramStripPixels();
    }
    if (g_FieldDiscChangeFade == 1) {
        do {
            FieldClearAndSwapOTag();
            FieldZoomFadeEffectUpdate();
            FieldDisplay();
            FieldZoomFadeEffectSetPolygonColor(nFadeColor >> 16);
            nFadeColor -= FIELD_FADE_COLOR_STEP;
        } while (nFadeColor >= 0);
    }
    if (g_GameDiscChangeRequest == 1) {
        rect.y = 0;
        rect.x = 0;
        rect.w = SCREEN_WIDTH;
        rect.h = SCREEN_HEIGHT;
        MoveImage(&rect, 0x200, 0);
    }
    if (g_WorldMapAudioManagerLoaded != 0) {
        SoundStopAudioManager(g_SoundAudioManager);
        SoundDestroyAudioManager(g_SoundAudioManager);
        SoundFreeWdsEntry(g_GameCurLoadedWDS);
        g_WorldMapAudioManagerLoaded = 0;
    }
    func_800A24C4();
    g_GameStagedFileSyncCount = 0;
    g_GamePartySkinsInitialized = 0;
    FieldRenderSync();
    ControllerResetState();
    g_GameWdsBankLoadState = 0;
    if (g_GameDiscChangeRequest == 1) {
        g_GameRequestedWdsBankIndex = FIELD_DISC_CHANGE_WDS_BANK;
        FieldFreePendingAudioManager();
    }
    if (g_GameLoadedWdsBankIndex != g_GameRequestedWdsBankIndex) {
        SoundFreeLoadedWdsAndAudioManager();
        g_GameWdsBankLoadState = -1;
        if (g_SoundPendingAudioManager != 0) {
            g_GameReusePendingAudioManager = 1;
        }
        FieldStartWdsBankLoad(g_GameRequestedWdsBankIndex, 1);
    } else {
        FieldFreePendingAudioManager();
    }
    FieldScriptUpdateMemoryEachFrame();
    if (g_GameDiscChangeRequest != 1) {
        if (g_FieldDiscChangeFade != 1) {
            FieldFadeToBlack(0x20);
            nFadeColor = FIELD_FADE_COLOR_MAX;
            for (i = 0; i < FIELD_FADE_FRAME_COUNT; i++) {
                FieldUpdateFrame();
                FieldZoomFadeEffectUpdate();
                func_8007554C();
                FieldTickSkipCounter();
                if (g_GameDiscChangeRequest != 1) {
                    FieldZoomFadeEffectSetPolygonColor(nFadeColor >> 16);
                    nFadeColor -= FIELD_FADE_COLOR_STEP;
                    if (nFadeColor < 0) {
                        nFadeColor = 0;
                    }
                    if (g_FieldZoomFadeScale < FIELD_ZOOM_FADE_SCALE_MAX) {
                        g_FieldZoomFadeScale += nZoomScaleStep;
                    }
                }
            }
        } else {
            FieldFadeToBlack(0x20);
        }
    } else {
        for (i = 0; i < FIELD_DISC_CHANGE_FRAME_COUNT; i++) {
            FieldUpdateFrame();
            FieldZoomFadeEffectUpdate();
            func_8007554C();
            FieldTickSkipCounter();
        }
    }
    if (g_FieldActorModelSlotCount != 0) {
        LibGearSetDirectKeyframes(0);
    }
    FieldRestoreScreenImage();
    HeapConsolidate();
    FontFree();
    FieldLoadFont();
    g_FieldActive = 0;
}

// The skin slot table FieldRandomizeSkinSlots (main/misc) fills: the period at
// +0x0, the number of slots in use at +0x4 and the slot values at +0x8. The
// original reaches all three through one base register, so they are one block.
#define FIELD_RANDOM_SKIN_SLOT_COUNT 32
#define FIELD_RANDOM_SKIN_SLOT_EMPTY 0xFFFF

typedef struct {
    /* 0x0 */ s32 period;
    /* 0x4 */ s32 count;
    /* 0x8 */ u16 values[FIELD_RANDOM_SKIN_SLOT_COUNT];
} FieldSkinTable; // Size: 0x48

// Number of skins the selection table covers, i.e. one weight and one value per
// skin
#define FIELD_SKIN_COUNT 16

extern FieldSkinTable g_FieldRandomSkinSlotPeriod;
extern s32 g_FieldRandomSkinSlots; // frames left before the table is regenerated
extern u16 g_FieldSkinWdsBankIndices[];    // per-skin value handed to the field system
extern s16 g_FieldPendingWdsBankIndex;
extern u_char g_FieldSkinSelectionWeights[]; // per-skin selection weight
extern u_char g_FieldSceneLoaded;
extern s32 g_FieldWdsBankReloadPending;
extern u_char g_GameSelectedSkinIndex;
extern u_char g_GameSelectedSkinLoadPending;
extern void FieldRandomizeSkinSlots(void);
extern void LoadGameStateOverlay(int);
extern void func_80281204(int);
extern int rand(void);
extern s32 g_FieldMapChangeGate;
extern s32 g_FieldEntryStateGate;
extern s32 g_FieldMapTransitionGate;
extern s32 g_FieldArchiveStreamActive;
extern s32 g_FieldSuppressStateChange;

// Ages the slot table and, once a slot frees up, rolls a skin against
// g_FieldSkinSelectionWeights's weights and switches the party to it.
// Best attempt: 81.59% (712 bytes; retail 684, 178 vs 171 insns).
// What this body gets exactly right: the profile of eight gate checks, the
// countdown (lui/lw + sw through $at, i.e. g_FieldRandomSkinSlots read as its own
// absolute s32, NOT as a field of the table), loop 1 in full (walk pointer, count
// re-read at -4 of the values base), the nTotal loop, the prefix-sum fill and the
// tail from g_FieldSkinWdsBankIndices[i] to func_80281204. The whole "three symbols through one
// base" rebase of the old note was NOT a giv problem: it is one struct, the
// period at +0x0, count at +0x4 and values at +0x8 of the block at 0x800B2298,
// and writing it as a struct reproduces retail's single s1 base and its
// "lw -4(a0)" count read.
// What is left, and it is all ONE root cause (the search loop's block layout):
// retail lays the found-slot body OUT of line, behind "beqz" from the loop top,
// so the loop itself is only "load, compare, advance" with a walk pointer, and
// loop.c therefore hoists nothing out of it. Our compile keeps the body inline,
// inverts the branch (bnez to an out-of-line copy of the advance), recomputes
// values[i] with sll/addu every iteration instead of walking, and hoists the
// nWeightSums base (sp+16) into a fifth callee-saved register, which is where
// the extra instructions and the 5-vs-4 saved set come from.
// Tried here: "if (values[i] == 0) { ...body...; break; }" (712), the same with
// "...; return;" (712), "if (values[i] != 0) continue;" + break (712, identical
// code), and a u16* pSlot walk pointer (712, worse fuzzy 77.22). Dropping the
// break/return entirely gets 692 bytes / 80.36% but is wrong code: the loop
// would scan on and re-roll after a skin was already chosen.
// Best attempt: 92.85% (692 bytes; retail 684, 173 vs 171 insns).
// The search loop is a GOTO, not a loop body: the original wrote
//     for (i = 0; i < g_FieldRandomSkinSlotPeriod.count; i++)
//         if (g_FieldRandomSkinSlotPeriod.values[i] == 0) goto foundSlot;
//     return;
// foundSlot: ...
// which is what makes gcc lay the whole found-slot body OUT of line behind the
// loop, with the "j end" of the failed search textually before it (91 -> 92.85,
// 712 -> 692 bytes). Everything up to there now matches retail exactly: the
// eight gate checks, the countdown as its own absolute s32 g_FieldRandomSkinSlots
// (not a field of the table), loop 1, the nTotal loop, the prefix-sum fill.
// Residual, all in the two loop tails:
//  - our loop 2 keeps the count in a1 instead of re-reading it at -4(a1), so the
//    loop runs "move a1,v0 / slt v0,s0,a1" where retail has "lw v0,-4(a1) /
//    slt v0,s0,v0": retail's store to values[i] still sits inside the loop's
//    block set, ours does not.
//  - the frame is 112 vs retail's 120: retail has 24 bytes more of locals than
//    the 16-int nWeightSums array (0x10..0x50) and a gap up to the saves at
//    0x68, i.e. its array block is 88 bytes, not 64.
//  - the last loop's found arm costs retail 2 more instructions (beqz/slt/beqz +
//    "j" with nSum++ in the delay slot); ours branches straight to the body.
// The -4(a1) count read means the body must still be reachable from the loop
// header; the array block being 88 bytes is the other half of the frame delta.
int FieldUpdateRandomSkinSelection(void) {
    int nWeightSums[FIELD_SKIN_COUNT + 2];
    int nTotal;
    int nSum;
    int i;
    u_char* pWeight;

    if (g_FieldMapChangeGate == 0) {
        return;
    }
    if (g_FieldEntryStateGate == 0) {
        return;
    }
    if (g_FieldMapTransitionGate == 0) {
        return;
    }
    if (g_GameWdsBankLoadState == -1) {
        return;
    }
    if (g_FieldRandomSkinSlotPeriod.period == 0) {
        return;
    }
    if (g_FieldControl.isRandomEncountersEnabled == -1) {
        return;
    }
    if (g_FieldArchiveStreamActive == 1) {
        return;
    }
    if (g_FieldSceneLoaded == 0) {
        return;
    }
    if (--g_FieldRandomSkinSlots == 0) {
        FieldRandomizeSkinSlots();
    }
    for (i = 0; i < g_FieldRandomSkinSlotPeriod.count; i++) {
        if (g_FieldRandomSkinSlotPeriod.values[i] != FIELD_RANDOM_SKIN_SLOT_EMPTY) {
            g_FieldRandomSkinSlotPeriod.values[i]--;
        }
    }
    for (i = 0; i < g_FieldRandomSkinSlotPeriod.count; i++) {
        if (g_FieldRandomSkinSlotPeriod.values[i] == 0) {
            g_FieldRandomSkinSlotPeriod.values[i] = FIELD_RANDOM_SKIN_SLOT_EMPTY;
            goto foundSlot;
        }
    }
    return;
foundSlot:
    pWeight = g_FieldSkinSelectionWeights;
    nTotal = 0;
    for (i = 0; i < FIELD_SKIN_COUNT; i++) {
        nTotal += pWeight[i];
    }
    nSum = 0;
    for (i = 0; i < FIELD_SKIN_COUNT; i++) {
        nWeightSums[i] = nSum;
        nSum += pWeight[i];
    }
    nTotal = (rand() * (nTotal + 1)) >> 15;
    nSum = 0;
    for (i = FIELD_SKIN_COUNT - 1; i >= 0; i--) {
        if (pWeight[i] != 0 && nWeightSums[i] < nTotal) {
            nSum++;
            break;
        }
    }
    if (nSum == 0) {
        return;
    }
    g_GameSelectedSkinIndex = i;
    g_GameSelectedSkinLoadPending = 0;
    g_FieldPendingWdsBankIndex = g_FieldSkinWdsBankIndices[i];
    if (g_FieldSuppressStateChange == 0) {
        LoadGameStateOverlay(2);
    }
    g_FieldMapChangeGate = 0;
    g_FieldWdsBankReloadPending = 1;
    if (g_FieldSystemMode == 0) {
        func_80281204(i);
    }
}




extern s32 g_FieldInitialWdsBankIndex;
extern s32 g_FieldSuppressStateChange;
extern s16 g_GameWdsEntryReleased;
extern s32 g_FieldNextGameState;
extern void FieldScriptSyncMemoryWithGameState(void);
extern void SoundFreeLoadedWdsAndAudioManager(void);
extern void FieldBeginWdsFileLoad(void);
extern void FieldFinishWdsFileLoad(void);
extern void GameStartSelectedSkinLoad(void);
extern void ArchiveCdDataSync(int);
extern void ChangeGameState(int);

// Field game state machine: one case per transition
void FieldAdvanceGameState(int state) {
    g_FieldDiscChangeFade = 0;
    switch (state) {
    case 0: {
        u16 nSaved;

        FieldScriptSyncMemoryWithGameState();
        nSaved = g_pGameState->fieldScriptMemory[1];
        g_GameRequestedWdsBankIndex = g_FieldInitialWdsBankIndex;
        g_pGameState->wdsBankIndex = g_FieldInitialWdsBankIndex;
        g_pGameState->nextMapFlags = nSaved;
        if (g_FieldSuppressStateChange != 0) {
            return;
        }
        ChangeGameState(2);
        break;
    }
    case 1:
        if (g_GameWdsEntryReleased == state) {
            SoundFreeLoadedWdsAndAudioManager();
            FieldBeginWdsFileLoad();
            ArchiveCdDataSync(0);
            FieldFinishWdsFileLoad();
            SoundFreeLoadedWdsAndAudioManager();
        }
        if (g_FieldSuppressStateChange != 0) {
            return;
        }
        ChangeGameState(3);
        break;
    case 2: {
        u16 nSaved;

        nSaved = g_pGameState->fieldScriptMemory[1];
        g_pGameState->wdsBankIndex = g_GameRequestedWdsBankIndex;
        g_pGameState->nextMapFlags = nSaved;
        if (g_FieldSuppressStateChange != 0) {
            return;
        }
        ChangeGameState(4);
        g_GamePartySkinsInitialized++;
        break;
    }
    case 3:
        g_GameStagedFileSyncCount = 0;
        g_GamePartySkinsInitialized = 0;
        if (g_FieldSuppressStateChange != 0) {
            return;
        }
        if (g_FieldNextGameState & 0x80) {
            GameStartSelectedSkinLoad();
        }
        ChangeGameState(g_FieldNextGameState & 0x7F);
        break;
    }

    MainLoop(0);
}

void FieldNoOp2(void) {}

void FieldSwapRenderContext(void) {
    g_FieldCurRenderContextIndex = (g_FieldCurRenderContextIndex + 1) % FIELD_RENDER_CONTEXT_COUNT;
    g_FieldCurRenderContext = &g_FieldRenderContexts[g_FieldCurRenderContextIndex];
    PutDispEnv(&g_FieldCurRenderContext->dispEnv);
    PutDrawEnv(&g_FieldCurRenderContext->drawEnvs[0]);
}

extern RECT g_FieldColorFillRect;
extern TILE g_FieldColorFillTiles[];
extern DR_MODE g_FieldColorFillDrawModes[];
	
void FieldRenderColorFill(int color) {
    FieldClearAndSwapOTag();
    setRGB(g_FieldColorFillTiles[g_FieldCurRenderContextIndex], color * 4);
    addPrim(g_FieldCurRenderContext->ot1, &g_FieldColorFillTiles[g_FieldCurRenderContextIndex]);
    addPrim(g_FieldCurRenderContext->ot1, &g_FieldColorFillDrawModes[g_FieldCurRenderContextIndex]);
    FieldRenderSync();
    MoveImage(&g_FieldColorFillRect, 0, g_FieldCurRenderContextIndex * 0x100);
    PutDispEnv(&g_FieldCurRenderContext->dispEnv);
    PutDrawEnv(&g_FieldCurRenderContext->drawEnvs[0]);
    DrawOTag(g_FieldCurRenderContext->ot1 + 1);
}


extern s32 g_FieldSceneReloadFlags;
extern u_char g_FieldPlayerWalkmeshMaterial;
extern s16 g_FieldPlayerWalkmeshMaterialOverride;
extern s32 g_PlayerActorIndex;

void FieldUpdatePlayerWalkmeshMaterial(void) {
    if (g_FieldSceneReloadFlags != 0 && (g_FieldActors[g_PlayerActorIndex].pActorData->curWalkmeshTriMaterial & 0xC0) == 0) {
        g_FieldPlayerWalkmeshMaterial = 0;
    } else {
        g_FieldPlayerWalkmeshMaterial = 1;
    }
    if (g_FieldPlayerWalkmeshMaterialOverride != FIELD_WALKMESH_MATERIAL_OVERRIDE_NONE) {
        g_FieldPlayerWalkmeshMaterial = g_FieldPlayerWalkmeshMaterialOverride;
    }
}

void FieldMoveImageAndSync(short w, short h, short x, short y, int destX, int destY) {
    RECT rect;

    rect.w = w;
    rect.h = h;
    rect.x = x;
    rect.y = y;
    MoveImage(&rect, destX, destY);
    DrawSync(0);
}

void FieldRenderSyncAndFlush(void) {
    FieldRenderSync();
    EnterCriticalSection();
    FlushCache();
    ExitCriticalSection();
}

// A request code of 0x80 is a random encounter; the low seven bits of the code
// name the field state the map is being loaded for
#define FIELD_REQUEST_RANDOM_ENCOUNTER 0x80
#define FIELD_REQUEST_CODE_MASK 0x7F

// Archive entry holding the gear overlay, which is only loaded when the map has
// actor model slots
#define FIELD_GEAR_OVERLAY_ARCHIVE_INDEX 0x6B9

// The strip table below covers the frame buffer in six 0x40 x 0x20 blocks
#define FIELD_FRAMEBUFFER_STRIP_COUNT 6

// Source and VRAM corner of one strip of the frame buffer
typedef struct {
    /* 0x0 */ s16 x;
    /* 0x2 */ s16 y;
} ScreenStripCorner; // Size: 0x4

extern s32 g_FieldRequestCode;
extern u_char g_FieldRandomEncounterFlag;
extern void* g_FieldArchiveQueueBuffer;
extern s32 g_FieldStreamDataSize;
extern void* g_MenuResourcesFile;
extern u_char g_MenuDebugEnabled;
extern u_char g_MenuOverlayIndex;
extern s32 g_GfxOTDepthShift;
extern s32 g_GameSceneMapNum;
extern u_char g_FieldScriptMemoryUpdateLocked;
extern s32 g_FieldScriptSuppressScreenEffect;
extern s32 g_FieldScreenEffectSuppressed;
extern s32 g_FieldPendingRequestCount;
extern s32 g_GamePartyMemberSkins[MAX_PARTY_MEMBERS];
extern s32 g_GamePartyUsesGearSkins;
extern s32 g_GamePartyQueuedSkinKind;
extern void* g_PartyDataBuffers[MAX_PARTY_MEMBERS];
extern u_char g_FieldDisableActorRender;
extern u_long* g_MenuGfxEnvOtBuffer0[2];
extern u16 D_8006BE2C[MAX_PARTY_MEMBERS];
extern s16 D_800ADCB0[FIELD_FRAMEBUFFER_STRIP_COUNT * 2];
extern s16 D_800ADCC8[FIELD_FRAMEBUFFER_STRIP_COUNT * 2];
extern void ArchiveStartStreamQueue(StreamDataQueueEntry* pQueue, s32 arg1, s32 arg2);
extern int ArchiveDecodeAlignedSize(u32 entryIndex);
extern void ArchiveReadFileToBuffer(s32 fileIndex, void* pBuffer, u32 arg2, u32 flags);
extern void LZSSDecompress(void* pSrc, void* pDst);
extern void MenuMain(void);
extern void FieldScriptMemoryWriteU16(int index, int value);
extern void FieldFreeScriptDataStream(void);
extern void FieldPartyFreeSkinDataBuffers(void);
extern void FieldPartyAllocateSkinDataBuffers(void);
extern void FieldScriptRunFirstActorRoutine3(void);
extern void GamePartySyncSkinData(void);
extern void GamePartySyncStreamedData(void);

// The array form makes the rect's address a value the allocator can keep in a
// callee-saved register across the MoveImage calls, as retail does.
extern RECT g_FieldColorFillRectAddr[] __asm__("g_FieldColorFillRect");

// Loads everything a field map needs: the palette and stream data, the frame
// buffer it was entered from, the render contexts and the party skin data
// ROUND 779 re-measured the parked body (the header below still said 95.44 / 2676 /
// 669 and "one instruction missing" - BOTH ARE STALE; the body now carries the
// do{}while(0) barrier added later and compiles at retail's EXACT size and insn
// count). The whole residual is two things, both measured this round:
//   (a) the pRect-vs-0x140 register tie: retail keeps pRect in $s0 and the 0x140
//       const in $s1, this body the exact mirror (li s0,0x140 / move a0,s1 ...).
//       ~20 lines of the diff are that swap alone; nothing else in those blocks.
//   (b) reloc ADDEND spelling only (link-identical, SECOND EXCEPTION): retail names
//       D_800AFE4E/50/52 where we emit rect+2/4/6, D_800AFE64 for tiles+0x10,
//       D_8005A4B0 for g_MenuGfxEnvOtBuffer0+4.
// So this is a $s0/$s1 global-alloc lock-in on a 670-insn body, NOT a missing
// instruction and NOT a reorg delay-slot tie: the earlier "one nop short" reading
// came from the 95.44 body. Do not re-run the permuter for size - any retry must
// flip which of {pRect, the 0x140 const} takes $s0, and that needs a value retail
// keeps live through the rect blocks that this stream does not have.
// Frame 0x78, fp+s0-s7+ra, the prologue/epilogue, every call and branch is
// retail's, and only ONE instruction (4 bytes) is missing. Round 630 solved the
// last two structural residuals:
//  0a. THE STRIP LOOPS ARE FOUR WALKERS, and they come from reading the two
//     tables as u16/s16 arrays of x,y pairs indexed `[i * 2]` / `[i * 2 + 1]`
//     (91.46 -> 95.36 on its own): gcc then strength-reduces each field
//     reference into its own induction variable, exactly retail's s0/s1 =
//     the +0/+2 pair of D_800ADCB0 and s3/s4 = the pair of D_800ADCC8, all
//     four +4 per iteration with 8 preheader insns. A `ScreenStripCorner*`
//     walker pair gives one base per table with 0/2 offsets (4 preheader
//     insns, 2 fewer per iteration) - that was the whole of the old 91.46.
//  0b. THE STREAM QUEUE IS FIVE ENTRIES, NOT FOUR (frame 0x70 -> 0x78): a local
//     aggregate whose address is taken reserves its full size, so `queue[5]`
//     (0x28 bytes at 0x20..0x47) puts the nStreamSize spill at retail's 0x48
//     and leaves retail's never-written 0x40/0x44/0x4C to the unused fifth
//     entry. With `queue[4]` the spill lands at 0x40 and the frame is 0x70.
// LAST INSTRUCTION: retail's palette `jal HeapAlloc` has an unfilled `nop`
// delay slot, its if-arm ends `move a0,v0 / j / li a1,1`, and its else-arm
// computes straight into a0 with `li a1,1` mid-arm. This body sinks
// `move a0,v0` into the `j` delay slot and `li a1,1` into the HeapAlloc delay
// slot instead: same insns, one `nop` fewer. A reorg tie, not a construct.
// Measured and rejected this round: `queue[0].archiveIndex = 1` moved before
// the queue[2]/queue[3] zeroing (95.36 -> 95.41, kept, but retail's store is
// sunk into the ArchiveDecodeAlignedSize delay slot and the constant reused
// from `li v0,1`, this body rematerialises `li v1,1`), and swapping the
// pStreamBuffer / pQueueBackup declarations (no effect: retail has
// pQueueBackup in $fp and pStreamBuffer in $s7, this body the other way round;
// the rect address also takes $s1 where the two pre-fade blocks in retail use
// $s0).
//  0. ROUND 617 SOLVED THE RECT-ADDRESS SHAPE (90.03 -> 91.46 in two steps):
//     a scalar `&g_FieldColorFillRect` is a rematerialisable constant, so cse
//     never had a register to fold the offset-0 store into. The array-typed
//     asm-label alias `extern RECT g_FieldColorFillRectAddr[]
//     __asm__("g_FieldColorFillRect");` (lever a-an-asm-label-array-extern)
//     plus `pRect = g_FieldColorFillRectAddr;` AND `pRect->x = ...` for the
//     offset-0 field (y/w/h stay on the plain global decl) reproduces retail
//     instruction for instruction: `lui sN / addiu sN / li v0 / sh v0,0(sN)`
//     then `lui $at` for +2/+4/+6 and `move a0,sN` for the call. Measured
//     dead on the same body: the alias with the stores left ALL on the plain
//     decl folds pRect back to the symbol (2644 bytes, 89.97 - the pseudo has
//     no use before the call so nothing is materialised early).
//     `nSize = (nStreamSize & 0xFFFFFF) + 0xFFE3AFF8` (the spilled local, not a
//     reload of g_FieldStreamDataSize) is now also in: 91.28 -> 91.46, and it
//     is what makes the else arm `lw t0,slot / and / addu` like retail's.
//  1. SOLVED round 617 - see 0 above. HOW AN ABSOLUTE ADDRESS IS REACHED. Retail
//     holds &g_FieldColorFillRect in
//     $s0 across four MoveImage/LoadImage calls and stores x through `0(s0)` while
//     y/w/h go through the assembler's `lui $at` pair; the compile re-forms a
//     `lui $at` for EVERY store and for every &-argument (+~1 insn per block).
//     After reload gcc's CSE only merges an address that matches a register
//     EXACTLY, and a `sh $v0,sym+2` MEM has no base register - hence the mix in
//     retail and its absence here.
//  2. SOLVED round 630 - see 0a above (the two strip loops are four walkers).
// Also link-identical but objdiff-visible (reloc names only, SECOND EXCEPTION):
//     g_FieldColorFillTiles[1] relocates as tiles+0x10 where retail names
//     D_800AFE64; g_MenuGfxEnvOtBuffer0[1] as +4 where retail names D_8005A4B0;
//     the y/w/h stores as g_FieldColorFillRect+2/+4/+6 where retail names
//     D_800AFE4E/50/52.
// PRESET (re-measured with try_flags.sh --all on THIS body): under --gp -G0 the
// function goes 90.03 -> 91.89 and every other function of the unit keeps its
// score exactly (all 100.00 except FieldUpdateRandomSkinSelection 99.83 under
// unit flags too), so the unit is a clean -G0 candidate - but even -G0 does not
// close this function; gcc-2.7.2-cdk 83.37, cdk -G0 74.26.
//  - The remaining stack-shape residual: retail spills ONLY nStreamSize
//    (0x48) and keeps pStreamBuffer in $s7 (`move s7,v0` / `sw s7,44(sp)`);
//    this body spills nStreamSize to 0x40 and shares 0x48 between the palette
//    size temp and pStreamBuffer, so retail's 0x40/0x44/0x4C are never touched
//    here. One spilled pseudo too many, and its slot is one word low.
// TRIED, one line each (newest round first):
//  - Store order vs the `la`: in retail the `la &g_FieldColorFillRect` sits at
//    the TOP of each rect block, before the four field stores (that is what buys
//    it `sh v0,0(s0)` for x and `lui $at` for +2/+4/+6); the compile puts the la
//    after them, next to the MoveImage argument, so all four stores take the
//    assembler's `lui $at`. cse folds an offset-0 symbolic store into a register
//    only when that register is already live, and the source cannot order it.
//  - RE-MEASURED live (un-parked and diffed twice): 90.03% / 2644 bytes /
//    661 insns (retail 2680 / 670), compiles from the park text - the number is
//    not stale.
//  - RECT* pRect = &g_FieldColorFillRect used for the MoveImage arguments only
//    (field stores left on the global): flat at 90.03, gcc rematerialises the
//    address per call all the same. The s0 kept-address of retail cannot be
//    steered from the source this way.
//  - `D_800ADCB0[i].x / [i].y` for both strip loops instead of the ++ walkers:
//    87.25, and gcc still gives ONE base per table - it strength-reduces to
//    `lhu $2,D_800ADCB0($16)` / `lh $5,D_800ADCC8($16)` rather than to retail's
//    four walkers. The walkers are the better spelling, keep them.
//  - queue[2]/queue[3] zeroed BEFORE pPalette = HeapAlloc(...): 88.93 -> 90.02
//    (retail's store order), kept.
//  - `nSize = (nStreamSize & 0xFFFFFF) + ...` instead of reloading
//    g_FieldStreamDataSize: 660 insns / 89.80 - one insn closer but 0.23 lower,
//    so the reload spelling is what this park carries.
//  - rect.w/h before rect.x/y in the first LoadImage block: kept (304 -> 301
//    differing lines, flat on the percentage).
//  - RECT* pRect = &g_FieldColorFillRect used for every field store and call
//    argument: 87.74 (worse; retail only merges the offset-0 store).
//  - indexed `T[i].x` vs explicit `pSrc++` walkers: 84.84 -> 88.90 (walkers).
//  - rect/queue declaration order: what put the locals at retail's 0x18/0x20.
//  - `void* pQueueBackup = NULL` (prologue `move fp,zero`): part of the 88.90.
//  - nRequestCode local before the last request-code test: frame 0x70 -> 0x78.
// SOLVED round 630: the nStreamSize slot at 0x40 and the 12 unaccounted bytes
// at 0x40/0x44/0x4C were the stream queue's fifth entry - see 0b above.
// best 99.33% (2680 bytes / 670 insns = retail; round 660).
// ROUND 645: 95.44 -> 96.20 (differing lines 229 -> 211) from three
// store-order / spelling fixes, all kept:
//  - the palette stream queue is zeroed FIRST and `queue[0].archiveIndex = 1`
//    LAST (retail sinks that store into the ArchiveDecodeAlignedSize delay
//    slot): 95.44 -> 95.83.
//  - `rect.w/h` before `rect.x/y` in the two StoreImage blocks (retail stores
//    w,h then x, and y last in the HeapAlloc delay slot): 95.83 -> 95.90.
//  - `pRect->x = 0x2C0` for the fade-block x store instead of
//    `g_FieldColorFillRect.x = ...`: retail keeps the rect ADDRESS in $s0
//    across PutDispEnv/PutDrawEnv and stores x through it, only y takes the
//    assembler`s `lui $at`. The pseudo has to be pRect for cse to hold it:
//    95.90 -> 96.20.
// MEASURED AN EARLIER ROUND, rejected: `if (g_FieldSuppressStateChange == 0)`
// with the addend arm as the if-body for the FIRST arm (retail`s arm layout) -
// 94.01, 668 insns.
// -PRESET: -G0 on this body was 94.97 vs -G8 96.20 (do not re-measure);
// round 660 re-screened the whole preset axis on the 99.33 body:
// gcc-2.6.0 95.30, gcc-2.7.2-cdk 87.79, -O3 82.70.
// ROUND 660: 96.20 -> 99.33 (211 -> 108 differing lines, 2680 bytes /
// 670 insns = retail`s exact size, from 669). THE FIX IS THE MISSING
// INSTRUCTION AND IT IS A SOURCE SHAPE, NOT AN ALLOCATOR TIE: retail DUPLICATES
// THE HeapAlloc CALL IN BOTH ARMS (cross-jumping then merges the two identical
// trailing calls into one `jal HeapAlloc / nop`, which is why retail has TWO
// `ori a1,zero,1` - one per arm - and a nop in the merged call`s slot):
//   if (g_FieldSuppressStateChange == 1)
//       pStreamBuffer = HeapAlloc(ArchiveDecodeAlignedSize((g_FieldRequestCode
//           + 5) & FIELD_REQUEST_CODE_MASK), 1);
//   else
//       pStreamBuffer = HeapAlloc((nStreamSize & 0xFFFFFF) + 0xFFE3AFF8, 1);
// That also puts the sum in $a0 (the call arg) instead of $v0 + `move a0,v0`,
// and it fixed residual 1 below by itself (pStreamBuffer is no longer one
// merged pseudo across both HeapAllocs, so pQueueBackup takes $s8/$fp as retail
// does). The `nSize` local is gone with it.
// Same round, the TAIL arm has the OPPOSITE source polarity from the head arm:
// retail`s `bnez $v0,.L8007A290` means the `== 0` arm is the if-body there.
// Flipping it (`if (g_FieldSuppressStateChange == 0) { addend arm } else {
// decode arm }`) took 97.73 -> 99.33.
// WHAT IS LEFT, two named ties plus reloc names:
//  1. the rect ADDRESS takes $s1 where retail keeps it in $s0, and the 0x140 /
//     0x40 / 0x100 constant pseudo takes $s0 where retail has $s1 (the swap is
//     in every fade block and in the StoreImage rect, ~30 lines). It is ONE
//     allocno contest: the const is materialised in the `jal FieldRenderSync`
//     delay slot exactly as retail does, so its refs/live range are pinned by
//     the instruction stream; the pointer loses because each `pRect = ...` def
//     is a short-lived pseudo. Not moved by any spelling measured so far.
//  2. the SECOND strip loop`s preheader emits the two `la`s in retail`s order
//     (ADCB0 first) but hands the walkers out mirrored: retail loop 2 has
//     ADCB0 in $s3/$s4 and ADCC8 in $s0/$s1 (loop 1 is the other way round and
//     THIS BODY ALREADY MATCHES LOOP 1), ~6 lines.
// PERMUTER (round 660, 3 min, -j 2 on this body): base=465 best=265, but the
// 265 candidate is WRONG CODE - its gain is `rect.x = (char) 0x300` (which is
// rect.x = 0, a different StoreImage source) plus a shared `new_var = 0x100`
// local. Ported by hand without the cast: the shared 0x100 costs ONE INSTRUCTION
// (671 / 2684 bytes) and measures 99.46, i.e. worse than 99.33 at retail`s exact
// size; the candidate`s queue[1] read-back split measures 99.33 / 670 / 108
// lines, i.e. no change. Both reverted, so do not re-run the permuter here.
//  LINK-IDENTICAL, reloc names only (do not touch): g_FieldColorFillTiles[1]
//  vs D_800AFE64, the rect y/w/h stores vs D_800AFE4E/50/52 (27 lines of the
//  108), g_MenuGfxEnvOtBuffer0[1] vs D_8005A4B0.
// ROUND 680 (redo, un-parked and re-measured 99.33% / 2680 bytes / 670 insns
// = retail): ONE REAL FIX, then the same single-allocno residual.
// FIXED, and it was wrong code, not a tie: the SECOND strip loop reads its rect
// from D_800ADCC8 and passes D_800ADCB0 to MoveImage, i.e. the OPPOSITE of the
// first loop (which draws rect from ADCB0 and MoveImage from ADCC8). Every
// partial copy of this function - the note below included - had loop 2 spelled
// like loop 1. With the tables swapped both loops emit retail`s two lhu (rect)
// and two lh (MoveImage args), so BOTH strip tables are s16: `extern u16
// D_800ADCB0[]` was the second half of the fix (lhu vs lh). 99.33 -> 99.36, the
// strip-loop hunks are gone from the diff.
// WHAT IS LEFT IS ONE LOCAL-ALLOC LOCK-IN, measured with `-da -dl -dg`
// (-dumpbase build/da/misc4; the cc1-dump recipe is in levers.md):
//  p.233 = the 0x140 constant (rect.w in fade block A, *and* pRect->x = 0x140 in
//    block B after two calls): 3 refs / 18 insns, `in block 22; crosses 2 calls`,
//    so local_alloc - not global_alloc - hands it the LOWEST FREE callee-saved
//    register, $s0. Insn range 847..873.
//  p.82 = pRect: 13 refs / 49 insns, `dies in 3 places; crosses 10 calls`, a
//    GLOBAL allocno, so it is allocated AFTER and gets $s1.
//  Retail is the mirror: pointer $s0, the 0x140 const $s1. The rest of block
//  22`s block-local consts are ALREADY retail`s: p.243 (0x100) $s0 and p.244
//  (0x40) $s1, exactly as the object has them. p.233`s range (847..873) does not
//  overlap p.243`s (925..947), so local_alloc hands 233 $s0 by construction;
//  retail`s $s1 needs $s0 to be OCCUPIED during block 22 by a value this
//  instruction stream does not contain, i.e. it is not reachable from source
//  while the stream is retail`s (same class as the round-553/623 world_map
//  lock-in lever). Everything else in the 104 differing lines is a reloc NAME
//  only (link-identical): D_800AFE64 for tiles+0x10, D_800AFE4E/50/52 for
//  rect+2/4/6, D_8005A4B0 for g_MenuGfxEnvOtBuffer0+4.
// MEASURED DEAD THIS ROUND (each at retail`s 2680 / 670 unless noted):
//  `do { } while (0);` between MoveImage(pRect,0x140,0) and FieldRenderSync
//  (99.36, identical), and after pRect->x = 0x140 (98.77, 106 lines);
//  `register RECT* pRect` and pRect declared first among the locals (both
//  byte-identical); a second pointer local for the fade blocks (98.69 / 669);
//  one pRect definition for all three fade blocks (99.08 / 668, so retail really
//  does re-form the address three times); shared `nScratch = 0x300` hoisted out
//  of the first FieldMoveImageAndSync argument (99.48 but 669 insns / 2676 bytes
//  - one instruction SHORT, so not linkable; that is the permuter candidate).
// PERMUTER (4 min, -j2 on this body): base=455 best=365 = exactly that 0x300
// candidate. Rejected for the missing instruction, so do not re-run it here.
// (exact size; residual is the pRect-vs-0x140 $s0/$s1 tie plus reloc addend names)
#ifndef NON_MATCHING
INCLUDE_ASM("asm/field/nonmatchings/main/misc4", func_800799D4);
#else
void func_800799D4(void) {
    RECT rect;
    StreamDataQueueEntry queue[5];
    s32 nRequestCode;
    s32 nStreamSize;
    void* pStreamBuffer;
    void* pQueueBackup = NULL;
    void* pPalette;
    void* pImageA;
    void* pImageB;
    void* pSkinData;
    ScreenStripCorner* pSrcCorner;
    ScreenStripCorner* pDstCorner;
    RECT* pRect;
    int i;

    if (g_FieldRequestCode == FIELD_REQUEST_RANDOM_ENCOUNTER && g_FieldRandomEncounterFlag != 0) {
        return;
    }

    setTile(&g_FieldColorFillTiles[0]);
    SetSemiTrans(&g_FieldColorFillTiles[0], 1);
    setRGB(g_FieldColorFillTiles[0], 0);
    g_FieldColorFillTiles[0].y0 = 0;
    g_FieldColorFillTiles[0].x0 = 0;
    g_FieldColorFillTiles[0].w = SCREEN_WIDTH;
    g_FieldColorFillTiles[0].h = SCREEN_HEIGHT;
    g_FieldColorFillTiles[1] = g_FieldColorFillTiles[0];
    SetDrawMode(&g_FieldColorFillDrawModes[0], 0, 0, GetTPage(0, 2, 0, 0), NULL);
    SetDrawMode(&g_FieldColorFillDrawModes[1], 0, 0, GetTPage(0, 2, 0, 0), NULL);

    FieldPartyFreeSkinDataBuffers();
    if (g_FieldActorModelSlotCount != 0) {
        ArchiveSetIndex(ARCHIVE_DIR_FIELD, 0);
        pQueueBackup = HeapAlloc(ArchiveDecodeAlignedSize(FIELD_GEAR_OVERLAY_ARCHIVE_INDEX), 0);
        memcpy(pQueueBackup, g_FieldArchiveQueueBuffer, ArchiveDecodeAlignedSize(FIELD_GEAR_OVERLAY_ARCHIVE_INDEX));
        HeapFree(g_FieldArchiveQueueBuffer);
    }

    nStreamSize = g_FieldStreamDataSize;
    ArchiveSetIndex(ARCHIVE_DIR_MENUS, 0);
    if (g_FieldSuppressStateChange == 1) {
        pStreamBuffer = HeapAlloc(ArchiveDecodeAlignedSize((g_FieldRequestCode + 5) & FIELD_REQUEST_CODE_MASK), 1);
    } else {
        pStreamBuffer = HeapAlloc((nStreamSize & 0xFFFFFF) + 0xFFE3AFF8, 1);
    }

    queue[2].archiveIndex = 0;
    queue[2].pData = NULL;
    queue[3].archiveIndex = 0;
    queue[3].pData = NULL;
    queue[0].archiveIndex = 1;
    pPalette = HeapAlloc(ArchiveDecodeAlignedSize(1), 1);
    g_MenuResourcesFile = pPalette;
    queue[0].pData = pPalette;
    queue[1].archiveIndex = (g_FieldRequestCode & FIELD_REQUEST_CODE_MASK) + 5;
    queue[1].pData = pStreamBuffer;
    if ((g_FieldRequestCode & FIELD_REQUEST_CODE_MASK) == 5 && g_FieldSuppressStateChange == 0) {
        queue[2].archiveIndex = 0xC;
        queue[2].pData = (void*)0x1DC000;
    }
    ArchiveCdDataSync(0);
    ArchiveStartStreamQueue(queue, 0, 0);

    ArchiveSetIndex(ARCHIVE_DIR_FIELD, 0);
    rect.w = 0x40;
    rect.h = 0x20;
    for (i = 0; i < FIELD_FRAMEBUFFER_STRIP_COUNT; i++) {
        rect.x = D_800ADCB0[i * 2];
        rect.y = D_800ADCB0[i * 2 + 1];
        MoveImage(&rect, D_800ADCC8[i * 2], D_800ADCC8[i * 2 + 1]);
        DrawSync(0);
    }
    FieldMoveImageAndSync(0x40, 0x100, 0x3C0, 0x100, 0x300, 0);
    FieldMoveImageAndSync(0x40, 0x100, 0x2C0, 0x100, 0x280, 0);

    pRect = g_FieldColorFillRectAddr;
    pRect->x = 0x2C0;
    g_FieldColorFillRect.y = 0x100;
    g_FieldColorFillRect.w = SCREEN_WIDTH;
    g_FieldColorFillRect.h = SCREEN_HEIGHT;
    FieldCopyScreenToFadeTexture();
    MoveImage(pRect, 0, 0x100);
    DrawSync(0);
    for (i = 0; i < 0x20; i++) {
        FieldRenderColorFill(i);
    }
    FieldRenderSync();
    pRect = g_FieldColorFillRectAddr;
    pRect->x = 0;
    g_FieldColorFillRect.y = 0;
    FieldSwapRenderContext();
    FontFree();
    MoveImage(pRect, 0, 0xE0);
    FieldRenderSync();

    ArchiveCdDataSync(0);
    g_GameDiscChangeRequest = 0;
    g_MenuDebugEnabled = 0;
    g_MenuOverlayIndex = g_FieldRequestCode & FIELD_REQUEST_CODE_MASK;
    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        D_8006BE2C[i] = g_pGameState->gearRide[i];
    }
    FieldUpdatePlayerWalkmeshMaterial();
    g_MenuGfxEnvOtBuffer0[0] = g_FieldRenderContexts[0].ot1;
    g_MenuGfxEnvOtBuffer0[1] = g_FieldRenderContexts[1].ot1;
    FieldRenderSyncAndFlush();
    MenuMain();
    FieldRenderSyncAndFlush();

    g_GfxOTDepthShift = 2;
    if (g_GameDiscChangeRequest == 0) {
        if ((g_FieldRequestCode & FIELD_REQUEST_CODE_MASK) == 2) {
            g_FieldScriptMemoryUpdateLocked = 1;
            FieldScriptMemoryWriteU16(0x46, 0);
            FieldScriptMemoryWriteU16(4, 4);
            g_GameSceneMapNum = 4;
            g_pGameState->nextMapFlags = 0;
            g_pGameState->fieldScriptMemory[1] = 0;
            g_pGameState->mapNum = 4;
        }
    }
    if (g_GameDiscChangeRequest == 2) {
        g_FieldScriptMemoryUpdateLocked = 1;
        FieldScriptMemoryWriteU16(0x46, 2);
        FieldScriptMemoryWriteU16(4, g_pGameState->mapNum & 0x3FFF);
        if ((g_pGameState->mapNum & 0x3FFF) < 0x400) {
            g_pGameState->nextMapFlags = g_pGameState->fieldScriptMemory[0x2A];
        }
    }

    FieldRenderSync();
    pRect = g_FieldColorFillRectAddr;
    pRect->x = 0;
    g_FieldColorFillRect.y = 0xE0;
    g_FieldColorFillRect.w = SCREEN_WIDTH;
    g_FieldColorFillRect.h = SCREEN_HEIGHT;
    MoveImage(pRect, 0x140, 0);
    FieldRenderSync();
    pRect->x = 0x140;
    g_FieldColorFillRect.y = 0;
    MoveImage(pRect, 0, 0);
    MoveImage(pRect, 0, 0x100);
    FieldRenderSync();
    PutDispEnv(&g_FieldCurRenderContext->dispEnv);
    PutDrawEnv(g_FieldCurRenderContext);
    pRect->x = 0x2C0;
    g_FieldColorFillRect.y = 0x100;
    FieldRenderColorFill(0x1F);
    FieldRenderColorFill(0x1F);

    rect.w = 0x40;
    rect.h = 0x100;
    rect.x = 0x300;
    rect.y = 0;
    pImageA = HeapAlloc(0x8000, 1);
    StoreImage(&rect, pImageA);
    DrawSync(0);
    rect.w = 0x40;
    rect.h = 0x100;
    rect.x = 0x280;
    rect.y = 0;
    pImageB = HeapAlloc(0x8000, 1);
    StoreImage(&rect, pImageB);
    DrawSync(0);

    for (i = 0; i < FIELD_FRAMEBUFFER_STRIP_COUNT; i++) {
        rect.w = 0x40;
        rect.h = 0x20;
        rect.x = D_800ADCC8[i * 2];
        rect.y = D_800ADCC8[i * 2 + 1];
        MoveImage(&rect, D_800ADCB0[i * 2], D_800ADCB0[i * 2 + 1]);
        DrawSync(0);
    }

    ArchiveSetIndex(ARCHIVE_DIR_FIELD, 0);
    HeapChangeCurrentUser(8, NULL);
    g_FieldScriptDataStreamActive = 0;
    FieldStartScriptDataStream();
    if (g_FieldScriptSuppressScreenEffect != 0) {
        for (i = 0x20; i < 0x3F; i++) {
            FieldRenderColorFill(i);
        }
        g_FieldScreenEffectSuppressed = 1;
    } else {
        for (i = 0x1F; i >= 0; i--) {
            FieldRenderColorFill(i);
        }
        FieldRenderColorFill(0);
        g_FieldScreenEffectSuppressed = 0;
    }
    FieldFreeScriptDataStream();
    FieldRenderSync();

    rect.w = 0x40;
    rect.h = 0x100;
    rect.x = 0x2C0;
    rect.y = 0x100;
    LoadImage(&rect, pImageB);
    DrawSync(0);
    rect.x = 0x3C0;
    LoadImage(&rect, pImageA);
    DrawSync(0);
    HeapFree(pImageB);
    HeapFree(pImageA);
    HeapFree(pStreamBuffer);

    ArchiveSetIndex(ARCHIVE_DIR_FIELD, 0);
    if (g_FieldActorModelSlotCount != 0) {
        if (g_FieldSuppressStateChange == 0) {
            g_FieldArchiveQueueBuffer = HeapAlloc((nStreamSize & 0xFFFFFF) + 0xFFE23FF8, 1);
        } else {
            g_FieldArchiveQueueBuffer = HeapAlloc(ArchiveDecodeAlignedSize(FIELD_GEAR_OVERLAY_ARCHIVE_INDEX), 1);
        }
        memcpy(g_FieldArchiveQueueBuffer, pQueueBackup, ArchiveDecodeAlignedSize(FIELD_GEAR_OVERLAY_ARCHIVE_INDEX));
        HeapFree(pQueueBackup);
    }

    SetGeomOffset(0xA0, 0x70);
    SetGeomScreen(g_Scene.sceneScrZ);
    FieldPartyAllocateSkinDataBuffers();
    nRequestCode = g_FieldRequestCode;
    if (nRequestCode == 1) {
        g_GamePartyMemberSkins[2] = 0xFF;
        g_GamePartyMemberSkins[1] = 0xFF;
        g_GamePartyMemberSkins[0] = 0xFF;
        g_GamePartyUsesGearSkins = 0;
        g_GamePartyQueuedSkinKind = 0;
        GamePartySyncSkinData();
        GamePartySyncStreamedData();
        FieldRenderSync();
        g_FieldMapTransitionGate = 0;
        g_FieldDisableActorRender = 1;
    } else {
        for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
            if (g_GamePartyMemberSkins[i] == 0xFF) {
                continue;
            }
            pSkinData = HeapAlloc(ArchiveDecodeAlignedSize(g_GamePartyMemberSkins[i] + 5), 1);
            ArchiveReadFileToBuffer(g_GamePartyMemberSkins[i] + 5, pSkinData, 0, 0x80);
            ArchiveCdDataSync(0);
            LZSSDecompress(pSkinData, g_PartyDataBuffers[i]);
            HeapFree(pSkinData);
        }
        FieldScriptRunFirstActorRoutine3();
        FieldRenderSync();
    }
    g_FieldRequestCode = 0xFF;
    FieldLoadFont();
    g_FieldPendingRequestCount = 0;
}
#endif















// Quad rendering
// --------------------
void FieldClampPolyFT4UVs(POLY_FT4* poly, short u0, short v0, short u1, short v1, short u2, short v2, short u3, short v3) {
    if (u0 < 0) u0 = 0;
    if (u1 < 0) u1 = 0;
    if (u2 < 0) u2 = 0;
    if (u3 < 0) u3 = 0;
    if (v0 < 0) v0 = 0;
    if (v1 < 0) v1 = 0;
    if (v2 < 0) v2 = 0;
    if (v3 < 0) v3 = 0;
    
    if (u0 >= FIELD_TEXTURE_UV_COUNT) u0 = FIELD_TEXTURE_UV_MAX;
    if (u1 >= FIELD_TEXTURE_UV_COUNT) u1 = FIELD_TEXTURE_UV_MAX;
    if (u2 >= FIELD_TEXTURE_UV_COUNT) u2 = FIELD_TEXTURE_UV_MAX;
    if (u3 >= FIELD_TEXTURE_UV_COUNT) u3 = FIELD_TEXTURE_UV_MAX;
    if (v0 >= FIELD_TEXTURE_UV_COUNT) v0 = FIELD_TEXTURE_UV_MAX;
    if (v1 >= FIELD_TEXTURE_UV_COUNT) v1 = FIELD_TEXTURE_UV_MAX;
    if (v2 >= FIELD_TEXTURE_UV_COUNT) v2 = FIELD_TEXTURE_UV_MAX;
    if (v3 >= FIELD_TEXTURE_UV_COUNT) v3 = FIELD_TEXTURE_UV_MAX;

    poly->u0 = u0;
    poly->v0 = v0;
    poly->u1 = u1;
    poly->v1 = v1;
    poly->u2 = u2;
    poly->v2 = v2;
    poly->u3 = u3;
    poly->v3 = v3;
}

extern u_short D_800ADE30[]; // X0,Z0 -> X3,Z3 positions per direction
extern u_char D_800ADE70[];  // U0,V0 -> U3,V3s per direction
extern Quad D_800B0FEC[];

// Best attempt: 77.28% (568 bytes; retail 560, 142 vs 140 insns).
// The body is structurally retail's. The residual is ONE extra strength-reduced
// giv, the block move's LIMIT (pPoly + 0x20 == quad + 0x40). Retail keeps two
// givs, s0 = the Quad and s1 = &quad->polys[0], both +0x70, and recomputes
// "addiu t0,s1,32" inside the loop; our compile gives the limit its own register
// (s1 = quad+0x40, +0x70), bases the vertex stores off it with negative offsets
// and needs a tenth callee-saved slot, so the uv+7 pointer is spilled
// (frame 0x58 vs 0x50).
// Tried, each measured: pQuad->polys[0] inline (77.28), a POLY_FT4* pPoly local
// (77.28, same code), a POLY_FT4* pNextPoly for the copy (77.28), a SVECTOR*
// pVertex for the vertices (77.28), vy=0 before vx, retail's store order (73.31),
// D_800B0FEC[i] indexed (73.51, 668 bytes), pPoly++ in the for-update (rejected:
// POLY_FT4's stride is 0x28, not the quad's 0x70, so that body is wrong code).
// One 4-minute permuter run reached 81.72 by taking &pQuad in the last vertex
// store, which puts pQuad in memory: gcc then stops strength-reducing it and
// derives &polys[0] from the reload instead, so it is not retail either.
//
// Round 426 (redo): the m2c draft and the retail asm agree that retail stores
// vy = 0 FIRST in each vertex group (this body stores it second); that order
// measures 73.31 / 572 bytes / 143 insns. New mechanism fact: gcc re-bases EVERY
// quad-relative store in the loop onto the LAST address it assigns, not onto the
// quad - deleting the copy loop alone makes the base "quad+0x2E", i.e. the
// pPoly->clut store, with all 12 vertex stores as negative displacements off it,
// so the limit giv is not the cause, it is the latest link in one combine_givs
// chain. Retail keeps add_val 0 (the quad) plus a second chain at +0x20, which is
// what this C cannot express: pPoly is folded into "quad + 0x20" and every
// address in the loop then shares one base. Least-bad variant measured: replacing
// the eight inline uv arguments with "u_char* pUV = &D_800ADE70[i * 8];" and
// pUV[0..7] gives 78.04 / frame 0x48 (one saved register fewer, D_800ADE70
// rematerialised per iteration) but loses retail's second ADE70 pointer, so the
// body below (retail-shaped everywhere but the one giv) is the one parked.
// Round 551 (redo, re-measured): 77.28% / 568 bytes / 142 insns, retail 560 / 140.
// Round 551 added three measurements, none of them the residual: the quad-based copy
// `pQuad->polys[1] = pQuad->polys[0];` and the reversed declaration order
// (`pPoly, pQuad, i`) are BYTE-IDENTICAL to this body, and the matched neighbour
// FieldInitShadowQuad's idiom (`POLY_FT4* pPoly2 = &pQuad->polys[1];` taken early,
// copy as `*pPoly2 = *pPoly;`) is WORSE: 76.96 / 572 / 143.
// Round 551 register census, the whole residual in one line: retail keeps NINE of
// the ten loop values its own source must produce - i, quad(+0), poly(+0x20),
// ADE30+0, ADE30+0xE, ADE70+0, ADE70+7 - plus the two table bases hoisted as
// invariants (ADE30, ADE70), and it RECOMPUTES the block move's limit
// `addiu t0,s1,32` every iteration. Our compile ranks the limit giv (quad+0x40)
// above ADE70+7, so ADE70+7 spills to 0x28(sp) (2 lw + 1 sw per iteration, the 4
// extra instructions) and every quad-relative store in the loop is re-based onto
// quad+0x40 with negative displacements. The flip is in loop.c's giv benefit
// ranking, not in the source spelling: both bodies offer the same 10 candidates.
// Round 596 (redo, re-measured 77.28 / 568 / 142). Preset confirmed Default:
// 2.6.0 is byte-identical (77.28), cdk 71.57, -O3 32.96. Mechanism read off the
// compiled .s, one link deeper than round 426: the block move's source pseudo IS
// this iteration's pPoly, so local-alloc reuses it as the moving pointer
// ("addu $16,$18,32" at the loop top, "addu $16,$16,16" inside the move) and
// buys retail's whole 4-insn copy setup (move a2,s1 / addiu v1,s1,40 /
// move a3,v1 / addiu t0,s1,32) with ONE "addu $6,$18,72". Because that pseudo is
// then mutated inside the loop, loop.c cannot make pPoly a giv, and the saved
// slot goes to the move's LIMIT (quad+0x40) instead, which becomes the base of
// every quad-relative store with negative displacements and pushes ADE70+7
// (4 insns/iter) onto the stack. Retail keeps pPoly as a giv (+0x70, which the
// code cannot distinguish from a second biv) and recomputes the limit. Flipping
// it needs pPoly to have ONE set per iteration, which no struct-copy spelling
// reaches. Measured this round, each worse: "do { } while (0);" before the copy
// 76.49 / 572 / 143; "u_char* pUV = &D_800ADE70[i * 8]" with pUV[0..7] 78.04 /
// 500 / 125 (higher percentage but 15 insns SHORT of retail - sequential loads,
// retail's 0,1,3,2 order and its two ADE70 givs are gone, so not a candidate);
// "pPoly = &D_800B0FEC[i].polys[0]" 79.26 / 600 / 150 (loop.c then makes the
// poly chain a SECOND biv, bases the vertices on quad+0x1C and spills the ADE70
// base). cse does NOT unify that indexed spelling with pQuad, so the two chains
// are independent - the one new fact this round, and the direction to retry from.
// Round 636 (redo, re-measured 77.28 / 568 / 142): closed the two directions the
// levers.md entry for this function left open. (1) -G0 is BYTE-IDENTICAL to -G8, so
// the residual is not address formation / the gp base (2.6.0 is byte-identical too,
// cdk 71.57, -O3 32.96). (2) "frame a retry from an independent giv per chain" is
// UNSPELLABLE here: a Quad stride (0x70) is not a multiple of sizeof(POLY_FT4)
// (0x28), so pPoly cannot be its own induction variable advanced in the for-update;
// every spelling is either a per-iteration recompute (pPoly = &pQuad->polys[0],
// which local-alloc then reuses inside the block move - this body) or an i-indexed
// chain: making only the COPY indexed (D_800B0FEC[i].polys[1] = D_800B0FEC[i].polys[0])
// measures 75.77 / 608 / 152 and the full indexed pPoly 79.26 / 600 / 150.
// Also measured dead earlier: block-move limit spells, a do{}while(0) barrier before
// the copy (76.49), pNextPoly / SVECTOR* pVertex / pQuad->polys[0] inline (all
// 77.28, same code), one permuter run (81.72 only by taking &pQuad into memory,
// which is not retail).
// Round 651 (redo, re-measured 77.28 / 568 / 142). Three levers measured and all
// worse or identical, so the accounting above stands. (1) The loop.c goto form
// (if (i < 4) { ... i++; pQuad++; if (i < 4) goto; } - no NOTE_INSN_LOOP_BEG, so
// loop.c hoists and strength-reduces nothing) is 56.10 / 536 / 134: it drops the
// four index chains retail keeps, so it is not the direction. (2) "pPoly2 =
// &pQuad->polys[1]" (+0x28) with "*pPoly2 = *pPoly" is 76.96 / 572 / 143 - it
// removes the ADE70+7 spill and lands on retail's exact size, but the block move
// still ties its source to pPoly ("lw v0,0(s0)" ... "addiu s0,s0,16") and the
// vertex stores stay re-based on quad+0x40, so the size came from a different
// trade, not from retail's shape. (3) "pQuad->polys[1] = pQuad->polys[0]" instead
// of "pPoly[1] = pPoly[0]" is byte-identical to (the parked body) - 77.28 / 568 /
// 142 - cse unifies it with pPoly as expected. The one mechanism left: retail's
// block move walks a FRESH pseudo ("move a2,s1") while every spelling here ties
// the source to pPoly's register, which is what forces the limit (quad+0x40) to
// become the surviving giv; no source spelling tried so far rejects that tie.
// Best 77.28% / 568 bytes / 142 insns (retail 560 / 140; the round-651 levers.md
// note's "retail 572 / 143" is the pPoly2 variant's size, not retail's). Re-measured
// this round after un-parking: identical, and m2c_draft's transcription is the same
// body (it confirms retail stores vy = 0 before vx per vertex and that the block
// move's limit is pPoly + 0x20) - the vy-first order was measured at 73.31 in round
// 426, so it is not the residual. twin_for: no twin.
// Round 692 (redo, re-measured 77.28 / 568 bytes / 142 insns; retail 560 / 140, frame 0x58 vs 0x50).
// Two facts read off the compiled .s of this body, so nobody re-derives them.
// (1) The body is CORRECT code: the block move takes pPoly's register (the base
// pseudo / movstr-source merge of the lever), and the visible price is
// "addiu s0,s2,32" re-forming the poly pointer in the LOOP HEAD every iteration,
// where retail initialises it once in its preheader and advances it +0x70 with the
// quad (retail's pPoly is a giv with two sets, which is exactly what stops
// combine_regs merging the movstr source into it; ours has one set because the
// merge already happened - that is the circle no copy spelling breaks, since the
// only statement that could use pPoly after the copy, SetSemiTrans, would then miss
// polys[1] and be wrong code).
// (2) The 142 vs 140 is fully accounted: +1 loop-head addiu, +3 for ADE70+7 spilled
// to 0x28(sp) (2 lw + 1 sw per iteration), -3 of retail's four-instruction copy
// setup (addiu v1,s1,40 / move a3,v1 / move a2,s1 / addiu t0,s1,32), which our
// single "addiu a2,s2,72" buys back, +1 prologue/epilogue for that spill slot.
// Retail keeps nine loop-live values (quad, quad+0x20, i, ADE30, ADE30+i*16,
// ADE30+0xE+i*16, ADE70, ADE70+i*8, ADE70+7+i*8) in its nine callee-saved registers;
// ours has a tenth (the quad+0x40 vertex base == block limit) and loses
// ADE70+7+i*8 to the stack. Not a spelling: parted on bytes, so any retry must
// reach 560 / 140, and every objdiff-preferred body here is 500/125, 600/150 or
// 608/152.
// Round 693 (redo, re-measured 77.28 / 568 / 142; retail 560 / 140, frame 0x58 vs 0x50).
// m2c_draft re-run: same body, and it confirms retail stores vy = 0 FIRST per vertex
// and that the block move walks a FRESH pseudo ("var_a2 = var_s1"); nothing new.
// Five new measurements, all the same wall one link further:
// (1) "u_char* pUV = &D_800ADE70[i * 8]; u_char* pUVLast = pUV + 7" with pUV[0..6] and
//     pUVLast[0] for the eighth argument -> 78.04 / 500 / 125, byte-identical to the
//     single-pUV spelling: cse folds pUVLast into pUV, so retail's second ADE70 giv
//     (fp = ADE70+7+8i) never comes back and 15 instructions go missing.
// (2) "POLY_FT4 tmp; tmp = pPoly[0]; pPoly[1] = tmp;" -> 65.12 / 644 / 161: the
//     temporary defeats expand_block_move's quota loop, so no.
// (3) "do { } while (0);" after SetPolyFT4 -> 76.89 / 576 / 144.
// (4) the same barrier BETWEEN the vertex stores and setRGB0 -> 80.72 / 572 / 143,
//     the highest percentage any retail-shaped body has reached (rounds 596/636/651
//     called 77.28 the ceiling). Mechanism: the combine chain re-bases on the LAST
//     store, "addiu s1,s2,46" (quad+0x2E == pPoly->clut), so all twelve vertex stores
//     become NEGATIVE displacements off it and ADE70+7 still spills ("sw t0,40(sp)").
//     A barrier can move which address the one chain is based on; it cannot split the
//     chain into retail's two givs (quad for the vertices, quad+0x20 for the poly).
//     Parked body stays the 77.28 one: 572/143 can never link, and quad+0x2E is not
//     an address retail keeps in a register.
// (5) preset: gcc-2.7.2-cdk with -G0 is 71.57, identical to cdk at -G8, so the
//     residual is not address formation (2.7.2 -G0 and 2.6.0 are byte-identical too).
// Round 732 (redo, re-measured 77.28 / 568 / 142; retail 560 / 140, frame 0x58 vs 0x50) - the round-693 accounting stands unchanged. The two known-best shapes do NOT compose: pPolyNext (POLY_FT4* pPolyNext = &pQuad->polys[1], copy as *pPolyNext = *pPoly, the 76.96/572/143 shape) PLUS the do{}while(0) barrier between the last vertex store and setRGB0 (the 80.72/572/143 shape) measures 73.66 / 584 / 146 - two spills (ADE70+7 and the ADE70 base) and the vertex chain re-based on quad+0x2E again, so the barrier's 80.72 was a tie-break inside one combine chain, not a step toward retail's two givs.
// Round 753 (redo): best is now 81.94% / 596 bytes / 149 insns (retail 560 / 140). NEW best percentage for this function (previous ceiling 80.72 / 572 and the retail-shaped 77.28 / 568).
// The lever that moved it: give pPoly its OWN induction variable instead of recomputing it from pQuad
//   for (i = 0, pQuad = D_800B0FEC, pPoly = pQuad->polys; i < 4; i++, pQuad++, pPoly = (POLY_FT4*)((u8*)pPoly + sizeof(Quad)))
//   -> quad+0x20 is now a loop BIV (bumped +0x70 in the latch, the preheader keeps addu v0,quad,0x20), so the
//   movstr source can no longer coalesce into it and retail's 'move a2,s1' shape appears. 77.28 -> 81.94.
// Not enough: the loop still carries FOUR quad-family registers where retail has two (quad, quad+0x1C as the
// vertex base, quad+0x20 the new biv, quad+0x40 the block-move limit), so ADE70's base AND ADE70+7 both spill
// (frame 0x60) and the poly field stores are still re-based onto quad+0x40 with negative displacements, where
// retail uses s1 = quad+0x20 with POSITIVE offsets and recomputes the limit per iteration ('addiu t0,s1,32').
// Also measured this round, no change: 'SVECTOR* pVertex' advanced by sizeof(Quad) as a second biv next to the
// pPoly one is BYTE-IDENTICAL to this body (cse unifies it with pQuad->vertices, 'addu $16,$20,28' = quad+0x1C
// comes back), so the vertex base cannot be made a biv either.
// Round 761 (redo): re-measured 81.94 / 596 bytes / 149 insns (retail 560 / 140, frame 0x60 vs 0x50). The
// register census below is now read off the compiled .s, so the residual is exact: the four quad-family givs are
// $20 = quad (biv, +0x70), $18 = quad+0x20 (the pPoly biv, +0x70), $16 = quad+0x1C (the twelve vertex stores
// re-based onto their LAST address) and $17 = quad+0x40 (the movstr limit). Retail keeps only the first two and
// recomputes the limit inline ('addiu t0,s1,32'), which is why it has a register for ADE70+7 and we spill both
// ADE70 base and ADE70+7 to 48(sp)/40(sp). The ADE30/ADE70 sides are already IDENTICAL to retail ($21/$23 = ADE30
// invariant + giv, fp = ADE30+0xE giv), so the whole two-register deficit is those two quad-derived givs.
// Measured this round, each worse: 'pQuad->polys[1] = pQuad->polys[0]' in this shape 81.75 / 596 / 149; explicit
// 'u_char* pUV = D_800ADE70; u_char* pUVEnd = D_800ADE70 + 7' bivs for the eight UV arguments 75.54 / 588 / 147;
// 'do { } while (0);' between the last vertex store and setRGB0 79.48 / 592 / 148 (it reorders statements only -
// the preheader's four 'addu' givs are unchanged).
// Round 774 (redo): re-measured 81.94 / 596 bytes / 149 insns (retail 560 / 140) and finally took the cc1 dump
// the round-753 note asked for (the unit's own cc1 with -dL; loop.c writes build/src/field/main/misc4.c.i.loop).
// The residual is exact and it is loop.c, not the spelling. Retail registered NO dest-address givs for either field
// chain: its 12 vertex stores are 'sh ..,N(s0)' with s0 = the pQuad biv and N = 0..0x1C, and its 6 poly stores are
// 'sb/sh ..,N(s1)' with s1 = the pPoly biv and N = 4..0x16, ALL POSITIVE. Ours registers 11 dest givs for the quad biv
// (dump: 'Insn N: dest address src reg 73 ... mult 1 add 2|4|8|10|12|16|18|20|24|26|28') and 6 for the poly biv
// (add 4|5|6|14|22|32), and combine_givs merges each set into its LARGEST add_val ('giv at 141 combined with giv at
// 156', 'giv at 334 reduced to (reg:SI 208)'), so the vertex chain bases on quad+0x1C and the poly chain on
// poly+0x20 = quad+0x40. That is the whole 4-vs-2 quad-register count, and those two surplus registers are what spill
// retail's second ADE70 pointer ('lw t0,40(sp)' twice per iteration, frame 0x60 vs 0x50).
// Measured this round: retail's own per-vertex store order (vy = 0 first) in THIS 2-biv shape is 75.17 / 596 / 149,
// so the store order is not an independent axis here (the giv set is identical, only the combine tie-break moves).
// What the dump rules out for the next agent: no respelling of 'pQuad->vertices[k].vx = ...' can reach retail's
// base-plus-positive-displacement form, because the loop's base IS the combine survivor and the survivor is always the
// largest add_val of the chain; the only shape that reaches it is one where loop.c records no dest givs for that biv
// at all, which no struct-field spelling tried in rounds 426-774 produces.
// (loop.c giv residual, see rounds 753-774)
// New best 87.39% / 552 bytes (retail 560 / 140); was 81.94 / 596. pPoly is the only biv and pQuad is derived from it inside the loop,
// so loop.c no longer builds the four quad-family registers. Residual: the block-copy limit (pPoly + 0x20) becomes a reduced giv and every store is a negative
// displacement from it (s0), where retail stores vertices at 0..0x1C off s0 = pQuad and poly fields at 4..0x16 off s1 = pPoly and computes t0 = s1 + 0x20
// inline. Measured: copy spelled via pPoly/pQuad/memcpy is byte-identical; a pNext local 86.46; D_800B0FEC[i] copy 81.5-84.6; 2D array spellings of
// D_800ADE30/70 reach 140 insns but index through the symbol (59.8). The do/while(0) before setRGB0 is worth 1.7 points and is a probe, not source.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/field/nonmatchings/main/misc4", func_8007A5C4);
#else
void func_8007A5C4(void) {
    int i;
    Quad* pQuad;
    POLY_FT4* pPoly;

    for (i = 0, pPoly = D_800B0FEC[0].polys; i < 4; i++, pPoly = (POLY_FT4*)((u8*)pPoly + sizeof(Quad))) {
        pQuad = (Quad*)((u8*)pPoly - sizeof(SVECTOR) * 4);
        SetPolyFT4(pPoly);
        pQuad->vertices[0].vx = D_800ADE30[i * 8 + 0];
        pQuad->vertices[0].vy = 0;
        pQuad->vertices[0].vz = D_800ADE30[i * 8 + 1];
        pQuad->vertices[1].vx = D_800ADE30[i * 8 + 2];
        pQuad->vertices[1].vy = 0;
        pQuad->vertices[1].vz = D_800ADE30[i * 8 + 3];
        pQuad->vertices[2].vx = D_800ADE30[i * 8 + 4];
        pQuad->vertices[2].vy = 0;
        pQuad->vertices[2].vz = D_800ADE30[i * 8 + 5];
        pQuad->vertices[3].vx = D_800ADE30[i * 8 + 6];
        pQuad->vertices[3].vy = 0;
        pQuad->vertices[3].vz = D_800ADE30[i * 8 + 7];
        do { } while (0);
        setRGB0(pPoly, 0x80, 0x80, 0x80);

        FieldClampPolyFT4UVs(pPoly,
            D_800ADE70[i * 8 + 0], D_800ADE70[i * 8 + 1] + 0xC0,
            D_800ADE70[i * 8 + 2], D_800ADE70[i * 8 + 3] + 0xC0,
            D_800ADE70[i * 8 + 4], D_800ADE70[i * 8 + 5] + 0xC0,
            D_800ADE70[i * 8 + 6], D_800ADE70[i * 8 + 7] + 0xC0);

        SetSemiTrans(pPoly, 1);
        pPoly->tpage = GetTPage(0, 2, 0x280, 0x1C0);
        pPoly->clut = GetClut(0x100, 0xF2);

        pPoly[1] = pPoly[0];
    }
}
#endif







extern SVec4 g_FieldTableQuadVertexXs[]; // X0 -> X3 positions
extern SVec4 g_FieldTableQuadVertexZs[]; // Y0 -> Y3 positions
extern SVec4 g_FieldTableQuadTextureUs[]; // U0 -> U3s
extern SVec4 g_FieldTableQuadTextureVs[]; // V0 -> V3s

// Texture / Clut stuff
extern short g_FieldTableQuadTexParams[];
extern short D_800ADE02[];
extern short D_800ADE04[];
extern short D_800ADE06[];
extern short D_800ADE08[];
extern short D_800ADE0A[];

// Compass primitive initialization?
void FieldInitTableQuad(Quad* pPart, int x, int y, int tex) {
    int nIndexTex;
    POLY_FT4* pNextPoly;
    char _pad[0x88];

    pNextPoly = &pPart->polys[1]; 
    SetPolyFT4(&pPart->polys[0]);
    
    nIndexTex = tex * FIELD_TABLE_QUAD_TEX_PARAM_COUNT,

    // Set Position 0, 1, 2, and 3
    pPart->vertices[0].vx = g_FieldTableQuadVertexXs[x].x;
    pPart->vertices[0].vy = 0x0;
    pPart->vertices[0].vz = g_FieldTableQuadVertexZs[y].x;

    pPart->vertices[1].vx = g_FieldTableQuadVertexXs[x].y;
    pPart->vertices[1].vy = 0;
    pPart->vertices[1].vz = g_FieldTableQuadVertexZs[y].y;

    pPart->vertices[2].vx = g_FieldTableQuadVertexXs[x].z;
    pPart->vertices[2].vy = 0;
    pPart->vertices[2].vz = g_FieldTableQuadVertexZs[y].z;

    pPart->vertices[3].vx = g_FieldTableQuadVertexXs[x].w;
    pPart->vertices[3].vy = 0;
    pPart->vertices[3].vz = g_FieldTableQuadVertexZs[y].w;
    
    setRGB0(&pPart->polys[0], 0x80, 0x80, 0x80);
    
    pPart->polys[0].tpage = GetTPage(
        g_FieldTableQuadTexParams[nIndexTex], 
        D_800ADE02[nIndexTex], 
        D_800ADE04[nIndexTex], 
        D_800ADE06[nIndexTex]
    );
    
    pPart->polys[0].clut = GetClut(D_800ADE08[nIndexTex], D_800ADE0A[nIndexTex]);
    
    FieldClampPolyFT4UVs(&pPart->polys[0], 
        g_FieldTableQuadTextureUs[x].x, g_FieldTableQuadTextureVs[y].x, 
        g_FieldTableQuadTextureUs[x].y, g_FieldTableQuadTextureVs[y].y, 
        g_FieldTableQuadTextureUs[x].z, g_FieldTableQuadTextureVs[y].z, 
        g_FieldTableQuadTextureUs[x].w, g_FieldTableQuadTextureVs[y].w
    );

    *pNextPoly = pPart->polys[0];
}

// Actor primitive initialization
void FieldInitShadowQuad(Quad* pQuad) {
    POLY_FT4* pPoly;
    POLY_FT4* pPoly2;

    pPoly = &pQuad->polys[0];
    pPoly2 = &pQuad->polys[1];
    
    SetPolyFT4(pPoly);
    pQuad->vertices[3].vx = -FIELD_SHADOW_QUAD_HALF_SIZE;
    pQuad->vertices[3].vz = -FIELD_SHADOW_QUAD_HALF_SIZE;
    pQuad->vertices[3].vy = 0;

    pQuad->vertices[2].vx = FIELD_SHADOW_QUAD_HALF_SIZE;
    pQuad->vertices[2].vy = 0;
    pQuad->vertices[2].vz = -FIELD_SHADOW_QUAD_HALF_SIZE;

    pQuad->vertices[1].vx = -FIELD_SHADOW_QUAD_HALF_SIZE;
    pQuad->vertices[1].vy = 0;
    pQuad->vertices[1].vz = FIELD_SHADOW_QUAD_HALF_SIZE;

    pQuad->vertices[0].vx = FIELD_SHADOW_QUAD_HALF_SIZE;
    pQuad->vertices[0].vy = 0;
    pQuad->vertices[0].vz = FIELD_SHADOW_QUAD_HALF_SIZE;

    setRGB0(&pQuad->polys[0], 0x80, 0x80, 0x80);
    pQuad->polys[0].tpage = GetTPage(0, 2, 0x280, 0x1E0);
    pQuad->polys[0].clut = GetClut(0x100, 0xF3);
    SetSemiTrans(&pQuad->polys[0], 1);

    pPoly->v0 = 0xE0;
    pPoly->v1 = 0xE0;
    pPoly->u0 = 0;
    pPoly->u1 = 0xF;
    pPoly->u2 = 0;
    pPoly->v2 = 0xEF;
    pPoly->u3 = 0xF;
    pPoly->v3 = 0xEF;
    
    *pPoly2 = *pPoly;
}

void FieldRenderQuad(u_long* ot, Quad* pQuad, MATRIX* pMatTransform, int renderContext) {
    long nInterpolation;
    long nFlag;
    POLY_FT4* pPoly;

    pPoly = &pQuad->polys[renderContext];
    PushMatrix();

    // Set our GTE transform matrix (RTM and TRV)
    SetRotMatrix(pMatTransform);
    SetTransMatrix(pMatTransform);

    // Transform our vertices to screen coordinates
    RotAverage4(
        &pQuad->vertices[0], &pQuad->vertices[1], &pQuad->vertices[2], &pQuad->vertices[3], 
        (long*)&pPoly->x0, (long*)&pPoly->x1, (long*)&pPoly->x2, (long*)&pPoly->x3, 
        &nInterpolation, &nFlag
    );

    // Queue our primitive for rendering
    addPrim(ot + 1, pPoly);

    PopMatrix();
}

void FieldRenderQuadScreenRect(u_long* ot, Quad* pQuad, MATRIX* pMatTransform, int renderContext) {
    int nInterpolation;
    int nFlag;
    int nPosY;
    int nPosX1;
    POLY_FT4* pPoly;
    int nPosX2;

    pPoly = &pQuad->polys[renderContext];
    PushMatrix();

    // Set our GTE transform matrix (RTM and TRV)
    SetRotMatrix(pMatTransform);
    SetTransMatrix(pMatTransform);

    // Transform our vertices to screen coordinates
    RotAverage4(
        &pQuad->vertices[0], &pQuad->vertices[1], &pQuad->vertices[2], &pQuad->vertices[3], 
        (long*)&pPoly->x0, (long*)&pPoly->x1, (long*)&pPoly->x2, (long*)&pPoly->x3, 
        &nInterpolation, &nFlag
    );
    
    nPosX1 = (pPoly->x3 + pPoly->x2) / 2;
    nPosY = pPoly->y3;

    nPosX2 = nPosX1 + 8;
    nPosX1 = nPosX1 - 8;
    setXY4(pPoly,
        nPosX1, nPosY - 10,
        nPosX2, nPosY - 10,
        nPosX1, nPosY,
        nPosX2, nPosY
    );
    
    // Queue our primitive for rendering
    addPrim(ot + 1, pPoly);

    PopMatrix();
}


// Controller stuff
// --------------------
extern s32 g_pFieldControllerBuffer1;
extern s32 g_pFieldControllerBuffer2;

extern u_short g_FieldMouseSpeedX;
extern u_short g_FieldMouseSpeedY;
extern s32 g_FieldMouseLimitMinX;
extern s32 g_FieldMouseLimitMinY;
extern s32 g_FieldMouseLimitMaxX;
extern s32 g_FieldMouseLimitMaxY;
extern int g_FieldMousePositionsX[2];
extern int g_FieldMousePositionsY[2];

void FieldSetControllerBuffers(void* controllerBuffer1, void* controllerBuffer2) {
    g_pFieldControllerBuffer1 = controllerBuffer1;
    g_pFieldControllerBuffer2 = controllerBuffer2;
}

void FieldSetMouseLimits(int arg0, int arg1, int arg2, int arg3) {
    g_FieldMouseLimitMinX = arg0 * g_FieldMouseSpeedX;
    g_FieldMouseLimitMaxX = arg1 * g_FieldMouseSpeedX;
    g_FieldMouseLimitMinY = arg2 * g_FieldMouseSpeedY;
    g_FieldMouseLimitMaxY = arg3 * g_FieldMouseSpeedY;
}

void FieldSetMouseSpeed(u_short xSpeed, u_short ySpeed) {
    g_FieldMouseSpeedX = xSpeed;
    g_FieldMouseSpeedY = ySpeed;
}

void FieldSetMousePosition(int mouseIndex, int xMovement, int yMovement) {
    g_FieldMousePositionsX[mouseIndex] = xMovement * g_FieldMouseSpeedX;
    g_FieldMousePositionsY[mouseIndex] = yMovement * g_FieldMouseSpeedY;
}

void FieldUpdateMousePosition(int controllerIndex);

int FieldGetMouseState(int controllerIndex, int* pOut) {
    s8** pPad;

    FieldUpdateMousePosition(controllerIndex);
    pOut[0] = g_FieldMousePositionsX[controllerIndex] / g_FieldMouseSpeedX;
    pPad = (s8**)&g_pFieldControllerBuffer1;
    pOut[1] = g_FieldMousePositionsY[controllerIndex] / g_FieldMouseSpeedY;
    pOut[2] = -0x100;
    pOut[3] = ((s8**)&g_pFieldControllerBuffer1)[controllerIndex][4];
    pOut[4] = pPad[controllerIndex][5];
    if (!((s8**)&g_pFieldControllerBuffer1)[controllerIndex][0]
        && ((s8**)&g_pFieldControllerBuffer1)[controllerIndex][1] == FIELD_PAD_TYPE_MOUSE) {
        pOut[2] = ~pPad[controllerIndex][3] & 0xC;
    }
}

void FieldUpdateMousePosition(int controllerIndex) {
    if (((s8**)&g_pFieldControllerBuffer1)[controllerIndex][0] == 0
        && ((s8**)&g_pFieldControllerBuffer1)[controllerIndex][1] == FIELD_PAD_TYPE_MOUSE) {
        g_FieldMousePositionsX[controllerIndex] += ((s8**)&g_pFieldControllerBuffer1)[controllerIndex][4];
        g_FieldMousePositionsY[controllerIndex] += ((s8**)&g_pFieldControllerBuffer1)[controllerIndex][5];
        if (g_FieldMousePositionsX[controllerIndex] > g_FieldMouseLimitMaxX) {
            g_FieldMousePositionsX[controllerIndex] = g_FieldMouseLimitMaxX;
        } else if (g_FieldMousePositionsX[controllerIndex] < g_FieldMouseLimitMinX) {
            g_FieldMousePositionsX[controllerIndex] = g_FieldMouseLimitMinX;
        }
        if (g_FieldMousePositionsY[controllerIndex] > g_FieldMouseLimitMaxY) {
            g_FieldMousePositionsY[controllerIndex] = g_FieldMouseLimitMaxY;
        } else if (g_FieldMousePositionsY[controllerIndex] < g_FieldMouseLimitMinY) {
            g_FieldMousePositionsY[controllerIndex] = g_FieldMouseLimitMinY;
        }
    }
}

// Returns the Y of the point on the plane spanned by pA/pB/pC whose X/Z is pOut's
void FieldGetTrianglePlaneHeight(SVECTOR* pA, SVECTOR* pB, SVECTOR* pC, SVECTOR* pOut, VECTOR* pNormal) {
    VECTOR nB;
    VECTOR nC;
    VECTOR v;

    v.vx = pB->vx - pA->vx;
    v.vy = pB->vy - pA->vy;
    v.vz = pB->vz - pA->vz;
    VectorNormal(&v, &nB);

    v.vx = pC->vx - pA->vx;
    v.vy = pC->vy - pA->vy;
    v.vz = pC->vz - pA->vz;
    VectorNormal(&v, &nC);

    OuterProduct12(&nB, &nC, pNormal);
    if (pNormal->vy == 0) {
        pOut->vy = 0;
    } else {
        pOut->vy = pA->vy + (-(pNormal->vx * (pOut->vx - pA->vx)) - pNormal->vz * (pOut->vz - pA->vz)) / pNormal->vy;
    }
}

typedef struct {
    /* 0x0 */ s16 v0;
    /* 0x2 */ s16 v1;
    /* 0x4 */ s16 v2;
    /* 0x6 */ s16 n0; // Neighbour across the v0-v1 edge
    /* 0x8 */ s16 n1; // ... across v1-v2
    /* 0xA */ s16 n2; // ... across v2-v0
    /* 0xC */ u_char material;
    /* 0xD */ s8 stepHeight;
} FieldWalkmeshTriangleRecord; // Size: 0xE

typedef struct {
    /* 0x0 */ s16 vx;
    /* 0x2 */ s16 vy;
    /* 0x4 */ s16 vz;
    /* 0x6 */ u_short pad6;
} FieldWalkmeshVertexRecord; // Size: 0x8

extern FieldWalkmeshTriangleRecord* g_FieldWalkmeshTriangles[];
extern FieldWalkmeshVertexRecord* g_FieldWalkmeshVertices[];
extern s32 D_800AFB44[];

// Returns the index of the walkmesh triangle containing (x, z), writing the point on it to pOut
int func_8007B1C4(int x, int z, int nWalkmesh, SVECTOR* pOut, VECTOR* pNormal) {
    VECTOR unusedWork[3]; // the original reserves 0x30 bytes here that nothing touches
    SVECTOR v[3];
    SVECTOR ref;
    FieldWalkmeshTriangleRecord* pTri;
    FieldWalkmeshVertexRecord* pVerts;
    int nCount;
    int nRef;
    int n0;
    int n1;
    int n2;
    long nOpz[8]; // the original reserves eight words and uses three
    int i;

    ref.vx = x;
    ref.vy = 0;
    ref.vz = z;
    pTri = g_FieldWalkmeshTriangles[nWalkmesh];
    nCount = D_800AFB44[nWalkmesh];
    pVerts = g_FieldWalkmeshVertices[nWalkmesh];
    nRef = (x << 16) + z;

    for (i = 0; i < nCount; i++) {
        n0 = (pVerts[pTri[i].v0].vx << 16) + pVerts[pTri[i].v0].vz;
        n1 = (pVerts[pTri[i].v1].vx << 16) + pVerts[pTri[i].v1].vz;
        n2 = (pVerts[pTri[i].v2].vx << 16) + pVerts[pTri[i].v2].vz;

        gte_ldsxy3(n0, n1, nRef);
        gte_nclip();
        gte_stopz(&nOpz[0]);
        if (nOpz[0] < 0) {
            continue;
        }
        gte_ldsxy3(n1, n2, nRef);
        gte_nclip();
        gte_stopz(&nOpz[1]);
        if (nOpz[1] < 0) {
            continue;
        }
        gte_ldsxy3(n2, n0, nRef);
        gte_nclip();
        gte_stopz(&nOpz[2]);
        if (nOpz[2] < 0) {
            continue;
        }

        v[0].vx = pVerts[pTri[i].v0].vx;
        v[0].vy = pVerts[pTri[i].v0].vy;
        v[0].vz = pVerts[pTri[i].v0].vz;
        v[1].vx = pVerts[pTri[i].v1].vx;
        v[1].vy = pVerts[pTri[i].v1].vy;
        v[1].vz = pVerts[pTri[i].v1].vz;
        v[2].vx = pVerts[pTri[i].v2].vx;
        v[2].vy = pVerts[pTri[i].v2].vy;
        v[2].vz = pVerts[pTri[i].v2].vz;

        FieldGetTrianglePlaneHeight(&v[0], &v[1], &v[2], &ref, pNormal);
        pOut->vx = ref.vx;
        pOut->vy = ref.vy;
        pOut->vz = ref.vz;
        return i;
    }

    pOut->vx = 0;
    pOut->vy = 0;
    pOut->vz = 0;
    pNormal->vx = 0;
    pNormal->vy = 0;
    pNormal->vz = 0;
    return 0;
}

// 1 when the triangle pA/pB/pC winds consistently seen from pRef, -1 when it folds back
int FieldGetTriangleWindingSign(SVECTOR* pA, SVECTOR* pB, SVECTOR* pC, SVECTOR* pRef) {
    VECTOR v;
    VECTOR edge;
    VECTOR cross;

    v.vx = pB->vx - pA->vx;
    v.vy = 0;
    v.vz = pB->vz - pA->vz;
    edge.vx = pRef->vx - pA->vx;
    edge.vy = 0;
    edge.vz = pRef->vz - pA->vz;
    OuterProduct0(&v, &edge, &cross);
    if (cross.vy < 0) {
        return -1;
    }

    v.vx = pC->vx - pB->vx;
    v.vy = 0;
    v.vz = pC->vz - pB->vz;
    edge.vx = pRef->vx - pB->vx;
    edge.vy = 0;
    edge.vz = pRef->vz - pB->vz;
    OuterProduct0(&v, &edge, &cross);
    if (cross.vy >= 0) {
        v.vx = pA->vx - pC->vx;
        v.vy = 0;
        v.vz = pA->vz - pC->vz;
        edge.vx = pRef->vx - pC->vx;
        edge.vy = 0;
        edge.vz = pRef->vz - pC->vz;
        OuterProduct0(&v, &edge, &cross);
        return cross.vy >> 31;
    }
    return -1;
}

extern s16 g_FieldPolarVectorScale;

void FieldGetVec2FromPolar(IVEC3* pVec, int scale, int angle) {
    int nAngle = angle & FIELD_ANGLE_MASK;
    int nScale = (scale << 4) * g_FieldPolarVectorScale >> 12;
    int nScaled;

    pVec->x = rsin(nAngle) * nScale;
    /* dropping nScaled and folding it into the rcos multiply costs the s0/s1/s2 assignment, 97.88% */
    nScaled = nScale;
    nScale = rcos(nAngle);
    pVec->z = -(nScale * nScaled);
    pVec->y = 0;
}

int FieldGetVec2Angle(IVEC3* pVec) {
    return -ratan2(pVec->z, pVec->x) & FIELD_ANGLE_MASK;
}

long FieldGetVec2Magnitude(long, long);

int FieldGetWallEdgeDirection(s16 angle, SVECTOR* pPoints, VECTOR* pOut, s32 nFlags) {
    VECTOR v;
    VECTOR normal;
    int nAngle;
    short nWallAngle;
    short nResult;
    long nMagnitude;

    nAngle = (0xC00 - angle) & FIELD_ANGLE_MASK;
    nWallAngle = -ratan2(pPoints[1].vz - pPoints[0].vz, pPoints[1].vx - pPoints[0].vx);
    nWallAngle &= FIELD_ANGLE_MASK;
    nAngle = (nAngle + nWallAngle) & FIELD_ANGLE_MASK;
    nResult = nWallAngle;
    if ((u_int)(nAngle - 0x80) >= 0xF01) {
        pOut->vx = 0;
        pOut->vy = 0;
        pOut->vz = 0;
        return nWallAngle;
    }
    if (nAngle < 0x800) {
        v.vx = pPoints[0].vx - pPoints[1].vx;
        v.vy = 0;
        v.vz = pPoints[0].vz - pPoints[1].vz;
        nResult = (nWallAngle + 0x800) & FIELD_ANGLE_MASK;
    } else {
        v.vx = pPoints[1].vx - pPoints[0].vx;
        v.vy = 0;
        v.vz = pPoints[1].vz - pPoints[0].vz;
    }
    VectorNormal(&v, &normal);

    nMagnitude = FieldGetVec2Magnitude(pOut->vx >> 12, pOut->vz >> 12);
    pOut->vx = normal.vx * nMagnitude;
    pOut->vy = 0;
    pOut->vz = normal.vz * nMagnitude;

    return nResult;
}
int func_8007C694(VECTOR* pVec, VECTOR* pPos, ActorData* pActor, SVECTOR* pPoints, SVECTOR* pOut, int nMode);
int FieldGetWallEdgeDirection(s16 angle, SVECTOR* pPoints, VECTOR* pOut, s32 nFlags);
extern s32 g_FieldWalkOverrideActive;

int FieldProbeWalkmeshAtAngle(VECTOR* pVec, ActorData* pActor, SVECTOR* pPoints, s16 angle) {
    VECTOR v;
    SVECTOR out;
    VECTOR pad[2];  // dead: reproduces the original's 0x78 frame
    int nAngle;

    nAngle = angle & FIELD_ANGLE_MASK;
    v.vx = pVec->vx + rsin(nAngle) * 64;
    v.vz = pVec->vz - rcos(nAngle) * 64;
    if (func_8007C694(&v, &pActor->position, pActor, pPoints, &out, -1) == -1) {
        v.vx = pVec->vx;
        v.vy = pVec->vy;
        v.vz = pVec->vz;
        FieldGetWallEdgeDirection(angle, pPoints, &v, 0);
    } else {
        nAngle = angle - 0x100;
        nAngle &= FIELD_ANGLE_MASK;
        v.vx = pVec->vx + rsin(nAngle) * 64;
        v.vz = pVec->vz - rcos(nAngle) * 64;
        if (func_8007C694(&v, &pActor->position, pActor, pPoints, &out, -1) == -1) {
            v.vx = pVec->vx;
            v.vy = pVec->vy;
            v.vz = pVec->vz;
            FieldGetWallEdgeDirection(angle, pPoints, &v, 0);
        } else {
            nAngle = angle + 0x100;
            nAngle &= FIELD_ANGLE_MASK;
            v.vx = pVec->vx + rsin(nAngle) * 64;
            v.vz = pVec->vz - rcos(nAngle) * 64;
            if (func_8007C694(&v, &pActor->position, pActor, pPoints, &out, -1) == -1) {
                v.vx = pVec->vx;
                v.vy = pVec->vy;
                v.vz = pVec->vz;
                FieldGetWallEdgeDirection(angle, pPoints, &v, 0);
            } else {
                v.vx = pVec->vx;
                v.vy = pVec->vy;
                v.vz = pVec->vz;
            }
        }
    }

    if (func_8007C694(&v, &pActor->position, pActor, pPoints, &out, 0) == -1) {
        return -1;
    }
    if (pActor->scriptFlags.flags & 0x40000) {
        out.vy = *(u_short*)&pActor->scriptYPos;
    } else if ((out.vy << 16) < pActor->position.vy && g_FieldWalkOverrideActive == 0) {
        return -1;
    }
    v.vy = (out.vy << 16) - pActor->position.vy;
    pVec->vx = v.vx;
    pVec->vy = v.vy;
    pVec->vz = v.vz;
    pActor->curYPos = (pActor->position.vy + pVec->vy) >> 16;
    return 0;
}
int FieldProbeWalkmeshSlideAlongWall(VECTOR* pVec, ActorData* pActor, SVECTOR* pPoints, int angle) {
    VECTOR v;
    VECTOR savedV;
    SVECTOR out;
    SVECTOR savedOut;
    VECTOR dir;
    VECTOR normal;
    s32 nFlags;
    s16 nDirection;
    int nPosY;
    long nMagnitude;
    int nAngle;

    nDirection = angle;
    nAngle = nDirection - 0x100;
    nAngle &= 0xFFF;
    v.vx = pVec->vx + rsin(nAngle) * 64;
    v.vz = pVec->vz - rcos(nAngle) * 64;
    if (func_8007BEF4(&v, &pActor->position, pActor, pPoints, &out, -1, &nFlags) == -1) {
        v.vx = pVec->vx;
        v.vy = pVec->vy;
        v.vz = pVec->vz;
        FieldGetWallEdgeDirection(nDirection, pPoints, &v, nFlags);
    } else {
        nAngle = nDirection + 0x100;
        nAngle &= 0xFFF;
        v.vx = pVec->vx + rsin(nAngle) * 64;
        v.vz = pVec->vz - rcos(nAngle) * 64;
        if (func_8007BEF4(&v, &pActor->position, pActor, pPoints, &out, -1, &nFlags) == -1) {
            v.vx = pVec->vx;
            v.vy = pVec->vy;
            v.vz = pVec->vz;
            FieldGetWallEdgeDirection(nDirection, pPoints, &v, nFlags);
        } else {
            nAngle = angle & 0xFFF;
            v.vx = pVec->vx + rsin(nAngle) * 64;
            v.vz = pVec->vz - rcos(nAngle) * 64;
            if (func_8007BEF4(&v, &pActor->position, pActor, pPoints, &out, -1, &nFlags) == -1) {
                v.vx = pVec->vx;
                v.vy = pVec->vy;
                v.vz = pVec->vz;
                FieldGetWallEdgeDirection(nDirection, pPoints, &v, nFlags);
            } else {
                v.vx = pVec->vx;
                v.vy = pVec->vy;
                v.vz = pVec->vz;
            }
        }
    }

    if (func_8007BEF4(&v, &pActor->position, pActor, pPoints, &out, 0, &nFlags) == -1) {
        return -1;
    }

    // Snapshot of the accepted probe, put back when the retry loop gives up
    savedV.vx = v.vx;
    savedV.vy = v.vy;
    savedV.vz = v.vz;
    savedOut.vx = out.vx;
    savedOut.vy = out.vy;
    savedOut.vz = out.vz;
    nPosY = ((s16*)&pActor->position.vy)[1];

    if (out.vy < nPosY) {
    retry:
        dir.vx = -v.vx >> 8;
        dir.vy = ((out.vy << 16) - pActor->position.vy) >> 8;
        dir.vz = -v.vz >> 8;
        VectorNormal(&dir, &normal);
        nMagnitude = FieldGetVec2Magnitude(v.vx >> 8, v.vz >> 8);
        v.vx = -(nMagnitude * normal.vx) >> 4;
        v.vy = (nMagnitude * normal.vy) >> 4;
        v.vz = -(nMagnitude * normal.vz) >> 4;
        if (func_8007BEF4(&v, &pActor->position, pActor, pPoints, &out, 0, &nFlags) == -1) {
            return -1;
        }
        pActor->scriptFlags.flags |= 0x4000000;
        goto storeback;
    } else if ((nFlags & 0x200000) != 0) {
        goto retry;
    } else if ((nFlags & 0x420000) != 0) {
        if ((pActor->curWalkmeshTriMaterial & 0x420000) == 0) {
            goto restore;
        }
        goto retry;
    } else if (out.vy < nPosY + 0x40) {
        goto retry;
    }
restore:
    v.vx = savedV.vx;
    v.vy = savedV.vy;
    v.vz = savedV.vz;
    out.vx = savedOut.vx;
    out.vy = savedOut.vy;
    out.vz = savedOut.vz;
storeback:
    v.vy = (out.vy << 16) - pActor->position.vy;
    pVec->vx = v.vx;
    pVec->vy = v.vy;
    pVec->vz = v.vz;
    pActor->curYPos = (pActor->position.vy + pVec->vy) >> 16;
    return 0;
}

extern u_int* g_FieldWalkmeshMaterialFlags;
extern u_char g_FieldPartyMoveInProgress;

// Best attempt: 94.08% (1916 bytes = retail's exact size, 211 differing lines). Round 586
// found the two instructions the old 92.80 body was short of and closed the frame:
// 1. EARLY EXIT: retail branches FORWARD from its `beq s0,-1` to the ONE `li v0,-1` that
//    sits just before the epilogue and that the nClip tail also falls into. Written as
//    `if (nTri == -1) return -1;` cc1 emits an out-of-line `j epilogue / li v0,-1`
//    instead. `if (nTri == -1) goto returnMinusOne;` with the label on the final
//    `return -1;` reproduces retail's shared block: 1908 bytes, 93.54.
// 2. nMode TAIL: retail has TWO copies of `j epilogue / move v0,zero`; `if (nMode != -1)
//    { call } return 0;` emits one. `if (nMode == -1) return 0; call; return 0;` emits
//    both and is exactly the 8 bytes (1) was missing: retail's 1916 and 94.08. The two
//    edits belong together - either alone is 8 bytes off in opposite directions.
// 3. FRAME: `u_long unusedFrame[2]` declared after the one address-taken VECTOR takes the
//    lowest free var slot and moves the frame 0x88 -> 0x90, all ten saves to 0x68..0x8C
//    and the three incoming stack-arg reads to 0xA0/0xA4/0xA8, all retail's exact
//    offsets (92.81 against 92.80 on the old shape; 211 differing lines against 219 now).
//    Its cost is below and it is worth the run only because of the saves/args.
// WHAT IS LEFT, and it is one thing: retail's phantom 8 bytes of var area are the SLOT
// ABOVE its last spill (0x60..0x67, never read or written anywhere in its .s), while an
// expand-era slot always takes the LOWEST free offset - so the pad lands at 0x28 and
// pushes pPos/pActor/nSavedTri/nFlagMask/nPos/i/nStop one slot up (0x30..0x60 against
// retail's 0x28..0x58). Every remaining difference in the loop, the material-flag re-read
// and the loop tail is that shift; a reload-era pad cannot be requested from source (see
// tools/rounds/levers.md j-a-dead-aggregate-never-pads-the-top-of-the-frame).
// Secondary residuals: (a) prologue - retail keeps pPos->vz's full word for nPos's low
// half and re-loads both vz halves for the pOut->vz store, cc1 narrows to `lh 10(pPos)`;
// (b) retail's nStop block stores 1 once per path where cc1 stores 0 and then 1;
// (c) retail places the `j .L8007C364 / addiu s0,-1` fail block before the loop head,
// cc1 emits it after the nClip tail.
// Measured this round on the 1916-byte shape: posX/posZ locals for nPos (92.82, 1900),
// the same on the old tail (92.77, 1900), no pad at all (94.07, 219 lines). Older notes
// measured nPos last (93.14, 1924) and the pre-round-498 tail. Not run: the permuter -
// the lane rule gates it at 99% and no random edit can add a stack slot.
// Round 614 un-parked this body and re-measured it: 94.08% / 1916 bytes / 211 differing
// lines, i.e. the park's own number, so it is still the best shape known. Preset screened
// on it as well: gcc 2.6.0 94.04, gcc 2.7.2-cdk 85.42 - the missing eighth spill slot at
// 0x60 is not a compiler-version residual either, and an expand-era pad can only be tried
// with every matched function of the unit staying at 100.0 (not measured: the unit is Default).
// ROUGH: the `goto` and the dead `unusedFrame` array are match-only spellings.
// Round 673 re-measured the park as-is: 94.08% / 1916 bytes (retail's size) / 211 differing
// lines. NEW evidence: cc1's own .frame line for this body reads
// `vars= 80, regs= 10/0, args= 24, extra= 0` and `normal`'s address is formed with
// `addu $2,$sp,32`, so the object's layout is args 0x00..0x17, vars 0x18..0x67 (10 slots),
// regs 0x68..0x8C - i.e. the dead slot order, not the size, is the residual: ours is
// normal@0x20, pad@0x28, the seven spills@0x30..0x60; retail's are normal@0x20, spills@0x28..0x58,
// hole@0x60. Tried this round and measured the same 94.08: the pad declared first among the
// locals (215 differing lines, so slot order did move, the score did not).
// Round 673 also read retail's own address-formation: it passes &normal as `addiu $v0,$sp,0x18`
// (this body uses `addu $2,$sp,32`), so retail's slots low-to-high are normal@0x18, DEAD@0x20,
// the seven spills@0x28..0x58, DEAD@0x60, while this body's are DEAD@0x18, normal@0x20,
// pad@0x28, seven spills@0x30..0x60. Both frames are 0x90 with two dead slots; the residual is
// that in retail `normal` is the FIRST-allocated slot and its two dead slots straddle the run
// (0x20 and the top 0x60), in this body one dead slot is allocated before `normal` and the pad
// right after it. So the source needs `normal` allocated first and one dead 8-byte slot
// allocated right after it; declaring the pad first (measured above) does not do that.
// Round 653 redo re-measured: 94.08% / 1916 bytes (retail's exact size) / 211 differing lines; the park's number is current. NEW this round: the full sp-operand histogram of both objects - retail 0x28:4 0x30:3 0x38:4 0x40:4 0x48:4 0x50:5 0x58:3, then the ten saves at 0x68..0x8C and an unread hole at 0x60..0x67; this body carries the SAME seven values with the SAME access counts shifted +8 (0x30..0x60) plus the dead pad at 0x28. So the eighth slot is the entire residual and it is a reload-era slot, not an expand object. Retail's callee set here is NormalClip x6 plus FieldGetTrianglePlaneHeight x1, all scalar returns, so the hole cannot be a -fpcc-struct-return temp for a discarded aggregate (the only late-RTL way to get an unreferenced slot). Presets already screened on this body: gcc 2.6.0 94.04, gcc 2.7.2-cdk 85.42, both worse. Not a permuter job - no random edit adds a stack slot.
// Round 693 (park lane) re-measured the park as-is: 94.08% / 1916 bytes (retail's exact size) / 211 differing lines, so the note above is current. Two NEW measurements this round, both read off the sp map in build/src/field/main/misc4.c.s:
// (1) `u_long unusedFrame[2]` declared LAST (it was 4th, right after `normal`) moves `normal` from sp+0x20 onto retail's sp+0x18 (`addu $2,$sp,24`) at the same 94.08% and the same 0x90 frame, so the parked body below carries that declaration order. On THIS preset (gcc-2.7.2-psx -O2 -G8, NOT cdk) the dead array lands at 0x28 - BELOW the reload spills, not above them - so the cdk find in levers.md k-an-unused-aggregate-local-fills-retail-s-unreferenced-frame-hole does not transfer here.
// (2) With NO pad at all the frame is 0x88 and the slot map is retail's for EVERY slot retail references: normal@0x18, one dead slot@0x20, and the seven spills at 0x28..0x58 on retail's exact offsets, with retail's access counts (5/3/4/4/4/5/3) except 0x28 reading 5 times against retail's 4 - one extra pPos reload. That body measures 94.07% / 219 lines. Consequence: the entire frame residual is retail's ONE unreferenced 8-byte var slot at 0x60..0x67 and the 0x90 frame it makes, i.e. a slot allocated AFTER the reload spills, while every decl-order position for a dead array allocates before them.
// Still open, unchanged from the notes above: the prologue's narrow `lh 10(pPos)` where retail keeps the full word (`lw 8(pPos)` + `sra 16`), retail storing nStop as one `sw 1` per path where cc1 stores 0 then 1, and retail's fail block sitting before the loop head.
// Round 746 park lane re-measured the parked body as-is: 94.08% / 1916 bytes (retail's exact size) / 211 differing lines, so the note above is current and nothing moved. NEW this round: the score is NOT the frame. The no-pad 0x88 body (round 693) keeps retail's slot map for every slot retail references and still reads 94.07% / 219 differing lines, and this round's full diff shows the residual spread over the whole 479 instruction body, not a shifted loop: the PROLOGUE keeps pVec in a call-clobbered t0 in retail (move t0,a0) while our body reads pVec->vx and pVec->vz straight off the parameter register and reloads pPos/pActor from their home slots in a different order; nPos's low half comes back as lh 10(pPos) against retail's lw 8(pPos) plus sra 16, because retail loads the vz word twice instead of narrowing it; and the nStop block stores zero and then one where retail stores one once per path. Those three plus the +8 spill shift are the 211 lines. Nothing new tried this round - the park's own measured-dead list already covers decl order, pad position, gcc 2.6.0 (94.04) and gcc 2.7.2-cdk (85.42), and a fifth spelling of a frame slot no source construct allocates is not worth another run.
// Round 746 also measured one NEW spelling of the nStop residual and it is dead: writing the flag as one expression, `nStop = (nFlags & 0x400000) != 0 || nMode == 0x80;`, instead of the parked body's `nStop = 0; if ((nFlags & 0x400000) || nMode == 0x80) { nStop = 1; }` pair compiles BYTE-IDENTICALLY - same 1916 bytes, same 94.08%, same 211 differing lines, and build/src/field/main/misc4.c.s still holds `sw zero,96(sp)` before `sw t1,96(sp)` - so cc1 2.7.2 materialises the boolean only one way and retail's one-store-per-path shape is not a source choice. The nStop item stays closed.
// (exact size; residual is retail's 8th stack slot)
// Lane s3-f4: 97.37% / 1912 bytes (retail 1916; was 94.08 / 1916). Levers that moved it: the four-local position hoist, 'pOut->vz' written before
// 'pOut->vy = 0', 'nStop' as if/else (not init-then-override), and case 6 as '< 0 {n1,2} else {n2,4}'. Residual: (1) retail reloads pPos from its spill
// slot before reading pos->vx where this reads it through a1 (the one missing insn), (2) the two operands of the script-flag '&' load in the opposite
// order, (3) retail has an unreferenced 8-byte slot above its reload spills; the dead array reproduces the 0x90 frame but below them (+8 offsets).
#ifndef NON_MATCHING
INCLUDE_ASM("asm/field/nonmatchings/main/misc4", func_8007BEF4);
#else
int func_8007BEF4(VECTOR* pVec, VECTOR* pPos, ActorData* pActor, SVECTOR* pPoints, SVECTOR* pOut, int nMode, s32* pFlags) {
    FieldWalkmeshTriangleRecord* pTri;
    FieldWalkmeshVertexRecord* pVerts;
    VECTOR normal;
    s32 nSavedTri;
    s32 nFlagMask;
    s32 nPos;
    s32 i;
    s32 nStop;
    s32 nRef;
    s32 nClip;
    u_int nFlags;
    s32 nTri;
    s32 vA;
    s32 vB;
    s32 vC;
    s32 posX;
    s32 movX;
    s32 posZ;
    s32 movZ;
    u_long unusedFrame[2];

    nTri = pActor->walkmeshTriIds[pActor->walkmeshId];
    pTri = g_FieldWalkmeshTriangles[pActor->walkmeshId];
    pVerts = g_FieldWalkmeshVertices[pActor->walkmeshId];
    if (nTri == -1) {
        goto returnMinusOne;
    }

    posX = pPos->vx;
    movX = pVec->vx;
    posZ = pPos->vz;
    movZ = pVec->vz;
    pOut->vx = (posX + movX) >> 16;
    nRef = (pOut->vx << 16) + ((posZ + movZ) >> 16);
    pOut->vz = (pPos->vz + pVec->vz) >> 16;
    pOut->vy = 0;
    nPos = ((posX >> 16) << 16) + (posZ >> 16);
    nFlagMask = 0;
    if (!((pActor->flags >> (pActor->walkmeshId + 3)) & 1)) {
        nFlagMask = -(g_FieldPartyMoveInProgress < 1);
    }

    nFlags = g_FieldWalkmeshMaterialFlags[pTri[nTri].material] & nFlagMask;
    if ((nFlags & 0x400000) || nMode == 0x80) {
        nStop = 1;
    } else {
        nStop = 0;
    }

    for (i = 0; i < 0x20; i++) {
        nSavedTri = nTri;
        vA = (pVerts[pTri[nTri].v0].vx << 16) + pVerts[pTri[nTri].v0].vz;
        vB = (pVerts[pTri[nTri].v1].vx << 16) + pVerts[pTri[nTri].v1].vz;
        vC = (pVerts[pTri[nTri].v2].vx << 16) + pVerts[pTri[nTri].v2].vz;

        nClip = NormalClip(vA, vB, nRef) < 0;
        if (NormalClip(vB, vC, nRef) < 0) {
            nClip |= 2;
        }
        if (NormalClip(vC, vA, nRef) < 0) {
            nClip |= 4;
        }

        switch (nClip) {
        case 0:
            i = 0xFF;
            break;
        case 1:
            nTri = pTri[nTri].n0;
            break;
        case 2:
            nTri = pTri[nTri].n1;
            break;
        case 3:
            if (NormalClip(vB, nRef, nPos) < 0) {
                nTri = pTri[nTri].n0;
                nClip = 1;
            } else {
                nTri = pTri[nTri].n1;
                nClip = 2;
            }
            break;
        case 4:
            nTri = pTri[nTri].n2;
            break;
        case 5:
            if (NormalClip(vA, nRef, nPos) < 0) {
                nTri = pTri[nTri].n2;
                nClip = 4;
            } else {
                nTri = pTri[nTri].n0;
                nClip = 1;
            }
            break;
        case 6:
            if (NormalClip(vC, nRef, nPos) < 0) {
                nTri = pTri[nTri].n1;
                nClip = 2;
            } else {
                nTri = pTri[nTri].n2;
                nClip = 4;
            }
            break;
        case 7:
            nTri = -1;
            break;
        }

        nFlags = g_FieldWalkmeshMaterialFlags[pTri[nTri].material] & nFlagMask;
        *pFlags = nFlags;
        if ((((pActor->scriptFlags.flags >> 8) & 7) & (nFlags >> 5)) != 0) {
            nTri = -1;
            break;
        }
        if ((nFlags & 0x800000) && pActor->walkmeshId == 0) {
            nTri = -1;
            break;
        }
        if (nFlags & 0x400000) {
            if (!nStop) {
                FieldGetTrianglePlaneHeight(&pVerts[pTri[nTri].v0], &pVerts[pTri[nTri].v1], &pVerts[pTri[nTri].v2], pOut, &normal);
                if (pOut->vy < ((s16*)&pPos->vy)[1]) {
                    nTri = -1;
                    break;
                }
            }
        }
        if (nTri == -1) {
            break;
        }
    }

    if (nTri != -1 && i != 0x20) {
        if (nMode == -1) {
            return 0;
        }
        FieldGetTrianglePlaneHeight(&pVerts[pTri[nTri].v0], &pVerts[pTri[nTri].v1], &pVerts[pTri[nTri].v2], pOut, &normal);
        return 0;
    }

    switch (nClip) {
    case 1:
        pPoints[0].vx = pVerts[pTri[nSavedTri].v0].vx;
        pPoints[0].vy = pVerts[pTri[nSavedTri].v0].vy;
        pPoints[0].vz = pVerts[pTri[nSavedTri].v0].vz;
        pPoints[1].vx = pVerts[pTri[nSavedTri].v1].vx;
        pPoints[1].vy = pVerts[pTri[nSavedTri].v1].vy;
        pPoints[1].vz = pVerts[pTri[nSavedTri].v1].vz;
        break;
    case 2:
        pPoints[0].vx = pVerts[pTri[nSavedTri].v1].vx;
        pPoints[0].vy = pVerts[pTri[nSavedTri].v1].vy;
        pPoints[0].vz = pVerts[pTri[nSavedTri].v1].vz;
        pPoints[1].vx = pVerts[pTri[nSavedTri].v2].vx;
        pPoints[1].vy = pVerts[pTri[nSavedTri].v2].vy;
        pPoints[1].vz = pVerts[pTri[nSavedTri].v2].vz;
        break;
    case 4:
        pPoints[0].vx = pVerts[pTri[nSavedTri].v2].vx;
        pPoints[0].vy = pVerts[pTri[nSavedTri].v2].vy;
        pPoints[0].vz = pVerts[pTri[nSavedTri].v2].vz;
        pPoints[1].vx = pVerts[pTri[nSavedTri].v0].vx;
        pPoints[1].vy = pVerts[pTri[nSavedTri].v0].vy;
        pPoints[1].vz = pVerts[pTri[nSavedTri].v0].vz;
        break;
    }
returnMinusOne:
    return -1;
}
#endif













int FieldSetRangeByDelta(int* pCur, int* pNext, int n) {
    int value = *pCur;

    if (n < 0) {
        *pCur = value;
        *pNext = value;
        return value;
    }
    *pCur = value;
    value += n;
    *pNext = value;
    return value;
}

// Best attempt: 91.87% (1684 bytes; the original is 1704, five instructions short, 421 vs 426).
//    The frame now matches retail exactly: 0x80 with pActor 0x28, nSavedTri 0x30,
//    nFlagMask 0x38, nPos 0x40, i 0x48 and the working slot s? 0x50, so all twenty
//    save/restore offsets, the prologue and the epilogue agree. That came from
//    declaring the locals in retail's slot order (nSavedTri, nFlagMask, nPos, i) and
//    from one extra spilled local (nWalkmeshId at 0x50) - retail's frame is 8 bytes
//    bigger than its five visible spilled locals need, so some sixth value was
//    spilled there and never read. The earlier note's 0x78 frame and its 'i stays in
//    a register' claim were both stale.
//    Case 6 is now the right way round (NormalClip < 0 takes n1/nMask 2 and falls
//    through, else n2/nMask 4 - retail bgez's to the n2 arm) and the prologue has
//    retail's instruction set including the two reloads of pPos->vz/pVec->vz for the
//    pRef->vz store. What is left, all measured:
//    1. prologue order: retail loads pPos->vx, pVec->vx, pPos->vz, pVec->vz, then
//       pRef, then forms nRef from those registers and computes nPos from the SAME
//       live words (sra a1,a1,16 / sll a1,a1,16) where this body emits lh 2(pPos)
//       because gcc rematerialises the narrowed load. This body computes both sums
//       before the stores and interleaves them.
//    2. the two nFlags/scriptFlags tests: retail keeps the constant on the
//       scriptFlags side (srl v0,a1,9 / andi v0,v0,3 / and v0,v0,v1); gcc here
//       reassociates so the mask lands on the nFlags side. Swapping the C operands
//       only moves the mask to the other side (155 differing lines, 91.81).
//    3. the loop break: retail's flag tests jump to a shared block that sets
//       nTri = -1 and falls into the i == 0x20 test, while gcc here merges every
//       exit into one block at the end and beq's to it.
//    4. retail's stack scratch is t2 (dead pRef); here it is t1 (dead pVec), so every
//       spill reload picks a different register (8 lines).
//    Tried and measured: nX/nZ locals so pRef->vx is not reloaded as lh (92.34%,
//    1664 bytes, but the pRef->vz reload disappears and the frame has to come from
//    nWalkmeshId alone); case 6 swapped the other way (n1 arm first: bltz, ~1% worse);
//    nPos moved above the pRef->vy store (no change to the lh narrowing).
//    Direct indexing with no pointer locals, as before: a pCurTri/pVert pointer pair
//    costs ~30%.
// Best attempt: 92.61% (1696 bytes; retail is 1704 = two instructions more, 424 vs 426).
//    This is the HONEST spelling of the body: the 91.87% note above got its frame from an
//    uninitialised local (nWalkmeshId read in the 0x800000 test), which is UB. With
//    pActor->walkmeshId in that test the body scores 92.00, and with the nMode tail
//    written as two returns (retail has TWO copies of 'j epilogue / move v0,zero')
//    it reaches 92.61 - so the phantom slot was worth nothing. Everything the note
//    above lists as 'fixed' still holds; the loop body, the switch table use, the
//    plane-height call and the crossed-edge copies are instruction-identical.
//    WHAT IS LEFT, measured on this body:
//    1. THE FRAME, and it is arithmetic, not guesswork: vars = frame(0x80) - args(0x18)
//       - saves(0x28) = 0x40 = VECTOR normal (0x10) + SIX 8-byte reload spill slots
//       (retail spills at 0x28,0x30,0x38,0x40,0x48 plus an unread 0x50). This body has
//       FIVE (vars = 0x38, frame 0x78, saves at 0x50..0x74), so every save offset, both
//       incoming-stack-arg reads (0x90/0x94 vs 0x88/0x8C) and the prologue/epilogue
//       differ. An EXPAND-era dead array cannot fill that slot: expand-era slots are
//       handed out BELOW every reload spill, so a dead u_long[2] lands at 0x20 and
//       pushes the five spills +8 (86.66, measured last round). A sixth RELOAD spill
//       would need a store+load pair, and 'grep -o '[0-9A-F]*(sp)' of retail's .s shows
//       nothing at all at 0x50. Treat this as unrequestable from source.
//    2. two instructions: retail's early exit is 'bne s0,-1,body' plus an out-of-line
//       'j epilogue / li v0,-1', cc1 emits 'beq s0,-1,<epilogue>'; and in the flag test
//       retail's 'beqz v0,fail' reuses the 'li v0,-1' in its delay slot for the
//       following 'beq s0,v0', where this body re-loads it.
//    3. nPos: retail narrows neither half (full-word 'sra 16 / sll 16' off the loads
//       taken before the pRef stores); this body reloads 'lh 2(pPos) / lh 10(pPos)'
//       because the pRef->vx store kills the loaded words.
//    4. the '& 3' / '& 7' mask sits on the scriptFlags side in retail and on the
//       nFlags side here (same instruction count, 2 lines).
//    Keep: case 6 must be written '< 0 -> n1 else n2' (retail's bgez) and the nMode
//    tail as 'if (nMode == -1) return 0; ... return 0;'.
//
// Best attempt: 93.64% (1692 bytes; retail is 1704, three instructions more, 423 vs 426 insns).
//    The prologue is now retail's shape: four word loads (pPos->vx, pVec->vx, pPos->vz, pVec->vz) before any store, nRef formed from them, and a fresh reload of the vz pair for pRef->vz. What bought it, measured in order on this body: reading pPos->vx and pPos->vz into the posX/posZ locals BEFORE the pRef stores (92.61 -> 93.64) removes cc1's lh 2(pPos) / lh 10(pPos) narrowing of the nPos halves, because the two uses no longer share one load; writing the nPos statement first without the locals is 92.73.
//    KEEP: case 6 as NormalClip(vC,nRef,nPos) < 0 -> n1 else n2 (retail bgez's to the n2 arm), the nMode tail as if (nMode == -1) return 0; ... return 0;.
//    WHAT IS LEFT, all allocator or scheduler:
//    1. frame 0x78 against retail's 0x80, and it is the whole save block plus both incoming stack-arg reads. Retail's var area is 0x18 normal + SIX slots 8 apart (0x28..0x50) and NOTHING in the .s reads or writes 0x50, so the sixth is a phantom reload slot. Decl locals cannot reach it: they pack below the reload spills (a dead u_long[2] measured 86.66 in an earlier round), so treat the frame as unrequestable from source.
//    2. sched2 (on in this preset, see levers h-sched2) places the pRef->vy store and the vz reload pair differently from retail inside the same statement list, so the prologue order is the scheduler's choice, not the source's.
//    3. the flag test: retail masks the FLAGS side (srl a1,9 / andi 3 / and with nFlags>>3); cc1 folds the mask onto the nFlags side (same instruction count, 4 lines). Swapping the C operands only mirrors it (91.81 on the older body).
//    4. the fail path: retail beqz's to the shared .L8007C710 block (j .L8007CA30 / addiu s0,-1, placed near the top of the function); cc1 emits bnez past it plus an inline j / li s0,-1 copy.
//    5. the early exit: retail is bne s0,-1 over an out-of-line j epilogue / li v0,-1; cc1 threads the branch straight to the tail's li v0,-1.
//    Measured dead in earlier rounds on the same body: nX/nZ locals instead of posX/posZ (92.34), case 6 swapped (bltz, about 1% worse), nPos moved above the pRef->vy store, direct indexing with no pointer locals for pTri/pVerts (about 30% worse), a dead array for the phantom frame slot (86.66), the uninitialised-local frame trick (91.87, and it is UB - do not ship it).
// Best attempt: 93.65% (1692 bytes / 423 insns; retail 1704 / 426). 218 differing lines.
// 
//     FRAME CLOSED, SPILL SLOTS OFF BY ONE SLOT. Retail's frame is 0x80 with its ten saves at 0x58..0x7C and both incoming stack args at 0x90/0x94; without a dead local this body was 0x78 with saves at 0x50..0x74 (250 differing lines). Declaring 'u_long unusedFrame[2]' directly AFTER 'VECTOR normal' closes all of that: frame 0x80, saves 0x58..0x7C, args 0x90/0x94 (218 lines, 93.64 -> 93.65). Retail's layout is [normal 0x18][five reload spills 0x28..0x4F][8 unread bytes 0x50..0x57]; the dead array takes the slot ABOVE 'normal' (0x28) because an expand-time slot is always the LOWEST free one, so the v1 - v5 spills land at 0x30..0x50 instead of 0x28..0x48. The phantom therefore has to be a reload-era slot ABOVE the five spills, which no source shape reaches: that is the whole residual's cause, and it is worth -8 on each of the 5 spill offsets (12 accesses) and nothing else.
//     Not tried before and measured this round: 's32 flagsA/flagsB' temps for the material-flag test (retail puts the 'andi' on the scriptFlags side) - 93.57 / 226 lines, worse; revert. Same residual as before: gcc folds the mask onto the nFlags operand (4 lines).
//     WHAT IS STILL MISSING besides the spills: (a) the early exit - retail is 'bne s0,-1,body' over an out-of-line 'j epilogue / li v0,-1', cc1 cross-jumps the branch straight to the tail's 'li v0,-1' (-2 insns); (b) the fail path - retail keeps 'j .L8007CA30 / addiu s0,-1' as a block placed BEFORE the loop body, cc1 emits the same two instructions inline after the flag tests; (c) the prologue register scratch - retail copies both pointers ('move t1,a0 / move t0,a1') and later reloads pPos->vz/pVec->vz while this body keeps pPos live in a1; (d) the mask side of the material-flag test.
//     KEEP: case 6 as NormalClip(vC,nRef,nPos) < 0 -> n1 else n2 (retail bgez's to the n2 arm); the nMode tail as 'if (nMode == -1) return 0; ... return 0;'; posX/posZ locals read BEFORE the pRef stores (that is what removes cc1's lh 2(pPos)/lh 10(pPos) narrowing of the nPos halves).
// Round 616 un-parked this body (it needs 's32 posX; s32 posZ;' restored - the stored text did not declare them) and re-measured 93.65% / 1692 bytes / 423 insns / 218 differing lines, i.e. the note's own number, so nothing above is stale.
// Two probes measured this round, both dead:
//   (a) moving the dead 'u_long unusedFrame[2]' from after 'VECTOR normal' to LAST in the declaration list is byte-identical (93.65 / 1692 / 423 / 218) - the expand-time object takes 0x28 from any position, as levers.md j-an-expand-time-slot-is-always-the-lowest says.
//   (b) one MORE value live across the three NormalClip calls (a live copy of the 5th parameter: SVECTOR* pOut = pRef;, used for the three pRef stores, the nRef expression and the FieldGetTrianglePlaneHeight argument) does NOT create the sixth spill slot: 92.59 / 1696 bytes / 424 insns / 265 lines. So the phantom at 0x50 is not simply 'retail has one more live value'.
// CORRECTION to the note above: the uniform -8 slot shift is NOT the whole residual. Without the dead local the same body is 250 differing lines at frame 0x78, so the shift is worth ~32 lines and the remaining ~186 are the branch/register/scheduler items (early exit, fail block placement, mask side of the material test, prologue scratch) that no frame fix touches. Closing the phantom alone would not close this function.
// Round 653 redo re-measured: 93.65% / 1692 bytes / 423 insns; every number in the notes above is current. NEW this round: the full sp-operand histogram of retail against this body is retail 0x10:1 0x28:4 0x30:4 0x38:3 0x40:4 0x48:5 with the hole at 0x50..0x57, and this body carries the SAME five values with the SAME access counts shifted +8, so no value is missing - the frame is a pure slot-origin difference and lever j/k's pad can only take the lowest expand slot in Default (re-measured last round: byte-identical when declared last). Retail's callee set is NormalClip x6 plus FieldGetTrianglePlaneHeight x1, both scalar returns, so the 0x50 hole is not a -fpcc-struct-return buffer either. Do not spend another round on the frame: the cross-jump shape (early exit block, fail block before the loop) has to close first for the frame to pay, and the notes above record every spelling tried for it.
// Round 674 re-measured the park exactly: 93.65% / 1692 bytes / 423 insns / 218 differing
// lines, frame 0x80 with the ten saves at 0x58..0x7C and both incoming stack args at
// 0x90/0x94 - so the frame SIZE is right and the whole frame residual is the pad at 0x28
// against retail's hole at 0x50. Two facts this round adds, so the next lane need not
// re-derive them: (1) the PROLOGUE is already at retail's load count - the .s has four
// vz loads in both objects (retail 'lw a3,8(t0) / lw a0,8(t1)' before the pRef->vx store
// and 'lw v0,8(t0) / lw a2,8(t1)' after it; this body the same four), so the 'prologue
// register scratch' item is register choice and instruction order, not a missing or extra
// memory access; (2) the CONVERSION is not blocked by data: 'convertible.py field/main/misc4'
// reports 7 convertible of 7 stubs (none BLOCKED) and config/field.yaml gives misc4 its own
// '[0x9C, .rodata, main/misc4]', so the jtbl_8006FBAC switch is the unit's own table and a
// C switch is layout-safe here - the blocker is this body, not the data.
// Round 723 (park lane) re-measured this body: 93.65% / 1692 bytes / 423 insns / 218 differing
// lines, i.e. the park's own number, so nothing above is stale. THE FRAME IS NOT THE RESIDUAL:
// cc1's own .frame line for this body reads 'vars= 64, regs= 10/0, args= 24', the ten saves sit
// at 0x58..0x7C and both incoming stack args read at 0x90/0x94, all retail's. The only frame
// difference is the 5 reload spills at 0x30..0x50 against retail's 0x28..0x48, plus retail's
// unread 0x50 slot against this body's dead array at 0x28 - a uniform +8 over 12 accesses that
// closes nothing by itself (see the round-616 correction below).
// MEASURED AND CLOSED THIS ROUND: the sibling func_8007BEF4's round-586 lever - the early exit
// written as 'if (nTri == -1) goto returnMinusOne;' with the label on the final 'return -1;' -
// compiles BYTE-IDENTICALLY here (1692 / 423 / 218), because cc1 already cross-jumps this early
// exit to the tail's 'addiu v0,zero,-1'. Do not spend a lane porting that lever to this function
// or to func_8007BEF4's other neighbours.
// THE RESIDUAL IS EXACTLY 3 INSTRUCTIONS (retail 1704 / 426) and each is named:
//  (1)+(2) retail's early exit is 'bne s0,-1,body' over an out-of-line 'j epilogue / li v0,-1';
//    cc1 emits 'beq s0,-1,<tail li v0,-1>' instead.
//  (3) retail copies BOTH pointers at entry ('move t1,a0 / move t0,a1', so pPos is in t0 and its
//    first load target is a1, which retail reuses as scratch from its second instruction). This
//    body's pPos stays in its home $5 because its third use - the pRef->vz reload - is the last
//    pPos touch; posX holds $6 here against retail's a1. One register and one move, an
//    allocator tie on the same 5-slot spill set.
// Round 724 (park lane): unparked and re-measured exactly - 93.65% / 1692 bytes / 423 insns /
// 218 differing lines, frame 0x80, saves 0x58..0x7C, args 0x90/0x94. Nothing above is stale.
// LEVER LOOKUP RE-RUN THIS ROUND (lever.py "frame stack prologue spill unreferenced hole"):
// returns k-an-unused-aggregate-local-fills-retail-s-unreferenced-frame-hole, whose round-693
// negative IS this unit - on Default a dead aggregate lands BELOW the reload spills whatever its
// declaration position (measured byte-identical last round), so retail hole 0x50..0x57 is still
// unrequestable. Verified again from the .s sp histogram this round: retail references
// 0x10:1 0x28:4 0x30:4 0x38:3 0x40:4 0x48:5 with 0x50 absent, and gcc allocates expand-era slots
// ascending BEFORE reload-era ones, so the only object that can sit at 0x50 is one allocated after
// reload - nothing in source asks for that. FRAME AXIS CLOSED, do not re-measure it.
// Also re-confirmed this round: no twin (twin_for.py), 7 stubs in the unit, and retail 442 lines
// against this body 423 - the 3-insn residual (early-exit cross-jump, inline fail block, the
// pPos/t0+posX/a1 register tie) is unchanged from the round-723 note below.
// Round 724 (park lane): NEW BEST 95.77% / 1700 bytes / 425 insns / 213 differing lines (retail 1704 / 426) -
// up from 93.65 / 1692 / 423 / 218. Everything the old note called unreachable still is (the +8 spill
// shift, the second prologue move, the early-exit cross-jump); what closed 2.12 points is the MATERIAL-FLAG
// TEST written as THREE SEPARATE ifs, each with its own "nTri = -1; break;", instead of the single negated
// "||" chain of "!= 0" tests.
// WHY IT WORKS: a bitwise "&" expression cannot short-circuit, so each condition is evaluated whole and
// branched on once - which is exactly retail - whereas the "||"-of-"!= 0" form made cc1 short-circuit inside
// the condition. This also brought retail back the out-of-line cold-block placement for free: the early exit
// is now retail obeys-shape "bne s0,v1,body / j epilogue / li v0,-1" and the shared fail block sits at +0x78
// (retail .L8007C710) instead of inline, so the 3-instruction residual the old note chased dropped to ONE:
// retail 426 vs this body 425, and the missing instruction is the second entry copy (retail "move t1,a0 /
// move t0,a1", this body "move t0,a0" only - pPos stays in its home a1).
// MEASURED THIS ROUND AND REJECTED, all on the new body: (a) the pad deleted entirely - 95.76% / 1700 /
// 245 lines, i.e. same bytes and 32 MORE differing lines, so the dead 8-byte pad still pays (keep it);
// (b) the two bit tests with the operands swapped ("(nFlags >> 3) & ((flags >> 9) & 3)") - 95.27% / 1692 /
// 423 insns / 211 lines, two instructions LOST: worse, do not swap.
// RESIDUAL, all allocator/scheduler: (1) the one missing entry copy above; (2) the "andi 3" / "andi 7" mask
// lands on the nFlags side here and on the scriptFlags side in retail (same instruction count, 2 lines, both
// operand orders measured - not source-controllable); (3) the five reload-spill slots sit at 0x30..0x50
// against retail 0x28..0x48 (uniform +8, 12 accesses) with the frame itself, all ten saves at 0x58..0x7C and
// both stack-arg reads at 0x90/0x94 already retail-exact. lever.py "frame stack prologue spill unreferenced
// hole" re-run this round and its round-693 negative IS this unit, so the 0x50 hole stays unrequestable.
// Lane r-r733-f4: NEW BEST 97.54% (1700 bytes / 425 insns; retail 1704 / 426 = ONE insn short), 209 differing lines - up from 95.77 / 213. The lever was the SIBLING func_8007CD80's proven four-local prologue group, applied here: read ALL FOUR halves (posX/movX/posZ/movZ) into locals before the first pRef store, not just the two pPos halves. That reproduces retail's contiguous 'lw a1,0(t0) / lw v1,0(t1) / lw a3,8(t0) / lw a0,8(t1)' and its position-first 'addu v1,a1,v1', and it cost nothing (same 1700 bytes). Keep the pRef->vz sum reading pPos->vz + pVec->vz INLINE: that is what keeps retail's two post-store reloads.
// RESIDUAL (unchanged in kind, and all allocator): (1) the ONE missing instruction is retail's second entry copy 'move t1,a0' - retail copies BOTH params (t1 = pVec, t0 = pPos) so a0/a1 are free for load targets; here cc1 copies pPos only and keeps pVec in its home a0, so the four load targets are a2,v1,a3,a1 against retail's a1,v1,a3,a0 and the scratch register is t1 against retail's t2. (2) the five spill slots sit at 0x30..0x50 against retail 0x28..0x48: retail's reload-slot allocation starts at the TOP of the var area and its FIRST slot (0x50) is the unread hole, i.e. retail has one more reload-spill pseudo than this body, not one more live value (round 616 measured that). (3) the andi 3 / andi 7 mask lands on the nFlags side here and the flags side in retail - same instruction count, 4 lines, not source-controllable (both operand orders measured).
// MEASURED AND DEAD THIS LANE on the 97.54 body, all byte-identical or worse: the dead 'u_long unusedFrame[2]' deleted (97.52 / 239 lines) or moved to LAST in the declaration list (byte-identical); 'nFlagMask = 0;' moved before 'pRef->vy = 0;' (byte-identical - the scheduler decides); the four prologue locals declared FIRST (byte-identical).
// 
// Lane r-r742-f4 (park lane): un-parked and re-measured as-is - 97.54% / 1700 bytes / 425 insns / 209 differing lines (retail 1704 / 426), so the number above is current. No twin (twin_for.py). Three further spellings measured BYTE-IDENTICAL this lane, all rejected: the four prologue halves read through explicit pointer locals (pMove/pPosition - folded back by copy propagation), the reads in movX/posX/movZ/posZ order (load order moved, registers and bytes did not), and the four locals declared in reverse order. So the prologue tie is not reachable from declaration order or from naming the params, and the residual set is unchanged: retail's second entry copy (which additionally gives it the t2 loop scratch and frees a0/a1 as the four load targets), the +8 shift of the five spill slots with retail's 0x50 hole, and the andi 3 / andi 7 operand side.
// - FOUR bytes SHORT, cannot link. NOTE: the round-653 text below says retail is 1692/423, that is wrong by 12 bytes / 3 insns; this body is 8 bytes longer than the 93.65 one it describes and is the better base.
// Lane s3-f4: 98.87% / 1704 bytes = retail's exact size (was 97.54 / 1700). Writing 'pRef->vz = ...' BEFORE 'pRef->vy = 0' fixes the whole
// prologue register assignment and the missing insn. Residual is only the frame: retail keeps an unreferenced 8-byte slot above the six reload
// spills (0x50); the dead array here reproduces the 0x80 frame but sits below them, so every spill offset is +8 (0x30.. vs 0x28..). Without the array:
// 98.86%, frame 0x78.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/field/nonmatchings/main/misc4", func_8007C694);
#else
int func_8007C694(VECTOR* pVec, VECTOR* pPos, ActorData* pActor, SVECTOR* pPoints, SVECTOR* pRef, int nMode) {
    FieldWalkmeshTriangleRecord* pTri;
    FieldWalkmeshVertexRecord* pVerts;
    VECTOR normal;
    u_long unusedFrame[2];  // dead: stands in for retail's unread 0x50 var slot
    s32 posX;
    s32 movX;
    s32 posZ;
    s32 movZ;
    s32 nSavedTri;
    s32 nFlagMask;
    s32 nPos;
    s32 i;
    s32 nRef;
    s32 nTri;
    s32 nMask;
    s32 vA;
    s32 vB;
    s32 vC;
    u_int nFlags;

    nTri = pActor->walkmeshTriIds[pActor->walkmeshId];
    pTri = g_FieldWalkmeshTriangles[pActor->walkmeshId];
    pVerts = g_FieldWalkmeshVertices[pActor->walkmeshId];
    if (nTri == -1) {
        return -1;
    }

    posX = pPos->vx;
    movX = pVec->vx;
    posZ = pPos->vz;
    movZ = pVec->vz;
    pRef->vx = (posX + movX) >> 16;
    nRef = (pRef->vx << 16) + ((posZ + movZ) >> 16);
    pRef->vz = (pPos->vz + pVec->vz) >> 16;
    pRef->vy = 0;
    nPos = ((posX >> 16) << 16) + (posZ >> 16);
    nFlagMask = 0;
    if (!((pActor->flags >> (pActor->walkmeshId + 3)) & 1)) {
        nFlagMask = -(g_FieldPartyMoveInProgress < 1);
    }

    for (i = 0; i < 0x20; i++) {
        nSavedTri = nTri;
        vA = (pVerts[pTri[nTri].v0].vx << 16) + pVerts[pTri[nTri].v0].vz;
        vB = (pVerts[pTri[nTri].v1].vx << 16) + pVerts[pTri[nTri].v1].vz;
        vC = (pVerts[pTri[nTri].v2].vx << 16) + pVerts[pTri[nTri].v2].vz;

        nMask = NormalClip(vA, vB, nRef) < 0;
        if (NormalClip(vB, vC, nRef) < 0) {
            nMask |= 2;
        }
        if (NormalClip(vC, vA, nRef) < 0) {
            nMask |= 4;
        }

        switch (nMask) {
        case 0:
            i = 0xFF;
            break;
        case 1:
            nTri = pTri[nTri].n0;
            break;
        case 2:
            nTri = pTri[nTri].n1;
            break;
        case 3:
            if (NormalClip(vB, nRef, nPos) < 0) {
                nTri = pTri[nTri].n0;
                nMask = 1;
            } else {
                nTri = pTri[nTri].n1;
                nMask = 2;
            }
            break;
        case 4:
            nTri = pTri[nTri].n2;
            break;
        case 5:
            if (NormalClip(vA, nRef, nPos) < 0) {
                nTri = pTri[nTri].n2;
                nMask = 4;
            } else {
                nTri = pTri[nTri].n0;
                nMask = 1;
            }
            break;
        case 6:
            if (NormalClip(vC, nRef, nPos) < 0) {
                nTri = pTri[nTri].n1;
                nMask = 2;
            } else {
                nTri = pTri[nTri].n2;
                nMask = 4;
            }
            break;
        case 7:
            nTri = -1;
            break;
        }

        nFlags = g_FieldWalkmeshMaterialFlags[pTri[nTri].material] & nFlagMask;
        if (((pActor->scriptFlags.flags >> 9) & 3) & (nFlags >> 3)) {
            nTri = -1;
            break;
        }
        if (((pActor->scriptFlags.flags >> 8) & 7) & (nFlags >> 5)) {
            nTri = -1;
            break;
        }
        if ((nFlags & 0x800000) && pActor->walkmeshId == 0) {
            nTri = -1;
            break;
        }
        if (nTri == -1) {
            break;
        }
    }

    if (nTri != -1 && i != 0x20) {
        if (nMode == -1) {
            return 0;
        }
        FieldGetTrianglePlaneHeight(&pVerts[pTri[nTri].v0], &pVerts[pTri[nTri].v1], &pVerts[pTri[nTri].v2], pRef, &normal);
        return 0;
    }

    switch (nMask) {
    case 1:
        pPoints[0].vx = pVerts[pTri[nSavedTri].v0].vx;
        pPoints[0].vy = pVerts[pTri[nSavedTri].v0].vy;
        pPoints[0].vz = pVerts[pTri[nSavedTri].v0].vz;
        pPoints[1].vx = pVerts[pTri[nSavedTri].v1].vx;
        pPoints[1].vy = pVerts[pTri[nSavedTri].v1].vy;
        pPoints[1].vz = pVerts[pTri[nSavedTri].v1].vz;
        break;
    case 2:
        pPoints[0].vx = pVerts[pTri[nSavedTri].v1].vx;
        pPoints[0].vy = pVerts[pTri[nSavedTri].v1].vy;
        pPoints[0].vz = pVerts[pTri[nSavedTri].v1].vz;
        pPoints[1].vx = pVerts[pTri[nSavedTri].v2].vx;
        pPoints[1].vy = pVerts[pTri[nSavedTri].v2].vy;
        pPoints[1].vz = pVerts[pTri[nSavedTri].v2].vz;
        break;
    case 4:
        pPoints[0].vx = pVerts[pTri[nSavedTri].v2].vx;
        pPoints[0].vy = pVerts[pTri[nSavedTri].v2].vy;
        pPoints[0].vz = pVerts[pTri[nSavedTri].v2].vz;
        pPoints[1].vx = pVerts[pTri[nSavedTri].v0].vx;
        pPoints[1].vy = pVerts[pTri[nSavedTri].v0].vy;
        pPoints[1].vz = pVerts[pTri[nSavedTri].v0].vz;
        break;
    }
    return -1;
}
#endif


















extern int g_FieldScratchpadOffset;

// Pointer into the scratchpad area for the script VM
int FieldAllocScratchpad(int size) {
    int offset = g_FieldScratchpadOffset;

    g_FieldScratchpadOffset = offset + size;
    return FIELD_SCRATCHPAD_BASE + offset * 4;
}

void FieldFreeScratchpad(int size) {
    g_FieldScratchpadOffset -= size;
}

// Declared as an array here: reading the count as element 0 keeps retail's address-register load
extern s16 g_FieldWalkmeshTriCount[];

// Walks the walkmesh from pPos clamped to the scroll limits towards pPos. Returns -1 when the walk
// leaves the mesh, with the crossed edge in pPoints and the two positions in pOut
int func_8007CD80(VECTOR* pPos, SVECTOR* pPoints, SVec4* pOut) {
    SVECTOR ground;
    VECTOR normal;
    long nOpz;
    FieldWalkmeshTriangleRecord* pTri;
    FieldWalkmeshVertexRecord* pVerts;
    s16* pCount;
    FieldWalkmeshTriangleRecord** ppTri;
    FieldWalkmeshVertexRecord** ppVerts;
    int x;
    int z;
    int tx;
    int tz;
    int clampX;
    int clampZ;
    int nPos;
    int nRef;
    int nTri;
    int nSavedTri;
    int nMask;
    int vA;
    int vB;
    int vC;
    int i;

    tx = ((s16*)&pPos->vx)[1];
    tz = ((s16*)&pPos->vz)[1];
    pCount = g_FieldWalkmeshTriCount;
    ppTri = (FieldWalkmeshTriangleRecord**)((u8*)pCount - 0x34);
    ppVerts = (FieldWalkmeshVertexRecord**)((u8*)pCount - 0x24);
    pTri = ppTri[*pCount];
    pVerts = ppVerts[*pCount];
    nPos = (tx << 16) + tz;
    x = tx;
    z = tz;

    if (x < g_Scene.scrollLimits[0]) {
        clampX = g_Scene.scrollLimits[0];
    } else if (g_Scene.scrollLimits[0] + g_Scene.scrollLimits[2] < x) {
        clampX = g_Scene.scrollLimits[0] + g_Scene.scrollLimits[2];
    } else {
        clampX = x;
    }
    if (g_Scene.scrollLimits[1] < z) {
        clampZ = g_Scene.scrollLimits[1];
    } else if (z < g_Scene.scrollLimits[1] + g_Scene.scrollLimits[3]) {
        clampZ = g_Scene.scrollLimits[1] + g_Scene.scrollLimits[3];
    } else {
        clampZ = z;
    }
    nRef = (clampX << 16) + clampZ;

    nTri = func_8007B1C4(clampX, clampZ, g_FieldWalkmeshTriCount[0] - 1, &ground, &normal);

    for (i = 0; i < 0xF0; i++) {
        nSavedTri = nTri;
        vA = (pVerts[pTri[nTri].v0].vx << 16) + pVerts[pTri[nTri].v0].vz;
        vB = (pVerts[pTri[nTri].v1].vx << 16) + pVerts[pTri[nTri].v1].vz;
        vC = (pVerts[pTri[nTri].v2].vx << 16) + pVerts[pTri[nTri].v2].vz;

        gte_ldsxy3(vA, vB, nPos);
        gte_nclip();
        gte_stopz(&nOpz);
        gte_ldsxy3(vB, vC, nPos);
        gte_nclip();
        nMask = (u_long)nOpz >> 31;
        gte_stopz(&nOpz);
        gte_ldsxy3(vC, vA, nPos);
        gte_nclip();
        if (nOpz < 0) {
            nMask |= 2;
        }
        gte_stopz(&nOpz);
        if (nOpz < 0) {
            nMask |= 4;
        }

        switch (nMask) {
        case 0:
            i = 0xFF;
            break;
        case 1:
            nTri = pTri[nTri].n0;
            break;
        case 2:
            nTri = pTri[nTri].n1;
            break;
        case 3:
            gte_ldsxy3(vB, nPos, nRef);
            gte_nclip();
            gte_stopz(&nOpz);
            if (nOpz < 0) {
                nTri = pTri[nTri].n0;
                nMask = 1;
            } else {
                nTri = pTri[nTri].n1;
                nMask = 2;
            }
            break;
        case 4:
            nTri = pTri[nTri].n2;
            break;
        case 5:
            gte_ldsxy3(vA, nPos, nRef);
            gte_nclip();
            gte_stopz(&nOpz);
            if (nOpz < 0) {
                nTri = pTri[nTri].n2;
                nMask = 4;
            } else {
                nTri = pTri[nTri].n0;
                nMask = 1;
            }
            break;
        case 6:
            gte_ldsxy3(vC, nPos, nRef);
            gte_nclip();
            gte_stopz(&nOpz);
            if (nOpz < 0) {
                nTri = pTri[nTri].n1;
                nMask = 2;
            } else {
                nTri = pTri[nTri].n2;
                nMask = 4;
            }
            break;
        case 7:
            nTri = -1;
            break;
        }

        if (!(g_FieldWalkmeshMaterialFlags[pTri[nTri].material] & 0x800000)) {
            nTri = -1;
            break;
        }
        if (nTri == -1) {
            break;
        }
    }

    if (nTri == -1 || i == 0xF0) {
        switch (nMask) {
        case 1:
            pPoints[0].vx = pVerts[pTri[nSavedTri].v0].vx;
            pPoints[0].vy = pVerts[pTri[nSavedTri].v0].vy;
            pPoints[0].vz = pVerts[pTri[nSavedTri].v0].vz;
            pPoints[1].vx = pVerts[pTri[nSavedTri].v1].vx;
            pPoints[1].vy = pVerts[pTri[nSavedTri].v1].vy;
            pPoints[1].vz = pVerts[pTri[nSavedTri].v1].vz;
            break;
        case 2:
            pPoints[0].vx = pVerts[pTri[nSavedTri].v1].vx;
            pPoints[0].vy = pVerts[pTri[nSavedTri].v1].vy;
            pPoints[0].vz = pVerts[pTri[nSavedTri].v1].vz;
            pPoints[1].vx = pVerts[pTri[nSavedTri].v2].vx;
            pPoints[1].vy = pVerts[pTri[nSavedTri].v2].vy;
            pPoints[1].vz = pVerts[pTri[nSavedTri].v2].vz;
            break;
        case 4:
            pPoints[0].vx = pVerts[pTri[nSavedTri].v2].vx;
            pPoints[0].vy = pVerts[pTri[nSavedTri].v2].vy;
            pPoints[0].vz = pVerts[pTri[nSavedTri].v2].vz;
            pPoints[1].vx = pVerts[pTri[nSavedTri].v0].vx;
            pPoints[1].vy = pVerts[pTri[nSavedTri].v0].vy;
            pPoints[1].vz = pVerts[pTri[nSavedTri].v0].vz;
            break;
        }
        pOut->x = x;
        pOut->y = z;
        pOut->z = clampX;
        pOut->w = clampZ;
        return -1;
    }
    return 0;
}

// Round 587: unparked and re-measured exactly as the note above records - 86.66%, 1092 bytes (retail's own size), 178 differing lines, so nothing above is stale. Two residuals named straight off the head of the diff, both inside item 3 (the prologue interleave), and both LEFT UNTRIED so the next lane does not re-derive them:
//    (a) the argument spills are ordered differently: retail issues sw a1,32(sp) AFTER the nine saves and ours BEFORE them, and retail then loads position.vx, moveModified.vx, position.vz, moveModified.vz as one contiguous group into a1, v1, a3, a0 and adds position-first (addu v1,a1,v1) where ours loads position.vx into v1, moveModified.vz into v0, i.e. ours already loses the 4-load group at the first reload. So the lever to try is a reload-order one, not a register one.
//    (b) ours emits sh zero,26(sp) (out.vy = 0) and sw zero,64(sp) (nFlagMask = 0) in the ENTRY block; retail's out.vy = 0 store does not exist at all and nFlagMask's store is later, so retail's out.vy is probably never written by source (the struct local is only used for its vx/vz words), which would also free the 26(sp) slot the narrow-lh residual keeps pointing at.
//    Frame (0x78 vs retail 0x80), the (pActor->position.vx >> 16) << 16 narrow reload and the third moveModified polarity test are unchanged from the note above: all three were measured twice already and the phantom 0x50 slot is not source-reachable.
// Round 632 (this lane) re-measured the body below: 86.66% / 1092 bytes / 273 insns = retail's EXACT size, 178 differing lines. Residuals (a) (the four-load group and the addu order) and (b) (the out.vy/nFlagMask entry-block stores) are unchanged and still untried as a group.
// Round 632 MEASURED (b)'s first half: deleting 'out.vy = 0;' from the body is 87.78% / 1072 bytes / 268 insns - i.e. retail's out.vy store DOES exist in source somewhere and is worth 20 bytes (one sh plus the frame/save shift it drags), so the size-exact body must keep it; (b)'s guess that out.vy is never written is WRONG, do not delete that line again.
// Frame 0x78 against retail's 0x80, the narrow (pActor->position.vx >> 16) << 16 reload and the third moveModified polarity test are as noted above; all three measured twice before.
// Round 646 (this lane): new best 87.09% / 1092 bytes / 273 insns (retail's exact size and insn count), 174 differing lines (was 86.66 / 178). Two changes from the shape below: (1) `nPosX = pActor->position.vx;` as a source local and using it in both the out.vx sum and the nPos x half - this is what removes the narrow `lh 34(s8); sll 16` and gives retail's full-word `sra 16; sll 16` (the parked body's item 2), for free: the local's second use keeps the SI load alive so combine cannot replace it with a halfword load; (2) the two zero stores (nFlagMask, out.vy) sit between the nPos computation and the out.vz sum, which keeps the pos.vz/mov.vz reloads retail has (moving them after out.vz drops both reloads and the function to 1076 bytes / 88.03%, and moving them before nPos gives 1076 as well). Still open: the entry block's four position/moveModified loads - retail issues all four before the out.vx store and computes nRef's z sum from them, ours loads the z pair after the store (register/order permutation only, same instruction multiset), and the phantom 8-byte frame slot at 0x50 (frame 0x78 vs retail's 0x80; verified again this round that it is the only size gap left).
// Round 662 lane: new best 91.85% / 1092 bytes / 273 insns (retail's exact size and insn count), 170 differing lines - was 87.09.
// WHAT CLOSED 4.7 POINTS, in the order measured: (1) 87.09 -> 87.22 by reading 'posZ = pActor->position.vz;' BEFORE the out.vx store (the sibling func_8007C694's proven lever); (2) 87.22 -> 91.85 by ALSO hoisting the moveModified halves, i.e. reading 'posX, movX, posZ, movZ' as a group before the first store. That four-local group is what reproduces retail's contiguous 'lw 0x20 / lw 0x30 / lw 0x28 / lw 0x38' into a1/v1/a3/a0 and its position-first 'addu v1,a1,v1'; every shape that reads pActor->moveModified inline in the sums loses the group and sits at 87 (that is the 'prologue interleave' item every earlier note left open - it was source order, not the scheduler).
// MEASURED THIS ROUND AND REJECTED: the moveModified test written as three chained 'else if (moveModified.vx != 0) ...' instead of one '||' chain - 91.36% / 210 lines (retail's three-bnez polarity is not reachable that way); dead 'u_long unusedFrame[2]' declared directly after the SVECTOR - closes the frame to retail's 0x80 with all ten saves at 0x58..0x7C and both arg reads at 0x90/0x94, but an expand-time object takes the lowest free slot (0x20) and pushes all six spills +8: 91.84% / 154 lines, a score tie (keep whichever; this body has retail's six spill offsets 0x20..0x48 but a 0x78 frame, the padded one the reverse).
// STILL OPEN, all ordering inside one basic block: the out.vy=0 store (ours 'sh zero,26(sp)' lands inside the four-load group, retail's sits after 'sw zero,64(sp)'), the third moveModified test ('beqz' here, retail 'bnez'), and the nSetIndex spill (retail 'sw a1,32(sp)' after the ten saves, ours before them).
// DO NOT REDO: deleting out.vy=0 (87.78 / 1072 bytes), moving the two zero stores relative to nPos (round 646), and the phantom slot itself - it is above the spills and the six spills already sit on retail's own offsets, so no declaration closes the frame without permuting them (j-an-expand-time-slot-is-always-the-lowest / j-the-frame-and-the-slot-offsets).
// Round 671 lane: re-measured 91.85% / 1092 bytes / 273 insns = retail's exact size and insn count (170 differing lines). PRESET AXIS CLOSED (do not re-screen): gcc-2.6.0 91.70, 2.7.2-cdk 80.76, -O3 59.21, -G0 91.85 (byte-identical) - the unit stays Default.
// Round 671 MEASURED AND REJECTED: naming the material-flag mask ('s32 nMaterialMask = 0x800000;' assigned just before the loop, used in both post-loop arms) so a rematerialisable constant is live across the NormalClip calls - 87.34% / 1100 bytes / frame still 0x78, i.e. cc1 folds the value into the two AND sites and takes NO seventh slot. Combined with the dead-array results above (91.84 / 0x80 frame / spills +8) this closes the last two ways of asking source for retail's 7th var slot.
// The ONLY size gap left is that 7th slot: retail vars=0x40 (out 0x18, six spills 0x20..0x48, 0x50 unread) against our 0x38, frame 0x80 vs 0x78, so both incoming stack args read at 0x90/0x94 instead of 0x88/0x8C. Everything else left is in-block order inside one basic block: the out.vy=0 store (ours 'sh zero,26(sp)' before 'sw zero,64(sp)'), the nSetIndex spill placed before the ten saves instead of after, the third moveModified test ('beqz' vs retail 'bnez', arm layout only) and the tail join where retail keeps nY in v0 + pY in a0 (store into the jal delay slot) and we end up with nY in a0 + pY in t0 (store before the call plus a pY reload). Those four are the same residuals rounds 487/632/646 measured; no spelling has moved them.
// Round 691 lane: NEW BEST 92.07% / 1092 bytes / 273 insns (retail's exact size and insn count), 170 differing lines - was 91.85.
// WHAT MOVED IT: the moveModified test written as the NEGATED && chain, 'else if (mm.vx == 0 && mm.vy == 0 && mm.vz == 0) { nY = out.vy; } else { nY = (s16)pActor->curYPos; }', instead of the '||' chain with the arms swapped. That gives retail's three 'bnez' to the curYPos arm plus out.vy as the fall-through (the '||' form emits bnez,bnez,beqz). Do not re-reject this as a chained-else-if variant; the arm order is the whole point.
// MEASURED AND CLOSED THIS ROUND: the two zero stores' order is NOT source-controllable - swapping 'nFlagMask = 0;' and 'out.vy = 0;' in the source is byte-identical output (diffed the two diffs), and moving 'out.vy = 0;' after the flags if-block is 91.37% / 1096 bytes / 274 insns. So the 'out.vy lands inside the four-load group' residual is closed.
// LAYOUT SAFE: the unit's rodata is exactly four 8-word tables filling [0x9C,0x11C) - jtbl_8006FB8C (func_8007BEF4), FBAC (func_8007C694), FBCC (func_8007CD80), FBEC (this one) - one per stub in function order, and cc1 emits a switch table as an inline '.rdata' at the end of its own function's stream (build/src/field/main/misc4.c.s line 3517), so converting THIS function (the last of the four) puts its C table at object .rodata +0x60 = 0x8006FBEC, the right place. The chain must still be converted in address order.
// STILL OPEN at 92.07: the 8-byte frame hole (retail vars 0x40 with an unread 0x50 slot, frame 0x80 vs our 0x38/0x78, so both incoming stack args read 0x90/0x94 vs our 0x88/0x8C); the entry-block interleave (retail's a1/a2/a3 spill stores come after the nine saves, ours before, and retail keeps posX in a1/movZ in a0 where we use a2/a1); and the tail join, where retail keeps nY in v0 + pY in a0 and stores into the jal delay slot while gcc duplicates our single '*pY = nY;' into both arms and reloads pY for the call.
// Park lane (this round): un-parked and re-measured, then NEW BEST 93.12% / 1092 bytes / 273 insns
// (retail's exact size and insn count), 146 differing lines - was 92.07 / 170 lines. Nothing above is stale.
// WHAT MOVED IT (one line, and it is source order, not a register hunt): the out.vy = 0 store must be the LAST
// of the out.* assignments - 'nPos = ...; nFlagMask = 0; out.vz = (... ) >> 16; out.vy = 0;'. With out.vy = 0
// written third (before out.vz) the whole ENTRY BLOCK reallocates: v1 = position.vx lands in a1 (retail's
// register, was a2), the four-load group and 'sh zero,26(sp)' / 'sw zero,64(sp)' / the nPos spill at 0x48 all
// come out instruction-for-instruction retail's, and the entry hunk of the diff disappears entirely (24 lines).
// So round 691's 'the two zero stores' order is not source-controllable' is only true of the nFlagMask/out.vy
// SWAP; moving out.vy past out.vz (a different edit) is worth 1.05 points. MEASURED DEAD this round, one run
// each, all still 1092 / 273: the walkmeshId test as nested if/else instead of the else-if chain (byte-identical,
// 93.12 - either spelling is fine); 's32 nY;' declared first instead of after nStep (byte-identical).
// REMAINING RESIDUAL, and it is now only two things:
//  (1) the 7th var slot. MEASURED AGAIN this round on the improved body with the dead 'u_long unusedFrame[2]'
//      directly after the SVECTOR: 93.11% / 1092 bytes / 132 differing lines - frame closes to retail's 0x80, all
//      ten saves at 0x58..0x7C and BOTH incoming stack args at 0x90/0x94 (a1's spill moves 0x20 -> 0x28, i.e.
//      the dead array takes 0x20, the lowest slot, exactly as levers j-an-expand-time-slot-is-always-the-lowest
//      says), and the six spills go +8. So the two ends are 93.12 / 146 lines (frame 8 short, every used offset
//      right) and 93.11 / 132 lines (frame right, every used offset +8): a score tie, 12 shifted accesses either
//      way. The hole at 0x50 needs a RELOAD-era pseudo above the six spills; levers j-the-frame-and-the-slot-offsets
//      + round 563 (address constant) + round 671 (mask constant) + round 616 (one more live value) all measured
//      that no source shape hands one out. Keep the no-dummy body (higher score, no probe array).
//  (2) the a1 (nSetIndex) spill position - second instruction here, after the nine saves in retail - and the TAIL
//      JOIN, where retail holds nY in v0 and pY in a0 and fills the FieldSetRangeByDelta jal delay slot with
//      'sw v0,0(a0)'; cc1 puts nY in a0, so pY needs a second reload (into t0) for the store and the slot gets a
//      nop. One register tie at equal instruction count; the same tie as round 723's item (3). No spelling found
//      for it in four rounds. Preset axis closed (round 671: 2.6.0 91.70, cdk 80.76, -O3 59.21, -G0 byte-identical).
// Round 722f4 re-measured the live body at 93.12% / 1092 bytes / 146 differing lines (retail 273 insns, same
// bytes) and then closed the one lever class the earlier rounds had not tried on the TAIL JOIN: the empty
// `do { } while (0);` block boundary, which round 564/578 used to re-rank block-local temps at equal size. Three
// placements were measured and ALL are byte-identical to the plain body (93.12%, 146 lines): the barrier between
// `*pY = nY;` and the FieldSetRangeByDelta call, the store wrapped in its own do-while block, and both statements
// inside one. So the tail tie (retail a0=pY kept across the store into the jal delay slot / v0=nY; this body
// a0=nY, t0=pY, a second pY reload and a `nop` in the slot) is NOT a block-boundary artifact - it is local-alloc's
// choice of which of the two one-reference pseudos takes $a0, and no source shape tried in five rounds moves it.
// Not re-run because the shape is already retail's: the three NCLIP tests, all eight switch arms with their shared
// tails, the loop tail, the plane-height call and the shared 0x7FFFFFFF block are instruction-identical; most of
// the 146 differing lines are LABEL/RELOC text (retail prints '<.L8007D5A8+4>', ours '<func_8007D3D4+0x284>', and
// the switch operand is jtbl_8006FBEC against .rodata).
// Best: 93.12% / 1092 bytes = retail's exact size, 146 differing lines (frame 0x78 vs retail 0x80). See the long note above.
// Lane f4 re-measured the body below: 93.12% / 1092 bytes = retail's exact size, 146 differing lines. The body IS the round-691/park-lane shape (four-local hoist, out.vy = 0 last, negated && chain in the tail), so nothing above is stale.
// THE FRAME RESIDUAL, now with cc1's own numbers: the compiled .s opens '.frame $sp,120' (vars=56, regs=10, args=24) where retail is 128 (vars=64), i.e. retail's local area holds ONE MORE unreferenced 8-byte object than ours, at 0x50. A dead 'u_long unusedFrame[2]' still gives vars=64 and the right 0x80 frame but lands at 0x20 (expand-time objects are allocated before reload's six spill slots, so they can never take the top slot); measured again this lane on the improved body: 93.11% / 132 lines, the tie the note above records.
// Lane r765 re-read the FULL 146-line diff: the frame's 8-byte deficit (retail 0x80, ours 0x78) is the bulk of it - every
// saved-register and incoming-stack-arg offset is +8 in retail (0x58..0x7C vs 0x50..0x74, 0x90/0x94 vs 0x88/0x8C) - and the
// rest is label/RELOC text plus the tail join. Because all six spill slots 0x20..0x48 and 'out' at 0x18 already agree, the
// phantom slot is strictly above the last reload spill and below the saves, i.e. a 7th reload spill slot the C cannot ask for.
// TWO MORE SPELLINGS MEASURED BYTE-IDENTICAL this lane (do not retry): a 's32* pYOut = pY;' alias used for both the final store and the FieldSetRangeByDelta argument, and the moveModified test as a ternary ('? out.vy : (s16)pActor->curYPos'). Both are 93.12% / 1092 / 146.
// (exact size; note below says 92.07)
// Lane s3-f4: 94.58% / 1092 bytes = retail's size (was 93.15). 'goto returnMinusOne' on the entry nTri check only, with the label on a final
// 'return -1', shares retail's exit block. Residual: frame 0x78 vs 0x80 (the unreferenced 8-byte slot above the reload spills, as in this unit's other walkmesh
// walkers), the a1 spill is before the saves, the 0x7FFFFFFF constant sits in v1 and v0 = 0 precedes the second store, and nY is in a0 where retail keeps nY in v0 and pY in a0.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/field/nonmatchings/main/misc4", func_8007D3D4);
#else
s32 func_8007D3D4(ActorData* pActor, s32 nSetIndex, s32* pY, VECTOR* pNormal, s16* pTriIndex, s32* pYMax) {
    FieldWalkmeshTriangleRecord* pTri;
    FieldWalkmeshVertexRecord* pVerts;
    SVECTOR out;
    s32 nRef;
    s32 nFlagMask;
    s32 nPos;
    s32 nClip;
    s32 nTri;
    s32 vA;
    s32 vB;
    s32 vC;
    s32 nSavedTri;
    s32 nStep;
    s32 nY;
    s32 posX;
    s32 movX;
    s32 posZ;
    s32 movZ;
    s32 i;

    nTri = pActor->walkmeshTriIds[nSetIndex];
    pTri = g_FieldWalkmeshTriangles[nSetIndex];
    pVerts = g_FieldWalkmeshVertices[nSetIndex];
    if (nTri == -1) {
        goto returnMinusOne;
    }

    posX = pActor->position.vx;
    movX = pActor->moveModified.vx;
    posZ = pActor->position.vz;
    movZ = pActor->moveModified.vz;
    out.vx = (posX + movX) >> 16;
    nRef = (out.vx << 16) + ((posZ + movZ) >> 16);
    nPos = ((posX >> 16) << 16) + (posZ >> 16);
    nFlagMask = 0;
    out.vz = (pActor->position.vz + pActor->moveModified.vz) >> 16;
    out.vy = 0;
    if (!((pActor->flags >> (nSetIndex + 3)) & 1)) {
        nFlagMask = -(g_FieldPartyMoveInProgress < 1);
    }

    for (i = 0; i < 0x20; i++) {
        nSavedTri = nTri;
        vA = (pVerts[pTri[nTri].v0].vx << 16) + pVerts[pTri[nTri].v0].vz;
        vB = (pVerts[pTri[nTri].v1].vx << 16) + pVerts[pTri[nTri].v1].vz;
        vC = (pVerts[pTri[nTri].v2].vx << 16) + pVerts[pTri[nTri].v2].vz;

        nClip = NormalClip(vA, vB, nRef) < 0;
        if (NormalClip(vB, vC, nRef) < 0) {
            nClip |= 2;
        }
        if (NormalClip(vC, vA, nRef) < 0) {
            nClip |= 4;
        }

        switch (nClip) {
        case 0:
            i = 0xFF;
            break;
        case 1:
            nTri = pTri[nTri].n0;
            break;
        case 2:
            nTri = pTri[nTri].n1;
            break;
        case 3:
            if (NormalClip(vB, nRef, nPos) < 0) {
                nTri = pTri[nTri].n0;
            } else {
                nTri = pTri[nTri].n1;
            }
            break;
        case 4:
            nTri = pTri[nTri].n2;
            break;
        case 5:
            if (NormalClip(vA, nRef, nPos) < 0) {
                nTri = pTri[nTri].n2;
            } else {
                nTri = pTri[nTri].n0;
            }
            break;
        case 6:
            if (NormalClip(vC, nRef, nPos) < 0) {
                nTri = pTri[nTri].n1;
            } else {
                nTri = pTri[nTri].n2;
            }
            break;
        case 7:
            nTri = -1;
            break;
        }
        if (nTri == -1) {
            return -1;
        }
    }
    if (i == 0x20) {
        return -1;
    }

    FieldGetTrianglePlaneHeight(&pVerts[pTri[nTri].v0], &pVerts[pTri[nTri].v1], &pVerts[pTri[nTri].v2], &out, pNormal);
    *pTriIndex = nTri;
    nStep = pTri[nTri].stepHeight * 4;
    if (nStep < 0) {
        nStep = 0;
    }
    if (pActor->walkmeshId != nSetIndex) {
        if ((g_FieldWalkmeshMaterialFlags[pTri[nTri].material] & 0x800000 & nFlagMask) != 0) {
            *pY = 0x7FFFFFFF;
            *pYMax = 0x7FFFFFFF;
            return 0;
        }
        nY = out.vy;
    } else if ((g_FieldWalkmeshMaterialFlags[pTri[nTri].material] & 0x800000 & nFlagMask) != 0) {
        *pY = 0x7FFFFFFF;
        *pYMax = 0x7FFFFFFF;
        return 0;
    } else if (pActor->moveModified.vx == 0 && pActor->moveModified.vy == 0 && pActor->moveModified.vz == 0) {
        nY = out.vy;
    } else {
        nY = (s16)pActor->curYPos;
    }
    *pY = nY;
    FieldSetRangeByDelta(pY, pYMax, nStep);
    return 0;
returnMinusOne:
    return -1;
}
#endif














/* Best: 87.09% / 1092 bytes / 273 insns = retail's exact size and insn count. */




/* Best attempt: 86.66%, 1092 bytes = retail's EXACT size, and every block is in
   retail's order: the three NCLIP tests, the eight-arm switch (each arm's
   neighbour field, cases 3/5/6 calling NormalClip(vB|vA|vC, nRef, nPos)), the
   loop tail's `i == 0x20` exhaustion test, the plane-height call, the shared
   0x7FFFFFFF "not steppable" arm reached from both material-flag copies, and the
   single `*pY = nY; FieldSetRangeByDelta(pY, pYMax, nStep);` join whose store
   retail keeps in the jal's delay slot.
   WHAT IS MEASURED AND STILL WRONG:
   1. frame 0x78 against retail's 0x80: retail has an 8-byte local slot at
      0x50..0x57 that NOTHING in the function references (the whole .s touches
      0x18,0x1A,0x1C,0x20,0x28,0x30,0x38,0x40,0x48,0x90,0x94 and no other sp
      offset), i.e. the original source held one more in-memory local than the
      code uses - the sibling func_8007BEF4/func_8007C694 parks carry the same
      8-byte gap. A dead SCALAR leftover (`nSavedTri = nTri;`) allocates no slot
      (gcc keeps it in a register and drops the copy), but levers.md
      j-an-unused-local-array-is says an ARRAY local takes its slot at expand
      time: a dead 8-byte array (or a second SVECTOR) is the next thing to try.
   2. `(pActor->position.vx >> 16) << 16` comes out as `lh 0x22(a0); sll 16`
      (combine narrows it) where retail keeps the full word loaded for the x sum
      and does `sra 16; sll 16`. Identical residual to func_8007BEF4's note.
   3. prologue: retail issues all four position/moveModified loads before the
      first store to `out`; here gcc stores out.vx first, and a store to an
      addressable local blocks the CSE of the later pos.vz/mod.vz loads.
   4. the third moveModified test compiles to `beqz` where retail's three tests
      are all `bnez` (arm layout only, same instruction count).
   NOT to be undone: case 6 must be written `< 0 -> n1 else n2` (that is the
   polarity retail's `bgez n2` branch and its n1-before-n2 block order show);
   writing it `>= 0 -> n2 else n1` inverts the branch and swaps the two shared
   neighbour blocks. An earlier body that duplicated `*pY = out.vy;
   FieldSetRangeByDelta(...)` in both arms measured 89.29% but only 1080 bytes
   (12 short of retail, so it could never link) because gcc merged the two
   copies; the nY-local shape above is the one that reproduces retail's tail.
   Permuter: 4 min, base=2598 best=2353 - the only real edit was hoisting the
   pVerts load above nTri, which measured 86.16% / 1096 bytes on port (worse);
   the rest of the candidate was `if (1) {}` noise.
   Round 487, item 1 measured (unparked, re-scored 86.66% / 1092 bytes, 160
   differing lines on the shape below): retail's frame is 0x80 = vars 0x40
   (eight 8-byte slots at 0x18..0x57) + the ten saves at 0x58..0x7C, and the
   slots are out 0x18, nSetIndex 0x20, pY 0x28, pNormal 0x30, pVerts 0x38,
   nFlagMask 0x40, nPos 0x48, then 0x50..0x57 with no access at all; the 5th and
   6th parameters are read at 0x90/0x94, i.e. frame 0x80 + 0x10. A dead
   `u_long unusedFrame[2]` does close the frame to 0x80 and puts the saves and
   the 0x90/0x94 argument reads on retail's exact offsets, but an expand-time
   object takes the FIRST var slot: the array lands at 0x20 and pushes all six
   spill slots +8 (still 86.66%, 160 differing lines). So the phantom has to be
   a reload-era spill slot ABOVE the six spills, which levers.md
   j-an-expand-time-slot-is-always-the-lowest says is not source-reachable from
   a body of this shape - the same conclusion j-a-small-aggregate-mid-list has.
   Round 487, item 3 measured: moving `nPos = ...` above `nFlagMask = 0;` (retail
   computes nPos's two halves right after nRef but stores it after out.vy) is
   86.59%, and it does not restore retail's full-word `sra 16 / sll 16` for the x
   half - our compile still reloads it narrow as `lh 0x22(fp)`, because the store
   to out.vx has already killed the loaded word.
   Round 500: the body had been parked WITHOUT its 's32 nSavedTri;' line, so it
   could not compile and the 86.66% above came from a stale object. Re-measured
   with the declaration: 86.66% / 1092 bytes / 273 insns (retail 273 insns /
   1092 bytes - the byte count IS retail's), 178 differing lines. The dead
   `u_long unusedFrame[2]` was also tried as the FIRST declaration, not only as a
   mid-list one: it lands at 0x20 in either position (an expand-time object takes
   the lowest slot regardless of declaration order), which does close the frame to
   retail's 0x80 but pushes a1/a2/a3 from 0x20/0x28/0x30 to 0x28/0x30/0x38;
   differing lines 178 -> 160, score still 86.66%. So the phantom slot at 0x50 is
   a reload-era slot above the six spills on both positions, as the two levers
   above say. Not re-run: the still-undiagnosed bulk of the 160 lines (items 2 and
   3: the narrow `lh 0x22(fp)` x half and the prologue load/store interleave). */


int FieldGetDominantComponent(int x, int y, int z);

void FieldNormalizeVecByDominantAxis(VECTOR* pVec, VECTOR* pOut) {
    int nDominantAxis;

    nDominantAxis = FieldGetDominantComponent(pVec->vx, pVec->vy, pVec->vz);
    pVec->vx >>= 12;
    pVec->vy >>= 12;
    pVec->vz >>= 12;
    if (nDominantAxis < 0) {
        pVec->vx = -pVec->vx;
        pVec->vy = -pVec->vy;
        pVec->vz = -pVec->vz;
    }
    VectorNormal(pVec, pOut);
}

// Returns whichever component has the largest absolute value
int FieldGetDominantComponent(int x, int y, int z) {
    int nAbsX = x;
    int nAbsY = y;
    int nAbsZ = z;

    if (nAbsX < 0) {
        nAbsX = -nAbsX;
    }
    if (nAbsY < 0) {
        nAbsY = -nAbsY;
    }
    if (nAbsZ < 0) {
        nAbsZ = -nAbsZ;
    }

    if (nAbsX >= nAbsY && nAbsX >= nAbsZ) {
        return x;
    }
    if (nAbsY >= nAbsX && nAbsY >= nAbsZ) {
        return y;
    }
    if (nAbsZ >= nAbsX && nAbsZ >= nAbsY) {
        return z;
    }
    return 0;
}




