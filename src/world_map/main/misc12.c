#include "common.h"
#include "main/game.h"
#include "psyq/libgpu.h"
#include "psyq/libgte.h"

extern s32 func_80095414(s32 *pPos, s32 *pRot, s32 *pOut, s32 nSpeed, s32 nMode);
extern void WorldMapSetSpriteSetParent(int, int);
extern s16 g_WorldMapPathFrame;
extern s16 D_8009BD44;
extern s32 g_WorldMapCameraTarget;
extern s32 g_WorldMapCameraTargetZ;
extern s32 g_WorldMapScrollTargetY;
extern s32 g_WorldMapProjectionDistance;
extern s32 g_WorldMapPathPointHeights[];
extern u16 D_1F8000A8;
extern void WorldMapBuildPathFrame(s16 *pOut, s32 *pSrc, s32 nHeight, u16 *pAngles);
extern void WorldMapWrapPosition(void *p);
extern u16 g_WorldMapPad1Released;
extern s16 g_WorldMapMode4AreaId;
extern s32 g_WorldMapMode4EntryTriggered;
extern u8 *WorldMapGetTileEntry(s32 x, s32 z);
extern u8 g_WorldMapZoneId;
extern s16 g_WorldMapAreaId;
extern u16 g_WorldMapViewRotationY[];
extern u8 g_WorldMapZoneProximity;
extern void *g_WorldMapAreaRect;
extern u32 g_WorldMapZoneAreaRects[3];
extern u16 D_8009B6D0;
extern u32 D_8009B6D4[3];
extern u16 D_8009B6E0;
extern u16 g_WorldMapPad1Held;
extern s32 g_WorldMapL2R2Pressed;
extern s32 g_WorldMapL2R2PressedLast;
extern s32 g_WorldMapL2R2PressEdge;
extern s32 g_WorldMapFadeLevel;
extern s32 g_WorldMapMode;
extern s32 D_8009C5A8;
extern s32 g_WorldMapPlayerPosition;
extern s32 g_WorldMapPlayerPositionY;
extern s32 g_WorldMapPlayerPositionZ;
extern s32 g_WorldMapPlayerRotation;
extern s32 g_WorldMapQueuedCharacterCount;
extern s32 WorldMapGetTilePlaneHeight(s32 x, s32 z);
extern s32 g_WorldMapCameraHeight;
extern s16 g_WorldMapCameraRot;
extern s16 g_WorldMapViewRotationZ[];
extern s16 g_WorldMapPlayerAngle;
extern u32 g_WorldMapScrollTargetX[];
extern s16 g_WorldMapCameraPathAnglesModes1To5[];
extern s16 g_WorldMapCameraPathAnglesMode7[];
extern s16 g_WorldMapCameraPathHeightsModes1To5[];
extern s16 g_WorldMapCameraPathHeightsMode7[];
extern s32 g_WorldMapCameraTargetY;
extern SVECTOR D_8009BD48;
extern s32 g_WorldMapRotationMatrixValid;
extern s32 func_80091FF8(s32 nLimit, u16 *pIn, s16 *pOfs);

typedef struct {
    /* 0x00 */ u8 unk0[0x4];
    /* 0x04 */ s16 command;
    /* 0x06 */ s16 targetSlot; // the slot index WorldMapStartSlot is called for
    /* 0x08 */ u8 pad8[0x10];
    /* 0x18 */ s32 (*pEnterHandler)(s32); // run once when the slot machine enters it; returns the next state
    /* 0x1C */ s32 (*pUpdateHandler)(s32); // run every frame; NULL while the slot is free
    /* 0x20 */ s16 state;
    /* 0x22 */ s16 stateTimer;
    /* 0x24 */ u16 hidden; // nonzero: the slot contributes no trail point
    /* 0x26 */ u8 unk26[0x2];
    /* 0x28 */ s32 x;
    /* 0x2C */ s32 y;
    /* 0x30 */ s32 z;
    /* 0x34 */ s32 w; // fourth word of the x/y/z vector, copied whole with it
    /* 0x38 */ u32 dirX;
    /* 0x3C */ u32 dirY;
    /* 0x40 */ u32 dirZ;
    /* 0x44 */ u32 unk44;
    /* 0x48 */ s16 angle;
    /* 0x4A */ s16 moveSpeed;
    /* 0x4C */ void *pSprite;
    /* 0x50 */ s32 unk50;
    /* 0x54 */ s32 unk54;
    /* 0x58 */ s32 unk58;
    /* 0x5C */ s32 unk5C;
    /* 0x60 */ s32 unk60;
    // 0x64 is reused per slot mode: the mode 1 update (WorldMapMode1UpdateSlot) keeps the
    // phase of its yaw ramp here and the camera-path modes store their angle track pointer
    // in it, so no single type fits; the pointer spelling is cast at those two sites.
    /* 0x64 */ s32 unk64;
    /* 0x68 */ s16 *pCameraPathHeights;
    /* 0x6C */ s32 unk6C;
    /* 0x70 */ s32 unk70;
    /* 0x74 */ u32 unk74;
    /* 0x78 */ s32 targetAngle;
    /* 0x7C */ s32 pathIndex;
} WorldMapPlayer; // Size: 0x80

typedef struct {
    /* 0x00 */ u16 hidden; // nonzero hides the entry: modes 4/5 set entries 1-3, modes 6/7 clear them
    /* 0x02 */ u8 unk2[0x6];
    /* 0x08 */ s32 pos[4];
    /* 0x18 */ u16 rotX;
    /* 0x1A */ u16 rotY;
    /* 0x1C */ u16 rotZ;
    /* 0x1E */ u8 pad1E[0x2];
    /* 0x20 */ MATRIX matrix;
    /* 0x40 */ u8 unk40[0x14];
} WorldMapRot; // Size: 0x54

typedef struct {
    /* 0x000 */ WorldMapRot entry[4];
} WorldMapSource; // Size: 0x150, the entry table at g_WorldMapGroups has stride 0x54

extern WorldMapPlayer *g_WorldMapSlots;
extern WorldMapSource *g_WorldMapGroups;

typedef struct {
    /* 0x0 */ u32 w[4];
} Quad; // Size: 0x10


void WorldMapGetGameStatePosition(s32 *pOut) {
    pOut[0] = g_GameState.scriptPosX << 12;
    pOut[1] = g_GameState.scriptPosY << 12;
    pOut[2] = g_GameState.scriptPosZ << 12;
}

void WorldMapSetGameStatePosition(s32 *pIn) {
    g_GameState.scriptPosX = pIn[0] >> 12;
    g_GameState.scriptPosY = pIn[1] >> 12;
    g_GameState.scriptPosZ = pIn[2] >> 12;
}

