// Portable WorldMapEmitGridSprites: the upright sprites of one map tile. pSrc is count
// records (count at least 1) of s16 x, y, z and an unused halfword. Each position is
// wrapped to the copy of the map nearest the camera, rotated by the view matrix, and the
// quad corners projected around it with the camera roll matrix; see
// src/world_map/main/misc16/WorldMapEmitGridSprites.s for the culling. Matrices, corners
// and clut ids are in the scratchpad (WorldMapSpriteScratch). Stops when 0x200 packets
// have been used. Overwrites the GTE rotation and translation.
//
// Verified by portable/test/run.py against the retail routine: random cameras, map sizes,
// records around and beyond the wrap, matrices and corners, packet counts up to the
// limit; packets, ordering table, counter and GTE rotation/translation compared.
#include "portable/gte.h"
#include "portable/port.h"
#include "portable/world_map.h"
#include "psyq/libgpu.h"

#define SPRITE_PRIM_LIMIT 0x200
#define SPRITE_TILE_SHIFT 11        // world units per map tile, as a shift
#define SPRITE_WRAP_LIMIT 0x4000
#define SPRITE_SCREEN_WIDTH 320
#define SPRITE_SCREEN_HEIGHT 216
#define SPRITE_MAX_DEPTH 0xE00
#define SPRITE_DEPTH_SHIFT 4
#define SPRITE_MAX_CUE 0xFFF
#define SPRITE_TAG_LENGTH (9u << 24)

typedef struct {
    /* 0x0 */ s16 x;
    /* 0x2 */ s16 y;
    /* 0x4 */ s16 z;
    /* 0x6 */ s16 unused;
} WorldMapSpriteRecord;  // Size: 0x8

typedef struct {
    /* 0x00 */ SVECTOR corners[4];
    /* 0x20 */ u8 unused[8];
    /* 0x28 */ WorldMapMatrix view;
    /* 0x48 */ WorldMapMatrix billboard;  // identity rolled against the camera
    /* 0x68 */ u16 cluts[16];             // by depth cue level
} WorldMapSpriteScratch;
STATIC_ASSERT_SIZEOF(WorldMapSpriteScratch, 0x88);

static int Wrap(int offset, int size) {
    if (offset < -SPRITE_WRAP_LIMIT) {
        offset += size;
    }
    if (offset >= SPRITE_WRAP_LIMIT) {
        offset -= size;
    }
    return offset;
}

static void LoadRotation(const WorldMapMatrix* pMatrix) {
    const u32* pWords = (const u32*)pMatrix->m;
    int i;

    for (i = 0; i < 5; i++) {
        GteWriteControl(GTE_RT + i, pWords[i]);
    }
}

static int AnyOnScreen(const u32 sxy[3]) {
    int inX = 0;
    int inY = 0;
    int i;

    for (i = 0; i < 3; i++) {
        inX |= (sxy[i] & 0xFFFF) < SPRITE_SCREEN_WIDTH;
        inY |= (u32)((s32)sxy[i] >> 16) < SPRITE_SCREEN_HEIGHT;
    }
    return inX && inY;
}

void WorldMapEmitGridSprites(u8* pSrc, s32 count, u_long* pOt, POLY_FT4* pPrim) {
    const WorldMapSpriteScratch* pScratch = (const WorldMapSpriteScratch*)g_PortScratchpad;
    const WorldMapSpriteRecord* pRecord = (const WorldMapSpriteRecord*)pSrc;
    s32 numPrims = g_WorldMapSpritePrimWriteIndex;
    int cameraX = g_WorldMapCameraTarget.vx >> 12;
    int cameraZ = g_WorldMapCameraTarget.vz >> 12;
    int width = g_WorldMapTileColumns << SPRITE_TILE_SHIFT;
    int depth = g_WorldMapTileRows << SPRITE_TILE_SHIFT;
    SVECTOR point;
    u32 sxy[3];
    u32 fourth;
    u_long* pEntry;
    u32 next;
    u32 z;
    s32 cue;
    int i;

    do {
        if (numPrims >= SPRITE_PRIM_LIMIT) {
            break;
        }
        point.vx = Wrap(pRecord->x - cameraX, width);
        point.vy = pRecord->y;
        point.vz = -Wrap(pRecord->z - cameraZ, depth);

        // camera space position = view rotation * point + view translation
        LoadRotation(&pScratch->view);
        GteWriteData(GTE_VXY0, (u16)point.vx | (u32)(u16)point.vy << 16);
        GteWriteData(GTE_VZ0, (u16)point.vz);
        GteCommand(GTE_CMD_MVMVA_RT_V0);
        LoadRotation(&pScratch->billboard);
        for (i = 0; i < 3; i++) {
            GteWriteControl(GTE_TR + i, GteReadData(GTE_MAC1 + i) + (u32)pScratch->view.t[i]);
        }

        for (i = 0; i < 3; i++) {
            GteLoadVertex(i, &pScratch->corners[i]);
        }
        GteCommand(GTE_CMD_RTPT);
        if ((s32)GteReadControl(GTE_FLAG) < 0) {
            continue;
        }
        for (i = 0; i < 3; i++) {
            sxy[i] = GteReadData(GTE_SXY0 + i);
        }
        z = GteReadData(GTE_SZ3);
        if (!AnyOnScreen(sxy) || z >= SPRITE_MAX_DEPTH) {
            continue;
        }

        GteLoadVertex(0, &pScratch->corners[3]);
        GteCommand(GTE_CMD_RTPS);
        fourth = GteReadData(GTE_SXY2);
        cue = GteReadData(GTE_IR0);
        if ((u32)cue > SPRITE_MAX_CUE) {
            cue = SPRITE_MAX_CUE;
        }
        pEntry = &pOt[z >> SPRITE_DEPTH_SHIFT];
        next = *pEntry;
        *(u32*)&pPrim->x0 = sxy[0];
        *(u32*)&pPrim->x1 = sxy[1];
        *(u32*)&pPrim->x2 = sxy[2];
        *(u32*)&pPrim->x3 = fourth;
        *pEntry = PortLinkAddress(pPrim);
        *(u32*)pPrim = next | SPRITE_TAG_LENGTH;
        pPrim->clut = pScratch->cluts[cue >> 8];
        pPrim++;
        numPrims++;
    } while (pRecord++, --count != 0);
    g_WorldMapSpritePrimWriteIndex = numPrims;
}
