#include "common.h"
#include "psyq/kernel.h"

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
extern volatile u_long *D_8005641C; // I_STAT, then I_MASK
extern u_long g_PadIntrEntry;
extern u_long D_8005A204;
extern u_long D_8005A208;
extern u_long D_8005A20C;

extern int func_8004092C(void);
extern int func_800409AC(void);
extern int func_800409E4(void);
extern int func_80040A4C(void);
extern void func_80040ABC(char *buf1, long len1, char *buf2, long len2);
extern void func_80040B00(void);
extern void func_80040BA4(void);
extern void _remove_ChgclrPAD(char *buf1, long len1, char *buf2, long len2);
extern void _patch_pad(void);
extern void InitPAD2(char *buf1, long len1, char *buf2, long len2);
extern void StartPAD2(void);
extern void StopPAD2(void);
extern int SysEnqIntRP(int prio, u_long *pEntry);
extern int SysDeqIntRP(int prio, u_long *pEntry);

/* The seven B0/C0 BIOS call gates of this unit -- ChangeClearPAD (0xB0/0x5B),
   InitPAD2, StartPAD2, StopPAD2 (0xB0/0x12, 0x13, 0x14), func_80040ABC
   (0xB0/0x15), SysEnqIntRP, SysDeqIntRP (0xC0/0x2, 0x3) -- are hand-written
   assembly in Psy-Q's libapi, not compiled C: LIBAPI/A91.OBJ, A18.OBJ, A19.OBJ
   and A20.OBJ for the PAD ones, L02.OBJ and L03.OBJ for SysEnqIntRP and
   SysDeqIntRP. Each ships as three code words with no epilogue plus one pad nop
   (InitPAD2: 240a00b0 01400008 24090012 00000000); retail's linker kept the pad,
   so the pad word is an instruction after .size in the stub and
   tools/scripts/convertible.py marks all seven BLOCKED. There is no C original to
   recover, and no C definition reproduces the bytes:

   - an inline-asm macro with the vector and index as parameters and hard-coded
     clobbers ("$10"/"$9", no =r outputs) measures 33.33% and 20 bytes, because
     cc1 appends its own return, jr $ra plus a nop, after every asm block;
   - __attribute__((noreturn)) does not suppress it (cc1 still emits j $31), a
     for(;;) after the block emits its own `$L: j $L`, and maspsx has no option
     that drops the epilogue;
   - gcc also never jumps through a constant vector with the function index in
     $t1: it passes argument 0 in $a0 and calls with jal a symbol.

   The honest options are these stubs, or a hasm subsegment of the same shape as
   the twenty sibling BIOS stubs above (FlushCache .. Krom2RawAdd), whose
   DEFINE_FN macro in psyq/libapi/bios.s writes the same .size-then-nop tail.
   The hasm form is deliberately not taken: it would lower the stub count without
   matching anything.

   GetGp (LIBAPI/A94) is the same verdict for a different reason. Its body is
   `jr $ra; addu $v0,$gp,$zero` and it is the symbol after ChangeClearPAD -- the
   two words at 0x800405E4 that ChangeClearPAD's own .size used to swallow. No C
   returns the gp value with the move in the return delay slot: gcc pins the copy
   before the jr $ra (best attempt, `register u_long ret __asm__("$2")` plus an
   addu into $2: objdiff 20.00%, 12 bytes, gcc emitting move v0,gp then
   jr ra; nop), and neither maspsx nor the assembler fills that delay slot. */
INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libapi", ChangeClearPAD);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libapi", GetGp);

