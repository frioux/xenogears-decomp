#include "common.h"
#include "psyq/libcd.h"
#include "psyq/libgte.h"
#include "psyq/libgpu.h"
#include "system/archive.h"
#include "system/controller.h"

// The marker every movie stream file's header starts with (MovieFileHeader.magic).
#define MOVIE_FILE_HEADER_MAGIC 0x160

// The ABSPOS/POS monitor dumps one CD sector as rows of MOVIE_MONITOR_ROW_BYTES bytes, a
// screenful of MOVIE_MONITOR_ROW_COUNT at a time, and scrolls to the last first-row that
// still fills the window.
#define MOVIE_MONITOR_ROW_BYTES 0x10
#define MOVIE_MONITOR_ROW_COUNT 12
#define MOVIE_MONITOR_LAST_FIRST_ROW (CD_SECTOR_SIZE / MOVIE_MONITOR_ROW_BYTES - MOVIE_MONITOR_ROW_COUNT)

// A dumped byte prints as a character while it is printable ASCII.
#define MOVIE_MONITOR_FIRST_PRINTABLE 0x20
#define MOVIE_MONITOR_PRINTABLE_COUNT 94

// The disc delivers 75 sectors a second: the steps the monitor's L1/R1 and L2/R2 take.
#define MOVIE_CD_SECTORS_PER_SECOND 75
#define MOVIE_CD_SECTORS_PER_MINUTE 4500

// MovieUpdatePadCursor's result code for Circle, the button that leaves the monitor.
#define MOVIE_PAD_ACTION_CIRCLE 2

// The SPU's maximum volume, which SoundPlayAudioManager takes as its volume.
#define SPU_VOL_MAX 0x7F

// Frames the pad is held before it starts repeating every frame; the pause buttons then stop
// the movie after MOVIE_PAUSE_STOP_DELAY_FRAMES, fading the CD out over MOVIE_PAUSE_CD_FADE_FRAMES.
#define MOVIE_PAD_HOLD_LIMIT_FRAMES 90
#define MOVIE_PAUSE_STOP_DELAY_FRAMES 5
#define MOVIE_PAUSE_CD_FADE_FRAMES 10

extern void SoundPlayAudioManager(void* pManager, s32 volume, s32 frames);
extern s32 SoundGetPendingSpuCommandType(u32 flags);
extern void* SoundCreateAudioManagerOnHeap(void* pFile);
extern char* ArchiveReadHddFile(char* pFilePath, int* pFileSize);
extern void SoundLoadWdsFile(void* pWdsFile, void* pUnk);
extern void HeapFree(void* pMem);
extern s32 ArchiveDecodeSizeAbsolute(int entryIndex);
extern u32 g_ArchiveTable;
extern int ControllerGetButtonState(int controllerIndex);
extern void SoundSetCdVolumeWithFade(s32 volume, s32 frames);
extern int Vsync(s32 mode);
extern char* ArchiveGetFilePath(int entryIndex);
extern u32 ArchiveGetDebugTable(void);
extern s32 ArchiveDecodeAlignedSize(u32 entryIndex);
extern s32 ArchiveReadFileFromCdSector(s32 sector, void* pDestBuffer, s32 fileSize, s32 arg3, u32 flags);
extern void ArchiveCdDataSync(int mode);
extern int PCopen(char* name, int flags, int perms);
extern int PClseek(int fd, int offset, int mode);
extern int PCread(int fd, char* buff, int len);
extern int PCclose(int fd);

// .rodata
extern char g_StrMovieMainSeWd[];
extern char g_StrMovieBatSeWd[];
extern char g_StrMovieGearSeWd[];
extern char g_StrMovieBattle2Wd[];
extern char g_StrMovieBattle2Smd[];

// .bss
extern void* g_MovieAudioManager;
extern MATRIX g_MovieViewMatrix;
extern u32 g_MovieCurrentFrame;
extern s32 g_MovieStopCountdown;
extern s32 g_MovieDrawBufferIndex;
extern s32 g_MoviePrevDrawBufferIndex;
extern s32 g_MovieVerticalOffset;
extern u32 g_MoviePlayMode;
extern s32 g_MoviePadHoldFrames;
extern s32 g_MoviePadHoldLimit;
extern s32 g_MovieViewRoll;
extern SVECTOR g_MovieViewAngle;
// The camera and GTE globals are VECTORs and MATRIXes; retail's object still names the interior
// words of a member access (D_80077044, D_800770D0, ...), so objdiff reads under 100% for
// MovieInitGteState and MovieBuildViewMatrix while the linked bytes are identical - check_bin.sh.
extern MATRIX g_MovieColorMatrix;
extern MATRIX g_MovieLightMatrix;
extern MATRIX g_MovieTranslationMatrix;
extern MATRIX g_MovieRotationMatrix;
extern MATRIX g_MovieRotationBaseMatrix;
extern VECTOR g_MoviePrevViewPosition;
extern VECTOR g_MovieViewPosition;
extern VECTOR g_MovieViewTarget;
extern s32 g_MovieStreamFileIndex;
typedef struct {
    /* 0x0 */ u16 magic;
    /* 0x2 */ u16 unk2;
    /* 0x4 */ u16 unk4;
    /* 0x6 */ u16 unk6;
    /* 0x8 */ volatile u32 frameIndex;
} MovieFileHeader; // Size: 0xC

// The stream slot is the 0x138-byte record that starts 0x18 bytes into each of the
// two draw buffers (g_MovieStreamSlots[0] is g_MovieDebugDrawBuffers[0] + 0x18), so
// its two used fields are that buffer's draw-env auto-clear flag and its disp-env
// RGB24 flag.
typedef struct {
    /* 0x0 */ u8 isbg;
    /* 0x1 */ u8 pad1[0x54];
    /* 0x55 */ u8 isrgb24;
    /* 0x56 */ u8 pad56[0xE2];
} MovieSlot; // Size: 0x138

extern MovieSlot g_MovieStreamSlots[2];
extern s32 g_MovieTotalFrames;
extern s32 g_MoviePadButtons;
extern s32 g_MoviePrevPadButtons;
extern s32 g_MovieLoopPlayback;
extern s32 g_MovieStreamRgb24;
extern RECT g_MovieClearRect; // .rodata
extern s32 g_MovieStreamArchiveSection;
extern s32 D_801D68B4;

// .rodata
extern char g_StrMovieMonitorTitle[];
extern char g_StrMovieMonitorPosition[];
extern char g_StrMovieMonitorRowOffset[];
extern char g_StrMovieMonitorHexByteSpaced[];
extern char g_StrMovieMonitorHexByte[];
extern char g_StrMovieMonitorColon[];
extern char g_StrMovieMonitorChar[];
extern char g_StrMovieMonitorSpace[];
extern char g_StrMovieNewline[];
extern char g_StrMoviePushCircleToMenu[];
extern char D_80070450[];
extern char D_80070464[];
extern char D_8007046C[];
extern char D_80070474[];
extern char D_80070488[];
extern char D_8007049C[];
extern char D_800704AC[];
extern char D_800704BC[];
extern char D_800704C4[];
extern char D_800704C8[];
extern char D_800704D4[];

extern void FontPrintf(char*, ...);
extern void FontDrawLetters(void* pOt);
extern void* HeapAlloc(u_int allocSize, u_int allocFlags);
extern s32 MovieUpdatePadCursor(s32 arg0, s32 arg1, s32* pOut);
// .bss: the CD sector the viewer below reads, and the row it is scrolled to
extern s32 g_MovieDebugSector;
extern s32 g_MovieDebugSectorRow;
extern s32 g_MovieCursorIndex;
extern void HeapDebugDump(u_int mode, u_int startBlockIdx, int endBlockIdx, u_int flags);
extern void func_80072F98(POLY_G4* pPoly0, POLY_G4* pPoly1, s32 x, s32 y, s32 w, s32 h);
extern void MovieUpdateGlowPoly(POLY_G4* pPoly0, POLY_G4* pPoly1, s32 x, s32 y, s32 w, s32 h);

// The two double-buffered draw environments the debug menu alternates between;
// each one starts 0x18 bytes before the matching MovieSlot entry (g_MovieStreamSlots).
typedef struct {
    /* 0x0  */ DRAWENV drawEnv;
    /* 0x5C */ DISPENV dispEnv;
    /* 0x70 */ u_long ot[0x20];
    /* 0xF0 */ POLY_G4 polyG4[2];
} MovieDrawBuffer; // Size: 0x138

extern MovieDrawBuffer g_MovieDebugDrawBuffers[];
extern MovieDrawBuffer* g_MovieDebugDrawBuffer;
extern s32 g_MovieDebugBufferParity;
extern s32 g_MovieHeapDebugEnabled;
extern s32 g_MoviePadButtons;
extern s32 g_MoviePrevPadButtons;

void MovieClearFrameBuffer(void) {
    RECT rect;

    rect.w = 0x280;
    rect.x = 0;
    rect.y = 0;
    rect.h = 0x1E0;
    ClearImage(&rect, 0, 0, 0);
    DrawSync(0);
}

