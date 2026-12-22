#include "common.h"
#include "main/game.h"
#include "battle/actor.h"
#include "battle/battle_work.h"
#include "psyq/libgpu.h"

// Owned by include/system/menu.h, which this unit does not include.
#define MENU_ITEM_DESC_IMAGE_BUFFER_SIZE 0x618

// Bytes of one slot's text buffer: the size BattleAllocTextBuffer is asked for and the
// capacity SystemRenderStringEntry renders the string into. battle/main/misc3 names the
// same size for the same buffers.
#define BATTLE_TEXT_SLOT_BUFFER_SIZE 0x39

// The width of one digit glyph: the loop below steps the glyph's x by it, the glyph is drawn
// this wide, and its atlas x is the digit times it.
#define BATTLE_STATUS_DIGIT_WIDTH 8

// The cap BattleResolveSlotActionState holds a slot's actionCount at: when the next action
// would take the counter past it, the increment is undone.
#define BATTLE_ACTION_COUNT_MAX 65000

// The stat weights BattleRunCurrentActionRow adds a row's bonuses to: GameCharacter's
// statWeights has eight, of which the dressing room reads the first seven (main/game.h);
// battle/main/misc19_r1 copies the same seven.

// The largest stat weight that loop adds to: a weight already at it is left alone.
#define BATTLE_STAT_WEIGHT_MAX 64999

// The row conditionKind BattleClearStatusWordsOnAction6E acts on: it zeroes the six effect
// words whose flag bits the row's conditionFlags carry.
#define BATTLE_CONDITION_KIND_CLEAR_STATUS 0x6E

// The six conditionFlags bits that function tests, each zeroing the effect word its name gives.
#define BATTLE_CONDITION_FLAG_ACTIVE_EFFECT3 0x8000
#define BATTLE_CONDITION_FLAG_ACCESSORY_EFFECT3 0x4000
#define BATTLE_CONDITION_FLAG_ACTIVE_EFFECT4 0x2000
#define BATTLE_CONDITION_FLAG_ACCESSORY_EFFECT4 0x1000
#define BATTLE_CONDITION_FLAG_ACTIVE_EFFECT7 0x800
#define BATTLE_CONDITION_FLAG_ACCESSORY_EFFECT7 0x400

// The BattleRow.actionFlags bits BattleRunCurrentActionRow switches on once an action resolves:
// the first three pick the slot effect the row leaves behind, and a row with the last set skips
// the power scaling, BattleComputeActionAmount taking BATTLE_ACTION_POWER_FULL as its rate.
#define BATTLE_ROW_FLAG_ACTOR_CONDITION_TIMER 0x800
#define BATTLE_ROW_FLAG_SCRIPT_CONDITION_TIMER 0x4000
#define BATTLE_ROW_FLAG_CLEAR_STATUS_WORDS 0x4
#define BATTLE_ROW_FLAG_FULL_POWER 0x400

// The target's blockFlags bits: a set bit nullifies the action before any amount is computed,
// and the row's BATTLE_ROW_FLAG_ETHER_ACTION picks the bit an ether row tests.
#define BATTLE_BLOCK_FLAG_ETHER_NULL 0x4000
#define BATTLE_BLOCK_FLAG_ATTACK_NULL 0x8000

// The target's accessory effect bits BattleResolveSlotActionState acts on after the amount is
// computed: its accessoryEffectFlags3 bit doubles the acting slot's amount, its
// accessoryEffectFlags4 bit zeroes it instead.
#define BATTLE_ACCESSORY_AMOUNT_DOUBLE_FLAG 0x80
#define BATTLE_ACCESSORY_AMOUNT_NULL_FLAG 0x200

// The percent chance BattleResolveSlotActionState halves an action's amount instead of
// adding half of it, when the target's accessoryEffectFlags5 has BATTLE_ACCESSORY_AMOUNT_HALVE_FLAG;
// a target whose characterId is 0 is rolled against the higher one. battle/main/misc20 names
// the same pair for the same roll.
#define BATTLE_AMOUNT_HALVE_CHANCE_PERCENT 60
#define BATTLE_AMOUNT_HALVE_CHANCE_PERCENT_CHARACTER_0 80

// The percent chance BattleResolveSlotActionState clears BATTLE_GEAR_EFFECT_FLAG off the
// target instead of keeping it.
#define BATTLE_GEAR_EFFECT_CLEAR_CHANCE_PERCENT 70

// The damage-modifier bits of a slot's activeEffectFlags4|accessoryEffectFlags4: BattleComputeActionAmount
// raises or lowers the value the acting slot deals by a fifth or a tenth, and does the same to the
// value the target subtracts, so one bit means the same bonus or malus whichever side holds it.
// battle/main/misc18 names the same nibble as the 0x5 and 0xA pairs.
#define BATTLE_EFFECT_DAMAGE_BONUS_20 0x8
#define BATTLE_EFFECT_DAMAGE_BONUS_10 0x2
#define BATTLE_EFFECT_DAMAGE_MALUS_20 0x4
#define BATTLE_EFFECT_DAMAGE_MALUS_10 0x1

// The activeEffectFlags1 bit of a slot whose conditionFlags an action overrode: both functions below
// that put them back clear this bit and copy g_BattleSavedSlotUnk7A over the word.
#define BATTLE_EFFECT1_RESTORE_CONDITION_FLAG 0x2

// The queued action ids one column's cells walk (queuedActionIds, which battle/main/misc11 declares as
// seven bytes at g_BattleCommandQueue + 0x2C4) and the entry that holds no action, which ends
// BattleDrawSpriteColumnBorder's walk.
#define BATTLE_QUEUED_ACTION_COUNT 7
#define BATTLE_QUEUED_ACTION_NONE 0xFF

// Sprite work buffer (g_BattleDisplayState). battle_work.h's BattleWork names the same
// block but stops at 0xA8, so the 0xB0/0xB7 flag bytes are declared here.
typedef struct {
    /* 0x000 */ u8 unk0[0x9C];
    /* 0x09C */ u8 spriteColumnPending;
    /* 0x09D */ u8 menuColumnPending;
    /* 0x09E */ u8 unk9E[0x7];
    /* 0x0A5 */ u8 spriteColumnPrimStart;
    /* 0x0A6 */ u8 menuColumnPrimStart;
    /* 0x0A7 */ u8 unkA7[0x9];
    /* 0x0B0 */ u8 unkB0;
    /* 0x0B1 */ u8 unkB1[0x6];
    /* 0x0B7 */ u8 unkB7;
    /* 0x0B8 */ u8 unkB8[0x40];
    /* 0x0F8 */ s32 spriteColumnPackageCount;
    /* 0x0FC */ s32 menuColumnPackageCount;
} BattleSpriteWork;

// The battle packet pool that g_BattleGraphicsWork->pPacketPrims points at, as far as
// this unit reaches into it: the two Gouraud quads the frame border is drawn into and
// the two flat quads its blanking rects use. The pool is 0x670 bytes.
typedef struct {
    /* 0x000 */ u8 unk0[0x5F0];
    /* 0x5F0 */ POLY_G4 gouraudQuads[2];
    /* 0x638 */ POLY_F4 flatQuads[2];
    /* 0x668 */ u8 unk668[0x8];
} BattlePacketPool; // Size: 0x670

extern u8 g_BattleActorCharIds[];
extern u16 g_BattleSavedSlotUnk7A[];
extern BattleSpriteWork *g_BattleDisplayState;
extern u8 g_BattleCurSlotIndex;
extern BattleWorkBlock *g_BattleCurWorkBlock;
extern BattleGraphicsWork *g_BattleGraphicsWork;
extern u8 g_BattlePrimStartIndex[];
// The word at g_BattlePrimStartIndex read as a struct member: the next free quad of the packet pool.
typedef struct {
    s32 index;
} BattlePrimCursor;
#define BATTLE_PRIM_CURSOR (((BattlePrimCursor *)g_BattlePrimStartIndex)->index)

// The head of the packet pool as the text drawers below index it.
typedef struct {
    POLY_FT4 quads[16];
} BattleQuads;

// One status row's rendered name image.
typedef struct {
    u_long *pImage;
} BattleTextImage;
// The packet-pool cursor: the word at g_BattlePrimStartIndex is the index of the quad the
// tail stores into the pool (the pool's quad stride times it), while the display state copies
// only its low byte. It is a second declaration of the same word with an __asm__ label: the
// reloc has to name g_BattlePrimStartIndex (splat emits no undefined_syms entry for a second
// name at 0x800CCB34), but a separate gcc object is what keeps cc1 from reusing the array
// address it forms for the byte read, i.e. what makes it re-form lui/lw per store as retail does.
extern volatile s32 g_BattlePacketCursor __asm__("g_BattlePrimStartIndex");
extern BattleRow *g_BattleCurrentRow;
extern BattleTableEntry *g_BattleTargetSlotEntry;
extern BattleTableEntry g_BattleWorkBlock[];
extern s32 g_BattleCurveTargets[];
extern u8 g_BattleCurveTargetModes[];
extern u16 g_BattleCommandCellFlags;
extern u16 D_800C324E;
extern u16 D_800C3250;
extern u16 D_800C3252;
extern u16 D_800C323A;
extern BattleTableEntry *g_BattleActingSlot;
extern u8 g_BattleSlotFlags[];
extern u8 D_800C3CFA[];
extern u16 g_SystemPalette1;
extern u16 g_SystemPalette2;
extern u8 g_BattleActionRows[];
extern u8 g_BattleCellActionRows[];
extern u8 g_BattleActionRowIconSprites[];
extern u8 D_800D2F69[];
extern u8 D_800D2F6A[];
extern u8 D_800D2F6B[];
extern u8 g_BattleSlotFlags[];
extern void *g_BattleSlotStringTable;
extern u8 g_BattleSpriteColumnIds[];  // 16 sprite ids, one per battle party column
extern s16 D_800C33C4[][2];
extern s16 D_800C3404[][2];

