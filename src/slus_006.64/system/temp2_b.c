#include "common.h"
#include "system/menu.h"
#include "psyq/inline_c.h"

// Split out of system/temp2 at file 0x173A4 (config/slus_006.64.yaml): the original
// object that owned func_80026BA4 reached g_GfxCurWorkBuffer/g_GfxCurWorkBufferEnd
// with the assembler's ABSOLUTE expansion (lui %hi then lw %lo), i.e. neither symbol
// was in that TU's small data. include/system/animation.h declares both as tentative
// definitions, and maspsx rewrites every reference to a tentative definition to
// %gp_rel, which the matched neighbours (GfxQueueSpriteTileData, GfxSetRenderContext,
// SpriteDrawTile) need. One TU cannot produce both shapes, so this unit declares the
// two symbols extern and nothing else moves.
extern void* g_GfxCurWorkBuffer;
extern void* g_GfxCurWorkBufferEnd;

// Queues one semi-transparent textured quad per record of the dirent.
//
// The pre-carve park sat at 68.00% and blamed the TU boundary: the old body kept
// g_GfxCurWorkBuffer in a %gp_rel form the neighbours need, and system/temp2 is still one
// unit with the matched GfxQueueSpriteTileData/GfxSetRenderContext. That is what the split
// fixed - the absolute lui/lw form comes out of this TU now.
//
// Best 91.88% (552 bytes / 138 insns = retail's exact size and instruction count). Retail's
// guard, frame, saved set (s0-s7 + fp), spill map (pDirent at 0x10, i at 0x14, count at
// 0x18, offset at 0x1C, u at 0x20, x/y in their home slots at 0x58/0x5C) and the whole load
// block are reproduced instruction for instruction. What is left is ONE allocator tie and
// the scheduling it drags: retail keeps x0 in $s3 and v in $s4, this body mirrors them, and
// because the x0 add then waits on the x home-slot reload the prim stores come out
// v0,v1,v2,v3,x0,x1,x2,x3 where retail has x0,v0,v1,x1,x2,x3,v2,v3. Two further lines of the
// same cause: retail loads texPageX straight into $s1 and its texPageX_lsb shift lands in
// $v1, while this body spends $v1 on a texPageX temp and leaves the shift in $v0. Both tied
// values are 5 refs over the same live range, which is the tie no spelling separates.
// Load-bearing details (each measured against a byte-identical or lower score):
//   - the guard indexes the global directly, ((POLY_FT4*)g_GfxCurWorkBuffer + count): with
//     'pPrim = g_GfxCurWorkBuffer;' first, cc1 gives the guard's buffer a callee-saved
//     register and moves the frame/prologue.
//   - a texPageId local assigned BEFORE GetClut, so pData dies at the call (otherwise the
//     record base needs a callee-saved register and pPrim gets spilled instead).
//   - the prim stores add x/y AT the store ('pPrim->x0 = x0 + x;'), which is what makes cc1
//     read the x/y home slots (0x58/0x5C) AFTER the two calls, as retail does.
//   - (s16) casts on the u16 fields width/height/x/u: that is retail's lh set. Unexplained
//     but measured: without them cc1 emits lhu and the body sits 3 points lower.
//   - reusing the u variable as the texPageX raw temp (before u is reloaded as pData->u)
//     flipped the spilled value from h to u: 81.26 -> 91.88. Inlining texPageX back into the
//     expression is 81.26% / 548 bytes / 137 insns, i.e. the extra local is what keeps h in
//     $s7 and off the stack; x0 = (s16)pData->x with no u16 rawX local is byte-identical to
//     the rawX form, so that temp was never the win.
// ROUND 536 measured the other half of that trade and named the wall. A `u16 rawX` temp for
// texPageX (u kept only for the u field) IS retail's texPageX block exactly - lhu straight
// into $s1, andi s1,s1,0xffc0 in place, sra v1,v0 - but it measures the same 81.26% / 548
// bytes / 137 insns, because it hands u $s7 and spills h to 32(sp). The two shapes are
// exclusive: the in-place andi needs a HI-mode temp that dies at the mask, and only the word
// u reused as that temp gives u the earlier live start that makes it the ninth value the
// allocator spills. Retail has all nine (fp=pPrim, s0=texPageY, s1=texPageX, s2=y0, s3=x0,
// s4=v, s5=texPageId, s6=w, s7=h) with u in the stack word, i.e. BOTH properties, so its RTL
// had a pseudo set no spelling of this body produces; the x0/v mirror and the v-group-before-
// x-group store order are consequences of the same single choice. Also measured this round:
// a `(u16)u` cast on the reused word local is byte-identical to no cast (the temp is
// eliminated), and moving `v = pData->v;` below x0's assignment in the load block is
// byte-identical (the emitted load order is not source order).
// Tried and dead: preset screens on the 91.88 body (gcc-2.7.2 83.07, gcc-2.6.0 will not
// compile) and pre-carve (cdk -G0 67.17, 2.6.0 67.64, 2.7.2 67.82); a pData induction
// pointer (69.50); pDirent+offset with sizeof in the for-increment; s16 locals for w/h/x0/u/v
// (142 insns); s16 v alone (87.45 / 556 / 139); the whole v group written before the x group
// (89.40 / 556 / 139); a do-while(0) barrier around the two calls (82.86 / 544 / 136);
// reordering the load block to retail's emitted order (byte-identical - the emitted load
// order is not source order); count/i declaration swap and moving u to the end of the
// declaration list (both byte-identical); two 4-minute permuter runs (the earlier one from
// 76% added a store to v2 - wrong code; round 477 from 91.88 reported PERMUTER_BETTER
// base=1145 best=850 by hoisting x0 + x into a local before the two calls, which measures
// 89.01% on objdiff because it moves the add ahead of the calls where retail has it after -
// the permuter's metric is not objdiff's, so judge candidates with diff_func.sh).
// Round 634 re-measured this park live: 91.88% / 552 bytes / 138 insns, unchanged, and the
// s3/s4 (x0,v) tie is still the only cause (v has the higher priority - 7 refs over a longer
// live range against x0's 5 - so it takes the lower register here and retail gives it to
// x0). Three new measurements against that tie, all worse or equal:
//   - writing the masked texPageX back into u (`u = pData->texPageX; u = (s16)(u & 0xFFC0) +
//     texPageX_lsb;`) to get retail's in-place `andi s1,s1,0xffc0` collapses the whole lsb
//     shift block instead (gcc folds the u16 mask), 69.32% / 484 bytes / 121 insns.
//   - assigning x0 before v in the load block to give x0 the lower pseudo number: 91.75%,
//     same 40 differing lines, registers unchanged (the tie is priority, not allocno order).
//   - `for (offset = 4, i = 0; ...)` to put the i store in retail's beqz delay slot: 91.80%
//     (the li still fills the slot; the init block then differs by two lines not one).
// Round 662: the residual is TWO independent ties, not one. The x0/v inversion does not move with
// the texPageX choice - the 91.88 body and the rawX body both emit `lh s3,2(a2)` for v and
// `lh s4,8(a2)` for x0, where retail has v in s4 and x0 in s3. Retail's priority order over the
// eight s-registers is texPageY, texPageX, y0, x0, v, texPageId, w, h; every body measured so far
// gives v the slot retail gives x0 and vice versa, and swaps nothing else. So a future round must
// fix that tie separately from the texPageX/u one.
// Retail also loads pData->u TWICE (lhu v0,0(a2) for the shift, lh v1,0(a2) for the u stores), so
// `u_shifted = pData->u << 0x10;` has to read the field directly and `u = (s16)pData->u;` must
// stay a second load - fusing them drops one.
// Also measured this round: a `s32 rawX` temp is byte-identical to round 536's u16 rawX (81.26% /
// 548 bytes / 137 insns), so the temp's type is irrelevant; what moves the spill from h to u is
// only whether u's pseudo starts at the texPageX load. Splitting the loop init into `i = 0;
// offset = 4;` statements is byte-identical to the `for (i = 0, offset = 4; ...)` form (the li
// still takes the beqz delay slot).
// Round 683 re-measured this body live: 91.88% / 552 bytes / 138 insns, the x0/v tie unchanged.
// Two NEW shapes tried against it, both from retail's three in-place adds (addu s3,s3,t0,
// s4,s4,s7, s2,s2,t1), i.e. compound assignment to the sprite locals:
//   - x0 += x; v += h; y0 += y; and storing the already-offset locals: 86.05% / 548 bytes / 137
//     insns - splitting each pseudo jumps it to the front of the priority order and it drags the
//     whole set around (y0 lands in s4, x0 in s6), so the tie gets worse, not better.
//   - x0 += x alone: 86.46% / 552 bytes / 138 insns, v still takes s3.
// Also measured: -O3 is byte-identical to -O2 (91.88), so this is not an -O question, and the v
// group being emitted before the x group in BOTH bodies shows the store order in the listing is
// the SCHEDULER's output - it is downstream of the x0/v tie, not a spellable input. The remaining
// lever a future round needs is the tie itself (retail's priority order puts x0 in s3 and v in s4
// while every body gives v the lower register), plus one delay-slot nit: retail's second beqz
// takes sw zero,20(sp) (the i = 0 store) and this body puts the li 4 there.
// Round 692 (redo lane) re-measured this park live from a full unpark: 91.88% / 552 bytes /
// 138 insns, i.e. retail's exact size and instruction count, unchanged - the 69.32 the round brief
// quotes is the collapsed u-masked variant below, not this body. Three new shapes against the two
// named ties, all worse:
//   - the texPageX raw temp moved off u onto h (h = pData->texPageX;), so u's live range starts
//     late and should lose the spill contest: 84.64% / 548 bytes / 137 insns.
//   - a separate `u16 px` local for the 0xFFC0 mask: byte-identical to this body (cc1 eliminates
//     the temp), so that register is decided by the raw load's pseudo, not by a new one.
//   - the in-place two-statement mask (temp1's round-662 lever, same XenoGraphics preset):
//     texPageX = pData->texPageX & 0xFFC0; texPageX = (s16)texPageX + texPageX_lsb;
//     79.60% / 548 bytes / 137 insns - without u as the early temp, h spills as in round 536.
// So the in-place mask and u's early live start stay mutually exclusive; that is the wall.
// Round 700 re-measured this body live from an unpark: 91.88% / 552 bytes / 138 insns (retail's
// exact size and instruction count), the two ties of rounds 662/692 unchanged. ONE new shape, the
// do/while(0) STORE-GROUP BARRIER lever (levers.md "A FOUR-TEMP CALLER-SAVED ROTATION ..."): the
// whole pPrim store group wrapped in do { ... } while (0); is 81.83% / 544 bytes / 136 insns - the
// split block re-materialises the x/y home-slot reloads per group and drops two instructions, so
// that lever is dead here (the barrier around the two CALLS was already 82.86 / 544 / 136).
// What the listing shows about the x0/v tie, which no note above spells out: the x home-slot reload
// `lw t0,88(sp)` is already in retail's slot at the head of the store block; what differs is that
// retail's `addu s3,s3,t0` sits immediately below it while this body sinks its `addu s4,s4,t0`
// below the four v stores. So it is not a missing reload and not a block boundary - the x sum is
// one RTL instruction scheduled late, and dragging it up with a source-level `x0 += x`/named sum
// re-ranks the nine s-values (86.46 / 86.05, rounds 683 and 692). That is the same feedback loop
// as before: x0's live range ends at `sh s3,24` in retail (before v's last `sb`), so retail's
// allocation gives x0 the lower register, while any body whose v group is emitted first gives v
// the shorter range and x0 the higher register.
// Round 732 read the allocator's own numbers instead of spelling at the tie (cc1 -da -dl -dg on the
// unit's cpp output: mips-linux-gnu-cpp -Iinclude -I build -DSKIP_ASM, then tools/gcc-2.7.2-cdk-psx/cc1
// -O2 -G8 <unit cc_flags> -da -dl -dg -dumpbase X) and they re-name the residual: the pair is NOT
// x0 against v, it is the CSE'd SUM against v. In this body `x0 + x` is its own block-local pseudo
// (161: 8 refs / 7 insns) and v is 134 (10 refs / 27 insns); `;; Register dispositions:` reads
// `91 in 20  134 in 19  161 in 20`, i.e. $s3 = v and $s4 = x0+x. Retail's `addu s3,s3,t0` keeps the
// sum in x0's own register instead, so its $s3 IS x0+x and $s4 is v - the same two registers holding
// the same two quantities, produced by the in-place spelling that measures 86.46 / 552 / 138 (round
// 683). The `;; 12 regs to allocate:` line of that dump is exactly descending
// floor_log2(refs)*refs/live over the globals (86 pData 4*28/29, 96 3.0, 97 0.857, 87 pPrim 0.8,
// 101 0.72, ... 82 0.017), so the hand-out is arithmetic; this block-local pair is decided before
// global_alloc runs and only the x0-in-place source moves it. Park here.
// Round 743 (redo lane) re-measured this body live from a full unpark: 91.88% / 552 bytes /
// 138 insns = retail's exact size and instruction count, the same 40 differing lines (the x0/v
// pair, the texPageX raw temp in $v1 vs retail's in-place $s1, and the beqz slot taking
// 'li 4' where retail takes 'sw zero,20(sp)'). ONE new shape: the prim stores written per
// vertex (x0,v0,x1,v1,x2,v2,x3,v3) instead of retail's emitted order (x0,v0,v1,x1,x2,x3,v2,v3)
// - byte-identical in size, instruction count and score, so the store order really is sched2's
// output and not a source input. Nothing else new; the wall stands as round 732 named it.
// Round 765 re-measured this body live: 91.88% / 552 bytes / 138 insns, unchanged. ONE new spelling
// for the sum's pseudo identity, the CHAINED store `pPrim->x0 = x0 = x0 + x;` with x1/x2/x3 read off
// the updated x0 (`pPrim->x1 = x0 + w;` ...): 86.46% / 552 bytes / 138 insns - exactly round 683's
// `x0 += x` number, because the same thing happens one step later: x0's new allocno takes $s5, v keeps
// $s3, and texPageId is pushed off $s5 onto $s4, so the x group gains retail's in-place `addu s3,s3,t0`
// and loses texPageId's register instead. So the in-place sum is a REGISTER TRADE, not a net gain, on
// every spelling tried (683, 692, 765). The park is quotient-closed as round 732 read it.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/temp2_b", func_80026BA4);
#else
void func_80026BA4(MenuResourceDirectory* dir, u32 index, s32 x, s32 y, u_long* ot) {
    MenuResourceDirentTextureMetadata* pDirent;
    MenuResourceTextureMetadata* pData;
    POLY_FT4* pPrim;
    s32 i;
    s32 count;
    s32 offset;
    s32 x0;
    s32 y0;
    s32 w;
    s32 h;
    s32 v;
    s32 u_shifted;
    s32 texPageX_lsb;
    s32 texPageX;
    s32 texPageY;
    s32 texPageId;
    s32 u;

    pDirent = (MenuResourceDirentTextureMetadata*)(dir->offsets[index] + (unsigned)dir);
    count = pDirent->count;
    if ((u8*)((POLY_FT4*)g_GfxCurWorkBuffer + count) >= (u8*)g_GfxCurWorkBufferEnd) {
        return;
    }
    if (count == 0) {
        return;
    }

    for (i = 0, offset = 4; i != count; offset += 0x1C, i++) {
        pData = (MenuResourceTextureMetadata*)((u8*)pDirent + offset);
        pPrim = g_GfxCurWorkBuffer;
        g_GfxCurWorkBuffer = pPrim + 1;

        setlen(pPrim, 9);
        setcode(pPrim, 0x2D);

        u_shifted = pData->u << 0x10;
        if (pData->texPageId != 0) {
            texPageX_lsb = u_shifted >> 0x12;
        } else {
            texPageX_lsb = u_shifted >> 0x14;
        }
        u = pData->texPageX;
        texPageX = (s16)(u & 0xFFC0) + texPageX_lsb;
        texPageY = (s16)(pData->texPageY & 0xFF00) + pData->v;

        v = pData->v;
        texPageId = pData->texPageId;
        w = (s16)pData->width;
        h = (s16)pData->height;
        x0 = (s16)pData->x;
        y0 = pData->y;
        u = (s16)pData->u;

        pPrim->clut = GetClut(pData->clutX, pData->clutY);
        pPrim->tpage = GetTPage(texPageId, 0, texPageX, texPageY);

        pPrim->x0 = x0 + x;
        pPrim->v0 = v;
        pPrim->v1 = v;
        pPrim->x1 = x0 + x + w;
        pPrim->x2 = x0 + x;
        pPrim->x3 = x0 + x + w;
        pPrim->v2 = v + h;
        pPrim->v3 = v + h;
        pPrim->y0 = y0 + y;
        pPrim->y1 = y0 + y;
        pPrim->y2 = y0 + y + h;
        pPrim->y3 = y0 + y + h;
        pPrim->u0 = u;
        pPrim->u1 = u + w;
        pPrim->u2 = u;
        pPrim->u3 = u + w;

        AddPrim(ot, pPrim);
    }
}
#endif














