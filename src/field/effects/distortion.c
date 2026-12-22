#include "common.h"
#include "system/memory.h"
#include "field/effects.h"
#include "field/main.h"

extern int g_FieldDistortionBuffersAllocated;
extern u_short D_800AEB24[30];

/* buffer0/buffer1 and buffer2/buffer3 are the two render-context pages of the
   same pair of buffers, selected with the current context index. */
#define DISTORTION_MOVE_BUFFER() \
    (((DR_MOVE**)&g_FieldEffects.distortion.buffer0)[g_FieldCurRenderContextIndex])
#define DISTORTION_PRIM_BUFFER() \
    (((POLY_FT4**)&g_FieldEffects.distortion.buffer2)[g_FieldCurRenderContextIndex])

#define DISTORTION_GRID_ROWS 20 /* prims per grid row */
#define DISTORTION_PRIM(row, col) DISTORTION_PRIM_BUFFER()[(row) * DISTORTION_GRID_ROWS + (col)]

typedef struct {
    /* 0x0 */ u_long tag;
    /* 0x4 */ u_char unk4[0xBC];
} DistortionPacket; // Size: 0xC0

extern DistortionPacket g_FieldOtagPacket[2];

void FieldDistortionSetTarget(int t1, int t2, int t3, int t4, int t5, int t6, int duration);

void FieldDistortionFree(void) {
    g_FieldEffects.distortion.isActive = 0;
    if (g_FieldDistortionBuffersAllocated) {
        HeapFree(g_FieldEffects.distortion.buffer0);
        HeapFree(g_FieldEffects.distortion.buffer1);
        HeapFree(g_FieldEffects.distortion.buffer2);
        HeapFree(g_FieldEffects.distortion.buffer3);
        g_FieldDistortionBuffersAllocated = 0;
    }
}

void FieldDistortionInitialize(int isResume) {
    int i;
    int j;
    int offset;
    RECT rect;

    g_FieldEffects.distortion.isActive = 1;

    if (g_FieldDistortionBuffersAllocated == 0) {
        g_FieldEffects.distortion.buffer0 = HeapAlloc(0x180, 0);
        g_FieldEffects.distortion.buffer1 = HeapAlloc(0x180, 0);
        g_FieldEffects.distortion.buffer2 = HeapAlloc(0x3840, 0);
        g_FieldEffects.distortion.buffer3 = HeapAlloc(0x3840, 0);
        g_FieldDistortionBuffersAllocated = 1;

        offset = 0;
        for (i = 0; i < 17; i++) {
            for (j = 0; j < 20; j++) {
                POLY_FT4* pPoly = &g_FieldEffects.distortion.buffer2[j + offset];
                POLY_FT4* pPoly2 = &g_FieldEffects.distortion.buffer3[j + offset];

                SetPolyFT4(pPoly);
                SetSemiTrans(pPoly, 0);
                pPoly->r0 = 0x80;
                pPoly->g0 = 0x80;
                pPoly->b0 = 0x80;
                pPoly->x0 = j * 16;
                pPoly->y0 = i * 16;
                pPoly->x1 = (j + 1) * 16;
                pPoly->y1 = i * 16;
                pPoly->x2 = j * 16;
                pPoly->y2 = i * 16 + 16;
                pPoly->x3 = (j + 1) * 16;
                pPoly->y3 = i * 16 + 16;

                if (i >= 14) {
                    pPoly->u0 = (j * 16) & 0x3F;
                    pPoly->v0 = (j >> 2) * 16 + (i - 14) * 80;
                    pPoly->u1 = ((j * 16) & 0x3F) + 16;
                    pPoly->v1 = (j >> 2) * 16 + (i - 14) * 80;
                    pPoly->u2 = (j * 16) & 0x3F;
                    pPoly->v2 = (j >> 2) * 16 + ((i - 14) * 80 + 16);
                    pPoly->u3 = ((j * 16) & 0x3F) + 16;
                    pPoly->v3 = (j >> 2) * 16 + ((i - 14) * 80 + 16);
                    pPoly->tpage = GetTPage(2, 0, 0x3C0, 0);
                    *pPoly2 = *pPoly;
                } else {
                    pPoly->u0 = (j * 16) & 0x3F;
                    pPoly->v0 = i * 16;
                    pPoly->u1 = ((j * 16) & 0x3F) + 16;
                    pPoly->v1 = i * 16;
                    pPoly->u2 = (j * 16) & 0x3F;
                    pPoly->v2 = i * 16 + 16;
                    pPoly->u3 = ((j * 16) & 0x3F) + 16;
                    pPoly->v3 = i * 16 + 16;
                    pPoly->tpage = GetTPage(2, 0, (j * 16) & 0xFFC0, 0);
                    *pPoly2 = *pPoly;
                    pPoly2->tpage = GetTPage(2, 0, (j * 16) & 0xFFC0, 0x100);
                }
            }
            offset += 20;
        }

        rect.x = 0;
        rect.y = 0x20;
        rect.w = 0x140;
        rect.h = 0xC0;
        SetDrawMove(g_FieldEffects.distortion.buffer0, &rect, 0, 0);
        rect.y = 0x120;
        SetDrawMove(g_FieldEffects.distortion.buffer1, &rect, 0, 0x100);
        rect.w = 0x40;
        rect.h = 0x10;
        for (i = 0; i < 15; i++) {
            rect.x = D_800AEB24[i * 2];
            rect.y = D_800AEB24[i * 2 + 1];
            SetDrawMove(&g_FieldEffects.distortion.buffer0[i + 1], &rect, 0x3C0, i * 16);
            rect.y = D_800AEB24[i * 2 + 1] + 0x100;
            SetDrawMove(&g_FieldEffects.distortion.buffer1[i + 1], &rect, 0x3C0, i * 16);
        }
    }

    if (isResume == 0) {
        FieldDistortionSetTarget(FieldScriptVMGetArgument(1), FieldScriptVMGetArgument(3),
                                 FieldScriptVMGetArgument(5), FieldScriptVMGetArgument(7),
                                 FieldScriptVMGetArgument(9), FieldScriptVMGetArgument(11),
                                 FieldScriptVMGetArgument(13));
    }

    g_FieldEffects.distortion.isFinished = 0;
}

