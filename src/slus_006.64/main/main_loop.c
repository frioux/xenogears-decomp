#include "common.h"
#include "main/main.h"
#include "system/memory.h"
#include "system/return_address.h"
#include "system/archive.h"
#include "system/controller.h"

#include "psyq/libetc.h"
#include "psyq/libgpu.h"
#include "psyq/pc.h"
#include "system/font.h"
#include "main/game.h"
#include "system/kernel.h"
#include "psyq/libapi.h"

extern void ResetStackPointer(void);
extern void start(void);

#include "field/main.h"

// The "published by" splash: a 4-bit image uploaded to VRAM x 640, its CLUT to row 240
#define MAIN_SPLASH_VRAM_X 640
#define MAIN_SPLASH_CLUT_Y 240
#define MAIN_SPLASH_WIDTH 256
#define MAIN_SPLASH_HEIGHT 48
#define MAIN_SPLASH_BRIGHTNESS 0x80 // the sprite colour that draws the image as it is
#define MAIN_SPLASH_FADE_STEP 8
#define MAIN_SPLASH_HOLD_FRAMES 110
// The error screen's two frame buffers, one above the other
#define MAIN_ERROR_SCREEN_WIDTH 384
#define MAIN_ERROR_SCREEN_HEIGHT 240

extern unsigned int g_CurGameState;

extern u8 g_PublishedByLogoCompressed[];

// The entry functions of the states, and the bss of the overlays (linker script symbols)
extern void KernelMenuMain(void);
extern void FieldMain(void);
extern void GameSetUpDisplayAndChangeState(void);
extern void WorldMapMain(void);
extern void BattleRunMainLoop(void);
extern void MenuMain(void);
extern void MovieMain(void);
extern u32 field_BSS_START[], field_BSS_END[];
extern u32 battle_BSS_START[], battle_BSS_END[];
extern u32 world_map_BSS_START[], world_map_BSS_END[];
extern u32 battling_BSS_START[], battling_BSS_END[];
extern u32 movie_BSS_START[], movie_BSS_END[];
extern u32 g_MainBssLastWord;

// .rodata
const MainGameState g_MainGameStates[NUM_GAME_STATE_OVERLAYS] = {
    { KernelMenuMain, &g_HeapDebugPrintfFn, &g_MainBssLastWord, FALSE },
    { FieldMain, field_BSS_START - 1, field_BSS_END - 1, TRUE },
    { GameSetUpDisplayAndChangeState, battle_BSS_START - 1, battle_BSS_END - 1, TRUE },
    { WorldMapMain, world_map_BSS_START - 1, world_map_BSS_END - 1, TRUE },
    { BattleRunMainLoop, battling_BSS_START - 1, battling_BSS_END - 1, TRUE },
    { MenuMain, &g_HeapDebugPrintfFn, &g_MainBssLastWord, FALSE },
    { MovieMain, movie_BSS_START - 1, movie_BSS_END - 1, TRUE },
};


void ChangeGameState(unsigned int state) {
    g_CurGameState = state;
    if (state != g_CurGameStateOverlayID) {
        if (g_CurGameStateOverlayBuffer) {
            HeapFree(g_CurGameStateOverlayBuffer);
            g_CurGameStateOverlayBuffer = NULL;
        }
        g_CurGameStateOverlayID = -1;
    }
}

void* LoadGameStateOverlay(unsigned int overlayIndex) {
    int nPrevSectionIndex;
    int nPrevEntryIndex;
    unsigned int nPrevHeapUser;
    unsigned int nPrevHeapErrorHandlerStatus;
    unsigned int nFileSize;
    void* pBuffer;
    
    if (g_CurGameStateOverlayID != overlayIndex) {
        g_CurGameStateOverlayID = overlayIndex;
        
        nPrevHeapUser = HeapGetCurrentUser();
        ArchiveGetArchiveOffsetIndices(&nPrevSectionIndex, &nPrevEntryIndex);
        HeapSetCurrentUser(HEAP_USER_SUGI);
        ArchiveSetIndex(ARCHIVE_DIR_CORE, 0x1);
        nPrevHeapErrorHandlerStatus = HeapToggleErrorHandler(0x1);

        nFileSize = ArchiveDecodeSize(g_GameStateOverlayArchiveOffsets[overlayIndex]);
        pBuffer = HeapAlloc(nFileSize, 0x1);
        g_CurGameStateOverlayBuffer = pBuffer;
        if (pBuffer != NULL) {
            // Read archive file into buffer
            ArchiveReadFileToBuffer(g_GameStateOverlayArchiveOffsets[overlayIndex], pBuffer, 0, 0);
        } else {
            g_CurGameStateOverlayID = -1;
        }

        HeapToggleErrorHandler(nPrevHeapErrorHandlerStatus);
        ArchiveSetIndex(nPrevSectionIndex, nPrevEntryIndex);
        HeapSetCurrentUser(nPrevHeapUser);
    }

    return g_CurGameStateOverlayBuffer;
}

