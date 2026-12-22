#include "common.h"
#include "main/game.h"
#include "psyq/libgpu.h"
#include "system/memory.h"
#include "system/math.h"
#include "field/main.h"
#include "field/actor.h"
#include "field/effects.h"
#include "field/graphics.h"
#include "field/particles.h"

// Sprite slots in the g_FieldSpriteSlots list (the dimensions of SpriteList)
#define FIELD_SPRITE_SLOT_COUNT 33
// Screen overlay polygons and screen strip columns built by the init functions below
#define FIELD_OVERLAY_POLY_COUNT 3
#define FIELD_SCREEN_STRIP_COUNT 5
// One font glyph is a 9x16 cell; the glyph atlas holds 7 cells per row
#define FIELD_GLYPH_WIDTH 9
#define FIELD_GLYPH_HEIGHT 16
#define FIELD_GLYPH_ATLAS_COLUMNS 7
// First code of the font's own glyph range, and the number of codes in it
#define FIELD_FONT_GLYPH_CODE_BASE 0x8540
#define FIELD_FONT_GLYPH_COUNT 0x340
// Characters one text row holds
#define FIELD_TEXT_ROW_CHAR_COUNT 28


s32 FieldActorModelComputeCenterAndSize(FieldActorModelData* pModel) {
    s32 minX;
    s32 minY;
    s32 minZ;
    FieldActorModelBounds* pBounds;
    s32 deltaX;
    s32 deltaY;
    s32 deltaZ;
    s32 maxDelta;

    pBounds = pModel->pBounds;
    maxDelta = pBounds->max.vx - (minX = pBounds->min.vx);
    deltaX = maxDelta;
    deltaY = pBounds->max.vy - (minY = pBounds->min.vy);
    deltaZ = pBounds->max.vz - (minZ = pBounds->min.vz);
    if (deltaY > maxDelta) {
        maxDelta = deltaY;
    }
    if (deltaZ > maxDelta) {
        maxDelta = deltaZ;
    }

    pModel->centerX = deltaX / 2 + minX;
    pModel->centerY = deltaY / 2 + minY;
    pModel->centerZ = deltaZ / 2 + minZ;
    pModel->size = maxDelta * 2 + 1;
    return maxDelta * 2 + 1;
}

extern MATRIX g_FieldModelScreenMatrix;
extern s32 g_FieldScreenScrollX;
extern s32 g_FieldScreenScrollY;

// Project the two silhouette points of a model and check they are on screen
s32 FieldActorModelIsOnScreen(FieldActorModelData* pModel) {
    VECTOR vec;
    SVECTOR point;
    long flag;
    long sxy;
    long p;
    s32 size;
    int y1;
    int x1;
    int y2;
    int x2;

    RotTrans((SVECTOR*)&pModel->centerX, &vec, &flag);
    g_FieldModelScreenMatrix.t[0] = vec.vx;
    g_FieldModelScreenMatrix.t[1] = vec.vy;
    g_FieldModelScreenMatrix.t[2] = vec.vz;
    SetRotMatrix(&g_FieldModelScreenMatrix);
    SetTransMatrix(&g_FieldModelScreenMatrix);

    size = pModel->size;
    point.vx = -size;
    point.vy = -size;
    point.vz = 0;
    RotTransPers(&point, &sxy, &p, &flag);
    y1 = sxy >> 16;
    x1 = (s16)sxy;

    point.vx = size;
    point.vy = size;
    point.vz = 0;
    RotTransPers(&point, &sxy, &p, &flag);
    y2 = sxy >> 16;
    x2 = (s16)sxy;

    if (y1 < g_FieldScreenScrollY + 224 && -g_FieldScreenScrollY < y2 && x1 < g_FieldScreenScrollX + 320 && -g_FieldScreenScrollX < x2) {
        return 0;
    }
    return -1;
}

extern SpriteList* g_FieldSpriteSlots;

void FieldFreeSpriteList(void) {
    HeapFree(g_FieldSpriteSlots);
    DrawSync(0);
}

void FieldInitSpriteList(void) {
    RECT rect;
    SPRT* pSprite;
    SPRT* pSprite2;
    int i;

    g_FieldSpriteSlots = HeapAlloc(0x840, 0x0);
    
    rect.x = 0;
    rect.y = 0;
    rect.w = 0xFF;
    rect.h = 0xFF;
    
    for (i = 0; i < FIELD_SPRITE_SLOT_COUNT; i++) {
        SetDrawMode(&g_FieldSpriteSlots->drModes[i][0], 0, 0, GetTPage(0, 0, 0x3C0, 0x100) & 0xFFFF, &rect);
        SetDrawMode(&g_FieldSpriteSlots->drModes[i][1], 0, 0, GetTPage(0, 0, 0x3C0, 0x140) & 0xFFFF, &rect);
        pSprite = &g_FieldSpriteSlots->sprites[i][0];
        pSprite2 = &g_FieldSpriteSlots->sprites[i][1];
        
        SetSprt(pSprite);
        setRGB0(pSprite, 0x80, 0x80, 0x80);
        if (i == 0) {
            setUV0(pSprite, 0xE0, 0x70);
            setWH(pSprite, 0x10, 0x10);
        } else {
            setUV0(pSprite, 0xE0, 0x60);
            setWH(pSprite, 8, 8);
        }
        setXY0(pSprite, 0xA0, 0x70);
        pSprite->clut = GetClut(0x100, 0xF7);
        *pSprite2 = *pSprite;
    };
}

// Set RGB of sprites
void FieldSetSpriteColor(int index, int red, int green, int blue) {
    setRGB0(&g_FieldSpriteSlots->sprites[index][0], red, green, blue);
    setRGB0(&g_FieldSpriteSlots->sprites[index][1], red, green, blue);
}

void FieldDrawSprite(int index, int x, int y, int type) {
    switch (type) {
        case 0:
            y -= 0xC;
            x -= 4;
            break;
        case 1:
            y -= 4;
            x -= 4;
            break;
    }

    g_FieldSpriteSlots->sprites[index][g_FieldCurRenderContextIndex].x0 = x;
    g_FieldSpriteSlots->sprites[index][g_FieldCurRenderContextIndex].y0 = y;
    addPrim(g_FieldCurRenderContext->ot3, &g_FieldSpriteSlots->sprites[index][g_FieldCurRenderContextIndex]);
    addPrim(g_FieldCurRenderContext->ot3, &g_FieldSpriteSlots->drModes[index][g_FieldCurRenderContextIndex]);
}

extern SpriteList2* g_FieldScreenOverlaySprites;
extern PolyList2* g_FieldScreenOverlayPolys;

void FieldInitScreenOverlayPrims(void) {
    RECT rect;
    POLY_FT4* pPoly;
    POLY_FT4* pPoly2;
    SPRT* pSprite;
    SPRT* pSprite2;
    int i;

    g_FieldScreenOverlayPolys = HeapAlloc(0x2F8, 0x0);
    g_FieldScreenOverlaySprites = HeapAlloc(0x400, 0x0);
    
    rect.x = 0;
    rect.y = 0;
    rect.w = 0xFF;
    rect.h = 0xFF;
    
    for (i = 0; i < 4; i++) {
        SetDrawMode(&g_FieldScreenOverlaySprites->drModes[i][0], 0, 0, GetTPage(0, 0, 0x3C0, 0x140), &rect);
        SetDrawMode(&g_FieldScreenOverlaySprites->drModes[i][1], 0, 0, GetTPage(0, 0, 0x3C0, 0x140), &rect);
        pSprite = &g_FieldScreenOverlaySprites->sprites[i][0];
        pSprite2 = pSprite + 1;
        SetSprt(pSprite);
        setRGB0(pSprite, 0x80, 0x80, 0x80);
        setXY0(pSprite, 0xA0, 0x70);
        if (i == 0) {
            setUV0(pSprite, 0xE0, 0x70);
            setWH(pSprite, 0x10, 0x10);
        } else {
            setUV0(pSprite, 0xE0, 0x60);
            setWH(pSprite, 0x8, 0x8);
        }
        pSprite->clut = GetClut(0x100, 0xF7);
        *pSprite2 = *pSprite;
    }

    for (i = 0; i < FIELD_OVERLAY_POLY_COUNT; i++) {
        pPoly = &g_FieldScreenOverlayPolys->polys[i][0];
        pPoly2 = pPoly + 1;
        SetPolyFT4(pPoly);
        setXY4(pPoly, 
           i * 0x80, 0x0, 
           i * 0x80 + 0x80, 0x0, 
           i * 0x80, 0xDF, 
           i * 0x80 + 0x80, 0xDF
        );
        setRECT(&g_FieldScreenOverlayPolys->rects[i][0], 0x0, 0x0, 0xFF, 0xFF);
        setRECT(&g_FieldScreenOverlayPolys->rects[i][1], 0x0, 0x0, 0xFF, 0xFF);
        SetDrawMode(&g_FieldScreenOverlayPolys->drModes[i][0], 0, 0, GetTPage(1, 0, 0x300 + (i * 0x40), 0x100), &g_FieldScreenOverlayPolys->rects[i][0]);
        SetDrawMode(&g_FieldScreenOverlayPolys->drModes[i][1], 0, 0, GetTPage(1, 0, 0x300 + (i * 0x40), 0x100), &g_FieldScreenOverlayPolys->rects[i][1]);
        setRGB0(pPoly, 0x80, 0x80, 0x80);
        SetSemiTrans(pPoly, 0x1);
        setUV4(pPoly, 0x0, 0x0, 0x80, 0x0, 0x0, 0xDF, 0x80, 0xDF);
        pPoly->tpage = GetTPage(1, 0, 0x300 + (i * 0x40), 0x100);
        pPoly->clut = GetClut(0, 0xF6);
        *pPoly2 = *pPoly;
    }
}

// Check whether the inventory holds at least one of the given item
s32 FieldInventoryHasItem(int itemId) {
    int i;

    for (i = 0; i < MAX_INVENTORY_ITEMS; i++) {
        if (g_pGameState->itemIDs[i] == itemId && g_pGameState->itemQuantities[i] != 0) {
            return 0;
        }
    }
    return -1;
}

extern SpriteList2* g_FieldScreenOverlaySprites;
extern PolyList2* g_FieldScreenOverlayPolys;

extern s32 g_FieldScreenOverlayOffsetX;
extern s32 g_FieldScreenOverlayOffsetY;
extern s32 g_PlayerActorIndex;
extern s32 g_FieldScreenOverlayScaleX;
extern s32 g_FieldScreenOverlayScaleY;

void FieldDrawScreenOverlayPrims(int color) {
    ActorData* pActor;
    int i;
    int y;
    int x;
    
    pActor = g_FieldActors[g_PlayerActorIndex].pActorData;
    x = (CONV_TO_GTE(pActor->position.vx) * g_FieldScreenOverlayScaleX) >> 0x10;
    y = -(CONV_TO_GTE(pActor->position.vz) * g_FieldScreenOverlayScaleY) >> 0x10;
    
    for (i = 0; i < 1; i++) {
        if (i == 0) {
            y -= 0xC;
            x -= 4;
        }
        
        g_FieldScreenOverlaySprites->sprites[i][g_FieldCurRenderContextIndex].x0 = x + g_FieldScreenOverlayOffsetX;
        g_FieldScreenOverlaySprites->sprites[i][g_FieldCurRenderContextIndex].y0 = y + g_FieldScreenOverlayOffsetY;
        
        setRGB0(&g_FieldScreenOverlaySprites->sprites[i][g_FieldCurRenderContextIndex & 1], color, color, color);
        addPrim(g_FieldCurRenderContext->ot3, &g_FieldScreenOverlaySprites->sprites[i][g_FieldCurRenderContextIndex]);
        addPrim(g_FieldCurRenderContext->ot3, &g_FieldScreenOverlaySprites->drModes[i][g_FieldCurRenderContextIndex]);
    }

    for (i = 0; i < FIELD_OVERLAY_POLY_COUNT; i++) {
        setRGB0(&g_FieldScreenOverlayPolys->polys[i][g_FieldCurRenderContextIndex & 1], color, color, color);
        addPrim(g_FieldCurRenderContext->ot3, &g_FieldScreenOverlayPolys->polys[i][g_FieldCurRenderContextIndex]);
        addPrim(g_FieldCurRenderContext->ot3, &g_FieldScreenOverlayPolys->drModes[i][g_FieldCurRenderContextIndex]);
    }
}

