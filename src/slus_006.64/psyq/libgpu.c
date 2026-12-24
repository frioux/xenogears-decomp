#include "common.h"
#include "psyq/libetc.h"
#include "psyq/libgpu.h"
#include "psyq/stdio.h"

extern void memcpy(void*, void*, int);

extern char g_GraphDebugLevel;
extern void (*g_DrawSyncCallbackFn)();
extern int (*g_GpuPrintf)(char*, ...);

extern DRAWENV g_GpuDrawEnv;
// the env PutDispEnv last sent; volatile is why retail reads it back with lhu
extern volatile DISPENV g_GpuDispEnv;

// GPU driver vtable, selected by the video mode
// (0x80056888, one entry per function; entries 3/6/7/8 hold addresses)
typedef struct {
    /* 0x00 */ char *version;
    /* 0x04 */ void (*pFnAddQueue)();
    /* 0x08 */ int (*pFnAddQueueWithArg)(u_long madr, void *p, int n, u_long param);
    /* 0x0C */ u_long pFnClearImage;
    /* 0x10 */ void (*pFnWriteGp1)(u_long value);
    /* 0x14 */ void (*pFnSendWords)(void *p, int n);
    /* 0x18 */ u_long pFnSendLinkedList;
    /* 0x1C */ u_long pFnStoreImage;
    /* 0x20 */ u_long pFnLoadImage;
    /* 0x24 */ void (*pFnExecQueue)();
    /* 0x28 */ u_long (*pFnGetOpcodeShadow)(int mode);
    /* 0x2C */ void (*pFnSendOrderedTable)(u_long *ot, int n);
    /* 0x30 */ void (*pFnGetInfo)();
    /* 0x34 */ void (*pFnResetGraph)(int mode);
    /* 0x38 */ void (*pFnReadStatus)();
    /* 0x3C */ int (*pFnDrawSync)(int mode);
} GpuSysFuncs; // Size: 0x40

extern char g_GpuResetGraphInitFormat[]; // "ResetGraph:jtb=%08x,env=%08x\n"
extern char g_GpuResetGraphFormat[]; // "ResetGraph(%d)...\n"
extern char g_GpuSetGraphDebugFormat[]; // "SetGraphDebug:level:%d,type:%d reverse:%d\n"
extern char g_GpuSetGraphReverseFormat[]; // "SetGraphReverse(%d)...\n"
extern char g_GpuSetGraphQueueFormat[]; // "SetGrapQue(%d)...\n"
extern char g_GpuSetDispMaskFormat[]; // "SetDispMask(%d)...\n"
extern char g_GpuDrawSyncFormat[]; // "DrawSync(%d)...\n"
extern char g_GpuClearImageName[]; // "ClearImage"
extern char g_GpuBadRectFormat[]; // "%s:bad RECT"
extern char g_GpuRectFormat[]; // "(%d,%d)-(%d,%d)\n"
extern char g_GpuFuncNameFormat[]; // "%s:"
extern char g_GpuLoadImageName[]; // "LoadImage"
extern char g_GpuStoreImageName[]; // "StoreImage"
extern char g_GpuMoveImageName[]; // "MoveImage"
extern char g_GpuClearOTagFormat[]; // "ClearOTag(%08x,%d)...\n"
extern char g_GpuClearOTagRFormat[]; // "ClearOTagR(%08x,%d)...\n"
extern char g_GpuDrawOTagFormat[]; // "DrawOTag(%08x)...\n"
extern char g_GpuPutDrawEnvFormat[]; // "PutDrawEnv(%08x)...\n"
extern char g_GpuPutDispEnvFormat[]; // "PutDispEnv(%08x)...\n"
extern char g_GpuDrawOTagEnvFormat[]; // "DrawOTagEnv(%08x,%08x)...\n"

extern GpuSysFuncs *g_GpuSysFuncs;
extern u_char g_GraphType;
extern u_char g_GraphQue;
extern u_char g_GraphReverse;
extern char g_GpuTerminatorPrim;

extern short g_GpuScreenWidth;
extern short g_GpuScreenHeight;

