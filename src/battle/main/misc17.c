#include "common.h"
#include "main/game.h"
#include "battle/actor.h"
#include "battle/battle_work.h"
#include "psyq/libgpu.h"
#include "battle/draw.h"

// Owned by include/system/menu.h, which this unit does not include.
#define MENU_ITEM_DESC_IMAGE_BUFFER_SIZE 0x618

// Bytes of one slot's text buffer: the size BattleAllocTextBuffer is asked for and the
// capacity SystemRenderStringEntry renders the string into. battle/main/misc3 names the
// same size for the same buffers.
#define BATTLE_TEXT_SLOT_BUFFER_SIZE 0x39

// The width of one digit glyph: the loop below steps the glyph's x by it, the glyph is drawn
// this wide, and its atlas x is the digit times it.
#define BATTLE_STATUS_DIGIT_WIDTH 8

// The cap BattleResolveSlotActionState holds a slot's exactKillCount at: when the next action
// would take the counter past it, the increment is undone.
#define BATTLE_EXACT_KILL_COUNT_MAX 65000

// The stat weights BattleRunCurrentActionRow adds a row's bonuses to: GameCharacter's
// statWeights has eight, of which the dressing room reads the first seven (main/game.h);
// battle/main/misc19 copies the same seven.

// The largest stat weight that loop adds to: a weight already at it is left alone.
#define BATTLE_STAT_WEIGHT_MAX 64999

// The row conditionKind BattleRollStripTargetEffects acts on: it zeroes the six effect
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

// The percent chance being hit stops the target acting on its own (BATTLE_EFFECT2_AUTO_COMMAND).
#define BATTLE_AUTO_COMMAND_CLEAR_CHANCE_PERCENT 70

// The damage-modifier bits of a slot's activeEffectFlags4|accessoryEffectFlags4: BattleComputeActionAmount
// raises or lowers the value the acting slot deals by a fifth or a tenth, and does the same to the
// value the target subtracts, so one bit means the same bonus or malus whichever side holds it.
// battle/main/misc18 names the same nibble as the 0x5 and 0xA pairs.
#define BATTLE_EFFECT_DAMAGE_BONUS_20 0x8
#define BATTLE_EFFECT_DAMAGE_BONUS_10 0x2
#define BATTLE_EFFECT_DAMAGE_MALUS_20 0x4
#define BATTLE_EFFECT_DAMAGE_MALUS_10 0x1

// The activeEffectFlags1 bit of a slot whose disabledCommands an action overrode: both functions below
// that put them back clear this bit and copy g_BattleSavedDisabledCommands over the word.
#define BATTLE_EFFECT1_ITEMS_ONLY 0x2

// The queued action ids one column's cells walk (queuedActionIds, which battle/main/misc11 declares as
// seven bytes at g_BattleCommandQueue + 0x2C4) and the entry that holds no action, which ends
// BattleDrawComboGauge's walk.
#define BATTLE_QUEUED_ACTION_COUNT 7
#define BATTLE_QUEUED_ACTION_NONE 0xFF

// Sprite work buffer (g_BattleDisplayState). battle_work.h's BattleWork names the same
// block but stops at 0xA8, so the flag bytes at 0xB0 and 0xB7 are declared here.
typedef struct {
    /* 0x000 */ u8 unk0[0x9C];
    /* 0x09C */ u8 spriteColumnPending;
    /* 0x09D */ u8 menuColumnPending;
    /* 0x09E */ u8 unk9E[0x7];
    /* 0x0A5 */ u8 spriteColumnPrimStart;
    /* 0x0A6 */ u8 menuColumnPrimStart;
    /* 0x0A7 */ u8 unkA7[0x9];
    /* 0x0B0 */ u8 slot0PrimFlags;
    /* 0x0B1 */ u8 unkB1[0x6];
    /* 0x0B7 */ u8 primState;
    /* 0x0B8 */ u8 unkB8[0x40];
    /* 0x0F8 */ s32 spriteColumnPackageCount;
    /* 0x0FC */ s32 menuColumnPackageCount;
} BattleSpriteWork;


extern u8 g_BattleActorCharIds[];
extern u16 g_BattleSavedDisabledCommands[];
extern BattleSpriteWork *g_BattleDisplayState;
extern u8 g_BattleCurSlotIndex;
extern BattleWorkBlock *g_BattleCurWorkBlock;
extern BattleGraphicsWork *g_BattleGraphicsWork;
extern s32 g_BattlePrimStartIndex[];
extern BattleDrawState g_BattleDrawState __asm__("g_BattleCurOT");


// One status row's rendered name image.
typedef struct {
    u_long *pImage;
} BattleTextImage;
extern BattleRow *g_BattleCurrentRow;
extern BattleTableEntry *g_BattleTargetSlotEntry;
extern BattleTableEntry g_BattleWorkBlock[];
extern s32 g_BattleSlotAmounts[];
extern u8 g_BattleSlotStates[];
extern u16 g_BattleRevivedSlotFlags;
extern BattleTableEntry *g_BattleActingSlot;
// g_BattleSlotMenuStatus[0].inGear, for code that steps a byte offset
extern u8 g_BattleSlotFlags[];
extern u8 g_BattleValueDigits[];
extern u16 g_SystemPalette1;
extern u16 g_SystemPalette2;
extern u8 g_BattleGearActionRows[];
extern u8 g_BattleCharacterActionRows[];
extern u8 g_BattleActionRowIconSprites[];
extern u8 g_BattleActionRowIconAltPalettes[];
extern u8 g_BattleActionRowIconUs[];
extern u8 g_BattleActionRowIconVs[];
extern u8 g_BattleSlotFlags[];
extern void *g_BattleSlotStringTable;
extern u8 g_BattleComboMenuSpriteIds[];  // 16 sprite ids, one per battle party column
extern s16 g_BattleComboSpriteXs[][2];
extern s16 g_BattleComboSpriteYs[][2];

void BattleReleaseEffectSlotIfChar4(); // called without a prototype
void BattleRestoreEtherRowTargets(u8, u8);
void BattleDrawAbilityTitle(u8, u8, s32);
void BattleParseNumberToDigits(u32);
void BattleSetPolyFT4RectH13(POLY_FT4 *, u16, u16, u8, u8, u8);
void BattleSetPolyFT4Rect(POLY_FT4 *, s16, s16, u8, u8, s16, s16);
s32 BattleGetEtherSuccessPercent(); // called without a prototype
void BattleDrawAbilityIcons(u8, u8, u8);
void BattleDrawAbilityDescription(u8, u8, u8);
void BattleDrawActionRowIcons(u8, u8);
void BattleDrawSlotCommandDescription(u8, u8);
s32 BattleDrawSpritePackage(s32, u8 *, s16, s16);
u16 BattleMaskHasStatusBit(u16, u8);
extern void *BattleAllocTextBuffer(s32);
extern u8 *GetStringEntry(u8 *, s32);
extern s32 SystemRenderStringEntry(u8 *, void *, s32, s32);
extern void BattleLoadImageAndSync(RECT *, u_long *);
extern u8 *g_BattleEntry3StringTable;
extern u8 g_BattleSlotGearIds[];
extern u8 g_BattleActingSlotIndex;
extern u8 g_BattleAmountThirdFlag;
extern s32 BattleRollHitResult(void);
extern s16 BattleComputeActionAttackValue(void);
extern s16 BattleComputeActionDefenseValue(void);
extern void BattleApplyElementAffinity(u16 *, u16 *, u8 *);
extern void BattleAllocPacketPrimitives(void);
extern void BattleLoadActionRowGraphics(void);
extern s32 GetStringEntryFromBank(s32, s32);
extern void *GetStringEntryFromBank34(s32);
extern u_long *GetStringEntryFromBank12(s32);
extern u_long *g_BattleDigitImageBuffers[];
void BattleBuildMenuColumnPackages(u8, u8 *);
extern u_long *g_BattleTextWorkspace;
extern void* bzero(u_char* pDst, int size);
extern u_int HeapFree(void* pMem);
extern u8 *g_BattleCommandQueue;
extern u8 g_BattleComboPickedCells[];
extern u16 g_BattleCommandBitMasks[];
extern u8 *g_BattleCurSlotState;
extern BattleSlotState *g_BattleActingSlotState;
extern u8 *g_BattleTargetAttackLevel;
extern u16 g_BattleActionSlotMask[]; // the array view keeps its address in a register across both guard reads, as retail does
extern void *g_BattleActionHandlers[];
extern u8 g_BattleActionRowResult; // cleared by BattleRunCurrentActionRow ahead of the row, and what it returns
extern u8 g_BattleOutOfAmmoFlag;
void BattleClearAllSlotStates(void);
void BattleRunGearActionRow(void);
void BattleSetEtherRowsTargetParty(u8);
void BattleAccumulateDamageTaken(void);
void BattleRollWeakenedEther(void);
void BattleRollCounterAttack(void);
void BattleApplyActorConditionTimer(void);
void BattleApplyScriptConditionTimer(void);
void BattleStoreLastActionInfo(void);
void BattleRollStripTargetEffects(void);
void BattleResolveSlotActionState(void);
extern void BattleBuildMenuColumnFrame(s32, s32, s32, s32, u8);
extern void BattleDrawCommandCellFrames(u8);
extern s32 BattleUpdateFrame(void);
extern void *GetStringEntryFromBank14(s32);
extern void *GetWeaponName(s32);
extern void BattleInitSlotGraphics(s32 slotIndex, s32 x, s32 y, s32 width, u16 height, u8 expand, u8 updateFrame);
extern void *GetStringEntryFromBank30(s32);
extern u8 g_BattleCharacterRowCosts[];
extern u8 g_BattleGearRowCosts[];

