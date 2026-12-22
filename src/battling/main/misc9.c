#include "common.h"
#define BATTLE_SPOKE_COUNT 32 // spokes of the ring BattleDrawViewOriginRing draws
#define BATTLE_SPOKE_ANGLE_STEP 0x10 // angle increment per spoke, 4096-step turn
#define BATTLE_SPOKE_RADIUS 0x3F80 // ring radius, also the offset subtracted from the view origin
#define BATTLE_OT_DEPTH_MAX 0x1C00 // depth limit before the prim is queued
#define BATTLE_ANGLE_QUARTER_TURN 0x400 // a quarter turn in the 4096-step angle space
#define BATTLE_CAMERA_LERP_FRAMES 100 // frames the camera lerp restarts with
#define BATTLE_CAMERA_ROTATE_STEP 0x20 // angle one frame turns the camera while a pad direction is held
#define BATTLE_CLUT_ENTRY_COUNT 0x100 // palette entries the backdrop TIM's CLUT holds
#define BATTLE_SPRITE_PAIR_COUNT 0x40 // quads in the backdrop sprite pool
#define BATTLE_GRID_STATE_MASK 0x3000000 // the two-bit corner-state field of a grid vertex word
#define BATTLE_GRID_SPACING 0x100 // one grid vertex to the next, in position units
// segments each outline function connects
#define BATTLE_HEXAGON_SEGMENT_COUNT 6
#define BATTLE_ARC_SEGMENT_COUNT 3
// the screen modes BattleSetScreenMode handles, by what each one does
#define BATTLE_SCREEN_MODE_TILE_BLACK 3
#define BATTLE_SCREEN_MODE_START_REPLAY 4
#define BATTLE_SCREEN_MODE_INIT_SCENE 6
#define BATTLE_SCREEN_MODE_RESTORE_POSITIONS 8
#define BATTLE_STAGE_LIGHT_ROW_SIZE 17 // bytes of one stage-light row: colour, back colour, far colour, fog, flag
#define BATTLE_LIGHT_ALPHA_FADE_STEP 24 // light alpha the actor's light loses per frame
#define BATTLE_ACTOR_STATE_EFFECT_COLOR 0x20 // actor state: its light takes its target's effect colour
#define BATTLE_CAMERA_DROP_MAX 768 // furthest the camera is pushed below the combatants' midpoint
// the screen area BattleClearScreen blacks out: the width is the horizontal
// resolution mode the battle picked, the height covers both draw buffers
#define BATTLE_SCREEN_WIDTH 320
#define BATTLE_SCREEN_WIDTH_DOUBLED 640
#define BATTLE_SCREEN_CLEAR_HEIGHT 480
#define BATTLE_TIMER_FRAMES_PER_SECOND 30
#define BATTLE_TIMER_FRAMES_PER_MINUTE 1800 // a minute of BATTLE_TIMER_FRAMES_PER_SECOND
#define BATTLE_TIMER_HUNDREDTHS_MAX 99 // the hundredths field of the timer is two digits
#include "psyq/libgpu.h"
#include "psyq/libgte.h"
#include "psyq/inline_c.h"
#include "system/controller.h"
#include "system/memory.h"

extern s32 g_BattleSavedScreenMode;
extern s32 g_BattleCameraAngle;
extern s32* g_BattleGridCells;
extern u8 g_BattleDrawBufferIndex;

typedef struct {
    /* 0x0 */ s32 words[4];
} BattleVectorBlock; // Size: 0x10

extern SVECTOR g_BattlePlaneNormal;
extern VECTOR g_BattleViewOrigin;
extern VECTOR g_BattleViewOriginZ;
extern POLY_FT4* g_BattleDrawPrimPools[2];
extern VECTOR g_BattleCameraPos;
extern VECTOR g_BattleCameraTarget;
extern s32 g_BattleCameraOrbitRadius;
extern s32 g_BattleCameraYOffset;
extern s32 g_BattleViewOriginY;
extern s32 g_BattleMode;
extern s32 g_BattleCameraDebugEnabled;
extern s32 g_BattleFloorOutlineArc;
extern u8 g_BattleCameraLerpFrames;
extern s32 g_BattleCameraAngleStep;

extern s32 g_BattleScreenMode;
extern s32 g_BattleCameraSpinStep;
extern s32 g_BattleTransitionFrames;
extern s16 g_BattleCombatant0DownCount;
extern s16 g_BattleCombatant1DownCount;

extern int rand(void);

extern s32 g_BattleElapsedFrames;
extern char g_StrBattleElapsedTimeFormat[];
extern void BattleDrawTextLeft(char* p);

// The light payload func_80030A30 normalizes into the light vector table: a
// direction and its colour (the same 0x14-byte record as misc13's Misc13Sprite).
typedef struct {
    /* 0x00 */ s32 dirX;
    /* 0x04 */ s32 dirY;
    /* 0x08 */ s32 dirZ;
    /* 0x0C */ s16 r;
    /* 0x0E */ s16 g;
    /* 0x10 */ s16 b;
} Misc9Light; // Size: unknown

// A model node of a light group (src/battling/main/misc13.c's BattleModelNode): the
// state tag, the light payload BattleSetNodeLight gives the lit nodes and the
// local matrix the group copies into the renderer.
typedef struct Misc9Node {
    /* 0x00 */ s32 state;
    /* 0x04 */ Misc9Light* pLight;
    /* 0x08 */ void (*pUpdate)(void);
    /* 0x0C */ MATRIX localMatrix;
} Misc9Node; // Size: unknown (the whole node is 0x9C)

typedef struct {
    /* 0x0000 */ s32 pos[3];
    /* 0x000C */ u8 pad0C[0x15C8];
    /* 0x15D4 */ u8 effectColorR;
    /* 0x15D5 */ u8 effectColorG;
    /* 0x15D6 */ u8 effectColorB;
} BattlerData;

// The per-frame display work an actor group owns (the pointer it carries at
// +0x284): a double-buffered ordering table, one per draw buffer. misc14.c
// declares the whole block; this unit only reaches the two table pointers.
typedef struct {
    /* 0x0 */ s32 unk0;
    /* 0x4 */ u_long* pOt[2];
} Misc9DisplayWork; // Size: 0xC

typedef struct {
    /* 0x000 */ s32 x;
    /* 0x004 */ s32 y;
    /* 0x008 */ s32 z;
    /* 0x00C */ u8 pad0C[0xC8];
    /* 0x0D4 */ u32 stateFlags;
    /* 0x0D8 */ BattlerData* pTarget;
    /* 0x0DC */ u8 padDC[0x1A8];
    /* 0x284 */ Misc9DisplayWork* pDisplayWork;
    /* 0x288 */ u8 pad288[0x690];
    /* 0x918 */ u8 lightAlpha;
} Battler9;

