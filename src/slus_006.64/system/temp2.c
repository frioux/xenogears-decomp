#include "common.h"
#include "system/menu.h"
#include "system/animation.h"
#include "psyq/inline_c.h"

typedef void (*SpriteScriptCallback)(SpriteData* pSpriteData);

// SpriteData's 0x3C flag word: the shared header only splits bits 20-31 into
// fields, so the two-bit mode and the flip bit this interpreter maintains sit
// inside its 20-bit field_0x3C_0 (the same view system/temp1.c declares).
typedef union {
    /* 0x0 */ u32 flags;
    struct {
        /* 0x0 */ u32 mode: 2;
        /* 0x2 */ u32 unk2: 1;
        /* 0x3 */ u32 flipX: 1;
        /* 0x4 */ u32 flipY: 1;
        /* 0x5 */ u32 unk5: 27;
    } fields;
} SpriteStateFlags;

typedef struct {
    /* 0x00 */ u8 unk0[0x3C];
    /* 0x3C */ SpriteStateFlags flags_0x3C;
} SpriteStateFlagsView;

#define g_SpriteStateFlags(pSpriteData) (((SpriteStateFlagsView*)(pSpriteData))->flags_0x3C)

// flags_0xA8 packs the frame counter (bits 11..16) and the script index (bits
// 22..27); both are read and written whole, so they live in masks.
#define ANIM_SCRIPT_FRAME_COUNTER_MASK 0xFFFE07FF
#define ANIM_SCRIPT_FRAME_COUNTER_SHIFT 11
#define ANIM_SCRIPT_SCRIPT_INDEX_MASK 0xF03FFFFF
#define ANIM_SCRIPT_SCRIPT_INDEX_SHIFT 22
#define ANIM_SCRIPT_COUNTER_MASK 0x3F
#define ANIM_SCRIPT_COUNTER(word, shift) (((u32)(word) >> (shift)) & ANIM_SCRIPT_COUNTER_MASK)
// Bits 28-29 of flags_0xA8 are the slot mode; 0x10000000 arms it.
#define ANIM_SCRIPT_MODE_MASK 0xCFFFFFFF
#define ANIM_SCRIPT_MODE_SET 0x10000000
// The 12-bit speed field of flags_0xAC, the 8-bit divisor a frame count is
// scaled by, and the animation id byte beside it.
#define ANIM_SCRIPT_SPEED_SHIFT 7
#define ANIM_SCRIPT_SPEED_MASK 0xFFF
#define ANIM_SCRIPT_SPEED_SCALE 256
#define ANIM_SCRIPT_ANIM_ID_DEFAULT 0x3F
#define ANIM_SCRIPT_FLIP_BIT 8
// The 0xBE frame/offset word: bits 11-14 hold a frame count minus one, bits 0-8 a
// frame offset, bit 6 the flip the frame carries and bit 10 whether to set it.
#define ANIM_SCRIPT_FRAME_COUNT_SHIFT 11
#define ANIM_SCRIPT_FRAME_COUNT_MASK 0xF
#define ANIM_SCRIPT_FRAME_OFFSET_MASK 0x1FF
#define ANIM_SCRIPT_FRAME_FLIP_SHIFT 6
#define ANIM_SCRIPT_FRAME_SET_FLIP_SHIFT 10
// The jump displacement is the 16-bit word the opcode carries, signed from its
// second byte; 0xFA builds the same word from its third byte.
#define SCRIPT_JUMP_AT(p) ((s32)((s16)((p)[1] << 8) | (p)[0]))
#define SCRIPT_JUMP_SHORT_AT(p) (((s16)((p)[2] << 8)) | (p)[1])

extern u8 g_IsBattle;
extern u8 g_AnimScriptCommandLengths[];  // per-opcode instruction length, indexed by the opcode byte
extern s32 g_WorkListCurTimer;
extern void func_800C11CC(SpriteData* pSpriteData);
extern void SpriteAnimFrameListSetFrame(SpriteData* pSpriteData, s32 frame);
extern void SpriteSetFrameFromAnimIndex(SpriteData* pSpriteData);
extern void SpritePlayAnimation(SpriteData* pSpriteData, s32 animId);
extern void func_8001FBE4(SpriteData* pSpriteData, s32 code, u8* pArgs);
extern void* AnimScriptResolveVariablePointer(SpriteData* pSpriteData, u8* pIndex);
extern void AnimScriptStackPushU24(SpriteData* pSpriteData, s32 value);
extern s32 AnimScriptStackPopU24(SpriteData* pSpriteData);
extern s32 AnimScriptStackPopU8(SpriteData* pSpriteData);
extern void AnimScriptStackPushU8(SpriteData* pSpriteData, u8 value);

// Sprite-script interpreter: a goto dispatch loop over the opcode byte, one arm per
// opcode. Ported from the func_800C11CC park in src/battle/main/misc35.c (the battle
// twin of this interpreter, same arm order) with the field SpriteData spelling of
// src/slus_006.64/system/temp1.c / animation_scripts.c. Retail's exact 403 insns.
// Three spellings that are load-bearing: the dispatch must be a goto loop (a switch in
// a while/for makes loop.c hoist li 1 and &g_AnimScriptCommandLengths into the
// preheader); 0x81's anim-id == ANIM_SCRIPT_ANIM_ID_DEFAULT path gotos onto 0x80's
// body instead of copying it; and 0xBE's 0x3C flag word is written twice - once by the
// fields.flipX bitfield store, once by the flipY branch - which is what makes cc1 keep
// the intermediate store, and writing beOffset before the frame divide is what puts
// its andi in the bgez delay slot.
void SpriteAnimScriptRun(SpriteData* pSpriteData) {
    u8* pArgs;
    u8 code;
    s32 frames;
    s32 stepY;

    if (g_IsBattle) {
        func_800C11CC(pSpriteData);
        return;
    }
dispatch:
    if (pSpriteData->animScriptWaitTimer != 0) {
        return;
    }
    {
        code = *(u8*)pSpriteData->pSpriteBytecode;
        pArgs = (u8*)pSpriteData->pSpriteBytecode + 1;
        if (code < 0x80) {
            u32 headFlags;
            u32 headMask;
            s32 headCount;

            pSpriteData->pSpriteBytecode = pArgs;
            if (code < 0x10) {
                SpriteAnimFrameListSetFrame(pSpriteData, (u16)pSpriteData->curSpriteFrame + 1);
                frames = (code & 0xF) + 1;
            } else if (code < 0x20) {
                pSpriteData->flags_0xA8 =
                    (pSpriteData->flags_0xA8 & ANIM_SCRIPT_FRAME_COUNTER_MASK) |
                    (((ANIM_SCRIPT_COUNTER(pSpriteData->flags_0xA8, ANIM_SCRIPT_FRAME_COUNTER_SHIFT) + 1) &
                      ANIM_SCRIPT_COUNTER_MASK)
                     << ANIM_SCRIPT_FRAME_COUNTER_SHIFT);
                SpriteSetFrameFromAnimIndex(pSpriteData);
                frames = (code & 0xF) + 1;
            } else if (code < 0x30) {
                SpriteAnimFrameListSetFrame(pSpriteData, (u16)pSpriteData->curSpriteFrame - 1);
                frames = (code & 0xF) + 1;
            }
            if (code < 0x40) {
                frames = (code & 0xF) + 1;
            }
            frames = frames * (s32)(((u32)pSpriteData->flags_0xAC.flags >> ANIM_SCRIPT_SPEED_SHIFT) & ANIM_SCRIPT_SPEED_MASK) /
                     ANIM_SCRIPT_SPEED_SCALE;
            if (frames == 0) {
                frames = 1;
            }
            headFlags = pSpriteData->flags_0xA8;
            headMask = headFlags & ANIM_SCRIPT_SCRIPT_INDEX_MASK;
            headCount = (ANIM_SCRIPT_COUNTER(headFlags, ANIM_SCRIPT_SCRIPT_INDEX_SHIFT) + 1) & ANIM_SCRIPT_COUNTER_MASK;
            headMask |= headCount << ANIM_SCRIPT_SCRIPT_INDEX_SHIFT;
            pSpriteData->animScriptWaitTimer += frames;
            pSpriteData->flags_0xA8 = headMask;
            if (headCount == 0) {
                pSpriteData->flags_0xA8 =
                    (headMask & ANIM_SCRIPT_SCRIPT_INDEX_MASK) |
                    (((ANIM_SCRIPT_COUNTER(headMask, ANIM_SCRIPT_SCRIPT_INDEX_SHIFT) - 1) & ANIM_SCRIPT_COUNTER_MASK)
                     << ANIM_SCRIPT_SCRIPT_INDEX_SHIFT);
            }
            return;
        }
        switch (code) {
        case 0xBE: {
            s32 count;
            s32 beFrames;
            s32 beOffset;
            u32 flags;

            count = pArgs[0] | ((s8)pArgs[1] << 8);
            beFrames = ((count >> ANIM_SCRIPT_FRAME_COUNT_SHIFT) & ANIM_SCRIPT_FRAME_COUNT_MASK) + 1;
            beOffset = count & ANIM_SCRIPT_FRAME_OFFSET_MASK;
            beFrames = beFrames *
                       (s32)(((u32)pSpriteData->flags_0xAC.flags >> ANIM_SCRIPT_SPEED_SHIFT) & ANIM_SCRIPT_SPEED_MASK) /
                       ANIM_SCRIPT_SPEED_SCALE;
            if (beFrames == 0) {
                beFrames = 1;
            }
            if (g_SpriteStateFlags(pSpriteData).fields.mode != 1) {
                pSpriteData->curSpriteFrame = beOffset;
                pSpriteData->animScriptWaitTimer += beFrames;
                pSpriteData->pSpriteBytecode = (u8*)pSpriteData->pSpriteBytecode + 3;
                return;
            } else {
                if (count < 0) {
                    if (beOffset != 0) {
                        beOffset = *(u8*)(beOffset + pSpriteData->field_0x60 - 1);
                    }
                }
                flags = pSpriteData->flags_0xAC.flags;
                flags &= ~ANIM_SCRIPT_FLIP_BIT;
                flags |= (count >> ANIM_SCRIPT_FRAME_FLIP_SHIFT) & ANIM_SCRIPT_FLIP_BIT;
                pSpriteData->flags_0xAC.flags = flags;
                g_SpriteStateFlags(pSpriteData).fields.flipX = ((flags >> 3) & 1) ^ ((flags >> 2) & 1);
                if ((count >> ANIM_SCRIPT_FRAME_SET_FLIP_SHIFT) & 1) {
                    g_SpriteStateFlags(pSpriteData).fields.flipY = 1;
                } else {
                    g_SpriteStateFlags(pSpriteData).fields.flipY = 0;
                }
                SpriteAnimFrameListSetFrame(pSpriteData, beOffset);
            }
            pSpriteData->animScriptWaitTimer += beFrames;
            pSpriteData->pSpriteBytecode = (u8*)pSpriteData->pSpriteBytecode + 3;
            return;
        }
        case 0x8E:
            pSpriteData->pSpriteBytecode = NULL;
            return;
        case 0xE2: {
            s32 jumpOffset;

            jumpOffset = pArgs[0] + (s16)(pArgs[1] << 8);
            AnimScriptStackPushU24(pSpriteData, (s32)pSpriteData->pSpriteBytecode + 3);
            pSpriteData->pSpriteBytecode = (u8*)pSpriteData->pSpriteBytecode + (s16)jumpOffset;
            goto dispatch;
        }
        case 0x85:
            pSpriteData->pSpriteBytecode =
                (void*)(((u32)pSpriteData->pSpriteBytecode & 0xFF000000) | AnimScriptStackPopU24(pSpriteData));
            goto dispatch;
        case 0xFA:
            if (*(u8*)AnimScriptResolveVariablePointer(pSpriteData, pArgs) != 0) {
                pSpriteData->pSpriteBytecode = (u8*)pSpriteData->pSpriteBytecode + SCRIPT_JUMP_SHORT_AT(pArgs);
                goto dispatch;
            }
            break;
        case 0xD4:
            pSpriteData->pSpriteBytecode = (u8*)pSpriteData->pSpriteBytecode + SCRIPT_JUMP_AT(pArgs);
            if (pSpriteData->field_0x68 != NULL) {
                ((SpriteScriptCallback)pSpriteData->field_0x68)(pSpriteData);
            }
            goto dispatch;
        case 0x86:
            if (pSpriteData->step.y < 0) {
                pSpriteData->animScriptWaitTimer = 1;
                return;
            }
            break;
        case 0x87:
            if ((s16)(pSpriteData->position.y >> 16) < pSpriteData->groundY) {
                pSpriteData->animScriptWaitTimer = 1;
                return;
            }
            break;
        case 0x80:
        animScriptDefaultMode:
            pSpriteData->flags_0xA8 &= ANIM_SCRIPT_MODE_MASK;
            if (pSpriteData->field_0x68 != NULL) {
                ((SpriteScriptCallback)pSpriteData->field_0x68)(pSpriteData);
                return;
            }
            if ((s8)pSpriteData->flags_0xB0.bytes[0] >= 0) {
                SpritePlayAnimation(pSpriteData, (s8)pSpriteData->flags_0xB0.bytes[0]);
            }
            pSpriteData->flags_0xA8 &= ANIM_SCRIPT_MODE_MASK;
            return;
        case 0x98: {
            SpriteData* pLinked;

            pLinked = pSpriteData->field_0x70;
            if (pLinked == NULL) {
                break;
            }
            pSpriteData->animScriptWaitTimer = 1;
            if ((s8)pLinked->flags_0xAC.bytes[3] != (s8)pSpriteData->field_0x8D) {
                break;
            }
            if ((((u32)pLinked->flags_0xA8 >> 28) & 3) == 2) {
                return;
            }
            break;
        }
        case 0x82:
            if (pSpriteData->field_0x68 != NULL) {
                ((SpriteScriptCallback)pSpriteData->field_0x68)(pSpriteData);
            }
            stepY = pSpriteData->step.y;
            SpritePlayAnimation(pSpriteData, (s8)pSpriteData->flags_0xAC.bytes[3]);
            pSpriteData->step.y = stepY;
            pSpriteData->animScriptWaitTimer = 0;
            SpriteAnimScriptRun(pSpriteData);
            return;
        case 0x81:
            if ((s8)pSpriteData->flags_0xAC.bytes[3] == ANIM_SCRIPT_ANIM_ID_DEFAULT) {
                goto animScriptDefaultMode;
            }
            pSpriteData->animScriptWaitTimer = 0;
            if (pSpriteData->field_0x68 != NULL) {
                ((SpriteScriptCallback)pSpriteData->field_0x68)(pSpriteData);
            }
            pSpriteData->flags_0xA8 = (pSpriteData->flags_0xA8 & ANIM_SCRIPT_MODE_MASK) | ANIM_SCRIPT_MODE_SET;
            return;
        case 0xE4: {
            s32 loopCount;

            loopCount = AnimScriptStackPopU8(pSpriteData);
            if ((u8)loopCount != 0) {
                loopCount--;
                AnimScriptStackPushU8(pSpriteData, loopCount);
                pSpriteData->pSpriteBytecode = (u8*)pSpriteData->pSpriteBytecode + SCRIPT_JUMP_AT(pArgs);
                goto dispatch;
            }
            break;
        }
        case 0xE1:
            pSpriteData->pSpriteBytecode = (u8*)pSpriteData->pSpriteBytecode + SCRIPT_JUMP_AT(pArgs);
            goto dispatch;
        case 0xA7: {
            s32 waitFrames;

            pSpriteData->pSpriteBytecode = (u8*)pSpriteData->pSpriteBytecode + g_AnimScriptCommandLengths[code];
            if (pArgs[0] & 0x80) {
                g_WorkListCurTimer = (pArgs[0] & 0x7F) + 1;
                pSpriteData->animScriptWaitTimer++;
                return;
            }
            waitFrames = (pArgs[0] + 2) *
                    (s32)(((u32)pSpriteData->flags_0xAC.flags >> ANIM_SCRIPT_SPEED_SHIFT) & ANIM_SCRIPT_SPEED_MASK) /
                    ANIM_SCRIPT_SPEED_SCALE;
            if (waitFrames == 0) {
                waitFrames = 1;
            }
            pSpriteData->animScriptWaitTimer += waitFrames;
            return;
        }
        case 0xC8:
            func_8001FBE4(pSpriteData, pArgs[0], AnimScriptResolveVariablePointer(pSpriteData, pArgs + 1));
            break;
        default:
            func_8001FBE4(pSpriteData, code, pArgs);
            break;
        }
        pSpriteData->pSpriteBytecode = (u8*)pSpriteData->pSpriteBytecode + g_AnimScriptCommandLengths[code];
        goto dispatch;
    }
}





