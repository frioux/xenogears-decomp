#include "common.h"
#include "psyq/libgpu.h"

extern u_long GpuGetInfo(u_long value);
extern void GpuSendLinkedListByDma(u_long value);

// GPU driver vtable, selected by the video mode (see libgpu.c)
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
    /* 0x38 */ u_int (*pFnReadStatus)();
    /* 0x3C */ int (*pFnDrawSync)(int mode);
} GpuSysFuncs; // Size: 0x40

extern GpuSysFuncs *g_GpuSysFuncs;
extern u_char g_GraphType;
extern s16 g_GpuScreenWidth;
extern s16 g_GpuScreenHeight;
extern u_char g_GraphReverse;

extern volatile u_long *g_GpuGp0Port; // GP0: commands written here, GPUREAD read here
extern volatile u_long *g_GpuGp1Port; // GP1: status read here, GP1 commands written here
extern u_long *g_GpuDma2Madr;
extern u_long *g_GpuDma2Bcr;
extern volatile u_long *g_GpuDma2Chcr;
extern u_long *g_GpuDma6Madr;
extern u_long *g_GpuDma6Bcr;
extern volatile u_long *g_GpuDma6Chcr;
extern u_long *g_GpuDmaDpcr;

extern u_char g_GpuOpcodeShadow[]; // one byte per GP0 command

extern int _addque2(void (*pFunc)(u_long *p0, u_long *p1), u_long *p, int n, u_long *arg);
extern void GpuStartTimeout(void);
extern int GpuCheckTimeout(void);
extern u_long get_cs(s16 x, s16 y);
extern u_long get_ce(s16 x, s16 y);
extern u_long DrawMode(int dfe, int dtd, u_short tpage);
extern u_long get_ofs(s16 x, s16 y);
extern u_long GpuPackTexWindow(RECT *tw);

int GetODE(void) {
    return g_GpuSysFuncs->pFnReadStatus() >> 31;
}

void SetTexWindow(DR_TWIN *p, RECT *tw) {
    setlen(p, 2);
    *(u_long*)&p->code[0] = GpuPackTexWindow(tw);
    *(u_long*)&p->code[1] = 0;
}

void SetDrawArea(DR_AREA *p, RECT *pt) {
    setlen(p, 2);
    *(u_long*)&p->code[0] = get_cs(pt->x, pt->y);
    *(u_long*)&p->code[1] = get_ce((s16)(pt->x + pt->w - 1), (s16)(pt->y + pt->h - 1));
}

void SetDrawOffset(DR_OFFSET *p, u_short *ofs) {
    setlen(p, 2);
    p->code[0] = get_ofs(ofs[0], ofs[1]);
    p->code[1] = 0;
}

void SetPriority(DR_MODE *p, int dfe, int dtd) {
    setlen(p, 2);
    *(u_long*)&p->code[0] = 0xE6000000 | (dfe ? 0x2 : 0) | (dtd ? 0x1 : 0);
    *(u_long*)&p->code[1] = 0;
}

void SetDrawMode(DR_MODE *p, int dfe, int dtd, int tpage, RECT *tw) {
    setlen(p, 2);
    *(u_long*)&p->code[0] = DrawMode(dfe, dtd, tpage);
    *(u_long*)&p->code[1] = GpuPackTexWindow(tw);
}

void SetDrawEnv(DR_ENV *drEnv, DRAWENV *env) {
    u_long *p = (u_long *)drEnv;
    RECT rect;
    int n;

    p[1] = get_cs(env->clip.x, env->clip.y);
    p[2] = get_ce((s16)(env->clip.w + env->clip.x - 1), (s16)(env->clip.y + env->clip.h - 1));
    p[3] = get_ofs(env->ofs[0], env->ofs[1]);
    p[4] = DrawMode(env->dfe, env->dtd, env->tpage);
    p[5] = GpuPackTexWindow(&env->tw);
    p[6] = 0xE6000000;
    n = 7;
    if (env->isbg) {
        rect.x = env->clip.x;
        rect.y = env->clip.y;
        rect.w = env->clip.w;
        rect.h = env->clip.h;
        rect.w = rect.w < 0 ? 0 : (rect.w > g_GpuScreenWidth - 1 ? g_GpuScreenWidth - 1 : rect.w);
        rect.h = rect.h < 0 ? 0 : (rect.h > g_GpuScreenHeight - 1 ? g_GpuScreenHeight - 1 : rect.h);
        rect.x -= env->ofs[0];
        rect.y -= env->ofs[1];
        p[n++] = 0x60000000 | (env->b0 << 16) | (env->g0 << 8) | env->r0;
        p[n++] = *(u_long *)&rect.x;
        p[n++] = *(u_long *)&rect.w;
        rect.x += env->ofs[0];
        rect.y += env->ofs[1];
    }
    setlen(p, n - 1);
}