s32 FieldCheckSpriteSlotFlag(s32 index) {
    switch (index) {
        case 0:
            if (g_pGameState->fieldScriptMemory[0x73] & 0x8) {
                return 0;
            }
            break;
        case 1:
            if (g_pGameState->fieldScriptMemory[0x73] & 0x10) {
                return 0;
            }
            break;
        case 2:
            if (g_pGameState->fieldScriptMemory[0x73] & 0x20) {
                return 0;
            }
            break;
        case 3:
            if (g_pGameState->fieldScriptMemory[0x73] & 0x40) {
                return 0;
            }
            break;
        case 4:
            if (!(g_pGameState->fieldScriptMemory[0x73] & 0x80)) {
                return 0;
            }
            break;
    }
    return -1;
}

extern RECT g_FieldSpriteSlotRects[5];

// PARKED 77.37% (580 bytes, retail 668; 145 vs 164 insns, frame 0x60 vs 0x80,
//    9 saved regs vs retail's 10 - retail also reaches $fp). Prologue, the archive
//    read, the ReadTIM guard, the inner-loop float arithmetic and the two HeapFrees
//    match. Best body: one RECT* walker (pRect) plus three s16* walkers (pY, pW, pH)
//    advanced += 4 per slot, memcpy's x term as the indexed
//    g_FieldSpriteSlotRects[slot].x / 4.
//    RESIDUAL, named: retail carries ~13 live values where this cc1 carries 9 - it
//    spills pFile (0x28), pImage (0x30), the slot counter (0x38, whose increment
//    lands in the back-edge delay slot), the &x walker (0x48) and a saved slot*8
//    (0x50), and it uses $fp. Its inner loop reads y and w through preheader copies
//    of the y/w givs (s6 = copy of s7, s2 = copy of fp), reads the bound `h` through
//    a fresh base+6+slot*8 address (s4) that it reloads after the memcpy, and
//    re-forms lui/addiu %hi(g_FieldSpriteSlotRects) every inner iteration for the
//    x/4 term (the known fresh-lui/addiu-each-iteration idiom). The store block does
//    use all four givs (base+0 out of 0x48, +2 s7, +4 fp, +6 s3), so retail's stores
//    look array-spelled; this cc1 cannot be made to keep both the array givs and the
//    inner-loop copies at once.
//    Measured THIS round, live (not stale): array form everywhere (givs on all four
//    fields, single `slot` index, == the old "all-indexed" number) 68.25%, 148
//    insns, 592 bytes - it reproduces retail's giv INIT exactly (+6 then -2/-4, the
//    +0 giv is the one spilled) but keeps all four givs in registers, so its inner
//    loop re-forms every address through $at and it never spills; walker stores with
//    an array-spelled inner bound 75.68%, 149 insns; array stores with pY/pW pointer
//    locals for the inner loop 67.04%, 151 insns. The goto-back-edge lever was
//    considered and does not apply here (the inner loop already keeps its own $at
//    reloads; the missing instructions are spills, not a hoist).
//    lever.py, run on this residual, ranks two entries: round 575 (a NAMED BYTE OFFSET
//    local keeps an index sum inside the MEM operand where the typed index folds into
//    one hoisted base - the candidate spelling for the x/4 term) and this unit's own
//    round 585 on func_800AC99C, which found that the extra walker "cannot be declined
//    from the source when its base is already a biv" - i.e. the same wall. Try the
//    named-offset x spelling first next round; it can only move the x/4 address, not
//    the 19-instruction spill deficit.
//    Already ruled out, not retried: the try_flags sweep 2.6.0 / 2.7.2 / 2.7.2-cdk
//    x -O1-3 x -G4/G8 x -mcpu 3000/r8000 (Default is the max), the stores written to
//    the array walker (77.38, wrong code), and there is no twin in the repo.
//    ROUND 596 (redo lane, re-measured live, NOT stale): 77.37 / 580 bytes / 145 insns
//    against retail 668 / 164, frame 0x60 against retail's 0x80. The array-spelled inner
//    bound re-measured 75.68 / 596 / 149 again. Fresh reading of the .s localises the whole
//    19-insn deficit to ONE decision - WHICH REGISTER HOLDS THE TABLE BASE: retail's
//    preheader chains the three s16 walkers off &rects[0].h itself (`lui/addiu %hi/%lo
//    D_800AF5C6`, `move s3,v0`, `addiu s8,v0,-2`, `addiu s7,s3,-4`) and keeps pRect
//    (`&rects[0]`) in MEMORY at 0x48, advancing it with lw/addiu/sw in the outer tail;
//    this build makes pRect's value THE base (s5 = &rects[0]) and folds the other three
//    into `+2/+4/+6` displacements, so the four walkers stop being four registers. That
//    costs retail's two loop.c movable preheader COPIES (s2 = copy of &w, s6 = copy of
//    &y, both read inside the inner loop while the originals advance in the outer tail),
//    and with them the pressure that makes retail spill the slot counter to 0x38 and
//    `slot*8` to 0x50 around the memcpy. So the next lane's question is not a spelling of
//    the body but how to keep pRect out of the shared base: candidates are dropping the
//    pRect variable in favour of walking `g_FieldSpriteSlotRects[slot]` (measuring what
//    replaces retail's `lhu 0(t0)`), or declaring the x walker as a RECT* whose address is
//    re-loaded each slot. Everything else about the body (field assignment x/y/w/h in the
//    RECT array, the two `*pW` loads, the (y+j)*0x50 src and the w/4 dst step) is settled.
//    ROUND 636 (redo lane; the park body above re-measured LIVE at 77.37 / 580 bytes / 145
//    insns, so its number is not stale). TWO facts are now settled by measurement:
//    (1) THE GIV INIT ORDER IS SOURCE ORDER AND IT IS h, w, y. Declaring the walkers
//    `pH, pW, pY, pRect` (instead of pRect first) makes the preheader EXACTLY retail's
//    chain - `lui/addiu %hi + 6` into one register, then -2 and -4 off it - where every
//    pRect-first spelling roots the chain at +0 instead. That body is 73.30% / 560 bytes /
//    140 insns: FEWER bytes than the park and a lower score, so objdiff is not monotone and
//    the walker order is real evidence either way.
//    (2) THE REMAINING DEFICIT IS FIVE SPILL SLOTS AND NOTHING ELSE. Their 8-byte spacing in
//    retail (0x28 pFile, 0x30 pImage, 0x38 slot, 0x40 dead, 0x48 pRect, 0x50 slot*8) says
//    reload spills, not decl slots (see the j-slot-spacing lever): retail runs at 9
//    callee-saved registers with 5 values in memory, while this cc1 finds room at EVERY
//    spelling tried and spills none. Retail spends two of its nine on DUPLICATES (s6 = s7,
//    s2 = fp, made in the inner preheader) plus s4 = &arr[slot].h - i.e. its inner loop
//    holds hoisted copies of addresses this build rematerialises as
//    `lui $at / addu $at,at,slot*8 / lh k(at)`. Spelling the inner loop array-form on top of
//    the corrected walker order (all four fields via g_FieldSpriteSlotRects[slot]) goes
//    73.30 -> 75.26 / 620 / 155, the closest instruction count yet (retail 164), but every
//    inner address is the $at form.
//    Also measured this round: all-pRect with only the memcpy x array-spelled 71.52 / 552 /
//    138 (gcc folds y and w into -2(s1)/-4(s1) displacements instead of keeping three
//    registers); inner-array with a pRect store block 69.44 / 592 / 148. No twin in the repo.
//    ROUND 658 (redo lane, re-measured LIVE at 77.37 / 580 / 145, not stale): four more
//    measurements, all worse or equal, and one new reading of the residual. (a) the -G0 gap in
//    the old note was never tested: gcc-2.7.2 -G0 = 77.37 (identical) and gcc-2.7.2-cdk -G0 =
//    76.08, so the $at form of the inner-loop array address is not a -G0/cdk artifact.
//    (b) the loop bound spelled `g_FieldSpriteSlotRects[slot].h` (for) = 75.68 / 596 / 149;
//    as an explicit `if (*pH > 0) do {...} while (j < g_FieldSpriteSlotRects[slot].h)` = 76.33 /
//    584 / 146. (c) moving the pH/pW/pY/pRect declarations above TIM_IMAGE/pFile/pImage/pDst is
//    byte-identical to 77.37, so declaration order is not the pressure handle either.
//    NEW READING: retail's s5 (slot*8) is an outer-loop giv - zeroed in the OUTER preheader,
//    `addiu s5,s5,8` in the outer tail - i.e. loop.c strength-reduced `slot*8` there; our
//    compile re-derives it with one `sll` in the INNER preheader. That is a 1-instruction
//    difference, so the missing 19 are still the two loop.c address copies (s6 = pY, s2 = pW),
//    the six unmerged `addu` and the 5th spill slot, exactly as round 636 concluded.
// BEST 77.37% (580 bytes / 145 insns, retail 668 / 164; frame 0x60 vs retail 0x80). Re-measured
//    LIVE from the park body this round, so the number is not stale.
//    ROUND 678 (redo lane, two NEW measurements, both worse - recorded so they are not retried):
//    (a) GOTO-BACK-EDGE outer loop (scan: ... if (slot < 5) goto scan;, i.e. no
//    NOTE_INSN_LOOP_BEG so loop.c does nothing): 72.34 / 572 bytes / 143 insns. That is the
//    WRONG direction here - it kills retail's slot*8 giv (an extra sll per slot) as well as
//    the copies, so the 19-insn deficit is loop.c MOVABLE COPIES, not a hoist.
//    (b) declaration order pH,pW,pY,pRect (the walker chain rooted at &g_FieldSpriteSlotRects[0].h,
//    which reproduces retail's first three preheader insns lui/addiu +6 / -2 / -4 exactly) WITH
//    the inner-loop bound spelled g_FieldSpriteSlotRects[slot].h: 75.70 / 596 bytes / 149 insns.
//    The bound address comes out as `lui $at / addu $at,at,slot*8 / lh 6(at)` re-formed EVERY
//    iteration instead of retail's preheader-held s4, and pRect stays register-resident (s7)
//    where retail spills it to 0x48 - so the corrected chain and the extra giv do not add up to
//    retail's live set either.
//    THE RESIDUAL, as the .s now reads: retail's inner loop never touches the walkers. Its
//    preheader makes TWO moves - move s6,s7 (pY) and move s2,s8 (pW) - which are loop.c movable
//    copies of the outer bivs, and it forms the bound address ONCE into s4 (addu s4,s5,fresh
//    %hi/%lo g_FieldSpriteSlotRects+6). Across the inner loop retail therefore holds pH,pW,pY (3
//    regs) + pRect in memory at 0x48 + those two copies + s4 + slot*8 (s5) = seven values where
//    this cc1 carries five, and that surplus is exactly the five spill slots (0x28 pFile,
//    0x30 pImage, 0x38 slot, 0x48 pRect, 0x50 slot*8) plus the $fp use. Every spelling tried so
//    far has this cc1 declining the copies; the copies, not the base register and not the
//    declaration order, are the handle the next lane should attack.
//    Everything else about the body is settled (field assignment order x/y/w/h, the two *pW
//    loads, the (j + *pY)*0x50 source and the *pW/4 dst step, the array-spelled x term). No twin
//    in the repo (twin_for.py).
// ROUND 699 (redo lane, all numbers measured LIVE from the body below). THREE new measurements,
//    each a new best for this function, all recorded above the old 77.37:
//    1. SOURCE-LEVEL COPIES of the two walkers read inside the inner loop -
//       `pSlotW = pW; pSlotY = pY;` at the top of the per-slot block, the inner loop reading
//       *pSlotW / *pSlotY while the store block still reads *pW / *pY. That is exactly retail's
//       two inner-preheader copies (`move s6,s7`, `move s2,s8`): 77.37 -> 79.29 / 604 bytes / 151.
//    2. WALKER ROOT ORDER pH,pW,pY,pRect (rounded note (1) of round 636, now WITH the copies):
//       the preheader chain comes out as retail's `lui/addiu %hi+6; +6 then -2 then -4`, and
//       pRect is spilled to 0x38: 79.29 -> 81.16 / 612 / 153.
//    3. `pSrc = tim.paddr;` hoisted before the inner loop (PERMUTER_BETTER, ported): the 9th
//       callee-saved register then goes to pSrc, pRect moves to 0x48 exactly as retail's:
//       81.16 -> 84.34% / 624 bytes / 156 insns (retail 668 / 164, frame 0x70 vs 0x80).
//    RESIDUAL (8 insns / 44 bytes): retail holds the inner-loop BOUND's address in s4
//    (`addu s4,s5,fresh %hi/%lo g+6`, one `lh v0,0(s4)` per iteration) and keeps the slot
//    counter in MEMORY at 0x38 (reloaded for FieldCheckSpriteSlotFlag and the tail), so its
//    ninth register is the bound and its slot*8 (s5) is copied into a3 and spilled to 0x50
//    around the memcpy. This cc1 hoists no inner-loop invariant: it re-forms the x term and
//    any array-spelled bound with `$at` per iteration and spends the register on pSrc. Spelling
//    the bound as g_FieldSpriteSlotRects[slot].h (measured, with the copies and this root order):
//    79.66 / 628 / 157 - more instructions, lower score. A do{}while(0) barrier around the
//    inner loop + the first three rect stores (PERMUTER_BETTER round 3): 628 bytes / 157 insns
//    but objdiff 83.20, i.e. worse - reverted. Not retried; needs a mechanism that makes this
//    cc1 hoist an inner-loop invariant address, not another spelling.
// ROUND 717: un-parked and re-measured LIVE from this body = 84.34% / 624 bytes / 156 insns
//    (retail 668 / 164, frame 0x70 vs 0x80), so the number above is not stale. Preset screened
//    (new this round): gcc-2.6.0 = 80.43, gcc-2.7.2-cdk = 77.17, -G0 = 84.34 (identical) - so
//    this is NOT a preset question either. Residual, restated as the handle a next lane needs:
//    retail keeps the inner-loop bound in TWO pseudos (entry test through the walking pH, loop
//    test through a preheader giv s4 = slot*8 + &g_FieldSpriteSlotRects[0].h, which this cc1
//    shares) and spills slot*8 (s5 -> 0x50) around memcpy, while this cc1 hoists the *pY load,
//    folds *0x50 then *4 into *0x140 and keeps the slot counter in a register: 8 insns short.
// ROUND 726 (no new mechanism found): re-measured the restored body LIVE = 84.34% / 624 bytes /
//    156 insns (retail 668 / 164), so that number is not stale. Two untried spellings, both
//    worse, recorded so they are not retried:
//    (a) slot*8 as a FOURTH s16* walker (pX = &g_FieldSpriteSlotRects[0].x, memcpy x term
//    *pX / 4): ten live values against nine callee-saved registers. cc1 DID spill the slot
//    counter to memory as retail has it, but the walker's outer-latch addu cost more than the
//    reload it saved - 79.81 / 620 / 155.
//    (b) the RETAIL-SHAPE COMBINATION the notes above never measured together: indexed bound
//    g_FieldSpriteSlotRects[slot].h AND no pSrc hoist (tim.paddr read from its 0x20(sp) home
//    inside the inner loop), i.e. retail's own live set - 79.66 / 628 / 157. cc1 then keeps
//    slot*8 in a callee-saved register and re-forms `g_FieldSpriteSlotRects(s3)` and
//    `g+6(s3)` through $at every iteration instead of making retail's s4 bound giv, so the
//    second bound pseudo is still not source-reachable.
//    With the negative list above (rounds 585/629/636/663/678/684/699/717) this leaves no
//    mechanism for the 8-insn deficit that is not pure allocation. STOP RULE: parked.
// ROUND 746 (park lane): re-measured the body below LIVE = 84.34% / 624 bytes / 156 insns
//    (retail 668 / 164), so the number was not stale. -O3 measured 57.68 (retail's preset is
//    not the answer either). THREE new spellings, all recorded so they are not retried:
//    (a) the x term behind its own per-slot pointer local (`pSlotX = &g_FieldSpriteSlotRects
//    [slot].x;` beside the pW/pY copies, `*pSlotX / 4` in the memcpy) - 75.03 / 612 / 153:
//    cc1 keeps slot*8 in a register (s6) but the pointer costs the copies their slots.
//    (b) an INNER-LOOP BOUND COPY, `pSlotH = pH;` beside the pW/pY copies and `j < *pSlotH`:
//    82.62 / 648 / 162 - the STRUCTURALLY closest body any round has measured (retail 164;
//    it reproduces retail's two bound pseudos, entry test through pH (s3) and back-edge
//    through the copy (s5), and keeps the slot counter in a register retail spills), but
//    objdiff scores it 1.7 lower than the 84.34 body because the x term still re-forms
//    through $at every inner iteration. Best landing pad for a next lane, not a match.
//    (c) (b) with the bound indexed instead of copied (`pSlotH = &g_...Rects[slot].h`):
//    80.13 / 644 / 161; and (b) with NO pSrc hoist: 82.08 / 628 / 157. So the pSrc hoist is
//    worth 5 insns and the copy is worth a pseudo.
//    What (b) proves about the residual: retail's 8 extra instructions ARE the slot*8 giv
//    (s5) plus the bound giv built from it (s4, 3 insns in the inner preheader) plus the
//    `move a3,s5` + `sw/lw a3,0x50` spill pair around memcpy - i.e. the inner loop must
//    INDEX TWICE (bound + x term) for loop.c to keep slot*8 and spill the slot counter, and
//    that combination (both indexed, with the copies and the pSrc hoist) is the one
//    measurement this round did not take.
// ROUND 769 (park lane): re-measured LIVE at 84.34 / 624 bytes / 156 insns (retail 668 / 164).
//    Took the one measurement round 746 listed as untaken - indexed bound g_FieldSpriteSlotRects[slot].h
//    WITH the copies and the pSrc hoist: 78.25 / 648 / 162 (more insns, lower score), and the
//    guard + do-while(++j) form of the same bound with the copies: 77.43 / 616 / 154. So indexing
//    the bound does buy retail's instruction count but never its allocation; the two-pseudo bound
//    is not reachable from here. No lever.py entry fits a 9-vs-10 register deficit. STOP RULE: parked.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/field/nonmatchings/main/misc9", func_800AB808);
#else
void func_800AB808(void) {
    TIM_IMAGE tim;
    u_long* pFile;
    u_long* pImage;
    u_long* pDst;
    RECT* pRect;
    s16* pH;
    s16* pW;
    s16* pY;
    s16* pSlotW;
    s16* pSlotY;
    u_long* pSrc;
    s32 slot;
    s32 j;

    pFile = HeapAlloc(ArchiveDecodeAlignedSize(0x802), 0);
    ArchiveReadFileToBuffer(0x802, pFile, 0, 0x80);
    ArchiveCdDataSync(0);
    pImage = HeapAlloc(0xF20, 0);
    OpenTIM(pFile);
    if (ReadTIM(&tim) != 0) {
        pH = &g_FieldSpriteSlotRects[0].h;
        pW = &g_FieldSpriteSlotRects[0].w;
        pY = &g_FieldSpriteSlotRects[0].y;
        pRect = &g_FieldSpriteSlotRects[0];
        slot = 0;
        do {
            if (FieldCheckSpriteSlotFlag(slot) == -1 && tim.paddr != NULL) {
                pSlotW = pW;
                pSlotY = pY;
                pDst = pImage;
                pSrc = tim.paddr;
                for (j = 0; j < *pH; j++) {
                    memcpy(pDst, pSrc + (j + *pSlotY) * 0x50 + g_FieldSpriteSlotRects[slot].x / 4, *pSlotW);
                    pDst += *pSlotW / 4;
                }
                tim.prect->x = pRect->x / 2 + 0x300;
                tim.prect->y = *pY + 0x100;
                tim.prect->w = *pW / 2;
                tim.prect->h = *pH;
                LoadImage(tim.prect, pImage);
                DrawSync(0);
            }
            pRect++;
            pH += 4;
            pW += 4;
            pY += 4;
            slot++;
        } while (slot < 5);
    }

    HeapFree(pFile);
    HeapFree(pImage);
}
#endif
















