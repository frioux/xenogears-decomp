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


// .sdata
s16 g_SpriteVramSlotRow;
s16 g_SpriteVramSlotXOffset;

// Tail of system/rendering (from SpriteNextVramSlot at file 0xFD30), on the same preset
// as the head; split so system/rendering keeps its name.
SVEC2* SpriteNextVramSlot(SVEC2* pDest, s32 amount) {
    SVEC2 pos;
    u16 offset;

    if (g_SpriteVramSlotXOffset + amount >= 0x41) {
        g_SpriteVramSlotXOffset = 0;
        g_SpriteVramSlotRow++;
        if (g_SpriteVramSlotRow >= 3) {
            g_SpriteVramSlotRow = 0;
        }
    }
    offset = g_SpriteVramSlotXOffset;
    pos.x = offset + 0x300;
    pos.y = g_SpriteVramSlotRow * 0x40 + 0x140;
    *pDest = pos;
    g_SpriteVramSlotXOffset = offset + amount;
    return pDest;
}

// Round 468 (re-measured 97.95% / 244 bytes, retail 244, 61 vs 61 insns; body unchanged, it
//    is still the best). The whole 38-line residual hangs off ONE coalesce in block 1: retail
//    5th insn is "addu v1,v1,v0" (the PLUS result takes the register of the freshly loaded u16
//    OFFSET pseudo), ours is "addu v0,v0,v1" (it takes the BASE register), so pAnimations ends
//    up in v0 instead of v1 and every later hand-out follows - the second chain needs a fresh
//    register (addu a1,... instead of retail in-place addu v0,v0,v1), pFrame lands in a1
//    instead of a0 (retail overwrites pFrames a0 in place), the parameter keeps t0 instead of
//    copying to a1, and the second division mirrors v0/v1. Fix that one coalesce and the rest
//    should fall in.
//    Measured this round, none better: mem_addr cast on BOTH chains - 97.79, same 61 insns,
//    base still wins; the in-place "pAnimations += *(u16*)(pAnimations + 2);" form (the lever
//    for pointer-variable bases) - 97.79, same stream; a NAMED u32 offset temp - 94.75 / 240
//    bytes, one insn short, so a named temp is the wrong direction; a chain through a separate
//    "u8* pAnimation" local, the lever b-pointer-local-holding-base spelling - 97.54, same
//    coalesce.
//    Already measured by earlier rounds and not to be retried: pZ pointer local, escaped 5th
//    argument (load-bearing, 240 -> 244), inline vs named second-division store (load-bearing),
//    source-order store shuffle, u8* pFrame declared first, cdk preset (97.12), and three
//    permuter runs (the last two found only pure copies).
// Round 469 re-measured: 97.95% / 244 bytes (retail 244), 61 vs 61 insns, so the body below is
//    still the best. Two more shapes measured this round, BOTH byte-identical to it (97.95 / 244),
//    so neither is a lead: (1) the ppOutZ = &pOutZ escape line moved AFTER the second division's
//    value = pFrame[1] * ... assignment (the mirrored product/pointer pair in residual (b) is
//    not a source-order question); (2) both chain sums written as pointer += (pAnimations +=
//    *(u16*)(pAnimations + 2), then pFrame = pAnimations + *(u16*)(pAnimations + 4)) - the
//    in-place form changes nothing here either. The whole residual is still the ONE entry
//    hand-out (pSpriteData t0 vs retail a1); next triage is the cc1 -da -dl local-alloc qty
//    list, not another shape.
// Round 470 re-measured 97.95% / 244 bytes (retail 244), 61 vs 61 insns: body below is still the best. NEW this round, the last cheap axis is closed too: writing both chains BASE-FIRST ((u8*)(pAnimations + *(u16*)(pAnimations + 2))) instead of offset-first is BYTE-IDENTICAL at 97.95, so the addu operand order (retail dst = the dying OFFSET pseudo, ours = the BASE) is not a source-order question - SSA canonicalises the operands. See the levers.md entry a-pluss-result-and-a-loads-dest-both-take-the-dying-base-register, which parks this function.
// Round 640 re-measured 97.95% / 244 bytes (retail 244), 61 vs 61 insns: body still the best.
//    Residual is the ONE coalesce that levers.md parks this function on
//    (a-pluss-result-and-a-loads-dest-both-take-the-dying-base-register): retail chain 1 is
//    'addu v1,v1,v0 / lhu v0,4(v1)' (dest = the dying u16 OFFSET, the base register freed and
//    reused by the next load's dest), ours is 'addu v0,v0,v1 / lhu v1,4(v0)'. Everything after
//    rotates from it: the parameter copy target (retail 'move a1,a0', ours 'move t0,a0'), pFrame
//    gets a fresh a1 where retail overwrites pFrames in place ('addu a0,v0,a0'), and the second
//    division mirrors v0/v1. Note this body is at retail's EXACT size and instruction multiset,
//    so it is a pure hand-out, not a structure or preset question. Every spelling axis in the
//    notes above was already measured dead (offset-first vs base-first byte-identical, named
//    offset temp one insn SHORT at 94.75, separate chain local 97.54, in-place += 97.79, cdk
//    97.12, three permuter runs).
// Round 660 re-measured 97.95% / 244 bytes (retail 244), 61 vs 61 insns: body below is still the
//    best. NEW this round: (1) both hops written base-inline
//    (pFrame = (u8*)pPackage->pAnimations + ((u16*)pPackage->pAnimations)[1]; then
//    pFrame = pFrame + ((u16*)pFrame)[2];), i.e. two fresh sum pseudos with the package field
//    read twice - 97.79 / 244, both sums take a FRESH caller-saved register (a1), still not
//    retail's offset register, so re-reading the base is not the answer either; (2) re-confirmed
//    the named u32 offset temp at 94.84 / 240 bytes / 60 insns, one instruction SHORT - with the
//    temp the parameter copy 'move a1,a0' disappears entirely, which is why that shape can never
//    link. Residual unchanged, now measured from both sides: retail coalesces each hop's sum with
//    the just-loaded u16 OFFSET ('addu v1,v1,v0' / 'lhu v0,4(v1)' / 'addu v0,v0,v1'), ours
//    coalesces hop 1 with the BASE and hop 2 with neither, and the whole 38-line rotation
//    (parameter copy target a1 vs t0, pFrame a0 vs a1, the second division's v0/v1 mirror)
//    follows. See levers.md a-pluss-result-and-a-loads-dest-both-take-the-dying-base-register.
// Round 681 re-measured: 97.95% / 244 bytes / 61 insns (retail's exact size, identical instruction multiset), body unchanged, still the best. No new spelling tried on purpose: levers.md a-pluss-result-and-a-loads-dest-both-take-the-dying-base-register parks this function and rounds 468/469/470/640/660 closed the axes (operand order byte-identical, named u32 offset temp 240 bytes one insn short, chain local, base-inline two fresh sums 97.79, cdk). NEW this round: hop 2's sum does not even take the base in our body (addu a1,v0,v1, a FRESH a1) while hop 1 ties to the base, and retail ties BOTH to the offset pseudo - so the destination is the allocator's in both blocks, and 'tie it to the other operand' is not expressible; combined with the parameter copy (retail a1 with v0/v1 free, sibling func_8001F6B0 t1 with v0/v1/a1/a2 free) this unit's two originals disagree in both directions on preference. Next real step is the cc1 -da -dl local-alloc qty list, not another shape.
// Round 725 re-measured live: 97.95% / 244 bytes / 61 insns = retail's EXACT size and instruction
//    multiset, 38 differing lines, all register names. Residual unchanged and already parked by
//    levers.md a-pluss-result-and-a-loads-dest-both-take-the-dying-base-register: retail sums each
//    hop in the DYING operand's register (addu v1,v1,v0 with v1 the just-loaded u16 offset, then
//    addu v0,v0,v1) and contracts pFrames into pFrame (addu a0,v0,a0); this body puts hop 1's sum
//    on the BASE (addu v0,v0,v1), hop 2's on a FRESH a1 and pFrame in a1 as well.
//    NEW MEASURED THIS ROUND, preset closed for good on this function: gcc-2.7.2 -O3 97.95,
//    gcc-2.7.2-cdk-psx -O2 97.95, gcc-2.7.2 -G0 97.95 - every variant byte-identical to the unit
//    preset, so the hand-out is not a compiler-version, -O or -G question here.
//    NEW OBSERVATION, and it is the useful one: this unit's TWO unmatched stubs diverge from retail
//    in the SAME place - the parameter copy target. Retail copies the incoming a0 for func_8001F5BC
//    to a1 and for func_8001F6B0 to t1; this cc1 puts BOTH copies in t0, because global_alloc hands
//    the register retail gave the parameter (a1 / t1) to the pFrame chain (func_8001F5BC) or to the
//    pCurRenderFramesData load (func_8001F6B0) instead. One cc1 property, two bodies, so it is the
//    allocator stream and not a spelling of either function.
//    NOT retried (already measured dead by rounds 468/469/470/640/660/681): operand order
//    byte-identical, mem_addr cast on both chains 97.79, in-place pointer += 97.79, separate chain
//    local 97.54, named u32 offset temp 94.84 / 240 / 60 insns (one SHORT, cannot link), base-inline
//    two fresh sums 97.79, three permuter runs.
// Round 734 re-measured live: 97.95% / 244 bytes / 61 insns = retail's exact size and instruction
//    multiset, 38 differing lines, body unchanged and still the best. Read off the diff this round: the
//    first difference is already the hop-1 sum's destination (retail `addu v1,v1,v0` reuses the loaded
//    u16 offset's register, ours `addu v0,v0,v1` reuses the base) and the parameter copy (a1 vs t0) is a
//    later row of the same rotation, not its cause - so the entry copy cannot be attacked first.
// PARK 97.95% (244 bytes = retail's exact 61 insns; 38 differing lines; round 725).
#ifndef NON_MATCHING
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/rendering_b", func_8001F5BC);
#else
void func_8001F5BC(SpriteData* pSpriteData, s32 unusedIndex, s32* pOutX, s32* pOutY, s32* pOutZ) {
    u8* pFrame;
    s32 index;
    SpriteAnimPackage* pPackage;
    u8* pAnimations;
    u16* pFrames;
    s32** ppOutZ;
    s32 value;

    pPackage = pSpriteData->pVramData;
    pFrames = pPackage->pFrames;
    pAnimations = pPackage->pAnimations;
    pAnimations = *(u16*)(pAnimations + 2) + pAnimations;
    pFrame = *(u16*)(pAnimations + 4) + pAnimations;

    index = pFrame[4];
    if (index != 0) {
        index--;
    }
    if (pFrames[index] < index) {
        index = 0;
    }
    pFrame = (u8*)(((u16*)((u8*)pFrames + 2))[index] + (mem_addr)pFrames);

    *pOutY = pFrame[3] * pSpriteData->scale / 0x1000;
    ppOutZ = &pOutZ;
    value = pFrame[1] * pSpriteData->scale / 0x1000;
    **ppOutZ = value;
    *pOutX = pFrame[2] * pSpriteData->scale / 0x1000;
}
#endif