// func_80074BA4: parked at 96.91%, 1532 bytes, 383 insns against retail's 1528 / 382.
// Retail instruction-for-instruction except for the items below; each was measured.
//  1. The magic compare. Retail materialises 0x160 INSIDE each scan loop ('lhu
//     v1,0(s1); ori v0,zero,0x160; bne v1,v0', the ori filling the load-delay slot);
//     this body has one 'li' hoisted into a callee-saved register per loop preheader
//     ('li s5,0x160', 'li s6,0x160') = +2 insns and a nop where retail's ori sits.
//     MEASURED, and this is why the function cannot be spelled into a match: a 12-line
//     probe (one loop, two calls, 'if (pHeader->magic == 0x160)') hoists the constant
//     into a call-saved register under gcc 2.6.0, 2.7.2 AND 2.7.2-cdk
//     (tools/scripts/cc1_probe.sh), as do the local-first, inverted if/else and
//     inline-cast spellings. Retail's in-loop 'li' is a local-alloc/reload artifact:
//     under its pressure the constant was rematerialised after each call instead of
//     living in a saved register, so no source shape reaches it.
//  2. The CD path's second found-check is missing retail's duplicated 'sltu' in the
//     bne delay slot (retail's bne targets the fallback's 'beqz' with the compare
//     computed in the slot; this body targets the reload block). That -1 insn and
//     item 1's +2 are the whole +1 over retail: fixing 2 alone makes it +2.
//  3. s6/s7 are swapped: retail has nBest in s6 and nSectorSize in s7, this build the
//     other way round (declaration order does not move it).
//  4. Retail's scan preheader loads nHeaderSkip before forming the buffer address, so
//     reorg cannot fill the blez delay slot; this body forms the address first and it
//     gets stolen (same size).
// Also measured on this body, all worse or equal: the CD path reading the header
// through inline casts of buffer, the way retail's sp-relative 'lhu v1,0x18(sp)' reads
// do (92.68%, 377 insns - the casts drop five materialisations but rotate the whole
// allocation); -O3 (96.91, identical); gcc 2.7.2 (94.65); gcc 2.7.2-cdk -G0 (90.57).
// The preset is right.
// The two MovieFileHeader edits this body needs are kept: unk4 split into u16
// unk4/unk6 (retail reads 0x4 and 0x6 as lhu) and unk8 renamed frameIndex (compared
// against the frame being sought); frameIndex is volatile because retail re-loads it
// at every two-predecessor join (0x4D64, 0x4E30, 0x4FDC, 0x50A4) and a plain field
// is CSE'd.
// Re-verified by un-parking and re-measuring: still 96.91% / 1532 bytes / 383 insns
// with the same 121 differing lines, and nBest/nSectorSize declared in either order
// gives the same body. Item 1's mechanism is rematerialisation: retail keeps 0x160 in
// a caller-saved register inside both loops, so its constant pseudo was spilled and
// reload recomputed it per use; only register pressure reaches that, and this body's
// saved set (s0-s7, fp) and its two spilled locals (nHeaderSize 0x1018, nHeaderSkip
// 0x1020) are already identical to retail's. Item 3's extra 'addiu v0,sp,24' is the
// same reorg artifact. Next lever: the permuter from this exact body, only if the lane
// is reopened for that.
// ALSO MEASURED (round 650): the goto spelling of both scan loops, i.e. no
// NOTE_INSN_LOOP_BEG so loop.c hoists nothing - the one lever that targets item 1's
// mechanism directly. 95.97% / 1512 bytes / 378 insns / 334 differing lines: it does
// not rematerialise 0x160 in the loop, it drops the biv strength reduction in both
// loops and rotates the whole allocation (the-goto-loop-that-kills-loopc-also-kills-
// the-rotation in levers.md), so it is strictly worse and this body stays.
// RE-MEASURED this round (lane 671): 96.91% / 1532 bytes / 383 insns, unchanged on the best body above; the switch spelling of the HDD magic test ('switch (pHeader->magic) { case 0x160: ... }') is BYTE-IDENTICAL to the 'if' (121 differing lines either way), so the hoist does not come from a one-case switch's block split.
// ROUND 690 (park lane): un-parked this body and re-measured it: 96.91% / 1532 bytes /
// 383 insns against retail's 1528 / 382, the same 121 differing lines - the note holds, and
// lever.py on the residual returns a-loop-invariant-compare-constant-that-retail-materialises-
// inside-the-loop-is-a-pressure-artifact, i.e. park, not a permuter job (four permuter runs on
// this exact body are already recorded: NONE, base=40 best=40). One fact this lane adds, for
// whoever reopens it: retail's CD path is NOT uniformly one spelling. It reads the header
// sp-relatively wherever the address folded (lhu fp,0x1E(sp) for the frame size, lw v0,0x20(sp)
// and lhu v0,0x1C(sp) in the FIRST found-check) and through s1 wherever a register already held
// buffer (lw v0,0x8(s1) and lhu v0,0x4(s1) in the SECOND found-check and in the scan-loop guard;
// s1 is set at 0x4F80 only to pass buffer as the call's a1). So the round-561 all-casts variant
// (92.68) is not over-applying a source style - the sp-vs-s1 split inside one function is
// CSE/allocation luck and cannot be spelled. Items 1 and 2 must close together: item 2 alone
// (the duplicated sltu in the second found-check's delay slot) leaves the body +2 insns, since
// it pays back exactly the one insn item 1's two hoisted li's add.
// ROUND 734 (park lane, fifth redo): un-parked, re-measured live at 96.91% / 1532 bytes /
// 383 insns against retail's 1528 / 382, same 121 differing lines. Two facts this lane adds.
// (a) The steal is per-loop and lands in DIFFERENT registers: the HDD scan loop hoists
// 'li $21,0x160' (s5) and the CD scan loop 'li $22,0x160' (s6) - both dead ranges of
// nFileIndex / nSectorSize, so the constant costs no extra save. That means item 3's s6/s7
// swap is DOWNSTREAM of item 1: the CD loop's constant allocno takes s6 and pushes nBest to
// s7, so item 3 closes only together with item 1 and is not a separate axis to work.
// (b) Item 1 is specific to the two scan loops: the CD path's two found-checks materialise
// the same 0x160 in $2 ('li $2,0x160' immediately before the 'bne'), exactly as retail's
// 'ori v0,zero,0x160' does, so the source spelling of the compare is NOT what differs - only
// loop.c's decision to make the constant a movable differs. Together with round 650's goto
// spelling (kills loop.c, 95.97% / 1512 / 378) that closes the loop.c axis from both sides.
// A 'volatile u16 magic = 0x160' local does not help either: cse's qty_const substitutes a
// known constant into every use (levers.md, round 681), and a volatile one becomes a real
// 'lhu' where retail has 'ori'. PARKED.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/movie/nonmatchings/main/misc2", func_80074BA4);
#else
s32 func_80074BA4(s32 nFrame) {
    u8 buffer[0x1000];
    MovieFileHeader* pHeader;
    s32 state;
    s32 nFileIndex;
    s32 nBest;
    s32 nSectorSize;
    s32 nHeaderSize;
    s32 nHeaderSkip;
    char* pPath;
    s32 nHandle;
    s32 nCount;
    s32 nFrameSize;
    s32 nSize;
    s32 nScan;
    s32 nUnk4;
    s32 nRead;

    state = g_MovieStreamArchiveSection;
    nBest = 0;
    if (state == 0) {
        ArchiveSetIndex(0x18, 0);
        if (g_MovieStreamFileIndex >= (s16)ArchiveDecodeSizeAbsolute(2)) {
            return;
        }
        nFileIndex = g_MovieStreamFileIndex + 3;
        pPath = ArchiveGetFilePath(nFileIndex);
        nSectorSize = 0x800;
        nHeaderSize = 0x20;
        nHeaderSkip = 0;
    } else if (state == 1) {
        ArchiveSetIndex(0x18, 1);
        if (g_MovieStreamFileIndex >= (s16)ArchiveDecodeSizeAbsolute(1)) {
            return;
        }
        nFileIndex = g_MovieStreamFileIndex + 2;
        pPath = ArchiveGetFilePath(nFileIndex);
        nSectorSize = 0x920;
        nHeaderSize = 0x28;
        nHeaderSkip = 8;
    } else if (state == 2) {
        return -1;
    }
    if (nFrame < 2) {
        return 0;
    }
    if (ArchiveGetDebugTable() != 0) {
        nHandle = PCopen(pPath, 0, 0);
        PClseek(nHandle, 0, 2);
        PClseek(nHandle, 0, 0);
        PCread(nHandle, buffer, nHeaderSize);
        pHeader = (MovieFileHeader*)(buffer + nHeaderSkip);
        nFrameSize = pHeader->unk6;
        nSize = (nFrame - 1) * nFrameSize - (nFrame - 1) / 4;
        PClseek(nHandle, nSize * nSectorSize, 0);
        nRead = PCread(nHandle, buffer, nHeaderSize);
        if (pHeader->frameIndex == nFrame && nRead != 0) {
            goto found_hdd;
        }
        if (pHeader->frameIndex < nFrame && nBest < nSize && nRead != 0) {
            nBest = nSize;
        }
        nSize = (nFrame - 1) * nFrameSize - (nFrame - 1) / 4;
        nSize += nSize / 7;
        PClseek(nHandle, nSize * nSectorSize, 0);
        nRead = PCread(nHandle, buffer, nHeaderSize);
        pHeader = (MovieFileHeader*)(buffer + nHeaderSkip);
        if (pHeader->frameIndex == nFrame && nRead != 0) {
        found_hdd:
            if (pHeader->unk4 != 0) {
                nSize -= pHeader->unk4;
                nScan = nSize - 2;
                goto scan_hdd;
            }
            goto hdd_done;
        } else {
            if (pHeader->frameIndex < nFrame && nBest < nSize && nRead != 0) {
                nBest = nSize;
            }
            nScan = (nFrameSize - 1) * (nFrame - 1);
            if (nBest > 0) {
                nScan = nBest;
            }
        }
    scan_hdd:
        pHeader = (MovieFileHeader*)(buffer + nHeaderSkip);
        for (;;) {
            nSize = nScan;
            PClseek(nHandle, nScan * nSectorSize, 0);
            nRead = PCread(nHandle, buffer, nHeaderSize);
            nScan = nSize + 1;
            if (pHeader->magic == 0x160) {
                nScan = nSize + (pHeader->unk6 - pHeader->unk4);
            }
            if (pHeader->frameIndex == nFrame) {
                break;
            }
            if (nRead <= 0) {
                break;
            }
        }
        if (nRead == 0) {
            nSize = -1;
        }
    hdd_done:
        PCclose(nHandle);
        return nSize;
    } else {
        ArchiveReadFileFromCdSector(ArchiveDecodeSector(nFileIndex), buffer, 0x800, 0, 0);
        ArchiveCdDataSync(0);
        pHeader = (MovieFileHeader*)buffer;
        nFrameSize = pHeader->unk6;
        nCount = (ArchiveDecodeAlignedSize(nFileIndex) + nSectorSize - 1) / nSectorSize;
        nSize = (nFrame - 1) * nFrameSize - (nFrame - 1) / 4;
        ArchiveReadFileFromCdSector(ArchiveDecodeSector(nFileIndex) + nSize, buffer, 0x800, 0, 0);
        ArchiveCdDataSync(0);
        if (pHeader->frameIndex == nFrame && nSize < nCount) {
            nUnk4 = pHeader->unk4;
            goto found_cd;
        }
        if (pHeader->frameIndex < nFrame && nBest < nSize && nSize < nCount) {
            nBest = nSize;
        }
        nSize = (nFrame - 1) * nFrameSize - (nFrame - 1) / 4;
        nSize += nSize / 7;
        ArchiveReadFileFromCdSector(ArchiveDecodeSector(nFileIndex) + nSize, buffer, 0x800, 0, 0);
        ArchiveCdDataSync(0);
        if (pHeader->frameIndex == nFrame && nSize < nCount) {
            nUnk4 = pHeader->unk4;
        found_cd:
            if (nUnk4 != 0) {
                nSize -= nUnk4;
                nScan = nSize - 2;
                goto scan_cd;
            }
            goto cd_done;
        } else {
            if (pHeader->frameIndex < nFrame && nBest < nSize && nSize < nCount) {
                nBest = nSize;
            }
            nScan = (nFrameSize - 1) * (nFrame - 1);
            if (nBest > 0) {
                nScan = nBest;
            }
        }
    scan_cd:
        pHeader = (MovieFileHeader*)buffer;
        do {
            nSize = nScan;
            ArchiveReadFileFromCdSector(ArchiveDecodeSector(nFileIndex) + nSize, buffer, 0x800, 0, 0);
            ArchiveCdDataSync(0);
            nScan = nSize + 1;
            if (pHeader->magic == 0x160) {
                nScan = nSize + (pHeader->unk6 - pHeader->unk4);
            }
        } while (pHeader->frameIndex != nFrame && nScan < nCount);
    cd_done:
        if (nScan >= nCount) {
            nSize = -1;
        }
        return nSize;
    }
}
#endif





