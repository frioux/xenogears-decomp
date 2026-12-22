#include "common.h"
#include "field/actor.h"
#include "field/main.h"
#include "psyq/libgpu.h"
#include "psyq/libetc.h"
#include "system/archive.h"
#include "system/memory.h"
#include "system/controller.h"
#include "field/effects.h"
#include "field/particles.h"
#include "field/script_vm.h"
#include "main/game.h"

extern int g_FrameDeltaTime;

extern void ArchiveCdDataSync(int mode);
extern s32 g_FieldWdsBankReloadPending;
extern s32 g_PlayerActorIndex;
extern s16 g_Unknown_800B2344;


extern s32 g_GameSceneMapNum;
extern int ArchiveLoadStagedFileIfChanged(int fileIndex, s32 arg1);
void FieldInitializeControllersAndMouse(void);
void func_80077884(void);
void func_80077AB4(void);

void FieldInitializeControllers(void) {
    HeapChangeCurrentUser(HEAP_USER_YOSI, NULL);
    ArchiveSetIndex(ARCHIVE_DIR_FIELD, 0);
    FieldInitializeControllersAndMouse();
}

void FieldRenderSync(void) {
    DrawSync(0);
    Vsync(0);
}

extern s32 g_GameUITextureFileStaged;
extern void* g_GameUITextureFileBuffer;
extern s16 D_800C2690;
extern s16 D_800C2692;
extern s16 D_800C38FC;
extern s16 D_800C38FE;
extern RECT D_800B004C;
extern u_long D_800AFC08[];

extern int ArchiveDecodeAlignedSize(unsigned int entryIndex);
extern void ArchiveReadFileToBuffer(s32 index, void* pBuffer, u32 arg2, u32 flags);
extern void ResolveArchiveEntryPointers(u32* header);
extern void FieldLoadTIMWithClut(u_long* pTimData, short x, short y, short clutX, short clutY,
                                 short clutWidth, short clutHeight);

typedef struct {
    s16 x; s16 y; s16 clutX; s16 clutY; s16 clutWidth; s16 clutHeight;
} FieldUITextureRect; // Size: 0xC

extern FieldUITextureRect D_800ADC44[];

