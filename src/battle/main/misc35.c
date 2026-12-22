#include "common.h"
#include "psyq/libgte.h"
#include "system/memory.h"
#include "system/kernel.h"
#include "system/sound.h"
#include "psyq/libsn.h"
#include "field/actor.h"
#include "battle/actor.h"
#include "psyq/inline_c.h"

extern void SoundFreeWdsEntry(SoundWDSEntry *pWds);
extern void SoundRemoveSedsEntry(void *pSoundFile);
extern SoundWDSEntry *g_BattleWdsEntry;
extern SoundWDSEntry *SoundLoadWdsFile(SoundWDSEntry *pWdsFile, s32 arg1);
extern void SoundAddSedsEntry(SoundFile *pSoundFile);
extern s16 SoundGetPendingSpuCommandType(s32 arg0);
extern void SpriteSetupAnimPackage(SpriteAnimPackage *pAnimPackage, SpriteAnimPackageFileHeader *pAnimPackageFile,
                                   SVEC2 tex, SVEC2 clut, u32 field_0x3C_1);
extern SpriteAnimPackage g_SpriteAnimPackageDirs6;
extern u8 g_BattleSoundArchiveLoaded;
extern u8 g_BattleActorArchiveReady;
// Prototyped on purpose: an implicit memcpy declaration makes cdk cc1 emit the
// memcpy-to-bcopy builtin (swapped arguments, `jal bcopy`), and retail calls memcpy.
extern void *memcpy(void *pDst, void *pSrc, u_int size);

// A packed battle archive buffer: the word at 0 counts the three header words that
// follow it plus one offset word per chunk, so a directory walk runs count - 3
// times over the offsets at 0x10. Each offset is relative to the buffer start and
// the chunk it points at begins with a signature word saying what the chunk holds.
typedef struct {
    /* 0x00 */ s32 dirWordCount;
    /* 0x04 */ u8 unk4[0xC];
    /* 0x10 */ s32 chunkOffsets[1];
} SoundArchiveBuffer;

void BattleCalcLookAtRotation(SVECTOR *pFrom, SVECTOR *pTo, u16 *pRot) {
    MATRIX mtx; // unused: reproduces retail's 0x20-byte stack slot
    VECTOR diff;
    VECTOR sq;
    s32 len;

    diff.vx = pFrom->vx - pTo->vx;
    diff.vy = pFrom->vy - pTo->vy;
    diff.vz = pFrom->vz - pTo->vz;
    Square0(&diff, &sq);
    len = SquareRoot0(sq.vx + sq.vz);
    pRot[1] = ratan2(diff.vz, diff.vx);
    pRot[2] = ratan2(diff.vy, len);
    pRot[0] = 0;
}
typedef void (*BattleVectorCallback)(VECTOR *pFrom, VECTOR *pTo);

extern void BattleAverageRotatedVectors(s32 group, s32 angle, SVECTOR *pPos, VECTOR *pOut);
extern s32 D_800D2FCC;

// Emits the trail segments for a direction-transform task: for each of the five
// rotation groups it averages the four source positions under the group's eight
// rotation matrices and hands the result to pCallback together with the previous
// one. partCount below 5 pads the source array up to five entries first.
void BattleEmitTrailSegments(s32 partCount, SVECTOR *pVectors, BattleVectorCallback pCallback) {
    VECTOR vecA;
    VECTOR vecB;
    SVECTOR vecC; // unused: reproduces retail's 0x60 frame
    s32 i;
    s32 n;

    D_800D2FCC = 0;
    if (partCount < 5) {
        if (partCount < 3) {
            if (partCount < 2) {
                return;
            }
            vecA.vx = pVectors[0].vx;
            vecA.vy = pVectors[0].vy;
            vecA.vz = pVectors[0].vz;
            vecB.vx = pVectors[1].vx;
            vecB.vy = pVectors[1].vy;
            vecB.vz = pVectors[1].vz;
            pCallback(&vecA, &vecB);
            return;
        }
        switch (partCount) {
        case 3:
            pVectors[3].vx = pVectors[2].vx;
            pVectors[3].vy = pVectors[2].vy;
            pVectors[3].vz = pVectors[2].vz;
            pVectors[4].vx = pVectors[2].vx;
            pVectors[4].vy = pVectors[2].vy;
            pVectors[4].vz = pVectors[2].vz;
            break;
        case 4:
            pVectors[4].vx = pVectors[3].vx;
            pVectors[4].vy = pVectors[3].vy;
            pVectors[4].vz = pVectors[3].vz;
            break;
        }
        partCount = 5;
    }
    BattleAverageRotatedVectors(0, 0, pVectors, &vecA);
    n = 0;
    for (i = 1; i != 8; i++) {
        if (i & 1) {
            BattleAverageRotatedVectors(0, i, &pVectors[n], &vecB);
            pCallback(&vecA, &vecB);
        } else {
            BattleAverageRotatedVectors(0, i, &pVectors[n], &vecA);
            pCallback(&vecB, &vecA);
        }
    }
    if (partCount >= 6) {
        n = 1;
        BattleAverageRotatedVectors(1, 0, &pVectors[n], &vecA);
        pCallback(&vecB, &vecA);
        for (i = 1; i != 8; i++) {
            if (i & 1) {
                BattleAverageRotatedVectors(1, i, &pVectors[n], &vecB);
                pCallback(&vecA, &vecB);
            } else {
                BattleAverageRotatedVectors(1, i, &pVectors[n], &vecA);
                pCallback(&vecB, &vecA);
            }
        }
    }
    for (n = 2; n < partCount - 5; n++) {
        BattleAverageRotatedVectors(2, 0, &pVectors[n], &vecA);
        pCallback(&vecB, &vecA);
        for (i = 1; i != 8; i++) {
            if (i & 1) {
                BattleAverageRotatedVectors(2, i, &pVectors[n], &vecB);
                pCallback(&vecA, &vecB);
            } else {
                BattleAverageRotatedVectors(2, i, &pVectors[n], &vecA);
                pCallback(&vecB, &vecA);
            }
        }
    }
    if (partCount >= 7) {
        n = partCount - 5;
        BattleAverageRotatedVectors(3, 0, &pVectors[n], &vecA);
        pCallback(&vecB, &vecA);
        for (i = 1; i != 8; i++) {
            if (i & 1) {
                BattleAverageRotatedVectors(3, i, &pVectors[n], &vecB);
                pCallback(&vecA, &vecB);
            } else {
                BattleAverageRotatedVectors(3, i, &pVectors[n], &vecA);
                pCallback(&vecB, &vecA);
            }
        }
    }
    n = partCount - 4;
    BattleAverageRotatedVectors(4, 0, &pVectors[n], &vecA);
    pCallback(&vecB, &vecA);
    for (i = 1; i != 8; i++) {
        if (i & 1) {
            BattleAverageRotatedVectors(4, i, &pVectors[n], &vecB);
            pCallback(&vecA, &vecB);
        } else {
            BattleAverageRotatedVectors(4, i, &pVectors[n], &vecA);
            pCallback(&vecB, &vecA);
        }
    }
    if (partCount >= 5) {
        vecA.vx = pVectors[partCount - 1].vx;
        vecA.vy = pVectors[partCount - 1].vy;
        vecA.vz = pVectors[partCount - 1].vz;
        pCallback(&vecB, &vecA);
    }
}
// One 16-byte row of the per-group direction matrix table: the four IR0 factors a
// rotation group applies to its four source vectors in turn.
typedef struct {
    /* 0x0 */ s32 unk0;
    /* 0x4 */ s32 unk4;
    /* 0x8 */ s32 unk8;
    /* 0xC */ s32 unkC;
} BattleDirectionMatrixRow; // Size: 0x10

extern BattleDirectionMatrixRow *g_BattleDirectionMatrix;

// Rotates one direction group's four source vectors, sums them into pOut and
// quarters the sum - the average a trail segment is built from. Group numbers
// eight matrix rows each, index picks the row inside the group.
void BattleAverageRotatedVectors(s32 group, s32 index, SVECTOR *pPos, VECTOR *pOut) {
    s32 vec[3];

    gte_lddp(g_BattleDirectionMatrix[group * 8 + index].unk0);
    vec[0] = pPos[0].vx;
    vec[1] = pPos[0].vy;
    vec[2] = pPos[0].vz;
    gte_ldlvl(vec);
    gte_gpf12();
    gte_stlvl((s32 *)pOut);

    gte_lddp(g_BattleDirectionMatrix[group * 8 + index].unk4);
    vec[0] = pPos[1].vx;
    vec[1] = pPos[1].vy;
    vec[2] = pPos[1].vz;
    gte_ldlvl(vec);
    gte_gpf12();
    gte_stlvl(vec);
    pOut->vx += vec[0];
    pOut->vy += vec[1];
    pOut->vz += vec[2];

    gte_lddp(g_BattleDirectionMatrix[group * 8 + index].unk8);
    vec[0] = pPos[2].vx;
    vec[1] = pPos[2].vy;
    vec[2] = pPos[2].vz;
    gte_ldlvl(vec);
    gte_gpf12();
    gte_stlvl(vec);
    pOut->vx += vec[0];
    pOut->vy += vec[1];
    pOut->vz += vec[2];

    gte_lddp(g_BattleDirectionMatrix[group * 8 + index].unkC);
    vec[0] = pPos[3].vx;
    vec[1] = pPos[3].vy;
    vec[2] = pPos[3].vz;
    gte_ldlvl(vec);
    gte_gpf12();
    gte_stlvl(vec);
    pOut->vx += vec[0];
    pOut->vy += vec[1];
    pOut->vz += vec[2];
    pOut->vx >>= 2;
    pOut->vy >>= 2;
    pOut->vz >>= 2;
}

void BattleFreeWdsEntry(void) {
    if (g_BattleWdsEntry != 0) {
        SoundFreeWdsEntry(g_BattleWdsEntry);
    }
    g_BattleWdsEntry = 0;
}