void SetDrawEnvAligned(DR_ENV *drEnv, DRAWENV *env) {
    u_long *p = (u_long *)drEnv;
    RECT rect;
    int n;

    p[1] = get_cs(env->clip.x, env->clip.y);
    p[2] = get_ce((s16)(env->clip.w + env->clip.x - 1), (s16)(env->clip.y + env->clip.h - 1));
    p[3] = get_ofs(env->ofs[0], env->ofs[1]);
    p[4] = DrawMode(env->dfe, env->dtd, env->tpage);
    p[5] = GpuPackTexWindow(&env->tw);
    p[6] = 0xE6000000;
    n = 7;
    if (env->isbg) {
        rect.x = env->clip.x;
        rect.y = env->clip.y;
        rect.w = env->clip.w;
        rect.h = env->clip.h;
        rect.w = rect.w < 0 ? 0 : (rect.w > g_GpuScreenWidth - 1 ? g_GpuScreenWidth - 1 : rect.w);
        rect.h = rect.h < 0 ? 0 : (rect.h > g_GpuScreenHeight - 1 ? g_GpuScreenHeight - 1 : rect.h);
        if ((rect.x & 0x3F) != 0 || (rect.w & 0x3F) != 0) {
            rect.x -= env->ofs[0];
            rect.y -= env->ofs[1];
            p[n++] = 0x60000000 | (env->b0 << 16) | (env->g0 << 8) | env->r0;
            p[n++] = *(u_long *)&rect.x;
            p[n++] = *(u_long *)&rect.w;
            rect.x += env->ofs[0];
            rect.y += env->ofs[1];
        } else {
            p[n++] = 0x02000000 | (env->b0 << 16) | (env->g0 << 8) | env->r0;
            p[n++] = *(u_long *)&rect.x;
            p[n++] = *(u_long *)&rect.w;
        }
    }
    setlen(p, n - 1);
}

u_long DrawMode(int dfe, int dtd, u_short tpage) {
    u_long mode;
    u_long tp;

    /* retail keeps the 320-wide test and the tpage word in one register: reuse tp */
    tp = g_GraphType == 1 || g_GraphType == 2;
    if (tp) {
        mode = 0xE1000000;
        if (dtd)
            mode |= 0x800;
        tp = tpage & 0x27FF;
        if (dfe)
            tp |= 0x1000;
    } else {
        mode = 0xE1000000;
        if (dtd)
            mode |= 0x200;
        tp = tpage & 0x9FF;
        if (dfe)
            tp |= 0x400;
    }
    return mode | tp;
}

/* SDK sys.c: the drawing area and offset GP0 words. */
u_long get_cs(s16 x, s16 y) {
    limitRange(x, 0, g_GpuScreenWidth - 1);
    limitRange(y, 0, g_GpuScreenHeight - 1);
    if (g_GraphType == 1 || g_GraphType == 2) {
        return 0xE3000000 | ((y & 0xFFF) << 12) | (x & 0xFFF);
    } else {
        return 0xE3000000 | ((y & 0x3FF) << 10) | (x & 0x3FF);
    }
}

u_long get_ce(s16 x, s16 y) {
    limitRange(x, 0, g_GpuScreenWidth - 1);
    limitRange(y, 0, g_GpuScreenHeight - 1);
    if (g_GraphType == 1 || g_GraphType == 2) {
        return 0xE4000000 | ((y & 0xFFF) << 12) | (x & 0xFFF);
    } else {
        return 0xE4000000 | ((y & 0x3FF) << 10) | (x & 0x3FF);
    }
}

u_long get_ofs(s16 x, s16 y) {
    if (g_GraphType == 1 || g_GraphType == 2) {
        return 0xE5000000 | ((y & 0xFFF) << 12) | (x & 0xFFF);
    } else {
        return 0xE5000000 | ((y & 0x7FF) << 11) | (x & 0x7FF);
    }
}

u_long GpuPackTexWindow(RECT *tw) {
    u_long t[4]; /* load-bearing: the four dead stack stores of retail's frame */
    u_long ret;

    if (tw == 0) {
        ret = 0;
        goto done;
    }
    t[0] = (tw->x & 0xFF) >> 3;
    t[2] = (~(tw->w - 1) & 0xFF) >> 3;
    t[1] = (tw->y & 0xFF) >> 3;
    t[3] = (~(tw->h - 1) & 0xFF) >> 3;
    ret = 0xE2000000 | (t[1] << 15) | (t[0] << 10) | (t[3] << 5) | t[2];
done:
    return ret;
}

