#include "common.h"
#include "field/actor.h"
#include "system/memory.h"
#include "psyq/libgpu.h"

extern void func_8001E148(SpriteData* pSpriteData);
extern void func_8001E3D8(SpriteData* pSpriteData, void* pArg);
extern void func_8001E9BC(SpriteData* pSpriteData, u_long* pOt);
extern void func_8001EE88(SpriteData* pSpriteData, u_long* pOt, s32 depth);
extern void func_8001F1D4(SpriteData* pSpriteData, u_long* pOt, s32 depth);
extern void SpriteApplyDirTransforms(SpriteData* pSpriteData, s32 index, SpriteAnimPackage* pAnimPackage);
extern void SpriteClearDirTransforms(SpriteData* pSpriteData);
extern void GfxQueueImageTransfer(u_long* pAddr, s32 x, s32 y, s32 width, s16 height);

// Rendering-related stuff

// The source rectangle of one animation frame on the animation texture, in
// pixels: the loop below fills x/y from the frame's descriptor entry and the
// palette upload fills the same fields with the clut's position and size.
typedef struct {
    /* 0x0 */ u16 x;
    /* 0x2 */ u16 y;
    /* 0x4 */ u16 w;
    /* 0x6 */ u16 h;
} SpriteFrameRect; // Size: 0x8

// SpriteFrameData's flag word at 0x14.
typedef struct {
    u8 unk0[0x14];
    u32 direction : 3;
    u32 unk3 : 1;
    u32 swapX : 1;
    u32 swapY : 1;
} SpriteQuadFlagsView;

// The frame count in the low byte of SpriteData's 0x40 word, read with lbu.
typedef struct {
    u8 unk0[0x40];
    u8 unk40_0 : 2;
    u8 frameCount : 6;
} SpriteQuadCountView;

// The four contiguous atfree stubs func_8001E3D8 .. func_8001F1D4, split out of
// system/rendering (config/slus_006.64.yaml) because their original object was built
// with cdk -G0: only that emits the addiu in the delay slot of the `jal free` they end
// with. SpriteAnimPackageTestFlag8000/GetFrameCount ride along - they sit inside the run.
extern MATRIX g_GfxBaseMatrix;
extern SVECTOR g_SpriteQuadCorners[4];
extern SVECTOR g_BattleSpriteQuadCorners[4];
extern u16 g_SpritePlaneMasks[16];
extern void* g_GfxCurWorkBuffer;
extern void* g_GfxCurWorkBufferEnd;

// SpriteData's two animation flag words are also read a byte at a time (the
// frame count, the plane mask), which the bitfields in field/actor.h cannot say.
typedef struct {
    /* 0x00 */ u8 unk0[0x3C];
    /* 0x3C */ SpriteFlagWord flags_0x3C;
    /* 0x40 */ SpriteFlagWord flags_0x40;
} SpriteRenderFlagWords; // Size: 0x44

// The whole 0x3C flag word: its bit tests need the raw word, which the bitfields
// in field/actor.h only expose as separate fields.
#define SpriteFlags0x3C(pSpriteData) ((u32)((SpriteRenderFlagWords*)(pSpriteData))->flags_0x3C.flags)


/* HISTORY (rounds 346-364). This body measured 89.01% then; the measurements
   are still valid, and the body is now 92.59% - see the ROUND 497 note after
   the INCLUDE_ASM line for what changed since.
   The 89.01% park (1504 bytes; retail is 1508 = 377
   instructions, so the body is ONE instruction short). This is the ROUND 349
   base: the same body with the deltaHeight hoist reverted; the 89.45% / 1496
   byte variant (three short) is described in the notes below.
   Rounds 346-349 took the body 84.08 -> 86.78 -> 89.01/89.45 in single measured
   steps; read the residues below before changing anything: one of the earlier
   fixes is a MISCOMPILE, which is why the best body was not the best number.
   The tail (prim build, quad corners, RotTransPers4, uv, addPrim) is the same
   code as func_8001E9BC / func_8001EE88 / func_8001F1D4 in this file.

   Facts confirmed by measurement, each of which is load-bearing:
   - The frame loop is a DO/WHILE, not a `for`: retail has no top exit test
     (it enters at .L8001E494 straight from the preheader), and the `for` form
     makes gcc duplicate the loop exit test (+3 instructions, 1524 bytes).
   - The loop tail must be `} while (++i != <count>);` with NO `i++;` in the
     body: retail is `lw t4,i(sp); addiu t4,t4,1; bne t4,v0,.L; sw t4,i(sp)`
     (the store fills the branch delay slot). With `i++;` in the body and the
     bare `i != ...` test gcc stores i first, RELOADS it for the test and leaves
     a nop in the delay slot - 4 bytes longer, 0.9 points lower.
   - INDEXED access pFrameData[i] is REQUIRED. With `i++, pFrameData++` and
     `pFrameData->`, gcc re-bases the induction register to pFrameData+7 and
     every field goes negative; because the pointer is then also spilled the
     frame grows to 0xB0. With pFrameData[i] the frame is retail's exact 0x98
     and there is no re-basing (same finding as the func_8001E9BC note).
   - The mirror test `(flags_0xAC >> 2) & 1` must be HOISTED into a local
     (flipX) assigned BEFORE the two offset computations: retail loads pBase,
     field_0x40 and field_0xAC back to back and only then does the lb's. Reading
     the flag inside the `if` instead puts the 0xAC load after offsetX's shift
     and costs a load-delay nop (+4 bytes).
   - `pTransform->translationX != 0 || pTransform->translationY != 0` DOES
     compile to retail's single `lhu 0(a0)` plus `bnez` (gcc merges the two
     adjacent s8 loads), so the realistic spelling is right.
   - The scaling must stay `y = y * scale / 0x1000;` - that is what emits
     retail's `bgez / addiu 0xFFF / sra 12` pair, and y (translationY) is
     computed before x (translationX), both negated by bit 3 of field_0x3C.
   - ONE `lastPlane` variable carries both the current and the remembered plane
     (initialised -1, compared against `pFrameData[i].flags & 7`): retail keeps
     it in one register and indexes the plane mask, the transform table and the
     tail's `<< 2` from it. Separate `mode`/`prevMode` locals cost a second
     callee-saved register and spill prevMode to the stack.
   - The 0x3C bit tests need the WHOLE u32 word: `(field_0x3C_0 >> 3) & 1` on
     the actor.h bitfield emits `and 0xFFFFF` + `sra` with the 0xFFFFF constant
     spilled and reloaded, where retail is `lw / srl 3 / andi 1`. Hence the
     SpriteFlags0x3C macro above.
   - The frame-flag tests need a u32 cast: `pFrameData[i].flags >> 4 & 1` on the
     s32 field gives `sra`, retail has `srl` (bits 4 and 5 both).
   - offsetX/offsetY (the sprite's scaled offsets, subtracted from the projected
     corners) and transX/transY (the layer transform's scaled translation, added
     to mat.t[]) must be SEPARATE locals: both pairs are live at the same time
     in retail (s6/fp versus s0/s1) and reusing one pair is also a semantic bug.
   - `n` must be recomputed in every block that shifts by it (retail re-reads
     field_0x40 in the matrix block and again in the quad block). One `n`
     assigned before the loop is loop-invariant, so it takes a callee-saved
     register and grows the frame.
   - the 0xFFFFFF mask (addPrim) is hoisted to a callee-saved register by both.
   - The QUAD-CORNER x stores of element 0 go through the SYMBOL in retail
     (`lui t4,%hi` + `sh %lo(g_BattleSpriteQuadCorners)($t4)`) in the x arm and
     in the offset block, while the y stores and elements 1-3 use the pVerts
     register. The two ARM stores can be spelled `g_BattleSpriteQuadCorners[0].vx`
     (worth +2.8 points) - but the OFFSET-BLOCK one CANNOT: with that spelling
     cc1 2.7.2 replaces the `&pVerts[2]` argument of RotTransPers4 with
     `la $6,g_BattleSpriteQuadCorners` (element 0 instead of 2), i.e. a silent
     miscompile that objdiff cannot see because the operand is a relocation.
     It scored 88.05% at 1512 bytes and is WRONG CODE - do not re-add it.
   What is still wrong, measured (this body, 86.78% / 1504 = one instruction
   short):
   - retail copies each shifted width/height/tileX/tileY into a second register
     unconditionally (`move t0,t2`) and negates THAT copy in the bit-3/bit-4
     arms. Writing the negation into separate drawWidth/drawHeight/drawTileX/
     drawTileY locals reproduces the width and height copies, but gcc still
     folds the tileX/tileY copies away (it negates those in place and uses the
     free slot for a nop). Those two `move`s plus the element-0 offset-block
     `lui` are the missing instructions.
   - the plane-mask read: retail forms the array base in a general register
     (`lui v1,%hi` + `addiu v1,v1,%lo`) and then `addu v0,index,v1`; this C
     folds the index into the load through $at (`sll` + `lui $at` + `addu $at`),
     which also costs the beq delay slot (retail puts the `lui` there). An
     unbounded-array extern and a `u16 *pMaskTable = g_SpritePlaneMasks;` local
     were both measured: identical 86.78% / 1504, gcc folds them back.
   - the transform block's `n` is computed first here and after the first lb in
     retail (`lb translationY` / `lw field_0x40` / `lb translationX` /
     `lw field_0x3C`), which is the one remaining extra nop in the preheader.
   - the saved-register assignment is a rotation of retail's: retail is
     s4=pSpriteData, s3=pFrameData, s2=pVerts, s1=transY, s0=transX, s5=mask,
     s6=offsetX, s7=lastPlane, s8=offsetY; this body has s3=pSpriteData,
     s2=pFrameData, s1=pVerts, s4=transY, s0=transX, s5=mask, s6=lastPlane,
     s7=offsetX, s8=offsetY. That rotation is most of objdiff's remaining 13%.
   - ROUND 348: THE PERMUTER RUNS NOW. It died on the pTransform spelling
     `(SpriteDirectionTransform*)(lastPlane * sizeof(SpriteDirectionTransform) +
     (mem_addr)pDirTransforms)`: decomp-permuter re-prints the AST and its printer
     turns `sizeof(Typedef)` into a cast, so cc1 reports "conversion to
     non-scalar type requested" on text that was fine. The spelling
     `&pSpriteData->pBase->pDirTransforms->dirTransforms[lastPlane]` (and the
     same expression for rot.vy/rot.vz, which is what retail's re-read of
     pDirTransforms shows) parses and costs nothing (86.78 -> 86.74).
   - ROUND 348 measured, each re-diffed: splitting the offsetX shift into two
     statements (offsetX = the lb, then offsetX <<= n; offsetY stays one
     statement) 86.74 -> 87.86; then scaling transX BEFORE transY (the opposite
     of the order retail's `mult s1,v1` shows) 87.86 -> 89.01; then hoisting
     `deltaHeight = pFrameData[i].deltaHeight;` above the tpage store and
     using `(s8)deltaHeight` 89.01 -> 89.45 at 1496 bytes, i.e. +0.44 for -8
     bytes (reverting it gives 89.01 / 1504, ONE instruction short - the better
     base if the missing instructions matter more than the score). Hoisting
     deltaWidth the same way is 87.72 - do not.
   - ROUND 348 permuter runs, each from the body it produced: 5262 -> 4687 ->
     4112 -> 3802 -> 3514 (its own score against retail's target.o). Everything
     it found after 3802 was WRONG CODE and was not ported: a pOt copy in the
     else addPrim arm (1452 bytes / 83.76, and it drops 13 instructions),
     pVerts[(spriteFlags >> 3) * 0], and drawTileX replaced by -tileX in the x
     arms (that negates unconditionally - a different result). So the next step
     is not another permuter run from this body.
   - ROUND 349 (all re-diffed, none kept): the four unconditional copies cannot
     be forced. Interleaving each copy right after its own shift (retail's
     spacing) is a no-op: same 89.01 / 1504. Reversing the copy order (tile
     copies first) is 88.25 / 1500. Splitting the tile shifts into two
     statements is 86.77 / 1500. ONE shared scratch variable carrying both tile
     copies (tileCopy = tileX; drawTileX = tileCopy; then again for tileY, the
     round-348 sibling lever) keeps 89.01 / 1504 and gcc coalesces the scratch
     away exactly as it does drawTileX/drawTileY. Read the surviving copies as
     the allocator's answer to liveness: drawWidth and drawHeight survive
     because `width`/`height` are REASSIGNED later in the uv block, while
     tileX/tileY are never reassigned, so cc1 puts drawTileX and tileX in one
     register and negates in place (`negu a1,a1`). Retail's own `negu t0,t2`
     shows the negation reading the SOURCE variable, so the source really is
     `drawX = -x;` for all four.
   - The one missing instruction is the `move v1,a3` (drawTileY) that retail
     puts in the second `beqz` delay slot; this body's `move a0,a2` slot holds a
     maspsx load-delay nop instead. Getting both tile copies would add two
     instructions, i.e. 1512, so one instruction elsewhere also differs (this
     body emits nop plus a second beqz pair in the loop preheader where retail
     fills both delay slots).
   - NOT A PRESET: under gcc-2.7.2-cdk-psx this body is 90.15, not 100.
   - ROUND 364 (un-parked, 5 measured edits, parked at 89.06 / 1500 = TWO
     instructions short, retail 1508):
     (a) THE `s32`-FOR-`int` LEVER IS A NO-OP IN THIS UNIT: `typedef signed int
     s32` (include/types.h), so `s32` and `int` are the same type and cc1 cannot
     see the difference. Every integer local here is already effectively `s32`.
     (b) `lastPlane = -1;` must sit ABOVE the two early returns (the resource
     check and `count == 0`), not below them: retail fills the FIRST `beqz`
     delay slot with `li s7,-1`, and only then does the loop preheader lose the
     `nop` this body used to emit. 89.01/1504 -> 88.89/1500.
     (c) With (b) in place, `i = 0;` must come BEFORE `pVerts =
     g_BattleSpriteQuadCorners;` (89.06/1500). The other order also gives 1500
     but 88.89, because the `li $21,0xFFFFFF` that loop.c hoists out of the
     addPrim bitfield store (P_TAG.addr is a 24-bit bitfield, which is where the
     `and 0xFF000000` comes from) then lands in the delay slot. In retail it
     sits after `la s2` - so with (b)+(c) every other instruction of segment 0
     lines up and the ONLY residual there is that one hoisted `li`.
     (d) Declaring tileX/tileY/drawTileX/drawTileY `u32` instead of `s32`:
     identical 89.06/1500 (same width, so the same RTL).
     (e) A `while (1) { ...; if (++i == count) break; }` dispatch instead of the
     do/while: identical size, 89.05 - the invariant hoist does not move.
     WHAT THE TWO MISSING INSTRUCTIONS ARE, now proven with cc1_probe: the
     `addu a0,a2,zero` (drawTileX = tileX) and `addu v1,a3,zero` (drawTileY =
     tileY) copies. A standalone cc1_probe replica of the block emits all four
     copies in retail's exact positions - the copy right after each
     shift, the LAST one in the `beqz` delay slot - as soon as tileX/tileY stay
     LIVE past the flip block; with them dead after it cc1 coalesces
     drawTileX/tileX into one register and negates in place, which is what this
     body does. So the residual is exactly the round-349 liveness reading:
     drawWidth/drawHeight keep their copies because `width`/`height` are
     REASSIGNED in the uv block, and nothing in retail's code reads tileX/tileY
     after the negations (a2 dies at `negu a0,a2`, a3 at `negu v1,a3`), so no
     honest source makes them live. Do not re-try the four copy spellings or the
     permuter (four runs in round 348; everything past 3802 was wrong code).
*/


