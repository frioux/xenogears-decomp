#include "common.h"
#include "psyq/libgte.h"
#include "psyq/inline_c.h"
#include "system/memory.h"
#include "battle/actor.h"
#include "libgear/main.h"

extern u8 g_BattleStateBit;
extern BattleActor *g_BattleActors[];
extern Temp8 *g_BattleSoundBankMain;
extern Temp8 *g_BattleSoundBankSecondary;
extern s16 BattleOffsetBySin(s16 angle, s16 divisor, s16 base);
extern s16 BattleOffsetByAngleClamped(s16 angle, s16 divisor, s16 base);
extern s16 BattleOffsetByNegatedAngle(s16 angle, s16 divisor, s16 base);
extern s16 BattleCountdownOffsetByAngle(s16 angle, s16 divisor, s16 base);
extern u16 g_BattleCurrentActorSlot;
extern u16 g_BattleCommandActorMask;
extern u8 g_BattleBlockPool[];
extern s32 BattleFindFirstActorInMask(void);
extern void BattleAppendActorCommandBytes(BattleActor *pActor, BattleActor *pSource, void *arg2, s32 arg3);
extern void func_800AAD54(BattleActor *pActor, void *pPool, s32 result, s32 frames, s32 steps);
extern void BattleSnapActorToGround(BattleActor *pActor);
extern s32 BattleUpdateScaledSpriteTransforms(BattleSprite *pSprites, s16 unk1C);
extern s32 BattleUpdateSpriteTransforms(BattleSprite *pSprites, s16 unk1C);
extern s32 func_800A0838(u8 *arg0, BattleSprite *pSprites, u16 unk3C, s16 unk1C);
extern void func_800AE2A4(BattleActor *pActor, u8 *arg1, u8 *arg2);
extern BattleBlock *BattleAllocBlock(void *pPool);
extern s32 BattleFreeBlock(void *pPool, BattleBlock *pBlock);

// One 0x48-byte row of the battle command queue at g_BattleActorCommandIds. A row whose
// command byte still reads 0xF7 has not been dispatched yet; 0xFF ends the
// queue. The same rows are reachable from the other battle units by other
// field offsets, so only the fields read here are named.
typedef struct {
    /* 0x00 */ u8 unk00[0x2F];
    /* 0x2F */ u8 commandCode; // 0xF7: queued but not dispatched yet, 0xFF: end of the queue
    /* 0x30 */ u8 unk30[0x16];
    /* 0x46 */ u16 slotMask; // the slots the row's command acts on (misc33 BattleActorRow.slotMask)
} BattleCommandRow; // Size: 0x48

extern BattleCommandRow g_BattleActorCommandIds[];

// A queued move command: a step count at +0x2, a point count at +0x12 and the
// point list at the offset in +0x14, which BattleSetupActorMoveCommand hands to
// the actor. 0x18 is a lower bound on its size; only the fields read here are typed.
typedef struct {
    /* 0x00 */ u16 unk0;
    /* 0x02 */ u16 stepCount;
    /* 0x04 */ u8 unk4[0xC];
    /* 0x10 */ s16 distance; // the distance the move covers, before the actor's scale
    /* 0x12 */ u16 pointCount;
    /* 0x14 */ u32 pointListOffset; // byte offset of the point list from the record start
} BattleMoveCommand; // Size: 0x18

// The block pActor->pBuffer points at: its +4 word is where the action-value
// table continues for the command ids that do not fit +0x8's table, i.e. a
// pointer into the middle of the same table (id 0x4E is its first entry).
typedef struct {
    /* 0x0 */ u32 unk0;
    /* 0x4 */ s32 *pTailTable;
} BattleActorBuffer; // Size: 0x8

// One 0x70-byte entry of the per-actor entry array BattleAllocActorEntryArray
// allocates; only the sprite index and the word at +8 are initialised here.
typedef struct {
    /* 0x00 */ s16 spriteIndex; // negative = the entry is idle
    /* 0x02 */ u8 unk02[0x6];
    /* 0x08 */ u32 unk8;
    /* 0x0C */ u8 unk0C[0x64];
} BattleActorEntry; // Size: 0x70

// One 0x1C-byte row of the per-slot position table at g_BattleSlotPositions: x at +0, z at
// +2 and the height y at +4.
typedef struct {
    /* 0x0 */ u16 x;
    /* 0x2 */ u16 z;
    /* 0x4 */ u16 y;
    /* 0x6 */ u8 unk6[0x16];
} BattleSlotPosition; // Size: 0x1C

extern BattleSlotPosition g_BattleSlotPositions[];

u8 BattleClampScaledByte(s16 arg0, s16 arg1, s32 arg2) {
    s16 v;

    v = arg2 + arg1 * arg0 / 256;
    if (v >= 0x100) {
        v = 0xFF;
    }
    return v;
}
void BattleSetCurrentActorAndQueueCommand(u8 *arg0, u16 arg1, u16 arg2, void *arg3) {
    BattleActor *p;

    p = g_BattleActors[arg1];
    g_BattleCurrentActorSlot = arg1;
    g_BattleCommandActorMask = arg2;
    p->unk35 = 0;
    if (g_BattleActors[arg1] != 0) {
        if (!(arg1 == BattleFindFirstActorInMask())) {
            BattleAppendActorCommandBytes(g_BattleActors[arg1], (BattleActor *)arg0, g_BattleBlockPool, arg3);
        }
    }
}
s32 BattleGetActorHeight(s32 arg0) {
    BattleActor *p;

    p = g_BattleActors[arg0];
    if (p != 0) {
        return (p->height * ((p->scale * p->pSprites->scale.vy) >> 12)) >> 12;
    }
    return 0;
}
s32 BattleGetActorRadius(s32 arg0) {
    BattleActor *p;
    s32 a;
    s32 b;
    s32 r;

    r = 0;
    p = g_BattleActors[arg0];
    if (p != 0) {
        if (p->flags4A & 8) {
            a = p->width;
            b = p->pSprites->scale.vx;
        } else {
            a = p->depth;
            b = p->pSprites->scale.vz;
        }
        r = (g_BattleActors[arg0]->scale * b) >> 12;
        r = (a * r) >> 12;
    }
    return r;
}
void BattleAllocActorEntryArray(BattleActor *pActor) {
    BattleActorEntry *pEntries;
    s32 i;

    if (pActor->numEntries != 0) {
        pEntries = HeapAlloc(pActor->numEntries * sizeof(BattleActorEntry), 0);
        for (i = 0; i < pActor->numEntries; i++) {
            pEntries[i].spriteIndex = -1;
            pEntries[i].unk8 = 0;
        }
        pActor->pEntries = (mem_addr)pEntries;
    }
}
void BattleSetActorPrimaryCommand(s32 arg0, u8 arg1) {
    BattleActor *p;

    p = g_BattleActors[arg0];
    if (p != 0) {
        p->commands[0] = arg1;
    }
}
void BattleSetBattleStateBit(u32 arg0) {
    g_BattleStateBit = arg0 & 1;
}
void BattleSwapActorSlots(s32 arg0, s32 arg1) {
    BattleActor *tmp;

    g_BattleActors[arg0]->doUpdate = 0;
    g_BattleActors[arg1]->doUpdate = 1;
    tmp = g_BattleActors[arg0];
    g_BattleActors[arg0] = g_BattleActors[arg1];
    g_BattleActors[arg1] = tmp;
}
u8 BattleGetQueuedCommandCode(s32 arg0) {
    s32 stop = 0xF7;
    u8 v;

    do {
        v = g_BattleActorCommandIds[arg0].commandCode;
        arg0++;
    } while (v == stop);
    if (v == 0xFF) {
        v = 0xFE;
    }
    return v;
}
s16 (*BattleGetAngleOffsetFunction(s32 arg0))(s16 angle, s16 divisor, s16 base) {
    switch (arg0) {
    case 1:
        return BattleOffsetByAngleClamped;
    case 2:
        return BattleOffsetByNegatedAngle;
    case 3:
        return BattleCountdownOffsetByAngle;
    }
    return BattleOffsetBySin;
}
// History for the OTHER spelling of this body (the 0x98 store in retail's source
// slot), which re-measures 74.36: the -1 constant home lands at slot 5, between
// `li v0,0x6B` and its `sb` - see the note below for why the body parked here
// instead. The only difference is where the -1 constant
// home lands: retail's `addiu v1,zero,-1` is insn 1, ahead of the 0x3C/0x5C/0x39
// constant triplet, while gcc 2.6.0 puts it at slot 5 (between `li v0,0x6B` and its
// `sb`). Every other instruction is in retail's order, so this is one displaced
// load, not a structural distance. Measured and rejected: a duplicate early store
// of -1 to 0x98/0x3A (97.44, li at slot 1 but a surplus store at slot 9 - gcc 2.6
// keeps the redundant store), one store MOVED to the top (94.87 / 93.33), a
// `do {} while (0)` around the group, volatile, `0xFFFF` spelling, `*(s32*)0x98`,
// `arg1 = -1;`, a dead `if (n != -1)`, and locals `s16 n = -1;` / `s32 negOne = -1;`
// used by all three -1 stores (cse rematerialises a constant home at its first use,
// so a local cannot hoist it). Permuter from this body: 875 iterations, base 100
// best 100. `try_flags.sh --sweep` on THIS body: -O1 94.87 and -O2/-O3 74.36 for
// all of 2.6.0 / 2.7.2 / 2.7.2-cdk x -G4/-G8 x 3000/r8000, so no preset reaches 100.
// The twin lib_gear/main/main func_801E3534 is this same function (identical 39
// insns) and is parked at 94.87 after 370 rounds, so the wall is confirmed from both
// binaries. The one clue: drop the 0x3C/0x5C/0x39 triplet and the same body hoists
// both homes to slots 0 (-1) and 1 (1), so retail's -1 home was created ahead of
// the triplet by something no source spelling has produced. 0x3C is unsigned
// (ori 0xFFFF) while 0x98/0x3A/0x1E are signed -1 (addiu), so the two constants
// must stay spelled differently. The typed body scores the same 74.36 as the raw
// pointer one, so the realistic spelling costs nothing and is what is parked.
// Round 454 re-measure of the honest typed body: still 74.36%, 39 insns and 156
// bytes (retail's exact size), one displaced `li v1,-1` and nothing else. The
// coupled alternative is re-confirmed in THIS binary as well: `s16 negOne = -1;
// s16 one = 1;` with the 0x98 store moved to the front puts the li at retail's slot
// 0 but the store at slot 8 instead of 15, and reads 94.87 - still exactly one
// displaced insn, so that number is objdiff's fuzzy wobble, not a smaller distance.
// Source order == store order here (gcc 2.6 keeps redundant stores, so no DCE'd
// statement can explain retail's early home) and retail's own store order only fits
// the honest body, so this is the body to keep parked. Not chased further: same
// wall in two binaries, 2 permuter runs, 4 presets screened.
// PARKED, best 94.87% / 156 bytes = retail's exact size, 39 vs 39 insns (round 467, re-measured from scratch: the round-441 body re-reads 74.36).
// The only delta is the -1 constant's slot: retail loads li v1,-1 at insn 0 and its first user sh v1,0x98 (sh v1,152) sits at insn 14; every other instruction is identical.
// This body (declaration initialisers, the 0x98 store written first) gets the load to insn 0 but the store sinks to 8, one displaced insn.
// With the 0x98 store in retail's source slot the store lands at 14 and the load hoists only to 5 (74.36, the round-441 body). Retail's (load 0, store 14) needs a 13-insn hoist of the load across four sw's; 2.6.0 hoists 9.
// Round 467 sweep of the 0x98 statement's source position 0..10 with the declarations kept: 94.87, 89.74, 79.49, 72.77, 69.18 x5, 74.36, 74.05 - the front is the maximum. s32 instead of s16 on both locals: byte-identical, 94.87.
// Round 480 re-confirmations, no new best: (a) declarations kept and the 0x98 store
// moved to retail's source slot (after commandCount) puts the store at insn 14 as
// retail but the -1 home at 5 (74.36, 156 bytes, 39 insns) - the documented
// nine-insn hoist cap; (b) `register s16 negOne = -1;` on that body is
// byte-identical to (a); (c) lever.py a-single-li-at-the-wrong-distance /
// h-no-way-to-home-a / h-constant-home-hoist-is-capped all describe this function
// and say park, not permute. Body kept: this one (94.87, two differing lines).
// twin_for: no twin. Sibling func_801E3534 (lib_gear/main/main) is this exact function, byte-for-byte the same 39 insns, and sits on the same wall at 94.87 with 2 permuter runs and 4 presets already screened there.
// Round 583 re-measure (park.py unpark, full diff read): 94.87% / 156 bytes / 39 vs 39
// insns, one displaced insn - `li v1,-1` at slot 0 as retail, its `sh v1,152` at slot
// 8 where retail has 14. Unchanged; the honest store order still reads 74.36 with the
// home at slot 5. No new spelling attempted: the address-taken/cse door was screened
// this round (lever a-address-taken-pointer-can-never: an addressable local can never
// reach a register, and the entry-block initialiser that does reach slot 0 is already
// this body), and three levers name this exact function and say park.
// Round 627 re-measure (park.py unpark, full diff read): 94.87% / 156 bytes / 39 vs 39
// insns, unchanged - `li v1,-1` at slot 0, `sh v1,152` at slot 8 where retail has 14
// (after the five `sw` and the `sb 0x2B`). The honest store order re-reads 74.36 with
// the store right and the home at slot 5, i.e. the two bodies are the two halves of
// retail's schedule and no single source order gets both; three levers
// (c-displaced-li-inside, h-no-way-to-home-a, h-constant-home-hoist-is-capped-at-nine-insns)
// name this function and say park, twin func_801E3534 is on the same wall, 2 permuter
// runs and 4 presets already screened. Stopped per the STOP RULE / belt on the levers.
// Round 661 re-measure (unpark, full diff read): 94.87% / 156 bytes / 39 vs 39 insns, unchanged.
// Re-probed the store-order half only: the 0x98 store written at the commandCount slot emits retail's
// own store positions (0x98 at 14) with sb 0x2B one slot late, 69.18 - i.e. the store side is fully
// mapped by the 467 sweep and the sole residual stays the constant def's home (li v1,-1 at 5 against
// retail's 0). A constant's home is hoisted only ~9 insns above its first user (lever
// h-constant-home-hoist-is-capped-at-nine-insns), retail's gap here is 14, so this is the scheduler's
// RTL input and not source-reachable: parked again without a permuter run (below 99%, and 2 already spent).
// Round 688: TWO NEW MEASUREMENTS break the def's home loose but move the residual to another store, so
// the wall is the SCHEDULER's placement of a first-written -1 store, not the constant's hoist cap.
// (a) the 0x98 store written at retail's own source slot (after commandCount = 0) AND a -1 statement
// first gives 74.36 / 156 / 39 with the 0x98 store at retail's 14 and ONLY the def late (li v1,-1 at 6).
// (b) that same body with the first statement's -1 going to a field a later statement overwrites with a
// different value (blockTag = negOne; then blockTag = 0xFFFF;) is DELETED by cc1 - 156 / 39 - and the def
// sinks back to 6, so a dead store cannot home the constant.
// (c) the only shape measured that homes -1 at retail's slot 0 is a first-written -1 store that SURVIVES:
// groundTriangleIndex = negOne; first + the 0x98 store at retail's slot gives li v1,-1 at 0, sh v1,152 at
// 14 and sh v1,58 at 19 - retail's exact three rows - at 93.33 / 156 / 39, sole residual the same store
// sunk to slot 8 (retail has it in the jr delay slot at 38).
// (d) writing groundTriangleIndex = negOne twice (first and last) keeps BOTH stores (cc1 does not merge two
// identical -1 stores to one address) = 97.44 / 160 / 40 with every other row retail's, i.e. 4 bytes over
// retail and unlinkable. So the sink of a first-written -1 store to slot 8 is the whole remaining obstacle:
// every first-written -1 store lands at slot 8, and retail has no store there, so its home must come from
// an RTL artifact no spelling reproduces. Best remains the 94.87 body below.
// Round 727 re-measure (unpark, full diff read): 94.87% / 156 bytes / 39 vs 39 insns = retail's exact size,
// ONE displaced store (sh v1,152 at slot 8 here, slot 14 in retail); the -1 home li v1,-1@0 and the other two
// -1 stores (0x3A@19, 0x1E in the jr delay slot) are already retail's. NEW this round: the block-boundary lever
// was measured on this body and does NOT reach it - one empty do{}while(0) between the isBusy store and the
// savedActorMask store is byte-identical (94.87), and the same barrier before AND after it is byte-identical too;
// cc1 2.6.0 deletes the boundary on a straight-line initialiser, so the store's slot is sched2's, not a block's.
// The residual is the sink of a first-written -1 store, which parks closed under rounds 688/724 measurements
// (retail's own source slot for the 0x98 store gives 74.36 with li@6; a surviving first store gives 93.33; a
// duplicate gives 97.44 at 160 bytes / 40 insns = 4 over retail and unlinkable). Twin func_801E3534 (lib_gear) is
// on the same 94.87 wall from the other binary. 4 scored runs this round, no new best -> STOP RULE.
// Round 747 re-measure (unpark, full diff read): 94.87% / 156 bytes / 39 vs 39 insns = retail's exact size,
// ONE displaced store - li v1,-1@0 and li v0,1@7 are already retail's slots, sh v1,0x3A@19 and sh v1,0x1E in the
// jr delay slot match; only sh v1,0x98 sits at slot 8 where retail has 14 (retail's slot 8 is sw a2,8(a0)).
// Lever lookup this round: h-constant-home-hoist-is-capped-at-nine-insns names this exact function and says park;
// below 99% so no permuter run. Nothing new attempted - the shape space (11 source slots, three-literal and
// three-single-use-local forms, probe duplicate store at 97.44/160/40 = 4 bytes over, volatile destination,
// 4 presets, 2 permuter runs) was already closed in this binary and in twin func_801E3534.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc24", func_800AA898);
#else
void func_800AA898(BattleActor *pActor, s32 arg1, s32 arg2, s32 arg3) {
    s16 negOne = -1;
    s16 one = 1;

    pActor->stepIndex = negOne;
    pActor->blockTag = 0xFFFF;
    pActor->parentActorSlot = 0xFF;
    pActor->depthShade = 0x6B;
    pActor->pActionTable = arg2;
    pActor->pBuffer = 0;
    pActor->actionValue = 0;
    pActor->pActionTableLow = arg3;
    pActor->pActionTableHigh = 0;
    pActor->commandCount = 0;
    pActor->followTargetId = 0;
    pActor->unk35 = 0;
    pActor->useScaledMatrices = 0;
    pActor->isBusy = 0;
    pActor->savedActorMask = negOne;
    pActor->rotOffset[0] = 0;
    pActor->rotOffset[1] = 0;
    pActor->rotOffset[2] = 0;
    pActor->rotStep[0] = 0;
    pActor->rotStep[1] = 0;
    pActor->rotStep[2] = 0;
    pActor->posOffset[0] = 0;
    pActor->posOffset[1] = 0;
    pActor->posOffset[2] = 0;
    pActor->posStep[0] = 0;
    pActor->posStep[1] = 0;
    pActor->posStep[2] = 0;
    pActor->posX = 0;
    pActor->posY = 0;
    pActor->posZ = 0;
    pActor->moveDistance = one;
    pActor->skipGroundSnap = 0;
    pActor->groundTriangleIndex = negOne;
}
#endif







