#include "common.h"
#include "field/actor.h"
#include "field/main.h"
#include "field/text_box.h"
#include "field/effects.h"
#include "system/memory.h"
#include "system/archive.h"
#include "system/sound.h"
#include "psyq/libetc.h"
#include "psyq/libcd.h"
#include "system/controller.h"

// Frame counter shared by every text box: it cycles 0..4 and picks the frame
// rect the cursor and the continue arrow are drawn with.
extern s32 g_FieldTextBoxFrameIndex;
extern RECT g_FieldCursorFrameRects[5];
extern RECT g_FieldContinueArrowFrameRects[5];
extern s16 g_FieldTextScaleDivisor;
extern int SystemStringGetColumnOffset(void* pString);
extern int SystemStringGetRowOffset(void* pString);

// Same SystemString helpers as the group further down; the text box keeps its
// string at _pad[0].
extern void SystemStringSetLineOffset(void* pString, int value);
extern void SystemStringClearLineOffset(void* pString);

// Field's own pad button state, filled by FieldPollControllers.
extern u_short g_FieldButtonsPressedOnce;

// The clip rects of the sixteen draw modes below, and the halfword view of the
// same table the window code seeds with x and w.
extern RECT g_FieldTextBoxDrawModeRects[];
extern short D_800AFC84[];
// Two render contexts of sixteen draw modes each.
extern DR_MODE D_800B1DF4[2][0x10];
extern int g_FieldTextBoxAllocationStates[4];

// Cursor up/down input for the text box holding the top message; moves the
// cursor within maxPosition and forwards the line offset to the string.
void FieldTextBoxUpdateCursorInput(int index, u_long* pOt, int ctx) {
    if (g_FieldTextBoxes[index].cursor.visibility == 0) {
        if (g_FieldTextBoxes[index].windowOpenTimer == 0) {
            if (g_FieldTextBoxes[index].order == 0) {
                if (g_FieldButtonsPressedOnce & CTRL_BTN_DOWN) {
                    g_FieldTextBoxes[index].cursor.curPosition++;
                    if (g_FieldTextBoxes[index].cursor.curPosition > g_FieldTextBoxes[index].cursor.maxPosition - 1) {
                        g_FieldTextBoxes[index].cursor.curPosition = 0;
                    }
                }
                if (g_FieldButtonsPressedOnce & CTRL_BTN_UP) {
                    g_FieldTextBoxes[index].cursor.curPosition--;
                    if (g_FieldTextBoxes[index].cursor.curPosition < 0) {
                        g_FieldTextBoxes[index].cursor.curPosition = g_FieldTextBoxes[index].cursor.maxPosition - 1;
                    }
                }
                SystemStringSetLineOffset(&g_FieldTextBoxes[index]._pad[0],
                    g_FieldTextBoxes[index].cursor.curPosition + g_FieldTextBoxes[index].cursor.startPosition);
            } else {
                SystemStringClearLineOffset(&g_FieldTextBoxes[index]._pad[0]);
            }
        }
    }
}

// PARKED 97.80% (round 543): 588 bytes against retail's 584, 147 insns against
// 146. Everything matches except the preheader of the second rect family, where
// one surplus `move` remains. Retail anchors that pair on the +0 (w) giv
// (lui s2,%hi(D_800AFC84); addiu s2,s2,%lo; addiu s3,s2,-4), this body does too,
// but materialises the symbol into $v0 and then copies it (lui v0 / addiu v0 /
// sw s2 / move s2,v0 / addiu s3,s2,-4 = 4 insns) because the +0 giv here is a
// DEST_REG giv created by the pClip assignment, and loop.c inits those with a
// copy where a DEST_ADDR giv gets the bare set (reg)(symbol_ref). The nine other
// diff rows are the s2/s3 numbering that follows from the extra move; the eight
// stores and their order, both GetTPage/SetDrawMode pairs, the latches, the
// 4-box loop and the 0x48 frame are instruction-identical.
// Measured this round: the pClip local assigned INSIDE the loop is what flips
// the anchor from the -4 giv to the +0 one with the store order (y, x, h, w)
// intact, 97.46 -> 97.80; pClip = D_800AFC84 + i * 4 is byte-identical to
// &D_800AFC84[i * 4]; the same local assigned BEFORE the loop with pClip[i * 4]
// at the stores is 94.23 / 588 / 147 (a pointer live across the loop takes a
// second callee-saved register and the D_800B1DF4 pair rotates to s5/s6).
// From round 534, still valid: the whole D_800AFC84 halfword view with no pRect
// 92.89 / 604 / 151; one g_FieldTextBoxDrawModeRects[] RECT array for all four stores 87.63 /
// 608 / 152; the old two-symbol form 82.05 / 624 / 156; pRect->x for the x
// store 92.06 / 576 / 144 (two short - the x giv is real). The y/h stores must
// go through a RECT* local assigned in the body, which keeps that base
// recomputed per iteration and shared with the SetDrawMode argument; the two
// draw modes are &D_800B1DF4[0][i] / [1][i] on the [2][0x10] array.
// Round 555 (re-measured, unchanged): 97.80 / 588 / 147. The one surplus instruction
// is the preheader `la`: gcc emits lui v0,%hi(D_800AFC84) / addiu v0,%lo / move s2,v0,
// while retail's hi/lo pair lands in s2 itself (lui s2 / addiu s2) and only the derived
// giv follows (addiu s3,s2,-4, which this body already gets right). The invariant symbol
// pseudo in front of the loop is a preheader-only value, so the allocator hands it $v0
// and the giv init has to copy; retail's compile had no separate `same` pseudo for the
// base. Measured this round: the same store order with direct subscripts
// `D_800AFC84[i*4-2]` / `D_800AFC84[i*4]` and no pClip is 97.46 / 588 / 147 - the copy is
// still there, and gcc then anchors the family at D_800AFC84-4, so the anchor symbol is
// pClip's doing but the copy survives both spellings; declaring pClip above pRect instead
// of below it is byte-identical to this body. So the residual is which pseudo holds the
// invariant, not the source expression.
// Next idea if this is picked up again: get the +0 giv recorded as a DEST_ADDR
// giv (first address in the body a store at the +4 symbol) without changing the
// store order, or find a DEST_REG spelling whose init cc1 emits as a bare set.
// PARKED 97.80% (round 555, see the note above): 588 bytes against retail's 584, 147 insns against 146.
// Round 605 (re-measured 97.80 / 588 / 147, unchanged). Three store-address spellings
// tried, all dead, so the surplus copy is not a spelling of the clip stores:
// (a) a second pointer local for the -4 store (pClipPrev = &D_800AFC84[i*4-2], both
// clip stores through pointers, so the loop holds NO symbolic mem ref of D_800AFC84)
// is BYTE-IDENTICAL to this body - the pseudo cse2 folds into the copy is not created
// by the in-loop subscript; (b) pClip[-2] / pClip[0] (one giv, displacement) is
// 92.05 / 576 / 144 and rotates the D_800B1DF4 pair to s3, so the -4 giv is real
// (matches round 534); (c) pClipPrev = pClip - 2 in the body folds to (b) exactly.
// New datum for the next attempt: retail DOES pay this copy on the OTHER pair in the
// same preheader (lui v0,%hi(D_800B1DF4) / addiu v0 / addiu s5,v0,192 / move s4,v0),
// so gcc's preheader temp is coalesced into the anchor register for the AFC84 pair
// only - the temp has one fewer use there. That use count, not the C expression, is
// the quantity to attack.
// PARKED 97.80% (round 640, re-measured: 588 bytes / 147 insns against retail
// 584 / 146). One surplus preheader `move`: retail sets the D_800AFC84 giv's own
// register (lui s2,%hi / addiu s2,%lo) and derives the -4 giv (addiu s3,s2,-4);
// this body materialises the invariant into $v0 and copies (lui v0 / addiu v0 /
// move s2,v0), because loop.c keeps a preheader temp for the symbol instead of
// coalescing it into the giv register. Everything else - both store orders, the
// eight sh's, both GetTPage/SetDrawMode pairs, the four-box loop, the 0x48 frame,
// the callee-saved set - is instruction-identical.
// Round 640 exhausted the remaining handles: PERMUTER_NONE (839 iterations,
// base=177 unchanged, 3 min, -j 2) so it is not permutable; try_flags screens put
// FieldTextBoxInitialize at 97.80 under gcc-2.6.0 (and break every matched
// function of the unit: FieldTextBoxUpdateCursorInput 97.69, FieldProjectActorPointToScreen
// 98.40) and at 71.06 under gcc-2.7.2-cdk, so the unit preset (Default) is right
// and the residual is not a compiler-version signature. Prior rounds' dead
// spellings are in the two notes above (pointer locals for both clip stores,
// pClip[-2]/pClip[0], pClip-2, direct subscripts, RECT view of all four stores).
// Next idea only if the preheader temp's use count can be moved: retail pays the
// same copy on the D_800B1DF4 pair (2 uses) and not on AFC84 (1 use), so the
// quantity is how many giv inits share the invariant pseudo.
// Round 660 (third lane, re-measured 97.80 / 588 / 147, unchanged): the loop body's
// statement order is not the handle - swapping the two pointer-local assignments
// (pRect before pClip) is byte-identical, so the copy is decided after cse holds
// both address pseudos. Do not un-park this body again without a new mechanism; the
// only route left is local-alloc coalescing a one-use symbol temp into the giv.
// Round 696 (re-measured LIVE, unchanged at 97.80 / 588 bytes / 147 insns against retail
// 584 / 146, the single surplus preheader `move s2,v0`). Two measurements, the first one
// NAMES the mechanism: writing the +0 clip store as a source pointer incremented in the
// body (`pClip = D_800AFC84;` before the loop, `pClip += 4;` last in it, so the giv is a
// DEST_REG one) DOES give retail's bare `lui s2,%hi(D_800AFC84) / addiu s2,s2,%lo` with no
// copy - proving the copy is the DEST_ADDR giv's shared symbol temp, not loop.c's movable -
// but it re-rotates the whole callee-saved map (the pRect base becomes its own la inside the
// loop, the D_800B1DF4 pair moves to s3/s4, pClip's increment lands in the body): 82.58 /
// 588 / 147, 63 differing lines. And giving the -4 store its own symbol base
// (`((short*)g_FieldTextBoxDrawModeRects)[i * 4]`, the same address by the array's own layout) makes cse fold
// BOTH views into the pRect chain - the D_800AFC84 giv disappears and the second la moves
// into the loop body: 92.06 / 576 / 144. So both clip stores must stay `D_800AFC84`
// subscript expressions for retail's two 8-byte-stride givs to exist at all, and with them
// the shared symbol temp is unavoidable on this compiler.
// Round 705 (redo lane, re-measured LIVE 97.80 / 588 / 147, unchanged): the surplus copy is
// specific to the SYMBOL-SUBSCRIPT form of the giv init, measured from both sides now.
// (a) An INVARIANT base pointer (`short* pClip = D_800AFC84;` before the loop, then
// `pClip[i*4]` and `pClip[i*4-2]` in the body) DOES put the la straight into the giv register
// with no copy, but loop.c then folds the two givs into ONE with a -4 displacement
// (`sh zero,-4(s1)` / `sh s5,0(s1)`, one latch increment): 95.68 / 576 / 144, exactly retail's
// second init and second increment short.
// (b) That pointer at the +0 store with the symbol subscript left at the -4 store is the bare
// `lui s2,%hi / addiu s2,%lo` - copy gone - but the -4 address becomes a DEST_ADDR giv
// re-formed per iteration (`lui v0,%hi(g_FieldTextBoxDrawModeRects)` in the body): 94.23 / 588 / 147.
// (c) TWO invariant pointers (`pClip` and `pClipPrev = D_800AFC84 - 2`), which should defeat
// the fold, are BYTE-IDENTICAL to this body (same 11 differing lines, 588 / 147).
// So retail needs one giv init emitted as a movable (which coalesces into s2) AND a second one
// derived from it in the preheader (which does not fold into a displacement), and no source
// spelling measured gives both: the movable form folds the pair, the symbol form copies.
// PARKED 97.80% (round 714, sixth lane, re-measured LIVE): 588 bytes / 147 insns against retail 584 / 146. Residual unchanged: the preheader symbol materialisation for the D_800AFC84 giv pair.
// PARKED 97.80% (round 741, seventh lane, re-measured LIVE before re-parking): 588 bytes / 147 insns
// against retail 584 / 146, the same single surplus preheader `move s2,v0`. Every spelling on the
// levers entry a-invariant-global-as-an-array-element-hoists-to-a-copy and on rounds 605/640/660/696/705/714
// is measured dead; do not un-park this body again for a spelling.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/field/nonmatchings/dialogue/text_box_render", FieldTextBoxInitialize);
#else
void FieldTextBoxInitialize(void) {
    int i;
    RECT rect;
    RECT* pRect;
    short* pClip;

    rect.y = 0;
    rect.x = 0;
    rect.h = 0xFF;
    rect.w = 0xFF;

    for (i = 0; i < 16; i++) {
        pClip = &D_800AFC84[i * 4];
        pRect = &g_FieldTextBoxDrawModeRects[i];
        pRect->y = 0;
        D_800AFC84[i * 4 - 2] = 0;
        pRect->h = 0xFF;
        *pClip = 0xFF;
        pRect->y = 0;
        D_800AFC84[i * 4 - 2] = 0;
        pRect->h = 0xFF;
        *pClip = 0xFF;
        SetDrawMode(&D_800B1DF4[0][i], NULL, 0, GetTPage(0, 0, 0x380, 0x100), pRect);
        SetDrawMode(&D_800B1DF4[1][i], NULL, 0, GetTPage(0, 0, 0x380, 0x100), pRect);
    }

    for (i = 0; i < 4; i++) {
        g_FieldTextBoxes[i].ownerActorID = 0xFF;
        g_FieldTextBoxes[i].talkingActorID = 0xFF;
        g_FieldTextBoxes[i].cursor.visibility = -1;
        g_FieldTextBoxes[i].continueArrow.visibility = -1;
        g_FieldTextBoxes[i].visibility = -1;
        g_FieldTextBoxes[i].status = -1;
        g_FieldTextBoxes[i].order = TEXT_BOX_UNINITIALIZED;
        g_FieldTextBoxes[i].ownerActorID = 0xFF;
        g_FieldTextBoxes[i].unk412 = 0;

        FieldTextBoxInitializePrimitives(i);
        g_FieldTextBoxAllocationStates[i] = -1;
        SetDrawMode(&g_FieldTextBoxes[i].drawModes[0], NULL, 0, GetTPage(0, 0, 0x300, 0x100), &rect);
        SetDrawMode(&g_FieldTextBoxes[i].drawModes[1], NULL, 0, GetTPage(0, 0, 0x300, 0x100), &rect);
    }
}
#endif






// _pad[0x4A] is possibly a RECT?
void FieldTextBoxSetRect(int index, int arg1, int arg2, int arg3, s32 arg4) {
    g_FieldTextBoxes[index]._pad[0x4A] = arg1;
    g_FieldTextBoxes[index]._pad[0x4B] = arg2;
    g_FieldTextBoxes[index]._pad[0x4C] = arg3;
    g_FieldTextBoxes[index]._pad[0x4D] = arg4;
}

// Place a portrait quad: x - 1 and x + width when facing right, mirrored when
// flipped.
void FieldTextBoxSetPortraitQuad(POLY_FT4* pPoly, int x, int y, int width, int height, int flip) {
    if (!flip) {
        x--;
        pPoly->x0 = x;
        pPoly->x1 = x + width;
        pPoly->x2 = x;
        pPoly->x3 = x + width;
    } else {
        pPoly->x1 = x;
        pPoly->x0 = x + width;
        pPoly->x3 = x;
        pPoly->x2 = x + width;
    }
    pPoly->y0 = y;
    pPoly->y1 = y;
    pPoly->y2 = y + height;
    pPoly->y3 = y + height;
}