// Non-void so the size-check early-outs leave v0 = the slt result, which is what
// retail returns on that edge; `return result` needs a li v0,-1 and 4 extra bytes.
s32 MovieCheckStreamFileHeader(void) {
    u8 buffer[0x1000];
    MovieFileHeader* pHeader;
    s32 state;
    s32 nFileIndex;
    s32 nBest;
    s32 nSectorSize;
    s32 nHeaderSize;
    s32 nHeaderSkip;
    char* pPath;
    s32 nHandle;
    s32 nSize;
    s32 result;

    state = g_MovieStreamArchiveSection;
    result = -1;
    if (state == 0) {
        ArchiveSetIndex(ARCHIVE_DIR_MOVIES, 0);
        if (g_MovieStreamFileIndex >= (s16)ArchiveDecodeSizeAbsolute(2)) {
            return;
        }
        nFileIndex = g_MovieStreamFileIndex + 3;
        pPath = ArchiveGetFilePath(nFileIndex);
        nSectorSize = 0x800;
        nHeaderSize = 0x20;
        nHeaderSkip = 0;
    } else if (state == 1) {
        ArchiveSetIndex(ARCHIVE_DIR_MOVIES, 1);
        if (g_MovieStreamFileIndex >= (s16)ArchiveDecodeSizeAbsolute(1)) {
            return;
        }
        nFileIndex = g_MovieStreamFileIndex + 2;
        pPath = ArchiveGetFilePath(nFileIndex);
        nSectorSize = 0x920;
        nHeaderSize = 0x28;
        nHeaderSkip = 8;
    } else if (state == 2) {
        return result;
    }

    if (ArchiveGetDebugTable() != 0) {
        nHandle = PCopen(pPath, 0, 0);
        nSize = PClseek(nHandle, 0, 2);
        PClseek(nHandle, 0, 0);
        PClseek(nHandle, nSize - nSectorSize, 0);
        PCread(nHandle, buffer, nHeaderSize);
        pHeader = (MovieFileHeader*)(buffer + nHeaderSkip);
        if (pHeader->magic == MOVIE_FILE_HEADER_MAGIC) {
            result = pHeader->frameIndex;
        }
        PCclose(nHandle);
    } else {
        nSize = (ArchiveDecodeAlignedSize(nFileIndex) + nSectorSize - 1) / nSectorSize;
        ArchiveReadFileFromCdSector(ArchiveDecodeSector(nFileIndex) + nSize - 1, buffer, 0x800, 0, 0);
        ArchiveCdDataSync(0);
        pHeader = (MovieFileHeader*)buffer;
        if (pHeader->magic == MOVIE_FILE_HEADER_MAGIC) {
            result = pHeader->frameIndex;
        }
    }
    return result;
}

void MovieLoadSoundBanks(void) {
    char* pWdsFile;

    pWdsFile = ArchiveReadHddFile(g_StrMovieMainSeWd, 0);
    SoundLoadWdsFile(pWdsFile, 0);
    while ((SoundGetPendingSpuCommandType(0) << 16) != 0) {
    }
    HeapFree(pWdsFile);

    pWdsFile = ArchiveReadHddFile(g_StrMovieBatSeWd, 0);
    SoundLoadWdsFile(pWdsFile, 0);
    while ((SoundGetPendingSpuCommandType(0) << 16) != 0) {
    }
    HeapFree(pWdsFile);

    pWdsFile = ArchiveReadHddFile(g_StrMovieGearSeWd, 0);
    SoundLoadWdsFile(pWdsFile, 0);
    while ((SoundGetPendingSpuCommandType(0) << 16) != 0) {
    }
    HeapFree(pWdsFile);
}

void MovieCreateAudioManager(void) {
    char* pWdsFile;

    pWdsFile = ArchiveReadHddFile(g_StrMovieBattle2Wd, 0);
    SoundLoadWdsFile(pWdsFile, 0);
    // SoundGetPendingSpuCommandType returns a 16-bit status, tested in the low half
    while ((SoundGetPendingSpuCommandType(0) << 16) != 0) {
    }
    HeapFree(pWdsFile);
    g_MovieAudioManager = SoundCreateAudioManagerOnHeap(ArchiveReadHddFile(g_StrMovieBattle2Smd, 0));
}

void MoviePlayAudioManager(void) {
    SoundPlayAudioManager(g_MovieAudioManager, SPU_VOL_MAX, 0);
}

