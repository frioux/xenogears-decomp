#include "common.h"
#include "psyq/libgpu.h"
#include "battle/battle_work.h"
#include "battle/actor.h"

// Packages the panel list built at gfx+0x46A0 holds; BattleAddSpriteColumnPrimLists
// adds all of them every frame.
#define BATTLE_PANEL_LIST_PACKAGE_COUNT 20
// Steps a move advances per frame: BattleInitPanelMove queues this many, each adding
// xStep / yStep to the sprite's offsets.
#define BATTLE_MOVE_STEPS_PER_FRAME 6

// The colour ramp the pulse triangles fade along: the whole word is stepped,
// the low byte is the shade written into the triangle vertices.
typedef union {
    /* 0x0 */ s32 value;
    /* 0x0 */ u8 level;
} BattleColorRamp;

// g_BattlePulseTrianglePrims: the eight POLY_G3 triangles BattleInitPulseTriangles
// builds, then the ramp and flags BattleUpdateRotationBuffer pulses them with.
typedef struct {
    /* 0x00 */ POLY_G3 prims[8];
    /* 0xE0 */ BattleColorRamp fade;
    /* 0xE4 */ u8 firstPrim; // index of the first triangle drawn this frame
    /* 0xE5 */ u8 fading;    // 1 while fading down, 0 while fading up
    /* 0xE6 */ u8 enabled[4];
} BattlePulseWork; // Size: 0xEA

// Partial view of the packet prim pool g_BattleGraphicsWork->pPacketPrims points at
// (BATTLE_PACKET_PRIM_POOL_SIZE bytes): the prim index each list of POLY_FT4s is
// drawn at, and the flag gating the four blocks at +0x0.
typedef struct {
    /* 0x000 */ POLY_FT4 prims[0x29];
    /* 0x668 */ u8 ft4PrimIndex;  // prim index of the blocks at +0x0/+0x50/+0xA0/+0xF0
    /* 0x669 */ u8 pending;       // while set, the four blocks at +0x0 have prims to add
    /* 0x66A */ u8 pairPrimIndex; // prim index of the lists at +0x280/+0x2D0/+0x320/+0x370
    /* 0x66B */ u8 pairPrimsPending; // while set, the pair lists and the menu cell list are added
    /* 0x66C */ u8 cellPrimIndex;  // prim index the cell prims were built at
    /* 0x66D */ u8 labelDrawn;     // set once the cell drew its label string
    /* 0x66E */ u8 digitCount;     // digits written into that bank
    /* 0x66F */ u8 numberPrimsPending; // while set, the cell's number prims are added
} BattlePacketPrims; // Size: 0x670

// Partial view of the sprite column draw buffer g_BattleSpriteColumnWork points at
// (0x5DA4 bytes, allocated by BattleAllocDrawBuffer). 0x0000-0x5D70 is prim data:
// one area per prim list, 0x50 bytes per package of that list, in the order the
// lists were laid out. Each list's package count and prim start are then read from
// a pair at 0x5D70 (the 0x4CE0 list and the 20-package panel list have their own),
// plus the counter that gates the 0x4CE0 list. A list's count and start are indexed
// independently: the lists are appended in a different order than declared here.
typedef struct {
    /* 0x0000 */ u8 unk0[0x3C0];
    /* 0x03C0 */ u8 unk3C0[0x960];
    /* 0x0D20 */ u8 unkD20[0x280];
    /* 0x0FA0 */ u8 unkFA0[0x780];
    /* 0x1720 */ u8 unk1720[0xE10];
    /* 0x2530 */ u8 unk2530[0xD70];
    /* 0x32A0 */ u8 unk32A0[0x820];
    /* 0x3AC0 */ u8 unk3AC0[0x370];
    /* 0x3E30 */ u8 unk3E30[0x50];
    /* 0x3E80 */ u8 unk3E80[0x550];
    /* 0x43D0 */ u8 unk43D0[0x2D0];
    /* 0x46A0 */ u8 unk46A0[0x640];
    /* 0x4CE0 */ u8 unk4CE0[0x190];
    /* 0x4E70 */ u8 unk4E70[0x140];
    /* 0x4FB0 */ u8 unk4FB0[0xF0];
    /* 0x50A0 */ u8 unk50A0[0x140];
    /* 0x51E0 */ u8 unk51E0[0xA0];
    /* 0x5280 */ u8 unk5280[0x140];
    /* 0x53C0 */ u8 unk53C0[0x190];
    /* 0x5550 */ u8 unk5550[0xF0];
    /* 0x5640 */ u8 unk5640[0x640];
    /* 0x5C80 */ u8 unk5C80[0xF0];
    /* 0x5D70 */ u8 packageCount[0x13]; // packages each list holds
    /* 0x5D83 */ u8 primStart[0x13];    // prim index each list was built at
    /* 0x5D96 */ u8 animPackageCount;   // package count of the 0x32A0 list
    /* 0x5D97 */ u8 animPrimStart;      // prim index of the 0x32A0 list
    /* 0x5D98 */ u8 panelPrimStart;     // prim index of the 20-package 0x46A0 list
    /* 0x5D99 */ u8 unk5D99[0x7];
    /* 0x5DA0 */ u8 listPrimStart;      // prim index the 0x4CE0 list was built at
    /* 0x5DA1 */ u8 listPackageCount;   // packages that list holds
    /* 0x5DA2 */ u16 columnCounter;     // frames the 0x4CE0 list has been drawn for
} BattleSpriteColumnWork; // Size: 0x5DA4

// the slot's display value, one 8-byte record per slot
typedef struct {
    /* 0x0 */ u8 value;
    /* 0x1 */ u8 unk1[7];
} BattleSlotDisplayValue; // Size: 0x8

extern u8 g_DebugPageIndex;
extern u8 *g_BattleGraphicsWork;
extern u8 g_BattleDisplayMode;
extern u8 g_BattleFrameDrawSuppressed;
extern u8 *g_BattleCurOT[];
extern s32 g_BattleRenderString;
extern BattlePrimPool *g_BattlePrimPool;
extern s32 g_BattlePrimStartIndex;
// the same object as g_BattlePrimStartIndex, declared as an array so cc1 2.6.0 holds
// its address in a register across a call (a scalar extern is rematerialised).
extern s32 g_BattlePrimStartIndexTable[] __asm__("g_BattlePrimStartIndex");
extern void *g_BattleSpriteArchive;
extern BattleWork *g_BattleDisplayState;
extern BattlePulseWork *g_BattlePulseTrianglePrims;
extern u16 g_BattleSlotScreenOrigins[];
extern u8 g_BattleSlotPageIndex;
extern u8 g_BattleActorCharIds[];
extern BattleSpriteColumnWork *g_BattleSpriteColumnWork;
extern u8 g_BattleSlotActorIds[];
extern u8 g_BattleSlotFlags[];
extern BattleSlotDisplayValue g_BattleSlotDisplayValue[];
// the per-slot table family (stride 0x170) seen from the slot's value pair:
// D_800CCDC4 is the slot's current value, D_800CCDC6 the value it is filled to
// the same object, read through a volatile lvalue: retail re-reads it (and so
// re-derives the whole prim address) before every store
extern volatile s32 g_BattlePrimStartIndexVolatile __asm__("g_BattlePrimStartIndex");
extern BattleTableEntry D_800CCDC4[];
extern BattleTableEntry D_800CCDC6[];
// the same table family seen from its other fields: the entry's +0x50 word and the
// two +0xA8 words, indexed 0xB8 words apart (the 0x170-byte stride)
extern u16 g_BattleSlotEntries[];
extern u16 D_800CCD6C[];
extern u16 D_800CCD6E[];
extern s16 g_BattleSlotCountdownTimers[];
extern BattleSlotGraphics *g_BattleSlotGraphics[];

extern u8 g_BattlePrimBuffer[];
extern volatile u8 g_BattleTextSlotVisible[];
extern volatile u8 g_BattleTextSlotFlags[];

extern s32 func_8002675C(void *pDir, s32 index, void *pPrims, s32 context, s16 x, s16 y, s16 scale);
extern void BattleSetPolyFT4RectH13(POLY_FT4 *p, u16 x, s16 y, u8 u, u8 v, u8 dx);
extern void BattleAddPrimListToOT(u8 *pDest, s32 packageCount, s32 primStart);
extern void BattleRenderActorSplitDigitPanel(s32 index, u8 arg1);
extern void BattleRenderActorStatDigits(s32 index, u8 arg1);
extern s32 func_80072F38(s32 index, u8 arg1);
extern void BattleRenderActorValueDigits(s32 index);
extern s32 func_80025FA8(void *pDir, s32 id, u8 *pPrim, s32 context, u16 x, u16 y, u16 u, u16 v, u16 w);