// Work list and image-list setup; g_GfxWorkListCapacity is the work list entry budget.
extern u32 g_GfxWorkListCapacity;
extern u8 g_IsBattle;
extern u8 g_GfxSpritesUseBaseMatrix;
extern void WorkListsReset(void);

void GfxResetWorkLists(void) {
    g_IsBattle = 0;
    g_GfxSpritesUseBaseMatrix = 0;
    g_GfxWorkListCapacity = 0x2000;
    WorkListsReset();
    SpriteAnimFrameListReset();
}



extern void SpriteAnimFrameListReset(void);
extern void SpriteAnimFrameListClear(void);

// Defined here so that the compiler places it in .sbss (%gp_rel)
Image* g_GfxImageList[2];

void GfxAllocateWorkBuffers(int workBufferSize, unsigned int allocFlag) {
    void* pWorkBuffers;

    g_GfxWorkBufferSize = workBufferSize;
    pWorkBuffers = HeapAlloc(workBufferSize * NUM_RENDER_CONTEXTS, allocFlag);
    g_GfxWorkBuffers = pWorkBuffers;
    g_GfxWorkBuffer2 = pWorkBuffers + workBufferSize;
    D_80059304 = 0;
    g_GfxSpriteTileListHeads = 0;
    g_GfxImageList[0] = NULL;
    SpriteAnimFrameListReset();
}

void GfxFreeWorkBuffers(void) {
    HeapFree(g_GfxWorkBuffers);
    SpriteAnimFrameListClear();
}

void GfxSetCurrentOT(u_long* ot) {
    g_GfxCurOT = ot;
}








// Maybe start of a TU
// ===========================================================


// Set g_GfxBaseMatrix matrix
void GfxSetBaseMatrix(MATRIX* matrix) {
    g_GfxBaseMatrix = *matrix;
}




// Maybe start of a TU
// ===========================================================

// Loops over the linked list given by g_GfxImageList[g_GfxCurContext].
// LoadImage on entries with an address, ClearImage otherwise.
// Set the list to NULL afterwards.
// GfxShapeTransfer
void GfxFlushImageList(void) {
    Image* pListHead;
    Image* pImage;

    pListHead = g_GfxImageList[g_GfxCurContext];
    for (pImage = pListHead; pImage != NULL; pImage = pImage->pNext) {
        if (pImage->addr) {
            LoadImage(&pImage->rect, pImage->addr);
        } else {
            ClearImage(&pImage->rect, 0x0, 0x0, 0x0);
        }
    }

    g_GfxImageList[g_GfxCurContext] = NULL;
}

typedef struct {
    void* pData; // Sprite Tile data stuff
    struct LinkedListEntry* pNext;
} LinkedListEntry;

// include/system/animation.h already types g_GfxSpriteTileListHeads as a scalar; the real
// object is the two per-context list heads, so address it through a cast.
#define g_GfxSpriteTileLists ((LinkedListEntry**)&g_GfxSpriteTileListHeads)

// g_GfxWorkBuffers and the g_GfxWorkBuffer2 that follows it are the two
// per-context buffer bases, reached as one array through the symbol's address:
// indexing the symbol is what makes maspsx emit %hi/%lo rather than %gp_rel.
// animation.h names them singly (GfxAllocateWorkBuffers sets each), so the
// pair is read here through a view.
typedef struct {
    /* 0x0 */ void* pBuffers[NUM_RENDER_CONTEXTS];
} GfxWorkBufferBases;

#define g_GfxWorkBufferBases ((GfxWorkBufferBases*)&g_GfxWorkBuffers)

// g_GfxCurWorkBufferBase is a tentative definition so maspsx emits %gp_rel for it.
s32 g_GfxCurWorkBufferBase;

void GfxSetRenderContext(int context) {
    // The tile-list heads are the two words at g_GfxSpriteTileListHeads. The pointer local
    // with the embedded assignment is what keeps retail's single context*4
    // before the symbol address: a plain index or a typed head array moves the
    // sll after the lui and stalls at 95.00%. The s32* element type is part of
    // that (a LinkedListEntry** local gives the same 95.00%).
    s32* pLists;
    LinkedListEntry* pCurEntry;
    void* pPrimBuffer;

    pCurEntry = ((LinkedListEntry**)(pLists = &g_GfxSpriteTileListHeads))[context];
    pPrimBuffer = g_GfxWorkBufferBases->pBuffers[context];
    g_GfxCurContext = context;
    g_GfxCurWorkBuffer = pPrimBuffer;
    g_GfxCurWorkBufferBase = pPrimBuffer;
    g_GfxCurWorkBufferEnd = pPrimBuffer + g_GfxWorkBufferSize;
    while (pCurEntry != NULL) {
        HeapFree(pCurEntry->pData);
        pCurEntry = pCurEntry->pNext;
    }
    g_GfxSpriteTileLists[context] = NULL;
}
// GfxQueueSpriteTileData
void GfxQueueSpriteTileData(void* pData) {
    LinkedListEntry* pNewEntry;

    pNewEntry = g_GfxCurWorkBuffer;
    g_GfxCurWorkBuffer = pNewEntry + 1;
    if (pNewEntry) {
        pNewEntry->pData = pData;
        pNewEntry->pNext = g_GfxSpriteTileLists[g_GfxCurContext];
        g_GfxSpriteTileLists[g_GfxCurContext] = pNewEntry;
    }
}

// GfxQueueShapeTransfer
// Add Image to current g_GfxImageList[g_GfxCurContext] linked list
//
// height is declared s16 so that cdk's gcc loads the incoming stack word
// (lw v1,0x10(sp)) before the sltu instead of inside the branch.
void GfxQueueImageTransfer(u_long* addr, int x, int y, int width, s16 height) {
    Image* pCurrent;
    Image* pNext;

    pCurrent = g_GfxCurWorkBuffer;
    pNext = pCurrent + 1;
    if (pNext < (Image*) g_GfxCurWorkBufferEnd) {
        pCurrent->rect.h = height;
        pCurrent->rect.x = x;
        pCurrent->rect.y = y;
        pCurrent->rect.w = width;
        pCurrent->addr = addr;
        g_GfxCurWorkBuffer = pNext;
        pCurrent->pNext = g_GfxImageList[g_GfxCurContext];
        g_GfxImageList[g_GfxCurContext] = pCurrent;
    }
}

// Handler table of the sprite work task, indexed by its handler id:
// SpriteDrawProjected, SpriteTaskNoOp, SpriteDrawModelParts, NULL, NULL, SpriteDrawProjected,
// SpriteDrawProjected, SpriteDrawModelParts, SpriteDrawTile, func_80025544, NULL, NULL,
// NULL, NULL, SpriteDrawProjected, SpriteDrawLitModelParts.
extern WorkListCallback_t g_SpriteTaskHandlers[];

// Sets pStruct->unk8 callback
void SpriteSetTaskHandler(WorkListEntry* pTask, int handlerIndex) {
    WorkListSetTaskCallback(pTask, g_SpriteTaskHandlers[handlerIndex]);
}

extern s32 g_GfxOTDepthShift;
extern u8 D_800C3664;
extern void func_8001E3D8(SpriteData* pSpriteData, void* pArg);
extern void SpriteDrawFrame(SpriteData* pSpriteData, void* pArg);

// SpriteData as this unit reads it: the per-context frames-data pair at 0x2C
// (two scalars in the shared header, because other units assign them singly),
// curSpriteFrame as an unsigned halfword, the colour word at 0x28 (copied
// whole into a primitive), the 0x3C flag word (bits 25-27 are read as a whole
// word here, where the header's bitfields over them narrow to lbu 0x3F) and the
// upper halfword of field_0x40, which is read with lhu.
typedef struct {
    /* 0x00 */ u8 unk0[0x28];
    /* 0x28 */ u32 color; // red, green, blue and the primitive code as one word
    /* 0x2C */ void* pFramesData[NUM_RENDER_CONTEXTS];
    /* 0x34 */ u16 curSpriteFrame; // unsigned here: -1 is a valid frame
    /* 0x36 */ u16 xOffset; // horizontal offset added to the projected x
    /* 0x38 */ u8 unk38[0x4];
    /* 0x3C */ SpriteFlagWord flags_0x3C;
    /* 0x40 */ u16 flags0x40Low;
    /* 0x42 */ u16 flags0x40High;
} SpriteDataView;

#define g_SpriteFramesData(pSpriteData) \
    (((SpriteDataView*)(pSpriteData))->pFramesData)
#define g_SpriteFlags0x3C(pSpriteData) \
    (((SpriteDataView*)(pSpriteData))->flags_0x3C)
#define g_SpriteFlags0x40High(pSpriteData) \
    (((SpriteDataView*)(pSpriteData))->flags0x40High)

// Projects the sprite's position and queues it into the OT at its own depth
// offset, either straight (bit 24) or through the model transform (bit 29).
void SpriteDrawProjected(WorkListEntry* pTask) {
    SVECTOR vec;
    long vecTrans[3];
    long sxy;
    long flag;
    SpriteData* pSpriteData;
    MATRIX* pMatrix;
    s32 nOTOffset;

    pSpriteData = pTask->unk4;
    if ((((u32)pSpriteData->flags_0xB0.flags >> 8) & 1) && D_800C3664) {
        return;
    }

    vec.vx = pSpriteData->position.x >> 16;
    vec.vy = pSpriteData->position.y >> 16;
    vec.vz = pSpriteData->position.z >> 16;
    pMatrix = &g_GfxBaseMatrix;
    SetRotMatrix(pMatrix);
    SetTransMatrix(pMatrix);
    nOTOffset = (RotTransPers(&vec, &sxy, (u_long*)&sxy, &flag) >> g_GfxOTDepthShift) +
               pSpriteData->field_0x30;
    if (flag & 0x8000) {
        nOTOffset = 0;
    }
    pSpriteData->field_0x2e = nOTOffset;

    if (pSpriteData->field_0x3C_2 & 1) {
        SpriteUpdateTransformMatrix(pSpriteData);
        vecTrans[0] = pSpriteData->position.x >> 16;
        vecTrans[1] = pSpriteData->position.y >> 16;
        vecTrans[2] = pSpriteData->position.z >> 16;
        TransMatrix(&pSpriteData->pBase->transformMatrix, (VECTOR*)vecTrans);
        SetRotMatrix(&pSpriteData->pBase->transformMatrix);
        SetTransMatrix(&pSpriteData->pBase->transformMatrix);
        // Re-read rather than keep a copy: the GTE calls above clobber the
        // register the word was in.
        if (((u32)g_SpriteFlags0x3C(pSpriteData).flags >> 25) & 1) {
            nOTOffset = 0xFFF;
        } else {
            nOTOffset = pSpriteData->field_0x30;
        }
        if ((u32)(nOTOffset - 1) < 0xFFF) {
            func_8001E3D8(pSpriteData, &g_GfxCurOT[nOTOffset]);
        }
    } else {
        if (pSpriteData->field_0x3C_5 & 1) {
            nOTOffset = ((SpriteData*)pSpriteData->field_0x70)->field_0x2e;
        }
        if ((u32)(nOTOffset - 1) < 0xFFF) {
            SpriteDrawFrame(pSpriteData, &g_GfxCurOT[nOTOffset]);
        }
    }
}