// Hex/ASCII dump of one CD sector, the "ABSPOS/POS" monitor screen: the pad scrolls a
// line cursor through the 0x800-byte sector buffer (rows of 0x10 bytes, 0xC rows shown)
// and steps the sector by one, by a screenful (0xC rows), by a second (0x4B sectors on a
// 75-sector-per-second disc) or by a minute (0x1194 = 4500 sectors), re-reading the
// sector only when it changed. Leaves with Circle.
void MovieDebugSectorViewer(void) {
    MovieDrawBuffer* pBuffer;
    MovieDrawBuffer* pBase;
    u8* pSectorData;
    u8* pHex;
    u8* pAscii;
    CdlLOC pos;
    s32 action;
    s32 cursor;
    s32 prevSector;
    s32 line;
    s32 i;
    u8 c;

    MovieClearFrameBuffer();
    pSectorData = HeapAlloc(CD_SECTOR_SIZE, 0);
    if (pSectorData == NULL) {
        return;
    }

    pBase = &g_MovieDebugDrawBuffers[0];
    SetDefDrawEnv(&pBase[0].drawEnv, 0, 0, 0x280, 0xF0);
    SetDefDispEnv(&pBase[0].dispEnv, 0, 0xF0, 0x280, 0xF0);
    SetDefDrawEnv(&pBase[1].drawEnv, 0, 0xF0, 0x280, 0xF0);
    SetDefDispEnv(&pBase[1].dispEnv, 0, 0, 0x280, 0xF0);
    // the two draw buffers' auto-clear flags and screen rects. Spelled through the
    // array, not through pBase: retail resolves every one of these ten addresses
    // itself (lui $at / sb|sh 0($at)) instead of using the base it already holds in
    // s1, which only the absolute spelling makes gcc do.
    g_MovieDebugDrawBuffers[0].drawEnv.isbg = 1;
    g_MovieDebugDrawBuffers[1].drawEnv.isbg = 1;
    g_MovieDebugDrawBuffers[0].dispEnv.screen.x = 0;
    g_MovieDebugDrawBuffers[0].dispEnv.screen.y = 0xA;
    g_MovieDebugDrawBuffers[0].dispEnv.screen.w = 0x100;
    g_MovieDebugDrawBuffers[0].dispEnv.screen.h = 0xD8;
    g_MovieDebugDrawBuffers[1].dispEnv.screen.x = 0;
    g_MovieDebugDrawBuffers[1].dispEnv.screen.y = 0xA;
    g_MovieDebugDrawBuffers[1].dispEnv.screen.w = 0x100;
    g_MovieDebugDrawBuffers[1].dispEnv.screen.h = 0xD8;
    ArchiveReadFileFromCdSector(g_MovieDebugSector, pSectorData, CD_SECTOR_SIZE, 0, 0);
    ArchiveCdDataSync(0);

    for (;;) {
        pBuffer = &g_MovieDebugDrawBuffers[0];
        if (g_MovieDebugDrawBuffer == pBuffer) {
            pBuffer = &g_MovieDebugDrawBuffers[1];
        }
        g_MovieDebugDrawBuffer = pBuffer;
        g_MovieDebugBufferParity = 1 - g_MovieDebugBufferParity;
        ClearOTagR(pBuffer->ot, ARRAY_COUNT(pBuffer->ot));
        FontPrintf(g_StrMovieMonitorTitle);
        MovieUpdatePadCursor(0, 0, &action);

        prevSector = g_MovieDebugSector;
        if ((g_MoviePrevPadButtons & CTRL_BTN_UP) == 0 && (g_MoviePadButtons & CTRL_BTN_UP) != 0) {
            if (g_MovieDebugSectorRow > 0) {
                g_MovieDebugSectorRow--;
            }
        }
        if ((g_MoviePrevPadButtons & CTRL_BTN_TRIANGLE) == 0 && (g_MoviePadButtons & CTRL_BTN_TRIANGLE) != 0) {
            g_MovieDebugSectorRow -= MOVIE_MONITOR_ROW_COUNT;
            if (g_MovieDebugSectorRow < 0) {
                g_MovieDebugSectorRow = 0;
            }
        }
        if ((g_MoviePrevPadButtons & CTRL_BTN_DOWN) == 0 && (g_MoviePadButtons & CTRL_BTN_DOWN) != 0) {
            if (g_MovieDebugSectorRow < MOVIE_MONITOR_LAST_FIRST_ROW) {
                g_MovieDebugSectorRow++;
            }
        }
        if ((g_MoviePrevPadButtons & CTRL_BTN_CROSS) == 0 && (g_MoviePadButtons & CTRL_BTN_CROSS) != 0) {
            g_MovieDebugSectorRow += MOVIE_MONITOR_ROW_COUNT;
            if (g_MovieDebugSectorRow >= MOVIE_MONITOR_LAST_FIRST_ROW) {
                g_MovieDebugSectorRow = MOVIE_MONITOR_LAST_FIRST_ROW;
            }
        }
        if ((g_MoviePrevPadButtons & CTRL_BTN_LEFT) == 0 && (g_MoviePadButtons & CTRL_BTN_LEFT) != 0) {
            if (g_MovieDebugSector > 0) {
                g_MovieDebugSector--;
            }
        }
        if ((g_MoviePrevPadButtons & CTRL_BTN_RIGHT) == 0 && (g_MoviePadButtons & CTRL_BTN_RIGHT) != 0) {
            g_MovieDebugSector++;
        }
        if ((g_MoviePrevPadButtons & CTRL_BTN_L1) == 0 && (g_MoviePadButtons & CTRL_BTN_L1) != 0) {
            g_MovieDebugSector -= MOVIE_CD_SECTORS_PER_SECOND;
            if (g_MovieDebugSector < 0) {
                g_MovieDebugSector = 0;
            }
        }
        if ((g_MoviePrevPadButtons & CTRL_BTN_R1) == 0 && (g_MoviePadButtons & CTRL_BTN_R1) != 0) {
            g_MovieDebugSector += MOVIE_CD_SECTORS_PER_SECOND;
        }
        if ((g_MoviePrevPadButtons & CTRL_BTN_L2) == 0 && (g_MoviePadButtons & CTRL_BTN_L2) != 0) {
            g_MovieDebugSector -= MOVIE_CD_SECTORS_PER_MINUTE;
            if (g_MovieDebugSector < 0) {
                g_MovieDebugSector = 0;
            }
        }
        if ((g_MoviePrevPadButtons & CTRL_BTN_R2) == 0 && (g_MoviePadButtons & CTRL_BTN_R2) != 0) {
            g_MovieDebugSector += MOVIE_CD_SECTORS_PER_MINUTE;
        }
        if (prevSector != g_MovieDebugSector) {
            ArchiveReadFileFromCdSector(g_MovieDebugSector, pSectorData, CD_SECTOR_SIZE, 0, 0);
            ArchiveCdDataSync(0);
        }

        CdIntToPos(g_MovieDebugSector, &pos);
        FontPrintf(g_StrMovieMonitorPosition, g_MovieDebugSector, g_MovieDebugSectorRow * MOVIE_MONITOR_ROW_BYTES, pos.minute, pos.second, pos.sector);
        // the row start is walked by the text column, the hex column has its own cursor
        pAscii = pSectorData + g_MovieDebugSectorRow * MOVIE_MONITOR_ROW_BYTES;
        pHex = pAscii;
        for (line = 0; line < MOVIE_MONITOR_ROW_COUNT; line++) {
            FontPrintf(g_StrMovieMonitorRowOffset, (line + g_MovieDebugSectorRow) * MOVIE_MONITOR_ROW_BYTES);
            for (i = 0; i < MOVIE_MONITOR_ROW_BYTES - 1; i++) {
                FontPrintf(g_StrMovieMonitorHexByteSpaced, *pHex);
                pHex++;
            }
            FontPrintf(g_StrMovieMonitorHexByte, *pHex);
            pHex++;
            FontPrintf(g_StrMovieMonitorColon);
            for (i = 0; i < MOVIE_MONITOR_ROW_BYTES; i++) {
                c = *pAscii;
                if ((u32)(c - MOVIE_MONITOR_FIRST_PRINTABLE) < MOVIE_MONITOR_PRINTABLE_COUNT) {
                    FontPrintf(g_StrMovieMonitorChar, c);
                } else {
                    FontPrintf(g_StrMovieMonitorSpace);
                }
                pAscii++;
            }
            FontPrintf(g_StrMovieNewline);
        }
        FontPrintf(g_StrMoviePushCircleToMenu);
        if (g_MovieHeapDebugEnabled > 0) {
            HeapDebugDump(1, 0, 6, 0x808D);
        }
        FontDrawLetters(g_MovieDebugDrawBuffer->ot);
        func_80072F98((POLY_G4*)g_MovieDebugDrawBuffer->ot, &g_MovieDebugDrawBuffer->polyG4[0], 8, 0x14,
                      0x270, 0xA0);
        MovieUpdateGlowPoly((POLY_G4*)g_MovieDebugDrawBuffer->ot, &g_MovieDebugDrawBuffer->polyG4[1], 7,
                            0x13, 0x272, 0xA2);
        DrawSync(0);
        Vsync(0);
        PutDrawEnv(&g_MovieDebugDrawBuffer->drawEnv);
        PutDispEnv(&g_MovieDebugDrawBuffer->dispEnv);
        DrawOTag(&g_MovieDebugDrawBuffer->ot[0x1F]);
        cursor = g_MovieCursorIndex;
        if (action == MOVIE_PAD_ACTION_CIRCLE) {
            break;
        }
        g_MovieCursorIndex = cursor;
    }

    HeapFree(pSectorData);
    MovieClearFrameBuffer();
    pBase = &g_MovieDebugDrawBuffers[0];
    SetDefDrawEnv(&pBase[0].drawEnv, 0, 0, 0x140, 0xF0);
    SetDefDispEnv(&pBase[0].dispEnv, 0, 0xF0, 0x140, 0xF0);
    SetDefDrawEnv(&pBase[1].drawEnv, 0, 0xF0, 0x140, 0xF0);
    SetDefDispEnv(&pBase[1].dispEnv, 0, 0, 0x140, 0xF0);
    g_MovieDebugDrawBuffers[0].drawEnv.isbg = 1;
    g_MovieDebugDrawBuffers[1].drawEnv.isbg = 1;
    g_MovieDebugDrawBuffers[0].dispEnv.screen.x = 0;
    g_MovieDebugDrawBuffers[0].dispEnv.screen.y = 0xA;
    g_MovieDebugDrawBuffers[0].dispEnv.screen.w = 0x100;
    g_MovieDebugDrawBuffers[0].dispEnv.screen.h = 0xD8;
    g_MovieDebugDrawBuffers[1].dispEnv.screen.x = 0;
    g_MovieDebugDrawBuffers[1].dispEnv.screen.y = 0xA;
    g_MovieDebugDrawBuffers[1].dispEnv.screen.w = 0x100;
    g_MovieDebugDrawBuffers[1].dispEnv.screen.h = 0xD8;
}

// One entry of the archive directory the file-size lookup below reads: a 3-byte
// sector index and a 4-byte size, little-endian. The same 0x7-byte record as
// ArchiveEntry in slus_006.64/system/libarchive.c, which owns the type.
typedef struct {
    /* 0x0 */ u8 sector[3];
    /* 0x3 */ u8 size[4];
} ArchiveEntry; // Size: 0x7

int WorldMapSyncGearRideActors(u32 entryIndex) {
    ArchiveEntry* pEntry;
    u32 nOffset;
    int nFileSize;

    nOffset = entryIndex * sizeof(ArchiveEntry);
    pEntry = (ArchiveEntry*)(nOffset + g_ArchiveTable);
    nFileSize = (pEntry->size[3] << 0x18) + (pEntry->size[2] << 0x10) + (pEntry->size[1] << 0x8) + pEntry->size[0];
    return nFileSize;
}