void BattleReleaseEffectSlotIfChar4(void);
void BattleSetSlotEntryFieldsTo2000(u8, u8);
void BattleDrawSlotStatusDigits(u8, u8, s32);
void BattleParseNumberToDigits(u32);
void BattleSetPolyFT4RectH13(POLY_FT4 *, u16, s16, u8, u8, s16);
void BattleSetPolyFT4Rect(POLY_FT4 *, s16, s16, u8, u8, s16, s16);
s32 func_8009A258(u8, s32);
void BattleDrawSlotStatusCellIcons(u8, u8, u8);
void BattleDrawSlotStatusText(u8, u8, u8);
void BattleDrawActionRowIcons(u8, u8);
void BattleDrawSlotStatusTextEntry3(u8, u8);
s32 BattleDrawSpritePackage(s32, u8 *, s32, s16);
s32 BattleMaskHasStatusBit(s32, u8);
extern void *BattleAllocTextBuffer(s32);
extern u8 *GetStringEntry(u8 *, s32);
extern s32 SystemRenderStringEntry(u8 *, void *, s32, s32);
extern void BattleLoadImageAndSync(RECT *, u_long *);
extern u8 *g_BattleEntry3StringTable;
extern u8 g_BattleSlotTextIndex[];
extern u8 g_BattleTargetSlotIndex;
extern u8 g_BattleAmountThirdFlag;
extern s32 BattleRollHitResult(void);
extern u16 BattleComputeActionAttackValue(void);
extern u16 BattleComputeSlotActionAmount(void);
extern void func_80096494(u16 *, u16 *, u8 *);
extern void BattleAllocPacketPrimitives(void);
extern void BattleLoadActionRowGraphics(void);
extern s32 GetStringEntryFromBank(s32, s32);
extern void *GetStringEntryFromBank34(s32);
extern u_long *GetStringEntryFromBank12(s32);
extern u_long *g_BattleDigitImageBuffers[];
void BattleBuildMenuColumnPackages(u8, u8 *);
extern u_long *g_BattleTextWorkspace;
extern void bzero(void *, s32);
extern void HeapFree(void *);
extern u8 *g_BattleCommandQueue;
extern u8 D_800C3DE1[];
extern u8 *g_BattleCurSlotState;
extern BattleSlotState *g_BattleTargetSlotState;
extern u8 *D_800C3D60;
extern u16 g_BattleActionSlotMask[]; // the array view keeps its address in a register across both guard reads, as retail does
extern void *D_800C348C[];
extern volatile u8 D_800D2DB8; // volatile so the discarded read that ends BattleRunCurrentActionRow is not eliminated
extern u8 D_800C34AE;
void BattleClearAllSlotStates(void);
void BattleExecuteActionRow(void);
void BattleSetSlotEntryFieldsTo1(u8);
void BattleAccumulateSlotValueByRowFlag(void);
void BattleRollPercentAndSetState38(void);
void BattleRollPercentAndSwapActiveActor(void);
void BattleApplyActorConditionTimer(void);
void BattleApplyScriptConditionTimer(void);
void BattleSaveScriptCommandOperandsFromActor(void);
void BattleClearStatusWordsOnAction6E(void);
void BattleResolveSlotActionState(void);
extern void func_8008FC1C(s32, s32, s32, s32, u8);
extern void BattleDrawCommandCellFrames(u8);
extern void BattleUpdateFrame(void);
extern void *GetStringEntryFromBank14(s32);
extern void *GetWeaponName(s32);
extern void BattleInitSlotGraphics(s32, u16, u16, u16, u16, u8, u8);
extern void *GetStringEntryFromBank30(s32);
extern u8 g_BattleCharacterRowValues[];
extern u8 g_BattleGearRowValues[];

// The largest amount the current action may deal; the tail of BattleComputeActionAmount clamps to it.

// Number of action rows of one battle slot's status panel.
#define BATTLE_STATUS_ROW_COUNT 16

// The status entries one panel column holds: a status is column * this + row, it shares a column with
// the two entries that index / this puts together, and those two are what BattleDrawSlotStatusDigits
// steps its glyph offsets by.
#define BATTLE_STATUS_COLUMN_ENTRY_COUNT 2

// The strings one status entry holds: its first string is its position times this and its second
// the index after it, which is what the `index | altEntry` pairs in the two text drawers render.
#define BATTLE_STATUS_STRING_COUNT 2

// The first status row of each per-slot action-row table: an entry is row count times column entry
// plus its position, added to the table's first row. The character table's block runs
// BATTLE_STATUS_ROW_COUNT rows from its first, the gear table's one row lower.
#define BATTLE_STATUS_CHARACTER_ROW_FIRST 0x16
#define BATTLE_STATUS_GEAR_ROW_FIRST 0x15

// The byte strides of those tables' per-actor blocks (BattleRow records, include/battle/actor.h):
// BattleDrawSlotStatusCellIcons reads one actor's block of the character table and of the gear
// one, BattleDrawActionRowIcons the gear one, and BattleRunCurrentActionRow reaches the character
// table inside the work block at +0x1058 with the same stride. battle/main/misc19 names the pair.

// The bytes of one icon's entry in the row-icon tables: D_800D2F69/6A/6B are three byte views of
// the four-byte records BattleLoadActionRowGraphics fills, and the two icon drawers below index
// those and g_BattleActionRowIconSprites with the icon's id times this.
#define BATTLE_ACTION_ROW_ICON_STRIDE 4

// The sprite packages BattleBuildSpriteColumn8 draws down one column, each 8 pixels below the last.
#define BATTLE_SPRITE_COLUMN_PACKAGE_COUNT 8

// The pixels between those packages: each is drawn this far below the one before it.
#define BATTLE_SPRITE_COLUMN_ROW_STEP 8

// The battle columns g_BattleSpriteColumnIds holds a sprite id for, which BattleBuildMenuColumnPackages
// walks whole, and the entry in a column list that draws nothing.
#define BATTLE_SPRITE_COLUMN_COUNT 16
#define BATTLE_SPRITE_COLUMN_NONE 0xFF

// The sprite id of digit 0 in the set the status panel's two-digit value is drawn from:
// BattleDrawSpriteColumnBorder asks for a digit's value plus this. battle/main/misc14 names
// its own set's base the same way.
#define BATTLE_STATUS_DIGIT_SPRITE_BASE 0x67

// The row's power is in twentieths: `power * amount / this` leaves the action's amount unchanged,
// and BattleComputeActionAmount forces exactly that rate on a row whose actionFlags has 0x400.

void func_80091064(u8 arg0) {
    RECT nameRect;
    RECT tensRect;
    RECT onesRect;
    RECT tileRect;
    RECT stripRect;
    RECT blankRect;
    BattleTextImage bufs[BATTLE_STATUS_ROW_COUNT];
    u8 active[BATTLE_STATUS_ROW_COUNT];
    u8 values[BATTLE_STATUS_ROW_COUNT];
    BattleTextImage *pEntry;
    u_long *buf;
    s32 bufOfs;
    u8 *pStr;
    u8 digit;
    s32 i;
    s32 rowOff;
    s32 gearOff;
    s32 slotOff;
    u32 slot;

    BattleAllocPacketPrimitives();
    BattleLoadActionRowGraphics();
    func_8008FC1C(0x20, 0x30, 0x98, 0x38, 0xC);
    g_BattleTextWorkspace = BattleAllocTextBuffer(0x39);
    bzero(g_BattleTextWorkspace, MENU_ITEM_DESC_IMAGE_BUFFER_SIZE);
    setRECT(&blankRect, 0x3C0, 0, 0x3C, 0xD);
    BattleLoadImageAndSync(&blankRect, g_BattleTextWorkspace);
    if (g_BattleSlotFlags[arg0 * 8] == 0) {
        i = 0;
        slot = arg0;
        slotOff = slot * 0x5F0;
        for (; i < BATTLE_STATUS_ROW_COUNT; i++) {
            if ((u16)BattleMaskHasStatusBit(
                    (u16)g_GameState.conditionRows[g_BattleActorCharIds[slot]].characterConditionMask,
                    i) != 0) {
                active[i] = 1;
                rowOff = (i + BATTLE_STATUS_CHARACTER_ROW_FIRST) * 0x28 + slotOff;
                values[i] = g_BattleCharacterRowValues[rowOff];
            } else {
                active[i] = 0;
                values[i] = 0;
            }
        }
    } else {
        i = 0;
        slot = arg0;
        slotOff = slot * 0x690;
        for (; i < BATTLE_STATUS_ROW_COUNT; i++) {
            if ((u16)BattleMaskHasStatusBit(
                    (u16)g_GameState.conditionRows[g_BattleActorCharIds[slot]].gearConditionMask,
                    i) != 0) {
                active[i] = 1;
                gearOff = (i + BATTLE_STATUS_GEAR_ROW_FIRST) * 0x28 + slotOff;
                values[i] = g_BattleGearRowValues[gearOff];
            } else {
                active[i] = 0;
                values[i] = 0;
            }
        }
    }
    for (i = 0; i < BATTLE_STATUS_ROW_COUNT; i++) {
        buf = BattleAllocTextBuffer(0x1B);
        bufOfs = i * sizeof(BattleTextImage);
        pEntry = (BattleTextImage *)((u8 *)bufs + bufOfs);
        pEntry->pImage = buf;
        bzero(buf, 0x30C);
        setRECT(&tileRect, 0x380 + (i % 2) * 0x1E, 0x100 + (i / 2) * 0x10, 0x1B, 0x10);
        BattleLoadImageAndSync(&tileRect, g_BattleTextWorkspace);
        if (active[i] != 0) {
            if (g_BattleSlotFlags[arg0 * 8] == 0) {
                pStr = GetStringEntryFromBank14(g_BattleWorkBlock[arg0].characterId * 0x10 + i);
            } else {
                pStr = GetStringEntryFromBank30(g_BattleWorkBlock[arg0].gearId * 0x10 + i);
            }
            SystemRenderStringEntry(pStr, pEntry->pImage, 0x1B, 0);
            setRECT(&nameRect, 0x380 + (i % 2) * 0x1E, 0x102 + (i / 2) * 0x10, 0x1E, 0xD);
            BattleLoadImageAndSync(&nameRect, bufs[i].pImage);
        }
        if (i % 2 == 0) {
            setRECT(&stripRect, 0x3C0, 0x100 + (i / 2) * 0x10, 0x1B, 0x10);
            BattleLoadImageAndSync(&stripRect, g_BattleTextWorkspace);
        }
        setRECT(&tensRect, 0x3C0 + (i % 2) * 0x10, 0x102 + (i / 2) * 0x10, 6, 0xD);
        digit = values[i] / 10;
        if (digit != 0) {
            BattleLoadImageAndSync(&tensRect, g_BattleDigitImageBuffers[digit]);
        } else {
            BattleLoadImageAndSync(&tensRect, g_BattleTextWorkspace);
        }
        setRECT(&onesRect, 0x3C2 + (i % 2) * 0x10, 0x102 + (i / 2) * 0x10, 6, 0xD);
        if (active[i] != 0) {
            BattleLoadImageAndSync(&onesRect, g_BattleDigitImageBuffers[values[i] % 10]);
        } else {
            BattleLoadImageAndSync(&onesRect, g_BattleTextWorkspace);
        }
    }
    BattleDrawCommandCellFrames(arg0);
    for (i = 0; i < BATTLE_STATUS_ROW_COUNT; i++) {
        HeapFree(bufs[i].pImage);
    }
    HeapFree(g_BattleTextWorkspace);
    BattleUpdateFrame();
    ((BattleQuads *)g_BattleGraphicsWork->pPacketPrims)->quads[8].clut = g_SystemPalette1;
    ((BattleQuads *)g_BattleGraphicsWork->pPacketPrims)->quads[9].clut = g_SystemPalette1;
    g_BattleGraphicsWork->pPacketPrims[0x669] = 1;
    g_BattleDisplayState->unkB7 = 1;
}

