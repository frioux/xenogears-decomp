#include "common.h"
#include "main/game.h"
#include "field/main.h"
#include "field/actor.h"
#include "field/script_vm.h"
#include "field/text_box.h"

// ActorData::faceId while the actor has no portrait face.
#define FIELD_FACE_ID_NONE 0xFF
// g_FieldRequestCode while no field request is pending.
#define FIELD_REQUEST_CODE_NONE 0xFF
// ActorData::dialogCursorPosition while the box uses the script's column range.
#define FIELD_DIALOG_CURSOR_NONE 0xFF

extern s32 g_FieldPartyActorSlots;
extern s32 D_8005A448;
extern s32 D_8005A44C;
extern s32 g_FieldCurActorIndex;

void FieldScriptVMHandlerWaitForTextBoxClose(void) {
    int nTextBoxIndex;
    u32 lowerFlags;
    u32 upperFlags;

    // Check if there's no visible textbox owned by current actor
    if (FieldTextBoxFindCurrentActorTextBox(&nTextBoxIndex) == -1) {
        g_FieldScriptMaxInstructionCount += 8;
        FieldScriptMemoryWriteU16(0x14, g_FieldScriptVMCurActor->dialogCursorPosition);
        g_FieldScriptVMCurActor->scriptInstructionPointer += 1;
        return;
    }
    
    if (g_FieldActors[g_FieldTextBoxes[nTextBoxIndex].talkingActorID].pActorData->flags & 0x200) {
        upperFlags = g_FieldScriptVMCurActor->dialogFlags >> 0x10;
        if (g_FieldScriptVMCurActor->dialogFlags >> 0x10 == 0) {
            lowerFlags = g_FieldScriptVMCurActor->dialogFlags & 0xFFFF;
        } else {
            lowerFlags = upperFlags & 0xFFFF;
        }
        
        if (!(lowerFlags & 0x1)) {
            if (g_FieldScriptVMCurActor->scripts[g_FieldScriptVMCurActor->curScriptIndex].flags_0x12 != 7) {
                FieldScriptVMHandlerEndScript();
            }
            g_FieldTextBoxes[nTextBoxIndex].status = 0;
        }
    }
    g_FieldScriptVMStopFlag = 1;
}

// The text box keeps a SystemString at _pad[0]. system.c owns its full layout;
// this unit only needs the pending-text state bytes.
typedef struct {
    /* 0x00 */ undefined8 unk0[0x6C];
    /* 0x6C */ u8 unk6C;
    /* 0x6D */ undefined8 unk6D[0x17];
    /* 0x84 */ s16 unk84;
} FieldTextBoxString;

extern int SystemStringGetUnk6B(FieldTextBoxString* pString);
extern void SystemStringSetColor(FieldTextBoxString* pString, u8 red, u8 green, u8 blue);

#define TEXT_BOX_STRING(index) ((FieldTextBoxString*)g_FieldTextBoxes[index]._pad)

// Script command: lay out the cursor columns of the text box from the script byte.
void FieldScriptVMHandlerSetTextBoxCursorColumns(void) {
    int index;
    u8 columns;

    if (FieldTextBoxFindCurrentActorTextBox(&index) == 0) {
        g_FieldScriptMaxInstructionCount += 8;

        if (SystemStringGetUnk6B(TEXT_BOX_STRING(index)) == 1 ||
            (TEXT_BOX_STRING(index)->unk84 != 0 && TEXT_BOX_STRING(index)->unk6C != 0)) {
            g_FieldTextBoxes[index].cursor.visibility = 0;
            g_FieldScriptVMCurActor->dialogCursorPosition = FIELD_DIALOG_CURSOR_NONE;
            columns = SCRIPT_READ_U8_REL(1);
            g_FieldTextBoxes[index].cursor.startPosition = columns >> 4;
            g_FieldTextBoxes[index].cursor.maxPosition = (SCRIPT_READ_U8_REL(1) & 0xF) - (columns >> 4) + 1;
            g_FieldTextBoxes[index].cursor.curPosition = 0;

            SystemStringSetColor(TEXT_BOX_STRING(index), 0xEF, 0x1E, 0xF0);
            g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
        }
    } else {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
    }

    g_FieldScriptVMStopFlag = 1;
}

s32 FieldCheckActorFacingCamera(void) {
    return ((g_FieldScriptVMCurActor->direction - (FieldGetCameraDirection() & 0xffff)) & MASK_8DIR_MOVEMENT_NUM_DIRECTIONS) < 5;
}

// Reset text box?
void FieldScriptVMHandlerCloseTextBoxOrClearDialogParams(void) {
    int index;
    
    if (SCRIPT_READ_U8_REL(1) == 0) {
        if (FieldTextBoxFindCurrentActorTextBox(&index) == 0) {
            g_FieldTextBoxes[index].status = 0;
            g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
        } else {
            g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
        }
    } else {
        g_FieldScriptVMCurActor->dialogPixelWidth = 0;
        g_FieldScriptVMCurActor->dialogPixelHeight = 0;
        g_FieldScriptVMCurActor->dialogWidth = 0;
        g_FieldScriptVMCurActor->dialogHeight = 0;
        g_FieldScriptVMCurActor->dialogFlags = 0;
        g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
    }
    g_FieldScriptVMStopFlag = 1;
}