void SpriteDrawTile(WorkListEntry* pTask) {
    SVECTOR vec;
    int nFlag;
    int nOTOffset;
    DR_TPAGE* pPrimTPage;
    TILE_1* pPrim;
    TILE_1* pNewBufferHead;
    DR_TPAGE* pNewBufferHead_2;
    SpriteData* pSpriteData;
    MATRIX* pMatrix;

    pSpriteData = pTask->unk4;
    if (((SpriteDataView*)pSpriteData)->curSpriteFrame == 0) {
        pPrim = g_GfxCurWorkBuffer;
        pNewBufferHead = pPrim + 1;
        if (pNewBufferHead < (TILE_1*)g_GfxCurWorkBufferEnd) {
            pMatrix = &g_GfxBaseMatrix;
            vec.vx = pSpriteData->position.x >> 16;
            vec.vy = pSpriteData->position.y >> 16;
            vec.vz = pSpriteData->position.z >> 16;
            g_GfxCurWorkBuffer = pNewBufferHead;
            SetRotMatrix(pMatrix);
            SetTransMatrix(pMatrix);
            nOTOffset = RotTransPers(&vec, &pPrim->x0, &nFlag, &nFlag) >> g_GfxOTDepthShift;
            pSpriteData->field_0x2e = nOTOffset;

            // SetTile1
            setlen(pPrim, 2);
            *((u32*)&pPrim->r0) = ((SpriteDataView*)pSpriteData)->color;

            AddPrim(&g_GfxCurOT[nOTOffset], pPrim);

            pPrimTPage = g_GfxCurWorkBuffer;
            pNewBufferHead_2 = pPrimTPage + 1;
            if (pNewBufferHead_2 < (DR_TPAGE*)g_GfxCurWorkBufferEnd) {
                g_GfxCurWorkBuffer = pNewBufferHead_2;

                // Only the tpage bits of flags_0x3C make it into the primitive.
                setDrawTPage(pPrimTPage, 0, 0, pSpriteData->field_0x3C_0 & 0x60);
                AddPrim(&g_GfxCurOT[nOTOffset], pPrimTPage);
            }
        }
    }
}