// One sprite of a menu resource dirent, converted to screen space with its
// tpage/clut resolved. x/y stay unsigned: they are added to a screen offset.
typedef struct {
    /* 0x00 */ u16 x;
    /* 0x02 */ u16 y;
    /* 0x04 */ u8 u;
    /* 0x05 */ u8 v;
    /* 0x06 */ u8 width;
    /* 0x07 */ u8 height;
    /* 0x08 */ u16 unk8;
    /* 0x0A */ u16 tpage;
    /* 0x0C */ u16 clut;
    /* 0x0E */ u8 unkE[0xA];
} MenuResourceSprite; // Size: 0x18

// Converts the sprites of one dirent into out[]; returns the sprite count.
s32 ResourceHelperGetSpriteList(MenuResourceDirectory* dir, u32 index, MenuResourceSprite* out,
                  u16 x, u16 y) {
    MenuResourceDirentTextureMetadata* pDirent;
    MenuResourceTextureMetadata* pData;
    u32 count;
    u32 i;
    s32 u_shifted;
    s32 texPageX_lsb;
    s32 texPageId;
    s32 texPageX;
    s32 texPageY;

    pDirent = (MenuResourceDirentTextureMetadata*)(dir->offsets[index] + (mem_addr)dir);
    pData = pDirent->data;
    count = pDirent->count;
    for (i = 0; i != count; i++, pData++, out++) {
        u_shifted = pData->u << 0x10;
        if (pData->texPageId != 0) {
            texPageX_lsb = u_shifted >> 0x12;
        } else {
            texPageX_lsb = u_shifted >> 0x14;
        }
        texPageX = (s16)(pData->texPageX & 0xFFC0) + texPageX_lsb;
        texPageY = (s16)(pData->texPageY & 0xFF00) + pData->v;
        texPageId = pData->texPageId;
        out->clut = GetClut(pData->clutX, pData->clutY);
        out->tpage = GetTPage(texPageId, 1, texPageX, texPageY);
        out->u = pData->u;
        out->v = pData->v;
        out->width = pData->width;
        out->height = pData->height;
        out->x = pData->x + x;
        out->y = pData->y + y;
    }
    return count;
}