// The largest amount the current action may deal; the tail of BattleComputeActionAmount clamps to it.

// Number of action rows of one battle slot's status panel.
#define BATTLE_STATUS_ROW_COUNT 16

// The status entries one panel column holds: a status is column * this + row, it shares a column with
// the two entries that index / this puts together, and those two are what BattleDrawAbilityTitle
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
// BattleDrawAbilityIcons reads one actor's block of the character table and of the gear
// one, BattleDrawActionRowIcons the gear one, and BattleRunCurrentActionRow reaches the character
// table inside the work block at +0x1058 with the same stride. battle/main/misc19 names the pair.

// The bytes of one icon's entry in the row-icon tables: g_BattleActionRowIconAltPalettes/6A/6B are three byte views of
// the four-byte records BattleLoadActionRowGraphics fills, and the two icon drawers below index
// those and g_BattleActionRowIconSprites with the icon's id times this.
#define BATTLE_ACTION_ROW_ICON_STRIDE 4

// The sprite packages BattleBuildSpriteColumn8 draws down one column, each 8 pixels below the last.
#define BATTLE_SPRITE_COLUMN_PACKAGE_COUNT 8

// The pixels between those packages: each is drawn this far below the one before it.
#define BATTLE_SPRITE_COLUMN_ROW_STEP 8

// The battle columns g_BattleComboMenuSpriteIds holds a sprite id for, which BattleBuildMenuColumnPackages
// walks whole, and the entry in a column list that draws nothing.
#define BATTLE_SPRITE_COLUMN_COUNT 16
#define BATTLE_SPRITE_COLUMN_NONE 0xFF

// The sprite id of digit 0 in the set the status panel's two-digit value is drawn from:
// BattleDrawComboGauge asks for a digit's value plus this. battle/main/misc14 names
// its own set's base the same way.
#define BATTLE_STATUS_DIGIT_SPRITE_BASE 0x67

// The row's power is in twentieths: `power * amount / this` leaves the action's amount unchanged,
// and BattleComputeActionAmount forces exactly that rate on a row whose actionFlags has 0x400.

void BattleBuildAbilityMenu(u8 actorSlot) {
    RECT nameRect;
    RECT tensRect;
    RECT onesRect;
    RECT tileRect;
    RECT stripRect;
    RECT blankRect;
    BattleTextImage bufs[BATTLE_STATUS_ROW_COUNT];
    u8 learned[BATTLE_STATUS_ROW_COUNT];
    u8 costs[BATTLE_STATUS_ROW_COUNT];
    BattleTextImage *pEntry;
    u_long *pText;
    s32 bufOfs;
    u8 *pName;
    u8 digit;
    s32 i;
    s32 rowOff;
    s32 gearOff;
    s32 slotOff;
    u32 slot;

    BattleAllocPacketPrimitives();
    BattleLoadActionRowGraphics();
    BattleBuildMenuColumnFrame(0x20, 0x30, 0x98, 0x38, 0xC);
    g_BattleTextWorkspace = BattleAllocTextBuffer(0x39);
    bzero(g_BattleTextWorkspace, MENU_ITEM_DESC_IMAGE_BUFFER_SIZE);
    setRECT(&blankRect, 0x3C0, 0, 0x3C, 0xD);
    BattleLoadImageAndSync(&blankRect, g_BattleTextWorkspace);
    if (g_BattleSlotMenuStatus[actorSlot].inGear == 0) {
        i = 0;
        slot = actorSlot;
        slotOff = slot * 0x5F0;
        for (; i < BATTLE_STATUS_ROW_COUNT; i++) {
            if (BattleMaskHasStatusBit(
                    (u16)g_GameState.conditionRows[g_BattleActorCharIds[slot]].characterConditionMask,
                    i) != 0) {
                learned[i] = 1;
                rowOff = (i + BATTLE_STATUS_CHARACTER_ROW_FIRST) * 0x28 + slotOff;
                costs[i] = g_BattleCharacterRowCosts[rowOff];
            } else {
                learned[i] = 0;
                costs[i] = 0;
            }
        }
    } else {
        i = 0;
        slot = actorSlot;
        slotOff = slot * 0x690;
        for (; i < BATTLE_STATUS_ROW_COUNT; i++) {
            if (BattleMaskHasStatusBit(
                    (u16)g_GameState.conditionRows[g_BattleActorCharIds[slot]].gearConditionMask,
                    i) != 0) {
                learned[i] = 1;
                gearOff = (i + BATTLE_STATUS_GEAR_ROW_FIRST) * 0x28 + slotOff;
                costs[i] = g_BattleGearRowCosts[gearOff];
            } else {
                learned[i] = 0;
                costs[i] = 0;
            }
        }
    }
    for (i = 0; i < BATTLE_STATUS_ROW_COUNT; i++) {
        pText = BattleAllocTextBuffer(0x1B);
        bufOfs = i * sizeof(BattleTextImage);
        pEntry = (BattleTextImage *)((u8 *)bufs + bufOfs);
        pEntry->pImage = pText;
        bzero(pText, 0x30C);
        setRECT(&tileRect, 0x380 + (i % 2) * 0x1E, 0x100 + (i / 2) * 0x10, 0x1B, 0x10);
        BattleLoadImageAndSync(&tileRect, g_BattleTextWorkspace);
        if (learned[i] != 0) {
            if (g_BattleSlotMenuStatus[actorSlot].inGear == 0) {
                pName = GetStringEntryFromBank14(g_BattleWorkBlock[actorSlot].characterId * 0x10 + i);
            } else {
                pName = GetStringEntryFromBank30(g_BattleWorkBlock[actorSlot].gearId * 0x10 + i);
            }
            SystemRenderStringEntry(pName, pEntry->pImage, 0x1B, 0);
            setRECT(&nameRect, 0x380 + (i % 2) * 0x1E, 0x102 + (i / 2) * 0x10, 0x1E, 0xD);
            BattleLoadImageAndSync(&nameRect, bufs[i].pImage);
        }
        if (i % 2 == 0) {
            setRECT(&stripRect, 0x3C0, 0x100 + (i / 2) * 0x10, 0x1B, 0x10);
            BattleLoadImageAndSync(&stripRect, g_BattleTextWorkspace);
        }
        setRECT(&tensRect, 0x3C0 + (i % 2) * 0x10, 0x102 + (i / 2) * 0x10, 6, 0xD);
        digit = costs[i] / 10;
        if (digit != 0) {
            BattleLoadImageAndSync(&tensRect, g_BattleDigitImageBuffers[digit]);
        } else {
            BattleLoadImageAndSync(&tensRect, g_BattleTextWorkspace);
        }
        setRECT(&onesRect, 0x3C2 + (i % 2) * 0x10, 0x102 + (i / 2) * 0x10, 6, 0xD);
        if (learned[i] != 0) {
            BattleLoadImageAndSync(&onesRect, g_BattleDigitImageBuffers[costs[i] % 10]);
        } else {
            BattleLoadImageAndSync(&onesRect, g_BattleTextWorkspace);
        }
    }
    BattleDrawCommandCellFrames(actorSlot);
    for (i = 0; i < BATTLE_STATUS_ROW_COUNT; i++) {
        HeapFree(bufs[i].pImage);
    }
    HeapFree(g_BattleTextWorkspace);
    BattleUpdateFrame();
    g_BattleGraphicsWork->pPacketPrims->titleQuads[0].clut = g_SystemPalette1;
    g_BattleGraphicsWork->pPacketPrims->titleQuads[1].clut = g_SystemPalette1;
    g_BattleGraphicsWork->pPacketPrims->textPending = 1;
    g_BattleDisplayState->primState = 1;
}