// Appends one command byte to the actor's pending command queue, or, when the
// queue is empty, seeds the actor's current command from the source actor's
// command tables. The two per-command byte queues sit at 0x2A (command) and
// 0x2E (argument); 0x2B counts the entries already queued.
void BattleAppendActorCommandBytes(BattleActor *pActor, BattleActor *pSource, void *arg2, s32 arg3) {
    s32 *pGroupTable;
    u16 n;

    if (pActor != 0) {
        if (pSource != 0) {
            if (pActor->commandCount != 0) {
                if (pActor->commandCount < 5) {
                    pActor->commandCount = pActor->commandCount + 1;
                }
                pActor->commands[pActor->commandCount] = pSource->actorSlot;
                pActor->commandArgs[pActor->commandCount] = arg3;
            } else {
                if (arg3 < 0x50) {
                    pActor->actionValue = ((s32 *)(u32)pSource->pActionTable)[arg3];
                } else {
                    pGroupTable = ((BattleActorBuffer *)(u32)pSource->pBuffer)->pTailTable;
                    pActor->actionValue = pGroupTable[arg3 - 0x4E];
                }
                n = g_BattleCommandActorMask;
                pActor->repeatCount = 0;
                pActor->frameTimer = 0;
                pActor->pWaitScript = 0;
                pActor->pGroundScript = 0;
                pActor->pArrivalScript = 0;
                pActor->isModelLoading = 0;
                pActor->modelBitMask = n;
                func_800AAD54(pActor, arg2, -1, 1, 0);
            }
        }
    }
}
s32 BattleStepActorAnimation(BattleActor *pActor, u8 *arg1, s32 arg2, u8 *arg3, s32 arg4) {
    s32 r;
    s32 i;

    if (pActor->pMesh != 0) {
        r = 0;
        if (pActor->doUpdate != 0) {
            BattleSnapActorToGround(pActor);
            if (pActor->useScaledMatrices != 0) {
                BattleUpdateScaledSpriteTransforms(pActor->pSprites, pActor->scale);
            } else {
                BattleUpdateSpriteTransforms(pActor->pSprites, pActor->scale);
            }
            for (i = 0; i < arg2; i++) {
                r |= func_800A0838(arg1, pActor->pSprites, pActor->blockTag, pActor->scale);
                func_800AE2A4(pActor, arg1, arg3);
            }
        }
        func_800AAD54(pActor, arg1, r, arg2, arg4);
    }
    return r;
}
void BattleSpriteUpdateWorldPosition(BattleActor *pActor) {
    BattleSprite *pSprites;
    MATRIX *pMatrix;
    s32 index;
    SVECTOR vec;

    pMatrix = (MATRIX *)PSX_SCRATCH;
    if (g_BattleActors[pActor->parentActorSlot] != NULL) {
        if (!(pActor->flags4A & 0x10)) {
            pActor->doUpdate = g_BattleActors[pActor->parentActorSlot]->doUpdate;
        }
        if (pActor->doUpdate != 0) {
            if (pActor->isAttached != 0) {
                index = pActor->parentJointIndex;
                if (index != 0) {
                    pSprites = g_BattleActors[pActor->parentActorSlot]->pSprites;
                    MulMatrix0(&pSprites->globalTransform,
                               &((BattleSprite *)(index * sizeof(BattleSprite) + (s32)pSprites))
                                    ->globalTransform,
                               pMatrix);
                } else {
                    pMatrix = &g_BattleActors[pActor->parentActorSlot]->pSprites->globalTransform;
                }
                MulMatrix2(pMatrix, &pActor->pSprites->localTransform);
                MulMatrix2(pMatrix, &pActor->pSprites->globalTransform);
            }
            index = pActor->parentJointIndex;
            if (index != 0) {
                pSprites = g_BattleActors[pActor->parentActorSlot]->pSprites;
                CompMatrix(&pSprites->localTransform,
                           &((BattleSprite *)(index * sizeof(BattleSprite) + (s32)pSprites))
                                ->globalTransform,
                           pMatrix);
            } else {
                pMatrix = &g_BattleActors[pActor->parentActorSlot]->pSprites->localTransform;
            }
            SetRotMatrix(pMatrix);
            SetTransMatrix(pMatrix);
            vec.vx = pActor->attachOffsetX;
            vec.vy = pActor->attachOffsetY;
            vec.vz = pActor->attachOffsetZ;
            gte_ldv0(&vec);
            gte_mvmva(1, 0, 0, 0, 0);
            gte_stlvnl((u8 *)pActor->pSprites + 0x20);
            gte_stlvnl((u8 *)pActor->pSprites + 0x5C);
        }
    } else {
        pActor->parentActorSlot = 0xFF;
    }
}
// A point of the stage: two of them make one entry of BattleStageData.points.
typedef struct {
    /* 0x0 */ u16 x;
    /* 0x2 */ u16 y;
    /* 0x4 */ u16 z;
} BattleStagePoint; // Size: 0x6

typedef struct {
    /* 0x0 */ BattleStagePoint first;
    /* 0x6 */ BattleStagePoint second;
} BattleStagePointPair; // Size: 0xC

typedef struct {
    /* 0x0 */ u16 x0;
    /* 0x2 */ u16 z0;
    /* 0x4 */ u16 x1;
    /* 0x6 */ u16 z1;
} BattleStageArea; // Size: 0x8

// The streamed stage data behind g_BattleStageData; only the fields read here are typed.
typedef struct {
    /* 0x000 */ u8 unk0[0x100];
    /* 0x100 */ BattleStageArea areas[1]; // indexed with a slot's g_BattleSlotRecords byte
    /* 0x108 */ u8 unk108[0x23C];
    /* 0x344 */ s16 distanceScale;
    /* 0x346 */ u8 unk346[0x19];
    /* 0x35F */ u8 soundMode;
    /* 0x360 */ u8 unk360[0x11C];
    /* 0x47C */ BattleStagePointPair points[9];
} BattleStageData; // Size: 0x4E8

// An archive ResolveArchiveEntryPointers has turned into pointers: a count, then the entries.
typedef struct {
    /* 0x0 */ u32 count;
    /* 0x4 */ void *entries[6];
} BattleActorFile; // Size: 0x1C

extern BattleStageData *g_BattleStageData;
extern MATRIX *g_BattleColorMatrix;
extern s32 g_BattleCommandRowIndex;
extern SpriteAnimPackage g_SpriteAnimPackageDirs6;
extern u8 D_800C3530[];
extern u8 D_800C3B84;
extern u8 D_800C3B88;
extern u8 D_800C3B8C;
extern u16 D_800C3B90;
extern u16 D_800C3B94;
extern u16 D_800C3B98;
extern u16 D_800C3B9C;
extern u16 D_800C3BA0;
extern u16 D_800C3BA4;
extern u16 D_800C3BA8;
extern u16 D_800D39E4;
extern u8 g_BattleBlockPoolStepPending;
extern u16 g_BattleSlotFlag8000Mask;
extern u8 g_BattleSlotRecords[][BATTLE_ACTOR_SLOT_STRIDE];
extern SVECTOR g_BattleSlotVectors;
extern SVECTOR g_BattleSlotVectorsB;
extern u8 g_BattleStageIndex;
extern u8 g_BattleStageLoadQueued;
extern u8 g_FlagTimerWorkListAdds;
extern s32 g_NumFlaggedTimerWorkListEntries;
extern void BattleApplyNodeOffset(BattleActor *pActor, BattleSprite *pSprite, u8 flags, s16 x, s16 y, s16 z);
extern s32 BattleApplySpriteAnimFrame(BattleSprite *pSprites, BattleMoveCommand *pFrame);
extern s16 BattleComputeScaledSine(s32 *pAxis, VECTOR *pV0, VECTOR *pV1, s32 divisor);
extern s32 BattleFindGroundTriangle(SVECTOR *pPoint, s32 hint, s32 arg2);
extern void BattleFreeActorBuffer(BattleActor *pActor);
extern void BattleFreeAllSpriteBlocks(void *pPool, BattleSprite *pSprites);
extern void BattleFreeSpriteBlocksByFlags(void *pPool, BattleSprite *pSprites, s32 index, u32 flags);
extern void BattleFreeSpriteBlocksByTag(void *pPool, BattleSprite *pSprites, u8 tag);
extern BattleMoveCommand *BattleGetActorActionEntry(BattleActor *pActor, u32 id, s32 *pOut);
extern s32 BattleGetAdjustedWaitCountdown(void);
extern void BattleIncrementStateTimer(void);
extern u8 BattleIsCharSlot18InUse(u8 slot);
extern void BattleModelQueueTransformCommand(BattleActor *pActor, void *pPool, BattleSprite *pSprite, u8 flags,
                                             u8 command, u8 unk3, u8 unk1, s16 x, s16 y, s16 z, s16 dx, s16 dy, s16 dz,
                                             s16 duration);
