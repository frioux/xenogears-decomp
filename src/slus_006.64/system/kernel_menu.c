#include "common.h"
#include "system/kernel.h"
#include "system/memory.h"
#include "system/controller.h"
#include "system/font.h"

void KernelMenuInitializeCursor(int index) {
    KernelMenuRenderEnvironment* pCursor;

    pCursor = &g_KernelMenuRenderEnvironments[index];
    pCursor->drawEnv.isbg = 1;
    pCursor->drawEnv.dtd = 1;
    pCursor->drawEnv.r0 = 0;
    pCursor->drawEnv.g0 = 0;
    pCursor->drawEnv.b0 = 0x20;
    SetPolyF3(&pCursor->cursor);
    setRGB0(&pCursor->cursor, 0xFF, 0xFF, 0xFF);
}

void KernelMenuInitialize(void) {
    char _pad[4];
    
    HeapChangeCurrentUser(HEAP_USER_SUGI, NULL);
    FontLoadFont(8, 0x10, 0x170, 0x1E0, 0x3E8, 1, 0x3C0, 0x100, 0x3C0, 0x1FF, 0);
    SetDefDrawEnv(&g_KernelMenuRenderEnvironments[0].drawEnv, 0, 0, 0x140, 0xE0);
    SetDefDrawEnv(&g_KernelMenuRenderEnvironments[1].drawEnv, 0, 0xF0, 0x140, 0xE0);
    SetDefDispEnv(&g_KernelMenuRenderEnvironments[0].dispEnv, 0, 0xF0, 0x140, 0xE0);
    SetDefDispEnv(&g_KernelMenuRenderEnvironments[1].dispEnv, 0, 0, 0x140, 0xE0);
    KernelMenuInitializeCursor(0);
    KernelMenuInitializeCursor(1);
}

extern char g_StrKernelMenuClockFormat; // "%02d:%02d:%02d"
extern char g_StrKernelMenuTitle; // " XENOGEARS Kernel MENU\n  %s %s MODE\n\n"
extern char g_StrKernelMenuCdEmu; // "CD EMU"
extern char g_StrKernelMenuPcHdd; // "PC HDD"
extern char g_StrKernelMenuChoices; // "    Field\n    Battle\n    Worldmap\n    Battling\n    Menu\n    Movie\n\n"
void KernelMenuUpdate(void) {
    char sBuffer[24];
    char* pMode;
    int nChoice;
    int nOffsetY;

    if (g_C1ButtonStatePressRepeat & CTRL_BTN_UP) {
        nChoice = g_KernelMenuCurChoice - 1;
        g_KernelMenuCurChoice = nChoice;
        if (nChoice < 0)
            g_KernelMenuCurChoice = 5;
    }

    if (g_C1ButtonStatePressRepeat & CTRL_BTN_DOWN) {
        nChoice = g_KernelMenuCurChoice + 1;
        g_KernelMenuCurChoice = nChoice;
        if (nChoice >= 6)
            g_KernelMenuCurChoice = 0;
    }

    if (g_C1ButtonStateNewlyPressed & CTRL_BTN_CIRCLE) {
        ChangeGameState(g_KernelMenuCurChoice + 1);
        g_KernelMenuIsRunning = FALSE;
    }

    // Version?
    Sprintf(&sBuffer, &g_StrKernelMenuClockFormat, g_PlayTimeHours, g_PlayTimeMinutes, (s32) g_PlayTimeSeconds);

    // Get mode / device
    pMode = &g_StrKernelMenuCdEmu;
    if (g_DebugTable)
        pMode = &g_StrKernelMenuPcHdd;
    
    FontPrintf(&g_StrKernelMenuTitle, &sBuffer, pMode);
    FontPrintf(&g_StrKernelMenuChoices);

    // Set cursor position
    nOffsetY = g_KernelMenuCurChoice * 8;
    setXY0Fast(&g_KernelMenuCurRenderEnvironment->cursor, 0x20, nOffsetY + 0x28);
    setXY1Fast(&g_KernelMenuCurRenderEnvironment->cursor, 0x27, nOffsetY + 0x2C);
    setXY2Fast(&g_KernelMenuCurRenderEnvironment->cursor, 0x20, nOffsetY + 0x30);
}

void KernelMenuMain(void) {
    void* pOtag;

    KernelMenuInitialize();
    g_KernelMenuIsRunning = 1;
    g_RenderContextIndex = 0;
    while (g_KernelMenuIsRunning || !g_RenderContextIndex) {
        g_KernelMenuFrameCount++;
        g_RenderContextIndex = g_KernelMenuFrameCount & 1; // Render context
        g_KernelMenuCurRenderEnvironment = &g_KernelMenuRenderEnvironments[g_RenderContextIndex];
        pOtag = &g_KernelMenuCurRenderEnvironment->ot;
        TermPrim(pOtag);
        FontDrawLetters(pOtag);
        KernelMenuUpdate();
        AddPrim(pOtag, &g_KernelMenuCurRenderEnvironment->cursor);
        DrawSync(0);
        Vsync(0);
        PutDrawEnv(&g_KernelMenuCurRenderEnvironment->drawEnv);
        PutDispEnv(&g_KernelMenuCurRenderEnvironment->dispEnv);
        DrawOTag(pOtag);
    }
    DrawSync(0);
    MainLoop(0);
}