/*
Un-park screen: cdk 89.57%, gcc-2.6.0 88.37%, gcc-2.7.2 88.24% - the park
stays, and cdk is still the closest of the three.
Best 89.57% (464 bytes against 460). cdk is the right compiler here: the same C
scores 87.24% under gcc-2.7.2-psx, so this one is source-level. Two gaps: gcc
sinks the `lhu` of pPrim->x0 - and the `lhu` of xOffset, which the original
issues before the g_GfxCurWorkBuffer load - so the original fills a load-frames
slot that gcc leaves as a nop, and xOffset/prim end up in s3/s1 instead of
s1/s3. Ruled out (all produced byte-identical output, so neither statement
order nor copies are the lever): assigning prim before xOffset, a pNext local
with a nested if, a second TILE pointer for the tail, aliasing the tail through
a u16 pointer, and folding nHalf into the field updates. gcc coalesces every
copy; the s1/s3 swap and the missing move-a1-tail copy must come from elsewhere
in the source (prim is the higher-priority pseudo here, lower there). Both x0 reads (signed for the width, unsigned for the centre) have to
stay in the source.
Also tried and byte-identical: a u32 pNewBufferHead local with the neighbour's
`pNewBufferHead < g_GfxCurWorkBufferEnd` idiom, and reading x0 (u16) before
nWidth. The reorder is gcc moving the xOffset lhu two insns down, after the two
gp loads; that reorder is what puts pPrim in s1 instead of s3.
*/
// Best 89.78% (464 bytes against retail's 460, 116 insns against 115, 69 differing lines).
// Round 499: a one-iteration do while around the tail (the x0/y0 stores through AddPrim) splits the
// trailing block and moves the y0 load to retail's place: 89.57 -> 89.78. That is the parked body; the
// same body without it is 89.57. A u16 y0 local read before the x0 store instead is byte-identical at 89.57.
// Read as arithmetic before spending another lane: pPrim is SI with ~8 refs and xOffset HI with 2, so the
// allocno quotient ranks pPrim ~24x above xOffset and no spelling flips the mirror.
// The older note below still holds for everything else.
// Best 89.57% (464 bytes against retail's 460, 116 insns against 115). Two residuals, both allocation order:
// - the callee-saved pair is swapped: retail s1 = xOffset, s3 = pPrim; ours s1 = pPrim, s3 = xOffset, so gcc loads the gp globals before the lhu of xOffset (retail loads xOffset first) and makes its copy of pPrim to a1 late (retail's 'addu a1,s3,zero' sits right after the negu).
// - the x0 reads: retail emits lh v0,8(s3) then lhu a0,8(s3) then subu, so the load-delay slot is filled; ours emits lh, nop, subu, lhu - the extra nop is the whole 1-instruction/4-byte gap.
// Tried this round, all byte-identical at 89.57: x0 read before vs after nWidth; xOffset declared first in the list; 'pPrim->y0 - nHalf' without the u16* cast; x0 = pPrim->x0 (implicit s16->u16) instead of *(u16*)&pPrim->x0. Typed the read as SpriteDataView->xOffset (new field at 0x36, unk38[0x4] after it) with no byte change, so the body is realistic now.
// Round 486 re-measured the parked body unchanged: 89.57% / 464 bytes / 116 insns, same 71 diff lines,
// so the note is current. Also measured: 's32 xOffset' instead of u16 - byte-identical (the load is still
// lhu and xOffset still takes s3), so the callee-saved swap is not reachable from the type either.
// Round 530 re-measured the parked body: 89.78% / 464 bytes / 116 insns, 69 differing lines - the note is current. No new spelling tried: the residual is the documented pPrim/xOffset callee-saved mirror (SI pseudo with ~8 refs outranks the HI 2-ref xOffset, so retail's s1=xOffset/s3=pPrim is against the allocno quotient) plus the second residual that rides on it (ours emits lh, nop, subu, lhu where retail emits lh, lhu, subu, because the lhu of pPrim->x0 is the only load without an in-block consumer). Per levers.md the allocno quotient ranks the two ~15x apart and both live ranges are pinned by retail's own stream, so no body emitting these instructions ranks them retail's way. Preset screen (cdk 89.57, 2.6.0 88.37, 2.7.2 88.24) already done; kept cdk.
// Round 650: PARK BODY IS NOW 91.00% / 460 bytes / 115 insns = retail's exact size (was 89.78 / 464 / 116,
// 69 differing lines; now 62). The whole gain is ONE spelling, found by a 3-minute permuter run and verified
// alone: the second packet's size constant goes through the DEAD x0 local (`x0 = 1; pPrimTPage + x0`) instead
// of the literal 1. That fills the second x0 load's delay slot (retail's adjacent `lh v0,8(sN)` / `lhu a3,8(sN)`
// instead of `lh`/nop/`subu`/`lhu`), so the body gains the instruction it was one short of. Removing just that
// edit and keeping the rest (pTile, pNext, pSxy2 locals) measures byte-identical to the old park, so the other
// three locals are noise to be dropped; the parked body keeps them only because it is the measured-best text.
// Also measured this round, all byte-identical at 89.78 / 464 / 116: a tail-only copy `pTile = pPrim;` carrying
// every tail store INCLUDING the AddPrim argument (gcc coalesces the two pseudos, `move a1,s1` stays late and
// retail's early `addu a1,s3,zero` is still unreachable).
// What is left is the documented allocator inversion and its satellites: retail s1=xOffset / s3=pPrim, ours
// s1=pPrim / s3=xOffset (xOffset is a 1-ref HI allocno, ~15x below pPrim's quotient - see the round-557 note),
// which in turn mirrors nWidth ($s1 vs $a2), nHalf ($v0 vs $a0), the srav result ($a2 vs $t0) and the second
// packet's `li v0,1` vs `li a3,1`.
// Round 557 note follows, still the read on the callee-saved pair:
// Round 557: re-measured 89.78% / 464 bytes / 116 insns (retail 460 / 115), 69 differing lines. The residual is ONE allocator inversion, now read off cc1 -da/-dl/-dg on this exact body (gcc-2.7.2-cdk, -O2 -G8): the four callee-saved hand-out is 134 -> $s0 (pMatrix, 3 refs / 14 insns), 83 -> $s1 (pPrim, 14 refs / 60 insns, crosses 3 calls), 81 -> $s2 (pSpriteData, 10 / 81, crosses 4 calls), 87 -> $s3 (xOffset, 2 refs / 22 insns, 2 bytes), i.e. retail's order 134, 87, 81, 83 needs xOffset (priority 1*2*2/22 = 0.18, or 1*2/22 = 0.09 on the no-size key) to overtake BOTH pPrim (3*14*4/60 = 2.80) and pSpriteData (3*10*4/81 = 1.48) - a 7.7x-15x gap on terms retail's own stream pins (xOffset is one def + one use, pPrim's 14 refs are the lw/addiu/a3 base and the tail's tail-through-a1). The one difference in retail's RTL that could shrink pPrim's ref count is the tail running through a1: retail has 'addu a1,s3,zero' at 0x10C and does every tail store through a1, ours copies late ('move a1,s1' just before 'sw v0,4(a1)'), so retail's pPrim allocno may be lighter - but the copy is gcc's own copy-propagation of the AddPrim argument, not a source construct, and no spelling of the tail reaches it. The second residual (ours lh,nop,subu,lhu where retail emits lh,lhu,subu) is sched2 riding on that same map. Preset screen already done (2.6.0 88.37, 2.7.2 88.24, cdk 89.78).
// Round 651: PARK BODY IS NOW 91.43% / 460 bytes / 115 insns = retail's exact size, 62 differing lines.
// The gain over round 650's 91.00 is ONE source line: the tail reads y0 into a local BEFORE the x0 store
// (`y0 = pTile->y0; pTile->x0 = x0 - nHalf; pTile->y0 = y0 - nHalf;`), which is retail's load order -
// retail emits `lhu v1,10(a1)` before `subu a0,a0,v0`, the body without the local emits it after.
// RE-MEASURE NOTE: this unit runs with -fschedule-insns AND -fschedule-insns2 (cc1's own 'options enabled'
// header on build/src/slus_006.64/system/temp2.c.s), so statement order maps to instruction order only
// indirectly - read every remaining 'order' row as the scheduler's, and a local added or removed is the knob.
// Measured this round and worse: a `do { AddPrim(...); } while (0);` barrier on the tail call alone (86.95%).
// What is left after the two closed rows is the documented callee-saved inversion (retail s1=xOffset /
// s3=pPrim, ours s1=pPrim / s3=xOffset) with its satellites - nWidth s1 vs a2, nHalf v0 vs a0, the srav
// result a2 vs t0, the second packet's li v0,1 vs li a3,1, and retail's early `addu a1,s3,zero` (the tail
// runs through a1, i.e. retail's pPrim allocno DIES at that copy, which is what leaves xOffset enough
// priority to take s1). Every attempt to give the tail its own pointer has been coalesced by flow
// (byte-identical), and round 557's -da/-dl/-dg read puts the two quotients 7.7x-15x apart on refs retail's
// own stream pins, so this needs a pseudo-set difference, not a spelling.
// Round 670: re-parked at 93.30% / 460 bytes / 115 insns = retail's exact size (was 91.43, 62
// differing lines; now 54). The gain is ONE line, from the round-670 hint (a) 'move the store group':
// the colour word goes into a u32 local BEFORE setlen, so the emission reads lw/li+sb/sw in retail's
// order AND the copy of the prim pointer to $a1 moves up to cover the two x0/y0 stores - the two
// 'sh ...,8/10(a1)' rows are retail's now instead of 'sh ...,8/10(s1)'.
// Also measured this round, worse: a u32 nTPageSize local replacing the dead-x0 trick that fills the
// load delay slot (90.21% / 464 bytes / 116 insns, one instruction over - confirms round 650's x0 = 1
// is worth keeping; it is only a slot filler, not the allocator lever).
// What is left is the documented allocator inversion and its satellites: retail $s1 = xOffset then
// nWidth, $s3 = pPrim, retail's copy to $a1 sits 4 insns earlier (before the srl/addu/sra) and pairs
// each subu with its store; ours interleaves the two subus. Both ride on the same hand-out.
// Round 683: re-measured the round-670 body unchanged at 93.30% / 460 bytes / 115 insns =
// retail's exact size, 54 differing lines, so that note is current and this is the best body.
// Two NEW shapes measured this round, both worse, both reverted:
// (1) a one-iteration `do { vecOffset = vec; *(u16*)&vecOffset.vx += xOffset; } while (0)` barrier
// around the xOffset consumer (the levers block-barrier route to re-ranking a saved pair): 85.88% /
// 464 bytes / 116 insns / 83 differing lines. It does add a block boundary on the xOffset side, but
// sched2 then hoists `addiu v1,sp,56` into the RotTransPers3 argument setup and rotates the whole arg
// order, and the s1/s3 pair does not move - the barrier is not this pair's lever.
// (2) dropping the top-of-function local and reading the field at its use
// (`*(u16*)&vecOffset.vx += ((SpriteDataView*)pSpriteData)->xOffset;`): 91.21% / 452 bytes / 113 insns /
// 74 differing lines. gcc does NOT hoist it - the lhu is emitted after SetTransMatrix at the use point,
// and xOffset then needs no callee-saved register at all (frame 88 -> 80, pPrim alone in s1), which pins
// retail's `lhu s1,54(s2)` at 0x4C as a genuine top-of-function read and kills the "retail's xOffset is
// a late read that sched1 hoisted into the entry block" hypothesis.
// That settles the pseudo for the quotient: 2 refs over ~22 insns, 8-15x below pPrim, i.e. the pair is
// QUOTIENT-CLOSED per levers a-global-allocno-priority-is (2x-or-more parks). What is left is the
// documented inversion and its satellites (retail s1 = xOffset then nWidth, s3 = pPrim; ours mirrored,
// plus nWidth a2, nHalf a0, the srav result t0, li a3,1 and the late move a1) - see round 670.
// Round 723: re-measured unchanged at 93.30% / 460 bytes / 115 insns = retail's exact size, 54 differing
// lines. This is a DEAD END, not a lane: the round-557 -dl dump puts xOffset at 0.18, pSpriteData 1.48
// and pPrim 2.80, and retail's required hand-out (134 s0, 87 s1, 81 s2, 83 s3) needs xOffset above BOTH
// pointers, i.e. 12+ refs or a 2-insn live range where retail's own stream has one def and one use.
// Do not re-brief; the eight spellings on record are closed (statement/declaration order, barriers,
// use-site read, s32 type, tail pointer, nTPageSize) and the three presets are screened.
// Round 744: the round-724 lever (two locals with disjoint live ranges are ONE source variable) is the
// missing piece of the round-723 note's xOffset hand-out. Assigning the s32 nWidth the xOffset at
// the top and then reusing it for the width makes those two values ONE allocno: 14 refs / 45 insns
// = 0.933, first in the -dg list, so it takes retail's $s1 and everything below shifts down one.
// 93.30 -> 95.17% / 460 bytes / 115 insns (retail's exact size), 52 differing lines.
// What is left is ONE pair, the pPrim/pSpriteData mirror, and the gap is 25%, not the 1.9x the
// round-723 note quotes. -dg processing order for this body (refs/live from -dl):
//   93 nWidth+xOffset 14/45 = 0.933 -> s1   (retail s1)  OK
//   135 pMatrix        5/15 = 0.667 -> s0   (retail s0)  OK
//   90  x0             6/20 = 0.600 -> a2
//   141 pSxy2          3/5  = 0.600 -> v1
//   83  pPrim          8/52 = 0.462 -> s2   (retail s3)  <-- mirrored
//   87  pTile          3/7  = 0.429 -> a1   (retail a1)  OK
//   81  pSpriteData   10/81 = 0.370 -> s3   (retail s2)  <-- mirrored
//   96  flag           3/13 = 0.231 -> v1
//   95  pPrimTPage     4/27 = 0.148 -> a3
// pPrim has to fall to 6 refs (0.231) or its live window has to exceed 65 insns (it is 52) for the
// pair to exchange. Retail's own stream mentions $s3 six times; ours has eight, and the extra is
// the y0 read -- retail emits 'lhu v1,10(a1)' (through the pTile copy, which is emitted BEFORE it)
// where ours emits 'lhu v1,10(s2)' and puts 'move a1,s2' four insns later. So get the pTile copy
// above the nHalf divide (source order does not do it; the scheduler places it) and the pair
// should flip, taking the srav result (a3 vs retail a2), nHalf (a0 vs v0), the li 1 and the
// interleaved subu/sh pair with it.
// Closed before this round: statement and declaration order, do-while barriers at both sites,
// use-site field read, s32 xOffset, tail pointer, nTPageSize, presets 2.7.2 / 2.6.0 / cdk.
// Round 759: re-measured unchanged at 95.17% / 460 bytes / 115 insns = retail's exact size, 52 differing lines.
// New shape measured and reverted: the pTile copy moved above the divide (pTile = pPrim right before
// nHalf = nWidth / 2, x0 read through pPrim) is BYTE-IDENTICAL to the parked body, which proves the
// 'move a1,s3' position is regmove's copy placement inside the do-block, not sched1 copy sinking -
// no source position for the copy can move it. The round-744 read stands: pPrim (7 emitted mentions,
// -dg 8 refs / 52 insns) needs to fall to 6 refs or past 65 insns to drop under pSpriteData (0.370);
// the only removable mention is the y0 load (retail reads lhu v1,10(a1) through the copy, ours
// lhu v1,10(s2) because regmove retargets a load whose copy has no earlier use), i.e. the pair is a
// fixed point: the copy cannot come earlier until the pair flips, and the pair cannot flip until it does.
// Round 760: THE pPrim/pSpriteData MIRROR IS REACHABLE - the earlier notes called it a quotient
// fixed point and they were wrong, because the gate is the a1 COPY POSITION and the block it lands in.
// Best body re-measures 115 insns / 460 bytes = retail EXACT size, 28 differing rows (was 52 rows at
// 95.17), objdiff 95.17 (the fuzzy number is NOT informative here: the 4-byte-short sibling body below
// reads 97.74 with 37 rows, so judge by rows and by the byte count).
// The change that flips it: `y0 = pTile->y0;` OUT of the one-iteration do-block, so the do-block starts
// at the divide (`nHalf = nWidth / 2;`) and the y0 read is the head of the block before it. regmove then
// inserts the `addu a1,s3,zero` copy at THAT block head - after the negu and with the following block not
// fillable - which is retail exactly, AND the copy now exists early enough that pSpriteData keeps $s2 and
// pPrim takes $s3 (retail map) instead of the mirror.
// Related measurements that same lever produced, all on this body:
// - divide INSIDE the tail do-block, y0 read left inside it: 114 insns / 456 bytes / 37 rows (97.74). The
//   mirror is also retail here, but the copy then sits at the head of the NEGU block and reorg fills the
//   bgez delay slot with it, so retail nop is lost and the body is 4 bytes short.
// - divide in its own do-block + y0 in the next: 115 / 460 / 58 rows (94.47), copy lands late (4 rows of
//   y0 additive), mirror back.
// - a do-block around the `if (nWidth < 0)` arm: byte-identical to the 114 body.
// - `pTile = pPrim;` written explicitly as the do-block head: byte-identical (coalesced), so an explicit
//   copy cannot place it.
// Residual now, and it is ONE cluster in the tail: retail reads y0 late and through the copy
// (`lhu v1,10(a1)`) where this body reads it early and through pPrim (`lhu a0,10(s3)`), and the whole
// caller-saved rotation rides on that (retail x0 in $a0, nHalf chain in $v0; here x0 in $a2, chain in $v1,
// y0 in $a0), plus retail interleaves subu/store/subu/store where sched2 emits subu/subu/store/store.
// Getting the y0 read back behind the divide chain without moving the copy back into the negu block is the
// next knob, and it is a block-structure question, not a spelling one.
// PARKED 98.61% / 456 bytes / 114 insns (retail 460 / 115), 9 differing rows. The body below is
// ONE DEFECT away: cc1's dbr fills the bgez delay slot with the tail's 'move a1,s3' where retail
// keeps a nop and puts the copy after the negu. cc1's own .s shows it inside .set noreorder
// ('bgez $17,$L120 / move $5,$19'), so the fill is dbr's, not the scheduler's, and the sole
// remaining consequence row is the two branch offsets (0x1a8 vs 0x1ac). With the copy in the slot
// the body is exactly 4 bytes short, which is why it cannot be converted.
// WHAT GOT HERE (all re-measured this round, cdk preset): dropping the round-760 one-iteration
// do-while around the tail and using a PLAIN block instead is the whole gain, 95.17 (28 rows) ->
// 98.52 (13 rows) - the do-while's loop block is what mirrored the caller-saved rotation
// (x0/nHalf/y0/OT in a2/v1/a0/a3 instead of retail's a0/v0/v1/a2). Keeping y0's read as a local
// before the block, or writing 'pTile->y0 -= nHalf', or moving the read inside the block are all
// BYTE-IDENTICAL to the body below. Using the literal 1 for the second packet (instead of the
// round-650 'x0 = 1' reuse) is what turned the tail's 'li a0,1 / sb a0,3(a1)' into retail's
// 'li v0,1 / sb v0,3(a1)', so the dead-x0 trick is no longer needed; the first packet's two x0
// loads stay adjacent without it. Empty '/ do{}while(0) /' barriers between statements and inside
// the if arm are dropped by cc1 (byte-identical), and '0 - nWidth' / an else-arm abs is
// byte-identical too. A 4-minute permuter run (base 163 best 120) found nothing beyond the int
// return below. Preset screen: gcc-2.7.2 95.90, gcc-2.6.0 95.72 (cdk is right).
// THE ONE LEAD LEFT, and it is not shippable as-is: declaring the function 'int' instead of void
// gives 460 bytes / 115 insns = retail's EXACT size in 4 rows, but the nop then appears in the
// SECOND branch's delay slot (retail fills that one with 'li v0,1') while the bgez still takes the
// copy - i.e. the same dbr fill decision, displaced. This callback's signature is void in
// g_SpriteTaskHandlers, so it must not be parked as int; it is recorded here because it proves the
// fill is sensitive to the function's return type, which a later round may exploit with a legal
// spelling (worth one probe: does a 'return 0;'-less int body ever fill retail's way, or an
// extern-visible prototype of another type?).
#ifndef NON_MATCHING
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/temp2", func_80025544);
#else
void func_80025544(WorkListEntry* pTask) {
    SpriteData* pSpriteData;
    MATRIX* pMatrix;
    TILE* pPrim;
    TILE* pTile;
    TILE* pNext;
    long* pSxy2;
    DR_TPAGE* pPrimTPage;
    SVECTOR vec;
    SVECTOR vecOffset;
    SVECTOR sxy1;
    long sxy2;
    long flag;
    u16 x0;
    u32 color;
    s32 nWidth;
    s32 nHalf;
    s32 nOTOffset;
    u32 pNewBufferHead;

    pSpriteData = pTask->unk4;
    if (((SpriteDataView*)pSpriteData)->curSpriteFrame != 0) {
        return;
    }
    nWidth = ((SpriteDataView*)pSpriteData)->xOffset;
    pPrim = g_GfxCurWorkBuffer;
    pNewBufferHead = pPrim + 1;
    if (!(pNewBufferHead < g_GfxCurWorkBufferEnd)) {
        return;
    }

    vec.vx = pSpriteData->position.x >> 16;
    vec.vy = pSpriteData->position.y >> 16;
    vec.vz = pSpriteData->position.z >> 16;
    pSxy2 = &sxy2;
    pMatrix = &g_GfxBaseMatrix;
    pNext = pPrim + 1;
    g_GfxCurWorkBuffer = pNext;
    SetRotMatrix(pMatrix);
    SetTransMatrix(pMatrix);

    vecOffset = vec;
    *(u16*)&vecOffset.vx += nWidth;
    nOTOffset = RotTransPers3(&vec, &vecOffset, &vec, (long*)&pPrim->x0,
                              (long*)&sxy1, pSxy2, &flag, &flag) >> g_GfxOTDepthShift;
    pTile = pPrim;
    pSpriteData->field_0x2e = nOTOffset;

    x0 = pTile->x0;
    nWidth = sxy1.vx - pPrim->x0;
    if (nWidth == 0) {
        nWidth = 1;
    }
    if (nWidth < 0) {
        nWidth = -nWidth;
    }
    {
        nHalf = nWidth / 2;
        pTile->x0 = x0 - nHalf;
        pTile->y0 -= nHalf;

        color = *((u32*)&pSpriteData->red);
        setlen(pPrim, 3);
        *((u32*)&pTile->r0) = color;
        pPrim->h = nWidth;
        pTile->w = nWidth;
        AddPrim(&g_GfxCurOT[nOTOffset], pPrim);
    }

    pPrimTPage = g_GfxCurWorkBuffer;
    if (!((u8*)(pPrimTPage + 1) < (u8*)g_GfxCurWorkBufferEnd)) {
        return;
    }
    g_GfxCurWorkBuffer = pPrimTPage + 1;
    setDrawTPage(pPrimTPage, 0, 0, pSpriteData->field_0x3C_0 & 0x60);
    AddPrim(&g_GfxCurOT[nOTOffset], pPrimTPage);
}
#endif
























void SpriteTaskNoOp(void) {}

extern void SpriteUpdateTransformMatrix(SpriteData* pSpriteData);
extern void ModelRenderPacket(void* pDirTransforms, void* pFramesData, u_long* pOT, int flags);

// Draws the sprite through its transform matrix, then its model parts.
void SpriteDrawModelParts(WorkListEntry* pTask) {
    MATRIX matrix;
    VECTOR vec;
    SpriteData* pSpriteData;

    pSpriteData = pTask->unk4;
    SpriteUpdateTransformMatrix(pSpriteData);
    if (pSpriteData->pBase->pDirTransforms) {
        vec.vx = pSpriteData->position.x >> 16;
        vec.vy = pSpriteData->position.y >> 16;
        vec.vz = pSpriteData->position.z >> 16;
        TransMatrix(&pSpriteData->pBase->transformMatrix, &vec);
        if (!(pSpriteData->field_0x3C_2 & 1)) {
            CompMatrix(&g_GfxBaseMatrix, &pSpriteData->pBase->transformMatrix, &matrix);
        }
        SetRotMatrix(&matrix);
        SetTransMatrix(&matrix);
        ModelRenderPacket(pSpriteData->pBase->pDirTransforms,
                          g_SpriteFramesData(pSpriteData->pBase)[g_GfxCurContext],
                          g_GfxCurOT, g_SpriteFlags0x40High(pSpriteData) & 4);
    }
}

