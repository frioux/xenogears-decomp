#include "common.h"

#include "psyq/libcd.h"
#include "psyq/pc.h"
#include "system/archive.h"
#include "system/menu.h"

// The 0x10-byte header of a file sector on the archive CD.
typedef struct {
    /* 0x0 */ u8 unk0[3];
    /* 0x3 */ u8 disc;
    /* 0x4 */ u32 tag;
    /* 0x8 */ u8 unk8[8];
} MenuSectorHeader; // Size: 0x10

// Height of the 8x13 font glyphs a menu row's string texture holds
#define MENU_FONT_LETTER_HEIGHT 13

// Height of the highlight quad drawn behind a menu row
#define MENU_ROW_QUAD_HEIGHT 13

// Screen position every selection-menu and submenu choice prim is built at
#define MENU_CHOICE_PRIM_X 0xA0
#define MENU_CHOICE_PRIM_Y 0x96

// Distance between one party slot's prims and the next in g_Menu->pPrimBuffer
// Resource id offset to the selected (filled) variant of a menu row's cursor
#define MENU_SELECTED_RESOURCE_OFFSET 0xD
// Scratch buffer one rendered character name image is built in before LoadImage

// Destination coordinate of one name/slot texture upload, one 4-byte entry per
// menu row; only the low half is read, see MenuLoadSlotCharacterNameTexture.
typedef struct {
    /* 0x0 */ u16 pos;
    /* 0x2 */ u16 unk2;
} MenuTexturePos; // Size: 0x4

// Per-slot state bytes of the scratch prim buffer, past the 0x87C-byte block a
// party slot owns: the render context its prims were built with, and whether
// the slot has a character in it.
#define MENU_SLOT_PRIM_CONTEXT 0x130F
#define MENU_SLOT_PRIM_ENABLED 0x1310

// Digits func_801E6CFC draws of each of the two slot stats it formats:
// MenuParseNumberToDigits leaves the value in the tail of g_Menu->digits, any
// leading digit marked MENU_DIGIT_NONE.
#define MENU_SLOT_STAT_DIGIT_COUNT 3
// Where those digits start in g_Menu->digits.
#define MENU_SLOT_STAT_DIGIT_START (MENU_MAX_DIGITS - MENU_SLOT_STAT_DIGIT_COUNT)

// The glyph-upload scratch block at 0x801EA8C0, whose base byte misc11 names: the
// 0x20-byte CLUT a save chunk's icon is copied into at +0x4, and the two RECTs that
// CLUT and the chunk's texture blocks are uploaded from at +0x24 and +0x2C. Declared
// as incomplete arrays so each address stays a real value cc1 must materialise into a
// register instead of folding the stores through lui $at.
extern u8 D_801EA8C4[];
extern RECT D_801EA8E4[];
extern RECT D_801EA8EC[];
extern s32 g_MenuCardSlotTotals[];
extern u8 D_801EA8F5;
extern MenuSectorHeader D_801C5294;
extern char D_801C52A4[];
extern char D_801C52B8[];
extern char D_801C52CC[];
extern char D_801C52E0[];
extern char D_801C52F4[];
extern char D_801C5308[];

extern u_char g_MenuCdStatus;
/* The CD status byte read through a pointer stays a real value this way; as a
   scalar its address is a rematerialisable constant and never a saved register. */
extern u_char g_MenuCdStatusTable[] __asm__("g_MenuCdStatus");
extern int Vsync(int mode);
extern void ArchiveCdDataSync(int mode);
extern u_char ArchiveCdSetMode(u_char mode);
extern u32 ArchiveGetDebugTable(void);
extern void ArchiveStopTransfer(int mode);
extern s32 ArchiveReadFileFromCdSector(s32 sector, void* pDestBuffer, s32 fileSize, s32 arg3, u32 flags);

void MenuClearGlyphTexture(void);
void MenuBuildGlyphTexture(s32 arg0);
void MenuDrawCharacterSlots(s32 arg0);
void MenuSetStringPrimitives(MenuString* pStringList, s32 index, s32 yOffset, s32 flags);
extern void* GetStringEntry(void* pStringData, u32 index);
extern u16 g_SystemPalette1;
extern u16 g_SystemPalette2;
void MenuUploadStringTextures(MenuString* pStringList, u_char* pStringIdList, s32 yOffset, s32 count);
void func_801E61B0(void);
void MenuBuildPlayTimePrims(u8* pEntry);
void MenuDrawSlotSprite(u8 index, u8* pEntry);
void MenuDrawSlotResourceSprites(u8 index, u8* pEntry);
void func_801E6CFC(u8 index, u8* pEntry);
void func_801E6F5C(u8 index, u8* pEntry);
void MenuLoadSlotCharacterNameTexture(s32 index, u8* pEntry, s32 arg2);
void MenuInitializeIconQuads(void);

extern s32 g_MenuSubMenuChoiceIds[];
extern s32 g_MenuSubMenuChoiceTextIds[];
extern MenuTexturePos g_MenuNameTextureX[];
extern MenuTexturePos g_MenuNameTextureY[];
extern s32 SystemRenderStringEntry(u8* pSrc, void* pDst, s32 len, s32 mode);
extern MenuTexturePos g_MenuSlotNameTextureX[];
extern MenuTexturePos g_MenuSlotNameTextureY[];
extern void SystemDecodeGlyphCodesN(u16* pInput, u8* pOutput, int count);
extern s32 func_8002675C(MenuResourceDirectory* pDir, u32 index, POLY_FT4* pPrims, s32 context, s32 x, s32 y, s32 scale);
extern void MenuMovePointerCursor(s32 arg0, s32 arg1);

extern s32 D_801EA02C;
extern s32 D_801EA030;
extern s32 D_801EA034;
extern s32 D_801EA038;
extern s32 D_801EA03C;
extern s32 D_801EA040;
extern s32 D_801EA044;
extern s32 D_801EA048;

