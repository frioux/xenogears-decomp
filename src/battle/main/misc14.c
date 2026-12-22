#include "common.h"
#include "psyq/libgpu.h"
#include "libgear/main.h"
#include "battle/actor.h"
#include "battle/battle_work.h"
#include "system/controller.h"
#include "battle/state.h"

// The status and slot mask tables hold one entry per bit of a u16 mask word.
#define BATTLE_MASK_BIT_COUNT 16
// The debug pages g_DebugPageIndex cycles through.
#define BATTLE_DEBUG_PAGE_COUNT 5
// The status flag bits that get a column sprite: BattleBuildFlaggedSlotSpriteColumn
// builds one sprite per set bit among the lowest BATTLE_STATUS_ICON_COUNT of them.
#define BATTLE_STATUS_ICON_COUNT 5
// The per-slot effect counter records BattleUpdatePauseAndEffectTimers steps: one
// D_800D32F8 slot pointer and one pair of counter entries each (stride 8 in the tables).
#define BATTLE_EFFECT_SLOT_COUNT 3
// Stride of one slot's entry in the D_800CDCB8/BC/D0/D4 counter tables, one s32 each.
#define BATTLE_EFFECT_SLOT_STRIDE 8
// Digit sprite ids are indices into the value glyph set that starts at this id.
#define BATTLE_VALUE_DIGIT_SPRITE_BASE 0x92
// Status icon sprite ids are indices into the icon set that starts at this id.
#define BATTLE_STATUS_ICON_SPRITE_BASE 0xC4
// The sounds the pause menu plays for a cursor move, a confirmed key and a cancelled one.
#define BATTLE_SOUND_MENU_MOVE 0x4C
#define BATTLE_SOUND_MENU_DECIDE 0x4D
#define BATTLE_SOUND_MENU_CANCEL 0x4E
// The g_BattleMenuEvent id that says the menu is gone, not a key that was pressed.
#define BATTLE_MENU_EVENT_EXIT 0xFF
// The g_BattleMenuEvent ids BattlePollMenuEvent posts for a cursor move and for each of the
// four face buttons, then for the debugger's page turn and slot reset, select and start.
// What the poll posts when no key produced one; the menus' own loops wait on it.
#define BATTLE_MENU_EVENT_DEBUG_PAGE 0xB
#define BATTLE_MENU_EVENT_DEBUG_SLOT 0xC
#define BATTLE_MENU_EVENT_SELECT 0xD
#define BATTLE_MENU_EVENT_START 0xE
// A slot's stored gauge (BattleSlotMenuStatus.storedGauge) is clamped at it; the debug key in
// BattlePollMenuEvent sets the first three slots to it.
#define BATTLE_SLOT_STORED_GAUGE_MAX 28
// The sub-image scroll BattleUpdateImageUpload animates: it steps up to the first of these,
// then rewinds to the second and counts back down.
#define BATTLE_UPLOAD_SCROLL_MAX 129
#define BATTLE_UPLOAD_SCROLL_REWIND 124
// The source word offset BattleUploadImageFrame wraps at: the end of the sub-image source.
#define BATTLE_UPLOAD_SOURCE_WORD_LIMIT 199

// Partial view of the per-frame battle work block (g_BattleDisplayState). The shared
// include/battle/battle_work.h owns the type other units read; this view names
// only the sub-image upload state this unit advances each frame.
typedef struct {
    /* 0x000 */ u8 unk0[0x30];
    /* 0x030 */ u32 sourceWordOffset; // word offset into each sub-image source, 4 words per upload
    /* 0x034 */ u8 unk34[0x6C];
    /* 0x0A0 */ u8 effectTimersActive; // BattleUpdatePauseAndEffectTimers returns unless set
    /* 0x0A1 */ u8 unkA1[0x8];
    /* 0x0A9 */ u8 moveSteps; // position interpolation steps accumulated, 6 per frame
    /* 0x0AA */ u8 frameCount; // incremented every update; the upload runs on odd values
    /* 0x0AB */ u8 sizeSteps; // size increment steps accumulated, 1 per frame
    /* 0x0AC */ u8 unkAC;
    /* 0x0AD */ u8 actorDrawActive; // BattleDrawGearPanelWanderingCursor returns unless set
    /* 0x0AE */ u8 unkAE[0x1C];
    /* 0x0CA */ u8 slotTimersActive; // set to tick the 0x10 prim pool timers down
    /* 0x0CB */ u8 unkCB[0x4];
    /* 0x0CF */ u8 battleMenuOpen;
} BattleUploadState; // Size: 0xD0 (lower bound: other units reach 0xFC)

// Partial view of the battle work block (g_BattleGraphicsWork): the sub-image descriptors
// LoadImage uploads and the scroll BattleUpdateImageUpload animates.
typedef struct {
    /* 0x0000 */ u8 unk0[0x6410];
    /* 0x6410 */ s32 scrollOffset; // sub-image scroll, steps by 4 between 0x7C and 0x81
    /* 0x6414 */ u8 scrollRowPrimStart; // prim index the scroll row's prim was built at
    /* 0x6415 */ u8 scrollActive; // while set, scrollOffset steps every update
    /* 0x6416 */ u8 scrollDir; // 0 counts scrollOffset up to 0x81, 1 counts down
    /* 0x6417 */ u8 unk6417[0x2539];
    /* 0x8950 */ RECT uploadRect[4];
} BattleUploadWork; // Size: 0x8970 (lower bound: other units reach 0xA2C8)

// Partial view of the per-slot battle actor reached through D_800D32F8: only the
// four animation-done flags at 0x15F8 are named here.
typedef struct {
    /* 0x0000 */ u8 unk0[0x15F8];
    /* 0x15F8 */ u8 hasSecondCounter; // set while the slot has two counters to step, not one
    /* 0x15F9 */ u8 countersRunning; // cleared once both of the slot's counters are done
    /* 0x15FA */ u8 firstCounterDone; // first counter done
    /* 0x15FB */ u8 secondCounterDone; // second counter done
} BattleActorAnimFlags; // Size: 0x15FC (lower bound, the actor continues past it)

