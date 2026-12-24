#ifndef _XENO_BATTLE_EVENT_H
#define _XENO_BATTLE_EVENT_H

// The battle_event overlay: a script VM for the battle's scripted scenes, private to the overlay.
// Its state is g_BattlePrimPool, whose records are up to 16 event actors.

#include "common.h"
#include "battle/actor.h"
#include "battle/battle_work.h"
#include "battle/state.h"
#include "system/animation.h"
#include "system/archive.h"
#include "system/sound.h"
#include "system/sprite.h"
#include "system/string.h"

// The 16-bit operand at p[0], p[1] of a script.
#define BATTLE_EVENT_WORD(p) ((p)[0] + ((p)[1] << 8))
// Set in an operand that is a value rather than a variable, in the commands that take either.
#define BATTLE_EVENT_LITERAL_FLAG 0x8000
// The script variable whose byte address is that operand.
#define BATTLE_EVENT_VAR(p) (g_BattlePrimPool->workWords[(((p)[1] << 8) | (p)[0]) >> 1])
// priorities[] of a level with no script on it.
#define BATTLE_EVENT_LEVEL_FREE 0xFF
// scripts[] and waitScript with no script.
#define BATTLE_EVENT_SCRIPT_NONE 0xFF
// scriptOffsets[] of a level with no script on it.
#define BATTLE_EVENT_OFFSET_NONE 0xFFFF
// A request's last operand: the script in the low bits, its priority above them.
#define BATTLE_EVENT_REQUEST_SCRIPT_MASK 0x1F
#define BATTLE_EVENT_REQUEST_PRIORITY_SHIFT 5
// speaker when no character is speaking.
#define BATTLE_EVENT_SPEAKER_NONE 0xFF
// orderMode that moves the actor to the front of runOrder[].
#define BATTLE_EVENT_ORDER_FIRST 0xFE
// The most commands one actor runs before the next has its turn.
#define BATTLE_EVENT_COMMANDS_PER_TURN 4
// The volume music starts at when the script does not mute it.
#define BATTLE_EVENT_MUSIC_VOLUME 0x7F

#define BATTLE_EVENT_ACTOR_SCRIPT_COUNT 8

// The scripts of one event actor, as offsets into the code after the last actor.
typedef struct {
    /* 0x0 */ u16 scriptOffsets[BATTLE_EVENT_ACTOR_SCRIPT_COUNT];
} BattleEventActorScripts; // Size: 0x10

// The archive file holding each encounter's event: per event an event file and its string bank,
// both compressed.
typedef struct {
    /* 0x0 */ u32 count;
    /* 0x4 */ struct {
        void* pData;
        void* pStrings;
    } events[1];
} BattleEventPack;

// Where actors[] starts in the event file.
#define BATTLE_EVENT_ACTORS_OFFSET 0x44
// The event file.
typedef struct {
    /* 0x00 */ u8 unk0[0x40];
    /* 0x40 */ u32 actorCount;
    /* 0x44 */ BattleEventActorScripts actors[1];
} BattleEventData;

// The low bits of a comparison opcode's last operand.
#define BATTLE_EVENT_COMPARE_MASK 0xF
enum {
    BATTLE_EVENT_COMPARE_EQUAL,
    BATTLE_EVENT_COMPARE_NOT_EQUAL,
    BATTLE_EVENT_COMPARE_GREATER,
    BATTLE_EVENT_COMPARE_LESS,
    BATTLE_EVENT_COMPARE_GREATER_EQUAL,
    BATTLE_EVENT_COMPARE_LESS_EQUAL,
    BATTLE_EVENT_COMPARE_AND,
    BATTLE_EVENT_COMPARE_DIFFERENT,
    BATTLE_EVENT_COMPARE_OR,
    BATTLE_EVENT_COMPARE_HAS_SLOT,
    BATTLE_EVENT_COMPARE_LACKS_SLOT
};

