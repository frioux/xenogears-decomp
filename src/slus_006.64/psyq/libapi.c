#include "common.h"
#include "psyq/kernel.h"
#include "psyq/libapi.h"

typedef struct {
    u16 rootCounter;
    s16 unk2;
    s16 mode;
    s16 : 16;
    s16 target;
    s32 : 32;
} Counter;

extern volatile long* g_pInterruptStatusRegister;
extern volatile Counter* g_pRCounters;
extern volatile long g_InterruptStatusMasks[4];

extern long g_InitPadFlag;
extern u_char *g_pJoyDataRegister;
extern volatile u_long *g_pPadInterruptRegisters; // I_STAT, then I_MASK
extern u_long g_PadIntrEntry;
extern u_long g_PadIntrEntryHandler;
extern u_long g_PadIntrEntryVerifier;
extern u_long g_PadIntrEntryUnused;

extern int PadEnqueueIntrHandler(void);
extern int PadDequeueIntrHandler(void);
extern int PadIntrHandler(void);
extern int PadIntrVerifier(void);
extern void PAD_init2(char *buf1, long len1, char *buf2, long len2);
extern void DisablePAD(void);
extern void _send_pad(void);
extern void _remove_ChgclrPAD(char *buf1, long len1, char *buf2, long len2);
extern void _patch_pad(void);
extern void InitPAD2(char *buf1, long len1, char *buf2, long len2);
extern void StartPAD2(void);
extern void StopPAD2(void);
extern int SysEnqIntRP(int prio, u_long *pEntry);
extern int SysDeqIntRP(int prio, u_long *pEntry);

/* ChangeClearPAD, InitPAD2, StartPAD2, StopPAD2, PAD_init2, SysEnqIntRP and
   SysDeqIntRP are BIOS call gates, assembly in Psy-Q's libapi (A18, A19, A20,
   A91, L02 and L03.OBJ): three instructions, no epilogue and a pad nop. C cannot
   produce them: cc1 appends jr $ra; nop after an inline-asm block, noreturn does
   not suppress it, and gcc never jumps to a constant address with a function
   number in $t1. GetGp (A94) is assembly for another reason, given in its file. */
ASM_SOURCE("src/slus_006.64/psyq/libapi", ChangeClearPAD);

ASM_SOURCE("src/slus_006.64/psyq/libapi", GetGp);

long SetRCnt(unsigned long spec, unsigned short target, long mode) {
    int i = spec & 0xFFFF;
    int final_mode = 0x48;

    if (i >= 3)
        return 0;

    g_pRCounters[i].mode = 0;
    g_pRCounters[i].target = target;

    if (i < 2U) {
        if (mode & RCntMdGATE) final_mode = 0x49;
        if (!(mode & RCntMdSC)) final_mode |= 0x100;
    } else if (i == 2U) {
        if (!(mode & RCntMdSC)) final_mode = 0x248;
    }

    if ((mode & RCntMdINTR) != 0)
        final_mode |= 0x10;

    g_pRCounters[i].mode = final_mode;
    return 1;
}

long GetRCnt(unsigned long spec) {
    int i = spec & 0xFFFF;
    if (i >= 3)
        return 0;
    return g_pRCounters[i].rootCounter;
}

long StartRCnt(unsigned long spec) {
    int i = spec & 0xFFFF;
    long* mask = g_InterruptStatusMasks;

    g_pInterruptStatusRegister[1] |= mask[i];
    return i < 3;
}

long StopRCnt(unsigned long spec) {
    int i = spec & 0xFFFF;
    long* mask = g_InterruptStatusMasks;
    g_pInterruptStatusRegister[1] &= ~mask[i];
    return 1;
}

long ResetRCnt(unsigned long spec) {
    int i = spec & 0xFFFF;
    if (i >= 3)
        return 0;
    g_pRCounters[i].rootCounter = 0;
    return 1;
}

void SetInitPadFlag(long value) {
    g_InitPadFlag = value;
}

long ReadInitPadFlag(void) {
    return g_InitPadFlag;
}

long PAD_init(char *buf1, long len1, char *buf2, long len2) {
    _remove_ChgclrPAD(buf1, len1, buf2, len2);
    EnterCriticalSection();
    _patch_pad();
    ExitCriticalSection();
    ChangeClearPAD(0);
    PadEnqueueIntrHandler();
    PAD_init2(buf1, len1, buf2, len2);
    _send_pad();
    g_InitPadFlag = 1;
    return 1;
}

long InitPAD(char *buf1, long len1, char *buf2, long len2) {
    _remove_ChgclrPAD(buf1, len1, buf2, len2);
    EnterCriticalSection();
    _patch_pad();
    ExitCriticalSection();
    ChangeClearPAD(0);
    PadEnqueueIntrHandler();
    InitPAD2(buf1, len1, buf2, len2);
    _send_pad();
    g_InitPadFlag = 1;
    return 1;
}

long StartPAD(void) {
    StartPAD2();
    ChangeClearPAD(0);
    EnablePAD();
}

void StopPAD(void) {
    DisablePAD();
    StopPAD2();
    PadDequeueIntrHandler();
    g_InitPadFlag = 0;
}

int PadEnqueueIntrHandler(void) {
    u_long *pEntry;

    EnterCriticalSection();
    // the entry handed to the interrupt handler starts 4 bytes before the handlers
    pEntry = &g_PadIntrEntryHandler;
    pEntry[0] = (u_long)PadIntrHandler;
    g_PadIntrEntryVerifier = (u_long)PadIntrVerifier;
    g_PadIntrEntry = 0;
    g_PadIntrEntryUnused = 0;
    SysDeqIntRP(1, pEntry - 1);
    SysEnqIntRP(1, pEntry - 1);
    ExitCriticalSection();
    return 1;
}

int PadDequeueIntrHandler(void) {
    EnterCriticalSection();
    SysDeqIntRP(1, &g_PadIntrEntry);
    ExitCriticalSection();
    return 1;
}

int PadIntrHandler(void) {
    volatile int nDelay;
    s32 pad[2]; // unused: reproduces the original's 0x8-byte frame

    *(u_short*)(g_pJoyDataRegister + 0xA) = 0;
    for (nDelay = 10; --nDelay != -1;)
        ;
    return 0;
}

// The verifier of the pad interrupt entry: true when a vertical blank is both
// enabled (I_MASK) and pending (I_STAT).
int PadIntrVerifier(void) {
    u_char pending = 0;

    if ((g_pPadInterruptRegisters[1] & 1) && (g_pPadInterruptRegisters[0] & 1))
        return 1;
    return pending;
}

ASM_SOURCE("src/slus_006.64/psyq/libapi", InitPAD2);

ASM_SOURCE("src/slus_006.64/psyq/libapi", StartPAD2);

ASM_SOURCE("src/slus_006.64/psyq/libapi", StopPAD2);

ASM_SOURCE("src/slus_006.64/psyq/libapi", PAD_init2);

ASM_SOURCE("src/slus_006.64/psyq/libapi", SysEnqIntRP);

ASM_SOURCE("src/slus_006.64/psyq/libapi", SysDeqIntRP);

// Tail jumps through the pointers _patch_pad fills in, and the patch itself.
ASM_SOURCE("src/slus_006.64/psyq/libapi", EnablePAD);

ASM_SOURCE("src/slus_006.64/psyq/libapi", DisablePAD);

ASM_SOURCE("src/slus_006.64/psyq/libapi", _patch_pad);
