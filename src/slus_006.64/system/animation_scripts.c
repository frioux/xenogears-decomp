#include "common.h"
#include "field/actor.h"

/*
Matches on GCC 2.7.2-970404, ASPSX 2.67
Co-Authored-By: eagleflo <eagleflo@users.noreply.github.com>
*/
void* AnimScriptResolveVariablePointer(SpriteData* pSpriteData, u8* pIndex) {
    u8 index = *pIndex;
    if (!(index & 0x80)) {
        s32 signedIndex = (s8)index;
        return &pSpriteData->stack[(s8)pSpriteData->stackIndex + signedIndex];
    }
    return &pSpriteData->field_0x88[index & 0x7F];
}

INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/animation_scripts", func_8001FBE4);

s32 SpriteColorAddClamp(s32 color, s32 value) {
    color += value;
    if (color >= 0x100) {
        color = 0xFF;
    } else if (color < 0) {
        color = 0;
    }
    return color;
}

void SpriteSetSVec(SVEC* pVector, s16 x, s16 y, s16 z) {
    pVector->x = x;
    pVector->y = y;
    pVector->z = z;
}

void SpriteSetIVec3(IVEC3* pVector, s32 x, s32 y, s32 z) {
    pVector->x = x;
    pVector->y = y;
    pVector->z = z;
}

void SpriteCopySVec(SVEC* pDest, SVEC* pSrc) {
    pDest->x = pSrc->x;
    pDest->y = pSrc->y;
    pDest->z = pSrc->z;
}

void SpriteCopyIVec3(IVEC3* pDest, IVEC3* pSrc) {
    pDest->x = pSrc->x;
    pDest->y = pSrc->y;
    pDest->z = pSrc->z;
}

void SpriteSetSemiTransparent(SpriteData* pSpriteData) {
    pSpriteData->prim |= 1;
    func_8001F6B0(pSpriteData);
}

void SpriteSetColor(SpriteData *pSpriteData, u8 red, u8 green, u8 blue) {
    pSpriteData->red = red;
    pSpriteData->green = green;
    pSpriteData->blue = blue;
    pSpriteData->prim &= 0xFE;
    func_8001F6B0(pSpriteData);
}

void SpriteSetSpeedScale(SpriteData* pSpriteData, u32 animIndex) {
    pSpriteData->flags_0xAC.flags =
        (pSpriteData->flags_0xAC.flags & 0xFFF8007F) | ((animIndex & 0xFFF) << 7);
}

void SpriteSetSpecialAnimFile(SpriteData* pSpriteData, void* pAnimFile) {
    pSpriteData->pSpecialAnimFile = pAnimFile;
}

void SpriteSetCallback(SpriteData* pSpriteData, void* pCallback) {
    pSpriteData->field_0x68 = pCallback;
}

void SpriteSetCoordShift(SpriteData* pSpriteData, u32 value) {
    pSpriteData->field_0x40 = (pSpriteData->field_0x40 & 0xFFFFE0FF) | ((value & 0x1F) << 8);
}

// stackIndex is a signed offset into stack[] (pushes move it below zero), even
// though the field itself is a u8.
/*
Matches on GCC 2.7.2-970404, ASPSX 2.67
Co-Authored-By: Mc-muffin <Mc-muffin@users.noreply.github.com>
*/
u_char AnimScriptStackPopU8(SpriteData* pSpriteData) {
    u_char nStackValue;

    nStackValue = pSpriteData->stack[(s8)pSpriteData->stackIndex];
    pSpriteData->stackIndex++;
    return nStackValue;
}

s16 AnimScriptStackPopU16(SpriteData* pSpriteData) {
    s8 stackIndex = (s8)pSpriteData->stackIndex;
    s16 value = pSpriteData->stack[stackIndex] + (pSpriteData->stack[stackIndex + 1] << 8);

    pSpriteData->stackIndex += 2;
    return value;
}

s32 AnimScriptStackPopU24(SpriteData* pSpriteData) {
    s8 stackIndex = (s8)pSpriteData->stackIndex;
    s32 value = pSpriteData->stack[stackIndex] + (pSpriteData->stack[stackIndex + 1] << 8) +
                (pSpriteData->stack[stackIndex + 2] << 16);

    pSpriteData->stackIndex += 3;
    return value;
}

void AnimScriptStackPushU8(SpriteData* pSpriteData, u8 value) {
    pSpriteData->stackIndex -= 1;
    pSpriteData->stack[(s8)pSpriteData->stackIndex] = value;
}

void AnimScriptStackPushU16(SpriteData* pSpriteData, u16 value) {
    pSpriteData->stackIndex -= 2;
    pSpriteData->stack[(s8)pSpriteData->stackIndex] = value;
    pSpriteData->stack[(s8)pSpriteData->stackIndex + 1] = value >> 8;
}

void AnimScriptStackPushU24(SpriteData* pSpriteData, s32 value) {
    pSpriteData->stackIndex -= 3;
    pSpriteData->stack[(s8)pSpriteData->stackIndex] = value;
    pSpriteData->stack[(s8)pSpriteData->stackIndex + 1] = value >> 8;
    pSpriteData->stack[(s8)pSpriteData->stackIndex + 2] = value >> 16;
}

void SpriteSetPositionXZ(SpriteData* pSpriteData, s32 x, s32 z) {
    pSpriteData->position.z = z << 16;
    pSpriteData->position.x = x << 16;
}

// Animation state copied in and out of a script suspension record (see SpriteRestoreAnimState).
// The offsets are the record's own, not SpriteData's.
typedef struct {
    /* 0x00 */ IVEC3 position; // SpriteData.position
    /* 0x0C */ s32 pad0C;
    /* 0x10 */ u16 field_0x80; // SpriteData.field_0x80
    /* 0x12 */ u16 animIndex; // flags_0xA8 bits 11..16
    /* 0x14 */ s16 animId; // top byte of flags_0xAC
    /* 0x16 */ s16 animFlags; // low byte of flags_0xB0
    /* 0x18 */ s16 scriptIndex; // flags_0xA8 bits 22..27
    /* 0x1C */ s32 field_0x1C; // field_0x7C->field_0x0
    /* 0x20 */ s32 field_0x20; // field_0x7C->field_0x4
    /* 0x24 */ u16 scaleX; // SpriteData.pBase->scale
    /* 0x26 */ u16 scaleY;
    /* 0x28 */ u16 scaleZ;
    /* 0x2A */ u16 scale; // SpriteData.scale
    /* 0x2C */ u16 field_0x82; // SpriteData.field_0x82
} SpriteAnimState; // Size: 0x30

