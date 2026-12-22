#include "common.h"
#include "field/actor.h"
#include "field/main.h"
#include "field/text_box.h"
#include "field/effects.h"
#include "field/script_vm.h"
#include "system/math.h"
#include "system/memory.h"
#include "system/archive.h"
#include "system/sound.h"
#include "psyq/libetc.h"
#include "psyq/libcd.h"
#include "field/particles.h"
#include "psyq/inline_c.h"

// Field-archive file ids this unit streams from: the WDS file it hands to SoundLoadWdsFile
// and the menu SEDS file it stages in g_MenuSedsFile.
#define FIELD_WDS_FILE_ID 3
#define FIELD_MENU_SEDS_FILE_ID 0xA8

// ActorData::flags134 bit set while pActor->pTargetTrack is allocated.
#define FIELD_ACTOR_HAS_TARGET_TRACK 0x80

// The actor sound slots: g_FieldActorSoundSlots holds the three actors whose proximity
// sound is playing, and an unused slot has FIELD_SOUND_SLOT_EMPTY in both id fields.
#define FIELD_SOUND_SLOT_COUNT 3
#define FIELD_SOUND_SLOT_EMPTY 0xFFFF

// g_FieldStreamId while no stream is playing (u_short, so the id never reaches 0xFF).
#define FIELD_STREAM_ID_NONE 0xFF

// frameOffset of the entry that terminates g_FieldSedsEntries.
#define FIELD_SEDS_TABLE_END 0xFFFF

// The WDS callback collects this many blocks into g_FieldWdsBlocks before loading them.
#define FIELD_WDS_BLOCK_COUNT 4

// Archive stream steps FieldRunArchiveStreamSteps runs per call before reporting pending.
#define FIELD_ARCHIVE_STREAM_STEP_MAX 5

// Model animation ids from FIELD_GEAR_ANIMATION_ID_BASE up are gear animations, indexed by
// subtracting the base; the table g_FieldCurrentModelAnimationId covers models from
// FIELD_FIRST_GEAR_MODEL_ID up, so it is indexed by subtracting that id.
#define FIELD_GEAR_ANIMATION_ID_BASE 0x10
#define FIELD_FIRST_GEAR_MODEL_ID 0xB1

extern int g_FieldActiveActorCount;
void FieldFreeActorData(int actorIndex) {
    ActorData* pActor;

    if (actorIndex < g_FieldActiveActorCount) {
        pActor = g_FieldActors[actorIndex].pActorData;
        if (pActor->flags134 & FIELD_ACTOR_HAS_TARGET_TRACK) {
            HeapFree(pActor->pTargetTrack);
        }
        if (pActor->flags12C_0xD) {
            HeapFree(pActor->pScriptArgs);
        }
        if (g_FieldActors[actorIndex].status & 0x2000) {
            HeapFree(pActor->pScriptWorkWords);
        }
        if (pActor->specialAnimArchiveIndex != -1) {
            HeapFree(pActor->pSpecialAnimFile);
        }
        HeapFree(pActor);
        HeapFree(g_FieldActors[actorIndex].pShadow);
        SpriteDestroy(g_FieldActors[actorIndex].pSpriteData);
    }
}

typedef struct {
    /* 0x0 */ undefined8 unk0[0xC];
    /* 0xC */ u8 material;
    /* 0xD */ s8 stepHeight;
} FieldWalkmeshTriangle; // Size: 0xE

typedef struct {
    /* 0x00 */ undefined8 unk0[0xC];
    /* 0x0C */ FieldWalkmeshTriangle* triTables[4];
    /* 0x1C */ undefined8 unk1C[0x10];
    /* 0x3C */ s16 triCount;
} FieldWalkmesh; // Size: 0x3E

extern FieldWalkmesh g_FieldWalkmesh;
extern FieldWalkmeshTriangle* g_FieldWalkmeshTriangles[];
extern u_int* g_FieldWalkmeshMaterialFlags;

u_int FieldActorGetWalkmeshTriMaterial(ActorData* pActor) {
    if ((pActor->flags >> (pActor->walkmeshId + 3)) & 1) {
        return 0;
    }
    return g_FieldWalkmeshMaterialFlags[g_FieldWalkmeshTriangles[pActor->walkmeshId][pActor->walkmeshTriIds[pActor->walkmeshId]].material];
}

extern u_short g_FieldRampStepCount;

s32 FieldSumRampSteps(s32* pData) {
    s32 value = -0x14D000;
    s32 step = pData[7];
    s32 acc = 0;
    u_short count;

    g_FieldRampStepCount = 0;
    do {
        count = g_FieldRampStepCount;
        count += 2;
        g_FieldRampStepCount = count;
        acc += value;
    } while ((value += step) <= 0);
    return acc >> 16;
}

extern s32 g_FieldModelScriptActorIndex;
extern s32 g_FieldModelScriptWordIndex;

u_int FieldPopActorScriptWorkWord(void) {
    ActorData* pActor = g_FieldActors[g_FieldModelScriptActorIndex].pActorData;

    return ((u_int*)pActor->pScriptWorkWords)[g_FieldModelScriptWordIndex++];
}


extern s16 g_FieldWalkmeshTriCount;
extern s32 D_800AFB44[];
extern int func_8007B1C4(int x, int z, int walkmeshId, SVECTOR* pOut, VECTOR* pNormal);
extern int rand(void);

// ROUND 633 park lane (from the round-552 body that carried 84.01%).
// PARKED BEST 85.56% - 307 insns / 1228 bytes against retail's 308 / 1232, 173
// differing lines. Three new measurements, all starting from the round-552 body:
// (1) THE ROUND-428 DO-WHILE RECIPE DOES TRANSFER TO THE curTriNormal TRIPLE, but
// only when applied to ONE statement: wrapping just the .vz read takes
// 84.01 -> 85.49 (1216 -> 1228 bytes, 304 -> 307 insns) and is the first body that
// gives retail's TWO load-delay nops at the triple (after "lh v0,16(s0)" and after
// "lw v0,8(v0)"). Wrapping all three (round 441) or .vy alone (83.38 / 1236 / 309)
// is worse.
// (2) The .vy and .vz reads in ONE do-while block is the FIRST body ever measured
// at retail's EXACT size, 1232 bytes / 308 insns (83.95%, 174 lines): the byte
// count IS reachable, and what is left there is instruction order and register
// numbering only. Not parked because the redo rule takes the highest score; a lane
// that wants the size instead should start from that pair-block body.
// (3) The offset-first cast for BOTH "pFieldActor = &g_FieldActors[actorIndex]"
// sites (the spelling FieldAllocActorData's comment records as load-bearing) gives
// retail's "addu v1,a0,v1" in the status / transformMatrix.t[1] block:
// 85.49 -> 85.56, same size. Measured dead: flags order A (0x10, three ANDs, 0x12)
// with the .vz wrap = 84.87 / 1236 / 309, but only 135 differing lines - the fewest
// lines of any body measured here.
// REMAINING RESIDUAL, unchanged in kind from round 552 and all named: exactly ONE
// instruction short, split as walkmesh loop 1 short (retail keeps s2 = sp+24 with
// points at offsets 64..72 off it and a separate s1 walking +16; ours reuses one
// base) and the material / triple segment 1 short, against 1 EXTRA in the tail. The
// mask constants still land mirrored (retail a2 = 0xFFFCFFFF, a1 = 0xF007FFFF,
// t6 = 0xFF, t7 = 0x3C0000); retail splits the 0x12C read-modify-write into two
// load/store pairs where we do one; and our .vy store is scheduled before the .vz
// address derivation where retail puts it after it. The same source order produces
// both shapes, so these are allocator / sched2 numbering, not statement order.
// No permuter run this round: the lane rule allows one only at 99% or better.
// ROUND 653 redo lane: the parked body re-measures 85.56 / 1228 / 307 / 173, so the
// note is not stale. Three new measurements:
// (1) the .vy+.vz PAIR block reproduces at 83.95 / 1232 / 308 / 174 - retail's EXACT
// size, so the byte count is reachable, but its .vx chain gains load-delay nops
// retail does not have (the block stops the pipelining the plain triple gets).
// (2) flags order A (0x10, three ANDs, 0x12) is the FIRST body that materialises the
// prologue masks in retail's order - 0xFFFCFFFF, 0xF007FFFF, 0xFFF801FF, 0xF003FFFF -
// with no per-pair register swap, and it has the fewest differing lines of any body
// measured (152) at 83.44 / 1224 / 306. Its 2-instruction deficit is now located
// exactly: ONE is retail's SECOND `lw a0,300` for the 0x12 clear (ours forwards the
// value already live from the 0x12C_0 clear and stores once), ONE is the loop
// preheader `move s1,s2` - retail's two bivs share the base sp+0x18 (normals +16 off
// it, points +8 off it with 0x40 added at the store), while ours bases the points
// biv at sp+0x58, so gcc never forms the second biv.
// (3) the obvious way to force that second biv, a walking `VECTOR* pNormal` local in
// the loop (arg and normal zero-stores through it, points still indexed), costs 3 and
// is dead: 84.05 / 1240 / 310 / 212.
// R667 redo lane: the round-552 body re-measures 85.56% / 1228 bytes / 307 insns (retail 1232 / 308), so the note is not stale.
// Three scored bodies this round:
// (1) a local struct FieldWalkmeshVertices { VECTOR normals[4]; SVECTOR points[4]; } meant to give
// both arrays ONE base pseudo (retail's two bivs share sp+0x18: normals walk +16 at disp 0 while
// points walk +8 at disp 0x40, preheader 'addiu s2,sp,24' + 'move s1,s2'): 82.02% / 1252 bytes /
// 313 insns, frame grew 0xA0 -> 0xA8. The single base pseudo is the right idea but the grouped
// local costs a spill and two extra insns, so it is dead as written.
// (2) instruction-level alignment of the 85.56 body (difflib over the mnemonic stream) shows the
// whole 1-instruction deficit is scheduler/allocator coupling, not statement order: retail's
// prologue masks land in a2/a1/a3/t0 where ours land a1/a2/a3/t0, and because gcc hoists the
// flags12C_0x5 mask (li v1,-33) into the FUNCTION prologue where retail materialises it in the
// script loop's preheader, v1 is taken early and retail's 'li v1,0x10 / sh 24 / sh 28 / li v1,0xff /
// sb 116 / sb 117' block comes out with v0. Every other deficit line is a paired reorder (the two
// 0x12C read-modify-writes merge, the rotation/position zero stores move, the walkmesh loop swaps
// one per-iteration 'sll+addu' for retail's 'move+addiu').
// (3) not retried: the flags statement orders (A/B/C/D) and both curTriNormal spellings are in the
// two notes below, all measured 82.4-84.0 against this body's 85.56.
// Permuter not run: the lane rule allows one only at 99% or better.
// R68x lane: the 85.56 body re-measures 85.56 / 1228 / 307 (retail 1232 / 308), note not stale.
// Preset settled again on the live body: Default -G0 85.56 (byte-identical score, gp irrelevant), cdk -G0 71.54.
// Location of the deficit, read off the instruction diff: the curTriNormal triple is +1 (ours stores .vy
// straight after its lw and needs a nop; retail keeps it in v1 and stores it after the .vz address
// re-derivation, 6 insns to our 7), the walkmesh-loop preheader is -1 (retail's move s1,s2), and one more
// -1 elsewhere. Not a source-order question any more: the mask constants' caller-saved hand-out and the
// biv choice are the two remaining axes and both were measured in the notes below.
// PARKED 85.56% / 1228 bytes / 307 insns against retail 1232 / 308, 173 differing
//    lines (re-measured this round; the round-552 body, unpark/re-measure reproduces it).
//    NEW THIS ROUND - the round-552 claim "order A = 83.44 / 1224 / 306" is STALE. Order A
//    (flags12C_0x10 = 0; then the three flags130 ANDs then flags12C_0x12 = 0;) re-measures
//    84.94% / 1236 bytes / 309 insns / 135 differing lines - the fewest differing lines of any
//    body ever measured here, and the only one with BOTH of retail's flag shapes at once:
//    (i) the 0x12C RMW SPLIT as retail has it (lw 300 / and / sw 300 / lw 300 / and / sw 300,
//        11 instructions for the 12C+130 group, retail 11), which B trades away by writing the
//        two bitfield clears adjacently (one load/store pair, 9), and
//    (ii) the four prologue mask constants materialised in retail's order 0xFFFCFFFF,
//         0xF007FFFF, 0xFFF801FF, 0xF003FFFF (B emits FFFCFFFF, F003FFFF, F007FFFF, FFF801FF).
//    B parks only because the redo rule takes the highest percentage; a lane that wants
//    retail's structure should start from A.
//    MEASURED DEAD (this round): an empty do-while after flags12C_0x10 = 0; in order A, to
//    force the split out of B's adjacency - 75.18% / 1236 / 309. The barrier stops sched1
//    hoisting the four mask constants to the prologue, so they re-materialise in the second
//    block; the split and the mask order are only reachable together through the plain
//    statement order A. The two halves of this residual are one lever, not two.
//    REMAINING RESIDUALS on A (allocator/scheduler, named from the instruction diff):
//    (1) walkmesh-loop preheader -1: retail shares one base (addiu s2,sp,24 + move s1,s2,
//        points at 64/66/68(s2), normals walked addiu s1,s1,16); ours bases points at sp+0x58
//        (addiu s2,sp,88) and recomputes sp+0x18 + i*16 inside the loop
//        (sll v1,s3,4 / addu s1,v0,v1), which is +1 in the body and -1 in the preheader.
//    (2) curTriNormal triple +1: ours stores .vy in the load-delay slot (lw v0,4(v0) / nop /
//        sw v0,84) where retail keeps it in v1 across the .vz address re-derivation and stores
//        it after (lw v1,4(v0) / lh v0,16(s0) / nop / sll / addu / sw v1,84) - a store that has
//        to move LATER, which the barrier levers cannot do.
//    (3) the prologue masks still land a1/a2 mirrored against retail (a2/a1), and the loop
//        entry swaps retail's lw g_FieldWalkmeshTriCount with move s3,zero (reorg puts our
//        sw a0,300 in the blez slot).
//    Not a preset question (round 441/552: cdk 69.55, 2.6.0 70.98, -O3 75.58, -G0 identical).
//    No permuter run: the lane rule allows one only at 99% or better.
// ROUND 716 park lane: the 85.56 body re-measures 85.56 / 1228 / 307 / 173.
// NEW BEST 87.10% - 307 insns / 1228 bytes against retail 308 / 1232, 155 differing
// lines (the body below). ONE edit from the 85.56 body: a function-scope pointer local
// for the walkmesh loop's normal array - 'VECTOR* pNormals = normals;' before the loop,
// used as '&pNormals[i]' in the func_8007B1C4 argument and as 'pNormals[i].vx/.vy/.vz'
// in the zero group. That is the FIRST body in which gcc walks BOTH arrays instead of
// re-deriving normals per iteration: the loop now has retail's 'addiu s1,s1,16' walker
// for normals (the arg is 'sw s1,16(sp)') plus a second walker 'addiu s2,s2,8' for
// points, where retail re-derives the points address per iteration
// ('sll a3,s3,3 / addiu v0,sp,88 / addu a3,v0,a3'). The remaining ONE-instruction
// deficit is the shared preheader: retail seeds BOTH bivs from one base
// ('addiu s2,sp,24' = normals base, 'move s1,s2') and reaches points at disp 0x40 off
// it, while our two bivs have separate inits ('addiu s2,sp,88' + 'addiu v1,sp,24' plus
// 'move s1,v1').
// Measured this round, all dead against 87.10:
// (1) a single local struct 'wm' holding normals[4] then points[4] (the one-base-pseudo
//     idea) plus pNormals: 81.55 / 1256 / 314, frame grows to 0xA8 - dead as in R667.
// (2) flags order A (0x10, three flags130 ANDs, 0x12) plus pNormals: 86.48 / 1236 / 309
//     with 117 differing lines - the FEWEST lines ever measured here, and the only body
//     with BOTH retail's 0x12C load/and/store/RELOAD/and/store split AND retail's mask
//     creation order (0xFFFCFFFF, 0xF007FFFF, 0xFFF801FF, 0xF003FFFF). Order A is the
//     structure body if a lane wants line count; order B (parked) scores higher.
// (3) the curTriNormal triple respelled as 'pNormals[pActor->walkmeshId].vx/.vy/.vz'
//     (subscript instead of the offset-first cast): 84.40 / 1232 / 308 - retail's EXACT
//     size and count for the first time with pNormals in place, but 202 differing lines;
//     the cast spelling keeps retail's 'addu v1,v1,a0' operand order.
// Still allocator/sched, not statement order: the hoisted mask constants land a1/a2
// mirrored (retail a2 = 0xFFFCFFFF then a1 = 0xF007FFFF), the 0x12C RMW merges to one
// load/store pair, and 'move t1,s0' is stolen into the script-loop block.
// Preset settled again last round (Default -G0 85.56, cdk -G0 71.54). No permuter run:
// the lane rule allows one only at 99% or better.
// R725 redo lane: the 87.10 body re-measures 87.10 / 1228 / 307 (retail 1232 / 308), note not stale. Only
// residual is still the one-instruction walkmesh-loop preheader deficit (ours: addiu s2,sp,88 for the
// points iv plus addiu v1,sp,24 + move s1,v1 for normals; retail: addiu s2,sp,24 + move s1,s2, points at
// 0x40(s2)). Three NEW spellings of the points z-group measured this round, all dead against 87.10:
// (1) a pPoints local = (SVECTOR*)&normals[4] used only in the z-group, arg still &points[i]:
//     83.86 / 1252 / 313.
// (2) inline ((SVECTOR*)(normals + 4))[i].vx/vy/vz: 85.99 / 1236 / 309 but 153 differing lines - the
//     FEWEST ever measured here and the only body that reproduces retail's 0x40-displacement z-group
//     accesses; gcc still makes the loop index an i*8 value and re-adds sp+0x18 per iteration
//     (addiu v0,sp,24 / addu v0,s2,v0) instead of walking one pointer by 8.
// (3) inline ((SVECTOR*)(pNormals + 4))[i]: 84.25 / 1248 / 312.
// Conclusion: retail's z-group base (sp+0x18, disp 0x40, walked +8) and its arg (re-derived as
// sp+0x58 + i*8) cannot both fall out of two separate local arrays; only one aggregate local gives the
// shared base, and that is measured dead twice (81.55 / 1256 / 314). Body (2) is the shape to restart
// from if a lane wants differing-line count; this 87.10 body is the highest score.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/field/nonmatchings/main/misc8", func_80080A74);
#else
void func_80080A74(int actorIndex) {
    ActorData* pActor;
    FieldActor* pFieldActor;
    VECTOR normals[4];
    SVECTOR points[4];
    VECTOR* pNormals;
    s32 i;
    s16 tri;

    pActor = g_FieldActors[actorIndex].pActorData;

    pActor->scriptFlags.flags = 0xB0;
    pActor->flags = 0x800;
    pActor->width = 0x10;
    pActor->zWidth = 0x10;
    pActor->height = 0x60;
    pActor->canInteract = 0xFF;
    pActor->parentActorId = 0xFF;

    pActor->move.vx = 0;
    pActor->move.vy = 0;
    pActor->move.vz = 0;
    pActor->moveModified.vx = 0;
    pActor->moveModified.vy = 0;
    pActor->moveModified.vz = 0;
    pActor->positionOffset.vx = 0;
    pActor->positionOffset.vy = 0;
    pActor->positionOffset.vz = 0;
    pActor->moveStep.vx = 0;
    pActor->moveStep.vy = 0;
    pActor->moveStep.vz = 0;
    pActor->defaultAnimationId = 0;
    pActor->animationOverride = 0xFF;
    pActor->curDoorStep = 0;
    pActor->scriptInstructionPointer = 0;
    pActor->stuckFrameCount = 0;

    pActor->flags12C_0x5 = 0;
    pActor->updateAngle = 0x200;
    pActor->solidRange = pActor->width;
    pActor->flags12C_0 = 0;
    pActor->blue2 = 0x80;
    pActor->green2 = 0x80;
    pActor->red2 = 0x80;
    pActor->blue = 0x80;
    pActor->green = 0x80;
    pActor->red = 0x80;
    pActor->modelAnimation = -1;

    pActor->flags12C_0x10 = 0;
    pActor->flags12C_0x12 = 0;
    pActor->flags130 &= ~0xFF80000;
    pActor->flags130 &= ~0x1FF;
    pActor->flags130 &= ~0x7FE00;

    for (i = 0; i < ACTOR_MAX_NUM_SCRIPTS; i++) {
        pActor->scripts[i].currentIP = 0xFFFF;
        pActor->scripts[i].waitTimer = 0;
        pActor->scripts[i].scriptId = 0xFF;
        pActor->scripts[i].state = 0;
        pActor->scripts[i].isInUse = 0;
        pActor->scripts[i].flags_0x17 = 0;
        pActor->scripts[i].flags_0x12 = 0xF;
        pActor->scripts[i].flags_0 = 0xFFFF;
    }

    pActor->pSpecialAnimFile = NULL;
    pActor->characterId = 0xFF;
    pActor->moveSpeed = 0x100;
    pActor->flags12C_0x6 = 0;
    pActor->flags134 &= ~0x80;
    pActor->dialogHeight = 0;
    pActor->dialogWidth = 0;
    pActor->dialogPixelHeight = 0;
    pActor->dialogPixelWidth = 0;
    pActor->dialogFlags = 0;
    pActor->waitScriptIndex = 0;
    pActor->curScriptIndex = 0;
    pActor->curAnimationId = 0;
    pActor->walkmeshId = 0;
    pActor->scriptYPos = 0;
    pActor->direction = 0;
    pActor->flags12C_0xD = 0;
    pActor->flags134 &= ~0x60;

    pActor->frameCounter = rand();
    pActor->scaleX = 0x1000;
    pActor->scaleY = 0x1000;
    pActor->scaleZ = 0x1000;
    pActor->soundState = 0xFF;
    pActor->faceId = 0xFF;
    pActor->rotation.vx = -0x8000;
    pActor->rotation.vy = -0x8000;
    pActor->rotation.vz = -0x8000;
    pActor->specialAnimArchiveIndex = -1;
    pActor->flags12C_0x2 = 0;
    pActor->hitTimer = 0;
    pActor->walkmeshTriIds[3] = 0;
    pActor->walkmeshTriIds[2] = 0;
    pActor->walkmeshTriIds[1] = 0;
    pActor->walkmeshTriIds[0] = 0;

    pNormals = normals;
    for (i = 0; i < g_FieldWalkmeshTriCount - 1; i++) {
        pFieldActor = (FieldActor*)(actorIndex * sizeof(FieldActor) + (u32)g_FieldActors);
        tri = func_8007B1C4((s16)pFieldActor->transformMatrix.t[0], (s16)pFieldActor->transformMatrix.t[2],
                            i, &points[i], &pNormals[i]);
        pActor->walkmeshTriIds[i] = tri;
        if (tri != -1 && (u32)tri >= D_800AFB44[i]) {
            D_800AFB44[i] = 0;
            pNormals[i].vx = 0;
            do {
                pNormals[i].vy = 0;
                pNormals[i].vz = 0;
            } while (0);
            points[i].vx = 0;
            points[i].vy = 0;
            points[i].vz = 0;
        }
    }

    pActor->curWalkmeshTriMaterial = FieldActorGetWalkmeshTriMaterial(pActor);
    pActor->curTriNormal.vx = ((VECTOR*)(pActor->walkmeshId * sizeof(VECTOR) + (u32)normals))->vx;
    pActor->curTriNormal.vy = ((VECTOR*)(pActor->walkmeshId * sizeof(VECTOR) + (u32)normals))->vy;
    do {
        pActor->curTriNormal.vz = ((VECTOR*)(pActor->walkmeshId * sizeof(VECTOR) + (u32)normals))->vz;
    } while (0);
    pFieldActor = (FieldActor*)(actorIndex * sizeof(FieldActor) + (u32)g_FieldActors);
    if (!(pFieldActor->status & 0x80)) {
        pFieldActor->transformMatrix.t[1] = points[pActor->walkmeshId].vy;
    }
    do {
        pActor->position.vx = g_FieldActors[actorIndex].transformMatrix.t[0] << 16;
    } while (0);
    do {
        pActor->position.vy = g_FieldActors[actorIndex].transformMatrix.t[1] << 16;
    } while (0);
    do {
        pActor->position.vz = g_FieldActors[actorIndex].transformMatrix.t[2] << 16;
    } while (0);
    do {
        pActor->curYPos = g_FieldActors[actorIndex].transformMatrix.t[1];
    } while (0);
}
#endif














/* 82.88% (1228 bytes against retail's 1232, 307 insns against 308; frame 0xA0
   and the saved set s0-s6+ra are retail's exactly). Round 428 raised this from
   77.88 by ONE edit: the four tail reads of g_FieldActors[actorIndex].transformMatrix
   (position.vx / .vy / .vz / curYPos) each get their own `do { <read> = ...; } while (0)`
   block. Before that gcc pipelined each statement's base load into the previous
   statement's load-delay slot, so every chain lost its two `nop`s and the body was
   8 insns short; inside a block cc1 cannot hoist the next base, and all four chains
   come out retail's serial lui/lw/nop/addu/lw/nop/sll/sw with the byte count right.
   THE SAME RECIPE DID NOT TRANSFER: wrapping the curTriNormal triple instead costs
   2 insns (1240 bytes, 82.80 - it frees a0 for the stride but re-reads walkmeshId
   one extra time), and wrapping the flags12C/flags130 block drops to 70.81
   (the hoisted mask constants lose their registers). Measured at 77.88 and still
   dead here: per-site `pFieldActor = &g_FieldActors[actorIndex];` pointer locals
   (76.89, same 1200), a reused s32 local via a comma expression (77.40).
   RESIDUE at 82.88 (all measured, none source-controllable by hand so far):
   (a) one instruction / 4 bytes short. (b) The two hoisted flag masks land swapped:
   retail a2 = 0xFFFCFFFF and a1 = 0xF007FFFF, ours a1/a2 (same for t6/t7 =
   0x3C0000 / 0xFF); the same source order produces both, so it is the allocator's
   numbering, not the statement order. (c) retail's flags12C clear / reload / second
   clear block (`lw a0,0x12C / and a0,a0,a2 / and v1,a1 / and v1,v0 / sw a0 /
   lw a0,0x12C / and v1,a3 / sw v1,0x130 / and a0,t0 / sw a0,0x12C`) against ours,
   which re-stores the same register once. (d) the zero group
   pActor->positionOffset stores 0x64, 0x60, 0x62 in retail (reordering the source
   to vz,vx,vy measures 82.89 - noise, so it is reorg stealing, not source order).
   (e) the walkmesh loop keeps retail's two walking pointers only at 75.14 (aggregate
   struct) as recorded before this round.
   Permuter: four runs total including this round's 4-minute run from the 82.88 body
   (base 3818 -> 3413, PERMUTER_BETTER); its find moved dialogPixelHeight's store up
   with an embedded assignment and scored 82.29 in objdiff, so it was not ported.

ROUND 441 re-measure of the parked body above (REDO lane): reproduces 82.88 /
1228 / 307 exactly, so the note is not stale. Four scored runs this round:
- The script-slot loop's store order WAS source order after all: moving
  `scripts[i].flags_0 = 0xFFFF;` from fourth to LAST in the loop body (after
  state/isInUse/flags_0x17/flags_0x12) makes cc1 emit retail's
  lw 0x90 / sb 0x8E / sh 0x8C / sb 0x8F / and,and,and,or / sw 0x90 / sh 0x90
  order instead of sh 0x90 first. Only edit that helped: 82.88 -> 83.17
  (1228 bytes, 307 insns). KEPT in this body.
- The curTriNormal triple spelled as a cast over an offset-first sum,
  ((VECTOR*)(pActor->walkmeshId * sizeof(VECTOR) + (u32)normals))->vx, gives
  retail's 'addu v1,v1,a0' (offset in the destination) where the plain
  'normals[pActor->walkmeshId].vx' subscript gives 'addu v1,a0,v1':
  83.17 -> 83.39 but 1224 bytes / 306 insns, i.e. 8 bytes FURTHER from retail.
  KEPT in this body (highest score measured); the 83.17 shape is the fallback
  if the size is what matters.
- Per-store do-while blocks around the six walkmesh-loop zero stores (the
  round-428 recipe that closed the tail): 79.21 / 1216 / 304. Dead.
- Broken-records measure of the same body under other presets: gcc 2.7.2-cdk
  69.55, gcc 2.6.0 70.98, Default at -O3 75.58 - Default -O2 is the right
  compiler, so the residual is not a preset question.
RESIDUE (unchanged in kind, from the 83.39 body): still 2 instructions short
and the flag-mask constants land swapped (retail a2 = 0xFFFCFFFF + a1 =
0xF007FFFF + t7 = 0x3C0000 + t6 = 0xFF, ours a1/a2 and t6/t7), the same source
order producing both, so it is allocator numbering; retail's flags12C clear /
reload / second clear block keeps its lw in a0 where ours re-uses v1; and the
tail recomputes actorIndex * 0x1C into a2 where retail uses a0.
*/



/* ROUND 552 redo lane (fresh measurement of the round-441 park below).
   PARKED BEST 84.01% - 304 insns / 1216 bytes against retail's 308 / 1232, 190
   differing lines. The live body above is that one; the three bodies measured this
   round, all from the same 82.88 base, differ only in the two flag statements and
   in how the curTriNormal triple is spelled:
   | body | flags12C_0x10/0x12 vs the three flags130 ANDs | triple | score | bytes | lines |
   |  B   | the two bitfield writes ADJACENT, then the 3 ANDs | cast  | 84.01 | 1216 | 190 |
   |  A   | parked order (0x10, 3 ANDs, 0x12)                | cast  | 83.39 | 1224 | 152 |
   |  C   | parked order                                     | subscr| 83.17 | 1228 | 157 |
   |  D   | 0x130 AND first, then 0x10, then the other two    | cast  | 82.48 | 1232 | 168 |
   B is parked because it scores highest (the redo rule), and it is the first body
   measured at retail's 0x130 shape: ONE `lw 304` + three `and` + ONE `sw 304`
   (retail 93/95/96/99/100). Its cost is that the two 0x12C bitfield writes merge
   into one load/one store where retail splits them (retail 92/94/97/98/101/102 =
   load/and/store/RELOAD/and/store), which is 2 of the 4 instructions B is short.
   If a later lane wants the byte count instead of the score, C is 4 bytes short at
   157 lines; D is the only body measured at retail's exact size (1232 / 308) and
   shows that the three knobs are independent: D's `flags130` gets TWO store/reload
   pairs. Retail needs BOTH the 0x12C split AND the single 0x130 chain, and only the
   parked statement order (A) produces the split, so A is probably the original
   source order and B trades it away for the scheduler's 0x130 shape.
   REMAINING RESIDUAL, all named:
   (1) TWO INSTRUCTIONS of the curTriNormal triple. Retail re-derives the address
   THREE times (`lh v1,16(s0); sll; addu; lw 0(v1)` then `lh v0,16(s0); sll; addu;
   lw 4(v0)` then again for `lw 8(v0)`), i.e. it reloads `pActor->walkmeshId` after
   each `pActor->curTriNormal.*` store, and it carries the two load-delay `nop`s
   (retail 252/253 and 257/258). Ours derives the address once and reuses it, so
   the chain is 4 instructions and both nops short; the `(VECTOR*)(id*16 + normals)`
   cast (body B/A) or the plain `normals[pActor->walkmeshId]` subscript (C) does not
   change that - the reload needs gcc to believe the curTriNormal store aliases
   walkmeshId, and no spelling tried makes it. The round-428 do-while recipe around
   the triple was measured in round 441 at 1240 / 82.80, i.e. it frees $a0 but
   re-reads walkmeshId twice more - 8 bytes too MANY.
   (2) The final `flags12C` store and the walkmesh loop's counter init are swapped
   against retail: retail is `... and v1,v1,v0 / sw v1,300 / lui+lh
   g_FieldWalkmeshTriCount / nop / addiu / blez` with `move s3,zero` in the blez
   slot; ours hoists the triCount load four slots, puts `sw a0,300` in the blez slot
   and emits `move s3,zero` right after `rand` (154). That is the sched1
   loop-init-in-a-branch-slot class (round 473), not a statement position.
   (3) The prologue mask constants are mirrored: retail a2 = 0xFFFCFFFF / a1 =
   0xF007FFFF / t6 = 0xFF / t7 = 0x3C0000, ours the other way round in every pair,
   and the script-loop constant group is displaced (retail t5/t4/t3 = 0xFFFCFFFF /
   0xFFBFFFFF / 0xFE7FFFFF, ours t4/t3 and 0xFFFCFFFF into t6). Pure allocator
   numbering: the same source order produces both.
   (4) The walkmesh loop keeps one walking pointer less: ours computes
   `s1 = normals + i*16` inside the loop (`sll v1,s3,0x4 / addu s1,v0,v1`) where
   retail pre-sets `move s1,s2` and bumps `addiu s1,s1,16`, and ours folds
   `&points[i]` to `addiu s2,sp,88` + offsets 0/2/4 where retail keeps s2 = sp+24
   (normals base) and offsets 64/66/68. Net instruction count identical.
   Preset already screened in round 441: cdk 69.55, gcc 2.6.0 70.98, Default -O3
   75.58, so Default -O2 is right.
   Permuter: four runs before this round (last from the 82.88 body, base 3818 ->
   3413 PERMUTER_BETTER, find not portable). Not re-run this round because the body
   is at 84.01 with a NAMED structural residual rather than a register tie.
*/




extern int g_FieldActorAllocCount[];

// Three spellings here are load-bearing for the match, all measured: the
// offset-first cast sum on both actor reads (a plain &g_FieldActors[actorIndex]
// emits the mirrored `addu` and scores 99.82), the empty do-while that keeps the
// spriteFlags store ahead of the second base read (without it 92.98), and the
// actorStatus local that pins the status lhu before the pActorData load (without
// it 98.51). The untouched 0x60-byte local is retail's 0x88 frame, not debris.
void FieldAllocActorData(int actorIndex) {
    int numWords = sizeof(ActorData) / sizeof(u_int);
    int i;
    u_int* pData;
    ActorData* pActor;
    FieldActorModelData* pModelData;
    FieldActor* pFieldActor;
    FieldActor* pSlot;
    short actorStatus;
    u8 unused[0x60];

    if (actorIndex < g_FieldActiveActorCount) {
        g_FieldActorAllocCount[0]++;
        *(ActorData* volatile*)&g_FieldActors[actorIndex].pActorData = HeapAlloc(sizeof(ActorData), 0);
        pData = (u_int*)g_FieldActors[actorIndex].pActorData;
        for (i = 0; i < numWords; i++) {
            *pData++ = 0;
        }
        pFieldActor = (FieldActor*)(actorIndex * sizeof(FieldActor) + (u32)g_FieldActors);
        pFieldActor->spriteFlags = 0;
        do {
        } while (0);
        pSlot = (FieldActor*)(actorIndex * sizeof(FieldActor) + (u32)g_FieldActors);
        actorStatus = pSlot->status;
        pActor = pFieldActor->pActorData;
        do {
            if (actorStatus & 0x2000) {
                pModelData = pSlot->pModelData;
                pActor->pScriptWorkWords = HeapAlloc(0x80, 0);
                if (pModelData->pScripts != NULL) {
                    for (i = 0; i < pModelData->pScripts->numScripts; i++) {
                        pModelData->pScripts->pScripts[i].pCallback = FieldPopActorScriptWorkWord;
                        ((u_int*)pActor->pScriptWorkWords)[i] = 0;
                    }
                }
            }
            func_80080A74(actorIndex);
            g_FieldActors[actorIndex].pShadow = HeapAlloc(0x70, 0);
            // the one-iteration do-while keeps cc1 scheduling the tail as one unit
        } while (0);
        FieldInitShadowQuad((Quad*)g_FieldActors[actorIndex].pShadow);
    }
}