// The file BattleEventDrawPortrait loads for portrait p (archive 4), and its mirrored form.
#define BATTLE_EVENT_PORTRAIT_FIRST_FILE 0x46
// Portraits are drawn this many pixels square, inside the message window's left edge
// (or, mirrored, its right edge).
#define BATTLE_EVENT_PORTRAIT_SIZE 0x40
// Where a loaded portrait's CLUT row and pixels go in VRAM.
#define BATTLE_EVENT_PORTRAIT_CLUT_Y 0x1D0
#define BATTLE_EVENT_PORTRAIT_VRAM_X 0x3C0
#define BATTLE_EVENT_PORTRAIT_VRAM_Y 0x100

// The most rows of text a message window has room for.
#define BATTLE_EVENT_TEXT_MAX_ROWS 4
// The message cursor's animation: sprite packages FIRST_SPRITE + frame, counting down from the last.
#define BATTLE_EVENT_CURSOR_FIRST_SPRITE 0xE0
#define BATTLE_EVENT_CURSOR_LAST_FRAME 4

// Message window flags.
#define BATTLE_EVENT_TEXT_MIRRORED 0x1    // the portrait is mirrored and on the right
#define BATTLE_EVENT_TEXT_NO_PORTRAIT 0x2
#define BATTLE_EVENT_TEXT_BOTTOM 0x4      // at the default height, use the bottom of the screen
#define BATTLE_EVENT_TEXT_NO_WINDOW 0x8
#define BATTLE_EVENT_TEXT_NO_EXPAND 0x10  // the window appears at full size
// textWindow[] fields.
enum {
    BATTLE_EVENT_TEXT_X,
    BATTLE_EVENT_TEXT_Y,
    BATTLE_EVENT_TEXT_COLUMNS,
    BATTLE_EVENT_TEXT_ROWS,
    BATTLE_EVENT_TEXT_FLAGS,
    BATTLE_EVENT_TEXT_FIELD_COUNT
};
// textWindow x or y that leaves the placement to BattleEventShowMessage.
#define BATTLE_EVENT_TEXT_POSITION_DEFAULT 0x7FFF

// Actor operands from this up name the character in a party slot.
#define BATTLE_EVENT_ACTOR_PARTY_SLOT 0xF3
// Party slot n is battle actor slot n, and event actor n + this.
#define BATTLE_EVENT_PARTY_ACTOR_BASE 0xD

extern BattleEventData* g_BattleEventData;
extern void* g_BattleEventStrings;
extern SystemOffsetTable* g_BattleEventSpriteArchive;
extern SystemString* g_BattleRenderString;
extern u16 g_BattleEventTextDefaults[BATTLE_EVENT_TEXT_FIELD_COUNT];
extern s32 g_BattleEventTextCursorFrame;
extern s32 g_BattleEventTextPixelX;
extern s32 g_BattleEventTextPixelY;
extern u8 g_BattleEventPortraitFiles[]; // per portrait: its file and the mirrored one, less the first
// Per actor slot: a move instruction has been started and is being waited for.
extern u8 g_BattleEventMoveStarted[BATTLE_PRIM_POOL_SLOT_COUNT];

extern void BattleSetCameraMode(s32 state);
extern void BattlePostStateStep(SpriteData *pSprite);
extern void BattleFreeActorAnimTask(void *pArg);
extern void BattleActorTickAnimScript(AnimTask *pTask);
extern void BattleActorDrawProjected(AnimTask *pTask);
extern void BattleLoadSoundEffectFilesAndPlay(s32 entryIndex, s32 variant);
extern void BattleSetupGearCommandPanel(s32 slot);
extern void BattleReleaseSpriteColumnWork(s32 slot);
extern s32 BattleCollectMaskedSlotActors(u16 mask, void **pOut, s32 pTarget);
extern s16 BattleAngleToTarget(BattleActorSprite *pSprite);
extern s16 BattleAngleToSprite(BattleActorSprite *pFrom, BattleActorSprite *pTo);
extern void SpriteSetDirection(SpriteData *pSprite, s16 direction);
extern BattleActorSprite *g_BattleActorList[];
extern BattleActor *g_BattleActors[];

// An opcode handler takes the event actor running it and the opcode's address, and returns how far
// to move the script on.

