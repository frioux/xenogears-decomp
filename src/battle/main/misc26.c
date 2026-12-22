#include "common.h"
#include "psyq/libgte.h"
#include "psyq/libgpu.h"
#include "psyq/inline_c.h"
#include "system/temp_stack.h"

// A timer work-list entry is stepped twice per frame, so an ease handed a frame
// count runs twice that many steps.
#define BATTLE_TIMER_STEPS_PER_FRAME 2
// The quad a screen fade draws covers the 320x240 frame.
#define BATTLE_SCREEN_WIDTH 320
#define BATTLE_SCREEN_HEIGHT 240
// The work-buffer room a screen fade claims before drawing its quad and mode,
// more than the two packets take.
#define BATTLE_FADE_QUAD_WORK_SIZE 80
// BattleModelFrame.flags: the part scales of this frame are already applied.
#define BATTLE_MODEL_FLAG_PARTS_SCALED 0x8000

// WorkListEntry of include/system/animation.h; an overlay unit cannot include
// that header (it holds tentative definitions of main-exe globals), so the
// layout is repeated here.
typedef struct WorkListEntry {
    /* 0x00 */ void *unk0;
    /* 0x04 */ void *unk4;
    /* 0x08 */ void (*onTriggerCallback)(void *pTask);
    /* 0x0C */ void (*onFreeCallback)(void *pTask);
    /* 0x10 */ u32 unk10;
    /* 0x14 */ u32 unk14;
    /* 0x18 */ struct WorkListEntry *pNext;
} WorkListEntry; // Size: 0x1C

// One frame of a battle model, as BattleGetFrame hands it out: a header of
// self-relative (offset, count) pairs into the same allocation, then the flags
// word that records whether the part scales are already applied.
typedef struct {
    /* 0x00 */ s32 partsOffset; // byte offset of the part array, from here
    /* 0x04 */ s32 partCount;
    /* 0x08 */ s32 normalsOffset; // byte offset of the part normal table, from here
    /* 0x0C */ u32 unkC;
    /* 0x10 */ s32 primsOffset; // byte offset of the primitive packet array
    /* 0x14 */ s32 primCount;
    /* 0x18 */ u32 flags; // BATTLE_MODEL_FLAG_PARTS_SCALED once the scales are applied
} BattleModelFrame; // Size: 0x1C

// A three-component scale as the timed scale task keeps it: signed, because the
// scale it eases to can be negative and the step subtracts one from the other.
typedef struct {
    /* 0x0 */ s16 vx;
    /* 0x2 */ s16 vy;
    /* 0x4 */ s16 vz;
    /* 0x6 */ s16 pad6;
} BattleScaleVector; // Size: 0x8

// The scale-easing timer task: a timer work-list entry, then the scale it eases
// and the countdown driving the ease.
typedef struct {
    /* 0x00 */ WorkListEntry entry;
    /* 0x1C */ BattleScaleVector current; // scale the task is at right now
    /* 0x24 */ BattleScaleVector start; // scale the ease started from
    /* 0x2C */ BattleScaleVector target; // scale the ease ends at
    /* 0x34 */ s32 frame; // frames elapsed
    /* 0x38 */ s32 framesLeft; // frames left in the ease
    /* 0x3C */ s32 halfLength; // half the ease length, the divisor for each step
} BattleScaleTask; // Size: 0x40

// The screen fade drawn over the battle: a timer entry (0x00) that steps the
// colour and a draw entry (0x1C) that emits the quad, then the two ends of the
// fade and the colour it is at on this frame. g_BattleOwnedScreenFadeTask and g_BattleStaticScreenFadeTask are the
// two static ones, which is where the size comes from.
typedef struct {
    /* 0x00 */ WorkListEntry timerEntry;
    /* 0x1C */ WorkListEntry drawEntry;
    /* 0x38 */ s32 length; // twice the frame count the fade was given
    /* 0x3C */ s32 timer; // counts the length down
    /* 0x40 */ u8 unk40;
    /* 0x41 */ u8 abr; // semi-transparency mode handed to GetTPage
    /* 0x42 */ u8 targetR;
    /* 0x43 */ u8 targetG;
    /* 0x44 */ u8 targetB;
    /* 0x45 */ u8 startR;
    /* 0x46 */ u8 startG;
    /* 0x47 */ u8 startB;
    /* 0x48 */ u8 curR;
    /* 0x49 */ u8 curG;
    /* 0x4A */ u8 curB;
    /* 0x4B */ u8 pad4B[0x5];
} BattleScreenFadeTask; // Size: 0x50

// The battle image task: a timer entry (0x00) that eases a value and a draw
// entry (0x1C) that re-applies the resulting colour tint when it moves.
typedef struct {
    /* 0x00 */ WorkListEntry timerEntry;
    /* 0x1C */ WorkListEntry drawEntry;
    /* 0x38 */ s32 length; // twice the frame count the ease was given
    /* 0x3C */ s32 timer; // counts the length down
    /* 0x40 */ s16 start; // value the ease started from
    /* 0x42 */ s16 end; // value the ease ends at
    /* 0x44 */ s16 applied; // value the last tint was applied for
    /* 0x46 */ s16 current; // value the ease is at on this frame
    /* 0x48 */ s16 blendMode;
    /* 0x4A */ s16 r;
    /* 0x4C */ s16 g;
    /* 0x4E */ s16 b;
} BattleImageTask; // Size: 0x50

extern BattleScreenFadeTask *g_BattleScreenFadeTask;
extern BattleScaleTask *g_BattleScaleTask;
extern u8 g_BattleScreenFadeOwnBuffer;
extern BattleImageTask *g_BattleImageTask; // the image task, while one is running
// the two statically allocated fades: one the overlay owns, one shared
extern BattleScreenFadeTask g_BattleOwnedScreenFadeTask;
extern BattleScreenFadeTask g_BattleStaticScreenFadeTask;
extern BattleScreenFadeTask *g_BattleOwnedScreenFade; // the owned one, once it is set up
// the scale the frame being drawn is drawn at, mirrored to the other field of
// the interlaced pair on every other frame
extern s16 g_BattleDrawScaleX;
extern s16 g_BattleDrawScaleY;
extern s16 g_BattleDrawScaleZ;
extern u8 g_BattleScreenFadeBlocked; // set while a fade is already being driven outside the battle
extern u8 g_FlagTimerWorkListAdds;
extern s32 g_NumFlaggedTimerWorkListEntries;

extern u8 *g_GfxCurWorkBuffer;
extern u8 *g_GfxCurWorkBufferEnd;
extern u_long *g_GfxCurOT;

extern BattleScaleTask *BattleGetScaleTask();
extern void BattleStepScaleTask(BattleScaleTask *pTask);
extern void BattleStartScreenFade(s32 frames, s32 abr, u8 r, u8 g, u8 b);
extern void BattleSetActorRectParams(s32, s32, s32, s32, s32, s32);
extern void* HeapAlloc(u32 allocSize, u32 allocFlags);
extern BattleImageTask *WorkListsAddTasks(s32 allocSize, void *pData, void *pTimerCallback,
                                          void *pDrawCallback, void *pFreeCallback);
extern void BattleStepImageTaskValue(BattleImageTask *pArg);
extern void BattleFreeImageTask(BattleImageTask *pTask);
extern void BattleApplyImageTaskTint(WorkListEntry *pEntry);
extern void BattleInitColorTintTable(void);
// VRAM positions of the three actor-slot spawn areas.
typedef struct {
    s16 x;
    s16 y;
} BattleActorSlotPos;
extern BattleActorSlotPos g_BattleActorSlotSpawnPos[3];
extern RECT D_800C3C9C;
extern void WorkListRemoveTask(void *pEntry);
extern void TimerWorkListRemoveTask(void *pEntry);
extern void WorkListAddTask(WorkListEntry *pData, WorkListEntry *pEntry);
extern void TimerWorkListAddTask(WorkListEntry *pData, WorkListEntry *pEntry);
extern void WorkListSetTaskCallback(WorkListEntry *pTask, void *pCallback);
extern void BattleUploadAndFreeImageResources(void);
extern WorkListEntry *TimerWorkListAllocateTask();
extern void TimerWorkListSetTaskCallback();
extern void WorkListTaskSetOnFreeCallback();

extern u8 *g_BattlePrimCursor;
extern s32 g_BattlePrimCount;
extern DR_TPAGE g_BattleDrawTPage;
extern s32 SpriteColorAddClamp(s32 color, s32 value);

// One 4-byte entry of a saved model primitive's trailing data: the per-vertex
// texture coordinate and its clut on a textured record, or a vertex colour.
typedef union {
    struct {
        /* 0x0 */ u8 u;
        /* 0x1 */ u8 v;
        /* 0x2 */ u16 clut;
    } tex;
    struct {
        /* 0x0 */ u8 r;
        /* 0x1 */ u8 g;
        /* 0x2 */ u8 b;
        /* 0x3 */ u8 code; // the record's own packet code, unused here
    } color;
} BattlePrimEntry; // Size: 0x4

// A saved primitive of a battle model frame (pFrame->primsOffset, walked by
// BattleGetPrimitiveBufferSize): the length of the GPU packet it becomes, the
// length of the record itself, its code byte, then the entries and finally the
// u16 part indices func_800B1F6C transforms. A textured record lists one entry
// per vertex before the colour entries, and drops the colours (into a flat
// 0x80) when bit 0 of flags is clear.
typedef struct {
    /* 0x00 */ u8 outLen; // packet length in words, minus one
    /* 0x01 */ u8 len; // record length in words, minus one
    /* 0x02 */ u8 flags; // bit 0: the record carries per-vertex colours
    /* 0x03 */ u8 code;
    /* 0x04 */ BattlePrimEntry entries[8]; // texture entries, then colour entries
    /* 0x24 */ u16 index[4]; // part indices func_800B1F6C transforms
} BattleModelPrim; // Size: 0x2C

u8 *BattleGetFrame(u8 *pBase, s32 n) {
    return &pBase[n * 0x1C + 0xC];
}

s32 BattleGetPrimitiveBufferSize(BattleModelFrame *pFrame) {
    s32 count;
    s32 total;
    BattleModelPrim *pPrim;
    s32 n;

    count = 0;
    total = 0;
    pPrim = (BattleModelPrim *)(pFrame->primsOffset + (u32)pFrame);
    n = pFrame->primCount;
    for (; count != n; count++) {
        total += (pPrim->outLen + 1) * 4;
        pPrim = (BattleModelPrim *)((u8 *)pPrim + (pPrim->len + 1) * 4);
    }
    return total;
}

// Advances the primitive cursor by one packet and counts the packet emitted.
void BattleAdvancePrimitiveCursor(void) {
    u8 *pCmd = g_BattlePrimCursor;
    u8 size = pCmd[1];

    g_BattlePrimCount += 1;
    g_BattlePrimCursor = pCmd + (size + 1) * 4;
}


// What a saved primitive's code byte and colour flag select: bit 2 asks for a
// texture coordinate per vertex, bit 3 for four vertices instead of three, bit 4
// for a colour per vertex, and 0x100 marks a record that carries no colours and
// takes the flat 0x80 instead. Each combination is one of the eight POLY_*
// packets.
#define BATTLE_PRIM_KIND_MASK 0x1C
#define BATTLE_PRIM_TEXTURED 0x004
#define BATTLE_PRIM_QUAD 0x008
#define BATTLE_PRIM_GOURAUD 0x010
#define BATTLE_PRIM_UNLIT 0x100
#define BATTLE_PRIM_UNLIT_RGB 0x80 // the colour an unlit record's vertices take
#define BATTLE_TPAGE_ABR_MASK 0xFF9F // clears the semi-transparency bits of a tpage