extern void BattleReleaseBlockSlots(void *pPool);
extern void BattleRequestStageLoad(s16 stage);
extern s32 BattleResolveTargetSlot(BattleActor *pActor, u32 id, s16 *pMask);
extern void BattleSetActorFlag34(u8 slot);
extern void BattleSetAnimState1(void);
extern void BattleSetAnimState4(void);
extern void BattleSetBlockSlotCommand(void *pPool, s32 index, s32 unk2, s32 unk3, s16 x, s16 y, s16 z, s16 dx, s16 dy,
                                      s16 dz, s16 duration);
extern void BattleSetModelNodeFlagRecursive(BattleActor *pActor, BattleSprite *pSprite, s32 flags);
extern s32 BattleSetupSpriteKeyframeObjects(void *pPool, BattleSprite *pSprites, BattleMoveCommand *pFrame, u32 flags,
                                            s32 tag);
extern void BattleTickCountersAndFreeUnitSlot(void);
extern s32 func_800A1CF4(void *pPool, BattleSprite *pSprites, BattleMoveCommand *pFrame, u32 frames, s32 arg4,
                         s32 arg5, s32 arg6);
extern s32 func_800A2434(void *pPool, BattleSprite *pSprites, BattleMoveCommand *pFrame, u32 flags, s32 tag);
extern void func_800A9FF0(s32 slot);
extern int abs(int value);
extern int rand(void);
extern s32 BattleFindTriangleContainingPoint(SVECTOR *pPoint);
extern void BattleProjectPointOntoIndexedTriangle(SVECTOR *pPoint, s32 index, void *pOut);
extern void BattleUpdateActorSlotsIfStateExists(void);
extern void BattleFreeImageEntry(Temp8 *pTexture);
extern void func_800A3640(Temp8 *pTexture, Temp8 *pSource, s32 mode, s32 effects, MATRIX *pRows, s16 x0, s16 y0,
                          s16 color0, s16 x1, s16 y1, s16 color1, s16 x, s16 y, s32 width, s32 height,
                          s16 angleStep, s16 divisor, s16 offset, s16 (*pInterpolate)(s16, s16, s16));
void func_800AEF68(BattleActor *pActor);
void BattleQueueSpriteRotationTween(u8 *pPool, BattleSprite *pSprite, s32 arg2, s32 arg3, s32 arg4, s32 arg5);
void BattleQueueSpriteCommandToPoint(u8 *pPool, BattleSprite *pSprite, s32 arg2, s32 arg3, s32 arg4, s32 arg5,
                                     s32 arg6, s32 arg7, s32 arg8);
void BattleSetupActorMoveCommand(BattleActor *pActor, BattleMoveCommand *pCommand, s32 arg2);
s32 BattleGetSoundBankId(BattleActor *pActor, s32 arg1);
void BattleClearActorCommand(BattleActor *pActor);
s32 BattleGetActorSpriteDistance(BattleActor *pActor);
void BattleFreeActorEntryAndChildren(void *pPool, s32 index, BattleSprite *pSprites, BattleSprite *pOther);
void BattleSpriteUpdatePartVisibility(BattleSprite *pParts, BattleSprite *pOther);