extern u16 g_BattleStatusBitMasks[];
extern u16 g_BattleSlotBitMasks[];
extern u8 g_BattleDisplayMode;
extern u8 g_BattleSlotFuels[];
extern u8 g_BattleSlotMaxFuels[];
extern u8 g_BattleValueDigitSpriteIds[];
extern s32 g_BattleLerpStepsPerFrame;
extern u8 g_BattleLerpDirX;
extern s32 g_BattleLerpStepX;
extern u8 g_BattleLerpDirY;
extern s32 g_BattleLerpStepY;
extern s32 g_BattleLerpFracX;
extern s32 g_BattleLerpFracY;
extern s32 g_BattleLerpStartX;
extern s32 g_BattleLerpTargetX;
extern s32 g_BattleLerpStartY;
extern s32 g_BattleLerpTargetY;
extern u8 g_BattleLerpDone;
extern BattleActorAnimFlags* D_800D32F8[];
extern void func_801DF270(void);
extern void func_801DF4C0(void);
extern u8 g_BattleActionPenaltyPercent;
extern u8 g_BattleValueDigits[];
extern u8 D_800CDCB8[];
extern u8 D_800CDCBC[];
extern u8 D_800CDCD0[];
extern u8 D_800CDCD4[];
extern u8 g_BattleAlternateSpriteFlag;
extern u16 g_BattleStatusFlags;
extern u16 g_BattleActionChanceAmount;
extern s32 g_BattleCursorWanderDestinations[];
extern u8 GameRandomByteRange(s32 arg0, u8 arg1);
extern void BattleSetupLinearMove(s32 arg0, s32 arg1, s32 arg2, s32 arg3);
extern u16 BattleMaskHasStatusBit(u16 mask, u8 idx);
extern u8 g_BattlePrimStartIndex;
// Array alias of the same storage: the scalar's & folds to the global at every use,
// so only an array keeps a real pseudo whose address can be formed once.
extern u8 g_BattlePrimStartIndexBytes[] __asm__("g_BattlePrimStartIndex");
extern u8* g_BattleSpriteColumnWork;
extern s32 BattleDrawSpritePackage(); // called without a prototype
extern void BattleSetPrimGrey80BlendAdd(u8* p);
extern Temp8* g_BattleSoundBankMain;
extern void SoundPlaySoundEffectOnLastPair(s32 arg0);
extern void BattleDrawSlotSpriteColumns(void);
extern void BattleBuildFlaggedSlotSpriteColumn(void);
extern void BattleBuildBlendedSprite(void);
extern void BattleBuildGrey80BlendSpriteColumnPair(void);
extern void BattleBuildGearAttackDigits(void);
extern void BattleBuildGearChanceDigits(void);
extern void BattleBuildGearPenaltyDigits(void);
extern void BattleBuildGearAgilityDigits(void);
extern void BattleUpdatePauseMenu(u8 arg0);
extern void BattleUpdateImageUpload(u8 arg0);
extern void BattleUpdatePauseAndEffectTimers(u8 arg0);
extern int rand(void);
extern BattleUploadWork *g_BattleGraphicsWork;
extern BattleUploadState *g_BattleDisplayState;
extern u8 g_BattlePauseActive;
extern BattlePrimPoolSlot *g_BattlePrimPool;
extern u8 g_BattleExitState;
extern u8 g_BattleMenuEvent;
extern s32 *g_DebuggerState;
extern u16 g_C1ButtonStatePressedOnce;
extern u16 g_C1ButtonStateReleased;
extern int g_SpuChannelMask;
extern int ControllerGetType(int controllerIndex);
extern int ControllerIsStateStackFull(void);
extern void ControllerResetState(void);
extern int ControllerPopState(void);
extern void GraphicsDrawPauseLetters(int x, int y);
extern void SoundMuteAllSpuChannels(void);
extern void SoundEnableAllSpuChannels(void);
// The two bytes of the menu's event history: `last` is the event the menu had last
// frame (the shared header's g_BattleLastMenuEvent), `previous` the event before it.
typedef struct {
    /* 0x0 */ u8 previous;
    /* 0x1 */ u8 last;
} BattleMenuEventHistory; // Size: 0x2

// Partial view of the command queue header (BattleCommandQueue in src/battle/main/misc4.c):
// only the byte that says a queued command has run is named here.
typedef struct {
    /* 0x000 */ u8 unk0[0x2DB];
    /* 0x2DB */ u8 commandFinished;
} BattleCommandQueueTail; // Size: 0x2DC

extern BattleCommandQueueTail* g_BattleCommandQueue;
extern BattleTableEntry g_BattleWorkBlock[];
extern BattleMenuEventHistory g_BattleMenuEventHistory;
extern u8 g_DebugPageIndex;
extern u8 g_BattleDebugFontLoaded;
extern void BattlePlaySoundIfEnabled(u8 arg0);
extern void FontSetExternalBuffer(void* pFont);
extern void* FontLoadFont(s32 startX, s32 startY, s32 width, s32 height, s32 maxLetters, u32 flags, s32 texpageX, s32 texpageY, s32 clutX, s32 clutY, void* pCompressedFontFile);
extern u8 g_BattleGearAttackDigits[];
extern u8 g_BattleGearChanceDigits[];
extern u8 g_BattleSceneRunning;
extern u8 g_BattleGearAttackLevel;
extern u8 g_BattleActionAgility;
extern u8 g_BattleCursorScrollState;
extern s32 g_BattleCursorScrollY;
extern u16 g_BattleActionAttackAmount;
extern void BattleTickSlotCountdowns(void);
extern void BattlePollMenuEvent(s32 arg0);
extern void BattleParseNumberToDigits(u32 arg0);
extern void BattleSetPrimGrey80BlendSub(u8 *p);

