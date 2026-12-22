#include "common.h"
#include "system/memory.h"
#include "field/main.h"
#include "field/actor.h"
#include "field/camera.h"
#include "field/effects.h"
#include "main/game.h"
#include "psyq/libgpu.h"
#include "psyq/libgte.h"
#include "system/model.h"

extern void ArchiveCdDataSync(int mode);


// Best attempt, 98.45% at 668 bytes against retail's 672 (ONE instruction short,
// so it can never link). Structure, every call and the whole instruction
// multiset match; the residual is one scheduler placement. Levers that DID land,
// and are in the parked body:
//  - an empty `do { ... } while (0);` around each of the three trailing ambient
//    read+store statements: sched1 otherwise hoists the third `lhu` into the
//    second one's load-delay slot with a fresh $v1 (89.37 -> 95.24, and that
//    whole block then matches retail instruction for instruction).
//  - an empty `do { ... } while (0);` around the two 0x14-byte light copies:
//    without it sched1 floats the 22-instruction copy block up into the third
//    light's `lhu` load-delay slot (95.24 -> 98.45).
// Give each light its own
// pointer local (`pLight1 = &pLights[1]`) and use it for BOTH the `vx` store and
// the func_80030A30 argument - that is what makes the store `sw $v0,332($s1)`
// and the argument `addu` instead of a rematerialised `lui $at` + `sw
// %lo(g_Scene+332)` (92.40 -> 93.66). Facts: the three 0x14-byte lights sit
// directly after g_Scene at +0x138/+0x14C/+0x160 (g_WorldScale is g_Scene+0x134)
// and the ambient colours at +0x174/+0x176/+0x178; the camera vectors retail
// reaches as `addiu $a1,$s1,-0x110` are g_CameraEye/At/Up at g_Scene-0x110,
// -0x100, -0xF0, and plain &g_CameraEye gives a separate lui/addiu pair that
// cannot match, so the casts off &g_Scene stay.
typedef struct {
    s32 vx;
    s32 vy;
    s32 vz;
    s16 r;
    s16 g;
    s16 b;
    s16 pad12;
} FieldLight; // Size: 0x14

extern VECTOR g_CameraEye;
extern VECTOR g_CameraAt;
extern VECTOR g_CameraUp;
extern void func_80030A30(int index, FieldLight* pLight);
extern void func_80030B14(MATRIX* pMatrix);

// .bss
extern s32 D_800AFACC;
extern s32 D_800AFAD0;
extern s16 D_800AFAD4;
extern s16 D_800AFAD6;
extern s16 D_800AFAD8;
extern s32 D_800AFAE0;
extern s32 D_800AFAE4;
extern s16 D_800AFAE8;
extern s16 D_800AFAEA;
extern s16 D_800AFAEC;
extern s32 D_800AFAF4;
extern s32 D_800AFAF8;
extern s16 D_800AFAFC;
extern s16 D_800AFAFE;
extern s16 D_800AFB00;
extern s16 D_800AFB04;
extern s16 D_800AFB06;
extern s16 D_800AFB08;

// Round 471: 98.45% / 668 bytes, ONE instruction short of retail's 672. The two
// residuals round 394 left are both closed (see the lever list above), and the
// remaining row is a three-way contest between the third light's `pData++` skip,
// the call's `li a0,0x2` and `addiu a1,s1,352`, over one load-delay slot and the
// jal slot. Retail: `lhu v0,0(s0) / nop / sll / sh` then the copies then
// `jal / addiu s0,s0,4`, with `li a0,0x2` + `addiu a1,s1,352` hoisted to the head
// of the light's block and the copies in $v0/$v1/$a2/$a3. The parked body has the
// copies in retail's place but pays for it: the skip's `addiu s0,s0,4` fills the
// `lhu` load-delay slot (retail's `nop`), which pushes `li a0,0x2` into the jal
// slot and frees $a0, so the copies land in $v0/$v1/$a0/$a2. Measured this round,
// all 668 bytes / 167 insns and all still short by one, i.e. each variant just
// moves the missing slot around: the skip after the copy block (natural source
// order, no barrier) 95.24 at 43 differing lines - the copies hoist and the skip
// lands in the jal slot as retail has it; skip after the barrier block 97.26;
// skip as the barrier block's last statement 97.26; skip as its first statement
// 97.26 (there `addiu a1,s1,352` takes the load slot and `li a0,0x2` the jal
// slot). build/src/field/main/misc3.c.i compiled with the unit cc1 plus
// -fno-schedule-insns (and
// -fno-schedule-insns2 on top) is retail's exact stream INCLUDING the load-delay
// nops, so the mover is sched1's forward delay-slot fill, not the source order.
// gcc-2.7.2-cdk measures the same 98.45 and 2.6.0 the same 93.66 as before, so it
// is not a preset question. Dead earlier: element-wise field copies (70.00), a
// volatile copy source (turns it into memcpy calls), a volatile D_800AFB00.
// Next lever: something that gives those two call-argument insns a home before the
// load slot, or closes the slot with a conflicting instruction.
// Best 98.45% / 668 bytes against retail's 672 (one instruction short). Every
// variant measured this round is in the Round 471 note above; the mover is sched1's
// forward delay-slot fill.
// Round 479: re-measured 98.45% / 668 bytes against retail's 672 (retail 168 insns,
// this body 167), the same residual round 471 left, and the permuter is out: a
// 3-minute run reports PERMUTER_NONE base=260 best=260 over 1624 iterations.
// THE RESIDUAL IS ONE INSN, and its cause is register allocation, not statement order:
// retail's third light block hoists the call's argument constant (`li a0,0x2`) to the
// block head, which keeps a0 live across the 22-instruction light copy, so the copy
// loads take a2/a3 and the pData skip fills the jal slot (`addiu s0,s0,4`) while the
// third colour `lhu` pays a load-delay nop. This body sinks the constant to the jal slot
// instead, which frees $a0 for the copy (loads in $v0/$v1/$a0/$a2), puts the skip in
// the `lhu` load-delay slot and leaves the function 4 bytes short. cc1's own .s shows
// the same split at -O2 (blocks 1 and 2 emit their `li $4` at the head, block 3 does
// not) while `addu $5,$17,352` IS hoisted in block 3, so the hoist machinery works on the
// second argument's computation and not on the constant: once local-alloc gives $a0 to a
// copy load, sched2 can never move the constant above it (WAW). Round 479 measured dead
// on this body, all 668 bytes / 167 insns and the same 21 differing lines: a named
// `s32 lightIndex = 2;` passed to the call (copy-propagated, byte-identical), and a single
// do-while barrier wrapping the copies AND the call (byte-identical). Round 471's four
// skip-position variants (95.24 / 97.26 x3) stand. Not a preset question (round 471:
// gcc-2.7.2-cdk 98.45, 2.6.0 93.66).
// Round 552 re-measured 98.45% / 668 bytes (retail 672 / 168 insns, this body 167) and
// corrected the -fno-schedule-insns claim above: build.ninja's cc1 arguments line does
// not list the sched flags but BOTH are on at -O2 (each changes the output), and
// -fno-schedule-insns is not retail - it rebuilds the frame as 48 bytes with s0-s4 saved
// (mask 0x801f) against retail's 40 / 0x8007. -fno-schedule-insns2 keeps the frame and
// only sinks `addu $5,$17,352`, so the residual survives it too. The real shape of the
// block: gcc emits the `li $4,2` AFTER the `jal` (delay-slot fill) and `addu $5` before
// it, so only a schedule that puts the constant above the 22-insn copy lets the copy
// take a2/a3 and the copy's $4 load is what blocks it (WAW) - circular, as noted.
// New variants measured dead this round, both aimed at making the third light's own
// `pData++` disappear from the lhu load-delay slot (retail has a nop there):
// third colour read as `pData[0]` with the advance as a separate `pData += 2` statement
// after the copy barrier -> 97.26 / 668 / 167, the increment lands immediately BEFORE
// the jal (never in it) and `addu $5,$17,352` falls into the lhu load-delay slot
// instead; the same without the barrier -> 95.24 / 668 / 167, the copy loads float up
// into the third light's block (the barrier is what pins them, and with it the
// increment cannot reach the jal slot). Also dead: `pData += 4` for the same statement
// (2 too many bytes, addiu +8, otherwise 98.45). Park on the tie.
// Compiler screen: 98.45 under Default and under gcc-2.7.2-cdk (identical body,
// -G8), 93.66 under gcc-2.6.0, 81.90 under cdk -G0 - the residual `li a0,0x2`
// hoisted above the third light's block is the same gcc 2.7.2 scheduling wall in
// every preset, so this park is not a compiler mismatch.
// Round 597 (redo lane) re-measured the park body at 98.45% / 668 / 167 and closed the
// BLOCK-BOUNDARY axis on it. What the stream needs is BOTH halves at once: a0 held by
// the constant across the 20-insn copy (so the copy loads take v0/v1/a2/a3) AND the copy
// group scheduled BELOW the third colour's `sll`/`lui`/`sh`. Every barrier position that
// pins the copies also frees a0, and every body that blocks a0 lets the copies float up:
// (1) plain `pLights[1] = pLights[0]; pLights[2] = pLights[0];` with NO barrier -> 95.24
//     / 668 / 167. This is the closest structurally: the `li a0,0x2` IS hoisted to the
//     block head and the skip IS in the jal slot, and the only residual is that sched2
//     moves all ten copy insns above the last colour's `sll`/`sh` (copy loads in
//     v1/a2/a3/t0 because v0 still holds the colour), i.e. 43 differing lines.
// (2) empty `do { } while (0);` between the colour store and the copies, copies + call in
//     the one block -> 97.26 / 668 / 167 (23 lines) with or without the `pData++` before
//     the copies: a0 free again (copy loads v0/v1/a0/a2), skip in the lhu slot.
// (3) the colour store moved INSIDE the barrier together with the copies and the call ->
//     94.88 / 668 / 167 (45 lines): the li does hoist and a0 stays blocked (v1/a2/a3/t0),
//     but the copies then float above the sll/sh from inside the same block.
// So the pin and the register are exclusive through the barrier, and (1) is the one body
// worth a fresh idea: something other than a block boundary that keeps the copy group
// below the colour store (a scheduling dependency, not a label). Not the permuter
// (round 479: PERMUTER_NONE base=260 best=260) and not a preset (screen above).
// Round 638 (park lane) re-measured 98.45 / 668 / 167 and re-read the cause as a
// LOCAL-ALLOC TIE, not a scheduling wall: every single-ref quantity in this block (the
// call's const 2 and each of the copy loads) has priority floor_log2(1)*1/live = 0, so
// local-alloc's qsort over equal keys is what decides whether a0 goes to the const
// (retail: copies take v0/v1/a2/a3) or to a copy load (this body: v0/v1/a0/a2, and the
// displaced const is what the jal slot then holds). That is why the barrier-free body
// (95.24, a0 blocked, copies in v1/a2/a3/t0 above the colour store) and this one hold the
// same order and differ by exactly the const's position. Four new spellings, all dead:
// (a) `((volatile FieldLight*)pLights)[1] = ...` as an aliasing barrier to pin the copy
//     group below the colour store -> the volatile struct copy becomes a `memcpy` CALL
//     (161 insns / 644 / 76.35, s2-s4 saved), so volatility is not a pin here.
// (b) chained `pLights[1] = pLights[2] = pLights[0];` -> 95.15 / 668 / 167: a0 IS blocked
//     (copies v1/a2/a3/t0) but the group floats above the colour's sll/sh (43 lines) and
//     the second group reads 0x160 rather than 0x138.
// (c) a barrier around only the FIRST copy, the second left with the call -> 98.45 / 668 /
//     167, byte-identical: gcc merges the label back, so block B (where the a0 contest is
//     decided) cannot be shrunk without losing the pin.
// (d) the three trailing colour `do { } while (0)` wrappers removed -> 95.23 / 656 / 164:
//     they are load-bearing, they pin the read/shift/store order of D_800AFB04/06/08.
// Left: only the block's quantity ORDER moves that tie, and no spelling reached it in five
// rounds (permuter included). Not a preset (screen above).
// Round 597 (redo): 98.45% / 668 bytes (retail 672 / 168 insns, this body 167).
// Round 659 (park lane): 98.45% / 668 bytes / 167 insns re-measured (retail 672 / 168).
// Three new boundary placements, closing the region-head axis on the a0 tie:
// (A) the copies' barrier MOVED onto the last colour instead (barrier around `D_800AFB00 = (u_short)*pData++ << 3;`,
//     skip + copies + call in one region) -> 98.21% / 672 bytes / 168 insns: retail's exact SIZE, the ten copy
//     insns land exactly where retail has them (after the colour's sll/sh) and the copy loads are v0/v1/a0/a2,
//     but the const can no longer reach the region head: it stays in the jal slot and the region's other hoist
//     (the skip) takes the head instead (addiu s0,s0,4 above the copies where retail has it in the jal slot).
//     So the pin works and the price is the const - the same exclusivity round 597 named, now measured from the
//     other side. 20 differing rows.
// (B) the barrier one statement earlier (between D_800AFAFE and D_800AFB00, so the region head is the FB00 lhu)
//     -> the const DOES hoist (2nd insn of the region) and the copies float above the colour's sll/sh again
//     (loads v1/a2/a3/t0), i.e. the (1) family: 32 differing rows.
// (C) copies in reversed source order (pLights[2] then pLights[1]) with the last colour barriered -> 98.15% /
//     672 / 168, 32 rows: the store order follows the source, so this spelling cannot match regardless of regs.
// Still 98.45% and one instruction short: retail's needs the const live ACROSS the copies (a0 blocked, copies
// v0/v1/a2/a3) and the copies inside one region below the last colour's sh, and a region boundary can only
// give one of the two. gcc 2.7.2, -O2 (sched1+sched2 both on), Default preset.
// Round 681 (park lane): 98.45% / 668 / 167 re-measured first, then the ALLOCNO-BIRTH axis, which is new and
// is now closed too. Retail's `li a0,0x2` is a REMATERIALISED constant (single use, at the jal), so it only
// reaches the region head when local-alloc leaves $a0 free; the copy loads win it because their pseudos are
// born earlier (the copy statement precedes the call in source). Three spellings aimed at birthing the const
// pseudo BEFORE the copies, all dead:
// (a) the skip moved below the call (`func_80030A30(2, pLight2); pData++;`) -> 98.21% / 672 / 168: retail's
//     SIZE, but the tie is untouched (copy still v0/v1/a0/a2) and the skip is now a second addiu, so the
//     4 bytes are paid in the wrong place.
// (b) an `s32 lightIndex` set to 2 before the third light and used twice (`pData += lightIndex;` + the call)
//     -> 98.45 / 668 / 167: cse replaces BOTH uses with the constant (its qty_const tracking does not
//     cost-check), the pseudo dies and the stream is the parked body's exactly (`addiu s0,s0,6` there was the
//     probe's own arithmetic error, and it shows the fold happened). A single-use const local is
//     copy-propagated (round 479), so no spelling gives a constant call argument a live range here.
// (c) hence the tie is not reachable at all: retail's allocation needs $a0 free at local-alloc time and the
//     only quantity that can hold it is the const itself, which the compiler cannot keep. Same conclusion as
//     round 638, now measured from the pseudo-birth side. Not the permuter (round 479: PERMUTER_NONE) and not
//     a preset (round 471 screen).
// Round 742: NEW BEST 98.57% / 672 bytes / 168 insns (retail's exact size; was 98.45 / 668 / 167).
// The 4 missing bytes and 16 of the 18 rows came from fixing where the skip sits: read the last colour as
// `D_800AFB00 = (u_short)pData[0] << 3;` (NO bump, like the FB04/FB06/FB08 trio below it), put a
// do{}while(0) barrier around THAT ONE STATEMENT, and write the merged skip as `pData += 2;` AFTER the call.
// That leaves retail's nop in the FB00 `lhu` delay slot (nothing left to fill it) and hands the merged
// `addiu s0,s0,4` to the jal slot, which is exactly retail's layout; every instruction in the light-2 tail
// is now retail's except one register.
// RESIDUAL (18 rows, all one cause): retail's `li a0,0x2` sits at the light-2 region head, so $a0 is held
// across the two FieldLight copies and their third value loads into $a2/$a3; ours rematerialises the
// constant in the jal slot, $a0 is free there and the copies take $a0/$a2.
// Measured this round, all worse, closing the axis from both sides:
// (i) NO barrier at all -> 95.24 / 668: the const DOES reach the region head and $a0/$a1 are reserved
//     (copies v1/a2/a3/t0), but the copies then hoist ABOVE the FB00 sll/sh and $v0 still holds the lhu
//     value, so their 4th value takes $t0;
// (ii) copies written BEFORE the FB00 statement -> 89.88 / 672: sched2 leaves them there;
// (iii) `func_80030A30(2, &pLights[2])` instead of the pLight2 local -> 97.52 / 676: the address is
//     re-formed as `lui $at,%hi(g_Scene)` at the use, so pLight2 must stay a local.
// So the barrier pins the copies and blocks the const, and only a whole block lets the const reach the head
// and moves the copies: the two are still exclusive. Not the permuter (98.57 < 99, and round 479 was
// PERMUTER_NONE), not a preset (round 471).
#ifndef NON_MATCHING
INCLUDE_ASM("asm/field/nonmatchings/main/misc3", func_8006FDEC);
#else
void func_8006FDEC(s16* pData) {
    FieldLight* pLights;
    FieldLight* pLight1;
    FieldLight* pLight2;
    long flag;
    u_short color;

    FieldMatrixLookAt(
        &g_Scene.viewMatrix,
        (VECTOR*)((u8*)&g_Scene - 0x110),
        (VECTOR*)((u8*)&g_Scene - 0x100),
        (VECTOR*)((u8*)&g_Scene - 0xF0)
    );
    RotMatrix(&g_Scene.worldRotation, &g_Scene.worldToScreenMatrix);
    MulMatrix2(&g_Scene.viewMatrix, &g_Scene.worldToScreenMatrix);

    pLights = (FieldLight*)((u8*)&g_Scene + 0x138);
    pLight1 = &pLights[1];
    pLight2 = &pLights[2];
    pLights[0].vx = *pData++;
    D_800AFACC = *pData++;
    D_800AFAD0 = *pData++;
    pData++;
    D_800AFAD4 = (u_short)*pData++ << 3;
    D_800AFAD6 = (u_short)*pData++ << 3;
    D_800AFAD8 = (u_short)*pData++ << 3;
    pData++;
    func_80030A30(0, &pLights[0]);

    pLight1->vx = *pData++;
    D_800AFAE0 = *pData++;
    D_800AFAE4 = *pData++;
    pData++;
    D_800AFAE8 = (u_short)*pData++ << 3;
    D_800AFAEA = (u_short)*pData++ << 3;
    D_800AFAEC = (u_short)*pData++ << 3;
    pData++;
    func_80030A30(1, pLight1);

    pLight2->vx = *pData++;
    D_800AFAF4 = *pData++;
    D_800AFAF8 = *pData++;
    pData++;
    D_800AFAFC = (u_short)*pData++ << 3;
    D_800AFAFE = (u_short)*pData++ << 3;
    do {
        D_800AFB00 = (u_short)pData[0] << 3;
    } while (0);
    pLights[1] = pLights[0];
    pLights[2] = pLights[0];
    func_80030A30(2, pLight2);
    pData += 2;

    do {
        color = (u_short)pData[0] << 4;
        D_800AFB04 = color;
    } while (0);
    do {
        color = (u_short)pData[1] << 4;
        D_800AFB06 = color;
    } while (0);
    do {
        color = (u_short)pData[2] << 4;
        D_800AFB08 = color;
    } while (0);
    pData += 3;

    SetRotMatrix(&g_Scene.viewMatrix);
    SetTransMatrix(&g_Scene.viewMatrix);
    RotTrans(&g_Scene.worldTranslation, &g_Scene.worldToScreenMatrix.t, &flag);
    func_80030B14(&g_Scene.worldToScreenMatrix);
    SetRotMatrix(&g_Scene.worldToScreenMatrix);
    SetTransMatrix(&g_Scene.worldToScreenMatrix);
}
#endif