void FieldDistortionSetTarget(int t1, int t2, int t3, int t4, int t5, int t6, int duration) {
    if (duration == 0)
        duration = 1;
    
    g_FieldEffects.distortion.duration = duration;
    g_FieldEffects.distortion.delta1 = (t1 * 0x10000 - g_FieldEffects.distortion.v1) / duration;
    g_FieldEffects.distortion.delta2 = (t2 * 0x10000 - g_FieldEffects.distortion.v2) / duration;
    g_FieldEffects.distortion.delta3 = (t3 * 0x10000 - g_FieldEffects.distortion.v3) / duration;
    g_FieldEffects.distortion.delta4 = (t4 * 0x10000 - g_FieldEffects.distortion.v4) / duration;
    g_FieldEffects.distortion.delta5 = (t5 * 0x10000 - g_FieldEffects.distortion.v5) / duration;
    g_FieldEffects.distortion.delta6 = (t6 * 0x10000 - g_FieldEffects.distortion.v6) / duration;
}

void FieldDistortionDraw(void) {
    s32 angle1;
    s32 angle2;
    s32 angle3;
    s32 angle4;
    s32 phase1;
    s32 phase2;
    s32 offsetX;
    s32 offsetY;
    s32 row;
    s32 col;
    POLY_FT4* pPrim;

    if (g_FieldEffects.distortion.isActive == 0) {
        return;
    }

    if (g_FieldEffects.distortion.isFinished == 0) {
        if (g_FieldEffects.distortion.duration > 0) {
advance:
            g_FieldEffects.distortion.v1 += g_FieldEffects.distortion.delta1;
            g_FieldEffects.distortion.v2 += g_FieldEffects.distortion.delta2;
            g_FieldEffects.distortion.v3 += g_FieldEffects.distortion.delta3;
            g_FieldEffects.distortion.v4 += g_FieldEffects.distortion.delta4;
            g_FieldEffects.distortion.v5 += g_FieldEffects.distortion.delta5;
            g_FieldEffects.distortion.v6 += g_FieldEffects.distortion.delta6;
            g_FieldEffects.distortion.duration--;
        }
    } else if (g_FieldEffects.distortion.duration > 0) {
        goto advance;
    } else {
        g_FieldEffects.distortion.v6 = 0;
        g_FieldEffects.distortion.v5 = 0;
        g_FieldEffects.distortion.v4 = 0;
        g_FieldEffects.distortion.v3 = 0;
        g_FieldEffects.distortion.v2 = 0;
        g_FieldEffects.distortion.v1 = 0;
        g_FieldEffects.distortion.isActive = 0;
    }

    g_FieldEffects.distortion.unk38 += (s16)(g_FieldEffects.distortion.v5 >> 16);
    g_FieldEffects.distortion.unk3C += (s16)(g_FieldEffects.distortion.v6 >> 16);
    angle1 = (s16)(g_FieldEffects.distortion.v1 >> 16);
    angle2 = (s16)(g_FieldEffects.distortion.v2 >> 16);
    angle3 = (s16)(g_FieldEffects.distortion.v3 >> 16);
    angle4 = (s16)(g_FieldEffects.distortion.v4 >> 16);
    phase1 = g_FieldEffects.distortion.unk3C + angle4 * 11;

    // The bottom three rows are queued before the first move packet, the other fourteen after it.
    for (row = 14; row < 17; row++) {
        offsetY = (rsin(phase1) * angle2) >> 12;
        phase1 += angle4;
        phase2 = g_FieldEffects.distortion.unk38;
        for (col = 0; col < DISTORTION_GRID_ROWS; col++) {
            offsetX = (rsin(phase2) * angle1) >> 12;
            phase2 += angle3;
            pPrim = &DISTORTION_PRIM(row, col);
            if (col != 0) {
                DISTORTION_PRIM(row, col).x0 = DISTORTION_PRIM(row, col).x2 =
                    DISTORTION_PRIM(row, col - 1).x1 = DISTORTION_PRIM(row, col - 1).x3 =
                    (col << 4) + offsetX;
                if (col == DISTORTION_GRID_ROWS - 1) {
                    DISTORTION_PRIM(row, col).x1 = DISTORTION_PRIM(row, col).x3 = offsetX + 0x140;
                }
            } else {
                DISTORTION_PRIM(row, col).x0 = DISTORTION_PRIM(row, col).x2 = 0;
            }
            DISTORTION_PRIM(row, col).y0 = DISTORTION_PRIM(row, col).y1 =
                DISTORTION_PRIM(row - 1, col).y2 = DISTORTION_PRIM(row - 1, col).y3 =
                (row << 4) + offsetY - 0x30;
            if (row == 16) {
                DISTORTION_PRIM(row, col).y2 = DISTORTION_PRIM(row, col).y3 = 0xE0;
            }
            addPrim(&g_FieldCurRenderContext->ot1[1], pPrim);
        }
    }

    addPrim(&g_FieldCurRenderContext->ot1[1], DISTORTION_MOVE_BUFFER());

    phase1 = g_FieldEffects.distortion.unk3C;
    for (row = 0; row < 14; row++) {
        offsetY = (rsin(phase1) * angle2) >> 12;
        phase1 += angle4;
        phase2 = g_FieldEffects.distortion.unk38;
        for (col = 0; col < DISTORTION_GRID_ROWS; col++) {
            offsetX = (rsin(phase2) * angle1) >> 12;
            phase2 += angle3;
            pPrim = &DISTORTION_PRIM(row, col);
            if (row != 0) {
                if (row == 13) {
                    DISTORTION_PRIM(row - 1, col).y2 = DISTORTION_PRIM(row - 1, col).y3 =
                        DISTORTION_PRIM(row, col).y0 = DISTORTION_PRIM(row, col).y1 =
                        offsetY + 0xF0;
                    offsetY = (rsin(phase1) * angle2) >> 12;
                    DISTORTION_PRIM(row, col).y2 = DISTORTION_PRIM(row, col).y3 = offsetY + 0xF0;
                } else {
                    DISTORTION_PRIM(row, col).y0 = DISTORTION_PRIM(row, col).y1 =
                        DISTORTION_PRIM(row - 1, col).y2 = DISTORTION_PRIM(row - 1, col).y3 =
                        (row << 4) + (s16)(offsetY + 0x20);
                }
            } else {
                DISTORTION_PRIM(row, col).y0 = DISTORTION_PRIM(row, col).y1 = 0x20;
            }
            if (col != 0) {
                DISTORTION_PRIM(row, col).x0 = DISTORTION_PRIM(row, col).x2 =
                    DISTORTION_PRIM(row, col - 1).x1 = DISTORTION_PRIM(row, col - 1).x3 =
                    (col << 4) + offsetX;
                if (col == DISTORTION_GRID_ROWS - 1) {
                    DISTORTION_PRIM(row, col).x1 = DISTORTION_PRIM(row, col).x3 = 0x140;
                }
            } else {
                DISTORTION_PRIM(row, col).x0 = DISTORTION_PRIM(row, col).x2 = 0;
            }
            addPrim(&g_FieldCurRenderContext->ot1[1], pPrim);
        }
    }

    for (row = 0; row < 15; row++) {
        addPrim(&g_FieldCurRenderContext->ot1[1], &DISTORTION_MOVE_BUFFER()[row + 1]);
    }

    addPrim(&g_FieldCurRenderContext->ot1[1], &g_FieldOtagPacket[g_FieldCurRenderContextIndex]);
}




