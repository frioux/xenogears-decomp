#include "common.h"
#include "system/memory.h"
#include "system/archive.h"
#include "psyq/libgpu.h"
#include "psyq/libgte.h"
#include "system/controller.h"

// Bit of g_BattleOptionFlags that enables the extra entry BattleAppendExtraQueueEntry queues.
// owned by include/battle/actor.h; this unit carries its own externs and cannot include it
#define BATTLE_SLOT_BIT_COUNT 49

#define BATTLE_OPTION_EXTRA_ENTRY 0x10000
// Slot bits g_BattleSlotBits holds: BattleSetFlag10000IfAllSlotBitsSet tests every one.
// The screen size BattleSetScaleMatrix scales a requested size from.
#define BATTLE_SCREEN_BASE_WIDTH 320
#define BATTLE_SCREEN_BASE_HEIGHT 240

// Node of a singly linked list hung off a 0x98+ byte owner.
typedef struct BattleListNode {
    /* 0x00 */ u8 unk0[0x8C];
    /* 0x8C */ struct BattleListNode* pList;
    /* 0x90 */ struct BattleListNode* pNext;
    /* 0x94 */ struct BattleListNode* pHead;
} BattleListNode;

// Record pData in BattleMisc12Owner points at: the matrix BattleBuildScaledMatrixFromVectors fills.
typedef struct {
    /* 0x00 */ u8 unk0[0xC];
    /* 0x0C */ MATRIX matrix;
} BattleMisc12Data; // Size: 0x2C (only +0xC is reached)

// Owner struct whose field 4 holds the pointer to that record.
typedef struct {
    /* 0x0 */ u32 unk0;
    /* 0x4 */ BattleMisc12Data* pData;
} BattleMisc12Owner; // Size: 0x8

// 0x10-byte GPU tile packet: tag word (with its length byte), the primitive
// code word, then the position and size halfwords.
typedef struct {
    /* 0x0 */ u8 tag[3];
    /* 0x3 */ u8 len;
    /* 0x4 */ u32 code;
    /* 0x8 */ u16 x;
    /* 0xA */ u16 y;
    /* 0xC */ u16 w;
    /* 0xE */ u16 h;
} BattleTilePacket; // Size: 0x10

// Slot table entry, 0xF8 bytes, indexed by slot number: the draw environment
// BattleInitDrawEnvs fills with SetDefDrawEnv, the display environment
// BattleConfigureScreenDisplays fills with SetDefDispEnv (a copy of it goes to PutDispEnv), and
// the one-word root ordering table g_BattleRootOrderingTable points at. At +0x74
// it carries the semi-transparent 16x16 sprite prim BattleInitSlotDrawEntry
// initialises: tag with length 3 and code 0x7D (what setSprt16 does, plus the
// semi-transparency bit), x0/y0, then the u0/v0 halfword and the clut. The same
// prim is BattleTexBlock g_BattleTexturePrim in src/battling/main/misc1.c, which names
// the colour bytes r0/g0/b0.
typedef struct {
    /* 0x00 */ DRAWENV drawEnv;
    /* 0x5C */ DISPENV dispEnv;
    /* 0x70 */ u_long ot;
    /* 0x74 */ u8 tagAddr[3];
    /* 0x77 */ u8 len;
    /* 0x78 */ u8 r0;
    /* 0x79 */ u8 g0;
    /* 0x7A */ u8 b0;
    /* 0x7B */ u8 code;
    /* 0x7C */ u16 x0;
    /* 0x7E */ u16 y0;
    /* 0x80 */ u16 uv;
    /* 0x82 */ u16 clut;
    /* 0x84 */ u8 unk84[0x4C];
    /* 0xD0 */ DR_AREA drawAreaMode;   // draw area, from drawEnv.clip
    /* 0xDC */ DR_MODE drawOffsetMode; // draw offset, from drawEnv.ofs
    /* 0xE8 */ BattleTilePacket tile;  // the tile BattleConfigureScreenDisplays sets to the screen size
} BattleEntry; // Size: 0xF8

// Sprite set up by BattleInitSpritePrims: a drawing-area and a drawing-offset draw
// mode per draw buffer (0/1), plus a tile per buffer. The head is the record
// src/battling/main/misc14.c declares as Misc14DisplayWork (and misc13.c as
// Misc13Buffer): the double-buffered ordering table, prim area and their length.
typedef struct {
    /* 0x00 */ s32 unk0;
    /* 0x04 */ u_long* pOt[2];     // ordering table, one per draw buffer
    /* 0x0C */ u_long* pPrim[2];   // prim area, one per draw buffer
    /* 0x14 */ s16 count;          // ordering table length in words
    /* 0x16 */ u8 flags;
    /* 0x17 */ u8 depthShift;
    /* 0x18 */ DR_MODE drawAreaMode0;
    /* 0x24 */ DR_MODE drawAreaMode1;
    /* 0x30 */ DR_MODE drawOffsetMode0;
    /* 0x3C */ DR_MODE drawOffsetMode1;
    /* 0x48 */ BattleTilePacket tile0;
    /* 0x58 */ BattleTilePacket tile1;
} BattleSprite; // Size: 0x68