/* Best attempt (round 497): 92.59% (1496 bytes; retail is 1508 = 377 insns,
   this body 374 = THREE short). Round 497 found four more wins on top of the
   round-486 body (88.72 -> 92.59), each measured on its own:
   1. +0.04 (88.72 -> 88.76): spell the direction transform INDEX-FIRST,
      `(SpriteDirectionTransform*)(lastPlane * sizeof(SpriteDirectionTransform) +
      (mem_addr)pSpriteData->pBase->pDirTransforms)`, for pTransform and for the
      rot.vy/rot.vz re-reads. That is retail's `addu a0,a1,v0` (index first);
      `&...->dirTransforms[lastPlane]` emits it base-first.
   2. +0.03 (88.76 -> 88.79): `size = count * sizeof(POLY_FT4);` as its own
      statement before the work-buffer check; the `lui %hi(g_GfxCurWorkBuffer)`
      then lands AFTER the count*0x28 shift chain, where retail has it.
   3. +2.40 (88.79 -> 91.19): DELETE THE `pVerts` LOCAL - THE SAME LEVER THAT
      TOOK func_8001E9BC AND func_8001EE88 (write every corner as
      g_BattleSpriteQuadCorners[k]). The saved set is then retail's EXACTLY:
      s0=transX s1=transY s2=corner base (formed lui+addiu from the symbol)
      s3=pFrameData s4=pSpriteData s5=mask s6=offsetX s7=lastPlane s8=offsetY.
      The round-486 warning about this spelling is about the element-0 stores
      ONLY, and with the local gone they come out as retail's
      `lui t4,%hi` + `sh a0,0(t4)`, no miscompiled RotTransPers4 argument.
   4. +1.40 (91.19 -> 92.59): inline the shift amount in all four
      width/height/tile statements (`<< ((pSpriteData->field_0x40 >> 8) & 0x1F)`)
      instead of one shared `n = ...` statement. Same byte count, and it is what
      puts field_0x40's load inside the width chain.
   Measured dead this round, each a full scored run from this body: deltaWidth/
   deltaHeight locals before the widths (89.77 / 1464, eight short); scaling
   transY before transX (91.88, 364 differing lines - retail's `mult s1,v1`
   order is NOT the better body here); `drawWidth = -drawWidth;` in the arms
   (identical RTL - coalescing makes the spelling a no-op, 92.59); interleaving
   the four draw copies right after their own shifts (90.99).
   Presets screened on THIS body, so do not redo: gcc-2.6.0 84.70,
   gcc-2.7.2 86.72, cdk -O3 92.59 (identical to -O2). cdk -G0 -O2 is right.
   What is still missing, in size order:
   (a) TWO of retail's four unconditional draw copies. Retail is
       `move t0,t2` (drawWidth, after the width shift), `move t3,t1`
       (drawHeight), `move a0,a2` (drawTileX) and `move v1,a3` (drawTileY, in
       the second beqz delay slot); this body keeps only the drawWidth one and
       negates the other three in place. Same finding as round 349/486: the
       copies are a local-alloc coalescing decision, and none of the four
       spellings (separate locals, self-negation, interleaved assignment,
       u32 locals) changes it.
   (b) retail forms `%hi(g_BattleSpriteQuadCorners)` a THIRD time in the
       corner-offset block (`lhu v0,0(t4)` / `sh v0,0(t4)`); this body reuses
       the s2 base for element 0 there. One instruction.
   (c) retail re-forms the g_GfxCurWorkBuffer store address through $at
       (`lui at,%hi` + `sw v0,0(at)`); this body stores through the base
       register it loaded (`lw s0,0(v1)` / `sw v0,0(v1)`). One instruction.
   (d) the prim block's load order: retail issues lbu deltaWidth, lbu
       deltaHeight, lbu width and only then extends; this body is lbu
       deltaWidth, lbu width, lw field_0x40, lbu deltaHeight.
   (e) retail fills the beqz delay slot after `lbu visible`(0x68) with the
       `sb` of visible; this body stores it before the branch.
   THE FRAME IS THE ONE STRUCTURAL CLUE LEFT: retail's frame is 0x98 and has 12
   NEVER-TOUCHED bytes at 0x50-0x5B, between `rot`(0x48) and the RotTransPers4
   out-params (z 0x5C, flag 0x60, i 0x64, visible 0x68); this body's frame is
   0x88 with no hole. A 12-byte (VECTOR-sized) local there is the only layout
   that explains it, and the hole means retail's allocator needed and then lost
   three spill slots - consistent with its three extra instructions.
*/

