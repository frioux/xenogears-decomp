#include "common.h"
#include "field/actor.h"
#include "system/memory.h"
#include "psyq/libgpu.h"

extern void func_8001E148(SpriteData* pSpriteData);
extern void func_8001E3D8(SpriteData* pSpriteData, void* pArg);
extern void func_8001E9BC(SpriteData* pSpriteData, u_long* pOt);
extern void func_8001EE88(SpriteData* pSpriteData, u_long* pOt, s32 depth);
extern void func_8001F1D4(SpriteData* pSpriteData, u_long* pOt, s32 depth);
extern void SpriteApplyDirTransforms(SpriteData* pSpriteData, s32 index, SpriteAnimPackage* pAnimPackage);
extern void SpriteClearDirTransforms(SpriteData* pSpriteData);
extern void GfxQueueImageTransfer(u_long* pAddr, s32 x, s32 y, s32 width, s16 height);
extern SVEC2 g_SpriteVramSlotPair[];

// Rendering-related stuff

// The source rectangle of one animation frame on the animation texture, in
// pixels: the loop below fills x/y from the frame's descriptor entry and the
// palette upload fills the same fields with the clut's position and size.
typedef struct {
    /* 0x0 */ u16 x;
    /* 0x2 */ u16 y;
    /* 0x4 */ u16 w;
    /* 0x6 */ u16 h;
} SpriteFrameRect; // Size: 0x8


// Allocate directions array
void SpriteEnsureDirTransforms(SpriteData* pSpriteData) {
    if (pSpriteData->pBase->pDirTransforms == 0) {
        pSpriteData->pBase->pDirTransforms = HeapAlloc(sizeof(SpriteDirectionTransforms), 0);
        SpriteClearDirTransforms(pSpriteData);
    }
}

// 99.09% under gcc-2.7.2-cdk-psx -O2 -G8 (1452 bytes, 363 insns = retail's size and count).
// The unit is a cdk unit (see the other parks here); under 2.7.2-psx scores are meaningless.
// Residual, all register names: pFrameData and the entry/sprite flag byte are swapped
// (retail s0 / s1), and the g_SpriteVramSlotPair base is in $t0 (retail $v1). Retail also
// forms `texX + pSprite[1]` in $v0; here `texX +=` is what ranks texX above pSpriteData.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/rendering", func_8001D53C);
#else
// SpriteFrameData's flag word at 0x14, as the bitfields the original assigns.
typedef struct {
    u8 unk0[0x14];
    u32 direction : 3;
    u32 unk3 : 1;
    u32 unk4 : 1;
    u32 unk5 : 1;
} SpriteFrameFlagsView;