void FieldLZSSDecompress(void* _unused, void* pCompressed, void* pDecompressed) {
    LZSSDecompress(pCompressed, pDecompressed);
}


// FieldFree's render-context loop computes `i + 1` before the flush pair and
// copies it into `i` after it: written as `i++` gcc coalesces the increment into
// one `addiu` and reorg steals it into GfxFlushImageList's jal delay slot, where
// the original has a `nop`.
// g_FieldActorModelSlotCount is an unbounded-array extern on purpose (the address
// is materialised once for the read and the store), and the actor loop indexes as
// `i * sizeof(FieldActor) + base` because that is the spelling whose addu is
// index-first, as the original's is.
extern s32 g_FieldActorModelSlotCount[];
extern void* g_FieldArchiveQueueBuffer;
extern void* g_FieldDialogs;
extern void* g_FieldModelFile;
extern s16 g_FieldScreenEffectEnabled;
extern void* g_FieldScreenEffectData;

// The walkmesh file the loader decompresses and the views into it: its first
// word is the triangle count, then the four counts and offsets it walks, then the
// pointers the renderer reads (g_FieldWalkmeshTriangles etc.).
typedef struct {
    /* 0x00 */ void* pFile;
    /* 0x04 */ void* pSpriteData;
    /* 0x08 */ u32* pMaterialFlags;
    /* 0x0C */ u32* pTriangles[4];
    /* 0x1C */ u32* pVertices[4];
    /* 0x2C */ s32 unk2C[4];
    /* 0x3C */ s16 triCount;
} FieldWalkmesh; // Size: 0x3E

extern FieldWalkmesh g_FieldWalkmesh;

extern void WorkListsFreeAllEntries(void);
extern void GfxFlushImageList(void);
extern void GfxSetRenderContext(int context);
extern void GfxFreeWorkBuffers(void);
extern void FieldFreeActorData(int actorIndex);
extern void ModelRestorePartVertices(void* pBackup);
extern void ModelPartFreeLightData(void* pModelPart);
extern void FieldDistortionFree(void);
extern void GfxLineScrollFree(void* pLineScroll);
extern void FontFree(void);
extern void LibGearShutdown(void);
extern void FieldRenderSyncAndFlush(void);
extern void FieldFreeSpritePrimitives(void);
extern void HeapFreeIfNotNull(void* pData);

typedef struct {
    s16 numLineScrolls;
    s16 unk2;
    void* pLineScrolls[32]; // 0x4
    u8* pDatas[32];         // 0x84
    s16 lengths[32];        // 0x104
} LineScrollTable; // Size: 0x144

extern LineScrollTable g_FieldLineScrolls;

void FieldFree(void) {
    FieldActor* pActor;
    s32* pCount;
    FieldActorModelData* pModelData;
    u_short status;
    int i;
    int next;

    ResetGraph(1);
    WorkListsFreeAllEntries();

    i = 0;
    do {
        next = i + 1;
        GfxFlushImageList();
        DrawSync(0);
        i = next;
        GfxSetRenderContext((g_FieldCurRenderContextIndex + i) & 1);
        GfxFlushImageList();
        DrawSync(0);
        GfxFreeWorkBuffers();
    } while (i < FIELD_RENDER_CONTEXT_COUNT);

    for (i = 0; i < g_FieldNumActors; i++) {
        FieldFreeActorData(i);
        pActor = (FieldActor*)(i * sizeof(FieldActor) + (int)g_FieldActors);
        status = pActor->status;
        if (!(status & 0x40)) {
            pModelData = pActor->pModelData;
            if (status & 0x2000) {
                ModelRestorePartVertices(pModelData->pScripts);
            }
            ModelPartFreeLightData(pModelData->pBounds);
            HeapFree(pModelData->pPrimitiveBuffers[0]);
            HeapFree(g_FieldActors[i].pModelData);
        }
    }

    FieldDistortionFree();
    HeapFree(g_FieldActors);
    HeapFree(g_pFieldTriggerZones);
    HeapFree(g_FieldDialogs);
    HeapFree(g_FieldCurScriptFile);
    HeapFree(g_FieldWalkmesh.pFile);
    HeapFree(g_FieldModelFile);
    HeapFree(g_FieldSpriteData);

    if (g_FieldScreenEffectEnabled != 0) {
        HeapFreeIfNotNull(g_FieldScreenEffectData);
    }

    for (i = 0; i < g_FieldLineScrolls.numLineScrolls; i++) {
        GfxLineScrollFree(g_FieldLineScrolls.pLineScrolls[i]);
        HeapFree(g_FieldLineScrolls.pDatas[i]);
        HeapFree(g_FieldLineScrolls.pLineScrolls[i]);
    }

    FontFree();
    pCount = g_FieldActorModelSlotCount;
    g_FieldLineScrolls.numLineScrolls = 0;
    if (*pCount != 0) {
        LibGearShutdown();
        HeapFree(g_FieldArchiveQueueBuffer);
        FieldRenderSyncAndFlush();
    }
    pCount[0] = 0;
    HeapFreeBlocksWithFlag(3);
    FieldFreeSpritePrimitives();
}

void FieldLoadTIMWithClut(u_long *pTimData, short x, short y, short clutX, short clutY, short clutWidth, short clutHeight) {
    TIM_IMAGE* pTIM;
    TIM_IMAGE tim;   

    OpenTIM(pTimData);
    pTIM = ReadTIM(&tim);

    if (pTIM) {
        if (tim.caddr) {
            if (clutY != -1) {
                tim.crect->x = clutX;
                tim.crect->y = clutY;
            }

            if (clutWidth)
                tim.crect->w = clutWidth;
            
            if (clutHeight)
                tim.crect->h = clutHeight;

            LoadImage(tim.crect, tim.caddr);
        }

        if (tim.paddr) {
            tim.prect->x = x;
        }
        tim.prect->y = y;
        LoadImage(tim.prect, tim.paddr);
    }
}