void BattleStepTwoAxisInterpolation(void) {
    s32 i = 0;

    for (i = 0; i < g_BattleLerpStepsPerFrame; i++) {
        if (g_BattleLerpDirX != 0) {
            g_BattleLerpFracX -= g_BattleLerpStepX;
        } else {
            g_BattleLerpFracX += g_BattleLerpStepX;
        }
        if (g_BattleLerpDirY != 0) {
            g_BattleLerpFracY -= g_BattleLerpStepY;
        } else {
            g_BattleLerpFracY += g_BattleLerpStepY;
        }
    }
    if (g_BattleLerpStepX == 0x100) {
        if (g_BattleLerpDirX != 0) {
            if (g_BattleLerpFracX / 0x100 + g_BattleLerpStartX < g_BattleLerpTargetX) {
                g_BattleLerpDone = 1;
            }
        } else if (g_BattleLerpTargetX < g_BattleLerpFracX / 0x100 + g_BattleLerpStartX) {
            g_BattleLerpDone = 1;
        }
    } else if (g_BattleLerpDirY != 0) {
        if (g_BattleLerpFracY / 0x100 + g_BattleLerpStartY < g_BattleLerpTargetY) {
            g_BattleLerpDone = 1;
        }
    } else if (g_BattleLerpTargetY < g_BattleLerpFracY / 0x100 + g_BattleLerpStartY) {
        g_BattleLerpDone = 1;
    }
}
// The column work buffer's sprite position.
typedef struct {
    u8 pad0[0x5D9C];
    u16 x;
    u16 y;
} BattleColumnPosView;

#define POS ((BattleColumnPosView*)g_BattleSpriteColumnWork)

void BattleDrawGearPanelWanderingCursor(void) {
    s32 i;
    s32 j;
    s32 sx;
    s32 sy;
    s32 x;
    s32 y;
    u8 *pPrimStartIndex;

    if (g_BattleDisplayState->actorDrawActive == 0) {
        return;
    }
    if (g_BattleLerpDone != 0) {
        if ((u8)GameRandomByteRange(0, 0x63) >= 0x60) {
            BattleSetupLinearMove(POS->x, POS->y,
                g_BattleCursorWanderDestinations[(u8)GameRandomByteRange(0, 4)], g_BattleCursorWanderDestinations[(u8)GameRandomByteRange(0, 4) + 5]);
        }
    }
    if (g_BattleLerpDone == 0) {
        BattleStepTwoAxisInterpolation();
        POS->x = *(u16*)&g_BattleLerpStartX + g_BattleLerpFracX / 0x100;
        POS->y = *(u16*)&g_BattleLerpStartY + g_BattleLerpFracY / 0x100;
    }
    g_BattleSpriteColumnWork[0x5D72] = BattleDrawSpritePackage(0xB9, (s32)(g_BattleSpriteColumnWork + 0xD20), (s16)POS->x, (s16)POS->y);
    pPrimStartIndex = g_BattlePrimStartIndexBytes;
    g_BattleSpriteColumnWork[0x5D94] = *pPrimStartIndex;
    g_BattleSpriteColumnWork[0x5D71] = BattleDrawSpritePackage((POS->x & 0xF) + 0xA9, (s32)(g_BattleSpriteColumnWork + 0x3C0), 0xA0, 0x64);
    g_BattleSpriteColumnWork[0x5D93] = *pPrimStartIndex;
    g_BattleSpriteColumnWork[0x5D73] = BattleDrawSpritePackage(0x82, (s32)(g_BattleSpriteColumnWork + 0xFA0), (s16)POS->x, (s16)POS->y);
    g_BattleSpriteColumnWork[0x5D95] = *pPrimStartIndex;
    for (i = 0; i < g_BattleSpriteColumnWork[0x5D72]; i++) {
        BattleSetPrimGrey80BlendAdd(g_BattleSpriteColumnWork + ((i * 2 + g_BattleSpriteColumnWork[0x5D94]) * 0x28 + 0xD20));
    }
    for (i = 0; i < g_BattleSpriteColumnWork[0x5D73]; i++) {
        BattleSetPrimGrey80BlendAdd(g_BattleSpriteColumnWork + ((i * 2 + g_BattleSpriteColumnWork[0x5D95]) * 0x28 + 0xFA0));
    }
    for (i = 0; i < g_BattleSpriteColumnWork[0x5D71]; i++) {
        BattleSetPrimGrey80BlendAdd(g_BattleSpriteColumnWork + ((i * 2 + g_BattleSpriteColumnWork[0x5D93]) * 0x28 + 0x3C0));
    }
    g_BattleSpriteColumnWork[0x5D96] = BattleDrawSpritePackage((POS->y & 0xF) + 0xC9, (s32)(g_BattleSpriteColumnWork + 0x32A0), (s16)POS->x, (s16)POS->y);
    g_BattleSpriteColumnWork[0x5D97] = g_BattlePrimStartIndex;
    for (i = 0; i < g_BattleSpriteColumnWork[0x5D96]; i++) {
        BattleSetPrimGrey80BlendSub(g_BattleSpriteColumnWork + ((i * 2 + g_BattleSpriteColumnWork[0x5D97]) * 0x28 + 0x32A0));
    }
    if (g_BattleLerpDone == 0) {
        i = 0;
        sy = 0xA << 16;
        for (; i < 2; i++) {
            j = 0;
            sx = 0x82 << 16;
            for (; j < 0xA; j++) {
                x = sx >> 16;
                y = sy >> 16;
                BattleDrawSpritePackage(GameRandomByteRange(0, 9) + 0xBA, (s32)(g_BattleSpriteColumnWork + ((i * 0xA + j) * 0x50 + 0x46A0)), x, y);
                BattleSetPrimGrey80BlendAdd(g_BattleSpriteColumnWork + (((i * 0xA + j) * 2 + *(s32*)&g_BattlePrimStartIndex) * 0x28 + 0x46A0));
                sx += 0x60000;
            }
            sy += 0xBD << 16;
        }
        g_BattleSpriteColumnWork[0x5D98] = g_BattlePrimStartIndex;
    }
}