// The 0x9C-byte object BattleCreateObject allocates and BattleResetObject clears;
// src/battling/main/misc14.c declares the same record as Misc14ModelNode, and the
// links at 0x8C are the ones BattleAppendListEntry walks.
typedef struct {
    /* 0x00 */ u32 state;
    /* 0x04 */ void* pData;
    /* 0x08 */ void (*pUpdate)(void);
    /* 0x0C */ MATRIX localMatrix;
    /* 0x2C */ SVECTOR sourcePos;
    /* 0x34 */ VECTOR position;
    /* 0x44 */ SVECTOR rotation;
    /* 0x4C */ MATRIX rotMatrix;
    /* 0x6C */ MATRIX matrix;
    /* 0x8C */ BattleListNode* pList;
    /* 0x90 */ BattleListNode* pNext;
    /* 0x94 */ BattleListNode* pHead;
    /* 0x98 */ u32 unk98;
} BattleMisc12Obj; // Size: 0x9C

// g_BattleOptionFlags split the way BattleApplyOptionWord decodes it: a 4-bit mode
// word (which it compares against 1), the two vibration bits, the match count and
// the difficulty level.
typedef struct {
    /* 0x0:0  */ u32 mode : 4;
    /* 0x0:4  */ u32 player1Vibration : 1;
    /* 0x0:5  */ u32 player2Vibration : 1;
    /* 0x0:6  */ u32 matchCount : 7;
    /* 0x0:13 */ u32 difficultyLevel : 3;
    /* 0x0:16 */ u32 unk16 : 16;
} BattleOptionBits; // Size: 0x4

extern MATRIX g_BattleBaseMatrix;
extern MATRIX g_BattleScaleMatrix;
extern MATRIX g_BattleBaseMatrixCopy;

extern u32 g_BattleOptionFlags;
extern VECTOR g_BattleViewOrigin;
extern u8 g_BattleTransitionFlag;
extern u8 g_BattleDifficultyLevel;
extern u8 g_BattlePlayer1Vibration;
extern u8 g_BattlePlayer2Vibration;
extern u8 g_BattleMatchCount;
extern s16 g_BattleScreenWidth;
extern s16 g_BattleScreenHeight;
extern u8 g_BattleExtraEntries[];
extern u8 g_BattleExtraEntryQueued;
extern s32 g_BattleEntryCount;
extern s32 g_BattleHeapDumpScroll;
extern s32 D_800927F0;
extern u8** g_BattleEntries;
extern BattleEntry g_BattleDrawBuffers[];

extern void ArchiveReadFileToBuffer(s32 index, void* pBuffer, u32 arg2, u32 flags);
extern void func_8004546C(void* pDrmode, void* pRect);

extern u8 D_8009A134[];
extern u16 D_8009A13C;
extern s16 D_8009A13E;
extern u16 D_8009A140;
extern s16 D_8009A142;
extern u8 D_8009A144;
extern u16 D_8009A234;
extern s16 D_8009A236;
extern u16 D_8009A238;
extern s16 D_8009A23A;
extern u8 D_8009A23C;
extern BattleTilePacket D_8009A1C0;
extern BattleTilePacket D_8009A2B8;

extern void BattleSetSlotBit(void);
extern s32 BattleTestSlotBit(s32 slot);
extern void BattleAppendExtraQueueEntry(void);
extern s32 BattleSetFlag10000IfAllSlotBitsSet(void);
extern void BattleConfigureScreenDisplays(s32, s32);
extern void BattleInitDrawEnvs(s32, s32);
extern BattleMisc12Obj* BattleResetObject(BattleMisc12Obj* p);
extern void ModelSetScreenSize(s32, s32);
extern void BattleSetScaleMatrix(s32, s32);
extern void BattleBuildScaledMatrixFromVectors(MATRIX*, SVECTOR*, SVECTOR*, SVECTOR*);

// GTE scratch vectors BattleBuildScaledMatrixFromVectors builds the matrix from: the edge (result of
// every VectorNormal), the up vector taken from the caller's scale, and two
// working axes the OuterProduct12 calls fill.
extern VECTOR g_BattleMatrixWorkVector;
extern VECTOR g_BattleMatrixAxisY;
extern VECTOR g_BattleMatrixAxisZ;
extern VECTOR g_BattleMatrixAxisX;

void BattleSetFlag10000(void) {
    u32 value;
    u32* pFlags;

    pFlags = &g_BattleOptionFlags;
    value = *pFlags;
    *pFlags = value | BATTLE_OPTION_EXTRA_ENTRY;
}

void BattleAppendExtraQueueEntry(void) {
    if ((g_BattleOptionFlags & BATTLE_OPTION_EXTRA_ENTRY) == 0) {
        return;
    }
    if (g_BattleExtraEntryQueued != 0) {
        return;
    }
    g_BattleExtraEntryQueued = 1;
    g_BattleEntries[g_BattleEntryCount++] = g_BattleExtraEntries;
}

s32 BattleSetFlag10000IfAllSlotBitsSet(void) {
    s32 slot;
    u32 value;
    u32* pFlags;

    for (slot = 0; slot < BATTLE_SLOT_BIT_COUNT; slot++) {
        if (slot != 0x16) {
            if (BattleTestSlotBit(slot) == 0) {
                return 0;
            }
        }
    }
    pFlags = &g_BattleOptionFlags;
    value = *pFlags;
    *pFlags = value | BATTLE_OPTION_EXTRA_ENTRY;
    BattleAppendExtraQueueEntry();
    return 0;
}