// misc1
extern u16 BattleEventSelectLevel(BattlePrimPoolSlot* pActor);
extern u16 BattleEventFindFreeLevel(BattlePrimPoolSlot* pActor);
extern void BattleEventReadArgs(u8* pCommand, u8 count, u8 literalMask, u8 highBitLiteral);
extern u8 BattleEventCompare(s16 lhs, s16 rhs, u8 comparison);
extern u8 BattleEventActorSlot(u8 actorId);
extern s32 BattleEventOpReturn(s32 actor);
extern s32 BattleEventOpJump(s32 actor, u8* pCommand);
extern s32 BattleEventOpJumpUnless(s32 actor, u8* pCommand);
extern s32 BattleEventOpRequest(s32 actor, u8* pCommand);
extern s32 BattleEventOpRequestWaitStart(s32 actor, u8* pCommand);
extern s32 BattleEventOpRequestWaitEnd(s32 actor, u8* pCommand);
extern s32 BattleEventOpSet(s32 actor, u8* pCommand);
extern s32 BattleEventOpSetTrue(s32 actor, u8* pCommand);
extern s32 BattleEventOpClear(s32 actor, u8* pCommand);
extern s32 BattleEventOpAdd(s32 actor, u8* pCommand);
extern s32 BattleEventOpSub(s32 actor, u8* pCommand);
extern s32 BattleEventOpBitSet(s32 actor, u8* pCommand);
extern s32 BattleEventOpBitClear(s32 actor, u8* pCommand);
extern s32 BattleEventOpIncrement(s32 actor, u8* pCommand);
extern s32 BattleEventOpDecrement(s32 actor, u8* pCommand);
extern s32 BattleEventOpAnd(s32 actor, u8* pCommand);
extern s32 BattleEventOpOr(s32 actor, u8* pCommand);
extern s32 BattleEventOpXor(s32 actor, u8* pCommand);
extern s32 BattleEventOpShiftLeft(s32 actor, u8* pCommand);
extern s32 BattleEventOpShiftRight(s32 actor, u8* pCommand);
extern s32 BattleEventOpRandom(s32 actor, u8* pCommand);
extern s32 BattleEventOpRandomBelow(s32 actor, u8* pCommand);
extern s32 BattleEventOpMul(s32 actor, u8* pCommand);
extern s32 BattleEventOpDiv(s32 actor, u8* pCommand);

// misc2
extern void BattleEventDrawPortrait(u8 portrait, s32 flags, s32 x, s32 y, s32 width);
extern u8 BattleEventShowMessage(u16 stringId, u8 speaker, u16 flags);
extern void BattleEventFreeSprite(s32 actor, u8* pCommand);
extern void BattleEventPlayMusic(s16 musicId, u8 volume);
extern void BattleEventFadeMusic(s32 volume, s32 frames);
extern s32 BattleEventOpShowMessage(s32 actor, u8* pCommand);
extern s32 BattleEventOpShowMessageAs(s32 actor, u8* pCommand);
extern s32 BattleEventOpSetTextWindow(s32 actor, u8* pCommand);
extern s32 BattleEventOpSetSpeaker(s32 actor, u8* pCommand);
extern s32 BattleEventOpHidePanels(s32 actor, u8* pCommand);
extern s32 BattleEventOpShowPanels(s32 actor, u8* pCommand);
extern s32 BattleEventOpFadeOut(s32 actor, u8* pCommand);
extern s32 BattleEventOpFadeIn(s32 actor, u8* pCommand);
extern s32 BattleEventOpSetDiscChangeFade(s32 actor, u8* pCommand);
extern s32 BattleEventOpForceExitCall(s32 actor, u8* pCommand);
extern s32 BattleEventOpSkipExitAnimation(s32 actor, u8* pCommand);
extern s32 BattleEventOpStopScripts(s32 actor, u8* pCommand);
extern s32 BattleEventOpEndBattle(s32 actor, u8* pCommand);
extern s32 BattleEventOpRunTrackedActorCommand(s32 actor, u8* pCommand);
extern s32 BattleEventOpSetActorAnimation(s32 actor, u8* pCommand);
extern s32 BattleEventOpStartHyperMode(s32 actor, u8* pCommand);
extern s32 BattleEventOpSetAffinityFlag1(s32 actor, u8* pCommand);
extern s32 BattleEventOpSetNextEncounter(s32 actor, u8* pCommand);
extern s32 BattleEventOpRequestDiscChange(s32 actor, u8* pCommand);
extern s32 BattleEventOpSetNextMap(s32 actor, u8* pCommand);
extern s32 BattleEventOpRequestMovie(s32 actor, u8* pCommand);
extern s32 BattleEventOpFade(s32 actor, u8* pCommand);
extern s32 BattleEventOpShake(s32 actor, u8* pCommand);
extern s32 BattleEventOpLoadSprite(s32 actor, u8* pCommand);
extern s32 BattleEventOpPlaySpriteAnimation(s32 actor, u8* pCommand);
extern s32 BattleEventOpFreeSprite(s32 actor, u8* pCommand);
extern s32 BattleEventOpFreeSpriteAndHoldCamera(s32 actor, u8* pCommand);
extern s32 BattleEventOpWait(s32 actor, u8* pCommand);
extern s32 BattleEventOpSetRunOrder(s32 actor, u8* pCommand);