// 98.24%, 12700 bytes against retail's 12744 (gcc-2.6.0). The script interpreter: all
// 0x76 opcodes are here, the frame (504) and every stack slot below the callee saves agree.
// Ignoring register names, 66 lines differ, and nearly all of them follow from one global-alloc
// ordering. Retail has low=s1 high=s2 pStart=s5 arg=s6 low2=s7 opcode=s8, and high2 in a3 with
// a caller save at 456(sp); this body gets pStart=s1 arg=s2 high=s5 low=s6 high2=s7. arg and
// pStart win on priority (9350 and 9215, against high 7789 and low 3468), so in retail they
// rank lower, or low/high higher. That also moves the spill reload registers by one, which is
// why the loop-entry test and the tail of case 0x58 cross-jump here and do not in retail.
// Not register order: case 0x15 loads the -1 for stepIndex and textureOffsetX before the
// 0xFFFF, and case 0x65 re-extends opcode (andi a1,s8,0xff) before subtracting 0x5E.
// Ruled out: a shared goto for 'pScript = pStart; isRunning = FALSE' (176 lines), and
// if + do-while for the main loop (74).
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc24", func_800AAD54);
#else
void func_800AAD54(BattleActor *pActor, void *pPool, s32 result, s32 frames, s32 steps) {
    VECTOR moved;
    SVECTOR offset;
    VECTOR groundHit;
    SVECTOR ground;
    s32 i;
    s16 param;
    BattleActor *pSelf;
    s32 isRunning;
    s32 tickState;
    s16 *pScript;
    s16 *pStart;
    BattleMoveCommand *pEntry;
    u8 opcode;
    u8 arg;
    u8 low;
    u8 high;
    u8 low2;
    u8 high2;

    if (frames == 0 || pActor->actionValue == 0) {
        return;
    }
    HeapChangeCurrentUser(4, NULL);
    tickState = 0;
    pSelf = pActor;
    for (i = 0; i < steps + 1; i++) {
        pActor->rotOffset[0] += pActor->rotStep[0];
        pActor->rotOffset[1] += pActor->rotStep[1];
        pActor->rotOffset[2] += pActor->rotStep[2];
        pActor->posOffset[0] += pActor->posStep[0];
        pActor->posOffset[1] += pActor->posStep[1];
        pActor->posOffset[2] += pActor->posStep[2];
        pActor->pSprites->rot[0] += (s16)pActor->rotOffset[0] >> 3;
        pActor->pSprites->rot[1] += (s16)pActor->rotOffset[1] >> 3;
        pActor->pSprites->rot[2] += (s16)pActor->rotOffset[2] >> 3;
        offset.vx = (s16)pActor->posOffset[0] * pActor->pSprites->scale.vx >> 12;
        offset.vy = (s16)pActor->posOffset[1] * pActor->pSprites->scale.vy >> 12;
        offset.vz = (s16)pActor->posOffset[2] * pActor->pSprites->scale.vz >> 12;
        ApplyMatrix(&pActor->pSprites->globalTransform, &offset, &moved);
        pActor->pSprites->pos[0] += pActor->scale * moved.vx >> 12;
        pActor->pSprites->pos[1] += pActor->scale * moved.vy >> 12;
        pActor->pSprites->pos[2] += pActor->scale * moved.vz >> 12;
    }
    isRunning = TRUE;
    pScript = (s16 *)pActor->actionValue;
    if (pActor->pArrivalScript != 0 && BattleGetActorSpriteDistance(pActor) <= pActor->arrivalDistance) {
        pScript = (s16 *)pActor->pArrivalScript;
        pActor->pArrivalScript = 0;
        goto resume;
    }
    if (pActor->pGroundScript != 0) {
        ground.vx = pActor->pSprites->pos[0];
        ground.vy = 0;
        ground.vz = pActor->pSprites->pos[2];
        pActor->groundTriangleIndex = BattleFindGroundTriangle(&ground, pActor->groundTriangleIndex, 4);
        if (pActor->groundTriangleIndex < 0) {
            pActor->groundTriangleIndex = BattleFindTriangleContainingPoint(&ground);
        }
        BattleProjectPointOntoIndexedTriangle(&ground, pActor->groundTriangleIndex, &groundHit);
        if (ground.vy < pActor->pSprites->pos[1]) {
            pActor->pSprites->pos[1] = ground.vy;
            pScript = (s16 *)pActor->pGroundScript;
            pActor->pGroundScript = 0;
            goto resume;
        }
    }
    if (pActor->pWaitScript != 0) {
        pActor->waitTimer += frames;
        if (pActor->waitTimer >= pActor->waitFrames) {
            pScript = (s16 *)pActor->pWaitScript;
            pActor->pWaitScript = 0;
        }
    }
resume:
    if (pActor->followTargetId != 0) {
        func_800AEF68(pActor);
    }
    while (isRunning) {
        pStart = pScript;
        param = *pScript++;
        opcode = param;
        arg = param >> 8;
        switch (opcode) {
        case 0x00:
            pScript = pStart;
            isRunning = FALSE;
            break;
        case 0x01:
            if (result != -1) {
                param = *pScript++;
                pActor->frameTimer += frames;
                if ((s16)pActor->frameTimer < param) {
                    pScript = pStart;
                    isRunning = FALSE;
                } else {
                    pActor->frameTimer = 0;
                    frames = 0;
                }
            } else {
                pScript = pStart;
                isRunning = FALSE;
            }
            break;
        case 0x02:
            if (pActor->unk35 != 0) {
                if (BattleGetAdjustedWaitCountdown() != 0) {
                    pScript = pStart;
                    isRunning = FALSE;
                } else {
                    g_NumFlaggedTimerWorkListEntries = 0;
                    g_FlagTimerWorkListAdds = 0;
                    pActor->unk35 = 0;
                    BattleSetActorFlag34(pActor->actorSlot);
                }
            } else {
                tickState = 1;
            }
            break;
        case 0x03:
            if (pActor->unk35 != 0) {
                if (BattleGetAdjustedWaitCountdown() != 0) {
                    pScript = pStart;
                    isRunning = FALSE;
                } else {
                    g_NumFlaggedTimerWorkListEntries = 0;
                    g_FlagTimerWorkListAdds = 0;
                    pActor->unk35 = 0;
                    BattleSetActorFlag34(pActor->actorSlot);
                }
            }
            break;
        case 0x04:
            param = *pScript++;
            if (pActor->pBuffer == 0) {
                s32 archiveIndex;
                s32 archiveRemainder;
                s32 entryIndex;

                ArchiveGetArchiveOffsetIndices(&archiveIndex, &archiveRemainder);
                ArchiveSetIndex(0x28, 2);
                entryIndex = arg + D_800C3530[param];
                pActor->pBuffer = (s32)HeapAlloc(ArchiveDecodeAlignedSize(entryIndex), 0);
                ArchiveReadFileToBuffer(entryIndex, (u8 *)pActor->pBuffer, 0, 0);
                ArchiveSetIndex(archiveIndex, archiveRemainder);
            }
            break;
        case 0x05:
            if (pActor->isModelLoading == 0) {
                if (pActor->pBuffer != 0 && pActor->pActionTableHigh == 0) {
                    if (ArchiveDataSync() == 0) {
                        BattleActorFile *pFile;
                        SVEC2 tex;
                        SVEC2 clut;

                        ResolveArchiveEntryPointers((void *)pActor->pBuffer);
                        pFile = ((BattleActorFile *)pActor->pBuffer)->entries[1];
                        ResolveArchiveEntryPointers(pFile);
                        pActor->pSoundBank2 = (u8 *)pFile;
                        if (pFile->entries[5] != pFile->entries[4]) {
                            func_8002DDE4(pFile->entries[4], 1, 0x380, 0x100, 1, 0, 0x1D0);
                        }
                        if (((BattleActorFile *)pActor->pSoundBank2)->entries[2] !=
                                ((BattleActorFile *)pActor->pSoundBank2)->entries[1] &&
                            SoundFindSedsEntry(((BattleActorFile *)pActor->pSoundBank2)->entries[1], 0) == NULL) {
                            SoundAddSedsEntry(((BattleActorFile *)pActor->pSoundBank2)->entries[1]);
                            pActor->hasSedsEntry2 = 1;
                        } else {
                            pActor->hasSedsEntry2 = 0;
                        }
                        pFile = ((BattleActorFile *)pActor->pBuffer)->entries[0];
                        ResolveArchiveEntryPointers(pFile);
                        pFile = pFile->entries[0];
                        ResolveArchiveEntryPointers(pFile);
                        pActor->pActionTableHigh = (s32)pFile;
                        DrawSync(0);
                        HeapInsertAlloc((void *)pActor->pBuffer,
                                        (s32)((BattleActorFile *)pActor->pSoundBank2)->entries[2] - pActor->pBuffer);
                        if (((BattleActorFile *)pActor->pSoundBank2)->entries[1] !=
                            ((BattleActorFile *)pActor->pSoundBank2)->entries[0]) {
                            tex.x = 0x380;
                            tex.y = 0x100;
                            clut.x = 0;
                            clut.y = 0x1D0;
                            SpriteSetupAnimPackage(&g_SpriteAnimPackageDirs6,
                                                   ((BattleActorFile *)pActor->pSoundBank2)->entries[0], tex, clut, 0);
                        }
                        pActor->isModelLoading = 1;
                    }
                    pScript = pStart;
                    isRunning = FALSE;
                }
            } else {
                if (ArchiveDataSync() != 0) {
                    pScript = pStart;
                    isRunning = FALSE;
                } else {
                    pActor->isModelLoading = 0;
                }
            }
            break;
        case 0x06:
            BattleFreeActorBuffer(pActor);
            break;
        case 0x07:
            ArchiveStopTransfer(0);
            break;
        case 0x08:
            BattleFreeAllSpriteBlocks(pPool, pActor->pSprites);
            BattleClearActorCommand(pActor);
            break;
        case 0x09:
            BattleFreeSpriteBlocksByTag(pPool, pActor->pSprites, arg);
            break;
        case 0x0A:
            BattleFreeSpriteBlocksByFlags(pPool, pActor->pSprites, arg, 7);
            break;
        case 0x0B: {
            BattleSprite *pSprite = pActor->pSprites;
            s32 count;
            s32 n;

            BattleFreeAllSpriteBlocks(pPool, pSprite);
            count = pSprite->count - 1;
            for (n = 0; n < count; n++) {
                pSprite++;
                pSprite->rot[0] = 0;
                pSprite->rot[1] = 0;
                pSprite->rot[2] = 0;
                pSprite->pos[0] = 0;
                pSprite->pos[1] = 0;
                pSprite->pos[2] = 0;
                pSprite->doTransform = 1;
                pSprite->doRotate = 1;
            }
            break;
        }
        case 0x0C:
            pActor->rotOffset[0] = 0;
            pActor->rotOffset[1] = 0;
            pActor->rotOffset[2] = 0;
            pActor->rotStep[0] = 0;
            pActor->rotStep[1] = 0;
            pActor->rotStep[2] = 0;
            pActor->posOffset[0] = 0;
            pActor->posOffset[1] = 0;
            pActor->posOffset[2] = 0;
            pActor->posStep[0] = 0;
            pActor->posStep[1] = 0;
            pActor->posStep[2] = 0;
            break;
        case 0x0D:
            BattleFreeSpriteBlocksByFlags(pPool, pActor->pSprites, arg, 1);
            break;
        case 0x0E:
            BattleFreeSpriteBlocksByFlags(pPool, pActor->pSprites, arg, 2);
            break;
        case 0x0F:
            BattleSetAnimState1();
            BattleReleaseBlockSlots(pPool);
            g_BattleBlockPoolStepPending = 0;
            break;
        case 0x10: {
            BattleMoveCommand *pEntry = BattleGetActorActionEntry(pActor, arg, &i);

            BattleApplySpriteAnimFrame(pActor->pSprites, pEntry);
            break;
        }
        case 0x11:
            pEntry = BattleGetActorActionEntry(pActor, arg, &i);
            param = *pScript++;
            if (i == 0) {
                u8 flags = param >> 8;

                func_800A2434(pPool, pActor->pSprites, pEntry, flags, (u8)param);
                result = -1;
                pActor->moveDistance = abs(pEntry->distance * (pActor->scale * pActor->pSprites->scale.vz >> 12) >> 12);
                BattleSetupActorMoveCommand(pActor, pEntry, flags);
            }
            break;
        case 0x12:
            pEntry = BattleGetActorActionEntry(pActor, arg, &i);
            param = *pScript++;
            if (i == 0) {
                BattleSetupSpriteKeyframeObjects(pPool, pActor->pSprites, pEntry, (u8)(param >> 8), (u8)param);
                result = -1;
                pActor->moveDistance = abs(pEntry->distance * (pActor->scale * pActor->pSprites->scale.vz >> 12) >> 12);
            }
            break;
        case 0x13:
            param = *pScript++;
            low = (u8)param;
            high = param >> 8;
            param = *pScript++;
            low2 = (u8)param;
            high2 = param >> 8;
            func_800A1CF4(pPool, pActor->pSprites, BattleGetActorActionEntry(pActor, low, &i), high2, arg, low2, high);
            result = -1;
            BattleClearActorCommand(pActor);
            break;
        case 0x14: {
            u8 sourceId;

            param = *pScript++;
            sourceId = param;
            high = param >> 8;
            high2 = BattleResolveTargetSlot(pActor, sourceId, &param);
            BattleResolveTargetSlot(pActor, arg, &param);
            low2 = pActor->commandCount;
            if (arg == 0xFD) {
                pActor->commandCount = 0;
            }
            for (i = 0; i < 13; i++) {
                if ((param >> i) & 1) {
                    if (sourceId == 0xFF) {
                        BattleAppendActorCommandBytes(g_BattleActors[i], g_BattleActors[i], pPool, high);
                    } else {
                        BattleAppendActorCommandBytes(g_BattleActors[i], g_BattleActors[high2], pPool, high);
                    }
                }
            }
            pActor->commandCount = low2;
            if (arg == 0xFD) {
                return;
            }
            break;
        }
        case 0x15: {
            BattleActor *pNew;
            BattleSprite *pNewSprites;

            param = *pScript++;
            for (i = 0x13; i < 0x1F; i++) {
                if (g_BattleActors[i] == NULL) {
                    pNew = HeapAlloc(sizeof(BattleActor), 1);
                    break;
                }
            }
            *pNew = *pActor;
            g_BattleActors[i] = pNew;
            pNew->blockTag = 0xFFFF;
            pNew->textureOffsetX = pNew->stepIndex = -1;
            pNew->frameTimer = 0;
            pNew->followTargetId = 0;
            pNew->parentActorSlot = 0xFF;
            pNew->hasSedsEntry1 = 0;
            pNew->pModelFile = 0;
            pNew->pModelSource = 0;
            pNew->depthShade = 0x6B;
            pNew->actionValue = 0;
            pNew->linkedActorSlot = pActor->actorSlot;
            pNew->actorSlot = i;
            pNew->numModelListEntries = 0;
            pNew->numTextures = 0;
            BattleAllocActorEntryArray(pNew);
            pNewSprites = HeapAlloc(pActor->pSprites->count * sizeof(BattleSprite), 1);
            pNew->pSprites = pNewSprites;
            for (i = 0; i < pActor->pSprites->count; i++) {
                pNewSprites[i] = pActor->pSprites[i];
                if (pActor->pSprites[i].pParent != NULL) {
                    pNewSprites[i].pParent =
                        &pNewSprites[((u32)pActor->pSprites[i].pParent - (u32)pActor->pSprites) / sizeof(BattleSprite)];
                }
                pNewSprites[i].isVisible = 0;
                pNewSprites[i].p70 = NULL;
                pNewSprites[i].p74 = NULL;
            }
            BattleFreeActorEntryAndChildren(pPool, param, pActor->pSprites, pNewSprites);
            if (arg != 0xFF) {
                BattleAppendActorCommandBytes(pNew, pNew, pPool, arg);
            }
            break;
        }
        case 0x16:
            BattleSpriteUpdatePartVisibility(pActor->pSprites, g_BattleActors[pActor->linkedActorSlot]->pSprites);
            func_800A9FF0(pActor->actorSlot);
            if (arg != 0xFF) {
                BattleAppendActorCommandBytes(g_BattleActors[pActor->linkedActorSlot],
                                              g_BattleActors[pActor->linkedActorSlot], pPool, arg);
            }
            return;
        case 0x17:
            func_800A9FF0(pActor->actorSlot);
            return;
        case 0x18: {
            BattleMoveCommand *pEntry = BattleGetActorActionEntry(pActor, arg, &i);

            BattleSetupActorMoveCommand(pActor, pEntry, *pScript++);
            break;
        }
        case 0x19:
            BattleClearActorCommand(pActor);
            break;
        case 0x1A: {
            RECT rect;
            s16 x;
            s16 y;
            s16 width;

            rect.x = *pScript++;
            rect.y = *pScript++;
            x = *pScript++;
            y = *pScript++;
            width = *pScript++;
            rect.w = (width + 1) / 2 * 2;
            rect.h = *pScript++;
            if (arg & 1) {
                if (pActor->textureOffsetX < 0) {
                    break;
                }
                rect.x += pActor->textureOffsetX;
                rect.y += pActor->textureOffsetY;
                x += pActor->textureOffsetX;
                y += pActor->textureOffsetY;
            }
            MoveImage(&rect, x, y);
            break;
        }
        case 0x1B:
            if (arg < pActor->numTextures) {
                Temp8 *pSource;
                MATRIX *pRows;
                s16 (*pInterpolate)(s16, s16, s16);
                s16 x0;
                s16 y0;
                s16 color0;
                s16 x1;
                s16 y1;
                s16 color1;
                s16 x;
                s16 y;

                param = *pScript++;
                if ((u8)param != 0xFF && (u8)param < pActor->numTextures) {
                    pSource = &pActor->pTextures[(u8)param];
                } else {
                    pSource = NULL;
                }
                high = param >> 8;
                pRows = NULL;
                if ((high & 0x7F) >= 4) {
                    pRows = g_BattleColorMatrix;
                }
                param = *pScript++;
                low2 = (u8)param;
                pInterpolate = BattleGetAngleOffsetFunction((u8)(param >> 8));
                x0 = *pScript++;
                y0 = *pScript++;
                color0 = *pScript++;
                x1 = *pScript++;
                y1 = *pScript++;
                color1 = *pScript++;
                x = *pScript++;
                y = *pScript++;
                if (high & 0x80) {
                    if (pActor->textureOffsetX < 0) {
                        pScript += 5;
                        break;
                    }
                    x += pActor->blendOffsetX;
                    y += pActor->blendOffsetY;
                    if ((low2 & 0xF) == 1) {
                        x0 += pActor->blendOffsetX;
                        y0 += pActor->blendOffsetY;
                    }
                    if ((low2 >> 4) == 1) {
                        x1 += pActor->blendOffsetX;
                        y1 += pActor->blendOffsetY;
                    }
                }
                func_800A3640(&pActor->pTextures[arg], pSource, high & 0x7F, low2 | 0x700, pRows, x0, y0, color0, x1,
                              y1, color1, x, y, *pScript++, *pScript++, *pScript++, *pScript++, *pScript++,
                              pInterpolate);
            } else {
                pScript += 15;
            }
            break;
        case 0x1C:
            if (arg < pActor->numTextures) {
                BattleFreeImageEntry(&pActor->pTextures[arg]);
            }
            break;
        case 0x1D: {
            u8 command;

            param = *pScript++;
            low = (u8)param;
            command = param >> 8;
            param = *pScript++;
            BattleModelQueueTransformCommand(pActor, pPool, &pActor->pSprites[arg], low, command, (u8)param, param >> 8,
                                             *pScript++, *pScript++, *pScript++, *pScript++, *pScript++, *pScript++,
                                             *pScript++);
            result = -1;
            break;
        }
        case 0x1E:
            pActor->useScaledMatrices = arg;
            break;
        case 0x1F: {
            BattleActor *pOther = g_BattleActors[(u8)BattleResolveTargetSlot(pSelf, arg, &param)];

            if (pOther != NULL) {
                pActor = pOther;
            }
            break;
        }
        case 0x20:
            if (result != -1) {
                if (result & 0x100) {
                    pScript = pStart;
                    isRunning = FALSE;
                }
            } else {
                pScript = pStart;
                isRunning = FALSE;
            }
            break;
        case 0x21:
            pActor->blockTag = arg;
            if (result != -1) {
                if (result & 1) {
                    pScript = pStart;
                    isRunning = FALSE;
                }
            } else {
                pScript = pStart;
                isRunning = FALSE;
            }
            break;
        case 0x22:
            if (result != -1) {
                param = *pScript++;
                if (arg == 0xFF) {
                    if (!(result & 0x400)) {
                        pScript = pStart;
                        isRunning = FALSE;
                    } else {
                        pActor->repeatCount++;
                        if (pActor->repeatCount < param) {
                            pScript = pStart;
                            isRunning = FALSE;
                        } else {
                            pActor->repeatCount = 0;
                        }
                    }
                } else {
                    pActor->blockTag = arg;
                    if (!(result & 4)) {
                        pScript = pStart;
                        isRunning = FALSE;
                    } else {
                        pActor->repeatCount++;
                        if (pActor->repeatCount < param) {
                            pScript = pStart;
                            isRunning = FALSE;
                        } else {
                            pActor->repeatCount = 0;
                        }
                    }
                }
            } else {
                pScript = pStart;
                isRunning = FALSE;
            }
            break;
        case 0x23:
            BattleSetModelNodeFlagRecursive(pActor, &pActor->pSprites[*pScript++], arg);
            break;
        case 0x24:
            if (pActor != NULL) {
                pActor->doUpdate = arg & 1;
            }
            break;
        case 0x25: {
            MATRIX identity;
            VECTOR delta;
            VECTOR axisX;
            VECTOR axisY;
            VECTOR axisZ;
            s16 axis[3];
            u16 x;
            u16 y;
            u16 z;

            param = *pScript++;
            high = param >> 8;
            BattleResolveTargetSlot(pActor, (u8)param, &param);
            x = *pScript++;
            y = *pScript++;
            z = *pScript++;
            for (i = 0; i < 13; i++) {
                if (((param >> i) & 1) && g_BattleActors[i] != NULL) {
                    g_BattleActors[i]->parentJointIndex = high;
                    g_BattleActors[i]->parentActorSlot = pActor->actorSlot;
                    g_BattleActors[i]->isAttached = arg & 2;
                    g_BattleActors[i]->skipGroundSnap = 1;
                    if (arg & 1) {
                        BattleSprite *pJoint = &pActor->pSprites[high];

                        SetRotMatrix(&pJoint->globalTransform);
                        identity.t[0] = 0;
                        identity.t[1] = 0;
                        identity.t[2] = 0;
                        SetTransMatrix(&identity);
                        axis[0] = 0x1000;
                        axis[1] = 0;
                        axis[2] = 0;
                        gte_ldv0(axis);
                        gte_mvmva(1, 0, 0, 0, 0);
                        gte_stlvnl(&axisX);
                        axis[0] = 0;
                        axis[1] = 0x1000;
                        gte_ldv0(axis);
                        gte_mvmva(1, 0, 0, 0, 0);
                        gte_stlvnl(&axisY);
                        axis[1] = 0;
                        axis[2] = 0x1000;
                        gte_ldv0(axis);
                        gte_mvmva(1, 0, 0, 0, 0);
                        gte_stlvnl(&axisZ);
                        delta.vx = g_BattleActors[i]->pSprites->pos[0] - pJoint->globalTransform.t[0];
                        delta.vy = g_BattleActors[i]->pSprites->pos[1] - pJoint->globalTransform.t[1];
                        delta.vz = g_BattleActors[i]->pSprites->pos[2] - pJoint->globalTransform.t[2];
                        g_BattleActors[i]->attachOffsetX =
                            BattleComputeScaledSine((s32 *)&delta, &axisY, &axisZ, pActor->scale);
                        g_BattleActors[i]->attachOffsetY =
                            BattleComputeScaledSine((s32 *)&delta, &axisZ, &axisX, pActor->scale);
                        g_BattleActors[i]->attachOffsetZ =
                            BattleComputeScaledSine((s32 *)&delta, &axisX, &axisY, pActor->scale);
                    } else {
                        g_BattleActors[i]->attachOffsetX = x;
                        g_BattleActors[i]->attachOffsetY = y;
                        g_BattleActors[i]->attachOffsetZ = z;
                    }
                }
            }
            break;
        }
        case 0x26:
            BattleResolveTargetSlot(pActor, arg, &param);
            for (i = 0; i < 13; i++) {
                if (((param >> i) & 1) && g_BattleActors[i] != NULL) {
                    g_BattleActors[i]->parentActorSlot = 0xFF;
                }
            }
            break;
        case 0x27:
            if (pActor->useScaledMatrices != 0) {
                BattleUpdateScaledSpriteTransforms(pActor->pSprites, pActor->scale);
            } else {
                BattleUpdateSpriteTransforms(pActor->pSprites, pActor->scale);
            }
            break;
        case 0x28:
        case 0x29: {
            s32 distance = BattleGetActorSpriteDistance(pActor);
            s32 hasReached;
            BattleSprite *pSprite;

            if (pActor->moveDistance == 0) {
                pActor->moveDistance = 1;
            }
            distance /= pActor->moveDistance;
            param = *pScript++;
            high = param >> 8;
            hasReached = FALSE;
            pSprite = &pActor->pSprites[(u8)param];
            if (pSprite->p70 != NULL) {
                hasReached = pSprite->p70->curFrame == high;
            } else if (pSprite->p74 != NULL && pSprite->p74->curFrame == high) {
                hasReached = TRUE;
            }
            if (hasReached) {
                if (opcode == 0x28) {
                    if (distance >= arg) {
                        pScript = pStart;
                        isRunning = FALSE;
                    }
                } else if (distance < arg) {
                    pScript = pStart;
                    isRunning = FALSE;
                }
            } else {
                pScript = pStart;
                isRunning = FALSE;
            }
            break;
        }
        case 0x2A:
            if (BattleGetActorSpriteDistance(pActor) >= pActor->moveDistance) {
                pScript = pStart;
                isRunning = FALSE;
            }
            break;
        case 0x2B:
            if (BattleGetActorSpriteDistance(pActor) <= pActor->moveDistance) {
                pScript = pStart;
                isRunning = FALSE;
            }
            break;
        case 0x2C:
        case 0x2D: {
            s32 dx = *pScript++ - pActor->pSprites->pos[0];
            s32 dy = *pScript++ - pActor->pSprites->pos[1];
            s32 dz = *pScript++ - pActor->pSprites->pos[2];
            s32 distance = SquareRoot0(dx * dx + dy * dy + dz * dz);

            if (opcode == 0x2C) {
                if (distance >= pActor->moveDistance) {
                    pScript = pStart;
                    isRunning = FALSE;
                }
            } else if (pActor->moveDistance >= distance) {
                pScript = pStart;
                isRunning = FALSE;
            }
            break;
        }
        case 0x2E:
            pActor->arrivalDistance = pActor->moveDistance;
            param = *pScript++;
            if (arg != 0) {
                pActor->pArrivalScript = (s32)pStart + param;
            } else {
                pActor->pArrivalScript = 0;
            }
            break;
        case 0x2F:
            if (BattleGetAdjustedWaitCountdown() != 0) {
                pScript = pStart;
                isRunning = FALSE;
            }
            break;
        case 0x30:
            *pScript++ = 0;
            break;
        case 0x31: {
            s16 *pLoop;

            param = *pScript++;
            pLoop = (s16 *)((s32)pStart + param);
            param = *pLoop++;
            high = param >> 8;
            param = *pLoop + 1;
            *pLoop++ = param;
            if (param < high) {
                pScript = pLoop;
            }
            break;
        }
        case 0x32:
            param = *pScript;
            pScript = (s16 *)((s32)pStart + param);
            break;
        case 0x33:
            param = *pScript++;
            if (g_BattleStageIndex != 0) {
                pScript = (s16 *)((s32)pStart + param);
            }
            break;
        case 0x34:
            param = *pScript++;
            if (pActor->unk22 == 0) {
                pScript = (s16 *)((s32)pStart + param);
            }
            break;
        case 0x35:
            param = *pScript++;
            if (rand() >= 0x4000) {
                pScript = (s16 *)((s32)pStart + param);
            }
            break;
        case 0x36:
            pActor->waitTimer = 0;
            pActor->waitFrames = *pScript++;
            param = *pScript++;
            if (arg != 0) {
                pActor->pWaitScript = (s32)pStart + param;
            } else {
                pActor->pWaitScript = 0;
            }
            break;
        case 0x37:
            param = *pScript++;
            if (arg != 0) {
                pActor->pGroundScript = (s32)pStart + param;
            } else {
                pActor->pGroundScript = 0;
            }
            break;
        case 0x38:
            param = *pScript++;
            BattleQueueSpriteCommandToPoint(pPool, pActor->pSprites, 0, arg, (u8)param, (u8)(param >> 8), pActor->posX,
                                            pActor->posY, pActor->posZ);
            break;
        case 0x39:
            param = *pScript++;
            BattleQueueSpriteCommandToPoint(pPool, pActor->pSprites, 1, arg, (u8)param, (u8)(param >> 8), pActor->posX,
                                            pActor->posY, pActor->posZ);
            break;
        case 0x3A:
            if (BattleGetQueuedCommandCode(2) == 0xFE || pActor->unk22 == 0 || pActor->unk35 != 0) {
                if (BattleGetAdjustedWaitCountdown() != 0) {
                    pScript = pStart;
                    isRunning = FALSE;
                }
            }
            break;
        case 0x3B:
            param = *pScript++;
            if ((g_BattleSlotFlag8000Mask >> pActor->actorSlot) & 1) {
                pScript = (s16 *)((s32)pStart + param);
            }
            break;
        case 0x3C:
            param = *pScript++;
            low = (u8)param;
            high = param >> 8;
            SoundFadeElementVolumeById(low + BattleGetSoundBankId(pActor, arg), 0, high);
            break;
        case 0x3D:
            param = pActor->commandCount;
            if (param >= 2) {
                for (i = 1; i < param; i++) {
                    if (pActor->commandArgs[i + 1] == arg) {
                        goto runQueuedCommands;
                    }
                }
            }
            break;
        case 0x3E:
            low = TRUE;
            for (i = 0; i < 13; i++) {
                if ((g_BattleCommandActorMask >> i) & 1) {
                    switch (g_BattleActorCommandIds[g_BattleCommandRowIndex - 1].unk00[i]) {
                    case 0:
                    case 1:
                        high = 0;
                        break;
                    case 2:
                    case 3:
                    case 5:
                        high = 5;
                        break;
                    default:
                        high = 4;
                        break;
                    }
                    if (high != arg && arg < 8) {
                        low = FALSE;
                    }
                    if (arg == 8 && (g_BattleActors[i] == NULL || !(g_BattleActors[i]->flags4A & 2))) {
                        low = FALSE;
                    }
                }
            }
            param = *pScript++;
            if (low) {
                pScript = (s16 *)((s32)pStart + param);
            }
            break;
        case 0x3F:
            BattleUpdateActorSlotsIfStateExists();
            break;
        case 0x40: {
            s16 x = *pScript++;
            s16 y = *pScript++;
            s16 z = *pScript++;

            BattleQueueSpriteRotationTween(pPool, pActor->pSprites, arg, x, y, z);
            result = -1;
            break;
        }
        case 0x41: {
            s16 x = pActor->pSprites->rot[0] + *pScript++;
            s16 y = pActor->pSprites->rot[1] + *pScript++;
            s16 z = pActor->pSprites->rot[2] + *pScript++;

            BattleQueueSpriteRotationTween(pPool, pActor->pSprites, arg, x, y, z);
            result = -1;
            break;
        }
        case 0x42:
        case 0x43: {
            s32 dx = pActor->posX - pActor->pSprites->pos[0];
            s32 dy = pActor->posY - pActor->pSprites->pos[1];
            s32 dz = pActor->posZ - pActor->pSprites->pos[2];
            s16 pitch;
            s16 yaw;
            s16 roll;

            if (opcode == 0x43) {
                pitch = 0;
                dy = 0;
            } else {
                pitch = ratan2(dy, SquareRoot0(dx * dx + dz * dz));
            }
            yaw = ratan2(-dx, -dz);
            roll = 0;
            if (dx != 0 || dy != 0 || dz != 0) {
                BattleQueueSpriteRotationTween(pPool, pActor->pSprites, arg, pitch, yaw, roll);
                result = -1;
            }
            break;
        }
        case 0x44:
            pActor->rotOffset[0] = *pScript++;
            pActor->rotOffset[1] = *pScript++;
            pActor->rotOffset[2] = *pScript++;
            break;
        case 0x45:
            pActor->rotOffset[0] += *pScript++;
            pActor->rotOffset[1] += *pScript++;
            pActor->rotOffset[2] += *pScript++;
            break;
        case 0x46:
            pActor->rotStep[0] = *pScript++;
            pActor->rotStep[1] = *pScript++;
            pActor->rotStep[2] = *pScript++;
            break;
        case 0x47:
            pActor->rotStep[0] += *pScript++;
            pActor->rotStep[1] += *pScript++;
            pActor->rotStep[2] += *pScript++;
            break;
        case 0x48:
            pActor->skipGroundSnap = arg;
            break;
        case 0x49:
            pActor->pSprites->pos[0] = *pScript++;
            pActor->pSprites->pos[1] = *pScript++;
            pActor->pSprites->pos[2] = *pScript++;
            break;
        case 0x4A:
            if (arg == 0xFB) {
                s32 dx = pActor->pSprites->pos[0] - pActor->posX;
                s32 dy = pActor->pSprites->pos[1] - pActor->posY;
                s32 dz = pActor->pSprites->pos[2] - pActor->posZ;
                s32 distance = SquareRoot0(dx * dx + dy * dy + dz * dz) + 1;

                pActor->pSprites->pos[0] = pActor->posX + dx * pActor->moveDistance / distance;
                pActor->pSprites->pos[1] = pActor->posY + dy * pActor->moveDistance / distance;
                pActor->pSprites->pos[2] = pActor->posZ + dz * pActor->moveDistance / distance;
            } else {
                u8 slot = BattleResolveTargetSlot(pActor, arg, &param);

                pActor->pSprites->pos[0] = g_BattleSlotPositions[slot].x;
                pActor->pSprites->pos[2] = g_BattleSlotPositions[slot].z;
            }
            break;
        case 0x4B:
            pActor->posOffset[0] = *pScript++;
            pActor->posOffset[1] = *pScript++;
            pActor->posOffset[2] = *pScript++;
            break;
        case 0x4C:
            pActor->posOffset[0] += *pScript++;
            pActor->posOffset[1] += *pScript++;
            pActor->posOffset[2] += *pScript++;
            break;
        case 0x4D:
            pActor->posStep[0] = *pScript++;
            pActor->posStep[1] = *pScript++;
            pActor->posStep[2] = *pScript++;
            break;
        case 0x4E:
            pActor->posStep[0] += *pScript++;
            pActor->posStep[1] += *pScript++;
            pActor->posStep[2] += *pScript++;
            break;
        case 0x4F: {
            s32 dx = pActor->posX - pActor->pSprites->pos[0];
            s32 dy = pActor->posY - pActor->pSprites->pos[1];
            s32 dz = pActor->posZ - pActor->pSprites->pos[2];

            if (arg == 0) {
                arg = 1;
            }
            pActor->posOffset[2] = (SquareRoot0(dx * dx + dy * dy + dz * dz) / arg << 12) /
                                   (pActor->scale * pActor->pSprites->scale.vz >> 12) / 2;
            if (((ratan2(-dx, -dz) - (u16)pActor->pSprites->rot[1] + 0x400) & 0xFFF) < 0x800) {
                pActor->posOffset[2] = -pActor->posOffset[2];
            }
            break;
        }
        case 0x50:
            pActor->followTargetId = 0;
            pActor->posX = *pScript++;
            pActor->posY = *pScript++;
            pActor->posZ = *pScript++;
            break;
        case 0x51: {
            u8 slot;

            pActor->followTargetId = 0;
            slot = BattleResolveTargetSlot(pActor, arg, &param);
            pActor->posX = g_BattleSlotPositions[slot].x;
            pActor->posY = g_BattleSlotPositions[slot].y;
            pActor->posZ = g_BattleSlotPositions[slot].z;
            break;
        }
        case 0x52:
            pActor->followTargetId = arg;
            pActor->followJointIndex = *pScript++;
            pActor->localX = *pScript++;
            pActor->localY = *pScript++;
            pActor->localZ = *pScript++;
            if (arg != 0) {
                func_800AEF68(pActor);
            }
            break;
        case 0x53: {
            VECTOR pointHit;
            SVECTOR point;

            point.vx = pActor->posX;
            point.vy = 0;
            point.vz = pActor->posZ;
            BattleProjectPointOntoIndexedTriangle(&point, BattleFindTriangleContainingPoint(&point), &pointHit);
            pActor->posY = point.vy;
            break;
        }
        case 0x54:
            pActor->moveDistance = *pScript++ * (pActor->scale * pActor->pSprites->scale.vz >> 12) >> 12;
            break;
        case 0x55:
            pActor->moveDistance += *pScript++ * (pActor->scale * pActor->pSprites->scale.vz >> 12) >> 12;
            break;
        case 0x56:
            pActor->moveDistance += *pScript++;
            break;
        case 0x57:
            i = (u8)BattleResolveTargetSlot(pActor, arg, &param);
            pActor->moveDistance += BattleGetActorRadius(i);
            break;
        case 0x58:
            pActor->followTargetId = arg;
            pActor->followJointIndex = 0;
            pActor->localX = 0;
            pActor->localY = 0;
            pActor->localZ = 0;
            if (arg != 0) {
                func_800AEF68(pActor);
            }
            break;
        case 0x59:
            pActor->followTargetId = 0;
            pActor->posX = g_BattleStageData->points[arg].second.x;
            pActor->posY = g_BattleStageData->points[arg].second.y;
            pActor->posZ = g_BattleStageData->points[arg].second.z;
            break;
        case 0x5A:
            pActor->followTargetId = 0;
            pActor->posX = g_BattleStageData->points[arg].first.x;
            pActor->posY = g_BattleStageData->points[arg].first.y;
            pActor->posZ = g_BattleStageData->points[arg].first.z;
            break;
        case 0x5B:
            param = pActor->commandCount;
            if (arg != 1 || param < 2) {
                pActor->commandCount = arg;
                if (arg == 2) {
                runQueuedCommands:
                    pActor->commandCount = 0;
                    if (param >= 2) {
                        for (i = 1; i < param; i++) {
                            BattleAppendActorCommandBytes(pActor, g_BattleActors[pActor->commands[i + 1]], pPool,
                                                          pActor->commandArgs[i + 1]);
                        }
                        return;
                    }
                }
            }
            break;
        case 0x5C:
            param = *pScript++;
            if (pActor->posX == pActor->pSprites->pos[0] && pActor->posY == pActor->pSprites->pos[1] &&
                pActor->posZ == pActor->pSprites->pos[2]) {
                pScript = (s16 *)((s32)pStart + param);
            }
            break;
        case 0x5D:
            param = *pScript++;
            pActor->pSprites[param].scale.pad = arg;
            break;
        case 0x5E:
            param = *pScript++;
            pActor->scale = param;
            break;
        case 0x5F:
            param = *pScript++;
            pActor->flags4A = param;
            break;
        case 0x60: {
            u8 area = g_BattleSlotRecords[pActor->actorSlot][0];

            pActor->posX = (g_BattleStageData->areas[area].x0 + g_BattleStageData->areas[area].x1) >> 1;
            pActor->posY = 0;
            pActor->posZ = (g_BattleStageData->areas[area].z0 + g_BattleStageData->areas[area].z1) >> 1;
            break;
        }
        case 0x61:
            param = *pScript++;
            if (BattleIsCharSlot18InUse(pActor->actorSlot) != 0) {
                pScript = (s16 *)((s32)pStart + param);
            }
            break;
        case 0x62:
            BattleApplyNodeOffset(pActor, &pActor->pSprites[*pScript++], arg, *pScript++, *pScript++, *pScript++);
            break;
        case 0x63:
            param = *pScript++;
            pActor->stepIndex = 0;
            pActor->stepCount = -1;
            pActor->pointIndex = 0;
            pActor->pointCount = arg;
            pActor->pPointCursor = (mem_addr)pScript;
            pScript = (s16 *)((s32)pStart + param);
            break;
        case 0x64:
            pActor->swingOffsetY = *pScript++;
            break;
        case 0x65:
        case 0x66: {
            s16 x;
            s16 y;
            s16 z;
            s16 dx;
            s16 dz;
            s16 kind;
            s16 pointY;

            param = *pScript++;
            low = (u8)param;
            high = param >> 8;
            param = *pScript++;
            low2 = (u8)param;
            high2 = param >> 8;
            if (opcode == 0x65) {
                x = g_BattleSlotVectorsB.vx;
                y = g_BattleSlotVectorsB.vy;
                z = g_BattleSlotVectorsB.vz;
            } else {
                x = g_BattleSlotVectors.vx;
                y = g_BattleSlotVectors.vy;
                z = g_BattleSlotVectors.vz;
            }
            dx = (u8)BattleResolveTargetSlot(pActor, high, &pointY);
            kind = 2;
            pointY = *pScript++;
            if (high == 0xF6) {
                dx = pActor->posX;
                pointY += pActor->posY;
                dz = pActor->posZ;
            } else if (high == 0xF5) {
                dx = g_BattleStageData->points[low2].first.x;
                pointY += g_BattleStageData->points[low2].first.y;
                dz = g_BattleStageData->points[low2].first.z;
            } else if (high == 0xF4) {
                dx = g_BattleStageData->points[low2].second.x;
                pointY += g_BattleStageData->points[low2].second.y;
                dz = g_BattleStageData->points[low2].second.z;
            } else if (g_BattleActors[dx] != NULL) {
                pointY = BattleGetActorHeight(dx) * pointY / 4096;
                kind = 0;
                dz = -1;
                if (high == 0xF9) {
                    for (dz = 0; dz < 13; dz++) {
                        if ((g_BattleCommandActorMask >> dz) & 1) {
                            break;
                        }
                    }
                }
            } else {
                pointY = pointY / 64;
                kind = 0;
                dz = -1;
            }
            BattleSetBlockSlotCommand(pPool, opcode - 0x5E, arg + kind, low, x, y, z, dx, pointY, dz, high2);
            break;
        }
        case 0x67: {
            s16 delta;
            s16 base;
            s16 start;
            s16 end;

            param = *pScript++;
            low = (u8)param;
            high = param >> 8;
            param = *pScript++;
            low2 = (u8)param;
            high2 = param >> 8;
            delta = *pScript++;
            param = *pScript++;
            if (arg & 0x20) {
                base = 0;
            } else {
                base = pActor->pSprites->rot[1];
            }
            arg &= 0x1F;
            if (high == 0) {
                start = D_800C3B90 & 0xFFF;
            } else if (high == 1) {
                start = D_800C3BA0 & 0xFFF;
            } else if (high == 2) {
                start = D_800C3B94 & 0xFFF;
            } else {
                if (high == 3) {
                    start = D_800C3B98;
                } else if (high == 4) {
                    start = D_800C3BA4;
                } else if (high == 5) {
                    start = D_800C3BA8;
                } else if (high == 6) {
                    start = D_800C3B9C;
                }
                delta = delta * g_BattleStageData->distanceScale >> 12;
                param = param * g_BattleStageData->distanceScale >> 12;
            }
            if (low2 & 0x20) {
                end = start;
                start = end + delta;
            } else {
                if (high < 2) {
                    start = (delta + base) & 0xFFF;
                } else if (high < 3) {
                    start = delta & 0xFFF;
                } else {
                    start = delta;
                }
                end = start;
            }
            if (low2 & 0x40) {
                end += param;
            } else if (high < 3) {
                s16 origin;
                s16 turn;

                if (high < 2) {
                    origin = (delta + base) & 0xFFF;
                } else {
                    origin = delta & 0xFFF;
                }
                turn = (param - delta) & 0xFFF;
                end = turn;
                if (turn >= 0x800) {
                    end = turn | 0xF000;
                }
                end += origin;
            } else {
                end = param;
            }
            BattleSetBlockSlotCommand(pPool, high, arg + 2, low, start, 0, 0, end, 0, 0, high2);
            break;
        }
        case 0x68: {
            s32 dx = g_BattleSlotVectorsB.vx - g_BattleSlotVectors.vx;
            s32 dz = g_BattleSlotVectorsB.vz - g_BattleSlotVectors.vz;

            BattleReleaseBlockSlots(pPool);
            BattleSetAnimState4();
            g_BattleBlockPoolStepPending = 1;
            D_800C3B84 = 0xFF;
            D_800C3BA0 = D_800C3B90 = ratan2(dx, dz) & 0xFFF;
            D_800C3B94 = 0;
            D_800C3B98 = 0;
            D_800C3B9C = 0;
            D_800C3B8C = 0;
            D_800C3BA8 = 0;
            D_800C3BA4 = 0;
            break;
        }
        case 0x69:
            if (D_800C3B84 != 0xFF) {
                if (D_800C3B88 & 1) {
                    pScript = pStart;
                    isRunning = FALSE;
                } else {
                    D_800C3B84 = 0xFF;
                }
            } else {
                D_800C3B84 = arg;
                pScript = pStart;
                isRunning = FALSE;
            }
            break;
        case 0x6A:
            D_800C3B8C = 1;
            break;
        case 0x6B:
            param = *pScript++;
            pActor->pSprites[param].rotDirection = arg;
            break;
        case 0x6C:
            if (ArchiveDataSync() != 0) {
                pScript = pStart;
                isRunning = FALSE;
            }
            break;
        case 0x6D:
            pActor->isBusy = arg & 1;
            break;
        case 0x6E: {
            u8 slot;

            slot = BattleResolveTargetSlot(pActor, arg, &param);
            param = *pScript++;
            if (g_BattleActors[slot] != NULL && g_BattleActors[slot]->isBusy == (param & 1)) {
                pScript = pStart;
                isRunning = FALSE;
            }
            break;
        }
        case 0x6F:
            if (arg != 0) {
                pActor->savedActorMask = g_BattleCommandActorMask;
            } else {
                pActor->savedActorMask = -1;
            }
            break;
        case 0x70:
            param = *pScript++;
            if (pActor->savedActorMask == g_BattleCommandActorMask) {
                pScript = (s16 *)((s32)pStart + param);
                isRunning = FALSE;
            }
            break;
        case 0x71:
            param = *pScript++;
            if (arg == 0) {
                D_800D39E4 = param;
            }
            break;
        case 0x72:
            if (g_BattleStageLoadQueued == 0) {
                pScript = pStart;
            }
            isRunning = FALSE;
            break;
        case 0x73:
            isRunning = FALSE;
            BattleRequestStageLoad(D_800D39E4);
            break;
        case 0x74:
            BattleTickCountersAndFreeUnitSlot();
            return;
        case 0x75:
            param = *pScript++;
            if ((ratan2(pActor->pSprites->pos[0] - pActor->posX, pActor->pSprites->pos[2] - pActor->posZ) & 0xFFF) ==
                (pActor->pSprites->rot[1] & 0xFFF)) {
                pScript = (s16 *)((s32)pStart + param);
            }
            break;
        default:
            pScript--;
            isRunning = FALSE;
            break;
        }
    }
    pActor->actionValue = (s32)pScript;
    if (tickState != 0) {
        BattleIncrementStateTimer();
    }
}
#endif
void BattleQueueSpriteRotationTween(u8 *pPool, BattleSprite *pSprite, s32 arg2, s32 arg3, s32 arg4, s32 arg5) {
    BattleBlock *pNode;

    if (arg2 < 2) {
        pSprite->rot[0] = arg3;
        pSprite->rot[1] = arg4;
        pSprite->rot[2] = arg5;
        pSprite->doRotate = 1;
    } else if (pSprite->rot[0] != arg3 || pSprite->rot[1] != arg4 ||
               pSprite->rot[2] != arg5) {
        if (pSprite->p70 == NULL) {
            pNode = BattleAllocBlock(pPool);
        } else {
            pNode = pSprite->p70;
        }
        if (pNode != NULL) {
            pNode->inUse = 1;
            pNode->opcode = 3;
            pNode->flags = 0;
            pNode->tag = 0xFE;
            pNode->startX = pSprite->rot[0];
            pNode->startY = pSprite->rot[1];
            pNode->startZ = pSprite->rot[2];
            arg3 = (arg3 - pSprite->rot[0]) & 0xFFF;
            if (arg3 >= 0x800) {
                arg3 -= 0x1000;
            }
            pNode->targetX = arg3;
            arg4 = (arg4 - pSprite->rot[1]) & 0xFFF;
            if (arg4 >= 0x800) {
                arg4 -= 0x1000;
            }
            pNode->targetY = arg4;
            arg5 = (arg5 - pSprite->rot[2]) & 0xFFF;
            if (arg5 >= 0x800) {
                arg5 -= 0x1000;
            }
            pNode->targetZ = arg5;
            pNode->curFrame = 0;
            pNode->endFrame = arg2;
            pSprite->p70 = pNode;
        }
    }
}
void BattleQueueSpriteCommandToPoint(u8 *pPool, BattleSprite *pSprite, s32 arg2, s32 arg3, s32 arg4,
                                     s32 arg5, s32 arg6, s32 arg7, s32 arg8) {
    BattleBlock *pNode;
    s32 dx;
    s32 dy;
    s32 dz;

    if (pSprite->p70 == NULL) {
        pNode = BattleAllocBlock(pPool);
    } else {
        pNode = pSprite->p70;
    }
    if (pNode != NULL) {
        pNode->inUse = 1;
        pNode->opcode = arg2 + 7;
        pNode->flags = 0;
        pNode->tag = 0xFE;
        dx = arg6 - pSprite->pos[0];
        dy = arg7 - pSprite->pos[1];
        dz = arg8 - pSprite->pos[2];
        pNode->startX = SquareRoot0(dx * dx + dy * dy + dz * dz) + 1;
        pNode->startY = arg3;
        pNode->startZ = arg4;
        pNode->targetX = arg6;
        pNode->targetY = arg7;
        pNode->targetZ = arg8;
        pNode->curFrame = 0;
        pNode->endFrame = arg5;
        pSprite->p70 = pNode;
    }
}
void BattleSetupActorMoveCommand(BattleActor *pActor, BattleMoveCommand *pCommand, s32 arg2) {
    if (pCommand->pointCount != 0) {
        pActor->stepIndex = 0;
        if (arg2 != 0) {
            pActor->stepCount = pCommand->stepCount;
        } else {
            pActor->stepCount = -1;
        }
        pActor->pointIndex = 0;
        pActor->pointCount = pCommand->pointCount;
        pActor->pPointCursor = (mem_addr)pCommand + pCommand->pointListOffset;
        pActor->pPointList = pActor->pPointCursor;
    } else {
        pActor->stepIndex = -1;
    }
}
s32 BattleGetSoundBankId(BattleActor *pActor, s32 arg1) {
    Temp8 *pBank;

    if (arg1 == 0) {
        return g_BattleSoundBankMain->angle << 16;
    }
    if (arg1 == 1) {
        pBank = ((Temp8 *)pActor->pSoundBank1)->pStartPixels;
        return pBank->angle << 16;
    }
    if (arg1 == 2) {
        pBank = ((Temp8 *)pActor->pSoundBank2)->pStartPixels;
        return pBank->angle << 16;
    }
    if (arg1 == 3) {
        return g_BattleSoundBankSecondary->angle << 16;
    }
}
// The commands of an actor's step script, the list BattleSetupActorMoveCommand installs and
// func_800AE2A4 runs. Every one opens with the step it belongs to and its opcode; the opcode
// decides the length.
typedef struct {
    /* 0x0 */ s16 step; // run while BattleActor.stepIndex equals it
    /* 0x2 */ u8 opcode;
    /* 0x3 */ u8 index;
    /* 0x4 */ u8 enable; // most opcodes release or switch off entry `index` when this is 0
    /* 0x5 */ u8 unk5;
} BattleStepHeader; // Size: 0x6