/* PARK 86.96% at retail's exact 184 bytes / 46 insns (retail: 184 / 46). Every
   instruction is retail's except the POSITION of three of the four dead stores:
   retail parks `sw a2 / sw a1 / sw a0` together after `and t0,v1,t0`, just before
   the difficulty field's `andi/sll/or`; ours puts each `sw` right after the next
   field's `and` (sw a2 after `and a1,a2,a1`, and so on). `sw v1` and `sw t0` match.
   Mechanism (round 492/660): cc1's RTL for this body is ONE lw plus all FIVE stores
   at the block end (that is what -fno-schedule-insns2 prints, 73.78%), so sched2 is
   what lifts each store forward into the next field's chain gap. Retail's sched2 left
   the four dead stores after the last load instead. The store placement therefore has
   no source handle, and no available compiler reproduces it.
   Spellings measured AT 86.96 (store layout identical to each other): this bitfield
   body; g_BattleOptionFlags declared BattleOptionBits and assigned directly;
   per-statement casts; the five assignments as one comma expression; two locals (a
   u32* then the cast); an empty do { } while (0); between the matchCount and
   difficultyLevel assignments; gcc-2.6.0 -O2 -G0; and a 3-minute permuter run (its
   only winning edit was a constant-1 local, score unchanged).
   WORSE: each assignment in its own do { } while (0); 51.80 / 188 / 47 (the region
   boundary makes cc1 copy the chain value into $a0); five u32 temps then five stores
   73.13 / 168 / 42 (gcc deletes four dead stores); volatile u32* 64.43; the m2c
   spelling (four chain temps storing at the end, masks on the symbol) 62.39 / 176 /
   44; -O1 37.78; gcc-2.7.2-cdk -G0 84.13.
   ROUND 676, two new negatives, and together they show the trade is exactly between
   retail's registers and retail's store position:
   - `volatile BattleOptionBits*` for the first four assignments with a plain cast for
     the last: 61.72 / 200 / 50. A volatile bitfield store re-reads the word, so cse
     cannot merge the loads and four extra lw appear. Retail has ONE lw, so its fields
     cannot be volatile.
   - reading g_BattleDifficultyLevel into a u32 local at the top and storing
     `level & 7`: 84.35 / 180 / 45. This one DOES put all five stores at the block end,
     retail's position, but the extra live-across-the-stores pseudo makes gcc coalesce
     the whole chain into $v1 and then drop the fifth store as redundant - 45 insns, so
     it can never link.
   ROUND 697, the store cluster IS reachable, and its price is four instructions:
   - reading the four globals as `*(volatile u8*)&g_BattleX & mask`: 90.87 / 200 / 50.
     This reproduces retail's cluster exactly (sw a2 / sw a1 / sw a0 / sw v1 all between
     `and t0,v1,t0` and `andi v0,7`) but cc1 keeps the volatile read in a register, so
     each load becomes lui+addiu+lbu instead of retail's lui+lbu: four `addiu`, 200
     bytes, unlinkable. `*(u8*)&g_BattleX` (no volatile) is folded back to the symbol
     load by cse and measures 46 insns / 86.96, byte-identical to this body.
   - `extern volatile u8` for the four globals: byte-identical to this body at 86.96.
     A volatile DECLARATION folds to the same `lbu %lo(sym)`, so volatility is not the
     sched2 dependence retail's schedule saw; the cluster only appears when the load
     acquires a register base, and that base is what costs the four `addiu`.
   So the 184-byte body with retail's store positions does not exist: the cluster and
   retail's two-insn symbol loads are mutually exclusive. Best stays the body below,
   with retail's five distinct value registers ($a2,$a1,$a0,$v1,$t0).
   ROUND 717, three more negatives: hoisting all four u8 globals into u32 locals, then
   the five field assignments, is 73.13 / 168 / 42 (the hoist deletes the loads that sit
   between the stores, so cse drops four of the five as redundant); hoisting only
   g_BattleDifficultyLevel, as a u8, is 84.35 / 180 / 45 (the stores land in retail's
   cluster but sw v1 is deleted); -fschedule-insns (pre-RA scheduler on top of -O2) is
   86.96, the same schedule. The `sw a2/sw a1/sw a0` cluster needs a memory load between
   every adjacent pair of stores, and with 2-insn symbol loads sched2 spends those gaps on
   the stores instead.
   ROUND 745 (redo lane) un-parked and re-measured 86.96 / 184 / 46 - the identical diff
   (sw a2/sw a1/sw a0 one chain step early, sw v1 and sw t0 in place) - and re-measured
   the m2c draft fresh at 62.39 / 176 / 44, so this body stays the best. Two spellings
   this round confirms are NOT the handle: the -fno-schedule-insns2 RTL keeps all five
   adjacent stores at the same 184 bytes (73.78%), so gcc does not delete them there and
   the cluster is pure sched2 placement; and the chain values must be five distinct
   pseudos, so any raw-mask `u32*` spelling collapses to one register rather than moving
   the stores. Best remains the body below. */
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battling/nonmatchings/main/misc12", func_80088A40);
#else
void func_80088A40(void) {
    BattleOptionBits* pFlags;
    if (g_BattleTransitionFlag == 0) {
        return;
    }
    pFlags = (BattleOptionBits*)&g_BattleOptionFlags;
    pFlags->mode = 1;
    pFlags->player1Vibration = g_BattlePlayer1Vibration & 1;
    pFlags->player2Vibration = g_BattlePlayer2Vibration & 1;
    pFlags->matchCount = g_BattleMatchCount & 0x7F;
    pFlags->difficultyLevel = g_BattleDifficultyLevel & 7;
}
#endif











