#include "common.h"

// Same value as include/battle/actor.h's BATTLE_ACTOR_SLOT_COUNT; duplicated here
// because this unit does not include that header.
#include "system/memory.h"
#include "psyq/libgte.h"
#include "field/actor.h"
#include "psyq/libetc.h"
#include "psyq/libsn.h"
#include "system/temp_stack.h"
#include "battle/sprite.h"
#include "battle/state.h"

extern void BattleQueueActorCommand(u16 arg0, u16 arg1, void *arg2);

// The number sprite BattleCreateNumberSpriteTask builds: how many frames it lives.
#define BATTLE_NUMBER_SPRITE_LIFETIME 32
// Per-frame step SpriteColorAddClamp is handed while a sprite fades out.
#define BATTLE_SPRITE_FADE_COLOR_STEP (-4)
// One bit per actor slot in the slot mask, matching the 11-entry per-slot tables.

// One battle sprite: the transform steps at 0x40..0x48 that BattleStepActorFadeOut
// advances, the clip colour at 0x68..0x6A, the model parts at 0x74/0x7C and the
// direction/target pair at 0xA0..0xA4 that BattleAngleToTarget measures. Every
// function in this unit drives one of these.
typedef struct {
    /* 0x00 */ u8 unk0[0x2];
    /* 0x02 */ s16 x; // the point BattleAngleToPoint/SpriteComputeAngleFromPoints measures from
    /* 0x04 */ u8 unk4[0x6];
    /* 0x0A */ s16 z;
    /* 0x0C */ void (*pCallback)(); // called with this record when countdown reaches 0
    /* 0x10 */ u8 unk10[0x2C];
    /* 0x3C */ u16 rotZ; // z angle RotMatrix is given; rotZStep is added to it every frame
    /* 0x3E */ u8 unk3E[0x2];
    /* 0x40 */ s32 scaleX; // the vector BattleRenderSpriteBody passes to ScaleMatrix
    /* 0x44 */ s32 scaleY;
    /* 0x48 */ s32 scaleZ;
    /* 0x4C */ u8 unk4C[0x14];
    /* 0x60 */ s32 countdown; // decremented every frame; the callback fires on the frame it hits 0
    /* 0x64 */ u16 rotZStep;
    /* 0x66 */ u8 unk66[0x2];
    /* 0x68 */ u8 colorR; // clip colour, clamped by SpriteColorAddClamp as the record fades out
    /* 0x69 */ u8 colorG;
    /* 0x6A */ u8 colorB;
    /* 0x6B */ u8 unk6B[0x9];
    /* 0x74 */ void *pTargetSprite; // the sprite this one is pointed at
    /* 0x78 */ u8 unk78[0x4];
    /* 0x7C */ s32 *pArchiveEntryIndex; // the entry id BattleLoadActorArchiveFile loads
    /* 0x80 */ u8 unk80[0x20];
    /* 0xA0 */ u16 targetX; // the point BattleAngleToTarget measures from x/z
    /* 0xA2 */ u16 targetY; // the target's vertical: BattleSetActorTargetFromPathPosition zeroes it for a ground target, so the 2D angle ignores it
    /* 0xA4 */ u16 targetZ;
    /* 0xA6 */ u8 unkA6[0x2];
    /* 0xA8 */ u32 flags_0xA8; // the flag word SpriteData (include/field/actor.h) and every battle unit spell flags_0xA8; this unit shifts out its top two bits as the sprite's animation direction
    // BattleCollectRowActorsAndLinkTarget reads byte 3 as a signed byte (\`lb 0xAF\`), so the 0xAC word and
    // the 0xAF byte are one storage read at two widths.
    /* 0xAC */ union {
        /* 0xAC */ u32 word;
        /* 0xAC */ u8 bytes[0x4];
        /* 0xAC */ s_char sbytes[0x4];
    } flags;
    /* 0xB0 */ s8 animId; // animation id SpritePlayAnimation is handed
} BattleActorSprite; // Size: 0xB4