// func_8008110C owns this unit's five debug strings in .rodata (EVENT CODE,
// MOV CHECK0-3); converting it needs them defined here as const char[0xC].
extern s32 D_800C3910;
extern s32 g_FieldActorModelPointerIndex;
extern s32 g_FieldActorUpdateComplete;
extern u_char g_FieldPartyMoveInProgress;
extern s32 g_PlayerActorIndex;
void FieldScriptRunActorRoutines(void);
void func_80281B00(const char* pName);
// the five strings this stub owns in .rodata (0x11C, misc8's range); the body
// below needs them declared, and converting the stub means defining them here
// as const char[0xC] or the unit's .rodata range comes up 0x54 bytes short.
extern const char D_8006FC0C[];
extern const char D_8006FC18[];
extern const char D_8006FC24[];
extern const char D_8006FC30[];
extern const char D_8006FC3C[];
void func_80082620(int actorIndex, FieldActor* pFieldActor, ActorData* pActor);
void FieldUpdateActorMovement(int actorIndex, FieldActor* pFieldActor, ActorData* pActor);
void FieldUpdatePlayerActorContact(int actorIndex, FieldActor* pFieldActor, ActorData* pActor);
s32 func_80084A40(int actorIndex, int y, FieldActor* pFieldActor, ActorData* pActor, int arg4);
void func_8008399C(int actorIndex, FieldActor* pFieldActor, ActorData* pActor);
void func_800815F0(void);
void FieldSetGearModelAnimationForActor(int arg0, int actorId, FieldActor* pActor);
void SpritePlayAnimation(int, int);

/* 98.13% (315 insns / 1260 bytes vs retail 313 / 1252: two instructions too
   many). Everything structural matches - every branch, every call, both extra
   loops, the five debug strings and the g_FieldActorUpdateComplete tail (retail materialises
   the 1 in each of the three predecessors; a plain 'g_FieldActorUpdateComplete = 1;' does that
   by itself). What is left is register assignment and two schedules:
   (1) first loop: retail keeps the count in a1 and the byte-offset biv in a0 and
       the actor-data pointer in v1; this body gets count a0 / biv v1 / actor v0-s0.
   The THREE one-iteration do-while blocks there are load-bearing: without them
       cc1 hoists the next statement's g_FieldActors load above the previous
       lh/sh and the loop loses four load-delay nops. With them the loop is
       instruction-for-instruction retail's (89.82 -> 93.18 just for the blocks,
       and writing the copy as CONV_TO_GTE(x) - not a (s16*) cast - is what
       makes the load 'lh' instead of 'lhu').
   (2) arm 2 (flags & 0x1000000): the two volatile stores are load-bearing (they
       keep the store ahead of the reload of g_FieldActors), the do-while is
       there to keep the SpritePlayAnimation argument setup out of the pData
       group; one extra nop remains after the sprite base load.
   (3) arm 3 (flags & 0x200000): 'addu a2,s3,a2' (retail) vs 'addu a2,a2,s3'.
   (4) func_8008399C's two g_FieldActors loads come out in the other order
       (argument evaluation vs register priority).
   Tried: the plain three statements, one do-while around all three, three
   distinct pointer locals, the count as its own statement vs in the for-init,
   the actor chain inline vs in a local at each site. Permuter: 1673 iterations,
   base 751 -> best 591, but the candidate moves SpritePlayAnimation out of the
   curAnimationId != animationOverride test, which retail does not do (its beq
   jumps past the jal) - rejected as wrong code.
*/
/* PARKED R419 98.13% (315 insns / 1260 bytes vs retail 313 / 1252: two nops that
   retail fills with an instruction it placed earlier). Both excess sites are +4
   bytes, so every branch offset carries the +8 - that is why 40 of the 50 diff
   hunks are offsets, not code. The real residuals, in diff order:
   (1) loop 1 registers: retail count a1 / biv a0 / actor-data v1, ours a0 / v1 / s0
       (same instruction shapes, pure allocation tie; the count local and the
       for-init count were both measured).
   (2) arm 2: retail's `lh a1,234(s0)` sits in the load-delay slot of the
       `lw v0,0(v0)` that reloads g_FieldActors; ours loads it after
       `addu v0,s3,v0` / `lw a0,4(v0)`, so that slot is a nop.
   (3) arm 3: `addu a2,s3,a2` (retail, offset-first) vs ours `addu a2,a2,s3`; the
       a0/a1 pair of the store is mirrored too.
   (4) third loop: retail forms the walker in a temp (`addu a1,s3,v0`,
       offset-first), reads status through it and copies `move s1,a1` into the
       beqz slot; ours forms it in place (`addu s1,v0,s3`, base-first) and its
       slot is a nop.
   (5) func_8008399C: its two g_FieldActors loads come out in the other order.
   R419 measured: (3) written as plain subexpressions (`g_FieldActors[i].pSpriteData,
       g_FieldActors[i].pActorData->animationOverride, &g_FieldActors[i]`) is
       96.35 / 319 - cc1 re-forms the table address per argument instead of CSEing
       it, so the offset-first `addu` is not reachable that way; (4) written as the
       assignment embedded in the condition
       (`if (!((pFieldActor = &g_FieldActors[i])->status & 0xF00))`) is unchanged
       98.13 / 315 - cc1 still coalesces the temp into the walker. Prior rounds:
       splitting the status read onto `g_FieldActors[i]` (96.04 / 322), `while`
       for the first loop (96.22 / 319), three pointer locals, the plain three
       statements, one do-while around all three, permuter (best 591 but it moved
       SpritePlayAnimation out of the curAnimationId test - wrong code).
   Both excess instructions are scheduler slots (a load-delay nop retail fills
   with an independent load), so this is not a source-shape job.
   Since R432 the five debug strings are NOT needed in C: the unit's rodata is
   linked as an anonymous blob (config/field.yaml [0x11C, rodata]), so defining
   them here would duplicate the blob's symbols - keep them extern. */
// PARKED R432 98.13% (315 insns / 1260 bytes vs retail 313 / 1252) - unchanged after
// unpark and re-measure; the R419 analysis below stands, plus one new mechanism:
// site A's nop is MASPSX LOAD-DELAY FILLING, not a scheduler slot. cc1 emits
// lw $2,g_FieldActors / #nop / addu $2,$19,$2 / lw $4,4($2) / lh $5,234($16) / jal
// (build/src/field/main/misc8.c.s, at the SpritePlayAnimation call), i.e. the second
// argument is emitted LAST because expand_call loads a0 before a1; retail has
// lw v0,0(v0) / lh a1,0xEA(s0) / addu v0,s3,v0 / lw a0,4(v0) / jal, so its toolchain
// moved an independent instruction up into the load-delay slot and maspsx inserted a
// nop instead. No source order produces retail's: a pre-call local for the second
// argument puts the lh BEFORE the lui %hi(g_FieldActors) that opens the call, and
// pSprite = g_FieldActors[i].pSpriteData; SpritePlayAnimation(pSprite, ...) is folded
// back to the same 98.13 / 315 (both measured this round).
// Site 2's move s1,a1 is the other two-pseudo CSE: retail's status test and the body
// pointer are different pseudos (cse1 copies one into the other), while every spelling
// of the address gives one pseudo allocated to $s1.
// R432 preset screen (whole unit, try_flags --all): Default = every other C function
// 100.00 and this one 98.13; gcc-2.6.0 = this 93.29 AND seven matched functions drop
// (FieldSetGearModelAnimationForActor 95.51, FieldGetDistanceScaledValue 98.33,
// FieldUpdateMotionSlotSteps 97.58, FieldUpdateMotionSlots 95.43,
// FieldScriptConfigureDefaultParticleBank 96.29, FieldScriptSoftReset 77.50), so the
// unit stays Default - no preset lead. This function alone: -O3 90.1, -G0 98.13 (no
// change), 2.7.2-cdk 93.99, 2.6.0 93.29. Do not reopen without a new lever.
// PARKED R553 98.55% (315 insns / 1260 bytes vs retail 313 / 1252). Two new mechanisms this round (park was 98.13):
// (1) LOOP 1's actor-data pointer MUST BE ITS OWN LOCAL, separate from the walker the later loops use - retail
// keeps it in caller-saved v1 there and reaches s0 only where the value is live across the calls in loop 2, so
// one shared pActor variable forces s0 in loop 1 and rotates count/biv with it (98.13 -> 98.45; loop 1's
// registers then match retail exactly).
// (2) ARM 3 (flags & 0x200000): building pCurActor with the OFFSET-TERM-FIRST cast sum
// (FieldActor*)(i * sizeof(FieldActor) + (u32)g_FieldActors) gives retail's offset-first addu a2,s3,a2 where
// the typed &g_FieldActors[i] mirrors it (98.51); giving arm 3 its own actor-data local (pGearData, apart from
// arm 2's pData) is worth 98.45 -> 98.51.
// Residual is TWO load-delay nops: loop 1's addiu s2,s2,1 (retail fills the third lw v1,76(v0) slot and emits
// the increment before the z group sh; ours emits it after the last sh) and the third loop's move s1,a1 (retail
// forms the walker in an offset-first temp a1, reads status through it and copies into s1 in the beqz slot;
// ours forms it in s1 base-first and leaves a nop).
// Measured dead this round: the third loop's status test split onto g_FieldActors[i], and onto the same
// offset-first cast sum with the pointer local also a cast sum - both 96.45 / 322 insns, the base load
// duplicates (retail has ONE lui/lw g_FieldActors per iteration and two sums, i.e. a cse1 copy). Arm 2's
// second-argument lh position is unchanged (see R432).
// R562: re-measured LIVE, 98.55% / 1260 bytes / 315 insns against retail's 1252 / 313 - the two surplus
// insns are exactly the two nops above, nothing else moved. Two more spellings measured dead: (a) the third
// loop's status test re-written as `if (!(g_FieldActors[i].status & 0xF00)) continue;` BEFORE
// `pFieldActor = &g_FieldActors[i];` - 96.45 / 1288 / 322, the g_FieldActors base load duplicates because
// cse1 will not share the address sum across the `continue`'s branch; (b) loop 1 with the three do-while(0)
// wrappers dropped (six plain statements) - 95.20 / 1232 / 308, cc1 folds the three pActorData groups back
// together. So both rows are reorg/local_alloc, not a statement-order tie: retail's `move s1,a1` is a copy
// of a caller-saved sum temp into the loop-live pFieldActor, and gcc computes the sum straight into $s1
// here, which deletes the insn the beqz slot is filled from.
// PARKED R602 98.55% (315 insns / 1260 bytes vs retail 313 / 1252). Re-measured after unpark: unchanged from R553/R562, so the note is accurate. NEW axis measured and closed this round: -fschedule-insns (cc1's sched1, the one scheduling pass the Default preset does not run and the only mechanism that fills a LOAD-delay slot rather than a branch slot - both residuals are exactly that). Same body, task-1 scheduling on: 98.55, byte-identical score, so the missing slot fills are not sched1's. Not usable as a unit preset either way since the note above already fixes the two residuals as maspsx nop insertion + a cse1 copy.
// PARKED R637 98.58% (315 insns / 1260 bytes vs retail 313 / 1252; 82 differing lines). Body re-measured live after unpark: unchanged from R553/R602 (98.55) until the loop-3 spelling below. NEW R637, first improvement on this park in five rounds: loop 3's address written INDEX-FIRST as a cast - 'pFieldActor = (FieldActor*)(i * sizeof(FieldActor) + (u32)g_FieldActors);' instead of '&g_FieldActors[i]' - gives retail's addu operand order ('addu s1,s3,v0' against retail's 'a1,s3,v0'; the array form emits 'addu s1,v0,s3') and measures 98.58 / same 315 / 82 lines. Second new datapoint: a TWO-variable loop-3 form (status test through a temp, then pFieldActor = temp after the continue) DOES materialise the copy retail has ('move s1,a2' after the beqz) which confirms the missing instruction is reachable - but gcc keeps reading the later fields through the temp ('lw s0,76(a2)'), leaves a nop in the beqz slot, and the body measures 98.04 / 92 lines, so the copy and the reads-through-the-copy never come together. Residuals, all scheduler/local_alloc: (1) loop 1's counter increment - retail puts 'addiu s2,s2,1' in the load slot of the third group's 'lw v1,0x4C(v0)' (a nop in this body, +1 insn); (2) SpritePlayAnimation's second argument - retail reads 'lh a1,0xEA(s0)' in the load slot of 'lw v0,%lo(g_FieldActors)' where this body nops (+1 insn); (3) the loop-3 copy above; (4) the tail's two g_FieldActors loads differ only in their order (v1/a1). Do not re-run sched1 (R602 closed it) or the do-while unwrap (R562).
// PARKED R659 98.58% (315 insns / 1260 bytes vs retail 313 / 1252; 82 differing lines). IMPORTANT: the body this round inherited measured 98.04 / 92 lines, i.e. R637's 98.58 spelling had been LOST - it had been re-parked with the two-variable loop-3 form (pCurActor temp plus 'pFieldActor = pCurActor', which materialises the copy but reads every later field through the temp: 'lw s0,76(a2)', 'move s1,a2', +1 insn). Restored: loop 3 forms the walker ONCE, index-first as a cast sum, in pFieldActor itself - 'pFieldActor = (FieldActor*)(i * sizeof(FieldActor) + (u32)g_FieldActors); if (!(pFieldActor->status & 0xF00)) continue; pActor = pFieldActor->pActorData;' - which gives retail's offset-first 'addu s1,s3,v0' and 98.58 / 82 lines. Two surplus insns remain, both delay-slot fills, nothing else moved: (1) loop 1's 'addiu s2,s2,1' - retail has it in the load-delay slot of the third group's 'lw v1,0x4C(v0)', this body emits it after the last 'sh' (a nop in that slot); (2) arm 2's second argument - retail reads 'lh a1,0xEA(s0)' in the load-delay slot of 'lw v0,%lo(g_FieldActors)' where this body nops (cc1's expand_call emits the a0 tree first, then the lh). Third residual, no size cost: arm 3 loads g_FieldActors into v0 where retail uses a2, and the tail's two g_FieldActors loads come out in the other order. Not re-opened this round: sched1 (R602), the do-while unwrap (R562), -O3/-G0/cdk/2.6.0 (R432). No permuter run: below the 99% gate for it, and R419's candidate was wrong code.
// PARKED R668 99.09% (314 insns / 1256 bytes vs retail 313 / 1252; 71 differing lines). NEW THIS ROUND: loop 1's surplus instruction is CLOSED, 98.58 -> 99.09. Mechanism: the counter increment has to be a post-increment INSIDE the z group, in its OWN one-iteration do-while, i.e. 'do { pLoopActor = g_FieldActors[i++].pActorData; } while (0);' followed by 'do { pLoopActor->prevPosition.z = CONV_TO_GTE(pLoopActor->position.vz); } while (0);' with the for-header written 'for (i = 0; i < fieldActorCount;)'. Then cc1 emits 'lw v1,76(v0) / addiu s2,s2,1' and maspsx drops the load-delay nop, which is retail's slot fill exactly. Measured on the way (all worse): 'g_FieldActors[i++].pActorData' with the store in the SAME do-while is 97.81 / 1256 / 314 (the bump lands after the lh, so the slot still nops); the plain for-header increment is 98.58 / 1260 / 315. So the residual is now ONE instruction, site (2) only: arm 2's SpritePlayAnimation - retail is 'lw v0,%lo(g_FieldActors) / lh a1,234(s0) / addu v0,s3,v0 / lw a0,4(v0) / jal' and this body emits the lh AFTER 'lw a0,4(v0)', so the load slot of the g_FieldActors load keeps a nop. cc1's expand_call evaluates a0's whole tree before a1 (build/src/field/main/misc8.c.s), so the lh would have to belong to a statement that ends between the volatile load and the addu; a named 'FieldActor* pActors = g_FieldActors;' local (with and without a do-while barrier) is propagated back into the call and compiles byte-identically (99.09 / 314 unchanged), and a single-use temp cannot survive cse1. ALSO CLOSED THIS ROUND: -fschedule-insns2 and -fschedule-insns -fschedule-insns2 both score 99.09 for this function (identical to -O2 and to -fno-schedule-insns2), so the two slot fills are not sched2's either - R602 had closed sched1 only. Permuter: permute.sh cannot run this body at all ('conversion to non-scalar type requested', base.c does not compile) - the known parser wall, so no permuter candidate exists for this park.
// PARKED R778 99.09% (314 insns / 1256 bytes vs retail 313 / 1252; 71 differing lines). Re-measured live after unpark: unchanged from R668/R677. The three residuals are each a named closed class:
// (1) ARM 2 is the one size cost. Retail is 'lw v0,%lo(g_FieldActors) / lh a1,234(s0) / addu / lw a0,4(v0) / jal'; this body
//     gets a maspsx nop in that load slot because cc1's own output (build/src/field/main/misc8.c.s, the SpritePlayAnimation
//     call) is 'lw $2,g_FieldActors / #nop / addu / lw $4,4($2) / lh $5,234($16)' - expand_call emits the a0 tree first and
//     the a1 lh last, and reorg fills a LOAD slot only from the immediately following insn, so retail's filler is not in our
//     RTL at all (levers.md c-a-call-second-argument-is-emitted-last). Closed on the other axes too: a named table-pointer
//     statement is deleted and re-emitted (R677), -fschedule-insns (R602) and -fschedule-insns2 (R668) score identically.
// (2) LOOP 3 costs no bytes: retail is 'addu a1,s3,v0 / lhu v1,88(a1) / andi / beqz / addu s1,a1 (the copy, in the branch
//     slot) / lw s0,76(s1)', this body forms the sum straight into s1 and nops that slot. The copy is the copy-propagation
//     closure already proved on this unit's func_800831F4 (levers.md, round 659: a missing copy of a loaded value is
//     closure, not a spelling) - the tested pseudo IS the value, so cse1 plus local-alloc copy propagation unify every
//     two-variable spelling (R637 measured the surviving-copy form at 98.04).
// (3) arm 2's pData block hand-out (here 'lw v0,76(v0) / lhu v1,234(v0)', retail 'lw v1,76(v0) / lhu v0,234(v1)') - same
//     size, pure local-alloc tie.
// NEW R778: the loop-3 status test written through the typed array FIRST (if (!(g_FieldActors[i].status & 0xF00)) continue;
// above the cast-sum assignment) is 96.96 / 1284 bytes / 321 insns - cse1 does not share the address sum across the beqz,
// re-confirming R562 on the cast-sum spelling. permute.sh re-tried and still cannot compile the body ('conversion to
// non-scalar type requested', permuter/func_8008110C/log.txt), so no candidate exists for this park.
// PARKED R677 99.09% (314 insns / 1256 bytes vs retail 313 / 1252; 71 differing lines). Re-measured live after unpark: unchanged from R668, so the note below is accurate. ONE measured addition this round, closing the last source-side handle on the arm-2 residual: the volatile table-pointer statement is NOT a pin. A named 'FieldActor* pActors = g_FieldActors;' statement followed by 'short animationId = pActor->animationOverride;' and the call written off the local ('((FieldActor*)(i * sizeof(FieldActor) + (u32)pActors))->pSpriteData') is still 99.09 / 1256 / 314 - cc1 deletes the statement's volatile load and re-emits a single 'lw $2,g_FieldActors' at the call, so the statement boundary between the base load and the addu does not exist. The lever c-a-call-second-argument-is-emitted-last names this residual as a closed wall (retail's assembler fills the slot; expand_call emits the a1 load last, cc1's own .s has the '#nop'). Permuter re-tried and still cannot run the body: 'Unable to compile .../base.c', 'conversion to non-scalar type requested' at two lines of the macro-randomised preprocess, so no candidate exists. Loop 3's move/nop and the tail's load order stay as R637 measured (equal size, unreachable).
#ifndef NON_MATCHING
INCLUDE_ASM("asm/field/nonmatchings/main/misc8", func_8008110C);
#else
void func_8008110C(void) {
    FieldActor* pFieldActor;
    FieldActor* pCurActor;
    ActorData* pLoopActor;
    ActorData* pActor;
    ActorData* pData;
    ActorData* pGearData;
    SpriteData* pSprite;
    int fieldActorCount;
    int i;

    D_800C3910 = -1;
    FieldScriptRunActorRoutines();
    fieldActorCount = g_FieldActiveActorCount;
    for (i = 0; i < fieldActorCount;) {
        do {
            pLoopActor = g_FieldActors[i].pActorData;
            pLoopActor->prevPosition.x = CONV_TO_GTE(pLoopActor->position.vx);
        } while (0);
        do {
            pLoopActor = g_FieldActors[i].pActorData;
            pLoopActor->prevPosition.y = CONV_TO_GTE(pLoopActor->position.vy);
        } while (0);
        do {
            pLoopActor = g_FieldActors[i++].pActorData;
        } while (0);
        do {
            pLoopActor->prevPosition.z = CONV_TO_GTE(pLoopActor->position.vz);
        } while (0);
    }
    if (g_FieldSystemMode == 0) {
        func_80281B00(D_8006FC0C);
    }
    g_FieldActorModelPointerIndex = 0;
    for (i = 0; i < g_FieldActiveActorCount; i++) {
        pFieldActor = &g_FieldActors[i];
        pActor = pFieldActor->pActorData;
        if ((pFieldActor->status & 0xF80) != 0x200) {
            continue;
        }
        if (!(pActor->scriptFlags.flags & 0x10001)) {
            if ((pActor->flags & 0x600) != 0x200) {
                pActor->curWalkmeshTriMaterial = FieldActorGetWalkmeshTriMaterial(pActor);
                func_80082620(i, pFieldActor, pActor);
                FieldUpdateActorMovement(i, pFieldActor, pActor);
            }
            continue;
        }
        if (pActor->flags & 0x1000000) {
            if (!(pActor->scriptFlags.flags & 0x10000)) {
                if (pActor->curAnimationId != pActor->animationOverride) {
                    do {
                        // volatile: the stores have to stay ahead of the reloads of g_FieldActors below
                        *(volatile s16*)&pActor->animationOverride = 2;
                        pData = g_FieldActors[i].pActorData;
                        pData->curAnimationId = pData->animationOverride;
                    } while (0);
                    SpritePlayAnimation(g_FieldActors[i].pSpriteData, pActor->animationOverride);
                }
                continue;
            }
        }
        if (pActor->flags & 0x200000) {
            pGearData = g_FieldActors[i].pActorData;
            if (pGearData->curAnimationId != pGearData->animationOverride) {
                *(volatile s16*)&pGearData->curAnimationId = pGearData->animationOverride;
                pCurActor = (FieldActor*)(i * sizeof(FieldActor) + (u32)g_FieldActors);
                FieldSetGearModelAnimationForActor(pCurActor->pSpriteData,
                    pCurActor->pActorData->animationOverride, pCurActor);
            }
        }
    }
    if (g_FieldSystemMode == 0) {
        func_80281B00(D_8006FC18);
    }
    pFieldActor = &g_FieldActors[g_PlayerActorIndex];
    FieldUpdatePlayerActorContact(g_PlayerActorIndex, pFieldActor, pFieldActor->pActorData);
    if (g_FieldSystemMode == 0) {
        func_80281B00(D_8006FC24);
    }
    for (i = 0; i < g_FieldActiveActorCount; i++) {
        pFieldActor = (FieldActor*)(i * sizeof(FieldActor) + (u32)g_FieldActors);
        if (!(pFieldActor->status & 0xF00)) {
            continue;
        }
        pActor = pFieldActor->pActorData;
        if ((pActor->flags & 0x600) == 0x200) {
            continue;
        }
        if ((pFieldActor->status & 0xF80) != 0x200) {
            continue;
        }
        if (pActor->scriptFlags.flags & 0x10001) {
            continue;
        }
        if (i == g_PlayerActorIndex) {
            continue;
        }
        func_80084A40(i, 0x7FFFFFFF, pFieldActor, pActor, 0);
        pSprite = g_FieldActors[i].pSpriteData;
        if (*(u_short*)&((SpriteDataI3*)pSprite->field_0x7C)->field_0xC == 1) {
            pActor->scriptFlags.flags &= ~0x800;
        }
    }
    if (g_FieldSystemMode == 0) {
        func_80281B00(D_8006FC30);
    }
    if (g_FieldControl.isRandomEncountersEnabled == 0) {
        if (g_FieldPartyMoveInProgress == 0) {
            func_8008399C(g_PlayerActorIndex, &g_FieldActors[g_PlayerActorIndex],
                g_FieldActors[g_PlayerActorIndex].pActorData);
        }
    }
    g_FieldActorUpdateComplete = 1;
    func_800815F0();
    if (g_FieldSystemMode == 0) {
        func_80281B00(D_8006FC3C);
    }
}
#endif











typedef struct {
    /* 0x00 */ u_int scriptFlags;
    /* 0x04 */ u_int flags;
    /* 0x08 */ s16 positionX;
    /* 0x0A */ s16 positionY;
    /* 0x0C */ s16 positionZ;
    /* 0x0E */ s16 unk0E;
    /* 0x10 */ u_short spriteField84;
    /* 0x12 */ s16 animationId;
    /* 0x14 */ s16 rotation;
    /* 0x16 */ u_short walkmeshTriIds[4];
    /* 0x1E */ u_short unk1E;
    /* 0x20 */ IVEC3 step;
    /* 0x2C */ s32 unk2C;
    /* 0x30 */ IVEC3 normal;
    /* 0x3C */ s32 unk3C;
    /* 0x40 */ u_int walkmeshTriMaterial;
    /* 0x44 */ u8 walkmeshId;
    /* 0x45 */ undefined8 pad45[3];
} FieldActorRenderPacket; // Size: 0x48

extern FieldActorRenderPacket g_FieldSpriteUpdateRing[];
extern volatile s32 g_FieldSpriteUpdateIndex[];
extern s32 D_800C3910;
extern u_char g_FieldPartyMoveInProgress;
extern u8 g_FieldPlayerWalkForced;
extern s32 g_PlayerActorIndex;
int FieldCharacterIdToPartyId(int characterId);
void FieldSetSpriteStepFromAngle(SpriteData*, s16, FieldActor*);

// This unit only tests the party slot against zero, and the original loads it signed.
extern s16 g_FieldPlayerActorPartySlot;