// MoveImage's VRAM-to-VRAM copy packet: tag, 0x80000000 command, source,
// destination and size
extern u_long g_GpuMoveImagePacket[5];

extern GpuSysFuncs g_GpuSysFuncsTable; // the driver table g_GpuSysFuncs points at, defined below
extern u_int g_GpuScreenWidthByType[];     // draw-mode table: clip width/height per mode
extern u_int g_GpuScreenHeightByType[];     // draw-mode table: VRAM height per mode

extern void GPU_cw(u_long value);
extern u_char GpuResetGraph(int mode);
extern void SetDrawEnvAligned(DR_ENV *pDrEnv, DRAWENV *pEnv);
extern u_long get_dx(RECT *p);
extern void GpuMemset(void *p, int value, int n);
extern int DMACallback(int id, void (*pCallbackFn)());

DRAWENV* SetDefDrawEnv(DRAWENV* env, int x, int y, int w, int h) {
    int nVideoMode;

    nVideoMode = GetVideoMode();
    env->clip.x = x;
    env->clip.y = y;
    env->clip.w = w;
    env->clip.h = h;
    env->tw.x = 0;
    env->tw.y = 0;
    env->tw.w = 0;
    env->tw.h = 0;
    env->r0 = 0;
    env->g0 = 0;
    env->b0 = 0;
    env->dtd = 1;
    
    if (nVideoMode != MODE_NTSC)
        env->dfe  = h < 0x121;
    else
        env->dfe  = h < 0x101;

    env->ofs[0] = x;
    env->ofs[1] = y;
    env->tpage = 0xA;
    env->isbg = 0;
    return env;
}

DISPENV* SetDefDispEnv(DISPENV* env, int x, int y, int w, int h) {
    env->disp.x = x;
    env->disp.y = y;
    env->disp.w = w;
    env->disp.h = h;
    env->screen.x = 0;
    env->screen.y = 0;
    env->screen.w = 0;
    env->screen.h = 0;
    env->isrgb24 = 0;
    env->isinter = 0;
    env->pad1 = 0;
    env->pad0 = 0;
    return env;
}

u_short GetTPage(int tp, int abr, int x, int y) {
    return getTPage(tp, abr, x, y);
}

u_short GetClut(int x, int y) {
    return getClut(x, y);
}

void DumpTPage(u_short tpage) {
    dumpTPage(tpage);
}

void DumpClut(u_short clut) {
    dumpClut(clut);
}

void* NextPrim(void *p) {
    return nextPrim(p);
}

int IsEndPrim(void *p) {
    return isendprim(p);
}

void AddPrim(void *ot, void *p) {
    addPrim(ot, p);
}

void AddPrims(void *ot, void *p0, void *p1) {
    addPrims(ot, p0, p1);
}

void CatPrim(void *p0, void *p1) {
    setaddr(p0, p1);
}

void TermPrim(void *p) {
    termPrim(p);
}

void SetSemiTrans(void *p, int abe) {
    setSemiTrans(p, abe);
}

void SetShadeTex(void *p, int tge) {
    setShadeTex(p, tge);
}

void SetPolyF3(POLY_F3 *p) {
    setlen(p, 4);
    setcode(p, 0x20);
}

void SetPolyFT3(POLY_FT3 *p) {
    setlen(p, 7);
    setcode(p, 0x24);
}

void SetPolyG3(POLY_G3 *p) {
    setlen(p, 6);
    setcode(p, 0x30);
}

void SetPolyGT3(POLY_GT3 *p) {
    setlen(p, 9);
    setcode(p, 0x34);
}

void SetPolyF4(POLY_F4 *p) {
    setlen(p, 5);
    setcode(p, 0x28);
}

void SetPolyFT4(POLY_FT4 *p) {
    setlen(p, 9);
    setcode(p, 0x2C);
}

void SetPolyG4(POLY_G4 *p) {
    setlen(p, 8);
    setcode(p, 0x38);
}

void SetPolyGT4(POLY_GT4 *p) {
    setlen(p, 12);
    setcode(p, 0x3C);
}

void SetSprt8(SPRT_8 *p) {
    setlen(p, 3);
    setcode(p, 0x74);
}