void BattleBuildSpriteColumn8(s32 scrollY) {
    s32 i;
    s32 offset;

    g_BattleDisplayState->spriteColumnPackageCount = 0;
    for (i = 0; i < BATTLE_SPRITE_COLUMN_PACKAGE_COUNT; i++) {
        offset = i * BATTLE_SPRITE_COLUMN_ROW_STEP + 0x38;
        g_BattleDisplayState->spriteColumnPackageCount += BattleDrawSpritePackage(0x66,
            (u8 *)g_BattleGraphicsWork + 0xBA8 + g_BattleDisplayState->spriteColumnPackageCount * BATTLE_SPRITE_PACKAGE_SIZE, 0x20,
            (s16)(offset + scrollY));
    }
    g_BattleDisplayState->spriteColumnPrimStart = g_BattlePrimStartIndex[0];
    g_BattleDisplayState->spriteColumnPending = 1;
}
void BattleDrawAbilityTitle(u8 column, u8 row, s32 slot) {
    u32 entry;
    s32 digit;
    s32 i;
    u16 digitX;
    u8 u;
    u8 v;
    u32 line;

    entry = row * BATTLE_STATUS_COLUMN_ENTRY_COUNT + column;
    line = entry / BATTLE_STATUS_COLUMN_ENTRY_COUNT;
    u = (entry - line * BATTLE_STATUS_COLUMN_ENTRY_COUNT) * 0x78;
    v = line * 16;
    BattleSetPolyFT4Rect(
        &g_BattleGraphicsWork->pPacketPrims->titleQuads[g_BattlePrimStartIndex[0]],
        0x20, 0xA4, u, v, 0x60, 0x10);
    g_BattleGraphicsWork->pPacketPrims->digitCount = 0;
    if (g_BattleActorCharIds[(u8)slot] == 1) {
        BattleParseNumberToDigits(BattleGetEtherSuccessPercent((u8)slot, entry + BATTLE_STATUS_CHARACTER_ROW_FIRST));
        for (i = 0, digitX = 0x8C; i < BATTLE_STATUS_DIGIT_COUNT; digitX += BATTLE_STATUS_DIGIT_WIDTH) {
            digit = g_BattleValueDigits[i++];
            if (digit == BATTLE_VALUE_DIGIT_NONE) {
                continue;
            }
            BattleSetPolyFT4RectH13(
                &g_BattleGraphicsWork->pPacketPrims->digitQuads[g_BattleGraphicsWork->pPacketPrims->digitCount * 2 + g_BattlePrimStartIndex[0]],
                digitX, 0xA6, (digit * BATTLE_STATUS_DIGIT_WIDTH + 0x78) & 0xF8, 0, BATTLE_STATUS_DIGIT_WIDTH);
            g_BattleGraphicsWork->pPacketPrims->digitCount++;
        }
    }
}
void BattleDrawAbilityIcons(u8 slot, u8 column, u8 line) {
    u16 flags;
    s32 row;
    s32 col;
    s32 abilityRow;

    // The row index stays a named local and the slot term is summed inside the address: as
    // one expression cc1 puts the address addu's destination on the slot register, retail's
    // is on the row one.
    if (g_BattleSlotMenuStatus[slot].inGear == 0) {
        abilityRow = line * BATTLE_STATUS_COLUMN_ENTRY_COUNT + column + BATTLE_STATUS_CHARACTER_ROW_FIRST;
        flags = *(u16 *)(g_BattleCharacterActionRows + abilityRow * sizeof(BattleRow) + slot * BATTLE_ACTOR_ROW_STRIDE);
    } else {
        abilityRow = line * BATTLE_STATUS_COLUMN_ENTRY_COUNT + column + BATTLE_STATUS_GEAR_ROW_FIRST;
        flags = *(u16 *)(g_BattleGearActionRows + abilityRow * sizeof(BattleRow) + slot * BATTLE_GEAR_ROW_STRIDE);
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
    BattleSetPolyFT4RectH13(&g_BattleGraphicsWork->pPacketPrims->rowIconQuads[g_BattlePrimStartIndex[0]],
                           0xDA, 0xAA, g_BattleActionRowIconUs[row * BATTLE_ACTION_ROW_ICON_STRIDE], g_BattleActionRowIconVs[row * BATTLE_ACTION_ROW_ICON_STRIDE], g_BattleActionRowIconSprites[row * BATTLE_ACTION_ROW_ICON_STRIDE]);
    g_BattleGraphicsWork->pPacketPrims->rowIconQuads[g_BattlePrimStartIndex[0]].clut =
        g_BattleActionRowIconAltPalettes[row * BATTLE_ACTION_ROW_ICON_STRIDE] != 0 ? g_SystemPalette2 : g_SystemPalette1;
    BattleSetPolyFT4RectH13(&g_BattleGraphicsWork->pPacketPrims->targetIconQuads[g_BattlePrimStartIndex[0]],
                           0xFE, 0xAA, g_BattleActionRowIconUs[col * BATTLE_ACTION_ROW_ICON_STRIDE], g_BattleActionRowIconVs[col * BATTLE_ACTION_ROW_ICON_STRIDE], g_BattleActionRowIconSprites[col * BATTLE_ACTION_ROW_ICON_STRIDE]);
    g_BattleGraphicsWork->pPacketPrims->targetIconQuads[g_BattlePrimStartIndex[0]].clut =
        g_BattleActionRowIconAltPalettes[col * BATTLE_ACTION_ROW_ICON_STRIDE] != 0 ? g_SystemPalette2 : g_SystemPalette1;
}
void BattleDrawAbilityDescription(u8 slot, u8 column, u8 line) {
    RECT rect;
    u8 *pBuf;
    u16 stringId;
    s32 altEntry;
    s32 width1;
    s32 width2;

    if (g_BattleSlotMenuStatus[slot].inGear == 0) {
        stringId = g_BattleActorCharIds[slot] * 0x20 + (line * BATTLE_STATUS_COLUMN_ENTRY_COUNT + column) * BATTLE_STATUS_STRING_COUNT;
    } else {
        stringId = g_GameState.characters[g_BattleActorCharIds[slot]].gearId * 0x20 + (line * BATTLE_STATUS_COLUMN_ENTRY_COUNT + column) * BATTLE_STATUS_STRING_COUNT;
    }
    altEntry = 1;
    pBuf = (u8 *)BattleAllocTextBuffer(BATTLE_TEXT_SLOT_BUFFER_SIZE);
    bzero(pBuf, MENU_ITEM_DESC_IMAGE_BUFFER_SIZE);
    width1 = SystemRenderStringEntry(GetStringEntry(g_BattleSlotStringTable, stringId), pBuf, BATTLE_TEXT_SLOT_BUFFER_SIZE, 0);
    // load-bearing s32: cc1 keeps the HImode index's zero-extension only when the
    // OR's right operand is a register, not the constant 1.
    width2 = SystemRenderStringEntry(GetStringEntry(g_BattleSlotStringTable, stringId | altEntry), pBuf, BATTLE_TEXT_SLOT_BUFFER_SIZE, 1);
    rect.x = 0x3C0;
    rect.y = 0;
    rect.w = 0x3C;
    rect.h = 0xD;
    BattleLoadImageAndSync(&rect, pBuf);
    BattleSetPolyFT4RectH13(&g_BattleGraphicsWork->pPacketPrims->lineQuads[0][g_BattlePrimStartIndex[0]], 0x30, 0xB6, 0, 0, width1 & 0xFF);
    BattleSetPolyFT4RectH13(&g_BattleGraphicsWork->pPacketPrims->lineQuads[1][g_BattlePrimStartIndex[0]], 0x30, 0xC6, 0, 0, width2 & 0xFF);
    HeapFree(pBuf);
}
void BattleDrawAbilityDetailIfLearned(u8 slot, u8 column, u8 line) {
    u8 learned = 0;

    if (g_BattleSlotMenuStatus[slot].inGear == 0) {
        learned = BattleMaskHasStatusBit(
                  (u16)g_GameState.conditionRows[g_BattleActorCharIds[slot]].characterConditionMask,
                  column + line * BATTLE_STATUS_COLUMN_ENTRY_COUNT) != 0;
    } else if (BattleMaskHasStatusBit(
                   (u16)g_GameState.conditionRows[g_BattleActorCharIds[slot]].gearConditionMask,
                   column + line * BATTLE_STATUS_COLUMN_ENTRY_COUNT) != 0) {
        learned = 1;
    }
    if (learned != 0) {
        BattleDrawAbilityTitle(column, line, slot);
        BattleDrawAbilityIcons(slot, column, line);
        BattleDrawAbilityDescription(slot, column, line);
        g_BattleGraphicsWork->pPacketPrims->cellPrimStart = g_BattlePrimStartIndex[0];
        g_BattleGraphicsWork->pPacketPrims->cellPending = 1;
    } else {
        g_BattleGraphicsWork->pPacketPrims->cellPending = 0;
    }
}
void BattleDrawAbilityListText(s32 scrollY) {
    g_BattleGraphicsWork->pPacketPrims->textQuads[0][g_BattlePrimStartIndex[0]].clut = g_SystemPalette1;
    g_BattleGraphicsWork->pPacketPrims->textQuads[1][g_BattlePrimStartIndex[0]].clut = g_SystemPalette1;
    BattleSetPolyFT4Rect(&g_BattleGraphicsWork->pPacketPrims->textQuads[0][g_BattlePrimStartIndex[0]], 0x34, 0x34, 0, scrollY, 0x60, 0x60);
    BattleSetPolyFT4Rect(&g_BattleGraphicsWork->pPacketPrims->textQuads[1][g_BattlePrimStartIndex[0]], 0xB8, 0x34, 0x78, scrollY, 0x60, 0x60);
    BattleSetPolyFT4Rect(&g_BattleGraphicsWork->pPacketPrims->textQuads[2][g_BattlePrimStartIndex[0]], 0x9C, 0x34, 0, scrollY, 0x10, 0x60);
    BattleSetPolyFT4Rect(&g_BattleGraphicsWork->pPacketPrims->textQuads[3][g_BattlePrimStartIndex[0]], 0x120, 0x34, 0x40, scrollY, 0x10, 0x60);
    g_BattleGraphicsWork->pPacketPrims->textPrimStart = g_BattlePrimStartIndex[0];
}
void BattleDrawComboMenuText(void) {
    g_BattleGraphicsWork->pPacketPrims->textQuads[0][g_BattlePrimStartIndex[0]].clut = g_SystemPalette1;
    g_BattleGraphicsWork->pPacketPrims->textQuads[1][g_BattlePrimStartIndex[0]].clut = g_SystemPalette1;
    BattleSetPolyFT4Rect(&g_BattleGraphicsWork->pPacketPrims->textQuads[0][g_BattlePrimStartIndex[0]], 0x36, 0x62, 0, 0, 0x60, 0x40);
    BattleSetPolyFT4Rect(&g_BattleGraphicsWork->pPacketPrims->textQuads[1][g_BattlePrimStartIndex[0]], 0xC2, 0x62, 0x78, 0, 0x60, 0x40);
    BattleSetPolyFT4Rect(&g_BattleGraphicsWork->pPacketPrims->textQuads[2][g_BattlePrimStartIndex[0]], 0x96, 0x62, 0, 0, 0x10, 0x40);
    BattleSetPolyFT4Rect(&g_BattleGraphicsWork->pPacketPrims->textQuads[3][g_BattlePrimStartIndex[0]], 0x122, 0x62, 0x40, 0, 0x10, 0x40);
    g_BattleGraphicsWork->pPacketPrims->textPrimStart = g_BattlePrimStartIndex[0];
    g_BattleGraphicsWork->pPacketPrims->textPending = 1;
    g_BattleDisplayState->primState = 3;
}

void BattleBuildMenuColumnPackages(u8 slot, u8 *pIds) {
    s32 i;
    s32 column;
    u8 *pId;
    s16 (*pXs)[2];

    for (i = 0; i < 2; i++) {
        SetPolyG4((i + g_BattleGraphicsWork->pPacketPrims->gouraudQuads));
        (i + g_BattleGraphicsWork->pPacketPrims->gouraudQuads)->r0 = 0xFF;
        (i + g_BattleGraphicsWork->pPacketPrims->gouraudQuads)->g0 = 0;
        (i + g_BattleGraphicsWork->pPacketPrims->gouraudQuads)->b0 = 0;
        (i + g_BattleGraphicsWork->pPacketPrims->gouraudQuads)->r1 = 0xFF;
        (i + g_BattleGraphicsWork->pPacketPrims->gouraudQuads)->g1 = 0;
        (i + g_BattleGraphicsWork->pPacketPrims->gouraudQuads)->b1 = 0;
        (i + g_BattleGraphicsWork->pPacketPrims->gouraudQuads)->r2 = 0;
        (i + g_BattleGraphicsWork->pPacketPrims->gouraudQuads)->g2 = 0;
        (i + g_BattleGraphicsWork->pPacketPrims->gouraudQuads)->b2 = 0;
        (i + g_BattleGraphicsWork->pPacketPrims->gouraudQuads)->r3 = 0;
        (i + g_BattleGraphicsWork->pPacketPrims->gouraudQuads)->g3 = 0;
        (i + g_BattleGraphicsWork->pPacketPrims->gouraudQuads)->b3 = 0;
        (i + g_BattleGraphicsWork->pPacketPrims->gouraudQuads)->x0 = 0;
        (i + g_BattleGraphicsWork->pPacketPrims->gouraudQuads)->y0 = 0;
        (i + g_BattleGraphicsWork->pPacketPrims->gouraudQuads)->x1 = 0;
        (i + g_BattleGraphicsWork->pPacketPrims->gouraudQuads)->y1 = 0;
        (i + g_BattleGraphicsWork->pPacketPrims->gouraudQuads)->x2 = 0;
        (i + g_BattleGraphicsWork->pPacketPrims->gouraudQuads)->y2 = 0;
        (i + g_BattleGraphicsWork->pPacketPrims->gouraudQuads)->x3 = 0;
        (i + g_BattleGraphicsWork->pPacketPrims->gouraudQuads)->y3 = 0;
    }
    for (i = 0; i < 2; i++) {
        SetPolyF4((i + g_BattleGraphicsWork->pPacketPrims->flatQuads));
        (i + g_BattleGraphicsWork->pPacketPrims->flatQuads)->r0 = 0;
        (i + g_BattleGraphicsWork->pPacketPrims->flatQuads)->g0 = 0;
        (i + g_BattleGraphicsWork->pPacketPrims->flatQuads)->b0 = 0;
        (i + g_BattleGraphicsWork->pPacketPrims->flatQuads)->x0 = 0;
        (i + g_BattleGraphicsWork->pPacketPrims->flatQuads)->y0 = 0;
        (i + g_BattleGraphicsWork->pPacketPrims->flatQuads)->x1 = 0;
        (i + g_BattleGraphicsWork->pPacketPrims->flatQuads)->y1 = 0;
        (i + g_BattleGraphicsWork->pPacketPrims->flatQuads)->x2 = 0;
        (i + g_BattleGraphicsWork->pPacketPrims->flatQuads)->y2 = 0;
        (i + g_BattleGraphicsWork->pPacketPrims->flatQuads)->x3 = 0;
        (i + g_BattleGraphicsWork->pPacketPrims->flatQuads)->y3 = 0;
    }
    column = 0;
    pXs = g_BattleComboSpriteXs;
    g_BattleDisplayState->menuColumnPackageCount = 0;
    pId = pIds;
scanColumn:
    if (*pId++ != BATTLE_SPRITE_COLUMN_NONE) {
        g_BattleDisplayState->menuColumnPackageCount += BattleDrawSpritePackage(g_BattleComboMenuSpriteIds[column],
            (u8 *)g_BattleGraphicsWork + (g_BattleDisplayState->menuColumnPackageCount * BATTLE_SPRITE_PACKAGE_SIZE + 0x1E68),
            (*pXs)[0], g_BattleComboSpriteYs[column][0]);
    }
    column++;
    pXs++;
    if (column < BATTLE_SPRITE_COLUMN_COUNT) {
        goto scanColumn;
    }
    g_BattleDisplayState->menuColumnPrimStart = g_BattlePrimStartIndex[0];
    g_BattleDisplayState->menuColumnPending = 1;
}

void BattleBuildComboMenu(u8 slot, u8 *comboIds, u8 *comboCosts) {
    RECT glyphRect;
    RECT tensRect;
    RECT onesRect;
    RECT tileRect;
    RECT secondRect;
    RECT rect;
    u_long *bufs[8];
    u_long **pBuf;
    u_long *pText;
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
        pText = BattleAllocTextBuffer(0x1B);
        bufOfs = i * sizeof(u_long *);
        pBuf = (u_long **)((u8 *)bufs + bufOfs);
        *pBuf = pText;
        bzero(pText, 0x30C);
        setRECT(&tileRect, (i % 2) * 0x1E + 0x380, (i / 2) * 16 + 0x100, 0x1B, 0x10);
        BattleLoadImageAndSync(&tileRect, g_BattleTextWorkspace);
        if (i != 7) {
            if (comboIds[i] != 0xFF) {
                SystemRenderStringEntry(GetStringEntryFromBank(g_BattleActorCharIds[slot], comboIds[i]), *pBuf, 0x1B, 0);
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
            digit = comboCosts[i] / 10;
            if (digit != 0) {
                BattleLoadImageAndSync(&tensRect, g_BattleDigitImageBuffers[digit]);
            } else {
                BattleLoadImageAndSync(&tensRect, g_BattleTextWorkspace);
            }
            setRECT(&onesRect, (i % 2) * 16 + 0x3C2, (i / 2) * 16 + 0x102, 6, 0xD);
            if (comboIds[i] != 0xFF) {
                BattleLoadImageAndSync(&onesRect, g_BattleDigitImageBuffers[(u8)(comboCosts[i] % 10)]);
            } else {
                BattleLoadImageAndSync(&onesRect, g_BattleTextWorkspace);
            }
        } else {
            BattleLoadImageAndSync(&tensRect, g_BattleTextWorkspace);
            setRECT(&onesRect, (i % 2) * 16 + 0x3C2, (i / 2) * 16 + 0x102, 6, 0xD);
            BattleLoadImageAndSync(&onesRect, g_BattleTextWorkspace);
        }
    }
    BattleBuildMenuColumnPackages(slot, comboIds);
    for (i = 0; i < 8; i++) {
        pBuf = &bufs[i];
        HeapFree(*pBuf);
    }
    HeapFree(g_BattleTextWorkspace);
    BattleDrawComboMenuText();
}

void BattleDrawComboGauge(u8 slot, u8 remaining) {
    BattleGraphicsWork *pGraphics;
    u8 digits[2];
    s32 gaugeX;
    s32 iconX;
    s32 linkX;
    s32 i;
    s32 keyIndex;
    u8 tens;

    tens = remaining / 10;
    digits[0] = tens;
    digits[1] = remaining - tens * 10;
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
    linkX = 0x1A << 16;
    keyIndex = -1;
    iconX = 0x2A << 16;
drawSlotCell:
    if (((u8 *)g_BattleCommandQueue + i)[0x2C4] == BATTLE_QUEUED_ACTION_NONE) {
        goto cellsDone;
    }
    g_BattleDisplayState->spriteColumnPackageCount += BattleDrawSpritePackage(g_BattleComboPickedCells[keyIndex + 1] + 0x39,
        (u8 *)g_BattleGraphicsWork + 0xBA8 + g_BattleDisplayState->spriteColumnPackageCount * BATTLE_SPRITE_PACKAGE_SIZE, iconX >> 16,
        0x4A);
    if (i != 0) {
        g_BattleDisplayState->spriteColumnPackageCount += BattleDrawSpritePackage(0xA,
            (u8 *)g_BattleGraphicsWork + 0xBA8 + g_BattleDisplayState->spriteColumnPackageCount * BATTLE_SPRITE_PACKAGE_SIZE,
            linkX >> 16, 0x4A);
    }
    linkX += 0x20 << 16;
    iconX += 0x20 << 16;
    i++;
    keyIndex++;
    if (i < BATTLE_QUEUED_ACTION_COUNT) {
        goto drawSlotCell;
    }
cellsDone:
    g_BattleDisplayState->spriteColumnPrimStart = g_BattleDrawState.primStart;
    g_BattleDisplayState->spriteColumnPending = 1;
    gaugeX = remaining * 4 + 0x80;
    pGraphics = g_BattleGraphicsWork;
    setXY4(&pGraphics->pPacketPrims->gouraudQuads[g_BattleDrawState.primStart],
           0x80, 0x34,
           gaugeX, 0x34,
           0x80, 0x3C,
           gaugeX, 0x3C);
    setXY4(&pGraphics->pPacketPrims->flatQuads[g_BattleDrawState.primStart],
           gaugeX, 0x34,
           0xF0, 0x34,
           gaugeX, 0x3C,
           0xF0, 0x3C);
    pGraphics->pPacketPrims->numberPrimStart = g_BattleDrawState.primStart;
    g_BattleGraphicsWork->pPacketPrims->numberPending = 1;
}

void BattleDrawSlotCommandList(u8 slot, u8 *commandIds, u16 *costs) {
    RECT glyphRect;
    RECT onesRect;
    RECT tensRect;
    RECT tileRect;
    RECT secondRect;
    RECT rect;
    u_long *bufs[4];
    u_long **pBuf;
    u_long *pText;
    s32 bufOfs;
    u16 divisors[3];
    u8 started;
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
        pText = BattleAllocTextBuffer(0x1B);
        bufOfs = i * sizeof(u_long *);
        pBuf = (u_long **)((u8 *)bufs + bufOfs);
        *pBuf = pText;
        bzero(pText, 0x30C);
        setRECT(&tileRect, 0x380, i * 16 + 0x100, 0x1B, 0x10);
        BattleLoadImageAndSync(&tileRect, g_BattleTextWorkspace);
        if (commandIds[i] != 0xFF) {
            SystemRenderStringEntry(GetStringEntryFromBank34(g_BattleWorkBlock[slot].gearId * BATTLE_SLOT_COMMAND_COUNT + i),
                                    *pBuf, 0x1B, 0);
            setRECT(&glyphRect, 0x380, i * 16 + 0x102, 0x1E, 0xD);
            BattleLoadImageAndSync(&glyphRect, *pBuf);
        }
        setRECT(&secondRect, 0x3C0, i * 16 + 0x100, 0x1B, 0x10);
        BattleLoadImageAndSync(&secondRect, g_BattleTextWorkspace);
        started = 0;
        for (j = 0; j < 3; j++) {
            setRECT(&tensRect, 0x3C0 + j * 2, i * 16 + 0x102, 6, 0xD);
            digit = costs[i] / divisors[j];
            if (digit != 0 || started != 0) {
                BattleLoadImageAndSync(&tensRect, g_BattleDigitImageBuffers[digit]);
                costs[i] -= digit * divisors[j];
                started = 1;
            } else {
                BattleLoadImageAndSync(&tensRect, g_BattleTextWorkspace);
            }
        }
        setRECT(&onesRect, 0x3C6, i * 16 + 0x102, 6, 0xD);
        if (commandIds[i] != 0xFF) {
            BattleLoadImageAndSync(&onesRect, g_BattleDigitImageBuffers[(u16)(costs[i] % 10)]);
        } else {
            BattleLoadImageAndSync(&onesRect, g_BattleTextWorkspace);
        }
    }
    for (i = 0; i < 4; i++) {
        pBuf = &bufs[i];
        HeapFree(*pBuf);
    }
    HeapFree(g_BattleTextWorkspace);
    g_BattleGraphicsWork->pPacketPrims->textQuads[0][g_BattlePrimStartIndex[0]].clut = g_SystemPalette1;
    BattleSetPolyFT4Rect(&g_BattleGraphicsWork->pPacketPrims->textQuads[0][g_BattlePrimStartIndex[0]],
                         0x94, 0x54, 0, 0, 0x60, 0x40);
    BattleSetPolyFT4Rect(&g_BattleGraphicsWork->pPacketPrims->textQuads[2][g_BattlePrimStartIndex[0]],
                         0xFC, 0x54, 0, 0, 0x20, 0x40);
    g_BattleGraphicsWork->pPacketPrims->textPrimStart = g_BattlePrimStartIndex[0];
    g_BattleGraphicsWork->pPacketPrims->textPending = 1;
    g_BattleDisplayState->primState = 4;
}