/*
89.56%, retail's EXACT size and instruction count (201 insns, 804 bytes = 0x4074..0x4398),
so nothing is missing from the body: the residual is register allocation across the six
loops plus three load-order/operand-order spots.
THE OLD NOTE'S OFFSETS WERE WRONG BY 0x10 and the old body did not compile. maspsx
renders an out-of-range displacement as `lui $at,1; addu $at,base,$at; lbu rt,-0x7AC3($at)`,
i.e. imm 0x853D sign-extended -0x7AC3, so retail's four bytes are 0x853C..0x853F
(= off3 + 0x835C + 0x1E0..0x1E3, the last four bytes of each 0x1E4-byte entry), NOT
0x852C..0x852F. And g_BattleDisplayState is a BattleWork pointer now, so the old
`g_BattleDisplayState[0x97]` park was a compile error: measured parks in this file must be
re-unparked and re-measured, never trusted.
What the body is now (all of it improved over the old park): typed BattleWork fields
(primRowCount/primRowStart, valueSpriteCount/valueSpritePrimStart, statSpriteCount,
statDigitPrimStart, actorSprite*, BATTLE_SLOT_CHARACTER_NONE); `pOT = g_BattleCurOT` as a
local for the LAST loop only, which reproduces retail's hoist of &g_BattleCurOT into $s4
(`lui/addiu s4` in the preheader, `lw a0,0(s4)` / `lw v1,0x30(s4)` in the body) - do not
"simplify" it back to g_BattleCurOT[0], that is what lost the s4 slot; `off + (u32)
g_BattleGraphicsWork` offset-first for the addu order; case 2 adds the 0xA0 to the case-1
pointer LAST (`... + gfx) + 0xA0`), which retail also does.
Residual, all allocation (nothing structural left):
The five call loops, as retail runs them: (1) primRowCount iterations of AddPrim into
g_BattleCurOT[0] + 4 of the 0x10-stride prim at gfx + 0x908 indexed by
(primRowStart + i * 2) * 0x10; (2) FOUR (not three) BattleAddPrimListToOT at
gfx + 0x2E08 + i * 0x320 with the byte run at state + i + 0x74 / + 0x84, which is the
three panels plus the 1.0-scale one (panelPackageCounts / panelPrimStart / then
scaledPanelPackageCount / scaledPanelPrimStart) - that is why the header's 3-long arrays
have to be walked with a byte pointer here; (3) three 0x1E4-stride entries, gated by
state + i + 0xCC, a switch on the byte at gfx + off3 + 0x853D into the atlas at
off3 + 0x835C (+ 0xA0 for case 2), then the draw at gfx + 0x6008 + i * 0x140 with
valueSpriteCount[i] / valueSpritePrimStart[i]; (4) the optional actorSpriteActive draw at
gfx + 0x9C8; (5) three draws at gfx + 0x3A88 + i * 0xC80 with statSpriteCount[i] /
statDigitPrimStart[i]; (6) three entries at 0x1C / 0x50 / 0x1E0 strides, skipping those
whose g_BattleSlotActorIds[i * 0x1C] is BATTLE_SLOT_CHARACTER_NONE, and the AddPrim whose
index is (i * 2 + pOT[0xC]) * 36 + 0x740 (0x30 bytes into g_BattleCurOT is the ctx).
(1)-(6) above are allocation-only residuals:
(1) retail's saved-register plan is loop1 i=s0; loop2 i=s0 off=s1; loop3 i=s0 off=s2
    off3=s1 0x835C=s3; loop5 i=s0 off=s1; loop6 i=s0 off=s2 off2=s1 off3=s3 pOT=s4.
    This body rotates off/off2/off3 through s1/s2/s3 differently in loops 3 and 6 (retail
    gives the FIRST-declared the HIGHER register there), which is what carries most of the
    92 differing lines.
(2) loop 1's `lbu` of primRowStart lands in $v1 here (reusing the state pointer's
    register) where retail puts it in $a1 and keeps state in $v1; base-first vs
    constant-first spelling of the same expression does not change it.
(3) loop 6's `state + i` addus come out index-first here (`addu v1,s0,a2`) vs retail's
    `addu v1,a2,s0`. Writing the byte reads as `*(u8 *)((u8 *)g_BattleDisplayState + i +
    0xCC)` instead of subscripts bought 0.1 (89.46 -> 89.56); it is the only lever that
    moved the number.
Tried and measured, do not repeat: the old base-first `g_BattleGraphicsWork + off` spelling
(89.43), loop-6 for-init reordered to off3/off/off2 (identical), p[0x852D] vs the correct
0x853D (that one is semantic, not a lever).
*/
// 89.56% (re-measured this round), retail's exact size and count: 201 insns / 804 bytes (0x4074..0x4398), frame 0x30, saves ra+s0-s4 exact. Nothing structural left: the 92 differing lines are register allocation across the six call loops plus the placement of the loop increments (retail puts each accumulator's addiu right after its last use and the OTHER increment in the jal delay slot; this body swaps that per loop).
// Re-measured with every remaining raw cast replaced by the typed BattleWork field (panelPackageCounts[i], panelPrimStart[i], panelPending[i], slotPanelPackageCounts[i], valueSpritePrimStart[i], statDigitPrimStart[i]): identical instruction stream, 89.56% - the typed form is what this park now holds.
// Root residual, exactly: in loop 3 retail has off3 in $s1 and off in $s2, in loop 6 off2 in $s1, off in $s2 and off3 in $s3; this body gives off $s1 in both, so the increments land in the wrong slots. Retail's loop-6 preheader emits the for-init as off3, off, off2 (this body emits off, off2, off3) - reordering the init to off3/off/off2 was tried and is identical, and so was the old base-first gfx spelling (89.43).
// A permuter run is the right next step (structure is right, all six loops present, exact size); it is out of scope for a lane that cannot exceed 99%.
// Re-measured this round at 201 insns / 804 bytes = retail's exact size and instruction count, frame 0x30, saves ra+s0-s4 exact: 89.56%, 92 differing lines, all register allocation in loops 3 and 6 as described above.
// Preset screen (new this round, closes that leg): gcc-2.7.2-cdk-psx 81.86 and gcc-2.7.2-psx does not compile the unit's own body, so the XenoLibrary 2.6.0 preset is right and the residual is not a compiler-version artefact.
// Also measured this round, no change: reversing the declaration order of i/off/off2/off3/p/pOT at the top of the body is byte-identical (89.56, same 92 lines), so allocno creation here follows statement order, not declaration order - do not spend a pass on that. Below 99% no permuter run is allowed, so this park is closed unless a lane gets the loop-3/loop-6 allocno assignment from another lever.
// Permuter run this round (4 min, -j 2): base score 1990 -> best 1478 with a body that wraps loops 2-6 in
// a do/while(0) and adds a dead `u8 newVar` (`newVar = off += 0xC80;` before the actorSprite block, then
// `for (i = 0, off = 0x3A88; i < 3; i++, newVar)`), which measures 91.30% but 800 bytes / 200 insns
// against retail's 804 / 201: one instruction short, so it cannot link. Rejected; the 804-byte body is
// the one to iterate from. The candidate's allocation change (92 -> 79 differing lines) comes from the
// statement unit, not from newVar's value, so if this function is reopened, start from the do/while(0)
// grouping and find the missing instruction (loop 6's address prints `sll a1,0x2` + `addiu v0,1856`
// where retail has the single `addiu a1,1856`).
// 89.56% (re-measured this lane after unpark, diff read whole): 804 bytes / 201 insns = retail's exact
// size and count (0x4074..0x4398), frame 0x30, saves ra+s0-s4 exact. Nothing structural left; the 92
// differing lines are register allocation in loops 3 and 6 plus the per-loop increment placement.
// Root residual, exactly: loop 3 retail = i s0, off(0x6008,+0x140) s2, off3(0,+0x1E4) s1, 0x835C s3;
// loop 6 retail = i s0, off(0x818,+0x50) s2, off2(0,+0x1C) s1, off3(0,+0x1E0) s3, pOT s4. This body
// gives off s1 in both and off3 s2 in loop 3. NEXT LANE'S LEAD (theory, not yet measured): in this body
// loop 3's two case-arm bases 'off3 + 0x835C + gfx' CSE onto the 'p = off3 + gfx' pointer, so off3 ends
// the loop with the SAME ref count as off and the tie goes to the earlier allocno (off); retail kept
// off3's refs separate ('addu a0,s1,s3' then '+a3'), which is why off3 outranks off there. A spelling
// that keeps the case bases from folding into p should flip s1/s2 - try it before any loop reshaping.
// Preset is not the cause: gcc-2.7.2-cdk 81.86, gcc-2.7.2 does not compile this body (XenoLibrary 2.6.0
// is right). Do not repeat: decl-order and for-init order (off3/off/off2) both byte-identical; old
// base-first gfx spelling 89.43; typed BattleWork fields instead of casts (identical); 4-min permuter run
// found 91.30% / 800 bytes / 200 insns (one insn short = unlinkable, rejected). The last loop's
// 'pOT = g_BattleCurOT' local is load-bearing: it is what buys retail's lui/addiu s4 hoist.
// 89.56% measured again this lane (804 bytes / 201 insns = retail exactly, 92 differing lines): the park body below is the best spelling found so far.
// NEW THIS LANE (measured, closes the 'where does the loop-invariant constant go' leg): retail adds the constant to the INDEX register in loops 1 and 6 ('addiu a1,a1,2312' with a1 = idx<<4, then 'addu a1,a1,v0' = +gfx in the jal slot) while this body adds it to the gfx register ('addiu a1,a1,2312' with a1 = gfx, then 'addu a1,v1,a1'). The add order DOES follow the source tree - spelling the same address as '(... + gfx) + 0x908' (constant LAST) moves the addiu into the jal delay slot and drops the diff to 74 differing lines - but gcc folds '(idx*0x10 + 0x908) + gfx' into '(gfx + 0x908) + idx' for every spelling of that tree, so retail's form is unreachable from an integer sum here. Measured byte-identical to the baseline: const-first, const-second, '(u8 *)(idx*0x10 + 0x908) + (s32)gfx' (pointer-last), and all 11 '(u32)g_BattleGraphicsWork' casts changed to '(s32)' - the cast's signedness is not what drives the fold.
// NEXT LANE'S LEAD that survives: the 74-line 'constant last' variant is the one to build on; its loop 3/loop 6 s-register ties are unchanged (off=s1 vs retail's off3=s2 in loop 3), so the tie is NOT a consequence of the constant placement - attack the tie itself (retail gives the q(0)-initialised accumulator the LOWER register in both loops even though its ref count is equal, so gcc 2.6's priority here is not n_refs alone).
// Round 641: 90.70% / 804 bytes / 201 insns = retail's exact size and count, 72 differing lines. NEW WIN THIS LANE: giving every loop ITS OWN offset local (listOfs / spriteOfs+panelOfs / statOfs / slotPanelOfs+slotListOfs+slotIdOfs) instead of one shared 'off'/'off3'/'off2' took 89.56 -> 90.47 and 92 -> 86 differing lines: loop 3's s1/s2 tie closed (retail's off=s2, +0x1E4=s1), because a shared pseudo spans the whole function and loses gcc 2.6's priority contest. DECLARATION + for-init ORDER of the last loop's three locals decides its hand-out: written slotPanelOfs, slotListOfs(0x818), slotIdOfs gives retail's exact s3=slotPanelOfs / s2=0x818 / s1=slotIdOfs (72 lines, 90.70); written slotListOfs-first gives s1=0x818 (86 lines, 90.47). The same order trick did NOT move loop 3. Remaining residual (one root): every address with a CONSTANT in the integer sum folds to (gfx + idx) + const where retail has (idx + const) + gfx - loops 1 and 6's AddPrim ('addiu a1,2312' on the index register, 'addu a1,a1,v0' in the jal slot) and loop 3's case-arm bases ('addu a0,s1,s3' then '+a3'). Everything else is caller-saved ties (v0/v1/a0-a3) and per-loop increment placement.
// 93.72% / 804 bytes / 201 insns = retail's exact size and count (0x4074..0x4398), frame 0x30, saves ra+s0-s4 exact.
// NEW, 90.70 -> 93.72 (72 -> 38 differing lines) with two levers, both measured on this body:
// (1) INCREMENT PLACEMENT: retail increments each offset accumulator BEFORE the `i++` in all four
//     strided loops (loop 2 `addiu s1,s1,800` then `addiu s0,s0,1` in the jal slot; loop 3
//     spriteOfs then i then panelOfs; loop 4 statOfs then i; loop 6 slotPanelOfs then i then
//     slotListOfs in the branch slot). Writing the accumulators as a TRAILING BODY STATEMENT
//     (`for (i = 0; i < n; i++) { ...; ofs += STRIDE; }`) instead of a second for-increment
//     reproduces that order in every loop - 90.70 -> 91.66. It is also the more natural source.
// (2) FOR-INIT ORDER: `for (i = 0, listOfs = ...; ...)` (i first) is worth 91.66 -> 93.27 for
//     loops 3 and 4; it puts retail's `move s0,zero` before the accumulator initialisers.
// THE ONE REMAINING ROOT, now measured from both sides: every address whose integer sum carries a
// CONSTANT is reassociated. Retail emits `(idx + CONST) + gfx` (loops 1 and 6: `addiu a1,a1,0x908`
// on the index register, `addu a1,a1,v0` in the AddPrim jal slot; loop 3 case arms:
// `addu a0,s1,s3` then `+a3`), gcc 2.6.0 always folds it to `(gfx + CONST) + idx`. Spelling the
// constant INNER (`0x908 + idx + gfx`) gives 56 lines / 93.27; spelling it OUTER
// (`(idx + gfx) + 0x908`, which is what this park now holds for loops 1 and 6) is 38 lines / 93.72
// and leaves only ONE displaced instruction per loop (the `sll` sinks past the gfx load and the
// last two ops swap, so the `addiu` lands in the jal slot where retail has the `addu`).
// Loops 1 and 6 const-OUTER plus loop 6 const-INNER measures 48 lines / 93.85: objdiff's fuzzy
// percentage is not monotone, so keep this 38-line body and read the instruction diff.
// DEAD, each measured on this body, do not repeat: `(u16)` around the inner `(idx*0x10 + CONST)`
// sub-sum (z-a-u16-cast-on-a-sub-sum pins a constant only when a narrow STORE truncates it; used as
// a call argument it costs an `andi` - 203 insns / 812 bytes / 92.94); the index+const sum in its
// own `s32 primOfs` local before the address (90.11 - gcc folds it away and hoists the gfx load);
// `(u32)gfx + (idx*0x10 + CONST)` written base-first (92.05); flipping loop 3's `p` base to
// `(u32)g_BattleGraphicsWork + panelOfs` (byte-identical); const-INNER for loops 1 and 6 only
// (56 lines). PRESET screen closed again: gcc-2.7.2-cdk 83.12, -G0 93.27 identical, -O3 93.27
// identical - XenoLibrary 2.6.0 is right and the fold is not an option artefact.
// REMAINING after loops 1/6: loop 3's cluster keeps gfx in $a0 where retail keeps it live in $a3
// across the switch and reuses it in both case-arm delay slots (ours reloads gfx per arm). That is
// a consequence of the same fold - whichever side the constant lands on is the side that must be
// re-derived per arm - so it should close with it, not separately.
// ALSO: loop 6's ctx read is now `(s32)pOT[0xC]` (g_BattleCurOT is `u8 *[]`) instead of
// `((s32 *)pOT)[0xC]`, byte-identical.
// The trailing-statement increment form is the one to keep in mind for any strided battle loop whose
// offset accumulator and counter land in each other's slots.
// 94.02% / 804 bytes / 201 insns = retail's exact size and count (0x4074..0x4398), frame 0x30, saves ra+s0-s4 exact. 36 differing lines.
// NEW, 93.72 -> 94.02 this lane: the LAST loop's counter init must be a STATEMENT BEFORE 'pOT = g_BattleCurOT;' with the head left as 'for (; i < 3; i++)'. Retail emits 'move s0,zero' FIRST in that preheader (before the lui/addiu of g_BattleCurOT and before slotPanelOfs/slotListOfs/slotIdOfs); as a for-init it is emitted last (2 lines).
// Remeasured and dead, do not repeat (all on this body, 201 insns unless noted):
// - loop 3 as a gfx POINTER LOCAL ('p = g_BattleGraphicsWork;' then 'p[panelOfs + 0x853D]', arms '(u8 *)(panelOfs + 0x835C) + (s32)p'): 198 insns / 66 lines (loses the loop-invariant dressing retail has).
// - loop 3 arm base through a named 's32 panelPrimOfs = panelOfs + 0x835C;' local: 198 insns / 49 lines (gcc folds the local away).
// - loop 3 arm base spelled '(u8 *)(panelOfs + 0x835C) + (s32)g_BattleGraphicsWork' (pointer-last) or base-first '(u32)gfx + (panelOfs + 0x835C)': both instruction-identical to 'panelOfs + 0x835C + (u32)gfx' (36 lines) - the grouping into '(gfx + 0x835C) then + panelOfs' is not spellable from that tree.
// - loop 6's AddPrim as const-INNER ('(idx * 36 + 0x740) + (s32)gfx'): loop 6's own add and the 0x740 immediate DO become retail's, but gcc then hoists the gfx load above the whole index chain and swaps v1/a1, which costs more elsewhere: 46 lines (fuzzy 94.84, non-monotone - judge by the lines).
// STILL OPEN, one root: every address whose integer sum carries a constant is grouped as '(gfx + CONST) + idx' where retail has '(idx + CONST) + gfx' (loops 1 and 6 AddPrim: retail 'addiu a1,a1,2312' on the index register with 'addu a1,a1,v0' in the jal slot; loop 3 arms: 'addu a0,s1,s3' then '+a3'). Const-OUTER (what this body holds) is the closest at 36 lines; const-INNER measures 56 lines for loops 1+6 (earlier lane) and 46 for loop 6 alone.
// Also open: 'li s3,0x835C' sits in loop 2's branch delay slot in retail (first of loop 3's preheader inits) but last in ours; and loop 3 keeps gfx in a3 and the switch value in a0 where ours has a0/a1.
// ROUND 666: 98.60% / 804 bytes / 201 insns = retail's exact size, count and frame (0x30), saves ra+s0-s4 exact. 24 differing lines, all in loop 3 + one preheader ordering.
// FOUND, and it is the general lever (94.02 -> 95.61 -> 98.60, two edits, no other change): an address sum that CARRIES A CONSTANT must be written as a POINTER PLUS A GROUPED INDEX, 'g_BattleGraphicsWork + (index + 0x908)', NOT as integer arithmetic '(u8 *)(index + (u32)g_BattleGraphicsWork) + 0x908'. With the (u32) cast the whole sum is unsigned integers and gcc reassociates the constant onto the base pointer's side ('(gfx + CONST) + idx', the old 36-line residual); written as u8* + (idx + CONST) gcc keeps the base as the pointer and emits retail's 'addiu idx_reg,CONST' + 'addu idx_reg,base' in the jal slot. Fixed loop 1 (0x908) and loop 6 (0x740) outright, 8 lines each, INCLUSIVE of the gfx-load placement (retail loads gfx between the sll and the addiu; the pointer form puts it there too).
// STILL OPEN, one root, loop 3 only (20 of the 24 lines): retail's arm base is '(panelOfs + 0x835C) + gfx' ('addu a0,s1,s3' where s3 = the hoisted 0x835C, then '+a3' (gfx) in the j delay slot, gfx kept live to the last add); this body emits '(gfx + 0x835C) + panelOfs' with gfx in a0. Same integer reassociation as above, but the pointer form CANNOT be used here: 'gfx + (panelOfs + 0x835C)' lets loop.c recognise panelOfs+const as one induction variable ('li s1,0x835c' + 'addiu s1,s1,0x1E4' walking) and drops an instruction -> 200 insns / 800 bytes, which can never link (97.17). Remaining 4 lines are the loop-3 preheader init order: retail 'li s3,0x835C / move s0,zero / li s2,0x6008 / move s1,zero' (the hoisted constant FIRST, then i, spriteOfs, panelOfs), this body puts the li last. Probably one edit with the arm residual, since both are about where the 0x835C hoist lands.
// Remeasured and dead this round: loop 3 switch base as 'p = g_BattleGraphicsWork + panelOfs;' with integer arms (byte-identical to the s32-cast form, so the p spelling is not load-bearing); loops 1/6 const-inner under the (u32) cast (44 lines / 93.45 - the cast's reassociation is what makes const-inner fail, not the grouping intent).
// ROUND 675 (this lane): re-measured 98.60% / 804 bytes / 201 insns = retail's exact size, count and frame, 24 differing lines; best body unchanged, no new best, so re-parked. Measured dead this lane, do not repeat: (a) arm base as the double negation 'g_BattleGraphicsWork - -(panelOfs + 0x835C)' (and '... + 0xA0' for case 2): 96.98% / 800 bytes / 200 insns - loop.c absorbs the negation as a negative accumulator and the panelOfs addiu disappears, so it can never link; (b) a loop-3 'u8 *pGfx = g_BattleGraphicsWork;' local with 'p = pGfx + panelOfs' and arms '(u8 *)(panelOfs + 0x835C) + (s32)pGfx': 95.94% / 792 bytes / 198 insns, which reproduces the older p-local result exactly (gcc folds pGfx back and drops three instructions). What the 24 lines are, in one sentence: ONE caller-saved hand-out - retail keeps gfx in $a3 across the switch and both arms with the switch byte in $a0, this body has gfx in $a0 and the byte in $a1, and the arm-base addu order follows from it ((gfx + 0x835C) + panelOfs here vs (panelOfs + 0x835C) + gfx there). Every spelling of that arm sum measures instruction-identical (integer, pointer-last cast, base-first) because gcc reassociates the integer tree before the cast is applied, and the 4 preheader lines are the same 0x835C hoist landing after the three biv inits instead of before them.
/*
void func_80073B64(void) {
    s32 i;
    s32 listOfs;
    s32 spriteOfs;
    s32 panelOfs;
    s32 statOfs;
    s32 slotPanelOfs;
    s32 slotListOfs;
    s32 slotIdOfs;
    u8 *p;
    u8 **pOT;

    for (i = 0; i < g_BattleDisplayState->primRowCount; i++) {
        AddPrim(g_BattleCurOT[0] + 4,
                g_BattleGraphicsWork +
                    ((g_BattleDisplayState->primRowStart + i * 2) * 0x10 + 0x908));
    }

    for (i = 0, listOfs = 0x2E08; i < 4; i++) {
        BattleAddPrimListToOT((u8 *)(listOfs + (u32)g_BattleGraphicsWork),
                              g_BattleDisplayState->panelPackageCounts[i],
                              g_BattleDisplayState->panelPrimStart[i]);
        listOfs += 0x320;
    }

    for (i = 0, spriteOfs = 0x6008, panelOfs = 0; i < 3; i++) {
        if (g_BattleDisplayState->panelPending[i] != 0) {
            p = g_BattleGraphicsWork + panelOfs;
            switch (p[0x853D]) {
            case 1:
                BattleAddPrimListToOT((u8 *)(panelOfs + 0x835C + (u32)g_BattleGraphicsWork),
                                      p[0x853E], p[0x853C]);
                break;
            case 2:
                BattleAddPrimListToOT((u8 *)(panelOfs + 0x835C + (u32)g_BattleGraphicsWork) + 0xA0,
                                      p[0x853F], p[0x853C]);
                break;
            }
            BattleAddPrimListToOT((u8 *)(spriteOfs + (u32)g_BattleGraphicsWork),
                                  g_BattleDisplayState->valueSpriteCount[i],
                                  g_BattleDisplayState->valueSpritePrimStart[i]);
        }
        spriteOfs += 0x140;
        panelOfs += 0x1E4;
    }

    if (g_BattleDisplayState->actorSpriteActive != 0) {
        BattleAddPrimListToOT((u8 *)(0x9C8 + (u32)g_BattleGraphicsWork),
                              g_BattleDisplayState->actorSpritePackageCount,
                              g_BattleDisplayState->actorSpritePrimStart);
    }

    for (i = 0, statOfs = 0x3A88; i < 3; i++) {
        BattleAddPrimListToOT((u8 *)(statOfs + (u32)g_BattleGraphicsWork),
                              g_BattleDisplayState->statSpriteCount[i],
                              g_BattleDisplayState->statDigitPrimStart[i]);
        statOfs += 0xC80;
    }

    i = 0;
    pOT = g_BattleCurOT;
    slotPanelOfs = 0;
    slotListOfs = 0x818;
    slotIdOfs = 0;
    for (; i < 3; i++) {
        if (g_BattleSlotActorIds[slotIdOfs] != BATTLE_SLOT_CHARACTER_NONE) {
            BattleAddPrimListToOT((u8 *)(slotListOfs + (u32)g_BattleGraphicsWork), 1,
                                  g_BattleDisplayState->slotListPrimStart);
            if (g_BattleDisplayState->panelPending[i] != 0) {
                BattleAddPrimListToOT((u8 *)(slotPanelOfs + (u32)g_BattleGraphicsWork),
                                      g_BattleDisplayState->slotPanelPackageCounts[i],
                                      g_BattleDisplayState->slotPanelPrimStart);
                AddPrim(pOT[0] + 4,
                        g_BattleGraphicsWork +
                            ((i * 2 + (s32)pOT[0xC]) * 36 + 0x740));
            }
        }
        slotPanelOfs += 0x1E0;
        slotListOfs += 0x50;
        slotIdOfs += 0x1C;
    }
}*/
INCLUDE_ASM("asm/battle/nonmatchings/main/misc2", func_80073B64);
