/* SDK sys.c: the display start x for PutDispEnv. */
u_long get_dx(RECT *p) {
    switch (g_GraphType) {
    case 1:
        return g_GraphReverse ? 0x400 - p->x - p->w : p->x;
    case 2:
        return g_GraphReverse ? 0x400 - p->x - p->w / 2 : p->x / 2;
    default:
        return p->x;
    }
}

u_long GpuReadStatus(void) {
    return *g_GpuGp1Port;
}

int GpuSendOrderedTable(u_long *ot, int n) {
    *g_GpuDmaDpcr |= 0x08000000;
    *g_GpuDma6Chcr = 0;
    *g_GpuDma6Madr = (u_long)&ot[n - 1];
    *g_GpuDma6Bcr = n;
    *g_GpuDma6Chcr = 0x11000002;
    GpuStartTimeout();
    while (*g_GpuDma6Chcr & 0x1000000) {
        if (GpuCheckTimeout())
            return -1;
    }
    return n;
}

/* The clear-with-colour packet this GPU driver entry DMAs from a static buffer:
   the fill node, linked by its tag to the 3-word node that restores the draw area
   and offset the fill had to overwrite. g_GpuSysFuncsTable holds this function's
   address in the g_GpuSysFuncs.pFnClearImage slot that ClearImage/ClearImage2 pass to the
   DMA sender. */
extern u_long g_GpuClearPacket[9]; // tag + 8 words
extern u_long g_GpuClearRestorePacket[4]; // tag + 3 words

int GpuClearImageByDma(RECT *rect, u_long color) {
    limitRange(rect->w, 0, g_GpuScreenWidth - 1);
    limitRange(rect->h, 0, g_GpuScreenHeight - 1);

    /* A 0x60 fill is shifted by the drawing offset, so the draw area has to be set
       to the whole screen first and put back afterwards; a rectangle aligned to 64
       fills unscaled (0x02) and needs neither. */
    if ((rect->x & 0x3F) != 0 || (rect->w & 0x3F) != 0) {
        /* load-bearing: written inline, cc1 folds 0xE1000000 onto the status read
           and the result lands in the wrong register (96.03%) */
        u_long drawMode;

        drawMode = (color >> 31 << 10) | 0xE1000000;
        g_GpuClearPacket[0] = 0x08000000 | ((u_long)g_GpuClearRestorePacket & 0xFFFFFF);
        g_GpuClearPacket[1] = 0xE3000000;
        g_GpuClearPacket[2] = 0xE4FFFFFF;
        g_GpuClearPacket[3] = 0xE5000000;
        g_GpuClearPacket[4] = 0xE6000000;
        g_GpuClearPacket[5] = (*g_GpuGp1Port & 0x7FF) | drawMode;
        g_GpuClearPacket[6] = 0x60000000 | (color & 0xFFFFFF);
        g_GpuClearPacket[7] = *(u_long *)&rect->x;
        g_GpuClearPacket[8] = *(u_long *)&rect->w;
        g_GpuClearRestorePacket[0] = 0x03FFFFFF;
        g_GpuClearRestorePacket[1] = 0xE3000000 | GpuGetInfo(3);
        g_GpuClearRestorePacket[2] = 0xE4000000 | GpuGetInfo(4);
        g_GpuClearRestorePacket[3] = 0xE5000000 | GpuGetInfo(5);
    } else {
        /* load-bearing: written inline, cc1 folds 0xE1000000 onto the status read
           and the result lands in the wrong register (96.03%) */
        u_long drawMode;

        drawMode = (color >> 31 << 10) | 0xE1000000;
        g_GpuClearPacket[0] = 0x05FFFFFF;
        g_GpuClearPacket[1] = 0xE6000000;
        g_GpuClearPacket[2] = (*g_GpuGp1Port & 0x7FF) | drawMode;
        g_GpuClearPacket[3] = 0x02000000 | (color & 0xFFFFFF);
        g_GpuClearPacket[4] = *(u_long *)&rect->x;
        g_GpuClearPacket[5] = *(u_long *)&rect->w;
    }
    GpuSendLinkedListByDma((u_long)g_GpuClearPacket);
    return 0;
}

/* LoadImage: the `mode = 0` local is real -- retail keeps the `beqz $s5` for it and
   picks the 0xA0/0xB0 command at the store. Both waits run `while (!(status & bit))`:
   the GPU asserts DMA request/ready, so the loop exits when the bit is SET. */
