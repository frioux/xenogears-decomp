#include "common.h"
#include "system/menu.h"
#include "system/animation.h"
#include "psyq/inline_c.h"

// The render block func_8002709C allocates: sixteen textured quads, the flat and
// Gouraud rows GfxProjectQuadBanks fills (one bank of each per screen context), then
// the draw state the quads are sized from.
typedef struct {
    POLY_FT4 ft4[16];  // 0x000
    POLY_F4 f4[4];     // 0x280
    POLY_G4 g4[2];     // 0x2E0
    s32 unk328;        // 0x328
    s32 unk32C;        // 0x32C
    s32 unk330;        // 0x330
    s16 unk334;        // 0x334
    s16 unk336;        // 0x336
    s16 unk338;        // 0x338
    u16 unk33A;        // 0x33A
    u16 unk33C;        // 0x33C
    s16 unk33E;        // 0x33E
    s16 unk340;        // 0x340
    u16 unk342;        // 0x342
    s16 unk344;        // 0x344
    s16 unk346;        // 0x346
    s16 unk348;        // 0x348
    s16 unk34A;        // 0x34A
} Temp2RenderBlock; // Size: 0x34C

// A 16-bit argument passed as a 2-byte aggregate stays a MEM in gcc 2.6.0, so every use
// reloads it narrow (`lhu`) instead of being hoisted into a SImode pseudo. That is the only
// reason arg7 is wrapped here: it buys retail's `lhu v1,0xB8(sp)` for free (98.46 -> 98.85).
// A plain `u16 arg7` does not work - assign_parms hoists it into a fresh slot, frame 0xC0.
typedef struct {
    u16 value;
} Temp2HalfArg;