void BattleBuildSpriteColumn8(s32 arg0) {
    s32 i;
    s32 offset;

    g_BattleDisplayState->spriteColumnPackageCount = 0;
    for (i = 0; i < BATTLE_SPRITE_COLUMN_PACKAGE_COUNT; i++) {
        offset = i * BATTLE_SPRITE_COLUMN_ROW_STEP + 0x38;
        g_BattleDisplayState->spriteColumnPackageCount += BattleDrawSpritePackage(0x66,
            (u8 *)g_BattleGraphicsWork + 0xBA8 + g_BattleDisplayState->spriteColumnPackageCount * BATTLE_SPRITE_PACKAGE_SIZE, 0x20,
            (s16)(offset + arg0));
    }
    g_BattleDisplayState->spriteColumnPrimStart = g_BattlePrimStartIndex[0];
    g_BattleDisplayState->spriteColumnPending = 1;
}
void BattleDrawSlotStatusDigits(u8 arg0, u8 arg1, s32 arg2) {
    u32 s;
    s32 c;
    s32 i;
    u16 k;
    u8 u;
    u8 v;
    u32 half;

    s = arg1 * BATTLE_STATUS_COLUMN_ENTRY_COUNT + arg0;
    half = s / BATTLE_STATUS_COLUMN_ENTRY_COUNT;
    u = (s - half * BATTLE_STATUS_COLUMN_ENTRY_COUNT) * 0x78;
    v = half * 16;
    BattleSetPolyFT4Rect(
        (POLY_FT4 *)(g_BattleGraphicsWork->pPacketPrims + (((s32 *)g_BattlePrimStartIndex)[0] * 0x28 + 0x140)),
        0x20, 0xA4, u, v, 0x60, 0x10);
    g_BattleGraphicsWork->pPacketPrims[0x66E] = 0;
    if (g_BattleActorCharIds[(u8)arg2] == 1) {
        BattleParseNumberToDigits(func_8009A258((u8)arg2, s + BATTLE_STATUS_CHARACTER_ROW_FIRST));
        for (i = 0, k = 0x8C; i < BATTLE_STATUS_DIGIT_COUNT; k += BATTLE_STATUS_DIGIT_WIDTH) {
            c = D_800C3CFA[i++];
            if (c == BATTLE_VALUE_DIGIT_NONE) {
                continue;
            }
            BattleSetPolyFT4RectH13(
                (POLY_FT4 *)(g_BattleGraphicsWork->pPacketPrims +
                             ((g_BattleGraphicsWork->pPacketPrims[0x66E] * 2 +
                               ((s32 *)g_BattlePrimStartIndex)[0]) * 0x28 + 0x190)),
                k, 0xA6, (c * BATTLE_STATUS_DIGIT_WIDTH + 0x78) & 0xF8, 0, BATTLE_STATUS_DIGIT_WIDTH);
            g_BattleGraphicsWork->pPacketPrims[0x66E]++;
        }
    }
}
void BattleDrawSlotStatusCellIcons(u8 arg0, u8 arg1, u8 arg2) {
    u16 flags;
    u16 pal;
    u8 *pRec;
    s32 row;
    s32 col;
    s32 rowOff;

    // The row index stays a named local and the slot term is summed inside the address: as
    // one expression cc1 puts the address addu's destination on the slot register, retail's
    // is on the row one.
    if (g_BattleSlotFlags[arg0 * BATTLE_SLOT_FLAGS_STRIDE] == 0) {
        rowOff = arg2 * BATTLE_STATUS_COLUMN_ENTRY_COUNT + arg1 + BATTLE_STATUS_CHARACTER_ROW_FIRST;
        flags = *(u16 *)(g_BattleCellActionRows + rowOff * sizeof(BattleRow) + arg0 * BATTLE_ACTOR_ROW_STRIDE);
    } else {
        rowOff = arg2 * BATTLE_STATUS_COLUMN_ENTRY_COUNT + arg1 + BATTLE_STATUS_GEAR_ROW_FIRST;
        flags = *(u16 *)(g_BattleActionRows + rowOff * sizeof(BattleRow) + arg0 * BATTLE_GEAR_ROW_STRIDE);
    }
    if (flags & 0x4000) {
        row = 9;
    } else if (flags & 0x1000) {
        row = 7;
    } else {
        row = 8;
    }
    switch (flags & BATTLE_ACTION_ROW_ICON_MASK) {
    case 0:
        col = 0xC;
        break;
    case 1:
        col = 0xD;
        break;
    case 2:
        col = 0x15;
        break;
    default:
        col = 0xC;
        break;
    }
    BattleSetPolyFT4RectH13((POLY_FT4 *)(g_BattleGraphicsWork->pPacketPrims + (((s32 *)g_BattlePrimStartIndex)[0] * 0x28 + 0x320)),
                           0xDA, 0xAA, D_800D2F6A[row * BATTLE_ACTION_ROW_ICON_STRIDE], D_800D2F6B[row * BATTLE_ACTION_ROW_ICON_STRIDE], g_BattleActionRowIconSprites[row * BATTLE_ACTION_ROW_ICON_STRIDE]);
    pRec = g_BattleGraphicsWork->pPacketPrims - (-(((s32 *)g_BattlePrimStartIndex)[0] * 0x28));
    if (D_800D2F69[row * BATTLE_ACTION_ROW_ICON_STRIDE] != 0) {
        pal = g_SystemPalette2;
    } else {
        pal = g_SystemPalette1;
    }
    *(u16 *)(pRec + 0x32E) = pal;
    BattleSetPolyFT4RectH13((POLY_FT4 *)(g_BattleGraphicsWork->pPacketPrims + (((s32 *)g_BattlePrimStartIndex)[0] * 0x28 + 0x370)),
                           0xFE, 0xAA, D_800D2F6A[col * BATTLE_ACTION_ROW_ICON_STRIDE], D_800D2F6B[col * BATTLE_ACTION_ROW_ICON_STRIDE], g_BattleActionRowIconSprites[col * BATTLE_ACTION_ROW_ICON_STRIDE]);
    pRec = g_BattleGraphicsWork->pPacketPrims - (-(((s32 *)g_BattlePrimStartIndex)[0] * 0x28));
    if (D_800D2F69[col * BATTLE_ACTION_ROW_ICON_STRIDE] != 0) {
        pal = g_SystemPalette2;
    } else {
        pal = g_SystemPalette1;
    }
    *(u16 *)(pRec + 0x37E) = pal;
}
void BattleDrawSlotStatusText(u8 arg0, u8 arg1, u8 arg2) {
    RECT rect;
    u8 *pBuf;
    u16 index;
    s32 altEntry;
    s32 len1;
    s32 len2;

    if (g_BattleSlotFlags[arg0 * BATTLE_SLOT_FLAGS_STRIDE] == 0) {
        index = g_BattleActorCharIds[arg0] * 0x20 + (arg2 * BATTLE_STATUS_COLUMN_ENTRY_COUNT + arg1) * BATTLE_STATUS_STRING_COUNT;
    } else {
        index = g_GameState.characters[g_BattleActorCharIds[arg0]].gearId * 0x20 + (arg2 * BATTLE_STATUS_COLUMN_ENTRY_COUNT + arg1) * BATTLE_STATUS_STRING_COUNT;
    }
    altEntry = 1;
    pBuf = (u8 *)BattleAllocTextBuffer(BATTLE_TEXT_SLOT_BUFFER_SIZE);
    bzero(pBuf, MENU_ITEM_DESC_IMAGE_BUFFER_SIZE);
    len1 = SystemRenderStringEntry(GetStringEntry(g_BattleSlotStringTable, index), pBuf, BATTLE_TEXT_SLOT_BUFFER_SIZE, 0);
    // load-bearing s32: cc1 keeps the HImode index's zero-extension only when the
    // OR's right operand is a register, not the constant 1.
    len2 = SystemRenderStringEntry(GetStringEntry(g_BattleSlotStringTable, index | altEntry), pBuf, BATTLE_TEXT_SLOT_BUFFER_SIZE, 1);
    rect.x = 0x3C0;
    rect.y = 0;
    rect.w = 0x3C;
    rect.h = 0xD;
    BattleLoadImageAndSync(&rect, pBuf);
    BattleSetPolyFT4RectH13((POLY_FT4 *)(g_BattleGraphicsWork->pPacketPrims + (((s32 *)g_BattlePrimStartIndex)[0] * 0x28 + 0x280)), 0x30, 0xB6, 0, 0, len1 & 0xFF);
    BattleSetPolyFT4RectH13((POLY_FT4 *)(g_BattleGraphicsWork->pPacketPrims + (((s32 *)g_BattlePrimStartIndex)[0] * 0x28 + 0x2D0)), 0x30, 0xC6, 0, 0, len2 & 0xFF);
    HeapFree(pBuf);
}
void BattleDrawCharStatusIfFlagged(u8 arg0, u8 arg1, u8 arg2) {
    u8 ret = 0;

    if (g_BattleSlotFlags[arg0 * BATTLE_SLOT_FLAGS_STRIDE] == 0) {
        ret = (u16)BattleMaskHasStatusBit(
                  (u16)g_GameState.conditionRows[g_BattleActorCharIds[arg0]].characterConditionMask,
                  arg1 + arg2 * BATTLE_STATUS_COLUMN_ENTRY_COUNT) != 0;
    } else if ((u16)BattleMaskHasStatusBit(
                   (u16)g_GameState.conditionRows[g_BattleActorCharIds[arg0]].gearConditionMask,
                   arg1 + arg2 * BATTLE_STATUS_COLUMN_ENTRY_COUNT) != 0) {
        ret = 1;
    }
    if (ret != 0) {
        BattleDrawSlotStatusDigits(arg1, arg2, arg0);
        BattleDrawSlotStatusCellIcons(arg0, arg1, arg2);
        BattleDrawSlotStatusText(arg0, arg1, arg2);
        g_BattleGraphicsWork->pPacketPrims[0x66A] = g_BattlePrimStartIndex[0];
        g_BattleGraphicsWork->pPacketPrims[0x66B] = 1;
    } else {
        g_BattleGraphicsWork->pPacketPrims[0x66B] = 0;
    }
}
void BattleDrawSlotSpriteQuads(u8 arg0) {
    // `zero` is a variable index and the two sums are written base - (-offset) on purpose: with a
    // literal [0] gcc folds the negation pair into negu/subu (83.45%) and with `prims + offset` it
    // swaps the addu operands (99.45%), both 100.00% only as written.
    u32 zero;

    zero = 0;
    ((POLY_FT4 *)(g_BattleGraphicsWork->pPacketPrims - (-(((s32 *)g_BattlePrimStartIndex)[zero] * 0x28))))->clut = g_SystemPalette1;
    ((POLY_FT4 *)(g_BattleGraphicsWork->pPacketPrims - (-(((s32 *)g_BattlePrimStartIndex)[zero] * 0x28)) + 0x50))->clut = g_SystemPalette1;
    BattleSetPolyFT4Rect((POLY_FT4 *)(g_BattleGraphicsWork->pPacketPrims + ((s32 *)g_BattlePrimStartIndex)[zero] * 0x28), 0x34, 0x34, 0, arg0, 0x60, 0x60);
    BattleSetPolyFT4Rect((POLY_FT4 *)(g_BattleGraphicsWork->pPacketPrims + (((s32 *)g_BattlePrimStartIndex)[zero] * 0x28 + 0x50)), 0xB8, 0x34, 0x78, arg0, 0x60, 0x60);
    BattleSetPolyFT4Rect((POLY_FT4 *)(g_BattleGraphicsWork->pPacketPrims + (((s32 *)g_BattlePrimStartIndex)[zero] * 0x28 + 0xA0)), 0x9C, 0x34, 0, arg0, 0x10, 0x60);
    BattleSetPolyFT4Rect((POLY_FT4 *)(g_BattleGraphicsWork->pPacketPrims + (((s32 *)g_BattlePrimStartIndex)[zero] * 0x28 + 0xF0)), 0x120, 0x34, 0x40, arg0, 0x10, 0x60);
    g_BattleGraphicsWork->pPacketPrims[0x668] = g_BattlePrimStartIndex[0];
}
void BattleDrawSlotStatusPanel(void) {
    // `zero`, the two-view spelling of pPacketPrims (`ppPrims` for the second store only) and the
    // base - (-offset) sums are all measured: a literal index gives 87.61%, one view of the pool
    // pointer 91.00% and `prims + offset` 99.49%, 100.00% only as written.
    u32 zero;
    u8 **ppPrims;

    zero = 0;
    ppPrims = &g_BattleGraphicsWork->pPacketPrims;
    ((POLY_FT4 *)(g_BattleGraphicsWork->pPacketPrims - (-(((s32 *)g_BattlePrimStartIndex)[zero] * 0x28))))->clut = g_SystemPalette1;
    ((POLY_FT4 *)(*ppPrims - (-(((s32 *)g_BattlePrimStartIndex)[zero] * 0x28)) + 0x50))->clut = g_SystemPalette1;
    BattleSetPolyFT4Rect((POLY_FT4 *)(g_BattleGraphicsWork->pPacketPrims + ((s32 *)g_BattlePrimStartIndex)[zero] * 0x28), 0x36, 0x62, 0, 0, 0x60, 0x40);
    BattleSetPolyFT4Rect((POLY_FT4 *)(g_BattleGraphicsWork->pPacketPrims + (((s32 *)g_BattlePrimStartIndex)[zero] * 0x28 + 0x50)), 0xC2, 0x62, 0x78, 0, 0x60, 0x40);
    BattleSetPolyFT4Rect((POLY_FT4 *)(g_BattleGraphicsWork->pPacketPrims + (((s32 *)g_BattlePrimStartIndex)[zero] * 0x28 + 0xA0)), 0x96, 0x62, 0, 0, 0x10, 0x40);
    BattleSetPolyFT4Rect((POLY_FT4 *)(g_BattleGraphicsWork->pPacketPrims + (((s32 *)g_BattlePrimStartIndex)[zero] * 0x28 + 0xF0)), 0x122, 0x62, 0x40, 0, 0x10, 0x40);
    g_BattleGraphicsWork->pPacketPrims[0x668] = g_BattlePrimStartIndex[0];
    g_BattleGraphicsWork->pPacketPrims[0x669] = 1;
    g_BattleDisplayState->unkB7 = 3;
}

