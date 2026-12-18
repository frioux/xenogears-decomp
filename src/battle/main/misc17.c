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
extern u8 g_BattleSlotBank14TextRows[];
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

// The bytes one drawn package occupies in the display state's package block: the block's
// package counter times this is where the next package is drawn.
#define BATTLE_SPRITE_PACKAGE_SIZE 80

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


/* PARKED 98.33% at retail's EXACT 1440 bytes / 360 insns under this unit's gcc 2.6.0
   (XenoBattle260), 6 differing lines in ONE group. ROUND 567 closed the other group (the HeapFree
   loop base) with a permuter find: `HeapFree((pBufs = bufs)[i]);` plus a `void **pBufs;` local emits
   retail's `addiu s0,sp,72 / lw a0,0(s0)`, where `HeapFree(bufs[i])` folds the array base into
   `addiu s0,sp,24 / lw a0,48(s0)`. What is left is one pass-order flip at three sites: the loop
   accumulator inits `li s3,0x370` and `li s3,0x348` (the two scan arms) and `move s2,zero` (the third
   loop's `bufOff = 0`) are emitted BEFORE the hoisted base addresses (`addiu s2,sp,152`,
   `addiu s0,sp,136`) and before the `arg0 * 0x170` product, where retail emits all three AFTER.
   Two permuter runs from this body (8 min / 2982 iters, then 5 min / 1861 iters) returned nothing
   past base=180, so it is not a pseudo to invent; a lane needs a new mechanism, not a re-brief.
   Round 566 below closed both of the two insns this note used to blame; its history is kept.
   ROUND 566, what got the insns and the saved set back (all ported into the body below):
   - `pTextRow = &g_BattleSlotBank14TextRows[arg0 * 0x170]; ... *pTextRow * 0x10 + i` inside the third
     loop's then-arm (the round-506 address-of-slot lever) kills loop.c's hoist of that base out of
     the loop: 94.05 -> 95.29%, 1448 -> 1444 bytes. The address must be taken into a local ON THE LINE
     BEFORE its deref; naming the index instead costs $s7 (89.48).
   - the SAME trick on the ones upload (`pOnesRect = &onesRect;` then pass pOnesRect) kills the second
     hoist, which had taken $s6 for the frame address `sp+40`: 361 -> 359 insns / 1436 bytes, but that
     body is one insn SHORT of retail (retail really does save a 7th callee-saved register). ROUND 565
     removed that local again: with change 3 below in place the position costs nothing, and the body is
     back at retail's 360 insns / 1440 bytes.
   - the 7th register is the masked slot: `u32 slotId;` assigned `slotId = arg0;` as the first
     statement of EACH scan arm and used for that arm's slotOff product and for
     `g_BattleActorCharIds[slotId]` reproduces retail's `move s4,a0` preheader copy, its `andi 0xff`
     only at the flags test, in the third loop's preheader and at the tail, and the whole 7-register
     map (masked slot $s4, slotOff $s5, arg0 $s6) - 360 insns / 1440 bytes, retail's exact size.
     It must NOT be a function-wide local: `u32 slot = arg0;` for every masked site is 91.86 / 1424 /
     356 insns, because one register for the zero-extended slot deletes three of retail's masks.
   What still differs (54 lines): in the ELSE arm gcc folds the row base into the slot base
   (`addiu s3,s5,840`, then `addu at,at,s3`) where retail keeps `li s3,0x348` plus a per-iteration
   `addu v0,s3,s5`; that is one insn shorter and is paid back by `addiu a2,sp,40` + `move a0,a2` at the
   ones upload where retail has a bare `addiu a0,sp,40` in the jal slot. Everything else is reorg:
   the `lui a0,0xcccc` / `addiu a0,sp,32` slot placement, `move s1,zero` vs `li s3,0x370` order, and
   `addiu s3,s3,40` vs `addiu s0,s0,1` in the loop latch. Declaration order of slotId among
   slotOff/rowOff/off/sumOff is byte-identical.
   The two insns the previous note blamed, for the record, were the same callee-saved register:
   1. gcc hoists `&g_BattleSlotBank14TextRows[arg0 * 0x170]` into $s6 in the third loop's preheader
      (lui/addiu/addu there, `lbu a0,0(s6)` in the body) where retail re-forms it per iteration
      through $at (`lui $at,%hi(g_BattleSlotBank14TextRows) / addu $at,at,s4 / lbu a0,%lo(at)`). That is +1 insn
      and it burns the register retail keeps the masked slot in, which is
   2. the per-iteration `andi v0,s5,0xff` in both row scans, where retail has `move s4,a0` in the
      arm preheader and `addu at,at,s4` in the body. Kill the hoist and the rest should collapse;
      leaving the index of that load in a named local fixes the address form but costs $s7 (89.48).
   Round 524 measured these as BYTE-IDENTICAL to this body, so they are dead axes, not untried:
   - `s32 arg0` with `(u8)arg0` at every site - so gcc 2.6.0 masks a u8 parameter at each use and
     the andi's say nothing about the parameter type;
   - `u8 slot = arg0;` as the first statement, used at every masked site INCLUDING the tail
     `BattleDrawCommandCellFrames(slot)` - cc1 copy-propagates it back to `(u8)arg0`;
   - `*(u8 *)(g_BattleSlotBank14TextRows + (u8)arg0 * 0x170)`, and the same cast form for g_BattleSlotTextIndex.
   What round 524 bought (a permuter run, base 2970 -> 2478, iterated by hand):
   - `u8 *pBufSlot = (u8 *)bufs + bufOff;` as the FIRST statement of `if (active[i] != 0)`, read as
     `*(void **)pBufSlot`: 92.28 -> 94.05, 124 -> 104 differing lines. The typed
     `void **pBufSlot = bufs + bufOff;` is 91.39, so the u8* form is what reproduces retail's
     `addu s0,v0,s2` / `lw a1,0(s0)`.
   - `off = (sumOff = rowOff + slotOff);` with a `u32 sumOff;` local is worth 1.25 points and one
     insn (92.80 / 1452 / 363 without it). Probe-grade: the second pseudo is what keeps the sum out
     of the branch delay slot. Its natural spellings (`off = rowOff + slotOff;` and
     `values[i] = g_BattleCharacterRowValues[off = rowOff + slotOff];`) both measure 92.80.
   A second permuter run from the 94.05 body returned best=2108 with `rowOff = i;` in the second
   loop's then-arm - WRONG CODE (rowOff is the 0x28-stepping row base), rejected.
   Round 511's structural result still holds and is what got the body here:
   - the two 16-row scans read a byte of a 0x28-byte action row: the index must be built from two
     live locals (`rowOff` from 0x370 / 0x348 stepped by 0x28, `slotOff` = arg0 * 0x5F0 / 0x690)
     summed into a third (`off`) before the load; that reproduces retail's `li s3,0x370`,
     `addu v0,s3,s5` and the `lui $at / addu $at,at,v0 / lbu %lo(at)` macro form. Any
     single-expression index makes gcc fold 0x370 into the symbol instead (89-91%).
   - the six upload rectangles must be six separate RECT locals in this slot order: nameRect 0x18,
     tensRect 0x20, onesRect 0x28, tileRect 0x30, stripRect 0x38, blankRect 0x40. A `RECT rect[6]`
     array makes gcc keep `&rect[0]` in a register.
   - `(u16)BattleMaskHasStatusBit(mask, i) != 0` is what emits the `andi 0xffff` then `beqz` (a bare
     test of the s32 return gives sltu/bnez).
   - the third loop's `bufs` addressing wants the named byte offset (`u32 bufOff;` with
     `i++, bufOff += 4` in the for-clause) rather than a plain `bufs[i]`, which makes loop.c derive
     a pointer biv off a neighbour local.
   Presets measured on this function: gcc-2.7.2 91.01, gcc-2.7.2-cdk 80.09, 2.6.0 with -G0 91.38,
   and -O3 under 2.6.0 is byte-identical to -O2, so the unit's XenoBattle260 preset is right and no
   preset switch is owed here.
   Round 566 re-measured this body after un-parking (94.05%, 1448 bytes, 362 insns) and closed four
   more axes: the declaration order of slotOff/rowOff/off/sumOff, and a named flag byte
   (`u8 slotFlags = g_BattleSlotFlags[arg0 * 8];` feeding the first `if`), are each BYTE-IDENTICAL.
   Worse: `u32 slot = arg0;` used at every masked site is 91.86 / 1424 bytes / 356 insns -- one
   register for the zero-extended slot deletes both per-loop `andi`s and two more, so retail's three
   separate masks in one body prove the parameter really is the u8 one masked per use; a
   `do { } while (0);` around the third loop's bank if/else is 88.39.
   The two remaining insns are ONE decision made in opposite directions: retail's third loop still
   has $s5 free and yet does NOT hoist the Bank14 base (its `lui at / addu at,at,s4 / lbu` is
   re-formed every iteration), while our compile only has a free $s6 because it declines to keep the
   masked slot in a register -- and loop.c spends it on that base. So neither residual frees the
   register the other one needs, and a spelling that closed one would not move the second.
   ROUND 565: 94.89 -> 97.33 with retail's exact 1440 bytes / 360 insns; four source changes, all measured here, closed
   four of the round-564 groups:
   1. `rowOff += 0x28` belongs in the for clause (`for (rowOff = 0x370; i < N; i++, rowOff += 0x28)`), not at the end of
      the body: that is the whole latch order (retail has `addiu s3,s3,40` in the bnez delay slot and s2/s0/s1 in the
      latch; from the body gcc emits s3 first and reorg then spends the delay slot on s0). 95.90 on its own.
   2. `i = 0;` as its own statement above `slotId = arg0;` rather than in the for init: 96.04.
   3. the tens upload is `if (index != 0) Load(&tensRect, digit) else Load(&tensRect, workspace)` - the call DUPLICATED in
      both arms, NOT a conditional expression: gcc cross-jumps the two calls and leaves `addiu a0,sp,0x20` in the jal
      delay slot the way retail has it, where the ternary form hoists the address into the beqz delay slot. 97.33.
   4. the `pOnesRect` local is gone (`Load(&onesRect, cond ? ... : ...)`), which also killed the older residual the note
      above calls #1: the Bank14 base is no longer hoisted into $s6 and that load is now retail's `addu at,at,s4` form.
   What still differs (26 lines, five groups): the then-arm preheader order (retail's first arm insn is `move s1,zero` and
   ours is `move s4,a0`; retail's `li s3,0x370` comes after the two `addiu`s, ours before); the else arm has no
   `move s4,a0` (ours hoists one copy of the masked slot into the bnez delay slot, so retail's per-arm copy is short) and
   folds the row base into the slot base (`addiu s3,s5,840` where retail has `li s3,0x348` plus a per-iteration
   `addu v0,s3,s5`); `move s2,zero`'s slot in the third loop preheader; the ones upload, where retail keeps
   `addiu a0,sp,0x28` in the jal delay slot and ours hoists the address into $s5 (`addiu s5,sp,40` plus `move a0,s5`);
   and the HeapFree loop base (retail `addiu s0,sp,0x48` with display 0, ours `addiu s0,sp,0x18` with 48).
   Measured dead ends this round, do not repeat: the ones upload as a duplicated-call if/else (359 insns / 1436 bytes, one
   insn short); removing `pTextRow` (361 insns); a pointer-biv HeapFree loop (94.51); named `pBuf` for both digit buffers
   (361 insns, 94.51); `arg0` directly instead of the `slotId` local (361 insns, 95.66); the else arm without the sumOff
   pseudo (94.88).
   ROUND 566: 98.33% at retail's EXACT 1440 bytes / 360 insns, 10 differing lines in three pure reorg
   groups (the 98.36% body from earlier in the same round is 359 insns / 1436 - one instruction SHORT of
   retail, so it can never link, and objdiff's percentage is not monotone: that one shows 39 differing
   lines at a higher number). Three source changes, all measured here:
   1. `i = 0;` as the FIRST statement of EACH arm. cse then hoists one `move s1,zero` into the bnez delay
      slot and each arm keeps its own `move s4,a0`, which is retail's shape. Written before the if it
      lands in the jal BattleLoadActionRowGraphics delay slot instead (359 insns, 96.36); in the else
      arm's for-init it costs the else arm its `move s4,a0` (97.33). Round 565's item 2 above was this,
      one arm short.
   2. the ones upload is a duplicated-call if/else as well as the tens upload, and only in combination
      with item 3 does it fit: gcc cross-jumps the two BattleLoadImageAndSync calls and leaves
      `addiu a0,sp,0x28` in the jal delay slot, where the ternary hoists `addiu s5,sp,40` out of the
      loop and spends a `move a0,s5` in the slot. (Round 565 measured this form as one insn short on the
      folded-else body; the insn it was short was the else arm's per-iteration `addu`.)
   3. the row-value index needs its OWN pseudo in each arm (`off` in the then arm, `gearOff` in the else
      arm). With one shared `off`, or with the `off = (sumOff = rowOff + slotOff)` pair this note used to
      recommend, loop.c folds the else arm's row base into the slot base - `addiu s3,s5,840` in the
      preheader plus `lbu g_BattleGearRowValues(s3)` in the body, where retail has `li s3,0x348` and a per-iteration
      `addu v0,s3,s5`. That is the 359-insn body; 98.36% but unlinkable.
   What is left is one systematic pass-order flip and one address tie, and neither responded to any probe:
   the giv init `li s3,0x370` / `li s3,0x348` is emitted BEFORE the two hoisted base addresses
   (`addiu s2,sp,152`, `addiu s0,sp,136`) in both arms where retail has it after, and the same flip puts
   the third loop's `move s2,zero` before the hoisted `arg0 * 0x170` where retail has it after (three
   sites, one mechanism); and the HeapFree loop base, where gcc picks sp+0x18 with `lw a0,48(s0)` and
   retail picks sp+0x48 with `lw a0,0(s0)`.
   Measured dead ends this round, do not repeat: the sum assigned back to `slotOff` (the permuter's best
   candidate at base=458 best=385, 360 insns - WRONG CODE, it carries the sum across iterations so every
   row after the first reads garbage, and it swaps s4/s5); pointer locals `pValues`/`pActive` assigned
   above the for (363 insns, 97.22: they do give retail's preheader order but add a biv); the index
   written inline as `X[rowOff + slotOff]` (363); dropping `bufOff` for `(u8 *)bufs + i * 4` or
   `bufs[i]` (362, the third loop's `move s2,zero` does not move); `off`/`rowOff` as s32, the sum
   statement before the store, `((void **)bufs)[i]`, a `pBuf` temp in the free loop, and the sum written
   to a `sumOff` the body then reads (all byte-identical).
   Presets re-screened on this body: 2.7.2 95.58, 2.7.2-cdk 84.05 - XenoBattle260 is right.
*/