// 94.06% (392 bytes / 98 insns against retail's 404 / 101): the wait loop, its debug break,
// the switch, the frame and 8 of retail's 9 saved registers are exact; the whole residual is
// one hoisted invariant and one register count.
// THE 'break 0x400' DOES HAVE A C SPELLING: pollhost() (psyq/libsn.h: asm("break 1024"); controller_b.c
// ControllerUpdate and field/scripts/virtual_machine.c both ship it at 100%). Round 274's park
// claimed it had none, so the loop was parked with an empty if - with the statement in, the
// beq into the loop head, the break and the j back edge all match retail.
// THE LEFT OVER 3 INSTRUCTIONS = ONE HOISTED CONSTANT: retail hoists lui $s7,%hi(g_BattleWdsEntry)
// into the OUTER loop preheader and stores through it (sw $v0,%lo(...)($s7)), keeps -1 in $s6 and
// carries a DEAD lui $s5,0xFFFF0000 (saved and restored, never read); our compile hoists the
// INNER loop's lui %hi(g_DebugTable) into $s6 instead, so s6/s5 swap, the WDS store re-forms its
// %hi inline (2 insns where retail has 1) and we save 8 registers where retail saves 9
// (+2 save/restore, +1 dead lui, +1 in-loop debug lui, -1 in-loop WDS lui = the 12 bytes).
// So both invariant %hi halves are candidates to ONE of which gcse/loop.c moves, and retail moved
// the outer-loop one. Retail's dead 0xFFFF0000 (li -0x10000 / & 0xFFFF0000, the constant that
// pairs with a << 16) says its source had ONE MORE invariant constant than this body produces,
// and that extra movable is what tipped the choice; nothing in the emitted code shows where it
// came from.
// MEASURED ON THIS BODY: *(volatile s32 *)&g_DebugTable for the read - identical (the %hi half is
// hoisted whether or not the load is volatile); while ((SoundGetPendingSpuCommandType(0) << 16) != 0)
// - identical (the sll is already there). Prior rounds, not repeated: a second reference to
// g_BattleWdsEntry inside the loop 93.76/408 (both %hi hoisted, so retail's second ref must have
// been cse'd away), pointer-to-global local 400, local copy of the load result 392, do/while 384,
// 2.6.0 87.90, plain 2.7.2 87.95, -O3 91.39, if/else or continue guard 94.06. cc1 -dL on the
// sibling func_800C11CC showed a single-use invariant %hi has savings 0, which is why no spelling
// of this body moves it. All logs are 392 bytes: the body is honest (no UB park), it just cannot
// be linked.
//  94.34% (400 bytes / 100 insns against retail's 404 / 101): the SAVED SET is now
//  retail's (9 saves, s0-s7 + ra), the wait loop, its break and the switch are exact, and
//  the WDS store has retail's shape (sw %lo(g_BattleWdsEntry)(s7), not an inline %hi).
//  THE FRAME IS STILL 8 BYTES LARGE (round 496): this body's .frame is $sp,88 with the saves
//  at 0x30, retail's is $sp,80 with them at 0x28, so retail's args+vars = 0x28 and ours = 0x30
//  with nothing in either body touching 0x28..0x2F. The 8 bytes are the STRUCT-ARGUMENT TEMP
//  of the two SVEC2 arguments: cc1_probe.sh shows two SVEC2 locals alone at vars= 16 but the
//  same two passed by value at vars= 24/args= 24 in every spelling tried. Passing them packed
//  (u32 tex.x | tex.y << 16) instead yields retail's exact frame, 80 / vars= 16 / 9 regs, but
//  gcc then folds the field loads it had just stored (380 bytes, 95 insns, 83.05%) - the frame
//  and retail's lhu round-trip are mutually exclusive here. See lever
//  j-two-4-byte-struct-arguments-cost-8-phantom-vars-bytes.
//  THE REMAINING RESIDUAL IS TWO hoisting decisions in the preheader:
//  1. retail's preheader holds only lui s7,%hi(g_BattleWdsEntry) and the store's offset is
//     %lo; the pointer-to-global local here makes gcc materialise the FULL address
//     (lui v0,%hi + addiu s7,v0,%lo, 1 instruction more than retail).
//  2. retail carries a DEAD lui s5,0xFFFF0000 there (saved and restored, never read); the
//     direct g_BattleWdsEntry spelling (94.06% / 392) has neither the dead constant nor the
//     %hi hoist, it re-forms %hi inline per iteration.
//  So retail's source had an invariant constant gcc hoisted and then deleted. MEASURED THIS
//  ROUND, do not repeat: spelling the wait test as ((SoundGetPendingSpuCommandType(0) << 16)
//  & 0xFFFF0000) != 0 DOES make gcc hoist lui 0xffff into a saved register, but cc1 2.7.2-cdk
//  does NOT fold the redundant and (it stays 'and v0,v0,s3'), so the constant is read after
//  all and that body scores 91.55 / 400 - and the extra invariant displaces the -1 hoist into
//  the wds arm (li s0,-1 per iteration). So the fold retail's compile made happens after
//  loop.c hoisted the constant, and no spelling of this loop test reaches it; the items the
//  note above already lists stay measured dead.
// 94.34% (400 bytes / 100 insns against retail's 404 / 101): the switch, the wait loop with its break, the WDS store shape and 9 saves are exact; the residual is the preheader's invariant choice PLUS an 8-byte frame the struct arguments cost.
// ROUND r583-b35 (redo lane): re-measured this body at 94.34% / 400 / 100 - the note above is
// current. THE FRAME HALF IS NOW CLOSED BY MEASUREMENT AND IT IS A COMPILER RESIDUAL, NOT A
// SPELLING. Spelling the same four field stores into one `SVEC2 sv[2]` local and passing sv[0],
// sv[1] measures 94.50% / 400 / 100 with retail's EXACT frame (`$sp,80`, args= 24, vars= 16, the
// 9 saves at 0x28) and its prologue/epilogue - so the 8 bytes of THIS body are precisely the
// two-struct argument temp, and nothing else is missing from the frame. Two struct LOCALS passed
// as two struct ARGUMENTS report `vars= 24` under cdk, 2.7.2 AND 2.6.0 (cc1_probe.sh), while
// vars= 16 needs the two values to be elements of one object, which puts the second struct on
// 0x1C/0x1E instead of retail's 0x20/0x22 (4 sh/lhu operands off, 39 differing lines against this
// body's 71). Two separate 8-byte slots with no temp is therefore not reachable from source under
// any compiler in the tree: retail's build allocated no argument temp. Also measured on the exact
// frame this round: the direct `g_BattleWdsEntry = SoundLoadWdsFile(...)` spelling is 94.02% / 392
// / 98 (frame 0x48, 8 saves, BOTH %hi re-formed in the loop), so the pointer-to-global local stays.
// What that leaves as the whole residual of this body is the preheader invariant choice - retail
// hoists lui %hi(g_BattleWdsEntry) and stores through %lo, this body forms the full address
// (2 insns) and hoists %hi(g_DebugTable) instead - which is the 1-instruction / 4-byte deficit and
// the one extra saved register, unchanged by the frame fix.
// ROUND r629-b35: re-measured both spellings of the two struct arguments, and the frame and the call operands cannot be had together (lever j-two-4-byte-struct-arguments-cost-8-phantom-vars-bytes).
// - the parked body, SVEC2 sv[2] passed as sv[0]/sv[1]: 94.50% / 400 bytes / 100 insns (retail 404 / 101).
// It has retail's EXACT frame and prologue/epilogue ($sp,80, vars= 16, the 9 saves at 0x28), so the
// whole residual there is the preheader below plus 4 operands: sv[1] lands on 0x1C/0x1E where retail
// has 0x20/0x22 (39 differing lines).
// - two separate locals, SVEC2 tex; SVEC2 clut; DECLARED FIRST (above the pointer locals): 94.34% /
// 400 / 100. The declaration order is what puts the slots on retail's 0x18/0x1A + 0x20/0x22 and makes
// the entire default arm exact, but the 8 phantom argument-temp bytes keep vars= 24 and the frame at
// $sp,88 (71 differing lines). Declared in the original order (pointers first) the same body puts the
// slots 4 apart (0x18/0x1C) and is 8 operands off instead of 4.
// - identical in both: the preheader residual is 1 instruction / 4 bytes plus one saved register.
// Retail hoists lui %hi(g_BattleWdsEntry) and stores through %lo(s7) with a DEAD lui s5,0xffff beside
// it; this body forms the full address in s7 (2 insns) and hoists %hi(g_DebugTable) into s6 instead,
// so retail materialises the debug load with lui+lw in the inner loop where we use the hoisted s6.
// Every source shape for that choice is already measured dead in the notes above.
// ROUND r661-b35: re-measured the parked body at 94.50% / 400 bytes / 100 insns (retail 404 / 101) - note above is current, the whole residual is the preheader invariant choice plus sv[1] landing on 0x1C/0x1E.
// THREE MORE SPELLINGS MEASURED THIS ROUND, all rejected, do not repeat:
// - 'SVEC2 sv[4]' passing sv[0] and sv[2] (8-byte stride = retail's 0x18/0x1A + 0x20/0x22 arm exactly, 0 differing
//   rows in the default arm): 94.34% / 400 / 100, but the frame is $sp,88 with the saves at 0x30 (retail $sp,80 /
//   0x28). Identical result to the two separate locals below, so the 8-strided arm and the phantom 8 bytes are
//   ONE trade: whenever the two 4-byte BLKmode arguments sit 8 apart cc1 also allocates them their own vars copy
//   (vars= 24) on top of the outgoing-arg homes. The 94.50 array body has no phantom only because sv[0]/sv[1] are
//   contiguous, i.e. it is the single 16-byte array object that is being passed, not two 8-aligned slots.
// - two separate locals 'SVEC2 tex; SVEC2 clut;' declared first, four field stores, direct pass: re-confirmed
//   94.34% / 400 / 100, frame $sp,88, default arm exact, 71 differing rows (the note's number was not stale).
// - compound literals at the call, 'SpriteSetupAnimPackage(..., (SVEC2){0x380, 0x100}, (SVEC2){0, 0x1F4}, 0)':
//   75.20% / 420 bytes / 105 insns, TEN saves (an $s8 appears) - much worse, rejected.
// WHY 404 IS A CEILING FOR THIS FUNCTION: retail's 101st instruction is the dead 'lui $s5,0xFFFF0000', an invariant
// that loop.c hoisted and then deleted nothing from - it is saved and restored and never read. It is also why retail
// could leave '%hi(g_DebugTable)' to be re-formed inline (lui+lw, 2 insns) while every 400-byte body here hoists that
// %hi into the freed pair, and why our g_BattleWdsEntry hoist is 'lui+addiu' (2 insns, the source has a pointer
// local) against retail's 1. Drop the pointer local and nothing hoists at all (94.02 / 392). So the 4-byte deficit
// IS the dead constant: no source shape in this body produces an invariant 0xFFFF0000, and without it the hoist
// ranking lands one register and one instruction elsewhere. Parked as a compiler residual.
// ROUND r688-b35: re-measured the parked body at 94.50% / 400 bytes / 100 insns (retail 404 / 101) - the note above is current.
// ONE MEASUREMENT THIS ROUND CLOSED THE DEAD-CONSTANT ROUTE: putting the mask on the LEFT,
// 'while ((0xFFFF0000 & (SoundGetPendingSpuCommandType(0) << 16)) != 0)', DOES make loop.c hoist lui 0xffff
// into a callee-saved register exactly as retail's dead s5 - but cc1 2.7.2-cdk, 2.6.0 and plain 2.7.2 all KEEP
// the 'and v0,v0,sN' (408 bytes / 102 insns, 91.76% under the unit preset, 88.93 / 88.83 under the other two).
// So retail's AND was folded away AFTER the constant was hoisted: the constant can be produced from source here,
// the fold cannot, and 101 insns stays out of reach. Parked as a compiler residual.
// ROUND r726-b35: re-measured the parked body at 94.50% / 400 bytes / 100 insns (retail 404 / 101) - the note above is current. TWO BARRIER PLACEMENTS MEASURED THIS ROUND (lever a-one-iteration-do-while-around-a-store-group-re-ranks-four-temps), both no new best: an empty do{}while(0) between the two global stores and the WDS store = 88.55% / 400 / 100 (it splits the wds arm's head and moves the debug %hi hand-out the wrong way), and one between the WDS store and the wait loop = 94.50% / 400 / 100 with the identical 39 rows (gcc drops it, so the wait loop's block structure is not the lever's target). The residual is the preheader invariant choice plus sv[1] landing on 0x1C/0x1E, both closed by measurement in the rounds above. Parked as a compiler residual.
// ROUND r746-b35: re-measured the parked body at 94.50% / 400 bytes / 100 insns (retail 404 / 101) - the note above is current.
// THE PARK NOTES ABOVE ONLY RECORDED THE LEFT-HAND MASK FORM; the right-hand one, 'while (((SoundGetPendingSpuCommandType(0) << 16)
// & 0xFFFF0000) != 0)', is the round-483 lever entry (91.55% / 400 on the 94.06 body) and was re-measured here on THIS 94.50 array
// body: 91.76% / 408 bytes / 102 insns, frame 0x48, s5/s4/s3 all re-ranked - the same result as the left form, loop.c hoisting
// lui 0xffff into a saved register and cc1 keeping 'and v0,v0,s3'. combine folds the redundant and under no compiler in the tree,
// so the dead 0xFFFF0000 route is closed from both sides - do not repeat.
// The residual is unchanged: the preheader invariant choice (1 insn / 4 bytes plus one saved register) and sv[1]'s 4 sh/lhu operands.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc35", func_800C0FAC);
#else
SoundFile *func_800C0FAC(SoundArchiveBuffer *pBuffer) {
    SVEC2 sv[2];
    SoundFile *pSeds;
    SoundFile *pChunk;
    SoundWDSEntry **pWdsSlot;
    s32 *pEntry;
    s32 i;

    pSeds = NULL;
    pWdsSlot = &g_BattleWdsEntry;
    pEntry = (s32 *)pBuffer;
    i = pEntry[0] - 3;
    pEntry += 4;
    while (i > 0) {
        pChunk = (SoundFile *)(pEntry[0] + (s32)pBuffer);
        switch (pChunk->magic) {
        case FILE_SIGNATURE('s', 'e', 'd', 's'):
            pSeds = pChunk;
            SoundAddSedsEntry(pSeds);
            break;
        case FILE_SIGNATURE('w', 'd', 's', ' '):
            BattleFreeWdsEntry();
            g_BattleSoundArchiveLoaded = 0;
            g_BattleActorArchiveReady = 0;
            *pWdsSlot = SoundLoadWdsFile((SoundWDSEntry *)pChunk, 0);
            while ((SoundGetPendingSpuCommandType(0) << 16) != 0) {
                if (g_DebugTable != -1) {
                    pollhost();
                }
            }
            if (i == 1) {
                HeapInsertAlloc((HeapBlock *)pBuffer, pEntry[0]);
            }
            break;
        default:
            sv[0].x = 0x380;
            sv[0].y = 0x100;
            sv[1].x = 0;
            sv[1].y = 0x1F4;
            SpriteSetupAnimPackage(&g_SpriteAnimPackageDirs6, (SpriteAnimPackageFileHeader *)pChunk, sv[0], sv[1], 0);
            break;
        }
        i--;
        pEntry++;
    }
    return pSeds;
}
#endif