// Expands a model frame's saved primitives into the GPU packets the frame is
// drawn from: the packet code and semi-transparency mode are applied here and
// func_800B1F6C fills in the transformed vertices. abr is the semi-transparency
// mode the texture pages are stamped with, zero meaning none.
void BattleExpandModelPrims(BattleModelFrame *pFrame, u8 *pDst, s32 mode, u8 shadeTex) {
    BattleModelPrim *pSrc;
    s32 count;
    s32 abr;
    s32 i;
    s32 kind;

    pSrc = (BattleModelPrim *)(pFrame->primsOffset + (u32)pFrame);
    count = pFrame->primCount;
    // assigned in two steps on purpose: that is what keeps the mask's result in
    // the abr register instead of the loaded mode's
    if (mode != 0) {
        abr = (mode - 1) & 3;
        abr <<= 5;
    }
    for (i = 0; i != count; i++) {
        setlen(pDst, pSrc->outLen);
        setcode(pDst, pSrc->code);
        SetShadeTex(pDst, shadeTex);
        if (mode != 0) {
            SetSemiTrans(pDst, mode != 0);
        }
        kind = pSrc->code & BATTLE_PRIM_KIND_MASK;
        kind |= ((pSrc->flags ^ 1) & 1) << 8; // no colours: the unlit kind
        switch (kind) {
        case BATTLE_PRIM_GOURAUD:
        case BATTLE_PRIM_GOURAUD | BATTLE_PRIM_UNLIT: {
            POLY_G3 *pPoly = (POLY_G3 *)pDst;

            pPoly->r0 = pSrc->entries[0].color.r;
            pPoly->g0 = pSrc->entries[0].color.g;
            pPoly->b0 = pSrc->entries[0].color.b;
            pPoly->r1 = pSrc->entries[1].color.r;
            pPoly->g1 = pSrc->entries[1].color.g;
            pPoly->b1 = pSrc->entries[1].color.b;
            pPoly->r2 = pSrc->entries[2].color.r;
            pPoly->g2 = pSrc->entries[2].color.g;
            pPoly->b2 = pSrc->entries[2].color.b;
            break;
        }
        case BATTLE_PRIM_GOURAUD | BATTLE_PRIM_QUAD:
        case BATTLE_PRIM_GOURAUD | BATTLE_PRIM_QUAD | BATTLE_PRIM_UNLIT: {
            POLY_G4 *pPoly = (POLY_G4 *)pDst;

            pPoly->r0 = pSrc->entries[0].color.r;
            pPoly->g0 = pSrc->entries[0].color.g;
            pPoly->b0 = pSrc->entries[0].color.b;
            pPoly->r1 = pSrc->entries[1].color.r;
            pPoly->g1 = pSrc->entries[1].color.g;
            pPoly->b1 = pSrc->entries[1].color.b;
            pPoly->r2 = pSrc->entries[2].color.r;
            pPoly->g2 = pSrc->entries[2].color.g;
            pPoly->b2 = pSrc->entries[2].color.b;
            pPoly->r3 = pSrc->entries[3].color.r;
            pPoly->g3 = pSrc->entries[3].color.g;
            pPoly->b3 = pSrc->entries[3].color.b;
            break;
        }
        case 0:
        case BATTLE_PRIM_QUAD:
        case BATTLE_PRIM_UNLIT:
        case BATTLE_PRIM_QUAD | BATTLE_PRIM_UNLIT: {
            POLY_F3 *pPoly = (POLY_F3 *)pDst;

            pPoly->r0 = pSrc->entries[0].color.r;
            pPoly->g0 = pSrc->entries[0].color.g;
            pPoly->b0 = pSrc->entries[0].color.b;
            break;
        }
        case BATTLE_PRIM_TEXTURED | BATTLE_PRIM_UNLIT: {
            POLY_FT3 *pPoly = (POLY_FT3 *)pDst;

            if (mode != 0) {
                pSrc->entries[1].tex.clut = (pSrc->entries[1].tex.clut & BATTLE_TPAGE_ABR_MASK) | abr;
            }
            pPoly->r0 = BATTLE_PRIM_UNLIT_RGB;
            pPoly->g0 = BATTLE_PRIM_UNLIT_RGB;
            pPoly->b0 = BATTLE_PRIM_UNLIT_RGB;
            pPoly->tpage = pSrc->entries[1].tex.clut;
            pPoly->clut = pSrc->entries[0].tex.clut;
            pPoly->u0 = pSrc->entries[0].tex.u;
            pPoly->v0 = pSrc->entries[0].tex.v;
            pPoly->u1 = pSrc->entries[1].tex.u;
            pPoly->v1 = pSrc->entries[1].tex.v;
            pPoly->u2 = pSrc->entries[2].tex.u;
            pPoly->v2 = pSrc->entries[2].tex.v;
            break;
        }
        case BATTLE_PRIM_TEXTURED: {
            POLY_FT3 *pPoly = (POLY_FT3 *)pDst;

            if (mode != 0) {
                pSrc->entries[1].tex.clut = (pSrc->entries[1].tex.clut & BATTLE_TPAGE_ABR_MASK) | abr;
            }
            pPoly->r0 = pSrc->entries[3].color.r;
            pPoly->g0 = pSrc->entries[3].color.g;
            pPoly->b0 = pSrc->entries[3].color.b;
            pPoly->tpage = pSrc->entries[1].tex.clut;
            pPoly->clut = pSrc->entries[0].tex.clut;
            pPoly->u0 = pSrc->entries[0].tex.u;
            pPoly->v0 = pSrc->entries[0].tex.v;
            pPoly->u1 = pSrc->entries[1].tex.u;
            pPoly->v1 = pSrc->entries[1].tex.v;
            pPoly->u2 = pSrc->entries[2].tex.u;
            pPoly->v2 = pSrc->entries[2].tex.v;
            break;
        }
        case BATTLE_PRIM_TEXTURED | BATTLE_PRIM_GOURAUD | BATTLE_PRIM_UNLIT: {
            POLY_GT3 *pPoly = (POLY_GT3 *)pDst;

            if (mode != 0) {
                pSrc->entries[1].tex.clut = (pSrc->entries[1].tex.clut & BATTLE_TPAGE_ABR_MASK) | abr;
            }
            pPoly->r0 = BATTLE_PRIM_UNLIT_RGB;
            pPoly->g0 = BATTLE_PRIM_UNLIT_RGB;
            pPoly->b0 = BATTLE_PRIM_UNLIT_RGB;
            pPoly->r1 = BATTLE_PRIM_UNLIT_RGB;
            pPoly->g1 = BATTLE_PRIM_UNLIT_RGB;
            pPoly->b1 = BATTLE_PRIM_UNLIT_RGB;
            pPoly->r2 = BATTLE_PRIM_UNLIT_RGB;
            pPoly->g2 = BATTLE_PRIM_UNLIT_RGB;
            pPoly->b2 = BATTLE_PRIM_UNLIT_RGB;
            pPoly->tpage = pSrc->entries[1].tex.clut;
            pPoly->clut = pSrc->entries[0].tex.clut;
            pPoly->u0 = pSrc->entries[0].tex.u;
            pPoly->v0 = pSrc->entries[0].tex.v;
            pPoly->u1 = pSrc->entries[1].tex.u;
            pPoly->v1 = pSrc->entries[1].tex.v;
            pPoly->u2 = pSrc->entries[2].tex.u;
            pPoly->v2 = pSrc->entries[2].tex.v;
            break;
        }
        case BATTLE_PRIM_TEXTURED | BATTLE_PRIM_GOURAUD: {
            POLY_GT3 *pPoly = (POLY_GT3 *)pDst;

            if (mode != 0) {
                pSrc->entries[1].tex.clut = (pSrc->entries[1].tex.clut & BATTLE_TPAGE_ABR_MASK) | abr;
            }
            pPoly->r0 = pSrc->entries[3].color.r;
            pPoly->g0 = pSrc->entries[3].color.g;
            pPoly->b0 = pSrc->entries[3].color.b;
            pPoly->r1 = pSrc->entries[4].color.r;
            pPoly->g1 = pSrc->entries[4].color.g;
            pPoly->b1 = pSrc->entries[4].color.b;
            pPoly->r2 = pSrc->entries[5].color.r;
            pPoly->g2 = pSrc->entries[5].color.g;
            pPoly->b2 = pSrc->entries[5].color.b;
            pPoly->tpage = pSrc->entries[1].tex.clut;
            pPoly->clut = pSrc->entries[0].tex.clut;
            pPoly->u0 = pSrc->entries[0].tex.u;
            pPoly->v0 = pSrc->entries[0].tex.v;
            pPoly->u1 = pSrc->entries[1].tex.u;
            pPoly->v1 = pSrc->entries[1].tex.v;
            pPoly->u2 = pSrc->entries[2].tex.u;
            pPoly->v2 = pSrc->entries[2].tex.v;
            break;
        }
        case BATTLE_PRIM_TEXTURED | BATTLE_PRIM_QUAD | BATTLE_PRIM_UNLIT: {
            POLY_FT4 *pPoly = (POLY_FT4 *)pDst;

            if (mode != 0) {
                pSrc->entries[1].tex.clut = (pSrc->entries[1].tex.clut & BATTLE_TPAGE_ABR_MASK) | abr;
            }
            pPoly->r0 = BATTLE_PRIM_UNLIT_RGB;
            pPoly->g0 = BATTLE_PRIM_UNLIT_RGB;
            pPoly->b0 = BATTLE_PRIM_UNLIT_RGB;
            pPoly->tpage = pSrc->entries[1].tex.clut;
            pPoly->clut = pSrc->entries[0].tex.clut;
            pPoly->u0 = pSrc->entries[0].tex.u;
            pPoly->v0 = pSrc->entries[0].tex.v;
            pPoly->u1 = pSrc->entries[1].tex.u;
            pPoly->v1 = pSrc->entries[1].tex.v;
            pPoly->u2 = pSrc->entries[2].tex.u;
            pPoly->v2 = pSrc->entries[2].tex.v;
            pPoly->u3 = pSrc->entries[3].tex.u;
            pPoly->v3 = pSrc->entries[3].tex.v;
            break;
        }
        case BATTLE_PRIM_TEXTURED | BATTLE_PRIM_QUAD: {
            POLY_FT4 *pPoly = (POLY_FT4 *)pDst;

            if (mode != 0) {
                pSrc->entries[1].tex.clut = (pSrc->entries[1].tex.clut & BATTLE_TPAGE_ABR_MASK) | abr;
            }
            pPoly->r0 = pSrc->entries[4].color.r;
            pPoly->g0 = pSrc->entries[4].color.g;
            pPoly->b0 = pSrc->entries[4].color.b;
            pPoly->tpage = pSrc->entries[1].tex.clut;
            pPoly->clut = pSrc->entries[0].tex.clut;
            pPoly->u0 = pSrc->entries[0].tex.u;
            pPoly->v0 = pSrc->entries[0].tex.v;
            pPoly->u1 = pSrc->entries[1].tex.u;
            pPoly->v1 = pSrc->entries[1].tex.v;
            pPoly->u2 = pSrc->entries[2].tex.u;
            pPoly->v2 = pSrc->entries[2].tex.v;
            pPoly->u3 = pSrc->entries[3].tex.u;
            pPoly->v3 = pSrc->entries[3].tex.v;
            break;
        }
        case BATTLE_PRIM_TEXTURED | BATTLE_PRIM_QUAD | BATTLE_PRIM_GOURAUD | BATTLE_PRIM_UNLIT: {
            POLY_GT4 *pPoly = (POLY_GT4 *)pDst;

            if (mode != 0) {
                pSrc->entries[1].tex.clut = (pSrc->entries[1].tex.clut & BATTLE_TPAGE_ABR_MASK) | abr;
            }
            pPoly->r0 = BATTLE_PRIM_UNLIT_RGB;
            pPoly->g0 = BATTLE_PRIM_UNLIT_RGB;
            pPoly->b0 = BATTLE_PRIM_UNLIT_RGB;
            pPoly->r1 = BATTLE_PRIM_UNLIT_RGB;
            pPoly->g1 = BATTLE_PRIM_UNLIT_RGB;
            pPoly->b1 = BATTLE_PRIM_UNLIT_RGB;
            pPoly->r2 = BATTLE_PRIM_UNLIT_RGB;
            pPoly->g2 = BATTLE_PRIM_UNLIT_RGB;
            pPoly->b2 = BATTLE_PRIM_UNLIT_RGB;
            pPoly->r3 = BATTLE_PRIM_UNLIT_RGB;
            pPoly->g3 = BATTLE_PRIM_UNLIT_RGB;
            pPoly->b3 = BATTLE_PRIM_UNLIT_RGB;
            pPoly->tpage = pSrc->entries[1].tex.clut;
            pPoly->clut = pSrc->entries[0].tex.clut;
            pPoly->u0 = pSrc->entries[0].tex.u;
            pPoly->v0 = pSrc->entries[0].tex.v;
            pPoly->u1 = pSrc->entries[1].tex.u;
            pPoly->v1 = pSrc->entries[1].tex.v;
            pPoly->u2 = pSrc->entries[2].tex.u;
            pPoly->v2 = pSrc->entries[2].tex.v;
            pPoly->u3 = pSrc->entries[3].tex.u;
            pPoly->v3 = pSrc->entries[3].tex.v;
            break;
        }
        case BATTLE_PRIM_TEXTURED | BATTLE_PRIM_QUAD | BATTLE_PRIM_GOURAUD: {
            POLY_GT4 *pPoly = (POLY_GT4 *)pDst;

            if (mode != 0) {
                pSrc->entries[1].tex.clut = (pSrc->entries[1].tex.clut & BATTLE_TPAGE_ABR_MASK) | abr;
            }
            pPoly->r0 = pSrc->entries[4].color.r;
            pPoly->g0 = pSrc->entries[4].color.g;
            pPoly->b0 = pSrc->entries[4].color.b;
            pPoly->r1 = pSrc->entries[5].color.r;
            pPoly->g1 = pSrc->entries[5].color.g;
            pPoly->b1 = pSrc->entries[5].color.b;
            pPoly->r2 = pSrc->entries[6].color.r;
            pPoly->g2 = pSrc->entries[6].color.g;
            pPoly->b2 = pSrc->entries[6].color.b;
            pPoly->r3 = pSrc->entries[7].color.r;
            pPoly->g3 = pSrc->entries[7].color.g;
            pPoly->b3 = pSrc->entries[7].color.b;
            pPoly->tpage = pSrc->entries[1].tex.clut;
            pPoly->clut = pSrc->entries[0].tex.clut;
            pPoly->u0 = pSrc->entries[0].tex.u;
            pPoly->v0 = pSrc->entries[0].tex.v;
            pPoly->u1 = pSrc->entries[1].tex.u;
            pPoly->v1 = pSrc->entries[1].tex.v;
            pPoly->u2 = pSrc->entries[2].tex.u;
            pPoly->v2 = pSrc->entries[2].tex.v;
            pPoly->u3 = pSrc->entries[3].tex.u;
            pPoly->v3 = pSrc->entries[3].tex.v;
            break;
        }
        }
        pDst += (pSrc->outLen + 1) * 4;
        pSrc = (BattleModelPrim *)((u8 *)pSrc + (pSrc->len + 1) * 4);
    }
}