void BattleApplyOptionWord(void) {
    u32 flags;
    u32* pFlags;
    s32 i;
    u8* pSlotBits;

    if (g_BattleTransitionFlag == 0) {
        return;
    }
    pFlags = &g_BattleOptionFlags;
    flags = *pFlags;
    g_BattleExtraEntryQueued = 0;
    if ((flags & 0xF) == 1) {
        g_BattlePlayer1Vibration = (flags >> 4) & 1;
        g_BattlePlayer2Vibration = (flags >> 5) & 1;
        g_BattleMatchCount = (flags >> 6) & 0x7F;
        g_BattleDifficultyLevel = (flags >> 13) & 7;
        if (flags & BATTLE_OPTION_EXTRA_ENTRY) {
            i = 7;
            // g_BattleSlotBits is the eight-byte slot-bit array that starts just
            // below the option word, so its last byte is pFlags - 1.
            pSlotBits = (u8*)pFlags - 1;
            for (; i >= 0; i--) {
                *pSlotBits-- = 0;
            }
        }
    } else {
        g_BattlePlayer1Vibration = 0;
        g_BattlePlayer2Vibration = 0;
        g_BattleMatchCount = 2;
        g_BattleDifficultyLevel = 0;
        func_80088A40();
    }
}

void BattleMarkSlotAndQueueIfAllMarked(void) {
    BattleSetSlotBit();
    BattleSetFlag10000IfAllSlotBitsSet();
}

INCLUDE_ASM("asm/battling/nonmatchings/main/misc12", func_80088BFC);

/* DATUM: the label is an array of pointers, not a function, so this stub cannot
   become C. Retail's first word is 0x800852C4 = &func_800852C4 (file 0x1910C);
   the code starts at +4 and is `D_800927F0 = Vsync(1)` (10 insns), the
   DrawSyncCallback that BattleInitGraphics installs below. func_80088E90 reads
   the label as a pointer array (%lo(func_80088BFC)(%at) indexed by D_80050618)
   and BattleInitGraphics takes its address plus 4. No C statement emits that
   word inside a code range, and splat will not split the span: a symbol at
   0x80088C00 comes out as a nested glabel inside this stub's .s (measured round
   649 with func_80088C00 in symbol_addrs; battling.bin stayed byte-identical),
   so the +4 function cannot become its own unit without a config/battling.yaml
   subsegment split. Leave it as an INCLUDE_ASM stub. */

void BattleDebugScrollHeapDump(void) {
    u16 buttons;

    buttons = g_C1ButtonState;
    if (buttons & CTRL_BTN_L1) {
        g_BattleHeapDumpScroll++;
    }
    if (buttons & CTRL_BTN_L2) {
        g_BattleHeapDumpScroll--;
    }
    if (g_BattleHeapDumpScroll < 0) {
        g_BattleHeapDumpScroll = 0;
    }
    HeapDebugDump(1, g_BattleHeapDumpScroll, 10,
                  HEAP_DEBUG_PRINT_NO | HEAP_DEBUG_PRINT_ADDRESS | HEAP_DEBUG_PRINT_SIZE |
                      HEAP_DEBUG_PRINT_GETADD | HEAP_DEBUG_PRINT_CONTENTS |
                      HEAP_DEBUG_PRINT_TOTAL_FREE_SIZE);
}

void BattleInitSlotDrawEntry(s32 slot) {
    BattleEntry* pEntry;

    pEntry = &g_BattleDrawBuffers[slot];
    pEntry->len = 3;
    pEntry->code = 0x7D;
    pEntry->uv = 0x3000;
    pEntry->clut = GetClut(0x3F0, 0xC0);
}

extern void* func_80088BFC[];
extern u8 g_BattleHeapContentTypes[];
extern s32 g_DebugTable;
extern BattleEntry* g_BattleDrawSlot;
extern BattleEntry* g_BattleDisplaySlot;
extern s32 g_BattleDebugDrawMode;
extern s16 g_BattleFrameWaitCount;
extern s32 g_BattleMultiplyNodeMatrices;
extern u16 g_BattleDebugFlags;
extern s32 g_BattleDrawFlags;
extern void (*g_BattleDebugDrawCallback)(void*);
extern u8 g_BattleDrawBufferIndex;
extern u8 g_BattleControlFlags;
extern void* FontLoadFont(s32, s32, s32, s32, s32, u32, s32, s32, s32, s32, void*);
extern void BattleSetTpage(s32, s32);
extern void BattleSetClut(s32, s32);
extern void BattleInitSoundSlots(void);

void BattleInitGraphics(void) {
    RECT rect;


    DrawSyncCallback((void (*)())((u8*)func_80088BFC + 4));
    InitGeom();
    HeapChangeCurrentUser(HEAP_USER_SUGI, (char**)g_BattleHeapContentTypes);
    ArchiveSetIndex(ARCHIVE_DIR_BATTLE_ENTRIES, 0);
    FontLoadFont(4, 2, 0x138, 0xDA, 0x14, 1, 0x3C0, 0x1F0, 0x3C0, 0x1EF, 0);
    BattleInitSlotDrawEntry(0);
    BattleInitSlotDrawEntry(1);
    switch (g_DebugTable) {
    case -1:
        g_BattleDebugDrawMode = 2;
        break;
    case 0:
        g_BattleDebugDrawMode = 1;
        break;
    default:
        g_BattleDebugDrawMode = 0;
        break;
    }
    g_BattleDrawSlot = g_BattleDrawBuffers;
    g_BattleDisplaySlot = &g_BattleDrawBuffers[1];
    BattleSetTpage(-1, -1);
    BattleSetClut(-1, -1);
    g_BattleFrameWaitCount = 2;
    g_BattleMultiplyNodeMatrices = 1;
    g_BattleDebugDrawCallback = 0;
    g_BattleDrawFlags = 0;
    g_BattleDrawBufferIndex = 0;
    g_BattleControlFlags = 0;
    g_BattleDebugDrawCallback = 0;
    g_BattleDebugFlags = 7;
    BattleInitSoundSlots();
}