// PARKED 98.85% / 812 bytes / 203 insns against retail's 808 / 202 (round 681; round 660 was
// 98.46). Unit preset XenoGraphicsLibrary = gcc-2.6.0-psx -O2 -G8, --expand-div.
// THE RESIDUAL IS ONE reload DECISION, the `lhu` of `width`: retail reads its own
// `sw a0,0x70(sp)` spill back with a HImode load, i.e. reload's alter_subreg fold of an
// HImode subreg of a SPILLED SImode pseudo, which 2.6.0 does not do (levers.md records the
// same wall twice: a-word-store-read-as-a-halfword..., a-byte-store-of-a-spilled-parameter...).
// Ours is `lw v1,0x70(sp)` plus a load-delay `nop`: that nop is the +1 insn and the +4 bytes.
// The narrow read IS reachable - a 2-byte aggregate param or a `u16 width16` local both give
// the `lhu` - but both change the entry store from retail's `sw a0,0x70(sp)` to `sh` (the
// aggregate also costs an `sra a0,a0,0x10`, 204 insns), so no spelling has produced `sw` + `lhu`
// together. The same body under gcc-2.7.2-psx does produce the lhu pair (frame 0xA0, 202 insns)
// but then spells the three pVec->vx/vy/vz loads `lw` where retail narrows them (99.01%), so
// neither compiler matches; do not re-screen 2.7.2-cdk (91.17), 2.6.0 -G0 or 2.6.0 -O3 (98.46).
// MEASURED DEAD, do not repeat: the 0x336-first statement order 97.13 / 812 and its aggregate
// form 96.61 - the width reload still lands immediately before its store, so the delay slot
// stays a nop; %256-first (M,W,H,A) 95.20 / 808 - the slot IS filled and the count is retail's,
// but height moves to s3 and the whole hand-out shifts; W,A,H,M 97.76; H,A,W,M 97.12;
// `(u16)width` cast byte-identical; unk334 as u16 byte-identical; `u16 width` parameter 88.21 /
// frame 0xC0; `*(u16 *)&width` gives the lhu but re-lays the frame to 0x98; `u16 width16` local
// assigned first 98.16 / 812 / 203 (`sh` at the spill, nop stays); `Temp2HalfArg width` 97.54 /
// 816 / 204; volatile arg7 84.67; an s32 offset local around the 0x330 ternary 88.99.
// FIXED IN ROUND 681: the FT4 loop counter now takes retail's s3 - all four loops share one
// index variable (`i`); with a separate `j` for the later loops the allocator gave `i` s1.
// What is left besides the width load: retail's `move v0,s0` that starts height % 256 sits two
// slots earlier (before the width load), a scheduler placement no statement order reached.
// Permuter: a 4-minute run on the older 88.99 body found only an unshippable volatile edit;
// none on this body (it is below the 99% bar).
#ifndef NON_MATCHING
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/temp2_r1", func_8002709C);
#else
void* func_8002709C(s32 width, s32 height, s32 arg2, s32 arg3, s32 clutX,
                    s32 clutY, Temp2HalfArg arg7, s32 arg8, VECTOR* pVec, u8* pColors,
                    u16 arg11, u16 arg12, u16 arg13) {
    DRAWENV env;
    Temp2RenderBlock* pBlock;
    s32 i;

    HeapChangeCurrentUser(4, 0);
    pBlock = HeapAlloc(sizeof(Temp2RenderBlock), 0);
    if (pBlock == NULL) {
        return NULL;
    }
    GetDrawEnv(&env);
    pBlock->unk328 = arg2;
    pBlock->unk32C = arg3;
    pBlock->unk33C = pVec->vx;
    pBlock->unk33E = pVec->vy;
    pBlock->unk340 = pVec->vz;
    pBlock->unk346 = arg11;
    pBlock->unk348 = arg12;
    pBlock->unk34A = arg13;
    if (pVec->vz >= 0) {
        pBlock->unk330 = arg8;
    } else {
        pBlock->unk330 = -arg8;
    }
    pBlock->unk334 = width;
    pBlock->unk336 = height;
    pBlock->unk338 = arg7.value;
    pBlock->unk33A = height % 256;
    for (i = 0; i < 16; i++) {
        SetPolyFT4(&pBlock->ft4[i]);
        SetShadeTex(&pBlock->ft4[i], 1);
        pBlock->ft4[i].clut = GetClut(clutX, clutY);
    }
    if (pColors != NULL) {
        pBlock->unk344 = 1;
        for (i = 0; i < 2; i++) {
            SetPolyF4(&pBlock->f4[i]);
            pBlock->f4[i].r0 = pColors[0];
            pBlock->f4[i].g0 = pColors[1];
            pBlock->f4[i].b0 = pColors[2];
            pBlock->f4[i].x0 = 0;
            pBlock->f4[i].y0 = 0;
            pBlock->f4[i].x1 = 0x140;
            pBlock->f4[i].y1 = 0;
            pBlock->f4[i].x2 = 0;
            pBlock->f4[i].x3 = 0x140;
        }
        pColors += 4;
        for (i = 0; i < 2; i++) {
            pBlock->g4[i].r0 = pColors[0];
            pBlock->g4[i].g0 = pColors[1];
            pBlock->g4[i].b0 = pColors[2];
            pBlock->g4[i].r1 = pColors[0];
            pBlock->g4[i].g1 = pColors[1];
            pBlock->g4[i].b1 = pColors[2];
            pColors += 4;
            pBlock->g4[i].r2 = pColors[0];
            pBlock->g4[i].g2 = pColors[1];
            pBlock->g4[i].b2 = pColors[2];
            pBlock->g4[i].r3 = pColors[0];
            pBlock->g4[i].g3 = pColors[1];
            pBlock->g4[i].b3 = pColors[2];
            pColors -= 4;
            SetPolyG4(&pBlock->g4[i]);
            pBlock->g4[i].x0 = 0;
            pBlock->g4[i].x1 = 0x140;
            pBlock->g4[i].x2 = 0;
            pBlock->g4[i].x3 = 0x140;
        }
        pColors += 4;
        for (i = 2; i < 4; i++) {
            SetPolyF4(&pBlock->f4[i]);
            pBlock->f4[i].r0 = pColors[0];
            pBlock->f4[i].g0 = pColors[1];
            pBlock->f4[i].b0 = pColors[2];
            pBlock->f4[i].x0 = 0;
            pBlock->f4[i].x1 = 0x140;
            pBlock->f4[i].x2 = 0;
            pBlock->f4[i].y2 = 0xF0;
            pBlock->f4[i].x3 = 0x140;
            pBlock->f4[i].y3 = 0xF0;
        }
    } else {
        pBlock->unk344 = 0;
    }
    return pBlock;
}
#endif







extern void func_800278F8(Temp2RenderBlock* pBlock, s32 left, s32 top, s32 span,
                          u_long* pOT, s32 bank);