void BattleBuildFlaggedSlotSpriteColumn(void) {
    s32 i = 0;
    s32 pitch = 0x6E << 16;
    s32 off;

    g_BattleSpriteColumnWork[0x5DA1] = 0;
    for (i = 0; i < BATTLE_STATUS_ICON_COUNT; i++) {
        if (BattleMaskHasStatusBit(g_BattleStatusFlags, i) != 0) {
            off = g_BattleSpriteColumnWork[0x5DA1] * BATTLE_SPRITE_PACKAGE_SIZE + 0x4CE0;
            g_BattleSpriteColumnWork[0x5DA1] += BattleDrawSpritePackage(i + BATTLE_STATUS_ICON_SPRITE_BASE, (s32)(off + (s32)g_BattleSpriteColumnWork), 0xE0, pitch >> 16);
            pitch += 0xA0000;
        }
    }
    g_BattleSpriteColumnWork[0x5DA0] = g_BattlePrimStartIndex;
    *(u16*)(g_BattleSpriteColumnWork + 0x5DA2) = 0;
}
void BattleBuildBlendedSprite(void) {
    s32 spriteId;
    s32 primOffset;
    s32 i;

    spriteId = 0xA0;
    if (g_BattleAlternateSpriteFlag != 0) {
        spriteId = 0xA1;
    }
    g_BattleSpriteColumnWork[0x5D75] = BattleDrawSpritePackage(spriteId, (s32)(g_BattleSpriteColumnWork + 0x3AC0), 0xA0, 0x64);
    g_BattleSpriteColumnWork[0x5D84] = g_BattlePrimStartIndex;
    for (i = 0; i < g_BattleSpriteColumnWork[0x5D75]; i++) {
        primOffset = (i * 2 + g_BattleSpriteColumnWork[0x5D84]) * sizeof(POLY_FT4) + 0x3AC0;
        BattleSetPrimGrey80BlendAdd((u8*)(primOffset + (s32)g_BattleSpriteColumnWork));
    }
}
void BattleBuildGrey80BlendSpriteColumnPair(void) {
    u8 attackLevel;
    u8 slotA;
    u8 slotB;
    s32 i;

    attackLevel = g_BattleGearAttackLevel;
    slotA = attackLevel - 0x5D;
    slotB = attackLevel - 0x25;
    g_BattleSpriteColumnWork[0x5D77] = BattleDrawSpritePackage(slotA, (s32)(g_BattleSpriteColumnWork + 0x3E80), 0xA0, 0x64);
    g_BattleSpriteColumnWork[0x5D86] = g_BattlePrimStartIndex;
    g_BattleSpriteColumnWork[0x5D7F] = BattleDrawSpritePackage(slotB, (s32)(g_BattleSpriteColumnWork + 0x43D0), 0xA0, 0x64);
    g_BattleSpriteColumnWork[0x5D8E] = g_BattlePrimStartIndex;
    for (i = 0; i < g_BattleSpriteColumnWork[0x5D77]; i++) {
        BattleSetPrimGrey80BlendAdd(g_BattleSpriteColumnWork + ((i * 2 + g_BattleSpriteColumnWork[0x5D86]) * sizeof(POLY_FT4) + 0x3E80));
    }
    for (i = 0; i < g_BattleSpriteColumnWork[0x5D7F]; i++) {
        BattleSetPrimGrey80BlendSub(g_BattleSpriteColumnWork + ((i * 2 + g_BattleSpriteColumnWork[0x5D8E]) * sizeof(POLY_FT4) + 0x43D0));
    }
}
void BattleBuildGearAttackDigits(void) {
    s32 i = 0;
    s32 pitch = 0x11A << 16;
    s32 off;
    s32 off2;

    BattleParseNumberToDigits(g_BattleActionAttackAmount);
    while (i < 5) {
        s32 digit = g_BattleGearAttackDigits[i++];
        if (digit != BATTLE_VALUE_DIGIT_NONE) {
            off = g_BattleSpriteColumnWork[0x5D78] * BATTLE_SPRITE_PACKAGE_SIZE + 0x4E70;
            g_BattleSpriteColumnWork[0x5D78] += BattleDrawSpritePackage(digit + BATTLE_VALUE_DIGIT_SPRITE_BASE, (s32)(off + (s32)g_BattleSpriteColumnWork), pitch >> 16, 0x46);
            pitch += 0x60000;
        }
    }
    g_BattleSpriteColumnWork[0x5D87] = g_BattlePrimStartIndex;
    for (i = 0; i < g_BattleSpriteColumnWork[0x5D78]; i++) {
        BattleSetPrimGrey80BlendAdd((u8*)((off2 = (i * 2 + g_BattleSpriteColumnWork[0x5D87]) * sizeof(POLY_FT4) + 0x4E70) + (s32)g_BattleSpriteColumnWork));
    }
}
void BattleBuildGearChanceDigits(void) {
    s32 i;
    s32 n;
    s32 pitch;
    s32 columnBase;
    s32 off;
    s32 off2;

    columnBase = 0x4FB0;
    if (g_BattleGearAttackLevel < 4) {
        BattleParseNumberToDigits(g_BattleActionChanceAmount);
        i = 0;
        n = 0;
        pitch = 0x11A << 16;
        while (i < 2) {
            s32 digit = g_BattleGearChanceDigits[i++];
            if (digit != BATTLE_VALUE_DIGIT_NONE) {
                off = g_BattleSpriteColumnWork[0x5D79] * BATTLE_SPRITE_PACKAGE_SIZE + 0x4FB0;
                g_BattleSpriteColumnWork[0x5D79] += BattleDrawSpritePackage(digit + BATTLE_VALUE_DIGIT_SPRITE_BASE, (s32)(off + (s32)g_BattleSpriteColumnWork), pitch >> 16, 0x4E);
                pitch += 0x60000;
                n++;
            }
        }
        g_BattleSpriteColumnWork[0x5D79] += BattleDrawSpritePackage(0x9D, (s32)((g_BattleSpriteColumnWork[0x5D79] * BATTLE_SPRITE_PACKAGE_SIZE + columnBase) + (s32)g_BattleSpriteColumnWork), (s16)(0x11A + n * 6), 0x4E);
    } else {
        g_BattleSpriteColumnWork[0x5D79] = BattleDrawSpritePackage(0xA2, (s32)(g_BattleSpriteColumnWork + 0x4FB0), 0x11A, 0x4E);
    }
    g_BattleSpriteColumnWork[0x5D88] = g_BattlePrimStartIndex;
    for (i = 0; i < g_BattleSpriteColumnWork[0x5D79]; i++) {
        BattleSetPrimGrey80BlendAdd((u8*)((off2 = (i * 2 + g_BattleSpriteColumnWork[0x5D88]) * sizeof(POLY_FT4) + 0x4FB0) + (s32)g_BattleSpriteColumnWork));
    }
}
void BattleBuildGearPenaltyDigits(void) {
    s32 i = 0;
    s32 columnBase;
    s32 n = 0;
    s32 pitch = 0x11A << 16;
    s32 off;
    s32 off2;

    columnBase = 0x50A0;
    BattleParseNumberToDigits(g_BattleActionPenaltyPercent);
    for (i = 0; i < BATTLE_STATUS_DIGIT_COUNT; i++) {
        if (g_BattleValueDigits[i] != BATTLE_VALUE_DIGIT_NONE) {
            off = g_BattleSpriteColumnWork[0x5D7A] * BATTLE_SPRITE_PACKAGE_SIZE + 0x50A0;
            g_BattleSpriteColumnWork[0x5D7A] += BattleDrawSpritePackage(g_BattleValueDigits[i] + BATTLE_VALUE_DIGIT_SPRITE_BASE, (s32)(off + (s32)g_BattleSpriteColumnWork), pitch >> 16, 0x56);
            pitch += 0x60000;
            n++;
        }
    }
    g_BattleSpriteColumnWork[0x5D7A] += BattleDrawSpritePackage(0x9D, (s32)((g_BattleSpriteColumnWork[0x5D7A] * BATTLE_SPRITE_PACKAGE_SIZE + columnBase) + (s32)g_BattleSpriteColumnWork), (s16)(0x11A + n * 6), 0x56);
    g_BattleSpriteColumnWork[0x5D89] = g_BattlePrimStartIndex;
    for (i = 0; i < g_BattleSpriteColumnWork[0x5D7A]; i++) {
        off2 = (i * 2 + g_BattleSpriteColumnWork[0x5D89]) * sizeof(POLY_FT4) + 0x50A0;
        BattleSetPrimGrey80BlendAdd(&g_BattleSpriteColumnWork[off2]);
    }
}