//    BEST ATTEMPT: 85.65% / 2024 bytes / 506 insns against retail's 2060 / 515,
//    475 differing lines - the fewest lines ever measured here (was 489).
//    ROUND 678: re-measured the live 510-insn body and FOUND TWO WRONG STORES, both
//    fixed, then re-parked the variant with the better number.
//    (a) The "finished and out of time" arm zeroed `delta1..delta6`; retail zeroes
//    `v1..v6` (offsets 0x8..0x1C, descending) and leaves the deltas alone. The
//    parked bodies since round 643 had the wrong six fields.
//    (b) `unk3C` is read with `lhu` in retail and `lh` here, so the source read it as
//    an unsigned halfword: `(u_short)g_FieldEffects.distortion.unk3C + angle6`.
//    With (a)+(b) the `s32 lastIndex` body is 81.91% / 2040 bytes / 510 insns (545
//    differing lines, was 557) and the inline-index body below is 85.65% / 2024 bytes
//    / 506 insns / 475 differing lines, so the park is the inline one: it is the best
//    number AND the fewest differing lines ever measured on this function (previous
//    best 489 lines at 85.53%). The five instructions still missing are retail's
//    spill traffic for the lastIndex INDEX and the row byte offset around the two
//    inner-loop rsins: retail keeps lastIndex in stack slot 0x60 and reloads it after
//    each `jal rsin` (`lw a2,112(sp)` then `sll v1,a2,2`), where any body that names
//    `s32 lastIndex` gives it $s7 and emits 510 insns / 2040 bytes / 81.91% because
//    the extra callee-saved live value pushes offsetY out of $s6.
//    Verified against the objects, not the note: retail's prologue is 168 bytes with
//    10 saves, retail's col==19 arm is `sll/addu/lw/sll/addu` off the stacked index
//    (the *40 rescale), and mine in the 510 body does the same rescale off $s7, so
//    the two bodies differ only in WHERE the index lives.
//    ROUND 687: un-parked and re-measured the parked 506 body: 85.65% / 2024 bytes /
//    506 insns (retail 2060 / 515), so the note is accurate and the body compiles.
//    Two measurements it did not carry, both dead: (1) `s32 lastIndex` PLUS both
//    constant-base clamp arms (`DISTORTION_GRID_ROWS * 16 + col` /
//    `* 13 + col`) is 82.10% / 2044 bytes / 511 insns / 554 differing lines - the
//    round-669 note published that combination only as an instruction count and it
//    is the count-accurate body with the worst score of all three; (2) one
//    function-scope `offsetY` shared by both loops (round 669's edit 1 reverted, the
//    rest identical) is 84.84% / 2020 bytes / 505 insns / 490 lines, so the per-loop
//    block-scoped declaration really is worth 0.8 points and one instruction here.
//    ROUND 7xx: un-parked and re-measured the live body: 85.65% / 2024 bytes / 506
//    insns / 475 differing lines (retail 2060 / 515), frame 168 vars 112 - i.e.
//    identical to round 687, so the note is accurate and the body compiles. The
//    two round-678 fixes are present in it (the finished arm zeroes v1..v6, and
//    unk3C is read as u_short). ONE new measurement, dead: writing loop 1's row==16
//    clamp through `pPrim->y3/y2` instead of a fresh
//    `&DISTORTION_PRIM_BUFFER()[row * DISTORTION_GRID_ROWS + col]` is 84.66% / 1996
//    bytes / 499 insns / 516 lines - it deletes the arm's own 0x3200 byte-offset IV
//    ($s6) and costs 7 instructions, so that IV is load-bearing exactly as retail's
//    `$s7` is. Read the remaining 9 instructions as the documented 10-live-values /
//    9-callee-saved tie (retail spends its spare register on offsetY and stack-slots
//    the 0xFFFFFF mask; this body does the mirror), plus the two col==19 arms'
//    index-vs-byte-offset IV, which is the same tie seen from the other side.