// PARKED 68.38% (re-measured): 3228 bytes against retail's 3148, 807
// instructions against 787. The structural pass is right -- every call,
// branch, store and reloc, and the whole open animation, frame, portrait,
// cursor and tile pass come out instruction-identical; the diff is a register
// cascade. Two residuals, both measured:
//  1. The box stride `index * 0x498` is computed into $t0 here and into $a2 in
//     retail at the same site (instruction 11, retail's dead incoming index
//     register), and retail rematerialises it at the top of every region: 15
//     chain sites against this body's 14. Same local-alloc contest for a dead
//     caller-saved register.
//  2. The frame is 0x78 against retail's 0xA8. Every used local already sits at
//     retail's offsets (rect 0x18, ctx 0x20, x 0x28, y 0x30, w 0x38, h 0x40);
//     retail's extra 56 bytes are DEAD slots at 0x48..0x7F, i.e. ABOVE the used
//     locals, and the stub has no `$sp` reference above 0x43 at all. They are
//     reload spill slots -- an expand-time slot moves them all up by its size,
//     which is what the dead-local experiments below show -- so they come from
//     pseudos retail spilled and then rematerialised, consistent with residual
//     1. Not reachable from source; see tools/rounds/levers.md
//     [j-an-expand-time-slot-is-always-the-lowest].
// Measured and dead: a dead `u_long scratch[12]` declared first gives retail's
// exact 0xA8 frame and save offsets but pushes ctx to 0x50 and every used local
// up by 0x30 (68.34%, 750 differing rows); declared last it lays out the same
// way; `scratch[14]` first overshoots to 0xB0. The frame is worth 2 rows, the
// register cascade is the rest of the diff.
// From earlier rounds, still valid: the preset is right (2.7.2 -O2 -G8 68.3,
// 2.6.0 67.4, -O3 63.2, -O1 35.7, cdk 54.4); s16 locals for x/y/w/h are worse
// (61.04%, re-narrowed with lhu + sll/sra at every use, which also settles that
// they are s32); the sprite stores match, so no store order is left to fix.
// The frame sprites and their draw modes are two render contexts laid out one
// after the other in FieldTextBoxBorders, so piece n of a context is
// sprites1[ctx * 10 + n] / drawModes1[ctx * 10 + n].
// g_FieldCursorFrameRects, g_FieldContinueArrowFrameRects and
// g_FieldTextBoxFrameIndex live inside g_FieldTableQuadTexParams and are
// declared as externs at the top of this file.
// PARKED 81.03% (round 462): 3236 bytes against retail 3148, 809 instructions against 787.
// Two source-order fixes bought +12.6 points from the round-458 park (68.38) with no
// structural change, both found by reading the ORIGINAL's store/branch order, not the
// disassembler's:
//  1. The eight frame sprites are stored VALUE-GROUPED, not piece-grouped. The original
//     writes x-8 to pieces 0,4,3, then x+w-8 to 2,6,1 (with 3.x0 = x-8 in between), then
//     y+h-9 to 4,6, y+9 to 3,1, then pieceHeight to 3,1, then y-7/x+8 to 5,7 and finally
//     w-0x10 to 5,7. pieceHeight is computed at the TOP of the block and clamped just
//     before its two h stores; pieceWidth is not a local at all (w-0x10 is written twice
//     and cse folds it). 68.38 -> 79.49.
//  2. The continue-arrow timer test is written as if (timer == 0) { draw } else { timer--; }
//     (the original's bnez jumps to an out-of-line decrement and the draw falls through).
//     Same semantics, 79.49 -> 81.03.
// Residual, unchanged and measured again today: the box stride index*0x498 is computed
// into $t0 here and $a2 in the original at the same site, and every temp below shifts by
// one register because of it (ours t7/t8/t1 where retail has t8/t9/t0); the frame is 0x78
// against retail's 0xA8 with retail's 56 bytes at 0x48..0x7F untouched by any instruction
// (no sp reference above 0x43), while every used local is already at retail's offset
// (rect 0x18, ctx 0x20, x 0x28, y 0x30, w 0x38, h 0x40) - so the hole is above the spills
// and no dead local reaches it (levers.md j-an-expand-time-slot-is-always-the-lowest and
// j-the-frame-and-the-slot-offsets both record this function).
// Also ruled out today: m2c_draft.sh emits the same statement order as this body (so no
// block is missing), and deleting the now-unused pieceWidth local changes nothing.
// PARKED 81.03% (re-measured round 536, unchanged from round 462): 3236 bytes / 809 insns against retail 3148 / 787.
// Round 536 re-measured the park (clean 3236 / 809, no UB and no stale object) and
// located the 22 surplus instructions: they are all MULTIPLY DISTRIBUTION in the
// borders sprite block. Retail computes ctx times 0xC8 once (.L8007E668: sll/addu/
// sll/addu/sll into $t2), index times 0x498 into $a2, sums them into $a1, and then
// writes all eighteen sprite fields as lui $at,%hi(g_FieldTextBoxes + 0x1F4 + n*0x14)
// / addu $at,$at,$a1 / sh %lo(...)($at) - the piece offset is an IMMEDIATE. This body
// instead re-forms 20*(ctx*10+n) per piece (seven-instruction sll/addu chain, e.g. at
// 0x7a8 for i=2 and 0x7c0 for i=4) and stores at a fixed 0x1F4 with the piece folded
// into the base register, which is the 14-instruction insertion in the diff plus the
// cascade of temp registers ($t0 vs retail $a2 for the box stride). Untried spelling
// that should give retail's shape: one pointer to the piece array,
// 'SPRT *pSprites = g_FieldTextBoxes[index].borders.sprites1 + ctx * 10;' and then
// pSprites[n].x0, so gcc folds n*0x14 into the store's immediate.
// Presets screened today on the live body: gcc-2.7.2-cdk 60.7, gcc-2.6.0 79.79,
// -G0 compile-failed (mixed declarations) - Default stays the unit's compiler.
// PARKED round 634: 81.17%, 2988 bytes (retail 3148), 747 insns (retail 787), frame 0x78
// (retail 0xA8, vars 56 against 104). NEW BEST shape this round, and it is the borders block.
// The eight frame sprites live in the flattened context arrays, and the one-dimensional spelling
// g_FieldTextBoxes[index].borders.sprites1[ctx * 10 + n] makes gcc re-expand MULT 20*(ctx*10+n)
// per piece (a six-instruction sll/addu chain, seven at some pieces): 81.03, 3236 bytes, 809 insns,
// 752 differing lines. Addressing the same bytes through a two-dimensional view,
// g_FieldTextBoxes[index].borders.sprites[ctx][n], makes the multiply distributable
// into 200*ctx plus an immediate 20*n: 81.17, 2988 bytes, 747 insns, 628 differing lines (best).
// The cast has to stay INLINE: hoisting it into a local pointer, e.g.
// SPRT *pSprites = g_FieldTextBoxes[index].borders.sprites1 + ctx * 10, is byte-identical whether
// the local is a plain SPRT* or a SPRT(*)[10], and both fold the symbol and the index into one
// register: 79.91, 2936 bytes, 734 insns.
// NAMED RESIDUAL: retail's eighteen sprite stores are symbol-immediate and three instructions each,
// lui at,%hi(g_FieldTextBoxes + 0x1F4 + n*0x14) / addu at,at,base / sh %lo(g_FieldTextBoxes + ...)(at),
// with base (a1) = ctx*200 (t2, computed once) + index*0x498 (a2) and NO symbol in any register.
// This body keeps sym+0xFC+index*0x498 in a register and adds ctx*200+0xF0 to a second, so every
// store is two instructions off(reg) and the symbol never re-forms: 18 instructions lost, which
// plus the 22 the piece chains added is the whole deficit. Retail's flags load uses the pure
// index register (lhu g_FieldTextBoxes+0x40C(a2)), which this body now also does.
// Unchanged from earlier rounds: the box stride index*0x498 is computed into $t0 here and $a2 in
// retail at instruction 11 (retail's dead incoming index register) and every later temp shifts by
// one name; the frame is 0x78 against retail's 0xA8 with retail's 48 extra bytes at 0x48..0x7F
// above every used local (rect 0x18, ctx 0x20, x 0x28, y 0x30, w 0x38, h 0x40), i.e. spill slots
// from pseudos retail spilled and rematerialised (levers.md j-an-expand-time-slot-is-always-the-lowest
// and j-the-frame-and-the-slot-offsets). Preset is right: 2.6.0 79.79, cdk 60.7, -O3 63.2, -O1 35.7.
// Dead spellings, all measured: one-dimensional flattened index 81.03 / 3236 / 809; local 2-D pointer
// 79.91 / 2936 / 734; per-sub-struct pointer locals 56.13; walking pointers for the four border arrays
// 61.54; a dead u_long scratch[12] for the frame 68.34; s16 x/y/w/h 61.04.
// PARKED 87.98% (round 662): 3096 bytes (retail 3148), 774 insns (787). NEW BEST, and the
// mechanism is the DECLARATION, not the store statements: the border pieces have to be ONE
// two-dimensional member, include/field/text_box.h `SPRT sprites[2][0xA]` (it was the
// sprites1[0xA]/sprites2[0xA] split; nothing else in the tree names either field, and the layout
// is unchanged). With the split, ((SPRT(*)[10])borders.sprites1)[ctx][n] makes the cast decay to
// a pointer VALUE (sym+0x1EC) whose eighteen uses cse turns into a register, so every store is
// 8(t3+a3): 81.17 / 2988 / 747. As a plain member subscript `borders.sprites[ctx][n]` the same
// addresses are sym+const+reg per store and cc1 keeps them folded, giving retail verbatim:
// lui $at,%hi(g_FieldTextBoxes+0x1F4+n*0x14) / addu $at,$at,$a1 / sh %lo(...)($at).
// The store ORDER is the scheduler s2, not the source: this body keeps retail exact source
// sequence and cc1 still schedules 500,580,502,542,560,540,620,520 out of it, so do not chase
// order by rewriting statements.
// NAMED RESIDUAL: retail holds one more callee-saved value set and spills twelve extra slots
// (frame 0xA8, vars 104, against 0x78 / 56 here), reloading x/y/w/h (lw t8,48(sp)) between store
// groups; every remaining row is that register-pressure class plus the head keeping index*0x498
// in $t0 where retail has its dying incoming $a2. The addPrim loop, both SetDrawMode/GetTPage
// pairs, the clamps and the 8-piece layout are already retail exact.
// ROUND 671 re-measure: 87.98%, 3096 bytes, 774 insns (retail 3148 / 787) - the round-662 body below is still the best, unchanged.
// Axis closed this round: retail's dead var area 0x44..0x7F (a $sp census of the stub shows no access above 0x43) is a spill-era phantom, and levers.md j-an-expand-time-slot-is-always-the-lowest measured the dead-local route on THIS function (dead scratch[12] grows the frame to 0xA8 but pushes every used local up by 0x30: 68.34), so the frame cannot be closed from source.
// Residual, named: retail SPILLS its four window locals and reloads them (x 0x28: 3 sw / 6 lw, y 0x30: 3 / 5, w 0x38: 1 / 3, h 0x40: 1 / 3) because its nine callee-saved registers hold table-slice constants (sym+0x18 in s4, sym+0x1EC in s0, sym+0xFC in s1) plus index*0x498 in s6; this body keeps x/y/w/h in callee-saved registers instead. That is the whole 787-vs-774 instruction delta and most of the ~520 differing rows, and it is the allocator's register priority, not a statement or declaration shape: the head, the scaling block, the borders sprite block (symbol+immediate stores through $at, retail exact), both SetDrawMode/GetTPage pairs, the clamps and the addPrim loop all agree modulo which temp holds the piece height.
// ROUND 692 re-measure, and a CORRECTION of the named residual above: the four window locals DO spill in
// this body, at retail's exact slots (ctx 0x20, x 0x28, y 0x30, w 0x38, h 0x40) and at retail's own word
// counts (13/12/12/8/8 stores+loads against retail's 12/12/7/8), so "this body keeps x/y/w/h in
// callee-saved registers instead" is wrong. The delta is exactly two things: the frame (0x78 against
// 0xA8; retail's extra 0x44..0x7F sits between its last local and its save area) and 13 instructions,
// which are retail's SECOND address walker in the borders addPrim loop - retail strength-reduces BOTH
// `sprites[ctx][i]` (addiu t1,t1,0x14) and `drawModes1[ctx*10+i]` (addiu t0,t0,0xC, with ctx*120
// re-formed per iteration and that one address produced twice, once off the sym+0xAC base and once off
// sym+0xFC), while this body reduces the sprite walker only and recomputes (ctx*10+i)*12 from the live
// counter each iteration. Forcing the second walker from the source (`DR_MODE* pDrawMode =
// &borders.drawModes1[ctx*10];` then `&pDrawMode[i]`) loses it instead: 86.99 / 3076 bytes / 769 insns,
// one walker short of retail's per-iteration base add, so the second reduction is loop.c's call on
// retail's own expression pair and not a spelling available from here.
// ROUND 711 re-measure: un-parked and re-scored, 87.98% / 3096 bytes / 774 insns against retail 3148 / 787 - byte-identical to the round-692 body below, no drift.
// Round 711 narrowed the 13-instruction deficit to WHY the loop is two givs short (round 692 named the region only): retail materialises each addPrim operand TWICE from two DIFFERENT symbolic anchors, as four loop.c givs - the sprite lvalue from sym+0x1EC (s0) plus i*0x14 (t1), the sprite ADDRESS VALUE from sym+0xAC (t6) plus 0x140 plus the same i*0x14 (t2, incremented in the branch delay slot); the drawModes lvalue from sym+0xFC (s1) plus i*0xC (t0), and the drawModes address value from the sym+0xAC anchor plus 0x50 plus the same i*0xC. A C body cannot ask for that: cc1's CSE constant-folds sym+0xAC+0x140 to sym+0x1EC and sym+0xAC+0x50 to sym+0xFC, so one anchor and one giv per array is all an addPrim expansion can produce, and the two extra addiu walkers are unmet at every spelling (measured dead: DR_MODE* pDrawMode = &borders.drawModes1[ctx*10] then &pDrawMode[i] 86.99; walking pointers for all four border arrays 61.54; two-dimensional SPRT(*)[10] 81.17).
// Round 711 frame census, which closes the 0x30 of missing vars rather than re-opening it: the full sp histogram of the two objects is identical - args 0x10/0x14, RECT at 0x18, then 0x20 ctx, 0x28 x, 0x30 y, 0x38 w, 0x40 h at the same access counts (body 11/13/12/8/8, retail 12/13/12/8/8) and the same ten saves - so retail's vars=104 against the body's 56 is a gap ABOVE the last referenced slot (0x44..0x7F, 0x3C bytes, nothing touches it), and levers.md j-a-dead-aggregate-never-pads-the-top-of-the-frame says such a gap can only be a late RTL temp, not a declaration: a dead array takes the first free expand-time offset and pushes the spills up (the round-671 dead scratch[12] route, 68.34).
// PARKED 87.98% (round 731 re-measure: 3096 bytes / 774 insns against retail 3148 / 787 - unchanged from rounds 662/692/711, the body below is still the best).
// ROUND 731 CORRECTION OF THE NAMED RESIDUAL - the 13 missing instructions are NOT in the borders addPrim loop. A call-delimited census of both objects (jal boundaries, cumulative) splits the function into eight regions and compares them: prologue..SetDrawMode all exact in count; the borders stores + addPrim loop take 269 in retail and 271 here (this body is TWO LONG there, the loop already has retail's four givs worth of adds); the deficit is the CURSOR block, 144 against 131 (-13 split as -8 in the cursorSprite x0/y0 stores, -1 in the portrait addPrim pair, -4 in the shouldRenderPortrait/flags test chain that retail re-loads from the symbol).
// The -8, exactly: retail computes the offset ctx*20 + index*0x498 for cursor.sprites[ctx].x0 AND AGAIN for .y0, and the second time it even recomputes index*0x498 into s0 (7 fresh instructions at 0x8007EB1C) although s0 already held it two instructions earlier. At 0x8007EB10 the x0 store is shared by both arms of the portrait-side test but the OFFSET is materialised inside each arm (the 0x5A arm reuses s4 = ctx*5 and s0 and needs only sll+addu; the 0x16 arm rebuilds the whole 0x498 chain), i.e. v0 is a two-way merge of two separately computed addresses. No single C lvalue can produce that: cc1 CSEs one g_FieldTextBoxes[index].cursor.sprites[ctx] address and emits one chain (this body), and writing the store in both arms puts the sh in both arms instead of at the join.
// Dead this round, measured: nothing new was written (the four earlier rounds already measured the flattened index 81.03, the 2-D SPRT(*)[10] pointer 81.17, per-sub-struct pointers 56.13, walking pointers 61.54, dead u_long scratch[12] 68.34, s16 locals 61.04, DR_MODE* walker 86.99). Preset re-confirmed right: 2.6.0 79.79, cdk 60.7, -O3 63.2.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/field/nonmatchings/dialogue/text_box_render", func_8007E1C0);
#else
void func_8007E1C0(u_long* pOt, int ctx, int index, u_long primAddr) {
    s32 x;
    s32 y;
    s32 w;
    s32 h;
    s32 scale;
    s32 shrink;
    s32 pieceHeight;
    s32 portraitX;
    s32 portraitWidth;
    s32 portraitHeight;
    s32 cursorX;
    s32 colOffset;
    s32 rowOffset;
    RECT rect;
    int i;

    if (g_FieldTextBoxes[index].visibility != 0) {
        return;
    }

    x = g_FieldTextBoxes[index]._pad[0x4A];
    y = g_FieldTextBoxes[index]._pad[0x4B];
    w = g_FieldTextBoxes[index]._pad[0x4C];
    h = g_FieldTextBoxes[index]._pad[0x4D];

    // While the window opens it grows out of the middle of its rect and the two
    // position offsets slide it the rest of the way.
    if (g_FieldTextBoxes[index].windowOpenTimer != 0) {
        scale = g_FieldTextScaleDivisor;
        shrink = (((s16)w << 16) / (scale * 2)) * (scale - g_FieldTextBoxes[index].windowOpenTimer);
        x = x + w / 2 - (shrink >> 16);
        w = (shrink * 2) >> 16;
        shrink = (((s16)h << 16) / (scale * 2)) * (scale - g_FieldTextBoxes[index].windowOpenTimer);
        y = y + h / 2 - (shrink >> 16);
        h = (shrink * 2) >> 16;
        if (w < 16) {
            x -= (16 - w) / 2;
            w = 16;
        }
        if (h < 16) {
            y -= (16 - h) / 2;
            h = 16;
        }
        g_FieldTextBoxes[index].positionOffsetX += g_FieldTextBoxes[index].positionOffsetDeltaX;
        g_FieldTextBoxes[index].positionOffsetY += g_FieldTextBoxes[index].positionOffsetDeltaY;
        x += g_FieldTextBoxes[index].positionOffsetX >> 16;
        y += g_FieldTextBoxes[index].positionOffsetY >> 16;
    }

    // The continue arrow is drawn only in a fully open top window that is not
    // waiting on the cursor; the timer is the frame delay before it appears.
    if (g_FieldTextBoxes[index].continueArrow.visibility == 0 &&
        g_FieldTextBoxes[index].order == 0 &&
        g_FieldTextBoxes[index].windowOpenTimer == 0 &&
        !(g_FieldTextBoxes[index].flags & 0x40) &&
        g_FieldTextBoxes[index].cursor.visibility != 0) {
        if (g_FieldTextBoxes[index].continueArrowTimer == 0) {
            colOffset = SystemStringGetColumnOffset(&g_FieldTextBoxes[index]._pad[0]);
            rowOffset = SystemStringGetRowOffset(&g_FieldTextBoxes[index]._pad[0]);
            rect.x = g_FieldContinueArrowFrameRects[g_FieldTextBoxFrameIndex].x;
            rect.y = g_FieldContinueArrowFrameRects[g_FieldTextBoxFrameIndex].y;
            rect.w = g_FieldContinueArrowFrameRects[g_FieldTextBoxFrameIndex].w;
            rect.h = g_FieldContinueArrowFrameRects[g_FieldTextBoxFrameIndex].h;
            SetDrawMode(&g_FieldTextBoxes[index].continueArrow.drawModes[ctx], NULL, 0,
                        GetTPage(0, 0, 0x298, 0x1C0), &rect);
            g_FieldTextBoxes[index].continueArrow.sprites[ctx].x0 = colOffset;
            g_FieldTextBoxes[index].continueArrow.sprites[ctx].y0 = rowOffset + 4;
            addPrim(pOt, (u_long*)&g_FieldTextBoxes[index].continueArrow.sprites[ctx]);
            addPrim(pOt, (u_long*)&g_FieldTextBoxes[index].continueArrow.drawModes[ctx]);
        } else {
            g_FieldTextBoxes[index].continueArrowTimer--;
        }
    } else {
        g_FieldTextBoxes[index].continueArrowTimer = 2;
    }

    // The window frame is eight sprites: four corners and the four edges
    // stretched between them.
    pieceHeight = h - 0x12;

    // Stores are grouped by value, not by piece: the original computes each
    // edge coordinate once and writes every piece that shares it.
    g_FieldTextBoxes[index].borders.sprites[ctx][0].x0 = x - 8;
    g_FieldTextBoxes[index].borders.sprites[ctx][0].y0 = y - 7;
    g_FieldTextBoxes[index].borders.sprites[ctx][2].y0 = y - 7;
    g_FieldTextBoxes[index].borders.sprites[ctx][4].x0 = x - 8;
    g_FieldTextBoxes[index].borders.sprites[ctx][2].x0 = x + w - 8;
    g_FieldTextBoxes[index].borders.sprites[ctx][6].x0 = x + w - 8;
    g_FieldTextBoxes[index].borders.sprites[ctx][3].x0 = x - 8;
    g_FieldTextBoxes[index].borders.sprites[ctx][1].x0 = x + w - 8;
    g_FieldTextBoxes[index].borders.sprites[ctx][4].y0 = y + h - 9;
    g_FieldTextBoxes[index].borders.sprites[ctx][6].y0 = y + h - 9;
    g_FieldTextBoxes[index].borders.sprites[ctx][3].y0 = y + 9;
    g_FieldTextBoxes[index].borders.sprites[ctx][1].y0 = y + 9;
    if (pieceHeight < 0) {
        pieceHeight = 0;
    }
    g_FieldTextBoxes[index].borders.sprites[ctx][3].h = pieceHeight;
    g_FieldTextBoxes[index].borders.sprites[ctx][1].h = pieceHeight;
    g_FieldTextBoxes[index].borders.sprites[ctx][5].y0 = y - 7;
    g_FieldTextBoxes[index].borders.sprites[ctx][5].x0 = x + 8;
    g_FieldTextBoxes[index].borders.sprites[ctx][7].x0 = x + 8;
    g_FieldTextBoxes[index].borders.sprites[ctx][7].y0 = y + h - 9;
    g_FieldTextBoxes[index].borders.sprites[ctx][5].w = w - 0x10;
    g_FieldTextBoxes[index].borders.sprites[ctx][7].w = w - 0x10;

    if (!(g_FieldTextBoxes[index].flags & 0x40)) {
        for (i = 0; i < 8; i++) {
            addPrim(pOt, (u_long*)&g_FieldTextBoxes[index].borders.sprites[ctx][i]);
            addPrim(pOt, (u_long*)&g_FieldTextBoxes[index].borders.drawModes1[ctx * 10 + i]);
        }
    }

    portraitWidth = 0x40;
    if (w - 4 < 0x40) {
        portraitWidth = w - 8;
    }
    portraitHeight = 0x40;
    if (h - 4 < 0x40) {
        portraitHeight = h - 8;
    }
    portraitX = x + 4;
    if (g_FieldTextBoxes[index].flags & 0x20) {
        portraitX = x + w - portraitWidth - 4;
    }
    FieldTextBoxSetPortraitQuad(&g_FieldTextBoxes[index].portrait.polys[ctx], portraitX, y + 4,
                               portraitWidth, portraitHeight,
                               g_FieldTextBoxes[index].flags & 0x20);
    if (g_FieldTextBoxes[index].portrait.shouldRenderPortrait == 1) {
        addPrim(pOt, (u_long*)&g_FieldTextBoxes[index].portrait.polys[ctx]);
        addPrim(pOt, (u_long*)&g_FieldTextBoxes[index].portrait.drawModes[ctx]);
    }

    // The cursor sits inset from the window's left edge, or further in when a
    // portrait takes that side, and follows the current line down the box.
    if (g_FieldTextBoxes[index].cursor.visibility == 0 &&
        g_FieldTextBoxes[index].order == 0 &&
        g_FieldTextBoxes[index].windowOpenTimer == 0) {
        if (g_FieldTextBoxes[index].portrait.shouldRenderPortrait == 1 &&
            !(g_FieldTextBoxes[index].flags & 0x20)) {
            cursorX = x + 0x5A;
        } else {
            cursorX = x + 0x16;
        }
        g_FieldTextBoxes[index].cursor.sprites[ctx].x0 = cursorX;
        g_FieldTextBoxes[index].cursor.sprites[ctx].y0 =
            (g_FieldTextBoxes[index].cursor.curPosition +
             g_FieldTextBoxes[index].cursor.startPosition) * 14 + y + 8;
        rect.x = g_FieldCursorFrameRects[g_FieldTextBoxFrameIndex].x;
        rect.y = g_FieldCursorFrameRects[g_FieldTextBoxFrameIndex].y;
        rect.w = g_FieldCursorFrameRects[g_FieldTextBoxFrameIndex].w;
        rect.h = g_FieldCursorFrameRects[g_FieldTextBoxFrameIndex].h;
        SetDrawMode(&g_FieldTextBoxes[index].cursor.drawModes[ctx], NULL, 0,
                    GetTPage(0, 0, 0x288, 0x1C0), &rect);
        addPrim(pOt, (u_long*)&g_FieldTextBoxes[index].cursor.sprites[ctx]);
        addPrim(pOt, (u_long*)&g_FieldTextBoxes[index].cursor.drawModes[ctx]);
    }

    g_FieldTextBoxes[index].background.tiles[ctx].x0 = x;
    g_FieldTextBoxes[index].background.tiles[ctx].y0 = y + 1;
    g_FieldTextBoxes[index].background.tiles[ctx].w = w;
    g_FieldTextBoxes[index].background.tiles[ctx].h = h - 2;
    if (!(g_FieldTextBoxes[index].flags & 0x40)) {
        addPrim(pOt, (u_long*)&g_FieldTextBoxes[index].background.tiles[ctx]);
        addPrim(pOt, (u_long*)&g_FieldTextBoxes[index].background.drawModes[ctx]);
    }
}
#endif