// Opcode 1: start one of the actor's sprite animations at a point of its model.
typedef struct {
    /* 0x00 */ s16 step;
    /* 0x02 */ u8 opcode;
    /* 0x03 */ u8 animIndex;
    /* 0x04 */ u8 targetFlags; // the BattleTestActorCommandMask bits; 0x80 places it on the first actor in the mask
    /* 0x05 */ u8 partIndex;
    /* 0x06 */ u16 offsetX;
    /* 0x08 */ u16 offsetY;
    /* 0x0A */ u16 offsetZ;
    /* 0x0C */ u8 groundMode; // low 7 bits: 1 = the actor's ground height, 2 = the stage's point
    /* 0x0D */ u8 isDirectionAbsolute;
    /* 0x0E */ s16 direction;
    /* 0x10 */ s16 scale;
    /* 0x12 */ u8 useSecondPackage;
    /* 0x13 */ u8 unk13;
} BattleStepAnimCommand; // Size: 0x14

// Opcode 2: set up one of the g_BattlePartSlots lights.
typedef struct {
    /* 0x00 */ s16 step;
    /* 0x02 */ u8 opcode;
    /* 0x03 */ u8 index;
    /* 0x04 */ u8 enable;
    /* 0x05 */ u8 isDetached;
    /* 0x06 */ u8 jointIndex;
    /* 0x07 */ u8 red;
    /* 0x08 */ u8 green;
    /* 0x09 */ u8 blue;
    /* 0x0A */ u16 x;
    /* 0x0C */ u16 y;
    /* 0x0E */ u16 z;
    /* 0x10 */ u16 strength;
} BattleStepLightCommand; // Size: 0x12