extern s32 g_AnimScriptExtraTicks;
extern void AnimScriptTick(SpriteData* pSpriteData);
extern void SpritePlayAnimation(SpriteData* pSpriteData, s32 animId);

// flags_0xAC keeps the animation id in its top byte and flags_0xB0 the animation
// flag byte in its low byte.
void SpriteRestoreAnimState(SpriteData* pSpriteData, SpriteAnimState* pState) {
    s32 savedRenderContext = g_AnimScriptExtraTicks;

    g_AnimScriptExtraTicks = 0;
    pSpriteData->field_0x80 = pState->field_0x80;
    pSpriteData->flags_0xAC.bytes[3] = (u8)pState->animId;
    pSpriteData->flags_0xB0.bytes[0] = (u8)pState->animFlags;
    pSpriteData->pBase->scale.x = pState->scaleX;
    pSpriteData->pBase->scale.y = pState->scaleY;
    pSpriteData->pBase->scale.z = pState->scaleZ;
    pSpriteData->field_0x82 = pState->field_0x82;
    pSpriteData->scale = pState->scale;
    SpritePlayAnimation(pSpriteData, (s8)pSpriteData->flags_0xAC.bytes[3]);
    while (((u32)pSpriteData->flags_0xA8 >> 22 & 0x3F) != pState->scriptIndex) {
        AnimScriptTick(pSpriteData);
        pSpriteData->position.x += pSpriteData->step.x;
        pSpriteData->position.z += pSpriteData->step.z;
        pSpriteData->position.y += pSpriteData->step.y;
        pSpriteData->step.y += pSpriteData->gravity;
    }
    pSpriteData->position.x = pState->position.x;
    pSpriteData->position.y = pState->position.y;
    pSpriteData->position.z = pState->position.z;
    ((SpriteDataI3*)pSpriteData->field_0x7C)->field_0x0 = pState->field_0x1C;
    ((SpriteDataI3*)pSpriteData->field_0x7C)->field_0x4 = pState->field_0x20;
    g_AnimScriptExtraTicks = savedRenderContext;
}

void SpriteSaveAnimState(SpriteData* pSpriteData, SpriteAnimState* pState) {
    pState->position.x = pSpriteData->position.x;
    pState->position.y = pSpriteData->position.y;
    pState->position.z = pSpriteData->position.z;
    pState->field_0x80 = (u16)pSpriteData->field_0x80;
    pState->animIndex = (u32)pSpriteData->flags_0xA8 >> 11 & 0x3F;
    pState->animId = (s8)pSpriteData->flags_0xAC.bytes[3];
    pState->animFlags = (s8)pSpriteData->flags_0xB0.bytes[0];
    pState->scriptIndex = (u32)pSpriteData->flags_0xA8 >> 22 & 0x3F;
    pState->field_0x1C = ((SpriteDataI3*)pSpriteData->field_0x7C)->field_0x0;
    pState->field_0x20 = ((SpriteDataI3*)pSpriteData->field_0x7C)->field_0x4;
    pState->scaleX = (u16)pSpriteData->pBase->scale.x;
    pState->scaleY = (u16)pSpriteData->pBase->scale.y;
    pState->scaleZ = (u16)pSpriteData->pBase->scale.z;
    pState->field_0x82 = (u16)pSpriteData->field_0x82;
    pState->scale = (u16)pSpriteData->scale;
}

void SpriteSetFieldB0(SpriteData* pSpriteData, u8 value) {
    pSpriteData->flags_0xB0.bytes[0] = value;
}

void SpriteSetMoveSpeed(SpriteData* pSpriteData, s32 moveSpeed) {
    pSpriteData->moveSpeed = moveSpeed;
    SpriteUpdateMoveStep(pSpriteData);
}

void SpriteSetDirection(SpriteData* pSpriteData, s16 direction) {
    pSpriteData->direction = direction;
    SpriteUpdateMoveStep(pSpriteData);
}

void SpriteSetScale(SpriteData* pSpriteData, short scale) {
    SpriteDataI1* pBase = pSpriteData->pBase;
    if (pBase) {
        pSpriteData->scale = scale;
        pBase->scale.z = scale;
        pBase->scale.y = scale;
        pBase->scale.x = scale;
        pSpriteData->field_0x3C_6 = 0x1;
    }
}

// Recompute transform matrix if flag is set
void SpriteUpdateTransformMatrix(SpriteData* pSpriteData) {
    if (pSpriteData->field_0x3C_6 & 0x1) {
        SpriteComputeTransformMatrix(pSpriteData);
        pSpriteData->field_0x3C_6 = 0x0;
    }
}

extern MATRIX D_80018644;

void SpriteComputeTransformMatrix(SpriteData* pSpriteData) {
    VECTOR unused;
    VECTOR scale;
    VECTOR scale2;
    MATRIX rotationMatrix;
    MATRIX transformMatrix;
    
    if (!(pSpriteData->field_0x40 & 1)) {
        scale.vx = pSpriteData->pBase->scale.x;
        scale.vy = pSpriteData->pBase->scale.y;
        scale.vz = pSpriteData->pBase->scale.z;
        RotMatrix(&pSpriteData->pBase->rotation, &pSpriteData->pBase->transformMatrix);
        ScaleMatrixL(&pSpriteData->pBase->transformMatrix, &scale);
    } else {
        transformMatrix = D_80018644;
        scale2.vx = pSpriteData->pBase->scale.x;
        scale2.vy = pSpriteData->pBase->scale.y;
        scale2.vz = pSpriteData->pBase->scale.z;
        ScaleMatrixL(&transformMatrix, &scale2);
        RotMatrix(&pSpriteData->pBase->rotation, &rotationMatrix);
        MulMatrix0(&rotationMatrix, &transformMatrix, &pSpriteData->pBase->transformMatrix);
    }
    if (pSpriteData->field_0x3A) {
        scale.vx = pSpriteData->field_0x3A >> 1;
        scale.vy = pSpriteData->field_0x3A >> 1;
        scale.vz = pSpriteData->field_0x3A >> 1;
        ScaleMatrix(&pSpriteData->pBase->transformMatrix, &scale);
    }
}