// Spelling constraints of the body below (all measured, keep them):
//   - FontPrintf(g_StrMovieNewline) takes ONE argument, as MovieDebugSectorViewer calls it;
//     passing the path costs a `move a1,zero`.
//   - the hex/dec format is an if/else, not a ternary: cross-jumping then merges the two
//     FontPrintf calls and hoists `move a1,s0` above the branch, as retail does.
//   - ONE variable for the archive path: `pFileName = ArchiveGetFilePath(j + 1);` tested and
//     then walked. With a separate pPath gcc tests the return value directly and fills the
//     `beqz` delay slot with the copy where retail keeps a nop.
//   - the older 99.66% / 1236-byte in-body body is NOT a usable base (it re-inits `j` at the
//     loop header, an infinite listing) and the "plain 2.7.2 98.5" figure in the first notes
//     was a -G8 number; with this unit's -G0 it is 95.11.
// func_80075D8C: parked at 99.91%, 1232 bytes / 308 insns = retail's EXACT size and count.
// The residual is ONE construct: which of $s5/$s6 holds which hoisted constant, plus the
// emission order that follows the hand-out. Retail's preheader (all three are loop.c hoists,
// inserted just before .L80075DE4 and after the two `addu s2/s3,zero` source statements) is
//   ori s6,0x1249 / ori s4,0x1 / ori s5,0x5C
// ours is ori s6,0x5C / ori s5,0x1249 / ori s4,0x1: `count` (two uses, both emitting
// `addiu v0/1,s6,-20`) and `separator` (one use, live from the preheader to the deep scan)
// are swapped. Both are long-range callee-saved candidates and the loser needs a priority
// step no statement position gives it (lever 589: declaration order does not move this tie).
// How the body got here, in order (all source shapes, not flags):
//   1. the inner sector scan's back edge must be a GOTO (`if (j < entry + 0x14) goto sectorLine;`)
//      - lever a-goto-back-edge-stops-loop-c-hoisting-an-invariant-symbol-address: with no loop
//      note loop.c derives no giv, so retail's three inline `addiu a0,s0,1` come back
//      (96.43 -> 98.50).
//   2. `s32 separator = '\\'` as a source local live across the calls forces the 0x5C into a
//      callee-saved register and reaches retail's size (98.50 -> 99.91). The char literal
//      inline is `li a0,0x5c` inside the loop (98.50 / 1224 / 306) - loop.c hoists it out of
//      the inner while only, never out of the outer do-while - and a `char separator` costs an
//      `andi` (99.58 / 1236 / 309). Retail's 0x5C sitting at HOIST position (after the 0x1
//      hoist) rather than at a source statement's position is the hint for a next lane: a
//      spelling whose 0x5C is loop.c-hoisted into a callee-saved register AND whose `count`
//      outranks it.
// Round 654 (this redo lane) re-measured the park and closed four more spellings:
//   - `count = 0x1249;` hoisted before the loop: gcc folds both clamps to `li 0x1235`
//     (99.33 / 1228 / 307), so `count` must keep its def inside the do-while;
//   - the three preheader statements reordered (separator first): hand-out unchanged, only the
//     emission order moves (99.26) - emission follows the hand-out, not source order;
//   - `separator` initialised inside the loop (re-confirmed dead);
//   - permuter 3 min / 1363 iterations from THIS body: PERMUTER_NONE, base=40 best=40 (the two
//     earlier runs, on the in-body and the outside-init bodies, were NONE as well).
// Also measured dead in earlier rounds: for-loop form 95.49, `while (++j < entry + 0x14)`
// 96.43, a `next = j + 1` local 96.49, `1 + j` 96.43, and the presets (-O3 77.96, -O1 91.72,
// 2.7.2-cdk 82.0, plain 2.7.2 with this unit's -G0 95.11) against XenoMovie260G0's 99.91.
// Frame/registers are retail's (0x48, s0-s6); MovieDrawBuffer and the
// g_MovieDebugDrawBuffers[] buffers (0x18 bytes before each g_MovieStreamSlots[] MovieSlot)
// came out of this function.
// Round 663 CLOSED the swap with cc1's own allocator dump - it is not reachable from source:
// build/src/<unit>.c.i.greg/.lreg (`cc1 -da -dl -dg`) read
//   ;; 12 regs to allocate: 81 83 80 91 112 75 74 77 78 87 76 82
//   dispositions 75 in 16 (s0) 74 in 17 77 in 18 78 in 19 87 in 20 76 in 21 82 in 22
// i.e. the hand-out is strictly descending `floor_log2(refs) * refs / live_length` (verified
// for all twelve), count (76) 5 refs / 392 insns = 0.0255 and separator (82) 4 refs /
// 394 = 0.0203, so count is processed FIRST and takes the lower of the last two free
// registers. Retail wants separator first, which needs separator at 6 refs (2*6/394 = 0.0306)
// or count at 3. Retail's own stream pins both: s6 is one def plus two `addiu ...,s6,-0x14`
// uses, s5 one def plus one `bne` use, and in this cc1 a plus-operand reference counts 2
// while a jump-compare reference counts 3, so the two extra references separator would need
// are two emitted uses (a `subu` before the `bnez`) that retail does not have. Moving
// `separator = '\\';` inside the do-while swaps the two live lengths (394/392) and changes
// only the preheader emission order - measured 99.90%, not better.  Throwing one register
// away from the queue cannot help either: the 7th callee-saved value would land in s7, which
// retail's 0x48 frame does not save. Permuter, 4th run on this exact body: PERMUTER_NONE
// base=40 best=40 after 1395 iterations (three earlier runs on the two older bodies: NONE).
#ifndef NON_MATCHING
INCLUDE_ASM("asm/movie/nonmatchings/main/misc2", func_80075D8C);
#else
void func_80075D8C(void) {
    s32 alignedIndex;
    s32 remainder;
    s32 action;
    s32 entry;
    s32 j;
    s32 count;
    s32 hexMode;
    s32 showName;
    s32 size;
    char* pFileName;
    char* pCursor;
    s32 separator;
    MovieDrawBuffer* pBuffer;

    MovieClearFrameBuffer();
    entry = 0;
    ArchiveGetArchiveOffsetIndices(&alignedIndex, &remainder);
    ArchiveSetIndex(0, 0);
    hexMode = 0;
    showName = 0;
    separator = '\\';
    do {
        count = 0x1249;
        pBuffer = &g_MovieDebugDrawBuffers[0];
        if (g_MovieDebugDrawBuffer == pBuffer) {
            pBuffer = &g_MovieDebugDrawBuffers[1];
        }
        g_MovieDebugDrawBuffer = pBuffer;
        g_MovieDebugBufferParity = 1 - g_MovieDebugBufferParity;
        ClearOTagR(pBuffer->ot, 0x20);
        FontPrintf(D_80070450);
        FontPrintf(hexMode ? D_80070464 : D_8007046C);
        MovieUpdatePadCursor(0, 0, &action);
        if ((g_MoviePrevPadButtons & 0x1000) == 0 && (g_MoviePadButtons & 0x1000) != 0) {
            if (entry > 0) {
                entry--;
            }
        }
        if ((g_MoviePrevPadButtons & 0x10) == 0 && (g_MoviePadButtons & 0x10) != 0) {
            entry -= 0x14;
            if (entry < 0) {
                entry = 0;
            }
        }
        if ((g_MoviePrevPadButtons & 0x4000) == 0 && (g_MoviePadButtons & 0x4000) != 0) {
            if (entry < count - 0x14) {
                entry++;
            }
        }
        if ((g_MoviePrevPadButtons & 0x40) == 0 && (g_MoviePadButtons & 0x40) != 0) {
            entry += 0x14;
            if (entry > count - 0x14) {
                entry = count - 0x14;
            }
        }
        if ((g_MoviePrevPadButtons & 0x8) == 0 && (g_MoviePadButtons & 0x8) != 0) {
            hexMode = 1 - hexMode;
        }
        if ((g_MoviePrevPadButtons & 0x4) == 0 && (g_MoviePadButtons & 0x4) != 0) {
            showName = 1 - showName;
        }
        j = entry;
sectorLine:
        {
            if (WorldMapSyncGearRideActors(j) == 0) {
                if (hexMode) {
                    FontPrintf(D_80070474, j);
                } else {
                    FontPrintf(D_80070488, j);
                }
            } else {
                if (hexMode) {
                    FontPrintf(D_8007049C, j, ArchiveDecodeSector(j + 1));
                } else {
                    FontPrintf(D_800704AC, j, ArchiveDecodeSector(j + 1));
                }
                if (showName) {
                    if (WorldMapSyncGearRideActors(j) < 0) {
                        FontPrintf(D_800704BC, -WorldMapSyncGearRideActors(j));
                    } else {
                        pFileName = ArchiveGetFilePath(j + 1);
                        if (pFileName != NULL) {
                            if (*pFileName != '\0') {
                                pCursor = pFileName;
                                while (*pCursor != '\0') {
                                    if (*pCursor == separator) {
                                        pFileName = pCursor + 1;
                                    }
                                    pCursor++;
                                }
                            }
                            FontPrintf(D_800704C4, pFileName);
                        } else {
                            FontPrintf(g_StrMovieNewline);
                        }
                    }
                } else {
                    if (hexMode) {
                        FontPrintf(D_800704C8, WorldMapSyncGearRideActors(j));
                    } else {
                        FontPrintf(D_800704D4, WorldMapSyncGearRideActors(j));
                    }
                }
            }
            j++;
        }
        if (j < entry + 0x14) goto sectorLine;
        FontPrintf(g_StrMoviePushCircleToMenu);
        if (g_MovieHeapDebugEnabled > 0) {
            HeapDebugDump(1, 0, 6, 0x808D);
        }
        FontDrawLetters(g_MovieDebugDrawBuffer->ot);
        func_80072F98((POLY_G4*)g_MovieDebugDrawBuffer->ot, &g_MovieDebugDrawBuffer->polyG4[0], 8, 0x14, 0x130, 0xC0);
        MovieUpdateGlowPoly((POLY_G4*)g_MovieDebugDrawBuffer->ot, &g_MovieDebugDrawBuffer->polyG4[1], 7, 0x13, 0x132, 0xC2);
        DrawSync(0);
        Vsync(0);
        PutDrawEnv(&g_MovieDebugDrawBuffer->drawEnv);
        PutDispEnv(&g_MovieDebugDrawBuffer->dispEnv);
        DrawOTag(&g_MovieDebugDrawBuffer->ot[0x1F]);
    } while (action != 2);
    ArchiveSetIndex(alignedIndex, remainder);
}
#endif






