#include "common.h"
#include "psyq/libgte.h"

typedef struct {
    /* 0x00 */ undefined32 unk00;
    /* 0x04 */ s16 command;
    /* 0x06 */ u16 unk06;
    /* 0x08 */ undefined32 unk08[6]; // 0x08..0x1F
    /* 0x20 */ s16 state;
    /* 0x22 */ u16 stateTimer;
    /* 0x24 */ undefined32 unk24;
    /* 0x28 */ s32 x;
    /* 0x2C */ s32 y;
    /* 0x30 */ s32 z;
    /* 0x34 */ undefined32 unk34;
    /* 0x38 */ s32 dirX;
    /* 0x3C */ s32 dirY;
    /* 0x40 */ s32 dirZ;
    /* 0x44 */ undefined32 unk44;
    /* 0x48 */ undefined32 unk48;
    /* 0x4C */ undefined32 unk4C;
    /* 0x50 */ int stateIndex; // into the per-state tables; other map modes reuse these four words
    /* 0x54 */ u16 *pStateIds;
    /* 0x58 */ u16 *pStateFrames;
    /* 0x5C */ s32 scale;
    /* 0x60 */ s32 unk60[7]; // 0x60..0x7B
    /* 0x7C */ s32 unk7C;
} WorldMapActor; // Size: 0x80

typedef struct {
    /* 0x00 */ u8 unk0[0x14];
    /* 0x14 */ u16 sedId;
} SoundSedsBank; // Size: unknown, only +0x14 is read

extern WorldMapActor *g_WorldMapSlots;
extern u16 g_WorldMapScriptStateIds[];
extern u16 g_WorldMapScriptStateFrames[];
extern SoundSedsBank *g_MenuSedsFile;
extern s32 g_WorldMapTpageAbr;
extern s32 g_WorldMapDrawMode;
extern s32 g_WorldMapLoopActive;
extern s32 g_WorldMapAreaMode;
extern void WorldMapStartSlot(s32, s32);
extern void SoundPlaySoundEffectOnFreePair(s32);
extern u32 g_WorldMapRotationMatrixValid;
// x/y/z vectors; the camera rotation is the pitch/yaw/roll triple at 0x8009BD38
extern VECTOR g_WorldMapPlayerPosition;
extern VECTOR g_WorldMapCameraTarget;
extern VECTOR g_WorldMapScrollTarget __asm__("g_WorldMapScrollTargetX");
extern u32 g_WorldMapFadeLevel;
extern SVECTOR g_WorldMapCameraRot[];
extern s32 g_WorldMapCameraHeight;
extern SVECTOR g_WorldMapPathFrame[];
extern int rand(void);
extern void WorldMapBuildPathFrame(void *, void *, s32, void *);

/* This unit exists to hold this function's 65-word jump table: the table must sit
   at overlay 0x6F0, and misc6's .rodata starts at 0x29C, so there it would land at
   object offset 0x454 (4 mod 8), which cc1's hardcoded `.align 3` cannot emit.
   misc6_b's .rodata starts at 0x6F0 (8-aligned), so the table is at offset 0. The
   explicit `case 0:` is what keeps the table's slot 0: without it gcc folds the
   index to `state - 1` and emits 64 entries. */
int WorldMapUpdateSlotActorScriptState(int index) {
    WorldMapActor *pActor = &g_WorldMapSlots[index];

    switch (pActor->state) {
    case 1:
        pActor->stateTimer = pActor->stateTimer - 1;
        if ((s16)pActor->stateTimer < 0) {
            pActor->state = g_WorldMapScriptStateIds[pActor->stateIndex];
            pActor->stateTimer = g_WorldMapScriptStateFrames[pActor->stateIndex];
            pActor->stateIndex = pActor->stateIndex + 1;
        }
        break;
    case 2:
        WorldMapStartSlot(3, 1);
        pActor->state = 1;
        break;
    case 3:
        WorldMapStartSlot(2, 2);
        pActor->state = 1;
        break;
    case 4:
        WorldMapStartSlot(0, 0xD);
        g_WorldMapTpageAbr = 1;
        g_WorldMapDrawMode = 0x80;
        pActor->state = 1;
        break;
    case 5:
        WorldMapStartSlot(0, 0xC);
        WorldMapStartSlot(4, 1);
        g_WorldMapTpageAbr = 1;
        g_WorldMapDrawMode = 0x80;
        pActor->state = 1;
        break;
    case 6:
        WorldMapStartSlot(2, 3);
        pActor->state = 1;
        break;
    case 7:
        WorldMapStartSlot(0, 0xD);
        g_WorldMapTpageAbr = 2;
        g_WorldMapDrawMode = 4;
        pActor->state = 1;
        break;
    case 8:
        SoundPlaySoundEffectOnFreePair((g_MenuSedsFile->sedId << 16) | 0x16);
        SoundPlaySoundEffectOnFreePair((g_MenuSedsFile->sedId << 16) | 0x17);
        SoundPlaySoundEffectOnFreePair((g_MenuSedsFile->sedId << 16) | 0x18);
        pActor->state = 1;
        break;
    case 0x40:
        g_WorldMapLoopActive = 0;
        g_WorldMapAreaMode = 0;
        pActor->state = 0;
        break;
    case 0:
    default:
        break;
    }
    return 1;
}
int WorldMapInitCameraTargetsAtPlayerPosition(int index) {
    WorldMapActor *pActor = &g_WorldMapSlots[index];

    g_WorldMapRotationMatrixValid = 0;
    pActor->unk7C = 0x1000;
    g_WorldMapFadeLevel = 0x78;
    g_WorldMapScrollTarget.vx = g_WorldMapCameraTarget.vx = g_WorldMapPlayerPosition.vx;
    g_WorldMapScrollTarget.vy = g_WorldMapCameraTarget.vy = g_WorldMapPlayerPosition.vy;
    g_WorldMapScrollTarget.vz = g_WorldMapCameraTarget.vz = g_WorldMapPlayerPosition.vz;
    pActor->command = 1;
    pActor->state = 0;
    return 1;
}
/* The rand tail needs its own short-lived local (`nRand`, not the shared
   `nValue`): reusing the function-wide nValue gave a 3-register rotation
   that sat at 99.69% through three rounds and two permuter runs, while a
   fresh local makes the tail allocnos come out in retail's order ($a1
   value, $a3 D_8009BD42 base, $a2 scratch reload). */