extern u_long* g_BattleRootOrderingTable;
extern s32 D_80050618;
extern s32 g_BattleFramePolyCount;
extern s32 g_BattleEmittedPacketCount;
extern char D_800706AC[];
extern char D_800706C0[];
extern char D_800706D4[];
extern void* BattleCreateWorkBlock(void* pEntry, u32 arg1, u32 stackTop, s32 size);
extern void func_8008BB3C(void* pWork);
extern void GameCheckAndHandleSoftReset(void);
extern void FontDrawLetters(void* pOt);
extern void FontSetColor(s32 red, s32 green, s32 blue);
extern s32 Vsync(s32 mode);
extern void BattleReleaseFinishedSoundSlots(void);
extern void BattleCompactOrderingTable(s32 limit);
extern void BattleCaptureTimerCount(void);
extern int g_SpuChannelMaskReload __asm__("g_SpuChannelMask");

/* Best attempt: objdiff 96.84% at 812 bytes against retail's 816 (203 vs 204 insns),
   with the frame of 0x40, the 0x14-byte DISPENV copy to sp+0x10 as five lwl/lwr +
   swl/swr pairs, the draw-buffer toggle, every call in order and the divu/mflo rate.
   Round 397 took this from 91.13% to 96.84% with ONE source change: the byte-index
   round-trip needs its own QImode local -
       u8 drawIndex = (drawFlags + 1) & 1;
       g_BattleDrawBufferIndex = drawIndex;
       ... pSlot = &pBuf[drawIndex];
   Spelling it as g_BattleDrawBufferIndex = (drawFlags + 1) & 1; and indexing with
   the global instead lets cc1 substitute the SImode value it already holds, which
   drops retail's andi 0xFF and moves the sb after the g_BattleDisplaySlot store
   (91.13%). The u8 local keeps the value QImode, so the sb sits in retail's place
   and the index use zero-extends, giving retail's andi a0,a0,0xFF.
   What is left, in order of cost:
   - retail's preheader has a DEAD lw of g_SpuChannelMask (lui v0 + lw v0, 8 bytes,
     never read: the loop's first sll overwrites $v0). Initialising prevMask there
     makes the load live in a callee-saved register instead; making either read of
     g_SpuChannelMask plain or volatile in every combination measured here does not
     produce the dead pair, so the loop pass does not hoist it. prevMask is read
     before it is written on the first iteration (subu v1,v1,s3), so the retail
     source read an uninitialised variable and the dead load is not its initialiser.
   - prevMask and pWork hold retail's two registers SWAPPED (retail $s2 = work,
     $s3 = prevMask; here $s3/$s2). Declaring prevMask before pWork and the reverse
     changes nothing: it is a global-alloc priority tie.
   - retail re-forms the g_BattleDrawBuffers base into $v1 between the two address
     computations, ours sits at the loop top in $a2. Dropping the pBuf local and
     indexing g_BattleDrawBuffers directly measures 93.68% at 820 bytes (one
     instruction OVER retail), so the pBuf local stays, and its live use at the end
     of the loop (PutDispEnv(pBuf = &disp)) is the one unrealistic line in the body:
     it is what keeps the base out of a callee-saved register instead of costing a
     fifth saved register (88.17%).
   A 4-minute permuter run from the 91.13% body found only that embedded assignment. */

/* ROUND 420 re-measure: 96.84% at 812 bytes / 203 insns against retail's 816 / 204,
   47 differing lines. Tried the three spellings of the prevMask read that the note
   above left unquantified, on this exact body:
   - prevMask = g_SpuChannelMask (plain): 96.94% at 800 / 200 - cse MERGES it with
     the divu's read, so the loop loses both of retail's loads and gains a
     move in the beqz delay slot.
   - prevMask = *(u32 *)&g_SpuChannelMask (non-volatile pointer cast): same 800 /
     200. A standalone cc1_probe keeps TWO loads for this spelling (the pointer
     access sets MEM_IN_STRUCT_P, so cse cannot merge them), but inside this loop
     cc1 merges them anyway, so it is not a route to retail's two direct-form
     loads here.
   - prevMask = *(volatile s32 *)&g_SpuChannelMask (parked): 812 / 203, the only
     spelling that keeps both loads, but a volatile MEM makes cc1 put the address
     in a register (lui a1 / addiu a1,a1,0 / lw s2,0(a1)) where retail has the
     direct lui s3 / lw s3,%lo(s3) form. Retail's two unmerged loads in one
     basic block therefore came from a MEM-flag difference (a struct/array access
     of the mask) that this unit has no declaration for.
   The other two residuals are unchanged and independent: pWork/prevMask hold
   retail's two callee-saved registers swapped, and ours hoists the
   g_BattleDrawBuffers base into $a2 at the loop top where retail re-forms it into
   $v1 between the two address computations. Three independent allocation
   coincidences plus a compiler artifact (retail's dead preheader lw of
   g_SpuChannelMask) - not reachable from source, so the stub stays. */