// Opcodes 3 and 4: start a sprite trail (BattleSetupPositionTween).
typedef struct {
    /* 0x00 */ s16 step;
    /* 0x02 */ u8 opcode;
    /* 0x03 */ u8 index;
    /* 0x04 */ u8 enable;
    /* 0x05 */ u8 spriteIndex;
    /* 0x06 */ u8 count;
    /* 0x07 */ u8 divisor;
    /* 0x08 */ u8 startColor[3];
    /* 0x0B */ u8 endColor[3];
    /* 0x0E */ s16 start[3];
    /* 0x14 */ s16 end[3];
    /* 0x1A */ u8 semiTrans;
    /* 0x1B */ u8 unk1B;
} BattleStepTrailCommand; // Size: 0x1C

// Opcode 5: play one or two sound effects.
typedef struct {
    /* 0x0 */ s16 step;
    /* 0x2 */ u8 opcode;
    /* 0x3 */ u8 sound;
    /* 0x4 */ u8 targetFlags;
    /* 0x5 */ u8 bank;
    /* 0x6 */ u8 secondSound; // 0 = none
    /* 0x7 */ u8 stageMode;
} BattleStepSoundCommand; // Size: 0x8

// Opcode 8: queue an action on every actor the command hits, by the result it got.
typedef struct {
    /* 0x0 */ s16 step;
    /* 0x2 */ u8 opcode;
    /* 0x3 */ u8 targetFlags;
    /* 0x4 */ u8 useActorTable;
    /* 0x5 */ u8 hitAction;
    /* 0x6 */ u8 alternateHitAction; // instead of hitAction for an actor with flags4A bit 2
    /* 0x7 */ u8 result5Action;
    /* 0x8 */ u8 result4Action;
    /* 0x9 */ u8 result2Action;
} BattleStepReactionCommand; // Size: 0xA