void WorldMapSelectAreaRectByState(void) {
    u16 nEntry;
    void *pRect;

    if (g_WorldMapZoneProximity == 0) {
        return;
    }
    switch (g_WorldMapZoneId) {
    case 0xF:
        nEntry = D_8009B6D0;
        pRect = g_WorldMapZoneAreaRects;
        break;
    case 0x10:
        nEntry = D_8009B6E0;
        pRect = D_8009B6D4;
        break;
    default:
        return;
    }
    g_WorldMapAreaRect = pRect;
    g_WorldMapAreaId = nEntry;
}
s32 WorldMapFindStepDirection(s32 *pPos, s32 *pDir, s32 nSpeed) {
    s32 nAngle;
    s32 out[4];
    s32 rot[4];

    for (nAngle = 0; nAngle < 0x1000; nAngle += 0x100) {
        rot[0] = rcos(nAngle);
        rot[2] = -rsin(nAngle);
        if (func_80095414(pPos, rot, out, nSpeed, 2) == 1) {
            return nAngle;
        }
    }
    return -1;
}
// best: 99.79%, 868 bytes = retail's exact size, 217 insns. The body below is INSTRUCTION-
// IDENTICAL to retail except the head's scriptAngle register ($a0 here, retail $v1); the
// other differing rows are spellings (both jtbl_ operands, `addiu s0,s2,%lo(D_1F8000A0)`
// written as the folded literal 160, and the `j .L8008E3D8` arms, all check_bin-identical).
// Round 516 CLOSED arm 7: three named loads do the work the barriers could not - `nRotation`
// holds g_WorldMapPlayerRotation from the x block to the tail (that is what puts rot's load
// in retail's first block and its `sh` two blocks later), and `nY`/`nQueued` name the two
// tail loads so their `lw`s come out above the `sh` with retail's $v0/$a0 pair. The last
// 0.2% came from extending nY's life to the return (`nY = nRet; return nY;`, permuter
// PERMUTER_BETTER base=65 best=25): that one edit re-ranks the tail block's local hand-out
// and swaps rot/posY from $a0/$v1 to retail's $v1/$a0, with no other instruction moving.
// History of the same arm, for anyone retrying here. Retail is [state store][pos load]
//    [rot load][sw x][posZ load][nop][sw z]
//    [posY load][queued load][sh angle][sw unk74][sw y]; this body loads rot first and
//    stores angle in that first block. The `do { } while (0);` barriers after state/x/z
//    (a measured lever, h-an-empty-do-while-pins-a-run-of-stores) are what bought 91.93 ->
//    98.59 and retail's byte count; without them the arm batches all five loads and is two
//    nops short (860 bytes). Retail's angle store sits TWO blocks below its load, which no
//    statement order reaches; only an early `nRotation = g_WorldMapPlayerRotation` local
//    stored late would, and that is what finally worked (see above). Tried and measured then:
//    no barriers (91.93), barriers after x and z with angle last (94.76, 868 but batching),
//    angle after x with barriers (97.23), angle first with barriers (98.59 = best).
// 2. Head: nAngle (g_GameState.scriptAngle) sits in $v1 in retail, $a0 here (4 lines).
//    Moving `hidden = 0` above the WorldMapGetGameStatePosition call is what puts the
//    jal delay slot right (retail does, 88.15 -> 89.24).
// 3. Known-good spelling differences: the two jtbl_ operands (this unit owns its tables,
//    .rodata vs jtbl_800709F8/jtbl_80070A10) and `addiu s0,s2,%lo(D_1F8000A0)` written as
//    the folded literal 160. Naming D_1F8000A0 instead emits a separate lui/halfword
//    store per field (87.35) because gcc will not share the symbol's high half across
//    .vx/.vy/.vz; the u16* pScratchPos spelling is the sibling
//    WorldMapModeInitGroupRotations' and reproduces its store order.
// Presets measured on this body: cdk -O2 71.14, 2.6.0 -O2 86.81, -O1 73.35, -O3 76.35,
// -fno-schedule-insns2 86.24 - the unit's XenoWorldMap flags are right.
// Round 516 re-measured and closed the rest of the routes: a 4-minute permuter run reported
// PERMUTER_NONE (base=295 best=295, 1697 iterations), so arm 7 is not a statement-order or
// declaration edit. Dropping the nAngle local (head and both arms read pPlayer->angle
// directly, which is what retail's two `lhu 72(s1)` reloads look like) is 93.12 / 852 bytes:
// the local is load-bearing. Writing arm 7 as retail's own store order with no barriers
// (state, x, z, angle, unk74, y) reproduces retail's STORE order and per-field registers
// exactly but costs the nop (864 bytes, 95.05), because cc1 then batches all five loads above
// the state store where retail interleaves [lw Position][lw Rotation][sw x][lw PositionZ]
// [nop][sw z]; retail's PositionZ/PositionY/Queued loads all reuse $v0, so its serial
// schedule follows from register reuse and no source order reproduced it (sched1 wall).
// Round 529 re-measured this body: 99.79% / 868 bytes = retail's size, and the WHOLE residual
// is three lines - the head's scriptAngle value uses $a0 here and $v1 in retail (`lui/lhu/sh
// a0` against `lui/lhu/sh v1`). The first switch's `andi` dispatch takes $v1 in BOTH, so
// retail simply reused $v1 for the dying load; the emitted instructions are otherwise
// identical, which means the qty structure is identical too and only the allocator's
// processing order differs (the switch temp is live out of the entry block, the load is not).
// Measured this round, every one at retail's 868 bytes: `u32 nAngle` 99.52 (worse, 74 lines);
// nAngle declared first among the locals 99.79 (identical); an explicit
// `s32 nState = g_GameState.worldMapState & 0x1FFF;` local in front of the first switch
// 99.79 (identical); 3-minute permuter PERMUTER_NONE base=25 best=25, 1545 iterations.
// parked: 99.79% / 868 bytes = retail's EXACT size; the whole residual is 3 lines - the head's
// scriptAngle value takes $a0 here and $v1 in retail (lui/lhu/sh a0 against lui/lhu/sh v1), and
// retail reuses $v1 for the first switch's andi dispatch result, so the load pseudo simply died
// in the register the andi then took. Every other instruction is identical, so the qty structure
// is identical and only the allocator's processing order differs.
// Round 538 re-measured the park at 99.79 (868 bytes, unchanged) and closed two more routes:
// the chained spelling pPlayer->angle = nAngle = g_GameState.scriptAngle at the load with the
// later store deleted compiles BYTE-IDENTICALLY (99.79), so the embedded-assignment lever does
// not reach a caller-saved one-ref tie here; and a 4-minute permuter run is PERMUTER_NONE
// base=25 best=25 (1791 iterations), the third run on this body (round 516 4-min, round 529 3-min).
/*
s32 func_8008E190(s32 idx) {
    WorldMapPlayer *pPlayer;
    u16 *pScratchPos;
    s32 nRet;
    u16 nAngle;
    s32 nY;
    s32 nQueued;
    s32 nRotation;
    pPlayer = g_WorldMapSlots + idx;
    pPlayer->hidden = 0;
    WorldMapGetGameStatePosition(&pPlayer->x);
    nRet = 1;
    nAngle = g_GameState.scriptAngle;
    pPlayer->dirZ = 0;
    pPlayer->dirY = 0;
    pPlayer->dirX = 0;
    pPlayer->unk64 = 0;
    pPlayer->unk60 = 0;
    pPlayer->unk74 = 0;
    pPlayer->pCameraPathHeights = (s16 *)0xFFD80000;
    pPlayer->unk70 = 0;
    pPlayer->unk6C = 0;
    pPlayer->angle = nAngle;
    pScratchPos = (u16 *)0x1F800000;
    switch (g_GameState.worldMapState & 0x1FFF) {
    case 0:
        nRet = 3;
        break;
    case 1:
    case 2:
        pPlayer->moveSpeed = 0xC;
        break;
    case 3:
    case 4:
        pPlayer->moveSpeed = 0x20;
        break;
    }
    switch (g_WorldMapMode) {
    case 1:
        pPlayer->y = WorldMapGetTilePlaneHeight(pPlayer->x, pPlayer->z);
        break;
    case 2:
    case 3:
        pPlayer->state = 1;
        pPlayer->y = WorldMapGetTilePlaneHeight(pPlayer->x, pPlayer->z);
        break;
    case 4:
    case 5:
        pPlayer->state = 3;
        do { } while (0);
        pPlayer->x = g_WorldMapPlayerPosition;
        do { } while (0);
        pPlayer->z = g_WorldMapPlayerPositionZ;
        pPlayer->y = WorldMapGetTilePlaneHeight(pPlayer->x, pPlayer->z) + 0xFFFC0000;
        pPlayer->angle = g_WorldMapPlayerRotation;
        pPlayer->unk74 = g_WorldMapQueuedCharacterCount;
        *(Quad *)g_WorldMapScrollTargetX = *(Quad *)&pPlayer->x;
        nAngle = pPlayer->angle;
        g_WorldMapGroups->entry[3].hidden = 1;
        g_WorldMapGroups->entry[2].hidden = 1;
        g_WorldMapGroups->entry[1].hidden = 1;
        g_WorldMapPlayerAngle = nAngle;
        break;
    case 7:
        pPlayer->state = 2;
        do { } while (0);
        pPlayer->x = g_WorldMapPlayerPosition;
        nRotation = g_WorldMapPlayerRotation;
        do { } while (0);
        pPlayer->z = g_WorldMapPlayerPositionZ;
        do { } while (0);
        nY = g_WorldMapPlayerPositionY;
        nQueued = g_WorldMapQueuedCharacterCount;
        pPlayer->angle = nRotation;
        pPlayer->unk74 = nQueued;
        pPlayer->y = nY;
        *(Quad *)g_WorldMapScrollTargetX = *(Quad *)&pPlayer->x;
        g_WorldMapPlayerAngle = pPlayer->angle;
        break;
    }
    *(Quad *)g_WorldMapGroups->entry[0].pos = *(Quad *)&pPlayer->x;
    g_WorldMapGroups->entry[0].hidden = pPlayer->hidden;
    pScratchPos[0x50] = -(pPlayer->unk70 >> 12);
    pScratchPos[0x51] = pPlayer->angle;
    pScratchPos[0x52] = g_WorldMapViewRotationZ[0];
    RotMatrixYXZ((SVECTOR *)&pScratchPos[0x50], &g_WorldMapGroups->entry[0].matrix);
    RotMatrixYXZ((SVECTOR *)&pScratchPos[0x50], &g_WorldMapGroups->entry[1].matrix);
    WorldMapSetGameStatePosition(&pPlayer->x);
    g_GameState.scriptAngle = pPlayer->angle;
    switch (D_8009C5A8) {
    case 2:
        pPlayer->state = 0x24;
        break;
    case 3:
        pPlayer->state = 0x28;
        pPlayer->pathIndex = 0;
        break;
    case 4:
        pPlayer->state = 0x30;
        pPlayer->pathIndex = 0;
        break;
    case 5:
        pPlayer->state = 0x34;
        pPlayer->pathIndex = 0;
        break;
    }
    nY = nRet;
    return nY;
}*/
INCLUDE_ASM("asm/world_map/nonmatchings/main/misc12", func_8008E190);



// objdiff reads 99.80% here and always will: the two differences are both spellings of
// retail's bytes, not different bytes (check_bin OK). One is the switch's table operand
// (`jtbl_80070A30` against `.rodata`), the other is `addiu $s0,$s2,%lo(D_1F8000A0)`, which
// this body writes as the folded literal 0xA0 off the same base register. Reaching the
// reloc by naming the symbol costs the shared base (388 bytes, 93.12).
s32 WorldMapModeInitGroupRotations(s32 idx) {
    WorldMapPlayer *pPlayer;
    u16 *pScratchPos;
    s32 nRet;

    pPlayer = g_WorldMapSlots + idx;
    *(Quad *)g_WorldMapGroups->entry[0].pos = *(Quad *)&pPlayer->x;
    g_WorldMapGroups->entry[0].hidden = pPlayer->hidden;
    nRet = 1;
    pScratchPos = (u16 *)0x1F800000;
    if ((g_GameState.worldMapState & 0x1FFF) == 0) {
        nRet = 3;
    }
    switch (g_WorldMapMode) {
    case 1:
        pPlayer->y = WorldMapGetTilePlaneHeight(pPlayer->x, pPlayer->z);
        break;
    case 2:
    case 3:
        pPlayer->state = 1;
        pPlayer->y = WorldMapGetTilePlaneHeight(pPlayer->x, pPlayer->z);
        break;
    case 4:
    case 5:
        g_WorldMapGroups->entry[3].hidden = 1;
        g_WorldMapGroups->entry[2].hidden = 1;
        g_WorldMapGroups->entry[1].hidden = 1;
        break;
    case 6:
    case 7:
        g_WorldMapGroups->entry[3].hidden = 0;
        g_WorldMapGroups->entry[2].hidden = 0;
        g_WorldMapGroups->entry[1].hidden = 0;
        break;
    }
    pScratchPos[0x50] = -(pPlayer->unk70 >> 12);
    pScratchPos[0x51] = pPlayer->angle;
    pScratchPos[0x52] = g_WorldMapViewRotationZ[0];
    RotMatrixYXZ((SVECTOR *)&pScratchPos[0x50], &g_WorldMapGroups->entry[0].matrix);
    RotMatrixYXZ((SVECTOR *)&pScratchPos[0x50], &g_WorldMapGroups->entry[1].matrix);
    return nRet;
}

s32 WorldMapInitActorAtGameStatePosition(s32 idx) {
    WorldMapPlayer *pPlayer;
    u16 nAngle;

    pPlayer = g_WorldMapSlots + idx;
    WorldMapGetGameStatePosition(&pPlayer->x);
    pPlayer->y = 0x80000;
    nAngle = g_GameState.scriptAngle;
    pPlayer->moveSpeed = 0x20;
    pPlayer->unk74 = 3;
    pPlayer->pCameraPathHeights = (s16 *)0xFFD80000;
    pPlayer->dirZ = 0;
    pPlayer->dirY = 0;
    pPlayer->dirX = 0;
    pPlayer->hidden = 0;
    pPlayer->unk60 = 0;
    pPlayer->unk64 = 0;
    pPlayer->unk6C = 0;
    pPlayer->state = 8;
    pPlayer->angle = nAngle;
    *(Quad *)g_WorldMapScrollTargetX = *(Quad *)&pPlayer->x;
    g_WorldMapPlayerAngle = pPlayer->angle;
    *(Quad *)g_WorldMapGroups->entry[0].pos = *(Quad *)&pPlayer->x;
    return 1;
}
extern void WorldMapInitSpriteGroupSprites(s32, void *, void *);
extern void WorldMapDeactivateSpriteGroup(s32);
extern s16 WorldMapGetTileHalfIndex(void *);
extern s32 WorldMapGetTileKindValue(s32, s16);
extern s32 WorldMapFindStepDirection(s32 *, s32 *, s32);
extern void WorldMapFindZoneAtPosition(void *, s32, s32, u8 *, u8 *);
extern s32 WorldMapSelectAreaAtPosition(void *, s32);
extern void WorldMapQueueZoneEntry(s32, s32 *, s32, s32);
extern void WorldMapAddSlotPosition(s16, s32 *);
extern void WorldMapInitRandomTimers(void);
extern s32 WorldMapMoveActorTowardTarget(WorldMapPlayer *pPlayer);
extern void WorldMapBuildDirectionFromPositions(s32 *, s32 *, u32 *, s16 *);
extern void WorldMapPlayBgmFromBuffer(s32, s32);
extern s32 SoundSetAudioManagerVolumeWithFade(s32, s32, s32);
extern s32 SoundPlaySoundEffectOnFreePair(s32);
extern s32 func_80093A5C(s32, s32);
extern s32 func_80095CD4(s32 *, u32 *, s32 *, s32, s32);
extern s32 g_SoundAudioManager;
extern s16 g_WorldMapZoneEntryCount;
extern void *g_MenuSedsFile;
extern s32 g_WorldMapSoundBankBuffer;
extern s32 g_WorldMapSoundBankFileIndex;
extern s32 g_WorldMapMode7SoundBankBuffer;
extern s32 g_WorldMapMode7SoundBankFileIndex;
extern s16 g_NextMapId;
extern s16 g_NextMapFlags;
extern u16 g_NextMapRotationY;
extern s32 g_WorldMapExitFlag;
extern s32 g_WorldMapLoopActive;
extern s32 g_WorldMapAreaMode;
extern s16 D_8009B1AC[];
extern s16 D_8009B1B0[];
extern s16 D_8009B1D4[];
extern s16 D_8009B1D8[];