// Projects the eye and at points into the block's two banks: the first row of
// flat quads and the gouraud row are placed at the projected eye height, the
// second flat row at the projected at height. `span` is the distance between
// the two points scaled into 0..0x100. Returns the projected eye y.
s32 GfxProjectQuadBanks(Temp2RenderBlock* pBlock, SVECTOR* pFrom, SVECTOR* pTo,
                  MATRIX* pMatrix, u_long* pOT, s32 band) {
    SVECTOR proj1;
    SVECTOR proj2;
    VECTOR delta;
    SVECTOR work;
    SVECTOR normal;
    s32 angle;
    s16 level;
    s16 y;

    if (pBlock == NULL) {
        return 0;
    }

    delta.vx = pTo->vx - pFrom->vx;
    delta.vy = 0;
    delta.vz = pTo->vz - pFrom->vz;
    VectorNormalS(&delta, &normal);

    // The normal is scaled by how far the eye sits from the plane and added to
    // the point, so the quad row follows the camera.
    work.vx = (normal.vx * pBlock->unk340) / 0x1000 + (u16)pTo->vx;
    work.vy = pBlock->unk33E;
    work.vz = (normal.vz * pBlock->unk340) / 0x1000 + (u16)pTo->vz;

    SetRotMatrix(pMatrix);
    SetTransMatrix(pMatrix);
    gte_ldv0(&work);
    gte_rtps();
    gte_stsxy(&proj1);

    if (pBlock->unk348 != 0) {
        delta.vx = pTo->vx - pFrom->vx;
        delta.vy = pTo->vy - pFrom->vy;
        delta.vz = pTo->vz - pFrom->vz;
        level = (SquareRoot0(delta.vx * delta.vx + delta.vy * delta.vy +
                             delta.vz * delta.vz) -
                 pBlock->unk34A) /
                pBlock->unk348;
        if (level < 0) {
            level = 0;
        }
        if (level > 0x100) {
            level = 0x100;
        }
    } else {
        level = 0;
    }

    angle = pBlock->unk328 * pBlock->unk330 * (ratan2(delta.vx, delta.vz) & 0xFFF);
    func_800278F8(pBlock, angle / 0x1000, proj1.vy, level, pOT, band);

    if (pBlock->unk344 > 0) {
        proj1.vx = proj1.vy - (u16)pBlock->unk32C;
        if (proj1.vx > 0xF0) {
            proj1.vx = 0xF0;
        }
        if (proj1.vx > 0) {
            pBlock->f4[band].y2 = proj1.vx;
            pBlock->f4[band].y3 = proj1.vx;
            addPrim(pOT, &pBlock->f4[band]);
        }

        // The at point is projected a second time, this one scaled by unk346.
        work.vx = ((normal.vx * pBlock->unk340) / 0x1000 * pBlock->unk346) /
                      0x100 +
                  (u16)pTo->vx;
        work.vy = (pBlock->unk33E * pBlock->unk346) / 0x100;
        work.vz = ((normal.vz * pBlock->unk340) / 0x1000 * pBlock->unk346) /
                      0x100 +
                  (u16)pTo->vz;
        gte_ldv0(&work);
        gte_rtps();
        gte_stsxy(&proj2);

        if (proj2.vy - proj1.vy > 0xF0) {
            proj2.vy = proj1.vy + 0xF0;
        }
        if (proj2.vy >= 0) {
            if (proj1.vy < 0xF0) {
                pBlock->g4[band].y0 = proj1.vy;
                pBlock->g4[band].y1 = proj1.vy;
                pBlock->g4[band].y2 = proj2.vy;
                pBlock->g4[band].y3 = proj2.vy;
                addPrim(pOT, &pBlock->g4[band]);
            }
        }
        if (proj2.vy < 0) {
            y = 0;
        } else {
            y = proj2.vy;
        }
        if (y < 0xF0) {
            pBlock->f4[band + 2].y0 = y;
            pBlock->f4[band + 2].y1 = y;
            addPrim(pOT, &pBlock->f4[band + 2]);
        }
    }
    return proj1.vy;
}