// Opcode 9: start a texture blend (func_800A3640).
typedef struct {
    /* 0x00 */ s16 step;
    /* 0x02 */ u8 opcode;
    /* 0x03 */ u8 index;
    /* 0x04 */ u8 enable;
    /* 0x05 */ u8 sourceIndex; // 0xFF = none
    /* 0x06 */ u8 mode; // bit 7: add the actor's blend offset
    /* 0x07 */ u8 interpolation;
    /* 0x08 */ u16 x0;
    /* 0x0A */ u16 y0;
    /* 0x0C */ u16 x1;
    /* 0x0E */ u16 y1;
    /* 0x10 */ u16 color1;
    /* 0x12 */ u8 effects;
    /* 0x13 */ u8 width;
    /* 0x14 */ u8 height;
    /* 0x15 */ u8 unk15;
    /* 0x16 */ s16 angleStep;
    /* 0x18 */ s16 divisor;
    /* 0x1A */ s16 offset;
} BattleStepTextureCommand; // Size: 0x1C

typedef union {
    BattleStepHeader header;
    BattleStepAnimCommand anim;
    BattleStepLightCommand light;
    BattleStepTrailCommand trail;
    BattleStepSoundCommand sound;
    BattleStepReactionCommand reaction;
    BattleStepTextureCommand texture;
} BattleStepCommand;

typedef struct {
    /* 0x000 */ u8 fileCount;
    /* 0x001 */ u8 animIndexBase[0x16F]; // 1-based animation index of each of the slot's files
} BattleSlotFiles; // Size: 0x170

// One entry of the battle part-slot table: misc21's BattlePartSlot with the part it hangs off.
typedef struct {
    /* 0x00 */ u16 x;
    /* 0x02 */ u16 y;
    /* 0x04 */ u16 z;
    /* 0x06 */ s16 inUse;
    /* 0x08 */ u16 offsetX;
    /* 0x0A */ u16 offsetY;
    /* 0x0C */ u16 offsetZ;
    /* 0x0E */ u16 unk0E;
    /* 0x10 */ s16 actorSlot;
    /* 0x12 */ s16 jointIndex;
} BattlePartSlot; // Size: 0x14

extern BattleSlotFiles g_BattleSlotFileCount[];
extern BattlePartSlot g_BattlePartSlots[];
extern u8 g_BattleSpritePool[];
extern SpriteAnimPackage g_SpriteAnimPackageDirs5;
extern s32 BattleTestActorCommandMask(s32 arg0, s32 arg1);
extern void BattleCreateModelPartTask(void *pAnimFile, s32 animIndex, void *pOffset, s16 direction, s16 scale,
                                      BattleStepAnimCommand *pInfo, BattleActor *pModel);
extern void BattleStoreMinusOneS16(BattleActorEntry *pEntry, void *arg1);
extern s32 BattleSetupPositionTween(BattleActorEntry *pEntry, void *pPool, s16 spriteIndex, s32 project3D, s16 count,
                                    u16 divisor, u8 a, u8 b, u8 c, u8 d, u8 e, u8 f, s16 x0, s16 y0, s16 z0,
                                    s16 x1, s16 y1, s16 z1, u16 semiTrans);
extern void SoundPlaySoundEffectOnFreePair(s32 sound);
extern void SoundSetElementVolumeById(s32 sound, s32 volume);
extern void BattleQueueActorCommandPreservingSelection(u16 slot, u16 mask, s32 action);