/* R542 88.19% (1664 bytes / 416 insns; retail 1636 / 409). The parked body did
//    NOT COMPILE as stored (every ring decl - FieldActorRenderPacket, g_FieldSpriteUpdateRing,
//    g_FieldSpriteUpdateIndex, FieldPlayerActorPartySlotView - sat BELOW the stub,
//    between it and func_80081C54's park); they are now moved above the stub, no
//    other change, and the honest re-measure is the 80.80 the R430 note claimed.
//    TWO EDITS SINCE, both kept:
//    (1) 80.80 -> 84.68: drop the 'volatile s32* pUpdateIndex' local and write
//        g_FieldSpriteUpdateIndex[partyId] inline at all 18 ring sites, as the R430
//        note recommended. Retail re-forms the 3-insn index address per access.
//    (2) 84.68 -> 88.19: the second animation sync loads the ring animationId ONCE
//        into a block-local ('{ s16 animId = g_FieldSpriteUpdateRing[...].animationId; if (animId
//        != pActorData->curAnimationId) ... }'). The old form re-read the ring inside
//        the arm, and since the index is volatile that second read could not be CSE'd:
//        +7 insns and a whole extra address form. This is retail's a0 (load) / v1
//        (copy for the sh) / bgez a0 shape.
//    RESIDUAL NOW: exactly 7 instructions, and SIX of them are the step+normal group
//    (the only remaining 'lui at,%hi(D_800B1520) / addu at,at,v0 / lw %lo(at)' sites,
//    6 accesses = +6). Retail la's D_800B1520 into fp at the loop preheader and
//    D_800B1510 into t1 at first use, then 'addu v0,v0,<base>' + 'lw 0/4/8(v0)'; this
//    body gets the  macro form per access, i.e. it is the loop.c GIV REDUCTION of
//    lever a-loop-hoists-a-symbolic-table-base-but-straight-line-code-does-not, not a
//    spelling of the load: both are the same address, and the reason this build
//    declines the hoist is that it spends the register on the constant 1 for
//    'g_FieldPartyMoveInProgress == 1' ('li s8,0x1' + 'bne v1,s8' where retail has
//    'ori t1,zero,0x1' inline). Round 471's alias trick (two __asm__ aliases of the
//    same symbol to bend the per-decl use count) is the next probe; the ring would
//    need aliases for BOTH the 0x20 and 0x30 offsets.
//    Also still differing, all register/order and none of them bytes: retail copies
//    the loop's pFieldActor into s4 and pActorData into s0 in the guards' delay slots
//    ('move s4,a2' / 'move s0,a0') where this body colours them s1/s0 from birth;
//    retail loads pActorData->curWalkmeshTriMaterial (0x14) before the
//    moveInProgress test, ours after it; retail's frame is 0x60, ours 0x58; and the
//    'curAnimationId == 6' arm is a 'beq' to a block retail placed after the other arm
//    where ours is a 'bne' over it (retail's block order, not a different test).
//    Preset screens carried over from R432 and unchanged: whole unit Default is best
//    (this function alone -O3 90.1, -G0 no change, 2.7.2-cdk 93.99, 2.6.0 93.29) and
//    2.6.0 drops seven already-matched unit functions, so no preset lead. */
/* R542b 89.40% (1644 bytes / 411 insns; retail 1636 / 409) - supersedes the
//    R542 note below, which measured 88.19 with the same body minus the last edit.
//    (3) 88.19 -> 89.40: the step+normal group (the last six 'lui at,%hi(D_800B1520)
//    / addu at,at,v0 / lw %lo(at)' sites, +6 insns) now goes through a pointer local
//    'FieldActorRenderPacket* pRing = g_FieldSpriteUpdateRing;' assigned once before the loop,
//    which makes cc1 keep the table base in a callee-saved register and emit retail's
//    5-insn 'sll/addu/sll/addu reg,reg,base/lw reg,<disp>' sequence. The only form
//    difference left there is the displacement split: retail la's the ADDRESS
//    D_800B1520 (= g_FieldSpriteUpdateRing+0x30) and stores at 0/4/8, this body holds the table
//    base and loads at 0x30/0x34/0x38 - same effective address, different immediate,
//    so objdiff can never read 100 on those six even when everything else matches.
//    Remaining: exactly 2 excess instructions, plus register/ordering diffs (retail
//    pFieldActor in s4 / pActorData in s0 copied in the guards' delay slots; retail's
//    curWalkmeshTriMaterial (0x14) load sits before the moveInProgress test; frame 0x60
//    vs 0x58; the 'curAnimationId == 6' arm is a 'beq' to a block retail placed after
//    the other arm where ours is a 'bne' over it; retail compares
//    g_FieldPartyMoveInProgress against an inline 'ori t1,zero,0x1' where ours spends
//    a callee-saved s8 on the constant). Preset screens unchanged from R432 (Default
//    is the unit's preset; 2.6.0 drops seven matched neighbours). */
// R549 91.60% (1608 bytes / 402 insns; retail 1636 / 409). NEW since R542b: the position block was +6 insns, not a register tie - retail calls each 't[i] << 16' ONCE into a temp and stores the product twice ('lw v0,t[0] / sll / sw v0,sprite.x / sw v0,actor.vx'), while the field-expression form reloads t[0] after the sprite store because pSpriteData->position may alias pFieldActor->transformMatrix. Three s32 temps (positionX/Y/Z) closed 6 insns and +2.20 points. Parked body is that one.
//    The 6 step+normal sites are now the ONLY size residual and they are two different shapes: RETAIL HOISTS the normal base (preheader 'lui/addiu s8,D_800B1520' = &g_FieldSpriteUpdateRing[0].normal, then 'addu v0,v0,s8 / lw 0/4/8(v0)') and FORMS the step base inline once per iteration ('lui t1,%hi(D_800B1510); addiu' after the first index load, then 'addu v0,v0,t1 / lw 0/4/8'), because s8 is the last free callee-saved register. The parked 'FieldActorRenderPacket* pRing' local reproduces the hoisted 2-insn form but with base g_FieldSpriteUpdateRing and displacements 0x30/0x34/0x38 for the normals and 0x20/0x24/0x28 for the steps, which never links.
//    MEASURED this round on that body: (a) 'u8* pRingNormal = (u8*)g_FieldSpriteUpdateRing + 0x30;' + '*(s32*)(pRingNormal + idx*sizeof(...))' gives retail's EXACT normal group ('addu v0,v0,s8 / lw 0x0/0x4/0x8(v0)', reloc g_FieldSpriteUpdateRing+0x30) but costs the pRingSteps; (b) the step group as 'IVEC3* p = &g_FieldSpriteUpdateRing[idx].step' reads the volatile index ONCE and shares the whole element address (392 insns, 88.27); (c) the step group as three plain 'g_FieldSpriteUpdateRing[idx].step.x/y/z' re-reads the index per access (retail's) but cc1 emits the $at form per access ('lui at,%hi(g_FieldSpriteUpdateRing+0x20); addu at,at,v0; lw %lo(at)') instead of hoisting the symbol part into t1 - 405 insns / 1620 bytes / 90.85, so the combined body (a)+(c) measures 90.85 and the pRing body 91.60 stays the best.
//    Still unexplained vs retail: retail loads ringFlags ('lw a2,%lo(g_FieldSpriteUpdateRing)(at)') BEFORE the g_FieldPartyMoveInProgress lbu and hoists curWalkmeshTriMaterial (0x14) above the test; the parked body has those two in the other order. Preset screens re-run this round: Default 91.60 is best, cdk drops ~30 already-matched unit functions (FieldFreeActorData 98.65, FieldActorGetWalkmeshTriMaterial 65.77, FieldUpdateActorMovement 94.67...), so no unit switch.
// R632 park lane, NEW BEST 93.59% (1616 bytes / 404 insns; retail 1636 / 409). Two edits over R549's 91.60 bought 1.99 points:
//    (1) THE PARK WAS READING THE WRONG GLOBAL: retail tests g_FieldPlayerWalkForced (0x800B21CF, lbu) where the old body read g_FieldPartyMoveInProgress (0x800B21CC) - two different bytes. Fixed, and its extern (u8) is now declared above the stub.
//    (2) retail loads pActorData->curWalkmeshTriMaterial (lw a0,0x14(s0)) BETWEEN the moveForced lbu and the bne, i.e. before the branch: hoisting it into a local ('walkmeshTriMaterial = pActorData->curWalkmeshTriMaterial;' right after the ringFlags read) reproduces that and 91.60 -> 93.52 on its own. Those two edits also cut the differing lines 243 -> 223.
//    (3) 93.52 -> 93.59 (1616 bytes, +8 over the typed form, 205 lines): the step group spelled as an ADDRESS-OF ('*(s32*)&g_FieldSpriteUpdateRing[idx].step.x/.y/.z') makes cc1 compute the address instead of folding the displacement, so it emits retail's inline 'lui t1,%hi(D_800B1510); addiu t1' form - but ONCE PER ACCESS (addends 0x20/0x24/0x28 are three different constant expressions) where retail CSEs ONE la of sym+0x20 and uses lw 0/4/8, so it is still 5 insns short and the allocator moves pFieldActor from s1 to s4.
//    MEASURED this round and worse: the same address-of idea with ONE shared constant base ('((IVEC3*)((u8*)&g_FieldSpriteUpdateRing[0].step + idx*0x48))->x/y/z' three times, 405 insns) 92.71 / 264 lines; a 'u8* pStep = (u8*)&g_FieldSpriteUpdateRing[0].step;' local + word stores 90.51 (gcc hoists the la and the reversed store order kills it); the typed 'pRing[idx].step.x' form (realistic C, 1608 bytes) 93.52.
//    WHAT REMAINS is one unresolved shape plus allocation: retail's normal group is 2 insns/access off a PREHEADER la of sym+0x30 in fp (this body: 2 insns/access off s7 = g_FieldSpriteUpdateRing with disp 0x30/0x34/0x38, so equivalent) but its step group is 2 insns/access off ONE per-iteration la of sym+0x20 in t1, and no spelling found yet produces one shared constant base with per-access index re-evaluation. The buddy function func_80081C54 (same ring, write direction) has the mirror-image park at 93.17.
// R665 93.59% (1616 bytes / 404 insns; retail 1636 / 409) - unchanged from R632 after unpark+re-measure. The whole 5-insn deficit is now located exactly, and it is two retail-only address forms, not a spelling of a load: (a) +3 in the prologue block - retail emits 'addiu sp,sp,-96 / lui v1 / addiu v1,%lo(g_FieldPlayerActorPartySlot) / <10 saves> / lh v0,0(v1) / nop / beqz / nop', i.e. a real la into a register plus both delay-slot nops, while this body gets the maspsx macro form 'lui v0 / lh v0,0(v0)' scheduled ABOVE the frame adjust with the saves filling both slots; measured this round: taking the address into a source pointer ('FieldPlayerActorPartySlotView* pPartySlot = &g_FieldPlayerActorPartySlot; if (pPartySlot->value != 0)') is BYTE-IDENTICAL to the field form (cc1 folds it back to the symbolic MEM), 93.59 / 404 / 1616; (b) +2 in the step group - retail la's D_800B1510 (ring+0x20) into t1 ONCE per iteration because fp is its last callee-saved register and holds ring+0x30 (the normal base), while this body holds the whole table base in s8 so both groups are 2 insns/access off displacements. Getting (b) needs TWO base registers to be live so one is rematerialised, which no measured spelling does (R632: address-of forms 90.85-93.52, shared-constant-base 92.71).
// R674 94.02% (1612 bytes / 403 insns; retail 1636 / 409) - NEW BEST, +0.43 over the R665 93.59. TWO edits:
//    (1) A SECOND ring base pointer split the two IVEC3 groups so each gets the address form retail uses: 'u8* pRingNormal = (u8*)&g_FieldSpriteUpdateRing[0].normal;' before the loop and 'u8* pRingStep = (u8*)&g_FieldSpriteUpdateRing[0].step;' + '*(s32*)(pRingStep + g_FieldSpriteUpdateIndex[partyId] * sizeof(FieldActorRenderPacket) + 0/4/8)' for the steps, with the 'pRing' whole-table local deleted so only one base competes for a callee-saved slot. Both groups are now INSTRUCTION-IDENTICAL to retail: preheader 'lui/addiu s8,%hi(g_FieldSpriteUpdateRing)+48' + 'addu v0,v0,s8' + 'lw 0/4/8' for the normals, and ONE in-loop 'lui/addiu t1,%hi(g_FieldSpriteUpdateRing)+32' reused by all three step accesses (retail's t1 = D_800B1510). The only residue there is the symbol spelling (retail names D_800B15xx, this body says base+disp), which diff_func folds.
//    (2) SEMANTIC FIX: the forced-walk arm stores to g_FieldSpriteUpdateIndex[PARTYID], not [0] - retail loads index[0] ('lw v0,0x0(s6)') and stores through s1, which is &g_FieldSpriteUpdateIndex[partyId] (formed at the 'addu s1,v0,s6' after FieldCharacterIdToPartyId and unchanged until then), i.e. 'index[partyId] = (index[0] + 1) & 0x1F;'. The old body was wrong code.
//    WHAT REMAINS, all compiler-side, 6 insns: (a) +3 prologue - retail emits a real 'la v1,%hi/%lo(g_FieldPlayerActorPartySlot)' (lui+addiu) then 'lh v0,0(v1) / nop / beqz / nop', this body gets the maspsx macro form 'lui v0 / lh v0,%lo(v0)' scheduled above the frame adjust with the saves filling both delay slots; re-measured this round: the (s16*)&global pointer spelling is folded back to the macro form (byte-identical), and a 'FieldPlayerActorPartySlotView*' pointer was already measured identical in R665, so no source spelling takes the address. (b) +2 - retail spends 'move s4,a2' (first loop) and 'move s4,a2' + 'lw s3,4(s4)' (second loop) because one value gets two pseudos; this body folds pFieldActor straight into the register it keeps, one insn shorter per loop. Both are allocator/scheduler outcomes, not spellings.
//    Also still differing and NOT size: the 'curAnimationId == 6 arm' layout (retail 'beq' to a block placed after the other arm, this body 'bne' over an inlined arm - same 4 insns, R542 measured it as block order) and pFieldActor/pSpriteData colouring (retail s4/s3, this body s1/s4).
// PARKED R685 94.02% (1612 bytes / 403 insns; retail 1636 / 409). SEMANTIC FIX this round, score unchanged: the arm-2 == test does NOT run on the forced-walk path. Retail's walkForced==1 arm is 'lw index0 / addiu / andi 0x1F / j .L8008191C / sw v0,0(s1)' - it jumps straight to the ringFlags&0x800 set/clear arm ('.L8008191C: andi v0,a2,0x800'), SKIPPING 'if (index[partyId] == index[0]) { ...; continue; }'. The R674 body had that arm falling into the == test (its j went to .L800818C8-equivalent) and cc1 then reused the delay-slot 'andi v0,a2,0x800' at the bne for the tail test, so the object carried ONE andi where retail has two. Spelling the walkForced arm as if/else with the whole 'if (!(ringFlags & 0x800)) {...}' block AND the == test nested inside the else is retail's CFG exactly, and the object now has retail's two andi (the second lands in the j delay slot where retail puts the 'sw', so the count is unchanged: 403 / 1612).
// R726 94.74% (1620 bytes / 405 insns; retail 1636 / 409) - NEW BEST, +0.72 over the R674/R685
//    94.02, differing lines 250 -> 160, and the register allocation now matches retail exactly
//    (a2 = the guard address temp, s4 = the walker, s0 = pActorData, s3 = pSpriteData).
//    THE TWO MISSING COPIES WERE A TWO-VARIABLE SOURCE: retail copies the iteration address into
//    the callee-saved walker with a real insn (loop 1: move s4,a2 after the bnez; loop 2:
//    move s4,a2 IN the bnez delay slot) because its guards read the actor through one pseudo and
//    the body carries another one across the calls. Spelling loop 1/2 with a guard-only local
//    (pLoopActor = (FieldActor*)(i * sizeof(FieldActor) + (int)g_FieldActors); for the three
//    continue guards, then pFieldActor = pLoopActor; before pActorData/pSpriteData) gives both
//    moves: 94.02 -> 94.74, 1612 -> 1620 bytes, +2 insns. Every earlier single-variable form
//    folded the pair into one pseudo and was one insn short per loop. pLoopActor is multi-def
//    (both loops define it), which is why copy propagation keeps the assignment.
//    RESIDUAL, 4 insns, both reorg/address-form, both re-measured this round:
//    (a) +3 prologue: retail emits a real la (lui v1 / addiu v1,%lo(g_FieldPlayerActorPartySlot))
//        then lh v0,0(v1) / nop / beqz / nop AFTER the ten saves, while this body gets the maspsx
//        folded form lui v0 / lh v0,%lo(v0) scheduled ABOVE the frame adjust with the saves
//        filling both slots. MEASURED DEAD this round: an unbounded array extern
//        (extern s16 g_FieldPlayerActorPartySlot[]; then g_FieldPlayerActorPartySlot[0]) is
//        BYTE-IDENTICAL - a single-use read folds through an array decl too, the
//        k-unbounded-array-extern lever needs the address to be a VALUE, not one load - and
//        a volatile s16 deref of the symbol also folds AND reads lhu where retail is lh (wrong).
//    (b) +1 second-loop preheader: retail has lw v0,g_FieldActiveActorCount / nop / blez with
//        its la of the normal base (s8) after the blez; this body fills that load-delay slot
//        with the la, one insn shorter. MEASURED: assigning pRingNormal at its first use INSIDE
//        the loop is 93.40 / 1628 bytes / 407 insns (gcse does not hoist it to retail's place and
//        the extra live value rotates the s-block), so the la placement is not a source handle either.
//    Also differing, no size: the three D_800B15xx ring relocations are spelled
//    g_FieldSpriteUpdateRing+disp (diff_func folds them, objdiff cannot - see R652 (C)), and the
//    curAnimationId == 6 arm is a beq to a block retail placed after the other arm where this
//    body is a bne over an inlined arm (block order, same insns). The function CANNOT link:
//    1620 bytes against retail 1636, all four missing insns in reorg slots.
// R736 94.74% (1620 bytes / 405 insns; retail 1636 / 409) - re-measured from the R726 body, unchanged. Six rounds (R632/R665/R674/R685/R726/R736) have measured this residual; it is compiler-side. Do not re-brief without a new mechanism.
//    WHAT REMAINS, 4 insns: (a) +3 prologue - retail is 'addiu sp,-96 / lui v1,%hi(partySlot) / addiu v1,v1,%lo / 10 saves / lh v0,0(v1) / nop / beqz / nop', i.e. cc1 materialised the ADDRESS into a register; this body gets the folded macro form 'lui v0,%hi / lh v0,%lo(v0)' emitted FIRST (before the frame adjust) with the saves filling both delay slots. (b) +1 second-loop preheader - retail reloads g_FieldActiveActorCount and puts the normal-base la after the blez, this body fills that load-delay slot with it.
//    R736 EVIDENCE THAT (a) IS UPSTREAM OF THE SOURCE SPELLING: build/src/field/main/misc8.c.s (cc1's own output) has 'lh $2,g_FieldPlayerActorPartySlot' as the FIRST instruction of the body, i.e. cc1 emits the bare macro load and maspsx expands it into the 2-instruction folded form; retail's object instead carries a cc1-emitted la pair plus a register-indirect lh. tools/scripts/cc1_probe.sh on this unit's real flags gives the same bare macro for 'if (g != 0)', 's16* p = &g; if (*p != 0)' and 's16 v = g; if (v != 0)', identical under -G8 and -G0, so every source spelling of a HImode global read folds.
//    R736 NEW SPELLING MEASURED DEAD: the round-474 array-decay alias (extern s16 g_FieldPartySlotAlias[] __asm__("g_FieldPlayerActorPartySlot"); then 'pPartySlot = g_FieldPartySlotAlias; if (*pPartySlot != 0)') is BYTE-IDENTICAL at 94.74 / 1620 / 405 - a single deref copy-propagates back into the symbolic MEM, so the alias lever needs two accesses (it worked on a read-modify-write, not on one load).
//    R736 PRESET SCREEN, all at or below the current 94.74: gcc-2.7.2-cdk 86.19, gcc-2.6.0 94.72, -O3 94.74, -G0 94.74. try_flags with a --maspsx variant (--expand-li, --aspsx-version=2.56 or 2.67, --dont-force-G0) fails to assemble, so the macro expansion cannot be re-shaped from the assembler flags either.
//    Also differing, no size: the three D_800B15xx ring relocations are spelled g_FieldSpriteUpdateRing+disp (diff_func folds them, objdiff cannot - R652 (C)), and the curAnimationId == 6 arm is a beq to a block retail placed after the other arm where this body is a bne over an inlined arm.
//    The function CANNOT LINK at 1620 against retail's 1636: all four missing insns sit in reorg slots.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/field/nonmatchings/main/misc8", func_800815F0);
#else
void func_800815F0(void) {
    FieldActor* pFieldActor;
    FieldActor* pLoopActor;
    ActorData* pActorData;
    SpriteData* pSpriteData;
    u8* pRingNormal;
    u8* pRingStep;
    u_int ringFlags;
    u_int walkmeshTriMaterial;
    int partyId;
    int i;
    int j;
    s32 positionX;
    s32 positionY;
    s32 positionZ;

    if (g_FieldPlayerActorPartySlot != 0) {
        for (i = 0; i < g_FieldActiveActorCount; i++) {
            pLoopActor = (FieldActor*)(i * sizeof(FieldActor) + (int)g_FieldActors);
            if (!(pLoopActor->pActorData->scriptFlags.flags & 0x1000000)) {
                continue;
            }
            if (i == g_PlayerActorIndex) {
                continue;
            }
            if (pLoopActor->status & ACTOR_STATUS_INVISIBLE) {
                continue;
            }
            pFieldActor = pLoopActor;
            pActorData = pFieldActor->pActorData;
            pSpriteData = pFieldActor->pSpriteData;
            if (pActorData->curAnimationId != pActorData->defaultAnimationId) {
                pActorData->curAnimationId = pActorData->defaultAnimationId;
                if (pActorData->curAnimationId < 0) {
                    pActorData->curAnimationId = 0;
                }
                FieldSetGearModelAnimationForActor(pSpriteData, pActorData->curAnimationId, pFieldActor);
            }
        }
    } else {
        pRingNormal = (u8*)&g_FieldSpriteUpdateRing[0].normal;
        pRingStep = (u8*)&g_FieldSpriteUpdateRing[0].step;
        for (i = 0; i < g_FieldActiveActorCount; i++) {
            pLoopActor = (FieldActor*)(i * sizeof(FieldActor) + (int)g_FieldActors);
            if (!(pLoopActor->pActorData->scriptFlags.flags & 0x1000000)) {
                continue;
            }
            if (i == g_PlayerActorIndex) {
                continue;
            }
            if (pLoopActor->status & ACTOR_STATUS_INVISIBLE) {
                continue;
            }
            pFieldActor = pLoopActor;
            pActorData = pFieldActor->pActorData;
            pSpriteData = pFieldActor->pSpriteData;
            partyId = FieldCharacterIdToPartyId(pActorData->characterId);
            if (partyId == -1) {
                continue;
            }
            FieldSetSpriteStepFromAngle(pSpriteData, g_FieldSpriteUpdateRing[g_FieldSpriteUpdateIndex[partyId]].rotation, pFieldActor);
            ringFlags = g_FieldSpriteUpdateRing[g_FieldSpriteUpdateIndex[partyId]].scriptFlags;
            walkmeshTriMaterial = pActorData->curWalkmeshTriMaterial;
            if (g_FieldPlayerWalkForced == 1) {
                g_FieldSpriteUpdateIndex[partyId] = (g_FieldSpriteUpdateIndex[0] + 1) & 0x1F;
            } else {
                if (!(ringFlags & 0x800)) {
                    pActorData->flags &= ~0x1000;
                    if (!(walkmeshTriMaterial & 0x420000)) {
                        if (D_800C3910 == -1) {
                            if (pSpriteData->groundY == ((s16*)&pActorData->position)[3]) {
                                if (pActorData->curAnimationId == 6) {
                                    pActorData->flags |= 0x1000;
                                    continue;
                                }
                                if (pActorData->curAnimationId != pActorData->defaultAnimationId) {
                                    pActorData->curAnimationId = pActorData->defaultAnimationId;
                                    if (pActorData->curAnimationId < 0) {
                                        pActorData->curAnimationId = 0;
                                    }
                                    FieldSetGearModelAnimationForActor(pSpriteData, pActorData->curAnimationId,
                                        pFieldActor);
                                }
                                continue;
                            }
                        } else {
                            int offset;

                            if (partyId == 1) {
                                offset = 10;
                            } else {
                                offset = 20;
                            }
                            if (((g_FieldSpriteUpdateIndex[0] + offset) & 0x1F) !=
                                g_FieldSpriteUpdateIndex[partyId]) {
                                continue;
                            }
                        }
                    }
                }
                if (g_FieldSpriteUpdateIndex[partyId] == g_FieldSpriteUpdateIndex[0]) {
                    pActorData->scriptFlags.flags &= ~0x800;
                    pActorData->curAnimationId = pActorData->defaultAnimationId;
                    if (pActorData->curAnimationId < 0) {
                        pActorData->curAnimationId = 0;
                    }
                    FieldSetGearModelAnimationForActor(pSpriteData, pActorData->curAnimationId, pFieldActor);
                    continue;
                }
            }
            if (ringFlags & 0x800) {
                pActorData->scriptFlags.flags |= 0x800;
            } else {
                pActorData->scriptFlags.flags &= ~0x800;
            }
            {
                s16 animId = g_FieldSpriteUpdateRing[g_FieldSpriteUpdateIndex[partyId]].animationId;

                if (animId != pActorData->curAnimationId) {
                    pActorData->curAnimationId = animId;
                    if (animId < 0) {
                        pActorData->curAnimationId = 0;
                    }
                    FieldSetGearModelAnimationForActor(pSpriteData, pActorData->curAnimationId, pFieldActor);
                }
            }
            for (j = 0; j < 4; j++) {
                pActorData->walkmeshTriIds[j] = g_FieldSpriteUpdateRing[g_FieldSpriteUpdateIndex[partyId]].walkmeshTriIds[j];
            }
            pActorData->walkmeshId = g_FieldSpriteUpdateRing[g_FieldSpriteUpdateIndex[partyId]].walkmeshId;
            pActorData->curTriNormal.vx = *(s32*)(pRingNormal + g_FieldSpriteUpdateIndex[partyId] * sizeof(FieldActorRenderPacket));
            pActorData->curTriNormal.vy = *(s32*)(pRingNormal + g_FieldSpriteUpdateIndex[partyId] * sizeof(FieldActorRenderPacket) + 4);
            pActorData->curTriNormal.vz = *(s32*)(pRingNormal + g_FieldSpriteUpdateIndex[partyId] * sizeof(FieldActorRenderPacket) + 8);
            pSpriteData->step.x = *(s32*)(pRingStep + g_FieldSpriteUpdateIndex[partyId] * sizeof(FieldActorRenderPacket));
            pSpriteData->step.y = *(s32*)(pRingStep + g_FieldSpriteUpdateIndex[partyId] * sizeof(FieldActorRenderPacket) + 4);
            pSpriteData->step.z = *(s32*)(pRingStep + g_FieldSpriteUpdateIndex[partyId] * sizeof(FieldActorRenderPacket) + 8);
            pFieldActor->transformMatrix.t[0] = g_FieldSpriteUpdateRing[g_FieldSpriteUpdateIndex[partyId]].positionX;
            pFieldActor->transformMatrix.t[1] = g_FieldSpriteUpdateRing[g_FieldSpriteUpdateIndex[partyId]].positionY;
            pFieldActor->transformMatrix.t[2] = g_FieldSpriteUpdateRing[g_FieldSpriteUpdateIndex[partyId]].positionZ;
            positionX = pFieldActor->transformMatrix.t[0] << 16;
            pSpriteData->position.x = positionX;
            pActorData->position.vx = positionX;
            positionY = pFieldActor->transformMatrix.t[1] << 16;
            pSpriteData->position.y = positionY;
            pActorData->position.vy = positionY;
            positionZ = pFieldActor->transformMatrix.t[2] << 16;
            pSpriteData->position.z = positionZ;
            pActorData->position.vz = positionZ;
            pSpriteData->groundY = g_FieldSpriteUpdateRing[g_FieldSpriteUpdateIndex[partyId]].spriteField84;
            pActorData->rotation.vx = pActorData->rotation.vy = g_FieldSpriteUpdateRing[g_FieldSpriteUpdateIndex[partyId]].rotation;
            g_FieldSpriteUpdateIndex[partyId] = (g_FieldSpriteUpdateIndex[partyId] - 1) & 0x1F;
        }
    }
}
#endif




















/* R440 redo: 92.75% (768 bytes / 192 insns; retail 776 / 194). Ring layout is
   settled: 32 entries of 0x48 at g_FieldSpriteUpdateRing, every singleton store is
   g_FieldSpriteUpdateRing[index].field, the step/normal group wants a u8* to entry 0's
   step (retail's la a1,D_800B1510 and addiu a0,a1,0x10) and the walkmeshTriIds
   loop wants a copy of the index address taken before it (retail's move
   t1,a0 + lw v1,0(t1)), which pLoopIndex reproduces.
   RETAIL MIXES TWO INDEX SPELLINGS and that is the residual. Its first eight
   groups load the index absolute (lui, then lw %lo(sym)(reg), the maspsx
   expansion of a scalar volatile read) and its tail (walkmeshId store, the
   loop, the final read-modify-write) goes through a register holding
   &g_FieldSpriteUpdateIndex, which is loop.c hoisting the address for the loop
   and cse then rewriting the later reads as lw 0(reg). This unit reads
   g_FieldSpriteUpdateIndex as an unbounded array (needed by the matched
   neighbours: BattleUpdateSpriteRing indexes it by party id), and an array
   extern makes gcc hold the array address in a register for the WHOLE body
   (a0) and load with lw 0(a0), one instruction per group instead of retail's
   two - see levers k-unbounded-array-extern-global.
   MEASURED: declaring a scalar alias, extern volatile s32
   g_FieldSpriteUpdateCursor __asm__("g_FieldSpriteUpdateIndex"), does give
   retail's absolute lui+lw for every group and the body comes out at retail's
   exact 194 insns / 776 bytes - but it scores 71.21, and 74.34 with i assigned
   early, because with the index in v1 and nothing live in a0 the value loads
   are then free to fill the load-delay slot (lw a0,0xC(a2) instead of retail's
   nop) and every store comes out one instruction early. In the array form the
   array address keeps a0 busy, so the value takes v1 exactly as retail does and
   every group keeps its nop; that is what buys 92.75 over 71.
   Other measured spellings this round: the u8* bases assigned at declaration
   instead of before the normal group (89-90, la hoisted to the top of the
   body); the normal group spelled pRingStep+0x10/+0x14/+0x18 with no
   pRingNormal local (90.13, gcc folds the offsets into the store displacement,
   sw v1,16(v0) instead of retail's addiu a0,a1,0x10 + sw v1,0(v0)); the three
   position reads through s32 intermediates (91.59, DOES give retail's lh
   instead of lhu, but the extra live values rotate the s-block); 4-minute
   permuter runs from both bodies found only the i-early hint (92.23 / 74.34).
   Remaining, in cascade order: the two delay slots (retail puts the frame's
   addiu sp,sp,-24 in the bne slot and move a3,zero in the bnez slot, which is
   where its 2 extra instructions live), the value-temp register phase, and the
   three position reads' lh vs lhu.
   R473 arithmetic of the 8-byte gap (192 insns / 768 bytes vs retail 194 / 776):
   retail's six early groups pay 2 instructions per cursor read (the maspsx
   expansion of a direct `lw sym`) where the array form pays 1 (`lw v1,0(a0)`),
   so retail is +6 there; mine gives back 1 by folding the loop's -0xA into the
   store displacement (retail has a real addiu t2,a1,-0xA) and ~2 by leaving the
   delay slots retail fills with `addiu sp,sp,-24` (bne slot) and `move a3,zero`
   (bnez slot) as nops, hence -2 net. So the whole gap is the cursor spelling.
   R473 measured: the MIXED spelling - a scalar alias
   `extern volatile s32 g_FieldSpriteUpdateCursor
   __asm__("g_FieldSpriteUpdateIndex")` for the six step/normal stores plus a
   pointer local from the rotation store on - gives 71.81% / 764 bytes, not
   92.75: gcc still uses the register form for the pointer tail and rewrites the
   final read-modify-write as `lw/sw 0(t1)` where retail has `0(a0)`. So the mix
   cannot be expressed; the array form (a0 live from the top) stays the best
   body found. Also measured: `((s16*)&pActor->position)[1]` assembles to `lhu`
   even though the cast is to s16 (gcc picks the unsigned halfword load when the
   value only feeds an identical HImode store), so that residual needs a
   differently typed read, not a cast.
   R486 measured: a separate `u8* pRingTriIds = pRingStep - 0xA;` local does
   remove the store fold (retail's real addiu) but re-derives the ring base into
   a2 and moves pActor to t1: 92.76/768 with 98 differing lines. The same
   pointer declared inside the loop body is 92.45/768 (100 lines), and
   `int i = 0;` at the top of the function puts the counter in t1 and the pSprite
   copy in a3 (92.45/772), so retail's `move a3,zero` in the bnez delay slot is
   not a top-of-function init. Re-measured baseline is still 92.75/768/192 insns.
   R499 NEW BEST 92.99% (772 bytes / 193 insns, retail 776 / 194) from two edits:
   the walkmeshTriIds loop spelled as the typed access
   `g_FieldSpriteUpdateRing[pLoopIndex[0]].walkmeshTriIds[i] = pActor->walkmeshTriIds[i];`
   (which gives retail's `sh a1,0(a0)` store and the hoisted `addiu t2,a1,-10`
   base instead of the folded `sh a1,-10(a0)`), and `int i = 0;` in the
   declaration block at the top of the function (the counter then lands in a3
   and pays retail's `slti v0,a3,4` and both of the loop's walks); the 64 -> 83
   differing lines are all the index-load spelling below. Also measured this
   round: a `u_short* pRingTriIds = (u_short*)(pRingStep - 0xA);` local indexed
   as pRingTriIds[pLoopIndex[0] * 0x24 + i] (88.27 / 768 / 86 lines), and the
   same typed loop with `i = 0;` as a statement AFTER the two guards instead of
   in the declaration block (92.19 / 768, 104 lines). Residual is one wall: the
   eight early groups want retail's bare `lui v1,%hi / lw v1,%lo(v1)` per read
   (2 insns) where the array extern forces the `lw v1,0(a0)` base form (1), so
   the remaining +1 instruction and every remaining differing line is that
   spelling, plus reorg's two unfilled delay slots (retail's frame addiu in the
   bne slot, `move a3,zero` in the bnez slot).
*/
// R612 re-measured this body LIVE: 93.17% / 768 bytes / 192 insns against retail 776 / 194
// (unchanged). New reading of the two missing insns: retail's first THREE index reads are the
// direct-absolute macro form (lui v1,%hi + lw v1,%lo(v1), 2 insns each, no address register)
// and its index register is only born at the rotation group, where it is la a0 (lui+addiu) and
// then reused as lw v1,0(a0); this body takes the address once at the top (la a0) so every
// later read is 1 insn. So the count gap is the direct-absolute spelling, i.e. note (b)'s
// scalar spelling, which is 194/776 at 89.91 for register reasons. Second residual, new this
// round: retail's 'addiu sp,sp,-24' sits in the bne a0,v0 DELAY SLOT (its frame is the IVEC3
// unused[2] hack and nothing touches sp), while this body puts it first and leaves a nop in
// that slot - same insn count, placement only. Permuter not run (below 99%).
// R652 redo lane, no new best: 93.17 / 768 / 192 stands (re-measured live first, same object).
// Three measurements, all against the parked body:
//  (A) NO POINTER LOCALS AT ALL (every ring site `g_FieldSpriteUpdateRing[g_FieldSpriteUpdateIndex[0]]`,
//      loop and final read-modify-write inline too): 92.19 / 768 / 192, 180 differing lines. The
//      cursor `la a0` is STILL born at the first use ('lui a0,%hi / addiu a0 / lw v1,0(a0)' right
//      after the moveInProgress test), so R597's finding (a) holds with the pointer locals removed:
//      an incomplete-ARRAY extern makes gcc address the symbol through a register from its first
//      use, and only a SCALAR spelling gives retail's direct 'lui v1,%hi / lw v1,%lo(v1)' pair.
//      There is no C-level way to switch spelling mid-function.
//  (B) ARRAY FORM FOR THE SIX step/normal GROUPS + ONE POINTER BORN AT THE ROTATION GROUP
//      ('pIndex = g_FieldSpriteUpdateIndex;' written just before the rotation store): 87.58 / 772 /
//      193. gcse hoists the pointer's la ABOVE the assignment (it sees the earlier array uses as
//      the same value), so the birth point is not source-controllable; and dropping the shared
//      pRingNormal la loses retail's two-step 'la a1,D_800B1510 / addiu a0,a1,0x10' normal base.
//      Its one merit is the SIZE: 772 / 193 is the closest any body has come to retail's 776 / 194.
//  (C) THE RING-STORE RELOCATIONS ARE A STRUCTURAL CEILING, not an allocator residual: every store
//      comes out '%hi(g_FieldSpriteUpdateRing) + displacement 0x20/0x24/...' where the expected
//      object (splat's asm of the original) names the field address '%hi(D_800B1510) + 0'. The
//      linked words are the same (R_MIPS_LO16 patches imm += S & 0xffff: 0x20 + 0x14f0 = 0x1510
//      for 'sw' at 0x800B14F0+0x20, and %hi is 0x800b for both, no carry), so this is a splat
//      symbolisation artifact and objdiff can never read 100 on the 17 store groups of ANY body
//      that declares the ring as a struct - about half of the 148 differing lines at 93.17. Only
//      the raw 'D_800B1510'-style spelling reproduces the expected relocations, and the function
//      still cannot link until a body reaches retail's 776 bytes, so no conversion was attempted.

#ifndef NON_MATCHING
INCLUDE_ASM("asm/field/nonmatchings/main/misc8", func_80081C54);
#else
void func_80081C54(int actorIndex) {
    FieldActor* pFieldActor = &g_FieldActors[actorIndex];
    ActorData* pActor = pFieldActor->pActorData;
    SpriteData* pSprite = pFieldActor->pSpriteData;
    u8* pRingStep;
    u8* pRingNormal;
    volatile s32* pLoopIndex;
    IVEC3 unused[2];
    int i;
    volatile s32* pIndexTail;

    if (actorIndex != g_PlayerActorIndex) {
        return;
    }
    if (g_FieldPartyMoveInProgress != 0) {
        return;
    }
    g_FieldSpriteUpdateRing[g_FieldSpriteUpdateIndex[0]].step.x = pSprite->step.x;
    g_FieldSpriteUpdateRing[g_FieldSpriteUpdateIndex[0]].step.y = pSprite->step.y;
    pIndexTail = g_FieldSpriteUpdateIndex;
    g_FieldSpriteUpdateRing[g_FieldSpriteUpdateIndex[0]].step.z = pSprite->step.z;
    pRingStep = (u8*)&g_FieldSpriteUpdateRing[0].step;
    pRingNormal = pRingStep + 0x10;
    *(s32*)(pRingNormal + g_FieldSpriteUpdateIndex[0] * 0x48) = pActor->curTriNormal.vx;
    *(s32*)(pRingNormal + 4 + g_FieldSpriteUpdateIndex[0] * 0x48) = pActor->curTriNormal.vy;
    *(s32*)(pRingNormal + 8 + g_FieldSpriteUpdateIndex[0] * 0x48) = pActor->curTriNormal.vz;
    g_FieldSpriteUpdateRing[g_FieldSpriteUpdateIndex[0]].rotation = pActor->rotation.vy & 0xFFF;
    g_FieldSpriteUpdateRing[g_FieldSpriteUpdateIndex[0]].spriteField84 = pSprite->groundY;
    g_FieldSpriteUpdateRing[g_FieldSpriteUpdateIndex[0]].positionX = ((s16*)&pActor->position)[1];
    g_FieldSpriteUpdateRing[g_FieldSpriteUpdateIndex[0]].positionY = ((s16*)&pActor->position)[3];
    g_FieldSpriteUpdateRing[g_FieldSpriteUpdateIndex[0]].positionZ = ((s16*)&pActor->position)[5];
    g_FieldSpriteUpdateRing[g_FieldSpriteUpdateIndex[0]].animationId = pActor->curAnimationId;
    i = 0;
    g_FieldSpriteUpdateRing[g_FieldSpriteUpdateIndex[0]].walkmeshTriMaterial = pActor->curWalkmeshTriMaterial;
    g_FieldSpriteUpdateRing[g_FieldSpriteUpdateIndex[0]].scriptFlags = pActor->scriptFlags.flags;
    g_FieldSpriteUpdateRing[g_FieldSpriteUpdateIndex[0]].flags = pActor->flags;
    pLoopIndex = g_FieldSpriteUpdateIndex;
    for (i = 0; i < 4; i++) {
        g_FieldSpriteUpdateRing[pLoopIndex[0]].walkmeshTriIds[i] = pActor->walkmeshTriIds[i];
    }
    g_FieldSpriteUpdateRing[g_FieldSpriteUpdateIndex[0]].walkmeshId = pActor->walkmeshId;
    D_800C3910 = 0;
    pIndexTail[0] = (pIndexTail[0] - 1) & 0x1F;
}
#endif


/* R597 redo lane. Best measured body is BELOW at 93.17% (768 bytes / 192 insns
   against retail 776 / 194). It is the R499 body plus two permuter finds, all
   three measured on objdiff:
   (1) 92.99 -> 92.58/93.17 lever, SHARED PSEUDO: a SECOND pointer to the same
       cursor, `pIndexTail = g_FieldSpriteUpdateIndex;` assigned between the
       step.y and step.z stores and used only by the final read-modify-write,
       moves the cursor address's birth and the value temps (95 differing lines
       but a lower permuter cost than the single-pointer body).
   (2) 92.58 -> 93.17: `int i;` in the declaration block with `i = 0;` as a
       statement just before the walkmeshTriMaterial group instead of
       `int i = 0;` at the top (70 differing lines, 193 -> 192 insns).
   Also measured this round, and they are the useful negative results:
   (a) The R499 body with the loop spelled `g_FieldSpriteUpdateIndex[0]` inline
       (no pLoopIndex decay at all) compiles to the SAME object as R499
       (92.99 / 772): the cursor address register is born at the FIRST array-form
       use, i.e. at the step.x group, in every array-form spelling. That birth
       point is the whole residual - retail's first SIX index reads are the
       absolute `lui v1,%hi / lw v1,%lo(v1)` macro (2 insns each) and its
       address register is born only at the rotation group (a0), with loop.c
       copying it to t1 before the walkmeshTriIds loop.
   (b) The only body found that reaches retail's EXACT size (194 insns / 776
       bytes) reads the first six cursor values through a scalar spelling of the
       same word - `extern volatile s32 g_FieldSpriteUpdateIndexSlot
       __asm__("g_FieldSpriteUpdateIndex");` for the six step/normal groups plus
       a pointer for the tail - and then scores 89.91, because with a register
       free early the value temps take a0 (`lw a0,12(a2)` in the index load's
       delay slot) where retail keeps v1 and a nop. THAT body is the one to
       permute next: correct size and correct instruction mix, only the value
       temporaries' registers wrong. (An earlier attempt with the pointer used
       from the rotation group on and NO array-form use at all folded the
       pointer back to absolute loads - 90.41 / 764.)
   (c) Nothing here is a preset lead: the unit is Default and 2.6.0 / cdk drop
       seven already-matched neighbours (screened R432).
   PARK TEXT MUST STAY `*`-SLASH FREE: every offset below is written //. */




int FieldActorTestMaterialScriptMask(ActorData* pActor) {
    u_int actorType = (pActor->scriptFlags.flags >> 9) & 3;

    return -((actorType & (pActor->curWalkmeshTriMaterial >> 3)) != 0);
}

// The pointer array of model records this unit's step blocks index; only
// field/main/main.c had it declared in a header-less place, so declare it here.
extern void* g_FieldActorModelPointers[];

// Retail merges this function's two "step = 0" copies into one out-of-line block
// placed after the model arm, so the zero case has to be written as the outer
// else of the flag chain for the merged copy to land there; written as the
// then-block of the angle test it lands first and the model arm falls into the
// mask tail instead of jumping over it. The 0x40000 arm writes pSprite->moveSpeed
// (0x18), not step.y.
void FieldSetSpriteStepFromAngle(SpriteData* pSprite, s16 angle, FieldActor* pActor) {
    s16 a;
    int scale;

    if (!(pActor->status & 0x40)) {
        scale = (0x40000 / pActor->pActorData->moveSpeed >> 8) << 5;
        a = angle & FIELD_ANGLE_MASK;
        if (!(angle & 0x8000)) {
            pSprite->step.x = (rsin(a) * scale >> 12) * (s16)pActor->pActorData->scaleX;
            pSprite->step.z = (-(rcos(a) * scale) >> 12) * (s16)pActor->pActorData->scaleZ;
        } else {
            pSprite->step.x = 0;
            pSprite->step.z = 0;
        }
    } else {
        a = angle;
        if (!(a & 0x8000)) {
            if (!(pActor->pActorData->flags & 0x2000)) {
                if (!(pActor->pActorData->flags & 0x80000)) {
                    SpriteSetDirection(pSprite, a);
                } else {
                    scale = (0x40000 / pActor->pActorData->moveSpeed >> 8) << 5;
                    a = angle & FIELD_ANGLE_MASK;
                    pSprite->step.x = (rsin(a) * scale >> 12) * (s16)pActor->pActorData->scaleX;
                    pSprite->step.z = (-(rcos(a) * scale) >> 12) * (s16)pActor->pActorData->scaleZ;
                    pSprite->moveSpeed = 0x4000000 / pActor->pActorData->moveSpeed;
                }
            } else if (!(pActor->pActorData->flags & 0x20000)) {
                scale = (0x80000 / pActor->pActorData->moveSpeed >> 8) << 5;
                a = angle & FIELD_ANGLE_MASK;
                pSprite->step.x = (rsin(a) * scale >> 12) * (s16)pActor->pActorData->scaleX;
                pSprite->step.z = (-(rcos(a) * scale) >> 12) * (s16)pActor->pActorData->scaleZ;
            } else {
                u_int modelSlot = pActor->pActorData->flags12C_0xE;

                pSprite->step.x = -((s32*)g_FieldActorModelPointers[modelSlot])[0x128 / 4] << 16;
                pSprite->step.z = -((s32*)g_FieldActorModelPointers[modelSlot])[0x130 / 4] << 16;
            }
        } else {
            pSprite->step.x = 0;
            pSprite->step.z = 0;
        }
    }
    pSprite->step.x &= -0x1000;
    pSprite->step.z &= -0x1000;
}