INCLUDE_ASM("asm/menu/nonmatchings/main/misc12", func_801E6CFC);
// Round 713 park lane (this tree): un-parked and re-measured 88.75% / 608 bytes / 152 insns = retail's
//  exact size and count; body unchanged, residual unchanged. Below 99%, so no permuter.
// Round 733 park lane (this tree): re-measured 88.75% / 608 / 152 again. One new spelling measured for the
//  four mirrored counter addresses, reverted: the BASE-FIRST INTEGER cast sum, *(u8*)((u32)g_Menu->pPrimBuffer
//  + index * MENU_SLOT_PRIM_STRIDE + 0x130A), is BYTE-IDENTICAL to the paren form - round 488 measured the
//  offset-term-first integer sum, so both integer orders plus pointer+int and the 2-D typed index all give
//  retail the same offset-first `addu a0,s1,a0`. The operand order is the legitimiser's, not the source's.
/* PARK_LIVE: 88.75% 608 bytes / 152 insns, retail 608/152
   Best: 88.75% at 608 bytes, which IS retail's size (0x21CFC..0x21F5C; the
   "484 bytes" an older note here quoted was wrong). Three measured levers got it
   from 69% to here, keep them:
   - the fifth/sixth/seventh parameters of func_8002675C must be declared s32 in
     this TU (the callee in system/temp2 really takes u16, but a u16 declaration
     here makes gcc compute x in u16: lhu of D_801EA02C and an andi at the store).
     Every already-matched function in this file stays 100.00 with the s32
     declaration. 72.93% with u16.
   - do NOT keep the slot byte offset in a local: inlining
     (u8*)g_Menu->pPrimBuffer + index * MENU_SLOT_PRIM_STRIDE at every use is what
     makes retail recompute it per half and stops gcc hoisting it into a saved
     register (found by the permuter, base 4694 -> 2023, 72.93 -> 88.59%).
   - the second loop is the read-and-bump form (g_Menu->digits[6 + i++]) so i++
     lands in the beq delay slot as retail has it.
   What is left, all inside the loop bodies:
   - retail forms the slot base as "addu a0,a2,s1" (pPrimBuffer first) where the
     inline spelling gives "addu a0,s1,a0"; the embedded-assignment lever (a
     pointer local assigned from the sum) does give base-first but then moves the
     addiu for primOffset (index*0x87C + 0xA98) up into the beq delay slot, which
     retail has later in the body, and costs an extra move (608 -> 616 bytes).
   - retail stores x and the 0x1000 scale before it loads D_801EA030 for y;
     ours stores them after.
   Two runs of the permuter on this body found only new_var temporaries (1150 ->
   1135), so this is a hand-shape problem, not a random-edit one.
   Round 318 (measured, all in this unit under 2.6.0): the "addu a0,a2,s1" base-first
   order needs the slot offset to be a source VARIABLE, not an inline `index * 0x87C`
   - a cc1_probe replica shows `s32 slot = idx * 0x87C; (u8*)base + slot` emitting
   `addu $3,$3,$2` (base first) where the inline product emits `addu $2,$2,$3`, and
   the twin's embedded-assignment idiom does NOT help here (82.33%, 604, still
   mirrored). But every body that introduces the variable loses retail's register
   plan: i and slot swap out of s0/s1 (the multiply chain lands the offset in s0 and
   i's `move zero` defers into the jal delay slot), giving 70.93/584, 71.04/576 and
   76.25/584 for the slot-local spellings with primOffset kept versus inlined. So the
   missing piece is a source shape that makes i's zero-init stay in the prologue
   while slot is a variable - nothing tried here does both.
   Round 373 re-measured: 88.75% at 608 bytes. TEN instructions differ, five per
   half, and they are the same five in each: (a) "addu v1,s1,v1" where retail has
   "addu v1,v1,s1" (mirrored, same registers); (b) the base load takes a0 where
   retail has a2, so the prim address becomes "addu t1,a2,a0" + a later
   "addu a2,t1,a2" instead of retail's "addu a0,a2,s1" / "addu a2,v0,a2";
   (c) the counter store address is "addu a0,s1,a0" against retail's
   "addu a0,a0,s1". Same instruction count, same bytes - a pure operand/destination
   tie in the allocator, exactly as this note says.
   Round 437 (this tree) measured three more spellings of the loop body, each
   reverted: the double-negated offset from lever c-a-double-negated-offset-flips
   ((u8*)g_Menu->pPrimBuffer - -(index * MENU_SLOT_PRIM_STRIDE)) turns the address
   into subu a0,a0,s2 off a negative accumulator, 80.13% / 624 bytes / 156 insns;
   the embedded-assignment temps (pSlot/pCount inside the += address and the
   counter read, which is what the matched twin MenuDrawSlotResourceSprites in
   menu/main/misc11_r2_b uses) give 82.70% / 612, with the addiu for
   index*stride+0xA98 hoisted into the beq delay slot and the prim base in t1;
   and the full twin shape (that plus continue, plus a pCounter variable) is
   82.57% / 612. So in THIS unit the plain inline spelling in the park below is
   still the best body, and the ten mirrored addu operands stay the residual.
   Round 450 (this tree): re-measured 88.75 / 608 / 152 (retail's exact size). Preset screen:
   gcc-2.7.2-psx 85.20, gcc-2.7.2-cdk will not compile this unit, so XenoMenu260 is right and the
   unit needs no split. Nothing else re-tried: every spelling in this note (embedded-assignment
   temps 82.70 / 612, the double-negated offset 80.13 / 624, a slot variable 70.93-76.25) was
   measured and loses the register plan, and the residual is still the four mirrored counter
   addresses plus the prim-base pair hoisted into the beq delay slot.
   Round 463 (this tree): re-measured 88.75 / 608 / 152 on this body. Two levers from
   levers.md checked, neither transfers: c-pointer-from-memory-paren-sum-is-base-first - this
   body already writes the paren form ((u8*)g_Menu->pPrimBuffer + index * MENU_SLOT_PRIM_STRIDE)[K]
   that gives base-first in menu/misc8, but there the offset is a plain loop variable while here
   it is the strength-reduced product index * 0x87C held in s1, and a hoisted invariant goes
   first (the rule b-strength-reduce-giv-is-always-first measured); and the asm-label array alias
   that closed func_801E93A0's address residual - the base here is a FIELD of the global pointer
   g_Menu, not a symbol, so no alias applies. Treat this park as closed.
   Round 553 (this tree): re-measured 88.75 / 608 / 152 on this body. One new dead end
   measured: hoisting the two pre-loop zero stores into a pCounter pointer local (the twin
   MenuDrawSlotResourceSprites idiom in menu/main/misc11_r2_b) is 88.62 / 608 / 152 - slightly
   worse, so the inline paren form stays. The residual is still the mirrored addu operand order
   in the loop bodies and where the prim-base pair lands.
   Round 599 (this tree): re-measured 88.75 / 608 / 152 on this body. One new spelling measured:
   keeping the primOffset local but inlining the prim base at the argument,
   (POLY_FT4*)((u8*)(primOffset + (u32)g_Menu->pPrimBuffer) + ...), is 82.95 / 608 / 152 with 68
   differing lines - the base does move into the middle of the argument evaluation, but the whole
   counter/prim register plan collapses, so BOTH locals stay. Park closed.
   Round 639 (this tree): re-measured 88.75 / 608 / 152 exactly as below. Two new spellings
   measured, both reverted: arg5 x into a source local declared before the prim base is
   84.62 / 604 / 151 (x takes a saved register and the whole loop plan shifts), and the
   prim buffer base in a local pBuf assigned with the counter store is 55.51 / 564 / 141 (it
   is hoisted into s6 across the call and the frame grows to 0x44). -O3 screens identical at
   88.75, so the residual is not an -O level. Park stays closed.
   Round 664 (park lane): un-parked and re-measured 88.75 / 608 / 152 exactly as below - same
   instruction count and byte count as retail, so the residual is still only operand order
   and register names. No new spelling spent: twin_for.py's only twin is the 0.61-shape
   MenuDrawSlotResourceSprites, whose full port is measured below at 82.57 / 612.
   Round 767 REDO lane (this tree): un-parked and re-measured 88.75 / 608 / 152 = retail's exact
   size and count, so the body below stays the best. The twin's asm was read for the first time
   (asm/menu/matchings/main/misc11_r2_b/MenuDrawSlotResourceSprites.s) and it DOES reach retail's
   late prim-base pair with the same `primOffset`/`pPrims` statements, so two portings of it were
   measured rather than assumed:
   - the twin's embedded-assignment counter read `*((pCount = base + index * STRIDE) + 0x130A)`
     for the `* 0x50` argument only, prim statements kept, is 82.76 / 612 / 153;
   - the full twin shape (`== MENU_DIGIT_NONE) continue`, `*((pSlot = base + index * STRIDE) + K)
     +=` LHS and the pCount argument) is 82.76 / 612 / 153, i.e. the same body.
   Both move the pair the wrong way: gcc puts `addiu a2,s1,2712 / addu t1,a2,<base>` in the beq
   DELAY SLOT (the twin's own slot holds `sll v0,s2,2`) and the base then dies there, so the twin's
   late pair does not transfer to a body with two digit loops. That closes the twin route: the pair
   has now been measured at all three source positions (statement 88.75, inline argument 82.95,
   embedded assignment 78.44) and no loop-level statement can move it past the LHS address.
   Round 772 (this tree): un-parked, re-measured 88.75 / 608 / 152, then read the unit's own cc1
   allocator dumps (-da -dl -dg on build/src/menu/main/misc12.c.i with tools/gcc-2.6.0-psx/cc1
   -O2 -G8). The CALLEE-SAVED HAND-OUT IS EXACTLY RETAIL'S and this is now proof, not a guess:
   -dg dispositions give s0 = i (pseudo 76, 20 refs/115), s1 = the slot offset (110, 8/43),
   s2 = the masked index (104, 8/52), s3 = n (77, 7/59), s4 = index (71, QI 3/60), s5 = pEntry
   (73, 3/62) against retail's s0=i s1=slot s2=masked s3=n s4=index s5=pEntry. So the residual is
   NOT an allocator-priority question and no spelling that leaves the insn stream alone reaches it;
   the ten differing instructions are the commutatiser's operand order plus the base load taking
   $a0 instead of $a2, which follows from the prim-base statement preceding the counter address.
void func_801E6CFC(u8 index, u8* pEntry) {
    u8* pPrims;
    s32 primOffset;
    s32 i = 0;
    s32 n;

    MenuParseNumberToDigits(*(u16*)(pEntry + index * 2 + 4));
    ((u8*)g_Menu->pPrimBuffer + index * MENU_SLOT_PRIM_STRIDE)[0x130A] = 0;
    for (; i < MENU_SLOT_STAT_DIGIT_COUNT; i++) {
        if (g_Menu->digits[MENU_SLOT_STAT_DIGIT_START + i] != MENU_DIGIT_NONE) {
            primOffset = index * MENU_SLOT_PRIM_STRIDE + 0xA98;
            pPrims = (u8*)(primOffset + (u32)g_Menu->pPrimBuffer);
            ((u8*)g_Menu->pPrimBuffer + index * MENU_SLOT_PRIM_STRIDE)[0x130A] += func_8002675C(
                g_Menu->resources, g_Menu->digits[MENU_SLOT_STAT_DIGIT_START + i],
                (POLY_FT4*)(pPrims + (((u8*)g_Menu->pPrimBuffer + index * MENU_SLOT_PRIM_STRIDE)[0x130A] * 0x50 + 0x500)),
                g_Menu->renderContext, D_801EA02C + index * 0x50 + i * 8, D_801EA030, 0x1000);
        }
    }
    n = 0;
    i = 0;
    MenuParseNumberToDigits(*(u16*)(pEntry + index * 2 + 0xA));
    ((u8*)g_Menu->pPrimBuffer + index * MENU_SLOT_PRIM_STRIDE)[0x130B] = 0;
    for (; i < MENU_SLOT_STAT_DIGIT_COUNT; ) {
        u8 count = g_Menu->digits[MENU_SLOT_STAT_DIGIT_START + i++];

        if (count != MENU_DIGIT_NONE) {
            primOffset = index * MENU_SLOT_PRIM_STRIDE + 0xA98;
            pPrims = (u8*)(primOffset + (u32)g_Menu->pPrimBuffer);
            ((u8*)g_Menu->pPrimBuffer + index * MENU_SLOT_PRIM_STRIDE)[0x130B] += func_8002675C(
                g_Menu->resources, count,
                (POLY_FT4*)(pPrims + (((u8*)g_Menu->pPrimBuffer + index * MENU_SLOT_PRIM_STRIDE)[0x130B] * 0x50 + 0x5F0)),
                g_Menu->renderContext, D_801EA034 + index * 0x50 + n * 8, D_801EA038, 0x1000);
            n++;
        }
    }
}
*/
// Best: 88.60% at 600 bytes, which IS retail's size (0x21F5C..0x221B4), 150 insns.
// The same body as func_801E6CFC above, with the MP half's own constants:
// pEntry[index+0x10] / pEntry[index+0x13] are lbu, counters 0x130C/0x130D, tables
// D_801EA03C/40/44/48, poly offsets 0x6E0/0x780, digits[7+i]. The digit load must be
// written (pEntry + index)[0x10] (round 313): that is retail's base-first
// addu s5,v1; pEntry[index + 0x10] gives the mirrored addu and 88.47%.
// This body's register plan IS retail's - s0 = i, s1 = the slot offset (gcc CSEs every
// index * 0x87C into it), s2 = the masked index, s3 = n, s4 = the raw index - and so
// is its instruction count. The residual is ten instructions, five per half:
// (a) four mirrored counter addresses: retail "addu a0,a2,s1" before the call and
//     "addu a0,a0,s1" after it, this body "addu a0,s1,a0" and "addu v1,s1,v1";
// (b) the pPrimBuffer load takes a0 where retail has a2, so the prim base reads
//     "addiu a2,s1,2712 / addu t1,a2,a0 / addu a2,t1,a2" where retail has
//     "addiu v0,s1,2712 / addu v0,v0,a2 / addu a2,v0,a2" - the same instructions;
// (c) that prim-base pair sits at the HEAD of the if body (retail has it after the x
//     and 0x1000 stack stores), so the y load (D_801EA040) comes out before the x
//     store instead of after it.
// Measured dead ends, do not re-spend runs (all in this tree unless a round says so):
// - the slot offset in a source VARIABLE does give the base-first addus but loses the
//   whole register plan: 73.43 / 588, plus 76.25, 71.04, 70.93 and 67.48 for variants.
// - inlining the whole prim expression (no primOffset / pPrims locals), six spellings
//   including the (u32) cast and the "slot + 0xA98" grouping: 88.44 / 584 (16 bytes
//   short) down to -15..-20 points; (POLY_FT4*) (u8*) (primOffset + (u32)pPrimBuffer)
//   + ... is 82.95 / 608 with 68 differing lines.
// - embedded-assignment temps for the counter read and the prim base: 82.70 / 612;
//   the full twin shape (plus continue and a pCounter variable): 82.57 / 612; a
//   pCounter pointer local for the two pre-loop zero stores: 88.62 / 608.
// - the double-negated offset, (u8*)pPrimBuffer - -(index * MENU_SLOT_PRIM_STRIDE):
//   80.13 / 624, because the shared index turns the negation into a negu per site
//   (lever b-the-double-negation-that-buys-base-first-costs-negu-when-the-index-is-shared).
// - the offset-first cast sum for the counter stores is BYTE-IDENTICAL (round 488), and
//   so is reading the counter into a u8 local before the prim statements.
// - ROUND 632: writing all six counter sites as an ARRAY SUBSCRIPT over the product,
//   ((u8*)g_Menu->pPrimBuffer)[index * MENU_SLOT_PRIM_STRIDE + 0x130C], is
//   BYTE-IDENTICAL to the paren form - the legitimiser canonicalises it (lever
//   a-addu-index-first-is-the-legitimiser), so residual (a) is not a parenthesis
//   question and the MEM base cannot be flipped from C.
// - preset screened round 450: gcc-2.7.2-psx 85.20, 2.7.2-cdk will not compile this
//   unit, so XenoMenu260 is right and the unit needs no split.
// - two 4-minute permuter runs from this body and from a variant found only new_var
//   temporaries and one nonsense constant reuse (base 1150 -> 1050), so this is not a
//   random-edit problem. Treat the park as closed: the source shape is right and the
//   operand order is the allocator's.
// Round 646 (redo lane): un-parked and re-measured 88.60% / 600 bytes / 150 insns, retail's
// exact size and instruction count, so the body below is the best one; nothing changed.
// The two brief levers re-checked against it: (1) BLOCK BOUNDARIES cannot reach the one
// ordering residual (retail emits the prim-base pair addiu s1,0xA98 / addu after the counter
// lbu and the two stack stores, this body at the head of the if body) because primOffset and
// pPrims are two statements BEFORE the +=, so no barrier between them can move them past the
// LHS address; producing retail's order at all requires the pair inline in the argument, which
// is the round-599 spelling at 82.95 / 608. (2) the four mirrored counter addresses are
// a-addu-index-first-is-the-legitimiser: the base is a FIELD of g_Menu, and
// b-inplace-flips-pointer-base-but-hoists-mem-base measured that a pointer-local base hoists
// the pool load for exactly this shape. Park stays closed.
// Round 665 park lane (this tree): un-parked and re-measured 88.60% / 600 bytes / 150 insns
//  = retail's exact size and instruction count, exactly as the note above, so the body below
//  stays the best one. Two new screens: gcc-2.6.0 -O3 88.6 and -G0 88.6, both identical, so
//  neither the opt level nor -G0 reaches the residual. Residual, unchanged and named: the four
//  in-loop counter addresses (retail addu a0,a2,s1 base-first, this body addu a0,s1,a0) and the
//  prim-base pair sitting at the head of the if body where retail has it after the x/0x1000
//  stack stores. Both are closed levers, not unexplored ones: the COMPANION note on
//  c-pointer-from-memory-paren-sum-is-base-first names THIS function and measures the paren form
//  as unreachable when the scaled offset is a hoisted loop invariant, and round 646 measured that
//  no call or block boundary moves the prim-base pair past the LHS address. Below 99%, so the
//  permuter is not licensed here; two earlier runs found only new_var temporaries. Park closed.
// Round 687 park lane (this tree): un-parked, re-measured 88.60% / 600 bytes / 150 insns (retail's
//  exact size and count); the body below is still the best. One ROOT CAUSE is now named for both
//  residuals, and it is one cause, not two: the prim base is a source STATEMENT, so gcc computes
//  `addiu a2,s1,0xA98 / addu t1,a2,a0` at the head of the if body and the base load (a0) then dies
//  there - its last use is the counter address, so the allocator coalesces that address' own
//  destination with the base and `swap_commutative_operands_with_target` fires, printing
//  `addu a0,s1,a0` where retail (base still live for the late `addu v0,v0,a2`) has `addu a0,a2,s1`.
//  Retail's order - counter address, x, 0x1000, THEN the prim base - is only reachable if the prim
//  sum is not a statement before the +=, so one new spelling measured here: the prim base and the
//  whole `index * MENU_SLOT_PRIM_STRIDE + 0xA98` sum embedded as an argument assignment
//  `(pPrims = (u8*)((index * MENU_SLOT_PRIM_STRIDE + 0xA98) + (u32)g_Menu->pPrimBuffer))` is
//  78.44% / 604 / 151 - it does move the pair late but the frame/plan shifts and it costs one
//  instruction, so it is reverted. That closes the last statement-order route to the residual; the
//  inline-argument forms are already measured at 82.95 (round 599) and 82.70 (round 437).
// Round 713 park lane (this tree): un-parked and re-measured 88.60% / 600 bytes / 150 insns = retail's exact
//  size and count. One new spelling measured: the counter accesses as a 2-D typed index over a stride view
//  (typedef u8 MenuSlotPrims[MENU_SLOT_PRIM_STRIDE]; ((MenuSlotPrims*)g_Menu->pPrimBuffer)[index][0x130C]) is
//  BYTE-IDENTICAL to the paren form, so the MEM(base,index,scale,disp) shape does not flip the addu either and
//  residual (a) stays the legitimiser's. Below 99%, so no permuter.
// Round 733 park lane (this tree): re-measured 88.60% / 600 / 150. Same new dead spelling as func_801E6CFC's
//  round-733 note: the base-first INTEGER cast sum (*(u8*)((u32)g_Menu->pPrimBuffer + index *
//  MENU_SLOT_PRIM_STRIDE + 0x130C)) is BYTE-IDENTICAL to the paren form, so with round 488's offset-first
//  integer sum and round 713's 2-D typed index, every source order of that sum is measured and residual (a)
//  cannot be reached from C. Residual (b), the prim-base pair's position, stays closed by round 687.
// Round 758 REDO lane (this tree): un-parked and re-measured 88.60% / 600 / 150, retail's exact size and
//  count, so this body is still the best. Two fresh bodies from m2c_draft.sh, both reverted:
//  - the m2c shape (slot offset in a source VARIABLE, the base loaded into a local and kept across the
//    call) is 65.15% / 536 / 134: the counter pointer lives across the jal, the frame grows and both
//    loops lose retail's register plan - the same wall the round-318/437 slot-variable spellings hit.
//  - reading the counter into a u8 local as the FIRST statement of the if body (which the round-488
//    entry above calls BYTE-IDENTICAL - it is not) is 70.90% / 588 / 147: the value then has to survive
//    the call in a saved register, the frame grows to 0x40 with s6 and the lbu's own addu comes out
//    offset-first. So the += form (reload the counter after the call) is required, and statement order
//    cannot move the prim-base pair: the pair is emitted before the x chain because primOffset/pPrims
//    are statements, and every route that inlines them into the argument is measured at 82.9/78.4.
// Round 764 redo lane (this tree): twin port from the matched menu/main/misc11_r2_b
//  MenuDrawSlotResourceSprites (func_8002675C digit loop, near-identical retail .s) measured 82.33% / 604 /
//  151 with its pCounter/pSlot/pCount embedded-assignment idiom and 78.47 / 604 / 151 with the prims sum as
//  one integer statement; both worse than this body, so reverted. A 's32 slot = index * MENU_SLOT_PRIM_STRIDE'
//  source variable (round 318's probe recipe) is 75.59 / 568 / 142: local-alloc expands the product twice.
//  The digit of BOTH loops read into a 'u8 digit' local is score-neutral (88.60 / 600 / 150, same 44 differing
//  lines) and is kept as the realistic spelling. An empty 'do { } while (0);' between the prims sum and the
//  += is BYTE-IDENTICAL under 2.6.0 (the barrier lever does not reach a scheduling choice made inside one
//  statement). try_flags: gcc-2.7.2 88.60, gcc-2.7.2-cdk 87.77, so not a preset question.
//  Residual, unchanged from the notes above: (a) retail forms the counter address base-first (addu v1,v1,s1 /
//  addu a0,a2,s1) and this cc1 emits it index-first at all four sites; (b) the prims sum (addiu+addu) is
//  hoisted into the beq delay slot and its base takes $a0/$t1, which in turn moves the x/scale stores and
//  the y load. Both follow from (b): one register (the reloaded pPrimBuffer) has to serve the counter sum and
//  the prims sum the way retail's $a2 does. Closed by rounds 318/394/437/488/599/687/713/733 and re-measured
//  here.
/* PARK_LIVE: 88.60% 600 bytes / 150 insns, retail 600/150
void func_801E6F5C(u8 index, u8* pEntry) {
    u8* pPrims;
    s32 primOffset;
    s32 i = 0;
    s32 n;

    MenuParseNumberToDigits((pEntry + index)[0x10]);
    ((u8*)g_Menu->pPrimBuffer + index * MENU_SLOT_PRIM_STRIDE)[0x130C] = 0;
    for (; i < MENU_MP_DIGIT_COUNT; i++) {
        u8 digit = g_Menu->digits[MENU_MAX_DIGITS - MENU_MP_DIGIT_COUNT + i];

        if (digit != MENU_DIGIT_NONE) {
            primOffset = index * MENU_SLOT_PRIM_STRIDE + 0xA98;
            pPrims = (u8*)(primOffset + (u32)g_Menu->pPrimBuffer);
            ((u8*)g_Menu->pPrimBuffer + index * MENU_SLOT_PRIM_STRIDE)[0x130C] += func_8002675C(
                g_Menu->resources, digit,
                (POLY_FT4*)(pPrims + (((u8*)g_Menu->pPrimBuffer + index * MENU_SLOT_PRIM_STRIDE)[0x130C] * 0x50 + 0x6E0)),
                g_Menu->renderContext, index * 0x50 + D_801EA03C + i * 8, D_801EA040, 0x1000);
        }
    }
    n = 0;
    i = 0;
    MenuParseNumberToDigits((pEntry + index)[0x13]);
    ((u8*)g_Menu->pPrimBuffer + index * MENU_SLOT_PRIM_STRIDE)[0x130D] = 0;
    for (; i < MENU_MP_DIGIT_COUNT; ) {
        u8 digit = g_Menu->digits[MENU_MAX_DIGITS - MENU_MP_DIGIT_COUNT + i++];

        if (digit != MENU_DIGIT_NONE) {
            primOffset = index * MENU_SLOT_PRIM_STRIDE + 0xA98;
            pPrims = (u8*)(primOffset + (u32)g_Menu->pPrimBuffer);
            ((u8*)g_Menu->pPrimBuffer + index * MENU_SLOT_PRIM_STRIDE)[0x130D] += func_8002675C(
                g_Menu->resources, digit,
                (POLY_FT4*)(pPrims + (((u8*)g_Menu->pPrimBuffer + index * MENU_SLOT_PRIM_STRIDE)[0x130D] * 0x50 + 0x780)),
                g_Menu->renderContext, index * 0x50 + D_801EA044 + n * 8, D_801EA048, 0x1000);
            n++;
        }
    }
}*/
INCLUDE_ASM("asm/menu/nonmatchings/main/misc12", func_801E6F5C);