extern u8 g_SystemBackdropColor;
extern u8 D_800594D5;
extern u8 D_800594D6;
extern RECT D_800ADE9C[];

// Round 458 census (best body then was 63.05%: 1784 bytes against retail 1952,
// 446 instructions against 488; the round-554 note below has the current best).
// The structure is not missing a block:
// tools/scripts/m2c_draft.sh produces the same statement order, and m2c reads the
// same anchor (g_FieldTextBoxes->_pad[0x4A], i.e. symbol plus 0xAC), so what is
// left is allocation.
// Round 458 census, instruction count per call-delimited region (original vs this
// body): 17/17, 19/20, 6/6, 7/7, 4/4, tiles+arrow 45/40, arrow draw modes 13/10,
// arrow sprite 81/55, cursor draw modes 13/9, 6/6, 7/7, 3/3, cursor sprite 85/75,
// borders loop head 20/8, 6/6, 8/8, 6/3, 15/13, 9/9, loop sprite 78/57, portrait
// 14/20, 6/6, 7/7, 9/3, 8/9, 11/11, tail 42/38.
// The three big deficits are exactly the blocks where retail rebuilds the element
// base: retail keeps index in s6 (never spilled) and index times 0x498 in s0 for
// the whole function, then for every scalar field store emits lui at,%hi of
// g_FieldTextBoxes, addu at,at,s0 and the store with the RAW field offset as its
// immediate (sh t2,0x3F0(at) and friends: eight of those in the arrow sprite
// block alone, most of its 26-instruction lead). This body CSEs one
// g_FieldTextBoxes[index].<sub> pointer into a callee-saved register and writes
// +offset relative to it, which is two instructions cheaper per store; that is
// where the 42 missing instructions are, and the 63% fuzzy score is those address
// forms. Retail setRGB0 too goes through that pointer (sb s2,4(s1)), so retail
// mixes both forms inside one block.
// The borders loop recomputes the whole 7-instruction index times 0x498 chain
// every iteration (into s4) and spills five walking offsets to stack words
// 0x20/0x28/0x30/0x38/0x40: 0x140 plus i times 0x14, i times 0x14, 0xC8 plus i
// times 0xC, 0x50 plus i times 0xC and D_800ADE9C plus i times 8. The first four
// share ONE combined base, symbol plus 0xAC (0xAC+0x50 is borders.drawModes1,
// +0xC8 drawModes2, +0x140 borders.sprites1); the two sprite copies use a second
// anchor at symbol plus 0x1EC (sprites1 itself) plus i times 0x14. So retail runs
// two symbolic address families, not one box pointer.
// Frame: retail 0x70 saves s0 to s8; this body 0x80 and spills the index
// parameter at 0x20, i.e. retail has one more register of pressure than this body.
// Preset screen round 458 on this body: 2.7.2 -O2 -G8 63.05, 2.7.2 -G0 63.05,
// 2.6.0 66.33; 2.7.2-cdk and -O3 fail to compile this unit (cc1 exit 33 on
// another function in the file), so the preset is right.
// Measured and dead earlier: pointer locals per sub-struct 56.13; longhand 63.05
// (this one); longhand with pRect and a pHeight walking pointer in the borders
// loop 61.89; round 445 walking pointers for all four border arrays plus a RECT
// pointer (SetSprt(pSprites1); then pSprites2[p] = pSprites1[p]) 61.54, 1628
// bytes, 407 instructions, so adding live values does not buy retail address forms.
// Next idea for a round with budget: stop the scalar field stores from sharing the
// CSE that the call arguments create, e.g. pass a sprite pointer local to
// SetSprt/setRGB0 but write w/clut/u/v/h/x/y through the full
// g_FieldTextBoxes[index].continueArrow.sprites[0].field expression, and see
// whether each store then rebuilds at instead of using pointer plus offset.
// PARKED round 554: 63.63%, 1780 bytes (retail 1952), 445 instructions (retail 488).
// NAMED RESIDUAL: the box base. gcc CSEs it here - 'la $18,g_FieldTextBoxes+0xC4' plus
// $16 = index*0x498 - and every block is then two instructions (addu $16,$18,off;
// addu $16,$23,$16). Retail keeps ONLY the scaled index in s0, re-forms
// 'lui/addiu g_FieldTextBoxes+0xAC' after each call (two instructions) and writes each
// single-use scalar field with 'lui $at,%hi(sym+off); addu $at,$at,$s0;
// sh %lo(sym+off)($at)' (three instructions). The at-form is what a single-use store
// compiles to, so retail's compile did not keep the box base in a register; two
// instructions per block plus two per scalar store is the whole 42-instruction, 172-byte
// deficit. Retail's anchor constant is sym+0xAC = box+0xAC, i.e. 0x18 BELOW background
// (0xC4) and its first use is 'addiu a0,s1,0x18'; no source expression in this body
// produces 0xAC, so retail formed the element pseudo from a 0xAC constant.
// Round 554 measured: RECT* pRect = &rect used for all six SetDrawMode args 63.63 /
// 1780 / 445 (this body, best); plain &rect 63.05 / 1784 / 446.
// Dead earlier: pointer locals per sub-struct 56.13; walking pointers for all four border
// arrays plus a RECT pointer 61.54 / 1628 / 407; pRect plus a pHeight walker 61.89.
// Presets: 2.6.0 66.33, -G0 63.05, 2.7.2-cdk and -O3 do not compile this unit (cc1 exit
// 33 on another function).
// PARKED round 634: 63.63%, 1780 bytes (retail 1952), 445 instructions (retail 488).
// Body unchanged since round 554 and re-measured this round.
// NAMED RESIDUAL, now diagnosed down to the instruction form: retail keeps index times 0x498 in s0
// and its element base pseudo is sym+0xAC+index*0x498 (0xAC = background 0xC4 minus the 0x18
// DR_MODE pair, an under-base every use adds to: +0x18, +0x24, +0x30, +0x50, +0xC8, +0x140), yet its
// SCALAR stores do not use that base at all: each is the three-instruction maspsx expansion of a
// store whose address is sym+field plus the s0 register (lui at,%hi(sym+off); addu at,at,s0;
// sh %lo(sym+off)(at)). This body folds the element base once (at 0xC4) so every scalar store is
// one instruction (s1 plus delta) and every block is two (addu base, addiu arg); retail spends
// three and four. That folded-vs-unfolded pair is the whole 42-instruction, 172-byte deficit.
// To match, gcc has to hold the base at 0xAC and still leave the stores unrelated to it; no
// expression in this body produces 0xAC and gcc cancels any cast that tries to reintroduce it
// (a local (u8*)&g_FieldTextBoxes[index] + 0xAC - 0xAC folds back to the element base).
// Measured this round and dead: one FieldTextBox* pBox local for every access 58.04 / 1464 / 366;
// named locals for the repeated 0x80 / 0xC0 / 0x8 (the previous note hypothesis, that retail runs
// under more allocator pressure) 62.86 / 1784 / 446 - one instruction over the base body, so the
// pressure hypothesis is dead.
// Still valid from earlier rounds: per-sub-struct pointer locals 56.13; longhand 63.05 / 1784 / 446;
// pRect plus a pHeight walker 61.89; walking pointers for the four border arrays plus a RECT pointer
// 61.54 / 1628 / 407; plain &rect instead of pRect 63.05.
// Presets: 2.6.0 66.33, -G0 63.05; 2.7.2-cdk and -O3 do not compile this unit (cc1 exit 33 on
// another function).
// PARKED round 604: 63.63%, 1780 / 1952 bytes, 445 / 488 instructions - body unchanged, re-measured.
// THE 0xAC ANCHOR IS REACHABLE, and this is how: an explicit u_char* under-base
//   u_char *pPrim = (u_char *)&g_FieldTextBoxes[index] + 0xAC;
// compiles to exactly retail's shape (proved with cc1_probe.sh on this unit):
//   la $17,g_FieldTextBoxes+172 (0xAC) ... addu $17,$16,$17 with $16 = index*0x498,
//   then 'addu $4,$17,24' for background.drawModes[0] and 'addu $4,$17,36' for [1],
//   and the direct-indexed scalar stores still come out in retail's three-instruction
//   form 'sh $2,g_FieldTextBoxes+1008($16)' (assembler expands it through $at).
// So the recipe for the next round is: keep every pointer argument as
// (TYPE *)(pPrim + delta) with delta = absolute_offset - 0xAC, and keep every scalar
// field store spelled g_FieldTextBoxes[index].<field> = v (never through a pointer,
// never through pPrim, or gcc folds it and the at-triple disappears).
// The deltas that the retail object shows: background.drawModes[0] 0x18, [1] 0x24,
// tiles[0] 0x30, tiles[1] 0x40; borders.drawModes1[0] 0x50, drawModes2[0] 0xC8,
// sprites1[0] 0x140, sprites2[0] 0x208; cursor 0x2D0 (drawModes 0x2D8 / 0x2E4,
// sprites[0] 0x2F0, sprites[1] 0x304); continueArrow 0x318 (drawModes 0x31C / 0x328,
// sprites[0] 0x334, sprites[1] 0x348); portrait 0x380 (drawModes 0x384 / 0x390,
// polys[0] 0x398, polys[1] 0x3C0). Retail also starts two of its later pointers from
// sym+0x1EC (the border sprite base that is still live in a register) instead of from
// sym+0xAC, so a couple of group deltas there read 0x240 / 0x258 / 0x280 off 0x1EC.
// Probe answer worth keeping: '(u_char *)&box.background.drawModes[0] - 0x18' does NOT
// work - gcc cancels the -0x18 against the +0x18 of the first use and the base comes
// back out as sym+0xC4.
// PARKED round 638: 67.61%, 1784 bytes (retail 1952), 446 instructions (retail 488).
// THE 0xAC INLINE UNDER-BASE WORKS and this body now uses it: every pointer argument is spelled
// (TYPE *)((u_char *)&g_FieldTextBoxes[index] + 0xAC + delta) with the deltas the retail object
// shows (background 0x18/0x24/0x30/0x40; arrow 0x31C/0x328/0x334/0x348; cursor
// 0x2D8/0x2E4/0x2F0/0x304; borders 0x50/0xC8/0x140/0x208 walked by drawMode1Offset,
// drawMode2Offset, sprite1Offset, sprite2Offset; portrait 0x380/0x38C/0x398/0x3C0), and every
// scalar field store stays g_FieldTextBoxes[index].field = v. Mechanism, measured: a live
// pPrim local (65.98 / 1636 / 409) lets gcc fold the scalar stores onto that pseudo, one
// instruction each instead of retail's three-instruction at-triple; the inline expression is
// rematerialised per block, so the prologue is la $10,g_FieldTextBoxes+172 / addu $18,$16,$10 /
// addu $4,$18,24 and the stores become sh $10,g_FieldTextBoxes+1008($22). Old struct-field body
// was 63.63 / 1780 / 445.
// NAMED RESIDUAL: the base register of those at-triples and the frame. Retail uses its bare
// scaled index s0 = index*0x498 as the store base and re-forms sym+0xAC per block into s1; this
// body holds the element base in one callee-saved register ($22) and takes it as the store base,
// and its frame is 0x78 (vars= 56, regs= 10/0) against retail's 0x70. 42 instructions (168
// bytes) are still missing, spread over the borders loop and the sprite blocks - the borders
// loop recomputes the index chain there whereas retail reuses the outer one.
// Measured this round: pPrim local 65.98 / 1636 / 409; inline under-base 67.61 / 1784 / 446.
// Dead in earlier rounds: per-sub-struct pointer locals 56.13; longhand struct fields 63.05;
// pRect plus a pHeight walker 61.89; walking pointers for all four border arrays 61.54; plain
// &rect 63.05. Presets: 2.6.0 66.33, -G0 63.05; 2.7.2-cdk and -O3 do not compile this unit
// (cc1 exit 33 on another function).
// PARKED round 639: 67.61% / 1784 bytes (retail 1952) / 446 insns (retail 488).
// Re-measured this round from the round-638 body: 67.61 / 1784 / 446, confirmed live (not stale).
// WHY RETAIL IS 42 INSTRUCTIONS LONGER - measured, this is the whole residual: retail
// re-forms the primitives family anchor 'la sym+0xAC' TEN times (asm lines 26, 61, 81, 109,
// 134, 149, 199, 224, 236, 304) and 'la sym+0x1EC' four times, i.e. 3 instructions per block
// (lui+addiu+addu with the scaled index). This body keeps ONE base pseudo (sym+0xAC+i*0x498)
// live in a callee-saved register across the whole function, so each pointer argument costs a
// single addiu, and the freed/extra register is then spent spilling index to a stack slot
// (frame 0x78 vs retail's 0x70). Retail keeps index in s6 and the scaled index i*0x498 in s0
// and re-materialises the anchor per block.
// Tried this round, all FOUR are parked-measured, keep whichever you can beat:
// - goto-form borders loop (levers.md loop.c hoisting: if(c){scan: ...; if(c) goto scan;}):
//   68.29 / 1708 / 427 - best objdiff, but 76 bytes further from retail; the goto does stop
//   loop.c hoisting the anchor, and gcc then recomputes less than retail does, not more.
// - the borders loop's second sprite written through a running-bytes pointer
//   pSprite2 = (SPRT*)((u_char*)&g_FieldTextBoxes[index] + 0x1EC + sprite2Offset) instead of
//   'borders.sprites[0][i]' + a 0x208 copy source: 65.85 / 1744 / 436. This IS retail's shape
//   (asm F848: s0 = i*0x498 + sprite2Offset, s2 = s0 + sym+0x1EC, then the field stores are
//   at-triples 'sh v0,g_FieldTextBoxes+0x1F4($at)' with $at = sym + s0, and the sprites2 copy
//   source is s0 + sym+0x2B4): it removes 10 instructions (the i*0x14 chains) but scores lower.
// - and the same plus fully-qualified struct fields (&g_FieldTextBoxes[index].cursor.drawModes[0]
//   etc.) for every non-loop pointer argument: 66.94 / 1728 / 432. Longhand does drop the
//   shared +0xAC subexpression, but gcc then keeps '&g_FieldTextBoxes[index]' itself in a
//   register instead, so the per-block la/addu never appears.
// CONCLUSION for the next lane: the missing instructions are an ALLOCATION choice (one live
// base pseudo vs per-block rematerialisation), not a missing statement - every call, store,
// copy and branch of retail's borders loop is present, and the loop's rect x/y/w/h come from
// the D_800ADE9C RECT table exactly as this body reads them. Do not hunt for a missing block.
// Try next: force gcc to rematerialise by making the anchor unequal per block without a common
// subexpression (e.g. take the address of a 0xAC-anchored object through a SECOND overlaid
// array name so the hi/lo pairs differ), or find the source spelling that makes gcc spend the
// register elsewhere (the register pressure in retail is HIGHER, not lower).
// PARKED round 642, re-measured live (not stale): 67.61% / 1784 bytes (retail 1952) / 446 insns (retail 488).
// CORRECTION to the round-639 note below: this body DOES produce retail at-triples for the scalar
// stores - the stride goes into $22 = index*0x498 and a store compiles to
// sh $10,g_FieldTextBoxes+1008($22) - and it re-forms the anchor per block exactly like retail
// (la $10,g_FieldTextBoxes+172 / addu $16,$10,820 / addu $16,$22,$16). Per-block rematerialisation of
// the anchor is therefore NOT what is missing, so do not spend a lane on it.
// WHERE THE 42 MISSING INSTRUCTIONS ARE (located this round by aligning the two objects objdump
// mnemonic streams with difflib): 10 are the borders loop own stride re-form (retail F7B4..F7BC
// rebuilds index*0x498 into $s4 inside the loop); 4 are lui/addiu/addu anchor re-forms in the arrow
// and cursor sprite blocks where this body adds an offset to an anchor register it already holds; the
// rest are the reloads retail pays before each sprite-copy source.
// CAUSE, measured: allocation only. This body spills index to the stack and keeps the anchor+stride
// pair in $18/$22 (visible cost: the move $22,$16 / move $fp,$22 pair at the top) with a 0x78 frame
// against retail 0x70; retail keeps index in $s6 and lets the stride register be clobbered, which is
// why it re-forms the stride inside the loop. Call count, store count and branches are identical.
// No new spelling measured this round; round 639 already measured the goto-form loop at 68.29% / +76
// bytes and every earlier dead spelling is listed in the two notes below.
// REDO round 656: 68.61% NEW BEST, 1828 bytes (retail 1952), 457 instructions (retail 488).
// The gain is the borders loop's source rect: reading the table as direct subscripts
// D_800ADE9C[i].x/.y/.w/.h (and dropping the walking RECT *pSrcRect local) is 68.61 / 1828 / 457
// against the round-642 body's 67.61 / 1784 / 446, i.e. +1.00 point and 11 instructions closer to
// retail. Evidence that the subscript form is retail's: retail's loop reads rect.x through a spilled
// walking pointer (lw 0x40(sp)), rect.y and rect.w through a rematerialised lui/addiu of D_800ADE9C
// plus i*8 standing in $s3, and rect.h through a SECOND walking pointer that starts at
// D_800ADE9C+6 - a mixture only an index expression produces; the pure walking-pointer body cannot
// produce the two rematerialised base forms.
// NAMED RESIDUAL, unchanged in kind and now measured at 31 instructions (124 bytes): retail keeps
// index in $s6 and the scaled stride index*0x498 in $s0, re-forms the primitive anchor
// lui/addiu sym+0xAC ten times (once per block, after each call) and derives the block base with
// addiu +delta / addu +stride; this body keeps the combined base sym+0xAC+stride live in one
// callee-saved register instead and spills i*8, the four walking offsets and the index.
// Retail also keeps i*8 in a register ($s3) where this body spills it, so the remaining deficit is
// still one allocation choice, not a missing statement: call count, store count, branch count and
// every relocation are identical.
// Tried this round and dead: nothing else - one spelling was measured, it was the best, and the
// lane's remaining budget went to re-measuring the old body so the note above is honest.
// From round 642, still valid: the borders loop's in-loop stride re-form (retail rebuilds
// index*0x498 into $s4) and the reloads before each sprite-copy source are retail paying for the
// same pressure; round 639's goto-form loop 68.29 / 1708 / 427 and the running-bytes sprite2 pointer
// 65.85 / 1744 / 436; round 634's two-dimensional SPRT(*)[10] view 81.17 in func_8007E1C0 (different
// function). Presets: 2.6.0 66.33, -G0 63.05, 2.7.2-cdk and -O3 do not compile this unit.
// Permuter: PERMUTER_NONE (839 iterations, round 640).
// Next idea: give the index-dependent stride the register retail gives it (i*8 in $s3) by making the
// loop's own index arithmetic the only use of i, and see whether the base then has to be re-formed.
// REDO round 657: 72.15% NEW BEST, 1780 bytes (retail 1952), 445 instructions (retail 488).
// Two changes from the round-656 body (68.61 / 1828 / 457), both kept: (1) the borders loop is
// written as 'i = 0; if (i < 8) { label: ... i++; if (i < 8) goto label; }' so loop.c sees no
// NOTE_INSN_LOOP_BEG and hoists nothing (69.40 / 1744 / 436); (2) the walking 'SPRT *pSprite'
// local is dropped and every use spells the primitive address out again (72.15 / 1780 / 445).
// Effect measured: index now stays in a callee-saved register ($s7; retail $s6) instead of being
// spilled, and the frame is 0x68 against retail 0x70 - the two directionally-right moves of three.
// NAMED RESIDUAL (52 instructions / 172 bytes short): retail re-forms lui/addiu sym+0xAC once per
// block and derives the block base with addiu +delta / addu +stride (ten times, after each call),
// and pays a 3-insn $at triple for every scalar store through a sprite field; this body keeps the
// anchor (sym+0xAC) in one register AND anchor+stride in another for the whole function, so each
// block costs one insn where retail pays three. Same call count, store count, branch count and
// relocations, so this is one allocation choice, not a missing statement.
// Try next: raise the live pressure the way retail does rather than lowering it - the remaining
// difference is which values win the nine callee-saved registers (retail: index, i, stride, two
// rect walkers; this body: anchor, anchor+stride, block bases).
// REDO round 660: 74.90% (NEW BEST), 1780 bytes (retail 1952), 445 instructions (retail 488).
// The stored body did NOT compile at HEAD - the header renamed 'borders.sprites1[]' to
// 'borders.sprites[0][]', so this park had been scoring a stale object. Fixed the three
// 'sprites1[i]' uses to 'sprites[0][i]' and re-measured: 72.15 / 1780 / 445, i.e. the round-657
// number is confirmed, not stale. Then one measured gain: the four offset counters are declared
// WITHOUT initializers at the top and assigned just before the borders loop, which is where retail
// initializes them too (asm F3FC-F438, after SetTile and interleaved with the setRGB0 stores) ->
// 74.90 / 1780 / 445, same size, +2.75 points. Everything else about the body is unchanged.
// NAMED RESIDUAL (43 instructions / 172 bytes short): retail rematerialises the anchor
// 'lui/addiu g_FieldTextBoxes+0xAC' once per block (10 times, after each call) and re-forms
// 'addiu +delta' then 'addu stride' per use, so a block base costs it 3-4 instructions; this body
// keeps the CSE'd anchor (sym+0xAC) live in one callee-saved register AND the summed anchor+stride
// in another for the whole function, so each pointer argument costs a single addiu. Frame 0x68
// against retail 0x70: retail spills a sixth local (the D_800ADE9C rect walker, slot 0x40) that this
// body keeps in a register. Call count (32), store count, branch count and every relocation are
// identical, so this is an allocation/rematerialisation decision, not a missing statement.
// Measured dead this round (all re-measured live, not stale): folding the anchor into the per-use
// offsets ('+ 0xC4', '+ 0xD0', '+ 0x3C8', ... instead of '+ 0xAC + delta') = 70.57 / 1752 / 438 -
// gcc then keeps '&g_FieldTextBoxes[index]' and every use is one addiu, so this is the longhand
// result again in a different spelling; adding a 'RECT* pSrcRect' walker for rect.x (retail's shape
// for that one read) = 74.55 / 1792 / 448, four more instructions than retail's and 0.35 lower.
// Try next: RAISE pressure, do not lower it - every spelling that removed a live pseudo scored
// lower (this round, rounds 638/639/642/656). Retail's extra live value is the spilled rect walker
// slot, so a body that genuinely walks the D_800ADE9C rect table in one place and indexes it in
// another (which is retail's mixture: x from a spilled walker, h from a register walker at +6, y/w
// from base+i*8) is the untried direction.
// PARKED 74.90% (round 695, re-measured live from HEAD): 1780 bytes / 445 insns against retail 1952 / 488, frame 0x68 against retail 0x70. NAMED RESIDUAL: gcc hoists the anchor 'g_FieldTextBoxes + 0xAC' into a callee-saved register (s3) for the whole function and derives every call argument with one addiu; retail never keeps it - it re-forms lui/addiu sym+0xAC per block (twice already inside the first block, right after the s2 slot is overwritten with g_FieldContinueArrowFrameRects) and pays 'addiu delta' plus 'addu stride' per argument, which is the whole 35-instruction / 172-byte deficit. Retail's nine callee-saved registers hold index (s6), index times 0x498 (s0 before the loop, s4 inside it), i (s5), i times 8 (s3), the border-h walker (s7), pRect (fp) and five spilled offsets at 0x20/0x28/0x30/0x38/0x40; this body has one spare, so the anchor wins it. Measured this round and dead: the m2c-derived walker mix (rect.x from a spilled D_800ADE9C walker, y/w from D_800ADE9C[i], h from a register walker at +6, do-while loop) = 74.10 / 1812 / 453 - the walkers do buy the 8 extra instructions but lose 0.8 points. New evidence for the next round (from tools/scripts/m2c_draft.sh on this stub): the border loop really is a do-while, and retail reads the same rect table three different ways (walker for x, base+i times 8 for y and w, a second walker at +6 for h), so a body that walks the table in one place and indexes it in another is confirmed retail's own mixture, not an artifact. Try next: break the shared anchor by writing every primitive address as a member expression of its own sub-struct (background, cursor, continueArrow, borders drawModes1/sprites, portrait) so no single symbolic base covers the function and gcc has to re-form per family. Earlier rounds, all measured: pointer locals per sub-struct 56.13; longhand 63.05; pRect plus a pHeight walker 61.89; walking pointers for all four border arrays 61.54; folding the anchor into per-use offsets 70.57; a pSrcRect walker for rect.x only 74.55; goto-form loop 68.29 and 72.15 (the round-657 body, 1780 bytes, is this one). Presets: 2.6.0 66.33, -G0 63.05, 2.7.2-cdk and -O3 fail to compile this unit. Permuter PERMUTER_NONE (839 iterations, round 640).
// Round 716 (redo lane, re-measured LIVE from HEAD: 74.90 / 1780 bytes / 445 insns against retail 1952 / 488, frame 0x68 against 0x70 - unchanged). Two new spellings measured and dead, both costing the shared anchor on purpose: (a) every primitive address written as a member expression of its own sub-struct (&..background.tiles[0], &..cursor.sprites[0], &..borders.sprites[1][i], &..portrait.polys[0]) with the borders loop left on the 0xAC counters = 72.98 / 1748 / 437 - gcc stops sharing the anchor and instead derives each block base with an extra addiu, exactly the 'member expression' idea the round-695 note proposed, so it is now measured dead; (b) the rect-table mixture with the h walker derived from the ARROW symbol the way retail does it (pSrcRect = D_800ADE9C walker for x, D_800ADE9C[i] for y and w, pHeightSrc = (u16*)((u_char*)g_FieldContinueArrowFrameRects - 0x62) for h, matching retail's 'addiu s7,s2,-0x62' off the arrow symbol) = 73.93 / 1808 / 452, seven instructions closer to retail's 488 but 0.97 lower - so the walker mixture buys instructions without buying the anchor re-form. Conclusion for the next round: the anchor 0xAC is genuinely CSE'd by retail too (its 'addiu s1,t2,0x318' after a fresh lui/addiu sym+0xAC is a RELOAD of the CSE'd anchor, not a different spelling), so the residual is purely how long that pseudo stays allocated; nothing in the source spelling measured so far moves it.
// PARKED 79.44% (round 737 recovery, measured live): 1828 bytes / 457 insns against retail 1952 / 488, frame 0x68 against 0x70.
// NEW BEST this round: a RECT* pSrcRect = D_800ADE9C local, assigned once before the borders loop and used for the loop's four rect reads, 78.58 -> 79.44 (the inherited HEAD body, without it, is 78.58 / 1864 / 466 and is 88 bytes short instead of 124). It takes the borders loop from 9 instructions over retail to 1 over; the remaining shortfall moves into the cursor block after its GetClut (4 over -> 15 short there).
// NAMED RESIDUAL (all of it): retail REMATERIALISES la(g_FieldTextBoxes + 0xAC) in every block (its reload pass spills and re-forms the symbol, which is legal for a symbol address) and pays lui %hi + addiu %lo + addiu family-offset + addu stride = 4 insns per primitive argument; this body cse2s the anchor into one callee-saved register and precomputes anchor + index*0x498 in a second, so each argument is a single addiu. Measured per call block against the object this round: 16 short in the block after SetTile, 10 short in the arrow block after GetClut, 15 short in the cursor block after GetClut, 5-6 short at each GetTPage/SetDrawMode pair (x4), versus surpluses of only +2/+4/+5 at the three blocks whose member-lvalue stores go through the at-form.
// Corroboration that the source is not a single pointer: retail folds THREE different symbol offsets into its hi/lo pairs - g_FieldTextBoxes + 0xAC (background, arrow, cursor, borders draw modes), + 0x1EC (portrait draw modes and SetPolyFT4) and + 0x2B4 (the borders sprite copy destination) - so each family carries its own la, i.e. the anchor pseudo is spilled, not held.
// The u/v/w/h/x0/y0 stores are confirmed flat at-form member stores in retail too (lui at, addu at,at,index-offset, sb/sh), so the member-lvalue spelling inherited from the round-737 wip is correct and stays.
// Also measured this round and dead: pSrcRect assigned before the loop but indexed for all four fields (this body) is the best 79.44; leaning on the indexed D_800ADE9C[i] form for x is the 78.58 variant; from earlier rounds (all re-measured live): sub-struct pointer locals 56.13, longhand 63.05, member expressions per sub-struct 72.98, rect-table mixture with an h walker derived from the arrow symbol 73.93, folding the anchor into per-use offsets 70.57, pSrcRect for rect.x only 74.55, goto-form loop 68.29/72.15. Presets: 2.6.0 66.33, -G0 63.05, 2.7.2-cdk and -O3 do not compile this unit. Permuter PERMUTER_NONE (round 640).
// Try next: something that pushes the anchor out of its register - retail's live set at the arrow/cursor blocks is index, stride, i, the arrow symbol, the h walker, pRect and the rect base, against this body's index, stride, anchor, anchor+stride, i, pRect. Nothing that LOWERS the count has ever scored higher.
extern FieldTextBox g_FieldTextBoxBg[] __asm__("g_FieldTextBoxes");
extern FieldTextBox g_FieldTextBoxArrow[] __asm__("g_FieldTextBoxes");
extern FieldTextBox g_FieldTextBoxCursor[] __asm__("g_FieldTextBoxes");
extern FieldTextBox g_FieldTextBoxBorder[] __asm__("g_FieldTextBoxes");
extern FieldTextBox g_FieldTextBoxPortrait[] __asm__("g_FieldTextBoxes");
// PARKED 80.32% (round 751, NEW BEST over 79.44): 1824 bytes / 456 insns against retail 1952 / 488.
// THE CHANGE: the box is now reached through FIVE distinct symbol names for the same address, one per
// block (g_FieldTextBoxBg/Arrow/Cursor/Border/Portrait, each 'extern FieldTextBox x[] __asm__("g_FieldTextBoxes")',
// declared LIVE above this park so un-park/repark keep them). That is round 690's lever from this unit
// (a second extern of the same symbol stops cse hoisting its address) at block granularity: cc1 can no longer
// fold the five anchors into one callee-saved register, and the compiled object now has FIVE
// 'la $rN,g_FieldTextBoxes+172' re-forms against retail's five, where the inherited body had one anchor plus
// a precomputed anchor+stride. Measured in the same place: 79.44 -> 80.32, 1828 -> 1824 bytes, 457 -> 456 insns.
// WHERE THE REST STILL GOES (per-call-segment instruction counts, retail vs this body): the borders loop
// segment is 63 vs 52, the cursor block after its GetClut 64 vs 38, the arrow block after its GetTPage 56 vs 35,
// and the block after the first SetSemiTrans (TILE copy + arrow rect seeding) 32 vs 21. Everything else is
// within 1-2. Retail re-forms la(sym+0xAC) MORE THAN ONCE INSIDE a block too (arrow: 0xF4C8 for the 0x318 draw
// modes, 0xF52C for 0x334, 0xF558 for the 0x348 copy destination; cursor: 0xF630 for 0x2D0, 0xF694 for 0x2F0),
// so the next lever is FINER granulation: give each statement family inside a block its own alias name. Not tried
// yet - this round only had time for block granularity.
// ROUND 764 (re-do lane): this 80.32 body is unchanged and re-measured live (456 insns / 1824 bytes, retail 488 / 1952). The round-751 park named one untried lever - FINER alias granulation, one symbol name per statement family - and it is now measured, both ways, and dead:
//  (a) all nine extra names (BgColor, BgCopy, ArrowColor, ArrowCopy, CursorColor, CursorCopy, BorderCopy, PortraitPoly, PortraitCopy, each extern FieldTextBox[] __asm__("g_FieldTextBoxes")): 490 insns / 1960 bytes / 71.65%, 580 differing lines. The SIZE lands within 8 bytes of retail's for the first time, but the re-forms come out where gcc wants them (before the block, not before the call group) and the whole callee-saved set rotates (the stride moves from s1 to s0), so the rows do not align.
//  (b) the six-way subset (drop the BgColor and the two Portrait splits): 486 insns / 1944 bytes / 72.34%, 518 differing lines - same story. (c) BorderCopy alone: 465 / 1860 / 78.89. No subset beats 80.32.
// Why the count cannot be bought this way: 14 source aliases compile to only 8 la $N,g_FieldTextBoxes+K in the .s (7 of them +172), against retail's 14 re-forms - cc1 still unifies what it can, so the leftover deficit is the anchor pseudo's LIFETIME, not the number of names (tools/rounds/levers.md, a-shared-symbol-anchor-with-addiu-deltas-is-a-cse-reload, round 716 appendix, says the same).
// Everything else in the park below stands. Next direction if this is tried again: read the allocno priorities out of cc1 -dl for the anchor and the stride rather than re-spelling addresses.
// ROUND 760 (re-do lane): un-parked and re-measured LIVE at 80.32 / 1824 bytes / 456 insns against retail 1952 / 488, unchanged. No fresh body was written from m2c_draft.sh: its draft
// spells the same `_pad[0x4A]` (0xAC) anchor + delta this body already uses, per statement, so it is the parked spelling flattened. NEW MEASUREMENT, and it closes round 751's
// 'finer alias granulation' direction at the MECHANISM (tools/scripts/cc1_probe.sh, ~10 s, snippet of four calls spelled `Call((char*)&g_S[index] + 0xAC + DELTA, 0)` with DELTA
// 0x18/0x24/0x318/0x328): cc1 emits ONE `la $2,g_S+172`, ONE `addu $16,$16,$2` (index*16 + sym+0xAC, kept in a callee-saved register) and one `addu $4,$16,DELTA` per statement -
// i.e. cc1 shares the SUM (anchor + stride) and gives each use a displacement. Retail pays the OTHER shape: `lui/addiu sym+0xAC` + `addiu t2,DELTA` + `addu s1,s0,t2` per statement,
// four instructions, which needs the sum pseudo to DIE at every statement rather than to be re-spelled. That is why 14 source aliases compiled to 8 re-forms: an alias moves the
// ANCHOR, never the sum's lifetime. Anchor census (this body vs retail): +0xAC 5 vs 10, +0x1EC 0 vs 4, +0x2B4 0 vs 1 - so 10 of retail's 15 anchor re-forms (20 of its instructions)
// are bought purely by losing the sum, and the body's 32-instruction deficit is that plus the per-statement addiu/addu. Everything else in the note below stands unchanged.
// ROUND 773 (re-do lane): un-parked and re-measured LIVE at 80.32 / 1824 bytes / 456 insns against retail 1952 / 488 - unchanged, still the best known. No new body from m2c_draft.sh: the draft spells the SAME single-live-anchor form (temp_s1 = temp_s0 + &g_FieldTextBoxes->_pad[0x4A], then +delta per statement) that this park already uses.
// NEW CENSUS this round, from an aligned instruction diff of retail's .s against this body's cc1 .s - where the 32 missing instructions are:
//  (1) ten re-forms of the +0xAC anchor in retail, 2 insns each (lui %hi + addiu %lo) = 20 of the 32. This body emits ONE 'la $18,g_FieldTextBoxes+172' and keeps it live across the whole function, so every block base is a single addu/addiu off it. Anchor addends: retail +0xAC x10, +0x1EC x4, +0x2B4 x1; this body +0xAC x5.
//  (2) retail's +0x1EC (0xAC+0x140, borders sprites[0] base) and +0x2B4 (0xAC+0x208, the sprite-copy destination) are the same anchor with the constant folded in, and its sb/sh sprite-field stores are the at-form (lui at, addu at,at,stride, store) - this body emits those too, in the same shape.
//  (3) the count difference that explains WHY retail loses the anchor: retail's live set is ONE value bigger than this body's. Retail spills sprite2Offset to frame slot 0x28 (lw / addiu 0x14 / sw every iteration) where this body holds it in $s6, and retail keeps a second rect walker for the height (s7 = &borderRects[0].h, formed before the loop as 'addiu s7,s2,-0x62' off the live arrow-symbol register) which this body does not have at all - frame 0x70 against this body's 0x68 is exactly those two words. With one spare callee-saved register the anchor wins it and is never rematerialised; retail has none, so reload rematerialises it.
// Settled and not to be redone: presets (2.6.0 66.33, -G0 63.05, 2.7.2-cdk and -O3 do not compile this unit), the permuter (PERMUTER_NONE, 839 iterations, round 640), every alias/member/walker spelling listed above. Next round's two options: (a) buy the anchor's register away by introducing exactly retail's missing live value - a height walker formed BEFORE the borders loop and used for both 'rect.h' and the sprite h store - which round 716 measured only as part of a three-way rect mixture (73.93), never alone; (b) read the allocno priorities for the anchor and the stride out of cc1 -dl instead of re-spelling addresses.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/field/nonmatchings/dialogue/text_box_render", FieldTextBoxInitializePrimitives);
#else
void FieldTextBoxInitializePrimitives(int index) {
    RECT rect;
    RECT* pRect;
    RECT* pSrcRect;
    int sprite1Offset;
    int sprite2Offset;
    int drawMode2Offset;
    int drawMode1Offset;
    int i;

    // Background
    SetDrawMode((DR_MODE*)((u_char*)&g_FieldTextBoxBg[index] + 0xAC + 0x18), NULL, 0, GetTPage(0, 2, 0x280, 0x1F0), NULL);
    SetDrawMode((DR_MODE*)((u_char*)&g_FieldTextBoxBg[index] + 0xAC + 0x24), NULL, 0, GetTPage(0, 2, 0x280, 0x1F0), NULL);
    SetTile((TILE*)((u_char*)&g_FieldTextBoxBg[index] + 0xAC + 0x30));
    pRect = &rect;
    i = 0;
    sprite1Offset = 0x140;
    drawMode2Offset = 0xC8;
    sprite2Offset = 0;
    drawMode1Offset = 0x50;
    setRGB0((TILE*)((u_char*)&g_FieldTextBoxBg[index] + 0xAC + 0x30), g_SystemBackdropColor, D_800594D5, D_800594D6);
    SetSemiTrans((TILE*)((u_char*)&g_FieldTextBoxBg[index] + 0xAC + 0x30), 1);
    *(TILE*)((u_char*)&g_FieldTextBoxBg[index] + 0xAC + 0x40) = *(TILE*)((u_char*)&g_FieldTextBoxBg[index] + 0xAC + 0x30);

    //     // Continue arrow
    rect.x = g_FieldContinueArrowFrameRects[0].x;
    rect.y = g_FieldContinueArrowFrameRects[0].y;
    rect.w = g_FieldContinueArrowFrameRects[0].w;
    rect.h = g_FieldContinueArrowFrameRects[0].h;
    SetDrawMode((DR_MODE*)((u_char*)&g_FieldTextBoxArrow[index] + 0xAC + 0x31C), NULL, 0, GetTPage(0, 0, 0x298, 0x1C0), pRect);
    SetDrawMode((DR_MODE*)((u_char*)&g_FieldTextBoxArrow[index] + 0xAC + 0x328), NULL, 0, GetTPage(0, 0, 0x298, 0x1C0), pRect);
    SetSprt((SPRT*)((u_char*)&g_FieldTextBoxArrow[index] + 0xAC + 0x334));
    setRGB0((SPRT*)((u_char*)&g_FieldTextBoxArrow[index] + 0xAC + 0x334), 0x80, 0x80, 0x80);
    g_FieldTextBoxArrow[index].continueArrow.sprites[0].w = 0xC;
    g_FieldTextBoxArrow[index].continueArrow.sprites[0].clut = GetClut(0x100, 0xF6);
    g_FieldTextBoxArrow[index].continueArrow.sprites[0].u0 = 0x80;
    g_FieldTextBoxArrow[index].continueArrow.sprites[0].v0 = 0xC0;
    g_FieldTextBoxArrow[index].continueArrow.sprites[0].h = 0x8;
    g_FieldTextBoxArrow[index].continueArrow.sprites[0].x0 = 0x0;
    g_FieldTextBoxArrow[index].continueArrow.sprites[0].y0 = 0x0;
    *(SPRT*)((u_char*)&g_FieldTextBoxArrow[index] + 0xAC + 0x348) = *(SPRT*)((u_char*)&g_FieldTextBoxArrow[index] + 0xAC + 0x334);

    //     // Cursor
    rect.x = g_FieldCursorFrameRects[0].x;
    rect.y = g_FieldCursorFrameRects[0].y;
    rect.w = g_FieldCursorFrameRects[0].w;
    rect.h = g_FieldCursorFrameRects[0].h;
    SetDrawMode((DR_MODE*)((u_char*)&g_FieldTextBoxCursor[index] + 0xAC + 0x2D8), NULL, 0, GetTPage(0, 0, 0x288, 0x1C0), pRect);
    SetDrawMode((DR_MODE*)((u_char*)&g_FieldTextBoxCursor[index] + 0xAC + 0x2E4), NULL, 0, GetTPage(0, 0, 0x288, 0x1C0), pRect);
    SetSprt((SPRT*)((u_char*)&g_FieldTextBoxCursor[index] + 0xAC + 0x2F0));
    setRGB0((SPRT*)((u_char*)&g_FieldTextBoxCursor[index] + 0xAC + 0x2F0), 0x80, 0x80, 0x80);
    g_FieldTextBoxCursor[index].cursor.sprites[0].h = 0xC;
    g_FieldTextBoxCursor[index].cursor.sprites[0].clut = GetClut(0x100, 0xF6);
    g_FieldTextBoxCursor[index].cursor.sprites[0].u0 = 0x80;
    g_FieldTextBoxCursor[index].cursor.sprites[0].v0 = 0xC0;
    g_FieldTextBoxCursor[index].cursor.sprites[0].w = 0x8;
    g_FieldTextBoxCursor[index].cursor.sprites[0].x0 = 0x0;
    g_FieldTextBoxCursor[index].cursor.sprites[0].y0 = 0x0;
    *(SPRT*)((u_char*)&g_FieldTextBoxCursor[index] + 0xAC + 0x304) = *(SPRT*)((u_char*)&g_FieldTextBoxCursor[index] + 0xAC + 0x2F0);
    g_FieldTextBoxCursor[index].continueArrowTimer = 2;

    //     // Borders
    pSrcRect = D_800ADE9C;
    if (i < 8) {
    bordersLoop:

        rect.x = pSrcRect[i].x;
        rect.y = pSrcRect[i].y;
        rect.w = pSrcRect[i].w;
        rect.h = pSrcRect[i].h;
        SetDrawMode((DR_MODE*)((u_char*)&g_FieldTextBoxBorder[index] + 0xAC + drawMode1Offset), NULL, 0,
                    GetTPage(0, 2, 0x280, 0x1F0), pRect);
        SetDrawMode((DR_MODE*)((u_char*)&g_FieldTextBoxBorder[index] + 0xAC + drawMode2Offset), NULL, 0,
                    GetTPage(0, 2, 0x280, 0x1F0), pRect);
        SetSprt((SPRT*)((u_char*)&g_FieldTextBoxBorder[index] + 0xAC + sprite1Offset));
        setRGB0((SPRT*)((u_char*)&g_FieldTextBoxBorder[index] + 0xAC + sprite1Offset), 0x80, 0x80, 0x80);
        g_FieldTextBoxBorder[index].borders.sprites[0][i].clut = GetClut(0x100, 0xF4);
        SetSemiTrans((SPRT*)((u_char*)&g_FieldTextBoxBorder[index] + 0xAC + sprite1Offset), 1);
        g_FieldTextBoxBorder[index].borders.sprites[0][i].u0 = 0x80;
        g_FieldTextBoxBorder[index].borders.sprites[0][i].v0 = 0xC0;
        g_FieldTextBoxBorder[index].borders.sprites[0][i].w = pSrcRect[i].w;
        g_FieldTextBoxBorder[index].borders.sprites[0][i].x0 = 0x0;
        g_FieldTextBoxBorder[index].borders.sprites[0][i].y0 = 0x0;
        g_FieldTextBoxBorder[index].borders.sprites[0][i].h = pSrcRect[i].h;
        *(SPRT*)((u_char*)&g_FieldTextBoxBorder[index] + 0xAC + 0x208 + sprite2Offset) =
            *(SPRT*)((u_char*)&g_FieldTextBoxBorder[index] + 0xAC + sprite1Offset);
        drawMode1Offset += 0xC;
        drawMode2Offset += 0xC;
        sprite1Offset += 0x14;
        sprite2Offset += 0x14;
        i++;
        if (i < 8) goto bordersLoop;
    }

    //     // Portrait
    rect.y = 0;
    rect.x = 0;
    rect.h = 0xFF;
    rect.w = 0xFF;
    SetDrawMode((DR_MODE*)((u_char*)&g_FieldTextBoxPortrait[index] + 0xAC + 0x380), NULL, 0, GetTPage(1, 0, 0x2C0, 0x100), &rect);
    SetDrawMode((DR_MODE*)((u_char*)&g_FieldTextBoxPortrait[index] + 0xAC + 0x38C), NULL, 0, GetTPage(1, 0, 0x2C0, 0x100), &rect);
    SetPolyFT4((POLY_FT4*)((u_char*)&g_FieldTextBoxPortrait[index] + 0xAC + 0x398));
    setRGB0((POLY_FT4*)((u_char*)&g_FieldTextBoxPortrait[index] + 0xAC + 0x398), 0x80, 0x80, 0x80);
    g_FieldTextBoxPortrait[index].portrait.polys[0].clut = GetClut(0, 0xE0);
    g_FieldTextBoxPortrait[index].portrait.polys[0].tpage = GetTPage(1, 0, 0x2C0, 0x100);
    *(POLY_FT4*)((u_char*)&g_FieldTextBoxPortrait[index] + 0xAC + 0x3C0) = *(POLY_FT4*)((u_char*)&g_FieldTextBoxPortrait[index] + 0xAC + 0x398);
}
#endif




