// 88.91% (432 bytes / 108 insns vs retail's 428 / 107). ROUND 508 took it 87.32 -> 88.91 by matching
// retail's STATEMENT ORDER, which no earlier round had tried: this body assigns i = 0 first, then the
// table base, then pHeight (base + 5 s16), then pX (base), and only then calls HeapUnpinBlock - retail's
// `move s5,zero` / `lui+addiu base` / `addiu s4,base,0xA` / [HeapUnpinBlock jal slot] `move pX,base`.
// The loop walks pEntry with an explicit `pEntry++` statement (retail increments it in the bnez delay
// slot) and keeps pX/offset/pHeight as three walking values. Two runs measured the same bytes with pX
// assigned either side of HeapUnpinBlock, so that one line is not load-bearing.
// RESIDUAL 1 - the 6-way callee-saved ROTATION, and it is closed on the allocator's own arithmetic, so
// do not spend spellings on it. cc1 -da/-dl/-dg on this body (Default flags): processing order
// `6 regs to allocate: 75 76 73 74 77 72`, dispositions `75 in 16 (s0) 76 in 17 73 in 18 74 in 19 77
// in 20 72 in 21` = pEntry, offset, pX, pHeight, i, base in $s0..$s5; retail needs offset, pEntry,
// base, pX, pHeight, i. lreg: base 5 refs / 76 insns, i 7/40, pHeight 7/37, pX 7/34, offset 7/26,
// pEntry 7/25. The priority is floor_log2(refs)*refs*size/live, so base must clear pX's quotient, which
// takes base to 16 references at a 76-insn live range (or a live range under 24 insns): unreachable
// from any spelling, since retail's own stream pins base's one def and its 4-5 uses. The offset/pEntry
// pair is 1 insn of live range apart and would be the near-miss half if base could move at all.
// RESIDUAL 2 - the middle four arguments, unchanged from earlier rounds: retail re-creates
// base+offset FOUR times (`addu v0,s2,s0` / `addu v1` / `addu a0` / `addu t0`, then lh 2/4/6/8 off
// each) where every C spelling cse-merges to one `addu` and reads all four off it. Six pointer/offset
// spellings cleared with cc1_probe in round 476 plus four locals / int locals / struct-array indexing
// (73-85%) before that; base+offset is ONE value in C, so this is not a spelling question.
// PRESET: -O1 65.89, -O3 and gcc-2.7.2-cdk -G0 do not compile, gcc-2.6.0 identical to Default,
// -G0 scores 92.09 BUT its body is 16 bytes SHORTER than retail and still has a single add, so that
// number is diff-side (the RECT tail's base+disp stores), not progress on residual 2.
// TAIL: retail stores rect.x through $a0 (the address it reuses for StoreImage) and y/w/h through the
// FIELD symbols D_800B004E/50/52 - our struct spelling reaches those by folding, and the store order
// differs only because reorg fills the loop's bnez slot with `li v0,0xFB`. Retail's object also carries
// a dead `addiu s1,s1,-4` in the StoreImage delay slot that no C emits.
// ROUND 530 re-measure: unparked and diffed, still exactly 88.91% / 432 bytes / 108 insns, so the number above is current.
// ROUND 530 also cleared four more spellings of residual 2, all still ONE addu and all worse: the typed
// form 'D_800ADC44[i].y/.clutX/.clutY/.clutWidth' kept alongside the pX/pHeight walkers is 80.39% / 452
// bytes / 113 insns (it loses a saved word, frame 56) and 83.14 under -G0; the same four reads behind a
// 'static inline s16 FieldUITextureHalf(u8* pBase, s32 offset, s32 disp)' helper is 85.75% with 61 diff
// lines (cse folds the sum anyway). cc1 probes on this live body: -fno-rerun-cse-after-loop and
// -fno-strength-reduce both leave FieldLoadUITextures BYTE-IDENTICAL (they do change other functions in
// the unit), so the three missing adds are not a pass a flag switches off. The mechanism, for the next
// lane: under -G8 cc1 keeps 'D_800ADC44 + index' as a symbolic MEM operand ('lh v0,D_800ADC44+2(s0)')
// and never forms a register-register sum for loop.c to duplicate, while retail's four sums come from a
// source-level 'base + offset' that cse1 folds here before loop.c sees it. Coupling worth recording: even
// with the four adds, base's ref count only reaches about 8 (priority 3*8/76 = 0.32) against pX's
// 2*7/34 = 0.41, so base would still land 5th - retail's own six-register hand-out is not predicted by
// the refs/live formula either, i.e. residual 1 is not a ref-count question. Park stands.
// ROUND 620 re-measure: unparked and diffed, still 88.91% / 432 bytes / 108 insns against retail's 428 / 107 (111 vs 108 instructions, 59 differing lines) - the number above is current, and the FULL diff of this body says the residual is exactly the two items the notes already name plus nothing else:
// - the 3 missing adds: this body has ONE 'addu v1,s5,s1' and reads y/clutX/clutY/clutWidth off it ('lh a2,2' / 'lh a3,4' / 'lh v0,6' / 'lh v0,8' all (v1)), where retail has 'addu v0,s2,s0' / 'addu v1,s2,s0' / 'addu a0,s2,s0' / 'addu t0,s2,s0' with one 2/4/6/8 disp off each. The source structure matches retail's three-walker shape exactly (pX at +0, base+offset for the middle four, pHeight at +0xA, pEntry), so the adds are the only structural gap.
// - the 6-register hand-out is a full MIRROR, not a rotation: retail base=s2 pX=s3 pHeight=s4 offset=s0 pEntry=s1 i=s5; this body base=s5 pX=s2 pHeight=s3 offset=s1 pEntry=s0 i=s4. Read the -dl numbers in the note above before spending a spelling on it.
// - the RECT tail differs only in scheduling: retail emits 'li v0,0xFB' before 'sh zero,0(a0)' and this body fills the loop's bnez slot with 'li v0,0xFB'; retail's dead 'addiu s1,s1,-4' in the StoreImage delay slot has no C.
// No new spelling tried this round; the four-adds lever (levers.md, 'a-duplicated-source-level-sum-is-folded-before-loop-c-sees-it') is settled on this function.
// 88.91% (432 bytes / 108 insns vs retail's 428 / 107). ROUND 644: two NEW spellings measured, both worse, and both narrow the search: (a) middle four as typed 'D_800ADC44[i].y/.clutX/.clutY/.clutWidth' -> 77.60% / 448 bytes / 112 insns, and it DOES emit retail's FOUR separate adds - but each is 'lui at,%hi D_800ADC44+2k / addu at,at,s0 / lh 0(at)' because under -G8 cc1 forms 'symbol + reg' through $at instead of one base register; (b) same four through a 'FieldUITextureRect* pBase' variable -> 87.04% / 420 bytes / 105 insns: loop.c folds 'pBase + i*12' into ONE walking pointer biv ('lh 2(s0)/4/6/8', no adds) and the frame drops to 56 with five saved regs. So: the indexed form gives retail's four adds (needs a base register, not $at), the pointer form gives retail's base register (but no adds), and retail has BOTH - base in $s2 plus a scaled-index biv in $s0 plus four adds. That combination needs a source where the scaled index is shared by givs on different bases, which is what combine_givs stops. RECT tail unchanged (retail's dead addiu s1,s1,-4 in the StoreImage delay slot still has no C).
// ROUND 664 re-measured at 88.91% / 432 bytes / 108 insns (unpark + full diff: unchanged, 59 differing
// lines, every one of them residual 1 or 2). Two NEW spellings of residual 2, both narrow it further:
//  (a) the middle four as 'pBase + (offset + 2)' - the only C spelling that puts the +2k INSIDE the sum -
//      is 88.91% / 432 / 108 again and the ONLY change it makes is the addu's operand order ('addu v1,s1,s5',
//      offset first, where retail and the ungrouped body both say 'addu v1,s5,s1'), so cc1's fold_rtx
//      reassociates the grouped tree back to one canonical 'base + offset' and cse1 merges it exactly as
//      before. Keep the ungrouped spelling: it has retail's operand order for free.
//  (b) 'offset' replaced by inline 'i * 0xC' in the four ('*(s16*)(pBase + i * 0xC + 2)' ...) is 87.04% /
//      420 / 105 insns with frame 0x38 and five saved regs: loop.c folds 'pBase + i*12' into ONE walking
//      base biv ('lh 2(s0)/4/6/8') and the base register disappears entirely, i.e. the mult form is WORSE
//      than the separate-offset biv, not better. Both spellings cost the base register; neither multiplies
//      the addu.
// With round 644 that closes the axis: a sum written 'base + offset' is shared by cse1, a sum written
// 'base + i*C' is biv'd by loop.c, and only a SYMBOL base makes reload re-emit the add per MEM (through
// $at, i.e. with no base register). No C spelling leaves the sum unshared for reload while keeping the base
// in a register, so residual 2 needs loop.c's combine_givs to see four givs on one base register, which cc1
// does not produce from any source tried here. Park stands at 88.91%.
// ROUND 684 re-measure: unchanged at 88.91% / 432 bytes / 108 insns against retail's 428 / 107, same 59 differing
// lines (residuals 1 and 2 only). One NEW spelling measured and dead: a `RECT* pRect = &D_800B004C;` local for the
// four tail stores plus `StoreImage(pRect, D_800AFC08)` compiles BYTE-IDENTICALLY to the symbol spelling - cc1 folds
// the local back to the symbol - so retail's `sh zero,0(a0)` (the RECT address in the register StoreImage reuses)
// against this body's `sh zero,0(at)` reload is reorg scheduling of the low-priority zero store, not a source
// question, and the tail's dead `addiu s1,s1,-4` still has no C. Park stands at 88.91.
// ROUND 713 re-measure: 88.91% / 432 bytes / 108 insns vs retail's 428 / 107, the same 59 differing lines and
// no other residual, so the two items above are current. One thing the earlier rounds did not state, read off
// the FULL diff and worth the next lane's time: retail's four identical `addu v0/v1/a0/t0,s2,s0` are FOUR
// RELOAD REMATERIALIZATIONS OF ONE ADDRESS PSEUDO, not four source sums - it is one value (`base + offset`)
// that lost the allocation contest (retail's six callee-saved are exactly base/pX/pHeight/offset/pEntry/i)
// and was re-formed per MEM operand, which is why cse never enters into it. This body's same sum gets `$v1`
// because it is computed immediately before the calls and `$v1` is free there. So the goal is not to spell
// four sums but to make that one pseudo lose a register - and the residual-1 arithmetic below says that needs
// base at 16 refs, i.e. it is the same wall from the other side. Two head differences are statement order
// only, both already covered above: `move s1,zero` (offset = 0) sits after the buffer load here and in
// retail's ResolveArchiveEntryPointers jal slot, and pX's copy is `move s2,s5` after
// ResolveArchiveEntryPointers here against retail's `move s3,s2` in the HeapUnpinBlock slot. Park at 88.91.
// ROUND 733 re-measure: 88.91% / 432 bytes / 108 insns vs retail 428 / 107, the same 59 differing lines (residuals 1 and 2 only; both walls above are current). One NEW axis measured and dead: DECLARATION ORDER rewritten to retail's register rank (pEntry, offset, pBase, pX, pHeight, i) is BYTE-IDENTICAL to the parked body, closing the last untried spelling of residual 1's mirror from the source side. Park stands at 88.91.
// ROUND 772 re-measure: 88.91% / 432 bytes / 108 insns against retail's 428 / 107, the same 59 differing lines (residuals 1 and 2 only). Two NEW spellings measured, both dead: (a) the middle four as the OFFSET-FIRST INTEGER cast sum '*(s16*)(offset + (u32)pBase + 2)' ... '+ 8)' (lever c-cast-sum-with-the-offset-term-first's form, never tried here because every earlier round used a pointer base) is 88.91 / 432 / 108 and its ONLY effect is flipping the single addu to index-first ('addu v1,s1,s5' against the parked body's 'addu v1,s5,s1') - so the operand-order lever works but the ADD COUNT does not follow: the sum is still one value. (b) the same four read into four s16 source locals first (rowY/clutX/clutY/clutWidth, then passed) is 83.56 / 440 / 110 - still one addu, and the s16 locals force 'lhu' + 'sll/sra' on the two fields the call narrows. Park stands at 88.91.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/field/nonmatchings/main/main", FieldLoadUITextures);
#else
void FieldLoadUITextures(void) {
    u8* pBase;
    s16* pX;
    s16* pHeight;
    s32* pEntry;
    s32 offset;
    int i;

    if (g_GameUITextureFileStaged == 0) {
        g_GameUITextureFileBuffer = HeapAlloc(ArchiveDecodeAlignedSize(0xA7), 1);
        HeapPinBlock(g_GameUITextureFileBuffer);
        ArchiveReadFileToBuffer(0xA7, g_GameUITextureFileBuffer, 0, 0x80);
        ArchiveCdDataSync(0);
    }
    i = 0;
    pBase = (u8*)D_800ADC44;
    pHeight = (s16*)pBase + 5;
    pX = (s16*)pBase;
    HeapUnpinBlock(g_GameUITextureFileBuffer);
    g_GameUITextureFileStaged = 0;
    D_800C2692 = 0;
    D_800C2690 = 0;
    D_800C38FE = 0;
    D_800C38FC = 0;
    ResolveArchiveEntryPointers(g_GameUITextureFileBuffer);
    offset = 0;
    pEntry = (s32*)((u8*)g_GameUITextureFileBuffer + 4);
    for (; i < 8; i++) {
        FieldLoadTIMWithClut((u_long*)pEntry[0], *pX, *(s16*)(pBase + offset + 2),
            *(s16*)(pBase + offset + 4), *(s16*)(pBase + offset + 6),
            *(s16*)(pBase + offset + 8), *pHeight);
        pX += 6;
        offset += 0xC;
        pHeight += 6;
        pEntry++;
        DrawSync(0);
    }
    D_800B004C.x = 0;
    D_800B004C.y = 0xFB;
    D_800B004C.w = 0x10;
    D_800B004C.h = 1;
    StoreImage(&D_800B004C, D_800AFC08);
    DrawSync(0);
    HeapFree(g_GameUITextureFileBuffer);
}
#endif