void BattleAddTwoPrimLists(void) {
    s32 i;
    s32 offset;
    BattleWork *pWork;

    if (g_BattleDisplayState->primListsPending == 0) {
        return;
    }

    i = 0;
    offset = 0x641C;
    do {
        pWork = g_BattleDisplayState;
        BattleAddPrimListToOT((u8 *)(offset + (s32)g_BattleGraphicsWork), pWork->packageCounts[i], pWork->primStart);
        offset += 0xFA0;
        i++;
    } while (i < 2);
}

void BattleAddThreeFlaggedPrimLists(void) {
    if (g_BattleDisplayState->spriteColumnPending != 0) {
        BattleAddPrimListToOT(g_BattleGraphicsWork + 0xBA8, g_BattleDisplayState->spriteColumnPackageCount, g_BattleDisplayState->spriteColumnPrimStart);
    }

    if (g_BattleDisplayState->cursorPending != 0) {
        BattleAddPrimListToOT(g_BattleGraphicsWork + 0x27C8, g_BattleDisplayState->cursorPackageCount, g_BattleDisplayState->cursorPrimStart);
    }

    if (g_BattleDisplayState->menuColumnPending != 0) {
        BattleAddPrimListToOT(g_BattleGraphicsWork + 0x1E68, g_BattleDisplayState->menuColumnPackageCount, g_BattleDisplayState->menuColumnPrimStart);
    }
}

void BattleAddPanelAndSlotPrimLists(void) {
    BattleSlotGraphics *pSlot;
    s32 i;
    u32 primOfs;
    u32 slotPrimOfs;
    u32 primOfs2;

    primOfs = g_BattlePrimStartIndex * 12 + 0x8920;
    AddPrim(g_BattleCurOT[0] + 4, (u8 *)(primOfs + (u32)g_BattleGraphicsWork));

    for (i = 0; i < 4; i++) {
        if (g_BattleDisplayState->panelActive[i] != 0 && g_BattleDisplayMode == 1) {
            slotPrimOfs = (i * 2 + g_BattleDisplayState->panelPrimStart[i]) * 52 + 0x5A0;
            AddPrim(g_BattleCurOT[0] + 4, (u8 *)(slotPrimOfs + (u32)g_BattleGraphicsWork));
        }
    }

    primOfs2 = g_BattlePrimStartIndex * 12 + 0x8908;
    AddPrim(g_BattleCurOT[0] + 4, (u8 *)(primOfs2 + (u32)g_BattleGraphicsWork));

    for (i = 0; i < 7; i++) {
        if (g_BattleDisplayState->primFlags[i] != 0) {
            pSlot = g_BattleSlotGraphics[i];
            BattleAddPrimListToOT((u8 *)pSlot, pSlot->packageCount, pSlot->packagePrimStart);
            AddPrim(g_BattleCurOT[0] + 4, &((u8 *)pSlot)[pSlot->packagePrimStart * sizeof(POLY_FT4) + 0x280]);
            AddPrim(g_BattleCurOT[0] + 4, &((u8 *)pSlot)[pSlot->packagePrimStart * sizeof(POLY_FT4) + 0x2D0]);
            AddPrim(g_BattleCurOT[0] + 4, &((u8 *)pSlot)[pSlot->packagePrimStart * sizeof(POLY_FT4) + 0x320]);
            AddPrim(g_BattleCurOT[0] + 4, &((u8 *)pSlot)[pSlot->packagePrimStart * sizeof(POLY_FT4) + 0x370]);
            AddPrim(g_BattleCurOT[0] + 4, &((u8 *)pSlot)[pSlot->packagePrimStart * sizeof(POLY_FT4) + 0x140]);
            AddPrim(g_BattleCurOT[0] + 4, &((u8 *)pSlot)[pSlot->packagePrimStart * sizeof(POLY_FT4) + 0x190]);
            AddPrim(g_BattleCurOT[0] + 4, &((u8 *)pSlot)[pSlot->packagePrimStart * sizeof(POLY_FT4) + 0x1E0]);
            AddPrim(g_BattleCurOT[0] + 4, &((u8 *)pSlot)[pSlot->packagePrimStart * sizeof(POLY_FT4) + 0x230]);
            AddPrim(g_BattleCurOT[0] + 4, &((u8 *)pSlot)[pSlot->packagePrimStart * sizeof(POLY_G4) + 0x3C0]);
            AddPrim(g_BattleCurOT[0] + 4, &((u8 *)pSlot)[pSlot->packagePrimStart * sizeof(DR_MODE) + 0x408]);
        }
    }
}

void BattleRenderSlotStatDigits(void) {
    s32 flagOfs;
    s32 i;
    s32 offset;
    s32 value;

    for (i = 0, offset = 0; i < MAX_PARTY_MEMBERS; i++, offset += BATTLE_ACTOR_SLOT_STRIDE) {
        if (g_BattleDisplayState->slotMarks[i] != 0) {
            g_BattleDisplayState->statSpriteCount[i] = 0;
            g_BattleDisplayState->valueSpriteCount[i] = 0;
            flagOfs = i * BATTLE_SLOT_FLAGS_STRIDE; // also what keeps retail's sll in the 0x7F test's delay slot
            if (g_BattleSlotActorIds[offset] != BATTLE_SLOT_CHARACTER_NONE) {
                BattleRenderActorValueDigits(i);
                value = func_80072F38(i, g_BattleSlotFlags[flagOfs]);
                if (g_BattleSlotFlags[flagOfs] != 0) {
                    BattleRenderActorStatDigits(i, value);
                } else {
                    BattleRenderActorSplitDigitPanel(i, value);
                }
                g_BattleDisplayState->statDigitPrimStart[i] = *(u8 *)&g_BattlePrimStartIndex;
                g_BattleDisplayState->slotMarks[i] = 0;
            }
        }
    }
}
void BattleAddFourSlotPrims(void) {
    BattlePacketPrims *p;

    p = ((BattleGraphicsWork *)g_BattleGraphicsWork)->pPacketPrims;
    if (p->pending == 0) {
        return;
    }

    // Each AddPrim re-reads pPacketPrims, as retail does. The integer sum below (not
    // &p->prims[i + n]) is also retail's: the subscript form puts the base first in the
    // addu and measures 99.43%.

    AddPrim(g_BattleCurOT[0] + 4, (u8 *)(p->ft4PrimIndex * sizeof(POLY_FT4) + (s32)p));
    p = ((BattleGraphicsWork *)g_BattleGraphicsWork)->pPacketPrims;
    AddPrim(g_BattleCurOT[0] + 4, (u8 *)(p->ft4PrimIndex * sizeof(POLY_FT4) + (0x50 + (s32)p)));
    p = ((BattleGraphicsWork *)g_BattleGraphicsWork)->pPacketPrims;
    AddPrim(g_BattleCurOT[0] + 4, (u8 *)(p->ft4PrimIndex * sizeof(POLY_FT4) + (0xA0 + (s32)p)));
    p = ((BattleGraphicsWork *)g_BattleGraphicsWork)->pPacketPrims;
    AddPrim(g_BattleCurOT[0] + 4, (u8 *)(p->ft4PrimIndex * sizeof(POLY_FT4) + (0xF0 + (s32)p)));
}
void BattleAddPrimPair320(void) {
    BattlePacketPrims *p;

    p = ((BattleGraphicsWork *)g_BattleGraphicsWork)->pPacketPrims;
    AddPrim(g_BattleCurOT[0] + 4, (u8 *)(p->pairPrimIndex * sizeof(POLY_FT4) + (0x320 + (s32)p)));
    p = ((BattleGraphicsWork *)g_BattleGraphicsWork)->pPacketPrims;
    AddPrim(g_BattleCurOT[0] + 4, (u8 *)(p->pairPrimIndex * sizeof(POLY_FT4) + (0x370 + (s32)p)));
}
void BattleAddPrimPair280(void) {
    BattlePacketPrims *p;

    p = ((BattleGraphicsWork *)g_BattleGraphicsWork)->pPacketPrims;
    AddPrim(g_BattleCurOT[0] + 4, (u8 *)(p->pairPrimIndex * sizeof(POLY_FT4) + (0x280 + (s32)p)));
    p = ((BattleGraphicsWork *)g_BattleGraphicsWork)->pPacketPrims;
    AddPrim(g_BattleCurOT[0] + 4, (u8 *)(p->pairPrimIndex * sizeof(POLY_FT4) + (0x2D0 + (s32)p)));
}

void BattleAddDisplayStatePrims(void) {
    BattlePacketPrims *p;

    switch (g_BattleDisplayState->primState) {
    case 1:
        BattleAddFourSlotPrims();
        p = ((BattleGraphicsWork *)g_BattleGraphicsWork)->pPacketPrims;
        if (p->pending != 0) {
            AddPrim(g_BattleCurOT[0] + 4, (u8 *)(p->cellPrimIndex * sizeof(POLY_FT4) + (0x410 + (s32)p)));
            p = ((BattleGraphicsWork *)g_BattleGraphicsWork)->pPacketPrims;
            AddPrim(g_BattleCurOT[0] + 4, (u8 *)(p->cellPrimIndex * sizeof(POLY_FT4) + (0x460 + (s32)p)));
            p = ((BattleGraphicsWork *)g_BattleGraphicsWork)->pPacketPrims;
            AddPrim(g_BattleCurOT[0] + 4, (u8 *)(p->cellPrimIndex * sizeof(POLY_FT4) + (0x4B0 + (s32)p)));
            p = ((BattleGraphicsWork *)g_BattleGraphicsWork)->pPacketPrims;
            AddPrim(g_BattleCurOT[0] + 4, (u8 *)(p->cellPrimIndex * sizeof(POLY_FT4) + (0x500 + (s32)p)));
            p = ((BattleGraphicsWork *)g_BattleGraphicsWork)->pPacketPrims;
            AddPrim(g_BattleCurOT[0] + 4, (u8 *)(p->cellPrimIndex * sizeof(POLY_FT4) + (0x550 + (s32)p)));
            p = ((BattleGraphicsWork *)g_BattleGraphicsWork)->pPacketPrims;
            AddPrim(g_BattleCurOT[0] + 4, (u8 *)(p->cellPrimIndex * sizeof(POLY_FT4) + (0x5A0 + (s32)p)));
        }
        p = ((BattleGraphicsWork *)g_BattleGraphicsWork)->pPacketPrims;
        if (p->pairPrimsPending != 0) {
            if (p->digitCount != 0) {
                AddPrim(g_BattleCurOT[0] + 4, (u8 *)(p->cellPrimIndex * sizeof(POLY_FT4) + (0x3C0 + (s32)p)));
            }
            p = ((BattleGraphicsWork *)g_BattleGraphicsWork)->pPacketPrims;
            AddPrim(g_BattleCurOT[0] + 4, (u8 *)(p->pairPrimIndex * sizeof(POLY_FT4) + (0x140 + (s32)p)));
            BattleAddPrimListToOT(
                (u8 *)((BattleGraphicsWork *)g_BattleGraphicsWork)->pPacketPrims + 0x190,
                ((BattlePacketPrims *)((BattleGraphicsWork *)g_BattleGraphicsWork)->pPacketPrims)->digitCount,
                ((BattlePacketPrims *)((BattleGraphicsWork *)g_BattleGraphicsWork)->pPacketPrims)->pairPrimIndex);
            BattleAddPrimPair280();
            BattleAddPrimPair320();
        }
        break;
    case 2:
        BattleAddFourSlotPrims();
        p = ((BattleGraphicsWork *)g_BattleGraphicsWork)->pPacketPrims;
        if (p->pairPrimsPending != 0) {
            AddPrim(g_BattleCurOT[0] + 4, (u8 *)(p->pairPrimIndex * sizeof(POLY_FT4) + (0x140 + (s32)p)));
            p = ((BattleGraphicsWork *)g_BattleGraphicsWork)->pPacketPrims;
            AddPrim(g_BattleCurOT[0] + 4, (u8 *)(p->pairPrimIndex * sizeof(POLY_FT4) + (0x190 + (s32)p)));
        }
        if (((BattlePacketPrims *)((BattleGraphicsWork *)g_BattleGraphicsWork)->pPacketPrims)->labelDrawn != 0) {
            BattleAddPrimPair320();
            BattleAddPrimPair280();
        }
        break;
    case 3:
        BattleAddFourSlotPrims();
        p = ((BattleGraphicsWork *)g_BattleGraphicsWork)->pPacketPrims;
        if (p->numberPrimsPending != 0) {
            AddPrim(g_BattleCurOT[0] + 4, (u8 *)(p->cellPrimIndex * 36 + (0x5F0 + (s32)p)));
            p = ((BattleGraphicsWork *)g_BattleGraphicsWork)->pPacketPrims;
            AddPrim(g_BattleCurOT[0] + 4, (u8 *)(p->cellPrimIndex * 24 + (0x638 + (s32)p)));
        }
        break;
    case 4:
        BattleAddFourSlotPrims();
        p = ((BattleGraphicsWork *)g_BattleGraphicsWork)->pPacketPrims;
        if (p->pairPrimsPending != 0) {
            if (p->digitCount != 0) {
                AddPrim(g_BattleCurOT[0] + 4, (u8 *)(p->cellPrimIndex * sizeof(POLY_FT4) + (0x3C0 + (s32)p)));
            }
            p = ((BattleGraphicsWork *)g_BattleGraphicsWork)->pPacketPrims;
            AddPrim(g_BattleCurOT[0] + 4, (u8 *)(p->pairPrimIndex * sizeof(POLY_FT4) + (0x140 + (s32)p)));
            BattleAddPrimPair280();
            BattleAddPrimPair320();
        }
        break;
    case 5:
        BattleAddFourSlotPrims();
        break;
    }
}