void func_8001D53C(SpriteData* pSpriteData, s32 index, SpriteAnimPackage* pAnimPackage) {
    SpriteFrameData* pFrameData;
    u8* pFrames;
    u16* pOffsets;
    u16 texY;
    u16 defaultMode;
    u32 color;
    u32 count;
    u8 unkFlag;
    SpriteData* pOwner;
    u8* pBlock;
    u8* pEntry;
    u8* pSprite;
    u16* pClutPair;
    SVEC2* pTexEntry;
    SVEC2* pSlots;
    u8 entryFlags;
    s32 spriteFlags;
    s32 scaled36;
    s32 dir;
    s32 clutBase;
    s32 texX;
    s16 tpageMode;
    s32 i;
    s16 rotZ;
    u16* pTable;

    pFrames = pAnimPackage->pFrames;
    pBlock = (u8*)((mem_addr)((u16*)pFrames)[index] + (mem_addr)pFrames);
    scaled36 = pBlock[3] * pSpriteData->scale;
    unkFlag = *pBlock & 0x80;
    count = *pBlock & 0x3F;
    pOffsets = (u16*)(pBlock + 4);
    pEntry = pBlock + (count * 2 + 4);
    pFrameData = pSpriteData->pBase->pCurRenderFramesData;
    pOwner = pSpriteData;
    pSpriteData->field_0x36 = scaled36 / 0x1000;
    pSpriteData->field_0x38 = pBlock[1] * pSpriteData->scale / 0x1000;
    texY = (u8)pAnimPackage->tex.y;
    defaultMode = ((SpriteBitsView*)pSpriteData)->unk3C_5;
    color = *(u32*)&pSpriteData->red;
    dir = 4;

    for (i = 0; i != count; i++, pEntry += 3) {
        pFrameData[i].deltaHeight = 0;
        pFrameData[i].deltaWidth = 0;
        ((SpriteFrameFlagsView*)&pFrameData[i])->unk5 = 0;
        while (1) {
            entryFlags = *pEntry;
            if (!(entryFlags & 0x80)) {
                break;
            }
            pEntry++;
            if (entryFlags & 0x40) {
                dir = entryFlags & 7;
                if (pSpriteData->pBase->pDirTransforms == 0) {
                    pSpriteData->pBase->pDirTransforms = HeapAlloc(sizeof(SpriteDirectionTransforms), 0);
                    SpriteClearDirTransforms(pSpriteData);
                }
                if (entryFlags & 0x20) {
                    (dir + pSpriteData->pBase->pDirTransforms->dirTransforms)->translationX = *pEntry++;
                    (dir + pSpriteData->pBase->pDirTransforms->dirTransforms)->translationY = *pEntry++;
                }
                if (entryFlags & 0x10) {
                    rotZ = *pEntry++ << 4;
                    (dir + pSpriteData->pBase->pDirTransforms->dirTransforms)->rotationZ = rotZ;
                } else {
                    (dir + pSpriteData->pBase->pDirTransforms->dirTransforms)->rotationZ = 0;
                }
            } else {
                if (entryFlags & 4) {
                    ((SpriteFrameFlagsView*)&pFrameData[i])->unk5 = 1;
                }
                if (entryFlags & 1) {
                    pFrameData[i].deltaWidth = *pEntry++;
                }
                if (entryFlags & 2) {
                    pFrameData[i].deltaHeight = *pEntry++;
                }
            }
        }

        pSprite = (u8*)(*pOffsets++ + (mem_addr)pFrames);
        spriteFlags = *pSprite;
        if (spriteFlags & 1) {
            ((SpriteFrameFlagsView*)&pFrameData[i])->unk3 = 1;
            texX = (pAnimPackage->tex.x & 0x3F) >> 1;
        } else {
            ((SpriteFrameFlagsView*)&pFrameData[i])->unk3 = 0;
            texX = (pAnimPackage->tex.x & 0x3F) >> 2;
        }

        tpageMode = (*pEntry >> 4) & 3;
        clutBase = *pEntry & 0xF;
        pFrameData[i].colorAndCode = color;
        if (tpageMode == 0) {
            tpageMode = defaultMode;
        }
        if (tpageMode != 0) {
            ((u8*)&pFrameData[i])[0x13] |= 2;
            tpageMode--;
        }

        if ((spriteFlags >> 4) & 1) {
            pSlots = g_SpriteVramSlotPair;
            pSprite++;
            spriteFlags |= *pSprite << 8;
            pTexEntry = (SVEC2*)((mem_addr)pSlots + ((spriteFlags << 1) & 0x1C));
            pFrameData[i].texPage = GetTPage(spriteFlags & 1, tpageMode, pTexEntry->x, pTexEntry->y);
            pFrameData[i].clutID = GetClut((spriteFlags >> 1) & 0xF0, ((spriteFlags >> 9) & 0xF) + 0x1CC);
        } else {
            if (((SpriteBitsView*)pOwner)->unkA8_0 == 1 &&
                (pTable = *(u16**)((u8*)pOwner->field_0x7C + 0x18)) != 0) {
                pClutPair = (u16*)(((spriteFlags << 1) & 0x1C) + (mem_addr)pTable);
                texY = pClutPair[1] & 0xFF;
                texX = (pClutPair[0] & 0x3F) >> 2;
                pFrameData[i].texPage = getTPage(spriteFlags & 1, tpageMode, pClutPair[0], (s16)pClutPair[1]);
            } else {
                pFrameData[i].texPage = getTPage(spriteFlags & 1, tpageMode,
                    pAnimPackage->tex.x + ((spriteFlags << 5) & 0x1C0), pAnimPackage->tex.y);
            }
            pFrameData[i].clutID = getClut(pAnimPackage->clut.x + clutBase * 16, pAnimPackage->clut.y);
        }

        ((SpriteFrameFlagsView*)&pFrameData[i])->direction = dir;
        texX += pSprite[1];
        pFrameData[i].texX = texX;
        pFrameData[i].texY = texY + pSprite[2];
        pFrameData[i].width = pSprite[3];
        pFrameData[i].height = pSprite[4];
        ((SpriteFrameFlagsView*)&pFrameData[i])->unk4 = *pEntry >> 6;

        if (unkFlag != 0) {
            pFrameData[i].tileX = pEntry[1] | ((s8)pEntry[2] << 8);
            pFrameData[i].tileY = pEntry[3] | ((s8)pEntry[4] << 8);
            pEntry += 2;
        } else {
            pFrameData[i].tileX = (s8)pEntry[1];
            pFrameData[i].tileY = (s8)pEntry[2];
        }
    }
    ((SpriteBitsView*)pSpriteData)->unk40_2 = i;
}
#endif