extern s16 g_Unknown_800B2344;
extern s16 g_FieldCurrentModelAnimationId[];
extern u8 g_FieldModelAnimationIdsByActor[];
void SpritePlayAnimation(int, int);
void LibGearSetModelAnimation(u16, u16, s32);

// This unit reads the 0x12C word whole; the ActorData bitfields there make gcc
// narrow the load to a byte.
typedef struct {
    /* 0x0   */ u8 unk0[0x12C];
    /* 0x12C */ u_int flags12C;
} ActorFlags12CView; // Size: 0x130

void FieldSetGearModelAnimationForActor(int arg0, int actorId, FieldActor* pActor) {
    if (!(pActor->status & 0x40)) {
        return;
    }
    if (actorId != 3 && g_Unknown_800B2344 == 0) {
        pActor->pActorData->scriptFlags.flags &= ~0x800;
    }
    if (actorId == ACTOR_ID_INVALID) {
        actorId = 0;
    }
    // The model-id table is the run of shorts ending at g_FieldCurrentModelAnimationId, which holds
    // the id currently in use, so this file indexes it from that symbol.
    if (actorId != g_FieldCurrentModelAnimationId[0]) {
        pActor->pActorData->scriptFlags.flags &= ~0x800;
    }
    if (!(pActor->pActorData->flags & 0x2000)) {
        if (pActor->pActorData->flags & 0x1000000) {
            return;
        }
        SpritePlayAnimation(arg0, actorId);
        return;
    }
    if (actorId < FIELD_GEAR_ANIMATION_ID_BASE) {
        LibGearSetModelAnimation(pActor->pActorData->flags12C_0xE, 0, g_FieldModelAnimationIdsByActor[actorId]);
        g_FieldCurrentModelAnimationId[pActor->pActorData->flags12C_0xE - FIELD_FIRST_GEAR_MODEL_ID] = g_FieldModelAnimationIdsByActor[actorId];
    } else {
        actorId -= FIELD_GEAR_ANIMATION_ID_BASE;
        LibGearSetModelAnimation(pActor->pActorData->flags12C_0xE, 0, actorId);
        g_FieldCurrentModelAnimationId[pActor->pActorData->flags12C_0xE - FIELD_FIRST_GEAR_MODEL_ID] = actorId;
    }
}

// Rectangular trigger zone given as a centre and per-axis half-extents, unlike
// the quad-corner FieldTriggerZone.
typedef struct {
    /* 0x0  */ u8 unk0[0x18];
    /* 0x18 */ u_short halfExtentZ;
    /* 0x1A */ u16 unk1A;
    /* 0x1C */ u_short halfExtentX;
    /* 0x1E */ u8 unk1E[0x4];
    /* 0x22 */ s16 centerZ;
    /* 0x24 */ u8 unk24[0x6];
    /* 0x2A */ s16 centerX;
} FieldExtentZone; // Size: 0x2C

void func_80281678(FieldExtentZone* pZone);

int FieldCheckPointInExtentZone(int z, int x, FieldExtentZone* pZone, int radius) {
    long actorPosition2D;
    long triggerPos1;
    long triggerPos2;
    long triggerPos3;
    long triggerPos4;

    actorPosition2D = (z << 0x10) + x;
    triggerPos1 = ((pZone->centerZ - pZone->halfExtentZ - radius) << 0x10) + (pZone->centerX + pZone->halfExtentX + radius);
    triggerPos2 = ((pZone->centerZ + pZone->halfExtentZ + radius) << 0x10) + (pZone->centerX + pZone->halfExtentX + radius);
    triggerPos3 = ((pZone->centerZ + pZone->halfExtentZ + radius) << 0x10) + (pZone->centerX - pZone->halfExtentX - radius);
    triggerPos4 = ((pZone->centerZ - pZone->halfExtentZ - radius) << 0x10) + (pZone->centerX - pZone->halfExtentX - radius);
    if (NormalClip(triggerPos1, triggerPos2, actorPosition2D) < 0) {
        return -1;
    }
    if (NormalClip(triggerPos2, triggerPos3, actorPosition2D) < 0) {
        return -1;
    }
    if (NormalClip(triggerPos3, triggerPos4, actorPosition2D) < 0) {
        return -1;
    }
    if (NormalClip(triggerPos4, triggerPos1, actorPosition2D) < 0) {
        return -1;
    }
    if (g_FieldSystemMode == 0) {
        func_80281678(pZone);
    }
    return 0;
}

// Four 2D trigger-zone corners packed one per short pair as (z << 16) + x.
typedef struct {
    /* 0x0 */ s16 z0;
    /* 0x2 */ s16 x0;
    /* 0x4 */ s16 z1;
    /* 0x6 */ s16 x1;
    /* 0x8 */ s16 z2;
    /* 0xA */ s16 x2;
    /* 0xC */ s16 z3;
    /* 0xE */ s16 x3;
} FieldZone2D; // Size: 0x10

int FieldCheckActorInZone2D(IVEC3* pOffset, ActorData* pActor) {
    long actorPosition2D;
    long triggerPos1;
    long triggerPos2;
    long triggerPos3;
    long triggerPos4;
    FieldZone2D* pZone;

    if (!pActor->flags12C_0xD) {
        return 0;
    }
    actorPosition2D = (CONV_TO_GTE(pActor->position.vx + pOffset->x) << 0x10) + CONV_TO_GTE(pActor->position.vz + pOffset->z);
    pZone = pActor->pScriptArgs;
    triggerPos1 = (pZone->z0 << 0x10) + pZone->x0;
    triggerPos2 = (pZone->z1 << 0x10) + pZone->x1;
    triggerPos3 = (pZone->z2 << 0x10) + pZone->x2;
    triggerPos4 = (pZone->z3 << 0x10) + pZone->x3;
    if (NormalClip(triggerPos1, triggerPos2, actorPosition2D) < 0 ||
        NormalClip(triggerPos2, triggerPos3, actorPosition2D) < 0) {
        return -1;
    }
    if (NormalClip(triggerPos3, triggerPos4, actorPosition2D) >= 0) {
        return NormalClip(triggerPos4, triggerPos1, actorPosition2D) >> 31;
    }
    return -1;
}

long FieldGetVec2Magnitude(long, long);

int FieldGetActorDistance2D(int actorIndexA, int actorIndexB) {
    FieldActor* pActors = g_FieldActors;
    ActorData* pActorB = pActors[actorIndexB].pActorData;
    ActorData* pActorA = pActors[actorIndexA].pActorData;
    int posXB = CONV_TO_GTE(pActorB->position.vx);
    int posZB = CONV_TO_GTE(pActorB->position.vz);
    int posXA = CONV_TO_GTE(pActorA->position.vx);
    int posZA = CONV_TO_GTE(pActorA->position.vz);

    return FieldGetVec2Magnitude(posXB - posXA, posZB - posZA);
}

extern u_short g_FieldMaterialAngles[];
extern s16 D_800ADFC4[];
extern s32 g_FieldActorModelPointerIndex;
extern u_char g_FieldPartyMoveInProgress;

// This unit writes one word at SpriteData+0x10, which include/field/actor.h
// splits into two 16-bit texture coordinates.
typedef struct {
    /* 0x00 */ u8 unk0[0x10];
    /* 0x10 */ s32 unk10;
    /* 0x14 */ u8 unk14[0x8];
    /* 0x1C */ s32 gravity;
} SpritePhysicsView; // Size: 0x20

// pActor->pTargetTrack: 0xC bytes holding the copy of the tracked actor's rotation
// the deltas below are taken against, then the last measured distance.
typedef struct {
    /* 0x0 */ u_short rotationX;
    /* 0x2 */ u_short rotationY;
    /* 0x4 */ u_short rotationZ;
    /* 0x6 */ u_short unk6;
    /* 0x8 */ s16 distance;
    /* 0xA */ u_short unkA;
} FieldActorTargetTrack; // Size: 0xC

/* 96.26% (1436 bytes vs retail's 1424, 359 vs 358 insns: ONE instruction over,
   so it cannot link). Round 461 re-measured this body LIVE and found the lever
   that the old 95.34% note was missing: do NOT keep a dyAngle local -
   write `delta.vy = <rotation.y - track->rotationY>;` and use `delta.vy` in the
   angle expression. That reloads the halfword (`lh v0,0x52(sp)`) but frees the
   callee-saved register the local held, which drops retail's 9th saved word
   (the old body pushed $s8 for actorIndex and was 362 insns / 1448 bytes).
   Measured, all 358-362 insns: `s16 dyAngle` local 95.34 / 1448 / 362 (+$s8),
   the same with `s32 dyAngle = (s16)(...)` 95.19 / 1448 / 362, the chained
   `delta.vy = dyAngle = ...` 95.34 / 1448 / 362, `delta.vy` alone 96.26 / 1436 /
   359 - the park. So the two are mutually exclusive from source: retail truncates
   the delta into a register EARLY (`sll a0,a0,16` right after the delta stores,
   `sra s0,a0,16` in the `bnez` delay slot before FieldGetActorDistance2D) and
   reuses $s0, which is dead stepX in that arm; every C body here either keeps the
   value in a saved register of its own or reloads it from the stack.
   Settled (from the round-448 note, still true): arg1 is FieldActor* used only for
   pSpriteData; 0x74 is re-read at each of its six uses; g_FieldMaterialAngles is
   u_short[8]; the height clamp must be written condition-inverted; the move
   updates must re-form `targetPos + step - pos`, not `(targetPos - pos) + step`.
   Diffs left on this body: the `lh` reload above; an allocator permutation in the
   two zeroed stepX/stepZ registers and in `pActor->flags` (this body keeps flags
   in $s1 and gets dead `andi v0,s1,0x8000` fillers in two delay slots where retail
   has `sll v0,v1,0x1` / `nop`); and two store orders (the 0x400000 arm reads
   move.vz before the rotation.vx `lhu`, where retail does the `lhu`/`ori`/`sh`
   between the two `sw`s). */
// Best 96.38% (1436 bytes against retail's 1424; 359 against 358 insns - ONE
// instruction over: the `lh v0,0x52(sp)` reload of delta.vy in the angle, see the
// note above). Round 462 re-measured this body LIVE and moved two residuals:
// 1. DECLARATION ORDER OF THE ZERO-INITIALISED LOCALS IS THE PROLOGUE. Retail
//    emits `move s0,zero` (stepX), `move s3,zero` (stepZ), `move s1,zero`
//    (triMaterial) in that order and reorg drops the LAST one into the first
//    `bnez` delay slot, so its `sw s1,92(sp)`/`move s1,zero` pair comes after
//    `sw s3,100(sp)`. Declaring stepX and stepZ before triMaterial reproduces
//    retail's whole prologue and save order: 96.26 -> 96.35, 71 -> 65 differing
//    lines. The old body declared triMaterial first and had all three pairs in
//    the wrong order.
// 2. the 0x400000 arm: writing the `rotation.vx |= 0x8000` statement BEFORE
//    `move.vx += stepX` is the permuter's find (base 1725 -> 1575, 1518 iters)
//    and measures 96.35 -> 96.38. The three statements touch disjoint fields, so
//    the reorder is semantics-preserving, but it still does not produce retail's
//    interleaved `lw 0x40 / lhu 0x104 / addu / sw 0x40 / lw 0x48 / ori / sh /
//    addu / sw 0x48`; that interleaving is reorg load hoisting, not statement
//    order, in either spelling.
// Also re-measured: the tracking test on rotation.vx must be the SIGNED
// `pActor->rotation.vx & 0x8000` (`lh`), not the `((u_short*)&...)[0]` cast -
// retail has `lh v1,260(s2)` there but `lhu` in the 0x400000 arm's |=, so the two
// sites are spelled differently in the original source. The opcode now matches;
// gcc still hoists the load 3 insns early (`lh a0,260(s2)` before `lw s4,32(s2)`)
// where retail puts it in the load-delay slot of `lw v0,0x4C(v0)`, and takes a
// `nop` on the `bnez` where retail has `sra s0,a0,0x10`.
// Still open, unchanged: the g_FieldActors base lands in $a0 where retail has
// $a1 (4 rows; both re-form the load at each of the four uses because
// g_FieldActors is a volatile pointer), the delta.vy (s32)(s16) conversion, and
// the three branch targets that shift +4 with the extra instruction.
// R487: the surplus instruction is the `lh v0,82(sp)` delta.vy reload. Two NEW
// spellings measured this round, both 1448 bytes / 362 insns (worse than 1436/359):
// (1) keep the raw SImode delta in a local and cast at the use
//     (`s32 deltaY; deltaY = tracked.rotation.y - track->rotationY; delta.vy = deltaY;`
//     then `... - (s16)deltaY - 0x800`) = 94.86, 90 diff lines. cc1 keeps the SImode
//     in $23 (s7) ACROSS FieldGetActorDistance2D and expands the (s16) after the call
//     (`sll $2,$23,16 / sra $2,$2,16`), which pushes actorIndex out of s7 into $fp:
//     one extra saved word, 4 extra insns.
// (2) the same value written to `stepX` (the zero-init register retail reuses for its
//     s0) = 94.59, 126 diff lines, also 1448/362 with $fp. So retail's s0 is NOT
//     reachable by reusing the source variable whose allocno retail put in s0 - the
//     global allocator hands the call-crossing allocno the next callee-saved in
//     priority order (s7 here) either way.
// MECHANISM, now measured rather than guessed: retail's `sll a0,a0,16` / `sra s0,a0,16`
// is ONE call-crossing HImode conversion that its allocator landed on an
// ALREADY-SAVED register (s0 was dead stepX), so the sra sits in the bnez delay slot
// for free; from this body every spelling that keeps the value priced a NEW saved
// register instead, so only the reload body stays at 1436/359. Allocator tie, not
// source shape. Do not reopen without a new lever.
// Unchanged residuals (see the R461/R462 blocks above): g_FieldActors base in a0
// where retail has a1, rotation.vx loaded 5 insns early instead of in the
// `lw v0,76(v0)` delay slot, and the 0x400000 arm's vx/rotation/vz interleave.
// PARKED 96.98% (1436 bytes / 359 insns against retail's 1424 / 358: ONE instruction over,
// so it cannot link). Round 510 re-measured the R461-R487 bodies and moved it 96.38 -> 96.98:
// the permuter (base 1575 -> 1360, 1271 iters, 3 min) put targetPosX = pTarget->position.vx
// BEFORE posX/posZ, which is semantics-preserving (four independent u32 loads) and buys
// retail's `lw s4,32(s2) / lw s6,40(s2)` order; 65 -> 59 differing lines.
// THE ONE INSTRUCTION IS STILL THE lh v0,0x52(sp) RELOAD OF delta.vy in the angle
// expression. Retail instead truncates the delta into a register EARLY (`sll a0,a0,0x10`
// right after the delta.vy store, `sra s0,a0,0x10` in the bnez delay slot before the
// FieldGetActorDistance2D call) and reuses $s0, which is dead stepX there.
// NEW MECHANISM, read off the allocator dumps rather than guessed (round 510): with a
// 's16 dy' local carrying the value across the call the body is 96.06 / 1448 / 362 and
// $fp appears, and cc1 -dg says why - the dy allocno (251) conflicts with HARD REGISTERS
// 16 and 17 ($s0, $s1), while the angle allocno (149, 6 refs / 32 insns) does not:
// ';; 251 conflicts: 72 74 83 84 85 86 251 277 2 3 4 5 16 17 29'. So no spelling that
// keeps the value live across the call can take retail's $s0 from this body; it takes
// $s7 and pushes actorIndex (72, 1 ref, processed last) to $fp, which costs the pair.
// The conflict is with a LOCAL-alloc'd value in $s0/$s1 somewhere in dy's live range,
// not with another global allocno, so it is invisible in the source's locals.
// Dump recipe used (needs report mode): mips-linux-gnu-cpp -Iinclude -I build <unit.cpp_flags>
// -DSKIP_ASM, then tools/gcc-2.7.2-psx/cc1 <unit.cc_flags> -O2 -G8 -da -dl -dg; read
// <in>.greg for the process order + dispositions and <in>.lreg for refs/live length.
// Tried and rejected this round (all measured): 's16 dy' + dy used in the angle 96.06 /
// 1448 / 362; the same with the s16-dy body's earlier statement order 95.46 / 1448 / 362;
// 's32 dy' / chained 'delta.vy = dy = ...' (R461/R487) 362; 'dy = delta.vy;' placed after
// the target loads 94.86 / 1452 / 363 (cc1 re-expands the load AND the truncation).
// R525 re-measured after unpark: 96.98% / 1436 bytes / 359 insns against retail's 1424 / 358,
// unchanged - the one surplus instruction is the 'lh v0,82(sp)' reload of delta.vy in the
// angle expression (retail's HImode conversion rides a freed callee-saved register). Lever
// j-a-call-crossing-narrow-delta-always-costs-a-new-saved-register covers exactly this body
// and says the reload body is the best reachable shape; no spelling was retried (see the
// R461/R487/R510 blocks below for the measured variants, allocator dumps and permuter run).
// Do not reopen without a new lever.

// PARKED 97.16% (1436 bytes vs retail 1424; 359 vs 358 insns, one over so it
// cannot link). Round 566 found the structural error the earlier parks had: the
// triMaterial 0x8000 move arm belongs INSIDE the canInteract==0xFF block, not after
// it. Retail guards it with the same 'bne v1,0xFF' that skips to the tracking block
// (.L800828E0) and only re-tests canInteract at .L800828D0 for the second '!= 0xFF'
// guard; with the arm outside, cc1 merges the two guards and the two 0x20000 arms'
// delay slots fill differently (96.98 -> 97.16, 59 -> 55 differing lines).
// Residuals left, all register allocation: (1) the 'lh v0,0x52(sp)' reload of
// delta.vy where retail keeps the SImode difference in $a0 across the targetPosX/Z
// loads and narrows it with 'sll a0,a0,16' / 'sra s0,a0,16' in the bnez delay slot
// just before FieldGetActorDistance2D; (2) the g_FieldActors base lands in $a0 where
// retail has $a1 (downstream of 1 - retail's $a0 is the SImode delta); (3) the
// 0x400000 arm's 'lw vx / lhu rot / addu / sw / lw vz / ori / sh / addu / sw'
// interleave is reorg, not statement order; (4) three branch targets shift +4 with
// the surplus instruction.
// Measured this round: 's16 deltaVy = delta.vy;' placed right after the delta.vz
// store (i.e. where retail's 'sll a0,a0,16' sits) = 96.24 / 1448 / 362 with $s8 in
// the prologue - the HImode value still needs a callee-saved register across the
// distance call, exactly as R461/R487 recorded; and the 0x400000 arm written in
// retail's literal order 'move.vx += stepX; rotation |= 0x8000; move.vz += stepZ;'
// = 97.13 / 1436 (the rotation-first spelling in the park is better by 0.03).
// PARKED R575 97.16% (1436 bytes / 359 insns vs retail 1432 / 358: ONE instruction
// over, so it cannot link). Unparked and re-measured this round: the note below is
// exact. Re-tried one new placement for the surplus 'lh v0,0x52(sp)': a 's16 dy'
// assigned just before the 'if (!(rotation.vx & 0x8000))' guard (so the reload
// sits where retail's 'sra s0,a0,0x10' fills the bnez delay slot) = 95.64 / 1452 /
// 363 with $s8 in the prologue - the value then crosses FieldGetActorDistance2D,
// needs a NINTH callee-saved register, and the register-pressure spill costs four
// instructions. Consistent with lever
// j-a-call-crossing-narrow-delta-always-costs-a-new-saved-register: this body uses
// all eight ($s0 angle, $s1 distance, $s2 pActor, $s3 stepZ, $s4-$s7 target/pos/
// actorIndex) exactly as retail does, so the only register retail's delta.vy can
// ride is $s0, which retail chains out of the dead stepX - and global-alloc cannot
// join two non-adjacent live ranges. Allocator tie; do not reopen without a new
// lever.
// PARKED R615 97.16% (1436 bytes / 359 insns vs retail 1432 / 358) - unparked and
// re-measured LIVE, unchanged from R566/R575. Three carrier spellings measured this
// round; none is better, but one changes what this function is waiting on:
// (A) 's16 dy' assigned at the delta.y site and used in the angle = 96.24 / 1448 / 362
//     with $s8 in the prologue - the R461/R510 result, reproduced on the R566 body.
// (B) a FRESH 's32 dyCarrier' local = 96.63 / 1440 / 360: the carrier lands in $s7 and
//     pushes actorIndex to $s8, so an SImode carrier is two instructions cheaper than
//     an HImode one and still costs a saved word.
// (C) the carrier REUSING the 'angle' variable (angle = target.y - track.y; delta.vy =
//     angle; then '... - angle - 0x800') = 96.01 / 1432 / 358 - RETAIL'S EXACT SIZE, so
//     358 insns is reachable - but it costs 174 differing lines, because with a carrier
//     in the body cc1 narrows the whole difference to HImode ('lh a0,82(v0)' where
//     retail has 'lhu v0,82(v0)' then 'sll a0,a0,0x10' then 'sra s0,a0,0x10') and the
//     register map permutes to pActor $s1 / triMaterial $s2 / distance $s0 / angle $s2.
// WHAT THIS SETTLES: the register that frees up is chosen by allocno priority, not by
// the source variable. (B) leaves $s0 (dead stepX) and $s1 (dead triMaterial) both
// unused inside the carrier's range yet still hands the carrier $s7; (C) gets the
// carrier into $s2 only because def'ing 'angle' early reshuffles the priority order.
// So retail's $s0-out-of-stepX cannot be requested from C, and gcc 2.7.2 -O2 will not
// share the carrier with the angle allocno it dies in (lever
// j-a-call-crossing-narrow-delta-always-costs-a-new-saved-register). Do not reopen
// without a global-alloc control, e.g. a compiler whose REG_ALLOC_ORDER or priority
// differs - this is now a compiler question, not a C question.
// Unchanged residuals: the 0x400000 arm's vx/rotation/vz interleave is reorg, and the
// surplus instruction makes the g_FieldActors base land in $a0 where retail has $a1.
// R641: unparked and re-measured LIVE at 97.16% / 1436 bytes / 359 insns (retail 1432 / 358), unchanged. Two new carrier spellings measured, both worse: (D) a 's16 deltaVy' assigned from the difference with 'delta.vy = deltaVy' and the angle reading deltaVy (the narrowing done before the calls, which is what retail's early 'sll a0,a0,0x10' / 'sra s0,a0,0x10' pair looks like) = 96.24 / 1448 / 362, and it does NOT reach the SImode-in-a0 shape - cc1 puts the HImode pseudo in $s7, so actorIndex moves to $s8 (the ninth saved register), reproducing R461's (A) exactly; (E) the same with the angle split into 'angle = ... - deltaVy; angle -= 0x800;' is byte-identical to (D). Reading the retail .s settles WHY: retail never reloads delta.vy - it stores the SImode difference with 'sh a0,82(sp)' and keeps it in the CALLER-saved $a0 through the three index chains, narrowing into $s0 in the bnez delay slot - so its delta.vy pseudo has 2 refs (def + angle use) and colors to $s0, while any C local that is also stored into delta.vy has 3 refs and takes a callee-saved register. My body instead reloads with 'lh v0,82(sp)' after the ratan2 call (the +1 instruction). Getting both the store and the register read from ONE two-ref pseudo is the same allocator question R575/R615 recorded; parked at 97.16.
// PARKED R642 97.16% (1436 bytes / 359 insns vs retail 1432 / 358) - unparked, re-measured LIVE, unchanged from R566/R575/R615/R641. New this round, one measured negative that CLOSES a line of attack: reusing 'angle' as the pre-call carrier ('angle = pTracked[..].rotation.y - track->rotationY; delta.vy = angle;' then '... - angle - 0x800') gives RETAIL'S EXACT SIZE 1432 / 358 at 96.01% with 174 differing lines, but it reaches 358 by DROPPING both halves of retail's truncation (no 'sll a0,a0,0x10' at the def, no 'sra s0,a0,0x10' in the bnez delay slot, 'subu v0,v0,s2' on the untruncated SImode), so it is NOT the same code and its only other residual is a pure pActor<->triMaterial mirror (pActor s1/triMaterial s2 against retail's s2/s1, and it drags distance to s0). 358 insns is therefore reachable but not honestly; do not re-port that body. Also measured and worse: 's32 dy; dy = delta.vy;' right after the delta.vz store, i.e. an explicit SImode carrier of the field (1440 / 360, dy lands in s8 and adds a ninth saved word) - the extend still is not hoisted, confirming R461/R510. Residuals unchanged: the surplus 'lh v0,0x52(sp)' (retail keeps the difference in caller-saved a0 and extends into s0 in the bnez delay slot of the rotation guard, which costs no instruction because both paths need it), the 0x400000 arm's vx/rotation/vz reorg interleave, and the g_FieldActors base landing in a0 where retail has a1. Allocator tie; do not reopen without a new lever.
// R663: re-measured LIVE at 97.16% / 1436 bytes / 359 insns (retail 1432 / 358), unchanged
// from R566/R575/R615/R641/R642; the only instruction still against us is the surplus
// lh v0,82(sp) reload of delta.vy after ratan2, where retail narrows the value it kept in
// s0 out of a bnez delay slot. No new spelling tried this round beyond R641 (D)/(E).
// R693: re-measured LIVE 97.16% / 1436 / 359 (retail 1432 / 358), unchanged from R566/R575/R615/R641/R642/R663. Three new measured negatives this round, and one new lead worth reading before the next attempt:
// (A) 's32 dy' SImode carrier for the delta.vy difference ('dy = ...; delta.vy = dy;' then '... - (s16)dy - 0x800'): 95.64% / 1448 bytes / 362 insns. What it PROVES is useful: in this spelling the g_FieldActors base pointer DOES take retail's $a1 (all three chains read addu v0,v0,a1) and the only things left are dy's register (it gets callee-saved $s7, pushing actorIndex to $s8 = +1 saved word = +4 bytes) and the two rotation loads, which narrow from retail's lhu to lh because cc1 propagates the s16 truncation into the operands. So the residual is one allocno, not the index chain.
// (B) 'u32 dy' with the same (s16) cast: BYTE-IDENTICAL to (A) (1448 / 362 / 95.64), and 'register s32 dy' is byte-identical again - so the carrier's signedness and the register keyword do not move that hand-out.
// (C) 'pTracked = &g_FieldActors[pActor->canInteract];' with pTracked->rotation.x/y/z instead of base + index: 90.58% / 1340 bytes / 335 insns - gcc folds the index chain into the address (lhu v0,80(a0), no addu chain), so the base + g_FieldActors[i] form is load-bearing.
// Reading of retail that (A) supports: retail's 'sh a0,82(sp)' followed by a later 'sll a0,a0,0x10' is store-to-load forwarding of the SImode difference into the (s16) form of the angle, i.e. retail's source is probably the base form and its build simply KEPT the value in caller-saved $a0; my base build instead gives $a0 to the g_FieldActors base and reloads with 'lh v0,82(sp)'. So the next attempt should target the BASE pointer's register, not the dy spelling - anything that makes the base take $a1 in the base (no-dy) body closes both the extra reload and the a0/a1 residual.
// R734: re-measured LIVE 97.16% / 1436 / 359, unchanged from R566/R575/R615/R641/R642/R663/R693.
// Three more measured negatives, all on the R693 lead (make the base take $a1 by giving the
// delta.vy value a home that does not cross a call) - the lead is now CLOSED:
// (F) 'deltaVy = delta.vy;' (s16) placed right AFTER the chain-4 rotationY store, angle reads
//     deltaVy: 95.13% / 1452 / 363, regs=10. cc1 still reloads the field ('lhu $21,82(sp)') rather
//     than forwarding the store, gives deltaVy callee-saved $s5, and pushes actorIndex to $fp.
// (G) an s32 carrier that is narrowed before the calls ('deltaY = <diff>; delta.vy = deltaY;'
//     then 'deltaVy = deltaY;' at chain 4, angle reading deltaVy): 95.64% / 1448 / 362, regs=10 -
//     cc1 SINKS the (s16) conversion to the use after ratan2 ('sll $2,$23,16 / sra $2,$2,16'), so
//     deltaY crosses both calls in $s7 anyway and actorIndex moves to $fp. Sinking a conversion to
//     its use is not controllable from C, so no carrier spelling can keep the SImode value in a
//     caller-saved register the way retail's a0 does.
// (H) the 0x400000 arm's statements reordered to retail's machine order (move.vx += stepX; rotation
//     |= 0x8000; move.vz += stepZ): 97.13% / 1436 / 359, same 55 differing lines - the interleave is
//     reorg's, source order does not reach it. Reverted.
// R774: re-measured LIVE 97.16% / 1436 bytes / 359 insns (retail 1432 / 358), unchanged since R566/R575/R615/R641/R642/R663/R693/R734. Lever
// j-a-call-crossing-narrow-delta-always-costs-a-new-saved-register covers exactly this body and says the reload body is the best reachable shape.
// New measured negatives this round: (I) casting the whole vy difference at the store site,
// 'delta.vy = (s16)(tracked.rotation.y - track->rotationY);', is BYTE-IDENTICAL to the park (97.16 / 1436 / 359, same 55 lines) - the field
// stays the only home for the value, so no conversion is materialised early and no SImode value survives to be narrowed in the bnez delay
// slot; (J) deleting the park's dead 'VECTOR unused;' local gives 97.10 / 1436 / 359 with 99 differing lines - that unused slot is
// load-bearing for the stack/allocno layout, so it stays. Do not reopen without a new lever.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/field/nonmatchings/main/misc8", func_80082620);
#else
void func_80082620(int actorIndex, FieldActor* pFieldActor, ActorData* pActor) {
    IVEC3 moveVec;
    VECTOR normal;
    VECTOR unitNormal;
    VECTOR unused;
    SVECTOR delta;
    SpritePhysicsView* pSprite;
    s32 stepX = 0;
    s32 stepZ = 0;
    u_int triMaterial = 0;
    s32 limit;
    s32 angle;
    s32 distance;
    s32 posX;
    s32 posZ;
    s32 targetPosX;
    s32 targetPosZ;
    FieldActor* pTracked;
    ActorData* pTarget;

    if (!((pActor->flags >> (pActor->walkmeshId + 3)) & 1)) {
        if (g_FieldPartyMoveInProgress == 0) {
            triMaterial = pActor->curWalkmeshTriMaterial;
        }
    }
    pSprite = (SpritePhysicsView*)pFieldActor->pSpriteData;
    FieldGetVec2FromPolar(&moveVec, D_800ADFC4[(triMaterial >> 9) & 3],
        (g_FieldMaterialAngles[(triMaterial >> 11) & 7] + (u_short)g_FieldControl.angle) & 0xFFF);
    if (pActor->scriptFlags.flags & 0x41800) {
        if (triMaterial & 0x4000) {
            pActor->move.vx += moveVec.x;
            pActor->move.vy += moveVec.y;
            pActor->move.vz += moveVec.z;
        }
    } else {
        s32 height = pActor->fallSpeed;

        if (triMaterial & 0x420000) {
            normal.vx = -(pActor->curTriNormal.vx * pActor->curTriNormal.vy) >> 15;
            normal.vy = 0;
            normal.vz = -(pActor->curTriNormal.vz * pActor->curTriNormal.vy) >> 15;
            if (normal.vx == 0) {
                normal.vx = 1;
            }
            if (normal.vy == 0) {
                normal.vy = 1;
            }
            if (normal.vz == 0) {
                normal.vz = 1;
            }
            VectorNormal(&normal, &unitNormal);
            if (unitNormal.vx == 0) {
                unitNormal.vx = 1;
            }
            if (unitNormal.vy == 0) {
                unitNormal.vy = 1;
            }
            if (unitNormal.vz == 0) {
                unitNormal.vz = 1;
            }
            stepX = unitNormal.vx * (height >> 17) << 4;
            stepZ = unitNormal.vz * (height >> 17) << 4;
            limit = 0xC;
            if (triMaterial & 0x400000) {
                limit = 0x18;
            }
            if (limit <= (pActor->fallSpeed >> 16)) {
                pActor->fallSpeed = limit << 16;
            } else {
                pActor->fallSpeed += pSprite->gravity;
            }
            pSprite->unk10 = pActor->fallSpeed >> 1;
        }
        if (triMaterial & 0x400000) {
            ((u_short*)&pActor->rotation.vx)[0] |= 0x8000;
            pActor->move.vx += stepX;
            pActor->move.vz += stepZ;
        }
        if (pActor->canInteract == 0xFF) {
            if (triMaterial & 0x20000) {
                pActor->move.vx += stepX;
                pActor->move.vz += stepZ;
            }
            if (triMaterial & 0x8000) {
                pActor->move.vx += moveVec.x;
                pActor->move.vy += moveVec.y;
                pActor->move.vz += moveVec.z;
            }
        }
    }

    if (pActor->canInteract != 0xFF) {
        if ((g_FieldActors[pActor->canInteract].pActorData->flags & 0xC0) == 0xC0) {
            if (!(pActor->flags134 & 0x80)) {
                pActor->pTargetTrack = HeapAlloc(0xC, 0);
                pActor->flags134 |= 0x80;
            }
            pTracked = g_FieldActors;
            delta.vx = pTracked[pActor->canInteract].rotation.x -
                ((FieldActorTargetTrack*)pActor->pTargetTrack)->rotationX;
            delta.vy = pTracked[pActor->canInteract].rotation.y -
                ((FieldActorTargetTrack*)pActor->pTargetTrack)->rotationY;
            delta.vz = pTracked[pActor->canInteract].rotation.z -
                ((FieldActorTargetTrack*)pActor->pTargetTrack)->rotationZ;
            ((FieldActorTargetTrack*)pActor->pTargetTrack)->rotationY =
                pTracked[pActor->canInteract].rotation.y;
            pTarget = g_FieldActors[pActor->canInteract].pActorData;
            targetPosX = pTarget->position.vx;
            posX = pActor->position.vx;
            posZ = pActor->position.vz;
            targetPosZ = pTarget->position.vz;
            if (!(pActor->rotation.vx & 0x8000)) {
                ((FieldActorTargetTrack*)pActor->pTargetTrack)->distance =
                    FieldGetActorDistance2D(actorIndex, pActor->canInteract);
            }
            distance = ((FieldActorTargetTrack*)pActor->pTargetTrack)->distance;
            angle = (s16)ratan2(targetPosZ - posZ, targetPosX - posX) - delta.vy - 0x800;
            pActor->move.vx += targetPosX + ((rsin(angle) * distance) << 4) - posX;
            pActor->move.vz += targetPosZ + ((rcos(angle) * distance) << 4) - posZ;
        }
    }

    if ((pActor->flags & 0x22000) == 0x22000) {
        pActor->move.vx -= (((s32*)g_FieldActorModelPointers[g_FieldActorModelPointerIndex])[0x128 / 4] << 16) /
            pActor->moveSpeed << 8;
        pActor->move.vz -= (((s32*)g_FieldActorModelPointers[g_FieldActorModelPointerIndex])[0x130 / 4] << 16) /
            pActor->moveSpeed << 8;
        g_FieldActorModelPointerIndex++;
    }
}
#endif



















extern s32 g_FieldUpdatingActorIndex;
extern s32 g_FieldPlayerInputEnabled;
extern s32 g_FieldWalkOverrideActive;
extern s32 g_FieldPartyActorSlots[];
extern u16 g_FieldP1ButtonsPressed;
int func_8008492C(ActorData* pActor);
int FieldProbeWalkmeshAtAngle(VECTOR* pVec, ActorData* pActor, SVECTOR* pPoints, s16 angle);
int FieldProbeWalkmeshSlideAlongWall(VECTOR* pVec, ActorData* pActor, SVECTOR* pPoints, s16 angle);

