#include "common.h"
#include "system/memory.h"
#include "system/archive.h"
#include "psyq/libgpu.h"
#include "psyq/libgte.h"
#include "system/controller.h"
#include "battling/vblank.h"

// Bit of g_BattleOptionFlags that enables the extra entry BattleAppendExtraQueueEntry queues.
// owned by include/battle/actor.h; this unit carries its own externs and cannot include it
#define BATTLE_SLOT_BIT_COUNT 49

#define BATTLE_OPTION_EXTRA_ENTRY 0x10000
// Slot bits g_BattleSlotBits holds: BattleEnableExtraEntryIfAllSlotBitsSet tests every one.
// The screen size BattleSetScaleMatrix scales a requested size from.
#define BATTLE_SCREEN_BASE_WIDTH 320
#define BATTLE_SCREEN_BASE_HEIGHT 240

// Node of a singly linked list hung off a 0x98+ byte owner.
typedef struct BattleListNode {
    /* 0x00 */ u8 unk0[0x8C];
    /* 0x8C */ struct BattleListNode* pParent;
    /* 0x90 */ struct BattleListNode* pNextSibling;
    /* 0x94 */ struct BattleListNode* pFirstChild;
} BattleListNode;

// Record pData in BattleMisc12Owner points at: the matrix BattleBuildScaledMatrixFromVectors fills.
typedef struct {
    /* 0x00 */ u8 unk0[0xC];
    /* 0x0C */ MATRIX matrix;
} BattleMisc12Data; // Size: 0x2C (only +0xC is reached)

// Owner struct whose field 4 holds the pointer to that record.
typedef struct {
    /* 0x0 */ u32 unk0;
    /* 0x4 */ BattleMisc12Data* pCameraNode;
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
    /* 0xD0 */ DR_AREA drawArea;         // draw area, from drawEnv.clip
    /* 0xDC */ DR_OFFSET drawOffset;     // draw offset, from drawEnv.ofs
    /* 0xE8 */ BattleTilePacket tile;  // the tile BattleConfigureScreenDisplays sets to the screen size
} BattleEntry; // Size: 0xF8

// Record set up by BattleSetOrderingTableViewport: a drawing-area and a drawing-offset draw
// mode per draw buffer (0/1), plus a tile per buffer. The head is the record
// src/battling/main/misc14.c declares as Misc14DisplayWork (and misc13.c as
// Misc13Buffer): the double-buffered ordering table, prim area and their length.
typedef struct {
    /* 0x00 */ s32 unk0;
    /* 0x04 */ u_long* pOt[2];     // ordering table, one per draw buffer
    /* 0x0C */ u_long* pOtLast[2];   // prim area, one per draw buffer
    /* 0x14 */ s16 count;          // ordering table length in words
    /* 0x16 */ u8 flags;
    /* 0x17 */ u8 depthShift;
    /* 0x18 */ DR_AREA drawArea0;
    /* 0x24 */ DR_AREA drawArea1;
    /* 0x30 */ DR_OFFSET drawOffset0;
    /* 0x3C */ DR_OFFSET drawOffset1;
    /* 0x48 */ BattleTilePacket tile0;
    /* 0x58 */ BattleTilePacket tile1;
} BattleOrderingTablePair; // Size: 0x68

// The 0x9C-byte object BattleCreateObject allocates and BattleResetObject clears;
// src/battling/main/misc14.c declares the same record, and the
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
    /* 0x8C */ BattleListNode* pParent;
    /* 0x90 */ BattleListNode* pNextSibling;
    /* 0x94 */ BattleListNode* pFirstChild;
    /* 0x98 */ u32 unk98;
} BattleModelNode; // Size: 0x9C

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
extern u8 g_BattleDifficultyLevel[];
extern u8 g_BattlePlayer1Vibration[];
extern u8 g_BattlePlayer2Vibration[];
extern u8 g_BattleMatchCount[];
extern s16 g_BattleScreenWidth;
extern s16 g_BattleScreenHeight;
extern u8 g_BattleExtraEntries[];
extern u8 g_BattleExtraEntryQueued;
extern s32 g_BattleEntryCount;
extern s32 g_BattleHeapDumpScroll;
extern s32 g_BattleGpuTime;
extern u8** g_BattleEntries;
extern BattleEntry g_BattleDrawBuffers[];

extern void ArchiveReadFileToBuffer(s32 index, void* pBuffer, u32 arg2, u32 flags);