// Each portrait is a 0x40 x 0x40 tile of the portrait texture; g_FieldTextBoxPortraitUVs holds
// the top left U and V of each of the four portraits.
extern u_char g_FieldTextBoxPortraitUVs[];

// The V half of the table needs its own base local: with a single base gcc
// attaches the +2 to the scaled index instead of the base and the addiu lands on
// the wrong register.
void FieldTextBoxSetPortraitUV(int index, int portraitID) {
    FieldTextBox* pBox = &g_FieldTextBoxes[index];
    u_char* pUVTable = g_FieldTextBoxPortraitUVs;
    u_char* pU = &pUVTable[portraitID * 4];
    u_char* pVTable = pUVTable + 2;
    u_char* pV = &pVTable[portraitID * 4];
    u_short clut;

    g_FieldTextBoxes[index].portrait.polys[1].u0 = pBox->portrait.polys[0].u0 = *pU;
    g_FieldTextBoxes[index].portrait.polys[1].v0 = pBox->portrait.polys[0].v0 = *pV;
    g_FieldTextBoxes[index].portrait.polys[1].u1 = pBox->portrait.polys[0].u1 = *pU + 0x40;
    g_FieldTextBoxes[index].portrait.polys[1].v1 = pBox->portrait.polys[0].v1 = *pV;
    g_FieldTextBoxes[index].portrait.polys[1].u2 = pBox->portrait.polys[0].u2 = *pU;
    g_FieldTextBoxes[index].portrait.polys[1].v2 = pBox->portrait.polys[0].v2 = *pV + 0x40;
    g_FieldTextBoxes[index].portrait.polys[1].u3 = pBox->portrait.polys[0].u3 = *pU + 0x40;
    g_FieldTextBoxes[index].portrait.polys[1].v3 = pBox->portrait.polys[0].v3 = *pV + 0x40;

    clut = GetClut(0, portraitID + 0xE0);
    pBox->portrait.polys[0].clut = clut;
    g_FieldTextBoxes[index].portrait.polys[1].clut = clut;
}