typedef struct {
    s32 mapNum;
    s32 unk4;
    s32 unk8;
    s32 archiveIndex;
    s32 itemId;
    s32 unk14;
    s32 unk18;
    s32 unk1C;
} FieldMapSpriteEntry; // Size: 0x20

extern FieldMapSpriteEntry g_FieldMapSpriteTable[];

extern s32 g_GameSceneMapNum;
extern u16 g_FieldButtonsPressedOnce;
extern void func_800AB808();

// BEST 93.34% (608 bytes, retail 668 = 160 insns; this body 152, frame 0x38 = retail 0x40). One
//    named residual: retail keeps the table BASE in s2 and index*0x20 in s1 live across the
//    calls and re-forms `addu reg,s2,s1` at each of SEVEN uses (itemId before the call, the
//    five field loads after it, unk1C after HeapFree); cc1 here CSEs base+index*0x20 into one
//    pseudo (s1), drops the base, and so runs 8 insns / 60 bytes short - the missing s3
//    save/restore pair plus six addu. Five sums in ONE straight-line block is not something
//    this cc1 does: it shares them, so retail's object was NOT built from five
//    `pTable[index].field` reads through one base register.
//    ROUND 663 tested the one mechanism that de-folds a MEM address in gcc - a volatile
//    element pointer (volatile FieldMapSpriteEntry *pVol = (void*)pTable, five reads through
//    pVol[index]): cc1 STILL folds base+index*0x20 into one register, 152 insns / 608 bytes,
//    92.10% (it only perturbs the load order), so volatile is not the handle either.
//    ROUND 629 measured the last untried split of that: the scan loop through the pTable
//    local (which already reproduces retail's loop exactly) with the SEVEN tail accesses
//    spelled through the bare global g_FieldMapSpriteTable[index] = 86.41% / 656 bytes / 164
//    insns, i.e. WORSE - cc1 then expands each sum with `lui $at`/`addu $at` macros and never
//    hoists the base into a callee-saved register at all, so the base's LIVE RANGE is not the
//    handle (making it span the calls does not buy s2); the six unmerged addu are, and no
//    source spelling of one table index produces them in this cc1.
//    Also measured (round 585): bare-symbol form everywhere = $at macros inside the scan
//    loop, worse; gcc-2.6.0 = 93.34 identical and 2.7.2-cdk = 93.18, so it is not a preset.
//    The round-575 NAMED-BYTE-OFFSET lever does not reach it (the base here is a
//    loop.c-hoisted REGISTER, not a symbol_ref, and the typed index is already one shared
//    add). Field-load order (0x4,0x8,0xC,0x14,0x18) and the four overlay stores before the
//    rect sh stores are settled. Tried earlier: element-pointer local, while instead of
//    do-while (-2.37), a full gcc x -O x -G x -mcpu sweep.
//    ROUND 684 re-measured the base at 93.34% / 608 bytes. Two NEW spellings, both worse and
//    both still ONE shared sum: (a) an explicit byte-offset local ofs = index * 0x20 with
//    every tail read spelled *(s32*)((u8*)pTable + ofs + K), i.e. the constant sits OUTSIDE
//    the sum so the five address expressions are distinct -> 84.47% / 608 / 152, cc1 STILL
//    CSEs the five addu into one (and the four overlay stores then interleave with the
//    loads); (b) the same with the FieldInventoryHasItem call spelled correctly (a is that
//    same 84.47% run - misspelling it drops the jal, so measure the call, not just the
//    address). Mechanism: expand emits one identical add insn per access and cse1 merges
//    them, so only a pass AFTER cse could re-form five - reload would, but only for a
//    SPILLED sum pseudo, and a spill emits a stack load, not an addu. STOP RULE hit: do not
//    re-attempt the five-addu residual without a new mechanism.
// ROUND 717: re-measured LIVE from this body = 93.34% / 608 bytes / 152 insns (retail 668 / 160,
//    frame 0x38 vs 0x40). The 60-byte deficit is the missing fifth callee-saved register: retail
//    holds the table BASE in s2 for the whole function (lui/addiu in the prologue, scan-loop
//    walker in a0) and index*0x20 in s1, and re-forms addu reg,s2,s1 at each of seven uses; this
//    cc1 folds base+ofs into one pseudo (s1), drops the base and runs 8 insns short. Presets are
//    excluded already (round 585: 2.6.0 identical 93.34, cdk 93.18); no twin (twin_for.py). No
//    new mechanism found this round - the note above is a complete negative list, so do not
//    re-attempt it without one.
// ROUND 769 (park lane): re-measured LIVE at 93.34 / 608 bytes / 152 insns (retail 668 / 160).
//    ONE new measurement, recorded so it is not retried: spelling ONLY the post-HeapFree unk1C read
//    through the bare global (g_FieldMapSpriteTable[index].unk1C, the other six stays on pTable)
//    = 93.36 / 616 / 154. It is NOT the two-register split: cc1 emits lui $at / addu $at,at,s2 /
//    lw 28(at) where retail has addu v0,s2,s1 / lw 28(v0), i.e. one insn WORSE at exactly the site
//    that matters, so the +0.02 is noise and the body was reverted. Restating the handle from the
//    .s for a next lane: retail's base s2 is CALLEE-SAVED and spans every call, ours is a1
//    (call-clobbered) and is folded into one s1 = base+index*0x20 before the call; the six adds are
//    cse1 merging five IDENTICAL base+ofs sums in one block, which this cc1 always does.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/field/nonmatchings/main/misc9", func_800ABA98);
#else
void func_800ABA98(void) {
    RECT rect;
    FieldMapSpriteEntry* pTable;
    void* pImage;
    void* pFile;
    s32 mapNum;
    s32 archiveIndex;
    s32 index;

    mapNum = g_GameSceneMapNum & 0x3FFF;
    pTable = g_FieldMapSpriteTable;
    for (index = 0;; index++) {
        if (pTable[index].mapNum == 0xFFFF) {
            return;
        }
        if (pTable[index].mapNum == mapNum) {
            break;
        }
    }

    if (FieldInventoryHasItem(pTable[index].itemId) != -1) {
        g_FieldScreenOverlayScaleX = pTable[index].unk4;
        g_FieldScreenOverlayScaleY = pTable[index].unk8;
        archiveIndex = pTable[index].archiveIndex;
        g_FieldScreenOverlayOffsetX = pTable[index].unk14;
        g_FieldScreenOverlayOffsetY = pTable[index].unk18;
        rect.x = 0x300;
        rect.y = 0x100;
        rect.w = 0xA0;
        rect.h = 0x100;

        pImage = HeapAlloc(0x14000, 0);
        StoreImage(&rect, pImage);
        DrawSync(0);

        ArchiveCdDataSync(0);
        ArchiveSetIndex(4, 0);
        archiveIndex += 0x7FB;
        pFile = HeapAlloc(ArchiveDecodeAlignedSize(archiveIndex), 0);
        ArchiveReadFileToBuffer(archiveIndex, pFile, 0, 0x80);
        ArchiveCdDataSync(0);
        FieldLoadTIMWithClut((u_long*)pFile, 0x300, 0x100, 0, 0xF6, 0, 0);
        HeapFree(pFile);

        if (pTable[index].unk1C == 1) {
            func_800AB808();
        }
        FieldInitScreenOverlayPrims();

        for (index = 0; index < 0x10; index++) {
            FieldClearAndSwapOTag();
            FieldDrawScreenOverlayPrims(index << 3);
            FieldDisplay();
        }

        do {
            FieldClearAndSwapOTag();
            FieldDrawScreenOverlayPrims(0x80);
            FieldDisplay();
            FieldPollControllers();
        } while (!(g_FieldButtonsPressedOnce & 0x100));

        for (index = 0x10; index > 0; index--) {
            FieldClearAndSwapOTag();
            FieldDrawScreenOverlayPrims(index << 3);
            FieldDisplay();
        }

        DrawSync(0);
        HeapFree(g_FieldScreenOverlayPolys);
        HeapFree(g_FieldScreenOverlaySprites);
        LoadImage(&rect, pImage);
        DrawSync(0);
        HeapFree(pImage);
    }
}
#endif