// Set animation package
extern u8 g_IsBattle;
extern u8 g_BattleStageFileLoadDone;
extern u8 g_BattleRequestedStageFileId;

void SpriteSetupAnimPackage(SpriteAnimPackage* pAnimPackage, SpriteAnimPackageFileHeader* pAnimPackageFile, SVEC2 tex,
                   SVEC2 clut, u32 field_0x3C_1) {
    s32 numAnimations;

    pAnimPackage->tex = tex;
    pAnimPackage->clut = clut;
    pAnimPackage->pPalette = (void*)(pAnimPackageFile->paletteOffset + (mem_addr)pAnimPackageFile);
    pAnimPackage->pFrames = (void*)(pAnimPackageFile->framesOffset + (mem_addr)pAnimPackageFile);
    pAnimPackage->pAnimations = (void*)(pAnimPackageFile->animationsOffset + (mem_addr)pAnimPackageFile);
    g_BattleStageFileLoadDone = 0;

    if (g_IsBattle) {
        numAnimations = (*(u16*)pAnimPackage->pAnimations >> 6) & 0x3F;

        if (numAnimations != 0) {
            g_BattleRequestedStageFileId = numAnimations;
        }
    }
}

extern s32 SpriteAnimPackageTestFlag8000(void*);
extern void SpriteSetupAnimPackage(SpriteAnimPackage*, SpriteAnimPackageFileHeader*, SVEC2, SVEC2, u32);

void SpriteSetAnimFile(SpriteData* pSprite, SpriteAnimPackageFileHeader* pAnimPackageFile) {
    SpriteAnimPackage* pAnimPackage;
    SVEC2 unused[2];

    pAnimPackage = pSprite->pVramData;
    if (pAnimPackageFile) {
        if (pAnimPackageFile != pSprite->pCurAnimFile) {
            SpriteSetupAnimPackage(pAnimPackage, pAnimPackageFile, pAnimPackage->tex, pAnimPackage->clut, pSprite->field_0x3C_1);
            pSprite->pCurAnimFile = pAnimPackageFile;
            pSprite->field_0x3C_3 = 1;
        }

        // Is battle?
        if (g_IsBattle) {
            // Is not VRAM Pre-backed?
            if (!SpriteAnimPackageTestFlag8000(pAnimPackage->pFrames)) {
                pAnimPackage->tex.y = 0x100;
                pAnimPackage->tex.x = 0x300;
                return;
            }
            pAnimPackage->tex = *(SVEC2*)(pSprite->field_0x7C + 0xE);
        }
    }
}

// Select the animation group for an animation id and restart the script: the id's
// low bits pick an entry in the current animation's offset table, whose target
// becomes the frame list, and a group change re-runs the VM from the new script.
//
/* Best: 74.09% (668 bytes, 167 insns; retail is 688 bytes, 172 insns - five `move`s
   short, all of them register shuffles). Structure is right: the switch is the case TREE
   (beq 1 / slti 2 / beqz 0 - so the switch index must be a u8 local, an s32 one makes a
   comparison CHAIN), the case-1 <3 and case-2 <5 arms are ONE shared block (gcc tail merge,
   so writing both arms identically is correct), and every arm's sequence is present.
   The residual is ONE register: retail keeps the raw animId in $a3 for the whole switch and
   therefore frees $a1 to hold the parity computation IN PLACE (sll/sra/addiu/andi a1), while
   every compile here gives the copy $a0 (copy declared first) or $a2 (any other order) and
   the parity temp $v0, so all four argument registers shift and the arms take different
   temporaries - the 5 missing instructions are the `move`s that follow from that.
   MEASURED: (a) the entry copy `s32 index = animId` must exist and must be REASSIGNED in
   case 1/2 (that is what stops copy-propagation) - without it there is no `move a3,a1` at
   all (73.54%, and 73.54% again when the case-1/2 index expressions are written off `index`
   instead of `animId`, which lets gcc coalesce the copy away, 664 bytes); (b) the parity as
   its own local `s32 parity = ((s16)animId + 0x400) & 1` is worth +0.55 (73.54 -> 74.09,
   same 668 bytes); (c) declaration ORDER of those two locals only moves the copy between
   $a0 and $a2 (both 74.09%), never to retail's $a3; (d) a named `s16 sAnimId = animId` for
   the parity instead of the cast is 73.51%. Facts: arg is s32 (field_0x80 = arg is `sh` of
   the raw, and case 0 uses arg + 0x400 with no sign-extend); `(s16)animId + 0x400 & 1` sets
   bit 2 of flags_0xAC; prevGroup = (flags_0xA8 >> 17) & 7 is recomputed and compared after
   the switch; case 0 = raw id, entry 0 of the u16 table at anim + 4; case 1 index =
   ((s16)animId + 0x600) >> 10 & 3, index 3 uses entry 1 (anim + 6) and sets bit 2; case 2
   index = ((s16)animId + 0x500) >> 9 & 7, 5..7 remapped as (index - 5) ^ 3; cases 1/2 write
   flags_0xA8 = (flags & 0xFFF1FFFF) | ((index & 7) << 17); the group-changed tail saves
   animScriptWaitTimer around SpriteAnimScriptRunCommands(pSpriteData, old pSpriteBytecode, flags >> 22 & 0x3F)
   and the function ends by mirroring flags_0xAC bit 3 ^ bit 2 into bit 3 of the word at 0x3C. */