void MainLoop(int errorCode) {
    char sp[8];
    unsigned int nCallerAddr;
    MainGameState* pGameState;
    void* pOverlayData;

    // Error handler
    if (errorCode) {
        STORE_RETURN_ADDRESS(&nCallerAddr);
        GameHandleError(errorCode, nCallerAddr);
    }
    
    pGameState = &g_MainGameStates[g_CurGameState];
    ResetGraph(1);
    DrawSyncCallback(NULL);
    ControllerSetFrameCallback(0);
    DrawSync(0);
    VSync(2);
    HeapRelocate(pGameState->pHeapStart + 0x800);
    HeapResetUser();
    
    if (pGameState->hasOverlay) {
        ClearMemory(pGameState->pMemStart, pGameState->pHeapStart);
        pOverlayData = LoadGameStateOverlay(g_CurGameState);
        ArchiveCdDataSync(0);

        // Decompress overlay into global overlay buffer
        LZSSDecompress(pOverlayData, g_MainGameStateOverlayBuffer);
        
        DrawSync(0);
        VSync(0);
        EnterCriticalSection();
        DrawSync(0);
        VSync(0);
        FlushCache();
        ExitCriticalSection();
    }
    
    ResetStackPointer(); // the tail of start: resets sp, fp and gp
    HeapRelocate(pGameState->pHeapStart + 4);
    HeapReset();
    ControllerResetState();
    ChangeGameState(GAME_STATE_KERNEL_MENU);
    pGameState->pFnMain();
    MainLoop(0);
}

void GameCreateCoreDump(void) {
  int hFile;
  
  PCinit();
  hFile = PCcreate("c:\\core", 0);
  PCwrite(hFile, (char *)0x80000000, 0x200000);
  PCclose(hFile);
}

void HeapResetUser() {
    HeapChangeCurrentUser(HEAP_USER_UNKNOWN, 0);
}

void GameCheckAndHandleSoftReset(void) {
    if (g_C1ButtonState == (CTRL_BTN_START | CTRL_BTN_SELECT | CTRL_BTN_R1 | CTRL_BTN_L1)) {
        GameSoftReset();
    }
}

void GameSoftReset(void) {
    SwExitCriticalSection();
    ResetGraph(0);
    ArchiveReset();
    SoundReset();
    SpuQuit();
    ControllerSetFrameCallback(0);
    DrawSyncCallback(0);
    VSyncCallback(0);
    CdFlush();
    StopPAD();
    SwEnterCriticalSection();
    start();
}

void GameShowSplashScreen(void) {
    DRAWENV drawEnv;
    DISPENV dispEnv;
    SPRT sprite;
    RECT rect;
    int i;
    void* pClutData;
    void* pImage;

    HeapSetCurrentUser(HEAP_USER_SUGI);
    pImage = LZSSHeapDecompress(&g_PublishedByLogoCompressed, 0x1);

    // Load CLUT
    pClutData = pImage + 0x14;
    rect.y = MAIN_SPLASH_CLUT_Y;
    rect.w = 16;
    rect.x = 0;
    rect.h = 1;
    LoadImage(&rect, pClutData);

    // Load Image Data
    rect.x = MAIN_SPLASH_VRAM_X;
    rect.y = 0;
    rect.w = MAIN_SPLASH_WIDTH / 4;
    rect.h = MAIN_SPLASH_HEIGHT;
    LoadImage(&rect, pImage + 0x40);
    
    setSprt(&sprite);
    setXY0(&sprite, 32, 88);
    sprite.v0 = 0;
    sprite.u0 = 0;
    setWH(&sprite, MAIN_SPLASH_WIDTH, MAIN_SPLASH_HEIGHT);
    setClut(&sprite, 0, MAIN_SPLASH_CLUT_Y);
    
    SetDefDrawEnv(&drawEnv, 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT);
    SetDefDispEnv(&dispEnv, 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT);
    PutDrawEnv(&drawEnv);
    PutDispEnv(&dispEnv);
    DrawSync(0);
    
    for (i = 0; i < MAIN_SPLASH_BRIGHTNESS; i += MAIN_SPLASH_FADE_STEP) {
        setRGB0(&sprite, i, i, i);
        DrawPrim(&sprite);
        VSync(0);
    }

    for (i = MAIN_SPLASH_HOLD_FRAMES - 1; i != -1; i--) {
        VSync(0);
    }

    for (i = MAIN_SPLASH_BRIGHTNESS; i >= 0; i -= MAIN_SPLASH_FADE_STEP) {
        setRGB0(&sprite, i, i, i);
        DrawPrim(&sprite);
        VSync(0);
    }
    
    HeapFree(pImage);
}