void BattleModelScaleParts(BattleModelFrame *pFrame, s32 shift) {
    SVECTOR *pPart;
    s32 n;
    s32 i;

    if (pFrame->flags & BATTLE_MODEL_FLAG_PARTS_SCALED) {
        return;
    }
    pFrame->flags |= BATTLE_MODEL_FLAG_PARTS_SCALED;
    pPart = (SVECTOR *)(pFrame->partsOffset + (u32)pFrame);
    n = pFrame->partCount;
    for (i = 0; i != n; i++) {
        pPart[i].vx <<= shift;
        pPart[i].vy <<= shift;
        pPart[i].vz <<= shift;
    }
}

// Emits the drawing-mode packet SetDrawTPage filled in at g_BattleDrawTPage as one more
// entry of the ordering table, and claims the bytes it takes from the packet
// buffer.
void BattleEmitDrawTPage(u8 *pOt) {
    u8 *pBuf = g_GfxCurWorkBuffer;

    if (pBuf + sizeof(DR_TPAGE) < g_GfxCurWorkBufferEnd) {
        g_GfxCurWorkBuffer = pBuf + sizeof(DR_TPAGE);
        *(DR_TPAGE *)pBuf = g_BattleDrawTPage;
        AddPrim(pOt, pBuf);
    }
}


// A model record as the 3D path reads it: the same header as BattleModelPrim,
// then every u16 from 0x08 on as one flat index array, because a record that
// carries no per-vertex colours lists a normal index beside the part indices it
// takes its colours from, so the offsets one kind reads are not evenly spaced.
typedef struct {
    /* 0x00 */ u8 outLen; // packet length in words, minus one
    /* 0x01 */ u8 len; // record length in words, minus one
    /* 0x02 */ u8 flags; // bit 0: the record carries per-vertex colours
    /* 0x03 */ u8 code;
    /* 0x04 */ u32 unk4; // the colour entries the 2D path reads
    /* 0x08 */ u16 index[18];
} BattleModelMeshPrim; // Size: 0x2C

extern s32 g_GfxOTDepthShift;

// A transformed primitive is linked at the GTE's screen Z scaled the way the
// ordering table is, biased by the caller, and never into the nearest entries.
#define BATTLE_MESH_OT_DEPTH_MIN 5
#define BATTLE_MESH_OT_DEPTH_MAX 0x1000

// Links a transformed packet into an ordering-table entry, keeping the top byte
// (length and code) of both tag words.
#define BattleLinkMeshPrim(pEntry, pPrim)                                                      \
    (*(u_long *)(pPrim) = (*(u_long *)(pPrim) & 0xFF000000) | (*(u_long *)(pEntry) & 0xFFFFFF), \
     *(u_long *)(pEntry) = (*(u_long *)(pEntry) & 0xFF000000) | ((u_long)(pPrim) & 0xFFFFFF))