// The 0x28C-byte container BattleCreateLightGroup builds: four nodes, the first
// of them the group's own, the three lit ones the light table follows, then the
// ordering-table pair it was created for.
typedef struct {
    /* 0x000 */ s32 unk000;
    /* 0x004 */ Misc9Node* pCameraNode;
    /* 0x008 */ Misc9Node* pNodes[3];
    /* 0x014 */ u8 pad014[0x270];
    /* 0x284 */ Misc9DisplayWork* pWork;
} Misc9LightGroup; // Size: unknown (0x28C; the display work is at 0x284)

extern u8* g_BattleStageLightRow;

// The two full-screen gradient quads the battle tile is drawn with. misc8's
// BattleSetScreenTileGrey writes their vertices and code byte; this unit writes
// their corner colours (corner 0/1 near, corner 2/3 far).
extern POLY_G4 g_BattleBackdropQuads[2];

extern s32 BattleClearOrderingTable();
extern void func_80030A30(s32 index, Misc9Light* pPoly);
extern void BattleUpdateSpinCamera(s32 isSmooth);
extern void BattleStartReplay(s32);
extern void BattleRestoreSavedPositions(void);
extern void BattleInitRenderScene(s16* p);
extern void BattleSetScreenTileBlack(void);
extern void BattleDrawTextPrims(void* p);
extern void BattleAttachActorPrims(void* p);
extern void BattleAddSharedPrim(void);
extern void BattleAccumulateSpanColumns(s32 x0, s32 y0, s32 x1, s32 y1);
extern void AddPrim(void* pOt, void* pPrim);

extern u8* g_BattleRootOrderingTable;
// One draw-buffer pair of sprites and tpage prims, set up by misc8's
// BattleInitDrawResources; misc8.c declares the same 0x14-byte block as Misc8DimSprites.
// the sprite block's fifth element: the name the original object uses for the
// base of the three SPRT AddPrim calls (g_BattleDimSprites + 5 sprites)
extern SPRT g_BattleDimSpriteCopy3[];
extern DR_TPAGE g_BattleDimTpagePrims[];
// element 2 of g_BattleDimTpagePrims; the original object names the middle pair
extern DR_TPAGE g_BattleDimTpagePrim2[];
// The node pointers the light group's matrices are copied into, and the two
// effect node trees walked after them.
extern Misc9Node* g_BattleEffectNode;
extern Misc9Node* g_BattleActor0Node;
extern Misc9Node* g_BattleActor1Node;
extern Misc9Node* g_BattleEffectPool;

extern void BattleSetCameraLookAt(Misc9LightGroup* pGroup, VECTOR* pFrom, VECTOR* pTo);
extern void BattleResetTextPrimQueue(void);
extern void BattleDisableBackColor(void);
extern void BattleEffectQueuePrims(s32 pOt);
extern void BattleEffectQueueMatrixPrims(MATRIX* pMatrix, s32 pOt);
extern void BattleEffectSetMatrix(s32 pOt, MATRIX* pMatrix);
extern void BattleUpdateNodeTree(Misc9Node* pNode);
extern void BattleUpdateSoundSlotPositions(void);
extern void BattleSetStageFogColors(void);
extern void BattleClearSpanTables(void);
extern void BattleRenderShadedSpans(s32 pOt, s32 x, s32 z);
extern void BattleDrawActorShadow(void* pActor, u_long* pOt, MATRIX* pMatrix);
extern void BattleDrawFrameHud(void* pActor);
extern void BattleDrawTimedSpritePrims(s32 pOt);
extern void BattleQueueGaugePrims(void* pA, void* pB);
extern void func_80031678(void* pOt, void* pPrim);
extern MATRIX g_BattleBaseMatrix;

void BattleDrawHexagonOutline(s32 posX, s32 posZ, s32 heading) {
    s32 startX;
    s32 startY;
    s32 x;
    s32 y;
    s32 centerX;
    s32 centerY;
    s32 angle;
    s32 nextX;
    s32 nextY;
    s32 i;

    centerX = posX;
    centerX >>= 8;
    centerY = posZ >> 8;
    x = centerX + ((rcos(heading + 0x280) * 10) >> 12);
    startX = x;
    y = centerY + ((rsin(heading + 0x280) * 10) >> 12);
    startY = y;
    angle = heading + 0x580;
    for (i = 0; i < BATTLE_HEXAGON_SEGMENT_COUNT; i++) {
        nextX = centerX + ((rcos(angle) * 24) >> 12);
        nextY = centerY + ((rsin(angle) * 24) >> 12);
        BattleAccumulateSpanColumns(x, y, nextX, nextY);
        x = nextX;
        y = nextY;
        angle += 0x100;
    }
    nextX = centerX + ((rcos(heading - 0x280) * 10) >> 12);
    nextY = centerY + ((rsin(heading - 0x280) * 10) >> 12);
    BattleAccumulateSpanColumns(x, y, nextX, nextY);
    BattleAccumulateSpanColumns(startX, startY, nextX, nextY);
}

void BattleDrawArcOutline(s32 posX, s32 posZ, s32 heading) {
    s32 startX;
    s32 startY;
    s32 x;
    s32 y;
    s32 centerX;
    s32 centerY;
    s32 nextX;
    s32 nextY;
    s32 angle;
    s32 i;

    centerX = posX >> 8;
    centerY = posZ >> 8;
    x = centerX + ((rcos(heading + 0x100) << 4) >> 12);
    startX = x;
    y = centerY + ((rsin(heading + 0x100) << 4) >> 12);
    startY = y;
    angle = heading + 0x78A;
    for (i = 0; i < BATTLE_ARC_SEGMENT_COUNT; i++) {
        nextX = centerX + ((rcos(angle) << 5) >> 12);
        nextY = centerY + ((rsin(angle) << 5) >> 12);
        BattleAccumulateSpanColumns(x, y, nextX, nextY);
        x = nextX;
        y = nextY;
        angle += 0x75;
    }
    nextX = centerX + ((rcos(heading - 0x100) << 4) >> 12);
    centerX = rsin(heading - 0x100);
    nextY = centerY + ((centerX << 4) >> 12);
    BattleAccumulateSpanColumns(x, y, nextX, nextY);
    BattleAccumulateSpanColumns(startX, startY, nextX, nextY);
}

void BattleCopyPlaneNormal(SVECTOR* pNormal) {
    *pNormal = g_BattlePlaneNormal;
}

extern void MathTriangleNormal(SVECTOR* pVertex1, SVECTOR* pVertex2, SVECTOR* pVertex3, SVECTOR* pNormal);

// A vertex of the battle floor grid: the floor height in the low halfword, and
// the corner-state field the height patch tests in the high one.
typedef union {
    /* 0x0 */ s32 word;
    /* 0x0 */ u16 height;
} BattleGridVertex;