void BattleBuildGearAgilityDigits(void) {
    s32 i = 0;
    s32 pitch = 0x11A << 16;
    s32 off;
    s32 off2;

    BattleParseNumberToDigits(g_BattleActionAgility);
    while (i < 2) {
        s32 digit = g_BattleGearChanceDigits[i++];
        if (digit != BATTLE_VALUE_DIGIT_NONE) {
            off = g_BattleSpriteColumnWork[0x5D7B] * BATTLE_SPRITE_PACKAGE_SIZE + 0x51E0;
            g_BattleSpriteColumnWork[0x5D7B] += BattleDrawSpritePackage(digit + BATTLE_VALUE_DIGIT_SPRITE_BASE, (s32)(off + (s32)g_BattleSpriteColumnWork), pitch >> 16, 0x5E);
            pitch += 0x60000;
        }
    }
    g_BattleSpriteColumnWork[0x5D8A] = g_BattlePrimStartIndex;
    for (i = 0; i < g_BattleSpriteColumnWork[0x5D7B]; i++) {
        BattleSetPrimGrey80BlendAdd((u8*)((off2 = (i * 2 + g_BattleSpriteColumnWork[0x5D8A]) * sizeof(POLY_FT4) + 0x51E0) + (s32)g_BattleSpriteColumnWork));
    }
}

void BattleBuildGearFuelDigits(u8 slot) {
    s32 i = 0;
    s32 pitch = 0x20 << 16;

    g_BattleSpriteColumnWork[0x5D7C] = 0;
    BattleParseNumberToDigits(*(u16*)(g_BattleSlotFuels + slot * 0x170));
    while (i < BATTLE_VALUE_DIGIT_COUNT) {
        s32 digit = g_BattleValueDigitSpriteIds[i++];
        if (digit != BATTLE_VALUE_DIGIT_NONE) {
            s32 off = g_BattleSpriteColumnWork[0x5D7C] * BATTLE_SPRITE_PACKAGE_SIZE + 0x5280;
            g_BattleSpriteColumnWork[0x5D7C] += BattleDrawSpritePackage(digit + BATTLE_VALUE_DIGIT_SPRITE_BASE, (s32)(off + (s32)g_BattleSpriteColumnWork), pitch >> 16, 0xCC);
        }
        pitch += 0x80000;
    }
    g_BattleSpriteColumnWork[0x5D8B] = g_BattlePrimStartIndex;
    g_BattleSpriteColumnWork[0x5D7D] = 0;
    BattleParseNumberToDigits(*(u16*)(g_BattleSlotMaxFuels + slot * 0x170));
    i = 0;
    pitch = 0x48 << 16;
    for (; i < BATTLE_VALUE_DIGIT_COUNT; i++) {
        if (g_BattleValueDigitSpriteIds[i] != BATTLE_VALUE_DIGIT_NONE) {
            s32 off = g_BattleSpriteColumnWork[0x5D7D] * BATTLE_SPRITE_PACKAGE_SIZE + 0x53C0;
            g_BattleSpriteColumnWork[0x5D7D] += BattleDrawSpritePackage(g_BattleValueDigitSpriteIds[i] + BATTLE_VALUE_DIGIT_SPRITE_BASE, (s32)(off + (s32)g_BattleSpriteColumnWork), pitch >> 16, 0xCC);
            pitch += 0x80000;
        }
    }
    {
        s32 off = g_BattleSpriteColumnWork[0x5D7D] * BATTLE_SPRITE_PACKAGE_SIZE + 0x53C0;
        g_BattleSpriteColumnWork[0x5D7D] += BattleDrawSpritePackage(0x9C, (s32)(off + (s32)g_BattleSpriteColumnWork), 0x41, 0xCC);
    }
    g_BattleSpriteColumnWork[0x5D8C] = g_BattlePrimStartIndex;
}