extern u16 g_FieldTextBoxInUseMask[];

// The string state helpers take a SystemString, which only system.c names; the
// text box keeps one at _pad[0].
extern void SystemStringClearStateFlags(void* pString);
extern void SystemStringResetIfIdle(void* pString);
extern void SystemStringFree(void* pString);

// Bit per text box index, set while the box is in use.
int FieldTextBoxFree(short index) {
    if (g_FieldTextBoxes[index].visibility == 0) {
        SystemStringResetIfIdle(&g_FieldTextBoxes[index]._pad[0]);
        SystemStringClearStateFlags(&g_FieldTextBoxes[index]._pad[0]);
        SystemStringFree(&g_FieldTextBoxes[index]._pad[0]);

        g_FieldTextBoxes[index].cursor.visibility = -1;
        g_FieldTextBoxes[index].visibility = -1;
        g_FieldTextBoxes[index].status = -1;
        g_FieldTextBoxes[index].order = TEXT_BOX_UNINITIALIZED;
        g_FieldTextBoxAllocationStates[index] = -1;
        g_FieldTextBoxInUseMask[0] &= (1 << index) ^ 0xFF;
        g_FieldTextBoxes[index].ownerActorID = 0xFF;
        g_FieldTextBoxes[index].unk412 = 0;

        return 0;
    }

    return -1;
}

// Project (0, Y, 0) from actor's model/local space to screen
void FieldProjectActorPointToScreen(int actorIndex, int* pScreenX, int* pScreenY, int height) {
    SVECTOR vertex;
    MATRIX transformMatrix;
    long sxy;
    long p;
    long flag;

    CompMatrix(&g_Scene.worldToScreenMatrix, &g_FieldActors[actorIndex].transformMatrix, &transformMatrix);
    SetRotMatrix(&transformMatrix);
    SetTransMatrix(&transformMatrix);
    vertex.vx = 0;
    vertex.vy = height;
    vertex.vz = 0;
    RotTransPers(&vertex, &sxy, &p, &flag);
    *pScreenY = ((short*) &sxy)[1];
    *pScreenX = ((short*) &sxy)[0];
}

// The text box keeps a SystemString at _pad[0]. system.c owns the full layout; this
// unit seeds its number arguments, the string ref and the buffer it pushes.
typedef struct {
    /* 0x00 */ undefined8 unk0[0x10];
    /* 0x10 */ u_short flags;
    /* 0x12 */ undefined8 unk12[0x56];
    /* 0x68 */ u_char unk68;
    /* 0x69 */ undefined8 unk69[0x7];
    /* 0x70 */ s32 args[4];
    /* 0x80 */ s16 stringRef;
    /* 0x82 */ s16 unk82;
    /* 0x84 */ undefined8 unk84[0xC];
    /* 0x90 */ void* pBuffer;
} FieldTextBoxString;

// The text box keeps its string at _pad[0], which is box + 0x18.
#define TEXT_BOX_STRING(index) ((FieldTextBoxString*)g_FieldTextBoxes[index]._pad)

// Where the window ends up: the projected actor point, or the point the mode's
// arithmetic produces.
typedef struct {
    /* 0x0 */ s32 x;
    /* 0x4 */ s32 y;
} FieldTextBoxAnchor;

// The VRAM strip each text box uploads its glyph row to: one (x, y) pair per box.
typedef struct {
    /* 0x0 */ u_short vramX;
    /* 0x2 */ u_short vramY;
} FieldTextBoxGlyphStrip;

// The portrait index sits in bits 1-3 of ActorData's script flag word at 0x12C,
// which the header declares only as bitfields (a bitfield read narrows the load).
typedef struct {
    /* 0x000 */ undefined8 unk0[0x12C];
    /* 0x12C */ u_int scriptFlags;
} ActorScriptFlagWord;

extern FieldTextBoxGlyphStrip D_800ADF54[];
extern s32 D_800ADE90;
extern s16 g_FieldTextScaleDivisor;
// FieldDialogs is only ever handed straight back to GetStringEntry here.
extern void* g_FieldDialogs;
extern u_char* GetStringEntry(void* pDialogs, s32 dialogIndex);
// The string init takes the values unsigned: the VRAM strip and the two extents
// are passed without a sign extension.
extern void SystemStringInit(void* pString, s32 vramX, s32 vramY, s32 x, s32 y, s32 maxWidth,
                             s32 maxChars);

// A character cell is 4 x 14 pixels and the window keeps an 8 pixel border on
// every side, so the offsets to its centre are 2 * width + 8 and 7 * height + 8.
#define FIELD_TEXT_BOX_CHAR_WIDTH 4
#define FIELD_TEXT_BOX_LINE_HEIGHT 14
#define FIELD_TEXT_BOX_BORDER_WIDTH 8
// A mode 2 window is centred on the screen.
#define FIELD_TEXT_BOX_CENTER_X 0xA0
// Extra left inset the text takes when a portrait is drawn beside it.
#define FIELD_TEXT_BOX_PORTRAIT_INDENT 0x44

