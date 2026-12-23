#ifndef _XENO_KERNEL_H
#define _XENO_KERNEL_H

#include "psyq/libgpu.h"

#define TRUE 1
#define FALSE 0

typedef struct {
    DRAWENV drawEnv;
    DISPENV dispEnv;
    void* ot;
    POLY_F3 cursor;
} KernelMenuRenderEnvironment;

extern int g_KernelMenuCurChoice;
extern int g_KernelMenuIsRunning;
extern KernelMenuRenderEnvironment* g_KernelMenuCurRenderEnvironment;
extern KernelMenuRenderEnvironment g_KernelMenuRenderEnvironments[2];

// Version?
extern char g_PlayTimeHours;
extern char g_PlayTimeMinutes;
extern char g_PlayTimeSeconds;

// Is Debug?
extern int g_DebugTable;

extern int g_KernelMenuFrameCount;
extern int g_RenderContextIndex; // current menu render context
extern u16 g_NextMapId;

extern void SystemNop(void);
extern void SystemResetGlobalState(void);

extern u8 g_DebugPageIndex;
extern s32* g_DebuggerState; // -1 when no debugger is attached

#endif