void FieldWaitForSceneMapFileLoad(void) {
    ArchiveCdDataSync(0);
    while (ArchiveLoadStagedFileIfChanged((g_GameSceneMapNum & 0xFFF) * 2, 0) != 0) {
    }
}

void FieldUpdateDeltaTime(void) {
    g_FrameDeltaTime = Vsync(1);
}

void FieldSetMatrix(s16* pOut, int x0, int x1, int x2, int x3, int x4, int x5, int x6, int x7, int x8) {
    pOut[0] = x0;
    pOut[1] = x1;
    pOut[2] = x2;
    pOut[3] = x3;
    pOut[4] = x4;
    pOut[5] = x5;
    pOut[6] = x6;
    pOut[7] = x7;
    pOut[8] = x8;
}

extern s32 g_FieldActorModelSlotDataBuffers[];
extern s32 g_FieldActorModelSlotSpriteBuffers[];
// The model slot table at g_FieldActorModelSlotArchiveBase: each slot's archive
// entry, followed by the slot count (g_FieldActorModelSlotCount)
typedef struct {
    /* 0x000 */ s16 entries[0x44];
    /* 0x088 */ s32 count;
} FieldModelSlotList;

extern FieldModelSlotList g_FieldModelSlotList __asm__("g_FieldActorModelSlotArchiveBase");

extern StreamDataQueueEntry D_800B2394[];
extern void* g_FieldArchiveQueueBuffer;
extern s32 g_FieldStreamDataSize;
extern s32 g_FieldSuppressStateChange;
extern void FieldWaitForArchiveSync(void);
extern void FieldMoveStoredImageToHeap(int nHeapType);
extern void ArchiveStartStreamQueue(StreamDataQueueEntry* pQueue, int arg1, int arg2);

// Starts the stream that reloads every model slot and the gear overlay
void func_80077884(void) {
    int i;
    int nStreamSize;
    void* pBuffer;

    if (g_FieldModelSlotList.count == 0) {
        return;
    }

    FieldWaitForArchiveSync();
    ArchiveSetIndex(ARCHIVE_DIR_FIELD, 0);
    FieldMoveStoredImageToHeap(0);

    nStreamSize = g_FieldStreamDataSize;
    if (g_FieldSuppressStateChange == 0) {
        g_FieldArchiveQueueBuffer = HeapAlloc((nStreamSize & 0xFFFFFF) + 0xFFE23FF8, 1);
    } else {
        g_FieldArchiveQueueBuffer = HeapAlloc(ArchiveDecodeAlignedSize(0x6B9), 1);
    }
    FieldMoveStoredImageToHeap(1);

    for (i = 0; i < g_FieldModelSlotList.count; i++) {
        D_800B2394[i * 2 + 1].archiveIndex = g_FieldModelSlotList.entries[i] + 0x6BB;
        pBuffer = HeapAlloc(ArchiveDecodeAlignedSize(g_FieldModelSlotList.entries[i] + 0x6BB), 1);
        g_FieldActorModelSlotSpriteBuffers[i] = (s32)pBuffer;
        D_800B2394[i * 2 + 1].pData = pBuffer;
    }

    for (i = 0; i < g_FieldModelSlotList.count; i++) {
        D_800B2394[i * 2].archiveIndex = g_FieldModelSlotList.entries[i] + 0x6BA;
        pBuffer = HeapAlloc(ArchiveDecodeAlignedSize(g_FieldModelSlotList.entries[i] + 0x6BA), 0);
        g_FieldActorModelSlotDataBuffers[i] = (s32)pBuffer;
        D_800B2394[i * 2].pData = pBuffer;
    }

    D_800B2394[i * 2].archiveIndex = 0x6B9;
    D_800B2394[i * 2].pData = g_FieldArchiveQueueBuffer;
    D_800B2394[i * 2 + 1].archiveIndex = 0;
    D_800B2394[i * 2 + 1].pData = NULL;

    FieldWaitForArchiveSync();
    ArchiveStartStreamQueue(D_800B2394, 0, 0);
}










extern s32* D_801E8644;
extern void* g_FieldActorModelPointers[];
extern u8 g_FieldBackgroundR;
extern u8 g_FieldBackgroundG;
extern u8 g_FieldBackgroundB;
extern s16 g_FieldGearObjectCapacity;

extern void FieldRenderSyncAndFlush(void);
extern void func_801E738C(s16 arg0);
extern void func_801E742C(s32 arg0, s32 arg1, s32 arg2, s32 arg3, s16 arg4, s32 arg5, s32 arg6,
                          s32 arg7, SVECTOR* pVector);

// The per-slot model working area at 0x800B21EC: an SVECTOR per slot, the
// animation ids the loader stores beside them, the motion steps handed to the
// gear renderer through D_801E8644, and the slot count word that ends it
// (g_FieldActorModelSlotCount).
typedef struct {
    /* 0x00 */ SVECTOR vectors[4];
    /* 0x20 */ s32 animationIds[4];
    /* 0x30 */ u8 unk30[0x20];
    /* 0x50 */ s32 motionSteps[10];
    /* 0x78 */ s32 slotCount;
} FieldActorModelSlots; // Size: 0x7C

extern FieldActorModelSlots g_FieldModelSlotScratch;
extern u8 g_FieldActorModelSpriteRow[];

