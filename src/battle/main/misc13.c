#include "common.h"
#include "battle/actor.h"
#include "main/game.h"
#include "psyq/libgpu.h"

// The hp, mp and fuel amounts BattleFillSlotEffectAmounts fills, in that order
// (battle/main/misc19_r2.c): BattleBeginActorStatAnimation queues one action per
// non-zero entry.
#define BATTLE_EFFECT_AMOUNT_COUNT 3
// The queue's command key: BattleClearCommandSlots clears these bytes and
// BattleCheckCommandKeyStatusBit compares them against a command row's.
#define BATTLE_COMMAND_KEY_LENGTH 7
// Command byte of a slot that holds no command: BattleClearCommandSlots and
// BattleInitSlotRowsForActor store it, BattleCheckActorCommandAvailable refuses to
// index through it (queued commands are 0xF4-0xFD, see battle/main/misc4.c).
#define BATTLE_COMMAND_NONE 0xFF
// Command id that goes with a slot's action: BattleAdvanceCommandStep writes it into
// g_BattleCommandSlotIds beside the slot mask (battle/main/misc15.c names the same byte).
#define BATTLE_COMMAND_ID_SLOT 0xF3
// Bit of a command row's flags word (D_800CCD1C, read as BattleCommandRow below) that marks
// the row as already queued; BattleAdvanceCommandStep only records its command when set.
#define BATTLE_COMMAND_ROW_FLAG_QUEUED 0x800
// The command slot rows BattleCheckCommandKeyStatusBit walks (g_BattleCommandSlotRows):
// one per key a queued command can match, the found-row ladder below counting down
// from the last of them.
#define BATTLE_COMMAND_SLOT_COUNT 13
// The rows of the 0x48-byte command record table BattleInitSlotRowsForActor clears.
#define BATTLE_COMMAND_RECORD_COUNT 32
// Bytes of one command column's row text buffer: the size BattleAllocTextBuffer is asked for
// each of the three g_BattleSlotTextBuffers.
#define BATTLE_COMMAND_TEXT_BUFFER_SIZE 30
// The text buffers a command column draws through, and the rows each one holds:
// a drawn row picks its buffer with g_BattleSlotTextBuffers[row / BATTLE_TEXT_ROWS_PER_BUFFER].
#define BATTLE_COMMAND_TEXT_BUFFER_COUNT 3
#define BATTLE_TEXT_ROWS_PER_BUFFER 2
// The most steps a linear move takes in one frame: BattleSetupLinearMove rolls
// g_BattleLerpStepsPerFrame from 1 to it.
#define BATTLE_LERP_STEPS_PER_FRAME_MAX 8
// The last step index g_BattleCommandQueue's step counter walks through.
#define BATTLE_COMMAND_STEP_MAX 8
// The battle slots func_80085618 steps and how many of them are character slots
// (BattleReleaseCharSlot is called for the rest).
#define BATTLE_ACTIVE_SLOT_COUNT 11
#define BATTLE_CHAR_SLOT_COUNT 3
// The digit sprite ids func_80086C88 blits as a slot's value, and the id that means
// "this digit is blank".
#define BATTLE_VALUE_DIGIT_COUNT 4
#define BATTLE_VALUE_DIGIT_NONE 0xFF

extern u8 *g_BattleCommandQueue;
extern u8 *g_BattleCommandSlotRows[];
extern u8 *g_BattleCommandStatusBytes[];
extern u8 *g_BattleDisplayState;
extern u8 g_BattleSlotRecords[];
extern u8 g_BattleCharSlotUsage[];
extern u16 g_BattleStateFlags;
extern u8 g_BattleSlotEnabledFlags[];
extern u8 g_BattleSlotCurveRunning;
extern u16 g_BattleSlotFlag8000Mask;
extern u16 g_BattleSlotFlag8000MaskWord[] __asm__("g_BattleSlotFlag8000Mask");
extern u16 g_BattleActionSlotMask;
extern u16 g_BattleActionStateFlags;
extern u16 g_BattleActionParam;
extern u8 g_BattleActionActorSlot;
extern u8 g_BattleActionSlotIndex;
// One 0x48-byte row of the command record table at g_BattleCommandRecords: the
// queueing actor's slot at +0xD, the row's slot mask at +0 and the command byte at
// +0x31 (BATTLE_COMMAND_NONE while the row is empty).
typedef struct {
    /* 0x00 */ u16 slotMask;
    /* 0x02 */ u8 unk2[0xB];
    /* 0x0D */ u8 actorSlot;
    /* 0x0E */ u8 unkE[0x16];
    /* 0x24 */ u16 param; // the queued command's argument word, read per the command byte at +0x31
    /* 0x26 */ u8 unk26[0xB];
    /* 0x31 */ u8 command;
    /* 0x32 */ u8 unk32[0x16];
} BattleCommandRecord; // Size: 0x48

// The word at +0 of one 0x170-byte command row (D_800CCD1C): bit 0x800 marks a row
// whose action is already queued.
typedef struct {
    /* 0x000 */ u16 flags;
    /* 0x002 */ u8 unk2[0x16E];
} BattleCommandRow; // Size: 0x170

// The active/accessory pair of effect flag words: one row of the five the slot
// entry carries, each active word at +0 and the accessory-granted copy of the same
// bits at +0x2 (include/battle/actor.h, BattleTableEntry's activeEffectFlags).
typedef struct {
    /* 0x0 */ u16 active;
    /* 0x2 */ u16 accessory;
} BattleSlotEffectFlags; // Size: 0x4

// The 0x170-byte battle slot entry as the stat display reads it: the hp pair at +0
// and the five active-effect words from +0x30. The rest of the entry is
// BattleSlotEntry in src/battle/main/misc8.c.
typedef struct {
    /* 0x000 */ s16 hp;
    /* 0x002 */ u16 maxHp;
    /* 0x004 */ s16 unk4;
    /* 0x006 */ u16 unk6;
    /* 0x008 */ u8 unk8[0x28];
    /* 0x030 */ BattleSlotEffectFlags activeEffects[5];
    /* 0x044 */ u8 unk44[0x4C];
    /* 0x090 */ u16 unk90;
    /* 0x092 */ u16 unk92;
    /* 0x094 */ u8 unk94[0x24];
    /* 0x0B8 */ s32 unkB8;
    /* 0x0BC */ s32 unkBC;
    /* 0x0C0 */ u8 unkC0[0x14];
    /* 0x0D4 */ u16 unkD4;
    /* 0x0D6 */ u8 unkD6[0x9A];
} BattleSlotStatEntry; // Size: 0x170

extern BattleCommandRecord g_BattleCommandRecords[];
extern BattleSlotStatEntry g_BattleSlotEntriesBase[];
extern u8 g_BattleSoundEnabled;
extern u8 g_BattleSlotDisplayInitialized;
extern u8 g_BattleSlotFlags[];
extern u8 D_800C3EB5[];
extern u8 D_800D301D[];
extern u8 g_BattleSlotPositions[];
extern u8 D_800C3EC0[];
extern u8 *g_BattleSlotParamTable;
extern u8 D_800C48EC[];
extern u8 D_800C48EE[];
extern u8 D_800C48F0[];

extern void BattleApplySlotCurve(u8);
extern void func_80085618(u8);
extern void BattleInitActiveSlotActions(u16);
extern void BattleRunCurrentActionRow(void);
extern s32 BattleSlotBitMask(u8);
extern void BattleDrawCommandRowSprites(void);
extern s32 func_800877E0(s32, s32);
extern s32 BattleFindMinValueOtherSlot(s32);
extern void BattleInitActorSlotAnimation(s32, s32, s32, s32);
extern u8 BattleSlotBitMaskInverted(u8);
extern s32 BattleFillSlotEffectAmounts(u8, s32 *);
extern s32 func_80086028(u8, s32, s32, u8, u32 **, u8);
extern void BattleClearSlotCurveEntry(void);
extern void BattleAttachActorAnimScripts(u8, s32, s32, s32);
extern u8 g_BattleActorCommandIds[];
extern u16 g_BattleCommandRows[];
extern u8 *g_BattleGraphicsWork;
extern u8 g_BattlePrimStartIndex[];
extern u8 *g_BattleSpriteColumnWork;
// Partial view of the sprite column draw buffer g_BattleSpriteColumnWork points at:
// 0x50 bytes of prim per package in each list's area, then the per-list package counts
// and the prim index each list was built at. (battle/main/misc2.c has the full view.)
typedef struct {
    /* 0x0000 */ u8 unk0[0x5640];
    /* 0x5640 */ u8 commandRowArea[0x640]; // prims of the lists a command row's sprites go in
    /* 0x5C80 */ u8 statusArea[0xF0];      // prims of the list the status digits go in
    /* 0x5D70 */ u8 packageCount[0x13];    // packages each list holds
    /* 0x5D83 */ u8 primStart[0x13];       // prim index each list was built at
    /* 0x5D96 */ u8 unk5D96[0xE];
} BattleSpriteColumnBuffer; // Size: 0x5DA4
// the same object as g_BattleSpriteColumnWork, seen as its lists
extern BattleSpriteColumnBuffer *g_BattleSpriteColumns __asm__("g_BattleSpriteColumnWork");
extern u8 g_BattleSlotSpriteColumnIds[];
extern void BattleSetPrimGrey80BlendAdd(u8 *);
extern void BattleSetPrimGrey80BlendSub(u8 *);
extern s32 GetStringEntryFromBank(s32, s32);
extern void func_80076D58(u8 *, u8, u8);
extern void BattleSetPolyFT4RectH13(POLY_FT4 *, u16, u16, u8, u8, u8);
extern s32 SystemRenderStringEntry(u8 *, void *, s32, s32);
extern s32 BattleDrawSpritePackage(s32, s32, s16, s16);
extern u8 g_BattleSlotTextIndex[];
extern u8 g_BattleValueDigitSpriteIds[];
extern u8 *g_BattleDigitImageBuffers[];
extern void *GetStringEntryFromBank1C(s32, s32);
extern void BattleParseNumberToDigits(s32);
extern void BattleLoadImageAndSync(RECT *, u_long *);
extern u8 g_BattleCommandCharIndex[];
extern u8 g_BattleActorCharIds[];
extern u8 g_BattleCommandStatusMasks[];
extern s32 BattleMaskHasStatusBit(s32, u8);
extern s32 g_BattleLerpStartX;
extern s32 g_BattleLerpStartY;
extern s32 g_BattleLerpTargetX;
extern s32 g_BattleLerpTargetY;
extern s32 g_BattleLerpStepX;
extern s32 g_BattleLerpStepY;
extern u8 g_BattleLerpDirX;
extern u8 g_BattleLerpDirY;
extern s32 g_BattleLerpStepsPerFrame;
extern s32 g_BattleLerpFracX;
extern s32 g_BattleLerpFracY;
extern u8 g_BattleLerpDone;
extern u8 GameRandomByteRange(s32, u8);
extern s32 BattleMaskHasSlotBit(s32, u8);
extern u8 g_BattleCommandCodes[];
extern u8 g_BattleCommandSlotIds[];
extern u8 g_BattleCommandStepTable[][3];
extern BattleCommandRow D_800CCD1C[];
extern BattleTableEntry g_BattleWorkBlock[];
extern void func_80087EDC(u8, u8);
extern void func_800881B8(s32, s32);
extern void BattleSetSlotRegistersFromActor(u8, u8);
extern s32 BattleScriptScanForOpcode62(u8);
// The three text buffers one command column renders its rows through: allocated per
// draw, handed to func_80086028 in pairs, freed at the end.
extern u_long *g_BattleSlotTextBuffers[BATTLE_COMMAND_TEXT_BUFFER_COUNT];
extern u8 g_BattleSlotConditions[];
extern void *BattleAllocTextBuffer(s32);
extern s32 func_80086C88(u8, s32, s32, u8, u_long **);
extern void HeapFree(void *);
extern s32 BattleUpdateFrame(void);

/* PARKNOTE 60.72%, 1172 bytes (retail 1196 = 299 insns, 6 short): every arm's shape,
   load widths, call sites and the two queue-store groupings below are retail's; the
   residual is the loop's INDUCTION VARIABLES. Retail keeps six (s0 = i*0x170 as a byte
   offset for the gp-relative per-slot symbols, s2 = i, s3 = g_BattleCommandRows +
   arg0*0x48 + i*2 as a u16 pointer with displacement 0, s4 = g_BattleCommandRows -
   0x138, s5 = g_BattleCommandRows - 0x130 + i*0x1C for the 0x1C-byte per-slot record,
   s6 = D_800CCDC4 + i*0x170 for the +0x90 word); this body gets four. Evidence that
   retail had ONE SYMBOL PER PER-SLOT FIELD, not one struct: the original object relocs
   D_800CCD36 (+2), D_800CCD38/3A (+4/+6), D_800CCDC4/C6 (+0x90/+0x92), D_800CCDEC
   (+0xB8), D_800CCDF0 (+0xBC), D_800CCE08 (+0xD4) with zero addend, plus
   g_BattleSlotEntries for the +0x30 word. Trying `extern u16 D_800CCDC4[]` +
   `D_800CCDC4[i * 0xB8]` is the untried lever: that strength-reduces to retail's s6
   pointer, while `g_BattleSlotEntriesBase[i].unk90` (this body) does not.
   Two other things retail shows that this body cannot spell from one struct:
   - the +0 and +4 words are read SIGNED (lh) in arms 0/5/7/8 and 1/9 but UNSIGNED
     (lhu) in cases 2, 3, 10 and 11, and the duration word likewise - the original
     must have had two typed aliases of each address; here that is the (s16 *) casts
     at the signed sites, and those casts are not the source's shape either.
   - the four stores at +0/+4/+0x90/+0xB8 go through s4 = g_BattleCommandRows - 0x138
     as `lui at,1 / addu at,s4,at / sh -0x71xx(at)` (base + 0x8E84..0x8F3C). That is
     gcc forming the address from an already-live nearby symbol; no plain
     `g_BattleSlotEntriesBase[i].field` reproduces it, so those 12 instructions differ
     however the fields are spelled.
   Verified while decoding, do not re-derive: cases 1/9 only decrement and do NOT store
   to the queue; case 3 only clamps and does NOT store to the queue (its two exits jump
   past .L80085A5C to the loop tail); cases 2/10/11 and both halves of 0/5/7/8 do;
   the 0x8000 test and the enabled test both continue without touching anything.
   Best body (60.72%); the arms' arm-order/queue-store split is right, so a rewrite only
   needs to change how the per-slot words are named and how the duration row is indexed. */
/* PARKNOTE 64.20%, 1140 bytes (retail 1196 = 299 insns; this body is 14 insns SHORT).
   Round 428 measured, from the 60.72% body below: hoisting the duration-row read into a
   walked pointer (`u16 *pRows = &g_BattleCommandRows[arg0 * 0x24]`, read pRows[i] /
   ((s16 *)pRows)[i]) took it to 63.97% / 1156 bytes, and hoisting the command id the same
   way (`u8 *pCmd = &g_BattleActorCommandIds[arg0 * 0x48]`, switch (pCmd[i])) to 64.20% /
   1140. That is retail own shape: s3 = rows + arg0*0x48 walked by 2 with `lh/lhu 0(s3)`,
   and fp = arg0*0x48 hoisted for the id read - without the pointer gcc re-forms the whole
   `(u8)arg0 * 0x48` per iteration (5 insns) and the row address per arm site (2 insns).
   The remaining 14 insns are three spelling problems, none of them tried:
   1. WIDTHS. This body still reads the two hp words as the struct u16 field and converts
      (lhu + sll 0x10 + sra 0x10, 4 extra insns at the arm 0 and arm 1 sites); retail has
      `lh` there and `lhu` in cases 2/3/10/11 - the same word. The fix is to declare
      BattleSlotStatEntry.hp and .unk4 as `s16` (arm 0/1 then load lh directly) and read
      them as `*(u16 *)&...hp` at the unsigned sites (a cast lvalue loads lhu with no
      conversion). Not done: it also feeds the matched BattleResetActorStatDisplay, so it
      needs a check_bin after the change.
   2. The unk90 word still gets a `la g_BattleSlotEntriesBase+144` base pointer in a saved
      register (retail reads it through s6 = D_800CCDC4 + i*0x170, a walked pointer, and
      STORES it through the s0 byte offset, i.e. two different bases for one address).
   3. retail derives the record byte and the three far stores from ONE base s4 = rows -
      0x138 (stepped by 0x170), with the record at 8(s4) stepped by 0x1C; this body uses a
      second `la g_BattleSlotRecords+4` pointer and %hi/%lo for the far stores.
   Everything else in the arms (queue-store split, case 1/9 and case 3 not storing, the
   two ori 0x8000 chains in retail order, both BattleReleaseCharSlot paths) is retail. */