void SetSprt16(SPRT_16 *p) {
    setlen(p, 3);
    setcode(p, 0x7C);
}

void SetSprt(SPRT *p) {
    setlen(p, 4);
    setcode(p, 0x64);
}

void SetTile1(TILE_1 *p) {
    setlen(p, 2);
    setcode(p, 0x68);
}

void SetTile8(TILE_8 *p) {
    setlen(p, 2);
    setcode(p, 0x70);
}

void SetTile16(TILE_16 *p) {
    setlen(p, 2);
    setcode(p, 0x78);
}

void SetTile(TILE *p) {
    setlen(p, 3);
    setcode(p, 0x60);
}

void SetLineF2(LINE_F2 *p) {
    setlen(p, 3);
    setcode(p, 0x40);
}

void SetLineG2(LINE_G2 *p) {
    setlen(p, 4);
    setcode(p, 0x50);
}

void SetLineF3(LINE_F3 *p) {
    setlen(p, 5);
    setcode(p, 0x48);
    p->pad = 0x55555555;
}

void SetLineG3(LINE_G3 *p) {
    setlen(p, 7);
    setcode(p, 0x58);
    p->pad = 0x55555555;
}

void SetLineF4(LINE_F4 *p) {
    setlen(p, 6);
    setcode(p, 0x4c);
    p->pad = 0x55555555;
}

void SetLineG4(LINE_G4 *p) {
    setlen(p, 9);
    setcode(p, 0x5c);
    p->pad = 0x55555555;
}

void SetDrawTPage(DR_TPAGE *p, int dfe, int dtd, int tpage) {
    setlen(p, 1);
    ((u_long *)(p))[1] = _get_mode(dfe, dtd, tpage);
}

void SetDrawMove(DR_MOVE *p, RECT *rect, int x, int y) {
    int len = 5;

    if (rect->w == 0 || rect->h == 0)
        len = 0;

    setlen(p, len);
    p->code[0] = 0x01000000;
    p->code[1] = 0x80000000;
    *(u_long*)&p->code[2] = *(u_long*)&rect->x;
    *(u_long*)&p->code[3] = (y << 16) | (x & 0xFFFF);
    *(u_long*)&p->code[4] = *(u_long*)&rect->w;
}

void SetDrawLoad(DR_LOAD *p, RECT *rect) {
    u_int len = (rect->w * rect->h + 1) / 2;
    u_int nLen = len + 4;

    if (len >= 13)
        nLen = 0;

    setlen(p, nLen);
    p->code[0] = 0xA0000000;
    *(u_long*)&p->code[1] = *(u_long*)&rect->x;
    *(u_long*)&p->code[2] = *(u_long*)&rect->w;
    p->p[nLen - 4] = 0x01000000;
}

int MargePrim(void *p0, void *p1) {
    u_char *pTag0 = p0;
    u_char *pTag1 = p1;
    int len = pTag0[3] + pTag1[3] + 1;

    if (len >= 0x11)
        return -1;

    pTag0[3] = len;
    *(u_long*)pTag1 = 0;
    return 0;
}

void DumpDrawEnv(DRAWENV *env) {
    g_GpuPrintf("clip (%3d,%3d)-(%d,%d)\n", env->clip.x, env->clip.y, env->clip.w, env->clip.h);
    g_GpuPrintf("ofs  (%3d,%3d)\n", env->ofs[0], env->ofs[1]);
    g_GpuPrintf("tw   (%d,%d)-(%d,%d)\n", env->tw.x, env->tw.y, env->tw.w, env->tw.h);
    g_GpuPrintf("dtd   %d\n", env->dtd);
    g_GpuPrintf("dfe   %d\n", env->dfe);
    dumpTPage(env->tpage);
}

void DumpDispEnv(DISPENV *env) {
    g_GpuPrintf("disp   (%3d,%3d)-(%d,%d)\n", env->disp.x, env->disp.y, env->disp.w, env->disp.h);
    g_GpuPrintf("screen (%3d,%3d)-(%d,%d)\n", env->screen.x, env->screen.y, env->screen.w, env->screen.h);
    g_GpuPrintf("isinter %d\n", env->isinter);
    g_GpuPrintf("isrgb24 %d\n", env->isrgb24);
}