/* Matched (R508): 368 insns / 1472 bytes, retail's exactly. The only objdiff
   residual is the typed `g_FieldPartyActorSlots[1]`/`[2]` reloc against the
   splat names D_8005A448 / D_8005A44C, which links to the same bytes
   (check_bin.sh field OK). Three spellings are load-bearing:
   - the sign test is written TWICE, `(u_short)angle & 0x8000` for the
     rotation-locked guard and plain `angle & 0x8000` for the pos/step
     dispatch; with one expression cc1 jump-threads it into the nested form
     and loses three instructions;
   - `index = actorIndex;`, an alias used only by the g_PlayerActorIndex
     compare, is what makes global-alloc hand $s5 to actorIndex and $s6 to
     pFieldActor (without it the pair mirrors);
   - the 0x60/0x30 speed stores go to `pSprite->moveSpeed` (sprite +0x18),
     not to the step vector. */
void FieldUpdateActorMovement(int actorIndex, FieldActor* pFieldActor, ActorData* pActor) {
    VECTOR pos;
    SVECTOR points[2];
    SpriteData* pSprite;
    s32 savedFlags;
    s32 moving;
    s16 animationId;
    int angle;
    s32 index;
    int result;

    pSprite = pFieldActor->pSpriteData;
    angle = pActor->rotation.vx;
    g_FieldUpdatingActorIndex = actorIndex;
    if (pActor->scriptFlags.flags & 0x1000000) {
        return;
    }
    animationId = 1;
    if ((pActor->scriptFlags.flags & 0x4000) && (g_FieldP1ButtonsPressed & 0x40) && g_FieldPlayerInputEnabled == 1) {
        animationId = 2;
    }
    if (pActor->scriptFlags.flags & 0x1800) {
        if (pActor->curAnimationId != animationId) {
            switch (pActor->curAnimationId) {
            case 1:
                animationId = 1;
                break;
            case 2:
                animationId = 2;
                break;
            }
        }
    }
    if (pActor->hitTimer >= 9) {
        pActor->hitTimer--;
    }
    moving = pActor->move.vx | pActor->move.vy | pActor->move.vz;
    if (func_8008492C(pActor) == -1) {
        moving = 1;
    }
    index = actorIndex;
    if ((u_short)angle & 0x8000) {
        if (moving) {
            goto dispatch;
        }
        if (!(pActor->scriptFlags.flags & 0x40800)) {
            goto locked;
        }
    }
dispatch:
    if (!(angle & 0x8000)) {
        FieldSetSpriteStepFromAngle(pSprite, angle, pFieldActor);
        pos.vx = pSprite->step.x;
        pos.vy = pSprite->step.y;
        pos.vz = pSprite->step.z;
        pos.vx += pActor->move.vx;
        pos.vy += pActor->move.vy;
        pos.vz += pActor->move.vz;
        pActor->rotation.vy = angle;
    } else {
        angle = pActor->rotation.vy & FIELD_ANGLE_MASK;
        pos.vx = pActor->move.vx;
        pos.vy = pActor->move.vy;
        pos.vz = pActor->move.vz;
    }
    if (FieldCheckActorInZone2D((IVEC3*)&pos, pActor) != 0) {
        goto stopped;
    }
    if (pos.vx != 0 || pos.vz != 0) {
        angle = -(s16)ratan2(pos.vz, pos.vx) & FIELD_ANGLE_MASK;
    }
    result = -1;
    if (pActor->walkmeshTriIds[pActor->walkmeshId] != -1) {
        savedFlags = pActor->scriptFlags.flags;
        if (index == g_PlayerActorIndex) {
            if (g_FieldPartyActorSlots[1] != ACTOR_ID_INVALID) {
                pActor->scriptFlags.flags =
                    savedFlags | (g_FieldActors[g_FieldPartyActorSlots[1]].pActorData->scriptFlags.flags & 0x600);
            }
            if (g_FieldPartyActorSlots[2] != ACTOR_ID_INVALID) {
                pActor->scriptFlags.flags |=
                    g_FieldActors[g_FieldPartyActorSlots[2]].pActorData->scriptFlags.flags & 0x600;
            }
        }
        if ((pActor->scriptFlags.flags & 0x41800) == 0 && pActor->canInteract == ACTOR_ID_INVALID &&
            g_FieldWalkOverrideActive == 0) {
            result = FieldProbeWalkmeshSlideAlongWall(&pos, pActor, points, angle);
        } else {
            result = FieldProbeWalkmeshAtAngle(&pos, pActor, points, angle);
        }
        pActor->scriptFlags.flags = (pActor->scriptFlags.flags & ~0x600) | (savedFlags & 0x600);
    }
    if (result == -1) {
        goto stopped;
    }
    goto tail;
locked:
    pActor->rotation.vx |= 0x8000;
    animationId = pActor->defaultAnimationId;
stopped:
    pActor->fallSpeed = 0x10000;
    pActor->move.vx = 0;
    pActor->move.vy = 0;
    pActor->move.vz = 0;
    pos.vx = 0;
    pos.vy = 0;
    pos.vz = 0;
    pSprite->step.x = 0;
    pSprite->step.z = 0;
    pActor->rotation.vy |= 0x8000;
tail:
    pActor->flags &= ~0x1000;
    if (pActor->scriptFlags.flags & 0x800) {
        if (g_Unknown_800B2344 == 0) {
            if (((s16*)&pSprite->position)[3] != pSprite->groundY) {
                if (animationId == 2) {
                    pSprite->moveSpeed = pSprite->field_0x82 * 0x60;
                } else {
                    pSprite->moveSpeed = pSprite->field_0x82 * 0x30;
                }
            } else {
                pSprite->moveSpeed = 0;
            }
        }
        animationId = g_FieldCurrentModelAnimationId[0];
    } else {
        if (pActor->rotation.vx & 0x8000) {
            animationId = pActor->defaultAnimationId;
        }
        if (FieldActorGetWalkmeshTriMaterial(pActor) & 0x200000) {
            if ((pActor->rotation.vx & 0x8000) && pActor->curAnimationId == 6) {
                pActor->flags |= 0x1000;
            }
            animationId = 6;
        }
    }
    if (pActor->animationOverride != ACTOR_ID_INVALID) {
        animationId = pActor->animationOverride;
    }
    if ((pActor->curAnimationId != animationId) && !(pActor->scriptFlags.flags & 0x2000000)) {
        pActor->curAnimationId = animationId;
        FieldSetGearModelAnimationForActor(pSprite, animationId, pFieldActor);
    }
    if (pActor->curWalkmeshTriMaterial & 0x100) {
        pos.vx >>= 1;
        pos.vz >>= 1;
    }
    pActor->moveModified.vx = pos.vx;
    pActor->moveModified.vy = pos.vy;
    pActor->moveModified.vz = pos.vz;
    pActor->move.vx = 0;
    pActor->move.vy = 0;
    pActor->move.vz = 0;
}



int FieldClampAngleDelta(int angle, int limit) {
    if (angle < 0) {
        angle += 0x4000;
        limit = -limit;
        if (angle < limit) {
            angle = limit;
        }
        if (angle > 0) {
            angle = 0;
        }
    } else {
        angle -= 0x4000;
        if (limit < angle) {
            angle = limit;
        }
        if (angle < 0) {
            angle = 0;
        }
    }
    return angle;
}

void FieldConvertIVec3ToSVector(SVECTOR* pDst, IVEC3* pSrc) {
    pDst->vx = pSrc->x >> 0x10;
    pDst->vy = pSrc->y >> 0x10;
    pDst->vz = pSrc->z >> 0x10;
}

void SpriteSetDirection(SpriteData*, s16);

void FieldSetSpriteStepFromAngle(SpriteData*, s16, FieldActor*);

/* 96.86% (144 vs retail 148 bytes): the frame is 0x18 instead of 0x20 and the
   one missing instruction is retail's copy of rotation.vy out of the load
   register before the 0x8000 mask test (lh v0 / move v1,v0 / andi v0,v0,0x8000)
   where gcc loads straight into v1 and masks from it. Retail's RTL therefore
   tested the load result and did the arithmetic on a SECOND variable, but every
   two-variable spelling (s16/s16, s16/s32, u16 test variable) is copy-propagated
   back into one pseudo. Everything else, including the do/while(0) that holds
   the vy store out of the jal delay slot, is identical. Tried: s16 vs s32 vs u16
   variables, the test reading the field directly (90.92%: gcc then does not CSE
   the second load), an unused int local (frame only), gcc-2.7.2-cdk (89.27%),
   2.6.0 (92.51%), permuter 2 runs / 1896 iters (base 113 = best 113).
   Round 294: retail's 0x20 frame is vars= 8 (gcc prints it in its own .frame
   line), i.e. the original had 8 bytes of stack locals it never touched; one
   unused u32 (4 bytes) is NOT enough (still 0x18). `u32 spare2[2];` as the last
   declarations reproduces the frame exactly and the body below is 97.03% (144
   vs 148) with every instruction but retail's move in place; gcc loads into v1
   and ANDs into v0 where retail loaded into v0, copied to v1 and ANDed v0.
   Third permuter run on this body (1796 iters) also found nothing.
*/
/* R369 note: re-measured 97.03% (144 vs retail 148). The one missing instruction
   is retail's `move v1,v0` after `lh v0,0x106`: retail loads into v0, copies to
   v1 for the arithmetic and masks the test in v0; gcc loads straight into v1.
   Also tried this round: the assignment embedded in the condition, an s32
   `current`, a separate s32 copy local (coalesced, frame shrank to 0x18) and an
   s16 `masked = current & 0x8000` local (90.14%, load became lhu plus sll/sra).
   gcc will not materialise an SImode subreg copy of a single-live-range HImode
   value; three permuter runs on this body found nothing. */
/* R396: re-measured 97.03% (144 vs retail 148). New this round: an s32 load
   local with an s16 copy (both directions - mask on the wide one, mask on the
   narrow one), which copy-propagates back to one pseudo; preset screen -O1
   91.46, -O3 97.03, cdk -O3 93.78, -G0 97.03. The missing instruction is
   retail's copy of the lh result into the arithmetic register; gcc merges the
   two because the load has one live range. */
/* PARKED R419 97.03% (144 bytes / 36 insns vs retail 148 / 37). The only residual
   is retail's HImode copy: retail loads into v0, copies to v1 for the ternary
   arithmetic and masks the test in v0 (`lh v0,0x106 / move v1,v0 / andi
   v0,v0,0x8000`); gcc loads straight into v1 (`lh v1 / andi v0,v1,0x8000`).
   gcc copy-propagates every two-variable spelling, so the copy is an SImode
   subreg the allocator never materialises. The 0x20 frame with 8 bytes of
   unused stack vars is reproduced exactly by the `u32 spare2[2];` declaration.
   Levers checked R419 (move/copy/missing/extra): clamp-copy-shape, sltiu-copy
   and live-value-costs-nothing all describe a boolean/narrow copy, none of them
   a HImode load promoted to SImode. Prior rounds: s16/s32/u16 variables both
   directions, mask read off the field directly (90.92), assignment in the
   condition, unused int local, cdk (89.27), 2.6.0 (92.51), -O1 (91.46), -O3 and
   -G0 (97.03), four permuter runs (base 113 = best 113). Not a hand job. */
/* PARKED R432 97.03% (144 bytes / 36 insns vs retail 148 / 37). Unchanged from R419:
   the only residual is retail's HImode copy of the lh result (lh v0,0x106 / move v1,v0 /
   andi v0,v0,0x8000); gcc loads into v1 and masks v0 from it. R432 re-measured after
   unpark: identical diff, and lever.py (move/copy/HImode/load/promoted plus the
   'value both arms compute' and 'combine folds mask' headings) names no mechanism for a
   HImode load promoted to SImode, so this stays a compiler-shape wall (4 permuter runs,
   base 113 = best 113). Do not reopen without a new lever. */
// PARKED R602 97.03% (144 bytes / 36 insns vs retail 148 / 37). Re-measured after unpark with the live body: unchanged from R432, so the note is accurate, not stale. NEW spelling measured this round (the one that would have produced retail's copy through cse1 rather than through the allocator): TWO consecutive reads of the same field into two HImode locals with the test on the first and the ternary arithmetic on the second - 'current = ...->rotation.vy; other = ...->rotation.vy; if (!(current & 0x8000)) angle = (other + delta) & 0xFFF;' - is BYTE-IDENTICAL to the one-local body (144 / 36), i.e. cc1's cse1 folds the second load to an equivalence and the equivalent-register substitution hands the arithmetic the same pseudo. So retail's 'move v1,v0' is not a cse copy either, and every route into it is closed: with two variables the compiler unifies them, with one it never materialises the copy. Still a compiler-shape wall; do not reopen without a new lever.
// PARKED R637 97.03% (144 bytes / 36 insns vs retail 148 / 37). Re-measured live after unpark: identical diff to R432/R602 (retail's HImode copy lh v0/0x106 - move v1,v0 - andi v0,v0,0x8000 vs our lh v1/andi v0,v1,0x8000; same registers, only the load destination differs). R637 lever.py (move/copy/missing/extra/HImode/load/promoted) returns no new mechanism. Closed: do not reopen without a new lever.
// PARKED R659 97.03% (144 bytes / 36 insns vs retail 148 / 37). Re-measured live after unpark: identical diff to R432/R602/R637 (retail lh v0,0x106 / move v1,v0 / andi v0,v0,0x8000 vs ours lh v1 / andi v0,v1,0x8000). NEW axis measured this round: an explicit SImode local fed from the HImode local and used for the ternary arithmetic ('current = ...vy; if (!(current & 0x8000)) { wide = current; angle = (wide + delta) & 0xFFF; }') is BYTE-IDENTICAL (144 / 36) - gcc's sign-extending HImode->SImode promotion of an lh result is a free subreg, so no copy is materialised, which closes the last two-variable route. Also re-confirmed the s16 masked-local spelling is 90.14 / 152 / 38 (lhu + sll/sra). Mechanism, now precise: retail's allocator put the lh result and the andi destination in the SAME register (v0) and therefore had to copy the value to v1 for the second (arith) use; gcc 2.7.2 here gives the load v1 and the andi destination v0, so no copy is needed and none is emitted. The copy can only appear if the source makes the test operand and the arith operand two DIFFERENT pseudos, and cse1 unifies every two-variable spelling measured (six rounds). Closed.
// PARKED R689 97.03% (144 bytes / 36 insns vs retail 148 / 37), re-measured LIVE after unpark: identical to R432/R602/R637/R659 (retail lh v0,0x106 / move v1,v0 / andi v0,v0,0x8000 vs ours lh v1 / andi v0,v1,0x8000). One fresh spelling this round, negative: the test as an unsigned comparison 'if ((u16)current < 0x8000)' = 88.65% / 152 bytes / 38 insns, because the cast makes the load lhu and adds a width fixup - the andi form is the right one. Closed: retail's move is the allocator's in-place-andi choice (the andi input dies there in retail's allocation), every two-pseudo spelling is cse-unified, 4 permuter runs found nothing.
// PARKED R732 97.03% (144 bytes / 36 insns vs retail 148 / 37). Unparked and re-measured LIVE this round: identical residual to R432/R602/R637/R659/R689 - retail 'lh v0,262(s0) / nop / move v1,v0 / andi v0,v0,0x8000 / bnez' against our 'lh v1,262(s0) / nop / andi v0,v1,0x8000 / bnez', every other instruction and the 0x20 frame with the 8 unused stack bytes exact. ONE fresh negative measured: the ternary arithmetic re-reading the field across the branch ('angle = (pActorData->rotation.vy + ((direction & 1) ? -0x400 : 0x400)) & 0xFFF;' with 'current' still read for the test) is BYTE-IDENTICAL to the one-local body (144 / 36) - cse1 substitutes the loaded pseudo for the second mem read even though the andi in retail destroys it, so that route to a distinct arithmetic pseudo is closed too. Mechanism stays: retail's two pseudos were the tested value (load+andi in v0, dead at the andi) and the arithmetic value (copied to v1); no C spelling measured in seven rounds makes gcc keep them apart, because every copy is copy-propagated and every second read is cse-folded. Do not reopen without a new lever.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/field/nonmatchings/main/misc8", func_800831F4);
#else
void func_800831F4(SpriteData* pSprite, ActorData* pActorData, FieldActor* pActor, int direction) {
    s16 angle;
    s16 current;
    s16 angleCopy;
    u32 spare2[2];

    if (pActorData->moveModified.vx != 0 || pActorData->moveModified.vz != 0) {
        current = pActorData->rotation.vy;
        if (!(current & 0x8000)) {
            angle = (current + ((direction & 1) ? -0x400 : 0x400)) & 0xFFF;
            // the do/while(0) holds the vy store out of the jal delay slot; a bare block does not
            do {
                angleCopy = angle;
                pActorData->rotation.vx = angle;
            } while (0);
            pActorData->rotation.vy = angleCopy;
            FieldSetSpriteStepFromAngle(pSprite, pActorData->rotation.vx, pActor);
            angle = pActorData->rotation.vy | 0x8000;
            pActorData->rotation.vx = angle;
            pActorData->rotation.vy = angle;
        }
    }
}
#endif










void FieldGetTrianglePlaneHeight(SVECTOR* pA, SVECTOR* pB, SVECTOR* pC, SVECTOR* pOut, VECTOR* pNormal);

// Height the polygon check starts from: no polygon was under the test point
#define FIELD_POLY_HEIGHT_NONE 0x7FFFFFFF
// Command bit that says the primitive has four vertices instead of three
#define FIELD_POLY_COMMAND_QUAD 0x8

// One word of the command stream pBounds->pCommands points at: either the command
// word itself (primitiveCount << 16 | opcode) or a pair of vertex indices.
typedef union {
    /* 0x0 */ u32 command;
    /* 0x0 */ u16 indices[2];
} FieldModelCommandWord;

// The 0xB8-byte scratch block the polygon check runs in: it holds the polygon
// transformed to screen space, the matrices the GTE works from and the lowest
// plane height found so far.
typedef struct {
    /* 0x00 */ s32 sxy[4]; // Screen x/y of the four transformed vertices
    /* 0x10 */ s32 sxyRef; // Screen x/y of the point the check is made for
    /* 0x14 */ SVECTOR v[4]; // The polygon's vertices, transformed
    /* 0x34 */ SVECTOR planePoint; // x/z of the test point, y the plane's height there
    /* 0x3C */ long flag; // RotTransSV's flag word
    /* 0x40 */ MATRIX screenMatrix; // Actor to screen, the one handed to the GTE
    /* 0x60 */ MATRIX workMatrix;
    /* 0x80 */ MATRIX parentMatrix;
    /* 0xA0 */ s32 minHeight;
    /* 0xA4 */ SVECTOR* pVertices;
    /* 0xA8 */ undefined32 unkA8;
    /* 0xAC */ u32 command; // opcode of the command being walked
    /* 0xB0 */ SVECTOR rotation;
} FieldPolyCheckScratch; // Size: 0xB8

extern MATRIX D_800AFC30;

// Returns 0 and the height of the lowest polygon under (refX, refZ) in *pHeight,
// -1 when the actor's model has no polygon there.
/* PARKED 90.12% (454 insns / 1816 bytes vs retail 451 / 1804, i.e. 3 over).
   The register permutation is retail's (s3 scratch, s4 pCmd, s5 actorIndex,
   s6 pBounds, s2 base) and the prologue, the switch dispatch, the rotate block
   and the parent block are retail's apart from scheduling.
   What got here, in order of what each bought (all measured):
   83.18 base (see the older history below).
   85.30 the 0x6C gap in the parent/rotate block was ONE base register: retail
   loads `lui/addiu &g_FieldActors` into s2 and reaches &g_Scene.worldRotationMatrix
   as `addiu a0,s2,-0x6C` (0x800AFB10-0x6C = 0x800AFAA4 = g_Scene+0x114), and that
   long-lived base is what pushes scratch/pCmd/actorIndex/pBounds from s2..s5 to
   s3..s6. Reached with `ppActorSlots = (FieldActor**)((u8*)&g_Scene + 0x180)`
   (g_FieldActors IS g_Scene+0x180) plus plain `&g_Scene.worldRotationMatrix`; gcc
   then shares the high half and emits the relative addiu itself. Writing
   `&g_FieldActors` and `(MATRIX*)((u8*)&g_FieldActors - 0x6C)` does NOT work:
   gcc folds both to `la` and emits two independent lui/addiu pairs (83.18).
   This is the misc3.c mechanism (casts off &g_Scene buy the relative addiu).
   88.49 the first CompMatrix of the parent block must be written in BOTH arms of
   the parentActorId test, not once before it; that is what puts retail's second
   `lui/addiu g_Scene+0x114 / lui/addiu D_800AFC30` pair inside the else arm and
   keeps the argument setup out of the shared tail.
   89.25 (454, 1816) gives case 1 a pActorData local: the switch test reads
   `pActorData->flags12C_0` and case 1 reads `pActorData->hideModeParam`, so gcc
   reuses the dispatch's loaded pointer for case 1 the way retail does
   (`lhu v0,112(a1)`), -5 insns. Cases 2 and 3 keep `g_FieldActors[...].pActorData`
   spelled out, which is what makes retail re-form the whole chain there too.
   90.12 (same size) case 1's arms are assigned vx (the value read) FIRST, then
   vy, then vz: retail's block is lhu / sh vy / sh vz / j / sh vx.
   Region accounting of the remaining 3 insns, measured from the diff:
   (a) rotate block is 4 SHORT: retail re-loads `g_FieldActors` (`lui`/`lw`/`nop`)
   for EACH of the three `workMatrix.t[k] = g_FieldActors[actorIndex]
   .transformMatrix.t[k]` copies; this body lets gcc merge two of the three
   loads, which is also what loses retail's two load-delay nops there.
   (b) parent tail is 5 OVER: retail keeps the scaled actor offset in s1 across
   the parentActorId test and the CompMatrix calls and ends `addu a1,a1,s1`, this
   body rematerialises `sll/addu/sll/subu/sll` from actorIndex at the join (the
   same offset IS in s1, live and untouched; gcc just chooses remat there).
   (c) the dispatch is 1 OVER: gcc copies the switch value into a1 for the case-3
   test (`move a1,v1` in the first beq's delay slot) where retail tests v1.
   (a) and (b) are the same CSE/remat coin flip in opposite directions, so a
   match needs all three at once; neither `FieldActor* pActor` nor a `MATRIX*
   pTransform` local hoisted before the test reproduces (b) - the hoisted pointer
   spelling loses retail's `lui`/`lw g_FieldActors` reload and measures 88.99 at
   449 insns, 8 bytes SHORT - and no plain spelling makes gcc keep the offset.
   Also tried and rejected: u16 refX/refZ (74.01), duplicating the rotate tail per
   case (66.81), `(MATRIX*)((u8*)ppActorSlots - 0x6C)` from a &g_FieldActors base
   (83.18, folds to la). Older history, still valid: 62 -> 75.91 the min-height
   tail must be `if (minHeight == NONE) { free; return -1; }` then
   store/free/return 0; 75.91 -> 78.75 refX/refZ are int, not u16; 78.75 -> 83.18
   the parent block must be emitted AFTER the rotate block (so the switch is
   `switch (flags12C_0 & 3)` with cases 1,2,3 and `default: goto parent`). */
/* R567 95.35% (451 insns / 1804 bytes = retail's EXACT size, 60 differing
   lines; the park was 90.12 / 1816 / 454). FOUR edits, each measured, each
   load-bearing:
   (1) 90.12 -> 91.98 and the rotate block becomes retail's instruction stream:
   `do { } while (0);` after each of the three `workMatrix.t[k] =
   g_FieldActors[actorIndex].transformMatrix.t[k]` copies. This is lever
   h-a-barrier-per-volatile-reload-puts-the-load-delay-nops-back: g_FieldActors
   is `FieldActor* volatile`, so each read reloads, and without the blocks cc1
   fills each reload's delay slot with the NEXT statement's `lui`/`lw` of the
   same global - retail's three base-load `nop`s only exist because its
   statements could not cross. Cost: +4 insns elsewhere (the parent tail then
   rematerialised the slot offset).
   (2) the parent tail's offset remat (retail `addu a1,a1,s1` against this body's
   five-instruction `sll/addu/sll/subu/sll` recompute from actorIndex) is NOT
   cse-across-a-join to be fixable by spelling: the join block has two
   predecessors, so cse1 flushes its table. It is a LOCAL: `s32 slotOffset =
   actorIndex * sizeof(FieldActor);` assigned at the head of the parent block and
   used at both later sites keeps the value in $s1 across the join exactly as
   retail does (91.98 -> 92.24, 454 -> 450).
   (3) 92.24 -> 93.91 and retail's exact size: retail reads the g_FieldActors
   base ONCE per parent arm and uses it for both `g_FieldActors[actorIndex]` and
   `g_FieldActors[parentActorId]` (`addu v0,s1,a1` then `addu a1,a1,v0`), so the
   if-arm needs one volatile read, not two. A local `FieldActor* pSlots =
   g_FieldActors;` inside the arm, indexed `&pSlots[pSlots[actorIndex]
   .pActorData->parentActorId].childMatrix`, gives that (the first spelling tried
   here, `pSlot[pSlot->...]`, is WRONG CODE - it indexes off the actor slot
   instead of the array base and only ties because the base is reused).
   (4) 93.91 -> 95.35 and the dispatch becomes retail's: the switch index is the
   2-bit bitfield `pActorData->flags12C_0`, so `switch (pActorData->flags12C_0)`
   is the source; the redundant `& 3` makes cc1 copy the index for the case-3
   test (`move a1,v1` in the first beq's delay slot) and that copy then steals
   $a1 for the whole function (pActorData lands in a2, the parent head's addu
   mirrors). Removing it fixed the dispatch AND case 2's value register.
   Plus one barrier in case 3 only: `do { } while (0);` after `rotation.vy = 0;`
   restores the base-load `nop` there (without it the body is 1 insn short at
   450; with the same barrier in case 2 it is 1 insn over at 452).
   RESIDUAL (60 lines, 20 of them branch offsets, all register/order):
   (a) case 2's `sh zero,0xb4` is emitted with the other zero store instead of
   after the pActorData load (retail: sh 0xb0 / chain / sh 0xb4 / j / sh vy).
   Case 3 is exact, so this is case 2's own schedule; a barrier after
   `rotation.vx = 0` is the one untried position.
   (b) the rotate block's `addiu a0,s2,-0x6c` (CompMatrix's g_Scene argument)
   sits 3 slots late, after the t[2] base load instead of in the t[1] load slot.
   (c) the parent head's base `lui/lw g_FieldActors` + `sll s1,v0,2` are hoisted
   above the six zero stores; a barrier after the six measured 92.90 (worse).
   (d) the parent if-arm builds `addiu s0,s3,0x60` / `addiu a0,s3,0x80` where
   retail reuses $s0 for 0x80 then 0x60 (`addu a0,s0,zero`), so ours spends $s1.
   (e) the parent tail's addu is offset-first here and base-first in retail; the
   `(u8*)g_FieldActors + slotOffset` spelling flips it (62 lines, same size).
   Measured dead this round: `switch` on an int local (93.70 / 450), no `& 3`
   plus no case-2 barrier and no case-3 barrier (94.54 / 450 / 127). Presets were
   screened in R441/R432: cdk 69.55, gcc 2.6.0 70.98, -O3 75.58, Default -O2 is
   right, and 2.6.0 drops seven already-matched unit functions.
   R568, four more variants measured on the 95.35 body, all dead:
   (f) `ppActorSlots = &g_FieldActors;` - retail's own base symbol for $s2 - is
   92.79 / 451 / 330 lines: the `%hi(g_FieldActors)` form appears, but then
   `g_Scene+0x114` can no longer be derived as s2-0x6C and the whole hand-out
   rotates. So the residual `lui s2,%hi(g_Scene) / addiu s2,s2,384` against
   retail's `%hi(g_FieldActors)` is a RELOCATION SPELLING difference, not code:
   g_FieldActors sits at g_Scene+0x180, both name 0x800AFB10 and link to the same
   bytes. Do not chase it.
   (g) an empty do-while after case 2's `rotation.vx = 0` (and, measured
   separately, after `rotation.vz = 0`) is 95.71 / 452 / 113: the score rises but
   the body is one instruction over retail and the registers rotate - unlinkable.
   (h) `(FieldActor*)((u32)g_FieldActors + slotOffset)` (base-first) at the parent
   TAIL gives retail's `addu a1,a1,s1` and costs two lines elsewhere (95.34 / 62);
   at the parent HEAD it changes no instruction shape (95.33 / 60).
   (i) PARKED BODY IS NOW 95.42 / 451 / 1804 / 60 lines: `pScratch->minHeight`
   moved in front of `pCmd` (sibling of the misc7 lever: a constant's register and
   materialisation point follow the position of its FIRST use in the source), worth
   +0.07 and no instruction. Measured beside it on the same body and worse:
   `minHeight` then `pVertices` then `pCmd` = 95.10 / 452 / 127 lines. The
   constant still lands in `$v1` where retail has `$a0`, and the three
   pBounds/refX/refZ loads interleave differently, so the head row is not closed.
   What is left is 60 lines, 20 of them branch offsets; each survivor is a
   register number or a two-slot schedule (retail's `addiu a0,s2,-0x6C` fills the
   `lw v0,36(v0)` load slot where this body has a nop and the addiu later).
*/
// R607 park: 96.22% / 1808 bytes / 452 insns = retail 1804/451 PLUS ONE (unlinkable until the nop below is filled).
//    NEW LEVER, measured this round: case 2's arm is now INSTRUCTION-EXACT
//    (sh vx / lui+lw g_FieldActors / nop / addu / lw / nop / lhu / sh vz / j / sh vy).
//    What produced it: retail's global reload sits BETWEEN the two zero stores, which
//    no straight-line statement order emits because cc1 emits the whole vy chain before
//    the stores. An empty do-while between `rotation.vx = 0` and the vy statement is a
//    block boundary that keeps the reload from being hoisted above the vx store:
//    `vx = 0; do { } while (0); vy = g_FieldActors[...].hideModeParam; vz = 0;`.
//    (Source order vx,vz,vy scores 95.87/1804/451 - retail's exact size - with case 2's
//    two zero stores in the wrong place; vx,vy,vz WITHOUT the barrier is 95.42/1804/451.
//    So the barrier is the load-barrier lever h-an-empty-do-while applied to a GLOBAL
//    RELOAD, not to a following test.)
//    THE ONE SURVIVING INSTRUCTION: the rotate block. Retail's t[1] group is
//    `lw v0,36(v0) / addiu a0,s2,-0x6C / sw v0,120(s3)` - the CompMatrix a0 (=
//    &g_Scene.worldRotationMatrix, derived as s2-0x6C off &g_FieldActors) fills that
//    load-delay slot. Our body puts the same addiu in the t[2] base-load slot instead
//    and leaves a nop after the t[1] value load => 452. Everything else in the rotate
//    block, the head, the two loops and the tail is unchanged from 95.87.
//    Measured dead this round (all on the body above): pSourceMatrix = &g_Scene.worldRotationMatrix
//    as its own statement before the t[1] store is copy-propagated (byte-identical);
//    the same with a barrier after it; dropping the barrier between t[1] and t[2] is
//    94.54/1800/450 (one SHORT); an s16 temp local for the case-2 hideModeParam is
//    byte-identical to the inline expression.
//    Head is still a pure reorder (lui v1,0x7fff/ori adjacent and the minHeight store
//    first, where retail splits lui a0 off right after the jal, stores minHeight after
//    the pVertices load in $a0); (a) of the older note is closed.
// R616 re-park: same body, 96.22% / 1808 bytes / 452 insns against retail 1804/451; the one extra
// instruction is the same rotate-block nop R607 left. WHY it cannot fill (measured from
// build/src/field/main/misc8.c.s this round): retail's CompMatrix a0 setup fills the slot after the t1
// value load, and reorg cannot pull it up from the call setup because the t2 statement's 'lw
// $2,g_FieldActors' DEFINES $2 and stops the forward scan. So the a0 setup must be emitted between the t1
// store and the t2 base load, i.e. from a statement there that cc1 will not copy-propagate. Measured this
// round on this body: (1) 'pSourceMatrix = &g_Scene.worldRotationMatrix;' between the t1 barrier and the t2
// statement = 96.22 / 452 / 111 lines, copy-propagated, byte-identical; (2) the same statement with the t1
// barrier removed = 94.54 / 1800 / 123 (it also hoists the t2 base load into $3); (3)
// CompMatrix((MATRIX*)((u8*)ppActorSlots - 0x6C), ...) in the rotate block = 96.22 / 452 / 111,
// instruction-identical, and it is unreal C so it was dropped. Do not re-run these three.
// R643 re-measure: body is 96.22 / 1808 / 452 against retail 1804 / 451; the one extra
// instruction is still the rotate block's nop. Dropping the t1-to-t2 barrier again
// localises the mirror case: 94.54 / 1800 / 450, and the instruction that goes missing
// there is retail's load-delay nop after 'lw v0,%lo(g_FieldActors)' in the t1 group,
// because the t2 base pair (lui v1 / lw v1) moves up into that slot. So the barrier buys
// exactly that nop and costs retail's in-slot 'addiu a0,s2,-0x6C': with the barrier the
// addiu lands after the t2 base load, where reorg cannot pull it back because the t2
// 'lw v1,g_FieldActors' defines the register the delay slot would need. One instruction
// either side of retail, no spelling found this round.
// R664 re-park: 96.29% / 1808 bytes / 452 insns = retail 1804/451 plus the SAME rotate-block nop R607/R616/R643 left (unlinkable until it fills). NEW LEVER, +0.07 and 4 fewer differing lines: `pScratch->minHeight = FIELD_POLY_HEIGHT_NONE;` written LAST (after pCmd/pVertices/sxyRef) instead of first puts the 0x7fffffff constant in $a0 (retail's register) and retail's ori/ sw a0,160(s3) pair; minHeight-first gives $v1 (96.22 / 452 / 111 lines) and, placed after pCmd only, 96.15 / 452 / 111 lines - so the statement belongs at the END of the four. Remaining head rows are then a pure reorder inside one block: retail's `lui a0,0x7fff` is its 2nd insn (before move s3) and ours lands 6 slots later, retail's g_FieldActors pActorData load is after the sll/addu s5 chain and ours is 5 slots early. Re-measured with the new head: dropping the t1-to-t2 barrier is 94.61 / 1800 / 450 (still one SHORT, retail's t1 load-delay nop is what goes missing) - the barrier still buys exactly that nop and still costs the in-slot addiu a0,s2,-0x6C.
// R690 re-park: 96.29% / 1808 bytes / 452 insns against retail 1804 / 451; unchanged from R664. NEW measurement on the one open seam: an s32 temp for the t[2] copy (the t[2] group's base load defining $v0 is what stops reorg's forward scan from reaching the a0 LEA) is byte-identical to the inline expression - 452 / 96.29 - so the t[2] base register is not reachable from C either. Do not re-run that one. The remaining seam is still the single rotate-block nop behind the t[1] value load, with retail's addiu a0,s2,-108 in that slot.
// R699 re-park: 97.05% / 1808 bytes / 452 insns against retail 1804 / 451 - a NEW BEST over R664/R690's 96.29, from the HEAD's actor lookup: 'pSlot = (FieldActor*)(actorIndex * sizeof(FieldActor) + (u32)g_FieldActors); pActorData = pSlot->pActorData;' (the cast-sum spelling the parent path already uses) instead of the indexed 'g_FieldActors[actorIndex].pActorData'. It moves BOTH register ties in the first four stores onto retail's side (the 0x7fffffff constant and the pBounds->unk8 value swap / no more) and leaves exactly two head rows: the 'lui/lw g_FieldActors' base load sits 6 insns early (retail has it after the sll/subu index chain) and the sum's destination is $a1 (retail reuses the dying $v1). The rotate-block seam is unchanged: 452/1808 is retail plus the ONE load-delay nop behind the t[1] value load where retail has 'addiu a0,s2,-0x6C'. MEASURED this round and dead: the same two statements placed ABOVE the scratch stores gives retail's EXACT 451 / 1804 but 93.22 - the whole actor lookup then schedules to the top of the block, before the jal's delay slot, so the correct size is reachable and the head is what pays for it; minHeight written FIRST in this head is 95.79 / 1816 / 454. Preset screen this round: gcc-2.6.0 91.27, gcc-2.7.2-cdk 93.04 (and cdk drops the already-matched FieldActorGetWalkmeshTriMaterial to 65.77, so no unit switch).
// R733 re-park: 97.05% / 1808 bytes / 452 insns against retail 1804 / 451 -- unchanged from R699,
// still unlinkable by the SAME single rotate-block nop (retail's 'addiu a0,s2,-0x6C' fills the slot
// behind the t1 value load; ours emits a nop there and the addiu after the t2 base load).
// MEASURED this round on the R699 head (the one with the cast-sum actor lookup) and dead -- the R664
// head lever does NOT transfer to it: 'minHeight' moved 3rd (between pVertices and sxyRef) is
// 95.71 / 452 / 125, and sxyRef before pVertices is 96.37 / 452 / 117. Under this head the 0x7fffffff
// constant lands in $v1 and the pBounds->unk8 value in $a0 (retail: $a0 constant, $v1 value) in BOTH
// the 'minHeight last' and 'minHeight 3rd' positions, so the head row is a real allocator tie, not the
// statement position R664 found. R699's own numbers stand: minHeight FIRST under this head is
// 95.79 / 1816 / 454. Head residual is then: the g_FieldActors base load sits 6 insns early and the
// index sum's destination is $a1 where retail reuses the dying $v1.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/field/nonmatchings/main/misc8", func_80083288);
#else
s32 func_80083288(int actorIndex, FieldActorModelBounds* pBounds, int refX, int refZ, s32* pHeight, VECTOR* pNormal) {
    FieldPolyCheckScratch* pScratch;
    FieldModelCommandWord* pCmd;
    FieldActor** ppActorSlots;
    ActorData* pActorData;
    MATRIX* pSourceMatrix;
    FieldActor* pSlot;
    FieldActor* pSlots;
    s32 slotOffset;
    u32 command;
    int numPrimitives;
    int i;
    int j;

    pScratch = (FieldPolyCheckScratch*)FieldAllocScratchpad(sizeof(FieldPolyCheckScratch));
    pCmd = (FieldModelCommandWord*)pBounds->pCommands;
    pScratch->pVertices = ((SVECTOR**)pBounds->unk8)[0];
    pScratch->sxyRef = (refX << 16) + refZ;
    pScratch->minHeight = FIELD_POLY_HEIGHT_NONE;
    pSlot = (FieldActor*)(actorIndex * sizeof(FieldActor) + (u32)g_FieldActors);
    pActorData = pSlot->pActorData;
    switch (pActorData->flags12C_0) {
    case 1:
        pScratch->rotation.vx = pActorData->hideModeParam;
        pScratch->rotation.vy = 0;
        pScratch->rotation.vz = 0;
        goto rotate;
    case 2:
        pScratch->rotation.vx = 0;
        do {
        } while (0);
        pScratch->rotation.vy = g_FieldActors[actorIndex].pActorData->hideModeParam;
        pScratch->rotation.vz = 0;
        goto rotate;
    case 3:
        pScratch->rotation.vx = 0;
        pScratch->rotation.vy = 0;
        do {
        } while (0);
        pScratch->rotation.vz = g_FieldActors[actorIndex].pActorData->hideModeParam;
        break;
    default:
        goto parent;
    }
rotate:
    RotMatrix(&pScratch->rotation, &pScratch->workMatrix);
    ppActorSlots = (FieldActor**)((u8*)&g_Scene + 0x180);
    MulMatrix2(&(*ppActorSlots)[actorIndex].transformMatrix, &pScratch->workMatrix);
    pScratch->workMatrix.t[0] = g_FieldActors[actorIndex].transformMatrix.t[0];
    do {
    } while (0);
    pScratch->workMatrix.t[1] = g_FieldActors[actorIndex].transformMatrix.t[1];
    do {
    } while (0);
    pScratch->workMatrix.t[2] = g_FieldActors[actorIndex].transformMatrix.t[2];
    CompMatrix(&g_Scene.worldRotationMatrix, &pScratch->workMatrix, &pScratch->screenMatrix);
    goto setMatrices;
parent:
    pScratch->screenMatrix.t[2] = 0;
    pScratch->screenMatrix.t[1] = 0;
    pScratch->screenMatrix.t[0] = 0;
    pScratch->parentMatrix.t[2] = 0;
    pScratch->parentMatrix.t[1] = 0;
    pScratch->parentMatrix.t[0] = 0;
    slotOffset = actorIndex * sizeof(FieldActor);
    pSlot = (FieldActor*)(slotOffset + (u32)g_FieldActors);
    pSourceMatrix = &pScratch->parentMatrix;
    if (pSlot->pActorData->parentActorId != ACTOR_ID_INVALID) {
        CompMatrix(&g_Scene.worldRotationMatrix, &D_800AFC30, pSourceMatrix);
        pSourceMatrix = &pScratch->workMatrix;
        pSlots = g_FieldActors;
        CompMatrix(&pScratch->parentMatrix,
            &pSlots[pSlots[actorIndex].pActorData->parentActorId].childMatrix, pSourceMatrix);
    } else {
        CompMatrix(&g_Scene.worldRotationMatrix, &D_800AFC30, pSourceMatrix);
    }
    pSlot = (FieldActor*)(slotOffset + (u32)g_FieldActors);
    CompMatrix(pSourceMatrix, &pSlot->transformMatrix, &pScratch->screenMatrix);
setMatrices:
    SetRotMatrix(&pScratch->screenMatrix);
    SetTransMatrix(&pScratch->screenMatrix);

    for (i = pBounds->numCommands; i > 0; i--) {
        command = pCmd->command;
        pScratch->command = command & 0xFF;
        numPrimitives = command >> 16;
        if ((command & 0xFF) == 0xC4 || (command & 0xFF) == 0xC8) {
            pCmd++;
            continue;
        }
        pCmd++;
        if (!(command & FIELD_POLY_COMMAND_QUAD)) {
            for (j = 0; j < numPrimitives; j++) {
                RotTransSV(&pScratch->pVertices[pCmd->indices[0]], &pScratch->v[0], &pScratch->flag);
                RotTransSV(&pScratch->pVertices[pCmd->indices[1]], &pScratch->v[1], &pScratch->flag);
                pCmd++;
                RotTransSV(&pScratch->pVertices[pCmd->indices[0]], &pScratch->v[2], &pScratch->flag);
                pCmd++;
                pScratch->sxy[0] = (pScratch->v[0].vx << 16) + pScratch->v[0].vz;
                pScratch->sxy[1] = (pScratch->v[1].vx << 16) + pScratch->v[1].vz;
                pScratch->sxy[2] = (pScratch->v[2].vx << 16) + pScratch->v[2].vz;
                if (NormalClip(pScratch->sxy[0], pScratch->sxy[1], pScratch->sxyRef) < 0 ||
                    NormalClip(pScratch->sxy[1], pScratch->sxy[2], pScratch->sxyRef) < 0 ||
                    NormalClip(pScratch->sxy[2], pScratch->sxy[0], pScratch->sxyRef) < 0 ||
                    NormalClip(pScratch->sxy[0], pScratch->sxy[1], pScratch->sxy[2]) < 0) {
                    continue;
                }
                pScratch->planePoint.vx = refX;
                pScratch->planePoint.vz = refZ;
                FieldGetTrianglePlaneHeight(&pScratch->v[0], &pScratch->v[1], &pScratch->v[2],
                    &pScratch->planePoint, pNormal);
                if (pScratch->planePoint.vy < pScratch->minHeight) {
                    pScratch->minHeight = pScratch->planePoint.vy;
                }
            }
        } else {
            for (j = 0; j < numPrimitives; j++) {
                RotTransSV(&pScratch->pVertices[pCmd->indices[0]], &pScratch->v[0], &pScratch->flag);
                RotTransSV(&pScratch->pVertices[pCmd->indices[1]], &pScratch->v[1], &pScratch->flag);
                pCmd++;
                RotTransSV(&pScratch->pVertices[pCmd->indices[0]], &pScratch->v[2], &pScratch->flag);
                RotTransSV(&pScratch->pVertices[pCmd->indices[1]], &pScratch->v[3], &pScratch->flag);
                pCmd++;
                pScratch->sxy[0] = (pScratch->v[0].vx << 16) + pScratch->v[0].vz;
                pScratch->sxy[1] = (pScratch->v[1].vx << 16) + pScratch->v[1].vz;
                pScratch->sxy[2] = (pScratch->v[2].vx << 16) + pScratch->v[2].vz;
                pScratch->sxy[3] = (pScratch->v[3].vx << 16) + pScratch->v[3].vz;
                if (NormalClip(pScratch->sxy[0], pScratch->sxy[1], pScratch->sxyRef) < 0 ||
                    NormalClip(pScratch->sxy[1], pScratch->sxy[3], pScratch->sxyRef) < 0 ||
                    NormalClip(pScratch->sxy[3], pScratch->sxy[2], pScratch->sxyRef) < 0 ||
                    NormalClip(pScratch->sxy[2], pScratch->sxy[0], pScratch->sxyRef) < 0 ||
                    NormalClip(pScratch->sxy[0], pScratch->sxy[1], pScratch->sxy[2]) < 0) {
                    continue;
                }
                pScratch->planePoint.vx = refX;
                pScratch->planePoint.vz = refZ;
                if (NormalClip(pScratch->sxy[1], pScratch->sxy[2], pScratch->sxyRef) >= 0) {
                    FieldGetTrianglePlaneHeight(&pScratch->v[0], &pScratch->v[1], &pScratch->v[2],
                        &pScratch->planePoint, pNormal);
                } else {
                    FieldGetTrianglePlaneHeight(&pScratch->v[1], &pScratch->v[3], &pScratch->v[2],
                        &pScratch->planePoint, pNormal);
                }
                if (pScratch->planePoint.vy < pScratch->minHeight) {
                    pScratch->minHeight = pScratch->planePoint.vy;
                }
            }
        }
    }
    if (pScratch->minHeight == FIELD_POLY_HEIGHT_NONE) {
        FieldFreeScratchpad(sizeof(FieldPolyCheckScratch));
        return -1;
    }
    *pHeight = pScratch->minHeight;
    FieldFreeScratchpad(sizeof(FieldPolyCheckScratch));
    return 0;
}
#endif