// Round 665: re-measured the stored body LIVE - 80.81% / 1652 bytes / 413 insns (retail 1632 / 408), reproducible.
//    Slot-kind census of retail's frame (0x78 = args 0x18 + vars 0x38 + saves 0x28;
//    the 0x10(sp) store is the 5th outgoing argument, so args is 0x18, not 0x10):
//    retail's 0x18 tex (4, &tex to SpriteNextVramSlot = addressable), 0x1C hole,
//    0x20 rect (8-aligned -> struct local, BIGGEST_ALIGNMENT), then SIX word slots
//    0x28 pFrames, 0x2C defaultMode, 0x30 color, 0x34 texX4, 0x38 texX8, 0x3C tex
//    that are 4 APART, and only 0x40 count and 0x48 unkFlag are 8 apart (spill
//    slots; 0x44 is the hole the u8 spill leaves). Per
//    j-slot-spacing-tells-decl-from-spill (measured on THIS unit's cc1) 4-apart =
//    an addressable/frame object, 8-apart = a reload spill, so retail's six are
//    memory OBJECTS and this body's six are spills (vars 88 against 56).
//    MEASURED THIS ROUND, new: volatile on the four scalars (defaultMode, color,
//    texX, texX4, texX8 - note 'volatile u8* pFrames' is pointer-to-volatile and
//    does NOT make the pointer volatile) takes vars 88 -> 80 / frame 0x90 at
//    78.30% / 1684 bytes / 421 insns, i.e. it buys 8 bytes and nothing else: the
//    six still land 8 apart, so on this body volatile is NOT the 4-apart switch
//    that round 539 found on the sibling func_8001D53C.
//    STRUCT-LOCAL PROBE DONE (round 686): a 6-word struct local (pFrames,
//    defaultMode, color, texX4, texX8, texX as u8-ptr/int/u32/s32/s32/s32) does land
//    retail's offsets - pFrames at 0x28, the rest 0x2C..0x3C, vars 88 -> 72, frame
//    0x98 -> 0x88 - but it scores WORSE: 77.09% / 1688 bytes / 422 insns (measured
//    twice, 77.03 with the struct declared first and 77.09 with it after tex/rect).
//    So the slot KIND was never the whole story: an aggregate field re-loads per
//    USE (`lw 0x28(sp)` before each pFrames use) where retail loads pFrames once
//    per BLOCK and keeps the rest in registers. Do not re-run this; the 4-apart
//    slots need a non-aggregate memory object, which is the open question below.
//    MEASURED ALONGSIDE, new and reusable: on THIS unit's cc1 the decl slots are
//    assigned in DECLARATION order (first declared = lowest address), so tex must
//    be declared before rect and both before any struct that should start at 0x28.
// Round 725: un-parked and re-measured LIVE - 80.81% / 1652 bytes / 413 insns (retail
//    1632 / 408), frame 0x98 vars 88, reproducible. NEW this round: the exact slot census
//    of OUR body, which sharpens the notes above (they said vars 88 = "8 x 4 bytes of
//    slot alignment and nothing else"; it is alignment PLUS one surplus word value).
//    ours: 0x28 pAnimPackage (sw a2 to 0x28(sp): a VARS spill, not the home slot),
//    0x30 pFrameData, 0x38 pFrames, 0x40 color, 0x48 count (stored sh, read lhu),
//    0x50, 0x58, 0x60, 0x68 unkFlag (sb, 8-aligned) = EIGHT word values 8 apart plus the byte.
//    retail: 0x28 pFrames, 0x2C defaultMode, 0x30 color, 0x34 texX4, 0x38 texX8,
//    0x3C tex, 0x40 count, 0x48 unkFlag = SEVEN word values 4 apart plus the byte.
//    So the 32-byte deficit is one surplus word value (pAnimPackage, which retail reads
//    from its o32 home slot 0x80 - see the round-384/537/705 home-slot entries) on top
//    of the 8-apart-vs-4-apart slot kind; deleting that value alone still leaves 8 bytes.
//    Both bodies agree exactly on tex 0x18 and rect 0x20, so nothing before 0x28 is in play.
//    Not re-run (already measured, above): the volatile probes, the six-word struct local,
//    the pp/address-taken probe, gcc 2.6.0 (vars 88, identical) and cdk (vars 64).
// Round 753: 87.97% / 1628 bytes / 407 insns (retail 1632 / 408), frame still 0x90 vars= 80
// against retail's 0x78 vars= 56. Three source-order wins this round, all from the sibling
// func_8001D53C's mult/mflo lever (its note above): (1) INDEX the frame walk
// (pFrameData[i].field, i++ at the loop end, no pFrameData++, and the 0x13 byte store as
// ((u8*)&pFrameData[i])[0x13]) 80.81 -> 81.74 / 405 insns; (2) animFrame u16 -> s32, which
// drops gcc's 'andi v1,s0,0xffff' before the slt (retail compares the raw word) 81.74 -> 83.85;
// (3) retail's mult/mflo gap is SOURCE ORDER: the flags/unkFlag/count/pDescriptor/pEntry block
// sits between the MULTIPLY of field_0x36 and its divide, so pBlock[3]*scale is hoisted into a
// local ('scaled', declared before texX) and the '/' is a separate statement after the flags
// block, with the field_0x38 division following 83.85 -> 84.32 -> 87.97, differing lines
// 385 -> 369. MEASURED this round and NOT the answer: removing the pCurPackage split now that
// the body is indexed gives retail's EXACT 408 insns / 1632 bytes but scores 80.95 (so the split
// still pays); '&pPalette[prod + 2]' instead of 'pPalette + prod + 2' scores 80.21.
// The residual is unchanged and is the FRAME: our seven scratch values are spill slots 8 apart
// (0x28..0x60) where retail's are declared objects 4 apart (0x28..0x40) with unkFlag spilled to
// 0x48, and pAnimPackage is a 0x28 vars spill here against retail's frame+8 home slot. Rounds
// 665/686/705/725/737 above list the measured dead ends (volatile, struct local, address-taken
// probe, by-value pass, cdk); the index form was the one combination they did not test.
// Round 765: re-measured LIVE before parking: 87.97% / 1628 bytes / 407 insns (retail 1632 /
//   408), frame 0x90 vars= 80. The old "Best attempt: 80.81%" line further up this file is STALE and
//   belongs to the pre-round-753 body; the round-753 wins are real and reproduce (do not chase 80.81).
//   FRAME QUESTION CLOSED this round with a 3-line probe, and the answer inverts the note above: the
//   frame, byte count and insn count all become retail EXACTLY (0x78 / 1632 / 408) when EIGHT values are
//   addressable-but-not-volatile - the seven scratch values (pFrames, defaultMode, color, texX4, texX8,
//   texX, count) AND the pAnimPackage parameter:
//       if (0) { (void)&pFrames; (void)&defaultMode; (void)&color; (void)&texX4;
//                (void)&texX8; (void)&texX; (void)&count; (void)&pAnimPackage; }
//   Measured in three steps, each from the round-753 indexed body:
//   - the seven alone: frame 0x80, vars 64 (retail 56 plus one 8-byte slot, pAnimPackage still a vars
//     spill), 82.00% / 1636 bytes / 409 insns. This reproduces retail 4-apart declared objects, so the
//     slot-KIND mechanism of rounds 725/737 is CONFIRMED and the struct-local/volatile probes are dead:
//     eight addressable scalars is the right shape.
//   - adding (void)&pAnimPackage: frame 0x78, vars 56, args 24, saved 40 - RETAIL'S FRAME - because an
//     addressable pointer parameter gets the o32 home slot at frame+8 with NO vars slot. This is the
//     piece round 705 missed: their pp local was an extra pseudo and cost exactly the slot that probe
//     was chasing. Result 80.41% / 1632 bytes / 408 insns / 128 differing lines, all code, no offsets.
//   - that body's dominant residual is named and is NOT the frame: retail re-reads the parameter from its
//     home slot in EVERY block, including the entry block, where retail does sw a2,128(sp) and then
//     immediately lw t1,128(sp); the probe body stores the home slot but keeps reading through $a2
//     (lw v0,0(a2), lw t0,12(a2), lhu v0,8(a2)). That is the whole 87.97 vs 80.41 gap on the fuzzy number
//     while the bytes agree, so the next lever is a spelling that loads the parameter per BLOCK from
//     memory but not per USE; the round-705 pp local also reloads per block but costs a vars slot, so
//     what is wanted is an address-taken parameter that gcc does not also cache in a register.
//   The 87.97 body is parked rather than the 80.41 probe because a dead if(0) is a measurement, not
//   source; reproduce the probe from the eight (void)& lines above, it is two minutes of work.
// Round 766: the address-taken parameter REALLY USED through its pointer is measured, and it is
//   NOT the answer. 'SpriteAnimPackage** ppPackage = &pAnimPackage;' with all four read sites
//   written '(*ppPackage)->field' (pFrames, pPalette, clut.x/.y in the palette block, the
//   func_8001D53C argument) plus the seven (void)& scalars gives retail's frame EXACTLY -
//   0x78 / vars 56 / args 24 / regs 10, 1632 bytes, 408 insns, i.e. retail's own numbers - at
//   79.83 percent, 354 differing lines. cc1 still keeps the incoming copy: it emits the home store
//   ('sw $6,128(sp)') but the entry block and the palette block read 'lw $2,0($6)' / 'lhu $2,8($6)'
//   through a2 instead of reloading the slot, so the per-block reload shape of retail is not
//   reachable this way either; only 'volatile' reloads from the slot and it reloads PER USE
//   (77.87, round 537). Dropping the pCurPackage split from that same body: 78.92 / 1660 bytes /
//   415 insns / vars 64, so the split still pays. Do not re-run the pp probe.
//   Consequence for the next agent: this park (1628 bytes, 407 insns) can never link whatever its
//   percentage, while the eight-addressable body is byte- and insn-EXACT (1632 / 408) and only
//   differs in which register the reads use. If the object shape matters more than the objdiff
//   number, that body is the one to build on (reproduce it from the eight (void)& lines above).
#ifndef NON_MATCHING
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/rendering", func_8001DAE8);
#else
void func_8001DAE8(SpriteData* pSpriteData, s32 animFrame, SpriteAnimPackage* pAnimPackage) {
    SpriteFrameData* pFrameData;
    u8* pFrames;
    u8* pBlock;
    u8* pSprite;
    u8* pEntry;
    u16* pPalette;
    u16* pDescriptor;
    SVEC2 tex;
    SpriteFrameRect rect;
    u32 flags;
    u32 count;
    u32 spriteFlags;
    u32 vramWidth;
    u16 defaultMode;
    u16 tpageMode;
    u16 texPage;
    u32 color;
    s32 clutBase;
    SpriteAnimPackage* pCurPackage;
    s32 scaled;
    s32 texX;
    s32 texX4;
    s32 texX8;
    s32 dir;
    s32 i;
    u8 entryFlags;
    u8 unkFlag;

    flags = pSpriteData->field_0x40;
    flags &= 0xFFFDFFFF;
    flags &= 0xFFF7FFFF;
    pSpriteData->field_0x40 = flags;
    pFrames = pAnimPackage->pFrames;
    pFrameData = pSpriteData->pBase->pCurRenderFramesData;
    if (animFrame < (*(u16*)pFrames & 0x1FF) + 1) {
        flags = *(u32*)((u8*)pSpriteData + 0x3C);
        if ((flags >> 30) & 1) {
            *(u32*)((u8*)pSpriteData + 0x3C) = flags & 0xBFFFFFFF;
            pPalette = pAnimPackage->pPalette;
            if (*(u16*)pPalette != 0) {
                rect.x = pAnimPackage->clut.x;
                rect.y = pAnimPackage->clut.y;
                rect.h = 1;
                rect.w = *pPalette << 4;
                GfxQueueImageTransfer((u_long*)(pPalette + (*pPalette * (*(u16*)((u8*)pSpriteData + 0x3E) & 0xF0)) + 2),
                                      pAnimPackage->clut.x, pAnimPackage->clut.y, (s16)(*pPalette << 4), 1);
            }
        }
        if (*(u16*)pFrames & 0x8000) {
            func_8001D53C(pSpriteData, animFrame, pAnimPackage);
            return;
        }
        pBlock = (u8*)((mem_addr)((u16*)pFrames)[animFrame] + (mem_addr)pFrames);
    tex = ((SpriteAnimPackage*)pSpriteData->pVramData)->tex;
        if (((pSpriteData->field_0x40 >> 13) & 0xF) == 0xE) {
            SpriteNextVramSlot(&tex, pBlock[4]);
        }
        scaled = pBlock[3] * pSpriteData->scale;
        flags = *pBlock;
        unkFlag = flags & 0x80;
        count = flags & 0x3F;
        pDescriptor = (u16*)(pBlock + 6);
        pEntry = pBlock + count * 4 + 6;
        pSpriteData->field_0x36 = scaled / 0x1000;
        pSpriteData->field_0x38 = pBlock[1] * pSpriteData->scale / 0x1000;
        defaultMode = *(u8*)((u8*)pSpriteData + 0x3C) >> 5;
        texX4 = (tex.x & 0x3F) << 2;
        texX8 = (tex.x & 0x3F) << 1;
        texX = tex.y;
        color = *(u32*)&pSpriteData->red;
        dir = 4;
        i = 0;
        if (count != 0) {
            do {
                pFrameData[i].deltaHeight = 0;
                pFrameData[i].deltaWidth = 0;
                pFrameData[i].flags &= ~0x20;
                while (1) {
                    entryFlags = *pEntry;
                    if (!(entryFlags & 0x80)) {
                        break;
                    }
                    pEntry++;
                    if (entryFlags & 0x40) {
                        if (pSpriteData->pBase->pDirTransforms == 0) {
                            pSpriteData->pBase->pDirTransforms = HeapAlloc(sizeof(SpriteDirectionTransforms), 0);
                            SpriteClearDirTransforms(pSpriteData);
                        }
                        dir = entryFlags & 7;
                        if (entryFlags & 0x20) {
                            (dir + pSpriteData->pBase->pDirTransforms->dirTransforms)->translationX = *pEntry++;
                            (dir + pSpriteData->pBase->pDirTransforms->dirTransforms)->translationY = *pEntry++;
                        }
                        if (entryFlags & 0x10) {
                            (dir + pSpriteData->pBase->pDirTransforms->dirTransforms)->rotationZ = *pEntry++ << 4;
                        } else {
                            (dir + pSpriteData->pBase->pDirTransforms->dirTransforms)->rotationZ = 0;
                        }
                    } else {
                        if (entryFlags & 4) {
                            pFrameData[i].flags |= 0x20;
                        }
                        if (entryFlags & 1) {
                            pFrameData[i].deltaWidth = *pEntry++;
                        }
                        if (entryFlags & 2) {
                            pFrameData[i].deltaHeight = *pEntry++;
                        }
                    }
                }

                pCurPackage = pAnimPackage;
                pSprite = (u8*)(pFrames + pDescriptor[0] * 4);
                rect.x = pDescriptor[1] & 0x1F;
                rect.y = (pDescriptor[1] >> 5) & 0x3F;
                pDescriptor += 2;
                spriteFlags = *(u16*)(pSprite + 2);
                if (spriteFlags & 1) {
                    pFrameData[i].flags |= 8;
                    vramWidth = *pSprite >> 1;
                    texX = texX8 + (rect.x * 2);
                } else {
                    pFrameData[i].flags &= ~8;
                    vramWidth = *pSprite >> 2;
                    texX = texX4 + (rect.x * 4);
                }
                pFrameData[i].texX = texX;
                pFrameData[i].flags = (pFrameData[i].flags & ~7) | dir;
                pFrameData[i].texY = rect.y + texX;
                pFrameData[i].width = *pSprite;
                pFrameData[i].height = pSprite[1];
                pFrameData[i].flags = (pFrameData[i].flags & ~0x10) | ((*pEntry >> 2) & 0x10);
                tpageMode = (*pEntry >> 4) & 3;
                clutBase = *pEntry & 0xF;
                pFrameData[i].colorAndCode = color;
                if (tpageMode == 0) {
                    tpageMode = defaultMode;
                }
                if (tpageMode != 0) {
                    ((u8*)&pFrameData[i])[0x13] |= 2;
                    tpageMode--;
                }
                texPage = ((spriteFlags & 1) << 7) | ((tpageMode & 3) << 5);
                texPage |= (tex.y & 0x100) >> 4;
                texPage |= (tex.x & 0x3FF) >> 6;
                texPage |= (tex.y & 0x200) << 2;
                pFrameData[i].texPage = texPage;
                pFrameData[i].clutID = GetClut(pCurPackage->clut.x + clutBase * 16, pCurPackage->clut.y);
                GfxQueueImageTransfer((u_long*)(pSprite + 4), (s16)(tex.x + rect.x), (s16)(tex.y + rect.y),
                                      vramWidth, pSprite[1]);
                if (unkFlag != 0) {
                    pFrameData[i].tileX = pEntry[1] | ((s8)pEntry[2] << 8);
                    pFrameData[i].tileY = pEntry[3] | ((s8)pEntry[4] << 8);
                    pEntry += 2;
                } else {
                    pFrameData[i].tileX = (s8)pEntry[1];
                    pFrameData[i].tileY = (s8)pEntry[2];
                }
                i++;
                pEntry += 3;
            } while (i != count);
        }
        pSpriteData->field_0x40 = (pSpriteData->field_0x40 & ~0xFC) | ((i & 0x3F) << 2);
        GfxQueueImageTransfer(0, tex.x, tex.y, pBlock[4], pBlock[5]);
    }
}
#endif