/* NOT C-REPRODUCIBLE: this stub is handwritten PSY-Q Lite assembly, not gcc output.
Two tells, both absent from all 946 matched .s files of slus_006.64:
  `addi $a1,$zero,0x20`  - ADDI (opcode 8). gcc and maspsx only ever emit the
      ADDIU/ORI forms for `li`, so no C produces this opcode.
  `bne $zero,$t2`        - gcc's mips.md branch patterns put the register
      first (`bne $t2,$zero`, printed `bnez`); $zero first never appears.
The loop shape itself was solved before that was noticed (see below); the body
below is the best C attempt and cannot be pushed further.
Best 74.88% (160 bytes, exactly the original's size). The LOOP SHAPE:
retail's unrotated top test with `li t2,-1` hoisted once before the loop is
`while (1) { if (--count == limit) break; ... }` with `s32 limit = -1;` - a
literal -1 in the compare makes gcc rematerialise it, a limit local is what
hoists it, and the while (1) break keeps gcc from duplicating the exit test
(160 bytes instead of 168). Shapes that do NOT work: while (--count != -1) and
for (;;) { if (--count == -1) break; } 72.54, for (i = count - 1; i != -1; i--)
72.66, for (i = count; i != limit; i--) 70.59.
What is left is register allocation of the nine body values only: retail keeps
color in t6 and ir1/ir2/ir3 in t5/t4/t3, this shape gets v0/t0/v1/a1, so the
final `rgb |= 1` comes out `ori t5,t5,1` there and `li v1,1; or` here, the two
`or`s differ in operand order, and the clamp prologue fills the beqz frames slot
with the level<<7 shift where retail has a nop and shifts after. A separate
`s32 dqp; dqp = level << 7; gte_lddp(dqp);` local changed nothing.
Round 61: shifting in place (`level <<= 7; gte_lddp(level);`) DOES reproduce
retail's in-place `sll a1,a1,0x7` instead of a copy into v0 (74.63 -> 74.88);
the `level >= 0x20` clamp shape is already right. What is left is reorg: retail
leaves a nop in the clamp's bne frames slot where we have the sll, and fills the
loop's `beq a0,t2` slot with the `lhu` where we emit a nop; plus the nine body
values land in t0/v1/a1 instead of t5/t4/t3.
Round 754 re-measured this body live from an unpark: 74.88% / 160 bytes / 39 insns
(retail 164 bytes / 41 insns), the clamp, the loop-shape and the register
residuals above all unchanged. The stub is NOT C AT ALL and the tell is now
proved repo-wide rather than per-opcode: retail's `addi $a1,$zero,0x20` and
`bne $zero,$t2` are mnemonics this toolchain cannot emit from C.
  - maspsx.py has no `addi` anywhere (its li expansion writes addiu, and the
    aspsx<2.30 flag is literally named addiu_at), and GAS's own `li` macro
    expands to addiu/ori, so `level = 0x20;` assembles to `li a1,0x20` ->
    addiu and can never be retail's addi. cc1_probe on this unit's real flags
    confirms cc1 emits addu (never add) for every `+` in the body.
  - `bne $zero,$reg` occurs in exactly ONE stub of the whole repo
    (a grep for 'bne zero,' over every nonmatchings tree: this file only) and in ZERO of
    the 4537 matched functions; `addi` (non-addiu) is in 15 nonmatchings, all
    15 carrying splat's Handwritten marker, and in 3 matched functions, all
    three psyq/libgte bodies transcribed as inline __asm__ (PushMatrix,
    PopMatrix, func_80048DD8).
So no spelling reaches 100% and the four nops retail keeps in its branch delay
slots are the author's, not reorg's. Parked for good; do not re-brief this
function as a C target. */
#ifndef NON_MATCHING
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/temp2_b", func_80026F44);
#else
void func_80026F44(s32 count, s32 level, u16* pDst, u16* pSrc) {
    u16 color;
    s32 limit;
    s32 ir1;
    s32 ir2;
    s32 ir3;
    s32 rgb;

    if (level >= 0x20) {
        level = 0x20;
    }
    level <<= 7;
    gte_lddp(level);
    limit = -1;
    while (1) {
        if (--count == limit) {
            break;
        }
        color = *pSrc++;
        ir1 = color & 0x1F;
        ir2 = color & 0x3E0;
        ir3 = color & 0x7C00;
        gte_ldir123(ir1, ir2, ir3);
        gte_gpf12();
        gte_stir123_gpr(ir1, ir2, ir3);
        ir1 &= 0x1F;
        ir2 &= 0x3E0;
        ir3 &= 0x7C00;
        rgb = ir1 | ir2;
        rgb = ir3 | rgb;
        if (color != 0 && rgb == 0) {
            rgb |= 1;
        }
        *pDst++ = (color & 0x8000) | rgb;
    }
}
#endif