// PARK re-measured round 586 under XenoRenderingAtfree (cdk -G0): 92.59% / 1496 bytes / 374 insns (retail 1508 / 377). The round-497 note above is current and its dead-list still holds; this round only corrects its accounting.
// WHY EXACTLY THREE SHORT, counted from the two instruction streams (not guessed):
//  - ours keeps TWO draw copies, retail FOUR: ours has `move $8,$7` (drawWidth, after the width shift) and `move $9,$4` (drawHeight, in the FIRST beqz delay slot, where retail puts `addu v1,a3,zero`). Retail additionally has `addu a0,a2,zero` (drawTileX) right after the tileX shift and `addu v1,a3,zero` (drawTileY) in the first beqz slot. So (a) is 2 instructions, not 3.
//  - the third is the work-buffer store: retail is `lui s0,%hi(g_GfxCurWorkBuffer) / lw s0,0(s0)` then `lui at,%hi / sw v0,0(at)` (2 insns for the store), ours reuses the load's base (`sw $2,%lo(g_GfxCurWorkBuffer)($3)`, 1 insn). Note the note's (b) (third %hi in the corner block) must be balanced by one instruction ours has that retail does not; that is where the old 'three short' reading came from.
// So 377 = 374 + 2 copies + 1 at-re-form, and the copies are a local-alloc coalescing choice: ours merges drawTileX into tileX only because tileX dies at its own `subu $6,$0,$6` (the arm reads the SOURCE, as retail's `negu a0,a2` does), i.e. the source is live past the copy point for width/height and gcc still copied those two - the tie is per-pseudo, not per-spelling.
// Measured this round, a full scored run, byte-identical (92.59 / 1496 / 290 differing lines): declaring the four draw* locals AFTER width/height instead of before (pseudo order), so declaration order is not the tie-breaker either. No new lever; nothing ported.
// PARK round 632 re-measured under XenoRenderingAtfree (cdk -G0): 92.59% / 1496 bytes / 374 insns (retail 1508 / 377). The round-497 and round-586 notes above are the current account; these are the two new measurements.
// - THE FRAME HOLE IS REAL AND REPRODUCIBLE, and worth almost nothing (diagnostic only): retail-s vars region is 72 bytes with 12 DEAD bytes at 0x50-0x5B between rot (0x48) and z (0x5C). Declaring an unused addressable 12-byte local between rot and z makes this body-s frame retail-s exact 0x98 (vars=72) and puts the ten saved-register slots at retail-s 0x70-0x9C, instruction for instruction - and scores only 92.67%, because the frame is 18 lines out of 377. It is dead code, so it was not kept. Conclusion: retail-s source did have a 12-byte addressable object before z/flag (the round-497 note-s "three lost spill slots", or a local of the sibling-s kind), it explains the frame and the saved set, and it is not the score.
// - MEASURED DEAD this round: the four copies as ternaries (drawWidth = ((spriteFlags >> 3) and 1) ? -width : width; same for drawTileX, drawHeight, drawTileY) 90.05 / 1504 / 376 - one instruction gained, three points lost, reverted.
// - Everything else is the round-497 list unchanged: the two missing draw copies, the element-0 %hi re-form, the g_GfxCurWorkBuffer $at re-form, the prim-block lbu order, the sb-visible delay slot. No new lever in sight, and the copies are pure local-alloc coalescing: do not re-run the permuter (four runs in round 348, everything past 3802 was wrong code).
// PARK round 664: re-measured 92.62% / 1496 bytes / 374 insns (retail 1508 / 377) under XenoRenderingAtfree (cdk -G0). One new measurement, kept: writing the plane test as `if (lastPlane != (pFrameData[i].flags & 7))` (operands the other way round from the round-497/586 body) moves 92.59 -> 92.62 and 290 -> 288 differing lines, because the C operand order is the `beq` operand order (retail `beq s7,v0`). Nothing else measured: the three missing instructions are still the two tile draw copies and the g_GfxCurWorkBuffer $at re-form, all of them in the round-586 account.
// Instruction accounting re-checked from the two streams so the next lane need not recount: our transform block carries ONE load-delay `nop` retail does not (ours reads field_0x3C after both translation lb's and the shift, retail loads it before the shifts) and retail's plane block carries ONE `nop` ours does not (after `lw pBase`, whose slot ours fills with the sltiu), so those two cancel and 374 + 2 copies + 1 $at = 377 is exact.
// Not tried this round (judged not worth a rotation of the saved set, which currently matches retail exactly): hoisting the bit-3 flip test into a local before the two `sll`s to move the field_0x3C load up - the only free local with the right meaning is `spriteFlags`, whose live range would then span RotMatrix/SetMulMatrix and buy a callee-saved register.
// PARK round 664: re-measured 92.62% / 1496 bytes / 374 insns (retail 1508 / 377) under XenoRenderingAtfree (cdk -G0). One new measurement, kept: writing the plane test as `if (lastPlane != (pFrameData[i].flags & 7))` (operands the other way round from the round-497/586 body) moves 92.59 -> 92.62 and 290 -> 288 differing lines, because the C operand order is the `beq` operand order (retail `beq s7,v0`). Nothing else measured: the three missing instructions are still the two tile draw copies and the g_GfxCurWorkBuffer $at re-form, all of them in the round-586 account.
// Instruction accounting re-checked from the two streams so the next lane need not recount: our transform block carries ONE load-delay `nop` retail does not (ours reads field_0x3C after both translation lb's and the shift, retail loads it before the shifts) and retail's plane block carries ONE `nop` ours does not (after `lw pBase`, whose slot ours fills with the sltiu), so those two cancel and 374 + 2 copies + 1 $at = 377 is exact.
// Not measured this round (the tree had already been switched to matching mode by check_bin, so it needs a fresh objdiff-config to score): moving the `visible = ...` statement AFTER the `pTransform = ...` assignment in the plane block, which is the one structural difference left there (retail loads pDirTransforms, then sltiu, then `beqz` with the `sb visible` in its delay slot; ours stores visible before the load and fills the slot with the pTransform addu). Worth one run for the next lane.
// Also not tried: hoisting the bit-3 flip test into a local before the two `sll`s to move the field_0x3C load up - the only free local with the right meaning is `spriteFlags`, whose live range would then span RotMatrix/SetMulMatrix and buy a callee-saved register.
// PARK round 673: re-measured 92.62% / 1496 / 374 insns (retail 1508 / 377), 288 differing lines - unchanged best; the round-497/586/664 notes above remain current. Two new measurements this round, both scored from this body and both reverted: (1) moving the `visible = ...` statement AFTER the `pTransform = ...` assignment in the plane block (the item round 664 left unmeasured) is 91.82 / 1492 / 373 - ours then emits `sltiu` before the pDirTransforms load with no delay-slot fill at all, so the visible-first order in the body is the better one; (2) interleaving the four draw* copies right after their own shift (retail's machine spacing) is 91.01 / 1496 / 304 lines - the copy placement is a coalescing result, not a source-order one. Nothing ported. Also considered and skipped: hoisting the bit-3 flip test into `spriteFlags` before the slls (retail re-reads 0x3C for the rot.vz test instead of keeping it, and the local would live across RotMatrix).
// PARK round 693 (park lane, fourth visit on this resume): un-parked, read the WHOLE first diff output, re-measured 92.62% / 1496 bytes / 374 insns (retail 1508 / 377), 288 differing lines - round 664's number, confirmed not stale a second time. ONE new measured no-op, so the next lane need not retry it: hoisting 'spriteFlags = SpriteFlags0x3C(pSpriteData);' to the TOP of the prim block (above the four width/height/tile shifts, which is where retail stages its 'lw a1,60(s4)' - before the extends) is BYTE-IDENTICAL, 92.62 / 1496 / 374 / 288; cse2 puts the 0x3C load back after the shifts wherever the statement sits. Nothing else tried: the residual set is the round-497/586/632/664 account and it is closed BY MEASUREMENT, not by exhaustion - the two tile draw copies are a local_alloc coalescing tie (tileX/tileY die at their own 'negu', so cc1 legally negates in place where retail copied first; the width/height copies survive only because those sources are REASSIGNED in the uv block, and no honest reading of tileX/tileY after the flip block exists), and the g_GfxCurWorkBuffer 'lui at' re-form was proved unreachable under cdk -G0 by the round-663 per-declaration-cse extern-alias diagnostic on the sibling. Presets screened on this body (round 497, do not redo): 2.6.0 84.70, 2.7.2 86.72, cdk -O3 = -O2 92.59. No permuter run (below the 99% gate; four runs in round 348 came back wrong code).
// PARK round 721 (park lane): un-parked, read the whole first diff output, re-measured 92.62% / 1496 bytes / 374 insns (retail 1508 / 377), 288 differing lines - round 664/673/693's number, confirmed not stale a THIRD time. The residual account in the round-497/586/632/664/693 notes above is unchanged and still current.
// THE BRIEF'S UNTRIED IDEA IS NOW DEAD BY MEASUREMENT, so no lane need try it again: hoisting the bit-3 flip test into a local before the two slls does NOT move the field_0x3C load up. Three spellings, each a full scored run, each BYTE-IDENTICAL to this body (92.62 / 1496 / 374 / 288): (1) `flip = (SpriteFlags0x3C(pSpriteData) >> 3) & 1;` between the `n = ...` statement and `transY = ...`, with `if (flip) transX = -transX;` at the negate; (2) the same assignment ABOVE `n = ...`; (3) dropping `n` from this block entirely and inlining the shift (`transY = (s8)pTransform->translationY << ((pSpriteData->field_0x40 >> 8) & 0x1F);`, same for transX), which puts the `lb translationY` first in SOURCE order, i.e. retail's machine order out of the four loads. cse2/sched2 restore our order (lw field_0x40, lb transY, lb transX, sllv, lw field_0x3C plus its load-delay nop) in all three, so the one extra `nop` in the transform block is a scheduler result, not a statement-order one - the same verdict round 693 reached for the prim block.
// NEW LEVER TRIED, WORSE (reverted): the tools/rounds/levers.md block barrier (one-iteration do-while wrapped around a store group re-ranks the temps) around the four draw copies - `do { drawWidth = width; drawHeight = height; drawTileX = tileX; drawTileY = tileY; } while (0);` - is 90.74% / 1492 bytes / 373 insns / 307 lines: it LOSES one instruction (the drawWidth copy) and three points, so the copy tie is not a block-local re-rank in this function; retail's copies sit in ONE block with the shifts, and splitting them is the wrong direction. Nothing else tried: the four remaining items are still the two tile draw copies, the g_GfxCurWorkBuffer $at re-form, the plane block's sltiu/sb vs lw pair, and the prim block's lbu order, all with measured dead spellings listed above.
// PARK round 741 (park lane): un-parked, whole first diff read, re-measured 92.62% / 1496 bytes / 374 insns (retail 1508 / 377), 288 differing lines - the round 664/673/693/721 number confirmed not stale a FOURTH time.
// ONE new measured no-op, so no lane need retry it: the work-buffer advance spelled 'g_GfxCurWorkBuffer = (u8*)g_GfxCurWorkBuffer + sizeof(POLY_FT4);' instead of '= pPrim + 1;' (the untried $at re-form idea) is BYTE-IDENTICAL 92.62 / 1496 / 374 / 288 - cse2 keeps the store address on the register that loaded the pointer, so retail's 'lui at,%hi / sw v0,0(at)' is not reachable from the source.
// lever.py run for the missing-copy residual: the copy/missing/extra-move/coalescing hits are all local-alloc coalescing ties, or need a source that stays live past the copy (d-repeated-base-i-stride), which the tile sources do not have - no new handle. Nothing else tried; the round-497/586/632/664/673/693/721 residual account is unchanged and closed by measurement.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/rendering_atfree", func_8001E3D8);
#else
void func_8001E3D8(SpriteData* pSpriteData, void* pArg) {
    SpriteFrameData* pFrameData;
    SpriteDirectionTransform* pTransform;
    POLY_FT4* pPrim;
    MATRIX* pMatrix;
    MATRIX mat;
    SVECTOR rot;
    u_long* pOt;
    s32 count;
    s32 size;
    s32 i;
    s32 n;
    s32 lastPlane;
    s32 offsetX;
    s32 offsetY;
    s32 flipX;
    s32 transX;
    s32 transY;
    s32 tileX;
    s32 tileY;
    s32 edgeX;
    s32 edgeY;
    s32 drawWidth;
    s32 drawHeight;
    s32 drawTileX;
    s32 drawTileY;
    s32 width;
    s32 height;
    s32 texX;
    s32 texY;
    s32 z;
    s32 flag;
    u32 spriteFlags;
    u8 visible;

    flipX = ((u32)pSpriteData->flags_0xAC.flags >> 2) & 1;
    offsetY = (s8)pSpriteData->pBase->offsetY;
    offsetY = offsetY << ((pSpriteData->field_0x40 >> 8) & 0x1F);
    offsetX = (s8)pSpriteData->pBase->offsetX;
    offsetX = offsetX << ((pSpriteData->field_0x40 >> 8) & 0x1F);
    pFrameData = pSpriteData->pBase->pCurRenderFramesData;
    if (flipX) {
        offsetX = -offsetX;
    }
    count = (pSpriteData->field_0x40 >> 2) & 0x3F;
    lastPlane = -1;
    size = count * sizeof(POLY_FT4);
    if ((u8*)g_GfxCurWorkBuffer + size >= (u8*)g_GfxCurWorkBufferEnd) {
        return;
    }
    if (count == 0) {
        return;
    }
    i = 0;
    do {
        // frames are grouped by layer: only the first frame of a run re-picks the
        // direction transform (and so the matrix the rest of the run is drawn with)
        if (lastPlane != (pFrameData[i].flags & 7)) {
            lastPlane = pFrameData[i].flags & 7;
            visible = (g_SpritePlaneMasks[lastPlane] & ((SpriteRenderFlagWords*)pSpriteData)->flags_0x3C.bytes[1]) == 0;
            pTransform = (SpriteDirectionTransform*)(lastPlane * sizeof(SpriteDirectionTransform) +
                                                   (mem_addr)pSpriteData->pBase->pDirTransforms);
            if (pSpriteData->pBase->pDirTransforms != NULL &&
                (pTransform->translationX != 0 || pTransform->translationY != 0 || pTransform->rotationZ != 0)) {
                n = (pSpriteData->field_0x40 >> 8) & 0x1F;
                transY = (s8)pTransform->translationY << n;
                transX = (s8)pTransform->translationX << n;
                if ((SpriteFlags0x3C(pSpriteData) >> 3) & 1) {
                    transX = -transX;
                }
                transX = transX * pSpriteData->scale / 0x1000;
                transY = transY * pSpriteData->scale / 0x1000;
                rot.vx = pTransform->rotationX;
                rot.vy = ((SpriteDirectionTransform*)(lastPlane * sizeof(SpriteDirectionTransform) +
                                                     (mem_addr)pSpriteData->pBase->pDirTransforms))->rotationY;
                rot.vz = ((SpriteDirectionTransform*)(lastPlane * sizeof(SpriteDirectionTransform) +
                                                     (mem_addr)pSpriteData->pBase->pDirTransforms))->rotationZ;
                if ((SpriteFlags0x3C(pSpriteData) >> 3) & 1) {
                    rot.vz = -rot.vz;
                }
                RotMatrix(&rot, &mat);
                mat.t[0] = pSpriteData->pBase->transformMatrix.t[0] + transX;
                mat.t[1] = pSpriteData->pBase->transformMatrix.t[1] + transY;
                mat.t[2] = pSpriteData->pBase->transformMatrix.t[2];
                SetMulMatrix(&pSpriteData->pBase->transformMatrix, &mat);
                pMatrix = &mat;
            } else {
                SetRotMatrix(&pSpriteData->pBase->transformMatrix);
                pMatrix = &pSpriteData->pBase->transformMatrix;
            }
            SetTransMatrix(pMatrix);
        }
        if (visible == 0) {
            continue;
        }

        pPrim = g_GfxCurWorkBuffer;
        g_GfxCurWorkBuffer = pPrim + 1;
        setlen(pPrim, 9);
        *(u32*)&pPrim->r0 = pFrameData[i].colorAndCode;
        pPrim->tpage = pFrameData[i].texPage;
        pPrim->clut = pFrameData[i].clutID;
        width = (s16)(pFrameData[i].width + (s8)pFrameData[i].deltaWidth) << ((pSpriteData->field_0x40 >> 8) & 0x1F);
        height = (s16)(pFrameData[i].height + (s8)pFrameData[i].deltaHeight) << ((pSpriteData->field_0x40 >> 8) & 0x1F);
        tileX = pFrameData[i].tileX << ((pSpriteData->field_0x40 >> 8) & 0x1F);
        tileY = pFrameData[i].tileY << ((pSpriteData->field_0x40 >> 8) & 0x1F);
        spriteFlags = SpriteFlags0x3C(pSpriteData);
        drawWidth = width;
        drawHeight = height;
        drawTileX = tileX;
        drawTileY = tileY;
        if ((spriteFlags >> 3) & 1) {
            drawWidth = -width;
            drawTileX = -tileX;
        }
        if ((spriteFlags >> 4) & 1) {
            drawHeight = -height;
            drawTileY = -tileY;
        }

        edgeX = drawTileX + drawWidth;
        if (!((u32)pFrameData[i].flags >> 4 & 1)) {
            g_BattleSpriteQuadCorners[0].vx = drawTileX;
            g_BattleSpriteQuadCorners[1].vx = edgeX;
            g_BattleSpriteQuadCorners[2].vx = edgeX;
            g_BattleSpriteQuadCorners[3].vx = drawTileX;
        } else {
            g_BattleSpriteQuadCorners[0].vx = edgeX;
            g_BattleSpriteQuadCorners[1].vx = drawTileX;
            g_BattleSpriteQuadCorners[2].vx = drawTileX;
            g_BattleSpriteQuadCorners[3].vx = edgeX;
        }

        edgeY = drawTileY + drawHeight;
        if (!((u32)pFrameData[i].flags >> 5 & 1)) {
            g_BattleSpriteQuadCorners[0].vy = drawTileY;
            g_BattleSpriteQuadCorners[1].vy = drawTileY;
            g_BattleSpriteQuadCorners[2].vy = edgeY;
            g_BattleSpriteQuadCorners[3].vy = edgeY;
        } else {
            g_BattleSpriteQuadCorners[0].vy = edgeY;
            g_BattleSpriteQuadCorners[1].vy = edgeY;
            g_BattleSpriteQuadCorners[2].vy = drawTileY;
            g_BattleSpriteQuadCorners[3].vy = drawTileY;
        }

        g_BattleSpriteQuadCorners[0].vy -= offsetY;
        g_BattleSpriteQuadCorners[1].vy -= offsetY;
        g_BattleSpriteQuadCorners[2].vy -= offsetY;
        g_BattleSpriteQuadCorners[3].vy -= offsetY;
        g_BattleSpriteQuadCorners[0].vx -= offsetX;
        g_BattleSpriteQuadCorners[1].vx -= offsetX;
        g_BattleSpriteQuadCorners[2].vx -= offsetX;
        g_BattleSpriteQuadCorners[3].vx -= offsetX;
        RotTransPers4(&g_BattleSpriteQuadCorners[0], &g_BattleSpriteQuadCorners[1], &g_BattleSpriteQuadCorners[2], &g_BattleSpriteQuadCorners[3], (long*)&pPrim->x0, (long*)&pPrim->x1,
                      (long*)&pPrim->x3, (long*)&pPrim->x2, &z, &flag);

        texX = pFrameData[i].texX;
        texY = pFrameData[i].texY;
        width = pFrameData[i].width - 1;
        height = pFrameData[i].height - 1;
        if (pPrim->x3 < pPrim->x0) {
            if (--texX < 0) {
                texX = 0;
                width--;
            }
        }
        pPrim->u0 = texX;
        pPrim->v0 = texY;
        pPrim->u1 = texX + width;
        pPrim->v1 = texY;
        pPrim->u2 = texX;
        pPrim->v2 = texY + height;
        pPrim->u3 = texX + width;
        pPrim->v3 = texY + height;

        if ((SpriteFlags0x3C(pSpriteData) >> 27) & 1) {
            pOt = (u_long*)((u8*)pArg - lastPlane * 4);
            addPrim(pOt, pPrim);
        } else {
            addPrim((u_long*)pArg, pPrim);
        }
    } while (++i != ((SpriteRenderFlagWords*)pSpriteData)->flags_0x40.bytes[0] >> 2);
}
#endif
