void BattleBuildSpritePrimLists(void) {
    BattleDrawSlotSpriteColumns();
    BattleBuildFlaggedSlotSpriteColumn();
    BattleBuildBlendedSprite();
    BattleBuildGrey80BlendSpriteColumnPair();
    BattleBuildGearAttackDigits();
    BattleBuildGearChanceDigits();
    BattleBuildGearPenaltyDigits();
    BattleBuildGearAgilityDigits();
}
u16 BattleRandomRange(u16 low, u16 high) {
    s32 rem;
    s32 range;

    if (low == 0xFFFF) {
        return 0xFFFF;
    }
    if (high == 0) {
        return 0;
    }
    if (low == high) {
        return low;
    }
    range = high - low;
    if (range > 0xFFFE) {
        return rand();
    }
    rem = (u16)rand() % (range + 1);
    return (u16)(low + rem);
}
u16 BattleStatusBitMask(u8 idx) {
    return g_BattleStatusBitMasks[idx];
}
u16 BattleSlotBitMask(u8 idx) {
    return g_BattleSlotBitMasks[idx];
}
u16 BattleStatusBitMaskInverted(u8 idx) {
    return ~g_BattleStatusBitMasks[idx];
}
u16 BattleSlotBitMaskInverted(u8 idx) {
    return ~g_BattleSlotBitMasks[idx];
}
u16 BattleMaskHasStatusBit(u16 mask, u8 idx) {
    s32 flags;

    if (idx < BATTLE_MASK_BIT_COUNT) {
        flags = g_BattleStatusBitMasks[idx] & mask;
    } else {
        flags = 0;
    }
    return flags;
}
u16 BattleMaskHasSlotBit(u16 mask, u8 idx) {
    s32 flags;

    if (idx < BATTLE_MASK_BIT_COUNT) {
        flags = g_BattleSlotBitMasks[idx] & mask;
    } else {
        flags = 0;
    }
    return flags;
}
void BattlePollMenuEvent(s32 unused) {
    s32 channelMask;
    BattleMenuEventHistory* pEvent;
    u8* pMenuExit;
    u8* pSlotState;
    u8 event;
    u8 waiting;
    u8 muted;
    u8 prevEvent;

    event = BATTLE_MENU_EVENT_IDLE;
    waiting = 1;
    muted = 0;
    do {
        if (ControllerGetType(0) == 0) {
            if (muted == 0) {
                GraphicsDrawPauseLetters(0x88, 0x64);
                GraphicsDrawPauseLetters(0x88, 0x144);
                SoundMuteAllSpuChannels();
                muted++;
                channelMask = g_SpuChannelMask;
            }
        } else {
            if (muted != 0) {
                SoundEnableAllSpuChannels();
                g_SpuChannelMask = channelMask;
            }
            waiting = 0;
        }
    } while (waiting != 0);

    pEvent = &g_BattleMenuEventHistory;
    pMenuExit = &g_BattleExitState;
    pSlotState = &g_BattleWorkBlock[0].state.commandCounter;
    do {
        if (ControllerIsStateStackFull() != 0) {
            ControllerResetState();
        } else {
            while (ControllerPopState() != 0) {
                if (*pMenuExit != 0 || g_BattleCommandQueue->commandFinished != 0) {
                    event = BATTLE_MENU_EVENT_EXIT;
                    break;
                }
                if (g_BattlePauseActive != 0) {
                    if (*g_DebuggerState != -1) {
                        if ((g_C1ButtonStatePressedOnce & CTRL_BTN_L1) != 0) {
                            if ((g_C1ButtonStatePressedOnce & CTRL_BTN_R1) != 0) {
                                *pMenuExit = 1;
                                SoundEnableAllSpuChannels();
                                g_SpuChannelMask = channelMask;
                                g_BattlePauseActive = 0;
                                break;
                            }
                        }
                    }
                } else if ((g_C1ButtonStatePressedOnce & CTRL_BTN_RIGHT) != 0) {
                    BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_MOVE);
                    prevEvent = pEvent->last;
                    event = BATTLE_MENU_EVENT_CURSOR_RIGHT;
                    pEvent->last = event;
                    pEvent->previous = prevEvent;
                    break;
                } else if ((g_C1ButtonStatePressedOnce & CTRL_BTN_DOWN) != 0) {
                    BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_MOVE);
                    prevEvent = pEvent->last;
                    event = BATTLE_MENU_EVENT_CURSOR_DOWN;
                    pEvent->last = event;
                    pEvent->previous = prevEvent;
                    break;
                } else if ((g_C1ButtonStatePressedOnce & CTRL_BTN_LEFT) != 0) {
                    BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_MOVE);
                    prevEvent = pEvent->last;
                    event = BATTLE_MENU_EVENT_CURSOR_LEFT;
                    pEvent->last = event;
                    pEvent->previous = prevEvent;
                    break;
                } else if ((g_C1ButtonStatePressedOnce & CTRL_BTN_UP) != 0) {
                    BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_MOVE);
                    prevEvent = pEvent->last;
                    event = BATTLE_MENU_EVENT_CURSOR_UP;
                    pEvent->last = event;
                    pEvent->previous = prevEvent;
                    break;
                } else if ((g_C1ButtonStateReleased & CTRL_BTN_CIRCLE) != 0) {
                    event = BATTLE_MENU_EVENT_CIRCLE;
                    BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DECIDE);
                    break;
                } else if ((g_C1ButtonStateReleased & CTRL_BTN_CROSS) != 0) {
                    event = BATTLE_MENU_EVENT_CROSS;
                    BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_CANCEL);
                    break;
                } else if ((g_C1ButtonStateReleased & CTRL_BTN_SQUARE) != 0) {
                    event = BATTLE_MENU_EVENT_SQUARE;
                    BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DECIDE);
                    break;
                } else if ((g_C1ButtonStateReleased & CTRL_BTN_TRIANGLE) != 0) {
                    event = BATTLE_MENU_EVENT_TRIANGLE;
                    BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DECIDE);
                    break;
                } else if ((g_C1ButtonStateReleased & CTRL_BTN_L2) != 0) {
                    event = BATTLE_MENU_EVENT_DEBUG_SLOT;
                    if (*g_DebuggerState != -1) {
                        g_BattleSlotMenuStatus[0].storedGauge = BATTLE_SLOT_STORED_GAUGE_MAX;
                        g_BattleSlotMenuStatus[1].storedGauge = BATTLE_SLOT_STORED_GAUGE_MAX;
                        g_BattleSlotMenuStatus[2].storedGauge = BATTLE_SLOT_STORED_GAUGE_MAX;
                        /* the three per-slot records run 0x170 apart, the stride of
                           g_BattleWorkBlock's slots (BattleSetSlotFields148And162 in
                           src/battle/main/misc19.c writes these same two bytes) */
                        pSlotState[0] = 4;
                        pSlotState[0x170] = 4;
                        pSlotState[0x2E0] = 4;
                        pSlotState[0x1A] = 0xFF;
                        pSlotState[0x18A] = 0xFF;
                        pSlotState[0x2FA] = 0xFF;
                    }
                    break;
                } else if ((g_C1ButtonStateReleased & CTRL_BTN_R2) != 0) {
                    if (*g_DebuggerState != -1) {
                        if (++g_DebugPageIndex >= BATTLE_DEBUG_PAGE_COUNT) {
                            g_DebugPageIndex = 0;
                        }
                        event = BATTLE_MENU_EVENT_DEBUG_PAGE;
                        if (g_BattleDebugFontLoaded == 0) {
                            FontSetExternalBuffer((void*)0x80200000);
                            FontLoadFont(0x10, 0x10, 0x140, 0x100, 0x3E8, 0, 0x340, 0, 0x340, 0x20, 0);
                            g_BattleDebugFontLoaded += 1;
                        }
                    }
                    break;
                } else if ((g_C1ButtonStateReleased & CTRL_BTN_SELECT) != 0) {
                    event = BATTLE_MENU_EVENT_SELECT;
                    break;
                }
                if ((g_C1ButtonStateReleased & CTRL_BTN_START) == 0) {
                    continue;
                }
                event = BATTLE_MENU_EVENT_START;
                if (g_BattleSceneRunning != 0) {
                    if (g_BattlePauseActive == 0) {
                        GraphicsDrawPauseLetters(0x88, 0x64);
                        GraphicsDrawPauseLetters(0x88, 0x144);
                        SoundMuteAllSpuChannels();
                        channelMask = g_SpuChannelMask;
                        g_BattlePauseActive = 1;
                    } else {
                        SoundEnableAllSpuChannels();
                        g_SpuChannelMask = channelMask;
                        g_BattlePauseActive = 0;
                    }
                }
                break;
            }
        }
    } while (g_BattlePauseActive != 0);
    g_BattleMenuEvent = event;
}