void BattleAddSpriteColumnPrimLists(void) {
    u16 counter;

    if (g_BattleDisplayState->actorPrimListsPending != 0) {
        BattleAddPrimListToOT(g_BattleSpriteColumnWork->unk3E80, g_BattleSpriteColumnWork->packageCount[7],
                      g_BattleSpriteColumnWork->primStart[3]);
        BattleAddPrimListToOT(g_BattleSpriteColumnWork->unk5280, g_BattleSpriteColumnWork->packageCount[12],
                      g_BattleSpriteColumnWork->primStart[8]);
        BattleAddPrimListToOT(g_BattleSpriteColumnWork->unk53C0, g_BattleSpriteColumnWork->packageCount[13],
                      g_BattleSpriteColumnWork->primStart[9]);
        BattleAddPrimListToOT(g_BattleSpriteColumnWork->unk43D0, g_BattleSpriteColumnWork->packageCount[15],
                      g_BattleSpriteColumnWork->primStart[11]);
    }

    if (g_BattleDisplayState->actorDrawActive == 0) {
        return;
    }

    BattleAddPrimListToOT(g_BattleSpriteColumnWork->unk46A0, BATTLE_PANEL_LIST_PACKAGE_COUNT,
                  g_BattleSpriteColumnWork->panelPrimStart);
    BattleAddPrimListToOT(g_BattleSpriteColumnWork->unk0, g_BattleSpriteColumnWork->packageCount[0],
                  g_BattleSpriteColumnWork->primStart[15]);
    BattleAddPrimListToOT(g_BattleSpriteColumnWork->unk1720, g_BattleSpriteColumnWork->packageCount[4],
                  g_BattleSpriteColumnWork->primStart[0]);

    counter = g_BattleSpriteColumnWork->columnCounter + 1;
    g_BattleSpriteColumnWork->columnCounter = counter;
    if ((s16)counter < 15) {
        BattleAddPrimListToOT(g_BattleSpriteColumnWork->unk4CE0, g_BattleSpriteColumnWork->listPackageCount,
                      g_BattleSpriteColumnWork->listPrimStart);
    } else if ((s16)counter >= 21) {
        g_BattleSpriteColumnWork->columnCounter = 0;
    }

    BattleAddPrimListToOT(g_BattleSpriteColumnWork->unk3AC0, g_BattleSpriteColumnWork->packageCount[5],
                  g_BattleSpriteColumnWork->primStart[1]);
    BattleAddPrimListToOT(g_BattleSpriteColumnWork->unk3E30, g_BattleSpriteColumnWork->packageCount[6],
                  g_BattleSpriteColumnWork->primStart[2]);
    BattleAddPrimListToOT(g_BattleSpriteColumnWork->unk4E70, g_BattleSpriteColumnWork->packageCount[8],
                  g_BattleSpriteColumnWork->primStart[4]);
    BattleAddPrimListToOT(g_BattleSpriteColumnWork->unk4FB0, g_BattleSpriteColumnWork->packageCount[9],
                  g_BattleSpriteColumnWork->primStart[5]);
    BattleAddPrimListToOT(g_BattleSpriteColumnWork->unk50A0, g_BattleSpriteColumnWork->packageCount[10],
                  g_BattleSpriteColumnWork->primStart[6]);
    BattleAddPrimListToOT(g_BattleSpriteColumnWork->unk51E0, g_BattleSpriteColumnWork->packageCount[11],
                  g_BattleSpriteColumnWork->primStart[7]);
    BattleAddPrimListToOT(g_BattleSpriteColumnWork->unk2530, g_BattleSpriteColumnWork->packageCount[14],
                  g_BattleSpriteColumnWork->primStart[10]);
    BattleAddPrimListToOT(g_BattleSpriteColumnWork->unk32A0, g_BattleSpriteColumnWork->animPackageCount,
                  g_BattleSpriteColumnWork->animPrimStart);
    BattleAddPrimListToOT(g_BattleSpriteColumnWork->unk3C0, g_BattleSpriteColumnWork->packageCount[1],
                  g_BattleSpriteColumnWork->primStart[16]);
    BattleAddPrimListToOT(g_BattleSpriteColumnWork->unkD20, g_BattleSpriteColumnWork->packageCount[2],
                  g_BattleSpriteColumnWork->primStart[17]);
    BattleAddPrimListToOT(g_BattleSpriteColumnWork->unkFA0, g_BattleSpriteColumnWork->packageCount[3],
                  g_BattleSpriteColumnWork->primStart[18]);
}
void BattleUpdateRotationBuffer(void) {
    s32 i;

    if (g_BattleDisplayState->pulseTriangleActive == 0) {
        return;
    }

    if (g_BattlePulseTrianglePrims->fading != 0) {
        g_BattlePulseTrianglePrims->fade.value -= 4;
        if (g_BattlePulseTrianglePrims->fade.value < 0x40) {
            g_BattlePulseTrianglePrims->fading = 0;
            g_BattlePulseTrianglePrims->fade.value = 0x40;
        }
    } else {
        g_BattlePulseTrianglePrims->fade.value += 4;
        if (g_BattlePulseTrianglePrims->fade.value >= 0x100) {
            g_BattlePulseTrianglePrims->fading = 1;
            g_BattlePulseTrianglePrims->fade.value = 0xFC;
        }
    }

    i = 0;
    do {
        if (g_BattlePulseTrianglePrims->enabled[i] != 0) {
            // Retail re-derives the packet address at each store instead of keeping it in
            // a register, which only the explicit offset form above produces; the typed
            // g_BattlePulseTrianglePrims->prims[i] form shares it and measures 91.78%.
            ((POLY_G3 *)((i * 2 + g_BattlePulseTrianglePrims->firstPrim) * sizeof(POLY_G3) +
                         (s32)g_BattlePulseTrianglePrims))
                ->r0 = g_BattlePulseTrianglePrims->fade.level;
            ((POLY_G3 *)((i * 2 + g_BattlePulseTrianglePrims->firstPrim) * sizeof(POLY_G3) +
                         (s32)g_BattlePulseTrianglePrims))
                ->g0 = 0;
            ((POLY_G3 *)((i * 2 + g_BattlePulseTrianglePrims->firstPrim) * sizeof(POLY_G3) +
                         (s32)g_BattlePulseTrianglePrims))
                ->b0 = 0;
            AddPrim(g_BattleCurOT[0] + 4,
                    (u8 *)((i * 2 + g_BattlePulseTrianglePrims->firstPrim) * sizeof(POLY_G3) +
                           (s32)g_BattlePulseTrianglePrims));
        }
        i++;
    } while (i < 4);
}
void BattleAddThreePrimLists(void) {
    if (g_BattleDisplayState->spriteWorkListsPending == 0) {
        return;
    }

    BattleAddPrimListToOT(g_BattleSpriteColumnWork->unk5550, g_BattleSpriteColumnWork->packageCount[16],
                  g_BattleSpriteColumnWork->primStart[12]);
    BattleAddPrimListToOT(g_BattleSpriteColumnWork->unk5640, g_BattleSpriteColumnWork->packageCount[17],
                  g_BattleSpriteColumnWork->primStart[13]);
    BattleAddPrimListToOT(g_BattleSpriteColumnWork->unk5C80, g_BattleSpriteColumnWork->packageCount[18],
                  g_BattleSpriteColumnWork->primStart[14]);
}

void BattleAddPrimAndRenderObject(void) {
    BattlePrimPool *pPool;
    s32 off;

    if (g_BattleDisplayState->packagePending != 0) {
        pPool = g_BattlePrimPool;
        // the cast over the sum keeps retail's product-first addu; &pPool->prims[i] is base-first (99.74%)
        off = pPool->primIndex * sizeof(POLY_FT4) + 0x7A4;
        AddPrim(g_BattleCurOT[0] + 4, (u8 *)(off + (s32)pPool));
    }

    if (g_BattleDisplayState->objectRenderPending != 0) {
        func_80034888(g_BattleRenderString, g_BattleCurOT[0] + 4, g_BattlePrimStartIndex);
    }
}

/* History, still true: the body shapes that took this from 57 to 85.91 were (1) `off` as an
   accumulator local, NOT an inline `i * 0x60` (the inline form makes loop.c build an address biv
   per use site: four accumulators, 376 bytes, 57.11); (2) x as its own `s32` local assigned per
   arm, which is what keeps retail's duplicated `subu a1,a1,v0` in each arm rather than one shared
   copy at the join; (3) the 13*(i/2) value carried in a `u8 v` through an embedded assignment at
   the argument (permuter find, 79.52 -> 85.91). A 5-minute permuter run from that body returned
   only candidates that reuse `off` for x (wrong code, rejected).
*/
// 89.74% (this round; the old park measured 87.75 here, its 85.91 note was stale), 352 bytes / 88 insns against retail's 344 / 87.
// Measured this round: (1) the 0x30 frame and the s3 slot came back with 'u8 **pOT = g_BattleCurOT' live across the loop (pOT[0] and ((s32*)pOT)[12] = g_BattlePrimStartIndex); (2) the i==0 arm's two flags loads form their address with a bare 'lui v0' ONLY when the guard is written 'if (off == 0)' - with 'if (i == 0)' gcc cannot fold off to 0 and both loads pay an 'addu at,at,s0' (88.07 else).
// Residual, exactly: (a) the i==0 arm's 'andi a1,a1,0xffff' (the u16 conversion of x, which retail keeps ONCE at the join) is duplicated into that arm's jal delay slot, so its delay slot holds andi where retail holds 'addu a0,a0,s2' - one instruction and a placement; (b) the two 'addu a0,s0,a0' / 'addu a1,s0,a1' (offset first) where this cc1 emits base-first; (c) the prologue save order s1,s2,s3,s0,ra vs s3,s1,s0,s2,ra.
// Tried and worse, do not repeat: writing the sum offset-first ('off + (idx*40 + base)', the spelling that WOULD give the operand order) makes loop.c build a second address biv for the sum (s4 + its own 'addiu s2,s2,96', 87.01 / 360 / 90); 'off == 0' plus that spelling 87.01; assigning pOT after 'off = 0' instead of before it re-forms the else arm's base as 'addu v1,s0,s2' (84.06). Also measured: inline 'i * 0x60' for the flags index (creates a biv), g_BattleTextSlotFlags[0] literal (gcc hoists the address into s3, 83.48). The double-negation lever does not apply - off is a strength-reduced giv.
// Round 494 re-measured 89.74 / 352 bytes / 88 insns (27 differing lines) and pinned residual (a) down: it is a REORG
// FILL, not a source shape. The body has TWO BattleSetPolyFT4RectH13 calls (one per arm), each carrying its own u16
// truncation; cc1 merges the two identical call tails into one block (andi a1,a1,0xffff / jal / sw v0,0x14(sp)) and
// reorg then ALSO copies that block's first insn into the if arm's j delay slot, where retail's slot holds
// addu a0,a0,s2 - hence the mask twice and the one surplus instruction. Measured on this body: (1) writing the call ONCE
// after the if/else with x/y/v assigned per arm collapses the whole argument setup into the shared block (78 insns /
// 312 bytes / 59.66); (2) 'extern void BattleSetPolyFT4RectH13();' (K&R, so no caller-side truncation at all) drops
// both masks but also re-orders the if arm and the prim-index load (77 differing lines, 68.99); (3) 'u16 xa; xa = x;'
// before each call moves the mask off the argument and lands it on the wrong register (84.16). Retail needs two source
// call sites AND a single mask, so the mask count cannot be steered from C.
// Re-confirmed: the offset-first sum spelling that would give retail's addu operand order makes loop.c build the second
// address biv (87.01 / 360 / 90), so residual (a) and (b) cannot both be honoured, and nothing measured moves the
// prologue save order (c). The round-470 empty-statement reorg-parity knob (a trailing ';' at the end of either arm)
// measures byte-identical to this body - 27 lines, 89.74 - so the duplicate is not that parity.
// Round 510: re-measured 89.74 / 352 / 88 (retail 344 / 87), the same body and number the round-494 note
// records, so nothing in it went stale. NEW measurement on residual (a): the arm's final 'addu a0,a0,s2' CAN be
// steered into the j delay slot (87 insns, retail's count and no duplicated mask) by giving the sixth argument its
// own 'u8 flags' local read after x - but cc1 then hoists both flags loads to the top of the arm (the second one
// into $t0, the prim index into $v0) and the whole allocation rotates: 74.45 / 348 / 87. So (a) is reachable and
// costs (b) plus the register plan, i.e. the two are exclusive after all; do not re-spell for (a) alone.
// Also measured this round: a 'POLY_FT4 *pPrim' local per arm is byte-identical to the inline argument (89.74);
// the offset-first sum on the AddPrim argument only, keeping the call site as-is, is 87.49 / 352 / 88 (it emits
// 'addu v1,s0,s2' then 'addu a1,v1,a1', retail has one addu with s0 first) - the biv problem the note records for
// the call site does not appear, but the operand order does not come out either.