// Loads each model slot's gear model from the buffers the stream filled
void func_80077AB4(void) {
    s32 i;
    SVECTOR* pVector;

    if (g_FieldModelSlotScratch.slotCount != 0) {
        FieldWaitForArchiveSync();
        FieldRenderSyncAndFlush();
        func_801E738C(g_FieldGearObjectCapacity);
        D_801E8644 = g_FieldModelSlotScratch.motionSteps;
        SetBackColor(g_FieldBackgroundR, g_FieldBackgroundG, g_FieldBackgroundB);
        for (i = 0; i < g_FieldModelSlotScratch.slotCount; i++) {
            pVector = &g_FieldModelSlotScratch.vectors[i];
            pVector->vx = 0;
            pVector->vy = 0;
            pVector->vz = 0;
            func_801E742C(i, 0, g_FieldActorModelSlotDataBuffers[i], g_FieldActorModelSlotSpriteBuffers[i],
                          (s16)(0x240 - (i + g_FieldActorModelSpriteRow[i]) * 0x40), 0x100, 0,
                          (s16)(i + 0xFC), pVector);
            HeapFree((void*)g_FieldActorModelSlotSpriteBuffers[i]);
            g_FieldModelSlotScratch.animationIds[i] = *(s16*)((u8*)g_FieldActorModelPointers[i] + 0x1C);
        }
        HeapChangeCurrentUser(8, NULL);
    }
}









void FieldLoadAndCreateObjectModels(void) {
    func_80077884();
    func_80077AB4();
}

extern void* g_PartyDataBuffers[];

void FieldPartyAllocateSkinDataBuffers(void) {
    HeapChangeCurrentUser(HEAP_USER_YOSI, NULL);
    g_PartyDataBuffers[0] = HeapAlloc(0x14000, 0);
    g_PartyDataBuffers[1] = HeapAlloc(0x14000, 0);
    g_PartyDataBuffers[2] = HeapAlloc(0x14000, 0);
    HeapPinBlock(g_PartyDataBuffers[0]);
    HeapPinBlock(g_PartyDataBuffers[1]);
    HeapPinBlock(g_PartyDataBuffers[2]);
}

void FieldPartyFreeSkinDataBuffers(void) {
    HeapUnpinBlock(g_PartyDataBuffers[0]);
    HeapUnpinBlock(g_PartyDataBuffers[1]);
    HeapUnpinBlock(g_PartyDataBuffers[2]);
    HeapFree(g_PartyDataBuffers[0]);
    HeapFree(g_PartyDataBuffers[1]);
    HeapFree(g_PartyDataBuffers[2]);
}

extern s32 D_800ADB9C;

// .rodata
// Sized to the 0xC bytes splat assigns this unit's rodata subsegment. The last byte
// (0x6B) sits past the string's terminator but is present in the original binary.
const char D_8006FB80[0xC] = { 'C', 'l', 'e', 'a', 'r', ' ', 'O', 'T', 'A', 'G', 0, 0x6B };

void FieldUpdateFrame(void) {
    D_800ADB9C = Vsync(1);
    FieldClearAndSwapOTag();
    FieldPollControllers();
    if (g_FieldSystemMode == SYSTEM_MODE_PC_HDD) {
        func_80281B00(D_8006FB80);
    }
    FieldScriptUpdateMemoryEachFrame();
}