u32 g_GameErrorCount = 0;

// Indexed by error code - ERR_KERNEL
char* g_KernelErrorDescriptions[] = {
    "LsKernel:Program Not Defined",
    "LsKernel:PC File Not Found",
    "LsGetMem:Memory Not Enough",
    "LsFreeMem:Can't Release NULL Pointer",
    "LsGetMem:MCB Broken",
    "LsFreeMem:This ptr isn't MCB",
};

void GameHandleError(unsigned int errorCode, unsigned int sourceAddress) {
    DRAWENV* pDrawEnv;
    DISPENV* pDispEnv;
    DRAWENV drawEnvs[2];
    DISPENV dispEnvs[2];
    RECT rect;
    unsigned int nFrame;
    char _pad[4];
    unsigned int allocSourceAddress;
    unsigned int allocSize;

    nFrame = 0;
    
    if ((u32) (g_DebugTable + 1) >= 0x2) {
        HeapDumpToFile("c:\\lserrmem.txt");
    } else {
        rect.w = 640;
        rect.x = 0;
        rect.y = 0;
        rect.h = 480;
        ClearImage(&rect, 0xFF, 0, 0);
        while(1) {}
    }
    
    HeapForceFreeAllBlocks();
    SetDefDrawEnv(&drawEnvs[0], 0, 0, MAIN_ERROR_SCREEN_WIDTH, MAIN_ERROR_SCREEN_HEIGHT);
    SetDefDispEnv(&dispEnvs[0], 0, MAIN_ERROR_SCREEN_HEIGHT, MAIN_ERROR_SCREEN_WIDTH, MAIN_ERROR_SCREEN_HEIGHT);
    SetDefDrawEnv(&drawEnvs[1], 0, MAIN_ERROR_SCREEN_HEIGHT, MAIN_ERROR_SCREEN_WIDTH, MAIN_ERROR_SCREEN_HEIGHT);
    SetDefDispEnv(&dispEnvs[1], 0, 0, MAIN_ERROR_SCREEN_WIDTH, MAIN_ERROR_SCREEN_HEIGHT);
    DrawSyncCallback(0);
    ControllerSetFrameCallback(0);
    FontLoadFont(16, 16, 288, 240, 500, 0, 960, 256, 960, 511, 0);
    drawEnvs[1].isbg = 1;
    drawEnvs[0].isbg = 1;
    drawEnvs[0].r0 = 0;
    drawEnvs[0].g0 = 0;
    drawEnvs[0].b0 = 0;
    drawEnvs[1].r0 = 0;
    drawEnvs[1].g0 = 0;
    drawEnvs[1].b0 = 0;
    g_GameErrorCount += 1;
    SetDispMask(1);

    // Does not match if using while(1) { ... }
    loop:
        pDrawEnv = &drawEnvs[0];
        if (!(nFrame & 1))
            pDrawEnv = &drawEnvs[1];
        PutDrawEnv(pDrawEnv);
    
        pDispEnv = &dispEnvs[0];
        if (!(nFrame & 1))
            pDispEnv = &dispEnvs[1];
        PutDispEnv(pDispEnv);
        
        FontDrawLetters(0);
        FontPrintf("System Error No %d\n", errorCode);
        FontPrintf("From  %08x\n", sourceAddress);
        FontPrintf("Count %d\n", g_GameErrorCount);
        FontPrintf("Frame %d\n", nFrame);
        FontPrintf("MCBlog -> c:\\lserrmem.txt\n");
        FontPrintf("\n");
        
        if (errorCode & ERR_KERNEL) {
            FontPrintf("%s\n", g_KernelErrorDescriptions[errorCode - ERR_KERNEL]);
            
            if (errorCode == ERR_HEAP_OUT_OF_MEMORY) {
                HeapGetAllocInformation(&allocSourceAddress, &allocSize);
                FontPrintf("Program From %08x\n", allocSourceAddress);
                FontPrintf("Failure Size %d (%xh) byte \n", allocSize, allocSize);
            }
            
            if (errorCode == ERR_HEAP_FREE_NOT_BLOCK) {
                HeapGetAllocInformation(&allocSourceAddress, &allocSize);
                FontPrintf("Program From %08x\n", allocSourceAddress);
                FontPrintf("Failure Pointer %p\n", allocSize);
            }
        }
        
        VSync(0);
        nFrame += 1;
    goto loop;
}