// Round 523 (redo lane) re-measured: 89.74% / 352 bytes / 88 insns, 27 differing lines - nothing in the round-510 note went stale.
// The three fresh structures below all attack the one contradiction the old note never named: retail tests
// 'bnez s1' (= i) at the arm split YET folds the flags index to 0 inside that arm, and only 'off == 0' gives
// the fold - so retail appears to know 'i == 0' implies 'off == 0', which gcc cannot derive. Every route to
// that fold while guarding on i was measured this round:
// (a) drop the off local entirely and write every slot offset 'i * 0x60' (visible, both flags reads, both prim
//     sums, AddPrim): 74.56% / 364 / 91, 98 lines. loop.c hoists one base pointer PER USE SITE into callee-saved
//     registers (visible base, two flags bases, a primBuffer copy) plus an 'addiu sN,sN,96' accumulator each -
//     do not re-try the all-inline form.
// (b) guard 'if (i == 0)' with only arm A's two flags reads spelled 'g_BattleTextSlotFlags[i * 0x60]',
//     everything else on off: 85.41% / 364 / 91, 54 lines. The multiply is NOT folded by value-range
//     propagation; loop.c builds a biv for it (hoisted 'la s3' + 'addiu s3,s3,96' in the latch) and the guard
//     does come out as retail's 'bnez s1'. So the multiply-inside-the-arm route to the fold is closed.
// (c) guard 'if (i == 0)' with arm A written as a literal 'g_BattleTextSlotFlags[0]': 85.41% / 364 / 91,
//     54 lines. gcc 2.6.0 hoists 'la s3,g_BattleTextSlotFlags' into a callee-saved register for a
//     constant-index read of this volatile extern array instead of the 'lui v0,%hi' + 'lbu v0,%lo(v0)' form
//     (that form only comes out of a giv whose value range is 0), so the literal costs save+restore+lui+addiu.
// Untouched this round: the two 'addu s0-first' operand orders and the prologue save order, which the round-510
// note already measures as inseparable from the duplicate 'andi' residual (74.45 when steered). Not permuted -
// the redo-lane rule allows a permuter run only at 99% or better.
// Round 587 (redo lane) re-measured the round-523 body: 89.74% / 352 bytes / 88 insns, 27 differing lines - nothing went stale.
// NEW, and it corrects the round-523 (b) diagnosis: cc1's cse DOES fold a register multiply in the fall-through arm of
// 'bnez i' (tools/scripts/cc1_probe.sh on a replica of this loop emits 'bne $3,$0,$L7' then 'lbu $2,0(base)' for the
// i == 0 arm - the fold is record_jump_equiv, and it survives the volatile qualifier on the arrays). Measured in-body:
// guard 'if (i == 0)' + arm A's three off sites on 'i * 0x60' gives retail's 'bnez s1' AND retail's bare
// 'lbu $2,0(base)' reads, but 86.56% / 360 / 90, because the arm-A address is then loop-invariant and loop.c hoists
// 'la g_BattleTextSlotFlags' into a callee-saved register (+save+restore) where retail forms it with 'lui %hi' twice.
// So the fold is reachable and its price is the base hoist, not the multiply: that body under gcc-2.7.2 is 80.99 and
// under 2.7.2-cdk 62.87 (try_flags.sh), so 2.6.0 stands. Still one instruction over: the shared call tail's 'andi
// a1,a1,0xffff' is stolen into arm A's j delay slot (reorg fill) where retail's slot holds 'addu a0,a0,s2'.
// Also closed by levers.md this round, do not re-spend: the double negation on the two 'addu s0'-order sites
// ('[c-the-negation-does-not-survive-a-loop-index]' - the offset is the loop's own accumulator, so it buys a negative
// step accumulator and an extra instruction).
// Round 628 (redo lane) re-measured 89.74% / 352 bytes / 88 insns (27 differing lines) - nothing stale - and closed two
// more spellings. (1) The levers.md reorg block-parity knob (an empty 'do { } while (0);' at the end of arm A) is
// BYTE-IDENTICAL to this body: 27 lines, 89.74. (2) cc1 2.6.0's own .s (build/src/battle/main/misc2.c.s) shows WHY the
// surplus andi exists and it is not the arm split: the CROSS-JUMPED join block here is only 'jal / sw v0,0x14(sp)', with
// arm B owning its own 'andi $5,$5,0xffff' as its last insn, and reorg then takes that insn eagerly as a COPY for arm A's
// 'j' delay slot (so the mask is executed once per path but occupies two instructions). Retail's join block is
// 'andi / jal / sw' with ONE andi shared by both paths and arm A's slot holding its own 'addu a0,a0,s2' - i.e. retail's
// cross-jumper merged the truncation into the shared tail and its reorg could then MOVE the arm's own last insn into the
// slot. So the residual is a cross-jump/merge extent difference, not the mask count, and a spelling that gets the merge
// to swallow the andi is what closes this park; the two 'addu <s0 first>' operand orders and the prologue save order are
// behind it, as the round-510/523 notes say.
// Round r658-b2 (redo lane): 89.74 -> 92.54 with the levers.md LOOP.C HOISTING lever, applied for a reason the earlier
// notes did not have: with the body spelled as a real loop ('do { } while'), loop.c builds a SECOND address biv for
// 'off + (idx*40 + pBuffer)' (the offset-first sum retail needs in arm B and in the AddPrim argument) and that biv
// costs a save/restore plus a wrong addu order, which is why every earlier attempt had to choose between retail's
// operand order and retail's register plan. With the back edge written as 'if (i < 8) goto again;' there is no
// NOTE_INSN_LOOP_BEG, loop.c does nothing, and BOTH 'addu a0,s0,a0' / 'addu a1,s0,a1' come out exactly as retail's
// (they no longer appear in the diff), as does the single 'off' accumulator and $s2 = &g_BattlePrimBuffer.
// Measured this lane, in order: 89.74 (the round-628 body, re-confirmed) / 83.48 (fresh m2c shape: guard 'i == 0',
// arm A literal '[0]' and no off term in arm A's prim - loop form hoists the flags base into $s3 and pushes
// g_BattleCurOT to $s4, 368 / 92) / 86.56 (same, arm B + AddPrim offset-first, 360 / 90) / 89.32 (goto form of it:
// operands right, but two const-index reads cse into one 'lui t0 / addiu t0' pair, 352 / 88) / 92.54 (goto form with
// the guard on 'off', which is what folds arm A's two flags reads to the bare 'lui v0,%hi' + 'lbu v0,%lo(v0)' form).
// Residual, all three named: (a) the arm split tests $s0 (off) where retail tests $s1 (i) - unavoidable: only 'off == 0'
// folds off in the arm, and retail's bare 'lbu v0,%lo(v0)' reads (no 'addu at,at,s0') prove its arm A was folded;
// (b) arm A's 'addu a0,a0,s2' is emitted one insn early (before the second flags read) so reorg takes the shared tail's
// 'andi a1,a1,0xffff' for the j delay slot where retail's slot holds that addu (this is the 344 -> 352 insn);
// (c) prologue save order: retail saves s1,s2,s3,s0 (this lane mis-read retail's order twice - the correct retail
// order is s1,s2,s3,s0 and ours emits s3,s2,s1,s0), which no spelling measured this lane moved.
// Tried this lane and worse: arm A reads '[0]' + '[off]' mixed (still cse-shared, 89.26); guard 'i == 0' in the goto
// body (89.32); try_flags.sh on this body: gcc-2.7.2 -O2 -G8 = 86.97, gcc-2.7.2-cdk = 66.40, so XenoLibrary 2.6.0 stands.
// Round r678-b2 (redo lane): 92.54 -> 98.05% / 352 bytes / 88 insns (retail 344 / 87), 9 differing lines, by ONE
// edit the eight earlier notes never tried: the order of the prologue assignments. Retail's saves are
// 'sw s1 / move s1,zero / sw s2 / lui-addiu s2 = g_BattlePrimBuffer / sw s3 / lui-addiu s3 = g_BattleCurOT /
// sw s0 / move s0,zero / sw ra', i.e. the source initialised i, then pBuffer, then pOT, then off - the park had
// 'pOT, pBuffer, i, off' and paid 17 differing lines for nothing. With 'i = 0; pBuffer = ...; pOT = ...; off = 0;'
// the whole prologue comes out exact. (The old note's warning still holds: pOT must stay above 'off = 0'.)
// Residual after that, all of it arm A/B: (i) the arm split tests $s0 (off) where retail tests $s1 (i) - the
// round-523/587 notes measure every route to the 'i == 0' guard, and it is only free with 'off == 0' here;
// (ii) arm B keeps its OWN 'andi a1,a1,0xffff' so the mask exists twice (the surplus instruction). Measured this
// lane, all worse: 88.28 / 348 / 87 (retail's exact size and count, the merged 'andi/jal/sw' tail and the arm's
// 'addu a0,a0,s2' in the j slot all EXACT) by giving the sixth argument a shared 'u8 dx' local - the merge needs
// one pseudo for both arms' arg 6 - but cc1 2.6.0 then hoists both 'g_BattleTextSlotFlags[off]' loads to the TOP
// of their arm into $t0 and the allocation rotates (22 differing lines, 'sw t0,20(sp)' in the tail);
// 83.68 / 348 / 87 for the same body with the prim-index load made volatile to pin the load order (the
// 'g_BattlePrimStartIndexVolatile' global this unit already has) - the chain then splits instead;
// 88.28 for the dx body with the prim pointer in a 'POLY_FT4 *pPrim' local (identical - the load still hoists).
// So the mask merge and the arg-6 load position are mutually exclusive in 2.6.0 and 98.05 is the wall: with the
// exact size (352) it cannot link, and the 348-byte body is the only linkable shape measured but 10 points worse.
// Preset: try_flags.sh on the 98.05 body, gcc-2.7.2-cdk = 71.47, so XenoLibrary 2.6.0 stands (round 587: 2.7.2 = 86.97).
// Round r699-b2 (redo lane): re-measured the r678 body - 98.05% / 352 bytes / 88 insns, 9 differing lines, not stale.
// The wall is ONE thing, not two: arm A's '+ pBuffer' add must be emitted AFTER the volatile flags#2 load (retail's arm
// A is chain, lui/lbu, j, 'addu a0,a0,s2' in the slot). Ours emits it before, so reorg fills arm A's j slot with a COPY of
// arm B's trailing 'andi a1,a1,0xffff' - that copy is the surplus instruction, and it is also why our join block is
// 'jal/sw' where retail's is 'andi/jal/sw'. Measured this lane, all 98.05 or worse: guard 'i == 0' with arm A on 'i * 0x60'
// = 94.83 / 352 / 88, 21 lines (the branch-equiv fold makes cse hold the address in one 'la t0' instead of retail's two
// bare 'lbu $v0,%lo(sym)'; the guard's $s1 does come out right, so the guard is not the wall); same 94.83 for a literal
// '[0]'; an explicit 'x & 0xFFFF' argument is byte-identical to the park (so the andi is not a cross-jump operand
// question); '(POLY_FT4 *)pBuffer + g_BattlePrimStartIndex' (realistic 40-byte-stride spelling) is 98.05 but emits
// 'addu a0,s2,a0' base-first, so the (s32) offset-first sum is what retail's operand order needs (levers.md addu lever).
// Still open: a spelling that puts the add after the load without splitting chain and add into two statements.
// Round r719-b2 (redo lane): re-measured the r678 body live - 98.05% / 352 bytes / 88 insns, 9 differing lines,
// nothing stale. Two things closed this lane. (1) A SINGLE BattleSetPolyFT4RectH13 call placed AFTER the if/else (with
// x/y/dx/flags/pPrim as shared locals) measures 78.02% / 332 / 83: it does give the one shared andi the park needs, but
// the per-arm sw to the 0x10(sp) argument slot then moves into the merged tail, so retail's two calls are confirmed.
// (2) THE MERGED TAIL IS REACHABLE: giving the SIXTH argument a shared u8 dx local ('..., dx = g_BattleTextSlotFlags[off]')
// measures 88.28% / 348 bytes / 87 insns = RETAIL'S EXACT SIZE AND COUNT, with the andi/jal/sw tail merged and arm A's
// j slot holding 'addu a0,a0,s2' exactly as retail. The whole residual is then ONE thing: cc1 2.6.0 emits BOTH volatile
// g_BattleTextSlotFlags loads adjacent at the TOP of each arm (arg2's then arg6's) because a volatile MEM argument is
// precomputed left-to-right before the other arguments, where retail has arg2's load early and arg6's load AFTER the
// prim-index mulchain and just before the j slot. So the cross-jump merge extent is downstream of the arg6 LOAD POSITION,
// not of the truncation: fix the load position and the 87-insn body closes. Tried this lane on the 88.28 body, none moved
// the load: the pointer as a POLY_FT4 *pPrim local assigned in each arm (88.28, identical), the pointer and dx as
// statements in arm order x/pPrim/dx (88.28, identical - single-use locals fold back into the arg list, so their
// lw/mulchain/addu rejoin arg1 and still land after the precomputed load). Two calls is confirmed, so one call plus
// per-arm stores is not the answer. try_flags not re-run: round r699 measured 2.7.2 = 86.97 and cdk = 66.40.
// Round r739-b2 (redo lane): the r678/r719 parks were re-measured live; the 98.05 body is 352 bytes / 88 insns, so it
// cannot link, and the linkable shape is the MERGED-TAIL one below at retail's exact 348 bytes / 87 insns.
// Order of the arm's work in retail arm A (and arm B): read1 (x), primStart lw + mulchain, read2 (arg 6), j;addu in the
// slot. Ours puts read2 next to read1 (4 insns early, into $t0 instead of retail's $v0) and sinks the prim chain below
// it; the join block ('andi / jal / sw'), both j slots, the tail AddPrim block and the prologue are already EXACT.
// Measured this lane, every one identical to the park (88.28 / 348 / 87): the arg-6 load hoisted into a u8 dx local
// assigned in a statement AFTER a pPrim local statement (so it cannot be a call-site volatile MEM), and an empty
// 'do { } while (0);' between those two statements (the levers.md block-boundary barrier is a no-op here - the RTL order
// for statements and for the arg list compiles to the same insns, so the placement comes from the scheduler's tie, not
// from expand_call's volatile precompute). Also measured: guard 'i == 0' with a literal '[0]' in arm A = 85.46 / 348 / 87
// (cc1 then builds the address once with 'lui/addiu 0' and shares it, where retail keeps two bare 'lbu $v0,%lo(sym)'
// macros) - so arm A's index-0 addressing needs the 'off == 0' guard, and that is also why retail's 'bnez s1' cannot be
// had at the same time: the two are one fold. Nothing left in this arm is an allocator question.
// Round r769-b2 (redo lane): re-measured live, 88.28% / 348 bytes / 87 insns = retail's exact size and count, 22 differing
// lines, nothing stale. The mechanism behind the r719/r739 residual is now measured, and it is NOT a precompute question:
// this cc1 expands a call's arguments in source order, so a volatile MEM argument is emitted where the argument sits.
// (A) arg6 as `g_BattleTextSlotFlags[off]` in the arg list = 98.05% / 352 / 88: the load lands AFTER the arg-1 chain, but
// the base add `addu a0,a0,s2` (last op of arg1) is emitted BEFORE it, so reorg fills the j slot with a copy of arm B's
// `andi a1,a1,0xffff` - that copy is the surplus instruction. (B) arg6 through the shared `u8 dx` statement (the park) =
// 88.28 / 348 / 87: one shared andi in the join EXACTLY as retail, but the `dx = ...` statement is emitted before the call
// and `pPrim` folds into arg1, so read2 comes BEFORE the chain and gets $t0 instead of retail's $v0. So the two halves of
// retail's shape need read2 in a statement that is emitted after the chain - i.e. a non-folded arg1.
// Measured this lane, all on the (A)/(B) bodies: (C) the arg6 read through a non-volatile array alias of the same object
// (`extern u8 g_BattleTextSlotFlagsPlain[] __asm__("g_BattleTextSlotFlags")`) = 88.05 / 348 / 87 - legal to move across
// the volatile read1, so the plain load lands even earlier, before read1; (D) a shared `s32 primOfs` assigned in each arm
// with the base add left at the call site (`(POLY_FT4 *)(primOfs + (s32)pBuffer)`, the index-first integer sum this unit
// needs) = 78.05 / 344 / 86: the non-folded statement does put the base add last (`addu a0,v0,s2`) as retail has it, but
// primOfs takes $v0, read2 sinks ABOVE the mulchain, the body loses an instruction (86) and cannot link. Pointer-typed
// `pBuffer + primOfs` in the same body is byte-identical but emits `addu a0,s2,v0` (base-first), so the integer sum is the
// right spelling and the loss is not the addu order.
// Still open, unchanged: the arm guard tests $s0 (off) where retail tests $s1 (i); `i == 0` was measured at 94.83 / 352 /
// 88 by r699 because arm A's index-0 addressing then needs a shared `la t0` instead of retail's two bare `lbu %lo` macros.
// A spelling that keeps arg1 as a real statement WITHOUT giving its value its own long-lived pseudo is the only route left;
// every one measured here either folds (read2 early) or keeps the pseudo (allocator collapses).
INCLUDE_ASM("asm/battle/nonmatchings/main/misc2", func_8007500C);

/* 88.28% / 348 bytes / 87 insns = retail's exact size and count, 22 differing lines (linkable).
    void func_8007500C(void) {
        s32 i;
        s32 off;
        s32 x;
        u8 v;
        u8 dx;
        u8 *pPrim;
        u8 *pBuffer;
        u8 **pOT;

        i = 0;
        pBuffer = g_BattlePrimBuffer;
        pOT = g_BattleCurOT;
        off = 0;
    again:
        if (g_BattleTextSlotVisible[off] != 0) {
            if (off == 0) {
                x = 0x40 - (g_BattleTextSlotFlags[off] >> 1);
                pPrim = (u8 *)(g_BattlePrimStartIndex * 40 + (s32)pBuffer);
                dx = g_BattleTextSlotFlags[off];
                BattleSetPolyFT4RectH13((POLY_FT4 *)pPrim, x, 0x2C, 0, 0, dx);
            } else {
                x = 0x9A - (g_BattleTextSlotFlags[off] >> 1);
                pPrim = (u8 *)(off + (g_BattlePrimStartIndex * 40 + (s32)pBuffer));
                dx = g_BattleTextSlotFlags[off];
                BattleSetPolyFT4RectH13((POLY_FT4 *)pPrim, x, 0xCA, 0,
                                        v = (13 * (i / 2)) & 0xFF, dx);
            }
            AddPrim(pOT[0] + 4, (u8 *)(off + (((s32 *)pOT)[12] * 40 + (s32)pBuffer)));
        }
        i++;
        off += 0x60;
        if (i < 8) goto again;
    }
*/









void BattleBuildSlotGaugePrims(void) {
    s32 slot;
    u32 value;
    u32 full;
    u32 width;
    u8 *pGraphics;
    u8 *pSlotGraphics;

    for (slot = 0; slot < MAX_PARTY_MEMBERS; slot++) {
        pGraphics = (u8 *)g_BattleGraphicsWork;
        pSlotGraphics = pGraphics + slot * 0x1E4;
        // 0x853D is the slot's (0x1E4 stride) status byte in the graphics work block.
        switch (pSlotGraphics[0x853D]) {
        case 1:
            // a value bar: two pixels per unit of the slot's display value, drawn green
            *(volatile s16 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].x0 = slot * 0x60 + (g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot] + 0x28);
            *(volatile s16 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].y0 = 0x22;
            *(volatile s16 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].x1 = slot * 0x60 + (g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot] + 0x28) + g_BattleSlotDisplayValue[slot].value * 2;
            *(volatile s16 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].y1 = 0x22;
            *(volatile s16 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].x2 = slot * 0x60 + (g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot] + 0x28);
            *(volatile s16 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].y2 = 0x26;
            *(volatile s16 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].x3 = slot * 0x60 + (g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot] + 0x28) + g_BattleSlotDisplayValue[slot].value * 2;
            *(volatile s16 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].y3 = 0x26;
            *(volatile u8 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].r0 = 0;
            *(volatile u8 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].g0 = 0xFF;
            *(volatile u8 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].b0 = 0;
            ((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].r1 = 0;
            *(volatile u8 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].g1 = 0xFF;
            ((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].b1 = 0;
            break;
        case 2:
            value = D_800CCDC4[slot].flags;
            full = D_800CCDC6[slot].flags;
            // the gauge is 56 pixels wide at 100 percent
            width = value * 100 / full * 5600 / 10000;
            *(volatile s16 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].x0 = slot * 0x60 + (g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot] + 0x28);
            *(volatile s16 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].y0 = 0x22;
            *(volatile s16 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].x1 = slot * 0x60 + 0x28 + g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot] + width;
            *(volatile s16 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].y1 = 0x22;
            *(volatile s16 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].x2 = slot * 0x60 + (g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot] + 0x28);
            *(volatile s16 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].y2 = 0x26;
            *(volatile s16 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].x3 = slot * 0x60 + 0x28 + g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot] + width;
            *(volatile s16 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].y3 = 0x26;
            if (value >= full / 4) {
                *(volatile u8 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].r0 = 0;
                *(volatile u8 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].g0 = 0;
                *(volatile u8 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].b0 = 0xFF;
                *(volatile u8 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].r1 = 0;
                *(volatile u8 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].g1 = 0;
                ((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].b1 = 0xFF;
            } else if (value >= full / 8) {
                *(volatile u8 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].r0 = 0xFF;
                *(volatile u8 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].g0 = 0xFF;
                *(volatile u8 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].b0 = 0;
                *(volatile u8 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].r1 = 0xFF;
                *(volatile u8 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].g1 = 0xFF;
                ((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].b1 = 0;
            } else {
                *(volatile u8 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].r0 = 0xFF;
                *(volatile u8 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].g0 = 0x7F;
                *(volatile u8 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].b0 = 0x7F;
                *(volatile u8 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].r1 = 0xFF;
                *(volatile u8 *)&((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].g1 = 0x7F;
                ((POLY_G4 *)((u32)g_BattleGraphicsWork + 0x740))[slot * 2 + g_BattlePrimStartIndexVolatile].b1 = 0x7F;
            }
            break;
        }
    }
}