int GpuLoadImageByDma(RECT *rect, u_long *p) {
    int total;
    int size;
    int blocks;
    int rest;
    int mode;

    GpuStartTimeout();
    mode = 0;
    rect->w = rect->w < 0 ? 0 : (rect->w > g_GpuScreenWidth ? g_GpuScreenWidth : rect->w);
    rect->h = rect->h < 0 ? 0 : (rect->h > g_GpuScreenHeight ? g_GpuScreenHeight : rect->h);
    total = rect->w * rect->h + 1;
    size = total / 2;
    if (size <= 0)
        return -1;
    rest = size >> 4;
    rest = size - rest * 16;
    blocks = size >> 4;
    while (!(*g_GpuGp1Port & 0x04000000)) {
        if (GpuCheckTimeout())
            return -1;
    }
    *g_GpuGp1Port = 0x04000000;
    *g_GpuGp0Port = 0x01000000;
    *g_GpuGp0Port = mode ? 0xB0000000 : 0xA0000000;
    *g_GpuGp0Port = *(u_long *)&rect->x;
    *g_GpuGp0Port = *(u_long *)&rect->w;
    while (--rest != -1)
        *g_GpuGp0Port = *p++;
    if (blocks != 0) {
        *g_GpuGp1Port = 0x04000002;
        *g_GpuDma2Madr = (u_long)p;
        *g_GpuDma2Bcr = (blocks << 16) | 0x10;
        *g_GpuDma2Chcr = 0x01000201;
    }
    return 0;
}

/* StoreImage: the mirror of LoadImage -- same clamp, same split into 16-word DMA
   blocks plus a CPU-sent tail, but the tail reads GPUREAD and the DMA runs
   GPUREAD -> CPU, so it waits on bit 0x08000000 after the 0xC0 command and there
   is no bg/mode argument (hence no $s5 and a 0x48 frame). */
int GpuStoreImageByDma(RECT *rect, u_long *p) {
    int total;
    int size;
    int blocks;
    int rest;

    GpuStartTimeout();
    rect->w = rect->w < 0 ? 0 : (rect->w > g_GpuScreenWidth ? g_GpuScreenWidth : rect->w);
    rect->h = rect->h < 0 ? 0 : (rect->h > g_GpuScreenHeight ? g_GpuScreenHeight : rect->h);
    total = rect->w * rect->h + 1;
    size = total / 2;
    if (size <= 0)
        return -1;
    /* load-bearing: rest doubles as the block count so cc1 keeps the copy */
    rest = size >> 4;
    rest = size - rest * 16;
    blocks = size >> 4;
    while (!(*g_GpuGp1Port & 0x04000000)) {
        if (GpuCheckTimeout())
            return -1;
    }
    *g_GpuGp1Port = 0x04000000;
    *g_GpuGp0Port = 0x01000000;
    *g_GpuGp0Port = 0xC0000000;
    *g_GpuGp0Port = *(u_long *)&rect->x;
    *g_GpuGp0Port = *(u_long *)&rect->w;
    while (!(*g_GpuGp1Port & 0x08000000)) {
        if (GpuCheckTimeout())
            return -1;
    }
    while (--rest != -1)
        *p++ = *g_GpuGp0Port;
    if (blocks != 0) {
        *g_GpuGp1Port = 0x04000003;
        *g_GpuDma2Madr = (u_long)p;
        *g_GpuDma2Bcr = (blocks << 16) | 0x10;
        *g_GpuDma2Chcr = 0x01000200;
    }
    return 0;
}

void GpuWriteGp1(u_long value) {
    *g_GpuGp1Port = value;
    g_GpuOpcodeShadow[value >> 24] = value;
}

u_char GpuGetOpcodeShadow(int index) {
    return g_GpuOpcodeShadow[index];
}

int GpuSendWordsByCpu(u_long *src, int n) {
    int i;

    *g_GpuGp1Port = 0x04000000;
    for (i = n - 1; i != -1; i--)
        *g_GpuGp0Port = *src++;
    return 0;
}

void GpuSendLinkedListByDma(u_long value) {
    *g_GpuGp1Port = 0x04000002;
    *g_GpuDma2Madr = value;
    *g_GpuDma2Bcr = 0;
    *g_GpuDma2Chcr = 0x01000401;
}

u_long GpuGetInfo(u_long value) {
    *g_GpuGp1Port = value | 0x10000000;
    return *g_GpuGp0Port & 0xFFFFFF;
}

int _addque(void (*pFunc)(u_long *p0, u_long *p1), u_long *p, u_long *arg) {
    return _addque2(pFunc, p, 0, arg);
}