extern void func_800B1F6C(void* pDirTransforms, void* pFramesData, u_long* pOT,
                          int flags, s32 arg4, s32 arg5);
extern MATRIX g_GfxColorMatrix;
extern MATRIX g_GfxLightSourceMatrix;

// The standalone base object pBase points at carries a second rotation/scale
// pair past the 0x40 SpriteDataI1 covers; SVECTOR's 8-byte size puts the scale
// exactly where g_GfxColorMatrix keeps its 0xC00 identity diagonal. The cast is
// written at each read on purpose: one pointer local across the g_GfxColorMatrix
// stores turns retail's four pBase reloads into one and costs the match (93%).
typedef struct {
    /* 0x00 */ SpriteDataI1 base;
    /* 0x40 */ u32 unk40;
    /* 0x44 */ SVECTOR rotation;
    /* 0x4C */ SVECTOR scale;
} SpriteBaseExt; // Size: 0x54

// Builds the sprite's color and light matrices from its base scale/rotation,
// then draws its model parts; a negative flag word saves and restores the
// geometry offset around the draw.
void SpriteDrawLitModelParts(WorkListEntry* pTask) {
    MATRIX matrix;
    VECTOR vec;
    MATRIX colorMatrix;
    MATRIX lightMatrix;
    long geomOffsetX;
    long geomOffsetY;
    SpriteData* pSpriteData;
    s32 oldShift;

    pSpriteData = pTask->unk4;
    SpriteUpdateTransformMatrix(pSpriteData);
    if (pSpriteData->pBase->pDirTransforms) {
        if ((pSpriteData->field_0x40 >> 1) & 1) {
            PushMatrix();
            // The scale values go in the m[i][0] slots (bytes 0, 6, 0xC), which
            // is where the static initialiser keeps its 0xC00 identity values.
            g_GfxColorMatrix.m[0][0] = ((SpriteBaseExt*)pSpriteData->pBase)->scale.vx;
            g_GfxColorMatrix.m[1][0] = ((SpriteBaseExt*)pSpriteData->pBase)->scale.vy;
            g_GfxColorMatrix.m[2][0] = ((SpriteBaseExt*)pSpriteData->pBase)->scale.vz;
            RotMatrix(&((SpriteBaseExt*)pSpriteData->pBase)->rotation,
                      &colorMatrix);
            MulMatrix0(&colorMatrix, &pSpriteData->pBase->transformMatrix,
                       &colorMatrix);
            MulMatrix0(&g_GfxLightSourceMatrix, &colorMatrix, &lightMatrix);
            SetBackColor(0x20, 0x20, 0x20);
            SetColorMatrix(&g_GfxColorMatrix);
            SetLightMatrix(&lightMatrix);
            PopMatrix();
        }

        vec.vx = pSpriteData->position.x >> 16;
        vec.vy = pSpriteData->position.y >> 16;
        vec.vz = pSpriteData->position.z >> 16;
        TransMatrix(&pSpriteData->pBase->transformMatrix, &vec);
        if (!(pSpriteData->field_0x3C_2 & 1)) {
            CompMatrix(&g_GfxBaseMatrix, &pSpriteData->pBase->transformMatrix,
                       &matrix);
            SetRotMatrix(&matrix);
            SetTransMatrix(&matrix);
        } else {
            SetRotMatrix(&pSpriteData->pBase->transformMatrix);
            SetTransMatrix(&pSpriteData->pBase->transformMatrix);
        }

        if (pSpriteData->field_0x3C_4 & 1) {
            ReadGeomOffset(&geomOffsetX, &geomOffsetY);
            SetGeomOffset(0xA0, 0x70);
        }
        if (((u32)g_SpriteFlags0x3C(pSpriteData).flags >> 25) & 1) {
            oldShift = g_GfxOTDepthShift;
            g_GfxOTDepthShift = 0x10;
            func_800B1F6C(pSpriteData->pBase->pDirTransforms,
                          g_SpriteFramesData(pSpriteData->pBase)[g_GfxCurContext],
                          g_GfxCurOT, 0, 0xFEC,
                          g_SpriteFlags0x3C(pSpriteData).bytes[0] >> 5);
            g_GfxOTDepthShift = oldShift;
        } else {
            func_800B1F6C(pSpriteData->pBase->pDirTransforms,
                          g_SpriteFramesData(pSpriteData->pBase)[g_GfxCurContext],
                          g_GfxCurOT, 0, pSpriteData->field_0x30,
                          g_SpriteFlags0x3C(pSpriteData).bytes[0] >> 5);
        }
        if (pSpriteData->field_0x3C_4 & 1) {
            SetGeomOffset(geomOffsetX, geomOffsetY);
        }
    }
}

// Draws the sprite through the matrix g_GfxBaseMatrix composed with its own, then
// hands the model parts to func_800B1F6C.
void SpriteDrawModelPartsInBaseMatrix(WorkListEntry* pTask) {
    MATRIX matrix;
    VECTOR vecResult;
    SVECTOR vec;
    SpriteData* pSpriteData;
    s32 oldShift;

    pSpriteData = pTask->unk4;
    SpriteUpdateTransformMatrix(pSpriteData);
    if (pSpriteData->pBase->pDirTransforms) {
        vec.vx = pSpriteData->position.x >> 16;
        vec.vy = pSpriteData->position.y >> 16;
        vec.vz = pSpriteData->position.z >> 16;
        ApplyMatrix(&g_GfxBaseMatrix, &vec, &vecResult);
        pSpriteData->pBase->transformMatrix.t[0] = g_GfxBaseMatrix.t[0] + vecResult.vx;
        pSpriteData->pBase->transformMatrix.t[1] = g_GfxBaseMatrix.t[1] + vecResult.vy;
        pSpriteData->pBase->transformMatrix.t[2] = g_GfxBaseMatrix.t[2] + vecResult.vz;
        SetRotMatrix(&pSpriteData->pBase->transformMatrix);
        SetTransMatrix(&pSpriteData->pBase->transformMatrix);
        if (((u32)g_SpriteFlags0x3C(pSpriteData).flags >> 25) & 1) {
            oldShift = g_GfxOTDepthShift;
            g_GfxOTDepthShift = 0x10;
            func_800B1F6C(pSpriteData->pBase->pDirTransforms,
                          g_SpriteFramesData(pSpriteData->pBase)[g_GfxCurContext],
                          g_GfxCurOT, 0, 0xFEC,
                          g_SpriteFlags0x3C(pSpriteData).bytes[0] >> 5);
            g_GfxOTDepthShift = oldShift;
        } else {
            func_800B1F6C(pSpriteData->pBase->pDirTransforms,
                          g_SpriteFramesData(pSpriteData->pBase)[g_GfxCurContext],
                          g_GfxCurOT, 0, pSpriteData->field_0x30,
                          g_SpriteFlags0x3C(pSpriteData).bytes[0] >> 5);
        }
    }
}

// The scratchpad GTE work area the two colour blends stage through: the packed
// output word at 0, the three source components GPF reads at 4, and the three
// it returns at 0x14, which are compared as words and masked as halves.
typedef union {
    /* 0x00 */ s32 w[3];
    /* 0x00 */ u16 h[6];
} GfxGpfResult; // Size: 0xC

typedef struct {
    /* 0x00 */ volatile u16 color; // packed output, accumulated in place
    /* 0x02 */ u16 unk2;
    /* 0x04 */ s32 src[3]; // R, G and B of the source colour, staged for GPF
    /* 0x10 */ s32 unk10;
    /* 0x14 */ GfxGpfResult result; // GPF output
} GfxBlendWork; // Size: 0x20

// splat marks 80025C04, 80025D4C, 80026F44 and 80026FE8 "Handwritten
// function", but only two of them really are: 80026F44 and 80026FE8 contain
// trapping-immediate ALU ops that no gcc emits (80026F44 0x20050020 addi,
// 80026FE8 three addi and three add). 80025C04 and 80025D4C are ordinary GTE
// code and their mtc2/lwc2/swc2 all have macros in psyq/inline_c.h.
// Best attempt below: 93.90% (332 bytes; retail's are 328). One GfxBlendWork
// pointer with a volatile accumulator is what reproduces retail's shape: the
// single $t0 base for every scratchpad access (a second typed pointer costs the
// extra move), the store of the red part left where it is written, and the
// RE-READ of the accumulator in all four channel arms. A plain u16 field lets
// gcc 2.7.2 forward the stores through a register instead: 89.07% and 312
// bytes, four stores short.
// What is left is the two jump delay slots: retail holds each arm's accumulator
// store in them (ori; j; sh) and this body cannot, because reorg will not put a
// volatile insn in a delay slot, so each arm costs a nop (+2) against the one
// nop after `lw result.w[1]` that retail keeps and this body fills (-1). Tried
// and no move: plain field (89.07/312); volatile on the whole pointer target;
// the red clamp as if/else instead of the ternary; a value local per stage.
// objdiff can never score the two GTE buffer addresses either: splat renders
// them addiu $v0,$t0,%lo(D_1F800004) / %lo(D_1F800014), so the expected object
// carries an R_MIPS_LO16 reloc where a constant base emits addiu $v0,$t0,4.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/temp2", func_80025C04);
#else
void func_80025C04(s32 count, s32 intensity, u16 *pDst, u16 *pSrc) {
    GfxBlendWork *pWork = (GfxBlendWork *)PSX_SCRATCH;
    u16 value;

    gte_lddp(intensity << 7);
    while (--count != -1) {
        pWork->src[0] = *pSrc & 0x1F;
        pWork->src[1] = *pSrc & 0x3E0;
        pWork->src[2] = *pSrc & 0x7C00;
        gte_ldlvl(pWork->src);
        gte_gpf12();
        gte_stlvl(pWork->result.w);
        pWork->color = (pWork->result.w[0] < 0x20) ? (pWork->result.h[0] & 0x1F) : 0x1F;
        if (pWork->result.w[1] >= 0x3E1) {
            pWork->color |= 0x3E0;
        } else {
            pWork->color |= pWork->result.h[2] & 0x3E0;
        }
        if (pWork->result.w[2] >= 0x7C01) {
            pWork->color |= 0x7C00;
        } else {
            pWork->color |= pWork->result.h[4] & 0x7C00;
        }
        value = pWork->color | (*pSrc++ & 0x8000);
        pWork->color = value;
        *pDst++ = value;
    }
}
#endif


/* Best parked version 87.89% (604 bytes, retail's exact size).
Re-parked after a re-measure under this unit's preset (XenoGraphicsDiv, gcc
2.7.2-cdk): the parked body below still scores 87.89% at retail's exact 604
bytes and 150 instructions, identical to the gcc-2.6.0 number, so the preset is
not the difference. Round 758 also measured the do-while block barrier around
the whole switch (the lever that flips callee-saved hand-outs elsewhere):
87.66% and 152 differing lines, i.e. it rotates the map away from retail, so
that lever is spent on this body.
The permuter cannot be pointed at this stub: its base source is the unit's
preprocessed file and the GTE macros are inline asm, which the permuter's C
parser rejects ('Syntax error in base.c ... mtc2').

Un-park screen: best 87.89% (604 bytes, the original's exact size). This stub
is NOT one of the unreachable "handwritten function" ones: gte_ldlvl (lwc2
$9/$10/$11 off the long[3] scratch) and gte_stlvl_gpr (swc2 back into the same
two words) from include/psyq/inline_c.h reproduce the GTE traffic exactly, and
gte_gpf12 supplies the two nops plus GPF, so the instruction multiset is right.
What is left is one allocator permutation plus the frame. Retail keeps redBias
in s0, the shifted green/blue biases in t9/t8, mode in t6, and does the
mode-3 mfhi into s1 (frame 0x18, two saved registers); this body needs a third
saved register (s0 = greenBias, s1 = redBias, s2 = mfhi), hence a 0x20 frame,
ships greenIn/blueIn in t6/t5 where retail has t3/t2, and puts the clamped red
in t3 where retail has a0. Tried and no move: shifts inline in the body vs
mutating the bias parameters, *pSrc++ vs a tail pSrc++, folding the average
local into redIn, hoisted redValue/greenValue/blueValue locals (81.21%),
a pDelta u16* local instead of the (u16*)d casts (81.65%, 624 bytes).
Signature from the only caller, func_800A6AE8 in battle/main/misc23:
(count = w * h, pSrc, pSrc2, pDst, redBias, greenBias, blueBias, mode, depth),
src/src2/dst the same buffer there, mode 0..3, depth from the same record.
Return: the blended colour is written only when the source colour is non-zero,
and always with bit 15 set.
// Shades count 16-bit colours of pSrc into pDst: the source colour is divided
// down (mode 0 keeps it, 1 halves it, 2 quarters it, 3 replaces it with the
// average of R, G and B) and biased per channel, then the GPF interpolates the
// difference against pSrc2's colour by depth and the result is added back.

Frame is the last structural gap, found this round: retail is 0x18 with TWO
saved registers (s0 = redBias, s1 = the mode-3 average) and keeps greenBias<<5
in t9 / blueBias<<10 in t8; this body needs THREE (s0 = greenBias, s1 =
redBias, s2 = average), hence 0x20. Swapping the two bias shift statements
(blueBias<<=10 first) changes nothing - 87.89 again - so retail's
`j` frames slot holding the green shift while ours holds the blue one is
allocator freedom, not statement order. Retail also builds the output word as
(red-part | 0x8000) then green then blue with an `ori 0x8000`, where gcc 2.6.0
hoists `li v1,-32768` into the beqz frames slot and ORs it at the end; that is
a reassociation tie, not a source shape. */
#ifndef NON_MATCHING
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/temp2", func_80025D4C);
#else
void func_80025D4C(s32 count, u16* pSrc, u16* pSrc2, u16* pDst,
                       s32 redBias, s32 greenBias, s32 blueBias, s32 mode,
                       s32 depth) {
    long d[3];
    s16 red;
    s16 green;
    s16 blue;
    s32 redIn;
    s32 greenIn;
    s32 blueIn;
    s32 average;
    u16 color;

    if (depth >= 0x21) {
        depth = 0x20;
    }
    gte_lddp(depth << 7);
    greenBias <<= 5;
    blueBias <<= 10;
    while (--count != -1) {
        color = *pSrc++;
        switch (mode) {
        case 0:
            redIn = color & 0x1F;
            greenIn = color & 0x3E0;
            blueIn = color & 0x7C00;
            break;
        case 1:
            redIn = (color & 0x1E) >> 1;
            greenIn = (color & 0x3C0) >> 1;
            blueIn = (color & 0x7800) >> 1;
            break;
        case 2:
            redIn = (color & 0x1C) >> 2;
            greenIn = (color & 0x380) >> 2;
            blueIn = (color & 0x7000) >> 2;
            break;
        case 3:
            average = ((color & 0x1F) + ((color & 0x3E0) >> 5) +
                       ((color & 0x7C00) >> 10)) / 3;
            redIn = average;
            greenIn = average << 5;
            blueIn = average << 10;
            break;
        }
        red = redIn + redBias;
        if (red < 0) {
            red = 0;
        }
        green = greenIn + greenBias;
        if (green < 0) {
            green = 0;
        }
        blue = blueIn + blueBias;
        if (blue < 0) {
            blue = 0;
        }
        if (red >= 0x20) {
            red = 0x1F;
        }
        if (green >= 0x3E1) {
            green = 0x3E0;
        }
        if (blue >= 0x7C01) {
            blue = 0x7C00;
        }
        d[0] = (*pSrc2 & 0x1F) - red;
        d[1] = (*pSrc2 & 0x3E0) - green;
        d[2] = (*pSrc2 & 0x7C00) - blue;
        gte_ldlvl(d);
        gte_gpf12();
        gte_stlvl_gpr(d);
        if (color != 0) {
            *pDst = 0x8000 | (red + (((u16*)d)[0] & 0x1F)) |
                    (green + (((u16*)d)[2] & 0x3E0)) |
                    (blue + (((u16*)d)[4] & 0x7C00));
        }
        pSrc2++;
        pDst++;
    }
}
#endif