int ResetGraph(int mode) {
    u_char *pLevel;
    u_char nMode;
    u_int *pWidth;
    u_int *pHeight;

    switch (mode & 7) {
    case 0:
    case 3:
        printf(g_GpuResetGraphInitFormat, &g_GpuSysFuncsTable, &g_GraphType);
    case 5:
        pLevel = &g_GraphType;
        GpuMemset(pLevel, 0, 0x80);
        ResetCallback();
        GPU_cw((u_long)g_GpuSysFuncs & 0xFFFFFF);
        nMode = GpuResetGraph(mode);
        *pLevel = nMode;
        g_GraphQue = 1;
        g_GpuScreenWidth = *(pWidth = &g_GpuScreenWidthByType[nMode]);
        g_GpuScreenHeight = *(pHeight = &g_GpuScreenHeightByType[nMode]);
        GpuMemset(pLevel + 0x10, -1, sizeof(DRAWENV));
        GpuMemset(pLevel + 0x6C, -1, sizeof(DISPENV));
        return *pLevel;
    default:
        if (g_GraphDebugLevel >= 2)
            g_GpuPrintf(g_GpuResetGraphFormat, mode);
        g_GpuSysFuncs->pFnResetGraph(1);
        break;
    }
}

int SetGraphReverse(int mode) {
    u_long nStatus;
    u_char *pReverse = &g_GraphReverse;
    int nPrev = *pReverse;

    if (g_GraphDebugLevel >= 2)
        g_GpuPrintf(g_GpuSetGraphReverseFormat, mode);

    *pReverse = mode;
    nStatus = g_GpuSysFuncs->pFnGetOpcodeShadow(8);
    if (*pReverse)
        nStatus |= 0x8000080;
    else
        nStatus |= 0x8000000;
    g_GpuSysFuncs->pFnWriteGp1(nStatus);

    if (g_GraphType == 2) {
        GpuSysFuncs *pSys = g_GpuSysFuncs;
        u_long nMode = 0x20000504;

        if (g_GraphReverse)
            nMode = 0x20000501;
        pSys->pFnWriteGp1(nMode);
    }
    return nPrev;
}

int SetGraphDebug(int level) {
    u_char *pLevel = &g_GraphDebugLevel;
    int nPrev = *pLevel;
    u_char nLevel = level;

    *pLevel = level;
    if (nLevel)
        g_GpuPrintf(&g_GpuSetGraphDebugFormat, nLevel, g_GraphType, g_GraphReverse);
    return nPrev;
}

int SetGraphQue(int que) {
    u_char *pQue = &g_GraphQue;
    int nPrev = *pQue;

    if (g_GraphDebugLevel >= 2)
        g_GpuPrintf(&g_GpuSetGraphQueueFormat, que);

    if (que != *pQue) {
        g_GpuSysFuncs->pFnResetGraph(1);
        *pQue = que;
        DMACallback(2, 0);
    }
    return nPrev;
}

int GetGraphType(void) {
    return g_GraphType;
}

int GetGraphDebug(void) {
    return g_GraphDebugLevel;
}

extern char g_GpuDrawSyncCallbackFormat; // "DrawSyncCallback(%08x)...\n"
u_long DrawSyncCallback(void (*pCallbackFn)()) {
    void (*pPrevCallbackFn)();

    if (g_GraphDebugLevel >= 2)
        g_GpuPrintf(&g_GpuDrawSyncCallbackFormat, pCallbackFn);

    pPrevCallbackFn = g_DrawSyncCallbackFn;
    g_DrawSyncCallbackFn = pCallbackFn;
    return (u_long) pPrevCallbackFn;
}

void SetDispMask(int mask) {
    u_char *pLevel = &g_GraphDebugLevel;

    if (*pLevel >= 2)
        g_GpuPrintf(&g_GpuSetDispMaskFormat, mask);

    // 0x6A past the debug level is g_GpuDispEnv; the original reaches it from here
    if (mask == 0)
        GpuMemset(pLevel + 0x6A, -1, sizeof(DISPENV));

    g_GpuSysFuncs->pFnWriteGp1(mask ? 0x03000000 : 0x03000001);
}