/* Best attempt: 96.50%. UPDATE: this C scores 97.12% under gcc-2.7.2-cdk-psx,
   so the preset is not the answer; the miss is the allocator. Round r12: cdk is
   ruled out for the whole unit -- under gcc-2.7.2-cdk-psx SpriteDrawFrameKeepTop and
   SpriteDrawFrameKeepBottom (both matched at 100% under 2.7.2) drop to 88.57%,
   SpriteEnsureDirTransforms to 97.14%, and SpriteDrawFrame/SpriteAnimPackageTestFlag8000/SpriteNextVramSlot fail
   to compile at all.
   Instruction stream is identical; only the temp
   assignment differs (original: pSpriteData->t1, texPageBits->a3, color->a1,
   pFrameData->a0, i->t0; this C: t0, a3, a1, v1, a0). Reordering the locals has
   no effect at all (re-confirmed). The sprite reaching t1 rather than a3 is the
   whole difference: a0 goes to the flags word, so the parameter has to be copied
   out of its incoming register.
   Round 3 (session 4) tried 18 more source shapes and every preset: gcc-2.6.0
   -O2 95.00, -O3 95.00 (2.7.2 and cdk), -G0 does not build; the shapes
   (pre-shifted texPageBits, tied srl/andi, pointer-increment loop, pPackage and
   pBase temps, u16/s32 types, an extra `type` temp, no texPage local) all land
   79-96.5. Clue for the next attempt: a2 is NEVER used in the original, so its
   block 1 held one more block-local pseudo than any shape tried here -- that is
   what would push the parameter out to t1.
*/
/* Best attempt: 97.38% (was 96.50). Two permuter edits in the body below are
   load-bearing and look gratuitous -- keep both:
     1. `color = flags;` then `texPageBits = (color >> 5) & 7;` (96.50 -> 97.38).
     2. `do { texPageBits--; } while (0);` (96.50 -> 97.12): the extra block
        scope is what puts texPageBits in a3, the original's register.
   The instruction stream is identical; the remaining delta is a 3-cycle of the
   live values. Original: param t1, color a1, texPageBits a3, pFrameData a0,
   i t0, shift temp v1, a2 free. Ours: param t0, color a1, texPageBits a3,
   pFrameData v1, i a0, shift temp a2, t1 free. a0 is the induction pointer on
   both sides and the value load order matches, so this is the allocator only.
   Two permuter runs from score 115: 115 -> 105, then no gain in 867 iterations.
   Re-tried by hand this round, none better: u32 i (97.38), i declared before
   pFrameData (97.38), pFrameData pointer local in the loop (97.38), loop guard
   read once and ++i in the body (97.38), `i < bound` (91.95), pFrameData
   assigned before tex (85.20). gcc-2.7.2-cdk scores 97.12, so not the preset.
   Round 442 re-measured the park at 97.38 / 160 bytes (both sides) and tried the
   one axis the note above had not: the shift/mask. `texPageBits = color >> 5;
   texPageBits &= 7;` as TWO statements reproduces retail's in-place
   `srl a3,a0,5 / andi a3,a3,7` (the single-expression form always leaves the srl
   in a temp: `srl v0,a0,5 / andi a3,v0,7`), but it hands the shifted value a3 and
   then gcc emits a `move a0,v1` copy of pFrameData and the loop counter moves to
   a1: 95.50% / 164 bytes, one instruction too long. Declaring texPage inside the
   loop is byte-identical to declaring it at the top (97.38 / 160). So the
   shift-result temp is FED by the allocator, not by the spelling: it disappears
   only in the body where the whole 4-cycle is already retail's.
*/
// Round 468 re-measured: still 97.38% / 160 bytes (retail 160), 40 vs 40 insns, so the body
//    below is still the best. TWO residuals, and the first one sits on the same hand-out as the
//    second: (1) srl dest - retail "srl a3,a0,0x5 / andi a3,a3,7" (the shift result lands in
//    texPageBits own register), ours "srl v0,a0,0x5 / andi a3,v0,7"; the two-statement form
//    fixes exactly this but measures 95.50 / 164 (round 442), not a win on its own. (2) the loop
//    rotation follows from ONE coalesce: ours lands the pCurRenderFramesData load dest in the
//    DEAD ADDRESS register ("lw v1,48(v1)" after "lw v1,32(t1)"), so pFrameData is v1, i takes
//    the freed a0 and the shift temp a2; retail keeps that load dest in a0 (the register the
//    flags word freed) and i in t0, with v1 the shift temp. Break that load-dest coalesce and
//    all of (2) falls in.
//    Measured this round, NOT better: a named
//    "SpriteDataI1* pBase = pSpriteData->pBase; pFrameData = pBase->pCurRenderFramesData;" pair
//    (byte-identical 97.38 / 160, coalesced away) and moving the pFrameData assignment above
//    the color load (97.12 / 160: color then takes a0 and i takes t1). Round 455 had already
//    measured three per-iteration/coalesced copies dead at the same 97.38. Preset ruled out
//    (cdk 97.12, and cdk breaks this units matched functions).
// Round 469 re-measured 97.38% / 160 bytes (retail 160), 40 vs 40 insns: body still the best.
//    NEW MEASUREMENT: the two-statement shift (texPageBits = color >> 5; then texPageBits &= 7;)
//    scores 95.50% / 164 bytes / 41 insns - it does give retail in-place srl a3,a0,5 / andi
//    a3,a3,7 AND puts pFrameData in retail a0, but the pCurRenderFramesData load dest still
//    coalesces into the dying base (`lw v1,48(v1)`) so cc1 inserts a `move a0,v1` in the loop
//    preheader: one instruction too many. So both residuals are ONE blocker, the load-dest
//    coalesce with the dead pBase register; every spelling that removes it also adds the copy.
//    The next attempt should target that coalesce (keep pBase live past the load, or make the
//    load dest a fresh pseudo), not the shift.
// Round 470 re-measured 97.38% / 160 bytes (retail 160), 40 vs 40 insns: body still the best. NEW this round, closes the last combination: the two-statement shift (texPageBits = color >> 5; texPageBits &= 7;) PLUS a named SpriteDataI1* pBase local measures 95.50 / 164 with retail in-place srl a3,a0,5 / andi a3,a3,7 and pFrameData in a0, but the loop preheader still gains 'move a0,v1' because the pCurRenderFramesData load dest coalesces onto the dead pBase register - identical to the two-statement run without pBase (round 469), so the copy is not a source-order question. See the levers.md entry a-pluss-result-and-a-loads-dest-both-take-the-dying-base-register.
// Round 640 re-measured 97.38% / 160 bytes (retail 160), 40 vs 40 insns: body still the best, and
//    the TWO residuals are one cause, the load-dest coalesce of the levers.md entry
//    a-pluss-result-and-a-loads-dest-both-take-the-dying-base-register. Retail: 'lw v1,32(t1)'
//    (pBase) then 'lw a0,48(v1)' - the load dest takes the register the FLAGS WORD freed, leaving
//    v1 free for the 'sll v1,a3,5' and i in t0. Ours: 'lw v1,48(v1)' - the dest coalesces onto the
//    dying base register, so pFrameData is v1, i moves to a0, the sll temp takes a2, and the
//    shift's own dest is a temp ('srl v0,a0,5 / andi a3,v0,7' against retail in-place
//    'srl a3,a0,5 / andi a3,a3,7'). Exact size and instruction multiset on both sides, so this is
//    a hand-out, not a structure or preset question. Measured dead in the notes above and by
//    rounds 442/468/469/470: two-statement shift gives retail's srl AND pFrameData in a0 but adds
//    a preheader 'move a0,v1' (95.50 / 164), named pBase local byte-identical, statement-order
//    swaps 97.12 and 85.20, cdk 97.12, two permuter runs from 115 -> 105 then nothing.
// Round 660 re-measured 97.38% / 160 bytes (retail 160), 40 vs 40 insns: body below is still the
//    best. NEW this round: (1) the frames pointer BLOCK-SCOPED in a { } around the for loop (a
//    local-alloc block-local qty) is byte-identical at 97.38 / 160, the 'lw v1,48(v1)' load-dest
//    coalesce unchanged, so that hand-out is not a block-scope question; (2) a
//    'pCur->texPage ... pCur++;' pointer walk instead of the indexed body measures 94.80 / 164 /
//    41 insns - one instruction too long, so the indexed form is the right source. Residual
//    unchanged: the pCurRenderFramesData load dest coalesces onto the dying pBase register
//    (retail 'lw a0,48(v1)' = the register the flags srl freed, ours 'lw v1,48(v1)'), and the
//    whole 4-cycle follows - levers.md a-pluss-result-and-a-loads-dest-both-take-the-dying-base-register.
// Round 681 re-measured: 97.38% / 160 bytes / 40 insns (retail's exact size, identical instruction multiset), body unchanged, still the best. No new spelling tried on purpose: levers.md a-pluss-result-and-a-loads-dest-both-take-the-dying-base-register already parks this function, and rounds 442/468/469/470/660 measured the axes (two-statement shift +- named pBase, block-scoped frames pointer, pCur pointer walk, statement order, cdk). NEW this round, closing source-level register preference as the explanation: retail hands the parameter copy t1 here with v0/v1/a1/a2 all free, while sibling func_8001F5BC gets a1 for the same copy with v0/v1 free, so this unit's two original bodies disagree in both directions and no ordering of the C produces both. Next real step is the cc1 -da -dl local-alloc qty list, not another shape.
// Round 725 re-measured live: 97.38% / 160 bytes / 40 insns = retail's EXACT size and instruction
//    multiset, 38 differing lines, all register names. Residual unchanged and already parked by
//    levers.md a-pluss-result-and-a-loads-dest-both-take-the-dying-base-register: retail keeps the
//    pCurRenderFramesData load's dest in a0 (the register the flags word freed), i in t0 and the
//    sll temp in v1; this body's load dest lands on the dying pBase register (lw v1,48(v1)), so
//    pFrameData is v1, i takes a0 and the sll temp takes a2.
//    NEW MEASURED THIS ROUND, one full scored run: dropping the pPackage local and writing
//    tex = ((SpriteAnimPackage*)pSpriteData->pVramData)->tex; is BYTE-IDENTICAL (97.38 / 160 / 40,
//    38 differing lines), so the pVramData load's block-local qty is not what pushes pFrameData off
//    a0 - pPackage coalesced away either way.
//    NEW OBSERVATION (shared with func_8001F5BC, see its note): both of this unit's unmatched stubs
//    differ from retail at the parameter copy - retail copies the incoming a0 to t1 here and to a1
//    in func_8001F5BC, this cc1 puts both copies in t0 because global_alloc gives the parameter's
//    retail register to the pCurRenderFramesData load / the pFrame chain instead. One allocator
//    property across two independent bodies, so it is the cc1 stream, not either function's C.
//    NOT retried (rounds 442/468/469/470/660/681): two-statement shift 95.50 / 164, two-statement
//    shift + named pBase 95.50 / 164, named pBase local byte-identical, block-scoped frames pointer
//    byte-identical, pCur pointer walk 94.80 / 164 / 41, statement-order swaps 97.12 and 85.20,
//    u32 i 97.38, cdk 97.12, two permuter runs.
// Round 734 re-measured live: 97.38% / 160 bytes / 40 insns, body unchanged, still the best. NEW dead
//    axis this round: `s16 texPageBits` is 95.25 / 160 / 40 (44 differing lines, every hand-out moves).
//    The two-statement shift was re-measured live at 95.50 / 164 / 41 and its extra instruction is now
//    identified: the loop's giv init `move a0,v1` exists ONLY because pFrameData sits in v1 (the dying
//    pBase register) instead of retail's a0 - it is the same load-dest coalesce, not a separate cost, so
//    that shape cannot be rescued by statement order and stays a row below the one-statement body.
// PARK 97.38% (160 bytes = retail's exact 40 insns; 38 differing lines; round 725).
#ifndef NON_MATCHING
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/rendering_b", func_8001F6B0);
#else
void func_8001F6B0(SpriteData* pSpriteData) {
    SpriteFrameData* pFrameData;
    u32 flags;
    u32 color;
    u32 texPageBits;
    u16 texPage;
    s32 i;
    SVEC2 tex;
    SpriteAnimPackage* pPackage;

    flags = *(u32*)((u8*)pSpriteData + 0x3C);
    if ((flags & 3) != 1) {
        return;
    }

    color = flags;
    texPageBits = (color >> 5) & 7;
    if (texPageBits != 0) {
        do { texPageBits--; } while (0);
    }
    pPackage = pSpriteData->pVramData;
    tex = pPackage->tex;
    color = *(u32*)&pSpriteData->red;
    pFrameData = pSpriteData->pBase->pCurRenderFramesData;
    for (i = 0; i != (*(u8*)((u8*)pSpriteData + 0x40) >> 2); i++) {
        texPage = pFrameData[i].texPage;
        pFrameData[i].colorAndCode = color;
        pFrameData[i].texPage = (texPage & 0xFF9F) | (texPageBits << 5);
    }
}
#endif