// The floor height under pPos: the height of the battle grid cell's plane at
// that point, taking whichever of the cell's two triangles contains it. The
// corners are the four grid vertices around pPos, each pulled in by its
// corner-state field first.
// diff_func.sh cannot print MATCH for this body: retail's object names
// g_BattlePlaneNormal + 2 / + 4 as D_8009276A / D_8009276C, this spelling
// relocates g_BattlePlaneNormal with addend 2 / 4. The linked bytes and the
// 1016-byte size are identical, so judge it with tools/scripts/check_bin.sh.
// The cast view of the dot-product terms at &v3 and the three unused SVECTOR
// locals are load-bearing for the 0x70 frame: a VECTOR local there makes it
// 0x80 and dropping the unused ones shrinks it to 0x58.
s32 BattleGetFloorHeightAtPosition(VECTOR* pPos, s32 fixHeights) {
    SVECTOR padTop[1];
    SVECTOR corner00;
    SVECTOR corner11;
    SVECTOR corner10;
    SVECTOR corner01;
    SVECTOR padMid[1];
    SVECTOR tri[3];
    SVECTOR padBottom[1];
    VECTOR* pRef;
    BattleGridVertex* pCell;
    s32 originX;
    s32 originZ;
    s32 x;
    s32 z;
    s32 side;

    x = pPos->vx;
    z = pPos->vz;
    originX = x & 0xFFFFFF00;
    originZ = z & 0xFFFFFF00;
    x = x >> 8;
    z = z >> 8;
    pCell = (BattleGridVertex*)((u32)((z << 7) + x) * 4 + (u32)g_BattleGridCells);

    corner00.vx = originX;
    corner00.vy = pCell[0].height;
    corner00.vz = originZ;
    corner11.vx = originX + BATTLE_GRID_SPACING;
    corner11.vy = pCell[0x81].height;
    corner11.vz = originZ + BATTLE_GRID_SPACING;
    corner10.vx = originX + BATTLE_GRID_SPACING;
    corner10.vy = pCell[1].height;
    corner10.vz = originZ;
    corner01.vx = originX;
    corner01.vy = pCell[0x80].height;
    corner01.vz = originZ + BATTLE_GRID_SPACING;

    if (fixHeights) {
        switch (g_BattleGridCells[(z << 7) + x] & BATTLE_GRID_STATE_MASK) {
        case 0x1000000:
            corner00.vy = corner00.vy + 0xC0;
        case 0x3000000:
            corner00.vy = corner00.vy + 0x40;
            break;
        }
        switch (g_BattleGridCells[(z << 7) + x + 0x81] & BATTLE_GRID_STATE_MASK) {
        case 0x1000000:
            corner11.vy = corner11.vy + 0xC0;
        case 0x3000000:
            corner11.vy = corner11.vy + 0x40;
            break;
        }
        switch (g_BattleGridCells[(z << 7) + x + 1] & BATTLE_GRID_STATE_MASK) {
        case 0x1000000:
            corner10.vy = corner10.vy + 0xC0;
        case 0x3000000:
            corner10.vy = corner10.vy + 0x40;
            break;
        }
        switch (g_BattleGridCells[(z << 7) + x + 0x80] & BATTLE_GRID_STATE_MASK) {
        case 0x1000000:
            corner01.vy = corner01.vy + 0xC0;
        case 0x3000000:
            corner01.vy = corner01.vy + 0x40;
            break;
        }
    }

    side = (corner00.vz - corner11.vz) * pPos->vx + (corner11.vx - corner00.vx) * pPos->vz +
           corner00.vx * corner11.vz - corner11.vx * corner00.vz;
    if (side < 0) {
        tri[0] = corner00;
        tri[1] = corner11;
        tri[2] = corner10;
    } else {
        tri[0] = corner00;
        tri[1] = corner01;
        tri[2] = corner11;
    }

    MathTriangleNormal(&tri[0], &tri[1], &tri[2], &g_BattlePlaneNormal);

    pRef = (VECTOR*)&corner01;
    pRef->vx = tri[0].vx;
    pRef->vy = tri[0].vy;
    pRef->vz = tri[0].vz;
    return pPos->vy + ((pRef->vx * g_BattlePlaneNormal.vx + pRef->vy * g_BattlePlaneNormal.vy +
                        pRef->vz * g_BattlePlaneNormal.vz) -
                       (pPos->vx * g_BattlePlaneNormal.vx + pPos->vy * g_BattlePlaneNormal.vy +
                        pPos->vz * g_BattlePlaneNormal.vz)) /
                          g_BattlePlaneNormal.vy;
}

// A battle-grid position in half-word form, as the cell lookups read it: the
// high byte of each component is the cell index (BattleGetGridCellAtPosition
// shifts a 32-bit position the same way).
typedef struct {
    /* 0x0 */ u16 vx;
    /* 0x2 */ u16 unk2;
    /* 0x4 */ u16 vz;
    /* 0x6 */ u16 unk6;
} BattleGridPosition; // Size: 0x8

s16 BattleGetGridHeightAtPosition(BattleGridPosition* pPos) {
    s32 tmp[12]; // unused: an aggregate local is what gives the original's 0x30 frame
    s32 shiftedX;
    s32 shiftedZ;
    s32 col;
    s32 row;

    shiftedX = pPos->vx << 16;
    shiftedZ = pPos->vz << 16;
    col = shiftedX >> 24;
    row = (shiftedZ >> 24) << 7;

    return *(s16*)&g_BattleGridCells[row + col];
}

u32 BattleGetGridCellAtPosition(s32* pPos) {
    s32 col;
    s32 row;

    col = pPos[0] >> 8;
    row = pPos[2] >> 8;
    return (u32)g_BattleGridCells[(row << 7) + col];
}

void BattleMovePointInsideRadius(VECTOR* pPos, VECTOR* pDelta, s32 radius) {
    VECTOR offset;
    VECTOR newOffset;
    VECTOR squared;
    MATRIX toLocal;
    MATRIX toWorld;
    SVECTOR direction;
    s32 dist;
    s32 excess;

    offset.vx = pPos->vx + pDelta->vx - 0x3F80;
    offset.vz = pPos->vz + pDelta->vz - 0x3F80;
    Square0(&offset, &squared);
    if (radius < SquareRoot0(squared.vx + squared.vz)) {
        VectorNormalS(&offset, &direction);
        toLocal.m[2][1] = 0;
        toLocal.m[1][2] = 0;
        toLocal.m[1][0] = 0;
        toLocal.m[0][1] = 0;
        toLocal.m[1][1] = 0x1000;
        toLocal.m[2][2] = direction.vz;
        toLocal.m[0][0] = direction.vz;
        toLocal.m[0][2] = -direction.vx;
        toLocal.m[2][0] = direction.vx;
        ApplyMatrixLV(&toLocal, pDelta, &offset);
        TransposeMatrix(&toLocal, &toWorld);
        SetRotMatrix(&toWorld);
        offset.vz = 0;
        while (1) {
            ApplyRotMatrixLV(&offset, pDelta);
            newOffset.vx = pPos->vx + pDelta->vx - 0x3F80;
            newOffset.vz = pPos->vz + pDelta->vz - 0x3F80;
            Square0(&newOffset, &squared);
            dist = SquareRoot0(squared.vx + squared.vz);
            if (radius >= dist) {
                break;
            }
            excess = dist - radius;
            offset.vz += 8;
            offset.vz -= excess;
        }
    }
}