// 92.72% at 2780 bytes / 695 insns against retail 696. Structurally COMPLETE: filtering the 201 differing diff lines for changed OPCODES leaves four (a delay-slot sll vs li+nop, one sll a1,t1,2 vs nop, and a hoisted li a1,0x14 that retail reloads), everything else is register naming. Residual: cc1 2.6.0 does not form retail biv for g_BattleSlotActorIds[slot * 0x1C] (this body emits sll/subu/sll from t1 every pass where retail walks t6 += 0x1C) and rotates the caller-saved set (the width array base is t0 in the panelMode==0 arm and a freshly computed a2 in the else arm, so the source took &width[slot] twice; the texture byte is in a0 and the width word in v0, this body has them swapped).
// LOAD-BEARING SPELLINGS: every prim store is a volatile lvalue and the index is read through g_BattlePrimStartIndexVolatile (same lever as BattleBuildSlotGaugePrims; without them the body collapses); the two quads are POLY_GT4s at gfx+0x5A0 indexed slot*2+primIndex, the panel quad at 6+primIndex; x0/x2 must be spelled origin + slot*0x60 + 0x2D, NOT slot-first (addu operand order, 90.61 with slot-first); the width term of x1/x3 wants (u16)width[slot] + 1, which keeps retail lhu+addiu.
// Tried: slot-first x spelling 90.61, (u16) width term 92.72. Next lever: permuter - structure is right, only allocation and four opcodes differ.
// 94.12% at 2780 bytes / 695 insns against retail 696 - ONE instruction SHORT, so it cannot link.
// WHAT IT TOOK THIS ROUND (92.72 -> 94.12, 201 -> 159 differing lines):
// (1) the actor-id byte offset needs its OWN for-clause IV: `for (slot = 0, actorOff = 0; slot < 3;
//     slot++, actorOff += 0x1C, ...)` with `g_BattleSlotActorIds[actorOff]`. cc1 2.6.0 will not
//     strength-reduce `slot * 0x1C` (it derives 28i as 4*(8i-i) from t1 inline - 3 insns) but it DOES
//     reduce an explicit IV, giving retail's `addiu t6,t6,0x1C` at the loop bottom. 92.72 -> 93.40.
//     Same shape and same reason as battle/main/misc1's parked func_80073538.
// (2) arm B's tail needs a `BattleWork *pState = g_BattleDisplayState;` local assigned BEFORE the
//     clut store and read after it (`if (pState->primListsPending != 0) pState->unk82 = 1;`). That is
//     what keeps the pointer in $a1 across the volatile clut store, as retail does; with two separate
//     `g_BattleDisplayState->` reads the load is emitted after the store with a nop in front of it.
//     93.40 -> 94.12, 181 -> 159 lines, and it also restored retail's prologue exactly (ra,s2,s1,s0
//     saved at 0x2C/0x28/0x24/0x20 and the $s2 slot for the constant 0xC).
// LOAD-BEARING SPELLINGS (all measured): every prim store is a volatile lvalue and the prim index is
// read through g_BattlePrimStartIndexVolatile (same lever as BattleBuildSlotGaugePrims; without them
// the body collapses); the two quads are POLY_GT4s at gfx+0x5A0 indexed slot*2+primIndex, the panel
// quad at 6+primIndex; x0/x2 must be spelled origin + slot*0x60 + 0x2D, NOT slot-first (addu operand
// order, 90.61 with slot-first); the width term of x1/x3 wants (u16)width[slot] + 1, which keeps
// retail's lhu+addiu.
// THE REMAINING ONE INSTRUCTION is the preheader: retail emits `lui v0,%hi(g_BattleSlotCountdownTimers)`
// / `addiu v0,v0,%lo` / `move t4,v0` (3 insns, the address pseudo copied into pTimer) where this body
// emits `lui t4` / `addiu t4` (2). Tried dead this round: `pLimit = g_BattleSlotCountdownTimers - 0xB;`
// in place of `pTimer - 0xB` (byte-identical). Also still off: retail does NOT hoist the 0x14 of the
// panel quad (it re-materialises `li a1,0x14` once per iteration in arm B) while this body keeps it in
// $t9, so retail's constant set is $s0=0x1A,$s1=0x1E,$s2=0xC,$t9=0xCE,$t8=the 0x68DB8BAD magic and
// this body's is $s0,$s1,$s2,$t8=0xCE,$t9=0x14,$t5=magic; and retail schedules the width/poly-index
// loads BELOW the mult/mfhi chain where this body fills that hole with them, and re-forms
// `&width[slot]` twice (t0 in the panelMode==0 arm, a freshly shifted a2 in the else arm).
// Next lever: permuter from this body - the structure is right (695 vs 696, same calls and branches),
// what is left is the constant set and that one preheader copy.
// ROUND 488 re-measured from this body (94.12% / 2780 bytes / 695 insns, 159 differing lines) and
// closed two spellings for good:
// (a) retail's eighth loop IV (`addiu t5,t5,0x8` at the loop bottom, the byte offset of
//     g_BattleSlotFlags, whose access retail does as `lui at / addu at,at,t5 / lbu`) is NOT reachable:
//     spelling it `s32 flagsOff` + `flagsOff += 8` in the for-clause and `g_BattleSlotFlags[flagsOff]`
//     measures 93.85% / 2792 bytes / 698 insns, 190 lines - cse/gcse keeps the explicit IV but the
//     extra loop-live value costs a callee-saved register ($s3 saved, frame 0x30 -> 0x38) and pushes
//     0x1A/0x1E/0xC into $s1/$s2/$s3 and 0x14 into $s0. The 8-IV set and the 7-IV set are not both
//     affordable in one body, so the missing addiu cannot be bought this way.
// (b) moving `pTimer = g_BattleSlotCountdownTimers;` / `pLimit = pTimer - 0xB;` INTO the for-clause
//     init measures 94.10% / 163 lines: it renames pLimit to $t6 and actorOff to $t7 (retail has
//     $t7/$t6) and still emits `lui t4` + `addiu t4` with no `move t4,v0`.
// (c) preset ruled out: try_flags --all --gcc gcc-2.7.2-cdk-psx gives 85.51 for this body (and breaks
//     the unit's matched functions: BattleRenderSlotStatDigits 78.94, BattleInitPanelMove 89.58,
//     BattleAddFourSlotPrims 87.69), so 2.6.0 is the right compiler here.
// ROUND 501: 94.12 -> 95.46%, and the body now has retail's exact size: 2784 bytes / 696 insns
// (the park above was 2780 / 695 and so could never link). Three findings, the first is the lever:
// (a) THE MISSING PREHEADER COPY IS THE TIMER'S STRENGTH-REDUCTION GIV. Dropping the pointer locals
//     and writing the two timer reads as subscripts - `g_BattleSlotCountdownTimers[slot]` and
//     `g_BattleSlotCountdownTimers[slot - 0xB]` - makes loop.c walk both (t4 = base+2*slot,
//     t7 = t4-0x16), and a giv whose init is the address pseudo is copied, so retail's
//     `lui v0,%hi` / `addiu v0,v0,%lo` / `move t4,v0` appears verbatim. 94.12 -> 94.96.
// (b) That is also what makes retail's EIGHTH loop IV affordable: with the two pointer locals gone,
//     an explicit `s32 flagsOff;` + `flagsOff += 8` in the for-clause and `g_BattleSlotFlags[flagsOff]`
//     now gives retail's `addiu t5,t5,8` in the bnez delay slot AND restores retail's frame/save set
//     (`sw s2,40(sp)`), i.e. the 0xC constant gets $s2. 94.96 -> 95.46. The round-488 measurement that
//     ruled this out (93.85 / 2792 / 698, $s3 saved, frame 0x38) was against the POINTER-LOCAL body,
//     where the 8-IV set really was unaffordable - do not re-use that number.
// (c) Tried dead this round: for-clause order `actorOff += 0x1C, slot++, flagsOff += 8` = 95.42 (and it
//     loses the +28 from the loop bottom entirely); `slot++, flagsOff += 8, actorOff += 0x1C` = 95.46
//     with the same 136 lines, but puts actorOff's +28 in the bnez delay slot where retail has flags'
//     +8. The panel quad's 0x14 still stays hoisted in $t9 where retail re-materialises `li a1,0x14`
//     per iteration: equal instruction count, leave it.
// WHAT IS LEFT (136 differing lines, all register naming and preheader statement order):
// (1) the three constants rotate among the saved registers - retail 0x1A->$s0, 0x1E->$s1, 0xC->$s2,
//     this body 0x1A->$s1, 0x1E->$s2, 0xC->$s0. The `li` EMISSION order already is retail's
//     (0x1A, 0x1E, 0xC), so only the hand-out differs.
// (2) the four caller-saved loop values rotate among $t5-$t8: retail actorOff=$t6, flagsOff=$t5,
//     magic=$t8, pLimit=$t7; this body actorOff=$t8, flagsOff=$t6, magic=$t7, pLimit=$t5.
// (3) the actorOff/flagsOff zero-inits sit at the TOP of the preheader; retail emits them at its END
//     (`move t6,zero` after `addiu t7,t4,-22`, `move t5,zero` after the display-state load).
// (4) arm B's clut store folds the +6 into the displacement (`sh a0,0x6E6(v0)` off `gfx+0x34*prim`)
//     where retail adds it to the index (`addiu v1,v1,0x6` ... `sh a0,0x5AE(v1)`) - same size.
// Next lever for (1)/(2): they are allocator hand-outs, so read `cc1 -da -dl -dg` on
// build/src/battle/main/misc2.c.i (the `regs to allocate` list and the priorities) rather than
// trying more spellings; nothing in the source shape moved them in six measured variants.
// Permuter run (3 min, -j 2) from this body: RESULT PERMUTER_BETTER base=2483 best=2318, NOT
// PORTED - the winning candidate changes the signature to `unsigned short func_80075938(void)` and
// hoists `u8 *new_var = &((u8 *)g_BattleGraphicsWork)[0xA248]` for one of the two v2/v3 stores, i.e.
// it is wrong code that happens to rearrange three cosmetic sites. Do not re-run it without a
// different residual.
// 95.46% at 2784 bytes / 696 insns = retail's exact size (was 94.12% / 2780 / 695, one short). Structure closed; residual is register naming only - see the note above.
// ROUND 522: re-measured 95.47 percent at 2784 bytes / 696 insns (retail's exact size), 134
// differing lines - was 136 / 95.46 with the old for-init order.
// (1) NEW LEVER, the for-CLAUSE INIT order is a real knob for the caller-saved IV hand-out:
//     `for (slot = 0, flagsOff = 0, actorOff = 0; ...)` (flagsOff before actorOff) moves
//     actorOff from $t8 to retail's $t6, 136 -> 134 differing lines. 95.46 -> 95.47. Closed.
// (2) The INCREMENT order then decides which +N lands in the bnez delay slot, and only one of
//     the two spellings keeps retail's content there: `slot++, actorOff += 0x1C, flagsOff += 8`
//     puts flagsOff's +8 in the slot (retail) and actorOff's +28 before slot++
//     - `slot++, flagsOff += 8, actorOff += 0x1C` measures the same 134 / 95.47 but swaps the
//     two increments, so keep the first order.
// (3) WHY the rest cannot move: -da -dl -dg (cc1 2.6.0, -O2 -G8) report 16 allocnos for this
//     function and every contested pseudo is a PRIORITY TIE at quotient 0 (integer
//     floor_log2(refs)*refs/live): actorOff 7 refs / 521 insns, flagsOff 7 / 520, magic
//     (0x68DB8BAD) 7 / 519, and the three constants likewise 2 refs over the whole loop. The
//     hand-out among a tied group therefore follows the allocno order, and the measured order
//     among the four caller-saved loop values is the REVERSE of their birth order (v0: born
//     actorOff, flagsOff, magic, pLimit -> handed 24, 14, 15, 13 i.e. pLimit first). Retail's
//     map (flagsOff $t5, actorOff $t6, pLimit $t7, magic $t8) needs flagsOff born LAST, i.e.
//     after the magic pseudo that the loop body creates, which no spelling of a for-init can do.
// (4) Measured dead this round: the declaration order of slot/actorOff/flagsOff (byte-identical,
//     134 lines, same as every other order - do not re-try); dropping the explicit flagsOff IV
//     for `g_BattleSlotFlags[slot * 8]` and letting loop.c make the giv (693 insns / 2772 bytes
//     / 94.96 - THREE short, the IV is required, this re-confirms round 501(b) from the other
//     side).
// (5) What is left, all allocno-order or reorg: the 0x1A / 0x1E / 0xC constants rotate the same
//     way (ours $s1 / $s2 / $s0, retail $s0 / $s1 / $s2, and the `li` emission order is already
//     retail's, so the birth order is right and only the tie order differs); pLimit and magic
//     are swapped within $t5-$t8 for the same reason; arm B's tail emits the displayState load
//     after the clut store where retail hoists it before the index chain; arm B's clut folds the
//     +6 into the displacement. Judge future attempts by the differing-line count, not the fuzzy
//     percentage (95.46 vs 95.47 here is one register).
// ROUND 583: un-parked, re-measured 95.47 percent at 2784 bytes / 696 insns (retail's exact
// size), 134 differing lines - the same body and the same number as round 522. Park stays closed;
// three measurements added, all against THIS body:
// (6) THE HAND-OUT DIRECTION of the tie group is the wall, and it is visible in two data points:
//     ours gives the group's FIRST-born allocno $t8 (this body: for-init order slot, flagsOff,
//     actorOff -> flagsOff $t8, actorOff $t6; round 522's order slot, actorOff, flagsOff ->
//     actorOff $t8), so an init permutation only decides WHICH pseudo takes $t8. Retail gives the
//     LAST-born the LOWEST register (flagsOff $t5, actorOff $t6, pLimit $t7, magic $t8), i.e. the
//     opposite scan direction; actorOff is the only member whose register is the same in both, which
//     is why every permutation tried in rounds 488/501/522/583 lands at 134-136 lines and never
//     below. Same story for the constants, where ours starts the walk one register high
//     (0x1A $s1, 0x1E $s2, 0xC $s0) and retail starts at $s0.
// (7) Presets re-screened on this body with try_flags.sh: gcc-2.7.2 94.44, gcc-2.7.2-cdk 84.65
//     (round 488's 85.51 was a different body), so XenoLibrary / 2.6.0 is confirmed again.
// (8) The other increment order, `actorOff += 0x1C, slot++, flagsOff += 8` (same last-increment
//     slot), measures the same 134 differing lines but 95.42 instead of 95.47 - keep
//     `slot++, actorOff += 0x1C, flagsOff += 8`, which is what the body below has.
// (9) The first arm's one schedule difference is sched2, not statement order: retail stores
//     width[slot] before loading g_BattlePrimStartIndex and builds the poly index below the
//     mult/mfhi chain, ours hoists the prim-index load into the mult's hole. The source already
//     has the store before the first prim store.
// ROUND 660 (redo lane): re-measured 95.47 percent / 2784 bytes / 696 insns (retail's exact size), 134
// differing lines - unchanged, park stays closed. Three measurements against this body:
// (a) DEAD, and it settles round 601(c): taking flagsOff out of the for-init clause
//     (`flagsOff = 0;` as a statement after `g_BattleDisplayState->unk82 = 0;`) is byte-identical
//     except that sched1 then emits `move t8,zero` at preheader position 0, BEFORE `move t1,zero`:
//     95.46 / 696 / 134 lines. So the position of a source IV's init inside the preheader is the
//     SCHEDULER's choice, not the source statement's - which is why retail's `move t6,zero` /
//     `move t5,zero` sit at positions 13 and 17 (interleaved with loop.c hoists and the source
//     load) and no init spelling reaches them.
// (b) PERMUTER (4 min, -j2) from this body: base=2478 best=2405, NOT PORTED. The winner is
//     `s32 primSlotB; ... primSlotB = 6;` between arm B's y3 store and its u0 store, used as the
//     v2 store's index: 95.58 percent and 129 differing lines, but 697 insns / 2788 bytes, i.e. the
//     materialised `li 6` costs the instruction retail folds into the displacement, so it can never
//     link. A bare `do { } while (0)` at the same spot (the barrier alone) is 94.22 / 697 / 177.
// (c) Nothing above moves the four caller-saved IVs or the three saved constants; rounds 522/583/
//     601 already established the hand-out is the reverse of the preheader def order and unreachable.
// ROUND 680 (redo lane): un-parked and re-measured 95.47 percent / 2784 bytes / 696
//     insns (retail's exact size), 134 differing lines - the same body and number as rounds 522/583/601. One
//     spelling measured dead on this body: the round-515 init-CHAIN lever, i.e. the two IV inits lifted out of
//     the for-clause into a statement above it (`actorOff = flagsOff = 0;` then `for (slot = 0; ...)`) = 95.46
//     / 136 lines, so the in-clause order flagsOff, actorOff stays the best. No new best; residual unchanged:
//     the qsort-tie hand-out read in 522(3)/601(c).
// PARKED 96.31% / 2784 bytes / 696 insns (= retail's exact size), 90 differing lines. Only THREE constructs left, all scheduler placement (identical instruction multiset) - see the notes above and the ROUND note below the stub.
// PARKED 96.33% / 2784 bytes / 696 insns (= retail's exact size), 88 differing lines. Only THREE constructs left, all scheduler placement (identical instruction multiset) - see the ROUND 704b2 note below the stub for what was measured.
// ROUND 733 (redo lane): un-parked, re-measured 96.33 percent / 2784 bytes / 696 insns = retail's exact size, 88 differing lines - the same body and number as round 704b2. Three spellings measured dead on THIS body:
// (a) DEAD: the u1/u3 texture sum written byte-first, '((((u8*)gfx)[0xA244] & 0x3F) + width[slot]) * 2', at all four sites, is BYTE-IDENTICAL (96.33 / 88 lines), so the lbu pair's $a0/$v0 mirror is not an operand-order question.
// (b) DEAD: arm B's panel-quad index written 'g_BattlePrimStartIndexVolatile + 6' instead of '6 + ...' at all 17 sites is BYTE-IDENTICAL as well, so the +6-folded-into-the-displacement residual is not an operand-order question either.
// (c) DEAD: hoisting arm A's 'pState = g_BattleDisplayState;' above the clut if/else chain (the obvious way to get retail's ds load in front of the index chain) makes gcc put the load in the beqz delay slot ABOVE the diamond and drops one instruction: 96.62 percent / 2780 bytes / 695 insns - cannot link. Do not retry it without a way to stop the hoist.
// Residual unchanged and now three measured constructs: arm A fills the mult/mfhi hole with the prim-index load (retail stores width[slot] first), arm A's ds-load/clut register mirror, arm B's +6 fold.
/*
void func_80075938(void) {
    s32 slot;
    s32 actorOff;
    s32 flagsOff;
    s32 width[4];
    BattleWork *pState;
    u16 clut;

    BattleBuildSlotGaugePrims();
    g_BattleDisplayState->unk82 = 0;
    for (slot = 0; slot < 3; slot++) {
        actorOff = slot * 0x1C;
        flagsOff = slot * 8;
        if (g_BattleSlotActorIds[actorOff] != BATTLE_SLOT_CHARACTER_NONE) {
            if (width[slot] < 0) {
                width[slot] = 0;
            }
            if (g_BattleDisplayState->panelMode[slot] == 0) {
                width[slot] = (100 - (g_BattleSlotCountdownTimers[slot] * 100) / g_BattleSlotCountdownTimers[slot - 0xB]) * 5600 / 10000;
                *(volatile s16 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [slot * 2 + g_BattlePrimStartIndexVolatile].x0 =
                    g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot] + slot * 0x60 + 0x2D;
                *(volatile s16 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [slot * 2 + g_BattlePrimStartIndexVolatile].y0 = 0x1A;
                *(volatile s16 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [slot * 2 + g_BattlePrimStartIndexVolatile].x1 =
                    slot * 0x60 + (g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot] + 0x2C) + ((u16)width[slot] + 1);
                *(volatile s16 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [slot * 2 + g_BattlePrimStartIndexVolatile].y1 = 0x1A;
                *(volatile s16 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [slot * 2 + g_BattlePrimStartIndexVolatile].x2 =
                    g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot] + slot * 0x60 + 0x2D;
                *(volatile s16 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [slot * 2 + g_BattlePrimStartIndexVolatile].y2 = 0x1E;
                *(volatile s16 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [slot * 2 + g_BattlePrimStartIndexVolatile].x3 =
                    slot * 0x60 + (g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + slot] + 0x2C) + ((u16)width[slot] + 1);
                *(volatile s16 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [slot * 2 + g_BattlePrimStartIndexVolatile].y3 = 0x1E;
                *(volatile u8 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [slot * 2 + g_BattlePrimStartIndexVolatile].u0 =
                    (((u8 *)g_BattleGraphicsWork)[0xA244] & 0x3F) * 2;
                *(volatile u8 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [slot * 2 + g_BattlePrimStartIndexVolatile].v0 =
                    ((u8 *)g_BattleGraphicsWork)[0xA248];
                *(volatile u8 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [slot * 2 + g_BattlePrimStartIndexVolatile].u1 =
                    (width[slot] + (((u8 *)g_BattleGraphicsWork)[0xA244] & 0x3F)) * 2;
                *(volatile u8 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [slot * 2 + g_BattlePrimStartIndexVolatile].v1 =
                    ((u8 *)g_BattleGraphicsWork)[0xA248];
                *(volatile u8 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [slot * 2 + g_BattlePrimStartIndexVolatile].u2 =
                    (((u8 *)g_BattleGraphicsWork)[0xA244] & 0x3F) * 2;
                *(volatile u8 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [slot * 2 + g_BattlePrimStartIndexVolatile].v2 =
                    ((u8 *)g_BattleGraphicsWork)[0xA248] + 4;
                *(volatile u8 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [slot * 2 + g_BattlePrimStartIndexVolatile].u3 =
                    (width[slot] + (((u8 *)g_BattleGraphicsWork)[0xA244] & 0x3F)) * 2;
                *(volatile u8 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [slot * 2 + g_BattlePrimStartIndexVolatile].v3 =
                    ((u8 *)g_BattleGraphicsWork)[0xA248] + 4;
                if (((D_800CCD6C[slot * 0xB8] | D_800CCD6E[slot * 0xB8]) & 0x8000) != 0) {
                    clut = ((u16 *)(g_BattleGraphicsWork + 0xA2AC))[3];
                } else if ((g_BattleSlotEntries[slot * 0xB8] & 0x1000) != 0) {
                    clut = ((u16 *)(g_BattleGraphicsWork + 0xA2AC))[2];
                } else {
                    clut = ((u16 *)(g_BattleGraphicsWork + 0xA2AC))[0];
                }
                *(volatile u16 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [slot * 2 + g_BattlePrimStartIndexVolatile].clut = clut;
                pState = g_BattleDisplayState;
                pState->panelActive[slot] = 1;
            } else {
                width[slot] = (100 - g_BattleSlotCountdownTimers[slot]) * 5600 / 10000;
                if (g_BattleSlotFlags[flagsOff] != 0 && g_BattleActorCharIds[slot] != 7) {
                    width[slot] = (D_800CCDC4[slot].flags * 100 / D_800CCDC6[slot].flags) * 5600 / 10000;
                }
                *(volatile s16 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [6 + g_BattlePrimStartIndexVolatile].x0 = 0xC;
                *(volatile s16 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [6 + g_BattlePrimStartIndexVolatile].y0 = 0xCE;
                *(volatile s16 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [6 + g_BattlePrimStartIndexVolatile].x1 = 0xC;
                *(volatile s16 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [6 + g_BattlePrimStartIndexVolatile].y1 = 0xCE - width[slot] * 2;
                *(volatile s16 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [6 + g_BattlePrimStartIndexVolatile].x2 = 0x14;
                *(volatile s16 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [6 + g_BattlePrimStartIndexVolatile].y2 = 0xCE;
                *(volatile s16 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [6 + g_BattlePrimStartIndexVolatile].x3 = 0x14;
                *(volatile s16 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [6 + g_BattlePrimStartIndexVolatile].y3 = 0xCE - width[slot] * 2;
                *(volatile u8 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [6 + g_BattlePrimStartIndexVolatile].u0 =
                    (((u8 *)g_BattleGraphicsWork)[0xA244] & 0x3F) * 2;
                *(volatile u8 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [6 + g_BattlePrimStartIndexVolatile].v0 =
                    ((u8 *)g_BattleGraphicsWork)[0xA248];
                *(volatile u8 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [6 + g_BattlePrimStartIndexVolatile].u1 =
                    (width[slot] + (((u8 *)g_BattleGraphicsWork)[0xA244] & 0x3F)) * 2;
                *(volatile u8 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [6 + g_BattlePrimStartIndexVolatile].v1 =
                    ((u8 *)g_BattleGraphicsWork)[0xA248];
                *(volatile u8 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [6 + g_BattlePrimStartIndexVolatile].u2 =
                    (((u8 *)g_BattleGraphicsWork)[0xA244] & 0x3F) * 2;
                *(volatile u8 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [6 + g_BattlePrimStartIndexVolatile].v2 =
                    ((u8 *)g_BattleGraphicsWork)[0xA248] + 4;
                *(volatile u8 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [6 + g_BattlePrimStartIndexVolatile].u3 =
                    (width[slot] + (((u8 *)g_BattleGraphicsWork)[0xA244] & 0x3F)) * 2;
                *(volatile u8 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [6 + g_BattlePrimStartIndexVolatile].v3 =
                    ((u8 *)g_BattleGraphicsWork)[0xA248] + 4;
                pState = g_BattleDisplayState;
                *(volatile u16 *)&((POLY_GT4 *)((u32)g_BattleGraphicsWork + 0x5A0))
                     [6 + g_BattlePrimStartIndexVolatile].clut =
                    ((u16 *)(g_BattleGraphicsWork + 0xA2AC))[1];
                if (pState->primListsPending != 0) {
                    pState->unk82 = 1;
                }
            }
        } else {
            g_BattleDisplayState->panelActive[slot] = 0;
        }
    }
}*/
INCLUDE_ASM("asm/battle/nonmatchings/main/misc2", func_80075938);