void SpriteApplyDirTransforms(SpriteData* pSpriteData, s32 index, SpriteAnimPackage* pAnimPackage) {
    u16* pFrameOffsets;
    u8* pBlock;
    u8* pEntry;
    u8 flags;
    u8 unkFlag;
    u32 count;
    u8 entryFlags;
    s16 rotZ;
    s32 dir;
    s32 i;

    pFrameOffsets = pAnimPackage->pFrames;
    // mem_addr arithmetic: the plain pointer form reassigns the base register (99.85%)
    pBlock = (u8*)(pFrameOffsets[index] + (mem_addr)pFrameOffsets);
    flags = *pBlock;
    i = 0;
    unkFlag = flags & 0x80;
    count = flags & 0x3F;
    pEntry = pBlock + (count * 2 + 4);
    if (count != 0) {
        for (;;) {
            entryFlags = *pEntry;
            if (entryFlags & 0x80) {
                pEntry++;
                if (entryFlags & 0x40) {
                    dir = entryFlags & 7;
                    if (pSpriteData->pBase->pDirTransforms == 0) {
                        pSpriteData->pBase->pDirTransforms = HeapAlloc(sizeof(SpriteDirectionTransforms), 0);
                        SpriteClearDirTransforms(pSpriteData);
                    }
                    // (dir + arr) keeps retail's offset-first addu; dirTransforms[dir] reverses it
                    if (entryFlags & 0x20) {
                        (dir + pSpriteData->pBase->pDirTransforms->dirTransforms)->translationX = *pEntry++;
                        (dir + pSpriteData->pBase->pDirTransforms->dirTransforms)->translationY = *pEntry++;
                    }
                    if (entryFlags & 0x10) {
                        rotZ = *pEntry++ << 4;
                        (dir + pSpriteData->pBase->pDirTransforms->dirTransforms)->rotationZ = rotZ;
                    } else {
                        (dir + pSpriteData->pBase->pDirTransforms->dirTransforms)->rotationZ = 0;
                    }
                } else {
                    if (entryFlags & 1) {
                        pEntry++;
                    }
                    if (entryFlags & 2) {
                        pEntry++;
                    }
                }
            } else {
                if (unkFlag != 0) {
                    pEntry += 2;
                }
                i++;
                if (i == count) {
                    break;
                }
                pEntry += 3;
            }
        }
    }
}