/* PARKED 65.63%, 1140 bytes / 285 insns (retail 1196 / 299; 14 insns short).
//    Round 441 redo: un-parked and re-measured the 64.20% body, then took it to 65.63 in two
//    measured steps, both now in the body below.
//    1. 64.20 -> 65.51: the row base and the command-id read as byte arithmetic off the
//       symbol - `s32 ofs = arg0 * 0x48; pRows = (u16 *)((u8 *)g_BattleCommandRows + ofs);`
//       and `switch (*(u8 *)((u8 *)g_BattleActorCommandIds + ofs + i))`. That is retail's own
//       shape: fp/s8 holds arg0*0x48, s3 = ofs + rows, and the id read re-forms
//       lui/addiu of the symbol every iteration and then emits `addu v0,fp,v0; addu v0,v0,s2`
//       (tree sym+ofs then +i). A plain `arr[ofs + i]` emits the two addus the other way
//       round and through $at.
//    2. 65.51 -> 65.63: the two flag-word updates in the arm 0/5/7/8 sub-branches written as
//       `*(u16 *)((u8 *)g_BattleCommandRows + 0x900) |= BattleSlotBitMask(i)`. That IS retail:
//       the object has `lhu v1,0x900(s7); or; sh v1,0x900(s7)` there with NO relocation, while
//       the 0x8000 test above it reads the same word through a proper %hi/%lo reloc of
//       g_BattleSlotFlag8000Mask. One word, two spellings in one function.
//    NEW EVIDENCE, read off the OBJECT this round (objdump -dr expected/asm/battle/main/misc13.s.o,
//    not the .s): retail's four far stores carry NO relocation either, so no symbol spelling
//    can reproduce them - `lui at,0x1; addu at,s4,at; sh/sw -0x717C/-0x7178/-0x70EC/-0x70C4(at)`
//    are the hp/unk4/unk90/unkB8 stores at +0x8E84/+0x8E88/+0x8F14/+0x8F3C off s4, and
//    0x10000-0x70C4 is gcc's %hi/%lo split of a CONSTANT, i.e. the 1998 source added
//    compile-time offsets to a pointer it had derived from g_BattleCommandRows. s4 itself is
//    g_BattleCommandRows - 0x138 and s5 is - 0x130, i.e. -0x9C and -0x98 in u16 units: three
//    negative-index/offset spellings off that one anchor. 12 instructions are unreachable
//    with any symbol spelling and the frame/saved set follows from the rest.
//    Still unexplained, and the only path to 100: retail keeps the rows base in s7 across the
//    whole loop (frame 0x58, 10 saved registers) and forms every per-slot address from it,
//    where this body saves 8 (frame 0x48 today, 0x40 before step 2) and forms the flag word's
//    address once in the prologue (`addiu s6,v1,0x900`) instead of as a 0x900 displacement.
//    A spelling that keeps s7 live as the base (rather than a constant pointer) is what would
//    re-rank the allocator; nothing shippable found for it this round.
//    Also re-decoded, unchanged: the widths (hp/unk4 read `lh` in arms 0/5/7/8 and 1/9 and
//    `lhu` in 2/3/10/11 - the same words, so the original had two typed aliases), the
//    per-slot fields as separate %hi(sym)+s0 accesses with s0 = i*0x170 walked, and
//    `((u8 *)g_BattleSlotRecords + 4)[i * 0x1C]` scoring identical (1136 bytes, 65.51) to
//    `g_BattleSlotRecords[i * 0x1C + 4]`, which is kept because gcc already walks that
//    pointer by 0x1C. */
// PARKED 66.44% (1136 bytes / 284 insns; retail 1196 / 299, 15 short). Round 551 redo:
//    un-parked, re-measured 65.63, then 65.63 -> 66.44 by reaching the record byte off the
//    rows symbol: `u8 *pRec = (u8 *)g_BattleCommandRows - 0x130; ... pRec[i * 0x1C]`
//    (g_BattleSlotRecords = rows - 0x134). That now emits retail's own `addu $19,$3,-304`,
//    so retail's s5 IS source-reachable; the base still lands in v1 (call-clobbered,
//    rematerialised after every jal) instead of retail's s7.
//    CORRECTION to the 60.72 note above: "one symbol per per-slot field" is WRONG, it is a
//    splat naming artifact - expected/asm/battle/main/misc13.s.o is splat's reassembly of the
//    linked overlay, so every referenced address gets its own name (R_MIPS_HI16 D_800CCD36 is
//    the same bytes as g_BattleSlotEntriesBase+2). The "12 unreachable instructions / no
//    symbol spelling reproduces them" conclusion is therefore invalid.
//    Addresses (symbol_addrs): rows 0x800C3FE8, records 0x800C3EB4, flag mask 0x800C48E8 =
//    rows+0x900, entries base 0x800CCD34 (+0x30 = g_BattleSlotEntries), D_800CCDC4 =
//    base+0x90. Retail keeps s7 = rows and addresses ALL of these relative to it: s5 =
//    s7-0x130, s4 = s7-0x138, `0x900(s7)`, and the four far stores at s4+0x8E84/+0x8E88/
//    +0x8F14/+0x8F3C (= base+0, +4, +0x90, +0xB8 of slot i). gcc cannot fold two distinct
//    symbols into one base+constant, so the 1998 source reached rows, the record table AND
//    the flag mask through ONE object - a single battle-state struct. NEXT ROUND: declare
//    that struct (rows member at 0x800C3FE8, records at -0x134, flag mask at +0x900, slot
//    entries at +0x8E84) and spell the four stores off the base pointer; that is the only
//    route to retail's `lui at,0x1 / addu at,s4,at / sh -0x717C(at)` and to the 10-register
//    frame.
//    Measured and rejected this round: hp/maxHp/unk4/unk6 declared s16 with plain reads at the
//    lh sites and u16 casts at the lhu sites = 59.33% / 1184 bytes / 296 insns (bigger code,
//    lower score). The u16 struct with the s16 pointer casts stays.
// ROUND 588: re-measured this body at 71.61 / 1164 bytes / 291 insns (retail 313 insns as disassembled,
// .size 0x4AC). No new best; the note's two residuals stand and one of them is now smaller than it
// looked: MOST of the 459 differing lines are RELOC NAMES, not instructions - retail names
// g_BattleSlotEntries / D_800CCDC4 / D_800CCDEC / D_800CCDF0 / D_800CCD36 per word where this body
// spells them g_BattleSlotEntriesBase + 0/48/184/188/212/2304, the same bytes under the overlay's
// absolute undefined_syms (SECOND-EXCEPTION class, so those sites cost zero instructions).
// The real instruction deficit is the arm bodies, not the addressing: every s16 site costs 2 extra
// instructions because the field is u16 here and the s16 view folds to 'lhu + sll 0x10 + sra 0x10'
// where retail has a bare 'lh' (case 0/5/7/8 alone: 5 insns here against retail's 3).
// THE li-s7-0x1 HOIST IS A CROSS-JUMP QUESTION, NOT A LOOP.C ONE: retail's five
// 'g_BattleCommandQueue[i + 0x2EB] = 1;' tails are merged by jump.c into ONE block at the loop bottom
// (.L80085A5C: lw queue / ori v1,zero,0x1 / addu / sb), which is why the constant is re-formed there
// and costs no saved register. This body keeps the five stores separate, so loop.c hoists the 1 into
// $s7 (li s7,0x1 in the prologue) and the frame is 0x48 with 9 saved words against retail's 0x58 with
// 10 - both facts are downstream of the missing cross-jump. Next lane: spell the arms so the stores
// are jump.c-identical (they already are textually, so try 'continue'-free single-store shapes), or
// take the s16-field question and this one together, since the arm bodies are what differ.
// PARKED 74.97%, 1192 bytes / 298 insns (retail 1196 / 299: ONE instruction short). Frame is
// 0x58 with 10 saved words, i.e. retail's exactly. Round 630 redo, measured steps from the
// 71.61 body:
// 1. 71.61 -> 70.73 (rejected): moving the row load inside each pRec branch alone.
// 2. 71.61 -> 73.42: declaring BattleSlotStatEntry.hp and .unk4 as s16 (retail reads exactly
//    those two words with 'lh' in arms 0/5/7/8 and 1/9 and 'lhu' in cases 2/3/10/11, so the
//    unsigned sites now cast: *(u16 *)&entry.hp) AND moving the row load into each pRec
//    branch (retail's arm A loads lh v1,0(s3) and its arm B re-loads lhu v1,0(s3)). The frame
//    goes from 0x48/9 saved to retail's 0x58/10. Round 551's rejection of s16 was because it
//    also made maxHp and unk6 signed; only hp and unk4 are signed in retail.
// 3. 73.42 -> 74.97: the difference into a s32 temp, 'c = a - d; if (c > 0) field = c;' instead
//    of 'if (a - d > 0) field = a - d;'. THIS IS THE LEVER, and it is gcc 2.7.2 behaviour, not
//    the allocator: for a TRUNCATING store gcc replaces the operands of the stored expression
//    with ZERO-EXTENDED HImode views, so the direct spelling emits FOUR loads in each signed
//    arm (lhu+lh of the field, lh+lhu of the row = 2 extra symbol-relative loads, 6 insns at 3
//    each) where retail keeps the sign-extended values in registers ('move a1,v0 / move a0,v1 /
//    subu v0,a1,a0'). The SImode temp forces one subu of the sign-extended values and drops
//    1220 -> 1192 bytes.
// Residual (1 instruction, and ~45 reloc names): retail's arm bodies are 3 insns bigger than
// this one (it re-materialises the address for the store and recomputes the difference), so the
// deficit lives in the tail (retail re-forms 'ori v1,zero,1' inside the merged queue store,
// this body hoists it as 'li $23,1'). Closing the 45 reloc-name sites needs the per-word
// symbol spelling (objdump names them D_800CCD36/D_800CCD38/D_800CCDEC/D_800CCDF0/D_800CCE08,
// one addend each) - NOT attempted, but with the size now within 4 bytes it no longer needs any
// instruction change, so it is the cheapest remaining route to a MATCH.
// Verified while decoding, do not re-derive: the four 'far stores' at pSlot + i*0x170 + 0x8E84 /
// +0x8E88 / +0x8F14 / +0x8F3C ARE entriesBase[i].hp / .unk4 / .unk90 / .unkB8 (pSlot =
// g_BattleCommandRows - 0x138, and rows + 0x8D4C is entriesBase), so those stores carry no
// relocation in retail's object and are already reproduced.
// PARKED 86.42% (1192 bytes / 298 insns; retail 1196 / 299, ONE instruction short). Round 640
// redo, measured from the 74.97 body:
// 1. 74.97 -> 85.20: the SWITCH BODY ORDER. The park had the arms in case-value order
//    (0/5/7/8, 1/9, 2, 3, 10, 11); retail emits them in the order 0/5/7/8, 2, 1/9, 3, 10, 11
//    (.L8008570C, .L8008583C, .L80085908, .L80085954, .L800859CC, .L80085A18, i.e. not value
//    order), and cc1 lays case bodies out in SOURCE order while the jump table stays in value
//    order. Reordering the case labels in the C reproduced retail's block order exactly and
//    +10.23 points; the jump table is unchanged (built from the sorted case vector), so this
//    cannot shift the overlay. This run also carried change 2, so the reorder's own share is
//    not separately measured - it is the change that took the diff from "every branch target
//    wrong" to "every branch target right", which no allocator edit can do.
// 2. (in the same run) the two SIGNED arms' store spelling. With
//    "c = a - d; if (c > 0) hp = c;" (a, d s16) and the direct "if (a - d > 0) hp = a - d;"
//    gcc emits FOUR loads per arm (lhu+lh of the field and lhu+lh of the row, because the
//    HImode store expression re-loads its operands zero-extended) and re-forms the %hi/%lo
//    address twice, at retail's frame 0x58 with 10 saved words: 1220 bytes / 305 insns.
// 3. back to s32 locals for those two arms (74.97's types, direct spelling kept): 86.42% /
//    1192 bytes / 298 insns and the frame back to 0x38 with 9 saved - so the frame follows
//    the arm bodies, not the case reorder.
// RESIDUAL, named: retail recomputes the difference for the STORE as a separate HImode
//    expression while the test uses the SImode one, so each of arms 0/5/7/8 (hp), 1/9 (unk4)
//    and 10 (unk90) carries one extra "subu" and, in the two signed arms, two "move"s that
//    copy the sign-extended operands to caller-saved regs before the test destroys them
//    (retail: lh, lh, move a1, subu, blez, move a0, subu, sh - this body: lh, lh, subu, blez,
//    sh). Arm 10 shows the other face of the same thing: retail re-loads pRow with lhu for
//    the store and keeps pMeter in v1, where this body reuses the test result. Any spelling
//    whose store operand is the same SImode expression as the test CSEs into one subu (s32
//    locals), and any spelling with s16 locals makes both operands re-load (4 loads), so the
//    HImode-minus form in between is not reachable from C by any of: direct memory operands,
//    s32 locals, s16 locals, a u16/s16 temp for the value, or the (u16) casts the unsigned
//    arms use. One instruction short + the ~45 splat reloc names (SECOND-EXCEPTION class:
//    this body spells the per-word addresses g_BattleSlotEntriesBase + 0/2/4/6/0x90/0x92/
//    0xB8/0xBC/0xD4 with an addend where the reassembled original names D_800CCD36 and
//    friends) are what stand between this and a MATCH.
// Not measured this round: the case reorder on its own (74.97's arm bodies) - runs 2 and 3 are
//    the only scored bodies after the re-measure, so neither note above is a single-variable
//    experiment.
// PARKED 88.58%, 1192 bytes / 298 insns (retail 1196 / 299, ONE insn short). Round 665 redo
//    from the 86.42 body: THE ROW READ IS VOLATILE. objdiff 86.42 -> 88.58 with the row pointer
//    declared 'volatile u16 *' (signed sites read through (volatile s16 *)), no other change.
//    Case 10 is now INSTRUCTION-IDENTICAL to retail, and it is the proof: the source writes the
//    difference TWICE ('if (meter - row > 0) meter = meter - row;'), and with a plain row gcc CSEs
//    the second read away (one lhu + one subu) where retail has lhu, lhu, subu, blez, lhu, subu
//    (meter reloaded? no - meter stays in v1, the ROW reloads). Only a volatile/opaque row read
//    reproduces that, so the 1998 row pointer was volatile (or equivalent). Isolated measurement:
//    with the row volatile at case 10 ONLY, 1204 bytes / 301 insns, case 10 exact.
//    Remaining, in order of size:
//    1. arm 0/5/7/8's hp path: retail lh, lh, move a1, subu, blez, move a0, subu, sh = 8 insns (it
//       RECOMPUTES the difference for a truncating HImode store, keeping the sign-extended operands
//       in a1/a0; the blez delay slot is filled with 'move a0,v1'); this body has lh, lh, subu, blez
//       = 6 with nop delay slots. The copies are gcc 2.7.2's HImode-store expansion, not reachable
//       from any s32 spelling tried; with the row now volatile the same 2-load shape exists, so the
//       next spelling to try is 'hp = <HImode lvalue> - row' with an s16 temp (NOT the s16 struct
//       field - that was 1220/305, measured round 640).
//    2. arm 0/5/7/8's unkB8 store and case 2's unkB8 clamp: retail jump.c-threads them into ONE
//       shared 'sw v0,D_800CCDEC' block (case 0 does 'bgtz v0,.L800858A0', the delay slot holding
//       'andi s1,s2,0xff'); this body has two inline 3-insn stores (+3 insns).
//    3. the command-id read: retail forms 'la v0,sym' then 'addu v0,s8,v0; addu v0,v0,s2; lbu'
//       (sym+ofs then +i, 5 insns); this body gets 'addu v0,i,ofs' in the beqz delay slot then
//       'lui at; addu at,at,v0; lbu' (4 insns) - the tree is reassociated to (sym + (ofs+i)).
//    4. frame: retail 0x58 / 10 saved (s1 = (u8)i is kept across both calls, s7 = rows); this body
//       saves 9 (its s7 holds the 'li 1' that retail re-forms inside the merged queue store).
//    ~40 sites still differ only in reloc NAME (retail's expected object names D_800CCD38 /
//    D_800CCDC4 / D_800CCDEC / D_800CCE08 per word, this body names g_BattleSlotEntriesBase +
//    addend). Those are splat artifacts of the linked overlay (round 551's correction), so they cost
//    objdiff points but never bytes; the byte count above is the real gap.
//    2.6.0 scores this function 89.34 and drops the unit's matched functions below 100
//    (BattleResetActorStatDisplay 99.19), so the unit is not a 2.6.0 unit; cdk 58.11. Not a preset
//    question.
//    Verified while decoding, do not re-derive: cases 1/9 only decrement, case 3 only clamps (both
//    jump past the queue store); the arm order in the C must stay 0/5/7/8, 2, 1/9, 3, 10, 11.
// PARKED 91.40% (1180 bytes / 295 insns; retail 1196 / 299 - 4 SHORT). Round 685.
//    Measured, from the round-665 88.58 body (four scoring runs, each a new best):
//    1. THE SIGNED ARMS ARE DIRECT HImode LVALUES, not s32 locals. `hp - pRow[i] > 0` and
//       `hp = hp - pRow[i]` (pRow an s16 pointer) reproduces retail byte for byte -
//       `lh,lh,move a1,subu,blez,move a0,subu,sh` - because gcc re-materialises a TRUNCATING
//       store's operands. The 88.58 body loaded both into s32 locals, which CSEs the two
//       subtractions into one. Same for case 1/9 (unk4). Unsigned sites read `*(u16 *)&pRow[i]`.
//       This alone fixed arms 0/5/7/8 AND 1/9 (previously 2 insns short each).
//    2. THE QUEUE STORE IS REACHED THROUGH ONE LABEL (`goto slotQueued;`), which is what kills
//       loop.c's `li s7,1` hoist: with the store written in each of the four arms, loop.c keeps
//       the constant in a saved register and the whole allocation shifts one place. With one
//       store, `1` is re-formed in the store block exactly as retail does (round 590 measured
//       the same effect at 71.01; combined with (1) it pays).
//    3. A `u8 slot; slot = i;` local passed to BattleSlotBitMask/BattleReleaseCharSlot gives gcc
//       retail's spare saved register (`andi s1,s2,0xff` once per arm, then `move a0,s1`),
//       and (4) `u = pRow[i] + unkB8` (row first) fixes the addu operand order in case 2.
//    With those four, the frame (0x58), the saved set and EVERY register role are retail's:
//    s0 = i*0x170, s1 = slot, s2 = i, s3 = row, s4 = rows-0x138, s5 = rows-0x130, s6 = +0x90
//    word, s7 = g_BattleCommandRows, fp = arg0*0x48. Arms 0/5/7/8, 1/9, 2 and 3 are now
//    instruction-identical (including the andi in the bgtz delay slot).
//    WHERE THE 4 MISSING INSTRUCTIONS ARE: retail leaves `nop` in three delay slots this body
//    fills (case 2's two pRec/curve tests and case 3) and its tail is TWO blocks,
//    `.L80085A70: addiu s3,s3,2` then the increments, which cases 1/9 enter PAST with their own
//    addiu in the jump delay slot; this body has one shared increment block. The id read is one
//    insn cheaper here too (retail: la v0,ids / addu v0,fp,v0 / addu v0,v0,s2 / lbu; this body
//    folds i+ofs into the beqz slot and loads through $at). Tried and identical: `ofs + i` vs
//    `((u8 *)ids + ofs)[i]` vs `g_BattleActorCommandIds[ofs + i]` (all 91.40 / 1180).
//    ~40 sites still differ only in relocation name (this body spells the per-word addresses
//    g_BattleSlotEntriesBase + 0/2/4/6/0x90/0x92/0xB8/0xBC/0xD4, retail's reassembled object
//    names D_800CCD36, D_800CCD38, D_800CCDC4, D_800CCDEC, D_800CCDF0, D_800CCE08 - splat
//    artifacts, zero bytes). gcc still uses `lui at` for the g_BattleSlotFlag8000Mask
//    read-modify-write where retail keeps the address in a0 (same insn count).
//    Not a preset question (2.6.0: 89.34 and it breaks the unit's matched functions; cdk: 58.11).
// PARKED 91.98% (1180 bytes / 295 insns; retail 1196 / 299 - 4 SHORT). Round 694.
//    Round-685 91.40 body -> 91.98 in one scored change: THE CONTROL FLOW WAS WRONG CODE. Cases 1/9 and
//    3 ended in 'break;' with the single queue store written AFTER the switch, so they fell into
//    'g_BattleCommandQueue[i + 0x2EB] = 1'. Retail jumps PAST it (j .L80085A70+0x4). The honest shape
//    is 'continue;' for cases 1/9 and 3 and 'default: continue;', with the one queue store reached by
//    'break' from the four queueing arms (0/5/7/8, 2, 10, 11) and by fallthrough from case 11. That
//    reproduces retail's branch targets and its delay-slot filling: the four 'j' now land on the latch
//    with an increment hoisted in (mine 'addiu s4,s4,368', retail 'addiu s3,s3,2' - only the LATCH
//    INCREMENT ORDER differs there).
//    THE FOUR MISSING INSTRUCTIONS, both named and both re-derived this round by an opcode-by-opcode
//    count against retail (299 vs 295):
//    1. CASE 10 IS 3 SHORT. Retail: lhu v1,0(s6)[meter] / lhu v0,0(s3)[row] / subu v0,v1,v0 / blez /
//       lhu v0,0(s3) / nop / subu v0,v1,v0 / sh - it RE-LOADS THE ROW for the store and keeps meter in
//       v1. This body keeps the row in v1 across the test (lhu a0,0(s6) / lhu v1,0(s3) / subu v0,a0,v1)
//       so gcc reuses it. The source already writes the difference twice.
//       MEASURED, and this is the useful part for the next round: the reload IS reachable. Spelling the
//       store through the walking row pointer as
//       '*(u16 *)(pSlot + i * 0x170 + 0x8F14) = pMeter[i * 0xB8] - *(u16 *)&pRow[i];'
//       makes gcc treat the store as possibly-aliasing the row, reload it, and lands the body at
//       EXACTLY retail's 1196 bytes / 299 insns - but that store's ADDRESS then costs 6 instructions
//       (lui a2 / addiu a2,-312 / addu v1,s0,a2 / lui at,1 / addu at,v1,at / sh) where retail has 3
//       (lui at,1 / addu at,s4,at / sh), so it scores 91.54%: net zero on count, and a lower fuzzy
//       score. Spelling the same store as '*(u16 *)((u8 *)g_BattleSlotEntriesBase + i * 0x170 + 0x90)'
//       folds straight back to the struct access (no reload, 1180 / 295 / 91.98). So case 10 is a pure
//       allocator tie: the +3 reload and the -3 address cannot both be had.
//    2. THE 0x8000 EARLY-OUT MASK RMW IS 1 SHORT. Retail: lui a0,%hi / addiu a0,%lo / lhu v1,0(a0) /
//       or / j / sh v1,0(a0) - it CSEs the symbol address into a0 across the call. This body gets
//       lui v1 + lhu v1,0(v1) and lui at + sh v1,0(at) (assembler-macro form). The inner arms' spelling
//       (*(u16 *)((u8 *)pRows + 0x900) |= mask) already reproduces retail's lhu v1,2304(s7) /
//       sh v1,2304(s7) and is NOT the same shape, so the two sites cannot share one spelling.
//    Also measured and rejected this round: 'volatile s16 *pRow' plus volatile u16 row reads on top of
//    the direct-HImode signed arms = 85.14% / 1252 bytes (it makes the signed arms reload the row
//    instead of copying it into a1/a0, which is retail's shape there).
//    ~40 sites still differ only by reloc name (this body spells g_BattleSlotEntriesBase + 0/2/4/6/
//    0x90/0x92/0xB8/0xBC/0xD4/0x30 where the reassembled object names D_800CCD36 / D_800CCD38 /
//    D_800CCDC4 / D_800CCDEC / D_800CCDF0 / D_800CCE08). Zero bytes, objdiff-only (SECOND EXCEPTION).
//    Not a preset question: 2.6.0 = 89.34 and it breaks the unit's matched functions; cdk = 58.11.
//    Verified while decoding, do not re-derive: cases 1/9 only decrement, case 3 only clamps (both jump
//    past the queue store); the arm order in the C must stay 0/5/7/8, 2, 1/9, 3, 10, 11; the four far
//    stores at pSlot + i*0x170 + 0x8E84 / +0x8E88 / +0x8F14 / +0x8F3C ARE entriesBase[i].hp / .unk4 /
//    .unk90 / .unkB8 (pSlot = g_BattleCommandRows - 0x138, rows + 0x8D4C = entriesBase), so pSlot must
//    keep walking: 'pSlot + K' without the i*0x170 term would be loop-invariant and wrong.
// PARKED 91.98% (1180 bytes / 295 insns; retail 1196 / 299 - 4 SHORT). Round 705 redo lane: un-parked, re-measured
//   the round-694 body at 91.98 / 1180 / 295, unchanged - the note's number is live, not stale.
//   RE-DERIVED this round from the .s rather than trusting the note, and the note's own insn count is right
//   (the file's 311 instruction lines minus the 12 jtbl .word entries = retail's 299; .text 0x15B28..0x15FD4).
//   THE FOUR MISSING INSTRUCTIONS, confirmed as the note states, both pure CSE/allocation facts:
//   1. CASE 10 (.L800859CC) IS 3 SHORT: retail does lhu v1,0(s6)[+0x90] / lhu v0,0(s3)[row] / subu / blez /
//      lhu v0,0(s3) RELOAD / nop / subu / sh - the row load is repeated after the branch, and the first copy is
//      destroyed by the in-place subu. This body keeps the row in one register (lhu a0,0(s6) / lhu v1,0(s3)), so
//      gcc never re-issues it. NOT reachable by respelling the store: the note's pSlot spelling buys the reload
//      but the store address then costs 3 insns more than retail's 'lui at,1 / addu at,s4,at / sh' (s4 = the
//      walking pRec+i*0x170, which the four far stores share) - net zero and a lower fuzzy score (91.54).
//   2. THE 0x8000 EARLY-OUT RMW IS 1 SHORT: retail 'la a0,<flag>' then lhu/or/j/sh through a0; this body gets
//      lui v1 + lhu v1,0(v1) and lui at + sh v1,0(at) (assembler-macro form, same count as retail's la pair but
//      one extra lhu/sh base). The inner arms' '*((u16 *)((u8 *)pRows + 0x900)) |= mask' already reproduces
//      retail's lhu v1,2304(s7) / sh v1,2304(s7), so the two sites provably cannot share one spelling.
//   So the function has no linkable body: every spelling measured lands at 295 (4 short) or at 299 with the
//   store address +3/-3 netting zero. ~40 sites still differ only by reloc name (g_BattleSlotEntriesBase+K vs
//   D_800CCD36/38/C4/EC/F0/08 - splat artifacts, zero bytes, SECOND EXCEPTION). Not a preset question (2.6.0
//   89.34 and it breaks the unit's matched functions; cdk 58.11). The round-694 findings all stand (the arm
//   order 0/5/7/8, 2, 1/9, 3, 10, 11; 'continue' for 1/9/3/default; pSlot must keep walking).
// PARKED 92.69% (1192 bytes / 298 insns; retail 1196 / 299 - ONE SHORT). Round 722 redo: NEW BEST, from
//   the round-694 91.98 / 1180 / 295 body, by ONE edit - THE CASE-10 STORE'S ROW READ IS VOLATILE:
//   'g_BattleSlotEntriesBase[i].unk90 = pMeter[i * 0xB8] - *(volatile u16 *)&pRow[i];' while the TEST above it
//   keeps the plain read. That buys the row RELOAD and its load-delay nop retail has (lhu v1,0(s6) / lhu v0,0(s3) /
//   subu / blez / lhu v0,0(s3) / nop / subu / sh) for retail's OWN store address (s4 = pRec + i*0x170 + 0x90), so
//   the round-694 claim that the reload 'cannot be had without a 6-insn store address' is WRONG: 295 -> 298 insns
//   at +12 bytes, and the case-10 arm is now instruction-identical. The volatile also rotated the callee-saved map
//   (i is now $s3 and pRow $s2, retail has i $s2 / pRow $s3), which is why the differing-line count rose to 323.
//   THE ONE MISSING INSTRUCTION, re-derived: the switch selector. Retail builds 'lui v0,%hi / addiu v0,%lo /
//   addu v0,s8,v0 [base+ofs] / addu v0,v0,s2 [+i] / lbu v1,0(v0)' and leaves the early-out beqz's delay slot a
//   'nop'; this body instead computes the index sum 'addu v0,s8,s3' IN that delay slot and then adds the base in
//   one 'addu at,at,v0', so the read is 4 insns against retail's 5 + its nop. Measured identical (298 / 1192 /
//   92.69, byte for byte) this round: '(g_BattleActorCommandIds + ofs)[i]' for the subscript, and a 'u8 cmd;'
//   local read before the switch - both fold to the same tree. So the last instruction is a reorg fact (the
//   index sum is ready before the branch and fills the slot), not a source one.
//   Everything in the round-685/694/705 notes stands (arm order 0/5/7/8, 2, 1/9, 3, 10, 11; 'continue' for
//   1/9/3/default; the 0x8000 RMW's lui a0/addiu a0 split; ~40 reloc-name-only rows; not a preset question).
// PARKED 94.96% (1196 bytes / 299 insns = retail's EXACT size and count). Round 731 lane, from the round-722 92.69/1192/298 body, TWO measured edits:
//   1. the switch selector: 'pIds = g_BattleActorCommandIds + ofs;' assigned INSIDE the loop right before the
//      switch, switch on 'pIds[i]' -> buys retail's 5-insn selector exactly (lui v0 / addiu v0 / addu v0,s8,v0 /
//      addu v0,v0,i / lbu v1,0(v0) / nop) where the old 'g_BattleActorCommandIds[ofs + i]' folded the index sum
//      into the early-out beqz delay slot (4 insns). 92.69/1192/298 -> 93.70/1200/300 (now ONE OVER).
//   2. the 0x8000 early-out RMW through an array extern with an asm label, declared beside the scalar:
//      extern u16 g_BattleSlotFlag8000MaskWord[] __asm__("g_BattleSlotFlag8000Mask");
//      ... g_BattleSlotFlag8000MaskWord[0] |= BattleSlotBitMask(i);
//      That keeps the address pseudo alive so gcc materialises it ONCE in a0 and reuses it: lui a0 / addiu a0 /
//      lhu v1,0(a0) / or / j / sh v1,0(a0) - retail's exact shape, with the sh in the j delay slot - where the
//      scalar spelling gave the two-macro form (lui v1+lhu v1 then lui at+sh) and an extra instruction.
//      -1 -> 94.96 / 1196 / 299. Both spellings were required; either alone is one insn the wrong side.
//   Measured DEAD on this body (byte-identical to the macro form): 'u16 *pMask = &g_BattleSlotFlag8000Mask;' with
//   '*pMask |= BattleSlotBitMask(i)', and the two-statement form 'v = BattleSlotBitMask(i); pMask = &...;
//   *pMask = *pMask | v;' (gcc rematerialises a scalar's address per use); swapping the declaration order of the
//   's32 i' / 's16 *pRow' locals.
//   REMAINING RESIDUAL: (a) the callee-saved MIRROR i<->pRow (retail i=$s2, pRow=$s3, this body the other way,
//   so every use, the prologue save order and the latch increment order differ: retail 'addiu s3,s3,2 /
//   addiu s6,s6,368 / addiu s4,s4,368 / addiu s0,s0,368 / addiu s2,s2,1', ours 's4 first'); same ref set on both
//   sides, so it is the local_alloc tie the levers describe - no spelling found this round; (b) ~40 reloc-name
//   rows (jtbl_80070250 vs .rodata, g_BattleSlotEntriesBase vs D_800CCD36/38/C4/EC/F0/08 - zero bytes, SECOND
//   EXCEPTION). Every arm is now instruction-identical to retail's.
//   Everything in the round-685/694/705/722 notes stands except their 'the reload cannot be had' and 'the selector
//   is a reorg fact' claims, which the two edits above falsify.
// PARKED 94.96% (1196 bytes / 299 insns = retail's exact size and count). Round 740 redo: un-parked and re-measured
//   the round-731 body (94.96 / 1196 / 299, live number, every arm instruction-identical to retail); the whole
//   residual is the callee-saved MIRROR of the two loop values - retail i=$s2 and the row walker $s3, this body
//   the other way round (so its prologue save order, every ($sN) operand and the latch increment order differ),
//   plus ~40 relocation-name rows (jtbl_80070250 vs .rodata, g_BattleSlotEntriesBase+K vs D_800CCD36/38/C4/EC/
//   F0/08 - zero bytes, SECOND EXCEPTION).
//   MEASURED THE TIE this round instead of estimating it: cc1 -da -dl -dg -dumpbase dump of the unit (the
//   unit's own $gcc/$cc_flags out of build.ninja) gives ';; 26 regs to allocate: ... 681 74 680 688 682 78
//   83' with '681 in 18' and '74 in 19' - the row walker and i are ADJACENT ranks (20 and 21 of 26), i.e. a
//   near tie a spelling can still move, and the walker sits above i only because of the extra reference the
//   case-10 volatile read adds to it: without that read the mirror is retail's own (round 722's 92.69 / 1192 /
//   298 body). So the remaining job is to buy the reload WITHOUT a walker ref, not to find another spelling of
//   the reload.
//   Newly measured dead on this body: the case-10 store's row read spelled through the rows base instead of the
//   walker, '*(volatile u16 *)((u8 *)pRows + ofs + i * 2)' = 92.92% / 1228 bytes / 307 insns (the address costs
//   3 insns and the walker keeps its rank). Argued, not yet measured: a 'volatile u16 *pVol = &pRow[i];' copy
//   in the arm should leave the walker's ref count unchanged (one use for the address plus two for pVol's
//   loads), so it is not the spelling to try first.
//   Everything in the round-685/694/705/722/731 notes stands (arm order 0/5/7/8, 2, 1/9, 3, 10, 11; 'continue'
//   for 1/9/3/default; the 0x8000 RMW through the g_BattleSlotFlag8000Mask asm-label array; not a preset
//   question: 2.6.0 89.34 and it breaks the unit's matched functions, cdk 58.11).
/*
// PARK_LIVE: 94.96% 1196 bytes / 299 insns, retail 1196/299
void func_80085618(u8 arg0) {
    s32 i;
    s16 *pRow;
    u16 v;
    u32 u;
    u16 *pRows;
    u16 *pMeter;
    u8 *pRec;
    u8 *pSlot;
    u8 slot;
    s32 ofs;
    u8 *pIds;

    ofs = arg0 * 0x48;
    pRows = g_BattleCommandRows;
    pRow = (s16 *)((u8 *)pRows + ofs);
    pMeter = &g_BattleSlotEntriesBase[0].unk90;
    pRec = (u8 *)pRows - 0x130;
    pSlot = (u8 *)pRows - 0x138;
    for (i = 0; i < BATTLE_ACTIVE_SLOT_COUNT; i++) {
        if (g_BattleSlotEnabledFlags[i] == 0) {
            continue;
        }
        if (g_BattleSlotEntriesBase[i].activeEffects[0].active & 0x8000) {
            g_BattleSlotFlag8000MaskWord[0] |= BattleSlotBitMask(i);
            continue;
        }
        pIds = g_BattleActorCommandIds + ofs;
        switch (pIds[i]) {
        case 0:
        case 5:
        case 7:
        case 8:
            if (pRec[i * 0x1C] == 0) {
                if (g_BattleSlotEntriesBase[i].hp - pRow[i] > 0) {
                    g_BattleSlotEntriesBase[i].hp = g_BattleSlotEntriesBase[i].hp - pRow[i];
                } else {
                    g_BattleSlotEntriesBase[i].hp = 0;
                    slot = i;
                    *(u16 *)((u8 *)pRows + 0x900) |= BattleSlotBitMask(slot);
                    g_BattleSlotEntriesBase[i].activeEffects[0].active |= 0x8000;
                    if (i >= BATTLE_CHAR_SLOT_COUNT) {
                        BattleReleaseCharSlot(slot);
                    }
                }
            } else {
                if (g_BattleSlotEntriesBase[i].unkB8 - *(u16 *)&pRow[i] > 0) {
                    g_BattleSlotEntriesBase[i].unkB8 = g_BattleSlotEntriesBase[i].unkB8 - *(u16 *)&pRow[i];
                } else {
                    g_BattleSlotEntriesBase[i].unkB8 = 0;
                    slot = i;
                    *(u16 *)((u8 *)pRows + 0x900) |= BattleSlotBitMask(slot);
                    g_BattleSlotEntriesBase[i].unkD4 |= 0x8000;
                    g_BattleSlotEntriesBase[i].activeEffects[0].active |= 0x8000;
                    if (i >= BATTLE_CHAR_SLOT_COUNT) {
                        BattleReleaseCharSlot(slot);
                    }
                }
            }
            break;
        case 2:
            if ((pRec[i * 0x1C] != 0) && (g_BattleSlotCurveRunning == 0)) {
                u = *(u16 *)&pRow[i] + g_BattleSlotEntriesBase[i].unkB8;
                *(u32 *)(pSlot + i * 0x170 + 0x8F3C) = u;
                if ((u32)g_BattleSlotEntriesBase[i].unkBC < u) {
                    g_BattleSlotEntriesBase[i].unkB8 = g_BattleSlotEntriesBase[i].unkBC;
                }
            } else {
                v = *(u16 *)&g_BattleSlotEntriesBase[i].hp + *(u16 *)&pRow[i];
                *(u16 *)(pSlot + i * 0x170 + 0x8E84) = v;
                if (g_BattleSlotEntriesBase[i].maxHp < v) {
                    g_BattleSlotEntriesBase[i].hp = g_BattleSlotEntriesBase[i].maxHp;
                }
            }
            break;
        case 1:
        case 9:
            if (g_BattleSlotEntriesBase[i].unk4 - pRow[i] > 0) {
                g_BattleSlotEntriesBase[i].unk4 = g_BattleSlotEntriesBase[i].unk4 - pRow[i];
            } else {
                g_BattleSlotEntriesBase[i].unk4 = 0;
            }
            continue;
        case 3:
            if ((pRec[i * 0x1C] == 0) || (g_BattleSlotCurveRunning != 0)) {
                v = *(u16 *)&g_BattleSlotEntriesBase[i].unk4 + *(u16 *)&pRow[i];
                *(u16 *)(pSlot + i * 0x170 + 0x8E88) = v;
                if (g_BattleSlotEntriesBase[i].unk6 < v) {
                    g_BattleSlotEntriesBase[i].unk4 = g_BattleSlotEntriesBase[i].unk6;
                }
            }
            continue;
        case 10:
            if (pMeter[i * 0xB8] - *(u16 *)&pRow[i] > 0) {
                g_BattleSlotEntriesBase[i].unk90 = pMeter[i * 0xB8] - *(volatile u16 *)&pRow[i];
            } else {
                g_BattleSlotEntriesBase[i].unk90 = 0;
            }
            break;
        case 11:
            v = pMeter[i * 0xB8] + *(u16 *)&pRow[i];
            *(u16 *)(pSlot + i * 0x170 + 0x8F14) = v;
            if (g_BattleSlotEntriesBase[i].unk92 < v) {
                g_BattleSlotEntriesBase[i].unk90 = g_BattleSlotEntriesBase[i].unk92;
            }
            break;
        default:
            continue;
        }
        g_BattleCommandQueue[i + 0x2EB] = 1;
    }
}*/
INCLUDE_ASM("asm/battle/nonmatchings/main/misc13", func_80085618);



















