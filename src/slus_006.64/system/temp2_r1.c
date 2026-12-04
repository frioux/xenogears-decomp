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

// PARKED 98.46% / 812 bytes / 203 insns against retail's 808 / 202 (round 628 redo lane).
// The old 80.74% note was stale twice over: its preset claim (XenoGraphicsDiv, gcc
// 2.7.2-cdk) is wrong - this unit is XenoGraphicsLibrary, gcc 2.6.0 -O2 -G8 - and the
// body it described is not the body below. Un-parked and re-measured live at 85.92%,
// then these four steps took it to 98.46:
//   1. width/height stores written WIDTH FIRST (unk334 = width; then unk336 =
//     height;) - retail's asm stores 0x336 before 0x334, but this statement order is
//     what gets arg8's spill out of s7 and arg2/arg3 into s7/s8: 88.99 -> 90.34.
//   2. the pBlock->unk330 store is an if/else with the POSITIVE arm first
//     (if (pVec->vz >= 0) unk330 = arg8; else unk330 = -arg8;): 88.99 -> 91.74.
//     The ternary (vz < 0) ? -arg8 : arg8 is 95.61 with s32 arg7, and
//     (vz >= 0) ? arg8 : -arg8 is 98.28 - same arm order, one insn worse.
//   3. the pColors block is if/else with ONE return after it (jump optimisation
//     duplicates the move v0,s4 into both arms, which is retail's two copies);
//     if (pColors == NULL) { unk344 = 0; return pBlock; } instead gives 204 insns
//     and the inverted bnez s2: 86.22 -> 88.99.
//   4. arg7 declared s32 instead of u16: 91.74 -> 98.46. This is the
//     a-qi-parameter-used-after lever - as u16, cc1 copies the param into a fresh
//     frame slot (lhu t0,0xC8(sp) / sh t0,0x78(sp) / lhu t0,0x78(sp)) instead of
//     reading the incoming home, and the frame is 0xB0 against retail's 0xA0 with
//     every save shifted by 0x10. As s32 the copy disappears and every register
//     (s0 height, s1 pVec, s2 pColors, s3 arg11, s4 pBlock, s5 arg12, s6 arg13,
//     s7 arg2, s8 arg3) and the whole frame match retail.
// WHAT IS LEFT (31 differing lines, +4 bytes, +1 insn), three items:
//   - the width reload: retail lhu v1,0x70(sp) (reloads the SImode spill slot with
//     a HImode load) where this body does lw v1,0x70(sp) + nop + sh, which is the
//     one extra instruction. Same story for arg7: retail lhu v1,0xB8(sp), this body
//     lw v1,0xB8(sp) - that one is neutral in count and comes from the s32 width.
//     Tried dead: pBlock->unk334 = (u16)width; (byte-identical).
//   - the 0x336/0x334 store order in the emitted code (mine 0x334 first).
//   - the FT4 loop counter takes s1 here, s3 in retail (s3's arg11 is dead by then
//     in both).
// MEASURED DEAD this round (do not repeat): 4 statement orders of the
// width/height/arg7/%256 group (0x336 first 90.37, %256 before the arg7 store 89.95
// at 804 bytes, arg7 first 91.04); s32 offset local around the 0x330 ternary 88.99;
// volatile u16 arg7 84.67 (the permuter's own best candidate); moving the unk340
// store after the arg11..13 stores 86.92; arg7 s16/u16 with the positive-first if/else
// 90.34 (128 differing lines - back to the param copy).
// Permuter: one 4-minute run on the 88.99 body, 1140 iterations, base 1573 -> 720,
// winner is the volatile edit above, so nothing shippable. NOT yet run on this 98.46
// body.
// Next candidate: get the width/arg7 reloads to HImode without reintroducing the
// param copy - i.e. a spelling where the spilled value is HImode at the reload.
// PARKED 98.46% / 812 bytes / 203 insns against retail 808 / 202 (round 631 lane, re-measured
// live - not a stale number). Body below is the round-628 98.46 body. Unit preset is
// XenoGraphicsLibrary = gcc 2.6.0 -O2 -G8.
// THREE RESIDUALS. (1) the width reload: retail `lhu v1,0x70(sp)` where this body emits
// `lw v1,0x70(sp)` + load-delay `nop` + `sh` - that nop is the one extra instruction and the
// +4 bytes. (2) the emitted 0x334/0x336 store order (retail stores 0x336 first). (3) the
// FT4 loop counter takes s1 here, s3 in retail (arg11 in s3 is dead by then in both).
// THE RELOAD IS A reg_equiv_mem QUESTION, measured this round: cc1 2.6.0 emits `lhu` from
// that slot only for a USER VARIABLE in memory, never for a global-alloc spill. Proofs:
// `u16 width` parameter does give `lhu v1,0x70(sp)` but the value is first copied into a
// fresh HImode slot (`sh a0,0x70(sp)`) and all nine stack args are then hoisted into
// callee-saved registers - frame 0xC0, 208 insns, 88.21%; `*(u16 *)&width` also gives the
// `lhu` but the frame becomes 0x98 and the whole hand-out moves (about 88 differing lines).
// Retail has frame 0xA0 with a pure `sw a0,0x70(sp)` spill read as HImode, so its source
// kept width in stack memory in a way no plain `pBlock->unk334 = width;` reaches.
// MEASURED DEAD this round, do not repeat: 0x336-before-0x334 store order 97.13% at the
// same 812 bytes (the two `sh` then match retail but the `lw` + nop remain); `(u16)width`
// cast byte-identical 98.46; unk334 declared u16 instead of s16 byte-identical 98.46.
// PRESETS, do not re-screen: 2.7.2 -O2 -G8 99.01 but GfxProjectQuadBanks falls to 94.61 so
// this is not a 2.7.2 unit; 2.7.2-cdk 91.17; 2.6.0 -G0 98.46; 2.6.0 -O3 98.46.
// Permuter: the one 4-minute run was on the older 88.99 body (1140 iterations, only a
// volatile edit, not shippable). None on this 98.46 body, it is below the 99% bar.
// PARKED 98.46% / 812 bytes / 203 insns against retail 808 / 202 (round 640, re-measured live twice).
// Unit preset XenoGraphicsLibrary = gcc-2.6.0-psx -O2 -G8, --expand-div.
// THE RESIDUAL IS A 2.6.0-vs-2.7.2 RELOAD MODE, not a spelling. Retail spells the two narrow stores
// `lhu v1,0x70(sp)` (width) and `lhu v1,0xB8(sp)` (arg7); 2.6.0 emits `lw` for BOTH, and the width
// `lw`+`sh` pair then needs a load-delay `nop` (the +1 insn / +4 bytes). Measured this round: the SAME
// body under gcc-2.7.2-psx gives the lhu pair AND retail frame 160 / 202 insns / 808 bytes exactly - the
// residual moves to three `lhu v0,0(s1)` pVec->vx/vy/vz loads that 2.7.2 spells `lw` (2.6.0 gets those
// right) plus the FT4 loop counter (s1 here, s3 retail), i.e. objdiff 99.01%. So neither compiler is
// wrong per se: the split lead, if wanted, is to move this stub to a 2.7.2 range (GfxProjectQuadBanks
// must stay 2.6.0 - it is 94.61 under 2.7.2) and then chase the three pVec loads plus the counter.
// MEASURED DEAD this round (one full diff run each, do not repeat): statement orders H,W,A,M (the
// emitted 0x336-before-0x334 order) 97.13 / 812 - the two `sh` then match but the `lw`+nop stay;
// M,W,H,A (%256 first) 95.20 / 808 - the load delay slot IS filled and the count is retail's, but
// height moves to s3 and the whole hand-out shifts; W,A,H,M 97.76 / 812; H,A,W,M 97.12 / 812;
// arg7 declared u16 90.34 / 816 / 204 (the param copy the older note describes, frame 0xC0).
// Still open: the `move v0,s0` that starts height % 256 sits two slots earlier in retail.
// NOT run: the permuter (below the 99% bar this lane sets).
/*
void* func_8002709C(s32 width, s32 height, s32 arg2, s32 arg3, s32 clutX,
                    s32 clutY, s32 arg7, s32 arg8, VECTOR* pVec, u8* pColors,
                    u16 arg11, u16 arg12, u16 arg13) {
    DRAWENV env;
    Temp2RenderBlock* pBlock;
    s32 i;
    s32 j;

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
    pBlock->unk338 = arg7;
    pBlock->unk33A = height % 256;
    for (i = 0; i < 16; i++) {
        SetPolyFT4(&pBlock->ft4[i]);
        SetShadeTex(&pBlock->ft4[i], 1);
        pBlock->ft4[i].clut = GetClut(clutX, clutY);
    }
    if (pColors != NULL) {
        pBlock->unk344 = 1;
        for (j = 0; j < 2; j++) {
            SetPolyF4(&pBlock->f4[j]);
            pBlock->f4[j].r0 = pColors[0];
            pBlock->f4[j].g0 = pColors[1];
            pBlock->f4[j].b0 = pColors[2];
            pBlock->f4[j].x0 = 0;
            pBlock->f4[j].y0 = 0;
            pBlock->f4[j].x1 = 0x140;
            pBlock->f4[j].y1 = 0;
            pBlock->f4[j].x2 = 0;
            pBlock->f4[j].x3 = 0x140;
        }
        pColors += 4;
        for (j = 0; j < 2; j++) {
            pBlock->g4[j].r0 = pColors[0];
            pBlock->g4[j].g0 = pColors[1];
            pBlock->g4[j].b0 = pColors[2];
            pBlock->g4[j].r1 = pColors[0];
            pBlock->g4[j].g1 = pColors[1];
            pBlock->g4[j].b1 = pColors[2];
            pColors += 4;
            pBlock->g4[j].r2 = pColors[0];
            pBlock->g4[j].g2 = pColors[1];
            pBlock->g4[j].b2 = pColors[2];
            pBlock->g4[j].r3 = pColors[0];
            pBlock->g4[j].g3 = pColors[1];
            pBlock->g4[j].b3 = pColors[2];
            pColors -= 4;
            SetPolyG4(&pBlock->g4[j]);
            pBlock->g4[j].x0 = 0;
            pBlock->g4[j].x1 = 0x140;
            pBlock->g4[j].x2 = 0;
            pBlock->g4[j].x3 = 0x140;
        }
        pColors += 4;
        for (j = 2; j < 4; j++) {
            SetPolyF4(&pBlock->f4[j]);
            pBlock->f4[j].r0 = pColors[0];
            pBlock->f4[j].g0 = pColors[1];
            pBlock->f4[j].b0 = pColors[2];
            pBlock->f4[j].x0 = 0;
            pBlock->f4[j].x1 = 0x140;
            pBlock->f4[j].x2 = 0;
            pBlock->f4[j].y2 = 0xF0;
            pBlock->f4[j].x3 = 0x140;
            pBlock->f4[j].y3 = 0xF0;
        }
    } else {
        pBlock->unk344 = 0;
    }
    return pBlock;
}*/
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/temp2_r1", func_8002709C);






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
/*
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
    s16 width;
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
            width = (u16)pBlock->unk328 - col;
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
}*/
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/temp2_r1", func_800278F8);















void HeapFreeIfNotNull(void* pData) {
    if (pData) {
        HeapFree(pData);
    }
}