// misc3
extern s32 BattleEventOpPlayMusic(s32 actor, u8* pCommand);
extern s32 BattleEventOpLoadMusicMuted(s32 actor, u8* pCommand);
extern s32 BattleEventOpFadeMusicVolume(s32 actor, u8* pCommand);
extern s32 BattleEventOpMuteMusic(s32 actor, u8* pCommand);
extern s32 BattleEventOpPlaySoundEffect(s32 actor, u8* pCommand);
extern s32 BattleEventOpSetSoundVolume(s32 actor, u8* pCommand);
extern s32 BattleEventOpNop(s32 actor, u8* pCommand);
extern s32 BattleEventOpStopMusic(s32 actor, u8* pCommand);
extern s32 BattleEventOpNop2(s32 actor, u8* pCommand);
extern s32 BattleEventOpPutLeaderInGear(s32 actor, u8* pCommand);
extern s32 BattleEventOpPlayActorAnimation(s32 actor, u8* pCommand);
extern s32 BattleEventOpReplayActorAnimation(s32 actor, u8* pCommand);
extern s32 BattleEventOpStopActor(s32 actor, u8* pCommand);
extern s32 BattleEventOpClearActorScriptWait(s32 actor, u8* pCommand);
extern s32 BattleEventOpRunActorToPoint(s32 actor, u8* pCommand);
extern s32 BattleEventOpMoveActorToPoint(s32 actor, u8* pCommand);
extern s32 BattleEventOpAttackAnimation(s32 actor, u8* pCommand);
extern s32 BattleEventOpRunActorStageAnimation(s32 actor, u8* pCommand);
extern s32 BattleEventOpUnloadActorArchive(s32 actor, u8* pCommand);
extern s32 BattleEventOpSetupGearPanel(s32 actor, u8* pCommand);
extern s32 BattleEventOpReleaseSpriteColumn(s32 actor, u8* pCommand);
extern s32 BattleEventOpClearActorCountdowns(s32 actor, u8* pCommand);
extern s32 BattleEventOpPlaySoundEffectFiles(s32 actor, u8* pCommand);
extern void BattleEventRunScripts(s32 arg);

// misc4
extern void BattleEventActorAnimDone(SpriteData *pSprite);
extern void BattleEventPlayActorAnimation(s32 slot, s32 animId);
extern void BattleEventReplayActorAnimation(s32 slot);
extern void BattleEventStopActor(s32 slot);
extern void BattleEventClearActorScriptWait(s32 slot);
extern void BattleEventActorArrived(SpriteData *pSprite);
extern void BattleEventRunActorToPoint(s16 slot, s16 x, s16 y, s16 z);
extern void BattleEventMoveActorToPoint(s16 slot, s16 x, s16 y, s16 z);
extern void BattleEventLoadActorStageFile(s32 slot, s32 stageIndex);
extern void BattleEventRunActorStageAnimation(s32 slot, u8 targetSlot);
extern void BattleEventAimActorAt(s32 slot, u16 targetSlot);
extern void BattleEventPlayPropAnimation(AnimTask *pProp, s32 animId);
extern AnimTask *BattleEventSpawnProp(SpriteAnimPackageFileHeader *pAnimFile, SVEC *pPosition);
extern void BattleEventFreeProp(AnimTask *pProp);
extern void BattleEventHoldCamera(void);

#endif
