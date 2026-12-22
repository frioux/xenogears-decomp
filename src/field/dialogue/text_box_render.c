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

// The clip rects of the sixteen draw modes below.
extern RECT g_FieldTextBoxDrawModeRects[];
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

void FieldTextBoxInitialize(void) {
    int i;
    RECT rect;

    rect.x = rect.y = 0;
    rect.w = rect.h = 0xFF;

    for (i = 0; i < 16; i++) {
        // The original sets each rect twice.
        g_FieldTextBoxDrawModeRects[i].x = g_FieldTextBoxDrawModeRects[i].y = 0;
        g_FieldTextBoxDrawModeRects[i].w = g_FieldTextBoxDrawModeRects[i].h = 0xFF;
        g_FieldTextBoxDrawModeRects[i].x = g_FieldTextBoxDrawModeRects[i].y = 0;
        g_FieldTextBoxDrawModeRects[i].w = g_FieldTextBoxDrawModeRects[i].h = 0xFF;
        SetDrawMode(&D_800B1DF4[0][i], NULL, 0, GetTPage(0, 0, 0x380, 0x100), &g_FieldTextBoxDrawModeRects[i]);
        SetDrawMode(&D_800B1DF4[1][i], NULL, 0, GetTPage(0, 0, 0x380, 0x100), &g_FieldTextBoxDrawModeRects[i]);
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
// The frame rects of the text box: the eight border pieces, then the five
// cursor and the five continue arrow animation frames.
typedef struct {
    RECT border[8];
    RECT cursor[5];
    RECT arrow[5];
} FieldTextBoxRects;
extern FieldTextBoxRects g_FieldTextBoxRects __asm__("D_800ADE9C");

// 69.33%: 464 instructions / 1856 bytes against retail 488 / 1952, frame 0x78 against 0x70.
// Plain longhand source. Older bodies scored up to 80.3% only with five __asm__ aliases of
// g_FieldTextBoxes (one per block, to stop cse sharing the address) and cast+offset arithmetic.
// Retail re-forms g_FieldTextBoxes + 0xAC before most calls, keeps index * 0x498 in s0 and
// recomputes it inside the border loop; this body keeps the anchor at +0xC4 and hoists more.
// Leads: the first address retail forms is box + 0xAC (the window rect), so a member at 0xAC is
// probably referenced by pointer (a FieldTextBoxWindow* local at +0xAC gave 70.93% but computes
// index * 0x498 before the first GetTPage, which retail does after).
// The three rect tables are one object: retail derives D_800ADE9C+6 from the arrow table's
// address, which needs a single symbol (FieldTextBoxRects).
#ifndef NON_MATCHING
INCLUDE_ASM("asm/field/nonmatchings/dialogue/text_box_render", FieldTextBoxInitializePrimitives);
#else
void FieldTextBoxInitializePrimitives(int index) {
    RECT rect;
    int i;

    // Background
    SetDrawMode(&g_FieldTextBoxes[index].background.drawModes[0], NULL, 0, GetTPage(0, 2, 0x280, 0x1F0), NULL);
    SetDrawMode(&g_FieldTextBoxes[index].background.drawModes[1], NULL, 0, GetTPage(0, 2, 0x280, 0x1F0), NULL);
    SetTile(&g_FieldTextBoxes[index].background.tiles[0]);
    setRGB0(&g_FieldTextBoxes[index].background.tiles[0], g_SystemBackdropColor, D_800594D5, D_800594D6);
    SetSemiTrans(&g_FieldTextBoxes[index].background.tiles[0], 1);
    g_FieldTextBoxes[index].background.tiles[1] = g_FieldTextBoxes[index].background.tiles[0];

    // Continue arrow
    rect.x = g_FieldTextBoxRects.arrow[0].x;
    rect.y = g_FieldTextBoxRects.arrow[0].y;
    rect.w = g_FieldTextBoxRects.arrow[0].w;
    rect.h = g_FieldTextBoxRects.arrow[0].h;
    SetDrawMode(&g_FieldTextBoxes[index].continueArrow.drawModes[0], NULL, 0, GetTPage(0, 0, 0x298, 0x1C0), &rect);
    SetDrawMode(&g_FieldTextBoxes[index].continueArrow.drawModes[1], NULL, 0, GetTPage(0, 0, 0x298, 0x1C0), &rect);
    SetSprt(&g_FieldTextBoxes[index].continueArrow.sprites[0]);
    setRGB0(&g_FieldTextBoxes[index].continueArrow.sprites[0], 0x80, 0x80, 0x80);
    g_FieldTextBoxes[index].continueArrow.sprites[0].w = 0xC;
    g_FieldTextBoxes[index].continueArrow.sprites[0].clut = GetClut(0x100, 0xF6);
    g_FieldTextBoxes[index].continueArrow.sprites[0].u0 = 0x80;
    g_FieldTextBoxes[index].continueArrow.sprites[0].v0 = 0xC0;
    g_FieldTextBoxes[index].continueArrow.sprites[0].h = 0x8;
    g_FieldTextBoxes[index].continueArrow.sprites[0].x0 = 0x0;
    g_FieldTextBoxes[index].continueArrow.sprites[0].y0 = 0x0;
    g_FieldTextBoxes[index].continueArrow.sprites[1] = g_FieldTextBoxes[index].continueArrow.sprites[0];

    // Cursor
    rect.x = g_FieldTextBoxRects.cursor[0].x;
    rect.y = g_FieldTextBoxRects.cursor[0].y;
    rect.w = g_FieldTextBoxRects.cursor[0].w;
    rect.h = g_FieldTextBoxRects.cursor[0].h;
    SetDrawMode(&g_FieldTextBoxes[index].cursor.drawModes[0], NULL, 0, GetTPage(0, 0, 0x288, 0x1C0), &rect);
    SetDrawMode(&g_FieldTextBoxes[index].cursor.drawModes[1], NULL, 0, GetTPage(0, 0, 0x288, 0x1C0), &rect);
    SetSprt(&g_FieldTextBoxes[index].cursor.sprites[0]);
    setRGB0(&g_FieldTextBoxes[index].cursor.sprites[0], 0x80, 0x80, 0x80);
    g_FieldTextBoxes[index].cursor.sprites[0].h = 0xC;
    g_FieldTextBoxes[index].cursor.sprites[0].clut = GetClut(0x100, 0xF6);
    g_FieldTextBoxes[index].cursor.sprites[0].u0 = 0x80;
    g_FieldTextBoxes[index].cursor.sprites[0].v0 = 0xC0;
    g_FieldTextBoxes[index].cursor.sprites[0].w = 0x8;
    g_FieldTextBoxes[index].cursor.sprites[0].x0 = 0x0;
    g_FieldTextBoxes[index].cursor.sprites[0].y0 = 0x0;
    g_FieldTextBoxes[index].cursor.sprites[1] = g_FieldTextBoxes[index].cursor.sprites[0];
    g_FieldTextBoxes[index].continueArrowTimer = 2;

    // Borders
    for (i = 0; i < 8; i++) {
        rect.x = g_FieldTextBoxRects.border[i].x;
        rect.y = g_FieldTextBoxRects.border[i].y;
        rect.w = g_FieldTextBoxRects.border[i].w;
        rect.h = g_FieldTextBoxRects.border[i].h;
        SetDrawMode(&g_FieldTextBoxes[index].borders.drawModes1[i], NULL, 0, GetTPage(0, 2, 0x280, 0x1F0), &rect);
        SetDrawMode(&g_FieldTextBoxes[index].borders.drawModes2[i], NULL, 0, GetTPage(0, 2, 0x280, 0x1F0), &rect);
        SetSprt(&g_FieldTextBoxes[index].borders.sprites[0][i]);
        setRGB0(&g_FieldTextBoxes[index].borders.sprites[0][i], 0x80, 0x80, 0x80);
        g_FieldTextBoxes[index].borders.sprites[0][i].clut = GetClut(0x100, 0xF4);
        SetSemiTrans(&g_FieldTextBoxes[index].borders.sprites[0][i], 1);
        g_FieldTextBoxes[index].borders.sprites[0][i].u0 = 0x80;
        g_FieldTextBoxes[index].borders.sprites[0][i].v0 = 0xC0;
        g_FieldTextBoxes[index].borders.sprites[0][i].w = g_FieldTextBoxRects.border[i].w;
        g_FieldTextBoxes[index].borders.sprites[0][i].x0 = 0x0;
        g_FieldTextBoxes[index].borders.sprites[0][i].y0 = 0x0;
        g_FieldTextBoxes[index].borders.sprites[0][i].h = g_FieldTextBoxRects.border[i].h;
        g_FieldTextBoxes[index].borders.sprites[1][i] = g_FieldTextBoxes[index].borders.sprites[0][i];
    }

    // Portrait
    rect.y = 0;
    rect.x = 0;
    rect.h = 0xFF;
    rect.w = 0xFF;
    SetDrawMode(&g_FieldTextBoxes[index].portrait.drawModes[0], NULL, 0, GetTPage(1, 0, 0x2C0, 0x100), &rect);
    SetDrawMode(&g_FieldTextBoxes[index].portrait.drawModes[1], NULL, 0, GetTPage(1, 0, 0x2C0, 0x100), &rect);
    SetPolyFT4(&g_FieldTextBoxes[index].portrait.polys[0]);
    setRGB0(&g_FieldTextBoxes[index].portrait.polys[0], 0x80, 0x80, 0x80);
    g_FieldTextBoxes[index].portrait.polys[0].clut = GetClut(0, 0xE0);
    g_FieldTextBoxes[index].portrait.polys[0].tpage = GetTPage(1, 0, 0x2C0, 0x100);
    g_FieldTextBoxes[index].portrait.polys[1] = g_FieldTextBoxes[index].portrait.polys[0];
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

// The box seen with its SystemString as a member, and the text speed as an array: retail
// stores through the box at constant offsets and reloads the divisor after each store.
typedef struct {
    DR_MODE drawModes[2];
    FieldTextBoxString string;
    u8 _padAC[sizeof(FieldTextBox) - 0x18 - sizeof(FieldTextBoxString)];
} FieldTextBoxWithString;
extern FieldTextBoxWithString g_FieldTextBoxStrings[] __asm__("g_FieldTextBoxes");
extern s16 g_FieldTextScaleDivisorView[] __asm__("g_FieldTextScaleDivisor");

// 98.05%: 451 instructions / 1804 bytes, same size as retail.
// Residual: frame 0x68 against 0x70 (retail has one more 8-byte slot above the three spills of
// x, y and dialogIndex; actorIndex, faceFlags, width or height narrowed to 16 bits gives 0x70
// but adds instructions), and the schedule of the two width/height offset computations.
// The permuter cannot parse the unit.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/field/nonmatchings/dialogue/text_box_render", func_8007F8DC);
#else
s32 func_8007F8DC(s16 x, s16 y, s32 dialogIndex, s32 textBoxIndex, s32 width, s32 height,
                  s32 curActorIndex, s32 actorIndex, s32 mode, u32 flags, u32 faceFlags) {
    FieldTextBoxAnchor anchor;
    u32 dialogFlags;
    u32 upperFlags;
    u32 boxFlags;
    s32 inset;
    s32 value;
    s32 i;
    s32 slot;
    ActorData* pActorData;

    y -= FIELD_TEXT_BOX_BORDER_WIDTH;

    dialogFlags = g_FieldActors[curActorIndex].pActorData->dialogFlags;
    upperFlags = dialogFlags >> 0x10;
    if (upperFlags == 0) {
        boxFlags = dialogFlags & 0xFFFF;
    } else {
        boxFlags = upperFlags & 0xFFFF;
    }
    boxFlags |= flags;

    for (i = 0; i < 4; i++) {
        slot = D_800ADE90 & 3;
        D_800ADE90++;
        if (g_FieldTextBoxAllocationStates[slot] == -1) {
            g_FieldTextBoxAllocationStates[slot] = 0;
            break;
        }
    }
    slot = textBoxIndex;

    g_FieldTextBoxStrings[textBoxIndex].string.args[0] = FieldScriptVMGetVariableValue(0x16);
    g_FieldTextBoxStrings[textBoxIndex].string.args[1] = FieldScriptVMGetVariableValue(0x18);
    g_FieldTextBoxStrings[textBoxIndex].string.args[2] = FieldScriptVMGetVariableValue(0x1A);
    value = FieldScriptVMGetVariableValue(0x1C);
    g_FieldTextBoxStrings[textBoxIndex].string.args[3] = value;
    g_FieldTextBoxStrings[textBoxIndex].string.stringRef = value;

    switch (mode) {
    case 2:
        anchor.x = FIELD_TEXT_BOX_CENTER_X;
        anchor.y = y + 0x20;
        break;
    case 3:
        anchor.x = x + FIELD_TEXT_BOX_BORDER_WIDTH;
        anchor.x += width * 2;
        anchor.y = y + FIELD_TEXT_BOX_BORDER_WIDTH;
        anchor.y += height * 7;
        break;
    default:
        FieldProjectActorPointToScreen(actorIndex, &anchor.x, &anchor.y, -0x40);
        break;
    }

    pActorData = g_FieldActors[curActorIndex].pActorData;
    if (pActorData->faceId != 0xFF && !(boxFlags & 0x2)) {
        if (!(boxFlags & 0x402)) {
            FieldTextBoxSetPortraitUV(textBoxIndex,
                ((((ActorScriptFlagWord*)pActorData)->scriptFlags >> 1) & 0xE) | 1);
        } else {
            FieldTextBoxSetPortraitUV(textBoxIndex,
                (((ActorScriptFlagWord*)pActorData)->scriptFlags >> 1) & 0xE);
        }
        g_FieldTextBoxes[textBoxIndex].portrait.portraitID =
            g_FieldActors[curActorIndex].pActorData->faceId;
        g_FieldTextBoxes[textBoxIndex].portrait.shouldRenderPortrait = 1;
    } else {
        g_FieldTextBoxes[textBoxIndex].portrait.portraitID = 0x80;
        g_FieldTextBoxes[textBoxIndex].portrait.shouldRenderPortrait = 0;
    }

    g_FieldTextBoxes[textBoxIndex].cursor.visibility = -1;
    FieldTextBoxSetRect(textBoxIndex, x, y, width * FIELD_TEXT_BOX_CHAR_WIDTH + FIELD_TEXT_BOX_BORDER_WIDTH * 2,
                        height * FIELD_TEXT_BOX_LINE_HEIGHT + FIELD_TEXT_BOX_BORDER_WIDTH * 2);

    inset = 0;
    if (g_FieldActors[curActorIndex].pActorData->faceId != 0xFF) {
        inset = (boxFlags & 0x402) == 0 ? FIELD_TEXT_BOX_PORTRAIT_INDENT : 0;
    }
    SystemStringInit(TEXT_BOX_STRING(textBoxIndex), D_800ADF54[slot].vramX,
                     D_800ADF54[slot].vramY, x + FIELD_TEXT_BOX_BORDER_WIDTH + inset,
                     y + FIELD_TEXT_BOX_BORDER_WIDTH, width, height);

    if (boxFlags & 0x400) {
        g_FieldTextBoxes[textBoxIndex].flags |= 0x20;
    }
    if (g_FieldTextScaleDivisorView[0] == 8) {
        g_FieldTextBoxStrings[textBoxIndex].string.unk68 = 1;
    } else {
        g_FieldTextBoxStrings[textBoxIndex].string.unk68 = 2;
    }
    g_FieldTextBoxStrings[textBoxIndex].string.pBuffer = GetStringEntry(g_FieldDialogs, dialogIndex);
    g_FieldTextBoxes[textBoxIndex].visibility = 0;
    g_FieldTextBoxStrings[textBoxIndex].string.flags |= 0x2;
    g_FieldTextBoxes[textBoxIndex].windowOpenTimer = g_FieldTextScaleDivisorView[0];
    g_FieldTextBoxes[textBoxIndex].ownerActorID = curActorIndex;
    g_FieldTextBoxes[textBoxIndex].talkingActorID = actorIndex;
    if (!(faceFlags & 0x800)) {
        g_FieldTextBoxes[textBoxIndex].unk412 = 0;
    } else {
        g_FieldTextBoxes[textBoxIndex].unk412 = 1;
    }

    width = width * 2 + FIELD_TEXT_BOX_BORDER_WIDTH;
    height = height * 7 + FIELD_TEXT_BOX_BORDER_WIDTH;
    g_FieldTextBoxes[textBoxIndex].positionOffsetX = (anchor.x - width - x) << 16;
    g_FieldTextBoxes[textBoxIndex].positionOffsetY = (anchor.y - height - y) << 16;

    if (!(boxFlags & 0x100)) {
        g_FieldTextBoxes[textBoxIndex].positionOffsetDeltaX =
            -(g_FieldTextBoxes[textBoxIndex].positionOffsetX / g_FieldTextScaleDivisorView[0]);
        g_FieldTextBoxes[textBoxIndex].positionOffsetDeltaY =
            -(g_FieldTextBoxes[textBoxIndex].positionOffsetY / g_FieldTextScaleDivisorView[0]);
    } else {
        g_FieldTextBoxes[textBoxIndex].windowOpenTimer = 1;
        g_FieldTextBoxes[textBoxIndex].positionOffsetDeltaX =
            -g_FieldTextBoxes[textBoxIndex].positionOffsetX;
        g_FieldTextBoxes[textBoxIndex].positionOffsetDeltaY =
            -g_FieldTextBoxes[textBoxIndex].positionOffsetY;
    }

    if ((g_FieldActors[actorIndex].pActorData->flags & 0x200) && !(boxFlags & 0x1)) {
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