// The identity scale MATRIX the rotated quad helper starts from and the four
// corner SVECTORs it projects (their z stays at the 0x1000 (1.0) the table is
// initialised with).
extern MATRIX g_GfxIdentityMatrix;
extern SVECTOR g_GfxQuadCorners[];

// Parked at 97.85% (912 bytes = the original's exact size) under this unit's
// preset (XenoGraphicsDiv, gcc 2.7.2-cdk). Everything but the allocator matches:
// the frame (0xA0), every stack slot (geom offset 0x58/0x5C, p/flag 0x60/0x64,
// angle 0x68, old geom screen 0x70), both clamp chains and the uv stores are
// instruction for instruction. What is left:
//  - the saved registers are rotated: retail has the data offset in s5, the loop
//    index in s6, pDirent in s7 and g_GfxQuadCorners's %hi in s4; this body has them
//    one slot lower (s4/s5/s6) with %hi in s7. A cyclic rotation, i.e. an
//    allocator tie, not a source shape.
//  - retail's `i = 0` lands BEFORE the loop's entry branch and its angle store
//    fills that branch's frames slot; here the store fills the count load's frames
//    slot and `i = 0` fills the branch slot.
// Measured and no move: `i = 0` as an explicit statement before the for, the
// for-init moved in/out of the init clause, the angle store before/inside/after
// the if-count guard wrapper, nCount as a separate local for the guard, 2*i vs
// i*2, and a 3-minute permuter run (best 324 vs base 490, no zero). The
// u16 localAngle[2] array and the geom/p/flag pairs declared as long[2] arrays
// are LOAD-BEARING: an 8-byte slot for each is what reproduces retail's frame
// (a plain u16 local is hoisted into a register by loop.c and the function drops
// to 93.45%, and scalars instead of arrays give a 0x98 frame). The `if (count !=
// 0)` wrapper must NOT be there: without it gcc inverts the loop and the entry
// test/init order changes.
//
// ROUND 588: twin_for.py reports no twin. Re-measured 97.85% / 912 / 228 (the
// original's exact size), 44 differing lines, and CLOSED the rotation by
// arithmetic instead of trying spellings. -da/-dl on this body (one container
// compile: `awk` the ";; Function func_80025FA8" section out of the .lreg that
// cc1 -da -dl writes) gives the global-alloc quotient
// floor_log2(refs)*refs/live for every value in the contest and the disposition
// list, and the order is monotone in it: the corners ADDRESS 168 (37 refs / 236
// insns = 0.784) took s2, the pPrims walker 286 (7/116 = 0.121) s3, the record
// OFFSET 285 (7/117 = 0.120) s4, i 107 (7/121 = 0.116) s5, pDirent 95 (7/130 =
// 0.108) s6, the g_GfxQuadCorners %hi 169 (6/238 = 0.050) s7, context 83 s8/fp.
// Retail wants the %hi in s4, i.e. processed THIRD, which needs 169's quotient
// above 0.120: with its refs pinned at 6 (the lui plus the two `sh sym-lohalf`
// stores - retail has exactly those two) that is a live range under 100 insns,
// and 169 is live from the preheader lui to the second `sh` inside the loop, so
// it is 238 in retail's own stream too. The rotation is therefore not a source
// shape at all: any body emitting these 228 instructions ranks the six the same
// way. STOP re-briefing this as a twin/rotation candidate.
// Measured this round, all at the same frame: guard `if (count != 0)` around the
// for = 96.09% / 932 / 233 (gcc does NOT merge its test with the loop's, so the
// entry `lh/beqz` is emitted twice); guard around a one-iteration-shaped
// `do {} while (i != count)` = 97.12% / 916 / 229, and that one DOES reach
// retail's preheader order - the angle store moves into the block after the
// entry test - but the entry test's delay slot then takes `i = 0` where retail
// has the store, which is the extra instruction. So both halves of the
// preheader residual are one trade that costs a byte, not a spelling. Still
// unmeasured on this body: retail materialises the 0xFFF mask constant
// (`addiu v0,zero,0xC00`) BEFORE the four corner lhu's while this body emits it
// after the `andi`, and the corner-fill temps land in a1/a2 here against retail's
// a2/a3 (local-alloc, downstream of the same rotation).
// Draws each record of the dirent as a rotated, scaled textured quad: builds a
// rotation/scale matrix, projects the record rectangle's corners through it with
// the geometry offset swapped for (x, y) for the duration, then writes the uv
// rectangle. A quad that ends up mirrored loses its first texel column (and row)
// so the neighbouring texel is not sampled, and a quarter turn loses one column
// unconditionally.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/temp2", func_80025FA8);
#else
s32 func_80025FA8(MenuResourceDirectory* dir, u32 index, POLY_FT4* pPrims,
                  s32 context, s16 x, s16 y, s16 scaleX, s16 scaleY,
                  s16 angle) {
    MATRIX matrix;
    long scale[3];
    long oldGeomOffset[2];
    long pFlag[2];
    long oldGeomScreen;
    u16 localAngle[2];
    MenuResourceDirentTextureMetadata* pDirent;
    MenuResourceTextureMetadata* pData;
    POLY_FT4* pPrim;
    s32 nAngle;
    s32 nLeft;
    s32 nTop;
    s32 nRight;
    s32 nBottom;
    u16 u;
    u16 v;
    s32 width;
    s32 height;
    s32 i;

    matrix = g_GfxIdentityMatrix;
    scale[0] = scaleX;
    scale[1] = scaleY;
    scale[2] = 0x1000;
    PushMatrix();
    ScaleMatrixL(&matrix, (VECTOR*)scale);
    RotMatrixZ(angle, &matrix);
    ReadGeomOffset(&oldGeomOffset[0], &oldGeomOffset[1]);
    oldGeomScreen = ReadGeomScreen();
    SetGeomOffset(x, y);
    SetGeomScreen(0x1000);
    SetRotMatrix(&matrix);
    SetTransMatrix(&matrix);

    pDirent = (MenuResourceDirentTextureMetadata*)(dir->offsets[index] + (unsigned)dir);
    i = 0;
    localAngle[0] = angle;
    for (; i != pDirent->count; i++) {
            pPrim = pPrims + i * 2 + context;
            pData = &pDirent->data[i];

            SetPolyFT4(pPrim);
            SetSemiTrans(pPrim, 0);
            SetShadeTex(pPrim, 1);
            pPrim->tpage = GetTPage(pData->texPageId, 0, (s16)pData->texPageX,
                                    pData->texPageY);
            pPrim->clut = GetClut(pData->clutX, pData->clutY);

            nRight = pData->width;
            nBottom = pData->height;
            nLeft = pData->x;
            nTop = (u16)pData->y;
            if (!pData->flipX) {
                g_GfxQuadCorners[0].vx = nLeft;
                g_GfxQuadCorners[1].vx = nLeft + nRight;
                g_GfxQuadCorners[2].vx = nLeft + nRight;
                g_GfxQuadCorners[3].vx = nLeft;
            } else {
                g_GfxQuadCorners[0].vx = nLeft + nRight;
                g_GfxQuadCorners[1].vx = nLeft;
                g_GfxQuadCorners[2].vx = nLeft;
                g_GfxQuadCorners[3].vx = nLeft + nRight;
            }
            if (!pData->flipY) {
                g_GfxQuadCorners[2].vy = nTop + nBottom;
                g_GfxQuadCorners[3].vy = nTop + nBottom;
                g_GfxQuadCorners[0].vy = nTop;
                g_GfxQuadCorners[1].vy = nTop;
            } else {
                g_GfxQuadCorners[2].vy = nTop;
                g_GfxQuadCorners[3].vy = nTop;
                g_GfxQuadCorners[0].vy = nTop + nBottom;
                g_GfxQuadCorners[1].vy = nTop + nBottom;
            }
            RotTransPers4(&g_GfxQuadCorners[0], &g_GfxQuadCorners[1], &g_GfxQuadCorners[2],
                          &g_GfxQuadCorners[3], (long*)&pPrim->x0, (long*)&pPrim->x1,
                          (long*)&pPrim->x3, (long*)&pPrim->x2, &pFlag[0], &pFlag[1]);

            u = pData->u;
            v = (u16)pData->v;
            width = pData->width;
            height = pData->height;
            nAngle = localAngle[0] & 0xFFF;
            if (nAngle == 0xC00) {
                u = u - 1;
            }
            if (nAngle == 0) {
                if (pPrim->x3 < pPrim->x0) {
                    u = u - 1;
                    if ((s16)u < 0) {
                        u = 0;
                        width = width - 1;
                    }
                }
                if (pPrim->y3 < pPrim->y0) {
                    v = v - 1;
                    if ((s16)v < 0) {
                        v = 0;
                        height = height - 1;
                    }
                }
            }

            pPrim->u0 = u;
            pPrim->v0 = v;
            pPrim->u1 = u + width;
            pPrim->v1 = v;
            pPrim->u2 = u;
            pPrim->v2 = v + height;
            pPrim->u3 = u + width;
            pPrim->v3 = v + height;
    }

    SetGeomOffset(oldGeomOffset[0], oldGeomOffset[1]);
    SetGeomScreen(oldGeomScreen);
    PopMatrix();
    return pDirent->count;
}
#endif

void ResourceHelperGetTexCoords(MenuResourceDirectory *dir, u32 index,
                   s32* outDirentCount,
                   s32* outtexPageId,
                   s32* outClutX, s32* outClutY, s32* outTexPageX, s32* outTexPageY) {
    int texPageX_lsb, u_shifted;
    MenuResourceDirentTextureMetadata *dirent;
    MenuResourceTextureMetadata *data;
    dirent = (MenuResourceDirentTextureMetadata *)(dir->offsets[index] + (unsigned) dir);
    data = &dirent->data[0];

    *outDirentCount = dirent->count;

    u_shifted = data->u << 0x10;
    if (data->texPageId != 0) {
        texPageX_lsb = u_shifted >> 0x12;
    } else {
        texPageX_lsb = u_shifted >> 0x14;
    }
    *outtexPageId = data->texPageId;
    *outClutX = data->clutX;
    *outClutY = data->clutY;
    *outTexPageX = (s16) (data->texPageX & 0xFFC0) + texPageX_lsb;
    *outTexPageY = (s16) (data->texPageY & 0xFF00) + data->v;
}