typedef struct {
    /* 0x00 */ u8 unk0[0x4];
    /* 0x04 */ BattleActorSprite *pCurSprite;
    /* 0x08 */ void (*pUpdate)(); // the state machine's body; the frame loop calls through it
    /* 0x0C */ u8 unkC[0x10];
    /* 0x1C */ s32 stateStep;
    /* 0x20 */ s32 initialActorIndex; // saved at battle start; the init hands it to BattleSetCurrentActorSprite again
    /* 0x24 */ s32 actorIndex;
    /* 0x28 */ u32 partKey;
    /* 0x2C */ s32 pathIndex; // cursor into the target-position list at g_BattleStateWork + 0xA3C
    /* 0x30 */ s32 unk30;
    /* 0x34 */ s32 timer; // BattleIncrementStateTimer raises it, BattleUpdateStateStep counts it down once a frame
    /* 0x38 */ u8 unk38[0x8];
    /* 0x40 */ s32 savedActorSlot; // the slot BattleLoadActorSlotAnimation reloads when the battle ends
    /* 0x44 */ s32 targetDistance; // measured by BattleFaceTargetAndMeasureDistance
    /* 0x48 */ u8 actionDone; // set when the current step's action has finished; state 4 waits on it
    /* 0x49 */ u8 pendingStep; // stateStep copied by BattleApplyStateStep, run once and cleared
    /* 0x4A */ u8 commandUnhandled; // set by BattleRunGearCommandRow's unknown-command arm, read and cleared by its next dispatch; the init clears it
    /* 0x4B */ u8 pad4B;
    /* 0x4C */ BattleActorSprite *pTargetSprite; // the actor BattleActorSnapToTargetAndFace is aimed at
} BattleMisc33State; // Size: 0x50

extern BattleMisc33State *g_BattleState;
extern s32 g_BattleCommandRowIndex;

// A 0x48-byte row of the per-battle actor table that g_BattleStateWork + 0x108 starts;
// misc25 indexes the same rows as g_BattleActorCommandIds[g_BattleCommandRowIndex - 1].
typedef struct {
    /* 0x00 */ u8 unk0[0x2F];
    /* 0x2F */ u8 messageStringId; // 0xF7: queued but not dispatched yet, 0xFF: end of the queue (misc24 BattleGetQueuedCommandCode)
    /* 0x30 */ u8 unk30[0x16];
    /* 0x46 */ u16 slotMask;
} BattleActorRow; // Size: 0x48

extern BattleActorSprite *g_BattleActorList[];
extern u8 g_BattleBlockingEffectActive;
extern s16 g_BattleDigitTextureIds[];
extern s32 g_BattleColorMode;
extern u8 *g_BattleSpriteArchive;
extern s16 g_BattleActorSlotMask;
extern s16 g_BattleActorListCount;
extern s32 BattleCollectMaskedSlotActors(u16 mask, void **pOut, s32 arg2);
extern void BattleUpdateStateStep();
extern s32 D_800C3E20;
extern u16 g_BattleSlotBitMask;
extern u8 g_BattleSedsLoaded;
extern u8 g_BattleHexDigitTable[];
extern u32 g_BattleDecimalDivisors[];
extern u8 g_FlagTimerWorkListAdds;
extern s32 g_NumFlaggedTimerWorkListEntries;


extern s16 SpriteComputeAngleFromPoints(DVECTOR, DVECTOR);
extern s32 BattleLoadArchiveChunks(s32);
extern s32 BattleComputeVectorDistance2D(DVECTOR vec0, DVECTOR vec1);
extern void SpriteSetDirection(BattleActorSprite *p, s16 arg1);
extern void func_800223B0(SpriteData* pSpriteData, s32 animId);
extern void SpritePlayAnimation(BattleActorSprite *p, s32 arg1);

// One 0x18-byte part of a battle sprite: the record ResourceHelperGetSpriteList
// converts a menu dirent into, with its width/height at 0x6/0x7.
typedef struct {
    /* 0x00 */ u16 x;
    /* 0x02 */ u16 y;
    /* 0x04 */ u8 u;
    /* 0x05 */ u8 v;
    /* 0x06 */ u8 width;
    /* 0x07 */ u8 height;
    /* 0x08 */ u8 unk8[0x2];
    /* 0x0A */ u16 texPage; // the texture page BattleDrawSpritePartQuad copies into the primitive's tpage
    /* 0x0C */ u16 clutID; // and the clut id it copies into the primitive's clut
    /* 0x0E */ u8 unkE[0xA];
} BattleSpritePart; // Size: 0x18

// What WorkListsAddTasks allocates for the fade-out task (0x130 bytes) and what
// BattleRenderSpriteBody draws: a rotation at 0x38, the scale steps at 0x40 that
// BattleStepActorFadeOut advances, the clip colour at 0x68, and the part list at
// 0x70 whose count is at 0x6C.
typedef struct {
    /* 0x00 */ u8 unk0[0x38];
    /* 0x38 */ SVECTOR rot;
    /* 0x40 */ VECTOR scale;
    /* 0x50 */ u8 unk50[0x10];
    /* 0x60 */ s32 countdown;
    /* 0x64 */ s32 rotZStep;
    // Set up one channel at a time, but drawn as the whole prim colour word.
    /* 0x68 */ union {
        /* 0x68 */ u32 word;
        /* 0x68 */ struct {
            /* 0x68 */ u8 red;
            /* 0x69 */ u8 green;
            /* 0x6A */ u8 blue;
            /* 0x6B */ u8 code; // the packet's POLY_FT4 code; 0x2E is a textured quad with setSemiTrans
        } channels;
    } color;
    /* 0x6C */ s32 partCount;
    /* 0x70 */ BattleSpritePart parts[8];
} BattleSpriteBody; // Size: 0x130