// FieldMain-related predicate used by callers in misc6; returns -1 while the
// player actor's script flags have 0x800 set and the field is idle.
// 96.67% (permuter score 240): the early-return shape is right and the whole
// tail (gcc 2.7.2 gives the original's negu in $v0) matches; only the first
// two compares differ. The original allocates result=0 in $v0 at entry, the
// literal 1 in $v1 and the g_FieldWdsBankReloadPending load in $a0, and keeps $v0=0 live across
// the second bnez (whose delay slot is a nop, not the extra move v0,zero this
// body emits). That means local-alloc saw the result pseudo live over the load;
// gcc's sched2 only moves that move v0,zero down into the first bne delay slot.
// Not a preset problem: gcc 2.6.0 gives the identical 96.33 shape and
// 2.7.2-cdk 85.67.
// The dead 'new_var' assignment above is load-bearing: it shifts the load from
// $v1 to $v0 (96.33 -> 96.67); a second dead var does nothing more.
// 15th-16th attempts, same shape family, both worse: one merged
// return -(a == 1 && b == 0 && flags) scores 87.50% (the && forces the sltu into
// $a0 and leaves negu v0,a0, the coalescing wall), and if (a == 1 && b == 0)
// return -(...); return 0; scores 91.50% (extra j, the zero return lands after
// the compute block instead of being the branch target).
// Tried and all <= this (13 attempts): s32 result = 0; if (a && b) result =
// ...; return result; (96.00%, leaves negu a0,v0; move v0,a0), two separate
// return 0; early exits, nested ifs (91.50%, extra j), a flags local, a mode
// local, goto out with a result local (95.33%), (u32) and 1 != x operand
// forms, a helper function (44.30%), and a ?: return (91.50%, 128 bytes).
// Permuter: 3 min / 2076 iterations from this body, base 240 best 240 - the
// shape family is exhausted, the next idea has to materialise the 0 before the
// first compare without constant-folding it away.
// Round 450 re-measure: un-parked the body above, still 96.67% / 120 bytes (retail's size). 's32 result = 0; ... return result;' on the guard path is 96.33% (worse: the zero return lands in $v0 but the compute rematerialises), so the new_var body stays the best.
// Round 463 re-measured the if/else form (it IS retail's block shape: 'if (a != 1 || b != 0) result = 0; else result = ...; return result;' puts the 0 in the first bne delay slot exactly as retail does) but the guard's registers come out swapped: retail has the g_FieldWdsBankReloadPending load in $a0 and the constant 1 in $v1, this shape has the load in $v1 and the 1 in $v0 (96.33%, 120 bytes, 16 differing lines). 's32 mode = g_FieldWdsBankReloadPending;' as a statement above the test is byte-identical to it, and the 'result = 0; if (a == 1 && b == 0) return -(...); return result;' two-return form costs an extra j (91.50 / 128 bytes). So the guard's allocation is the whole residual, not the exit-block shape.
// Round 571: 's32 result = 0; if (bad) return result; return -(...);' keeps the tail exact but is
// also 96.33 (gcc folds 'return result' to 'return 0', so $v0 is free for the guard again), and the
// value=input/const=1 allocno order is fixed by which of the two is allocated first - it was never
// reversed by any source shape. Parked at the best measured body.
// 96.67%
// ROUND 620 re-measured 96.67% / 120 bytes / 30 insns (best; unchanged). Three untried shapes, none a new best:
// - single-exit 's32 result; result = 0; nested ifs; result = tern; return result;' with '? -1 : 0' = 96.00% / 120 bytes, 20 differing lines, BUT it is the only body that reproduces retail's DELAY SLOTS exactly ('move v0,zero' in the first bne slot and 'nop' in the second bnez slot, against this park's second 'move v0,zero'); its whole allocation is rotated one place (guards in v1/v0, result in a0 against retail's result v0, guards a0/v1) and the arm costs 'negu a0,v0 / move v0,a0'. Same body with '-(...)' instead of the ternary = 96.00% / 20 lines with the extra second move back.
// - the same with 'return <tern>' in the arm (direct return, so the tail lands in v0 exactly): 91.50% / 128 bytes / 32 insns, a second exit and its 'j'.
// So the source is a single-exit result local whose arm is a TERNARY, and the residual is that cc1 gives result the LAST of v0/v1/a0 instead of the first. For the next lane: the 6-register rotation question here is a caller-saved one, so the 'written into the else arm' direction of the levers.md entry 'a-flag-defaulted-before-an-ifelse-vs-set-in-both-arms' is the untested axis (the ternary park defaults before the if; putting 'result = 0' in an else arm is the other spelling).
// ROUND 629 redo: re-measured 96.67% / 120 bytes / 30 insns (retail's exact size and count).
// The residual is ONE register hand-out in the entry block: retail's two guard loads land in $a0 and $v1
// (the constant 1 in $v1, the default 0 held in $v0), ours in $v0 and $v0, so the 0 has to be
// re-materialised in the second bnez slot and that delay slot differs too ('move v0,zero' vs retail's 'nop').
// Read it as: retail's v0 is occupied across both guards by the zero, i.e. the guard loads saw v0 and v1 taken.
// Measured this round, all 120 bytes / 30 insns unless noted:
// - plain two-return 'if (a != 1 || b != 0) return 0; return -(...);' WITHOUT the dead new_var: 96.33%.
//   So the dead store above is worth +0.34% by changing pseudo numbering; it is load-bearing, not decoration.
// - single-exit 's32 result = 0; if (a == 1 && b == 0) result = -(...); return result;': 96.00%, and it is
//   the only body that reproduces retail's two delay slots exactly, at the price of 'negu a0,v0 / move v0,a0'
//   (result gets $a0, not $v0). These two bodies split retail's properties between them and neither has both.
// - the same shape with a USED predicate local ('failed = a != 1 || b != 0; if (failed) return 0;'):
//   86.00% / 132 bytes / 33 insns - gcc materialises the boolean and re-branches, dead end, do not retry.
// Why the hand-out cannot be steered: cc1 2.7.2 runs local-alloc (the entry block's short-lived loads and the
// 'li 1') before global-alloc (the cross-block result), so the guards always take v0/v1 first and the result
// pseudo is left with a0. Every source shape that keeps a single zero in v0 makes the guards take a0/v1 the
// other way round. Permuter: 2076 iterations from this body, base 240 best 240.
// ROUND 689 re-measured 96.67% / 120 bytes / 30 insns (best; retail's exact size and count). The body above
// is unchanged and still the best of ~17 shapes. NEW, and the whole residual in one sentence: retail is
// EXACTLY this file's single-exit-candidate register set with the default zero's pseudo moved from a0 to v0
// - nothing else changes. Measured maps (retail, then each body):
//   retail           load1=a0 const=v1 zero=v0 load2=v1 tail 'negu v0,v0'    (zero's slot: bne1 slot, bnez2 slot nop)
//   96.67 this body  load1=v0 const=v1 zero=v0 load2=v0 TWO zero copies
//   96.33 's32 result = 0; if (a == 1 && b == 0) result = -(...); return result;'
//                    load1=v0 const=v1 zero=a0 load2=v0 tail 'negu a0,v0 / move v0,a0' (kills the second copy)
//     + a dead new_var above the test: same map, only bne1's slot changes -> 96.33, 18 lines
//   96.00 the same result-local WITHOUT the dead new_var: load1=v1 const=v0 zero=a0 load2=v0, 20 lines
//   91.50 'if (good) result = -(...); else result = 0;' (tested this round, the untried axis from round 620):
//         128 bytes / 32 insns - it DOES put the zero in bne1's slot but each arm gets its own exit and its 'j'.
//   91.50 ternary '? -1 : 0' as a return
// So: retail's zero (the only one) lands in v0, i.e. its pseudo is allocated BEFORE block 0's load and the
// constant 1. Every source shape we can write hands the three caller-saved registers out with the zero LAST.
// try_flags -O3 on this unit does not even compile, so that axis is closed too. Permuter ran 2076 iterations
// from the 96.67 body (base 240 best 240). No shape is left that changes the allocno order, so this is parked
// as a blocker: a 3-register hand-out in a 30-insn function, second best is 0.34% away.
// ROUND 699 redo lane: un-parked and re-measured 96.67% / 120 bytes / 30 insns (best; retail's exact
// size and count - the round's brief said "0.34%", which was a stale reading, not a new body).
// Two untried shapes, neither a new best, both 120 bytes / 30 insns:
// - the if/else form WITH the dead new_var (round 620's untried axis combined): compiles BYTE-IDENTICALLY
//   to the two-return+dead-var body below (96.67%, same 14 differing lines), so the if/else write-up in the
//   round-463 note ("the 0 in the bne1 slot exactly, guards v1/v0") is really this same map: load1=v0,
//   const=v1, load2=v0, TWO zero copies. Nothing to choose between them.
// - the ternary arm ('? -1 : 0') WITH the dead new_var: 96.00%, 20 differing lines. Retail's two delay
//   slots come out exact ('move v1,zero' in the bne slot, 'nop' in the bnez slot) but the hand-out is
//   load1=v0, const=a0, zero=v1, load2=v0 and the tail costs 'negu v1,v0 / move v0,v1'.
// The invariant across every body measured in five rounds: load1 gets $v0 in ours and $a0 in retail, so
// retail's result pseudo is allocated BEFORE block 0's load. cc1 2.7.2's local-alloc runs first and cannot
// see a cross-block allocno's register, so the only way retail's zero can win $v0 is that its value is not
// an allocno at all in block 0 (a hard-reg-2 write, i.e. a `return 0`-shaped construct in that block),
// which the two-return bodies show cc1 will not merge into the predecessor (two zero copies, 96.33).
// Parked as a genuine blocker; second best is 0.34% away. The registered twin (FieldGetPlayerActorDirection,
// field/main/misc7) is only a 0.60 loose match, no body to port.
// ROUND 708 redo lane: un-parked and re-measured the 96.67 body (120 bytes / 30 insns = retail's exact size and count); it is still the best of the shapes measured this round. The residual is unchanged: retail allocates ONE zero (v0) across both guards (load1=a0, const=v1, load2=v1, tail negu v0,v0, first bne's delay slot 'move v0,zero', second 'nop'), ours folds 'result = 0' into the two exit paths (TWO zero copies, load1=v0, load2=v0). Measured this round, all 120 bytes / 30 insns, none a new best:
// - an empty 'do { } while (0);' between the dead new_var and the if: BYTE-IDENTICAL to the park (96.67, same 14 differing lines) - a barrier governs scheduling, and this residual is a register tie (levers.md h-the-barrier-does-not-move-a-load-that-carries-its-own-register-tie), so that lever is closed here.
// - nested 'if (a == 1) { if (b == 0) result = ...; }' with a result local: 96.00, 20 lines (result gets a0, tail 'negu a0,v0 / move v0,a0').
// - the same nested shape + the dead new_var: 96.33, 18 lines.
// - a guard block 'do { if (a != 1) break; if (b != 0) break; result = ...; } while (0); return result;': 96.00, 20 lines - the do/while note does NOT stop the constant 0 being propagated into the two break exits either.
// Presets screened on this body: gcc-2.6.0 96.67, gcc-2.7.2-cdk 86.00, -G0 96.67 - the preset axis is closed, not the source.
// The realistic spelling of this function ('if (a != 1) return 0; if (b != 0) return 0; return -(...);', no dead local) is 96.33; the park keeps the 96.67 dead-new_var body only because it is the higher number.
// ROUND 728 redo lane: un-parked, re-measured 96.67% / 120 bytes / 30 insns (retail's exact size and
// count); still the best of ~21 shapes over seven rounds. One new shape measured, not a new best:
// - two 'return result;' guards off an 's32 result = 0;' (never tried: the pseudo is READ on both exits,
//   not just written): 96.33%, 16 differing lines. gcc propagates the constant into both exits anyway
//   (two 'move v0,zero' delay-slot copies) and the hand-out becomes load1=v1, const=v0, load2=v0.
// The residual is unchanged and is a three-caller-saved hand-out: retail's ONE zero/result pseudo owns v0
// ACROSS both guards (its copy sits in the first bne's delay slot and the second bnez's is a nop), so
// retail's entry load takes a0 and load2 takes v1; every body we can write hands result a0 or splits the
// zero into two hard-reg-2 writes. Registered twin FieldGetPlayerActorDirection is only a 0.60 loose match.
// ROUND 769 redo lane: un-parked and re-measured 96.67% / 120 bytes / 30 insns (retail's exact size and
// count); still the best of ~23 shapes over eight rounds, so the note below stands unchanged. twin_for gave
// only the 0.60 loose FieldGetPlayerActorDirection (no body), m2c's draft ('s32 var_v0 = 0; if (a == 1 &&
// b == 0) var_v0 = -(...); return var_v0;') is the already-measured 96.00 single-exit shape. One body measured
// this round, not a new best: 's32 result = 0;' guards with 'return result;' in BOTH and the compute in a
// direct 'return -(...)' - 96.33, 16 lines, the zero reaching a0 as in every cross-block spelling.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/field/nonmatchings/main/main", func_80077E10);
#else
s32 func_80077E10(void) {
    int new_var;
    new_var = (g_FieldWdsBankReloadPending != 1) || (g_Unknown_800B2344 != 0);
    if (g_FieldWdsBankReloadPending != 1 || g_Unknown_800B2344 != 0) {
        return 0;
    }
    return -((g_FieldActors[g_PlayerActorIndex].pActorData->scriptFlags.flags & 0x800) != 0);
}
#endif