void MenuLoadSlotCharacterNameTexture(s32 index, u8* pEntry, s32 arg2) {
    RECT rect;
    u8 pairs[0x14];
    u8 text[0x18];
    u8* pKey;
    u8* pValue;
    u8* pTable;
    u8* pRow;
    u8* pBuf;
    s32 i;

    i = 0;
    pEntry += (u_char)index;
    pTable = (u8*)g_Menu->menuUnk2 + arg2 * MENU_IMAGE_CHUNK_SIZE + 0xC94;
    pValue = pairs + 1;
    pKey = pairs;
    for (; i < 0x14; i += 2) {
        pRow = pTable + pEntry[0x1C] * 0x14 + i;
        *pKey = pRow[0x24];
        pRow = pTable + pEntry[0x1C] * 0x14 + i;
        *pValue = pRow[0x25];
        if (!*pKey && !*pValue) {
            break;
        }
        pValue += 2;
        pKey += 2;
    }
    SystemDecodeGlyphCodesN((u16*)pairs, text, i / 2);
    pBuf = HeapAlloc(MENU_STRING_IMAGE_BUFFER_SIZE, 0);
    bzero(pBuf, MENU_STRING_IMAGE_BUFFER_SIZE);
    SystemRenderStringEntry(text, pBuf, 0x24, 0);
    rect.x = g_MenuSlotNameTextureX[(u_char)index].pos + 0x180;
    rect.y = g_MenuSlotNameTextureY[(u_char)index].pos;
    rect.w = 0x28;
    rect.h = FONT_LETTER_HEIGHT;
    LoadImage(&rect, (u_long*)pBuf);
    DrawSync(0);
    HeapFree(pBuf);
}
// Initializes the 16 icon quads of the shared prim buffer at 0x277C (12x16 each,
// one prim per render context) and their texture page/clut entries; drawn by
// MenuRenderString's 0x10-prim call in misc4.
#define MENU_ICON_COUNT 16
#define MENU_ICON_PRIM_OFFSET 0x277C
extern u16 g_MenuIconQuadX;
extern u16 g_MenuIconQuadY;
void MenuInitializeIconQuads(void) {
    s32 primIndex;
    s32 offset;
    s32 i;

    for (i = 0; i < MENU_ICON_COUNT; i++) {
        offset = (i * MENU_RENDER_CONTEXT_COUNT + g_Menu->renderContext) * 0x28 + MENU_ICON_PRIM_OFFSET;
        MenuInitializePolyFt4((POLY_FT4*)(offset + (u32)g_Menu->pPrimBuffer));
        ((POLY_FT4*)((i * MENU_RENDER_CONTEXT_COUNT + g_Menu->renderContext) * 0x28 + MENU_ICON_PRIM_OFFSET + (u32)g_Menu->pPrimBuffer))->x0 = g_MenuIconQuadX + i * 0xC;
        ((POLY_FT4*)((i * MENU_RENDER_CONTEXT_COUNT + g_Menu->renderContext) * 0x28 + MENU_ICON_PRIM_OFFSET + (u32)g_Menu->pPrimBuffer))->y0 = g_MenuIconQuadY;
        ((POLY_FT4*)((i * MENU_RENDER_CONTEXT_COUNT + g_Menu->renderContext) * 0x28 + MENU_ICON_PRIM_OFFSET + (u32)g_Menu->pPrimBuffer))->x1 = g_MenuIconQuadX + i * 0xC + 0xC;
        ((POLY_FT4*)((i * MENU_RENDER_CONTEXT_COUNT + g_Menu->renderContext) * 0x28 + MENU_ICON_PRIM_OFFSET + (u32)g_Menu->pPrimBuffer))->y1 = g_MenuIconQuadY;
        ((POLY_FT4*)((i * MENU_RENDER_CONTEXT_COUNT + g_Menu->renderContext) * 0x28 + MENU_ICON_PRIM_OFFSET + (u32)g_Menu->pPrimBuffer))->x2 = g_MenuIconQuadX + i * 0xC;
        ((POLY_FT4*)((i * MENU_RENDER_CONTEXT_COUNT + g_Menu->renderContext) * 0x28 + MENU_ICON_PRIM_OFFSET + (u32)g_Menu->pPrimBuffer))->y2 = g_MenuIconQuadY + 0x10;
        ((POLY_FT4*)((i * MENU_RENDER_CONTEXT_COUNT + g_Menu->renderContext) * 0x28 + MENU_ICON_PRIM_OFFSET + (u32)g_Menu->pPrimBuffer))->x3 = g_MenuIconQuadX + i * 0xC + 0xC;
        ((POLY_FT4*)((i * MENU_RENDER_CONTEXT_COUNT + g_Menu->renderContext) * 0x28 + MENU_ICON_PRIM_OFFSET + (u32)g_Menu->pPrimBuffer))->y3 = g_MenuIconQuadY + 0x10;
        ((POLY_FT4*)((i * MENU_RENDER_CONTEXT_COUNT + g_Menu->renderContext) * 0x28 + MENU_ICON_PRIM_OFFSET + (u32)g_Menu->pPrimBuffer))->u0 = i * 0x10;
        ((POLY_FT4*)((i * MENU_RENDER_CONTEXT_COUNT + g_Menu->renderContext) * 0x28 + MENU_ICON_PRIM_OFFSET + (u32)g_Menu->pPrimBuffer))->v0 = 0xF0;
        ((POLY_FT4*)((i * MENU_RENDER_CONTEXT_COUNT + g_Menu->renderContext) * 0x28 + MENU_ICON_PRIM_OFFSET + (u32)g_Menu->pPrimBuffer))->u1 = i * 0x10 + 0xC;
        ((POLY_FT4*)((i * MENU_RENDER_CONTEXT_COUNT + g_Menu->renderContext) * 0x28 + MENU_ICON_PRIM_OFFSET + (u32)g_Menu->pPrimBuffer))->v1 = 0xF0;
        ((POLY_FT4*)((i * MENU_RENDER_CONTEXT_COUNT + g_Menu->renderContext) * 0x28 + MENU_ICON_PRIM_OFFSET + (u32)g_Menu->pPrimBuffer))->u2 = i * 0x10;
        ((POLY_FT4*)((i * MENU_RENDER_CONTEXT_COUNT + g_Menu->renderContext) * 0x28 + MENU_ICON_PRIM_OFFSET + (u32)g_Menu->pPrimBuffer))->v2 = 0xFF;
        ((POLY_FT4*)((i * MENU_RENDER_CONTEXT_COUNT + g_Menu->renderContext) * 0x28 + MENU_ICON_PRIM_OFFSET + (u32)g_Menu->pPrimBuffer))->u3 = i * 0x10 + 0xC;
        ((POLY_FT4*)((i * MENU_RENDER_CONTEXT_COUNT + g_Menu->renderContext) * 0x28 + MENU_ICON_PRIM_OFFSET + (u32)g_Menu->pPrimBuffer))->v3 = 0xFF;
        // The index needs a temp: a plain address expression folds to index-first addu.
        ((POLY_FT4*)((u8*)g_Menu->pPrimBuffer + (primIndex = (i * MENU_RENDER_CONTEXT_COUNT + g_Menu->renderContext) * 0x28) + MENU_ICON_PRIM_OFFSET))->tpage =
            GetTPage(0, 0, 0x140, 0x80);
        ((POLY_FT4*)((u8*)g_Menu->pPrimBuffer + (primIndex = (i * MENU_RENDER_CONTEXT_COUNT + g_Menu->renderContext) * 0x28) + MENU_ICON_PRIM_OFFSET))->clut =
            GetClut(0, 0x1C0);
    }
}
void MenuDrawCharacterSlots(s32 arg0) {
    s32 i = 0;
    u32 offset = 0;
    u8* pEntry;

    pEntry = (u8*)g_Menu->menuUnk2 + arg0 * MENU_IMAGE_CHUNK_SIZE + 0xC94;
    func_801E61B0();
    for (; i < MAX_PARTY_MEMBERS; i++) {
        if (*(pEntry + i + 0x1C) != CHARACTER_ID_NONE) {
            ((u8*)g_Menu->pPrimBuffer + offset)[MENU_SLOT_PRIM_ENABLED] = 1;
            MenuDrawSlotSprite(i, pEntry);
            MenuDrawSlotResourceSprites(i, pEntry);
            func_801E6CFC(i, pEntry);
            func_801E6F5C(i, pEntry);
            MenuLoadSlotCharacterNameTexture((u_char)i, pEntry, arg0);
        } else {
            ((u8*)g_Menu->pPrimBuffer + offset)[MENU_SLOT_PRIM_ENABLED] = 0;
        }
        ((u8*)g_Menu->pPrimBuffer + offset)[MENU_SLOT_PRIM_CONTEXT] = (u_char)g_Menu->renderContext;
        offset += MENU_SLOT_PRIM_STRIDE;
    }
    MenuBuildPlayTimePrims(pEntry);
    MenuInitializeIconQuads();
}