// REDO (round 413): un-parked, re-measured 74.09% (668 bytes, 167 insns); retail is 688/172,
// so it is still five `move`s short. Measured this round, each on its own:
//  (e) the arm offset GROUPED - pAnimation + (index * 2 + 4) in both the load and the add
//      base - is worth 74.09 -> 74.33 at the same 668/167: retail adds the 4 to the OFFSET
//      register (addiu a0,a0,0x4) where every ungrouped spelling adds it to the loaded u16.
//  (f) computing parity and the id copy in STATEMENT order (parity first, index = animId
//      after it) only moves the copy from a0 to a2; the copy is still emitted first and
//      parity still lands in v0, never retail's in-place a1.
//  (g) a second local armIndex = index for the arms is coalesced away: 74.09, 167 insns.
//  (h) preset screen: gcc-2.6.0 -O2 scores 71.56 and gcc-2.7.2-cdk -O3 is rejected by cc1,
//      so the unit's cdk -O2 is not the cause.
// WHY THE FIVE MOVES ARE NOT WRITABLE: retail's copies (a3 = id at entry, v1 = pAnim in case
// 0, a3 + a0 = index in case 1, a0 + a3 = index in case 2) all exist because retail's arms
// run at higher register pressure - its index has to survive the arm in a3 while a0/a1 hold
// the arm's temps. Our compile keeps the same live value in the already-dead a1 and needs no
// second copy, so five coalescings happen and no source statement adds a live value back.
// The permuter was not run: at 74% with five allocator-pressure moves (not a shuffle) it
// cannot help.
// ROUND 426 (redo), re-measured 74.33% (668 bytes, 167 insns) - the parked body already
// carries the grouped arm offset (e). The entry block below is the whole remaining gap:
// retail does `addu a3,a1,zero` (raw id copy) and then the parity chain IN PLACE in $a1
// (`sll a1,a1,16 / sra / addiu 0x400 / andi 0x1`), while every spelling here computes the
// chain into a fresh $v0 and keeps the raw id in the argument register, so $v0/$v1 swap and
// the three case-arm `move`s (a3/a0 in case 1, a0/a3 in case 2) never appear: 688-668 = 5.
// Measured this round, each on its own:
//  (i) parity as an s16 INTERMEDIATE, `parity = (s16)animId + 0x400; if (parity & 1)` with
//      prevGroup between the two: 73.77 / 664 (the copy `index = animId` disappears and the
//      chain is still $v0).
//  (j) `index = animId; ... parity = animId; parity = (s16)parity + 0x400;` (a copy that the
//      chain then destroys, which should make $a3 necessary): 73.77 / 664, identical code -
//      copy-prop folds the two initialisations into one `(s16)animId + 0x400` and drops the
//      copy, so the copy still does not exist.
//  (k) splitting the chain (`parity = (s16)animId; parity += 0x400;`) and even assigning the
//      result back INTO the parameter (`animId = parity; if (animId & 1)`) 73.77 / 664: gcc
//      2.7.2-cdk never makes the parameter's own register self-modifying here, it always
//      materialises (s16)x + K in a new $v0.
//  (l) the m2c draft shape (flag value through a temp variable instead of |= / &= ~, the two
//      arm tests inverted to `>=`, the whole body wrapped in `if (pDefaultAnimFile != NULL)`):
//      60.69 / 596, 149 insns - it loses the tail-merged case-1/2 arm block, so it is a
//      different structure, not a closer allocation.
// Conclusion: the copy and the two case-arm moves are not reachable from source with this
// compiler; the park is the honest ceiling. Do not re-try (i)-(l).
// ROUND 439 (redo), re-measured 74.33% (668 bytes, 167 insns; retail 688/172). New measurements this round, each on its own:
//   (m) entry statement order index-first (retail's move a3,a1 precedes sh a1,0x80), i.e.
//       index = animId; field_0x80 = animId; parity = ...; prevGroup = ...; if (parity):
//       74.33 / 668 / 167 - the copy just moves from a2 to a0 and the entry gap is unchanged.
//   (n) the arm-copy shape m2c prints (a separate arm index local, the arm reading it and the
//       flags tail reading the surviving index, so both are live at the slti): gcc coalesces the
//       pair away, 74.33 / 668 / 167, i.e. the same as (g).
//   (o) retail's tail loads animScriptWaitTimer with lh where every compile here emits lhu (the
//       field is s16 in include/field/actor.h and the loaded value only feeds the sh back); a
//       (s16) cast cannot force lh. One instruction, same size, not the gap.
// A fresh m2c_draft.sh body was read: its only shape not already in the body below is (n), and
// its flag-word-through-a-temp form is the 60.69 (l). No new best after five scored runs, so the
// park stands: the five missing instructions are the entry copy into a3 and the two case-arm
// moves, which need retail's a1-in-place parity chain.
// ROUND 552 (redo): re-measured 74.33% (668 bytes, 167 insns; retail 688/172) - unchanged and still
// the five missing copies. New data points, each measured on its own:
//  (p) preset screen, no compiler fixed it: plain 2.7.2 -O2 73.40, gcc-2.7.2-cdk -O1 63.08,
//      cdk -O2 with -G0 74.33 (identical - this function touches no gp symbol), so cdk -O2 is
//      the ceiling and the unit is not mixed.
//  (q) one permuter run on this body: PERMUTER_BETTER base=4164 best=3510 in 4 minutes, and its
//      only edit is a temp for the case-2 >=5 arm (pEntry = pAnimation + index * 2, loaded and
//      added through the temp). Ported and re-measured: 74.33% / 668 / 167 - gcc coalesces the
//      temp away, so that 'find' is a permuter-metric artefact, not a code change. Do not run
//      the permuter here again; it has nothing to bite on (the gap is 5 copies, not a shuffle).
// Conclusion stands: our build reuses a dead call-clobbered temp where retail allocates a fresh
// register (case-0 move v1,a2; the case-1 a3+a0 and case-2 a0+a3 pairs; the entry id copy into
// a3), and no source statement puts that live value back.
// ROUND 597 (redo): re-measured the parked body at 74.33% (668 / 167; retail 688 / 172). Two new
// measurements, each on its own:
//  (r) the sum's C operand order flipped to value-first (`*(u16*)(p) + (u32)(p)`) in all four
//      field_0x54 assignments: 65.17 / 708 / 177 - retail's `addu a0,a0,a2` (loaded u16 first) is a
//      codegen consequence, not the source order; pointer-first is right.
//  (s) the loaded u16 through ONE `s32 frameOffset` local in the case-0 arm and both <N arms, so the
//      load is not adjacent to its use: 75.17 / 664 / 166 - a new BEST percentage (+0.84), and it
//      removes two of the three load-delay nops that retail fills with other work, but that leaves
//      the body six instructions short of retail instead of five, so it still cannot link. This is
//      the parked body: a future lane wants the smaller shape, and the missing copies (not this)
//      are what a match needs.
// The residual is the whole-function allocation divergence, unchanged: retail's copy at entry is
// $a3 and its parity chain runs IN PLACE in $a1 (so animId is dead after the `sh a1,0x80`), and
// every later arm lands in $a0-$a3, while every spelling here either keeps animId live in $a1 for
// the case-1/2 chains or coalesces the copy into it and puts parity in $v0 - all four argument
// registers then shift and the arms take $v0/$v1 temporaries. Two facts say the parameter is s32
// with explicit (s16) casts, not s16 (the `sh` of the raw value precedes the sll/sra pair, so the
// param is not treated as sign-extended), which is why an s16 parameter was not measured.
// ROUND 637 (redo): re-measured the round-597 body at 75.17% (664 / 166; retail 688 / 172), then a new
// BEST 76.16% (672 / 168) with three changes ported together, each measured on its own first:
//  (t) a declared s16 anim local holding just the extension (anim = (s16)animId; parity =
//      (anim + 0x400) & 1;) instead of the fused expression: 75.17 / 664 / 166, but the entry copy
//      finally appears (move a0,a1; retail: a3) - a separate s16 pseudo stops cse coalescing it
//      into the parameter. The parity chain still lands in v0, not a1.
//  (u) writing the parameter in place (animId = (s16)animId + 0x400; parity = animId & 1; after
//      index = animId): 74.70 / 660 / 165 - gcc extends into v0 and adds into a0, so a1 survives
//      and the arms still read it; no entry copy.
//  (v) the arm frames: offset *= 2 in the two <N arms with the load spelled
//      *(u16*)(pAnimation + (offset + 4)), and the flags tail reading a second variable group
//      ((group & 0x7) << 17): 75.90 / 664 / 166, then group declared u8: 76.16 / 672 / 168.
//      The u8 subreg is what blocks cse: each arm now emits ONE copy (move a2,a1, the tail's
//      group) instead of none. Retail emits TWO per arm (a3 = group, a0 = the frame offset, which it
//      then shifts in place with sll a0,a0,1 / addiu a0,a0,4); our offset still propagates
//      into index's register and its *2 goes to a fresh temp, which is the 4-insn gap left.
//  (w) the <N test on offset instead of index: identical (76.16 / 672 / 168) - the two are provably
//      equal at that point.
// So the residual is now 4 instructions: the second per-arm copy, which needs the arm's offset
// variable to be as un-propagatable as group is (a narrow type costs an andi/sll-sra at its uses,
// so no zero-cost spelling was found) and retail's a1-in-place parity chain. 168 + 4 = 172 exactly.
// Do not re-try (t)-(w) as separate edits; they interact.
// ROUND 659 (redo): re-measured the parked body at 76.16% (672 / 168; retail 688 / 172) - the note is
// honest. Three structural measurements this round, each on its own, none a new best:
//  (x) `offset` declared u8 (the note's own "as un-propagatable as group" hypothesis, never measured):
//      74.33 / 680 / 170 - the narrower type DOES buy the arm copies (+2 insns) but the masking costs
//      more elsewhere than the copies are worth.
//  (y) `offset` declared s16: 72.35 / 704 / 176 - the copies appear too and then two extension pairs
//      inflate the body past retail. So `offset` is a wide (s32) source variable in retail; the two
//      per-arm copies do not come from a narrow arm variable.
//  (z) one variable instead of group+offset (the arms and the flags tails both read `index`, the >=
//      arms reassign it, arm offsets spelled `index * 2 + 4`, no `*= 2`): 68.73 / 648 / 162 - the
//      copies disappear and the body loses 6 more instructions, so retail really does have the two
//      variables and the in-place `offset *= 2`.
// The gap is unchanged and is not a type question: retail keeps index in a THIRD register (a3 for the
// group, a0 for the arm offset it then doubles in place) where our compile always coalesces the arm
// offset into index's dead register. u8/s16 offset are the two ways to block that coalescing and both
// cost more than they buy; do not re-try them or (z).
// 
// ROUND 679 (redo): re-measured 76.16% (672 / 168; retail 688 / 172) - the round-637 body is honest.
// Two shapes the earlier notes listed as never measured, each on its own this round:
//  (aa) an s16 PARAMETER (`void func_800223B0(SpriteData* pSpriteData, s16 animId)`, the note's own
//       never-measured hypothesis, with the `anim` local and the (s16) casts dropped): 75.75 / 668 /
//       167 - the entry copy disappears entirely (the parity chain runs in $v0 while $a1 stays live
//       for the arms, exactly the (k)/(t) shape), so an s16 parameter is NOT what retail had.
//  (bb) the two arm locals block-scoped inside their case bodies (`case 1: { s32 offset; u8 group;`)
//       so their pseudo numbers change: 62.84 / 744 / 186 - gcc then keeps the whole arm index at
//       s32 and loses the tail merge; much worse. Do not re-try.
// ROUND 700 (redo): re-measured 76.16% (672 / 168; retail 688 / 172) - the round-637 body is honest.
//  (cc) THE ARMS READ RETAIL'S ENTRY COPY (`$a3`), NOT THE PARAMETER: retail's three switch chains are
//       `addiu v0,a3,0x400`, `sll v0,a3,16` twice, i.e. they read the copied variable, while this body
//       spells them `(s16)animId + K`. Rewriting both arm chains as `(s16)index + K` (the one spelling
//       the notes never measured) LOSES the copy rather than fixing it: 75.60 / 668 / 167, and case 0
//       becomes `addiu v0,a1,0x400` - so gcc's copy-propagation merges `index` and the parameter no
//       matter which of the two the arms read, and the entry copy can only appear if something keeps
//       them interfering. Combined with the in-place write `animId = (s16)animId + 0x400` the result is
//       also 167 (the redefinition lands in v0 and frees a1 for index), so the two edits do not compose.
//  (dd) preset screen: gcc-2.6.0-psx 74.5 (never measured before; cdk -O2 -G8 76.16 is still the best),
//       so the unit's XenoGraphics preset is right and the residual is not a compiler choice.
// The residual is unchanged and is the two per-arm copies (retail keeps index, group AND the arm
// offset in three registers: `move a3,v0; move a0,v0`; our compile coalesces offset into index
// because offset == index until the >= arm reassigns one of them).
// ROUND 719 (redo): re-measured the round-637 body at 76.16% (672 / 168; retail 688 / 172), then a new
// BEST 77.08% (668 / 167) with ONE edit: in case 0 the frame word is loaded BEFORE the field_0x5C
// store (frameOffset = *(u16*)(pAnimation + 4); then field_0x5C = pAnimation + 6;). That fills
// retail's lhu delay slot and deletes our one extra `nop` (672 -> 668), and retail's own order shows
// the load really precedes the +6 store in the source. Two compositions of the old notes, each measured
// this round on its own and both worse than 77.08:
//  (ee) (cc)+(u) TOGETHER, which is the shape that should break the entry deadlock (parameter written in
//       place so `index` cannot be copy-propagated into it, arms reading index): 76.50 / 664 / 166 -
//       gcc still lands the parity chain in $v0 and frees $a1 for index, exactly as (u) alone did.
//  (ff) (cc) alone on top of the case-0 reorder (arms read (s16)index, parameter untouched): 76.50 / 664 /
//       166 - byte-identical to (ee), so the two spellings are the same object; the entry copy is lost.
//  (gg) preset screen: cdk -O3 -G8 scores the same 76.16 on the pre-reorder body (never measured before),
//       so the residual is not the unit's -O level either.
// The residual after the reorder is the same 5 instructions: retail's entry copy into $a3 (with its parity
// chain running in place in $a1), its two per-arm copies (move a3,v0 / move a0,v0) and case 0's
// move v1,a2 - four places where retail keeps a second live copy of a value our allocator coalesces.
// ROUND 728 (redo): re-measured the round-719 body at 77.08% (668 / 167; retail 688 / 172), then a new BEST 77.17% (668 / 167, 167 differing lines) with ONE edit: moving the s16 extension and the parity chain (anim = (s16)animId; parity = (anim + 0x400) & 1;) ABOVE the index copy and the field_0x80 store. The store then reads the index register (sh a0,128) instead of the parameter, so the parameter is dead earlier; the size and instruction count do not change, only the ordering similarity.
//  (hh) the same body with the three arm chains reading the s16 local (index = ((anim + 0x600) >> 10) & 0x3, anim then live across the switch): 77.08 / 668 / 167 - the extra live value does not buy the entry copy, and it is otherwise the same object. Do not re-try.
//  (ii) m2c draft re-read this round: same structure as (l) above (flag word through a temp, body wrapped in if (!= NULL)) and its arm-test inversion, already measured 60.69. Nothing new.
// The residual is unchanged: 5 instructions (retail's entry copy move a3,a1 with the parity chain running in place in a1, retail's per-arm move a3,v0 / move a0,v0 pairs and case 0's move v1,a2). Every spelling reaches 668/167 or worse; the gap is the allocator keeping ONE live copy of the id where retail keeps two.
// ROUND 756 (redo): re-measured the round-728 body at 77.17% (668 / 167; retail 688 / 172) - the note is honest - and confirmed the residual composition instruction by instruction: 2 of the 5 are the per-arm group/offset copies (retail move a3,v0 + move a0,v0 in case 1, addu a0/v1 + addu a3/v1 in case 2), 1 is case 0's move v1,a2 (pAnimation copied before its in-place +6), 1 is the entry move a3,a1, and 1 is the tail's fresh lw v0,168 after the switch (cse keeps our a2 across the switch where retail reloads). The head deadlock is circular, which is why every spelling lands at 167: the arms read (s16)animId, so the parameter is live into the switch and the s16 chain cannot run in place in a1 (it takes v0); making the arms read the copy (lever cc) lets the copy coalesce away, so the chain keeps its register but the move reappears. Two levers consulted, both closed: a-a-surviving-copy-of-a-live-pointer-re-allocates-the-whole-function (a copy that survives the coalescer costs a callee-saved register and mirrors everything) and a-global-that-retail-reloads-per-region-is-not-one-long-lived-cse-value (the 1-instruction tail reload). (jj) NEW this round: index as a declaration initialiser (s32 index = animId; at the top, statement removed) is 77.08 / 668 / 175 differing lines - the copy still does not survive at entry and only the ordering moves. convertible.py: the unit is convertible (1 stub left, func_8001FBE4), nothing here is BLOCKED.
// ROUND 770 (redo): re-measured the round-728 body at 77.17% (668 / 167; retail 688 / 172) - the note is
// honest. One new composition, the last untried route to retail's in-place parity chain: REASSIGN THE
// PARAMETER for the chain and let the arms read a never-reassigned copy (`index = animId; pSpriteData->
// field_0x80 = animId; animId = (s16)animId + 0x400; if (animId & 1)`, cases 1/2 reading `(s16)index`),
// so that $a1 should fall free after the store and the chain should land in it. It does not: the copy is
// LOST and the object is 76.50 / 664 / 166 (`sll v0,a1,16`, no `move`), because with the chain no longer
// reading the original value `index` and `animId` are the same SSA value, so one pseudo holds both and
// the chain takes $v0. That closes the axis: the copy survives only while the ARMS keep `animId` live
// (which is what pins $a1 and forces the chain to $v0), and the whole 5-instruction residual is then one
// {a0,a2,a3} rotation of the long-lived arm index - retail $a3 (offset $a0, pAnimation $a2), ours $a0
// (pAnimation $a3) - i.e. global_alloc's choice for one cross-block pseudo, not a source statement.
// Park stands at 77.17%. Do not re-brief.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/animation_scripts", func_800223B0);
#else
void func_800223B0(SpriteData* pSpriteData, s32 animId) {
    s32 prevGroup;
    s32 parity;
    s32 index;
    u8 group;
    s32 offset;
    s16 anim;
    u8 animGroup;
    u32 field0x3C;
    s32 newVar;
    u8* pAnimation;
    s16 waitTimer;
    s32 frameOffset;
    s32 scriptIndex;
    void* pOldBytecode;

    anim = (s16)animId;
    parity = (anim + 0x400) & 1;
    index = animId;
    pSpriteData->field_0x80 = animId;
    prevGroup = ((u32)pSpriteData->flags_0xA8 >> 17) & 0x7;
    if (parity) {
        pSpriteData->flags_0xAC.flags |= 4;
    } else {
        pSpriteData->flags_0xAC.flags &= ~4;
    }
    if (pSpriteData->pDefaultAnimFile == NULL) {
        return;
    }
    animGroup = ((u32)pSpriteData->flags_0xA8 >> 20) & 0x3;
    switch (animGroup) {
    case 0:
        if (((index + 0x400) & 0xFFF) >= 0x801) {
            pSpriteData->flags_0xAC.flags |= 4;
        } else {
            pSpriteData->flags_0xAC.flags &= ~4;
        }
        pAnimation = pSpriteData->pCurAnimation;
        pSpriteData->flags_0xA8 &= 0xFFF1FFFF;
        frameOffset = *(u16*)(pAnimation + 4);
        pSpriteData->field_0x5C = (u32)(pAnimation + 6);
        pSpriteData->field_0x54 = (u32)(pAnimation + 4) + frameOffset;
        break;
    case 1:
        index = (((s16)animId + 0x600) >> 10) & 0x3;
        group = index;
        offset = index;
        if (offset < 3) {
            offset *= 2;
            pAnimation = pSpriteData->pCurAnimation;
            pSpriteData->flags_0xAC.flags &= ~4;
            frameOffset = *(u16*)(pAnimation + (offset + 4));
            pSpriteData->field_0x54 = (u32)(pAnimation + (offset + 4)) + frameOffset;
        } else {
            pAnimation = pSpriteData->pCurAnimation;
            pSpriteData->flags_0xAC.flags |= 4;
            frameOffset = *(u16*)(pAnimation + 6);
            pSpriteData->field_0x54 = (u32)(pAnimation + 6) + frameOffset;
        }
        pSpriteData->flags_0xA8 = (pSpriteData->flags_0xA8 & 0xFFF1FFFF) | ((group & 0x7) << 17);
        break;
    case 2:
        index = (((s16)animId + 0x500) >> 9) & 0x7;
        group = index;
        offset = index;
        if (offset < 5) {
            offset *= 2;
            pAnimation = pSpriteData->pCurAnimation;
            pSpriteData->flags_0xAC.flags &= ~4;
            frameOffset = *(u16*)(pAnimation + (offset + 4));
            pSpriteData->field_0x54 = (u32)(pAnimation + (offset + 4)) + frameOffset;
        } else {
            index = (index - 5) ^ 0x3;
            group = index;
            pAnimation = pSpriteData->pCurAnimation;
            newVar = *(u16*)(pAnimation + index * 2 + 4);
            pSpriteData->flags_0xAC.flags |= 4;
            pSpriteData->field_0x54 = (u32)(pAnimation + index * 2 + 4) + newVar;
        }
        pSpriteData->flags_0xA8 = (pSpriteData->flags_0xA8 & 0xFFF1FFFF) | ((group & 0x7) << 17);
        break;
    }
    if (prevGroup != (((u32)pSpriteData->flags_0xA8 >> 17) & 0x7)) {
        waitTimer = pSpriteData->animScriptWaitTimer;
        pAnimation = pSpriteData->pCurAnimation;
        pOldBytecode = pSpriteData->pSpriteBytecode;
        scriptIndex = ((u32)pSpriteData->flags_0xA8 >> 22) & 0x3F;
        pSpriteData->flags_0xA8 = (pSpriteData->flags_0xA8 | 0x1F800) & 0xF03FFFFF;
        pSpriteData->pSpriteBytecode = (u32)(pAnimation + 2) + *(u16*)(pAnimation + 2);
        SpriteAnimScriptRunCommands(pSpriteData, pOldBytecode, scriptIndex);
        pSpriteData->animScriptWaitTimer = waitTimer;
    }
    field0x3C = (*(u32*)((u8*)pSpriteData + 0x3C) & ~8) |
                (((((u32)pSpriteData->flags_0xAC.flags >> 3) & 1) ^
                  (((u32)pSpriteData->flags_0xAC.flags >> 2) & 1))
                 << 3);
    *(u32*)((u8*)pSpriteData + 0x3C) = field0x3C;
}
#endif