/* Best attempt: 80.03% (1200 bytes, the original is 1196; round 294 took the
   parked 76.49% body down to this by the two fixes marked FIXED). The rest of
   the body is a verified transcription; what is left is the allocator's
   choice of which nine values get s0-s8, and two statement spells.
   Facts confirmed against the .s:
   - The prim IS a POLY_FT4 (this tree's libgpu.h has the shipped per-corner
     layout: u0/v0/clut at 0xC, u1/v1/tpage at 0x14, u2/v2/pad at 0x1C,
     u3/v3/pad at 0x24, sizeof 0x28). setlen(pPrim, 9) is the tag len byte at
     3 and setcode 0x2C at 7 -> `setPolyFT4(pPrim)` then `setRGB0(pPrim,0,0,0)`.
   - 0x8004FAD8 is NOT g_BattleSpriteQuadCorners (that one is 0x8004FB98).
     It is 4 SVECTORs of scratch (g_SpriteQuadCorners), written x into .vx and the
     screen-vertical into .vz because the quad lies in the XZ plane (vy is
     never written, the .sdata is zeroed). 0x8004FAF8 is a u16[16] of
     1,2,4..0x8000 used as the per-layer mask.
   - The sprite's plane byte is byte 1 of the 0x3C word (lbu 0x3D) and the
     frame count is byte 0 of the 0x40 word >> 2 (lbu 0x40); the shared header
     has bitfields/u32 there, so both need the local view above.
   - The frame count is re-read for the loop bound (lbu 0x40 each iteration) and
     compared with `bne i,count`, so write the expression in the for test, not
     the local.
   - INDEXED access is required: with `i++, pFrameData++` gcc re-bases the
     induction register to pFrameData+7 and every offset goes negative (1216
     bytes, 70.98%); `pFrameData[i].field` keeps the base and retail's literal
     offsets 0,2,4,6,7,8,9,0x14.
   - `visible` must stay in a register: the cast `(SpriteRenderFlagWords*)
     pSpriteData` has to be written inline at each use, not held in a pointer
     local (a live pointer local costs a callee-saved register, spills the flag
     to 0x78 and grows the frame to 0xA8).
   - FIXED this round: the frame data pointer belongs BEFORE the work-buffer
     early-out (`pFrameData = pSpriteData->pBase->pCurRenderFramesData;` above
     the first if) - retail loads pBase in the branch shadow, and the two nop
     load-delay slots this C otherwise leaves in the preheader go away.
   - FIXED this round: the quad edges need two source locals (`edgeX = tileX +
     width;` before the x if, `edgeY = tileY + height;` before the z if) used by
     BOTH stores of the arm. Writing `tileX + width` twice makes gcc emit the
     addu twice (2 extra bytes per arm pair); with the local, reorg puts one
     addu in the branch delay slot exactly as retail does.
   Measured and still wrong (each re-diffed):
   - retail emits width/height/n interleaved: width, then n, then width<<=n,
     then height, then height<<=n, then tileX, tileY - that order is worth
     74.90 -> 76.48 and is what the body below does.
   - the quad y stores are in the order [2],[3],[0],[1] in both arms.
   - (a) the saved-register set is the same nine (s0-s8, retail's pOt is in
     s8/fp) but assigned differently: retail spends one on `%hi(g_SpriteQuad
     Corners)` kept alive across the loop for the element-0 store
     (`sh a0,%lo(g_SpriteQuadCorners)(s7)`), this C spends it on addPrim's
     0xFFFFFF mask (`lui s4,0xff; ori s4,s4,0xffff` in the preheader) and leaves
     four nop load-delay slots in the uv block that retail fills with its
     in-loop `lui a1,0xff` / `ori` / `lui a0,0xff00`. Spelling element 0 as
     `g_SpriteQuadCorners[0].vx` to force the %hi form does NOT work - cse folds
     it into the pVerts register and the frame grows to 0xA8 (1208 bytes); all
     four elements through the global is worse still (0xA8, `visible` spilled).
   - (b) retail splits the g_GfxBaseMatrix address into `lui s0,%hi` + TWO
     `addiu ...%lo` (one for the 8-word MATRIX copy in a1, one for ApplyMatrix'
     argument in s0, in 3/3/2-word groups); this C CSEs the address into one
     callee-saved register and copies the matrix in 4/4 groups (the spare a1 is
     what makes the fourth temp available).
   - (c) retail copies each shifted width/height/tileX/tileY into a second
     register unconditionally (`addu t0,t1,zero`) and negates THAT in the arm;
     this C negates in place. Not reachable by source shape: a 4-minute permuter
     run from this body (1630 iterations, base 7669 -> best 7224) only found
     edits that negate unconditionally, i.e. wrong code.
   - (d) retail's plane-mask read forms the array base in a register
     (`lui/addiu` then `addu`), this C folds the index into the load through
     $at (one instruction shorter).
   - (e) the uv right/bottom edges are `addiu 255` applied to texX before the
     addu (`(u + 0xFF) + width`) in retail, `(u + width) - 1` here. The C that
     would emit it is `texX + 0xFF + width`, which no programmer writes, so it
     was left alone.
   - (f) the second y average uses `sra` in retail and `srl` here, i.e. retail
     divides a signed value in both pairs; `(s16)(y2+y3)/2` is not enough to
     make the second one signed.
*/