void MovieResetPlaybackAndClearScreen(void) {
    long pad[6];
    RECT rect;

    rect = g_MovieClearRect;
    g_MoviePlayMode = 0;
    g_MoviePadButtons = -1;
    if (g_MovieStreamArchiveSection == 0) {
        ArchiveSetIndex(ARCHIVE_DIR_MOVIES, 0);
        if (g_MovieStreamFileIndex >= (s16)ArchiveDecodeSizeAbsolute(2)) {
            return;
        }
        SetDispMask(0);
    } else if (g_MovieStreamArchiveSection == 1) {
        ArchiveSetIndex(ARCHIVE_DIR_MOVIES, 1);
        if (g_MovieStreamFileIndex >= (s16)ArchiveDecodeSizeAbsolute(1)) {
            return;
        }
        SetDispMask(0);
    } else if (g_MovieStreamArchiveSection == 2) {
        return;
    }
    g_MovieStreamSlots[0].isbg = 0;
    g_MovieStreamSlots[1].isbg = 0;
    if (g_MovieStreamRgb24 != 0) {
        g_MovieDebugDrawBuffers[0].dispEnv.isrgb24 = 1;
        g_MovieDebugDrawBuffers[1].dispEnv.isrgb24 = 1;
    }
    func_80076488();
    Vsync(0);
    ClearImage(&rect, 0, 0, 0);
    DrawSync(0);
    Vsync(0);
    g_MovieStreamSlots[0].isbg = 1;
    g_MovieStreamSlots[1].isbg = 1;
    if (g_MovieStreamRgb24 != 0) {
        g_MovieDebugDrawBuffers[0].dispEnv.isrgb24 = 0;
        g_MovieDebugDrawBuffers[1].dispEnv.isrgb24 = 0;
    }
}

// non-void: gcc reorg moves the delay-slot fill (li v0,1) differently when the
// function returns void; retail keeps the nop after each branch and the 0x30 frame.
s32 MovieStartStreamWithMode(u8 mode) {
    long pad[6];
    s32 state;

    state = g_MovieStreamArchiveSection;
    g_MoviePlayMode = mode;
    g_MoviePadButtons = -1;
    if (state == 0) {
        ArchiveSetIndex(ARCHIVE_DIR_MOVIES, 0);
        if (g_MovieStreamFileIndex >= (s16)ArchiveDecodeSizeAbsolute(2)) {
            return;
        }
    } else if (state == 1) {
        ArchiveSetIndex(ARCHIVE_DIR_MOVIES, 1);
        if (g_MovieStreamFileIndex >= (s16)ArchiveDecodeSizeAbsolute(1)) {
            return;
        }
    } else if (state == 2) {
        return;
    }
    g_MovieDebugDrawBuffers[0].drawEnv.isbg = 0;
    g_MovieDebugDrawBuffers[1].drawEnv.isbg = 0;
    g_MovieDebugDrawBuffers[0].dispEnv.isrgb24 = 1;
    g_MovieDebugDrawBuffers[1].dispEnv.isrgb24 = 1;
    func_80076488();
}

typedef void (*MovieFrameCallback)(u16 frame, s32 arg1, u16 arg2);
extern void func_801D37CC(int, int, int, int, int, int, int, int, int, int, int, int, MovieFrameCallback);
extern void func_801D3538(int, int, int, int, int, int, int);
extern void func_801D43B0(void);
extern void func_801D3F7C(void);
extern void func_801D4318(void);
extern void GameCheckAndHandleSoftReset(void);
extern s32 D_80077020;
extern s32 D_80077398;
extern s32 D_800773A0;
extern s32 D_800773A4;
extern s32 D_800773A8;
extern s32 g_MovieFrameStamps[];
extern s32 D_800773BC[];
extern u8 D_8004FE46;
extern void MovieRequestFrame(u16 arg0, s32 arg1, u16 arg2);

typedef struct {
    /* 0x0   */ u8 unk0[0x90];
    /* 0x90  */ RECT clearRect;
    /* 0x98  */ u8 unk98[0x200];
    /* 0x298 */ RECT moveRect;
    /* 0x2A0 */ u8 unk2A0[0x8];
} MovieRenderLocals; // Size: 0x2A8