// Parked at 97.45% (2940 bytes against retail's 2944: ONE instruction short).
// Both switches in retail's body order, all sixteen vertex arms, the depth
// pipeline, retail's TWO link tails, one BattleEmitDrawTPage call, the 0x88
// frame with all twelve var slots, and both tags in registers the way retail has
// them.
// - THE DEPTH PIPELINE'S LAST FOUR COMMANDS WERE EMITTED AS DMPSX PSEUDO WORDS
//   (round 382, 97.13 -> 97.45). gte_avsz3() in inline_c.h is the DMPSX spelling
//   "nop; nop; .word 0x000011bf", and maspsx leaves a .word alone, so the object
//   carried 0x000011BF where retail has the expanded command 0x4B58002D (objdiff
//   printed it as dsra32 v0,zero,6). The spelling that matches is the psyq one:
//   gte_nop(); gte_nop(); gte_avsz3_b(); - same three instructions, retail's word.
//   gte_nclip()/gte_rtpt() next door are fine because the 3.x forms of those two
//   are written as "c2 0x..." and maspsx DOES expand that. Any park that uses a
//   gte_* 3.x macro ending in ".word 0x0000xxxx" has the same bug; the "_b" form
//   of the same command carries the canonical word.
// - THE MASK HOIST IS A REGISTER QUESTION, AND THE REGISTER COMES FROM THE CODE
//   BYTE. Retail holds 0xFFFFFF in s4 and 0xFF000000 in $fp, both loaded once in
//   the preheader. With the saved packet code byte in its own u8 (the previous
//   park) there are TEN loop values for NINE callee-saved registers ($16-$23 and
//   $fp); gcc then rematerialises the one-instruction 0xFF000000 at each of the
//   eight link tails (seven li) and the tails cannot merge. Measured: freeing one
//   register by hand (pV3 = pV2) does NOT hoist it, seven li and 86.71%, so it is
//   not a cse cost rule either; freeing TWO (pV2 = pV1 as well) hoists both, one
//   jal and retail's two tails. Retail itself shows where the tenth value goes:
//   its code byte lives in s0, which is pV0's register - the two live ranges do
//   not overlap, so the original compiler overlapped them. Expressing that in
//   source is the four-arm edit below (pV0 carries the code byte across the
//   NormalColor call); it is a register-allocation hint, not a style choice, and
//   deleting it drops the function to 89.78%.
// - THE LAST 4 BYTES ARE ONE COALESCED COPY. Retail's preheader starts with
//   addu s2,s1,zero, i.e. pPacket = pDst, and reuses s1 for pRec; ours coalesces
//   pPacket into pDst and has no copy, which is the whole shortfall and the
//   reason the register file is cyclically shifted: ours pPacket=s0, pRec=s1,
//   pPart=s2, 0xFFFFFF=s3, pV0/code=s4; retail pV0=s0, pRec=s1, pPacket=s2,
//   pPart=s3, 0xFFFFFF=s4, with pV1/pV2/pV3 in s5/s6/s7 and 0xFF000000 in $fp in
//   both. Fold the names in and every other instruction of the 736 is identical.
//   Tried to force the copy back: declaration order of the locals; the copy
//   before the SetDrawTPage branch, after it, and first/last among the field
//   loads; a do while (0) wrapper around it (96.42, still no copy); an integer
//   cast round trip; a pointer cast. gcc deletes it because pDst dies at it.
// - Also measured dead: -O3 (82.77 on this body), the unit's gcc-2.7.2-psx
//   (87.49), -G8 and gcc 2.6.0 (both reject the body), the decomp-permuter at
//   96.80 for four minutes (RESULT PERMUTER_NONE, its score 3130 = base).
// - THE COPY IS NOT DELETED BY ANY OPTIMISER, SO STOP LOOKING FOR ITS SPELLING.
//   cc1's own RTL dump (cc1 ... -dr) has it in the final RTL, right after the
//   shadeMode branch: (insn 44 (set (reg/v:SI 104) (reg/v:SI 81))), where 81 is
//   pDst and 104 is pPacket. It disappears at the register allocator, because
//   insn 44 is pDst's last use, so global.c's conflict scan records no conflict
//   between the two pseudos and both are given $s0; the move then becomes a
//   self-move and is dropped. That is the whole shortfall and the whole register
//   shift. Retail kept the move, so its build had pDst live past the copy: a
//   second use. Measured, a second use does force the move back, but pDst then
//   needs a tenth callee-saved register and is spilled instead
//   (sw $5,140($sp), 2960 bytes, 95.62). Further dead spellings, all 2940:
//   chained pDst = pPacket = pDst; pPacket = pDst; pDst = pPacket;
//   pPacket = pDst; pDst = pDst; two identical copies in a row; and the copy
//   moved after all four preheader field loads.
// - THE TIE IS REFUSED ONLY BY A CROSS-BLOCK USE, SO IT CANNOT BE CLOSED BY SOURCE
//   (round 285). local_alloc merges pDst and pPacket into ONE quantity, so the copy
//   is deleted at reload as a self-move and no spelling of it survives; what decides
//   the merge is whether pDst is still live past the copy when local_alloc runs, not
//   how the copy is written. Two shapes measured: a use in the copy's own block does
//   not break it (if (pDst == NULL) return; written right after the copy gives 2948
//   bytes, 96.72 - sched1 hoists the compare ABOVE the copy so pDst still dies there,
//   and the guard then merges with the loop guard), and a use gcc can fold is
//   invisible (if (pPacket != pDst) return;: 2940 bytes, 96.80, unchanged). Only a use
//   in a LATER block keeps the copy, and that is the tenth callee-saved register that
//   spills (2960 bytes, 95.62, above). So these 4 bytes cannot come from this body
//   shape at all.
//   Also dead this round: gcc 2.6.0 87.29; gcc 2.8.1 96.58 (maspsx
//   --aspsx-version=2.79, also loses the copy); -O1 62.10; -O2 with
//   -fno-schedule-insns and -fno-schedule-insns2 63.52 (so this unit's scheduler
//   flags are right and are not the cause); -Os and -O3 reject the body. Every other
//   instruction of the 736 is byte-identical apart from the register names of the
//   cyclic shift, so there is no other line to fix.
// - THE LAST 4 BYTES AND THE CYCLIC SHIFT ARE ONE ALLOCATOR DECISION, read out of
//   cc1's own -dg dump rather than guessed at from spellings (round 375). All nine
//   loop values need a callee-saved register, so global_alloc's sort order alone
//   decides the assignment: pri = floor_log2(n_refs) * n_refs / live_length
//   (allocno_compare in global.c), with the counts in the .lreg dump. Ours is
//   104 pPacket 7*137/688, 86 pRec 7*131/684, 87 pPart 6*105/683, 80 mask 3*8/40,
//   89 pV0 5*62/647, pV1, pV2, pV3, 0xFF000000 - so pPacket takes s0, pV0 only s4,
//   and pDst (81, allocated 19th) lands on s0 too because it does not conflict with
//   pPacket: the copy is then a self-move and reload deletes it. Retail's file needs
//   pV0 s0, pRec s1, pPacket s2, pPart s3, mask s4, pV1 s5, pV2 s6, pV3 s7 and
//   0xFF000000 in $fp, i.e. pV0 first (its priority has to triple: its live_length is
//   the loop body itself) AND pRec above pPacket, where ours are 4 percent apart the
//   other way. Two priority deltas that big are not reachable from any spelling of
//   this C, which is why every spelling of the copy measured dead.
//   Do not re-derive this: 2.6.0 and 2.7.2-psx each put their packet pointer first in
//   their own -dg order and emit the same missing copy, and 2.8.1's allocno_compare
//   and flow.c reg_n_refs / reg_live_length are the same code, so it cannot differ
//   either. A future round needs a compiler whose sort ranks the vertex pointer
//   first; check it with `cc1 -dg`, pV0's allocno at the head of "regs to allocate".
// The vertex-table addresses must stay index first,
// (SVECTOR *)((index << 3) + (u32)pPart), or every arm reverses its addu.
// The typedef, the extern, the two defines and the macro above this park are
// deliberately outside it: park.py unpark lifts only the function, so they have
// to be live for the next unpark to compile at all.
// - ROUND 383: THE DUMPS ARE NOT DEAD, THEY ARE FILES, AND THEY SETTLE IT. cc1's
//   -dg/-dl output goes to <input>.greg and <input>.lreg NEXT TO THE INPUT FILE,
//   never to stdout, which is why earlier rounds recorded "the dumps print
//   nothing". Reproduce with:
//     mips-linux-gnu-cpp -Iinclude -I build -D_LANGUAGE_C -DUSE_INCLUDE_ASM -P
//       -undef -Wall -lang-c -nostdinc -DNON_MATCHING -DSKIP_ASM -o m.i <unit>.c
//     tools/gcc-2.7.2-cdk-psx/cc1 -O2 -G0 -mips1 -mcpu=3000 -w -funsigned-char
//       -fpeephole -ffunction-cse -fpcc-struct-return -fcommon -msoft-float
//       -mgas -fgnu-linker -quiet -dg -dl -o m.s m.i
//   The dump for this body, read this round:
//     "27 regs to allocate: 103 105 440 479 518 557 577 104 86 87 80 89 91 90
//      300 92 297 277 81 88 286 279 84 82 85 102 101"
//   and "Register dispositions: 80 in 19  81 in 16  86 in 17  87 in 18  89 in 20
//   90 in 22  91 in 21  92 in 23  104 in 16 ...", i.e. in register terms
//   pPacket 104 to s0, pRec 86 to s1, pPart 87 to s2, the 0xFFFFFF mask 80 to s3,
//   pV0 89 to s4, pV1 91 to s5, pV2 90 to s6, pV3 92 to s7; pDst 81 ALSO to s0,
//   which is the coalescing of the copy made directly visible. Retail wants pV0
//   first (s0), then pV0's free register handed down, pRec s1, pPacket s2,
//   pPart s3, masks s4 and $fp, and its pDst in s1 (a block-local reuse that
//   pRec later inherits). Only the four-way order {pV0, pPacket, pPart, pFrame}
//   differs, rotated by one so that pV0 falls last, plus the coalesced copy.
//   THAT ORDER IS ARITHMETIC, NOT A SPELLING: with n_refs 62 over the loop body's
//   647 instructions (pV0's defs are all in the first switch and its last use is
//   in the second, so its live range is the body by construction) its priority is
//   0.48 against pPacket 1.39, pRec 1.34, pPart 0.92 and pFrame's short range.
//   Being allocated first needs a live_length of 222 or less or 129 refs, and
//   both are properties of the INSTRUCTION STREAM, which is retail's to the
//   instruction; nothing that adds no instruction can add a reference (a folded
//   use never reaches the RTL that life_analysis counts). Retail's pV0 sees the
//   same RTL, so its cc1 simply sorted differently, and its pDst stayed a
//   block-local quantity where ours is combined into pPacket: a compiler-version
//   artefact, and the reason every spelling of the copy above measured dead.
//   Newly measured this round and also dead: duplicating the copy into BOTH arms
//   of the shadeMode test (to stop local_alloc treating pDst as block-local) is
//   byte-for-byte the single copy at the join, because cross-jumping merges the
//   two back before local_alloc runs - 2940 bytes, 97.45, identical diff.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc26", func_800B1F6C);
#else
void func_800B1F6C(BattleModelFrame *pFrame, u8 *pDst, u_long *pOT, s32 flags, s32 depthBias,
                   s32 shadeMode) {
    BattleModelMeshPrim *pRec;
    SVECTOR *pPart;
    SVECTOR *pNormals;
    SVECTOR *pV0;
    SVECTOR *pV1;
    SVECTOR *pV2;
    SVECTOR *pV3;
    s32 flagF3;
    s32 clipTest;
    s32 otz;
    s32 flagG3;
    s32 flagFT3;
    s32 flagGT3;
    s32 zSum;
    s32 nclipFlag;
    s32 count;
    s32 i;
    s32 kind;
    u8 *pPacket;
    u_long *pOtEntry;

    if (shadeMode != 0) {
        SetDrawTPage(&g_BattleDrawTPage, 0, 0, ((shadeMode - 1) & 3) << 5);
    }
    pPacket = pDst;
    pRec = (BattleModelMeshPrim *)((u32)pFrame->primsOffset + (u32)pFrame);
    pPart = (SVECTOR *)((u32)pFrame->partsOffset + (u32)pFrame);
    count = pFrame->primCount;
    pNormals = (SVECTOR *)((u32)pFrame->normalsOffset + (u32)pFrame);
    for (i = 0; i != count; i++) {
        kind = pRec->code & BATTLE_PRIM_KIND_MASK;
        kind |= ((pRec->flags ^ 1) & 1) << 8; // no colours: they come from the normals
        switch (kind) {
        case 0: {
            pV0 = (SVECTOR *)((pRec->index[0] << 3) + (u32)pPart);
            pV1 = (SVECTOR *)((pRec->index[1] << 3) + (u32)pPart);
            pV2 = (SVECTOR *)((pRec->index[2] << 3) + (u32)pPart);
            break;
        }
        case BATTLE_PRIM_GOURAUD: {
            pV0 = (SVECTOR *)((pRec->index[4] << 3) + (u32)pPart);
            pV1 = (SVECTOR *)((pRec->index[5] << 3) + (u32)pPart);
            pV2 = (SVECTOR *)((pRec->index[6] << 3) + (u32)pPart);
            break;
        }
        case BATTLE_PRIM_GOURAUD | BATTLE_PRIM_QUAD: {
            pV0 = (SVECTOR *)((pRec->index[6] << 3) + (u32)pPart);
            pV1 = (SVECTOR *)((pRec->index[7] << 3) + (u32)pPart);
            pV2 = (SVECTOR *)((pRec->index[8] << 3) + (u32)pPart);
            pV3 = (SVECTOR *)((pRec->index[9] << 3) + (u32)pPart);
            break;
        }
        case BATTLE_PRIM_QUAD: {
            pV0 = (SVECTOR *)((pRec->index[0] << 3) + (u32)pPart);
            pV1 = (SVECTOR *)((pRec->index[1] << 3) + (u32)pPart);
            pV2 = (SVECTOR *)((pRec->index[2] << 3) + (u32)pPart);
            pV3 = (SVECTOR *)((pRec->index[3] << 3) + (u32)pPart);
            break;
        }
        case BATTLE_PRIM_TEXTURED: {
            pV0 = (SVECTOR *)((pRec->index[6] << 3) + (u32)pPart);
            pV1 = (SVECTOR *)((pRec->index[7] << 3) + (u32)pPart);
            pV2 = (SVECTOR *)((pRec->index[8] << 3) + (u32)pPart);
            break;
        }
        case BATTLE_PRIM_TEXTURED | BATTLE_PRIM_GOURAUD: {
            pV0 = (SVECTOR *)((pRec->index[10] << 3) + (u32)pPart);
            pV1 = (SVECTOR *)((pRec->index[11] << 3) + (u32)pPart);
            pV2 = (SVECTOR *)((pRec->index[12] << 3) + (u32)pPart);
            break;
        }
        case BATTLE_PRIM_TEXTURED | BATTLE_PRIM_QUAD: {
            pV0 = (SVECTOR *)((pRec->index[8] << 3) + (u32)pPart);
            pV1 = (SVECTOR *)((pRec->index[9] << 3) + (u32)pPart);
            pV2 = (SVECTOR *)((pRec->index[10] << 3) + (u32)pPart);
            pV3 = (SVECTOR *)((pRec->index[11] << 3) + (u32)pPart);
            break;
        }
        case BATTLE_PRIM_TEXTURED | BATTLE_PRIM_GOURAUD | BATTLE_PRIM_QUAD: {
            pV0 = (SVECTOR *)((pRec->index[14] << 3) + (u32)pPart);
            pV1 = (SVECTOR *)((pRec->index[15] << 3) + (u32)pPart);
            pV2 = (SVECTOR *)((pRec->index[16] << 3) + (u32)pPart);
            pV3 = (SVECTOR *)((pRec->index[17] << 3) + (u32)pPart);
            break;
        }
        case BATTLE_PRIM_UNLIT: {
            pV0 = (SVECTOR *)(u32)((P_TAG *)pPacket)->code;

            NormalColor((SVECTOR *)((pRec->index[0] << 3) + (u32)pNormals), (CVECTOR *)(pPacket + 4));
            ((P_TAG *)pPacket)->code = (u8)(u32)pV0;
            pV0 = (SVECTOR *)((pRec->index[1] << 3) + (u32)pPart);
            pV1 = (SVECTOR *)((pRec->index[2] << 3) + (u32)pPart);
            pV2 = (SVECTOR *)((pRec->index[3] << 3) + (u32)pPart);
            break;
        }
        case BATTLE_PRIM_UNLIT | BATTLE_PRIM_GOURAUD: {
            pV0 = (SVECTOR *)((pRec->index[4] << 3) + (u32)pPart);
            pV1 = (SVECTOR *)((pRec->index[7] << 3) + (u32)pPart);
            pV2 = (SVECTOR *)((pRec->index[9] << 3) + (u32)pPart);
            break;
        }
        case BATTLE_PRIM_UNLIT | BATTLE_PRIM_QUAD: {
            pV0 = (SVECTOR *)(u32)((P_TAG *)pPacket)->code;

            NormalColor((SVECTOR *)((pRec->index[0] << 3) + (u32)pNormals), (CVECTOR *)(pPacket + 4));
            ((P_TAG *)pPacket)->code = (u8)(u32)pV0;
            pV0 = (SVECTOR *)((pRec->index[1] << 3) + (u32)pPart);
            pV1 = (SVECTOR *)((pRec->index[2] << 3) + (u32)pPart);
            pV2 = (SVECTOR *)((pRec->index[3] << 3) + (u32)pPart);
            pV3 = (SVECTOR *)((pRec->index[4] << 3) + (u32)pPart);
            break;
        }
        case BATTLE_PRIM_UNLIT | BATTLE_PRIM_TEXTURED: {
            pV0 = (SVECTOR *)(u32)((P_TAG *)pPacket)->code;

            NormalColor((SVECTOR *)((pRec->index[4] << 3) + (u32)pNormals), (CVECTOR *)(pPacket + 4));
            ((P_TAG *)pPacket)->code = (u8)(u32)pV0;
            pV0 = (SVECTOR *)((pRec->index[5] << 3) + (u32)pPart);
            pV1 = (SVECTOR *)((pRec->index[6] << 3) + (u32)pPart);
            pV2 = (SVECTOR *)((pRec->index[7] << 3) + (u32)pPart);
            break;
        }
        case BATTLE_PRIM_UNLIT | BATTLE_PRIM_TEXTURED | BATTLE_PRIM_GOURAUD: {
            pV0 = (SVECTOR *)(u32)((P_TAG *)pPacket)->code;

            NormalColor3((SVECTOR *)((pRec->index[4] << 3) + (u32)pNormals), (SVECTOR *)((pRec->index[6] << 3) + (u32)pNormals),
                         (SVECTOR *)((pRec->index[8] << 3) + (u32)pNormals), (CVECTOR *)(pPacket + 4), (CVECTOR *)(pPacket + 0x10),
                         (CVECTOR *)(pPacket + 0x1C));
            ((P_TAG *)pPacket)->code = (u8)(u32)pV0;
            pV0 = (SVECTOR *)((pRec->index[5] << 3) + (u32)pPart);
            pV1 = (SVECTOR *)((pRec->index[7] << 3) + (u32)pPart);
            pV2 = (SVECTOR *)((pRec->index[9] << 3) + (u32)pPart);
            break;
        }
        case BATTLE_PRIM_UNLIT | BATTLE_PRIM_TEXTURED | BATTLE_PRIM_QUAD: {
            pV0 = (SVECTOR *)((pRec->index[7] << 3) + (u32)pPart);
            pV1 = (SVECTOR *)((pRec->index[8] << 3) + (u32)pPart);
            pV2 = (SVECTOR *)((pRec->index[9] << 3) + (u32)pPart);
            pV3 = (SVECTOR *)((pRec->index[10] << 3) + (u32)pPart);
            break;
        }
        case BATTLE_PRIM_UNLIT | BATTLE_PRIM_GOURAUD | BATTLE_PRIM_QUAD:
        case BATTLE_PRIM_UNLIT | BATTLE_PRIM_GOURAUD | BATTLE_PRIM_QUAD | BATTLE_PRIM_TEXTURED: {
            pV0 = (SVECTOR *)((pRec->index[7] << 3) + (u32)pPart);
            pV1 = (SVECTOR *)((pRec->index[9] << 3) + (u32)pPart);
            pV2 = (SVECTOR *)((pRec->index[11] << 3) + (u32)pPart);
            pV3 = (SVECTOR *)((pRec->index[13] << 3) + (u32)pPart);
            break;
        }
        }
        switch (pRec->code & BATTLE_PRIM_KIND_MASK) {
        case 0: {
            POLY_F3 *pPoly = (POLY_F3 *)pPacket;

            gte_ldv3(pV0, pV1, pV2);
            gte_rtpt();
            gte_stflg(&flagF3);
            gte_nclip();
            if (flagF3 & 0x4000) {
                break;
            }
            gte_stopz(&clipTest);
            gte_nop();
            gte_nop();
            gte_avsz3_b();
            if (clipTest <= 0) {
                break;
            }
            gte_stotz(&otz);
            otz = (otz >> g_GfxOTDepthShift) + depthBias;
            if (otz < BATTLE_MESH_OT_DEPTH_MIN) {
                otz = BATTLE_MESH_OT_DEPTH_MIN;
            }
            if (otz < BATTLE_MESH_OT_DEPTH_MAX) {
                gte_stsxy3((long *)&pPoly->x0, (long *)&pPoly->x1, (long *)&pPoly->x2);
                pOtEntry = &pOT[otz];
                BattleLinkMeshPrim(pOtEntry, (u_long *)pPacket);
                if (shadeMode != 0) {
                    BattleEmitDrawTPage((u8 *)pOtEntry);
                }
            }
            break;
        }
        case BATTLE_PRIM_GOURAUD: {
            POLY_G3 *pPoly = (POLY_G3 *)pPacket;

            gte_ldv3(pV0, pV1, pV2);
            gte_rtpt();
            gte_stflg(&flagG3);
            gte_nclip();
            if (flagG3 & 0x4000) {
                break;
            }
            gte_stopz(&clipTest);
            gte_nop();
            gte_nop();
            gte_avsz3_b();
            if (clipTest <= 0) {
                break;
            }
            gte_stotz(&otz);
            otz = (otz >> g_GfxOTDepthShift) + depthBias;
            if (otz < BATTLE_MESH_OT_DEPTH_MIN) {
                otz = BATTLE_MESH_OT_DEPTH_MIN;
            }
            if (otz < BATTLE_MESH_OT_DEPTH_MAX) {
                gte_stsxy3((long *)&pPoly->x0, (long *)&pPoly->x1, (long *)&pPoly->x2);
                pOtEntry = &pOT[otz];
                BattleLinkMeshPrim(pOtEntry, (u_long *)pPacket);
                if (shadeMode != 0) {
                    BattleEmitDrawTPage((u8 *)pOtEntry);
                }
            }
            break;
        }
        case BATTLE_PRIM_TEXTURED: {
            POLY_FT3 *pPoly = (POLY_FT3 *)pPacket;

            gte_ldv3(pV0, pV1, pV2);
            gte_rtpt();
            gte_stflg(&flagFT3);
            gte_nclip();
            if (flagFT3 & 0x4000) {
                break;
            }
            gte_stopz(&clipTest);
            gte_nop();
            gte_nop();
            gte_avsz3_b();
            if (clipTest <= 0) {
                break;
            }
            gte_stotz(&otz);
            otz = (otz >> g_GfxOTDepthShift) + depthBias;
            if (otz < BATTLE_MESH_OT_DEPTH_MIN) {
                otz = BATTLE_MESH_OT_DEPTH_MIN;
            }
            if (otz < BATTLE_MESH_OT_DEPTH_MAX) {
                gte_stsxy3((long *)&pPoly->x0, (long *)&pPoly->x1, (long *)&pPoly->x2);
                pOtEntry = &pOT[otz];
                BattleLinkMeshPrim(pOtEntry, (u_long *)pPacket);
            }
            break;
        }
        case BATTLE_PRIM_TEXTURED | BATTLE_PRIM_GOURAUD: {
            POLY_GT3 *pPoly = (POLY_GT3 *)pPacket;

            gte_ldv3(pV0, pV1, pV2);
            gte_rtpt();
            gte_stflg(&flagGT3);
            gte_nclip();
            if (flagGT3 & 0x4000) {
                break;
            }
            gte_stopz(&clipTest);
            gte_nop();
            gte_nop();
            gte_avsz3_b();
            if (clipTest <= 0) {
                break;
            }
            gte_stotz(&otz);
            otz = (otz >> g_GfxOTDepthShift) + depthBias;
            if (otz < BATTLE_MESH_OT_DEPTH_MIN) {
                otz = BATTLE_MESH_OT_DEPTH_MIN;
            }
            if (otz < BATTLE_MESH_OT_DEPTH_MAX) {
                gte_stsxy3((long *)&pPoly->x0, (long *)&pPoly->x1, (long *)&pPoly->x2);
                pOtEntry = &pOT[otz];
                BattleLinkMeshPrim(pOtEntry, (u_long *)pPacket);
            }
            break;
        }
        case BATTLE_PRIM_QUAD: {
            POLY_F4 *pPoly = (POLY_F4 *)pPacket;

            clipTest = RotAverageNclip4(pV0, pV1, pV2, pV3, (long *)&pPoly->x0, (long *)&pPoly->x1,
                                        (long *)&pPoly->x2, (long *)&pPoly->x3, (long *)&zSum,
                                        (long *)&otz, (long *)&nclipFlag);
            if (clipTest <= 0) {
                break;
            }
            otz = (otz >> g_GfxOTDepthShift) + depthBias;
            if (otz < BATTLE_MESH_OT_DEPTH_MIN) {
                otz = BATTLE_MESH_OT_DEPTH_MIN;
            }
            if (nclipFlag & 0x8000) {
                break;
            }
            if (otz < BATTLE_MESH_OT_DEPTH_MAX) {
                pOtEntry = &pOT[otz];
                BattleLinkMeshPrim(pOtEntry, (u_long *)pPacket);
                if (shadeMode != 0) {
                    BattleEmitDrawTPage((u8 *)pOtEntry);
                }
            }
            break;
        }
        case BATTLE_PRIM_QUAD | BATTLE_PRIM_GOURAUD: {
            POLY_G4 *pPoly = (POLY_G4 *)pPacket;

            clipTest = RotAverageNclip4(pV0, pV1, pV2, pV3, (long *)&pPoly->x0, (long *)&pPoly->x1,
                                        (long *)&pPoly->x2, (long *)&pPoly->x3, (long *)&zSum,
                                        (long *)&otz, (long *)&nclipFlag);
            if (clipTest <= 0) {
                break;
            }
            otz = (otz >> g_GfxOTDepthShift) + depthBias;
            if (otz < BATTLE_MESH_OT_DEPTH_MIN) {
                otz = BATTLE_MESH_OT_DEPTH_MIN;
            }
            if (nclipFlag & 0x8000) {
                break;
            }
            if (otz < BATTLE_MESH_OT_DEPTH_MAX) {
                pOtEntry = &pOT[otz];
                BattleLinkMeshPrim(pOtEntry, (u_long *)pPacket);
                if (shadeMode != 0) {
                    BattleEmitDrawTPage((u8 *)pOtEntry);
                }
            }
            break;
        }
        case BATTLE_PRIM_TEXTURED | BATTLE_PRIM_QUAD: {
            POLY_FT4 *pPoly = (POLY_FT4 *)pPacket;

            clipTest = RotAverageNclip4(pV0, pV1, pV2, pV3, (long *)&pPoly->x0, (long *)&pPoly->x1,
                                        (long *)&pPoly->x2, (long *)&pPoly->x3, (long *)&zSum,
                                        (long *)&otz, (long *)&nclipFlag);
            if (clipTest <= 0) {
                break;
            }
            otz = (otz >> g_GfxOTDepthShift) + depthBias;
            if (otz < BATTLE_MESH_OT_DEPTH_MIN) {
                otz = BATTLE_MESH_OT_DEPTH_MIN;
            }
            if (nclipFlag & 0x8000) {
                break;
            }
            if (otz < BATTLE_MESH_OT_DEPTH_MAX) {
                pOtEntry = &pOT[otz];
                BattleLinkMeshPrim(pOtEntry, (u_long *)pPacket);
            }
            break;
        }
        case BATTLE_PRIM_TEXTURED | BATTLE_PRIM_QUAD | BATTLE_PRIM_GOURAUD: {
            POLY_GT4 *pPoly = (POLY_GT4 *)pPacket;

            clipTest = RotAverageNclip4(pV0, pV1, pV2, pV3, (long *)&pPoly->x0, (long *)&pPoly->x1,
                                        (long *)&pPoly->x2, (long *)&pPoly->x3, (long *)&zSum,
                                        (long *)&otz, (long *)&nclipFlag);
            if (clipTest <= 0) {
                break;
            }
            otz = (otz >> g_GfxOTDepthShift) + depthBias;
            if (otz < BATTLE_MESH_OT_DEPTH_MIN) {
                otz = BATTLE_MESH_OT_DEPTH_MIN;
            }
            if (nclipFlag & 0x8000) {
                break;
            }
            if (otz < BATTLE_MESH_OT_DEPTH_MAX) {
                pOtEntry = &pOT[otz];
                BattleLinkMeshPrim(pOtEntry, (u_long *)pPacket);
            }
            break;
        }
        }
        pPacket += (pRec->outLen + 1) * 4;
        pRec = (BattleModelMeshPrim *)((u8 *)pRec + (pRec->len + 1) * 4);
    }
}
#endif