// PARKED 71.61% (1164 bytes / 291 insns; retail 1196 / 299, 8 short). Round 561: un-parked the
//    66.44 body, re-measured it, then took it to 71.61 in one measured step. The four arithmetic
//    stores (case 2 hp and unkB8, case 3 unk4, case 11 unk90) and the 0x8000 flag word are now
//    reached OFF THE ROWS POINTER rather than through the g_BattleCommandRows /
//    g_BattleSlotEntriesBase symbols: pRows = g_BattleCommandRows, pSlot = (u8 *)pRows - 0x138,
//    store at (pSlot + i * 0x170 + 0x8E84) (+0x8E88, +0x8F14, +0x8F3C for the other three),
//    flag word at *(u16 *)((u8 *)pRows + 0x900). That reproduces retail's
//    `lui at,0x1 / addu at,s4,at / sh -0x717C(at)` and its `lhu v1,0x900(s7)` exactly, leaving
//    only the s-register name different. pMeter = &g_BattleSlotEntriesBase[0].unk90 read as
//    pMeter[i * 0xB8] reproduces retail's `lui s6,%hi(D_800CCDC4)` pointer walked by 0x170.
//    Residuals, largest first:
//    1. Frame 0x48 with 9 saved registers against retail's 0x58 with 10. This body spends a saved
//       register on `li s7,0x1` (the queue store's value, hoisted by loop.c) where retail re-forms
//       `ori v1,zero,0x1` in the tail; rewriting the store as *(g_BattleCommandQueue + i + 0x2EB)
//       measured 71.62 / 1164 bytes, i.e. the hoist is gcc's and the spelling does not move it.
//    2. hp and unk4 are read `lh` in arms 0/5/7/8 and 1/9 but `lhu` in cases 2/3/10/11: the source
//       had two typed aliases of the same word. `*(s16 *)&entry.hp` folds back to
//       `lhu + sll 0x10 + sra 0x10`, so those sites cost 2 instructions each; declaring the
//       fields s16 outright was measured at 59.33 / 1184 (bigger code, lower score).
//    3. About 50 sites differ only by reloc name (g_BattleSlotEntriesBase + 2 against D_800CCD36).
//       The linked bytes are identical, but objdiff scores the relocation, so 100.00 per cent here
//       needs the per-word symbol spelling, and the 8 missing instructions are separate from that.
//    Verified on the way (do not re-derive): the .rodata jump table is the unit's own, at the very
//    start of its rodata range (config/battle.yaml [0x760, .rodata, main/misc13]), so a converted
//    switch would emit it at +0 as well; the arm/queue-store split and the two ori 0x8000 chains
//    are retail's.
// ROUND 590 (measured, both rejected): (1) the briefed cross-jump lever, the five
//    `g_BattleCommandQueue[i + 0x2EB] = 1;` sites rewritten as `goto slotQueued;` with ONE store at
//    a label at the loop bottom, DOES land retail's single merged store block and drops the
//    `li s7,0x1` hoist (frame still 0x48, 9 saved), but measures 71.01 / 1152 bytes / 288 insns -
//    three instructions FURTHER from retail's 1196/299 than this body, so the duplicated stores
//    were not the deficit. (2) the signed arm loads spelled as a genuine s16 lvalue,
//    `((s16 *)g_BattleSlotEntriesBase)[i * 0xB8]` (+ `[... + 2]` for unk4), compiles to
//    BYTE-IDENTICAL code to the `*(s16 *)&entry.hp` casts: 71.01 / 1152, no measurement
//    change. gcc folds the s16 view back into a `lhu` of the u16 struct field plus an
//    `sll 0x10 / sra 0x10` pair, so the 2-instruction surcharge per signed site is not reachable
//    from the C side without declaring the field s16 outright (measured 59.33 in round 551).




void BattleResetActorStatDisplay(s32 arg0) {
    s32 i = 2;
    BattleSlotEffectFlags *pFlags;

    g_BattleSlotEntriesBase[(u8)arg0].hp = g_BattleSlotEntriesBase[(u8)arg0].maxHp;

    pFlags = &g_BattleSlotEntriesBase[(u8)arg0].activeEffects[1];
    for (; i >= 0; i -= 2) {
        pFlags->active = 0;
        pFlags--;
    }

    i = 4;
    pFlags = &g_BattleSlotEntriesBase[(u8)arg0].activeEffects[4];
    for (; i >= 0; i -= 2) {
        pFlags->active = 0;
        pFlags--;
    }
}

void BattleBeginActorStatAnimation(s32 arg0) {
    s32 buf[BATTLE_EFFECT_AMOUNT_COUNT];
    s32 i;
    u16 v;
    u8 *p;

    buf[0] = buf[1] = buf[2] = 0;
    if (BattleFillSlotEffectAmounts((u8)arg0, buf) != 0) {
        for (i = 0; i < BATTLE_EFFECT_AMOUNT_COUNT; i++) {
            if (buf[i] != 0) {
                g_BattleCommandQueue[0x2DA] = 0;
                BattleClearSlotCurveEntry();
                g_BattleActorCommandIds[(u8)arg0] = i + 8;
                v = buf[i];
                p = g_BattleCommandQueue;
                g_BattleCommandRows[(u8)arg0] = v;
                func_80085618(p[0x2DA]);
            }
        }
        BattleAttachActorAnimScripts((u8)arg0, buf[0], buf[1], buf[2]);
    }
}
void BattleBeginAction(s32 arg0, u16 arg1, u16 arg2) {
    u16 v = g_BattleStateFlags;

    g_BattleSlotFlag8000Mask = 0;
    g_BattleActionSlotMask = arg1;
    g_BattleActionStateFlags = v;
    BattleInitActiveSlotActions(arg2);
}
void BattleApplySlotCurveAndStep(u8 arg0) {
    u8 v = arg0;

    BattleApplySlotCurve(v);
    func_80085618(v);
    g_BattleDisplayState[0xAD] = 0;
}
void BattleBeginActorAction(u8 arg0, u16 arg1, u16 arg2) {
    u8 *p = g_BattleCommandQueue;
    u16 v = g_BattleStateFlags;
    u8 c;

    g_BattleSlotFlag8000Mask = 0;
    g_BattleActionActorSlot = arg0;
    c = p[0x2DC];
    g_BattleActionSlotMask = arg1;
    g_BattleActionParam = arg2;
    g_BattleActionStateFlags = v;
    g_BattleActionSlotIndex = c + 0xFF;
    BattleRunCurrentActionRow();
}
// The base's assignment has to sit inside the `0x9C8 +` sum: as a separate local
// gcc reassociates the constant onto the base register and the delay-slot addu
// comes out base-first (70.44%).
void BattleDrawCommandRowSprites(void) {
    s32 v;
    u8 *pWork;
    u8 *pWork2;
    u8 *pWork3;
    volatile u8 *pState;

    g_BattleDisplayState[0x7B] = 0;
    v = BattleDrawSpritePackage(g_BattleCommandQueue[0x2D4] + 0xF, (s32)((g_BattleDisplayState[0x7B] * 0x50) + (0x9C8 + (s32)(pWork = g_BattleGraphicsWork))), 0x2A, 0xD0);
    g_BattleDisplayState[0x7B] += v;
    v = BattleDrawSpritePackage(0x19, (s32)((g_BattleDisplayState[0x7B] * 0x50) + (0x9C8 + (s32)(pWork2 = g_BattleGraphicsWork))), 0x32, 0xD0);
    g_BattleDisplayState[0x7B] += v;
    v = BattleDrawSpritePackage(g_BattleCommandQueue[0x2D5] + 0xF, (s32)((g_BattleDisplayState[0x7B] * 0x50) + (0x9C8 + (s32)(pWork3 = g_BattleGraphicsWork))), 0x3A, 0xD0);
    g_BattleDisplayState[0x7B] += v;
    pState = g_BattleDisplayState;
    pState[0xA4] = g_BattlePrimStartIndex[0];
}
void BattleClearCommandSlots(void) {
    s32 i;

    for (i = 0; i < BATTLE_COMMAND_KEY_LENGTH; i++) {
        u8 *p = g_BattleCommandQueue + i;

        p[0x2CC] = BATTLE_COMMAND_NONE;
    }
    g_BattleCommandQueue[0x2D6] = 0;
}
/* PARKNOTE 99.30%, 372 bytes (= retail): the instruction stream is retail's except the
   register that holds the switch index. Retail copies the row counter into a
   CALLER-SAVED temp (`addu v1,a3` in the delay slot of `bnez matched`) and uses
   that temp for both `sltiu v0,v1,13` and `sll v0,v1,2`; every plain local we
   write is copy-propagated into a3 (368 bytes, 97.74%, one instruction short --
   that size can never link). Reusing `result` as the switch scrutinee does
   reproduce the copy and the 372-byte size (this body) but it is NOT the real
   source: it clobbers the return value so the default path returns i, and the
   copy lands in s0 because result crosses the jal. `matched = i; switch
   (matched)` puts the copy in v1 (retail's register) but gcc still folds the
   scrutinee back to a3 and drops the inner loop's per-iteration `j = 0` reset
   (98.92%, 372 bytes). So the open lever is one variable that is a distinct
   pseudo at the switch (a plain copy is coalesced) and is dead across the jal;
   a permuter run from the plain `switch (i)` body (base=326) found only the
   `result = i` edit (best=37).
   Also note the ladder: gcc 2.7.2 emits the 12 increment arms in source order
   with the fall-through arm first-listed, so cases 0..11 must be listed with
   `j++` and no break, case 12 holds the body.
   `i = 0` is assigned before `pSlots = pQueue` (retail's order: a3=0 then
   t1=a2); the second copy of the queue pointer is what produces `move t1,a2`
   in the preheader. The status-row index is `g_BattleWorkBlock[arg1].characterId`
   (retail relocs g_BattleSlotBank14TextRows, the same address with the +0x56 addend in the load
   displacement instead; the linked bytes are identical, verified with check_bin).
*/
// Walks the 13 command slots looking for the row whose 7-byte key matches the
// queue's; the arm ladder below counts the found row DOWN from 12 into j, which
// is why each case falls through into the next.
s32 BattleCheckCommandKeyStatusBit(u8 arg0, u8 arg1) {
    s32 i;
    s32 j;
    s32 result = 0;
    s32 matched;
    u8 *pQueue = g_BattleCommandQueue;
    u8 *pSlots;
    u8 *pRow;
    u8 *pKey;
    u8 *pEntry;

    if (pQueue[0x2D6] == 0) {
        goto done;
    }
    if (arg0 != 4) {
        goto done;
    }
    i = 0;
    pSlots = pQueue;
    for (; i < BATTLE_COMMAND_SLOT_COUNT; i++) {
        pRow = g_BattleCommandSlotRows[i];
        for (j = 0; j < BATTLE_COMMAND_KEY_LENGTH; j++) {
            pKey = pSlots + j;
            if (pKey[0x2CC] != pRow[j]) {
                matched = 0;
                break;
            }
            matched = 1;
        }
        j = 0;
        if (matched) {
            break;
        }
    }
    matched = i;
    switch (matched) {
    case 0:
        j++;
    case 1:
        j++;
    case 2:
        j++;
    case 3:
        j++;
    case 4:
        j++;
    case 5:
        j++;
    case 6:
        j++;
    case 7:
        j++;
    case 8:
        j++;
    case 9:
        j++;
    case 10:
        j++;
    case 11:
        j++;
    case BATTLE_COMMAND_SLOT_COUNT - 1:
        pEntry = g_BattleCommandStatusBytes[g_BattleWorkBlock[arg1].characterId];
        if ((u16)BattleMaskHasStatusBit(g_GameState.conditionRows[g_BattleActorCharIds[arg1]].commandMask,
                                        pEntry[0xC - j]) != 0) {
            result = 1;
        }
    }
done:
    return result;
}
/* 95.45%, 424 = retail's exact size (106 insns; read the ".size", the old
   "432" was a phantom 8-byte gap five rounds chased). Two residuals, size exact:
   1. the callee-saved pair is MIRRORED: retail holds arg1 in $s3 and r in $s4, this
      body the other way round (every use mirrors: srl/addu/subu/andi/addiu/return).
   2. "andi a1,s2,0xfffc" is scheduled one slot EARLY: retail groups the three
      argument masks after the three chains, so its "sll v0,s3,4" comes first.
   Dead this round: q*0x78 into an s32 local then &0xF8 (94.89); a char holding
   (q*0x78)&0xF8 hoisted above "arg2 = arg2 + rows" (unchanged); an "n = arg1" live
   copy, "arg1 = arg1;" and "r = arg1 - q*2" (all unchanged - gcc coalesces them).
   Permuter 6 min from this body: base 355 -> 260, but both finds were those q*0x78
   splits, so its score does not transfer to objdiff.
   Presets: gcc-2.6.0 99.23, gcc-2.7.2-cdk 89.0, -O3 compile-failed. The unit cannot
   switch to 2.6.0 (BattleBeginActorStatAnimation 93.18, BattleReleaseCharSlot 92.28,
   four more at 99.1-99.8), so this body would need a unit split to benefit.
   The register pair reads like a local_alloc tie: one basic block, the two values are
   the same in both compiles, only their order in the callee-saved pool differs.
   Round 471: three more spellings, all 95.45 / 424 with exactly the same 32 differing
   lines - the three masks into s32 locals (gcc folds them straight back into the call
   args), "r = arg1 % 2" written before "q = arg1 / 2", and arg1 % 2 inlined at both
   call sites with no r local. The mirror does not move. */
// 95.45%, 424 bytes = retail's exact size (106 insns). Two residuals, both allocator-side: (1) the callee-saved pair is MIRRORED - retail holds arg1 in $s3 and r in $s4, this body the other way round (every use mirrors: srl/addu/subu/andi/addiu/return); (2) 'andi a1,s2,0xfffc' is scheduled one slot EARLY (retail groups the three argument masks after the three sll/subu chains).
//     Round 482 re-measured 95.45 / 424 and took the -dl/-dg dump of the call-crossing set, which says the mirror is NOT a ref-count margin: the nine call-crossing pseudos are 74 (9 refs / 71 insns, SI, quotient 1.52 = arg1), 82 (4/28), 75 (4/45), 83 (3/22), 96 (3/39), 78 (3/50 ptr), 84 (2/17 = r), 72 (2/12 QI), 79 (2/27 QI); r sits 3.2x BELOW arg1 in the priority quotient, so the hand-out here is not the ascending quotient order the levers describe and no spelling of either value moves the pair. Do not spend another lane on it without a new allocator idea.
//     Dead already (see rounds 465-471): q*0x78 into an s32 local then and 0xF8; a char holding the masked value hoisted above 'arg2 = arg2 + rows'; an 'n = arg1' live copy; 'r = arg1 - q*2'; arg1 % 2 inlined at both call sites; the three masks into s32 locals; r computed before q; six minutes of permuter (base 355 -> 260, both finds are the q*0x78 splits and do not transfer). Presets: gcc-2.6.0 99.23 (the unit cannot switch - BattleBeginActorStatAnimation 93.18, BattleReleaseCharSlot 92.28, four more at 99.1-99.8), gcc-2.7.2-cdk 89.0, -O3 compile-failed.
// Round 582 re-measured 95.45 / 424 bytes / 106 insns (retail's exact size, unchanged; round 482's -dl/-dg read of the call-crossing set stands: r sits 3.2x BELOW arg1 in the priority quotient, so no spelling of either value moves the mirrored callee-saved pair, and residual (2) 'andi a1,s2,0xfffc' one slot early is sched2's argument-mask grouping). No new allocator idea this round - parked deliberately.
// ROUND 626: un-parked and re-measured 95.45 / 424 / 106 (best unchanged). Four new spellings, all measured:
//   1. 'r = arg1 - q * 2;' in place of 'r = arg1 % 2' - the arithmetic form of retail's own
//      'sll s4,s0,1 / subu s4,s3,s4' pair, with no %-expansion in the tree: BYTE-IDENTICAL, same
//      95.45 / 424 / 32 differing lines, so the mod expansion is not what holds the pair.
//   2. the sibling func_80086C88's spelling of the two arg1 products - named 'quad = arg1 * 4;' and
//      'ofs = arg1 * 0x50;' locals with '(y + quad) & 0xFFFC' and the func_80076D58 offset off 'ofs':
//      BYTE-IDENTICAL again (95.45 / 424). Two more allocnos do not re-rank arg1 against r.
//   3. the one-iteration 'do { } while (0);' barrier that flipped supposedly-closed pairs in rounds
//      482 and 612 is FALSIFIED here at BOTH candidate seams: wrapped around the 'LoadImage(&rect, *arg4);'
//      statement (immediately after r's last use) 91.23 / 424 / 52 lines, and it also rotates $s6/$s7;
//      wrapped around the 'len = SystemRenderStringEntry(...)' statement 90.77 / 424 / 98 lines, where the
//      label rotates the WHOLE saved set (arg1 to $s5, arg0 and q down one). Neither barrier is a knob on
//      this pair, so the mirror is not a block-structure question either.
//   Nothing left in the spelling space for residual (1); do not re-brief without a new allocator idea.
// PARKED 95.45%, 424 bytes / 106 insns = retail's EXACT size (read the .size). Round 636 redo:
// un-parked and re-measured 95.45 (rounds 482/582/626 stand). Two residuals, size exact:
//   1. the callee-saved pair is MIRRORED: retail holds arg1 in s3 and r in s4, this body the other
//      way round (every use mirrors: srl/addu/subu/andi/addiu/return). The -dl/-dg dump (round 482)
//      reads arg1 as pseudo 74 (9 refs / 71 insns, SI, quotient 1.52) and r as 84 (2 refs / 17
//      insns), 3.2x apart, and the flip needs r's live range under 5 insns - closed by arithmetic.
//   2. "andi a1,s2,0xfffc" is scheduled one slot EARLY: retail groups the three argument masks
//      after the three sll/subu chains (sll v0,s3,0x4 / li a2,0xc8 / subu / sll s1,0x3 / andi a1 /
//      andi a2 / andi a3), this body emits the a1 mask first. sched1 runs before regalloc, so this
//      one is not downstream of residual 1.
//   Measured this round, all rejected:
//   - "u32 step = arg1;" feeding every non-division use of arg1 (the round-389 same-width copy with
//     the other signedness): BYTE-IDENTICAL, 95.45 / 424 / 32 lines - the copy is coalesced.
//   - "r = arg1 % 2" moved down to just above its first use, to shorten its live range: WRONG CODE
//     (the func_80076D58 call reads r before the def) and 56.22 / 416 anyway; reverted. The call is
//     r's first use, so there is no later position to try.
//   - a one-iteration do-while barrier around the BattleSetPolyFT4RectH13 call (the one seam round
//     626 did not try): 90.42 / 424 / 66 differing lines, it rotates the whole saved set (s6/s7 too).
//   Dead already (do not retry): rounds 465-471/482/582/626 - q*0x78 into an s32 then and 0xF8, a
//   char holding the masked value, an "n = arg1" live copy, "r = arg1 - q*2", arg1 % 2 inlined at
//   both call sites, the three masks into s32 locals, r computed before q, the barriers around the
//   LoadImage statement and around the SystemRenderStringEntry statement, six minutes of permuter
//   (base 355 -> 260; both finds were the q*0x78 splits and do not transfer to objdiff).
//   Presets: gcc-2.6.0 99.23 (the unit cannot switch: BattleBeginActorStatAnimation 93.18,
//   BattleReleaseCharSlot 92.28, four more at 99.1-99.8), gcc-2.7.2-cdk 89.0, -O3 compile-failed.
// Round 660 redo: un-parked and re-measured 95.45 / 424 bytes / 106 insns = retail's exact size (the round-636 note's number is current). Residuals unchanged: (1) the callee-saved mirror arg1 in s4 / r in s3 against retail's s3/s4, (2) 'andi a1,s2,0xfffc' one slot early. Nothing new was spelled this round: the dead list below covers the whole spelling space measured over rounds 465-636.
// Round 700 redo: un-parked and re-measured 95.45 / 424 bytes / 106 insns (retail's exact size), the two
// residuals unchanged and nothing new spelled - the note below is 8 rounds deep and its dead list holds. One point
// worth recording for the next lane: -dl puts NINE call-crossing pseudos for NINE callee-saved registers (s0-s8),
// so the hand-out is a total order with no spare and the arg1/r mirror is one inversion in it; a permuter run is
// not the tool (six minutes already measured base 355 -> 260 that does not transfer).
// Round 697 redo: re-measured 95.45 / 424 bytes / 106 insns (unchanged; the round-700 number is current).
// Two things measured this round, both for residual (2), the three moved tail instructions:
//   - hoisting the two unmasked argument chains into s32 locals ("x = 0xC8 - arg1 * 0x10; u = q * 0x78;"
//     declared at the top, then "x & 0xFFF8, u & 0xF8" at the call) is BYTE-IDENTICAL to the body below:
//     gcc re-inlines a single-use local back into the argument, so forward per-argument expansion cannot be
//     reordered that way. Retail's order (a2 chain, a3 chain, then the three masks in argument order) is not
//     reachable by hoisting.
//   - a "do { } while (0);" barrier between the y statement and the BattleSetPolyFT4RectH13 call, the depot's
//     block-boundary lever: WORSE, 91.25 / 424 / 44 differing lines - it rotates the whole saved set.
// PARKED 95.45%, 424 bytes / 106 insns = retail's EXACT size (round 706 redo: un-parked, re-measured 95.45, body unchanged from round 700's). Residuals are still exactly two, both unchanged: (1) the callee-saved mirror - retail holds arg1 in s3 and arg1%2 in s4, this body the other way round (s3/%2, s4/arg1) in every use; (2) 'andi a1,s2,0xfffc' one slot early and 'sll s1,s1,0x3' two slots late, i.e. retail emits the arg3 chain + the q*15<<3 shift before the andi group and this body emits the arg2 mask first. Read the .size: 106 insns, 424 bytes, so no instruction is missing.
// Measured this round (all rejected, all at 424 bytes):
// - 'n = arg1; q = n / 2; r = n % 2;' (a copy feeding only the div/mod, so it cannot stretch any other use): BYTE-IDENTICAL 95.45 / 32 differing lines - the copy is coalesced, same as the round-700 'u32 step = arg1;' result.
// - a one-iteration 'do { } while (0);' barrier between 'r = arg1 % 2;' and the func_80076D58 call (the seam rounds 626/660/697 did not try): 73.41 / 424 / 80 differing lines - it rotates the entire saved set, so the entry block's statement split is not the knob either.
// - declaration order with 'RECT rect;' declared first: BYTE-IDENTICAL 95.45 / 32 lines.
// Nothing left in the spelling space; the two residuals are one problem (the tail order proves the RTL is not identical to retail's, and no probed spelling changes it). Do not re-brief without a new allocator idea. Presets (round 636): 2.6.0 99.23 (unit cannot switch), cdk 89.0.
// Round 729 redo: un-parked, re-measured 95.45 / 424 bytes / 106 insns (retail's exact size). The two
// residuals are unchanged: (1) the arg1/r callee-saved mirror (retail s3=arg1, s4=r; this body the other
// way), (2) the tail group - retail emits the a2 chain, then the a3 sll, then andi a1/a2/a3 together,
// while this body interleaves each andi with its own chain. Measured this round, all rejected, all at
// 424 bytes:
// - dropping the dead 'pColumnWork' assignment out of the a0 expression: BYTE-IDENTICAL 95.45 (kept - tidier).
// - the three raw argument values hoisted into locals (y = arg2*0x10 + 0x50 + arg1*4; x = 0xC8 - arg1*0x10;
//   w = q*0x78) with the masks left at the call: 94.96 / 424 / 46 differing lines. gcc re-inlines the
//   single-use locals AND the two extra live values rotate s7/s8, so the mask grouping is not reachable
//   from that side.
// - 's32 r;' declared before 's32 q;': BYTE-IDENTICAL 95.45 (reverted).
// Conclusion: residual (2) needs retail's three masks to be one RTL group separate from the raws, and
// every single-use local is re-inlined, so no spelling in this body separates them.
// Round 749 redo: NEW BEST 96.33% / 424 bytes / 106 insns = retail's EXACT size and count (the
// round-729 body was 95.45). Its conclusion that the three masks cannot be one RTL group is FALSE.
// Three measurements this round, in order:
// - the x and w arguments masked into locals ('u16 x = (0xC8 - arg1 * 0x10) & 0xFFF8;' and
//   'u8 w = (q * 0x78) & 0xF8;', y masked inline at the call): 93.52 / 424 / 106, and the andi
//   group comes out CONTIGUOUS in retail's own order (a1,a2,a3) after both chains - residual (2)
//   of the note above was a body-shape fact, not an RTL one. The price is that the y chain
//   (sll/addiu/addu) slides below the x/w chains.
// - adding 'y = y + arg1 * 4;' as its own statement and masking at the call ('y & 0xFFFC'):
//   96.33 / 424 / 106 with the andi group still retail's - the whole of residual (2) is gone.
// - keeping only 'w' as a local with x inline at the call: 94.49 / 424 / 106 (the andi group is
//   right but the x chain re-forms in place), so both masked locals are load-bearing.
// What is left is ONE 4-way callee-saved rotation: retail s1=arg0 s2=arg2 s3=arg1 s4=r, this body
// s1=arg2 s2=arg0 s3=r s4=arg1. Read off the .lreg dump of the 95.45 body (all quantities are
// "in block 0" and global_alloc had 1 reg to place, so local-alloc's block order decides):
// arg1 9 refs / 71 insns / 5 calls, q 4 / 28 / 3, r 3 / 22 / 2 - not ref-ordered, and the whole
// saved set re-rotates when the local set changes, so the next lane must dump THIS body
// (cpp the unit, then cc1 with -da -dl -dg) before spelling anything.
// Presets re-screened this round (try_flags --all --gcc gcc-2.6.0-psx): 2.6.0 scores 99.23 on
// this stub but breaks nine already-matched functions of the unit (BattleBeginActorStatAnimation
// 93.18, BattleReleaseCharSlot 92.28, BattleAllocCharSlot 86.75, and six more at 99.2-99.8), so the
// unit cannot switch - and a split would buy a 99.23 stub at best, which is not a match.
// PARKED 99.23%, 424 bytes / 106 insns = retail's EXACT size and instruction count.
//   Round 766 lane: NEW BEST 96.33 -> 99.23 in TWO measured steps, both pure allocno re-ranking
//   (every instruction is retail's own, in retail's own order):
//   1. the y argument's mask hoisted into its own local - 'yMasked = y & 0xFFFC;' right after
//      'y = y + arg1 * 4;', passed to BattleSetPolyFT4RectH13 as yMasked instead of the inline
//      'y & 0xFFFC': 96.33 -> 98.12. The inline mask is what made gcc slide the y chain's last
//      addu below the x chain (residual (2) of every earlier note); with the mask in its own
//      statement the emitted stream is retail's: complete y chain, x chain, then the andi group
//      in argument order a1,a2,a3, 28 differing lines left = registers only.
//   2. 'u32 yMasked' (was u16): 98.12 -> 99.23, and it also flipped the arg0/w pair into retail's
//      s1 while y landed in s2. The width of that one local is the knob - a HImode allocno and an
//      SImode one sort differently in block_alloc; measured on the same body: s32/u_int = 99.23
//      (identical to u32), u16 = 98.12, and x/w widths are load-bearing the other way (x as
//      u32/s32 or w as u32 = 97.34/95.x, so x must stay u16 and w u8).
//   NAMED RESIDUAL: ONE mirrored callee-saved pair. Retail keeps arg1 in s3 and r = arg1 % 2 in
//   s4; this body the other way (arg1 s4, r s3), so 7 of the 28 differing lines are the
//   sll/srl/subu/addu/andi/move/addiu renames through those two registers. Everything else IS
//   retail's map: s0 = q then len&0xFF, s1 = arg0 then w, s2 = y, s8 = arg1*4, s5 = arg3,
//   s6 = arg5, s7 = arg4.
//   -dl on this body: arg1 9 refs / 71 insns / 5 calls, y(arg2) 4 / 45, q 4 / 28, r 3 / 22,
//   arg0 2 / 12 - and the save order (= block_alloc order) is arg1, arg2, q, r, arg0 in BOTH
//   bodies, so only the register hand-out differs. Measured dead this round on this body, all at
//   424 bytes: arg2 written back vs a 'slot' local vs 'arg2 += rows' (all 98.12), 'u8 charId =
//   arg0' local (98.12), 's32 quad = arg1 * 4' (98.12), yMasked defined at the call site or last
//   of the three derived locals (96.33), r as u32/u_int (99.23, no move), r as s16/u8
//   (97.2/97.7), q as u32/s16 (97.3), rows as u16 (99.13), y as one expression, y in place,
//   x-w before the y chain, '(arg1 << 4)' for the x chain, 'rows + arg2' operand order
//   (90.7-95.1).
//   Round 767 spent the permuter budget on THIS body: tools/scripts/permute.sh --minutes 15 -j 2
//   came back PERMUTER_NONE base=80 best=80, 8602 iterations - flat. Round 706's own two 3-minute
//   runs on the 95.45 body were 25/25 as well. Read together with round 706 (a branch-free body
//   has one basic block, so no barrier or copy seam can move a statement) and the identity of the
//   save order in both bodies (arg1, arg2, q, r, arg0), that closes the axes this lane can reach:
//   block structure, statement order, declaration order, local widths and the copy spellings are
//   all measured dead, and the pair is decided by the qty list's register preference, which no
//   source spelling reaches. Do not re-brief the pair; the body is retail's to the register name.
// PARKED 99.23%, 424 bytes / 106 insns = retail's EXACT size and instruction count.
//    The 28 differing lines are ONE mirrored callee-saved pair and nothing else: retail
//    s3 = arg1 and s4 = arg1 % 2, this body the other way round. Every instruction is
//    retail's own, in retail's own order, including the andi group a1,a2,a3; the -dl dump
//    has every quantity "in block 0" and only 1 reg (arg1*4, qty 98) reaching global_alloc.
//    Round 771 re-measured this body at 99.23 and added three measurements:
//    - a "do { } while (0);" between "r = arg1 % 2;" and the first call (this splits the
//      single block, so all six parameters become global_alloc allocnos): 77.04% / 424 / 106,
//      the whole s-set re-rotates wholesale - so the pair is a local_alloc hand-out inside
//      one block; do not re-try block barriers on it.
//    - "r = arg1 - q * 2;" in place of "arg1 % 2": BYTE-IDENTICAL 99.23 (same divmod RTL).
//    - "r = arg1 % 2;" written BEFORE "q = arg1 / 2;": 94.47% / 428 / 107 - it does put
//      arg1 in retail's s3, but the remainder then no longer shares q's quotient and costs
//      an extra move plus 4 bytes, so it cannot link.
//    Permuter: round 767 (15 min, 8602 iterations) and round 771 (3 min, 1206) are both
//    PERMUTER_NONE base=80 best=80 on this body - not a local-edit question.
//    Presets: gcc-2.6.0 99.23 but it breaks nine already-matched functions of the unit,
//    gcc-2.7.2-cdk 89.0.
//    Dead already (rounds 465-471, 729, 749, 766): declaration order, statement order,
//    "r = arg1 - q*2", arg1 % 2 inlined at both call sites, a dead "n = arg1" copy, and the
//    masked-argument locals' widths (x must stay u16, w u8; yMasked u32/s32 = 99.23 against
//    u16 = 98.12). NAMED RESIDUAL: the arg1/r callee-saved hand-out, unreachable from source.
// 
/*
// PARK_LIVE: 99.23% 424 bytes / 106 insns, retail 424/106
s32 func_80086028(u8 arg0, s32 arg1, s32 arg2, u8 arg3, u32 **arg4, u8 arg5) {
    s32 y;
    s32 q;
    s32 r;
    s32 len;
    s32 rows;
    u16 x;
    u8 w;
    u32 yMasked;
    RECT rect;

    q = arg1 / 2;
    r = arg1 % 2;
    func_80076D58((u8 *)(s32)(arg1 * 0x50 + (0x5550 + (s32)g_BattleSpriteColumnWork)), r, 3);
    len = SystemRenderStringEntry((u8 *)GetStringEntryFromBank(g_BattleActorCharIds[arg0], arg3), *arg4, 0x1B, r);
    rect.x = q * 0x1E + 0x3C0;
    rect.y = 0x1A;
    rect.w = 0x1E;
    rect.h = 0xD;
    LoadImage(&rect, *arg4);
    rows = arg5 + 1;
    arg2 = arg2 + rows;
    y = arg2 * 0x10 + 0x50;
    y = y + arg1 * 4;
    yMasked = y & 0xFFFC;
    x = (0xC8 - arg1 * 0x10) & 0xFFF8;
    w = (q * 0x78) & 0xF8;
    BattleSetPolyFT4RectH13((POLY_FT4 *)(s32)((arg1 * 2 + ((s32 *)g_BattlePrimStartIndex)[0]) * 0x28 + (0x5550 + (s32)g_BattleSpriteColumnWork)),
                  yMasked,
                  x,
                  w,
                  0x1A,
                  len);
    g_BattleSpriteColumnWork[0x5D80]++;
    return arg1 + 1;
}*/
INCLUDE_ASM("asm/battle/nonmatchings/main/misc13", func_80086028);



















