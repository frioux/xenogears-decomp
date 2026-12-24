#include "common.h"
#include "system/kernel.h"
#include "main/main.h"
#include "system/memory.h"
#include "system/controller.h"
#include "system/font.h"
#include "psyq/stdio.h"
#include "system/graphics.h"
#include "main/game.h"
#include "psyq/libetc.h"

// VRAM row of the second of the menu's two display buffers
#define KERNEL_MENU_SECOND_BUFFER_Y 240

// One choice per game state after the kernel menu's own
#define KERNEL_MENU_CHOICE_COUNT 6

int g_KernelMenuCurChoice = 0;

// One name (or list of names) per menu choice, apparently the staff responsible. Nothing reads it.
char* g_KernelMenuChoiceStaff[] = {
    "YOSHII",
    "HIGUCHI,MIYAGAWA,MASAKI",
    "KAZUMI",
    "SUGIMOTO",
    "HIGUCHI",
    "MASAKI",
};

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
    FontLoadFont(8, 0x10, 0x170, 0x1E0, 1000, FONT_FLAG_SINGLE_BUFFER, 0x3C0, 0x100, 0x3C0, 0x1FF, 0);
    SetDefDrawEnv(&g_KernelMenuRenderEnvironments[0].drawEnv, 0, 0, GFX_SCREEN_WIDTH, GFX_SCREEN_HEIGHT);
    SetDefDrawEnv(&g_KernelMenuRenderEnvironments[1].drawEnv, 0, KERNEL_MENU_SECOND_BUFFER_Y, GFX_SCREEN_WIDTH, GFX_SCREEN_HEIGHT);
    SetDefDispEnv(&g_KernelMenuRenderEnvironments[0].dispEnv, 0, KERNEL_MENU_SECOND_BUFFER_Y, GFX_SCREEN_WIDTH, GFX_SCREEN_HEIGHT);
    SetDefDispEnv(&g_KernelMenuRenderEnvironments[1].dispEnv, 0, 0, GFX_SCREEN_WIDTH, GFX_SCREEN_HEIGHT);
    KernelMenuInitializeCursor(0);
    KernelMenuInitializeCursor(1);
}

void KernelMenuUpdate(void) {
    char sBuffer[24];
    int nChoice;
    int nOffsetY;

    if (g_C1ButtonStatePressRepeat & CTRL_BTN_UP) {
        nChoice = g_KernelMenuCurChoice - 1;
        g_KernelMenuCurChoice = nChoice;
        if (nChoice < 0)
            g_KernelMenuCurChoice = KERNEL_MENU_CHOICE_COUNT - 1;
    }

    if (g_C1ButtonStatePressRepeat & CTRL_BTN_DOWN) {
        nChoice = g_KernelMenuCurChoice + 1;
        g_KernelMenuCurChoice = nChoice;
        if (nChoice >= KERNEL_MENU_CHOICE_COUNT)
            g_KernelMenuCurChoice = 0;
    }

    if (g_C1ButtonStateNewlyPressed & CTRL_BTN_CIRCLE) {
        ChangeGameState(g_KernelMenuCurChoice + GAME_STATE_FIELD);
        g_KernelMenuIsRunning = FALSE;
    }

    // Version?
    sprintf(&sBuffer, "%02d:%02d:%02d", g_PlayTimeHours, g_PlayTimeMinutes, (s32) g_PlayTimeSeconds);

    FontPrintf(" XENOGEARS Kernel MENU\n  %s %s MODE\n\n", &sBuffer, g_DebugTable ? "PC HDD" : "CD EMU");
    FontPrintf("    Field\n    Battle\n    Worldmap\n    Battling\n    Menu\n    Movie\n\n");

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
        VSync(0);
        PutDrawEnv(&g_KernelMenuCurRenderEnvironment->drawEnv);
        PutDispEnv(&g_KernelMenuCurRenderEnvironment->dispEnv);
        DrawOTag(pOtag);
    }
    DrawSync(0);
    MainLoop(0);
}