extern s32 WorldMapUpdateSlotTurnAndPressEntry(WorldMapPlayer *pPlayer);
extern s32 func_80090FB4(WorldMapPlayer *pPlayer);
extern void WorldMapUpdateRandomTimers(void);
extern s32 g_WorldMapTpageAbr;
extern s32 g_WorldMapDrawMode;

// Earlier rounds (REDO1/REDO2), still valid: retail s-roles are range-specific, so do not try to map one local per register; the entry-block order residual is that retail does WorldMapStartSlot, then the four-word g_WorldMapScrollTargetX copy, then lhu g_GameState.worldMapState, then ori 0x4000, then andi 0x1FFF, then sh, where the compile hoists the lhu above the copy; retail switch tree from that block tests 2 first, then slti 3, then 1, then 3.
// best 65.57% (8304 bytes / 2076 insns; retail 8312 / 2078). REDO3: un-parked, re-measured 65.57 - the park text compiles and the number is real. Four measured facts for the next lane, no new best found this round:
// (1) FRAME, exact. Retail: addiu sp,-0x48, 8 saved words (s0-s6,ra at 0x28-0x44), and NO other sp access except 8 stores to 0x10 at the eight five-arg call sites (3 x WorldMapFindZoneAtPosition, 4 x func_80095414, 1 more), so its outgoing-args area is 0x28 while only 0x14 is ever used and there is no stack local. Compile: .frame 64 with regs=9 args=24 = addiu sp,-0x40, saves at 0x18-0x3C. Every saved-register offset therefore differs by 0x10. That 0x10 is not reachable by adding call arguments or a stack local (both would leave a sp-based address in the code; retail has none). Explaining retail's 0x28 args area is step one for any future lane.
// (2) The compile's ninth callee-saved register is $19 = addu s3,slot,0x28 (address of slot->x), live from .s offset +68 to +206 - the entry block through the first arms of the second switch - across calls; retail re-forms addiu a0,s2,0x28 per use. Compiled map: $22=s6=idx, $20=s4=slot, $18=s2=0x1F800000, $21=s5=command, $23=s7=nRet, $16/$17 arm temps.
// (3) CALL COUNTS: retail 139 jal vs compile 135 - short 2 x WorldMapInitSpriteGroupSprites and 2 x RotMatrixYXZ, i.e. one [InitSpriteGroupSprites, RotMatrixYXZ, RotMatrixYXZ] group (retail 0x8008FE88 then 0x8008FEC0/0x8008FED0) plus one more InitSpriteGroupSprites. This C body already contains all 17 Init and 14 Rot call sites, so those four are lost inside gcc (cross-jump or dead-code), which means two of my arms are shaped identically where retail's two differ - THAT is the structural residual to chase here, not the allocator. Walk the 17 retail sites (0x8008E90C, E9C4, EA44, EE28, EE44, EF4C, F208, F258, F2DC, F5D0, F630, F8C0, FC38, FE88, 90160, 90404, 90500) against the C's 17 and find the pair gcc merged.
// (4) One arm's call ORDER is off: retail has WorldMapStartSlot then SoundPlaySoundEffectOnFreePair then WorldMapWrapPosition, the compile WorldMapWrapPosition, DeactivateSpriteGroup, SoundPlaySoundEffectOnFreePair, DeactivateSpriteGroup.
// Presets re-screened and unchanged (do not re-run): unit flags 65.57, gcc-2.7.2-cdk 57.84, gcc-2.6.0 64.85, -O3 60.15. Keep the three entry-switch copies (merging them measured 64.29 last round).
// REDO4: best 66.62% (8344 bytes / 2086 insns; retail 8312 / 2078) - three block-boundary barriers bought +1.05 over REDO3's 65.57 and made the frame and the saved-register set match retail:
//  (a) `do { } while (0);` between the four-word g_WorldMapScrollTargetX copy and `nTmp = g_WorldMapState | 0x4000` (65.98);
//  (b) one between `nState = nTmp & 0x1FFF` and `g_WorldMapState = nTmp` (66.08) - those two give retail's exact entry order (copy; lhu state; ori; andi; sh), only the lhu of pPlayer->angle is four instructions late;
//  (c) one between the 0x1F8000A8/AA/AC store group and the InitSpriteGroupSprites(1,...) call in the turnToTarget arm (66.62, +48 bytes). It did NOT break the call merge below, so the merge is not the basic-block boundary: keep the barrier for the size and the score.
//  FRAME: retail 0x48 = 0x28 args + 8 saved words at 0x28..0x44 (s0-s6, ra); the compile is 0x38 = 0x18 args + the SAME 8 saved words at 0x18..0x34. The saved set matches, so the whole 0x10 gap is retail's outgoing-args area, still unexplained: 5 arguments resolve to 0x18, and retail's 0x28 needs nine arguments or a 0x18-byte by-value argument, while ghidra says no callee takes more than 5.
//  STRUCTURAL RESIDUAL, located: retail has 17 InitSpriteGroupSprites and 14 RotMatrixYXZ jals, the compile 15 and 12 (a 3-jal group plus 1 Init). Retail keeps two copies of the turn-arm tail, Init at 0x8008FE88 with Rot at 0x8008FEBC/0x8008FED0 and the byte-identical copy whose Init is 0x8008F5D0; the copies differ ONLY in the order of the stores to 0x1F8000A2 (angle) and 0x1F8000A4 (g_WorldMapViewRotationZ[0]), 162-then-164 versus 164-then-162. The C already carries that per-arm order and gcc still shares one copy, with the sprite count a0 as a live-in: case 0x29 stores A0/A2/A4, jumps into case 0x31's copy, which redoes them in A0/A4/A2 order. Next lane: make the two arms differ in something gcc cannot see through (an extra statement between the 0x1F8000A8 group and Init did not do it) - that is 4 jals, about 16 bytes.
//  ALSO OFF: the compile emits one InitSpriteGroupSprites before WorldMapFindStepDirection in the case-4 region where retail's order is FindStepDirection, GetTilePlaneHeight, Init(2), DeactivateSpriteGroup(1); that is block placement, not a C difference.
// 
// REDO5 (this lane) re-measured 66.62% (8344 bytes / 2086 insns; retail 8312 / 2078) - the park compiles and the number is real.
// (1) FRAME QUESTION SETTLED: it is NOT an args area. Manual frame layout for gcc-2.7.2 is [args][vars][saved]; retail's addiu sp,-0x48 with s0-s6+ra at 0x28..0x44 is args=0x18 + vars=0x10 + regs=0x20. Measured with tools/scripts/cc1_probe.sh on this unit's real cc1: a 5-arg call gives args=24, 6 args gives 24; args=40 (0x28) needs 9-10 int args OR 4 register args + an 0x18-byte by-value struct, and BOTH of those store to 0x14 and beyond, which retail never does - its whole function has exactly 24 sp references (8 sw of a 5th arg to 0x10, 16 saved-register accesses). So retail has ONE 0x10-byte stack local whose slot is allocated but never memory-accessed. Declaring the ScrollTargetX 4-word copy as a Quad temp DOES reproduce retail's frame exactly (.frame 72, vars=16, args=24, regs=8, saved at 0x28..0x44) but scored 66.22 / 8376 bytes: gcc then emits 2 stores + 2 loads at 0x18/0x1C that retail does not have. Four probe shapes of a 0x10 local (struct assignment through a temp, field-wise build, temp read into a 5-arg call) all emit sp accesses, so no spelling found that allocates the slot and keeps it silent. Keep the current no-temp body.
// (2) CALL RESIDUAL MADE EXACT: full jal census .s vs compiled .s - every callee count is identical (StartSlot 28, DeactivateSpriteGroup 18, GetTilePlaneHeight 9, GetTileHalfIndex 6, func_80093A5C 5, func_80095414 4, MoveActorTowardTarget 4, BuildDirectionFromPositions 4, SelectAreaAtPosition 3, FindZoneAtPosition 3, ...) EXCEPT WorldMapInitSpriteGroupSprites retail 17 / ours 15 and RotMatrixYXZ retail 14 / ours 12. Both shortfalls are in the first half (<0x80090000): retail Init sites E90C E9C4 EA44 EE28 EE44 EF4C F208 F258 F2DC F5D0 F630 F8C0 FC38 FE88, ours 12; every site at or above 0x80090160 matches. The missing group is exactly [Init 0x8008F5D0, Rot 0x8008F56C, Rot 0x8008F580]: our C has all 17/14 call sites, so gcc shares that block with the 0x8008FE88/0x8008FEBC/0x8008FED0 copy.
// (3) The older note's claim that those two copies differ only in the 0xA2/0xA4 store order is WRONG (re-read this round): both store 0xA4 then 0xA2 into the Rot delay slot. They differ structurally - the F5 copy forms $s0=$s3+0xA0 right after the WorldMapSelectAreaRectByState jal and falls through into a timer-decrement + WorldMapGetTileHalfIndex block, while the FE copy forms $s0 at 0x8008FE70 and ends with j .L800905E8; and the FE copy reads g_WorldMapViewRotationZ through $s1 (its address live in a register from earlier) where the F5 copy re-forms lui/lhu. Unmerging therefore needs one arm to keep &g_WorldMapViewRotationZ[0] in a local live across the earlier block, not a store-order change.
// (4) Presets were re-screened last round (unit 65.57, cdk 57.84, 2.6.0 64.85, -O3 60.15) and the three entry-switch copies must stay (merging them measured 64.29).
// REDO5 (this lane): best 66.62% (8344 bytes / 2086 insns; retail 8312 / 2078); this number is the one measured WITH the frame now matching retail (below).
// (1) FRAME CLOSED - the whole 0x10 gap was a dead stack local, exactly as lever j-an-unused-local-array-is says, not an args area. Adding `u_long unusedFrame[4];` (never referenced) gives .frame 72 = args=24 + vars=16 + regs=8 with s0-s6+ra at 0x28..0x44 and NO access to the slot - byte-for-byte retail's frame, and 32 fewer differing lines (2484 -> 2452) at the same 8344 bytes / 66.62%. Measured negatives this round: a USED 0x10 temp (the ScrollTargetX copy through a Quad, or nested assignment) also gives .frame 72 but emits 2 sw + 2 lw at 0x18/0x1C and costs 32 bytes / -0.40% (66.22), and cc1_probe on this unit's cc1 shows a 5-arg call gives args=24 and 0x28 needs nine int args or 4 regs + an 0x18 by-value struct, both of which would store to 0x14 and above - retail's only args-area access is the 5th-arg word at 0x10 (8 sites, all 0x10, nothing higher), so args=0x28 was impossible.
// (2) CALL RESIDUAL NOW EXACT: full jal census .s vs compiled .s - every callee count identical except WorldMapInitSpriteGroupSprites retail 17 / ours 15 and RotMatrixYXZ retail 14 / ours 12 (StartSlot 28, DeactivateSpriteGroup 18, GetTilePlaneHeight 9, GetTileHalfIndex 6, func_80093A5C 5, func_80095414 4, MoveActorTowardTarget 4, BuildDirectionFromPositions 4, SelectAreaAtPosition 3, FindZoneAtPosition 3, ...). Both shortfalls are in the first half (<0x80090000): retail Init sites E90C E9C4 EA44 EE28 EE44 EF4C F208 F258 F2DC F5D0 F630 F8C0 FC38 FE88 vs ours 12, and every site at or above 0x80090160 matches. The missing group is exactly [Init 0x8008F5D0, Rot 0x8008F56C, Rot 0x8008F580] - our C has all 17/14 call sites, so cc1 shares that block with the 0x8008FE88/0x8008FEBC/0x8008FED0 copy.
// (3) The older note's claim that those two copies differ only in the 0xA2/0xA4 store order is WRONG (re-read): both store 0xA4 then 0xA2 into the Rot delay slot. They differ structurally - the F5 copy forms $s0=$s3+0xA0 right after the WorldMapSelectAreaRectByState jal and falls through into a timer-decrement + WorldMapGetTileHalfIndex block, while the FE copy forms $s0 at 0x8008FE70 and ends with j .L800905E8; and the FE copy reads g_WorldMapViewRotationZ through $s1 (address live in a register from earlier) where the F5 copy re-forms lui/lhu. Unmerging needs one arm to keep &g_WorldMapViewRotationZ[0] in a local live across the earlier block, not a store-order change.
// (4) Presets were re-screened in REDO4 (unit 65.57, cdk 57.84, 2.6.0 64.85, -O3 60.15) and the three entry-switch copies must stay (merging them measured 64.29). With the frame now exact, the residual is the allocator map plus that one shared [Init,Rot,Rot] group.
// REDO6 (round 642): best 68.78% (8332 bytes / 2083 insns; retail 8312 / 2078), 2277 differing lines, frame AND saved set now retail's: .frame 72 = args 24 + vars 16 + regs 7, .mask 0x803f0000 (s0-s5+ra; retail also has s6). MEASURED WIN THIS ROUND - THE SHARED TEMPS WERE THE 'ALLOCATOR WALL': nTmp had 121 uses and nStep 68 across the whole body, i.e. ONE allocno each whose live range is the entire function, so each took a callee-saved register and dragged the whole hand-out with it. Splitting a temp into one copy per top-level 'case' label (a mechanical rename, and ONLY where the next occurrence after the label is a definition, which is what makes it safe) measured: nTmp alone 66.71 -> 68.26 with .frame 72 / .mask 0x807f0000 = retail's exact frame and saved set; + nStep 68.73 (regs drops to 7); + pHeight 68.78, 2447 -> 2277 differing lines. Splitting at '} else {' boundaries as well as 'case' is WORSE (66.46 at 8292 bytes, 20 bytes UNDER retail = instructions lost) because it makes 40+ one-use locals. pScratch (the 0x1F800000 base, 59 uses) must NOT be split - retail holds it in s3 for the whole function. The body's generated names nTmp1..nTmp12 / nStep1..nStep8 / pHeight1..pHeight6 are placeholders for that split and are the first thing to tidy toward per-arm names. Two smaller measured edits also in this body: (a) assign pPlayer/nCommand BEFORE pScratch at the top (66.62 -> 66.65), and (b) the entry block is now retail's exact order because nTmp was split into nFlags plus a separate s16 nAngle: lhu state / lhu angle / ori / andi s0 / sh state / sh angle, where writing g_WorldMapPlayerAngle = pPlayer->angle AFTER the state store forces the load below it (gcc cannot move a pointer load above a symbol store) - that pair is worth +0.06 alone. STILL OPEN, named: retail has 17 WorldMapInitSpriteGroupSprites / 14 RotMatrixYXZ jals, this body 15 / 12 - one [Init 0x8008F5D0, Rot 0x8008F56C, Rot 0x8008F580] group is shared with the 0x8008FE88/0x8008FEBC/0x8008FED0 copy; REDO5's (3) note on how they differ stands (the FE copy reads g_WorldMapViewRotationZ through s1, an address live from earlier in that arm, while the F5 copy re-forms lui/lhu) and the next lever to try there is the array-alias spellings of a-two-use-symbol-address-rematerialises. Also still open: the entry switch wants addiu s1,s2,0x28 (a live &pPlayer->x) which the body re-forms as addiu a0,s4,40 per use, and nState lands in s1 where retail has s0.
// REDO7 (round 6xx): re-measured 68.78% (8332 bytes / 2083 insns; retail 8312 bytes = 2078 insns), 2277 differing lines; the body compiles and the number is real. No new best this lane, so no lever moved it.
// (1) The +20 bytes are NOT the &pPlayer->x address pairs: retail has the same shape. At 0x8008EB80-0x8008EBB4 it forms the address into $s0 (addiu $s0,$s2,0x28) and reuses it across GetTileHalfIndex/GetTileKindValue (addu $a0,$s0,0 in the beqz delay slot), and it even carries the same dead addiu $a0,$s2,0x28 in the bne delay slot that our $16 copy has. That arm already matches modulo register names.
// (2) The residual is the CALLEE-SAVED MAP, stated exactly. retail: idx=$s5, nRet=$s6, 0x1F800000=$s3, command=$s4, pPlayer=$s2, &pos=$s1, nState=$s0, .mask 0x807f0000 (8 saved). ours: idx=$s3, nRet=$s5, 0x1F800000=$s1, pPlayer=$s4, command=$s2, $s0 an address home shared by nState, &pPlayer->x and pScratch+0x24, .mask 0x803f0000 (7 saved). gcc hands call-saved registers out by allocno priority (usage-weighted), not declaration order, so the map follows reference counts that a rewritten body reproduces only if it matches retail's statements one for one; the three top-of-function assignment orders tried in earlier rounds moved it by at most 0.03. Nothing hand-sized is left here.
// (3) Measured negatives this lane: none - no experiment was run past the two checks above, because every candidate I could name is a whole-body rewrite. One located structural difference still stands from REDO6: retail has 17 WorldMapInitSpriteGroupSprites / 14 RotMatrixYXZ jals, this body 15 / 12 - one 3-jal group shared by two arms, worth 16 bytes.
/*
s32 func_8008E76C(s32 idx) {
    WorldMapPlayer *pPlayer;
    s32 *pScratch;

    s32 nState;
    s32 nRet;
    s32 nTmp;
    s32 nTmp1;
    s32 nTmp2;
    s32 nTmp3;
    s32 nTmp4;
    s32 nTmp5;
    s32 nTmp6;
    s32 nTmp7;
    s32 nTmp8;
    s32 nTmp9;
    s32 nTmp10;
    s32 nTmp11;
    s32 nTmp12;
    s32 nTmp13;
    s32 nTmp14;
    s32 nTmp15;
    s32 nTmp16;
    s32 nTmp17;
    s32 nTmp18;
    s32 nTmp19;
    s32 nTmp20;
    s32 nTmp21;
    s32 nTmp22;
    s32 nTmp23;
    s32 nTmp24;
    s32 nTmp25;
    s32 nTmp26;
    s32 nTmp27;
    s32 nTmp28;
    s32 nStep;
    s32 nStep1;
    s32 nStep2;
    s32 nStep3;
    s32 nStep4;
    s32 nStep5;
    s32 nStep6;
    s32 nStep7;
    s32 nStep8;
    s32 nStep9;
    s32 nStep10;
    s32 nStep11;
    s32 nStep12;
    s32 nStep13;
    s32 nStep14;
    s32 nStep15;
    s32 nStep16;
    s32 nStep17;
    s32 nStep18;
    s32 nStep19;
    s32 nStep20;
    s16 nCommand;
    s16 nAngle;
    s32 nFlags;
    s16 *pHeight;
    s16 *pHeight1;
    s16 *pHeight2;
    s16 *pHeight3;
    s16 *pHeight4;
    s16 *pHeight5;
    s16 *pHeight6;
    s16 *pHeight7;
    s16 *pHeight8;
    s16 *pHeight9;
    s16 *pHeight10;
    s16 *pHeight11;
    s16 *pHeight12;
    s16 *pHeight13;
    s16 *pHeight14;
    s16 *pHeight15;
    u_long unusedFrame[4];

    nRet = 1;
    pPlayer = g_WorldMapSlots + idx;
    nCommand = pPlayer->command;
    pScratch = (s32 *)0x1F800000;
    if (nCommand == 4) {
        pPlayer->command = 0;
        pPlayer->unk74++;
        if (g_WorldMapQueuedCharacterCount == pPlayer->unk74) {
            WorldMapStartSlot(8, 9);
            *(Quad *)g_WorldMapScrollTargetX = *(Quad *)&pPlayer->x;
            do { } while (0);
            nFlags = g_GameState.worldMapState;
            nAngle = pPlayer->angle;
            nFlags |= 0x4000;
            nState = nFlags & 0x1FFF;
            do { } while (0);
            g_GameState.worldMapState = nFlags;
            g_WorldMapPlayerAngle = nAngle;
            switch (nState) {
            case 1:
                pPlayer->state = 0xC;
                g_WorldMapMode = nCommand;
                pPlayer->pCameraPathHeights = WorldMapGetTilePlaneHeight(pPlayer->x, pPlayer->z) + 0x18000;
                *(s16 *)0x1F8000A0 = -(pPlayer->unk70 >> 0xC);
                *(u16 *)0x1F8000A4 = g_WorldMapViewRotationZ[0];
                *(u16 *)0x1F8000A2 = pPlayer->angle;
                *(s16 *)0x1F8000A8 = pPlayer->x >> 0xC;
                *(s16 *)0x1F8000AA = pPlayer->y >> 0xC;
                *(s16 *)0x1F8000AC = pPlayer->z >> 0xC;
                WorldMapInitSpriteGroupSprites(2, (void *)0x1F8000A8, (void *)0x1F8000A0);
                g_WorldMapZoneEntryCount = 0;
                break;
            case 2:
                pPlayer->state = 0xC;
                g_WorldMapMode = 5;
                pPlayer->pCameraPathHeights = WorldMapGetTilePlaneHeight(pPlayer->x, pPlayer->z) + 0x18000;
                *(s16 *)0x1F8000A0 = -(pPlayer->unk70 >> 0xC);
                *(u16 *)0x1F8000A4 = g_WorldMapViewRotationZ[0];
                *(u16 *)0x1F8000A2 = pPlayer->angle;
                *(s16 *)0x1F8000A8 = pPlayer->x >> 0xC;
                *(s16 *)0x1F8000AA = pPlayer->y >> 0xC;
                *(s16 *)0x1F8000AC = pPlayer->z >> 0xC;
                WorldMapInitSpriteGroupSprites(2, (void *)0x1F8000A8, (void *)0x1F8000A0);
                g_WorldMapZoneEntryCount = 0;
                break;
            case 3:
                SoundSetAudioManagerVolumeWithFade(g_SoundAudioManager, 0, 0xF0);
                *(s16 *)0x1F8000A0 = pPlayer->x >> 0xC;
                *(u16 *)0x1F8000A2 = pPlayer->y >> 0xC;
                *(u16 *)0x1F8000A4 = pPlayer->z >> 0xC;
                nTmp = 0x3D;
                if (WorldMapGetTileHalfIndex(&pPlayer->x) == nState) {
                    nTmp = 0x3E;
                }
                WorldMapInitSpriteGroupSprites(nTmp, (void *)0x1F8000A0, NULL);
                WorldMapStartSlot(9, 9);
                WorldMapStartSlot(0xA, 9);
                WorldMapStartSlot(0xB, 9);
                nRet = 2;
                pPlayer->state = 8;
                *(s16 *)&pPlayer->unk0[2] = 0x3C;
                g_WorldMapMode = 7;
                g_WorldMapZoneEntryCount = 0;
                break;
            }
            g_GameState.gearRide[0] = 1;
            if (g_GameState.partyMembers[1] != 0xFF) {
                g_GameState.gearRide[1] = 1;
            }
            if (g_GameState.partyMembers[2] != 0xFF) {
                g_GameState.gearRide[2] = 1;
            }
            WorldMapInitRandomTimers();
            g_WorldMapAreaRect = (void *)-1;
            g_WorldMapAreaId = -1;
            g_WorldMapMode4AreaId = -1;
        }
    }
    switch (pPlayer->state) {
    case 0:
    case 1:
        pPlayer->y = WorldMapGetTilePlaneHeight(pPlayer->x, pPlayer->z) - 0x1000;
        WorldMapQueueZoneEntry(idx, &pPlayer->x, 0x40, 0x400);
        break;
    case 2:
        nTmp3 = func_80090FB4(pPlayer);
        if (nTmp3 != 1) {
            if (nTmp3 == 4) {
                if ((WorldMapGetTileKindValue(2, WorldMapGetTileHalfIndex(&pPlayer->x)) << 0x10) != 0) {
                    nStep3 = WorldMapFindStepDirection(&pPlayer->x, (s32 *)&pPlayer->dirX, 0x68000);
                    if (nStep3 != -1) {
                        pPlayer->state = 0x10;
                        pPlayer->targetAngle = nStep3;
                        pPlayer->pCameraPathHeights = WorldMapGetTilePlaneHeight(pPlayer->x, pPlayer->z);
                        WorldMapStartSlot(0xB, 0xA);
                        SoundSetAudioManagerVolumeWithFade(g_SoundAudioManager, 0, 0xF0);
                        pPlayer->pathIndex = 1;
                        WorldMapDeactivateSpriteGroup(0x3C);
                        WorldMapDeactivateSpriteGroup(0x3F);
                        g_WorldMapAreaRect = (void *)-1;
                        g_WorldMapAreaId = -1;
                        g_WorldMapMode4AreaId = -1;
                        g_WorldMapZoneId = 0;
                        g_WorldMapZoneProximity = 0;
                        goto clearSpriteFlag;
                    }
                }
            } else {
                nTmp3 = func_80095CD4(&pPlayer->x, &pPlayer->dirX, pScratch + 0x24, pPlayer->unk60, g_WorldMapMode);
                if (nTmp3 == 0) {
                    pPlayer->unk60 = 0;
                    pPlayer->dirZ = 0;
                    pPlayer->dirX = 0;
                }
                if (nTmp3 == 1) {
                    WorldMapFindZoneAtPosition(pScratch + 0x24, 0x40, 0x20, &g_WorldMapZoneProximity, &g_WorldMapZoneId);
                    if (g_WorldMapZoneProximity != 2) {
                        pPlayer->x = pScratch[0x24];
                        pPlayer->y = pScratch[0x25];
                        pPlayer->z = pScratch[0x26];
                        pPlayer->w = pScratch[0x27];
                    } else {
                        pPlayer->unk60 = 0;
                    }
                }
                *(Quad *)g_WorldMapScrollTargetX = *(Quad *)&pPlayer->x;
                g_WorldMapPlayerAngle = pPlayer->angle;
                WorldMapSelectAreaAtPosition(&pPlayer->x, 2);
                WorldMapSelectAreaRectByState();
                *(s16 *)0x1F8000A0 = -(pPlayer->unk70 >> 0xC);
                *(u16 *)0x1F8000A4 = g_WorldMapViewRotationZ[0];
                *(u16 *)0x1F8000A2 = pPlayer->angle;
                RotMatrixYXZ((SVECTOR *)0x1F8000A0, &g_WorldMapGroups->entry[0].matrix);
                RotMatrixYXZ((SVECTOR *)0x1F8000A0, &g_WorldMapGroups->entry[1].matrix);
                nStep3 = WorldMapGetTilePlaneHeight(pPlayer->x, pPlayer->z) - pPlayer->y;
                if (nStep3 < 0) {
                    nStep3 = -nStep3;
                }
                if ((nStep3 <= 0x5FFFF) && (pPlayer->unk60 != 0)) {
                    *(s16 *)0x1F8000A8 = pPlayer->x >> 0xC;
                    *(s16 *)0x1F8000AA = pPlayer->y >> 0xC;
                    *(s16 *)0x1F8000AC = pPlayer->z >> 0xC;
                    nTmp3 = WorldMapGetTileHalfIndex(&pPlayer->x);
                    if (nTmp3 == 2) {
                        WorldMapInitSpriteGroupSprites(0x3F, (void *)0x1F8000A8, (void *)0x1F8000A0);
                        nStep3 = 0x3C;
                    } else if (nTmp3 == 3) {
                        WorldMapInitSpriteGroupSprites(0x3C, (void *)0x1F8000A8, (void *)0x1F8000A0);
                        nStep3 = 0x3F;
                    } else {
                        goto deactivateGroups;
                    }
                } else {
                deactivateGroups:
                    WorldMapDeactivateSpriteGroup(0x3C);
                    nStep3 = 0x3F;
                }
                WorldMapDeactivateSpriteGroup(nStep3);
                pPlayer->dirZ = 0;
                pPlayer->dirY = 0;
                pPlayer->dirX = 0;
            clearSpriteFlag:
                g_WorldMapZoneEntryCount = 0;
            }
        } else {
        idleMode:
            g_WorldMapLoopActive = 0;
            g_WorldMapAreaMode = 0;
        }
        break;
    case 3:
        nTmp4 = WorldMapUpdateSlotTurnAndPressEntry(pPlayer);
        switch (nTmp4) {
        case 1:
            if (((s16 *)g_WorldMapAreaRect)[7] != 2) {
                goto idleMode;
            }
        enterState32:
            pPlayer->state = 0x20;
            pPlayer->pCameraPathHeights = (s16 *)0x30000;
            *(s16 *)0x1F8000A8 = pPlayer->x >> 0xC;
            *(s16 *)0x1F8000AA = pPlayer->y >> 0xC;
            *(s16 *)0x1F8000AC = pPlayer->z >> 0xC;
            WorldMapInitSpriteGroupSprites(2, (void *)0x1F8000A8, (void *)0x1F8000A0);
            break;
        case 4:
            nTmp4 = WorldMapFindStepDirection(&pPlayer->x, (s32 *)&pPlayer->dirX, 0x68000);
            if (nTmp4 != -1) {
                pPlayer->state = 0x14;
                pPlayer->targetAngle = nTmp4;
                pPlayer->pCameraPathHeights = WorldMapGetTilePlaneHeight(pPlayer->x, pPlayer->z);
                *(s16 *)0x1F8000A0 = -(pPlayer->unk70 >> 0xC);
                *(u16 *)0x1F8000A4 = g_WorldMapViewRotationZ[0];
                *(u16 *)0x1F8000A2 = pPlayer->angle;
                *(s16 *)0x1F8000A8 = pPlayer->x >> 0xC;
                *(s16 *)0x1F8000AA = pPlayer->y >> 0xC;
                *(s16 *)0x1F8000AC = pPlayer->z >> 0xC;
                WorldMapInitSpriteGroupSprites(2, (void *)0x1F8000A8, (void *)0x1F8000A0);
                WorldMapDeactivateSpriteGroup(1);
                g_WorldMapAreaRect = (void *)-1;
                g_WorldMapAreaId = -1;
                g_WorldMapMode4AreaId = -1;
            }
            break;
        default:
            nStep4 = pPlayer->angle - g_GameState.scriptAngle;
            nTmp4 = nStep4;
            if (nStep4 < 0) {
                nTmp4 = -nTmp4;
            }
            if (nTmp4 >= 0x801) {
                if (nStep4 < 0) {
                    nStep4 += 0x1000;
                } else {
                    nStep4 -= 0x1000;
                }
            }
            nTmp4 = nStep4;
            if (nStep4 < 0) {
                nTmp4 = -nTmp4;
            }
            if (nTmp4 >= 0x81) {
                if (nStep4 < 0) {
                    nTmp4 = g_GameState.scriptAngle - 0x80;
                } else {
                    nTmp4 = g_GameState.scriptAngle + 0x80;
                }
                pPlayer->angle = nTmp4;
            }
            pPlayer->angle &= 0xFFF;
            nStep4 = func_80095414(&pPlayer->x, (s32 *)&pPlayer->dirX, pScratch + 0x24, pPlayer->moveSpeed << 0xC, g_WorldMapMode);
            if (nStep4 == 0) {
                pPlayer->dirX = pScratch[0x24];
                pPlayer->dirY = pScratch[0x25];
                pPlayer->dirZ = pScratch[0x26];
                pPlayer->unk44 = pScratch[0x27];
                nStep4 = func_80095414(&pPlayer->x, (s32 *)&pPlayer->dirX, pScratch + 0x24, pPlayer->moveSpeed << 0xC, g_WorldMapMode);
                if (nStep4 == 0) {
                    pPlayer->dirZ = 0;
                    pPlayer->dirX = 0;
                }
            }
            if (nStep4 == 1) {
                pScratch[0x25] = WorldMapGetTilePlaneHeight(pScratch[0x24], pScratch[0x26]) + 0x18000;
                WorldMapFindZoneAtPosition(pScratch + 0x24, 0x40, 0x20, &g_WorldMapZoneProximity, &g_WorldMapZoneId);
                if (g_WorldMapZoneProximity != 2) {
                    pPlayer->x = pScratch[0x24];
                    pPlayer->y = pScratch[0x25];
                    pPlayer->z = pScratch[0x26];
                    pPlayer->w = pScratch[0x27];
                } else {
                    pPlayer->unk60 = 0;
                }
            }
            *(Quad *)g_WorldMapScrollTargetX = *(Quad *)&pPlayer->x;
            g_WorldMapPlayerAngle = pPlayer->angle;
            WorldMapSelectAreaAtPosition(&pPlayer->x, 2);
            *(s16 *)0x1F8000A0 = -(pPlayer->unk70 >> 0xC);
            *(u16 *)0x1F8000A4 = g_WorldMapViewRotationZ[0];
            *(u16 *)0x1F8000A2 = pPlayer->angle;
            RotMatrixYXZ((SVECTOR *)0x1F8000A0, &g_WorldMapGroups->entry[0].matrix);
            RotMatrixYXZ((SVECTOR *)0x1F8000A0, &g_WorldMapGroups->entry[1].matrix);
            if ((pPlayer->dirX | pPlayer->dirZ) != 0) {
                *(s16 *)0x1F8000A8 = pPlayer->x >> 0xC;
                *(s16 *)0x1F8000AA = pPlayer->y >> 0xC;
                *(s16 *)0x1F8000AC = pPlayer->z >> 0xC;
                WorldMapInitSpriteGroupSprites(1, (void *)0x1F8000A8, (void *)0x1F8000A0);
            } else {
                WorldMapDeactivateSpriteGroup(1);
            }
            pPlayer->dirZ = 0;
            pPlayer->dirY = 0;
            pPlayer->dirX = 0;
            if (WorldMapGetTileHalfIndex(&pPlayer->x) != 3) {
                WorldMapDeactivateSpriteGroup(1);
                WorldMapInitSpriteGroupSprites(3, (void *)0x1F8000A8, (void *)0x1F8000A0);
                pPlayer->state = 4;
                pPlayer->stateTimer = 0x28;
            }
            break;
        }
        break;
    case 4:
        if (WorldMapUpdateSlotTurnAndPressEntry(pPlayer) == 1) {
            if (((s16 *)g_WorldMapAreaRect)[7] == 2) {
                goto enterState32;
            }
            goto idleMode;
        }
        nStep5 = pPlayer->angle - g_GameState.scriptAngle;
        nTmp5 = nStep5;
        if (nStep5 < 0) {
            nTmp5 = -nTmp5;
        }
        if (nTmp5 >= 0x801) {
            if (nStep5 < 0) {
                nStep5 += 0x1000;
            } else {
                nStep5 -= 0x1000;
            }
        }
        nTmp5 = nStep5;
        if (nStep5 < 0) {
            nTmp5 = -nTmp5;
        }
        if (nTmp5 >= 0x81) {
            if (nStep5 < 0) {
                nTmp5 = g_GameState.scriptAngle - 0x80;
            } else {
                nTmp5 = g_GameState.scriptAngle + 0x80;
            }
            pPlayer->angle = nTmp5;
        }
        pPlayer->angle &= 0xFFF;
        nStep5 = func_80095414(&pPlayer->x, (s32 *)&pPlayer->dirX, pScratch + 0x24, pPlayer->moveSpeed << 0xC, g_WorldMapMode);
        if (nStep5 == 0) {
            pPlayer->dirX = pScratch[0x24];
            pPlayer->dirY = pScratch[0x25];
            pPlayer->dirZ = pScratch[0x26];
            pPlayer->unk44 = pScratch[0x27];
            nStep5 = func_80095414(&pPlayer->x, (s32 *)&pPlayer->dirX, pScratch + 0x24, pPlayer->moveSpeed << 0xC, g_WorldMapMode);
            if (nStep5 == 0) {
                pPlayer->dirZ = 0;
                pPlayer->dirX = 0;
            }
        }
        if (nStep5 == 1) {
            pScratch[0x25] = func_80093A5C(pScratch[0x24], pScratch[0x26]) + 0x18000;
            WorldMapFindZoneAtPosition(pScratch + 0x24, 0x40, 0x20, &g_WorldMapZoneProximity, &g_WorldMapZoneId);
            if (g_WorldMapZoneProximity != 2) {
                pPlayer->x = pScratch[0x24];
                pPlayer->y = pScratch[0x25];
                pPlayer->z = pScratch[0x26];
                pPlayer->w = pScratch[0x27];
                if ((pPlayer->dirX | pPlayer->dirZ) != 0) {
                    WorldMapUpdateRandomTimers();
                }
            } else {
                pPlayer->y = func_80093A5C(pPlayer->x, pPlayer->z) + 0x18000;
                pPlayer->unk60 = 0;
            }
        } else {
            pPlayer->y = func_80093A5C(pPlayer->x, pPlayer->z) + 0x18000;
        }
        *(Quad *)g_WorldMapScrollTargetX = *(Quad *)&pPlayer->x;
        g_WorldMapPlayerAngle = pPlayer->angle;
        WorldMapSelectAreaAtPosition(&pPlayer->x, 2);
        WorldMapSelectAreaRectByState();
        *(s16 *)0x1F8000A0 = -(pPlayer->unk70 >> 0xC);
        *(u16 *)0x1F8000A4 = g_WorldMapViewRotationZ[0];
        *(u16 *)0x1F8000A2 = pPlayer->angle;
        RotMatrixYXZ((SVECTOR *)0x1F8000A0, &g_WorldMapGroups->entry[0].matrix);
        RotMatrixYXZ((SVECTOR *)0x1F8000A0, &g_WorldMapGroups->entry[1].matrix);
        nTmp5 = pPlayer->stateTimer - 1;
        pPlayer->stateTimer = nTmp5;
        if ((nTmp5 << 0x10) > 0) {
            *(s16 *)0x1F8000A8 = pPlayer->x >> 0xC;
            *(s16 *)0x1F8000AA = pPlayer->y >> 0xC;
            *(s16 *)0x1F8000AC = pPlayer->z >> 0xC;
            WorldMapInitSpriteGroupSprites(3, (void *)0x1F8000A8, (void *)0x1F8000A0);
        } else {
            pPlayer->stateTimer = 0;
            WorldMapDeactivateSpriteGroup(3);
        }
        if ((pPlayer->dirX | pPlayer->dirZ) != 0) {
            *(s16 *)0x1F8000A8 = pPlayer->x >> 0xC;
            *(s16 *)0x1F8000AA = pPlayer->y >> 0xC;
            *(s16 *)0x1F8000AC = pPlayer->z >> 0xC;
            WorldMapInitSpriteGroupSprites(4, (void *)0x1F8000A8, (void *)0x1F8000A0);
        } else {
            WorldMapDeactivateSpriteGroup(4);
            pPlayer->stateTimer = 0;
        }
        pPlayer->dirZ = 0;
        pPlayer->dirY = 0;
        pPlayer->dirX = 0;
        if (WorldMapGetTileHalfIndex(pScratch + 0x24) == 3) {
            WorldMapDeactivateSpriteGroup(3);
            WorldMapDeactivateSpriteGroup(4);
            pPlayer->state = 3;
        }
        g_WorldMapZoneEntryCount = 0;
        break;
    case 8:
        nTmp6 = pPlayer->y - 0x8000;
        pPlayer->y = nTmp6;
        if (nTmp6 <= 0xFFE20000) {
            pPlayer->y = -0x1E0000;
            if (pPlayer->command == 0xB) {
                pPlayer->unk64 = 0;
                pPlayer->state = 2;
                pPlayer->command = 0;
                WorldMapPlayBgmFromBuffer(g_WorldMapMode7SoundBankBuffer, g_WorldMapMode7SoundBankFileIndex);
            }
        }
    storeScroll:
        *(Quad *)g_WorldMapScrollTargetX = *(Quad *)&pPlayer->x;
        g_WorldMapPlayerAngle = pPlayer->angle;
        break;
    case 0xC:
        pHeight7 = pPlayer->pCameraPathHeights;
        nTmp7 = pPlayer->y + 0x800;
        pPlayer->y = nTmp7;
        if (nTmp7 >= (s32)pHeight7) {
            pPlayer->y = (s32)pHeight7;
            pPlayer->state = 3;
            g_WorldMapGroups->entry[3].hidden = 1;
            g_WorldMapGroups->entry[2].hidden = 1;
            g_WorldMapGroups->entry[1].hidden = 1;
        }
        goto storeScroll;
    case 0x10:
        pHeight8 = pPlayer->pCameraPathHeights;
        nTmp8 = pPlayer->y + 0x8000;
        pPlayer->y = nTmp8;
        if (nTmp8 >= (s32)pHeight8) {
            pPlayer->y = (s32)pHeight8;
            pPlayer->state = 1;
            WorldMapPlayBgmFromBuffer(g_WorldMapSoundBankBuffer, g_WorldMapSoundBankFileIndex);
            WorldMapStartSlot(8, 0xA);
            WorldMapStartSlot(9, 0xA);
            WorldMapStartSlot(0xA, 0xA);
            WorldMapStartSlot(4, 3);
            WorldMapStartSlot(1, 3);
            g_GameState.gearRide[0] = 1;
            if (g_GameState.partyMembers[1] != 0xFF) {
                WorldMapStartSlot(5, 3);
                WorldMapStartSlot(2, 3);
                g_GameState.gearRide[1] = 1;
            }
            if (g_GameState.partyMembers[2] != 0xFF) {
                WorldMapStartSlot(6, 3);
                WorldMapStartSlot(3, 3);
                g_GameState.gearRide[2] = 1;
            }
            pPlayer->dirZ = 0;
            pPlayer->dirY = 0;
            pPlayer->dirX = 0;
            pPlayer->unk74 = 0;
            g_GameState.worldMapState &= 0x3FFF;
            WorldMapDeactivateSpriteGroup(0);
            WorldMapDeactivateSpriteGroup(1);
        initRandomTimers:
            WorldMapInitRandomTimers();
        } else if ((nTmp8 > 0xFFE00000) && (pPlayer->pathIndex != 0)) {
            pPlayer->pathIndex = 0;
            *(s16 *)0x1F8000A0 = pPlayer->x >> 0xC;
            *(u16 *)0x1F8000A2 = (s32)pPlayer->pCameraPathHeights >> 0xC;
            *(u16 *)0x1F8000A4 = pPlayer->z >> 0xC;
            nTmp8 = 0x3D;
            if (WorldMapGetTileHalfIndex(&pPlayer->x) == 3) {
                nTmp8 = 0x3E;
            }
            WorldMapInitSpriteGroupSprites(nTmp8, (void *)0x1F8000A0, NULL);
        }
    storeScrollY:
        g_WorldMapScrollTargetY = pPlayer->y;
        break;
    case 0x14:
        pHeight9 = pPlayer->pCameraPathHeights;
        nTmp9 = pPlayer->y - 0x800;
        pPlayer->y = nTmp9;
        if ((s32)pHeight9 >= nTmp9) {
            pPlayer->y = (s32)pHeight9;
            pPlayer->state = 1;
            WorldMapStartSlot(8, 0xA);
            WorldMapStartSlot(1, 3);
            WorldMapStartSlot(4, 3);
            g_GameState.gearRide[0] = 1;
            if (g_GameState.partyMembers[1] != 0xFF) {
                WorldMapStartSlot(2, 3);
                WorldMapStartSlot(5, 3);
                g_GameState.gearRide[1] = 1;
            }
            if (g_GameState.partyMembers[2] != 0xFF) {
                WorldMapStartSlot(3, 3);
                WorldMapStartSlot(6, 3);
                g_GameState.gearRide[2] = 1;
            }
            pPlayer->dirZ = 0;
            pPlayer->dirY = 0;
            pPlayer->dirX = 0;
            pPlayer->unk74 = 0;
            g_GameState.worldMapState &= 0x3FFF;
            g_WorldMapGroups->entry[3].hidden = 0;
            g_WorldMapGroups->entry[2].hidden = 0;
            g_WorldMapGroups->entry[1].hidden = 0;
            goto initRandomTimers;
        }
        goto storeScrollY;
    case 0x20:
        pHeight10 = pPlayer->pCameraPathHeights;
        nTmp10 = pPlayer->y + 0x2000;
        pPlayer->y = nTmp10;
        if (nTmp10 >= (s32)pHeight10) {
            pPlayer->y = (s32)pHeight10;
            WorldMapDeactivateSpriteGroup(2);
            g_WorldMapGroups->entry[3].hidden = 1;
            g_WorldMapGroups->entry[2].hidden = 1;
            g_WorldMapGroups->entry[1].hidden = 1;
            g_WorldMapGroups->entry[0].hidden = 1;
            pPlayer->state++;
            pScratch[0] = 0x04B40000;
            pScratch[2] = 0x01C00000;
            pScratch[1] = (s32)pPlayer->pCameraPathHeights;
            WorldMapBuildDirectionFromPositions(&pPlayer->x, pScratch, &pPlayer->dirX, &pPlayer->angle);
            pPlayer->unk50 = pScratch[0] >> 0xC;
            pPlayer->unk54 = pScratch[2] >> 0xC;
        }
        goto storeScroll;
    case 0x21:
        if (WorldMapMoveActorTowardTarget(pPlayer) == 3) {
            pPlayer->state++;
        }
        pPlayer->y = (s32)pPlayer->pCameraPathHeights;
        goto storeScroll;
    case 0x22:
        pPlayer->state = 0x40;
        goto idleMode;
    case 0x24:
        pPlayer->y = 0x30000;
        pPlayer->state++;
        pScratch[0] = 0x04937000;
        pScratch[2] = 0x021E2000;
        pScratch[1] = 0x30000;
        WorldMapBuildDirectionFromPositions(&pPlayer->x, pScratch, &pPlayer->dirX, &pPlayer->angle);
        pPlayer->unk50 = pScratch[0] >> 0xC;
        pPlayer->unk54 = pScratch[2] >> 0xC;
        *(Quad *)g_WorldMapScrollTargetX = *(Quad *)&pPlayer->x;
        g_WorldMapGroups->entry[3].hidden = 1;
        g_WorldMapGroups->entry[2].hidden = 1;
        g_WorldMapGroups->entry[1].hidden = 1;
        g_WorldMapGroups->entry[0].hidden = 1;
        *(s16 *)0x1F8000A0 = -(pPlayer->unk70 >> 0xC);
        g_WorldMapPlayerAngle = pPlayer->angle;
        *(u16 *)0x1F8000A4 = g_WorldMapViewRotationZ[0];
        *(u16 *)0x1F8000A2 = pPlayer->angle;
        RotMatrixYXZ((SVECTOR *)0x1F8000A0, &g_WorldMapGroups->entry[0].matrix);
        RotMatrixYXZ((SVECTOR *)0x1F8000A0, &g_WorldMapGroups->entry[1].matrix);
        break;
    case 0x25:
        if (WorldMapMoveActorTowardTarget(pPlayer) == 3) {
            pPlayer->y = 0x30000;
            pPlayer->state++;
            pPlayer->pCameraPathHeights = WorldMapGetTilePlaneHeight(pPlayer->x, pPlayer->z) + 0x18000;
            *(s16 *)0x1F8000A8 = pPlayer->x >> 0xC;
            *(s16 *)0x1F8000AA = (s32)pPlayer->pCameraPathHeights >> 0xC;
            *(s16 *)0x1F8000AC = pPlayer->z >> 0xC;
            WorldMapInitSpriteGroupSprites(2, (void *)0x1F8000A8, (void *)0x1F8000A0);
            g_WorldMapGroups->entry[0].hidden = 0;
        }
        pPlayer->y = 0x30000;
        goto storeScroll;
    case 0x26:
        pHeight15 = pPlayer->pCameraPathHeights;
        nTmp15 = pPlayer->y - 0x2000;
        pPlayer->y = nTmp15;
        if ((s32)pHeight15 >= nTmp15) {
            pPlayer->y = (s32)pHeight15;
            WorldMapDeactivateSpriteGroup(2);
            pPlayer->state = 3;
        }
        goto storeScroll;
    case 0x28:
        pPlayer->state++;
        pPlayer->y = WorldMapGetTilePlaneHeight(pPlayer->x, pPlayer->z) + 0x18000;
        pScratch[0] = D_8009B1AC[pPlayer->pathIndex * 4] << 0xC;
        pScratch[2] = D_8009B1B0[pPlayer->pathIndex * 4] << 0xC;
        WorldMapBuildDirectionFromPositions(&pPlayer->x, pScratch, &pPlayer->dirX, &pPlayer->angle);
        pPlayer->unk50 = pScratch[0] >> 0xC;
        pPlayer->targetAngle = pPlayer->angle;
        nStep16 = pPlayer->pathIndex + 1;
        pPlayer->pathIndex = nStep16;
        pPlayer->unk54 = pScratch[2] >> 0xC;
        if (nStep16 == 2) {
            WorldMapStartSlot(9, 0xF);
        }
        nStep16 = pPlayer->pathIndex;
        if (nStep16 == 4) {
            pPlayer->stateTimer = 0x40;
            pPlayer->state++;
            WorldMapStartSlot(0, 0xD);
            g_WorldMapTpageAbr = 2;
            g_WorldMapDrawMode = nStep16;
        }
        // fallthrough
    case 0x29:
        if (WorldMapMoveActorTowardTarget(pPlayer) == 3) {
            pPlayer->state--;
        }
    turnToTarget:
        nStep17 = pPlayer->targetAngle - g_GameState.scriptAngle;
        nTmp17 = nStep17;
        if (nStep17 < 0) {
            nTmp17 = -nTmp17;
        }
        if (nTmp17 >= 0x801) {
            if (nStep17 < 0) {
                nStep17 += 0x1000;
            } else {
                nStep17 -= 0x1000;
            }
        }
        nTmp17 = nStep17;
        if (nStep17 < 0) {
            nTmp17 = -nTmp17;
        }
        if (nTmp17 >= 0x11) {
            if (nStep17 < 0) {
                nTmp17 = g_GameState.scriptAngle - 0x10;
            } else {
                nTmp17 = g_GameState.scriptAngle + 0x10;
            }
            pPlayer->angle = nTmp17;
        }
        pPlayer->angle &= 0xFFF;
        *(s16 *)0x1F8000A0 = -(pPlayer->unk70 >> 0xC);
        *(u16 *)0x1F8000A2 = pPlayer->angle;
        *(u16 *)0x1F8000A4 = g_WorldMapViewRotationZ[0];
        *(s16 *)0x1F8000A8 = pPlayer->x >> 0xC;
        *(s16 *)0x1F8000AA = pPlayer->y >> 0xC;
        *(s16 *)0x1F8000AC = pPlayer->z >> 0xC;
        do { } while (0);
        WorldMapInitSpriteGroupSprites(1, (void *)0x1F8000A8, (void *)0x1F8000A0);
        *(s16 *)0x1F8000A0 = -(pPlayer->unk70 >> 0xC);
        *(u16 *)0x1F8000A4 = g_WorldMapViewRotationZ[0];
        *(u16 *)0x1F8000A2 = pPlayer->angle;
        RotMatrixYXZ((SVECTOR *)0x1F8000A0, &g_WorldMapGroups->entry[0].matrix);
        RotMatrixYXZ((SVECTOR *)0x1F8000A0, &g_WorldMapGroups->entry[1].matrix);
        goto storeScroll;
    case 0x2A:
        nTmp18 = pPlayer->stateTimer - 1;
        pPlayer->stateTimer = nTmp18;
        if (nTmp18 & 0x8000) {
            g_NextMapId = 0x50;
            g_NextMapFlags = 1;
            g_WorldMapLoopActive = 0;
            g_WorldMapAreaMode = 0;
            g_WorldMapExitFlag = 1;
            g_NextMapRotationY = g_WorldMapViewRotationY[0];
        }
        goto turnToTarget;
    case 0x30:
        pPlayer->state++;
        pPlayer->y = func_80093A5C(pPlayer->x, pPlayer->z) + 0x18000;
        pScratch[0] = D_8009B1D4[pPlayer->pathIndex * 4] << 0xC;
        pScratch[2] = D_8009B1D8[pPlayer->pathIndex * 4] << 0xC;
        WorldMapBuildDirectionFromPositions(&pPlayer->x, pScratch, &pPlayer->dirX, &pPlayer->angle);
        pPlayer->unk50 = pScratch[0] >> 0xC;
        pPlayer->targetAngle = pPlayer->angle;
        nStep19 = pPlayer->pathIndex + 1;
        pPlayer->pathIndex = nStep19;
        pPlayer->unk54 = pScratch[2] >> 0xC;
        if (nStep19 == 2) {
            WorldMapStartSlot(9, 0x10);
        }
        if (pPlayer->pathIndex == 7) {
            pPlayer->stateTimer = 0x40;
            pPlayer->state++;
            WorldMapStartSlot(0, 0xD);
            g_WorldMapTpageAbr = 2;
            g_WorldMapDrawMode = 4;
        }
        // fallthrough
    case 0x31:
    case31Tail:
        if (WorldMapMoveActorTowardTarget(pPlayer) == 3) {
            pPlayer->state--;
        }
        nStep20 = pPlayer->targetAngle - g_GameState.scriptAngle;
        nTmp20 = nStep20;
        if (nStep20 < 0) {
            nTmp20 = -nTmp20;
        }
        if (nTmp20 >= 0x801) {
            if (nStep20 < 0) {
                nStep20 += 0x1000;
            } else {
                nStep20 -= 0x1000;
            }
        }
        nTmp20 = nStep20;
        if (nStep20 < 0) {
            nTmp20 = -nTmp20;
        }
        if (nTmp20 >= 0x11) {
            if (nStep20 < 0) {
                nTmp20 = g_GameState.scriptAngle - 0x10;
            } else {
                nTmp20 = g_GameState.scriptAngle + 0x10;
            }
            pPlayer->angle = nTmp20;
        }
        pPlayer->angle &= 0xFFF;
        pPlayer->y = func_80093A5C(pPlayer->x, pPlayer->z) + 0x18000;
        *(s16 *)0x1F8000A0 = -(pPlayer->unk70 >> 0xC);
        *(u16 *)0x1F8000A4 = g_WorldMapViewRotationZ[0];
        *(u16 *)0x1F8000A2 = pPlayer->angle;
        *(s16 *)0x1F8000A8 = pPlayer->x >> 0xC;
        *(s16 *)0x1F8000AA = pPlayer->y >> 0xC;
        *(s16 *)0x1F8000AC = pPlayer->z >> 0xC;
        WorldMapInitSpriteGroupSprites(4, (void *)0x1F8000A8, (void *)0x1F8000A0);
        *(s16 *)0x1F8000A0 = -(pPlayer->unk70 >> 0xC);
        *(u16 *)0x1F8000A4 = g_WorldMapViewRotationZ[0];
        *(u16 *)0x1F8000A2 = pPlayer->angle;
        RotMatrixYXZ((SVECTOR *)0x1F8000A0, &g_WorldMapGroups->entry[0].matrix);
        RotMatrixYXZ((SVECTOR *)0x1F8000A0, &g_WorldMapGroups->entry[1].matrix);
        goto storeScroll;
    case 0x32:
        nTmp21 = pPlayer->stateTimer - 1;
        pPlayer->stateTimer = nTmp21;
        if (nTmp21 & 0x8000) {
            g_NextMapId = 0x120;
            g_NextMapFlags = 6;
            g_WorldMapLoopActive = 0;
            g_WorldMapAreaMode = 0;
            g_WorldMapExitFlag = 1;
            g_NextMapRotationY = g_WorldMapViewRotationY[0];
        }
        goto case31Tail;
    case 0x34:
        pPlayer->state++;
        WorldMapStartSlot(0xA, 0x11);
        pPlayer->y = -0x100000;
        pPlayer->angle = 0x200;
        pPlayer->dirX = rcos(0x200);
        pPlayer->dirZ = -rsin(pPlayer->angle);
        pPlayer->stateTimer = 0x5A;
        pPlayer->targetAngle = 0;
        *(s16 *)0x1F8000A0 = -(pPlayer->unk70 >> 0xC);
        *(u16 *)0x1F8000A4 = g_WorldMapViewRotationZ[0];
        *(u16 *)0x1F8000A2 = pPlayer->angle;
        RotMatrixYXZ((SVECTOR *)0x1F8000A0, &g_WorldMapGroups->entry[0].matrix);
        RotMatrixYXZ((SVECTOR *)0x1F8000A0, &g_WorldMapGroups->entry[1].matrix);
        // fallthrough
    case 0x35:
        nTmp23 = pPlayer->stateTimer - 1;
        pPlayer->stateTimer = nTmp23;
        if (nTmp23 & 0x8000) {
            pPlayer->stateTimer = 0xB4;
            pPlayer->state++;
            WorldMapStartSlot(9, 0x11);
        }
    moveAndRise:
        pPlayer->x += pPlayer->dirX * 0xC;
        pPlayer->z += pPlayer->dirZ * 0xC;
        WorldMapWrapPosition(&pPlayer->x);
        nTmp23 = pPlayer->y + 0x1000;
        pPlayer->y = nTmp23;
        if (nTmp23 >= -1 && nTmp23 <= 0x1FFFD) {
            *(s16 *)0x1F8000A0 = -(pPlayer->unk70 >> 0xC);
            *(u16 *)0x1F8000A4 = g_WorldMapViewRotationZ[0];
            *(u16 *)0x1F8000A2 = pPlayer->angle;
            *(s16 *)0x1F8000A8 = pPlayer->x >> 0xC;
            *(s16 *)0x1F8000AA = pPlayer->y >> 0xC;
            *(s16 *)0x1F8000AC = pPlayer->z >> 0xC;
            WorldMapInitSpriteGroupSprites(0x3F, (void *)0x1F8000A8, (void *)0x1F8000A0);
        } else {
            WorldMapDeactivateSpriteGroup(0x3F);
        }
        goto storeScroll;
    case 0x36:
        nTmp24 = pPlayer->stateTimer - 1;
        pPlayer->stateTimer = nTmp24;
        if (nTmp24 & 0x8000) {
            pPlayer->stateTimer = 0x78;
            pPlayer->state++;
            SoundPlaySoundEffectOnFreePair((((u16 *)g_MenuSedsFile)[0xA] << 0x10) | 0x38);
        }
        goto moveAndRise;
    case 0x37:
        nTmp25 = pPlayer->stateTimer - 1;
        pPlayer->stateTimer = nTmp25;
        if (nTmp25 & 0x8000) {
            pPlayer->stateTimer = 0x5A;
            pPlayer->state++;
            WorldMapDeactivateSpriteGroup(0x2B);
        }
        pPlayer->x += pPlayer->dirX * 8;
        pPlayer->z += pPlayer->dirZ * 8;
        WorldMapWrapPosition(&pPlayer->x);
        pPlayer->y += 0x1000;
        if (pPlayer->state == 0x38) {
            WorldMapDeactivateSpriteGroup(0x2B);
        } else {
            *(s16 *)0x1F8000A0 = -(pPlayer->unk70 >> 0xC);
            *(u16 *)0x1F8000A4 = g_WorldMapViewRotationZ[0];
            *(u16 *)0x1F8000A2 = pPlayer->angle;
            *(s16 *)0x1F8000AA = 0;
            *(s16 *)0x1F8000A8 = pPlayer->x >> 0xC;
            *(s16 *)0x1F8000AC = pPlayer->z >> 0xC;
            WorldMapInitSpriteGroupSprites(0x2B, (void *)0x1F8000A8, (void *)0x1F8000A0);
        }
        goto storeScroll;
    case 0x38:
        nTmp26 = pPlayer->stateTimer - 1;
        pPlayer->stateTimer = nTmp26;
        if (nTmp26 & 0x8000) {
            pPlayer->stateTimer = 0x80;
            pPlayer->state++;
            WorldMapStartSlot(0, 0xD);
            g_WorldMapTpageAbr = 2;
            g_WorldMapDrawMode = 4;
        }
    move:
        pPlayer->x += pPlayer->dirX * 8;
        pPlayer->z += pPlayer->dirZ * 8;
        goto storeScroll;
    case 0x39:
        nTmp27 = pPlayer->stateTimer - 1;
        pPlayer->stateTimer = nTmp27;
        if (nTmp27 & 0x8000) {
            g_NextMapId = 0x1F0;
            g_WorldMapLoopActive = 0;
            g_WorldMapAreaMode = 0;
            g_NextMapFlags = 0;
            g_WorldMapExitFlag = 1;
            g_NextMapRotationY = g_WorldMapViewRotationY[0];
        }
        goto move;
    case 0x40:
        break;
    }
    nTmp28 = pPlayer->x >> 0xC;
    g_WorldMapGroups->entry[1].pos[0] = nTmp28;
    g_WorldMapGroups->entry[0].pos[0] = nTmp28;
    nTmp28 = pPlayer->y >> 0xC;
    g_WorldMapGroups->entry[1].pos[1] = nTmp28;
    g_WorldMapGroups->entry[0].pos[1] = nTmp28;
    nTmp28 = pPlayer->z >> 0xC;
    g_WorldMapGroups->entry[1].pos[2] = nTmp28;
    g_WorldMapGroups->entry[0].pos[2] = nTmp28;
    WorldMapSetGameStatePosition(&pPlayer->x);
    g_GameState.scriptAngle = pPlayer->angle;
    nState = pPlayer->state;
    if (nState == 8 || nState == 0x10 || nState == 2) {
        WorldMapAddSlotPosition(2, &pPlayer->x);
    }
    return nRet;
}*/
INCLUDE_ASM("asm/world_map/nonmatchings/main/misc12", func_8008E76C);















