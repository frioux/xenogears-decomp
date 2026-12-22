#include "common.h"

#include "system/kernel.h"
#include "system/memory.h"
#include "system/archive.h"
#include "system/controller.h"

#include "psyq/libetc.h"
#include "psyq/libgpu.h"
#include "psyq/libapi.h"

extern unsigned int g_CurGameStateOverlayID;
extern void* g_CurGameStateOverlayBuffer;
extern u_short g_C1ButtonState;

extern s32 g_SoundWdsEntryFile3;
extern s32 g_GameWdsEntrySlot3;
extern u_char g_MovieRequestSection;
extern u_char g_MovieRequestFile;
extern u_char g_MovieReturnGameState;
extern u_char g_MovieRequestStreamMode;
extern u_char g_BuiltinArchiveTable[];
extern u_char g_BuiltinArchiveHeader[];

extern void ControllerUpdate(void);
extern int SystemGetHeapStart(void);
extern void SoundGetPendingSpuCommandType(int);
extern void SystemResetGlobalState(void);
extern void GameStartEncounterLoad(void);
extern void GfxResetWorkLists(void);
extern void BattlingSetMainTaskIndex(int);
extern void SystemNop(void);
extern void GameShowSplashScreen(void);
extern void ChangeGameState(unsigned int);
extern void MainLoop(int);
extern int ControllerGetType(int);
extern int ControllerPopState(void);
extern void* LZSSHeapDecompress(void*, int);
extern int SoundLoadWdsFile(void*, int);
extern void SoundInitialize(int);
extern void SoundReset(void);
extern int ArchiveGetDiscNumber(void);
extern void ArchiveCdDataSync(int);
extern void ArchiveReadFileToBuffer(s32, void*, u32, u32);
extern void SystemInitializeFont(void*);
extern void SystemInitializeData(void*);

void MainSystemInit(void) {
    RECT rect;
    void* pWdsFile2;
    void* pWdsFile3;
    void* pWdsFile4;
    void* pWdsFile5;
    void* pArchiveData;
    int prevHeapUser;
    int discNumber;

    ResetCallback();
    SetGraphDebug(0);
    SetVideoMode(0);
    ResetGraph(0);
    rect.w = 0x180;
    rect.x = 0;
    rect.y = 0;
    rect.h = 0x1E0;
    ClearImage(&rect, 0, 0, 0);
    DrawSync(0);
    SetDispMask(1);
    InitGeom();
    ControllerInit();
    InitCARD(1);
    StartCARD();
    _bu_init();
    VSyncCallback(ControllerUpdate);
    HeapInit((void*)SystemGetHeapStart(), 0x801FC000);
    SpuInit();
    ArchiveInit(g_BuiltinArchiveTable, g_BuiltinArchiveHeader, g_DebugTable);
    SoundInitialize(0);
    ArchiveSetIndex(0, 1);
    pWdsFile2 = HeapAlloc(ArchiveDecodeSize(2), 0);
    pWdsFile3 = HeapAlloc(ArchiveDecodeSize(3), 0);
    pWdsFile4 = HeapAlloc(ArchiveDecodeSize(4), 0);
    pWdsFile5 = HeapAlloc(ArchiveDecodeSize(5), 0);
    ArchiveReadFileToBuffer(2, pWdsFile2, 0, 0);
    ArchiveReadFileToBuffer(3, pWdsFile3, 0, 0);
    ArchiveReadFileToBuffer(4, pWdsFile4, 0, 0);
    ArchiveReadFileToBuffer(5, pWdsFile5, 0, 0);
    ArchiveCdDataSync(0);
    SoundLoadWdsFile(pWdsFile2, 0);
    g_SoundWdsEntryFile3 = SoundLoadWdsFile(pWdsFile3, 0);
    SoundLoadWdsFile(pWdsFile4, 0);
    g_GameWdsEntrySlot3 = SoundLoadWdsFile(pWdsFile5, 0);

    // Font and gauge data live in a different heap
    prevHeapUser = HeapGetCurrentUser();
    HeapSetCurrentUser(HEAP_USER_SUGI);
    pArchiveData = HeapAlloc(ArchiveDecodeSize(6), 0);
    ArchiveReadFileToBuffer(6, pArchiveData, 0, 0);
    ArchiveCdDataSync(0);
    HeapSetCurrentContentType(0x30);
    SystemInitializeFont(LZSSHeapDecompress(pArchiveData, 1));
    HeapFree(pArchiveData);

    pArchiveData = HeapAlloc(ArchiveDecodeSize(7), 0);
    ArchiveReadFileToBuffer(7, pArchiveData, 0, 0);
    ArchiveCdDataSync(0);
    HeapSetCurrentContentType(0x31);
    SystemInitializeData(LZSSHeapDecompress(pArchiveData, 1));
    HeapFree(pArchiveData);
    HeapSetCurrentUser(prevHeapUser);

    SoundGetPendingSpuCommandType(0x10);
    HeapFree(pWdsFile2);
    HeapFree(pWdsFile3);
    HeapFree(pWdsFile4);
    HeapFree(pWdsFile5);

    SystemResetGlobalState();
    GameStartEncounterLoad();
    GfxResetWorkLists();
    BattlingSetMainTaskIndex(0);

    g_CurGameStateOverlayID = -1;
    g_CurGameStateOverlayBuffer = NULL;
    g_MovieRequestSection = 1;
    g_MovieReturnGameState = 1;
    g_MovieRequestStreamMode = 0;
    discNumber = ArchiveGetDiscNumber();
    g_MovieRequestFile = discNumber == 1 ? 0x10 : 0x7;

    if (ControllerGetType(0) != 0) {
        while (g_C1ButtonState == 0x90C) {
            ControllerPopState();
        }
    }

    GameShowSplashScreen();
    SystemNop();
    ChangeGameState(6);
    MainLoop(0);
}