//    ROUND 568: re-measured 98.33% at retail's exact 1440 bytes / 360 insns (the same six differing rows). The
//    residual is ONE pass-order mechanism and it is now proven from a cc1 dump of the loop pass (`cc1 -da`,
//    misc17.c.i.loop): the three constant accumulator initialisations are SOURCE-level preheader insns here and
//    land BEFORE loop.c's own insertions, where retail emits them inside that inserted region. In the then-arm
//    loop (insns 114..217 of the dump) the source order is insn 95 `i = 0`, insns 97..112 the slotOff chain and
//    `rowOff = 880`, and loop.c then inserts the two hoisted array-base invariants (reg 118 = fp+136, reg 122 =
//    fp+152, moved to insn 1050/1051 by move_movables) and the strength-reduced giv copies (insn 1063 396 = 122,
//    insn 1069 397 = 118) immediately before NOTE_INSN_LOOP_BEG (insn 114). Every inserted insn therefore follows
//    `li s3,0x370`; retail's order (addiu s2, addiu s0, li s3) IS that inserted region's order, i.e. in retail the
//    row accumulator's initialisation is emitted by loop.c rather than sitting in the source preheader. The same
//    pass explains the third loop's `move s2,zero`, which precedes the six-insn slotOff invariant group that
//    loop.c moves to insns 1021..1026.
//    Round 568 probes, all measured: `rowOff = 0x370` / `0x348` as their own statements above the for instead of
//    in its init clause (byte-identical); source-level pointer bases (`pValues = values; pActive = active;`) with
//    the increments in the arms (361 insns, 98.01: the then arm then gets its own `addiu s0,s0,1` in the j delay
//    slot); the same with the increments after the if/else (362 insns, 1448 bytes, 97.30: the two extra locals push
//    the frame to 208 and make gcc hoist `li s6,1`, so arg0 moves to s7). Pointer bases DO reproduce retail's
//    preheader order, but they cost a register or an increment; with the arrays indexed by `i` - the only shape
//    that keeps the frame at 200 bytes and the body exact - loop.c always inserts after the source init. Earlier
//    rounds measured the indexed-pointer variant (363 insns, 97.22) and two permuter sweeps (2982 + 1861 variants)
//    with nothing found. Closing this needs a compiler whose loop pass emits the biv initialisation inside the
//    inserted region; no C spelling reaches it.
//    ROUND 573: 98.31% at retail's EXACT 1440 bytes / 360 insns, THREE groups left (was six rows at 98.33).
//    ROUND 568's closure is REFUTED: the preheader order IS reachable, because an initialisation that loop.c
//    records as a giv lands AFTER the movable array-base hoists. This body writes the row accumulator as
//    `off = i * 0x28 + 0x370; rowOff = off + slotOff; values[i] = g_BattleCharacterRowValues[rowOff];` and now
//    emits BOTH arms' preheaders exactly (addiu s2, addiu s0, li s3,0x370) where the old `rowOff = 0x370`
//    source variable put `li s3` first. Second proof of the mechanism: leaving the 0x370 in the body
//    (`X[i * 0x28 + 0x370 + slotOff]`) makes the giv init `move s3,zero`, which also lands after the hoists
//    (98.51%, but 362 insns / 1448 bytes, so it cannot link).
//    What is left, two unrelated ties:
//    (a) the sum instruction: ours is `addu v1,s3,s5` pulled into the beqz delay slot; retail keeps
//        `li v0,0x1` in the slot and runs `addu v0,s3,s5` after the `sb`. The SAME body with the sum inline in
//        the subscript (`X[off + slotOff]`) puts the sum exactly where retail has it, in v0 (96.79%), but then
//        loop.c hoists `&g_BattleCharacterRowValues[0]` into a register, arg0 moves to s7 and the frame to 208.
//        The embedded form `X[rowOff = off + slotOff]` is byte-identical to the two-statement form. So the axis
//        left is a sum register that the delay-slot filler declines to take.
//    (b) third loop: `move s2,zero` before the six-insn slotOff invariant group where retail has it after.
//        `((void **)bufs)[i]` derives a pointer biv and pushes the frame to 208 (96.66%); `bufOff = i * 4;` in the
//        body is emitted as a multiply with a nop in the latch (98.14%); `bufOff = 0` in the for-init is a source
//        preheader insn, so it precedes the movables. Needs a shape whose bufOff init is a giv init (0, step 4)
//        without spending a second byte-offset local.
//    ROUND 578: re-measured 98.31% / 1440 bytes / 360 insns (retail's exact size), the same three groups.
//    Four spellings measured, all dead ends - do not re-try these:
//    1. THE GOTO-LOOP LEVER (round 577's field/misc8 closure) CANNOT APPLY TO THE THIRD LOOP: retail's latch
//       is a FOR latch with `addiu s2,s2,4` rotated into the `bnez` delay slot, and a goto back edge gets no
//       rotation (reorg fills its slot from the fall-through, i.e. from after the loop), so the latch shape is
//       lost; worse, with no NOTE_INSN_LOOP_BEG loop.c never runs on the loop, and the `arg0 * 0x170` chain it
//       currently hoists into the preheader would be recomputed every iteration (+6 insns per iteration).
//    2. Hoisting that chain into a SOURCE statement between `i = 0` and `bufOff = 0` (`rowOff = arg0 * 0x170;`
//       above the loop, `X[rowOff]` in the body) DOES give retail's group order (chain first, then
//       `move s2,zero`), so the pass-order diagnosis in the round-568/573 notes is confirmed - but it costs a
//       register: arg0 moves to $s7, the offset takes $s6, the zero-extension is re-materialised inside the
//       loop instead of being shared, the loop-invariant 0xD takes $s3, and the frame goes to 208:
//       95.56% / 1444 bytes / 361 insns. The ORDER is reachable; the allocation is not.
//    3. An empty `do { } while (0);` between `active[i] = 1;` and the rowOff sum (the round-433 sched1 boundary
//       lever) is a NO-OP here: byte-identical output, 98.31% at 360 insns. So the sum is not sched1-hoisted
//       above the store; it is genuinely first in the then-arm's RTL block, and reorg's slot filler simply has
//       nothing earlier to take. That closes the sched1 reading of group (a).
//    4. The sum inline in the subscript (`g_BattleCharacterRowValues[off + slotOff]`, no `rowOff` local) is
//       97.69% / 1452 bytes / 363 insns: the sum does land in $v0 exactly as retail has it, but the address
//       then grows a base-register giv and the frame goes to 208 with arg0 in $s7 - the same tie as (2), so
//       groups (a) and (b) are one register-pressure mechanism, not two.
//    ROUND 613: re-measured 98.31% / 360 insns / 1440 bytes - the same three groups, unchanged. The then-arm
//    inline sum was re-measured on THIS body: 97.69% / 1452 bytes / 363 insns, because the symbol base
//    becomes a register giv (lui s6,%hi(g_BattleCharacterRowValues)) and arg0 moves to s7 with a 208-byte
//    frame - the base-giv reading confirmed a second time. No untried axis is left on either group.
//    ROUND 643 (park lane): un-parked and re-measured LIVE on this exact body - 98.31% / 1440 bytes / 360 insns,
//    retail's exact size, the same three hunks: the then-arm and else-arm sums land in $v1 and are pulled into the
//    beqz delay slot where retail keeps li $v0,0x1 in the slot and the sum in $v0 after the sb, and the third
//    loop's move s2,zero (bufOff = 0) precedes the arg0*0x170 hoist group where retail has it after. Cause of
//    hunk (a) is now localised to the ALLOCATOR TIE, not the slot filler: retail can put the sum in $v0 because
//    the li $v0,1 constant dies at the sb, which lets the load's destination reuse $v0 (lbu v0,sym(v0) ->
//    maspsx lui at / addu at,at,v0 / lbu v0); ours holds the constant's live range over the sum, so the sum takes
//    $v1 and reorg's resource check then happily moves an insn that writes $v1 into the slot. Presets re-screened
//    flat this round: 2.6.0 -O3 -G8 98.31, 2.6.0 -O2 -G0 98.31. No new axis found; the two lever entries
//    (a-goto-back-edge-cannot-rotate-a-latch-increment-into-its-branch-slot, round 578, and
//    c-a-call-argument-constant-beats for the slot-priority reading) already name both groups.
// ROUND 663 (park lane): re-measured LIVE 98.31% / 1440 bytes / 360 insns, the same three hunks as ROUND 643
//    above. The 95.56 in the round brief is ROUND 578 item 2, not the body this park holds.
//    ROUND 663 also measured and rejected two group-(b) spellings: dropping bufOff for i*4 inline at both uses
//    is 97.25% / 1448 bytes / 362 insns (the sp+0x48 base is re-formed per use and the store becomes
//    sw 48(v0) instead of going through 0(s0)); hoisting pBufSlot to the top of the loop (the order retail's
//    addiu v0,sp,0x48 / addu s0,v0,s2 shows) is 96.49% / 1444 bytes / 361 insns with a 208-byte frame and
//    arg0 in s7, because the slot pointer is then live across bzero/BattleLoadImageAndSync - the same
//    register-pressure tie as groups (a) and (b).
// ROUND 694 (park lane): un-parked and re-measured LIVE on this exact body - 98.31% / 1440 bytes / 360 insns,
//    retail exact size, the same 10 differing lines in the same three hunks: both scan arms' sum is in the beqz
//    delay slot in $v1 where retail emits it in $v0 after the sb, and the third loop's move s2,zero (bufOff = 0)
//    precedes the loop.c-hoisted arg0*0x170 group where retail has it after. Hunks 1+2 are ONE cause: the sum
//    scheduled first in the block cannot take $v0 because the li v0,1 constant is live there, so the position and
//    the register are the same residual (round 643 localised it to the allocator tie). Round 694 re-read the
//    residual against the levers index and found nothing untried: the caller-saved barrier lever
//    (a-one-iteration-do-while-around-a-store-group) is the round-578 item 3 no-op on this body, and the inline
//    subscript that does put the sum in retail's slot is 97.69 / 1452 / 363 (symbol base becomes a giv, frame
//    208, arg0 in s7). No permuter run: below the 99 percent park-lane threshold and two sweeps (2982 + 1861
//    iters) already returned nothing past base=180.
// ROUND 742 (park lane): un-parked and re-measured LIVE on this exact body - 98.31% / 1440 bytes / 360 insns
//    (retail's exact size and count), the identical 10 differing lines in the same three hunks the round-643/694
//    notes name. Nothing new measured; below the 99 percent permuter threshold, and the two sweeps on record
//    (2982 + 1861 iterations) already returned nothing past base=180.
//    ONE CORRECTION to the round-643/694 causality, for whoever takes this next: the round-643 reading (the sum
//    cannot take v0 because the li v0,1 constant is live across it) presupposes that the sum is emitted BEFORE
//    the constant store in the then-arm's RTL. This body's source order is active[i] = 1 then the sum, and this
//    preset (XenoBattle260: Default cc_flags, NO -fschedule-insns/-fschedule-insns2 - see build.ninja's cc rule)
//    has no pass that reorders a store past arithmetic, so the emitted order here should be li/sb then addu.
//    That makes hunk (a) a DELAY-SLOT ELIGIBILITY question, not an allocno one: reorg fills this slot from the
//    head of the fall-through thread but rejects a store (it does not execute on the taken path), so the first
//    eligible insn is the addu - which is why every register and every address spelling probed in rounds
//    568-694 measured flat, and why the inline-subscript form only ever bought the position by spending a
//    register. The untried probe on this body is a cc1 RTL dump (-da -dj of the .c.i) of that block: rounds
//    568-694 all reasoned from the final .s, which cannot separate 'reorg skipped li' from 'addu emitted first'.
//    Hunk (b), the third loop's move s2,zero before the loop.c-hoisted arg0*0x170 group, is the same pass-order
//    class as round 568 documented and needs a bufOff whose init loop.c emits; no shape found.
/*
void func_80091064(u8 arg0) {
    RECT nameRect;
    RECT tensRect;
    RECT onesRect;
    RECT tileRect;
    RECT stripRect;
    RECT blankRect;
    void *bufs[BATTLE_STATUS_ROW_COUNT];
    u8 active[BATTLE_STATUS_ROW_COUNT];
    u8 values[BATTLE_STATUS_ROW_COUNT];
    void **pBufs;
    void *pBuf;
    u8 *pBufSlot;
    u8 *pStr;
    u8 *pTextRow;
    u32 slotId;
    u32 slotOff;
    u32 rowOff;
    u32 off;
    u32 gearOff;
    u8 index;
    s32 i;
    u32 bufOff;

    BattleAllocPacketPrimitives();
    BattleLoadActionRowGraphics();
    func_8008FC1C(0x20, 0x30, 0x98, 0x38, 0xC);
    pBuf = BattleAllocTextBuffer(0x39);
    g_BattleTextWorkspace = pBuf;
    bzero(pBuf, MENU_ITEM_DESC_IMAGE_BUFFER_SIZE);
    blankRect.x = 0x3C0;
    blankRect.y = 0;
    blankRect.w = 0x3C;
    blankRect.h = 0xD;
    BattleLoadImageAndSync(&blankRect, g_BattleTextWorkspace);
    if (g_BattleSlotFlags[arg0 * 8] == 0) {
        i = 0;
        slotId = arg0;
        slotOff = slotId * 0x5F0;
        for (; i < BATTLE_STATUS_ROW_COUNT; i++) {
            if ((u16)BattleMaskHasStatusBit(
                    (u16)g_GameState.conditionRows[g_BattleActorCharIds[slotId]].characterConditionMask,
                    i) != 0) {
                active[i] = 1;
                off = i * 0x28 + 0x370;
                rowOff = off + slotOff;
                values[i] = g_BattleCharacterRowValues[rowOff];
            } else {
                active[i] = 0;
                values[i] = 0;
            }
        }
    } else {
        i = 0;
        slotId = arg0;
        slotOff = slotId * 0x690;
        for (; i < BATTLE_STATUS_ROW_COUNT; i++) {
            if ((u16)BattleMaskHasStatusBit(
                    (u16)g_GameState.conditionRows[g_BattleActorCharIds[slotId]].gearConditionMask,
                    i) != 0) {
                active[i] = 1;
                gearOff = i * 0x28 + 0x348;
                rowOff = gearOff + slotOff;
                values[i] = g_BattleGearRowValues[rowOff];
            } else {
                active[i] = 0;
                values[i] = 0;
            }
        }
    }
    for (i = 0, bufOff = 0; i < BATTLE_STATUS_ROW_COUNT; i++, bufOff += 4) {
        pBuf = BattleAllocTextBuffer(0x1B);
        *(void **)((u8 *)bufs + bufOff) = pBuf;
        bzero(pBuf, 0x30C);
        tileRect.x = 0x380 + (i % 2) * 0x1E;
        tileRect.y = 0x100 + (i / 2) * 0x10;
        tileRect.w = 0x1B;
        tileRect.h = 0x10;
        BattleLoadImageAndSync(&tileRect, g_BattleTextWorkspace);
        if (active[i] != 0) {
            pBufSlot = (u8 *)bufs + bufOff;
            if (g_BattleSlotFlags[arg0 * 8] == 0) {
                pTextRow = &g_BattleSlotBank14TextRows[arg0 * 0x170];
                pStr = GetStringEntryFromBank14(*pTextRow * 0x10 + i);
            } else {
                pStr = GetStringEntryFromBank30(g_BattleSlotTextIndex[arg0 * 0x170] * 0x10 + i);
            }
            SystemRenderStringEntry(pStr, *(void **)pBufSlot, 0x1B, 0);
            nameRect.x = 0x380 + (i % 2) * 0x1E;
            nameRect.y = 0x102 + (i / 2) * 0x10;
            nameRect.w = 0x1E;
            nameRect.h = 0xD;
            BattleLoadImageAndSync(&nameRect, *(void **)((u8 *)bufs + bufOff));
        }
        if (i % 2 == 0) {
            stripRect.x = 0x3C0;
            stripRect.y = 0x100 + (i / 2) * 0x10;
            stripRect.w = 0x1B;
            stripRect.h = 0x10;
            BattleLoadImageAndSync(&stripRect, g_BattleTextWorkspace);
        }
        tensRect.x = 0x3C0 + (i % 2) * 0x10;
        tensRect.y = 0x102 + (i / 2) * 0x10;
        tensRect.w = 6;
        tensRect.h = 0xD;
        index = values[i] / 10;
        if (index != 0) {
            BattleLoadImageAndSync(&tensRect, g_BattleDigitImageBuffers[index]);
        } else {
            BattleLoadImageAndSync(&tensRect, g_BattleTextWorkspace);
        }
        onesRect.x = 0x3C2 + (i % 2) * 0x10;
        onesRect.y = 0x102 + (i / 2) * 0x10;
        onesRect.w = 6;
        onesRect.h = 0xD;
        if (active[i] != 0) {
            BattleLoadImageAndSync(&onesRect, g_BattleDigitImageBuffers[values[i] % 10]);
        } else {
            BattleLoadImageAndSync(&onesRect, g_BattleTextWorkspace);
        }
    }
    BattleDrawCommandCellFrames(arg0);
    for (i = 0; i < BATTLE_STATUS_ROW_COUNT; i++) {
        HeapFree((pBufs = bufs)[i]);
    }
    HeapFree(g_BattleTextWorkspace);
    BattleUpdateFrame();
    *(u16 *)(g_BattleGraphicsWork->pPacketPrims + 0x14E) = g_SystemPalette1;
    *(u16 *)(g_BattleGraphicsWork->pPacketPrims + 0x176) = g_SystemPalette1;
    g_BattleGraphicsWork->pPacketPrims[0x669] = 1;
    g_BattleDisplayState->unkB7 = 1;
}*/
INCLUDE_ASM("asm/battle/nonmatchings/main/misc17", func_80091064);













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