s32 WorldMapModeInitActorRotation(s32 idx) {
    WorldMapPlayer *pPlayer;
    s32 nMode;

    WorldMapSetSpriteSetParent(0, 2);
    WorldMapSetSpriteSetParent(0, 3);
    pPlayer = g_WorldMapSlots + idx;
    pPlayer->state = 0;
    *(Quad *)&pPlayer->x = *(Quad *)g_WorldMapGroups->entry[2].pos;
    *(Quad *)&pPlayer->dirX = *(Quad *)g_WorldMapGroups->entry[3].pos;
    nMode = g_WorldMapMode;
    pPlayer->unk50 = 0;
    pPlayer->unk54 = 0x40;
    if (nMode < 8) {
        if (nMode >= 4) {
            pPlayer->state = 3;
            pPlayer->unk5C = 0x80;
            pPlayer->unk58 = 0x80;
        }
    }
    return 1;
}

int WorldMapModeInitSpriteSets2And3(void) {
    WorldMapSetSpriteSetParent(0, 2);
    WorldMapSetSpriteSetParent(0, 3);
    return 1;
}

// the two ramp counters (unk58, unk5C) climb and fall by this much per frame and stop at
// WORLD_MAP_ROT_RAMP_MAX; they are the per-frame steps added to the YXZ group rotation
#define WORLD_MAP_ROT_RAMP_STEP 4
#define WORLD_MAP_ROT_RAMP_MAX 0x80