// Round 530 re-measured: 81.59% / 816 bytes / 204 insns against retail's 888 / 222, frame 0x60 against retail's 0x70. Named cause, read off retail's stream: retail carries SEVEN quotient pseudos - nY, nWidth and nHeight are each kept as an original plus a working copy (addu s7,fp,zero / addu s3,s6,zero / addu s2,s5,zero, the copy taken eagerly, then the mirror arm negates into the copy: negu s7,fp, negu s3,s6, negu s2,s5) and nX is read back as a u16 from a spilled s32 - so all nine s/fp registers go to deltas and pointers and scaleVal (0x38), the x quotient (0x3C), the record offset (0x40), the pPrim walker (0x44), i (0x34) and context (0x7C) are all stack resident. This shape has three values fewer live, so gcc keeps scaleVal/offset/pPrims in s6/s7/s8, emits no copy at all and the frame comes out 0x60; the 18 missing instructions are exactly those copies plus the spill/reload traffic they force. Before that: the corner fills, both clamps, the uv stores and the negation blocks are instruction-for-instruction. Tried and dead: masked scaleVal local, (u16) truncations of the quotients, gcc 2.6.0 (75.89), gcc 2.7.2 (76.39), -O3, -G0, aspsx.
// Signature is fixed by the callers (shop_menu, member_change_menu,
// gear_shop_menu): (dir, index, pPrims, context, x, y, scale, mirrorX,
// mirrorY), mirrorY=1 for the bottom scroll-bar ornament.
// Round 557: 81.59 -> 83.23% / 836 bytes / 209 insns (retail 888 / 222, frame 104 against retail's 112) by PORTING RETAIL'S OWN SHAPE from the .s: four shadow values (u16 dX, s32 dY, s32 dWidth, s32 dHeight) copied at each quotient's def (dX = nX; dY = nY; dWidth = nWidth; dHeight = nHeight;) with the mirror arms negating the ORIGINALS into the shadows (dWidth = -nWidth; dX = -nX; / dY = -nY; dHeight = -nHeight;) and the fill reading only the shadows - retail's stream has exactly that (addu s7,fp,zero / addu s3,s6,zero in the bgez delay slots, lhu s4,0x3C(sp) for dX, addu s2,s5,zero in the SetPolyFT4 slot, then negu s3,s6 / negu s4,t0 / negu s7,fp / negu s2,s5, and the corner fill uses s4/s3/s7/s2 while the originals stay live only for the negu). So the note's 'seven quotient pseudos' reading is confirmed and costs 12 of the 13 missing instructions. WHAT IS STILL MISSING (next lane's first move, named): retail WALKS BOTH POINTERS instead of indexing - it keeps pDirent->data in 0x3C? no: i in 0x34(sp), a record-byte offset in 0x40(sp) incremented by 28 (addiu t0,t0,28) and the quad walker in 0x44(sp) incremented by 80 (2 * sizeof(POLY_FT4)), plus scaleVal in 0x38(sp) and context in 0x44/0x68 - i.e. the source is 'pData = pDirent->data; pPrim = pPrims + context; for (i = 0; i != pDirent->count; i++) { ... pData++; pPrim += 2; }' and NOT 'pData = &pDirent->data[i]; pPrim = pPrims + i * 2 + context;' (our body re-derives both from i, so it needs the sll/addu multiply chain retail does not have). Rewriting the loop to pointer-walk is the next 13 instructions.
// Round 632: MEASURED AND REFUTED that pointer-walk theory: 'pData = pDirent->data; pPrim = pPrims + context;'
// with pData++ / pPrim += 2 at the end of the body scores 76.09% / 836 bytes / 209 insns (worse than the
// indexed 83.23%), because gcc folds the walk base into the load displacements (lh v0,-19(s1)) and keeps the
// frame at 104. The indexed body is the right source: retail's 0x40(sp) slot is initialised to the LITERAL 4
// (= offsetof(data)) and added to pDirent at the top of EVERY iteration (addu s1,pDirent,offset), which is a
// strength-reduced 'n = 4 + 28*i' biv, not a walked pointer (a pData++ walk would spill pDirent+4, an addu,
// not the constant 4). So the 13 missing instructions are unreachable from the C: retail's global-alloc saturates
// all nine callee-saved registers with pData, pPrim and the SEVEN quotient/shadow pseudos (nX spilled to 0x3C
// and read back with lhu for dX), while ours folds the three plain s32 shadows (dY, dWidth, dHeight) into their
// originals (negu s4,s4 / negu s2,s2 / negu s3,s3) and spends the freed registers on scaleVal (s7) and the
// i*28 offset biv (s8). Only dX survives as a pseudo in ours because its copy is a u16 truncation; the other
// three copies are pure s32 moves that copy-prop deletes, and no source spelling makes gcc 2.7.2 keep them
// (they are dead after the negu by retail's own stream).
// Round 641: 83.23 -> 99.83% / 888 bytes / 222 insns (retail 888 / 222), 36 differing lines, from TWO type facts read off retail's stream:
// (1) the other three shadows are u16 too (u16 dY, dWidth, dHeight next to the u16 dX). With s32 shadows gcc copy-props each copy away and negates in place (negu s4,s4), spending the freed registers on scaleVal and the i*28 biv; as u16 every copy is a real truncation that survives into the fill, which is retail's addu s7,fp,zero / s3,s6,zero / s2,s5,zero. 83.23 -> 95.68 / 884 bytes / 221 insns.
// (2) there is NO scaleVal local: the four products use the u16 'scale' PARAMETER directly, so its zero-extension is emitted once in the preheader and spilled (andi v1,v1,0xffff then sw v1,0x38(sp)), which is retail's stream. Writing 'scaleVal = scale & 0xFFFF' folds the mask away (no andi, one instruction / 4 bytes short); 's32 scaleVal = scale;' is byte-identical to that folded version. 95.68 -> 99.83 / 888 / 222.
// Residual is ONLY the stack-slot numbering of the five spilled pseudos: retail i=0x34, scale=0x38, nX=0x3C, record offset=0x40, pPrims=0x44; ours nX=0x34, i=0x38, scale=0x3C, pPrims=0x40, offset=0x44. Every instruction, operand and neighbour is otherwise identical, and the slot numbers are immediate fields, so check_bin cannot pass until they agree. gcc 2.7.2 assigns spill slots in allocno PRIORITY order, not declaration order: permuter 3 min / 1125 iterations / base=30 best=30 found nothing.
// Round 642: 99.83 -> 99.90% / 888 bytes / 222 insns = retail's exact size and count, 24 differing lines (was 36).
// THE PARK'S "spill slots follow allocno priority, not source order" IS WRONG - SOURCE STATEMENT ORDER DOES MOVE THE SLOT NUMBERS.
// One edit: in the loop body put the pPrim expression BEFORE the pData one (pPrim = pPrims + i*2 + context; then pData = &pDirent->data[i];).
// That flipped the two biv slots from ours (pPrims 0x40, offset 0x44) to retail's (offset 0x40, pPrims 0x44) and took the diff 36 -> 24 lines.
// Residual now: a 3-cycle of the remaining spilled pseudos - retail i=0x34, scale=0x38, nX=0x3C; ours nX=0x34, i=0x38, scale=0x3C (all operands otherwise identical) -
// plus one scheduler line in the entry block: retail emits lhu t1,132(sp) (y) before lhu v1,136(sp) (scale), ours swaps them (the two assign_parms stack-arg loads; the rest
// of that block is instruction-identical, including sw zero,52 first).
// Mechanism to attack next: the slot order tracks the point each value is DEFINED in the source (nX is created by the first division in the loop body, scale's zero-extension
// by that same first mult, i=0 in the declaration), so move those three definitions, not the declarations: e.g. give i its initial value inside the loop preheader, or take
// the scale truncation out of the division expression, and re-measure which slot moves. Already dead, do not repeat: permuter 3 min base=30 best=30 on the 36-line body;
// gcc-2.6.0 86.06, cdk -O3 97.55, -G0 does not compile; u16/s32 spellings of the shadows and of x0/x1; one-iteration do-while preheader (94.97).
// Round 658 re-measured the live (un-parked) body: 99.90% / 888 bytes / 222 insns = retail's exact size and count, 24 differing lines. NOTE the 97.55% notes below are STALE (they claim retail is 688 bytes / 172 insns; expected/asm says 888 / 222) - this body is the reference.
// Residual 1: the slot order among the three spilled pseudos {i, scale, nX} - retail i=0x34, scale=0x38, nX=0x3C; ours nX=0x34, i=0x38, scale=0x3C. The six 4-byte spill slots 0x30..0x44 are pDirent, then these three, then offset(0x40)/pPrims(0x44) - the last two are retail's and stay put. Every other instruction, register and displacement is retail's.
// The assignment is NOT stream order (the three stores already come out i, scale, nX as retail has them) and NOT declaration order (i is the last declaration but sits in the middle). Measured this round, all dead: 's32 i;' + 'for (i = 0; ...)' is slot-identical (nX/i/scale unchanged) at 98.93%; 's32 i = 0;' declared FIRST (before localX) turns i into an EXPAND-TIME local at 16(sp), pushes every later slot AND the four u16/u8 locals up by 8 and gives a 0x78 frame against retail's 0x70 (so the four locals of 0x10..0x28 + a first-declared i are the expand-time group and declaration order owns THOSE slots; the three in question are reload spills); permuter 3 min / 743 iterations from this body: base=10 best=10, nothing.
// Residual 2: one sched1 swap in the entry block - retail loads y (lhu t1,132(sp)) before scale (lhu v1,136(sp)), ours the reverse; the rest of that block is instruction-identical.
// Round 751: 99.90% / 888 bytes / 222 insns = retail's exact size and count, 24 differing lines. Permuter, 15 min / 4460 iterations, from THIS body: PERMUTER_NONE base=10 best=10 (third run on it - two earlier 3-minute runs were base=30 and base=10), so the residual is closed for any spelling that keeps retail's instruction stream. A second, independent 20-minute run (-j 2, 7491 iterations) from the same body also read base=10 best=10, so the residual is closed for every spelling the permuter reaches.
// Residual 1, named with the dump quoted: a 3-cycle of SPILL SLOTS among the three spilled pseudos {i, scale, nX}. Retail i=0x34, scale=0x38, nX=0x3C; ours nX=0x34, i=0x38, scale=0x3C. cc1 -da -dl -dg on the unit's own .i (gcc-2.7.2-cdk -O2 -G8) reads '30 regs to allocate: 166 154 160 100 148 99 108 109 110 107 105 104 103 111 106 112 ...' with dispositions 99 in 17, 100 in 16, 102 in 30, 103 in 22, 104 in 21, 105 in 20, 106 in 23, 107 in 19, 108 in 18 - the callee-saved map is retail's exactly, only the reload spill slots disagree. The order our body produces is the DECLARATION order of the declared values (nX is declared above i, hence nX=0x34, i=0x38) plus the u16 scale zero-extension last, because that pseudo is created by the first mult inside the loop body. Retail's order needs scale's value to be a DECLARED local ordered between i and nX. Measured dead: i declared first (i becomes an expand-time slot at 0x10 and the frame 0x78 against retail's 0x70). Still untested, the one route this reading names: a u16 scaleLocal declared between i and nX, used in the four mults - it should join the expand-time group at 0x10..0x28, so measure whether it shifts the four u16/u8 locals before believing it.
// Residual 2: one sched1 swap in the entry block - retail loads y (lhu t1,132(sp)) before scale (lhu v1,136(sp)), ours the reverse; see the round 734 note below for why reorg then also puts localY's store in the beqz slot.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/temp2", func_800263E4);
#else
s32 func_800263E4(MenuResourceDirectory* dir, u32 index, POLY_FT4* pPrims,
                  s32 context, u16 x, u16 y, u16 scale, u8 mirrorX, u8 mirrorY) {
    u16 localX = x;
    u16 localY = y;
    u8 mirrorLocalX = mirrorX;
    u8 mirrorLocalY = mirrorY;
    MenuResourceDirentTextureMetadata* pDirent;
    MenuResourceTextureMetadata* pData;
    POLY_FT4* pPrim;
    s32 nX;
    s32 nY;
    s32 nWidth;
    s32 nHeight;
    u16 dX;
    u16 dY;
    u16 dWidth;
    u16 dHeight;
    u16 u;
    u16 v;
    u16 width;
    u16 height;
    u16 x0;
    u16 x1;
    u16 y0;
    u16 y1;
    s32 i = 0;

    pDirent = (MenuResourceDirentTextureMetadata*)(dir->offsets[index] + (unsigned)dir);
    if (pDirent->count != 0) {
        for (; i != pDirent->count; i++) {
            pPrim = pPrims + i * 2 + context;
            pData = &pDirent->data[i];

            nX = (s16)pData->x * scale / 4096;
            dX = nX;
            nY = (s16)pData->y * scale / 4096;
            dY = nY;
            nWidth = (s16)pData->width * scale / 4096;
            dWidth = nWidth;
            nHeight = (s16)pData->height * scale / 4096;
            dHeight = nHeight;

            SetPolyFT4(pPrim);
            SetSemiTrans(pPrim, 0);
            SetShadeTex(pPrim, 1);
            pPrim->tpage = GetTPage(pData->texPageId, 0, (s16)pData->texPageX,
                                    pData->texPageY);
            pPrim->clut = GetClut(pData->clutX, pData->clutY);

            if (mirrorLocalX) {
                dWidth = -nWidth;
                dX = -nX;
            }
            if (mirrorLocalY) {
                dY = -nY;
                dHeight = -nHeight;
            }

            u = pData->u;
            v = pData->v;
            width = pData->width;
            height = pData->height;

            if (!pData->flipX) {
                x0 = localX + dX;
                x1 = dWidth + x0;
                pPrim->x0 = x0;
                pPrim->x1 = x1;
                pPrim->x2 = x0;
                pPrim->x3 = x1;
            } else {
                x1 = localX + dX;
                x0 = dWidth + x1;
                pPrim->x0 = x0;
                pPrim->x1 = x1;
                pPrim->x2 = x0;
                pPrim->x3 = x1;
            }

            if (!pData->flipY) {
                y0 = localY + dY;
                y1 = dHeight + y0;
                pPrim->y0 = y0;
                pPrim->y1 = y0;
                pPrim->y2 = y1;
                pPrim->y3 = y1;
            } else {
                y1 = localY + dY;
                y0 = dHeight + y1;
                pPrim->y0 = y0;
                pPrim->y1 = y0;
                pPrim->y2 = y1;
                pPrim->y3 = y1;
            }

            if (pPrim->x3 < pPrim->x0) {
                u = u - 1;
                if ((s16)u < 0) {
                    u = 0;
                    width = width - 1;
                }
            }
            if (pPrim->y3 < pPrim->y0) {
                v = v - 1;
                if ((s16)v < 0) {
                    v = 0;
                    height = height - 1;
                }
            }

            pPrim->u0 = u;
            pPrim->v0 = v;
            pPrim->u1 = u + width;
            pPrim->v1 = v;
            pPrim->u2 = u;
            pPrim->v2 = v + height;
            pPrim->u3 = u + width;
            pPrim->v3 = v + height;
        }
    }
    return pDirent->count;
}
#endif













