#include "common.h"
#include "psyq/libetc.h"
#include "psyq/libpress.h"
#include "psyq/stdio.h"

// DMA0 and DMA1 control: start, and for DMA0 also one block per request
#define MDEC_DMA0_START 0x1000201
#define MDEC_DMA1_START 0x1000200
// DMA priority control: enable DMA0 and DMA1
#define MDEC_DPCR_ENABLE 0x88

// MDEC control register writes
#define MDEC_CTRL_RESET 0x80000000
#define MDEC_CTRL_DMA_ENABLE 0x60000000

// MDEC status register
#define MDEC_STATUS_BUSY 0x20000000
// DMA channel control
#define DMA_CHCR_BUSY 0x1000000

// Bits of the MDEC decode command word
#define MDEC_CMD_SET_DECODE_DEPTH_15BIT 0x8000000 // output 15-bit pixels instead of 24
#define MDEC_CMD_SET_MASK_BIT 0x2000000           // set bit 15 of 15-bit pixels

// DecDCTin mode bits
#define DECDCT_MODE_RGB24 1
#define DECDCT_MODE_STP 2

#define MDEC_TIMEOUT 0x100000

// Words of the quantization tables and of the IDCT matrix, plus one command word
#define MDEC_TABLE_WORDS 32

// Run-length commands of the compressed VLC table
#define VLC_BUILD_LITERAL_RUN_END 0xF0
#define VLC_BUILD_END 0xF00
#define VLC_BUILD_DELTA 4
#define VLC_TABLE_ENTRIES 34816 // entries of a DECDCTTAB

typedef struct {
    /* 0x00 */ u_long command;
    /* 0x04 */ u_char iqY[64];
    /* 0x44 */ u_char iqC[64];
} MdecQuantCommand; // Size: 0x84

typedef struct {
    /* 0x00 */ u_long command;
    /* 0x04 */ short dct[64];
} MdecIdctCommand; // Size: 0x84

extern u_char g_DecDCTvlcTablePacked[];
extern MdecQuantCommand g_MdecQuantCommand;
extern MdecIdctCommand g_MdecIdctCommand;
extern volatile u_long* g_pMdecDma0Madr;
extern volatile u_long* g_pMdecDma0Bcr;
extern volatile u_long* g_pMdecDma0Chcr;
extern volatile u_long* g_pMdecDma1Madr;
extern volatile u_long* g_pMdecDma1Bcr;
extern volatile u_long* g_pMdecDma1Chcr;
extern volatile u_long* g_pMdecData;   // command and parameter register
extern volatile u_long* g_pMdecStatus; // control and status register
extern volatile u_long* g_pMdecDpcr;

extern void* DMACallback(int channel, void (*func)());

void MDEC_rest(int mode);
void MDEC_in(u_long* buf, u_long size);
void MDEC_out(u_long* buf, u_long size);
int MDEC_in_sync(void);
int MDEC_out_sync(void);
u_long MDEC_status(void);
int MDEC_timeout(char* name);

extern const char g_StrMdecTimeout[];

void DecDCTvlcBuild(u_short* table) {
    u_char* src;
    u_short* dst;
    int back;
    int code;
    u_char byte;
    int i;

    back = 0;
    src = g_DecDCTvlcTablePacked;
    dst = table;
    do {
        byte = *src++;
        code = byte;
        if (byte < VLC_BUILD_LITERAL_RUN_END) {
            if (back != 0) {
                for (; code >= 0; code--) {
                    *(u_char*)dst = *((u_char*)dst - back);
                    dst = (u_short*)((u_char*)dst + 1);
                }
            } else {
                for (; code >= 0; code--) {
                    *(u_char*)dst = *src++;
                    dst = (u_short*)((u_char*)dst + 1);
                }
            }
        } else if (code == VLC_BUILD_LITERAL_RUN_END) {
            back = 0;
        } else {
            back = ((code << 8) | *src++) - 0xF0FF;
        }
    } while (back != VLC_BUILD_END);

    for (i = VLC_BUILD_DELTA; i < VLC_TABLE_ENTRIES; i++) {
        table[i] ^= table[i - VLC_BUILD_DELTA];
    }
}

void DecDCTReset(int mode) {
    if (mode == 0) {
        ResetCallback();
    }
    MDEC_rest(mode);
}

DECDCTENV* DecDCTGetEnv(DECDCTENV* env) {
    u_long* src;
    u_long* dst;
    int n;

    dst = (u_long*)env->iq_y;
    src = (u_long*)g_MdecQuantCommand.iqY;
    n = sizeof(env->iq_y) / sizeof(u_long);
    while (n--) {
        *dst++ = *src++;
    }
    dst = (u_long*)env->iq_c;
    src = (u_long*)g_MdecQuantCommand.iqC;
    n = sizeof(env->iq_c) / sizeof(u_long);
    while (n--) {
        *dst++ = *src++;
    }
    dst = (u_long*)env->dct;
    src = (u_long*)g_MdecIdctCommand.dct;
    n = sizeof(env->dct) / sizeof(u_long);
    while (n--) {
        *dst++ = *src++;
    }
    return env;
}

DECDCTENV* DecDCTPutEnv(DECDCTENV* env) {
    u_long* src;
    u_long* dst;
    int n;

    dst = (u_long*)g_MdecQuantCommand.iqY;
    src = (u_long*)env->iq_y;
    n = sizeof(env->iq_y) / sizeof(u_long);
    while (n--) {
        *dst++ = *src++;
    }
    dst = (u_long*)g_MdecQuantCommand.iqC;
    src = (u_long*)env->iq_c;
    n = sizeof(env->iq_c) / sizeof(u_long);
    while (n--) {
        *dst++ = *src++;
    }
    MDEC_in((u_long*)&g_MdecQuantCommand, MDEC_TABLE_WORDS);
    MDEC_in((u_long*)&g_MdecIdctCommand, MDEC_TABLE_WORDS);
    return env;
}