// The work-list entry the frame loop passes to each callback: +4 is the data block
// WorkListsAddTasks allocated for the task.
typedef struct {
    /* 0x00 */ u8 unk0[0x4];
    /* 0x04 */ BattleSpriteBody *pBody;
} BattleSpriteBodyTask; // Size: 0x8

extern BattleSpriteBody *WorkListsAddTasks(s32 allocSize, void *pData, void *pTimerCallback,
                                          void *pWorkCallback, void *pOnFreeCallback);
extern s32 BattleWriteDecimalDigits(s32 value, u8 *pBuf, s32 n, u8 started, s32 base);
extern s32 ResourceHelperGetSpriteList(u8 *pDir, u32 index, BattleSpritePart *pOut, s16 x, s16 y);
extern void BattleAttachEffectSprite(BattleActorSprite *p, s32 arg1, s32 arg2);
extern void BattleFreeNumberSpriteTaskIfActive(void);
extern void BattleRunFrame(void);
extern s32 BattleGetPendingTaskCount(void);
extern void BattleRemoveSedsEntries(s32);
extern void BattleUnloadActorArchive();
extern int ArchiveSetIndex(int directoryIndex, int entryIndex);
extern int ArchiveDecodeAlignedSize(u32 entryIndex);
extern s32 ArchiveReadFileToBuffer(s32 index, u8* pBuffer, u32 arg2, u32 flags);
extern void *g_BattleActorArchiveBuffer;
extern u32 g_BattleActorArchivePartKey;

void BattleStepActorFadeOut(BattleActorSprite *pTask) {
    pTask->rotZ = pTask->rotZ + pTask->rotZStep;
    pTask->scaleX += 0x330;
    pTask->scaleY += 0x330;
    pTask->scaleZ += 0x330;
    pTask->colorR = SpriteColorAddClamp(pTask->colorR, BATTLE_SPRITE_FADE_COLOR_STEP);
    pTask->colorG = SpriteColorAddClamp(pTask->colorG, BATTLE_SPRITE_FADE_COLOR_STEP);
    pTask->colorB = SpriteColorAddClamp(pTask->colorB, BATTLE_SPRITE_FADE_COLOR_STEP);
    if (--pTask->countdown == 0) {
        pTask->pCallback(pTask);
    }
}
// The GTE geom-output block g_BattleGeomMatrix doubles as a matrix: CompMatrix writes
// into it and its t[2] word is the geom screen offset (misc32 reads the same
// 0x1C word as D_800C377C).
typedef struct {
    /* 0x00 */ u8 unk0[0x1C];
    /* 0x1C */ s32 geomScreen;
} BattleGeomMatrix; // Size: 0x20

extern BattleGeomMatrix g_BattleGeomMatrix;
extern void BattleDrawSpritePartQuad(BattleSpritePart *pPart, u32 color);