void FieldNoOp(void) {
}

extern u_short g_FieldP1ButtonsReleased;
extern s16 g_FieldTextBoxInUseMask;
extern s32 D_800ADF64;
extern s32 D_80285988;
u_short FieldScriptGetBytecodeOffset(int scriptIndex, int routineIndex);

// Looks for another actor the player is touching or facing and, if it has a free script
// slot, starts its talk (2) or touch (3) routine.
void func_8008399C(int actorIndex, FieldActor* pFieldActor, ActorData* pActor) {
    VECTOR delta;
    VECTOR deltaSq;
    VECTOR radius;
    VECTOR radiusSq;
    ActorData* pOther;
    s32 talkFound;
    s32 priority;
    s32 routine;
    s32 nearRadius;
    s32 farRadius;
    s32 myY;
    s32 headY;
    s32 myX;
    s32 myZ;
    s32 rotY;
    s32 myRotY;
    s32 otherY;
    s32 angle;
    s32 direction;
    int i;
    int j;

    talkFound = 0;
    priority = 7;
    myY = (s16)(pActor->position.vy >> 16);
    headY = myY - pActor->height;
    nearRadius = pActor->solidRange + 8;
    farRadius = pActor->solidRange + 0x20;
    myX = pActor->position.vx >> 16;
    myZ = pActor->position.vz >> 16;
    rotY = pActor->rotation.vy & 0xFFF;
    for (i = 0; i < g_FieldActiveActorCount; i++) {
        pOther = g_FieldActors[i].pActorData;
        routine = 0xFF;
        // A second local: retail computes rotY before the loop and copies it inside.
        myRotY = rotY;
        if (!(pOther->scriptFlags.flags & 1) && pActor->canInteract != i) {
            otherY = (s16)(pOther->position.vy >> 16) + pOther->positionOffset.vy;
            if (pOther->flags & 0x180) {
                if (pOther->flags & 0x100) {
                    if ((g_FieldP1ButtonsReleased & 0x20) && !talkFound && !(pOther->flags & 0x4000000)) {
                        if (!(pOther->scriptFlags.flags & 0x220000) && g_FieldTextBoxInUseMask == 0) {
                            talkFound = 1;
                            routine = 2;
                            priority = 3;
                            delta.vx = (s16)(pOther->position.vx >> 16) - myX + pOther->positionOffset.vx;
                            delta.vz = (s16)(pOther->position.vz >> 16) - myZ + pOther->positionOffset.vz;
                            angle = -ratan2(delta.vz, delta.vx);
                            pOther->direction = angle >> 9;
                        }
                    } else if (!(pOther->scriptFlags.flags & 0xA20000)) {
                        routine = 3;
                        priority = 4;
                        delta.vx = (s16)(pOther->position.vx >> 16) - myX + pOther->positionOffset.vx;
                        delta.vz = (s16)(pOther->position.vz >> 16) - myZ + pOther->positionOffset.vz;
                        direction = -(ratan2(delta.vz, delta.vx) >> 9) & 7;
                        pOther->direction = direction;
                        if (D_800ADF64 == 0 && (pOther->scriptFlags.flags & 0x8000000)) {
                            D_800ADF64 = 1;
                            ((SpriteData*)pFieldActor->pSpriteData)->step.y = 0;
                        }
                    }
                } else {
                    D_800ADF64 = 0;
                }
            }
            if (pOther->scriptFlags.flags & 0x2000) {
                if (otherY >= headY && myY >= otherY - pOther->height && i != actorIndex &&
                    FieldCheckPointInExtentZone(myX, myZ, (FieldExtentZone*)pOther, 0x10) == 0) {
                    if ((g_FieldP1ButtonsReleased & 0x20) && !talkFound && !(pOther->flags & 0x4000000)) {
                        if (!(pOther->scriptFlags.flags & 0x220000) && g_FieldTextBoxInUseMask == 0) {
                            delta.vx = (s16)(pOther->position.vx >> 16) - myX + pOther->positionOffset.vx;
                            delta.vz = (s16)(pOther->position.vz >> 16) - myZ + pOther->positionOffset.vz;
                            angle = -ratan2(delta.vz, delta.vx);
                            direction = (angle >> 9) & 7;
                            angle = (myRotY - (angle & 0xFFF)) & 0xFFF;
                            if (!(pOther->flags & 0x40000) || (u32)(angle - 0x2BC) >= 0xA89) {
                                talkFound = 1;
                                routine = 2;
                                priority = 3;
                                pOther->direction = direction;
                                if (g_FieldSystemMode == 0) {
                                    D_80285988 = 1;
                                }
                            }
                        }
                    } else if (!(pOther->scriptFlags.flags & 0xA20000)) {
                        routine = 3;
                        priority = 4;
                        delta.vx = (s16)(pOther->position.vx >> 16) - myX + pOther->positionOffset.vx;
                        delta.vz = (s16)(pOther->position.vz >> 16) - myZ + pOther->positionOffset.vz;
                        direction = -(ratan2(delta.vz, delta.vx) >> 9) & 7;
                        pOther->direction = direction;
                        if (g_FieldSystemMode == 0) {
                            D_80285988 = 1;
                        }
                    }
                }
            } else {
                delta.vx = (s16)(pOther->position.vx >> 16) - myX + pOther->positionOffset.vx;
                delta.vz = (s16)(pOther->position.vz >> 16) - myZ + pOther->positionOffset.vz;
                delta.vy = farRadius + pOther->solidRange;
                gte_ldlvl(&delta);
                gte_nop();
                gte_nop();
                gte_sqr0_b();
                gte_stlvnl(&deltaSq);
                if (deltaSq.vx + deltaSq.vz < deltaSq.vy && otherY >= headY &&
                    myY >= otherY - pOther->height && i != actorIndex) {
                    delta.vx = (s16)(pOther->position.vx >> 16) - myX + pOther->positionOffset.vx;
                    delta.vz = (s16)(pOther->position.vz >> 16) - myZ + pOther->positionOffset.vz;
                    Square0(&delta, &deltaSq);
                    radius.vx = nearRadius + pOther->solidRange;
                    otherY = deltaSq.vx + deltaSq.vz;
                    radius.vz = farRadius + pOther->solidRange;
                    Square0(&radius, &radiusSq);
                    if (otherY < radiusSq.vz && (g_FieldP1ButtonsReleased & 0x20) && !talkFound &&
                        !(pOther->flags & 0x4000000)) {
                        if (!(pOther->scriptFlags.flags & 0x220000)) {
                            angle = -ratan2(delta.vz, delta.vx);
                            direction = (angle >> 9) & 7;
                            angle = (myRotY - (angle & 0xFFF)) & 0xFFF;
                            if ((u32)(angle - 0x2BC) >= 0xA89 && g_FieldTextBoxInUseMask == 0) {
                                talkFound = 1;
                                routine = 2;
                                priority = 3;
                                pOther->direction = direction;
                            }
                        }
                    } else if (!(pOther->scriptFlags.flags & 0xA20000) && otherY < radiusSq.vx) {
                        routine = 3;
                        priority = 4;
                        direction = -(ratan2(delta.vz, delta.vx) >> 9) & 7;
                        pOther->direction = direction;
                    }
                }
            }
        }
        if (routine != 0xFF) {
            for (j = 0; j < ACTOR_MAX_NUM_SCRIPTS; j++) {
                if (pOther->scripts[j].scriptId == (u8)routine) {
                    break;
                }
            }
            if (j == ACTOR_MAX_NUM_SCRIPTS) {
                for (j = 0; j < ACTOR_MAX_NUM_SCRIPTS; j++) {
                    if (pOther->scripts[j].flags_0x12 == 0xF && !pOther->scripts[j].isInUse) {
                        pOther->scripts[j].currentIP = FieldScriptGetBytecodeOffset(i, routine);
                        pOther->scripts[j].scriptId = routine;
                        pOther->scripts[j].flags_0x12 = priority;
                        pOther->rotation.vx = pOther->rotation.vy |= 0x8000;
                        break;
                    }
                }
            }
        }
    }
}

int FieldAllocScratchpad(int size);
void FieldFreeScratchpad(int size);
extern void func_800379C8(char* pFormat, ...);
extern const char D_8006FC48[]; // "POLYCHECK %d\n"
extern const char D_8006FC58[]; // "HITOFF\n"
extern s32 g_FieldWalkOverrideY;
extern s32 g_FieldWalkOverrideActive;
extern void ControllerResetState(void);
s32 func_80083288(int actorIndex, FieldActorModelBounds* pBounds, int refX, int refZ, s32* pHeight,
                  VECTOR* pNormal);

// The 0x20 bytes this function asks FieldAllocScratchpad for: the vector GTE
// Square0 measures, then the squared vector it writes back.
typedef struct {
    /* 0x00 */ VECTOR position;
    /* 0x10 */ VECTOR squared;
} FieldSquareScratch; // Size: 0x20

// The other-actor contact test. The loop's guard reads `pActorData` through the
// slot pointer and reads it AGAIN for the body: the repeated read is what makes
// cc1 keep the pointer in a call-clobbered temp across the `bnez` and copy it
// into $s0 after it (retail's `lw a2,0x4C(v0)` / `move s0,a2`, 4 bytes that no
// single-read spelling emits). The slot address must be the offset-first cast
// sum - a plain `&g_FieldActors[i]` mirrors that `addu` and scores 99.98.
void FieldUpdatePlayerActorContact(int actorIndex, FieldActor* pFieldActor, ActorData* pActor) {
    FieldSquareScratch* pScratch;
    FieldActorModelData* pModelData;
    SpriteData* pSprite;
    ActorData* pOther;
    FieldActor* pCurFieldActor;
    IVEC3 targetPos;
    SVECTOR ref;
    VECTOR normal;
    s32 refX;
    s32 refZ;
    s32 myY;
    s32 floorY;
    u_int scriptFlags;
    s32 contact;
    s32 hitCount;
    s32 savedCanInteract;
    s32 nearest;
    s32 groundY;
    s32 otherY;
    int i;
    u_int otherFlags;

    pScratch = (FieldSquareScratch*)FieldAllocScratchpad(sizeof(FieldSquareScratch));
    targetPos.x = pActor->position.vx;
    targetPos.y = pActor->position.vy;
    targetPos.z = pActor->position.vz;
    targetPos.x += pActor->moveModified.vx;
    targetPos.y += pActor->moveModified.vy;
    targetPos.z += pActor->moveModified.vz;
    FieldConvertIVec3ToSVector(&ref, &targetPos);
    refX = ref.vx;
    refZ = ref.vz;
    myY = (s16)(pActor->position.vy >> 16);
    floorY = myY - pActor->height;
    scriptFlags = pActor->scriptFlags.flags;
    savedCanInteract = pActor->canInteract;
    nearest = FIELD_POLY_HEIGHT_NONE;
    hitCount = 0;
    contact = 0;
    for (i = 0; i < g_FieldActiveActorCount; i++) {
        if (i == actorIndex) {
            continue;
        }
        pCurFieldActor = (FieldActor*)(i * sizeof(FieldActor) + (u32)g_FieldActors);
        if (pCurFieldActor->pActorData->scriptFlags.fields.scriptFlags_0x0) {
            continue;
        }
        pOther = pCurFieldActor->pActorData;
        otherFlags = pOther->scriptFlags.flags;
        pOther->flags &= ~0xC100;
        if (pOther->flags & 0x80) {
            pModelData = g_FieldActors[i].pModelData;
            if (func_80083288(i, pModelData->pBounds, refX, refZ, &groundY, &normal) != 0) {
                pOther->flags &= ~0xC00000;
                continue;
            }
            if (g_FieldSystemMode == 0) {
                func_800379C8(D_8006FC48, i);
            }
            pOther->flags |= 0x100;
            otherY = groundY + pOther->height;
            if (pActor->canInteract == i) {
                pActor->curTriNormal.vx = normal.vx;
                pActor->curTriNormal.vy = normal.vy;
                pActor->curTriNormal.vz = normal.vz;
                pOther->flags |= 0x4000;
            }
        } else {
            if (otherFlags & 0x2000) {
                if (FieldCheckPointInExtentZone(refX, refZ, (FieldExtentZone*)pOther, 0) != 0) {
                    pOther->flags &= ~0xC00000;
                    continue;
                }
            } else {
                pScratch->position.vx =
                    CONV_TO_GTE(pOther->position.vx + pOther->moveModified.vx) - refX;
                pScratch->position.vz =
                    CONV_TO_GTE(pOther->position.vz + pOther->moveModified.vz) - refZ;
                pScratch->position.vy = pActor->solidRange + pOther->solidRange;
                Square0(&pScratch->position, &pScratch->squared);
                if (pScratch->squared.vx + pScratch->squared.vz >= pScratch->squared.vy) {
                    pOther->flags &= ~0xC00000;
                    continue;
                }
            }
            if (pActor->curWalkmeshTriMaterial & 0x400000) {
                if (g_FieldSystemMode == 0) {
                    func_800379C8(D_8006FC58);
                }
                continue;
            }
            if ((otherFlags | scriptFlags) & 0x80) {
                continue;
            }
            if (g_FieldPartyMoveInProgress) {
                continue;
            }
            otherY = (s16)(pOther->position.vy >> 16);
            groundY = otherY - pOther->height;
        }
        if (pActor->canInteract == i && !(scriptFlags & 0x40800)) {
            goto touch;
        }
        if (otherY < floorY || myY < groundY) {
            goto clampFloor;
        }
        if (!(myY < groundY + 0x10 || (pOther->flags & 0x800000))) {
            goto hitBlock;
        }
    touch:
        nearest = groundY;
        pOther->flags |= 0x800000;
        pActor->move.vx = pOther->moveModified.vx;
        pActor->move.vy = pOther->moveModified.vy;
        pActor->move.vz = pOther->moveModified.vz;
        hitCount = 2;
        if (!(scriptFlags & 0x40800)) {
            pActor->canInteract = i;
            contact = 1;
        }
        goto next;
    hitBlock:
        if ((otherFlags & 0x10) == 0) {
            if (pOther->hitTimer < 48) {
                pOther->hitTimer += 2;
            }
            if (pOther->hitTimer >= 33) {
                pOther->move.vx += pActor->moveModified.vx / 4;
                pOther->move.vz += pActor->moveModified.vz / 4;
                pActor->moveModified.vx = 0;
                pActor->moveModified.vy = 0;
                pActor->moveModified.vz = 0;
                pActor->move.vx = pActor->moveModified.vx / 4;
                pActor->move.vy = 0;
                pActor->move.vz = pActor->moveModified.vz / 4;
                goto next;
            }
        }
        pOther->move.vx = 0;
        pOther->move.vy = 0;
        pOther->move.vz = 0;
        pOther->moveModified.vx = 0;
        pOther->moveModified.vy = 0;
        pOther->moveModified.vz = 0;
        pActor->moveModified.vx = 0;
        pActor->moveModified.vy = 0;
        pActor->moveModified.vz = 0;
        pActor->move.vx = 0;
        pActor->move.vy = 0;
        pActor->move.vz = 0;
        goto next;
    clampFloor:
        pOther->flags &= ~0x100;
        if (myY < groundY) {
            pOther->flags |= 0x800000;
            if (groundY < nearest) {
                nearest = groundY;
            }
        } else {
            pOther->flags &= ~0x800000;
        }
        goto next;
    next:
        pOther->flags |= 0x400000;
    }

    if (g_FieldWalkOverrideActive != 0) {
        nearest = g_FieldWalkOverrideY;
        contact = 0;
        hitCount++;
    }
    if (contact == 0) {
        pActor->canInteract = ACTOR_ID_INVALID;
    } else {
        g_FieldActors[pActor->canInteract].pActorData->flags |= 0x8000;
        if (savedCanInteract == ACTOR_ID_INVALID) {
            if (!(pActor->flags134 & FIELD_ACTOR_HAS_TARGET_TRACK)) {
                pActor->pTargetTrack = HeapAlloc(sizeof(FieldActorTargetTrack), 0);
                pActor->flags134 |= FIELD_ACTOR_HAS_TARGET_TRACK;
            }
            ((FieldActorTargetTrack*)pActor->pTargetTrack)->rotationX =
                g_FieldActors[pActor->canInteract].rotation.x;
            ((FieldActorTargetTrack*)pActor->pTargetTrack)->rotationY =
                g_FieldActors[pActor->canInteract].rotation.y;
            ((FieldActorTargetTrack*)pActor->pTargetTrack)->rotationZ =
                g_FieldActors[pActor->canInteract].rotation.z;
            ((FieldActorTargetTrack*)pActor->pTargetTrack)->distance =
                FieldGetActorDistance2D(actorIndex, pActor->canInteract);
        }
    }
    if (!(pActor->scriptFlags.flags & 0x10000) && !(pActor->flags & 0x200000)) {
        func_80084A40(actorIndex, nearest, pFieldActor, pActor, hitCount);
    }
    pSprite = g_FieldActors[actorIndex].pSpriteData;
    if (*(u_short*)&((SpriteDataI3*)pSprite->field_0x7C)->field_0xC == 1) {
        ControllerResetState();
        pActor->scriptFlags.flags &= ~0x800;
    }
    FieldFreeScratchpad(sizeof(FieldSquareScratch));
}



extern s32 g_FieldActorUpdateComplete;

/* 96.01% (276 bytes / 69 insns = retail's exactly). Re-measured LIVE in round 461,
   so the number is not a stale object. Every check matches; the residual is three
   spots in the tail:
   1. retail has a `nop` in the `beqz flags&2` delay slot where reorg steals this
      body's `move a1,a0` (the `new_var = pActor;` copy - that copy is the lever:
      91.16 -> 96.01; the same assignment at the top of the function 87.25/284,
      dropped 91.16).
   2. retail keeps `addiu v0,zero,-1` as a separate block (.L80084A34, reached by
      the `beq v1,v0` whose delay slot is a `nop`) where every body here threads
      `li v0,-1` into that delay slot.
   3. retail threads `move v0,zero` into the `beqz flags&4` delay slot where this
      body keeps a zero block.
   Round 461 re-measured the inverted tail with the new_var copy in place
   (`if (!(pActor->flags & 4)) return 0; return -(pActor->walkmeshId == 2);`):
   90.07 / 268 / 67 - it HAS retail's `move v0,zero` slot and no zero block, and is
   one instruction short (no out-of-line -1 block), so it cannot link.
   Round 448: else-return-0 91.16/276/69, a nested `if` for the flags&2 test
   compiles byte-identically to `&&`, and `s32 result = 0;` before the flags&4 test
   puts the second flags load in retail's $v1 but allocates result to $a1
   (86.74/280/70). Lever c-there-source-ordering-lever applies: there is no source
   ordering lever for delay-slot fill, so the -1 block (a reorg fill decision) is
   not reachable from source. Permuter run from 91.16 found the new_var copy
   (base 461 -> 407). */
// Best 96.01% (276 bytes / 69 insns = retail's exactly), re-measured LIVE in round
// 462 from this body, and a full permuter run from it (1588 iterations) found
// NOTHING (base 407, best 407), so the residual is not a source-order tie. The
// three differences are all delay-slot/block placement in the tail:
// 1. retail has `nop` in the `beqz flags&2` delay slot where this body's
//    `new_var = pActor` copy gives `move a1,a0` (that copy is the lever that got
//    the score here: 91.16 -> 96.01; the same assignment at the top of the
//    function is 87.25/284/70, dropping it is 91.16).
// 2. retail keeps `addiu v0,zero,-1` as its own block (.L80084A34, reached by the
//    `beq v1,v0` whose delay slot is a `nop`) where this body threads `li v0,-1`
//    into that delay slot.
// 3. retail threads `move v0,zero` into the `beqz flags&4` delay slot where this
//    body keeps the zero in an out-of-line block - i.e. the two returns swapped
//    which one is out of line.
// Round 461 measured the inverted tail (`if (!(pActor->flags & 4)) return 0;
// return -(pActor->walkmeshId == 2);`) with the new_var copy: 90.07 / 268 / 67, so
// it has retail's `move v0,zero` slot and no zero block but loses the out-of-line
// -1 block and is one instruction short. Round 448: else-return-0 91.16/276/69, a
// nested `if` for the flags&2 test compiles byte-identically to `&&`, and
// `s32 result = 0;` before the flags&4 test puts the second flags load in retail's
// $v1 but allocates result to $a1 (86.74/280/70). There is no source ordering lever
// for reorg's delay-slot fill, so this park stays at 96.01%.
// R562: re-measured LIVE from this body under Default, 96.01% / 276 bytes / 69 insns
// (retail's exact size and insn count), unchanged since R462. No retry of the R448/R461
// shapes: the residual is a reorg block-order tie (retail's out-of-line -1 block sits
// after the j where ours is the branch's next block and gets stolen into the slot), and
// the 1588-iteration permuter run from this body found nothing.
// R612 re-measured the honest body (no new_var, else-return-0) LIVE at 91.16% / 276 bytes / 69
// insns: its beqz flags&2 slot IS retail's nop, but cc1 then hoists li v0,1 ABOVE the lh
// (retail: lh / li / beq / nop) and the tail still gives the zero block after the j. So the a1
// copy is what pins the li/lh order; the park stays at 96.01.
// R641: unparked and re-measured LIVE at 96.01% / 276 bytes / 69 insns (retail's exact size and count), unchanged. lever.py 'delay slot nop block order out-of-line reorg' returns only the join-copy and slot-priority levers, neither of which applies (no callee-saved copy, no call in this body). Decoded the residual instead: retail's THIRTEENTH -1 return (the flags&2 arm's beq) keeps its own block at .L80084A34 with a nop slot, while the other twelve put 'addiu v0,-1' in the branch slot and target the epilogue - so retail's RTL had 13 separate return blocks and reorg reduced 12, where ours reduces all 13 uniformly. That is a reorg/jump2 count question with no source handle (the 12 slot fills proved it is not cross-jumping). No new shape tried beyond that reading; the note below stands.
// R663: re-measured LIVE at 96.01% / 276 bytes / 69 insns (retail's exact size and count),
// unchanged since R462/R562/R612/R641. One new measured negative: reading the flags-and-4
// test through pActor (the alias kept only on the flags-and-2 test) = 91.16 / 276 / 69,
// i.e. byte-identical in score to dropping the alias entirely, so the alias also buys
// retail's $a0-vs-$a1 second flags load and not just the lh/li order. Restating the
// residual as a symmetry: both bodies are 69 insns because retail slot-fills the ZERO
// return (beqz plus move v0,zero) and leaves its 13th -1 block out of line at .L80084A34,
// while this body slot-fills the 13th -1 (beq plus li v0,-1) and leaves the zero block out
// of line - one reorg block-placement swap with no size cost and no source handle.
// PARKED R689 96.01% (276 bytes / 69 insns = retail's exact size and count), re-measured LIVE after unpark: unchanged since R462. New measurements this round, both negative: the flags&2 arm as one combined condition 'if ((new_var->flags & 2) && pActor->walkmeshId == 1) return -1;' is byte-identical (96.01/276/69) - so the nested if is not what pins the block order - and the tail as a single 'return (new_var->flags & 4) ? -(pActor->walkmeshId == 2) : 0;' is likewise byte-identical. Preset screen on this body (each a whole-unit compile, matched neighbours unaffected): cdk 91.88, 2.6.0 94.28, -O3 96.01, so Default stands. Residual restated from the live diff: both bodies are 69 insns and differ ONLY in which one-instruction return block is placed out of line - retail keeps the flags&2 arm's 'addiu v0,-1' at .L80084A34 after the j and folds the 'move v0,zero' of the flags&4 miss into that beqz's delay slot, while this body puts 'li v0,-1' in the beq slot and leaves 'move v0,zero' as the last block. One reorg block-placement swap, no size cost, no source handle found (lever.py 'delay slot nop block order out-of-line reorg return' returns only the cse/offset classes).
// PARKED R732 96.01% (276 bytes / 69 insns = retail's exact size and count), re-measured LIVE after unpark: unchanged since R462. The live diff decoded exactly: our body's beqz-of-flags-and-2 delay slot holds the new_var copy ('move a1,a0', retail has 'nop' there) and the flags-and-2 arm's -1 block is delay-slot-filled into its own beq ('li v0,-1') leaving 'move v0,zero' as the last block, while retail leaves the -1 block out of line at .L80084A34 and puts the flags-and-4 miss's 'move v0,zero' in that beqz's slot. Everything else, including 'lh v1,16 / li v0,1 / beq' and the xori/sltiu/negu tail, is instruction-identical. THREE new negatives this round, all measured live: (a) nested tail 'if (flags&4) { if (walkmeshId != 2) return 0; return -1; } return 0;' is BYTE-IDENTICAL to the park (96.01/276/69) - jump2 merges the two return-0 sites the same way; (b) the same tail without the else is likewise byte-identical; (c) the early-return tail 'if (!(flags&4)) return 0; if (walkmeshId == 2) return -1; return 0;' is 94.93/268/67 (two insns short) and moving the new_var assignment one test earlier (before the flags-and-1 test) is 94.20/276/69 with 20 differing lines. So the residual is one reorg/slot-fill choice between two one-instruction return blocks at equal size, with no source handle found in seven rounds; do not reopen without a new lever.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/field/nonmatchings/main/misc8", func_8008492C);
#else
int func_8008492C(ActorData* pActor) {
    ActorData* new_var;

    if (pActor->curWalkmeshTriMaterial & 0x420000) {
        return -1;
    }
    if (g_FieldWalkOverrideActive != 0) {
        return -1;
    }
    if (pActor->moveModified.vx != 0) {
        return -1;
    }
    if (pActor->moveModified.vy != 0) {
        return -1;
    }
    if (pActor->moveModified.vz != 0) {
        return -1;
    }
    if (g_FieldActorUpdateComplete != 1) {
        return -1;
    }
    if (pActor->canInteract != 0xFF) {
        return -1;
    }
    if (pActor->scriptFlags.flags & 0x401800) {
        return -1;
    }
    if (pActor->flags & 1 && pActor->walkmeshId == 0) {
        return -1;
    }
    new_var = pActor;
    if (new_var->flags & 2) {
        if (pActor->walkmeshId == 1) {
            return -1;
        }
    }
    if (new_var->flags & 4) {
        return -(pActor->walkmeshId == 2);
    }
    return 0;
}
#endif