/* Best attempt: 80.81% (1652 bytes, the original is 1632). NOT a register-order
   park and not a permuter job about statement order: the residual is the FRAME.
   Retail is 0x78 with vars= 56; this body is 0x98 with vars= 88, so every
   sp-relative operand differs and objdiff cannot climb. Facts confirmed against
   the .s (all of them are needed, do not "clean" them up):
   - retail spills pAnimPackage to its own home slot (sw a2,0x80(sp)) and reloads
     it 4 times, and keeps pBlock in $fp. This body keeps pAnimPackage in $s7 and
     spills pBlock, which is the whole cascade. An extra `pCurPackage =
     pAnimPackage;` inside the loop (kept below) is what moved this body 76.6 ->
     80.5 by splitting that pseudo; the remaining two spills it needs are pBlock
     and a rematerialised copy of pFrameData.
   - retail local slots, in order: 0x18 tex, 0x20 rect (8 bytes), 0x28 pFrames,
     0x2C defaultMode, 0x30 color, 0x34 (tex.x&0x3F)<<2, 0x38 (tex.x&0x3F)<<1,
     0x3C (u8)tex.y, 0x40 count, 0x48 unkFlag. Those three precomputed atlas
     values are SOURCE locals (they are computed before the beqz on count, in the
     preheader block, so they are not loop.c hoists) and they must land on exactly
     those slots, which is the part this body still misses (it puts them at
     0x58/0x60/0x68).
   - the texX arms need the MIXED spelling kept below:
     `texX8 + (rect.x * 2)` / `texX4 + (rect.x * 4)`. Both-shift
     (`(a<<1)+(b<<1)`) and both-multiply spellings make gcc reassociate to
     `(a+b)<<n` and the precomputed value disappears (measured, probe-verified).
   - pSpriteData->field_0x40 is cleared with TWO ands on one load (0xFFFDFFFF
     then 0xFFF7FFFF): two statements on the lvalue give two loads and two
     stores, one expression folds to 0xFFF5FFFF. A `flags` local spelled as
     three statements is what produces retail exactly.
   - the rect at 0x20 is UNSIGNED (u16 fields): the stores are lhu/sh and the
     reloads are lhu with no sign extension, so RECT (short) is wrong there; it
     is also filled by the palette upload and per-frame by the descriptor.
   - the palette upload block really does leave dead stores: rect.x/rect.y/
     rect.w/rect.h are written from pAnimPackage->clut and *pPalette << 4 and
     then the call passes freshly loaded expressions, not the struct fields.
   - *pPalette must be read through a u16 pointer (lhu) and the upload address
     built as `pPalette + (*pPalette * (u16 at 0x3E & 0xF0)) + 2` in u16 units;
     that reproduces `sll 20 / sra 16` on the width argument.
   Two permuter runs on the body below (base 9854 -> 7546 -> 7110, i.e.
   76.6 -> 80.8) produced the pCurPackage split and the texX reuse for tex.y,
   both applied. A third run found only `count = flags;`, which drops the 0x3F
   mask - wrong code, rejected.
   Round 384 (frame root-caused further; all of this is measured, and the three
   spellings above were re-verified):
   - retail's `sw $a2,0x80(sp)` is the o32 register-argument HOME SLOT, not a
     spill: the home area starts at the callee's frame_size, so a0 is frame+0,
     a1 +4, a2 +8. Retail's frame is 0x78, and 0x78+8 = 0x80, i.e. pAnimPackage
     is a MEMORY parameter in its home slot, reloaded (not spilled) at each of
     its four uses. Same mechanism as the matched battle/main/misc30
     BattleCreateAnimTask (frame 0x58, `sw $a0,0x58(sp)`, `lw $a1,0x58(sp)`) - so
     a plain pointer parameter CAN live in the home slot; what is unmeasured is
     what makes cc1 2.7.2 choose it there instead of in a vars slot. Passing the
     package BY VALUE reproduces the store and the reloads exactly
     (`sw $a2,152(sp)` = frame+8, then `lw $t1,152(sp)` + deref, and vars drops
     88 -> 80), BUT a 0x14-byte struct is passed as two registers plus stack, so
     cc1 also emits `sw $a3,156(sp)` and reads struct bytes 8..0x14 out of the
     caller's stack - bytes SpriteAnimFrameListFlush never passes (it loads only
     a2). So by value is WRONG CODE here and measures 79.58%, not an answer.
   - the remaining 32 bytes are slot ALIGNMENT, not slot count: this body's vars
     slots are 0x28,0x30,0x38,...,0x68 - every spill slot 8-byte aligned, 8
     apart - while retail's are 0x28,0x2C,0x30,0x34,... 4 apart. Retail's ONLY
     8-aligned slot is unkFlag (visible as the 0x44 hole before its 0x48 slot),
     which is gcc's BLKmode slot rule (align = BIGGEST_ALIGNMENT = 8). So retail's
     other ten values sit in mode-sized (4-aligned) slots and ours all sit in
     BLKmode/reload spills. Count the frame with `.frame` in the cc1 output (or
     `grep vars=` in build/src/<unit>.c.s) after every change; the .i.lreg /
     .i.greg dumps next to the input are produced by cc1 -dl -dg and list each
     pseudo's refs, live length and "crosses N calls".
   - retail has NO pCurPackage local: the GetClut call reloads the home slot a
     fourth time (`lw $t1,0x80(sp)`, `lh $v0,8($t1)`, `lh $a1,0xA($t1)`). Writing
     that faithfully (drop the local, `GetClut(pAnimPackage->clut.x + ...)` in
     place) measures WORSE - 77.19% / 1672 bytes - because it re-merges the
     pseudo, so the split below is load-bearing despite being un-retail-like.
   - not a preset: gcc 2.6.0 gives the identical vars= 88, and gcc 2.7.2-cdk
     gives vars= 64 (frame 0x80) - closer but still not 56, and the unit cannot
     switch anyway.
   Round 537: un-parked and re-measured LIVE: 80.81% / 1652 bytes / 413 insns
   against retail's 1632 / 408, so the number above is reproducible. The body as
   stored did not actually compile (it read an undeclared `pPackage`); the cast
   below is the fix: retail loads 0x24(s3) once and block-copies bytes 4..7 with
   lwl/lwr, so the source has no pPackage local at all. Measured this round on the
   home-slot question: `SpriteAnimPackage* volatile pAnimPackage` DOES reproduce
   retail's `sw $a2,0x80(sp)` (frame+8) and the `lw $t1,0x80(sp)` reloads, but it
   scores 77.87% / 1684 bytes / 421 insns (frame 0x90, not 0x78) because volatile
   reloads PER USE and retail's clut arm reads clut.x/.y four times off ONE load
   (0x8/0xA off one $t1), i.e. retail reloads PER BLOCK. Per-block reload of a
   parameter is TREE_ADDRESSABLE (its address is taken in the original), not
   volatile, and nothing in the visible body takes it - so the open question is
   narrowed to: which construct in this source takes &pAnimPackage.
   Round 634: re-measured the stored body LIVE - 80.81% / 1652 bytes / 413 insns
   (reproducible). Fresh observation on the frame: this body's eight scratch
   slots are at 0x28,0x30,...,0x60, i.e. 8 BYTES apart while retail's are
   0x28,0x2C,...,0x40, 4 apart, and tex/rect land on retail's exact 0x18/0x20 in
   BOTH - so the 32-byte delta is purely the alignment of those eight values (8 =
   BIGGEST_ALIGNMENT, i.e. reload spill slots; 4 = a mode-aligned stack variable),
   which is why no statement/declaration reshuffle can move this number. Measured
   this round, new: declaring all eight `volatile` in retail's slot order gives
   vars= 72 (frame 0x88) at 76.62% / 1692 bytes - volatile DOES buy 4-aligned
   slots, but it also reloads per USE (retail reloads pFrames and defaultMode once
   per BLOCK, and reads clut.x/.y off ONE home-slot load) and still leaves vars
   72, not 56. So the eight are addressable-but-not-volatile in retail's source.
   Round 705 (measured; probe reverted): the frame arithmetic is now EXACT on both
   sides. This unit's cc1 .frame prints vars + saved + args, and args= 24 is the
   outgoing area of the 5-arg GfxQueueImageTransfer call: retail 0x78 = vars 56 +
   saved regs 40 + args 24, this body 0x98 = vars 88 + 40 + 24. So the entire
   32-byte delta is vars, i.e. 8 x 4 bytes of slot alignment and nothing else.
   The home-slot mechanism is ANSWERED: an ADDRESS-TAKEN pointer parameter on this
   cc1 is stored into the o32 REG_PARM_STACK_SPACE slot in the CALLER's argument
   area at frame+8. Probed by adding a local `SpriteAnimPackage** pp` initialised
   with the parameter's address and reading the parameter once through it: cc1
   then emits retail's `sw $6,160(sp)` (frame 0x98 + 8) with per-use `lw` reloads,
   which is retail's shape exactly. It scores 77.43% / 1668 bytes / 417 insns
   because the pp local itself costs a vars slot and the loads come per USE where
   retail's come per BLOCK, and vars stays 88. So volatile was the wrong
   explanation and address-take is the right one, but no honest construct in this
   body takes the address of the eight scalars. Do not re-run the volatile or the
   pp probe; the open question is now only "what makes eight scalars addressable
   AND 4-aligned", which is a globals.c/function.c slot-kind question, not a
   spelling one.
   Round 737: that slot-kind question is now ANSWERED, and it is neither a
   spelling nor a preset matter - it is which ALLOCATION PATH a value takes.
   Probes with this unit's real cc1 (cc1_probe.sh, seven word values per case):
   reload SPILL slots round their size up to BIGGEST_ALIGNMENT, so they sit 8
   apart; DECLARED memory objects - `volatile int`, seven address-taken `int`s,
   and the seven fields of a local struct alike - all pack CONTIGUOUSLY 4 apart
   (vars= 32 for seven words, 0x10,0x14,...,0x28). Retail's own census proves
   which it used: its seven values are 0x28..0x40 contiguous 4 apart, i.e.
   declared objects, while its unkFlag BYTE is at 0x48 - the next 8-aligned
   address after the 0x44 end - which is exactly where a SPILLED byte lands.
   Three bodies measured this round to close the question (all from the body
   below, all now known to be dead ends):
   - the seven `volatile`, unkFlag left plain so it still spills to 0x48: the
     seven DO land on retail's exact 0x28,0x2C,0x30,0x34,0x38,0x3C,0x40 and vars
     drops 88 -> 72, but volatile reloads per USE: 74.67% / 1708 bytes / 427
     insns, worse than the spill body.
   - the same seven ADDRESS-TAKEN but not volatile (`(void)&x` in a dead
     `if (0)`; a measuring probe, not shippable C): same slots, CSE per block
     like retail, still only 75.69% / 1676 bytes / 419 insns.
   - that body plus the PARAMETER address-taken too (so pAnimPackage gets
     retail's 0x80 home slot) and with the pCurPackage split removed: the frame
     finally reads vars= 64 / args= 24 / regs= 10 (0x80; retail 0x78) with every
     slot on retail's exact offset, and it scores 74.32% / 1676 bytes / 419
     insns. So the frame IS reproducible, and it costs ~11 instructions the
     spill body does not have (419 vs this body's 413 vs retail's 408). The
     spill body wins on instruction count, which is why 80.81 stays the best.
     A body that is both 4-apart and 408 insns has not been found; it would need
     retail's exact CSE/allocator choices, not another spelling. Do not re-run
     any of the three.
*/