extern SpriteList3 g_FieldScreenStripSprites;

void FieldInitScreenStripSprites(void) {
    int i;
    RECT rect;
    
    rect.x = 0;
    rect.y = 0;
    rect.w = 0xFF;
    rect.h = 0xFF;
    
    for (i = 0; i < FIELD_SCREEN_STRIP_COUNT; i++) {
        SetDrawMode(&g_FieldScreenStripSprites.drModes[i][0], 0, 0, GetTPage(1, 0, 0x280 + (i * 0x40), 0), &rect);
        SetDrawMode(&g_FieldScreenStripSprites.drModes[i][1], 0, 0, GetTPage(1, 0, 0x280 + (i * 0x40), 0), &rect);
        SetSprt(&g_FieldScreenStripSprites.sprites[i][0]);
        setRGB0(&g_FieldScreenStripSprites.sprites[i][0], 0x80, 0x80, 0x80);
        setXY0(&g_FieldScreenStripSprites.sprites[i][0], i * 0x80, 0x0);
        setUV0(&g_FieldScreenStripSprites.sprites[i][0], 0x0, 0x0);
        setWH(&g_FieldScreenStripSprites.sprites[i][0], 0x80, SCREEN_HEIGHT);
        SetSemiTrans(&g_FieldScreenStripSprites.sprites[i][0], 0);
        (&g_FieldScreenStripSprites.sprites[i][0])->clut = GetClut(0, 0xE8);
        g_FieldScreenStripSprites.sprites[i][1] = g_FieldScreenStripSprites.sprites[i][0];
    }
}

extern s16 g_FieldScreenStripSpritesEnabled;

void FieldDrawScreenStripSprites(void) {
    int i;

    if (g_FieldScreenStripSpritesEnabled) {
        for (i = 0; i < FIELD_SCREEN_STRIP_COUNT; i++) {
            addPrim(g_FieldCurRenderContext->ot3, &g_FieldScreenStripSprites.sprites[i][g_FieldCurRenderContextIndex]);
            addPrim(g_FieldCurRenderContext->ot3, &g_FieldScreenStripSprites.drModes[i][g_FieldCurRenderContextIndex]);
        }
    }
}

s32 FieldDecodeFontGlyph(u_char* pData, s32* pIsGlyph) {
    u_short code;

    code = (pData[0] << 8) | pData[1];
    if ((u_short)(code - FIELD_FONT_GLYPH_CODE_BASE) < FIELD_FONT_GLYPH_COUNT) {
        *pIsGlyph = 1;
        return code - FIELD_FONT_GLYPH_CODE_BASE;
    }
    *pIsGlyph = 0;
    return Krom2RawAdd(code);
}

// Expand the 15 16-bit rows of a 16x16 glyph bitmap into 18-byte rows of
// 0x00/0xFF mask bytes. A -1 source address means "blank glyph".
void FieldExpandGlyphBitmap(u_char* pDst, u_short* pSrc) {
    int i = 0;
    int bit;

    if (pSrc == (u_short*)-1) {
        u_char c = 0xFF;

        for (i = 0x11F; i >= 0; i--) {
            *pDst++ = c;
        }
        return;
    }

    for (i = 0; i < 0xF; i++) {
        for (bit = 7; bit >= 0; bit--) {
            *pDst++ = (u_char)((*pSrc & (1 << bit)) ? 0xFF : 0);
        }
        for (bit = 0xF; bit >= 8; bit--) {
            *pDst++ = (u_char)((*pSrc & (1 << bit)) ? 0xFF : 0);
        }
        *pDst++ = 0;
        *pDst++ = 0;
        pSrc++;
    }
}

extern s32 g_FieldTextRenderBytesRemaining;

void* FieldDrawTextRow(void* pData, s32 x, s32 frameIndex) {
    u_char glyph[0x120];
    RECT rect;
    RECT srcRect;
    u_char text[0x40];
    s32 isGlyph;
    s32 glyphCode;
    int i;
    int index;
    int line;

    rect.w = FIELD_GLYPH_WIDTH;
    rect.h = FIELD_GLYPH_HEIGHT;
    rect.y = frameIndex << 4;

    for (i = 0; i < 0x40; i++) {
        text[i] = ((u_char*)pData)[i];
    }
    for (i = 0x11F; i >= 0; i--) {
        glyph[i] = 0;
    }

    index = 0;
    if (g_FieldTextRenderBytesRemaining <= 0) {
        line = 0;
    } else {
        line = 0;
        while (line < FIELD_TEXT_ROW_CHAR_COUNT) {
            if (text[index] == 0xD) {
                index++;
                break;
            }
            glyphCode = FieldDecodeFontGlyph(&text[index], &isGlyph);
            index += 2;
            if (isGlyph == 1) {
                srcRect.w = FIELD_GLYPH_WIDTH;
                srcRect.h = FIELD_GLYPH_HEIGHT;
                srcRect.x = glyphCode % FIELD_GLYPH_ATLAS_COLUMNS * FIELD_GLYPH_WIDTH + 0x380;
                srcRect.y = glyphCode / FIELD_GLYPH_ATLAS_COLUMNS * FIELD_GLYPH_HEIGHT + 0x100;
                MoveImage(&srcRect, x + line * FIELD_GLYPH_WIDTH, frameIndex << 4);
            } else {
                FieldExpandGlyphBitmap(glyph, glyphCode);
                rect.x = x + line * FIELD_GLYPH_WIDTH;
                LoadImage(&rect, glyph);
            }
            DrawSync(0);
            line++;
        }
    }

    for (i = 0x11F; i >= 0; i--) {
        glyph[i] = 0;
    }
    for (; line < FIELD_TEXT_ROW_CHAR_COUNT; line++) {
        rect.x = x + line * FIELD_GLYPH_WIDTH;
        LoadImage(&rect, glyph);
        DrawSync(0);
    }

    g_FieldTextRenderBytesRemaining -= index;
    return (u_char*)pData + index;
}

extern int ArchiveDecodeAlignedSize(unsigned int entryIndex);
extern void ArchiveReadFileToBuffer(s32 index, void* pBuffer, u32 arg2, u32 flags);
extern void ArchiveCdDataSync(int mode);