void BattleUploadImageFrame(void) {
    /* declared out of call order: gcc's register tie for the LoadImage arguments depends on it */
    s32 vramOffset3;
    s32 vramOffset0;
    s32 vramOffset1;
    s32 vramOffset2;
    g_BattleDisplayState->frameCount += 1;
    if ((g_BattleDisplayState->frameCount & 1) == 0) {
        return;
    }
    vramOffset0 = 0x8970;
    LoadImage(&g_BattleGraphicsWork->uploadRect[0], (u_long*)(g_BattleDisplayState->sourceWordOffset * 4 + vramOffset0 + (s32)g_BattleGraphicsWork));
    vramOffset1 = 0x8FA0;
    LoadImage(&g_BattleGraphicsWork->uploadRect[1], (u_long*)(g_BattleDisplayState->sourceWordOffset * 4 + vramOffset1 + (s32)g_BattleGraphicsWork));
    vramOffset2 = 0x95D0;
    LoadImage(&g_BattleGraphicsWork->uploadRect[2], (u_long*)(g_BattleDisplayState->sourceWordOffset * 4 + vramOffset2 + (s32)g_BattleGraphicsWork));
    vramOffset3 = 0x9C00;
    LoadImage(&g_BattleGraphicsWork->uploadRect[3], (u_long*)(g_BattleDisplayState->sourceWordOffset * 4 + vramOffset3 + (s32)g_BattleGraphicsWork));
    g_BattleDisplayState->sourceWordOffset += 4;
    if (g_BattleDisplayState->sourceWordOffset >= BATTLE_UPLOAD_SOURCE_WORD_LIMIT) {
        g_BattleDisplayState->sourceWordOffset = 0;
    }
}
void BattleUpdateImageUpload(u8 skipMenuPoll) {
    if (g_BattleSceneRunning != 0) {
        BattleTickSlotCountdowns();
    }
    if (skipMenuPoll == 0) {
        BattlePollMenuEvent(0);
    }
    g_BattleDisplayState->moveSteps += 6;
    g_BattleDisplayState->sizeSteps += 1;
    if (g_BattleGraphicsWork->scrollActive != 0) {
        if (g_BattleGraphicsWork->scrollDir == 0) {
            g_BattleGraphicsWork->scrollOffset += 4;
            if (g_BattleGraphicsWork->scrollOffset >= BATTLE_UPLOAD_SCROLL_MAX) {
                g_BattleGraphicsWork->scrollOffset = BATTLE_UPLOAD_SCROLL_REWIND;
                g_BattleGraphicsWork->scrollDir = 1;
            }
        } else {
            g_BattleGraphicsWork->scrollOffset -= 4;
            if (g_BattleGraphicsWork->scrollOffset < 0) {
                g_BattleGraphicsWork->scrollOffset = 4;
                g_BattleGraphicsWork->scrollDir = 0;
            }
        }
    }
    switch (g_BattleCursorScrollState) {
    case 1:
    case 3:
        g_BattleCursorScrollY += 1;
        break;
    case 2:
    case 4:
        g_BattleCursorScrollY -= 1;
        break;
    }
    BattleUploadImageFrame();
}