// ROUND 434 re-measure: unchanged at 96.84% / 812 bytes / 203 insns against retail's
// 816 / 204, 47 differing lines. Two more measured negatives on retail's TWO unmerged
// reads of g_SpuChannelMask in one basic block, both with cc1_probe.sh on this unit's
// flags:
// - an AGGREGATE read of the same symbol does NOT block cse: g_Sym[0] with the symbol
//   declared as an array, and a struct member at offset 0, both merge to ONE load, so
//   "the unit has no aggregate declaration for the mask" is not the missing piece.
// - declaring the symbol itself volatile does keep both loads but emits the maspsx macro
//   form "lw rd,g_Sym" inside #.set volatile (maspsx expands it through $at), not
//   retail's -G0 split form "lui rd,%hi / lw rd,%lo(rd)".
// The instruction count cannot be reconciled either: the parked body is one short, and
// retail's dead preheader load (lui v0 / lw v0) plus a volatile read costing
// lui+addiu+lw lands one OVER; every measured combination is 203 or 205, never 204.
// ROUND 435 re-measure: unchanged at 96.84% / 812 bytes / 203 insns against retail's 816 / 204.
// One new measured shape of the same wall: holding the mask in a SOURCE POINTER
// (pMask = &g_SpuChannelMask before the loop, *pMask at both loop uses) does reach retail's
// 204 insns, but the address then has to live across the calls, so it costs a FIFTH
// callee-saved register (s4 save/restore) and 93.98% / 812 bytes / 65 differing lines. Any
// spelling that keeps both loop loads alive needs a register retail does not spend, which is
// why the direct -G0 lui+lw form is the only one that fits and cse then merges the two reads.
// ROUND 610 re-measure: unchanged at 96.84% / 812 bytes / 203 insns against retail's 816 / 204.
// New measured negatives this round, both complete compiles of this exact body:
// - gcc-2.7.2-cdk-psx -G0 scores 47.91 (the unit is not a cdk unit) and gcc-2.6.0-psx -G0 scores
//   96.84, identical to the unit flags, so the store/load residual is not a preset question.
// ROUND 641 re-measure: 96.84% -> 98.14% / 808 bytes / 202 insns against retail's 816 / 204,
// 52 differing lines. The one new lever (measured, and written up in tools/rounds/levers.md):
// the prevMask reload is spelled through a SECOND SCALAR DECLARATION AT THE SAME ADDRESS with an
// `__asm__` label (g_SpuChannelMaskReload), which keeps BOTH of retail's reads of
// g_SpuChannelMask unmerged by cse AND in gcc's own direct -G0 form. The old parked spelling,
// *(volatile s32 *)&g_SpuChannelMask, cost a third instruction for the address
// (lui a1 / addiu a1,0 / lw s2,0(a1)) where retail has the two-instruction lui s3 / lw s3,%lo(s3);
// the alias is a distinct gcc object with a single-instruction symbolic MEM, so its load prints as
// maspsx's `lw s2,sym` macro and expands to retail's lui/lw pair, reloc name unchanged.
// The 2 remaining instructions of the size gap are retail's DEAD preheader load (lui v0 / lw v0 of
// g_SpuChannelMask at 0x80088EDC, result never read: the loop's first sll overwrites $v0, and s3 is
// read by the first iteration's subu before its own reload, so retail's source read an
// uninitialised local). cc1 deletes a dead read - probed with cc1_probe.sh on this unit's own flags,
// `deadMask = g_SpuChannelMask; f();` emits no load at all, and the
// a-dead-field-read-round-tripped-through-a-parameter lever says a dead load only survives when a
// store keeps it (there is no store here) - so retail's 204 bytes are not reachable and the stub stays.
// Residuals left, all register ties: pWork/prevMask hold retail's two callee-saved registers swapped
// ($s2/$s3), the divu's 60-constant and the g_BattleDebugFlags test mirror retail's ($v0 vs $a0),
// and ours hoists the g_BattleDrawBuffers base into $a2 at the loop top where retail re-forms it
// into $v1 between the two address computations.
// ROUND 661 redo (park lane): re-measured the round-641 body as 98.14% / 808 bytes / 202 insns against retail's 816 / 204, 52 differing lines - unchanged. One new measurement, and it closes the base-position residual: dropping the pBuf local and indexing g_BattleDrawBuffers at both sites (the round-457 two-array-site form of the count-gated hoist lever) DOES hit retail's exact 816 bytes / 204 insns, but at 94.98%, because loop.c still hoists the base - now into $s3, which pushes pWork to a fifth save ($s4 save/restore pair): the two instructions that replaced retail's dead preheader load. So the hoist is not declined at two sites in this loop and retail's in-body lui/addiu into $v1 cannot be spelled; keep the pBuf local. Remaining residuals are the three named register ties (retail's dead preheader lw, pWork/prevMask $s2/$s3 swapped, the divu's 60-constant and g_BattleDebugFlags test mirroring retail's $v0 into $a0).
// ROUND 693 re-measure (park lane): unchanged at 98.14% / 808 bytes / 202 insns against retail's 816 / 204.
// One new measurement on the dead preheader load, the 8 bytes that keep this body from linking: SEEDING
// prevMask in the preheader (`prevMask = g_SpuChannelMask;` after BattleCreateWorkBlock) DOES reach retail's
// exact 816 bytes / 204 insns, but at 97.52% (a 34-line diff instead of 52), because the seed load goes into
// prevMask's own callee-saved register ($s2 here) and is LIVE, so retail's dead `lui v0 / lw v0` is still
// not produced and the pWork/prevMask $s2/$s3 tie and the 60/flags $a0/$v0 tie both stay swapped. It also
// removes the uninitialised read the parked body relies on, so it is the more honest body but the worse one;
// kept the 98.14% body. Confirms round 641's conclusion from a second direction: the only way to the 8 bytes
// is a dead read of g_SpuChannelMask that cc1 will not delete, and every such spelling (volatile alias,
// pointer local, seed) either costs a third instruction for the address or forces a live callee-saved value.
// Also screened this round on the round-693 body: gcc-2.6.0-psx -O2 -G0 scores 98.14, identical to the unit's
// own flags, so this function is not a preset-split candidate (round 610 measured the same identity on the
// older 96.84% body, and cdk -G0 was already 47.91). The 8 bytes are a source wall, not a compiler one.
// ROUND 742 re-measure (park lane): unchanged at 98.14% / 808 bytes / 202 insns against retail's 816 / 204.
// Two new spellings of the seed closed, both re-measured on this exact body:
// - the preheader seed written through the `__asm__` alias (`prevMask = g_SpuChannelMaskReload;` after
//   BattleCreateWorkBlock) is BYTE-IDENTICAL to round 693's plain seed: 97.52% / 816 / 204, 34 rows. The
//   alias only keeps the two IN-LOOP reads unmerged; as a preheader initialiser it is still one live
//   callee-saved value, so retail's dead $v0 pair does not appear and the honest 816-byte body stays
//   the worse score. (That 816-byte body is also the one that carries retail's exact size; its 34 rows are
//   the same three ties, with the mask load and the 60 constant landing in $a0/$v1 against retail's
//   $v1/$a0 and no fifth register, so a tie fix there would still need the seed dropped to be retail's.)
// - swapping which of the two loop reads uses the alias (`60 / (g_SpuChannelMaskReload - prevMask)` with
//   `prevMask = g_SpuChannelMask;`) is 98.14% / 808 / 202 with the identical 52 rows - the alias' only job
//   is to be a different gcc object, and either side can carry it.
// best 98.14% / 808 bytes / 202 insns vs retail's 816 / 204: retail's dead preheader lw of g_SpuChannelMask + three allocator ties; see the note above.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battling/nonmatchings/main/misc12", func_80088E90);
#else
void func_80088E90(void) {
    DISPENV disp;
    BattleEntry* pBuf;
    BattleEntry* pSlot;
    void* pWork;
    s32 drawFlags;
    u32 prevMask;
    u32 frameRate;
    s32 frameCount;
    u8 drawIndex;

    BattleInitGraphics();
    pWork = BattleCreateWorkBlock(func_80088BFC[D_80050618], 0, 0x801FE000, 0x400);
    for (;;) {
        drawFlags = g_BattleDrawFlags;
        g_BattleFramePolyCount = 0;
        g_BattleEmittedPacketCount = 0;
        pBuf = g_BattleDrawBuffers;
        drawIndex = (drawFlags + 1) & 1;
        g_BattleDrawBufferIndex = drawIndex;
        g_BattleDisplaySlot = &pBuf[drawFlags & 1];
        g_BattleDrawFlags = drawFlags + 1;
        pSlot = &pBuf[drawIndex];
        g_BattleDrawSlot = pSlot;
        g_BattleRootOrderingTable = &pSlot->ot;
        disp = pSlot->dispEnv;
        GameCheckAndHandleSoftReset();
        TermPrim(g_BattleRootOrderingTable);
        if ((g_BattleDebugFlags & 0x10) && (g_BattleDebugDrawCallback != 0)) {
            g_BattleDebugDrawCallback(g_BattleRootOrderingTable);
        }
        FontDrawLetters(g_BattleRootOrderingTable);
        func_8008BB3C(pWork);
        BattleReleaseFinishedSoundSlots();
        HeapTickDelayedFree();
        if (g_BattleControlFlags & 1) {
            AddPrim(g_BattleRootOrderingTable, &g_BattleDrawSlot->tile);
        }
        frameCount = Vsync(1);
        frameRate = 60 / (g_SpuChannelMask - prevMask);
        prevMask = g_SpuChannelMaskReload;
        if (g_BattleDebugFlags & 8) {
            BattleDebugScrollHeapDump();
        }
        if (g_BattleDebugFlags & 1) {
            FontPrintf(D_800706AC, g_BattleEmittedPacketCount, g_BattleFramePolyCount);
        }
        if (g_BattleDebugFlags & 2) {
            FontPrintf(D_800706C0, frameCount, D_800927F0);
        }
        if (g_BattleDebugFlags & 4) {
            FontPrintf(D_800706D4, frameRate);
        }
        FontSetColor(0xFF, 0xFF, 0xFF);
        BattleCompactOrderingTable(g_BattleFrameWaitCount);
        Vsync(g_BattleFrameWaitCount);
        BattleCaptureTimerCount();
        DrawSync(0);
        PutDispEnv(pBuf = &disp);
        DrawOTagEnv(g_BattleRootOrderingTable, &g_BattleDrawSlot->drawEnv);
    }
}
#endif