// Best 97.55% (688 bytes = retail's, 172 insns = retail's). Residual is allocator + scheduler only:
// - head: gcc hoists the lhu of scale to the top of the prologue and puts the localY store (sh t1,24(sp)) in the beqz delay slot where retail has a nop (retail loads scale just before the beqz, after the dirent count lh).
// - the four finite-division temporaries: retail mflo lands in v1/a1/v1/v0, ours in a0/v1/a0/v0 (same sra/srl choice, so the types are right: nX s32, nY u16, nWidth s32, nHeight u16).
// - addu operand order on x1/x0 only: retail addu v1,s2,v0 (nWidth first), ours (v0,s2), even with the C written nWidth + x0. The y pair is exact after writing nHeight + y0.
// Fixed this round (92.96 -> 97.55): v-- instead of v = pData->v - 1 (the s16 reload cost 2 insns; in-place keeps the lhu), and nWidth/nHeight as the LEFT operand of x1/y1/x0/y0, which fixed both y adds.
// Tried and worse: s32 x0/x1 locals (97.26, 54 diff lines); x0 + nWidth (no change).
// Round 499 re-measured the parked body: 97.55% / 688 bytes / 172 insns, 34 differing lines - current.
// New measurement: a one-iteration do while between the pDirent store and the count test makes the
// preheader WORSE (94.97% / 692 / 173 insns, 55 differing lines) because sched1 then hoists the scale
// lhu and the x lhu above the whole prologue. The head residual is one block's schedule: the
// prologue, the localX/localY stores, the pDirent store, the count load, the scale load and the
// beqz are a single basic block, so sched1 may order them freely and it picks the top for the scale.
// Round 486: moving the `localY = y` copy to just after the pDirent statement is byte-identical
// (same 97.55, same stream) - gcc defers that store into the beqz delay slot wherever it is written,
// and the hoisted `lhu v1,104(sp)` of scale always lands at the top of the preheader, so the
// preheader shape is a loop.c reorg artifact, not a source order.
// Permuter, 3 min, 1317 iterations from this body: base 420 best 325, all candidates are declaration noise (new_var2 = (s16)pData->height, new_var = pPrim) - no lead.
// Round 557 re-measured the parked body unchanged (97.55% / 688 bytes / 172 insns, 34 differing lines) and
// closed the last spelling and preset legs: `x1 = x0 + nWidth;` is byte-identical (same 97.55 / 34 lines, it
// only moves the mirrored addu into the flipX arm), and try_flags reads gcc-2.6.0 86.06, cdk -O3 97.55, and
// cdk -G0 does not compile this unit - so the preset is right and the three residuals are ties, not shapes.
// Best 97.55% (688 bytes = retail's, 172 insns = retail's, 34 differing lines).
// Three residuals, all ties, none reachable from the declarator or the operand order:
// (1) head: the loop-invariant 'lhu v1,104(sp)' of scale sits at position 2 in our preheader
//     where retail has it at position 10 (after 'lh v0,0(v0)' of the count), and our localY
//     store lands in the beqz delay slot where retail has a nop. One basic block, so sched1
//     orders it; moving the u16 localY copy anywhere in the source is byte-identical.
// (2) mflo hand-out: retail v1/a1/v1/v0 for the four quotients, ours a0/v1/a0/v0 (same sra/srl
//     choice, so the types are right: nX s32, nY u16, nWidth s32, nHeight u16).
// (3) x1: retail 'addu v1,s2,v0' and 'addu a0,s2,v1' (nWidth first) in both flip arms, ours
//     mirror them. The y pair is exact.
// Round 605 measured TWO new negatives on the parked body (u16 x0/x1):
//   - nWidth declared u32: byte-identical (97.55, 34 lines) - the width operand's type is not
//     what canonicalises the plus.
//   - x0/x1 declared s32: ALSO byte-identical (97.55, 34 lines); the note's older 's32 x0/x1 =
//     97.26 / 54 lines' was measured on a different body and is stale. So neither x0/x1's type
//     nor writing x0 + nWidth instead of nWidth + x0 moves the operand order: gcc swaps at tree
//     level whatever the source says.
//   - lever.py addu levers (embedded assignment, pointer-local base, giv-first) all describe a
//     POINTER plus an offset; this residual is a sum of two SSA ints used by 'sh', and none of
//     them names a spelling for it.
// Already measured by earlier rounds (do not repeat): s32 x0/x1 on the older body 97.26;
// one-iteration do-while before the count test 94.97 (sched1 hoists scale even higher);
// localY assignment moved after the pDirent store, byte-identical; x1 = x0 + nWidth,
// byte-identical; gcc-2.6.0 86.06, cdk -O3 97.55, cdk -G0 does not compile this unit (preset
// right); permuter 3 min / 1317 iters base 420 best 325, declaration noise only.
// Round 641 re-measured unchanged: 97.55% / 688 bytes / 172 insns (retail 688 / 172), 34 differing lines. DECISIVE new fact: this unit's cc1 has -fschedule-insns AND -fschedule-insns2 ENABLED (its own 'options enabled' header in build/src/slus_006.64/system/temp2.c.s), so the entry block's order is the scheduler's, not the source's - residual (1), the hoisted 'lhu v1,104(sp)' of scale at position 2 instead of just before the beqz plus the localY store in the delay slot, is NOT reachable by reordering statements (every spelling tried so far is byte-identical, as expected). Residuals (2) mflo handout a0/v1/a0/v0 against retail's v1/a1/v1/v0 and (3) the mirrored addu operand order on x1/x0 are global-alloc and tree-canonicalisation ties. Body, types and byte count are retail's; only registers and schedule differ.
// Round 643 re-measured 97.55% / 688 / 172 / 34 lines and closed the declaration-order leg, the last one left open: reversing the
// four quotient declarations (u16 nHeight; s32 nWidth; u16 nY; s32 nX;) with the assignments untouched is BYTE-IDENTICAL, so
// the mflo hand-out is global alloc's, not the declarator list's. Park is closed - the body is retail's byte for byte.
// Round 694 (redo lane): re-measured 97.55% / 688 bytes / 172 insns (retail 688 / 172), 34 differing lines - unchanged, so
// the note is not stale and the residuals are still (1) the preheader schedule (scale lhu at position 2, localY store in the beqz
// delay slot against retail's nop), (2) the mflo hand-out a0/v1/a0/v0 against retail's v1/a1/v1/v0, (3) the mirrored addu on x1/x0.
// Re-confirmed the preset leg first hand rather than on the note's testimony: try_flags.sh on this unit gives gcc-2.6.0 86.06
// against 97.55 under the unit's cdk preset, so the preset is right and this is not a PRESET_260 case.
// No new spelling leg left: the note above already measures the declaration order (byte-identical), x0 + nWidth (byte-identical),
// the u32/u16/s32 forms of nWidth and x0/x1 (byte-identical), the localY move (byte-identical), the do-while barrier (worse, 94.97)
// and one 3-minute permuter run (base 420 best 325, declaration noise only). Below the 99% permuter threshold, so no second run.
// Round 734 re-measured unchanged: 97.55% / 688 bytes / 172 insns (retail 688 / 172), 34 differing lines, and added the plain-2.7.2
// leg the note was missing: try_flags gcc-2.7.2-psx on this body is 91.00, so the unit's cdk preset is the closer of the two and
// this is not a PRESET case either. The two head deltas have ONE cause, not two: sched1 materialises the scale `lhu` at position 3
// instead of just before the `beqz`, and because mips.md's branch-delay `define_delay` excludes loads, reorg then fills the delay
// slot with the freed `sh t1,24(sp)` of localY (retail's slot is a nop and its `lhu` fills the `lh` load-delay slot instead). No
// source order moves a load within one basic block under -fschedule-insns, and the mflo hand-out and the x1 addu order are the
// downstream register/combine choices of that same stream.
// Park closed: the body is retail's byte for byte; only the scheduler's preheader order and two register hand-outs differ.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/temp2", func_8002675C);
#else
s32 func_8002675C(MenuResourceDirectory* dir, u32 index, POLY_FT4* pPrims,
                  s32 context, u16 x, u16 y, u16 scale) {
    u16 localX = x;
    u16 localY = y;
    MenuResourceDirentTextureMetadata* pDirent;
    MenuResourceTextureMetadata* pData;
    POLY_FT4* pPrim;
    s32 nX;
    u16 nY;
    s32 nWidth;
    u16 nHeight;
    u16 u;
    u16 v;
    u16 width;
    u16 height;
    u16 x0;
    u16 x1;
    u16 y0;
    u16 y1;
    s32 i = 0;

    pDirent = (MenuResourceDirentTextureMetadata*)(dir->offsets[index] + (unsigned)dir);
    if (pDirent->count != 0) {
        for (; i != pDirent->count; i++) {
            pPrim = pPrims + i * 2 + context;
            pData = &pDirent->data[i];

            nX = (s16)pData->x * scale / 4096;
            nY = (s16)pData->y * scale / 4096;
            nWidth = (s16)pData->width * scale / 4096;
            nHeight = (s16)pData->height * scale / 4096;

            SetPolyFT4(pPrim);
            SetSemiTrans(pPrim, 0);
            SetShadeTex(pPrim, 1);
            pPrim->tpage = GetTPage(pData->texPageId, 0, (s16)pData->texPageX,
                                    pData->texPageY);
            pPrim->clut = GetClut(pData->clutX, pData->clutY);

            u = pData->u;
            v = (u16)pData->v;
            width = pData->width;
            height = pData->height;
            if (!pData->flipX) {
                x0 = localX + nX;
                x1 = nWidth + x0;
                pPrim->x0 = x0;
                pPrim->x1 = x1;
                pPrim->x2 = x0;
                pPrim->x3 = x1;
            } else {
                u = pData->u - 1;
                x1 = localX + nX;
                x0 = nWidth + x1;
                pPrim->x0 = x0;
                pPrim->x1 = x1;
                pPrim->x2 = x0;
                pPrim->x3 = x1;
                if ((s16)u < 0) {
                    u = 0;
                    width = width - 1;
                }
            }

            if (!pData->flipY) {
                y0 = localY + nY;
                y1 = nHeight + y0;
                pPrim->y0 = y0;
                pPrim->y1 = y0;
                pPrim->y2 = y1;
                pPrim->y3 = y1;
            } else {
                v--;
                y1 = localY + nY;
                y0 = nHeight + y1;
                pPrim->y0 = y0;
                pPrim->y1 = y0;
                pPrim->y2 = y1;
                pPrim->y3 = y1;
                if ((s16)v < 0) {
                    v = 0;
                    height = height - 1;
                }
            }

            pPrim->u0 = u;
            pPrim->v0 = v;
            pPrim->u1 = u + width;
            pPrim->v1 = v;
            pPrim->u2 = u;
            pPrim->v2 = v + height;
            pPrim->u3 = u + width;
            pPrim->v3 = v + height;
        }
    }
    return pDirent->count;
}
#endif










// Builds one SPRT per record of the dirent into pSprites, two sprites per
// record (one per render context), and the DR_MODE that follows them.
// Returns the record count plus one, the number of 2-sprite slots written.
// i must be initialised at its declaration and the tail indexes with `i << 1`:
// both are what make gcc 2.7.2-cdk emit the original's block order.
s32 ResourceHelperBuildSprites(MenuResourceDirectory* dir, u32 index, SPRT* pSprites,
                  int context, u16 x, u16 y) {
    MenuResourceDirentTextureMetadata* pDirent;
    SPRT* pPrim;
    MenuResourceTextureMetadata* pData;
    u16 x0;
    u16 y0;
    u16 u0;
    u16 v0;
    u16 w;
    u16 h;
    int i = 0;

    pDirent = (MenuResourceDirentTextureMetadata*)(dir->offsets[index] + (unsigned)dir);
    if (pDirent->count) {
        for (; i != pDirent->count; i++) {
            pPrim = pSprites + i * 2 + context;
            pData = &pDirent->data[i];
            SetSprt(pPrim);
            pPrim->clut = GetClut(pData->clutX, pData->clutY);
            SetSemiTrans(pPrim, 0);
            SetShadeTex(pPrim, 1);
            x0 = x + pData->x;
            y0 = y + pData->y;
            u0 = pData->u;
            v0 = pData->v;
            w = pData->width;
            h = pData->height;
            pPrim->x0 = x0;
            pPrim->y0 = y0;
            pPrim->u0 = u0;
            pPrim->v0 = v0;
            pPrim->w = w;
            pPrim->h = h;
        }
    }
    pData = &pDirent->data[0];
    SetDrawMode((DR_MODE*)(pSprites + (i << 1) + context), 0, 0,
                GetTPage(pData->texPageId, 0, (s16)pData->texPageX, pData->texPageY) & 0xFFFF,
                NULL);
    return pDirent->count + 1;
}

void ResourceHelperNoOp(void) {
}