extern s32 g_FieldScriptDataStreamActive; // Field script data stream allocated?
extern int* g_FieldScriptDataStream; // Field script data stream
extern s32 g_GameSceneMapNum;

extern int* ArchiveAllocStreamFile(int numEntries, int allocMode);
extern void func_80029EB0(int, int*, int, int, short, short, short, short, short, short);

extern void FieldOrVramStripPixels(void);

void FieldStartScriptDataStream(void) {
    int* pStreamFile;

    if (!g_FieldScriptDataStreamActive) {
        g_FieldScriptDataStreamActive = 1;
        pStreamFile = ArchiveAllocStreamFile(4, 1);
        g_FieldScriptDataStream = pStreamFile;
        func_80029EB0(((g_GameSceneMapNum & 0xFFF) * 2) + 0xB9, pStreamFile, 0, 0, 0, 0, 0, 0, 0, 0);
    }
}

void FieldFreeScriptDataStream(void) {
    if (g_FieldScriptDataStreamActive == 1) {
        ArchiveCdDataSync(0);
        DrawSync(0);
        HeapFree(g_FieldScriptDataStream);
        g_FieldScriptDataStreamActive = 0;
    }

    FieldOrVramStripPixels();
}

void FieldConvertSVectorToVector(VECTOR* pDest, SVECTOR* pSrc) {
    pDest->vx = pSrc->vx << 16;
    pDest->vy = pSrc->vy << 16;
    pDest->vz = pSrc->vz << 16;
}

void FieldMatrixSetIdentity(MATRIX* dest) {
    SVECTOR rotation;

    rotation.vx = 0;
    rotation.vy = 0;
    rotation.vz = 0;
    RotMatrix(&rotation, dest);
    dest->t[2] = 0;
    dest->t[1] = 0;
    dest->t[0] = 0;
}

// Puts the whole field system back into its power-on state: every field global
// gets its default, the clip rectangle and the pad are reset, and the camera
// matrices are rebuilt. FieldLoad calls it once while it builds a scene.
// The 3-entry motion-slot actor id table sits 0x74 bytes below
// g_FieldScriptSoundEffectBank (g_FieldMotionSlotActorIds); the 16-entry table
// 0xBA bytes into g_FieldScriptRenderContextIndex and the 32-entry one ending at
// D_800B22DE have no symbol of their own, so they are reached from those bases.
extern u_short g_FieldButtonPollMask;
extern s16 g_FieldP1ButtonsPressed;
extern s16 g_FieldP2ButtonsPressed;
extern s16 g_FieldP1ButtonsReleased;
extern s16 g_FieldP2ButtonsReleased;
extern s16 g_FieldButtonsPressedOnce;
extern s16 g_FieldP2ButtonsPressedOnce;
extern u8 g_FieldScriptSoundEffectBank;
extern u8 g_FieldScriptSoundEffectBankBytes[] __asm__("g_FieldScriptSoundEffectBank");
extern s16 g_FieldCurrentModelAnimationId;
extern s16 g_FieldGearObjectCapacity;
extern s16 g_FieldPlayerWalkmeshMaterialOverride;
extern s16 g_FieldStreamId;
extern s32 g_FieldScreenScrollY;
extern s32 g_FieldScreenScrollX;
extern s32 g_FieldScreenShakeOffsetX;
extern s32 g_FieldScreenShakeOffsetY;
extern s32 g_FieldScreenShakeOffsetZ;
extern s32 g_FieldSoundSlotId;
extern u8 g_FieldCompassDisabled;
extern u8 g_FieldRandomEncounterFlag;
extern s32 g_FieldSceneReloadFlags;
extern u8 g_FieldPartyMoveStepRan;
extern s16 D_800B21B0;
extern s16 D_800B21B2;
extern SVECTOR g_FieldScreenShakeStep;
extern s16 D_800B21A2;
extern s16 D_800B21A4;
extern s16 D_800B21A6;
extern s16 D_800B21A8;
extern s16 D_800B21AA;
extern s16 D_800B2186;
extern s16 D_800B2188;
extern u8 g_FieldCameraAtFollowTargetY;
extern u8 g_FieldPartySlotMask;
extern u8 g_FieldClearColorB;
extern u8 g_FieldClearColorG;
extern u8 g_FieldClearColorR;
extern u8 g_FieldPartyMoveInProgress;
extern u8 g_FieldPlayerWalkForced;
extern u8 g_FieldScreenShakeMode;
extern s32 g_FieldMode;
extern s32 g_FieldSpecialAnimLoadPending;
extern s32 g_FieldDistortionBuffersAllocated;
extern s32 g_FieldWalkOverrideActive;
extern s32 g_FieldWalkOverrideY;
extern s32 g_FieldStreamSceneActive;
extern s32 g_FieldArchiveStreamActive;
extern s32 g_FieldPlayerInputEnabled;
extern s32 g_FieldTransitionBusyFlag;
extern s32 g_FieldCameraAtYLatched;
extern s32 g_FieldNextGameState;
extern s32 g_FieldMapNumChanged;
extern s32 g_FieldScreenEffectSuppressed;
extern s32 g_FieldScriptSuppressScreenEffect;
extern s32 g_FieldActive;
extern u8 g_FieldScriptMemoryUpdateLocked;
extern s32 g_GameAudioManagerVolumeRestorePending;
extern s32 g_FieldWdsBankReloadPending;
extern s16 g_FieldSoundProximitySource;
extern s16 g_FieldSoundElementMask;
extern s32 D_800B14A4;
extern s16 g_FieldScriptShopIndex;
extern s32 g_FieldScriptFadeMode;
extern s32 g_FieldScriptFadeDuration;
extern s32 g_FieldFadeDuration;
extern s32 g_FieldFadeMode;
extern s16 g_FieldSoundMaxDistance;
extern s32 g_FieldSkipCounter;
extern s32 g_FieldParticleCurActor;
extern s16 g_FieldTalkIdleFrames;
extern s16 g_Unknown_800B2344;
extern s16 D_800B2342;
extern s16 g_FieldWalkAbortCount;
extern s16 g_FieldPlayerActorPartySlot;
extern u8 g_FieldWdsSoundEffectBankIndex;
extern u8 g_FieldSceneLoaded;
extern u8 g_FieldDisableActorRender;
extern u8 g_FieldFogDisabled;
extern u8 g_FieldAlternatePadAngles;
extern s32 g_FieldScreenRestorePending;
extern s32 g_FieldSavedPlayerScriptFlags;
extern s16 g_FieldScreenStripSpritesEnabled;
extern u8 g_FieldPauseDisabled;
extern s32 g_FieldScriptCounter;
extern s32 g_FieldStreamReadyFlag;
extern s32 g_FieldScriptRoutineRunning;
extern s32 g_FieldRequestCode;
extern s16 g_CamInterpolationRate;
extern s16 g_FieldScriptRenderContextIndex;
extern void* g_FieldScriptMemoryArray[] __asm__("g_FieldScriptMemory");
extern s16 g_FieldScriptRenderContextIndexSlots[] __asm__("g_FieldScriptRenderContextIndex");
extern s16 g_FieldActorUpdateAngle;
extern s16 g_FieldPolarVectorScale;
extern s32 g_FieldPartyModelLoadState;
extern s32 g_FieldStreamPlayerInitialized;
extern s16 g_FieldPendingWdsBankIndex;
extern s32 g_FieldMapTransitionGate;
extern s32 g_FieldCameraSnapFrames;
extern u8 g_FieldFogNearB;
extern u8 g_FieldFogNearG;
extern u8 g_FieldFogNearR;
extern u8 g_FieldFogFarB;
extern u8 g_FieldFogFarG;
extern u8 g_FieldFogFarR;
extern s16 g_FieldFogNearDistance;
extern s16 g_FieldFogFarDistance;
extern s32 g_FieldActorUpdateComplete;
extern s32 g_PlayerActorIndex;
extern s16 g_FieldTextBoxInUseMask;
extern s32 g_FieldActorAllocCount;
extern s32 g_FieldFrameDelay;
extern s16 g_FieldFogEnabled;
extern s16 g_FieldTextScaleDivisor;
extern s32 g_GamePartySkinsInitialized;
extern s32 g_FieldPartyActorSlots[];
extern s32 g_FieldPartyActorIndices[];
extern u_short D_800B22DE[];
extern s32 g_FieldRandomSkinSlotPeriod;
extern s32 D_800B229C;
extern s32 g_GfxOTDepthShift;
extern MATRIX g_FieldPreviousViewMatrix;
extern MATRIX g_FieldModelScreenMatrix;
extern SVECTOR g_FieldRotationVector;
extern void func_8028125C(void);
extern void func_8007254C(void);
extern void FieldClearActorSoundSlots(void);
extern void FieldInitializeParticles(void);
extern void FieldSetClipDimensions(short x, short y, short w, short h);
extern void ControllerResetState(void);
extern s16 g_FieldFadeIsWhite;
extern u_short g_FieldPlayerActorIndex16;

// The paired rotation op writes two 0x6-byte vectors, vx/vz/vy order (see
// FieldScriptSetRotationVectorPair in misc.c).
typedef struct {
    /* 0x0 */ s16 vx;
    /* 0x2 */ s16 vy;
    /* 0x4 */ s16 vz;
} FieldRotationVector; // Size: 0x6

typedef struct {
    /* 0x0 */ FieldRotationVector first;
    /* 0x6 */ FieldRotationVector second;
} FieldRotationVectorPair; // Size: 0xC