void BattleDrawActionRowIcons(u8 slot, u8 command) {
    u16 flags;
    s32 row;
    s32 col;
    u32 rowOffset;
    u32 gearOff;

    BattleSetPolyFT4Rect(&g_BattleGraphicsWork->pPacketPrims->titleQuads[g_BattlePrimStartIndex[0]],
                         0x7C, 0xA4, 0, (u8)(command * 0x10), 0x60, 0x10);
    rowOffset = (command + BATTLE_ACTION_ROW_FIRST) * sizeof(BattleRow) + slot * BATTLE_GEAR_ROW_STRIDE;
    flags = *(u16 *)(g_BattleGearActionRows + rowOffset);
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
    BattleSetPolyFT4RectH13(&g_BattleGraphicsWork->pPacketPrims->rowIconQuads[g_BattlePrimStartIndex[0]],
                            0x24, 0xA6, g_BattleActionRowIconUs[row * BATTLE_ACTION_ROW_ICON_STRIDE],
                            g_BattleActionRowIconVs[row * BATTLE_ACTION_ROW_ICON_STRIDE], g_BattleActionRowIconSprites[row * BATTLE_ACTION_ROW_ICON_STRIDE]);
    g_BattleGraphicsWork->pPacketPrims->rowIconQuads[g_BattlePrimStartIndex[0]].clut =
        g_BattleActionRowIconAltPalettes[row * BATTLE_ACTION_ROW_ICON_STRIDE] != 0 ? g_SystemPalette2 : g_SystemPalette1;
    BattleSetPolyFT4RectH13(&g_BattleGraphicsWork->pPacketPrims->targetIconQuads[g_BattlePrimStartIndex[0]],
                            0x48, 0xA6, g_BattleActionRowIconUs[col * BATTLE_ACTION_ROW_ICON_STRIDE],
                            g_BattleActionRowIconVs[col * BATTLE_ACTION_ROW_ICON_STRIDE], g_BattleActionRowIconSprites[col * BATTLE_ACTION_ROW_ICON_STRIDE]);
    g_BattleGraphicsWork->pPacketPrims->targetIconQuads[g_BattlePrimStartIndex[0]].clut =
        g_BattleActionRowIconAltPalettes[col * BATTLE_ACTION_ROW_ICON_STRIDE] != 0 ? g_SystemPalette2 : g_SystemPalette1;
}
void BattleDrawSlotCommandDescription(u8 slot, u8 command) {
    RECT rect;
    u8 *pBuf;
    u16 stringId;
    s32 altEntry;
    s32 width1;
    s32 width2;

    stringId = (g_BattleSlotGearIds[slot * sizeof(BattleTableEntry)] * BATTLE_SLOT_COMMAND_COUNT + command) * BATTLE_STATUS_STRING_COUNT;
    altEntry = 1;
    pBuf = (u8 *)BattleAllocTextBuffer(BATTLE_TEXT_SLOT_BUFFER_SIZE);
    bzero(pBuf, MENU_ITEM_DESC_IMAGE_BUFFER_SIZE);
    width1 = SystemRenderStringEntry(GetStringEntry(g_BattleEntry3StringTable, stringId), pBuf, BATTLE_TEXT_SLOT_BUFFER_SIZE, 0);
    // load-bearing s32, as in BattleDrawAbilityDescription: cc1 keeps the HImode index's
    // zero-extension only when the OR's right operand is a register.
    width2 = SystemRenderStringEntry(GetStringEntry(g_BattleEntry3StringTable, stringId | altEntry), pBuf, BATTLE_TEXT_SLOT_BUFFER_SIZE, 1);
    rect.x = 0x3C0;
    rect.y = 0;
    rect.w = 0x3C;
    rect.h = 0xD;
    BattleLoadImageAndSync(&rect, pBuf);
    BattleSetPolyFT4RectH13(&g_BattleGraphicsWork->pPacketPrims->lineQuads[0][g_BattlePrimStartIndex[0]], 0x88, 0xB6, 0, 0, width1 & 0xFF);
    BattleSetPolyFT4RectH13(&g_BattleGraphicsWork->pPacketPrims->lineQuads[1][g_BattlePrimStartIndex[0]], 0x88, 0xC6, 0, 0, width2 & 0xFF);
    HeapFree(pBuf);
}
// objdiff stays at 99.87 because retail names the per-slot row table g_BattleSlotDisabledCommands where
// this body reaches the same word as g_BattleWorkBlock[slot].disabledCommands (reloc addend only).
void BattleDrawSlotCommandDetail(u8 slot, u8 command) {
    u16 sealMasks[BATTLE_SLOT_COMMAND_COUNT];

    sealMasks[0] = g_BattleCommandBitMasks[13];
    sealMasks[1] = g_BattleCommandBitMasks[14];
    sealMasks[2] = g_BattleCommandBitMasks[15];
    sealMasks[3] = g_BattleCommandBitMasks[3];
    if (BattleMaskHasStatusBit((u16)g_GameState.conditionRows[g_BattleActorCharIds[slot]].statusFlags,
                           command)) {
        if ((g_BattleWorkBlock[slot].disabledCommands & sealMasks[command]) == 0) {
            BattleDrawActionRowIcons(slot, command);
            BattleDrawSlotCommandDescription(slot, command);
            g_BattleGraphicsWork->pPacketPrims->cellPrimStart = g_BattlePrimStartIndex[0];
            g_BattleGraphicsWork->pPacketPrims->cellPending = 1;
        } else {
            g_BattleGraphicsWork->pPacketPrims->cellPending = 0;
        }
    } else {
        g_BattleGraphicsWork->pPacketPrims->cellPending = 0;
    }
}