void BattleUpdatePauseMenu(u8 unused) {
    s32 i;
    s32 channelMask;
    u8 muted;
    u8 waiting;

    waiting = 1;
    muted = 0;
    do {
        if (ControllerGetType(0) == 0) {
            if (muted == 0) {
                GraphicsDrawPauseLetters(0x88, 0x64);
                GraphicsDrawPauseLetters(0x88, 0x144);
                SoundMuteAllSpuChannels();
                muted++;
                channelMask = g_SpuChannelMask;
            }
        } else {
            if (muted != 0) {
                SoundEnableAllSpuChannels();
                g_SpuChannelMask = channelMask;
            }
            waiting = 0;
        }
    } while (waiting != 0);

    BattleUploadImageFrame();
    if (g_BattleDisplayState->slotTimersActive != 0) {
        for (i = 0; i < BATTLE_PRIM_POOL_SLOT_COUNT; i++) {
            if (g_BattlePrimPool[i].timerActive != 0) {
                if (--g_BattlePrimPool[i].timer < 0) {
                    g_BattlePrimPool[i].timer = 0;
                }
            }
        }
    }

    muted = 1;
    do {
        if (g_BattleDisplayState->battleMenuOpen == 0) {
            g_BattleMenuEvent = BATTLE_MENU_EVENT_EXIT;
        }
        if (ControllerIsStateStackFull() != 0) {
            ControllerResetState();
        } else {
            while (ControllerPopState() != 0) {
                if (g_BattlePauseActive != 0) {
                    if (*g_DebuggerState != -1) {
                        if ((g_C1ButtonStatePressedOnce & CTRL_BTN_L1) != 0) {
                            if ((g_C1ButtonStatePressedOnce & CTRL_BTN_R1) != 0) {
                                g_BattleExitState = muted;
                                SoundEnableAllSpuChannels();
                                g_SpuChannelMask = channelMask;
                                g_BattlePauseActive = 0;
                                break;
                            }
                        }
                    }
                } else if ((g_C1ButtonStateReleased & CTRL_BTN_CIRCLE) != 0) {
                    g_BattleMenuEvent = BATTLE_MENU_EVENT_CIRCLE;
                    break;
                }
                if ((g_C1ButtonStateReleased & CTRL_BTN_START) == 0) {
                    continue;
                }
                if (g_BattleSceneRunning == 0) {
                    break;
                }
                if (g_BattlePauseActive == 0) {
                    SoundMuteAllSpuChannels();
                    GraphicsDrawPauseLetters(0x88, 0x64);
                    GraphicsDrawPauseLetters(0x88, 0x144);
                    channelMask = g_SpuChannelMask;
                    g_BattlePauseActive = muted;
                } else {
                    SoundEnableAllSpuChannels();
                    g_SpuChannelMask = channelMask;
                    g_BattlePauseActive = 0;
                }
                break;
            }
        }
    } while (g_BattlePauseActive != 0);
}

void BattleUpdatePauseAndEffectTimers(u8 unused) {
    u8* pWork;
    u8* pCounters;
    BattleActorAnimFlags** pSlot;
    s32 offset;
    u8 active;
    u8 done;
    u8 waiting;
    u8 muted;
    s32 channelMask;

    active = 1;
    waiting = 1;
    muted = 0;
    do {
        if (ControllerGetType(0) == 0) {
            if (muted == 0) {
                GraphicsDrawPauseLetters(0x88, 0x64);
                GraphicsDrawPauseLetters(0x88, 0x144);
                SoundMuteAllSpuChannels();
                muted++;
                channelMask = g_SpuChannelMask;
            }
        } else {
            if (muted != 0) {
                SoundEnableAllSpuChannels();
                g_SpuChannelMask = channelMask;
            }
            waiting = 0;
        }
    } while (waiting != 0);

    if (g_BattleDisplayState->battleMenuOpen == 0) {
        g_BattleMenuEvent = BATTLE_MENU_EVENT_EXIT;
    }
    do {
        if (ControllerIsStateStackFull() != 0) {
            ControllerResetState();
        } else {
            while (ControllerPopState() != 0) {
                if ((g_C1ButtonStateReleased & CTRL_BTN_CIRCLE) != 0) {
                    g_BattleMenuEvent = BATTLE_MENU_EVENT_CIRCLE;
                    break;
                }
                if ((g_C1ButtonStateReleased & CTRL_BTN_START) == 0) {
                    continue;
                }
                if (g_BattlePauseActive == 0) {
                    SoundMuteAllSpuChannels();
                    GraphicsDrawPauseLetters(0x88, 0x64);
                    GraphicsDrawPauseLetters(0x88, 0x144);
                    channelMask = g_SpuChannelMask;
                    g_BattlePauseActive = 1;
                } else {
                    SoundEnableAllSpuChannels();
                    g_SpuChannelMask = channelMask;
                    g_BattlePauseActive = 0;
                }
                break;
            }
        }
    } while (g_BattlePauseActive != 0);

    if (g_BattleDisplayState->effectTimersActive == 0) {
        return;
    }
    if (D_800D32F8[0]->countersRunning == 0) {
        return;
    }
    done = 1;
    pWork = (u8 *)&g_BattleStateWork;
    pSlot = D_800D32F8;
    offset = 0;
    do {
        if ((*pSlot)->firstCounterDone == 0) {
            if (*(s32*)(D_800CDCD0 + offset) == 0) {
                (*pSlot)->firstCounterDone = done;
            } else {
                pCounters = (u8 *)(offset + (s32)pWork);
                *(s32*)(pCounters + 0x9E20) = *(s32*)(D_800CDCD0 + offset) - 1;
                *(s32*)(pCounters + 0x9E08) = *(s32*)(D_800CDCB8 + offset) + 1;
            }
        }
        if ((*pSlot)->secondCounterDone == 0) {
            if (*(s32*)(D_800CDCD4 + offset) == 0) {
                (*pSlot)->secondCounterDone = done;
            } else {
                pCounters = (u8 *)(offset + (s32)pWork);
                *(s32*)(pCounters + 0x9E24) = *(s32*)(D_800CDCD4 + offset) - 1;
                *(s32*)(pCounters + 0x9E0C) = *(s32*)(D_800CDCBC + offset) + 1;
            }
        }
        active &= (*pSlot)->firstCounterDone;
        if (D_800D32F8[0]->hasSecondCounter != 0) {
            active &= (*pSlot)->secondCounterDone;
        }
        offset += BATTLE_EFFECT_SLOT_STRIDE;
        pSlot++;
    } while ((int)pSlot < (int)(D_800D32F8 + BATTLE_EFFECT_SLOT_COUNT));
    if (active == 0) {
        func_801DF270();
        func_801DF4C0();
    } else {
        D_800D32F8[0]->countersRunning = 0;
    }
}
void BattleUpdateFrameByScreenMode(u8 skipMenuPoll) {
    switch (g_BattleDisplayMode) {
    case 0:
        BattleUpdatePauseAndEffectTimers(skipMenuPoll);
        break;
    case 1:
        BattleUpdateImageUpload(skipMenuPoll);
        break;
    case 2:
        BattleUpdatePauseMenu(skipMenuPoll);
        break;
    }
}
void BattlePlaySoundWithBaseId(u8 soundId) {
    SoundPlaySoundEffectOnLastPair((g_BattleSoundBankMain->angle << 16) | soundId);
}