// ROUND 660 re-measured 96.67% / 120 bytes / 30 insns (park intact, retail's exact size and count).
// Three shapes measured, none a new best, all 120 bytes / 30 insns:
// - if/else with the default in the THEN arm ('if (a != 1 || b != 0) result = 0; else result = -(compute);'):
//   96.33, 16 differing lines. Its COMPUTE TAIL IS EXACT (negu v0,v0, no copy) because the else arm writes
//   result straight into v0 - the first body to get the tail right - but each exit path carries its own
//   'move v0,zero' (retail has one) and the guards take v1/v0.
// - single-exit 'result = 0; if (a == 1 && b == 0) result = -(compute); return result;': 96.00, 20 lines.
//   Reproduces retail's two delay slots, but result is handed $a0 (negu a0,v0 / move v0,a0).
// - two separate 'if (...) return 0;' guards then the direct return: 96.33, 16 lines (guards v1/v0, two
//   zero copies).
// Diagnosis for the next lane: retail's entry block is load a0 / const v1 / zero v0 HELD across both guards
// (its 'move v0,zero' is the first bne's delay slot and the second bnez slot is a nop), so the zero's pseudo
// is allocated BEFORE the const and the load. Every cross-block result spelling hands it $a0; every direct
// 'return 0' spelling duplicates the zero into both branch paths. The if/else body above already fixes the
// tail, so the entire residual is that three-pseudo hand-out.






// FieldMain's field-state globals; none of them have a home header yet.
extern s32 g_DebugTable;
extern s32 g_FieldWdsFileEntry;
extern s32 g_SoundWdsEntryFile3;
extern s32 g_GameWdsEntrySlot3;
extern s32 D_80062524;
extern s32 g_GamePartySkinsInitialized;
extern s32 g_GamePartyMemberSkins[3];
extern s32 g_FieldStagedFileSyncHold;
extern s32 g_FieldMapChangeRequestGate;
extern s32 g_FieldMapChangeGate;
extern s32 g_FieldGameStateChangeRequest;
extern s32 g_GameWdsBankHeaderReadPending;
extern s32 g_GameWdsStreamInProgress;
extern s32 g_FieldScratchpadOffset;
extern s32 g_FieldScriptDataStreamActive;
extern s32 g_FieldScreenImageStored;
extern s32 g_FieldStreamReadyFlag;
extern s32 D_800ADC04;
extern u16 g_NextMapId;
extern u16 g_NextMapFlags;
extern u16 g_NextMapRotationY;
extern u16 g_GamePendingWdsBankIndex;
extern s32 g_GameSceneMapNum;
extern s8 g_GameDiscChangeRequest;
extern s32 g_GameRequestedWdsBankIndex;
extern s32 g_GamePartyUsesGearSkins;
extern s32 g_FieldInitialWdsBankIndex;
extern u8 g_SoundEffectBankIndex;
extern u8 g_FieldWdsSoundEffectBankIndex;
extern s32 g_GameLoadedWdsBankIndex;
extern s32 g_GameReusePendingAudioManager;
extern s32 g_GameWdsBankLoadState;
extern s16 g_FieldPendingWdsBankIndex;
extern s32 g_FieldMapNumChanged;
extern s32 g_FieldPartyModelLoadState;
extern s32 g_FieldSpecialAnimLoadPending;
extern s32 g_FieldDisableCompassRender;
extern s32 g_FieldP2RenderToggle;
extern s32 g_FieldDisableGearRender;
extern u16 g_FieldButtonsPressedOnce;
extern u16 g_FieldP1ButtonsPressed;
extern u16 g_FieldP2ButtonsPressedOnce;
extern u8 g_FieldPauseDisabled;
extern s32 g_FieldRequestCode;
extern u8 g_FieldRandomEncounterFlag;
extern u16 g_FieldScriptShopIndex;
extern s8 g_ShopIndex;
extern s32 g_GameStagedFileTag;
extern HeapBlock* g_GameStagedFileBuffer;
extern s32 g_GameStagedFileSyncCount;
extern s32 g_FieldStreamSceneActive;
extern s32 g_FieldScreenSetupDone;
extern s32 g_SoundAudioManager;
extern s32 g_GamePartyQueuedSkinKind;
extern u8 g_FieldPlayerWalkmeshMaterial;
extern u8 g_FieldSceneLoaded;
extern s32 g_FieldPlayerInputEnabled;
extern s32 g_GameAudioManagerVolumeRestorePending;