// modifies the face id.. is this changing out the portrait?
void FieldScriptVMHandlerSetFaceIdFromActor(void) {
    if (FieldScriptVMGetActorIndex(1) != ACTOR_ID_INVALID) {
        g_FieldScriptVMCurActor->faceId = g_FieldActors[FieldScriptVMGetActorIndex(1)].pActorData->faceId;
        FieldScriptVMHandlerOpenTextBoxForActor();
        return;
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 6;
}

void FieldScriptVMHandlerOpenTextBoxForActor(void) {
    u32 nActorIndex;

    if (FieldScriptVMGetActorIndex(1) != ACTOR_ID_INVALID) {
        nActorIndex = FieldScriptVMGetActorIndex(1);
        g_FieldScriptVMCurActor->scriptInstructionPointer++;
        if (FieldTextBoxOpen(nActorIndex, 0) == -1) {
            g_FieldScriptVMCurActor->scriptInstructionPointer--;
        }
        return;
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 6;
}

void FieldScriptVMHandlerOpenTextBoxMode0(void) {
    FieldTextBoxOpen(g_FieldCurActorIndex, 0);
}

void FieldScriptVMHandlerOpenTextBoxMode1(void) {
    FieldTextBoxOpen(g_FieldCurActorIndex, 1);
}

void FieldScriptVMHandlerOpenTextBoxMode2(void) {
    FieldTextBoxOpen(g_FieldCurActorIndex, 2);
}

void FieldScriptVMHandlerOpenTextBoxMode3(void) {
    FieldTextBoxOpen(g_FieldCurActorIndex, 3);
}

int FieldTextBoxCheckPortraitIdAvailable(int targetId);
extern s32 ArchiveCdDataSync(s32 arg0);
extern u32 ArchiveDecodeAlignedSize(u32 entryIndex);
extern void ArchiveStartStreamQueue(void* pRequest, s32 arg1, s32 arg2);
extern void FieldLoadTIMWithClut(u_long* pTimData, short x, short y, short clutX, short clutY,
                                 short clutWidth, short clutHeight);

// The text box can keep three face textures loaded at a time.
typedef struct {
    /* 0x0 */ s16 portraitId;
    /* 0x2 */ s16 state; // 0 = free, 1 = loading, 2 = loaded
    /* 0x4 */ s16 hasSecondTexture;
} FieldPortraitSlot; // Size: 0x6

// Where the two TIMs of a portrait go in VRAM; the rectangles are handed
// straight to FieldLoadTIMWithClut as x/y/clutX/clutY.
typedef struct {
    /* 0x0 */ s16 x;
    /* 0x2 */ s16 y;
    /* 0x4 */ s16 clutX;
    /* 0x6 */ s16 clutY;
    /* 0x8 */ s16 secondX;
    /* 0xA */ s16 secondY;
    /* 0xC */ s16 secondClutX;
    /* 0xE */ s16 secondClutY;
} FieldPortraitTIMRect; // Size: 0x10

// One archive read; the array of these handed to ArchiveStartStreamQueue ends with a zero entry.
typedef struct {
    /* 0x0 */ u16 size;
    /* 0x2 */ u16 pad2;
    /* 0x4 */ void* pBuffer;
} FieldArchiveRequest; // Size: 0x8

extern FieldPortraitSlot g_FieldPortraitSlots[3];
extern FieldPortraitTIMRect D_800AEAE4[3];
// A second view of the rect table under its own cc1 symbol, so cse cannot
// equate the .x walker with the indexed reads (round-471 alias lever).
extern FieldPortraitTIMRect D_800AEAE4_x[] __asm__("D_800AEAE4");
extern FieldArchiveRequest D_800B00C8[];
extern u8 D_800AE1E0[]; // the two archive entry indices of each portrait face
extern u_long* D_800ADB10;
extern u_long* D_800ADB14;
extern s32 g_FieldPortraitSlotCursor; // which portrait slot the next allocation starts from

// https://decomp.me/scratch/tL6mE
// 82.47% (928 of 960 bytes) - the parked body. Two bodies are measured and the
//    larger number is parked; the 81.50% / 940-byte body is the one whose residual
//    is only the address adds, and it is described in full below.
//    Round 628 (redo lane) re-measured 81.50 live and then measured four spellings:
//    (a) symbolic D_800AEAE4[i] for the seven offset-2..E fields plus a walking
//    pointer for .x, i.e. exactly what m2c re-derives from the dataflow: 74.16% /
//    1012 bytes - the symbolic base is NOT hoisted, every site is
//    lui $at / addu $at,at,reg, four extra instructions; (b) the same but the seven
//    fields off a pointer local: 79.79% / 956 bytes, and the object shows why - gcc
//    folded pRects[i] ONTO the walker (lh 2(s16) where s16 is the walking copy), so
//    the walker swallows all eight fields and not one addu survives;
//    (c) two __asm__-aliased declarations of D_800AEAE4 (the round-471 alias lever)
//    with the walker on one and the indexed reads on the other: 79.70% but retail's
//    EXACT 960 bytes, and still one biv - the alias stops cse, not loop.c's
//    reduction, so the seven sites still walk; (d) a named byte offset
//    `s32 rectOfs = i * 0x10;` with the cast sum `((FieldPortraitTIMRect*)((u8*)pRects
//    + rectOfs))->field` re-spelled in full at all seven sites (the round-575 /
//    round-475 idiom): 80.90% / 968 bytes, and the object still shows ONE walking
//    register - the named offset only defeats the reduction in STRAIGHT-LINE code,
//    exactly as the round-575 addendum says. So the residual is loop.c: retail's
//    loop did not reduce `base + i*16 + K` at ANY of the seven sites (it recomputes
//    sll $s0,$s2,4 once per iteration and then addu per site) while keeping a
//    separate walking copy s4 for .x, and this gcc reduces every one of them into a
//    single biv. Retail's loop also declines to hoist the constant 2 (it is
//    materialised in the bne delay slot) where this one hoists it into a 9th
//    callee-saved register, i.e. retail's loop.c looks resource-limited: the same
//    saturation that makes (b) cost the s8 spill and that the 82.47% body buys back
//    by re-forming pRects inside the loop. Nothing left that source can say.
//    81.50% (940 of 960 bytes - see the round-628 entry at the end for the parked body, which is 82.47%; the structure is complete and in address order,
//    every call, branch and store is in the right place, and the only missing
//    instructions are the ADDRESS ADDS of the two FieldLoadTIMWithClut calls:
//    retail builds `base + i * 0x10` from the table pointer THREE times for the
//    first call (addu v0,s1,s0 / addu v1,s1,s0 / addu t0,s1,s0, loaded at 2/4/6)
//    and four times for the second, plus one walking pointer (s4 = s1, advanced
//    by 0x10) for the first argument of each call, where this body gets ONE addu
//    and reads all four fields off it. `D_800AEAE4[i].x` (a symbolic base) instead
//    gives four `lui $at` macro pairs, i.e. four extra instructions, so the
//    pointer-local form is the closer of the two. Tried: struct array indexed,
//    pointer local indexed (this one), pointer walker for the first field plus
//    indexed for the rest (79.83%, 956 bytes - right size, worse allocation: gcc
//    ran out of s0-s7 and used s8), and the embedded-assignment form
//    (pRect = &pRects[i])->field three times (CSEd back to one addu). gcc 2.7.2
//    CSEs the sum here; retail did not. This is the same shape that holds
//    field/main/main.c FieldLoadUITextures at 87.32%, so it is a known wall in
//    this repo - the rest of the function is ready to un-park if it is solved.
//    Not a preset problem: gcc-2.7.2-cdk scores 65.16 on this function.
//    Round 202 re-measured the wall and ruled out: the symbolic array form
//    (D_800AEAE4[i].field, no pointer local) 77.27% / 1000 bytes, because gcc then
//    reaches the table through a lui $at + addu $at,at,index pair per use instead
//    of a base register; an unbounded extern array plus &D_800AEAE4[0] (same
//    81.50%); a mem_addr base and the (u8*)pRects + i * 0x10 + K cast spelling
//    (both the same 81.50%); the source-level walker for all eight fields 79.08% /
//    956 bytes (spills to s8); walker for .x with the rest indexed 79.79% / 956;
//    pRects assigned from &D_800AEAE4[0] inside the loop 82.47% / 928 bytes (the
//    constant 2 stops being hoisted, but it is still a single walker). Presets on
//    this body: -O3 81.5, -O1 62.2, gcc-2.6.0 82.47 (its matched neighbours drop
//    to 98.93 and 78.82, so it cannot be a unit switch), cdk 69.0.
//    Mechanism: retail keeps the table base in a loop register s1 AND a walker
//    s4 = s1 for the offset-0 field, and gives every offset-2/4/6/8/A/C/E field
//    its own addu reg,s1,s0; this gcc always combines those givs into the walker,
//    which also frees the register it then spends hoisting the constant 2. Same
//    wall as field/main/main.c FieldLoadUITextures (87.32%).
//    Round 374 re-measured 81.50 (940 of 960) and added one fact about WHERE the
//    three addu come from: retail's `sll $s0,$s2,4` (i * 0x10) is CSEd into ONE
//    register and the three `addu reg,s1,s0` in each call are created AFTER cse,
//    by loop.c's emit_iv_add_mult - it decided the sum `pRects + i * 0x10` is not
//    worth a register (short live range, big loop body) and recomputed it at every
//    use, while this gcc keeps it. So the source cannot spell them: the walker
//    form (pRect->x for the first field only) was re-measured at 79.71 / 956
//    bytes, which is the note's 79.79 - it buys the walker (s4 = s1, +0x10 in the
//    loop tail) but the other three fields still read off one register, and it
//    costs the s8 spill. Nothing else to try from source short of loop.c's
//    register-benefit model, so it stays a park.
//    Round 534: re-measured 81.50 (940 of 960) and -G0 81.50 (so the table base is
//    a pointer either way, not a gp question). The 20 missing bytes are NOT the two
//    calls alone: retail also re-forms &D_800AE1E0 + 1 as `addu a0,s1,s0` off a
//    `base + 1` register where this body reads `lbu a1,1(s0)` off the pEntries
//    pointer, and spells every D_800B00C8 store through `lui $at`, while this body
//    keeps that base in a register and hands it to ArchiveStartStreamQueue as
//    `move a0,s2`. So the whole residual is ONE phenomenon: this cc1 keeps bases in
//    registers that retail's rebuilds (7 addu + the walker's init for the two
//    calls, 1 for the pEntries re-form, the rest around the D_800B00C8 and
//    D_800AE1E0 bases). Same class as field/main/main.c FieldLoadUITextures;
//    levers.md a-duplicated-source-level-sum-is-folded-before-loop-c-sees-it
//    (round 530) proved -fno-rerun-cse-after-loop and -fno-strength-reduce both
//    leave that sibling byte-identical, i.e. source-unreachable.
// 82.47% (928 of 996 bytes) - the best of the eight spellings measured here; see the note above.
//    Residual, named: retail re-forms `base + i * 0x10` with its own addu at SEVEN sites (3 in the
//    first FieldLoadTIMWithClut call, 4 in the second - duplicated across the if/else arms - plus one
//    for the pEntries re-form) and keeps a SECOND walking pointer (s4) for the .x read, where this
//    cc1's recombine_givs folds all of them onto the single walker: -17 instructions, -68 bytes.
//    Round 644 (redo) re-measured 82.47% live and confirmed m2c_draft derives round 628's form (a)
//    (74.16%) exactly, so there is no shape left that the notes have not already scored.
// 85.45% (932 of 996 bytes, 233 of 249 insns) - round 662 best. The two D_800AE1E0
//    reads written as the INDEXED array (D_800AE1E0[faceId * 2] / [faceId * 2 + 1])
//    instead of an offset pointer local is worth 82.47 -> 85.45 on its own: retail
//    forms that pair as base-in-s0 + sll faceId,1 + addu s2 and then addiu s0,s0,1 +
//    addu a0,s1,s0, i.e. the reassociated (base+1)+index, and only the indexed spelling
//    makes cc1 emit it; the pointer form reads lbu 1(s0) off one register.
//    Still short by 16 insns / 64 bytes, and 8 of them are the two calls' address adds:
//    retail recomputes base + i*0x10 at SEVEN sites (sll s0,s2,4 once, then addu
//    v0/v1/t0 for offsets 2/4/6 in call 1 and four addu per arm for 8/A/C/E in call 2)
//    and keeps a separate walker s4 only for offset 0, where this cc1 reduces all eight
//    to one walker (see the rounds 202/374/534/628/644 notes above: loop.c's register
//    benefit model, source-unreachable). Round 662 measured two more spellings:
//    (e) a walker pRect->x plus pRects[i] for the other seven: 84.07% / 948 bytes /
//    237 insns - it DOES produce retail's eight saved registers and 0x48 frame
//    (s0,s1,s2,s3,s4,s5,s6,s7; s5=1, s7=0x100), so the walker is one instruction
//    closer in the count and four points worse on objdiff, and it hands the 2/4/6 reads
//    to a second walker copy of the same pointer rather than to base+index;
//    (f) that walker plus the s32 rectOffset = i * 0x10 cast form for the six indexed
//    fields (the round-575 idiom): 82.67% / 960 bytes / 240 insns - the named offset
//    does NOT defeat the reduction inside a loop, it spills to s8 (sw s8,20(sp)).
//    So (d) this 85.45 body is the park; the residual is unchanged.
// 85.45% (932 of 996 bytes, 233 of 249 insns) - unchanged best; see the round 662 note above.
//    Round 671 (redo lane) re-measured it live and tried ONE mechanism the notes had
//    not: a volatile read of the rect fields (`volatile FieldPortraitTIMRect *pRects`
//    with the cast at the assignment). It reaches retail's EXACT 249 insns / 996
//    bytes and every read is STILL one register (s0 holds the walker), so the 16
//    'recovered' insns are the lhu + sll/sra 0x10 pair that a volatile read of an s16
//    field emits (the narrow type's range info is lost), not the seven addu: 77.25%.
//    Byte-count parity under volatile is fake - do not read it as progress.
// Round 691 (park lane): un-parked, re-measured live 85.45% / 932 of 996 bytes / 233 of 249
// insns (matches the round-662 entry, so the note is not stale), then re-parked unchanged.
// Residual, exact accounting against the .s: retail keeps the rect table base in s1 AND a
// walker s4 (= &D_800AEAE4[i], advanced 0x10 in the latch), computes i*0x10 once in s0
// (sll, reusing the dead state-pointer register) and then emits ONE addu per field site -
// 3 for call 1 (+2/+4/+6), 3 for each arm of call 2 (+8/A/C/E, one of them in the bnez/j
// delay slot). This cc1's recombine_givs folds all eight onto the single walker (lh K(s0)),
// so the body is 7 addu + 1 sll short; the rest of the 16-insn gap is the same phenomenon
// in the pEntries/archive tail (retail re-forms D_800AE1E0+1+faceId*2 as addiu/addu and
// the D_800B00C8 base per store through lui $at; this body keeps a base register, which is
// one instruction cheaper at each site and hands it s4, i.e. exactly the register retail
// spends on the rect walker - the two halves are one register-pressure story).
// Closed by levers.md a-giv-reduction-follows-the-base-register-and-not-the-addend (round
// 684: the reduction follows the base, not the addend, so no offset/spelling trick reaches
// it) plus the rounds 202/374/534/628/644/662/671 entries above (17 spellings, volatile,
// aliased twin declarations, -G0, -O1/-O3, 2.6.0, cdk). Not re-tried this round: nothing
// new is named by any lever that the notes have not already measured.
// Round 712 (park lane): un-parked and re-measured 85.45% / 932 of 996 bytes / 233 of 249 insns, so the
// round-662/691 note is live, not stale. Then MEASURED the one lever named since this park was last
// worked (levers.md a-goto-back-edge-stops-loop-c-hoisting, round 706): loop 1 rewritten as an entry
// test plus a 'portraitSlot:' label and 'i++; if (i < 3) goto portraitSlot;', with pRects hoisted
// before it. Result 74.10% / 964 bytes / 241 insns - 8 insns and 32 bytes closer to retail's 249/996
// and it does drop the s6/s7 pair, but it loses the two slot walkers retail has, so the goto is NOT
// the answer. It does settle WHAT the duplicate addus are: with loop.c switched off the compiled body
// STILL forms the rect address once ('sll $2,$16,4' then 'addu $2,$2,$20') and reads all four fields
// off it, so retail's three-to-seven copies are NOT recombine_givs and not a loop.c benefit model at
// all - they are reload re-materialising a 'base + (i << 4)' pseudo that retail has no callee-saved
// register left for. Retail's eight live values exhaust s0-s7 (s0 and s3 = the two slot walkers loop.c
// builds from g_FieldPortraitSlots[i], s1 = the rect base, s4 = a SEPARATE walker used only for the .x
// read, s2 = i, s6 = faceId, s5 = 1, s7 = 0x100), while this body spends one register on the walker
// for all four loads and therefore has a home for the sum, which is why cse keeps it. So the residual
// is REGISTER PRESSURE, not a spelling: the body needs one MORE live callee-saved value than it has
// now AND the 2/4/6 reads must still form base + index. Spelling (e) (walker for .x plus pRects[i]
// for the other seven, 84.07 / 948 / 237, retail's eight saves and 0x48 frame) buys that pressure but
// loop.c then reduces pRects[i] to a SECOND biv of the same pointer instead of leaving the sum; the
// untried combination is (e) with the goto back edge on loop 1, which is the one shape that keeps the
// s4 walker AND stops loop.c reducing the indexed reads. Not measured: 2 scored runs and 8 minutes with
// no new best, so the stop rule fired.
// Round 740 (park lane): re-measured live 85.45% / 932 of 996 bytes / 233 of 249 insns, so the note is not
// stale. Then measured the one combination round 712 left untried - spelling (e) (walker pRect->x plus
// pRects[i] for the other seven) with loop 1 written as an entry test plus 'portraitSlot:' / 'i++; if (i < 3)
// goto portraitSlot;' so loop.c cannot reduce the indexed reads: 75.85% / 976 bytes / 244 insns. The goto
// does stop the reduction, but it stops loop.c altogether, so retail's TWO g_FieldPortraitSlots walkers
// (s3 at 0x800B06A8 for hasSecondTexture, s0 = s3 - 2 at 0x800B06A6 for state) both disappear and every
// slot access turns into lui $at / addu $at,at,idx / lh, which costs more than the rect walker buys. Also
// measured one spelling aimed at the missing register from the other side - a 'pSlot = &g_FieldPortraitSlots[i]'
// element pointer for the state test and both state stores while hasSecondTexture stays indexed: 83.90% /
// 944 bytes / 236 insns, so it does not buy a second slot biv either. Accounting for the 712 note's 'one
// more live value': this body saves 7 callee-saved registers (s0-s6, frame 0x40) against retail's 8 (s0-s7,
// 0x48), the missing one is the rect walker s4, and each spelling that buys it loses another value retail
// keeps - so the residual is the loop.c/register-pressure wall the rounds 202-712 entries describe.
// Round 741 (park lane): un-parked and re-measured live 85.45% / 932 of 996 bytes / 233 of 249 insns, so the
// round-662/691/712/740 notes are live, not stale. The one direction levers.md still named - the walker-for-.x
// spelling (e) COMBINED with the goto back edge - was measured in round 740 (75.85 / 976 / 244) and the lever
// entry is stale on that point, so nothing in the lever file is untried.
// New measurement this round, full DIFF_FULL read of the tail: THIS BODY SPENDS s4 ON THE D_800B00C8 BASE.
// It keeps `lui s4,%hi(D_800B00C8) / addiu s4,s4,%lo` live across the whole tail and stores `sh a0,0(s4)` in the
// ArchiveDecodeAlignedSize delay slot, and reads the second pEntries byte as `lbu a0,1(s0)` off the folded base
// (D_800AE1E0 + faceId * 2 + 1), where retail re-forms the D_800B00C8 address through `lui $at` at each store,
// spends that register on the rect walker instead, and pays `addiu s0,s0,1 / addu a0,s1,s0 / lbu v1,0(a0)` for
// the second pEntries byte. So the free register is not unallocated - it is allocated LOWER in the function,
// which is why every tail site here is one instruction CHEAPER than retail while the top is eight short, and it
// confirms the rounds-691/712 reading that the two halves are ONE register-pressure story: the top can only get
// retail s addus back if the tail stops holding bases in registers, and no source spelling separates them (the
// D_800B00C8 stores already come out as retail lui $at per store except the two that use the live base).
// Residual unchanged and source-unreachable: retail re-forms `s1 + (i << 4)` at 3 sites in call 1 and 4 per arm
// of call 2 and keeps a separate walker s4 for the offset-0 read; this cc1 either folds all eight onto one
// walker (this body) or, with a source walker, reduces the indexed reads to a SECOND biv of the same pointer.
// Round 739 (redo lane) re-measured live 85.45 / 932 / 233 (note live), then measured the one combination round 740
// left open - goto back edge PLUS source-level slot walkers (pState = pHasSecond - 1 and both += 3 in the latch,
// reproducing retail's s0 = s3-2 pair and its two +6 latch adds) PLUS spelling (e)'s pRect walker PLUS the round-471
// __asm__ alias for the seven indexed reads: 80.20 / 960 / 240, and with a clutWidth = 0x100 local to give the lost
// constant a home (loop.c's s5/s7 hoisting dies with the goto): 83.58 / 964 / 241. Findings: the alias DOES stop
// cse folding the indexed reads onto the walker, and each basic block re-forms base + i * 0x10 as sll + addu
// (index-first, retail's operand order) - but cse still shares ONE address per block, 2 sll + 2 addu for the whole
// arm against retail's 1 sll + 7 addu, confirming the per-site addus are post-cse loop.c emit (round 374) and
// therefore unreachable under the goto, which is the only spelling that stops the fold. The goto family tops at
// 83.58, two points under this body, so the park is unchanged.
// 88.26% (936 of 996 bytes, 234 of 249 insns) - round 769 best (was 85.45). Two measured edits got there:
// (1) the two [requestIndex] request-table stores spelled as a NAMED BYTE OFFSET plus a cast sum
// (`requestOffset = requestIndex * 8; *(s16*)((u8*)D_800B00C8 + requestOffset) = 0;`) - the round-575 lever does
// transfer to this straight-line tail, and both sites then re-form through `lui $at` exactly as retail's do
// (a typed `D_800B00C8[requestIndex].size` CSEs to one hoisted base register);
// (2) a second `__asm__` view of the table for the ArchiveStartStreamQueue argument only
// (`extern FieldArchiveRequest D_800B00C8_queue[] __asm__("D_800B00C8");`) - the base register the tail was
// holding was created by the call's &table constant address being CSEd with the FIRST (zero-index) store's
// address; splitting them costs nothing and buys one instruction plus the whole D_800B00C8 base register.
// Still missing (234 of 249): the rect walker s4 (7 per-site `addu reg,s1,s0` + 1 sll), the pEntries
// (base+1) register (retail's `addiu s0,s0,1` / `addu a0,s1,s0` against this body's `lbu a0,1(s0)`), and the
// 8th save pair. Measured this round on top of (1)+(2): spelling (e)'s `pRect` walker for the .x read reaches
// retail's EXACT 8-save set and 0x48 frame (238 insns) but scores 86.88 / 952 - the frame is not the win, and
// its .x load lands a row early; (e) with the D_800AEAE4_x alias for that walker is byte-identical to this body
// (gcc merges the two views at the same address anyway). `pEntriesSecond = &D_800AE1E0[1]; pEntriesSecond[faceId*2]`
// changes nothing (the +1 stays a load displacement), so the pEntries re-form needs a genuinely separate symbol.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/field/nonmatchings/dialogue/text_box", func_8009C154);
#else
extern FieldArchiveRequest D_800B00C8_queue[] __asm__("D_800B00C8");
s32 func_8009C154(s32 faceId) {
    FieldPortraitTIMRect* pRects;
    u_long* pTimData;
    void* pBuffer;
    s32 entryIndex;
    s32 requestIndex;
    s32 requestOffset;
    u8* pEntriesSecond;
    int found;
    int i;

    for (i = 0; i < 3; i++) {
        pRects = &D_800AEAE4[0];
        if (g_FieldPortraitSlots[i].state == 1) {
            if (ArchiveCdDataSync(1) != 0) {
                return -1;
            }

            g_FieldPortraitSlots[i].state = 2;
            FieldLoadTIMWithClut(D_800ADB10, pRects[i].x, pRects[i].y, pRects[i].clutX,
                pRects[i].clutY, 0x100, 1);
            if (g_FieldPortraitSlots[i].hasSecondTexture == 0) {
                pTimData = D_800ADB10;
            } else {
                pTimData = D_800ADB14;
            }
            FieldLoadTIMWithClut(pTimData, pRects[i].secondX, pRects[i].secondY,
                pRects[i].secondClutX, pRects[i].secondClutY, 0x100, 1);
            return -1;
        } else if (g_FieldPortraitSlots[i].state == 2) {
            HeapFree(D_800ADB10);
            g_FieldPortraitSlots[i].state = 0;
            if (g_FieldPortraitSlots[i].hasSecondTexture == 1) {
                HeapFree(D_800ADB14);
            }
            return -1;
        }
    }

    for (i = 0; i < 3; i++) {
        if (g_FieldPortraitSlots[i].portraitId == faceId) {
            g_FieldScriptVMCurActor->flags12C_0x2 = i;
            return 0;
        }
    }

    found = 0;
    for (i = 0; i < 3; i++) {
        g_FieldPortraitSlotCursor++;
        if (g_FieldPortraitSlotCursor >= 3) {
            g_FieldPortraitSlotCursor = 0;
        }
        if (FieldTextBoxCheckPortraitIdAvailable(g_FieldPortraitSlots[g_FieldPortraitSlotCursor].portraitId) == 0) {
            found++;
            break;
        }
    }

    if (found == 0) {
        return -1;
    }

    g_FieldScriptVMCurActor->flags12C_0x2 = g_FieldPortraitSlotCursor;
    ArchiveSetIndex(4, 0);
    g_FieldPortraitSlots[g_FieldPortraitSlotCursor].portraitId = faceId;
    g_FieldPortraitSlots[g_FieldPortraitSlotCursor].state = 1;
    g_FieldPortraitSlots[g_FieldPortraitSlotCursor].hasSecondTexture = 0;

    entryIndex = D_800AE1E0[faceId * 2] + 0x46;
    D_800B00C8[0].size = entryIndex;
    pBuffer = HeapAlloc(ArchiveDecodeAlignedSize(entryIndex), 0);
    D_800ADB10 = pBuffer;
    D_800B00C8[0].pBuffer = pBuffer;

    requestIndex = 1;
    pEntriesSecond = &D_800AE1E0[1];
    if (pEntriesSecond[faceId * 2] != D_800AE1E0[faceId * 2]) {
        entryIndex = pEntriesSecond[faceId * 2] + 0x46;
        g_FieldPortraitSlots[g_FieldPortraitSlotCursor].hasSecondTexture = 1;
        D_800B00C8[1].size = entryIndex;
        pBuffer = HeapAlloc(ArchiveDecodeAlignedSize(entryIndex), 0);
        D_800ADB14 = pBuffer;
        D_800B00C8[1].pBuffer = pBuffer;
        requestIndex = 2;
    }

    requestOffset = requestIndex * 8;
    *(s16*)((u8*)D_800B00C8 + requestOffset) = 0;
    *(void**)((u8*)D_800B00C8 + requestOffset + 4) = NULL;
    ArchiveStartStreamQueue(D_800B00C8_queue, 0, 0);
    return -1;
}
#endif















// Check if there is a portrait w/ targetId that's free to use?
int FieldTextBoxCheckPortraitIdAvailable(int targetId) {
    int i;
    
    for (i = 0; i < FIELD_TEXTBOX_COUNT; i++) {
        if (g_FieldTextBoxes[i].visibility || g_FieldTextBoxes[i].portrait.shouldRenderPortrait != 1) {
            continue;
        }
        
        if (g_FieldTextBoxes[i].portrait.portraitID == targetId) {
            return -1;
        }
    }

    return 0;
}


extern s32 g_FieldArchiveStreamActive;
extern s32 g_FieldRequestCode;
extern s32 g_FieldStreamSceneActive;
extern s32 g_FieldActive;
extern s32 g_FieldTextBoxOpenCount;

// The dialog data the two text size lookups read; system.c owns its layout.
typedef struct FieldDialogData FieldDialogData;

extern FieldDialogData* g_FieldDialogs;
extern int DialogGetWidth(FieldDialogData* pDialogData, int dialogIndex);
extern int DialogGetHeight(FieldDialogData* pDialogData, int dialogIndex);
extern s32 FieldArchiveTryDataSync(void);
extern s32 func_8009C154(s32 faceId);
extern int FieldTextBoxHasFreeSlot(void);
extern int FieldTextBoxGetBottomIndex(void);
extern int FieldTextBoxAllocateTop(void);
extern void FieldTextBoxMarkInUse(int textBoxIndex);
extern void FieldProjectActorPointToScreen(int actorIndex, int* pScreenX, int* pScreenY, int height);
extern void func_8007F8DC(short x, short y, u16 dialogIndex, s32 textBoxIndex, s32 width,
                          s32 height, s32 curActorIndex, s32 actorIndex, s32 mode,
                          s32 flags, u32 faceFlags);

// Text box flag bits, see g_FieldTextBoxes[].flags in include/field/text_box.h.
#define FIELD_TEXT_BOX_FLAG_TOP 0x1
#define FIELD_TEXT_BOX_FLAG_NO_BORDER 0x40
#define FIELD_TEXT_BOX_FLAG_BOTTOM 0x80

// Where the window ends up relative to the actor, from the two bits the script
// byte at +4 keeps in its nibble.
#define FIELD_TEXT_BOX_POSITION_FROM_ACTOR 0
#define FIELD_TEXT_BOX_POSITION_ABOVE 1
#define FIELD_TEXT_BOX_POSITION_BELOW 2

// Narrowest window the layout will draw.
#define FIELD_TEXT_BOX_MIN_WIDTH 24

// Opens the text box a script instruction asked for: picks the slot, sizes the
// window from the dialog string and the instruction's mode, and records the
// layout in the text box table. Returns 0 when a box was opened, -1 otherwise.
s32 FieldTextBoxOpen(s32 actorIndex, s32 mode) {
    s32 foundIndex;
    s32 textBoxIndex;
    s32 x;
    s32 screenY;
    s32 left;
    s32 y;
    s32 projectedY;
    s32 width;
    s32 height;
    s32 visibleCount;
    s32 flagsUnion;
    s32 i;
    u32 dialogFlags;
    u32 faceFlags;
    s32 flags;
    u16 dialogIndex;

    g_FieldScriptMaxInstructionCount += 0x20;

    if (g_FieldArchiveStreamActive != 0 || g_FieldActive != 0 || g_FieldTextBoxOpenCount != 0 ||
        g_FieldRequestCode != FIELD_REQUEST_CODE_NONE ||
        (g_FieldStreamSceneActive == 0 && FieldArchiveTryDataSync() != 0)) {
        g_FieldScriptVMStopFlag = 1;
        return -1;
    }

    if (g_FieldScriptVMCurActor->faceId != FIELD_FACE_ID_NONE && func_8009C154(g_FieldScriptVMCurActor->faceId) == -1) {
        g_FieldScriptVMStopFlag = 1;
        return -1;
    }

    g_FieldTextBoxOpenCount++;

    if (FieldTextBoxFindCurrentActorTextBox(&foundIndex) != -1) {
        goto textBoxOpen;
    }

    g_FieldScriptMaxInstructionCount += 8;
    dialogIndex = FieldScriptVMGetInstructionArgument(1);

    if (FieldTextBoxHasFreeSlot() == 0) {
        textBoxIndex = FieldTextBoxAllocateTop();
    } else {
        textBoxIndex = FieldTextBoxGetBottomIndex();
        if (textBoxIndex != TEXT_BOX_UNINITIALIZED) {
            g_FieldTextBoxes[textBoxIndex].status = 0;
            g_FieldScriptVMStopFlag = 1;
            return -1;
        }
    }

    i = 0;
    visibleCount = 0;
    flagsUnion = 0;
    for (; i < FIELD_TEXTBOX_COUNT; i++) {
        if (g_FieldTextBoxes[i].visibility == 0) {
            visibleCount++;
            flagsUnion |= g_FieldTextBoxes[i].flags;
        }
    }

    width = DialogGetWidth(g_FieldDialogs, dialogIndex);
    height = DialogGetHeight(g_FieldDialogs, dialogIndex);

    if (mode == 0 || mode == 3) {
        if (g_FieldScriptVMCurActor->dialogWidth != 0) {
            width = g_FieldScriptVMCurActor->dialogWidth;
        }
        if (g_FieldScriptVMCurActor->dialogHeight != 0) {
            height = g_FieldScriptVMCurActor->dialogHeight;
        }
    }

    dialogFlags = g_FieldScriptVMCurActor->dialogFlags;
    g_FieldScriptVMCurActor->dialogFlags = dialogFlags & 0xFFFF;
    faceFlags = dialogFlags & 0xFFFF;
    if (SCRIPT_READ_U8_REL(3) != 0) {
        faceFlags = (dialogFlags & 0xFF00) | SCRIPT_READ_U8_REL(3);
        g_FieldScriptVMCurActor->dialogFlags = (dialogFlags & 0xFFFF) | (faceFlags << 16);
    }

    y = 0x10;
    switch ((faceFlags >> 4) & 0x3) {
    case FIELD_TEXT_BOX_POSITION_FROM_ACTOR:
        if (!(((g_FieldScriptVMCurActor->direction - (FieldGetCameraDirection() & 0xFFFF)) & MASK_8DIR_MOVEMENT_NUM_DIRECTIONS) < 5)) {
            if (flagsUnion & FIELD_TEXT_BOX_FLAG_BOTTOM) {
                goto layoutBelow;
            }
            if (visibleCount == 0) {
                goto layoutAbove;
            }
            goto layoutBelow;
        } else if (!(flagsUnion & FIELD_TEXT_BOX_FLAG_BOTTOM)) {
            goto layoutBelow;
        }
        // Falls through into the layout above the actor.
    case FIELD_TEXT_BOX_POSITION_ABOVE:
    layoutAbove:
        g_FieldTextBoxes[textBoxIndex].flags = FIELD_TEXT_BOX_FLAG_TOP;
        if (mode == 0 || mode == 3) {
            FieldProjectActorPointToScreen(actorIndex, &x, &screenY, -0x40);
            if (mode == 0) {
                projectedY = screenY;
                projectedY = projectedY - height * 14;
                y = projectedY - 0x24;
            } else {
                y = 0x14;
                x = 0xA0;
            }
            if (g_FieldScriptVMCurActor->faceId != FIELD_FACE_ID_NONE && !(faceFlags & 0x2)) {
                height = 4;
                if (width < FIELD_TEXT_BOX_MIN_WIDTH) {
                    width = FIELD_TEXT_BOX_MIN_WIDTH;
                }
                width += 0x11;
                y = 0x10;
            }
        } else {
            width = 0x48;
            height = 4;
            y = 0x10;
            x = 0xA0;
        }
        break;
    case FIELD_TEXT_BOX_POSITION_BELOW:
    layoutBelow:
        g_FieldTextBoxes[textBoxIndex].flags = FIELD_TEXT_BOX_FLAG_TOP | FIELD_TEXT_BOX_FLAG_BOTTOM;
        if (mode == 0 || mode == 3) {
            FieldProjectActorPointToScreen(actorIndex, &x, &screenY, -0x40);
            if (mode == 0) {
                y = screenY + 0x30;
            } else {
                y = 0x94;
                x = 0xA0;
            }
            if (g_FieldScriptVMCurActor->faceId != FIELD_FACE_ID_NONE && !(faceFlags & 0x2)) {
                if (width < FIELD_TEXT_BOX_MIN_WIDTH) {
                    width = FIELD_TEXT_BOX_MIN_WIDTH;
                }
                width += 0x11;
                height = 4;
                y = 0x94;
            }
        } else {
            y = 0x94;
            width = 0x48;
            height = 4;
            x = 0xA0;
        }
        break;
    }

    // Keep the window inside the visible area.
    i = 8;
    left = x - i - width * 2;
    if (left < 0xC) {
        left = 0xC;
    }
    i = 0x10;
    if (left + i + width * 4 >= 0x135) {
        left = 0x124 - width * 4;
    }
    if (y < 0x10) {
        y = 0x10;
    }
    i = 8;
    if (y + i + height * 14 >= 0xD5) {
        y = 0xCC - height * 14;
    }

    if (mode == 0 || mode == 3) {
        if (g_FieldScriptVMCurActor->dialogPixelWidth != 0) {
            left = g_FieldScriptVMCurActor->dialogPixelWidth;
        }
        if (g_FieldScriptVMCurActor->dialogPixelHeight != 0) {
            y = g_FieldScriptVMCurActor->dialogPixelHeight;
        }
        if (g_FieldScriptVMCurActor->dialogWidth != 0) {
            width = g_FieldScriptVMCurActor->dialogWidth;
        }
        if (g_FieldScriptVMCurActor->dialogHeight != 0) {
            height = g_FieldScriptVMCurActor->dialogHeight;
        }
        if (g_FieldScriptVMCurActor->faceId != FIELD_FACE_ID_NONE && !(faceFlags & 0x2)) {
            height = 4;
        }
    }

    if (faceFlags & FIELD_TEXT_BOX_FLAG_NO_BORDER) {
        g_FieldTextBoxes[textBoxIndex].flags |= FIELD_TEXT_BOX_FLAG_NO_BORDER;
    }

    flags = 0;
    if ((faceFlags & 0xC) == 0) {
        if ((((g_FieldActors[actorIndex].pActorData->rotation.vy >> 9) - (FieldGetCameraDirection() & 0xFFFF) + 1) & MASK_8DIR_MOVEMENT_NUM_DIRECTIONS) >= 4) {
            flags = 0x400;
        }
    } else if (faceFlags & 0x4) {
        flags = 0x400;
    }

    func_8007F8DC(left, y, dialogIndex, textBoxIndex, width, height, g_FieldCurActorIndex, actorIndex,
        mode, flags, faceFlags);
    FieldTextBoxMarkInUse(textBoxIndex);

    g_FieldScriptVMCurActor->rotation.vx |= 0x8000;
    g_FieldScriptVMCurActor->scriptInstructionPointer += 4;
    return 0;

textBoxOpen:
    g_FieldScriptVMStopFlag = 1;
    g_FieldTextBoxes[foundIndex].status = 0;
    return -1;
}
extern u16 g_FieldTextBoxInUseMask[];

void FieldTextBoxMarkInUse(int arg0) {
    g_FieldTextBoxInUseMask[0] |= 1 << arg0;
}
// find_first_unused()?
int FieldTextBoxFindCurrentActorTextBox(int* pTextBoxIndex) {
    int i;

    for (i = 0; i < FIELD_TEXTBOX_COUNT; i++) {
        if (g_FieldTextBoxes[i].ownerActorID == g_FieldCurActorIndex && g_FieldTextBoxes[i].visibility == 0) {
            *pTextBoxIndex = i;
            return 0;
        }
    }

    return -1;
}

u32 FieldScriptVMGetActorIndexOrDefault(int bytecodeOffset) {
    u32 nActorIndex = FieldScriptVMGetActorIndex(bytecodeOffset);
    if (nActorIndex == ACTOR_ID_INVALID) {
        return g_FieldPartyActorSlots;
    }
    return nActorIndex;
}

u32 FieldScriptVMGetActorIndex(int bytecodeOffset) {
    u32 actorID = SCRIPT_READ_U8_REL(bytecodeOffset);
    if (actorID == ACTOR_ID_INVALID) {
        actorID = g_FieldPartyActorSlots;  
    } else if (actorID == 0xFE) {
        actorID = D_8005A448;
    } else if (actorID == 0xFD) {
        actorID = D_8005A44C;
    } else if (actorID == 0xFB) {
        actorID = g_FieldCurActorIndex;
    }
    return actorID;
}


// Set up dialog window / text box
void FieldScriptVMHandlerSetTextBoxLayoutFromBytes(void) {
    g_FieldScriptVMCurActor->dialogPixelWidth = SCRIPT_READ_U8_REL(1) * 2;
    g_FieldScriptVMCurActor->dialogPixelHeight = SCRIPT_READ_U8_REL(2);
    g_FieldScriptVMCurActor->dialogWidth = SCRIPT_READ_U8_REL(3) * 3;
    g_FieldScriptVMCurActor->dialogHeight = SCRIPT_READ_U8_REL(4);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
}


// Set up dialog window / text box
void FieldScriptVMHandlerSetTextBoxLayoutFromArguments(void) {
    g_FieldScriptVMCurActor->dialogPixelWidth = FieldScriptVMGetArgument(1);
    g_FieldScriptVMCurActor->dialogPixelHeight = FieldScriptVMGetArgument(3);
    g_FieldScriptVMCurActor->dialogWidth = FieldScriptVMGetArgument(5) * 3;
    g_FieldScriptVMCurActor->dialogHeight = FieldScriptVMGetArgument(7);
    g_FieldScriptVMCurActor->dialogFlags = FieldScriptVMGetArgument(9);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 0xB;
}