// Animation frame and tile data stuff
void SpriteApplyFrameDirTransforms(SpriteData* pSpriteData, s32 index, SpriteAnimPackage* pAnimPackage) {
    u8* pFrames;
    u8* pBlock;
    u8* pEntry;
    u16 header;
    u8 flags;
    u8 unkFlag;
    u32 count;
    u8 entryFlags;
    s32 dir;
    s32 i;
    s16 rotZ;
    VECTOR vec; /* unused: retail keeps these 0x10 stack bytes */

    pFrames = pAnimPackage->pFrames;
    header = *(u16*)pFrames;
    if (index < (header & 0x1FF) + 1) {
        if (header & 0x8000) {
            SpriteApplyDirTransforms(pSpriteData, index, pAnimPackage);
            return;
        }
        pBlock = (u8*)((mem_addr)((u16*)pFrames)[index] + (mem_addr)pFrames);
        flags = *pBlock;
        i = 0;
        unkFlag = flags & 0x80;
        count = flags & 0x3F;
        pEntry = pBlock + (count * 4 + 6);
        if (count != 0) {
            for (;;) {
                entryFlags = *pEntry;
                if (entryFlags & 0x80) {
                    pEntry++;
                    if (entryFlags & 0x40) {
                        if (pSpriteData->pBase->pDirTransforms == 0) {
                            pSpriteData->pBase->pDirTransforms = HeapAlloc(sizeof(SpriteDirectionTransforms), 0);
                            SpriteClearDirTransforms(pSpriteData);
                        }
                        dir = entryFlags & 7;
                        if (entryFlags & 0x20) {
                            (dir + pSpriteData->pBase->pDirTransforms->dirTransforms)->translationX = *pEntry++;
                            (dir + pSpriteData->pBase->pDirTransforms->dirTransforms)->translationY = *pEntry++;
                        }
                        if (entryFlags & 0x10) {
                            rotZ = *pEntry++ << 4;
                            (dir + pSpriteData->pBase->pDirTransforms->dirTransforms)->rotationZ = rotZ;
                        } else {
                            (dir + pSpriteData->pBase->pDirTransforms->dirTransforms)->rotationZ = 0;
                        }
                    } else {
                        if (entryFlags & 1) {
                            pEntry++;
                        }
                        if (entryFlags & 2) {
                            pEntry++;
                        }
                    }
                } else {
                    if (unkFlag != 0) {
                        pEntry += 2;
                    }
                    i++;
                    if (i == count) {
                        break;
                    }
                    pEntry += 3;
                }
            }
        }
    }
}