// A plain r,g,b triple: the tile-colour bases misc8's BattleSetScreenTileGrey
// and BattleSetScreenTileBlack also write.
typedef struct {
    /* 0x0 */ u8 r;
    /* 0x1 */ u8 g;
    /* 0x2 */ u8 b;
} BattleRgb; // Size: 0x3

extern u8 g_BattleStageLightIndex;
extern u8 g_BattleStageLightTable[];
extern s32 g_BattleBackColorA;
extern s32 g_BattleBackColorG;
extern s32 g_BattleBackColorB;
extern u8 g_BattleFogColors; // g_BattleBackdropQuads[0].r0; retail's object names this byte itself
extern BattleRgb g_BattleClearTile0Color;
extern BattleRgb g_BattleClearTile1Color;
extern u32 g_NearColor;

void BattleSetStageFogColors(void) {
    u8* p;
    s32 farR;
    s32 farG;
    s32 farB;
    s32 nearR;
    s32 nearG;
    s32 nearB;
    s32 nearRG;
    s32 farRG;

    p = &g_BattleStageLightTable[g_BattleStageLightIndex * BATTLE_STAGE_LIGHT_ROW_SIZE];
    g_BattleStageLightRow = p;
    nearR = p[0];
    nearG = p[1];
    nearB = p[2];
    g_BattleBackColorA = p[4];
    g_BattleBackColorG = p[5];
    g_BattleBackColorB = p[6];
    farR = p[8];
    farG = p[9];
    farB = p[10];
    SetNearColor(p[0xC], p[0xD], p[0xE]);
    SetFarColor(farR, farG, farB);
    g_BattleBackdropQuads[0].g0 = nearG;
    g_BattleBackdropQuads[1].g0 = nearG;
    nearRG = nearR | (nearG << 8);
    g_BattleFogColors = nearR;
    g_BattleBackdropQuads[1].r0 = nearR;
    farRG = farR | (farG << 8);
    g_BattleBackdropQuads[0].b0 = nearB;
    g_BattleBackdropQuads[1].b0 = nearB;
    // each later corner's r,g is stored as one packed halfword
    *(u16*)&g_BattleBackdropQuads[0].r1 = nearRG;
    g_BattleBackdropQuads[0].b1 = nearB;
    *(u16*)&g_BattleBackdropQuads[1].r1 = nearRG;
    g_BattleBackdropQuads[1].b1 = nearB;
    *(u16*)&g_BattleBackdropQuads[0].r2 = farRG;
    g_BattleBackdropQuads[0].b2 = farB;
    *(u16*)&g_BattleBackdropQuads[1].r2 = farRG;
    g_BattleBackdropQuads[1].b2 = farB;
    *(u16*)&g_BattleBackdropQuads[0].r3 = farRG;
    g_BattleBackdropQuads[0].b3 = farB;
    *(u16*)&g_BattleBackdropQuads[1].r3 = farRG;
    g_BattleBackdropQuads[1].b3 = farB;
    g_BattleClearTile0Color.r = farR;
    g_BattleClearTile0Color.g = farG;
    g_BattleClearTile0Color.b = farB;
    g_BattleClearTile1Color.r = farR;
    g_BattleClearTile1Color.g = farG;
    g_BattleClearTile1Color.b = farB;
    SetFogNearFar(0x800, 0x1800, 0xC0);
    g_NearColor = (g_NearColor & 0xFFFFFF) | 0x28000000;
    gte_ldrgb(&g_NearColor);
}

extern u16 g_BattleRingClut;
extern u16 g_BattleRingTpage;
extern u16 g_BattleRingTexV;
extern POLY_FT4* g_BattleDrawPrimPool1;
extern void func_800732AC(void* pDst, void* pSrc, s32 n);

void BattleInitViewOriginRing(u8* pArg) {
    TIM_IMAGE tim;
    POLY_FT4* p;
    u_short* pClut;
    s32 mask;
    s32 i;

    OpenTIM(*(u_long**)(pArg + 0x6C));
    ReadTIM(&tim);
    pClut = (u_short*)tim.caddr;
    for (i = 0, mask = -0x8000; i < BATTLE_CLUT_ENTRY_COUNT; i++) {
        *pClut++ |= mask;
    }
    LoadImage(tim.crect, tim.caddr);
    LoadImage(tim.prect, tim.paddr);
    g_BattleRingClut = GetClut(tim.crect->x, tim.crect->y);
    g_BattleRingTpage = GetTPage(1, 0, tim.prect->x, tim.prect->y);
    g_BattleRingTexV = (u8)tim.prect->y;
    g_BattleDrawPrimPools[0] = HeapAlloc(0xA00, 0);
    g_BattleDrawPrimPool1 = HeapAlloc(0xA00, 0);
    p = g_BattleDrawPrimPools[0];
    for (i = 0; i < BATTLE_SPRITE_PAIR_COUNT; i += 2) {
        setPolyFT4(p);
        setPolyFT4(p + 1);
        p->clut = g_BattleRingClut;
        p->tpage = g_BattleRingTpage;
        setUV4(p, 0x7F, g_BattleRingTexV + 0x3F, 0x7F, g_BattleRingTexV, 0x3F, g_BattleRingTexV + 0x3F, 0x3F, g_BattleRingTexV);
        p++;
        p->clut = g_BattleRingClut;
        p->tpage = g_BattleRingTpage;
        setUV4(p, 0x3F, g_BattleRingTexV + 0x3F, 0x3F, g_BattleRingTexV, 0, g_BattleRingTexV + 0x3F, 0, g_BattleRingTexV);
        p++;
    }
    func_800732AC(g_BattleDrawPrimPool1, g_BattleDrawPrimPools[0], 0xA00);
}