void BattleBuildMenuColumnPackages(u8 arg0, u8 *arg1) {
    s32 i;
    s32 column;
    u8 *pCursor;
    s16 (*pColumns)[2];

    for (i = 0; i < 2; i++) {
        SetPolyG4((i + ((BattlePacketPool *)g_BattleGraphicsWork->pPacketPrims)->gouraudQuads));
        (i + ((BattlePacketPool *)g_BattleGraphicsWork->pPacketPrims)->gouraudQuads)->r0 = 0xFF;
        (i + ((BattlePacketPool *)g_BattleGraphicsWork->pPacketPrims)->gouraudQuads)->g0 = 0;
        (i + ((BattlePacketPool *)g_BattleGraphicsWork->pPacketPrims)->gouraudQuads)->b0 = 0;
        (i + ((BattlePacketPool *)g_BattleGraphicsWork->pPacketPrims)->gouraudQuads)->r1 = 0xFF;
        (i + ((BattlePacketPool *)g_BattleGraphicsWork->pPacketPrims)->gouraudQuads)->g1 = 0;
        (i + ((BattlePacketPool *)g_BattleGraphicsWork->pPacketPrims)->gouraudQuads)->b1 = 0;
        (i + ((BattlePacketPool *)g_BattleGraphicsWork->pPacketPrims)->gouraudQuads)->r2 = 0;
        (i + ((BattlePacketPool *)g_BattleGraphicsWork->pPacketPrims)->gouraudQuads)->g2 = 0;
        (i + ((BattlePacketPool *)g_BattleGraphicsWork->pPacketPrims)->gouraudQuads)->b2 = 0;
        (i + ((BattlePacketPool *)g_BattleGraphicsWork->pPacketPrims)->gouraudQuads)->r3 = 0;
        (i + ((BattlePacketPool *)g_BattleGraphicsWork->pPacketPrims)->gouraudQuads)->g3 = 0;
        (i + ((BattlePacketPool *)g_BattleGraphicsWork->pPacketPrims)->gouraudQuads)->b3 = 0;
        (i + ((BattlePacketPool *)g_BattleGraphicsWork->pPacketPrims)->gouraudQuads)->x0 = 0;
        (i + ((BattlePacketPool *)g_BattleGraphicsWork->pPacketPrims)->gouraudQuads)->y0 = 0;
        (i + ((BattlePacketPool *)g_BattleGraphicsWork->pPacketPrims)->gouraudQuads)->x1 = 0;
        (i + ((BattlePacketPool *)g_BattleGraphicsWork->pPacketPrims)->gouraudQuads)->y1 = 0;
        (i + ((BattlePacketPool *)g_BattleGraphicsWork->pPacketPrims)->gouraudQuads)->x2 = 0;
        (i + ((BattlePacketPool *)g_BattleGraphicsWork->pPacketPrims)->gouraudQuads)->y2 = 0;
        (i + ((BattlePacketPool *)g_BattleGraphicsWork->pPacketPrims)->gouraudQuads)->x3 = 0;
        (i + ((BattlePacketPool *)g_BattleGraphicsWork->pPacketPrims)->gouraudQuads)->y3 = 0;
    }
    for (i = 0; i < 2; i++) {
        SetPolyF4((i + ((BattlePacketPool *)g_BattleGraphicsWork->pPacketPrims)->flatQuads));
        (i + ((BattlePacketPool *)g_BattleGraphicsWork->pPacketPrims)->flatQuads)->r0 = 0;
        (i + ((BattlePacketPool *)g_BattleGraphicsWork->pPacketPrims)->flatQuads)->g0 = 0;
        (i + ((BattlePacketPool *)g_BattleGraphicsWork->pPacketPrims)->flatQuads)->b0 = 0;
        (i + ((BattlePacketPool *)g_BattleGraphicsWork->pPacketPrims)->flatQuads)->x0 = 0;
        (i + ((BattlePacketPool *)g_BattleGraphicsWork->pPacketPrims)->flatQuads)->y0 = 0;
        (i + ((BattlePacketPool *)g_BattleGraphicsWork->pPacketPrims)->flatQuads)->x1 = 0;
        (i + ((BattlePacketPool *)g_BattleGraphicsWork->pPacketPrims)->flatQuads)->y1 = 0;
        (i + ((BattlePacketPool *)g_BattleGraphicsWork->pPacketPrims)->flatQuads)->x2 = 0;
        (i + ((BattlePacketPool *)g_BattleGraphicsWork->pPacketPrims)->flatQuads)->y2 = 0;
        (i + ((BattlePacketPool *)g_BattleGraphicsWork->pPacketPrims)->flatQuads)->x3 = 0;
        (i + ((BattlePacketPool *)g_BattleGraphicsWork->pPacketPrims)->flatQuads)->y3 = 0;
    }
    column = 0;
    pColumns = D_800C33C4;
    g_BattleDisplayState->menuColumnPackageCount = 0;
    pCursor = arg1;
scanColumn:
    if (*pCursor++ != BATTLE_SPRITE_COLUMN_NONE) {
        g_BattleDisplayState->menuColumnPackageCount += BattleDrawSpritePackage(g_BattleSpriteColumnIds[column],
            (u8 *)g_BattleGraphicsWork + (g_BattleDisplayState->menuColumnPackageCount * BATTLE_SPRITE_PACKAGE_SIZE + 0x1E68),
            (*pColumns)[0], D_800C3404[column][0]);
    }
    column++;
    pColumns++;
    if (column < BATTLE_SPRITE_COLUMN_COUNT) {
        goto scanColumn;
    }
    g_BattleDisplayState->menuColumnPrimStart = g_BattlePrimStartIndex[0];
    g_BattleDisplayState->menuColumnPending = 1;
}

void func_80092784(u8 arg0, u8 *arg1, u8 *arg2) {
    RECT glyphRect;
    RECT tensRect;
    RECT onesRect;
    RECT tileRect;
    RECT secondRect;
    RECT rect;
    u_long *bufs[8];
    u_long **pBuf;
    u_long *buf;
    s32 bufOfs;
    u8 digit;
    s32 i;
    s32 nameWidth = 0x1E;

    BattleAllocPacketPrimitives();
    BattleLoadActionRowGraphics();
    g_BattleTextWorkspace = BattleAllocTextBuffer(0x39);
    bzero(g_BattleTextWorkspace, MENU_ITEM_DESC_IMAGE_BUFFER_SIZE);
    setRECT(&rect, 0x3C0, 0, 0x3C, 0xD);
    BattleLoadImageAndSync(&rect, g_BattleTextWorkspace);
    for (i = 0; i < 8; i++) {
        buf = BattleAllocTextBuffer(0x1B);
        bufOfs = i * sizeof(u_long *);
        pBuf = (u_long **)((u8 *)bufs + bufOfs);
        *pBuf = buf;
        bzero(buf, 0x30C);
        setRECT(&tileRect, (i % 2) * 0x1E + 0x380, (i / 2) * 16 + 0x100, 0x1B, 0x10);
        BattleLoadImageAndSync(&tileRect, g_BattleTextWorkspace);
        if (i != 7) {
            if (arg1[i] != 0xFF) {
                SystemRenderStringEntry(GetStringEntryFromBank(g_BattleActorCharIds[arg0], arg1[i]), *pBuf, 0x1B, 0);
                setRECT(&glyphRect, (i % 2) * 0x1E + 0x380, (i / 2) * 16 + 0x102, nameWidth, 0xD);
                BattleLoadImageAndSync(&glyphRect, *pBuf);
            }
        } else {
            SystemRenderStringEntry(GetStringEntryFromBank12(0xA), bufs[7], 0x1B, 0);
            setRECT(&glyphRect, 0x39E, 0x132, nameWidth, 0xD);
            BattleLoadImageAndSync(&glyphRect, bufs[7]);
        }
        if ((i & 1) == 0) {
            setRECT(&secondRect, 0x3C0, (i / 2) * 16 + 0x100, 0x1B, 0x10);
            BattleLoadImageAndSync(&secondRect, g_BattleTextWorkspace);
        }
        setRECT(&tensRect, (i % 2) * 16 + 0x3C0, (i / 2) * 16 + 0x102, 6, 0xD);
        if (i != 7) {
            digit = arg2[i] / 10;
            if (digit != 0) {
                BattleLoadImageAndSync(&tensRect, g_BattleDigitImageBuffers[digit]);
            } else {
                BattleLoadImageAndSync(&tensRect, g_BattleTextWorkspace);
            }
            setRECT(&onesRect, (i % 2) * 16 + 0x3C2, (i / 2) * 16 + 0x102, 6, 0xD);
            if (arg1[i] != 0xFF) {
                BattleLoadImageAndSync(&onesRect, g_BattleDigitImageBuffers[(u8)(arg2[i] % 10)]);
            } else {
                BattleLoadImageAndSync(&onesRect, g_BattleTextWorkspace);
            }
        } else {
            BattleLoadImageAndSync(&tensRect, g_BattleTextWorkspace);
            setRECT(&onesRect, (i % 2) * 16 + 0x3C2, (i / 2) * 16 + 0x102, 6, 0xD);
            BattleLoadImageAndSync(&onesRect, g_BattleTextWorkspace);
        }
    }
    BattleBuildMenuColumnPackages(arg0, arg1);
    for (i = 0; i < 8; i++) {
        pBuf = &bufs[i];
        HeapFree(*pBuf);
    }
    HeapFree(g_BattleTextWorkspace);
    BattleDrawSlotStatusPanel();
}