extern FieldRotationVectorPair g_FieldRotationVectorPair;
extern void FieldResetPortraitSlots(void);
extern void FieldInitScreenStripSprites(void);
// Order-sensitive: cc1 emits a constant's `li` where the assignment that produces it sits, so
// each fill value below is named in a local before its loop and `i` is counted outside the
// `for`. Written inline, gcc re-materialises the constant next to the store instead.
void FieldResetState(void) {
    u_long unknownLocals[4]; // retail reserves these 16 bytes below `rotation`; nothing reads them
    SVECTOR rotation;
    u8* pBank;
    s16* pIndex;
    u_short* pMemory;
    u_short* pZero;
    u_short* pDest;
    GameState* pState;
    s16* pSlot;
    s16* pRenderSlot;
    s16 fillValue;
    s16 renderFillValue;
    u_short wordFillValue;
    u_short buttonMask;
    int i;

    if (g_FieldSystemMode == 0) {
        func_8028125C();
    }

    FieldSetClipDimensions(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT);
    ControllerResetState();

    g_FieldButtonPollMask = 0xFFFF;
    g_FieldP1ButtonsPressed = 0;
    g_FieldP2ButtonsPressed = 0;
    g_FieldP1ButtonsReleased = 0;
    g_FieldP2ButtonsReleased = 0;
    g_FieldButtonsPressedOnce = 0;
    g_FieldP2ButtonsPressedOnce = 0;
    pBank = g_FieldScriptSoundEffectBankBytes;
    *pBank = 5;
    g_FieldCurrentModelAnimationId = 3;
    g_FieldGearObjectCapacity = 0x40;
    g_FieldPlayerWalkmeshMaterialOverride = 0xFF;
    g_FieldStreamId = 0xFF;
    g_FieldScreenScrollY = 0;
    g_FieldScreenScrollX = 0;
    g_FieldScreenShakeOffsetX = 0;
    g_FieldScreenShakeOffsetY = 0;
    g_FieldScreenShakeOffsetZ = 0;
    g_FieldActorModelSlotCount[0] = 0;
    g_FieldSoundSlotId = 0;
    g_FieldCompassDisabled = 0;
    g_FieldRandomEncounterFlag = 0;
    g_FieldEffects.distortion.v6 = 0;
    g_FieldEffects.distortion.v5 = 0;
    g_FieldEffects.distortion.v4 = 0;
    g_FieldEffects.distortion.v3 = 0;
    g_FieldEffects.distortion.v2 = 0;
    g_FieldEffects.distortion.v1 = 0;
    g_FieldEffects.distortion.unk3C = 0;
    g_FieldEffects.distortion.unk38 = 0;
    g_FieldSceneReloadFlags = 0;
    g_FieldPartyMoveStepRan = 0;
    D_800B21B0 = 0;
    D_800B21B2 = 0;
    g_FieldScreenShakeStep.vx = 0;
    g_FieldEffects.distortion.isActive = 0;
    g_FieldCameraAtFollowTargetY = 0;
    g_FieldPartySlotMask = 0;
    g_FieldClearColorB = 0;
    g_FieldClearColorG = 0;
    g_FieldClearColorR = 0;
    g_FieldPartyMoveInProgress = 0;
    g_FieldPlayerWalkForced = 0;
    g_FieldScreenShakeMode = 0;
    g_FieldMode = 0;
    g_FieldRenderContextUseOT2 = 0;
    g_FieldSpecialAnimLoadPending = 0;
    g_FieldDistortionBuffersAllocated = 0;
    g_FieldWalkOverrideActive = 0;
    g_FieldWalkOverrideY = 0;
    g_FieldStreamSceneActive = 0;
    g_FieldArchiveStreamActive = 0;
    g_FieldPlayerInputEnabled = 0;
    g_FieldTransitionBusyFlag = 0;
    g_FieldCameraAtYLatched = 0;
    g_FieldNextGameState = 0;
    g_FieldMapNumChanged = 0;
    g_FieldScreenEffectSuppressed = 0;
    g_FieldScriptSuppressScreenEffect = 0;
    g_FieldActive = 0;
    g_FieldScriptMemoryUpdateLocked = 0;
    g_GameAudioManagerVolumeRestorePending = 0;
    g_FieldWdsBankReloadPending = 0;
    g_FieldSoundProximitySource = 0;
    g_FieldSoundElementMask = 0;
    D_800B14A4 = 0;
    g_FieldScriptShopIndex = 0;
    g_FieldScriptFadeMode = 0;
    g_FieldScriptFadeDuration = 0;
    g_FieldFadeDuration = 0x20;
    g_FieldFadeMode = 2;
    g_FieldSoundMaxDistance = 0x3FF;
    g_FieldSkipCounter = 4;
    g_FieldParticleCurActor = 0;
    g_FieldTalkIdleFrames = 0;
    g_FieldPlayerActorIndex16 = 0;
    g_Unknown_800B2344 = 0;
    D_800B2342 = 0;
    g_FieldWalkAbortCount = 0;
    g_FieldPlayerActorPartySlot = 0;
    g_FieldWdsSoundEffectBankIndex = 0;
    g_FieldSceneLoaded = 0;
    g_FieldDisableActorRender = 0;
    g_FieldFogDisabled = 0;
    g_FieldAlternatePadAngles = 0;
    g_FieldScreenRestorePending = 0;
    g_FieldSavedPlayerScriptFlags = 0;
    g_FieldScreenStripSpritesEnabled = 0;
    g_FieldPauseDisabled = 0;
    g_FieldScriptCounter = 0;
    g_FieldStreamReadyFlag = 0;
    g_FieldScriptRoutineRunning = 0;
    g_FieldRequestCode = 0xFF;

    rotation.vx = 0;
    rotation.vy = 0;
    rotation.vz = 0;
    RotMatrix(&rotation, &g_FieldModelScreenMatrix);

    fillValue = -1;
    pSlot = (s16*)(pBank - 0x74);
    for (i = 2; i >= 0; i--) {
        pSlot[i] = fillValue;
    }

    g_CamInterpolationRate = 0x1000;
    g_FieldFadeIsWhite = 1;
    pIndex = g_FieldScriptRenderContextIndexSlots;
    *pIndex = 0x720;

    D_800B21A4 = 0x100;
    D_800B21A2 = 0x100;
    g_FieldRotationVectorPair.first.vx = 0x100;
    D_800B21AA = 0x200;
    D_800B21A8 = 0x200;
    D_800B21A6 = 0x200;
    g_FieldActorUpdateAngle = 0x80;
    g_FieldPartyModelLoadState = 0xFF;
    g_FieldPolarVectorScale = 0x1000;
    g_FieldRotationVector.vx = 0;
    D_800B2186 = 0;
    D_800B2188 = 0;
    g_FieldStreamPlayerInitialized = -1;

    renderFillValue = 0x1D;
    pRenderSlot = pIndex + 0x4E;
    for (i = 0xF; i >= 0; i--) {
        pRenderSlot[i] = renderFillValue;
    }

    g_FieldPendingWdsBankIndex = 0x1D;
    g_FieldMapTransitionGate = -1;
    g_FieldCameraSnapFrames = 2;
    buttonMask = 0xFFFF;
    g_FieldControl.controllerBtnMask = buttonMask;
    g_FieldFogNearB = 0x80;
    g_FieldFogNearG = 0x80;
    g_FieldFogNearR = 0x80;
    g_FieldFogFarB = 0xFF;
    g_FieldFogFarG = 0xFF;
    g_FieldFogFarR = 0xFF;
    g_FieldFogNearDistance = 0x15E0;
    g_FieldFogFarDistance = 0x300C;
    g_FieldCurRenderContextIndex = 0;
    g_FieldActorUpdateComplete = 0;
    g_FieldLineScrolls.numLineScrolls = 0;
    g_PlayerActorIndex = 0;
    g_FieldControl.angle = 0;
    g_FieldTextBoxInUseMask = 0;
    g_FieldControl.isRandomEncountersEnabled = 0;
    g_FieldActorAllocCount = 0;
    g_FieldFrameDelay = 0;
    g_FieldFogEnabled = 0;
    g_FieldTextScaleDivisor = 8;

    if (g_GamePartySkinsInitialized == 0) {
        for (i = 0; i < 3; i++) {
            g_FieldPartyActorSlots[i] = 0xFF;
            g_FieldPartyActorIndices[i] = 0xFF;
        }
    }

    wordFillValue = 0xFFFF;
    i = 0x1F;
    pMemory = D_800B22DE;
    for (; i >= 0; i--) {
        *pMemory-- = wordFillValue;
    }

    D_800B229C = 0;
    g_FieldRandomSkinSlotPeriod = 0;
    g_GfxOTDepthShift = 2;

    i = 0;
    pMemory = (u_short*)g_FieldScriptMemoryArray;
    pZero = pMemory + 0x200;
    pState = g_pGameState;
    pDest = pMemory;
    for (; i < 0x200; i++) {
        pDest[i] = pState->fieldScriptMemory[i];
        pZero[i] = 0;
    }

    SetGeomScreen(0x200);

    FieldMatrixSetIdentity(&g_Scene.viewMatrix);
    FieldMatrixSetIdentity(&g_FieldPreviousViewMatrix);
    FieldMatrixSetIdentity(&g_Scene.worldToScreenMatrix);
    FieldMatrixSetIdentity(&g_Scene.worldRotationMatrix);

    g_Scene.worldRotation.vx = 0;
    g_Scene.worldRotation.vy = 0;
    g_Scene.worldRotation.vz = 0;
    g_Scene.worldTranslation.vx = 0;
    g_Scene.worldTranslation.vy = 0;
    g_Scene.worldTranslation.vz = 0;
    g_WorldScale = 0x3000;
    RotMatrix(&g_Scene.worldRotation, &g_Scene.worldToScreenMatrix);
    g_FieldCurRenderContext = g_FieldRenderContexts;

    func_8007254C();
    FieldResetPortraitSlots();
    FieldClearActorSoundSlots();
    FieldInitializeParticles();
    FieldInitScreenStripSprites();
}




extern s16 g_FieldPortraitSlots[3][3];
extern s16 D_800B06A6[3][3];
extern s32 g_FieldPortraitSlotCursor;

void FieldResetPortraitSlots(void) {
    int i;

    for (i = 0; i < 3; i++) {
        g_FieldPortraitSlots[i][0] = 0xFF;
        D_800B06A6[i][0] = 0xFF;
    }

    g_FieldPortraitSlotCursor = 0;
}

// --- FieldLoad: reads the staged field scene file into the field globals -----

extern void* g_GameStagedFileBuffer;
extern s32 g_GameStagedFileTag;
extern s32 g_GameStagedFileIndex;
extern s32 g_FieldSystemMode;
extern s32 g_FieldEntryRoutineFinished;
extern s32 g_FieldRenderContextUseOT2;
extern s32 g_FieldActiveActorCount;
extern u_short g_FieldPlayerActorIndex16;
extern s16 g_FieldScreenEffectEnabled;
extern void* g_FieldScreenEffectData;
extern s16 g_FieldMotionSlotSteps[];
extern void* g_FieldModelFile;
extern void* g_FieldDialogs;
extern u8 g_GameSkinRecords[];
extern VECTOR g_CameraAt2;
extern SVECTOR g_FieldRotationVector;
extern u8 g_FieldBackgroundR;
extern u8 g_FieldBackgroundG;
extern u8 g_FieldBackgroundB;

extern void FieldResetState(void);
extern void func_8007A5C4(void);
extern void func_8006FDEC(s16* pData);
extern void FieldAllocActorData(int actorIndex);
extern void FieldSnapPartyToPlayer(void);
extern void func_800A28D4(void);
extern void func_802812A4(void);
extern void FieldLoadTIM(u_long* pTimData);
extern void FieldInitTableQuad(Quad* pPart, int x, int y, int tex);
extern void FieldSetMatrix(s16* pOut, int x0, int x1, int x2, int x3, int x4, int x5, int x6, int x7, int x8);
extern void GfxLoadClutsAccelerated(u8* pData, int x, u16 y);
extern void GfxAllocateWorkBuffers(int workBufferSize, unsigned int allocFlag);
extern void WorkListsReset(void);
extern void FieldTextBoxInitialize(void);
extern void FieldFadeInitialize(void);
extern void FieldLoadAndCreateObjectModels(void);
extern void FieldLoadActorAnimationFiles(void);
extern void FieldUpdateActorRenderModes(void);
extern int FieldAnyActorHasFlag8000(void);
extern void SpriteSetDirection(SpriteData* pSpriteData, s16 direction);
extern void func_800223B0(SpriteData* pSpriteData, s32 animId);
extern void ModelResolvePointers(ModelFileHeader* pModelFile);
extern void ModelAllocatePackets(ModelPart* pModelPart, void** pPacket1, void** pPacket2);
extern void ModelInitializePacket(ModelPart* pPart, void* pPacket, s32 packetIndex);
extern int ModelFileTrimHeapBlock(ModelFileHeader* pModelFile);
extern void* func_800303C8(ModelPart* pModelPart, s32 arg1);

typedef struct {
    /* 0x0 */ s32 vx;
    /* 0x4 */ s32 vy;
    /* 0x8 */ s32 vz;
    /* 0xC */ s32 pad;
} FieldVector3; // Size: 0x10

// The default spawn orientation the loader copies onto the stack for the actors
// it creates (misc3's only .rodata item). Only declared while FieldLoad is a stub,
// because the stub's own .s supplies those 0x10 bytes; converting FieldLoad has to
// replace this line with `const FieldVector3 D_8006FAF4 = {0, -100, 2000, 0};`
// or the object loses the 0x10 bytes.
extern const FieldVector3 D_8006FAF4;

// The 0x100-byte block the loader copies into the sprite placement table
typedef struct {
    /* 0x00 */ u8 unk0[0x100];
} FieldSceneFileHeader; // Size: 0x100

// Per-sprite-id placement table, stride 8 (the table misc2.c walks too)
typedef struct {
    /* 0x0 */ u16 texX;
    /* 0x2 */ u16 texY;
    /* 0x4 */ u16 clut;
    /* 0x6 */ s16 clutLoaded;
} FieldSpritePlacement; // Size: 0x8

extern FieldSpritePlacement g_FieldSpritePlacements[];

// Quad table the field renders its table-mode primitives from: the 4x4 grid
// FieldLoad fills by index, then 5 fixed quads at ids 4..8
typedef struct {
    /* 0x0 */ u8 unk0[0x70];
} FieldTableQuad; // Size: 0x70

extern FieldTableQuad D_800B06BC[];
extern FieldTableQuad D_800B0DBC[];

// The header pointers the renderer reads (field/main/misc4.c uses the same names)
extern u32* g_FieldWalkmeshMaterialFlags;
extern s16 g_FieldWalkmeshTriCount;
extern u32* g_FieldWalkmeshTriangles[];
extern u32* g_FieldWalkmeshVertices[];
extern s32 D_800AFD10;

// The screen effect setup record at 0x800B0080 and the parameter record at
// 0x800B00A0 that follows it (FieldScriptSetParams80 / FieldScriptSetParamsA0
// fill the same memory a field at a time).
typedef struct {
    /* 0x00 */ s16 unk0;
    /* 0x02 */ s16 unk2;
    /* 0x04 */ s16 unk4;
    /* 0x06 */ s16 unk6;
    /* 0x08 */ s16 unk8;
    /* 0x0A */ s16 unkA;
    /* 0x0C */ s16 unkC;
    /* 0x0E */ s16 unkE;
    /* 0x10 */ s32 unk10;
    /* 0x14 */ s32 unk14;
    /* 0x18 */ s32 unk18;
    /* 0x1C */ s32 pad1C;
} FieldScreenEffectConfig; // Size: 0x20

extern FieldScreenEffectConfig g_FieldScreenEffectConfig;