extern s32 g_FieldTextRenderEnabled;
extern void* g_FieldTextRenderData;
extern void* g_FieldTextRenderCursor;
extern s32 g_FieldTextRenderRow;
extern s32 g_FieldTextRenderFrameCounter;
extern s32 g_FieldFontTimBuffer;

// Load the two archive files this effect needs
void FieldLoadTextRenderFiles(void) {
    ArchiveSetIndex(4, 0);
    g_FieldTextRenderBytesRemaining = ArchiveDecodeSize(0xAB);
    g_FieldTextRenderData = HeapAlloc(ArchiveDecodeAlignedSize(0xAB), 1);
    ArchiveReadFileToBuffer(0xAB, g_FieldTextRenderData, 0, 0x80);
    ArchiveCdDataSync(0);
    g_FieldFontTimBuffer = HeapAlloc(ArchiveDecodeAlignedSize(0xAC), 1);
    ArchiveReadFileToBuffer(0xAC, g_FieldFontTimBuffer, 0, 0x80);
    ArchiveCdDataSync(0);
}

// One 16-pixel text row: a draw mode and a sprite per column, duplicated for
// the two render contexts
typedef struct {
    DR_MODE drModes[2][4]; // 0x0
    SPRT sprites[2][4];    // 0x60
} FieldTextRowPrims; // Size: 0x100

extern POLY_GT4 g_FieldTextGradientTopQuads[2];
extern POLY_GT4 g_FieldTextGradientBottomQuads[2];
extern s32 g_FieldTextRenderPrimBlocks;

// Build the two gradient quads the text rows are drawn through, then allocate
// and fill the 16 rows of primitives
/* 97.89% - retail's exact 1520 bytes / 380 instructions, and the body matches
   instruction for instruction but for ONE displaced instruction (`li $v1,0x280`,
   see the end of this note). Every other row diff_func prints is only the
   relocation spelling: retail names each store's absolute address (splat's
   D_800AF7xx labels: `lui $at,%hi(D_800AF78E)` + `sb $v0,%lo(...)($at)`) while
   the typed array spells the same byte as base+offset, which links to the
   identical address.
   The load-bearing finding: the 56 poly field stores are in a fixed ORDER and
   sched2 preserves statement order here (it does NOT regroup them), so the
   sequence below is transcribed from the .s one store at a time. The order is
   grouped by constant value, not by vertex: the 12 x 0xFF stores (top v0/v1 and
   bottom v2/v3 - the white corners), then the two 0x18 y's, then the 12 zero
   stores (top v2/v3, bottom v0/v1 - the black corners), then XY, then UV.
   Writing one quad at a time instead scores 89.64%.
   Two other measured points: a pointer local for the quads collapses all 56
   stores into `sb off(reg)` and halves the code, so every store must name the
   global; and in the SPRT setup SetSemiTrans plus clut=GetClut must be written
   BETWEEN setRGB0 and setUV0 (that is what puts the third RGB byte in
   SetSemiTrans' jal delay slot). The inner 4x2 loop must index the block through
   g_FieldTextRenderPrimBlocks, not through the pRow local, or gcc needs one
   callee-saved register fewer and the whole copy run takes the wrong base.
   The single residual: retail emits li v1,0x280 immediately after li v0,0xff at
   the head of the store group (the x=0x280 constant stays in $v1 across four
   stores far below in the XY group), while this body emits it 25 instructions
   later beside li v0,0x18. Same instruction, same register, a different slot.
   Measured dead: a `s32 right = 0x280;` local (declaration initialiser, gcc
   folds it back to the same 97.89), moving the four x=0x280 stores up next to
   the 0xFF group (93.73 - the stores move too, sched2 does not re-sort them),
   -O3 (97.89), gcc 2.6.0 (97.82), gcc 2.7.2-cdk (70.15).
   Round 385 addenda - the slot is the SCHEDULER's, not cse's: a flat replica of
   this store group compiled with the unit's own cc1 (tools/scripts/cc1_probe.sh)
   reproduces this body's shape exactly (`li $3,0x280` immediately after
   `li $2,0x18`, 18 insns before its first `sh`) and under -O1 the li falls back
   to its use, so the stores keep their order (conservative memory deps) while
   the pure lis are hoisted greedily into one cluster headed by the 0x18 def.
   Retail alone promoted 0x280 into the first cluster beside 0xFF. Everything
   below measured at 1520 bytes unless noted: a do-while-0 around the WHOLE
   56-store group 94.64 (1512, worse - the group switches to
   register+displacement addressing), a do-while-0 around only the 12 zero
   stores 75.68 (1388), `(s16)0x280` and `(u16)0x280` on the four x stores 97.89
   (byte-identical to the plain literal), a `s32 right; right = 0x280;`
   STATEMENT assignment at the group head (the declaration initialiser was
   measured last round) folds back to the same 97.89, a store-to-load-forwarded
   reuse (`x3 = x1`) leaves the slot unchanged in the replica, and permute.sh
   4 min / 1519 iterations printed PERMUTER_NONE base=850 best=850.
   Round 397: the preset is ruled out for good - try_flags.sh --sweep on the live
   body scores 97.89 under 2.7.2 -O2 AND -O3 at -G4/-G8 with -mcpu=3000 and
   =r8000, 70.15 under 2.7.2-cdk, 59.76 under -O1 (where the li falls back to its
   use). Retail's `ori $v1,zero,0x280` sits 60 instructions before its first use
   (0x800AC408, first `sh $v1` at 0x800AC4F8); this body's sits 18 before it.
   Both builds hoist the GetTPage argument constants and the 0xFF def to the head
   of the store block and leave the 0x18 / 0xC8 defs at their use, so the
   hoisting is register- and priority-driven and the 0x280 def lost its chance at
   the head in this build only. Conclusion: retail's def was at the head of the
   store block in RTL, i.e. its source had a statement there whose constant cse
   folds away in this build (every local spelling of 0x280 measures 97.89). Not
   source-reachable: park, do not permute. Round 420 un-parked and re-measured
   this body on today's externs: it compiles and scores the same 97.89 / 1520
   bytes / 380 insns, with the displaced `li $v1,0x280` the ONLY non-relocation
   row - do not brief it again. Round 434 re-un-parked and re-measured it a
   third time: still 97.89 / 1520 / 380, and the `sh $v1,+20` first use is 12
   insns after our def (the note's 18 counts from the `li $2,0x18`). Lever
   c-displaced-li-inside is this function and says park, do not permute. Also
   measured dead this round: the round-433 per-group `do { } while (0)` store
   barrier (one empty barrier after each constant group) collapses the group to
   71.92 / 1332 bytes / 333 insns - cc1 merges the stores across the barriers -
   so the barrier family is closed for this body, not just the whole-group form.
   Round 555: re-un-parked and re-measured a fifth time on today's externs;
   97.89 / 1520 bytes / 380 insns, 230 vs 230 differing lines of which every
   row but `li $v1,0x280` is the relocation spelling. Lever
   c-displaced-li-inside names this function and says park, do not permute, and
   97.89 is below the 99% permuter threshold, so no run this round. No new
   handle: closed.
   Round 603: re-measured live, 97.89 / 1520 bytes / 380 insns, and filtering the
   relocation rows out of the diff leaves exactly ONE non-relocation row
   (`li $v1,0x280`). Also confirmed the transcribed order is the source's: POLY_GT4
   is 0x34 bytes with r0 at +0 (top quad base 0x800AF78C), so the XY group's emitted
   order is plain field order (x0,y0,x1,y1,x2,y2,x3,y3 per quad) - retail's source
   order and its schedule are the same, so nothing was re-sorted.
   NEW, and it closes the local-variable door: a const-valued local cannot be the
   early home. `s32 right;` assigned 0x280 at the head of the store group and AGAIN
   just before the XY group (two defs), with the four x stores spelled `= right`,
   measures the same 97.89 / 1520 / 380 with the def in the same late slot: cse folds
   the const into each store and rematerialises one home at the first use. A one-def
   local is copy-propagated away entirely (measured earlier rounds). So retail's
   early `ori` cannot come from an extra statement in the source - only from the
   scheduler's input, and no spelling in this toolchain moves it. Do not un-park
   this one again.
   Round 640: re-measured live a seventh time, 97.89 / 1520 bytes / 380 insns,
   one non-relocation row. Lever h-constant-home-hoist-is-capped-at-nine-insns is
   the measured reason it is final: a shared li home hoists at most ~9 insns from
   its first use, and retail's def is 60 insns before its first use (`ori
   v1,0x280` at 0x800AC408, first `sh $v1,+20` at 0x800AC4F8), so retail's def
   stood in the RTL at the head and was not hoisted there. The one form of lever
   a-store-order-chooses-the-li-hoist this body had not tried - source-
   interleaving the 0x18 pair into the middle of the 0xFF group - measures
   95.84 / 1520 / 380 with the 0x18 stores moving with it, so this body's source
   order IS its emitted order (round 603's inference, now measured) and the
   interleave door is shut too.
   Round 660: eighth live re-measure, 97.89 / 1520 / 380, one non-relocation row
   (`li $v1,0x280`). The `-fschedule-insns` door is shut as well: cc1's own `.s`
   compiled with the flag added to this unit's flags is byte-identical to the
   default build's (only the flag comment in the header differs), because toplev
   already sets flag_schedule_insns at -O2 (lever
   c-a-second-loads-position-inside-a-block-is-not-source-order, round 461) - so
   retail had the same two schedulers and the position is RTL, not scheduling.
   Round 681 (redo lane): un-parked and re-measured LIVE, unchanged - 97.89% at
   retail's exact 1520 bytes / 380 instructions, the only non-relocation row still
   the displaced li v1,0x280 (retail: 5th insn of the store block, right after
   li v0,0xff; this body: right after li v0,0x18). Lever c-displaced-li-inside in
   tools/rounds/levers.md is this function and still reads park, do not permute.
   Not the relocation-only 99.x class: the sizes match but the def MOVES an
   instruction, so everything between the two slots shifts and the object bytes
   genuinely differ - check_bin.sh fails, and the typed-global-spelling escape
   does not apply. Re-verified this round (not re-tried): all 56 store relocations
   are base+addend off g_FieldTextGradientTopQuads = 0x800AF788 and map 1:1 onto
   retail's absolute D_800AF78E form, which is why those diff rows are free. The
   round-603 size argument is not airtight, recorded so a future lane does not
   lean on it: "retail's stream has no spare instruction, so the early ori cannot
   be an extra source statement" does not rule out a const-valued LOCAL (that
   local's li IS one of the stores' own materialisations, so no insn is added);
   the door is closed by the measured fold of a s32 right assigned at the group
   head, not by the size argument. Nothing new attempted - this shape is the max
   this cc1 gives under Default.
/* */
#ifndef NON_MATCHING
INCLUDE_ASM("asm/field/nonmatchings/main/misc9", func_800AC3AC);
#else
void func_800AC3AC(void) {
    FieldTextRowPrims* pRow;
    SPRT* pSprite;
    s32 i;
    s32 j;

    SetPolyGT4(&g_FieldTextGradientTopQuads[0]);
    SetPolyGT4(&g_FieldTextGradientBottomQuads[0]);

    // Retail's store order (sched2 groups by the constant register).
    g_FieldTextGradientTopQuads[0].b0 = 0xFF;
    g_FieldTextGradientTopQuads[0].g0 = 0xFF;
    g_FieldTextGradientTopQuads[0].r0 = 0xFF;
    g_FieldTextGradientTopQuads[0].b1 = 0xFF;
    g_FieldTextGradientTopQuads[0].g1 = 0xFF;
    g_FieldTextGradientTopQuads[0].r1 = 0xFF;
    g_FieldTextGradientBottomQuads[0].b2 = 0xFF;
    g_FieldTextGradientBottomQuads[0].g2 = 0xFF;
    g_FieldTextGradientBottomQuads[0].r2 = 0xFF;
    g_FieldTextGradientBottomQuads[0].b3 = 0xFF;
    g_FieldTextGradientBottomQuads[0].g3 = 0xFF;
    g_FieldTextGradientBottomQuads[0].r3 = 0xFF;
    g_FieldTextGradientTopQuads[0].y2 = 0x18;
    g_FieldTextGradientTopQuads[0].y3 = 0x18;
    g_FieldTextGradientTopQuads[0].b2 = 0;
    g_FieldTextGradientTopQuads[0].g2 = 0;
    g_FieldTextGradientTopQuads[0].r2 = 0;
    g_FieldTextGradientTopQuads[0].b3 = 0;
    g_FieldTextGradientTopQuads[0].g3 = 0;
    g_FieldTextGradientTopQuads[0].r3 = 0;
    g_FieldTextGradientBottomQuads[0].b0 = 0;
    g_FieldTextGradientBottomQuads[0].g0 = 0;
    g_FieldTextGradientBottomQuads[0].r0 = 0;
    g_FieldTextGradientBottomQuads[0].b1 = 0;
    g_FieldTextGradientBottomQuads[0].g1 = 0;
    g_FieldTextGradientBottomQuads[0].r1 = 0;
    g_FieldTextGradientTopQuads[0].x0 = 0;
    g_FieldTextGradientTopQuads[0].y0 = 0;
    g_FieldTextGradientTopQuads[0].x1 = 0x280;
    g_FieldTextGradientTopQuads[0].y1 = 0;
    g_FieldTextGradientTopQuads[0].x2 = 0;
    g_FieldTextGradientTopQuads[0].x3 = 0x280;
    g_FieldTextGradientBottomQuads[0].x0 = 0;
    g_FieldTextGradientBottomQuads[0].y0 = 0xC8;
    g_FieldTextGradientBottomQuads[0].y1 = 0xC8;
    g_FieldTextGradientBottomQuads[0].y2 = 0xE0;
    g_FieldTextGradientBottomQuads[0].y3 = 0xE0;
    g_FieldTextGradientBottomQuads[0].x1 = 0x280;
    g_FieldTextGradientBottomQuads[0].x2 = 0;
    g_FieldTextGradientBottomQuads[0].x3 = 0x280;
    g_FieldTextGradientTopQuads[0].u0 = 0;
    g_FieldTextGradientTopQuads[0].v0 = 0;
    g_FieldTextGradientTopQuads[0].u1 = 2;
    g_FieldTextGradientTopQuads[0].v1 = 0;
    g_FieldTextGradientTopQuads[0].u2 = 0;
    g_FieldTextGradientTopQuads[0].v2 = 2;
    g_FieldTextGradientTopQuads[0].u3 = 2;
    g_FieldTextGradientTopQuads[0].v3 = 2;
    g_FieldTextGradientBottomQuads[0].u0 = 0;
    g_FieldTextGradientBottomQuads[0].v0 = 0;
    g_FieldTextGradientBottomQuads[0].u1 = 2;
    g_FieldTextGradientBottomQuads[0].v1 = 0;
    g_FieldTextGradientBottomQuads[0].u2 = 0;
    g_FieldTextGradientBottomQuads[0].v2 = 2;
    g_FieldTextGradientBottomQuads[0].u3 = 2;
    g_FieldTextGradientBottomQuads[0].v3 = 2;

    g_FieldTextGradientTopQuads[0].tpage = GetTPage(1, 2, 0x3C0, 0x100);
    g_FieldTextGradientBottomQuads[0].tpage = GetTPage(1, 2, 0x3C0, 0x100);
    g_FieldTextGradientTopQuads[0].clut = GetClut(0, 0x1FF);
    g_FieldTextGradientBottomQuads[0].clut = GetClut(0, 0x1FF);
    SetSemiTrans(&g_FieldTextGradientTopQuads[0], 1);
    SetSemiTrans(&g_FieldTextGradientBottomQuads[0], 1);

    g_FieldTextGradientTopQuads[1] = g_FieldTextGradientTopQuads[0];
    g_FieldTextGradientBottomQuads[1] = g_FieldTextGradientBottomQuads[0];

    g_FieldTextRenderPrimBlocks = (s32)HeapAlloc(0x1000, 1);
    for (i = 0; i < 0x10; i++) {
        pRow = (FieldTextRowPrims*)(g_FieldTextRenderPrimBlocks + i * 0x100);
        pSprite = &pRow->sprites[0][0];
        SetSprt(pSprite);
        setRGB0(pSprite, 0x80, 0x80, 0x80);
        SetSemiTrans(pSprite, 0);
        pSprite->clut = GetClut(0, 0x1FF);
        setUV0(pSprite, 0, i << 4);
        setWH(pSprite, 0x80, 0x10);
        setXY0(pSprite, 0x40, i << 4);

        pRow->sprites[1][0] = pRow->sprites[0][0];
        pRow->sprites[0][1] = pRow->sprites[0][0];
        pRow->sprites[1][1] = pRow->sprites[0][0];
        pRow->sprites[0][2] = pRow->sprites[0][0];
        pRow->sprites[1][2] = pRow->sprites[0][0];
        pRow->sprites[0][3] = pRow->sprites[0][0];
        pRow->sprites[1][3] = pRow->sprites[0][0];

        for (j = 0; j < 4; j++) {
            ((FieldTextRowPrims *)(g_FieldTextRenderPrimBlocks + i * 0x100))->sprites[0][j].x0 = 0x40 + j * 0x80;
            ((FieldTextRowPrims *)(g_FieldTextRenderPrimBlocks + i * 0x100))->sprites[1][j].x0 = 0x40 + j * 0x80;
            SetDrawMode(&((FieldTextRowPrims *)(g_FieldTextRenderPrimBlocks + i * 0x100))->drModes[0][j], 0, 0, GetTPage(1, 0, 0x300 + j * 0x40, 0), 0);
            SetDrawMode(&((FieldTextRowPrims *)(g_FieldTextRenderPrimBlocks + i * 0x100))->drModes[1][j], 0, 0, GetTPage(1, 0, 0x300 + j * 0x40, 0), 0);
        }
    }
}
#endif