void BattleDrawSpriteColumnBorder(u8 arg0, u8 arg1) {
    BattleGraphicsWork *pWork;
    u8 digits[2];
    s32 x;
    s32 x1;
    s32 x2;
    s32 i;
    s32 n;
    s32 packetIndex;
    u8 tens;

    tens = arg1 / 10;
    digits[0] = tens;
    digits[1] = arg1 - tens * 10;
    g_BattleDisplayState->spriteColumnPackageCount = 0;
    if (digits[0] != 0) {
        g_BattleDisplayState->spriteColumnPackageCount += BattleDrawSpritePackage(digits[0] + BATTLE_STATUS_DIGIT_SPRITE_BASE,
            (u8 *)g_BattleGraphicsWork + 0xBA8, 0x56, 0x38);
    }
    g_BattleDisplayState->spriteColumnPackageCount += BattleDrawSpritePackage(digits[1] + BATTLE_STATUS_DIGIT_SPRITE_BASE,
        (u8 *)g_BattleGraphicsWork + 0xBA8 + g_BattleDisplayState->spriteColumnPackageCount * BATTLE_SPRITE_PACKAGE_SIZE, 0x5E, 0x38);
    // x1/x2 are pixel positions kept left-justified by 16, the shape BattleDrawSpritePackage's
    // rows use in this overlay (battle/main/misc14 keeps its pitch the same way).
    i = 0;
    x2 = 0x1A << 16;
    n = -1;
    x1 = 0x2A << 16;
drawSlotCell:
    if (((u8 *)g_BattleCommandQueue + i)[0x2C4] == BATTLE_QUEUED_ACTION_NONE) {
        goto cellsDone;
    }
    g_BattleDisplayState->spriteColumnPackageCount += BattleDrawSpritePackage(D_800C3DE1[n] + 0x39,
        (u8 *)g_BattleGraphicsWork + 0xBA8 + g_BattleDisplayState->spriteColumnPackageCount * BATTLE_SPRITE_PACKAGE_SIZE, x1 >> 16,
        0x4A);
    if (i != 0) {
        g_BattleDisplayState->spriteColumnPackageCount += BattleDrawSpritePackage(0xA,
            (u8 *)g_BattleGraphicsWork + 0xBA8 + g_BattleDisplayState->spriteColumnPackageCount * BATTLE_SPRITE_PACKAGE_SIZE,
            x2 >> 16, 0x4A);
    }
    x2 += 0x20 << 16;
    x1 += 0x20 << 16;
    i++;
    n++;
    if (i < BATTLE_QUEUED_ACTION_COUNT) {
        goto drawSlotCell;
    }
cellsDone:
    g_BattleDisplayState->spriteColumnPrimStart = g_BattlePrimStartIndex[0];
    g_BattleDisplayState->spriteColumnPending = 1;
    x = arg1 * 4 + 0x80;
    pWork = g_BattleGraphicsWork;
    packetIndex = g_BattlePacketCursor;
    (packetIndex + ((volatile BattlePacketPool *)pWork->pPacketPrims)->gouraudQuads)->x0 = 0x80;
    packetIndex = g_BattlePacketCursor;
    (packetIndex + ((volatile BattlePacketPool *)pWork->pPacketPrims)->gouraudQuads)->y0 = 0x34;
    packetIndex = g_BattlePacketCursor;
    (packetIndex + ((volatile BattlePacketPool *)pWork->pPacketPrims)->gouraudQuads)->x1 = x;
    packetIndex = g_BattlePacketCursor;
    (packetIndex + ((volatile BattlePacketPool *)pWork->pPacketPrims)->gouraudQuads)->y1 = 0x34;
    packetIndex = g_BattlePacketCursor;
    (packetIndex + ((volatile BattlePacketPool *)pWork->pPacketPrims)->gouraudQuads)->x2 = 0x80;
    packetIndex = g_BattlePacketCursor;
    (packetIndex + ((volatile BattlePacketPool *)pWork->pPacketPrims)->gouraudQuads)->y2 = 0x3C;
    packetIndex = g_BattlePacketCursor;
    (packetIndex + ((volatile BattlePacketPool *)pWork->pPacketPrims)->gouraudQuads)->x3 = x;
    packetIndex = g_BattlePacketCursor;
    (packetIndex + ((volatile BattlePacketPool *)pWork->pPacketPrims)->gouraudQuads)->y3 = 0x3C;
    packetIndex = g_BattlePacketCursor;
    (packetIndex + ((volatile BattlePacketPool *)pWork->pPacketPrims)->flatQuads)->x0 = x;
    packetIndex = g_BattlePacketCursor;
    (packetIndex + ((volatile BattlePacketPool *)pWork->pPacketPrims)->flatQuads)->y0 = 0x34;
    packetIndex = g_BattlePacketCursor;
    (packetIndex + ((volatile BattlePacketPool *)pWork->pPacketPrims)->flatQuads)->x1 = 0xF0;
    packetIndex = g_BattlePacketCursor;
    (packetIndex + ((volatile BattlePacketPool *)pWork->pPacketPrims)->flatQuads)->y1 = 0x34;
    packetIndex = g_BattlePacketCursor;
    (packetIndex + ((volatile BattlePacketPool *)pWork->pPacketPrims)->flatQuads)->x2 = x;
    packetIndex = g_BattlePacketCursor;
    (packetIndex + ((volatile BattlePacketPool *)pWork->pPacketPrims)->flatQuads)->y2 = 0x3C;
    packetIndex = g_BattlePacketCursor;
    (packetIndex + ((volatile BattlePacketPool *)pWork->pPacketPrims)->flatQuads)->x3 = 0xF0;
    packetIndex = g_BattlePacketCursor;
    (packetIndex + ((volatile BattlePacketPool *)pWork->pPacketPrims)->flatQuads)->y3 = 0x3C;
    pWork->pPacketPrims[0x66C] = g_BattlePrimStartIndex[0];
    g_BattleGraphicsWork->pPacketPrims[0x66F] = 1;
}

void func_800930AC(u8 arg0, u8 *arg1, u16 *arg2) {
    RECT glyphRect;
    RECT onesRect;
    RECT tensRect;
    RECT tileRect;
    RECT secondRect;
    RECT rect;
    u_long *bufs[4];
    u_long **pBuf;
    u_long *buf;
    s32 bufOfs;
    u16 divisors[3];
    u8 drawn;
    u8 digit;
    s32 i;
    s32 j;

    divisors[0] = 1000;
    divisors[1] = 100;
    divisors[2] = 10;
    BattleAllocPacketPrimitives();
    BattleLoadActionRowGraphics();
    g_BattleTextWorkspace = BattleAllocTextBuffer(0x39);
    bzero(g_BattleTextWorkspace, MENU_ITEM_DESC_IMAGE_BUFFER_SIZE);
    setRECT(&rect, 0x3C0, 0, 0x3C, 0xD);
    BattleLoadImageAndSync(&rect, g_BattleTextWorkspace);
    for (i = 0; i < 4; i++) {
        buf = BattleAllocTextBuffer(0x1B);
        bufOfs = i * sizeof(u_long *);
        pBuf = (u_long **)((u8 *)bufs + bufOfs);
        *pBuf = buf;
        bzero(buf, 0x30C);
        setRECT(&tileRect, 0x380, i * 16 + 0x100, 0x1B, 0x10);
        BattleLoadImageAndSync(&tileRect, g_BattleTextWorkspace);
        if (arg1[i] != 0xFF) {
            SystemRenderStringEntry(GetStringEntryFromBank34(g_BattleWorkBlock[arg0].gearId * BATTLE_SLOT_COMMAND_COUNT + i),
                                    *pBuf, 0x1B, 0);
            setRECT(&glyphRect, 0x380, i * 16 + 0x102, 0x1E, 0xD);
            BattleLoadImageAndSync(&glyphRect, *pBuf);
        }
        setRECT(&secondRect, 0x3C0, i * 16 + 0x100, 0x1B, 0x10);
        BattleLoadImageAndSync(&secondRect, g_BattleTextWorkspace);
        drawn = 0;
        for (j = 0; j < 3; j++) {
            setRECT(&tensRect, 0x3C0 + j * 2, i * 16 + 0x102, 6, 0xD);
            digit = arg2[i] / divisors[j];
            if (digit != 0 || drawn != 0) {
                BattleLoadImageAndSync(&tensRect, g_BattleDigitImageBuffers[digit]);
                arg2[i] -= digit * divisors[j];
                drawn = 1;
            } else {
                BattleLoadImageAndSync(&tensRect, g_BattleTextWorkspace);
            }
        }
        setRECT(&onesRect, 0x3C6, i * 16 + 0x102, 6, 0xD);
        if (arg1[i] != 0xFF) {
            BattleLoadImageAndSync(&onesRect, g_BattleDigitImageBuffers[(u16)(arg2[i] % 10)]);
        } else {
            BattleLoadImageAndSync(&onesRect, g_BattleTextWorkspace);
        }
    }
    for (i = 0; i < 4; i++) {
        pBuf = &bufs[i];
        HeapFree(*pBuf);
    }
    HeapFree(g_BattleTextWorkspace);
    ((BattleQuads *)g_BattleGraphicsWork->pPacketPrims)->quads[BATTLE_PRIM_CURSOR].clut = g_SystemPalette1;
    BattleSetPolyFT4Rect(&((BattleQuads *)g_BattleGraphicsWork->pPacketPrims)->quads[BATTLE_PRIM_CURSOR],
                         0x94, 0x54, 0, 0, 0x60, 0x40);
    BattleSetPolyFT4Rect(&((BattleQuads *)g_BattleGraphicsWork->pPacketPrims)->quads[BATTLE_PRIM_CURSOR + 4],
                         0xFC, 0x54, 0, 0, 0x20, 0x40);
    g_BattleGraphicsWork->pPacketPrims[0x668] = g_BattlePrimStartIndex[0];
    g_BattleGraphicsWork->pPacketPrims[0x669] = 1;
    g_BattleDisplayState->unkB7 = 4;
}