void BattleRenderSpriteBody(BattleSpriteBodyTask *pTask) {
    BattleSpriteBody *pBody;
    BattleSpritePart *pPart;
    MATRIX mtx;
    SVECTOR padVec; // unused: reproduces retail's 0x80 frame
    SVEC vec;
    VECTOR sxy;
    VECTOR scale;
    s32 ofx;
    s32 ofy;
    s32 i;
    s32 j;

    pBody = pTask->pBody;
    ReadGeomOffset(&ofx, &ofy);
    sxy.vx = (0xA0 - ofx) * 2;
    sxy.vy = (0x46 - ofy) * 2;
    sxy.vz = ReadGeomScreen();
    g_BattleGeomMatrix.geomScreen = ReadGeomScreen();
    SpriteCopySVec(&vec, (SVEC *)&pBody->rot);
    scale.vx = pBody->scale.vx;
    scale.vy = pBody->scale.vy;
    scale.vz = pBody->scale.vz;
    for (i = 0; i != 6; i++) {
        RotMatrix((SVECTOR *)&vec, &mtx);
        TransMatrix(&mtx, &sxy);
        CompMatrix((MATRIX *)&g_BattleGeomMatrix, &mtx, &mtx);
        ScaleMatrix(&mtx, &scale);
        SetRotMatrix(&mtx);
        SetTransMatrix(&mtx);
        j = 0;
        pPart = pBody->parts;
        while (j != pBody->partCount) {
            BattleDrawSpritePartQuad(pPart, pBody->color.word);
            j++;
            pPart++;
        }
        vec.z -= 5;
        scale.vx -= 0x330;
        scale.vy -= 0x330;
        scale.vz -= 0x330;
    }
}
void BattleCreateNumberSpriteTask(s32 value) {
    BattleSpriteBody *pBody;
    u8 digits[6];
    s32 i;
    s32 mode;
    s32 step;
    s32 tex;

    pBody = WorkListsAddTasks(sizeof(BattleSpriteBody), NULL, BattleStepActorFadeOut, BattleRenderSpriteBody, NULL);
    step = ((rand() & 3) - 2) * 8;
    pBody->rotZStep = -step;
    if (pBody->rotZStep == 0) {
        pBody->rotZStep = 6;
    }
    pBody->countdown = BATTLE_NUMBER_SPRITE_LIFETIME;
    pBody->color.channels.code = 0x2E;
    pBody->scale.vx = 0x2000;
    pBody->scale.vy = 0x2000;
    pBody->scale.vz = 0x2000;
    mode = g_BattleColorMode;
    pBody->partCount = 0;
    pBody->rot.vx = 0;
    pBody->rot.vy = 0;
    pBody->rot.vz = 0;
    switch (mode) {
    case 0xB:
        pBody->color.channels.red = 0;
        pBody->color.channels.green = 0;
        pBody->color.channels.blue = 0x80;
        break;
    case 3:
        pBody->color.channels.red = 0x80;
        pBody->color.channels.green = 0;
        pBody->color.channels.blue = 0x80;
        break;
    case 2:
        pBody->color.channels.red = 0;
        pBody->color.channels.green = 0x80;
        pBody->color.channels.blue = 0;
        break;
    default:
        pBody->color.channels.red = 0x80;
        pBody->color.channels.green = 0x80;
        pBody->color.channels.blue = 0x80;
        break;
    }
    BattleWriteDecimalDigits(value, digits, sizeof(digits) - 1, 0, 0);
    tex = g_BattleDigitTextureIds[digits[0]];
    pBody->partCount = 0;
    i = 0;
    while (i != digits[0]) {
        pBody->partCount += ResourceHelperGetSpriteList(g_BattleSpriteArchive, digits[i + 1] + 0x72,
                                                        &pBody->parts[pBody->partCount], tex, -8);
        i++;
        tex += 10;
    }
    if (pBody->partCount != 0) {
        for (i = 0; i != pBody->partCount; i++) {
            pBody->parts[i].width--;
            pBody->parts[i].height--;
        }
    }
}
void BattleShowActorAmounts(s32 index, s32 amount0, s32 amount1, s32 amount2) {
    BattleActorSprite *pSprite;
    BattleMisc33State *pState;
    BattleStateWork *pWork;
    s32 savedAnimId;

    g_NumFlaggedTimerWorkListEntries = 0;
    g_FlagTimerWorkListAdds = 1;
    pWork = &g_BattleStateWork;
    pSprite = (BattleActorSprite *)pWork->slotSprites[index];
    g_BattleBlockingEffectActive = 1;
    if (pSprite != NULL) {
        savedAnimId = pSprite->flags.sbytes[3];
        SpritePlayAnimation(pSprite, 0xA);
        pState = g_BattleState;
        g_BattleState = (BattleMisc33State *)1;
        if (amount0 != 0) {
            BattleAttachEffectSprite(pSprite, amount0, 0);
        }
        if (amount1 != 0) {
            BattleAttachEffectSprite(pSprite, amount1, 1);
        }
        if (amount2 != 0) {
            BattleAttachEffectSprite(pSprite, amount2, 0xA);
        }
        g_BattleState = pState;
        while (BattleGetPendingTaskCount() != 0) {
            BattleRunFrame();
        }
        if (pSprite->flags.sbytes[3] == 0xA) {
            while (pSprite->flags.sbytes[3] == 0xA) {
                BattleRunFrame();
            }
        }
        SpritePlayAnimation(pSprite, savedAnimId);
    }
    g_BattleBlockingEffectActive = 0;
    BattleFreeNumberSpriteTaskIfActive();
    g_NumFlaggedTimerWorkListEntries = 0;
    g_FlagTimerWorkListAdds = 0;
}
void BattleWriteHexDigits(s32 value, u8 *pBuf, s32 n, s32 base) {
    s32 i;

    for (i = 0; i != n; i++) {
        s32 last = n - 1;

        pBuf[i + 1] = g_BattleHexDigitTable[(value >> ((last - i) * 4)) & 0xF] + base;
    }
    pBuf[0] = n;
}
// Writes value as decimal digits into pBuf: pBuf[0] receives the number of
// characters written and pBuf[1..] hold the digits (a leading '-' for a negative
// value). n is the number of leading places leading zeros are suppressed in, so
// the widest field is n + 1 characters; started != 0 keeps those leading zeros,
// and base is added to every digit. Returns the number of characters written.
// g_BattleDecimalDivisors holds the decimal place divisors, 10^1 through 10^9.
s32 BattleWriteDecimalDigits(s32 value, u8 *pBuf, s32 n, u8 started, s32 base) {
    u8 *pDst;
    u8 digit;
    s32 count;
    u32 *pPlace;
    u32 *pTab;

    count = 0;
    pDst = pBuf + 1;
    if (value < 0) {
        count = 1;
        pBuf[1] = '-';
        pDst = pBuf + 2;
        value = -value;
        n--;
    }
    pPlace = g_BattleDecimalDivisors;
    pTab = pPlace + n;
    for (;;) {
        value = (u32)value % *pTab;
        if (n == 0) {
            break;
        }
        pTab--;
        digit = (u32)value / *pTab;
        n--;
        if (digit != 0) {
            started = 1;
        }
        if (started != 0) {
            *pDst = digit + base;
            pDst++;
            count++;
        }
    }
    *pDst = value + base;
    pBuf[0] = count + 1;
    return count + 1;
}
// g_BattleCamera as the frame loop uses it: words BattleRunFrame does not touch, the base
// matrix the frame draws with, and the frame's vsync readings.
typedef struct {
    /* 0x00 */ u8 unk0[0x20];
    /* 0x20 */ MATRIX base;
    /* 0x40 */ s32 updateEnd; // Vsync(1) once the frame's work is queued
    /* 0x44 */ s32 drawEnd; // and again after DrawSync
    /* 0x48 */ s32 startVsync; // Vsync(-1) when the frame began
} BattleFrameTiming; // Size: 0x4C
extern BattleFrameTiming g_BattleCamera;
extern s32 g_BattleFrameDepth;
extern s32 g_DebugTable;
extern u8 D_800CCB94[];
extern u_long *g_GfxCurOT;
extern s32 g_AnimScriptExtraTicks;
extern u16 g_BattleStageFileIndex;
extern u8 g_BattleAllActorTasksDone;
extern void GameCheckAndHandleSoftReset(void);
extern void BattleUpdateCamera(void);
extern void BattleUpdateViewAndDrawScene(void);
extern void GfxSetRenderContext(s32 index);
extern void GfxSetBaseMatrix(MATRIX *pMatrix);
extern void GfxSetCurrentOT(u_long *pOt);
extern void FontDrawLetters(u_long *pOt);
extern void func_80280A9C(void);
extern void BattleUpdateAndDrawActors(MATRIX *pMatrix, void *pList, u_long *pOt, s32 index);
extern void SpriteAnimFrameListFlush(void);
extern void WorkListUpdate(void);
extern void TimerWorkListUpdate(void);
extern void BattleDrawFrameByScreenMode(void);
extern void BattleUpdateFrameByScreenMode(u8 arg0);
extern void GfxFlushImageList(void);
extern void BattleLoadStageActor(s32 index);
extern s32 ArchiveDataSync(void);
extern void BattleWaitAndFreeActorBuffers(void);
extern u16 g_BattleWaitFrameCountdown;
extern int Vsync(s32 mode);
extern void BattleReloadStageFile(void);
extern void BattlePollDebugSlowMotion(void);