s32 WorldMapUpdateSlotRotationRamp(s32 idx) {
    WorldMapPlayer *pPlayer;
    WorldMapRot *pRotA;
    WorldMapRot *pRotB;
    u16 *pScratchPos;

    pScratchPos = (u16 *)0x1F800000;
    pPlayer = g_WorldMapSlots + idx;
    pRotA = &g_WorldMapGroups->entry[2];
    pRotB = &g_WorldMapGroups->entry[3];
    if (pPlayer->command == 9) {
        pPlayer->command = 0;
        pPlayer->state = 1;
    } else if (pPlayer->command == 0xA) {
        pPlayer->command = 0;
        pPlayer->state = 2;
    }
    switch (pPlayer->state) {
    case 0:
        pPlayer->unk58 = 0;
        pPlayer->unk5C = 0;
        break;
    case 1:
        pPlayer->unk58 += WORLD_MAP_ROT_RAMP_STEP;
        if (pPlayer->unk58 >= 0x11) {
            pPlayer->unk5C += WORLD_MAP_ROT_RAMP_STEP;
        }
        if (pPlayer->unk58 >= WORLD_MAP_ROT_RAMP_MAX) {
            pPlayer->unk58 = WORLD_MAP_ROT_RAMP_MAX;
        }
        if (pPlayer->unk5C >= WORLD_MAP_ROT_RAMP_MAX) {
            pPlayer->unk5C = WORLD_MAP_ROT_RAMP_MAX;
        }
        if ((pPlayer->unk58 >= WORLD_MAP_ROT_RAMP_MAX) & (pPlayer->unk5C >= WORLD_MAP_ROT_RAMP_MAX)) {
            pPlayer->state = 3;
        }
        break;
    case 2:
        pPlayer->unk58 -= WORLD_MAP_ROT_RAMP_STEP;
        if (pPlayer->unk58 < 0x70) {
            pPlayer->unk5C -= WORLD_MAP_ROT_RAMP_STEP;
        }
        if (pPlayer->unk58 < 0) {
            pPlayer->unk58 = 0;
        }
        if (pPlayer->unk5C < 0) {
            pPlayer->unk5C = 0;
        }
        if ((pPlayer->unk58 == 0) & (pPlayer->unk5C == 0)) {
            pPlayer->state = 0;
        }
        break;
    }
    pPlayer->unk50 += pPlayer->unk58;
    pPlayer->unk54 -= pPlayer->unk5C;
    pScratchPos[0x54] = 0;
    pScratchPos[0x50] = 0;
    pScratchPos[0x51] = pPlayer->unk50;
    pScratchPos[0x55] = pPlayer->unk54;
    pScratchPos[0x52] = pRotA->rotZ;
    pScratchPos[0x56] = pRotB->rotZ;
    RotMatrixZYX((SVECTOR *)&pScratchPos[0x50], &pRotA->matrix);
    RotMatrixZYX((SVECTOR *)&pScratchPos[0x54], &pRotB->matrix);
    return 1;
}
void WorldMapUpdateL2R2PressEdge(void) {
    u16 keys;
    s32 state;

    keys = g_WorldMapPad1Held;
    if ((keys & 1) && (keys & 2)) {
        g_WorldMapL2R2Pressed = 1;
    } else {
        g_WorldMapL2R2Pressed = 0;
    }
    state = g_WorldMapL2R2Pressed;
    g_WorldMapL2R2PressEdge = (state ^ g_WorldMapL2R2PressedLast) & state;
    g_WorldMapL2R2PressedLast = state;
}