// 2488 bytes / 622 insns = retail's exact size and instruction count;
// tools/scripts/check_bin.sh battle prints OK, so every byte is retail's.
// objdiff reads 99.86 only through two folds it cannot do: the two jtbl_
// operands (.rodata + table-relative lw offset) and `lbu 86(at)` for the typed
// g_BattleWorkBlock[arg1] access (the original names g_BattleSlotBank14TextRows). The last
// displaced pair closed by writing `drawn = 1;` AFTER the func_80086028 call:
// written before it, sched1 hoists `li s7,1` to the head of the join block and
// the `move a1,s5` argument copy sinks below the arg1 * 0x170 chain (99.41).
void BattleDrawCommandSlotRows(u8 arg0, u8 arg1) {
    s32 i;
    s32 j;
    s32 matched;
    s32 o;
    s32 row;
    s32 drawn;
    u8 spriteId;
    u8 *pRow;
    u8 *pKey;

    row = 0;
    drawn = 0;
    // a byte-offset walk of the three pointers: retail's counter steps by 4 and stops at 12
    for (o = 0; o < BATTLE_COMMAND_TEXT_BUFFER_COUNT * 4; o += 4) {
        *(u_long **)((u8 *)g_BattleSlotTextBuffers + o) = BattleAllocTextBuffer(BATTLE_COMMAND_TEXT_BUFFER_SIZE);
    }
    (g_BattleCommandQueue + g_BattleCommandQueue[0x2D6])[0x2CC] = arg0 + 0xFC;
    g_BattleCommandQueue[0x2D6] = g_BattleCommandQueue[0x2D6] + 1;
    if (g_BattleCommandQueue[0x2E4] != 0) {
        (g_BattleCommandQueue + g_BattleCommandQueue[0x2D6])[0x2CB] = BATTLE_COMMAND_NONE;
    }
    for (i = 0; i < BATTLE_COMMAND_SLOT_COUNT; i++) {
        pRow = g_BattleCommandSlotRows[i];
        for (j = 0; j < BATTLE_COMMAND_KEY_LENGTH; j++) {
            pKey = g_BattleCommandQueue + j;
            if (pKey[0x2CC] != pRow[j]) {
                matched = 0;
                break;
            }
            matched = 1;
        }
        if (matched) {
            break;
        }
    }
    matched = i;
    if (g_BattleCommandQueue[0x2E4] != 0) {
        (g_BattleCommandQueue + g_BattleCommandQueue[0x2D6])[0x2CB] = arg0 + 0xFC;
    }
    g_BattleSpriteColumns->packageCount[0x11] = 0;
    g_BattleSpriteColumns->packageCount[0x10] = 0;
    for (i = 0; i < g_BattleCommandQueue[0x2D6]; i++) {
        switch ((g_BattleCommandQueue + i)[0x2CC]) {
        case 0:
            spriteId = 0x5D;
            break;
        case 2:
            spriteId = 0x5E;
            break;
        case 3:
            spriteId = 0x5F;
            break;
        }
        g_BattleSpriteColumns->packageCount[0x11] += BattleDrawSpritePackage(spriteId,
                                    (s32)((g_BattleSpriteColumns->packageCount[0x11] * 0x50) +
                                          (s32)g_BattleSpriteColumns->commandRowArea),
                                    i * 0x10 + 0x50, 0xD0 - row * 0x10);
    }
    j = 0;
    switch (matched) {
    case 0:
        j++;
    case 1:
        j++;
    case 2:
        j++;
    case 3:
        j++;
    case 4:
        j++;
    case 5:
        j++;
    case 6:
        j++;
    case 7:
        j++;
    case 8:
        j++;
    case 9:
        j++;
    case 10:
        j++;
    case 11:
        j++;
    case BATTLE_COMMAND_SLOT_COUNT - 1:
        if ((u16)BattleMaskHasStatusBit(g_GameState.conditionRows[g_BattleActorCharIds[arg1]].commandMask,
                                        g_BattleCommandStatusBytes[g_BattleWorkBlock[arg1].characterId][0xC - j]) != 0) {
            if (*(u16 *)((g_BattleCommandQueue - -(arg1 * 0x40)) + 0x20) == 0) {
                if (g_BattleCommandQueue[0x2E4] == 0) {
                    g_BattleSpriteColumns->packageCount[0x11] += BattleDrawSpritePackage(7,
                                                (s32)((g_BattleSpriteColumns->packageCount[0x11] * 0x50) +
                                                      (s32)g_BattleSpriteColumns->commandRowArea),
                                                i * 0x10 + 0x50, 0xD0 - row * 0x10);
                } else {
                    i -= 1;
                }
                row = func_80086028(arg1, row, i,
                                    g_BattleCommandStatusBytes[g_BattleWorkBlock[arg1].characterId][0xC - j],
                                    &g_BattleSlotTextBuffers[row / BATTLE_TEXT_ROWS_PER_BUFFER], 0);
                drawn = 1;
            }
        }
        break;
    }
    if (g_BattleCommandQueue[0x2E4] != 0 && drawn != 0) {
        g_BattleSpriteColumns->primStart[0xD] = g_BattlePrimStartIndex[0];
        g_BattleCommandQueue[0x2DC] = g_BattleCommandStatusBytes[g_BattleWorkBlock[arg1].characterId][0xC - j] + 8;
        g_BattleSpriteColumns->primStart[0xC] = g_BattlePrimStartIndex[0];
        g_BattleDisplayState[0xA8] = 1;
        BattleUpdateFrame();
        for (o = 0; o < BATTLE_COMMAND_TEXT_BUFFER_COUNT * 4; o += 4) {
            HeapFree(*(u_long **)((u8 *)g_BattleSlotTextBuffers + o));
        }
        return;
    }
    j = 0;
    switch (matched) {
    case 0:
        j++;
    case 1:
        j++;
    case 2:
        j++;
    case 3:
        j++;
    case 4:
        j++;
    case 5:
        j++;
    case 8:
        if ((u16)BattleMaskHasStatusBit(g_GameState.conditionRows[g_BattleActorCharIds[arg1]].commandMask,
                                        g_BattleCommandStatusBytes[g_BattleWorkBlock[arg1].characterId][0x13 - j]) != 0) {
            if (*(u16 *)((g_BattleCommandQueue - -(arg1 * 0x40)) + 0x1C) == 0) {
                if (*(u16 *)((g_BattleCommandQueue - -(arg1 * 0x40)) + 0x20) == 0) {
                    g_BattleSpriteColumns->packageCount[0x11] += BattleDrawSpritePackage(8,
                                                (s32)((g_BattleSpriteColumns->packageCount[0x11] * 0x50) +
                                                      (s32)g_BattleSpriteColumns->commandRowArea),
                                                i * 0x10 + 0x54, 0xD0 - row * 0x10);
                    g_BattleSpriteColumns->packageCount[0x11] += BattleDrawSpritePackage(7,
                                                (s32)((g_BattleSpriteColumns->packageCount[0x11] * 0x50) +
                                                      (s32)g_BattleSpriteColumns->commandRowArea),
                                                (i + 1) * 0x10 + 0x54, 0xD0 - row * 0x10);
                    row = func_80086028(arg1, row, i,
                                        g_BattleCommandStatusBytes[g_BattleWorkBlock[arg1].characterId][0x13 - j],
                                        &g_BattleSlotTextBuffers[row / BATTLE_TEXT_ROWS_PER_BUFFER], 1);
                }
            }
        }
        break;
    }
    j = 0;
    switch (matched) {
    case 0:
        j++;
    case 1:
        j++;
    case 3:
        if ((u16)BattleMaskHasStatusBit(g_GameState.conditionRows[g_BattleActorCharIds[arg1]].commandMask,
                                        g_BattleCommandStatusBytes[g_BattleWorkBlock[arg1].characterId][0x16 - j]) != 0) {
            if (*(u16 *)((g_BattleCommandQueue - -(arg1 * 0x40)) + 0x1E) == 0) {
                if (*(u16 *)((g_BattleCommandQueue - -(arg1 * 0x40)) + 0x20) == 0) {
                    g_BattleSpriteColumns->packageCount[0x11] += BattleDrawSpritePackage(9,
                                                (s32)((g_BattleSpriteColumns->packageCount[0x11] * 0x50) +
                                                      (s32)g_BattleSpriteColumns->commandRowArea),
                                                i * 0x10 + 0x58, 0xD0 - row * 0x10);
                    g_BattleSpriteColumns->packageCount[0x11] += BattleDrawSpritePackage(7,
                                                (s32)((g_BattleSpriteColumns->packageCount[0x11] * 0x50) +
                                                      (s32)g_BattleSpriteColumns->commandRowArea),
                                                (i + 1) * 0x10 + 0x58, 0xD0 - row * 0x10);
                    func_80086028(arg1, row, i,
                                  g_BattleCommandStatusBytes[g_BattleWorkBlock[arg1].characterId][0x16 - j],
                                  &g_BattleSlotTextBuffers[row / BATTLE_TEXT_ROWS_PER_BUFFER], 1);
                }
            }
        }
        break;
    }
    g_BattleSpriteColumns->primStart[0xD] = g_BattlePrimStartIndex[0];
    g_BattleSpriteColumns->primStart[0xC] = g_BattlePrimStartIndex[0];
    g_BattleDisplayState[0xA8] = 1;
    BattleUpdateFrame();
    for (o = 0; o < BATTLE_COMMAND_TEXT_BUFFER_COUNT * 4; o += 4) {
        HeapFree(*(u_long **)((u8 *)g_BattleSlotTextBuffers + o));
    }
}



u8 BattleCheckActorCommandAvailable(s32 arg0, u8 arg1) {
    s32 ok = 1;
    s32 idx;

    idx = arg0 + (g_BattleCommandQueue[0x2CC] + 1) * 3;
    if (g_BattleCommandQueue[0x2D6] != 0) {
        if (g_BattleCommandCharIndex[0] == 4) {
            idx = arg0 + 0xC;
        }
        if ((u16)BattleMaskHasStatusBit(g_GameState.conditionRows[g_BattleActorCharIds[arg1]].gearCommandMask,
                               g_BattleCommandStatusMasks[idx & 0xFF]) != 0) {
            if (g_BattleCommandQueue[0x2CC] != BATTLE_COMMAND_NONE && g_BattleCommandCharIndex[0] != 4 && g_BattleCommandCharIndex[0] < g_BattleCommandQueue[0x2CC] + 1) {
                ok = 0;
            }
        } else {
            ok = 0;
        }
    }
    return ok;
}
/* 87.15%, 784 bytes (= retail). Structure and instruction multiset are retail's:
   same call set and order, 0x78 frame, the same ten saved registers, `count`
   spilled to 0x48 and the incoming stack parameter arg4 kept in s6.
   Two measured levers, both worth several points and both real source: the first
   two parameters are `u8` (declaring arg0 s32 is 80.99%, arg3 s32 84.69% - retail
   masks each once, in place, and reuses the masked value, which only happens when
   the parameter itself is narrow).
   The header rect must be its own `RECT rect;` beside `RECT rects[4]`: with a single
   `RECT rects[5]` and rects[count + 1] indexing gcc CSEs the array base with the
   LoadImage argument, hoists it above the first call, spills it and rematerialises
   arg4 (796 bytes, 81.88%); splitting the declaration frees the register that keeps
   arg4 in s6. `arg3` needs the (u8) spelling at its second use
   (g_BattlePrimStartIndex + arg3 * 2) or gcc masks twice and s4/s5 swap.
   Residual, all measured:
   1. Two register pairs are swapped: retail has arg1 in s7 and the
      g_BattleValueDigitSpriteIds base in fp, this build the other way round.
   2. The digit loop. Retail reloads `count` from 0x48 and re-forms both bases every
      iteration (`addiu a0,sp,0x20`, `addiu v0,sp,0x18`, `sll`, two `addu`, stores at
      8/0xA/0xC/0xE off the rect base); this build keeps a bumped pointer in s0 and
      stores at 0/2/4/6. That pointer costs the register retail keeps
      `g_BattleValueDigitSpriteIds + 4` in, so the loop bound here is re-formed with
      lui/addiu each iteration, and x lands in s1 instead of s0.
   3. `g_BattleDigitImageBuffers[id]` comes out la + addu + lw where retail has the
      lui $at / addu $at / lw %lo form (the array-extern and cast spellings were
      measured dead in round 311; misc16_r2's BattleBuildCommandGridText reports the same form).
   Permuter from this body: 1548 iterations base=3486 best=2661 (found u8 arg0),
   1251 iterations base=2466 best=1991 (found u8 arg3).
   ROUND 313, the residual is now ONE register choice, and it is a swap of which
   loop invariant gcc hoists: retail keeps the loop BOUND in $s1 (`addiu s1,fp,4`
   in the BattleParseNumberToDigits delay slot, `slt v0,fp,s1`) and re-forms the
   rect base inside the loop (`addiu v0,sp,0x18` + `addu`), while this build keeps
   a bumped rect pointer in $s0 (`addiu s0,s0,8`, stores at 0/2/4/6, the callee's
   argument passed from it) and rematerialises the bound with lui/addiu every
   iteration. Same three loop registers (ids base, x, one more), chosen differently.
   Measured this round, all worse than the 784-byte body above: one `RECT rects[5]`
   with `rects[0]` as the header and `rects[count + 1]` for the digits (796, 81.88 -
   gcc keeps `&rects[0]` live across the four calls and spills it into the 0x48 slot,
   which then promotes count into $s6 and makes the index `(count + 1) * 8`); the same
   array with the four stores written as `*(s16 *)((u8 *)rects + count * 8 + k)` (800,
   80.14); a `RECT *pRect = &rects[count]` local for the stores with `&rects[count]` at
   the call (788, 84.40 - gcc still strength-reduces, and pRect costs the register s1);
   `volatile s32 count` (852, 70.82 - the reloads come back but so does a 68-byte body).
   cc1_probe on a self-contained replica of the loop shows the same hoisting on a
   nearly empty function, so this is loop.c's move_movables preferring the 2-use base
   over the 1-use bound, not a register limit: no source spelling found that makes it
   hoist the bound instead.
   ROUND 328: the real residual is that loop.c creates a strength-reduced BIV for
   `rects[count]` (5 uses in the taken path) and that BIV's base takes the register
   retail spends on `g_BattleValueDigitSpriteIds + 4`; retail has no BIV at all, it
   re-forms `&rects[0]` and `&rect` from $sp every iteration (one `addiu` each) and
   keeps only the ids pointer, x and the bound. Measured this round, all at retail's
   784 bytes and all still IV-ing: a source pointer walk (add `u8 *pDigit` /
   `u8 *pDigitEnd` locals and `for (pDigit = ids; pDigit < pDigitEnd; pDigit++)`)
   makes gcc duplicate the exit test (`sltu`+`beqz` guard on top of the rotated loop)
   and keep the element pointer, 79.19%; `volatile RECT rects[4]` keeps the IV too and
   loses retail's store order, 85.47%; writing the four stores in retail's own order
   (w, x, y, h instead of x, y, w, h) changes nothing, 87.15 - gcc reorders them to
   x, 6, 0, 0xD in both spellings where retail emits 6, x, 0, 0xD. Presets screened:
   gcc-2.7.2-cdk 79.01, -G0 87.15, gcc-2.6.0 91.87 (PRESET_260 reported; the unit
   cannot switch - 2.6.0 drops BattleResetActorStatDisplay to 99.19,
   BattleCheckCommandKeyStatusBit to 99.78 and BattleInitSlotRowsForActor to 99.44).
   ROUND 400: un-parked and re-measured unchanged (87.15%, 784 bytes, 196 insns =
   retail's). m2c_draft decodes the digit loop to the same shape this body has (an
   ids pointer walked to g_BattleValueDigitSpriteIds + 4, the four stores sharing one
   count*8 off the rect base), so there is no structural port left: the residual is
   the BIV/mirror, not a body.
   ROUND 426: un-parked and re-measured unchanged, 87.15% / 784 bytes / 196 insns
   (retail 784 / 196), so byte and instruction counts are already exact. Read whole,
   the diff is ONE shift: retail has s7 = arg1 and s8 = the g_BattleValueDigitSpriteIds
   cursor with its bound (ids + 4) in s1; this body has s8 = arg1 and s7 = the cursor
   with the bound rematerialised (lui/addiu) every iteration and s1 holding the loop's
   exit test. Everything else that differs follows from that: this body keeps the
   strength-reduced rects[count] base in s0 and bumps it by 8, retail has no BIV and
   re-forms sp+24+count*8 each iteration, so the saved-register order is a symptom of
   the BIV rather than a second bug. Nothing new was tried this round.
   ROUND 597 (redo lane, re-measured 87.15 / 784 / 196 = retail's size first, three
   new bodies, all worse):
   - `RECT rects[5]` with the header at rects[0] and the digits at rects[count + 1] -
     the spelling retail's own store base implies (its stores sit at 8/0xA/0xC/0xE off
     sp+0x18+count*8, i.e. &rects[1]) - still 81.88 / 796 / 199: `&rects[0]` spills to
     0x48 (retail's count slot) and count promotes into s6.
   - goto-latch digit loop (`if (i < 4) { digit: ...; i++; if (i < 4) goto digit; }`,
     no NOTE_INSN_LOOP_BEG): 84.04 / 772 / 193. It does give retail's $at form at both
     g_BattleDigitImageBuffers sites and at the ids load, but with nothing hoisted count
     loses its 0x48 home (frame 0x70 against retail's 0x78) and the cursor/bound go too.
   - named byte offset (`s32 rectOfs = count * 8;` then `*(s16 *)((u8 *)rects +
     rectOfs + k)` at the four stores and `(RECT *)((u8 *)rects + rectOfs)` at the
     call, the round-575 straight-line lever): 80.17 / 800 / 200 - four separate
     `addiu v0,sp,0x1E; addu v0,v0,a1` per iteration instead of one shared base, so the
     lever does NOT transfer to a stack array indexed by a live giv. */
// ROUND 637 redo lane: un-parked and re-measured 87.15% / 784 bytes / 196 insns (retail 784 / 196,
//    so size and count are already exact); no new body. m2c_draft's decode is the same structure as this
//    body (ids pointer walked to +4, the four stores sharing count*8 off the rect base), so there is no
//    fresh port to try, and the two spellings the note above did not have - the digit loop as an explicit
//    pDigit/pDigitEnd walk (79.19) and the single RECT rects[5] / rects[count+1] array (81.88) - are
//    already measured dead here. The residual is still (1) the strength-reduced rects[count] base, which
//    costs the register retail keeps the ids bound (fp+4) in, and (2) the s7/fp swap that follows from it.
// ROUND 662 redo lane: re-measured the body below at 87.15% / 784 bytes / 196 insns (retail
//    784 / 196 - size and instruction count already exact). Three more spellings measured, all worse,
//    and one compiler screen; no new best.
//    THE RESIDUAL, named: retail hoists the digit loop's BOUND (s1 = g_BattleValueDigitSpriteIds + 4,
//    `addiu s1,s8,4` computed once before the loop, compared every iteration with `slt v0,s8,s1`) into
//    a callee-saved register, and does NOT strength-reduce the rect store base - it re-forms
//    `lw t0,count / sll v1,t0,3 / addiu v0,sp,24 / addu v1,v1,v0` each iteration. This body is the
//    mirror image: the rect base IS strength-reduced (s0 += 8) and the bound is REMATERIALISED per
//    iteration (`lui t0,%hi / addiu t0,t0,4`). Both compile to exactly 9 callee-saved registers, so the
//    allocator is choosing which of the two gets the 9th: retail gives it to the bound, this body to the
//    rect base. Every spelling that removes the rect BIV makes gcc spend the freed register on
//    something else instead (count promoted out of its 0x48 home, the g_BattleDigitImageBuffers base
//    hoisted into s4) and drops the score by 6-8 points. The s7/fp swap (retail arg1=s7, ids cursor=fp;
//    here arg1=s8/fp, ids cursor=s7) is downstream of that: the pre-loop code is instruction-identical
//    modulo those two names.
//    Measured dead this round (each was a full un-park + diff):
//    - explicit pDigit/pDigitEnd pointer walk, rects[count] stores: 79.19% / 784 / 196, frame 112 vs
//      retail 120. Reproduces round 597's number exactly and shows WHY it cannot work: a source-level
//      pointer loop makes gcc emit `sltu` (unsigned pointer compare) where retail has the SIGNED
//      `slt` of an int index, it promotes count into a register (retail keeps it at 0x48) and hoists
//      the digit-buffer base into s4 (retail reaches it through $at). Retail s8 is gcc's OWN BIV for
//      `g_BattleValueDigitSpriteIds[i]`, so retail's source is the indexed loop, not a pointer walk.
//    - back to the indexed loop, the `rects[5]`/`rects[count + 1]` array: 81.88 (round 597, re-read,
//      not retried), `s32 rectOfs = count * 8` byte offset: 80.17 (round 597, not retried).
//    PRESET SCREEN, do not repeat: this function scores 91.87% under gcc-2.6.0-psx (vs 87.15 here), so
//    the shape is an optimizer difference (2.6.0 does not strength-reduce the conditionally-incremented
//    index). The unit CANNOT switch: under 2.6.0 the matched neighbours drop (BattleResetActorStatDisplay
//    99.19, BattleClearCommandSlots 99.33) and under 2.7.2-cdk BattleResetActorStatDisplay drops to
//    71.76. Report PRESET_260 only; no unit change is justified by a 91.87 non-match.
// ROUND 671 lane: re-measured the body below at 87.15% / 784 bytes / 196 insns (retail 784 / 196 - size
//    and instruction count exact). Three more spellings measured, all worse; no new best. What they prove:
//    - the SINGLE-ARRAY spelling (RECT rects[BATTLE_VALUE_DIGIT_COUNT + 1], header at rects[0] passed to
//      LoadImage by ARRAY DECAY, digits at rects[count + 1]) re-confirms round 597's 81.88% / 796 / 199:
//      cc1 CSEs the array address across the LoadImage call and the loop and SPILLS it to 0x48 (retail's
//      count slot), then promotes count into s6. The same number comes out with "&rects[0]" as the argument,
//      so the spill is not the argument's spelling. Note the frame cannot settle this shape either way:
//      rect at 0x18 + rects[4] at 0x20 and one rects[5] at 0x18 both end at 0x40 (the arg2 spill).
//    - NEW, and the closest of the three: with the same 5-rect array but the digit rect taken as a POINTER
//      LOCAL inside the if (RECT *pRect = &rects[count + 1]; pRect->x = x; ...) the store base comes out
//      "addiu a0,sp,24" + "addu a0,a0,s1" - retail's sp+0x18 ANCHOR at last - with the four stores at disp
//      0/2/4/6 instead of retail's 8/0xA/0xC/0xE. 86.68% / 788 bytes / 197 insns. The giv is (count + 1) * 8
//      ("li s1,0x8" in the preheader, "addiu s1,s1,8" in the if), i.e. the +1 lands in the ACCUMULATOR
//      instead of the displacement, and the loop BOUND is still rematerialised every iteration. So all three
//      spellings of the rect access (subscript, named byte offset, pointer local) get the
//      conditional-increment BIV and the free callee-saved register goes to it, never to the bound - that
//      is the tie, now measured from three different constructs rather than assumed.
//    - a named loop-bound local (s32 digitCount = BATTLE_VALUE_DIGIT_COUNT; for (i = 0; i < digitCount; i++))
//      is BYTE-IDENTICAL to the literal (784 / 196 / 87.15): cc1 folds it, so the bound cannot be made a
//      non-constant value from the source.
//    Nothing else new: the s7/fp mirror and the "lui at / addu at,at,v0 / lw a1,lo(at)" form at
//    g_BattleDigitImageBuffers are downstream of the missing bound register (with the rect BIV in a
//    callee-saved register there is no spare register at the id load). Do not re-brief without a mechanism
//    for making cc1 skip the rect biv; the preset screen is dead already (gcc-2.6.0 91.87 and the unit
//    cannot switch).
// ROUND 683 lane: 87.15 -> 91.41% / 784 bytes / 196 insns (= retail's exact .size; the old body was
//    also 784/196, so the size was never the problem). THE RECT BIV IS GONE.
//    What closed it: the digit scan written as a GOTO back edge (no NOTE_INSN_LOOP_BEG, so loop.c
//    never strength-reduces rects[count] into a callee-saved accumulator) plus the ids walk and its
//    bound as SOURCE pointer locals (pDigit/pDigitEnd), which buys back everything loop.c provided -
//    `addiu s1,s8,4` in the preheader and the walked cursor s8 both come out exactly; the one thing
//    it cannot buy is retail's signed `slt v0,s8,s1` (a source pointer compare is `sltu`).
//    The loop now reproduces retail exactly at: the per-iteration `$at` form at
//    g_BattleDigitImageBuffers, count reloaded from 0x48 every iteration, `addiu t0,t0,1` with
//    `sw t0,72(sp)` in the jal delay slot, and - with the digit rects declared as members of the
//    BattleValueDigitRects struct below (header RECT at 0x0, digits at 0x8, frame still 0x78) -
//    retail's STORE addressing: anchor `addiu a1,sp,24` (= &header) + giv count*8, four stores at
//    disp 8/0xA/0xC/0xE.
//    Residual (26 differing lines), named:
//    1. gcc folds the digit rect's +8 into the CALL's base (`addiu a0,a0,8; addu a0,a1,a0`) where
//       retail folds it into the ARRAY base (`addiu a0,sp,32` in the beq delay slot, then
//       `addu a0,a0,v1`).
//    2. `sltu` where retail has `slt` - retail's loop IS loop.c-derived, so a goto spelling cannot
//       produce it.
//    3. the pre-loop block's scheduling (`andi s1,s1,0xff` / `lw t0,64(sp)` / `lui s0` order, and
//       retail's `lw v1,0(s0)` last).
//    The OTHER spelling measured this round: the same goto loop with the old declarations
//    (`RECT rect; RECT rects[4]`) gets residual 1 RIGHT (`addiu a0,sp,32` in the delay slot, matching)
//    but then gcc collapses both anchors onto sp+0x20, the store disp becomes 0..6 and the body is
//    one instruction SHORT: 93.52% / 780 / 195. So both halves of retail's two-base split are
//    reachable, just not in one compile - retail's source had two bases 8 apart.
//    Dead, do not retry: the rects[5] / rects[count+1] single array with this goto loop
//    (91.36% / 788 / 197 - the +1 goes into the GIV as (count+1)*8, two instructions over), and
//    `rects.digits + count` as the call argument (byte-identical to the subscript).
// The rects func_80086C88 hands to LoadImage and BattleLoadImageAndSync for the value
// digits: the sprite header it copies at 0x0 and one rect per blitted digit at 0x8.
typedef struct {
    /* 0x0 */ RECT header;
    /* 0x8 */ RECT digits[BATTLE_VALUE_DIGIT_COUNT];
} BattleValueDigitRects; // Size: 0x28