// Best attempt: 91.95% (1172 bytes; retail is 1196 = 299 instructions, so this
// body is SIX short: the four unconditional `move` copies of the width/height/
// tileX/tileY shifts, plus retail's `lui at,%hi(g_GfxCurWorkBuffer)` re-form).
// Round 493, measured under XenoRenderingAtfree (cdk -G0). The previous park was
// 86.39% / 1200 (ONE instruction OVER); this is the same transcription with four
// changes, each measured on its own, and its saved set is now retail's EXACTLY
// (s0-s8 all agree, hp/fp included).
//  - THE `pVerts = g_SpriteQuadCorners;` LOCAL MUST GO (the round-457 / round-488
//    lever, already proved on func_8001EE88 and func_8001F1D4 in this file): a
//    local that only mirrors a global base makes loop.c hoist addPrim's
//    0x00FFFFFF mask into a callee-saved register (lui/ori in the preheader) -
//    which was the whole saved-set rotation. As a raw score 86.39 -> 82.74 (it
//    was six short at that point too), but it makes s4=i s5=lastPlane
//    s6=visible s7=%hi(g_SpriteQuadCorners) s2=the full base, and retail's
//    element-0 store through s7 (`sh a0,%lo(g_SpriteQuadCorners)(s7)`) falls out
//    of `g_SpriteQuadCorners[0].vx` for free. The miscompile the func_8001E3D8
//    note warns about (`&pVerts[2]` becoming `la $6,g_SpriteQuadCorners`) does
//    NOT happen here: RotAverage4's four arguments still come from s2, as
//    `addiu aN,s2,8 / 0x10 / 0x18`.
//  - the uv right/bottom edges are `(texX + 0xFF) + width`, not
//    `(texX + width) - 1`: the same stored byte in a u8 field, and it fills the
//    `lbu` load-delay slots - 4 instructions and 4 nops, 1176 bytes, 91.68% with
//    the draw locals below. Residual there: gcc attaches the 0xFF to the second
//    operand (width) where retail attaches it to texX, so the two loads come in
//    the other order (8 lines, no size difference; explicit parens measure the
//    same).
//  - four `draw*` locals assigned unconditionally and negated in the arms
//    (`drawWidth = width; ... if (flip) drawWidth = -width;`, which is retail's
//    shape: copies before the tests, the last one in the first `beqz` delay
//    slot) 91.68 -> 91.72. The if/else spelling instead (`if (flip) drawWidth =
//    -width; else drawWidth = width;`) is 89.58 / 1196 - retail's EXACT size but
//    it emits `j` plus a second move pair, so it is the wrong shape; do not take
//    it for the byte count.
//  - `n = ((u32)...flags_0x40.flags >> 8) & 0x1F;`: SpriteFlagWord.flags is s32,
//    so without the cast the shift is `sra`; retail has `srl`. 91.72 -> 91.95.
// What is left, in size order (all measured this round):
//  - the four copies: gcc coalesces all four here, so the negations act in place
//    (`negu a3,a3` where retail has `negu t0,t1`), the two `beqz` delay slots hold
//    nops where retail puts `move a1,a3` / `srl v0,0x4`, and every quad-corner
//    store register differs. The flip block's instruction LIST is otherwise the
//    same; its load order is not (retail loads deltaWidth, deltaHeight, width;
//    this body deltaWidth, width, deltaHeight) and that is not spellable from the
//    statement order (see func_8001E3D8's note).
//  - retail loads `count` (lbu 0x40) BEFORE `lui %hi(g_GfxCurWorkBuffer)`; this
//    body loads it after (1 line).
//  - the `scale.vz = 0` store (`sw zero,104(sp)`) is emitted before the
//    `scale.vx` store here, after it in retail (1 line).
//  - g_GfxCurWorkBuffer is `lui v1 / lw s0,0(v1) / sw v0,0(v1)` here and
//    `lui s0 / lw s0,0(s0)` + `lui at / sw v0,0(at)` in retail: retail clobbers
//    its base with the load and re-forms the address through $at, which is this
//    body's one missing instruction in the prim block.
//  - the frame-flag word lives in t4 in retail and t1 here (naming only).
// Measured dead this round (do not repeat): the if/else draw spelling above;
// keeping `pVerts` while spelling element 0 through the symbol (CSE folds it
// back, frame 0xA8, `visible` spilled). Rounds 346-458 tried the loop shape,
// `s32` vs `int`, the lastPlane/i ordering, -O3, 2.6.0 and four permuter runs
// (everything past 3802 was wrong code); those apply unchanged, see the
// func_8001E3D8 note above.
// Best attempt (round 506): 94.07% (1176 bytes; retail is 1196 = 299 insns, this
// body 294 = FIVE short: retail's four unconditional draw copies plus the
// `lui at` re-form of g_GfxCurWorkBuffer). Measured under XenoRenderingAtfree
// (cdk -G0), starting from the 91.95% park; three edits, each measured alone:
// 1. +0.69 (91.95 -> 92.64): write the scale vector in ADDRESS order,
//    `scale.vx = ...; scale.vy = scale / 2; scale.vz = 0;`. With `scale.vz = 0`
//    second (the old body) cc1 emits the vz store BEFORE the vx store; in this
//    order both stores are retail's.
// 2. +0.78 (92.64 -> 93.42): fold the shift into the width/height statements
//    (`width = (s16)(width + deltaWidth) << n;` instead of `width = ...;`
//    `width <<= n;`) - same four instructions, 1172 -> 1176 bytes.
// 3. +0.65 (93.42 -> 94.07): inline the shift AMOUNT in all four statements
//    (`<< (((u32)flags_0x40.flags >> 8) & 0x1F)`) and DROP the `n` local. cc1
//    CSEs the four reads into retail's single `lw 64(s3)` yet keeps the four
//    shift computations separate, and the load lands between the width sum and
//    the width shift - retail's position. (The same lever round 497 measured for
//    func_8001E3D8.) Residual there: the `srl`/`andi` of n come before the width
//    sum here, after it in retail (1 line).
// Measured dead this round, each a full scored run from the 94.07 body:
// - the four draws as initialised declarations in a nested block
//   (`{ s32 drawWidth = width; ... }`): byte-identical, copy propagation deletes
//   the initialisers.
// - interleaving each draw copy right after its own shift (retail's spacing) with
//   the inline shifts: 93.58 / 1176.
// - the if/else spelling of both diamonds (`else { drawWidth = width;
//   drawTileX = tileX; }`) with the inline shifts: 92.09 / 1188 / 297 insns.
//   Retail has the copies BEFORE the test and no `j`, so it is the wrong shape
//   even though it is 2 instructions closer in size.
// - declaring the four draws `s16`: byte-identical 94.07, i.e. no cross-mode tie
//   to break here (the truncation folds away).
// What is left is the four copies and the `lui at`. Retail's are
// `move t0,t1 / move t3,t2 / move a0,a2 / move a1,a3` (the last in the FIRST
// `beqz` delay slot, which this body fills with a nop) with the negations reading
// the SOURCE registers (`negu t0,t1`); this body coalesces all four
// (`negu a3,a3`). Rounds 346-497 measured every spelling of the copies dead and
// both permuter-shaped families came back as wrong code; do not re-brief them.
// Re-measured 94.07% / 1176 bytes / 294 insns after un-parking, so the numbers
// above are current (the only edit that changed nothing was reverted). Two more
// spellings measured dead this round for the `lui at` re-form:
// - reading the global a SECOND time so the load's address pseudo would die and
//   have to be re-formed -
//   `g_GfxCurWorkBuffer = (POLY_FT4*)((u8*)g_GfxCurWorkBuffer + sizeof(POLY_FT4))`
//   is byte-identical (cse folds the second read into the loaded value, and the
//   one address register then serves both accesses).
// - `extern void* volatile g_GfxCurWorkBuffer;`: byte-identical, the store still
//   reuses the load's address register, so the missing `lui at` is allocation.
// Round 583: re-measured 94.07% / 1176 bytes / 294 insns (retail 1196 / 299), i.e.
// the round-506 park is current - the body below is unchanged and its note is not stale.
// The 5 missing instructions are still the four draw copies plus the g_GfxCurWorkBuffer
// lui-at re-form. Residual looked up in levers.md (words: move copy missing extra) before
// any spelling: d-repeated-base-i-stride and a-preheader-copy-needs-the-earlier-loop-scratch
// both say a copy survives only while its SOURCE stays live past the copy point, and
// retail's own negu t0,t1 kills t1 there (nothing reads width/height/tileX/tileY after the
// flip block), so no honest source makes the four copies live - the same conclusion rounds
// 349-497 reached by measurement. Nothing new measured this round, so nothing to port.
// Round 629: re-measured 94.07% / 1176 bytes / 294 insns (retail 1196 / 299) - the body
// below is current. The five missing instructions are still the four draw copies plus the
// `lui at` re-form of g_GfxCurWorkBuffer. New measurements, so the next lane does not
// repeat them:
// - NOT A PRESET (screened this round with try_flags.sh): plain gcc-2.7.2 = 86.86,
//   gcc-2.6.0 does not compile the body, cdk -O3 = 94.07 (same as cdk -O2 here, unlike
//   the sibling). So the copies are not a compiler-version question either.
// - `s32 size = count * sizeof(POLY_FT4);` as its own statement before the work-buffer
//   check (the sibling func_8001E3D8's +0.03 lever): BYTE-IDENTICAL 94.07 / 1176, the
//   `lui %hi(g_GfxCurWorkBuffer)` still lands above the `lbu` of count.
// - The `lui at` half now has a mechanism, and it is the same liveness story as the
//   copies: cse gives the load and the store ONE address pseudo, so that pseudo is live
//   across `lw s0` and the load cannot coalesce the base into its own destination
//   (`lw s0,0(v1)` here, retail's `lw s0,0(s0)`), and the store then reuses the register
//   (`sw v0,0(v1)`). Retail's `lui at` + `sw %lo` is the NON-shared bare-MEM store, i.e.
//   retail's two accesses are not one cse'd address at all - that is why reading the
//   global twice (measured) or making it volatile (measured) changes nothing: cse folds
//   both spellings back onto the one pseudo.
// - What remains after those five are two sched2 orderings with no source handle: the
//   preheader `lui` sits one slot above the `lbu` of count (retail: below it), and the
//   uv block loads `lbu 6(s1)` before `lbu 4(s1)` where retail is 4 then 6 (8 lines,
//   same instruction count). Three scored runs this round, no new best.
// Round 661: un-parked and re-measured the round-506/583/629 body: 94.07% / 1176 bytes / 294 insns
// (retail 1196 / 299), so the note below is current and the body is unchanged.
// Re-read the two levers the residual names (lever.py 'move copy missing extra'):
// d-repeated-base-i-stride and a-preheader-copy-needs-the-earlier-loop-scratch, plus this
// round's a-cross-mode-declaration-breaks-a-copy-tie-but-pays-an-andi. All three say a copy
// survives only while its SOURCE stays live past it, and retail's own 'negu t0,t1' kills
// tileY's source there; the cross-mode escape is already measured dead (s16 draws are
// byte-identical, the truncation folds away), so the four copies have no source handle.
// The g_GfxCurWorkBuffer 'lui at' is the same liveness story at RTL level: retail's load
// coalesces the address into its destination (lw s0,0(s0)) so the store needs a fresh
// address, while cse here gives load and store ONE address pseudo (lw s0,0(v1) / sw v0,0(v1)).
// Nothing new measured this round, so nothing to port; the 94.07 body is below.
// Round 685: un-parked and re-measured: 94.07% / 1176 bytes / 294 insns (retail 1196 / 299), so the body below is current and nothing in the round-506/583/629/661 notes is stale.
// One preset variant the earlier rounds never ran, measured dead this round: -O1 under this unit's own compiler (gcc-2.7.2-cdk, -G0) is 50.77.
// Re-read from the .s this round, and it settles the mechanism: retail's prim block uses the SAME -G0 bare-MEM-with-split-address form for BOTH accesses of g_GfxCurWorkBuffer (lui s0 plus lw s0,0(s0) for the load, lui at plus sw v0,0(at) for the store), i.e. ONE address pseudo, exactly as this body's compile has it (lui v1 plus lw s0,0(v1) / sw v0,0(v1)). Retail's allocator coalesced that pseudo into the load's destination, so the store had to re-form it through at; here the allocator keeps it in its own register and at is never needed. No source spelling picks that tie-break. The four draw copies are the same story (retail: move t0,t1 then negu t0,t1, with t1 dead after it). Five instructions, one cause: allocator ties on identical RTL - why rounds 346-661 measured every spelling dead and both permuter families came back as wrong code.
// Round 726: un-parked and re-measured 94.07% / 1176 bytes / 294 insns (retail 1196 / 299), body unchanged.
// Two more uv-association spellings measured dead this round (each a full scored run, both BYTE-IDENTICAL 94.07 / 1176):
// write the +0xFF sum with the size first  (pPrim->u1 = width + (texX + 0xFF);) and with the constant first
// (pPrim->u1 = 0xFF + texX + width;). cc1 folds the 0xFF onto the size operand in every association, so retail's
// lbu texX / lbu width / addiu texX,255 / addu width+that is not reachable from the source text; the 8 differing
// lines of the uv block stay as they are. Stop rule fired on the same five missing instructions as rounds 346-685
// (four draw copies + the g_GfxCurWorkBuffer lui-at store re-form).
// Round 746: un-parked and re-measured 94.07% / 1176 bytes / 294 insns (retail 1196 / 299), body unchanged.
// The unit's cc1 line says '-fschedule-insns -fschedule-insns2' (build/src/<unit>.c.s header), so this body's
// statement order NEVER reaches the instruction stream: that is the mechanism behind rounds 346-726 finding every
// reorder/no-op spelling byte-identical (round 349's interleaved copies, the load order of the four lbu/lh in the
// preheader, the uv block's texX-vs-width load order). Do not spend another round reordering statements here; only
// the register/quantity side is reachable, and rounds 583/629/661/685 already showed it has no source handle.
// Re-measured presets this round: -O3 under cdk = 94.07 (unchanged), gcc-2.7.2-psx = 86.86, gcc-2.6.0 = compile-failed.
// So the preset is right and the residual is the five missing instructions (four draw copies + the
// g_GfxCurWorkBuffer 'lui at' store re-form).
#ifndef NON_MATCHING
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/rendering_atfree", func_8001E9BC);
#else
void func_8001E9BC(SpriteData* pSpriteData, u_long* pOt) {
    MATRIX mat;
    SVECTOR vec;
    VECTOR vecResult;
    VECTOR scale;
    SpriteFrameData* pFrameData;
    POLY_FT4* pPrim;
    u32 spriteFlags;
    u32 frameFlags;
    s32 count;
    s32 lastPlane;
    u8 visible;
    s32 i;
    s32 tileX;
    s32 tileY;
    s32 width;
    s32 height;
    s32 drawWidth;
    s32 drawHeight;
    s32 drawTileX;
    s32 drawTileY;
    s32 edgeX;
    s32 edgeY;
    s32 depth;
    s32 flag;

    mat = g_GfxBaseMatrix;

    vec.vx = pSpriteData->position.x >> 16;
    vec.vy = pSpriteData->position.y >> 16;
    vec.vz = pSpriteData->position.z >> 16;

    scale.vx = pSpriteData->scale;
    scale.vy = pSpriteData->scale / 2;
    scale.vz = 0;
    ScaleMatrixL(&mat, &scale);

    vec.vy = pSpriteData->groundY;
    ApplyMatrix(&g_GfxBaseMatrix, &vec, &vecResult);
    mat.t[0] += vecResult.vx;
    mat.t[1] += vecResult.vy;
    mat.t[2] += vecResult.vz;
    SetRotMatrix(&mat);
    SetTransMatrix(&mat);

    count = ((SpriteRenderFlagWords*)pSpriteData)->flags_0x40.bytes[0] >> 2;
    pFrameData = pSpriteData->pBase->pCurRenderFramesData;
    lastPlane = -1;
    if ((u8*)g_GfxCurWorkBuffer + count * sizeof(POLY_FT4) >= (u8*)g_GfxCurWorkBufferEnd) {
        return;
    }
    if (count == 0) {
        return;
    }

    i = 0;
    do {
        frameFlags = pFrameData[i].flags;
        if (lastPlane != (frameFlags & 7)) {
            lastPlane = frameFlags & 7;
            visible = (g_SpritePlaneMasks[lastPlane] & ((SpriteRenderFlagWords*)pSpriteData)->flags_0x3C.bytes[1]) == 0;
        }
        if (visible == 0) {
            continue;
        }

        width = (s16)(pFrameData[i].width + (s8)pFrameData[i].deltaWidth) << (((u32)((SpriteRenderFlagWords*)pSpriteData)->flags_0x40.flags >> 8) & 0x1F);
        height = (s16)(pFrameData[i].height + (s8)pFrameData[i].deltaHeight) << (((u32)((SpriteRenderFlagWords*)pSpriteData)->flags_0x40.flags >> 8) & 0x1F);
        tileX = pFrameData[i].tileX << (((u32)((SpriteRenderFlagWords*)pSpriteData)->flags_0x40.flags >> 8) & 0x1F);
        tileY = pFrameData[i].tileY << (((u32)((SpriteRenderFlagWords*)pSpriteData)->flags_0x40.flags >> 8) & 0x1F);

        spriteFlags = ((SpriteRenderFlagWords*)pSpriteData)->flags_0x3C.flags;
        drawWidth = width;
        drawHeight = height;
        drawTileX = tileX;
        drawTileY = tileY;
        if ((spriteFlags >> 3) & 1) {
            drawWidth = -width;
            drawTileX = -tileX;
        }
        if (((spriteFlags >> 4) & 1) != ((frameFlags >> 5) & 1)) {
            drawHeight = -height;
            drawTileY = -tileY;
        }

        edgeX = drawTileX + drawWidth;
        if (!((frameFlags >> 4) & 1)) {
            g_SpriteQuadCorners[0].vx = drawTileX;
            g_SpriteQuadCorners[1].vx = edgeX;
            g_SpriteQuadCorners[2].vx = edgeX;
            g_SpriteQuadCorners[3].vx = drawTileX;
        } else {
            g_SpriteQuadCorners[0].vx = edgeX;
            g_SpriteQuadCorners[1].vx = drawTileX;
            g_SpriteQuadCorners[2].vx = drawTileX;
            g_SpriteQuadCorners[3].vx = edgeX;
        }

        edgeY = drawTileY + drawHeight;
        if (!((u32)pFrameData[i].flags >> 5 & 1)) {
            g_SpriteQuadCorners[2].vz = edgeY;
            g_SpriteQuadCorners[3].vz = edgeY;
            g_SpriteQuadCorners[0].vz = drawTileY;
            g_SpriteQuadCorners[1].vz = drawTileY;
        } else {
            g_SpriteQuadCorners[2].vz = drawTileY;
            g_SpriteQuadCorners[3].vz = drawTileY;
            g_SpriteQuadCorners[0].vz = edgeY;
            g_SpriteQuadCorners[1].vz = edgeY;
        }

        pPrim = g_GfxCurWorkBuffer;
        g_GfxCurWorkBuffer = pPrim + 1;
        setPolyFT4(pPrim);
        setRGB0(pPrim, 0, 0, 0);

        RotAverage4(&g_SpriteQuadCorners[0], &g_SpriteQuadCorners[1], &g_SpriteQuadCorners[2], &g_SpriteQuadCorners[3], (long*)&pPrim->x0, (long*)&pPrim->x1,
            (long*)&pPrim->x3, (long*)&pPrim->x2, &depth, &flag);

        pPrim->y0 = pPrim->y1 = (s16)(pPrim->y0 + pPrim->y1) / 2;
        pPrim->y2 = pPrim->y3 = (s16)(pPrim->y2 + pPrim->y3) / 2;
        pPrim->tpage = pFrameData[i].texPage;
        pPrim->clut = pFrameData[i].clutID;
        pPrim->u0 = pFrameData[i].texX;
        pPrim->v0 = pFrameData[i].texY;
        pPrim->u1 = pFrameData[i].texX + 0xFF + pFrameData[i].width;
        pPrim->v1 = pFrameData[i].texY;
        pPrim->u2 = pFrameData[i].texX;
        pPrim->v2 = pFrameData[i].texY + 0xFF + pFrameData[i].height;
        pPrim->u3 = pFrameData[i].texX + 0xFF + pFrameData[i].width;
        pPrim->v3 = pFrameData[i].texY + 0xFF + pFrameData[i].height;

        addPrim(pOt, pPrim);
    } while (++i != (((SpriteRenderFlagWords*)pSpriteData)->flags_0x40.bytes[0] >> 2));
}
#endif