extern u8 g_BattleDispEnv0[];
extern u16 g_BattleDispEnv0ScreenX;
extern s16 g_BattleDispEnv0ScreenY;
extern u16 g_BattleDispEnv0ScreenW;
extern s16 g_BattleDispEnv0ScreenH;
extern u8 g_BattleDispEnv0Interlace;
extern u16 g_BattleDispEnv1ScreenX;
extern s16 g_BattleDispEnv1ScreenY;
extern u16 g_BattleDispEnv1ScreenW;
extern s16 g_BattleDispEnv1ScreenH;
extern u8 g_BattleDispEnv1Interlace;
extern BattleTilePacket g_BattleClearTile0;
extern BattleTilePacket g_BattleClearTile1;

extern void BattleSetSlotBit(void);
extern s32 BattleTestSlotBit(s32 slot);
extern void BattleAppendExtraQueueEntry(void);
extern s32 BattleEnableExtraEntryIfAllSlotBitsSet(void);
extern void BattleConfigureScreenDisplays(s32, s32);
extern void BattleInitDrawEnvs(s32, s32);
extern BattleModelNode* BattleResetObject(BattleModelNode* p);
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

void BattleEnableExtraEntry(void) {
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

s32 BattleEnableExtraEntryIfAllSlotBitsSet(void) {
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

// Packs the current settings back into g_BattleOptionFlags (the reverse of BattleApplyOptionWord).
void BattlePackOptionWord(void) {
    BattleOptionBits* pFlags;

    if (g_BattleTransitionFlag == 0) {
        return;
    }
    pFlags = (BattleOptionBits*)&g_BattleOptionFlags;
    pFlags->mode = 1;
    pFlags->player1Vibration = g_BattlePlayer1Vibration[0];
    pFlags->player2Vibration = g_BattlePlayer2Vibration[0];
    pFlags->matchCount = g_BattleMatchCount[0];
    pFlags->difficultyLevel = g_BattleDifficultyLevel[0];
}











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
        g_BattlePlayer1Vibration[0] = (flags >> 4) & 1;
        g_BattlePlayer2Vibration[0] = (flags >> 5) & 1;
        g_BattleMatchCount[0] = (flags >> 6) & 0x7F;
        g_BattleDifficultyLevel[0] = (flags >> 13) & 7;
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
        g_BattlePlayer1Vibration[0] = 0;
        g_BattlePlayer2Vibration[0] = 0;
        g_BattleMatchCount[0] = 2;
        g_BattleDifficultyLevel[0] = 0;
        BattlePackOptionWord();
    }
}

void BattleMarkSlotAndQueueIfAllMarked(void) {
    BattleSetSlotBit();
    BattleEnableExtraEntryIfAllSlotBitsSet();
}

INCLUDE_ASM("asm/battling/nonmatchings/main/misc12", func_80088BFC);