void BattleRemoveSedsEntries(s32 *pArg) {
    s32 *pEntry = pArg;
    s32 i = pEntry[0] - 3;

    pEntry += 4;
    for (; i > 0; i--) {
        s32 *pChunk = (s32 *)(pEntry[0] + (s32)pArg);

        if (*pChunk == 0x73646573) {
            SoundRemoveSedsEntry(pChunk);
        }
        pEntry++;
    }
}

extern u8 g_AnimScriptCommandLengths[]; // per-opcode instruction length, indexed by the opcode byte
extern u8 g_BattleStateWork[];
extern s32 g_BattleCommandRowIndex;
extern SpriteData *D_800C3E1C;
extern s16 g_BattleActorListCount;
extern s32 g_BattleActorList[];
extern u8 D_800C4928;
extern u8 g_BattleAnimScriptHalted;
extern s32 g_WorkListCurTimer;
extern SVECTOR g_BattleSlotVectors;
extern SVECTOR g_BattleSlotVectorsB;
extern SVEC D_800D30B0;
extern u16 D_800D30B8;
extern s16 D_80059454;
extern IVEC3 g_BattleAnimPositionGroupA;
extern IVEC3 g_BattleAnimPositionGroupB;

extern void SpriteAnimFrameListSetFrame(SpriteData *pSpriteData, s32 frame);
extern void SpriteSetFrameFromAnimIndex(SpriteData *pSpriteData);
extern void SpriteSetSVec(SVECTOR *pVector, s16 x, s16 y, s16 z);
extern void SpriteSetMoveSpeed(SpriteData *pSpriteData, s32 speed);
extern s32 SpriteComputeAngleFromPoints(s32 from, s32 to);
extern void SpriteSetDirection(SpriteData *pSpriteData, s16 direction);
extern void func_800223B0(SpriteData *pSpriteData, s16 direction);
extern void SpritePlayAnimation(SpriteData *pSpriteData, s32 animId);
extern void func_800B3F04(SpriteData *pSpriteData, s32 arg1, void *pValue);
extern s32 BattleGetActorFlag41(void);
extern void BattleStartScreenFade(s32 frames, s32 abr, u8 r, u8 g, u8 b);
extern void BattleCreateTimedScaleTask(SVECTOR *pTarget, s32 frames);
extern void func_80023538(SpriteData *pSpriteData, u8 *pScript);
extern void BattleCreateActorDistanceWaitTask(SpriteData *pSpriteData, s32 minDistance, void *pCallback);
extern void BattleActorUpdateFallMotion(SpriteData *pSpriteData);
extern void BattleActorComputeFallDirection(SpriteData *pSpriteData);
extern s32 ArchiveDataSync(void);
extern void BattleUpdateCommandRows(void);
extern s32 BattleFindTableEntryIndex(SpriteData *pSpriteData);
extern void BattleRemapActorModelId(SpriteData *pSpriteData);
extern void GfxQueueSpriteTileData(void *pData);
extern u8 *BattleGetFrame(u8 *pBase, s32 n);
extern s32 BattleGetPrimitiveBufferSize(void *pFrame);
extern void BattleModelScaleParts(void *pFrame, s32 shift);
extern void BattleExpandModelPrims(void *pFrame, u8 *pDst, s32 mode, u8 shadeTex);
extern void BattleQueueActorCommandPreservingSelection(s32 slot, u16 mask, s32 arg2);
extern void *AnimScriptResolveVariablePointer(SpriteData *pSpriteData, u8 *pIndex);
extern void AnimScriptStackPushU24(SpriteData *pSpriteData, s32 value);
extern s32 AnimScriptStackPopU24(SpriteData *pSpriteData);
extern u_char AnimScriptStackPopU8(SpriteData *pSpriteData);
extern void AnimScriptStackPushU8(SpriteData *pSpriteData, u8 value);
extern void func_8001FBE4(SpriteData *pSpriteData, s32 code, u8 *pArgs);

typedef void (*SpriteScriptCallback)(SpriteData *pSpriteData);


// What the animation id byte of the flag word means here: 0x3F asks for the
// default animation instead of the special one.
#define BATTLE_ANIM_ID_DEFAULT 0x3F
// Bits 28-29 of flags_0xA8 are the slot mode; 0x10000000 arms it.
#define BATTLE_ANIM_MODE_HIGH_MASK 0xCFFFFFFF
#define BATTLE_ANIM_MODE_HIGH_SET 0x10000000
// The two 6-bit frame counters it packs beside the mode: counter1 advances once per
// wait opcode and saturates at 0x3F, counter2 is stepped by the frame-step opcode.
#define BATTLE_ANIM_COUNTER1_MASK 0xF03FFFFF
#define BATTLE_ANIM_COUNTER1_SHIFT 22
#define BATTLE_ANIM_COUNTER2_MASK 0xFFFE07FF
#define BATTLE_ANIM_COUNTER2_SHIFT 11
#define BATTLE_ANIM_COUNTER_MASK 0x3F
// The 4-bit mode field of field_0x40 that picks which position group an angle
// opcode writes back to.
#define BATTLE_ANIM_GROUP_MASK 0xF
#define BATTLE_ANIM_GROUP_A 0xA
#define BATTLE_ANIM_GROUP_B 0xB
// The 12-bit speed field of flags_0xAC, and the 8-bit divisor a wait opcode scales
// its frame count by.
#define BATTLE_ANIM_SPEED_SHIFT 7
#define BATTLE_ANIM_SPEED_MASK 0xFFF
#define BATTLE_ANIM_SPEED_SCALE 256

// The jump displacement is the 16-bit word the opcode carries, sign-extended.
#define SCRIPT_JUMP_AT(p) ((s32)((s16)((p)[1] << 8) | (p)[0]))
// The block offsets the other opcodes carry are signed at the byte they come from.
#define SCRIPT_WORD_AT(p) (((s8 *)(p))[1] << 8 | (p)[0])
// The 24-bit block offset, signed from its top byte.
#define SCRIPT_U24_AT(p) (((s8)(p)[2] << 16) + ((p)[1] << 8) + (p)[0])
// The angle between two x/z points, as the direction opcodes hand it to
// SpriteSetDirection and func_800223B0.
#define SCRIPT_ANGLE(from, to) \
    SpriteComputeAngleFromPoints(((u16 *)(to))[1] << 16 | ((u16 *)(to))[0], \
                                 ((u16 *)(from))[1] << 16 | ((u16 *)(from))[0])