int WorldMapUpdateCameraSlot(int index) {
    u8 *pScratch = (u8 *)PSX_SCRATCH;
    WorldMapActor *pActor = &g_WorldMapSlots[index];
    s32 nValue;
    s32 nDelta;
    s32 nRand;

    switch (pActor->command) {
    case 1:
        pActor->state = 1;
        pActor->command = 0;
        g_WorldMapCameraRot->vx = 0x10;
        g_WorldMapCameraRot->vy = 0x8E0;
        g_WorldMapCameraRot->vz = 0;
        pActor->stateIndex = 0x800000;
        pActor->pStateIds = pActor->pStateFrames = (void *)(g_WorldMapCameraRot->vx << 12);
        g_WorldMapCameraHeight = 0x800000;
        pActor->scale = pActor->unk60[0] = g_WorldMapCameraRot->vy << 12;
        break;
    case 2:
        pActor->state = 2;
        pActor->command = 0;
        pActor->unk7C = 0x8000;
        break;
    case 3:
        pActor->state = 3;
        pActor->command = 0;
        pActor->unk7C = 0x80000;
        break;
    }
    if (g_WorldMapRotationMatrixValid == 0) {
        WorldMapBuildPathFrame(g_WorldMapPathFrame, &g_WorldMapCameraTarget, g_WorldMapCameraHeight, g_WorldMapCameraRot);
    }
    switch (pActor->state) {
    case 1:
        nDelta = (pActor->stateIndex = pActor->stateIndex - 0x10000);
        if (nDelta <= 0x2FFFFF) {
            pActor->stateIndex = 0x300000;
        }
        nDelta = pActor->stateIndex - g_WorldMapCameraHeight;
        if (nDelta != 0) {
            g_WorldMapCameraHeight += nDelta >> 5;
        }
        nDelta = (s32)pActor->pStateIds - 0x4000;
        pActor->pStateIds = (void *)nDelta;
        if (nDelta < -0x100000) {
            pActor->pStateIds = (void *)-0x100000;
        }
        nDelta = (s32)pActor->pStateIds - (s32)pActor->pStateFrames;
        if (nDelta != 0) {
            nValue = (s32)(pActor->pStateFrames = (void *)((s32)pActor->pStateFrames + (nDelta >> 4)));
            g_WorldMapCameraRot->vx = nValue >> 12;
        }
        nDelta = (pActor->scale = pActor->scale - 0x10000);
        if (nDelta <= 0x2DFFFF) {
            pActor->scale = 0x2E0000;
        }
        nDelta = pActor->scale - pActor->unk60[0];
        if (nDelta != 0) {
            nValue = (pActor->unk60[0] = pActor->unk60[0] + (nDelta >> 5));
            g_WorldMapCameraRot->vy = nValue >> 12;
        }
        break;
    case 0:
        break;
    case 2:
        break;
    case 3:
        pActor->unk7C -= 0x4000;
        if (pActor->unk7C < 0x1000) {
            pActor->unk7C = 0x1000;
            pActor->state = 0;
        }
        break;
    }
    nRand = rand() % (pActor->unk7C >> 12);
    nRand -= pActor->unk7C >> 13;
    *(s16 *)(0xA2 + pScratch) = (s16)nRand;
    g_WorldMapPathFrame[0].vy += nRand;
    g_WorldMapPathFrame[1].vy += *(u16 *)(0xA2 + pScratch);
    return 1;
}