void BattleDrawActionRowIcons(u8 arg0, u8 arg1) {
    u8 *pRec;
    u16 flags;
    u16 pal;
    s32 row;
    s32 col;
    u32 off;
    u32 gearOff;

    BattleSetPolyFT4Rect((POLY_FT4 *)(g_BattleGraphicsWork->pPacketPrims +
                                     (((s32 *)g_BattlePrimStartIndex)[0] * 0x28 + 0x140)),
                         0x7C, 0xA4, 0, (u8)(arg1 * 0x10), 0x60, 0x10);
    off = (arg1 + BATTLE_ACTION_ROW_FIRST) * sizeof(BattleRow) + arg0 * BATTLE_GEAR_ROW_STRIDE;
    flags = *(u16 *)(g_BattleActionRows + off);
    if (flags & 0x4000) {
        row = 9;
    } else if (flags & 0x1000) {
        row = 7;
    } else {
        row = 8;
    }
    switch (flags & BATTLE_ACTION_ROW_ICON_MASK) {
    case 0:
        col = 0xC;
        break;
    case 1:
        col = 0xD;
        break;
    case 2:
        col = 0x15;
        break;
    default:
        col = 0xC;
        break;
    }
    BattleSetPolyFT4RectH13((POLY_FT4 *)(g_BattleGraphicsWork->pPacketPrims + (((s32 *)g_BattlePrimStartIndex)[0] * 0x28 + 0x320)),
                            0x24, 0xA6, D_800D2F6A[row * BATTLE_ACTION_ROW_ICON_STRIDE], D_800D2F6B[row * BATTLE_ACTION_ROW_ICON_STRIDE], g_BattleActionRowIconSprites[row * BATTLE_ACTION_ROW_ICON_STRIDE]);
    pRec = g_BattleGraphicsWork->pPacketPrims - (-(((s32 *)g_BattlePrimStartIndex)[0] * 0x28));
    if (D_800D2F69[row * BATTLE_ACTION_ROW_ICON_STRIDE] != 0) {
        pal = g_SystemPalette2;
    } else {
        pal = g_SystemPalette1;
    }
    *(u16 *)(pRec + 0x32E) = pal;
    BattleSetPolyFT4RectH13((POLY_FT4 *)(g_BattleGraphicsWork->pPacketPrims + (((s32 *)g_BattlePrimStartIndex)[0] * 0x28 + 0x370)),
                            0x48, 0xA6, D_800D2F6A[col * BATTLE_ACTION_ROW_ICON_STRIDE], D_800D2F6B[col * BATTLE_ACTION_ROW_ICON_STRIDE], g_BattleActionRowIconSprites[col * BATTLE_ACTION_ROW_ICON_STRIDE]);
    pRec = g_BattleGraphicsWork->pPacketPrims - (-(((s32 *)g_BattlePrimStartIndex)[0] * 0x28));
    if (D_800D2F69[col * BATTLE_ACTION_ROW_ICON_STRIDE] != 0) {
        pal = g_SystemPalette2;
    } else {
        pal = g_SystemPalette1;
    }
    *(u16 *)(pRec + 0x37E) = pal;
}
void BattleDrawSlotStatusTextEntry3(u8 arg0, u8 arg1) {
    RECT rect;
    u8 *pBuf;
    u16 index;
    s32 altEntry;
    s32 len1;
    s32 len2;

    index = (g_BattleSlotTextIndex[arg0 * sizeof(BattleTableEntry)] * BATTLE_SLOT_COMMAND_COUNT + arg1) * BATTLE_STATUS_STRING_COUNT;
    altEntry = 1;
    pBuf = (u8 *)BattleAllocTextBuffer(BATTLE_TEXT_SLOT_BUFFER_SIZE);
    bzero(pBuf, MENU_ITEM_DESC_IMAGE_BUFFER_SIZE);
    len1 = SystemRenderStringEntry(GetStringEntry(g_BattleEntry3StringTable, index), pBuf, BATTLE_TEXT_SLOT_BUFFER_SIZE, 0);
    // load-bearing s32, as in BattleDrawSlotStatusText: cc1 keeps the HImode index's
    // zero-extension only when the OR's right operand is a register.
    len2 = SystemRenderStringEntry(GetStringEntry(g_BattleEntry3StringTable, index | altEntry), pBuf, BATTLE_TEXT_SLOT_BUFFER_SIZE, 1);
    rect.x = 0x3C0;
    rect.y = 0;
    rect.w = 0x3C;
    rect.h = 0xD;
    BattleLoadImageAndSync(&rect, pBuf);
    BattleSetPolyFT4RectH13((POLY_FT4 *)(g_BattleGraphicsWork->pPacketPrims + (((s32 *)g_BattlePrimStartIndex)[0] * 0x28 + 0x280)), 0x88, 0xB6, 0, 0, len1 & 0xFF);
    BattleSetPolyFT4RectH13((POLY_FT4 *)(g_BattleGraphicsWork->pPacketPrims + (((s32 *)g_BattlePrimStartIndex)[0] * 0x28 + 0x2D0)), 0x88, 0xC6, 0, 0, len2 & 0xFF);
    HeapFree(pBuf);
}
// objdiff stays at 99.87 because retail names the per-slot row table g_BattleSlotStatusRows where
// this body reaches the same word as g_BattleWorkBlock[slot].conditionFlags (reloc addend only).
void BattleDrawCharStatusIfMaskUnset(u8 arg0, u8 arg1) {
    u16 tbl[BATTLE_SLOT_COMMAND_COUNT];

    tbl[0] = D_800C324E;
    tbl[1] = D_800C3250;
    tbl[2] = D_800C3252;
    tbl[3] = D_800C323A;
    if ((u16)BattleMaskHasStatusBit((u16)g_GameState.conditionRows[g_BattleActorCharIds[arg0]].statusFlags,
                           arg1)) {
        if ((g_BattleWorkBlock[arg0].conditionFlags & tbl[arg1]) == 0) {
            BattleDrawActionRowIcons(arg0, arg1);
            BattleDrawSlotStatusTextEntry3(arg0, arg1);
            g_BattleGraphicsWork->pPacketPrims[0x66A] = g_BattlePrimStartIndex[0];
            g_BattleGraphicsWork->pPacketPrims[0x66B] = 1;
        } else {
            g_BattleGraphicsWork->pPacketPrims[0x66B] = 0;
        }
    } else {
        g_BattleGraphicsWork->pPacketPrims[0x66B] = 0;
    }
}

void func_80093B08(u8 arg0) {
    RECT nameRect;
    RECT tensRect;
    RECT digitRect;
    RECT tileRect;
    RECT stripRect;
    RECT unusedRect;
    void *bufs[2];
    void **pBuf;
    s32 bufOfs;
    void *buf;
    u16 places[2];
    u8 weaponIds[2];
    u16 counts[2];
    s32 i;
    s32 j;
    u8 digit;
    u8 drawn;

    if (g_BattleActorCharIds[arg0] == 4 && g_BattleDisplayState->unkB7 == 0) {
        places[0] = 100;
        places[1] = 10;
        if (g_BattleSlotFlags[arg0 * 8] == 0) {
            weaponIds[0] = g_GameState.characters[g_BattleActorCharIds[arg0]].extraWeaponIds[0];
            weaponIds[1] = g_GameState.characters[g_BattleActorCharIds[arg0]].extraWeaponIds[3];
            counts[0] = ((u8 *)&g_GameState)[0x2286 + weaponIds[0]];
            counts[1] = ((u8 *)&g_GameState)[0x2286 + weaponIds[1]];
        } else {
            weaponIds[0] = g_GameState.gears[g_GameState.characters[g_BattleActorCharIds[arg0]].gearId]
                               .extraWeaponIds[0];
            weaponIds[1] = g_GameState.gears[g_GameState.characters[g_BattleActorCharIds[arg0]].gearId]
                               .extraWeaponIds[3];
            counts[0] = ((u8 *)&g_GameState.unk22B6)[weaponIds[0]];
            counts[1] = ((u8 *)&g_GameState.unk22B6)[weaponIds[1]];
        }
        BattleAllocPacketPrimitives();
        BattleLoadActionRowGraphics();
        g_BattleTextWorkspace = BattleAllocTextBuffer(0x39);
        bzero(g_BattleTextWorkspace, MENU_ITEM_DESC_IMAGE_BUFFER_SIZE);
        for (i = 0; i < 2; i++) {
            buf = BattleAllocTextBuffer(0x1B);
            bufOfs = i * sizeof(void *);
            pBuf = (void **)((u8 *)bufs + bufOfs);
            *pBuf = buf;
            bzero(buf, 0x30C);
            tileRect.x = 0x380;
tileRect.y = 0x100 + i * 0x10;
tileRect.w = 0x1B;
tileRect.h = 0x10;
            BattleLoadImageAndSync(&tileRect, g_BattleTextWorkspace);
            drawn = 0;
            if (weaponIds[i] != 0) {
                SystemRenderStringEntry(GetWeaponName(weaponIds[i]), *pBuf, 0x1B, 0);
                nameRect.x = 0x380;
nameRect.y = 0x102 + i * 0x10;
nameRect.w = 0x1E;
nameRect.h = 0xD;
                BattleLoadImageAndSync(&nameRect, *pBuf);
            }
            stripRect.x = 0x3C0;
stripRect.y = 0x100 + i * 0x10;
stripRect.w = 0x1B;
stripRect.h = 0x10;
            BattleLoadImageAndSync(&stripRect, g_BattleTextWorkspace);
            for (j = 0; j < 2; j++) {
                digitRect.x = 0x3C0 + j * 2;
digitRect.y = 0x102 + i * 0x10;
digitRect.w = 6;
digitRect.h = 0xD;
                digit = counts[i] / places[j];
                if (digit != 0 || drawn != 0) {
                    BattleLoadImageAndSync(&digitRect, g_BattleDigitImageBuffers[digit]);
                    counts[i] -= digit * places[j];
                    drawn = 1;
                } else {
                    BattleLoadImageAndSync(&digitRect, g_BattleTextWorkspace);
                }
            }
            tensRect.x = 0x3C4;
tensRect.y = 0x102 + i * 0x10;
tensRect.w = 6;
tensRect.h = 0xD;
            if (weaponIds[i] != 0) {
                BattleLoadImageAndSync(&tensRect, g_BattleDigitImageBuffers[counts[i] % 10]);
            } else {
                BattleLoadImageAndSync(&tensRect, g_BattleTextWorkspace);
            }
        }
        for (i = 0; i < 2; i++) {
            pBuf = &bufs[i];
            HeapFree(*pBuf);
        }
        HeapFree(g_BattleTextWorkspace);
        ((BattleQuads *)g_BattleGraphicsWork->pPacketPrims)->quads[BATTLE_PRIM_CURSOR].clut = g_SystemPalette1;
        BattleSetPolyFT4Rect(&((BattleQuads *)g_BattleGraphicsWork->pPacketPrims)->quads[BATTLE_PRIM_CURSOR],
                             0xA0, 0xAC, 0, 0, 0x60, 0x20);
        BattleSetPolyFT4Rect(&((BattleQuads *)g_BattleGraphicsWork->pPacketPrims)->quads[BATTLE_PRIM_CURSOR + 4],
                             0x104, 0xAC, 0, 0, 0x18, 0x20);
        g_BattleGraphicsWork->pPacketPrims[0x668] = g_BattlePrimStartIndex[0];
        g_BattleGraphicsWork->pPacketPrims[0x669] = 1;
        BattleInitSlotGraphics(0, 0x98, 0xA8, 0x8C, 0x28, 0, 1);
        g_BattleDisplayState->unkB7 = 5;
        ((u8 *)g_BattleDisplayState)[0x8E] = 1;
    }
}