// 86.30% (988 bytes / 247 insns against retail's 1008 / 252), re-measured by un-parking
// and diffing in round 493 - unchanged, and the two residuals below are still the only ones.
// 70.43 -> 86.30 came from three changes, each measured:
// 1. THE TWO i==7 TESTS ARE WRITTEN `if (i != 7) {arg1 path} else {i==7 path}`: retail's
//    `beq s1,v0` and its block order (then-block inline, else out of line) only appear in
//    that orientation. 70.43 -> 84.62.
// 2. pBufs[i] IS STORED THROUGH A SOURCE POINTER, `*(pSlot = pBufs + i) = pBuf;` --
//    battle/main/misc3's BattleLoadActionRowGraphics, the same array-of-0x1B-buffers
//    idiom. That is what removes the 4*i BIV (`addu s3,s4,(sp+16)` plus `addiu s4,s4,4`
//    in the latch) and gives retail's fresh `sll v1,s1,2` / `addiu v0,sp,0x40` /
//    `addu s3,v1,v0`, base-first.
// 3. THE ONES DIGIT: retail tests arg1[i] BEFORE computing arg2[i] % 10, i.e. the modulus
//    lives inside the if, not in a preceding statement.
//
// RESIDUAL 1, THE FRAME (0x98 against retail's 0x90): retail rematerialises
// `addiu a0,sp,0x18` (the tens rect's address) in both tens blits; this body has loop.c
// HOIST it (`addiu t0,sp,0x18` into the preheader) and reload spills it to 0x68(sp), so
// with 10 live values for 9 registers `6` is rematerialised as three `li t0,6` and every
// s-register is shifted. MEASURED CAUSE, the cleanest experiment of the round: write the
// tens blit ONCE after the if/else with the source in a local (so the address has ONE
// use) and the hoist disappears -- frame comes out 0x90 with retail's slots and a
// rematerialised `addiu a0,sp,0x18` -- but the body collapses to 243 insns / 972 bytes,
// one jal where retail has two. So retail has two tens blits AND no hoist, and 2.6.0's
// loop.c move_movables hoists a 2-use invariant address. A pointer local for the second
// use (`pRect = &tensRect;` then passing pRect) is copy-propagated away: identical 988.
//
// RESIDUAL 2, THE GLYPH TAIL: retail keeps all four glyphRect stores in BOTH arms (8
// stores) and shares only the jal; this body cross-jumps the y/w/h stores plus the jal
// into one tail, which is where 3 of the 5 missing instructions went, and it also makes
// the i==7 arm fall into that shared tail instead of retail's own 4 stores + jal.
// Breaking the merge by reordering the 7-arm's stores deviates from retail's address
// order (x,y,w,h in both arms), so it was not taken.
//
// Tried and measured dead: pBufs[7] spelled literally in the i==7 arm (byte-identical;
// gcc already folds pBufs[i] to 0x5C there), gcc-2.7.2 (82.35) and gcc-2.7.2-cdk
// (74.51) on this body, so the preset is not the answer.
//
// ROUND 493 measurements on the same body:
// 4. THE i==7 ARM'S GLYPH RECT WRITTEN AS LITERALS (glyphRect.x = 0x39E; y = 0x132) does
//    break the x store's CSE (248 insns / 992 bytes) but the y/w/h stores STILL cross-jump
//    into one shared tail, and the whole allocation rotates: 85.60%. So retail's special
//    case is not literal-spelled, and the merge is not driven by the x store.
// 5. THE TENS HOIST IS PER-SITE, NOT ALL-OR-NOTHING (the shape round 438 called exclusive):
//    with both calls taking &tensRect the preheader gets `addu $8,sp,24` + `sw $8,104(sp)`,
//    yet the i==7 arm REMATERIALISES `addu $4,sp,24` (its pressure is one value lower - arg1
//    is dead there) while the then-arm does `lw $4,104($sp)`. Retail rematerialises at BOTH.
//    So remat is reachable and the residual is one site's reload choice plus the frame.
//    (Round 438 already measured the pointer-local spelling as byte-identical, so the only
//    untried axis left is a spelling that raises the then-arm's pressure argument.)
// 91.86% (996 bytes / 249 insns against retail's 1008 / 252), frame 0x98 against retail's 0x90.
// ROUND 531, re-measured from the 86.30 park. WON (+5.56): the ONES DIGIT is a single
// conditional expression in the pData assignment, `pData = arg1[i] != 0xFF ?
// g_BattleDigitImageBuffers[arg2[i] % 10] : g_BattleTextWorkspace;`. That is what puts
// retail's `lbu arg1[i] / li 0xFF / beq` BEFORE the `lui 0xcccc` modulus constant and
// the multu chain (in the old body cc1 hoisted the workspace load above the branch and
// ran the modulus unconditionally): +5.56, differing lines 148 -> 115, insns 247 -> 249.
// MEASURED THIS ROUND, both worse, both kept for the next round:
// A. GLYPH RECT LITERALS IN THE i==7 ARM (x = 0x39E, y = 0x132 - the values retail's
//    else-arm stores, so retail's source really does spell them): 91.16% / 1000 / 250,
//    120 differing lines. cc1 still cross-jumps the w/h stores + jal into one tail, so
//    the literals do not break the merge; the shared-expression form scores higher.
// B. SINGLE TENS BLIT SITE (both arms select the buffer into a pTens local, one
//    BattleLoadImageAndSync(&tensRect, pTens) after the if/else): 89.07% / 976 / 244,
//    87 differing lines - the FEWEST differing lines of any body this round, and it
//    gives RETRALL'S EXACT PROLOGUE AND FRAME (first 50 diff lines empty, frame 0x90,
//    no `addiu t0,sp,24` + `sw t0,104(sp)` spill) because with ONE use of &tensRect
//    loop.c's move_movables leaves it rematerialisable. Its cost is the second tens jal
//    (retail has two, one per arm) plus 7 more instructions, hence 8 short and a lower
//    fuzzy score. So the frame residual and the missing jal are the SAME axis: retail
//    has two `addiu a0,sp,0x18` sites AND no hoist, and 2.6.0 hoists a 2-use invariant
//    address into a 10th value that has no callee-saved register left.
// STILL OPEN, named: (1) the hoist/spill above, 3 instructions and the 8-byte frame;
// (2) the glyph tail cross-jump (retail stores x,y,w,h in BOTH arms then shares only the
// jal); (3) the allocator rotation - retail s0=pSlot / s1=i / s2=(i/2)*16 / s3=x base,
// this body s3=pSlot / s2=x base / s0=(i/2)*16, with the pBufs slot address formed
// `addiu v1,sp,64 / sll v0,s1,2 / addu s3,v1,v0` where retail is `sll v1,s1,2 /
// addiu v0,sp,64 / addu s0,v0,v1`.
// Earlier rounds on this function (still valid): the two i==7 tests must be written
// `if (i != 7) {arg1 path} else {i==7 path}`; pBufs[i] must be stored through a source
// pointer (`*(pSlot = pBufs + i) = pBuf;`); the tens digit must be one scalar local
// `tensDigit = arg2[i] / 10` used in the ternary, not `arg2[i] % 10`.
// ROUND 545: re-measured unchanged on un-park (91.86% / 996 bytes / 249 insns against retail's
// 1008 / 252, frame 0x98, 115 differing lines), and closed two axes cheaply:
// 6. -O LEVEL IS NOT IT: this body under gcc-2.6.0 -O1 scores 55.02 (round 493 already had
//    2.7.2 82.35 and 2.7.2-cdk 74.51), so the residual is not a preset/-O question.
// 7. THE HOIST IS NOT ATTACKABLE FROM THE SOURCE, so residual (1) stays terminal until the glyph
//    merge changes: cse1 unifies every spelling of that address because each fold of
//    `&tensRect` (`+ 0`, a cast through u8-star/u16-star, `[0]`, `&onesRect - 1`) collapses to the same
//    `(plus sp 24)` rtx, and a pointer local is copy-propagated away (round 438). Retail must
//    therefore have TWO separate 1-use address pseudos (it rematerialises at both sites on 9
//    saved registers), which C cannot express here. The frame and the glyph tail are one axis:
//    reload spills at the i!=7 tens site only because that arm carries one live value MORE than
//    the i==7 arm (its arg1 is still live there), and the glyph arm's shape sets the pressure.
// 94.33% (1020 bytes / 255 insns against retail's 1008 / 252), frame 0x98 against retail's 0x90.
// NEW BEST this round, up from 91.86 / 996 / 249. WON (+2.47): the glyph blit is TWO source call
// sites, one per arm, and the i==7 arm's destination is pBufs[7] (a stack read, retail's
// lw a1,92(sp)) and its rect literals are 0x39E / 0x132. That is what stops cc1's cross_jump
// from merging the w/h stores and the jal: with one shared site passing *pSlot plus the
// computed rect values, the common suffix ran y,w,h,jal and the body lost 3 instructions
// (115 -> 101 differing lines). So retail's source is the duplicated form, and the
// i==7 arm's literals are the values (i%2)*0x1E+0x380 / (i/2)*16+0x102 happen to have at i==7.
// STILL OPEN, unchanged and the whole remaining 12 bytes: the &tensRect hoist. This body's
// then-arm blit reloads the hoisted address (preheader addiu t0,sp,24 / sw t0,104(sp), +8 frame,
// then lw a0,104(sp)) where retail rematerialises addiu a0,sp,0x18 at BOTH sites (in the jal
// delay slots); the i==7 arm already rematerialises here, so the two sites differ only in
// pressure. Rounds 438/493/545 measured dead: a pointer local (copy-propagated), a single
// tens blit site (244 insns), &onesRect-1 and every other cast of the address (cse1 folds
// them all to (plus sp 24)), gcc -O1/2.7.2/2.7.2-cdk (55/82/74 on this body).
// Cheap residual left, cosmetic only: the pBufs slot address is index-first
// (addiu v1,sp,64 / sll v0,s1,2 / addu s0,v1,v0) where retail is base-first, and the
// li t0,0x1e of both glyph arms is li v0,0x1e here.
// 95.69% (1020 bytes against retail's 1008, 255 insns against 252) under this
// unit's gcc 2.6.0. Best body so far. WON this round (+1.36 from 94.33): the
// ones-digit blit is THREE source sites (one in the i==7 arm, and an if/else pair
// on arg1[i] inside the i!=7 arm), not one shared site taking a pData local.
// cross_jump then merges the three calls into the shared tail exactly as retail
// has it: 'j .L80092AE0' delay slots carry 'addiu a0,sp,0x20' on both digit paths
// and the shared jal's delay slot carries 'addiu s5,s5,1' (the old single site
// formed a0 at the tail jal and had two nops in the j slots: 255 -> that cost 1
// instruction; 101 -> 95 differing lines).
// WHOLE REMAINING RESIDUAL, +3 instructions and +8 frame bytes, one cause: cc1
// hoists '&tensRect' (plus sp 24, two uses, loop invariant) into the loop
// preheader as a tenth value ('addiu t0,sp,24 / sw t0,104(sp)'), so the then-arm's
// tens blit reloads 'lw a0,104(sp)' and keeps a nop in the jal delay slot, where
// retail rematerialises 'addiu a0,sp,0x18' in BOTH tens delay slots (frame 0x90,
// 252). Retail and this body otherwise use the same ten saved registers
// (s0=arg2, s1=i, s2=(i/2)*16, s3=x base, s4=arg1 walk, s5=arg2 walk, s6=0xD,
// s7=arg0, fp=0x6, ra), so the spill is not a pressure difference.
// MEASURED DEAD THIS ROUND (each a fresh scored run): the goto-loop spelling above
// ('i = 0; if (i < 8) { scan: ...; i++; if (i < 8) goto scan; }') removes the
// LOOP_BEG note and with it the hoist, but also de-hoists the 0xD/0x6 constants
// that retail DOES keep in s6/fp: 86.75% / 1004 / 251, 149 differing lines.
// Spelling the six RECTs as one local array ('RECT rects[6];', rects[0..5] at the
// retail offsets 0x10/0x18/0x20/0x28/0x30/0x38) scores 86.75% / 1004 bytes - the
// same number as the goto-loop body, i.e. the array form is not a route to
// retail's per-site remat either.
// Earlier rounds (valid): the two 'i != 7' tests are if/else, not shared tails; the
// glyph blit must be TWO source call sites (the i==7 arm's literals 0x39E/0x132,
// its destination pBufs[7]); the tens digit is one scalar local used in the
// ternary; pBufs[i] is stored through a source pointer ('*(pSlot = pBufs + i) =
// pBuf;'). Rounds 438/493/545/585/601/614/627 measured dead: pointer locals, single
// tens blit site, every cast of the address (&onesRect - 1 etc), -O1, 2.7.2,
// 2.7.2-cdk, and four permuter runs (5255 -> 1482, that last candidate cached a
// pointer before the loop and was WRONG CODE).
// ROUND 648 re-measure, one new best.
// Un-parked and scored fresh: 95.69% / 1020 bytes / 255 insns, frame 0x98 (matches the round-647 note below).
// WON (+0.32, -8 bytes): an empty do {} while (0); BLOCK BARRIER before the tens blit in the i==7 arm ONLY (the else arm). It removes the 8-byte memory spill completely - the frame is now RETAIL'S EXACT 0x90 with the same ten saves and no 'addiu t0,sp,24' + 'sw t0,104(sp)' in the preheader - 96.01% / 1012 bytes / 253 insns against retail's 1008 / 252, 47 differing lines (was 95). The same barrier in the then arm alone has NO effect (95.69 / 1020 / 255, byte-identical to no barrier), and a third barrier before the tens store group changes nothing (96.01 again), so the else arm's block boundary is the whole of the win.
// WHOLE REMAINING RESIDUAL, +1 instruction (4 bytes): with the spill gone, loop.c's combine_movables still merges the two arms' (plus sp 24) and now gets a CALLEE-SAVED register for it - 'addiu s8,sp,24' in the preheader and 'move a0,s8' at both tens sites, where retail rematerialises 'addiu a0,sp,24' in BOTH jal delay slots - which evicts the 0x6 constant from fp: retail has one 'li s8,0x6' in the preheader, this body rematerialises 'li v0,0x6' at each of the three w-stores per iteration. Ten callee-saved slots (ra + s0-s7 + fp) hold retail's nine values, so a tenth value cannot fit and one of the two must be rematerialised; gcc keeps the address. Retail rematerialising at both sites means retail's source never made the two arms share one address VALUE - the movable is created by combine_movables, not by the source, which is why every spelling of &tensRect (rounds 438/493/545/647) failed.
// NEXT AXIS if this is picked up again: a spelling that keeps the two arms' tens-rect address out of combine_movables, i.e. two expressions that differ in rtx but name the same slot; every cast, pointer-local and array form measured so far folds to (plus sp 24).
// Cosmetic residual left (operands, not count): the pBufs slot address is formed index-first ('addiu v1,sp,64 / sll v0,s1,2 / addu s0,v1,v0') where retail is base-first, the glyph arms' 'li t0,0x1e' is 'li v0,0x1e' here, and the HeapFree walk starts at 'addiu s0,sp,16 / lw a0,48(s0)' where retail forms 'addiu s0,sp,64 / lw a0,0(s0)' (source is an index loop 'HeapFree(pBufs[i])'; a pointer walk from pBufs is untried).
// 96.02% (1012 bytes / 253 insns against retail's 1008 / 252, 43 differing lines, frame 0x90 exact) - round 655 best, up from 96.01 / 47 lines.
// WON (+2 lines, +0.01): the HeapFree tail is a POINTER WALK with its own local, written as 'for (i = 0, pFree = pBufs; i < 8; i++) HeapFree(*pFree++);'. Three measured stages: 'HeapFree(pBufs[i])' = 47 lines with 'addiu s0,sp,16 / lw a0,48(s0)' against retail's 'addiu s0,sp,64 / lw a0,0(s0)'; the walk reusing 'pSlot' = 45 lines but it re-phases the LOOP's pBufs slot address (formed before 'move a0,v0' and base-first) - the a-tail-pointer-written-back-into-an-earlier-variable lever, 93.71%; a SEPARATE pFree local restores the loop and keeps retail's tail base = 45 lines / 95.22%; the comma-form for-init then puts 'move s1,zero' before 'addiu s0,sp,64' as retail has it = 43 lines / 96.02%. So the tail is now instruction-identical.
// REMAINING, all named: (1) THE +1 INSTRUCTION, unchanged: loop.c's combine_movables merges the two arms' (plus sp 24) into one movable, it takes $fp ('addiu s8,sp,24' preheader, 'move a0,s8' at the then-arm site where retail rematerialises 'addiu a0,sp,24' in both jal delay slots), and the evicted 0x6 constant is rematerialised once ('li s2,0x6' in the bnez delay slot where retail has 'srl', plus 'li v0,0x6' before the ones store). (2) pBufs slot address index-first ('addiu v1,sp,64 / sll v0,s1,2 / addu s0,v1,v0' vs retail's 'sll v1,s1,2 / addiu v0,sp,64 / addu s0,v0,v1'). (3) the glyph arms' 'li t0,0x1e' is 'li v0,0x1e' here, with v0/y stored before x (4 lines, both arms).
// MEASURED DEAD THIS ROUND: 0x6 as a u16 variable ('u16 digitWidth; digitWidth = 6;' used by all three w-stores) DOES win $fp - the preheader becomes 'li s8,0x6' as retail - but the address then spills to MEMORY instead of rematerialising (frame 0x98, 'addiu t0,sp,24 / sw t0,104(sp)', 'lw a0,104(sp)', a nop in the jal slot) and the else-arm barrier's win is lost: 94.65% / 1020 / 255 / 99 lines. So the two values are one axis: whichever loses the ninth callee-saved slot, the constant rematerialises for free-ish (one li in a filled slot) and the frame address costs a stack slot. Retail is the impossible third state (address rematerialised per site with no register and no slot), i.e. cse/loop never made it a movable there.
// NEXT AXIS if picked up: a spelling where the address is used ONCE per iteration (loop.c then has no saving to hoist) while retail's two jal sites survive - the single-tens-blit-site form measured 89.07 / 976 / 244 (one jal short).
// Best 96.02% (1012 bytes / 253 insns against retail's 1008 / 252, 43 differing lines), frame 0x90 exact. ROUND 664 re-measured live: unchanged, and the +1 instruction is still the whole blocker, i.e. THIS BODY CAN NEVER LINK.
// The one axis, restated exactly: retail holds the constant 6 in $fp ('li s8,0x6' in the preheader, three 'sh s8' w-stores) and rematerialises the tensRect address 'addiu a0,sp,0x18' in BOTH tens-blit jal delay slots. Any body whose two arms both name &tensRect gets ONE movable: loop.c hoists it ('addiu s8,sp,24' in the preheader, 'move a0,s8' at both sites), the constant loses the register and is rematerialised twice per iteration ('li s2,0x6' in the bnez delay slot plus 'li v0,0x6' before the second w store) = +1. Nine values plus ra already fill every callee-saved slot, so neither side can be given up. Writing 6 as a local buys 'li s8,0x6' but then the address spills to a stack word (frame 0x98, +2 insns, 94.65%). Retail needs two expressions that differ in rtx and name one slot; every spelling measured over rounds 438/493/545/585/601/614/627/647/648/655 (casts, pointer locals, array subscripts, the empty do-while barrier in either arm or both) folds to (plus sp 24).
// NEW, measured dead this round: the round-396 local-array embedded assignment '*(pSlot = pBufs + i) = BattleAllocTextBuffer(0x1B); bzero(*pSlot, 0x30C);' is BYTE-IDENTICAL to the separate pBuf local (same 43 lines, same index-first 'addiu v1,sp,64 / sll v0,s1,2 / addu s0,v1,v0', address still formed after 'move a0,v0'), so that lever's addu flip does not transfer to this 8-word u_long pointer array. Kept the shorter spelling. Remaining cosmetic: that addu order, and the two glyph arms' 'li v0,0x1e' where retail has 'li t0,0x1e' with x stored before y (4 lines).
// ROUND 690 re-measured this body LIVE (un-parked, real compile): 96.02 percent / 1012 bytes / 253 insns against retail's 1008 / 252, 43 differing lines, frame 0x90 exact - unchanged, and the levers.md entry for this function (a-one-iteration-do-while-around-a-store-group-re-ranks-four-temps, round 648 text) still describes the whole axis, so nothing was retried there.
//    NEW reading of WHY the onesRect address escapes the hoist while the tensRect one does not: BOTH arms pass &onesRect and it is rematerialised at both (j ... / addiu a0,sp,0x20), because cross_jump merges the two identical ones-blit jal tails and duplicates the argument setup into each arm's delay slot AFTER loop.c ran. The two tens blits cannot merge (their a1 differs: the then arm's selected digit buffer against the else arm's workspace), so their &tensRect stays a single movable. That makes the residual a CALL-FLOW property, not a spelling one - a single-site tens blit removes the movable at the price of retail's second jal (94.33 / 255, measured round 647), and every offset form of the address folds to (plus sp 24).
//    Not retried this round: the two glyph-arm store orders (retail's 'li t0,0x1e' before x-then-y) and the pBufs addu order - 8 of the 43 lines, cosmetic, and each is a sched2 hand-out that the earlier rounds measured as fixed.
// ROUND 726 re-measured this body LIVE again: 96.02 percent / 1012 bytes / 253 insns against
// retail 1008 / 252, frame 0x90 exact, 43 differing lines - unchanged, and the +1 instruction
// is the single li of the 6 constant in the else arm. New reading of the axis, sharper than
// before: retail needs exactly NINE loop values plus ra (s0 slot pointer, s1 i, s2 i/2*16,
// s3 (i mod 2)*0x1E+0x380, s4 arg1 walk, s5 arg2 walk, s6 0xD, s7 arg0, fp 6), which fills all
// ten callee-saved slots, so unlike the previous note claimed the spill risk is not the point.
// The point is that ANY body whose two tens-blit arms name one variable gets one (plus sp 24)
// rtx, loop.c hoists it into a register, and that register is worth -1 instruction at each
// site and +1 in the preheader, i.e. exactly retail each way: retail forms addiu a0,sp,0x18
// inside both jal delay slots (free) while a register-held address must be materialised
// before the loop (one instruction retail does not spend). So even giving the address a
// register while keeping 6 in fp cannot reach 252 - it only trades the evicted li for the
// preheader addiu. The only shape that links is retail rematerialising twice, which needs two
// distinct rtxs for one slot, and every spelling of one slot folds to (plus sp 24).
// Also confirmed from the disassembly this round: the then arm digit==0 path and the else arm
// pass the SAME two arguments (&tensRect, g_BattleTextWorkspace) yet retail keeps two separate
// jals, so the tens blit really is duplicated per arm in the source (the ones blits, by
// contrast, are merged into one jal with the a0 setup duplicated into every path).
/*
void func_80092784(u8 arg0, u8 *arg1, u8 *arg2) {
    RECT glyphRect;
    RECT tensRect;
    RECT onesRect;
    RECT tileRect;
    RECT secondRect;
    RECT rect;
    u_long *pBufs[8];
    u_long **pSlot;
    u_long **pFree;
    u8 tensDigit;
    s32 i;

    BattleAllocPacketPrimitives();
    BattleLoadActionRowGraphics();
    g_BattleTextWorkspace = BattleAllocTextBuffer(0x39);
    bzero(g_BattleTextWorkspace, MENU_ITEM_DESC_IMAGE_BUFFER_SIZE);
    rect.x = 0x3C0;
    rect.y = 0;
    rect.w = 0x3C;
    rect.h = 0xD;
    BattleLoadImageAndSync(&rect, g_BattleTextWorkspace);
    for (i = 0; i < 8; i++) {
        *(pSlot = pBufs + i) = BattleAllocTextBuffer(0x1B);
        bzero(*pSlot, 0x30C);
        tileRect.x = (i % 2) * 0x1E + 0x380;
        tileRect.y = (i / 2) * 16 + 0x100;
        tileRect.w = 0x1B;
        tileRect.h = 0x10;
        BattleLoadImageAndSync(&tileRect, g_BattleTextWorkspace);
        if (i != 7) {
            if (arg1[i] == 0xFF) {
                goto nextTile;
            }
            SystemRenderStringEntry(GetStringEntryFromBank(g_BattleActorCharIds[arg0], arg1[i]), *pSlot, 0x1B, 0);
            glyphRect.x = (i % 2) * 0x1E + 0x380;
            glyphRect.y = (i / 2) * 16 + 0x102;
            glyphRect.w = 0x1E;
            glyphRect.h = 0xD;
            BattleLoadImageAndSync(&glyphRect, *pSlot);
        } else {
            SystemRenderStringEntry(GetStringEntryFromBank12(0xA), pBufs[7], 0x1B, 0);
            glyphRect.x = 0x39E;
            glyphRect.y = 0x132;
            glyphRect.w = 0x1E;
            glyphRect.h = 0xD;
            BattleLoadImageAndSync(&glyphRect, pBufs[7]);
        }
nextTile:
        if ((i & 1) == 0) {
            secondRect.x = 0x3C0;
            secondRect.y = (i / 2) * 16 + 0x100;
            secondRect.w = 0x1B;
            secondRect.h = 0x10;
            BattleLoadImageAndSync(&secondRect, g_BattleTextWorkspace);
        }
        tensRect.x = (i % 2) * 16 + 0x3C0;
        tensRect.y = (i / 2) * 16 + 0x102;
        tensRect.w = 6;
        tensRect.h = 0xD;
        if (i != 7) {
            tensDigit = arg2[i] / 10;
            BattleLoadImageAndSync(&tensRect, tensDigit != 0 ? g_BattleDigitImageBuffers[tensDigit] : g_BattleTextWorkspace);
            onesRect.x = (i % 2) * 16 + 0x3C2;
            onesRect.y = (i / 2) * 16 + 0x102;
            onesRect.w = 6;
            onesRect.h = 0xD;
            if (arg1[i] != 0xFF) {
                BattleLoadImageAndSync(&onesRect, g_BattleDigitImageBuffers[arg2[i] % 10]);
            } else {
                BattleLoadImageAndSync(&onesRect, g_BattleTextWorkspace);
            }
        } else {
            do {
            } while (0);
            BattleLoadImageAndSync(&tensRect, g_BattleTextWorkspace);
            onesRect.x = (i % 2) * 16 + 0x3C2;
            onesRect.y = (i / 2) * 16 + 0x102;
            onesRect.w = 6;
            onesRect.h = 0xD;
            BattleLoadImageAndSync(&onesRect, g_BattleTextWorkspace);
        }
    }
    BattleBuildMenuColumnPackages(arg0, arg1);
    for (i = 0, pFree = pBufs; i < 8; i++) {
        HeapFree(*pFree++);
    }
    HeapFree(g_BattleTextWorkspace);
    BattleDrawSlotStatusPanel();
}*/
INCLUDE_ASM("asm/battle/nonmatchings/main/misc17", func_80092784);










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