/* DATUM: the label is an array of pointers, not a function, so this stub cannot
   become C. Retail's first word is 0x800852C4 = &BattleMain (file 0x1910C);
   the code starts at +4 and is `g_BattleGpuTime = Vsync(1)` (10 insns), the
   DrawSyncCallback that BattleInitGraphics installs below. BattleRunMainLoop reads
   the label as a pointer array (%lo(func_80088BFC)(%at) indexed by g_BattlingMainTaskIndex)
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
extern s32 g_BattleFrameCounter;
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
    g_BattleFrameCounter = 0;
    g_BattleDrawBufferIndex = 0;
    g_BattleControlFlags = 0;
    g_BattleDebugDrawCallback = 0;
    g_BattleDebugFlags = 7;
    BattleInitSoundSlots();
}

extern u_long* g_BattleRootOrderingTable;
extern s32 g_BattlingMainTaskIndex;
extern s32 g_BattleFramePolyCount;
extern s32 g_BattleEmittedPacketCount;
extern char g_BattlePolygonCountFormat[];
extern char g_BattleCpuGpuTimeFormat[];
extern char g_BattleFrameRateFormat[];
extern void* BattleCreateTask(void* pEntry, u32 arg1, u32 stackTop, s32 size);
extern void func_8008BB3C(void* pWork);
extern void GameCheckAndHandleSoftReset(void);
extern void FontDrawLetters(void* pOt);
extern void FontSetColor(s32 red, s32 green, s32 blue);
extern s32 Vsync(s32 mode);
extern void BattleReleaseFinishedSoundSlots(void);
extern void BattleCompactOrderingTable(s32 limit);
extern void BattleCaptureTimerCount(void);

// The overlay's main loop: swap the draw buffers, run the work's update, print the debug counters
// and present. g_SpuChannelMask is the tick that ControllerUpdate counts up on every vblank.
void BattleRunMainLoop(void) {
    DISPENV disp;
    void* pWork;
    s32 frameNumber;
    u32 startTick;
    u32 prevTick;
    u32 frameRate;
    s32 cpuTime;
    u8 drawIndex;

    BattleInitGraphics();
    pWork = BattleCreateTask(func_80088BFC[g_BattlingMainTaskIndex], 0, 0x801FE000, 0x400);
    startTick = g_SpuChannelMask; // never used: prevTick is uninitialised on the first pass
loop:
    frameNumber = g_BattleFrameCounter;
    g_BattleFramePolyCount = 0;
    g_BattleEmittedPacketCount = 0;
    drawIndex = (frameNumber + 1) & 1;
    g_BattleDrawBufferIndex = drawIndex;
    g_BattleDisplaySlot = &g_BattleDrawBuffers[frameNumber & 1];
    g_BattleFrameCounter = frameNumber + 1;
    g_BattleDrawSlot = &g_BattleDrawBuffers[drawIndex];
    g_BattleRootOrderingTable = &g_BattleDrawSlot->ot;
    disp = g_BattleDrawSlot->dispEnv;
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
    cpuTime = Vsync(1);
    frameRate = 60 / (g_SpuChannelMask - prevTick);
    prevTick = g_SpuChannelMask;
    if (g_BattleDebugFlags & 8) {
        BattleDebugScrollHeapDump();
    }
    if (g_BattleDebugFlags & 1) {
        FontPrintf(g_BattlePolygonCountFormat, g_BattleEmittedPacketCount, g_BattleFramePolyCount);
    }
    if (g_BattleDebugFlags & 2) {
        FontPrintf(g_BattleCpuGpuTimeFormat, cpuTime, g_BattleGpuTime);
    }
    if (g_BattleDebugFlags & 4) {
        FontPrintf(g_BattleFrameRateFormat, frameRate);
    }
    FontSetColor(0xFF, 0xFF, 0xFF);
    BattleCompactOrderingTable(g_BattleFrameWaitCount);
    Vsync(g_BattleFrameWaitCount);
    BattleCaptureTimerCount();
    DrawSync(0);
    PutDispEnv(&disp);
    DrawOTagEnv(g_BattleRootOrderingTable, &g_BattleDrawSlot->drawEnv);
    goto loop;
}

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
   420). The tile packet is a BattleTilePacket at g_BattleClearTile0 and the 16-byte copy is
   g_BattleClearTile1 = g_BattleClearTile0; typing both under that ONE symbol is what makes the body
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
   (g_BattleClearTile0.w = g_BattleScreenWidth after g_BattleScreenWidth = w), and that is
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
// name g_BattleClearTile0 with addends 3/4/8/A/C/E where retail's object relocs the individual
// field symbols D_8009A1C3/1C4/1C8/1CA/1CC/1CE; both resolve to the same addresses, so
// the linked bytes are identical. 2.7.2-cdk does not compile this unit. 2.6.0 at -G4 or
// -G8 scores the same 99.53 here but drops BattleEnableExtraEntry to 44.86, so -G0 stays.
// The unit cannot switch wholesale: under 2.6.0 -G0 BattleSetCameraLookAt falls
// 100.00 -> 91.63 (real: its loads come out lhu where retail has lw) and
// BattleBuildScaledMatrixFromVectors 100.00 -> 94.71, so misc12 is a MIXED unit and this
// function needs a preset split: range [0x19840, 0x19A44) as its own 2.6.0 file, with
// the 0x18E50 head and the 0x19A44 tail left on XenoBattlingNoGp.
// Also measured round 434: the untyped spelling (separate D_8009A1C3/1C4/1C8/1CA/1CC/1CE
// externs instead of the BattleTilePacket) is 81.40% under 2.6.0 and fails to compile
// under the unit flags, so the typed tile stores plus the g_BattleClearTile1 copy are the body.
// ROUND 435 re-measure: unchanged 97.91% at 508 bytes / 127 insns against retail's 516 / 129;
// the residual is retail's two `addu v0,sN,zero` before the sh stores of the tile's w and h,
// and (u16) casts on those two stores measure byte-identically. Full-unit try_flags.sh screen
// under gcc-2.6.0-psx -O2 -G0: this body 99.53 (instruction-identical, reloc naming only -
// round 434), BattleEnableExtraEntry and eight other matched functions stay 100.00, but
// BattleSetScaleMatrix 99.86 -> 97.85, BattleBuildScaledMatrixFromVectors 98.99 -> 94.71 and
// BattleSetCameraLookAt 100.00 -> 91.63, so the unit still cannot switch wholesale and
// the fix stays the split named above (this function's range as its own 2.6.0 file).