extern s32 g_FieldWalkOverrideActive;
extern u8 g_FieldPlayerWalkForced;
extern u16 g_FieldButtonPollMask;
extern void func_800379C8(char* pFormat, ...);
extern s32 func_8008492C(ActorData* pActor);
extern s32 func_8007D3D4(ActorData* pActor, s32 nSetIndex, s32* pY, VECTOR* pNormal, s16* pTriIndex,
                         s32* pYMax);
extern void func_80081C54(int actorIndex);
extern const char D_8006FC60[]; // "ERROR ID1 ACT=%d\n"
extern const char D_8006FC74[]; // "ERROR ID0 ACT=%d\n"

/* PARKED R528 86.05%, 2592 bytes against retail's 2700 (648 insns against 676),
   measured live this round. R528 added ONE thing to the R497 body: the third
   loop's posY is read once into an s16 local before the loop (retail has
   'lh a2,0x26(s1)' in that preheader); the loop body then uses it twice.
   That is 85.77 -> 86.05 and +1 insn / +8 bytes, kept because it is also the
   realistic spelling. Measured and rejected this round: the same hoist with an
   s32 local (85.95 / 646 - cc1 drops the local again), and reading posY as
   '*(s16*)((u8*)&position + 6)' (identical output to the array form). Retail's
   single 'lh' cannot be had: any assignment to a local turns it into
   'lhu' + 'sll 16' + 'sra 16', 2 instructions more, which is residual 5 below.
   R497 SOLVED the local-layout problem every earlier round left open, and the
   frame is now retail's exactly: .frame $sp,256 vars=192 args=24, saves at
   0xD8-0xFC, arg4 read at 0x110(sp). Two changes did it, both measured:
   (1) the three saved position words must be one array (s32 savedPos[3]);
       three separate s32 locals each take an 8-byte slot here (0x98/0xA0/0xA8),
       which pushed the frame to 0x108 and scored 84.61.
   (2) the declaration order is retail's bottom-up order, i.e. first declared =
       LOWEST offset: setHeights[4] 0x18, setRanges[4] 0x28, setTris[4] 0x38,
       setIndices[4] (s16) 0x48, normals[4] (VECTOR) 0x50-0x8F, savedPos[3]
       0x90/0x94/0x98, savedTriIds[4] (s16) 0xA0 (reached as 0x88(sp+0x18)).
       Any other order gives 78-84% and shifts every array base.
   It also fixed a semantic error an earlier round left in: the finishWalk body
   uses pSprite->step.y (0x10), NOT moveSpeed (0x18) - retail's three uses at
   0x853D8/0x853F8/0x85420 are all 0x10(s5).
   REMAINING, in size order (all measured this round):
   (1) 22 instructions: retail keeps TWO copies of the tail (pSprite->position
       x/y/z, transformMatrix.t[1], jal func_80081C54, return 0) - one in the
       restore path at 0x85344, one in the finishWalk path at 0x85444. Our two
       copies are textually identical, so cc1 redirects the restore path into the
       finishWalk copy ('j <+0x990>' straight out of the 'if (step.y < 0)' block)
       and 22 instructions vanish. Retail's copies differ only in registers
       (restore: sll v0,s6,1; finishWalk: move a0,s6 hoisted, sll v0,a0,1), so
       the original source must have spelled the two blocks differently; the
       difference was not found (tried: order of the step.y block, position
       writes before/after, savedPos vs pActor fields).
   (2) the g_FieldPlayerWalkForced guard: retail is 'bne v1,v0,skip / nop / j ret / li v0,-1'
       (branch over an unconditional jump to the -1 return); ours is
       'beq v1,v0,ret / li v0,-1'. 2 instructions.
   (3) the two debug-goto paths share one jal (a0 = D_8006FC60 or
       D_8006FC74), which both compiles do; but retail then runs the
       g_PlayerActorIndex mask store and 'position.vy += step.y' BEFORE the
       finishWalk label, while ours runs them inside finishWalk.
   (4) third loop (CLOSED in R528, see the R528 header): the hoist is now
       there; what remains is that retail's preheader is one 'lh a2,0x26(s1)'
       where any assignment to a local costs 'lhu' + 'sll 16' + 'sra 16'
       (residual 5).
   (5) allocator tie: retail puts actorIndex/y/pActor/pSprite in s6/s7/s1/s5,
       ours in s6/s7/s2/s5; that tie drives most of the remaining offset hunks.
   R528 note on (1), now measured: the two copies ARE instruction-identical
   (positions x/y/z from pActor+s1 to pSprite+s5, then the 92*index chain for
   transformMatrix.t[1]), so cc1 would have to keep two rtx-identical suffixes -
   it does not, and the first copy is deleted, which is the whole 22-instruction
   gap. Retail's two copies differ only in POST-RELOAD register choice (restore
   uses s6 in the sll chain and puts 'addu a0,s6' in the j slot; finishWalk
   copies a0 early and chains on it), so the difference is not source-visible
   from the instruction list and no spelling of two identical blocks survives.
   The one neighbourhood fact that is real: retail's restore copy falls out of
   the 'if (step.y < 0)' block into its own positions while its finishWalk copy
   is entered by a jump - but every block order tried here re-merges.
   Preset was screened in R432 (whole unit --all): Default is right (every other
   C function 100.00); gcc-2.6.0 93.29 and seven matched functions drop,
   2.7.2-cdk 93.99, -O3 90.1. No preset lead. (The '98.13' figures elsewhere in
   this unit belong to func_8008110C, not to this function.)
   NOTE for the next agent: the extern for this function must be 's32', not
   'void' - a void extern plus an s32 definition is a conflicting-type error and
   cc1 exits 33 with no score (that is what "not rebuilt" looks like). */
/* PARKED R569 88.91% (2600 bytes / 650 insns against retail 2700 / 676). R569
   closed four residuals of the R528 body, all measured, and fixed one semantic
   error in it:
   (1) THE GUARD WAS INVERTED. Retail BRANCHES TO THE RETURN -1 BLOCK WHEN
       pActor->scriptFlags.flags & 0x10000 IS SET (bnez v0 at 0x80084AE4 to
       .L80084B3C, which is j .L8008549C plus addiu v0,zero,-1). R528 had
       'if (!(flags & 0x10000)) { ... return -1; }', i.e. the opposite. Written
       as a separate early 'if (flags & 0x10000) return -1;' the region becomes
       instruction-for-instruction retail's - this was R528 residual (2), which
       was really this inversion. 86.05 -> 86.21, 648 -> 650 insns.
   (2) THE TRIPLE SWAP IS A TWO-TEMP SWAP THAT STORES [k+1] FIRST. Retail loads
       setHeights[k] then [k+1], and in the swap block stores the OLD [k] to
       [k+1] before the OLD [k+1] to [k], with the next array's [k] loaded in
       between. 'tmp = a[k]; a[k] = a[k+1]; a[k+1] = tmp;' stores the other way
       round; 'tmp = a[k]; tmp2 = a[k+1]; a[k+1] = tmp; a[k] = tmp2;' is exactly
       retail for all three arrays. 86.21 -> 87.04.
   (3) THE finishWalk PROLOGUE BELONGS AT THE DEBUG-GOTO JOIN, NOT AT THE LABEL.
       Retail puts 'if (actorIndex == g_PlayerActorIndex) g_FieldButtonPollMask
       = 0xFFF;' and 'pActor->position.vy += pSprite->step.y;' at
       0x80084F0C-0x80084F38, i.e. after the single shared func_800379C8 call
       that both debug branches jump to (they select a0 = D_8006FC60 or
       D_8006FC74 and share one jal), and that block ends with j .L80085398.
       Spelling those two statements in BOTH debug branches before the goto
       reproduces it; the finishWalk label then starts at the savedPos restore.
       87.04 -> 88.46.
   (4) position.vx/vz += moveModified.vx/vz: retail loads all four words, then
       does both addus, then both stores. Reading the two addends into locals
       first (tmp = pActor->moveModified.vx; tmp2 = ...vz; then +=) reproduces
       it; the inline form interleaves load/add/store per statement.
       88.46 -> 88.91.
   REMAINING (26 insns, and 23 of them are ONE block): retail keeps TWO copies
   of the last 10-instruction tail (pSprite->position x/y/z, the 92*actorIndex
   chain, the transformMatrix t[1] store): the restore copy at
   0x80084B08-0x80084B50 with the chain on s6, 'lh a0,0x26(s1)' and
   'j .L80085454' with 'move a0,s6' in the delay slot, and the finishWalk copy
   at 0x80084C08-0x80084C50 with 'move a0,s6' hoisted to 0x80084C24, the chain
   on a0, 'lh a1,0x26(s1)' and a fall-through into the shared jal. The two are
   rtx-identical EXCEPT in register assignment, which is what stops gcc from
   cross-jumping them; ours has one merged copy (retail's finishWalk shape), so
   the restore path jumps into it and its 23 instructions vanish. Reproducing
   it needs a0 in one copy and s6 in the other, which is a regalloc side effect
   of a0 already holding actorIndex for the jal in the finishWalk path; no
   source spelling tried (block order, savedPos vs fields, posY vs a reload,
   both statements in each branch, permuter) produces it.
   Smaller residuals: the prologue 'addu s1,a3' sits in the delay slot of the
   g_PlayerActorIndex compare in retail while ours copies pActor earlier and
   lands it in s2 (a 1-instruction, whole-file register tie); the second loop's
   'addiu'/'lh' order; one 'move' before the third loop; the posY preheader,
   which retail reads with a single 'lh' where any assignment to a local costs
   'lhu' + 'sll 16' + 'sra 16'; and g_FieldWalkmeshTriangles, which retail
   reaches as 'lw v1,-0x30(v1)' off the g_FieldWalkmeshTriCount base while ours
   re-forms the address through $at.
   Preset screened in R432 (whole unit): Default is right (every other C
   function 100.00); gcc-2.6.0 93.29, 2.7.2-cdk 93.99, -O3 90.1.
   NOTE for the next agent: the extern for this function must be s32, not void
   - a void extern plus an s32 definition is a conflicting-type error and cc1
   exits 33 with no score (that is what "not rebuilt" looks like). */
// PARKED R570 91.69% (2676 bytes / 669 insns against retail 2700 / 676). Two mechanisms closed this round, both measured:
// (1) 88.91 -> 90.95: retail keeps TWO copies of the last ->16-instruction tail (pSprite->position x/y/z, the 92*actorIndex chain, the transformMatrix.t[1] store): the restorePosition copy at 0x80085344 (chain on s6, j .L80085490 with move a0,s6 in the slot) and the finishWalk copy at 0x80085444 (falls through, chain on a0, lh a1). The R569 body had ONE, because gcc cross-jumped them. BREAK THE CROSS-JUMP BY MAKING THE RESTORE COPY'S LAST STORE GO THROUGH A POINTER LOCAL ('FieldActor* pRestoreActor = &g_FieldActors[actorIndex]; pRestoreActor->transformMatrix.t[1] = ...;') while finishWalk keeps the plain subscript; that alone splits the block and the second copy reappears. Statements, position stores and call unchanged.
// (2) 90.95 -> 91.69: the two 4-iteration loops (savedTriIds copy, setTris/setHeights/setRanges init) must NOT share 'i' with the g_FieldWalkmeshTriCount-1 loop. Retail's tri-loop counter is s4 and its 4-iteration counters are s0 (the same register its later walkmesh loops use); with one shared 'i' the two 4-loops took s1 and pushed pActor to s2, which rotated the ENTIRE function. Counting the 4-loops with 'k' freed s1 for pActor (retail's home, 'move s1,a3') and took differing lines from 561 to 373.
// REMAINING (7 insns), in diff order:
// (a) TRI-LOOP THREE-WAY ROTATION: ours i=/s2, setIndices base=/s4, setRanges base=/s3; retail i=/s4, setIndices=/s3, setRanges=/s2 (setHeights=/s0 in BOTH). A pure cycle among three adjacent callee-saved allocnos (all live across the func_8007D3D4 call), so per lever a-three-way-rotation-is-closed this is a quotient question, not a spelling one - the bases are 2-ref loop-invariants outranking a loop counter in retail, which a body emitting these instructions cannot reproduce.
// (b) our prologue copies pActor at the top ('sw/move s1,a3' as insns 5-6) where retail puts 'move s1,a3' in the beqz/bne delay slot at 0x80084AB4 - 0 net bytes.
// (c) the 'if (i > 0) {}' / 'for (k < count-1)' pair: we test the same count-1 value twice and emit a second 'blez', retail reloads g_FieldWalkmeshTriCount between them (0x80084DA4) - +1 insn for us.
// (d) setTris[k-1] path: retail writes 'addiu s0,s0,-1; sll; addu; lw 56(v0)' (4), we write 'sll; addu; lw 52(v0)' (3) - retail keeps the decremented k.
// (e) caller-saved naming only, no size: the bubble-sort swap body (retail loads heights[k] then [k+1] into a0/a1 and uses a2/a3 for the ranges/tris bivs; ours loads [k+1] first and uses a3/t0), the walkmesh search loops' a0/a1 pair, and 'andi v0,v0,0x7' vs 'andi v1,v1,0x7' at the material test.
// Preset: unchanged from R432/R553 - Default is the unit's preset (every other C function 100.00); this function alone gcc-2.6.0 93.29, 2.7.2-cdk 93.99, -O3 90.1, and 2.6.0 drops seven already-matched unit functions, so no unit switch. Do not re-park without un-parking first (this body measured 91.69 live in R570, 91.84 in R571).
// PARKED R571 91.84% (2680 bytes / 670 insns against retail 2700 / 676), was 91.69. (d) CLOSED: the setTris[k-1] path - writing 'k--; pActor->walkmeshId = setTris[k];' (not 'setTris[k - 1]') makes retail's 'addiu s0,s0,-1; sll; addu; lw 0x38' reappear instead of our folded 'sll; addu; lw 52' (91.69 -> 91.84, differing lines 373 -> 350). k is dead there (both later loops reassign it). Measured dead this round: the ids-copy loop bound as a narrow s16 local ('posY = g_FieldWalkmeshTriCount - 1; for (k = 0; k < posY; k++)') = 91.72 / 673 - it forces 'sll 16 / sra 16' and does NOT remove the duplicate blez; the duplicate blez survives every spelling because cc1 fills the 'bne i,count-1' slot with a COPY of the following 'blez i', and the bound is cprop'd to i so the in-loop 'lh g_FieldWalkmeshTriCount' retail has cannot be spelled. Remaining residuals (a)-(c),(e) of the R570 note are unchanged: the tri-loop three-way rotation (ours i=s2 bases s4/s3 vs retail i=s4 bases s3/s2 - both compiles make i the highest-priority allocno and they disagree on the register scan direction, so no source change moves it), the prologue 'move s1,a3' slot, and the duplicate blez.
// PARKED R666 92.77% (2692 bytes / 673 insns against retail 2700 / 676), was 91.84. (c) CLOSED for the copy loop by a POINTER LOCAL TO THE COUNT: retail's .L80084D54 reloads 'lh v0,0(a1)' every iteration off an address it materialised once ('lui a1,%hi / addiu a1,%hi' at .L80084D28), which a direct 'g_FieldWalkmeshTriCount' spelling never produces - gcc hoists the plain MEM out of the loop and compares against a register. Naming the address ('s16* pTriCount;' declared in the declaration block, 'pTriCount = &g_FieldWalkmeshTriCount;' immediately before the 'if (i == count-1)' test, and reading the test and the copy loop's bound as '*pTriCount - 1') makes cc1 keep the address in a register and RELOAD the value in the latch: the copy loop is now instruction-for-instruction retail's ('lh $2,0($5) / #nop / addu -1 / slt / bnez / addu $3,$3,2'). Probe that proved the mechanism (cc1_probe on a standalone replica, 91.84 -> 92.77 in place): the same loop with the global spelled directly hoists, with a pointer local it reloads. NOT volatile - a volatile spelling emits '#.set volatile' plus a sll16/sra16 pair, retail has neither. Measured worse: the pointer as a declaration-with-initialiser at the top of the declaration block, because the address then stays live across the whole body: 91.61% / 2712 / 678.
// R630 note (kept for the decoded mechanism and the measurements it records):
// R630 re-measured live, unchanged at 91.84% (2680 bytes / 670 insns vs retail 2700 / 676, 350 differing lines). No new shape tried; residual (c) decoded from the retail .s instead, and residual (1) re-verified as still closed:
// (c) DECODED, and it is not the cprop artifact the R570 note assumed. At 0x80084D28 retail takes the ADDRESS of g_FieldWalkmeshTriCount ('lui a1,%hi' + 'addiu a1,a1,%lo' = the la form, two insns more than a direct 'lh %lo(sym)'), tests 'lh v0,0(a1)' / 'addiu v0,v0,-1' / 'bne s4,v0' (i != count-1) through it, and then the copy loop at 0x80084D54 RELOADS 'lh v0,0(a1)' EVERY ITERATION ('addiu -1; slt v0,s0,v0; bnez') with the address kept in a1 across the loop. So retail's loop bound really is the global expression evaluated per iteration: the loop body stores 'sh v0,0x8(v1)' into pActor, which is what pins the load. Our body hoists a single 'lh' above the loop and compares against a register copy of count-1 (the 0x80084DA4 site: retail 'lui v0; lh v0; addiu -1; blez; move s0,zero; addu a2,v0,zero' then 'slt v0,s0,a2' in the latch), i.e. our compile treats the bound as invariant DESPITE that store. So the knob is the store inside the loop's linear range (the reverse of lever a-an-inverted-fail-path-puts-the-store-block-inside-the-loop-and-stops-the-hoist, which needed the store inside to STOP a hoist): the store that matters is 'pActor->walkmeshTriIds[k] = ...', and it only blocks the hoist if it is written there rather than through a pointer local hoisted out of the loop.
// (c2) 0x80084DC4 search loop, 2 of the 6 missing insns: retail copies the array pointer into v1 each iteration ('addu v1,a1,zero' at the head, latch 'addiu a1,v1,4') and compares against a SEPARATE copy of count-1 ('addu a2,v0,zero' before the loop, 'slt v0,s0,a2'); ours walks a1 directly and compares against the count-1 register itself.
// (1) still closed, do not redo it: our object DOES carry both copies of the last 16-insn tail. Restore copy computes its own '92*actorIndex' chain and its own 'lui/lw g_FieldActors' and jumps to the jal with 'addu a0,s6,zero' in the slot; finishWalk copy falls through to it. What is left in the tail is only load placement (retail forms the chain first and loads g_FieldActors after it, ours hoists the 'lui/lw' to the top of the block) plus retail computing the finishWalk chain on a0 after an early 'addu a0,s6,zero' in the third 'lw' delay slot.
// R571 note kept below for the mechanisms it closed. No permuter run: the body is below 99%.
// R686 92.88% (2684 bytes / 671 insns against retail 2700 / 676), was 92.77 - two mechanisms:
// (1) 92.77 -> 92.80 BUBBLE-SORT COUNTER IDENTITY: retail's OUTER 0..1 counter is the function-wide 'k' allocno (s0, the register the 4-iteration loops before it use) and its INNER counter is a short-lived fresh local (t0). This body had them the other way round (outer 'j', inner 'k'), so the fresh variable took s0 and the whole-file 'k' landed in t1 AFTER the pointers. Writing the outer loop on 'k' and the inner loop (and its indices) on 'j' gives retail's 'addiu s0,s0,1 / slti / bnez' outer latch. Semantics-free: both loops run 0..1 and only the inner index is used.
// (2) 92.80 -> 92.88 REDUNDANT GUARD: 'if (i > 0) { for (k = 0; k < *pTriCount - 1; k++) ... }' becomes a SECOND identical 'blez s4' because cc1 cprops the loop bound to i. Retail has ONE 'blez s4' with 'move s0,zero' in its slot and is entered directly, and the guard is dead: in that block i == *pTriCount - 1, so i == 0 implies the loop bound is 0. Deleting the guard is -2 insns and retail's block exactly.
// REMAINING, in diff order:
// (a) bubble sort: one caller-saved step. Retail inner counter=t0, heights base=t1, setTris base+1=t2->a3, setRanges base+1=t3->a2, nStep=t4; ours inner=t1, t0/a3/t3 for the same values. Also retail keeps setRanges/setTris as separate +1 bivs walking per iteration where ours reads them as 0x10/0x20 displacements off the heights biv.
// (b) g_FieldWalkmeshTriCount at 0x80084D28: retail forms the ADDRESS once ('lui a1,%hi' + 'addiu a1' + 'lh v0,0(a1)' + nop) and tests/reloads through it; our compile folds the test's read to the direct symbol load ('lui v0,%hi' + 'lh v0,%lo') and forms the address only for the copy loop, +1 insn at that site. (The pointer local pTriCount is what keeps the loop reloading; spelled without it, cc1 hoists.)
// (c) the positionY value lands in v1 (retail a0) in the 'position[3] < nStep || flags & 0x1800' test, which is what forces our extra 'move a2,v1' at the first walkmesh search loop's head; nStep lands in t3 against retail's t4.
// (d) prologue: our 'move s1,a3' is at entry, retail's is in the 'bne s6,a1' delay slot at 0x80084AB4 (0 net bytes).
// Preset unchanged (screened R432/R553, re-checked: Default is the unit's; this function alone 2.6.0 93.29, cdk 93.99, -O3 90.1, and 2.6.0 drops seven matched unit functions). No permuter run: below 99%. Residuals (1)/(d) of the R570/R630 notes stay closed - do not redo them.
// R695 re-measured live: 92.88% (2684 bytes / 671 insns vs retail 2700 / 676, 333 differing lines, was 335). One REAL fix landed: the finishWalk copy's mask was ~0x40001000, retail is 0xFFBFEFFF = ~0x401000 (same mask as the other copy at the top of the function); that line now matches. Remaining residual is NOT missing code - an opcode census of the two objects shows ours spends +2 insns on the posY load (retail lh a2,0x38(s1); ours lhu + sll + sra) and +2 lui on g_FieldWalkmesh* addresses, and is 7 nops short (retail pads load-delay slots we fill), which is where the whole -5 comes from. Residuals unchanged from R686: (a) bubble-sort caller-saved registers, (b) the g_FieldWalkmeshTriCount la-form at 0x80084D28/0x8008..., (d) prologue move s1,a3 placement. No permuter run: below 99%. Preset screened R432/R553, this function alone 2.6.0 93.29, cdk 93.99.
// PARKED R721 92.88% (2684 bytes / 671 insns vs retail 2700 / 676, 333 differing lines) - unchanged after unpark+re-measure, so the R695 note is accurate.
// NEW THIS ROUND, and it corrects a claim three older notes repeat: the posY preheader is NOT unreachable-with-a-local. Declaring 'posY' as 's32' (not 's16') makes cc1 emit retail's single 'lh $7,0x26($17)' instead of 'lhu + sll 16 + sra 16', i.e. -2 insns exactly as R695 predicted, 671 -> 669. It scores 92.78 / 2676 though, LOWER than 92.88 / 2684: the byte deficit against retail grows from -16 to -24 because the two removed insns were improving the alignment elsewhere, and the remaining gap is nop counts, not code. The s16 form is parked because it measures higher; if a later agent closes the nop gap (retail pads 7 load-delay slots this compile fills) the s32 form is the honest spelling and should be re-tested with it.
// So the old 'any assignment to a local costs lhu+sll+sra' line is only true for an s16 destination: the 16-bit local is loaded in HImode (lhu) and sign-extended at each use; an s32 destination lets the extendhisi2 pattern become 'lh'. Measured, one run each.
// Residuals otherwise unchanged from R686/R695: (a) bubble-sort caller-saved registers; (b) the g_FieldWalkmeshTriCount la-form; (d) prologue 'move s1,a3' placement; and the deficit is 7 nops retail has that this compile fills with useful instructions. No permuter run (below 99%). Preset screened R432/R553: Default is the unit's; this function alone 2.6.0 93.29, cdk 93.99, -O3 90.1, -G0 no change.
// PARKED R741 93.21% (2684 bytes / 671 insns against retail 2700 / 676, 329 differing lines), was 92.88 / 333 lines.
// NEW MECHANISM, one edit (cost 2 min, +0.33): THE TAIL'S TWO g_FieldWalkmesh GLOBALS ARE FIELDS OF ONE STRUCT. Retail reaches 'g_FieldWalkmeshTriangles[id]' as 'lw v1,-0x30(v1)' OFF the 'g_FieldWalkmeshTriCount' base it just formed for the loop test (0x800AFB24 = 0x800AFB54 - 0x30), i.e. ONE address materialisation for both, while the bare 'extern FieldWalkmeshTriangle* g_FieldWalkmeshTriangles[]' spelling costs a second 'lui at,%hi(triangles)' + 'addu at,at,v1' at 0x8008521C. Declaring 'typedef struct { u8 unk0[0xC]; FieldWalkmeshTriangle* triTables[4]; u8 unk1C[0x10]; s16 triCount; } FieldWalkmesh' (base 0x800AFB18 = the existing 'g_FieldWalkmesh' symbol; triTables at +0xC, triCount at +0x3C, size 0x3E) and writing 'pWalkmesh = &g_FieldWalkmesh; if (k == pWalkmesh->triCount - 1) { nStep = pWalkmesh->triTables[id][triId].stepHeight * 4; }' deletes the $at chain: differing lines 333 -> 329, same 2684 bytes. STILL SHORT ONE: ours emits the test's count as a DIRECT 'lui v0,%hi(g_FieldWalkmesh)' + 'lh v0,60(v0)' and forms the base only for the indexed table, retail forms the la ONCE and loads 'lh v0,0(a1)' through it - only reachable if the C's base is the ZERO-offset symbol, which would need the count declared before the tables (negative offsets), so not spellable with a sane struct. Parked at the higher number.
// Everything else in the R721 note still stands unchanged: (a) bubble-sort caller-saved registers, (b) the first-site la form, (c) posY s32 = 92.78 / 2676 (lower), (d) prologue 'move s1,a3' slot; deficit is nop counts, not missing code. Preset screened again R432/R553/R721: Default is the unit's; 2.6.0 93.29 and cdk 93.99 for this function alone, both of which break already-matched unit functions. No permuter run: below 99%.
// PARKED R759 93.46% (2688 bytes / 672 insns against retail 2700 / 676, 328 differing lines), was 93.21 / 2684 / 671 / 329.
// CLOSED THIS ROUND, and it was a REAL SEMANTIC BUG in this body, not just a branch shape: the step-height guard at 0x80085224 came out of the park with an inverted test. Retail is 'bgez a1,.L80085248' (nStep >= 0 -> success) then v0 = ((posY - height) < (groundY + nStep)) and 'bnez v0,.L800852C0' (= restorePosition), so the source reads 'if (nStep < 0 && ((posY - height) < (groundY + nStep))) goto restorePosition;'. The park had an extra '!' in front of the second term, i.e. it went to restore on the OPPOSITE condition. Deleting the '!' reproduces retail's bgez/bnez pair exactly and puts retail's 'move s0,zero' (k = 0) in the bnez delay slot where ours had 'move a0,s1': 93.21 -> 93.46, +1 insn, -1 differing line.
// MEASURED AND REJECTED AGAIN: 's32 posY'. With it the register-folded opcode census equals retail's multiset EXACTLY except +2 lui and -8 nop (retail's single 'lh a2,0x38(s1)' instead of lhu/sll16/sra16, 672 -> 670 insns), but it scores 92.92 / 2680 and produces the same 33 folded hunks. s16 is kept for the higher number; re-test s32 once the nop gap below is understood.
// REMAINING RESIDUAL, decoded this round with a register-folded instruction diff (every $reg replaced by R, branch targets folded): 33 hunks, and the census says ours is retail's instruction multiset plus 2 extra 'lui %hi(g_FieldWalkmesh)' and minus 8 nops. No missing code is left.
//  - the 2 lui: retail reaches 'triTables[id]' as 'lw v1,-0x30(v1)' off the g_FieldWalkmeshTriCount address it had already formed for the loop test, while our FieldWalkmesh struct base (the R741 lever) needs its own 'lui %hi(g_FieldWalkmesh)'. Retail's spelling needs the count at offset 0 of the ADDRESSED object with the tables at a negative offset, which no sane struct reproduces (unchanged from R741).
//  - the 8 nops are instruction PLACEMENT, not missing code: our reorg pulls the 'lui/lw g_FieldActors' pair ~14 instructions early into a load-delay slot where retail leaves 'nop' (retail forms it after the 92*index chain), and the prologue 'move s1,a3' lands at entry instead of in the first 'bne s6,a1' slot (residual d). reorg's choice did not follow any source spelling tried across R570-R759. STOP rule fired: 3 scored runs this round, no new best beyond the polarity fix.
// PRESET re-screened with the corrected body and Default confirmed: gcc-2.6.0 86.99, gcc-2.7.2-cdk 89.80 for this function alone (the older notes' 93.29/93.99 were measured on the inverted body, so they are stale - do not switch this unit).
// Older notes below stay valid for the mechanisms they record: (a) bubble-sort caller-saved rotation, (c) the posY/height register pair, the la-form at 0x80084D28/0x800851C4.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/field/nonmatchings/main/misc8", func_80084A40);
#else
s32 func_80084A40(int actorIndex, int y, FieldActor* pFieldActor, ActorData* pActor, s32 arg4) {
    SpriteData* pSprite;
    s32 setHeights[4];
    s32 setRanges[4];
    s32 setTris[4];
    s16 setIndices[4];
    VECTOR normals[4];
    s32 savedPos[3];
    s16 savedTriIds[4];
    u16 savedWalkmeshId;
    s32 nStep;
    u_int material;
    s32 tmp;
    s32 tmp2;
    s32 i;
    s32 j;
    s32 k;
    s16 posY;
    s16* pTriCount;
    FieldWalkmesh* pWalkmesh;

    pSprite = g_FieldActors[actorIndex].pSpriteData;
    if (actorIndex == g_PlayerActorIndex) {
        g_FieldButtonPollMask = 0xFFFF;
    }
    if (pActor->scriptFlags.flags & 0x1000000) {
        return -1;
    }
    if (pActor->flags & 0x200000) {
        return -1;
    }
    if (pActor->scriptFlags.flags & 0x10000) {
        return -1;
    }
    if (!(actorIndex == g_PlayerActorIndex && g_FieldPlayerWalkForced == 1) && pSprite->step.y == 0 &&
        func_8008492C(pActor) == 0 && pSprite->groundY == ((s16*)&pActor->position)[3]) {
        return -1;
    }
    savedPos[0] = pActor->position.vx;
    savedPos[1] = pActor->position.vy;
    savedPos[2] = pActor->position.vz;
    savedWalkmeshId = pActor->walkmeshId;
    for (k = 0; k < 4; k++) {
        savedTriIds[k] = pActor->walkmeshTriIds[k];
    }
    for (k = 0; k < 4; k++) {
        setTris[k] = k;
        setHeights[k] = 0x7FFFFFFF;
        setRanges[k] = 0x7FFFFFFF;
    }
    for (i = 0; i < g_FieldWalkmeshTriCount - 1; i++) {
        if (func_8007D3D4(pActor, i, &setHeights[i], &normals[i], &setIndices[i], &setRanges[i]) != 0) {
            break;
        }
    }
    if (pActor->flags & 1) {
        setHeights[0] = 0x7FFFFFFF;
        setRanges[0] = 0x7FFFFFFF;
    }
    if (pActor->flags & 2) {
        setHeights[1] = 0x7FFFFFFF;
        setRanges[1] = 0x7FFFFFFF;
    }
    if (pActor->flags & 4) {
        setHeights[2] = 0x7FFFFFFF;
        setRanges[2] = 0x7FFFFFFF;
    }
    nStep = setHeights[pActor->walkmeshId];
    for (k = 0; k < 2; k++) {
        for (j = 0; j < 2; j++) {
            if (setHeights[j + 1] < setHeights[j]) {
                tmp = setHeights[j];
                tmp2 = setHeights[j + 1];
                setHeights[j + 1] = tmp;
                setHeights[j] = tmp2;
                tmp = setRanges[j];
                tmp2 = setRanges[j + 1];
                setRanges[j + 1] = tmp;
                setRanges[j] = tmp2;
                tmp = setTris[j];
                tmp2 = setTris[j + 1];
                setTris[j + 1] = tmp;
                setTris[j] = tmp2;
            }
        }
    }
    pTriCount = &g_FieldWalkmeshTriCount;
    if (i == *pTriCount - 1) {
        for (k = 0; k < *pTriCount - 1; k++) {
            pActor->walkmeshTriIds[k] = setIndices[k];
        }
        if ((((s16*)&pActor->position)[3] < nStep) || (pActor->scriptFlags.flags & 0x1800)) {
            for (k = 0; k < g_FieldWalkmeshTriCount - 1; k++) {
                if (!(setHeights[k] < ((s16*)&pActor->position)[3])) {
                    pActor->walkmeshId = setTris[k];
                    break;
                }
            }
        } else {
            for (k = 0; k < g_FieldWalkmeshTriCount - 1; k++) {
                if (pActor->walkmeshId == setTris[k]) {
                    break;
                }
            }
        }
        if ((FieldActorGetWalkmeshTriMaterial(pActor) & 4) && k != 0 &&
            pActor->walkmeshId <= g_FieldWalkmeshTriCount - 1) {
            k--;
            pActor->walkmeshId = setTris[k];
        }
        material = FieldActorGetWalkmeshTriMaterial(pActor);
        if (((pActor->scriptFlags.flags >> 8) & 7) & (material >> 5)) {
            if (g_FieldSystemMode == 0) {
                func_800379C8(D_8006FC60, actorIndex);
            }
            if (actorIndex == g_PlayerActorIndex) {
                g_FieldButtonPollMask = 0xFFF;
            }
            pActor->position.vy += pSprite->step.y;
            goto finishWalk;
        }
        if (material & 0x800000) {
            if (g_FieldSystemMode == 0) {
                func_800379C8(D_8006FC74, actorIndex);
            }
            if (actorIndex == g_PlayerActorIndex) {
                g_FieldButtonPollMask = 0xFFF;
            }
            pActor->position.vy += pSprite->step.y;
            goto finishWalk;
        }
        tmp = pActor->moveModified.vx;
        tmp2 = pActor->moveModified.vz;
        pActor->position.vx += tmp;
        pActor->position.vz += tmp2;
        for (k = 0; k < g_FieldWalkmeshTriCount - 1; k++) {
            if (pActor->walkmeshId == setTris[k]) {
                pSprite->groundY = setHeights[k];
                break;
            }
        }
        VectorNormal(&normals[pActor->walkmeshId], &pActor->curTriNormal);
    } else {
        pActor->fallSpeed = 0;
    }
    if (g_FieldWalkOverrideActive != 0) {
        if ((u32)arg4 < 2) {
            pSprite->groundY = y;
        }
    } else if (arg4 != 0) {
        if (pSprite->groundY < y + 0xA) {
            pActor->canInteract = 0xFF;
        }
        pSprite->groundY = y;
        pActor->position.vy = y << 16;
    }
    if (pActor->scriptFlags.flags & 0x40000) {
        pActor->position.vy = pActor->scriptYPos << 16;
        pSprite->step.y = 0;
    }
    pActor->position.vy += pSprite->step.y;
    material = FieldActorGetWalkmeshTriMaterial(pActor);
    if (pActor->walkmeshId != (s16)savedWalkmeshId) {
        pActor->scriptFlags.flags &= ~0x4000000;
    }
    if (!(pActor->scriptFlags.flags & 0x4000000) &&
        pSprite->groundY > ((s16*)&pActor->position)[3]) {
        if (pSprite->groundY != ((s16*)&pActor->position)[3]) {
            pSprite->step.y += pSprite->gravity;
        }
        pActor->scriptFlags.flags |= 0x1000;
        pActor->fallSpeed = pSprite->step.y;
    } else {
        if (!(material & 0x420000)) {
            pActor->fallSpeed = 0;
        }
        if (pSprite->step.y > 0) {
            pSprite->step.y = 0;
        }
        pActor->scriptFlags.flags &= ~0x401000;
        pActor->position.vy = pSprite->groundY << 16;
    }
    pActor->scriptFlags.flags &= ~0x4000000;
    posY = ((s16*)&pActor->position)[3];
    for (k = 0; k < g_FieldWalkmeshTriCount - 1; k++) {
        if ((setHeights[k] < posY) && ((posY - pActor->height) < setRanges[k])) {
            if (setHeights[k] != setRanges[k]) {
                break;
            }
        }
    }
    nStep = 0;
    pWalkmesh = &g_FieldWalkmesh;
    if (k == pWalkmesh->triCount - 1) {
        nStep = pWalkmesh->triTables[pActor->walkmeshId]
                    [pActor->walkmeshTriIds[pActor->walkmeshId]]
                        .stepHeight *
                4;
        if ((nStep < 0) &&
            ((((s16*)&pActor->position)[3] - pActor->height) < (pSprite->groundY + nStep))) {
            goto restorePosition;
        }
        pSprite->position.x = pActor->position.vx;
        pSprite->position.y = pActor->position.vy;
        pSprite->position.z = pActor->position.vz;
        g_FieldActors[actorIndex].transformMatrix.t[0] = ((s16*)&pActor->position)[1];
        g_FieldActors[actorIndex].transformMatrix.t[1] = ((s16*)&pActor->position)[3];
        g_FieldActors[actorIndex].transformMatrix.t[2] = ((s16*)&pActor->position)[5];
        pActor->curWalkmeshTriMaterial = FieldActorGetWalkmeshTriMaterial(pActor);
        func_80081C54(actorIndex);
        return 0;
    }
restorePosition:
    pActor->position.vx = savedPos[0];
    pActor->position.vz = savedPos[2];
    pActor->walkmeshId = savedWalkmeshId;
    pActor->fallSpeed = 0;
    for (k = 0; k < 4; k++) {
        pActor->walkmeshTriIds[k] = savedTriIds[k];
    }
    if (pSprite->groundY != ((s16*)&pActor->position)[3]) {
        pSprite->step.y += pSprite->gravity;
    }
    if (pSprite->step.y < 0) {
        pSprite->step.y = 0;
        pActor->position.vy = savedPos[1];
    }
    pSprite->position.x = pActor->position.vx;
    pSprite->position.y = pActor->position.vy;
    pSprite->position.z = pActor->position.vz;
    {
        FieldActor* pRestoreActor = &g_FieldActors[actorIndex];
        pRestoreActor->transformMatrix.t[1] = ((s16*)&pActor->position)[3];
    }
    func_80081C54(actorIndex);
    return 0;

finishWalk:
    pActor->position.vx = savedPos[0];
    pActor->position.vz = savedPos[2];
    pActor->walkmeshId = savedWalkmeshId;
    pActor->fallSpeed = 0;
    for (k = 0; k < 4; k++) {
        pActor->walkmeshTriIds[k] = savedTriIds[k];
    }
    if (((s16*)&pActor->position)[3] < pSprite->groundY) {
        if (pSprite->groundY != ((s16*)&pActor->position)[3]) {
            pSprite->step.y += pSprite->gravity;
        }
    } else {
        if (pSprite->step.y > 0) {
            pSprite->step.y = 0;
        }
        pActor->scriptFlags.flags &= ~0x401000;
        pActor->position.vy = pSprite->groundY << 16;
    }
    pSprite->position.x = pActor->position.vx;
    pSprite->position.y = pActor->position.vy;
    pSprite->position.z = pActor->position.vz;
    g_FieldActors[actorIndex].transformMatrix.t[1] = ((s16*)&pActor->position)[3];
    func_80081C54(actorIndex);
    return 0;
}
#endif

