int DecDCTBufSize(u_long* bs) { return *(u_short*)bs; }

void DecDCTin(u_long* buf, int mode) {
    if (mode & DECDCT_MODE_RGB24) {
        *buf &= ~MDEC_CMD_SET_DECODE_DEPTH_15BIT;
    } else {
        *buf |= MDEC_CMD_SET_DECODE_DEPTH_15BIT;
    }
    if (mode & DECDCT_MODE_STP) {
        *buf |= MDEC_CMD_SET_MASK_BIT;
    } else {
        *buf &= ~MDEC_CMD_SET_MASK_BIT;
    }
    MDEC_in(buf, *(u_short*)buf);
}

void DecDCTout(u_long* buf, int size) { MDEC_out(buf, size); }

int DecDCTinSync(int mode) {
    int busy;

    if (mode == 0) {
        busy = MDEC_in_sync();
    } else {
        busy = (MDEC_status() >> 29) & 1;
    }
    return busy;
}

int DecDCToutSync(int mode) {
    int busy;

    if (mode == 0) {
        busy = MDEC_out_sync();
    } else {
        busy = (MDEC_status() >> 24) & 1;
    }
    return busy;
}

int DecDCTinCallback(void (*func)()) { return (int)DMACallback(0, func); }

int DecDCToutCallback(void (*func)()) { return (int)DMACallback(1, func); }

void MDEC_rest(int mode) {
    switch (mode) {
    case 0:
        *g_pMdecStatus = MDEC_CTRL_RESET;
        *g_pMdecDma0Chcr = 0;
        *g_pMdecDma1Chcr = 0;
        *g_pMdecStatus = MDEC_CTRL_DMA_ENABLE;
        MDEC_in((u_long*)&g_MdecQuantCommand, MDEC_TABLE_WORDS);
        MDEC_in((u_long*)&g_MdecIdctCommand, MDEC_TABLE_WORDS);
        break;
    case 1:
        *g_pMdecStatus = MDEC_CTRL_RESET;
        *g_pMdecDma0Chcr = 0;
        *g_pMdecDma1Chcr = 0;
        *g_pMdecDma1Chcr;
        *g_pMdecStatus = MDEC_CTRL_DMA_ENABLE;
        break;
    default:
        printf("MDEC_rest:bad option(%d)\n", mode);
        break;
    }
}

void MDEC_in(u_long* buf, u_long size) {
    MDEC_in_sync();
    *g_pMdecDpcr |= MDEC_DPCR_ENABLE;
    *g_pMdecDma0Madr = (u_long)(buf + 1);
    *g_pMdecDma0Bcr = ((size >> 5) << 16) | 0x20;
    *g_pMdecData = *buf;
    *g_pMdecDma0Chcr = MDEC_DMA0_START;
}

void MDEC_out(u_long* buf, u_long size) {
    MDEC_out_sync();
    *g_pMdecDpcr |= MDEC_DPCR_ENABLE;
    *g_pMdecDma1Chcr = 0;
    *g_pMdecDma1Madr = (u_long)buf;
    *g_pMdecDma1Bcr = ((size >> 5) << 16) | 0x20;
    *g_pMdecDma1Chcr = MDEC_DMA1_START;
}

int MDEC_in_sync(void) {
    volatile int count = MDEC_TIMEOUT;

    while (*g_pMdecStatus & MDEC_STATUS_BUSY) {
        if (--count == -1) {
            MDEC_timeout("MDEC_in_sync");
            return -1;
        }
    }
    return 0;
}

int MDEC_out_sync(void) {
    volatile int count = MDEC_TIMEOUT;

    while (*g_pMdecDma1Chcr & DMA_CHCR_BUSY) {
        if (--count == -1) {
            MDEC_timeout("MDEC_out_sync");
            return -1;
        }
    }
    return 0;
}

u_long MDEC_status(void) { return *g_pMdecStatus; }

int MDEC_timeout(char* name) {
    u_long status;

    printf(g_StrMdecTimeout, name);
    status = *g_pMdecStatus;
    printf("\t DMA=(%d,%d), ADDR=(0x%08x->0x%08x)\n", (*g_pMdecDma0Chcr >> 24) & 1,
           (*g_pMdecDma1Chcr >> 24) & 1, *g_pMdecDma0Madr, *g_pMdecDma1Madr);
    printf("\t FIFO=(%d,%d),BUSY=%d,DREQ=(%d,%d),RGB24=%d,STP=%d\n", ~status >> 31,
           (status >> 30) & 1, (status >> 29) & 1, (status >> 28) & 1, (status >> 27) & 1,
           (status >> 25) & 1, (status >> 23) & 1);
    *g_pMdecStatus = MDEC_CTRL_RESET;
    *g_pMdecDma0Chcr = 0;
    *g_pMdecDma1Chcr = 0;
    *g_pMdecDma1Chcr;
    *g_pMdecStatus = MDEC_CTRL_DMA_ENABLE;
    return 0;
}

// Retail places this format after the two below, and it is the last of the object's .rodata: the
// bytes after its terminator are linker garbage, not cc1's zero padding, so they are spelled out.
const char g_StrMdecTimeout[0x10] = { '%', 's', ' ', 't', 'i', 'm', 'e', 'o', 'u', 't', ':', '\n', 0, 'C', 'A', 'S' };