// The argument record at 0x800B00A0 (misc.c's FieldScriptSetParamsA0 fills it a
// field at a time; 0x9C..0x9F is the hole between the two records)
typedef struct {
    /* 0x00 */ u8 unk0;
    /* 0x01 */ u8 unk1;
    /* 0x02 */ u8 unk2;
    /* 0x03 */ u8 unk3;
    /* 0x04 */ u8 unk4;
    /* 0x05 */ u8 unk5;
    /* 0x06 */ u8 unk6;
    /* 0x07 */ u8 unk7;
    /* 0x08 */ u8 unk8;
    /* 0x09 */ u8 unk9;
    /* 0x0A */ u8 unkA;
    /* 0x0B */ u8 unkB;
    /* 0x0C */ s16 unkC;
    /* 0x0E */ s16 unkE;
    /* 0x10 */ s16 unk10;
} FieldScreenEffectParams; // Size: 0x12

extern FieldScreenEffectParams g_FieldScreenEffectParams;

extern MATRIX D_800AFC30;
extern s32 D_800AFC44;
extern s32 D_800AFC48;
extern s32 D_800AFC4C;


#define STAGED_FILE ((ActorFile*)((u8*)g_GameStagedFileBuffer + 0x10C))
// The actor table is a volatile pointer, so retail re-reads it at every use
#define ACTOR(index) ((FieldActor*)((index) * sizeof(FieldActor) + (s32)g_FieldActors))

