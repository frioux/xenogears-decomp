#ifndef _XENO_FIELD_GAME_H
#define _XENO_FIELD_GAME_H

// Main exe functions and state that several field units use and no shared header declares

#include "common.h"
#include "main/game.h"
#include "system/archive.h"
#include "system/sound.h"
#include "system/sprite.h"

// Archive and CD streams
extern int* ArchiveAllocStreamFile(int numEntries, int allocMode);
extern int ArchiveCdDataSync(int mode);
extern int ArchiveDataSync(void);
extern int ArchiveLoadStagedFileIfChanged(int fileIndex, s32 tag);
extern void ArchiveStartStreamQueue(StreamDataQueueEntry* pQueue, s32 channel, s32 mode);
extern void LZSSDecompress(void* pCompressed, void* pDecompressed);

// Game flow
extern void ControllerResetState(void);
extern void FontFree(void);
extern void FontPrintfThunk(char* pFormat, ...);
extern int GameCharacterGetGearID(int characterIndex);
extern void GameCheckAndHandleSoftReset(void);
extern void GamePartySyncSkinData(void);
extern void GamePartySyncStreamedData(void);
extern int Vsync(int mode);

// Sound
extern void SoundFreeLoadedWdsAndAudioManager(void);
extern s32 SoundGetPendingSpuCommandType(u32 flags);
extern void SoundSetAudioManagerVolumeWithFade(AudioManager* pManager, s32 volume, s32 frames);
extern void SoundSetElementPanByIndex(s32 elementIndex, s32 value);
extern void SoundSetElementVolumeByIndex(s32 elementIndex, s32 value);
extern void SoundStopAllElements(void);

// Drawing, sprites and work lists
extern void GfxFlushImageList(void);
extern void GfxSetBaseMatrix(MATRIX* matrix);
extern void GfxSetCurrentOT(u_long* ot);
extern void GfxSetRenderContext(int context);
extern void ModelSetLightMatrix(MATRIX* pMatrix);
extern void SpriteAllocTexPositions(SpriteData* pSpriteData, s32 count, u_int allocFlags);
extern void SpriteAnimFrameListFlush(void);
extern void SpritePlayAnimation(SpriteData* pSpriteData, s32 animId);
extern void SpriteSetColor(SpriteData* pSpriteData, u8 red, u8 green, u8 blue);
extern void SpriteSetDirection(SpriteData* pSpriteData, s16 direction);
extern void SpriteSetSpeedScale(SpriteData* pSpriteData, u32 speedScale);
extern void TimerWorkListUpdate(void);
extern void WorkListUpdate(void);

// The scene and party being loaded
extern s32 g_GameSceneMapNum;
extern s32 g_GamePartyMemberSkins[MAX_PARTY_MEMBERS];
extern s32 g_GamePartyQueuedSkinKind;
extern s32 g_GamePartySkinsInitialized;
extern s32 g_GamePartyUsesGearSkins;
extern void* g_GameStagedFileBuffer;
extern s32 g_GameStagedFileSyncCount;
extern s32 g_GameStagedFileTag;
extern void* g_PartyDataBuffers[];
extern s32 g_FieldPartyActorSlots[MAX_PARTY_MEMBERS];
extern s32 g_FieldPartyGearActorIndices[MAX_PARTY_MEMBERS];
extern s16 g_FieldPartyGearRideSnapshot[MAX_PARTY_MEMBERS];
extern u8 g_GameDiscChangeRequest;
extern u8 g_GameEncounterIndex;
extern u8 g_GameEncounterLoadPending;
extern s8 g_ShopIndex;
extern s32 g_GfxOTDepthShift;

// Wave banks and sequences
extern SoundWDSEntry* g_FieldWdsFileEntry;
extern s32 g_GameAudioAndWdsLoaded;
extern s32 g_GameAudioFadeInPending;
extern s32 g_GameAudioManagerVolumeRestorePending;
extern SoundWDSEntry* g_GameCurLoadedWDS;
extern s32 g_GameLoadedWdsBankIndex;
extern s32 g_GameRequestedWdsBankIndex;
extern s32 g_GameReusePendingAudioManager;
extern s32 g_GameWdsBankHeaderReadPending;
extern s32 g_GameWdsBankLoadState;
extern s16 g_GameWdsEntryReleased;
extern SoundWDSEntry* g_GameWdsEntrySlot3;
extern s32 g_GameWdsStreamInProgress;
extern u8 g_SoundEffectBankIndex;
extern AudioManager* g_SoundPendingAudioManager;
extern SoundWDSEntry* g_SoundWdsEntryFile3;

extern void* FontLoadFont(int startX, int startY, int width, int height, int maxLetters, unsigned int flags, int texpageX, int texpageY, int clutX, int clutY, void* pCompressedFontFile);

// The debug library at 0x80281000 and up, which is not part of the retail image
extern void func_802815B0(void);
extern void func_80281B00(const char* pName);
extern void func_80284EA4(void);

#endif