// RE-MEASURED (round 704 lane): 91.41% / 784 bytes / 196 insns, unchanged (26 differing lines).
//    Nothing new tried beyond the round-683 body: all three named residuals are unchanged
//    (the digits-vs-struct CSE anchor at the call argument, sltu-vs-slt on the pointer bound, and the
//    pre-block sched2 order). The typedef above and the two BATTLE_VALUE_DIGIT defines are LIVE
//    file-scope declarations the body needs to compile - without them an un-park is a cc1 parse error.

// ROUND 724 lane: 91.41 -> 91.74% / 784 bytes / 196 insns (retail 784 / 196, size exact), 26 -> 24
//    differing lines. ONE measured change, kept: the ids walk's bound test written as a SIGNED compare,
//    `if ((s32)pDigit < (s32)pDigitEnd) goto digit;`, which emits retail's `slt v0,s8,s1` in place of the
//    `sltu` a plain pointer compare produces. So round 683's claim that retail's slt is unreachable from a
//    goto spelling is WRONG - it needs the cast to kill the pointer-mode compare. (Cost: the two casts are
//    not the 1998 source's shape, so this function is ROUGH even when it links.)
//    THE STORE BLOCK IS NOW MEASURED FROM BOTH SIDES, and it is a hard either/or:
//    - struct form (BattleValueDigitRects rects, stores `rects.digits[count].x`, call `&rects.digits[count]`,
//      the body below): retail's STORE addressing exactly (anchor &header, giv count*8, disp 8/0xA/0xC/0xE)
//      but the call argument folds to (&header + giv) + 8, i.e. `addiu a0,a0,8` + `addu a0,a1,a0` where
//      retail hoists the constant `addiu a0,sp,32` into the beq delay slot and then `addu a0,a0,v1`:
//      784 / 196 / 91.74.
//    - SEPARATE locals (`RECT header; RECT digits[4];`, stores `(&header)[count + 1].x`, call
//      `&digits[count]`, and the header fields `header.x` ...): reproduces BOTH of retail's anchors (stores
//      at sp+0x18 + giv with disp 8, call base sp+0x20 + giv) and retail's 784 bytes / 196 insns, but the
//      register ROLES swap (count*8 lands in a0 and the store base in v1, retail the other way round) and the
//      `addiu sp,32` is scheduled AFTER the four stores instead of in the branch delay slot: 90.20.
//      Binding that address to a local assigned BEFORE the stores (`pRect = &digits[count];` then
//      `BattleLoadImageAndSync(pRect, ...)`) compiles BYTE-IDENTICALLY to it - the value is folded back, so
//      the schedule is sched2's, not the source's.
//    Dead this round, do not retry: the call argument through a pointer local assigned once outside the loop
//      (`pDigitRect = rects.digits;` ... `&pDigitRect[count]`) - 90.84% / 788 / 197, it takes the register
//      retail keeps the ids bound in and the bound is then rematerialised per iteration;
//      `rects.digits + count` as the argument - byte-identical to `&rects.digits[count]` (91.74 either way).
//    Remaining, unchanged in kind: the store block above (10 lines), the pre-block sched2 order (4 lines,
//      `lw v1,0(s0)` for primStart is hoisted to just after `lui s0` here, retail loads it last), and the
//      `andi a1,a1,0xfffe` / `sll-subu a2` order in both BattleSetPolyFT4RectH13 argument blocks (retail
//      defers the andi, this body emits it first).
// ROUND 744 lane: 91.74% / 784 / 196 re-measured (unchanged), and the EITHER/OR is now measured under a third compiler, so do not re-derive it.
//    - struct form (this body): retail's STORE addressing exactly (anchor sp+0x18, giv, disp 8/0xA/0xC/0xE) but the call arg is formed as (&rects.digits base) via addiu a0,a0,8 + addu, where retail hoists addiu a0,sp,32 into the beq delay slot then addu a0,a0,v1: 91.74 / 784 / 196.
//    - SEPARATE locals written honestly (RECT header; RECT digits[4]; stores digits[count].x, call &digits[count]): retail's CALL anchor exactly (addiu a0,sp,32 in the beq delay slot, addu a0,a0,giv) but then gcc anchors the stores on the same base, so the disp is 0..6 and the missing second anchor costs an instruction: 93.83 / 780 / 195 under Default, and 95.92 / 780 / 195 under gcc-2.6.0 (retail is 784 / 196). One instruction short in both = cannot link.
//    - Under gcc-2.6.0 this same struct body is 93.84 (so 2.6.0 is slightly kind to the function) and the unit's matched BattleDrawCommandRowSprites / BattleDrawSlotSpriteColumns stay 100.0 under it - a PRESET_260 lead for whoever screens the unit, NOT a match.
//    - gcc-2.7.2-cdk is out: 67.45.
//    Cause, one line: retail's compile kept TWO anchors 8 apart (sp+0x18 for the stores, sp+0x20 for the call); every source spelling tried makes gcc 2.7.2 CSE them into one, and the 788/197 pDigitRect spelling that does keep both takes the register retail keeps the ids bound in (note above).
// PARKED 93.84%, 784 bytes / 196 insns = retail's EXACT size and count (round 769 lane: un-parked, re-measured 91.74 then 93.84, 26 -> 20 differing lines). NEW BEST by transferring the func_80086028 round-749/766 MASKED-ARGUMENT-LOCAL lever, which closes BOTH BattleSetPolyFT4RectH13 andi groups: each call's y argument split into three statements (y = quad + (arg2 + 1) * 0x10; y = y + 0x86; yMasked = y & 0xFFFE;) with 'u32 yMasked' and a 'u16 xArg = (0xC8 - arg1 * 0x10) & 0xFFF8;' passed in place of the inline masks. Call 1 alone: 92.82. Call 2 needs its OWN locals (y2/y2Masked/xArg2), NOT a reuse of y/yMasked/xArg (that is 86.93 and re-rotates the whole saved set). Measured dead this round: hoisting the len mask as its own statement ('len = len & 0xFF;' before the primStart load) to move retail's early 'andi s1,s1,0xff' - 92.95 / 44 lines. Residual now, 20 lines, two classes: (1) 3 lines - the call-1 primStart load 'lw v1,0(s0)' is hoisted right after the lui/addiu here, retail defers it to just before its first use (after 'sw v0,16(sp)'), and retail masks len before 'lw t0,64(sp)'; (2) the digit store block is still the round-724 either/or - this struct body gets retail's STORE anchor (sp+24 + giv, disp 8/0xA/0xC/0xE) but forms the call arg as addiu a0,a0,8 + addu, where retail hoists addiu a0,sp,32 into the beq slot then addu a0,a0,v1. Separate locals (RECT header; RECT digits[4]) gets the call anchor and loses the store anchor at 780/195, one instruction short - cannot link.
/*
// PARK_LIVE: 93.84% 784 bytes / 196 insns, retail 784/196
s32 func_80086C88(u8 arg0, s32 arg1, s32 arg2, u8 arg3, u_long **arg4) {
    BattleValueDigitRects rects;
    s32 count;
    s32 q;
    s32 r;
    s32 quad;
    s32 ofs;
    s32 x;
    s32 len;
    s32 primStart;
    s32 y;
    u32 yMasked;
    u16 xArg;
    s32 y2;
    u32 y2Masked;
    u16 xArg2;
    u8 *pDigit;
    u8 *pDigitEnd;

    count = 0;
    q = arg1 / 2;
    r = arg1 % 2;
    quad = arg1 * 4;
    ofs = arg1 * 0x50;
    func_80076D58((u8 *)(s32)(ofs + (0x5550 + (s32)g_BattleSpriteColumnWork)), r, 3);
    len = SystemRenderStringEntry(
        (u8 *)GetStringEntryFromBank1C(g_BattleSlotTextIndex[(u8)arg0 * 0x170],
                                       g_BattleCommandStatusMasks[(u8)arg3]),
        *arg4, 0x1B, r);
    rects.header.x = q * 0x1E + 0x3C0;
    rects.header.y = 0x1A;
    rects.header.w = 0x1E;
    rects.header.h = 0xD;
    LoadImage(&rects.header, *arg4);
    primStart = ((s32 *)g_BattlePrimStartIndex)[0];
    y = quad + (arg2 + 1) * 0x10;
    y = y + 0x86;
    yMasked = y & 0xFFFE;
    xArg = (0xC8 - arg1 * 0x10) & 0xFFF8;
    BattleSetPolyFT4RectH13((POLY_FT4 *)(s32)((arg1 * 2 + primStart) * 0x28 +
                                              (0x5550 + (s32)g_BattleSpriteColumnWork)),
                            yMasked, xArg, (q * 0x78) & 0xF8, 0x1A, len & 0xFF);
    func_80076D58((u8 *)(s32)(ofs + (0x5C80 + (s32)g_BattleSpriteColumnWork)), 0, 3);
    BattleParseNumberToDigits(*(u16 *)((u8 *)g_BattlePrimStartIndex + (u8)arg3 * 2 + 0x60D8));
    x = arg1 * 8 + 0x3DE;
    pDigit = g_BattleValueDigitSpriteIds;
    pDigitEnd = g_BattleValueDigitSpriteIds + BATTLE_VALUE_DIGIT_COUNT;
digit:
    if (*pDigit != BATTLE_VALUE_DIGIT_NONE) {
        rects.digits[count].x = x;
        rects.digits[count].y = 0;
        rects.digits[count].w = 6;
        rects.digits[count].h = 0xD;
        x += 2;
        BattleLoadImageAndSync(&rects.digits[count], g_BattleDigitImageBuffers[*pDigit]);
        count++;
    }
    pDigit++;
    if ((s32)pDigit < (s32)pDigitEnd) goto digit;
    primStart = ((s32 *)g_BattlePrimStartIndex)[0];
    y2 = arg1 * 4 + (arg2 + 1) * 0x10;
    y2 = y2 + 0xEA;
    y2Masked = y2 & 0xFFFE;
    xArg2 = (0xC8 - arg1 * 0x10) & 0xFFF8;
    BattleSetPolyFT4RectH13((POLY_FT4 *)(s32)((arg1 * 2 + primStart) * 0x28 +
                                              (0x5C80 + (s32)g_BattleSpriteColumnWork)),
                            y2Masked, xArg2, (arg1 * 0x20 + 0x78) & 0xF8, 0, (count * 8) & 0xFF);
    g_BattleSpriteColumnWork[0x5D80]++;
    g_BattleSpriteColumnWork[0x5D82]++;
    return arg1 + 1;
}*/
INCLUDE_ASM("asm/battle/nonmatchings/main/misc13", func_80086C88);













// PARKED 96.29%, 2128 bytes / 532 insns (retail 2120 / 530). Round 471 redo.
//    THE TAIL PLACEMENT WAS A GUARD-SHAPE QUESTION, measured and closed: retail's
//    `{ queue[0x2DC] = arg0; return 1 }` sits at .L800877A0, falling into the
//    epilogue, because the work is the THEN arm of ONE if and those two statements
//    are the code after it. Writing the guard as
//    `if ((charIndex != 0 && charIndex - 1 >= arg0) || queue[0x2E7] != 0) { work;
//    return result; } queue[0x2DC] = arg0; return 1;` reproduces retail's compare
//    chain exactly (beqz charIndex, then addiu/andi/slt, then the 0x2E7 test
//    falling through) AND the far store: 93.71 -> 94.87 at 2132 bytes, 121 diff
//    lines. The old nested `if (A) { if (B) { store; return 1; } }` form emits the
//    store inline, which was the whole 2-instruction size gap of the old park.
//    Two more measured this round (both kept):
//    - `u8 idx`, not s32, and no `& 0xFF` at the g_BattleCommandStatusMasks use:
//      94.87 -> 95.08, and one of the three `andi (arg0 & 0xFF)` extensions goes
//      away. The C had been forcing arg0 wide before the sum where retail only
//      ever masks the SUM (`andi s2,s6,0xff`), which low-byte arithmetic allows.
//    - icon 2/3 mask index written `if (charIndex != 4) maskIdx = (arg0+1)*3+K;
//      else maskIdx = 0xD+K;` gives retail's `beq ... / andi v1,s4,0xff` with the
//      default chain inline: 95.08 -> 96.29 at the same 2128 bytes, 106 lines.
//      The mirrored `if (charIndex == 4) ... else ...` emits `bne` plus an
//      out-of-line `li v0,0xD` and `j`.
//    Residual (2128 = exactly 2 instructions over):
//    1. Both loop inits are placed one free slot later than retail. `i = 0` sits
//       in the `blez queue[0x2D6]` delay slot here, in the earlier `beqz
//       queue[0x2E4]` slot in retail; `o = 0` (move s0) is written before the
//       0x5D91 store in retail and after the BattleUpdateFrame call here (its
//       load-delay nop is retail's move). Retail's o=0 position would mean the
//       free loop's init was written before that store, which reads oddly; tried
//       only the i=0 half, as `i = 0;` above the 0x2E4 test: 94.52 and +24
//       differing lines, worse.
//    2. Scheduler, not source: the three `li s5,0x1` (result = 1) placements, the
//       `sll 0x10` / `sra 0x10` pair around the `lbu 0x5D81` reload, and
//       `sb v0,168(v1)` vs the BattleUpdateFrame delay slot.
//    3. One addu operand order in the command loop: retail `addu v0,a0,s1` (base
//       first), this body `addu v0,s1,a0`, for `g_BattleCommandQueue[0x2CC + i]`.
//       Levers a-addu-index-first-is-the-legitimiser and
//       c-the-negation-does-not-survive-a-loop-index say a pointer global whose
//       addu offset is the loop's own index stays index-first; the untried route
//       is the typed member subscript, which needs a BattleCommandQueue struct -
//       none exists under include/ (the global is `extern u8 *`).
//    Keep: the `(row + queue[0x2E4]) >> 1` else arm against the `row / 2` if arm
//    (both are retail's, the arms differ), the double-negated queue index at the
//    three 0x2CC/0x2CB sites, and the s32 byte-offset o for the two g_BattleSlotTextBuffers
//    loops.
//    Intended name: BattleDrawActorCommandColumn - allocates the three text
//    buffers at g_BattleSlotTextBuffers, appends the actor's slot to the command queue, draws
//    one sprite per queued command, then draws the three status icons its
//    condition words allow, frees the buffers, and returns 1 when nothing was
//    drawn.
// PARKED 98.10%, 2132 bytes / 532 insns (retail 2120 / 530; 3 instructions over). Round 484 redo.
//    Four measured steps from the 96.29 body that had been parked here, in order:
//    1. 96.29 -> 97.12: the icon-1 ELSE arm's buffer index is `row / 2`, not
//       `((row + queue[0x2E4]) >> 1)` as the old note said. Retail's only extra `srl` in the whole
//       body is `srl v0,s3,0x1f` in the delay slot of `bnez v0` (the queue[0x2E4] test) followed by
//       `addu v0,s3,v0; sra v0,v0,0x1` - a signed division of ROW ALONE. The arms differ in the
//       queue[0x1C] test and the sprite id, not in the index.
//    2. 97.12 -> 97.16: `(g_BattleCommandQueue + i)[0x2CC]` instead of
//       `g_BattleCommandQueue[0x2CC + i]`, at BOTH loop sites. Retail is `addu v0,a0,s1` with
//       `lbu v1,716(v0)` - base first, the displacement at 0x2CC - which is the
//       `(base + i)[K]` spelling of lever c-pointer-from-memory-paren-sum-is-base-first. Only +0.04,
//       but it removes 4 of the 106 differing lines.
//    3. 97.16 -> 97.50: `result = 1;` AFTER the `v = BattleDrawSpritePackage(9, ...)` statement in the
//       icon-2 block (permuter find, PERMUTER_BETTER base=1249 best=1069).
//    4. 97.50 -> 98.10: the same move in the icon-3 block (BattleDrawSpritePackage(7, ...)). Retail's
//       `ori s5,zero,1` for those two arms sits with the call's argument setup, not before it.
//    RESIDUAL - all four are reorg/delay-slot PLACEMENT, the instruction multiset differs only in
//    4 `nop` vs 2 `move v0,s5` + 1 `li s5,0x1` + 1 `li v0,0x1`, so nothing here is a missing statement:
//    1. `move s1,zero` (the command loop's i = 0) sits in retail's `beqz v0, .L8008715C` delay slot at
//       0x80087100 - the test of queue[0x2E4] - and here lands in the `blez` slot after the count
//       test, leaving `nop` in retail's slot and pushing `sll v1,s3,0x4` down by one.
//    2. `move s0,zero` (the HeapFree loop's o = 0) is emitted after `jal BattleUpdateFrame` here and
//       BEFORE the `sb v0,0x5D91` store in retail, at BOTH free-loop sites. Untried spelling: write
//       `o = 0;` as its own statement above that store and open the loop with `for (; o < 12; o += 4)`;
//       round 471 measured only the i = 0 half of this idea (worse).
//    3. The icon-1 else arm's `result = 1` is emitted before the `jal func_80086C88` here and after it
//       in retail. Hidden evidence that this position is NOT source-controlled: swapping the two
//       statements measures 96.88 / 2136 bytes, so `result = 1` must stay written first.
//    4. Tail: retail's last block is `sb arg0,0x2DC(v1)` then `ori s5,zero,1` + `addu v0,s5,zero` - the
//       constant goes through the RESULT pseudo (s5), not v0. `return 1;` here emits `li v0,1`, and
//       `result = 1; return result;` folds back to `return 1` because gcc knows the value, so the
//       s5 route is not reachable from the source (measured: byte-identical body).
//    Preset screened this round, no unit switch: gcc-2.7.2-cdk 88.29, gcc-2.6.0 98.26 against 98.10
//    under the unit's Default flags. Permuter run 3 (from this body) found nothing: base = best = 889.
//    Everything else is retail's and should not be re-derived: all six other arms, the queue-store
//    split (cases 1/9 and 3 do not store), both BattleReleaseCharSlot paths, the +0x2E4 if/else shape,
//    the three sprite ids and the two `(row / 2) * 4` buffer slots.
// PARKED 99.20%, 2124 bytes / 531 insns (retail 2120 / 530; ONE instruction over). Round 553 redo.
//    TWO SPURIOUS-SCALING BUGS found and fixed this round, worth 98.27 -> 99.20 and 99 -> 77 diff lines:
//    g_BattleSlotTextBuffers is declared 'u_long *[3]', so the old body's 'g_BattleSlotTextBuffers + o'
//    (alloc loop) and '(row / 2) * 4' (the three func_80086C88 buffer args) scaled BYTES by 4: the alloc
//    loop wrote base+0/+16/+32 instead of retail's +0/+4/+8 and the calls got a pointer 4x too far.
//    Retail's 'sll v0,v0,0x2' after the '/2' is the tell (this body had 'sll v0,v0,0x4'). The fixes are the
//    byte-offset form '*(u_long **)((u8 *)g_BattleSlotTextBuffers + o)' and '&g_BattleSlotTextBuffers[row / 2]',
//    which is the spelling the already-matched neighbours in this file use. Both are semantic bugs, not
//    cosmetic: the old body heap-freed and passed garbage.
//    MEASURED THIS ROUND (new):
//    - 'i = 0;' hoisted above the 'if (queue[0x2E4] != 0)' with the loop opened 'for (; i < ...; i++)'
//      (the note below's untried item; retail's move s1,zero DOES sit in that beqz delay slot): it fixes
//      the slot so the delay-slot residual disappears, but the FRAME drops 0x48 -> 0x40 (saves start at
//      0x18 not 0x20) and the body goes 99.16 / 119 lines. Worse; reverted.
//    - permuter 3 min -j 2 from this body: PERMUTER_BETTER base=449 best=374, and the only edit was
//      's32 result' -> 'short result'. Ported and measured: 99.08 / 79 lines (objdiff disagrees with the
//      permuter's own metric here), so reverted. The permuter's higher-scoring body is NOT the closer one.
//    ROUND 562 RE-MEASURE (un-parked and re-scored first: 99.20 / 2124 / 531, the note's number
//    is current), two new data points on residual 1, both on the loop-2 preheader:
//    - `i = 0;` as its own statement between the if (queue[0x2E4]) block and the three
//      g_BattleSpriteColumnWork zero stores, loop opened `for (; i < ...; i++)`: BYTE-IDENTICAL
//      (2124 / 531), cc1 sinks the init back under the blez. So statement POSITION is not this
//      function's lever either, which confirms the levers.md row from this unit's func_800861D0.
//    - `i = 0;` hoisted ABOVE the `if (queue[0x2E4] != 0)`: the move does take retail's
//      `beqz v0,.L8008715C` slot, but two regressions come with it - the loop's entry test
//      degrades from retail's `blez v0` to `slt v0,s1,v0` + `beqz`, and the frame falls
//      0x48 -> 0x40 (retail's two dead stack words behind the 0x20 save area disappear), 99.16.
//      So the cached body's extra 8 frame bytes are tied to the init sitting under the blez.
//    RESIDUAL, all three reorg placement, instruction multiset unchanged (mine +1 net):
//    1. the command loop's i = 0 ('move s1,zero') belongs in retail's 'beqz v0,.L8008715C' delay slot
//       (the queue[0x2E4] test); here it lands after 'blez'. Any placement of the statement that reaches
//       the slot also changes the frame - see the measurement above.
//    2. the icon-1 ELSE arm's 'result = 1;' is emitted before the arg setup here and in retail's
//       'jal func_80086C88' delay slot ('ori s5,zero,1'), costing the nop too. Writing it after the call
//       was measured at 96.88 / 2136 in round 484.
//    3. tail: retail is 'sb s4,0x2DC(v1); li s5,1; move v0,s5', this body 'li v0,1' - the s5 route needs
//       gcc to not fold 'result = 1; return result;', which it does (byte-identical, round 484).
//    Everything else in the body is retail's and should not be re-derived: the guard shape, all seven
//    arms, the queue-store split, both BattleReleaseCharSlot paths, the '+0x2E4' if/else, the three sprite
//    ids, the signed 'row / 2' at all three buffer sites, the s32 byte-offset o in the free loops.
//    Dead already: gcc-2.6.0 screen of the unit, gcc-2.7.2-cdk 88.29, typed 0x140 + [recA][8][8] slot
//    table 59.85, hoisted 'u8 *pParam' 43.58, non-volatile slot read 59.15, accumulator 'o += 6' 60.72.
// PARKED 99.20%, 2124 bytes / 531 insns (retail 2120 / 530; ONE instruction over). ROUND 602 redo.
//    The round-562 note above is current: re-measured at 99.20 / 2124 / 531 before any edit and the
//    three residuals are all reorg/delay-slot placement with an unchanged instruction multiset.
//    NEW MEASUREMENTS this round, all on this exact body:
//    - 'i = 0;' hoisted above the 'if (queue[0x2E4] != 0)' with the loop opened 'for (; i < ...; i++)':
//      it DOES put retail's 'move s1,zero' in the 'beqz queue[0x2E4]' delay slot at 0x80087100, but the
//      loop entry test degrades from retail's 'blez v0' to 'slt v0,s1,v0' + 'beqz v0' AND the frame
//      drops 0x48 -> 0x40 (saves from 0x18, args area 0x18): 99.16 / 2124 / 531. Worse; reverted.
//    - the same hoist while ALSO keeping the loop opened 'for (i = 0; ...)': cc1 deletes the redundant
//      preheader init and keeps the slt entry test, so it is byte-identical to the hoist-only body
//      (99.16 / 119 differing lines). The 'blez' and the beqz-slot placement cannot both be had.
//    - the tail written 'result = 1; return result;' (retail's 'ori s5,zero,1' + 'addu v0,s5,zero') is
//      BYTE-IDENTICAL to 'return 1;' (2124 / 531): gcc knows the value and folds, so residual 3 is not
//      reachable from this source either.
//    All three residuals stay open, each re-confirmed this round rather than inherited: 1) the loop
//    init's slot and the frame are ONE trade, 2) the icon-1 else arm's 'result = 1' position is not
//    source-controlled (96.88 when swapped), 3) the tail constant goes through v0 because its value is
//    known. Do not retry without a new mechanism for reorg's eager-fill choice at 0x80087100.
// ROUND 779 re-verify lane: un-parked and re-measured 99.20% / 2124 bytes / 531 insns against retail 2120 / 530 (unchanged, the
//    three residuals are exactly the round-602 set, no better and no worse). NEW MEASUREMENTS this round, all on this body:
//    - permute.sh 5 min -j 2: RESULT PERMUTER_BETTER base=449 best=439, the winning edit a new local 'argCopy = arg0;' right
//      after the 0x2D6 increment with every later arg0 use rewritten to it. Ported and re-measured: BYTE-IDENTICAL size
//      (531 insns), objdiff 99.21, but the instruction diff grew 77 -> 89 differing lines - the permuter's weighted score is
//      NOT monotone against the objdiff row count and the parameter copy buys nothing. Reverted; do not port it.
//    - the icon-1 arm's second 'result = 1' (retail's 'ori s5,zero,1' in the jal delay slot at 0x800873E4, this body emits
//      it at the top of the else block plus a nop in the jal slot: the +1). That store is the ELSE arm's own copy and sits
//      at the END of the else block in retail; here sched2 hoists it to the block head, so it is the scheduler-priority
//      family (lever: a-call-argument-constant-beats), not statement order - two stores per arm is correct and retail has
//      two as well (0x8008731C + 0x800873E4). No spelling tried this round; do not re-brief as a store-order fix.
//    Residuals stay: 1) loop init 'move s1,zero' loses its branch slot (lever round 473/562, closed: hoisting it costs the
//    blez entry test and 8 frame bytes), 2) this sched2 store hoist, 3) the tail 'li v0,1' vs 'li s5,1; move v0,s5'
//    (gcc knows the constant; closed in round 602).
/*
s32 func_80086F98(u8 arg0, u8 arg1) {
    s32 i;
    u8 maskIdx;
    u8 spriteId;
    s32 o;
    s32 row;
    s32 result;
    u8 idx;
    s32 off;
    s32 v;

    idx = (arg0 + 1) * 3;
    row = 0;
    result = 0;
    off = (g_BattleCommandQueue - -(arg1 * 0x40))[0x3C] * 0x170;
    if ((*(u8 *)(off + (u32)g_BattleSlotConditions) & 0x80) == 0 && g_BattleCommandCharIndex[0] != 4) {
        g_BattleCommandQueue[0x2DC] = g_BattleCommandStatusMasks[arg0];
        return 1;
    }
    if ((g_BattleCommandCharIndex[0] != 0 && g_BattleCommandCharIndex[0] - 1 >= arg0) ||
        g_BattleCommandQueue[0x2E7] != 0) {
        for (o = 0; o < 12; o += 4) {
            *(u_long **)((u8 *)g_BattleSlotTextBuffers + o) = BattleAllocTextBuffer(0x1E);
        }
        (g_BattleCommandQueue - -(g_BattleCommandQueue[0x2D6]))[0x2CC] = arg0;
        g_BattleCommandQueue[0x2D6] = g_BattleCommandQueue[0x2D6] + 1;
        if (g_BattleCommandQueue[0x2E4] != 0) {
            (g_BattleCommandQueue - -(g_BattleCommandQueue[0x2D6]))[0x2CB] = BATTLE_COMMAND_NONE;
            (g_BattleCommandQueue - -(g_BattleCommandQueue[0x2D6]))[0x2CB] = arg0;
            idx = arg0 + (g_BattleCommandQueue[0x2CC] + 1) * 3;
        }
        g_BattleSpriteColumnWork[0x5D81] = 0;
        g_BattleSpriteColumnWork[0x5D80] = 0;
        g_BattleSpriteColumnWork[0x5D82] = 0;
        for (i = 0; i < g_BattleCommandQueue[0x2D6]; i++) {
            if ((g_BattleCommandQueue + i)[0x2CC] == BATTLE_COMMAND_NONE) {
                continue;
            }
            switch ((g_BattleCommandQueue + i)[0x2CC]) {
            case 0:
                spriteId = 0x5E;
                break;
            case 1:
                spriteId = 0x5F;
                break;
            case 2:
                spriteId = 0x5D;
                break;
                break;
            }
            v = BattleDrawSpritePackage(spriteId,
                                        (s32)((g_BattleSpriteColumnWork[0x5D81] * 0x50) +
                                             (0x5640 + (s32)g_BattleSpriteColumnWork)),
                                        i * 0x10 + 0x80, 0xD0 - row * 0x10);
            g_BattleSpriteColumnWork[0x5D81] += v;
        }
        if (g_BattleCommandCharIndex[0] == 4) {
            idx = arg0 + 0xC;
            if ((arg0 & 0xFF) == BATTLE_COMMAND_NONE) {
                idx = 0xC;
            }
        }
        maskIdx = idx;
        if ((u16)BattleMaskHasStatusBit(g_GameState.conditionRows[g_BattleActorCharIds[arg1]].gearCommandMask,
                                        g_BattleCommandStatusMasks[maskIdx]) != 0) {
            if (g_BattleCommandQueue[0x2E4] == 0) {
                result = 1;
                if (*(u16 *)(g_BattleCommandQueue - -(arg1 * 0x40) + 0x1C) == 0) {
                    v = BattleDrawSpritePackage(8,
                                                (s32)((g_BattleSpriteColumnWork[0x5D81] * 0x50) +
                                                     (0x5640 + (s32)g_BattleSpriteColumnWork)),
                                                i * 0x10 + 0x80, 0xD0 - row * 0x10);
                    g_BattleSpriteColumnWork[0x5D81] += v;
                    row = func_80086C88(arg1, row, i - 1, maskIdx,
                                        &g_BattleSlotTextBuffers[row / 2]);
                }
            } else {
                result = 1;
                row = func_80086C88(arg1, row, i - 1, maskIdx,
                                    &g_BattleSlotTextBuffers[row / 2]);
            }
        }
        if (g_BattleCommandQueue[0x2E4] != 0 && result != 0) {
            result = 0;
            if (g_BattleCommandQueue[0x2CC] == BATTLE_COMMAND_NONE) {
                idx = arg0 + 0xC;
            }
            g_BattleSpriteColumnWork[0x5D90] = g_BattlePrimStartIndex[0];
            g_BattleCommandQueue[0x2DC] = g_BattleCommandStatusMasks[idx];
            g_BattleSpriteColumnWork[0x5D8F] = g_BattlePrimStartIndex[0];
            g_BattleSpriteColumnWork[0x5D91] = g_BattlePrimStartIndex[0];
            g_BattleDisplayState[0xA8] = 1;
            BattleUpdateFrame();
            for (o = 0; o < 12; o += 4) {
                HeapFree(*(u_long **)((u8 *)g_BattleSlotTextBuffers + o));
            }
            return result;
        }
        g_BattleCommandQueue[0x2DC] = arg0;
        if (g_BattleCommandCharIndex[0] != 4) {
            maskIdx = (arg0 + 1) * 3 + 1;
        } else {
            maskIdx = 0xD;
        }
        if ((u16)BattleMaskHasStatusBit(g_GameState.conditionRows[g_BattleActorCharIds[arg1]].gearCommandMask,
                                        g_BattleCommandStatusMasks[maskIdx]) != 0 &&
            *(u16 *)(g_BattleCommandQueue - -(arg1 * 0x40) + 0x1E) == 0) {
            v = BattleDrawSpritePackage(9,
                                        (s32)((g_BattleSpriteColumnWork[0x5D81] * 0x50) +
                                             (0x5640 + (s32)g_BattleSpriteColumnWork)),
                                        i * 0x10 + 0x84, 0xD0 - row * 0x10);
            result = 1;
            g_BattleSpriteColumnWork[0x5D81] += v;
            row = func_80086C88(arg1, row, i, maskIdx, &g_BattleSlotTextBuffers[row / 2]);
        }
        if (g_BattleCommandCharIndex[0] != 4) {
            maskIdx = (arg0 + 1) * 3 + 2;
        } else {
            maskIdx = 0xE;
        }
        if ((u16)BattleMaskHasStatusBit(g_GameState.conditionRows[g_BattleActorCharIds[arg1]].gearCommandMask,
                                        g_BattleCommandStatusMasks[maskIdx]) != 0 &&
            *(u16 *)(g_BattleCommandQueue - -(arg1 * 0x40) + 0x20) == 0) {
            v = BattleDrawSpritePackage(7,
                                        (s32)((g_BattleSpriteColumnWork[0x5D81] * 0x50) +
                                             (0x5640 + (s32)g_BattleSpriteColumnWork)),
                                        i * 0x10 + 0x88, 0xD0 - row * 0x10);
            result = 1;
            g_BattleSpriteColumnWork[0x5D81] += v;
            func_80086C88(arg1, row, i, maskIdx, &g_BattleSlotTextBuffers[row / 2]);
        }
        g_BattleSpriteColumnWork[0x5D90] = g_BattlePrimStartIndex[0];
        g_BattleSpriteColumnWork[0x5D8F] = g_BattlePrimStartIndex[0];
        g_BattleSpriteColumnWork[0x5D91] = g_BattlePrimStartIndex[0];
        g_BattleDisplayState[0xA8] = 1;
        BattleUpdateFrame();
        for (o = 0; o < 12; o += 4) {
            HeapFree(*(u_long **)((u8 *)g_BattleSlotTextBuffers + o));
        }
        return result;
    }
    g_BattleCommandQueue[0x2DC] = arg0;
    return 1;
}*/
INCLUDE_ASM("asm/battle/nonmatchings/main/misc13", func_80086F98);