void BattleRunFrame(void) {
    BattleFrameBuffer *pBuffer;
    BattleStateWork *pWork;
    s32 i;
    s32 index;

    g_BattleFrameDepth++;
    GameCheckAndHandleSoftReset();
    g_BattleCamera.startVsync = Vsync(-1);
    pWork = &g_BattleStateWork;
    pBuffer = &pWork->buffers[0];
    if (pWork->pBuffer == pBuffer) {
        pBuffer = &pWork->buffers[1];
    }
    pWork->pBuffer = pBuffer;
    pWork->pOt = pBuffer->ot;
    ClearOTagR(pBuffer->ot, 0x1000);
    pWork->bufferIndex = 1 - pWork->bufferIndex;
    if (g_DebugTable != -1) {
        BattlePollDebugSlowMotion();
        pollhost();
        func_80280A9C();
    }
    GfxSetRenderContext(pWork->bufferIndex);
    BattleUpdateCamera();
    BattleUpdateViewAndDrawScene();
    GfxSetBaseMatrix(&g_BattleCamera.base);
    GfxSetCurrentOT(pWork->pOt);
    if (g_DebugTable != -1) {
        FontDrawLetters(pWork->pOt);
    }
    BattleUpdateAndDrawActors(&g_BattleCamera.base, D_800CCB94, g_GfxCurOT, pWork->bufferIndex);
    SetTempStack(SCRATCH_STACK_TOP);
    SpriteAnimFrameListFlush();
    WorkListUpdate();
    TimerWorkListUpdate();
    i = (s16)g_BattleWaitFrameCountdown;
    for (i--; i != -1; i--) {
        BattleUpdateCamera();
        TimerWorkListUpdate();
    }
    ResetTempStack();
    BattleDrawFrameByScreenMode();
    BattleUpdateFrameByScreenMode(0);
    while ((s16)--g_BattleWaitFrameCountdown != -1) {
        BattleUpdateFrameByScreenMode(1);
    }
    g_BattleCamera.updateEnd = Vsync(1);
    DrawSync(0);
    g_BattleCamera.drawEnd = Vsync(1);
    g_BattleWaitFrameCountdown = Vsync(-1) - g_BattleCamera.startVsync - g_AnimScriptExtraTicks;
    if ((s16)g_BattleWaitFrameCountdown < 0) {
        g_BattleWaitFrameCountdown = 0;
    }
    if ((s16)g_BattleWaitFrameCountdown >= 5) {
        g_BattleWaitFrameCountdown = 4;
    }
    g_BattleStateWork.waitFrames = (s16)g_BattleWaitFrameCountdown + g_AnimScriptExtraTicks;
    if (g_AnimScriptExtraTicks != 0) {
        Vsync(g_AnimScriptExtraTicks + 1);
    } else {
        Vsync(0);
    }
    PutDispEnv(&g_BattleStateWork.pBuffer->dispEnv);
    PutDrawEnv(&g_BattleStateWork.pBuffer->drawEnv);
    GfxFlushImageList();
    DrawOTag(&g_BattleStateWork.pBuffer->ot[0xFFF]);
    BattleReloadStageFile();
    if (g_BattleFrameDepth == 1) {
        if (g_BattleState != NULL) {
            g_BattleState->pUpdate(g_BattleState);
        }
        if (g_BattleStageFileIndex != 0) {
            index = g_BattleStageFileIndex;
            g_BattleStageFileIndex = 0;
            BattleLoadStageActor(index);
        }
        if (g_BattleAllActorTasksDone && ArchiveDataSync() == 0) {
            g_BattleAllActorTasksDone = 0;
            BattleWaitAndFreeActorBuffers();
        }
    }
    g_BattleFrameDepth--;
}
extern u8 g_BattleStageFileLoadDone;
extern u8 g_BattleLoadedStageFileId;
extern u8 g_BattleRequestedStageFileId;
extern void BattleWaitArchiveSync(void);
extern int ArchiveGetArchiveOffsetIndices(s32 *pAligned, s32 *pRemainder);