s32 SpriteAnimPackageTestFlag8000(u8* pFlags) {
    return pFlags[1] >> 7;
}

s32 SpriteAnimPackageGetFrameCount(u16* pFlags) {
    return (*pFlags >> 9) & 0x3F;
}

// MATCHES (100%) with this body under gcc-2.7.2-cdk-psx -O2 -G8; needs this unit on -G8
// (it is on -G0 in gears.toml). Under -G0: 98.14%, 840 bytes of 844.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/rendering_atfree", func_8001EE88);
#else
void func_8001EE88(SpriteData* pSpriteData, u_long* pOt, s32 depth) {
    SpriteFrameData* pFrameData;
    POLY_FT4* pPrim;
    s16 count;
    s32 i;
    long zDepth;
    long flag;
    s32 tileX;
    s32 tileY;
    s32 width;
    s32 height;
    s32 yMin;
    s32 yMax;
    s32 clip;
    s16 texX;
    s32 texY;
    s32 texWidth;
    s32 texHeight;

    depth <<= ((SpriteBitsView*)pSpriteData)->unk40_8;
    count = ((SpriteBitsView*)pSpriteData)->unk40_2;
    pFrameData = pSpriteData->pBase->pCurRenderFramesData;
    if ((u8*)g_GfxCurWorkBuffer + count * sizeof(POLY_FT4) >= (u8*)g_GfxCurWorkBufferEnd) {
        return;
    }
    if (count == 0) {
        return;
    }
    i = 0;
    do {
        pPrim = g_GfxCurWorkBuffer;
        g_GfxCurWorkBuffer = pPrim + 1;
        setlen(pPrim, 9);
        *(u32*)&pPrim->r0 = pFrameData[i].colorAndCode;
        pPrim->tpage = pFrameData[i].texPage;
        pPrim->clut = pFrameData[i].clutID;
        tileX = pFrameData[i].tileX;
        width = pFrameData[i].width + (s8)pFrameData[i].deltaWidth;
        tileY = pFrameData[i].tileY;
        height = pFrameData[i].height + (s8)pFrameData[i].deltaHeight;
        width <<= ((SpriteBitsView*)pSpriteData)->unk40_8;
        height <<= ((SpriteBitsView*)pSpriteData)->unk40_8;
        tileX <<= ((SpriteBitsView*)pSpriteData)->unk40_8;
        tileY <<= ((SpriteBitsView*)pSpriteData)->unk40_8;
        if (((SpriteBitsView*)pSpriteData)->flipX) {
            width = -width;
            tileX = -tileX;
        }
        if (((SpriteBitsView*)pSpriteData)->flipY) {
            height = -height;
            tileY = -tileY;
        }

        if (!((SpriteQuadFlagsView*)&pFrameData[i])->swapX) {
            g_BattleSpriteQuadCorners[0].vx = tileX;
            g_BattleSpriteQuadCorners[1].vx = tileX + width;
            g_BattleSpriteQuadCorners[2].vx = tileX + width;
            g_BattleSpriteQuadCorners[3].vx = tileX;
        } else {
            g_BattleSpriteQuadCorners[0].vx = tileX + width;
            g_BattleSpriteQuadCorners[1].vx = tileX;
            g_BattleSpriteQuadCorners[2].vx = tileX;
            g_BattleSpriteQuadCorners[3].vx = tileX + width;
        }

        if (height > 0) {
            yMin = tileY;
            yMax = tileY + height;
        } else {
            yMin = tileY + height;
            yMax = tileY;
        }
        if (depth < yMin) {
            continue;
        }
        clip = 0;
        if (depth < yMax) {
            clip = yMax - depth;
        }
        height -= clip;
        if (height < 0) {
            tileY -= clip;
        }

        if (!((SpriteQuadFlagsView*)&pFrameData[i])->swapY) {
            g_BattleSpriteQuadCorners[0].vy = tileY;
            g_BattleSpriteQuadCorners[1].vy = tileY;
            g_BattleSpriteQuadCorners[2].vy = tileY + height;
            g_BattleSpriteQuadCorners[3].vy = tileY + height;
        } else {
            g_BattleSpriteQuadCorners[0].vy = tileY + height;
            g_BattleSpriteQuadCorners[1].vy = tileY + height;
            g_BattleSpriteQuadCorners[2].vy = tileY;
            g_BattleSpriteQuadCorners[3].vy = tileY;
        }

        RotAverage4(&g_BattleSpriteQuadCorners[0], &g_BattleSpriteQuadCorners[1], &g_BattleSpriteQuadCorners[2],
            &g_BattleSpriteQuadCorners[3], (long*)&pPrim->x0, (long*)&pPrim->x1, (long*)&pPrim->x3,
            (long*)&pPrim->x2, &zDepth, &flag);

        clip >>= ((SpriteBitsView*)pSpriteData)->unk40_8;
        texY = pFrameData[i].texY;
        if (height > 0) {
            texHeight = pFrameData[i].height;
            texHeight -= clip;
        } else {
            texY -= clip;
            texHeight = pFrameData[i].height;
            texHeight -= clip;
        }
        texX = pFrameData[i].texX;
        texWidth = pFrameData[i].width;
        if (pPrim->x3 < pPrim->x0) {
            texX--;
            if (texX < 0) {
                texX = 0;
                texWidth--;
            }
        }
        setUVWH(pPrim, texX, texY, texWidth, texHeight);
        addPrim(pOt, pPrim);
    } while (++i != ((SpriteQuadCountView*)pSpriteData)->frameCount);
}
#endif