long SetRCnt(long spec, short target, long mode) {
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

long GetRCnt(long spec) {
    int i = spec & 0xFFFF;
    if (i >= 3)
        return 0;
    return g_pRCounters[i].rootCounter;
}

long StartRCnt(long spec) {
    int i = spec & 0xFFFF;
    long* mask = g_InterruptStatusMasks;

    g_pInterruptStatusRegister[1] |= mask[i];
    return i < 3;
}

long StopRCnt(long spec) {
    int i = spec & 0xFFFF;
    long* mask = g_InterruptStatusMasks;
    g_pInterruptStatusRegister[1] &= ~mask[i];
    return 1;
}

long ResetRCnt(long spec) {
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
    func_8004092C();
    func_80040ABC(buf1, len1, buf2, len2);
    func_80040BA4();
    g_InitPadFlag = 1;
    return 1;
}

long InitPAD(char *buf1, long len1, char *buf2, long len2) {
    _remove_ChgclrPAD(buf1, len1, buf2, len2);
    EnterCriticalSection();
    _patch_pad();
    ExitCriticalSection();
    ChangeClearPAD(0);
    func_8004092C();
    InitPAD2(buf1, len1, buf2, len2);
    func_80040BA4();
    g_InitPadFlag = 1;
    return 1;
}

long StartPAD(void) {
    StartPAD2();
    ChangeClearPAD(0);
    EnablePAD();
}

void StopPAD(void) {
    func_80040B00();
    StopPAD2();
    func_800409AC();
    g_InitPadFlag = 0;
}

int func_8004092C(void) {
    u_long *pEntry;

    EnterCriticalSection();
    // the entry handed to the interrupt handler starts 4 bytes before the handlers
    pEntry = &D_8005A204;
    pEntry[0] = (u_long)func_800409E4;
    D_8005A208 = (u_long)func_80040A4C;
    g_PadIntrEntry = 0;
    D_8005A20C = 0;
    SysDeqIntRP(1, pEntry - 1);
    SysEnqIntRP(1, pEntry - 1);
    ExitCriticalSection();
    return 1;
}

int func_800409AC(void) {
    EnterCriticalSection();
    SysDeqIntRP(1, &g_PadIntrEntry);
    ExitCriticalSection();
    return 1;
}

int func_800409E4(void) {
    volatile int nDelay;
    s32 pad[2]; // unused: reproduces the original's 0x8-byte frame

    *(u_short*)(g_pJoyDataRegister + 0xA) = 0;
    for (nDelay = 10; --nDelay != -1;)
        ;
    return 0;
}

/* 81.25%: the first test already matches (beqz to the epilogue with `move v0,zero`
in its delay slot). Only the tail differs: the original materialises the 0/1 by
branch (bnez past `li v0,1`, then a dead `move v0,zero`), while gcc returns the
masked value itself (`andi v0,v0,1`), because the condition is known to be 0..1.
Tried, all identical: nested if, if/else-if/else, goto, %2, `int ret` plus one
return, do/while, `&&` bare and via a local, bitfield struct, inverted (two
`return 0` then `return 1`), long/1L return type; also gcc-2.6.0 and -O2. */
// The verifier of the pad interrupt entry: true when a vertical blank is both
// enabled (I_MASK) and pending (I_STAT).
#ifndef NON_MATCHING
INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libapi", func_80040A4C);
#else
int func_80040A4C(void) {
    u_char pending = 0;

    if ((D_8005641C[1] & 1) && (D_8005641C[0] & 1))
        return 1;
    return pending;
}
#endif

INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libapi", InitPAD2);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libapi", StartPAD2);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libapi", StopPAD2);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libapi", func_80040ABC);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libapi", SysEnqIntRP);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libapi", SysDeqIntRP);

INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libapi", EnablePAD);
/*
Best 0%: a hand-written tail jump through the patch hook in .bss
(lui/lw into t1, jr t1, no $ra save). gcc 2.7.2 will not sibcall through a
function pointer -- every C spelling tested gives a full frame plus jalr.
Re-confirmed: `((void (*)(void))jtbl_800593AC)();` gives lui/lw v0, addiu sp,-24,
sw ra, jalr v0, lw ra, addiu sp,24, jr ra -- no sibling call is even attempted
for an indirect callee, so no C spelling can reach this. Target is retail asm.
*/

INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libapi", func_80040B00);
/* Same blocker as EnablePAD: hand-written tail jump through D_800593B0; gcc makes
   a 24-byte frame plus jalr (0%). */

INCLUDE_ASM("asm/slus_006.64/nonmatchings/psyq/libapi", _patch_pad);