// SpriteData's 0x3C flag word: the shared header only splits bits 20-31 into fields,
// so the flip bit this VM mirrors the animation flags into sits inside its 20-bit
// field_0x3C_0 (the same view system/temp1.c declares for the word).
typedef union {
    /* 0x0 */ u32 flags;
    /* 0x0 */ u8 bytes[4];
    struct {
        /* 0x0 */ u32 unk0 : 3;
        /* 0x3 */ u32 flipX : 1;
    } fields;
} SpriteTransformFlags;

typedef struct {
    /* 0x00 */ u8 unk0[0x3C];
    /* 0x3C */ SpriteTransformFlags flags_0x3C;
} SpriteTransformFlagsView;

// flags_0xA8's frame counter (bits 11..16) and script index (bits 22..27) are read and
// written whole, so both live in masks rather than bitfields.
#define ANIM_SCRIPT_FRAME_COUNTER_MASK 0xFFFE07FF
#define ANIM_SCRIPT_FRAME_COUNTER_SHIFT 11
#define ANIM_SCRIPT_SCRIPT_INDEX_MASK 0xF03FFFFF
#define ANIM_SCRIPT_SCRIPT_INDEX_SHIFT 22
#define ANIM_SCRIPT_COUNTER_MASK 0x3F
#define ANIM_SCRIPT_COUNTER(word, shift) (((u32)(word) >> (shift)) & ANIM_SCRIPT_COUNTER_MASK)
// The transform's flip bit mirrors the two animation flip bits: set when they differ.
#define ANIM_SCRIPT_FLIP_BIT 8