// Applies the model's tint to the colour bytes of every packet a frame expands
// to, one channel sum per vertex, and mirrors them into the packet copy the
// second render context draws from. Only the colours are written here: the
// vertex and texture coordinates come from the passes that call func_800B1F6C.
void BattleShadeModelPrims(BattleModelFrame *pFrame, u8 *pDst, u8 *pDstCopy, s32 addR, s32 addG, s32 addB) {
    BattleModelPrim *pSrc;
    s32 count;
    s32 i;
    s32 kind;

    pSrc = (BattleModelPrim *)(pFrame->primsOffset + (u32)pFrame);
    count = pFrame->primCount;
    for (i = 0; i != count; i++) {
        kind = pSrc->code & BATTLE_PRIM_KIND_MASK;
        kind |= ((pSrc->flags ^ 1) & 1) << 8; // no colours: the unlit kind
        switch (kind) {
        case 0: {
            POLY_F3 *pPoly = (POLY_F3 *)pDst;
            POLY_F3 *pCopy = (POLY_F3 *)pDstCopy;

            pPoly->r0 = SpriteColorAddClamp(pSrc->entries[0].color.r, addR);
            pPoly->g0 = SpriteColorAddClamp(pSrc->entries[0].color.g, addG);
            pPoly->b0 = SpriteColorAddClamp(pSrc->entries[0].color.b, addB);
            pCopy->r0 = pPoly->r0;
            pCopy->g0 = pPoly->g0;
            pCopy->b0 = pPoly->b0;
            break;
        }
        case BATTLE_PRIM_GOURAUD: {
            POLY_G3 *pPoly = (POLY_G3 *)pDst;
            POLY_G3 *pCopy = (POLY_G3 *)pDstCopy;

            pPoly->r0 = SpriteColorAddClamp(pSrc->entries[0].color.r, addR);
            pPoly->g0 = SpriteColorAddClamp(pSrc->entries[0].color.g, addG);
            pPoly->b0 = SpriteColorAddClamp(pSrc->entries[0].color.b, addB);
            pPoly->r1 = SpriteColorAddClamp(pSrc->entries[1].color.r, addR);
            pPoly->g1 = SpriteColorAddClamp(pSrc->entries[1].color.g, addG);
            pPoly->b1 = SpriteColorAddClamp(pSrc->entries[1].color.b, addB);
            pPoly->r2 = SpriteColorAddClamp(pSrc->entries[2].color.r, addR);
            pPoly->g2 = SpriteColorAddClamp(pSrc->entries[2].color.g, addG);
            pPoly->b2 = SpriteColorAddClamp(pSrc->entries[2].color.b, addB);
            pCopy->r0 = pPoly->r0;
            pCopy->g0 = pPoly->g0;
            pCopy->b0 = pPoly->b0;
            pCopy->r1 = pPoly->r1;
            pCopy->g1 = pPoly->g1;
            pCopy->b1 = pPoly->b1;
            pCopy->r2 = pPoly->r2;
            pCopy->g2 = pPoly->g2;
            pCopy->b2 = pPoly->b2;
            break;
        }
        case BATTLE_PRIM_GOURAUD | BATTLE_PRIM_QUAD: {
            POLY_G4 *pPoly = (POLY_G4 *)pDst;
            POLY_G4 *pCopy = (POLY_G4 *)pDstCopy;

            pPoly->r0 = SpriteColorAddClamp(pSrc->entries[0].color.r, addR);
            pPoly->g0 = SpriteColorAddClamp(pSrc->entries[0].color.g, addG);
            pPoly->b0 = SpriteColorAddClamp(pSrc->entries[0].color.b, addB);
            pPoly->r1 = SpriteColorAddClamp(pSrc->entries[1].color.r, addR);
            pPoly->g1 = SpriteColorAddClamp(pSrc->entries[1].color.g, addG);
            pPoly->b1 = SpriteColorAddClamp(pSrc->entries[1].color.b, addB);
            pPoly->r2 = SpriteColorAddClamp(pSrc->entries[2].color.r, addR);
            pPoly->g2 = SpriteColorAddClamp(pSrc->entries[2].color.g, addG);
            pPoly->b2 = SpriteColorAddClamp(pSrc->entries[2].color.b, addB);
            pPoly->r3 = SpriteColorAddClamp(pSrc->entries[3].color.r, addR);
            pPoly->g3 = SpriteColorAddClamp(pSrc->entries[3].color.g, addG);
            pPoly->b3 = SpriteColorAddClamp(pSrc->entries[3].color.b, addB);
            pCopy->r0 = pPoly->r0;
            pCopy->g0 = pPoly->g0;
            pCopy->b0 = pPoly->b0;
            pCopy->r1 = pPoly->r1;
            pCopy->g1 = pPoly->g1;
            pCopy->b1 = pPoly->b1;
            pCopy->r2 = pPoly->r2;
            pCopy->g2 = pPoly->g2;
            pCopy->b2 = pPoly->b2;
            pCopy->r3 = pPoly->r3;
            pCopy->g3 = pPoly->g3;
            pCopy->b3 = pPoly->b3;
            break;
        }
        case BATTLE_PRIM_QUAD: {
            POLY_F4 *pPoly = (POLY_F4 *)pDst;
            POLY_F4 *pCopy = (POLY_F4 *)pDstCopy;

            pPoly->r0 = SpriteColorAddClamp(pSrc->entries[0].color.r, addR);
            pPoly->g0 = SpriteColorAddClamp(pSrc->entries[0].color.g, addG);
            pPoly->b0 = SpriteColorAddClamp(pSrc->entries[0].color.b, addB);
            pCopy->r0 = pPoly->r0;
            pCopy->g0 = pPoly->g0;
            pCopy->b0 = pPoly->b0;
            break;
        }
        case BATTLE_PRIM_TEXTURED | BATTLE_PRIM_UNLIT: {
            POLY_FT3 *pPoly = (POLY_FT3 *)pDst;
            POLY_FT3 *pCopy = (POLY_FT3 *)pDstCopy;

            pPoly->r0 = SpriteColorAddClamp(BATTLE_PRIM_UNLIT_RGB, addR);
            pPoly->g0 = SpriteColorAddClamp(BATTLE_PRIM_UNLIT_RGB, addG);
            pPoly->b0 = SpriteColorAddClamp(BATTLE_PRIM_UNLIT_RGB, addB);
            pCopy->r0 = pPoly->r0;
            pCopy->g0 = pPoly->g0;
            pCopy->b0 = pPoly->b0;
            break;
        }
        case BATTLE_PRIM_TEXTURED: {
            POLY_FT3 *pPoly = (POLY_FT3 *)pDst;
            POLY_FT3 *pCopy = (POLY_FT3 *)pDstCopy;

            pPoly->r0 = SpriteColorAddClamp(pSrc->entries[3].color.r, addR);
            pPoly->g0 = SpriteColorAddClamp(pSrc->entries[3].color.g, addG);
            pPoly->b0 = SpriteColorAddClamp(pSrc->entries[3].color.b, addB);
            pCopy->r0 = pPoly->r0;
            pCopy->g0 = pPoly->g0;
            pCopy->b0 = pPoly->b0;
            break;
        }
        case BATTLE_PRIM_TEXTURED | BATTLE_PRIM_GOURAUD | BATTLE_PRIM_UNLIT: {
            POLY_GT3 *pPoly = (POLY_GT3 *)pDst;
            POLY_GT3 *pCopy = (POLY_GT3 *)pDstCopy;

            pPoly->r0 = SpriteColorAddClamp(BATTLE_PRIM_UNLIT_RGB, addR);
            pPoly->g0 = SpriteColorAddClamp(BATTLE_PRIM_UNLIT_RGB, addG);
            pPoly->b0 = SpriteColorAddClamp(BATTLE_PRIM_UNLIT_RGB, addB);
            pPoly->r1 = SpriteColorAddClamp(BATTLE_PRIM_UNLIT_RGB, addR);
            pPoly->g1 = SpriteColorAddClamp(BATTLE_PRIM_UNLIT_RGB, addG);
            pPoly->b1 = SpriteColorAddClamp(BATTLE_PRIM_UNLIT_RGB, addB);
            pPoly->r2 = SpriteColorAddClamp(BATTLE_PRIM_UNLIT_RGB, addR);
            pPoly->g2 = SpriteColorAddClamp(BATTLE_PRIM_UNLIT_RGB, addG);
            pPoly->b2 = SpriteColorAddClamp(BATTLE_PRIM_UNLIT_RGB, addB);
            pCopy->r0 = pPoly->r0;
            pCopy->g0 = pPoly->g0;
            pCopy->b0 = pPoly->b0;
            pCopy->r1 = pPoly->r1;
            pCopy->g1 = pPoly->g1;
            pCopy->b1 = pPoly->b1;
            pCopy->r2 = pPoly->r2;
            pCopy->g2 = pPoly->g2;
            pCopy->b2 = pPoly->b2;
            break;
        }
        case BATTLE_PRIM_TEXTURED | BATTLE_PRIM_GOURAUD: {
            POLY_GT3 *pPoly = (POLY_GT3 *)pDst;
            POLY_GT3 *pCopy = (POLY_GT3 *)pDstCopy;

            pPoly->r0 = SpriteColorAddClamp(pSrc->entries[3].color.r, addR);
            pPoly->g0 = SpriteColorAddClamp(pSrc->entries[3].color.g, addG);
            pPoly->b0 = SpriteColorAddClamp(pSrc->entries[3].color.b, addB);
            pPoly->r1 = SpriteColorAddClamp(pSrc->entries[4].color.r, addR);
            pPoly->g1 = SpriteColorAddClamp(pSrc->entries[4].color.g, addG);
            pPoly->b1 = SpriteColorAddClamp(pSrc->entries[4].color.b, addB);
            pPoly->r2 = SpriteColorAddClamp(pSrc->entries[5].color.r, addR);
            pPoly->g2 = SpriteColorAddClamp(pSrc->entries[5].color.g, addG);
            pPoly->b2 = SpriteColorAddClamp(pSrc->entries[5].color.b, addB);
            pCopy->r0 = pPoly->r0;
            pCopy->g0 = pPoly->g0;
            pCopy->b0 = pPoly->b0;
            pCopy->r1 = pPoly->r1;
            pCopy->g1 = pPoly->g1;
            pCopy->b1 = pPoly->b1;
            pCopy->r2 = pPoly->r2;
            pCopy->g2 = pPoly->g2;
            pCopy->b2 = pPoly->b2;
            break;
        }
        case BATTLE_PRIM_TEXTURED | BATTLE_PRIM_QUAD | BATTLE_PRIM_UNLIT: {
            POLY_FT4 *pPoly = (POLY_FT4 *)pDst;
            POLY_FT4 *pCopy = (POLY_FT4 *)pDstCopy;

            pPoly->r0 = SpriteColorAddClamp(BATTLE_PRIM_UNLIT_RGB, addR);
            pPoly->g0 = SpriteColorAddClamp(BATTLE_PRIM_UNLIT_RGB, addG);
            pPoly->b0 = SpriteColorAddClamp(BATTLE_PRIM_UNLIT_RGB, addB);
            pCopy->r0 = pPoly->r0;
            pCopy->g0 = pPoly->g0;
            pCopy->b0 = pPoly->b0;
            break;
        }
        case BATTLE_PRIM_TEXTURED | BATTLE_PRIM_QUAD: {
            POLY_FT4 *pPoly = (POLY_FT4 *)pDst;
            POLY_FT4 *pCopy = (POLY_FT4 *)pDstCopy;

            pPoly->r0 = SpriteColorAddClamp(pSrc->entries[4].color.r, addR);
            pPoly->g0 = SpriteColorAddClamp(pSrc->entries[4].color.g, addG);
            pPoly->b0 = SpriteColorAddClamp(pSrc->entries[4].color.b, addB);
            pCopy->r0 = pPoly->r0;
            pCopy->g0 = pPoly->g0;
            pCopy->b0 = pPoly->b0;
            break;
        }
        case BATTLE_PRIM_TEXTURED | BATTLE_PRIM_QUAD | BATTLE_PRIM_GOURAUD | BATTLE_PRIM_UNLIT: {
            POLY_GT4 *pPoly = (POLY_GT4 *)pDst;
            POLY_GT4 *pCopy = (POLY_GT4 *)pDstCopy;

            pPoly->r0 = SpriteColorAddClamp(BATTLE_PRIM_UNLIT_RGB, addR);
            pPoly->g0 = SpriteColorAddClamp(BATTLE_PRIM_UNLIT_RGB, addG);
            pPoly->b0 = SpriteColorAddClamp(BATTLE_PRIM_UNLIT_RGB, addB);
            pPoly->r1 = SpriteColorAddClamp(BATTLE_PRIM_UNLIT_RGB, addR);
            pPoly->g1 = SpriteColorAddClamp(BATTLE_PRIM_UNLIT_RGB, addG);
            pPoly->b1 = SpriteColorAddClamp(BATTLE_PRIM_UNLIT_RGB, addB);
            pPoly->r2 = SpriteColorAddClamp(BATTLE_PRIM_UNLIT_RGB, addR);
            pPoly->g2 = SpriteColorAddClamp(BATTLE_PRIM_UNLIT_RGB, addG);
            pPoly->b2 = SpriteColorAddClamp(BATTLE_PRIM_UNLIT_RGB, addB);
            pPoly->r3 = SpriteColorAddClamp(BATTLE_PRIM_UNLIT_RGB, addR);
            pPoly->g3 = SpriteColorAddClamp(BATTLE_PRIM_UNLIT_RGB, addG);
            pPoly->b3 = SpriteColorAddClamp(BATTLE_PRIM_UNLIT_RGB, addB);
            pCopy->r0 = pPoly->r0;
            pCopy->g0 = pPoly->g0;
            pCopy->b0 = pPoly->b0;
            pCopy->r1 = pPoly->r1;
            pCopy->g1 = pPoly->g1;
            pCopy->b1 = pPoly->b1;
            pCopy->r2 = pPoly->r2;
            pCopy->g2 = pPoly->g2;
            pCopy->b2 = pPoly->b2;
            pCopy->r3 = pPoly->r3;
            pCopy->g3 = pPoly->g3;
            pCopy->b3 = pPoly->b3;
            break;
        }
        case BATTLE_PRIM_TEXTURED | BATTLE_PRIM_QUAD | BATTLE_PRIM_GOURAUD: {
            POLY_GT4 *pPoly = (POLY_GT4 *)pDst;
            POLY_GT4 *pCopy = (POLY_GT4 *)pDstCopy;

            pPoly->r0 = SpriteColorAddClamp(pSrc->entries[4].color.r, addR);
            pPoly->g0 = SpriteColorAddClamp(pSrc->entries[4].color.g, addG);
            pPoly->b0 = SpriteColorAddClamp(pSrc->entries[4].color.b, addB);
            pPoly->r1 = SpriteColorAddClamp(pSrc->entries[5].color.r, addR);
            pPoly->g1 = SpriteColorAddClamp(pSrc->entries[5].color.g, addG);
            pPoly->b1 = SpriteColorAddClamp(pSrc->entries[5].color.b, addB);
            pPoly->r2 = SpriteColorAddClamp(pSrc->entries[6].color.r, addR);
            pPoly->g2 = SpriteColorAddClamp(pSrc->entries[6].color.g, addG);
            pPoly->b2 = SpriteColorAddClamp(pSrc->entries[6].color.b, addB);
            pPoly->r3 = SpriteColorAddClamp(pSrc->entries[7].color.r, addR);
            pPoly->g3 = SpriteColorAddClamp(pSrc->entries[7].color.g, addG);
            pPoly->b3 = SpriteColorAddClamp(pSrc->entries[7].color.b, addB);
            pCopy->r0 = pPoly->r0;
            pCopy->g0 = pPoly->g0;
            pCopy->b0 = pPoly->b0;
            pCopy->r1 = pPoly->r1;
            pCopy->g1 = pPoly->g1;
            pCopy->b1 = pPoly->b1;
            pCopy->r2 = pPoly->r2;
            pCopy->g2 = pPoly->g2;
            pCopy->b2 = pPoly->b2;
            pCopy->r3 = pPoly->r3;
            pCopy->g3 = pPoly->g3;
            pCopy->b3 = pPoly->b3;
            break;
        }
        }
        pDst += (pSrc->outLen + 1) * 4;
        pDstCopy += (pSrc->outLen + 1) * 4;
        pSrc = (BattleModelPrim *)((u8 *)pSrc + (pSrc->len + 1) * 4);
    }
}