int DrawSync(int mode) {
    if (g_GraphDebugLevel >= 2)
        g_GpuPrintf(&g_GpuDrawSyncFormat, mode);

    return g_GpuSysFuncs->pFnDrawSync(mode);
}

int CheckPrim(char *name, u_long *pRect) {
    RECT *rect = (RECT*)pRect;

    switch (g_GraphDebugLevel) {
    case 1:
        if (rect->w > g_GpuScreenWidth || rect->w + rect->x > g_GpuScreenWidth ||
            rect->y > g_GpuScreenHeight || rect->y + rect->h > g_GpuScreenHeight ||
            rect->w <= 0 || rect->x < 0 || rect->y < 0 || rect->h <= 0) {
            g_GpuPrintf(g_GpuBadRectFormat, name);
            g_GpuPrintf(g_GpuRectFormat, rect->x, rect->y, rect->w, rect->h);
        }
        break;
    case 2:
        g_GpuPrintf(g_GpuFuncNameFormat, name);
        g_GpuPrintf(g_GpuRectFormat, rect->x, rect->y, rect->w, rect->h);
        break;
    }
}

int ClearImage(RECT *rect, u_char r, u_char g, u_char b) {
    CheckPrim(g_GpuClearImageName, (u_long*)rect);
    return g_GpuSysFuncs->pFnAddQueueWithArg(g_GpuSysFuncs->pFnClearImage, rect, 8, (b << 16) | (g << 8) | r);
}


int ClearImage2(RECT *rect, u_char r, u_char g, u_char b) {
    CheckPrim(g_GpuClearImageName, (u_long*)rect);
    return g_GpuSysFuncs->pFnAddQueueWithArg(g_GpuSysFuncs->pFnClearImage, rect, 8, 0x80000000 | (b << 16) | (g << 8) | r);
}

int LoadImage(RECT *rect, u_long *p) {
    CheckPrim(g_GpuLoadImageName, (u_long*)rect);
    return g_GpuSysFuncs->pFnAddQueueWithArg(g_GpuSysFuncs->pFnLoadImage, rect, 8, (u_long)p);
}

int StoreImage(RECT *rect, u_long *p) {
    CheckPrim(g_GpuStoreImageName, (u_long*)rect);
    return g_GpuSysFuncs->pFnAddQueueWithArg(g_GpuSysFuncs->pFnStoreImage, rect, 8, (u_long)p);
}

int MoveImage(RECT *rect, int x, int y) {
    CheckPrim(g_GpuMoveImageName, (u_long*)rect);

    if (rect->w == 0 || rect->h == 0)
        return -1;

    g_GpuMoveImagePacket[2] = *(u_long*)&rect->x;
    g_GpuMoveImagePacket[3] = (y << 16) | (x & 0xFFFF);
    g_GpuMoveImagePacket[4] = *(u_long*)&rect->w;
    return g_GpuSysFuncs->pFnAddQueueWithArg(g_GpuSysFuncs->pFnSendLinkedList, g_GpuMoveImagePacket, sizeof(g_GpuMoveImagePacket), 0);
}

u_long* ClearOTag(u_long *ot, int n) {
    if (g_GraphDebugLevel >= 2)
        g_GpuPrintf(g_GpuClearOTagFormat, ot, n);

    if (--n != 0) {
        do {
            n--;
            *(u_char*)((u_char*)ot + 3) = 0;
            setaddr(ot, ot + 1);
            ot++;
        } while (n != 0);
    }
    *(u_long*)ot = (u_long)&g_GpuTerminatorPrim & 0xFFFFFF;
    return ot;
}

u_long* ClearOTagR(u_long *ot, int n) {
    if (g_GraphDebugLevel >= 2)
        g_GpuPrintf(g_GpuClearOTagRFormat, ot, n);

    g_GpuSysFuncs->pFnSendOrderedTable(ot, n);
    *(u_long*)ot = (u_long)&g_GpuTerminatorPrim & 0xFFFFFF;
    return ot;
}

