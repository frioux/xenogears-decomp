#include "common.h"
#include "main/game.h"
#include "system/archive.h"
#include "system/math.h"
#include "system/memory.h"
#include "field/script_vm.h"
#include "field/actor.h"
#include "field/text_box.h"
#include "field/main.h"
#include "field/camera.h"

// ActorData::flags bit 20, and a script slot's flags_0x12 while it holds no priority: the
// same two names src/field/scripts/virtual_machine.c uses for this slot bookkeeping.
#define ACTOR_SCRIPT_FLAG_EXCLUDE_ROUTINE 0x100000
#define ACTOR_SCRIPT_PRIORITY_NONE 0xF
// g_FieldRequestCode while no request is pending; field/main/main.c arms one from here.
#define FIELD_REQUEST_CODE_NONE 0xFF

extern void func_80076AC0(s32, s32, void*, s32, s32, s32, s32);
extern void FieldActorApplyPositionTransform();
extern int ArchiveGetDiscNumber(void);
extern void FieldScriptMemoryWriteU16(int, int);
extern s32 g_FieldCurActorIndex; // Current actor index
// Unbounded array so cc1 materialises the base in a register for a read-modify-write.
extern s32 g_FieldActorModelSlotCount[];
extern u8 g_FieldActorModelSpriteRow[];
extern s16 g_FieldActorModelSlotArchiveBase[];
extern s32 g_FieldSceneReloadFlags;
// An ARRAY alias of the same object (same symbol, so the same bytes): its base is a
// real value, so cc1 keeps the lui/addiu in a register across two reads instead of
// re-forming it per load, and the volatile is what keeps them two reads.
extern volatile s32 g_FieldSceneReloadFlagsArray[] __asm__("g_FieldSceneReloadFlags");
extern int g_GameSceneMapNum;
extern void GameWaitForCdData(void);
extern void GamePartySyncSkinData(void);
extern void GamePartySyncStreamedData(void);
extern int FieldPartySlotToCharacter(int);
extern void* g_PartyDataBuffers[];
extern s32 g_FieldScriptVMScriptEndFlag;
extern s16 D_800AFD20;
extern u16 g_FieldP1ButtonsPressed;
extern u16 g_FieldP1ButtonsReleased;
extern s32 g_FieldRequestCode;
extern s16 g_FieldTalkIdleFrames; // Frames the player has gone without moving while interacting
extern s32 D_800ADB28;
extern s32 g_FieldPlayerInputEnabled;
extern u16 D_800ADF68[]; // Camera-relative facing angle per d-pad direction
extern u16 D_800ADF88[];
// The four shorts at 0x800B2340 are one object (see field/party/stats.c).
extern u16 g_FieldTalkShorts[];
extern s16 D_800B2342;
extern u8 g_FieldAlternatePadAngles;
extern u8 g_FieldPartyMoveStepRan;
extern s32 g_FieldSpriteUpdateIndex;
extern int FieldActorTestMaterialScriptMask(ActorData* pActor);
extern void FieldUpdateRandomSkinSelection(void);
extern s16 g_Unknown_800B2344;

#define FIELD_ENCOUNTER_HOLD_FRAMES 0x20 // Frames a held confirm repeats as a press
// Script variables holding a party member's stored map id and position: three per
// member (map, x, z), six apart, the first member's map at 0x2A.
#define FIELD_SCRIPT_VAR_PARTY_MAP(member) (0x2A + (member) * 6)
#define FIELD_SCRIPT_VAR_PARTY_X(member) (FIELD_SCRIPT_VAR_PARTY_MAP(member) + 2)
#define FIELD_SCRIPT_VAR_PARTY_Z(member) (FIELD_SCRIPT_VAR_PARTY_MAP(member) + 4)
// The two consecutive archive entries a model slot streams; a model's entry offset is
// its index times the count.
#define FIELD_ARCHIVE_MODEL_ENTRY 0x6BA
#define FIELD_ARCHIVE_MODEL_ENTRY_COUNT 2

void FieldScriptVMHandlerDisableDialogActivation(void) {
    g_FieldScriptVMCurActor->scriptFlags.fields.scriptFlags_0xA = 0x1;
    g_FieldScriptVMCurActor->scriptInstructionPointer++;
}

void FieldScriptVMHandlerEnableDialogActivation(void) {
    g_FieldScriptVMCurActor->scriptFlags.fields.scriptFlags_0xA = 0x0;
    g_FieldScriptVMCurActor->scriptInstructionPointer++;
}

void FieldScriptVMHandlerSetScriptFlag16(void) {
    g_FieldScriptVMCurActor->scriptFlags.fields.scriptFlags_0x16 = 0x1;
    g_FieldScriptVMCurActor->scriptInstructionPointer++;
}

void FieldScriptVMHandlerClearScriptFlag16(void) {
    g_FieldScriptVMCurActor->scriptFlags.fields.scriptFlags_0x16 = 0;
    g_FieldScriptVMCurActor->scriptInstructionPointer++;
}

void FieldScriptVMHandlerDisableAndHideActor(void) {
    int nTextBoxIndex;
    ActorData* pActor;
    FieldActor* pFieldActor;

    if (FieldScriptVMGetActorIndex(1) != ACTOR_ID_INVALID) {
        pActor = g_FieldActors[FieldScriptVMGetActorIndex(1)].pActorData;
        pActor->scriptFlags.fields.scriptFlags_0x0 = 0x1;
        pActor->flags |= ACTOR_SCRIPT_FLAG_EXCLUDE_ROUTINE;
        pFieldActor = &g_FieldActors[FieldScriptVMGetActorIndex(1)];
        pFieldActor->status |= ACTOR_STATUS_INVISIBLE;
        if (FieldTextBoxFindCurrentActorTextBox(&nTextBoxIndex) == 0) {
            g_FieldTextBoxes[nTextBoxIndex].status = 0;
        }
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
}

void FieldScriptVMHandlerEnableActorVM(void) {
    ActorData* pActor;

    if (FieldScriptVMGetActorIndex(1) != ACTOR_ID_INVALID) {
        pActor = g_FieldActors[FieldScriptVMGetActorIndex(1)].pActorData;
        pActor->scriptFlags.fields.scriptFlags_0x0 = 0;
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
}

void FieldScriptVMHandlerDisableActorAndResetMotion(void) {
    ActorData* pActor;
    int nTextBoxIndex;
    short nNewRotation;

    if (FieldScriptVMGetActorIndex(1) != ACTOR_ID_INVALID) {
        pActor = g_FieldActors[FieldScriptVMGetActorIndex(1)].pActorData;
        pActor->moveModified.vx = 0;
        pActor->moveModified.vy = 0;
        pActor->moveModified.vz = 0;
        pActor->move.vx = 0;
        pActor->move.vy = 0;
        pActor->move.vz = 0;
        pActor->scriptFlags.fields.scriptFlags_0x0 = 1;
        nNewRotation = pActor->rotation.vx | 0x8000;
        pActor->rotation.vy = nNewRotation;
        pActor->rotation.vx = nNewRotation;
        if (FieldTextBoxFindCurrentActorTextBox(&nTextBoxIndex) == 0) {
            g_FieldTextBoxes[nTextBoxIndex].status = 0;
        }
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
}

void FieldScriptVMHandlerSleep(void) {
    u_char nScriptId;

    nScriptId = g_FieldScriptVMCurActor->curScriptIndex;

    // Initialize the value with the argument as the time to sleep, else count down
    if (g_FieldScriptVMCurActor->scripts[nScriptId].waitTimer == 0) {
        g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].waitTimer = FieldScriptVMGetArgument(1);
    } else {
        g_FieldScriptVMCurActor->scripts[nScriptId].waitTimer--;
    }
    
    // When the timer has reached 0, we move to the next instruction
    if (g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].waitTimer == 0) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
    }

    g_FieldScriptVMStopFlag = 1;
}