// Reloads the battle backdrop sprite sheet when g_BattleRequestedStageFileId names a different
// sheet than the one g_BattleLoadedStageFileId records; the file goes to the fixed upload buffer.
void BattleReloadStageFile(void) {
    s32 alignedIndex;
    s32 remainder;
    u8 loaded;
    u8 sheet;

    loaded = g_BattleLoadedStageFileId;
    sheet = g_BattleRequestedStageFileId;
    if (loaded != sheet) {
        g_BattleLoadedStageFileId = sheet;
        BattleWaitArchiveSync();
        ArchiveGetArchiveOffsetIndices(&alignedIndex, &remainder);
        ArchiveSetIndex(0xC, 2);
        ArchiveReadFileToBuffer(sheet + 2, (void *)0x801FC000, 0, 0x80);
        BattleWaitArchiveSync();
        ArchiveSetIndex(alignedIndex, remainder);
        DrawSync(0);
        Vsync(0);
        EnterCriticalSection();
        FlushCache();
        ExitCriticalSection();
    }
    g_BattleStageFileLoadDone = 1;
}
extern int ControllerGetButtonState(int controllerIndex);
extern u16 g_BattleFrameStartVsync;

extern u16 g_BattleWaitFrameCountdown;
extern int Vsync(s32 mode);
extern void BattleUpdatePadState(void);

void BattlePollDebugSlowMotion(void) {
    BattleStateWork *pWork;

    BattleUpdatePadState();
    pWork = &g_BattleStateWork;
    if (pWork->padCurrent[0] & PADselect) {
        Vsync(8);
        g_BattleWaitFrameCountdown = 0;
    }
}
void BattleUpdatePadState(void) {
    BattleStateWork *pWork;
    s32 cur;
    u16 prev;
    u16 prev2;

    /* the mask is what makes gcc narrow the call result */
    cur = ControllerGetButtonState(0) & 0xFFFF;
    pWork = &g_BattleStateWork;
    prev = pWork->padCurrent[0];
    pWork->padCurrent[0] = cur;
    pWork->padPressed[0] = ~prev & cur;
    pWork->padReleased[0] = prev & ~cur;

    cur = ControllerGetButtonState(1);
    prev2 = pWork->padCurrent[1];
    pWork->padPressed[1] = ~prev2 & cur;
    pWork->padCurrent[1] = cur;
    pWork->padReleased[1] = pWork->padCurrent[0] & ~cur;

    if (pWork->padCurrent[0] == pWork->padHistory[0].current) {
        return;
    }
    pWork->padHistory[3] = pWork->padHistory[2];
    pWork->padHistory[2] = pWork->padHistory[1];
    pWork->padHistory[1] = pWork->padHistory[0];
    pWork->padHistory[0].current = pWork->padCurrent[0];
    pWork->padHistory[0].pressed = pWork->padPressed[0];
    pWork->padHistory[0].released = pWork->padReleased[0];
    pWork->padHistory[0].vsyncCount = g_BattleFrameStartVsync;
}