// 75.80%, 1748 bytes / 437 insns against retail's 1804 bytes / 451 insns. The body is
// structurally complete (the allocation loop, the four script variable reads, the three
// mode arms, the portrait, the rect and string seeding, both position offsets with their
// two division arms, and the flags tail) and every call, branch and reloc matches.
//  1. The flat store form is SOLVED, and round 457's note below was wrong about it. Retail
//     never holds a box base in a register: every box access is
//     lui $at,%hi(g_FieldTextBoxes+K) / addu $at,$at,<textBoxIndex*0x498> /
//     op %lo(g_FieldTextBoxes+K)($at), i.e. gas expanding the flat sym+addend($reg)
//     macro. That is NOT special to a typed MEMBER: gcc emits it for any access reached
//     as a member or as a _pad[K] cast, and what defeated it here was the
//     TEXT_BOX_STRING(i) pointer macro, whose value gcc CSEs into one callee-saved
//     register (la $3,g_FieldTextBoxes+24 / addu $16,$16,$3) so that EVERY later box
//     access came out off(reg) instead of flat. Probed with cc1_probe.sh on this unit's
//     cc1: five typed member accesses share one index register and are all flat (exactly
//     FieldTextBoxUpdateCursorInput's matched shape), and _pad[K] casts are flat too EXCEPT for
//     CONTIGUOUS offsets, where gcc derives them from the first
//     (la $17,g_FieldTextBoxes+136 / addu $3,$17,4 / addu $3,$16,$3). The body now spells
//     the string fields as _pad[K] casts and keeps the macro only for the
//     SystemStringInit argument, where retail also forms the address with la+addu;
//     that alone took 73.38% to 75.80% (421 -> 437 insns).
//  2. What is left is the frame and the register set: retail's frame is 112 to this
//     body's 104 with the same ten saved registers. Retail spills x to a sh slot at 0x28
//     and top at 0x30, reloads them with lhu+sll/sra at five uses, keeps dialogIndex at
//     0x38 and leaves 0x2C/0x34/0x3C empty (its source declared more locals than survive);
//     this body keeps top in $fp and x in a slot, so retail had live values this one does
//     not. Rejected spellings below are all below 75.80 now, including the typed view
//     struct.
// Also measured and rejected: raw byte-offset stores 75.16 (1744 bytes), typed view
// struct 73.29 (1688), s16-pair aggregate for x/top 67.48 (1664), dialogIndex as u16
// (retail sws it, so s32 is right), branchless (faceFlags & 0x800) ? 1 : 0, and reading
// dialogFlags straight from the field (gcc narrows >> 16 into lhu 0x86, so a local word
// read is required and is in the body).
// Confirmed correct, do NOT "fix" it: D_800ADF54 is indexed by textBoxIndex, not by the
// allocation slot - retail copies the box index into $s5 right after the allocation loop,
// so the loop's slot dies there. All 9 calls, every branch and every store match. The same
// base-in-a-register blocker is shared by this unit's other box parks (FieldTextBoxDraw
// 68.38, FieldTextBoxInitializePrimitives, FieldTextBoxInitialize 82.32).
// Preset question closed: gcc-2.6.0 71.13, -O1 55.25, gcc-2.7.2-cdk fails to compile, so
// Default (-O2 -G8) stands. twin_for.py has no twin.
// Shipping mechanism 2 needs more live values in the source, not a header decision: 2.7.2
// rejects an anonymous union, so _pad cannot sit beside a typed string member in the same
// slot, and re-splitting it breaks text_box.c's TEXT_BOX_STRING macro.
// Preset question closed (2.6.0 71.13, -O1 55.25, 2.7.2-cdk does not compile). twin_for.py: no twin.
// Round 553: 75.55%, 1788 bytes / 447 insns against retail's 1804 / 451, frame 0x70 (MATCHES), and
// the ten save slots (0x48..0x6C), anchor 0x20, and dialogIndex 0x38 all on retail's offsets.
// Two finds, both measured (differing lines 453 -> 409 on a body whose instruction count and byte
// count are 4 / 16 short of retail, the closest any round has come):
// 1. The `scriptFlags` word is NOT a local: retail loads `lw a1,0x12C(a0)` INSIDE each `(flags &
//    0x402)` arm off the pActorData pointer it already holds in a0. Keeping the local hoists one
//    load plus a 4-insn g_FieldActors re-derivation into each arm (measured: 437 insns / 1748
//    bytes, and the insn count is what moved: 75.80 -> 75.51 at 447 / 1788).
// 2. The missing 8 bytes of frame are a STACK SLOT, not a live value: the note below claimed
//    "retail's source carried more live values", but retail's var area 0x20..0x3F is exactly four
//    objects (anchor 0x20, x 0x28, top 0x30, dialogIndex 0x38) and this body has three. A dead
//    `u_long unusedFrame[2]` declared LAST in the declaration list takes the slot, the frame goes
//    0x68 -> retail's 0x70 with all ten saves on retail's offsets, and x moves 0x28 -> 0x30 (so
//    the dead slot sits where retail has x; declaring it FIRST is worse: 417 differing lines
//    against 409). The honest fix is a spilled `top` (retail reloads it with lhu+sll/sra at five
//    uses), i.e. retail's allocator ran out of callee-saved registers and this one does not.
// Measured dead this round: arg stores as typed `TEXT_BOX_STRING(i)->args[n]` / `->stringRef`
// (the macro's value CSEs into one base register, 73.34 / 1752 / 438); a source `pActorData`
// pointer local (matches retail's shared load in the portrait block instruction-for-instruction
// but collapses 22 more address re-forms: 75.81 / 1700 / 425, i.e. 26 insns SHORT of retail, so
// do not keep the pointer in a local).
// Residual, one cause: retail re-forms `lui $at / addu $at,<i*0x498> / op %lo(sym+K)($at)` for
// EVERY box access (the four arg stores at 0x88..0x98, 0x40C, 0x408, 0x416, 0x418, 0x412), this
// body derives the later ones from the first base it formed. Next idea: a spelling of the four
// contiguous arg stores that makes gcc emit a fresh flat address per store.
// Round 601 (re-do lane), re-measured unchanged: 75.55 / 1788 / 447 against retail's 1804 / 451,
// frame 0x70 and all ten save slots on retail's offsets. The cause of the 409 differing lines is
// ONE pseudo, not many, so the whole function follows if it is freed: retail's callee-saved map is
// s1=textBoxIndex, s2=height, s3=flags|lower, s4=curActorIndex, s5=textBoxIndex copy (dies at the
// D_800ADF54 index), s6=x and s7=top reloaded from the two sh slots, fp=width; this body spends
// s1 on the box-base symbol (la $17,g_FieldTextBoxes+136 from the four contiguous arg stores, then
// cse's fold_rtx re-expresses the later box stores as $17+0x68/$17+0x90 and the string base as a
// second la $17,g_FieldTextBoxes+24 where retail has la $a0,sym+24 into a register that dies at
// the SystemStringInit call). With s1 gone textBoxIndex takes s1, height s2 and width can hold fp,
// which pushes top into its sh slot: retail's exact map. Measured this round, both no better:
// the array-element spelling ((s32*)_pad)[0x1C..0x1F] for the four arg stores is byte-identical
// (75.55 / 1788 / 447 - gcc normalises the index), and an empty do{}while(0) barrier between the
// first and second arg store is worse (75.40, 413 differing lines). Preset re-closed with
// try_flags.sh: -O3 65.17, -G0 65.17, Default stands. So the lever is still "stop cse from putting
// a symbolic address in a register", which the contiguous-arg-store cluster triggers first.
// PARKED 78.69% (round 601): 1796 bytes against retail's 1804, 449 insns against 451, frame 0x70 and vars=40 = retail's. New lever found: a local copy of width (`s32 boxWidth = width;` used at all four width sites) puts width in $fp exactly as retail, 75.55 -> 78.65, and dropping the dead `u_long unusedFrame[2]` the old body needed keeps the frame at 0x70 (78.69). Top and x now both sit in spilled halfword slots like retail. Residual is still the box-base symbol in $s1.
// Round 659 probe (cc1_probe.sh): THREE adjacent `s32` stores to g_FieldTextBoxes[textBoxIndex]
// make cse promote `sym+0x88` into a callee-saved register and derive +4/+8/+12 from it; TWO
// stores, or three/four `short` stores (FieldTextBoxSetRect's shape), stay folded
// `lui $at,%hi(sym+off)` / `addu $at,$at,idx` / `op %lo(sym+off)($at)`. The promotion is not
// removable by a barrier, by offset spacing (probe: 0x38/0x3A/0x60/0x62 promotes too) or by a
// pointer local; three per-word symbols at 0x800C2724/28/2C do remove it.
// PARKED 78.69% (round 637 re-do lane, re-measured unchanged): 1796 bytes / 449 insns against retail 1804 / 451, frame 0x70 and all ten save slots on retail's offsets, 385 differing lines. Cause is ONE pseudo: gcc cse keeps the box-base symbol in s1 (la s1,g_FieldTextBoxes+136 for the four contiguous s32 arg stores, then s1+4/+8/+12, and a second la s1,g_FieldTextBoxes+24 for the string base) where retail re-forms lui at,%hi(sym+K) + addu at,at,s0 + op per access and forms the string base into a0. With s1 spent every callee-saved above it shifts (retail: s1=textBoxIndex, s2=height, s5=textBoxIndex copy, s6=x, s7=top, fp=width), hence the line count. Measured this round, all worse or identical: the four arg stores as inline (u_char*)g_FieldTextBoxes + textBoxIndex * sizeof(FieldTextBox) + 0x88 casts 77.76 / 1796 / 449; the same through a u_char pointer local 77.13 / 1760 / 440; SystemStringInit first arg as g_FieldTextBoxes[i]._pad instead of the TEXT_BOX_STRING macro is byte-identical 78.69; gcc-2.7.2-cdk 57.75 under try_flags, so Default stands. Measured dead in earlier rounds: do-while barrier between the arg stores 75.40, array-element spelling byte-identical, typed TEXT_BOX_STRING args and stringRef 73.34, pActorData pointer local 75.81 / 1700 / 425, raw byte-offset stores 75.16, typed view struct 73.29, -O3 and -G0 65.17, 2.6.0 71.13. Next idea: a spelling in which each box access stays a plus of a register and a symbolic operand (what retail cc1 emitted) instead of a materialised pointer value; cc1_probe.sh on a four-store snippet is the cheap screen.
// PARKED 80.84% (round 659 re-do lane): 1788 bytes / 447 insns against retail 1804 / 451, 321
// differing lines (was 78.69 / 1796 / 449 / 385). ROOT CAUSE FOUND AND REMOVED: gcc cse promotes
// `g_FieldTextBoxes+0x88` into a callee-saved register when THREE adjacent s32 stores use it, then
// derives +4/+8/+12 from that base - retail instead keeps every access a folded MEM
// `lui $at,%hi(sym+off)` / `addu $at,$at,s0` / `op %lo(sym+off)($at)`. cc1_probe.sh shows the
// threshold is exactly three WORD stores: two word stores, and any number of `short` stores (the
// matched FieldTextBoxSetRect shape), stay folded, and neither a do-while barrier per statement nor
// a non-adjacent offset set (0x38/0x3A/0x60/0x62) nor a pointer local avoids the promotion. Giving
// each of the three words its own symbol (g_FieldTextBoxes+0x8C/0x90/0x94, declared D_800C2724/28/2C
// here - they need entries in config/symbol_addrs.field.txt before this body can be live) removes
// the base: only the TEXT_BOX_STRING base `la $18,g_FieldTextBoxes+24` is left, which retail
// materialises too. What remains is the tail: mine reuses s0 = textBoxIndex*0x498 where retail
// re-forms the multiply for the positionOffset block, and the frame is 0x68 against retail's 0x70
// (one saved register short, s7) with the two spilled halfword slots swapped (0x28/0x30).
// PARKED 81.48% (round 679 re-do lane): 1748 bytes (retail 1804) / 437 insns (retail 451) / 355
// differing lines. NEW BEST over the round-659/677 park (78.69 / 1796 / 449 / 385), which was
// re-measured unchanged first. One change, kept: an `ActorData *pActorData` local (declared with the
// other locals, ASSIGNED just before the portrait test) used only for the faceId test and the two
// FieldTextBoxSetPortraitUV arms, while portraitID re-spells the full
// g_FieldActors[curActorIndex].pActorData expression exactly as retail does after that call. Retail
// shares ONE `lw a0,0x4C(pActors)` across its two `if (flags & 0x402)` arms (each arm re-loads
// scriptFlags from that a0) and re-forms the chain for portraitID; the expression form re-forms it
// in both arms (-22 insns), so the local plus the re-spelled portraitID is 78.69 -> 81.48.
// NAMED RESIDUAL, two halves, both the same axis - cc1 KEEPS a value retail REMATERIALISES:
//  (1) the box stride textBoxIndex*0x498. Retail re-derives the whole 7-instruction sll/addu chain
//      about eight times (into s0, v1, v0, a0, a1, once per region) and keeps only textBoxIndex in
//      s1; this body keeps the stride in one callee-saved s0 for the whole function. That, plus the
//      matching reloads, is most of the 14-instruction / 56-byte deficit.
//  (2) g_FieldTextBoxes+0x88 promoted into a callee-saved register (la s1,sym+136 then +4/+8/+12)
//      where retail folds all four stores into the 3-instruction $at triple. cc1_probe.sh this round
//      pins the threshold exactly: THREE word stores to one symbol promote, TWO never do, and
//      `volatile` casts, a typed struct-field view (a VarBlock typedef over the same offsets),
//      -O1, -O3 and gcc-2.6.0 ALL still promote. So with the four required `sw` at
//      0x88/0x8C/0x90/0x94 no source spelling avoids it; only one symbol per word does
//      (D_800C2724/28/2C, 80.84 / 1788 / 447 / 321 measured in round 659), which changes the
//      relocations and so can never read 100% in objdiff - not used here.
// Measured dead this round: `volatile s32*` casts on the four stores and the VarBlock field view
// (both still promote, the VarBlock cast is worse - a full box base in a register with 0x70
// displacements); -O1 and -O3 (promote too). Dead in earlier rounds: one-dimensional cast stores
// 77.76, u_char pointer local 77.13, do-while barrier between the stores 75.40, array-element
// spelling byte-identical, typed TEXT_BOX_STRING 73.34, raw byte-offset stores 75.16, typed view
// struct 73.29, -O3/-G0 65.17, 2.6.0 71.13, cdk 57.75, permuter PERMUTER_NONE (round 640).
// Tried this round and rejected: assigning pActorData at the top of the function (or using it at
// the inset site too) makes cc1 keep the pointer across every call and drops 22 instructions to
// 80.30 / 427 insns - retail re-forms the chain at each of its four sites, so the local must be
// scoped to the portrait block only.
// PARKED 81.48% (round 688 re-do lane, re-measured unchanged first): 1748 bytes / 437 insns
// against retail 1804 / 451, frame 0x70, 355 differing lines.
// NEW MEASUREMENT, and the reason not to stack round 659's find on round 679's: the two finds do
// NOT add, they OVERLAP - both buy the same callee-saved register back. pActorData local (679)
// + one-symbol-per-word for the three words at 0x8C/0x90/0x94 (659) is 83.04 / 1728 bytes / 432
// insns / 294 differing lines, i.e. the best PERCENTAGE this function has ever measured but 19
// instructions and 76 bytes SHORT of retail, worse on size than either find alone (679: 1748 /
// 437 / 355; 659: 1788 / 447, measured on the pre-679 body). Spelling the first store as
// (u_char*)g_FieldTextBoxes + textBoxIndex * sizeof(FieldTextBox) + 0x88 as well measures
// 82.99 / 1728 / 432 / 340 - the flat u_char base makes gcc hoist a full box base instead, so keep
// the _pad[0x38] form. Both symbol variants need D_800C2724/28/2C and cannot link (they name
// relocations retail does not have), so they are measurements, not routes.
// What that leaves: with the +0x88 promotion gone the dominant residual flips from '14 insns too
// few' to '19 insns too few' - the stride textBoxIndex*0x498 that retail re-derives about eight
// times is still one callee-saved s0 here, and freeing s1 does not stop it. So the next attempt
// should attack the STRIDE, not the base: 659 already proved no source spelling of the four word
// stores avoids the promotion (volatile casts, VarBlock view, pointer local, barriers, -O1/-O3 and
// 2.6.0 all promote) and 688 proves removing it is not sufficient either.
// Pressures re-checked this round: retail's map needs all nine callee-saved (s1=textBoxIndex,
// s2=height, s3=flags|lower, s4=curActorIndex, s5=textBoxIndex copy, s6=x, s7=top, fp=width, plus
// s0 for nothing), so retail had no register for either the base or the stride - the whole gap is
// one allocno over budget in cc1's priority list, not a spelling.
// PARKED 81.48% (round 697 re-do lane, un-parked and re-measured unchanged): 1748 bytes / 437 insns
// against retail 1804 / 451, frame 0x70, 355 differing lines. The 14 missing instructions are TWO
// more stride re-derivations: retail forms textBoxIndex*0x498 at five sites and the ones this body
// CSEs into one register are regions B/D/E (0x8007FB48, 0x8007FE10, 0x8007FF84). New measurement,
// and the close of the 'split the stride' route round 688 left open: a second source name for the
// position-offset region (`s32 boxIndex;` declared with the locals, `boxIndex = textBoxIndex;`
// before positionOffsetX/Y, used for those two stores and both delta arms) is BYTE-IDENTICAL at
// 81.48 / 1748 / 437, because cc1 copy-propagates a plain parameter copy - the round-490 lever
// ('a loaded byte in its own local breaks an index cse') needs the two index TREES to differ, and
// here both are the same parameter. No permuter run (81.48 < 99, and round 640 measured NONE).
// PARKED 83.36% (round 706 re-do lane): 1740 bytes / 435 insns against retail 1804 / 451, 317 differing lines - NEW BEST over 81.48 / 1748 / 437 / 355, from ONE change: a second declaration of the same object, 'extern FieldTextBox g_FieldTextBoxWords[] __asm__("g_FieldTextBoxes");', used for the LAST two word stores of the 0x88 cluster and the halfword after them (_pad[0x3C], _pad[0x3E], _pad[0x40]) while _pad[0x38] and _pad[0x3A] keep the real name. Round 659's three-adjacent-word-stores promotion needs THREE word stores off ONE symbol_ref; splitting the cluster 2+2 makes each symbol_ref carry only two, so cc1 stops cse-ing g_FieldTextBoxes+0x88 into a callee-saved register and every store folds back to retail's lui $at / addu $at,$at,$s0 / op %lo(sym+off)($at) - round 690's lever ('a second extern of the same symbol stops cse hoisting its address') applied to the store cluster rather than to a base read. The alias declares the SAME symbol (__asm__ label), so relocations still name g_FieldTextBoxes+0x88/0x8C/0x90/0x94, unlike round 659's per-word D_800C2724/28/2C. Named residual, unchanged in kind: the stride textBoxIndex*0x498, which retail rematerialises at seven sites (0x10058, 0x100C0, 0x10124, 0x10258, 0x10320, 0x10490 plus 0xFEE0 into s0) but this body cse's into one callee-saved s0 for the whole function; retail's ninth callee-saved register holds a COPY of textBoxIndex (s5, 'addu s5,s1,zero' after the allocation loop, used only for the sll v0,s5,2 of the D_800ADF54[textBoxIndex] accesses), so retail is exactly one live-across-calls value ahead of this body and the stride loses the register - that extra copy is the quantity to attack, not a spelling of the stores. Also measured: the round-679 pActorData local plus this split is 1728/432 territory (round 688's overlap conclusion still holds). Frame here is 0x78 against retail's 0x70, the two spilled argument slots are swapped (top 0x38 vs retail 0x30, dialogIndex 0x30 vs retail 0x38 - no instruction cost), and the flags merge is 'andi $v0 / or $s3,$s3,$v0' against retail's 'andi $s3 / or $s3,$s3,$a0'.
// PARKED 83.36% (round 715 re-do lane, un-parked and re-measured unchanged first): 1740 bytes / 435 insns against retail 1804 / 451, 317 differing lines.
// NEW MEASUREMENT - the s5 copy IS reachable from source, and it is not the lever on its own: retail's
// 'addu s5,s1,zero' at 0xFED4 is a multi-def pseudo, so the spelling that produces it is reusing the
// ALLOCATION LOOP's variable for the D_800ADF54 index ('slot = textBoxIndex;' right after the loop,
// D_800ADF54[slot].vramX/.vramY at SystemStringInit). A plain 's32 boxIndex = textBoxIndex;' is a
// single-def pseudo and gets copy-propagated (round 697), but the loop's slot already has defs and cannot
// be, so cc1 allocates it s5 and emits 'move s5,s1' at exactly retail's address. Measured: copy + this
// alias split = 81.12 / 1764 bytes / 441 insns / 325 differing lines; copy WITHOUT the alias hack (one
// plain g_FieldTextBoxes for all six stores) = 78.96 / 1772 / 443 / 407. Both worse than 83.36, because
// the copy costs a spill slot (frame 0x80 against retail's 0x70 and this body's 0x78) and every
// callee-saved register above it shifts. So the copy alone does not buy the stride re-formations: retail
// has the copy AND a 0x70 frame, so its body is one spilled local LIGHTER than this one somewhere else.
// That is the next thing to find - which of this body's slots retail does not have (candidates: the
// dialogIndex arg spill at 0x30/0x38, 'value', 'boxWidth', 'slot' itself).
// PARKED 83.36% (round 735 re-do lane, un-parked live and re-measured unchanged first): 1740 bytes / 435 insns against retail 1804 / 451, 317 differing lines, objdiff 83.36.
// FRAME ACCOUNTING MEASURED THIS ROUND (answers round 715's open question 'which of this body's slots retail does not have'): cc1's own .frame line is vars=48, regs=10, args=32 -> 0x78; retail's object gives vars=40/0x28 -> 0x70, so the 8 surplus bytes are NOT a local slot - they are a REGISTER SPILL region. This body spills $s0 and $s1 to 0x48/0x4C (sw $17,76(sp) / sw $16,72(sp) and the two reloads at the end of that block) while retail has no such pair, i.e. one block of this body needs eleven callee-saved values and retail's body never exceeds ten. The spilled vars themselves are on retail's offsets modulo a swap: x sh 0x28 (retail 0x28), dialogIndex sw 0x38 (retail 0x30), top sh 0x38?/0x30 - see the round-706 note; anchor 0x20.
// So the whole gap is ONE over-subscription, not a spilled local: retail's nine callee-saved registers hold eight long-lived values (textBoxIndex s1, its COPY s5, height s2, flags|lower s3, curActorIndex s4, width fp, plus x/top reloaded into s6/s7 after the two spills) and spend s0 on the box stride as scratch, re-deriving textBoxIndex*0x498 seven times; this body holds only seven long-lived values and therefore keeps the stride in a callee-saved s0 for the whole function, which is the 16-instruction / 64-byte deficit. Round 715 already measured the only source route to the eighth value (reuse the allocation loop's slot as 'slot = textBoxIndex;' -> s5, 81.12 / 1764 / 441) and it loses because the added value costs the very spill this note identifies.
// Measured dead, do not retry: everything listed in the round-706/715 notes (alias split kept, pActorData local, per-word symbols, store-order and cast variants, presets -O3/-G0/2.6.0/cdk, permuter twice PERMUTER_NONE). No permuter run this round: 83.36 is far below the 99% gate.
// PARKED 83.36% (round 751 repair lane): 1740 bytes / 435 insns against retail 1804 / 451, frame 0x78 against 0x70.
// REPAIR (this round): the park did not compile at HEAD. Its body reads the box through a SECOND
// symbol name for the same address ('extern FieldTextBox g_FieldTextBoxWords[] __asm__("g_FieldTextBoxes");',
// which is what stops gcc CSE-ing every box access onto one base), and park.py drops every line above
// the signature when it un-parks, so the alias extern vanished and cc1 failed with 'g_FieldTextBoxWords
// undeclared'. The extern is now LIVE just above this note, outside the park, so park/unpark cycles keep
// working; un-park, diff_func, re-park. Re-measured after the fix: 83.36 / 1740 / 435, i.e. the
// round-735 number is confirmed, not stale.
extern FieldTextBox g_FieldTextBoxWords[] __asm__("g_FieldTextBoxes");
// ROUND 764 (re-do lane): un-parked, diffed live and re-measured UNCHANGED at 83.36 / 1740 bytes / 435 insns against retail 1804 / 451 (the round-706/751 body, alias split intact), then parked again with no edit. No spelling tried this round: the sibling FieldTextBoxInitializePrimitives proved in the same session that the family-granular alias route buys the INSTRUCTION COUNT without buying the row alignment (14 source names -> 490 insns / 1960 bytes vs retail 488 / 1952 but 71.65%), and this function's residual is the same anchor/stride lifetime question (tools/rounds/levers.md, a-shared-symbol-anchor-with-addiu-deltas-is-a-cse-reload). Every lever that file records for a re-formed stride has been measured on this body in rounds 697/706/715 and is in the notes below.
// ROUND 788 (re-do lane): un-parked, diffed live and re-measured UNCHANGED at 83.36 / 1740 bytes / 435 insns against retail 1804 / 451, frame 0x78 against 0x70 (the round-706/751 body, alias split intact). twin_for.py: no twin. m2c_draft.sh prints the FLATTENED form (`&g_FieldTextBoxes->_pad[0x38] + temp_s0` with one shared stride temp), i.e. the spelling already measured dead at 81.03, so it was not written.
// CENSUS THIS ROUND, and it CORRECTS the named residual above: the body does NOT hold the stride in one register for the whole function. Counting the seven-instruction chain (sll 3 / addu / sll 2 / addu / sll 2 / subu / sll 3 = index * 0x498) in both objects: retail 7 chains, this body 6. Retail's are at 0x8007F9D0 (top store cluster, into s0), twice in the portrait arms, 0x8007FC2C (cursor.visibility, into s0), 0x8007FD48 (after GetStringEntry, into a0), one in the SetRect/inset region and 0x8007FFA0 (tail). The one this body is missing is the post-GetStringEntry re-derivation at 0x8007FD48: there retail forms the stride into $a0 and writes ALL eight tail fields (0x28 flags read-modify-write, 0xA8 string, 0x40E, 0x416, 0x418, 0x408, 0x412) through the at-triple, while this body keeps the stride in $16 across that call and adds it to a base it ALSO keeps live (`la $18,g_FieldTextBoxes+24`, formed from the SystemStringInit first argument), so two of the tail stores come out one instruction cheaper ('sb $4,0($5)' and 'sw $2,0($3)' instead of retail's lui/addu/store).
// Access census: retail 34 box accesses (28 stores + 6 loads), this body 32 (25 + 6, the two missing being exactly the sb 0x80 and sw 0xA8 above); retail 36 at-triples, this body 30. So the 16-instruction deficit splits as -7 (the missing chain) and -9 (per-store address form: retail re-forms the element base per store, this body keeps two bases live in $16/$18).
// Not run: the permuter (83.36 is far below the 99 gate; rounds 640 and 751 measured PERMUTER_NONE on this body). Every lever tools/rounds/levers.md records for a re-formed stride is measured on this body in rounds 697/706/715 (the a-loaded-byte-in-its-own-local-breaks-an-index-cse limit is explicit there: a stride whose multiplicand is a live parameter cannot be split by naming it twice), and the alias split that does work here is already in the body. Next attempt should target the $18 base (the string/textBox base kept live across GetStringEntry) rather than the stride: killing that base is what should both return the two folded stores and force the post-call re-derivation.
// ROUND 800 (re-do lane): un-parked, diffed live, re-measured UNCHANGED at 83.36 / 1740 / 435 against retail 1804 / 451. Three measurements this round, all dead.
// (1) DISPROVES round 735's frame claim: the compiled prologue saves s0 and s1 exactly ONCE each (sw 17,84(sp), sw 16,80(sp)) and restores them once, so the 8 surplus frame bytes are NOT a spill region. Slot layout is identical to retail (anchor 0x20/0x24, x 0x28, dialogIndex 0x30, top 0x38 = 28 bytes of slots in both), same regs=10 and args=32, only vars differs (48 against 40). Cause not found; the only effect is that every incoming stack arg sits 8 bytes higher (retail width at 0x80, this body at 0x88).
// (2) A THIRD alias of the same address (extern FieldTextBox g_FieldTextBoxTail[] asm label g_FieldTextBoxes) on the six post-GetStringEntry stores is BYTE-IDENTICAL at 83.36 / 1740 / 435: those stores were already at-triples (sh 0,g_FieldTextBoxes+1038(s16)), and the one shared base left, s18 = g_FieldTextBoxes+0x18+stride (TEXT_BOX_STRING's address, SystemStringInit's first argument), is reused for the 0xA8 string store (addu 3,18,144 / addu 3,16,3 / sw 2,0(3)) under ANY extern name, so an alias cannot kill it.
// (3) 's32 boxIndex = textBoxIndex;' used for the two D_800ADF54[boxIndex] vram arguments (retail's s5 copy, addu s5,s1,zero after the allocation loop) = 83.12 / 1748 / 437, worse, and it does not stop the stride cse.
// Still the whole gap: the stride textBoxIndex*0x498 is cse'd into one callee-saved s0 here and rematerialised at seven sites there, every one of them at a call boundary, which no C spelling of one index expression expresses (alias, index copy, pActorData local and all presets were measured in rounds 697-715).
#ifndef NON_MATCHING
INCLUDE_ASM("asm/field/nonmatchings/dialogue/text_box_render", func_8007F8DC);
#else
s32 func_8007F8DC(s16 x, s16 y, s32 dialogIndex, s32 textBoxIndex, s32 width, s32 height,
                  s32 curActorIndex, s32 actorIndex, s32 mode, u32 flags, u32 faceFlags) {
    FieldTextBoxAnchor anchor;
    u32 dialogFlags;
    u32 upperFlags;
    u32 lowerFlags;
    s32 inset;
    s32 value;
    s16 top;
    s32 i;
    s32 slot;
    s32 boxWidth;
    ActorData* pActorData;

    boxWidth = width;
    top = y - FIELD_TEXT_BOX_BORDER_WIDTH;

    dialogFlags = g_FieldActors[curActorIndex].pActorData->dialogFlags;
    upperFlags = dialogFlags >> 0x10;
    if (upperFlags == 0) {
        lowerFlags = dialogFlags & 0xFFFF;
    } else {
        lowerFlags = upperFlags & 0xFFFF;
    }
    flags |= lowerFlags;

    for (i = 0; i < 4; i++) {
        slot = D_800ADE90 & 3;
        D_800ADE90++;
        if (g_FieldTextBoxAllocationStates[slot] == -1) {
            g_FieldTextBoxAllocationStates[slot] = 0;
            break;
        }
    }

    *(s32*)&g_FieldTextBoxes[textBoxIndex]._pad[0x38] = FieldScriptVMGetVariableValue(0x16);
    *(s32*)&g_FieldTextBoxes[textBoxIndex]._pad[0x3A] = FieldScriptVMGetVariableValue(0x18);
    *(s32*)&g_FieldTextBoxWords[textBoxIndex]._pad[0x3C] = FieldScriptVMGetVariableValue(0x1A);
    value = FieldScriptVMGetVariableValue(0x1C);
    *(s32*)&g_FieldTextBoxWords[textBoxIndex]._pad[0x3E] = value;
    g_FieldTextBoxWords[textBoxIndex]._pad[0x40] = value;

    if (mode == 2) {
        anchor.x = FIELD_TEXT_BOX_CENTER_X;
        anchor.y = top + 0x20;
    } else if (mode == 3) {
        anchor.x = x + FIELD_TEXT_BOX_BORDER_WIDTH + boxWidth * 2;
        anchor.y = top + FIELD_TEXT_BOX_BORDER_WIDTH + height * 7;
    } else {
        FieldProjectActorPointToScreen(actorIndex, &anchor.x, &anchor.y, -0x40);
    }

    pActorData = g_FieldActors[curActorIndex].pActorData;
    if (pActorData->faceId != 0xFF && !(flags & 0x2)) {
        if (flags & 0x402) {
            FieldTextBoxSetPortraitUV(textBoxIndex,
                (((ActorScriptFlagWord*)pActorData)->scriptFlags >> 1) & 0xE);
        } else {
            FieldTextBoxSetPortraitUV(textBoxIndex,
                ((((ActorScriptFlagWord*)pActorData)->scriptFlags >> 1) & 0xE) | 1);
        }
        g_FieldTextBoxes[textBoxIndex].portrait.shouldRenderPortrait = 1;
        g_FieldTextBoxes[textBoxIndex].portrait.portraitID =
            g_FieldActors[curActorIndex].pActorData->faceId;
    } else {
        g_FieldTextBoxes[textBoxIndex].portrait.portraitID = 0x80;
        g_FieldTextBoxes[textBoxIndex].portrait.shouldRenderPortrait = 0;
    }

    g_FieldTextBoxes[textBoxIndex].cursor.visibility = -1;
    FieldTextBoxSetRect(textBoxIndex, x, top, boxWidth * FIELD_TEXT_BOX_CHAR_WIDTH + FIELD_TEXT_BOX_BORDER_WIDTH * 2,
                        height * FIELD_TEXT_BOX_LINE_HEIGHT + FIELD_TEXT_BOX_BORDER_WIDTH * 2);

    inset = 0;
    if (g_FieldActors[curActorIndex].pActorData->faceId != 0xFF) {
        inset = (flags & 0x402) == 0 ? FIELD_TEXT_BOX_PORTRAIT_INDENT : 0;
    }
    SystemStringInit(TEXT_BOX_STRING(textBoxIndex), D_800ADF54[textBoxIndex].vramX,
                     D_800ADF54[textBoxIndex].vramY, x + FIELD_TEXT_BOX_BORDER_WIDTH + inset,
                     top + FIELD_TEXT_BOX_BORDER_WIDTH, boxWidth, height);

    if (flags & 0x400) {
        g_FieldTextBoxes[textBoxIndex].flags |= 0x20;
    }
    *(u_char*)&g_FieldTextBoxes[textBoxIndex]._pad[0x34] = g_FieldTextScaleDivisor == 8 ? 1 : 2;
    *(void**)&g_FieldTextBoxes[textBoxIndex]._pad[0x48] = GetStringEntry(g_FieldDialogs, dialogIndex);
    g_FieldTextBoxes[textBoxIndex].visibility = 0;
    g_FieldTextBoxes[textBoxIndex]._pad[0x08] |= 0x2;
    g_FieldTextBoxes[textBoxIndex].ownerActorID = curActorIndex;
    g_FieldTextBoxes[textBoxIndex].talkingActorID = actorIndex;
    g_FieldTextBoxes[textBoxIndex].windowOpenTimer = g_FieldTextScaleDivisor;
    if (faceFlags & 0x800) {
        g_FieldTextBoxes[textBoxIndex].unk412 = 1;
    } else {
        g_FieldTextBoxes[textBoxIndex].unk412 = 0;
    }

    g_FieldTextBoxes[textBoxIndex].positionOffsetX =
        (anchor.x - (boxWidth * 2 + FIELD_TEXT_BOX_BORDER_WIDTH) - x) << 16;
    g_FieldTextBoxes[textBoxIndex].positionOffsetY =
        (anchor.y - (height * 7 + FIELD_TEXT_BOX_BORDER_WIDTH) - top) << 16;

    if (!(flags & 0x100)) {
        g_FieldTextBoxes[textBoxIndex].positionOffsetDeltaX =
            -(g_FieldTextBoxes[textBoxIndex].positionOffsetX / g_FieldTextScaleDivisor);
        g_FieldTextBoxes[textBoxIndex].positionOffsetDeltaY =
            -(g_FieldTextBoxes[textBoxIndex].positionOffsetY / g_FieldTextScaleDivisor);
    } else {
        g_FieldTextBoxes[textBoxIndex].windowOpenTimer = 1;
        g_FieldTextBoxes[textBoxIndex].positionOffsetDeltaX =
            -g_FieldTextBoxes[textBoxIndex].positionOffsetX;
        g_FieldTextBoxes[textBoxIndex].positionOffsetDeltaY =
            -g_FieldTextBoxes[textBoxIndex].positionOffsetY;
    }

    if ((g_FieldActors[actorIndex].pActorData->flags & 0x200) && !(flags & 0x1)) {
        g_FieldTextBoxes[textBoxIndex].status = 0;
        return -1;
    }
    return 0;
}
#endif





