void MenuUpdateCharacterWindow(s32 arg0, u_char arg1) {
    MenuClearGlyphTexture();
    if (arg0 != MENU_SLOT_NONE) {
        if (arg1 != 0) {
            MenuDrawCharacterSlots(arg0);
            MenuBuildGlyphTexture(arg0);
            ((u8*)g_Menu->pPrimBuffer)[0x2DBC] = 1;
        } else {
            MenuBuildGlyphTexture(arg0);
            ((u8*)g_Menu->pPrimBuffer)[0x2DBC] = 0;
        }
        g_Menu->pManager->characterWindowBuilt = 1;
    }
}
INCLUDE_ASM("asm/menu/nonmatchings/main/misc12", func_801E78C8);

// Parked: 91.06% at retail's EXACT size (904 bytes / 226 insns; the park before it
// was 88.39 / 900 / 225). Retail's shape, all of which this body already emits: the
// entry-block hoist s7 = s0 + 2 is the texture RECT's y address (pTextureY), the y
// store goes through it and LoadImage's RECT argument is derived from it,
// addiu a0,s7,-2, so the RECT base needs no register inside the loop.
// THE WHOLE RESIDUAL IS THE CALLEE-SAVED HAND-OUT, at retail's exact size and insn
// count (212 differing lines, every one a register rename). Retail hands out
// s0 = pTextureRect (REUSED as uv) s1 = pClut (REUSED as uvBase) s2 = index s3 = i
// s4 = the 0x80 stride s5 = the chunk base s6 = shouldClear s7 = pTextureY; this
// body gets uv = s0 index = s1 i = s2 stride = s3 pClut = s4 s5 s6 s7. Read this
// round off the unit's own cc1 dumps (cpp the .i, then cc1 with -da -dl -dg): the
// hand-out order is exactly floor_log2(refs)*refs/live - index 30 refs/173 insns =
// 0.690, i 9/48 = 0.551, pTextureRect 15/89 = 0.500, pClut 7/51 = 0.269, chunk 4/45
// = 0.174, shouldClear 5/105 = 0.094, pTextureY 5/118 = 0.084 - so the one register
// that has to move is pClut, from 5th to 2nd, i.e. above index, and at 7 refs that
// needs a live range under 19 insns. Retail's own la for it sits in the entry block
// (0x22910) and its last use is LoadImage after memmove, so no statement position
// retail's stream allows gets there; a 226-instruction body at retail's size has no
// source handle on this rotation, hence the park.
// Re-measured this round, so it is not re-tried: one reused RECT* pRect for BOTH
// rects (it does become a call-crossing allocno, since LoadImage takes it after
// memmove, and does get a callee-saved register) -> 85.38 / 904 / 226, pRect = s2
// after index and i, exactly the old park's number.
// Dead ends carried over, all still true: two RECT pointer locals with
// LoadImage(pTextureRect) or LoadImage((RECT*)pTextureRect) -> 228 / 912 with a
// ninth saved register; pClutRect's la left at the top -> 88.98; moving that la
// below the texture w/h stores (retail's la order) is what took 88.98 to 91.06 and
// cut differing lines 260 -> 212; the three-part INCOMPLETE ARRAY extern spelling
// of the 0x801EA8C4 block is required (a struct view folds to one la, 89.73 / 892 /
// 223); the rect x expression must stay index * 4 + 0x140 - (index / 0x10) * 0x40;
// the preset is not the cause (2.7.2 80.35, 2.7.2-cdk 79.11); one uv-style local
// shared by the loop and all six switch arms rotates the whole plan (78.99 / 936).
// Round 772 (this tree): un-parked, re-measured 91.06% / 904 / 226 again, then read the unit's own
// cc1 allocator dumps (-da -dl -dg on build/src/menu/main/misc12.c.i with tools/gcc-2.6.0-psx/cc1
// -O2 -G8). The hand-out is ONE allocno out of place, not a whole-plan rotation: -dg dispositions
// give s0 = the RECT pointer (pseudo 73, block-local in the entry block, plus 78 = the texture
// rect, 15 refs/89), s1 = index (71, 30/173), s2 = i (79, 9/54), s3 = the 0x80 stride (363, 7/31),
// s4 = pClut (77, 7/51), s5 = chunk (128, 4/51), s6 = shouldClear (80, QI 5/105), s7 = pTextureY
// (76, 5/118); retail is the same list with pClut SECOND (s1) and index/i/stride each one lower.
// Retail reuses s0 for pTextureRect -> pClutRect -> uv and s1 for pClut -> uvBase, which this body
// already reproduces (78 and 73 both land in $s0), so the only value that has to move is pClut and
// the -dg position list is 116 324 74 330 71 78 79 363 319 [77] 84 341 82 128 80 72 76 75 - i.e.
// it is 10th of 18 and must overtake index (30 refs / 173 insns = 0.694) at its own fixed 51-insn
// range, which needs ~16 references (7 gives 0.269) against a stream of three uses. Quotient-closed,
// not spelling-closed: park, do not re-open on a source-shape hunch.