extern void FieldUpdateDeltaTime(void);
extern void FieldRenderSyncAndFlush(void);
extern void FieldLoadSedsFile(s32 flags);
extern void FieldInitializeDefaultParticleBanks(s32 actorIndex);
extern void FieldLoadSceneAndRun(void);
extern void FieldRunScriptFadeEffect(void);
extern void FieldUnloadSceneAndFade(void);
extern void FieldFreeSedsFile(void);
extern void FieldScriptSyncMemoryWithGameState(void);
extern void FieldTextBoxFreeAll(void);
extern void FieldParticlesFreeAll(void);
extern void FieldResetActorSoundSlots(void);
extern void FieldUpdatePlayerWalkmeshMaterial(void);
extern void FieldRestoreScreenImage(void);
extern void FieldScriptUpdateMemoryEachFrame(void);
extern void FieldTickSkipCounter(void);
extern void FieldRunStreamedSequence(void);
extern void FieldAdvanceGameState(s32 state);
extern void FieldFree(void);
extern s32 FieldScriptMemoryWriteU16(s32 index, u16 value);
extern void FieldStartWdsBankLoad(s16 bankIndex, s32 arg1);
extern s32 func_80078BC8(void);
extern void func_802811EC(void);
extern void func_8007554C(void);
extern void func_800A3F4C(void);
extern void func_800799D4(void);
extern void func_800ABA98(void);
extern void func_800ACE90(void);
extern void ControllerResetState(void);
extern void GameCheckAndHandleSoftReset(void);
extern void SoundMuteAllSpuChannels(void);
extern void SoundEnableAllSpuChannels(void);
extern void GraphicsDrawPauseLetters(s16 x, s16 y);
extern void SoundSetAudioManagerVolumeWithFade(s32 audioManager, s32 volume, s32 frames);
// Called with two arguments in one place and with none in another, so the
// original compiled against a declaration with no prototype.
extern void SoundFreeLoadedWdsAndAudioManager();
extern s32 ArchiveDataSync(void);
extern s32 ControllerGetType(s32 port);
extern void FieldPollControllers(void);