void FieldScriptVMHandlerShowActorById(void) {
    FieldActor* pFieldActor;

    if (FieldScriptVMGetActorIndex(1) != ACTOR_ID_INVALID) {
        pFieldActor = &g_FieldActors[FieldScriptVMGetActorIndex(1)];
        if (!(pFieldActor->pActorData->flags & ACTOR_SCRIPT_FLAG_EXCLUDE_ROUTINE)) {
            pFieldActor->status &= ~ACTOR_STATUS_INVISIBLE;
            pFieldActor->pActorData->flags &= ~0x2000000;
        }
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
}

void FieldScriptVMHandlerHideActorById(void) {
    FieldActor* pFieldActor;

    if (FieldScriptVMGetActorIndex(1) != ACTOR_ID_INVALID) {
        pFieldActor = &g_FieldActors[FieldScriptVMGetActorIndex(1)];
        pFieldActor->status |= ACTOR_STATUS_INVISIBLE;
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
}

void FieldScriptVMHandlerShowActor(void) {
    FieldActor* pActor = &g_FieldActors[g_FieldCurActorIndex];
    pActor->status &= ~ACTOR_STATUS_INVISIBLE;
    g_FieldScriptVMCurActor->curAnimationId = 0xFF;
    g_FieldScriptVMCurActor->flags &= 0xFDFFFFFF;
    g_FieldScriptVMCurActor->scriptInstructionPointer++;
}

void FieldScriptVMHandlerSetActorFlags2000800ById(void) {
    FieldActor* pFieldActor;

    if (FieldScriptVMGetActorIndex(1) != ACTOR_ID_INVALID) {
        pFieldActor = &g_FieldActors[FieldScriptVMGetActorIndex(1)];
        pFieldActor->pActorData->flags |= 0x02000000;
        pFieldActor->pActorData->flags |= 0x800;
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
}

void FieldScriptVMHandlerSetActorFlags2000800(void) {
    g_FieldScriptVMCurActor->flags |= 0x02000800;
    g_FieldScriptVMCurActor->scriptInstructionPointer++;
}

void FieldScriptVMHandlerHideActor(void) {
    FieldActor* pActor = &g_FieldActors[g_FieldCurActorIndex];
    pActor->status |=  ACTOR_STATUS_INVISIBLE;
    g_FieldScriptVMCurActor->scriptInstructionPointer++;
}

// Update sprite movement or animation speed?
void FieldScriptVMHandlerSetActorMoveSpeed(void) {
    unsigned short nMoveSpeed;

    nMoveSpeed = FieldScriptVMGetArgument(1);
    g_FieldScriptVMCurActor->moveSpeed = nMoveSpeed;
    SpriteSetSpeedScale(g_FieldActors[g_FieldCurActorIndex].pSpriteData, nMoveSpeed);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptVMHandlerSetScriptFlagsFromArgument(void) {
    int nValue;
    int nFlags;

    nValue = FieldScriptVMGetArgument(1);
    nFlags = (nValue & 0x1) << 7;
    if (nValue & 0x4) {
        nFlags |= 0x20;
    }
    if (nValue & 0x8) {
        nFlags |= 0x10;
    }
    if (nValue & 0x10) {
        nFlags |= 0x8;
    }
    if (nValue & 0x20) {
        nFlags |= 0x4;
    }
    if (nValue & 0x40) {
        nFlags |= 0x8000000;
    }
    g_FieldScriptVMCurActor->scriptFlags.flags &= 0xF7FFFF43;
    g_FieldScriptVMCurActor->scriptFlags.flags |= nFlags;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptVMHandlerSetActorFlagsFromArgument(void) {
    u32 nValue;

    nValue = SCRIPT_READ_U8_REL(1) & 7;
    g_FieldScriptVMCurActor->flags &= ~7;
    g_FieldScriptVMCurActor->flags |= nValue;
    
    nValue = (SCRIPT_READ_U8_REL(1) >> 1) & 0x38;
    g_FieldScriptVMCurActor->flags &= ~0x38;
    g_FieldScriptVMCurActor->flags |= nValue;
    
    g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
}

void FieldScriptVMHandlerCommitActorYPosition(void) {
    g_FieldScriptVMCurActor->scriptYPos = 0;
    g_FieldScriptVMCurActor->scriptFlags.fields.scriptFlags_0x10 = 0x0;
    g_FieldScriptVMCurActor->scriptFlags.fields.scriptFlags_0x15 = 0x1;
    g_FieldScriptVMCurActor->scriptInstructionPointer++;
    g_FieldScriptVMCurActor->curYPos = CONV_TO_GTE(g_FieldScriptVMCurActor->position.vy);
}

void FieldScriptVMHandlerMoveActorToPosition(void) {
    func_8009E574(
        FieldScriptVMGetInstructionArgumentS16(1),
        FieldScriptVMGetInstructionArgumentS16(3)
    );
    FieldScriptSetActorYPosition(FieldScriptVMGetInstructionArgumentS16(5));
    g_FieldScriptVMCurActor->scriptFlags.fields.scriptFlags_0x10 = 0x1;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 7;
}

void FieldScriptVMHandlerSetActorYFromArgument(void) {
    FieldScriptSetActorYPosition(FieldScriptArgument1(1, SCRIPT_READ_U8_REL(3)));
    g_FieldScriptVMCurActor->scriptFlags.fields.scriptFlags_0x10 = 0x1;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 4;
}

// Read short from bytecode, absolute offset
short FieldScriptReadInstructionS16(int offset) {
    return SCRIPT_READ_U8(offset) + (SCRIPT_READ_U8(offset + 1) << 8);
}

void FieldScriptVMHandlerMoveActorToIndirectPositionWithWalkmesh(void) {
    g_FieldScriptVMCurActor->walkmeshId = SCRIPT_READ_U8_REL(5);
    func_8009E574(
        FieldScriptArgument1(1, SCRIPT_READ_U8_REL(6)), 
        FieldScriptArgument2(3, SCRIPT_READ_U8_REL(6))
    );
    g_FieldScriptVMCurActor->flags &= ~0x200000;
    g_FieldScriptVMCurActor->scriptFlags.fields.scriptFlags_0xX = 0x0;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 7;
}

void FieldScriptVMHandlerSnapActorToWalkmesh(void) {
    ActorData* pActor;

    g_FieldScriptVMCurActor->walkmeshId = SCRIPT_READ_U8_REL(1);
    pActor = g_FieldActors[g_FieldCurActorIndex].pActorData;
    func_8009E574(
        CONV_TO_GTE(pActor->position.vx), 
        CONV_TO_GTE(pActor->position.vz)
    );
    g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
}

void FieldScriptVMHandlerMoveActorToIndirectPosition(void) {
    func_8009E574(
        FieldScriptArgument1(1, SCRIPT_READ_U8_REL(5)), 
        FieldScriptArgument2(3, SCRIPT_READ_U8_REL(5))
    );
    g_FieldScriptVMCurActor->flags &= ~0x200000;
    g_FieldScriptVMCurActor->scriptFlags.fields.scriptFlags_0xX = 0x0;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 6;
}


extern s16 g_FieldWalkmeshTriCount;
extern int func_8007B1C4(int x, int z, int walkmeshId, SVECTOR* pOut, VECTOR* pNormal);
extern u_int FieldActorGetWalkmeshTriMaterial(ActorData* pActor);

// PARKED 82.51%: 656 bytes / 164 insns against retail 664 / 166 (the .s carries 167
// lines because the trailing nop after jr sits outside .size).
// WHERE THE RESIDUAL IS (round 682, measured with objdiff-cli's per-instruction pairing):
// normalising every $aN/$vN/$tN/$sN to R in both dumps leaves 32 of the 177 paired lines,
// so 145 are ONE mirrored caller-saved pair (retail pActor $a1 / &normals[0] $a0, this
// body the mirror) and 32 are structure:
//   (a) the loop: retail stores walkmeshTriIds[i] BEFORE `i++` and spends the branch delay
//       slot on `addiu s1,s1,8` (&points advance); this body advances s1 and i earlier and
//       spends the slot on the `sh` - same instruction count, different order;
//   (b) the curTriNormal.vz load drops into the dead address register (`lw v0,8(v0)`) where
//       retail loads into $v1, which costs this body a `nop` and delays the store;
//   (c) `addiu a2,sp,0x58` (&points) is formed at a different point;
//   (d) the t[1]/t[2] pair order: this body stores t[2] (nY) before t[1] (nWalkY) through
//       ONE base; retail stores t0/t1/t2 in order through THREE separate g_FieldActors
//       reloads (the third-base-form variant in the 662 note);
//   (e) the tail `lw v0,0x20(a1) / nop / sw v0,0(s3)` re-reads position.vx where this body
//       reuses the value already in a register.
// Take that normalised count before spending runs on a body this size.
// SOLVED in round 682 (the old note's `lh` vs `lhu` at 0x26): the tail read is
// `pActor->curYPos = pActor->position.vy >> 16;` - gcc's high-halfword extract gives
// retail's `lh 0x26(a1)`, where the cast spelling ((s16*)&pActor->position)[3] gives
// `lhu` (an HImode move needs no extension). 82.19 -> 82.51, differing lines unchanged.
// Measured dead in round 682: a block-local `ActorData* pCurActor = g_FieldScriptVMCurActor;`
// used as the material call's argument (77.99 - it stops the pre-call load coalescing into
// $a0 but the post-call reload lands in $a0 anyway).
// THE 8 MISSING BYTES, AND WHY THE THIRD FORM DOES NOT CLOSE THEM (round 662): adding the
// third `pFieldActor = (FieldActor*)(offset + (s32)g_FieldActors);` before the t[2] pair
// gives retail's three g_FieldActors loads and retail's t[0]/t[1]/t[2] store order, at
// 668 bytes / 167 insns (retail 664 / 166) - instruction-count-exact but for ONE nop -
// yet only 81.43% / 186 differing lines (54 structural). That nop is a register choice,
// not a missing construct. Measured dead in round 662: block-scoped `FieldActor* pStore`
// per matrix pair (78.02 / 668 / 167); dropping the do-while barrier (78.63 / 656 / 164 -
// without it cc1 CSEs the third base form away, so that barrier is load-bearing).
// THE MIRRORED PAIR: per lever a-mirrored-caller-saved-pair-inside-one-block-is-local-allocs-qty-order
// the only handle is the pair's live ranges, and both values are born in the same relative
// order in the two compiles, so a -dg dump of the dispositions/preferences for the
// &normals base and the pActor pseudo is still the next step. Measured dead in round 653:
// pActor assigned before the FieldActorGetWalkmeshTriMaterial call and used as its argument
// (80.18, pushes pActor into a saved register across the call); a second empty do-while
// between the t[1] and t[2] pairs (81.10); the six matrix stores as standalone offset-first
// cast sums, no pointer local (79.78 / 704 bytes / 176 insns).
// Kept from earlier rounds: the cast-sum with the offset term first (that is what gives
// retail's index-first addu), the shared pFieldActor local, the empty do-while between
// the curTriNormal stores and the matrix stores (a block boundary that buys the normals
// base $a2 -> $a1). Measured dead earlier: no pActor local (byte-identical); an s32 local
// for the tail curYPos read (byte-identical); -G0, -O3 and gcc-2.7.2-cdk all identical or
// worse (82.27 best); presets 2.6.0 77.34, cdk -G8 79.80; per-pair &g_FieldActors[idx]
// 80.22; plain subscript 82.77 but 700 bytes / 175 insns; pointer do-while over &points[i]
// 77.55. The t[1]/t[2] store groups come out t[2]-first because gcc sinks the
// points[walkmeshId].vy load past the first pair.
// PARK round 682: 82.51% / 656 bytes / 164 insns (retail 664 / 166); see the note above.
// ROUND 702 re-measured the three-base form with retail's store order (t[0] pair through
// one base, then t[1] pair through a second, then t[2] pair through a third) at 81.76% /
// 668 bytes / 167 insns, i.e. retail's instruction multiset and store order one insn over,
// so the shape is NOT what this body is missing. The single surplus instruction is the
// post-call reload of g_FieldScriptVMCurActor, which gcc schedules INTO the
// `jal FieldActorGetWalkmeshTriMaterial` delay slot (`jal` then `lw $4,g_FieldScriptVMCurActor`
// in the .s) and which therefore costs a `#nop` after it as well; retail has a plain `nop`
// in that slot and the reload as `lui a1/lw a1` after the call. It can only be filled
// because the reload and the call argument are the same register ($a0) in this body -
// retail's reload is $a1, the mirror. So the size gap and the 145-line a0/a1 mirror are
// ONE residual, not two.
// Measured dead in round 702 on that same body: `nWalkY = points[pActor->walkmeshId].vy;`
// hoisted above `offset = ...` (2-base form 75.87 / 660 / 165; 3-base form 75.52 / 672 /
// 168 - it does stop gcc sinking the vy load, and rotates the whole map with it); and an
// empty do-while between the material call and `pActor = g_FieldScriptVMCurActor;`
// (76.94 / 676 / 169 - it does push the reload out of the jal slot, and pays two for it).
// Round 711: re-measured un-parked 82.51% / 656 bytes / 164 insns (177 differing lines, the a0/a1 mirror), unchanged.
// NEW datapoint on the CALL SITE, which is where the 8 bytes live: this body emits 'lw $4,g_FieldScriptVMCurActor' TWICE
// around the jal - the pre-call argument and the post-call reload - and both land in $4 (= $a0), so both are maspsx
// two-insn macros sharing $at and the second one's lui FILLS the jal delay slot (see build/src/field/main/misc6.c.s:
// 'lw $4,sym / jal / lw $4,sym / #nop'). Retail's post-call reload is $a1 ('lui a1 / lw a1' AFTER a plain nop slot), so
// retail cannot fill the slot and that is the whole 4-byte/2-insn gap plus the mirror. Measured dead in round 711:
// splitting the call result into an 's32 nMaterial' local stored through the global before 'pActor = g_FieldScriptVMCurActor'
// - byte-identical (82.51 / 656 / 164), the reload pseudo still coalesces with the argument. The lever is the one below
// (v0/a0 coalescing of a post-call reload with its own call argument), and three rounds of shapes have not moved it.
// Round 731: re-measured unchanged at 82.51% / 656 bytes / 164 insns (retail 664 / 166; .s 167 lines), 177 differing lines. One new reading of the mirror from this dump: retail's post-call block allocates the &normals[0] address pseudo (`addiu a0,sp,24`) to $a0 and the pActor reload to $a1 even though the reload is born FIRST in RTL, so the pair is not birth order in that block; lever a-mirrored-caller-saved-pair-inside-one-block-is-local-allocs-qty-order applies and says the handle is the loser's live range, which three rounds have already overshot. No new shapes tried: rounds 653/662/682/702/711 measured eleven.
// Round 756 redo lane: re-measured live at 82.51% / 656 bytes / 164 insns (retail 664 / 166), unchanged. twin_for.py finds no twin for this stub. m2c_draft.sh independently produces the same structure but with THREE &g_FieldActors[g_FieldCurActorIndex] base forms and retail's t0/t1/t2 store order - the shape rounds 662 and 702 already measured at 81.43-81.76 (668 bytes / 167 insns, one over retail), so the 8 missing bytes are not a missing base form. atfree.py reports every symbol access in this stub is the reachable lw $d,%lo(sym)($d) form (0 of 2 stubs unmatchable), so this is not the $at / assembler-expansion wall. No new shapes measured this round: the residual is still the a0/a1 mirror plus the jal-delay-slot fill, and eleven shapes are on record above.
// PARK round 762: 81.73% / 664 bytes / 166 insns = RETAIL'S EXACT SIZE (the old park was 82.51 / 656 / 164,
// which is 8 bytes SHORT and could never have linked). The 8 bytes were TWO residuals, both now closed:
//   (1) the missing third `g_FieldActors` base form. Retail reloads it once per matrix pair because storing
//       through the pointer can alias the global; the old body formed it twice, and its t[2] pair came out
//       BEFORE t[1]. Fixed by a third `pFieldActor = (FieldActor*)(offset + (s32)g_FieldActors);`
//       (rounds 662/702 measured that alone at 668 / 167 - one instruction over, because of (2)).
//   (2) THE MISSING INSTRUCTION WAS THE `nop` AFTER THE curTriNormal.vz LOAD, not a jal slot. Retail's vz
//       load goes into a FREE register (`lw v1,8(v0)`) and its store is sunk past the g_FieldCurActorIndex
//       chain; our body loaded into the dying address register (`lw $2,8($2)`), so the store was the very
//       next instruction and the mips1 load-use hazard cost a `#nop`. The handle is to give the store an
//       independent instruction to sit behind: read vz into its own `s32 nVz` local BEFORE the do-while
//       barrier and store it AFTER `offset = ...`. That emits `lw $5,8($2) / <index chain> / sw $5,88($4)`
//       - retail's shape - and the nop goes: 668 -> 664, 167 -> 166.
// So the instruction multiset, the store order (0x50/0x54/0x58 then t[0]/t[1]/t[2]) and the size are
// retail's. The ONLY residual left is the `$a0`/`$a1` MIRROR of the post-call block (retail: the reload of
// g_FieldScriptVMCurActor in `$a1` and `&normals[0]` in `$a0`; this body the mirror), plus one
// `addiu a2,sp,88` vs `nop` placement. That pair is what rounds 653/662/682/702/711/731/756 could not move:
// lever a-mirrored-caller-saved-pair-inside-one-block-is-local-allocs-qty-order says the handle is the
// loser's live range, and the loser here is the reload, whose range is the whole tail.
// Round 759's lever an-in-place-redefinition-of-the-argument-pseudo-is-what-moves-a-tN-hand-out does NOT
// apply here: it moves an ARGUMENT pseudo's hand-out, while both members of this pair are born after the
// call (the reload first, and it still takes `$a0`), and giving pActor an in-place definition before the
// call as its own argument was measured dead in round 653 (80.18 - it forces pActor into a callee-saved
// register across the call). Round 762 also measured dead on the 664-byte body: dropping the do-while
// barrier (cc1 CSEs the third base form away, back to 656 / 164 / 79.78), and reading vz into an `s32`
// local with the barrier between the vy pair and the read (store cannot sink past the index chain, 668).
// NEXT STEP for whoever picks this up: only the a0/a1 mirror is left, and -dg on the two qtys is the one
// experiment not on record for THIS body shape.
// Round 765: un-parked and re-measured 81.73% / 664 bytes / 166 insns = retail's exact size, unchanged
// (3 scored runs, no new best). Measured dead this round: the realistic `normals[pActor->walkmeshId].vx`
// subscript in place of the three cast sums - 81.58% at the same 664 / 166, so the cast sum is not what
// pins the tie; the array form only re-mirrors the base and index operands.
// NEW READING OF THE MIRROR, from this round's dump: it is NOT confined to the tail block - the LOOP block has it too. Retail's loop tail is 'lui v1,%hi(CurActor); lw v1; sll a0,s0,1; addu a0,a0,v1; sh v0,8(a0)' (actor in $v1, index in $a0); this body emits 'sll $3,$16,1; lw $5,CurActor; addu $3,$3,$5' (index in $v1, actor in $a1). So the a0/a1 mirror the seven earlier rounds chased in the tail is the same per-block hand-out difference showing up one block earlier, and no tail-only spelling can move it. Lever a-mirrored-caller-saved-pair-inside-one-block-is-local-allocs-qty-order applies to both blocks; park on the tie.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/field/nonmatchings/main/misc6", func_8009E574);
#else
void func_8009E574(s32 nX, s32 nY) {
    VECTOR normals[4];
    SVECTOR points[4];
    ActorData* pActor;
    SpriteData* pSprite;
    int i;
    FieldActor* pFieldActor;
    s16 nWalkY;
    s32 nVz;
    s32 offset;

    pSprite = g_FieldActors[g_FieldCurActorIndex].pSpriteData;
    for (i = 0; i < g_FieldWalkmeshTriCount - 1; i++) {
        g_FieldScriptVMCurActor->walkmeshTriIds[i] = func_8007B1C4(nX, nY, i, &points[i], &normals[i]);
    }
    g_FieldScriptVMCurActor->curWalkmeshTriMaterial = FieldActorGetWalkmeshTriMaterial(g_FieldScriptVMCurActor);
    pActor = g_FieldScriptVMCurActor;
    pActor->curTriNormal.vx = ((VECTOR*)(pActor->walkmeshId * sizeof(VECTOR) + (u32)normals))->vx;
    pActor->curTriNormal.vy = ((VECTOR*)(pActor->walkmeshId * sizeof(VECTOR) + (u32)normals))->vy;
    nVz = ((VECTOR*)(pActor->walkmeshId * sizeof(VECTOR) + (u32)normals))->vz;
    do {
    } while (0);
    offset = g_FieldCurActorIndex * sizeof(FieldActor);
    pActor->curTriNormal.vz = nVz;
    pFieldActor = (FieldActor*)(offset + (s32)g_FieldActors);
    pFieldActor->transformMatrix.t[0] = nX;
    pFieldActor->childMatrix.t[0] = nX;
    nWalkY = points[pActor->walkmeshId].vy;
    pFieldActor = (FieldActor*)(offset + (s32)g_FieldActors);
    pFieldActor->transformMatrix.t[1] = nWalkY;
    pFieldActor->childMatrix.t[1] = nWalkY;
    pFieldActor = (FieldActor*)(offset + (s32)g_FieldActors);
    pFieldActor->transformMatrix.t[2] = nY;
    pFieldActor->childMatrix.t[2] = nY;
    pSprite->groundY = points[pActor->walkmeshId].vy;
    pActor->position.vx = nX << 16;
    pActor->position.vz = nY << 16;
    pActor->position.vy = points[pActor->walkmeshId].vy << 16;
    pActor->curYPos = points[pActor->walkmeshId].vy;
    pSprite->position.x = pActor->position.vx;
    pSprite->position.y = pActor->position.vy;
    pSprite->position.z = pActor->position.vz;
    pActor->move.vx = 0;
    pActor->move.vy = 0;
    pActor->move.vz = 0;
    pActor->moveModified.vx = 0;
    pActor->moveModified.vy = 0;
    pActor->moveModified.vz = 0;
    pActor->moveStep.vx = 0;
    pActor->moveStep.vy = 0;
    pActor->moveStep.vz = 0;
    pActor->positionOffset.vy = 0;
    pActor->positionOffset.vx = 0;
    pActor->positionOffset.vz = 0;
    pSprite->step.x = 0;
    pSprite->step.y = 0;
    pSprite->step.z = 0;
    pActor->fallSpeed = 0;
    pActor->scriptYPos = 0;
    pActor->curYPos = pActor->position.vy >> 16;
    pActor->scriptFlags.flags = (pActor->scriptFlags.flags & ~0x40000) | 0x400000;
}
#endif





















// Writes the actor's Y position (fixed point) and the cached short copies
void FieldScriptSetActorYPosition(short nY) {
    u8 unused[0x18]; // original has an unused stack slot; reproduces the frame

    g_FieldScriptVMCurActor->position.vy = nY * 0x10000;
    g_FieldScriptVMCurActor->scriptYPos = nY;
    g_FieldScriptVMCurActor->curYPos = nY;
}

void FieldScriptVMHandlerSetActorCollisionSize(void) {
    unsigned char width;
    unsigned char zWidth;
    unsigned char height;
    unsigned char solidRange;

    width = SCRIPT_READ_U8_REL(1);
    if (width) {
        g_FieldScriptVMCurActor->width = width * 2;
    }
    
    zWidth = SCRIPT_READ_U8_REL(2);
    if (zWidth) {
        g_FieldScriptVMCurActor->zWidth = zWidth * 2;
    }
    
    height = SCRIPT_READ_U8_REL(3);
    if (height) {
        g_FieldScriptVMCurActor->height = height * 2;
    }
    
    solidRange = SCRIPT_READ_U8_REL(4);
    if (solidRange) {
        g_FieldScriptVMCurActor->solidRange = SCRIPT_READ_U8_REL(4) * 2;
    }
    
    g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
}

void FieldScriptVMHandlerSnapshotIndirectArguments(void) {
    if (!g_FieldScriptVMCurActor->flags12C_0xD) {
        g_FieldScriptVMCurActor->pScriptArgs = HeapAlloc(sizeof(FieldScriptArgs), 0x0);
    }
    g_FieldScriptVMCurActor->flags12C_0xD = 1;
    g_FieldScriptVMCurActor->pScriptArgs->arg1 = FieldScriptArgument1(1, SCRIPT_READ_U8_REL(0x11));
    g_FieldScriptVMCurActor->pScriptArgs->arg2 = FieldScriptArgument2(3, SCRIPT_READ_U8_REL(0x11));
    g_FieldScriptVMCurActor->pScriptArgs->arg3 = FieldScriptArgument3(5, SCRIPT_READ_U8_REL(0x11));
    g_FieldScriptVMCurActor->pScriptArgs->arg4 = FieldScriptArgument4(7, SCRIPT_READ_U8_REL(0x11));
    g_FieldScriptVMCurActor->pScriptArgs->arg5 = FieldScriptArgument5(9, SCRIPT_READ_U8_REL(0x11));
    g_FieldScriptVMCurActor->pScriptArgs->arg6 = FieldScriptArgument6(0xB, SCRIPT_READ_U8_REL(0x11));
    g_FieldScriptVMCurActor->pScriptArgs->arg7 = FieldScriptArgument7(0xD, SCRIPT_READ_U8_REL(0x11));
    g_FieldScriptVMCurActor->pScriptArgs->arg8 = FieldScriptArgument8(0xF, SCRIPT_READ_U8_REL(0x11));
    g_FieldScriptVMCurActor->scriptInstructionPointer += 0x12;
}

// -1: Actor has a script slot occupied w/ target ID
//  0: Actor has no script slot w/ target ID
int FieldActorGetScriptStatus(ActorData* pActor, int targetId) {
    int i;

    for (i = 0; i < ACTOR_MAX_NUM_SCRIPTS; i++) {
        if (targetId == pActor->scripts[i].scriptId) {
            return ACTOR_SCRIPT_EXISTS;
        }
    }
    return 0;
}

void FieldScriptVMHandlerStartActorScript(void) {
    ActorData* pActor;
    int actorIndex;
    int i;
    int curScriptId;

    if (FieldScriptVMGetActorIndex(1) != ACTOR_ID_INVALID) {
        actorIndex = FieldScriptVMGetActorIndex(1);
        pActor = g_FieldActors[actorIndex].pActorData;
        if (pActor->flags & ACTOR_SCRIPT_FLAG_EXCLUDE_ROUTINE) {
            curScriptId = g_FieldScriptVMCurActor->curScriptIndex;
            g_FieldScriptVMCurActor->scripts[curScriptId].state = SCRIPT_STATE_IDLE;
            pActor->scripts[g_FieldScriptVMCurActor->waitScriptIndex].isInUse = 0;
        } else if (FieldActorGetScriptStatus(pActor, SCRIPT_READ_U8_REL(2) & 0x1F) != ACTOR_SCRIPT_EXISTS) {
            for (i = 0; i < ACTOR_MAX_NUM_SCRIPTS; i++) {
                if (pActor->scripts[i].flags_0x12 != ACTOR_SCRIPT_PRIORITY_NONE || pActor->scripts[i].isInUse) {
                    continue;
                }
                
                pActor->scripts[i].currentIP = FieldScriptGetBytecodeOffset(actorIndex, SCRIPT_READ_U8_REL(2) & 0x1F);
                pActor->scripts[i].flags_0x12 = SCRIPT_READ_U8_REL(2) >> 0x5;
                pActor->scripts[i].scriptId = SCRIPT_READ_U8_REL(2) & 0x1F;
                g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
                return;
            }
            return;
        }
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptVMHandlerStartActorScriptAndWait(void) {
    ActorData* pActor;
    int actorIndex;
    int i;

    if (FieldScriptVMGetActorIndex(1) == ACTOR_ID_INVALID) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
        return;
    }
    
    actorIndex = FieldScriptVMGetActorIndex(1);
    pActor = g_FieldActors[actorIndex].pActorData;
    if (pActor->flags & ACTOR_SCRIPT_FLAG_EXCLUDE_ROUTINE) {
        g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].state = SCRIPT_STATE_IDLE;
        pActor->scripts[g_FieldScriptVMCurActor->waitScriptIndex].isInUse = 0;
    } else {
        switch (g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].state) {
        case SCRIPT_STATE_IDLE:
            if (FieldActorGetScriptStatus(pActor, SCRIPT_READ_U8_REL(2) & 0x1F) == ACTOR_SCRIPT_EXISTS) {
                break;
            }
            
            for (i = 0; i < ACTOR_MAX_NUM_SCRIPTS; i++) {
                if (pActor->scripts[i].flags_0x12 != ACTOR_SCRIPT_PRIORITY_NONE || pActor->scripts[i].isInUse) {
                    continue;
                }
                pActor->scripts[i].currentIP = FieldScriptGetBytecodeOffset(actorIndex, SCRIPT_READ_U8_REL(2) & 0x1F);
                pActor->scripts[i].flags_0x12 = SCRIPT_READ_U8_REL(2) >> 5;
                pActor->scripts[g_FieldScriptVMCurActor->waitScriptIndex].isInUse = 1;
                pActor->scripts[i].scriptId = SCRIPT_READ_U8_REL(2) & 0x1F;
                g_FieldScriptVMCurActor->waitScriptIndex = i;
                g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].state = 1;
                break;
            }
            return;
        case 1:
            if ((pActor->curScriptIndex == g_FieldScriptVMCurActor->waitScriptIndex) || pActor->scripts[g_FieldScriptVMCurActor->waitScriptIndex].flags_0x12 == ACTOR_SCRIPT_PRIORITY_NONE) {
                g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
                g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].state = SCRIPT_STATE_IDLE;
                pActor->scripts[g_FieldScriptVMCurActor->waitScriptIndex].isInUse = 0;
            } else {
                g_FieldScriptVMStopFlag = g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].state;
            }
            return;
        default:
            return;
        }
    }
    
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptVMHandlerStartActorScriptAndWait2(void) {
    ActorData* pActor;
    s32 actorIndex;
    int i;

    if (FieldScriptVMGetActorIndex(1) == ACTOR_ID_INVALID) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
        return;
    }
    
    actorIndex = FieldScriptVMGetActorIndex(1);
    pActor = g_FieldActors[actorIndex].pActorData;
    if (pActor->flags & ACTOR_SCRIPT_FLAG_EXCLUDE_ROUTINE) {
        g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].state = SCRIPT_STATE_IDLE;
        pActor->scripts[g_FieldScriptVMCurActor->waitScriptIndex].isInUse = 0;
    } else {
        switch (g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].state) {
        case SCRIPT_STATE_IDLE:
            if (FieldActorGetScriptStatus(pActor, SCRIPT_READ_U8_REL(2) & 0x1F) == ACTOR_SCRIPT_EXISTS) {
                g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
                break;
            }
            
            for (i = 0; i < ACTOR_MAX_NUM_SCRIPTS; i++) {
                if (pActor->scripts[i].flags_0x12 != ACTOR_SCRIPT_PRIORITY_NONE || pActor->scripts[i].isInUse) {
                    continue;
                }
                pActor->scripts[i].currentIP = FieldScriptGetBytecodeOffset(actorIndex, SCRIPT_READ_U8_REL(2) & 0x1F);
                pActor->scripts[i].flags_0x12 = SCRIPT_READ_U8_REL(2) >> 5;
                pActor->scripts[g_FieldScriptVMCurActor->waitScriptIndex].isInUse = 1;
                g_FieldScriptVMCurActor->waitScriptIndex = i;
                g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].state = 1;
                pActor->scripts[i].scriptId = SCRIPT_READ_U8_REL(2) & 0x1F;
                return;
            }
            break;
        case 1:
            if ((pActor->curScriptIndex == g_FieldScriptVMCurActor->waitScriptIndex) || pActor->scripts[g_FieldScriptVMCurActor->waitScriptIndex].flags_0x12 == ACTOR_SCRIPT_PRIORITY_NONE) {
                g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].state = 2;
                return;
            }
            g_FieldScriptVMStopFlag = 1;
            break;
        case 2:
            if (pActor->scripts[g_FieldScriptVMCurActor->waitScriptIndex].flags_0x12 == ACTOR_SCRIPT_PRIORITY_NONE) {
                g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].state = SCRIPT_STATE_IDLE;
                pActor->scripts[g_FieldScriptVMCurActor->waitScriptIndex].isInUse = 0;
                g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
                return;
            }
            g_FieldScriptVMStopFlag = 1;
            break;
        }
        return;
    }
    
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