/* PARKED 62.91%, 448 bytes / 112 insns (retail 456 = 114). Structure, both loops,
   their bounds, the store order, the addu operand orders and the $at-form stores
   are retail's. Round 452 find, kept: each loop body assigns `o = i * 6` instead
   of accumulating `o += 6`. With a NAMED s32 offset the store keeps retail's
   `lui at,%hi / addu at,at,o / sh %lo(at)` form AND the offset lands in a2 with
   the counter in a3, in BOTH loops; the accumulator form gives the reverse
   (i in a2) and 60.72. 448 bytes means the only missing pair is the loop-2 setup:
   this body loads g_BattleSlotParamTable into a2, so the offset o falls to t0 and
   ofsA/ofsB to t1/t2 and res to t5, where retail has pTable a1, o a2, ofsA t0,
   ofsB t1, res t3. Everything else in the diff is downstream of that one register,
   plus: retail keeps the masked arg0 in t2 across the loop (this body remasks it
   in the exit branch's delay slot, retail has nop there) and retail materialises
   the first element address whole (addiu 0x140 then addu i, then two lbu 0(a0))
   where this body folds 0x140 into the load displacement.
   ROUND 452 measurements, all new:
   - loop2 spelled `o = 6` before the loop plus `o += 6` in the body: 62.91, the
     SAME object as the `o = i * 6` form, so loop2's spelling is free.
   - the typed table: `BattleSlotParamEntry entries[10]` (0x20 each, so 0x140 is
     exactly the ten of them) followed by `u8 rows[16][8][8]`, read as
     rows[recA][recB][i] - 59.85% / 452 bytes / 113 insns. The typed chain changes
     the emission, so the raw offset arithmetic is kept. The 0x40/8/i strides do
     say the blob is a 0x140-byte header plus a [recA][8][8] byte cube.
   - gcc-2.6.0 screen of the whole unit: this function unchanged at 62.91 while
     BattleResetActorStatDisplay 99.19, BattleClearCommandSlots 99.33,
     BattleCheckCommandKeyStatusBit 99.78, BattleInitSlotRowsForActor 99.44,
     BattleAdvanceCommandStep 99.80 and BattleReleaseCharSlot 92.28 all drop, so
     the unit is not a 2.6.0 unit and no preset change is owed.
   - permute.sh 4 min -j 2 from this body: PERMUTER_NONE, best 3118 against a base
     near 5677, and the best candidate only aliased ofsA into a new local - no
     structural lead.
   Invariants already proved (do not re-derive): the four index chains must be
   written out in full at every site because the stores kill the loads (a hoisted
   `u8 *pParam` scores 43.58%), and the element byte must be a volatile load
   because retail reads the same byte twice at site 1 (59.15% without it).
   Lead for the next round: the residual is which pseudo wins a1/a2, i.e. where the
   loaded g_BattleSlotParamTable pointer is born. Untried: a per-site local
   `u8 *pTable = g_BattleSlotParamTable;` at each of the four sites (only the
   hoisted-out-of-loop form has been measured), and keeping `a` alive by one extra
   use after loop2 so gcc cannot remask arg0. */

// PARKED 64.98%, 448 bytes / 112 insns (retail 456 = 114). ROUND 560 redo; the round-551
// note this replaces measured the previous body at 63.01.
//    WHAT ROUND 560 ADDED (+1.97): the loop-2 entry address keeps retail's `addiu v0,v0,320`
//    + `addu a0,v0,a3` pair (instead of cc1 folding 0x140 into the index's `addiu v1,a3,320`)
//    only when the pointer local holds the BASE - `pEntry = table + recA*0x40 + recB*8 + 0x140`
//    - and the loop index is added at each load (`*(u8 *)(pEntry + i)`,
//    `*(volatile u8 *)(pEntry + i)`). With the index inside pEntry's initialiser cc1 groups
//    0x140 with i (63.01 / 448); with the index out here it groups 0x140 with the base and
//    emits retail's two instructions.
//    Also new: the FIRST of the two entry loads must be the non-volatile one and the second
//    volatile, in that order. Both volatile -> cc1 puts `andi v0,v0,0xff` in front of the
//    compare (63.93); both non-volatile -> cse merges the two loads into one, the compare
//    block loses a load and the body is 440 bytes (61.96). First non-volatile + second
//    volatile is retail's exact `lbu v1,0(a0); li v0,0xff; beq v1,v0` / `lbu v0,0(a0)` pair.
//    THE TWO MISSING INSTRUCTIONS ARE THE TWO COPIES retail has and this body does not:
//    `addu t2,v0,zero` (the masked arg0 gets a home) and `addu t0,v0,zero` (retail's ofsA
//    multiply chain ends `sll v0,v0,2` and is then copied, where this body ends
//    `sll t1,v0,2` into the variable's own register). Everything else is the hand-out shift
//    the round-551 note describes: the loop-2 g_BattleSlotParamTable pseudo takes $a2, so
//    `o` loses $a2 and moves to $t0, ofsA/ofsB to $t1/$t2, res to $t5 where retail has
//    o $a2, ofsA $t0, ofsB $t1, res $t3. Loop 1's `o` DOES keep $a2 in this body
//    (`move a2,zero`, `addiu a2,a2,6`), so the contest is only the table pointer against
//    `o` inside loop 2 - lead for the next round.
//    STILL UNTRIED: a per-site `u8 *pTable = g_BattleSlotParamTable;` local at each of the
//    four sites (only the hoisted-out-of-loop form has been measured, 43.58); a third use of
//    `a` between loop 2 and the test; and the unit's `-da`/`-dl`/`-dg` dumps (recipe under
//    levers.md `a-global-allocno-priority-is`) for the table-pointer/o pair before any
//    further spelling. u8 parameters re-measured on THIS body: byte-identical (64.98 / 448),
//    so the parameter types are not the axis either.
//    Do not redo (rounds 452/465/551): typed 0x140 + [recA][8][8] table 59.85, hoisted
//    'u8 *pParam' 43.58, all-non-volatile entry reads 59.15, accumulator 'o += 6' 60.72,
//    's32 a; a = arg0 & 0xFF' (masks in place, same cascade), 'o' dropped (strength-reduced
//    pointer), '(a = arg0) * 0x1C' embedded assignment (identical object), gcc-2.6.0 screen of
//    the unit, permuter 4 min (PERMUTER_NONE).
// PARKED 78.16%, 424 bytes / 106 insns (retail 456 = 114). ROUND 569 body: the mask
// local is GONE and the record index is written INLINE at every site
// (`g_BattleSlotRecords[(u8)arg0 * 0x1C]`, five sites) with the final test also reading
// `(u8)arg0`. That is what buys retail's missing pair at the top: the AND is now
// CSE-hoisted across the loop, so cc1 emits retail's exact
// `andi v0,a0,0xff / move t2,v0 / sll v0,t2,3 / subu v0,v0,t2` and $t2 is live to the
// end (`addu at,at,t2` at g_BattleActorCharIds) with no remask. 64.98 -> 78.16.
// THE WHOLE REMAINING RESIDUAL IS NOW ONE CONSTRUCT: the 8 instructions retail spends
// re-forming the record base per site. Retail reads the slot record with
// `lui at,%hi(g_BattleSlotRecords) / addu at,at,t0 / lbu %lo(at)` at each of the six
// sites, where cc1 here folds `sym + ofs` into ONE loop-invariant pointer
// (`lui a1,%hi / addiu a1,a1,0 / addu t1,v1,a1` in the preheader + `lbu 0(t1)` per
// site), which is exactly the 8-instruction -6 gap (106 vs 114) and the whole 126-line
// diff. So the next thing to break is that loop-invariant-address hoist: nothing in the
// source of this body controls it (the same expression at five sites is what invites
// it), and the named-offset spelling that DEFEATS it (`s32 ofsA = a * 0x1C;`, kept in
// $t0, `lui at/addu at,at,t0/lbu %lo(at)` per site) is the 448-byte body at 64.98,
// which in exchange loses the $t2 copy. Both halves belong to the same 0x1C stride.
// Measured this round, all at 448 bytes / 112 insns unless noted:
// - named `u8 a;` + `ofsA = a * 0x1C;` (the round-560 body) 64.98; the same body with
//   `ofsA = (u8)arg0 * 0x1C` and no `a` local: 64.28 (the AND is recomputed at the end,
//   nothing else moves).
// - named `u8 a, b;` and the loop sites spelled `[a * 0x1C]` / `[b * 0x1C]`: 70.53 --
//   the extra `b` local costs `move t0,a1` at the top and shifts the loop counter to
//   $a2/$a1, and the records base is still hoisted.
// - inline everywhere but with `o`/`i` only (this body): 78.16 / 424.
// Preset is right: `try_flags.sh --all --gcc gcc-2.7.2-cdk-psx` puts this body at 53.28
// and drops six already-matched functions of the unit (BattleBeginActorStatAnimation
// 92.25, BattleDrawCommandRowSprites 97.53, BattleInitSlotRowsForActor 68.53), so no
// unit switch is owed.
// Do not redo (rounds 452/465/551/560): typed 0x140 + [recA][8][8] param blob 59.85,
// hoisted u8 *pParam 43.58, all-non-volatile entry reads 59.15, accumulator o += 6
// 60.72, s32 a = arg0 & 0xFF (masks in place), u8 parameters (byte-identical), gcc 2.6.0
// unit screen, permuter 4 min (PERMUTER_NONE).
// ROUND 570 re-measured all four bodies and closed the seam between the two halves. The
// residual is a TRADE, not a missing lever: retail wants BOTH the per-site record-base
// re-forming (`lui at,%hi(g_BattleSlotRecords) / addu at,at,t0 / lbu %lo(at)`, six sites)
// AND the preheader `move t2,v0` that keeps the masked arg0 for the final test.
// - the round-471 `__asm__` alias split (gcc objects each with <=2 in-loop uses) does NOT
//   transfer here: 3 aliases (2 uses each) 72.68 / 452 bytes / 113 insns and 6 aliases
//   (1 use each, so `extern u8 g_BattleSlotRecordsB..F[] __asm__(...)`) 73.25 / 460 / 115,
//   both worse than this body. cc1 hoists `la` per alias plus the invariant sums
//   (`addu t4,t1,t3` in the preheader, three la's and three addu's), the six sites become
//   `lbu 0(tN)` off t2..t7, and the loop counter, o and res all move.
// - the round-560 named-offset body (u8 a; s32 ofsA = a * 0x1C; s32 ofsB = (u8)arg1 * 0x1C;)
//   re-measured at 64.98 / 448 / 112 and DOES give retail's six $at sites, because a named
//   offset keeps the sum inside the MEM operand. Its whole 2-instruction deficit is the two
//   variable-home copies retail keeps and cc1 coalesces: `move t2,v0` (masked arg0) and
//   `move t0,v0` (ofsA). So the inline index buys t2 and loses the base; the named offset
//   does the reverse. Next lane: something that gives the offset its own home AND keeps
//   `a`/ofsA off the coalescing path - not another alias count.
// - measured dead on the named-offset body: `volatile` on the two later record reads (to
//   stop cc1 sharing the loaded record across the three sites where retail re-loads at all
//   six) 56.75 / 452 / 113.
// ROUND 588: the goto-back-edge lever (levers.md a-goto-loop-has-no-loop-note-so-loop-c-never-runs)
// was tried on loop 2 and is FALSIFIED here: spelling it 'i = 1; if (i < 8) { row: ...; i++; if (i < 8)
// goto row; }' with a 'goto done' for the 0xFF break measures 64.68 / 448 bytes / 112 insns. It does drop loop.c's
// preheader hoist, but that is not what this function's 8 missing instructions are: with no
// NOTE_INSN_LOOP_BEG the i * 6 giv is recomputed per iteration (sll/addu/sll where retail has one
// 'addiu a2,a2,6' in the latch slot), and the SIX record-base re-forms do not come back either -
// cse/gcse still materialises la g_BattleSlotRecords ONCE per iteration in the same basic block
// (lui/addiu into a1 plus two addu) and the six legs stay 'lbu 0(tN)'. So the six $at sites are a
// cse address-splitting decision, not a loop.c hoist, and the goto trades 8 instructions for the giv.
// Also measured: routing the pEntry reads through the file's BattleSlotRecordByte helper is a REAL
// call here (jal BattleSlotRecordByte, 49.82 / 508 / 127) because its definition sits below this
// function, so it cannot be inlined - do not retry it from this position in the file.
// ROUND 609 re-measured every body of this park and kept this one.
//    THIS BODY IS THE CLOSEST OF THE THREE ON INSTRUCTION SHAPE, not on objdiff's fuzzy number:
//    it is the only one that reproduces retail's six `lui at,%hi(g_BattleSlotRecords)` /
//    `addu at,at,t0` / `lbu %lo(at)` record-byte address re-forms, and it is 2 insns short.
//    Also MEASURED this round: the old index-inline body (`g_BattleSlotRecords[(u8)arg0 * 0x1C]`,
//    no named offsets) reads 78.16% / 424 / 106 - 8 insns short, and it loses all six $at sites
//    because cc1 folds sym+ofs into one hoisted pointer, so its higher percentage is register
//    luck, not a closer body; `s32 a = arg0 & 0xFF` instead of `u8 a` is 67.71% / 444 / 111 (the
//    truncation then stays in $a0 across the loop, one insn where retail has andi plus a copy).
//    NAMED RESIDUAL: retail spends THREE registers on loop 2's invariants - t0 = ofsA, t1 = ofsB
//    (the named `* 0x1C` offsets, which is what keeps the sum inside the MEM operand and so
//    produces the $at sites) and t2 = the masked arg0 kept for the final g_BattleActorCharIds
//    test - where this body spends two (t1 = ofsA, t2 = ofsB) and re-derives (u8)arg0 after the
//    loop. The two missing instructions ARE the variable-home copies that go with that third live
//    value: `move t2,v0` (masked arg0) and `move t0,v0` (ofsA). With them retail's allocator hands
//    loop 2 a1 = g_BattleSlotParamTable, a2 = o, a3 = i, t3 = res; this body gets a2 = table,
//    t0 = o, t5 = res, and the addu operand order at the `+ i` term flips with it
//    (`addu v0,v0,a3` retail, `addu v0,a3,v0` here).
//    Tried this round, in order: old body re-measured 78.16 / 424 / 106; named ofsA/ofsB + `u8 a`
//    64.98 / 448 / 112 (this body); same with `s32 a = arg0 & 0xFF` 67.71 / 444 / 111. Earlier
//    rounds, do not redo: cdk preset 53.28 (and it drops six matched functions of the unit), gcc
//    2.6.0 unit screen, 4-minute permuter PERMUTER_NONE, __asm__ alias splits of
//    g_BattleSlotRecords at 3 and 6 aliases (72.68 / 73.25), goto-back-edge loop spelling 64.68,
//    volatile on the later record reads 56.75, BattleSlotRecordByte routed (a real jal from this
//    position in the file, 49.82).
//    NEXT HANDLE: a spelling that makes the truncated arg0 a loop-invariant local WITHOUT losing
//    the copy - a u8 or s32 local at both uses is copy-propagated back to arg0 (andi twice, one
//    insn short); the two static inline slot helpers of this file sit BELOW this function, so
//    neither inlines from here.
// ROUND 618: the `move t2,v0` copy and the six $at record re-forms are driven by the SAME thing -
// who owns $a0 inside loop 2. Spelling the record index INLINE (`g_BattleSlotRecords[a * 0x1C]`)
// keeps the masked arg0 live across the loop, so cc1 clobbers a0 with a hoisted
// `lui a0,%hi(g_BattleSlotRecords)/addiu a0,a0,0` base and DOES emit retail's `move t2,v0` - but
// every record read becomes `lbu 0(tN)` off that base and the body falls to 444 bytes / 111 insns /
// 78.54%. Every spelling that keeps the named `ofsA`/`ofsB` (and so the six $at sites) leaves a0
// free, so cc1 re-masks arg0 after the loop instead of keeping t2, and pEntry lands in v0/v1.
// Retail is the third case: a0 = pEntry (so t2 must survive) plus $at record forms.
// Also measured: three full pEntry constructions per iteration, no cached pEntry and no volatile,
// with and without a per-site `u8 *pTable = g_BattleSlotParamTable;` -> byte-identical 452 bytes /
// 113 insns / 67.93%, but the loop-2 compare gains an `andi v1,a1,0xff` and the nops move, so the
// two preheader copies are paid for elsewhere. `u8 a, b;` with named ofsA/ofsB: same 64.98 / 448 /
// 112 as the kept body.
// PARKED 69.50% / 448 bytes / 112 insns (retail 456 / 114). NAMED RESIDUAL: the two
// variable-home copies retail has and cc1 coalesces - `move t2,v0` (masked arg0 kept for
// the tail `g_BattleActorCharIds[a]`) and `move t0,v0` (ofsA). WHY retail keeps the mask:
// its loop 2 uses $a0 for `pEntry + i` (`addu a0,v0,a3`), so arg0's register is clobbered
// in the loop and cc1 cannot re-derive `(u8)arg0` after it. In this body $a0 is free
// precisely BECAUSE the masked value is not live (t2 falls to ofsB), so pEntry+i lands in
// $a1, arg0 is re-masked in the loop's exit-branch delay slot, and the body comes out 2
// insns short - a circle nothing in the source breaks: every spelling that keeps a named
// ofsA/ofsB gets retail's six `lui at,%hi(g_BattleSlotRecords)/addu at,at,t0/lbu %lo(at)`
// re-forms but loses the copies, and every index-inline spelling keeps `a` live but loses
// the $at re-forms.
// Measured this round (round 629, redo lane; all 448 / 112 unless noted):
// - stored body re-measured: 64.98 (round 609/618 notes hold).
// - `do { } while (0);` after `a = arg0;` and after `ofsA = ...`: 65.99 - the barriers are
//   the only thing that moved the number, and they moved it by pinning the preheader.
// - + a third barrier after `ofsB = ...`: 69.50 / 118 differing lines (THIS BODY).
// - + a barrier after `D_800C48F0[0] = 0;`: 66.65.
// - in-loop barriers (after the pEntry construction, after the `0xFF` test): neutral 69.50.
// - record reads spelled inline with no pEntry local and no volatile: 62.83 / 436 / 109 -
//   cc1 then CSEs the three constructions together and drops three loads.
// NEXT HANDLE: $a0 used inside loop 2 for `pEntry + i` while ofsA stays a named offset.
// Do not redo (rounds 452/465/551/560/570/588/609/618): cdk and 2.6.0 unit screens (cdk
// drops six already-matched functions of the unit), permuter 4 min PERMUTER_NONE, __asm__
// alias splits of g_BattleSlotRecords at 3 and 6 aliases, goto-back-edge loop spelling,
// volatile on the later record reads, BattleSlotRecordByte routed (a real jal from here).
// ROUND 648 (redo lane): NEW BEST 72.23% / 444 bytes / 111 insns (was 69.50 / 448 / 112).
// ONE change closed 69.50 -> 72.23: the masked-parameter local is s32, not u8.
// `s32 a = arg0 & 0xFF;` makes cc1 mask the PARAMETER's own register in place
// (`andi a0,a0,0xff`) and keep `a` there to the tail (`addu at,at,a0`) - the one spelling
// with no remask in the loop-exit delay slot (the 448-byte bodies spend `andi v0,a0,0xff`
// there). `u8 a` instead gives a QImode `move t5,a0` and masks at each use: 63.75 / 452 /
// 113. The six per-site `lui at,%hi(g_BattleSlotRecords)/addu at,at,ofs/lbu %lo(at)`
// re-forms survive in both spellings.
// MEASURED THIS ROUND (the three barriers kept in all but the last):
// - s32 a + 3 barriers: 72.23 / 444 / 111 (THIS BODY); `a = (u8)arg0` instead of
//   `arg0 & 0xFF`: same bytes.
// - s32 a + a second masked copy `u8 b = a;` read at the tail: 70.99 / 452 / 113. It DOES
//   emit retail's `andi v1,a0,0xff / move t5,v1` pair, but cc1 then computes ofsA from the
//   pre-copy temp (`sll v0,v1,0x3` where retail has `sll v0,t2,0x3`), so the pair buys one
//   instruction and loses retail's allocation.
// - ofsA from the copy (`ofsA = b * 0x1C;`, tail reads `a`): copy collapses, 69.50 / 448 / 112.
// - a fourth barrier after `D_800C48F0[0] = 0;`: 69.38 / 444 / 111.
// NAMED RESIDUAL (unchanged in kind, 2 instructions): retail's two variable-home copies
// `move t2,v0` (masked arg0) and `move t0,v0` (ofsA). Retail's %a0 is not free because its
// loop 2 keeps `pEntry + i` in it (`addu a0,v0,a3`); here the masked value owns %a0 itself,
// so ofsA is computed straight into its register (`sll t1,v0,0x2` where retail has
// `sll v0,v0,0x2 / move t0,v0`) and there is nothing to copy into.
// ROUND 655 (redo lane): NEW BEST 72.75% / 444 bytes / 111 insns (was 72.23 / 444 / 111).
// ONE change: the loop-2 counter initialiser moved out of the `for` header into a statement
// BEFORE the mask (`i = 1;` then `a = arg0 & 0xFF;`, loop spelled `for (; i < 8; i++)`). It is
// the only spelling that reproduces retail's `li a3,0x1` position: retail emits it directly
// after loop 1's exit delay slot and before `andi v0,a0,0xff`, where every in-header form
// defers the `li` past the two store groups. 117 -> 113 differing lines, same size.
// RE-MEASURED DEAD on this body (all 444 / 111 unless noted):
// - hoisted `u8 *pTable = g_BattleSlotParamTable;` read at the three loop-2 sites:
//   56.74 / 440 / 110 (cc1 drops one construction; round 618's byte-identical result was on
//   the three-construction body, not this one).
// - local declaration order reversed (res, pEntry, a, ofsB, ofsA, i, o): byte-identical.
// - `u32 ofsA`/`u32 ofsB`: byte-identical.
// - a fourth `do { } while (0);` after `D_800C48F0[0] = 0;`: 71.13 (round 648 measured this
//   on the pre-`i = 1` body as 69.38).
// - a barrier between `i = 1;` and the mask: byte-identical.
// - `cc1 -fno-schedule-insns -fno-schedule-insns2`, run in the container on this body's .i as
//   a DIAGNOSTIC, does not restore retail's two copies: the mask still lands in %a0 and ofsA
//   in its own register, and it HOISTS the record-byte products out of loop 2 (retail
//   re-reads them three times per iteration). So the copies are neither sched1 nor loop.c:
//   they are local_alloc combine refusals, and retail takes the combine at three sites this
//   body misses - `andi` into the masked value's home, the ofsA `sll` into ofsA's home, and
//   the in-place `sll v1,v1,0x6`/`sll v0,v0,0x3` on the record bytes.
// NAMED RESIDUAL: retail's `move t2,v0` and `move t0,v0` variable homes; every other line of
// the 113-line diff is downstream of them (res %t5 vs %t3, table %a2 vs %a1, o %t0 vs %a2).
// NEXT HANDLE: raise loop 2's register demand by one WITHOUT adding an instruction, so the
// masked arg0 cannot stay in %a0 (retail's %a0 is spent on `pEntry + i`).
// ROUND 671 (redo lane): re-measured 72.75% / 444 bytes / 111 insns (retail 456 / 114) and re-parked
// without a new body. The two untried spellings the round-655 note named are now MEASURED DEAD:
// - BOTH values routed through static inline helpers above the function (BattleSlotNumber =
//   'slot & 0xFF', BattleSlotByteOffset = 'slot * 0x1C'): BYTE-IDENTICAL 444 / 111. An inlined
//   helper's return pseudo coalesces with its destination exactly like a plain assignment, so it
//   cannot buy retail's two variable-home copies. This is the third inline-helper refutation in
//   this file (BattleSlotRecordByte, SlotRecordOffset, now these).
// - the copy in the FEEDING direction ('u8 b = arg0; s32 a = b;' with every later use on a):
//   BYTE-IDENTICAL 444 / 111, because b's only use is the copy and copy-propagation deletes it.
//   Round 648's 'u8 b = a' got the pair only because b had a real second use at the tail; retail's
//   masked value is used ONCE (the copy), so no two-variable spelling of a/b reproduces 'andi
//   v0,a0,0xff / move t2,v0' with t2 then feeding both ofsA and the tail.
// The residual is unchanged and is NOT the copies alone: retail also leaves TWO load-delay nops
// unfilled that this body fills (after 'lbu v0,0(a0)' at the 0xFF test, and after 'lbu v0,320(v0)'
// at the second site), and its three record-byte reads evaluate as recA / table / recB where this
// body's sched2 hoists both lbu's together and then loads the table into a2 (hence its extra
// t7-style temps and 'addu v0,a3,v0' at the +i term). So the size gap and the ordering are the
// same sched2 fact, and a body that fills those slots is by construction 2-3 insns shorter than
// retail - which is why every spelling lands at 444/111 or below. Nothing left to try in source.
// PARKED 82.46%, 456 bytes / 114 insns = retail's EXACT size and count (retail 456 / 114). Round 695
//    redo lane, from the round-671 72.75 / 444 / 111 body. The structure is now retail's; the whole
//    10-point gain is four measured spellings, each of them an alias/CSE fact, not an allocator one:
//    1. THE RECORD BYTES ARE VOLATILE. Read as `((volatile u8 *)g_BattleSlotRecords)[ofsA]`, loop 2
//       gets retail's SIX in-loop `lui at,%hi(g_BattleSlotRecords)` / `addu at,at,ofs` / `lbu %lo(at)`
//       sites and its three full param-address rebuilds. Without the volatile gcc hoists both lbu out
//       of the loop (they are invariant) and CSEs every shift with them: 109 insns, 436 bytes at best.
//       Retail's reassembled object relocs g_BattleSlotRecords six times, which is what a volatile (or
//       otherwise opaque) read of an invariant byte looks like - the same finding round 665 made for
//       the row pointer in func_80085618.
//    2. THE ENTRY BYTE IS ALSO READ TWICE THROUGH `*(volatile u8 *)pEntry` (test, then the 7 mask).
//       Retail has `lbu v1,0(a0)` / `li v0,0xff` / `beq` / `nop` / `lbu v0,0(a0)` / `nop`; without
//       the volatile gcc CSEs the two loads and fills the branch slot with the mask's `andi`.
//    3. THE PARAM ADDRESS USES m2c's TREE - `recB*8 + (s32)(table + recA*0x40)`, recB read FIRST.
//       The natural left-assoc spelling `table + recA*0x40 + recB*8` measures 444 / 111 / 72.32.
//    4. `u8 a` for the masked arg0, not `s32 a`: 452 / 113 becomes 456 / 114 (retail's own size). With
//       s32 the mask stays in %a0 in place and no tail instruction is emitted (444/111, 83.86 percent
//       fuzzy but one instruction short, which can never link).
//    RESIDUAL, named, one instruction, zero bytes: retail's masked arg0 lives in $t2 across loop 2
//    (`andi v0,a0,0xff` / `move t2,v0`) because retail's %a0 is spent on `pEntry + i`
//    (`addu a0,v0,a3`, `lbu 0(a0)`). This body puts pEntry in a temp, keeps arg0 live in %a0 and
//    spends its instruction on a tail `andi v0,a0,0xff` instead, so the masked value's home and the
//    pEntry home are SWAPPED (also res t2 vs t3, and ofsA/ofsB swapped in two of the la sites). Same
//    size, same instruction count, same branch targets. THE ONE UNTRIED HANDLE: a spelling that gets
//    the param-entry pointer into %a0 inside loop 2 - that clobbers a0, which is the only thing that
//    forces retail's copy and its preheader mask home.
//    Measured dead this round: naming the param base (`u8 *pBase = recB*8 + table + recA*0x40;
//    pEntry = pBase + 0x140 + i;`) is BYTE-IDENTICAL 456 / 114. All earlier dead ends stand
//    (permuter, cdk 58.11 and 2.6.0 89.34 with six matched functions of the unit dropping, the
//    do-while-for-loop-1 spelling 436/109, inline helpers, __asm__ alias splits, goto back edge,
//    barriers, s32 a).
// RE-MEASURED (round 704 lane): 82.46% / 456 bytes / 114 insns, unchanged. Nothing new tried: the two
//    copies need loop-2 register pressure retail has and this body does not (retail materialises its own
//    li v0,0xff INSIDE the loop and keeps masked arg0 in t2; here the 0xff is hoisted into t3 and the
//    masked value is re-masked at the tail, so the loop holds 7 live values against retail's 8).