/* Best 64.58% (184 bytes against 176). The content is right - the clamp, the
gte_lddp(level << 7), the per-field diff into IR1-IR3, gte_gpf12, the masked
re-add and the shared store. Two walls, both shared with func_80026F44 and
func_80025C04 above/below (same four-stub GPF family, the only stubs of the
unit the disassembler marks "Handwritten function"):
1. LOOP SHAPE. Retail enters the loop with no pre-loop test:
       addiu a0,a0,1                 <- preheader
   .L: addiu a0,a0,-1
       beqz a0,.Lend
       body
       j .L ; addi a2,a2,2
   so the decrement lives in a0 itself. Every spelling tried
   (for (i=count;i!=0;i--), i=count+1; while(--i!=0), and the shapes parked
   under func_80026F44) makes gcc's duplicate_loop_exit_test rotate it into a
   pre-loop dec+test plus a bottom test, which is 2 instructions more than
   retail. Identical under gcc 2.6.0 / 2.7.2 / 2.7.2-cdk at -O2 (all 64.58),
   so it is not the preset.
2. Retail's result sum is `add` (signed), ours `addu`, and retail re-masks
   *in* from memory per field (andi v1,t4,0x1F / 0x3E0 / 0x7C00 each time)
   instead of keeping the three masked copies, so the register allocation of
   the nine body values differs on top of the loop.
Round 754 re-measured this body live from an unpark: 64.58% / 184 bytes /
45 insns against retail's 176 bytes / 44 insns, both walls above unchanged.
Wall 2 is not a spelling problem - it is proof the stub is hand-written
assembly: the body's `addi $t0,$t0,0x2` / `addi $a3,$a3,0x2` / `addi
$a2,$a2,0x2` and its three signed `add`s are mnemonics no C reaches here.
maspsx.py contains no `addi` at all (its li expansion is addiu; the aspsx<2.30
switch is named addiu_at) and GAS's `li` macro expands to addiu/ori, while
cc1_probe with this unit's real flags emits addu (never add) for the `+` in
the re-add. Repo-wide: `addi` (non-addiu) appears in 15 nonmatchings, all
marked Handwritten, and in 3 matched functions, all inline __asm__
transcriptions in psyq/libgte. So the 64.58 residual is a floor, not a park.
Do not re-brief this function as a C target. */
#ifndef NON_MATCHING
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/temp2_b", func_80026FE8);
#else
void func_80026FE8(s32 count, s32 level, u16* pDst, u16* pSrc, u16* pSrc2) {
    s32 i;
    u16 in;
    u16 base;
    s32 b1;
    s32 b2;
    s32 b3;
    s32 ir1;
    s32 ir2;
    s32 ir3;
    s32 rgb;

    if (level >= 0x21) {
        level = 0x20;
    }
    gte_lddp(level << 7);
    i = count + 1;
    while (--i != 0) {
        in = *pSrc2++;
        base = *pSrc;
        b1 = base & 0x1F;
        b2 = base & 0x3E0;
        b3 = base & 0x7C00;
        ir1 = (in & 0x1F) - b1;
        ir2 = (in & 0x3E0) - b2;
        ir3 = (in & 0x7C00) - b3;
        gte_ldir123(ir1, ir2, ir3);
        gte_gpf12();
        gte_stir123_gpr(ir1, ir2, ir3);
        ir1 = (ir1 & 0x1F) + b1;
        ir2 = (ir2 & 0x3E0) + b2;
        ir3 = (ir3 & 0x7C00) + b3;
        rgb = ir1 | ir2;
        rgb |= ir3;
        *pDst = rgb;
        pSrc++;
        pDst++;
    }
}
#endif