// BEST-SHAPE 80.70% (512 bytes, retail 500 = 125 insns; this body is 128, 155 differing
//    lines - the lowest line count of every body measured here, which is why it is the
//    park). Three bodies, all with the same one named residual:
//    (a) this one, retail own shape - four explicit sprites[ctx][0..3].y0 stores
//        between the y load and the j loop, int y: 80.70 / 512 / 128;
//    (b) same with `short y`: 80.34 / 512 / 128 (byte-identical to the previous
//        round note; u_char y is byte-identical again, the load is lbu);
//    (c) y load + ONE store inside the j loop: 81.27 / 520 / 130 - the higher
//        percentage is objdiff noise, it is 5 insns out where (a) is 3.
//    THE RESIDUAL IS ONE REGISTER CLASS, not structure: retail fits the whole
//    function in t-regs with NO frame (jr ra, no sp adjust). Everything matches
//    except that cc1 allocates the loop.c-hoisted ((ctx + 1) & 1) * 0x50 (the y0
//    source offset) to $s0, costing subu sp,8 / sw s0 / lw s0 / addu sp,8 = the
//    whole 3-insn surplus. Retail keeps that offset in t9 and the outer byte
//    counter in t8; this body keeps the counter in t9 and the offset in s0. Live
//    value counts are IDENTICAL (8 each: pBlock, ctx, ctx*0x50, other-ctx offset,
//    outer counter, render context, one 0xFFFFFF, one 0xFF000000), so it is an
//    allocator tie, not pressure - and the same tie survives every declaration
//    order tried (pBlock first vs last, y first vs last, int y / short y / u_char
//    y). Presets are not the question: this unit is gcc-2.7.2 Default for certain
//    (2.6.0 drops FieldInitSpriteList to 94.94, FieldDrawScreenOverlayPrims 96.72,
//    FieldDecodeFontGlyph 87.29; 2.7.2-cdk rejects the unit mixed declarations).
//    Other dead ends from earlier rounds, all re-checked: ctx ^ 1 for the other
//    context index (xori, 74.50), the two addPrim poly arguments as rows of
//    g_FieldTextGradientTopQuads[2][2], a separate `other` local, four y0 stores
//    as one statement. Next idea: make the y0 source offset die inside the loop
//    (recompute it per outer iteration) so it never competes with the counter for
//    a t-reg - the cost is 2 insns per outer iteration, i.e. only worth it if the
//    loop is peeled, so probably a dead end too.
//    ROUND 585 addendum - the live-value count above is wrong, and this is the real
//    named residual: retail's inner loop has THREE loop.c walkers (t1 = j*0x14 byte
//    offset, t2 = the addPrim sprite address, a2 = the drMode row) and recomputes the
//    four y0 store bases per OUTER iteration (`addu v1,t5,t6` in the loop head), while
//    this body adds a FOURTH walker for them ($11 = pBlock + ctx*0x50, `addu $11,$11,0x100`
//    in the outer tail) plus one extra outer increment. That is the register the
//    ((ctx+1)&1) offset loses to $s0, i.e. the 3-insn surplus is one giv too many, not a
//    tie. loop.c adds it because pBlock is already a biv and ctx*0x50 is invariant, so no
//    source spelling asks for retail's per-iteration sum. Measured this round: `SPRT* pRow
//    = pBlock->sprites[ctx];` then `pRow[0..3].y0 = y` with the addPrim sites unchanged
//    = 78.98 / 512 / 128 (the extra temp makes it worse). What has to go is ONE of the two
//    sprite walkers (t1 and t2 are the same address in retail, so the source's addPrim `p`
//    is two expressions there) - that is the next thing to try, not another header order.
//    ROUND 596 (redo lane, four scored bodies, none a new best): the park above re-measures
//    live at 80.70 / 512 / 128 with the frame (subu sp,8 / sw s0 / lw s0). (1) GOTO BACK EDGE
//    on the outer loop (lever a-goto-back-edge): 68.98 / 500 bytes / 125 insns - it does
//    delete the frame and $s0 and reaches retail's exact instruction count, but with no
//    NOTE_INSN_LOOP_BEG nothing hoists, so ctx*0x50, ((ctx+1)&1)*0x50 and the context
//    pointer are re-formed per iteration (13 more insns inside the body) and every register
//    moves. Not one edit from 100 - the hoisting is worth more than the frame. (2) one
//    induction variable (`u8* pBlocks` + `(FieldTextRowPrims*)(pBlocks + i)` at all six
//    sites): 79.51 / 504 / 126, no frame, but cc1 rewrites the test as a pointer compare
//    (`addiu v0,t8,4096 / slt v0,t2,v0`) where retail has `slti v0,t8,0x1000`, and the
//    store base is still walked. (3) pRow/pMode pointers for the two addPrim args and the
//    y0 group left array-spelled (removing one of the two sprite expressions, which is what
//    the round-585 note asks for): 72.92 / 492 / 123 - the frame comes back. So the walker
//    count is not the free variable the round-585 note hoped; the frame is decided by
//    whether the four y0 stores are biv-based, and only the goto form declines that.
// BEST-SHAPE 80.70% (512 bytes, retail 500 = 125 insns; this body is 128) - re-measured
//    LIVE in round 597 with the same body, so the number is not stale:
//    `unpark` then diff_func = 80.70 / 512 / 128, frame subu sp,8 + sw/lw s0.
//    THE RESIDUAL IS ONE VALUE LIVE ACROSS THE INNER LOOP. Retail holds NINE values
//    across the j loop: t0 = g_FieldCurRenderContext (the ot3 base), t2 = the sprite
//    ot-address walker, a2 = the drMode walker, t4 = 0xFFFFFF, t7 = 0xFF000000,
//    t5 = pBlock, t6 = 0x50*ctx, t8 = the byte counter, t9 = 0x50*((ctx+1)&1).
//    This body holds TEN: it adds one because cc1 AUTO-INCREMENTS the four y0 stores'
//    base - `addu t3,t5,t8` in the outer head and `addiu t3,t3,0x100` in the outer
//    tail, so the base stays live through the whole inner loop - where retail forms
//    that base per iteration (`addu v1,t5,t6`, right after the y0 load) and lets it
//    die after the four `sh v0,0x6A/0x7E/0x92/0xA6(v1)`. The tenth value is what
//    costs the frame: the other-ctx offset 0x50*((ctx+1)&1), which retail keeps in
//    t9, spills to s0 here. Everything else (the two addPrim expansions in the
//    preheader, the j loop's three walkers, the 3*ctx*0x10 drMode init, the
//    (y0-1)&0xFF, the slti 0x1000 / addiu 0x100 counter) is instruction for
//    instruction what retail has; only which register each value sits in differs.
//    MEASURED DEAD (do not retry): this body's shape is the max under Default;
//    try_flags 2.7.2-cdk -O2 -G8 = 60.32 (round 597); 2.6.0 / 2.7.2 / -O1..-O3 /
//    -G4/-G8 / -mcpu 3000|r8000 were swept in earlier rounds (round 585);
//    `SPRT* pRow = pBlock->sprites[ctx]` then pRow[k].y0 = y: 78.98; pRow/pMode
//    pointers for the two addPrim args with the y0 group array-spelled: 72.92;
//    goto back-edge on the outer loop: 68.98 (125 insns / 500 bytes, no frame, but
//    with no NOTE_INSN_LOOP_BEG nothing hoists and 13 insns move into the body);
//    one u8* induction variable + pointer-compare test: 79.51 (126 insns);
//    y load plus ONE store inside the j loop: 81.27 / 130 (5 insns out);
//    short y / u_char y: byte-identical; ctx ^ 1 for the other index: 74.50;
//    the two addPrim poly args as rows of g_FieldTextGradientTopQuads[2][2].
//    NEXT: the only untried axes left are (a) getting cse1 to stop merging the four
//    stores' base so loop.c sees one use instead of four (every pointer-local
//    spelling of that was worse), and (b) precomputing the two 0x50*ctx offsets in
//    the source before the loop under the goto form, which needs a raw cast and so
//    was not tried. No twin in the repo.
// ROUND 638 (redo lane) - 91.90% / 496 bytes / 124 insns against retail 500 / 125, no frame. NEW BEST:
//    the round-597 park re-measured live at 80.70 / 512 / 128 (frame subu sp,8), so this is +11 points and
//    it comes from ONE change: the outer loop no longer WALKS a pBlock pointer. Hoisting the table address
//    into an s32 local once and forming the row per iteration as
//    pBlock = (FieldTextRowPrims*)(primBlocks + i) makes cc1 re-form the row base each outer iteration
//    (addu v1,t9,t5), which is retail's addu v1,t5,t6. The walked-pointer form (pBlock++) makes the row
//    base a THIRD giv and needs the frame.
//    Four scored bodies this round, all with the y0 stores array-spelled through pBlock:
//    (a) the same expression inline as g_FieldTextRenderPrimBlocks + i, no hoisted s32: 88.78 / 496 / 124
//        (the global is re-loaded inside the loop and the counter doubles as the address register);
//    (b) hoisted s32 primBlocks (this body): 91.90 / 496 / 124;
//    (c) the addPrim sprite argument spelled as byte arithmetic,
//        (SPRT*)((u8*)pBlock->sprites[ctx] + j * 0x14): the object is IDENTICAL to (b), cc1 canonicalises
//        both spellings, so the int-form idea at the end of the round-585 note is dead;
//    (d) SPRT* pSprites = pBlock->sprites[ctx] shared by the y0 group and the addPrim argument with
//        pBlock++: 83.38 / 484 / 121. This one reproduces retail's outer TAIL exactly
//        (addiu t8,t8,0x100 / slti v0,t8,0x1000 / bnez / addiu t5,t5,0x100 in the delay slot) but moves
//        the y0 stores to 0xA/0x1E(pSprites) and costs 8 points.
//    THE TWO REMAINING RESIDUALS, both loop.c giv decisions:
//    (1) OUTER: retail keeps BOTH a walker (t5 = row base walked 0x100, incremented in the bnez delay slot)
//        and the byte counter (t8, +0x100 in the body, slti 0x1000). This body has only the counter (t5 = i)
//        and re-forms base+i in the head, so its bnez delay slot is a nop and jr is preceded by a nop.
//        The walker only appears when the source walks a pointer, and then the y0 base becomes a walker
//        too - the two decisions are coupled in this cc1 and no spelling tried separates them.
//    (2) INNER: retail computes the sprite tag address TWICE per j - addu a0,t6,t5 then addu a0,t1,a0
//        (t1 = j*0x14 as BYTES, a third giv) for the memory operand, plus a separate pointer walker
//        t2 = t5+t6+0x60 used only for the 0xFFFFFF mask. This body uses ONE walker (a1) for both and
//        spends a move a1,v1 duplicating the y0 base.
//    Both residuals are one trade: retail spends an add per iteration where this cc1 finds a register.
//    NEXT untried handle: make the y0 group's base non-combinable with the row biv WHILE the row pointer
//    is walked - e.g. walk a u8* and cast per store, or derive the sprite group into a local per iteration
//    that the addPrim argument also uses. No twin in the repo.
// ROUND 656 (redo lane; 91.90% re-measured LIVE, not stale: 496 bytes / 124 insns against retail 500 / 125,
//    frame 0, differing lines 151) - the round-638 body stays the park, and the round-638 "NEXT untried handle"
//    (make the y0 base non-combinable with the row biv while the row pointer is walked) was tried and MEASURED
//    this round. It works for the outer body and confirms a structural fact about retail's source, but objdiff
//    scores it lower because the inner loop loses retail's double sprite-address computation.
//    NEW FACT - RETAIL'S OUTER LOOP IS NOT A loop.c LOOP, IT IS HAND-ROLLED (goto): retail materialises
//    0xFFFFFF TWICE (t3 then t4) and 0xFF000000 TWICE (t7 then t2). Every loop.c body measured here shares
//    ONE copy of each, because cse_around_loop propagates the constant into the loop; a goto back edge keeps
//    cse per basic block and the duplicate appears - which is exactly retail. So the goto is not only the
//    walker's source, it is also what the duplicated constants prove. Retail's +2 instructions over the
//    loop body are those two rematerialised constants.
//    (a) GOTO + the round-638 shape with the row walked as `u8* pRow` and the two invariants hoisted into
//        source locals (`s32 spriteOfs = ctx * 0x50; s32 otherOfs = ((ctx + 1) & 1) * 0x50;`), y0 group
//        spelled `*(s16*)(pRow + spriteOfs + 0x6A/0x7E/0x92/0xA6)`: 76.15 / 504 / 126. The OUTER BODY COMES OUT
//        INSTRUCTION FOR INSTRUCTION RETAIL (`sll v0,ctx,1 / addu / sll 0x4 / addu a2,row,v0` for the mode
//        base, `addu v0,row,otherOfs`, `addu v1,row,spriteOfs`, 4 `sh` at 0x6A/0x7E/0x92/0xA6, the latch
//        `addiu counter,256 / slti 0x1000 / bnez / addiu row,256`), and both constant pairs duplicate. The
//        cost is the inner loop: 39 insns against retail's 40 because cc1 folds the addPrim argument's 0x60
//        into the tag store's displacement, which defeats retail's split (see below), plus an outer-body
//        `lui/lw` reload of g_FieldCurRenderContext that retail keeps in t0.
//    (b) the same goto body with the context hoisted into `RenderContext* pCtx` and per-row `SPRT* pSprites /
//        DR_MODE* pModes` locals: 75.24 / 480 / 120. The pCtx hoist does give retail's `lui at,1 / addu at,t0,at
//        / lw -0x7F2C(at)` shape, but the per-row pointer lets cc1 reuse the y0 base for the sprite row
//        (`addiu a0,v1,0x60`, one insn where retail spends `addiu v0,t6,0x60 / addu t2,row,v0`) and the inner
//        loop drops to 36.
//    THE INNER RESIDUAL, NAMED, and why no spelling reaches it: retail computes the sprite address TWICE per
//    j in two different shapes - the tag-store memory operand as `addu a0,t6,row` + `addu a0,t1,a0` (index
//    FIRST, t1 = j*0x14 as a giv) with displacement 0x60, and the value it pushes into *ot as a separate
//    WALKER t2 = row + 0x50*ctx + 0x60 + 0x14j. Both are the same expression (`&sprites[ctx][j]`) written
//    twice by addPrim's two statements, so cse1 must merge them in every spelling: all 6 bodies measured
//    across rounds 585/597/638/656 give ONE register for the pair, never two. Retail's split needs cse to
//    fail, i.e. two textually different source expressions for one address, and none has been found. The
//    park therefore scores on the inner loop (retail's 40 insns reproduced in the loop form) and pays with
//    the outer walker: 1 instruction / 4 bytes short, which is the whole of the 91.90.
//    MEASURED AND DEAD THIS ROUND (do not retry): the two goto bodies above; hoisting g_FieldCurRenderContext
//    into a `u_long* ot` local (retail re-forms ot3's address per access, so a precomputed ot pointer is
//    strictly worse). Everything in the round-638 note's DEAD list still stands.
//    NEXT: the only remaining axis is the inner loop's cse failure; the outer body is solved (goto form,
//    reproduced above). A lane that finds a spelling making cc1 keep two registers for `&sprites[ctx][j]`
//    wins the function - the goto body needs only that plus leaving the context hoisted.
// ROUND 676 (redo lane): the round-638 body re-measured LIVE at 91.90% / 496 bytes / 124 insns (retail 500 / 125), 151 differing lines - not stale.
//    NEW FINDING, and it splits the problem in two halves that have each been solved separately. Spelling the two
//    addPrim arguments through the GLOBAL expression instead of the pBlock local -
//    addPrim(ot3, &((FieldTextRowPrims*)(primBlocks + i))->sprites[ctx][j]) - makes loop.c stop strength-reducing the
//    tag-store MEM address and reproduces retail's inner-loop address pair INSTRUCTION FOR INSTRUCTION, just in
//    different registers: and mask,spriteWalker / addiu spriteWalker,20 / addu a0,ctxOfs,row / addu a0,jx20,a0 /
//    addiu jx20,20 / lw v0,0x60(a0) - retail's type-3 giv (j*0x14 kept in a register) included, which the park body
//    never produces. That body is 79.51% / 504 bytes / 126 insns: it fixes the inner loop (39 -> 40 insns, retail's
//    exact shape) and pays for it with the OUTER test, which loop.c then REPLACES with a giv comparison
//    (addiu v0,counter,4096 / slt v0,row,limit) where retail keeps slti v0,counter,0x1000. That is exactly the +1
//    instruction, plus a nop in the bnez delay slot where retail puts addiu row,row,0x100.
//    So the residual is NOT one allocator tie: park-body args => outer test right, inner loop wrong (124);
//    inline-global args => inner loop right, outer test wrong (126). A body carrying BOTH needs an outer counter that
//    loop.c cannot replace while the arg expression stays independent of the walked pBlock - the untried handle.
//    MEASURED DEAD THIS ROUND (do not retry): per-row SPRT*/DR_MODE* pointer locals (pSprites/pModes = pBlock->sprites
//    [ctx] / drModes[ctx], args pSprites+j / pModes+j): 70.80 / 496 / 124 WITH a frame; byte arithmetic with hoisted
//    s32 spriteOfs = ctx*0x50+0x60 and modeOfs = ctx*0x30, args (SPRT*)((u8*)pBlock + spriteOfs + j*sizeof(SPRT)):
//    70.39 / 496 / 124 WITH a frame; sprite arg through a pRow local with the drMode arg inline-global: 77.22 / 496 /
//    124 (cse merges the two spellings, so nothing is gained). Everything in the round-638 and round-656 DEAD lists
//    still stands, including the goto form (76.15/504/126, outer body exact, inner loop loses the split) and
//    hoisting the render context into a pointer local.
//    No twin in the repo (twin_for.py prints 'no twin').
// ROUND 686 (redo lane): the round-638 body re-measured LIVE at 91.90% / 496 bytes / 124 insns (retail 500 / 125),
//    so its number is not stale. Its residual is the outer-loop TAIL plus one inner-loop pair, and this round measured the
//    only two bodies that carry retail's tail at all - both fail for the same reason, a second live callee-saved register:
//    (a) WALKED row pointer with the increment as a trailing `pBlock++` (y0 group and both addPrim args through pBlock):
//        80.70 / 512 / 128, frame subu sp,8 + s0 save/restore - i.e. a re-measurement of the round-638-(d)/(597) shape. The tail
//        gains retail's second increment (`addiu t3,t3,256` walker next to `addiu t9,t9,256` counter) but the cost is the
//        frame, and the preheader stops using pBlock as the base for the three s16 walkers' chain.
//    (b) the untried round-676 handle, i.e. walked pBlock for the y0 group ONLY and both addPrim args spelled through the
//        inline global expression `&((FieldTextRowPrims *)(primBlocks + i))->sprites[ctx][j]`: 88.19 / 532 / 133 with TWO
//        saves (s0 AND s1, frame 8). This is the first body that reproduces retail's outer tail INSTRUCTION FOR INSTRUCTION
//        (`addiu t8,t8,256 / slti v0,t8,4096 / bnez / addiu t7,t7,256`, counter and walker both) AND keeps slti in the
//        test, but the inner loop blows up by 8 instructions: the row base is live for the args (a giv) while the walked
//        pBlock is live for the y0 group, so the args' sprite walker and the drMode walker both need a register and cc1
//        keeps them in s0/s1. So the tail and the inner loop are NOT separable through the arg spelling either: the tail
//        needs the row pointer walked, and the moment the row pointer is walked the inner-loop address pair has one giv
//        too many. Same conclusion as round 676 from the other side, now measured, not assumed.
//    MEASURED DEAD THIS ROUND (do not retry): both bodies above. Everything in the round-638, -656 and -676 DEAD lists
//    still stands. lever.py 'loop hoist invariant walker giv' was read again and names no new axis for this shape.
//    NEXT handle, off the .s and never tried: retail's inner loop keeps the sprite address in TWO forms because it reads
//    it twice with a store through it in between (`sw v0,96(a0)` sits between the `lw v0,96(a0)` and the `and a1,t2,0xFFFFFF`
//    that feeds the ot store) - a spelling where the second read of `p` is not textually the same pointer, e.g. reading the
//    tag back off the address the macro already stored through, is the only remaining way to force cse to keep both.
// ROUND 707 (park re-measured LIVE at 91.90 / 496 bytes / 124 insns, retail 500 / 125 - not stale), two measurements:
//    (a) the sprite arg spelled `pBlock->sprites[ctx] + j` instead of `&pBlock->sprites[ctx][j]` (pointer + index, the
//        base an explicit array decay): IDENTICAL 91.90 / 496 / 124 - cc1 forms the same walker, so the index spelling
//        does not decide the inner-loop register count. (b) the untried cross of round 656's goto-shape OUTER (walked
//        `u8* pRow += 0x100` with the counter test) and round 676's inline-global SPRITE arg
//        `&((FieldTextRowPrims*)(primBlocks + i))->sprites[ctx][j]` with the drMode arg through the walked pBlock:
//        88.39 / 532 / 133 - it lands on round 686-(b)'s body (532 / 133, two saves) and the outer tail again degenerates,
//        so the counter/walker tail and the two-register inner address are indeed inseparable from the arg spelling.
//    Everything above still stands; the residual is unchanged.
// ROUND 728 (redo lane): the park body re-measured LIVE at 91.90 / 496 bytes / 124 insns (retail 500 / 125),
//    frame 0, no s-register, so the number is not stale. Round 676's alternative was also re-measured live to make
//    sure the split it reported is real, not a stale object: the body with both addPrim args spelled through the
//    inline-global `&((FieldTextRowPrims*)(primBlocks + i))->sprites[ctx][j]` is 79.51 / 504 / 126, exactly as
//    recorded, and its +1 is exactly `addiu v0,counter,4096` + `slt v0,row,v0` in place of retail's
//    `slti v0,counter,4096`, with a nop where retail increments the row walker in the bnez slot. So the two bodies
//    bracket retail (124 / 126 around 125) and both halves of the function have a body that reproduces them.
//    Detailed count of the park's residual, for the next lane: retail's inner loop spends 3 insns forming
//    `&pBlock->sprites[ctx][j]` per iteration (addu base+ctx*0x50, addu that+scaled-j-giv, addiu the j giv) plus a
//    separate `addiu` for the tag-address giv t2; the park spends 1 (addiu its own pointer walker) + 1 (addiu the
//    unscaled j counter) and pays the other one back as a `move a1,v1` in the OUTER head, which is the whole of the
//    -1. Neither half can be converted into the other from source: every arg spelling that produces the inner
//    pair (676/707) also lets loop.c eliminate the outer biv, and every spelling that keeps the biv (this park,
//    686a, 707b) keeps one pointer walker too many. Nothing measured this round beat 91.90; not retried, all dead
//    above: the walker bodies (686a 80.70, 686b 88.19, 707b 88.39), pointer/element locals, byte arithmetic,
//    -G0 and cdk. No twin in the repo.
// ROUND 770 (redo lane): the round-638 park re-measured LIVE three times this round at 91.90 / 496 bytes / 124
//    insns (retail 500 / 125), frame 0, no s-register - not stale. TWO new measurements, both worse:
//    (a) a `do { } while (0);` BLOCK BARRIER between the y0 store group and the j loop (the block-boundary lever):
//        83.46 / 496 / 124, same size but the whole preheader/loop register assignment moves off retail's.
//    (b) the y0 group through a per-row `SPRT* pSpr = pBlock->sprites[ctx]` local (pSpr[0..3].y0) with both addPrim
//        args left array-spelled on pBlock - the shape that should stop the y0 base and the tag-store walker from
//        sharing one pseudo: 82.30 / 512 / 128, i.e. it costs a third sprite address register (round 585's body
//        without the arg pointers), so the split is NOT reachable by naming the y0 base either.
//    New structural reading of the .s, for the next lane: the compiler's whole register file is shifted (its j
//    counter is $9 where retail's is t3, its 0xFFFFFF is $11 where retail's is t4), so even at 125 insns this body
//    could not read near 100 - the diff is 151 lines of which the arithmetic is identical, only the names move.
//    The one instruction is exactly retail's `addiu t5,t5,256` (pBlock walker) in the outer bnez slot where this
//    body has a nop and re-forms `addu $4,$25,$13` (pBlock = primBlocks + i) in the outer head: i.e. retail walks
//    the row base AND keeps a byte counter, and the park trades the walker for the re-formed addu plus the
//    `move $6,$3` that starts the tag-store walker. Every walker spelling measured (686a 80.70, 686b 88.19,
//    707b 88.39, 597 80.70) pays a frame or 8 inner-loop insns for it; every non-walker spelling (this park)
//    is one short. Nothing in this round beat 91.90.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/field/nonmatchings/main/misc9", func_800AC99C);
#else
void func_800AC99C(void) {
    int ctx;
    int i;
    int j;
    int y;
    s32 primBlocks;
    FieldTextRowPrims* pBlock;

    ctx = g_FieldCurRenderContextIndex;
    addPrim(g_FieldCurRenderContext->ot3, &g_FieldTextGradientBottomQuads[ctx]);
    addPrim(g_FieldCurRenderContext->ot3, &g_FieldTextGradientBottomQuads[ctx - 2]);

    primBlocks = g_FieldTextRenderPrimBlocks;
    for (i = 0; i < 0x1000; i += 0x100) {
        pBlock = (FieldTextRowPrims*)(primBlocks + i);
        y = (pBlock->sprites[(ctx + 1) & 1][0].y0 - 1) & 0xFF;
        pBlock->sprites[ctx][0].y0 = y;
        pBlock->sprites[ctx][1].y0 = y;
        pBlock->sprites[ctx][2].y0 = y;
        pBlock->sprites[ctx][3].y0 = y;
        for (j = 0; j < 4; j++) {
            addPrim(g_FieldCurRenderContext->ot3, &pBlock->sprites[ctx][j]);
            addPrim(g_FieldCurRenderContext->ot3, &pBlock->drModes[ctx][j]);
        }
    }
}
#endif