// PARKED 82.46%, 456 bytes / 114 insns = retail's exact size and count (round 705 redo lane: un-parked, re-measured
//   the round-695 body at 82.46 / 456 / 114, unchanged - the note's number is live, not stale).
//   RESIDUAL, one unnamed class of difference: the loop-body ALLOCATION. Retail masks arg0 into $t2 in the
//   preheader (`andi v0,a0,0xff' / `move t2,v0') and spends %a0 on `pEntry + i' inside loop 2; this body keeps
//   masked arg0 rematerialisable (its source %a0 stays live across the loop) and spends its instruction on a
//   tail `andi v0,a0,0xff' that lands in the loop-exit branch slot, so pEntry lives in a temp and 0xFF is
//   hoisted into $t3 instead of being re-materialised per iteration as retail's in-loop `li v0,0xff'. 84 of
//   114 instructions differ, all of them order/register, same size, same branch targets.
//   lever.py [register choice / allocator tie] read this round: its `floor_log2(refs)*refs/live_length' key governs
//   CALLEE-SAVED hand-out, and this function saves nothing (frame 0, no $sN) - the contest here is between two
//   temp pseudos whose live ranges are pinned by retail's own stream, so the quotient arithmetic does not apply.
//   Every hand spelling, permuter run and alternate preset in the round-695/704 notes below stands; not retried.
// RE-MEASURED (round 722 redo lane): 82.46% / 456 bytes / 114 insns, unchanged - the round-695/704/705 body
//   and its number are live. Two more spellings measured dead this round (both aimed at the named handle, the
//   param-entry pointer in %a0):
//   - a TYPED volatile pointer ('volatile u8 *pEntry;' with '*pEntry' at both sites) instead of the per-use casts:
//     BYTE-IDENTICAL 456 / 114 / 82.46 / 84 lines.
//   - the tail read spelled on the PARAMETER ('g_BattleActorCharIds[arg0 & 0xFF] == 4' instead of '[a]'), which is
//     meant to kill 'a's cross-loop live range and free %a0 for pEntry: 81.40% / 456 / 114 / 122 lines, WORSE -
//     the allocator re-rotates and nothing moves into a0. So the masked value stays live in a0 either way.
// ROUND 742 redo lane: best is STILL the round-695 body at 82.46% / 456 / 114 (retail 456 / 114).
// Two more spellings measured this round (both aimed at retail's 'addiu v0,v0,320 / addu a0,v0,a3'
// entry-address pair, i.e. index AT THE LOAD instead of inside pEntry):
// - round-560's index-at-load handle combined with the round-695 VOLATILE record reads (that
//   combination had never been measured): pEntry = m2c base + 0x140, both reads
//   '*(volatile u8 *)(pEntry + i)', third site left non-volatile - 82.37% / 456 / 114 / 74 differing
//   lines (FEWER lines than this body, lower fuzzy). It DOES emit the pair, lands pEntry in v1
//   (retail a0) and keeps the tail 'andi v0,a0,0xff' in the loop-exit slot, so the residual is
//   unchanged in kind. Also flips the addu order at the two later sites ('addu v1,v1,a1' vs
//   retail 'addu v1,a1,v1') because the two later trees differ from site 1's.
// - all THREE loop-2 sites on one pEntry base ('*(volatile u8 *)(pEntry + i)' x3): 67.26% / 368 /
//   92 - cc1 CSEs the three to one load and drops two address builds, do not retry.
// Residual stands as the round-705 note names it: retail's preheader 'move t2,v0' (masked arg0 home)
// plus the two variable-home copies, everything else downstream. Not retried: permuter (round 695
// PERMUTER_NONE), cdk/2.6.0 screens (drop six matched functions of the unit), inline helpers,
// __asm__ alias splits, goto back edge, barriers, s32 a, typed volatile pointer, tail on arg0.
// ROUND 757 redo lane: un-parked, re-measured 82.46 percent / 456 bytes / 114 insns = retail's EXACT .size and count, so the round-695/705/742 notes are live, not stale. TWO NEW spellings measured this round, both aimed at the one thing the notes never fixed - retail's loop-2 LOAD ORDER is recA, then the param table, then recB, where the m2c tree this body uses reads recB first:
// 1. the cast sum with the PARAM term FIRST, at all THREE loop-2 sites, '(s32)(table + recA*0x40) + recB*8 + 0x140 + i' (and the matching '[0x140]' forms): it DOES emit retail's load order and retail's per-site addiu/addu chain, but measures 69.90 percent / 452 / 113 - ONE INSTRUCTION SHORT, because the preheader loses retail's ofsA copy and 'a' takes an unmasked home ('move t2,a0' then 'andi v1,t2,0xff' where retail has 'andi v0,a0,0xff' then 'move t2,v0'), so 84 differing lines become 87. Not the win it looks like.
// 2. the same tree with the +i outside the cast at site 1, '(u8 *)(... + 0x140) + i', targeting retail's 'addiu v0,v0,320 / addu a0,v0,a3' order: BYTE-IDENTICAL to (1), 69.90 / 452 / 113. So the site-1 chain order is not a lever; the TERM ORDER is, and it buys the load order at the price of the preheader copy.
// CONFIRMED ANEW (this is the real residual, unchanged): retail shares ONE masked pseudo between the ofsA chain and the tail index (one 'andi v0,a0,0xff', a home in t2 that stays live across loop 2) while every spelling here gets two separate RTL trees, so gcc re-emits 'andi v0,a0,0xff' in the loop-exit branch slot and takes its instruction back there. Size and count are already retail's; only the home differs. Do not redo the dead lists in the round-655/671/695/704/722/742 notes.
// PARKED 82.46%, 456 bytes / 114 insns = retail's EXACT size and count (round 769 lane: un-parked, re-measured 82.46 / 456 / 114, unchanged - the round-695/705/757 body and number are live). Residual unchanged, one class: retail shares ONE masked-arg0 pseudo (preheader 'andi v0,a0,0xff' + 'move t2,v0', home t2 live across loop 2, spent on the tail 'g_BattleActorCharIds[t2]') and spends %a0 on 'addu a0,v0,a3' for pEntry+i; this body keeps arg0 itself live in %a0 and pays a loop-exit-slot 'andi v0,a0,0xff' instead, so pEntry takes a temp and 0xFF is hoisted where retail re-materialises it in-loop. Size and count are already retail's; only the homes differ (84/114 lines).
/*
// PARK_LIVE: 82.46% 456 bytes / 114 insns, retail 456/114
s32 func_800877E0(s32 arg0, s32 arg1) {
    s32 o;
    s32 i;
    s32 ofsA;
    s32 ofsB;
    u8 a;
    u8 *pEntry;
    s32 res;

    res = 0;
    for (i = 0; i < 9; i++) {
        o = i * 6;
        *(u16 *)(D_800C48EC + o) = 0xFFFF;
        *(u16 *)(D_800C48EE + o) = 0xFFFF;
    }
    i = 1;
    a = arg0;
    do { } while (0);
    ofsA = a * 0x1C;
    do { } while (0);
    ofsB = (arg1 & 0xFF) * 0x1C;
    do { } while (0);
    *(u16 *)(D_800C48EC + 0) = *(u16 *)(g_BattleSlotPositions + ofsA);
    *(u16 *)(D_800C48EE + 0) = *(u16 *)(D_800C3EC0 + ofsA);
    D_800C48F0[0] = 0;
    for (; i < 8; i++) {
        o = i * 6;
        pEntry = (u8 *)(((volatile u8 *)g_BattleSlotRecords)[ofsB] * 8 + (s32)(g_BattleSlotParamTable + ((volatile u8 *)g_BattleSlotRecords)[ofsA] * 0x40) + 0x140 + i);
        if (*(volatile u8 *)pEntry == 0xFF) {
            break;
        }
        *(u16 *)(D_800C48EC + o) = *(u16 *)(g_BattleSlotParamTable + ((*(volatile u8 *)pEntry & 7) << 5));
        *(u16 *)(D_800C48EE + o) = *(u16 *)(g_BattleSlotParamTable +
            ((((u8 *)(((volatile u8 *)g_BattleSlotRecords)[ofsB] * 8 + (s32)(g_BattleSlotParamTable + ((volatile u8 *)g_BattleSlotRecords)[ofsA] * 0x40) + i))[0x140] & 7) << 5) + 2);
        D_800C48F0[o] = ((u8 *)(((volatile u8 *)g_BattleSlotRecords)[ofsB] * 8 + (s32)(g_BattleSlotParamTable + ((volatile u8 *)g_BattleSlotRecords)[ofsA] * 0x40) + i))[0x140] & 0x80;
    }
    if (g_BattleActorCharIds[a] == 4) {
        res = 1;
    }
    return res;
}*/
INCLUDE_ASM("asm/battle/nonmatchings/main/misc13", func_800877E0);
















void BattleInitSlotRowsForActor(s32 arg0, s32 arg1) {
    s32 i;

    for (i = 0; i < BATTLE_COMMAND_RECORD_COUNT; i++) {
        g_BattleCommandRecords[i].command = BATTLE_COMMAND_NONE;
        g_BattleCommandRecords[i].actorSlot = arg0;
        g_BattleCommandRecords[i].slotMask = BattleSlotBitMask(arg1);
    }
}

void BattleSetupActorSlotDisplay(u8 arg0) {
    s32 idx;
    s32 r;

    BattleDrawCommandRowSprites();
    idx = arg0 * 0x40;
    BattleInitSlotRowsForActor(arg0, (g_BattleCommandQueue + idx)[0x3C]);
    g_BattleSoundEnabled = 0;
    r = func_800877E0(arg0, (g_BattleCommandQueue + idx)[0x3C]);
    BattleInitActorSlotAnimation(r, arg0, (g_BattleCommandQueue + idx)[0x3C], BattleFindMinValueOtherSlot(arg0));
    g_BattleSoundEnabled = 1;
    g_BattleSlotDisplayInitialized = 0;
}
/* 99.96%, 1004 bytes / 251 insns (= retail); `check_bin.sh battle` prints OK, so the
   linked bytes are identical. The only objdiff row left is the spelling of the
   g_BattleCommandRecords store: the typed `[idx].param` folds the +0x24 addend into the
   instruction (`sh $v0,36($at)` off %hi(g_BattleCommandRecords)) where retail relocs
   g_BattleCommandSlotMasks with displacement 0; both link to the same word, and the
   `extern u8 g_BattleCommandSlotMasks[]` spelling costs a queue-pointer reload
   (1016 bytes, 96.89), so the typed one stays.
   Round 427 closed the three register mirrors with two levers:
   - the negated offset (`g_BattleCommandQueue - -(slot * 0x40))[0x3C]`) at the two
     first-block sites and at D_800CCD1C; it is what makes cc1 put the loaded queue in
     $v0 and the scaled slot in $v1, base first (99.60 -> 99.68 -> 99.76 -> 99.80).
   - `u16 step;` (not s32) for the `>= 8` arm's step byte; its own variable, so the arm
     no longer shares a pseudo with the BattleScriptScanForOpcode62 result, and u16 is
     what makes gcc keep it in $a1 and mask in place (99.80 -> 99.96). Found by the
     permuter (base=130 best=10).
   Load-bearing (each measured at 1004 bytes): the u8 parameters; `s32 commandNo;`
   holding `arg1 & 0xFF`; the five later queue reads as an EMBEDDED ASSIGNMENT
   `(pQueueRow = g_BattleCommandQueue + slot * 0x40)[0x3C]`; `(u16)BattleMaskHasStatusBit`;
   `*(u8 *)&g_BattleActionParam`; `BattleSlotBitMask` returning s32;
   `count = *(volatile u8 *)&g_BattleCommandQueue[0x2DA]`; the two record stores as
   plain u8 arrays `g_BattleCommandSlotIds[... * 0x48]`.
   Dead spellings: `*(g_BattleCommandQueue + i + K)`, `(s32)g_BattleCommandQueue[0x2DC] < 8`,
   the non-volatile step read (1000 bytes), `*arg0`-style base locals, the embedded
   assignment at D_800CCD1C (97.37), `charId`/`commandNo` locals at the arm (identical),
   gcc-2.6.0 (99.96 identical) and gcc-2.7.2-cdk (compile-failed). */
s32 BattleAdvanceCommandStep(u8 arg0, u8 arg1) {
    u8 *pQueueRow;
    u8 slot;
    u8 count;
    s32 commandNo;
    s32 stepNo;
    u16 step; // u16, not s32: keeps the step byte in $a1 and masks it in place
    u8 rawStep;
    s32 done;

    done = 0;
    if (g_BattleSlotDisplayInitialized == 0) {
        if (g_BattleSlotFlags[(u8)arg0 * BATTLE_SLOT_FLAGS_STRIDE] == 0) {
            if (g_BattleActorCharIds[(u8)arg0] != 4) {
                // The negated offset is what makes retail's addu put the queue base first.
                func_80087EDC((u8)arg0, (g_BattleCommandQueue - -((u8)arg0 * 0x40))[0x3C]);
            }
        } else {
            func_800881B8((u8)arg0, (g_BattleCommandQueue - -((u8)arg0 * 0x40))[0x3C]);
        }
        g_BattleSlotDisplayInitialized = 1;
    }
    BattleClearSlotCurveEntry();
    if (g_BattleSlotFlags[(u8)arg0 * BATTLE_SLOT_FLAGS_STRIDE] == 0) {
        if (g_BattleCommandQueue[0x2DC] < BATTLE_COMMAND_STEP_MAX) {
            commandNo = arg1 & 0xFF;
            g_BattleCommandQueue[0x2DC] = g_BattleCommandStepTable[g_BattleCommandQueue[0x2DC]][commandNo];
        } else {
            rawStep = *(volatile u8 *)&g_BattleCommandQueue[0x2DC];
            step = rawStep - BATTLE_COMMAND_STEP_MAX;
            if ((u16)BattleMaskHasStatusBit(
                           *(u16 *)((u8 *)&g_GameState + 0x16C0 + g_BattleActorCharIds[(u8)arg0] * 0x20),
                           step) != 0) {
                done = 1;
            } else {
                g_BattleCommandQueue[0x2DC] = BATTLE_COMMAND_STEP_MAX - 1;
            }
        }
    } else {
        g_BattleCommandQueue[0x2DC] = g_BattleCommandQueue[0x2DC] + 1;
    }
    slot = (u8)arg0;
    // Same negated offset: retail's addu is base-first at this site too.
    if (D_800CCD1C[(g_BattleCommandQueue - -(slot * 0x40))[0x3C]].flags & BATTLE_COMMAND_ROW_FLAG_QUEUED) {
        g_BattleCommandCodes[g_BattleCommandQueue[0x2DA] * sizeof(BattleCommandRecord)] = arg0;
        g_BattleCommandSlotIds[g_BattleCommandQueue[0x2DA] * sizeof(BattleCommandRecord)] = BATTLE_COMMAND_ID_SLOT;
        g_BattleCommandRecords[g_BattleCommandQueue[0x2DA]].param =
            BattleSlotBitMask((pQueueRow = g_BattleCommandQueue + slot * 0x40)[0x3C]);
        g_BattleCommandQueue[0x2DA] = g_BattleCommandQueue[0x2DA] + 1;
    }
    BattleBeginActorAction(slot, (u16)BattleSlotBitMask((pQueueRow = g_BattleCommandQueue + slot * 0x40)[0x3C]),
                           g_BattleCommandQueue[0x2DC] - 1);
    count = *(volatile u8 *)&g_BattleCommandQueue[0x2DA];
    g_BattleCommandCodes[g_BattleCommandQueue[0x2DA] * sizeof(BattleCommandRecord)] = arg0;
    g_BattleCommandRecords[g_BattleCommandQueue[0x2DA]].slotMask = g_BattleActionSlotMask;
    g_BattleCommandSlotIds[g_BattleCommandQueue[0x2DA] * sizeof(BattleCommandRecord)] = *(u8 *)&g_BattleActionParam;
    g_BattleCommandQueue[0x2DA] = g_BattleCommandQueue[0x2DA] + 1;
    BattleSetSlotRegistersFromActor(slot, (pQueueRow = g_BattleCommandQueue + slot * 0x40)[0x3C]);
    if ((pQueueRow = g_BattleCommandQueue + slot * 0x40)[0x3C] >= BATTLE_CHAR_SLOT_COUNT) {
        stepNo = (u8)BattleScriptScanForOpcode62((pQueueRow = g_BattleCommandQueue + slot * 0x40)[0x3C]);
        if (stepNo != 0) {
            done = 1;
        }
    }
    BattleApplySlotCurveAndStep(count);
    return done;
}
// The record byte at the head of one character-slot record. The inlined copy is what
// keeps each of the two compare loads a single use of the table address.
static inline u8 BattleSlotRecordByte(u8 slot) {
    return g_BattleSlotRecords[slot * BATTLE_ACTOR_SLOT_STRIDE];
}
// Byte offset of one character-slot record. The inlined copy keeps each site's
// offset in its own RTL tree so the two never share a callee-saved register.
static inline s32 SlotRecordOffset(s32 slot) {
    return (u8)slot * BATTLE_ACTOR_SLOT_STRIDE;
}

/* PARKED 95.66%, 716 bytes / 179 insns. Retail is 732 / 183 (.size 0x2DC), so this
   body is FOUR instructions short, and its frame is 0x30 where retail's is 0x28 (the
   same six saved words shifted by 8: gcc reserved two dead stack words).
   WHAT GOT IT FROM 87.28 TO HERE (measured, in order):
   1. 'u8 sel', not s32. Retail's 'andi s0,a0,0xFF' after the ladder is a u8 truncation;
      with a u8 sel gcc keeps arg0 in $s4 and saves six registers like retail.
   2. Each of the compare's two loads must be a SINGLE use of the table address, or gcc
      hoists the symbol into a register ('la a0,g_BattleSlotRecords' then 'addu
      idx,idx,a0', 'lbu 0(idx)': 2 insns per access instead of retail's 3, and the
      whole 'lui at,%hi / addu at,at,idx / lbu %lo(at)' shape is gone). Reached by
      spelling each side through the inline BattleSlotRecordByte helper above (95.01).
      Offsets in two locals at the top: 92.04. One inline expression per side: the
      hoist, 91.04.
   3. THE TAIL'S PARAM-TABLE SUM LISTS THE RECORD TERM FIRST:
      '(g_BattleSlotRecords[ofs] * 0x20 + D_800C3EB5[ofs] * 4)'. cc1 expands a PLUS of
      two multiplies right-to-left, so the record term first is what emits retail's
      'lbu records / lbu eb5' pair, its sll 5 / sll 2 order and its 'addu v0,v0,v1'.
      The old '(eb5 * 4 + records * 0x20)' order (semantically the same, and the best
      of the four spellings tried in an earlier round) had every tail load and both
      shifts swapped: 95.01 -> 95.66, differing lines 172 -> 124. Everything from the
      'jal BattleSlotBitMask' down is now instruction-identical apart from the $s1/$s2
      swap that residual (a) causes.
   RESIDUAL, named:
   (a) ofsB, the four missing instructions. Retail computes 'andi v1,a1,0xFF / sll /
       subu / sll $s1' a SECOND time after the ladder: its compare-time offset is dead,
       its register having been clobbered by the 'lbu' of the record. This body's ofsB
       survives the compare in $a2 and is copied into $s2, so it pays 0. Tried against
       the cse merge: two u8 locals for the compare's loads (same 95.01), swapping the
       compare's operand order (94.92), one inline offset expression for the compare
       (base hoist, 91.04), a SECOND inline helper returning only the offset
       'slot * 0x1C' used at the compare's second index and at ofsB (179, no change:
       the two inlined copies coalesce), that offset helper at the second index with
       BattleSlotRecordByte at the first (176, and a junk ladder - a duplicated
       'andi s0,a2,0xFF' plus a dead 'move'), s32 params with (u8) casts through the
       byte helper (identical 179, frame still 0x30), and s32 params with the casts
       inline (both compare loads lose the folded address: 'lui a0,%hi' + 'addiu
       a0,%lo' then 'addu', the 91.04 hoist). The merge is a register-choice coin flip
       - retail's offset dies under its own record load - and every spelling that
       reaches 179 gets the same allocation.
   (b) the two dead stack words behind the 0x30 frame. Independent of (a): the
       two-offset variants (92.04 / 92.68) have retail's 0x28.
   Measured dead, do not redo: u8 vs s32 params with casts; g_BattleSlotParamTable
   first in the sum; 'sel = 0; if (arg1 < 3) sel = ...'; a typed 0x1C-byte record
   struct view (564 bytes); separate ofsA and ofsB locals (720 bytes, 87.21).
   lint_sources.py is clean on this block and the body below compiles. */