/* PARK_LIVE: 91.06% 904 bytes / 226 insns, retail 904/226
void func_801E78C8(s32 index) {
    RECT* pTextureRect;
    RECT* pClutRect;
    SystemMenu* pMenu;
    u8* pClut;
    u16* pTextureY;
    s32 uvBase;
    s32 uv;
    s32 i;
    u_char shouldClear;

    shouldClear = 1;
    pTextureRect = D_801EA8E4;
    pClut = D_801EA8C4;
    pTextureY = &pTextureRect->y;
    pTextureRect->x = index * 4 + 0x140 - (index / 0x10) * 0x40;
    D_801EA8E4[0].w = 4;
    D_801EA8E4[0].h = 0x10;
    pClutRect = D_801EA8EC;
    pClutRect->x = index * 0x10;
    D_801EA8EC[0].y = index / 0x10 + 0x1C1;
    D_801EA8EC[0].w = 0x10;
    D_801EA8EC[0].h = 1;
    memmove(pClut, &g_Menu->menuUnk2->chunks[index].pad0[0x60], 0x20);
    LoadImage(pClutRect, (u_long*)pClut);
    DrawSync(0);
    for (i = 0; i < 3; i++) {
        uvBase = (index / 0x10) * 0x10;
        uv = uvBase + 0x80;
        *pTextureY = i * 0x20 + uv;
        LoadImage((RECT*)(pTextureY - 1), (u_long*)&g_Menu->menuUnk2->chunks[index].pad0[0x80 + i * 0x80]);
        DrawSync(0);
    }
    pMenu = g_Menu;
    switch (pMenu->menuUnk2->chunks[index].pad0[2]) {
        case 0x11:
            ((s32*)pMenu->menuUnk2->records[index].unk0)[0] = uv;
            ((s32*)pMenu->menuUnk2->records[index].unk0)[1] = uv;
            ((s32*)pMenu->menuUnk2->records[index].unk0)[2] = uv;
            ((s32*)pMenu->menuUnk2->records[index].unk0)[3] = uv;
            ((s32*)pMenu->menuUnk2->records[index].unk0)[4] = uv;
            shouldClear = 0;
            ((s32*)pMenu->menuUnk2->records[index].unk0)[5] = uv;
            break;
        case 0x12:
            ((s32*)pMenu->menuUnk2->records[index].unk0)[0] = uv;
            ((s32*)pMenu->menuUnk2->records[index].unk0)[1] = uvBase + 0xA0;
            ((s32*)pMenu->menuUnk2->records[index].unk0)[2] = uv;
            ((s32*)pMenu->menuUnk2->records[index].unk0)[3] = uvBase + 0xA0;
            ((s32*)pMenu->menuUnk2->records[index].unk0)[4] = uv;
            shouldClear = 0;
            ((s32*)pMenu->menuUnk2->records[index].unk0)[5] = uvBase + 0xA0;
            break;
        case 0x13:
            ((s32*)pMenu->menuUnk2->records[index].unk0)[0] = uv;
            ((s32*)pMenu->menuUnk2->records[index].unk0)[1] = uvBase + 0xA0;
            ((s32*)pMenu->menuUnk2->records[index].unk0)[2] = uvBase + 0xC0;
            ((s32*)pMenu->menuUnk2->records[index].unk0)[3] = uv;
            ((s32*)pMenu->menuUnk2->records[index].unk0)[4] = uvBase + 0xA0;
            shouldClear = 0;
            ((s32*)pMenu->menuUnk2->records[index].unk0)[5] = uvBase + 0xC0;
            break;
    }
    g_MenuCardSlotTotals[index / 0x10] += g_Menu->menuUnk2->chunks[index].pad0[3];
    if (shouldClear) {
        g_Menu->menuUnk2->records[index].unk58 = 0;
    }
}*/

static inline void MenuSetSystemPalette(void* pPrim, u8 flag) {
    POLY_FT4* pPoly = pPrim;
    pPoly->clut = flag ? g_SystemPalette2 : g_SystemPalette1;
}

void MenuSetStringPrimitives(MenuString* pStringList, s32 index, s32 yOffset, s32 flags) {
    u8 color;
    s32 i;
    POLY_FT4* pPoly;
    // Load-bearing copy: reading `flags` directly costs this function its callee-saved
    // assignment (the loop counter and the attribute word trade registers).
    u32 attr = flags;

    for (i = 0; i < MENU_RENDER_CONTEXT_COUNT; i++) {
        pPoly = &pStringList->polys[i];
        color = 0;

        MenuInitializePolyFt4(pPoly);

        if (!(attr & 0xFF)) {
            pStringList->palette = (index & 1);
            setTPage(pPoly, 0, 0, 0x140, 0);

            #define texCoordV  (((index + yOffset) / 4) * MENU_FONT_LETTER_HEIGHT)
            #define texCoordU  (((index / 2) & 1) << 7)
            setUV4(
                pPoly,
                texCoordU,                      texCoordV,
                texCoordU + pStringList->width, texCoordV,
                texCoordU,                      texCoordV + MENU_FONT_LETTER_HEIGHT,
                texCoordU + pStringList->width, texCoordV + MENU_FONT_LETTER_HEIGHT
            );
            #undef texCoordV
            #undef texCoordU
        } else {
            if (!(attr & 0x80)) {
                color = 0x20;
                SetSemiTrans(pPoly, 1);
                setRGB0(pPoly, color, color, color);
            }

            pStringList->palette = (attr & 0x7F) + 0xFF;
            setTPage(pPoly, 0, 0, 0x180, 0x80);
            pPoly->tpage = color | pPoly->tpage;

            #define texCoordU ((index & 1) * 0x60)
            #define texCoordV (((index / 2) * MENU_FONT_LETTER_HEIGHT) + yOffset)
            setUV4(
                pPoly,
                texCoordU,                      texCoordV,
                texCoordU + pStringList->width, texCoordV,
                texCoordU,                      texCoordV + MENU_FONT_LETTER_HEIGHT,
                texCoordU + pStringList->width, texCoordV + MENU_FONT_LETTER_HEIGHT
            );
            #undef texCoordV
            #undef texCoordU
        }

        MenuSetSystemPalette(pPoly, pStringList->palette);
    }
    pStringList->hasVertices = 0;
}
void MenuUploadStringTextures(MenuString* pStringList, u_char* pStringIdList, s32 yOffset, s32 count) {
    RECT* pRect;
    s32 i;
    s32 index;

    for (i = 0; i < count; i += 2) {
        index = i;
        pStringList[index].width = SystemRenderStringEntry(GetStringEntry(g_Menu->pStringBank, pStringIdList[index]),
            g_Menu->titleStrings[0].pVramBuffer, 0x18, 0);
        pRect = &pStringList[index].vramDest;
        pStringList[index + 1].width = SystemRenderStringEntry(GetStringEntry(g_Menu->pStringBank, pStringIdList[index + 1]),
            g_Menu->titleStrings[0].pVramBuffer, 0x18, 1);
        pStringList[index].vramDest.x = ((index / 2) & 1) * 0x20 + 0x140;
        pStringList[index].vramDest.y = ((index + yOffset) / 4) * FONT_LETTER_HEIGHT;
        pStringList[index].vramDest.w = 0x1C;
        pStringList[index].vramDest.h = FONT_LETTER_HEIGHT;
        pStringList[index + 1].vramDest = pStringList[index].vramDest;
        MenuSetStringPrimitives(&pStringList[index], index, yOffset, 0);
        MenuSetStringPrimitives(&pStringList[index + 1], index + 1, yOffset, 0);
        LoadImage(pRect, g_Menu->titleStrings[0].pVramBuffer);
        DrawSync(0);
    }
}
void MenuLoadStringsFromIds(u_char count, MenuString* pStringList, u_char* pStringIdList, void* pUnused) {
    MenuUploadStringTextures(pStringList, pStringIdList, 4, count);
}

void MenuClearBytes(u_char count, u_char* pBuffer) {
    s32 end;

    if (count != 0) {
        end = count + (s32)pBuffer;
        do {
            *pBuffer++ = 0;
        } while ((s32)pBuffer < end);
    }
}
extern u32 g_MenuCursorXPositions[]; // Cursor x positions
extern s32 g_MenuCursorYPositions[]; // Cursor y positions
extern u32 g_MenuRowQuadMode1Xs[];
extern u32 g_MenuRowQuadMode1Y[];
extern u32 g_MenuRowQuadMode2Xs[];
extern u32 g_MenuRowQuadMode2Ys[];
extern u32 g_MenuRowQuadMode3Ys[];
extern u32 g_MenuRowQuadMode6Xs[];
extern u32 g_MenuRowQuadMode6Ys[];
void MenuSetQuadVertices(SVECTOR* pVertices, u16 x, u16 y, u16 width, u16 height);

void MenuSetRowQuadVertices(s32 count, MenuString* pRows, u8* pStringIds, u32* pXOffsets, u8* pFlags, u_char row,
    u_char col, u_char mode) {
    s32 offset = 0;

    switch (mode) {
    case 0:
        MenuClearBytes(count, pFlags);
        (pRows[row].polys + g_Menu->renderContext)->x0 = g_MenuCursorXPositions[col + row] + (pXOffsets[row] + 0x16);
        (pRows[row].polys + g_Menu->renderContext)->y0 = g_MenuCursorYPositions[col + row] - 0x22;
        (pRows[row].polys + g_Menu->renderContext)->x1 = (u16)(g_MenuCursorXPositions[col + row] + 0x16) + pXOffsets[row] + pRows[row].width;
        (pRows[row].polys + g_Menu->renderContext)->y1 = g_MenuCursorYPositions[col + row] - 0x22;
        (pRows[row].polys + g_Menu->renderContext)->x2 = g_MenuCursorXPositions[col + row] + (pXOffsets[row] + 0x16);
        (pRows[row].polys + g_Menu->renderContext)->y2 = g_MenuCursorYPositions[col + row] - 0x15;
        (pRows[row].polys + g_Menu->renderContext)->x3 = (u16)(g_MenuCursorXPositions[col + row] + 0x16) + pXOffsets[row] + pRows[row].width;
        (pRows[row].polys + g_Menu->renderContext)->y3 = g_MenuCursorYPositions[col + row] - 0x15;
        break;
    case 1:
        MenuSetQuadVertices(pRows[row].vertices, g_MenuRowQuadMode1Xs[row], g_MenuRowQuadMode1Y[0], pRows[row].width, MENU_ROW_QUAD_HEIGHT);
        break;
    case 5:
        offset = 8;
        // fallthrough
    case 2:
        MenuSetQuadVertices(pRows[row].vertices, g_MenuRowQuadMode2Xs[offset + row], g_MenuRowQuadMode2Ys[col], pRows[row].width, MENU_ROW_QUAD_HEIGHT);
        break;
    case 3:
        MenuSetQuadVertices(pRows[row].vertices, 0x18, g_MenuRowQuadMode3Ys[col], pRows[row].width, MENU_ROW_QUAD_HEIGHT);
        break;
    case 4:
        (pRows[row].polys + g_Menu->renderContext)->x0 = 0x4C;
        (pRows[row].polys + g_Menu->renderContext)->y0 = 0x12;
        (pRows[row].polys + g_Menu->renderContext)->x1 = pRows->width + 0x4C;
        (pRows[row].polys + g_Menu->renderContext)->y1 = 0x12;
        (pRows[row].polys + g_Menu->renderContext)->x2 = 0x4C;
        (pRows[row].polys + g_Menu->renderContext)->y2 = 0x1F;
        (pRows[row].polys + g_Menu->renderContext)->x3 = pRows->width + 0x4C;
        (pRows[row].polys + g_Menu->renderContext)->y3 = 0x1F;
        break;
    case 6:
        MenuSetQuadVertices(pRows[row].vertices, g_MenuRowQuadMode6Xs[row], g_MenuRowQuadMode6Ys[row], pRows[row].width, MENU_ROW_QUAD_HEIGHT);
        break;
    }
    pRows[row].renderContext = g_Menu->renderContext;
    pFlags[row] = 1;
}
void MenuRenderFrame(void);

void MenuRevealSelectionMenu(s32 count, s32* pEntries) {
    s32 i;
    s32 j;

    g_Menu->pSelectionMenu->isDisabled = 0;
    g_Menu->pSelectionMenu->isDisabledRendered = 0;
    g_Menu->pManager->shouldRenderSelectionMenu = 1;
    for (i = 1; i <= count; i++) {
        if (i != count) {
            g_Menu->pSelectionMenu->numCursors = 0;
            for (j = 0; j < i; j++) {
                g_Menu->pSelectionMenu->numCursors = func_8002675C(g_Menu->resources, pEntries[j * 2],
                    &g_Menu->pSelectionMenu->polysCursors[g_Menu->pSelectionMenu->numCursors * 2],
                    g_Menu->renderContext, MENU_CHOICE_PRIM_X, MENU_CHOICE_PRIM_Y, 0x1000) + g_Menu->pSelectionMenu->numCursors;
            }
            g_Menu->pSelectionMenu->cursorsRenderCtx = g_Menu->renderContext;
        }
        g_Menu->pSelectionMenu->numTexts = 0;
        if (i != 1) {
            for (j = 0; j < i - 1; j++) {
                g_Menu->pSelectionMenu->numTexts = func_8002675C(g_Menu->resources, pEntries[j * 2 + 1],
                    &g_Menu->pSelectionMenu->polysTexts[g_Menu->pSelectionMenu->numTexts * 2],
                    g_Menu->renderContext, MENU_CHOICE_PRIM_X, MENU_CHOICE_PRIM_Y, 0x1000) + g_Menu->pSelectionMenu->numTexts;
            }
            g_Menu->pSelectionMenu->textsRenderCtx = g_Menu->renderContext;
        }
        for (j = 0; j < 2; j++) {
            MenuRenderFrame();
        }
    }
}