// ROUND 704b2 (redo lane): 95.47 -> 96.33% / 2784 bytes / 696 insns (retail's exact size), 134 -> 88
// differing lines. **THE GIV LEVER, and it retires the "allocator/qsort wall" reading above.** Writing
// the two byte offsets as STATEMENTS at the top of the body instead of as for-clause IVs:
//     for (slot = 0; slot < 3; slot++) { actorOff = slot * 0x1C; flagsOff = slot * 8; ...
// makes loop.c strength-reduce BOTH products, so their init copies are emitted at the END of the
// preheader (`move t6,zero` / `move t5,zero`, exactly retail's positions 20 and 23) instead of at
// source position 2. With that one change the whole 33-instruction preheader AND the 8-IV loop bottom
// (addiu t2,368 / t4,2 / a3,2 / t3,96 / t7,2 / t6,28 / t1,1 / t5,8 in the bnez slot) are now
// byte-identical to retail, and the register hand-out that rounds 522/583/601/660/680 called a
// priority-tie/qsort wall is identical too (0x1A $s0, 0x1E $s1, 0xC $s2, flagsOff $t5, actorOff $t6,
// pLimit $t7, magic $t8). So "cc1 2.6.0 will not strength-reduce slot * 0x1C" (round 476, note above)
// is true only while the product is written INLINE in the subscript.
// WHAT IS LEFT: three constructs, all SCHEDULER placement at retail's instruction count and multiset.
// (1) arm A: retail stores width[slot] before loading g_BattlePrimStartIndex and builds the poly index
//     below the mult/mfhi chain; this body fills the mult latency hole with that load (so the index
//     register is $a0 here, $v0 there). `do { } while (0);` between the width store and the first prim
//     store MEASURED DEAD: 697 insns / 177 lines / 94.22 - barriers cost code in this body (same as the
//     round-660(b) arm-B barrier), so do not re-try them.
// (2) arm A: retail hoists the g_BattleDisplayState load for `panelActive[slot] = 1` above the clut
//     index chain ($a0 + early `addu a0,a0,t1`); this body emits it after the volatile clut store ($v0).
// (3) arm B: retail adds the panel quad's +6 to the prim INDEX (`addiu v1,v1,6`, then displacement
//     0x5AE); gcc folds the 6*0x34 into the displacement (0x6E6). MEASURED DEAD: `s32 panelSlot =
//     6 + g_BattlePrimStartIndexVolatile;` makes gcc hoist the whole index chain out of the loop and
//     collapses the function to 569 insns / 76.71 - never spell it with a local.
// (4) cosmetic leftovers: the texture-byte pair is $a0/$v0 swapped twice, and one reorg row
//     (`sll a2,t1,0x2` in the beqz slot vs `li v0,0x7`).





// ROUND 601 (redo lane): un-parked and re-measured 95.47 percent / 2784 bytes / 696 insns =
// retail's exact size, 134 differing lines (54 diff rows, all but three a register NAME). Two
// measured and one diagnostic, all against the body below:
// (a) DEAD: an empty `do { } while (0);` between `g_BattleDisplayState->unk82 = 0;` and the `for`
//     is byte-identical (95.47 / 134 lines). The 2.6.0 block barrier that closed battle/misc33 and
//     world_map/misc6 has nothing to split here - the for-init already starts a block.
// (b) DEAD: `for (slot = 0, actorOff = 0, flagsOff = 0; ...)` = 95.46 / 136 lines. Re-confirms
//     round 522 on this body: the for-init order flagsOff-first is the one to keep.
// (c) THE DIAGNOSTIC THAT CLOSES THE HAND-OUT: the caller-saved hand-out is the exact REVERSE of
//     the preheader's def order. Retail's own preheader emits magic(0x68DB8BAD) at insn 2,
//     pLimit(timerBase-0xB) at 12, actorOff's `move t6,zero` at 13, flagsOff's `move t5,zero` at
//     15, and its hand-out is t5 flagsOff / t6 actorOff / t7 pLimit / t8 magic - a clean
//     reversal. Ours emits the two source inits at preheader positions 2-3 and the loop.c
//     invariants after them (magic 5, pLimit 13), so our IVs can never be born last: every
//     for-init permutation moves WHICH of the two takes t8 and none can put flagsOff after magic.
//     The only shape whose IV inits are born from strength_reduce instead of the source is already
//     measured dead on the instruction count (rounds 501b/522(4): 693 insns, 3 short). Same
//     reading for the 0x1A/0x1E/0xC set: their source birth order IS retail's emission order and
//     the hand-out is a 3-cycle of it (qsort tie, all three 2-ref), i.e. not reachable from C.
// (d) The three non-register rows, all at retail's size: arm B's clut store folds the +6 into the
//     displacement where retail adds it to the index, and the panelActive address chain plus the
//     `sll a2,t1,2` / `li v0,0x7` pair sit in each other's delay slots (reorg). Won't move the
//     hand-out.






void BattleDrawFrameScreenMode1(void) {
    if (g_BattleFrameDrawSuppressed == 0) {
        BattleExpandSlotRects();
        BattleRenderSlotStatDigits();
        func_80075938();
        func_80073538();
        BattleAddScrollRowPrims();
        func_80073B64();
        BattleAddTwoPrimLists();
        BattleAddThreeFlaggedPrimLists();
        func_8007500C();
        BattleAddThreePrimLists();
        BattleAddDisplayStatePrims();
        BattleUpdateRotationBuffer();
        BattleAddPanelAndSlotPrimLists();
        func_80088B80();
        BattleAddSpriteColumnPrimLists();
    }
}


void func_800764B4(void) {
    g_DebugPageIndex = 0;
    BattleExpandSlotRects();
    func_801DE594();
    BattleAddPanelAndSlotPrimLists();
}

void BattleDrawFrameScreenMode2(void) {
    BattleExpandSlotRects();
    func_80073538();
    BattleAddThreeFlaggedPrimLists();
    func_8007500C();
    BattleAddPrimAndRenderObject();
    BattleAddPanelAndSlotPrimLists();
    func_80088B80();
    BattleAddSpriteColumnPrimLists();
}

void BattleDrawFrameByScreenMode(void) {
    switch (g_BattleDisplayMode) {
    case 0:
        func_800764B4();
        break;
    case 1:
        BattleDrawFrameScreenMode1();
        break;
    case 2:
        BattleDrawFrameScreenMode2();
        break;
    }
}

void BattleInitPanelMove(s32 slot) {
    BattleWork *pWork;
    u16 *pOrigin;
    mem_addr origins;
    s32 index;
    s32 base;
    s32 offset;
    s32 offset2;
    s32 height;
    u32 divisor;
    s32 scaled;

    index = g_BattleSlotPageIndex * 3 + slot;
    origins = (mem_addr)g_BattleSlotScreenOrigins;
    pOrigin = (u16 *)(index * 2 + origins);
    base = *pOrigin;
    g_BattleDisplayState->y = 0x1C;
    offset = base + 0x48;
    g_BattleDisplayState->x = slot * 0x60 + offset;
    if (g_BattleSlotFlags[slot * BATTLE_SLOT_FLAGS_STRIDE] != 0 && g_BattleActorCharIds[slot] != 7) {
        offset2 = *pOrigin + 0x44;
        g_BattleDisplayState->y = 0x24;
        g_BattleDisplayState->x = slot * 0x60 + offset2;
    }

    g_BattleDisplayState->xTarget = 0x10;
    g_BattleDisplayState->yTarget = 0x98;
    pWork = g_BattleDisplayState;
    height = pWork->x - 5;
    pWork->xStep = height - pWork->xTarget;
    divisor = pWork->y + 5;
    pWork->yStep = pWork->yTarget - divisor;
    divisor = pWork->yStep;
    scaled = (pWork->xStep << 8) / divisor;
    pWork->panelScale = 0x800;
    g_BattleDisplayState->moveSteps = BATTLE_MOVE_STEPS_PER_FRAME;
    pWork->yStep = 0x100;
    do { // a unit so the cluster keeps retail's place after the 0x5C pair
        pWork->xOffset = 0;
        pWork->yOffset = 0;
        pWork->panelAngle = 0;
    } while (0);
    pWork->xStep = scaled;
    g_BattleDisplayState->sizeSteps = 1;
    g_BattleDisplayState->panelMode[slot]--;
}