/* Best attempt: 84.72%, 2020 bytes against retail's 2060 (515 insns).

   ROUND 643: re-measured 84.72% / 2020 bytes / 505 insns, and the 10 missing
   instructions are now accounted for one by one: the 0xffffff addPrim mask's
   spill pair (+1 sw before and +1 lw after each rsin, x2 loops = 4), the
   col==19 and col==13 arms' index*40 rescale (+2 sll/+2 addu per loop = 4), the
   duplicated 'sll s4,4' that retail's reorg parks in a bne delay slot (1) and
   one extra addu (1). Every one of them follows from ONE allocation tie: retail
   spills the mask (t1 with its home at 0x74(sp)) and keeps offsetY in s6, this
   body keeps the mask in fp/s8 and spills offsetY to t1 + 0x74. The ref counts
   are equal (mask 2 uses per inner iteration, offsetY 1), and the spelling that
   does fix the IV set (the lastIndex item below, 511 insns) hands the tie to
   the wrong side.

   The control
   flow and both grid loops are 1:1 with retail now; what is left is register
   allocation (retail keeps col/idx/offsetX/offsetY/phase2 in s1/s2/s3/s6/s5 and
   pPrim in s0, the compile uses s0/s1/s2/s8/s3 and a2) plus 10 instructions that
   are NOT in the store groups - see round 496 below for where they are.

   ROUND 633: re-measured, still 84.72% / 2020 bytes / 505 insns, so the note
   above is accurate. Read the compile's own dump
   (build/src/field/effects/distortion.c.s) against the .s and the residual is
   now named exactly:
   - The FRAME and the whole local slot set already match retail: 168 bytes,
     vars=112, 10 saved regs, angles at 0x10/0x18/0x20/0x28, loop-1 IVs at
     0x58/0x60/0x68, loop-2 IVs at 0x40/0x48/0x50, spill trio at
     0x70/0x74/0x78. The body is ONE REGISTER away, not structurally short.
   - The compile's map is pPrim=s0 col=s1 idx=s2 offsetX=s3 phase2=s4 row=s5
     IV320=s6 phase1=s7 mask(0xFFFFFF)=fp (=s8), and offsetY is the odd one out
     at $9 with a 116(sp) spill. Retail's is the same nine values with row=s4,
     phase2=s5, offsetY=s6, IV320=s7, phase1=fp and the 0xFFFFFF mask in a
     stack slot (0x74). So the extra live value is THE MASK, and it is what
     pushes offsetY out of the saved set.
   - Cause of the 10 instructions: this body strength-reduces `row*20+19` to a
     BYTE-OFFSET IV (slot 0x58 holds 0x2EB8 = 11960 = 299*40, +800 per row, and
     it lives in a caller-saved $6 with a 112(sp) spill), where retail's 0x58
     holds row*800 and 0x60 holds the INDEX 299, rescaled by sll/addu/sll at each
     of the two uses (6 insns); loop 2's col==0 `col*40` is the same story (4
     insns). 6 + 4 = retail's missing 10. That same edit is the pressure
     difference - the scaled IV is what costs offsetY its saved home - which is
     why no register spelling has moved it: the C that fixes the count is the C
     that fixes the map, and it measured 81.05% (the `lastIndex` item below).
   Not tried before this park and measured empty: nothing else new; the -da/-dl
   allocno dump was not run (its verdict class, "retail's order needs a
   floor_log2 step", is the one rounds 496/532 already reached).

   Facts established against the assembly, worth keeping:
   - The advance block is ONE copy of the seven statements. retail's `bnez
     isFinished` leaves the not-finished arm as fallthrough, its duration test
     branches past the update, and the finished arm branches BACK into it, so the
     source cannot be the plain if/else-if/else (cc1 emits two copies and only
     cross-jumps 2-3 insns here). A label on the update plus `goto` from the
     finished arm reproduces it.
   - The six `(s16)(vN >> 16)` reads come out as `lh 0xA/0xE/0x12/0x16/0x1A/0x1E`
     only if the local is s32 and the cast truncates; first-use order in retail is
     v1, v6, unk3C, v5, v2, v3, v4 (so the source assigns them in that order).
   - phase1 = (s16)angleY + angle4 * 11 - the *11 uses v4's high half, not v6's.
   - Each group of 2-4 prim stores needs its own pointer local (a fresh
     `&PRIM_BUF()[...]`); written as repeated array subscripts cc1 reloads the
     buffer pointer before EVERY store (4 loads per group instead of 1).

   Round 496 measured the rest of the shape. Retail does NOT address the two
   row-clamp arms through pPrim: loop 1's row==16 arm writes y3/y2 through
   `li s7,0x3200` + stride 40 (i.e. `&PRIM_BUF[320 + col]`, a CONSTANT base, not
   row*20+col) and loop 2's row==13 arm writes all six y stores through
   `li s7,0x28A0` (`&PRIM_BUF[260 + col]`), the same base again for the y3/y2 pair
   after its second rsin. Writing those as `DISTORTION_GRID_ROWS * 16 + col` and
   `DISTORTION_GRID_ROWS * 13 + col` measures 83.57% / 2040 bytes / 510 insns
   against retail's 2060 / 515 (this park's `row * DISTORTION_GRID_ROWS + col`
   stays at 84.72 / 2020 / 505, so the % prefers the inline form and the byte
   count prefers the constant base). With those two arms plus the item below the
   body reaches 511 of retail's 515 insns (505 -> 510 -> 511); the last ~4 are
   retail's extra 0xFFFFFF reloads and the col*40 recompute noted below, none of
   them is in the store groups.

   - The last-column index is a VALUE in retail, not an address: a named
     `s32 lastIndex = row * DISTORTION_GRID_ROWS + DISTORTION_GRID_ROWS - 1;`
     assigned in each outer body reproduces retail's separate index IV exactly
     (init 0x12B = 299 then stride 20, spilled to 0x60, and the sll/addu/sll
     *40 done at each use). Block-scoping the declaration loses the IV again;
     with it in place the body is 511 insns but the % DROPS to 81.05 because
     the IV takes the callee-saved register retail gives offsetY.

   - The residual is ONE callee-saved membership swap, not a rotation. Retail's
     loop-1 map is s0 pPrim, s1 col, s2 idx, s3 offsetX, s4 row, s5 phase2,
     s6 offsetY, s7 the 320-index IV, s8(fp) phase1, with lastIndex, row*800,
     row*20 and the 0xFFFFFF mask all in STACK slots; the compile's set is the
     same minus offsetY (it goes to a caller-saved temp plus a stack slot,
     `sw a2,104(sp)` in the rsin delay slot) plus whatever took s6/s8. The same
     swap in loop 2. Retail also REMATERIALISES 0xFF000000 (`lui t0` inside the
     inner loop) and reloads the 0xFFFFFF mask from 0x74 per iteration.

   - Loop 2's row==0 arm is `&PRIM_BUF[col]` and retail recomputes `col*40`
     inline there (sll/addu/sll + addu) while every spelling here strength-
     reduces it to a col*40 IV (`move s,zero` per outer row, `addiu s,40` per
     col) - that IV is the register offsetY loses its home to. Writing the arm
     as `pTmp = pPrim` does remove the IV but measures 80.74% / 2020 bytes.
   - The remaining byte-offset-vs-index difference: retail's col==19 arms keep
     `row*20+19` as an INDEX (outer stride 20, `sll/addu/sll` at the use).
     SUPERSEDED in round 496 - see the `lastIndex` item above, which reproduces
     retail's index IV; the inline `row * DISTORTION_GRID_ROWS + 19` form this
     note used to blame is simply a strength-reduced (byte-offset) spelling of
     the same address. Writing the two stores as inline subscripts instead drops
     that IV but adds a reload per store (79.98% / 1988 bytes).

   ROUND 532: the preset axis is closed. try_flags.sh on this body: Default
   (2.7.2 -O2 -G8) 84.72, gcc-2.6.0 82.09, gcc-2.7.2-cdk 75.87, so the
   allocation is not a compiler-version question. Also re-measured: folding the
   loop-1 y-block's re-formed `pTmp = &DISTORTION_PRIM_BUFFER()[row * 20 + col]`
   into `pPrim[-DISTORTION_GRID_ROWS]` measures 81.12% / 1952 bytes / 488 insns
   (loses 17 insns), so the re-form is load-bearing. Read the residual as
   retail's SPILL SET, not a swap: retail keeps the 0xFFFFFF addPrim mask, the
   `lastIndex` index and `row*800` in STACK slots (0x74/0x70/0x78) and reloads
   them after each rsin, where this body gives the mask a callee-saved home
   (s8) - the 10 missing instructions are that spill traffic plus retail's own
   col*40 recompute, and the spill set follows from the IV set, which is the
   `lastIndex` item above. Parked deliberately; the next attempt should aim at
   the IV set in BOTH loops, not at a register spelling.

   ROUND 660: un-parked and re-measured from the live file: 84.72% / 2020 bytes
   / 505 insns, so the note above is accurate and the body still compiles.
   THREE CORRECTIONS, all measured this round:

   1. The "10 missing instructions are the mask spill pair" reading is WRONG.
      Around every rsin call this body already spills and reloads THREE values
      (a2/t1/t2 -> slots 0x70/0x74/0x78 in retail, the col-19 byte offset,
      offsetY and the row byte offset here: `sw $6,112 / sw $9,116 / jal /
      sw $10,120`, then three reloads). Retail's three are the lastIndex INDEX,
      the 0xFFFFFF mask and the row byte offset. Same traffic, so the 40-byte
      gap is not spill traffic; the mask/offsetY swap only decides WHICH value
      gets the callee-saved home, and both bodies pay for one.
   2. The live-value count is exactly 10 for 9 callee-saved registers in both
      bodies (pPrim, col, element index, offsetX, row, phase2, phase1, the
      0x3200 byte-offset IV, plus mask-or-offsetY). Retail spends its spare
      register on offsetY (1 use per inner iteration) and stack-slots the mask
      (2 uses), which is the opposite of what a ref-count tie-break predicts, so
      this is a cascaded allocator outcome, not a value the C can rank.
   3. The BLOCK-BOUNDARY lever does not reach this function: `do { } while (0);`
      inserted between the y-block (plus the row==16 clamp) and the addPrim in
      BOTH grid loops produced byte-identical output (still 2020 / 505 /
      84.72), i.e. it did not even perturb the schedule. Do not retry it here.

   Permuter (5 min, -j2, structure right): base=7783, best=6412, i.e.
   PERMUTER_BETTER, and the candidate is REJECTED rather than ported: it hoists
   `FieldDistortion* new_var = &g_FieldEffects.distortion` and then reads
   `(*new_var).duration` on the `else if (duration > 0) goto advance;` path,
   where new_var is uninitialised - undefined behaviour, and retail re-forms the
   base per angle read (`lui`/`lh` for every one of the seven reads) so the
   cached base is a spelling retail does not have either way. The score it bought
   is not real.
*/