extern s32 g_FieldArchiveStreamStatus;
extern s32 g_FieldArchiveStreamActive;
extern void* g_FieldArchiveStreamBlock;
extern void* g_FieldArchiveStreamCallback;
int ArchiveReadStreamSector(void);
int* ArchiveAllocStreamFile(int numEntries, int allocMode);
void ArchiveReadFileToBuffer(int fileIndex, void* pBuffer, int arg2, int size);

int FieldStepArchiveStream(void) {
    int result = ArchiveReadStreamSector();

    g_FieldArchiveStreamStatus = result;
    if (result != 0) {
        ((void (*)(int))g_FieldArchiveStreamCallback)(result);
        return 0;
    }
    if (ArchiveDataSync() != 0) {
        return 0;
    }
    if (g_FieldArchiveStreamStatus != 0) {
        return 0;
    }
    HeapFree(g_FieldArchiveStreamBlock);
    g_FieldArchiveStreamActive = 0;
    return -1;
}

void FieldStartArchiveStream(int archiveIndex, int allocMode, void* pCallback) {
    int* pStreamFile;

    g_FieldArchiveStreamActive = 1;
    pStreamFile = ArchiveAllocStreamFile(8, allocMode);
    g_FieldArchiveStreamBlock = pStreamFile;
    ArchiveReadFileToBuffer(archiveIndex, pStreamFile, 0, 0x100);
    g_FieldArchiveStreamCallback = pCallback;
}

void SoundStopElementsByIndex(int);
void SoundPlaySoundEffectOnPairWithLevels(void*, int, int, int);

void FieldPlaySoundElementPair(int arg0, int arg1, int arg2, int arg3) {
    int slot;
    int temp;

    temp = (u32)arg3 & 7;
    SoundStopElementsByIndex(temp * 2);
    slot = arg3 & 7;
    temp = (s16)arg1;
    SoundPlaySoundEffectOnPairWithLevels(arg0, slot * 2, temp, (s16)arg2);
}

extern s32 g_FieldSoundSlotId;

void FieldSetSoundSlotElement(int arg0, int arg1) {
    int offset = arg1 & 7;

    if (arg0 == 0) {
        SoundStopElementsByIndex(offset * 2);
    } else {
        g_FieldSoundSlotId = arg0;
        FieldPlaySoundElementPair(arg0, 0x7F, 0x40, offset);
    }
}

extern u_short g_FieldStreamFrameBase;
extern s32 g_FieldSedsEntryIndex;
extern s32 g_FieldStreamFramePosition;
extern s16 g_FieldStreamId;
extern SoundFile* g_FieldSedsFile;
void SoundPlaySoundEffectOnPair(s32 arg0, s32 arg1);

typedef struct {
    /* 0x0 */ u_short frameOffset;
    /* 0x2 */ u_short soundEffect;
} FieldUnk800AE060; // Size: 0x4

extern FieldUnk800AE060 g_FieldSedsEntries[];

// Archive file id of stream 0's SEDS file; stream N's file is this + N.
#define FIELD_STREAM_SEDS_FILE_ID 0x115

void FieldAdvanceSedsSequence(void) {
    u_short* pDuration;
    u_short* pValue;
    u_short value;

    if (g_FieldStreamId == FIELD_STREAM_ID_NONE) {
        return;
    }
    pDuration = &g_FieldSedsEntries[0].frameOffset;
    pValue = &g_FieldSedsEntries[0].soundEffect;
loop:
    if (g_FieldStreamFramePosition < pDuration[g_FieldSedsEntryIndex * 2] + g_FieldStreamFrameBase) {
        return;
    }
    value = pValue[g_FieldSedsEntryIndex * 2];
    SoundPlaySoundEffectOnPair((value & 0xFF) | (g_FieldSedsFile->sedId << 16), (value >> 7) & 0xE);
    g_FieldSedsEntryIndex++;
    goto loop;
}

void FieldStopSedsPlayback(void) {
    if (g_FieldStreamId != FIELD_STREAM_ID_NONE) {
        SoundStopAllElements();
        SoundRemoveSedsEntry(g_FieldSedsFile);
        HeapFree(g_FieldSedsFile);
    }
}

void FieldLoadStreamSeds(void) {
    u_long scratch[2]; // unused: reproduces retail's 0x28 frame
    s16 streamId;
    s32 streamIndex;
    s32 fileIndex;
    s32 count;
    s32 i;
    s32 sentinel;
    FieldUnk800AE060* pEntry;
    FieldUnk800AE060* pTable;
    SoundFile* pSoundFile;

    streamId = g_FieldStreamId;
    if (streamId == FIELD_STREAM_ID_NONE) {
        return;
    }
    streamIndex = streamId;
    SoundStopAllElements();
    ArchiveSetIndex(ARCHIVE_DIR_FIELD_WDS, 0);
    fileIndex = streamIndex + FIELD_STREAM_SEDS_FILE_ID;
    pSoundFile = HeapAlloc(ArchiveDecodeAlignedSize(fileIndex), 1);
    g_FieldSedsFile = pSoundFile;
    ArchiveReadFileToBuffer(fileIndex, pSoundFile, 0, 0x80);
    ArchiveCdDataSync(0);
    SoundAddSedsEntry(g_FieldSedsFile);
    SoundGetPendingSpuCommandType(0x10);
    ArchiveSetIndex(ARCHIVE_DIR_FIELD, 0);
    i = 0;
    count = 0;
    if (streamIndex + 1 > 0) {
        pTable = g_FieldSedsEntries;
        sentinel = FIELD_SEDS_TABLE_END;
    scan:
        pEntry = (FieldUnk800AE060*)(i * sizeof(FieldUnk800AE060) + (u32)pTable);
        while (1) {
            if (pEntry->frameOffset == sentinel) {
                break;
            }
            pEntry++;
            i++;
        }
        i++;
        g_FieldSedsEntryIndex = i;
        count++;
        if (count < streamIndex + 1) {
            goto scan;
        }
    }
}




extern void* g_MenuSedsFile;
extern s32 g_SoundSedsFileStaged;
extern void* g_SoundSedsFileBuffer;
void SoundGetPendingSpuCommandType(int arg0);
void SoundAddSedsEntry(SoundFile* pSoundFile);

void FieldLoadSedsFile(void) {
    int size;

    ArchiveSetIndex(ARCHIVE_DIR_FIELD, 0);
    size = ArchiveDecodeAlignedSize(FIELD_MENU_SEDS_FILE_ID);
    g_MenuSedsFile = HeapAlloc(size, 0);
    HeapPinBlock(g_MenuSedsFile);
    if (g_SoundSedsFileStaged == -1) {
        ArchiveReadFileToBuffer(FIELD_MENU_SEDS_FILE_ID, g_MenuSedsFile, 0, 0x80);
        ArchiveCdDataSync(0);
    } else {
        memcpy(g_MenuSedsFile, g_SoundSedsFileBuffer, size);
        HeapUnpinBlock(g_SoundSedsFileBuffer);
        HeapFree(g_SoundSedsFileBuffer);
    }
    SoundAddSedsEntry(g_MenuSedsFile);
    SoundGetPendingSpuCommandType(0x10);
    ArchiveSetIndex(ARCHIVE_DIR_FIELD, 0);
    g_SoundSedsFileStaged = -1;
}

void FieldFreeSedsFile(void) {
    SoundRemoveSedsEntry(g_MenuSedsFile);
    HeapUnpinBlock(g_MenuSedsFile);
    HeapFree(g_MenuSedsFile);
    g_SoundSedsFileStaged = -1;
}

// WDS files are streamed in 0x800-byte blocks; the header occupies the first four.
typedef struct {
    /* 0x0 */ u_long unk0[0x200];
} FieldWdsBlock; // Size: 0x800

extern FieldWdsBlock* g_FieldWdsBlocks;
extern s32 g_FieldWdsBlockIndex;
extern SoundWDSEntry* g_GameCurLoadedWDS;
extern s32 g_GameWdsBankLoadState;
extern s32 g_GameLoadedWdsStreamId;
extern s32 g_GameWdsStreamInProgress;
extern s32 g_FieldWdsBankLoadQueued;
extern u8 D_800ADFCD[];
extern void ArchiveCdDataSync(int mode);
extern void SoundFreeLoadedWdsAndAudioManager(void);
void ArchiveReleaseStreamBlock(void* pData);
void SoundGetPendingSpuCommandType(int arg0);
void SoundTransferWdsPart(void* pBuffer, int size);
SoundWDSEntry* SoundLoadPartialWdsFile(void* pBuffer, int size, int arg2);
void FieldStartArchiveStream(int archiveIndex, int unused, void* pCallback);

void FieldWdsStreamCallback(FieldWdsBlock* pBlock) {
    int bankIndex = g_FieldWdsBlockIndex;

    switch (bankIndex) {
        case 0:
        case 1:
        case 2:
        case 3:
            g_FieldWdsBlocks[bankIndex] = *pBlock;
            g_FieldWdsBlockIndex++;
            ArchiveReleaseStreamBlock(pBlock);
            if (g_FieldWdsBlockIndex == FIELD_WDS_BLOCK_COUNT) {
                g_GameCurLoadedWDS = SoundLoadPartialWdsFile(g_FieldWdsBlocks, FIELD_WDS_BLOCK_COUNT * sizeof(FieldWdsBlock), 0);
            }
            break;
        case 4:
            SoundGetPendingSpuCommandType(0x10);
            g_FieldWdsBlocks[0] = *pBlock;
            SoundTransferWdsPart(g_FieldWdsBlocks, sizeof(FieldWdsBlock));
            ArchiveReleaseStreamBlock(pBlock);
            break;
    }
}

void FieldStartWdsBankLoad(int arg0) {
    u_short streamId;
    int index;

    ArchiveCdDataSync(0);
    SoundFreeLoadedWdsAndAudioManager();
    if (arg0 == 0xFF) {
        g_GameWdsBankLoadState = 0;
        return;
    }
    ArchiveSetIndex(ARCHIVE_DIR_FIELD_WDS, 0);
    if (D_800ADFCD[arg0 * 2] == 1) {
        FieldReleaseWdsEntry();
    }
    streamId = D_800ADFCD[arg0 * 2 - 1];
    if (streamId != FIELD_STREAM_ID_NONE) {
        index = streamId * 2 + 0x13;
        if (g_GameLoadedWdsStreamId != streamId) {
            FieldStartArchiveStream(index, 1, (void*)FieldWdsStreamCallback);
            g_GameWdsStreamInProgress = 1;
            g_FieldWdsBlockIndex = 0;
            g_FieldWdsBlocks = HeapAlloc(FIELD_WDS_BLOCK_COUNT * sizeof(FieldWdsBlock), 1);
        }
    }
    ArchiveSetIndex(ARCHIVE_DIR_FIELD, 0);
    g_GameWdsBankLoadState = -1;
    g_FieldWdsBankLoadQueued = 1;
}

int FieldRunArchiveStreamSteps(void) {
    int i;

    for (i = 0; i < FIELD_ARCHIVE_STREAM_STEP_MAX; i++) {
        if (FieldStepArchiveStream() == -1) {
            return 0;
        }
    }
    return -1;
}

extern s32 g_GameWdsFileLoadState;
extern s32 g_GameLoadedWdsBankIndex;
extern s32 g_GameAudioFadeInPending;
extern s32 g_GameReusePendingAudioManager;
extern s32 g_GameWdsBankHeaderReadPending;
extern s32 g_GameAudioManagerRunning;
extern s32 g_GameAudioAndWdsLoaded;
extern s32 g_GameHasLoadedWDS;
extern u8 g_FieldWdsBankEntries[];
extern u8 g_SoundBankLoadBuffer[];
extern AudioManager* g_SoundAudioManager;
extern AudioManager* g_SoundPendingAudioManager;
void FieldBeginWdsFileLoad(void);
int FieldFinishWdsFileLoad(void);
int ArchiveDataSync(void);
void ArchiveReadFileToBuffer(int fileIndex, void* pBuffer, int arg2, int size);
AudioManager* SoundCreateAudioManagerOnHeap(void* pData);
void SoundPlayAudioManager(AudioManager* pManager, s32 arg1, s32 arg2);
void SoundSetAudioManagerVolumeWithFade(AudioManager* pManager, s32 arg1, s32 arg2);
void SoundReloadAudioManagerSamples(AudioManager* pManager, s32 arg1, s32 arg2);

int FieldUpdateWdsAndAudioLoad(s32 arg0) {
    s32 state = g_GameWdsStreamInProgress;

    if (state == 1) {
        if (FieldRunArchiveStreamSteps() == -1) {
            return -1;
        }
        SoundGetPendingSpuCommandType(0x10);
        HeapFree(g_FieldWdsBlocks);
        g_GameWdsStreamInProgress = 0;
        g_GameHasLoadedWDS = state;
        g_GameLoadedWdsStreamId = g_FieldWdsBankEntries[arg0 * 2];
    }
    if (D_800ADFCD[arg0 * 2] == 0) {
        if (g_GameWdsFileLoadState == 0) {
            FieldBeginWdsFileLoad();
            return -1;
        }
        if (g_GameWdsFileLoadState & 0x80) {
            if (FieldFinishWdsFileLoad() == -1) {
                return -1;
            }
        }
    }
    if (g_FieldWdsBankLoadQueued == 1) {
        if (g_GameLoadedWdsBankIndex != arg0) {
            ArchiveSetIndex(ARCHIVE_DIR_FIELD_WDS, 0);
            ArchiveReadFileToBuffer(arg0 * 2 + 0x14, g_SoundBankLoadBuffer, 0, 0x80);
            g_GameWdsBankHeaderReadPending = 1;
            ArchiveSetIndex(ARCHIVE_DIR_FIELD, 0);
        }
        g_FieldWdsBankLoadQueued = 0;
        return -1;
    }
    if (ArchiveDataSync() != 0) {
        return -1;
    }
    if (g_GameWdsBankHeaderReadPending == 1) {
        if (g_GameReusePendingAudioManager == 0) {
            g_SoundAudioManager = SoundCreateAudioManagerOnHeap(g_SoundBankLoadBuffer);
            if (g_GameAudioFadeInPending == -1) {
                SoundPlayAudioManager(g_SoundAudioManager, 0x7F, 0);
            } else {
                SoundPlayAudioManager(g_SoundAudioManager, 0, 0);
                SoundSetAudioManagerVolumeWithFade(g_SoundAudioManager, 0, 0);
            }
        } else {
            g_SoundAudioManager = g_SoundPendingAudioManager;
            SoundReloadAudioManagerSamples(g_SoundPendingAudioManager, 0x7F, 0xF0);
            g_GameReusePendingAudioManager = 0;
            g_SoundPendingAudioManager = NULL;
        }
        g_GameWdsBankHeaderReadPending = 0;
        g_GameAudioManagerRunning = 1;
        g_GameLoadedWdsBankIndex = arg0;
    }
    g_GameAudioFadeInPending = -1;
    g_GameAudioAndWdsLoaded = 1;
    return 0;
}

void FieldFreePendingAudioManager(void) {
    if (g_SoundPendingAudioManager != NULL) {
        SoundStopAudioManager(g_SoundPendingAudioManager);
        SoundDestroyAudioManager(g_SoundPendingAudioManager);
        g_SoundPendingAudioManager = NULL;
    }
}

extern s32 g_GameWdsFileLoadState;
extern s32 g_GameWdsEntryFreed;
extern s16 g_GameWdsEntryReleased;
extern s32 g_SoundWdsEntryFile3;
extern SoundWDSEntry* g_FieldWdsFileEntry;
extern void* g_FieldWdsFileBuffer; // WDS File Buffer

int FieldFinishWdsFileLoad(void) {
    void* pWdsEntry;

    if (ArchiveDataSync()) {
        return -1;
    }
    
    pWdsEntry = SoundLoadWdsFile(g_FieldWdsFileBuffer, 0);
    g_FieldWdsFileEntry = pWdsEntry;
    g_SoundWdsEntryFile3 = pWdsEntry;
    SoundGetPendingSpuCommandType(0x10);
    HeapFree(g_FieldWdsFileBuffer);
    g_GameWdsFileLoadState = 1;
    g_GameWdsEntryReleased = 0;
    g_GameWdsEntryFreed = 0;
    return 0;
}

void FieldBeginWdsFileLoad(void) {
    void* pWdsFileBuffer;

    ArchiveSetIndex(ARCHIVE_DIR_FIELD_WDS, 0);
    pWdsFileBuffer = HeapAlloc(ArchiveDecodeAlignedSize(3), 1);
    g_FieldWdsFileBuffer = pWdsFileBuffer;
    ArchiveReadFileToBuffer(3, pWdsFileBuffer, 0, CdlModeSpeed);
    ArchiveSetIndex(ARCHIVE_DIR_FIELD, 0);
    g_GameWdsFileLoadState = 0x80;
}

void FieldReleaseWdsEntry(void) {
    if (g_GameWdsEntryFreed == 0) {
        g_GameWdsEntryReleased = 1;
        SoundFreeWdsEntry(g_FieldWdsFileEntry);
        g_GameWdsEntryFreed = 1;
    }
    g_GameWdsFileLoadState = 0;
}


// Three 6-byte entries; splat names soundElement's address D_800AFE8A.
typedef struct {
    /* 0x0 */ u_short actorIndex;
    /* 0x2 */ u_short soundElement;
    /* 0x4 */ u_short unk4;
} FieldUnk800AFE88; // Size: 0x6

extern FieldUnk800AFE88 g_FieldActorSoundSlots[FIELD_SOUND_SLOT_COUNT];

extern s16 g_FieldSoundMaxDistance;

void FieldGetDistanceScaledValue(int arg0, int* pOut, int arg2) {
    int limit = g_FieldSoundMaxDistance;
    int factor;
    u_int diff;
    int scaled;

    if (limit < arg0) {
        arg0 = limit;
    }
    factor = (0x7F0000 / limit * arg0) >> 16;
    diff = (0x80 - factor) << 16;
    scaled = diff / 127;
    *pOut = (u_int)(scaled * arg2) >> 16;
}

extern void SoundSetElementVolumeByIndex(int, int);
extern void SoundSetElementPanByIndex(int, int);
void FieldActorWorldToScreenPosition(int, int*, int*);

void FieldUpdateActorSoundSlot(int arg0, int arg1, int arg2, int arg3, int actorIndex) {
    int i;
    int value;
    int screenX;
    int screenY;
    int scaled;

    for (i = 0; i < FIELD_SOUND_SLOT_COUNT; i++) {
        if (g_FieldActorSoundSlots[i].actorIndex == actorIndex) {
            FieldGetDistanceScaledValue(arg3, &value, arg1);
            FieldActorWorldToScreenPosition(actorIndex, &screenX, &screenY);
            if (screenX >= 0x141) {
                screenX = 0x13F;
            }
            if (screenX < 0) {
                screenX = 0;
            }
            scaled = screenX * 0x6666 >> 16;
            SoundSetElementVolumeByIndex(i * 2, value);
            SoundSetElementPanByIndex(i * 2, scaled);
        }
    }
}

void FieldActorWorldToScreenPosition(int actorIndex, int* pScreenX, int* pScreenY) {
    SVECTOR vertex;
    MATRIX transformMatrix;
    long sxy;
    long p;
    long flag;
    FieldActor* volatile* pActorList;

    FieldScriptVMGetActorIndex(1);
    // The actor list pointer sits 0xAC bytes after g_Scene.worldToScreenMatrix
    // (0x800AFB10 = the g_FieldActors symbol); retail anchors both on that one base.
    pActorList = (FieldActor* volatile*)((u8*)&g_Scene.worldToScreenMatrix + 0xAC);
    CompMatrix((MATRIX*)((u8*)pActorList - 0xAC), &(*pActorList)[actorIndex].transformMatrix, &transformMatrix);
    vertex.vx = 0;
    vertex.vy = 0;
    vertex.vz = 0;
    SetRotMatrix(&transformMatrix);
    SetTransMatrix(&transformMatrix);
    RotTransPers(&vertex, &sxy, &p, &flag);
    *pScreenY = ((short*)&sxy)[1];
    *pScreenX = ((short*)&sxy)[0];
}

void FieldAssignActorSoundSlot(int arg0, int arg1, int arg2, int arg3, int actorIndex) {
    short value;
    int screenX;
    int screenY;
    int i;
    int scaled;

    for (i = 0; i < FIELD_SOUND_SLOT_COUNT; i++) {
        if (g_FieldActorSoundSlots[i].soundElement == FIELD_SOUND_SLOT_EMPTY) {
            g_FieldActorSoundSlots[i].soundElement = arg0;
            g_FieldActorSoundSlots[i].actorIndex = actorIndex;
            FieldGetDistanceScaledValue(arg3, (int*)&value, arg1);
            FieldActorWorldToScreenPosition(actorIndex, &screenX, &screenY);
            if (screenX >= 0x141) {
                screenX = 0x13F;
            }
            if (screenX < 0) {
                screenX = 0;
            }
            scaled = screenX * 0x6666 >> 16;
            SoundStopElementsByIndex(i * 2);
            SoundPlaySoundEffectOnPairWithLevels((void*)arg0, (short)(i * 2), value, scaled);
            break;
        }
    }
}

void FieldReleaseActorSoundSlot(u_int arg0) {
    int i;

    for (i = 0; i < FIELD_SOUND_SLOT_COUNT; i++) {
        if (g_FieldActorSoundSlots[i].actorIndex == arg0) {
            SoundStopElementsByIndex(i * 2);
            g_FieldActorSoundSlots[i].soundElement = FIELD_SOUND_SLOT_EMPTY;
            g_FieldActorSoundSlots[i].actorIndex = FIELD_SOUND_SLOT_EMPTY;
            break;
        }
    }
}

int FieldFindActorSoundSlot(int arg0, u_int arg1) {
    int i;

    if (arg0 == -1) {
        return -1;
    }
    for (i = 0; i < FIELD_SOUND_SLOT_COUNT; i++) {
        if (g_FieldActorSoundSlots[i].actorIndex == arg1) {
            return i;
        }
    }
    return -1;
}

void FieldClearActorSoundSlots(void) {
    int i;

    for (i = 0; i < FIELD_SOUND_SLOT_COUNT; i++) {
        g_FieldActorSoundSlots[i].actorIndex = FIELD_SOUND_SLOT_EMPTY;
        g_FieldActorSoundSlots[i].soundElement = FIELD_SOUND_SLOT_EMPTY;
    }
}

extern u_short g_FieldSoundElementMask;

void FieldResetActorSoundSlots(void) {
    u_short* pFlags;
    int i;

    for (i = 0; i < FIELD_SOUND_SLOT_COUNT; i++) {
        g_FieldActorSoundSlots[i].soundElement = FIELD_SOUND_SLOT_EMPTY;
        g_FieldActorSoundSlots[i].actorIndex = FIELD_SOUND_SLOT_EMPTY;
    }
    i = 0;
    pFlags = &g_FieldSoundElementMask;
    for (; i < 4; i++) {
        if (!(*pFlags & 1)) {
            SoundStopElementsByIndex(i * 2);
        }
        *pFlags >>= 1;
    }
}

typedef struct {
    s32 distance[4]; // 0x00
    s32 soundId[4]; // 0x10
    s32 soundVolume[4]; // 0x20
    s32 inUse[4]; // 0x30
    s32 assigned[4]; // 0x40
    s32 actorIndex[4]; // 0x50
    s16 delta[3][4]; // 0x60
} FieldActorProximitySlots; // Size: 0x78

// cc1 constraints, each measured: `soundStateNone` must be assigned INSIDE the loop (its first
// statement) so the loop pass hoists 0xFF into the preheader - assigned before the loop it lands in
// the entry block, 4 bytes ahead of retail - and the else arm must store the literal so cse reuses
// that hoisted register instead of the byte it just compared. The lower two axes of the delta row
// need their own s32 temps: three identical embedded assignments come out with the v0/v1 pair
// mirrored in two of them. The empty do/while barriers pin retail's per-statement
// [volatile reload, addu, lw, lh, lh, subu, sh] order; without them the two plain slot stores sink
// below the first reload and the body loses its load-delay nops.
void FieldUpdateNearestActorSounds(VECTOR* pPosition) {
    FieldActorProximitySlots slots;
    s16* pDelta;
    s16* pPos = (s16*)pPosition;
    s16* pActorPos;
    s32 distance;
    s32 delta;
    s32 midDelta;
    s32 lastDelta;
    s32 soundStateNone;
    int i;

    for (i = 0; i < FIELD_SOUND_SLOT_COUNT; i++) {
        slots.distance[i] = 0xFFFF;
        slots.soundId[i] = -1;
        slots.assigned[i] = 0;
        slots.inUse[i] = 0;
        slots.actorIndex[i] = 0;
        slots.soundVolume[i] = 0;
    }

    for (i = 0; i < g_FieldActiveActorCount; i++) {
        s32 slot;
        ActorData* pActor;

        soundStateNone = FIELD_ACTOR_SOUND_STATE_NONE;
        pActor = g_FieldActors[i].pActorData;

        if (pActor->soundState != soundStateNone) {
            pActorPos = (s16*)&pActor->position;
            distance = FieldGetVec3Magnitude(
                pPos[1] - pActorPos[1],
                pPos[3] - pActorPos[3],
                pPos[5] - pActorPos[5]);
            if (slots.distance[0] < slots.distance[1]) {
                slot = (slots.distance[1] < slots.distance[2]) ? 2 : 1;
            } else {
                slot = (slots.distance[0] < slots.distance[2]) ? 2 : 0;
            }
            if (distance < slots.distance[slot]) {
                slots.actorIndex[slot] = i;
                slots.distance[slot] = distance;
                do { } while (0);
                slots.soundId[slot] = g_FieldActors[i].pActorData->soundId;
                do { } while (0);
                slots.soundVolume[slot] = g_FieldActors[i].pActorData->soundVolume;
                do { } while (0);
                *(s16*)(slot * 8 + (u32)&slots.delta[0][0]) = (delta = pPos[1] - ((s16*)&g_FieldActors[i].pActorData->position)[1]);
                midDelta = pPos[3] - ((s16*)&g_FieldActors[i].pActorData->position)[3];
                *(s16*)(slot * 8 + (u32)&slots.delta[0][0] + 2) = (delta = midDelta);
                lastDelta = pPos[5] - ((s16*)&g_FieldActors[i].pActorData->position)[5];
                *(s16*)(slot * 8 + (u32)&slots.delta[0][0] + 4) = (delta = lastDelta);
            }
        } else {
            pActor->soundState = FIELD_ACTOR_SOUND_STATE_NONE;
        }
    }

    for (i = 0; i < FIELD_SOUND_SLOT_COUNT; i++) {
        s32 slot = FieldFindActorSoundSlot(slots.soundId[i], slots.actorIndex[i]);
        if (slot != -1) {
            slots.inUse[slot] = 1;
            slots.assigned[i] = 1;
        }
    }

    for (i = 0; i < FIELD_SOUND_SLOT_COUNT; i++) {
        if (slots.inUse[i] == 0) {
            if (g_FieldActorSoundSlots[i].soundElement != FIELD_SOUND_SLOT_EMPTY) {
                SoundStopElementsByIndex(i * 2);
                g_FieldActorSoundSlots[i].soundElement = FIELD_SOUND_SLOT_EMPTY;
                g_FieldActorSoundSlots[i].actorIndex = FIELD_SOUND_SLOT_EMPTY;
            }
        }
    }

    i = 0;
    pDelta = slots.delta[0];
    for (; i < FIELD_SOUND_SLOT_COUNT; pDelta += 4, i++) {
        if (slots.soundId[i] == -1) {
            continue;
        }
        if (slots.assigned[i] == 1) {
            FieldUpdateActorSoundSlot(slots.soundId[i], slots.soundVolume[i], pDelta[0], slots.distance[i],
                slots.actorIndex[i]);
        } else {
            FieldAssignActorSoundSlot(slots.soundId[i], slots.soundVolume[i], pDelta[0], slots.distance[i],
                slots.actorIndex[i]);
        }
    }
}





extern VECTOR g_CameraEye;
extern VECTOR g_CameraAt;
extern s16 g_FieldSoundProximitySource;
extern s32 g_PlayerActorIndex;

void FieldUpdateProximitySoundSlots(void) {
    switch (g_FieldSoundProximitySource) {
        case 0:
            FieldUpdateNearestActorSounds(&g_FieldActors[g_PlayerActorIndex].pActorData->position);
            return;
        case 1:
            FieldUpdateNearestActorSounds(&g_CameraEye);
            return;
        case 2:
            FieldUpdateNearestActorSounds(&g_CameraAt);
            return;
    }
}

void FieldScriptVM2Run(void) {
    char *script = (char *)g_FieldScriptVMCurScriptData;
    size_t vmIP = ++(g_FieldScriptVMCurActor->scriptInstructionPointer);

    ScriptVMHandler *handler = &g_FieldScriptVMHandlers2[script[vmIP]];
    (*handler)();
}

extern s16 g_FieldMotionSlotActorIds[];

extern s16 g_FieldMotionSlotPathStart[];
extern s16 D_800B22EA[];
extern s16 D_800B22EC[];
extern s16 g_FieldMotionSlotPathEnd[];
extern s16 D_800B2302[];
extern s16 D_800B2304[];
extern s32 g_FieldMotionSlotFrameCount[];
extern s16 g_FieldMotionSlotTargetPositions[];
extern s16 D_800B2326[];
extern s16 D_800B2328[];
long FieldGetVec3Magnitude(long x, long y, long z);

void FieldUpdateMotionSlotSteps(int index, VECTOR* pPosition) {
    s16* pPos = (s16*)pPosition;
    s32 stepX = ((g_FieldMotionSlotPathStart[index * 4] - g_FieldMotionSlotPathEnd[index * 4]) << 16) / g_FieldMotionSlotFrameCount[index];
    s32 stepY = ((D_800B22EA[index * 4] - D_800B2302[index * 4]) << 16) / g_FieldMotionSlotFrameCount[index];
    s32 stepZ = ((D_800B22EC[index * 4] - D_800B2304[index * 4]) << 16) / g_FieldMotionSlotFrameCount[index];
    s32 remaining;

    remaining = g_FieldMotionSlotFrameCount[index] - FieldGetVec3Magnitude(
        g_FieldMotionSlotTargetPositions[index * 4] - pPos[1],
        D_800B2326[index * 4] - pPos[3],
        D_800B2328[index * 4] - pPos[5]);

    ((s16*)g_FieldMotionSlotFrameCount)[index - 0x6E] = (stepX * remaining) >> 16;
    ((s16*)g_FieldMotionSlotFrameCount)[index - 0x6B] = (stepY * remaining) >> 16;
    ((s16*)g_FieldMotionSlotFrameCount)[index - 0x68] = (stepZ * remaining) >> 16;
}

void FieldUpdateMotionSlots(void) {
    int i;

    for (i = 0; i < 3; i++) {
        if (g_FieldMotionSlotActorIds[i] != -1) {
            FieldUpdateMotionSlotSteps(i, &g_FieldActors[g_FieldMotionSlotActorIds[i]].pActorData->position);
        }
    }
}

extern s32 g_FieldCurActorIndex;
void FieldInitializeDefaultParticleBanks(int targetActorID);
int FieldInitializeParticleBanks(int actorIndex);

void FieldScriptConfigureDefaultParticleBank(void) {
    int arg0;
    int arg1;
    int arg2;

    switch (SCRIPT_READ_U8_REL(1)) {
        case 0:
            g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
            break;
        case 1:
            arg0 = FieldScriptVMGetArgument(2);
            arg1 = FieldScriptVMGetArgument(4);
            arg2 = FieldScriptVMGetArgument(6);
            FieldInitializeDefaultParticleBanks(g_FieldCurActorIndex);
            g_FieldDefaultParticleBanks[0].flags = 0x14;
            g_FieldDefaultParticleBanks[0].unk0 = 0x1;
            g_FieldDefaultParticleBanks[0].max = 0x10;
            g_FieldDefaultParticleBanks[0].unk72 = 0x0;
            g_FieldDefaultParticleBanks[0].unk74 = arg1;
            g_FieldDefaultParticleBanks[0].unk74 = (arg1 == 0x27) ? 0x20 : 0x22;
            g_FieldDefaultParticleBanks[0].ewait = 0x1000;
            FieldInitializeParticleBanks(g_FieldCurActorIndex);
            g_FieldScriptVMCurActor->scriptInstructionPointer += 8;
            break;
    }
}

void GameSoftReset(void);

void FieldScriptSoftReset(void) {
    GameSoftReset();
    g_FieldScriptVMStopFlag = 1;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 1;
}