// Derivation only, never diffed (no percentage yet); kept so the next worker
// does not have to re-read 274 instructions.
//
// Signature, from its only caller GfxProjectQuadBanks (jal at 0x80027600):
//   (pBlock, s32 a1, s32 a2, s16 a3, u_long* pOT, s32 bank)
// a0 is the 0x34C block func_8002709C allocates; a3 is 0..0x100 from the
// caller's clamp and is the divisor's base everywhere below; arg6 is 0 or 1
// and picks which 0x140-byte half of the block is written. Every division is a
// real div (with the divide-by-zero and INT_MIN override sequences), so all
// divisors are runtime values. Frame 0x50, locals at 0x10 (u16), and y/a2/pOT
// are spilled to 0x18/0x1C/0x20 around the one call.
//
// 1. q  = (pBlock->unk328 << 8) / (a3 + 0x100)
//    h  = (0x140 - q) / 2
//    x  = h + (h * a3) / 0x100
//    d  = (s16)(a1 - x);
//    s3 = d % pBlock->unk328; if (s3 < 0) s3 += pBlock->unk328;
//    unk328 is loaded with lw here and with lhu at the modulo fixup, so the
//    source narrows it on one side. The signed remainder path (mfhi plus the
//    +unk328 fixup) is the same shape the caller spells at 0x80027570.
// 2. y = 0; x0 = 0;
//    if (a2 >= 0 && a2 <= pBlock->unk32C + 0xF0) y = (pBlock->unk32C << 8) / (a3 + 0x100);
//    One pre-test (bltz a2) plus one slt against unk32C+0xF0, and both paths
//    run addu x0,zero,zero, so it is a single if with an else, not two.
// 3. pPrimBase = (u8*)pBlock + (arg6 & 1) * 0x140;   a step of 0x28 * 8
//    if (y <= 0) return;   the test is sll/sra on y, so y is s16.
// 4. hoisted before the loop: u0 = (s16)pBlock->unk334 >> (2 - pBlock->unk338),
//    truncated to u16 in the 0x10(sp) local (sh and lhu of that slot).
// 5. loop for (i = 0; i < 8; i++, pPrim++), exit test slti i,8 with both
//    increments (0x28 each) in the delay slots. Per iteration the vertex
//    stores are sh +0x8, sh +0xA, sb +0xC, sb +0xD, sh +0x10, sh +0x12,
//    sb +0x14, sb +0x15, then the area +0x18/+0x1A/+0x1C/+0x1D and
//    +0x20/+0x22/+0x24/+0x25, with the u16 tpage result at +0x16.
//    So the 0x28-byte record is four vertices of { s16 x; s16 y; u8 u; u8 v }
//    at 0x8/0x10/0x18/0x20 plus a u16 tpage at 0x16 -- not a POLY_FT4; the
//    coordinates are 16-bit, which is why every coordinate store is sh.
//    Vertex u = the masked/wrapped column, v = (u8)pBlock->unk33A plus
//    (u8)pBlock->unk32C for the two lower vertices (both reread per use).
// 6. tpage = GetTPage((s16)pBlock->unk338, 0, ((s16)col / 64) * 64,
//                     ((s16)pBlock->unk336 / 256) * 256);
//    the (v < 0 ? v + 0x3F : v) >> 6 << 6 and (v < 0 ? v + 0xFF : v) >> 8 << 8
//    sequences are signed divide-then-multiply, so write the division out.
//    unk338 is lh (s16) and is used both as the tp argument and as the shift
//    amount of item 4; unk334 is lhu, unk336 is lh.
// 7. AddPrim(pOT, pPrim): the retail lw/lw/and 0xFF000000/and 0xFFFFFF/or/sw
//    pair IS libgs' AddPrim macro, so arg5 is a u_long* OT slot (reloaded from
//    the stack around GetTPage because it is call-clobbered).