void FieldLoadFontTIMAndClearRect(void) {
    RECT rect;
    s32* pBuffer;
    s32 empty;
    int i;

    FieldLoadTIMWithClut((u_long*)g_FieldFontTimBuffer, 0x380, 0x100, 0, 0x1FF, 0, 0);
    DrawSync(0);
    HeapFree(g_FieldFontTimBuffer);

    pBuffer = HeapAlloc(0x200, 1);
    empty = -1;
    for (i = 0x7F; i >= 0; i--) {
        pBuffer[i] = empty;
    }

    rect.x = 0x3C0;
    rect.y = 0x100;
    rect.w = 0x40;
    rect.h = 4;
    LoadImage(&rect, pBuffer);
    DrawSync(0);
    HeapFree(pBuffer);
}

extern void FieldLoadTextRenderFiles();
extern void func_800AC3AC();

void FieldInitTextRender(void) {
    RECT rect; // unused, but the original frame has this 8-byte slot

    if (g_FieldTextRenderEnabled) {
        FieldLoadTextRenderFiles();
        func_800AC3AC();
        g_FieldTextRenderFrameCounter = 0;
        g_FieldTextRenderRow = 0xF;
        g_FieldTextRenderCursor = g_FieldTextRenderData;
    }
}

extern s32 g_FieldTextRenderPrimBlocks;