void BattleNoOp2(void) {
}

void BattleNoOp3(void) {
}

// One step of the scale ease: while the countdown runs, move the scale from
// where it started toward the target by an equal slice a frame, taking the slice
// out of the countdown left; once it is spent settle on the target. The scale is
// then published, negated on every other frame for the interlaced draw, and the
// task releases itself once it has settled at a zero scale with nothing left.
void BattleStepScaleTask(BattleScaleTask *pTask) {
    s32 step[3];

    if (pTask->framesLeft == 0) {
        pTask->current.vx = pTask->target.vx;
        pTask->current.vy = pTask->target.vy;
        pTask->current.vz = pTask->target.vz;
    } else {
        pTask->framesLeft--;
        step[0] = pTask->target.vx - pTask->start.vx;
        step[1] = pTask->target.vy - pTask->start.vy;
        step[2] = pTask->target.vz - pTask->start.vz;
        gte_lddp(pTask->framesLeft >> 1);
        gte_ldlvl(step);
        gte_gpf0();
        gte_stlvl(step);
        step[0] = step[0] / (pTask->halfLength >> 1);
        step[1] = step[1] / (pTask->halfLength >> 1);
        step[2] = step[2] / (pTask->halfLength >> 1);
        pTask->current.vx = pTask->target.vx - step[0];
        pTask->current.vy = pTask->target.vy - step[1];
        pTask->current.vz = pTask->target.vz - step[2];
    }
    pTask->frame++;
    if (pTask->frame & 2) {
        g_BattleDrawScaleX = -pTask->current.vx;
    } else {
        g_BattleDrawScaleX = pTask->current.vx;
    }
    if (pTask->frame & 2) {
        g_BattleDrawScaleY = -pTask->current.vy;
    } else {
        g_BattleDrawScaleY = pTask->current.vy;
    }
    if (pTask->frame & 2) {
        g_BattleDrawScaleZ = -pTask->current.vz;
    } else {
        g_BattleDrawScaleZ = pTask->current.vz;
    }
    if (pTask->current.vx == 0 && pTask->current.vy == 0 && pTask->current.vz == 0 && pTask->framesLeft == 0) {
        pTask->entry.onFreeCallback(pTask);
    }
}

