// Software model of the PlayStation's Geometry Transformation Engine (coprocessor 2),
// for builds that have no coprocessor. There is one GTE, as on the console: its
// registers keep their values between calls, and game code on either side of a routine
// relies on that (matrices, colours and FIFOs are set by one and used by another).
//
// Register numbers and command words are the hardware's. Behaviour follows the
// documented fixed-point definitions (psx-spx, "Geometry Transformation Engine"),
// including saturation, the FLAG register and the known hardware quirks, and is compared
// with PCSX-Redux's GTE by portable/test/gte_redux.py.
#ifndef PORTABLE_GTE_H
#define PORTABLE_GTE_H

#include "types.h"
#include "psyq/libgte.h"

// Data registers (mfc2/mtc2/lwc2/swc2)
enum {
    GTE_VXY0, GTE_VZ0, GTE_VXY1, GTE_VZ1, GTE_VXY2, GTE_VZ2, GTE_RGBC, GTE_OTZ,
    GTE_IR0, GTE_IR1, GTE_IR2, GTE_IR3, GTE_SXY0, GTE_SXY1, GTE_SXY2, GTE_SXYP,
    GTE_SZ0, GTE_SZ1, GTE_SZ2, GTE_SZ3, GTE_RGB0, GTE_RGB1, GTE_RGB2, GTE_RES1,
    GTE_MAC0, GTE_MAC1, GTE_MAC2, GTE_MAC3, GTE_IRGB, GTE_ORGB, GTE_LZCS, GTE_LZCR
};

// Control registers (cfc2/ctc2)
enum {
    GTE_RT = 0,      // rotation matrix, 0-4
    GTE_TR = 5,      // translation, 5-7
    GTE_LLM = 8,     // light matrix, 8-12
    GTE_BK = 13,     // background colour, 13-15
    GTE_LCM = 16,    // light colour matrix, 16-20
    GTE_FC = 21,     // far colour, 21-23
    GTE_OFX = 24, GTE_OFY, GTE_H, GTE_DQA, GTE_DQB, GTE_ZSF3, GTE_ZSF4, GTE_FLAG
};

// Command words (the low 25 bits of the cop2 instruction)
#define GTE_CMD_RTPS 0x0180001
#define GTE_CMD_RTPT 0x0280030
#define GTE_CMD_NCLIP 0x1400006
#define GTE_CMD_AVSZ3 0x158002D
#define GTE_CMD_AVSZ4 0x168002E
#define GTE_CMD_NCS 0x0C8041E
#define GTE_CMD_NCT 0x0D80420
#define GTE_CMD_NCCS 0x108041B
#define GTE_CMD_NCCT 0x118043F
#define GTE_CMD_DPCS 0x0780010
#define GTE_CMD_GPF12 0x198003D  // GPF with the 12-bit shift
#define GTE_CMD_MVMVA_RT_V0 0x0486012  // (rotation * V0) >> 12, no translation
#define GTE_CMD_MVMVA_RT_V0_TR 0x0480012  // (translation * 0x1000 + rotation * V0) >> 12
#define GTE_CMD_MVMVA_RT_IR 0x049E012  // (rotation * IR) >> 12, no translation

u32 GteReadData(int reg);
void GteWriteData(int reg, u32 value);
u32 GteReadControl(int reg);
void GteWriteControl(int reg, u32 value);
void GteCommand(u32 command);

// Loads V0, V1 or V2 (lwc2 of an SVECTOR).
static inline void GteLoadVertex(int n, const void* pVector) {
    const u32* pWords = (const u32*)pVector;
    GteWriteData(GTE_VXY0 + n * 2, pWords[0]);
    GteWriteData(GTE_VZ0 + n * 2, pWords[1]);
}

#endif