void DrawPrim(void *p) {
    u_char len = *(u_char*)((u_char*)p + 3);

    g_GpuSysFuncs->pFnDrawSync(0);
    g_GpuSysFuncs->pFnSendWords((u_char*)p + 4, len);
}

void DrawOTag(u_long *p) {
    if (g_GraphDebugLevel >= 2)
        g_GpuPrintf(g_GpuDrawOTagFormat, p);

    g_GpuSysFuncs->pFnAddQueueWithArg(g_GpuSysFuncs->pFnSendLinkedList, p, 0, 0);
}

DRAWENV* PutDrawEnv(DRAWENV *env) {
    char *pLevel = &g_GraphDebugLevel;

    if (*pLevel >= 2)
        g_GpuPrintf(g_GpuPutDrawEnvFormat, env);

    SetDrawEnvAligned(&env->dr_env, env);
    env->dr_env.tag |= 0xFFFFFF;
    g_GpuSysFuncs->pFnAddQueueWithArg(g_GpuSysFuncs->pFnSendLinkedList, &env->dr_env, sizeof(DR_ENV), 0);
    // 0xE past the debug level is g_GpuDrawEnv; the original reaches it from here
    *(DRAWENV*)(pLevel + 0xE) = *env;
    return env;
}

void DrawOTagEnv(u_long *ot, DRAWENV *env) {
    char *pLevel = &g_GraphDebugLevel;

    if (*pLevel >= 2)
        g_GpuPrintf(g_GpuDrawOTagEnvFormat, ot, env);

    SetDrawEnvAligned(&env->dr_env, env);
    env->dr_env.tag = (env->dr_env.tag & 0xFF000000) | ((u_long)ot & 0xFFFFFF);
    g_GpuSysFuncs->pFnAddQueueWithArg(g_GpuSysFuncs->pFnSendLinkedList, &env->dr_env, sizeof(DR_ENV), 0);
    // 0xE past the debug level is g_GpuDrawEnv; the original reaches it from here
    *(DRAWENV*)(pLevel + 0xE) = *env;
}

DRAWENV* GetDrawEnv(DRAWENV* env) {
    memcpy(env, &g_GpuDrawEnv, sizeof(DRAWENV));
    return env;
}