// Randomize X rotation
void FieldScriptVMHandlerRandomizeActorXRotation(void) {
    int nRotation;
    
    nRotation = g_FieldScriptVMCurActor->rotation.vy;
    g_FieldScriptVMCurActor->frameCounter++;
    if (!(g_FieldScriptVMCurActor->frameCounter & 0xF)) {
        if (!(rand() & 0x1)) {
            nRotation = PSX_ANGLE(g_FieldScriptVMCurActor->rotation.vy + PSX_DEGREES(45));
        } else {
            nRotation = PSX_ANGLE(g_FieldScriptVMCurActor->rotation.vy - PSX_DEGREES(45));
        }
    }
    g_FieldScriptVMStopFlag = 1;
    g_FieldScriptVMCurActor->rotation.vx = nRotation;
    g_FieldScriptVMCurActor->scriptInstructionPointer++;
}

void FieldScriptVMHandlerRandomizeActorXRotation2(void) {
    short nSpecialRotation;
    int nRotation;
    int nRand;
    int nDeltaRotation;
    int delta;

    nRotation = g_FieldScriptVMCurActor->rotation.vy;
    g_FieldScriptVMCurActor->frameCounter++;
    if (!(g_FieldScriptVMCurActor->frameCounter & 0xF)) {
        nRand = rand();
        if (nRand & 0x30) {
            nSpecialRotation = g_FieldScriptVMCurActor->rotation.vy | ~0x7FFF;
            nRotation = nSpecialRotation;
            g_FieldScriptVMCurActor->rotation.vy = nSpecialRotation;
        } else {
            delta = PSX_DEGREES(45);
            if (!(nRand & 1)) {
                nDeltaRotation = g_FieldScriptVMCurActor->rotation.vy + delta;
            } else {
                nDeltaRotation = g_FieldScriptVMCurActor->rotation.vy - delta;
            }
            nRotation = PSX_ANGLE(nDeltaRotation);
        }
    }
    g_FieldScriptVMStopFlag = 1;
    g_FieldScriptVMCurActor->rotation.vx = nRotation;
    g_FieldScriptVMCurActor->scriptInstructionPointer++;
}