void BattleResetStateGlobals(void) {
    D_800C3E20 = 0;
    g_BattleState = NULL;
    g_BattleSlotBitMask = 0;
}
BattleMisc33State *BattleCreateState(void) {
    // retail re-reads g_BattleState once per group of stores; one local for the
    // whole body makes the reloads land in other registers (78.15%).
    BattleMisc33State *pState;
    BattleMisc33State *pPending;
    BattleMisc33State *pTimer;

    g_BattleState = HeapAlloc(sizeof(BattleMisc33State), 0);
    g_BattleState->pUpdate = BattleUpdateStateStep;
    g_BattleCommandRowIndex = 0;
    g_BattleState->commandUnhandled = 0;
    pState = g_BattleState;
    pState->actionDone = 1;
    pState->unk30 = 0;
    pPending = g_BattleState;
    pPending->pendingStep = 0;
    pPending->pathIndex = 1;
    pPending->pCurSprite = NULL;
    pTimer = g_BattleState;
    pTimer->timer = 0;
    BattleSetStateStep(0);
    g_NumFlaggedTimerWorkListEntries = 0;
    g_FlagTimerWorkListAdds = 1;
    return g_BattleState;
}

void BattleDestroyState(void) {
    HeapFree(g_BattleState);
    g_NumFlaggedTimerWorkListEntries = 0;
    g_BattleState = NULL;
    g_FlagTimerWorkListAdds = 0;
}
void BattleQueueActorCommandOnTempStack(s32 slot, s32 mask, s32 command) {
    u8 *pBlock;

    pBlock = HeapAlloc(0x1000, 1);
    SetTempStack(pBlock + 0xF9C);
    BattleQueueActorCommand(slot, mask, (void *)command);
    ResetTempStack();
    HeapFree(pBlock);
}
s32 BattleCollectMaskedSlotActors(u16 mask, void **pOut, s32 pTarget) {
    BattleStateWork *pWork;
    BattleActorSprite *pSprite;
    s32 i;
    s32 count;

    pWork = &g_BattleStateWork;
    i = 0;
    count = 0;
    do {
        if ((mask & 1) != 0) {
            pSprite = (BattleActorSprite *)pWork->slotSprites[i];
            if (pSprite != NULL) {
                pSprite->pTargetSprite = (void *)pTarget;
                pOut[count] = pSprite;
                count++;
            }
        }
        i++;
        mask >>= 1;
    } while (i != BATTLE_ACTOR_SLOT_COUNT);
    pOut[count] = NULL;
    return count;
}
s16 BattleAngleToPoint(BattleActorSprite *pFrom, BattleActorSprite *pTo) {
    DVECTOR vec0;
    DVECTOR vec1;
    s32 fromX;
    s32 fromZ;
    s32 toX;
    s32 toZ;

    fromX = pFrom->x;
    vec0.vx = fromX;
    fromZ = pFrom->z;
    vec0.vy = fromZ;
    toX = pTo->x;
    vec1.vx = toX;
    toZ = pTo->z;
    vec1.vy = toZ;
    return SpriteComputeAngleFromPoints(vec1, vec0);
}
s16 BattleAngleToTarget(BattleActorSprite *pSprite) {
    DVECTOR vec0;
    DVECTOR vec1;
    s32 fromX;
    s32 fromZ;
    s32 toX;
    s32 toZ;

    fromX = pSprite->x;
    vec0.vx = fromX;
    fromZ = pSprite->z;
    vec0.vy = fromZ;
    toX = pSprite->targetX;
    vec1.vx = toX;
    toZ = pSprite->targetZ;
    vec1.vy = toZ;
    return SpriteComputeAngleFromPoints(vec1, vec0);
}
SpriteData *BattleSetCurrentActorSprite(s32 actorIndex) {
    BattleActorSprite *pSprite;
    BattleStateWork *pWork;

    pSprite = g_BattleState->pCurSprite;
    if (pSprite != NULL && g_BattleState->actorIndex != actorIndex) {
        if (g_BattleStateWork.slots[SPRITE_SLOT(pSprite)].flags == 0) {
            SpritePlayAnimation(g_BattleState->pCurSprite, g_BattleState->pCurSprite->animId);
        }
    }
    g_BattleState->actorIndex = actorIndex;
    pWork = &g_BattleStateWork;
    return (SpriteData *)(g_BattleState->pCurSprite = (BattleActorSprite *)pWork->slotSprites[actorIndex]);
}