// MATCHES (100%) with this body under gcc-2.7.2-cdk-psx -O2 -G8; needs this unit on -G8
// (it is on -G0 in gears.toml). Under -G0: 98.18%, 856 bytes of 860 (g_GfxCurWorkBuffer's
// address is shared between the load and the store).
#ifndef NON_MATCHING
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/rendering_atfree", func_8001F1D4);
#else
void func_8001F1D4(SpriteData* pSpriteData, u_long* pOt, s32 depth) {
    SpriteFrameData* pFrameData;
    POLY_FT4* pPrim;
    s16 count;
    s32 i;
    long zDepth;
    long flag;
    s32 tileX;
    s32 tileY;
    s32 width;
    s32 height;
    s32 yMin;
    s32 yMax;
    s32 clip;
    s16 texX;
    s32 texY;
    s32 texWidth;
    s32 texHeight;

    depth <<= ((SpriteBitsView*)pSpriteData)->unk40_8;
    count = ((SpriteBitsView*)pSpriteData)->unk40_2;
    pFrameData = pSpriteData->pBase->pCurRenderFramesData;
    if ((u8*)g_GfxCurWorkBuffer + count * sizeof(POLY_FT4) >= (u8*)g_GfxCurWorkBufferEnd) {
        return;
    }
    if (count == 0) {
        return;
    }
    i = 0;
    do {
        pPrim = g_GfxCurWorkBuffer;
        g_GfxCurWorkBuffer = pPrim + 1;
        setlen(pPrim, 9);
        *(u32*)&pPrim->r0 = pFrameData[i].colorAndCode;
        pPrim->tpage = pFrameData[i].texPage;
        pPrim->clut = pFrameData[i].clutID;
        tileX = pFrameData[i].tileX;
        width = pFrameData[i].width + (s8)pFrameData[i].deltaWidth;
        tileY = pFrameData[i].tileY;
        height = pFrameData[i].height + (s8)pFrameData[i].deltaHeight;
        width <<= ((SpriteBitsView*)pSpriteData)->unk40_8;
        height <<= ((SpriteBitsView*)pSpriteData)->unk40_8;
        tileX <<= ((SpriteBitsView*)pSpriteData)->unk40_8;
        tileY <<= ((SpriteBitsView*)pSpriteData)->unk40_8;
        if (((SpriteBitsView*)pSpriteData)->flipX) {
            width = -width;
            tileX = -tileX;
        }
        if (((SpriteBitsView*)pSpriteData)->flipY) {
            height = -height;
            tileY = -tileY;
        }

        if (!((SpriteQuadFlagsView*)&pFrameData[i])->swapX) {
            g_BattleSpriteQuadCorners[0].vx = tileX;
            g_BattleSpriteQuadCorners[1].vx = tileX + width;
            g_BattleSpriteQuadCorners[2].vx = tileX + width;
            g_BattleSpriteQuadCorners[3].vx = tileX;
        } else {
            g_BattleSpriteQuadCorners[0].vx = tileX + width;
            g_BattleSpriteQuadCorners[1].vx = tileX;
            g_BattleSpriteQuadCorners[2].vx = tileX;
            g_BattleSpriteQuadCorners[3].vx = tileX + width;
        }

        if (height > 0) {
            yMin = tileY;
            yMax = tileY + height;
        } else {
            yMin = tileY + height;
            yMax = tileY;
        }
        if (yMax < depth) {
            continue;
        }
        clip = 0;
        if (yMin < depth) {
            clip = depth - yMin;
        }
        if (height > 0) {
            tileY += clip;
            height -= clip;
        } else {
            tileY += clip;
            height += clip;
        }

        if (!((SpriteQuadFlagsView*)&pFrameData[i])->swapY) {
            g_BattleSpriteQuadCorners[0].vy = tileY;
            g_BattleSpriteQuadCorners[1].vy = tileY;
            g_BattleSpriteQuadCorners[2].vy = tileY + height;
            g_BattleSpriteQuadCorners[3].vy = tileY + height;
        } else {
            g_BattleSpriteQuadCorners[0].vy = tileY + height;
            g_BattleSpriteQuadCorners[1].vy = tileY + height;
            g_BattleSpriteQuadCorners[2].vy = tileY;
            g_BattleSpriteQuadCorners[3].vy = tileY;
        }

        RotAverage4(&g_BattleSpriteQuadCorners[0], &g_BattleSpriteQuadCorners[1], &g_BattleSpriteQuadCorners[2],
            &g_BattleSpriteQuadCorners[3], (long*)&pPrim->x0, (long*)&pPrim->x1, (long*)&pPrim->x3,
            (long*)&pPrim->x2, &zDepth, &flag);

        clip >>= ((SpriteBitsView*)pSpriteData)->unk40_8;
        if (height > 0) {
            tileY = pFrameData[i].texY;
            tileY += clip;
            texHeight = pFrameData[i].height;
        } else {
            tileY = pFrameData[i].texY;
            tileY -= clip;
            texHeight = pFrameData[i].height;
        }
        texHeight -= clip;
        texX = pFrameData[i].texX;
        texWidth = pFrameData[i].width;
        if (pPrim->x3 < pPrim->x0) {
            texX--;
            if (texX < 0) {
                texX = 0;
                texWidth--;
            }
        }
        setUVWH(pPrim, texX, tileY, texWidth, texHeight);
        addPrim(pOt, pPrim);
    } while (++i != ((SpriteQuadCountView*)pSpriteData)->frameCount);
}
#endif

