void FieldScriptVMHandlerStartEncounter(void) {
    unsigned short nStoredIP = g_FieldScriptVMCurActor->scriptInstructionPointer;
    FieldScriptVMHandlerCheckActorInteraction(); // Do Encounter
    g_FieldScriptVMStopFlag = 1;
    g_FieldScriptVMCurActor->scriptInstructionPointer = nStoredIP;
}


// Per-frame confirm/release check for the actor the party is standing at: finds a
// free textbox, bumps the encounter hold counter, arms the message state and turns
// the actor to the d-pad direction (relative to the camera). Called by
// FieldScriptVMHandlerStartEncounter, which undoes the trailer's IP advance.
// The talk repeat timer is g_FieldTalkShorts[1]: the tests read it signed through
// D_800B2342, the decrement goes through the array so the address is formed once.
void FieldScriptVMHandlerCheckActorInteraction(void) {
    // Retail's frame is 0x60 and stores nothing but $ra.
    u8 pad[0x48];
    u16 nAngle;
    s32 nTextBoxIndex;
    s32 nInputFree;
    s32 nSavedMessageState;
    ActorData* pActor;

    nAngle = 0;
    if (g_FieldScriptVMCurActor->scriptFlags.flags & FIELD_SCRIPT_FLAG_PLAYER_ACTOR) {
        for (nTextBoxIndex = 0; nTextBoxIndex < FIELD_TEXTBOX_COUNT; nTextBoxIndex++) {
            if (g_FieldTextBoxes[nTextBoxIndex].cursor.visibility == 0) {
                break;
            }
        }
        nInputFree = -(nTextBoxIndex == FIELD_TEXTBOX_COUNT);
        if (nInputFree == -1 && g_FieldControl.isRandomEncountersEnabled == 0) {
            if ((g_FieldP1ButtonsPressed >> 12) != 0) {
                FieldUpdateRandomSkinSelection();
            }
            g_FieldPlayerInputEnabled = 1;
            if (g_FieldScriptVMCurActor->curWalkmeshTriMaterial & 0x400000) {
                if (g_FieldScriptVMCurActor->prevPosition.x == ((s16*)&g_FieldScriptVMCurActor->position.vx)[1]
                    && g_FieldScriptVMCurActor->prevPosition.y == ((s16*)&g_FieldScriptVMCurActor->position.vy)[1]
                    && g_FieldScriptVMCurActor->prevPosition.z == ((s16*)&g_FieldScriptVMCurActor->position.vz)[1]) {
                    g_FieldTalkIdleFrames++;
                }
            } else {
                g_FieldTalkIdleFrames = 0;
            }
            if (g_FieldTalkIdleFrames > FIELD_ENCOUNTER_HOLD_FRAMES) {
                g_FieldTalkIdleFrames = FIELD_ENCOUNTER_HOLD_FRAMES;
                if ((g_FieldP1ButtonsPressed & 0x80)
                    && !(g_FieldScriptVMCurActor->scriptFlags.flags & 0x1800)
                    && g_FieldRequestCode == FIELD_REQUEST_CODE_NONE) {
                    goto confirm;
                }
            }
            if (g_Unknown_800B2344 != 0) {
                goto talk;
            }
            if (!(g_FieldP1ButtonsReleased & 0x80)
                || (g_FieldScriptVMCurActor->scriptFlags.flags & 0x1800)
                || (g_FieldScriptVMCurActor->curWalkmeshTriMaterial & 0x400000)
                || g_FieldRequestCode != FIELD_REQUEST_CODE_NONE) {
                goto buttons;
            }
        confirm:
            if (!FieldActorTestMaterialScriptMask(g_FieldScriptVMCurActor)) {
                *(volatile u32*)&g_FieldScriptVMCurActor->scriptFlags.flags |= 0x800;
                D_800ADB28 = g_FieldSpriteUpdateIndex;
            }
            goto buttons;
        talk:
            if ((g_FieldP1ButtonsReleased & 0x80) && D_800B2342 == 0
                && g_FieldRequestCode == FIELD_REQUEST_CODE_NONE
                && !FieldActorTestMaterialScriptMask(g_FieldScriptVMCurActor)) {
                pActor = g_FieldScriptVMCurActor;
                *(volatile u32*)&pActor->scriptFlags.flags |= 0x800;
                nSavedMessageState = g_FieldSpriteUpdateIndex;
                *(volatile s16*)&pActor->curAnimationId = 0xFF;
                D_800ADB28 = nSavedMessageState;
                D_800B2342 = g_FieldTalkShorts[0];
            }
            if (D_800B2342 != 0) {
                g_FieldTalkShorts[1]--;
            }
        buttons:
            if (g_FieldAlternatePadAngles == 0) {
                nAngle = D_800ADF68[(g_FieldP1ButtonsPressed >> 12) ^ 0xF];
            } else {
                nAngle = D_800ADF88[(g_FieldP1ButtonsPressed >> 12) ^ 0xF];
            }
            if (!(nAngle & 0x8000)) {
                s32 nCameraAngle = g_CamInterpolation.targetAngleY;

                nAngle = (nAngle - nCameraAngle) & FIELD_ANGLE_MASK;
            }
            g_FieldScriptVMCurActor->rotation.vx = nAngle;
        } else {
            g_FieldScriptVMCurActor->rotation.vx = nAngle | 0x8000;
        }
    } else if (g_FieldPartyMoveStepRan == 0) {
        g_FieldScriptVMCurActor->scriptFlags.flags |= 0x1000000;
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer++;
}

int FieldCharacterIdToPartyId(int characterId) {
    int i;

    if (characterId == CHARACTER_ID_NONE) {
        return -1;
    }
    
    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (g_GamePartyMembers[i] == CHARACTER_ID_NONE)
            return -1;
        
        if (g_GamePartyMembers[i] == characterId) {
            return i;
        }
    }

    return -1;
}

