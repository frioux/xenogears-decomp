#include "common.h"
#include "psyq/interrupts.h"
#include "psyq/libapi.h"
#include "psyq/stdio.h"

extern void HookEntryInt(u_short* buf);
extern void ResetEntryInt(void);

static void memclrIntr(void(**callbacks)(void), unsigned int numCallbacks);
extern void trapIntr(void);

// Adapted from https://github.com/sozud/psy-q-decomp

#define INTR_HANDLER_COUNT 11
#define INTR_TIMEOUT_LIMIT 0x800


int setjmp(int*);
SetVsyncIntrCallback_t startIntrVSync();
VoidCallback_t setIntrDMA(int index, VoidCallback_t callback);
void trapIntrDMA(void);

void ChangeClearRCnt(int, int);

long long startIntrDMA();

/*
static InterruptEnvironment_t g_InterruptEnvironment = {
    0,
    0,
    {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL},
    0,
    0,
    0,
};

static InterruptControl_t g_InterruptControl = {
    "$$Id: intr.c,v 1.76 1997/02/12 12:45:05 makoto Exp $",
    0,
    setIntr,
    startIntr,
    stopIntr,
    0,
    restartIntr,
    &g_InterruptEnvironment
};
*/



void* ResetCallback(void) { 
    return g_pInterruptControl->intrResetHandler();
}

void InterruptCallback(unsigned int irq, VoidCallback_t fn) {
    g_pInterruptControl->setIntrHandler(irq, fn);
}

VoidCallback_t DMACallback(int dma, VoidCallback_t fn) {
    return g_pInterruptControl->setDMAIntrCallback(dma, fn);
}

void VSyncCallback(VoidCallback_t fn) {
    g_pInterruptControl->setVsyncIntrCallback(4, fn);
}

int VSyncCallbacks(int ch, VoidCallback_t fn) {
    return (int)g_pInterruptControl->setVsyncIntrCallback(ch, fn);
}

void* StopCallback(void) {
    return g_pInterruptControl->intrStopHandler(); 
}

void* RestartCallback(void) {
    return g_pInterruptControl->intrRestartHandler(); 
}

int CheckCallback(void) { 
    return g_InterruptEnvironment.inInterrupt; 
}

u_short GetIntrMask(void) { 
    return *g_pI_MASK; 
}

u_short SetIntrMask(u_short newMask) {
    u_short mask;

    mask = *g_pI_MASK;
    *g_pI_MASK = newMask;
    return mask;
}

void* startIntr() {
    if (g_InterruptEnvironment.interruptsInitialized)
        return NULL;
    
    *g_pI_STAT = *g_pI_MASK = 0;
    *g_pDMA_DPCR = 0x33333333;
    memclrIntr(&g_InterruptEnvironment, sizeof(g_InterruptEnvironment) / sizeof(int));
    if (setjmp(g_InterruptEnvironment.buf))
        trapIntr();
    
    g_InterruptEnvironment.buf[JB_SP] = (int)&g_InterruptEnvironment.stack[1004];
    HookEntryInt((u_short*)g_InterruptEnvironment.buf);
    g_InterruptEnvironment.interruptsInitialized = 1;
    g_pInterruptControl->setVsyncIntrCallback = (void *(*)(unsigned int, VoidCallback_t))startIntrVSync();
    g_pInterruptControl->setDMAIntrCallback = (void *(*)(unsigned int, VoidCallback_t))startIntrDMA();
    _96_remove();
    ExitCriticalSection();
    return &g_InterruptEnvironment;
}

extern char g_IntrUnexpectedFormat; // "unexpected interrupt(%04x)\n"
extern char g_IntrTimeoutFormat; // "intr timeout(%04x:%04x)\n"

// The original object reaches these two fields through their own symbols at
// g_InterruptEnvironment+2 and +0x30, not through the struct base.
extern u_short g_IntrInHandler; // inInterrupt
extern u_short g_IntrEnabledMask; // enabledInterruptsMask