// PARKED 77.89% (3484 bytes = retail's exact instruction count; the frame (160)
// and the prologue's saved set s0-s5 are byte-identical to retail).
// WHAT MATCHED, AND WHY (keep these):
//  - the actor-table malloc must store the LOCAL, not re-read the global:
//    pWord = HeapAlloc(...); g_FieldActors = (FieldActor*)pWord;  -- g_FieldActors
//    is a VOLATILE pointer, so pWord = (u32*)g_FieldActors; after the store
//    reloads it and leaves the body one instruction over (74.78 -> 75.80).
//  - every use of the model part AFTER ModelAllocatePackets goes through
//    pModel->pBounds, not the local: retail does lw a0,0x4(s0) before
//    ModelInitializePacket, func_800303C8 and ModelFileTrimHeapBlock, and reloads
//    both primitive buffers from pModel as well. pModelPart is dead after the
//    first call, which is what frees the extra callee-saved register (75.80 ->
//    77.89, retail's exact prologue).
//  - the TIM offset loop is pOffsets = (s32*)pTimData + 1; ... *pOffsets++
//    (retail puts the +4 in the loop-back branch delay slot); measured neutral.
//  - the model-header loop is ((s32*)g_FieldModelFile)[i + 1], indexed, NOT
//    *pOffsets++: the pointer form is retail's shape but leaves the body 8 bytes
//    SHORT (3476) because retail also re-reads g_FieldModelFile into a saved
//    register in the preheader (lw s2,0(s0)), and the indexed form's sll/addu per
//    iteration is what makes up the two instructions.
// RESIDUAL: the actor spawn loop forms a SECOND induction register for pSpawn.
// Retail reaches ry/rz with 2(s5)/4(s5) off one register; this body keeps a
// parallel pointer (pSpawn+6) and reads -2/0 off it. Reproduced in isolation
// with tools/scripts/cc1_probe.sh on a 40-line replica, so it is not the
// surrounding function; dropping the transform/childMatrix read group from the
// replica makes the split go away, so the record's second read group is what
// triggers loop.c's giv combining. Spellings measured and dead: *pSpawn++ vs
// pSpawn[0] + pSpawn += 1, reading offsets 3..5 with a single += 6, u16
// temporaries, one ACTOR(i) reload for all three pairs, gcc 2.6.0 (74.65) and
// 2.7.2-cdk (68.46). It is not a register count: the saved set already matches.
// STRUCT FACTS (keep): misc3 owns exactly one .rodata item, D_8006FAF4
// {0,-100,2000,0} -- converting FieldLoad must carry
// const FieldVector3 D_8006FAF4 = {0, -100, 2000, 0}; at file scope, and it is
// dropped here because the stub's .s owns that dlabel. 0x800B0080..0x800B00B1 is
// ONE object (FieldScreenEffectConfig). 0x800AFB18 is one object (FieldWalkmesh:
// +4 spriteData, +8 materialFlags, +0xC triangles[4], +0x1C vertices[4], +0x2C
// the >>1 /7 counts, +0x3C triCount; retail re-reads -0xC(a2) per store). The
// spawn records are 8 u16, so the pointer bumps +2/+6/+6 and the tail's +2 lands
// in FieldAllocActorData's delay slot; the loads are lhu, so they are u_short.
// FieldLightFileData must stay 0x2A bytes (ActorFile needs 0xE of padding before
// numEntitites at 0x18C; actorData is the inline array at 0x190). The -0x20/-0xB8
// first arguments of the two FieldSetMatrix calls and the RotMatrix are
// displacements off ONE base, i.e. g_FieldModelSlotScratch .. g_FieldMotionSlotSteps
// is one object in the source too.
// PARKED 80.99% at retail's EXACT 3484 bytes and instruction count (871/871).
// The frame is 0x98 against retail's 0xA0 and the saved set is s0-s4 against
// retail's s0-s5, so one long-lived value is still in a caller-saved register
// (that one 8-byte frame gap plus its sw/lw pair is the whole remaining byte
// budget: everything else is register choice or store order inside twenty small
// regions). Nothing structural is left - every jal count, every branch and the
// total instruction count match retail. Region residuals, largest first:
//   - walkmesh header: retail derives &triangles/&vertices from ONE base
//     register (&g_FieldWalkmeshMaterialFlags, +4/+0x14) where we materialise the
//     g_FieldWalkmeshTriangles and g_FieldWalkmeshVertices symbols separately
//     (2 instructions). Spelling the three pointer fields as a struct whose base
//     IS g_FieldWalkmeshMaterialFlags reproduces it, but then D_800AFD10 loses
//     the two %hi/%lo loads retail has, so both spellings measure 3484.
//   - screen-effect config zeroing (~0x1C..0x2C): retail mixes s2-relative stores
//     with D_800B00xx absolute ones; our order emits two of the byte clears
//     (unk1D/unk1E) absolute where retail reaches them off s2.
//   - final actor loop: retail copies i into $a0 in the model arm's `j` delay
//     slot and leaves pSpawn's +2 in the jal slot; ours swaps the two.
//   - the spawn loop's t[]/childMatrix pairs need the `value` local (one load,
//     two stores - without it gcc reloads *pSpawn per store, +3 instructions).
// MEASURED LEVERS that closed the last lane's residuals, keep them:
//   - the three t[] pairs want a value temp, not two pSpawn[] reads;
//   - `if ((status & 0x40) == 0) { model } else { invisible }` (retail's
//     invisible arm is OUT of line, so the test must be the inverted form);
//   - the walkmesh counts divide is `*pWord++ / 14`, NOT `(x >> 1) / 7`: retail's
//     0x92492493 magic is gcc's /14 expansion (pre-shift by 1 then mulhi >> 2);
//   - D_800AFD10 = g_FieldWalkmeshTriangles[0] - g_FieldWalkmeshMaterialFlags
//     (a pointer difference, so gcc emits subu + sra 2) is a STATEMENT the
//     previous body was missing entirely - worth 8 instructions;
//   - the walkmesh header words 1..7 are one continuous *pWord++ walk.
// RE-MEASURED (round 537): this exact body compiles and reads 80.99% /
// 3484 bytes / 871 insns, i.e. the note above is current, not stale. The
// three `addu a1,a1,v1` / `addu a1,v1,a1` operand swaps and the head's
// pTimData-vs-count mirror (retail s2=pTimData s3=count, ours the reverse)
// are the same residual class; a -dg read of this body prints 5 callee-saved
// dispositions (16-20) against retail's 6, so the missing $s5 is an extra
// long-lived retail allocno, not a spelling. Left as a park.
// ROUND 541 (audit pick): the park did not compile as stored - the body needs
// `const FieldVector3 D_8006FAF4 = {0, -100, 2000, 0};` live at file scope, so
// every earlier percentage for it came from a stale object. Repaired and
// re-measured: 80.99% / 3484 bytes / 871 instructions, which IS retail's exact
// count, so the note above is current and the number is real this time.
// Residual, read off the prologue: the locals area is identical (0x00..0x80 on
// both sides) and this body saves s0-s4 with ra at 0x94 in an 0x98 frame while
// retail saves s0-s5 with ra at 0x98 in 0xA0 - the 8 bytes are ONE MORE
// long-lived value, not a dead stack array (the j-an-unused-local-array frame
// lever cannot apply here: an array would push the saves up and desync every
// save offset). Retail's $s5 is the actor-spawn cursor (addiu s5,v0,0x190 at
// 0x1838, last use 0x1A94), live across every HeapAlloc / ModelAllocatePackets /
// memcpy in the spawn loop, and cc1 -dg on this body prints 5 callee-saved
// dispositions - so the missing quantity is a source-level local this body does
// not keep alive over that whole span. Finding it is the only route into the
// 90s; everything else in the body is already retail's instruction multiset.
// The .rodata const has to be commented out while FieldLoad is a stub (see above),
// so restoring it is the first step of any unpark.
// Compiler screen (round 558): with the const restored the body compiles clean at
// retail's exact 871 insns / 3484 bytes and scores 80.99 Default, 74.37 under
// gcc-2.7.2-cdk, 80.39 under gcc-2.6.0, 70.04 under cdk -G0. The current preset is
// the best of the four, so the park is not a compiler mismatch - the residual is
// retail's extra long-lived local ($s5), above.
// ROUND 559 (un-parked, measured, re-parked): the structure note above about
// 0x800B0080..0x800B00B1 being ONE object is WRONG. symbol_addrs already has
// g_FieldScreenEffectParams = 0x800B00A0, and misc.c's FieldScriptSetParamsA0
// walks exactly the fields retail's store list implies: bytes at +0,+1,+2,+4,+5,
// +6,+8,+9,+A, s16 at +C,+E,+0x10, size 0x12. Retail's FieldLoad zeroes
// params.unk9,8,6,5,4,2,1,0 (descending), then params.unk10/E/C, then
// params.unkA = 0x20, and passes &g_FieldScreenEffectParams as the 10th argument
// of func_8002709C (0x800B00A0; the old body passed config+0x1C = 0x9C, i.e. the
// wrong four bytes). Correcting that (config ends at 0x1C, 4-byte hole, params
// object) measures 81.16% / 3472 bytes / 868 instructions: the old park's exact
// 3484 came from zeroing four bytes (0x9C..0x9F) retail never touches, so the
// true source is THREE instructions short of retail and the missing ones are
// real work, not register choice.
// Census of what is left (871 lines, 3484 bytes, retail s0-s5 vs our s0-s4):
//  - ~150 diff lines are RELOCATION SPELLING ONLY (byte-identical after linking):
//    retail names a splat symbol per field (D_800B0082, 0x84, 0x86, ..., 0xA1..A9,
//    D_800B0094/98, D_800B00AC/AE/B0) where we write one base + offset. objdiff
//    counts them, diff_func's D_ folding cannot (our symbol is not a D_ name), so
//    no realistic spelling of this block can move the percentage. In the config
//    block retail also materialises base 0x800B0084 into s2 once and does three
//    stores off it (sh 0(s2), sw 0xC(s2), sb 0x1C(s2)) - the only real shape
//    difference there.
//  - the register numbering differs BEFORE retail's $s5 is even live: retail's
//    quad-loop i is $s4 and $s3 is free there, ours has i in $s3 (and the TIM
//    loop mirrors it: retail s2=pTimData s3=count s4=i, ours s4=pTimData
//    s2=count s3=i). So the residual is NOT "one missing long-lived local that
//    $s5 held": allocno priority order differs from the head of the function, and
//    the +8-byte frame is its consequence. That reframes the hunt - matching the
//    head loops' register order is the prerequisite for the tail.
//  - real shape residuals measured this round: the CLUT loop tests clutLoaded
//    BEFORE loading texX/texY (retail loads 0, then 6, then 2, then tests); the
//    spawn arm reads *pSpawn (j) before HeapAlloc where retail reads it after;
//    the final actor loop swaps the i->$a0 copy and pSpawn's +2 between the j
//    delay slot and the jal slot.
// Current best body (more correct, 3 insns short) follows; the older variant that
// matched retail's 871 exactly is the struct-less one described above - restore it
// only if exact size matters more than the addresses written.
// ROUND 634 (un-parked, re-measured, re-parked): 81.16% / 3472 bytes / 868 insns
// against retail's 3484 / 871, with const D_8006FAF4 live - i.e. the park note above
// is current, not stale, and the three missing instructions are the s5 save/restore
// plus one arm. Read fresh this round and NEW: retail's s1..s5 hand-out is per-region
// (quad loop s4=i s0=j s1=i*4 s2=table; TIM s4=i s0=pTimData+0x10 s2=pTimData s3=count
// s1=offsets; CLUT s4=pClutData s3=count*8 s1=offsets s0=byte walker; spawn s3=count
// s5=pSpawn s4=i s2=i*0x5C s0=pModel s1=modelPart temp), so no single region holds six
// values across a call - retail's 6th disposition is global allocno ordering, which is
// what the note above already concludes from -dg. Two residuals re-confirmed from the
// asm this round and NOT yet in the list above: the CLUT loop's load order is retail
// texX(+0), clutLoaded(+6), texY(+2) then the branch, with all three accesses through
// $at as sym+byteOffset (symbols g_FieldSpritePlacements / D_800B1F7E / D_800B1F7A,
// i.e. a separate-symbol spelling, so they can never score under the typed struct); and
// the tail loops' $s1 = &g_FieldActors is retail deriving that address from its
// g_CameraAt2 base register (addiu s1,a1,0x250) - a block-local address CSE, not a
// source local. Neither was tried this round (time): they are the two cheapest leads
// left, both relocation-spelling only.
// ROUND 662 (unparked, measured, re-parked, 82.38% best): the CLUT loop's load
// ORDER was a real lever and is now retail's: `u_short texX = p[i].texX; s16
// clutLoaded = p[i].clutLoaded; u_short texY = p[i].texY;` then the test, then
// the call with the two locals - retail loads +0, +6, +2 and then branches, and
// the old `if (p[i].clutLoaded == 0) call(.., p[i].texX, p[i].texY)` tested
// before any of the three. 81.16 -> 82.38% (3472 -> 3468 bytes, 868 -> 867
// insns; retail is 3484 / 871, so the body is now 4 instructions short: the s5
// save/restore pair, whatever the extra $s5 held, and this loop's shape, which
// the local spelling made one instruction shorter than the previous best). The three
// loads still score as mismatched relocations because expected/ names
// g_FieldSpritePlacements+0, D_800B1F7E and D_800B1F7A where the typed struct
// emits g_FieldSpritePlacements+0/+6/+2, which is exactly the class the
// round-634 note describes - no realistic spelling can score it.
// Everything else re-confirmed: the config/params zeroing block's ~30 reloc
// mismatches are the same class (retail: one per-field symbol per store, again
// with $at; ours: one base + addend), and it is NOT fixable by using per-field
// symbols there because retail reaches three of those stores (config.unk4,
// config.unk10, params.unk0) off ONE base register held in s2 = 0x800B0084, so
// a per-symbol spelling costs one lui per store and changes the hand-out.
// ROUND 682 (un-parked, re-measured, re-parked): 82.38% / 3468 bytes / 867 insns
// against retail's 3484 / 871 - the round-662 body and number are current, not stale.
// NEW this round, from a reloc-name-blind instruction diff of the two objects
// (objdump both ways, mnemonics with registers/immediates normalised, symbol names
// dropped): after forgetting every relocation name there are still 259 differing
// slots, and the classes are exactly the three the notes above name - the head
// loops' register hand-out (retail s3=count s5=pSpawn s0=i*0x5C vs ours s2/s4/s0),
// the 4 missing instructions (the s5 save/restore pair plus 2 in the walkmesh and
// spawn-loop regions, where retail derives &walkmesh.unk2C off one base and we
// reuse a register), and the store-order/hand-out class. So the residual is NOT
// relocation spelling alone: no spelling of the 150 reloc-only lines can lift this
// body past ~85% because the instruction stream itself is 4 short.
// CEILING MEASURED THIS ROUND (the important part): misc3's FieldLoad can never
// reach objdiff 100.00% under realistic typed C. Retail's stores in the
// config/params zeroing block each carry a DISTINCT splat symbol (D_800B0082,
// 0x84, 0x86, ... , D_800B00A1..A9, D_800B0094/98, D_800B00AC/AE/B0) because
// splat names the absolute address an $at-based bare-symbol store reaches, and
// our typed struct access emits one base + addend; objdiff compares objects, so it
// scores every one of those ~30 stores (and the 3 CLUT-loop loads, base
// g_FieldSpritePlacements, +2/+6 = D_800B1F7A/D_800B1F7E) as a mismatch no matter
// what the C says. The gate for this function is therefore check_bin.sh, not
// objdiff: it needs the exact 871 instructions with retail's registers, i.e. both
// the missing 4 and the hand-out, which is the work nine rounds have not closed.
// Everything else re-confirmed this round: the CLUT loop's texX/clutLoaded/texY
// load order is already retail's (round 662), the pSpawn cursor sits in a
// callee-saved register on both sides (retail s5, ours s4 - a numbering shift, not
// a missing local), and the divide by 14 expansion, the inverted
// 'if ((status & 0x40) == 0)' and the D_800AFD10 pointer-difference statement are
// all present.
// ROUND 691 (un-parked, re-measured, re-parked): 82.38% / 3468 bytes / 867 insns
// against retail's 3484 / 871 - the park is current, not stale. Two readings new:
//  - ours DOES hold pSpawn in a callee-saved register (s4, formed with the
//    +0x190 addiu before the actor-table alloc, exactly like retail's s5), so the
//    missing 6th disposition is not "the spawn cursor is in a caller-saved reg";
//    it is the off-by-one at the head of the function - retail hands the
//    numEntitites count to s3 and the quad/actor loops' i to s4, ours swaps them,
//    and every later region inherits the shift.
//  - retail's actor-table zero loop compares its counter against s0 = count * 23
//    (the word count, CSE'd) and derives HeapAlloc's byte size from that same
//    register with `sll a0,s0,2`; our two-expression form materialises count*92
//    in s0 and count*23 in a1, which is why we emit an extra `move a1,s0` there.
//    Spelling the word count once into a local and looping to it measures WORSE
//    (866 insns / 82.32%), so retail's extra instruction is not recoverable that
//    way - do not retry it. Only two runs spent; the rest of the residual is the
//    hand-out shift described above and the relocation-spelling class.
// ROUND 700 (un-parked, measured, re-parked, 82.96% best): the actor-rotation
// loop at the tail was THREE instructions short because it read the volatile
// g_FieldActors ONCE and used the pointer for both statements, while retail reads
// it TWICE per iteration - `lw a1,0(s1)` for the RotMatrix arguments and a fresh
// `lui/lw g_FieldActors` for the `childMatrix = transformMatrix` copy (8 lw + 8 sw
// off that second pointer). Spelling the loop with a second read
// (pActor = ACTOR(i); ...; pActor = ACTOR(i); pActor->childMatrix = ...) takes the
// body 867 -> 871 instructions and 3468 -> 3484 bytes, i.e. retail's EXACT size and
// instruction count, and 82.38 -> 82.96%. Keep it: it is the only change so far
// that closed a size gap rather than a register.
// REGION TABLE (new, measured by aligning both objects on the 65 jal targets and
// counting instructions between them; ours vs retail, all at 871/3484 now):
// walkmesh header region 66 vs 69 (3 SHORT - retail derives &triangles/&vertices
// from &materialFlags and reads pFile at -0xC off &triangles, one base register for
// four symbols); spawn-loop tail (up to FieldAllocActorData) 23 vs 20 (3 LONG - the
// invisible arm re-reads g_FieldActors for all four statements where retail reuses
// the pointer it tested); RotMatrix(&g_FieldRotationVector, &D_800AFC30) 8 vs 6
// (2 LONG - retail's first argument is s0-0xB8 and its second FieldSetMatrix
// argument is s0-0x20, i.e. displacements off &g_FieldMotionSlotSteps: a struct view
// based at 0x800B2184 with the vector at +0, that arg at +0x98 and the steps at
// +0xB8 is the untried spelling); and seven 1-instruction gaps in the
// HeapAlloc/store/LZSS regions (retail gives the destination global's address a
// register where we store through $at).
// MEASURED DEAD this round: writing the nine `g_GameStagedFileBuffer + offset` LZSS
// source sums offset-first (`offset + (u8*)g_GameStagedFileBuffer`) is BYTE-IDENTICAL
// at 867/3468 - fold_rtx canonicalises the plus, so retail's `addu a1,v0,a1`
// (offset first) is not reachable that way; and a pActor local for the spawn loop's
// `status & 0x40` test (so the invisible arm reuses it) measures 82.91% / 876
// differing lines, slightly worse than the body above.
// ROUND 720: unparked, re-measured 82.96% (871 insns / 3484 bytes), then a NEW LEVER
// landed: the three matrix calls at 0x800B2184..0x800B223C are ONE base register in
// retail (s0 = &g_FieldMotionSlotSteps, then 'move a0,s0', 'addiu a0,s0,-0x20',
// 'addiu a0,s0,-0xB8'), and spelling them as three separate symbols (g_FieldMotionSlotSteps,
// g_FieldModelSlotScratch + 0x30, &g_FieldRotationVector) pays a lui/addiu pair for
// each. One typed pointer at the LAST of the three offsets reproduces retail exactly:
//   pSteps = g_FieldMotionSlotSteps; FieldSetMatrix(pSteps, ...);
//   FieldSetMatrix(pSteps - 16, ...); RotMatrix((SVECTOR*)(pSteps - 92), ...);
// -> 84.20% / 3476 bytes / 869 insns (differing lines 872 -> 854). The same change
// written as a struct anchored at 0x800B2184 measures 84.19% and is byte-identical
// in shape, but it needs a second symbol at an existing address (no duplicates exist
// in symbol_addrs.field.txt), so the pointer form is kept.
// Residual now: the body is 2 instructions SHORT of retail (869 vs 871) and the frame
// is still 0x98 against 0xA0 with s0-s4 against s0-s5 - the missing 6th callee-saved
// value of rounds 541/634/691, still the global allocno hand-out (retail s3=count,
// s4=i at the head, ours swapped). Unchanged residuals: the per-field-symbol store
// block at 0x800B0080..0x800B00B1 and the CLUT loop's g_FieldSpritePlacements+2/+6
// loads are relocation-spelling-only; the walkmesh header is 3 instructions short
// (&triangles/&vertices derived from &materialFlags) and the spawn-loop tail 3 long.
// RIP: do not restore the three-symbol spelling; it is 82.96 by measurement.
// The .rodata const has to be commented out while FieldLoad is a stub (see above),
// so restoring it is the first step of any unpark.
// ROUND 729 (un-parked, measured, re-parked): 84.63% / 3476 bytes / 869 insns against retail's 3484 / 871 - a NEW best over round 720's 84.20, differing lines 854 -> 840.
// The one change: the model-file site now allocates into a LOCAL and assigns the
// global from it (pModelFile = HeapAlloc(size,0); g_FieldModelFile = pModelFile;
// FieldLZSSDecompress(size, src, pModelFile);) instead of reading g_FieldModelFile
// back out of memory as the third argument, and the resolve loop then walks
// pModelFile while its bound still reads the global. Retail holds the ADDRESS of
// g_FieldModelFile in s0 (lui/addiu s0 before the jal, then sw v0,0(s0) and, after
// it, lw s2,0(s0) for the loop base plus a fresh lui/lw of the global for the
// bound) - the local form is the closest C gets without an address local.
// PRESET RE-SCREEN (the '$at'/G0 lead): -G0 measures 84.2, i.e. the SAME body and
// score as -G8, so the gp-vs-absolute wall is not this function's problem; an
// already-matched neighbour (FieldLZSSDecompress) stays 100.0 under -G0. Default
// stays. (Round 558's 2.6.0 = 80.39 and cdk = 74.37 still stand.)
// STILL 2 INSTRUCTIONS SHORT, and they are exactly the $s5 save/restore pair: the
// frame is 0x98 against retail's 0xA0 and we save s0-s4 against retail's s0-s5.
// Census of this round (all from the two .s files): the spawn loop uses five
// callee-saved values on BOTH sides - retail s0=pModel s1=temp s2=i*0x5C s4=i
// s5=pSpawn, ours s0=pModel s1=temp s2=i*0x5C s3=i s4=pSpawn - so the 6th allocno
// is not in the spawn loop; the zero-loop shape is identical too (retail
// s0=count*23 as both the HeapAlloc arg via sll a0,s0,2 and the loop bound, ours
// s0=count*23 for the arg plus a move a1,s0 copy for the bound - the round-691
// 'one word-count local' retry is still measured worse, do not redo it).
// NEW FACT for the next lane: retail's tail derives &g_FieldActors as
// 'addiu s1,a1,0x250' off the g_CameraAt2 base register it just formed for the
// three g_CameraAt2 stores, i.e. in the original source g_FieldActors sat 0x250
// past g_CameraAt2 in ONE declared object. That is the only remaining place where
// retail has an address in an s-register that our C cannot express with two
// separate extern scalars.
// ROUND 739 (un-parked, four spellings measured, re-parked): the baseline park is
// still the best score (84.63% / 3476 bytes / 869 insns / 840 differing lines), but
// the LAST TWO MISSING INSTRUCTIONS are now identified exactly, from the tail loop
// region of the two objects: retail holds &g_FieldActors in $s1 across the loop's
// RotMatrix calls (`addiu s1,a1,592`, derived from the &g_CameraAt2 base it forms
// for the vx store) and reads the loop bound as `lw v0,-4(s1)`, i.e. g_FieldNumActors
// is the word immediately BEFORE the g_FieldActors pointer in one declared record
// (+0x24C and +0x250 past g_CameraAt2). Our body re-forms both addresses with
// `lui/lw` per iteration, which is the +2.
// MEASURED THIS ROUND (each one compile, whole body, const live):
//  - `extern FieldActor* g_FieldActorsAddr[] __asm__("g_FieldActors");` + a
//    `ppActors = g_FieldActorsAddr;` local used only for the loop's FIRST read
//    (levers.md a-an-asm-label-array-extern): 83.58% / 3484 / 871 - retail's EXACT
//    byte and instruction count for the first time, with the address in $s1, but it
//    costs a `lui/addiu` pair for the formation (retail spends one `addiu`) and the
//    hand-out shifts, so the score falls.
//  - `ppActors = (FieldActor* volatile*)((u8*)&g_CameraAt2 + 0x250);`: 84.02% /
//    3480 / 870 / 839 differing lines - the closest instruction stream this function
//    has ever had (best differing-line count; objdiff's fuzzy is not monotone) and
//    the formation becomes `addiu s1,v1,592` off the camera base as in retail. The
//    remaining single instruction of the size gap is the loop bound above.
//  - the same tail written through a declared record
//    (FieldActorTableRecord { VECTOR cameraAt2; pad to 0x24C; s32 numActors;
//    FieldActor* volatile pActors; } anchored as `(FieldActorTableRecord*)&g_CameraAt2`
//    with `ppActors = &pActorRecord->pActors;` and `i < pActorRecord->numActors`):
//    83.89% / 3476 / 869 - gcc folds the field address back into the ordinary symbol
//    form (the levers.md struct-symbol no-op), so the record has to be a real symbol
//    at g_CameraAt2's address to pay off, and symbol_addrs.field.txt has no way to
//    declare a second name at an existing address.
// NEXT LANE: the untried combination is the `+0x250` cast formation together with the
// bound written as the same record's count (`*(s32*)((u8*)&g_CameraAt2 + 0x24C)`),
// which should close the last size gap; it needs the record symbol (or that cast) to
// be acceptable. Everything else - the per-field-symbol store block, the CLUT loop's
// +2/+6 loads and the `addu a1,a1,v1` operand mirrors - is relocation spelling and
// caps this body below objdiff 100 by construction.
// The .rodata const has to be commented out while FieldLoad is a stub (see above),
// so restoring it is the first step of any unpark.
// ROUND 751 (REPAIR lane, two spellings measured): the parked body did not compile
// un-parked because D_8006FAF4 was undefined - its const had been commented out
// (the stub's .s owns those 0x10 bytes). It is now DECLARED at file scope as
// extern const FieldVector3 D_8006FAF4, which compiles in both states; a conversion
// must still replace that line with the definition. Re-measured with the
// declaration: 84.63% / 3476 bytes / 869 insns / 840 differing lines, i.e. the
// round-729 body and number are current, not stale.
// MEASURED THIS ROUND, on the walkmesh header (the 3-short region of the round-700
// table) - both are WORSE at the link gate, do not redo them:
//  - struct-pointer spelling (pWalk->triCount, pWalk->pMaterialFlags,
//    pWalk->pTriangles[i], pWalk->pVertices[i], with the separate globals kept in the
//    D_800AFD10 line): 85.27% / 3452 / 863. Best fuzzy score and best differing-line
//    count (836) this function has had, but EIGHT instructions short: gcc hoists both
//    pWalk->pFile loads out of the triangle loop, where retail reloads
//    lw v1,-0xC(a2) (a2 = &pWalk->pTriangles[0]) once per store.
//  - the same with u32** pTri/pVert destination-pointer locals, to make the stores
//    untrackable and force that reload: 84.13% / 3460 / 865 - only 2 of the 8 come
//    back. The pFile reload is not reachable by either spelling this round; the
//    869-instruction baseline stays parked because instruction count is the gate.
// ROUND 751B (un-parked, two spellings, re-parked): baseline re-confirmed at 84.63% / 3476 bytes / 869 insns (retail 3484 / 871), so the park is current. Round 739's untried NEXT LANE (the +0x250 cast formation TOGETHER with the bound read off the same base) is now MEASURED and dead: 'pActorTable = (FieldActorTable*)((u8*)&g_CameraAt2 + 0x24C)' with pActorTable->numActors / ->pActors scores 84.61% / 3468 / 867 (gcc folds both fields back to the ordinary g_FieldActors / g_FieldNumActors symbol form, two instructions LOST), and the pointer form 'ppActors = (FieldActor* volatile*)((u8*)&g_CameraAt2 + 0x250)' with the bound as '*(s32*)((u8*)&g_CameraAt2 + 0x24C)' scores 84.02% / 3480 / 870 with the best differing-line count this function has had (839) - one instruction short, and objdiff's fuzzy prefers the shorter baseline. So the tail-base lead does not close the size gap either. THE CEILING STANDS (round 682): the ~30 config/params stores plus the CLUT loop's +2/+6 loads are relocation-spelling only, so objdiff can never print 100.00% for this body and the gate is check_bin; the closest instruction stream measured on this function is the round-751 walkmesh struct spelling at 863 insns, 8 short, so no spelling tried in ten rounds links. Everything else in the notes above is unchanged.
// ROUND 752 (un-parked, three spellings measured, re-parked at a NEW BEST): 86.62% /
// 3492 bytes / 873 insns / 834 differing lines, against retail 3484 / 871 and the
// round-729..751B baseline 84.63% / 3476 / 869 / 840. TWO real levers landed, both in
// the walkmesh block, and they are the "loop.c will not hoist a load through a
// register pointer, but will hoist a load of a symbol" split this function kept
// tripping on:
//  (1) THE TRIANGLE LOOP'S BOUND MUST BE A STRUCT FIELD, NOT A SYMBOL. Written as
//      'for (i = 0; i < g_FieldWalkmeshTriCount; i++)' the symbol load is hoisted
//      into the preheader (one lh, tested against a register); written as
//      'for (i = 0; i < g_FieldWalkmesh.triCount; i++)' gcc emits 'lh 60(base)' INSIDE
//      the loop, exactly retail's per-iteration 'lh 0x30(a2)' reload, and the loop's
//      whole 17-instruction stream then matches retail's multiset and order
//      (lw/addiu/lw/addiu/addu/sw x2, lh, nop, slt, bnez, addiu). Alone that spelling
//      measured 84.72% / 3472 / 868.
//  (2) DROP THE pWalk LOCAL: spell the whole block with the plain global struct
//      'g_FieldWalkmesh.pFile / .unk2C / .pMaterialFlags / .pTriangles / .pVertices /
//      .triCount' and delete 'pWalk = &g_FieldWalkmesh;'. Retail reads pFile with a
//      BARE symbol load ('lui v0,%hi(g_FieldWalkmesh); lw v0,%lo(...)(v0)') and stores
//      pMaterialFlags through an la'd base register with the sw in the blez delay
//      slot; the plain-global spelling reproduces both (a kept pWalk pointer makes
//      them 'lw 0(reg)' and 'sw sym', costs the delay slot and shifts the hand-out).
//      With the local: 85.77% / 3496 / 874. Without it AND with (1): the numbers above.
// REGION TABLE, ours vs retail, by aligning both objects on the 65 jal targets
// (left=retail, right=ours, delta ours-retail): prologue -1; walkmesh-preheader region
// +1; four 1-instruction gaps in the LZSS/HeapAlloc chain +-1 five times; model-header
// loop -2; actor-table alloc region +2; spawn-loop body -1; memcpy region -1; the
// invisible arm +3; config block +1; tail RotMatrix loop +1; tail -1. Net +2.
// WHAT IS LEFT, named, biggest first:
//  - invisible arm (+3): retail reuses the value register it tested ('lhu v1,88(a0)'
//    then 'andi v0,v1,0x40' then 'ori v0,v1,0x20; sh v0,88(a0)' through the actor
//    pointer it already had); our 'ACTOR(i)->status |= ACTOR_STATUS_INVISIBLE;'
//    re-reads the status and re-forms the actor address (lui/lw/addu/lhu extra). The
//    untried spelling is ONE actor pointer plus ONE status local for that arm
//    ('u16 status = pActor->status;' and 'pActor->status = status | ACTOR_STATUS_INVISIBLE').
//    Round 700's measured-worse attempt used a pActor local WITHOUT the status value, so
//    that is not the same experiment.
//  - actor-table alloc (+2): ours materialises count*92 in one register and count*23 in
//    another and pays a move; retail compares against sll-derived count*23 and derives
//    the byte size from it (round 691's one-word-count local retried worse - do not).
//  - walkmesh preheader (+1): retail anchors the preheader at &g_FieldWalkmeshMaterialFlags
//    (a2), derives triangles as a2+4 and vertices as a2+0x14 and then reaches pFile and
//    triCount as -0xC(a2)/0x30(a2) off the TRIANGLES register; our struct offsetting
//    makes gcc spend one more addu deriving a second base for triCount.
//  - model-header loop (-2): retail reads g_FieldModelFile twice per use-pair (bound and
//    base) where our pModelFile local serves both - same class as the walkmesh loop, so
//    the bound there should be spelled '((s32*)g_FieldModelFile)[0]' rather than off the
//    local; not tried this round (the local is what round 729 needed for the third
//    argument of FieldLZSSDecompress).
// CEILING unchanged (round 682): the ~30 per-field-symbol stores in the config/params
// block and the CLUT loop's g_FieldSpritePlacements+2/+6 loads are relocation spelling
// only, so this body cannot print objdiff 100.00% and the gate is check_bin.
// PARKED round 752 best 86.62% / 3492 bytes / 873 insns / 834 differing lines (retail 3484 / 871). See the ROUND 752 note above for the two spellings that landed and the named residual per region.
// ROUND 771: un-parked, baseline re-confirmed current (86.62% / 3492 / 873 insns), then ONE
// new lever landed: 87.00% / 3472 bytes / 868 insns / 835 differing lines. The invisible arm now
// reads its status through one actor pointer and one value local --
// pActor = ACTOR(i); status = pActor->status; if ((status & 0x40) == 0) { model arm }
// else { pActor->status = status | ACTOR_STATUS_INVISIBLE; ... } with u16 status at the top of
// the function -- because retail reuses the value it tested (ori v0,v1,0x20; sh v0,88(a0)) and the
// pointer it tested through (a0). That takes the arm from 20 instructions to 15 (retail 18).
// The 3 still missing are retail THREE nop load-delay fills in that arm: retail emits
// lui v0, lw v0,0(v0), nop, addu v0,s2,v0, sh zero,80(v0) per rotation store, while our gcc hoists
// all three address loads and interleaves them (lui v1, lw v1, ori, sh, lui v0, lw v0, addu v1...)
// so no hazard is left and no nop is emitted. That is a scheduler difference inside one
// 15-instruction arm, not a spelling; nothing tried moves it.
// MEASURED DEAD this round: the model-header loop walk base spelled as the global
// (g_FieldModelFile + ((s32*)g_FieldModelFile)[i + 1]) instead of the pModelFile local -- gcc CSEs
// the global reads anyway, so it measures 86.61% / 868 / 849 differing lines, worse than the local.
// The body is now 3 instructions SHORT of retail (868 vs 871) where the round-752 body was 2 LONG;
// neither links, so this park keeps the better fuzzy score. Everything in the notes above (the
// relocation-spelling ceiling, the s1..s5 hand-out shift, the missing s5 pair) still stands.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/field/nonmatchings/main/misc3", FieldLoad);
#else
void FieldLoad(void) {
    FieldActor* pActor;
    FieldActorModelData* pModel;
    ModelPart* pModelPart;
    u8* pModelFile;
    u16* pSpawn;
    s32* pOffsets;
    u32* pWord;
    void* pTimData;
    void* pClutData;
    s32 size;
    s32 count;
    s32 i;
    s32 j;
    s16* pSteps;
    u16 value;
    u16 status;
    FieldVector3 defaultVector;

    defaultVector = D_8006FAF4;
    FieldResetState();

    *(FieldSceneFileHeader*)g_FieldSpritePlacements = *(FieldSceneFileHeader*)g_GameStagedFileBuffer;

    for (i = 0; i < 4; i++) {
        for (j = 0; j < 4; j++) {
            FieldInitTableQuad((Quad*)&D_800B06BC[i * 4 + j], j, i, 0);
        }
    }
    FieldInitTableQuad((Quad*)&D_800B0DBC[0], 4, 4, 1);
    FieldInitTableQuad((Quad*)&D_800B0DBC[1], 5, 5, 1);
    FieldInitTableQuad((Quad*)&D_800B0DBC[2], 6, 6, 1);
    FieldInitTableQuad((Quad*)&D_800B0DBC[3], 7, 7, 1);
    FieldInitTableQuad((Quad*)&D_800B0DBC[4], 8, 8, 1);
    func_8007A5C4();

    size = STAGED_FILE->timPackageSize + 0x10;
    pTimData = HeapAlloc(size, 1);
    FieldLZSSDecompress((void*)size, (u8*)g_GameStagedFileBuffer + STAGED_FILE->timPackageOffset, pTimData);
    count = *(s32*)pTimData;
    pOffsets = (s32*)pTimData + 1;
    for (i = 0; i < count; i++) {
        FieldLoadTIM((u_long*)((u8*)pTimData + *pOffsets++));
    }

    size = STAGED_FILE->clutDataSize + 0x10;
    pClutData = HeapAlloc(size, 0);
    FieldLZSSDecompress((void*)size, (u8*)g_GameStagedFileBuffer + STAGED_FILE->clutDataOffset, pClutData);
    count = *(s32*)pClutData;
    pOffsets = (s32*)pClutData + 1;
    for (i = 0; i < count; i++) {
        u_short texX = g_FieldSpritePlacements[i].texX;
        s16 clutLoaded = g_FieldSpritePlacements[i].clutLoaded;
        u_short texY = g_FieldSpritePlacements[i].texY;

        if (clutLoaded == 0) {
            GfxLoadClutsAccelerated((u8*)pClutData + *pOffsets, texX, texY);
        }
        pOffsets++;
    }
    DrawSync(0);
    HeapFree(pTimData);
    HeapFree(pClutData);

    size = STAGED_FILE->modelDataSize + 0x10;
    pModelFile = HeapAlloc(size, 0);
    g_FieldModelFile = pModelFile;
    FieldLZSSDecompress((void*)size, (u8*)g_GameStagedFileBuffer + STAGED_FILE->modelDataOffset, pModelFile);
    for (i = 0; i < *(s32*)g_FieldModelFile; i++) {
        ModelResolvePointers((ModelFileHeader*)(pModelFile + ((s32*)pModelFile)[i + 1]));
    }

    FieldLZSSDecompress((void*)(STAGED_FILE->unk3Size + 0x10),
                        (u8*)g_GameStagedFileBuffer + STAGED_FILE->pUnk3Data, g_GameSkinRecords);

    size = STAGED_FILE->scriptsSize + 0x10;
    g_FieldCurScriptFile = HeapAlloc(size, 0);
    FieldLZSSDecompress((void*)size, (u8*)g_GameStagedFileBuffer + STAGED_FILE->scriptsOffset, g_FieldCurScriptFile);
    g_FieldActiveActorCount = g_FieldCurScriptFile->numScripts;
    g_FieldScriptVMCurScriptData = (u8*)g_FieldCurScriptFile->metadata + g_FieldActiveActorCount * 0x40;

    size = STAGED_FILE->triggersSize + 0x10;
    g_pFieldTriggerZones = HeapAlloc(size, 0);
    FieldLZSSDecompress((void*)size, (u8*)g_GameStagedFileBuffer + STAGED_FILE->triggersOffset, g_pFieldTriggerZones);

    size = STAGED_FILE->dialogsSize + 0x10;
    g_FieldDialogs = HeapAlloc(size, 0);
    FieldLZSSDecompress((void*)size, (u8*)g_GameStagedFileBuffer + STAGED_FILE->dialogsOffset, g_FieldDialogs);

    size = STAGED_FILE->walkmeshSize + 0x10;
    g_FieldWalkmesh.pFile = HeapAlloc(size, 0);
    FieldLZSSDecompress((void*)size, (u8*)g_GameStagedFileBuffer + STAGED_FILE->walkmeshDataOffset, g_FieldWalkmesh.pFile);

    pWord = (u32*)g_FieldWalkmesh.pFile + 1;
    g_FieldWalkmeshTriCount = *(s32*)g_FieldWalkmesh.pFile;
    for (i = 0; i < 4; i++) {
        g_FieldWalkmesh.unk2C[i] = *pWord++ / 14;
    }
    g_FieldWalkmesh.pMaterialFlags = (u32*)((u8*)g_FieldWalkmesh.pFile + *pWord++);
    for (i = 0; i < g_FieldWalkmesh.triCount; i++) {
        g_FieldWalkmesh.pTriangles[i] = (u32*)((u8*)g_FieldWalkmesh.pFile + *pWord++);
        g_FieldWalkmesh.pVertices[i] = (u32*)((u8*)g_FieldWalkmesh.pFile + *pWord++);
    }
    D_800AFD10 = g_FieldWalkmesh.pTriangles[0] - g_FieldWalkmesh.pMaterialFlags;

    size = STAGED_FILE->spriteDataSize + 0x10;
    g_FieldSpriteData = HeapAlloc(size, 0);
    FieldLZSSDecompress((void*)size, (u8*)g_GameStagedFileBuffer + STAGED_FILE->spriteDataOffset, g_FieldSpriteData);

    g_Scene.scrollLimits[0] = 1;
    g_Scene.scrollLimits[1] = 1;
    g_Scene.scrollLimits[2] = 1;
    g_Scene.scrollLimits[3] = 1;
    func_8006FDEC((s16*)&STAGED_FILE->lightData);

    count = STAGED_FILE->numEntitites;
    pSpawn = STAGED_FILE->actorData;
    g_FieldNumActors = count;
    pWord = HeapAlloc(count * sizeof(FieldActor), 0);
    g_FieldActors = (FieldActor*)pWord;
    for (i = 0; i < count * (s32)(sizeof(FieldActor) / sizeof(s32)); i++) {
        pWord[i] = 0;
    }

    for (i = 0; i < g_FieldNumActors; i++) {
        ACTOR(i)->status = *pSpawn++;
        ACTOR(i)->rotation.x = pSpawn[0];
        ACTOR(i)->rotation.y = pSpawn[1];
        ACTOR(i)->rotation.z = pSpawn[2];
        pSpawn += 3;
        value = pSpawn[0];
        pActor = ACTOR(i);
        pActor->transformMatrix.t[0] = value;
        pActor->childMatrix.t[0] = value;
        value = pSpawn[1];
        pActor = ACTOR(i);
        pActor->transformMatrix.t[1] = value;
        pActor->childMatrix.t[1] = value;
        value = pSpawn[2];
        pActor = ACTOR(i);
        pActor->transformMatrix.t[2] = value;
        pActor->childMatrix.t[2] = value;
        pSpawn += 3;
        pActor = ACTOR(i);
        status = pActor->status;
        if ((status & 0x40) == 0) {
            j = *pSpawn;
            pModel = HeapAlloc(sizeof(FieldActorModelData), 0);
            ACTOR(i)->pModelData = pModel;
            pModelPart = (ModelPart*)((u8*)g_FieldModelFile + ((s32*)g_FieldModelFile)[j + 1] + 0x10);
            pModel->pBounds = (FieldActorModelBounds*)pModelPart;
            ModelAllocatePackets(pModelPart, (void**)&pModel->pPrimitiveBuffers[0],
                                 (void**)&pModel->pPrimitiveBuffers[1]);
            ModelInitializePacket((ModelPart*)pModel->pBounds, pModel->pPrimitiveBuffers[0],
                                  (ACTOR(i)->status & 0xC) >> 2);
            memcpy(pModel->pPrimitiveBuffers[1], pModel->pPrimitiveBuffers[0],
                   ((ModelPart*)pModel->pBounds)->unk20[1].modelPacketSize);
            if (ACTOR(i)->status & 0x2000) {
                HeapChangeCurrentUser(3, 0);
                pModel->pScripts = func_800303C8((ModelPart*)pModel->pBounds, 0);
                HeapChangeCurrentUser(8, 0);
            }
            ModelFileTrimHeapBlock((ModelFileHeader*)pModel->pBounds);
        } else {
            pActor->status = status | ACTOR_STATUS_INVISIBLE;
            ACTOR(i)->rotation.x = 0;
            ACTOR(i)->rotation.y = 0;
            ACTOR(i)->rotation.z = 0;
        }
        pSpawn++;
        FieldAllocActorData(i);
    }

    if (g_FieldSystemMode == 0) {
        func_802812A4();
    }
    FieldTextBoxInitialize();
    FieldFadeInitialize();
    HeapUnpinBlock(g_GameStagedFileBuffer);
    HeapFree(g_GameStagedFileBuffer);
    HeapChangeCurrentUser(5, 0);
    GfxAllocateWorkBuffers(0x3C00, 0);
    WorkListsReset();
    HeapChangeCurrentUser(8, 0);
    pSteps = g_FieldMotionSlotSteps;
    FieldSetMatrix(pSteps, 0x800, 0, 0, 0x800, 0, 0, 0x800, 0, 0);
    FieldSetMatrix(pSteps - 16, 0x1F8, -0xFC1, -0x1F8, 0, 0, 0, 0, 0, 0);

    g_FieldBackgroundB = 0x1E;
    g_FieldBackgroundG = 0x1E;
    g_FieldBackgroundR = 0x1E;
    g_FieldScreenEffectConfig.unk4 = 0x140;
    g_FieldScreenEffectConfig.unkE = 0;
    g_FieldScreenEffectParams.unk9 = 0;
    g_FieldScreenEffectParams.unk8 = 0;
    g_FieldScreenEffectParams.unk6 = 0;
    g_FieldScreenEffectParams.unk5 = 0;
    g_FieldScreenEffectParams.unk4 = 0;
    g_FieldScreenEffectParams.unk2 = 0;
    g_FieldScreenEffectParams.unk1 = 0;
    g_FieldScreenEffectParams.unk0 = 0;
    g_FieldScreenEffectConfig.unk10 = 0;
    g_FieldScreenEffectConfig.unk18 = 0x1000;
    g_FieldScreenEffectParams.unk10 = 0;
    g_FieldScreenEffectParams.unkE = 0;
    g_FieldScreenEffectParams.unkC = 0;
    g_FieldScreenEffectConfig.unkC = 0;
    g_FieldScreenEffectConfig.unkA = 0;
    g_FieldScreenEffectConfig.unk8 = 0;
    g_FieldScreenEffectConfig.unk6 = 0;
    g_FieldScreenEffectConfig.unk2 = 0;
    g_FieldScreenEffectConfig.unk0 = 0;
    g_FieldScreenEffectEnabled = 0;
    g_FieldScreenEffectConfig.unk14 = 0;
    g_FieldScreenEffectParams.unkA = 0x20;
    g_FieldEntryRoutineFinished = 0;

    func_800A28D4();
    g_FieldEntryRoutineFinished = 1;
    RotMatrix((SVECTOR*)(pSteps - 92), &D_800AFC30);
    D_800AFC4C = 0;
    D_800AFC48 = 0;
    D_800AFC44 = 0;
    if (g_FieldScreenEffectEnabled != 0) {
        g_FieldScreenEffectData = func_8002709C(g_FieldScreenEffectConfig.unk0, g_FieldScreenEffectConfig.unk2, g_FieldScreenEffectConfig.unk4, g_FieldScreenEffectConfig.unk6,
                                                g_FieldScreenEffectConfig.unk8, g_FieldScreenEffectConfig.unkA, g_FieldScreenEffectConfig.unkC, g_FieldScreenEffectConfig.unkE,
                                                (VECTOR*)&g_FieldScreenEffectConfig.unk10, &g_FieldScreenEffectParams, g_FieldScreenEffectParams.unkC,
                                                g_FieldScreenEffectParams.unkE, g_FieldScreenEffectParams.unk10);
    }
    HeapChangeCurrentUser(8, 0);

    pActor = (FieldActor*)(g_FieldPlayerActorIndex16 * sizeof(FieldActor) + (s32)g_FieldActors);
    g_CameraAt2.vx = pActor->transformMatrix.t[0] << 16;
    g_CameraAt2.vy = pActor->transformMatrix.t[1] << 16;
    g_CameraAt2.vz = pActor->transformMatrix.t[2] << 16;
    for (i = 0; i < g_FieldNumActors; i++) {
        pActor = (FieldActor*)(i * sizeof(FieldActor) + (s32)g_FieldActors);
        RotMatrix(&pActor->rotation, &pActor->transformMatrix);
        pActor = (FieldActor*)(i * sizeof(FieldActor) + (s32)g_FieldActors);
        pActor->childMatrix = pActor->transformMatrix;
    }

    FieldLoadAndCreateObjectModels();
    FieldLoadActorAnimationFiles();
    g_GameStagedFileTag = -1;
    g_GameStagedFileIndex = -1;
    FieldUpdateActorRenderModes();
    FieldSnapPartyToPlayer();
    g_FieldRenderContextUseOT2 = g_FieldScreenEffectEnabled ? 1 : FieldAnyActorHasFlag8000();

    for (i = 0; i < g_FieldActiveActorCount; i++) {
        pActor = (FieldActor*)(i * sizeof(FieldActor) + (s32)g_FieldActors);
        if (pActor->status & 0x40) {
            if ((pActor->pActorData->flags & 0x1000000) == 0) {
                func_800223B0(pActor->pSpriteData,
                              (s16)((u16)pActor->pActorData->rotation.vz + (u16)g_CamInterpolation.curAngleY));
            } else {
                SpriteSetDirection(pActor->pSpriteData, pActor->pActorData->rotation.vz);
            }
        }
    }
}
#endif