void FieldTextBoxFreeAll(void) {
    int i;

    for (i = 0; i < 4; i++) {
        if (!g_FieldTextBoxes[i].visibility) {
            FieldTextBoxFree((s16) i); // TODO: Clean up cast w/ function sig
        }
    }
}

extern int SystemStringGetUnk6B(FieldTextBoxString* pString);
extern void SystemStringPushBuffer(FieldTextBoxString* pString, void* pBuffer);
extern void func_80034888(FieldTextBoxString* pString, u_long* pOt, int ctx);
extern void func_8007E1C0(u_long* pOt, int ctx, int index, u_long primAddr);

// Text animation frame, advanced every fourth frame and wraps after five.
extern s32 g_FieldTextBoxFrameIndex;
// Frames counted by this function; the low two bits clock g_FieldTextBoxFrameIndex.
extern s32 D_800ADE98;
// Field's own pad button state, filled by FieldPollControllers.
extern u_short g_FieldP1ButtonsReleased;
// 91.62%, 1420 bytes against retail's 1448, 355 insns against 362, frame 0x58 (matches).
// Round 505: the control flow was the find. The `order == TEXT_BOX_UNINITIALIZED`
// test is NOT an `else if` of `order == n` in retail: its block sits at .L800804FC,
// reached BOTH in fallthrough from the draws and by the two early jumps out of the
// `order == n` body (visibility != 0, i == activeIndex), and the `order != n` guard
// branches straight to the loop latch. Moving that test inside the `order == n` body
// (after the draws, re-reading order because the calls may store it) is what makes
// gcc reduce the order address the way retail does: retail's $s3 =
// &g_FieldTextBoxes[0].order, formed with lui+addiu in the OUTER loop preheader and
// stepped 0x498 in the latch, read as `lhu 0($s3)` three times. The old else-if body
// scored 91.11 / 1428 bytes / 357 insns; this shape scored 90.40 / 1440 / 360 with a
// 0x60 frame, and spelling the string base out at each use in the order loop (no
// pString local there, drop the `_pad` casts) bought the frame back to 0x58 and
// reached the measured 91.62 / 1420 / 355. With pString kept in the order loop the
// frame stays 0x60, so the two changes belong together.
// Residual (all one cause, retail has less register pressure): retail re-forms
// base+const per iteration in the order loop instead of keeping a register -- the
// string base goes back to lui+addiu g_FieldTextBoxes+0x18 plus `addu s1,s0,v0` in
// the body (2 insns, this body keeps it as a third 1176-byte biv in $s1, +1 in the
// latch), the pBuffer argument of SystemStringPushBuffer is read flat off the box
// (`lw a1,168(at)`, this body does `lw a1,144(s1)`), and the addPrim chain re-forms
// the base twice. Retail also re-materialises `li v0,-1` at both visibility stores
// where this body hoists -1 into $s8. Measured this round: pBuffer flat through the
// box in both loops, `*(void**)&g_FieldTextBoxes[i]._pad[0x48]` (0xA8 - 0x18 = 0x90
// bytes = _pad[0x48] of `short _pad[]`) 89.45 / 1452 bytes / 363 insns -- 4 bytes
// LONG, so that spelling over-shoots and is not the answer either.
// Older rounds, still true: the second argument is the render context (drawModes[ctx],
// ctx*0xC); the string helpers take the box's _pad[0] (box+0xA8 is its pBuffer);
// FieldTextBoxUpdateCursorInput takes three arguments (retail sets a0=i, a1=pOt, a2=ctx) though its
// body reads only the first. gcc 2.7.2-cdk scores 69.63 and -O3 is unchanged, so the
// preset is right. Round 478/491 (order address as the biv, pString variants, alias
// decls for the order reads) are summarised in the round-491 note this replaces.
// Measured dead (do not retry): pString at all five order-loop sites with the old
// else-if body 89.42 / 1432 / 358; dropping pString there 88.93 / 1436 / 359;
// spelling the pBuffer argument through the box in the first loop only 89.74 / 1432;
// an element-pointer local for addPrim 91.16 / 1420; a second extern of
// g_FieldTextBoxes for the order reads is byte-identical to the plain decl (the decls
// unify, so no alias lever); pBuffer flat through the box in both loops on the old
// body 89.09 / 1480 / 370.
// 95.91%, 1452 bytes against retail's 1448, 363 insns against 362, frame 0x58 (matches).
// Round 506. Two finds, both measured.
// 1. pBuffer IS read through the box, in BOTH loops: retail emits
//    lui at,%hi(g_FieldTextBoxes+0xA8); addu at,at,s0; lw a1,%lo(...)(at) at each
//    use. The spelling that makes gcc produce that is a fresh address-of-slot local
//    right before the deref (permuter find): pBufferSlot = &box._pad[0x48] (0xA8 -
//    0x18 = 0x90 bytes = _pad[0x48] of `short _pad[0x56]`), then *(void**)pBufferSlot.
//    The direct `*(void**)&g_FieldTextBoxes[i]._pad[0x48]` spelling instead makes gcc
//    hoist base+0xA8 into a loop biv (lui+addiu in the preheader, +1 in the latch)
//    and the 0xFF000000 mask then spills to 48(sp): 367 insns / 1468 bytes.
// 2. Keep the pString local in the ORDER loop. With the cast spelled out at each use
//    gcc keeps a third 1176-byte biv in $s2 (addiu in the latch); with pString gcc
//    forms retail's per-iteration lui v0,%hi(base+0x18); addiu v0,v0,24;
//    addu s1,s0,v0 and the frame returns to 0x58 once find 1 lands. pString alone
//    (pBuffer through pString) is 89.45% with a 0x60 frame; the two finds belong
//    together: 91.62 -> 92.06 -> 93.73 -> 95.91% as they went in.
// Residual, one instruction: in the order loop's addPrim, retail loads the
// 0xFF000000 mask once with lui t0,0xff00, uses it for both ands, and re-forms the
// g_FieldTextBoxes base into that same t0 afterwards; this body keeps the prim
// address in t0 across the second base form, so the mask is re-materialised
// (lui t1,0xff00, +4 bytes), and `sw v0,0(a2)` lands after the second base form
// instead of before it. Everything else in both loops is instruction-identical up to
// register choice (a2 vs t0 for the prim address, t0/t1 for -1 and count) and the
// position of `move a2,s2` in the draw block. Permuter found nothing from this body
// (3 min, 1267 iters) or from the 92.06 body (4 min, 1557 iters).
// Round 531 re-measured this body (95.91 / 1452 / 363, unchanged) and tried two more
// spellings of the prim address in both draw blocks, both worse but both informative:
//  (a) a `u_long* pDrawMode` local used for the addPrim argument AND for
//      `(u_long)pDrawMode & 0xFFFFFF`: 92.55 / 1424 / 356. One register then serves the
//      address and the masked value, so six instructions vanish and every register in
//      the draw block renames -- the two forms are separate pseudos in retail.
//  (b) `primAddr = (u_long)&g_FieldTextBoxes[i].drawModes[ctx] & 0xFFFFFF;` on the line
//      before addPrim, the call passing primAddr: 92.72 / 1448 / 362, i.e. RETAIL'S
//      EXACT BYTE COUNT. The residual below disappears there (the 0xFF000000 mask is
//      materialised once and the base re-form reuses its register), so the whole
//      remaining gap is one hoist: the invariant half of the address, ctx*12, moves out
//      of the draw block to the top of the loop body (sll a3,s6,1 in the bnez delay slot
//      at .L800801E0), where retail recomputes it inside each draw block. Next idea for
//      a round with budget: get the masked value computed before the p store WITHOUT
//      letting gcc hoist ctx*12 out of the draw block.
// Dead ends measured this round, do not retry: pBuffer through the box with the
// direct cast in both loops 89.45 / 1452 / 363; that plus pString in the order loop
// 92.06 / 1468 / 367; pString in the order loop with pBuffer through pString
// 90.40 / 1440 / 360 (0x60 frame); the round-505 baseline 91.62 / 1420 / 355.
// PARKED 95.91% (round 587 re-measured, unchanged from round 531): 1452 bytes against retail's 1448, 363 instructions against 362, frame 0x58 (matches). The one surplus instruction is in the ORDER loop's draw block: retail keeps the prim address in $a2 (addu a2,s0,a3 / addu a2,a2,s7, the pOt store in the jal delay slot, then move a2,s2 at the END), so its $t0 is free to hold the 0xff000000 mask across both ands and is reused for the base re-form; this body puts the prim address in $t0 and copies i into $a2 at the top of the block, so $t1 has to carry the mask AND the re-formed base and the mask is re-materialised (lui t1,0xff00, +4 bytes). The nine other diff rows are the t0/t1 numbering that follows. Everything else - both GetTPage/SetDrawMode pairs, the latches, the 4-box loops, the eight stores and their order - is instruction-identical.
// Round 587 measured, both new: naming the addPrim argument alone (u_long* pDrawMode used by addPrim, the masked value still written as its own full address expression) is 92.55 / 1424 / 356 - the named local makes gcc coalesce the address pseudo with the masked value, so six instructions vanish (same failure as the round-531 (a) variant which also reused it for the mask); and hoisting the masked value into a u_long primAddr local assigned AFTER the addPrim line is BYTE-IDENTICAL to this body (95.91 / 1452 / 363), so the store order does not decide the register.
// Diagnosis unchanged: this is the local allocator handing $a2 to the i copy instead of to the prim address. Giving the prim address a2 would free $t0 for the mask and close the whole function; the round-531 (b) variant (primAddr local assigned BEFORE addPrim) does reach retail's exact 1448 / 362 but hoists ctx*12 into the bnez delay slot (92.72).
// PARKED 95.91% (round 661 re-measured; unchanged from 531/587): 1452 bytes against retail's 1448, 363 insns against 362, frame 0x58. Residual is ONE allocator decision in the ORDER loop's draw block, both halves measured apart this round: THIS body keeps the prim address in $t0 and the i copy in $a2, so $t1 carries the 0xff000000 mask AND the base re-form and the mask is re-materialised (lui t1,0xff00 twice, +1 insn / +4 bytes). NEW measurement: putting 'primAddr = (u_long)&g_FieldTextBoxes[i].drawModes[ctx] & 0xFFFFFF;' before addPrim in the ORDER LOOP ONLY (first loop left inline) is 96.14 / 1440 bytes / 360 insns - it buys the single mask load retail has, but cse then keeps the fresh 'lui/addiu g_FieldTextBoxes' in one register across both chains where retail re-forms it twice, so it is 8 bytes SHORT and cannot link. Retail needs BOTH: one mask materialisation (variant (b), order loop only) and TWO base re-forms (this body), i.e. exactly one free caller-saved register more than either spelling gives. Variant (b) in both loops is 92.72 / 1448 / 362 (exact size, but ctx*12 hoists into the bnez slot at .L800801E0). Permuter: two runs from this body (3 min 1267 iters, 4 min 1557 iters) both PERMUTER_NONE, so do not re-run below 99%.
// PARKED 95.91% (round 689 re-measured LIVE, unchanged from 531/587/661): 1452 bytes
// against retail 1448, 363 insns against 362, frame 0x58. Round 689 read the two
// draw blocks against retail instruction by instruction and pinned what is left,
// which is not a missing value: the ADDRESS TREE IS ALREADY RETAIL-S - the p chain
// is index-first then base (addu p,s0,ctx12 / addu p,p,base) and the masked chain
// is base-first then index in both compiles, and ctx*12 is computed once per block
// in both. What differs is exactly (1) one allocator hand-out: retail keeps the p
// pointer in a2 (the register the late move a2,s2 for func_8007E1C0 arg 3 takes)
// and the 0xff000000 mask in t0, ours keeps p in t0 and the i copy in a2 from the
// top of the block, so the mask is materialised twice (lui t1,0xff00 x2, the one
// surplus instruction); (2) three schedule moves inside the same block: retail
// masks the address before the tag load and stores before the second lw ot, ours
// sinks the store below the masked chain and hoists the arg copies. Both blocks
// carry the identical residual, so one source spelling would close both.
// Round 689 preset screens (new): this unit does not compile under
// gcc-2.7.2-cdk-psx or gcc-2.6.0-psx at all (try_flags.sh prints compile-failed for
// func_8008004C under both), so the hand-out is not a preset question here.
// Do not re-spend on these, all measured (531/587/661/689): pDrawMode for the
// addPrim argument 92.55 (locally coalesces with the masked value, 6 insns lost);
// primAddr local before addPrim 92.72 / 1448 / 362 - RETAIL-S EXACT SIZE, fails only
// because loop.c then hoists ctx*12 out of the draw block into the bnez delay slot
// at the loop head; primAddr assigned after the addPrim line BYTE-IDENTICAL to this
// body; primAddr in the ORDER loop only 96.14 / 1440 / 360 (8 bytes short); pBuffer
// and pString variants 89-92; permuter twice (1267 and 1557 iters) PERMUTER_NONE.
// PARKED 95.91% (round 732 re-measured LIVE, unchanged from 531/587/661/689): 1452 bytes / 363 insns against retail's 1448 / 362.
// Round 732 measured the masked value as a STATEMENT (that is what the older (b) variant really changed): assigning
// 'primAddr = (u_long)&g_FieldTextBoxes[i].drawModes[ctx] & 0xFFFFFF;' on the line before addPrim, with addPrim keeping
// its own full-address argument and only the call taking primAddr, is 92.72 / 1448 / 362 - BYTE-IDENTICAL to (b), so
// the 8 bytes (b) loses come from the statement, not from the call passing a local. The reason is visible in the diff:
// as a statement it costs loop 1 its HOISTED 0xFF000000 constant (s5 in retail and in this body) and the mask becomes
// 'lui t1,0xff00' inside the block. The same statement in the FIRST loop only is 95.27 / 1452 / 363 / 97 differing
// lines, worse than this body, so retail's loop-1 shape (the mask AND emitted early, before the prim's lw) is the
// post-reload scheduler's doing and cannot be bought with a source statement. Residual unchanged and unmoved: one
// $a2/$t0 hand-out per draw block (retail's address in $a2 so the i copy lands late, ours the i copy in $a2 so the
// mask register is re-materialised once in the order loop) plus two schedule rows. Permuter twice, PERMUTER_NONE.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/field/nonmatchings/dialogue/text_box_render", func_8008004C);
#else
void func_8008004C(u_long* pOt, int ctx) {
    s32 order[4];
    s32 count;
    s32 activeIndex;
    int i;
    int n;
    FieldTextBoxString* pString;
    short* pBufferSlot;

    D_800ADE98++;
    if ((D_800ADE98 & 3) == 0) {
        g_FieldTextBoxFrameIndex++;
    }
    if (g_FieldTextBoxFrameIndex >= 5) {
        g_FieldTextBoxFrameIndex = 0;
    }

    activeIndex = 0xFF;
    for (i = 0; i < 4; i++) {
        if (g_FieldTextBoxes[i].unk412 != 0) {
            activeIndex = i;
        }
    }

    count = 0;
    for (i = 3; i >= 0; i--) {
        order[i] = TEXT_BOX_UNINITIALIZED;
    }

    for (i = 0; i < 4; i++) {
        if (g_FieldTextBoxes[i].visibility == 0 && g_FieldTextBoxes[i].unk412 != 0) {
            pString = (FieldTextBoxString*)g_FieldTextBoxes[i]._pad;
            g_FieldTextBoxes[i].continueArrow.visibility = -1;
            if (g_FieldTextBoxes[i].windowOpenTimer == 0) {
                if (SystemStringGetUnk6B(pString) != 0) {
                    if (g_FieldTextBoxes[i].cursor.visibility != 0) {
                        g_FieldTextBoxes[i].continueArrow.visibility = 0;
                    }
                }
                if (g_FieldP1ButtonsReleased & CTRL_BTN_CIRCLE) {
                    g_FieldTextBoxes[i].cursor.visibility = -1;
                    g_FieldActors[g_FieldTextBoxes[i].ownerActorID].pActorData->dialogCursorPosition =
                        (u_char)g_FieldTextBoxes[i].cursor.curPosition +
                        (u_char)g_FieldTextBoxes[i].cursor.startPosition;
                    SystemStringClearStateFlags(pString);
                }
                if (pString->unk82 == 0) {
                    pBufferSlot = &g_FieldTextBoxes[i]._pad[0x48];
                    SystemStringPushBuffer(pString, *(void**)pBufferSlot);
                }
                func_80034888(pString, pOt, ctx);
            }
            addPrim(pOt, (u_long*)&g_FieldTextBoxes[i].drawModes[ctx]);
            func_8007E1C0(pOt, ctx, i, (u_long)&g_FieldTextBoxes[i].drawModes[ctx] & 0xFFFFFF);
            FieldTextBoxUpdateCursorInput(i, pOt, ctx);
        }
    }

    for (n = 0; n < 4; n++) {
        for (i = 0; i < 4; i++) {
            if (g_FieldTextBoxes[i].order == n) {
                order[i] = count++;
                if (g_FieldTextBoxes[i].visibility == 0 && i != activeIndex) {
                    pString = (FieldTextBoxString*)g_FieldTextBoxes[i]._pad;
                    g_FieldTextBoxes[i].continueArrow.visibility = -1;
                    if (g_FieldTextBoxes[i].windowOpenTimer == 0) {
                        if ((g_FieldP1ButtonsReleased & CTRL_BTN_CIRCLE) && g_FieldTextBoxes[i].order == 0) {
                            g_FieldTextBoxes[i].cursor.visibility = -1;
                            g_FieldActors[g_FieldTextBoxes[i].ownerActorID].pActorData->dialogCursorPosition =
                                (u_char)g_FieldTextBoxes[i].cursor.curPosition +
                                (u_char)g_FieldTextBoxes[i].cursor.startPosition;
                            SystemStringClearStateFlags(pString);
                        }
                        if (pString->unk82 == 0) {
                            pBufferSlot = &g_FieldTextBoxes[i]._pad[0x48];
                            SystemStringPushBuffer(pString, *(void**)pBufferSlot);
                        }
                        func_80034888(pString, pOt, ctx);
                        if (SystemStringGetUnk6B(pString) != 0) {
                            if (g_FieldTextBoxes[i].cursor.visibility != 0) {
                                g_FieldTextBoxes[i].continueArrow.visibility = 0;
                            }
                        }
                    }
                    addPrim(pOt, (u_long*)&g_FieldTextBoxes[i].drawModes[ctx]);
                    func_8007E1C0(pOt, ctx, i, (u_long)&g_FieldTextBoxes[i].drawModes[ctx] & 0xFFFFFF);
                    FieldTextBoxUpdateCursorInput(i, pOt, ctx);
                }
                if (g_FieldTextBoxes[i].order == TEXT_BOX_UNINITIALIZED) {
                    order[i] = TEXT_BOX_UNINITIALIZED;
                }
            }
        }
    }

    for (n = 0; n < 4; n++) {
        g_FieldTextBoxes[n].order = order[n];
    }

    addPrim(pOt, (u_long*)&D_800B1DF4[g_FieldCurRenderContextIndex][0]);
}
#endif













