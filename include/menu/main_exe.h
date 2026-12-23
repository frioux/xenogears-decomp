#ifndef MENU_MAIN_EXE_H
#define MENU_MAIN_EXE_H

#include "common.h"
#include "system/controller.h"
#include "system/graphics.h"
#include "system/memory.h"
#include "system/menu_resources.h"
#include "system/sound.h"

// Main executable functions and data the menu overlays use and no header of the main
// executable declares. The types are the definitions'.

int Vsync(int mode);

void ArchiveCdDataSync(int mode);
int ArchiveDecodeAlignedSize(unsigned int entryIndex);
int ArchiveGetDiscNumber(void); // defined unsigned short; no caller masks the result
u32 ArchiveGetDebugTable(void);
s32 ArchiveReadFileFromCdSector(s32 sector, void* pDestBuffer, s32 fileSize, s32 channel, u32 flags);
void ArchiveStopTransfer(int channel);

int ControllerGetType(int controllerIndex);
int ControllerIsStateStackFull(void);
int ControllerPopState(void);
void ControllerResetState(void);

void GameCheckAndHandleSoftReset(void);
u8 GameRandomByteRange(s32 min, u8 max);
void GameLoadDefaultState(void);

void* LZSSHeapDecompress(void* pCompressedData, int flags);

void SoundEnableAllSpuChannels(void);
s32 SoundGetVolumeMode(void);
void SoundMuteAllSpuChannels(void);
void SoundPlaySoundEffectOnLastPair(s32 soundId);
void SoundSetVolumeMode(s32 mode);

// Defined with u16 x, y, scale and u8 mirror flags; no caller masks them.
s32 MenuResourceBuildMirroredPolys(MenuResourceDirectory* pDir, u32 index, POLY_FT4* pPrims, s32 context, s32 x, s32 y, s32 scale, s32 mirrorX, s32 mirrorY);

void* GetItemName(int entryId);
void SystemDecodeGlyphCodesN(u16* pInput, u8* pOutput, int count);
int SystemEncodeGlyphCodes(u8* pInput, u16* pOutput);

extern s32* g_DebuggerState; // -1 when no debugger is attached
extern u8 g_GameDiscChangeRequest;
extern u8 g_ShopIndex;
extern void* g_MenuResourcesFile; // the menu overlays' resources archive, relative offsets first

#endif