/* What this body cost to recover, all load-bearing:
   - `cam.vx -= 0x3F80; cam.vz -= 0x3F80;` are separate statements: retail
     stores the adjusted values back into the local VECTOR and calls
     ratan2(cam.vx, cam.vz).
   - every view-origin subtraction is an embedded assignment
     (`x -= (originX = g_BattleViewOrigin.vx - 0x3F80)`); the plain
     `X - (O - 0x3F80)` makes fold reassociate to `(X + 0x3F80) - O`.
   - the X origin is g_BattleViewOrigin (whose address retail hoists into a
     saved register) but the loop's Z origin is that same VECTOR's .vz, while
     the first column's Z origin is the separate symbol g_BattleViewOriginZ,
     which is at g_BattleViewOrigin + 8 (hence retail's `lw 8(s7)`).
   - `ang = ratan2(...) & 0xFFF0; ang -= 0x100;` as two statements: the
     one-expression form keeps the masked value alive and folds the later
     `ang += 0x10` into `addiu s3,s0,-240`.
   - a s32 copy of each x/y vertex pair (retail does `lw`/`sw`): the two-short
     form is four instructions, and a DVECTOR copy is unaligned lwl/lwr.
   - `pNext = pPrim + 1` is assigned before the depth compares so reorg puts
     the addiu in the `beqz` delay slot, and the OT index is a local assigned
     first inside the `if` so the `sra` lands in its delay slot.
   - gte_dpcs() had to be fixed to emit the canonical COP2 word: see the note
     in include/psyq/inline_c.h.
*/
void BattleDrawViewOriginRing(u_long* pOt, VECTOR* pCam) {
    VECTOR cam;
    SVECTOR vec[6];
    POLY_FT4* pPrim;
    POLY_FT4* pNext;
    s32 sz[4];
    s32 ang;
    s32 depth;
    s32 i;
    s32 originX;
    s32 originZ;
    s32 otIndex;
    s32 x;
    s32 preOriginX; // dead: see the note above vec[0].vx
    s32 preOriginZ;
    s32 z;

    cam = *pCam;
    pPrim = g_BattleDrawPrimPools[g_BattleDrawBufferIndex];
    cam.vx -= BATTLE_SPOKE_RADIUS;
    cam.vz -= BATTLE_SPOKE_RADIUS;
    ang = ratan2(cam.vx, cam.vz) & 0xFFF0;
    ang -= 0x100;
    vec[0].vy = vec[1].vy = 0;
    vec[2].vy = vec[3].vy = -0x290;
    vec[4].vy = vec[5].vy = -0x520;
    // The first spoke keeps its own origin copies: with the subtraction inlined
    // gcc 2.7.2 folds it to `x + 0x3F80` and emits the addiu on the wrong
    // operand; sharing originX/originZ with the loop hoists both loads.
    vec[0].vx = ((rcos(ang) * BATTLE_SPOKE_RADIUS) >> 12) - (preOriginX = g_BattleViewOrigin.vx - BATTLE_SPOKE_RADIUS);
    vec[0].vz = ((rsin(ang) * BATTLE_SPOKE_RADIUS) >> 12) - (preOriginZ = g_BattleViewOriginZ.vx - BATTLE_SPOKE_RADIUS);
    ang += BATTLE_SPOKE_ANGLE_STEP;
    for (i = 0; i < BATTLE_SPOKE_COUNT; i++) {
        vec[2].vx = vec[0].vx;
        vec[4].vx = vec[0].vx;
        vec[2].vz = vec[0].vz;
        vec[4].vz = vec[0].vz;
        x = ((rcos(ang) * BATTLE_SPOKE_RADIUS) >> 12) - (originX = g_BattleViewOrigin.vx - BATTLE_SPOKE_RADIUS);
        vec[1].vx = x;
        vec[3].vx = x;
        vec[5].vx = x;
        z = ((rsin(ang) * BATTLE_SPOKE_RADIUS) >> 12) - (originZ = g_BattleViewOrigin.vz - BATTLE_SPOKE_RADIUS);
        vec[1].vz = z;
        vec[3].vz = z;
        vec[5].vz = z;
        gte_ldv3(&vec[0], &vec[1], &vec[2]);
        gte_rtpt();
        gte_dpcs();
        gte_stsxy3(&pPrim->x0, &pPrim->x1, &pPrim->x2);
        gte_stsz3(&sz[0], &sz[1], &sz[2]);
        gte_ldv3(&vec[3], &vec[4], &vec[5]);
        gte_rtpt();
        pNext = pPrim + 1;
        depth = sz[0];
        if (depth < sz[1]) {
            depth = sz[1];
        }
        if (depth <= sz[2]) {
            depth = sz[2];
        }
        *(s32*)&pNext->x0 = *(s32*)&pPrim->x2;
        gte_stsxy(&pPrim->x3);
        gte_stsxy3(&pPrim->x3, &pNext->x2, &pNext->x3);
        gte_stsz(&sz[3]);
        *(s32*)&pNext->x1 = *(s32*)&pPrim->x3;
        if (depth <= sz[3]) {
            depth = sz[3];
        }
        if (depth < BATTLE_OT_DEPTH_MAX) {
            otIndex = depth >> 4;
            gte_strgb(&pPrim->r0);
            gte_strgb(&pNext->r0);
            setPolyFT4(pPrim);
            setPolyFT4(pNext);
            AddPrim(pOt + otIndex, pPrim);
            AddPrim(pOt + otIndex, pNext);
        }
        pPrim += 2;
        ang += BATTLE_SPOKE_ANGLE_STEP;
        vec[0].vx = vec[1].vx;
        vec[0].vz = vec[1].vz;
    }
}


void BattleRandomizeCameraPosition(void) {
    s32 angle;
    s32 distance;

    distance = (rand() & 0x1FFF) + 0x800;
    angle = rand() % 0x600 + 0x500;
    g_BattleCameraPos.vx = ((rcos(angle) * distance) >> 12) + 0x4000;
    g_BattleCameraPos.vz = ((rsin(angle) * distance) >> 12) + 0x4000;
    g_BattleCameraPos.vy = -((rand() & 0x7FF) + 0x400);
    g_BattleCameraOrbitRadius = 0x100;
    g_BattleCameraYOffset = 0x40;
    g_BattleCameraLerpFrames = 0x40;
    g_BattleCameraAngleStep = BATTLE_ANGLE_QUARTER_TURN;
}

// misc4 hands it g_C1ButtonState
void BattleRotateCamera(s32 buttons) {
    if (buttons & CTRL_BTN_LEFT) {
        g_BattleCameraAngle += BATTLE_CAMERA_ROTATE_STEP;
    }
    if (buttons & CTRL_BTN_RIGHT) {
        g_BattleCameraAngle -= BATTLE_CAMERA_ROTATE_STEP;
    }
}