// Triage r111: BUILDS, real score 99.79%, 688 bytes = retail's size. Only g_MenuSubMenuChoiceIds / g_MenuSubMenuChoiceIds+4 base order is left; a typed 2-word struct view is WRONG (retail's index math is the flat s32[] one: sll i,1 + sll (sel+choice),3 + addu + sll 2).
/* PARK_LIVE: 99.79% 688 bytes / 172 insns, retail 688/172
   Best: 99.79% (688 bytes, exact instruction multiset, only the two table
   bases swap). The missing structural piece: loop 2's guard tests the CURSOR
   word of the same entry, not the text word -- retail compares
   g_MenuSubMenuChoiceIds[idx] (computed off s4) but passes g_MenuSubMenuChoiceIds[idx+1] to
   func_8002675C. That is why retail keeps the byte offset in a register and
   materialises the second base once in the entry block as `addiu s5,s4,4`.
   What is left is only how the two bases are formed: retail has
   lui/addiu of g_MenuSubMenuChoiceIds into s4 then `addiu s5,s4,4`; this body has
   lui/addiu of g_MenuSubMenuChoiceIds+4 into s5 then `addiu s4,s5,-4`. Two pointer locals
   (`pCursor = g_MenuSubMenuChoiceIds; pText = pCursor + 1;` or the +1 form) get the right
   pair but gcc then hoists both inits to the top of the entry block, ahead of
   the s2/s1/s3 saves (88.09%); initialising pText inside the outer loop gives
   90.16%. Swapping the pText init between the two unk354 stores does not
   change the order either.
   Round 104: forcing the base-first pair with two pointer locals
   (`pCursor = g_MenuSubMenuChoiceIds; pText = pCursor + 1;` and pCursor[] reads in both
   loops) DOES give retail's s4 = &g_MenuSubMenuChoiceIds + addiu s5,s4,4, but it drops to
   88.09%: the invariant then hoists to the very top of the entry block, ahead of
   the li/andi saves and the 0x1400 store, instead of sitting between the two
   0x354 stores. Moving the assignment between the stores in the source changes
   nothing (still 88.09). Permuter 3 min from the 99.79% body: no gain. So the
   99.79% body below is the best one; what is left is only which of
   g_MenuSubMenuChoiceIds / g_MenuSubMenuChoiceIds+4 gcc materialises first.
   Round 113 (measured): the pair DIRECTION is solvable, the PROLOGUE order is
   the wall. Two pointer locals in every spelling tried (`pCursor = g_MenuSubMenuChoiceIds;
   pText = pCursor + 1;`, `pText = &g_MenuSubMenuChoiceIds[1]`, `(s32*)((u8*)pCursor + 4)`,
   the two inits swapped, an empty do/while after the pair) all give retail's
   exact pair (la s4 = g_MenuSubMenuChoiceIds then addu s5,s4,4) and all land on 88.09%,
   because gcc emits BOTH invariants at the head of the entry block, ahead of the
   remaining saves: sw s2 / li s2 / la s4 / sw s5 / addu s5,s4,4 / sw ra / sw s3
   / sw s1 / sw s0 / lw v0,852. One address local keeps retail's order (its init
   is scheduled into the lw 852 delay slot) but can only derive the OTHER base:
   loop-1 base as `pCursor[idx]` with the text access inline (`pCursor[idx + 1]`,
   `g_MenuSubMenuChoiceIds[idx + 1]`) or both as symbols (`g_MenuSubMenuChoiceTextIds[idx]`) drops s5
   entirely - 86.67% and 91.27%, 680 bytes. Permuter 4 min from the 99.79% body:
   no gain. Next lever: something that stops the entry block from being the
   loop preheader, so the hoisted pair lands after the stores.
   Round 112: the inline `g_MenuSubMenuChoiceIds[idx + 1]` form (no pText local) makes gcc
   form a second full lui/addiu of g_MenuSubMenuChoiceTextIds in loop 2's preheader (91.84%), and
   a single pointer local folds to the symbol the same way. Confirmed the two
   pointer locals give retail's exact pair (`lui/addiu s4` + `addiu s5,s4,4`) but
   88.09% because both invariants are emitted inside the prologue save region;
   adding a live `u_char sel = selected;` copy does not move them.
   Round 114 (measured, 8 shapes). The anchor direction follows reload_cse:
   whichever table address is materialised FIRST in the RTL survives as the
   `la` and the other becomes `addiu <other>,<that>,+-4`. Baseline body anchors
   g_MenuSubMenuChoiceIds+4 (s5) so the cursor base is `addiu s4,s5,-4`. Whenever a SECOND
   live pointer local exists (dependent `pText = pCursor + 1`, two independent
   ones, two `u8*` ones, either source order, with or without a do/while) the
   pair is right (`la s4,g_MenuSubMenuChoiceIds` + `addiu s5,s4,4`) but the `la` is emitted
   inside the save region (right after `sw s4`) instead of retail's slot after
   `lw v0,852`, so 88.09% (688 bytes). Moving both inits inside the outer loop
   so loop.c hoists them gives the same split (`la` in the save region,
   `addu s5,s4,4` in retail's slot) at 88.16%. With one local (this body) the
   save order is retail's exactly and the pair lands in retail's slots.
   Left to solve: which of `la g_MenuSubMenuChoiceIds` / `la g_MenuSubMenuChoiceIds+4` is emitted first
   without displacing it into the save region.
   Round 285: a 4-minute permuter run from the one-local body found nothing
   (PERMUTER_NONE base=35 best=35, 1784 iterations), and moving the single
   `pText = g_MenuSubMenuChoiceIds + 1;` init inside the outer loop (so loop.c hoists it)
   changes nothing: 99.79%, 688 bytes, same two slots. The hoisted loop-1 base invariant
   is still materialised after that statement, so the +4 form anchors either way.
*/
// Round 546 (audit pick, own preset XenoMenu260 = gcc 2.6.0): re-measured the stored body at
// 99.79%, 688 bytes = retail's, 172 insns, and the ONLY residual is the three-insn anchor
// pair: retail materialises lui s4,%hi(g_MenuSubMenuChoiceIds) / addiu s4,s4,%lo and then
// derives addiu s5,s4,4, while this body materialises base+4 into s5 and derives
// addiu s4,s5,-4 (both groups in retail's two lw 0x354 delay slots). Re-measured the two
// alternates this round: the twin ShopMenuInitializeSubmenu spelling with `+ 1` inline in
// loop 2's index (no pointer local) = 91.84% / 692 bytes / 173 insns, because gcc 2.6.0
// does NOT share the base here and emits a second full lui/addiu of base+4 in loop 2's
// preheader; the two pointer-local form (pIds = g_MenuSubMenuChoiceIds; pText = pIds + 1;)
// = 88.09% / 688 bytes, retail's exact pair but with the saves reordered and the pair
// emitted inside the save region (right after sw s4) instead of in the two lw 0x354 delay
// slots. Third permuter run from this body (4 min, -j 2): PERMUTER_NONE base=35 best=35,
// 1563 iterations. So the residual is the reload_cse anchor direction coupled to the
// allocno set: one address local keeps retail's placement and save order but can only
// anchor on base+4; any second live address local anchors correctly and moves the pair
// into the prologue. Do not re-run the twin port or the two-local form.
// Round 649 (twin-port lane, XenoMenu260): re-measured the stored body at 99.79% / 688 bytes, 172 insns
// = retail's, saves and the two `lw 0x354` slots exact; the only residual is still the anchor pair
// (retail: lui/addiu of g_MenuSubMenuChoiceIds into s4, then addiu s5,s4,4; this body: lui/addiu of
// sym+4 folded into %lo into s5, then addiu s4,s5,-4). Two spellings measured this lane, both worse and
// both informative: pIds = g_MenuSubMenuChoiceIds; pText = pIds + 1; with pIds read in loop 1 and the
// pText init at the top of loop 2's body is 87.77% / 688 bytes / 172 insns and it DOES flip the anchor
// (la s5 = sym, then addiu s2,s5,4), but the +4 add is hoisted only to loop 2's preheader instead of the
// entry block and the saves reorder; the same with the pText init in the outer body before loop 2 is
// 87.65% / 684 / 171. So the direction flip and the entry-block placement are separable: retail needs the
// +4 hoisted out of the OUTER loop while the source keeps it derived from the base, which cc1 2.6.0 will
// not do once the base is a live local. Do not re-run either spelling.
/*
void func_801E86C8(u_char selected) {
    s32 i;
    s32 n;
    s32 allValid;
    s32* pText;

    allValid = 1;
    g_Menu->pSubmenuPrims->polys0PrimCount = 0;
    g_Menu->pSubmenuPrims->polys500PrimCount = 0;
    g_Menu->pManager->shouldRenderSubmenuStrings = 1;
    pText = g_MenuSubMenuChoiceIds + 1;
    for (n = 1; n < 5; n++) {
        g_Menu->pSubmenuPrims->polys0PrimCount = 0;
        g_Menu->subMenuNumChoices = 0;
        for (i = 0; i < n; i++) {
            if (g_MenuSubMenuChoiceIds[(selected + g_Menu->mainMenuChoice) * 8 + i * 2] != 0xFFFF) {
                g_Menu->pSubmenuPrims->polys0PrimCount = func_8002675C(g_Menu->resources,
                    g_MenuSubMenuChoiceIds[(selected + g_Menu->mainMenuChoice) * 8 + i * 2],
                    &g_Menu->pSubmenuPrims->polys0[g_Menu->pSubmenuPrims->polys0PrimCount * 2],
                    g_Menu->renderContext, 0xA0, 0x96, 0x1000) + g_Menu->pSubmenuPrims->polys0PrimCount;
                g_Menu->subMenuNumChoices++;
            } else {
                allValid = 0;
            }
        }
        g_Menu->pSubmenuPrims->polys0RenderCtx = g_Menu->renderContext;
        if (allValid) {
            for (i = 0; i < 2; i++) {
                MenuRenderFrame();
            }
        }
        g_Menu->pSubmenuPrims->polys500PrimCount = 0;
        for (i = 0; i < n; i++) {
            if (g_MenuSubMenuChoiceIds[(selected + g_Menu->mainMenuChoice) * 8 + i * 2] != 0xFFFF) {
                g_Menu->pSubmenuPrims->polys500PrimCount = func_8002675C(g_Menu->resources,
                    pText[(selected + g_Menu->mainMenuChoice) * 8 + i * 2],
                    &g_Menu->pSubmenuPrims->polys500[g_Menu->pSubmenuPrims->polys500PrimCount * 2],
                    g_Menu->renderContext, 0xA0, 0x96, 0x1000) + g_Menu->pSubmenuPrims->polys500PrimCount;
            }
        }
        g_Menu->pSubmenuPrims->polys500RenderCtx = g_Menu->renderContext;
        if (allValid) {
            for (i = 0; i < 2; i++) {
                MenuRenderFrame();
            }
        }
    }
}*/
INCLUDE_ASM("asm/menu/nonmatchings/main/misc12", func_801E86C8);