void trapIntr(void) {
    int i;
    u_short mask;

    if (g_InterruptEnvironment.interruptsInitialized == 0) {
        printf(&g_IntrUnexpectedFormat, *g_pI_STAT);
        ReturnFromException();
    }

    g_IntrInHandler = 1;
    while ((mask = g_IntrEnabledMask & *g_pI_STAT & *g_pI_MASK) != 0) {
        for (i = 0; mask && i < INTR_HANDLER_COUNT; ++i, mask >>= 1) {
            if (mask & 1) {
                *g_pI_STAT = ~(1 << i);
                if (g_InterruptEnvironment.handlers[i]) {
                    g_InterruptEnvironment.handlers[i]();
                }
            }
        }
    }

    if (*g_pI_STAT & *g_pI_MASK) {
        if (g_IntrTimeoutCount++ > INTR_TIMEOUT_LIMIT) {
            printf(&g_IntrTimeoutFormat, *g_pI_STAT, *g_pI_MASK);
            g_IntrTimeoutCount = 0;
            *g_pI_STAT = 0;
        }
    } else {
        g_IntrTimeoutCount = 0;
    }

    g_IntrInHandler = 0;
    ReturnFromException();
}

VoidCallback_t setIntr(int index, VoidCallback_t fn) {
    VoidCallback_t pHandlerFn;
    u_short nMask;
    int nNewMask;

    pHandlerFn = g_InterruptEnvironment.handlers[index];
    if ((fn != pHandlerFn) && g_InterruptEnvironment.interruptsInitialized) {
        nMask = *g_pI_MASK;
        *g_pI_MASK = 0;
        nNewMask = nMask & 0xFFFF;
        if (fn != NULL) {
            g_InterruptEnvironment.handlers[index] = fn;
            nNewMask = nNewMask | (1 << index);
            g_InterruptEnvironment.enabledInterruptsMask |= (1 << index);
        } else {
            g_InterruptEnvironment.handlers[index] = 0;
            nNewMask = nNewMask & ~(1 << index);
            g_InterruptEnvironment.enabledInterruptsMask &= ~(1 << index);
        }
        if (index == 0) {
            ChangeClearPAD(fn == NULL);
            ChangeClearRCnt(3, fn == NULL);
        }
        if (index == 4) {
            ChangeClearRCnt(0, fn == NULL);
        }
        if (index == 5) {
            ChangeClearRCnt(1, fn == NULL);
        }
        if (index == 6) {
            ChangeClearRCnt(2, fn == NULL);
        }
        *g_pI_MASK = nNewMask;
    }
    return pHandlerFn;
}

void* stopIntr() {
    if (!g_InterruptEnvironment.interruptsInitialized)
        return NULL;

    EnterCriticalSection();
    g_InterruptEnvironment.savedMask = *g_pI_MASK;
    g_InterruptEnvironment.savedPcr = *g_pDMA_DPCR;
    *g_pI_STAT = *g_pI_MASK = 0;
    *g_pDMA_DPCR &= 0x77777777;
    ResetEntryInt();
    g_InterruptEnvironment.interruptsInitialized = 0;
    return &g_InterruptEnvironment;
}

void* restartIntr() {
    if (g_InterruptEnvironment.interruptsInitialized)
        return 0;

    HookEntryInt((u_short*)g_InterruptEnvironment.buf);
    g_InterruptEnvironment.interruptsInitialized = 1;
    *g_pI_MASK = g_InterruptEnvironment.savedMask;
    *g_pDMA_DPCR = g_InterruptEnvironment.savedPcr;
    ExitCriticalSection();
    return &g_InterruptEnvironment;
}

static void memclrIntr(void(**callbacks)(void), unsigned int numCallbacks) {
    while (numCallbacks--) {
        *callbacks++ = NULL;
    }
}