extern s32 g_BattleResultSide;
extern s32 g_BattleTransitionCountdown;
extern Battler9 g_BattleActor0;
extern Battler9 g_BattleActor1;
extern s32 BattleGetFloorHeightAtPosition(VECTOR* pPos, s32 fixHeights);
void BattleUpdateSpinCamera(s32 isSmooth) {
    VECTOR pos;
    VECTOR delta;
    VECTOR focus;
    Battler9* pFocusActor;
    Battler9* pOtherActor;
    s32 temp; // the angles, the scale and the floor height share it
    SVECTOR padEnd[3];

    if (g_BattleResultSide) {
        pFocusActor = &g_BattleActor0;
        pOtherActor = &g_BattleActor1;
    } else {
        pFocusActor = &g_BattleActor1;
        pOtherActor = &g_BattleActor0;
    }
    temp = ratan2(pFocusActor->x - pOtherActor->x, pFocusActor->z - pOtherActor->z);
    if (g_BattleTransitionCountdown >= 0xB1) {
        temp = 0x100;
    } else if (g_BattleTransitionCountdown >= 0xA1) {
        temp = (g_BattleTransitionCountdown - 0xA0) * 16;
    } else {
        temp = 0;
    }
    focus.vx = pOtherActor->x;
    focus.vy = pOtherActor->y;
    focus.vz = pOtherActor->z;
    focus.vx -= pFocusActor->x;
    focus.vy -= pFocusActor->y;
    focus.vz -= pFocusActor->z;
    focus.vx = focus.vx * temp;
    focus.vy = focus.vy * temp;
    focus.vz = focus.vz * temp;
    focus.vx = focus.vx / 256;
    focus.vy = focus.vy / 256;
    focus.vz = focus.vz / 256;
    focus.vx += pFocusActor->x;
    focus.vy += pFocusActor->y;
    focus.vz += pFocusActor->z;
    focus.vy -= 0xA0;
    focus.vx -= g_BattleCameraTarget.vx;
    focus.vy -= g_BattleCameraTarget.vy;
    focus.vz -= g_BattleCameraTarget.vz;
    if (isSmooth) {
        focus.vx /= 3;
        focus.vy /= 3;
        focus.vz /= 3;
    }
    g_BattleCameraOrbitRadius = 0xC00;
    g_BattleCameraTarget.vx += focus.vx;
    g_BattleCameraTarget.vy += focus.vy;
    g_BattleCameraTarget.vz += focus.vz;
    temp = g_BattleCameraAngle + g_BattleTransitionCountdown * g_BattleCameraSpinStep;
    pos.vx = (rcos(temp) * g_BattleCameraOrbitRadius) >> 12;
    pos.vz = (rsin(temp) * g_BattleCameraOrbitRadius) >> 12;
    pos.vy = -(g_BattleTransitionCountdown * 6 + 0x200);
    pos.vx += g_BattleCameraTarget.vx;
    pos.vy += g_BattleCameraTarget.vy;
    delta.vx = pos.vx - g_BattleCameraPos.vx;
    pos.vz += g_BattleCameraTarget.vz;
    delta.vz = pos.vz - g_BattleCameraPos.vz;
    BattleMovePointInsideRadius(&g_BattleCameraPos, &delta, 0x3D00);
    g_BattleCameraPos.vx += delta.vx;
    g_BattleCameraPos.vz += delta.vz;
    temp = BattleGetFloorHeightAtPosition(&g_BattleCameraPos, 0);
    if (temp < pos.vy) {
        pos.vy = temp;
    }
    g_BattleCameraPos.vy = pos.vy;
}

void BattleRandomizeCameraSpin(void) {
    g_BattleCameraAngle = rand();
    g_BattleCameraSpinStep = rand() % 12 + 4;
    if (rand() & 1) {
        g_BattleCameraSpinStep = -g_BattleCameraSpinStep;
    }
    BattleUpdateSpinCamera(0);
}

extern s32 g_BattleCameraOrbitAngle;
extern u8 g_BattleCameraSpinDirection;
extern s32 BattleVectorDistance(VECTOR* pA, VECTOR* pB);
extern s32 BattleVectorLength2D(VECTOR* p);

// Mirrors the camera on the combatants' midpoint and orbits it to whichever of
// the two candidate points on the ring is nearer, moving a fraction of the way
// there each frame (the ring shrinks as the pair closes).
void BattleAimCameraAtCombatants(VECTOR* pA, VECTOR* pB) {
    VECTOR pos;
    VECTOR alt;
    VECTOR pad0[2]; // unused: the original's frame carries two more 0x10 slots
    s32* pCamPos;
    long* pBvz; // load-bearing: pB->vz read inline loses the original's load pairing
    s32* pTargetX;
    s32 angle;
    s32 dist;
    s32 radius;
    s32 lenPos;
    s32 lenAlt;

    angle = ratan2(pA->vx - pB->vx, pA->vz - pB->vz);
    dist = BattleVectorDistance(pA, pB);
    pTargetX = &g_BattleCameraTarget.vx;
    *pTargetX = (pA->vx + pB->vx) / 2;
    radius = dist * 2 / 3 + 0xC0;
    pBvz = &pB->vz;
    g_BattleCameraTarget.vy = (pA->vy + pB->vy) / 2 - 0xA0;
    g_BattleCameraTarget.vz = (pA->vz + *pBvz) / 2;
    g_BattleCameraOrbitRadius = radius;
    pos.vx = *pTargetX + ((rcos(angle - BATTLE_ANGLE_QUARTER_TURN) * g_BattleCameraOrbitRadius) >> 12);
    pos.vz = g_BattleCameraTarget.vz + ((rsin(angle - BATTLE_ANGLE_QUARTER_TURN) * g_BattleCameraOrbitRadius) >> 12);
    alt.vx = *pTargetX + ((rcos(angle + BATTLE_ANGLE_QUARTER_TURN) * g_BattleCameraOrbitRadius) >> 12);
    alt.vz = g_BattleCameraTarget.vz + ((rsin(angle + BATTLE_ANGLE_QUARTER_TURN) * g_BattleCameraOrbitRadius) >> 12);
    pos.vx -= g_BattleCameraPos.vx;
    pos.vy -= g_BattleCameraPos.vy;
    pos.vz -= g_BattleCameraPos.vz;
    alt.vx -= g_BattleCameraPos.vx;
    alt.vy -= g_BattleCameraPos.vy;
    alt.vz -= g_BattleCameraPos.vz;
    lenPos = BattleVectorLength2D(&pos);
    lenAlt = BattleVectorLength2D(&alt);
    if (lenAlt < lenPos) {
        g_BattleCameraAngleStep = BATTLE_ANGLE_QUARTER_TURN;
        g_BattleCameraSpinDirection = 0;
    } else {
        g_BattleCameraAngleStep = -BATTLE_ANGLE_QUARTER_TURN;
        g_BattleCameraSpinDirection = 1;
    }
    dist /= 4;
    if (dist > BATTLE_CAMERA_DROP_MAX) {
        dist = BATTLE_CAMERA_DROP_MAX;
    }
    pos.vy = g_BattleCameraTarget.vy - g_BattleCameraYOffset - dist;
    pos.vx = g_BattleCameraTarget.vx +
            ((rcos(angle + g_BattleCameraAngleStep) * g_BattleCameraOrbitRadius) >> 12);
    pos.vz = g_BattleCameraTarget.vz + ((rsin(angle + g_BattleCameraAngleStep) * g_BattleCameraOrbitRadius) >> 12);
    // the ground height reuses lenPos: a fresh local puts it in the wrong register
    lenPos = BattleGetFloorHeightAtPosition(&pos, 0) - 0x100;
    if (lenPos < pos.vy) {
        pos.vy = lenPos;
    }
    pCamPos = &g_BattleCameraPos.vx;
    pos.vx = (pos.vx - *pCamPos) / g_BattleCameraLerpFrames;
    pos.vy = (pos.vy - g_BattleCameraPos.vy) / g_BattleCameraLerpFrames;
    pos.vz = (pos.vz - g_BattleCameraPos.vz) / g_BattleCameraLerpFrames;
    g_BattleCameraOrbitAngle = angle;
    BattleMovePointInsideRadius(pCamPos, &pos, 0x3D00);
    g_BattleCameraLerpFrames = BATTLE_CAMERA_LERP_FRAMES;
    *pCamPos += pos.vx;
    g_BattleCameraPos.vy += pos.vy;
    g_BattleCameraPos.vz += pos.vz;
}