void* BattleLoadArchiveEntry(s32 entryIndex) {
    void* pBuffer;

    pBuffer = HeapAlloc(ArchiveDecodeSize(entryIndex), 1);
    ArchiveReadFileToBuffer(entryIndex, pBuffer, 0, 0);
    return pBuffer;
}

void BattleSetScaleMatrix(s32 w, s32 h) {
    s32 scaleW;
    s32 scaleH;

    scaleW = (w << 12) / BATTLE_SCREEN_BASE_WIDTH * h / w;
    scaleH = (h << 12) / BATTLE_SCREEN_BASE_HEIGHT * h / w;
    g_BattleBaseMatrixCopy = g_BattleBaseMatrix;
    g_BattleScaleMatrix = g_BattleBaseMatrix;
    g_BattleScaleMatrix.m[0][0] = scaleW;
    g_BattleScaleMatrix.m[1][1] = scaleH;
}


/* Best attempt: objdiff 97.91% at 508 bytes / 127 insns against retail's
   516 / 129, so it cannot link (the note below used to say 512; re-measured round
   420). The tile packet is a BattleTilePacket at D_8009A1C0 and the 16-byte copy is
   D_8009A2B8 = D_8009A1C0; typing both under that ONE symbol is what makes the body
   work at all - with the tile fields as separate D_8009A1C3/1C4/1C8/1CA/1CC/1CE
   externs the copy's loads look independent of those stores, sched2 hoists the
   copy above them and the body is 79.77%.
   The whole residual is TWO copies: retail does "move v0,s2 / sh v0,0x1CC" and
   "move v0,s1 / ... / sh v0,0x1CE" where ours stores sh s2 / sh s1 in place. A
   sweep of rd/th truncation spellings with cc1_probe.sh on this unit's own flags
   (a snippet carrying the two SetDefDispEnv calls, the g_BattleScreenWidth store,
   the BattleSetScaleMatrix call and the whole tile tail) folds ALL of them to
   sh $sN: plain, u16 locals assigned just before the stores, u16 locals assigned
   at entry and live across the calls, u16 locals assigned at the store site, a
   u16* field pointer, w & 0xFFFF, and u16 locals declared one per store. Earlier
   rounds added a u16/s16 cast, a shared s32 temp, bitfields, a volatile field and
   2.6.0 / 2.7.2-cdk to that list. The ONE construct that makes cse build a fresh
   HImode pseudo is reading the value back out of an s16 global
   (D_8009A1C0.w = g_BattleScreenWidth after g_BattleScreenWidth = w), and that is
   not retail: it needs two more scratch registers and measures 94.77% at 524.
   Conclusion unchanged: retail's copies came from a TU-level construct this unit
   does not have, so 97.91% is the source ceiling and the stub stays. */