void BattleFreeScaleTask(void *pEntry) {
    TimerWorkListRemoveTask(pEntry);
    HeapFree(pEntry);
    g_BattleScaleTask = NULL;
}

// Returns the one scale task, allocating it on first use and restarting the
// ease from wherever the scale currently sits on every later call.
BattleScaleTask *BattleGetScaleTask(void) {
    BattleScaleTask *pTask;

    if (g_BattleScaleTask == NULL) {
        pTask = (BattleScaleTask *)TimerWorkListAllocateTask(NULL,
                    sizeof(BattleScaleTask) - sizeof(WorkListEntry));
        TimerWorkListSetTaskCallback(pTask, BattleStepScaleTask);
        WorkListTaskSetOnFreeCallback(pTask, BattleFreeScaleTask);
        pTask->start.vx = 0;
        pTask->start.vy = 0;
        pTask->start.vz = 0;
        g_BattleScaleTask = pTask;
    } else {
        pTask = g_BattleScaleTask;
        pTask->start.vx = pTask->current.vx;
        pTask->start.vy = pTask->current.vy;
        pTask->start.vz = pTask->current.vz;
    }
    return pTask;
}

void BattleCreateTimedScaleTask(BattleScaleVector *pTarget, s32 frames) {
    BattleScaleTask *pTask = BattleGetScaleTask();

    pTask->target.vx = pTarget->vx;
    pTask->target.vy = pTarget->vy;
    pTask->target.vz = pTarget->vz;
    pTask->framesLeft = frames * BATTLE_TIMER_STEPS_PER_FRAME;
    pTask->halfLength = frames * BATTLE_TIMER_STEPS_PER_FRAME;
    BattleStepScaleTask(pTask);
}