void BattleSetStateStep(s32 step) {
    g_BattleState->stateStep = step;
}

#define BATTLE_TARGET_POSITION_NONE 0xFFFF

extern void BattleStepActorAlongPath(BattleActorSprite *p, void *pTarget);

// The last state of an actor's walk along the path-position list: while the list has a
// point left it copies that point into the sprite and faces it, and once the list is
// exhausted it aims the sprite at its own position.
void BattleSetActorTargetFromPathPosition(BattleActorSprite *pSprite) {
    s32 posX;
    s32 posZ;
    s32 animId;

    if (g_BattleStateWork.path[g_BattleState->pathIndex].x == BATTLE_TARGET_POSITION_NONE &&
        g_BattleStateWork.path[g_BattleState->pathIndex].z == BATTLE_TARGET_POSITION_NONE) {
        posX = pSprite->x;
        posZ = pSprite->z;
        pSprite->targetY = 0;
        pSprite->targetX = posX;
        pSprite->targetZ = posZ;
        BattleStepActorAlongPath(pSprite, pSprite->pTargetSprite);
    } else {
        pSprite->targetX = g_BattleStateWork.path[g_BattleState->pathIndex].x;
        pSprite->targetZ = g_BattleStateWork.path[g_BattleState->pathIndex].z;
        pSprite->targetY = 0;
        animId = 2;
        if (g_BattleStateWork.path[g_BattleState->pathIndex].isLast != 0) {
            animId = 3;
        }
        BattleFaceTargetAndMeasureDistance(pSprite, animId);
        g_BattleState->pathIndex++;
    }
}
void BattleFaceTargetAndMeasureDistance(BattleActorSprite *pSprite, s32 animId) {
    DVECTOR vec0;
    DVECTOR vec1;
    s32 fromX;
    s32 fromZ;
    s32 toX;
    s32 toZ;

    fromX = pSprite->x;
    vec0.vx = fromX;
    fromZ = pSprite->z;
    vec0.vy = fromZ;
    toX = pSprite->targetX;
    vec1.vx = toX;
    toZ = pSprite->targetZ;
    vec1.vy = toZ;
    g_BattleState->targetDistance = BattleComputeVectorDistance2D(vec0, vec1);
    SpriteSetDirection(pSprite, BattleAngleToTarget(pSprite));
    func_800223B0(pSprite, BattleAngleToTarget(pSprite));
    SpritePlayAnimation(pSprite, animId);
    BattleSetStateStep(6);
}
void BattleLoadActorArchiveFile(BattleActorSprite *pSprite) {
    s32 entry;
    void *pBuffer;

    BattleUnloadActorArchive();
    ArchiveSetIndex(0x2C, 1);
    entry = *pSprite->pArchiveEntryIndex;
    pBuffer = HeapAlloc(ArchiveDecodeAlignedSize(entry), 1);
    ArchiveReadFileToBuffer(entry, pBuffer, 0, 0x80);
    g_BattleActorArchiveBuffer = pBuffer;
    g_BattleActorArchivePartKey = SPRITE_SLOT(pSprite);
}
s32 BattleLoadSoundSeds(void) {
    s32 seds;

    if (g_BattleSedsLoaded == 0) {
        seds = BattleLoadArchiveChunks(g_BattleActorArchiveBuffer);
        g_BattleSedsLoaded = 1;
    }
    return seds;
}
void BattleFreeSoundSeds(void) {
    if (g_BattleSedsLoaded != 0) {
        BattleRemoveSedsEntries(g_BattleActorArchiveBuffer);
        g_BattleSedsLoaded = 0;
    }
}

void BattleCollectRowActorsAndLinkTarget(BattleActorSprite *pSprite) {
    BattleActorSprite *pTarget;
    BattleStateWork *pWork;
    s32 slot;

    pWork = &g_BattleStateWork;
    g_BattleActorSlotMask = pWork->commands[g_BattleCommandRowIndex].slotMask;
    g_BattleActorListCount = BattleCollectMaskedSlotActors(pWork->commands[g_BattleCommandRowIndex].slotMask, (void **)g_BattleActorList, (s32)pSprite);
    if (g_BattleActorListCount == 0) {
        g_BattleActorList[0] = pSprite;
    }
    pTarget = g_BattleActorList[0];
    pSprite->pTargetSprite = pTarget;
    pTarget->pTargetSprite = pSprite;
    slot = SPRITE_SLOT(pTarget);
    g_BattleState->pTargetSprite = g_BattleActorList[0];
    g_BattleState->partKey = slot;
    func_800223B0(pSprite, BattleAngleToPoint(pSprite, pSprite->pTargetSprite));
    if (pTarget->flags.sbytes[3] != 0x15) {
        func_800223B0(pTarget, BattleAngleToPoint(pSprite->pTargetSprite, pSprite));
    }
}