extern MATRIX g_GfxBaseMatrix;
extern u8 g_IsBattle;
extern u8 g_GfxSpritesUseBaseMatrix;

// MATCHES (100%) with this body under gcc-2.7.2-cdk-psx -O2 -G8; needs this unit on the
// cdk compiler in gears.toml. Under 2.7.2-psx it cannot: the old 91% residual was the compiler.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/rendering", func_8001E148);
#else
void func_8001E148(SpriteData* pSpriteData) {
    SVECTOR position;
    VECTOR vec;
    MATRIX* pMatrix;
    s32 xOffset;
    s32 yOffset;

    if ((g_IsBattle != 0) || (g_GfxSpritesUseBaseMatrix != 0)) {
        SpriteUpdateTransformMatrix(pSpriteData);
    }

    yOffset = (s8)pSpriteData->pBase->offsetY;
    yOffset <<= ((SpriteBitsView*)pSpriteData)->unk40_8;
    xOffset = (s8)pSpriteData->pBase->offsetX;
    xOffset <<= ((SpriteBitsView*)pSpriteData)->unk40_8;

    if (((SpriteBitsView*)pSpriteData)->unkAC_2) {
        xOffset = -xOffset;
    }

    yOffset = yOffset * pSpriteData->scale / 0x1000;
    xOffset = xOffset * pSpriteData->scale / 0x1000;

    position.vx = pSpriteData->position.x >> 0x10;
    position.vy = pSpriteData->position.y >> 0x10;
    position.vz = pSpriteData->position.z >> 0x10;
    ApplyMatrix(&g_GfxBaseMatrix, &position, &vec);
    pMatrix = &pSpriteData->pBase->transformMatrix;
    pMatrix->t[0] = g_GfxBaseMatrix.t[0] + vec.vx + xOffset;
    pMatrix->t[1] = g_GfxBaseMatrix.t[1] + vec.vy + yOffset;
    pMatrix->t[2] = g_GfxBaseMatrix.t[2] + vec.vz;
    SetRotMatrix(pMatrix);
    SetTransMatrix(pMatrix);
}
#endif

void SpriteDrawFrame(SpriteData* pSpriteData, void* pArg) {
    func_8001E148(pSpriteData);
    func_8001E3D8(pSpriteData, pArg);

    if ((pSpriteData->field_0x3C_0 >> 2) & 1) {
        func_8001E9BC(pSpriteData, pArg);
    }
}

void SpriteDrawFrameKeepTop(SpriteData* pSpriteData, void* pArg1, void* pArg2) {
    func_8001E148(pSpriteData);
    func_8001EE88(pSpriteData, pArg1, pArg2);

    if ((pSpriteData->field_0x3C_0 >> 2) & 1) {
        func_8001E9BC(pSpriteData, pArg1);
    }
}

void SpriteDrawFrameKeepBottom(SpriteData* pSpriteData, void* pArg1, void* pArg2) {
    func_8001E148(pSpriteData);
    func_8001F1D4(pSpriteData, pArg1, pArg2);

    if ((pSpriteData->field_0x3C_0 >> 2) & 1) {
        func_8001E9BC(pSpriteData, pArg1);
    }
}


// GraphicsDrawPauseLetters and func_8001FB30 were built by a cdk-compiler TU;
// they live in system/rendering_pause_text.c, which carries that preset.