/*
97.94% at retail's exact 728 bytes (the body compiles to 724 - ONE instruction short).
What it took, in order: (1) `extern s32 g_BattlePrimStartIndexTable[]
__asm__("g_BattlePrimStartIndex");` plus `pCtx = g_BattlePrimStartIndexTable;` is
what makes cc1 2.6.0 hold that address in $s0 across both func_80025FA8 calls
(retail: `lui s0,%hi` / `addiu s0,%lo`, then `lw a3,0(s0)` twice). A scalar extern,
a pointer local, `&g_...` through mem_addr and a `*(s32 *)` cast all rematerialise
`lui/lw` per call site (95.90 for the whole body). The array type has to be a
SEPARATE declaration with that asm label: retyping the shared scalar breaks the
other functions in this file. This bought 95.90 -> 97.94; add the declaration back
before un-parking.
Residual is exactly two coupled reorg decisions, and both are the lever
[g-rotated-entry-j-to-bottom-test]: retail evaluates the loop condition in the
PREHEADER and `j`s straight to the SINGLE bottom test, so `lbu v0,0x77(state)` /
`j .L80076908` / `sll v0,v0,1` (count*2 in the j delay slot) is the preheader's own
evaluation, and the bottom test body is `lbu / addiu s0,s0,2 / sll v0,v0,1 / slt /
bnez` with `ori a1,0x1` (SetSemiTrans' flag, re-materialised per iteration) in the
bnez delay slot. Every loop spelling gives the ROTATED form instead - the entry's
own inline branch, ONE count*2 (evaluated at the bottom only, which is the missing
4 bytes), the j init `sll s0,s0,1` parked in the j delay slot, and `li a1,0x1`
HOISTED into the preheader (where retail has `nop`). That lever records the shape as
unreachable from any spelling under gcc 2.6.0, 2.7.2 and 2.7.2-cdk (round 398,
battle/main/misc1 func_800723E0, probed with cc1_probe.sh), so the two residuals are
one blocker, not two:
(a) retail has the j init `sll s0,s0,1` BEFORE the second call (inside the arg
setup, right after the second `lhu v0,0x104(v1)`) and `sll v0,v0,1` (the entry
test's count*2) in the `j` delay slot; this body puts the j init in that delay slot
and shares ONE sll between the entry test and the loop bottom, hence 4 bytes short.
Writing `j = idx * 2;` as its own statement before the call puts the sll where
retail has it but takes $s0 earlier, pushes the state pointer into $t0 and scores
95.63 - retail's placement needs the insn at the END of the argument setup, which
no statement order reaches (no scheduler in this unit's preset).
(b) `li a1,0x1` (SetSemiTrans' flag) is re-materialised in the loop back-edge delay
slot in retail; this body hoists it above the loop (the same 4 bytes), which also
frees $a1 and makes the later sizeSteps counter $a1 instead of retail's $a3.
(b) NOTE the third residual, the 2nd call's arg setup: retail emits `sll a2,a2,0x4`
right after `addu a2,a2,s0` and `addiu a2,a2,14184` two slots later, with `sll
s0,s0,0x1` in the slot this body uses for `addiu a2,a2,14184`. Same insn count,
just interleaved - do not chase it before (a)/(b), which are 4 bytes short.
Also tried and measured: `mem_addr primStart = (mem_addr)&g_BattlePrimStartIndex;`
plus `*(s32 *)primStart` (95.90, identical - it folds), and `off` inlined into the
call (identical 97.94 / 724). Two earlier sessions ran 4-minute permuter runs from
91.53 and from this body; both were worthless under objdiff.
   The do/while(0) unit around the two package calls and the 0x104/0x106 updates
   is load-bearing too (permuter find, worth 2 points).
*/
// Re-measured this round after unpark: 97.94%, 724 bytes / 181 insns against retail's 728 / 182.
// The single missing instruction is retail's SECOND count*2 shift. Retail computes 'j = idx * 2' in
// the 2nd func_80025FA8 argument setup (sll s0,s0,1 before the jal) and then emits count*2 twice:
// once in the 'j .L80076908' delay slot at loop entry and once at the loop bottom (sll v0,v0,1
// before slt). This body emits the j init in the 'j' delay slot and the entry jumps INTO the
// bottom's sll, so the two count*2 computations CSE into one: 4 bytes short, and the second
// residual (retail's li a1,1 in the loop-back delay slot vs this body's hoisted copy) is the
// same 4 bytes. Recorded unreachable from any spelling under gcc 2.6.0 / 2.7.2 / 2.7.2-cdk
// (round 398 probe).
// 97.94%, 724 bytes / 181 insns against retail 728 / 182 (re-measured this round after unpark; unchanged).
// The single missing instruction is retail's SECOND count*2 shift, one blocker not two:
// retail computes j = idx*2 inside the 2nd func_80025FA8 argument setup (sll s0,s0,1 mid
// arg stores, at idx's death point) and then emits count*2 twice - once in the 'j .L80076908'
// delay slot at loop entry and once at the loop bottom (sll v0,v0,1 before slt). This body
// emits the j init in the 'j' delay slot and the entry jumps INTO the bottom's sll, so the
// two count*2 computations CSE into one; retail's li a1,1 in the loop-back delay slot vs
// this body's copy in the preheader is the same 4 bytes.
// Tried this round, all identical 97.94 / 724: explicit if(j<count*2){do{...}while(...)}
// preheader (gcc 2.6.0 collapses it back to the for form). Prior rounds, do not repeat:
// j = idx*2 as its own statement before the call (95.63, takes s0 early and pushes the state
// pointer into t0), mem_addr + *(s32 *) primStart (95.90), off inlined into the call (identical),
// and two 4-minute permuter runs (worthless). Lever [g-rotated-entry-j-to-bottom-test] records
// the rotated shape as unreachable from any spelling under gcc 2.6.0 / 2.7.2 / 2.7.2-cdk
// (round 398 cc1_probe.sh).
// 97.94%, 724 bytes / 181 insns against retail 728 / 182 (re-measured this lane, unpark + diff).
// One missing instruction, one blocker: retail emits count*2 TWICE - in the 'j .L80076908' delay slot
// (entry test) and again at the loop bottom before slt - while this body routes the entry 'j' INTO the
// bottom's 'sll', so the two shifts share one block and CSE into one. Coupled to it: retail computes
// 'j = idx * 2' inside the 2nd func_80025FA8 argument setup (sll s0,s0,1 between sll a2,a2,4 and
// addiu a2,a2,14184) and its 'li a1,1' (SetSemiTrans flag) sits in the loop-back bnez delay slot, where
// this body has it in the preheader and a 'nop' in that slot (same 4 bytes; also moves sizeSteps to a1
// instead of retail's a3). Lever [g-rotated-entry-j-to-bottom-test]: probed unreachable from any spelling
// under gcc 2.6.0 / 2.7.2 / 2.7.2-cdk (round 398, cc1_probe.sh). Prior rounds, do not repeat: j = idx*2
// as its own statement before the call (95.63, takes s0 early, pushes the state pointer into t0),
// mem_addr + *(s32 *)primStart (95.90), off inlined into the call (identical 97.94), do/while(0) unit
// around the two package calls + the 0x104/0x106 updates (load-bearing, permuter find, +2 pts),
// explicit if(j<count*2){do..}while preheader (byte-identical), two 4-minute permuter runs (worthless).
// The array-typed extern for g_BattlePrimStartIndex must stay a SEPARATE declaration with that asm label;
// retyping the shared scalar breaks the other functions in this file.
// Round 641 re-measured: 97.94%, 724 bytes vs retail 728 (181 vs 182 insns) - one instruction short, so it cannot link as-is; the residual is retail's 'li a1,1' in the loop-back bnez delay slot plus 'sll s0,s0,1' hoisted before the call, i.e. the rotated-entry shape above. Park unchanged.\n
// Round 662 re-measured (unpark + diff): 97.94%, 724 bytes / 181 insns against retail 728 / 182. The single
// missing instruction is retail's SECOND count*2 shift: retail's entry test computes 'lbu count' then
// 'sll v0,v0,1' in the 'j' delay slot and jumps to the shared 'slt' (target +0x1f8), while this body's
// entry jumps to the shared 'sll' (target +0x1f0) and reuses it, so the two count*2 shifts CSE into one.
// Same 4 bytes: retail re-materialises SetSemiTrans' 'li a1,1' in the loop-back bnez slot where this body
// hoists it to the body top (and the sizeSteps counter is then a1 instead of retail's a3).
// Tried THIS round, each scored: idx reused as the loop variable ('idx *= 2;' + 'for (; idx < ...; idx += 2)')
// 96.70 / 724 (also moves the 2nd call's 'lw a3,0(s0)' one slot), 'while (j < ...) { ...; j += 2; }' identical
// 97.94 / 724, an empty 'do { } while (0);' between 'off2 = ...' and the SetSemiTrans call inside the body
// (aimed at loop.c's hoist of the constant argument) byte-identical 97.94 / 724, preset screens
// try_flags.sh gcc-2.7.2 94.92 and gcc-2.7.2-cdk 90.64 (so the unit's 2.6.0 is right and a preset switch
// cannot buy this). Lever [g-rotated-entry-j-to-bottom-test] stands: retail's shape is a duplicated exit-test
// evaluation cross-jumped onto ONE comparison, which no source spelling reaches in 2.6.0 / 2.7.2 / cdk.
// Round 681: 98.54%, 728 bytes = retail's EXACT size, 182 insns (16 differing lines, down from 29).
// THE POPULATED-ENTRY WALL IS BEATABLE, and this body beats it: levers [g-rotated-entry-j-to-bottom-test]
// records retail's rotated entry (preheader eval + 'j' straight to the single bottom 'slt', count*2 in the
// j delay slot) as unreachable from any spelling - it is reachable. What did it: hoist the loop-index init
// out of the 'for' header to its own statement BEFORE the second func_80025FA8 call, i.e.
// 'k = state->scaledPanelPackageCount; off = k * 0x50 + 0x3768; j = k * 2;' then the call, then
// 'for (; j < state->scaledPanelPackageCount * 2; j += 2)'. The multiply is then emitted before the jal and
// the filler puts it inside the argument setup exactly where retail has 'sll s0,s0,1' (182 insns, 728 bytes);
// with 'for (j = idx * 2; ...)' the init sinks into the preheader after the call and the entry test's
// count*2 CSEs with the bottom one (181 insns, 724 bytes - the old 97.94 park).
// Two edits from the permuter carried the rest of the way (base 655 -> 325 -> 255):
//   (1) 'k = func_80025FA8(...); state->scaledPanelPackageCount += k;' instead of '+=' on the call (96.04),
//   (2) 'unsigned short off' instead of 's32 off' for the idx*0x50+0x3768 package offset (98.18), then
//       reusing that one temp for the count read instead of a separate 'idx' (98.54). off only ever holds
//       idx*0x50+0x3768 <= 0x8718, so the u16 is value-preserving here, not a wrapper.
// Remaining residual, two groups, both pure register choice at retail's exact size (so this body LINKS but
// is not instruction-identical): (a) the count temp sits in $t0 here where retail coalesces it into the
// loop index's callee-saved $s0 ('lbu s0,119(v1)' then in-place 'sll s0,s0,1'; here 'lbu t0,119(v1)' +
// 'sll s0,t0,1'), which also makes the later sizeSteps counter $t0 instead of retail's $a3;
// (b) the 2nd call's context arg 'lw a3,0(s0)' is emitted after the state-pointer 'lui/lw' instead of
// before it (2 instructions displaced, no size change).
// Dead on this body: 'j *= 2' in place (181 insns, the multiply sinks to the entry delay slot again),
// 'for (; idx < ...; idx += 2)' reusing the index as the counter (181), a fourth permuter run from this
// body (PERMUTER_NONE base=255 best=255), and every preset switch (2.7.2 94.92, cdk 90.64 vs 2.6.0 98.54).
// Prior rounds, still dead: 'mem_addr + *(s32*)' primStart (95.90), off inlined into the call (97.94),
// 'j = idx*2' before the call WITHOUT the permuter's two edits (95.63 - the same 182-byte shape, 4 wrong
// registers), do/while(0) around the two package calls + the 0x104/0x106 updates (load-bearing, keep it).
/*
void func_80076710(s32 slot) {
    u16 v[8];
    s32 i;
    s32 j;
    s32 k;
    unsigned short off;
    s32 off2;
    s32 *pCtx;

    for (i = 0; i < g_BattleDisplayState->moveSteps; i++) {
        *(s32 *)((u8 *)g_BattleDisplayState + 0x64) -= *(s32 *)((u8 *)g_BattleDisplayState + 0x54);
        *(s32 *)((u8 *)g_BattleDisplayState + 0x6C) += *(s32 *)((u8 *)g_BattleDisplayState + 0x5C);
        v[0] = (*(u32 *)((u8 *)g_BattleDisplayState + 0x64) >> 8) + *(u16 *)((u8 *)g_BattleDisplayState + 0x34);
        v[4] = (*(u32 *)((u8 *)g_BattleDisplayState + 0x6C) >> 8) + *(u16 *)((u8 *)g_BattleDisplayState + 0x44);
    }

    g_BattleDisplayState->moveSteps = 0;
    // a statement unit: this block is scheduled as one, which is what keeps retail's
    // ordering of the two package calls and the 0x104/0x106 updates.
    do {
    pCtx = g_BattlePrimStartIndexTable;
    *(u8 *)((u8 *)g_BattleDisplayState + 0x77) = 0;

    *(u8 *)((u8 *)g_BattleDisplayState + 0x77) =
        func_80025FA8(g_BattleSpriteArchive, 0x52, g_BattleGraphicsWork + 0x3768, *pCtx,
                      v[0], v[4], *(u16 *)((u8 *)g_BattleDisplayState + 0x104),
                      *(u16 *)((u8 *)g_BattleDisplayState + 0x104),
                      *(u16 *)((u8 *)g_BattleDisplayState + 0x106));

    k = *(u8 *)((u8 *)g_BattleDisplayState + 0x77);
    off = k * 0x50 + 0x3768;
    j = k * 2;
    k = func_80025FA8(g_BattleSpriteArchive, 0x53, off + (s32)g_BattleGraphicsWork, *pCtx,
                      v[0], v[4], *(u16 *)((u8 *)g_BattleDisplayState + 0x104),
                      *(u16 *)((u8 *)g_BattleDisplayState + 0x104),
                      *(u16 *)((u8 *)g_BattleDisplayState + 0x106));
    *(u8 *)((u8 *)g_BattleDisplayState + 0x77) += k;

    for (; j < *(u8 *)((u8 *)g_BattleDisplayState + 0x77) * 2; j += 2) {
        off2 = (j + g_BattlePrimStartIndex) * 40 + 0x3768;
        SetSemiTrans((u8 *)(off2 + (s32)g_BattleGraphicsWork), 1);
    }

    *(u8 *)((u8 *)g_BattleDisplayState + 0x87) = *(u8 *)&g_BattlePrimStartIndex;

    for (k = 0; k < g_BattleDisplayState->sizeSteps; k++) {
        *(u16 *)((u8 *)g_BattleDisplayState + 0x104) += 0x66;
        *(u16 *)((u8 *)g_BattleDisplayState + 0x106) += 0x80;
    }
    g_BattleDisplayState->sizeSteps = 0;

    if (v[0] <= *(u32 *)((u8 *)g_BattleDisplayState + 0x3C)) {
        *(u8 *)((u8 *)g_BattleDisplayState + slot + 0x90) = 1;
    }
    } while (0);
    if (v[4] >= *(u32 *)((u8 *)g_BattleDisplayState + 0x4C)) {
        *(u8 *)((u8 *)g_BattleDisplayState + slot + 0x90) = 1;
    }
}*/
INCLUDE_ASM("asm/battle/nonmatchings/main/misc2", func_80076710);







void BattleLoadImageAndSync(RECT *pRect, u_long *pData) {
    LoadImage(pRect, pData);
    DrawSync(0);
}


void BattleDrawSpritePackage(s32 arg0, s32 arg1, s16 arg2, s16 arg3) {
    func_8002675C(g_BattleSpriteArchive, arg0, arg1, g_BattlePrimStartIndex, arg2, arg3, 0x1000);
}

void BattleDrawSpritePackageHalfScale(s32 arg0, s32 arg1, s16 arg2, s16 arg3) {
    func_8002675C(g_BattleSpriteArchive, arg0, arg1, g_BattlePrimStartIndex, arg2, arg3, 0x800);
}