void BattleOpenAmmoWindow(u8 slot) {
    RECT nameRect;
    RECT tensRect;
    RECT digitRect;
    RECT tileRect;
    RECT stripRect;
    RECT unusedRect;
    void *bufs[2];
    void **pBuf;
    s32 bufOfs;
    void *pText;
    u16 places[2];
    u8 weaponIds[2];
    u16 counts[2];
    s32 i;
    s32 j;
    u8 digit;
    u8 started;

    if (g_BattleActorCharIds[slot] == 4 && g_BattleDisplayState->primState == 0) {
        places[0] = 100;
        places[1] = 10;
        if (g_BattleSlotMenuStatus[slot].inGear == 0) {
            weaponIds[0] = g_GameState.characters[g_BattleActorCharIds[slot]].extraWeaponIds[0];
            weaponIds[1] = g_GameState.characters[g_BattleActorCharIds[slot]].extraWeaponIds[3];
            counts[0] = ((u8 *)&g_GameState)[0x2286 + weaponIds[0]];
            counts[1] = ((u8 *)&g_GameState)[0x2286 + weaponIds[1]];
        } else {
            weaponIds[0] = g_GameState.gears[g_GameState.characters[g_BattleActorCharIds[slot]].gearId]
                               .extraWeaponIds[0];
            weaponIds[1] = g_GameState.gears[g_GameState.characters[g_BattleActorCharIds[slot]].gearId]
                               .extraWeaponIds[3];
            counts[0] = ((u8 *)&g_GameState.unk22B6)[weaponIds[0]];
            counts[1] = ((u8 *)&g_GameState.unk22B6)[weaponIds[1]];
        }
        BattleAllocPacketPrimitives();
        BattleLoadActionRowGraphics();
        g_BattleTextWorkspace = BattleAllocTextBuffer(0x39);
        bzero(g_BattleTextWorkspace, MENU_ITEM_DESC_IMAGE_BUFFER_SIZE);
        for (i = 0; i < 2; i++) {
            pText = BattleAllocTextBuffer(0x1B);
            bufOfs = i * sizeof(void *);
            pBuf = (void **)((u8 *)bufs + bufOfs);
            *pBuf = pText;
            bzero(pText, 0x30C);
            tileRect.x = 0x380;
tileRect.y = 0x100 + i * 0x10;
tileRect.w = 0x1B;
tileRect.h = 0x10;
            BattleLoadImageAndSync(&tileRect, g_BattleTextWorkspace);
            started = 0;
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
                if (digit != 0 || started != 0) {
                    BattleLoadImageAndSync(&digitRect, g_BattleDigitImageBuffers[digit]);
                    counts[i] -= digit * places[j];
                    started = 1;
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
        g_BattleGraphicsWork->pPacketPrims->textQuads[0][g_BattlePrimStartIndex[0]].clut = g_SystemPalette1;
        BattleSetPolyFT4Rect(&g_BattleGraphicsWork->pPacketPrims->textQuads[0][g_BattlePrimStartIndex[0]],
                             0xA0, 0xAC, 0, 0, 0x60, 0x20);
        BattleSetPolyFT4Rect(&g_BattleGraphicsWork->pPacketPrims->textQuads[2][g_BattlePrimStartIndex[0]],
                             0x104, 0xAC, 0, 0, 0x18, 0x20);
        g_BattleGraphicsWork->pPacketPrims->textPrimStart = g_BattlePrimStartIndex[0];
        g_BattleGraphicsWork->pPacketPrims->textPending = 1;
        BattleInitSlotGraphics(0, 0x98, 0xA8, 0x8C, 0x28, 0, 1);
        g_BattleDisplayState->primState = 5;
        ((u8 *)g_BattleDisplayState)[0x8E] = 1;
    }
}

void BattleCloseAmmoWindow(u8 slot, u8 releaseEffect) {
    if (g_BattleActorCharIds[slot] == 4) {
        g_BattleDisplayState->primState = 0;
        g_BattleDisplayState->slot0PrimFlags = 0;
        if (releaseEffect != 0) {
            BattleReleaseEffectSlotIfChar4();
        }
    }
}
u8 BattleRunCurrentActionRow(void) {
    BattleTableEntry *pSlot;
    u16 flags;
    u32 mask;
    GameCharacterSlot *pWeaponSlots;
    GameCharacterSlot *pWeaponSlot;
    s32 weaponSlot;
    BattleRow *pRow;
    u8 i;

    BattleClearAllSlotStates();
    g_BattleActionRowResult = 0;
    g_BattleOutOfAmmoFlag = 0;
    g_BattleActingSlotIndex = g_BattleCurWorkBlock->actorIndex;
    g_BattleActingSlot = &g_BattleCurWorkBlock->slots[g_BattleActingSlotIndex];
    g_BattleActingSlotState = &g_BattleActingSlot->state;
    if (g_BattleCurWorkBlock->slots[g_BattleCurWorkBlock->actorIndex].state.flags & BATTLE_SLOT_GEAR_STATUS_FLAG) {
        BattleRunGearActionRow();
        BattleSetEtherRowsTargetParty(g_BattleActingSlotIndex);
        return;
    }
    if (g_BattleActingSlotIndex < MAX_PARTY_MEMBERS) {
        g_BattleCurrentRow = (BattleRow *)((u8 *)g_BattleCurWorkBlock +
                                          (g_BattleActingSlotIndex * BATTLE_ACTOR_ROW_STRIDE + 0x1058) +
                                          g_BattleCurWorkBlock->rowIndex * sizeof(BattleRow));
    } else {
        g_BattleCurrentRow = (BattleRow *)((u8 *)g_BattleCurWorkBlock +
                                          (g_BattleCurWorkBlock->rowIndex * sizeof(BattleRow) + 0x35D8));
    }
    BattleRestoreEtherRowTargets(g_BattleActingSlotIndex, 1);
    pRow = g_BattleCurrentRow;
    if (pRow->actionFlags & 0x10) {
        BattleRunGearActionRow();
        BattleSetEtherRowsTargetParty(g_BattleActingSlotIndex);
        BattleAccumulateDamageTaken();
        return;
    }
    g_BattleAmountThirdFlag = 0;
    if (g_BattleCurrentRow->actionFlags & BATTLE_ROW_FLAG_ETHER_ACTION) {
        if (g_BattleActingSlot->characterId == 1) {
            BattleRollWeakenedEther();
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
            g_BattleTargetAttackLevel = &pSlot->state.attackLevel;
            if (g_BattleCurSlotIndex < MAX_PARTY_MEMBERS) {
                BattleRollCounterAttack();
            }
            ((void (*)(void))g_BattleActionHandlers[g_BattleCurrentRow->opcode])();
            BattleResolveSlotActionState();
            if (g_BattleCurWorkBlock->slotStates[g_BattleCurSlotIndex] == 0) {
                flags = g_BattleCurrentRow->actionFlags;
                if (flags & BATTLE_ROW_FLAG_ACTOR_CONDITION_TIMER) {
                    BattleApplyActorConditionTimer();
                } else if (flags & BATTLE_ROW_FLAG_SCRIPT_CONDITION_TIMER) {
                    BattleApplyScriptConditionTimer();
                } else if (flags & BATTLE_ROW_FLAG_CLEAR_STATUS_WORDS) {
                    BattleRollStripTargetEffects();
                }
            }
            if (g_BattleCurrentRow->actionFlags & 1) {
                g_BattleCurWorkBlock->actionParam = g_BattleCurrentRow->actionParam;
            } else {
                g_BattleCurWorkBlock->actionParam = g_BattleCurWorkBlock->rowIndex;
            }
        }
        g_BattleCurSlotIndex++;
        mask <<= 1;
    }
    BattleStoreLastActionInfo();
    BattleSetEtherRowsTargetParty(g_BattleActingSlotIndex);
    if (g_BattleActingSlot->characterId == 4 && g_BattleOutOfAmmoFlag == 0) {
        BattleSpendAmmo();
    }
    if (g_BattleActingSlotIndex < MAX_PARTY_MEMBERS &&
        g_BattleCurWorkBlock->rowIndex < BATTLE_STAT_WEIGHT_COUNT) {
        if (g_BattleActingSlot->statWeights[g_BattleCurWorkBlock->rowIndex] <= BATTLE_STAT_WEIGHT_MAX) {
            g_BattleActingSlot->statWeights[g_BattleCurWorkBlock->rowIndex] +=
                g_BattleActingSlot->statWeightBonus + g_BattleActingSlot->accessoryEffectFlags10;
        }
    }
    BattleAccumulateDamageTaken();
    return g_BattleActionRowResult;
}

void BattleResolveSlotActionState(void) {
    u32 amount;
    u32 sum;
    u16 exactKillCount;
    u16 effectFlags2;
    s32 halveChance;
    u8 state;
    u8 i;

    if (g_BattleCurWorkBlock->slotStates[g_BattleCurSlotIndex] == 0) {
        if (g_BattleCurWorkBlock->slotAmounts[g_BattleCurSlotIndex] ==
            g_BattleTargetSlotEntry->hp) {
            if (g_BattleActingSlotIndex < MAX_PARTY_MEMBERS) {
                exactKillCount = g_BattleActingSlot->exactKillCount + 1;
                g_BattleActingSlot->exactKillCount = exactKillCount;
                if (exactKillCount > BATTLE_EXACT_KILL_COUNT_MAX) {
                    g_BattleActingSlot->exactKillCount = exactKillCount - 1;
                }
            }
        }
        effectFlags2 = g_BattleTargetSlotEntry->activeEffectFlags2;
        g_BattleTargetSlotEntry->activeEffectFlags2 = effectFlags2 & 0xEFFF;
        if (effectFlags2 & BATTLE_EFFECT2_AUTO_COMMAND) {
            if (rand() % BATTLE_PERCENT_ROLL_RANGE < BATTLE_AUTO_COMMAND_CLEAR_CHANCE_PERCENT) {
                g_BattleTargetSlotEntry->activeEffectFlags2 &= ~BATTLE_EFFECT2_AUTO_COMMAND;
            }
        }
        if (g_BattleCurrentRow->actionFlags & BATTLE_ROW_FLAG_ETHER_ACTION) {
            if (g_BattleTargetSlotEntry->affinityFlags & 0x4000) {
                g_BattleCurWorkBlock->slotStates[g_BattleCurSlotIndex] = 2;
            }
            if (g_BattleTargetSlotEntry->affinityFlags & 0x2000) {
                if ((g_BattleCurrentRow->element & 0xF) == 0) {
                    g_BattleCurWorkBlock->slotStates[g_BattleCurSlotIndex] = 2;
                }
            }
        }
        if (g_BattleTargetSlotEntry->accessoryEffectFlags5 & BATTLE_ACCESSORY_AMOUNT_HALVE_FLAG) {
            halveChance = BATTLE_AMOUNT_HALVE_CHANCE_PERCENT;
            if (g_BattleTargetSlotEntry->characterId == 0) {
                halveChance = BATTLE_AMOUNT_HALVE_CHANCE_PERCENT_CHARACTER_0;
            }
            if (rand() % BATTLE_PERCENT_ROLL_RANGE < halveChance) {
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
            g_BattleCurWorkBlock->slotStates[g_BattleActingSlotIndex] = 0;
            g_BattleCurWorkBlock->slotAmounts[g_BattleActingSlotIndex] =
                g_BattleCurWorkBlock->slotAmounts[g_BattleCurSlotIndex];
        }
        if (g_BattleActingSlotIndex < MAX_PARTY_MEMBERS &&
            g_BattleActingSlotIndex != g_BattleCurSlotIndex) {
            if (g_BattleCurWorkBlock->slots[g_BattleCurSlotIndex].activeEffectFlags1 &
                BATTLE_EFFECT1_ITEMS_ONLY) {
                g_BattleCurWorkBlock->slots[g_BattleCurSlotIndex].activeEffectFlags1 &=
                    ~BATTLE_EFFECT1_ITEMS_ONLY;
                g_BattleCurWorkBlock->slots[g_BattleCurSlotIndex].disabledCommands =
                    g_BattleSavedDisabledCommands[g_BattleCurSlotIndex];
            }
        }
        if (g_BattleTargetSlotEntry->characterId == 3) {
            if ((u32)g_BattleSlotAmounts[g_BattleCurSlotIndex] >= g_BattleTargetSlotEntry->hp) {
                for (i = MAX_PARTY_MEMBERS; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
                    g_BattleWorkBlock[i].activeEffectFlags2 &= ~0x20;
                }
            }
        }
    }
    if (g_BattleTargetSlotEntry->affinityFlags & 0x8000) {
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
void BattleAccumulateDamageTaken(void) {
    BattleWorkBlock *pWork = g_BattleCurWorkBlock;
    u8 slot;

    for (slot = 0; slot < sizeof(pWork->slots) / sizeof(pWork->slots[0]); slot++) {
        if (pWork->slotStates[slot] != 0) {
            continue;
        }
        if (pWork->slots[slot].state.flags & BATTLE_SLOT_GEAR_STATUS_FLAG) {
            pWork->gearDamageTaken[slot] += pWork->slotAmounts[g_BattleCurSlotIndex];
        } else {
            pWork->characterDamageTaken[slot] += pWork->slotAmounts[g_BattleCurSlotIndex];
        }
    }
}
void BattleEndItemsOnlyIfNoOtherActive(void) {
    u8 i;
    u8 downCount;
    u8 itemsOnlyCount;

    downCount = 0;
    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (g_BattleCurWorkBlock->slots[i].activeEffectFlags1 & 0xC000) {
            downCount++;
        }
    }
    itemsOnlyCount = 0;
    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (g_BattleCurWorkBlock->slots[i].activeEffectFlags1 & BATTLE_EFFECT1_ITEMS_ONLY) {
            itemsOnlyCount++;
        }
    }
    if (downCount == 1 && itemsOnlyCount == 2) {
        for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
            if (g_BattleCurWorkBlock->slots[i].activeEffectFlags1 & BATTLE_EFFECT1_ITEMS_ONLY) {
                g_BattleCurWorkBlock->slots[i].activeEffectFlags1 &= ~BATTLE_EFFECT1_ITEMS_ONLY;
                g_BattleCurWorkBlock->slots[i].disabledCommands = g_BattleSavedDisabledCommands[i];
            }
        }
    }
    if (downCount == 2 && itemsOnlyCount == 1) {
        for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
            if (g_BattleCurWorkBlock->slots[i].activeEffectFlags1 & BATTLE_EFFECT1_ITEMS_ONLY) {
                g_BattleCurWorkBlock->slots[i].activeEffectFlags1 &= ~BATTLE_EFFECT1_ITEMS_ONLY;
                g_BattleCurWorkBlock->slots[i].disabledCommands = g_BattleSavedDisabledCommands[i];
            }
        }
    }
}
// Damage on foot: (4 * attack - 3 * defense) * power / 20, or (5 * ether - 4 * etherDefense) * power / 20
// for an ether row, then a random extra of up to a tenth; a guarded hit does half and a weakened ether a
// third. Effects first move attack and defense by a fifth, a tenth or a quarter each.
void BattleComputeActionAmount(void) {
    BattleTableEntry *pAtk;
    BattleTableEntry *pDef;
    u16 atkValue;
    u16 defValue;
    s8 hitResult;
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
    hitResult = BattleRollHitResult();
    atkValue = BattleComputeActionAttackValue();
    defValue = BattleComputeActionDefenseValue();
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
            g_BattleSlotStates[g_BattleActingSlotIndex] = 3;
            g_BattleSlotAmounts[g_BattleActingSlotIndex] = (u16)(g_BattleActingSlot->maxMp / 10) * 2;
        }
        if ((g_BattleActingSlot->activeEffectFlags7 | g_BattleActingSlot->accessoryEffectFlags7) & 0x1000) {
            g_BattleSlotStates[g_BattleActingSlotIndex] = 2;
            g_BattleSlotAmounts[g_BattleActingSlotIndex] = (u16)(g_BattleActingSlot->maxHp / 10) * 2;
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
    BattleApplyElementAffinity(&atkValue, &defValue, &hitResult);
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
    switch (hitResult) {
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
// 99.88 in objdiff for the reloc only: retail names g_BattleSlotStateFlags, this body
// g_BattleWorkBlock[slot].state.flags (same word).
void BattleComputeEtherHealAmount(void) {
    BattleTableEntry *pAtk = g_BattleActingSlot;
    BattleRow *pRow = g_BattleCurrentRow;
    BattleTableEntry *pDef;
    s16 amount;
    u16 effectFlags;

    amount = pAtk->ether * pRow->power;
    if (pAtk->accessoryEffectFlags4 & BATTLE_ACCESSORY4_DOUBLE_ETHER) {
        amount *= 2;
    }
    pDef = g_BattleTargetSlotEntry;
    effectFlags = pDef->activeEffectFlags7 | pDef->accessoryEffectFlags7;
    if (effectFlags & 0x100) {
        amount = 7 * amount / 10;
    }
    if (effectFlags & 0x200) {
        amount = 13 * amount / 10;
    }
    if (g_BattleWorkBlock[g_BattleCurSlotIndex].state.flags & BATTLE_SLOT_GEAR_STATUS_FLAG) {
        amount = 0;
    }
    g_BattleCurWorkBlock->slotStates[g_BattleCurSlotIndex] = 2;
    g_BattleCurWorkBlock->slotAmounts[g_BattleCurSlotIndex] = amount;
}
// 99.84 in objdiff for the reloc only: retail names g_BattleSlotAmounts[t], this body
// `g_BattleSlotAmounts + slot` (same address).
void BattleComputeReviveAmount(void) {
    s32 slot;
    BattleTableEntry *pTarget;
    s32 *pAmount;
    s32 maxHp;

    if (g_BattleWorkBlock[g_BattleCurSlotIndex].characterId == 2) {
        BattleRestoreEtherRowTargets(g_BattleCurSlotIndex, 1);
    }
    slot = g_BattleCurSlotIndex;
    g_BattleTargetSlotEntry->activeEffectFlags1 = 0;
    g_BattleTargetSlotEntry->activeEffectFlags2 = 0;
    g_BattleTargetSlotEntry->activeEffectFlags3 = 0;
    g_BattleTargetSlotEntry->activeEffectFlags4 = 0;
    g_BattleTargetSlotEntry->activeEffectFlags7 = 0;
    g_BattleSlotStates[slot] = 2;
    pTarget = g_BattleTargetSlotEntry;
    maxHp = pTarget->maxHp * g_BattleCurrentRow->power;
    if (g_BattleCurSlotIndex) { // empty: makes gcc share this load with the one below ($v1, not $a1)
    }
    slot = g_BattleCurSlotIndex;
    // A pointer, not g_BattleSlotAmounts[slot]: the indexed form schedules `1 << slot` into the
    // load's delay slot, which drops retail's nop (4 bytes short).
    pAmount = g_BattleSlotAmounts + slot;
    *pAmount = maxHp / 10;
    g_BattleRevivedSlotFlags |= 1 << slot;
}
void BattleRollStripTargetEffects(void) {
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
    g_BattleCurWorkBlock->messageStringId = 0x3A;
}