// PARKED 87.77% (1084 bytes against retail's 1096; 271 instructions against 274;
// 129 differing lines). Re-measured live this round under the unit's preset
// (XenoGraphicsLibrary, gcc 2.6.0 -O2 -G8); the previous park's 86.25 / 1072 / 268
// / 148 is superseded.
//
// WHAT CLOSED 86.25 -> 87.77 (three instructions, all in the rows diamond): the
// diamond is NEITHER "if/else with both arms assigning rowStart" nor the fully
// hoisted form. Retail's two `move t0,zero` come from writing rowStart ONCE after
// the if/else - jump optimisation duplicates it into both arms (one lands in the j
// delay slot, one after the quotient copy):
//     if (top < 0 || top > pBlock->unk32C + 0xF0) { rows = 0; }
//     else { rows = (pBlock->unk32C << 8) / (span + 0x100); }
//     rowStart = 0;
// Only then does the else arm end in retail's `mflo v0 / nop / move t2,v0 /
// move t0,zero`, the nop being the mips1 mflo hazard. With rowStart = 0 inside
// both arms the scheduler fills that hazard slot with `move t0,zero` and the body
// is one instruction short (270 / 1076, 91.43 by the fuzzy number).
// `u16 rows` (was s32) is the second half: it is what keeps the quotient in $v0 and
// copies it to $t2; with s32 rows cc1 coalesces them into `mflo t2` and retail's
// move disappears. The early return is `if ((s16)rows <= 0)` under either type
// (retail `sll v0,t2,16 / blez`).
//
// MEASURED DEAD THIS ROUND (do not repeat):
//  - yTop = top; placed after the uOffset statement recovers retail's nop after
//    lh v1,820(s1) but puts `move s8,t3` two slots early: 91.25 fuzzy at
//    271 / 1084, 87.77 with the earlier position. The fuzzy percentage is not
//    monotone for a moved instruction; the instruction and byte counts are.
//  - splitting the uOffset shift into two statements (uOffset = x % 64;
//    uOffset <<= 2 - unk338) is 84.17 at the same 271, and the extra `sll 16 /
//    sra 16` before the sllv that retail does not have survives it.
//  - wrapping the three mid stores (v0 / u2 / v1) in `do { } while (0)` is
//    90.98 -> 91.25 at identical 271 / 1084: a scheduling shift only, not taken.
//  - a dead `texColumn = (s16)rowEnd;` before the break test (reusing the dead
//    texColumn pseudo) measures 87.77 -> 91.00 at identical 271 / 1084, and a
//    separate `s16 endRow` local is 87.00 - so it is the allocno REUSE that helps
//    and the body needs one allocno fewer than this source has. Not shippable C.
//  - three permuter runs (4 + 5 + 5 minutes, ~4400 iterations, base 4268 -> 2469
//    on its own scale) found only those two scheduling/allocno shifts and no new
//    instruction. The permuter was never run before this round.
//
// WHAT IS LEFT (3 instructions, all retail copies; every other row matches):
//  - the u/width block: retail computes texColumn first, keeps 0x100 in $v0 and
//    COPIES both results (`move a0,v0` width into $a0, `move a3,v1` u into $a3);
//    this body emits u/width first and leaves width in $a2. That is sched1
//    ordering by insn priority, not statement order (both orders measured
//    byte-identical).
//  - the same copy shape twice more: `move v1,a3` before `addu a0,a0,v1` in the
//    store block, and `move a2,v0` after the height division.
//  - retail's clamp arm ends `srl` where this body ends `sra` (the two agree in
//    the low 16 bits; retail narrowed that intermediate to 16 bits first).
//  - `mfhi a1` here against retail's `mfhi v1` for the col modulo.
//
// STILL TRUE FROM THE EARLIER PARKS: `col = remainder;` belongs AFTER the prim
// store block (moving it back is 75.62); the col fixup must stay the single
// assignment form (if/else is 74.36 and mirrors col/pPrim); the 0x28 record is a
// POLY_FT4 (the store set names its own fields); addPrim's lw/lw/and/or/sw pair is
// libgs' macro; on earlier bodies gcc-2.7.2 is 66.10, 2.7.2-cdk 69.97, -O1 69.11,
// -O3 74.87.
// Round 552 redo lane: un-parked and re-measured live, still 87.77% / 1084
// bytes / 271 insns against retail's 274 / 1096, so the numbers above stand.
//
// NEW THIS ROUND - the copies retail has that this body lacks ARE HImode
// narrowing copies, and declaring the destinations narrow does produce them,
// but every combination measured costs more than the copies pay for:
//  - s16 u, s16 width, s16 height: 85.38% / 1104 bytes / 276 insns. All three
//    missing copies appear here (move a3,v1 for u; move tN,v0 followed by
//    sll 16 / sra 16 for height, exactly retail's shape), but the widening of
//    the narrow locals in the compare path adds shifts retail does not have.
//  - s16 u, s16 width, s32 height: 86.19% / 1092 / 273.
//  - s32 u, s16 width, s32 height: 86.89% / 1080 / 270.
// Order of work for the next attempt: close the uOffset narrowing first (this
// body emits sll 16 / sra 16 on the "% 64" result before the sllv; retail
// narrows nothing and spills a 16-bit local to 0x10(sp)), THEN re-run the type
// table above, because that 2-insn pair is what makes the narrow-type bodies
// net negative.
// PARKED 95.78% / 1092 bytes / 273 insns against retail 1096 / 274 (one insn short).
// 
// WHAT CLOSED 87.77 -> 95.78 this round:
// 1. uOffset pair closed (the old note's order of work): gcc 2.6.0 computes
//    (s16field % 64) in HImode whenever the dividend is the s16 COMPONENT_REF
//    (cc1_probe verified: every cast spelling still pairs). Reading the field
//    into an s32 local first (texColumn = pBlock->unk334; then use texColumn % 64)
//    keeps the % in SImode and drops the sll 16 / sra 16 pair. 92.24.
// 2. u and width as s16 reproduce retail's move a0,v0 (width copy) and
//    move a3,v1 (u copy); height stays s32 (s16 height costs a narrowing pair
//    on rowEnd = rowStart + height, 275 insns one OVER). 92.58 -> 95.25.
// 3. Permuter (4 runs: BETTER x3 base 1901->1679->1355->1123, then NONE):
//    ported rowEnd16 = (s16)rowEnd before the >= 0x140 break test, the
//    v0-store before the u1-store, and the dead-local routing that
//    reproduces BOTH SImode height copies: remainder = ((s16)width << 8) /
//    (span + 0x100); height = remainder; and in the clamp arm
//    remainder = 0x140 - rowStart; height = remainder; -> mflo copy
//    (move a0,a1) and clamp copy both present. 95.78.
// 
// MEASURED DEAD this round (do not repeat): splitting the FIRST modulo
// (remainder = (s16)(left - half) then %= ) is 94.04 and regresses the first
// div's register; splitting the loop modulo (s16)(col + width) is 104-111
// Differing lines vs 105 here at equal-or-worse fuzzy; routing the width clamp
// through quotient (95.72, regresses the first div) or half (byte-identical to
// plain); operand flips col+uOffset / col+width are byte-identical (gcc emits the
// narrow operand first in these HImode-ish adds regardless of source order);
// (uOffset + col) spelling same.
// 
// THE ONE COUNT RESIDUAL (the missing instruction): retail's width-clamp copy
// move a0,v0 after subu v0,v0,s3 at +0x228 - my compile assigns the clamp width
// straight into its SImode home a2 (subu a2,v0,s3) so no copy. Everything else
// at 105 differing lines is register ties: mfhi a1 vs mfhi v1 (first modulo
// remainder pseudo); lh t1,820 vs lh v1,820 (the s32 % temp coalesced with the
// loop's texColumn pseudo - a FRESH s32 local is the untested variant); move
// s8,t3 two slots early (yTop = top, both statement positions measured); addu
// v1,t5,s3 and addu v0,a2,s3 operand orders; store-tail a0/a2/v0 rotation;
// addPrim's lw v0 vs lw v1 and/or rotation.
// 
// Next lever candidates: a fresh s32 local for the % dividend (breaks the t1
// coalesce, but changes the allocno count); the width-clamp copy is the
// same dead-local-routing family but both dead locals are measured.
// Round 613 redo lane: un-parked and re-measured at 95.78% / 1092 bytes / 273 insns
// (retail 1096 / 274), so the parked number stands. Three new shapes measured dead,
// all byte-identical to the park (95.78 / 1092 / 273): a fresh s32 clampWidth local for
// the width clamp (folded by copy propagation), the same as s16 (folded too), and a
// fresh s32 'dividend' local for the first modulo (folded; it does not break the
// mfhi a1 vs mfhi v1 tie either). The one-count residual is unchanged: retail keeps
// width in $a0 (set-hard copy move a0,v0 in the clamp arm, u1/u3 summed in $a0) where
// this body homes it in $a2, and that single home difference produces the missing
// move. Lever lookup (mask/RMW sink, allocator-tie) found no applicable knob.
// Round 643 redo lane. Re-measured live at 95.78% / 1092 bytes / 273 insns (retail 1096 / 274),
// so the park stands. NEW: the count residual is pinned to EXACTLY ONE instruction, the clamp
// arm's width copy move a0,v0 after subu v0,v0,s3. Counting both streams row by row shows there
// is NO compensating extra: mine lacks only that copy, and every other differing row is a
// register/operand tie (width home a2 here vs a0 in retail, mfhi a1 vs mfhi v1, the two
// sll/sra narrowing sites, store-tail rotation).
// MEASURED THIS LANE (do not repeat): making width live into the store block keeps the first
// assignment's copy AND moves width to retail's a0, but loses count - 'width += u; width--;'
// with pPrim->u1 = width / pPrim->u3 = width (identical output from 'width = width + u - 1;' and
// '(width + u) - 1') is 95.67 / 1088 / 272 at 92 differing lines: width is homed in a0 and the sum
// lands in a0, but the clamp copy AND retail's move v1,a3 (the HImode-to-SImode widening of u
// before addu a0,a0,v1) are both absent, so it is two short. Base body kept as the better score.
// Also dead: s32 width 92.38 / 1100 / 275 (the widening pairs the decl buys cost more than the
// copies); declaration order height-before-width byte-identical; '(s16)((u16)unk328 - col)'
// byte-identical. The remaining lever is the same one three lanes have now failed to move: the
// clamp arm's copy is an allocno/coalescing artifact of the HImode truncation, not a spelling.
// Round 664 redo lane: re-measured live at 95.78% / 1092 bytes / 273 insns (retail 1096 / 274);
// the park stands. Two facts this lane added, both closing a route instead of opening one:
// (1) the store-tail rotation is NOT statement order: mapping all eighteen stores of retail's block
// onto the 0x28-byte record (pPrim = s4+0x16, so x0 x1 x2 y2 x3 y3 at +8/+16/+24/+26/+32/+34 and
// y0 y1 at +10/+18, u/v at +12/+13, +20/+21, +28/+29, +36/+37, tpage at +22) gives EXACTLY the park's
// statement order x0 x1 x2 y2 x3 y3 u0 y0 y1 v0 u1 u2 v1 u3 v2 v3, so the rotation comes from width
// being homed in a0 and destroyed by its own addu a0,a0,v1; do not spend a lane reordering stores.
// (2) MEASURED DEAD, do not repeat: the conditional-expression spelling
// 'width = (unk328 < col16 + (s16)width) ? (u16)unk328 - col : width;' is 94.35 / 1100 / 275 insns:
// it wraps the out-of-line arm in a j and pays a DOUBLE copy (subu v0,v0,s3 / move v0,a2 / move a2,v0),
// so the ternary shape makes the HImode store cost two moves where the if-arm ties the subu straight
// into the home and costs none. The missing copy is therefore an if-arm-only tie: this same compiler
// emits it for 'width = 0x100 - u' in the non-clamp arm of this very body (move a2,v0) and folds it
// only in the clamp arm.
// RESIDUAL, one line: the clamp arm's 'move a0,v0' plus width's home a2-vs-a0, which is what rotates
// mfhi a1/v1, the two sll/sra narrowing sites and the store tail behind it. Four lanes, all spelling.
// PARKED 95.78% / 1092 bytes / 273 insns against retail 1096 / 274 (Round 689 lane).
// The parked body below is the ROUND 643 body with ONE change: width is u16, not s16.
// NEW FACT (cc1_probe, tools/scripts/cc1_probe.sh + /tmp/probe278F8.c shape): the clamp arm
//     width = ((s16)height * (span + 0x100)) / 256;
// compiles to bgez / addiu 255 / sra 8 when width is s16 and to bgez / addiu 255 / srl 8
// when width is u16 - retail has srl, so width really is unsigned short. Same score, but the
// srl-versus-sra row now matches and the compare still needs the explicit (s16)width cast
// (retail narrows it with sll 16 / sra 16, i.e. sign-extends it).
// RESIDUAL, unchanged and single-rooted: width is homed in a2 here and in a0 in retail, and that
// one home difference produces the missing instruction and every remaining register tie. Retail:
//     subu v0,v0,s3 / move a0,v0 / sll v0,a0,16      (clamp arm keeps a copy)
// this body:
//     subu a2,v0,s3 / sll v0,a2,16                   (the truncation folds into the home)
// with the non-clamp arm copying into a2 where retail copies into a0, and everything downstream
// (mflo v0 vs mflo a1, addu a0,a0,v1 vs addu v0,v1,a2, store-tail rotation, AddPrim lw v0 vs v1)
// following from it.
// MEASURED DEAD THIS LANE (do not repeat): dead-local routing of the clamp through the already
// declared remainder local (remainder = (u16)unk328 - col; width = remainder;) is folded by copy
// propagation - byte-identical to plain, 95.78 / 1092 / 273. The 'width += u; width--;' store block
// re-measured under u16 width is 95.67 / 1088 / 272: it does move width to retail's a0 (and gives
// srl a0 in the clamp arm) but drops both the clamp copy AND retail's move v1,a3, so it is two
// instructions short. Everything in the earlier notes still stands.
//
// ROUND 727 (this lane) - the clamp arm's TWO-STATEMENT spelling buys retail's width home:
//     width = (u16)pBlock->unk328;
//     width -= col;
// instead of the one-statement `width = (u16)pBlock->unk328 - col;` measures 95.87% / 1092 / 273
// (from 95.78 / 1092 / 273) and drops the differing rows 105 -> 97. width now lives in retail's
// $a0 (the one-statement form homes it in $a2) and the store block's `width + u` sum is retail's
// `move v1,a3` widening plus the sum in $v0 against retail's $a0 - i.e. the whole `home` half of
// the residual above is closed by the split statement. WHAT IS LEFT IS ONE LOAD REGISTER: retail
//     lhu v0,808(s1) / nop / subu v0,v0,s3 / move a0,v0 / sll v0,a0,16
// keeps the field load in its own $v0 and subtracts in place (exactly the shape the non-clamp
// arm's `0x100 - u` gets), while this body folds the load into width's home (lhu a0,808(s1) /
// subu a0,a0,s3) and therefore saves the copy. MEASURED DEAD THIS LANE (do not repeat): a
// `do { } while (0);` between the two statements is byte-identical (95.87 / 1092 / 273 - gcc
// deletes it), and routing the load through the already-declared `remainder`
// (`remainder = (u16)pBlock->unk328; width = remainder - col;`) is 95.74 / 1092 / 273 at 107 rows.
// A separate `u16 limit16` local for the load (`limit16 = (u16)pBlock->unk328; width = limit16 -
// col;`) DOES put the load in its own $v0 - retail's `lhu v0` - but the extra allocno drops width
// straight back to $a2: 95.78 / 1092 / 273 at 108 rows. Adding `width = limit16;` between them to
// force the HI copy is folded by copy propagation (byte-identical to the cell above).
// -dg on the 95.87 body: pseudo 86 = width, 16 refs / 40 insns (4*16/40 = 1.6), 5th in the order,
// `86 in 4` ($a0); height is `87 in 6` ($a2). On the one-statement body width is 12 refs / 39
// insns (0.92), 10th, `86 in 6`. So the remaining lever is one that keeps width's 16 refs AND
// separates the load's HI def from width's home - the two halves cannot be had together in this
// body, since width only outranks height for $a0 while the load's def IS width.
// ROUND 748 lane: re-measured live at 95.87% / 1092 bytes / 273 insns (retail 1096 / 274), 97
// differing rows, so the round 727 body stands. MEASURED DEAD THIS LANE (do not repeat):
// - `quotient = (u16)pBlock->unk328; width = quotient - col;` reusing the dead prologue s32
//   allocno so no new pseudo is born: 95.69 / 1092 / 273 at 113 rows. The load keeps its own
//   register ($v1) but width drops to $a2, so it is the limit16 cell with more ties.
// - a fresh `s32 limit` local (the u16 limit16 cell retyped): 95.78 / 1092 / 273 at 105 rows -
//   byte-for-byte the same shape as limit16, load in its own register, width in $a2.
// - splitting the prologue modulo into its own s32 `texMod` local so it is a separate allocno
//   from the loop's texColumn DOES buy retail's `lh v1,820(s1)` prologue home (the row becomes
//   common context), but the extra allocno re-lays the whole hand-out: 90.04 / 1084 / 271 at
//   131 rows, two instructions short, and the loop's `lhu 820` moves to $a0. So the prologue
//   `lh t1,820` row is NOT a missing-pseudo problem; it is downstream of the same allocation.
// The count residual is unchanged: one missing `move a0,v0` in the clamp arm.
// PARKED 95.87% / 1092 bytes / 273 insns against retail's 1096 / 274 (round 748 lane re-measure; rounding: the round 727 best body, nothing newer).
#ifndef NON_MATCHING
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/temp2_r1", func_800278F8);
#else
void func_800278F8(Temp2RenderBlock* pBlock, s32 left, s32 top, s32 span,
                   u_long* pOT, s32 bank) {
    POLY_FT4* pPrim;
    s32 quotient;
    s32 half;
    s32 remainder;
    s32 col;
    u16 rows;
    s32 rowStart;
    s32 rowEnd;
    s16 u;
    u16 width;
    s32 height;
    s32 texColumn;
    s32 i;
    s32 yTop;
    s32 col16;
    u16 uOffset;
    s16 rowEnd16;

    quotient = (pBlock->unk328 << 8) / (span + 0x100);
    half = (0x140 - quotient) / 2;
    half += (half * span) / 0x100;
    remainder = (s16)(left - half) % pBlock->unk328;
    col = remainder;
    if ((s16)remainder < 0) {
        col = (u16)pBlock->unk328 + remainder;
    }
    if (top < 0 || top > pBlock->unk32C + 0xF0) {
        rows = 0;
    } else {
        rows = (pBlock->unk32C << 8) / (span + 0x100);
    }
    rowStart = 0;
    pPrim = (POLY_FT4*)((u8*)pBlock + (bank & 1) * 0x140);
    if ((s16)rows <= 0) {
        return;
    }
    texColumn = pBlock->unk334;
    uOffset = (texColumn % 64) << (2 - pBlock->unk338);
    yTop = top;
    for (i = 0; i < 8; i++) {
        col16 = (s16)col;
        texColumn = (u16)pBlock->unk334 + (col16 >> (2 - pBlock->unk338));
        u = (col + uOffset) & ((0x100 >> pBlock->unk338) - 1);
        width = 0x100 - u;
        if (pBlock->unk328 < col16 + (s16)width) {
            width = (u16)pBlock->unk328;
            width -= col;
        }
        remainder = ((s16)width << 8) / (span + 0x100);
        height = remainder;
        if ((s16)rowStart + (s16)height >= 0x141) {
            remainder = 0x140 - rowStart;
            height = remainder;
            width = ((s16)height * (span + 0x100)) / 256;
        }
        remainder = (s16)(col + width) % pBlock->unk328;
        rowEnd = rowStart + height;
        pPrim->x0 = rowStart;
        pPrim->x1 = rowEnd;
        pPrim->x2 = rowStart;
        pPrim->y2 = yTop;
        pPrim->x3 = rowEnd;
        pPrim->y3 = yTop;
        pPrim->u0 = u;
        pPrim->y0 = top - rows;
        pPrim->y1 = top - rows;
        pPrim->v0 = pBlock->unk33A;
        pPrim->u1 = width + u - 1;
        pPrim->u2 = u;
        pPrim->v1 = pBlock->unk33A;
        pPrim->u3 = width + u - 1;
        pPrim->v2 = pBlock->unk33A + (u8)pBlock->unk32C;
        pPrim->v3 = pBlock->unk33A + (u8)pBlock->unk32C;
        col = remainder;
        pPrim->tpage = GetTPage(pBlock->unk338, 0,
                                (s16)texColumn / 64 * 64,
                                pBlock->unk336 / 256 * 256);
        addPrim(pOT, pPrim);
        rowEnd16 = (s16)rowEnd;
        if (rowEnd16 >= 0x140) {
            break;
        }
        rowStart = rowEnd;
        pPrim++;
    }
}
#endif




















void HeapFreeIfNotNull(void* pData) {
    if (pData) {
        HeapFree(pData);
    }
}