// One step of the fade: while the timer runs, move the colour from the start
// toward the target in equal slices, and once it is spent settle on the target
// and release the task if the fade has ended on black.
void BattleStepScreenFade(void *pArg) {
    BattleScreenFadeTask *pTask = pArg;
    s32 step[3];

    if (pTask->timer == 0) {
        pTask->curR = pTask->targetR;
        pTask->curG = pTask->targetG;
        pTask->curB = pTask->targetB;
        if ((pTask->curR | pTask->curG | pTask->curB) == 0) {
            g_BattleScreenFadeTask->timerEntry.onFreeCallback(g_BattleScreenFadeTask);
        }
        return;
    }
    pTask->timer--;
    step[0] = pTask->targetR - pTask->startR;
    step[1] = pTask->targetG - pTask->startG;
    step[2] = pTask->targetB - pTask->startB;
    gte_lddp(pTask->timer >> 1);
    gte_ldlvl(step);
    gte_gpf0();
    gte_stlvl(step);
    step[0] = step[0] / (pTask->length >> 1);
    step[1] = step[1] / (pTask->length >> 1);
    step[2] = step[2] / (pTask->length >> 1);
    pTask->curR = pTask->targetR - step[0];
    pTask->curG = pTask->targetG - step[1];
    pTask->curB = pTask->targetB - step[2];
}

void BattleFreeScreenFadeTask(BattleScreenFadeTask *pTask) {
    WorkListRemoveTask(&pTask->drawEntry);
    TimerWorkListRemoveTask(&pTask->timerEntry);
    g_BattleScreenFadeTask = NULL;
}

// Draws the fade as one semi-transparent quad over the whole screen. The 0x50
// asked of the work buffer is more than the quad and its draw mode take.
void BattleDrawScreenFade(WorkListEntry *pEntry) {
    BattleScreenFadeTask *pTask = pEntry->unk4;
    u8 *pBuf = g_GfxCurWorkBuffer;
    POLY_F4 *pPoly;
    DR_MODE *pMode;

    if (pBuf + BATTLE_FADE_QUAD_WORK_SIZE >= g_GfxCurWorkBufferEnd) {
        return;
    }
    pPoly = (POLY_F4 *)pBuf;
    pMode = (DR_MODE *)(pBuf + sizeof(POLY_F4));
    g_GfxCurWorkBuffer = pBuf + sizeof(POLY_F4) + sizeof(DR_MODE);
    SetPolyF4(pPoly);
    SetSemiTrans(pPoly, 1);
    pPoly->r0 = pTask->curR;
    pPoly->g0 = pTask->curG;
    pPoly->b0 = pTask->curB;
    pPoly->x0 = -0x20;
    pPoly->y0 = -0x20;
    pPoly->x1 = BATTLE_SCREEN_WIDTH;
    pPoly->y1 = -0x20;
    pPoly->x2 = -0x20;
    pPoly->y2 = BATTLE_SCREEN_HEIGHT;
    pPoly->x3 = BATTLE_SCREEN_WIDTH;
    pPoly->y3 = BATTLE_SCREEN_HEIGHT;
    SetDrawMode(pMode, 0, 0, GetTPage(0, pTask->abr, 0, 0), NULL);
    AddPrim(g_GfxCurOT + 2, pPoly);
    AddPrim(g_GfxCurOT + 2, pMode);
}

void BattleStartScreenFadeOwnBuffer(s32 a0, s32 a1, u8 a2, u8 a3, u8 a4) {
    g_BattleScreenFadeOwnBuffer = 1;
    BattleStartScreenFade(a0, a1, a2, a3, a4);
    g_BattleScreenFadeOwnBuffer = 0;
}

// Starts a screen fade: on the first call the work-list task is set up and the
// fade runs from black, on a later one it restarts from the colour the last fade
// ended at. The task's length is twice the frame count the caller asks for,
// because the step counts it down twice per frame. Nothing happens while another
// subsystem is already driving a fade.
void BattleStartScreenFade(s32 frames, s32 abr, u8 r, u8 g, u8 b) {
    BattleScreenFadeTask *pTask;
    WorkListEntry *pDraw;

    if (g_BattleScreenFadeBlocked != 0) {
        return;
    }
    frames *= BATTLE_TIMER_STEPS_PER_FRAME;
    if (g_BattleScreenFadeOwnBuffer != 0) {
        if (g_BattleScreenFadeTask == NULL) {
            pTask = &g_BattleOwnedScreenFadeTask;
            g_BattleOwnedScreenFade = pTask;
            goto created;
        }
        pTask = g_BattleOwnedScreenFade;
        goto restart;
    } else if (g_BattleScreenFadeTask == NULL) {
        pTask = &g_BattleStaticScreenFadeTask;
        g_BattleScreenFadeTask = pTask;
    } else {
        pTask = g_BattleScreenFadeTask;
        goto restart;
    }
created:
    TimerWorkListAddTask(NULL, &pTask->timerEntry);
    pDraw = &pTask->drawEntry;
    WorkListAddTask(&pTask->timerEntry, pDraw);
    pTask->timerEntry.unk14 &= 0x7FFFFFFF; // clears the flagged bit the work list just set
    if (g_FlagTimerWorkListAdds != 0) {
        g_NumFlaggedTimerWorkListEntries--;
    }
    TimerWorkListSetTaskCallback(pTask, BattleStepScreenFade);
    WorkListSetTaskCallback(pDraw, BattleDrawScreenFade);
    WorkListTaskSetOnFreeCallback(pTask, BattleFreeScreenFadeTask);
    pTask->timerEntry.unk4 = pTask;
    pTask->drawEntry.unk4 = pTask;
    pTask->unk40 = 0;
    pTask->startR = 0;
    pTask->startG = 0;
    pTask->startB = 0;
    goto setTarget;
restart:
    pTask->startR = pTask->curR;
    pTask->startG = pTask->curG;
    pTask->startB = pTask->curB;
setTarget:
    pTask->abr = abr;
    pTask->targetR = r;
    pTask->targetG = g;
    pTask->targetB = b;
    pTask->length = frames;
    pTask->timer = frames;
    BattleStepScreenFade(pTask);
}

s32 BattleGetActorFlag41(void) {
    if (g_BattleScreenFadeTask != NULL) {
        return g_BattleScreenFadeTask->abr;
    }
    return 1;
}

void BattleStepImageTaskValue(BattleImageTask *pArg) {
    BattleImageTask *pTask = pArg;
    void (*pOnFree)(void *);
    s32 timer;
    s32 n;
    s32 num;
    s32 base;
    s32 delta;

    timer = pTask->timer;
    if (timer != 0) {
        n = timer - 1;
        num = n * 0x20 / pTask->length;
        pTask->timer = n;
        base = pTask->end;
        delta = (base - pTask->start);
        // one statement per step: folding the multiply, the divide and the
        // subtraction together puts each result in a fresh register
        delta = delta * num;
        delta = delta / 0x20;
        delta = base - delta;
        pTask->current = delta;
    } else if (pTask->current == 0) {
        pOnFree = pTask->timerEntry.onFreeCallback;
        pOnFree(pTask);
    }
}
void BattleFreeImageTask(BattleImageTask *pTask) {
    WorkListRemoveTask(&pTask->drawEntry);
    TimerWorkListRemoveTask(&pTask->timerEntry);
    HeapFree(pTask);
    g_BattleImageTask = 0;
    BattleUploadAndFreeImageResources();
}

// Re-applies the colour tint the image task eases whenever its value has moved
// since the last application.
void BattleApplyImageTaskTint(WorkListEntry *pEntry) {
    BattleImageTask *pTask = pEntry->unk4;

    if (pTask->applied != pTask->current) {
        pTask->applied = pTask->current;
        BattleSetActorRectParams(0, pTask->blendMode, 0x20 - pTask->current,
                      pTask->r, pTask->g, pTask->b);
    }
}


// Starts the image task's ease toward `end` over length frames, creating the task
// (and the colour tint table it applies) if none is running.
void func_800B3CD4(s32 end, s32 length, s32 blendMode, s16 r, u16 g, u16 b) {
    BattleImageTask *pTask;
    u8 *pBlock;

    if (g_BattleImageTask == NULL) {
        pTask = WorkListsAddTasks(sizeof(BattleImageTask), NULL, BattleStepImageTaskValue,
                                  BattleApplyImageTaskTint, BattleFreeImageTask);
        g_BattleImageTask = pTask;
        pBlock = HeapAlloc(0x1000, 1);
        SetTempStack(pBlock + 0xC00);
        BattleInitColorTintTable();
        ResetTempStack();
        HeapFree(pBlock);
        pTask->start = 0;
        pTask->applied = 0;
        pTask->current = 0;
    } else {
        pTask = g_BattleImageTask;
        pTask->start = pTask->current;
    }
    pTask->end = end;
    pTask->length = length * 2;
    pTask->timer = length * 2;
    pTask->r = r;
    pTask->g = g;
    pTask->b = b;
    pTask->blendMode = blendMode;
    BattleStepImageTaskValue(pTask);
}
// Copies the three actor-slot spawn areas of VRAM to the columns at x = 0x280,
// 0x240 and 0x200.
void func_800B3E04(void) {
    u8 *pBlock;

    pBlock = HeapAlloc(0x1000, 0);
    SetTempStack(pBlock + 0xF00);
    D_800C3C9C.x = 0x280;
    D_800C3C9C.y = 0x100;
    D_800C3C9C.w = 0x40;
    D_800C3C9C.h = 0x100;
    MoveImage(&D_800C3C9C, g_BattleActorSlotSpawnPos[0].x, g_BattleActorSlotSpawnPos[0].y);
    D_800C3C9C.x = 0x240;
    D_800C3C9C.y = 0x100;
    D_800C3C9C.w = 0x40;
    D_800C3C9C.h = 0x100;
    MoveImage(&D_800C3C9C, g_BattleActorSlotSpawnPos[1].x, g_BattleActorSlotSpawnPos[1].y);
    D_800C3C9C.x = 0x200;
    D_800C3C9C.y = 0x100;
    D_800C3C9C.w = 0x40;
    D_800C3C9C.h = 0x100;
    MoveImage(&D_800C3C9C, g_BattleActorSlotSpawnPos[2].x, g_BattleActorSlotSpawnPos[2].y);
    ResetTempStack();
    HeapFree(pBlock);
}
