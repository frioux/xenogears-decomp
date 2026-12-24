#ifndef _XENO_GPU_DRIVER_H
#define _XENO_GPU_DRIVER_H

#include "common.h"
#include "psyq/libgpu.h"

// GPU driver vtable, selected by the video mode (0x80056888, one entry per
// function; entries 3/6/7/8 hold addresses)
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

#endif