// func_80076488: the notes below are the history from 94.35%; the current best body and residuals are the ROUND 726 lines at the bottom of this note.
// Round 531 gains (both kept). (1) The loop-flag argument is NOT a ?: - retail duplicates the three-insn call prefix (move a0 / lui+addiu t0 / sw mode,0x14) into BOTH arms of `bnez g_MovieLoopPlayback` and shares the argument tail, which is what two whole func_801D37CC calls under if/else with the literals 1 and 0 give after gcc cross-jumps them (85.79 -> 93.70). A single call with `? 1 : 0` folds to sltu. (2) The inner loop bound is the expression `i < nRate / 10`, not an nFrames local: the expression gives retail's `subu v0,v0,v1 / blez v0 / move s6,v0` copy (276 insns, 94.35); an nFrames local gives `subu s6,v0,v1` and 275 insns.
// RESIDUAL 1, loop preheader order (dominant, ~20 lines): retail emits divide then preheader (mult in the bnez delay slot, sra/mfhi/sra/subu, blez, move i, move nFrames, lui+addiu D_800773BC, lui+addiu g_MovieFrameStamps, li nCounter,1). Ours emits the two lui+addiu pairs and li nCounter,1 before sra/mfhi, because the pointer/nCounter statements precede the hoisted divide and gcc fills the mult gap with them. Retail i=nCounter=s4/s0 follows from that order. MEASURED no change: swapping the pTimeA/pTimeB statements (only register numbers move); strength-reducing by hand - array indexing g_MovieFrameStamps[nCounter] and D_800773BC[nCounter] instead of the pointer locals hoists both bases out of the OUTER loop into s8, one extra insn, worse.
// RESIDUAL 2, prologue: retail's `lui v0,%hi(g_MovieStreamArchiveSection) / lw v0` is the FIRST instruction, before `addiu sp`, which is why its clearRect copy then uses a2/v1/a0; ours sinks the load to its first use after the copy and uses a1/v0/v1. Source order already matches retail (state load, clearRect copy, the two zero stores, branch) and moving the load earlier in the source compiles byte-identically.
// Frame/locals (measured, reusable): one 0x2A0 local (MovieRenderLocals) at sp+0x38 puts clearRect on 0xC8 and moveRect on 0x2D0; Vsync is int Vsync(int); g_MovieVerticalOffset is stored 32-bit and read lhu twice; D_800773A0 is lw in (0xF0-x)/2 and lh as the argument; `(u16)(*(u16*)&g_MovieVerticalOffset + 0xF0)` is the +0xF0 argument (retail's andi 0xffff proves the sum stays narrow); the tail is ONE return with `if (g_MoviePrevDrawBufferIndex == 0) { ...tail... } return 0;`, which reproduces retail's bnez-with-move-v0-zero slot.
// Preset is right: 2.6.0 (unit) 94.35, gcc-2.7.2-psx 84.49, gcc-2.7.2-cdk-psx compile-failed. No twin (twin_for.py).
// RESIDUAL 1 re-measured (round 543): the tell is now proven - a loop.c-hoisted INVARIANT or a strength-reduced GIV init lands AFTER the for-condition's hoisted divide, a plain source statement lands BEFORE it. Retail's pointer/counter inits are after, so they are not source statements before the loop; but every giv spelling that puts them there costs more than it wins. Measured: (a) `nFrames = nRate / 10;` before the three inits, loop bound `i < nFrames` = 275 insns / 93.95% (the divide folds to `subu s6,v0,v1`); (b) the two pointer inits moved INSIDE the loop body (loop.c hoists them; semantics unchanged since they are only ever initialised once) = 274 insns / 93.70%, and only nCounter's `li` stays misplaced; (c) `g_MovieFrameStamps[i * 2]` / `D_800773BC[i * 2]` indexing with nCounter as the guard alone = 277 insns / 93.44%, BUT its preheader shows the right order - `blez v0 / move i / move nFrames / move s1,s8` - because the giv init is a copy of a base gcc CSEs out of the OUTER loop into s8, which is the one extra insn (and it stops strength-reducing the second array, which falls back to `lui at / addu at,at,v0 / sw v1,0(at)`). So retail's plain `lui+addiu %lo` with no shared base is a hand pointer; the mechanism that would place it after the divide is the one that also adds the s8 copy. Declaration order of i/nCounter/locals: byte-identical 94.35 (not a knob).
// ROUND 584 re-measure: un-parked and re-scored the round-543 body unchanged - 94.35%, 276 vs 276 insns, 1104 bytes = retail's exact size, 66 differing lines, all of them the two init-placement residuals below. No edits made this round and no repark note changes: the two levers (a-divide-in-a-for-condition-hoists-with-a-copy-into-the-count, g-biv-init-and-latch-move-together) already name this function with the measured negatives, and both residuals are compiler init placement, not spelling.
// ROUND 629 (park lane) re-measure: body unchanged, 94.35% / 276 vs 276 insns / 1104 bytes = retail's exact size, 66 differing lines, the same two residuals (RESIDUAL 2's prologue load and RESIDUAL 1's preheader order). One negative MEASURED THIS ROUND CORRECTS (b) ABOVE: with the three inits written inside the loop body, gcc 2.6's loop.c does NOT hoist them - they re-run every iteration, emitting two `sw ...,0(at)` through $at per pass with no callee-saved pointer bivs, 261 insns / 89.86% and WRONG CODE - so (b)'s 93.70 figure was some other spelling; do not treat inits-in-body as a candidate. (a) re-confirmed 275 / 93.95%, and the unit's own cc1 output shows why it cannot fix the order: with `nFrames = nRate / 10;` as the FIRST statement of the block the emitted order is still `la D_800773BC / la g_MovieFrameStamps / li 1 / sra / mfhi / sra / subu / blez`, i.e. gcc places the divide after the inits whatever the source order says, so retail's divide-first preheader is a compiler placement and not reachable from C. Permuter not run: 94.35 is below the 99% cut for a park lane.
// ROUND 665 (park lane): body unchanged, 94.35% / 276 vs 276 / 1104 = retail's exact size. Two more measured negatives: writing the index init as a statement (`i = 0;` then `for (; i < nRate / 10; i++)`) and putting an empty `do { } while (0);` between the three inits and the `for` both compile BYTE-IDENTICAL to this body (the front end drops the empty loop, so it creates no block boundary for sched2 to respect). Diagnosis sharpened, and it is one fact for both residuals: retail's three inits sit AFTER its `blez` entry test, i.e. they are loop.c's giv inits in the LOOP-START block, while ours are preheader statements in the same block as the divide, so sched2 lifts the two `lui/addiu` pairs and `li 1` above the mult/mfhi chain (retail's `mult` starts in the `bnez` delay slot). The register hand-out differs the same way: retail pTimeB=s2 pTimeA=s1 temp=s3 i=s4 nCounter=s0, this body pTimeB=s4 pTimeA=s3 temp=s1 i=s0 nCounter=s2 - one rotation, same saved-set size, so both residuals are the sched2/loop.c block placement and not a spelling.
// ROUND 686 (park lane): body unchanged, 94.35% / 276 vs 276 / 1104 = retail's exact size. Three more measured negatives. (d) A for-init comma form, `for (i = 0, nCounter = 1, pTimeB = D_800773BC, pTimeA = g_MovieFrameStamps; i < nRate / 10; i++)`, compiles BYTE-IDENTICAL to this body - the front end normalises it back into preheader statements, so it is not a way to reach loop.c's giv-init placement. (e) Variant (c) re-measured exactly (it was 93.44 in the round-543 note; with `g_MovieFrameStamps[i * 2] = v0; D_800773BC[i * 2] = v1;` and only `nCounter += 2;` in the body it is 93.80%, 276 insns) and the MECHANISM is now named: it does give retail's preheader order (`blez / move i / move nFrames / move s1,s8`), but the giv-init constant `&g_MovieFrameStamps` is invariant w.r.t. the OUTER loop, so gcc hoists its `lui+addiu` into s8 in the outer preheader and copies it per pass (`move s1,s8`) where retail re-forms it in place, and the second array also loses its strength reduction (`lui at / addu at,at,v0 / sw v1,0(at)`). Retail's in-place `lui+addiu` pair proves the address is computed inside the outer loop and never hoisted, i.e. a hand pointer biv - and a hand pointer biv being initialised only once is exactly what puts its init in the preheader before the entry test. The two shapes are mutually exclusive in gcc 2.6.0. (f) -O3 screened for the whole unit (try_flags --all --opt -O3): this function stays 94.35 and the already-matched neighbours break (MovieResetPlaybackAndClearScreen 99.55, MovieInitGteState 96.60, MovieBuildViewMatrix 98.57, MovieDebugSectorViewer 94.70), so the unit's -O2 is confirmed and the residual is not a flag.
// ROUND 726 (park lane): 94.35 -> 97.77% by moving the inner-loop preheader into its own BLOCK. Three edits, each measured:
// (1) `nFrames = nRate / 10;` then `if (nFrames > 0) { ...inits...; do { body } while (++i < nFrames); }` - the if/do-while split puts the pointer inits in the block AFTER the entry test, which is retail's order (`blez` first, then i=0, then the inits); 94.35 -> 96.80% at retail's 276 insns / 1104 bytes.
// (2) MovieRenderLocals is 0x2A8, not 0x2A0: with an 8-byte tail the frame becomes retail's 0x308 and every save offset matches (ra at 0x304); 96.80 -> 96.88% at retail's exact size. Nothing in the code reads the tail, so it is `u8 unk2A0[0x8]`; the type has no other user (grepped).
// (3) `nCount = nFrames;` inside the if with the loop bound on nCount gives retail's `subu v0,v0,v1 / blez v0 / ... / move s6,v0` - nFrames' live range ends at the copy so it stays in v0 - and with `i = 0;` written FIRST in the if block this is 97.77% at 277 insns / 1108 bytes, 53 differing rows, register map retail's except i/temp swapped (retail temp=s3 i=s4; this body temp=s4 i=s3).
// RESIDUALS on that body: (A) the blez delay slot is a `nop` where retail has the i=0 move, so reorg did not fill from the fall-through block - that nop IS the whole +4 bytes over retail; (B) the i/temp one-slot swap above; (C) the entry block: retail hoists `lui v0/lw v0 (g_MovieStreamArchiveSection)` ABOVE `addiu sp` while our compile keeps it after the clearRect copy (26 of the 53 rows) - the statement order already matches retail's, and the already-matched MovieCheckStreamFileHeader in this file DOES get that hoist from an identical first statement, so it is reachable from C but not through statement order.
// Measured negatives this round: `if (nFrames > 0) { inits; for (i = 0; i < nFrames; i++) }` = 277 / 1108 / 96.30% (the for's own entry test is not folded into the if's); `if (nRate / 10 > 0)` guard with `do { ... } while (++i < nRate / 10)` = 277 / 1108 / 96.59% (divide recomputed); `nCount = nFrames` before `i = 0` = 97.28% with i=0 scheduled last.
// The pre-726 body (no nCount, i=0 last in the if block) is 96.88% at retail's exact 276 / 1104 with 64 rows - one line of edit away from this one if the exact size matters more than the percentage.
// ROUND 741 (park lane): 97.77 -> 98.24%, now at retail's exact 276 insns / 1104 bytes, 28 differing rows ALL in the entry block.
// The fix was residual (A): write `i = 0;` BEFORE the `if (nFrames > 0)` instead of first inside it. The blez delay-slot nop is gone (reorg fills it with retail's move s4,zero), the loop body is instruction-identical, and the +4 bytes over retail are recovered. 97.77 -> 98.24%.
// Residual left, and it is a wall: retail hoists `lui v0/lw v0 (g_MovieStreamArchiveSection)` ABOVE `addiu sp`, keeps it in v0, and that is why its clearRect copy uses a2/v1/a0 where ours uses a1/v0/v1 (the load is the only difference; everything from the bnez down matches). MEASURED this round: three source orders of the same four entry statements compile BYTE-IDENTICALLY - (state load first), (copy first), (load, two zero stores, copy) - all 276 / 1104 / 98.24%, so the entry-block order is sched2's placement and not reachable from statement order. MovieCheckStreamFileHeader's identical first statement does get the hoist only because its entry block has no memory copy for the scheduler to sink the load behind.
// (A)/(B)/(C) of the round-726 note below: (A) fixed above; (B) the i/temp register swap disappeared with it; (C) is the residual line above.
// func_80076488: PARKED at best 98.24% (276 insns / 1104 bytes = retail); the one residual is the entry-block load hoist, and every measured negative is in the lines above.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/movie/nonmatchings/main/misc2", func_80076488);
#else
s32 func_80076488(void) {
    MovieRenderLocals locals;
    s32 state;
    s32 index;
    s32 mode;
    s32 i;
    s32 nCounter;
    s32 nRate;
    s32 nFrames;
    s32 nCount;
    s32 v0;
    s32 v1;
    s32* pTimeA;
    s32* pTimeB;
    MovieDrawBuffer* pDrawBuffer;

    state = g_MovieStreamArchiveSection;
    locals.clearRect = g_MovieClearRect;
    g_MovieStopCountdown = 0;
    D_80077020 = 0;
    mode = 1;
    if (state == 0) {
        mode = 0;
        index = g_MovieStreamFileIndex + 3;
    } else {
        index = g_MovieStreamFileIndex + 2;
    }
    if (ArchiveDecodeSize(index) == 0x18) {
        SetDispMask(1);
        D_8004FE46 = 0;
        return;
    }
    Vsync(0);
    ClearImage(&locals.clearRect, 0, 0, 0);
    DrawSync(0);
    Vsync(0);
    g_MovieDrawBufferIndex = 0;
    g_MoviePrevDrawBufferIndex = 0;
    func_801D43B0();
    if (D_800773A0 > 0) {
        g_MovieVerticalOffset = (0xF0 - D_800773A0) / 2;
    } else {
        g_MovieVerticalOffset = 0;
    }
    func_801D3538(0x140, 0xF0, 0x80, 0x10, 0x20, 0x800, *(u16*)&g_MovieStreamRgb24);
    D_801D68B4 = 0;
    if (g_MovieLoopPlayback != 0) {
        func_801D37CC(index, D_800773A8, *(u16*)&D_800773A4, *(u16*)&g_MovieTotalFrames,
            *(u16*)&D_80077398, mode, 1, 0, *(u16*)&g_MovieVerticalOffset, 0,
            (u16)(*(u16*)&g_MovieVerticalOffset + 0xF0), *(s16*)&D_800773A0, MovieRequestFrame);
    } else {
        func_801D37CC(index, D_800773A8, *(u16*)&D_800773A4, *(u16*)&g_MovieTotalFrames,
            *(u16*)&D_80077398, mode, 0, 0, *(u16*)&g_MovieVerticalOffset, 0,
            (u16)(*(u16*)&g_MovieVerticalOffset + 0xF0), *(s16*)&D_800773A0, MovieRequestFrame);
    }
    nRate = 0x1E;
    PutDrawEnv(&g_MovieDebugDrawBuffers[g_MovieDrawBufferIndex].drawEnv);
    pDrawBuffer = g_MovieDebugDrawBuffers;
    PutDispEnv(&g_MovieDebugDrawBuffers[g_MovieDrawBufferIndex].dispEnv);
    SetDispMask(1);
    for (;;) {
        if (D_80077020 == 0) {
            nFrames = nRate / 10;
            i = 0;
            if (nFrames > 0) {
                nCount = nFrames;
                pTimeB = D_800773BC;
                pTimeA = g_MovieFrameStamps;
                nCounter = 1;
                do {
                    v0 = Vsync(1);
                    func_801D3F7C();
                    v1 = Vsync(1);
                    if (nCounter < 0x20) {
                        *pTimeA = v0;
                        *pTimeB = v1;
                    }
                    nCounter += 2;
                    pTimeB += 2;
                    pTimeA += 2;
                } while (++i < nCount);
            }
            nRate = nRate % 10;
        }
        nRate += 0x1E;
        MovieFadeAudioOnPadPress();
        GameCheckAndHandleSoftReset();
        Vsync(0);
        PutDispEnv(&g_MovieDebugDrawBuffers[g_MoviePrevDrawBufferIndex].dispEnv);
        g_MoviePrevDrawBufferIndex = g_MovieDrawBufferIndex;
        if (g_MovieStopCountdown == 1) {
            break;
        }
        if (g_MovieStopCountdown > 1) {
            g_MovieStopCountdown -= 1;
        }
    }
    func_801D4318();
    if (g_MoviePrevDrawBufferIndex == 0) {
        DrawSync(0);
        Vsync(0);
        locals.moveRect.x = 0;
        locals.moveRect.y = 0xF0;
        locals.moveRect.w = 0x1E0;
        locals.moveRect.h = 0xF0;
        MoveImage(&locals.moveRect, 0, 0);
        DrawSync(0);
        Vsync(0);
        PutDispEnv(&g_MovieDebugDrawBuffers[1].dispEnv);
    }
    return 0;
}
#endif