/* 92.77% (1212 bytes against retail's 1228, 303 vs 307 instructions) under this
// unit gcc 2.6.0. THIS BODY HAS RETAIL'S FRAME AND SLOT LAYOUT EXACTLY: 0xB0, ten
// saved values, and the four word slots at 0x68 arg0 / 0x70 the u16* param / 0x78
// the u8* param / 0x80 the 0x100 y induction - the previous park (94.01%, 1224,
// 306) paid 8 extra frame bytes for a fifth slot on a pGlyphRect local, so it
// scored higher while being structurally wrong; judge this one by the diff (118
// differing lines against that body's 175), not by the fuzzy number.
// THE WIN: `u8 *pBufs[4]; u8 **pSlot;` with `*(pSlot = pBufs + i) =
// BattleAllocTextBuffer(0x1B);` and `bzero(*pSlot, 0x30C);`, the spelling the
// matched twin BattleLoadActionRowGraphics (battle/main/misc3, 100.00) uses for
// the same call, plus `pSlot = pBufs; HeapFree(*pSlot++)` for the free loop. That
// is what removes the glyph pointer and with it the fifth slot: `&glyphRect`
// inlined in the call makes cc1 hoist the address out of the loop and spill it,
// which is the 8 bytes (86.96 / 1208 / 302, and `pBufs[i]` then indexes off
// sp+0x20 instead of sp+0x50).
// RESIDUAL, in order of size: (1) the whole body sits on a mirrored s-register
// set (retail a0/a2/a1 -> s0/s1/s2 and i/started/the slot walk in s6/s5/s3; this
// body -> s2/s1/s0 and s4/s2/s0) with every instruction otherwise in place;
// (2) retail forms the pBufs slot address AFTER the alloc call (`move a0,v0; li
// a1,0x30C; sll; addiu v0,sp,0x50; addu s3,v0,v1`), this body three
// instructions earlier, before `move a0,v0` (the "*(pSlot = pBufs + i) =" form
// bought the base-first addu and the post-call STORE - sw a0,0(s3) in bzero's
// delay slot - but not the address's position); (3) retail reads the 0x80
// induction as `lhu` and this body as `lw` (the same four bytes; a real `u16 y`
// local instead of the i*16+0x100 expression does NOT give it - cc1 keeps y in a
// register and the memory induction never forms).
// Measured dead on this body: replacing `i*16+0x102`/`i*16+0x100` into a `u16 y`
// with `y += 0x10` (83.10 / 1184 / 296); the u8* / u16* params used directly with
// no pId/pValue/pCur locals (91.15 / 1196 / 299 - retail's slot order
// arg0/0x70/0x78 is reproduced by the LOCALS, not by the parameter names);
// dropping only pCur (92.48 / 1204 / 301); `u_long *pBufs[4]` with plain
// `pBufs[i]` subscripts (94.01 / 1224 / 306, the old park). try_flags in earlier
// rounds: 2.7.2 93.47, cdk 83.96, 2.6.0 -O3 93.09, -G0 93.09, so not the preset.
// Permuter runs (four rounds): 5255 -> 4281 -> 3657 -> 1547 (that is what
// produced pCur) -> 1482, and the 1482 candidate caches "new_var = &(*pValue)"
// before the loop and reads slot 0 forever: WRONG CODE, rejected.
// */
// ROUND 585 re-measured the 92.77 body live: 1212 bytes / 303 insns, unchanged, and its frame/slot layout is confirmed right. The 16-byte deficit is now NAMED: retail spills the arg2 pointer to 0x70 and RELOADS it three times per i-iteration (j-loop preheader, ones-digit arm, loop tail) while this body keeps it in s5 and reloads nothing; arg1 (0x78) is reloaded three times by BOTH. Also measured (new, worse): the parameters used DIRECTLY as pointer incarnations (`*arg2`, `*arg1`, `arg1++`, `arg2++`, no pId/pValue/pCur locals) = frame 0xA8 against retail's 0xB0, because cc1 then spills the incoming $a1 (`sw a1,104(sp)`) instead of giving it a callee-saved home; retail's prologue copies all three params into s-registers first, so the locals (or something that behaves like them) are required. So the residual is one allocator decision: retail keeps its parameter homes in MEMORY (spilled pseudo, reloaded per use) while this body keeps them in callee-saved registers.
// ROUND 601 re-measured this body: 1224 bytes (retail 1228) / 306 insns (307) /
// 103 differing lines / 95.14% - up from 92.77, two source finds, both real:
// (1) the ones-digit arm reads `*pValue`, NOT `*pCur` (retail reloads the
// pointer from slot 0x70 there: `lw t1,0x70(sp); lhu a0,0(t1)`; with pCur it
// keeps the j-loop's register copy and loses 2 instructions - 93.45);
// (2) `pCur = pValue;` belongs at the j-loop PREHEADER (after secondRect's
// BattleLoadImageAndSync), not at the top of the i-body: retail's `lw s4,0x70(sp)`
// sits there. Both together: 92.77 -> 95.14 in two edits. Also measured, real
// but tiny: the loop tail increments pValue BEFORE pId (118 -> 114 differing
// lines on its own).
// REMAINING (all named, in size order): (a) the pBufs slot address
// (`addiu a0,sp,0x50; sll; addu`) is formed BEFORE the alloc call's `move a0,v0`
// here; retail forms it after bzero's two argument moves, so its 3 instructions
// sit one block later; (b) the y induction written `sw` in the prologue and read
// `lhu` twice - this body reads `lw` (see e-a-slot-written-word-and-read-halfword:
// two views of one slot, probably not reachable from a single local); (c) the
// `li v0,0x3C0` of the j-loop preheader; (d) a saved-register rotation, not one
// pair: retail has slot-ptr s3 / j s2 / tens-x s3 / pCur s4 / started s5 / i s6,
// this body slot-ptr s0 / j s2 / pCur s4 / i s5 / started s6 (so `i` and
// `started` are the mirrored pair, and the slot pointer is two positions low).
// (e) the ones-digit tail `subu a0,a0,v0 / andi a0,a0,0xffff / sll a0,a0,2`
// reuses retail's `a0`; this body's is `v0`.
// ROUND 614, best 95.30% (1224 bytes against retail's 1228, 306 insns against 307, 87 differing lines, down from 103).
// NEW FIND, real: the two digit computations carry no value temporaries - 'digit = *pCur / divisors[j];' and 'onesDigit = *pValue % 10;'. The old body's 'u32 value' read twice is 95.14 / 103 lines: it hijacks the divu operands (a0/v0) and the whole ones-digit tail. With the dereferences inline the divu/mflo pair and the subu/andi/sll tail are instruction-identical.
// Also measured WORSE: pId/pValue as declaration initialisers (91.88 / 1216 / 304); pValue declared before pId (95.28 / 1224 / 99). Preset re-screened on this body: 2.7.2 95.22, cdk 83.52, 2.6.0 -G0 95.30, so 2.6.0 -O2 -G8 stays right.
// REMAINING, named: (1) the param-to-s-reg mapping is mirrored - retail s0=arg0, s1=arg2, s2=arg1 and spills them to 0x68/0x70/0x78 in that order, this body s0=arg1, s2=arg0, so arg0 lives at 0x78 and every reload of it differs; i and started are mirrored with it (retail i=s6, started=s5); (2) the missing 4 bytes is one nop - retail's tileRect preheader reads 'lhu t1,0x80(sp); nop; sh t1,0x3A(sp)' with 'addiu a0,sp,0x38' formed before it, this body forms a0 in that slot, so it is an instruction short and can never link; (3) slot 0x80 is written with sw in the prologue, read lhu twice, and RMW'd with lw/sw at the loop tail - two views of one slot that no single local gives (the u16 y with y += 0x10 version is 83.10); (4) the pBufs plus i address is formed before the BattleAllocTextBuffer call here and after it in retail; (5) the final g_BattlePrimStartIndex block is a v0/v1 tie. Permuter: four runs in earlier rounds (5255 down to 1482, and that last candidate cached a pointer and was wrong code).
// ROUND 627 re-measured this body live: 95.30% / 1224 bytes / 306 insns against retail's 1228 / 307 - unchanged, and the 4-byte deficit is still the single nop.
// NEW, measured dead: the bzero/alloc pair written as one embedded assignment in the call argument ('pSlot = pBufs + i; bzero(*pSlot = BattleAllocTextBuffer(0x1B), 0x30C);') is BYTE-IDENTICAL to the two-statement form (95.29 / 87 lines) - the pBufs+i address is still formed at the block head, before 'move a0,v0', where retail forms it after 'li a1,0x30c'.
// Sharpened reading of residual (2): retail's tileRect preheader begins 'addiu a0,sp,0x38 / lui a1 / lw a1 / li 0x380 / sh 0x38(sp) / lhu t1,0x80(sp) / nop', i.e. its RTL materialises the RECT address BEFORE the field stores are emitted, so reorg has nothing to steal into the load's delay slot; every sp-relative spelling (this body's included) leaves the address to the call's argument setup, which reorg pulls into that slot - hence 306 insns and no link. Nothing that keeps the sp-relative stores can move it.
// ROUND 683 re-measured live: 95.30% / 1224 bytes / 306 insns, unchanged. CLOSED residual (3)
// (the word-store/halfword-read slot at 0x80) with the lever that names it: two s32 y
// locals (`yTile = 0x100` / `yGlyph = 0x102`, `+= 0x10` at the tail, used for the five
// rect y stores) measure 89.11% / 1212 bytes / 303 insns - the reads stay `lw t1,0x70(sp)`
// (frame grows, the arg homes move) and the yTile spill slot is not 0x80, exactly the
// round-654 finding in tools/rounds/levers.md
// (a-word-store-read-as-a-halfword-needs-the-subreg-fold-not-a-word-local): the `lhu` is
// reload's HImode-subreg fold of a spilled word, not a property of the local's type, and
// a u16 local gives two `sh` in its place (measured in an earlier round at 83.10). Do not
// re-brief residual (3); (1), (2), (4), (5) stand as written above.