// Screened 36 variants (2.7.2 / cdk / 2.6.0 x -O1/-O2/-O3 x -G4/-G8): best is
// 90.86% here, cdk 87.35%, 2.6.0 90.86% - the 0x7C store's sll/sra pair is left.
// Also tried: the two-return shape `if (SCRIPT_READ_U8(0) == 0xFF) { ...body...;
// return 0; } return 0;` reproduces retail's `bne`-to-shared-epilogue and the exact
// 0x20 frame (90.25%, 320/324 bytes). Only the 0x7C store's sll/sra pair is left;
// gcc folds it because it can prove `((x + 4) & 7) << 9` fits in 13 bits (tried
// s32 nAngle, an `nAngle << 16 >> 16` temp, and reading 0x56 back).
// 90.86% (316 of 324 bytes): frame (0x20 with ra/s2/s1/s0), the `sll s0; sra s0`
// of nX in the 2nd call's delay slot, both call orders and the rotation value are
// right. `s16 nAngle` and `s32 nX` with an explicit (s16) cast on the call are
// what fix those; `s16 nRotation` instead CSEs the 0x8000 constant into $s0, so
// nRotation stays s32. Remaining 8 bytes: (a) the original emits
// `sll a0,a1,16; sra v0,a0,16` for the 0x7C store and shares the sll with the
// 0x60 store, i.e. nAngle is sign-extended because it is a narrow variable;
// gcc folds the conversion away here (and then re-emits a lone `sll` for 0x60),
// it only keeps the pair when the 0x60 store comes first, which then puts the
// three stores in the wrong order (88.83%, 320 bytes); (b) the original keeps
// `addu v0,zero,zero` in the bne delay slot, i.e. it has two `return 0` sites
// that gcc merged into a shared epilogue; a single trailing return puts it after
// the rotation stores and an if/else doubles it into a `j` (90.25%, 320 bytes).
// Also tried: reading 0x7C back through g_Scene.sceneAngle.vy (folded), a named
// s32 fixed-point temp (folded), `unk7C = nAngle` with s16 nAngle (folded).
// Re-measured this round (do not repeat):
// - `(s16)nAngle` on the vy/0x7C stores and `nAngle << 16 >> 16` inline both fold
//   to a lone `sll` (same 316 bytes); a named s32 fixed-point temp folds too AND
//   grows the frame to 0x28 (320 bytes, 90.12).
// - cc1_probe on the store group alone: the `sll a0; sra v0` pair DOES appear when
//   the angle has a single assignment, but every spelling that carries it through
//   the `if (nAngleByte == 0xFF)` join folds `(a << 16) >> 16` back to `a` (three
//   variants). So the missing sra is the phi letting cc1 bound the value, not the
//   store spelling.
// - the two-return shape measured: 320 bytes at 90.25 and it adds a `j` retail does
//   not have (retail's last store falls through into the epilogue), so the
//   one-return body below is the better park.
// - residual (b) `addu v0,zero,zero` in the bne delay slot: reorg fills that slot
//   with the `sll` here; the constant lands at the end of the rotation stores.
// BEST 90.86%, 316 of retail's 324 bytes (79 vs 81 insns). Both missing insns are one
// cause: retail keeps the return value 0 live in $v0 from the top of the function, so
// (a) the 'bne' delay slot holds 'addu v0,zero,zero' and (b) the angle had to be
// allocated to $a1, which is what makes the 0x7C store's 'sll a0,a1,16; sra v0,a0,16'
// possible at all. cc1 folds the constant 0 into the epilogue, so $v0 is free for the
// phi and the angle lands in it instead ('sll v0,v0,9'), which also frees the sra.
// Measured this round (do not repeat):
// - 'if (READ_U8(0) != 0xFF) return 0; body; return 0;' (early return first): 89.57%,
//   320 bytes / 80 insns - cc1 inverts it to 'beq ... ; j epilogue; move v0,zero'.
// - 's32 nResult = 0; if (...) {body} return nResult;': identical to the park (316) -
//   cc1 folds nResult to the constant, so the move is still not hoisted.
// Round 492 re-measured 90.86%, 316 bytes / 79 insns against retail's 324 / 81. The whole residual is ONE register tie with two consequences: retail has the return value 0 in $v0 and the CurActor pointer in $a0 ('addu v0,zero,zero' after the rotation join, then 'lui a0,%hi(CurActor); lw a0'), so the trailing three rotation stores are 'move v1,a1; sh v1,260(a0) x3'; this body has CurActor in $v0 and the rotation in $a0, so its 'move v0,zero' lands after the stores. Knock-on, the 0x56/0x7C/0x60 angle group: retail emits 'sll a0,a1,0x10; sra v0,a0,0x10; sh a1,86(at); sw v0,124(at); sw a0,96(at)' (truncate-then-sign-extend shared with the <<16 store) where this body folds it to 'sh v0,86(at); sw v0,124(at); sll v0,v0,0x10; sw v0,96(at)' - the 2 missing insns. So the missing sra and the v0 assignment position are the same cause, and it is the allocator, not the spelling.
// Round 505 (re-measured 90.86%, 316 of retail's 324 bytes, 79 vs 81 insns). The two missing insns are (a) the 0x7C store's 'sra v0,a0,0x10' and (b) the rotation group's 'move v1,a1'. (a) is a TYPE fact, not a spelling: a genuine s16-to-s32 conversion is folded away because cc1 knows the angle is 0..0xE00 ('((b+4)&7)<<9'), so no cast on the u_long sceneAngleYTarget emits the sra; retail's field must be a SIGNED word fed by an angle whose range cc1 did not know. Also measured: 's32 nAngleFixed = nAngle << 16;' then YTarget = nAngleFixed >> 16 and Current = nAngleFixed folds back to this body and adds a stack slot (90.74%, 320-byte frame). (b) is the register tie the earlier note describes (retail: return 0 in v0, CurActor in a0, angle+rotation in a1).
// Round 505 also measured: YTarget = g_Scene.sceneAngle.vy (a store-to-load forward of the s16 field) emits no sra either - cc1 forwards the SImode value unchanged.
// Round 629: re-measured the park at 90.86% (316 / 324, 79 / 81). The whole residual is now
// visible in one row group: retail stores the angle group as 'sll a1,v0,9; sll a0,a1,16;
// sra v0,a0,16; sh a1,86; sw v0,124; sw a0,96' - i.e. it spends sll+sra to sign-extend for the
// s32 sceneAngleYTarget - while cc1 folds the extension away because the angle is '((b+4)&7)<<9'
// whose range it knows, giving 'sh v0,86; sw v0,124; sll v0,v0,16; sw v0,96'. Re-measured and
// worse this round: 's32 nAngleFixed; ... nAngleFixed = nAngle << 16; YTarget = nAngleFixed >> 16;
// Current = nAngleFixed;' (the local declared at the top, assigned as its own statement so it
// stays in a register) = 90.74%, 316 bytes, 79 insns, 56 differing lines - the same fold, plus
// more reordering. So the extension cannot be forced from an s16 angle: it needs a value whose
// 16-bit range cc1 does not know, and both arms of the ternary are '((x & 7) << 9)'.
// Also unchanged and still open: the rotation group's 'move v1,a1' (retail copies the angle to
// v1 before the three rotation stores) and the tie that puts the angle in v0 here, a1 in retail.
// Round 648 (redo lane; best still this body, 90.86%, 316 / 324, 79 / 81 insns). The function is
// ONE missing reorg fill: retail's trailing 'addu v0,zero,zero' sits in the guard 'bne' delay slot
// with its '.L8009FB7C' label on the epilogue, so the body path keeps its own copy of the set.
// Measured and rejected this round:
// - '} else { return 0; } return 0;' = 90.86, 316 / 79: cc1 merges the two identical return
//   blocks, so there is one set and nothing to copy into the slot.
// - 'return 0;' INSIDE the if body + trailing 'return 0;' = 90.25, 320 / 80: this one does keep
//   two sets (matching retail's count) but block B keeps its set, so block A needs a 'j' to reach
//   the shared epilogue - retail's shape needs reorg to move block B's set into the delay slot,
//   and it does not: the label stays on the set and the body path gets the 'j'.
// - ground truth for that fill, in this same preset: misc8 FieldActorGetWalkmeshTriMaterial and
//   FieldCheckActorInZone2D both start 'bnez/bnez v0,<epilogue>' + 'addu v0,zero,zero' - but both
//   have exactly ONE early 'return 0;' and a final return of a VALUE, so no return block is shared.
// - 's32 nAngle' + 'YTarget = (s16)nAngle' = 90.74 with a 0x28 frame: cc1 folds the narrowing
//   cast at tree level (the angle's range is known), so the sra cannot be forced this way either;
//   's32 nAngle' + the nAngleFixed local = 90.74, 0x28 frame, same fold. Only 's16 nAngle' keeps
//   retail's 0x20 frame.
// Round 668 (best still this body, 90.86%, 316 / 324, 79 / 81). Three corrections to the
// "type fact / allocator" readings above, all measured, none of them a match:
// - THE sra IS REACHABLE, it is STATEMENT ORDER, not a type fact: with 's32 nAngleFixed;'
//   declared and 'nAngleFixed = nAngle << 16;' as its own statement BEFORE the vy store, the
//   sceneAngleCurrent store placed BEFORE sceneAngleYTarget, and YTarget = nAngleFixed >> 16,
//   cc1 keeps retail's 'sll' + 'sra' pair (320 bytes / 80 insns, 89.38, 45 differing lines).
//   Retail stores YTarget first, so that order cannot be taken as-is: with the stores in
//   retail's order the same local folds the sra away and the frame grows to 0x28 (90.74, 316).
//   So the extension DOES survive combine whenever the shift and its >>16 are separated by a
//   store - it is lifetime, and the operand order that would let us have both is retail's.
// - the implicit in-body 'return 0;' (body ends 'return 0;', then the trailing 'return 0;')
//   DOES put the body's 'move v0,zero' at the top of the rotation block, exactly where retail
//   has 'addu v0,zero,zero' - but cc1 then closes the body block with an explicit
//   'j <trampoline>' and puts the third 'sh' in that j's delay slot, which retail does not have
//   (320 bytes / 80 / 90.25, 38 differing lines). Retail's two sets need the body block to FALL
//   THROUGH into the guard's trampoline; cc1 2.7.2 never emits that fall-through.
//   Still unpaired and still open: the 0x7C 'sra' pair above and the rotation group's
//   'move v1,a1' (retail copies the rotation value to v1 before its three halfword stores).
// Round 688: re-measured 90.86% (316 / 324 bytes, 79 / 81 insns); 3 scored runs, no new best.
// One new datapoint: a named `s32 nAngleFixed` with the rotation-byte read hoisted between its
// definition and the `>> 16` use DOES reach retail's 324 bytes / 81 insns (the sll/sra pair
// survives because a statement separates them, so combine cannot chain back), but cc1 keeps
// nAngle in $a0 and spills nAngleFixed, growing the frame to 0x28: 86.60%, 62 differing lines.
// So the byte count is reachable and what is left is exactly the one tie in the note above -
// retail's return-0 lives in $v0, which pushes CurActor to $a0, the angle and the rotation to
// $a1, and retail's `move v1,a1` then fills the CurActor load-delay slot where this body emits
// a `nop` (that copy and the missing `set v0,0` are the 2 insns). The park below is still best.
// Round 711: best is still 90.86% (316 / 324 bytes, 79 / 81 insns). Re-measured un-parked: 90.86 / 316 / 79, unchanged.
// NEW datapoint: two 'return 0' statements (one closing the if body, one after it) reach 320 bytes / 80 insns but
// 90.25% - cc1 gives the second return its own block and closes it with an explicit 'j' that puts the third 'sh' in
// the j delay slot, where retail has no j. Retail's TWO 'addu v0,zero,zero' (the entry bne delay slot AND the head of
// the if/else join block, BEFORE the CurActor load) is the lever 'v0-held-by-a-return-constant shape is parked, not
// spelling-fixable' (h-sched2-is-on-so-order-is-the-schedulers-not-the-sources): cc1 emits a 'return CONST' set in the
// exit block AFTER the stores, and retail's entry delay-slot copy is reorg duplicating it. That set owning $v0 is what
// pushes CurActor to $a0 and the rotation to $a1 with the 'move v1,a1' load-delay fill, so all three residuals are
// that one fact. No permuter run: below 99%.
// Round 731: re-measured 90.86% (316 / 324 bytes, 79 / 81 insns). New datapoint: the three rotation stores as ONE chained assignment ('rotation.vx = rotation.vy = rotation.vz = nRotation;') = 90.84%, byte-identical shape (so the store grouping does not move the a0/a1 tie). Cause unchanged and named: retail's two angle pseudos stay separate ('andi v0; sll a1,v0,9') where cc1 coalesces the shift result into v0, which is what hands the rotation a0 and CurActor v0 here; lever a-mirrored-caller-saved-pair-inside-one-block-is-local-allocs-qty-order and h-sched2 both say this shape is not spelling-fixable.
// Round 765: un-parked, re-measured 90.86% (316 / 324 bytes, 79 / 81 insns), 4 scored runs, no new best.
// NEW AND USEFUL: dropping the TRAILING 'return 0;' (leaving only the if-body's) is 93.27% / 316 bytes / 79 insns and its only diff at the top is the guard's delay slot going 'move v0,zero' -> 'nop' - i.e. that body is the park MINUS its one extra instruction, and it is UB (the guard path leaves $v0 untouched), so it cannot ship, but it isolates the residual exactly: retail's stream = that shape PLUS one 'set $v0,0' at the HEAD of the tail block (0x2FF60, BEFORE the 'lui/lw $a0,g_FieldScriptVMCurActor'), and the next round should look for a shape that puts a return-constant set at the head of a block that still falls through, not for the set itself.
// Measured dead this round: 'if (...) { ...body...; return 0; } else { return 0; }' = 90.25% / 320 / 80, byte-identically the round-668 two-return body (explicit 'j' trampoline with the third 'sh' in its slot).
#ifndef NON_MATCHING
INCLUDE_ASM("asm/field/nonmatchings/main/misc6", func_8009FA54);
#else
s32 func_8009FA54(s32 nInstructionOffset) {
    s32 nOffset;
    s32 nX;
    s32 nY;
    u8 nAngleByte;
    s16 nAngle;
    u8 nRotationByte;
    s32 nRotation;
    ActorData* pActor;

    if (SCRIPT_READ_U8(0) == 0xFF) {
        nOffset = nInstructionOffset * 7;
        g_FieldScriptVMCurActor->walkmeshId = SCRIPT_READ_U8(nOffset + 5);
        nX = (s16)FieldScriptReadInstructionS16(nOffset + 1);
        nY = (s16)FieldScriptReadInstructionS16(nOffset + 3);
        func_8009E574(nX, nY);

        nAngleByte = SCRIPT_READ_U8(nOffset + 6);
        nAngle = ((nAngleByte + 4) & 7) << 9;
        if (nAngleByte == 0xFF) {
            nAngle = ((FieldScriptVMGetVariableValue(8) + 4) & 7) << 9;
        }
        g_Scene.sceneAngle.vy = nAngle;
        g_Scene.sceneAngleYTarget = nAngle;
        g_Scene.sceneAngleCurrent = nAngle << 16;

        nRotationByte = SCRIPT_READ_U8(nOffset + 7);
        nRotation = ((nRotationByte - 2) & 7) << 9 | 0x8000;
        if (nRotationByte == 0xFF) {
            nRotation = ((FieldScriptVMGetVariableValue(6) - 2) & 7) << 9 | 0x8000;
        }
        pActor = g_FieldScriptVMCurActor;
        pActor->rotation.vx = nRotation;
        pActor->rotation.vy = nRotation;
        pActor->rotation.vz = nRotation;
    }
    return 0;
}
#endif