void FieldFreeTextRender(void) {
    if (g_FieldTextRenderEnabled) {
        HeapFree(g_FieldTextRenderData);
        HeapFree(g_FieldTextRenderPrimBlocks);
    }
}

void* FieldDrawTextRow(void* pData, s32 offset, s32 frame);

void FieldUpdateTextRender(void) {
    if (g_FieldTextRenderEnabled) {
        if ((g_FieldTextRenderFrameCounter & 0xF) == 0) {
            g_FieldTextRenderCursor = FieldDrawTextRow(g_FieldTextRenderCursor, 0x300, g_FieldTextRenderRow & 0xF);
            g_FieldTextRenderRow++;
        }
        g_FieldTextRenderFrameCounter++;
    }
}

short FieldScriptVMGetInstructionArgumentS16(int offset) {
    u_char* pData;

    pData = g_FieldScriptVMCurScriptData + (g_FieldScriptVMCurActor->scriptInstructionPointer + offset);
    return (pData[0] + (pData[1] << 8));
}

int FieldScriptVMGetInstructionArgument(int argumentIndex) {
    u_char* pData;

    pData = g_FieldScriptVMCurScriptData + (g_FieldScriptVMCurActor->scriptInstructionPointer + argumentIndex);
    return *pData | *(pData + 1) <<  8;
}

int FieldScriptVMGetArgument(int index) {
    int nArgument;

    nArgument = FieldScriptVMGetInstructionArgument(index);
    if (!(nArgument & 0x8000)) 
        return FieldScriptVMGetVariableValue(nArgument & 0xFFFF);
    return nArgument & 0x7FFF;
}