// ROUND 689 re-measured this body LIVE (un-parked, real compile): 95.30 percent, 1224 bytes / 306
//    insns against retail's 1228 / 307, 87 differing lines, frame 0xB0 - unchanged.
//    NEW, and it closes the nop residual's ATTRIBUTION: retail's two rect blocks that load y from
//    the word slot (0x38 tile, 0x40 strip) have the SAME instruction multiset as this body (x store,
//    the y load, w, h, the call-setup addiu) - the only difference is the load's MODE. Retail's
//    `lhu t1,0x80(sp)` cannot be followed by the `sh t1` that uses t1, so its delay slot must be a
//    nop and its call-setup `addiu a0,sp,0x38` stays at the block head; our `lw t1,0x80(sp)` lets
//    reorg pull that same addiu into the slot. So the missing 4 bytes is DOWNSTREAM of the reload
//    mode (residual 3), not a separate sched2 placement problem - do not chase the addiu.
//    Measured dead on this body: `(u16)` casts on the two y stores are BYTE-IDENTICAL (95.30 /
//    1224 / 306), so the HImode view is not castable from source either; tileRect's fields written in
//    retail's emitted order (x, w, h, y) = 94.59 / 1224 / 91 lines, so x,y,w,h source order stands;
//    `pId = arg1; pValue = arg2;` moved to the top of the body = 91.88 / 1216 / 304, i.e. exactly the
//    declaration-initialiser spelling, and it is the LATE assignment that produces the three
//    0x68/0x70/0x78 param homes. Four scored runs this round, no new best: parked.
// ROUND 727 (redo lane) re-measured this body live: 95.30% / 1224 bytes (retail 1228) / 306 insns (307) / 87 differing lines - unchanged. twin_for: no twin. THE BLOCK-BOUNDARY LEVER (empty do/while(0)) MEASURED HERE, four placements: between the alloc and bzero - BYTE-IDENTICAL (95.30/87); between bzero and the tileRect block - BYTE-IDENTICAL; between 'tileRect.y = i*16+0x100' and 'tileRect.w = 0x1B' - 95.06 / 1220 / 305 / 92 lines; between 'tileRect.h = 0x10' and the BattleLoadImageAndSync call - 90.69 / 1224 / 139 lines. So the barrier does bite in this function, but only at the rect-block/call boundary and only downward: the good interleave (a1 load, then all four field stores, then the address materialisation pulled into the lhu's slot) is exactly what retail has, and separating the stores from the call setup destroys it. A 'RECT *pTile = &tileRect' local inserted before the stores and used as the call's argument is BYTE-IDENTICAL to &tileRect (cc1 folds it), and so is writing all four fields THROUGH it ('pTile->x = 0x380; ...') with pTile passed to the call - i.e. cc1 re-forms every store sp-relative and leaves the address to the call setup, so the address's early position in retail cannot be bought from source either way. Residuals (1) mirrored s-reg set, (2) the 4-byte nop downstream of the lw-vs-lhu reload mode, (4) the pBufs+i address formed 3 insns early, (5) the final v0/v1 tie all stand as written above; (3) is closed in levers.md (a-word-store-read-as-a-halfword-needs-the-subreg-fold-not-a-word-local). Stopped on the STOP RULE: no new best after four scored runs.
// ROUND 747 (redo lane) re-measured this body LIVE (un-parked, real compile): 95.30% / 1224 bytes / 306 insns against retail's 1228 / 307, 87 differing lines, frame 0xB0 - unchanged. twin_for: no twin. NEW, measured dead: the two param-to-local copies written in the OTHER order ('pValue = arg2; pId = arg1;') = 95.26 / 1224 / 306 / 91 lines, so the emission order a1-then-a2 is confirmed right. Diagonal on the mirrored s-reg set (residual 1): retail saves/copies in DESCENDING register order (sw s2,0x90/move s2,a1 then s1 then s0) and allocates arg0->s0, arg2->s1, arg1->s2, while this body copies in the SAME source order (a1,a2,a0) to ASCENDING s0,s1,s2 (arg1->s0). The two agree on arg2->s1, so only the arg0/arg1 pair is swapped, and since gcc hands the first-picked allocno the lowest free callee-saved register that difference is a ref-count bucket, not a spelling: arg0's truncated qty has ~2 refs here and cannot be raised (retail dereferences g_BattleSlotTextIndex only once per iteration) and arg1's cannot be lowered without changing instructions, so the assignment is not reachable from source. Residuals (2) 4-byte nop downstream of the lw-vs-lhu reload mode, (4) pBufs+i formed 3 insns early, (5) final v0/v1 tie all stand; (3) stays closed by a-word-store-read-as-a-halfword-needs-the-subreg-fold-not-a-word-local. Two scored runs this round, no new best: parked. Not a permuter candidate (95.30 < 99); four permuter runs in earlier rounds (5255 -> 4281 -> 3657 -> 1547 -> 1482, the last candidate wrong code).
/*
void func_800930AC(u8 arg0, u8 *arg1, u16 *arg2) {
    RECT glyphRect;
    RECT onesRect;
    RECT tensRect;
    RECT tileRect;
    RECT secondRect;
    RECT rect;
    u8 *pBufs[4];
    u8 **pSlot;
    u16 divisors[3];
    u8 *pId;
    u8 *pSlotText;
    u16 *pCur;
    u16 *pValue;
    u8 started;
    u8 digit;
    u16 onesDigit;
    s32 i;
    s32 j;

    divisors[0] = 1000;
    divisors[1] = 100;
    divisors[2] = 10;
    BattleAllocPacketPrimitives();
    BattleLoadActionRowGraphics();
    g_BattleTextWorkspace = BattleAllocTextBuffer(0x39);
    bzero(g_BattleTextWorkspace, MENU_ITEM_DESC_IMAGE_BUFFER_SIZE);
    rect.x = 0x3C0;
    rect.y = 0;
    rect.w = 0x3C;
    rect.h = 0xD;
    BattleLoadImageAndSync(&rect, g_BattleTextWorkspace);
    pId = arg1;
    pValue = arg2;
    for (i = 0; i < 4; i++) {
        *(pSlot = pBufs + i) = BattleAllocTextBuffer(0x1B);
        bzero(*pSlot, 0x30C);
        tileRect.x = 0x380;
        tileRect.y = i * 16 + 0x100;
        tileRect.w = 0x1B;
        tileRect.h = 0x10;
        BattleLoadImageAndSync(&tileRect, g_BattleTextWorkspace);
        started = 0;
        if (*pId != 0xFF) {
            pSlotText = &g_BattleSlotTextIndex[arg0 * 0x170];
            SystemRenderStringEntry(GetStringEntryFromBank34(*pSlotText * BATTLE_SLOT_COMMAND_COUNT + i),
                                    *pSlot, 0x1B, 0);
            glyphRect.x = 0x380;
            glyphRect.y = i * 16 + 0x102;
            glyphRect.w = 0x1E;
            glyphRect.h = 0xD;
            BattleLoadImageAndSync(&glyphRect, *pSlot);
        }
        secondRect.x = 0x3C0;
        secondRect.y = i * 16 + 0x100;
        secondRect.w = 0x1B;
        secondRect.h = 0x10;
        BattleLoadImageAndSync(&secondRect, g_BattleTextWorkspace);
        pCur = pValue;
        for (j = 0; j < 3; j++) {
            tensRect.x = 0x3C0 + j * 2;
            tensRect.y = i * 16 + 0x102;
            tensRect.w = 6;
            tensRect.h = 0xD;
            digit = *pCur / divisors[j];
            if (digit != 0 || started != 0) {
                BattleLoadImageAndSync(&tensRect, g_BattleDigitImageBuffers[digit]);
                started = 1;
                *pCur -= digit * divisors[j];
            } else {
                BattleLoadImageAndSync(&tensRect, g_BattleTextWorkspace);
            }
        }
        onesRect.x = 0x3C6;
        onesRect.y = i * 16 + 0x102;
        onesRect.w = 6;
        onesRect.h = 0xD;
        if (*pId != 0xFF) {
            onesDigit = *pValue % 10;
            BattleLoadImageAndSync(&onesRect, g_BattleDigitImageBuffers[onesDigit]);
        } else {
            BattleLoadImageAndSync(&onesRect, g_BattleTextWorkspace);
        }
        pValue++;
        pId++;
    }
    pSlot = pBufs;
    for (i = 0; i < 4; i++) {
        HeapFree(*pSlot++);
    }
    HeapFree(g_BattleTextWorkspace);
    *(u16 *)(g_BattleGraphicsWork->pPacketPrims + ((s32 *)g_BattlePrimStartIndex)[0] * 0x28 + 0xE) = g_SystemPalette1;
    BattleSetPolyFT4Rect((POLY_FT4 *)(g_BattleGraphicsWork->pPacketPrims + *(volatile s32 *)g_BattlePrimStartIndex * 0x28),
                         0x94, 0x54, 0, 0, 0x60, 0x40);
    BattleSetPolyFT4Rect((POLY_FT4 *)(g_BattleGraphicsWork->pPacketPrims +
                                     (((s32 *)g_BattlePrimStartIndex)[0] * 0x28 + 0xA0)),
                         0xFC, 0x54, 0, 0, 0x20, 0x40);
    g_BattleGraphicsWork->pPacketPrims[0x668] = g_BattlePrimStartIndex[0];
    g_BattleGraphicsWork->pPacketPrims[0x669] = 1;
    g_BattleDisplayState->unkB7 = 4;
}*/
INCLUDE_ASM("asm/battle/nonmatchings/main/misc17", func_800930AC);

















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
// 92.10% (1560 bytes against retail's 1588, 390 insns against 397, frame 0xA8
//    against retail's 0xB0, vars 0x60 against 0x68).
//    ROUND 541 FIND: a dead `u_long pad[2];` declared immediately after stripRect and
//    BEFORE bufs puts bufs at 0x50, places 0x58, weaponIds 0x60 and counts 0x68 - exactly
//    retail's homes - and takes the differing-line count from 227 to 195 (92.06 -> 92.10).
//    So retail's unused 0x48..0x4F slot is a real 8-byte local sitting between the rects
//    and bufs; declared after counts it lands after counts and buys nothing. The same
//    declaration with the pad absent is the old 92.06 body (frame 0xA0).
//    REMAINING, named: retail keeps rowY in fp and homes THREE loop-carried values -
//    digitY 0x70, ofs 0x78 (a copy of countOfs stored once per row, reloaded per j),
//    countOfs 0x80 (its own home, += 2 at the tail) - while this body spills only TWO
//    (rowY 0x70, digitY 0x78), so vars is 8 short and the allocator has a spare register.
//    Retail also reloads bufs[i] (`lw $a1,0($s0)`) after GetWeaponName/SystemRenderStringEntry
//    where this body keeps the value in a register - the local array escapes in retail's
//    source, so a shape that takes the address of bufs is the next thing to try.
//    MEASURED BEFORE (round 489/476): s32 ofs + s32 digitY copies read through ofs = 90.20,
//    1600 bytes, frame 0xB8 (spills the right three slots in the wrong order plus two
//    &counts slots); the same reading the tensRect digit through countOfs = 92.06, 1560
//    bytes; retail's RECT declaration order = 87.56 at exactly 1588 bytes/397 insns/0xB0.
//    Preset confirmed right: 2.7.2 89.42, cdk 73.36, -O3 == -O2.
//    ROUND 544: the named next axis (a live copy of the counts base) WORKS for the frame but
//    costs instructions. A `u8 *pCounts = (u8 *)counts;` local read only by the tensRect digit
//    makes cc1 save fp and frame 0xB0 with all ten saved registers - the PROLOGUE and EPILOGUE
//    become instruction-identical - at 90.53 (1600 bytes, 400 insns); reading both j-loop sites
//    through it is 89.87 (1604/401, prologue also identical) and reading all three is 90.95
//    (1568/392, frame 0xA8 again). So the extra register retail spends is one more live value in
//    the source, but every spelling tried spills the WRONG value: ours puts rowY in memory and
//    keeps digitY in a register where retail keeps digitY at 0x70, ofs at 0x78 and countOfs at
//    0x80 and rowY in fp. Dropping `ofs` (reading countOfs in the j loop) is 90.95 too, and with
//    the counts base spelled three ways cc1 spills the SAME derived pointer into two slots
//    (0x78 and 0x80) plus an extra lw/sw pair. Untried: a source value that is live across the
//    two calls in the preheader and is NOT an address of a local.
//    ROUND 630: retail's own RECT order (nameRect declared first, so its slot is 0x20 and
//    tensRect's 0x28) is 87.21%, 1596 bytes, 399 insns, frame 0xC0 - declaring nameRect first
//    makes cc1 spill the ADDRESSES of three rects (addiu t1,sp,40 / sw; addiu t1,sp,32 / sw;
//    addiu t1,sp,104 / sw), so the 0x20/0x28 slot swap is not reachable by declaration order and
//    the 92.10 body keeps tensRect at 0x20 on purpose.
//    The whole 28-byte / 7-insn deficit IS the countOfs spill traffic retail has (sw $zero,0x80
//    in the preheader; lw 0x80 + sw 0x78 per row; lw/addiu/sw 0x80 at the tail; lw 0x80 in the
//    tensRect block): this body strength-reduces counts+countOfs into a walking pointer
//    ($s8 += 2), which is exactly the register retail spends on the spill. Spill choice is
//    priority-driven, not declaration-order-driven: rowY gets 0x70 here although textY is
//    declared first, so reordering the scalars is a no-op - the next round must change WHICH
//    values are live (ref counts), not their order.
//    ROUND 631: the two memory offsets are NOT a loop.c strength reduction. Spelling the row
//    loop with a goto (no NOTE_INSN_LOOP_BEG, so loop.c does nothing) is 90.46, 1560/390 -
//    cc1 then keeps countOfs in a register ($s8) and re-forms sp+0x68+countOfs per row, so the
//    fold is copy propagation, not the loop optimiser. Swapping which variable the j loop reads
//    (countOfs) and which the tensRect block reads (ofs) is 91.86, 1592/398. NOTE that retail's
//    slot 0x48..0x50 is never accessed by any instruction yet is reserved, so retail's allocator
//    spilled FOUR pseudos (the 0x48 hole, digitY 0x70, ofs 0x78, countOfs 0x80) against this
//    body's two, and retail's $fp holds rowY where ours holds the derived counts pointer (two
//    registers, $s8 and $s3, for one address). The whole 28-byte deficit is 0x78/0x80 traffic.
//    Next axis: a source with ~2 more live values in the row loop than any spelling tried; no
//    construct in the asm accounts for them, so read the tensRect/j-block operands again.
// ROUND 668 re-measured this body LIVE (un-parked, real compile): 92.10%, 1560 bytes / 390 insns
//    against retail's 1588 / 397, frame 0xA8 with vars 0x60 against retail's 0xB0 / 0x68, 195 differing
//    lines. Nothing about the residual moved since rounds 416/476/541/630/631: retail spills digitY 0x70,
//    ofs 0x78 and countOfs 0x80 as three separate row-loop pseudos and keeps rowY in the $fp register,
//    while this body spills rowY 0x70 and digitY 0x78 and spends the ninth callee-saved register on the
//    strength-reduced counts+ofs pointer, so the whole 28-byte / 7-insn deficit is spill priority on the
//    same nine-register budget. lever.py axes on this function are all closed already (416 phantom slot
//    and the ofs copy propagating away, 476 retail RECT order = exact 1588/397/0xB0 but 87.56, 541 the pad
//    on the highest body, 544 pCounts fixes the prologue at 90.53, 630 goto defeats loop.c at 90.46 but
//    keeps countOfs in $s8, 631 the j/tensRect variable swap at 91.86). Presets screened and correct:
//    2.7.2 89.42, cdk 73.36, -O3 == -O2. At 92.10 the permuter threshold (99%) is not met, so no run.
//    Re-read the tensRect/j-block operands for the two missing live values the old note asked for and
//    found no fifth construct: retail's only extra source-visible values are the ofs copy and countOfs's
//    own home, and every spelling of them has already been measured. Parking the measured best.
// ROUND 688 (park lane): un-parked and re-measured LIVE on this exact body - 92.10 percent, 1560 bytes / 390 insns
//    against retail's 1588 / 397, frame 0xA8 with vars 0x60 against retail's 0xB0 / 0x68, 195 differing lines. Unchanged.
//    NEW, and the reason the existing diagnosis is now exact: retail's callee-saved map and stack layout, decoded from
//    the stub, is the SAME nine registers ours uses with THREE spills where ours has one.
//      retail registers: $fp=rowY (0x100, addiu 0x10 per row, only uses are tileRect.y 0x3A and stripRect.y 0x42),
//      $s7=textY (0x102, nameRect.y 0x22 and tensRect.y 0x2A), $s6=drawn, $s5=i, $s4=digitX (0x3C0, addiu 2),
//      $s3=j, $s2 = &counts-ofs address RE-FORMED inside the j loop (addiu v0,sp,0x20 / addu s2,t1,v0 with
//      t1 = lw 0x78(sp), then lhu 0x48(s2) = counts at sp+0x68), $s1 = places address re-formed per iteration
//      (sll v1,s3,1 / addu s1,v1,sp+0x20 / lhu 0x38(s1)), $s0 = bufs+i*4 (sp+0x50).
//      retail stack: 5 rects 0x20/0x28/0x30/0x38/0x40, pad 0x48, bufs 0x50, places 0x58, weaponIds 0x60,
//      counts 0x68, digitY 0x70, ofs 0x78, countOfs 0x80. The three spilled pseudos are digitY, ofs and countOfs, and
//      digitY (lhu 0x70 at the top of every j iteration) and ofs (lw 0x78 in the j loop) are both RELOADED per
//      iteration, i.e. retail's inner loop really did run out of registers.
//      ours: $s8 = counts+countOfs strength-reduced pointer (addiu s8,s8,2 in the latch), rowY spilled and stepped in
//      memory, digitY and ofs in registers. So retail carries roughly two more live pseudos across the j loop than any
//      spelling tried here, and the deficit is NOT reachable by reordering: it needs two extra genuinely live values.
//    All axes from rounds 416/476/541/544/630/631/668 remain closed (see the history above); at 92.10 the permuter
//    threshold is not met, so no run. Presets re-checked in earlier rounds: 2.7.2 89.42, cdk 73.36, -O3 == -O2.
/*
void func_80093B08(u8 arg0) {
    RECT tensRect;
    RECT nameRect;
    RECT digitRect;
    RECT tileRect;
    RECT stripRect;
    u_long pad[2];
    void *bufs[2];
    u16 places[2];
    u8 weaponIds[2];
    u16 counts[2];
    s32 textY;
    s32 rowY;
    s32 countOfs;
    s32 ofs;
    s32 digitY;
    s32 i;
    s32 j;
    s32 digit;
    s32 digitX;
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
        textY = 0x102;
        rowY = 0x100;
        countOfs = 0;
        for (i = 0; i < 2; i++) {
            bufs[i] = BattleAllocTextBuffer(0x1B);
            bzero(bufs[i], 0x30C);
            tileRect.x = 0x380;
            tileRect.y = rowY;
            tileRect.w = 0x1B;
            tileRect.h = 0x10;
            BattleLoadImageAndSync(&tileRect, g_BattleTextWorkspace);
            drawn = 0;
            if (weaponIds[i] != 0) {
                SystemRenderStringEntry(GetWeaponName(weaponIds[i]), bufs[i], 0x1B, 0);
                nameRect.x = 0x380;
                nameRect.y = textY;
                nameRect.w = 0x1E;
                nameRect.h = 0xD;
                BattleLoadImageAndSync(&nameRect, bufs[i]);
            }
            digitX = 0x3C0;
            digitY = textY;
            stripRect.x = 0x3C0;
            stripRect.y = rowY;
            ofs = countOfs;
            stripRect.w = 0x1B;
            stripRect.h = 0x10;
            BattleLoadImageAndSync(&stripRect, g_BattleTextWorkspace);
            for (j = 0; j < 2; j++) {
                digitRect.x = digitX;
                digitRect.y = digitY;
                digitRect.w = 6;
                digitRect.h = 0xD;
                digit = *(u16 *)((u8 *)counts + ofs) / places[j];
                if ((u8)digit != 0 || drawn != 0) {
                    BattleLoadImageAndSync(&digitRect, g_BattleDigitImageBuffers[(u8)digit]);
                    *(u16 *)((u8 *)counts + ofs) -= (u8)digit * places[j];
                    drawn = 1;
                } else {
                    BattleLoadImageAndSync(&digitRect, g_BattleTextWorkspace);
                }
                digitX += 2;
            }
            tensRect.x = 0x3C4;
            tensRect.y = textY;
            tensRect.w = 6;
            tensRect.h = 0xD;
            BattleLoadImageAndSync(&tensRect, weaponIds[i] != 0
                                                    ? g_BattleDigitImageBuffers[*(u16 *)((u8 *)counts + countOfs) % 10]
                                                    : g_BattleTextWorkspace);
            textY += 0x10;
            rowY += 0x10;
            countOfs += 2;
        }
        for (i = 0; i < 2; i++) {
            HeapFree(bufs[i]);
        }
        HeapFree(g_BattleTextWorkspace);
        ((POLY_FT4 *)(g_BattleGraphicsWork->pPacketPrims + (((s32 *)g_BattlePrimStartIndex)[0] * 0x28)))->clut =
            g_SystemPalette1;
        BattleSetPolyFT4Rect((POLY_FT4 *)(g_BattleGraphicsWork->pPacketPrims +
                                         ((s32 *)g_BattlePrimStartIndex)[0] * 0x28),
                             0xA0, 0xAC, 0, 0, 0x60, 0x20);
        BattleSetPolyFT4Rect((POLY_FT4 *)(g_BattleGraphicsWork->pPacketPrims +
                                         (((s32 *)g_BattlePrimStartIndex)[0] * 0x28 + 0xA0)),
                             0x104, 0xAC, 0, 0, 0x18, 0x20);
        g_BattleGraphicsWork->pPacketPrims[0x668] = g_BattlePrimStartIndex[0];
        g_BattleGraphicsWork->pPacketPrims[0x669] = 1;
        BattleInitSlotGraphics(0, 0x98, 0xA8, 0x8C, 0x28, 0, 1);
        g_BattleDisplayState->unkB7 = 5;
        ((u8 *)g_BattleDisplayState)[0x8E] = 1;
    }
}*/
INCLUDE_ASM("asm/battle/nonmatchings/main/misc17", func_80093B08);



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