// PARKED 95.99%, 716 bytes / 179 insns (retail 732 / 183, .size 0x2DC), so this body is
// FOUR instructions short and cannot link: the gap and the percentage are the same fact.
// THE PREVIOUS PARK HERE WAS WRONG CODE, which is what this round fixed: it read
// 'if (arg1 >= 3) sel = 0;' where retail's ladder is 'sltiu v0,a2,3 / xori v0,v0,1 /
// sll v1,v0,3 / sltiu v0,a0,3 / beqz v0,L / move a0,zero / move a0,v1', i.e.
// sel = (arg1 >= 3) ? (arg0 >= 3) * 8 : 0 - the "both slots on the same side" rule that
// BattleReleaseCharSlot spells '(arg0 >= 3) * 8'. Fixing the arm and keeping ONE 'ofs'
// local for both slots (retail's ofsB and ofsA share one register, $s1) took
// 95.66 -> 95.99 at the same 716 bytes.
// THE FOUR MISSING INSTRUCTIONS are retail's second 'andi v1,a1,0xFF / sll / subu / sll
// $s1', the re-form of the arg1 offset after the ladder's join. Retail's ladder overwrote
// $v0, which held the compare-time copy, while this body's merged copy lands in $a2, which
// nothing touches, so cse keeps it and emits the 'move s2,a2' at the join instead. Same
// register coin flip as the sibling func_800881B8; everything else in the diff ($s1/$s2/$s0
// naming, the 0x30 frame against retail's 0x28) follows from it.
// Measured dead this round, all 716 bytes / 179 insns unless noted: the compare written
// with the raw arrays instead of the BattleSlotRecordByte helper (gcc hoists the symbol
// into $a0, 'addu v1,v1,a0', 92.02); swapping the compare's operands 95.91; the embedded
// assignment 'g_BattleSlotRecords[ofs = arg1 * 0x1C]' 95.91; 'arg1 * 7 * 4' at the compare
// (same object as the best body); a 'u8 slot = arg1' (and an s32 one) for the compare and
// the ladder with 'ofs = arg1 * 0x1C' after it (copy-propagated away, 95.99).
// Permuter, 4 min -j 2 from this body: PERMUTER_BETTER base=3346 best=2861 (1900 iters).
// Its edit - 'i = arg1 * 0x1C;' above the compare and 'ofs = i;' after the ladder - measures
// 95.42 / 716 / 179: fewer differing lines (72 against 122) but a LOWER objdiff score, and
// it spills through $s2. Not ported; it does not produce the re-form either.
// Presets: gcc-2.7.2-cdk 57.30, gcc-2.6.0 95.99 byte-identical, so the preset is not it.
// CONVERTING THIS STUB DOES NOT SHORTEN ITS MATCHED CALLER: BattleAdvanceCommandStep stays
// 99.96% / 1004 bytes with the definition in the TU (re-measured this round).
// Intended name: BattleShareCharSlot - it takes arg1's char-slot record over for arg0,
// INCREMENTS g_BattleCharSlotUsage instead of resetting it (BattleAllocCharSlot and
// func_800881B8 set it to 1), early-outs at 4 sharers and keeps the shared param-table row
// index it counts out of the slot's mask, where func_800881B8 starts that row at 0.
// PARKED 95.83%, 732 bytes / 183 insns = retail's exact .size (0x2DC) and instruction count.
//   THE 95.99% BODY THIS REPLACES WAS WRONG CODE: its ladder was
//   'if (arg1 < 3) sel = 0;' which selects sel = 8 when arg1>=3 && arg0>=3, while retail
//   selects it when arg1<3 && arg0>=3. Read the branch sense off the .s, not the target:
//   'sltiu v0,a2,3 ... sltiu v0,a0,3 / beqz v0,.L80087F58' with a2 = (u8)arg0 (from
//   'addu s4,a0 / andi a2,s4,0xff') and a0 = (u8)arg1 means the branch is TAKEN when
//   arg1>=3, with 'addu a0,zero,zero' in its delay slot => sel = 0 for arg1>=3 and
//   sel = (arg0>=3)*8 for arg1<3. Round 521 had the two parameters swapped here, and the
//   inverted arm scored 95.99 against the correct arm's 95.66 - objdiff cannot see it,
//   which is why the sibling func_800881B8's ladder (0x18 iff arg1<3 && arg0>=3) is the
//   corroborating witness.
//   WHAT GOT 95.66 -> 95.83 AND THE FOUR MISSING INSTRUCTIONS BACK: the ladder written as
//   a two-arm if/else with BOTH arms assigning sel -
//       if (arg1 < 3) { sel = (arg0 >= 3) * 8; } else { sel = 0; }
//   - instead of 'sel = (arg0>=3)*8; if (arg1>=3) sel = 0;'. The if/else makes cc1 emit
//   retail's re-form of the arg1 offset after the join ('andi v1,a1,0xff / sll / subu /
//   sll s1', the four instructions every earlier body was short of): with both arms
//   writing sel, the pre-branch ofsB value is killed at the join and cse rematerialises
//   it, exactly retail's 'sll s1,v0,0x2'. 716/179 -> 732/183, frame still 0x30 vs 0x28.
//   REMAINING RESIDUAL, both placement, both named:
//   (a) the ladder is emitted as two tests with a 'j' into the join where retail tests
//       arg0 first and arg1 second with no extra jump, and the ofs register pair is
//       s2/s1 swapped throughout (one register choice, ~80 diff lines).
//   (b) the 0x30 frame / saved set 8 bytes higher than retail's 0x28 - independent of (a),
//       the same two dead words as every earlier body here.
//   Measured dead this round: the raw arrays instead of BattleSlotRecordByte at the compare
//   (base hoist, 92.02), 'ofs = (u8)arg1 * 0x1C' with the compare inline (95.99, no
//   re-form), sel as 'u8' derived only in one arm (95.66/95.99 family).
// Round 582 re-measured 95.83 / 732 / 183 (unchanged best). NEW, all measured on the ladder: (1) a 'u8 spread = (arg0 >= 3) * 8;' local computed before the test, with either a '? :' or a two-arm if/else assigning sel from it, makes cc1 IF-CONVERT the ladder to branchless 'sltiu/sltiu/negu/and' and drops to 94.51 / 716 / 179 - so any spelling whose arm is a register COPY loses the branch. (2) 'sel = 0;' before a single-arm 'if (arg1 < 3) sel = (arg0 >= 3) * 8;' gives retail's ladder shape with NO extra jump ('beqz' + 'move v1,zero' in the delay slot, the value straight into v1) at 92.79 / 716 / 179 - the branch and the delay-slot fill are right but the ofs1 re-form is 4 insns short, because the value lands straight in sel's register where retail has it in a temp ($v1) and copies 'move a0,v1'. Retail's ladder is therefore value-into-a-TEMP, then test, then two moves, and no spelling of sel alone produces all three.
// Round 597 redo lane: un-parked and re-measured 95.83 / 732 / 183 (retail 732 / 183), the
// note's number is current; the residual is unchanged (the ladder's extra jump plus the 0x30
// frame), so it was re-parked without a new body.
// PARKED 95.83%, 732 bytes / 183 insns = retail's exact count (round 637 redo re-measured).
//    Residual, unchanged since round 582, both named:
//    (a) THE LADDER: retail computes the spread UNCONDITIONALLY ('sltiu v0,a2,3 / xori v0,v0,1 /
//        sll v1,v0,3') before the arg1 test, then 'sltiu v0,a0,3 / beqz join / addu a0,zero,zero /
//        addu a0,v1,zero' - value into a temp (v1) then two copies into a0. The live body's
//        two-arm if/else puts the spread inside the then arm and needs a 'j' into the join.
//    (b) the arg1 offset (ofs) sits in s2 and the loop counter in s1; retail has them the other
//        way round (~80 diff lines), and the frame is 0x30 against retail's 0x28 (the two spare
//        spill words every body here reserves).
//    Round 637 measured dead: 's32 spread = (arg0 >= 3) * 8;' before a two-arm if/else that copies
//    it into sel - cc1 still if-converts the copy, 94.57 / 716 / 179 (same family as the u8 spread
//    in the round-582 note); swapping the 'i'/'ofs' declaration order - 95.83, no change.
// Round 660 redo: un-parked and re-measured 95.83 / 732 bytes / 183 insns = retail's EXACT .size and count (the round-637 note's number is current). ONE new ladder spelling measured and rejected this round: an 's32 spread = (arg0 >= 3) * 8;' temp before a SINGLE-ARM 'sel = 0; if (arg1 < 3) sel = spread;' - cc1 if-converts it too ('sltiu / xori / sll / sltiu / negu / and'), 94.57 / 716 / 179, i.e. the same family as round 637's two-arm copy, so a separate s32 temp does NOT survive as retail's 'move a0,v1' copy-and-branch pair. The 95.83 body (two-arm if/else with both arms assigning sel) is therefore still the best: it is the only spelling that buys retail's four re-form instructions (andi/sll/subu/sll s1), and it pays for them with the extra 'j' into the join.
// Round 700 redo: un-parked and re-measured 95.83 / 732 bytes / 183 insns (retail 732 / 183; the round-660
// note stands). ONE new spelling measured and rejected: the single `ofs` variable split into `ofs` (arg1 * 0x1C)
// and a second `ofsSlot` local for the tail (the round-633/686 "assigned in two blocks" lever) - 93.99 / 736 /
// 184, one instruction MORE (the two index chains no longer share a pseudo), so the shared `ofs` is retail's own
// variable. Residuals unchanged: (a) the ladder's extra `j` (retail puts the unconditional spread in a $v1 temp
// BEFORE the arg1 test, then branches and copies twice), (b) the s1/s2 mirror of `ofs`/`i`, (c) the 0x30 frame
// against retail's 0x28.
// Round 709 redo lane: un-parked, re-measured 95.83% / 732 bytes / 183 insns = retail's exact
// .size (0x2DC) and count, so the round-700 note's number is current and the body is unchanged.
// TWO new spellings measured and rejected this round (the note's handles were barriers and order):
// - an empty `do { } while (0);` BETWEEN the ladder's join and `ofs = arg1 * 0x1C;`: BYTE-IDENTICAL
//   95.83 / 732 / 183 / 89 differing lines, so the extra `j` and the s1/s2 mirror are neither of
//   them a block-boundary/sched2 fact.
// - the two arms REVERSED (`if (arg1 >= 3) sel = 0; else sel = spread;`) with a precomputed
//   `u8 spread = (arg0 >= 3) * 8`: 95.66 / 716 / 179 - if-converted to sltiu/sltiu/negu/and as the
//   round-582/637/660 notes predict, 4 insns short. Every pre-branch-spread spelling lands in that
//   family, so retail's branch there (`sltiu v0,a2,3 / xori / sll v1,v0,3` before the arg1 test,
//   then `beqz join / addu a0,zero,zero / addu a0,v1,zero`) is still unreachable: the arm being a
//   COPY is exactly what ifcvt converts, and the arm computing the spread is what forces the `j`.
// Residuals unchanged and both named: (a) that ladder `j` (7 insns in both, different shape),
// (b) the `ofs`/`i` s1/s2 mirror (~80 of the 89 differing lines; note retail's %a0 is spent on the
// ladder's sel, so its spread needs a temp and its sel a copy), (c) the 0x30 frame vs retail's
// 0x28 (2 spare words, instruction-free). Do not redo the dead list in the notes above.
// Round 729 redo: un-parked, re-measured 95.83 / 732 bytes / 183 insns = retail's exact .size, so the round-709
// note's number is current. THREE ladder spellings measured this round, all rejected:
// - the CORRECT sense of the round-521 single-arm shape, 'sel = (arg0 >= 3) * 8; if (arg1 >= 3) sel = 0;':
//   95.66 / 716 / 179 - it does emit retail's unconditional spread, but gcc keeps the arg1 offset in $a2
//   across the ladder, so the join is a 'move s2,a2' instead of retail's four-instruction re-form
//   (andi/sll/subu/sll), i.e. the 4 missing instructions. Note the only other 95.99/716/179 body in the
//   notes above had this ladder with the sense INVERTED (wrong code), so this is the honest number for it.
// - the two-arm if/else with the arms REVERSED ('if (arg1 >= 3) sel = 0; else sel = (arg0 >= 3) * 8;',
//   expression inline rather than via a spread local): 94.76 / 732 / 183, 91 differing lines - same extra
//   'j' as the live body (the spread stays inside the fall-through arm) AND a worse first-block split.
// - the live body's arm order (arg1 < 3 first) remains the best at 95.83.
// So the 183-insn pool is exactly two bodies: this one (re-form bought, extra 'j' paid) and the 179-insn
// family (retail's ladder, no re-form). Nothing measured this round bridges them.
/*
// PARK_LIVE: 95.83% 732 bytes / 183 insns, retail 732/183
void func_80087EDC(u8 arg0, u8 arg1) {
    s32 ofs;
    u8 sel;
    s32 i;
    u8 rec;

    if (BattleSlotRecordByte(arg0) == BattleSlotRecordByte(arg1)) {
        return;
    }
    if (arg1 < 3) {
        sel = (arg0 >= 3) * 8;
    } else {
        sel = 0;
    }
    ofs = arg1 * 0x1C;
    if (g_BattleCharSlotUsage[(g_BattleSlotRecords[ofs] + sel) << 2] >= 4) {
        return;
    }
    BattleReleaseCharSlot(arg0);
    g_BattleCharSlotUsage[(g_BattleSlotRecords[ofs] + sel) << 2]++;
    for (i = 0; i < 4; i++) {
        if ((u16)BattleMaskHasSlotBit(D_800D301D[(g_BattleSlotRecords[ofs] + sel) << 2], i) == 0) {
            break;
        }
    }
    rec = g_BattleSlotRecords[ofs];
    ofs = arg0 * 0x1C;
    D_800C3EB5[ofs] = i;
    g_BattleSlotRecords[ofs] = rec;
    D_800D301D[(g_BattleSlotRecords[ofs] + sel) << 2] |= BattleSlotBitMask(D_800C3EB5[ofs]);
    if (arg0 < 3) {
        *(u16 *)(g_BattleSlotPositions + ofs) = *(u16 *)(g_BattleSlotParamTable + (g_BattleSlotRecords[ofs] * 0x20 + D_800C3EB5[ofs] * 4) + 4);
        *(u16 *)(D_800C3EC0 + ofs) = *(u16 *)(g_BattleSlotParamTable + (g_BattleSlotRecords[ofs] * 0x20 + D_800C3EB5[ofs] * 4) + 6);
    } else {
        *(u16 *)(g_BattleSlotPositions + ofs) = *(u16 *)(g_BattleSlotParamTable + (g_BattleSlotRecords[ofs] * 0x20 + D_800C3EB5[ofs] * 4) + 0x10);
        *(u16 *)(D_800C3EC0 + ofs) = *(u16 *)(g_BattleSlotParamTable + (g_BattleSlotRecords[ofs] * 0x20 + D_800C3EB5[ofs] * 4) + 0x12);
    }
}*/
INCLUDE_ASM("asm/battle/nonmatchings/main/misc13", func_80087EDC);












/* PARKED 88.32%, 500 bytes / 125 insns = retail's exact count (round 503 redo).
   THREE MEASURED STEPS from the old 87.06 body, in order:
   1. THE LADDER IS A NESTED IF, NOT `&&`. Retail's
      `sltiu v0,a2,3 / beqz v0,A / sltiu v1,a3,3 / beqz v1,B / ori a2,0x18 / A: ori a2,0x10 / B:`
      - both 0x10 stores cross-jumped into the one shared block, the 0x18 store in the
      taken branch's DELAY SLOT - is exactly
      `if ((u8)arg1 < 3) { sel = 0x18; if ((u8)arg0 < 3) sel = 0x10; } else sel = 0x10;`.
      The conjunct form and `sel = 0x10; if (A && B) sel = 0x18;` emit the mirror
      (`li t0,0x10` first, 0x18 on the fall-through) and end in $t0, not $a2;
      with the nested-if ladder everything from the compare to the `slot < 3` tail is
      instruction-identical to retail apart from placement (below).
   2. STORE ORDER IN THE SOURCE DECIDES THE TWO `lbu` RELOADS. Writing
      `g_BattleSlotRecords[ofsA] = g_BattleSlotRecords[ofsB];` BEFORE `D_800C3EB5[ofsA] = 0;`
      is what makes cse emit BOTH reloads (123 -> 125 insns, 492 -> 500 bytes = retail).
      With the D_800C3EB5 store first, cse forwards the stored register into the first
      usage index (`addu v1,v1,s1` with no load) and the body is one instruction short.
      gcc's scheduler emits retail's sb order either way (sb zero, then sb records), so
      the SOURCE order is the lever and the emitted order is not.
   RESIDUAL, both named and both placement/regalloc:
   (a) EIGHT INSTRUCTIONS PLACED EARLIER THAN RETAIL: `sll a1,v0,2` (ofsA), `li a0,1`
      and `sltiu s0,s0,3` are hoisted above the record load / stores here and sit at
      retail's later positions, and the SECOND `lbu v0,g_BattleSlotRecords[ofsA]` is
      hoisted above `sb usage` where retail keeps load, store, load, store. (The
      constant through $a0 rather than retail's $v1 is the same hoist.) Retail's list
      is a plain source-order emission; this build's sched2 hoists the loads and the
      constant into the free slots before the first store.
   (b) THE TAIL'S TABLE BASE: retail keeps `g_BattleSlotParamTable` in $v1 and emits
      `addu v0,v1,v0` then `addu v1,v1,v0` (base first, base register reused) with
      `lhu a0` / `sh a0`; this body loads it into $a0 and emits `addu v0,v0,a0` twice
      with $v1/$a0 swapped. Untried: the offset-term-first cast sum
      (`(u32)g_BattleSlotRecords[ofsA] * 8 + (u32)g_BattleSlotParamTable + 0x100`) that
      lever c-cast-sum-with-the-offset-term-first-flips-a-global-pointer-base measured
      on a global POINTER base, and a per-arm `u8 *pTable = g_BattleSlotParamTable;`.
   Permuter from this body: PERMUTER_BETTER base=3300 best=2920 (1871 iters). The best
   candidate is a dead `param = *(... + 0x100)` inside the first arm's store plus an
   `unsigned short` helper argument - semantically inert (param is overwritten on the
   next line) but not a spelling worth shipping, and it does not touch (a). Not ported.
   Dead already, do not redo: u8 params (same code, 488); the conjunct/ternary ladder
   forms; `sel` if/else vs if-chain; a typed 0x1C-byte record struct view (564 bytes);
   volatile reads of g_BattleSlotRecords (unshippable, other matched functions use it);
   the helper spelled inline (ofsA and ofsB then merge into one callee-saved pseudo,
   496 bytes, 78.02) - the inlined helper is load-bearing: it keeps the two offsets in
   separate RTL trees so ofsB is re-formed into $s2 after the ladder's join, as retail.
   lint_sources.py is clean on this block and the body below compiles. */
// PARKED 97.76%, 504 bytes / 126 insns. RETAIL IS 500 / 125, so this body is
//    FOUR BYTES OVER and CANNOT BE COMMITTED as it stands: objdiff could read 100.00
//    and check_bin would still fail, because the extra 4 bytes are a nop. The gap and the
//    percentage are the same fact.
//    WHAT THIS ROUND CHANGED (measured, in order, from the old 88.32 body):
//    1. The live body had NO definition of SlotRecordOffset - the 88.32 park called a
//       helper whose definition a later round had removed, so unparking it emitted a real
//       `jal SlotRecordOffset` and scored 69.78 / 512. The `static inline s32
//       SlotRecordOffset(s32)` beside BattleSlotRecordByte is now LIVE (line above) and is
//       what the body below needs; BattleSlotRecordByte is already live-only-for-parks, so
//       the file has precedent for that.
//    2. 88.32 -> 88.32: the ladder's second test is `(u8)arg0 < 3`, NOT `arg0 < 3`.
//       Signed `arg0 < 3` emits `slti v0,a0,3` against retail's `sltiu v1,a3,3` and is
//       also wrong code for a negative arg0. This is the one correctness fix of the round.
//    3. 88.32 -> 97.76 (504 bytes): ONE empty `do { } while (0);` between the two usage
//       stores. Without it sched2 batches both `lbu g_BattleSlotRecords[ofsA]` reloads
//       above both stores and interleaves their index chains; with it the stream is
//       retail's per-statement [lbu, li, addu, sll, sb] twice. That is lever
//       h-an-empty-do-while-pins-a-run-of-stores read forwards, and it costs exactly the
//       4 bytes the body is over.
//    NAMED RESIDUALS, in diff order:
//    (a) THE 4 BYTES. After the barrier the third `lbu` (the D_800D301D index read) has an
//        EMPTY load-delay slot: cc1's own output is `lbu / #nop / addu / sll / sltu / sb /
//        beq` where retail is `lbu / sltiu / addu / sll / sb / beq / nop`. Same instruction
//        set, same block; retail puts the tail's `sltiu s0,s0,3` in the load slot and
//        leaves the BRANCH slot a nop, this build fills the branch slot (with the first
//        arm's `lbu`) and leaves the load slot empty. Neither sched2 nor reorg crosses
//        the two insns between them here: it is not a statement-order question, so no
//        source reordering of the stores moves it.
//        Measured on this seam, all 504 unless noted: `do`-wrapping each store separately
//        508 / 96.95; wrapping the tail if in a do-block, identical 504; a barrier after
//        the D store, identical; `rec = g_BattleSlotRecords[ofsA];` for the third read
//        (with and without a barrier after it), identical - it is copy-propagated away;
//        a `u8 lowSlot = slot < 3;` local above the stores, identical - also propagated;
//        `slot <= 2`, identical; `*(volatile u8 *)` on the D store, identical (volatile is
//        not a scheduling boundary in 2.7.2, as levers.md says).
//    (b) THE LADDER's second compare lands in $v0 where retail uses $v1
//        (`sltiu v0,a3,3` vs `sltiu v1,a3,3`) - pure allocator tie, 0 bytes.
//    (c) THE TAIL'S TABLE BASE is a register mirror: retail holds g_BattleSlotParamTable
//        in $v1 and emits `addu v0,v1,v0` then `addu v1,v1,v0` with `lhu a0` / `sh a0`;
//        this build holds it in $a0 and emits `addu v0,v0,a0` twice with $v1/$a0 swapped,
//        in BOTH arms. Measured dead this round: the per-arm `u8 *pTable =
//        g_BattleSlotParamTable;` local (97.28, 67 differing lines - it lengthens the
//        pointer's live range and costs a further mirror); still untried: the
//        offset-term-first cast sum that lever
//        c-cast-sum-with-the-offset-term-first-flips-a-global-pointer-base describes.
//    Permuter, 4 min -j 2 from the pre-port body: PERMUTER_BETTER base=2680 best=2215,
//    1771 iterations. Its candidate is an ARTIFACT: it adds an `inline_fn(u8)` twin of
//    SlotRecordOffset and a `ofsB = 0x104;` reuse before the barrier. Ported verbatim, it
//    compiles BYTE-IDENTICALLY to this body (constant propagation folds ofsB, the helper
//    signature is invisible after inlining), and re-scoring the ported body gave
//    base=3565, i.e. the permuter's two numbers are not comparable across runs. Do not
//    re-port it.
//    Confirmed unchanged this round: converting this stub does NOT shorten the matched
//    caller BattleAdvanceCommandStep (still 99.96% / 1004 insns / 1004 bytes with the
//    definition in the TU), so the void prototype at the top of the file is safe.
//    Intended name: BattleSetCharSlotFromSlot - it copies another slot's character record
//    into this slot's, clears the record's param index, marks the usage and mask entries
//    and copies the two u16 params out of the slot's param-table row; the `slot < 3`
//    split picks the party-slot or the enemy-slot half of the row.
/*
void func_800881B8(s32 arg0, s32 arg1) {
    u8 sel;
    u8 slot;
    s32 ofsA;
    s32 ofsB;
    u16 param;

    if (g_BattleSlotRecords[(u8)arg0 * 0x1C] == g_BattleSlotRecords[SlotRecordOffset(arg1)]) {
        return;
    }
    if ((u8)arg1 < 3) {
        sel = 0x18;
        if ((u8)arg0 < 3) {
            sel = 0x10;
        }
    } else {
        sel = 0x10;
    }
    ofsB = SlotRecordOffset(arg1);
    if (g_BattleCharSlotUsage[(g_BattleSlotRecords[ofsB] + sel) << 2] != 0) {
        return;
    }
    slot = (u8)arg0;
    BattleReleaseCharSlot(slot);
    ofsA = slot * 0x1C;
    g_BattleSlotRecords[ofsA] = g_BattleSlotRecords[ofsB];
    D_800C3EB5[ofsA] = 0;
    g_BattleCharSlotUsage[(g_BattleSlotRecords[ofsA] + sel) << 2] = 1;
    do {
    } while (0);
    D_800D301D[(g_BattleSlotRecords[ofsA] + sel) << 2] = 1;
    if (slot < 3) {
        *(u16 *)(g_BattleSlotPositions + ofsA) = *(u16 *)(g_BattleSlotParamTable + g_BattleSlotRecords[ofsA] * 8 + 0x100);
        param = *(u16 *)(g_BattleSlotParamTable + g_BattleSlotRecords[ofsA] * 8 + 0x102);
    } else {
        *(u16 *)(g_BattleSlotPositions + ofsA) = *(u16 *)(g_BattleSlotParamTable + g_BattleSlotRecords[ofsA] * 8 + 0x104);
        param = *(u16 *)(g_BattleSlotParamTable + g_BattleSlotRecords[ofsA] * 8 + 0x106);
    }
    *(u16 *)(D_800C3EC0 + ofsA) = param;
}*/
INCLUDE_ASM("asm/battle/nonmatchings/main/misc13", func_800881B8);


void BattleReleaseCharSlot(u8 arg0) {
    s32 ofs;
    u8 sel;
    u8 invMask;

    sel = (arg0 >= BATTLE_CHAR_SLOT_COUNT) * 8;
    if (g_BattleSlotFlags[arg0 * BATTLE_SLOT_FLAGS_STRIDE] != 0) {
        sel |= 0x10;
    }
    ofs = arg0 * BATTLE_ACTOR_SLOT_STRIDE;
    g_BattleCharSlotUsage[(g_BattleSlotRecords[ofs] + sel) << 2]--;
    /* The do/while keeps gcc from hoisting the mask argument above the store. */
    do {
        invMask = BattleSlotBitMaskInverted(D_800C3EB5[ofs]);
    } while (0);
    D_800D301D[(g_BattleSlotRecords[ofs] + sel) << 2] &= invMask;
}

/* The body below reproduces retail's TRAMPOLINE, which plain spellings miss: the
   skip path is `j .Lstore` with `addu a2,v1` in its delay slot, placed BEFORE the
   find loop, and the loop's break branches back into it (cross-jumping of
   `sel = rec` from the else arm with `sel = i` from the break). It needs `sel` as
   a SEPARATE variable from `rec` that is NOT initialised before the if: on the
   loop-exhausted path the original leaves it undefined (retail's `sb $a2` there
   reads the same unset register), so this is the one body shape that matches - a
   well-defined `rec = i; break;` spelling has no second assignment for cse to
   merge and puts the loop straight after the test. */
void BattleAllocCharSlot(u8 arg0) {
    u8 rec;
    u8 sel;
    s32 i;
    s32 ofs;
    s32 stride;

    rec = g_BattleSlotRecords[(u8)arg0 * BATTLE_ACTOR_SLOT_STRIDE];
    if (g_BattleCharSlotUsage[(rec + 0x10) << 2] == 0) {
        sel = rec;
    } else {
        for (i = 0; i < 8; i++) {
            if (g_BattleCharSlotUsage[(i + 0x10) << 2] == 0) {
                sel = i;
                break;
            }
        }
    }
    ofs = (u8)arg0 * BATTLE_ACTOR_SLOT_STRIDE;
    g_BattleSlotRecords[ofs] = sel;
    D_800C3EB5[ofs] = 0;
    D_800D301D[(g_BattleSlotRecords[ofs] + 0x10) << 2] = 1;
    // retail runs the two usage chains one at a time; the empty loop notes keep
    // gcc's scheduler from hoisting the next record reload above the previous store
    do {
    } while (0);
    g_BattleCharSlotUsage[(g_BattleSlotRecords[ofs] + 0x10) << 2] = 1;
    // the param table holds one 8-byte row per character slot
    stride = 8;
    *(u16 *)(g_BattleSlotPositions + ofs) = *(u16 *)(g_BattleSlotParamTable + g_BattleSlotRecords[ofs] * stride + 0x100);
    *(u16 *)(D_800C3EC0 + ofs) = *(u16 *)(g_BattleSlotParamTable + g_BattleSlotRecords[ofs] * stride + 0x102);
}


u8 BattleIsCharSlot18InUse(u8 arg0) {
    return g_BattleCharSlotUsage[(g_BattleSlotRecords[arg0 * BATTLE_ACTOR_SLOT_STRIDE] + 0x18) << 2];
}
// Draws the two sprite-column halves of the slot display: two package draws per half
// followed by the blend pass over the prims each one appended. pPrimStart keeps the
// prim counter's address in a register across the middle draw, as retail does.
void BattleDrawSlotSpriteColumns(void) {
    s32 i;
    u8 *pPrimStart;

    for (i = 0; i < 2; i++) {
        g_BattleSpriteColumnWork[0x5D74] += BattleDrawSpritePackage(g_BattleSlotSpriteColumnIds[i], (s32)(g_BattleSpriteColumnWork[0x5D74] * 0x50 + (0x1720 + (s32)g_BattleSpriteColumnWork)), 0xA0, 0x64);
    }
    pPrimStart = g_BattlePrimStartIndex;
    g_BattleSpriteColumnWork[0x5D83] = *pPrimStart;
    g_BattleSpriteColumnWork[0x5D70] = BattleDrawSpritePackage(0xA8, (s32)(g_BattleSpriteColumnWork[0x5D70] * 0x50 + (s32)g_BattleSpriteColumnWork), 0xA0, 0x64);
    g_BattleSpriteColumnWork[0x5D92] = *pPrimStart;
    for (i = 0; i < g_BattleSpriteColumnWork[0x5D74]; i++) {
        BattleSetPrimGrey80BlendAdd((u8 *)((i * 2 + g_BattleSpriteColumnWork[0x5D83]) * 0x28 + (0x1720 + (s32)g_BattleSpriteColumnWork)));
    }
    for (i = 0; i < g_BattleSpriteColumnWork[0x5D70]; i++) {
        BattleSetPrimGrey80BlendAdd((u8 *)((i * 2 + g_BattleSpriteColumnWork[0x5D92]) * 0x28 + (s32)g_BattleSpriteColumnWork));
    }
    for (i = 2; i < 4; i++) {
        g_BattleSpriteColumnWork[0x5D7E] += BattleDrawSpritePackage(g_BattleSlotSpriteColumnIds[i], (s32)(g_BattleSpriteColumnWork[0x5D7E] * 0x50 + (0x2530 + (s32)g_BattleSpriteColumnWork)), 0xA0, 0x64);
    }
    g_BattleSpriteColumnWork[0x5D8D] = g_BattlePrimStartIndex[0];
    for (i = 0; i < g_BattleSpriteColumnWork[0x5D7E]; i++) {
        BattleSetPrimGrey80BlendSub((u8 *)((i * 2 + g_BattleSpriteColumnWork[0x5D8D]) * 0x28 + (0x2530 + (s32)g_BattleSpriteColumnWork)));
    }
}
void BattleSetupLinearMove(s32 arg0, s32 arg1, s32 arg2, s32 arg3) {
    s32 dx;
    s32 dy;

    g_BattleLerpStartX = arg0;
    g_BattleLerpStartY = arg1;
    g_BattleLerpTargetX = arg2;
    g_BattleLerpTargetY = arg3;
    if (arg2 == arg0 || arg3 == arg1) {
        return;
    }
    if (arg2 < arg0) {
        dx = arg0 - arg2;
        g_BattleLerpDirX = 1;
    } else {
        dx = arg2 - arg0;
        g_BattleLerpDirX = 0;
    }
    if (arg3 < arg1) {
        dy = arg1 - arg3;
        g_BattleLerpDirY = 1;
    } else {
        dy = arg3 - arg1;
        g_BattleLerpDirY = 0;
    }
    if (dy <= dx) {
        g_BattleLerpStepX = 0x100;
        g_BattleLerpStepY = (dy << 8) / dx;
    } else {
        g_BattleLerpStepY = 0x100;
        g_BattleLerpStepX = (dx << 8) / dy;
    }
    g_BattleLerpFracX = 0;
    g_BattleLerpFracY = 0;
    g_BattleLerpStepsPerFrame = GameRandomByteRange(1, BATTLE_LERP_STEPS_PER_FRAME_MAX);
    g_BattleLerpDone = 0;
}