void FieldTextBoxUpdate(void) {
    int i;

    for (i = 0; i < 4; i++) {
        if (!g_FieldTextBoxes[i].visibility) {
            // TODO: _pad[0x8] is probably a short holding some flags
            if (g_FieldTextBoxes[i].windowOpenTimer == 0 && !(g_FieldTextBoxes[i]._pad[0x8] & 4)) {
                FieldTextBoxFree( (i*0x10000) >> 0x10);
            }
            if (g_FieldTextBoxes[i].status == 0) {
                FieldTextBoxFree( (i*0x10000) >> 0x10);
            }
            if (g_FieldTextBoxes[i].windowOpenTimer) {
                g_FieldTextBoxes[i].windowOpenTimer--;
            }
        }
    }
}

// Get index of textbox with order 0
int FieldTextBoxGetTopIndex(void) {
    int i;
    
    for (i = 0; i < 4; i++) {
        if (g_FieldTextBoxes[i].order == 0) {
            return i;
        }
    }
    return TEXT_BOX_UNINITIALIZED;
}


// Is textbox free to use?
int FieldTextBoxHasFreeSlot(void) {
    int i;

    for (i = 0; i < 4; i++) {
        if (g_FieldTextBoxes[i].order == TEXT_BOX_UNINITIALIZED) {
            return 0;
        }
    }
    return -1;
}

// Get index of textbox with lowest order
int FieldTextBoxGetBottomIndex(void) {
    int i;
    int nResult;
    int lowestOrder;
    
    lowestOrder = 0; // 0 = Top
    nResult = 0xFFFF;
    
    for (i = 0; i < 4; i++) {
        if (g_FieldTextBoxes[i].order != 0xFFFF && g_FieldTextBoxes[i].order >= lowestOrder) {
            lowestOrder = g_FieldTextBoxes[i].order;
            nResult = i;
        }
    }
    return nResult;
}

// Update textbox order
int FieldTextBoxAllocateTop(void) {
    int i;

    for (i = 0; i < 4; i++) {
        if (g_FieldTextBoxes[i].order != TEXT_BOX_UNINITIALIZED) {
            g_FieldTextBoxes[i].order++;
        }
    }

    for (i = 0; i < 4; i++) {
        if (g_FieldTextBoxes[i].order == TEXT_BOX_UNINITIALIZED) {
            g_FieldTextBoxes[i].order = 0;
            return i;
        }
    }

    return TEXT_BOX_UNINITIALIZED;
}