void FieldMain(void) {
    // Never touched: retail's frame spends 8 bytes below the saves (0x10-0x17) on
    // a local that the optimiser emptied out, and only an addressable local buys them.
    u_long scratch[2];
    s32 voiceBankLoaded;
    s32 walkmeshUpdateStarted;
    s32 advanceState;

    if (g_DebugTable != -1) {
        g_FieldSystemMode = SYSTEM_MODE_PC_HDD;
    } else {
        g_FieldSystemMode = SYSTEM_MODE_CD_ROM;
    }
    FieldRenderSyncAndFlush();
    if (g_FieldSystemMode == SYSTEM_MODE_PC_HDD) {
        DrawSyncCallback(FieldUpdateDeltaTime);
    }
    g_FieldWdsFileEntry = g_SoundWdsEntryFile3;
    D_80062524 = g_GameWdsEntrySlot3;
    HeapChangeCurrentUser(HEAP_USER_YOSI, NULL);
    if (g_FieldSystemMode == SYSTEM_MODE_PC_HDD && g_FieldSuppressStateChange == 0) {
        ArchiveSetIndex(ARCHIVE_DIR_FIELD, 0);
        ArchiveReadFileToBuffer(0xAD, (void*)0x80280000, 0, 0x80);
        ArchiveCdDataSync(0);
        FieldRenderSyncAndFlush();
    }
    if (g_GamePartySkinsInitialized == 0) {
        g_GamePartyMemberSkins[2] = CHARACTER_ID_NONE;
        g_GamePartyMemberSkins[1] = CHARACTER_ID_NONE;
        g_GamePartyMemberSkins[0] = CHARACTER_ID_NONE;
    }
    FieldLoadSedsFile(0);
    walkmeshUpdateStarted = 0;
    FieldPartyAllocateSkinDataBuffers();
    g_FieldStagedFileSyncHold = -1;
    g_FieldEntryStateGate = -1;
    g_FieldMapChangeRequestGate = -1;
    g_FieldMapChangeGate = -1;
    g_FieldGameStateChangeRequest = -1;
    g_GameWdsBankHeaderReadPending = 0;
    g_GameWdsStreamInProgress = 0;
    g_FieldScratchpadOffset = 0;
    g_FieldScriptDataStreamActive = 0;
    g_FieldScreenImageStored = 0;
    g_FieldStreamReadyFlag = 0;
    D_800ADC04 = 2;
    if (g_FieldSystemMode == SYSTEM_MODE_PC_HDD) {
        func_802811EC();
    }
    FieldInitializeControllers();
    g_pGameState = &g_GameState;
    g_GameSceneMapNum = g_NextMapId;
    g_GameState.fieldScriptMemory[1] = g_NextMapFlags;
    g_GameState.fieldScriptMemory[4] = g_NextMapRotationY >> 9;
    if (g_FieldScreenSetupDone == 0) {
        g_GameDiscChangeRequest = 0;
        g_GameRequestedWdsBankIndex = 0xFF;
    } else {
        g_GameRequestedWdsBankIndex = g_GamePendingWdsBankIndex;
    }
    if (g_FieldSystemMode == SYSTEM_MODE_CD_ROM) {
        g_pGameState->fieldScriptMemory[0x28] = 1;
        FieldScriptMemoryWriteU16(0x50, 1);
    }
    FieldLoadUITextures();
    g_GamePartyUsesGearSkins = 0;
    GamePartySyncSkinData();
    GamePartySyncStreamedData();
    g_FieldStreamDataSize = HeapAlloc(4, 1);
    if (g_FieldSystemMode == SYSTEM_MODE_PC_HDD) {
        asm("break 0x400");
        FieldInitializeDefaultParticleBanks(g_PlayerActorIndex);
        g_FieldDefaultParticleBanks[0].unk0 = 1;
        g_FieldDefaultParticleBanks[0].max = 0x10;
    }
    voiceBankLoaded = 0;
    FieldLoadSceneAndRun();
    g_FieldSceneLoaded = 1;
    for (;;) {
        if (ControllerGetType(0) == 0) {
            advanceState = g_SpuChannelMask;
            SoundMuteAllSpuChannels();
            GraphicsDrawPauseLetters(0x88, (((g_FieldCurRenderContextIndex + 1) & 1) << 8) | 0x64);
            do {
                DrawSync(0);
                Vsync(2);
                FieldPollControllers();
                GameCheckAndHandleSoftReset();
            } while (ControllerGetType(0) == 0);
            SoundEnableAllSpuChannels();
            g_SpuChannelMask = advanceState;
        }
        if ((g_FieldButtonsPressedOnce & 0x800) && !(g_FieldP1ButtonsPressed & 0x40) &&
            g_FieldPauseDisabled == 0) {
            advanceState = g_SpuChannelMask;
            SoundMuteAllSpuChannels();
            GraphicsDrawPauseLetters(0x88, (((g_FieldCurRenderContextIndex + 1) & 1) << 8) | 0x64);
            do {
                DrawSync(0);
                Vsync(2);
                FieldPollControllers();
                GameCheckAndHandleSoftReset();
            } while (!(g_FieldButtonsPressedOnce & 0x800));
            SoundEnableAllSpuChannels();
            g_SpuChannelMask = advanceState;
        }
        if (g_FieldSystemMode == SYSTEM_MODE_CD_ROM) {
            FieldScriptMemoryWriteU16(0x50, 1);
        }
        GameCheckAndHandleSoftReset();
        FieldUpdateFrame();
        func_8007554C();
        FieldRunScriptFadeEffect();
        if (g_FieldCurRenderContextIndex == 1 && g_FieldMapChangeGate == 0 && func_80078BC8() == 0 &&
            func_80077E10() == 0) {
            if (g_GameStagedFileTag != -1) {
                HeapUnpinBlock(g_GameStagedFileBuffer);
                HeapFree(g_GameStagedFileBuffer);
            }
            if (!voiceBankLoaded) {
                voiceBankLoaded = 1;
                g_FieldInitialWdsBankIndex = g_GameRequestedWdsBankIndex;
            }
            FieldTextBoxFreeAll();
            if (g_FieldWdsBankReloadPending == 1) {
                g_SoundEffectBankIndex = g_FieldWdsSoundEffectBankIndex;
                g_FieldInitialWdsBankIndex = g_GameRequestedWdsBankIndex;
                if (g_GameLoadedWdsBankIndex != g_FieldPendingWdsBankIndex) {
                    if (g_GameLoadedWdsBankIndex != -1) {
                        g_GameReusePendingAudioManager = 1;
                    }
                    SoundFreeLoadedWdsAndAudioManager(g_FieldPendingWdsBankIndex, g_GameLoadedWdsBankIndex);
                    g_GameWdsBankLoadState = -1;
                    g_GameRequestedWdsBankIndex = g_FieldPendingWdsBankIndex;
                    FieldStartWdsBankLoad(g_FieldPendingWdsBankIndex, 1);
                }
                g_FieldWdsBankReloadPending = 0;
                g_GameAudioManagerVolumeRestorePending = 1;
            } else {
                if (g_FieldMapNumChanged == 0) {
                    g_GamePartySkinsInitialized += 1;
                    func_800A3F4C();
                }
                advanceState = 0;
                if (g_GameAudioManagerVolumeRestorePending == 1) {
                    SoundSetAudioManagerVolumeWithFade(g_SoundAudioManager, 0x7F, 0);
                }
                g_GameAudioManagerVolumeRestorePending = 0;
                break;
            }
        }
        if (g_FieldMapTransitionGate == 0 && g_GameWdsBankLoadState == 0 &&
            g_FieldPartyModelLoadState == 0xFF && g_FieldSpecialAnimLoadPending == 0 &&
            ArchiveLoadStagedFileIfChanged((g_GameSceneMapNum & 0xFFF) * 2, 0) == 0 &&
            ArchiveDataSync() == 0 && g_FieldEffects.fades[0].duration == 0) {
            g_FieldSceneLoaded = 0;
            FieldScriptSyncMemoryWithGameState();
            ArchiveCdDataSync(0);
            FieldUnloadSceneAndFade();
            ControllerResetState();
            g_FieldSceneLoaded = 1;
        }
        if (g_FieldCurRenderContextIndex == 1 && g_FieldEntryStateGate == 0 && func_80078BC8() == 0) {
            ArchiveCdDataSync(0);
            advanceState = 1;
            if (g_GameStagedFileTag != -1) {
                HeapUnpinBlock(g_GameStagedFileBuffer);
                HeapFree(g_GameStagedFileBuffer);
            }
            break;
        }
        if (g_FieldCurRenderContextIndex == 1 && g_FieldStagedFileSyncHold == 0 && func_80078BC8() == 0) {
            ArchiveCdDataSync(0);
            if (g_GameStagedFileTag != -1) {
                HeapUnpinBlock(g_GameStagedFileBuffer);
                HeapFree(g_GameStagedFileBuffer);
            }
            g_GameStagedFileSyncCount += 1;
            advanceState = 2;
            func_800A3F4C();
            break;
        }
        if (g_FieldCurRenderContextIndex == 1 && g_FieldGameStateChangeRequest == 0 &&
            func_80078BC8() == 0) {
            ArchiveCdDataSync(0);
            if (g_GameStagedFileTag != -1) {
                HeapUnpinBlock(g_GameStagedFileBuffer);
                HeapFree(g_GameStagedFileBuffer);
            }
            advanceState = 3;
            SoundFreeLoadedWdsAndAudioManager();
            break;
        }
        if (g_FieldSystemMode == SYSTEM_MODE_PC_HDD) {
            if (g_FieldP2ButtonsPressedOnce & 0x40) {
                g_FieldDisableCompassRender = (g_FieldDisableCompassRender + 1) & 1;
            }
            if (g_FieldP2ButtonsPressedOnce & 0x10) {
                g_FieldP2RenderToggle = (g_FieldP2RenderToggle + 1) & 1;
            }
            if (g_FieldP2ButtonsPressedOnce & 0x80) {
                g_FieldDisableGearRender = (g_FieldDisableGearRender + 1) & 1;
            }
            if ((g_FieldP1ButtonsPressed & 0x40) && (g_FieldButtonsPressedOnce & 0x100) &&
                g_FieldMapTransitionGate == -1 && g_GameWdsBankLoadState == 0 &&
                g_FieldScreenImageStored == 0) {
                g_GameSceneMapNum = 0;
                g_FieldMapTransitionGate = 0;
                FieldScriptMemoryWriteU16(2, 0);
            }
        }
        if (g_FieldGameStateChangeRequest == -1 && g_FieldMapChangeGate == -1 &&
            g_FieldEntryStateGate == -1 && func_80078BC8() == 0 && g_FieldMapTransitionGate == -1) {
            if (!(g_FieldP1ButtonsPressed & 3)) {
                walkmeshUpdateStarted = 0;
            }
            if ((g_FieldP1ButtonsPressed & 1) && g_FieldPlayerInputEnabled == 1 && (g_FieldP1ButtonsPressed & 2) &&
                walkmeshUpdateStarted == 0) {
                walkmeshUpdateStarted = 1;
                FieldUpdatePlayerWalkmeshMaterial();
                if (g_FieldRequestCode == 0xFF &&
                    !(g_FieldActors[g_PlayerActorIndex].pActorData->scriptFlags.flags & 0x1800) &&
                    g_FieldPlayerWalkmeshMaterial == 0) {
                    func_800ACE90();
                }
            }
            if ((g_FieldButtonsPressedOnce & 0x100) && g_FieldMapTransitionGate == -1 && g_FieldPlayerInputEnabled == 1) {
                func_800ABA98();
            }
            if (g_FieldStreamSceneActive != 0 && g_FieldCurRenderContextIndex == 1) {
                FieldRunStreamedSequence();
                g_FieldStreamSceneActive = 0;
            }
            if (g_FieldRequestCode != 0xFF && g_FieldCurRenderContextIndex == 0 &&
                !(g_FieldActors[g_PlayerActorIndex].pActorData->scriptFlags.flags & 0x1800)) {
                FieldTextBoxFreeAll();
                func_800799D4();
                g_FieldRequestCode = 0xFF;
            }
            if ((g_FieldButtonsPressedOnce & 0x10) && g_FieldRandomEncounterFlag == 0 &&
                g_FieldRequestCode == 0xFF && g_FieldPlayerInputEnabled == 1) {
                g_FieldRequestCode = 0x80;
                g_ShopIndex = g_FieldScriptShopIndex;
            }
        }
        FieldTickSkipCounter();
    }
    FieldUpdatePlayerWalkmeshMaterial();
    FieldRestoreScreenImage();
    FieldScriptUpdateMemoryEachFrame();
    FieldParticlesFreeAll();
    FieldResetActorSoundSlots();
    FieldTextBoxFreeAll();
    DrawSync(0);
    Vsync(0);
    FieldFree();
    FieldPartyFreeSkinDataBuffers();
    FieldFreeSedsFile();
    g_GamePartyQueuedSkinKind = 0;
    HeapFree((void*)g_FieldStreamDataSize);
    FieldAdvanceGameState(advanceState);
}