// Control opcodes of the animation bytecode, each named from what its arm below does.
#define ANIM_SCRIPT_CMD_SET_FRAME 0xBE        // sets curSpriteFrame and the flip bits
#define ANIM_SCRIPT_CMD_CALL 0xE2             // subroutine call through AnimScriptStackPushU24
#define ANIM_SCRIPT_CMD_SET_SCRIPT_INDEX 0xB3 // writes flags_0xA8's script-index field

extern u8 g_AnimScriptCommandLengths[]; // instruction length per opcode
extern void SpriteAnimFrameListSetFrame(SpriteData* pSpriteData, s32 frame);
extern void SpriteSetFrameFromAnimIndex(SpriteData* pSpriteData);

// Run Sprite Animation VM: executes animation bytecode commands for one sprite until the
// script pointer comes back to pEnd with the same script index. Commands below 0x80 are
// timing/frame commands and every command below 0x40 adds (command & 0xF) + 1 to
// animScriptWaitTimer; the rest are control opcodes, whose default path advances
// pSpriteBytecode by g_AnimScriptCommandLengths[command]. The loop then bumps the script index
// and, when that wraps to 0, decrements it once more.
void SpriteAnimScriptRunCommands(SpriteData* pSpriteData, u8* pEnd, s32 scriptIndex) {
    u8* pBytecode;
    u8* pArg;
    u8 code;
    s32 ticks;
    s32 count;
    s32 offset;
    u32 flags;
    s32 counterMask;
    u32 newFlags;
    u32 countOffset;
    u32 flipFlags;
    u32 transformFlags;
    s32 value;

    {
    dispatch:
        pBytecode = pSpriteData->pSpriteBytecode;
        if (pBytecode == pEnd &&
            ANIM_SCRIPT_COUNTER(pSpriteData->flags_0xA8, ANIM_SCRIPT_SCRIPT_INDEX_SHIFT) == scriptIndex) {
            return;
        }
        code = *pBytecode;
        pArg = &pBytecode[1];
        if (code < 0x80) {
            pSpriteData->pSpriteBytecode = pArg;
            if (code < 0x10) {
                SpriteAnimFrameListSetFrame(pSpriteData, (u16)pSpriteData->curSpriteFrame + 1);
                ticks = (code & 0xF) + 1;
            } else if (code < 0x20) {
                pSpriteData->flags_0xA8 =
                    (pSpriteData->flags_0xA8 & ANIM_SCRIPT_FRAME_COUNTER_MASK) |
                    (((ANIM_SCRIPT_COUNTER(pSpriteData->flags_0xA8, ANIM_SCRIPT_FRAME_COUNTER_SHIFT) + 1) &
                      ANIM_SCRIPT_COUNTER_MASK)
                     << ANIM_SCRIPT_FRAME_COUNTER_SHIFT);
                SpriteSetFrameFromAnimIndex(pSpriteData);
                ticks = (code & 0xF) + 1;
            } else if (code < 0x30) {
                SpriteAnimFrameListSetFrame(pSpriteData, (u16)pSpriteData->curSpriteFrame - 1);
                ticks = (code & 0xF) + 1;
            }
            if (code < 0x40) {
                ticks = (code & 0xF) + 1;
            }
            flags = pSpriteData->flags_0xA8;
            newFlags = flags & ANIM_SCRIPT_SCRIPT_INDEX_MASK;
            count = (ANIM_SCRIPT_COUNTER(flags, ANIM_SCRIPT_SCRIPT_INDEX_SHIFT) + 1) &
                    ANIM_SCRIPT_COUNTER_MASK;
            countOffset = count << ANIM_SCRIPT_SCRIPT_INDEX_SHIFT;
            newFlags |= countOffset;
            pSpriteData->animScriptWaitTimer += ticks;
            pSpriteData->flags_0xA8 = newFlags;
            if (count == 0) {
                pSpriteData->flags_0xA8 =
                    (pSpriteData->flags_0xA8 & ANIM_SCRIPT_SCRIPT_INDEX_MASK) |
                    (((ANIM_SCRIPT_COUNTER(pSpriteData->flags_0xA8, ANIM_SCRIPT_SCRIPT_INDEX_SHIFT) - 1) &
                      ANIM_SCRIPT_COUNTER_MASK)
                     << ANIM_SCRIPT_SCRIPT_INDEX_SHIFT);
            }
            goto dispatch;
        }
        {
            switch (code) {
            case 0x80:
            case 0x81:
            case 0x82:
                return;
            case ANIM_SCRIPT_CMD_SET_FRAME:
                flipFlags = pSpriteData->flags_0xAC.flags;
                value = pBytecode[1] | (pBytecode[2] << 8);
                flipFlags &= ~ANIM_SCRIPT_FLIP_BIT;
                flipFlags |= ((u32)value >> 6) & ANIM_SCRIPT_FLIP_BIT;
                transformFlags = ((SpriteTransformFlagsView*)pSpriteData)->flags_0x3C.flags;
                ((SpriteTransformFlagsView*)pSpriteData)->flags_0x3C.flags =
                    (transformFlags & ~ANIM_SCRIPT_FLIP_BIT) |
                    ((((flipFlags >> 3) & 1) ^ ((flipFlags >> 2) & 1)) << 3);
                pSpriteData->flags_0xAC.flags = flipFlags;
                // the frame compare reuses the flip word's dead local; a fresh local re-rotates $a3
                flipFlags = pSpriteData->curSpriteFrame;
                if ((u16)flipFlags != (value & 0x1FF)) {
                    SpriteAnimFrameListSetFrame(pSpriteData, value & 0x1FF);
                }
                pSpriteData->animScriptWaitTimer += ((value >> 11) & 0xF) + 1;
                break;
            case ANIM_SCRIPT_CMD_CALL:
                // subroutine call: push the return address, jump by the signed 16-bit offset
                offset = *pArg + (s16)(pArg[1] << 8);
                AnimScriptStackPushU24(pSpriteData, (mem_addr)(pBytecode + 3));
                pSpriteData->pSpriteBytecode = (u8*)pSpriteData->pSpriteBytecode + (s16)offset;
                goto dispatch;
            case ANIM_SCRIPT_CMD_SET_SCRIPT_INDEX:
                counterMask = ANIM_SCRIPT_COUNTER_MASK;
                pSpriteData->flags_0xA8 = (pSpriteData->flags_0xA8 & ANIM_SCRIPT_FRAME_COUNTER_MASK) |
                                          ((((s8)pBytecode[1]) & counterMask)
                                           << ANIM_SCRIPT_FRAME_COUNTER_SHIFT);
                break;
            case 0x86:
                if (pBytecode == pEnd) {
                    return;
                }
                break;
            case 0x87:
                if (pBytecode == pEnd) {
                    return;
                }
                break;
            case 0x97:
                if (pBytecode == pEnd) {
                    return;
                }
                break;
            }
            pSpriteData->pSpriteBytecode =
                (u8*)pSpriteData->pSpriteBytecode + g_AnimScriptCommandLengths[code];
            goto dispatch;
        }
    }
}
















// Recompute animation speed
void SpriteUpdateMoveStep(SpriteData* pSpriteData) {
    s32 speed;
    s32 scale;

    speed = (pSpriteData->moveSpeed >> 4) << 8;
    scale = speed / (s32)(((u32)pSpriteData->flags_0xAC.flags >> 7) & 0xFFF);
    pSpriteData->step.x = ((rsin(pSpriteData->direction) >> 2) * scale) >> 6;
    pSpriteData->step.z = -((rcos(pSpriteData->direction) >> 2) * scale) >> 6;
}

s32 SpriteGetPositionX(SpriteData* pSpriteData) {
    return pSpriteData->position.x;
}