void MenuSetSelectionMenuPrims(u_char count, u_char selected, s32* pEntries) {
    s32 i;
    u32 index;

    g_Menu->pSelectionMenu->numCursors = 0;
    g_Menu->pSelectionMenu->numTexts = 0;
    for (i = 0; i < count; i++) {
        if (i == selected) {
            index = pEntries[i * 2] + MENU_SELECTED_RESOURCE_OFFSET;
        } else {
            index = pEntries[i * 2];
        }
        g_Menu->pSelectionMenu->numCursors = func_8002675C(g_Menu->resources, index,
            &g_Menu->pSelectionMenu->polysCursors[g_Menu->pSelectionMenu->numCursors * 2],
            g_Menu->renderContext, MENU_CHOICE_PRIM_X, MENU_CHOICE_PRIM_Y, 0x1000) + g_Menu->pSelectionMenu->numCursors;
        g_Menu->pSelectionMenu->numTexts = func_8002675C(g_Menu->resources, pEntries[i * 2 + 1],
            &g_Menu->pSelectionMenu->polysTexts[g_Menu->pSelectionMenu->numTexts * 2],
            g_Menu->renderContext, MENU_CHOICE_PRIM_X, MENU_CHOICE_PRIM_Y, 0x1000) + g_Menu->pSelectionMenu->numTexts;
    }
    g_Menu->pSelectionMenu->cursorsRenderCtx = g_Menu->renderContext;
    g_Menu->pSelectionMenu->textsRenderCtx = g_Menu->renderContext;
    MenuMovePointerCursor(selected, 1);
    g_Menu->pManager->shouldRenderPointerCursor = 1;
}
void MenuSetSubMenuChoicePrims(u_char selected) {
    s32 i;
    u32 index;

    g_Menu->pSubmenuPrims->polys0PrimCount = 0;
    g_Menu->pSubmenuPrims->polys500PrimCount = 0;
    for (i = 0; i < g_Menu->subMenuNumChoices; i++) {
        if (i == g_Menu->subMenuChoice) {
            index = g_MenuSubMenuChoiceIds[(selected + g_Menu->mainMenuChoice) * 8 + i * 2] + MENU_SELECTED_RESOURCE_OFFSET;
        } else {
            index = g_MenuSubMenuChoiceIds[(selected + g_Menu->mainMenuChoice) * 8 + i * 2];
        }
        g_Menu->pSubmenuPrims->polys0PrimCount = func_8002675C(g_Menu->resources, index,
            &g_Menu->pSubmenuPrims->polys0[g_Menu->pSubmenuPrims->polys0PrimCount * 2],
            g_Menu->renderContext, MENU_CHOICE_PRIM_X, MENU_CHOICE_PRIM_Y, 0x1000) + g_Menu->pSubmenuPrims->polys0PrimCount;
        g_Menu->pSubmenuPrims->polys500PrimCount = func_8002675C(g_Menu->resources,
            g_MenuSubMenuChoiceTextIds[(selected + g_Menu->mainMenuChoice) * 8 + i * 2],
            &g_Menu->pSubmenuPrims->polys500[g_Menu->pSubmenuPrims->polys500PrimCount * 2],
            g_Menu->renderContext, MENU_CHOICE_PRIM_X, MENU_CHOICE_PRIM_Y, 0x1000) + g_Menu->pSubmenuPrims->polys500PrimCount;
    }
    g_Menu->pSubmenuPrims->polys0RenderCtx = g_Menu->renderContext;
    g_Menu->pSubmenuPrims->polys500RenderCtx = g_Menu->renderContext;
    MenuMovePointerCursor(g_Menu->subMenuChoice + 7, 1);
    g_Menu->pManager->shouldRenderPointerCursor = 1;
}
void MenuLoadCharacterNameTexture(s32 arg0, s32 arg1) {
    RECT rect;
    u8* pBuf;
    s32 nameIndex;

    pBuf = HeapAlloc(MENU_STRING_IMAGE_BUFFER_SIZE, 0);
    bzero(pBuf, MENU_STRING_IMAGE_BUFFER_SIZE);
    if ((u_char)arg0 != CHARACTER_ID_NONE) {
        nameIndex = (u_char)arg0 >> 1;
        SystemRenderStringEntry((u8*)&g_GameState.strings[nameIndex * 2], pBuf, 0x24, 0);
        SystemRenderStringEntry((u8*)&g_GameState.strings[nameIndex * 2 + 1], pBuf, 0x24, 1);
    }
    rect.x = g_MenuNameTextureX[((arg1 * 2) & 0x1FC) / sizeof(MenuTexturePos)].pos + 0x180;
    rect.y = g_MenuNameTextureY[((arg1 * 2) & 0x1FC) / sizeof(MenuTexturePos)].pos;
    rect.w = 0x28;
    rect.h = FONT_LETTER_HEIGHT;
    LoadImage(&rect, (u_long*)pBuf);
    DrawSync(0);
    HeapFree(pBuf);
}