void BattleGetCameraPoints(BattleVectorBlock* pPos, BattleVectorBlock* pTarget) {
    *pPos = *(BattleVectorBlock*)&g_BattleCameraPos;
    *pTarget = *(BattleVectorBlock*)&g_BattleCameraTarget;
}

void BattleClearScreen(s32 isDoubleWidth) {
    RECT rect;

    rect.x = 0;
    rect.y = 0;
    rect.w = isDoubleWidth ? BATTLE_SCREEN_WIDTH_DOUBLED : BATTLE_SCREEN_WIDTH;
    rect.h = BATTLE_SCREEN_CLEAR_HEIGHT;
    ClearImage(&rect, 0, 0, 0);
    DrawSync(0);
}

void BattleSetScreenMode(s32 mode) {
    s16* pCount1;
    s16* pCount0;
    s16 count1;
    s16 count0;

    g_BattleScreenMode = mode;
    switch (mode) {
    case BATTLE_SCREEN_MODE_TILE_BLACK:
        BattleSetScreenTileBlack();
        break;
    case BATTLE_SCREEN_MODE_START_REPLAY:
        BattleStartReplay(g_BattleTransitionFrames);
        break;
    case BATTLE_SCREEN_MODE_RESTORE_POSITIONS:
        BattleRestoreSavedPositions();
        break;
    case BATTLE_SCREEN_MODE_INIT_SCENE:
        pCount1 = &g_BattleCombatant1DownCount;
        pCount0 = &g_BattleCombatant0DownCount;
        count1 = *pCount1;
        count0 = *pCount0;
        BattleInitRenderScene(count1 < count0 ? pCount0 - 0x79 : pCount1 - 0x79);
        break;
    }
}

s32 BattleGetScreenMode(void) {
    return g_BattleSavedScreenMode;
}

// Writes the battle timer's minutes:seconds:hundredths into buf and draws it;
// the two remainders are taken off the frame count once each.
void BattleDrawElapsedTime(void) {
    char buf[0x20];
    s32 frames;
    s32 minuteFrames;

    frames = g_BattleElapsedFrames;
    minuteFrames = frames % BATTLE_TIMER_FRAMES_PER_MINUTE;
    Sprintf(buf, g_StrBattleElapsedTimeFormat, frames / BATTLE_TIMER_FRAMES_PER_MINUTE,
            minuteFrames / BATTLE_TIMER_FRAMES_PER_SECOND,
            (frames % BATTLE_TIMER_FRAMES_PER_SECOND) * BATTLE_TIMER_HUNDREDTHS_MAX / BATTLE_TIMER_FRAMES_PER_SECOND);
    BattleDrawTextLeft(buf);
}

void BattleFadeActorLights(Misc9LightGroup* pGroup, Battler9* pActor, s32 lightIndex) {
    Misc9Node* pNode;
    u8 alpha;
    u8 faded;
    s32 level;
    s32 tmp[8]; // unused: an aggregate local is what gives the original's frame size

    alpha = pActor->lightAlpha;
    level = alpha;
    pNode = pGroup->pNodes[lightIndex];
    if (level != 0) {
        faded = alpha - BATTLE_LIGHT_ALPHA_FADE_STEP;
        pActor->lightAlpha = faded;
        if (level < faded) {
            pActor->lightAlpha = 0;
        }
    }
    if (pActor->stateFlags & BATTLE_ACTOR_STATE_EFFECT_COLOR) {
        pNode->pLight->r = (pActor->pTarget->effectColorR * level) / 16;
        pNode->pLight->g = (pActor->pTarget->effectColorG * level) / 16;
        pNode->pLight->b = (pActor->pTarget->effectColorB * level) / 16;
    } else {
        pNode->pLight->r = level << 4;
        pNode->pLight->g = level << 3;
        pNode->pLight->b = 0;
    }
    if (g_BattleStageLightRow[0x10] != 0) {
        pNode->pLight->r /= 2;
        pNode->pLight->g /= 2;
        pNode->pLight->b /= 2;
    }
    pNode->pLight->dirX = pActor->x;
    pNode->pLight->dirY = pActor->y;
    pNode->pLight->dirZ = pActor->z;
    pNode->pLight->dirX -= pActor->pTarget->pos[0];
    pNode->pLight->dirY -= pActor->pTarget->pos[1];
    pNode->pLight->dirZ -= pActor->pTarget->pos[2];
    func_80030A30(lightIndex, pNode->pLight);
    pNode = pGroup->pNodes[2];
    pNode->pLight->r = pNode->pLight->g = pNode->pLight->b = 0;
    pNode->pLight->dirX = pActor->x;
    pNode->pLight->dirY = pActor->y;
    pNode->pLight->dirZ = pActor->z;
    pNode->pLight->dirX -= g_BattleCameraPos.vx;
    pNode->pLight->dirY -= g_BattleCameraPos.vy;
    pNode->pLight->dirZ -= g_BattleCameraPos.vz;
    func_80030A30(2, pNode->pLight);
}