void BattleClearSlotFlagsIfChar4(u8 arg0, u8 arg1) {
    if (g_BattleActorCharIds[arg0] == 4) {
        g_BattleDisplayState->unkB7 = 0;
        g_BattleDisplayState->unkB0 = 0;
        if (arg1 != 0) {
            BattleReleaseEffectSlotIfChar4();
        }
    }
}
void BattleRunCurrentActionRow(void) {
    BattleTableEntry *pSlot;
    u16 flags;
    u32 mask;
    GameCharacterSlot *pWeaponSlots;
    GameCharacterSlot *pWeaponSlot;
    s32 weaponSlot;
    BattleRow *pRow;
    u8 i;

    BattleClearAllSlotStates();
    D_800D2DB8 = 0;
    D_800C34AE = 0;
    g_BattleTargetSlotIndex = g_BattleCurWorkBlock->actorIndex;
    g_BattleActingSlot = &g_BattleCurWorkBlock->slots[g_BattleTargetSlotIndex];
    g_BattleTargetSlotState = &g_BattleActingSlot->state;
    if (g_BattleCurWorkBlock->slots[g_BattleCurWorkBlock->actorIndex].state.flags & BATTLE_SLOT_GEAR_STATUS_FLAG) {
        BattleExecuteActionRow();
        BattleSetSlotEntryFieldsTo1(g_BattleTargetSlotIndex);
        return;
    }
    if (g_BattleTargetSlotIndex < MAX_PARTY_MEMBERS) {
        g_BattleCurrentRow = (BattleRow *)((u8 *)g_BattleCurWorkBlock +
                                          (g_BattleTargetSlotIndex * BATTLE_ACTOR_ROW_STRIDE + 0x1058) +
                                          g_BattleCurWorkBlock->rowIndex * sizeof(BattleRow));
    } else {
        g_BattleCurrentRow = (BattleRow *)((u8 *)g_BattleCurWorkBlock +
                                          (g_BattleCurWorkBlock->rowIndex * sizeof(BattleRow) + 0x35D8));
    }
    BattleSetSlotEntryFieldsTo2000(g_BattleTargetSlotIndex, 1);
    pRow = g_BattleCurrentRow;
    if (pRow->actionFlags & 0x10) {
        BattleExecuteActionRow();
        BattleSetSlotEntryFieldsTo1(g_BattleTargetSlotIndex);
        BattleAccumulateSlotValueByRowFlag();
        return;
    }
    g_BattleAmountThirdFlag = 0;
    if (g_BattleCurrentRow->actionFlags & BATTLE_ROW_FLAG_ETHER_ACTION) {
        if (g_BattleActingSlot->characterId == 1) {
            BattleRollPercentAndSetState38();
        }
    }
    if (g_BattleActingSlot->characterId == 4) {
        if ((u8)(g_BattleCurWorkBlock->rowIndex - 4) < 2) {
            weaponSlot = g_BattleCurWorkBlock->rowIndex - 3;
            pWeaponSlots = (GameCharacterSlot *)g_BattleActingSlot;
            pWeaponSlot = pWeaponSlots + weaponSlot;
            g_BattleCurrentRow->element = pWeaponSlot->attack;
        }
    }
    if (g_BattleActingSlot->activeEffectFlags2 & 0x20) {
        if ((g_BattleActionSlotMask[0] & BATTLE_PARTY_SLOT_MASK) != 0 &&
            g_BattleActionSlotMask[0] < BATTLE_PARTY_SLOT_MASK) {
            for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
                if (g_BattleWorkBlock[i].characterId == 3) {
                    g_BattleActionSlotMask[0] = 1 << i;
                }
            }
        }
    }
    mask = 1;
    g_BattleCurSlotIndex = 0;
    while (g_BattleCurSlotIndex < BATTLE_ACTOR_SLOT_COUNT) {
        if (mask & g_BattleCurWorkBlock->activeSlotMask) {
            pSlot = &g_BattleCurWorkBlock->slots[g_BattleCurSlotIndex];
            g_BattleTargetSlotEntry = pSlot;
            g_BattleCurSlotState = (u8 *)&pSlot->state;
            D_800C3D60 = &pSlot->state.commandCounter;
            if (g_BattleCurSlotIndex < MAX_PARTY_MEMBERS) {
                BattleRollPercentAndSwapActiveActor();
            }
            ((void (*)(void))D_800C348C[g_BattleCurrentRow->opcode])();
            BattleResolveSlotActionState();
            if (g_BattleCurWorkBlock->slotStates[g_BattleCurSlotIndex] == 0) {
                flags = g_BattleCurrentRow->actionFlags;
                if (flags & BATTLE_ROW_FLAG_ACTOR_CONDITION_TIMER) {
                    BattleApplyActorConditionTimer();
                } else if (flags & BATTLE_ROW_FLAG_SCRIPT_CONDITION_TIMER) {
                    BattleApplyScriptConditionTimer();
                } else if (flags & BATTLE_ROW_FLAG_CLEAR_STATUS_WORDS) {
                    BattleClearStatusWordsOnAction6E();
                }
            }
            if (g_BattleCurrentRow->actionFlags & 1) {
                g_BattleCurWorkBlock->unk5FB0 = g_BattleCurrentRow->unk02;
            } else {
                g_BattleCurWorkBlock->unk5FB0 = g_BattleCurWorkBlock->rowIndex;
            }
        }
        g_BattleCurSlotIndex++;
        mask <<= 1;
    }
    BattleSaveScriptCommandOperandsFromActor();
    BattleSetSlotEntryFieldsTo1(g_BattleTargetSlotIndex);
    if (g_BattleActingSlot->characterId == 4 && D_800C34AE == 0) {
        BattleDecrementGearPartUse();
    }
    if (g_BattleTargetSlotIndex < MAX_PARTY_MEMBERS &&
        g_BattleCurWorkBlock->rowIndex < BATTLE_STAT_WEIGHT_COUNT) {
        if (g_BattleActingSlot->statWeights[g_BattleCurWorkBlock->rowIndex] <= BATTLE_STAT_WEIGHT_MAX) {
            g_BattleActingSlot->statWeights[g_BattleCurWorkBlock->rowIndex] +=
                g_BattleActingSlot->statWeightBonus + g_BattleActingSlot->accessoryEffectFlags10;
        }
    }
    BattleAccumulateSlotValueByRowFlag();
    (void)D_800D2DB8;
}