void MenuSetPrimShadingMode(POLY_FT4* pPoly, u_char mode) {
    SetShadeTex(pPoly, 0);
    switch (mode) {
    case 1:
        pPoly->tpage |= 0x20;
        SetSemiTrans(pPoly, 1);
        // fallthrough
    case 3:
        setRGB0(pPoly, 33, 33, 33);
        break;
    case 0:
        SetSemiTrans(pPoly, 0);
        // fallthrough
    case 2:
        setRGB0(pPoly, 128, 128, 128);
        break;
    }
}
// Best: 99.61% (612 bytes = retail's exact size, 153 insns), ONE instruction left:
// the trailing call passes mode as "move a1,s1" where retail has
// "andi a1,s1,0xFF". Everything else - registers, delay slots, saves, frame - is
// retail's. Mechanism (proved by a 15-variant cc1_probe; lever
// e-narrow-conversion-folds-in-a-single-pred-block in tools/rounds/levers.md): the
// mask survives at all six loop-head calls and is folded at the trailing call
// because combine holds the local's constant value (2 or 3) there. Every
// straight-line spelling folds it (u_char local, if/else instead of the ternary,
// an (u_char) cast, "mode & 0xFF", a u_char or s32 copy right before the call,
// for (;;) with one call); only a real loop body keeps the andi, and that costs a
// branch retail does not have. Four permuter runs from this exact body (r318,
// r399, r414, this lane) are all PERMUTER_NONE base=200 best=200; gcc-2.7.2 and
// 2.7.2-cdk score 99.15. The one spelling that restored the andi
// (i = arg1 ? 3 : 2; mode = i;) needs a second register and a copy, 616 bytes, and
// retail has no spare saved register (s0=i, s1=mode, s2=arg0, s3=arg0*4).
// Call sites are the MenuWindow poly arrays at 0x0 (BorderCorners),
// 0x140/0x1E0/0x280/0x320 (BorderTop/Bottom/Left/Right), 0x3C0 (ScrollBarEmpty),
// 0x410 (ScrollBarEnds), indexed [i * 2 + renderContext].
/* PARK_LIVE: 99.61% 612 bytes / 153 insns, retail 612/153
void func_801E8F60(u8 arg0, u8 arg1) {
    s32 mode;
    s32 i;

    mode = arg1 ? 3 : 2;
    for (i = 0; i < 4; i++) {
        MenuSetPrimShadingMode(
            &g_Menu->windows[arg0]->polysWindowBorderCorners[i * 2 + g_Menu->windows[arg0]->renderContext], mode);
    }
    for (i = 0; i < 4; i++) {
        MenuSetPrimShadingMode(
            &g_Menu->windows[arg0]->polysWindowBorderTop[i * 2 + g_Menu->windows[arg0]->renderContext], mode);
    }
    for (i = 0; i < 4; i++) {
        MenuSetPrimShadingMode(
            &g_Menu->windows[arg0]->polysWindowBorderBottom[i * 2 + g_Menu->windows[arg0]->renderContext], mode);
    }
    for (i = 0; i < 4; i++) {
        MenuSetPrimShadingMode(
            &g_Menu->windows[arg0]->polysWindowBorderLeft[i * 2 + g_Menu->windows[arg0]->renderContext], mode);
    }
    for (i = 0; i < 4; i++) {
        MenuSetPrimShadingMode(
            &g_Menu->windows[arg0]->polysWindowBorderRight[i * 2 + g_Menu->windows[arg0]->renderContext], mode);
    }
    for (i = 0; i < 2; i++) {
        MenuSetPrimShadingMode(
            &g_Menu->windows[arg0]->polysScrollBarEnds[i * 2 + g_Menu->windows[arg0]->renderContext], mode);
    }
    MenuSetPrimShadingMode(&g_Menu->windows[arg0]->polysScrollBarEmpty[g_Menu->windows[arg0]->renderContext], mode);
}
*/
INCLUDE_ASM("asm/menu/nonmatchings/main/misc12", func_801E8F60);
void MenuSetPolySemiTransGrey(P_TAG* pTag) {
    SetSemiTrans(pTag, 1);
    SetShadeTex(pTag, 0);
    setRGB0(pTag, 128, 128, 128);
}
void MenuSetFt4QuadVertices(POLY_FT4* pPoly, short x, short y, u_char u, u_char v, s32 width, s32 height) {
    pPoly->x0 = x;
    pPoly->y0 = y;
    pPoly->y1 = y;
    pPoly->x2 = x;
    pPoly->u0 = u;
    pPoly->u2 = u;
    pPoly->x1 = x + width;
    pPoly->y2 = y + height;
    pPoly->x3 = x + width;
    pPoly->y3 = y + height;
    pPoly->v0 = v;
    pPoly->u1 = u + width;
    pPoly->v1 = v;
    pPoly->v2 = v + height;
    pPoly->u3 = u + width;
    pPoly->v3 = v + height;
}
void MenuInitializePolyFt4(POLY_FT4* pPoly) {
    SetPolyFT4(pPoly);
    SetSemiTrans(pPoly, 0);
    SetShadeTex(pPoly, 0);
    setRGB0(pPoly, 128, 128, 128);
}
void MenuPauseCdDrive(void) {
    if (ArchiveGetDebugTable() == 0) {
        ArchiveStopTransfer(0);
        ArchiveCdDataSync(0);
        ArchiveCdSetMode(0);
        ArchiveCdDataSync(0);
        Vsync(3);
        for (;;) {
            Vsync(3);
            if (CdControlB(CdlStop, 0, &g_MenuCdStatus) != 0) {
                break;
            }
        }
    }
}
void MenuReadPcFile(char* pName, char* pBuffer, int len) {
    int fd;

    fd = PCopen(pName, 0, 0);
    PCread(fd, pBuffer, len);
    PCclose(fd);
}
// Best: 98.39% (760 bytes, 190 insns; retail 772 bytes / 193 insns). Two named residuals:
// (1) the 0x15 query: retail re-materialises &g_MenuCdStatus into s0 there ("lui s0 / addiu s0 /
// move a2,s0 in the jal slot / lbu v1,0(s0)"). This body reuses pStat (already s0 from the first
// three status loops), so the lui/addiu pair is missing (-2 insns). A SECOND pointer variable
// assigned at that site (pStatus = &g_MenuCdStatus) makes gcc materialise inline into a2 and
// re-derive the lbu address into v1: 98.23% / 768 bytes / 192 insns - one insn short instead of
// three, register split still different. Trying both spellings is where the next agent starts.
// (2) the tail needs a DUPLICATE return copy: retail success ends "j epilogue; addu v0,s0" and the
// merged failure return "addu v0,s0" follows it, so retail has both "move s0,zero" (result = 0)
// and the copy. ONE "return result;" gives only the fallthrough copy (96.81% / 756). An explicit
// "return result;" in the success block gives the j, but then gcc const-propagates the 0: it drops
// "move s0,zero" and writes "move v0,zero" (this body, +8 bytes). A return per path (three
// "return result;" statements) makes gcc const-propagate all three into li v0 (96.70% / 760).
// Nothing tried keeps the s0 = 0 assignment AND the duplicate copy.
// Round 450 (this tree): re-measured 98.39 / 760 / 190. (1) spelled as the literal
// &g_MenuCdStatus at both 0x15 uses measures 98.23 / 768 / 192: gcc rematerialises the address
// into a2 for the argument AND re-derives it into v1 for the following lbu instead of keeping one
// pseudo in s0, so a fresh pointer variable cannot reach retail either. (2) moving
// "result = 0;" to after the two ArchiveCdDataSync calls is byte-identical (760 / 190), so its
// position is not the lever. Why retail keeps that copy while this build folds it: retail's other
// two returns ("addu v0,s0") sit at merge labels, where cse's register-value table is reset,
// while the success block is straight-line - the fold is decided inside the block, not by the
// calls. Preset screen: gcc-2.7.2-psx measures the same 98.39; 2.6.0 -O3 is 75.57; -G0 and
// 2.7.2-cdk fail to compile. MATCH needs BOTH residuals (193 insns), so fixing one cannot
// close it.
// Best: 98.39% (768 bytes, 192 insns; retail 772 / 193). RESIDUAL (1) IS SOLVED -
// the only remaining real difference is the success block's missing "result = 0" store.
// (1, solved round 463) The 0x15 query now reproduces retail exactly: lui s0 / addiu s0 /
// move a2,s0 in the jal slot / lbu v1,0(s0). The lever is a-an-asm-label-array-extern:
// "extern u_char g_MenuCdStatusTable[] __asm__("g_MenuCdStatus");" (declared by the
// extern block at the top of this file) plus "pStat = g_MenuCdStatusTable;" at BOTH sites.
// As a scalar the address is a rematerialisable constant, so every pointer spelling folds
// back to the symbol (lui a2 for the arg, then a fresh lui v1 + lbu v1 for the status read);
// as an unbounded array it is a real value and lands in s0 across the jal, retail's shape.
// Kept: only the second assignment is needed, the first three loops match either way.
// (2, open) The success block still folds "result = 0": retail has BOTH "move a3,zero"
// (the 4th argument) and "move s0,zero" before the jal, this body only the a3 copy, which
// also puts a3 after the a1 load where retail has it before. Measured this round, all dead:
// cc1_probe replicas of the shape fold "r = 0; calls; return r" to move v0,0 in one EBB, so
// the store can only survive if a LABEL splits the block - retail has no branch in it, so no
// source spelling of these four calls produces one; assigning result=0 after the two
// ArchiveCdDataSync calls is byte-identical (768/192), and the two-return shape of this body
// already matches retail's duplicate "addu v0,s0" pair. Earlier rounds (318/373/437/450)
// cover the register-plan dead ends; round 463 re-measured gcc-2.7.2-psx at 98.39 on the
// OLD body, not this one.
// Round 553 (this tree): re-measured 98.39 / 768 / 192 on this body; the residual is
// unchanged (retail's success block keeps "move s0,zero" where this build folds the 0 to
// "move v0,zero" at the jump). One more dead end measured: passing result as the 4th
// argument of the 0x18 ArchiveReadFileFromCdSector call (so the value is needed in a
// register) is BYTE-IDENTICAL to the plain literal 0 - cc1 const-propagates the zero
// through argument use as well. Park stays closed.
// Round 599 (this tree): re-measured 98.39 / 768 / 192 on this body, unchanged. Three residual clusters, not two: (a) the 0x15 query's pStat address load still comes BEFORE move a1,zero where retail has the argument first; (b) at the 0x18 read, retail has move a3,zero before the lui/lw of g_ArchiveTable, ours after; (c) the missing move s0,zero (the whole 4-byte gap). (a) one new spelling measured this round: the embedded assignment as the third argument, ret = CdControlB(0x15, 0, pStat = g_MenuCdStatusTable) - gcc still emits la s0 before move a1,zero, same 98.39 / 768 / 192, so the store's position is not source-order controlled. (c) also re-tested as an embedded assignment in the 5th argument of the read (... , 0, result = 0): byte-identical, cc1 const-propagates the zero and deletes the store. Park stays closed.
// Round 601 (this tree): re-measured 98.39 / 768 / 192. The missing instruction is now PROVEN to be a cse fold that no source shape can avoid in this control flow: the store comes back whenever the success block's return sits at a merge label - deleting the success path's own 'return result' and keeping only the merged one after the ifs is 96.81 / 764 / 191 with retail's store present ('move s0,zero') - but that shape loses retail's OWN 'j epilogue plus duplicated move v0,s0' pair (2 instructions), so it can never be retail. Hoisting the four calls below the fail return behind a 'goto readDisc' label measures the same 96.81 / 764 / 191 (jump1 threads the goto away before cse, so no boundary survives), and an early-return chain ('if (tag != magic) return result; result = 3; if (...) return result; result = 0; calls; return result;') is 96.87 / 760 / 190 with 26 differing lines. So both halves of retail's tail - the 'li s0,0' and the 'j' with its duplicate copy - cannot coexist under cc1 2.6.0: the store survives only at a label, and the label costs the pair. try_flags --sweep on this body: 2.6.0 -O2 -G8 (unit preset) 98.39, 2.7.2 -O2 98.39, cdk -O2 94.55, every other row 88.02 or lower, so no preset wins either.
// Round 618 (redo lane): re-measured 98.39 / 768 / 192 on this body (retail 772 / 193); residual unchanged, and now PROVED unreachable rather than hypothesised. cc1_probe.sh on this unit's own 2.6.0 shows that in a LABEL-FREE block the constant reaches the return however it is spelled - "int r = 0; g(p); g(p); return r;" emits only "move v2,0" with NO store - and so do the five constructs that could have left a basic-block boundary behind: "goto L; L: return r;", "do {...} while (0);", "switch (0) { default: ... }", "if (p) { }" between the statements, and "while (c) { break; }". jump1 deletes the goto and its label before cse runs, so no boundary survives. A stand-in with this function's exact three-level shape (return result inside the innermost if plus the tail return) reproduces retail's layout line for line - li 2 / li 3 in the two bne slots, "j epilogue" carrying a copy, and the merge block's copy - and is one instruction short exactly like this body. So the store can only survive where "result" is still live at a merge label, and that shape (96.81 / 764 / 191) has ONE return copy where retail has two: retail's two halves are mutually exclusive under this cc1. Park CLOSED - do not re-probe the label/boundary family. The two ordering residuals (pStat's lui before move a1,zero; a3 before the g_ArchiveTable load) are the same statement-placement class rounds 553 and 599 measured dead.
// Round 619 (redo lane, this tree): re-measured 98.39 / 768 / 192 (retail 772 / 193); the park is
// correct and closed. One new spelling measured for residual (a): dropping the pStat assignment at
// the 0x15 site and passing the array itself (ret = CdControlB(0x15, 0, g_MenuCdStatusTable); ...
// if ((g_MenuCdStatusTable[0] & 1) ...)) puts the argument in plain left-to-right order (a0, move
// a1,zero, la s0) as hoped, but with no statement to pin it gcc HOISTS the la into the loop
// preheader (before the Vsync), so it lands 3 insns early: 97.36 / 768 / 192, 29 differing lines.
// The pinned pStat assignment is what puts the address at retail's site, so (a) is a source-order
// tie between the assignment and the argument copy, not a spelling.
// Round 659 (redo lane, this tree): un-parked and re-measured 98.39 / 768 / 192 (retail 772 / 193); the round 618 park is exact and still closed. NEW data point: the FIRST permuter run on this function (tools/scripts/permute.sh, 4 min, 1667 iterations, 243 s) returned base=172 best=172, i.e. no random edit of any kind reached the missing instruction, which confirms the residual is not a statement-order, integer-type or temporary knob. Three clusters, unchanged: (a) at the 0x15 site retail puts move a1,zero before the la s0 pair; (b) at the 0x18 read retail puts move a3,zero before the lui/lw of g_ArchiveTable and the slot this body fills with move a3,zero is where retail has the store it lacks; (c) the whole 4-byte gap: retail keeps a real result = 0 store in a LABEL-FREE block while 2.6.0 cse folds it into the return copy at the jump. Rounds 618/619 prove (c) survives only at a merge label and that shape loses retail's j plus one of its two return copies, so the two halves of retail's tail cannot coexist under this cc1. Do not re-probe the boundary family; do not re-run the permuter.
// Round 679 (redo lane, this tree): un-parked and re-measured 98.39 / 768 / 192 on this body (retail 772 / 193); unchanged, so this body is still the best one and the park is
// correct. One sharper datum for the next agent: in retail the missing store `addu s0,zero,zero` fills the LOAD-DELAY SLOT of `lw a1,%lo(g_ArchiveTable)`, and `move a3,zero` sits BEFORE the `lui a1` pair; this body has `move a3,zero` in that slot and no store at all (its `move v0,s0` return copy comes out as `move v0,zero`). So all three residuals are one fact - the store is absent, and the argument copies re-pack around the hole. The family is already proved closed here (lever a-dead-constant-store-retail-kept-is-a-basic-block-question, rounds 618/619/659: label-free constructs are threaded away before cse, the merge-label shape keeps the store but loses the j plus one of the two return copies at 96.81 / 764 / 191, and a 4-minute permuter run returned base=172 best=172). Under 99%, so no permuter licence. Park stays closed.
/* PARK_LIVE: 98.39% 768 bytes / 192 insns, retail 772/193
s32 func_801E93A0(s32 disc) {
    MenuSectorHeader header;
    CdlLOC pos;
    u_char* pStat;
    s32 result;
    s32 ret;

    header = D_801C5294;
    ArchiveCdDataSync(0);
    if (ArchiveGetDebugTable() != 0) {
        result = 0;
        if (disc == 1) {
            MenuReadPcFile(D_801C52A4, (char*)g_ArchiveTable, 0x8000);
            MenuReadPcFile(D_801C52B8, (char*)g_ArchiveHeader, 0x7A);
            MenuReadPcFile(D_801C52CC, (char*)g_ArchiveDebugTable, 0x40000);
        } else {
            MenuReadPcFile(D_801C52E0, (char*)g_ArchiveTable, 0x8000);
            MenuReadPcFile(D_801C52F4, (char*)g_ArchiveHeader, 0x7A);
            MenuReadPcFile(D_801C5308, (char*)g_ArchiveDebugTable, 0x40000);
        }
        return result;
    }
    CdIntToPos(0, &pos);
    pStat = g_MenuCdStatusTable;
    do {
        Vsync(3);
        CdControlB(1, 0, pStat);
    } while ((*pStat & 0x10) == 0);
    do {
        Vsync(3);
        CdControlB(1, 0, pStat);
    } while ((*pStat & 0x10) != 0);
    do {
        Vsync(3);
        ret = CdControlB(1, 0, pStat);
    } while (((*pStat & 2) == 0) || (ret == 0));
    for (;;) {
        Vsync(3);
        if (CdControlB(0x13, 0, &g_MenuCdStatus) == 0) {
            continue;
        }
        do {
            Vsync(3);
        } while (CdControlB(2, (u_char*)&pos, &g_MenuCdStatus) == 0);
        pStat = g_MenuCdStatusTable;
        ret = CdControlB(0x15, 0, pStat);
        if ((*pStat & 1) && (D_801EA8F5 & 0x40) && (ret == 0)) {
            return 2;
        }
        if (ret != 0) {
            break;
        }
    }
    ArchiveCdSetMode(0xA0);
    ArchiveCdDataSync(0);
    Vsync(3);
    Vsync(3);
    ArchiveReadFileFromCdSector(0x17, &header, 0x10, 0, 0);
    ArchiveCdDataSync(0);
    result = 2;
    if (header.tag == 0x4E45585F) {
        result = 3;
        if (((u8*)&header)[3] == disc + 0x30) {
            result = 0;
            ArchiveReadFileFromCdSector(0x18, (void*)g_ArchiveTable, 0x8000, 0, 0);
            ArchiveCdDataSync(0);
            ArchiveReadFileFromCdSector(0x28, (void*)g_ArchiveHeader, 0x7A, 0, 0);
            ArchiveCdDataSync(0);
            return result;
        }
    }
    return result;
}*/
INCLUDE_ASM("asm/menu/nonmatchings/main/misc12", func_801E93A0);