// The camera/floor phase of the battle frame: the camera matrix and the two HUD
// frames, the light group's node matrices, the reference matrix the shadows and
// the effect prims are drawn with, the floor outline and the shaded spans.
s32 BattleRenderCameraFrame(Misc9LightGroup* pGroup) {
    MATRIX floorMtx; // the base matrix translated to the view origin
    MATRIX viewMtx; // the light group's own node matrix
    VECTOR pad; // unused: the original's frame carries this slot after the two matrices
    Misc9DisplayWork* pWork;
    Misc9Node* pNodeA;
    Misc9Node* pNodeB;
    Misc9Light* pLight;
    VECTOR* pCamPos;

    pWork = pGroup->pWork;
    BattleClearOrderingTable(pWork);
    BattleSetCameraLookAt(pGroup, &g_BattleCameraPos, &g_BattleCameraTarget);
    // The test chain jumps forward to the two shared bodies; as an if/else chain gcc
    // inlines the first arm and the block comes out in another order.
    if (g_BattleSavedScreenMode == BATTLE_SCREEN_MODE_START_REPLAY) {
        goto checkMode;
    }
    if (g_BattleMode == 4) {
        goto drawHud;
    }
    if (g_BattleSavedScreenMode == BATTLE_SCREEN_MODE_RESTORE_POSITIONS) {
        goto checkMode;
    }
    BattleQueueGaugePrims(&g_BattleActor1, &g_BattleActor0);
    goto done;
checkMode:
    if (g_BattleMode != 4) {
        goto done;
    }
drawHud:
    BattleDrawFrameHud(&g_BattleActor1);
    if (g_BattleCameraDebugEnabled != 0) {
        BattleDrawFrameHud(&g_BattleActor0);
    }
done:
    BattleDrawTimedSpritePrims(g_BattleRootOrderingTable);
    BattleDrawTextPrims(g_BattleRootOrderingTable);
    viewMtx = pGroup->pCameraNode->localMatrix;
    pNodeA = g_BattleActor0Node;
    pNodeB = g_BattleActor1Node;
    pNodeA->localMatrix = viewMtx;
    pNodeB->localMatrix = pNodeA->localMatrix;
    pLight = pGroup->pNodes[0]->pLight;
    pLight->b = 0x800;
    pLight->g = 0x800;
    pLight->r = 0x800;
    func_80030A30(0, pGroup->pNodes[0]->pLight);
    gte_SetBackColor(g_BattleBackColorA, g_BattleBackColorG, g_BattleBackColorB);
    BattleFadeActorLights(pGroup, &g_BattleActor1, 1);
    BattleUpdateNodeTree(g_BattleEffectPool);
    BattleFadeActorLights(pGroup, &g_BattleActor0, 1);
    BattleUpdateNodeTree(g_BattleEffectNode);
    gte_SetRotTransMatrix_gpr(&viewMtx);
    BattleUpdateSoundSlotPositions();
    BattleEffectQueueMatrixPrims(&viewMtx, pWork->pOt[g_BattleDrawBufferIndex]);
    gte_SetRotTransMatrix_gpr(&viewMtx);
    BattleEffectSetMatrix(pWork->pOt[g_BattleDrawBufferIndex], &pGroup->pCameraNode->localMatrix);
    floorMtx = g_BattleBaseMatrix;
    floorMtx.t[1] = -g_BattleViewOriginY;
    CompMatrix(&viewMtx, &floorMtx, &floorMtx);
    gte_SetRotTransMatrix_gpr(&floorMtx);
    BattleSetStageFogColors();
    pCamPos = &g_BattleCameraPos.vx;
    BattleDrawViewOriginRing(pWork->pOt[g_BattleDrawBufferIndex], pCamPos);
    BattleDrawActorShadow(&g_BattleActor1, pWork->pOt[g_BattleDrawBufferIndex], &floorMtx);
    BattleDrawActorShadow(&g_BattleActor0, pWork->pOt[g_BattleDrawBufferIndex], &floorMtx);
    gte_SetRotTransMatrix_gpr(&floorMtx);
    BattleClearSpanTables();
    if (g_BattleFloorOutlineArc != 0) {
        BattleDrawArcOutline(pCamPos->vx, g_BattleCameraPos.vz,
                             ratan2(pCamPos->vx - g_BattleCameraTarget.vx, g_BattleCameraPos.vz - g_BattleCameraTarget.vz));
    } else {
        BattleDrawHexagonOutline(pCamPos->vx, g_BattleCameraPos.vz,
                                 ratan2(pCamPos->vx - g_BattleCameraTarget.vx, g_BattleCameraPos.vz - g_BattleCameraTarget.vz));
    }
    BattleRenderShadedSpans(pWork->pOt[g_BattleDrawBufferIndex], g_BattleCameraTarget.vx, g_BattleCameraTarget.vz);
    BattleAttachActorPrims(pWork);
    BattleAddSharedPrim();
    func_80031678(g_BattleRootOrderingTable, &g_BattleBackdropQuads[g_BattleDrawBufferIndex]);
    return 0;
}

s32 BattleRenderLightGroupFrame(Misc9LightGroup* pGroup) {
    VECTOR padA[2]; // unused: the original's frame carries this slot before the matrix
    Misc9DisplayWork* pWork;
    MATRIX viewMtx;
    s32 padB[4]; // unused: the original's frame carries this slot after the matrix
    Misc9Node* pNodeA;
    Misc9Node* pNodeB;
    Misc9Light* pLight;

    pWork = pGroup->pWork;
    BattleClearOrderingTable(pWork);
    BattleSetCameraLookAt(pGroup, &g_BattleCameraPos, &g_BattleCameraTarget);
    BattleResetTextPrimQueue();
    viewMtx = pGroup->pCameraNode->localMatrix;
    pNodeA = g_BattleActor0Node;
    pNodeB = g_BattleActor1Node;
    pNodeA->localMatrix = viewMtx;
    pNodeB->localMatrix = pNodeA->localMatrix;
    BattleDisableBackColor();
    pLight = pGroup->pNodes[0]->pLight;
    pLight->b = 0x800;
    pLight->g = 0x800;
    pLight->r = 0x800;
    func_80030A30(0, pGroup->pNodes[0]->pLight);
    gte_SetBackColor(g_BattleBackColorA, g_BattleBackColorG, g_BattleBackColorB);
    BattleFadeActorLights(pGroup, &g_BattleActor1, 1);
    BattleUpdateNodeTree(g_BattleEffectPool);
    BattleFadeActorLights(pGroup, &g_BattleActor0, 1);
    BattleUpdateNodeTree(g_BattleEffectNode);
    gte_SetRotMatrixRows_gpr(&viewMtx);
    gte_SetTransMatrix_gpr(&viewMtx);
    BattleEffectSetMatrix(pWork->pOt[g_BattleDrawBufferIndex], &pGroup->pCameraNode->localMatrix);
    BattleEffectQueuePrims(pWork->pOt[g_BattleDrawBufferIndex]);
    BattleAttachActorPrims(pWork);
    BattleAddSharedPrim();
    AddPrim(g_BattleRootOrderingTable, &g_BattleDimSpriteCopy3[g_BattleDrawBufferIndex]);
    AddPrim(g_BattleRootOrderingTable, &g_BattleDimTpagePrim2[g_BattleDrawBufferIndex]);
    AddPrim(g_BattleRootOrderingTable, &g_BattleDimSpriteCopy3[g_BattleDrawBufferIndex - 2]);
    AddPrim(g_BattleRootOrderingTable, &g_BattleDimSpriteCopy3[g_BattleDrawBufferIndex - 4]);
    AddPrim(g_BattleRootOrderingTable, &g_BattleDimTpagePrim2[g_BattleDrawBufferIndex - 2]);
    return 0;
}

s32 BattleClearAndQueueActorPrims(Battler9* pOwner) {
    Misc9DisplayWork* pWork;

    pWork = pOwner->pDisplayWork;
    BattleClearOrderingTable(pWork);
    // the table's first word is its terminator, the prims start after it
    BattleDrawTextPrims(&pWork->pOt[g_BattleDrawBufferIndex][1]);
    BattleAttachActorPrims(pWork);
    BattleAddSharedPrim();
    return 0;
}

s32 BattleClearLightGroupOrderingTable(Battler9* pOwner) {
    return BattleClearOrderingTable(pOwner->pDisplayWork);
}