// ROUND 434: THE TWO MISSING MOVES ARE A COMPILER VERSION, NOT A SOURCE CEILING - under
// gcc 2.6.0 this body is instruction-for-instruction retail. Re-measured on the unit's
// own flags: 97.91% at 508 bytes / 127 insns against retail's 516 / 129, residual still
// retail's "move v0,s2" before "sh v0,0x1CC" and "move v0,s1" before "sh v0,0x1CE":
// 2.6.0 materialises the truncated halfword in a fresh register where 2.7.2 coalesces
// the subreg.
// Round-434 measurement: try_flags.sh scores this body 99.53% under gcc-2.6.0-psx -O2
// -G0, and an objdump diff of that object against expected/asm/battling/main/misc12.s.o
// (hand-built: cpp, cc1 2.6.0, maspsx --run-assembler) shows the instruction stream,
// registers, frame and branch targets IDENTICAL. The 0.47% is only that the tile stores
// name D_8009A1C0 with addends 3/4/8/A/C/E where retail's object relocs the individual
// field symbols D_8009A1C3/1C4/1C8/1CA/1CC/1CE; both resolve to the same addresses, so
// the linked bytes are identical. 2.7.2-cdk does not compile this unit. 2.6.0 at -G4 or
// -G8 scores the same 99.53 here but drops BattleSetFlag10000 to 44.86, so -G0 stays.
// The unit cannot switch wholesale: under 2.6.0 -G0 BattleSetMatrixFromPoints falls
// 100.00 -> 91.63 (real: its loads come out lhu where retail has lw) and
// BattleBuildScaledMatrixFromVectors 100.00 -> 94.71, so misc12 is a MIXED unit and this
// function needs a preset split: range [0x19840, 0x19A44) as its own 2.6.0 file, with
// the 0x18E50 head and the 0x19A44 tail left on XenoBattlingNoGp.
// Also measured round 434: the untyped spelling (separate D_8009A1C3/1C4/1C8/1CA/1CC/1CE
// externs instead of the BattleTilePacket) is 81.40% under 2.6.0 and fails to compile
// under the unit flags, so the typed tile stores plus the D_8009A2B8 copy are the body.
// ROUND 435 re-measure: unchanged 97.91% at 508 bytes / 127 insns against retail's 516 / 129;
// the residual is retail's two `addu v0,sN,zero` before the sh stores of the tile's w and h,
// and (u16) casts on those two stores measure byte-identically. Full-unit try_flags.sh screen
// under gcc-2.6.0-psx -O2 -G0: this body 99.53 (instruction-identical, reloc naming only -
// round 434), BattleSetFlag10000 and eight other matched functions stay 100.00, but
// BattleSetScaleMatrix 99.86 -> 97.85, BattleBuildScaledMatrixFromVectors 98.99 -> 94.71 and
// BattleSetMatrixFromPoints 100.00 -> 91.63, so the unit still cannot switch wholesale and
// the fix stays the split named above (this function's range as its own 2.6.0 file).