void BattleResolveSlotActionState(void) {
    u32 amount;
    u32 sum;
    u16 value;
    u16 flags;
    s32 limit;
    u8 state;
    u8 i;

    if (g_BattleCurWorkBlock->slotStates[g_BattleCurSlotIndex] == 0) {
        if (g_BattleCurWorkBlock->slotAmounts[g_BattleCurSlotIndex] ==
            g_BattleTargetSlotEntry->hp) {
            if (g_BattleTargetSlotIndex < MAX_PARTY_MEMBERS) {
                value = g_BattleActingSlot->actionCount + 1;
                g_BattleActingSlot->actionCount = value;
                if (value > BATTLE_ACTION_COUNT_MAX) {
                    g_BattleActingSlot->actionCount = value - 1;
                }
            }
        }
        flags = g_BattleTargetSlotEntry->activeEffectFlags2;
        g_BattleTargetSlotEntry->activeEffectFlags2 = flags & 0xEFFF;
        if (flags & BATTLE_GEAR_EFFECT_FLAG) {
            if (rand() % BATTLE_PERCENT_ROLL_RANGE < BATTLE_GEAR_EFFECT_CLEAR_CHANCE_PERCENT) {
                g_BattleTargetSlotEntry->activeEffectFlags2 &= ~BATTLE_GEAR_EFFECT_FLAG;
            }
        }
        if (g_BattleCurrentRow->actionFlags & BATTLE_ROW_FLAG_ETHER_ACTION) {
            if (g_BattleTargetSlotEntry->unk36 & 0x4000) {
                g_BattleCurWorkBlock->slotStates[g_BattleCurSlotIndex] = 2;
            }
            if (g_BattleTargetSlotEntry->unk36 & 0x2000) {
                if ((g_BattleCurrentRow->element & 0xF) == 0) {
                    g_BattleCurWorkBlock->slotStates[g_BattleCurSlotIndex] = 2;
                }
            }
        }
        if (g_BattleTargetSlotEntry->accessoryEffectFlags5 & BATTLE_ACCESSORY_AMOUNT_HALVE_FLAG) {
            limit = BATTLE_AMOUNT_HALVE_CHANCE_PERCENT;
            if (g_BattleTargetSlotEntry->characterId == 0) {
                limit = BATTLE_AMOUNT_HALVE_CHANCE_PERCENT_CHARACTER_0;
            }
            if (rand() % BATTLE_PERCENT_ROLL_RANGE < limit) {
                g_BattleCurWorkBlock->slotAmounts[g_BattleCurSlotIndex] =
                    (u32)g_BattleCurWorkBlock->slotAmounts[g_BattleCurSlotIndex] >> 1;
            } else {
                amount = g_BattleCurWorkBlock->slotAmounts[g_BattleCurSlotIndex];
                sum = amount >> 1;
                sum = sum + amount;
                g_BattleCurWorkBlock->slotAmounts[g_BattleCurSlotIndex] = sum;
            }
        }
        if (g_BattleTargetSlotEntry->accessoryEffectFlags5 & 0x20) {
            g_BattleCurWorkBlock->slotStates[g_BattleTargetSlotIndex] = 0;
            g_BattleCurWorkBlock->slotAmounts[g_BattleTargetSlotIndex] =
                g_BattleCurWorkBlock->slotAmounts[g_BattleCurSlotIndex];
        }
        if (g_BattleTargetSlotIndex < MAX_PARTY_MEMBERS &&
            g_BattleTargetSlotIndex != g_BattleCurSlotIndex) {
            if (g_BattleCurWorkBlock->slots[g_BattleCurSlotIndex].activeEffectFlags1 &
                BATTLE_EFFECT1_RESTORE_CONDITION_FLAG) {
                g_BattleCurWorkBlock->slots[g_BattleCurSlotIndex].activeEffectFlags1 &=
                    ~BATTLE_EFFECT1_RESTORE_CONDITION_FLAG;
                g_BattleCurWorkBlock->slots[g_BattleCurSlotIndex].conditionFlags =
                    g_BattleSavedSlotUnk7A[g_BattleCurSlotIndex];
            }
        }
        if (g_BattleTargetSlotEntry->characterId == 3) {
            if ((u32)g_BattleCurveTargets[g_BattleCurSlotIndex] >= g_BattleTargetSlotEntry->hp) {
                for (i = MAX_PARTY_MEMBERS; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
                    g_BattleWorkBlock[i].activeEffectFlags2 &= ~0x20;
                }
            }
        }
    }
    if (g_BattleTargetSlotEntry->unk36 & 0x8000) {
        state = g_BattleCurWorkBlock->slotStates[g_BattleCurSlotIndex];
        switch (state) {
        case 0:
        case 5:
            g_BattleCurWorkBlock->slotStates[g_BattleCurSlotIndex] = 2;
            break;
        case 2:
            g_BattleCurWorkBlock->slotStates[g_BattleCurSlotIndex] = 0;
            break;
        }
    }
    if (g_BattleTargetSlotEntry->accessoryEffectFlags3 & BATTLE_ACCESSORY_AMOUNT_DOUBLE_FLAG) {
        if (g_BattleCurWorkBlock->slotStates[g_BattleCurSlotIndex] == 2) {
            g_BattleCurWorkBlock->slotAmounts[g_BattleCurSlotIndex] <<= 1;
        }
    }
    if (g_BattleTargetSlotEntry->accessoryEffectFlags4 & BATTLE_ACCESSORY_AMOUNT_NULL_FLAG) {
        if (g_BattleCurWorkBlock->slotStates[g_BattleCurSlotIndex] == 1) {
            g_BattleCurWorkBlock->slotAmounts[g_BattleCurSlotIndex] = 0;
        }
    }
}
void BattleAccumulateSlotValueByRowFlag(void) {
    BattleWorkBlock *pWork = g_BattleCurWorkBlock;
    u8 slot;

    for (slot = 0; slot < sizeof(pWork->slots) / sizeof(pWork->slots[0]); slot++) {
        if (pWork->slotStates[slot] != 0) {
            continue;
        }
        if (pWork->slots[slot].state.flags & BATTLE_SLOT_GEAR_STATUS_FLAG) {
            pWork->gearAmounts[slot] += pWork->slotAmounts[g_BattleCurSlotIndex];
        } else {
            pWork->characterAmounts[slot] += pWork->slotAmounts[g_BattleCurSlotIndex];
        }
    }
}
void BattleRestoreSlotConditionFlags(void) {
    u8 i;
    u8 n1;
    u8 n2;

    n1 = 0;
    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (g_BattleCurWorkBlock->slots[i].activeEffectFlags1 & 0xC000) {
            n1++;
        }
    }
    n2 = 0;
    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (g_BattleCurWorkBlock->slots[i].activeEffectFlags1 & BATTLE_EFFECT1_RESTORE_CONDITION_FLAG) {
            n2++;
        }
    }
    if (n1 == 1 && n2 == 2) {
        for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
            if (g_BattleCurWorkBlock->slots[i].activeEffectFlags1 & BATTLE_EFFECT1_RESTORE_CONDITION_FLAG) {
                g_BattleCurWorkBlock->slots[i].activeEffectFlags1 &= ~BATTLE_EFFECT1_RESTORE_CONDITION_FLAG;
                g_BattleCurWorkBlock->slots[i].conditionFlags = g_BattleSavedSlotUnk7A[i];
            }
        }
    }
    if (n1 == 2 && n2 == 1) {
        for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
            if (g_BattleCurWorkBlock->slots[i].activeEffectFlags1 & BATTLE_EFFECT1_RESTORE_CONDITION_FLAG) {
                g_BattleCurWorkBlock->slots[i].activeEffectFlags1 &= ~BATTLE_EFFECT1_RESTORE_CONDITION_FLAG;
                g_BattleCurWorkBlock->slots[i].conditionFlags = g_BattleSavedSlotUnk7A[i];
            }
        }
    }
}
void BattleComputeActionAmount(void) {
    BattleTableEntry *pAtk;
    BattleTableEntry *pDef;
    u16 atkValue;
    u16 defValue;
    s8 command;
    s32 amountSource;
    s32 rate;
    s32 amount;
    s32 mulAtk;
    s32 mulDef;
    u32 blocked;

    rate = g_BattleCurrentRow->power;
    if (g_BattleCurrentRow->actionFlags & BATTLE_ROW_FLAG_ETHER_ACTION) {
        blocked = g_BattleTargetSlotEntry->blockFlags & BATTLE_BLOCK_FLAG_ETHER_NULL;
    } else {
        blocked = g_BattleTargetSlotEntry->blockFlags & BATTLE_BLOCK_FLAG_ATTACK_NULL;
    }
    if (blocked != 0) {
        g_BattleCurWorkBlock->slotStates[g_BattleCurSlotIndex] = 0;
        return;
    }
    command = BattleRollHitResult();
    atkValue = BattleComputeActionAttackValue();
    defValue = BattleComputeSlotActionAmount();
    pAtk = g_BattleActingSlot;
    if ((pAtk->activeEffectFlags4 | pAtk->accessoryEffectFlags4) & BATTLE_EFFECT_DAMAGE_BONUS_20) {
        atkValue += atkValue / 5;
    }
    if ((pAtk->activeEffectFlags4 | pAtk->accessoryEffectFlags4) & BATTLE_EFFECT_DAMAGE_BONUS_10) {
        atkValue += atkValue / 10;
    }
    if ((pAtk->activeEffectFlags4 | pAtk->accessoryEffectFlags4) & BATTLE_EFFECT_DAMAGE_MALUS_20) {
        atkValue -= atkValue / 5;
    }
    if ((pAtk->activeEffectFlags4 | pAtk->accessoryEffectFlags4) & BATTLE_EFFECT_DAMAGE_MALUS_10) {
        atkValue -= atkValue / 10;
    }
    pDef = g_BattleTargetSlotEntry;
    if ((pDef->activeEffectFlags4 | pDef->accessoryEffectFlags4) & BATTLE_EFFECT_DAMAGE_MALUS_20) {
        defValue += defValue / 5;
    }
    if ((pDef->activeEffectFlags4 | pDef->accessoryEffectFlags4) & BATTLE_EFFECT_DAMAGE_MALUS_10) {
        defValue += defValue / 10;
    }
    if ((pDef->activeEffectFlags4 | pDef->accessoryEffectFlags4) & BATTLE_EFFECT_DAMAGE_BONUS_20) {
        defValue -= defValue / 5;
    }
    if ((pDef->activeEffectFlags4 | pDef->accessoryEffectFlags4) & BATTLE_EFFECT_DAMAGE_BONUS_10) {
        defValue -= defValue / 10;
    }
    if (g_BattleCurrentRow->element & 0x10) {
        if (!(g_BattleTargetSlotEntry->accessoryEffectFlags2 & 0x40)) {
            g_BattleTargetSlotEntry->activeEffectFlags2 |= 0x40;
        }
        if ((g_BattleActingSlot->activeEffectFlags7 | g_BattleActingSlot->accessoryEffectFlags7) & 0x4000) {
            g_BattleCurveTargetModes[g_BattleTargetSlotIndex] = 3;
            g_BattleCurveTargets[g_BattleTargetSlotIndex] = (u16)(g_BattleActingSlot->maxMp / BATTLE_MP_SCALE) * 2;
        }
        if ((g_BattleActingSlot->activeEffectFlags7 | g_BattleActingSlot->accessoryEffectFlags7) & 0x1000) {
            g_BattleCurveTargetModes[g_BattleTargetSlotIndex] = 2;
            g_BattleCurveTargets[g_BattleTargetSlotIndex] = (u16)(g_BattleActingSlot->maxHp / 10) * 2;
        }
    }
    if (g_BattleCurrentRow->element & 0x20) {
        if (!(g_BattleTargetSlotEntry->accessoryEffectFlags2 & 0x80)) {
            g_BattleTargetSlotEntry->activeEffectFlags2 |= 0x80;
        }
    }
    if (g_BattleTargetSlotEntry->activeEffectFlags2 & 0x40) {
        defValue -= defValue >> 2;
        g_BattleTargetSlotEntry->activeEffectFlags2 &= ~0x40;
    }
    if (g_BattleActingSlot->activeEffectFlags2 & 0x80) {
        atkValue -= atkValue >> 2;
        g_BattleActingSlot->activeEffectFlags2 &= ~0x80;
    }
    if (g_BattleCurrentRow->actionFlags & BATTLE_ROW_FLAG_FULL_POWER) {
        rate = BATTLE_ACTION_POWER_FULL;
    }
    func_80096494(&atkValue, &defValue, &command);
    if (g_BattleCurrentRow->actionFlags & BATTLE_ROW_FLAG_ETHER_ACTION) {
        mulAtk = 5;
        mulDef = 4;
    } else {
        mulAtk = 4;
        mulDef = 3;
    }
    if (defValue != 0) {
        amount = mulAtk * atkValue - mulDef * defValue;
    } else {
        amount = mulAtk * atkValue;
    }
    amountSource = g_BattleCurrentRow->amountSource;
    // Nested rather than "amountSource >= 0 && amountSource < 2": gcc folds a
    // && range test into a single unsigned compare.
    if (amountSource >= 0) {
        if (amountSource < 2) {
            amount = rate * amount / BATTLE_ACTION_POWER_FULL;
        }
    }
    if (amount <= 0) {
        amount = 0;
    } else if (amount < 10) {
        amount += rand() % 2;
    } else {
        amount += rand() % (amount / 10 + 2);
    }
    switch (command) {
    case 1:
        if (amount > 0) {
            g_BattleCurWorkBlock->slotStates[g_BattleCurSlotIndex] = 0;
        } else {
            amount = 1;
            g_BattleCurWorkBlock->slotStates[g_BattleCurSlotIndex] = 0;
        }
        break;
    case 2:
        amount /= 2;
        g_BattleCurWorkBlock->slotStates[g_BattleCurSlotIndex] = 5;
        break;
    case 3:
        amount = 0;
        g_BattleCurWorkBlock->slotStates[g_BattleCurSlotIndex] = 4;
        break;
    case 4:
        g_BattleCurWorkBlock->slotStates[g_BattleCurSlotIndex] = 2;
        break;
    case 5:
        g_BattleCurWorkBlock->slotStates[g_BattleCurSlotIndex] = 7;
        break;
    }
    if (g_BattleAmountThirdFlag != 0) {
        if ((g_BattleCurrentRow->actionFlags & BATTLE_ROW_FLAG_ETHER_ACTION) && amount != 0) {
            amount /= 3;
        }
    }
    if (amount > BATTLE_ACTION_AMOUNT_MAX) {
        amount = BATTLE_ACTION_AMOUNT_MAX;
    }
    if (amount < 0) {
        amount = 0;
    }
    g_BattleCurWorkBlock->slotAmounts[g_BattleCurSlotIndex] = amount;
}
// 99.88 in objdiff for the reloc only: retail names g_BattleSlotConditions, this body
// g_BattleWorkBlock[slot].state.flags (same word).
void BattleSetSlotState2FromActorField5BWithModifiers(void) {
    BattleTableEntry *pAtk = g_BattleActingSlot;
    BattleRow *pRow = g_BattleCurrentRow;
    BattleTableEntry *pDef;
    s16 value;
    u16 flags;

    value = pAtk->ether * pRow->power;
    if (pAtk->accessoryEffectFlags4 & BATTLE_GEAR_EFFECT_FLAG) {
        value *= 2;
    }
    pDef = g_BattleTargetSlotEntry;
    flags = pDef->activeEffectFlags7 | pDef->accessoryEffectFlags7;
    if (flags & 0x100) {
        value = 7 * value / 10;
    }
    if (flags & 0x200) {
        value = 13 * value / 10;
    }
    if (g_BattleWorkBlock[g_BattleCurSlotIndex].state.flags & BATTLE_SLOT_GEAR_STATUS_FLAG) {
        value = 0;
    }
    g_BattleCurWorkBlock->slotStates[g_BattleCurSlotIndex] = 2;
    g_BattleCurWorkBlock->slotAmounts[g_BattleCurSlotIndex] = value;
}
// 99.84 in objdiff for the reloc only: retail names g_BattleCurveTargets[t], this body
// `g_BattleCurveTargets + slot` (same address).
void BattleInitActiveSlotAction(void) {
    s32 slot;
    BattleTableEntry *pTarget;
    s32 *pCurveTarget;
    s32 maxHp;

    if (g_BattleWorkBlock[g_BattleCurSlotIndex].characterId == 2) {
        BattleSetSlotEntryFieldsTo2000(g_BattleCurSlotIndex, 1);
    }
    slot = g_BattleCurSlotIndex;
    g_BattleTargetSlotEntry->activeEffectFlags1 = 0;
    g_BattleTargetSlotEntry->activeEffectFlags2 = 0;
    g_BattleTargetSlotEntry->activeEffectFlags3 = 0;
    g_BattleTargetSlotEntry->activeEffectFlags4 = 0;
    g_BattleTargetSlotEntry->activeEffectFlags7 = 0;
    g_BattleCurveTargetModes[slot] = 2;
    pTarget = g_BattleTargetSlotEntry;
    maxHp = pTarget->maxHp * g_BattleCurrentRow->power;
    if (g_BattleCurSlotIndex) { // empty: makes gcc share this load with the one below ($v1, not $a1)
    }
    slot = g_BattleCurSlotIndex;
    // A pointer, not g_BattleCurveTargets[slot]: the indexed form schedules `1 << slot` into the
    // load's delay slot, which drops retail's nop (4 bytes short).
    pCurveTarget = g_BattleCurveTargets + slot;
    *pCurveTarget = maxHp / 10;
    g_BattleCommandCellFlags |= 1 << slot;
}
void BattleClearStatusWordsOnAction6E(void) {
    if (rand() % BATTLE_PERCENT_ROLL_RANGE > g_BattleCurrentRow->chance) {
        return;
    }
    if (g_BattleCurrentRow->conditionKind != BATTLE_CONDITION_KIND_CLEAR_STATUS) {
        return;
    }
    if (g_BattleCurrentRow->conditionFlags & BATTLE_CONDITION_FLAG_ACTIVE_EFFECT3) {
        g_BattleTargetSlotEntry->activeEffectFlags3 = 0;
    }
    if (g_BattleCurrentRow->conditionFlags & BATTLE_CONDITION_FLAG_ACCESSORY_EFFECT3) {
        g_BattleTargetSlotEntry->accessoryEffectFlags3 = 0;
    }
    if (g_BattleCurrentRow->conditionFlags & BATTLE_CONDITION_FLAG_ACTIVE_EFFECT4) {
        g_BattleTargetSlotEntry->activeEffectFlags4 = 0;
    }
    if (g_BattleCurrentRow->conditionFlags & BATTLE_CONDITION_FLAG_ACCESSORY_EFFECT4) {
        g_BattleTargetSlotEntry->accessoryEffectFlags4 = 0;
    }
    if (g_BattleCurrentRow->conditionFlags & BATTLE_CONDITION_FLAG_ACTIVE_EFFECT7) {
        g_BattleTargetSlotEntry->activeEffectFlags7 = 0;
    }
    if (g_BattleCurrentRow->conditionFlags & BATTLE_CONDITION_FLAG_ACCESSORY_EFFECT7) {
        g_BattleTargetSlotEntry->accessoryEffectFlags7 = 0;
    }
    g_BattleCurWorkBlock->commandCode = 0x3A;
}
