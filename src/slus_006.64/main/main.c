#include "common.h"

#include "system/kernel.h"
#include "system/memory.h"
#include "system/archive.h"
#include "system/controller.h"

#include "psyq/libetc.h"
#include "psyq/libgpu.h"
#include "psyq/libapi.h"
#include "system/sound.h"
#include "system/model.h"
#include "main/game.h"
#include "main/main.h"
#include "system/graphics.h"
#include "system/string.h"
#include "system/memory_map.h"

extern u_char g_BuiltinArchiveTable[];
extern u_char g_BuiltinArchiveHeader[];

extern s32 SoundGetPendingSpuCommandType(u32 flags);

// The VRAM cleared at boot
#define MAIN_BOOT_CLEAR_WIDTH 384
#define MAIN_BOOT_CLEAR_HEIGHT 480
// Files of the core directory: the compressed font and system data
#define MAIN_CORE_FILE_FONT 6
#define MAIN_CORE_FILE_SYSDATA 7
// The movie file played at boot, on each disc
#define MAIN_BOOT_MOVIE_FILE_DISC1 0x10
#define MAIN_BOOT_MOVIE_FILE_DISC2 7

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
    SetVideoMode(MODE_NTSC);
    ResetGraph(0);
    rect.w = MAIN_BOOT_CLEAR_WIDTH;
    rect.x = 0;
    rect.y = 0;
    rect.h = MAIN_BOOT_CLEAR_HEIGHT;
    ClearImage(&rect, 0, 0, 0);
    DrawSync(0);
    SetDispMask(1);
    InitGeom();
    ControllerInit();
    InitCARD(1);
    StartCARD();
    _bu_init();
    VSyncCallback(ControllerUpdate);
    HeapInit((void*)SystemGetHeapStart(), HEAP_END_ADDR);
    SpuInit();
    ArchiveInit(g_BuiltinArchiveTable, g_BuiltinArchiveHeader, g_DebugTable);
    SoundInitialize(0);
    ArchiveSetIndex(ARCHIVE_DIR_CORE, 1);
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
    pArchiveData = HeapAlloc(ArchiveDecodeSize(MAIN_CORE_FILE_FONT), 0);
    ArchiveReadFileToBuffer(MAIN_CORE_FILE_FONT, pArchiveData, 0, 0);
    ArchiveCdDataSync(0);
    HeapSetCurrentContentType(HEAP_CONTENT_MES_FONT);
    SystemInitializeFont(LZSSHeapDecompress(pArchiveData, 1));
    HeapFree(pArchiveData);

    pArchiveData = HeapAlloc(ArchiveDecodeSize(MAIN_CORE_FILE_SYSDATA), 0);
    ArchiveReadFileToBuffer(MAIN_CORE_FILE_SYSDATA, pArchiveData, 0, 0);
    ArchiveCdDataSync(0);
    HeapSetCurrentContentType(HEAP_CONTENT_MES_SYSDATA);
    SystemInitializeData(LZSSHeapDecompress(pArchiveData, 1));
    HeapFree(pArchiveData);
    HeapSetCurrentUser(prevHeapUser);

    SoundGetPendingSpuCommandType(SOUND_CTL_FLAG_TRANSFER_BUSY);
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
    g_MovieRequest.section = 1;
    g_MovieRequest.returnGameState = GAME_STATE_FIELD;
    g_MovieRequest.streamMode = 0;
    discNumber = ArchiveGetDiscNumber();
    g_MovieRequest.file = discNumber == 1 ? MAIN_BOOT_MOVIE_FILE_DISC1 : MAIN_BOOT_MOVIE_FILE_DISC2;

    if (ControllerGetType(0) != 0) {
        while (g_C1ButtonState == (CTRL_BTN_START | CTRL_BTN_SELECT | CTRL_BTN_R1 | CTRL_BTN_L1)) {
            ControllerPopState();
        }
    }

    GameShowSplashScreen();
    SystemNop();
    ChangeGameState(GAME_STATE_MOVIE);
    MainLoop(0);
}