void FieldScriptVMHandlerReloadSceneMapData(void) {
    ActorData* pActor;

    g_GameSceneMapNum |= 0xC000;
    GameWaitForCdData();
    GamePartySyncSkinData();
    GamePartySyncStreamedData();
    pActor = g_FieldScriptVMCurActor;
    g_FieldSceneReloadFlags = SCRIPT_READ_U8_REL(1);
    // gcc schedules the store of the new IP after the script read only inside a block.
    do {
        pActor->scriptInstructionPointer += 2;
    } while (0);
}

extern s32 g_FieldPartyActorIndices[];
int FieldGetPartySlotByActorIndex(int actorIndex) {
    int i;

    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (g_FieldPartyActorIndices[i] == actorIndex) {
            return i;
        }
    }
    
    return 0xFF;
}

void FieldScriptPartyMemberRideGear(void) {
    int index = FieldScriptVMGetArgument(1);
    if (index >= MAX_PARTY_MEMBERS) {
        index = MAX_PARTY_MEMBERS - 1;
    }
    g_pGameState->gearRide[index] = 1;
    FieldScriptResetPartyMemberPosition(index);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptPartyMemberDisembarkGear(void) {
    int index = FieldScriptVMGetArgument(1);
    if (index >= MAX_PARTY_MEMBERS) {
        index = MAX_PARTY_MEMBERS - 1;
    }
    g_pGameState->gearRide[index] = 0;
    FieldScriptResetPartyMemberPosition(index);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptResetPartyMemberPosition(int partyMemberIndex) {
    switch (partyMemberIndex) { 
        case 0:
            FieldScriptMemoryWriteU16(FIELD_SCRIPT_VAR_PARTY_MAP(0), g_GameSceneMapNum & 0xFFF);
            FieldScriptMemoryWriteU16(FIELD_SCRIPT_VAR_PARTY_X(0), 0);
            FieldScriptMemoryWriteU16(FIELD_SCRIPT_VAR_PARTY_Z(0), 0);
            break;
        case 1:
            FieldScriptMemoryWriteU16(FIELD_SCRIPT_VAR_PARTY_MAP(1), g_GameSceneMapNum & 0xFFF);
            FieldScriptMemoryWriteU16(FIELD_SCRIPT_VAR_PARTY_X(1), 0);
            FieldScriptMemoryWriteU16(FIELD_SCRIPT_VAR_PARTY_Z(1), 0);
            break;
        case 2:
            FieldScriptMemoryWriteU16(FIELD_SCRIPT_VAR_PARTY_MAP(2), g_GameSceneMapNum & 0xFFF);
            FieldScriptMemoryWriteU16(FIELD_SCRIPT_VAR_PARTY_X(2), 0);
            FieldScriptMemoryWriteU16(FIELD_SCRIPT_VAR_PARTY_Z(2), 0);
            break;
    }
}

extern void func_800AD4D4(int partyMemberIndex);

// 99.50%: gcc puts the index in $v1, the original uses $a0 (`move a0,v0`).
void FieldScriptVMHandlerPartyMemberOnFoot(void) {
    int partyMemberIndex;

    partyMemberIndex = FieldGetPartySlotByActorIndex(g_FieldCurActorIndex);
    if (partyMemberIndex != 0xFF && g_pGameState->gearRide[partyMemberIndex] == 0) {
        func_800AD4D4(partyMemberIndex);
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer++;
}

extern void func_800ACFD0(void);

void FieldScriptVMHandlerPartyMemberInGear(void) {
    u8 index;

    index = SCRIPT_READ_U8_REL(1);
    if (g_GamePartyMembers[index] != CHARACTER_ID_NONE && g_pGameState->gearRide[index]) {
        func_800ACFD0();
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
}

// Sprite data blob (g_FieldSpriteData). This unit only uses the offset table at
// +4; each entry is a sprite offset relative to the blob itself.
typedef struct {
    /* 0x0 */ s32 unk0;
    /* 0x4 */ s32 offsets[1];
} FieldSpriteDataBlob;

extern s32 g_FieldPartyActorSlots[];

// The non-void return type is required: declared void, cc1 (reorg) moves `sll
// v0,v1,1` into the `beq nActorIndex,0xFF` delay slot instead of a `nop`.
// position is 16.16 fixed point, so halves 1 and 5 are the integer vx and vz
// that the script variables hold; no ActorData field names those halfwords.
// The slot-table pointer local is load-bearing: reading g_FieldPartyActorSlots
// inline instead is 95.63% at 620 bytes.
int FieldScriptWritePartyMemberPosition(int partyMemberIndex) {
    s32* pActorSlots;
    s32 nActorIndex;
    s32 nWalkmeshFlags;
    ActorData* pActorData;

    pActorSlots = g_FieldPartyActorSlots;
    nActorIndex = pActorSlots[partyMemberIndex];
    if (nActorIndex == ACTOR_ID_INVALID) {
        return;
    }
    pActorData = g_FieldActors[nActorIndex].pActorData;
    nWalkmeshFlags = pActorData->walkmeshId << 14;
    switch (partyMemberIndex) {
        case 0:
            FieldScriptMemoryWriteU16(FIELD_SCRIPT_VAR_PARTY_MAP(0), (g_GameSceneMapNum & 0xFFF) | nWalkmeshFlags);
            FieldScriptMemoryWriteU16(FIELD_SCRIPT_VAR_PARTY_X(0), ((s16*)&g_FieldActors[pActorSlots[0]].pActorData->position)[1]);
            FieldScriptMemoryWriteU16(FIELD_SCRIPT_VAR_PARTY_Z(0), ((s16*)&g_FieldActors[pActorSlots[0]].pActorData->position)[5]);
            break;
        case 1:
            FieldScriptMemoryWriteU16(FIELD_SCRIPT_VAR_PARTY_MAP(1), (g_GameSceneMapNum & 0xFFF) | nWalkmeshFlags);
            FieldScriptMemoryWriteU16(FIELD_SCRIPT_VAR_PARTY_X(1), ((s16*)&g_FieldActors[pActorSlots[1]].pActorData->position)[1]);
            FieldScriptMemoryWriteU16(FIELD_SCRIPT_VAR_PARTY_Z(1), ((s16*)&g_FieldActors[pActorSlots[1]].pActorData->position)[5]);
            break;
        case 2:
            FieldScriptMemoryWriteU16(FIELD_SCRIPT_VAR_PARTY_MAP(2), (g_GameSceneMapNum & 0xFFF) | nWalkmeshFlags);
            FieldScriptMemoryWriteU16(FIELD_SCRIPT_VAR_PARTY_X(2), ((s16*)&g_FieldActors[pActorSlots[2]].pActorData->position)[1]);
            FieldScriptMemoryWriteU16(FIELD_SCRIPT_VAR_PARTY_Z(2), ((s16*)&g_FieldActors[pActorSlots[2]].pActorData->position)[5]);
            break;
    }
}

void FieldScriptReadPartyMemberPosition(s32 arg0, s32* arg1, s32* arg2, s32* arg3) {
    switch (arg0) {
        case 0:
            *arg1 = FieldScriptVMGetVariableValue(FIELD_SCRIPT_VAR_PARTY_MAP(0));
            *arg2 = FieldScriptVMGetVariableValue(FIELD_SCRIPT_VAR_PARTY_X(0));
            *arg3 = FieldScriptVMGetVariableValue(FIELD_SCRIPT_VAR_PARTY_Z(0));
            break;
        case 1:
            *arg1 = FieldScriptVMGetVariableValue(FIELD_SCRIPT_VAR_PARTY_MAP(1));
            *arg2 = FieldScriptVMGetVariableValue(FIELD_SCRIPT_VAR_PARTY_X(1));
            *arg3 = FieldScriptVMGetVariableValue(FIELD_SCRIPT_VAR_PARTY_Z(1));
            break;
        case 2:
            *arg1 = FieldScriptVMGetVariableValue(FIELD_SCRIPT_VAR_PARTY_MAP(2));
            *arg2 = FieldScriptVMGetVariableValue(FIELD_SCRIPT_VAR_PARTY_X(2));
            *arg3 = FieldScriptVMGetVariableValue(FIELD_SCRIPT_VAR_PARTY_Z(2));
            break;
    }
}

extern int GameCharacterGetGearID(int characterId);
extern void FieldScriptVMHandlerSetActorModelFromSpriteIndex0(void);
extern s32 g_FieldPartyActorIndices[3];
extern s16 g_FieldWalkmeshTriCount;

void FieldScriptVMHandlerSwitchPartyLeader(void) {
    int partyIndex;
    int nFlag;
    s32 nMapData;
    s32 nX;
    s32 nY;
    FieldActor* pFieldActor;
    ActorData* pCurActor;

    pFieldActor = &g_FieldActors[g_FieldCurActorIndex];
    partyIndex = FieldScriptVMGetArgument(1);
    if (partyIndex >= MAX_PARTY_MEMBERS) {
        partyIndex = MAX_PARTY_MEMBERS - 1;
    }
    g_FieldPartyActorIndices[partyIndex] = g_FieldCurActorIndex;
    nFlag = 1;
    if (g_GamePartyMembers[partyIndex] != CHARACTER_ID_NONE &&
        GameCharacterGetGearID(g_GamePartyMembers[partyIndex]) != CHARACTER_ID_NONE) {
        FieldScriptReadPartyMemberPosition(partyIndex, &nMapData, &nX, &nY);
        pCurActor = g_FieldScriptVMCurActor;
        pCurActor->walkmeshId = (nMapData >> 14) & 3;
        if ((g_GameSceneMapNum & 0xFFF) != (nMapData & 0x3FFF)) {
            nFlag = 0;
            nX = 0;
            nY = 0;
            pCurActor->walkmeshId = 0;
        }
        if (g_pGameState->gearRide[partyIndex] != 0 || g_GamePartyMembers[partyIndex] == 7) {
            // gcc's register allocator needs this in its own block to keep nFlag in $s2
            do {
                nFlag = 0;
            } while (0);
        }
        pFieldActor->status = (pFieldActor->status & 0xF07F) | 0x200;
        func_80076AC0(g_FieldCurActorIndex, partyIndex, g_PartyDataBuffers[partyIndex], 1, 0, partyIndex, 1);
        g_FieldActors[g_FieldCurActorIndex].status &= ~ACTOR_STATUS_INVISIBLE;
        if ((g_GameSceneMapNum & 0xFFF) != (nMapData & 0x3FFF)) {
            g_FieldScriptVMCurActor->walkmeshId = 0;
        }
        func_8009E574(nX, nY);
        FieldActorApplyPositionTransform();
        g_FieldScriptVMCurActor->scriptFlags.flags = (g_FieldScriptVMCurActor->scriptFlags.flags | 0x400) & ~0x300;
        if (nFlag == 0) {
            g_FieldActors[g_FieldCurActorIndex].status |= ACTOR_STATUS_INVISIBLE;
        }
    } else {
        FieldScriptVMHandlerSetActorModelFromSpriteIndex0();
        g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
        g_FieldScriptVMCurActor->flags |= 0x800;
        return;
    }
    if (g_FieldWalkmeshTriCount - 1 < g_FieldScriptVMCurActor->walkmeshId) {
        g_FieldScriptVMCurActor->walkmeshId = 0;
    }
    g_FieldScriptVMCurActor->scriptFlags.flags |= 0x20000;
    g_FieldScriptVMCurActor->flags |= 0xC00;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

extern void FieldMatrixCopyTransform(MATRIX* pDest, MATRIX* pSrc);
extern void FieldMatrixCopyTranslation(MATRIX* pDest, MATRIX* pSrc);
// The header declares g_FieldActors `FieldActor* volatile`; Func800A0524 here reads the
// table pointer non-volatilely and through an array base, which is what makes cc1
// materialise its address as a rematerialisable value (lui %hi / lw 0(base)).
extern FieldActor* g_FieldActorTable[] __asm__("g_FieldActors");
#define g_FieldActorsPtr (g_FieldActorTable[0])

void func_800A0524(int dstActorIndex, int srcActorIndex) {
    ActorData* pDst;
    ActorData* pSrc;
    int i;

    pDst = g_FieldActorsPtr[dstActorIndex].pActorData;
    pSrc = g_FieldActorsPtr[srcActorIndex].pActorData;
    for (i = 0; i < 4; i++) {
        pDst->walkmeshTriIds[i] = pSrc->walkmeshTriIds[i];
    }
    pDst->walkmeshId = pSrc->walkmeshId;
    pDst->scriptYPos = pSrc->scriptYPos;
    pDst->curYPos = pSrc->curYPos;
    pDst->curTriNormal.vx = pSrc->curTriNormal.vx;
    pDst->curTriNormal.vy = pSrc->curTriNormal.vy;
    pDst->curTriNormal.vz = pSrc->curTriNormal.vz;
    pDst->position.vx = pSrc->position.vx;
    pDst->position.vy = pSrc->position.vy;
    pDst->position.vz = pSrc->position.vz;
    FieldMatrixCopyTransform(&g_FieldActorsPtr[dstActorIndex].transformMatrix, &g_FieldActorsPtr[srcActorIndex].transformMatrix);
    FieldMatrixCopyTranslation(&g_FieldActorsPtr[dstActorIndex].transformMatrix, &g_FieldActorsPtr[srcActorIndex].transformMatrix);
    ((SpriteData*)g_FieldActorsPtr[dstActorIndex].pSpriteData)->position.x = g_FieldActorsPtr[srcActorIndex].pActorData->position.vx;
    ((SpriteData*)g_FieldActorsPtr[dstActorIndex].pSpriteData)->position.y = g_FieldActorsPtr[srcActorIndex].pActorData->position.vy;
    ((SpriteData*)g_FieldActorsPtr[dstActorIndex].pSpriteData)->position.z = g_FieldActorsPtr[srcActorIndex].pActorData->position.vz;
}



void FieldScriptVMHandlerSetActorModelFromPartyMember(void) {
    FieldActor* pFieldActor;
    u_short nStatus;
    FieldActor* pStatusActor;
    s32 nOffset;
    int partyId;

    pFieldActor = &g_FieldActors[g_FieldCurActorIndex];
    partyId = FieldCharacterIdToPartyId(FieldPartySlotToCharacter(FieldScriptVMGetArgument(1)));
    pFieldActor->status = (pFieldActor->status & 0xF07F) | 0x200;
    if (partyId != -1) {
        func_80076AC0(g_FieldCurActorIndex, partyId, g_PartyDataBuffers[partyId], 2, 0, partyId, 1);
        // g_FieldActors is volatile: the offset plus a fresh base load is retail's
        // shape, and &g_FieldActors[i] hoists the base above the call (96.42%).
        nOffset = g_FieldCurActorIndex * sizeof(FieldActor);
        pStatusActor = (FieldActor*)(nOffset + (s32)g_FieldActors);
        nStatus = pStatusActor->status;
        D_800AFD20 = -0xC0;
        pStatusActor->status = nStatus & ~ACTOR_STATUS_INVISIBLE;
        FieldActorApplyPositionTransform();
        g_FieldScriptVMCurActor->scriptFlags.flags |= 0x100;
        g_FieldScriptVMCurActor->scriptFlags.flags &= ~0x80;
        g_FieldActors[g_FieldCurActorIndex].status &= ~ACTOR_STATUS_INVISIBLE;
    } else {
        func_80076AC0(g_FieldCurActorIndex, 0, g_PartyDataBuffers[0], 1, 0, 0, 1);
        g_FieldScriptVMCurActor->scriptFlags.fields.scriptFlags_0x0 = 1;
        g_FieldScriptVMScriptEndFlag = 1;
        g_FieldScriptVMStopFlag = 1;
        g_FieldScriptVMCurActor->flags |= ACTOR_SCRIPT_FLAG_EXCLUDE_ROUTINE;
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

extern s32 g_FieldPartyActorSlots[];
extern s32 g_FieldPartyActorIndices[];
extern u8 g_FieldCharacterSpriteIndices[];
extern s16 g_FieldPlayerActorIndex16;
extern s32 g_PlayerActorIndex;
extern s32 func_8009FA54(s32 nInstructionOffset);

// The flags word is read twice (the test and the arg-6 word), so the two reads go
// through an ARRAY alias of it (g_FieldSceneReloadFlagsArray, top of file): its base
// is a real value and cc1 keeps retail's lui/addiu in a register instead of folding
// it into each load.
// Load-bearing spellings: the partyId == 0 stores and the scriptFlags read-modify-write
// sit in do{}while(0) blocks (otherwise cc1 hoists the flags load above the stores),
// and the sprite offset is a separate byte-offset local, which is what keeps the
// scaled index and the offsets base in retail's two caller-saved registers.
void FieldScriptVMHandlerSetActorModelFromPartySlot(void) {
    FieldActor* pFieldActor;
    s32 nReloadFlags;
    void* pSprite;
    void* pSwapSprite;
    void* pOldSprite;
    FieldActor* pActors;
    FieldActor* pSwapActor;
    FieldActor* pCurActor;
    int characterId;
    int partyId;

    pFieldActor = &g_FieldActors[g_FieldCurActorIndex];
    characterId = FieldPartySlotToCharacter(FieldScriptVMGetArgument(1));
    partyId = FieldCharacterIdToPartyId(characterId);
    g_FieldScriptVMCurActor->characterId = characterId;
    pFieldActor->status = (pFieldActor->status & 0xF07F) | 0x200;
    if (partyId != -1) {
        if (partyId == 0) {
            do {
                g_PlayerActorIndex = g_FieldCurActorIndex;
                g_FieldPlayerActorIndex16 = g_FieldCurActorIndex;
            } while (0);
            do {
                g_FieldScriptVMCurActor->scriptFlags.flags |= 0x4400;
                g_FieldScriptVMCurActor->scriptFlags.flags &= ~0x80;
            } while (0);
        }
        g_FieldPartyActorSlots[partyId] = g_FieldCurActorIndex;
        nReloadFlags = g_FieldSceneReloadFlagsArray[0];
        if (nReloadFlags != 0) {
            // Declared here, not at the top: the offset chain folds into the load if
            // these allocnos are created earlier. The separate byte offset local is what
            // splits retail's two caller-saved registers.
            FieldSpriteDataBlob* pSpriteData = g_FieldSpriteData;
            s32* pOffsets = &pSpriteData->offsets[g_FieldCharacterSpriteIndices[characterId]];
            s32 nByteOffset = nReloadFlags * 4;
            pSprite = (void*)(*(s32*)((u8*)pOffsets + nByteOffset) + (s32)pSpriteData);
            func_80076AC0(g_FieldCurActorIndex, g_FieldCharacterSpriteIndices[characterId] + nReloadFlags, pSprite, 0, 0,
                (g_FieldCharacterSpriteIndices[characterId] + g_FieldSceneReloadFlagsArray[0]) | 0x80, 1);
            g_FieldScriptVMCurActor->scriptFlags.flags |= 0x400;
            g_FieldScriptVMCurActor->scriptFlags.flags &= ~0x300;
            if (g_pGameState->gearRide[partyId] != 0) {
                pActors = (FieldActor*)g_FieldActors;
                pCurActor = (FieldActor*)(g_FieldCurActorIndex * sizeof(FieldActor) + (s32)pActors);
                pSwapActor = (FieldActor*)(g_FieldPartyActorIndices[partyId] * sizeof(FieldActor) + (u32)pActors);
                pSwapSprite = pSwapActor->pSpriteData;
                pOldSprite = pCurActor->pSpriteData;
                pCurActor->pSpriteData = pSwapSprite;
                ((FieldActor*)(g_FieldPartyActorIndices[partyId] * sizeof(FieldActor) + (s32)g_FieldActors))->pSpriteData = pOldSprite;
                g_FieldScriptVMCurActor->scriptFlags.flags |= 0x200;
                g_FieldScriptVMCurActor->scriptFlags.flags &= ~0x500;
            }
        } else {
            func_80076AC0(g_FieldCurActorIndex, partyId, g_PartyDataBuffers[partyId], 1, 0, partyId, 1);
            g_FieldScriptVMCurActor->scriptFlags.flags |= 0x400;
            g_FieldScriptVMCurActor->scriptFlags.flags &= ~0x300;
        }
        g_FieldActors[g_FieldCurActorIndex].status &= ~ACTOR_STATUS_INVISIBLE;
        D_800AFD20 = -0xC0;
        func_8009FA54(FieldScriptVMGetVariableValue(2));
        FieldActorApplyPositionTransform();
        g_FieldScriptVMCurActor->flags &= ~0x800;
    } else {
        func_80076AC0(g_FieldCurActorIndex, 0, g_PartyDataBuffers[0], 1, 0, 0, 1);
        g_FieldScriptVMCurActor->scriptFlags.flags |= 0x1;
        g_FieldScriptVMScriptEndFlag = 1;
        g_FieldScriptVMStopFlag = 1;
        g_FieldScriptVMCurActor->flags |= ACTOR_SCRIPT_FLAG_EXCLUDE_ROUTINE;
    }
    g_FieldScriptVMCurActor->scriptFlags.flags |= 0x20000;
    g_FieldScriptVMCurActor->flags |= 0x400;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}





void FieldPlayerSetMapTransitionFlag(void) {
    g_FieldActors[g_PlayerActorIndex].pActorData->scriptFlags.flags |= FIELD_SCRIPT_FLAG_MAP_TRANSITION;
}

// g_FieldActors is volatile, so retail re-reads the base once per component pair:
// the three pointer locals keep those reloads where the original has them.
// pPosition views the 16.16 fixed-point position as its halves: 1, 3 and 5 are
// the integer vx, vy and vz.
void FieldActorApplyPositionTransform(void) {
    FieldActor* pFieldActor;
    FieldActor* pFieldActor1;
    FieldActor* pFieldActor2;
    SpriteData* pSpriteData;
    ActorData* pActor;
    s16* pPosition;
    s32 x;
    s32 y;
    s32 z;
    s32 offset;
    u16 curY;

    pActor = g_FieldScriptVMCurActor;
    offset = g_FieldCurActorIndex * sizeof(FieldActor);
    pFieldActor = (FieldActor*)(offset + (s32)g_FieldActors);
    pPosition = (s16*)&pActor->position;

    x = pPosition[1];
    pSpriteData = pFieldActor->pSpriteData;
    pFieldActor->transformMatrix.t[0] = x;
    pFieldActor1 = (FieldActor*)(offset + (s32)g_FieldActors);
    pFieldActor->childMatrix.t[0] = x;

    y = pPosition[3];
    pFieldActor2 = (FieldActor*)(offset + (s32)g_FieldActors);
    pFieldActor1->transformMatrix.t[1] = y;
    pFieldActor1->childMatrix.t[1] = y;

    z = pPosition[5];
    pFieldActor2->transformMatrix.t[2] = z;
    pFieldActor2->childMatrix.t[2] = z;

    pSpriteData->position.x = pActor->position.vx;
    pSpriteData->position.y = pActor->position.vy;
    pSpriteData->position.z = pActor->position.vz;
    pSpriteData->step.y = 0;

    curY = ((u16*)pPosition)[3];
    pSpriteData->groundY = curY;
    pActor->curYPos = curY;
}

void FieldScriptVMHandlerSetActorModelFromSpriteIndex0(void) {
    FieldSpriteDataBlob* pSpriteData;

    pSpriteData = g_FieldSpriteData;
    func_80076AC0(g_FieldCurActorIndex, 0, (void*)(pSpriteData->offsets[0] + (s32)pSpriteData), 0, 0, 0x80, 1);
    FieldActorApplyPositionTransform();
    g_FieldScriptVMCurActor->scriptFlags.fields.scriptFlags_0x8 = 0x1;
    g_FieldScriptVMCurActor->flags |= 0x800;
    g_FieldScriptVMCurActor->scriptInstructionPointer++;
}

// The wrapper struct is load-bearing: with a plain `extern s16` cc1 puts the actor
// base in $a0 with an extra nop and coalesces the `addiu 3` into the sum (75.67%).
typedef struct { s16 value; } FieldScriptGlobalS16;
extern FieldScriptGlobalS16 g_FieldGearObjectCapacity;

void FieldScriptVMHandlerSetGlobalS16(void) {
    g_FieldGearObjectCapacity.value = FieldScriptVMGetArgument(1);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

void FieldScriptVMHandlerStoreDiscNumber(void) {
    int nAddress;

    nAddress = FieldScriptVMGetInstructionArgument(1) & 0xFFFF;
    FieldScriptMemoryWriteU16(nAddress, ArchiveGetDiscNumber());
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

extern int g_FieldMode;

void FieldScriptVMHandlerWaitWhileFieldModeSet(void) {
    if (g_FieldMode == 0) {
        g_FieldScriptVMCurActor->scriptInstructionPointer++;
    } else {
        g_FieldScriptVMCurActor->scriptInstructionPointer--;
    }
    g_FieldScriptVMStopFlag = 1;
}

extern int g_FieldScriptCounter;

void FieldScriptVMHandlerIncrementCounter(void) {
    g_FieldScriptVMStopFlag = 1;
    g_FieldScriptCounter++;
    g_FieldScriptVMCurActor->scriptInstructionPointer++;
}

// The model record g_FieldActorModelPointers holds and the sprite record it
// points at from +0x4. This unit only touches the scale, the y and the two x/z
// words.
typedef struct {
    /* 0x00 */ u8 unk0[0x5C];
    /* 0x5C */ s32 unk5C;
    /* 0x60 */ u8 unk60[4];
    /* 0x64 */ s32 unk64;
} FieldActorModelSprite;

typedef struct {
    /* 0x00 */ u32 unk0;
    /* 0x04 */ FieldActorModelSprite* unk4;
    /* 0x08 */ u8 unk8[0x14];
    /* 0x1C */ s16 unk1C;
    /* 0x1E */ u8 unk1E[0x16];
    /* 0x34 */ u8 unk34;
    /* 0x35 */ u8 unk35[0x2B];
    /* 0x60 */ s16 unk60;
} FieldActorModel;

extern FieldActorModel* g_FieldActorModelPointers[];
extern void LibGearFreeModel(int modelIndex);

void FieldScriptVMHandlerReleaseActorModel(void) {
    ActorData* pActor;
    s32 nModelIndex;

    pActor = g_FieldScriptVMCurActor;
    nModelIndex = pActor->flags12C_0xE;
    pActor->flags &= ~0x2000;
    switch (SCRIPT_READ_U8_REL(1)) {
        case 0:
            g_FieldActorModelPointers[nModelIndex]->unk34 = 0;
            g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
            break;
        case 1:
            LibGearFreeModel(pActor->flags12C_0xE);
            g_FieldActorModelSlotCount[0]--;
            g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
            break;
    }
    g_FieldScriptVMStopFlag = 1;
}


extern s32 g_FieldArchiveStreamActive;
extern s32 FieldArchiveTryDataSync(void);
extern s32 ArchiveCdDataSync(s32 arg0);
extern s32 ArchiveDecodeAlignedSize(u32 entryIndex);
extern void ArchiveStartStreamQueue(StreamDataQueueEntry* pQueue, s32 arg1, s32 arg2);
extern void func_801E742C(s32 arg0, s32 arg1, s32 arg2, s32 arg3, s16 arg4, s32 arg5,
                          s32 arg6, s32 arg7, SVECTOR* pVector);
extern StreamDataQueueEntry D_800B2394[];
extern s32 g_FieldActorModelSlotDataBuffers[];
extern s32 g_FieldActorModelSlotSpriteBuffers[];

// Per-slot scratch the loader fills: an SVECTOR per slot at +0x0, which the
// sprite update reads back, and the animation id taken from the model at +0x20.
typedef struct {
    /* 0x00 */ SVECTOR vectors[4];
    /* 0x20 */ s32 animationIds[8];
} FieldModelSlotScratch;

extern FieldModelSlotScratch g_FieldModelSlotScratch;

void FieldScriptVMHandlerUpdateActorModelSlot(void) {
    ActorData* pActor;
    s32 nSlot;
    s32 nArg;
    s32 nOffset;
    void* pBuffer;
    s16* pPosition;
    s16 nScale;
    s32 nPositionY;
    FieldActorModel* pModel;
    ActorData* pSpriteActor;

    if (g_FieldArchiveStreamActive || FieldArchiveTryDataSync() != 0) {
        g_FieldScriptVMCurActor->scriptInstructionPointer--;
        g_FieldScriptVMStopFlag = 1;
        return;
    }

    pActor = g_FieldScriptVMCurActor;
    nSlot = pActor->flags12C_0xE;
    pActor->flags &= ~0x2000;
    ArchiveSetIndex(ARCHIVE_DIR_FIELD, 0);

    switch (SCRIPT_READ_U8_REL(1)) {
        case 0:
            g_FieldActorModelPointers[nSlot]->unk34 = 0;
            g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
            break;

        case 1:
            LibGearFreeModel(g_FieldScriptVMCurActor->flags12C_0xE);
            nArg = FieldScriptVMGetArgument(5);
            g_FieldActorModelSlotArchiveBase[nSlot] = nArg * FIELD_ARCHIVE_MODEL_ENTRY_COUNT;
            D_800B2394[0].archiveIndex = nArg * FIELD_ARCHIVE_MODEL_ENTRY_COUNT + FIELD_ARCHIVE_MODEL_ENTRY;
            pBuffer = HeapAlloc(ArchiveDecodeAlignedSize(g_FieldActorModelSlotArchiveBase[nSlot] + FIELD_ARCHIVE_MODEL_ENTRY), 0);
            g_FieldActorModelSlotDataBuffers[nSlot] = (s32)pBuffer;
            D_800B2394[0].pData = pBuffer;
            D_800B2394[1].archiveIndex = g_FieldActorModelSlotArchiveBase[nSlot] + FIELD_ARCHIVE_MODEL_ENTRY + 1;
            pBuffer = HeapAlloc(ArchiveDecodeAlignedSize(g_FieldActorModelSlotArchiveBase[nSlot] + FIELD_ARCHIVE_MODEL_ENTRY + 1), 1);
            g_FieldActorModelSlotSpriteBuffers[nSlot] = (s32)pBuffer;
            D_800B2394[1].pData = pBuffer;
            D_800B2394[2].archiveIndex = 0;
            D_800B2394[2].pData = NULL;
            ArchiveStartStreamQueue(D_800B2394, 0, 0);
            g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
            break;

        case 2:
            if (ArchiveCdDataSync(1) == 0) {
                FieldScriptVMGetArgument(2); // the original calls it and drops the result
                nOffset = nSlot + g_FieldActorModelSpriteRow[nSlot];
                func_801E742C(nSlot, 0, g_FieldActorModelSlotDataBuffers[nSlot], g_FieldActorModelSlotSpriteBuffers[nSlot],
                    (s16)(0x240 - (nOffset << 6)), 0x100, 0,
                    (s16)(nSlot + 0xFC), &g_FieldModelSlotScratch.vectors[nSlot]);
                g_FieldModelSlotScratch.animationIds[nSlot] = g_FieldActorModelPointers[nSlot]->unk1C;
                HeapFree((void*)g_FieldActorModelSlotSpriteBuffers[nSlot]);

                pSpriteActor = g_FieldScriptVMCurActor;
                pSpriteActor->scriptInstructionPointer += 4;
                pSpriteActor->flags |= 0x2000;
                nScale = (s16)pSpriteActor->scaleX;
                pPosition = (s16*)&pSpriteActor->position;
                g_FieldActorModelPointers[nSlot]->unk1C = (nScale * 5) >> 6;
                // The y is a fixed-point half-word: an int local keeps the sign-extending load.
                pModel = g_FieldActorModelPointers[nSlot];
                nPositionY = pPosition[3];
                pModel->unk60 = nPositionY;
                g_FieldActorModelPointers[nSlot]->unk4->unk5C = pPosition[1];
                g_FieldActorModelPointers[nSlot]->unk4->unk64 = pPosition[5];
            } else {
                g_FieldScriptVMCurActor->scriptInstructionPointer--;
            }
            break;
    }
    g_FieldScriptVMStopFlag = 1;
}

// The slot counter is read four times and stored once. cc1 cse turns the third use of one
// symbol_ref into a `lui/addiu` address in a register ('lw 0(a0)' / 'sw 0(a0)'), where retail
// re-forms `lui %hi / lw %lo` per read and expands the store through $at, so the reads and the
// store name the same storage through separate declarations. The dead 8-byte local keeps
// retail's 0x30 frame (s0 at 0x28).
extern s32 g_SlotCountWords[3] __asm__("g_FieldActorModelSlotCount");
extern s32 g_SlotCountRead[3] __asm__("g_FieldActorModelSlotCount");
extern s32 g_SlotCountInc[3] __asm__("g_FieldActorModelSlotCount");
void FieldScriptVMHandlerAllocateActorModelSlot(void) {
    u_long unusedFrame[2]; // takes 0x20: retail's frame is 0x30 with s0 at 0x28
    int arg;
    FieldActor* pFieldActor;
    FieldSpriteDataBlob* pSpriteData;

    pFieldActor = &g_FieldActors[g_FieldCurActorIndex];
    pFieldActor->status = (pFieldActor->status & 0xF07F) | 0x200;
    arg = FieldScriptVMGetArgument(1);
    pSpriteData = g_FieldSpriteData;
    func_80076AC0(g_FieldCurActorIndex, 0, (void*)(pSpriteData->offsets[0] + (s32)pSpriteData), 0, 0, 0x80, 1);
    arg *= FIELD_ARCHIVE_MODEL_ENTRY_COUNT;
    FieldActorApplyPositionTransform();
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
    g_FieldScriptVMCurActor->scriptFlags.flags |= 0x100;
    g_FieldActors[g_FieldCurActorIndex].status &= ~ACTOR_STATUS_INVISIBLE;
    g_FieldScriptVMCurActor->flags |= 0x2000;
    g_FieldScriptVMCurActor->flags &= ~0x800;
    g_FieldActorModelSlotArchiveBase[g_FieldActorModelSlotCount[0]] = arg;
    g_FieldActorModelSpriteRow[g_FieldActorModelSlotCount[0]] = 0;
    g_FieldScriptVMCurActor->flags12C_0xE = g_SlotCountWords[0] & 7;
    g_SlotCountInc[0] = g_SlotCountRead[0] + 1;
}

void FieldScriptVMHandlerSetActorModelFromSpriteIndexWithFlags(void) {
    int arg;
    int arg3;
    FieldActor* pFieldActor;
    FieldSpriteDataBlob* pSpriteData;
    void* pSprite;

    pFieldActor = &g_FieldActors[g_FieldCurActorIndex];
    pFieldActor->status = (pFieldActor->status & 0xF07F) | 0x200;
    arg = FieldScriptVMGetArgument(1);
    pSpriteData = g_FieldSpriteData;
    pSprite = (void*)(pSpriteData->offsets[arg] + (s32)pSpriteData);
    arg3 = FieldScriptVMGetArgument(3);
    func_80076AC0(g_FieldCurActorIndex, arg, pSprite, 0, arg3, arg | 0x80, 1);
    FieldActorApplyPositionTransform();
    g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
    g_FieldScriptVMCurActor->scriptFlags.flags |= 0x100;
    g_FieldScriptVMCurActor->scriptFlags.flags &= ~0x80;
    g_FieldScriptVMCurActor->flags &= ~0x800;
    g_FieldActors[g_FieldCurActorIndex].status &= ~ACTOR_STATUS_INVISIBLE;
}

void FieldScriptVMHandlerSetActorModelFromSpriteIndex(void) {
    int arg;
    FieldActor* pFieldActor;
    FieldSpriteDataBlob* pSpriteData;

    pFieldActor = &g_FieldActors[g_FieldCurActorIndex];
    pFieldActor->status = (pFieldActor->status & 0xF07F) | 0x200;
    arg = FieldScriptVMGetArgument(1);
    pSpriteData = g_FieldSpriteData;
    func_80076AC0(g_FieldCurActorIndex, arg, (void*)(pSpriteData->offsets[arg] + (s32)pSpriteData), 0, 0, arg | 0x80, 0);
    FieldActorApplyPositionTransform();
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
    g_FieldScriptVMCurActor->scriptFlags.flags |= 0x100;
    g_FieldScriptVMCurActor->scriptFlags.flags &= ~0x80;
    g_FieldScriptVMCurActor->flags &= ~0x800;
    g_FieldActors[g_FieldCurActorIndex].status &= ~ACTOR_STATUS_INVISIBLE;
}