void MovieRequestFrame(u16 arg0, s32 arg1, u16 arg2) {
    g_MovieCurrentFrame = arg0;
    if (D_801D68B4 == 1) {
        if (arg2 != g_MovieVerticalOffset) {
            g_MovieDrawBufferIndex = 0;
        } else {
            g_MovieDrawBufferIndex = 1;
        }
    } else if (arg2 != g_MovieVerticalOffset) {
        g_MovieDrawBufferIndex = 0;
        g_MoviePrevDrawBufferIndex = 0;
    } else {
        g_MovieDrawBufferIndex = 1;
        g_MoviePrevDrawBufferIndex = 1;
    }
    if (arg0 < g_MovieTotalFrames) {
        return;
    }
    if (g_MovieLoopPlayback != 0) {
        return;
    }
    g_MovieStopCountdown = 1;
}

void MovieFadeAudioOnPadPress(void) {
    g_MoviePrevPadButtons = g_MoviePadButtons;
    g_MoviePadButtons = ControllerGetButtonState(0);
    if (g_MoviePrevPadButtons == g_MoviePadButtons) {
        if (g_MoviePrevPadButtons != 0) {
            g_MoviePadHoldFrames++;
            if (g_MoviePadHoldLimit < g_MoviePadHoldFrames) {
                g_MoviePrevPadButtons = 0;
                g_MoviePadHoldLimit = 1;
                g_MoviePadHoldFrames = 0;
            }
        } else {
            g_MoviePadHoldLimit = MOVIE_PAD_HOLD_LIMIT_FRAMES;
            g_MoviePadHoldFrames = 0;
        }
    } else {
        g_MoviePadHoldLimit = MOVIE_PAD_HOLD_LIMIT_FRAMES;
        g_MoviePadHoldFrames = 0;
    }
    if ((g_MoviePrevPadButtons & CTRL_BTN_CROSS) == 0 && (g_MoviePadButtons & CTRL_BTN_CROSS) != 0 && g_MoviePlayMode == 0) {
        SoundSetCdVolumeWithFade(0, MOVIE_PAUSE_CD_FADE_FRAMES);
        g_MovieStopCountdown = MOVIE_PAUSE_STOP_DELAY_FRAMES;
    }
    if ((g_MoviePrevPadButtons & CTRL_BTN_START) == 0 && (g_MoviePadButtons & CTRL_BTN_START) != 0 && g_MoviePlayMode == 0) {
        SoundSetCdVolumeWithFade(0, MOVIE_PAUSE_CD_FADE_FRAMES);
        g_MovieStopCountdown = MOVIE_PAUSE_STOP_DELAY_FRAMES;
    }
}

void MovieInitGteState(void) {
    MATRIX* pColorMatrix;

    SetGeomScreen(0x200);
    SetGeomOffset(0xA0, 0x78);
    pColorMatrix = &g_MovieColorMatrix;

    g_MovieTranslationMatrix.m[0][0] = 0x1000;
    g_MovieTranslationMatrix.m[1][1] = 0x1000;
    g_MovieTranslationMatrix.m[2][2] = 0x1000;
    g_MovieRotationBaseMatrix.m[0][0] = 0x1000;
    g_MovieRotationBaseMatrix.m[1][1] = 0x1000;
    g_MovieRotationBaseMatrix.m[2][2] = 0x1000;

    g_MovieLightMatrix.m[0][0] = 0x93D;
    g_MovieLightMatrix.m[0][1] = -0x93D;
    g_MovieLightMatrix.m[0][2] = -0x93D;

    g_MovieTranslationMatrix.m[0][1] = 0;
    g_MovieTranslationMatrix.m[0][2] = 0;
    g_MovieTranslationMatrix.m[1][0] = 0;
    g_MovieTranslationMatrix.m[1][2] = 0;
    g_MovieTranslationMatrix.m[2][0] = 0;
    g_MovieTranslationMatrix.m[2][1] = 0;
    g_MovieRotationBaseMatrix.m[0][1] = 0;
    g_MovieRotationBaseMatrix.m[0][2] = 0;
    g_MovieRotationBaseMatrix.m[1][0] = 0;
    g_MovieRotationBaseMatrix.m[1][2] = 0;
    g_MovieRotationBaseMatrix.m[2][0] = 0;
    g_MovieRotationBaseMatrix.m[2][1] = 0;
    g_MovieLightMatrix.m[1][0] = 0;
    g_MovieLightMatrix.m[1][1] = 0;
    g_MovieLightMatrix.m[1][2] = 0;
    g_MovieLightMatrix.m[2][0] = 0;
    g_MovieLightMatrix.m[2][1] = 0;
    g_MovieLightMatrix.m[2][2] = 0;

    pColorMatrix->m[0][0] = 0x969;
    pColorMatrix->m[0][1] = 0;
    pColorMatrix->m[0][2] = 0;
    pColorMatrix->m[1][0] = 0x969;
    pColorMatrix->m[1][1] = 0;
    pColorMatrix->m[1][2] = 0;
    pColorMatrix->m[2][0] = 0x969;
    pColorMatrix->m[2][1] = 0;
    pColorMatrix->m[2][2] = 0;

    SetColorMatrix(pColorMatrix);
    SetBackColor(0x60, 0x60, 0x60);
}

void WorldMapScriptOp04SetScratchPosition(void) {
    long pad[6];
    MATRIX* pMatrix;

    MovieBuildViewMatrix();
    pMatrix = &g_MovieViewMatrix;
    SetRotMatrix(pMatrix);
    SetTransMatrix(pMatrix);
}

void MovieBuildViewMatrix(void) {
    MATRIX* pRotMatrix;
    s32* pTrans;
    VECTOR* pPos;
    SVECTOR* pAngle;
    s32 dz;
    s32 dx;
    s32 dzSq;
    s32 dxSq;
    s32 dy;

    pPos = &g_MovieViewPosition;
    pAngle = &g_MovieViewAngle;
    dz = pPos->vz - g_MoviePrevViewPosition.vz;
    dzSq = dz * dz;
    dx = pPos->vx - g_MoviePrevViewPosition.vx;
    dxSq = dx * dx;
    dy = pPos->vy - g_MoviePrevViewPosition.vy;
    pAngle->vx = ratan2(dy, SquareRoot0(dzSq + dxSq));
    pAngle->vy = -ratan2(dx, dz);
    pRotMatrix = &g_MovieRotationMatrix;
    RotMatrix(pAngle, pRotMatrix);
    RotMatrixZ(g_MovieViewRoll, pRotMatrix);
    MulMatrix2(&g_MovieRotationBaseMatrix, pRotMatrix);
    pRotMatrix->t[0] = 0;
    pRotMatrix->t[1] = 0;
    pRotMatrix->t[2] = SquareRoot0(dxSq + dy * dy + dzSq);
    pTrans = g_MovieTranslationMatrix.t;
    pTrans[0] = g_MovieViewTarget.vx - pPos->vx;
    pTrans[1] = g_MovieViewTarget.vy - pPos->vy;
    pTrans[2] = g_MovieViewTarget.vz - pPos->vz;
    CompMatrix(pRotMatrix, &g_MovieTranslationMatrix, &g_MovieViewMatrix);
}