void func_800AE2A4(BattleActor *pActor, u8 *arg1, u8 *arg2) {
    BattleStepCommand *pCommand;
    SVECTOR vec;
    s32 mac[4];
    s32 projected[4];

    if (pActor->stepIndex < 0) {
        return;
    }
    while (pActor->pointIndex < pActor->pointCount) {
        pCommand = (BattleStepCommand *)pActor->pPointCursor;
        if (pActor->stepIndex != pCommand->header.step) {
            break;
        }
        switch (pCommand->header.opcode) {
        case 1: {
            s16 slotNumber = 0;
            MATRIX *pMatrix = (MATRIX *)PSX_SCRATCH;
            BattleStepAnimCommand *pAnim = &pCommand->anim;
            s16 animIndex;
            s32 direction;
            s16 scale;
            BattleActor *pTarget;
            BattleSprite *pSprites;
            SpriteAnimPackage *pPackage;

            if (pAnim->targetFlags & 0x80) {
                s16 base = g_BattleSlotFileCount[pActor->actorSlot].animIndexBase[pAnim->animIndex] - 1;

                animIndex = pAnim->animIndex + base;
            } else {
                animIndex = pAnim->animIndex;
            }
            if ((pAnim->groundMode & 0x80) || (pAnim->targetFlags & 0x80)) {
                pTarget = g_BattleActors[BattleFindFirstActorInMask()];
                if (pTarget == NULL) {
                    slotNumber = BattleFindFirstActorInMask() + 1;
                    pTarget = pActor;
                }
            } else {
                pTarget = pActor;
            }
            if (animIndex >= 0) {
                if (pAnim->partIndex != 0) {
                    pSprites = pTarget->pSprites;
                    CompMatrix(&pSprites->localTransform,
                               &((BattleSprite *)(pAnim->partIndex * sizeof(BattleSprite) + (s32)pSprites))
                                    ->globalTransform,
                               pMatrix);
                } else {
                    *pMatrix = pTarget->pSprites->localTransform;
                }
                if (slotNumber != 0) {
                    pMatrix->t[0] = g_BattleSlotPositions[slotNumber - 1].x;
                    pMatrix->t[1] = g_BattleSlotPositions[slotNumber - 1].y;
                    pMatrix->t[2] = g_BattleSlotPositions[slotNumber - 1].z;
                }
                SetRotMatrix(pMatrix);
                SetTransMatrix(pMatrix);
                vec.vx = pAnim->offsetX;
                vec.vy = pAnim->offsetY;
                vec.vz = pAnim->offsetZ;
                gte_ldv0(&vec);
                gte_mvmva(1, 0, 0, 0, 0);
                gte_stlvnl(mac);
                vec.vx = mac[0];
                vec.vz = mac[2];
                if ((pAnim->groundMode & 0x7F) == 1) {
                    vec.vy = pActor->groundY;
                } else if ((pAnim->groundMode & 0x7F) == 2) {
                    vec.vx = g_BattleStageData->points[8].first.x;
                    vec.vy = g_BattleStageData->points[8].first.y;
                    vec.vz = g_BattleStageData->points[8].first.z;
                    BattleProjectPointOntoIndexedTriangle(&vec, BattleFindTriangleContainingPoint(&vec), projected);
                } else {
                    vec.vy = mac[1];
                }
                if (pAnim->isDirectionAbsolute != 0) {
                    direction = pAnim->direction;
                } else {
                    s32 offset = pAnim->direction + 0x400;

                    direction = pActor->pSprites->rot[1] + offset;
                }
                scale = (pAnim->scale * pActor->scale) >> 8;
                pPackage = &g_SpriteAnimPackageDirs5;
                if (pAnim->useSecondPackage != 0) {
                    pPackage = &g_SpriteAnimPackageDirs6;
                }
                if (BattleTestActorCommandMask(BattleFindFirstActorInMask(), pAnim->targetFlags) != 0) {
                    BattleCreateModelPartTask(pPackage, animIndex, &vec, direction, scale, pAnim, pActor);
                }
            }
            pActor->pPointCursor += sizeof(BattleStepAnimCommand);
            break;
        }
        case 2:
            if (pCommand->header.enable != 0) {
                u32 index = pCommand->light.index;

                if (index < 2) {
                    BattleStepLightCommand *pLight = &pCommand->light;

                    if (pCommand->light.isDetached != 0) {
                        g_BattlePartSlots[index].actorSlot = -1;
                    } else {
                        g_BattlePartSlots[index].actorSlot = pActor->actorSlot;
                    }
                    g_BattlePartSlots[pLight->index].jointIndex = pLight->jointIndex;
                    g_BattleColorMatrix->m[0][pLight->index + 1] = pLight->red * 16;
                    g_BattleColorMatrix->m[1][pLight->index + 1] = pLight->green * 16;
                    g_BattleColorMatrix->m[2][pLight->index + 1] = pLight->blue * 16;
                    g_BattlePartSlots[pLight->index].offsetX = pLight->x;
                    g_BattlePartSlots[pLight->index].offsetY = pLight->y;
                    g_BattlePartSlots[pLight->index].offsetZ = pLight->z;
                    g_BattlePartSlots[pLight->index].inUse = pLight->strength;
                }
                pActor->pPointCursor += sizeof(BattleStepLightCommand);
            } else {
                g_BattlePartSlots[pCommand->header.index].inUse = 0;
                pActor->pPointCursor += sizeof(BattleStepHeader);
            }
            break;
        case 3:
        case 4: {
            BattleStoreMinusOneS16(&((BattleActorEntry *)pActor->pEntries)[pCommand->trail.index], arg2);
            if (pCommand->trail.enable != 0) {
                if (pCommand->trail.index < pActor->numEntries) {
                    BattleSetupPositionTween(&((BattleActorEntry *)pActor->pEntries)[pCommand->trail.index],
                                             g_BattleSpritePool, pCommand->trail.spriteIndex, pCommand->trail.opcode - 3,
                                             pCommand->trail.count, pCommand->trail.divisor, pCommand->trail.startColor[0],
                                             pCommand->trail.startColor[1], pCommand->trail.startColor[2], pCommand->trail.endColor[0],
                                             pCommand->trail.endColor[1], pCommand->trail.endColor[2], pCommand->trail.start[0],
                                             pCommand->trail.start[1], pCommand->trail.start[2], pCommand->trail.end[0], pCommand->trail.end[1],
                                             pCommand->trail.end[2], pCommand->trail.semiTrans);
                }
                pActor->pPointCursor += sizeof(BattleStepTrailCommand);
            } else {
                pActor->pPointCursor += sizeof(BattleStepHeader);
            }
            break;
        }
        case 5: {
            BattleStepSoundCommand *pSound = &pCommand->sound;
            s32 bankId;
            s32 soundOffset;
            s16 volume;

            if (BattleTestActorCommandMask(BattleFindFirstActorInMask(), pSound->targetFlags) != 0) {
                soundOffset = 0;
                if (pSound->stageMode == 1 && g_BattleStageData->soundMode != 0) {
                    SoundPlaySoundEffectOnFreePair(
                        (((Temp8 *)((Temp8 *)pActor->pSoundBank1)->pStartPixels)->angle << 16) |
                        (g_BattleStageData->soundMode + 10));
                }
                bankId = BattleGetSoundBankId(pActor, pSound->bank);
                if (g_BattleStageData->soundMode == 3 && pSound->stageMode == 2) {
                    soundOffset = 8;
                }
                SoundPlaySoundEffectOnFreePair(bankId + pSound->sound + soundOffset);
                if (pSound->secondSound != 0) {
                    SoundPlaySoundEffectOnFreePair(bankId + pSound->secondSound + soundOffset);
                }
                volume = pActor->depthShade;
                if (g_BattleStageData->soundMode == 3 && pSound->stageMode != 2) {
                    volume = volume * 60 / 107;
                }
                SoundSetElementVolumeById(bankId + pSound->sound + soundOffset, volume);
                if (pSound->secondSound != 0) {
                    SoundSetElementVolumeById(bankId + pSound->secondSound + soundOffset, volume);
                }
            }
            pActor->pPointCursor += sizeof(BattleStepSoundCommand);
            break;
        }
        case 6:
            BattleUpdateActorSlotsIfStateExists();
            pActor->pPointCursor += 4;
            break;
        case 7:
            pActor->pSprites[pCommand->header.enable].isVisible = pCommand->header.unk5 & 1;
            pActor->pPointCursor += sizeof(BattleStepHeader);
            break;
        case 8: {
            BattleStepReactionCommand *pReaction = &pCommand->reaction;
            s32 i;
            s32 action;
            s32 useActorTable;
            s16 savedSlot = g_BattleCurrentActorSlot;
            u16 savedMask = g_BattleCommandActorMask;

            for (i = 0; i < 13; i++) {
                if ((pActor->modelBitMask >> i) & 1) {
                    action = -1;
                    useActorTable = pReaction->useActorTable;
                    if (g_BattleActors[i] != NULL && (g_BattleActors[i]->flags4A & 2)) {
                        useActorTable = 0;
                    }
                    switch (g_BattleActorCommandIds[g_BattleCommandRowIndex - 1].unk00[i]) {
                    case 0:
                    case 1:
                        if (g_BattleActors[i] != NULL && (g_BattleActors[i]->flags4A & 2)) {
                            action = pReaction->alternateHitAction;
                        } else {
                            action = pReaction->hitAction;
                        }
                        break;
                    case 5:
                        action = pReaction->result5Action;
                        break;
                    case 4:
                        action = pReaction->result4Action;
                        break;
                    case 2:
                    case 3:
                        action = pReaction->result2Action;
                        break;
                    }
                    if (BattleTestActorCommandMask(i, pReaction->targetFlags) == 0) {
                        action = -1;
                    }
                    if (g_BattleActors[i] != NULL && action > 0) {
                        if (useActorTable != 0) {
                            BattleSetCurrentActorAndQueueCommand((u8 *)pActor, i, 1 << savedSlot, (void *)action);
                        } else {
                            BattleQueueActorCommandPreservingSelection(i, 1 << savedSlot, action);
                        }
                    }
                }
            }
            g_BattleCurrentActorSlot = savedSlot;
            g_BattleCommandActorMask = savedMask;
            pActor->pPointCursor += sizeof(BattleStepReactionCommand);
            break;
        }
        case 9: {
            Temp8 *pSource;
            MATRIX *pRows;
            s16 (*pInterpolate)(s16, s16, s16);
            s16 x0;
            s16 y0;
            s16 x1;
            s16 y1;
            s16 color1;

            if (pCommand->texture.enable != 0) {
                if (pCommand->texture.index < pActor->numTextures) {
                    if (pCommand->texture.sourceIndex != 0xFF && pCommand->texture.sourceIndex < pActor->numTextures) {
                        pSource = &pActor->pTextures[pCommand->texture.sourceIndex];
                    } else {
                        pSource = NULL;
                    }
                    pRows = NULL;
                    if ((pCommand->texture.mode & 0x7F) >= 4) {
                        pRows = g_BattleColorMatrix;
                    }
                    pInterpolate = BattleGetAngleOffsetFunction(pCommand->texture.interpolation);
                    x0 = pCommand->texture.x0;
                    y0 = pCommand->texture.y0;
                    x1 = pCommand->texture.x1;
                    y1 = pCommand->texture.y1;
                    color1 = pCommand->texture.color1;
                    if (pCommand->texture.mode & 0x80) {
                        if (pActor->textureOffsetX < 0) {
                            break;
                        }
                        x0 += pActor->blendOffsetX;
                        y0 += pActor->blendOffsetY;
                        if ((pCommand->texture.effects >> 4) == 1) {
                            x1 += pActor->blendOffsetX;
                            y1 += pActor->blendOffsetY;
                        }
                    }
                    func_800A3640(&pActor->pTextures[pCommand->texture.index], pSource, pCommand->texture.mode & 0x7F,
                                  pCommand->texture.effects | 0x700, pRows, x0, y0, 0, x1, y1, color1, x0, y0,
                                  pCommand->texture.width, pCommand->texture.height, pCommand->texture.angleStep, pCommand->texture.divisor,
                                  pCommand->texture.offset, pInterpolate);
                }
                pActor->pPointCursor += sizeof(BattleStepTextureCommand);
            } else {
                BattleFreeImageEntry(&pActor->pTextures[pCommand->texture.index]);
                pActor->pPointCursor += sizeof(BattleStepHeader);
            }
            break;
        }
        }
        pActor->pointIndex++;
    }
    pActor->stepIndex++;
    if (pActor->stepCount >= 0 && pActor->stepIndex >= pActor->stepCount) {
        pActor->stepIndex = 0;
        pActor->pointIndex = 0;
        pActor->pPointCursor = pActor->pPointList;
    }
}
void BattleClearActorCommand(BattleActor *pActor) {
    pActor->stepIndex = -1;
}
s32 BattleGetActorSpriteDistance(BattleActor *pActor) {
    s32 dx;
    s32 dy;
    s32 dz;

    dx = pActor->posX - pActor->pSprites->pos[0];
    dy = pActor->posY - pActor->pSprites->pos[1];
    dz = pActor->posZ - pActor->pSprites->pos[2];
    return SquareRoot0(dx * dx + dy * dy + dz * dz);
}
void func_800AEF68(BattleActor *pActor) {
    BattleActor *pTarget;
    BattleSprite *pSprites;
    MATRIX *pMatrix;
    s32 vec[4];
    s32 slot;
    s32 jointIndex;
    BattleBlock *pBlock;

    slot = 0;
    if (pActor->followTargetId == 0xFF) {
        for (slot = 0; slot < 13; slot++) {
            if ((pActor->modelBitMask >> slot) & 1) {
                break;
            }
        }
    }
    if (pActor->followTargetId == 0xFE) {
        slot = g_BattleCurrentActorSlot;
    }
    if (pActor->followTargetId == 0xFD) {
        slot = pActor->actorSlot;
    }
    if (pActor->followTargetId == 0xFC) {
        slot = pActor->linkedActorSlot;
    }
    if (pActor->followTargetId == 0xFA) {
        slot = 0x1F;
    }
    if (pActor->followTargetId > 0 && pActor->followTargetId < 0x80) {
        slot = pActor->followTargetId - 1;
    }
    pTarget = g_BattleActors[slot];
    if (pTarget != NULL && slot != pActor->actorSlot) {
        jointIndex = pActor->followJointIndex;
        pMatrix = (MATRIX *)PSX_SCRATCH;
        if (jointIndex != 0) {
            pSprites = pTarget->pSprites;
            CompMatrix(&pSprites->localTransform, &((BattleSprite *)(jointIndex * sizeof(BattleSprite) + (s32)pSprites))->globalTransform, pMatrix);
        } else {
            pMatrix = &pTarget->pSprites->localTransform;
        }
        SetRotMatrix(pMatrix);
        SetTransMatrix(pMatrix);
        gte_ldv0((SVECTOR *)&pActor->localX);
        gte_mvmva(1, 0, 0, 0, 0);
        gte_stlvnl(vec);
        pActor->posX = vec[0];
        pActor->posY = vec[1];
        pActor->posZ = vec[2];
        pBlock = pActor->pSprites->p70;
        if (pBlock != NULL) {
            if (pBlock->opcode == 7 || pBlock->opcode == 8) {
                pBlock->targetX = vec[0];
                pBlock->targetY = vec[1];
                pBlock->targetZ = vec[2];
            }
        }
    } else {
        pActor->posX = g_BattleSlotPositions[slot].x;
        pActor->posY = g_BattleSlotPositions[slot].y;
        pActor->posZ = g_BattleSlotPositions[slot].z;
    }
}
void BattleFreeActorEntryAndChildren(void *pPool, s32 index, BattleSprite *pSprites, BattleSprite *pOther) {
    BattleSprite *p;
    BattleSprite *q;
    BattleSprite *pChild;
    s32 n;
    s32 i;

    p = (BattleSprite *)(index * sizeof(BattleSprite) + (s32)pSprites);
    q = (BattleSprite *)(index * sizeof(BattleSprite) + (s32)pOther);
    n = pSprites->count;
    p->isVisible = 0;
    q->isVisible = 1;
    BattleFreeBlock(pPool, p->p70);
    do {
        p->p70 = NULL;
        BattleFreeBlock(pPool, p->p74);
        p->p74 = NULL;
    } while (0);
    BattleFreeBlock(pPool, p->p78);
    p->p78 = NULL;
    pChild = pSprites;
    for (i = 1; i < n; i++) {
        pChild++;
        if (pChild->pParent == p) {
            BattleFreeActorEntryAndChildren(pPool, pChild->count, pSprites, pOther);
        }
    }
}
void BattleSpriteUpdatePartVisibility(BattleSprite *pParts, BattleSprite *pOther) {
    s32 n;
    s32 i;
    u8 *pVisible;
    u8 visible;

    n = pParts->count;
    i = 1;
    // retail's guard plus the bottom test: a single for loop compiles to a countdown (74.52%)
    if (i < n) {
        visible = TRUE;
        pVisible = &pParts->isVisible;
        do {
            pVisible += sizeof(BattleSprite);
            pOther++;
            if (*pVisible != 0) {
                *pVisible = 0;
                pOther->isVisible = visible;
            }
            i++;
        } while (i < n);
    }
}