// 68.97% (3688 bytes against retail's 3708) with the loop rewritten as a
// goto pair (see the round-589 bullet at the end of this note): that removes the
// const-1 hoist and with it retail's preheader (bnez + nop) and its 8-register
// saved set. The 67.82% body it replaced was a plain `while`: frame 0x88 and
// every local slot exact: vec 0x18, mtx 0x20, out 0x40, pointA 0x50, pointB 0x58.
// The arm set is
// transcribed against the jump table's 124 case values and every call site
// matches. WHAT IS LEFT IS ONE THING: we save 9 registers (s0-s7 + ra), retail
// saves 8 (s0-s6 + ra), and the leftover is exactly the constant 1 that cse/loop
// keeps in $s7 (see below). pSpriteData is already in retail's $s2, code/frames
// are one register high, so the stream matches except for that pair.
//  - 0xF3: retail holds the COMBINED pointer pArgs + offset in one local and
//    passes it to all three BattleGetFrame calls (addu s4,v0,s1 then three
//    "addu a0,s4"); spelling pArgs + offset at each site keeps `offset` live
//    across those four calls instead. One pFrames local: 66.74 -> 67.13.
//  - 0xF8: retail reloads pSpriteData->pTargetEntitySprite per use (0x74($s2)
//    three times: the count word, case 7's argument, case 9's compare), so the
//    target's live range does not span the inner switch and cannot conflict with
//    `count`. The pTarget local in that arm cost the extra register: 67.13 ->
//    67.82. The other arms keep the local (0xE3 needs it, worth 0.5%).
//  - the surviving extra register is the constant 1: "li $s7,1" lands in the
//    loop head's beqz delay slot (retail has nop) and serves three sites - the
//    animScriptWaitTimer = 1 store in 0x97, the 1 << mask argument of
//    BattleQueueActorCommandPreservingSelection in 0xA4, and the (flags & 3) != 1
//    compare in 0xBE. Retail materialises each separately (addiu v0/a1/v1,zero,1).
//    Measured: writing all three as 2 keeps the sharing (the register just holds
//    2), removing any ONE use keeps it, and writing the 0xCFFFFFFF mask as a
//    literal instead of through the "mask" local is 66.27, so the mask local
//    stays. Breaking it needs one of the three to differ in RTL, and no honest
//    spelling of a constant does that.
//  - the frame: retail's saved set starts at 0x68 where ours starts at 0x60, i.e.
//    retail has 8 more bytes of locals than we do, so dropping to 8 saved
//    registers also owes an 8-byte dead local to keep the frame at 0x88.
//  - 0x9E: g_BattleStateWork + 0x8000 + 0xC58 folds to a %lo(+0x8C58) relocation;
//    assigning the base first and adding 0x8000 in a second statement
//    (pWork = (u8 *)g_BattleStateWork; pWork += 0x8000; *(u16 *)(pWork + 0xC58))
//    reproduces retail's lui/addiu + li 0x8000 + addu + lhu 0xC58.
//  - 0xBE: retail takes the == 1 arm (beq v0,v1) and stores curSpriteFrame in the
//    fall-through. Flipping our if/else to that polarity measured WORSE (65.54),
//    so the != 1 spelling and its arm order stay.
//  - 0x9D and 0x97 read the 16.16 position words: retail uses lh, our build lhu.
//    cc1_probe on a plain "s16 dst[0] = s->xWhole;" shows the same lhu, so this is
//    gcc narrowing a load that is only stored back again, not a type or header
//    bug. 0x9D also duplicates the three position stores in both branches of the
//    group test where ours shares one tail - that is 2 of the 8 bytes we are short.
//  - 0x9A: retail keeps &mtx in s0 across both the RotMatrix and ApplyMatrix calls
//    (addiu s0,sp,0x20 then two "addu ...s0"); ours re-forms sp+0x20 per call.
//  - curSpriteFrame is read unsigned: (u16)pSpriteData->curSpriteFrame gives
//    retail's lhu in both frame-step arms (misc31 uses the same cast).
//  - the SpriteAnimFrameListSetFrame +1/-1 call tails are cross-jumped as retail does
//    (j $L198 shared by the code<0x10 and code<0x30 arms) because both arms end
//    with frames = (code & 0xF) + 1; before the shared if (code < 0x40).
//  - the 0x9A/0x9C tails are ONE tail in source (goto animApplyRotation after each
//    RotMatrix), which is what retail has: it cross-jumps them at the RotMatrix
//    jal (0x9A jumps to 0x800C15A4, 0x9C falls in).
//  - a preset sweep over gcc 2.6.0 / 2.7.2 / 2.7.2-cdk x -O1..-O3 x -G4/-G8 x
//    -mcpu 3000/r8000 ranks the unit preset (cdk -O2 -G0) first at 66.74 (next
//    best 66.43). Permuter runs on the 66.74 and the 67.82 body (796 and 1016
//    iterations) found only wrong-code candidates: they delete the 0x81 arm's
//    second flags_0xA8 store, which retail has both of.
//  - round 435 RE-MEASURED the same body at 67.82% / 3700 bytes and read cc1's own
//    loop decision (`cc1 -dL`, dump in build/src/.../misc35.c.i.loop). Exactly ONE
//    movable in the whole function moves: "Insn 935: regno 399 (life 9),
//    move-insn savings 9 moved to 2336" against "Loop from 10 to 2321: 995 real
//    insns" - the constant 1, from THREE merged `set reg,const 1` loads (savings 3
//    each) whose uses are the 0x97 wait-timer store, the 0xA4 shift operand and the
//    0xBE compare. loop.c's test is threshold * savings * lifetime >= insn_count, so
//    the hoist clears it by 81 * threshold against 995, i.e. threshold >= 12.3 and
//    nothing else: no other movable in the function is even close. Two more
//    source-side negatives measured on this body: giving the 0xA4 shift its own
//    local (`bit = 1 << mode;` before the call, so its result is consumed
//    immediately) changes no byte and does not shorten `life`; and spelling the 0xBE
//    test as `(flags & 3) - 1 != 0`, which removes that const-1 load entirely, also
//    changes no byte and keeps the hoist. So the group's savings does not fall by
//    dropping a use. What the arms DO forbid is the other escape route: retail
//    materialises each of the function's const-1 uses separately (thirteen
//    `addiu ...,zero,0x1` sites in the stub's .s), so a body that makes one of the
//    three merged constants a different RTL constant would still leave twelve sites
//    diverging, and no spelling of a constant changes its mode. PARKED.
//  - round 461 un-parked and re-measured the same body: 67.82% / 3700 bytes / 925
//    insns against retail's 3708 / 927, and counted the constant-1 sites on both
//    sides to price the whole residual: retail materialises 13
//    ("addiu $x,$zero,0x1"), the compile 10 plus the one hoisted "li $s7,1" whose
//    only three uses are 0x97's wait-timer store (sh s7,0x9E($s2)), 0xA4's
//    "1 << ..." (sllv a1,s7,a1) and 0xBE's "(flags & 3) != 1" (beq v0,s7). So the
//    hoist IS the 2-instruction / 8-byte deficit and the 9th saved register at
//    once: breaking it pays the size, the saved set and (with retuned locals) the
//    frame. Nothing else in the diff is independent - it is the register cascade
//    the extra s7 causes. No new spelling was tried: the const-1 group was already
//    measured (one use written as 2, one use dropped, "bit = 1 << mode",
//    "(flags & 3) - 1"), and cc1 -dL names this as the only movable in the loop.
//    Ghidra agrees on the shape (size 0xe7c, frame 0x88, no return value, one
//    argument), so the prototype is not what costs the 8 bytes.
//  - redo lane (r554-b35) un-parked and re-measured the same body: 67.82% / 3700
//    bytes / 925 insns against retail's 3708 / 927. Two preset rows the round-435
//    grid never covered, both MEASURED: gcc-2.6.0 -O2 -G0 = 59.46 (that sweep had
//    2.6.0 only at -G4/-G8) and cdk -O3 -G0 = 67.82, i.e. identical to -O2, so the
//    unit preset is still the best row of the whole grid. Nothing new was tried on
//    the const-1 sites: rounds 435/461 closed the spellings, and no spelling of a
//    constant changes its mode.
//    WHOLE-STREAM STRUCTURE CHECK (new, so nobody re-derives it by hand): folding
//    register names and diffing all 1214 instruction lines of both objects leaves
//    257 non-equal blocks, and they are ONE cause. Retail's loop preheader is
//    'bnez $v0,.L800C201C' with a bare 'nop' in the delay slot - reorg had nothing
//    to fill - while ours holds 'li s7,1' there; s5 and s6 are swapped at every one
//    of their uses from the first arm on, and the frame follows (ours 9 saves at
//    0x60-0x80, retail's 8 at 0x68-0x84, both $sp,136). So there is no second,
//    independent residual to attack while the hoist stands: the 2 insns / 8 bytes
//    of .text and the whole register cascade are the same one instruction.
//    The only genuine per-arm shape rows left are schedule/statement order around
//    three arms (0x9A keeps &mtx in s0 across both matrix calls, retail takes the
//    extra 'lhu 0x9E' before the 0xA8 update, and the 0x9D arm's bnez/sb order),
//    and this unit runs with -fschedule-insns/-insns2 on, so source order cannot
//    produce them. PARKED.
//  - round 589 (THE GOTO BACK EDGE WORKS FOR THE HOIST, and that is why this body
//    is the parked one): replacing the `while` with `if (waitTimer) goto done;`
//    + label + body + `if (waitTimer) goto top;` (every `continue` becomes the
//    same goto) leaves no LOOP_BEG note, so loop.c has nothing to hoist and the
//    'li $s7,1' disappears: 67.82 -> 68.97 measured, and the preheader, the
//    branch-target delay slot and the saved set all become retail's (bnez+nop up
//    top, 8 saves s0-s6+ra). Cost: 925 -> 922 insns, 3700 -> 3688 bytes, i.e.
//    the loop's other strength reductions were NOT lost (nothing else moved out)
//    - the 3 lost instructions are retail's const-1 sites that we now no longer
//    materialise at all, and they are the last 12 bytes of the 20-byte deficit.
//    Remaining, all re-measured on this body:
//    - frame 0x80 vs retail's 0x88 and 3688 vs 3708 bytes: 8 of the 20 bytes are
//      retail's 8 UNUSED stack bytes at 0x60-0x67 (retail spends 0x10..0x67 on
//      vars - vec 0x18, mtx 0x20, out 0x40, pointA 0x50, pointB 0x58 and then
//      nothing at 0x60 - plus 0x20 of saves at 0x68-0x87; ours is args 0x18 +
//      vars 0x48 + saves, so args and every referenced slot already agree). A dead
//      local cannot be written in honest C, and no spelling of the referenced
//      locals moves that high-water mark.
//    - $s5/$s6 are swapped against retail from the first arm on (retail: code in
//      s5, frames in s6) and survive the goto rewrite unchanged; swapping the
//      declaration order of `code` and `frames` measured NO change at all
//      (68.97 both ways), so it is the allocator's own order.
//    - the wait-timer arm keeps `count` in a saved register (s0) where retail
//      keeps it in v0 and reuses it for the `bnez`; retail also does the
//      `and v1,a1,0xf03fffff` in the branch delay slot after the sh, i.e. it
//      shares the flags temp. With -fschedule-insns that is not statement order.
//    - 0xCB/0xCA: retail resolves pArgs+word into s0 and reads all its bytes
//      through it; ours reuses s1 (pArgs's own register). Same one-register
//      cascade.
//    Honest negative recorded: the goto rewrite pays +1.15% and fixes the two
//    structural rows the plain `while` could never fix, but it does not make the
//    body matchable by hand, and the permuter's wrong-code candidates on the
//    67.82 body (two runs, rounds 435/461) mean a third run on this body is not
//    the next lever either.
//  - r603-b35 redo lane: re-measured this body (68.97% / 3688 bytes / 922 insns
//    against retail's 3708 / 927) and CROSS-CHECKED it against m2c's own
//    instruction-order-faithful transcription of the whole stub
//    (m2c_draft.sh battle/main/misc35 func_800C11CC, 523 lines): m2c's switch has
//    the same 124 case values, the same frames/wait-timer block, the same
//    lh/lhu reads and the same tails, so the 5-instruction deficit is NOT a
//    missing statement - it is retail's three extra const-1 materialisations,
//    the 0x9D first-store-per-branch shape and our one extra move in 0xCA
//    (move a2,v0; move a1,a2 against retail's single move a1,v0), all of which
//    are scheduler/allocator rows. One NEW lever was measured on the exact body:
//    a `do { } while (0);` scheduling barrier between 0xE3's
//    flags_0xAC.bytes[3] store and the func_80023538 call (the row where retail
//    has that store in the jal delay slot and we hoist it three insns) scores
//    68.70% / 3688 / 920 - worse, so the barrier is not the lever here and the
//    body below stays the best one. PARKED.
//  - r638-b35 redo lane: 69.01% / 3688 bytes / 922 insns against retail's 3708 / 927, the best
//    measurement this function has had. ONE REAL DEFECT FOUND AND FIXED: this unit never
//    declared memcpy, so cdk cc1 applied its implicit-memcpy builtin (jal bcopy with the two
//    pointers swapped) where retail's object names jal memcpy - a row no C in the arm could
//    ever fix and a link-time mismatch. Adding the prototype at the top of the file, exactly
//    as battle/main/misc32.c does, restores the memcpy call shape; 68.97 -> 69.01 and 916 ->
//    910 differing lines. Still short by 5 instructions / 20 bytes and one 8-byte frame slot
//    (ours .frame $sp,128 vars=72, retail $sp,136), and the residual remains the whole-loop
//    optimisation-round-trip the notes above price out: retail materialises const 1 at 13
//    sites, our compile at 9 (one hoisted into s5), and the s5/s6 split of code/frames
//    follows from it. Nothing else measured this round: the arms' shapes, the goto back edge
//    and the pregheader are all exactly as the entries above describe. PARKED.
//  - r639-b35 redo lane: 69.03% / 3688 bytes / 922 insns against retail's 3708 / 927, 874 differing side-by-side lines (was 910 at 69.01). THE 8-BYTE FRAME SLOT IS SOLVABLE, contrary to the r589 note below: an UNUSED AGGREGATE LOCAL does get a stack slot from cdk cc1 - the idiom BattleCalcLookAtRotation in this file already relies on. Declaring 'SVECTOR pad;' after pointB allocates retail's unreferenced 0x60-0x67 hole and the ENTIRE PROLOGUE now matches retail byte for byte: addiu sp,sp,-136 with saves at 104..132 (was -128 / 96..124), frame 0x88, every referenced var slot unmoved. So the 4-instruction / 16-byte deficit that remains is NOT the frame. Measured and REVERTED as wrong code: re-reading the flags field for the head block's fixup test ('if ((flags_0xA8 >> 22) == 0)' in place of 'if (count == 0)') scores 69.38 / 3692 / 923, but retail's bnez tests the masked 6-bit count while flags >> 22 also carries the top nibble, so the fixup would fire where retail's cannot. What is left is the cascade the entries below price: the s5/s6 split of code/frames (16 rows), the head block's second 'lw 0xA8(s2)' (retail loads flags once and reuses that register for both the mask and the count shift, 2-3 rows), 0x9D's 'lh' against our 'lhu' (gcc may use the zero-extending load because only a 16-bit store consumes it), and 0xF3's 'lbu 0x3C(s2) >> 5' against our 'lw 0x3C(s2) >> 29' (retail reads that flag byte as a u8 there and as a word in 0xBE). PARKED at the best measurement.
//  - r641-b35 redo lane: 69.93% / 3684 bytes / 921 insns against retail's 3708 / 927, 869
//    differing side-by-side lines (was 69.03 / 3688 / 922 at r639). TWO POSITIVE FINDINGS, both
//    kept in the body below:
//    (a) THE HEAD BLOCK'S FLAG UPDATE READ THE FIELD THREE TIMES. Taking the field once into the
//        `flags` local, recomputing the counter from that local and storing the local back removes
//        retail's second `lw 0xA8(s2)` (retail masks the register it just computed, not a reload):
//        69.03 -> 69.36 / 3688 -> 3684. Equivalent code, not a value change: the counter field is 0
//        on that path, so masking either copy gives the same store.
//    (b) SPLITTING THE SHARED `count` PSEUDO PAID, and this is the first positive measurement of that
//        lever on this function: the head block's wait-timer counter moved to its own local `counter`
//        (the 0xA7 arm keeps `count`) is 69.36 -> 69.93 with 877 -> 869 differing lines. So retail's
//        source did NOT reuse one local across those two blocks.
//    Measured NEGATIVE, reverted: the same split applied to the 0xA7 arm's own count = 69.12 / 967
//    lines, so that arm keeps the shared `count`; a `do { } while (0);` barrier between the
//    wait-timer store and the flag update = 68.99 / 3688 / 922.
//    CENSUS OF THE RESIDUAL for the next lane (whole-instruction multiset, both objects): retail has
//    lh 22 / lhu 29 / lbu 43, ours lh 12 / lhu 37 / lbu 41. The nine extra lhu are the 16.16 position
//    halfword reads (0x9D x3, 0x674 x2, 0x6F4 x4). Retail loads them SIGNED from the struct and
//    ZERO-extends the same values when it reads them back off the stack (`lhu a0,0x50(sp)`), which our
//    C already reproduces (struct reads are s16 BattleFixed16Vector.xWhole, stack reads go through the
//    SCRIPT_ANGLE u16 macro), so that row is gcc's dead-sign-extension narrowing, not a type error in
//    our C; nothing was tried against it. Const-1 materialisations now count 13 on BOTH sides (the old
//    3-instruction const-1 deficit is closed), the frame is 0x88 and the prologue matches retail byte
//    for byte. What is left is the s5/s6 swap of code/frames from the first arm on, the head block's
//    store order (retail does sh 0x9E first and takes sw 0xA8 in the bnez delay slot, ours the
//    reverse), and the 24-byte / 6-instruction deficit that follows from those two. PARKED.
// r659-b35 redo lane: BEST 70.18% / 3692 bytes / 923 insns against retail's 3708 / 927, 851
// differing lines (was 69.93 / 3684 / 921 / 869 at r641). History is the block above; this round
// measured two things, one kept and one dead:
//  (a) KEPT - 0x9D copies the position in BOTH arms (g_BattleSlotVectors.vx/vy/vz and the
//      ...B copies, one statement per component) instead of picking a pBuffer and sharing one
//      tail. Retail really does duplicate the six loads/stores, so this is the source's own shape
//      and it is also the realistic form (it drops the ((s16 *)pBuffer)[n] casts): 69.93 ->
//      70.18, 3684 -> 3692 bytes, 921 -> 923 insns, 869 -> 851 differing lines. That arm is now
//      instruction-identical to retail except `lh` vs our `lhu` (6 rows) and the jtbl/rodata name.
//  (b) DEAD - the loop skeleton. Retail's tail is `j` back to the loop head with the wait-timer
//      test ONLY at the head; this body hand-writes the test a second time at the tail because it
//      is written as `goto animLoopScan`. Spelling it as `while (animScriptWaitTimer == 0) { ... }`
//      and as `for (;;) { if (animScriptWaitTimer != 0) break; ... }` are BYTE-IDENTICAL to each
//      other and both measure 68.31% / 3696 bytes / 924 insns with 895 differing lines: this cc1
//      ROTATES the loop (puts the duplicated test in the tail itself) AND hoists `li $s7,1` into
//      the preheader, which grows the frame to 144 and the saved set to 9 registers. So retail's
//      non-rotated shape is not reachable from a plain loop spelling under this preset, and the
//      goto body - whose tail test is the same two instructions without the rotation's extra
//      li/frame cost - stays.
//  What is left after this round, in the order it is worth attacking: the s5/s6 swap of
//  code/frames from the first arm on (retail code=$s5/frames=$s6, ours the reverse, which
//  contradicts the descending-ref-count hand-out: frames has ~8 refs to code's ~5, so retail's
//  map needs a different pseudo set), the 10 extra `lhu` rows (0x9D x3 here plus the 0x674/0x6F4
//  position reads - gcc narrows a load that is only stored back as 16 bits), and the 16-byte /
//  4-instruction deficit, which is no longer 0x9D's (that arm now matches) and is spread over the
//  `move a2,v0` before BattleStartScreenFade and the 0xE3/0xF3 arms' register order.
// r669-b35 redo lane: BEST 77.04% / 3692 bytes / 923 insns against retail's 3708 / 927, 823
// differing lines (was 70.18 / 3692 / 923 / 851 at r659). ONE FINDING, worth 7 points:
// THE INNER SWITCH'S CASE ORDER IS RETAIL'S SOURCE ORDER. jtbl_80070E04's targets show that
// retail's 0xF8 arm emits case 8 (D_800C4928 != 0) and case 9 (== D_800C3E1C) FIRST and case 0..7
// after them, so cc1 lays those two bodies out immediately after the `jr`; this file had them
// after case 7. Moving the two labels to the front of the switch (declaration/statement order, no
// statement changed): 70.18 -> 77.04, 851 -> 823 differing lines, byte and insn count unchanged.
// The same trick was NOT needed on the outer switch: the 124 jtbl_80070C14 targets, sorted by
// physical address, already map to this file's case order (0xE8, 0xCA, 0xCB, 0xE3, 0xFB,
// 0xC3/0xEC/0xF9, 0x9D, ..., 0x9F last).
// Re-measured, dead: swapping the declarations of `code` and `frames` does not move the s5/s6
// hand-out (the pseudo order, not the declaration order, decides it), so the 16-row s5/s6 swap of
// code/frames is still open.
// The residual (188 real differing instructions) is now dominated by register ties inside single
// arms, with every arm already holding retail's exact instruction multiset: 0xBE 31 rows (retail
// keeps the 16-bit opcode word in $a2 and frames in $s0; this compile uses $s0 for the word and
// $s5 for frames, and takes `andi a3,a2,0x1FF` in the `beq` slot where retail takes it in the
// `bgez` slot), the loop head 21 rows ($a1/$v0 vs $a1/$v1 for masked flags and the counter, and
// the `and` placed after the counter chain), 0xF8 18 rows (retail loads 0x74(s2) after the
// row-index multiply, this compile hoists it), 0xCA/0xCB 18 rows (retail gives `pArgs + word` its
// own register $s0 and keeps $s1; this compile coalesces onto $s1 because $s1 dies at the addu).
// Nothing here is a wrong statement, so the park carries the 77.04 body. PARKED.
// r678-b35 redo lane: BEST 87.47% / 3656 bytes / 914 insns against retail's 3708 / 927 (was
// 77.04 / 3692 / 923 at r669). FIVE MEASURED FINDINGS THIS ROUND, all in the body below:
//  (a) THE 0x80/0x81 RESET BLOCK IS SHARED IN RETAIL, and that was worth 8.5 points. Retail's 0x81
//      arm jumps BACK into the 0x80 arm's block (beq v1,63 -> .L800C1DC0, the mask's lui in the
//      branch delay slot) instead of carrying a second copy; this body had the block inlined in
//      both arms. A label at the 0x80 arm's first flags store plus `goto` from 0x81: 77.04 ->
//      85.54, 823 -> 788 differing lines, 923 -> 915 insns (the 8 dropped instructions are the
//      duplicated block). Same idiom as animApplyRotation/animDefaultReset elsewhere in the file.
//  (b) THE BACK EDGE IS A BARE `j` TO THE HEAD: retail tests the wait timer only at the head, so
//      the tail's `if (animScriptWaitTimer == 0) goto animLoopScan;` became a plain
//      `goto animLoopScan;` (the head test still guards the loop). 85.54 -> 85.49 on its own
//      (noise), but it is retail's shape: `lh v0,158(s2); bnez v0,done` up top and one `j`.
//  (c) THE F8 ROW INDEX VALUE IS NOT `count`: splitting it into `slot` keeps the predicate result
//      in `count`. 85.49 -> 85.63.
//  (d) 0xF3 TESTS THE OFFSET FORWARD: `if (offset != 0) { ...build... } else { two NULL stores }`
//      puts the non-zero path in the fall-through and the NULL block at the arm's end, which is
//      where retail has it (beqz v0,.L800C1B78 then .L800C1B78 last). 85.63 -> 87.18.
//  (e) 0xBE TAKES THE NEW FLAGS WORD INTO A LOCAL: retail computes the new flags_0xAC word in a0,
//      the new field_0x3C word in a1 and stores both at the end. Reading flags_0xAC back out of
//      the struct for the (>>3)^(>>2) xor forces the store early (store, sra, sra, reload).
//      `flags = (pSpriteData->flags_0xAC.flags & ~8) | ((count >> 6) & 8); ...flags_0xAC.flags =
//      flags;` and the xor off `flags`: 87.18 -> 87.47.
// MEASURED NEGATIVE, reverted: giving each pTarget arm its own block-scoped `SpriteData *pTarget`
// (four locals, one per arm, instead of one shared) = 85.64 / 912 insns, so the shared pseudo was
// NOT costing a register here; inlining the 0xF8 slot expression into the subscript instead of the
// `slot` local = byte-identical to (c); renaming the 0xBE/0xE4 count to a `word` local =
// byte-identical.
// WHAT IS LEFT, re-measured on this body (13 instructions / 52 bytes short of retail): the s5/s6
// swap of code/frames (retail code=$s5, frames=$s6, ours the reverse - still open), the 0xE3 arm's
// extra `move a0,s0` (pTargetEntitySprite is `void*` in include/field/actor.h, so the arm cannot
// pass the field expression directly; it needs a local and one shared local across five arms lands
// in s0), the 0x97 arm's `lh` vs our `lhu` position reads, and 0xCA/0xCB's `pArgs + word` register.
// The 0x80/0x81, 0x9D, 0xF3 and 0xBE arms now match retail's block layout. PARKED.
// r687-b35 redo lane: BEST 87.47% / 3656 bytes / 914 insns against retail's 3708 / 927 (unchanged
// from r678). ONE NEW MEASUREMENT, both bodies re-run this round:
//  (a) THE STORED FLAGS WORD'S OR WRITES INTO THE MASKED TEMP IN RETAIL. Retail's head block is
//      'lw v0,168(s2) / and a1,v0,a2 / srl v0,v0,0x16 ... / or a1,a1,a0 / sh v1,158(s2) / bnez v0 /
//      sw a1,168(s2)', i.e. the masked word is a pseudo of its own (a1) that the '|' updates in
//      place; this body keeps the raw load (a3) and lets the '|' write back into it. Splitting the
//      mask into its own local ('masked = flags & MASK; masked |= counter << 22; store masked;' and
//      the counter==0 fixup re-read from masked) DOES reproduce retail's and/or/sw tie exactly, but
//      it hoists the 'sw 168(s2)' out of the bnez delay slot (retail 'sh,v1,158(s2)' then 'bnez' then
//      'sw' in the slot; the split body is 'or / sw / addu / bnez / sh') and costs 0.32 objdiff
//      points: measured 87.15% / 3656 bytes / 914 insns with 762 differing lines against this body's
//      87.47 / 3656 / 914 / 778. Same instruction count and multiset either way; reverted to the
//      higher-percentage body (a later lane that judges by differing lines may prefer the split).
//      Placement of the mask statement (before the counter chain vs after the wait-timer add) is
//      byte-identical - the scheduler decides, as usual in this unit.
//  (b) WHOLE-INSTRUCTION CENSUS of the best body, retail vs ours: lh 22/11 - lhu 29/39 (the 11 lost
//      signed halfword loads are the 16.16 position reads - 0x9D x3, 0x97 x4 and the two 0xBE
//      reads - gcc shortens a load only stored back as 16 bits, so the struct's s16 type is right and
//      no spelling of the field fixes it), lb 11/10, lbu 43/41, lw 87/86, nop 65/62, addu 30/28,
//      sll 45/43, move 67/66, or 24/25, bne 5/6, beq 4/3, addiu 50/49 (927 vs 914 insns).
//  (c) The s5/s6 swap of code/frames is NOT a ref-count question: retail's code (s5) and this body's
//      code (s6) have the SAME use count (9 emitted uses: lbu, andi 0xff, andi 0xf x3, sltiu 64, and
//      the three tail uses 'move a1,sX' / 'addu v0,sX,v0' for g_AnimScriptCommandLengths[code]), and
//      both live from the head to the tail add, so floor_log2(refs)*refs/live is equal and only the
//      allocno numbering decides. 'frames' is the shorter-lived side. Dump recipe that works here:
//      copy build/src/battle/main/misc35.c.i, then the unit's own cc1 (gcc-2.7.2-cdk-psx, -O2 -G0
//      plus the build.ninja cc_flags) with -da -dl -dg -dumpbase <name>; .greg has the hand-out list
//      and dispositions (16=$s0 .. 23=$s7), .lreg the per-allocno refs/insns/bytes.
//
// r696-b35 park lane: BEST 88.24% / 3652 bytes / 913 insns against retail's 3708 / 927, 757 differing lines (was 87.47 / 3656 / 914 / 778). THREE MEASURED FINDINGS, all kept. (a) 0xCA's Factory-offset is a TERNARY IN THE CALL, not an if/else into the shared offset local: 'BattleStartScreenFade(pBuffer[3] >> 1, pBuffer[4] != 0 ? pBuffer[4] - 1 : BattleGetActorFlag41(), ...)' gives retail's 'bnez v0 / addiu v0,v0,-1 (delay slot) / jal / move a1,v0' - the branch target IS the move, so both paths land in a1 and the extra 'move a1,a2' the if/else needed is gone: 87.47 -> 87.59, 3656 -> 3652 bytes. (b) and (c) 0x97 AND 0x9D READ THE POSITION THROUGH THE WORD, NOT THE s16 xWhole FIELD: 'pointA[0] = pSpriteData->position.x >> 16;' and 'g_BattleSlotVectors.vx = pSpriteData->position.x >> 16;' give retail's 'lh v1,2(s2)' (lever e-narrow-load-vs-shift-then-narrow: cc1 folds word >> 16 + narrowing store into lh; the BattleFixed16Vector.xWhole halfword read always emits lhu, and the 0x9D/0x97 lh-vs-lhu row the last four lanes carried was this, not gcc narrowing as the old notes claimed). 87.59 -> 87.77 (0x97, 4 rows) then 88.24 (0x9D, 6 rows). MEASURED DEAD, reverted: giving 0xE3 its own typed expression '((SpriteData *)pSpriteData->pTargetEntitySprite)->flags_0xAC.bytes[3] = BATTLE_ANIM_ID_DEFAULT; func_80023538((SpriteData *)pSpriteData->pTargetEntitySprite, ...)' instead of the shared pTarget local is BYTE-IDENTICAL to the local (87.59 / 3652 / 913), so the 0xE3 arm's 'move a0,s0' is the shared-pTarget allocno, not a cast the arm can drop. WHAT IS LEFT is the old list minus the lh rows: the s5/s6 swap of code/frames (still not ref-count driven), 0xCA/0xCB's pBuffer coalescing onto s1 (retail's 'addu s0,s1,v0' plus 'lb s0,1(s1)' - retail keeps the word temp AND pBuffer in callee-saved s0 while ours uses v0/v1 then s1, a local-alloc preference, not liveness: retail's s1 is dead at the addu too), and the 13-instruction / 56-byte deficit. PARKED.
// r708-b35 park lane: RECOVERED the glm lane's body from commit 14fdcd265 (the 88.24 park plus its three hunks - head block's flags update as two compound assigns, and the mask constant inlined at 0x8F and at 0x81) and re-measured it: 88.78 pct / 3644 bytes / 911 insns against retail's 3708 / 927, 723 differing side-by-side lines (was 88.24 / 3652 / 913 / 757 on the park this replaces). NEW MEASUREMENT, the exact per-opcode census of both objects (expected/asm/battle/main/misc35.s.o vs build/src/battle/main/misc35.c.o): retail vs ours - nop 65/62, addu 30/28, move 67/65, sll 45/43, lbu 43/41, lh 22/20, sw 42/41, lw 87/86, addiu 50/49, beq 4/3, bne 5/6, lhu 29/30, and every other opcode EQUAL. No opcode is off by more than 3, so this body has no missing and no extra STATEMENT - the 16-instruction / 64-byte deficit is delay-slot fill plus the two known copies (0xE3's move a0,s0 and 0x1570 re-forming addiu a0,sp,32 where retail keeps and-mtx in s0 across the RotMatrix jal). That kills the standing hypothesis that a statement is absent. THE FOUR RESIDUALS, unchanged and now all priced: (1) the s5/s6 pair (retail code=s5 frames=s6, ours the mirror; per r687 the two have equal refs and equal liveness so only the allocno numbering decides - no declaration order moves it, measured); (2) 0xCA/0xCB coalescing pBuffer onto s1 where retail keeps pArgs and the word temp in s0; (3) 0xE3's move a0,s0 (pTargetEntitySprite is void in include/field/actor.h so the arm cannot pass the field expression); (4) 0x1570's rematerialised and-mtx. All four are allocator rows under -fschedule-insns. NOTE FOR A FUTURE MATCH, not a defect: the two switch tables (jtbl_80070C14, jtbl_80070E04) sit at the head of this unit's own rodata range (config/battle.yaml 0x1124, .rodata, main/misc35), so a matching body would emit them positionally; diff_func.sh can therefore never print MATCH on the switch rows (R_MIPS_HI16 jtbl_ vs .rodata) and the gate there is tools/scripts/check_bin.sh battle. Not permutered: the park-lane rule allows a run only at 99 pct or better, and two earlier runs on this function produced wrong-code candidates.
// r772-b35 park lane (re-measure of the r708 body, REDO lane): 88.78 pct / 3644 bytes / 911 insns / 723 differing lines, i.e. r708's number reproduced exactly on an un-parked, compiling body, so the note above is trustworthy. THREE NEW MEASURED FACTS. (a) THE 0xE2 ARM IS NOT THE SHARED TAIL: retail inlines its own copy at .L800C1CC4 (lbu pArgs[1] / lbu pArgs[0] / sll24 / sra16 / addu / sll16 / sra16) and does not cross-jump it into the SCRIPT_JUMP_AT tail at .L800C1F08/.L800C1F10, while this body reaches that tail (j .L800C1F08-equivalent, nop delay, no store in the arm), so the arm's offset expression must differ from SCRIPT_JUMP_AT: retail's copy uses addu plus a real (s16) narrowing where the shared tail uses or with no narrowing. Both alternative spellings measured WORSE: pSpriteBytecode + (s16)(pArgs[0] + (s16)(pArgs[1] << 8)) = 88.71 pct / 3668 bytes / 917 insns / 729 lines (gcc emits sll 8 there, not retail's sll24/sra16, because pArgs[1] is u8 and the cast is free), and + (s16)(pArgs[0] + ((s8)pArgs[1] << 8)) = 88.49 / 3652 / 913 / 725 (correct sll24/sra16 and retail's addu operand order, but the arm still merged and the whole saved set re-rotated). So the arm is gated on the code/frames allocno order below, not on its own expression. (b) THE HAND-OUT, READ OFF -dg: ';; 30 regs to allocate: 136 557 724 93 84 342 89 87 100 81 516 578 162 645 88 80 664 673 707 494 628 642 733 94 654 92 90 143 83 82' with dispositions s0=84/88/94, s1=81/89, s2=80, s3=92, s4=90, s5=83, s6=82 - the callee-saved contest is decided between the LAST TWO allocnos, 83 (= frames, s5) and 82 (= code, s6), and retail wants the mirror, so one floor_log2 step on code's refs or a shorter live range on it flips the pair; both look pinned by retail's own stream (code: four andi/sltiu pairs in the head, the switch giv, the g_AnimScriptCommandLengths subscript, the func_8001FBE4 argument; frames: the mult source, the sra destination, the bnez compare and the addu source). Dump recipe for the next lane: cc1 -O2 -G0 -da -dl -dg -dumpbase build/dump/misc35 on build/src/battle/main/misc35.c.i; this function is the LAST 'regs to allocate' section of build/dump/misc35.greg. (c) The census in the note above is confirmed on this body (no missing or extra statement): the 16-insn / 64-byte deficit is 3 nop + 2 addu + 2 move + 2 sll + 2 lbu + 2 lh + 1 sw + 1 lw + 1 addiu. Not permutered (a run is allowed at 99 pct or better only). PARKED, unchanged.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc35", func_800C11CC);
#else
void func_800C11CC(SpriteData *pSpriteData) {
    u8 *pArgs;
    u8 code;
    s32 frames;
    s32 count;
    s32 slot;
    s32 counter;
    s32 offset;
    SVECTOR vec;
    MATRIX mtx;
    VECTOR out;
    s16 pointA[2];
    s16 pointB[2];
    SVECTOR pad; // unused: retail leaves these 8 bytes between pointB and the saves
    SpriteData *pTarget;
    u8 *pBuffer;
    u8 *pFrames;
    u8 *pWork;
    s32 size;
    u32 flags;
    u32 mask;

    if (pSpriteData->animScriptWaitTimer != 0) {
        goto animLoopDone;
    }
animLoopScan:
    {
        code = *(u8 *)pSpriteData->pSpriteBytecode;
        pArgs = (u8 *)pSpriteData->pSpriteBytecode + 1;
        if (code < 0x80) {
            pSpriteData->pSpriteBytecode = pArgs;
            if (code < 0x10) {
                SpriteAnimFrameListSetFrame(pSpriteData, (u16)pSpriteData->curSpriteFrame + 1);
                frames = (code & 0xF) + 1;
            } else if (code < 0x20) {
                pSpriteData->flags_0xA8 =
                    (pSpriteData->flags_0xA8 & BATTLE_ANIM_COUNTER2_MASK) |
                    (((((u32)pSpriteData->flags_0xA8 >> BATTLE_ANIM_COUNTER2_SHIFT) & BATTLE_ANIM_COUNTER_MASK) + 1 &
                      BATTLE_ANIM_COUNTER_MASK)
                     << BATTLE_ANIM_COUNTER2_SHIFT);
                SpriteSetFrameFromAnimIndex(pSpriteData);
                frames = (code & 0xF) + 1;
            } else if (code < 0x30) {
                SpriteAnimFrameListSetFrame(pSpriteData, (u16)pSpriteData->curSpriteFrame - 1);
                frames = (code & 0xF) + 1;
            }
            if (code < 0x40) {
                frames = (code & 0xF) + 1;
            }
            frames = frames * (s32)(((u32)pSpriteData->flags_0xAC.flags >> BATTLE_ANIM_SPEED_SHIFT) & BATTLE_ANIM_SPEED_MASK) /
                     BATTLE_ANIM_SPEED_SCALE;
            if (frames == 0) {
                frames = 1;
            }
            flags = pSpriteData->flags_0xA8;
            counter = (((flags >> BATTLE_ANIM_COUNTER1_SHIFT) & BATTLE_ANIM_COUNTER_MASK) + 1) & BATTLE_ANIM_COUNTER_MASK;
            pSpriteData->animScriptWaitTimer += frames;
            flags &= BATTLE_ANIM_COUNTER1_MASK;
            flags |= counter << BATTLE_ANIM_COUNTER1_SHIFT;
            pSpriteData->flags_0xA8 = flags;
            if (counter == 0) {
                pSpriteData->flags_0xA8 = (flags & BATTLE_ANIM_COUNTER1_MASK) |
                                          (((((flags >> BATTLE_ANIM_COUNTER1_SHIFT) & BATTLE_ANIM_COUNTER_MASK) - 1) &
                                            BATTLE_ANIM_COUNTER_MASK)
                                           << BATTLE_ANIM_COUNTER1_SHIFT);
            }
            return;
        }
        switch (code) {
        case 0xE8:
            func_800B3F04(pSpriteData, pArgs[0], AnimScriptResolveVariablePointer(pSpriteData, pArgs + 1));
            break;
        case 0xCA:
            pBuffer = (u8 *)(pArgs + SCRIPT_WORD_AT(pArgs));
            BattleStartScreenFade(pBuffer[3] >> 1, pBuffer[4] != 0 ? pBuffer[4] - 1 : BattleGetActorFlag41(),
                                  pBuffer[0], pBuffer[1], pBuffer[2]);
            break;
        case 0xCB:
            pBuffer = (u8 *)(pArgs + SCRIPT_WORD_AT(pArgs));
            SpriteSetSVec(&vec, pBuffer[0], pBuffer[1], pBuffer[2]);
            BattleCreateTimedScaleTask(&vec, pBuffer[3]);
            break;
        case 0xE3:
            pTarget = pSpriteData->pTargetEntitySprite;
            pTarget->flags_0xAC.bytes[3] = BATTLE_ANIM_ID_DEFAULT;
            func_80023538(pTarget, (u8 *)pSpriteData->pSpriteBytecode + SCRIPT_JUMP_AT(pArgs));
            break;
        case 0xFB:
            BattleCreateActorDistanceWaitTask(pSpriteData, pArgs[2] << 1,
                                             (void *)((u8 *)pSpriteData->pSpriteBytecode + SCRIPT_JUMP_AT(pArgs)));
            break;
        case 0xC3:
        case 0xEC:
        case 0xF9:
            func_800B3F04(pSpriteData, pArgs[0], pArgs + 1);
            break;
        case 0x9D:
            // retail duplicates the three position copies in both arms instead of sharing one tail
            if (((pSpriteData->field_0x40 >> 13) & BATTLE_ANIM_GROUP_MASK) == BATTLE_ANIM_GROUP_A) {
                g_BattleSlotVectors.vx = pSpriteData->position.x >> 16;
                g_BattleSlotVectors.vy = pSpriteData->position.y >> 16;
                g_BattleSlotVectors.vz = pSpriteData->position.z >> 16;
            } else {
                g_BattleSlotVectorsB.vx = pSpriteData->position.x >> 16;
                g_BattleSlotVectorsB.vy = pSpriteData->position.y >> 16;
                g_BattleSlotVectorsB.vz = pSpriteData->position.z >> 16;
            }
            break;
        case 0x99:
            pSpriteData->pBase->rotation.x = D_800D30B0.x;
            pSpriteData->pBase->rotation.y = D_800D30B0.y;
            pSpriteData->pBase->rotation.z = D_800D30B0.z;
            break;
        case 0x9A:
            vec.vx = D_800D30B8;
            vec.vy = 0;
            vec.vz = 0;
            RotMatrix((SVECTOR *)&pSpriteData->pBase->rotation, &mtx);
            goto animApplyRotation;
        case 0x9B:
            pSpriteData->scale = (D_80059454 << 12) / *(s32 *)&D_800D30B8;
            break;
        case 0x9C:
            vec.vx = (D_80059454 << 12) / pSpriteData->scale;
            vec.vy = 0;
            vec.vz = 0;
            RotMatrix((SVECTOR *)&D_800D30B0, &mtx);
        // Both rotation opcodes share this tail in retail, which is what keeps the
        // position-group addresses out of a loop-hoisted register.
        animApplyRotation:
            ApplyMatrix(&mtx, &vec, &out);
            if (((pSpriteData->field_0x40 >> 13) & BATTLE_ANIM_GROUP_MASK) == BATTLE_ANIM_GROUP_A) {
                pSpriteData->position.x = g_BattleAnimPositionGroupB.x - (out.vx << 16);
                pSpriteData->position.y = g_BattleAnimPositionGroupB.y - (out.vy << 16);
                pSpriteData->position.z = g_BattleAnimPositionGroupB.z - (out.vz << 16);
            }
            if (((pSpriteData->field_0x40 >> 13) & BATTLE_ANIM_GROUP_MASK) == BATTLE_ANIM_GROUP_B) {
                pSpriteData->position.x = g_BattleAnimPositionGroupA.x + (out.vx << 16);
                pSpriteData->position.y = g_BattleAnimPositionGroupA.y + (out.vy << 16);
                pSpriteData->position.z = g_BattleAnimPositionGroupA.z + (out.vz << 16);
            }
            break;
        case 0xC2:
            pTarget = pSpriteData->pTargetEntitySprite;
            pSpriteData->position.y = (pSpriteData->groundY - 1) << 16;
            offset = (s8)pArgs[0] * pSpriteData->scale / 4096;
            if ((((u32)pSpriteData->flags_0xAC.flags >> 2) & 1) == 0) {
                offset = -offset;
            }
            ((BattleSpriteState *)pSpriteData)->targetPosition.x = ((BattleSpriteState *)pTarget)->position.xWhole + offset;
            ((BattleSpriteState *)pSpriteData)->targetPosition.y = 0;
            ((BattleSpriteState *)pSpriteData)->targetPosition.z = ((BattleSpriteState *)pTarget)->position.zWhole;
            BattleActorUpdateFallMotion(pSpriteData);
            break;
        case 0x97:
            pTarget = pSpriteData->pTargetEntitySprite;
            if (((BattleSpriteState *)pSpriteData)->position.yWhole < pSpriteData->groundY) {
                pSpriteData->animScriptWaitTimer = 1;
                return;
            }
            SpriteSetMoveSpeed(pSpriteData, 0);
            pointA[0] = pSpriteData->position.x >> 16;
            pointA[1] = pSpriteData->position.z >> 16;
            pointB[0] = pTarget->position.x >> 16;
            pointB[1] = pTarget->position.z >> 16;
            SpriteSetDirection(pSpriteData, SCRIPT_ANGLE(pointA, pointB));
            func_800223B0(pSpriteData, SCRIPT_ANGLE(pointA, pointB));
            SpriteSetDirection(pTarget, SCRIPT_ANGLE(pointB, pointA));
            func_800223B0(pTarget, SCRIPT_ANGLE(pointB, pointA));
            break;
        case 0xA4:
            pTarget = pSpriteData->pTargetEntitySprite;
            offset = (s8)pArgs[0];
            if (pTarget->pDefaultAnimFile == NULL) {
                BattleQueueActorCommandPreservingSelection(
                    (((u32)pTarget->flags_0xAC.flags & 3) << 2) | ((u32)pTarget->flags_0xA8 >> 30),
                    1 << ((((u32)pSpriteData->flags_0xAC.flags & 3) << 2) | ((u32)pSpriteData->flags_0xA8 >> 30)),
                    offset);
            } else {
                SpritePlayAnimation(pTarget, offset);
            }
            break;
        case 0x9E:
            pSpriteData->animScriptWaitTimer = 1;
            pWork = (u8 *)g_BattleStateWork;
            pWork += 0x8000;
            if ((*(u16 *)(pWork + 0xC58) & 0x100) == 0) {
                return;
            }
            break;
        case 0x95:
            pSpriteData->animScriptWaitTimer = 1;
            if (ArchiveDataSync() != 0) {
                return;
            }
            break;
        case 0x89:
            BattleActorUpdateFallMotion(pSpriteData);
            break;
        case 0x88:
            BattleActorComputeFallDirection(pSpriteData);
            break;
        case 0x8F:
            g_BattleAnimScriptHalted = 1;
            pSpriteData->pSpriteBytecode = NULL;
            pSpriteData->flags_0xA8 &= BATTLE_ANIM_MODE_HIGH_MASK;
            return;
        case 0xF8:
            slot = (((u32)((SpriteData *)pSpriteData->pTargetEntitySprite)->flags_0xAC.flags & 3) << 2) |
                   ((u32)((SpriteData *)pSpriteData->pTargetEntitySprite)->flags_0xA8 >> 30);
            offset = g_BattleStateWork[(g_BattleCommandRowIndex - 1) * 0x48 + slot + 0x150];
            switch (pArgs[2] & 0x7F) {
            case 8:
                count = D_800C4928 != 0;
                break;
            case 9:
                count = (SpriteData *)pSpriteData->pTargetEntitySprite == D_800C3E1C;
                break;
            case 0:
                count = offset == 0;
                break;
            case 1:
                count = offset == 1;
                break;
            case 2:
                count = offset == 2;
                break;
            case 3:
                count = offset == 3;
                break;
            case 4:
                count = offset == 4 || offset == 7;
                break;
            case 5:
                count = offset == 5;
                break;
            case 6:
                count = offset == 6;
                break;
            case 7:
                count = BattleFindTableEntryIndex((SpriteData *)pSpriteData->pTargetEntitySprite) + 1 <
                        g_BattleActorListCount;
                BattleRemapActorModelId(pSpriteData);
                break;
            default:
                count = 0;
                break;
            }
            if (pArgs[2] & 0x80) {
                count = count == 0;
            }
            if (count != 0) {
                pSpriteData->pSpriteBytecode =
                    (u8 *)pSpriteData->pSpriteBytecode + SCRIPT_JUMP_AT(pArgs);
                goto animLoopScan;
            }
            break;
        case 0xF3:
            if (pSpriteData->pBase->pFramesData != NULL) {
                GfxQueueSpriteTileData(pSpriteData->pBase->pFramesData);
            }
            offset = SCRIPT_U24_AT(pArgs);
            // Retail tests the zero offset forward and keeps the two NULL stores at the
            // arm's end, so the non-zero path is the fall-through.
            if (offset != 0) {
                pFrames = pArgs + offset;
                size = BattleGetPrimitiveBufferSize(BattleGetFrame(pFrames, 0));
                pBuffer = HeapAlloc(size * 2, 0);
                if (pSpriteData->field_0x3A != 0) {
                    BattleModelScaleParts(BattleGetFrame(pFrames, 0), 3);
                }
                BattleExpandModelPrims(BattleGetFrame(pFrames, 0), pBuffer,
                                       ((BattleSpriteState *)pSpriteData)->flags >> 29, pSpriteData->prim & 1);
                memcpy(pBuffer + size, pBuffer, size);
                pSpriteData->pBase->pFramesData = pBuffer;
                pSpriteData->pBase->pCurRenderFramesData = pBuffer + size;
                pSpriteData->pBase->pDirTransforms = (SpriteDirectionTransforms *)BattleGetFrame(pFrames, 0);
            } else {
                pSpriteData->pBase->pFramesData = NULL;
                pSpriteData->pBase->pDirTransforms = NULL;
            }
            break;
        case 0x8B:
            BattleUpdateCommandRows();
            break;
        case 0xBE:
            count = pArgs[0] | ((s8)pArgs[1] << 8);
            frames = ((count >> 11) & 0xF) + 1;
            frames = frames * (s32)(((u32)pSpriteData->flags_0xAC.flags >> BATTLE_ANIM_SPEED_SHIFT) & BATTLE_ANIM_SPEED_MASK) /
                     BATTLE_ANIM_SPEED_SCALE;
            if (frames == 0) {
                frames = 1;
            }
            offset = count & 0x1FF;
            if ((((BattleSpriteState *)pSpriteData)->flags & 3) != 1) {
                pSpriteData->curSpriteFrame = offset;
            } else {
                if (count < 0) {
                    if (offset != 0) {
                        offset = *(u8 *)(pSpriteData->field_0x60 + offset - 1);
                    }
                }
                flags = (pSpriteData->flags_0xAC.flags & ~8) | ((count >> 6) & 8);
                pSpriteData->flags_0xAC.flags = flags;
                ((BattleSpriteState *)pSpriteData)->flags =
                    (((BattleSpriteState *)pSpriteData)->flags & ~8) |
                    ((((flags >> 3) & 1) ^ ((flags >> 2) & 1)) << 3);
                if ((count >> 10) & 1) {
                    ((BattleSpriteState *)pSpriteData)->flags |= 0x10;
                } else {
                    ((BattleSpriteState *)pSpriteData)->flags &= ~0x10;
                }
                SpriteAnimFrameListSetFrame(pSpriteData, offset);
            }
            pSpriteData->animScriptWaitTimer += frames;
            pSpriteData->pSpriteBytecode = (u8 *)pSpriteData->pSpriteBytecode + 3;
            return;
        case 0x8E:
            pSpriteData->pSpriteBytecode = NULL;
            return;
        case 0xE2:
            AnimScriptStackPushU24(pSpriteData, (s32)pSpriteData->pSpriteBytecode + 3);
            pSpriteData->pSpriteBytecode = (u8 *)pSpriteData->pSpriteBytecode + SCRIPT_JUMP_AT(pArgs);
            goto animLoopScan;
        case 0x85:
            pSpriteData->pSpriteBytecode = (void *)(((u32)pSpriteData->pSpriteBytecode & 0xFF000000) |
                                                    AnimScriptStackPopU24(pSpriteData));
            goto animLoopScan;
        case 0xFA:
            if (*(u8 *)AnimScriptResolveVariablePointer(pSpriteData, pArgs) != 0) {
                pSpriteData->pSpriteBytecode =
                    (u8 *)pSpriteData->pSpriteBytecode + ((s16)(pArgs[2] << 8) | pArgs[1]);
                goto animLoopScan;
            }
            break;
        case 0xD4:
            pSpriteData->pSpriteBytecode = (u8 *)pSpriteData->pSpriteBytecode + SCRIPT_JUMP_AT(pArgs);
            if (pSpriteData->field_0x68 != NULL) {
                ((SpriteScriptCallback)pSpriteData->field_0x68)(pSpriteData);
            }
            goto animLoopScan;
        case 0x86:
            if (((BattleSpriteState *)pSpriteData)->step.y < 0) {
                pSpriteData->animScriptWaitTimer = 1;
                return;
            }
            break;
        case 0x87:
            if (((BattleSpriteState *)pSpriteData)->position.yWhole < pSpriteData->groundY) {
                pSpriteData->animScriptWaitTimer = 1;
                return;
            }
            break;
        case 0x80:
            mask = BATTLE_ANIM_MODE_HIGH_MASK;
        // Both reset opcodes run this block in retail, which enters it with a jump
        // from 0x81 instead of carrying a second copy.
        animDefaultReset:
            pSpriteData->flags_0xA8 &= mask;
            if (pSpriteData->field_0x68 != NULL) {
                ((SpriteScriptCallback)pSpriteData->field_0x68)(pSpriteData);
                return;
            }
            if ((s8)pSpriteData->flags_0xB0.bytes[0] >= 0) {
                SpritePlayAnimation(pSpriteData, (s8)pSpriteData->flags_0xB0.bytes[0]);
            }
            pSpriteData->flags_0xA8 &= mask;
            return;
        case 0x98:
            if (pSpriteData->field_0x70 == NULL) {
                break;
            }
            pSpriteData->animScriptWaitTimer = 1;
            if ((s8)((SpriteData *)pSpriteData->field_0x70)->flags_0xAC.bytes[3] != pSpriteData->field_0x8D) {
                break;
            }
            if ((((u32)((SpriteData *)pSpriteData->field_0x70)->flags_0xA8 >> 28) & 3) != 2) {
                break;
            }
            return;
        case 0x82:
            count = ((BattleSpriteState *)pSpriteData)->step.y;
            if (pSpriteData->field_0x68 != NULL) {
                ((SpriteScriptCallback)pSpriteData->field_0x68)(pSpriteData);
            }
            SpritePlayAnimation(pSpriteData, (s8)pSpriteData->flags_0xAC.bytes[3]);
            ((BattleSpriteState *)pSpriteData)->step.y = count;
            pSpriteData->animScriptWaitTimer = 0;
            func_800C11CC(pSpriteData);
            return;
        case 0x81:
            if ((s8)pSpriteData->flags_0xAC.bytes[3] == BATTLE_ANIM_ID_DEFAULT) {
                mask = BATTLE_ANIM_MODE_HIGH_MASK;
                goto animDefaultReset;
            }
            pSpriteData->animScriptWaitTimer = 0;
            if (pSpriteData->field_0x68 != NULL) {
                ((SpriteScriptCallback)pSpriteData->field_0x68)(pSpriteData);
            }
            pSpriteData->flags_0xA8 = (pSpriteData->flags_0xA8 & BATTLE_ANIM_MODE_HIGH_MASK) | BATTLE_ANIM_MODE_HIGH_SET;
            return;
        case 0xE4:
            count = AnimScriptStackPopU8(pSpriteData);
            if (count != 0) {
                AnimScriptStackPushU8(pSpriteData, count - 1);
                pSpriteData->pSpriteBytecode =
                    (u8 *)pSpriteData->pSpriteBytecode + SCRIPT_JUMP_AT(pArgs);
                goto animLoopScan;
            }
            break;
        case 0xE1:
            pSpriteData->pSpriteBytecode = (u8 *)pSpriteData->pSpriteBytecode + SCRIPT_JUMP_AT(pArgs);
            goto animLoopScan;
        case 0xA7:
            pSpriteData->pSpriteBytecode = (u8 *)pSpriteData->pSpriteBytecode + g_AnimScriptCommandLengths[code];
            if (pArgs[0] & 0x80) {
                g_WorkListCurTimer = (pArgs[0] & 0x7F) + 1;
                pSpriteData->animScriptWaitTimer++;
                return;
            }
            count = (pArgs[0] + 2) *
                    (s32)(((u32)pSpriteData->flags_0xAC.flags >> BATTLE_ANIM_SPEED_SHIFT) & BATTLE_ANIM_SPEED_MASK) /
                    BATTLE_ANIM_SPEED_SCALE;
            if (count == 0) {
                count = 1;
            }
            pSpriteData->animScriptWaitTimer += count;
            return;
        case 0xC8:
            func_8001FBE4(pSpriteData, pArgs[0], AnimScriptResolveVariablePointer(pSpriteData, pArgs + 1));
            break;
        case 0x9F:
            break;
        default:
            func_8001FBE4(pSpriteData, code, pArgs);
            break;
        }
        pSpriteData->pSpriteBytecode = (u8 *)pSpriteData->pSpriteBytecode + g_AnimScriptCommandLengths[code];
    }
    // Only the head tests the wait timer in retail, so the back edge is plain.
    goto animLoopScan;
animLoopDone:
}
#endif