DISPENV* PutDispEnv(DISPENV *env) {
    u_long hw = 0x08000000;
    s32 x0;
    s32 x1;
    s32 y0;
    s32 y1;
    u_long nCmd;

    if (g_GraphDebugLevel >= 2)
        g_GpuPrintf(g_GpuPutDispEnvFormat, env);

    if (g_GraphType == 1 || g_GraphType == 2)
        nCmd = ((env->disp.y & 0xFFF) << 12) | (get_dx(&env->disp) & 0xFFF) | 0x05000000;
    else
        nCmd = ((env->disp.y & 0x3FF) << 10) | (env->disp.x & 0x3FF) | 0x05000000;
    g_GpuSysFuncs->pFnWriteGp1(nCmd);

    if (g_GpuDispEnv.screen.x != env->screen.x ||
        g_GpuDispEnv.screen.y != env->screen.y ||
        g_GpuDispEnv.screen.w != env->screen.w ||
        g_GpuDispEnv.screen.h != env->screen.h) {
        env->pad0 = GetVideoMode();
        x0 = env->screen.x * 10 + 0x260;
        y0 = env->screen.y + (env->pad0 ? 0x13 : 0x10);
        x1 = env->screen.w ? x0 + env->screen.w * 10 : x0 + 0xA00;
        y1 = env->screen.h ? y0 + env->screen.h : y0 + 0xF0;
        x0 = (x0 < 0x1F4) ? 0x1F4 : ((x0 >= 0xCDB) ? 0xCDA : x0);
        x1 = (x1 < x0 + 0x50) ? (x0 + 0x50) : ((x1 >= 0xCDB) ? 0xCDA : x1);
        y0 = (y0 < 0x10) ? 0x10 : (env->pad0 ? (y0 >= 0x137) : (y0 >= 0x101)) ? (env->pad0 ? 0x136 : 0x100) : y0;
        y1 = (y1 < y0 + 2) ? (y0 + 2) : (env->pad0 ? (y1 >= 0x139) : (y1 >= 0x103)) ? (env->pad0 ? 0x138 : 0x102) : y1;
        g_GpuSysFuncs->pFnWriteGp1(0x06000000 | ((x1 & 0xFFF) << 12) | (x0 & 0xFFF));
        g_GpuSysFuncs->pFnWriteGp1(0x07000000 | ((y1 & 0x3FF) << 10) | (y0 & 0x3FF));
    }

    if (*(u_long*)&g_GpuDispEnv.isinter != *(u_long*)&env->isinter ||
        g_GpuDispEnv.disp.x != env->disp.x || g_GpuDispEnv.disp.y != env->disp.y ||
        g_GpuDispEnv.disp.w != env->disp.w || g_GpuDispEnv.disp.h != env->disp.h) {
        env->pad0 = GetVideoMode();
        if (env->pad0 == 1)
            hw |= 0x08;
        if (env->isrgb24)
            hw |= 0x10;
        if (env->isinter)
            hw |= 0x20;
        if (g_GraphReverse)
            hw |= 0x80;
        if (env->disp.w < 0x119)
            ;
        else if (env->disp.w < 0x161)
            hw |= 0x01;
        else if (env->disp.w < 0x191)
            hw |= 0x40;
        else if (env->disp.w < 0x231)
            hw |= 0x02;
        else
            hw |= 0x03;
        if (env->disp.h < (env->pad0 ? 0x121 : 0x101))
            ;
        else
            hw |= 0x24;
        g_GpuSysFuncs->pFnWriteGp1(hw);
    }

    memcpy(&g_GpuDispEnv, env, sizeof(DISPENV));
    return env;
}

DISPENV* GetDispEnv(DISPENV* env) {
    memcpy(env, &g_GpuDispEnv, sizeof(DISPENV));
    return env;
}

// The driver functions of g_GpuSysFuncsTable, in libgpu_b.c and libgpu_c.c.
extern int _addque(void (*pFunc)(u_long *p0, u_long *p1), u_long *p, u_long *arg);
extern int _addque2(void (*pFunc)(u_long *p0, u_long *p1), u_long *p, int n, u_long *arg);
extern int GpuClearImageByDma(RECT *rect, u_long color);
extern void GpuWriteGp1(u_long value);
extern int GpuSendWordsByCpu(u_long *src, int n);
extern void GpuSendLinkedListByDma(u_long value);
extern int GpuStoreImageByDma(RECT *rect, u_long *p);
extern int GpuLoadImageByDma(RECT *rect, u_long *p);
extern int _exeque(void);
extern u_char GpuGetOpcodeShadow(int index);
extern int GpuSendOrderedTable(u_long *ot, int n);
extern u_long GpuGetInfo(u_long value);
extern u_long GpuReadStatus(void);
extern int GpuDrawSync(int mode);

// .data
// The driver functions g_GpuSysFuncs dispatches through.
GpuSysFuncs g_GpuSysFuncsTable = {
    "$Id: sys.c,v 1.129 1996/12/25 03:36:20 noda Exp $",
    (void (*)())_addque,
    (int (*)(u_long, void *, int, u_long))_addque2,
    (u_long)GpuClearImageByDma,
    GpuWriteGp1,
    (void (*)(void *, int))GpuSendWordsByCpu,
    (u_long)GpuSendLinkedListByDma,
    (u_long)GpuStoreImageByDma,
    (u_long)GpuLoadImageByDma,
    (void (*)())_exeque,
    (u_long (*)(int))GpuGetOpcodeShadow,
    (void (*)(u_long *, int))GpuSendOrderedTable,
    (void (*)())GpuGetInfo,
    (void (*)(int))GpuResetGraph,
    (void (*)())GpuReadStatus,
    (int (*)(int))GpuDrawSync,
};
GpuSysFuncs* g_GpuSysFuncs = &g_GpuSysFuncsTable;
int (*g_GpuPrintf)(char*, ...) = printf;
